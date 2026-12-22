#include "ModernTheme.h"

#if CROSSPOINT_MODERN_THEME

#include <GfxRenderer.h>

#include "ModernTabBar.h"

void ModernTheme::drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                  const char* btn4) const {
  const modernTabBar::Tab tab = modernTabBar::current();
  if (tab == modernTabBar::Tab::None) {
    LyraTheme::drawButtonHints(renderer, btn1, btn2, btn3, btn4);
    return;
  }
  const GfxRenderer::PhysicalScope physical(renderer);
  modernTabBar::draw(renderer, tab);
}

#endif
