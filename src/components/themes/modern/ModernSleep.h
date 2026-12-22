#pragma once

#if CROSSPOINT_MODERN_THEME

class GfxRenderer;

// The Modern sleep screen: the book being read with its cover, progress and reading
// figures, and the logo under them.
namespace modernSleep {

// Draws the screen into the frame buffer; the caller refreshes the panel. dark gives
// white on black. False, with nothing drawn, when no book has been opened yet or the
// screen is not the portrait panel the layout is made for.
bool draw(const GfxRenderer& renderer, bool dark);

}  // namespace modernSleep

#endif
