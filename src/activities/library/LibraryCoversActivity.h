#pragma once

#if CROSSPOINT_MODERN_THEME

#include <LibraryIndexFile.h>

#include <cstdint>
#include <string>

#include "RecentBooksStore.h"
#include "activities/Activity.h"

// The Modern theme's Library, above the tab bar, in Recent, Title or Author order.
// As a carousel: the chosen book's cover large in the middle, with its title,
// author and reading progress below, and its neighbours at the sides. As a list:
// one page of rows, each with a small cover, title, author and progress. The
// button beside the title switches between the two; the list's search button
// opens LibraryListActivity (search, sort, delete).
// Each book has one cover thumb (components/BookThumbs), drawn smaller where
// needed. A paint uses title cards for missing thumbs; the thumbs are then made
// and the screen is drawn again. After that, thumbs of the books further along
// the list are made too, so that the next moves paint once.
class LibraryCoversActivity final : public Activity {
 public:
  LibraryCoversActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("LibraryCovers", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class Sort : uint8_t { Recent, Title, Author };
  enum class View : uint8_t { Carousel, List };

  // The books held around the chosen one: two on each side. Those in the middle
  // three places are on screen.
  static constexpr int REACH = 2;
  static constexpr int NEARBY = 2 * REACH + 1;
  // Rows on a page of the list. The page's books are held in `nearby` too.
  static constexpr int LIST_ROWS = 5;
  static_assert(LIST_ROWS <= NEARBY, "a page of the list is held in `nearby`");

  // Opens the index, then matches the recent books to it. allowRebuild also rebuilds
  // a stale or missing index first: main task only, the build needs its stack.
  void openIndex(bool allowRebuild);
  void resolvePinned();
  int pinnedCount() const;
  int entryCount() const;
  library::SortOrder sortOrder() const;
  // False for Recent when it lists the opened books alone.
  bool listsWholeLibrary() const;
  // The index record of a list entry; 0xFFFF when the index does not hold it.
  uint16_t recordAt(int entry);
  bool bookAt(int entry, RecentBook& out);
  // Asks the next paint to load all the nearby books again.
  void reloadNearby();
  void loadNearby();
  void loadPage();
  // The list's first entry on the chosen book's page.
  int pageStart() const { return chosen - chosen % LIST_ROWS; }
  // Makes the thumbs the last paint lacked, then those of the books further along
  // the list. True when the screen needs another paint.
  bool makeThumbs();
  // Makes the thumbs of the whole list, from the chosen book outwards. False
  // when it gave way to a task that waits for the render lock, or when it made
  // a cover that is on screen.
  bool makeThumbsAhead();
  void showPreparing() const;

  // True when this frame holds an input loop() reads. Needs no lock.
  bool hasInput() const;
  void move(int delta);
  void setView(View next);
  void openList();
  int tabAt(int x) const;

  // offset: -1, 0 or 1 from the chosen book.
  const RecentBook& shown(int offset) const { return nearby[REACH + offset]; }
  void drawHeader() const;
  void drawCover(int offset);
  void drawTitleCard(const RecentBook& book, int offset) const;
  void drawDetails() const;
  // The previous and next buttons with a place between them: place `current` of `count`, from 0.
  void drawControls(int current, int count) const;
  void drawEmpty() const;
  void drawRows();

  library::LibraryIndexFile index;
  Sort sort = Sort::Recent;
  View view = View::Carousel;
  // The book in the middle, as a place in the sorted list.
  int chosen = 0;
  bool firstPaint = true;

  // nearby[REACH] is the chosen book. An empty path marks a place past the list's end.
  RecentBook nearby[NEARBY];
  bool nearbyDirty = true;
  // -1 or 1 after one step from loaded books: four of the five stay, so only the
  // book that comes in is loaded. 0 loads all five.
  int8_t step = 0;
  // The number of books in the list when the nearby books were loaded.
  int listCount = 0;
  // The chosen book's saved progress in percent, -1 when it has none.
  int chosenProgress = -1;
  // Covers the last paint drew as title cards: by offset + 1 in the carousel,
  // by row in the list.
  bool thumbMissing[NEARBY] = {};
  // In the list: each row's saved progress in percent, -1 when it has none, and
  // the first entry of the page that is loaded, -1 when none is.
  int8_t rowProgress[LIST_ROWS] = {};
  int loadedPageStart = -1;
  // The entries whose thumbs were made ahead; none when aheadLast < aheadFirst.
  int aheadFirst = 0;
  int aheadLast = -1;
  // For the log line that tells how long one pass over the library took.
  uint32_t aheadStartMs = 0;
  // Nothing is left to make ahead for the open index: see bookThumbs::passDone.
  bool coversComplete = false;
  // One bit for each thumb job tried since the books were loaded, so a failure is
  // not retried.
  uint8_t jobsTried = 0;
  bool noticeShown = false;  // "Preparing covers" was shown for this screen

  // Recent books on top of the Recent sort: each one's RecentAsc row (0xFFFF when
  // not in the index), and the RecentDesc rows to skip below the pins, ascending.
  uint16_t pinnedAscRows[RecentBooksStore::MAX_RECENT_BOOKS] = {};
  uint16_t overlapRows[RecentBooksStore::MAX_RECENT_BOOKS] = {};
  uint8_t pinnedTotal = 0;
  uint8_t overlapCount = 0;
};

#endif
