#pragma once

#if CROSSPOINT_MODERN_THEME

#include <EpdFontFamily.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "ModernFonts.h"

class GfxRenderer;
struct Rect;

// Drawing shared by the Modern screens (Home, Library, sleep). Everything is in panel
// pixels for the 684 x 1216 portrait screen; callers draw inside a GfxRenderer::PhysicalScope.
namespace modernDraw {

using Role = modernFonts::Role;

constexpr int DESIGN_WIDTH = 684;
constexpr int SIDE = 40;
constexpr int INNER_WIDTH = DESIGN_WIDTH - 2 * SIDE;
constexpr int STATUS_TOP = 40;
constexpr int STATUS_HEIGHT = 28;
constexpr int MAIN_TOP = STATUS_TOP + STATUS_HEIGHT + 24;
constexpr int ICON = 32;
// The round buttons beside a screen title.
constexpr int BUTTON = 64;

// True on the 684-wide portrait screen these layouts are made for.
bool fits(const GfxRenderer& r);

int font(Role role);

// Draws text with its baseline at y.
void text(const GfxRenderer& r, Role role, int x, int baseline, const char* value, bool black = true,
          EpdFontFamily::Style style = EpdFontFamily::REGULAR);
int width(const GfxRenderer& r, Role role, const char* value, EpdFontFamily::Style style = EpdFontFamily::REGULAR);
// Baseline that centers a line of the role's capitals in a box.
int centeredBaseline(const GfxRenderer& r, Role role, int top, int height);
void textCentered(const GfxRenderer& r, Role role, int centerX, int baseline, const char* value, bool black = true,
                  EpdFontFamily::Style style = EpdFontFamily::REGULAR);

// A length of time in short form: "<1m", "45m", "2h" or "2h 5m".
void formatDuration(uint32_t seconds, char* out, size_t size);

// The date (when the clock is set) on the left and the battery on the right.
// label, when given, takes the date's place.
void drawStatusRow(const GfxRenderer& r, const char* label = nullptr);

// The Zentalio logo: the brush circle with the wordmark under it, LOGO_HEIGHT tall,
// centered on centerX.
extern const int LOGO_HEIGHT;
void drawLogo(const GfxRenderer& r, int centerX, int top);
// For screens laid out in logical units (boot, sleep): the logo centered across the
// screen with its bottom edge at logicalBottom.
void drawLogoAbove(const GfxRenderer& r, int logicalBottom);
// The small brush circle, MARK_SMALL_WIDTH x MARK_SMALL_HEIGHT, top left corner at (x, y).
extern const int MARK_SMALL_WIDTH;
extern const int MARK_SMALL_HEIGHT;
void drawMarkSmall(const GfxRenderer& r, int x, int y);
// The small circle and the wordmark on one line, MARK_SMALL_HEIGHT tall, centered on centerX.
void drawLogoLine(const GfxRenderer& r, int centerX, int top);

// Draws a 1-bit image at its own size with its top left corner at (x, y): row-major,
// most significant bit first, rows padded to a byte. Set bits are painted black, or
// white when black is false; the other pixels stay.
void drawBits(const GfxRenderer& r, const uint8_t* bits, int width, int height, int x, int y, bool black = true);

// A white rounded square with a thin outline; the caller draws the icon inside.
void drawRoundButton(const GfxRenderer& r, int x, int y, int size);
// A flame in a box of size pixels: the mark of a streak of days.
void drawFlame(const GfxRenderer& r, int x, int y, int size, bool black);

// Draws the book's cover thumb made at thumbHeight into slot, on a white background.
// False when the thumb is missing or unreadable.
bool drawCoverThumb(const GfxRenderer& r, const std::string& coverBmpPath, int thumbHeight, const Rect& slot);
// As drawCoverThumb, with the thumb made at thumbHeight drawn smaller, at slot's
// height: one thumb file serves every size a screen shows the cover at.
bool drawCoverThumbScaled(const GfxRenderer& r, const std::string& coverBmpPath, int thumbHeight, const Rect& slot);

}  // namespace modernDraw

#endif
