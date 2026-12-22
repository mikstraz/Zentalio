#pragma once

#if CROSSPOINT_MODERN_THEME

#include <cstdint>

#include "ModernFonts.h"

class GfxRenderer;
namespace meditationlog {
struct Summary;
}

// The Meditate screens of the Modern theme: the setup page Home shows, and the parts
// the timer (MeditationActivity) shares with it. Everything is in panel pixels for the
// 684 x 1216 portrait screen; callers draw inside a GfxRenderer::PhysicalScope.
namespace modernMeditate {

// Session lengths in minutes, one chip each.
constexpr uint8_t LENGTHS[] = {5, 10, 15, 20, 30};
constexpr int LENGTH_COUNT = sizeof(LENGTHS);
constexpr uint8_t DEFAULT_MINUTES = 10;
// Minutes between interval bells.
constexpr uint8_t INTERVAL_MINUTES = 5;
constexpr int BUTTON_HEIGHT = 80;

enum class Glyph : uint8_t { None, Play, Pause, Stop };
enum class TileIcon : uint8_t { Sound, Bell, Flame, Clock };
enum class SetupHit : uint8_t { None, Length, Sound, Interval, Start };

// minutes when it is one of LENGTHS, else DEFAULT_MINUTES: saved state may hold anything.
uint8_t validLength(uint8_t minutes);

// A ring of equal segments, clockwise from 12 o'clock: the first `filled` are solid, the
// others faint.
void drawSegmentRing(const GfxRenderer& r, int cx, int cy, int radius, int stroke, int segments, int filled);
// A check mark for a ring of the setup size, centered on (cx, cy).
void drawCheck(const GfxRenderer& r, int cx, int cy);
// A wide button BUTTON_HEIGHT tall: black with white text, or outlined.
void drawButton(const GfxRenderer& r, int x, int y, int w, const char* label, bool filled, Glyph glyph = Glyph::None);
// A rounded tile with an icon at the top and a value over its label at the bottom.
void drawTile(const GfxRenderer& r, int x, int y, int w, int h, bool filled, TileIcon icon, modernFonts::Role valueRole,
              const char* value, const char* label);

// The setup page, from the title down to bottom.
void drawSetup(const GfxRenderer& r, int bottom, const meditationlog::Summary& log, uint8_t minutes, bool calmSound,
               bool intervalBell);
// The control under a tap on that page. lengthIndex is set for SetupHit::Length.
SetupHit hitSetup(int x, int y, int bottom, int& lengthIndex);

}  // namespace modernMeditate

#endif
