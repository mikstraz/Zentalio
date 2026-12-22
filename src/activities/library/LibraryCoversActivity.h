#pragma once

#if CROSSPOINT_MODERN_THEME

#include <LibraryIndexFile.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "activities/Activity.h"

// The Modern theme's Library: the books as covers with their titles, six to a page,
// in Recent, Title or Author order, above the tab bar. The list button opens
// LibraryListActivity.
// A page paints first with title cards for missing thumbs (components/BookThumbs);
// the thumbs are then made and the page is drawn again. Only one page of book data
// is held.
class LibraryCoversActivity final : public Activity {
 public:
  // Logical height the library thumbs are made at (309 panel pixels).
  static constexpr int THUMB_HEIGHT = 206;
  static constexpr int COLUMNS = 3;
  static constexpr int ROWS = 2;
  static constexpr int PER_PAGE = COLUMNS * ROWS;

  LibraryCoversActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("LibraryCovers", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class Sort : uint8_t { Recent, Title, Author };

  // Opens the index, then matches the recent books to it. allowRebuild also rebuilds
  // a stale or missing index first: main task only, the build needs its stack.
  void openIndex(bool allowRebuild);
  void resolvePinned();
  int pinnedCount() const;
  int entryCount() const;
  int pageCount() const;
  library::SortOrder sortOrder() const;
  bool bookAt(int entry, RecentBook& out);
  void loadPage();
  // Tries to make the thumbs the last paint lacked; true when the page needs another paint.
  bool makeMissingThumbs();
  void showPreparing() const;

  // True when this frame holds an input loop() reads. Needs no lock.
  bool hasInput() const;
  void goPage(int delta);
  void select(int entry);
  void openEntry(int entry);
  void openList();
  int tabAt(int x) const;

  void drawHeader() const;
  void drawCover(int slot, int x, int y);
  void drawTitleCard(const RecentBook& book, int x, int y) const;
  void drawPageIndicator() const;
  void drawEmpty() const;

  library::LibraryIndexFile index;
  Sort sort = Sort::Recent;
  int page = 0;
  // Selection for the buttons; drawn only after a button moved it.
  int selected = 0;
  bool selectionShown = false;
  bool firstPaint = true;

  // The current page's books and which of their thumbs the last paint lacked.
  std::vector<RecentBook> pageBooks;
  bool pageDirty = true;
  bool thumbMissing[PER_PAGE] = {};
  // Slots whose thumb was tried since the page was loaded, so a failure is not retried.
  bool thumbTried[PER_PAGE] = {};
  // Set while loop() waits for the render lock, so thumb making gives way to input.
  std::atomic<bool> inputWaiting{false};

  // Recent books on top of the Recent sort: each one's RecentAsc row (0xFFFF when
  // not in the index), and the RecentDesc rows to skip below the pins, ascending.
  uint16_t pinnedAscRows[RecentBooksStore::MAX_RECENT_BOOKS] = {};
  uint16_t overlapRows[RecentBooksStore::MAX_RECENT_BOOKS] = {};
  uint8_t pinnedTotal = 0;
  uint8_t overlapCount = 0;
};

#endif
