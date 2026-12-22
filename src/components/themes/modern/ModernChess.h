#pragma once

#include "CrossPointSettings.h"

#if CROSSPOINT_CHESS

#include <cstdint>

#include "chess/ChessCore.h"

class GfxRenderer;

// The chess screens of the Modern theme: the board, the page Home shows, and the parts
// the game (ChessActivity) shares with it. Everything is in panel pixels for the
// 684 x 1216 portrait screen; callers draw inside a GfxRenderer::PhysicalScope.
namespace modernChess {

// The computer's strength: 0 easy, 1 medium, 2 hard.
constexpr int LEVEL_COUNT = 3;
constexpr uint8_t DEFAULT_LEVEL = 1;
// level when it is one of the levels, else DEFAULT_LEVEL: saved state may hold anything.
uint8_t validLevel(uint8_t level);
const char* levelName(uint8_t level);

// Marks drawn over the board. Squares count from a1 = 0 to h8 = 63; -1 for none.
struct Marks {
  int selected = -1;  // the piece picked up
  int lastFrom = -1;  // the last move
  int lastTo = -1;
  const uint8_t* targets = nullptr;  // where the picked piece may go
  int targetCount = 0;
};

// The board with White at the bottom: eight squares of `square` pixels each way from (x, y).
void drawBoard(const GfxRenderer& r, int x, int y, int square, const chess::Position& position,
               const Marks& marks = {});
// The square under a point, or -1 outside the board.
int squareAt(int px, int py, int x, int y, int square);

// What Home's Chess page shows of the saved game.
struct PageState {
  chess::Position position;
  uint16_t plies = 0;
  chess::Result result = chess::Result::Playing;
};

enum class PageHit : uint8_t { None, Level, Play };

// The page, from the title down to bottom.
void drawPage(const GfxRenderer& r, int bottom, const PageState& state, uint8_t level);
// The control under a tap on that page. level is set for PageHit::Level.
PageHit hitPage(int x, int y, int bottom, int& level);

}  // namespace modernChess

#endif
