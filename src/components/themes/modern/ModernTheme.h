#pragma once

#include "components/themes/lyra/LyraTheme.h"

// Modern: Lyra's drawing with rounder shapes and a black selection pill. Its fonts come
// from ModernFonts, its home from ModernHomeUi, its tab bar from ModernTabBar.
namespace ModernMetrics {
constexpr ThemeMetrics make() {
  ThemeMetrics m = LyraMetrics::values;
  m.listRowHeight = 44;
  m.listWithSubtitleRowHeight = 64;
  m.listRowRadius = 14;
  m.listSelectionStyle = 0;  // filled black pill, white text
  m.headerUnderlineSize = 0;
  m.popupCornerRadius = 16;
  m.controlRadius = 14;
  m.sheetRadius = 20;
  m.capsuleRadius = 20;
  return m;
}
inline constexpr ThemeMetrics values = make();
}  // namespace ModernMetrics

#if CROSSPOINT_MODERN_THEME
class ModernTheme : public LyraTheme {
 public:
  // On a top-level screen the tab bar takes the place of the button hints.
  void drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                       const char* btn4) const override;
};
#endif
