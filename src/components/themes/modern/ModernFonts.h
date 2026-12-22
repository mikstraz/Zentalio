#pragma once

#include <VectorFontSupport.h>

#include <cstdint>

#include "CrossPointSettings.h"

// Poppins for the Modern theme, embedded in flash (lib/EpdFont/builtinFonts/poppins_ttf.h).
#define CROSSPOINT_MODERN_FONTS (CROSSPOINT_MODERN_THEME && CROSSPOINT_VECTOR_FONTS)

class GfxRenderer;
class EpdFontFamily;

namespace modernFonts {

// Text sizes of the Modern home, in panel pixels: Label 21, Body 25, Quote 35 (italic),
// Heading 40, FigureS 44, Title 56, FigureL 83. Bold draws SemiBold, except in the two
// Figure sizes, where Regular is SemiBold and Bold is Bold.
enum class Role : uint8_t { Label, Body, Quote, Heading, FigureS, Title, FigureL, Count };

#if CROSSPOINT_MODERN_FONTS
// Loads the display sizes and, when replaceUi, puts Poppins in the three UI font slots.
// Glyphs Poppins lacks come from builtinUi (SMALL, UI_10, UI_12). Replaces an earlier install.
void install(GfxRenderer& renderer, const EpdFontFamily* const (&builtinUi)[3], bool replaceUi);
// Removes everything install() added and puts the built-in fonts back in the UI slots.
void uninstall(GfxRenderer& renderer);
#endif

// The font for a role: Poppins while installed, else the closest UI font.
int fontId(Role role);

}  // namespace modernFonts
