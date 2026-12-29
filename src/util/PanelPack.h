#pragma once
// Local addition: the picture files a panel server sends. An ordinary 480x800 BMP (1 or 2 bits per pixel, bottom row
// first), then small extra pictures (1 bit, 1 = ink, rows padded to bytes), a JSON description, and 12 closing bytes:
// "PNL1", where the JSON starts, how long it is. Pages are 1 bit; the sleep screen is 2 bits and has the digits of the
// clock and the date of the coming days as extra pictures, so the time and date are right without a connection.

#include <ArduinoJson.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace panels {

inline constexpr int WIDTH = 480;
inline constexpr int HEIGHT = 800;
inline constexpr size_t MAX_FILE = 400 * 1024;
inline constexpr size_t MAX_JSON = 16 * 1024;

struct Area {
  int x = 0, y = 0, w = 0, h = 0;
  bool inside() const { return x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= WIDTH && y + h <= HEIGHT; }
};
struct Extra {
  uint32_t at = 0;
  int w = 0, h = 0;
  size_t bytes() const { return static_cast<size_t>((w + 7) / 8) * h; }
};
struct Item {
  Area area;
  std::string act, hold;
};
// A page can take the buttons for itself (a remote control): what a tap and a hold do. Nothing is drawn then.
enum KeyName { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_CONFIRM, KEY_BACK, KEY_COUNT };
struct Key {
  std::string tap, hold;
  bool repeat = false;  // the hold goes on while the button is down
};
struct Clock {
  bool present = false, center = false, inverted = false;
  int direction = 0;  // the way the text runs: 0 right, 1 down, 3 up
  Area area;
  Extra glyphs[11];  // 0-9 and the colon
};
struct Day {
  std::string date;  // YYYYMMDD
  Extra picture;
};

inline uint32_t le32(const uint8_t* p) {
  return p[0] | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
}

class Pack {
 public:
  std::vector<uint8_t> file;
  std::string id, previous, next, stamp;
  std::vector<Item> items;
  std::vector<Day> days;
  bool hasKeys = false;
  Key keys[KEY_COUNT];
  Area dayArea;
  bool dayInverted = false;
  Clock clock;
  int selected = 0;
  uint32_t nextSeconds = 0;  // when the server wants to be asked again
  uint32_t hash = 0;     // of what a page shows, without its "as of" line
  uint32_t check = 0;    // seconds after which it is worth looking again, 0 = no need
  uint32_t made = 0, keep = 0;  // UTC, and the seconds after which it is too old to show; 0 = never
  int sunrise = -1, sunset = -1;  // minutes since midnight, of a picture that has a day and a night version
  int bits = 0;

  bool tooOld(const uint32_t utc) const { return made != 0 && keep != 0 && utc > made && utc - made > keep; }
  bool hasSun() const { return sunrise >= 0 && sunset > sunrise && sunset < 1440; }
  bool dayAt(const int minute) const { return minute >= sunrise && minute < sunset; }
  // Minutes until day turns into night or back.
  int untilTurn(const int minute) const {
    return minute < sunrise ? sunrise - minute : minute < sunset ? sunset - minute : 1440 - minute + sunrise;
  }

  bool parse() {
    hasKeys = false;
    for (Key& key : keys) key = {};
    items.clear();
    days.clear();
    clock = {};
    bits = 0;
    const size_t size = file.size();
    if (size < 70 + 12 || size > MAX_FILE || file[0] != 'B' || file[1] != 'M') return false;
    pixels_ = le32(&file[10]);
    const int depth = file[28] | file[29] << 8;
    if (le32(&file[18]) != WIDTH || le32(&file[22]) != HEIGHT || (depth != 1 && depth != 2) || le32(&file[30]) != 0) return false;
    row_ = static_cast<size_t>(WIDTH) * depth / 8;
    if (pixels_ < 54 || pixels_ > size || row_ * HEIGHT > size - pixels_) return false;
    const uint8_t* end = &file[size - 12];
    const uint32_t at = le32(end + 4), length = le32(end + 8);
    if (memcmp(end, "PNL1", 4) != 0 || length > MAX_JSON || at > size - 12 || length != size - 12 - at) return false;
    JsonDocument doc;
    if (deserializeJson(doc, reinterpret_cast<const char*>(&file[at]), length) != DeserializationError::Ok) return false;
    if (doc["v"].as<int>() != 1) return false;
    id = doc["id"] | "";
    previous = doc["prev"] | "";
    next = doc["next_page"] | "";
    stamp = doc["stamp"] | "";
    nextSeconds = doc["again"] | 0;
    hash = doc["hash"] | 0U;
    check = doc["check"] | 0U;
    made = doc["made"] | 0U;
    keep = doc["keep"] | 0U;
    sunrise = doc["sun"][0] | -1;
    sunset = doc["sun"][1] | -1;
    if (const JsonObjectConst k = doc["keys"]; !k.isNull()) {
      static constexpr const char* NAMES[] = {"up", "down", "left", "right", "ok", "back"};
      for (int i = 0; i < KEY_COUNT; ++i) keys[i] = {k[NAMES[i]][0] | "", k[NAMES[i]][1] | "", (k[NAMES[i]][2] | 0) != 0};
      hasKeys = true;
    }
    for (const JsonObjectConst entry : doc["items"].as<JsonArrayConst>()) {
      Item item{area(entry["r"]), entry["act"] | "", entry["hold"] | ""};
      if (item.area.inside()) items.push_back(std::move(item));
    }
    selected = std::clamp<int>(doc["sel"] | 0, 0, std::max<int>(0, static_cast<int>(items.size()) - 1));
    if (const JsonObjectConst c = doc["clock"]; !c.isNull()) {
      clock.area = area(c["r"]);
      clock.direction = c["dir"] | 0;
      clock.center = c["center"] | false;
      clock.inverted = c["inv"] | false;
      clock.present = depth == 2 && clock.area.inside();
      static constexpr const char* NAMES[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", ":"};
      for (int i = 0; i < 11; ++i) clock.present = extra(c["g"][NAMES[i]], clock.glyphs[i]) && clock.present;
    }
    if (const JsonObjectConst d = doc["days"]; !d.isNull()) {
      dayArea = area(d["r"]);
      dayInverted = d["inv"] | false;
      if (dayArea.inside()) {
        for (const JsonPairConst day : d["d"].as<JsonObjectConst>()) {
          Day entry{day.key().c_str(), {}};
          if (extra(day.value(), entry.picture)) days.push_back(std::move(entry));
        }
      }
    }
    bits = depth;
    return true;
  }

  // 0 (black) to 3 (white).
  uint8_t level(const int x, const int y) const {
    const uint8_t* row = &file[pixels_ + (HEIGHT - 1 - y) * row_];
    if (bits == 1) return (row[x >> 3] >> (7 - (x & 7)) & 1) != 0 ? 3 : 0;
    return row[x >> 2] >> (6 - (x & 3) * 2) & 3;
  }
  bool ink(const Extra& e, const int x, const int y) const {
    return (file[e.at + static_cast<size_t>((e.w + 7) / 8) * y + (x >> 3)] >> (7 - (x & 7)) & 1) != 0;
  }

  // Calls put(x, y, black) for every pixel of the clock's area, so what was there before is replaced. Minutes since
  // midnight; below 0 leaves the area empty.
  template <typename Put>
  void drawTime(const int minutes, const bool hours24, Put&& put) const {
    if (!clock.present) return;
    const Area& a = clock.area;
    for (int y = a.y; y < a.y + a.h; ++y) {
      for (int x = a.x; x < a.x + a.w; ++x) put(x, y, clock.inverted);
    }
    if (minutes < 0) return;
    int hour = minutes / 60 % 24;
    if (!hours24) hour = hour % 12 == 0 ? 12 : hour % 12;
    int text[5], count = 0;
    if (hour >= 10) text[count++] = hour / 10;
    text[count++] = hour % 10;
    text[count++] = 10;
    text[count++] = minutes % 60 / 10;
    text[count++] = minutes % 10;
    const bool along = clock.direction == 0;  // else the text runs down or up the picture
    int length = 0;
    for (int i = 0; i < count; ++i) length += along ? clock.glyphs[text[i]].w : clock.glyphs[text[i]].h;
    const int room = along ? a.w : a.h;
    int from = clock.center ? std::max(0, (room - length) / 2) : 0;
    for (int i = 0; i < count; ++i) {
      const Extra& g = clock.glyphs[text[i]];
      const int size = along ? g.w : g.h;
      const int x = along ? a.x + from : a.x;
      const int y = along ? a.y : clock.direction == 1 ? a.y + from : a.y + a.h - from - size;
      stamped(g, x, y, a, clock.inverted, put);
      from += size;
    }
  }

  // The date strip; an empty area if this day was not sent along.
  template <typename Put>
  void drawDay(const std::string& date, Put&& put) const {
    if (days.empty()) return;
    for (int y = dayArea.y; y < dayArea.y + dayArea.h; ++y) {
      for (int x = dayArea.x; x < dayArea.x + dayArea.w; ++x) put(x, y, dayInverted);
    }
    for (const Day& day : days) {
      if (day.date == date) stamped(day.picture, dayArea.x, dayArea.y, dayArea, dayInverted, put);
    }
  }

  bool hasDay(const std::string& date) const {
    return std::any_of(days.begin(), days.end(), [&](const Day& day) { return day.date == date; });
  }

  // Writes time and date into the picture itself, for drawing it like any other sleep picture. Returns its size: the
  // extra pictures behind it are no longer needed.
  size_t burn(const int minutes, const bool hours24, const std::string& date) {
    if (bits != 2) return 0;
    const auto put = [&](const int x, const int y, const bool black) {
      uint8_t& cell = file[pixels_ + (HEIGHT - 1 - y) * row_ + (x >> 2)];
      const int shift = 6 - (x & 3) * 2;
      cell = static_cast<uint8_t>((cell & ~(3 << shift)) | (black ? 0 : 3) << shift);
    };
    drawTime(minutes, hours24, put);
    drawDay(date, put);
    return pixels_ + row_ * HEIGHT;
  }

 private:
  size_t pixels_ = 0, row_ = 0;

  static Area area(const JsonVariantConst v) { return {v[0] | -1, v[1] | -1, v[2] | 0, v[3] | 0}; }

  bool extra(const JsonVariantConst v, Extra& out) const {
    out = {v[0] | 0U, v[1] | 0, v[2] | 0};
    return out.w > 0 && out.h > 0 && out.w <= WIDTH && out.h <= HEIGHT && out.at < file.size() &&
           out.bytes() <= file.size() - out.at;
  }

  template <typename Put>
  void stamped(const Extra& e, const int left, const int top, const Area& within, const bool inverted, Put&& put) const {
    for (int y = 0; y < e.h; ++y) {
      for (int x = 0; x < e.w; ++x) {
        const int px = left + x, py = top + y;
        if (px < within.x || py < within.y || px >= within.x + within.w || py >= within.y + within.h) continue;
        if (ink(e, x, y)) put(px, py, !inverted);
      }
    }
  }
};

}  // namespace panels
