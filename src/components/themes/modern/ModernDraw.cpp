#include "ModernDraw.h"

#if CROSSPOINT_MODERN_THEME

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "components/UITheme.h"
#include "components/themes/BaseTheme.h"
#include "images/ZentalioLogo.h"
#include "stats/ReadingStatsCore.h"
#include "sync/ReadingSessionLog.h"

namespace modernDraw {

bool fits(const GfxRenderer& r) {
  const GfxRenderer::PhysicalScope physical(r);
  return r.getScreenWidth() == DESIGN_WIDTH && r.getScreenHeight() > r.getScreenWidth();
}

int font(const Role role) { return modernFonts::fontId(role); }

void text(const GfxRenderer& r, const Role role, const int x, const int baseline, const char* value, const bool black,
          const EpdFontFamily::Style style) {
  r.drawText(font(role), x, baseline - r.getFontAscenderSize(font(role)), value, black, style);
}

int width(const GfxRenderer& r, const Role role, const char* value, const EpdFontFamily::Style style) {
  return r.getTextWidth(font(role), value, style);
}

int centeredBaseline(const GfxRenderer& r, const Role role, const int top, const int height) {
  const int ascender = r.getFontAscenderSize(font(role));
  // Poppins capital letters are about 0.7 of the ascender tall.
  return top + (height + ascender * 7 / 10) / 2;
}

void textCentered(const GfxRenderer& r, const Role role, const int centerX, const int baseline, const char* value,
                  const bool black, const EpdFontFamily::Style style) {
  text(r, role, centerX - width(r, role, value, style) / 2, baseline, value, black, style);
}

namespace {
const char* weekdayName(const int weekday) {  // 0 = Sunday
  static constexpr StrId names[] = {
      StrId::STR_WEEKDAY_SUNDAY,   StrId::STR_WEEKDAY_MONDAY, StrId::STR_WEEKDAY_TUESDAY, StrId::STR_WEEKDAY_WEDNESDAY,
      StrId::STR_WEEKDAY_THURSDAY, StrId::STR_WEEKDAY_FRIDAY, StrId::STR_WEEKDAY_SATURDAY};
  return I18N.get(names[weekday % 7]);
}

const char* monthName(const int month) {  // 1 = January
  static constexpr StrId names[] = {StrId::STR_MONTH_JANUARY, StrId::STR_MONTH_FEBRUARY, StrId::STR_MONTH_MARCH,
                                    StrId::STR_MONTH_APRIL,   StrId::STR_MONTH_MAY,      StrId::STR_MONTH_JUNE,
                                    StrId::STR_MONTH_JULY,    StrId::STR_MONTH_AUGUST,   StrId::STR_MONTH_SEPTEMBER,
                                    StrId::STR_MONTH_OCTOBER, StrId::STR_MONTH_NOVEMBER, StrId::STR_MONTH_DECEMBER};
  return I18N.get(names[(month + 11) % 12]);
}
}  // namespace

void formatDuration(const uint32_t seconds, char* out, const size_t size) {
  const uint32_t minutes = (seconds + 30) / 60;
  if (minutes == 0 && seconds > 0) {
    snprintf(out, size, "<1m");
  } else if (minutes < 60) {
    snprintf(out, size, "%um", static_cast<unsigned>(minutes));
  } else if (minutes % 60 == 0) {
    snprintf(out, size, "%uh", static_cast<unsigned>(minutes / 60));
  } else {
    snprintf(out, size, "%uh %um", static_cast<unsigned>(minutes / 60), static_cast<unsigned>(minutes % 60));
  }
}

void drawStatusRow(const GfxRenderer& r, const char* label) {
  const int baseline = centeredBaseline(r, Role::Label, STATUS_TOP, STATUS_HEIGHT);
  char left[64] = "";
  const int64_t now = label ? 0 : readingSessionLog::clockNow();
  if (label) {
    snprintf(left, sizeof(left), "%s", label);
  } else if (now > 0) {
    const int32_t today = readingstats::localDay(now, readingSessionLog::utcOffsetMinutes(now));
    int year = 0;
    unsigned month = 0;
    unsigned day = 0;
    readingstats::civilFromDays(today, year, month, day);
    snprintf(left, sizeof(left), "%s %u %s", weekdayName(readingstats::weekdayFromDays(today)), day,
             monthName(static_cast<int>(month)));
  }
  if (left[0]) {
    for (char* c = left; *c; ++c) {
      if (static_cast<unsigned char>(*c) < 0x80) *c = static_cast<char>(toupper(static_cast<unsigned char>(*c)));
    }
    text(r, Role::Label, SIDE, baseline, left, true, EpdFontFamily::BOLD);
  }
  // Battery: outline, tip and a fill for the charge, then the percentage.
  const uint16_t percent = std::min<uint16_t>(100, powerManager.getBatteryPercentage());
  char value[8];
  snprintf(value, sizeof(value), "%u%%", static_cast<unsigned>(percent));
  const int valueWidth = width(r, Role::Label, value, EpdFontFamily::BOLD);
  const int right = DESIGN_WIDTH - SIDE;
  text(r, Role::Label, right - valueWidth, baseline, value, true, EpdFontFamily::BOLD);
  const int bodyW = 30;
  const int bodyH = 16;
  const int bx = right - valueWidth - 10 - bodyW - 4;
  const int by = STATUS_TOP + (STATUS_HEIGHT - bodyH) / 2;
  r.drawRoundedRect(bx, by, bodyW, bodyH, 2, 4, true);
  r.fillRect(bx + bodyW + 1, by + 5, 3, bodyH - 10, true);
  const int fill = (bodyW - 8) * percent / 100;
  if (fill > 0) r.fillRect(bx + 4, by + 4, fill, bodyH - 8, true);
}

void drawFlame(const GfxRenderer& r, const int x, const int y, const int size, const bool black) {
  const int xs[] = {x + size / 2, x + size * 3 / 4, x + size * 13 / 16, x + size / 2, x + size * 3 / 16, x + size / 4};
  const int ys[] = {y + size / 10,      y + size * 2 / 5, y + size * 3 / 4,
                    y + size * 15 / 16, y + size * 3 / 4, y + size * 2 / 5};
  r.fillPolygon(xs, ys, 6, black);
}

void drawLogoAbove(const GfxRenderer& r, const int logicalBottom) {
  const int bottom = static_cast<int>(lroundf(static_cast<float>(logicalBottom) * GfxRenderer::uiScale()));
  const GfxRenderer::PhysicalScope physical(r);
  drawLogo(r, r.getScreenWidth() / 2, bottom - LOGO_HEIGHT);
}

void drawRoundButton(const GfxRenderer& r, const int x, const int y, const int size) {
  const int radius = size * 11 / 32;
  r.fillRoundedRect(x, y, size, size, radius, Color::White);
  r.drawRoundedRect(x, y, size, size, 2, radius, true);
}

namespace {
constexpr int LOGO_GAP = 30;

// Draws a 1-bit image (row-major, most significant bit first, 1 = ink) at its own
// size, one fillRect per run of ink.
void drawBits(const GfxRenderer& r, const uint8_t* bits, const int width, const int height, const int x, const int y) {
  const int rowBytes = (width + 7) / 8;
  for (int row = 0; row < height; ++row) {
    const uint8_t* line = bits + row * rowBytes;
    int col = 0;
    while (col < width) {
      if (line[col >> 3] == 0) {
        col = (col | 7) + 1;  // a blank byte
        continue;
      }
      if (((line[col >> 3] >> (7 - (col & 7))) & 1) == 0) {
        ++col;
        continue;
      }
      const int start = col;
      while (col < width && ((line[col >> 3] >> (7 - (col & 7))) & 1) != 0) ++col;
      r.fillRect(x + start, y + row, col - start, 1, true);
    }
  }
}
}  // namespace

const int LOGO_HEIGHT = ZentalioMarkHeight + LOGO_GAP + ZentalioWordmarkHeight;
const int MARK_SMALL_WIDTH = ZentalioMarkSmallWidth;
const int MARK_SMALL_HEIGHT = ZentalioMarkSmallHeight;

void drawLogo(const GfxRenderer& r, const int centerX, const int top) {
  drawBits(r, ZentalioMark, ZentalioMarkWidth, ZentalioMarkHeight, centerX - ZentalioMarkWidth / 2, top);
  drawBits(r, ZentalioWordmark, ZentalioWordmarkWidth, ZentalioWordmarkHeight, centerX - ZentalioWordmarkWidth / 2,
           top + ZentalioMarkHeight + LOGO_GAP);
}

void drawMarkSmall(const GfxRenderer& r, const int x, const int y) {
  drawBits(r, ZentalioMarkSmall, ZentalioMarkSmallWidth, ZentalioMarkSmallHeight, x, y);
}

void drawLogoLine(const GfxRenderer& r, const int centerX, const int top) {
  constexpr int GAP = 22;
  const int left = centerX - (ZentalioMarkSmallWidth + GAP + ZentalioWordmarkWidth) / 2;
  drawMarkSmall(r, left, top);
  drawBits(r, ZentalioWordmark, ZentalioWordmarkWidth, ZentalioWordmarkHeight, left + ZentalioMarkSmallWidth + GAP,
           top + (ZentalioMarkSmallHeight - ZentalioWordmarkHeight) / 2);
}

bool drawCoverThumb(const GfxRenderer& r, const std::string& coverBmpPath, const int thumbHeight, const Rect& slot) {
  if (coverBmpPath.empty()) return false;
  HalFile file;
  if (!Storage.openFileForRead("UI", UITheme::getCoverThumbPath(coverBmpPath, thumbHeight), file)) return false;
  Bitmap bitmap(file);
  bool drawn = false;
  if (bitmap.parseHeaders() == BmpReaderError::Ok) {
    // The thumb draws only its black pixels: clear the slot to white first.
    r.fillRect(slot.x, slot.y, slot.width, slot.height, false);
    drawn = BaseTheme::drawCoverThumbFill(r, bitmap, slot);
  }
  file.close();
  return drawn;
}

}  // namespace modernDraw

#endif
