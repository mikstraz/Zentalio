#include "ChessCore.h"

#include <cstring>
#include <initializer_list>
#include <new>

namespace chess {

// A move as the engine holds it. Squares are in 0x88 form.
struct Step {
  uint8_t from;
  uint8_t to;
  uint8_t promotion;
  uint8_t flags;  // FLAG_* in the low bits, the search order above them
};
static_assert(sizeof(Step) * Engine::STACK_MOVES == Engine::STACK_BYTES, "Engine::STACK_BYTES assumes 4-byte moves");

namespace {

constexpr uint8_t WHITE_SHORT = 1;
constexpr uint8_t WHITE_LONG = 2;
constexpr uint8_t BLACK_SHORT = 4;
constexpr uint8_t BLACK_LONG = 8;

constexpr uint8_t FLAG_EN_PASSANT = 1;
constexpr uint8_t FLAG_CASTLE = 2;
constexpr uint8_t FLAG_DOUBLE = 4;
constexpr int ORDER_SHIFT = 3;
// Search order of a queen promotion: above every capture.
constexpr uint8_t ORDER_QUEENING = 28;

constexpr int8_t KNIGHT_STEPS[8] = {33, 31, 18, 14, -14, -18, -31, -33};
// The first four are the rook's lines, the last four the bishop's.
constexpr int8_t KING_STEPS[8] = {1, -1, 16, -16, 17, 15, -15, -17};

// Hundredths of a pawn, by PieceType.
constexpr int16_t VALUE[7] = {0, 100, 320, 330, 500, 900, 0};
// Captures are tried with the cheapest attacker first.
constexpr uint8_t ATTACKER_ORDER[7] = {0, 3, 2, 2, 1, 0, 0};
constexpr int MATE = 30000;
constexpr int INFINITE = 32000;
constexpr int MAX_PLY = 32;
// Plies of captures followed after the full-width search ends.
constexpr int QUIESCE_PLIES = 6;
// With this much material or less (kings and pawns aside), the kings come out.
constexpr int ENDGAME_PIECES = 2600;

inline bool onBoard(const int square) { return (square & 0x88) == 0; }
inline int to88(const int square) { return ((square >> 3) << 4) | (square & 7); }
inline int from88(const int square) { return ((square >> 4) << 3) | (square & 7); }
// 0 for a white piece, 1 for a black one.
inline int colorOf(const uint8_t piece) { return piece >> 3; }

// The castling rights that a move from or to this square leaves.
uint8_t rightsKept(const int square) {
  switch (square) {
    case 0x00:
      return static_cast<uint8_t>(~WHITE_LONG);
    case 0x07:
      return static_cast<uint8_t>(~WHITE_SHORT);
    case 0x04:
      return static_cast<uint8_t>(~(WHITE_SHORT | WHITE_LONG));
    case 0x70:
      return static_cast<uint8_t>(~BLACK_LONG);
    case 0x77:
      return static_cast<uint8_t>(~BLACK_SHORT);
    case 0x74:
      return static_cast<uint8_t>(~(BLACK_SHORT | BLACK_LONG));
    default:
      return 0xFF;
  }
}

// The piece values and where each piece stands well: the numbers of Tomasz Michniewski's
// "Simplified Evaluation Function" (chessprogramming.org/Simplified_Evaluation_Function).
// The tables are from White's side with rank 8 first.
constexpr int8_t PAWN_TABLE[64] = {
    // clang-format off
     0,   0,   0,   0,   0,   0,   0,   0,
    50,  50,  50,  50,  50,  50,  50,  50,
    10,  10,  20,  30,  30,  20,  10,  10,
     5,   5,  10,  25,  25,  10,   5,   5,
     0,   0,   0,  20,  20,   0,   0,   0,
     5,  -5, -10,   0,   0, -10,  -5,   5,
     5,  10,  10, -20, -20,  10,  10,   5,
     0,   0,   0,   0,   0,   0,   0,   0,
    // clang-format on
};
constexpr int8_t KNIGHT_TABLE[64] = {
    // clang-format off
    -50, -40, -30, -30, -30, -30, -40, -50,
    -40, -20,   0,   0,   0,   0, -20, -40,
    -30,   0,  10,  15,  15,  10,   0, -30,
    -30,   5,  15,  20,  20,  15,   5, -30,
    -30,   0,  15,  20,  20,  15,   0, -30,
    -30,   5,  10,  15,  15,  10,   5, -30,
    -40, -20,   0,   5,   5,   0, -20, -40,
    -50, -40, -30, -30, -30, -30, -40, -50,
    // clang-format on
};
constexpr int8_t BISHOP_TABLE[64] = {
    // clang-format off
    -20, -10, -10, -10, -10, -10, -10, -20,
    -10,   0,   0,   0,   0,   0,   0, -10,
    -10,   0,   5,  10,  10,   5,   0, -10,
    -10,   5,   5,  10,  10,   5,   5, -10,
    -10,   0,  10,  10,  10,  10,   0, -10,
    -10,  10,  10,  10,  10,  10,  10, -10,
    -10,   5,   0,   0,   0,   0,   5, -10,
    -20, -10, -10, -10, -10, -10, -10, -20,
    // clang-format on
};
constexpr int8_t ROOK_TABLE[64] = {
    // clang-format off
     0,   0,   0,   0,   0,   0,   0,   0,
     5,  10,  10,  10,  10,  10,  10,   5,
    -5,   0,   0,   0,   0,   0,   0,  -5,
    -5,   0,   0,   0,   0,   0,   0,  -5,
    -5,   0,   0,   0,   0,   0,   0,  -5,
    -5,   0,   0,   0,   0,   0,   0,  -5,
    -5,   0,   0,   0,   0,   0,   0,  -5,
     0,   0,   0,   5,   5,   0,   0,   0,
    // clang-format on
};
constexpr int8_t QUEEN_TABLE[64] = {
    // clang-format off
    -20, -10, -10,  -5,  -5, -10, -10, -20,
    -10,   0,   0,   0,   0,   0,   0, -10,
    -10,   0,   5,   5,   5,   5,   0, -10,
     -5,   0,   5,   5,   5,   5,   0,  -5,
      0,   0,   5,   5,   5,   5,   0,  -5,
    -10,   5,   5,   5,   5,   5,   0, -10,
    -10,   0,   5,   0,   0,   0,   0, -10,
    -20, -10, -10,  -5,  -5, -10, -10, -20,
    // clang-format on
};
constexpr int8_t KING_MIDDLE_TABLE[64] = {
    // clang-format off
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -20, -30, -30, -40, -40, -30, -30, -20,
    -10, -20, -20, -20, -20, -20, -20, -10,
     20,  20,   0,   0,   0,   0,  20,  20,
     20,  30,  10,   0,   0,  10,  30,  20,
    // clang-format on
};
constexpr int8_t KING_END_TABLE[64] = {
    // clang-format off
    -50, -40, -30, -20, -20, -30, -40, -50,
    -30, -20, -10,   0,   0, -10, -20, -30,
    -30, -10,  20,  30,  30,  20, -10, -30,
    -30, -10,  30,  40,  40,  30, -10, -30,
    -30, -10,  30,  40,  40,  30, -10, -30,
    -30, -10,  20,  30,  30,  20, -10, -30,
    -30, -30,   0,   0,   0,   0, -30, -30,
    -50, -30, -30, -30, -30, -30, -30, -50,
    // clang-format on
};
constexpr const int8_t* PIECE_TABLE[6] = {nullptr, PAWN_TABLE, KNIGHT_TABLE, BISHOP_TABLE, ROOK_TABLE, QUEEN_TABLE};

// The table cell of a 0x88 square for a piece of that color.
inline int tableCell(const int square, const int color) {
  const int rank = square >> 4;
  return (color ? rank : 7 - rank) * 8 + (square & 7);
}

char pieceLetter(const uint8_t type) {
  constexpr char LETTERS[7] = {' ', 'p', 'n', 'b', 'r', 'q', 'k'};
  return LETTERS[type];
}

uint8_t pieceFromLetter(const char letter) {
  switch (letter) {
    case 'p':
      return Pawn;
    case 'n':
      return Knight;
    case 'b':
      return Bishop;
    case 'r':
      return Rook;
    case 'q':
      return Queen;
    case 'k':
      return King;
    default:
      return None;
  }
}

}  // namespace

void Position::setStart() {
  constexpr uint8_t BACK_RANK[8] = {Rook, Knight, Bishop, Queen, King, Bishop, Knight, Rook};
  memset(board, 0, sizeof(board));
  for (int file = 0; file < 8; ++file) {
    board[0x00 + file] = BACK_RANK[file];
    board[0x10 + file] = Pawn;
    board[0x60 + file] = Pawn | BLACK;
    board[0x70 + file] = BACK_RANK[file] | BLACK;
  }
  side = 0;
  castling = WHITE_SHORT | WHITE_LONG | BLACK_SHORT | BLACK_LONG;
  enPassant = -1;
  halfmove = 0;
  kingSquare[0] = 0x04;
  kingSquare[1] = 0x74;
}

bool Position::setFen(const char* fen) {
  if (!fen) return false;
  Position next;
  memset(next.board, 0, sizeof(next.board));
  int kings[2] = {0, 0};
  int rank = 7;
  int file = 0;
  const char* p = fen;
  for (; *p && *p != ' '; ++p) {
    if (*p == '/') {
      if (file != 8 || rank == 0) return false;
      --rank;
      file = 0;
    } else if (*p >= '1' && *p <= '8') {
      file += *p - '0';
      if (file > 8) return false;
    } else {
      const bool black = *p >= 'a' && *p <= 'z';
      const uint8_t type = pieceFromLetter(black ? *p : static_cast<char>(*p - 'A' + 'a'));
      if (type == None || file > 7) return false;
      // A pawn cannot stand on the first or the last rank.
      if (type == Pawn && (rank == 0 || rank == 7)) return false;
      const int square = rank * 16 + file;
      next.board[square] = static_cast<uint8_t>(type | (black ? BLACK : 0));
      if (type == King) {
        next.kingSquare[black ? 1 : 0] = static_cast<uint8_t>(square);
        ++kings[black ? 1 : 0];
      }
      ++file;
    }
  }
  if (rank != 0 || file != 8 || kings[0] != 1 || kings[1] != 1) return false;

  if (*p != ' ') return false;
  ++p;
  if (*p != 'w' && *p != 'b') return false;
  next.side = *p == 'b' ? 1 : 0;
  ++p;

  // The other fields may be missing: no castling, no en passant, no quiet moves.
  next.castling = 0;
  next.enPassant = -1;
  next.halfmove = 0;
  if (*p == ' ') {
    ++p;
    for (; *p && *p != ' '; ++p) {
      if (*p == 'K' && next.board[0x04] == King && next.board[0x07] == Rook) next.castling |= WHITE_SHORT;
      if (*p == 'Q' && next.board[0x04] == King && next.board[0x00] == Rook) next.castling |= WHITE_LONG;
      if (*p == 'k' && next.board[0x74] == (King | BLACK) && next.board[0x77] == (Rook | BLACK)) {
        next.castling |= BLACK_SHORT;
      }
      if (*p == 'q' && next.board[0x74] == (King | BLACK) && next.board[0x70] == (Rook | BLACK)) {
        next.castling |= BLACK_LONG;
      }
    }
  }
  if (*p == ' ') {
    ++p;
    if (p[0] >= 'a' && p[0] <= 'h' && (p[1] == '3' || p[1] == '6')) {
      const int square = (p[1] - '1') * 16 + (p[0] - 'a');
      // Only behind a pawn that could have just moved two squares.
      const int pawn = square + (next.side ? 16 : -16);
      if (next.board[square] == 0 && next.board[pawn] == (Pawn | (next.side ? 0 : BLACK)) &&
          (p[1] == '6') == (next.side == 0)) {
        next.enPassant = static_cast<int8_t>(square);
      }
    }
    while (*p && *p != ' ') ++p;
  }
  if (*p == ' ') {
    ++p;
    int quiet = 0;
    for (; *p >= '0' && *p <= '9' && quiet < 1000; ++p) quiet = quiet * 10 + (*p - '0');
    next.halfmove = static_cast<uint8_t>(quiet > 255 ? 255 : quiet);
  }
  // The side that just moved cannot have left its king attacked.
  if (next.attacked(next.kingSquare[next.side ^ 1], next.side)) return false;
  *this = next;
  return true;
}

uint8_t Position::at(const int square) const {
  if (square < 0 || square > 63) return 0;
  return board[to88(square)];
}

bool Position::inCheck() const { return attacked(kingSquare[side], side ^ 1); }

bool Position::attacked(const int square, const int bySide) const {
  const uint8_t color = bySide ? BLACK : 0;
  // A pawn attacks the two squares diagonally ahead of it.
  const int towardPawn = bySide ? 16 : -16;
  for (const int offset : {-1, 1}) {
    const int from = square + towardPawn + offset;
    if (onBoard(from) && board[from] == (Pawn | color)) return true;
  }
  for (const int8_t step : KNIGHT_STEPS) {
    const int from = square + step;
    if (onBoard(from) && board[from] == (Knight | color)) return true;
  }
  for (int line = 0; line < 8; ++line) {
    const int step = KING_STEPS[line];
    int from = square + step;
    if (onBoard(from) && board[from] == (King | color)) return true;
    const uint8_t slider = line < 4 ? Rook : Bishop;
    for (; onBoard(from); from += step) {
      const uint8_t piece = board[from];
      if (piece == 0) continue;
      if (piece == (slider | color) || piece == (Queen | color)) return true;
      break;
    }
  }
  return false;
}

int Position::pseudoMoves(Step* out, const bool capturesOnly) const {
  int count = 0;
  const int us = side;
  const auto add = [&](const int from, const int to, const uint8_t promotion, const uint8_t flags) {
    const uint8_t victim = (flags & FLAG_EN_PASSANT) ? static_cast<uint8_t>(Pawn) : (board[to] & TYPE_MASK);
    uint8_t order = 0;
    if (victim) order = static_cast<uint8_t>(victim * 4 + ATTACKER_ORDER[board[from] & TYPE_MASK]);
    if (promotion == Queen) {
      order = ORDER_QUEENING;
    } else if (promotion) {
      order = 1;
    }
    out[count++] = {static_cast<uint8_t>(from), static_cast<uint8_t>(to), promotion,
                    static_cast<uint8_t>(flags | (order << ORDER_SHIFT))};
  };
  const auto addPawnMove = [&](const int from, const int to, const uint8_t flags) {
    const int lastRank = us ? 0 : 7;
    if ((to >> 4) != lastRank) {
      add(from, to, None, flags);
      return;
    }
    add(from, to, Queen, flags);
    // The search after the last full ply looks at queens only.
    if (capturesOnly) return;
    add(from, to, Rook, flags);
    add(from, to, Bishop, flags);
    add(from, to, Knight, flags);
  };

  for (int rank = 0; rank < 8; ++rank) {
    for (int file = 0; file < 8; ++file) {
      const int from = rank * 16 + file;
      const uint8_t piece = board[from];
      if (piece == 0 || colorOf(piece) != us) continue;
      const uint8_t type = piece & TYPE_MASK;
      switch (type) {
        case Pawn: {
          const int forward = us ? -16 : 16;
          const int one = from + forward;
          if (board[one] == 0) {
            const bool promotes = (one >> 4) == (us ? 0 : 7);
            if (promotes || !capturesOnly) addPawnMove(from, one, 0);
            if (!capturesOnly && rank == (us ? 6 : 1) && board[one + forward] == 0) {
              add(from, one + forward, None, FLAG_DOUBLE);
            }
          }
          for (const int offset : {-1, 1}) {
            const int to = one + offset;
            if (!onBoard(to)) continue;
            const uint8_t target = board[to];
            if (target != 0 && colorOf(target) != us) {
              addPawnMove(from, to, 0);
            } else if (to == enPassant) {
              add(from, to, None, FLAG_EN_PASSANT);
            }
          }
          break;
        }
        case Knight:
        case King: {
          const int8_t* steps = type == Knight ? KNIGHT_STEPS : KING_STEPS;
          for (int i = 0; i < 8; ++i) {
            const int to = from + steps[i];
            if (!onBoard(to)) continue;
            const uint8_t target = board[to];
            if (target == 0 ? !capturesOnly : colorOf(target) != us) add(from, to, None, 0);
          }
          break;
        }
        default: {
          const int first = type == Bishop ? 4 : 0;
          const int last = type == Rook ? 4 : 8;
          for (int line = first; line < last; ++line) {
            const int step = KING_STEPS[line];
            for (int to = from + step; onBoard(to); to += step) {
              const uint8_t target = board[to];
              if (target == 0) {
                if (!capturesOnly) add(from, to, None, 0);
                continue;
              }
              if (colorOf(target) != us) add(from, to, None, 0);
              break;
            }
          }
          break;
        }
      }
    }
  }

  if (capturesOnly) return count;
  // Castling: the squares between are empty, and the king is not in check and does
  // not cross an attacked square. Its landing square is checked with every other move.
  const int home = us ? 0x70 : 0x00;
  const uint8_t rook = static_cast<uint8_t>(Rook | (us ? BLACK : 0));
  const int them = us ^ 1;
  const uint8_t shortRight = us ? BLACK_SHORT : WHITE_SHORT;
  const uint8_t longRight = us ? BLACK_LONG : WHITE_LONG;
  if ((castling & (shortRight | longRight)) != 0 && !attacked(home + 4, them)) {
    if ((castling & shortRight) && board[home + 7] == rook && board[home + 5] == 0 && board[home + 6] == 0 &&
        !attacked(home + 5, them)) {
      add(home + 4, home + 6, None, FLAG_CASTLE);
    }
    if ((castling & longRight) && board[home] == rook && board[home + 1] == 0 && board[home + 2] == 0 &&
        board[home + 3] == 0 && !attacked(home + 3, them)) {
      add(home + 4, home + 2, None, FLAG_CASTLE);
    }
  }
  return count;
}

void Position::make(const Step& step, Undo& undo) {
  const int us = side;
  const uint8_t piece = board[step.from];
  const uint8_t type = piece & TYPE_MASK;
  undo = {board[step.to], castling, enPassant, halfmove};
  board[step.to] = step.promotion ? static_cast<uint8_t>(step.promotion | (piece & BLACK)) : piece;
  board[step.from] = 0;
  if (step.flags & FLAG_EN_PASSANT) {
    const int taken = step.to + (us ? 16 : -16);
    undo.captured = board[taken];
    board[taken] = 0;
  }
  if (type == Pawn || undo.captured != 0) {
    halfmove = 0;
  } else if (halfmove < 255) {
    ++halfmove;
  }
  enPassant = (step.flags & FLAG_DOUBLE) ? static_cast<int8_t>((step.from + step.to) / 2) : static_cast<int8_t>(-1);
  if (type == King) {
    kingSquare[us] = step.to;
    if (step.flags & FLAG_CASTLE) {
      // The rook jumps over the king.
      const int rookFrom = step.to > step.from ? step.to + 1 : step.to - 2;
      const int rookTo = step.to > step.from ? step.to - 1 : step.to + 1;
      board[rookTo] = board[rookFrom];
      board[rookFrom] = 0;
    }
  }
  castling &= rightsKept(step.from) & rightsKept(step.to);
  side ^= 1;
}

void Position::unmake(const Step& step, const Undo& undo) {
  side ^= 1;
  const int us = side;
  uint8_t piece = board[step.to];
  if (step.promotion) piece = static_cast<uint8_t>(Pawn | (piece & BLACK));
  board[step.from] = piece;
  if (step.flags & FLAG_EN_PASSANT) {
    board[step.to] = 0;
    board[step.to + (us ? 16 : -16)] = undo.captured;
  } else {
    board[step.to] = undo.captured;
  }
  if ((piece & TYPE_MASK) == King) {
    kingSquare[us] = step.from;
    if (step.flags & FLAG_CASTLE) {
      const int rookFrom = step.to > step.from ? step.to + 1 : step.to - 2;
      const int rookTo = step.to > step.from ? step.to - 1 : step.to + 1;
      board[rookFrom] = board[rookTo];
      board[rookTo] = 0;
    }
  }
  castling = undo.castling;
  enPassant = undo.enPassant;
  halfmove = undo.halfmove;
}

int Position::legalMoves(Move* out) const {
  Position copy = *this;
  Step steps[MAX_MOVES];
  const int pseudo = copy.pseudoMoves(steps, false);
  int count = 0;
  for (int i = 0; i < pseudo; ++i) {
    Undo undo;
    copy.make(steps[i], undo);
    const bool legal = !copy.attacked(copy.kingSquare[side], copy.side);
    copy.unmake(steps[i], undo);
    if (!legal) continue;
    out[count].from = static_cast<uint8_t>(from88(steps[i].from));
    out[count].to = static_cast<uint8_t>(from88(steps[i].to));
    out[count].promotion = steps[i].promotion;
    ++count;
  }
  return count;
}

bool Position::play(const Move& move) {
  if (move.from > 63 || move.to > 63) return false;
  Step steps[MAX_MOVES];
  const int pseudo = pseudoMoves(steps, false);
  const int from = to88(move.from);
  const int to = to88(move.to);
  for (int i = 0; i < pseudo; ++i) {
    if (steps[i].from != from || steps[i].to != to || steps[i].promotion != move.promotion) continue;
    const int mover = side;
    Undo undo;
    make(steps[i], undo);
    if (!attacked(kingSquare[mover], side)) return true;
    unmake(steps[i], undo);
    return false;
  }
  return false;
}

bool Position::insufficientMaterial() const {
  int minors = 0;
  for (int rank = 0; rank < 8; ++rank) {
    for (int file = 0; file < 8; ++file) {
      const uint8_t type = board[rank * 16 + file] & TYPE_MASK;
      if (type == Pawn || type == Rook || type == Queen) return false;
      if (type == Knight || type == Bishop) ++minors;
    }
  }
  // A lone knight or bishop cannot mate; two of them are left to the fifty-move rule.
  return minors <= 1;
}

uint64_t Position::key() const {
  // FNV-1a over everything that makes two positions the same for repetition.
  uint64_t hash = 0xcbf29ce484222325ULL;
  const auto mix = [&hash](const uint8_t value) {
    hash ^= value;
    hash *= 0x100000001b3ULL;
  };
  for (int rank = 0; rank < 8; ++rank) {
    for (int file = 0; file < 8; ++file) mix(board[rank * 16 + file]);
  }
  mix(side);
  mix(castling);
  // The square makes a different position only when a pawn stands ready to take there.
  uint8_t passant = 0xFF;
  if (enPassant >= 0) {
    const uint8_t pawn = static_cast<uint8_t>(Pawn | (side ? BLACK : 0));
    const int rank = enPassant + (side ? 16 : -16);  // where a pawn that can take stands
    for (const int offset : {-1, 1}) {
      if (onBoard(rank + offset) && board[rank + offset] == pawn) passant = static_cast<uint8_t>(enPassant);
    }
  }
  mix(passant);
  return hash;
}

int Position::evaluate() const {
  int score[2] = {0, 0};
  int pieces = 0;
  for (int rank = 0; rank < 8; ++rank) {
    for (int file = 0; file < 8; ++file) {
      const int square = rank * 16 + file;
      const uint8_t piece = board[square];
      const uint8_t type = piece & TYPE_MASK;
      if (type == None || type == King) continue;
      const int color = colorOf(piece);
      score[color] += VALUE[type] + PIECE_TABLE[type][tableCell(square, color)];
      if (type != Pawn) pieces += VALUE[type];
    }
  }
  const int8_t* kingTable = pieces <= ENDGAME_PIECES ? KING_END_TABLE : KING_MIDDLE_TABLE;
  for (int color = 0; color < 2; ++color) score[color] += kingTable[tableCell(kingSquare[color], color)];
  return side ? score[1] - score[0] : score[0] - score[1];
}

uint64_t Position::countLeaves(const int depth) {
  Step steps[MAX_MOVES];
  const int pseudo = pseudoMoves(steps, false);
  const int mover = side;
  uint64_t leaves = 0;
  for (int i = 0; i < pseudo; ++i) {
    Undo undo;
    make(steps[i], undo);
    if (!attacked(kingSquare[mover], side)) leaves += depth <= 1 ? 1 : countLeaves(depth - 1);
    unmake(steps[i], undo);
  }
  return leaves;
}

uint64_t perft(const Position& position, const int depth) {
  if (depth <= 0) return 1;
  Position copy = position;
  return copy.countLeaves(depth);
}

// One search for the computer's move: iterative deepening over an alpha-beta search,
// with a capture search at the leaves. Works on its own copy of the position.
class Search {
 public:
  Search(const Position& root, Step* stack, const SearchLimits& limits, const StopCheck stop, void* context)
      : pos(root), stack(stack), limits(limits), stop(stop), context(context) {}

  SearchResult run(const uint64_t* seen, int seenCount);

 private:
  int negamax(int depth, int ply, int alpha, int beta);
  int quiesce(int ply, int alpha, int beta, int pliesLeft);
  void countNode();
  bool hasLegalMove();
  bool roomForMoves() const { return top + MAX_MOVES <= Engine::STACK_MOVES; }
  // Moves the move to try next (the one with the highest order) to moves[index].
  // False when the remaining moves are all quiet: their order no longer matters.
  static bool pickNext(Step* moves, int index, int count);

  Position pos;
  Step* stack;
  const SearchLimits& limits;
  StopCheck stop;
  void* context;
  int top = 0;  // moves in use on the stack
  int rootDepth = 1;
  uint32_t nodes = 0;
  bool stopped = false;
};

void Search::countNode() {
  ++nodes;
  // The first depth always runs to its end, so there is a move to play.
  if (rootDepth <= 1 || (nodes & 2047) != 0) return;
  if ((limits.nodes != 0 && nodes >= limits.nodes) || (stop && stop(context))) stopped = true;
}

bool Search::pickNext(Step* moves, const int index, const int count) {
  int best = index;
  uint8_t bestOrder = moves[index].flags >> ORDER_SHIFT;
  for (int i = index + 1; i < count; ++i) {
    const uint8_t order = moves[i].flags >> ORDER_SHIFT;
    if (order > bestOrder) {
      best = i;
      bestOrder = order;
    }
  }
  if (best != index) {
    const Step swap = moves[index];
    moves[index] = moves[best];
    moves[best] = swap;
  }
  return bestOrder != 0;
}

int Search::quiesce(const int ply, int alpha, const int beta, const int pliesLeft) {
  countNode();
  const int standing = pos.evaluate();
  if (standing >= beta) return beta;
  if (standing > alpha) alpha = standing;
  if (pliesLeft == 0 || ply >= MAX_PLY || !roomForMoves() || stopped) return alpha;

  Step* moves = stack + top;
  const int count = pos.pseudoMoves(moves, true);
  top += count;
  const int mover = pos.side;
  for (int i = 0; i < count; ++i) {
    pickNext(moves, i, count);
    Position::Undo undo;
    pos.make(moves[i], undo);
    int score = alpha;
    if (!pos.attacked(pos.kingSquare[mover], pos.side)) score = -quiesce(ply + 1, -beta, -alpha, pliesLeft - 1);
    pos.unmake(moves[i], undo);
    if (score >= beta) {
      alpha = beta;
      break;
    }
    if (score > alpha) alpha = score;
  }
  top -= count;
  return alpha;
}

bool Search::hasLegalMove() {
  if (!roomForMoves()) return true;
  Step* moves = stack + top;
  const int count = pos.pseudoMoves(moves, false);
  const int mover = pos.side;
  for (int i = 0; i < count; ++i) {
    Position::Undo undo;
    pos.make(moves[i], undo);
    const bool legal = !pos.attacked(pos.kingSquare[mover], pos.side);
    pos.unmake(moves[i], undo);
    if (legal) return true;
  }
  return false;
}

int Search::negamax(int depth, const int ply, int alpha, const int beta) {
  if (stopped) return 0;
  const int mover = pos.side;
  const bool check = pos.attacked(pos.kingSquare[mover], mover ^ 1);
  // Fifty moves without a capture or a pawn move: a draw, unless the last move was mate.
  if (pos.halfmove >= 100) return check && !hasLegalMove() ? -MATE + ply : 0;
  // A check is followed one ply further, so the search does not stop inside it.
  if (check && ply < 2 * rootDepth) ++depth;
  if (ply >= MAX_PLY || !roomForMoves()) return pos.evaluate();
  if (depth <= 0) return quiesce(ply, alpha, beta, QUIESCE_PLIES);
  countNode();

  Step* moves = stack + top;
  const int count = pos.pseudoMoves(moves, false);
  top += count;
  int legal = 0;
  bool ordered = true;
  for (int i = 0; i < count; ++i) {
    if (ordered) ordered = pickNext(moves, i, count);
    Position::Undo undo;
    pos.make(moves[i], undo);
    if (pos.attacked(pos.kingSquare[mover], pos.side)) {
      pos.unmake(moves[i], undo);
      continue;
    }
    ++legal;
    const int score = -negamax(depth - 1, ply + 1, -beta, -alpha);
    pos.unmake(moves[i], undo);
    if (stopped) break;
    if (score > alpha) {
      alpha = score;
      if (alpha >= beta) break;
    }
  }
  top -= count;
  if (stopped) return 0;
  // No legal move: mate, sooner is worse, or stalemate.
  if (legal == 0) return check ? -MATE + ply : 0;
  return alpha;
}

SearchResult Search::run(const uint64_t* seen, const int seenCount) {
  SearchResult result;
  Step* rootMoves = stack;
  int count = 0;
  {
    const int pseudo = pos.pseudoMoves(rootMoves, false);
    const int mover = pos.side;
    for (int i = 0; i < pseudo; ++i) {
      Position::Undo undo;
      pos.make(rootMoves[i], undo);
      const bool legal = !pos.attacked(pos.kingSquare[mover], pos.side);
      pos.unmake(rootMoves[i], undo);
      if (legal) rootMoves[count++] = rootMoves[i];
    }
  }
  if (count == 0) return result;
  const auto choose = [&](const Step& step) {
    result.move.from = static_cast<uint8_t>(from88(step.from));
    result.move.to = static_cast<uint8_t>(from88(step.to));
    result.move.promotion = step.promotion;
    result.found = true;
  };
  if (count == 1) {
    // A forced move needs no search.
    choose(rootMoves[0]);
    return result;
  }
  top = count;

  // Sorts the root moves by score, best first; equal scores keep their order.
  int16_t scores[MAX_MOVES];
  const auto sortByScore = [&]() {
    for (int i = 1; i < count; ++i) {
      const Step step = rootMoves[i];
      const int16_t score = scores[i];
      int j = i;
      for (; j > 0 && scores[j - 1] < score; --j) {
        rootMoves[j] = rootMoves[j - 1];
        scores[j] = scores[j - 1];
      }
      rootMoves[j] = step;
      scores[j] = score;
    }
  };
  for (int i = 0; i < count; ++i) scores[i] = static_cast<int16_t>(rootMoves[i].flags >> ORDER_SHIFT);
  sortByScore();

  const int variety = limits.variety > 0 ? limits.variety : 0;
  const int maxDepth = limits.depth > 0 ? limits.depth : 1;
  int bestScore = 0;
  int16_t fresh[MAX_MOVES];
  for (rootDepth = 1; rootDepth <= maxDepth; ++rootDepth) {
    int best = -INFINITE;
    for (int i = 0; i < count && !stopped; ++i) {
      Position::Undo undo;
      pos.make(rootMoves[i], undo);
      int score = 0;
      bool repeats = false;
      const uint64_t key = pos.key();
      for (int k = 0; k < seenCount && !repeats; ++k) repeats = seen[k] == key;
      if (!repeats) {
        // Moves within `variety` of the best keep their true score, to pick among them.
        const int alpha = best == -INFINITE ? -INFINITE : best - variety - 1;
        score = -negamax(rootDepth - 1, 1, -INFINITE, -alpha);
      }
      pos.unmake(rootMoves[i], undo);
      fresh[i] = static_cast<int16_t>(score);
      if (score > best) best = score;
    }
    // A depth that was stopped part way is dropped.
    if (stopped) break;
    memcpy(scores, fresh, sizeof(int16_t) * static_cast<size_t>(count));
    sortByScore();
    bestScore = best;
    result.depth = static_cast<uint8_t>(rootDepth);
    // A forced mate, for either side: deeper search adds nothing.
    if (best > MATE - 2 * MAX_PLY || best < -MATE + 2 * MAX_PLY) break;
  }

  // A forced mate is played, or put off, the best way; other moves may vary.
  const bool mate = bestScore > MATE - 2 * MAX_PLY || bestScore < -MATE + 2 * MAX_PLY;
  int close = 0;
  while (!mate && close < count && scores[close] >= bestScore - variety) ++close;
  int pick = 0;
  if (close > 1) {
    // One step of a small generator spreads nearby seeds.
    const uint32_t mixed = (limits.seed ^ 0x9E3779B9u) * 1664525u + 1013904223u;
    pick = static_cast<int>((mixed >> 16) % static_cast<uint32_t>(close));
  }
  choose(rootMoves[pick]);
  result.score = scores[pick];
  result.nodes = nodes;
  return result;
}

Engine::Engine() = default;
Engine::~Engine() = default;

bool Engine::begin() {
  if (!stack) stack.reset(new (std::nothrow) Step[STACK_MOVES]);
  return stack != nullptr;
}

SearchResult Engine::think(const Position& position, const SearchLimits& limits, const uint64_t* seen,
                           const int seenCount, const StopCheck stop, void* context) {
  if (!stack) return {};
  Search search(position, stack.get(), limits, stop, context);
  return search.run(seen, seenCount);
}

void Game::reset() {
  current.setStart();
  count = 0;
  keys[0] = current.key();
  state = Result::Playing;
}

bool Game::play(const Move& move) {
  if (state != Result::Playing) return false;
  if (!current.play(move)) return false;
  moves[count++] = move;
  keys[count] = current.key();
  updateResult();
  return true;
}

void Game::takeBack(const int plies) {
  if (plies <= 0) return;
  const int kept = plies >= count ? 0 : count - plies;
  current.setStart();
  for (int i = 0; i < kept; ++i) current.play(moves[i]);
  count = static_cast<uint16_t>(kept);
  updateResult();
}

const uint64_t* Game::repeatable(int& size) const {
  const int span = current.quietMoves() < count ? current.quietMoves() : count;
  size = span + 1;
  return keys + count - span;
}

void Game::updateResult() {
  Move legal[MAX_MOVES];
  if (current.legalMoves(legal) == 0) {
    state = current.inCheck() ? Result::Checkmate : Result::Stalemate;
    return;
  }
  if (current.insufficientMaterial()) {
    state = Result::Material;
    return;
  }
  if (current.quietMoves() >= 100) {
    state = Result::FiftyMoves;
    return;
  }
  int size = 0;
  const uint64_t* recent = repeatable(size);
  int same = 0;
  for (int i = 0; i < size; ++i) same += recent[i] == keys[count] ? 1 : 0;
  if (same >= 3) {
    state = Result::Repetition;
    return;
  }
  state = count >= MAX_PLIES ? Result::TooLong : Result::Playing;
}

size_t Game::serialize(char* out, const size_t size) const {
  size_t length = 0;
  for (int i = 0; i < count; ++i) {
    if (length + 7 > size) break;
    const Move& move = moves[i];
    out[length++] = static_cast<char>('a' + (move.from & 7));
    out[length++] = static_cast<char>('1' + (move.from >> 3));
    out[length++] = static_cast<char>('a' + (move.to & 7));
    out[length++] = static_cast<char>('1' + (move.to >> 3));
    if (move.promotion) out[length++] = pieceLetter(move.promotion);
    out[length++] = ' ';
  }
  if (size > 0) out[length < size ? length : size - 1] = '\0';
  return length;
}

bool Game::deserialize(const char* text, const size_t length) {
  reset();
  size_t i = 0;
  while (i < length) {
    const char c = text[i];
    if (c == ' ' || c == '\r') {
      ++i;
      continue;
    }
    if (c == '\n' || c == '\0') break;
    if (i + 4 > length) {
      reset();
      return false;
    }
    Move move;
    const int fromFile = text[i] - 'a';
    const int fromRank = text[i + 1] - '1';
    const int toFile = text[i + 2] - 'a';
    const int toRank = text[i + 3] - '1';
    i += 4;
    if (i < length && text[i] != ' ' && text[i] != '\n' && text[i] != '\r' && text[i] != '\0') {
      move.promotion = pieceFromLetter(text[i]);
      ++i;
      if (move.promotion == None || move.promotion == Pawn || move.promotion == King) {
        reset();
        return false;
      }
    }
    if (fromFile < 0 || fromFile > 7 || fromRank < 0 || fromRank > 7 || toFile < 0 || toFile > 7 || toRank < 0 ||
        toRank > 7) {
      reset();
      return false;
    }
    move.from = static_cast<uint8_t>(fromRank * 8 + fromFile);
    move.to = static_cast<uint8_t>(toRank * 8 + toFile);
    if (!play(move)) {
      reset();
      return false;
    }
  }
  return true;
}

}  // namespace chess
