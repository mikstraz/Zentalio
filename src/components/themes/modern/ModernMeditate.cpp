#include "ModernMeditate.h"

#if CROSSPOINT_MODERN_THEME

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ModernDraw.h"
#include "meditation/MeditationLogCore.h"

using namespace modernDraw;

// The speaker works only in builds with read aloud, so only they show the sound
// tiles. -DCROSSPOINT_MEDITATION_SOUND=1 shows them in another build, to look at the
// page in the desktop simulator.
#ifndef CROSSPOINT_MEDITATION_SOUND
#if CROSSPOINT_TTS
#define CROSSPOINT_MEDITATION_SOUND 1
#else
#define CROSSPOINT_MEDITATION_SOUND 0
#endif
#endif

namespace {

constexpr bool HAS_SOUND = CROSSPOINT_MEDITATION_SOUND;

constexpr float FULL_TURN = 6.28318531f;
// Pixels between two ring segments, measured along the middle of the stroke.
constexpr int RING_GAP = 10;
constexpr int SETUP_RING_RADIUS = 150;
constexpr int SETUP_RING_STROKE = 26;

constexpr int HEADER = 100;  // the title and the line of figures under it
constexpr int GAP = 20;
constexpr int CHIP_HEIGHT = 72;
constexpr int CHIP_GAP = 12;
constexpr int TILE_HEIGHT = 136;
constexpr int TILE_GAP = 16;
constexpr int TILE_COUNT = 3;
constexpr int TILE_RADIUS = 32;
constexpr int TILE_PADDING = 20;
constexpr int TILE_ICON = 30;
constexpr int BUTTON_RADIUS = 28;
constexpr int GLYPH = 24;

struct SetupLayout {
  int ringCenterY;
  int chipsTop;
  int tilesTop;
  int startTop;
};

// Controls sit on the bottom edge; the ring takes the room left under the header.
SetupLayout layoutFor(const int bottom) {
  SetupLayout l{};
  l.startTop = bottom - modernMeditate::BUTTON_HEIGHT;
  l.tilesTop = HAS_SOUND ? l.startTop - GAP - TILE_HEIGHT : l.startTop;
  l.chipsTop = l.tilesTop - GAP - CHIP_HEIGHT;
  const int ringTop = MAIN_TOP + HEADER + GAP;
  l.ringCenterY = ringTop + (l.chipsTop - GAP - ringTop) / 2;
  return l;
}

// Left edge of column i of `count` columns across the inner width; i == count gives the
// edge one gap past the last column.
int columnX(const int i, const int count, const int gap) { return SIDE + i * (INNER_WIDTH + gap) / count; }
int columnWidth(const int i, const int count, const int gap) {
  return columnX(i + 1, count, gap) - gap - columnX(i, count, gap);
}
int columnAt(const int x, const int count, const int gap) {
  return std::clamp((x - SIDE) * count / (INNER_WIDTH + gap), 0, count - 1);
}

void fillCircle(const GfxRenderer& r, const int cx, const int cy, const int radius, const bool black) {
  r.fillRoundedRect(cx - radius, cy - radius, 2 * radius, 2 * radius, radius, black ? Color::Black : Color::White);
}

void drawClock(const GfxRenderer& r, const int x, const int y, const int size, const bool black) {
  const int cx = x + size / 2;
  const int cy = y + size / 2;
  r.drawRoundedRect(x, y, size, size, 2, size / 2, black);
  r.drawLine(cx, cy, cx, y + size / 4, 2, black);
  r.drawLine(cx, cy, cx + size / 5, cy + size / 8, 2, black);
}

void drawBell(const GfxRenderer& r, const int x, const int y, const int size, const bool black) {
  const int cx = x + size / 2;
  // The dome, the flared body, then the clapper under the rim.
  fillCircle(r, cx, y + size * 3 / 10, size / 5, black);
  const int xs[] = {cx - size / 5,      cx + size / 5,      cx + size * 3 / 10,
                    cx + size * 9 / 20, cx - size * 9 / 20, cx - size * 3 / 10};
  const int ys[] = {y + size * 3 / 10, y + size * 3 / 10, y + size * 13 / 20,
                    y + size * 4 / 5,  y + size * 4 / 5,  y + size * 13 / 20};
  r.fillPolygon(xs, ys, 6, black);
  fillCircle(r, cx, y + size * 9 / 10, std::max(2, size / 10), black);
}

// Four bars of a sound level meter.
void drawSound(const GfxRenderer& r, const int x, const int y, const int size, const bool black) {
  constexpr int heights[] = {40, 90, 60, 30};  // percent of size
  const int bar = std::max(3, size / 8);
  const int step = (size - bar) / 3;
  for (int i = 0; i < 4; ++i) {
    const int h = size * heights[i] / 100;
    r.fillRoundedRect(x + i * step, y + (size - h) / 2, bar, h, bar / 2, black ? Color::Black : Color::White);
  }
}

void drawTileIcon(const GfxRenderer& r, const modernMeditate::TileIcon icon, const int x, const int y,
                  const bool black) {
  switch (icon) {
    case modernMeditate::TileIcon::Sound:
      drawSound(r, x, y, TILE_ICON, black);
      break;
    case modernMeditate::TileIcon::Bell:
      drawBell(r, x, y, TILE_ICON, black);
      break;
    case modernMeditate::TileIcon::Flame:
      drawFlame(r, x, y, TILE_ICON, black);
      break;
    case modernMeditate::TileIcon::Clock:
      drawClock(r, x, y, TILE_ICON, black);
      break;
  }
}

void drawGlyph(const GfxRenderer& r, const modernMeditate::Glyph glyph, const int x, const int y, const bool black) {
  const Color color = black ? Color::Black : Color::White;
  switch (glyph) {
    case modernMeditate::Glyph::Play: {
      const int xs[] = {x + 4, x + GLYPH - 2, x + 4};
      const int ys[] = {y + 1, y + GLYPH / 2, y + GLYPH - 1};
      r.fillPolygon(xs, ys, 3, black);
      break;
    }
    case modernMeditate::Glyph::Pause:
      r.fillRoundedRect(x + 4, y + 2, 6, GLYPH - 4, 2, color);
      r.fillRoundedRect(x + 14, y + 2, 6, GLYPH - 4, 2, color);
      break;
    case modernMeditate::Glyph::Stop:
      r.fillRoundedRect(x + 3, y + 3, GLYPH - 6, GLYPH - 6, 3, color);
      break;
    case modernMeditate::Glyph::None:
      break;
  }
}

}  // namespace

uint8_t modernMeditate::validLength(const uint8_t minutes) {
  for (const uint8_t length : LENGTHS) {
    if (length == minutes) return minutes;
  }
  return DEFAULT_MINUTES;
}

void modernMeditate::drawSegmentRing(const GfxRenderer& r, const int cx, const int cy, const int radius,
                                     const int stroke, const int segments, const int filled) {
  const int count = std::max(1, segments);
  const int outer = radius + stroke / 2;
  const int inner = radius - stroke / 2;
  const float segmentAngle = FULL_TURN / static_cast<float>(count);
  const float halfGap = count > 1 ? RING_GAP / (2.0f * static_cast<float>(radius)) : 0.0f;
  for (int dy = -outer; dy <= outer; ++dy) {
    for (int dx = -outer; dx <= outer; ++dx) {
      const int d2 = dx * dx + dy * dy;
      if (d2 > outer * outer || d2 < inner * inner) continue;
      float angle = atan2f(static_cast<float>(dx), static_cast<float>(-dy));
      if (angle < 0) angle += FULL_TURN;
      const int index = std::min(count - 1, static_cast<int>(angle / segmentAngle));
      const float within = angle - static_cast<float>(index) * segmentAngle;
      if (within < halfGap || within > segmentAngle - halfGap) continue;
      const int x = cx + dx;
      const int y = cy + dy;
      // A quarter of the pixels for a segment still to come.
      if (index < filled || ((x & 1) == 0 && (y & 1) == 0)) r.drawPixel(x, y, true);
    }
  }
}

void modernMeditate::drawCheck(const GfxRenderer& r, const int cx, const int cy) {
  r.drawLine(cx - 48, cy + 2, cx - 14, cy + 36, 18, true);
  r.drawLine(cx - 14, cy + 36, cx + 52, cy - 34, 18, true);
}

void modernMeditate::drawButton(const GfxRenderer& r, const int x, const int y, const int w, const char* label,
                                const bool filled, const Glyph glyph) {
  if (filled) {
    r.fillRoundedRect(x, y, w, BUTTON_HEIGHT, BUTTON_RADIUS, Color::Black);
  } else {
    r.fillRoundedRect(x, y, w, BUTTON_HEIGHT, BUTTON_RADIUS, Color::White);
    r.drawRoundedRect(x, y, w, BUTTON_HEIGHT, 2, BUTTON_RADIUS, true);
  }
  const int glyphWidth = glyph == Glyph::None ? 0 : GLYPH + 12;
  const auto fitted = r.truncatedText(font(Role::Body), label, w - 48 - glyphWidth, EpdFontFamily::BOLD);
  int textX = x + (w - glyphWidth - width(r, Role::Body, fitted.c_str(), EpdFontFamily::BOLD)) / 2;
  drawGlyph(r, glyph, textX, y + (BUTTON_HEIGHT - GLYPH) / 2, !filled);
  textX += glyphWidth;
  text(r, Role::Body, textX, centeredBaseline(r, Role::Body, y, BUTTON_HEIGHT), fitted.c_str(), !filled,
       EpdFontFamily::BOLD);
}

void modernMeditate::drawTile(const GfxRenderer& r, const int x, const int y, const int w, const int h,
                              const bool filled, const TileIcon icon, const Role valueRole, const char* value,
                              const char* label) {
  if (filled) {
    r.fillRoundedRect(x, y, w, h, TILE_RADIUS, Color::Black);
  } else {
    r.drawRoundedRect(x, y, w, h, 2, TILE_RADIUS, true);
  }
  drawTileIcon(r, icon, x + TILE_PADDING, y + TILE_PADDING, !filled);
  const int inner = w - 2 * TILE_PADDING;
  const auto fittedLabel = r.truncatedText(font(Role::Label), label, inner);
  const int labelBaseline = y + h - TILE_PADDING - 4;
  text(r, Role::Label, x + TILE_PADDING, labelBaseline, fittedLabel.c_str(), !filled);
  const auto fittedValue = r.truncatedText(font(valueRole), value, inner, EpdFontFamily::BOLD);
  text(r, valueRole, x + TILE_PADDING, labelBaseline - 30, fittedValue.c_str(), !filled, EpdFontFamily::BOLD);
}

void modernMeditate::drawSetup(const GfxRenderer& r, const int bottom, const meditationlog::Summary& log,
                               const uint8_t minutes, const bool calmSound, const bool intervalBell) {
  const SetupLayout l = layoutFor(bottom);
  text(r, Role::Title, SIDE, MAIN_TOP + 52, tr(STR_MEDITATE), true, EpdFontFamily::BOLD);

  // Under the title: the streak of days and this week's minutes. They need the clock.
  if (log.valid) {
    const int baseline = MAIN_TOP + 92;
    constexpr int SMALL_ICON = 26;
    int x = SIDE;
    const auto figure = [&](const unsigned value, const char* label) {
      char number[12];
      snprintf(number, sizeof(number), "%u", value);
      x += SMALL_ICON + 8;
      text(r, Role::Body, x, baseline, number, true, EpdFontFamily::BOLD);
      x += width(r, Role::Body, number, EpdFontFamily::BOLD) + 8;
      const auto fitted = r.truncatedText(font(Role::Body), label, std::max(0, DESIGN_WIDTH - SIDE - x));
      text(r, Role::Body, x, baseline, fitted.c_str());
      x += width(r, Role::Body, fitted.c_str()) + 28;
    };
    drawFlame(r, x, baseline - SMALL_ICON + 4, SMALL_ICON, true);
    figure(log.streakDays, tr(STR_DAY_STREAK));
    drawClock(r, x, baseline - SMALL_ICON + 4, SMALL_ICON, true);
    figure(static_cast<unsigned>(log.weekMinutes), tr(STR_MINUTES_THIS_WEEK));
  }

  // The session as a ring: one segment for each minute.
  const int cx = DESIGN_WIDTH / 2;
  drawSegmentRing(r, cx, l.ringCenterY, SETUP_RING_RADIUS, SETUP_RING_STROKE, minutes, minutes);
  char number[8];
  snprintf(number, sizeof(number), "%u", static_cast<unsigned>(minutes));
  textCentered(r, Role::FigureL, cx, l.ringCenterY + 20, number, true, EpdFontFamily::BOLD);
  textCentered(r, Role::Label, cx, l.ringCenterY + 58, tr(STR_MINUTES));

  for (int i = 0; i < LENGTH_COUNT; ++i) {
    const int x = columnX(i, LENGTH_COUNT, CHIP_GAP);
    const int w = columnWidth(i, LENGTH_COUNT, CHIP_GAP);
    const bool chosen = LENGTHS[i] == minutes;
    if (chosen) {
      r.fillRoundedRect(x, l.chipsTop, w, CHIP_HEIGHT, CHIP_HEIGHT / 2, Color::Black);
    } else {
      r.drawRoundedRect(x, l.chipsTop, w, CHIP_HEIGHT, 2, CHIP_HEIGHT / 2, true);
    }
    char label[32];
    snprintf(label, sizeof(label), tr(STR_N_MIN), static_cast<int>(LENGTHS[i]));
    const auto fitted = r.truncatedText(font(Role::Body), label, w - 12);
    textCentered(r, Role::Body, x + w / 2, centeredBaseline(r, Role::Body, l.chipsTop, CHIP_HEIGHT), fitted.c_str(),
                 !chosen);
  }

  if (HAS_SOUND) {
    char interval[32];
    snprintf(interval, sizeof(interval), tr(STR_N_MIN), static_cast<int>(INTERVAL_MINUTES));
    const struct {
      bool on;
      TileIcon icon;
      const char* value;
      const char* label;
    } tiles[TILE_COUNT] = {
        {calmSound, TileIcon::Sound, calmSound ? tr(STR_STATE_ON) : tr(STR_STATE_OFF), tr(STR_CALM_SOUND)},
        {intervalBell, TileIcon::Bell, intervalBell ? interval : tr(STR_STATE_OFF), tr(STR_INTERVAL_BELL)},
        {false, TileIcon::Bell, tr(STR_THREE_RINGS), tr(STR_END_BELL)},
    };
    for (int i = 0; i < TILE_COUNT; ++i) {
      drawTile(r, columnX(i, TILE_COUNT, TILE_GAP), l.tilesTop, columnWidth(i, TILE_COUNT, TILE_GAP), TILE_HEIGHT,
               tiles[i].on, tiles[i].icon, Role::Body, tiles[i].value, tiles[i].label);
    }
  }

  drawButton(r, SIDE, l.startTop, INNER_WIDTH, tr(STR_MEDITATE_START), true, Glyph::Play);
}

modernMeditate::SetupHit modernMeditate::hitSetup(const int x, const int y, const int bottom, int& lengthIndex) {
  const SetupLayout l = layoutFor(bottom);
  if (x < SIDE - 8 || x >= DESIGN_WIDTH - SIDE + 8) return SetupHit::None;
  if (y >= l.startTop - GAP / 2 && y < bottom + GAP / 2) return SetupHit::Start;
  if (HAS_SOUND && y >= l.tilesTop - GAP / 2 && y < l.tilesTop + TILE_HEIGHT + GAP / 2) {
    switch (columnAt(x, TILE_COUNT, TILE_GAP)) {
      case 0:
        return SetupHit::Sound;
      case 1:
        return SetupHit::Interval;
      default:
        return SetupHit::None;  // the end bell always rings
    }
  }
  if (y >= l.chipsTop - GAP / 2 && y < l.chipsTop + CHIP_HEIGHT + GAP / 2) {
    lengthIndex = columnAt(x, LENGTH_COUNT, CHIP_GAP);
    return SetupHit::Length;
  }
  return SetupHit::None;
}

#endif
