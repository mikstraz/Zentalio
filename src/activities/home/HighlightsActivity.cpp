#include "HighlightsActivity.h"

#if CROSSPOINT_MODERN_THEME

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ClippingStore.h"
#include "MappedInputManager.h"
#include "clippings/HighlightList.h"
#include "components/themes/modern/ModernDraw.h"

using namespace modernDraw;

namespace {

// Layout in panel pixels; the shared measures are in modernDraw.
constexpr int LIST_TOP = MAIN_TOP + BUTTON + 24;
constexpr int ROW_HEIGHT = 236;
constexpr int QUOTE_INDENT = 24;  // from the bar at the row's left edge to the text
constexpr int QUOTE_X = SIDE + QUOTE_INDENT;
constexpr int QUOTE_WIDTH = INNER_WIDTH - QUOTE_INDENT;
constexpr int QUOTE_LINES = 3;
constexpr int QUOTE_PITCH = 46;
constexpr int META_GAP = 20;  // between the book's title and the chapter
constexpr int INDICATOR_HEIGHT = 44;
constexpr int BOTTOM_MARGIN = 32;

// Top edge of the page number. Call inside a PhysicalScope.
int indicatorTop(const GfxRenderer& r) { return r.getScreenHeight() - BOTTOM_MARGIN - INDICATOR_HEIGHT; }

void drawClose(const GfxRenderer& r, const int x, const int y, const int size) {
  r.drawLine(x + size / 4, y + size / 4, x + size * 3 / 4, y + size * 3 / 4, 3, true);
  r.drawLine(x + size / 4, y + size * 3 / 4, x + size * 3 / 4, y + size / 4, 3, true);
}

}  // namespace

void HighlightsActivity::onEnter() {
  Activity::onEnter();
  showPage(0);
}

void HighlightsActivity::showPage(const int target) {
  // Read from the card first; the render lock is held only to measure and swap.
  uint8_t bookOf[ROWS] = {};
  int count = 0;
  size_t loadedBook = highlightList::MAX_BOOKS;
  bool loaded = false;
  for (int slot = 0; slot < ROWS; ++slot) {
    size_t book = 0;
    size_t clippingIndex = 0;
    if (!index.locate(static_cast<size_t>(target * ROWS + slot), book, clippingIndex) || book >= books.size()) break;
    if (book != loadedBook) {
      CLIPPINGS.unload();
      loaded = highlightList::load(books[book]);
      loadedBook = book;
    }
    const auto at = static_cast<size_t>(slot);
    Row& row = staged[at];
    row = Row{};
    bookOf[at] = static_cast<uint8_t>(book);
    previews[at][0] = '\0';
    const Clipping* saved = loaded ? CLIPPINGS.clippingAt(clippingIndex) : nullptr;
    size_t length = 0;
    if (saved && CLIPPINGS.readClippingPreview(clippingIndex, previews[at].data(), previews[at].size(), length)) {
      row.chapter = saved->chapterTitle;
    } else {
      LOG_ERR("HLT", "Cannot read highlight %u of %s", static_cast<unsigned>(clippingIndex), books[book].path.c_str());
    }
    ++count;
  }
  CLIPPINGS.unload();
  {
    RenderLock lock;
    const GfxRenderer::PhysicalScope physical(renderer);
    for (int slot = 0; slot < count; ++slot) {
      const auto at = static_cast<size_t>(slot);
      Row& row = staged[at];
      if (previews[at][0] != '\0') {
        row.lines = renderer.wrappedText(font(Role::Quote), previews[at].data(), QUOTE_WIDTH, QUOTE_LINES,
                                         EpdFontFamily::ITALIC);
      }
      // Under the excerpt: the book's title, then the chapter. When both do not fit, a
      // chapter wider than two fifths of the line keeps at least that much, and the title
      // is cut to the rest.
      const char* bookTitle = books[bookOf[at]].title.c_str();
      const int titleWidth = width(renderer, Role::Label, bookTitle, EpdFontFamily::BOLD);
      int chapterRoom = row.chapter.empty() ? 0 : width(renderer, Role::Label, row.chapter.c_str());
      if (chapterRoom > 0 && titleWidth + META_GAP + chapterRoom > QUOTE_WIDTH) {
        chapterRoom = std::max(std::min(chapterRoom, QUOTE_WIDTH * 2 / 5), QUOTE_WIDTH - META_GAP - titleWidth);
      }
      const int titleRoom = chapterRoom > 0 ? QUOTE_WIDTH - META_GAP - chapterRoom : QUOTE_WIDTH;
      row.title = renderer.truncatedText(font(Role::Label), bookTitle, titleRoom, EpdFontFamily::BOLD);
      if (chapterRoom > 0) {
        row.chapter = renderer.truncatedText(font(Role::Label), row.chapter.c_str(), chapterRoom);
        row.chapterX = static_cast<int16_t>(
            QUOTE_X + width(renderer, Role::Label, row.title.c_str(), EpdFontFamily::BOLD) + META_GAP);
      }
    }
    rows.swap(staged);
    rowCount = count;
    page = target;
  }
  requestUpdate();
}

void HighlightsActivity::turnPage(const int delta) {
  const int target = std::clamp(page + delta, 0, std::max(0, pageCount() - 1));
  if (target == page) return;
  {
    RenderLock lock;
    selected = target * ROWS;
  }
  showPage(target);
}

void HighlightsActivity::select(const int entry) {
  const int count = entryCount();
  if (count == 0) return;
  const int target = (entry + count) % count;
  {
    RenderLock lock;
    selected = target;
    selectionShown = true;
  }
  if (target / ROWS != page) {
    showPage(target / ROWS);
  } else {
    requestUpdate();
  }
}

void HighlightsActivity::pick(const int entry) {
  const int slot = entry - page * ROWS;
  if (slot < 0 || slot >= rowCount || rows[static_cast<size_t>(slot)].lines.empty()) return;
  setResult(PageResult{static_cast<uint32_t>(entry)});
  finish();
}

void HighlightsActivity::loop() {
  using Button = MappedInputManager::Button;
  // Back is first: its swipe from the left edge is also a swipe to the right.
  if (mappedInput.wasReleased(Button::Back)) {
    finish();
    return;
  }
  const auto swipe = mappedInput.wasSwipe();
  int tapX = 0;
  int tapY = 0;
  if (swipe == MappedInputManager::SwipeDir::Left || swipe == MappedInputManager::SwipeDir::Up) {
    turnPage(1);
  } else if (swipe == MappedInputManager::SwipeDir::Right || swipe == MappedInputManager::SwipeDir::Down) {
    turnPage(-1);
  } else if (mappedInput.wasScreenTapped(tapX, tapY)) {
    // Taps arrive in logical units; the screen is laid out in panel pixels.
    const GfxRenderer::PhysicalScope physical(renderer);
    const int x = static_cast<int>(lroundf(static_cast<float>(tapX) * GfxRenderer::uiScale()));
    const int y = static_cast<int>(lroundf(static_cast<float>(tapY) * GfxRenderer::uiScale()));
    if (y < MAIN_TOP - 8) {
      // The status row takes no taps on this screen.
    } else if (y < LIST_TOP - 12) {
      if (x >= DESIGN_WIDTH - SIDE - BUTTON - 16) finish();
    } else if (y >= indicatorTop(renderer) - 8) {
      turnPage(x < DESIGN_WIDTH / 2 ? -1 : 1);
    } else {
      pick(page * ROWS + std::max(0, y - LIST_TOP) / ROW_HEIGHT);
    }
  } else if (mappedInput.wasReleased(Button::Left)) {
    turnPage(-1);
  } else if (mappedInput.wasReleased(Button::Right)) {
    turnPage(1);
  } else if (mappedInput.wasReleased(Button::Down)) {
    select(selectionShown ? selected + 1 : page * ROWS);
  } else if (mappedInput.wasReleased(Button::Up)) {
    select(selectionShown ? selected - 1 : page * ROWS);
  } else if (mappedInput.wasReleased(Button::Confirm)) {
    pick(selectionShown ? selected : page * ROWS);
  }
}

void HighlightsActivity::render(RenderLock&&) {
  const GfxRenderer::PhysicalScope physical(renderer);
  renderer.clearScreen();
  drawStatusRow(renderer);

  // The title steps down a size when a translation is too wide beside the button.
  const char* title = tr(STR_HIGHLIGHTS);
  const int closeX = DESIGN_WIDTH - SIDE - BUTTON;
  const Role titleRole =
      width(renderer, Role::Title, title, EpdFontFamily::BOLD) <= closeX - 16 - SIDE ? Role::Title : Role::Heading;
  text(renderer, titleRole, SIDE, MAIN_TOP + 52, title, true, EpdFontFamily::BOLD);
  drawRoundButton(renderer, closeX, MAIN_TOP, BUTTON);
  drawClose(renderer, closeX + 16, MAIN_TOP + 16, 32);

  for (int slot = 0; slot < rowCount; ++slot) {
    const Row& row = rows[static_cast<size_t>(slot)];
    const int top = LIST_TOP + slot * ROW_HEIGHT;
    const int lineCount = std::max(1, static_cast<int>(row.lines.size()));
    // A bar beside the excerpt, as beside a quotation; wider on the marked row.
    const bool marked = selectionShown && selected == page * ROWS + slot;
    renderer.fillRect(SIDE, top + 26, marked ? 10 : 4, lineCount * QUOTE_PITCH - 6, true);
    int baseline = top + 26 + 32;
    for (const auto& line : row.lines) {
      text(renderer, Role::Quote, QUOTE_X, baseline, line.c_str(), true, EpdFontFamily::ITALIC);
      baseline += QUOTE_PITCH;
    }
    if (row.lines.empty()) baseline += QUOTE_PITCH;

    const int metaBaseline = baseline - QUOTE_PITCH + 44;
    text(renderer, Role::Label, QUOTE_X, metaBaseline, row.title.c_str(), true, EpdFontFamily::BOLD);
    if (row.chapterX > 0) text(renderer, Role::Label, row.chapterX, metaBaseline, row.chapter.c_str());
    // A dotted line between rows.
    if (slot + 1 < rowCount) {
      for (int px = SIDE; px < SIDE + INNER_WIDTH; px += 4) renderer.fillRect(px, top + ROW_HEIGHT - 1, 2, 2, true);
    }
  }

  if (pageCount() > 1) {
    char value[16];
    snprintf(value, sizeof(value), "%d / %d", page + 1, pageCount());
    const int top = indicatorTop(renderer);
    textCentered(renderer, Role::Label, DESIGN_WIDTH / 2,
                 centeredBaseline(renderer, Role::Label, top, INDICATOR_HEIGHT), value);
  }
  renderer.displayBuffer(firstPaint ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  firstPaint = false;
}

#endif
