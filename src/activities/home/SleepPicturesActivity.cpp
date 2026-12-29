#include "SleepPicturesActivity.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Memory.h>

#include <algorithm>
#include <utility>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "activities/util/BmpViewerActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "util/SleepPictureStore.h"

namespace fui = freeink::ui;
using sleeppics::Rule;

namespace {
constexpr unsigned long HOLD_MS = 700;
constexpr size_t BLOCK = 25;           // covers per row on the Blocks page
constexpr size_t BLOCKS_FROM = 60;     // more covers than this are shown in blocks first
}  // namespace

void SleepPicturesActivity::onEnter() {
  // The render task must not draw before the pictures are read, and reading needs the card to itself.
  RenderLock lock(*this);
  UiListActivity::onEnter();
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  bool listed = !library::isLibraryIndexDirty();
  if (listed) {
    auto index = makeUniqueNoThrow<library::LibraryIndexFile>();
    listed = index && index->open(library::libraryIndexPath());
  }
  if (!listed) {
    library::BuildStats stats;
    library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0);
  }
  loadSleepPictures(manga, ebooks);
  if (SETTINGS.sleepScreen != CrossPointSettings::SLEEP_SCREEN_MODE::CUSTOM &&
      SETTINGS.sleepScreen != CrossPointSettings::SLEEP_SCREEN_MODE::COVER_CUSTOM) {
    unused = "Not in use: Settings > Sleep Screen is not Custom";
  } else if (Storage.exists("/sleep.bmp")) {
    unused = "Not in use: /sleep.bmp is always shown";
  }
  describePage();
}

size_t SleepPicturesActivity::blockCount() const { return (end - begin + BLOCK - 1) / BLOCK; }

int SleepPicturesActivity::listCount() const {
  switch (page) {
    case Page::Main: return 9;
    case Page::SavedPage: return 2;
    case Page::Timer: return static_cast<int>(SLEEP_ROTATE_COUNT);
    case Page::List: return static_cast<int>(listed.size());
    case Page::Series: return static_cast<int>(seriesRows.size());
    case Page::Count: return static_cast<int>(counts.size());
    case Page::Blocks: return static_cast<int>(blockCount());
    case Page::Pictures: return static_cast<int>(end - begin);
  }
  return 0;
}

// Title, hint line and rows of the current page. Call with the render lock held.
void SleepPicturesActivity::describePage() {
  const char* const pick = purpose == Purpose::From ? "Select the first one" : "Select the last one";
  hint.clear();
  if (page != Page::Main && page != Page::List && page != Page::Timer) title = pool().groups[group].name;
  switch (page) {
    case Page::Main: {
      title = "Sleep pictures";
      const size_t on = manga.picturesOn() + ebooks.picturesOn();
      hint = !unused.empty() ? unused : std::to_string(on) + (on == 1 ? " picture" : " pictures") + " in the mix";
      break;
    }
    case Page::Timer:
      title = "Change while asleep";
      hint = "Under 5 minutes uses a lot of battery";
      break;
    case Page::List:
      title = kind == Kind::Ebooks ? "Ebooks" : kind == Kind::Saved ? "Saved pages" : "Manga";
      listed.clear();
      for (size_t g = 0; g < pool().groups.size(); ++g) {
        const auto& series = pool().groups[g];
        if (kind == Kind::Saved ? series.end > series.saved : series.saved > series.begin) listed.push_back(g);
      }
      if (listed.empty()) {
        hint = kind == Kind::Saved ? "Save one in a manga: menu > Create sleep screen" : "Nothing here yet";
      } else if (kind == Kind::Saved) {
        hint = "Hold Select: whole series on/off";
      } else {
        hint = kind == Kind::Ebooks ? "Hold Select: see a cover, whole series on/off" : "Hold Select for more choices";
      }
      break;
    case Page::SavedPage:
      title = pool().label(savedPage);
      hint = pool().groups[group].name;
      break;
    case Page::Series: {
      const auto& g = pool().groups[group];
      hint = pool().describe(group);
      seriesRows.clear();
      if (g.saved > g.begin) {
        seriesRows = {Row::All, Row::None, Row::Latest, Row::First, Row::Range, Row::Choose};
      }
      break;
    }
    case Page::Count: hint = countRule == Rule::Last ? "How many of the latest?" : "How many from the start?"; break;
    case Page::Blocks: hint = purpose == Purpose::Choose ? "Hold Select: whole block on/off" : pick; break;
    case Page::Pictures: hint = purpose != Purpose::Choose ? pick : kind == Kind::Saved ? "Hold Select to see or remove it" : "Hold Select to see it"; break;
  }
}

void SleepPicturesActivity::open(const Page next, const int selected) {
  RenderLock lock(*this);
  app.clearTapFlash();
  back.push_back({page, nav.selected.load(), begin, end});
  page = next;
  nav.reset(selected);
  describePage();
  requestUpdate();
}

void SleepPicturesActivity::openPictures(const size_t from, const size_t to) {
  {
    RenderLock lock(*this);
    back.push_back({page, nav.selected.load(), begin, end});
    begin = from;
    end = to;
    page = page != Page::Blocks && to - from > BLOCKS_FROM ? Page::Blocks : Page::Pictures;
    app.clearTapFlash();
    nav.reset(0);
    describePage();
  }
  requestUpdate();
}

void SleepPicturesActivity::onBackButton() {
  if (back.empty()) {
    fillSleepQueue(manga, ebooks);
    activityManager.goHome();
    return;
  }
  RenderLock lock(*this);
  app.clearTapFlash();
  const Level level = back.back();
  back.pop_back();
  page = level.page;
  begin = level.begin;
  end = level.end;
  if (page == Page::Series) purpose = Purpose::Choose;
  nav.reset(level.selected);
  describePage();
  requestUpdate();
}

// After a choice: keep it even if the X4 goes to sleep right now. Call with the render lock held.
void SleepPicturesActivity::changed() {
  saveSleepPictures(manga, ebooks);
  describePage();
  requestUpdate();
}

void SleepPicturesActivity::confirmEverything(const bool on) {
  auto ask = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, on ? "Turn everything on?" : "Turn everything off?",
      on ? "This forgets what you chose before."
         : "This forgets what you chose before. With nothing on, the X4 shows its logo.");
  if (!ask) return;
  startActivityForResult(std::move(ask), [this, on](const ActivityResult& result) {
    if (result.isCancelled) return;
    RenderLock lock(*this);
    manga.setEverything(on);
    ebooks.setEverything(on);
    changed();
  });
}

// All on if something was off, otherwise all off. Asks first when that would forget a choice.
void SleepPicturesActivity::toggleAll(const Kind which) {
  const bool saved = which == Kind::Saved;
  const auto& chosen = which == Kind::Ebooks ? ebooks : manga;
  const size_t count = chosen.count(saved), now = chosen.kindOn(saved);
  if (count == 0) return;
  const bool on = now < count;
  const auto apply = [this, which, saved, on] {
    RenderLock lock(*this);
    (which == Kind::Ebooks ? ebooks : manga).setKind(saved, on);
    changed();
  };
  if (now == 0 || now == count) return apply();
  const char* const question = which == Kind::Ebooks ? "Turn on all ebooks?" : saved ? "Turn on all saved pages?" : "Turn on all manga?";
  auto ask = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, question, "This forgets which ones you chose before.");
  if (!ask) return;
  startActivityForResult(std::move(ask), [apply](const ActivityResult& result) {
    if (!result.isCancelled) apply();
  });
}

// Deletes the page that is open on the SavedPage page from the card.
void SleepPicturesActivity::removeSavedPage() {
  auto ask = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, "Remove this saved page?",
                                                     pool().groups[group].name + ", " + pool().label(savedPage));
  if (!ask) return;
  startActivityForResult(std::move(ask), [this](const ActivityResult& result) {
    if (result.isCancelled) return;
    const std::string path = sleepPicturePath(pool(), pool().pictures[savedPage]);
    while (page != Page::List && !back.empty()) onBackButton();
    size_t from = 0, to = 0;
    {
      RenderLock lock(*this);
      if (Storage.exists(path.c_str()) && !Storage.remove(path.c_str())) {
        hint = "Could not remove it";
        requestUpdate();
        return;
      }
      const std::string series = pool().groups[group].name;
      pool().erase(savedPage);
      if (group < pool().groups.size() && pool().groups[group].name == series) {
        from = pool().groups[group].saved;
        to = pool().groups[group].end;
      }
      if (from == to) {
        Storage.rmdir(path.substr(0, path.rfind('/')).c_str());  // only works when it is empty
        nav.reset(0);
      }
      changed();
    }
    if (to > from) openPictures(from, to);
  });
}

void SleepPicturesActivity::look(const size_t picture) {
  std::string path;
  if (pool().pictures[picture].root == sleeppics::EPUB) {
    RenderLock lock(*this);
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
    // The same picture the sleep screen would show, so looking at it once makes it ready.
    path = sleepBookCover(pool().name(pool().pictures[picture]),
                          SETTINGS.sleepScreenCoverMode == CrossPointSettings::SLEEP_SCREEN_COVER_MODE::CROP,
                          (renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Direct).supported() ||
                           renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Absolute).supported()) &&
                              SETTINGS.sleepScreenCoverFilter ==
                                  CrossPointSettings::SLEEP_SCREEN_COVER_FILTER::NO_FILTER);
  } else {
    path = sleepPicturePath(pool(), pool().pictures[picture]);
  }
  auto viewer = path.empty() ? nullptr : makeUniqueNoThrow<BmpViewerActivity>(renderer, mappedInput, path, true);
  if (!viewer) {
    RenderLock lock(*this);
    hint = "This one can't be shown";
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(viewer), [](const ActivityResult&) {});
}

// A cover was selected as the start or end of a range.
void SleepPicturesActivity::pickCover(const size_t picture) {
  const bool first = purpose == Purpose::From;
  if (first) {
    from = picture;
  } else {
    RenderLock lock(*this);
    const std::string a = pool().name(pool().pictures[std::min(from, picture)]);
    const std::string b = pool().name(pool().pictures[std::max(from, picture)]);
    pool().setRule(group, Rule::Range, 0, a, b);
    saveSleepPictures(manga, ebooks);
  }
  while (page != Page::Series) onBackButton();
  if (first) {
    purpose = Purpose::To;
    openPictures(pool().groups[group].begin, pool().groups[group].saved);
  }
}

void SleepPicturesActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  const size_t at = static_cast<size_t>(index);
  switch (page) {
    case Page::Main:
      if (index < 6) {
        const Kind which = static_cast<Kind>(index / 2);
        if (index % 2 == 1) return toggleAll(which);
        {
          RenderLock lock(*this);
          kind = which;
        }
        return open(Page::List);
      }
      if (index == 6) return open(Page::Timer, std::min<int>(SETTINGS.sleepRotate, SLEEP_ROTATE_COUNT - 1));
      return confirmEverything(index == 7);
    case Page::SavedPage:
      return index == 0 ? look(savedPage) : removeSavedPage();
    case Page::Timer:
      SETTINGS.sleepRotate = static_cast<uint8_t>(index);
      SETTINGS.saveToFile();
      return onBackButton();
    case Page::List: {
      const auto& g = pool().groups[listed[at]];
      if (kind == Kind::Saved || (kind == Kind::Ebooks && g.end - g.begin > 1)) {
        group = listed[at];
        purpose = Purpose::Choose;
        return kind == Kind::Saved ? openPictures(g.saved, g.end) : openPictures(g.begin, g.end);
      }
      RenderLock lock(*this);
      pool().toggleSeries(listed[at]);
      return changed();
    }
    case Page::Series: {
      const auto& g = pool().groups[group];
      switch (seriesRows[at]) {
        case Row::Latest:
        case Row::First: {
          countRule = seriesRows[at] == Row::Latest ? Rule::Last : Rule::First;
          counts.clear();
          for (const uint32_t n : {1, 2, 3, 5, 10, 15, 20, 30, 40, 50, 75, 100, 150, 200, 300, 400, 500, 750, 1000}) {
            if (n < g.saved - g.begin) counts.push_back(n);
          }
          if (counts.empty()) counts.push_back(1);
          const auto* s = pool().choices.find(g.name);
          const auto now = s && s->rule == countRule ? std::find(counts.begin(), counts.end(), s->count) : counts.end();
          return open(Page::Count, now == counts.end() ? 0 : static_cast<int>(now - counts.begin()));
        }
        case Row::Range:
          purpose = Purpose::From;
          return openPictures(g.begin, g.saved);
        case Row::Choose:
          purpose = Purpose::Choose;
          return openPictures(g.begin, g.saved);
        case Row::All:
        case Row::None: {
          RenderLock lock(*this);
          pool().setRule(group, seriesRows[at] == Row::All ? Rule::All : Rule::None);
          return changed();
        }
      }
      return;
    }
    case Page::Count: {
      {
        RenderLock lock(*this);
        pool().setRule(group, countRule, counts[at]);
        saveSleepPictures(manga, ebooks);
      }
      return onBackButton();
    }
    case Page::Blocks:
      return openPictures(begin + at * BLOCK, std::min(end, begin + (at + 1) * BLOCK));
    case Page::Pictures: {
      if (purpose != Purpose::Choose) return pickCover(begin + at);
      RenderLock lock(*this);
      pool().setPicture(begin + at, !pool().pictures[begin + at].on);
      return changed();
    }
  }
}

void SleepPicturesActivity::onRowLongPress(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  const size_t at = static_cast<size_t>(index);
  switch (page) {
    case Page::List: {
      group = listed[at];
      const auto& g = pool().groups[group];
      if (kind == Kind::Manga) return open(Page::Series);
      if (kind == Kind::Ebooks && g.end - g.begin == 1) return look(g.begin);
      RenderLock lock(*this);
      if (kind == Kind::Saved) {
        pool().setSaved(group, pool().countOn(g.saved, g.end) == 0);
      } else {
        pool().toggleSeries(group);
      }
      return changed();
    }
    case Page::Blocks: {
      if (purpose != Purpose::Choose) return activateIndex(index);
      RenderLock lock(*this);
      const size_t a = begin + at * BLOCK, b = std::min(end, a + BLOCK);
      const bool on = pool().countOn(a, b) < b - a;
      for (size_t i = a; i < b; ++i) pool().setPicture(i, on);
      return changed();
    }
    case Page::Pictures:
      if (kind != Kind::Saved) return look(begin + at);
      savedPage = begin + at;
      return open(Page::SavedPage);
    default: return activateIndex(index);
  }
}

bool SleepPicturesActivity::handleButtons() {
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, HOLD_MS)) {
    onRowLongPress(nav.selected);  // letting go afterwards does nothing: wasLongPressed() takes care of it
    return true;
  }
  return UiListActivity::handleButtons();
}

void SleepPicturesActivity::drawFooter() {
  const bool onOff = (page == Page::List && kind == Kind::Manga) || (page == Page::Pictures && purpose == Purpose::Choose);
  const auto labels =
      mappedInput.mapLabels(tr(STR_BACK), onOff ? "On/Off" : tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void SleepPicturesActivity::row(const int index, fui::ListItem& item) {
  const size_t at = static_cast<size_t>(index);
  rowSubtitle.clear();
  const auto toggle = [&item](const bool on) {
    item.toggle = true;
    item.toggleChecked = on;
  };
  const auto onOf = [](const size_t on, const size_t all) { return std::to_string(on) + " of " + std::to_string(all) + " on"; };
  switch (page) {
    case Page::Main:
    {
      static constexpr const char* ROWS[] = {"Manga",       "All manga",       "Ebooks",
                                             "All ebooks",  "Saved pages",     "All saved pages",
                                             "Change while asleep", "Turn everything on", "Turn everything off"};
      rowLabel = ROWS[at];
      if (index < 6) {
        const bool saved = index >= 4;
        const auto& chosen = index / 2 == 1 ? ebooks : manga;
        const size_t on = chosen.kindOn(saved), all = chosen.count(saved);
        if (index % 2 == 1) {
          toggle(all > 0 && on == all);
        } else {
          rowSubtitle = onOf(on, all);
        }
      }
      if (index == 6) rowSubtitle = SLEEP_ROTATE_NAMES[std::min<size_t>(SETTINGS.sleepRotate, SLEEP_ROTATE_COUNT - 1)];
      break;
    }
    case Page::SavedPage:
      rowLabel = index == 0 ? "See it" : "Remove it";
      break;
    case Page::Timer:
      rowLabel = SLEEP_ROTATE_NAMES[at];
      toggle(SETTINGS.sleepRotate == at);
      break;
    case Page::List: {
      const size_t g = listed[at];
      if (kind == Kind::Saved) {
        const auto& series = pool().groups[g];
        const size_t on = pool().countOn(series.saved, series.end);
        rowLabel = series.name;
        rowSubtitle = onOf(on, series.end - series.saved);
        toggle(on > 0);
      } else {
        rowLabel = pool().groupLabel(g);
        rowSubtitle = pool().describe(g);
        toggle(pool().seriesOn(g));
      }
      break;
    }
    case Page::Series: {
      const auto& g = pool().groups[group];
      const auto* s = pool().choices.find(g.name);
      const Rule rule = !s ? Rule::All : s->off ? Rule::None : s->rule;
      const bool singles = s && !s->off && (!s->plus.empty() || !s->minus.empty());
      switch (seriesRows[at]) {
        case Row::All:
          rowLabel = "All covers";
          toggle(rule == Rule::All && pool().countOn(g.begin, g.saved) == g.saved - g.begin);
          break;
        case Row::None:
          rowLabel = "No covers";
          toggle(pool().countOn(g.begin, g.saved) == 0);
          break;
        case Row::Latest:
          rowLabel = "Latest...";
          if (rule == Rule::Last) rowSubtitle = "Latest " + std::to_string(s->count);
          break;
        case Row::First:
          rowLabel = "First...";
          if (rule == Rule::First) rowSubtitle = "First " + std::to_string(s->count);
          break;
        case Row::Range:
          rowLabel = "From ... to ...";
          if (rule == Rule::Range) {
            rowSubtitle = sleeppics::stem(s->from).substr(sleeppics::parseName(s->from).labelAt) + " to " +
                          sleeppics::stem(s->to).substr(sleeppics::parseName(s->to).labelAt);
          }
          break;
        case Row::Choose:
          rowLabel = "Choose covers one by one";
          if (singles) rowSubtitle = onOf(pool().countOn(g.begin, g.saved), g.saved - g.begin);
          break;
      }
      break;
    }
    case Page::Count:
      rowLabel = std::to_string(counts[at]);
      break;
    case Page::Blocks: {
      const size_t a = begin + at * BLOCK, b = std::min(end, a + BLOCK);
      rowLabel = pool().label(a) + " - " + pool().label(b - 1);
      rowSubtitle = onOf(pool().countOn(a, b), b - a);
      break;
    }
    case Page::Pictures:
      rowLabel = pool().label(begin + at);
      if (purpose == Purpose::Choose) toggle(pool().pictures[begin + at].on);
      break;
  }
  item.label = rowLabel.c_str();
  if (!rowSubtitle.empty()) item.subtitle = rowSubtitle.c_str();
  item.actionValue = static_cast<int16_t>(index);
}

void SleepPicturesActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  const fui::Rect band = screen.takeTop(static_cast<int16_t>(metrics.tabBarHeight));
  const int16_t pad = screen.theme().headerSidePadding;
  screen.target().text(band.inset(fui::Insets{0, pad, 0, pad}), hint.c_str(), screen.theme().smallText);
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.count = static_cast<uint16_t>(listCount());
  props.rowProvider = [](void* self, const uint16_t index, fui::ListItem& item) {
    static_cast<SleepPicturesActivity*>(self)->row(index, item);
  };
  props.rowProviderCtx = this;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}
