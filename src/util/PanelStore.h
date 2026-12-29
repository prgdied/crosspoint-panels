#pragma once
// Local addition: talks to the panel server and keeps its files on the card.
// The address is in /plugins/panels/config.json: {"server": "http://...", "key": "..."}

#include <ctime>
#include <functional>
#include <string>

#include "util/PanelPack.h"

namespace panels {

inline constexpr char SLEEP_FILE[] = "/.crosspoint/panels/sleep.bmp";
// For when the server has not been reached for a while: a quieter picture with the last known weather, by day and night.
inline constexpr char AWAY_DAY_FILE[] = "/.crosspoint/panels/away-day.bmp";
inline constexpr char AWAY_NIGHT_FILE[] = "/.crosspoint/panels/away-night.bmp";
inline constexpr char SLEEP_NOW_FILE[] = "/.crosspoint/panels/sleep-now.bmp";  // the same with time and date in it

struct Server {
  std::string address, key;
  bool known() const { return !address.empty(); }
};

Server loadServer();
std::string pageFile(const std::string& id);
bool load(const std::string& file, Pack& out);

enum class Result { Ok, Failed, WrongKey };
// Asks for a page, or does what one of its items stands for (act). Network only: nothing is written to the card.
Result fetchPage(const Server& server, const std::string& id, const std::string& act, int selected, Pack& out,
                 const std::function<bool()>& stop = nullptr);
bool save(const std::string& file, const Pack& pack);
Result fetchSleep(const Server& server, Pack& out, const std::function<bool()>& stop = nullptr);
bool fetchAway(const Server& server, const std::function<bool()>& stop = nullptr);
// A button of a page with its own keys. `reply` is what the server wants to say about it, usually nothing.
Result press(const Server& server, const std::string& act, std::string& reply, const std::function<bool()>& stop = nullptr);

// The sleep picture for this moment. `changeAt` (UTC): when another one takes its place, 0 = not planned.
enum class Picture : int { None = -1, Server = 0, AwayDay = 1, AwayNight = 2 };
const char* pictureFile(Picture picture);
Picture loadSleep(uint32_t utc, int minute, Pack& out, uint32_t& changeAt);

// Local time from the clock chip. False without one, or while it was never set.
bool localNow(time_t& utc, struct tm& when);
std::string dateKey(const struct tm& when);
bool hours24();

}  // namespace panels
