#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

#include "tts/Resampler.h"
#include "tts/SpeechText.h"

namespace {

using tts::SpeechChunker;
using tts::SpeechTextBuilder;
using tts::UNKNOWN_SOURCE_OFFSET;

std::vector<std::string> pieces(SpeechChunker& chunker, const bool flush) {
  std::vector<std::string> out;
  std::string piece;
  while (chunker.next(piece, flush)) out.push_back(piece);
  return out;
}

TEST(SpeechTextBuilder, JoinsBySourceGaps) {
  SpeechTextBuilder builder;
  builder.addWord("Hello", 0, 5, false, false);
  builder.addWord("world.", 6, 12, false, false);
  builder.addWord("\"Hi\"", 12, 16, false, false);  // no gap: no space
  EXPECT_EQ(builder.take(), "Hello world.\"Hi\"");
}

TEST(SpeechTextBuilder, DropsDiscretionaryHyphenAndJoinsWord) {
  SpeechTextBuilder builder;
  builder.addWord("won-", 0, 3, false, true);
  builder.addWord("derful", 3, 9, false, false);
  EXPECT_EQ(builder.take(), "wonderful");
}

TEST(SpeechTextBuilder, KeepsLiteralHyphen) {
  SpeechTextBuilder builder;
  builder.addWord("well-", 0, 5, false, false);
  builder.addWord("known", 5, 10, false, false);
  EXPECT_EQ(builder.take(), "well-known");
}

TEST(SpeechTextBuilder, UnknownOffsetsUseSpacesExceptAfterHyphenation) {
  SpeechTextBuilder builder;
  builder.addWord("A", UNKNOWN_SOURCE_OFFSET, UNKNOWN_SOURCE_OFFSET, false, false);
  builder.addWord("won-", UNKNOWN_SOURCE_OFFSET, UNKNOWN_SOURCE_OFFSET, false, true);
  builder.addWord("der", UNKNOWN_SOURCE_OFFSET, UNKNOWN_SOURCE_OFFSET, false, false);
  EXPECT_EQ(builder.take(), "A wonder");
}

TEST(SpeechTextBuilder, ParagraphStartIsNewlineAndIndentIsDropped) {
  SpeechTextBuilder builder;
  builder.addWord("End.", 0, 4, false, false);
  builder.addWord("\xE2\x80\x83Next", 10, 14, true, false);
  EXPECT_EQ(builder.take(), "End.\nNext");
}

TEST(SpeechTextBuilder, JoinStateCarriesAcrossTake) {
  SpeechTextBuilder builder;
  builder.addWord("Hello", 0, 5, false, false);
  builder.addWord("won-", 6, 9, false, true);
  EXPECT_EQ(builder.take(), "Hello won");
  builder.addWord("derful", 9, 15, false, false);  // next page
  builder.addWord("day", 16, 19, false, false);
  EXPECT_EQ(builder.take(), "derful day");
}

TEST(SpeechChunker, SplitsSentencesIncludingOneEndingTheText) {
  SpeechChunker chunker(160);
  chunker.append("One. Two!  Three?");
  EXPECT_EQ(pieces(chunker, false), (std::vector<std::string>{"One.", "Two!", "Three?"}));
}

TEST(SpeechChunker, KeepsUnfinishedSentenceUntilFlush) {
  SpeechChunker chunker(160);
  chunker.append("One. Two three");
  EXPECT_EQ(pieces(chunker, false), (std::vector<std::string>{"One."}));
  EXPECT_EQ(pieces(chunker, true), (std::vector<std::string>{"Two three"}));
}

TEST(SpeechChunker, CarriesSentenceAcrossPages) {
  SpeechChunker chunker(160);
  chunker.append("He said hel");
  EXPECT_TRUE(pieces(chunker, false).empty());
  chunker.append("lo there. Next");
  EXPECT_EQ(pieces(chunker, false), (std::vector<std::string>{"He said hello there."}));
}

TEST(SpeechChunker, FullStopBeforeLowerCaseOrDigitDoesNotEnd) {
  SpeechChunker chunker(160);
  chunker.append("Use e.g. this one. Pi is 3.14 today. Yes");
  EXPECT_EQ(pieces(chunker, false), (std::vector<std::string>{"Use e.g. this one.", "Pi is 3.14 today."}));
}

TEST(SpeechChunker, ClosingQuotesStayWithTheirSentence) {
  SpeechChunker chunker(160);
  chunker.append(
      "\"Stop!\" she said. \xE2\x80\x9C"
      "Fine.\xE2\x80\x9D Then");
  EXPECT_EQ(pieces(chunker, false), (std::vector<std::string>{"\"Stop!\" she said.",
                                                              "\xE2\x80\x9C"
                                                              "Fine.\xE2\x80\x9D"}));
}

TEST(SpeechChunker, ParagraphBreakEndsAPiece) {
  SpeechChunker chunker(160);
  chunker.append("Chapter One\nIt was");
  EXPECT_EQ(pieces(chunker, false), (std::vector<std::string>{"Chapter One"}));
  EXPECT_EQ(pieces(chunker, true), (std::vector<std::string>{"It was"}));
}

TEST(SpeechChunker, LongSentenceBreaksAtClauseThenSpace) {
  SpeechChunker chunker(20);
  chunker.append("alpha beta, gamma delta epsilon zeta.");
  const auto out = pieces(chunker, true);
  ASSERT_GE(out.size(), 2u);
  EXPECT_EQ(out[0], "alpha beta,");
  for (const auto& piece : out) EXPECT_LE(piece.size(), 20u);
}

TEST(SpeechChunker, OverlongWordIsCutAtCharacterStart) {
  SpeechChunker chunker(5);
  chunker.append("ab\xC3\xA9\xC3\xA9\xC3\xA9");  // "abééé": 8 bytes, no breaks
  const auto out = pieces(chunker, true);
  ASSERT_EQ(out.size(), 2u);
  EXPECT_EQ(out[0], "ab\xC3\xA9");  // 4 bytes: the 5th would split é
  EXPECT_EQ(out[1], "\xC3\xA9\xC3\xA9");
}

std::vector<int16_t> resample(const std::vector<float>& in) {
  tts::Resampler24To16 resampler;
  std::vector<int16_t> out(tts::Resampler24To16::maxOutput(in.size()));
  out.resize(resampler.process(in.data(), in.size(), out.data()));
  return out;
}

double rms(const std::vector<int16_t>& samples, const size_t skip) {
  double sum = 0;
  for (size_t i = skip; i < samples.size(); ++i) sum += static_cast<double>(samples[i]) * samples[i];
  return std::sqrt(sum / static_cast<double>(samples.size() - skip));
}

std::vector<float> sine(const double hz, const size_t count) {
  std::vector<float> out(count);
  for (size_t i = 0; i < count; ++i) out[i] = static_cast<float>(0.5 * std::sin(2 * M_PI * hz * i / 24000.0));
  return out;
}

TEST(Resampler24To16, MakesTwoOutputsPerThreeInputs) {
  EXPECT_EQ(resample(std::vector<float>(300, 0.0f)).size(), 200u);
  EXPECT_EQ(resample(std::vector<float>(299, 0.0f)).size(), 198u);
}

TEST(Resampler24To16, KeepsDcLevel) {
  const auto out = resample(std::vector<float>(3000, 0.5f));
  EXPECT_NEAR(out.back(), 16384, 40);
}

TEST(Resampler24To16, PassesSpeechBandAndRejectsAliases) {
  const double inputRms = 0.5 / std::sqrt(2.0) * 32767;
  EXPECT_NEAR(rms(resample(sine(1000, 24000)), 100), inputRms, inputRms * 0.02);
  // 10 kHz would fold to 6 kHz at 16 kHz; it must be filtered out.
  EXPECT_LT(rms(resample(sine(10000, 24000)), 100), inputRms * 0.01);
}

}  // namespace
