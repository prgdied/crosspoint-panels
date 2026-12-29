#pragma once
// Local addition: the bookmark list for .xtc/.xtch books. Finishes with a PageResult.

#include <string>
#include <vector>

#include "MangaBookmarks.h"
#include "activities/UiListActivity.h"

class XtcReaderBookmarksActivity final : public UiListActivity {
 public:
  XtcReaderBookmarksActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const MangaBookmarks& bookmarks,
                             uint32_t currentPage, uint32_t pageCount);

 private:
  struct Row {
    uint32_t page;
    std::string label;
    std::string subtitle;
  };
  std::vector<Row> rows;
  std::vector<freeink::ui::ListItem> items;

  int listCount() const override { return static_cast<int>(items.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleButtons() override;
  const char* headerTitle() const override;
};
