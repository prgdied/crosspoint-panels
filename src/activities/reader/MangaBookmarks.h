#pragma once
// Local addition: bookmarks for .xtc/.xtch books, one small text file per title in /.crosspoint/manga-bookmarks.
// Kept outside the book's cache, which CrossPoint empties when the file is replaced, and tied to the chapter where
// there is one: in a series that gets new chapters, page numbers of the whole book move.

#include <HalStorage.h>
#include <Xtc.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "util/MangaPage.h"

class MangaBookmarks {
 public:
  struct Entry {
    uint32_t page;        // in the whole book, 0-based
    uint32_t offset;      // in the chapter, 0-based; same as page without one
    std::string chapter;  // "" without chapters
    bool found;           // false: its chapter is not in the book (any more); kept, but not listed
  };

  static constexpr size_t MAX_ENTRIES = 200;

  static const xtc::ChapterInfo* chapterAt(Xtc& book, uint32_t page) {
    if (!book.hasChapters()) return nullptr;
    const auto& chapters = book.getChapters();
    const auto it = std::find_if(chapters.begin(), chapters.end(), [page](const xtc::ChapterInfo& c) {
      return !c.name.empty() && page >= c.startPage && page <= c.endPage;
    });
    return it == chapters.end() ? nullptr : &*it;
  }

  void load(Xtc& book) {
    path = "/.crosspoint/manga-bookmarks/" + mangapage::cleanName(book.getTitle()) + ".txt";
    entries.clear();
    std::string text;
    if (!Storage.exists(path.c_str()) || !Storage.readFileToString("XTB", path, 32 * 1024, text)) return;
    for (size_t at = 0; at < text.size() && entries.size() < MAX_ENTRIES;) {
      size_t end = text.find('\n', at);
      if (end == std::string::npos) end = text.size();
      add(book, text.substr(at, end - at));
      at = end + 1;
    }
    sort();
  }

  bool has(uint32_t page) const {
    return std::any_of(entries.begin(), entries.end(), [page](const Entry& e) { return e.found && e.page == page; });
  }

  bool any() const {
    return std::any_of(entries.begin(), entries.end(), [](const Entry& e) { return e.found; });
  }

  // Adds or removes the page's bookmark. False (and nothing changed) if it could not be saved.
  bool toggle(Xtc& book, uint32_t page) {
    const std::vector<Entry> before = entries;
    if (has(page)) {
      entries.erase(
          std::remove_if(entries.begin(), entries.end(), [page](const Entry& e) { return e.found && e.page == page; }),
          entries.end());
    } else {
      if (entries.size() >= MAX_ENTRIES) return false;
      const auto* chapter = chapterAt(book, page);
      entries.push_back({page, chapter ? page - chapter->startPage : page, chapter ? chapter->name : "", true});
      sort();
    }
    if (save()) return true;
    entries = before;
    return false;
  }

  std::vector<Entry> entries;

 private:
  std::string path;

  // A line is "<offset>\t<chapter>".
  void add(Xtc& book, const std::string& line) {
    const size_t tab = line.find('\t');
    if (tab == std::string::npos || tab == 0) return;
    const uint32_t offset = strtoul(line.c_str(), nullptr, 10);
    Entry entry{offset, offset, line.substr(tab + 1), false};
    if (entry.chapter.empty()) {
      entry.found = offset < book.getPageCount();
    } else if (book.hasChapters()) {
      for (const auto& c : book.getChapters()) {
        if (c.name != entry.chapter || c.startPage + offset > c.endPage) continue;
        entry.page = c.startPage + offset;
        entry.found = entry.page < book.getPageCount();
        break;
      }
    }
    entries.push_back(std::move(entry));
  }

  void sort() {
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.page < b.page; });
  }

  bool save() const {
    if (entries.empty()) return !Storage.exists(path.c_str()) || Storage.remove(path.c_str());
    std::string text;
    for (const auto& e : entries) text += std::to_string(e.offset) + "\t" + e.chapter + "\n";
    if (!Storage.exists("/.crosspoint/manga-bookmarks") && !Storage.mkdir("/.crosspoint/manga-bookmarks")) return false;
    // Written next to the old file first, so a failed write does not lose the bookmarks there are.
    const std::string fresh = path + ".new";
    if (!Storage.writeFile(fresh.c_str(), text.c_str())) return false;
    if (Storage.exists(path.c_str()) && !Storage.remove(path.c_str())) return false;
    return Storage.rename(fresh.c_str(), path.c_str());
  }
};
