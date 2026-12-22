#pragma once

#include "CrossPointSettings.h"

#if CROSSPOINT_MODERN_THEME

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "RecentBooksStore.h"
#include "activities/Activity.h"
#include "clippings/ClippingPreview.h"
#include "clippings/HighlightListCore.h"

// Every highlight of the recent books as a list of excerpts, in the Zentalio theme.
// Opened from Home's Highlights page. A tap on an excerpt goes back to that page with
// the excerpt's place in the list as a PageResult; the page then shows the whole highlight.
// PageResult is reused so that the shared ActivityResult.h stays as upstream has it.
class HighlightsActivity final : public Activity {
 public:
  // books and index: the books whose highlights Home's Highlights page shows, and its
  // count of them (ModernHomeUi::highlightSources, highlightCounts).
  HighlightsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::vector<RecentBook> books,
                     const highlightList::Index& index)
      : Activity("Highlights", renderer, mappedInput), books(std::move(books)), index(index) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  static constexpr int ROWS = 4;  // excerpts on a page

  // One excerpt as drawn: its text is wrapped and fitted when its page is read.
  struct Row {
    std::vector<std::string> lines;  // the excerpt; empty when there is no text to show
    std::string title;               // the book's title
    std::string chapter;
    int16_t chapterX = 0;  // where the chapter is drawn; 0 when there is none
  };

  int entryCount() const { return static_cast<int>(index.total); }
  int pageCount() const { return (entryCount() + ROWS - 1) / ROWS; }
  // Reads a page's excerpts from the SD card and shows the page.
  void showPage(int target);
  void turnPage(int delta);
  // Marks an entry for the Confirm button, turning to its page.
  void select(int entry);
  // Goes back to Home with the entry as the result.
  void pick(int entry);

  const std::vector<RecentBook> books;
  const highlightList::Index index;
  std::array<Row, ROWS> rows;  // the page on screen
  // The page being read, and its excerpts as they come from the card; main loop only.
  std::array<Row, ROWS> staged;
  std::array<std::array<char, clippingPreview::BUFFER_BYTES>, ROWS> previews{};
  int rowCount = 0;
  int page = 0;
  int selected = 0;
  bool selectionShown = false;  // the side buttons were used
  bool firstPaint = true;
};

#endif
