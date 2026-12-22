#include "ModernChess.h"

#if CROSSPOINT_CHESS

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <initializer_list>

#include "ModernDraw.h"
#include "ModernMeditate.h"
#include "images/ChessPieces.h"

using namespace modernDraw;

namespace {

constexpr int GAP = 16;
constexpr int CHIP_HEIGHT = 56;
constexpr int CHIP_GAP = 12;
constexpr int CHIP_WIDTH = (INNER_WIDTH - (modernChess::LEVEL_COUNT - 1) * CHIP_GAP) / modernChess::LEVEL_COUNT;
constexpr int PAGE_BOARD_TOP = MAIN_TOP + 116;
constexpr int PAGE_SQUARE_MAX = 75;
constexpr int PAGE_BOARD_GAP = 24;

struct PageLayout {
  int boardX;
  int boardTop;
  int square;
  int chipsTop;
  int buttonTop;
};

PageLayout layoutFor(const int bottom) {
  PageLayout l;
  l.buttonTop = bottom - modernMeditate::BUTTON_HEIGHT;
  l.chipsTop = l.buttonTop - GAP - CHIP_HEIGHT;
  l.boardTop = PAGE_BOARD_TOP;
  // The pieces are ChessPieceSize wide: a smaller square would cut them.
  l.square = std::clamp((l.chipsTop - PAGE_BOARD_GAP - l.boardTop) / 8, ChessPieceSize, PAGE_SQUARE_MAX);
  l.boardX = (DESIGN_WIDTH - 8 * l.square) / 2;
  return l;
}

// A dark square: one pixel in four, on the grid of the whole screen so that
// neighboring squares line up.
void shadeSquare(const GfxRenderer& r, const int left, const int top, const int size) {
  for (int y = top + (top & 1); y < top + size; y += 2) {
    for (int x = left + (left & 1); x < left + size; x += 2) r.drawPixel(x, y, true);
  }
}

void drawPiece(const GfxRenderer& r, const uint8_t piece, const int left, const int top, const int square) {
  const int type = piece & chess::TYPE_MASK;
  if (type == chess::None) return;
  const int image = ((piece & chess::BLACK) ? 6 : 0) + type - 1;
  const int inset = (square - ChessPieceSize) / 2;
  // White under the piece first, so it stands clear of a dark square.
  drawBits(r, ChessPieceMask[image], ChessPieceSize, ChessPieceSize, left + inset, top + inset, false);
  drawBits(r, ChessPieceInk[image], ChessPieceSize, ChessPieceSize, left + inset, top + inset, true);
}

}  // namespace

uint8_t modernChess::validLevel(const uint8_t level) { return level < LEVEL_COUNT ? level : DEFAULT_LEVEL; }

const char* modernChess::levelName(const uint8_t level) {
  switch (validLevel(level)) {
    case 0:
      return tr(STR_CHESS_EASY);
    case 2:
      return tr(STR_CHESS_HARD);
    default:
      return tr(STR_CHESS_MEDIUM);
  }
}

void modernChess::drawBoard(const GfxRenderer& r, const int x, const int y, const int square,
                            const chess::Position& position, const Marks& marks) {
  const auto leftOf = [&](const int index) { return x + (index & 7) * square; };
  const auto topOf = [&](const int index) { return y + (7 - (index >> 3)) * square; };

  for (int index = 0; index < 64; ++index) {
    // a1 is a dark square.
    if ((((index & 7) + (index >> 3)) & 1) == 0) shadeSquare(r, leftOf(index), topOf(index), square);
  }
  r.drawRect(x - 2, y - 2, 8 * square + 4, 8 * square + 4, 2, true);

  // The last move: a thin frame on both of its squares.
  for (const int index : {marks.lastFrom, marks.lastTo}) {
    if (index >= 0 && index < 64) r.drawRect(leftOf(index) + 3, topOf(index) + 3, square - 6, square - 6, 2, true);
  }
  for (int index = 0; index < 64; ++index) drawPiece(r, position.at(index), leftOf(index), topOf(index), square);
  // The piece picked up: a thick frame.
  if (marks.selected >= 0 && marks.selected < 64) {
    r.drawRect(leftOf(marks.selected), topOf(marks.selected), square, square, 6, true);
  }
  // Where it may go: a dot on an empty square, a ring around a piece it can take.
  for (int i = 0; i < marks.targetCount; ++i) {
    const int index = marks.targets[i];
    if (index >= 64) continue;
    if (position.at(index) == 0) {
      constexpr int DOT = 22;
      r.fillRoundedRect(leftOf(index) + (square - DOT) / 2, topOf(index) + (square - DOT) / 2, DOT, DOT, DOT / 2,
                        Color::Black);
    } else {
      r.drawRoundedRect(leftOf(index) + 2, topOf(index) + 2, square - 4, square - 4, 5, 18, true);
    }
  }
}

int modernChess::squareAt(const int px, const int py, const int x, const int y, const int square) {
  if (px < x || py < y || px >= x + 8 * square || py >= y + 8 * square) return -1;
  const int file = (px - x) / square;
  const int rank = 7 - (py - y) / square;
  return rank * 8 + file;
}

void modernChess::drawPage(const GfxRenderer& r, const int bottom, const PageState& state, const uint8_t level) {
  const PageLayout l = layoutFor(bottom);
  text(r, Role::Title, SIDE, MAIN_TOP + 52, tr(STR_CHESS), true, EpdFontFamily::BOLD);

  // Under the title: how the saved game stands, and its move number on the right.
  const bool playing = state.result == chess::Result::Playing;
  const int baseline = MAIN_TOP + 92;
  if (!playing) {
    text(r, Role::Body, SIDE, baseline, tr(STR_CHESS_GAME_OVER));
  } else if (state.plies == 0) {
    text(r, Role::Body, SIDE, baseline, tr(STR_CHESS_YOU_PLAY_WHITE));
  } else {
    if (!state.position.blackToMove()) text(r, Role::Body, SIDE, baseline, tr(STR_CHESS_YOUR_MOVE));
    char move[32];
    snprintf(move, sizeof(move), tr(STR_CHESS_MOVE_N), state.plies / 2 + 1);
    text(r, Role::Body, DESIGN_WIDTH - SIDE - width(r, Role::Body, move), baseline, move);
  }

  drawBoard(r, l.boardX, l.boardTop, l.square, state.position);

  const uint8_t chosen = validLevel(level);
  for (int i = 0; i < LEVEL_COUNT; ++i) {
    const int x = SIDE + i * (CHIP_WIDTH + CHIP_GAP);
    if (i == chosen) {
      r.fillRoundedRect(x, l.chipsTop, CHIP_WIDTH, CHIP_HEIGHT, CHIP_HEIGHT / 2, Color::Black);
    } else {
      r.drawRoundedRect(x, l.chipsTop, CHIP_WIDTH, CHIP_HEIGHT, 2, CHIP_HEIGHT / 2, true);
    }
    const auto fitted = r.truncatedText(font(Role::Body), levelName(static_cast<uint8_t>(i)), CHIP_WIDTH - 12);
    textCentered(r, Role::Body, x + CHIP_WIDTH / 2, centeredBaseline(r, Role::Body, l.chipsTop, CHIP_HEIGHT),
                 fitted.c_str(), i != chosen);
  }

  const bool resume = playing && state.plies > 0;
  modernMeditate::drawButton(r, SIDE, l.buttonTop, INNER_WIDTH, resume ? tr(STR_CHESS_CONTINUE) : tr(STR_CHESS_PLAY),
                             true, modernMeditate::Glyph::Play);
}

modernChess::PageHit modernChess::hitPage(const int x, const int y, const int bottom, int& level) {
  const PageLayout l = layoutFor(bottom);
  if (x < SIDE - 8 || x >= DESIGN_WIDTH - SIDE + 8) return PageHit::None;
  if (y >= l.buttonTop - GAP / 2 && y < bottom + GAP / 2) return PageHit::Play;
  if (y >= l.chipsTop - GAP / 2 && y < l.chipsTop + CHIP_HEIGHT + GAP / 2) {
    level = std::clamp((x - SIDE) / (CHIP_WIDTH + CHIP_GAP), 0, LEVEL_COUNT - 1);
    return PageHit::Level;
  }
  // A tap on the board opens the game too.
  if (squareAt(x, y, l.boardX, l.boardTop, l.square) >= 0) return PageHit::Play;
  return PageHit::None;
}

#endif
