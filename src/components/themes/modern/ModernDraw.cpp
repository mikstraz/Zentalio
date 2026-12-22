#include "ModernDraw.h"

#if CROSSPOINT_MODERN_THEME

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>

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

// One fillRect per run of set bits.
void drawBits(const GfxRenderer& r, const uint8_t* bits, const int width, const int height, const int x, const int y,
              const bool black) {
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
      r.fillRect(x + start, y + row, col - start, 1, black);
    }
  }
}

namespace {
constexpr int LOGO_GAP = 30;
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

// Scales by area and dithers again: each new pixel is the average of the thumb's
// pixels under it, so a dithered cover keeps its tones without the stripes that
// dropping rows and columns makes.
bool drawCoverThumbScaled(const GfxRenderer& r, const std::string& coverBmpPath, const int thumbHeight,
                          const Rect& slot) {
  // A 300 x 450 thumb is 18 KB; a file past this is not one of ours.
  constexpr size_t MAX_FILE_BYTES = 64 * 1024;
  constexpr int FIRST_PIXEL_OFFSET_AT = 10;
  constexpr int HEADER_SIZE_AT = 14;
  if (coverBmpPath.empty() || slot.width <= 0 || slot.height <= 0) return false;
  HalFile file;
  if (!Storage.openFileForRead("UI", UITheme::getCoverThumbPath(coverBmpPath, thumbHeight), file)) return false;
  const size_t fileBytes = file.fileSize();
  Bitmap bitmap(file);
  const bool usable = fileBytes <= MAX_FILE_BYTES && bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.is1Bit() &&
                      bitmap.getWidth() > 0 && bitmap.getHeight() > 0;
  // The whole file in memory for the time of this call: the scaler reads each
  // row several times, and one read is faster than a seek for each.
  auto data = usable ? makeUniqueNoThrow<uint8_t[]>(fileBytes) : nullptr;
  const bool loaded = data && file.seek(0) && file.read(data.get(), fileBytes) == static_cast<int>(fileBytes);
  file.close();
  if (!loaded) return false;

  const int sourceWidth = bitmap.getWidth();
  const int sourceHeight = bitmap.getHeight();
  const size_t rowBytes = static_cast<size_t>(bitmap.getRowBytes());
  const auto le32 = [&](const int at) {
    return static_cast<uint32_t>(data[at]) | static_cast<uint32_t>(data[at + 1]) << 8 |
           static_cast<uint32_t>(data[at + 2]) << 16 | static_cast<uint32_t>(data[at + 3]) << 24;
  };
  const size_t firstPixel = le32(FIRST_PIXEL_OFFSET_AT);
  const size_t palette = HEADER_SIZE_AT + le32(HEADER_SIZE_AT);
  if (palette + 8 > firstPixel || firstPixel + rowBytes * sourceHeight > fileBytes) return false;
  const auto brightness = [&](const int entry) {
    const uint8_t* color = data.get() + palette + 4 * entry;  // blue, green, red
    return color[0] * 29 + color[1] * 150 + color[2] * 77;
  };
  const int whiteBit = brightness(1) >= brightness(0) ? 1 : 0;

  // The thumb was made for a slot `madeFor` pixels high.
  const int madeFor = UITheme::coverThumbPixels(thumbHeight);
  const int width = std::max(1, sourceWidth * slot.height / madeFor);
  const int height = std::max(1, sourceHeight * slot.height / madeFor);
  const int left = slot.x + (slot.width - width) / 2;
  const int top = slot.y + (slot.height - height) / 2;
  // One allocation: the row being built, and two rows of dither error.
  const size_t rowSize = static_cast<size_t>(width) + 2;
  auto rows = makeUniqueNoThrow<int32_t[]>(rowSize * 3);
  if (!rows) return false;
  int32_t* sum = rows.get();
  int32_t* error = sum + rowSize;
  int32_t* nextError = error + rowSize;
  std::fill(error, error + 2 * rowSize, 0);

  r.fillRect(slot.x, slot.y, slot.width, slot.height, false);
  // What shows of the picture: inside the slot and the renderer's clip.
  const auto clip = r.getClipRect();
  const int shownLeft = std::max(slot.x, clip[0]);
  const int shownTop = std::max(slot.y, clip[1]);
  const int shownRight = std::min(slot.x + slot.width, clip[0] + clip[2]);
  const int shownBottom = std::min(slot.y + slot.height, clip[1] + clip[3]);
  const int firstColumn = std::max(0, shownLeft - left);
  const int lastColumn = std::min(width, shownRight - left);
  // Source positions in 1/256 pixel.
  const auto sourceEdge = [](const int i, const int source, const int scaled) { return i * source * 256 / scaled; };
  for (int y = 0; y < height; ++y) {
    const int y0 = sourceEdge(y, sourceHeight, height);
    const int y1 = sourceEdge(y + 1, sourceHeight, height);
    std::fill(sum, sum + rowSize, 0);
    for (int sy = y0 >> 8; sy <= (y1 - 1) >> 8; ++sy) {
      const int weightY = std::min(y1, (sy + 1) << 8) - std::max(y0, sy << 8);
      const uint8_t* row =
          data.get() + firstPixel + rowBytes * static_cast<size_t>(bitmap.isTopDown() ? sy : sourceHeight - 1 - sy);
      for (int x = 0; x < width; ++x) {
        const int x0 = sourceEdge(x, sourceWidth, width);
        const int x1 = sourceEdge(x + 1, sourceWidth, width);
        int white = 0;
        for (int sx = x0 >> 8; sx <= (x1 - 1) >> 8; ++sx) {
          const int bit = (row[sx >> 3] >> (7 - (sx & 7))) & 1;
          if (bit == whiteBit) white += std::min(x1, (sx + 1) << 8) - std::max(x0, sx << 8);
        }
        sum[x] += weightY * (white * 255 / (x1 - x0));
      }
    }
    const int py = top + y;
    const bool rowShown = py >= shownTop && py < shownBottom;
    for (int x = 0; x < width; ++x) {
      // Floyd-Steinberg to black or white.
      const int wanted = sum[x] / (y1 - y0) + error[x + 1] / 16;
      const bool white = wanted >= 128;
      const int rest = wanted - (white ? 255 : 0);
      error[x + 2] += rest * 7;
      nextError[x] += rest * 3;
      nextError[x + 1] += rest * 5;
      nextError[x + 2] += rest;
      if (!white && rowShown && x >= firstColumn && x < lastColumn) r.drawPixel(left + x, py, true);
    }
    std::swap(error, nextError);
    std::fill(nextError, nextError + rowSize, 0);
  }
  // In dark mode the cover stays a positive, as drawBitmap() keeps it.
  r.preserveImagePolarity(left + firstColumn, std::max(top, shownTop), lastColumn - firstColumn,
                          std::min(top + height, shownBottom) - std::max(top, shownTop));
  return true;
}

}  // namespace modernDraw

#endif
