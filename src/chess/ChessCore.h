#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

// Chess for the Zentalio theme: the rules of the game and a small alpha-beta search
// for the computer's moves. Plain C++ with no hardware calls, so host tests cover it.
namespace chess {

enum PieceType : uint8_t { None = 0, Pawn, Knight, Bishop, Rook, Queen, King };
// A square holds 0 when it is empty, else a PieceType, with BLACK added for a black piece.
constexpr uint8_t BLACK = 8;
constexpr uint8_t TYPE_MASK = 7;

// Squares count from a1 = 0 along each rank to h8 = 63.
struct Move {
  uint8_t from = 0;
  uint8_t to = 0;
  uint8_t promotion = None;  // what a pawn becomes on the last rank
};

// More than any position has (218).
constexpr int MAX_MOVES = 256;

struct Step;  // a move as the engine holds it
class Search;

// legalMoves() and play() keep a move list of about 1 KB on the stack: call them from
// the main loop task, which has the room, not from the render task.
class Position {
 public:
  Position() { setStart(); }

  void setStart();
  // Reads Forsyth-Edwards Notation. False, with the position unchanged, when the text
  // is not a position with one king on each side.
  bool setFen(const char* fen);

  uint8_t at(int square) const;
  bool blackToMove() const { return side != 0; }
  // Half-moves (plies) since the last capture or pawn move; 100 is the fifty-move rule.
  uint8_t quietMoves() const { return halfmove; }
  bool inCheck() const;
  // Writes the legal moves to out, which holds MAX_MOVES. Returns their number.
  int legalMoves(Move* out) const;
  // Plays a legal move. False, with the position unchanged, for any other move.
  bool play(const Move& move);
  // Neither side has the pieces to give mate.
  bool insufficientMaterial() const;
  // Equal for two positions that repeat each other. The en passant square counts only
  // when a pawn stands ready to take there.
  uint64_t key() const;

 private:
  friend class Search;
  friend uint64_t perft(const Position& position, int depth);

  struct Undo {
    uint8_t captured;
    uint8_t castling;
    int8_t enPassant;
    uint8_t halfmove;
  };

  int pseudoMoves(Step* out, bool capturesOnly) const;
  bool attacked(int square, int bySide) const;
  void make(const Step& step, Undo& undo);
  void unmake(const Step& step, const Undo& undo);
  // The balance in hundredths of a pawn, for the side to move.
  int evaluate() const;
  uint64_t countLeaves(int depth);

  // "0x88" board: square = rank * 16 + file, so a step off the board sets one of the bits of 0x88.
  uint8_t board[128];
  uint8_t side;      // 0 when White is to move, 1 for Black
  uint8_t castling;  // rights still held, one bit each
  int8_t enPassant;  // the square a pawn may capture onto, or -1
  uint8_t halfmove;  // half-moves since the last capture or pawn move
  uint8_t kingSquare[2];
};

// Counts the move sequences of the given length: the standard test of a move generator.
uint64_t perft(const Position& position, int depth);

struct SearchLimits {
  uint8_t depth = 3;    // full-width plies
  uint32_t nodes = 0;   // positions to visit at most; 0 for no limit
  int16_t variety = 0;  // moves this close to the best one (hundredths of a pawn) may be picked
  uint32_t seed = 0;    // picks among those moves
};

struct SearchResult {
  Move move;
  int16_t score = 0;  // for the side to move, in hundredths of a pawn
  uint8_t depth = 0;  // the last depth searched completely
  uint32_t nodes = 0;
  bool found = false;  // false when the side to move has no legal move
};

// Called every few thousand positions; true stops the search early.
using StopCheck = bool (*)(void* context);

class Engine {
 public:
  Engine();
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Allocates the move list the search works in (STACK_BYTES). False when memory is short.
  bool begin();
  // The move to play in position. seen lists the keys of earlier positions that could
  // repeat (those since the last capture or pawn move); a move that repeats one counts
  // as a draw. The first depth always completes, so a stopped search still has a move;
  // the node limit and the stop check apply from the second depth on. A single legal
  // move is returned without a search.
  SearchResult think(const Position& position, const SearchLimits& limits, const uint64_t* seen = nullptr,
                     int seenCount = 0, StopCheck stop = nullptr, void* context = nullptr);

  static constexpr int STACK_MOVES = 3072;
  static constexpr size_t STACK_BYTES = STACK_MOVES * 4;

 private:
  std::unique_ptr<Step[]> stack;
};

enum class Result : uint8_t { Playing, Checkmate, Stalemate, FiftyMoves, Repetition, Material, TooLong };

// One game from the starting position: the moves played, with take-back.
class Game {
 public:
  // A longer game is declared a draw (Result::TooLong).
  static constexpr int MAX_PLIES = 600;
  // Room for serialize(): five characters and a space for each move.
  static constexpr size_t TEXT_BYTES = MAX_PLIES * 6 + 1;

  Game() { reset(); }
  void reset();

  const Position& position() const { return current; }
  Result result() const { return state; }
  int plies() const { return count; }
  // Move number index of the game, from 0; index must be below plies().
  Move moveAt(const int index) const { return moves[index]; }
  // False, with the game unchanged, when the move is not legal or the game is over.
  bool play(const Move& move);
  // Takes back the last `plies` moves, or all when there are fewer; none for 0 or less.
  void takeBack(int plies);

  // The keys of the positions that the next move could repeat, the current one last.
  const uint64_t* repeatable(int& size) const;

  // The moves as text: "e2e4 e7e5 e7e8q". Returns the length; out needs TEXT_BYTES.
  size_t serialize(char* out, size_t size) const;
  // Replays such text from the starting position. False, with an empty game, when a
  // move in it is not legal.
  bool deserialize(const char* text, size_t length);

 private:
  void updateResult();

  Position current;
  Result state = Result::Playing;
  uint16_t count = 0;
  Move moves[MAX_PLIES];
  uint64_t keys[MAX_PLIES + 1];  // keys[i]: the position before move i
};

}  // namespace chess
