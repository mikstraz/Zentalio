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

#include "CrossPointSettings.h"
#include "LibraryListActivity.h"
#include "components/BookThumbs.h"
#include "components/UITheme.h"
#include "components/themes/BaseTheme.h"
#include "components/themes/modern/ModernDraw.h"
#include "components/themes/modern/ModernTabBar.h"

using namespace modernDraw;

namespace {

// Layout in panel pixels for the 684 x 1216 portrait screen.
constexpr int TABS_TOP = MAIN_TOP + BUTTON + 28;
constexpr int TABS_HEIGHT = 44;
constexpr int TAB_GAP = 36;
constexpr int GRID_TOP = TABS_TOP + TABS_HEIGHT + 28;
constexpr int COVER_W = 185;  // the thumb's 3:5 shape at COVER_H
constexpr int COVER_H = 309;
constexpr int COVER_RADIUS = 12;
constexpr int COL_GAP = (INNER_WIDTH - LibraryCoversActivity::COLUMNS * COVER_W) / (LibraryCoversActivity::COLUMNS - 1);
// Under each cover: one line for the title.
constexpr int TITLE_STRIP = 44;
constexpr int ROW_HEIGHT = COVER_H + TITLE_STRIP;
constexpr int ROW_GAP = 34;
// The page dots sit above the tab bar, where Home has its own.
constexpr int INDICATOR_HEIGHT = 44;
constexpr int INDICATOR_GAP = 24;
constexpr int MAX_DOTS = 9;

int indicatorTop(const GfxRenderer& r) { return modernTabBar::top(r) - INDICATOR_GAP - INDICATOR_HEIGHT; }

constexpr StrId TAB_LABELS[] = {StrId::STR_LIBRARY_TAB_RECENT, StrId::STR_LIBRARY_TAB_TITLE,
                                StrId::STR_LIBRARY_TAB_AUTHOR};
constexpr int TAB_COUNT = 3;

int coverX(const int column) { return SIDE + column * (COVER_W + COL_GAP); }
int coverY(const int row) { return GRID_TOP + row * (ROW_HEIGHT + ROW_GAP); }

void drawListIcon(const GfxRenderer& r, const int x, const int y, const int size) {
  for (int i = 0; i < 3; ++i) {
    const int lineY = y + size / 4 + i * size / 4;
    r.fillRoundedRect(x + size / 8, lineY - 1, size * 3 / 4, 3, 1, Color::Black);
  }
}

}  // namespace

void LibraryCoversActivity::onEnter() {
  Activity::onEnter();
  RenderLock lock(*this);
  // Prune before the index opens so the store's write never overlaps the reader.
  if (RECENT_BOOKS.pruneMissing()) RECENT_BOOKS.saveToFile();
  openIndex(true);
  requestUpdate(true);
}

void LibraryCoversActivity::onExit() {
  index.close();
  pageBooks.clear();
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
  pageDirty = true;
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

int LibraryCoversActivity::entryCount() const {
  if (sort == Sort::Recent && SETTINGS.libraryRecentOpenedOnly != 0) return pinnedTotal;
  const int pinned = pinnedCount();
  return index.bookCount() + (pinned > 0 ? pinned - overlapCount : 0);
}

int LibraryCoversActivity::pageCount() const { return std::max(1, (entryCount() + PER_PAGE - 1) / PER_PAGE); }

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

bool LibraryCoversActivity::bookAt(const int entry, RecentBook& out) {
  out = RecentBook{};
  const int pinned = pinnedCount();
  if (entry < pinned) {
    const auto& books = RECENT_BOOKS.getBooks();
    if (entry >= static_cast<int>(books.size())) return false;
    out = books[static_cast<size_t>(entry)];
    return true;
  }
  // Below the pins, walk past the pinned books' own rows.
  int row = entry - pinned;
  if (pinned > 0) {
    for (int i = 0; i < overlapCount; ++i) {
      if (overlapRows[i] <= row) ++row;
    }
  }
  const uint16_t ordinal = index.ordinalForRow(sortOrder(), static_cast<uint16_t>(row));
  library::ClixRecord record{};
  if (ordinal == 0xFFFF || !index.readRecord(ordinal, record) || !index.readPath(record, out.path)) return false;
  if (!index.readAuthor(record, out.author)) out.author.clear();
  if (!index.readTitle(record, out.title) || out.title.empty()) index.readName(record, out.title);
  if (out.title.empty()) out.title = tr(STR_LIBRARY_UNKNOWN_TITLE);
  return true;
}

void LibraryCoversActivity::loadPage() {
  // The render task runs this: reopen only, never rebuild here.
  if (!index.isOpen()) openIndex(false);
  pageDirty = false;
  page = std::clamp(page, 0, pageCount() - 1);
  pageBooks.clear();
  pageBooks.reserve(PER_PAGE);
  std::fill(std::begin(thumbTried), std::end(thumbTried), false);
  const int first = page * PER_PAGE;
  const int last = std::min(entryCount(), first + PER_PAGE);
  // The list can remove books: keep the selection on a book of this page.
  selected = std::clamp(selected, first, std::max(first, last - 1));
  for (int entry = first; entry < last; ++entry) {
    RecentBook book;
    if (!bookAt(entry, book)) break;
    if (!bookThumbs::failed(book.path)) bookThumbs::resolvePath(book);
    pageBooks.push_back(std::move(book));
  }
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

void LibraryCoversActivity::goPage(const int delta) {
  const int next = std::clamp(page + delta, 0, pageCount() - 1);
  if (next == page) return;
  page = next;
  selected = page * PER_PAGE;
  pageDirty = true;
  requestUpdate();
}

void LibraryCoversActivity::select(const int entry) {
  const int count = entryCount();
  if (count == 0) return;
  selected = (entry + count) % count;
  selectionShown = true;
  if (selected / PER_PAGE != page) {
    page = selected / PER_PAGE;
    pageDirty = true;
  }
  requestUpdate();
}

int LibraryCoversActivity::tabAt(const int x) const {
  int left = SIDE;
  for (int i = 0; i < TAB_COUNT; ++i) {
    const int w = width(renderer, Role::Body, I18N.get(TAB_LABELS[i]), EpdFontFamily::BOLD);
    if (x >= left - TAB_GAP / 2 && x < left + w + TAB_GAP / 2) return i;
    left += w + TAB_GAP;
  }
  return -1;
}

void LibraryCoversActivity::loop() {
  // Input edges last one frame: wait for the lock only on a frame with input.
  if (!hasInput()) return;
  enum class Next : uint8_t { Stay, Home, Book, List };
  Next next = Next::Stay;
  std::string bookPath;
  {
    // A page's thumbs are made under the render lock; this asks that work to give way.
    inputWaiting.store(true);
    RenderLock lock(*this);
    inputWaiting.store(false);
    using Button = MappedInputManager::Button;
    // Hit tests use the panel pixels the screen is drawn in; taps arrive in logical units.
    const GfxRenderer::PhysicalScope physical(renderer);
    const auto openAt = [&](const int entry) {
      const int slot = entry - page * PER_PAGE;
      if (pageDirty || slot < 0 || slot >= static_cast<int>(pageBooks.size())) return;
      bookPath = pageBooks[static_cast<size_t>(slot)].path;
      next = Next::Book;
    };

    const auto swipe = mappedInput.wasSwipe();
    int tapX = 0;
    int tapY = 0;
    // Back is first: its swipe from the left edge is also a swipe to the right.
    if (mappedInput.wasReleased(Button::Back)) {
      next = Next::Home;
    } else if (swipe == MappedInputManager::SwipeDir::Left || swipe == MappedInputManager::SwipeDir::Up) {
      goPage(1);
    } else if (swipe == MappedInputManager::SwipeDir::Right || swipe == MappedInputManager::SwipeDir::Down) {
      goPage(-1);
    } else if (mappedInput.wasScreenTapped(tapX, tapY)) {
      const int x = static_cast<int>(lroundf(static_cast<float>(tapX) * GfxRenderer::uiScale()));
      const int y = static_cast<int>(lroundf(static_cast<float>(tapY) * GfxRenderer::uiScale()));
      if (y < MAIN_TOP - 8) {
        // The status row: ActivityManager opens the light panel from it.
      } else if (y < TABS_TOP - 8) {
        if (x >= DESIGN_WIDTH - SIDE - BUTTON - 16) next = Next::List;
      } else if (y < GRID_TOP - 8) {
        const int tab = tabAt(x);
        if (tab >= 0 && tab != static_cast<int>(sort)) {
          sort = static_cast<Sort>(tab);
          page = 0;
          selected = 0;
          pageDirty = true;
          requestUpdate();
        }
      } else if (y >= indicatorTop(renderer) - 8) {
        goPage(x < DESIGN_WIDTH / 2 ? -1 : 1);
      } else {
        const int column = std::clamp((x - SIDE + COL_GAP / 2) / (COVER_W + COL_GAP), 0, COLUMNS - 1);
        const int row = std::clamp((y - GRID_TOP + ROW_GAP / 2) / (ROW_HEIGHT + ROW_GAP), 0, ROWS - 1);
        openAt(page * PER_PAGE + row * COLUMNS + column);
      }
    } else if (mappedInput.wasReleased(Button::Left)) {
      goPage(-1);
    } else if (mappedInput.wasReleased(Button::Right)) {
      goPage(1);
    } else if (mappedInput.wasReleased(Button::Down)) {
      select(selectionShown ? selected + 1 : page * PER_PAGE);
    } else if (mappedInput.wasReleased(Button::Up)) {
      select(selectionShown ? selected - 1 : page * PER_PAGE);
    } else if (mappedInput.wasReleased(Button::Confirm)) {
      openAt(selectionShown ? selected : page * PER_PAGE);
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
    pageDirty = true;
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
  if (pageDirty) loadPage();
  renderer.clearScreen();
  {
    const GfxRenderer::PhysicalScope physical(renderer);
    drawStatusRow(renderer);
    drawHeader();
    if (pageBooks.empty()) {
      drawEmpty();
    } else {
      for (int slot = 0; slot < static_cast<int>(pageBooks.size()); ++slot) {
        drawCover(slot, coverX(slot % COLUMNS), coverY(slot / COLUMNS));
      }
      drawPageIndicator();
    }
    modernTabBar::draw(renderer, modernTabBar::Tab::Library);
  }
  renderer.displayBuffer(firstPaint ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  firstPaint = false;
  if (makeMissingThumbs()) requestUpdate();
}

bool LibraryCoversActivity::makeMissingThumbs() {
  struct Progress {
    const LibraryCoversActivity& self;
    bool shown;
  } progress{*this, false};
  bool repaint = false;
  for (int slot = 0; slot < static_cast<int>(pageBooks.size()); ++slot) {
    if (!thumbMissing[slot] || thumbTried[slot]) continue;
    // Input or a screen change waits for the render lock: let it in. The next paint
    // goes on from here.
    if (inputWaiting.load() || activityManager.screenChangeWaiting()) return true;
    thumbTried[slot] = true;
    RecentBook& book = pageBooks[static_cast<size_t>(slot)];
    if (bookThumbs::failed(book.path)) continue;
    const bool hadPath = !book.coverBmpPath.empty();
    const bool decoded = bookThumbs::ensure(
        book, THUMB_HEIGHT,
        [](void* user) {
          auto& p = *static_cast<Progress*>(user);
          if (p.shown) return;
          p.shown = true;
          p.self.showPreparing();
        },
        &progress);
    repaint = repaint || decoded || progress.shown || (!hadPath && !book.coverBmpPath.empty());
  }
  return repaint;
}

// A status line in place of the page dots while the covers are made.
void LibraryCoversActivity::showPreparing() const {
  const GfxRenderer::PhysicalScope physical(renderer);
  const int top = indicatorTop(renderer);
  renderer.fillRect(0, top, DESIGN_WIDTH, INDICATOR_HEIGHT, false);
  textCentered(renderer, Role::Label, DESIGN_WIDTH / 2, centeredBaseline(renderer, Role::Label, top, INDICATOR_HEIGHT),
               tr(STR_PREPARING_COVERS));
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void LibraryCoversActivity::drawHeader() const {
  text(renderer, Role::Title, SIDE, MAIN_TOP + 52, tr(STR_LIBRARY), true, EpdFontFamily::BOLD);
  const int buttonX = DESIGN_WIDTH - SIDE - BUTTON;
  drawRoundButton(renderer, buttonX, MAIN_TOP, BUTTON);
  drawListIcon(renderer, buttonX + (BUTTON - ICON) / 2, MAIN_TOP + (BUTTON - ICON) / 2, ICON);

  // Sort: the chosen one in bold with a short line under it.
  const int baseline = centeredBaseline(renderer, Role::Body, TABS_TOP, TABS_HEIGHT);
  int left = SIDE;
  for (int i = 0; i < TAB_COUNT; ++i) {
    const char* label = I18N.get(TAB_LABELS[i]);
    const bool chosen = i == static_cast<int>(sort);
    const int w = width(renderer, Role::Body, label, EpdFontFamily::BOLD);
    text(renderer, Role::Body, left, baseline, label, true, chosen ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
    if (chosen) renderer.fillRoundedRect(left, TABS_TOP + TABS_HEIGHT - 4, 28, 4, 2, Color::Black);
    left += w + TAB_GAP;
  }
}

void LibraryCoversActivity::drawCover(const int slot, const int x, const int y) {
  const RecentBook& book = pageBooks[static_cast<size_t>(slot)];
  const bool drawn = drawCoverThumb(renderer, book.coverBmpPath, THUMB_HEIGHT, Rect{x, y, COVER_W, COVER_H});
  thumbMissing[slot] = !drawn;
  if (drawn) {
    renderer.maskRoundedRectOutsideCorners(x, y, COVER_W, COVER_H, COVER_RADIUS);
    renderer.drawRoundedRect(x, y, COVER_W, COVER_H, 2, COVER_RADIUS, true);
    const auto title = renderer.truncatedText(font(Role::Label), book.title.c_str(), COVER_W);
    text(renderer, Role::Label, x, centeredBaseline(renderer, Role::Label, y + COVER_H + 6, TITLE_STRIP - 6),
         title.c_str());
  } else {
    // The card already carries the title.
    drawTitleCard(book, x, y);
  }
  if (selectionShown && page * PER_PAGE + slot == selected) {
    renderer.drawRoundedRect(x - 9, y - 9, COVER_W + 18, COVER_H + 18, 3, COVER_RADIUS + 8, true);
  }
}

// A book with no cover image: its title and author on an outlined white card.
void LibraryCoversActivity::drawTitleCard(const RecentBook& book, const int x, const int y) const {
  renderer.drawRoundedRect(x, y, COVER_W, COVER_H, 2, COVER_RADIUS, true);
  constexpr int PAD = 16;
  const auto lines =
      renderer.wrappedText(font(Role::Body), book.title.c_str(), COVER_W - 2 * PAD, 5, EpdFontFamily::BOLD);
  int baseline = y + PAD + 28;
  for (const auto& line : lines) {
    text(renderer, Role::Body, x + PAD, baseline, line.c_str(), true, EpdFontFamily::BOLD);
    baseline += 31;
  }
  renderer.fillRect(x + PAD, y + COVER_H - 58, 24, 2, true);
  if (!book.author.empty()) {
    const auto author = renderer.truncatedText(font(Role::Label), book.author.c_str(), COVER_W - 2 * PAD);
    text(renderer, Role::Label, x + PAD, y + COVER_H - PAD - 8, author.c_str());
  }
}

void LibraryCoversActivity::drawPageIndicator() const {
  const int pages = pageCount();
  if (pages <= 1) return;
  const int top = indicatorTop(renderer);
  const int cy = top + INDICATOR_HEIGHT / 2;
  if (pages > MAX_DOTS) {
    char value[16];
    snprintf(value, sizeof(value), "%d / %d", page + 1, pages);
    textCentered(renderer, Role::Label, DESIGN_WIDTH / 2,
                 centeredBaseline(renderer, Role::Label, top, INDICATOR_HEIGHT), value);
    return;
  }
  constexpr int DOT = 12;
  constexpr int ACTIVE = 36;
  constexpr int GAP = 18;
  const int total = ACTIVE + (pages - 1) * (DOT + GAP);
  int x = (DESIGN_WIDTH - total) / 2;
  for (int i = 0; i < pages; ++i) {
    if (i == page) {
      renderer.fillRoundedRect(x, cy - DOT / 2, ACTIVE, DOT, DOT / 2, Color::Black);
      x += ACTIVE + GAP;
    } else {
      renderer.drawRoundedRect(x, cy - DOT / 2, DOT, DOT, 2, DOT / 2, true);
      x += DOT + GAP;
    }
  }
}

void LibraryCoversActivity::drawEmpty() const {
  const int cx = DESIGN_WIDTH / 2;
  const int top = GRID_TOP + 90;
  renderer.drawRoundedRect(cx - COVER_W / 2, top, COVER_W, COVER_H, 2, COVER_RADIUS, true);
  renderer.fillRect(cx - 12, top + COVER_H / 2 - 1, 24, 2, true);
  // As the list: Recent can be empty while the card holds books that were never opened.
  const bool noneOpened = sort == Sort::Recent && SETTINGS.libraryRecentOpenedOnly != 0 && index.bookCount() > 0;
  const auto lines = renderer.wrappedText(
      font(Role::Body), noneOpened ? tr(STR_LIBRARY_NO_OPENED) : tr(STR_LIBRARY_EMPTY), INNER_WIDTH, 2);
  int baseline = top + COVER_H + 64;
  for (const auto& line : lines) {
    textCentered(renderer, Role::Body, cx, baseline, line.c_str());
    baseline += 34;
  }
}

#endif
