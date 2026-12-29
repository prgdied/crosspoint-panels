#include "XtcReaderBookmarksActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <utility>

#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"

namespace fui = freeink::ui;

XtcReaderBookmarksActivity::XtcReaderBookmarksActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                       const MangaBookmarks& bookmarks, const uint32_t currentPage,
                                                       const uint32_t pageCount)
    : UiListActivity("XtcReaderBookmarks", renderer, mappedInput) {
  for (const auto& entry : bookmarks.entries) {
    if (!entry.found) continue;
    if (entry.page <= currentPage) nav.selected = static_cast<int>(rows.size());  // the last one before this page
    const std::string percent = std::to_string(pageCount > 0 ? (entry.page + 1) * 100 / pageCount : 0) + "%";
    const std::string page = "Page " + std::to_string(entry.offset + 1);
    if (entry.chapter.empty()) {
      rows.push_back({entry.page, page, percent});
    } else {
      rows.push_back({entry.page, entry.chapter, page + " - " + percent});
    }
  }
  items.reserve(rows.size());
  for (const auto& row : rows) {  // after rows stopped growing: the items point into it
    fui::ListItem item;
    item.label = row.label.c_str();
    item.subtitle = row.subtitle.c_str();
    item.icon = listIconFor(UIIcon::Bookmark, 32);
    item.actionValue = static_cast<int16_t>(items.size());
    items.push_back(item);
  }
}

const char* XtcReaderBookmarksActivity::headerTitle() const { return tr(STR_BOOKMARKS); }

void XtcReaderBookmarksActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  setResult(PageResult{rows[index].page});
  finish();
}

bool XtcReaderBookmarksActivity::handleButtons() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
    return true;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateIndex(nav.selected);
    return true;
  }
  return false;
}

void XtcReaderBookmarksActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = items.data();
  props.count = static_cast<uint16_t>(items.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}
