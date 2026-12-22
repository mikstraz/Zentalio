#include "LibraryCoversActivity.h"

#if CROSSPOINT_MODERN_THEME

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryFormat.h>
#include <LibraryIndexFile.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

#include "CoverCarouselCore.h"
#include "CrossPointSettings.h"
#include "LibraryListActivity.h"
#include "components/BookThumbs.h"
#include "components/UITheme.h"
#include "components/themes/BaseTheme.h"
#include "components/themes/modern/ModernDraw.h"
#include "components/themes/modern/ModernTabBar.h"
#include "util/BookProgress.h"

using namespace modernDraw;

namespace {

// Layout in panel pixels for the 684 x 1216 portrait screen.
constexpr int TABS_TOP = MAIN_TOP + BUTTON + 28;
constexpr int TABS_HEIGHT = 44;
constexpr int TAB_GAP = 36;
constexpr int CAROUSEL_TOP = TABS_TOP + TABS_HEIGHT + 32;
constexpr int COVER_RADIUS = 14;
// Under the covers: the chosen book's title, author and progress.
constexpr int TITLE_TOP = CAROUSEL_TOP + coverCarousel::HEIGHT + 28;
constexpr int TITLE_HEIGHT = 52;
constexpr int AUTHOR_TOP = TITLE_TOP + TITLE_HEIGHT;
constexpr int AUTHOR_HEIGHT = 36;
constexpr int BAR_TOP = AUTHOR_TOP + AUTHOR_HEIGHT + 24;
constexpr int BAR_WIDTH = 320;
constexpr int BAR_HEIGHT = 12;
constexpr int PROGRESS_LABEL_TOP = BAR_TOP + BAR_HEIGHT + 6;
constexpr int PROGRESS_LABEL_HEIGHT = 36;
// The previous and next buttons with the book's place between them.
constexpr int CONTROLS_TOP = PROGRESS_LABEL_TOP + PROGRESS_LABEL_HEIGHT + 28;
constexpr int CONTROL_GAP = 96;
constexpr int PREVIOUS_X = DESIGN_WIDTH / 2 - CONTROL_GAP - BUTTON;
constexpr int NEXT_X = DESIGN_WIDTH / 2 + CONTROL_GAP;

// The list: rows from under the sort tabs down to the controls.
constexpr int LIST_TOP = CAROUSEL_TOP - 8;
constexpr int ROW_HEIGHT = 132;
constexpr int ROW_COVER_WIDTH = 78;
constexpr int ROW_COVER_HEIGHT = 116;
constexpr int ROW_COVER_RADIUS = 6;
constexpr int ROW_TEXT_LEFT = SIDE + ROW_COVER_WIDTH + 28;
// Room at the right of a row for its progress, as "100%".
constexpr int ROW_PROGRESS_ROOM = 84;
constexpr int ROW_LINE_PITCH = 31;
constexpr int HEADER_BUTTON_GAP = 16;
static_assert(LIST_TOP + 5 * ROW_HEIGHT <= CONTROLS_TOP, "the rows end above the controls");

// Logical height each book's one thumb is made at: the chosen cover is drawn at
// its panel size, the other covers smaller.
constexpr int THUMB_HEIGHT = 300;

static_assert(coverCarousel::SCREEN_WIDTH == DESIGN_WIDTH, "the carousel is laid out for this screen");
static_assert(static_cast<int>(THUMB_HEIGHT* HalDisplay::UI_SCALE) == coverCarousel::CENTER_HEIGHT,
              "the thumb is made at the size the chosen cover is drawn at");

constexpr StrId TAB_LABELS[] = {StrId::STR_LIBRARY_TAB_RECENT, StrId::STR_LIBRARY_TAB_TITLE,
                                StrId::STR_LIBRARY_TAB_AUTHOR};
constexpr int TAB_COUNT = 3;

// The carousel's books in the order their thumbs are made, as offsets from the
// chosen one: the covers on screen, then the book one move brings in on each side.
constexpr int8_t THUMB_ORDER[] = {0, 1, -1, 2, -2};
constexpr int ON_SCREEN_THUMBS = 3;
static_assert(std::size(THUMB_ORDER) <= 8, "jobsTried holds one bit for each job");

void drawListIcon(const GfxRenderer& r, const int x, const int y, const int size) {
  for (int i = 0; i < 3; ++i) {
    const int lineY = y + size / 4 + i * size / 4;
    r.fillRoundedRect(x + size / 8, lineY - 1, size * 3 / 4, 3, 1, Color::Black);
  }
}

// Three cards, the middle one tall: the carousel.
void drawCarouselIcon(const GfxRenderer& r, const int x, const int y, const int size) {
  const int cy = y + size / 2;
  r.fillRoundedRect(x + size / 2 - 5, cy - 11, 10, 22, 2, Color::Black);
  r.fillRoundedRect(x + 3, cy - 7, 6, 14, 2, Color::Black);
  r.fillRoundedRect(x + size - 9, cy - 7, 6, 14, 2, Color::Black);
}

// A magnifying glass.
void drawSearchIcon(const GfxRenderer& r, const int x, const int y, const int size) {
  const int lens = size * 5 / 8;
  r.drawRoundedRect(x + 3, y + 3, lens, lens, 3, lens / 2, true);
  r.drawLine(x + lens, y + lens, x + size - 4, y + size - 4, 3, true);
}

// An arrow head in a button: direction -1 points left, 1 right.
void drawChevron(const GfxRenderer& r, const int x, const int y, const int size, const int direction) {
  const int cx = x + size / 2;
  const int cy = y + size / 2;
  const int arm = size / 6;
  r.drawLine(cx - direction * arm / 2, cy - arm, cx + direction * arm / 2, cy, 3, true);
  r.drawLine(cx - direction * arm / 2, cy + arm, cx + direction * arm / 2, cy, 3, true);
}

bool endsWithEllipsis(const std::string& line) {
  static constexpr char ELLIPSIS[] = "\xE2\x80\xA6";
  return line.size() >= 3 && line.compare(line.size() - 3, 3, ELLIPSIS) == 0;
}

// True when no word is wider than the room, so no line has to break inside a word.
bool everyWordFits(const GfxRenderer& r, const int fontId, const std::string& value, const int room) {
  char word[64];
  size_t start = 0;
  while (start < value.size()) {
    size_t end = value.find(' ', start);
    if (end == std::string::npos) end = value.size();
    const size_t length = end - start;
    if (length >= sizeof(word)) return false;
    memcpy(word, value.data() + start, length);
    word[length] = '\0';
    if (r.getTextWidth(fontId, word, EpdFontFamily::BOLD) > room) return false;
    start = end + 1;
  }
  return true;
}

}  // namespace

void LibraryCoversActivity::onEnter() {
  Activity::onEnter();
  RenderLock lock(*this);
  // Prune before the index opens so the store's write never overlaps the reader.
  if (RECENT_BOOKS.pruneMissing()) RECENT_BOOKS.saveToFile();
  view = SETTINGS.libraryListView != 0 ? View::List : View::Carousel;
  openIndex(true);
  requestUpdate(true);
}

void LibraryCoversActivity::onExit() {
  bookThumbs::savePass();
  index.close();
  for (RecentBook& book : nearby) book = RecentBook{};
  Activity::onExit();
}

void LibraryCoversActivity::openIndex(const bool allowRebuild) {
  if (!allowRebuild) {
    if (!index.open(library::libraryIndexPath())) LOG_ERR("LIB", "cannot open library index");
  } else {
    const bool readMetadata = SETTINGS.libraryUseMetadata != 0;
    const bool rebuildNeeded = library::isLibraryIndexDirty() || !index.open(library::libraryIndexPath()) ||
                               index.header().metadataEnabled != readMetadata;
    if (rebuildNeeded) {
      index.close();
      GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
      library::BuildStats stats;
      if (!library::buildLibraryIndex("/", stats, readMetadata)) LOG_ERR("LIB", "index build failed");
      if (!index.open(library::libraryIndexPath())) LOG_ERR("LIB", "cannot open library index");
    }
  }
  resolvePinned();
  reloadNearby();
  // A finished pass over this state of the library is not repeated: each book
  // costs several lookups on the SD card even when its cover is there.
  coversComplete = false;
  if (index.isOpen()) {
    const auto& header = index.header();
    coversComplete = bookThumbs::passDone({header.bookCount, header.nextFirstSeen, header.selfSize}, THUMB_HEIGHT);
  }
}

// As LibraryListActivity::resolvePinned: one batched lookup of the recent books' rows.
void LibraryCoversActivity::resolvePinned() {
  const auto& books = RECENT_BOOKS.getBooks();
  pinnedTotal = static_cast<uint8_t>(std::min<size_t>(books.size(), RecentBooksStore::MAX_RECENT_BOOKS));
  for (int i = 0; i < pinnedTotal; ++i) pinnedAscRows[i] = 0xFFFF;
  if (pinnedTotal > 0 && index.isOpen()) {
    library::BookIdentity identities[RecentBooksStore::MAX_RECENT_BOOKS];
    for (int i = 0; i < pinnedTotal; ++i) {
      const std::string& path = books[static_cast<size_t>(i)].path;
      identities[i].pathHash = library::clixPathHash(path.data(), path.size());
      identities[i].fileSize = 0;  // 0 matches by path alone
      HalFile file;
      if (Storage.openFileForRead("LIB", path.c_str(), file)) identities[i].fileSize = file.fileSize();
    }
    if (!index.recentRowsFor(identities, pinnedTotal, pinnedAscRows)) {
      LOG_ERR("LIB", "recent-book lookup failed; recent books not pinned");
      pinnedTotal = 0;
    }
  }
  overlapCount = 0;
  const int total = index.bookCount();
  for (int i = 0; i < pinnedTotal; ++i) {
    if (pinnedAscRows[i] == 0xFFFF || pinnedAscRows[i] >= total) continue;
    overlapRows[overlapCount++] = static_cast<uint16_t>(total - 1 - pinnedAscRows[i]);  // RecentDesc row
  }
  std::sort(overlapRows, overlapRows + overlapCount);
}

int LibraryCoversActivity::pinnedCount() const { return sort == Sort::Recent ? pinnedTotal : 0; }

bool LibraryCoversActivity::listsWholeLibrary() const {
  return !(sort == Sort::Recent && SETTINGS.libraryRecentOpenedOnly != 0);
}

int LibraryCoversActivity::entryCount() const {
  if (!listsWholeLibrary()) return pinnedTotal;
  const int pinned = pinnedCount();
  return index.bookCount() + (pinned > 0 ? pinned - overlapCount : 0);
}

library::SortOrder LibraryCoversActivity::sortOrder() const {
  switch (sort) {
    case Sort::Title:
      return library::SortOrder::TitleAsc;
    case Sort::Author:
      return library::SortOrder::AuthorAsc;
    case Sort::Recent:
      break;
  }
  return library::SortOrder::RecentDesc;
}

uint16_t LibraryCoversActivity::recordAt(const int entry) {
  constexpr uint16_t NONE = 0xFFFF;
  if (entry < 0) return NONE;
  const int pinned = pinnedCount();
  if (entry < pinned) {
    // A pinned book is found by its place in the order of arrival.
    const uint16_t ascRow = pinnedAscRows[entry];
    return ascRow == NONE ? NONE : index.ordinalForRow(library::SortOrder::RecentAsc, ascRow);
  }
  // Below the pins, walk past the pinned books' own rows.
  int row = entry - pinned;
  if (pinned > 0) {
    for (int i = 0; i < overlapCount; ++i) {
      if (overlapRows[i] <= row) ++row;
    }
  }
  return index.ordinalForRow(sortOrder(), static_cast<uint16_t>(row));
}

bool LibraryCoversActivity::bookAt(const int entry, RecentBook& out) {
  out = RecentBook{};
  if (entry < pinnedCount()) {
    const auto& books = RECENT_BOOKS.getBooks();
    if (entry >= static_cast<int>(books.size())) return false;
    out = books[static_cast<size_t>(entry)];
    return true;
  }
  const uint16_t ordinal = recordAt(entry);
  library::ClixRecord record{};
  if (ordinal == 0xFFFF || !index.readRecord(ordinal, record) || !index.readPath(record, out.path)) return false;
  if (!index.readAuthor(record, out.author)) out.author.clear();
  if (!index.readTitle(record, out.title) || out.title.empty()) index.readName(record, out.title);
  if (out.title.empty()) out.title = tr(STR_LIBRARY_UNKNOWN_TITLE);
  return true;
}

void LibraryCoversActivity::reloadNearby() {
  step = 0;
  nearbyDirty = true;
  loadedPageStart = -1;
  // The list's order or its books may have changed.
  aheadFirst = 0;
  aheadLast = -1;
}

// The list's page with the chosen book on it.
void LibraryCoversActivity::loadPage() {
  if (!index.isOpen()) openIndex(false);
  step = 0;
  nearbyDirty = false;
  listCount = entryCount();
  chosen = coverCarousel::moved(chosen, 0, listCount);
  const int first = pageStart();
  if (first == loadedPageStart) return;  // the chosen row moved inside the page
  loadedPageStart = first;
  jobsTried = 0;
  noticeShown = false;
  for (int i = 0; i < NEARBY; ++i) {
    RecentBook book;
    const int entry = first + i;
    if (i >= LIST_ROWS || entry >= listCount || !bookAt(entry, book)) {
      book = RecentBook{};
    } else if (!bookThumbs::failed(book.path)) {
      bookThumbs::resolvePath(book);
    }
    if (i < LIST_ROWS) {
      rowProgress[i] = book.path.empty() ? -1 : static_cast<int8_t>(std::clamp(loadBookProgress(book.path), -1, 100));
    }
    nearby[i] = std::move(book);
  }
}

void LibraryCoversActivity::loadNearby() {
  if (view == View::List) {
    loadPage();
    return;
  }
  // The render task runs this: reopen only, never rebuild here.
  if (!index.isOpen()) openIndex(false);
  const int shift = step;
  step = 0;
  nearbyDirty = false;
  jobsTried = 0;
  noticeShown = false;
  listCount = entryCount();
  // The list can remove books: keep the chosen place on a book.
  const int asked = chosen;
  chosen = coverCarousel::moved(chosen, 0, listCount);
  const auto load = [this](const int i) {
    RecentBook book;
    const int entry = coverCarousel::entryAt(chosen, i - REACH, listCount);
    if (entry < 0 || !bookAt(entry, book)) {
      book = RecentBook{};
    } else if (!bookThumbs::failed(book.path)) {
      bookThumbs::resolvePath(book);
    }
    nearby[i] = std::move(book);
  };
  if (shift == 1 && chosen == asked) {
    // One step on: every book moves one place to the left and one comes in.
    std::move(nearby + 1, nearby + NEARBY, nearby);
    load(NEARBY - 1);
  } else if (shift == -1 && chosen == asked) {
    std::move_backward(nearby, nearby + NEARBY - 1, nearby + NEARBY);
    load(0);
  } else {
    for (int i = 0; i < NEARBY; ++i) load(i);
  }
  chosenProgress = shown(0).path.empty() ? -1 : loadBookProgress(shown(0).path);
}

bool LibraryCoversActivity::hasInput() const {
  using Button = MappedInputManager::Button;
  int x = 0;
  int y = 0;
  return mappedInput.wasSwipe() != MappedInputManager::SwipeDir::None || mappedInput.wasScreenTapped(x, y) ||
         mappedInput.wasReleased(Button::Left) || mappedInput.wasReleased(Button::Right) ||
         mappedInput.wasReleased(Button::Up) || mappedInput.wasReleased(Button::Down) ||
         mappedInput.wasReleased(Button::Confirm) || mappedInput.wasReleased(Button::Back);
}

void LibraryCoversActivity::move(const int delta) {
  // The count of the last load: the index is closed while another screen opens.
  const int target = coverCarousel::moved(chosen, delta, listCount);
  if (target == chosen) return;
  // One step from loaded books keeps four of them. Anything else loads all five.
  const int distance = target - chosen;
  step = !nearbyDirty && (distance == 1 || distance == -1) ? static_cast<int8_t>(distance) : 0;
  chosen = target;
  nearbyDirty = true;
  requestUpdate();
}

int LibraryCoversActivity::tabAt(const int x) const {
  // The tabs are measured in the panel pixels they are drawn in.
  const GfxRenderer::PhysicalScope physical(renderer);
  int left = SIDE;
  for (int i = 0; i < TAB_COUNT; ++i) {
    const int w = width(renderer, Role::Body, I18N.get(TAB_LABELS[i]), EpdFontFamily::BOLD);
    if (x >= left - TAB_GAP / 2 && x < left + w + TAB_GAP / 2) return i;
    left += w + TAB_GAP;
  }
  return -1;
}

void LibraryCoversActivity::setView(const View next) {
  view = next;
  SETTINGS.libraryListView = next == View::List ? 1 : 0;
  SETTINGS.saveToFile();
  reloadNearby();
  requestUpdate();
}

void LibraryCoversActivity::loop() {
  // Input edges last one frame: wait for the lock only on a frame with input.
  if (!hasInput()) return;
  enum class Next : uint8_t { Stay, Home, Book, List };
  Next next = Next::Stay;
  std::string bookPath;
  {
    // Thumbs are made under the render lock. That work gives way to a task that
    // waits for the lock, as this one does now.
    RenderLock lock(*this);
    using Button = MappedInputManager::Button;
    using SwipeDir = MappedInputManager::SwipeDir;
    const bool list = view == View::List;
    // A swipe or a control button: one book in the carousel, one page in the list.
    const int stride = list ? LIST_ROWS : 1;
    const auto open = [&](const RecentBook& book) {
      if (nearbyDirty || book.path.empty()) return;
      bookPath = book.path;
      next = Next::Book;
    };
    const auto openChosen = [&] { open(list ? nearby[chosen - pageStart()] : shown(0)); };

    const auto swipe = mappedInput.wasSwipe();
    int tapX = 0;
    int tapY = 0;
    // Back is first: its swipe from the left edge is also a swipe to the right.
    if (mappedInput.wasBackGesture() && (list ? pageStart() : chosen) > 0) {
      // That swipe goes back one book or page, as any swipe to the right does here.
      move(-stride);
    } else if (mappedInput.wasReleased(Button::Back)) {
      // The same swipe at the first book or page, or a Back key.
      next = Next::Home;
    } else if (swipe == SwipeDir::Left || swipe == SwipeDir::Up) {
      move(stride);
    } else if (swipe == SwipeDir::Right || swipe == SwipeDir::Down) {
      move(-stride);
    } else if (mappedInput.wasScreenTapped(tapX, tapY)) {
      // Taps arrive in logical units; the screen is laid out in panel pixels.
      const int x = static_cast<int>(lroundf(static_cast<float>(tapX) * GfxRenderer::uiScale()));
      const int y = static_cast<int>(lroundf(static_cast<float>(tapY) * GfxRenderer::uiScale()));
      const int viewButtonX = DESIGN_WIDTH - SIDE - BUTTON;
      if (y < MAIN_TOP - 8) {
        // The status row: ActivityManager opens the light panel from it.
      } else if (y < TABS_TOP - 8) {
        if (x >= viewButtonX - HEADER_BUTTON_GAP / 2) {
          setView(list ? View::Carousel : View::List);
        } else if (list && x >= viewButtonX - HEADER_BUTTON_GAP - BUTTON - HEADER_BUTTON_GAP / 2) {
          next = Next::List;  // search
        }
      } else if (y < CAROUSEL_TOP - 8) {
        const int tab = tabAt(x);
        if (tab >= 0 && tab != static_cast<int>(sort)) {
          sort = static_cast<Sort>(tab);
          chosen = 0;
          reloadNearby();
          requestUpdate();
        }
      } else if (list && y < LIST_TOP + LIST_ROWS * ROW_HEIGHT) {
        open(nearby[(y - LIST_TOP) / ROW_HEIGHT]);
      } else if (!list && y < TITLE_TOP) {
        // A cover: the chosen one opens its book, a neighbour becomes the chosen one.
        const int offset = coverCarousel::offsetAt(x);
        if (offset == 0) {
          openChosen();
        } else {
          move(offset);
        }
      } else if (y >= CONTROLS_TOP - 12 && y < CONTROLS_TOP + BUTTON + 12) {
        move(x < DESIGN_WIDTH / 2 ? -stride : stride);
      }
    } else if (mappedInput.wasReleased(Button::Left) || mappedInput.wasReleased(Button::Up)) {
      move(-1);
    } else if (mappedInput.wasReleased(Button::Right) || mappedInput.wasReleased(Button::Down)) {
      move(1);
    } else if (mappedInput.wasReleased(Button::Confirm)) {
      openChosen();
    }
    // The next screen opens its own index; this reader must not hold the file then.
    if (next == Next::Book || next == Next::List) index.close();
  }

  switch (next) {
    case Next::Home:
      onGoHome();
      break;
    case Next::Book:
      onSelectBook(bookPath);
      break;
    case Next::List:
      openList();
      break;
    case Next::Stay:
      break;
  }
}

void LibraryCoversActivity::openList() {
  auto list = makeUniqueNoThrow<LibraryListActivity>(renderer, mappedInput, /*openedFromCovers=*/true);
  if (!list) {
    LOG_ERR("LIB", "OOM: library list");
    reloadNearby();
    requestUpdate();
    return;
  }
  // The list can rebuild the index and remove books, so come back to fresh data.
  startActivityForResult(std::move(list), [this](const ActivityResult&) {
    RenderLock lock(*this);
    openIndex(true);
  });
}

void LibraryCoversActivity::render(RenderLock&&) {
  if (nearbyDirty) loadNearby();
  renderer.clearScreen();
  {
    const GfxRenderer::PhysicalScope physical(renderer);
    drawStatusRow(renderer);
    drawHeader();
    std::fill(std::begin(thumbMissing), std::end(thumbMissing), false);
    if (view == View::List) {
      if (nearby[0].path.empty()) {
        drawEmpty();
      } else {
        drawRows();
        drawControls(chosen / LIST_ROWS, (listCount + LIST_ROWS - 1) / LIST_ROWS);
      }
    } else if (shown(0).path.empty()) {
      drawEmpty();
    } else {
      // The neighbours reach past the screen's edges: clip what is drawn there.
      const auto clip = renderer.getClipRect();
      renderer.setClipRect(0, CAROUSEL_TOP, DESIGN_WIDTH, coverCarousel::HEIGHT);
      drawCover(-1);
      drawCover(1);
      drawCover(0);
      renderer.setClipRect(clip[0], clip[1], clip[2], clip[3]);
      drawDetails();
      drawControls(chosen, listCount);
    }
    modernTabBar::draw(renderer, modernTabBar::Tab::Library);
  }
  renderer.displayBuffer(firstPaint ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  firstPaint = false;
  if (makeThumbs()) requestUpdate();
}

bool LibraryCoversActivity::makeThumbs() {
  struct Progress {
    const LibraryCoversActivity& self;
    bool shown;
  } progress{*this, false};
  const bool list = view == View::List;
  const int jobs = list ? LIST_ROWS : static_cast<int>(std::size(THUMB_ORDER));
  const int onScreenJobs = list ? LIST_ROWS : ON_SCREEN_THUMBS;
  for (int i = 0; i < jobs; ++i) {
    const auto bit = static_cast<uint8_t>(1u << i);
    if (jobsTried & bit) continue;
    const bool onScreen = i < onScreenJobs;
    // Where the book is held, and where the last paint noted a missing cover.
    const int place = list ? i : REACH + THUMB_ORDER[i];
    if (onScreen && !thumbMissing[list ? i : THUMB_ORDER[i] + 1]) continue;
    // Input or a screen change waits for the render lock: let it in. The next paint
    // goes on from here.
    if (activityManager.renderLockWanted()) return true;
    jobsTried |= bit;
    RecentBook& book = nearby[place];
    if (book.path.empty() || bookThumbs::failed(book.path)) continue;
    const bool hadPath = !book.coverBmpPath.empty();
    if (!onScreen) {
      // Nothing on screen changes: no notice, no paint.
      bookThumbs::ensure(book, THUMB_HEIGHT);
      continue;
    }
    // The notice is shown for the first cover of a screen only: the others
    // then appear one by one.
    const bool decoded = bookThumbs::ensure(
        book, THUMB_HEIGHT,
        noticeShown ? nullptr
                    : [](void* user) {
                        auto& p = *static_cast<Progress*>(user);
                        if (p.shown) return;
                        p.shown = true;
                        p.self.showPreparing();
                      },
        &progress);
    noticeShown = noticeShown || progress.shown;
    // Show each cover as soon as it is made; the next paint goes on from here.
    if (decoded || progress.shown || (!hadPath && !book.coverBmpPath.empty())) return true;
  }
  // The screen is complete. Go on through the rest of the list, nearest books
  // first, so that every cover is ready before its book is reached.
  return !makeThumbsAhead();
}

// Goes through the whole list. False when it stopped early: a change of screen
// waits, or a cover on screen was made again and wants a paint.
bool LibraryCoversActivity::makeThumbsAhead() {
  if (!index.isOpen() || coversComplete) return true;
  const int first = 0;
  const int last = listCount - 1;
  if (aheadLast < aheadFirst) {
    // An empty range that begins at the chosen book. A cover made under older
    // rules is on screen without being missing, so the books on screen are
    // checked here too.
    aheadFirst = chosen;
    aheadLast = chosen - 1;
    aheadStartMs = millis();
  }
  const auto onScreen = [this](const int entry) {
    if (view == View::List) return entry >= loadedPageStart && entry < loadedPageStart + LIST_ROWS;
    return entry >= chosen - 1 && entry <= chosen + 1;
  };
  while (aheadFirst > first || aheadLast < last) {
    if (activityManager.renderLockWanted()) return false;
    // The end nearer to the chosen book first. A chosen book outside the range
    // (the reader moved on faster than the covers were made) draws it that way.
    const bool forward = aheadLast < last && (aheadFirst <= first || aheadLast - chosen <= chosen - aheadFirst);
    const int entry = forward ? aheadLast + 1 : aheadFirst - 1;
    // A book whose cover is known to be final costs one index lookup at most.
    const uint16_t record = recordAt(entry);
    bool made = false;
    if (!bookThumbs::coverSettled(record)) {
      RecentBook book;
      if (bookAt(entry, book) && !bookThumbs::failed(book.path)) {
        made = bookThumbs::ensure(book, THUMB_HEIGHT);
        if (bookThumbs::coverIsFinal(book, THUMB_HEIGHT)) bookThumbs::noteCoverSettled(record);
      }
    }
    (forward ? aheadLast : aheadFirst) = entry;
    // A cover that was made again while it is on screen is painted at once.
    if (made && onScreen(entry)) return false;
  }
  bookThumbs::savePass();
  // Recent can list the opened books alone: that walk says nothing of the rest.
  if (listsWholeLibrary()) {
    coversComplete = true;
    bookThumbs::notePassEnded();
    LOG_DBG("LIB", "Covers checked for %d books in %lu ms", last - first + 1,
            static_cast<unsigned long>(millis() - aheadStartMs));
  }
  return true;
}

// A status line in place of the buttons under the covers while the covers are made.
void LibraryCoversActivity::showPreparing() const {
  const GfxRenderer::PhysicalScope physical(renderer);
  renderer.fillRect(0, CONTROLS_TOP - 2, DESIGN_WIDTH, BUTTON + 4, false);
  textCentered(renderer, Role::Label, DESIGN_WIDTH / 2, centeredBaseline(renderer, Role::Label, CONTROLS_TOP, BUTTON),
               tr(STR_PREPARING_COVERS));
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void LibraryCoversActivity::drawHeader() const {
  text(renderer, Role::Title, SIDE, MAIN_TOP + 52, tr(STR_LIBRARY), true, EpdFontFamily::BOLD);
  // The other view's icon; beside it in the list, search.
  const int buttonX = DESIGN_WIDTH - SIDE - BUTTON;
  const int iconInset = (BUTTON - ICON) / 2;
  drawRoundButton(renderer, buttonX, MAIN_TOP, BUTTON);
  if (view == View::List) {
    drawCarouselIcon(renderer, buttonX + iconInset, MAIN_TOP + iconInset, ICON);
    const int searchX = buttonX - HEADER_BUTTON_GAP - BUTTON;
    drawRoundButton(renderer, searchX, MAIN_TOP, BUTTON);
    drawSearchIcon(renderer, searchX + iconInset, MAIN_TOP + iconInset, ICON);
  } else {
    drawListIcon(renderer, buttonX + iconInset, MAIN_TOP + iconInset, ICON);
  }

  // Sort: the chosen one in bold with a short line under it.
  const int baseline = centeredBaseline(renderer, Role::Body, TABS_TOP, TABS_HEIGHT);
  int left = SIDE;
  for (int i = 0; i < TAB_COUNT; ++i) {
    const char* label = I18N.get(TAB_LABELS[i]);
    const bool active = i == static_cast<int>(sort);
    const int w = width(renderer, Role::Body, label, EpdFontFamily::BOLD);
    text(renderer, Role::Body, left, baseline, label, true, active ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
    if (active) renderer.fillRoundedRect(left, TABS_TOP + TABS_HEIGHT - 4, 28, 4, 2, Color::Black);
    left += w + TAB_GAP;
  }
}

void LibraryCoversActivity::drawCover(const int offset) {
  const RecentBook& book = shown(offset);
  if (book.path.empty()) return;
  const auto box = coverCarousel::box(offset, CAROUSEL_TOP);
  const Rect slot{box.x, box.y, box.width, box.height};
  const bool drawn = offset == 0 ? drawCoverThumb(renderer, book.coverBmpPath, THUMB_HEIGHT, slot)
                                 : drawCoverThumbScaled(renderer, book.coverBmpPath, THUMB_HEIGHT, slot);
  thumbMissing[offset + 1] = !drawn;
  if (drawn) {
    renderer.maskRoundedRectOutsideCorners(box.x, box.y, box.width, box.height, COVER_RADIUS);
    renderer.drawRoundedRect(box.x, box.y, box.width, box.height, 2, COVER_RADIUS, true);
  } else {
    drawTitleCard(book, offset);
  }
}

// A book whose cover is missing or not made yet: its title and author on an
// outlined white card.
void LibraryCoversActivity::drawTitleCard(const RecentBook& book, const int offset) const {
  const auto box = coverCarousel::box(offset, CAROUSEL_TOP);
  renderer.drawRoundedRect(box.x, box.y, box.width, box.height, 2, COVER_RADIUS, true);
  const bool large = offset == 0;
  const int pad = large ? 26 : 20;
  const int room = box.width - 2 * pad;
  // The chosen book's card has large type when the whole title fits with no word cut.
  Role role = large && everyWordFits(renderer, font(Role::Heading), book.title, room) ? Role::Heading : Role::Body;
  const int smallLines = large ? 6 : 5;
  auto lines = renderer.wrappedText(font(role), book.title.c_str(), room, role == Role::Heading ? 4 : smallLines,
                                    EpdFontFamily::BOLD);
  if (role == Role::Heading && std::any_of(lines.begin(), lines.end(), endsWithEllipsis)) {
    role = Role::Body;
    lines = renderer.wrappedText(font(role), book.title.c_str(), room, smallLines, EpdFontFamily::BOLD);
  }
  const int pitch = role == Role::Heading ? 46 : 31;
  int baseline = box.y + pad + pitch - 3;
  for (const auto& line : lines) {
    text(renderer, role, box.x + pad, baseline, line.c_str(), true, EpdFontFamily::BOLD);
    baseline += pitch;
  }
  renderer.fillRect(box.x + pad, box.y + box.height - pad - 42, 24, 2, true);
  if (!book.author.empty()) {
    const auto author = renderer.truncatedText(font(Role::Label), book.author.c_str(), room);
    text(renderer, Role::Label, box.x + pad, box.y + box.height - pad - 8, author.c_str());
  }
}

void LibraryCoversActivity::drawDetails() const {
  const RecentBook& book = shown(0);
  const int cx = DESIGN_WIDTH / 2;
  const auto title = renderer.truncatedText(font(Role::Heading), book.title.c_str(), INNER_WIDTH, EpdFontFamily::BOLD);
  textCentered(renderer, Role::Heading, cx, centeredBaseline(renderer, Role::Heading, TITLE_TOP, TITLE_HEIGHT),
               title.c_str(), true, EpdFontFamily::BOLD);
  if (!book.author.empty()) {
    const auto author = renderer.truncatedText(font(Role::Body), book.author.c_str(), INNER_WIDTH);
    textCentered(renderer, Role::Body, cx, centeredBaseline(renderer, Role::Body, AUTHOR_TOP, AUTHOR_HEIGHT),
                 author.c_str());
  }

  // How far the book is read. A book that was never opened has no saved progress.
  const int percent = std::clamp(chosenProgress, 0, 100);
  const int barX = cx - BAR_WIDTH / 2;
  renderer.drawRoundedRect(barX, BAR_TOP, BAR_WIDTH, BAR_HEIGHT, 2, BAR_HEIGHT / 2, true);
  // A started book shows at least a dot, the shortest fill with round ends.
  const int fill = std::max(BAR_WIDTH * percent / 100, BAR_HEIGHT);
  if (percent > 0) renderer.fillRoundedRect(barX, BAR_TOP, fill, BAR_HEIGHT, BAR_HEIGHT / 2, Color::Black);
  char percentRead[40];
  const char* status = percentRead;
  if (percent <= 0) {
    status = tr(STR_LIBRARY_NOT_STARTED);
  } else if (percent >= 100) {
    status = tr(STR_LIBRARY_FINISHED);
  } else {
    snprintf(percentRead, sizeof(percentRead), tr(STR_LIBRARY_PERCENT_READ), percent);
  }
  textCentered(renderer, Role::Label, cx,
               centeredBaseline(renderer, Role::Label, PROGRESS_LABEL_TOP, PROGRESS_LABEL_HEIGHT), status);
}

// The list's rows: a small cover, the title, the author, and how far the book is read.
void LibraryCoversActivity::drawRows() {
  const int first = pageStart();
  for (int i = 0; i < LIST_ROWS; ++i) {
    const RecentBook& book = nearby[i];
    if (book.path.empty()) continue;
    const int top = LIST_TOP + i * ROW_HEIGHT;
    const Rect cover{SIDE, top + (ROW_HEIGHT - ROW_COVER_HEIGHT) / 2, ROW_COVER_WIDTH, ROW_COVER_HEIGHT};
    const bool drawn = drawCoverThumbScaled(renderer, book.coverBmpPath, THUMB_HEIGHT, cover);
    thumbMissing[i] = !drawn;
    if (drawn) {
      renderer.maskRoundedRectOutsideCorners(cover.x, cover.y, cover.width, cover.height, ROW_COVER_RADIUS);
    } else {
      renderer.fillRect(cover.x + cover.width / 2 - 8, cover.y + cover.height / 2 - 1, 16, 2, true);
    }
    renderer.drawRoundedRect(cover.x, cover.y, cover.width, cover.height, 2, ROW_COVER_RADIUS, true);
    // The chosen row, which the buttons move: a short bar at its left.
    if (first + i == chosen) renderer.fillRoundedRect(SIDE - 22, cover.y + 28, 6, cover.height - 56, 3, Color::Black);

    const int progress = rowProgress[i];
    char percent[8] = "";
    if (progress > 0) snprintf(percent, sizeof(percent), "%d%%", progress);
    const int room = DESIGN_WIDTH - SIDE - ROW_TEXT_LEFT - (percent[0] ? ROW_PROGRESS_ROOM : 0);
    const auto lines = renderer.wrappedText(font(Role::Body), book.title.c_str(), room, 2, EpdFontFamily::BOLD);
    const int authorHeight = book.author.empty() ? 0 : ROW_LINE_PITCH;
    const int textHeight = static_cast<int>(lines.size()) * ROW_LINE_PITCH + authorHeight;
    int baseline = top + (ROW_HEIGHT - textHeight) / 2 + ROW_LINE_PITCH - 8;
    for (const auto& line : lines) {
      text(renderer, Role::Body, ROW_TEXT_LEFT, baseline, line.c_str(), true, EpdFontFamily::BOLD);
      baseline += ROW_LINE_PITCH;
    }
    if (authorHeight) {
      const auto author = renderer.truncatedText(font(Role::Label), book.author.c_str(), room);
      text(renderer, Role::Label, ROW_TEXT_LEFT, baseline, author.c_str());
    }
    if (percent[0]) {
      text(renderer, Role::Label, DESIGN_WIDTH - SIDE - width(renderer, Role::Label, percent),
           centeredBaseline(renderer, Role::Label, top, ROW_HEIGHT), percent);
    }
  }
}

void LibraryCoversActivity::drawControls(const int current, const int count) const {
  char place[24];
  snprintf(place, sizeof(place), "%d / %d", current + 1, count);
  textCentered(renderer, Role::Body, DESIGN_WIDTH / 2, centeredBaseline(renderer, Role::Body, CONTROLS_TOP, BUTTON),
               place, true, EpdFontFamily::BOLD);
  // No button where the list ends.
  if (current > 0) {
    drawRoundButton(renderer, PREVIOUS_X, CONTROLS_TOP, BUTTON);
    drawChevron(renderer, PREVIOUS_X, CONTROLS_TOP, BUTTON, -1);
  }
  if (current + 1 < count) {
    drawRoundButton(renderer, NEXT_X, CONTROLS_TOP, BUTTON);
    drawChevron(renderer, NEXT_X, CONTROLS_TOP, BUTTON, 1);
  }
}

void LibraryCoversActivity::drawEmpty() const {
  const int cx = DESIGN_WIDTH / 2;
  const auto box = coverCarousel::box(0, CAROUSEL_TOP);
  renderer.drawRoundedRect(box.x, box.y, box.width, box.height, 2, COVER_RADIUS, true);
  renderer.fillRect(cx - 12, box.y + box.height / 2 - 1, 24, 2, true);
  // As the list: Recent can be empty while the card holds books that were never opened.
  const bool noneOpened = sort == Sort::Recent && SETTINGS.libraryRecentOpenedOnly != 0 && index.bookCount() > 0;
  const auto lines = renderer.wrappedText(
      font(Role::Body), noneOpened ? tr(STR_LIBRARY_NO_OPENED) : tr(STR_LIBRARY_EMPTY), INNER_WIDTH, 2);
  int baseline = box.y + box.height + 64;
  for (const auto& line : lines) {
    textCentered(renderer, Role::Body, cx, baseline, line.c_str());
    baseline += 34;
  }
}

#endif
