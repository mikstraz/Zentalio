#pragma once

#include "CrossPointSettings.h"

#if CROSSPOINT_CHESS

#include "ChessCore.h"

// The chess game in progress, kept on the SD card so it survives sleep and restarts.
// Both calls read or write the card: call them from the main loop task.
namespace chessStore {

constexpr char PATH[] = "/.crosspoint/chess.txt";

// Reads the saved game into game. False, with a new game in it, when there is no
// saved game or it cannot be read.
bool load(chess::Game& game);

// Writes the game. The old file is replaced only after the new one is complete.
// False when memory is short or the card refuses.
bool save(const chess::Game& game);

}  // namespace chessStore

#endif
