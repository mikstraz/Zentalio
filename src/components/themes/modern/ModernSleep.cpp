#include "ModernSleep.h"

#if CROSSPOINT_MODERN_THEME

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "CrossPointSettings.h"
#include "ModernDraw.h"
#include "RecentBooksStore.h"
#include "components/BookThumbs.h"
#include "components/ModernHomeUi.h"
#include "components/themes/BaseTheme.h"
#include "stats/ReadingStats.h"
#include "util/BookProgress.h"

using namespace modernDraw;

namespace {

// Layout in panel pixels for the 684 x 1216 portrait screen.
constexpr int COVER_W = 252;  // the thumb's 3:5 shape at COVER_H
constexpr int COVER_H = 420;
constexpr int COVER_TOP = 112;
constexpr int COVER_RADIUS = 16;
constexpr int BAR_W = 420;
constexpr int BAR_H = 14;
constexpr int LOGO_BOTTOM_MARGIN = 84;

void drawFigure(const GfxRenderer& r, const int centerX, const int top, const char* figure, const char* label) {
  textCentered(r, Role::FigureS, centerX, top + 48, figure, true, EpdFontFamily::BOLD);
  const auto fitted = r.truncatedText(font(Role::Label), label, INNER_WIDTH / 3 - 12);
  textCentered(r, Role::Label, centerX, top + 88, fitted.c_str());
}

}  // namespace

bool modernSleep::draw(const GfxRenderer& renderer, const bool dark) {
  if (!fits(renderer)) return false;
  const auto& books = RECENT_BOOKS.getBooks();
  if (books.empty()) return false;
  // A copy: ensure() fills in the cover path. Home's cover size, so the thumb is
  // usually there already.
  RecentBook book = books.front();
  bookThumbs::ensure(book, ModernHomeUi::COVER_THUMB_HEIGHT);
  const int percent = loadBookProgress(book.path);
  const readingstats::Summary& stats = readingStats::summary(book.path);

  const GfxRenderer::PhysicalScope physical(renderer);
  renderer.clearScreen();
  const int cx = DESIGN_WIDTH / 2;
  const Rect cover{cx - COVER_W / 2, COVER_TOP, COVER_W, COVER_H};

  // Everything but the cover is drawn black on white and inverted for the dark
  // screen; the cover goes on afterwards so it is not inverted with it.
  const bool hasCover = drawCoverThumb(renderer, book.coverBmpPath, ModernHomeUi::COVER_THUMB_HEIGHT, cover);
  if (!hasCover) {
    renderer.drawRoundedRect(cover.x, cover.y, cover.width, cover.height, 2, COVER_RADIUS, true);
    const auto lines =
        renderer.wrappedText(font(Role::Heading), book.title.c_str(), COVER_W - 48, 4, EpdFontFamily::BOLD);
    int baseline = COVER_TOP + 90;
    for (const auto& line : lines) {
      text(renderer, Role::Heading, cover.x + 24, baseline, line.c_str(), true, EpdFontFamily::BOLD);
      baseline += 50;
    }
  }

  int y = COVER_TOP + COVER_H + 64;
  if (hasCover) {
    const auto title =
        renderer.truncatedText(font(Role::Heading), book.title.c_str(), INNER_WIDTH, EpdFontFamily::BOLD);
    textCentered(renderer, Role::Heading, cx, y, title.c_str(), true, EpdFontFamily::BOLD);
    y += 44;
  }
  if (!book.author.empty()) {
    const auto author = renderer.truncatedText(font(Role::Body), book.author.c_str(), INNER_WIDTH);
    textCentered(renderer, Role::Body, cx, y, author.c_str());
  }
  y += 40;

  if (percent >= 0) {
    const int shown = std::min(percent, 100);
    renderer.drawRoundedRect(cx - BAR_W / 2, y, BAR_W, BAR_H, 2, BAR_H / 2, true);
    const int fill = (BAR_W - 8) * shown / 100;
    if (fill > 0) renderer.fillRoundedRect(cx - BAR_W / 2 + 4, y + 4, std::max(fill, 6), BAR_H - 8, 3, Color::Black);
    // Under the bar: how far on the left, the time left at the measured pace on the right.
    char read[8];
    snprintf(read, sizeof(read), "%d%%", shown);
    text(renderer, Role::Body, cx - BAR_W / 2, y + BAR_H + 44, read);
    const uint32_t left = stats.valid ? stats.secondsLeft(static_cast<uint16_t>(shown * 100)) : 0;
    if (left > 0) {
      char duration[16];
      formatDuration(left, duration, sizeof(duration));
      char about[40];
      snprintf(about, sizeof(about), tr(STR_TIME_LEFT), duration);
      text(renderer, Role::Body, cx + BAR_W / 2 - width(renderer, Role::Body, about), y + BAR_H + 44, about);
    }
  }
  y += BAR_H + 44 + 56;

  // Reading figures need the clock; without it the row stays empty.
  if (stats.valid) {
    char today[16];
    formatDuration(stats.weekSeconds[(stats.weekday + 6) % 7], today, sizeof(today));
    char streak[8];
    snprintf(streak, sizeof(streak), "%u", static_cast<unsigned>(stats.streakDays));
    char booksRead[16];
    snprintf(booksRead, sizeof(booksRead), "%u/%u", static_cast<unsigned>(stats.booksFinishedThisYear),
             static_cast<unsigned>(SETTINGS.yearlyBookGoal));
    const int column = INNER_WIDTH / 3;
    drawFigure(renderer, SIDE + column / 2, y, today, tr(STR_TODAY));
    drawFigure(renderer, cx, y, streak, tr(STR_DAY_STREAK));
    drawFigure(renderer, DESIGN_WIDTH - SIDE - column / 2, y, booksRead, tr(STR_BOOKS_THIS_YEAR));
  }

  drawLogoLine(renderer, cx, renderer.getScreenHeight() - LOGO_BOTTOM_MARGIN - MARK_SMALL_HEIGHT);

  if (dark) renderer.invertScreen();
  if (hasCover) {
    drawCoverThumb(renderer, book.coverBmpPath, ModernHomeUi::COVER_THUMB_HEIGHT, cover);
    renderer.maskRoundedRectOutsideCorners(cover.x, cover.y, cover.width, cover.height, COVER_RADIUS,
                                           dark ? Color::Black : Color::White);
    renderer.drawRoundedRect(cover.x, cover.y, cover.width, cover.height, 2, COVER_RADIUS, !dark);
  }
  return true;
}

#endif
