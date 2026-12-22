#include "ChessActivity.h"

#if CROSSPOINT_CHESS

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>
#include <Logging.h>

#include <cmath>
#include <cstdio>

#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "chess/ChessStore.h"
#include "components/themes/modern/ModernChess.h"
#include "components/themes/modern/ModernDraw.h"
#include "components/themes/modern/ModernMeditate.h"

using namespace modernDraw;

namespace {

constexpr int SQUARE = 80;
constexpr int BOARD_X = (DESIGN_WIDTH - 8 * SQUARE) / 2;
constexpr int BOARD_TOP = MAIN_TOP + 132;
constexpr int BOTTOM_MARGIN = 32;
constexpr int BUTTON_GAP = 16;
constexpr int BUTTON_WIDTH = (INNER_WIDTH - BUTTON_GAP) / 2;
// Fast refreshes leave traces of moved pieces; a half refresh now and then clears them.
constexpr uint8_t FAST_PAINTS_BEFORE_CLEAN = 24;

// How hard the computer thinks at each level. The time limit matters on the reader;
// the position limit keeps a fast processor from playing much stronger. Both apply
// from the second depth on, so Easy, which looks one move ahead, never reaches them.
struct Level {
  uint8_t depth;
  uint32_t nodes;
  int16_t variety;
  uint16_t maxMillis;
};
constexpr Level LEVELS[modernChess::LEVEL_COUNT] = {
    {1, 20000, 100, 1500},
    {3, 80000, 25, 3000},
    {5, 400000, 10, 5000},
};

// "e2-e4"
void moveText(const chess::Move& move, char* out, const size_t size) {
  snprintf(out, size, "%c%c-%c%c", 'a' + (move.from & 7), '1' + (move.from >> 3), 'a' + (move.to & 7),
           '1' + (move.to >> 3));
}

}  // namespace

void ChessActivity::onEnter() {
  Activity::onEnter();
  engineReady = engine.begin();
  if (!engineReady) {
    LOG_ERR("CHESS", "OOM: move list (%u bytes)", static_cast<unsigned>(chess::Engine::STACK_BYTES));
    return;  // loop() leaves
  }
  {
    RenderLock lock;
    chessStore::load(game);
    // A finished game was seen when it ended: start the next one.
    if (game.result() != chess::Result::Playing) game.reset();
    // A game left while the computer was to move: loop() paints, then thinks.
    thinking = computerToMove();
  }
  if (!thinking) requestUpdate();
}

void ChessActivity::onExit() {
  // The render lock is held here.
  if (unsaved) chessStore::save(game);
  Activity::onExit();
}

bool ChessActivity::computerToMove() const {
  return game.result() == chess::Result::Playing && game.position().blackToMove();
}

int ChessActivity::buttonsTop() const {
  const GfxRenderer::PhysicalScope physical(renderer);
  return renderer.getScreenHeight() - BOTTOM_MARGIN - modernMeditate::BUTTON_HEIGHT;
}

void ChessActivity::save() {
  if (chessStore::save(game)) unsaved = false;
}

// Call with the render lock held.
void ChessActivity::clearSelection() {
  selected = -1;
  targetCount = 0;
}

void ChessActivity::newGame() {
  {
    RenderLock lock;
    game.reset();
    clearSelection();
    confirmNew = false;
    thinking = false;
    cleanPaint = true;
  }
  unsaved = true;
  save();
  requestUpdate();
}

void ChessActivity::takeBack() {
  if (game.plies() == 0) return;
  {
    RenderLock lock;
    // Back to the player's last turn: the computer's answer goes with the player's move.
    game.takeBack(game.position().blackToMove() ? 1 : 2);
    clearSelection();
    confirmNew = false;
    thinking = false;
  }
  unsaved = true;
  save();
  requestUpdate();
}

void ChessActivity::pickUp(const int square) {
  chess::Move legal[chess::MAX_MOVES];
  const int count = game.position().legalMoves(legal);
  RenderLock lock;
  clearSelection();
  for (int i = 0; i < count; ++i) {
    if (legal[i].from != square) continue;
    // The four promotions of a pawn share one square.
    bool listed = false;
    for (int t = 0; t < targetCount && !listed; ++t) listed = targets[t] == legal[i].to;
    if (!listed && targetCount < sizeof(targets)) targets[targetCount++] = legal[i].to;
  }
  // A piece that cannot move is not picked up.
  if (targetCount > 0) selected = static_cast<int8_t>(square);
}

void ChessActivity::playerMove(const int to) {
  chess::Move move;
  move.from = static_cast<uint8_t>(selected);
  move.to = static_cast<uint8_t>(to);
  if ((game.position().at(selected) & chess::TYPE_MASK) == chess::Pawn && to >= 56) move.promotion = chess::Queen;
  {
    RenderLock lock;
    if (game.play(move)) {
      unsaved = true;
      thinking = computerToMove();
    }
    clearSelection();
  }
  // The computer answers: loop() paints the move with "Thinking" and then searches.
  if (thinking) return;
  // The game ended with this move: keep it now.
  if (game.result() != chess::Result::Playing) save();
  requestUpdate();
}

void ChessActivity::tapSquare(const int square) {
  if (game.result() != chess::Result::Playing) return;
  for (int i = 0; i < targetCount; ++i) {
    if (targets[i] == square) {
      playerMove(square);
      return;
    }
  }
  const uint8_t piece = game.position().at(square);
  // A tap on the piece in hand puts it back, like a tap on a square it cannot reach.
  if (piece != 0 && (piece & chess::BLACK) == 0 && square != selected) {
    pickUp(square);
  } else if (selected >= 0) {
    RenderLock lock;
    clearSelection();
  } else {
    return;
  }
  requestUpdate();
}

bool ChessActivity::thinkingTooLong(void* context) {
  const auto* self = static_cast<const ChessActivity*>(context);
  // The search would hold the processor for seconds: give the other tasks a turn.
  delay(1);
  return millis() - self->thinkStart >= LEVELS[self->level].maxMillis;
}

void ChessActivity::computerMove() {
  chess::SearchLimits limits;
  limits.depth = LEVELS[level].depth;
  limits.nodes = LEVELS[level].nodes;
  limits.variety = LEVELS[level].variety;
  limits.seed = static_cast<uint32_t>(millis()) * 2654435761u + static_cast<uint32_t>(game.plies());
  int seenCount = 0;
  const uint64_t* seen = game.repeatable(seenCount);
  thinkStart = millis();
  // The search works on its own copy of the position.
  const chess::SearchResult result = engine.think(game.position(), limits, seen, seenCount, &thinkingTooLong, this);
  // Touches made meanwhile were meant for the position before the answer.
  mappedInput.discardBufferedTouch();
  LOG_DBG("CHESS", "Computer: depth %u, %lu positions, %lu ms", static_cast<unsigned>(result.depth),
          static_cast<unsigned long>(result.nodes), static_cast<unsigned long>(millis() - thinkStart));
  bool played = false;
  {
    RenderLock lock;
    thinking = false;
    played = result.found && game.play(result.move);
  }
  if (!played) {
    // Cannot happen while the game is on: leave instead of asking again for ever.
    LOG_ERR("CHESS", "No move from the engine");
    finish();
    return;
  }
  unsaved = true;
  save();
  requestUpdate();
}

void ChessActivity::loop() {
  if (!engineReady) {
    finish();
    return;
  }
  if (computerToMove()) {
    if (!thinking) {
      RenderLock lock;
      thinking = true;
    }
    // Show the player's move and "Thinking" before the search takes the processor:
    // a paint beside the search would be slow.
    requestUpdateAndWait();
    computerMove();
    return;
  }

  int tapX = 0;
  int tapY = 0;
  if (mappedInput.wasScreenTapped(tapX, tapY)) {
    // Taps arrive in logical units; the screen is laid out in panel pixels.
    const int x = static_cast<int>(lroundf(static_cast<float>(tapX) * GfxRenderer::uiScale()));
    const int y = static_cast<int>(lroundf(static_cast<float>(tapY) * GfxRenderer::uiScale()));
    if (y >= buttonsTop() - BUTTON_GAP) {
      haptic_feedback::touchAction();
      if (x >= DESIGN_WIDTH / 2) {
        takeBack();
      } else if (game.plies() == 0) {
        // Nothing to start over.
      } else if (confirmNew || game.result() != chess::Result::Playing) {
        newGame();
      } else {
        // A game in progress asks for a second tap.
        {
          RenderLock lock;
          confirmNew = true;
          clearSelection();
        }
        requestUpdate();
      }
      return;
    }
    if (confirmNew) {
      {
        RenderLock lock;
        confirmNew = false;
      }
      requestUpdate();
    }
    const int square = modernChess::squareAt(x, y, BOARD_X, BOARD_TOP, SQUARE);
    if (square >= 0) tapSquare(square);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) finish();
}

void ChessActivity::render(RenderLock&&) {
  const GfxRenderer::PhysicalScope physical(renderer);
  renderer.clearScreen();
  drawStatusRow(renderer, tr(STR_CHESS));

  const chess::Position& position = game.position();
  const chess::Result result = game.result();
  const bool playing = result == chess::Result::Playing;

  // The title says whose turn it is or how the game ended; the line under it adds detail.
  const char* title = tr(STR_CHESS_YOUR_MOVE);
  const char* detail = nullptr;
  switch (result) {
    case chess::Result::Playing:
      if (thinking) {
        title = tr(STR_CHESS_THINKING);
      } else if (position.inCheck()) {
        title = tr(STR_CHESS_CHECK);
      }
      break;
    case chess::Result::Checkmate:
      title = tr(STR_CHESS_CHECKMATE);
      // The side to move is the one that is mated.
      detail = tr(STR_CHESS_COMPUTER_WINS);
      if (position.blackToMove()) detail = tr(STR_CHESS_YOU_WIN);
      break;
    case chess::Result::Stalemate:
      title = tr(STR_CHESS_DRAW);
      detail = tr(STR_CHESS_STALEMATE);
      break;
    case chess::Result::FiftyMoves:
      title = tr(STR_CHESS_DRAW);
      detail = tr(STR_CHESS_FIFTY_MOVES);
      break;
    case chess::Result::Repetition:
      title = tr(STR_CHESS_DRAW);
      detail = tr(STR_CHESS_REPETITION);
      break;
    case chess::Result::Material:
      title = tr(STR_CHESS_DRAW);
      detail = tr(STR_CHESS_MATERIAL);
      break;
    case chess::Result::TooLong:
      title = tr(STR_CHESS_DRAW);
      detail = tr(STR_CHESS_TOO_LONG);
      break;
  }
  // The title and the line under it step down a size when a translation is too wide.
  const Role titleRole =
      width(renderer, Role::Title, title, EpdFontFamily::BOLD) <= INNER_WIDTH ? Role::Title : Role::Heading;
  text(renderer, titleRole, SIDE, MAIN_TOP + 52, title, true, EpdFontFamily::BOLD);
  const int detailBaseline = MAIN_TOP + 92;
  if (detail) {
    const Role detailRole = width(renderer, Role::Body, detail) <= INNER_WIDTH ? Role::Body : Role::Label;
    const auto fitted = renderer.truncatedText(font(detailRole), detail, INNER_WIDTH);
    text(renderer, detailRole, SIDE, detailBaseline, fitted.c_str());
  } else {
    char move[32];
    snprintf(move, sizeof(move), tr(STR_CHESS_MOVE_N), game.plies() / 2 + 1);
    text(renderer, Role::Body, SIDE, detailBaseline, move);
    const char* levelLabel = modernChess::levelName(level);
    text(renderer, Role::Body, DESIGN_WIDTH - SIDE - width(renderer, Role::Body, levelLabel), detailBaseline,
         levelLabel);
  }

  modernChess::Marks marks;
  marks.selected = selected;
  marks.targets = targets;
  marks.targetCount = targetCount;
  const int plies = game.plies();
  if (plies > 0) {
    marks.lastFrom = game.moveAt(plies - 1).from;
    marks.lastTo = game.moveAt(plies - 1).to;
  }
  modernChess::drawBoard(renderer, BOARD_X, BOARD_TOP, SQUARE, position, marks);

  // Under the board: the last move of each side. White's moves have even indexes.
  const int captionBaseline = BOARD_TOP + 8 * SQUARE + 52;
  const int whiteLast = plies - 1 - ((plies - 1) & 1);
  const int blackLast = plies - 2 + ((plies - 1) & 1);
  char moveName[8];
  char caption[48];
  if (plies > 0 && whiteLast >= 0) {
    moveText(game.moveAt(whiteLast), moveName, sizeof(moveName));
    snprintf(caption, sizeof(caption), "%s  %s", tr(STR_CHESS_YOU), moveName);
    text(renderer, Role::Body, SIDE, captionBaseline, caption);
  }
  if (plies > 1 && blackLast >= 1) {
    moveText(game.moveAt(blackLast), moveName, sizeof(moveName));
    snprintf(caption, sizeof(caption), "%s  %s", tr(STR_CHESS_COMPUTER), moveName);
    text(renderer, Role::Body, DESIGN_WIDTH - SIDE - width(renderer, Role::Body, caption), captionBaseline, caption);
  }

  const int bottom = buttonsTop();
  const char* newLabel = tr(STR_CHESS_NEW_GAME);
  if (confirmNew) newLabel = tr(STR_CHESS_TAP_AGAIN);
  modernMeditate::drawButton(renderer, SIDE, bottom, BUTTON_WIDTH, newLabel, confirmNew || !playing);
  modernMeditate::drawButton(renderer, DESIGN_WIDTH - SIDE - BUTTON_WIDTH, bottom, BUTTON_WIDTH,
                             tr(STR_CHESS_TAKE_BACK), false);

  if (++fastPaints >= FAST_PAINTS_BEFORE_CLEAN) cleanPaint = true;
  renderer.displayBuffer(cleanPaint ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  if (cleanPaint) fastPaints = 0;
  cleanPaint = false;
}

#endif
