#include "util/SleepPictureStore.h"

#include <Arduino.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

namespace {
constexpr const char* ROOTS[] = {"/.sleep", "/sleep"};
constexpr char EBOOKS_LINE[] = "[ebooks]\n";
constexpr char QUEUE[] = "/.crosspoint/sleep-next.txt";  // one path per line, the last one is next
constexpr size_t QUEUE_LEN = 100;
constexpr size_t NAME_LEN = 256;
constexpr size_t MAX_PICTURES = 8000;
constexpr size_t MAX_FOLDERS = 64;

void addFolder(sleeppics::Pool& pool, const uint8_t root, const std::string& folder, char* name,
               std::vector<std::string>* folders, bool (*stop)()) {
  auto dir = Storage.open((folder.empty() ? std::string(ROOTS[root]) : std::string(ROOTS[root]) + "/" + folder).c_str());
  if (!dir || !dir.isDirectory()) return;
  for (auto entry = dir.openNextFile(); entry && pool.pictures.size() < MAX_PICTURES; entry = dir.openNextFile()) {
    if (stop && stop()) return;
    entry.getName(name, NAME_LEN);
    if (name[0] == '\0' || name[0] == '.') continue;
    if (entry.isDirectory()) {
      if (folders && folders->size() < MAX_FOLDERS) folders->push_back(name);
    } else if (FsHelpers::hasBmpExtension(name)) {
      pool.add(name, folder, root);
    }
  }
}

void addBooks(sleeppics::Pool& pool) {
  struct Reader {
    library::LibraryIndexFile index;
    library::ClixRecord record;
  };
  auto reader = makeUniqueNoThrow<Reader>();
  if (!reader || !reader->index.open(library::libraryIndexPath())) return;
  auto& index = reader->index;
  for (uint16_t row = 0; row < index.bookCount() && !index.ioFailed(); ++row) {
    std::string path, title;
    if (!index.readRecord(index.ordinalForRow(library::SortOrder::TitleAsc, row), reader->record) ||
        !index.readPath(reader->record, path) || !FsHelpers::hasEpubExtension(path)) {
      continue;
    }
    if (!index.readTitle(reader->record, title) || title.empty()) index.readName(reader->record, title);
    if (!title.empty()) pool.addEpub(path, title);
  }
}
}  // namespace

bool loadSleepPictures(sleeppics::Pool& manga, sleeppics::Pool& ebooks, bool (*stop)()) {
  manga = {};
  ebooks = {};
  ebooks.ebooks = true;
  std::string text;
  if (Storage.exists(SLEEP_PICTURE_CHOICES) &&
      Storage.readFileToString("SPIC", SLEEP_PICTURE_CHOICES, 512 * 1024, text)) {
    const size_t split = text.find(EBOOKS_LINE);
    manga.choices.parse(text.substr(0, split));
    if (split != std::string::npos) ebooks.choices.parse(text.substr(split));
  }
  auto name = makeUniqueNoThrow<char[]>(NAME_LEN);
  if (!name) {
    LOG_ERR("SPIC", "OOM: file name");
    return false;
  }
  for (uint8_t root = 0; root < 2; ++root) {
    std::vector<std::string> folders;
    addFolder(manga, root, "", name.get(), &folders, stop);
    for (const auto& folder : folders) addFolder(manga, root, folder, name.get(), nullptr, stop);
  }
  if (stop && stop()) return false;
  addBooks(ebooks);
  manga.arrange();
  ebooks.arrange();
  return true;
}

bool saveSleepPictures(const sleeppics::Pool& manga, const sleeppics::Pool& ebooks) {
  const std::string text = "# Sleep pictures: what is not listed here is on\n" + manga.choices.text() + EBOOKS_LINE + ebooks.choices.text();
  forgetSleepQueue();
  const std::string tmp = std::string(SLEEP_PICTURE_CHOICES) + ".tmp";
  HalFile file;
  bool ok = Storage.openFileForWrite("SPIC", tmp, file) && file.write(text.data(), text.size()) == text.size();
  if (file.isOpen()) ok = file.close() && ok;
  ok = ok && Storage.replaceFile(tmp.c_str(), SLEEP_PICTURE_CHOICES);
  if (!ok) LOG_ERR("SPIC", "Could not save the sleep picture choices");
  return ok;
}

std::string sleepPicturePath(const sleeppics::Pool& pool, const sleeppics::Picture& picture) {
  std::string path = std::string(ROOTS[picture.root]) + "/";
  if (picture.saved) path += pool.groups[picture.group].name + "/";
  return path + pool.name(picture);
}

std::string pickSleepPicture(const sleeppics::Pool& manga, const sleeppics::Pool& ebooks) {
  const size_t mangaOn = manga.picturesOn(), total = mangaOn + ebooks.picturesOn();
  if (total == 0) return "";
  size_t pick = static_cast<size_t>(random(static_cast<long>(total)));
  const auto& pool = pick < mangaOn ? manga : ebooks;
  if (pick >= mangaOn) pick -= mangaOn;
  for (const auto& picture : pool.pictures) {
    if (!picture.on || pick-- > 0) continue;
    return picture.root == sleeppics::EPUB ? std::string(pool.name(picture)) : sleepPicturePath(pool, picture);
  }
  return "";
}

static void writeQueue(const std::string& text) {
  if (text.empty()) return forgetSleepQueue();
  HalFile file;
  if (!Storage.openFileForWrite("SPIC", QUEUE, file)) return;
  file.write(text.data(), text.size());
  file.close();
}

void forgetSleepQueue() {
  if (Storage.exists(QUEUE)) Storage.remove(QUEUE);
}

void fillSleepQueue(const sleeppics::Pool& manga, const sleeppics::Pool& ebooks) {
  std::string text;
  for (size_t i = 0; i < QUEUE_LEN; ++i) {
    const std::string path = pickSleepPicture(manga, ebooks);
    if (path.empty()) break;
    text += path + "\n";
  }
  writeQueue(text);
}

std::string takeFromSleepQueue(size_t& left) {
  left = 0;
  std::string text;
  if (!Storage.exists(QUEUE) || !Storage.readFileToString("SPIC", QUEUE, QUEUE_LEN * 600, text)) return "";
  while (!text.empty() && text.back() == '\n') text.pop_back();
  const size_t line = text.rfind('\n');
  const size_t at = line == std::string::npos ? 0 : line + 1;
  const std::string path = text.substr(at);
  text.resize(at);
  left = static_cast<size_t>(std::count(text.begin(), text.end(), '\n'));
  writeQueue(text);
  return path;
}

std::string sleepBookCover(const std::string& path, const bool cropped, const bool originalThresholds) {
  if (!Storage.exists(path.c_str())) return "";
  auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
  if (!epub || !epub->generateCoverBmpFromSource(cropped, originalThresholds)) return "";
  return epub->getCoverBmpPath(cropped, originalThresholds);
}
