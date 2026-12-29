#include "PanelStore.h"

#include <HalClock.h>
#include <InflateStream.h>
#include <HalStorage.h>
#include <Logging.h>

#include "CrossPointSettings.h"
#include "util/PluginHttp.h"
#include "util/PluginLocations.h"

namespace panels {
namespace {
constexpr char FOLDER[] = "/.crosspoint/panels";
constexpr char TEMPORARY[] = "/.crosspoint/panels/new.tmp";

// Downloads into memory. The server may send it squeezed: "PNLZ", the real size, raw deflate.
Result download(const Server& server, const std::string& path, const char* method, Pack& out,
                const std::function<bool()>& stop) {
  if (!server.known()) return Result::Failed;
  const bool used = SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::PANEL;
  const pluginhttp::Headers headers = {
      {"X-Panel-Key", server.key}, {"X-Panel-Sleep", used ? "1" : "0"}, {"X-Panel-Packed", "1"}};
  std::vector<uint8_t> body;
  bool complete = false;
  const int status = pluginhttp::requestStream(
      nullptr, server.address + path, method, "", headers,
      [&body](const int code, const pluginhttp::Headers&, const long length) {
        if (code != 200 || length > static_cast<long>(MAX_FILE)) return false;
        if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < MAX_FILE + 32768) return false;
        body.reserve(length > 0 ? length : 65536);
        return true;
      },
      [&body](const uint8_t* data, const size_t size) {
        if (body.size() + size > MAX_FILE) return false;
        body.insert(body.end(), data, data + size);
        return true;
      },
      complete, stop);
  if (status == 401 || status == 403) return Result::WrongKey;
  if (status != 200 || !complete) {
    LOG_ERR("PNL", "%s %s: status %d, complete %d", method, path.c_str(), status, complete);
    return Result::Failed;
  }
  Pack fresh;
  if (body.size() > 8 && memcmp(body.data(), "PNLZ", 4) == 0) {
    const uint32_t size = le32(&body[4]);
    if (size == 0 || size > MAX_FILE) return Result::Failed;
    fresh.file.resize(size);
    InflateStream inflate;
    if (!inflate.init(false)) return Result::Failed;
    inflate.setSource(&body[8], body.size() - 8);
    if (!inflate.read(fresh.file.data(), size)) return Result::Failed;
  } else {
    fresh.file = std::move(body);
  }
  if (!fresh.parse()) return Result::Failed;
  out = std::move(fresh);
  return Result::Ok;
}

Result fetch(const Server& server, const std::string& path, const char* file, Pack& out,
             const std::function<bool()>& stop) {
  const Result result = download(server, path, "GET", out, stop);
  return result == Result::Ok && !save(file, out) ? Result::Failed : result;
}
}  // namespace

Server loadServer() {
  Server server;
  const std::string folder = PluginLocations::findPluginDir("panels");
  if (folder.empty()) return server;
  pluginhttp::Headers fields;
  pluginhttp::loadConfigFile(folder + "/config.json", fields);
  for (auto& [name, value] : fields) {
    if (name == "server") server.address = value;
    if (name == "key") server.key = value;
  }
  while (!server.address.empty() && server.address.back() == '/') server.address.pop_back();
  return server;
}

std::string pageFile(const std::string& id) {
  std::string name;
  for (const char c : id) {
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) name += c;
  }
  return std::string(FOLDER) + "/page-" + name.substr(0, 24) + ".bmp";
}

bool load(const std::string& path, Pack& out) {
  HalFile file;
  if (!Storage.openFileForRead("PNL", path, file)) return false;
  const size_t size = file.fileSize();
  if (size == 0 || size > MAX_FILE) return false;
  if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < size + 4096) {
    LOG_ERR("PNL", "No memory for %s", path.c_str());
    return false;
  }
  out.file.resize(size);
  return file.read(out.file.data(), size) == static_cast<int>(size) && out.parse();
}

// Only a complete file replaces the last one.
bool save(const std::string& path, const Pack& pack) {
  if (!Storage.ensureDirectoryExists(FOLDER)) return false;
  HalFile file;
  if (!Storage.openFileForWrite("PNL", TEMPORARY, file)) return false;
  if (file.write(pack.file.data(), pack.file.size()) != pack.file.size() || !file.close()) {
    Storage.remove(TEMPORARY);
    return false;
  }
  Storage.remove(path.c_str());
  return Storage.rename(TEMPORARY, path.c_str());
}

Result fetchPage(const Server& server, const std::string& id, const std::string& act, const int selected, Pack& out,
                 const std::function<bool()>& stop) {
  std::string path = "/page?id=" + pluginhttp::urlEncodeQuery(id);
  if (!act.empty()) path += "&sel=" + std::to_string(selected) + "&act=" + pluginhttp::urlEncodeQuery(act);
  return download(server, path, act.empty() ? "GET" : "POST", out, stop);
}

Result fetchSleep(const Server& server, Pack& out, const std::function<bool()>& stop) {
  return fetch(server, "/sleep", SLEEP_FILE, out, stop);
}

bool fetchAway(const Server& server, const std::function<bool()>& stop) {
  Pack pack;
  return fetch(server, "/sleep?calm=day", AWAY_DAY_FILE, pack, stop) == Result::Ok &&
         fetch(server, "/sleep?calm=night", AWAY_NIGHT_FILE, pack, stop) == Result::Ok;
}

Result press(const Server& server, const std::string& act, std::string& reply, const std::function<bool()>& stop) {
  reply.clear();
  if (!server.known()) return Result::Failed;
  String answer;
  const int status = pluginhttp::request(nullptr, server.address + "/press?act=" + pluginhttp::urlEncodeQuery(act), "POST",
                                         "", {{"X-Panel-Key", server.key}}, answer, 256, nullptr, stop);
  if (status == 401 || status == 403) return Result::WrongKey;
  if (status != 200) return Result::Failed;
  reply = std::string(answer.c_str()).substr(0, 40);
  return Result::Ok;
}

const char* pictureFile(const Picture picture) {
  return picture == Picture::AwayDay ? AWAY_DAY_FILE : picture == Picture::AwayNight ? AWAY_NIGHT_FILE : SLEEP_FILE;
}

Picture loadSleep(const uint32_t utc, const int minute, Pack& out, uint32_t& changeAt) {
  changeAt = 0;
  const bool have = load(SLEEP_FILE, out);
  if (have && !out.tooOld(utc)) {
    if (out.made != 0 && out.keep != 0) changeAt = out.made + out.keep + 1;
    return Picture::Server;
  }
  if (utc != 0 && load(AWAY_DAY_FILE, out)) {
    const bool night = out.hasSun() && !out.dayAt(minute);
    if (out.hasSun()) changeAt = utc + out.untilTurn(minute) * 60;
    if (!night) return Picture::AwayDay;
    if (load(AWAY_NIGHT_FILE, out)) return Picture::AwayNight;
    if (load(AWAY_DAY_FILE, out)) return Picture::AwayDay;
  }
  changeAt = 0;
  return load(SLEEP_FILE, out) ? Picture::Server : Picture::None;  // old, but better than nothing
}

bool localNow(time_t& utc, struct tm& when) {
  if (!halClock.utcNow(utc) || utc < 1700000000) return false;
  localtime_r(&utc, &when);
  return true;
}

std::string dateKey(const struct tm& when) {
  char text[16];
  snprintf(text, sizeof(text), "%04d%02d%02d", when.tm_year + 1900, when.tm_mon + 1, when.tm_mday);
  return text;
}

bool hours24() { return SETTINGS.clockFormat != 1; }

}  // namespace panels
