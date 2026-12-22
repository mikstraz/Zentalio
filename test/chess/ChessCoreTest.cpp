#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <memory>
#include <string>

#include "chess/ChessCore.h"

using chess::Game;
using chess::Move;
using chess::Position;
using chess::Result;

namespace {

Move parse(const char* text) {
  Move move;
  move.from = static_cast<uint8_t>((text[1] - '1') * 8 + (text[0] - 'a'));
  move.to = static_cast<uint8_t>((text[3] - '1') * 8 + (text[2] - 'a'));
  switch (text[4]) {
    case 'q':
      move.promotion = chess::Queen;
      break;
    case 'r':
      move.promotion = chess::Rook;
      break;
    case 'b':
      move.promotion = chess::Bishop;
      break;
    case 'n':
      move.promotion = chess::Knight;
      break;
    default:
      break;
  }
  return move;
}

std::string name(const Move& move) {
  std::string text;
  text += static_cast<char>('a' + (move.from & 7));
  text += static_cast<char>('1' + (move.from >> 3));
  text += static_cast<char>('a' + (move.to & 7));
  text += static_cast<char>('1' + (move.to >> 3));
  return text;
}

Position fromFen(const char* fen) {
  Position position;
  EXPECT_TRUE(position.setFen(fen)) << fen;
  return position;
}

// The game after the moves in text ("e2e4 e7e5"); every move must be legal.
std::unique_ptr<Game> played(const char* text) {
  auto game = std::make_unique<Game>();
  EXPECT_TRUE(game->deserialize(text, strlen(text))) << text;
  return game;
}

chess::SearchResult think(const Position& position, const uint8_t depth, const int16_t variety = 0,
                          const uint32_t seed = 0) {
  chess::Engine engine;
  EXPECT_TRUE(engine.begin());
  chess::SearchLimits limits;
  limits.depth = depth;
  limits.variety = variety;
  limits.seed = seed;
  return engine.think(position, limits);
}

// Plays one move that takes nothing and gives no check: a pawn move when pawnMove,
// else a piece move. Of those it picks the one whose position came up least often,
// so nothing repeats three times. False when there is no such move.
bool wander(Game& game, std::map<uint64_t, int>& seen, const bool pawnMove) {
  Move legal[chess::MAX_MOVES];
  const Position& now = game.position();
  const int count = now.legalMoves(legal);
  int best = -1;
  int bestSeen = 0;
  for (int i = 0; i < count; ++i) {
    const Move& move = legal[i];
    const bool pawn = (now.at(move.from) & chess::TYPE_MASK) == chess::Pawn;
    if (pawn != pawnMove || move.promotion != chess::None) continue;
    // A capture lands on a piece, or is a pawn that leaves its file (en passant).
    if (now.at(move.to) != 0 || (pawn && (move.from & 7) != (move.to & 7))) continue;
    Position next = now;
    if (!next.play(move) || next.inCheck()) continue;
    const int times = seen[next.key()];
    if (best < 0 || times < bestSeen) {
      best = i;
      bestSeen = times;
    }
  }
  if (best < 0 || !game.play(legal[best])) return false;
  ++seen[game.position().key()];
  return true;
}

}  // namespace

// Move counts from the Chess Programming Wiki's perft results.
TEST(ChessMoves, StartPosition) {
  const Position position;
  EXPECT_EQ(perft(position, 1), 20u);
  EXPECT_EQ(perft(position, 2), 400u);
  EXPECT_EQ(perft(position, 3), 8902u);
  EXPECT_EQ(perft(position, 4), 197281u);
  EXPECT_EQ(perft(position, 5), 4865609u);
}

TEST(ChessMoves, CastlingPinsAndEnPassant) {
  const Position position = fromFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
  EXPECT_EQ(perft(position, 1), 48u);
  EXPECT_EQ(perft(position, 2), 2039u);
  EXPECT_EQ(perft(position, 3), 97862u);
  EXPECT_EQ(perft(position, 4), 4085603u);
}

TEST(ChessMoves, EndgameWithEnPassantPins) {
  const Position position = fromFen("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1");
  EXPECT_EQ(perft(position, 1), 14u);
  EXPECT_EQ(perft(position, 2), 191u);
  EXPECT_EQ(perft(position, 3), 2812u);
  EXPECT_EQ(perft(position, 4), 43238u);
  EXPECT_EQ(perft(position, 5), 674624u);
}

TEST(ChessMoves, PromotionsAndChecks) {
  const Position position = fromFen("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1");
  EXPECT_EQ(perft(position, 1), 6u);
  EXPECT_EQ(perft(position, 2), 264u);
  EXPECT_EQ(perft(position, 3), 9467u);
  EXPECT_EQ(perft(position, 4), 422333u);
}

TEST(ChessMoves, PromotionWithCastlingRights) {
  const Position position = fromFen("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8");
  EXPECT_EQ(perft(position, 1), 44u);
  EXPECT_EQ(perft(position, 2), 1486u);
  EXPECT_EQ(perft(position, 3), 62379u);
  EXPECT_EQ(perft(position, 4), 2103487u);
}

TEST(ChessMoves, QuietMiddlegame) {
  const Position position = fromFen("r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10");
  EXPECT_EQ(perft(position, 1), 46u);
  EXPECT_EQ(perft(position, 2), 2079u);
  EXPECT_EQ(perft(position, 3), 89890u);
}

TEST(ChessPosition, RejectsBadFen) {
  Position position;
  const uint64_t start = position.key();
  EXPECT_FALSE(position.setFen(nullptr));
  EXPECT_FALSE(position.setFen(""));
  EXPECT_FALSE(position.setFen("8/8/8/8/8/8/8/8 w - - 0 1"));                                  // no kings
  EXPECT_FALSE(position.setFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR"));                // no side
  EXPECT_FALSE(position.setFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNRR w KQkq - 0 1"));  // nine files
  EXPECT_FALSE(position.setFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP w KQkq - 0 1"));            // seven ranks
  EXPECT_FALSE(position.setFen("k7/8/8/8/8/8/8/K6P w - - 0 1"));                               // pawn on rank 1
  EXPECT_FALSE(position.setFen("k7/8/8/8/8/8/8/K6r b - - 0 1")) << "the side not to move is in check";
  EXPECT_FALSE(position.setFen("kk6/8/8/8/8/8/8/K7 w - - 0 1"));  // two black kings
  EXPECT_EQ(position.key(), start) << "a rejected position changes nothing";
}

TEST(ChessPosition, ReadsThePieces) {
  const Position position;
  EXPECT_EQ(position.at(0), chess::Rook);
  EXPECT_EQ(position.at(4), chess::King);
  EXPECT_EQ(position.at(12), chess::Pawn);
  EXPECT_EQ(position.at(28), 0);
  EXPECT_EQ(position.at(60), chess::King | chess::BLACK);
  EXPECT_EQ(position.at(63), chess::Rook | chess::BLACK);
  EXPECT_EQ(position.at(-1), 0);
  EXPECT_EQ(position.at(64), 0);
  EXPECT_FALSE(position.blackToMove());
  EXPECT_FALSE(position.inCheck());
}

TEST(ChessPosition, RefusesIllegalMoves) {
  Position position;
  const uint64_t start = position.key();
  EXPECT_FALSE(position.play(parse("e2e5")));
  EXPECT_FALSE(position.play(parse("e7e5"))) << "Black's pawn on White's move";
  EXPECT_FALSE(position.play(parse("e1e2"))) << "own pawn in the way";
  Move outside;
  outside.from = 200;
  outside.to = 3;
  EXPECT_FALSE(position.play(outside));
  EXPECT_EQ(position.key(), start);
  EXPECT_TRUE(position.play(parse("e2e4")));
  EXPECT_TRUE(position.blackToMove());

  // A pinned knight may not move.
  Position pinned = fromFen("4r1k1/8/8/8/8/8/4N3/4K3 w - - 0 1");
  EXPECT_FALSE(pinned.play(parse("e2c3")));
  EXPECT_TRUE(pinned.play(parse("e1d1")));
}

TEST(ChessPosition, PromotionNeedsAPiece) {
  Position position = fromFen("8/P6k/8/8/8/8/8/K7 w - - 0 1");
  EXPECT_FALSE(position.play(parse("a7a8"))) << "no piece named";
  EXPECT_TRUE(position.play(parse("a7a8n")));
  EXPECT_EQ(position.at(56), chess::Knight);
}

TEST(ChessPosition, KeyFollowsThePosition) {
  Position a;
  Position b;
  ASSERT_TRUE(a.play(parse("g1f3")));
  ASSERT_TRUE(a.play(parse("g8f6")));
  ASSERT_TRUE(a.play(parse("f3g1")));
  ASSERT_TRUE(a.play(parse("f6g8")));
  EXPECT_EQ(a.key(), b.key()) << "the same position by another road";
  ASSERT_TRUE(b.play(parse("e2e4")));
  EXPECT_NE(a.key(), b.key());

  // Losing the right to castle makes a different position.
  Position moved;
  for (const char* move : {"g1f3", "g8f6", "h1g1", "f6g8", "g1h1", "g8f6", "f3g1", "f6g8"}) {
    ASSERT_TRUE(moved.play(parse(move))) << move;
  }
  EXPECT_NE(moved.key(), Position().key());
}

TEST(ChessPosition, KeyCountsEnPassantOnlyWhenAPawnCanTake) {
  // After 1.e4 no black pawn stands beside e4, so the square makes no new position.
  EXPECT_EQ(fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1").key(),
            fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1").key());
  // Here the pawn on e5 can take on d6.
  EXPECT_NE(fromFen("rnbqkbnr/1pp1pppp/p7/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3").key(),
            fromFen("rnbqkbnr/1pp1pppp/p7/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq - 0 3").key());
}

TEST(ChessPosition, CountsTheMovesSinceACaptureOrPawnMove) {
  const Position position = fromFen("k7/8/8/3q4/4P3/8/8/K6R w - - 37 60");
  EXPECT_EQ(position.quietMoves(), 37);
  Position quiet = position;
  ASSERT_TRUE(quiet.play(parse("h1h2")));
  EXPECT_EQ(quiet.quietMoves(), 38);
  Position capture = position;
  ASSERT_TRUE(capture.play(parse("e4d5")));
  EXPECT_EQ(capture.quietMoves(), 0);
  Position pawn = position;
  ASSERT_TRUE(pawn.play(parse("e4e5")));
  EXPECT_EQ(pawn.quietMoves(), 0);
}

TEST(ChessPosition, InsufficientMaterial) {
  EXPECT_TRUE(fromFen("k7/8/8/8/8/8/8/K7 w - - 0 1").insufficientMaterial());
  EXPECT_TRUE(fromFen("k7/8/8/8/8/8/8/KN6 w - - 0 1").insufficientMaterial());
  EXPECT_TRUE(fromFen("k1b5/8/8/8/8/8/8/K7 w - - 0 1").insufficientMaterial());
  EXPECT_FALSE(fromFen("k7/8/8/8/8/8/P7/K7 w - - 0 1").insufficientMaterial());
  EXPECT_FALSE(fromFen("k7/8/8/8/8/8/8/KR6 w - - 0 1").insufficientMaterial());
  EXPECT_FALSE(fromFen("k7/8/8/8/8/8/8/KNN5 w - - 0 1").insufficientMaterial());
}

TEST(ChessGame, FoolsMate) {
  const auto game = played("f2f3 e7e5 g2g4 d8h4");
  EXPECT_EQ(game->result(), Result::Checkmate);
  EXPECT_FALSE(game->position().blackToMove()) << "White is mated";
  EXPECT_EQ(game->plies(), 4);
  EXPECT_EQ(name(game->moveAt(0)), "f2f3");
  EXPECT_EQ(name(game->moveAt(3)), "d8h4");
  EXPECT_FALSE(game->play(parse("e2e4"))) << "no move after the end";
}

TEST(ChessGame, ShortestStalemate) {
  // Sam Loyd's ten-move stalemate.
  const auto game =
      played("e2e3 a7a5 d1h5 a8a6 h5a5 h7h5 h2h4 a6h6 a5c7 f7f6 c7d7 e8f7 d7b7 d8d3 b7b8 d3h7 b8c8 f7g6 c8e6");
  EXPECT_EQ(game->result(), Result::Stalemate);
  EXPECT_TRUE(game->position().blackToMove());
  EXPECT_FALSE(game->position().inCheck());
}

TEST(ChessGame, ThreefoldRepetition) {
  auto game = played("g1f3 g8f6 f3g1 f6g8 g1f3 g8f6 f3g1");
  EXPECT_EQ(game->result(), Result::Playing);
  EXPECT_TRUE(game->play(parse("f6g8")));
  EXPECT_EQ(game->result(), Result::Repetition) << "the starting position for the third time";
}

TEST(ChessGame, RepetitionCountsThePositionAfterADoublePush) {
  // The position after 1.e4 comes back twice. No pawn could take on e3 the first time,
  // so all three are the same position.
  auto game = played("e2e4 g8f6 g1f3 f6g8 f3g1 g8f6 g1f3 f6g8");
  EXPECT_EQ(game->result(), Result::Playing);
  EXPECT_TRUE(game->play(parse("f3g1")));
  EXPECT_EQ(game->result(), Result::Repetition);
}

TEST(ChessGame, FiftyMoveRule) {
  auto game = std::make_unique<Game>();
  std::map<uint64_t, int> seen;
  ++seen[game->position().key()];
  for (int ply = 0; ply < 99; ++ply) ASSERT_TRUE(wander(*game, seen, false)) << "ply " << ply;
  EXPECT_EQ(game->result(), Result::Playing);
  EXPECT_EQ(game->position().quietMoves(), 99);
  ASSERT_TRUE(wander(*game, seen, false));
  EXPECT_EQ(game->result(), Result::FiftyMoves);
  EXPECT_EQ(game->plies(), 100);
}

TEST(ChessGame, StopsAtTheMoveLimit) {
  auto game = std::make_unique<Game>();
  std::map<uint64_t, int> seen;
  ++seen[game->position().key()];
  while (game->result() == Result::Playing) {
    // A pawn move now and then keeps the fifty-move rule away.
    const bool pawn = game->position().quietMoves() >= 90;
    ASSERT_TRUE(wander(*game, seen, pawn) || wander(*game, seen, !pawn)) << "ply " << game->plies();
  }
  EXPECT_EQ(game->result(), Result::TooLong);
  ASSERT_EQ(game->plies(), Game::MAX_PLIES);
  EXPECT_FALSE(game->play(game->moveAt(0)));

  // The longest game fits its text and loads again.
  const auto text = std::make_unique<char[]>(Game::TEXT_BYTES);
  const size_t length = game->serialize(text.get(), Game::TEXT_BYTES);
  EXPECT_LT(length, Game::TEXT_BYTES);
  auto loaded = std::make_unique<Game>();
  ASSERT_TRUE(loaded->deserialize(text.get(), length));
  EXPECT_EQ(loaded->plies(), Game::MAX_PLIES);
  EXPECT_EQ(loaded->result(), Result::TooLong);
  EXPECT_EQ(loaded->position().key(), game->position().key());
}

TEST(ChessGame, SpecialMovesSurviveSavingAndLoading) {
  // Castling both ways, en passant and a promotion to a knight.
  const char* line =
      "e2e4 a7a5 e4e5 d7d5 e5d6 a5a4 d6c7 a4a3 c7b8n a3b2 g1f3 b2a1q f1c4 a1b1 e1g1 c8g4 b8a6 d8d5 "
      "c4d5 e8c8";
  const auto game = played(line);
  EXPECT_EQ(game->result(), Result::Playing);
  EXPECT_EQ(game->plies(), 20);
  EXPECT_EQ(game->position().at(6), chess::King) << "White castled short";
  EXPECT_EQ(game->position().at(5), chess::Rook);
  EXPECT_EQ(game->position().at(58), chess::King | chess::BLACK) << "Black castled long";
  EXPECT_EQ(game->position().at(59), chess::Rook | chess::BLACK);
  EXPECT_EQ(game->position().at(40), chess::Knight) << "the promoted knight, now on a6";

  const auto text = std::make_unique<char[]>(Game::TEXT_BYTES);
  const size_t length = game->serialize(text.get(), Game::TEXT_BYTES);
  EXPECT_EQ(std::string(text.get(), length), std::string(line) + " ");
  auto again = std::make_unique<Game>();
  ASSERT_TRUE(again->deserialize(text.get(), length));
  EXPECT_EQ(again->plies(), game->plies());
  EXPECT_EQ(again->position().key(), game->position().key());
}

TEST(ChessGame, LoadingStopsAtALineEnd) {
  const char text[] = "e2e4 e7e5\ng1f3";
  auto game = std::make_unique<Game>();
  ASSERT_TRUE(game->deserialize(text, sizeof(text) - 1));
  EXPECT_EQ(game->plies(), 2);
}

TEST(ChessGame, BadSavedGamesLoadAsNewGames) {
  auto game = std::make_unique<Game>();
  for (const char* text : {"e2e5", "e2e4 e7e5 zz", "e2e4 e7", "e2e4x e7e5", "f2f3 e7e5 g2g4 d8h4 a2a3"}) {
    EXPECT_FALSE(game->deserialize(text, strlen(text))) << text;
    EXPECT_EQ(game->plies(), 0) << text;
    EXPECT_EQ(game->result(), Result::Playing) << text;
  }
  EXPECT_TRUE(game->deserialize("", 0));
  EXPECT_EQ(game->plies(), 0);
}

TEST(ChessGame, SerializeKeepsToItsBuffer) {
  const auto game = played("e2e4 e7e5 g1f3");
  char small[13];
  memset(small, 'x', sizeof(small));
  const size_t length = game->serialize(small, sizeof(small) - 1);
  EXPECT_EQ(std::string(small, length), "e2e4 e7e5 ") << "only whole moves that fit";
  EXPECT_EQ(small[length], '\0');
  EXPECT_EQ(small[sizeof(small) - 1], 'x');
}

TEST(ChessGame, TakeBack) {
  auto game = played("f2f3 e7e5 g2g4 d8h4");
  ASSERT_EQ(game->result(), Result::Checkmate);
  game->takeBack(2);
  EXPECT_EQ(game->plies(), 2);
  EXPECT_EQ(game->result(), Result::Playing);
  game->takeBack(0);
  game->takeBack(-3);
  EXPECT_EQ(game->plies(), 2) << "nothing to take back";
  EXPECT_FALSE(game->position().blackToMove());
  EXPECT_TRUE(game->play(parse("d2d4")));
  game->takeBack(100);
  EXPECT_EQ(game->plies(), 0);
  EXPECT_EQ(game->position().key(), Position().key());
}

TEST(ChessGame, RepeatableCoversThePositionsSinceThePawnMove) {
  const auto game = played("e2e4 g8f6 g1f3 f6g8");
  int size = 0;
  const uint64_t* keys = game->repeatable(size);
  ASSERT_EQ(size, 4) << "after e4: three quiet moves and the position now";
  EXPECT_EQ(keys[size - 1], game->position().key());
}

TEST(ChessEngine, FindsMateInOne) {
  const auto result = think(fromFen("6k1/5ppp/8/8/8/8/8/R6K w - - 0 1"), 2);
  ASSERT_TRUE(result.found);
  EXPECT_EQ(name(result.move), "a1a8");
  EXPECT_GT(result.score, 29000);
}

TEST(ChessEngine, FindsMateInTwo) {
  // 1.Kf7 leaves only 1...Kh7, and 2.Rh1 is mate. No check mates at once.
  const auto result = think(fromFen("7k/8/5K2/8/8/8/8/6R1 w - - 0 1"), 3);
  ASSERT_TRUE(result.found);
  EXPECT_EQ(name(result.move), "f6f7");
  EXPECT_GT(result.score, 29000);
}

TEST(ChessEngine, TakesAHangingQueen) {
  const auto result = think(fromFen("k7/8/8/3q4/4P3/8/8/K7 w - - 0 1"), 2);
  ASSERT_TRUE(result.found);
  EXPECT_EQ(name(result.move), "e4d5");
}

TEST(ChessEngine, StopsTheScholarsMate) {
  // After 1.e4 e5 2.Qh5 Nc6 3.Bc4, Black must stop Qxf7 mate.
  const auto game = played("e2e4 e7e5 d1h5 b8c6 f1c4");
  const auto result = think(game->position(), 3);
  ASSERT_TRUE(result.found);
  auto next = played("e2e4 e7e5 d1h5 b8c6 f1c4");
  ASSERT_TRUE(next->play(result.move));
  EXPECT_FALSE(next->play(parse("h5f7")) && next->result() == Result::Checkmate) << name(result.move);
}

TEST(ChessEngine, NoMoveWhenTheGameIsOver) {
  const auto mated = played("f2f3 e7e5 g2g4 d8h4");
  EXPECT_FALSE(think(mated->position(), 2).found);
  EXPECT_FALSE(think(fromFen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"), 2).found) << "stalemate";
}

TEST(ChessEngine, EveryLevelPlaysLegalMoves) {
  for (const uint8_t depth : {1, 2, 3}) {
    auto game = std::make_unique<Game>();
    for (int ply = 0; ply < 24 && game->result() == Result::Playing; ++ply) {
      const auto result = think(game->position(), depth, 40, static_cast<uint32_t>(ply * 7 + depth));
      ASSERT_TRUE(result.found);
      ASSERT_TRUE(game->play(result.move)) << "depth " << int(depth) << " ply " << ply << " " << name(result.move);
    }
  }
}

TEST(ChessEngine, SameSeedSameMove) {
  const Position position;
  const auto first = think(position, 2, 60, 1234);
  const auto second = think(position, 2, 60, 1234);
  EXPECT_EQ(name(first.move), name(second.move));
  // With variety, some seed picks another opening move.
  bool differs = false;
  for (uint32_t seed = 0; seed < 32 && !differs; ++seed) {
    differs = name(think(position, 2, 60, seed).move) != name(first.move);
  }
  EXPECT_TRUE(differs);
}

TEST(ChessEngine, AStoppedSearchStillHasAMove) {
  chess::Engine engine;
  ASSERT_TRUE(engine.begin());
  chess::SearchLimits limits;
  limits.depth = 6;
  const auto stopNow = [](void*) { return true; };
  const auto result = engine.think(Position(), limits, nullptr, 0, stopNow, nullptr);
  ASSERT_TRUE(result.found);
  EXPECT_GE(result.depth, 1);
  EXPECT_LT(result.depth, 6);
  Position position;
  EXPECT_TRUE(position.play(result.move));
}

TEST(ChessEngine, KeepsToItsNodeBudget) {
  chess::Engine engine;
  ASSERT_TRUE(engine.begin());
  chess::SearchLimits limits;
  limits.depth = 8;
  limits.nodes = 20000;
  const auto result = engine.think(Position(), limits);
  ASSERT_TRUE(result.found);
  EXPECT_LT(result.nodes, 20000u + 4096u);
}

TEST(ChessEngine, AvoidsRepeatingWhenAhead) {
  // White is a queen up. Going back to a position already seen counts as a draw.
  const Position position = fromFen("6k1/8/8/8/8/8/5Q2/6K1 w - - 4 3");
  chess::Engine engine;
  ASSERT_TRUE(engine.begin());
  chess::SearchLimits limits;
  limits.depth = 2;
  Move legal[chess::MAX_MOVES];
  const int count = position.legalMoves(legal);
  ASSERT_GT(count, 2);
  // Pretend every move but one leads to a seen position.
  uint64_t seen[chess::MAX_MOVES];
  int seenCount = 0;
  for (int i = 1; i < count; ++i) {
    Position next = position;
    ASSERT_TRUE(next.play(legal[i]));
    seen[seenCount++] = next.key();
  }
  const auto result = engine.think(position, limits, seen, seenCount);
  ASSERT_TRUE(result.found);
  EXPECT_EQ(name(result.move), name(legal[0]));
}

TEST(ChessEngine, TakesAMateOnTheHundredthQuietMove) {
  // Ra8 is mate, and also the hundredth move without a capture: the mate counts.
  const auto result = think(fromFen("7k/8/6K1/8/8/8/8/R7 w - - 99 80"), 2);
  ASSERT_TRUE(result.found);
  EXPECT_EQ(name(result.move), "a1a8");
  EXPECT_GT(result.score, 29000);
}

TEST(ChessEngine, PlaysAForcedMoveWithoutSearching) {
  // The rook on a8 gives check and the rook on c2 leaves the king one square.
  const auto result = think(fromFen("r6k/8/8/8/8/8/2r5/K7 w - - 0 1"), 5);
  ASSERT_TRUE(result.found);
  EXPECT_EQ(name(result.move), "a1b1");
  EXPECT_EQ(result.nodes, 0u);
}

TEST(ChessEngine, VarietyNeverPassesByAMate) {
  for (uint32_t seed = 0; seed < 16; ++seed) {
    const auto result = think(fromFen("7k/8/6K1/8/8/8/8/R7 w - - 0 1"), 3, 100, seed);
    ASSERT_TRUE(result.found);
    EXPECT_EQ(name(result.move), "a1a8") << "seed " << seed;
  }
}

TEST(ChessEngine, TheHardLevelPlaysLegalMoves) {
  // The numbers of the Hard level in ChessActivity.cpp, without its time limit.
  chess::Engine engine;
  ASSERT_TRUE(engine.begin());
  chess::SearchLimits limits;
  limits.depth = 5;
  limits.nodes = 400000;
  limits.variety = 10;
  auto game = std::make_unique<Game>();
  for (int ply = 0; ply < 10 && game->result() == Result::Playing; ++ply) {
    limits.seed = static_cast<uint32_t>(ply);
    int seenCount = 0;
    const uint64_t* seen = game->repeatable(seenCount);
    const auto result = engine.think(game->position(), limits, seen, seenCount);
    ASSERT_TRUE(result.found);
    EXPECT_GE(result.depth, 1);
    ASSERT_TRUE(game->play(result.move)) << "ply " << ply << " " << name(result.move);
  }
}

TEST(ChessEngine, WithoutMemoryThereIsNoMove) {
  chess::Engine engine;  // begin() not called
  chess::SearchLimits limits;
  EXPECT_FALSE(engine.think(Position(), limits).found);
}
