#pragma once

#if CROSSPOINT_MODERN_THEME

#include <cstdint>

class GfxRenderer;

// The Zentalio tab bar: a pill at the bottom of Home and the other top-level screens,
// with the current tab filled in. Panel pixels for the 684 x 1216 portrait screen.
namespace modernTabBar {

enum class Tab : uint8_t { None, Home, Library, Files, Transfer, Extra, Settings };
// The optional tab between Transfer and Settings.
enum class Extra : uint8_t { None, Plugins, Opds };

constexpr int HEIGHT = 104;
constexpr int BOTTOM_MARGIN = 32;
// Logical units a list screen leaves free at the bottom for the bar.
constexpr int RESERVED = 104;

// The marked tab: that of the first screen in the stack. None when the screen on top
// has no bar, and for Home, which draws and routes its own bar. Set by ActivityManager
// on each screen change, with the render lock held. The new screen's bar takes taps
// once it is drawn.
void setCurrent(Tab tab);
Tab current();
// Whether the optional tab exists. Set by ActivityManager from the settings, in the main loop.
void setExtra(Extra extra);
Extra extra();

// Top edge of the bar. Call inside a PhysicalScope.
int top(const GfxRenderer& r);
// Draws the bar with `active` filled in. Call inside a PhysicalScope.
void draw(const GfxRenderer& r, Tab active);
// The tab at a point (panel pixels) of the bar as last drawn; None outside it.
Tab hit(int x, int y);

}  // namespace modernTabBar

#endif
