#include "ModernHomeUi.h"

#if CROSSPOINT_MODERN_THEME

#include <Arduino.h>
#include <Bitmap.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <esp_random.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ClippingStore.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "clippings/HighlightList.h"
#if CROSSPOINT_CHESS
#include <Memory.h>

#include "chess/ChessStore.h"
#endif
#include "components/UITheme.h"
#include "components/icons/recent.h"
#include "components/themes/BaseTheme.h"
#include "components/themes/modern/ModernDraw.h"
#include "components/themes/modern/ModernFonts.h"
#include "components/themes/modern/ModernMeditate.h"
#include "components/themes/modern/ModernTabBar.h"
#include "meditation/MeditationLog.h"
#include "stats/ReadingStats.h"
#include "sync/ReadingSessionLog.h"

using namespace modernDraw;

namespace {

constexpr unsigned long STALE_CHECK_MS = 60 * 1000UL;

// Layout in panel pixels; the shared measures are in modernDraw.
constexpr int DOTS_HEIGHT = 44;
// The round button beside a page's title, and the Highlights page's second one left of it.
constexpr int TOP_BUTTON_GAP = 16;
constexpr int TOP_BUTTON_X = DESIGN_WIDTH - SIDE - BUTTON;
constexpr int LIST_BUTTON_X = TOP_BUTTON_X - TOP_BUTTON_GAP - BUTTON;
constexpr float FULL_TURN = 6.28318531f;

enum class Ink : uint8_t { Solid, Dark, Mid, Faint };

// Ordered patterns for flat areas: fills follow the 1-bit frame on this panel.
bool inked(const Ink ink, const int x, const int y) {
  switch (ink) {
    case Ink::Solid:
      return true;
    case Ink::Dark:
      return (y & 1) == 0 || (x & 1) == 1;
    case Ink::Mid:
      return ((x ^ y) & 1) == 0;
    case Ink::Faint:
      return (x & 3) == 0 && (y & 1) == 0;
  }
  return false;
}

int tabTop(const GfxRenderer& renderer) { return modernTabBar::top(renderer); }
int dotsTop(const GfxRenderer& renderer) { return tabTop(renderer) - 24 - DOTS_HEIGHT; }
int mainBottom(const GfxRenderer& renderer) { return dotsTop(renderer) - 24; }

// Bar labels stay short: "45m", then hours with one decimal.
void formatShortDuration(const uint32_t seconds, char* out, const size_t size) {
  const uint32_t minutes = (seconds + 30) / 60;
  if (minutes == 0 && seconds > 0) {
    snprintf(out, size, "<1m");
  } else if (minutes < 100) {
    snprintf(out, size, "%um", static_cast<unsigned>(minutes));
  } else {
    snprintf(out, size, "%u.%uh", static_cast<unsigned>(minutes / 60), static_cast<unsigned>(minutes % 60 / 6));
  }
}

// Monday first, as the week bars.
const char* shortWeekday(const int mondayIndex) {
  static constexpr StrId names[] = {StrId::STR_WEEKDAY_SHORT_MON, StrId::STR_WEEKDAY_SHORT_TUE,
                                    StrId::STR_WEEKDAY_SHORT_WED, StrId::STR_WEEKDAY_SHORT_THU,
                                    StrId::STR_WEEKDAY_SHORT_FRI, StrId::STR_WEEKDAY_SHORT_SAT,
                                    StrId::STR_WEEKDAY_SHORT_SUN};
  return I18N.get(names[mondayIndex % 7]);
}

uint8_t greetingPartFor(const readingstats::Summary& stats) {
  if (!stats.valid) return 0;
  if (stats.hour < 12) return 1;
  return stats.hour < 18 ? 2 : 3;
}

// A ring segment from 12 o'clock clockwise over `fraction` of the turn, with round ends.
void drawRing(const GfxRenderer& r, const int cx, const int cy, const int radius, const int stroke,
              const float fraction, const Ink ink) {
  const int outer = radius + stroke / 2;
  const int inner = radius - stroke / 2;
  const float sweep = std::clamp(fraction, 0.0f, 1.0f) * FULL_TURN;
  const float capRadius = stroke / 2.0f;
  const float endX = cx + radius * sinf(sweep);
  const float endY = cy - radius * cosf(sweep);
  for (int dy = -outer; dy <= outer; ++dy) {
    for (int dx = -outer; dx <= outer; ++dx) {
      const int d2 = dx * dx + dy * dy;
      if (d2 > outer * outer || d2 < inner * inner) continue;
      const int x = cx + dx;
      const int y = cy + dy;
      bool on = false;
      if (fraction > 0.0f) {
        float angle = atan2f(static_cast<float>(dx), static_cast<float>(-dy));
        if (angle < 0) angle += FULL_TURN;
        on = angle <= sweep;
        if (!on) {
          const float ex = x - endX;
          const float ey = y - endY;
          const float sx = static_cast<float>(dx);
          const float sy = static_cast<float>(dy + radius);
          on = ex * ex + ey * ey <= capRadius * capRadius || sx * sx + sy * sy <= capRadius * capRadius;
        }
      }
      if (on) {
        if (inked(ink, x, y)) r.drawPixel(x, y, true);
      } else if (inked(Ink::Faint, x, y)) {
        r.drawPixel(x, y, true);
      }
    }
  }
}

void fillPattern(const GfxRenderer& r, const int x, const int y, const int w, const int h, const int radius,
                 const Ink ink) {
  if (ink == Ink::Solid) {
    r.fillRoundedRect(x, y, w, h, radius, Color::Black);
    return;
  }
  for (int py = y; py < y + h; ++py) {
    for (int px = x; px < x + w; ++px) {
      // Corner test against the rounded outline.
      const int cxr = px < x + radius ? x + radius : (px >= x + w - radius ? x + w - radius - 1 : px);
      const int cyr = py < y + radius ? y + radius : (py >= y + h - radius ? y + h - radius - 1 : py);
      const int ddx = px - cxr;
      const int ddy = py - cyr;
      if (ddx * ddx + ddy * ddy > radius * radius) continue;
      if (inked(ink, px, py)) r.drawPixel(px, py, true);
    }
  }
}

// Small line icons drawn from shapes, in a box of `size` pixels.
void drawArrowRight(const GfxRenderer& r, const int x, const int y, const int size, const bool black) {
  const int mid = y + size / 2;
  r.drawLine(x + size / 5, mid, x + size * 4 / 5, mid, 3, black);
  r.drawLine(x + size / 2, y + size / 4, x + size * 4 / 5, mid, 3, black);
  r.drawLine(x + size / 2, y + size * 3 / 4, x + size * 4 / 5, mid, 3, black);
}

void drawHeadphones(const GfxRenderer& r, const int x, const int y, const int size) {
  const int cx = x + size / 2;
  const int radius = size * 3 / 8;
  // Headband: upper half of a circle.
  for (int a = 180; a <= 360; a += 3) {
    const float t0 = a * FULL_TURN / 360.0f;
    const float t1 = (a + 3) * FULL_TURN / 360.0f;
    r.drawLine(cx + static_cast<int>(radius * cosf(t0)), y + size / 2 + static_cast<int>(radius * sinf(t0)),
               cx + static_cast<int>(radius * cosf(t1)), y + size / 2 + static_cast<int>(radius * sinf(t1)), 3, true);
  }
  r.fillRoundedRect(cx - radius - 2, y + size / 2, size / 5, size * 3 / 8, 4, Color::Black);
  r.fillRoundedRect(cx + radius + 2 - size / 5, y + size / 2, size / 5, size * 3 / 8, 4, Color::Black);
}

void drawShuffle(const GfxRenderer& r, const int x, const int y, const int size) {
  // Two crossing arrows.
  r.drawLine(x + size / 8, y + size / 4, x + size * 7 / 8, y + size * 3 / 4, 3, true);
  r.drawLine(x + size / 8, y + size * 3 / 4, x + size * 7 / 8, y + size / 4, 3, true);
  r.drawLine(x + size * 5 / 8, y + size / 4, x + size * 7 / 8, y + size / 4, 3, true);
  r.drawLine(x + size * 7 / 8, y + size / 4, x + size * 7 / 8, y + size / 2, 3, true);
  r.drawLine(x + size * 5 / 8, y + size * 3 / 4, x + size * 7 / 8, y + size * 3 / 4, 3, true);
  r.drawLine(x + size * 7 / 8, y + size * 3 / 4, x + size * 7 / 8, y + size / 2, 3, true);
}

void drawList(const GfxRenderer& r, const int x, const int y, const int size) {
  // Three lines, each after a dot.
  for (int row = 1; row <= 3; ++row) {
    const int lineY = y + row * size / 4;
    r.fillRect(x + size / 8, lineY - 1, 3, 3, true);
    r.drawLine(x + size * 3 / 8, lineY, x + size * 7 / 8, lineY, 3, true);
  }
}

void drawPencil(const GfxRenderer& r, const int x, const int y, const int size) {
  r.drawLine(x + size / 4, y + size * 3 / 4, x + size * 3 / 4, y + size / 4, 7, true);
  r.drawLine(x + size / 6, y + size * 5 / 6, x + size / 4, y + size * 3 / 4, 3, true);
  r.drawLine(x + size / 8, y + size * 7 / 8, x + size * 7 / 8, y + size * 7 / 8, 2, true);
}

void drawBook(const GfxRenderer& r, const int x, const int y, const int size) {
  r.drawRoundedRect(x + size / 8, y + size / 8, size * 3 / 4, size * 3 / 4, 3, 4, true);
  r.drawLine(x + size / 2, y + size / 8, x + size / 2, y + size * 7 / 8, 3, true);
}

// Read aloud speaks EPUB books only, on firmware built with it.
bool canReadAloud(const RecentBook* book) {
#if CROSSPOINT_TTS
  return book && FsHelpers::hasEpubExtension(book->path);
#else
  (void)book;
  return false;
#endif
}

}  // namespace

bool ModernHomeUi::fits(const GfxRenderer& renderer) { return modernDraw::fits(renderer); }

void ModernHomeUi::refresh(const std::vector<RecentBook>& books) {
  stats = readingStats::summary(books.empty() ? std::string() : books.front().path);
  meditation = meditationLog::summary();
#if CROSSPOINT_CHESS
  loadChess();
#endif
  statsDay = stats.today;
  greetingPart = greetingPartFor(stats);
  std::vector<std::string> paths;
  paths.reserve(books.size());
  for (const auto& book : books) paths.push_back(book.path);
  if (paths != highlightPaths || !highlight.present) {
    highlightPaths = std::move(paths);
    highlightBooks = books;
    highlightIndex = highlightList::count(highlightBooks);
    loadHighlight(randomHighlight(false));
  }
  lastStaleCheck = millis();
}

bool ModernHomeUi::setHighlightCover(const std::string& coverBmpPath) {
  if (highlight.coverBmpPath == coverBmpPath) return false;
  highlight.coverBmpPath = coverBmpPath;
  return true;
}

bool ModernHomeUi::hasWork(const MappedInputManager& input) const {
  // Keep in step with the inputs handleInput reads.
  using Button = MappedInputManager::Button;
  int x = 0;
  int y = 0;
  return millis() - lastStaleCheck >= STALE_CHECK_MS || input.wasSwipe() != MappedInputManager::SwipeDir::None ||
         input.wasScreenTapped(x, y) || input.wasReleased(Button::Left) || input.wasReleased(Button::Right) ||
         input.wasReleased(Button::Up) || input.wasReleased(Button::Down) || input.wasReleased(Button::Confirm);
}

bool ModernHomeUi::refreshIfStale(const std::vector<RecentBook>& books) {
  if (millis() - lastStaleCheck < STALE_CHECK_MS) return false;
  lastStaleCheck = millis();
  const int64_t now = readingSessionLog::clockNow();
  const int32_t tz = now > 0 ? readingSessionLog::utcOffsetMinutes(now) : 0;
  const bool valid = now > 0;
  readingstats::Summary probe;
  probe.valid = valid;
  probe.hour = valid ? static_cast<uint8_t>(readingstats::localHour(now, tz)) : 0;
  const int32_t day = valid ? readingstats::localDay(now, tz) : 0;
  if (valid == stats.valid && day == statsDay && greetingPartFor(probe) == greetingPart) return false;
  refresh(books);
  return true;
}

void ModernHomeUi::showHighlightAt(const size_t entry) {
  if (entry < highlightIndex.total) loadHighlight(entry);
}

size_t ModernHomeUi::randomHighlight(const bool another) const {
  const size_t total = highlightIndex.total;
  if (total == 0) return SIZE_MAX;
  if (another && total > 1 && highlightPick < total) {
    const size_t pick = esp_random() % (total - 1);
    return pick >= highlightPick ? pick + 1 : pick;  // never the one already shown
  }
  return esp_random() % total;
}

void ModernHomeUi::loadHighlight(const size_t entry) {
  highlight = Highlight{};
  highlightText.clear();
  highlightPick = SIZE_MAX;
  quoteScroll = 0;
  size_t book = 0;
  size_t clippingIndex = 0;
  if (!highlightIndex.locate(entry, book, clippingIndex) || book >= highlightBooks.size()) return;
  const RecentBook& source = highlightBooks[book];
  if (highlightList::load(source)) {
    const Clipping* clipping = CLIPPINGS.clippingAt(clippingIndex);
    std::string body;
    if (clipping && CLIPPINGS.readClippingText(clippingIndex, body) && !body.empty()) {
      highlight.present = true;
      highlightPick = entry;
      highlight.bookPath = source.path;
      highlight.bookTitle = source.title;
      highlight.coverBmpPath = source.coverBmpPath;
      highlight.where = clipping->chapterTitle;
      highlightText = std::move(body);
    }
  }
  CLIPPINGS.unload();
  if (highlight.present) wrapHighlight(highlightText);
}

void ModernHomeUi::wrapHighlight(const std::string& value) {
  constexpr int QUOTE_TEXT_WIDTH = INNER_WIDTH - 2 * 40 - 14;
  constexpr int MAX_LINES = 120;
  const GfxRenderer::PhysicalScope physical(renderer);
  // A highlight across paragraphs keeps a '\n' between them; wrapping splits only at spaces.
  highlight.lines.clear();
  size_t start = 0;
  while (start < value.size() && static_cast<int>(highlight.lines.size()) < MAX_LINES) {
    size_t end = value.find('\n', start);
    if (end == std::string::npos) end = value.size();
    if (end > start) {
      const std::string paragraph = value.substr(start, end - start);
      const int room = MAX_LINES - static_cast<int>(highlight.lines.size());
      auto lines =
          renderer.wrappedText(font(Role::Quote), paragraph.c_str(), QUOTE_TEXT_WIDTH, room, EpdFontFamily::ITALIC);
      for (auto& line : lines) highlight.lines.push_back(std::move(line));
    }
    start = end + 1;
  }
}

int ModernHomeUi::visibleQuoteLines() const {
  // Card inner area between the quote-mark row and the footer (see drawHighlight).
  const int textTop = MAIN_TOP + 64 + 24 + 40 + 72 + 20;
  const int textBottom = mainBottom(renderer) - 32 - 90 - 24 - 2 - 20;
  return std::max(1, (textBottom - textTop) / 54);
}

void ModernHomeUi::render(const RecentBook* book, const int progressPercent) const {
  const GfxRenderer::PhysicalScope physical(renderer);
  drawStatusRow();
  switch (page) {
    case 0:
      drawToday(book, progressPercent);
      break;
    case 1:
      drawHighlight();
      break;
    case 2:
      drawGoals();
      break;
    case 3:
      drawReadingTime();
      break;
#if CROSSPOINT_CHESS
    case PAGE_CHESS:
      drawChess();
      break;
#endif
    default:
      drawMeditate();
      break;
  }
  drawPageDots();
  modernTabBar::draw(renderer, modernTabBar::Tab::Home);
}

void ModernHomeUi::drawStatusRow() const { modernDraw::drawStatusRow(renderer); }

void ModernHomeUi::drawMeditate() const {
  modernMeditate::drawSetup(renderer, mainBottom(renderer), meditation,
                            modernMeditate::validLength(APP_STATE.meditationMinutes), APP_STATE.meditationSound,
                            APP_STATE.meditationIntervalBell);
}

#if CROSSPOINT_CHESS
void ModernHomeUi::drawChess() const {
  modernChess::drawPage(renderer, mainBottom(renderer), chessPage, APP_STATE.chessLevel);
}

void ModernHomeUi::loadChess() {
  chessPage = modernChess::PageState();
  // The whole game is replayed to find its position: about 7 KB, freed on return.
  const auto game = makeUniqueNoThrow<chess::Game>();
  if (!game) {
    LOG_ERR("HOME", "OOM: chess page (%u bytes); showing a new game", static_cast<unsigned>(sizeof(chess::Game)));
    return;
  }
  if (!chessStore::load(*game)) return;
  chessPage.position = game->position();
  chessPage.plies = static_cast<uint16_t>(game->plies());
  chessPage.result = game->result();
}
#endif

void ModernHomeUi::drawPageDots() const {
  const int top = dotsTop(renderer);
  const int cy = top + DOTS_HEIGHT / 2;
  constexpr int DOT = 12;
  constexpr int ACTIVE = 36;
  constexpr int GAP = 18;
  const int total = ACTIVE + (PAGE_COUNT - 1) * (DOT + GAP);
  int x = (DESIGN_WIDTH - total) / 2;
  for (int i = 0; i < PAGE_COUNT; ++i) {
    if (i == page) {
      renderer.fillRoundedRect(x, cy - DOT / 2, ACTIVE, DOT, DOT / 2, Color::Black);
      x += ACTIVE + GAP;
    } else {
      renderer.drawRoundedRect(x, cy - DOT / 2, DOT, DOT, 2, DOT / 2, true);
      x += DOT + GAP;
    }
  }
}

void ModernHomeUi::drawToday(const RecentBook* book, const int progressPercent) const {
  const StrId greetings[] = {StrId::STR_HELLO, StrId::STR_GOOD_MORNING, StrId::STR_GOOD_AFTERNOON,
                             StrId::STR_GOOD_EVENING};
  text(renderer, Role::Title, SIDE, MAIN_TOP + 52, I18N.get(greetings[greetingPart]), true, EpdFontFamily::BOLD);
  // The brush circle where the other pages have their button.
  drawMarkSmall(renderer, DESIGN_WIDTH - SIDE - MARK_SMALL_WIDTH, MAIN_TOP + (BUTTON - MARK_SMALL_HEIGHT) / 2);

  const int areaTop = MAIN_TOP + 64 + 36;
  const int areaBottom = mainBottom(renderer);
  const int cx = DESIGN_WIDTH / 2;
  if (!book) {
    const int top = areaTop + (areaBottom - areaTop - 420) / 2;
    renderer.drawRoundedRect(cx - 140, top, 280, 300, 3, 16, true);
    drawBook(renderer, cx - 48, top + 102, 96);
    textCentered(renderer, Role::Heading, cx, top + 370, tr(STR_NO_BOOK_YET), true, EpdFontFamily::BOLD);
    const auto lines = renderer.wrappedText(font(Role::Body), tr(STR_PICK_A_BOOK), INNER_WIDTH, 2);
    int baseline = top + 414;
    for (const auto& line : lines) {
      textCentered(renderer, Role::Body, cx, baseline, line.c_str());
      baseline += 34;
    }
    return;
  }

  constexpr int COVER_W = 280;
  constexpr int COVER_H = 420;
  constexpr int BLOCK = COVER_H + 28 + 84 + 28 + 54 + 28 + 80;
  const int top = areaTop + std::max(0, (areaBottom - areaTop - BLOCK) / 2);
  const int coverX = cx - COVER_W / 2;
  if (drawCoverThumb(renderer, book->coverBmpPath, COVER_THUMB_HEIGHT, Rect{coverX, top, COVER_W, COVER_H})) {
    renderer.maskRoundedRectOutsideCorners(coverX, top, COVER_W, COVER_H, 16);
    renderer.drawRoundedRect(coverX, top, COVER_W, COVER_H, 2, 16, true);
  } else {
    // No cover image: the title set on a dark card.
    renderer.fillRoundedRect(coverX, top, COVER_W, COVER_H, 16, Color::Black);
    const auto lines =
        renderer.wrappedText(font(Role::Heading), book->title.c_str(), COVER_W - 48, 4, EpdFontFamily::BOLD);
    int baseline = top + 90;
    for (const auto& line : lines) {
      text(renderer, Role::Heading, coverX + 24, baseline, line.c_str(), false, EpdFontFamily::BOLD);
      baseline += 50;
    }
    if (!book->author.empty()) {
      const auto author = renderer.truncatedText(font(Role::Label), book->author.c_str(), COVER_W - 48);
      text(renderer, Role::Label, coverX + 24, top + COVER_H - 30, author.c_str(), false);
    }
  }

  int y = top + COVER_H + 28;
  const auto title = renderer.truncatedText(font(Role::Heading), book->title.c_str(), INNER_WIDTH, EpdFontFamily::BOLD);
  textCentered(renderer, Role::Heading, cx, y + 38, title.c_str(), true, EpdFontFamily::BOLD);
  if (!book->author.empty()) {
    const auto author = renderer.truncatedText(font(Role::Body), book->author.c_str(), INNER_WIDTH);
    textCentered(renderer, Role::Body, cx, y + 76, author.c_str());
  }
  y += 84 + 28;

  // Progress bar with the percentage and the time left at this book's pace.
  const int percent = std::clamp(progressPercent, 0, 100);
  renderer.drawRoundedRect(SIDE, y, INNER_WIDTH, 12, 2, 6, true);
  const int fill = INNER_WIDTH * percent / 100;
  if (fill >= 12) renderer.fillRoundedRect(SIDE, y, fill, 12, 6, Color::Black);
  char value[8];
  snprintf(value, sizeof(value), "%d%%", percent);
  const int rowBaseline = y + 12 + 10 + 24;
  text(renderer, Role::Body, SIDE, rowBaseline, progressPercent >= 0 ? value : "", true, EpdFontFamily::BOLD);
  const uint32_t secondsLeft =
      stats.valid && progressPercent >= 0 ? stats.secondsLeft(static_cast<uint16_t>(percent * 100)) : 0;
  if (secondsLeft > 0) {
    char duration[16];
    formatDuration(secondsLeft, duration, sizeof(duration));
    char left[48];
    snprintf(left, sizeof(left), tr(STR_TIME_LEFT), duration);
    text(renderer, Role::Body, DESIGN_WIDTH - SIDE - width(renderer, Role::Body, left), rowBaseline, left);
  }
  y += 54 + 28;

  // Continue reading, and read aloud where the firmware and the book allow it.
  const bool hasReadAloud = canReadAloud(book);
  const int continueW = hasReadAloud ? INNER_WIDTH - 80 - 16 : INNER_WIDTH;
  renderer.fillRoundedRect(SIDE, y, continueW, 80, 28, Color::Black);
  const char* label = tr(STR_CONTINUE_READING);
  const int labelW = width(renderer, Role::Body, label, EpdFontFamily::BOLD);
  const int labelX = SIDE + (continueW - labelW - 12 - 28) / 2;
  text(renderer, Role::Body, labelX, centeredBaseline(renderer, Role::Body, y, 80), label, false, EpdFontFamily::BOLD);
  drawArrowRight(renderer, labelX + labelW + 12, y + 26, 28, false);
  if (hasReadAloud) {
    const int x = SIDE + continueW + 16;
    drawRoundButton(renderer, x, y, 80);
    drawHeadphones(renderer, x + 24, y + 22, 32);
  }
}

void ModernHomeUi::drawHighlight() const {
  // The title steps down a size when a translation is too wide beside the buttons.
  const char* heading = tr(STR_HIGHLIGHTS);
  const int headingRoom = (highlight.present ? LIST_BUTTON_X - TOP_BUTTON_GAP : DESIGN_WIDTH - SIDE) - SIDE;
  const Role headingRole =
      width(renderer, Role::Title, heading, EpdFontFamily::BOLD) <= headingRoom ? Role::Title : Role::Heading;
  text(renderer, headingRole, SIDE, MAIN_TOP + 52, heading, true, EpdFontFamily::BOLD);
  if (highlight.present) {
    drawRoundButton(renderer, LIST_BUTTON_X, MAIN_TOP, BUTTON);
    drawList(renderer, LIST_BUTTON_X + 16, MAIN_TOP + 16, 32);
    drawRoundButton(renderer, TOP_BUTTON_X, MAIN_TOP, BUTTON);
    drawShuffle(renderer, TOP_BUTTON_X + 16, MAIN_TOP + 16, 32);
  }

  const int cardTop = MAIN_TOP + 64 + 24;
  const int cardBottom = mainBottom(renderer);
  renderer.fillRoundedRect(SIDE, cardTop, INNER_WIDTH, cardBottom - cardTop, 40, Color::Black);
  const int innerX = SIDE + 40;
  const int innerW = INNER_WIDTH - 80;
  // Large opening quote mark.
  text(renderer, Role::FigureL, innerX, cardTop + 40 + 96, "\xE2\x80\x9C", false, EpdFontFamily::BOLD);

  if (!highlight.present) {
    textCentered(renderer, Role::Heading, DESIGN_WIDTH / 2, cardTop + (cardBottom - cardTop) / 2,
                 tr(STR_NO_HIGHLIGHTS_YET), false, EpdFontFamily::BOLD);
    const auto lines = renderer.wrappedText(font(Role::Body), tr(STR_HIGHLIGHT_HINT), innerW, 3);
    int baseline = cardTop + (cardBottom - cardTop) / 2 + 52;
    for (const auto& line : lines) {
      textCentered(renderer, Role::Body, DESIGN_WIDTH / 2, baseline, line.c_str(), false);
      baseline += 34;
    }
    return;
  }

  const int visible = visibleQuoteLines();
  const int lineCount = static_cast<int>(highlight.lines.size());
  if (quoteScroll + visible < lineCount) {
    const char* more = tr(STR_SCROLL_FOR_MORE);
    text(renderer, Role::Label, innerX + innerW - width(renderer, Role::Label, more), cardTop + 40 + 28, more, false);
  }
  const int textTop = cardTop + 40 + 72 + 20;
  int baseline = textTop + 40;
  for (int i = quoteScroll; i < std::min(lineCount, quoteScroll + visible); ++i) {
    text(renderer, Role::Quote, innerX, baseline, highlight.lines[i].c_str(), false, EpdFontFamily::ITALIC);
    baseline += 54;
  }
  if (lineCount > visible) {
    // Scroll position: a white thumb on a dotted track at the card's right edge.
    const int trackX = innerX + innerW - 4;
    const int trackH = visible * 54;
    for (int py = textTop; py < textTop + trackH; py += 4) renderer.fillRect(trackX, py, 4, 2, false);
    const int thumbH = std::max(24, trackH * visible / lineCount);
    const int thumbY = textTop + (trackH - thumbH) * quoteScroll / std::max(1, lineCount - visible);
    renderer.fillRect(trackX, thumbY, 4, thumbH, false);
  }

  // Footer: book cover (or its initial), title and chapter, and the open button.
  constexpr int TILE_W = 54;  // the thumb's 3:5 shape at TILE_H
  constexpr int TILE_H = 90;
  const int footerTop = cardBottom - 32 - TILE_H;
  renderer.fillRect(innerX, footerTop - 24 - 2, innerW, 2, false);
  for (int px = innerX; px < innerX + innerW; px += 2) renderer.drawPixel(px, footerTop - 25, true);
  const std::string& title = highlight.bookTitle;
  if (drawCoverThumb(renderer, highlight.coverBmpPath, HIGHLIGHT_THUMB_HEIGHT,
                     Rect{innerX, footerTop, TILE_W, TILE_H})) {
    renderer.maskRoundedRectOutsideCorners(innerX, footerTop, TILE_W, TILE_H, 8, Color::Black);
  } else {
    char initial[5] = {};
    if (!title.empty()) {
      const auto lead = static_cast<unsigned char>(title[0]);
      const size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
      title.copy(initial, std::min(title.size(), length));
    }
    textCentered(renderer, Role::Heading, innerX + TILE_W / 2, footerTop + 60, initial, false, EpdFontFamily::BOLD);
  }
  renderer.drawRoundedRect(innerX, footerTop, TILE_W, TILE_H, 2, 8, false);
  const int textX = innerX + TILE_W + 20;
  const int textW = innerW - TILE_W - 20 - 20 - 64;
  const auto shownTitle = renderer.truncatedText(font(Role::Body), title.c_str(), textW, EpdFontFamily::BOLD);
  text(renderer, Role::Body, textX, footerTop + 40, shownTitle.c_str(), false, EpdFontFamily::BOLD);
  if (!highlight.where.empty()) {
    const auto where = renderer.truncatedText(font(Role::Label), highlight.where.c_str(), textW);
    text(renderer, Role::Label, textX, footerTop + 72, where.c_str(), false);
  }
  const int openX = innerX + innerW - 64;
  renderer.fillRoundedRect(openX, footerTop + 13, 64, 64, 22, Color::White);
  drawArrowRight(renderer, openX + 16, footerTop + 29, 32, true);
}

void ModernHomeUi::drawNoClock(const int top) const {
  const auto lines =
      renderer.wrappedText(font(Role::Heading), tr(STR_SET_CLOCK_FOR_STATS), INNER_WIDTH, 3, EpdFontFamily::BOLD);
  int baseline = top;
  for (const auto& line : lines) {
    textCentered(renderer, Role::Heading, DESIGN_WIDTH / 2, baseline, line.c_str(), true, EpdFontFamily::BOLD);
    baseline += 52;
  }
}

void ModernHomeUi::drawGoals() const {
  text(renderer, Role::Title, SIDE, MAIN_TOP + 52, tr(STR_READING_GOALS), true, EpdFontFamily::BOLD);
  drawRoundButton(renderer, TOP_BUTTON_X, MAIN_TOP, BUTTON);
  drawPencil(renderer, TOP_BUTTON_X + 16, MAIN_TOP + 16, 32);

  const int areaTop = MAIN_TOP + 64;
  const int areaBottom = mainBottom(renderer);
  if (!stats.valid) {
    drawNoClock(areaTop + (areaBottom - areaTop) / 2);
    return;
  }
  constexpr int RINGS = 420;
  constexpr int LEGEND = 3 * 68 + 2;
  const int top = areaTop + std::max(0, (areaBottom - areaTop - RINGS - 44 - LEGEND) / 2);
  const int cx = DESIGN_WIDTH / 2;
  const int cy = top + RINGS / 2;

  const int bookGoal = std::max<int>(1, SETTINGS.yearlyBookGoal);
  const uint32_t weekGoal = std::max<uint32_t>(1, SETTINGS.weeklyReadingHours) * 3600;
  // The month goal follows the weekly one over this month's days.
  const uint32_t monthGoal = weekGoal * stats.daysInMonth / 7;
  const float fractions[] = {static_cast<float>(stats.booksFinishedThisYear) / bookGoal,
                             static_cast<float>(stats.monthTotal) / monthGoal,
                             static_cast<float>(stats.weekTotal) / weekGoal};
  constexpr Ink inks[] = {Ink::Solid, Ink::Dark, Ink::Mid};
  constexpr int radii[] = {194, 154, 114};
  for (int i = 0; i < 3; ++i) drawRing(renderer, cx, cy, radii[i], 30, fractions[i], inks[i]);

  char figure[8];
  snprintf(figure, sizeof(figure), "%u", static_cast<unsigned>(stats.booksFinishedThisYear));
  textCentered(renderer, Role::FigureL, cx, cy + 16, figure, true, EpdFontFamily::BOLD);
  char ofBooks[32];
  snprintf(ofBooks, sizeof(ofBooks), tr(STR_OF_N_BOOKS), bookGoal);
  textCentered(renderer, Role::Label, cx, cy + 54, ofBooks);

  char books[24];
  snprintf(books, sizeof(books), "%u / %d", static_cast<unsigned>(stats.booksFinishedThisYear), bookGoal);
  char month[32];
  char monthDone[16];
  char monthTarget[16];
  formatDuration(stats.monthTotal, monthDone, sizeof(monthDone));
  formatDuration(monthGoal, monthTarget, sizeof(monthTarget));
  snprintf(month, sizeof(month), "%s / %s", monthDone, monthTarget);
  char week[32];
  char weekDone[16];
  char weekTarget[16];
  formatDuration(stats.weekTotal, weekDone, sizeof(weekDone));
  formatDuration(weekGoal, weekTarget, sizeof(weekTarget));
  snprintf(week, sizeof(week), "%s / %s", weekDone, weekTarget);
  const char* labels[] = {tr(STR_BOOKS_THIS_YEAR), tr(STR_HOURS_THIS_MONTH), tr(STR_HOURS_THIS_WEEK)};
  const char* values[] = {books, month, week};
  int rowTop = top + RINGS + 44;
  for (int i = 0; i < 3; ++i) {
    renderer.fillRect(SIDE, rowTop, INNER_WIDTH, 1, true);
    fillPattern(renderer, SIDE, rowTop + 25, 18, 18, 9, inks[i]);
    if (inks[i] != Ink::Solid) renderer.drawRoundedRect(SIDE, rowTop + 25, 18, 18, 1, 9, true);
    const int baseline = centeredBaseline(renderer, Role::Body, rowTop, 68);
    text(renderer, Role::Body, SIDE + 18 + 16, baseline, labels[i]);
    text(renderer, Role::Body, DESIGN_WIDTH - SIDE - width(renderer, Role::Body, values[i], EpdFontFamily::BOLD),
         baseline, values[i], true, EpdFontFamily::BOLD);
    rowTop += 68;
  }
  renderer.fillRect(SIDE, rowTop, INNER_WIDTH, 1, true);
}

void ModernHomeUi::drawReadingTime() const {
  int y = MAIN_TOP;
  text(renderer, Role::Title, SIDE, y + 52, tr(STR_READING_TIME), true, EpdFontFamily::BOLD);
  y += 64 + 28;

  // Week | Month toggle: black pill on the chosen side.
  renderer.drawRoundedRect(SIDE, y, INNER_WIDTH, 80, 2, 40, true);
  const int half = (INNER_WIDTH - 16) / 2;
  const char* options[] = {tr(STR_WEEK), tr(STR_MONTH)};
  for (int i = 0; i < 2; ++i) {
    const int x = SIDE + 8 + i * half;
    const bool chosen = (i == 1) == showMonth;
    if (chosen) renderer.fillRoundedRect(x, y + 8, half, 64, 32, Color::Black);
    textCentered(renderer, Role::Body, x + half / 2, centeredBaseline(renderer, Role::Body, y + 8, 64), options[i],
                 !chosen, EpdFontFamily::BOLD);
  }
  y += 80 + 28;

  if (!stats.valid) {
    drawNoClock(y + 200);
    return;
  }

  char total[16];
  formatDuration(showMonth ? stats.monthTotal : stats.weekTotal, total, sizeof(total));
  text(renderer, Role::FigureL, SIDE, y + 72, total, true, EpdFontFamily::BOLD);
  text(renderer, Role::Body, SIDE, y + 88 + 2 + 26, showMonth ? tr(STR_THIS_MONTH_SO_FAR) : tr(STR_THIS_WEEK));
  y += 122 + 28;

  // Bars: one per day, today solid, other days dark, days to come a stub.
  constexpr int CHART_H = 280;
  const int count = showMonth ? stats.daysInMonth : 7;
  const uint32_t* seconds = showMonth ? stats.monthSeconds : stats.weekSeconds;
  const int todayIndex = showMonth ? stats.dayOfMonth - 1 : (stats.weekday + 6) % 7;
  uint32_t most = 30 * 60;
  for (int i = 0; i < count; ++i) most = std::max(most, seconds[i]);
  const int maxBar = CHART_H - 30 - 8 - 8 - 28;
  const float step = static_cast<float>(INNER_WIDTH) / count;
  const int barW = showMonth ? std::max(6, static_cast<int>(step) - 8) : 44;
  const int labelBaseline = y + CHART_H - 6;
  for (int i = 0; i < count; ++i) {
    const int colCx = SIDE + static_cast<int>(step * i + step / 2);
    const int barBottom = y + CHART_H - 28 - 8;
    const bool future = i > todayIndex;
    const int h = future || seconds[i] == 0
                      ? 4
                      : std::max(barW / 2 + 2, static_cast<int>(static_cast<uint64_t>(seconds[i]) * maxBar / most));
    const int radius = std::min(barW / 2, 12);
    if (future) {
      renderer.drawRoundedRect(colCx - barW / 2, barBottom - h, barW, h, 1, 2, true);
    } else if (i == todayIndex) {
      renderer.fillRoundedRect(colCx - barW / 2, barBottom - h, barW, h, std::min(radius, h / 2), Color::Black);
    } else {
      fillPattern(renderer, colCx - barW / 2, barBottom - h, barW, h, std::min(radius, h / 2), Ink::Dark);
    }
    if (!showMonth && !future && seconds[i] > 0) {
      char value[12];
      formatShortDuration(seconds[i], value, sizeof(value));
      textCentered(renderer, Role::Label, colCx, barBottom - h - 10, value, true, EpdFontFamily::BOLD);
    }
    // Month view labels every seventh day and today, leaving out a weekly label beside today's.
    const bool labelled = !showMonth || i == todayIndex || (i % 7 == 0 && std::abs(i - todayIndex) > 2);
    if (labelled) {
      char day[8];
      const char* label = day;
      if (showMonth) {
        snprintf(day, sizeof(day), "%d", i + 1);
      } else {
        label = shortWeekday(i);
      }
      textCentered(renderer, Role::Label, colCx, labelBaseline, label, true,
                   i == todayIndex ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
    }
  }
  y += CHART_H + 28;

  // Tiles: streak (dark), average per day so far, books read in the period.
  const int tileW = (INNER_WIDTH - 32) / 3;
  constexpr int TILE_H = 170;
  const int daysSoFar = showMonth ? stats.dayOfMonth : (stats.weekday + 6) % 7 + 1;
  char streak[8];
  snprintf(streak, sizeof(streak), "%u", static_cast<unsigned>(stats.streakDays));
  char average[16];
  formatDuration((showMonth ? stats.monthTotal : stats.weekTotal) / std::max(1, daysSoFar), average, sizeof(average));
  char read[8];
  snprintf(read, sizeof(read), "%u",
           static_cast<unsigned>(showMonth ? stats.booksReadThisMonth : stats.booksReadThisWeek));
  const char* figures[] = {streak, average, read};
  const char* labels[] = {tr(STR_DAY_STREAK), tr(STR_AVG_PER_DAY), tr(STR_BOOKS_READ)};
  for (int i = 0; i < 3; ++i) {
    const int x = SIDE + i * (tileW + 16);
    const bool dark = i == 0;
    if (dark) {
      renderer.fillRoundedRect(x, y, tileW, TILE_H, 32, Color::Black);
      drawFlame(renderer, x + 22, y + 22, ICON, false);
    } else {
      renderer.drawRoundedRect(x, y, tileW, TILE_H, 2, 32, true);
      if (i == 1) {
        renderer.drawIcon(RecentIcon, x + 22, y + 22, ICON);
      } else {
        drawBook(renderer, x + 22, y + 22, ICON);
      }
    }
    text(renderer, Role::FigureS, x + 22, y + TILE_H - 22 - 28 - 8, figures[i], !dark, EpdFontFamily::BOLD);
    text(renderer, Role::Label, x + 22, y + TILE_H - 22 - 6, labels[i], !dark);
  }
}

ModernHomeUi::Action ModernHomeUi::handleInput(MappedInputManager& input, const RecentBook* book, bool& redraw) {
  redraw = false;
  // Hit tests and page measures use the panel pixels the page is drawn in. Taps still
  // arrive in logical units (GfxRenderer::tapToLogical ignores the scope).
  const GfxRenderer::PhysicalScope physical(renderer);
  const auto goPage = [&](const int delta) {
    page = (page + delta + PAGE_COUNT) % PAGE_COUNT;
    redraw = true;
  };
  const auto scrollQuote = [&](const int delta) {
    const int maxScroll = std::max(0, static_cast<int>(highlight.lines.size()) - visibleQuoteLines());
    const int next = std::clamp(quoteScroll + delta, 0, maxScroll);
    if (next != quoteScroll) {
      quoteScroll = next;
      redraw = true;
    }
  };

  const auto swipe = input.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Left) {
    goPage(1);
    return Action::None;
  }
  if (swipe == MappedInputManager::SwipeDir::Right) {
    goPage(-1);
    return Action::None;
  }
  if (page == 1 && (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down)) {
    const int pageLines = std::max(1, visibleQuoteLines() - 1);
    scrollQuote(swipe == MappedInputManager::SwipeDir::Up ? pageLines : -pageLines);
    return Action::None;
  }

  int tapX = 0;
  int tapY = 0;
  if (input.wasScreenTapped(tapX, tapY)) {
    // Taps arrive in logical units.
    const int x = static_cast<int>(lroundf(static_cast<float>(tapX) * GfxRenderer::uiScale()));
    const int y = static_cast<int>(lroundf(static_cast<float>(tapY) * GfxRenderer::uiScale()));
    switch (modernTabBar::hit(x, y)) {
      case modernTabBar::Tab::Home:
        if (page != 0) goPage(-page);
        return Action::None;
      case modernTabBar::Tab::Library:
        return Action::Library;
      case modernTabBar::Tab::Files:
        return Action::Files;
      case modernTabBar::Tab::Transfer:
        return Action::Transfer;
      case modernTabBar::Tab::Extra:
        return Action::Slot;
      case modernTabBar::Tab::Settings:
        return Action::Settings;
      case modernTabBar::Tab::None:
        break;
    }
    if (y >= dotsTop(renderer)) {
      goPage(x < DESIGN_WIDTH / 2 ? -1 : 1);
      return Action::None;
    }
    const bool inButtonRow = y >= MAIN_TOP && y < MAIN_TOP + BUTTON;
    const bool inTopButton = inButtonRow && x >= TOP_BUTTON_X;
    switch (page) {
      case 0:
        if (!book) return Action::Library;
        if (y >= MAIN_TOP + 100) {
          if (canReadAloud(book) && x >= DESIGN_WIDTH - SIDE - 80 && y >= mainBottom(renderer) - 200) {
            return Action::ReadAloud;
          }
          return Action::OpenBook;
        }
        return Action::None;
      case 1:
        if (inTopButton && highlight.present) {
          loadHighlight(randomHighlight(true));
          redraw = true;
          return Action::None;
        }
        // The list button; the gap between the two buttons counts as part of it.
        if (inButtonRow && highlight.present && x >= LIST_BUTTON_X - TOP_BUTTON_GAP / 2) return Action::Highlights;
        if (highlight.present && y >= mainBottom(renderer) - 32 - 90) return Action::OpenHighlightBook;
        if (highlight.present) {
          // Upper half of the card scrolls back, lower half forward.
          const int middle = (MAIN_TOP + 88 + mainBottom(renderer)) / 2;
          const int pageLines = std::max(1, visibleQuoteLines() - 1);
          scrollQuote(y < middle ? -pageLines : pageLines);
        }
        return Action::None;
      case 2:
        return inTopButton ? Action::EditGoals : Action::None;
      case 3:
        if (y >= MAIN_TOP + 92 && y < MAIN_TOP + 92 + 80) {
          const bool month = x >= DESIGN_WIDTH / 2;
          if (month != showMonth) {
            showMonth = month;
            redraw = true;
          }
        }
        return Action::None;
#if CROSSPOINT_CHESS
      case PAGE_CHESS: {
        int level = 0;
        switch (modernChess::hitPage(x, y, mainBottom(renderer), level)) {
          case modernChess::PageHit::Level:
            if (APP_STATE.chessLevel != level) {
              APP_STATE.chessLevel = static_cast<uint8_t>(level);
              redraw = true;
            }
            break;
          case modernChess::PageHit::Play:
            return Action::Chess;
          case modernChess::PageHit::None:
            break;
        }
        return Action::None;
      }
#endif
      default: {
        int length = 0;
        switch (modernMeditate::hitSetup(x, y, mainBottom(renderer), length)) {
          case modernMeditate::SetupHit::Length:
            APP_STATE.meditationMinutes = modernMeditate::LENGTHS[length];
            redraw = true;
            break;
          case modernMeditate::SetupHit::Sound:
            APP_STATE.meditationSound = !APP_STATE.meditationSound;
            redraw = true;
            break;
          case modernMeditate::SetupHit::Interval:
            APP_STATE.meditationIntervalBell = !APP_STATE.meditationIntervalBell;
            redraw = true;
            break;
          case modernMeditate::SetupHit::Start:
            return Action::Meditate;
          case modernMeditate::SetupHit::None:
            break;
        }
        return Action::None;
      }
    }
  }

  // Buttons: front Left/Right turn pages, side buttons scroll a long highlight, Confirm acts.
  if (input.wasReleased(MappedInputManager::Button::Left)) {
    goPage(-1);
    return Action::None;
  }
  if (input.wasReleased(MappedInputManager::Button::Right)) {
    goPage(1);
    return Action::None;
  }
  if (input.wasReleased(MappedInputManager::Button::Up) || input.wasReleased(MappedInputManager::Button::Down)) {
    const bool forward = input.wasReleased(MappedInputManager::Button::Down);
    if (page == 1 && static_cast<int>(highlight.lines.size()) > visibleQuoteLines()) {
      const int pageLines = std::max(1, visibleQuoteLines() - 1);
      scrollQuote(forward ? pageLines : -pageLines);
    } else {
      goPage(forward ? 1 : -1);
    }
    return Action::None;
  }
  if (input.wasReleased(MappedInputManager::Button::Confirm)) {
    switch (page) {
      case 0:
        return book ? Action::OpenBook : Action::Library;
      case 1:
        if (highlight.present) {
          loadHighlight(randomHighlight(true));
          redraw = true;
        }
        return Action::None;
      case 2:
        return Action::EditGoals;
      case 3:
        showMonth = !showMonth;
        redraw = true;
        return Action::None;
#if CROSSPOINT_CHESS
      case PAGE_CHESS:
        return Action::Chess;
#endif
      default:
        return Action::Meditate;
    }
  }
  return Action::None;
}

#endif  // CROSSPOINT_MODERN_THEME
