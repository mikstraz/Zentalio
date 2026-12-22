#include "ModernFonts.h"

#include "fontIds.h"

#if CROSSPOINT_MODERN_FONTS

#include <GfxRenderer.h>
#include <Logging.h>
#include <Memory.h>
#include <TtfEpdFont.h>
#include <builtinFonts/poppins_ttf.h>

#include <atomic>
#include <iterator>
#include <memory>

namespace {

constexpr int ROLE_COUNT = static_cast<int>(modernFonts::Role::Count);

struct DisplaySize {
  int fontId;
  uint8_t pointSize;  // at 150 DPI, as the UI font slots
  bool figures;       // Regular = SemiBold, Bold = Bold
  uint32_t cacheBytes;
};
// Ids outside the generated font-id hashes' usual range; checked against the UI ids below.
constexpr DisplaySize kDisplay[ROLE_COUNT] = {
    {0x4D44'0001, 10, false, 24 * 1024},  // Label
    {0x4D44'0002, 12, false, 32 * 1024},  // Body
    {0x4D44'0003, 17, false, 48 * 1024},  // Quote
    {0x4D44'0004, 19, false, 32 * 1024},  // Heading
    {0x4D44'0005, 21, true, 16 * 1024},   // FigureS
    {0x4D44'0006, 27, false, 48 * 1024},  // Title
    {0x4D44'0007, 40, true, 32 * 1024},   // FigureL
};
constexpr int BODY = static_cast<int>(modernFonts::Role::Body);
constexpr int FIGURE_L = static_cast<int>(modernFonts::Role::FigureL);
constexpr int kUiIds[3] = {SMALL_FONT_ID, UI_10_FONT_ID, UI_12_FONT_ID};
// Poppins sets taller lines than Ubuntu, so the slots take a smaller size than the built-ins' 12/15/18.
constexpr uint8_t kUiPointSizes[3] = {11, 14, 16};
constexpr uint16_t MAX_GLYPHS = 384;

static_assert(kDisplay[0].fontId != SMALL_FONT_ID && kDisplay[0].fontId != UI_10_FONT_ID &&
                  kDisplay[0].fontId != UI_12_FONT_ID,
              "Modern font ids must not reuse UI font ids");

std::unique_ptr<TtfEpdFont> displayFonts[ROLE_COUNT];
std::unique_ptr<TtfEpdFont> ui[3];
const EpdFontFamily* const* builtins = nullptr;
std::atomic<bool> glyphLoadFailed{false};
bool displayInstalled = false;
bool uiInstalled = false;

void addTextSources(TtfEpdFont& font) {
  font.addResidentSource(TtfEpdFont::Regular, poppins_regular_ttf, sizeof(poppins_regular_ttf));
  font.addResidentSource(TtfEpdFont::Bold, poppins_semibold_ttf, sizeof(poppins_semibold_ttf));
  font.addResidentSource(TtfEpdFont::Italic, poppins_italic_ttf, sizeof(poppins_italic_ttf));
}

void addFigureSources(TtfEpdFont& font) {
  font.addResidentSource(TtfEpdFont::Regular, poppins_semibold_ttf, sizeof(poppins_semibold_ttf));
  font.addResidentSource(TtfEpdFont::Bold, poppins_bold_ttf, sizeof(poppins_bold_ttf));
}

// A master parses its sources; a variant borrows the master's faces.
std::unique_ptr<TtfEpdFont> loadFont(TtfEpdFont* master, const bool figures, const uint8_t pointSize,
                                     const uint32_t cacheBytes) {
  auto font = makeUniqueNoThrow<TtfEpdFont>();
  if (!font) return nullptr;
  bool ok;
  if (master) {
    ok = font->loadVariantOf(*master, pointSize, /*twoBit=*/true, cacheBytes, MAX_GLYPHS);
  } else {
    figures ? addFigureSources(*font) : addTextSources(*font);
    ok = font->load(pointSize, /*twoBit=*/true, cacheBytes, MAX_GLYPHS);
  }
  if (!ok) return nullptr;
  font->setGlyphLoadFailureFlag(&glyphLoadFailed);
  if (!font->build(" ")) return nullptr;
  return font;
}

void registerFont(GfxRenderer& renderer, const int id, TtfEpdFont& font, const EpdFontFamily* fallback) {
  renderer.removeFont(id);
  auto family = font.family();
  if (fallback) family.setGlyphFallback(fallback);
  family.setGlyphLoadFailureFlag(&glyphLoadFailed);
  renderer.insertFont(id, family);
  renderer.registerTtfFont(id, &font);
}

bool loadDisplay() {
  displayFonts[BODY] = loadFont(nullptr, false, kDisplay[BODY].pointSize, kDisplay[BODY].cacheBytes);
  displayFonts[FIGURE_L] = loadFont(nullptr, true, kDisplay[FIGURE_L].pointSize, kDisplay[FIGURE_L].cacheBytes);
  if (!displayFonts[BODY] || !displayFonts[FIGURE_L]) return false;
  for (int i = 0; i < ROLE_COUNT; ++i) {
    if (displayFonts[i]) continue;
    TtfEpdFont* master = kDisplay[i].figures ? displayFonts[FIGURE_L].get() : displayFonts[BODY].get();
    displayFonts[i] = loadFont(master, kDisplay[i].figures, kDisplay[i].pointSize, kDisplay[i].cacheBytes);
    if (!displayFonts[i]) return false;
  }
  return true;
}

void releaseFonts() {
  // Variants borrow their master's faces, so they go first.
  for (auto& font : ui) font.reset();
  for (int i = 0; i < ROLE_COUNT; ++i) {
    if (i != BODY && i != FIGURE_L) displayFonts[i].reset();
  }
  displayFonts[BODY].reset();
  displayFonts[FIGURE_L].reset();
}

}  // namespace

void modernFonts::install(GfxRenderer& renderer, const EpdFontFamily* const (&builtinUi)[3], const bool replaceUi) {
  uninstall(renderer);
  builtins = builtinUi;
  glyphLoadFailed.store(false, std::memory_order_relaxed);
  if (!loadDisplay()) {
    LOG_ERR("MODF", "Poppins failed to load; using the built-in fonts");
    releaseFonts();
    return;
  }
  if (replaceUi) {
    for (int i = 0; i < 3; ++i) {
      ui[i] = loadFont(displayFonts[BODY].get(), false, kUiPointSizes[i], 32 * 1024);
      if (!ui[i]) {
        LOG_ERR("MODF", "Poppins UI size %u failed; keeping the built-in UI fonts", kUiPointSizes[i]);
        for (auto& font : ui) font.reset();
        break;
      }
    }
  }
  for (int i = 0; i < ROLE_COUNT; ++i) registerFont(renderer, kDisplay[i].fontId, *displayFonts[i], builtinUi[2]);
  displayInstalled = true;
  if (ui[0]) {
    for (int i = 0; i < 3; ++i) registerFont(renderer, kUiIds[i], *ui[i], builtinUi[i]);
    uiInstalled = true;
  }
  LOG_DBG("MODF", "Poppins installed%s", uiInstalled ? " (UI fonts too)" : "");
}

void modernFonts::uninstall(GfxRenderer& renderer) {
  if (uiInstalled) {
    for (int i = 0; i < 3; ++i) {
      renderer.unregisterTtfFont(kUiIds[i]);
      renderer.removeFont(kUiIds[i]);
      renderer.insertFont(kUiIds[i], *builtins[i]);
    }
    uiInstalled = false;
  }
  if (displayInstalled) {
    for (const auto& size : kDisplay) {
      renderer.unregisterTtfFont(size.fontId);
      renderer.removeFont(size.fontId);
    }
    displayInstalled = false;
  }
  releaseFonts();
}

int modernFonts::fontId(const Role role) {
  const int index = static_cast<int>(role);
  if (displayInstalled && index < ROLE_COUNT) return kDisplay[index].fontId;
  switch (role) {
    case Role::Label:
      return SMALL_FONT_ID;
    case Role::Body:
      return UI_10_FONT_ID;
    default:
      return UI_12_FONT_ID;
  }
}

#else

int modernFonts::fontId(const Role role) {
  return role == Role::Label ? SMALL_FONT_ID : role == Role::Body ? UI_10_FONT_ID : UI_12_FONT_ID;
}

#endif  // CROSSPOINT_MODERN_FONTS
