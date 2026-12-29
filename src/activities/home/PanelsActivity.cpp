#include "PanelsActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "WifiCredentialStore.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

using Button = MappedInputManager::Button;

std::string PanelsActivity::lastPage = "home";

namespace {
constexpr unsigned long HOLD_MS = 600;
constexpr unsigned long REPEAT_MS = 250;
constexpr unsigned long JOIN_MS = 9000;
constexpr unsigned long JOIN_FAST_MS = 2500;
constexpr unsigned long SLOW_MS = 900;    // an answer that takes longer gets a sign on the screen
constexpr unsigned long IDLE_MS = 4000;   // time for the slow paint that removes the ghosts
constexpr unsigned long RADIO_MS = 60000; // without a press, then the radio may nap
constexpr int CORNER = 14;
constexpr int CLEAN_EVERY = 12;  // fast paints before a clean one, when nobody is pressing anything
constexpr int CLEAN_LATEST = 40;

bool connected() { return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0); }

// Where the network was found last. Joining there directly saves the search, which takes a few seconds.
struct LastAccessPoint {
  uint32_t magic, network;
  int32_t channel;
  uint8_t bssid[6];
};
RTC_NOINIT_ATTR LastAccessPoint lastAccessPoint;
constexpr uint32_t ACCESS_POINT_MAGIC = 0x50414E31;

// Whether the same places of the page mean something of the same kind ("on:lamp" and "off:lamp" do).
bool sameLayout(const panels::Pack& a, const panels::Pack& b) {
  if (a.id != b.id || a.hasKeys != b.hasKeys || a.items.size() != b.items.size()) return false;
  for (size_t i = 0; i < a.items.size(); ++i) {
    const auto &p = a.items[i], &q = b.items[i];
    if (p.area.x != q.area.x || p.area.y != q.area.y || p.area.w != q.area.w || p.area.h != q.area.h) return false;
    if (p.act != q.act && p.act.substr(p.act.find(':') + 1) != q.act.substr(q.act.find(':') + 1)) return false;
  }
  return true;
}

uint32_t nameHash(const std::string& name) {
  uint32_t hash = 2166136261u;
  for (const char c : name) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
  return hash;
}
}  // namespace

void PanelsActivity::onEnter() {
  Activity::onEnter();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  lastInput = millis();
  server = panels::loadServer();
  if (!server.known()) {
    say("No panel server yet. Its address and key belong in /plugins/panels/config.json on the SD card.");
    return;
  }
  if (wanted.empty()) wanted = "home";
  // The page from last time shows at once and can be used at once; what is pressed goes out as soon as there is Wi-Fi.
  auto last = std::make_shared<panels::Pack>();
  const bool have = panels::load(panels::pageFile(wanted), *last) && last->id == wanted;
  if (have) {
    pages[wanted] = last;
    show(last, false);
    setNote("Connecting");
  } else {
    say("Connecting");
  }
  if (!link.start(server)) return say("Not enough memory");
  link.send({panels::Request::Kind::Look, wanted});
  joinWifi();
}

void PanelsActivity::onExit() {
  // What was pressed last still goes out.
  link.finish(3000);
  std::string stamp;
  if (view.page) {
    stamp = view.page->stamp;
    if (online) panels::save(panels::pageFile(view.page->id), *view.page);
  }
  if (const auto home = pages.find("home"); online && home != pages.end() && home->second != view.page) {
    panels::save(panels::pageFile("home"), *home->second);
  }
  // A changed sleep screen is fetched now, while there is a connection.
  if (online && connected() && !stamp.empty()) {
    panels::Pack sleep;
    if (!panels::load(panels::SLEEP_FILE, sleep) || sleep.stamp != stamp) panels::fetchSleep(server, sleep);
  }
  Activity::onExit();
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    silentRestart();
  }
}

// --- what is on the screen ---

void PanelsActivity::say(const std::string& text) {
  {
    std::lock_guard<std::mutex> hold(viewMutex);
    view.message = text;
    view.note.clear();
  }
  requestUpdate();
}

void PanelsActivity::setNote(const std::string& text) {
  {
    std::lock_guard<std::mutex> hold(viewMutex);
    if (view.note == text) return;
    view.note = text;
  }
  requestUpdate();
}

void PanelsActivity::show(const Page& page, const bool keepSelection) {
  {
    std::lock_guard<std::mutex> hold(viewMutex);
    const int last = std::max(0, static_cast<int>(page->items.size()) - 1);
    if (!view.page || !sameLayout(*view.page, *page)) ++view.layout;
    view.selected = std::clamp(keepSelection ? view.selected : page->selected, 0, last);
    view.page = page;
    view.message.clear();
    view.note.clear();
  }
  lastPage = page->id;
  checkAt = page->check != 0 ? millis() + page->check * 1000 : 0;
  requestUpdate();
}

void PanelsActivity::move(const int by) {
  const int count = static_cast<int>(view.page->items.size());
  if (count < 2) return;
  {
    std::lock_guard<std::mutex> hold(viewMutex);
    view.selected = (view.selected + by + count) % count;
  }
  requestUpdate();
}

// --- Wi-Fi ---

void PanelsActivity::joinWifi() {
  if (connected()) return;
  WIFI_STORE.loadFromFile();
  const auto network = WIFI_STORE.findCredential(WIFI_STORE.getLastConnectedSsid());
  if (!network) return chooseWifi();
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  joining = true;
  joinedFast = lastAccessPoint.magic == ACCESS_POINT_MAGIC && lastAccessPoint.network == nameHash(network->ssid) &&
               lastAccessPoint.channel >= 1 && lastAccessPoint.channel <= 14;
  if (!joinedFast) return joinAny();
  WiFi.begin(network->ssid.c_str(), network->password.c_str(), lastAccessPoint.channel, lastAccessPoint.bssid);
  joinUntil = millis() + JOIN_FAST_MS;
}

void PanelsActivity::joinAny() {
  joinedFast = false;
  lastAccessPoint.magic = 0;
  const auto network = WIFI_STORE.findCredential(WIFI_STORE.getLastConnectedSsid());
  if (!network) return chooseWifi();
  WiFi.disconnect(false);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.begin(network->ssid.c_str(), network->password.c_str());
  joinUntil = millis() + JOIN_MS;
}

void PanelsActivity::chooseWifi() {
  joining = false;
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) return say("Not enough memory");
  startActivityForResult(std::move(wifi), [this](const ActivityResult& result) {
    cleanNext = true;
    lastInput = millis();
    if (!result.isCancelled) return;
    wifiGivenUp = true;
    link.forget();
    pressedAt = 0;
    if (view.page) setNote("No Wi-Fi");
    else say("No Wi-Fi. Select tries again.");
  });
}

void PanelsActivity::tendWifi() {
  const bool now = connected();
  link.setOnline(now);
  if (now) {
    // While it is being used the radio stays awake: its naps would make every press wait.
    const bool awake = millis() - lastInput < RADIO_MS;
    if (awake != radioAwake || joining) WiFi.setSleep(!awake);
    radioAwake = awake;
    if (!joining) return;
    joining = false;
    const auto network = WiFi.SSID();
    // A weak one is not kept: next time a full search may find a closer one.
    if (const uint8_t* bssid = WiFi.BSSID(); bssid && WiFi.RSSI() > -78) {
      lastAccessPoint.network = nameHash(network.c_str());
      lastAccessPoint.channel = WiFi.channel();
      memcpy(lastAccessPoint.bssid, bssid, sizeof(lastAccessPoint.bssid));
      lastAccessPoint.magic = ACCESS_POINT_MAGIC;
    } else {
      lastAccessPoint.magic = 0;
    }
    return;
  }
  if (joining) {
    if (static_cast<long>(millis() - joinUntil) <= 0) return;
    if (joinedFast) return joinAny();
    return chooseWifi();
  }
  if (!wifiGivenUp) joinWifi();  // lost on the way
}

// --- the server ---

void PanelsActivity::go(const std::string& id) {
  if (id.empty()) return;
  wanted = id;
  const auto known = pages.find(id);
  if (!view.page) say("Loading");
  else if (known == pages.end() || view.page->id == id) setNote("Loading");
  else show(known->second, false);
  link.send({panels::Request::Kind::Look, id});
  if (wifiGivenUp) {
    wifiGivenUp = false;
    joinWifi();
  }
}

void PanelsActivity::press(const std::string& act, const bool key) {
  if (act.empty()) return;
  if (act.rfind("go:", 0) == 0) return go(act.substr(3));
  if (!link.send({key ? panels::Request::Kind::Key : panels::Request::Kind::Act, view.page->id, act, view.selected})) return;
  if (pressedAt == 0) pressedAt = std::max(1UL, millis());
  checkAt = 0;
  if (wifiGivenUp) {
    wifiGivenUp = false;
    joinWifi();
  }
}

// The other pages are fetched in quiet moments, one after the other, so changing tabs shows them at once.
void PanelsActivity::fetchAhead(const panels::Pack& from) {
  if (!from.next.empty() && pages.find(from.next) == pages.end()) link.send({panels::Request::Kind::Ahead, from.next});
}

void PanelsActivity::answers() {
  panels::Answer answer;
  while (link.take(answer)) {
    using Kind = panels::Request::Kind;
    const Kind kind = answer.request.kind;
    const size_t left = link.pressesLeft();
    if (left == 0) pressedAt = 0;
    if (answer.result != panels::Result::Ok) {
      if (kind == Kind::Ahead) continue;
      const char* const text = answer.result == panels::Result::WrongKey ? "The server refused the key" : "No answer";
      if (view.page) setNote(text);
      else say(std::string(text) + ". Select tries again.");
      continue;
    }
    online = true;
    if (kind == Kind::Key) {
      setNote(answer.reply);
      continue;
    }
    const auto& page = answer.page;
    const auto old = pages.find(page->id);
    // The same as on the screen: no need for the slow paint, unless its time has become misleading.
    const bool same = old != pages.end() && old->second == view.page && page->hash != 0 && page->hash == view.page->hash &&
                      page->made - view.page->made < 300;
    if (kind != Kind::Ahead || old == pages.end()) {
      if (!same) pages[page->id] = page;
    }
    if (page->id == wanted && kind != Kind::Ahead) {
      if (same) {
        checkAt = page->check != 0 ? millis() + page->check * 1000 : 0;
        setNote("");
      } else if (left == 0) {  // else a newer answer is about to come
        show(page, view.page && view.page->id == page->id);
      }
    }
    fetchAhead(*page);
  }
  if (pressedAt != 0 && !joining && millis() - pressedAt > SLOW_MS) setNote("...");
}

// --- the buttons ---

// A page with its own keys: every press goes straight to the server, and the screen stays as it is.
void PanelsActivity::remoteKeys(const Page& page) {
  static constexpr Button BUTTONS[panels::KEY_COUNT] = {Button::Up,    Button::Down,    Button::Left,
                                                        Button::Right, Button::Confirm, Button::Back};
  if (heldKey >= 0) {
    if (!mappedInput.isPressed(BUTTONS[heldKey])) {
      heldKey = -1;
    } else if (static_cast<long>(millis() - repeatAt) >= 0 && link.pressesLeft() == 0) {  // never runs ahead of the TV
      press(page->keys[heldKey].hold, true);
      repeatAt = millis() + REPEAT_MS;
    }
    return;
  }
  for (int i = 0; i < panels::KEY_COUNT; ++i) {
    const auto& key = page->keys[i];
    if (!key.hold.empty() && mappedInput.wasLongPressed(BUTTONS[i], HOLD_MS)) {
      if (key.repeat) {
        heldKey = i;
        repeatAt = millis() + REPEAT_MS;
      }
      return press(key.hold, true);
    }
    if (mappedInput.wasReleased(BUTTONS[i])) return press(key.tap, true);
  }
}

void PanelsActivity::loop() {
  static constexpr Button ALL[] = {Button::Up, Button::Down, Button::Left, Button::Right, Button::Confirm, Button::Back};
  for (const Button button : ALL) {
    if (mappedInput.isPressed(button) || mappedInput.wasReleased(button)) lastInput = millis();
  }
  const Page page = view.page;  // only loop() changes it, so reading needs no lock here
  const bool usable = page && view.message.empty() && page->id == wanted;
  if (!(usable && page->hasKeys) && mappedInput.wasReleased(Button::Back)) return onGoHome();
  if (!server.known()) return;

  tendWifi();
  answers();
  if (checkAt != 0 && static_cast<long>(millis() - checkAt) >= 0) {
    checkAt = 0;
    link.send({panels::Request::Kind::Look, wanted});
  }
  if (fastPaints >= CLEAN_EVERY && millis() - lastInput > IDLE_MS && !cleanNext) {
    cleanNext = true;
    requestUpdate();
  }

  // The answers may have brought another page; a button always means the one that was there when it was pressed.
  if (!page || !view.message.empty()) {
    if (mappedInput.wasReleased(Button::Confirm)) go(wanted);
    return;
  }
  // Nothing is set off on a page that is not on the screen yet: a quick second press could hit what the user never saw.
  const bool seen = paintedLayout == view.layout;
  if (usable && page->hasKeys) {
    if (seen) remoteKeys(page);
    return;
  }
  if (mappedInput.wasReleased(Button::Left)) return go(page->previous);
  if (mappedInput.wasReleased(Button::Right)) return go(page->next);
  if (!usable || view.page != page) return;
  if (mappedInput.wasPressed(Button::Up)) return move(-1);
  if (mappedInput.wasPressed(Button::Down)) return move(1);
  if (page->items.empty()) {
    if (mappedInput.wasReleased(Button::Confirm)) go(page->id);
    return;
  }
  if (!seen) {
    mappedInput.wasLongPressed(Button::Confirm, HOLD_MS);  // used up, so it can't go off later
    return;
  }
  const auto& item = page->items[std::min<size_t>(view.selected, page->items.size() - 1)];
  if (!item.hold.empty() && mappedInput.wasLongPressed(Button::Confirm, HOLD_MS)) return press(item.hold, false);
  if (mappedInput.wasReleased(Button::Confirm)) press(item.act, false);
}

void PanelsActivity::render(RenderLock&&) {
  View now;
  {
    std::lock_guard<std::mutex> hold(viewMutex);
    now = view;
  }
  renderer.clearScreen();
  if (!now.page || !now.message.empty()) {
    const auto lines = renderer.wrappedText(UI_12_FONT_ID, now.message.c_str(), panels::WIDTH - 60, 6);
    int y = panels::HEIGHT / 2 - 60;
    for (const auto& line : lines) {
      renderer.drawCenteredText(UI_12_FONT_ID, y, line.c_str());
      y += renderer.getLineHeight(UI_12_FONT_ID) + 6;
    }
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), server.known() ? tr(STR_SELECT) : "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  } else {
    // The chosen item inverted, with round corners.
    const panels::Area chosen = now.page->items.empty() ? panels::Area{} : now.page->items[now.selected].area;
    for (int y = 0; y < panels::HEIGHT; ++y) {
      int from = -1, to = -1;
      if (y >= chosen.y && y < chosen.y + chosen.h) {
        const int edge = std::min(y - chosen.y, chosen.y + chosen.h - 1 - y);
        int inset = 0;
        if (edge < CORNER) inset = CORNER - static_cast<int>(std::sqrt(CORNER * CORNER - (CORNER - edge) * (CORNER - edge)));
        from = chosen.x + inset;
        to = chosen.x + chosen.w - inset;
      }
      for (int x = 0; x < panels::WIDTH; ++x) {
        const bool black = now.page->level(x, y) < 2;
        if (black != (x >= from && x < to)) renderer.drawPixel(x, y);
      }
    }
    if (!now.note.empty()) {
      const int width = renderer.getTextWidth(UI_10_FONT_ID, now.note.c_str()) + 28;
      const int height = renderer.getLineHeight(UI_10_FONT_ID) + 12;
      const int left = panels::WIDTH - width - 10;
      renderer.fillRect(left, 14, width, height, false);
      renderer.drawRect(left, 14, width, height, 2, true);
      renderer.drawText(UI_10_FONT_ID, left + 14, 20, now.note.c_str());
    }
  }
  const bool clean = cleanNext.exchange(false) || fastPaints >= CLEAN_LATEST;
  fastPaints = clean ? 0 : fastPaints + 1;
  renderer.displayBuffer(clean ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  paintedLayout = now.layout;
}
