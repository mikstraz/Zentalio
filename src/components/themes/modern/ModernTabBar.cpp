#include "ModernTabBar.h"

#if CROSSPOINT_MODERN_THEME

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <atomic>

#include "ModernDraw.h"
#include "components/icons/blocks.h"
#include "components/icons/book.h"
#include "components/icons/folder.h"
#include "components/icons/library.h"
#include "components/icons/settings2.h"
#include "components/icons/transfer.h"

using namespace modernDraw;

namespace modernTabBar {

namespace {

constexpr int MAX_TABS = 6;
constexpr int PILL_INSET = 8;
constexpr int PILL_HEIGHT = HEIGHT - 2 * PILL_INSET;
constexpr int PILL_PAD = 30;
constexpr int LABEL_GAP = 12;

std::atomic<Tab> currentTab{Tab::None};
std::atomic<Extra> extraTab{Extra::None};

// Where the last draw put each tab. The render task writes it and the main loop
// reads it for taps, so each field is atomic.
struct Drawn {
  std::atomic<int16_t> top{0};
  std::atomic<uint8_t> count{0};
  std::atomic<Tab> tabs[MAX_TABS];
  std::atomic<int16_t> right[MAX_TABS];
};
Drawn drawn;

const char* labelFor(const Tab tab) {
  switch (tab) {
    case Tab::Library:
      return tr(STR_LIBRARY);
    case Tab::Files:
      return tr(STR_FILES_TAB);
    case Tab::Transfer:
      return tr(STR_TRANSFER_TAB);
    case Tab::Extra:
      return extraTab.load() == Extra::Plugins ? tr(STR_PLUGINS) : tr(STR_OPDS_BROWSER);
    case Tab::Settings:
      return tr(STR_SETTINGS_TITLE);
    default:
      return tr(STR_HOME_TAB);
  }
}

const uint8_t* iconFor(const Tab tab) {
  switch (tab) {
    case Tab::Library:
      return LibraryIcon;
    case Tab::Files:
      return FolderIcon;
    case Tab::Transfer:
      return TransferIcon;
    case Tab::Extra:
      return extraTab.load() == Extra::Plugins ? BlocksIcon : BookIcon;
    case Tab::Settings:
      return Settings2Icon;
    default:
      return nullptr;  // Home is drawn with lines
  }
}

void drawHouse(const GfxRenderer& r, const int x, const int y, const int size, const bool black) {
  const int left = x + size / 8;
  const int right = x + size * 7 / 8;
  const int eave = y + size * 7 / 16;
  const int bottom = y + size * 7 / 8;
  r.drawLine(left, eave, x + size / 2, y + size / 8, 3, black);
  r.drawLine(x + size / 2, y + size / 8, right, eave, 3, black);
  r.drawLine(left + 2, eave, left + 2, bottom, 3, black);
  r.drawLine(right - 2, eave, right - 2, bottom, 3, black);
  r.drawLine(left + 2, bottom, right - 2, bottom, 3, black);
}

// An icon bitmap in the layout GfxRenderer::drawIcon reads, drawn in white.
void drawIconWhite(const GfxRenderer& r, const uint8_t* bitmap, const int x, const int y, const int size) {
  const int rowBytes = (size + 7) / 8;
  for (int row = 0; row < size; ++row) {
    for (int col = 0; col < size; ++col) {
      const bool ink = ((bitmap[row * rowBytes + (col >> 3)] >> (7 - (col & 7))) & 1) == 0;
      if (ink) r.drawPixel(x + size - 1 - row, y + col, false);
    }
  }
}

void drawTabIcon(const GfxRenderer& r, const Tab tab, const int x, const int y, const bool black) {
  const uint8_t* icon = iconFor(tab);
  if (!icon) {
    drawHouse(r, x, y, ICON, black);
  } else if (black) {
    r.drawIcon(icon, x, y, ICON);
  } else {
    drawIconWhite(r, icon, x, y, ICON);
  }
}

}  // namespace

void setCurrent(const Tab tab) {
  currentTab.store(tab);
  // The last screen's layout is gone: a screen that draws no bar takes no taps for it.
  drawn.count.store(0);
}
Tab current() { return currentTab.load(); }
void setExtra(const Extra extra) { extraTab.store(extra); }
Extra extra() { return extraTab.load(); }

int top(const GfxRenderer& r) { return r.getScreenHeight() - BOTTOM_MARGIN - HEIGHT; }

void draw(const GfxRenderer& r, const Tab active) {
  Tab tabs[MAX_TABS] = {Tab::Home, Tab::Library, Tab::Files, Tab::Transfer};
  int count = 4;
  if (extraTab.load() != Extra::None) tabs[count++] = Tab::Extra;
  tabs[count++] = Tab::Settings;

  const int barTop = top(r);
  r.fillRoundedRect(SIDE, barTop, INNER_WIDTH, HEIGHT, HEIGHT / 2, Color::White);
  r.drawRoundedRect(SIDE, barTop, INNER_WIDTH, HEIGHT, 2, HEIGHT / 2, true);

  // The current tab is a black pill with its name; the others share the rest evenly.
  const int inner = INNER_WIDTH - 2 * PILL_INSET;
  const int minSlot = ICON + 20;
  const int maxLabel = inner - (count - 1) * minSlot - 2 * PILL_PAD - ICON - LABEL_GAP;
  const std::string label =
      r.truncatedText(font(Role::Body), labelFor(active), std::max(0, maxLabel), EpdFontFamily::BOLD);
  // A screen of the optional tab can be open while that tab is not in the bar.
  const bool hasActive = std::find(tabs, tabs + count, active) != tabs + count;
  const int pillW =
      hasActive ? 2 * PILL_PAD + ICON + LABEL_GAP + width(r, Role::Body, label.c_str(), EpdFontFamily::BOLD) : 0;
  const int slotW = (inner - pillW) / (hasActive ? count - 1 : count);
  const int pillY = barTop + PILL_INSET;
  const int iconY = pillY + (PILL_HEIGHT - ICON) / 2;

  int x = SIDE + PILL_INSET;
  for (int i = 0; i < count; ++i) {
    if (tabs[i] == active) {
      r.fillRoundedRect(x, pillY, pillW, PILL_HEIGHT, PILL_HEIGHT / 2, Color::Black);
      drawTabIcon(r, tabs[i], x + PILL_PAD, iconY, false);
      text(r, Role::Body, x + PILL_PAD + ICON + LABEL_GAP, centeredBaseline(r, Role::Body, pillY, PILL_HEIGHT),
           label.c_str(), false, EpdFontFamily::BOLD);
      x += pillW;
    } else {
      drawTabIcon(r, tabs[i], x + (slotW - ICON) / 2, iconY, true);
      x += slotW;
    }
    drawn.tabs[i].store(tabs[i]);
    drawn.right[i].store(static_cast<int16_t>(x));
  }
  drawn.top.store(static_cast<int16_t>(barTop));
  drawn.count.store(static_cast<uint8_t>(count));
}

Tab hit(const int x, const int y) {
  const int count = drawn.count.load();
  // A little above the outline still counts: fingers land high on a bottom bar.
  if (count == 0 || y < drawn.top.load() - 12) return Tab::None;
  for (int i = 0; i < count; ++i) {
    if (x < drawn.right[i].load()) return drawn.tabs[i].load();
  }
  return drawn.tabs[count - 1].load();
}

}  // namespace modernTabBar

#endif
