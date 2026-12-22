#pragma once

#include "CrossPointSettings.h"

#if CROSSPOINT_CHESS

#include <cstdint>

#include "activities/Activity.h"
#include "chess/ChessCore.h"
#include "components/themes/modern/ModernChess.h"

// Chess against the computer in the Zentalio theme, started from Home's Chess page.
// The player has White and moves by touch: a tap picks a piece up, a tap on a marked
// square puts it down. The player's pawn that reaches the last rank becomes a queen.
// The game is saved on the SD card after every pair of moves.
class ChessActivity final : public Activity {
 public:
  ChessActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const uint8_t level)
      : Activity("Chess", renderer, mappedInput), level(modernChess::validLevel(level)) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  bool computerToMove() const;
  void tapSquare(int square);
  void pickUp(int square);
  void playerMove(int to);
  // Searches for the computer's move and plays it. Holds the main loop for up to the
  // level's time limit; loop() paints "Thinking" before it calls this.
  void computerMove();
  void newGame();
  void takeBack();
  void save();
  void clearSelection();
  int buttonsTop() const;
  // chess::StopCheck: true when the level's time is used up. Also lets other tasks run.
  static bool thinkingTooLong(void* context);

  chess::Game game;  // about 7 KB, inside this heap object
  chess::Engine engine;
  const uint8_t level;
  int8_t selected = -1;
  uint8_t targets[32] = {};  // where the selected piece may go; a queen has at most 27
  uint8_t targetCount = 0;
  bool engineReady = false;
  bool thinking = false;    // the computer is to move; the title says "Thinking"
  bool confirmNew = false;  // New game was tapped once during a game
  bool unsaved = false;
  bool cleanPaint = true;  // the next paint is a half refresh, which clears traces
  uint8_t fastPaints = 0;
  unsigned long thinkStart = 0;
};

#endif
