#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tts {

constexpr uint32_t UNKNOWN_SOURCE_OFFSET = UINT32_MAX;

// Joins laid-out words into plain text the way clippings do: a gap between
// source offsets is a space, a paragraph start is a newline, and a rendered
// discretionary hyphen is dropped. The join state carries across take(), so a
// word broken over two pages is read as one word.
class SpeechTextBuilder {
 public:
  void addWord(std::string_view word, uint32_t sourceStart, uint32_t sourceEnd, bool paragraphStart,
               bool discretionaryHyphen);
  // Moves out the text added since the last call.
  std::string take();

 private:
  std::string text_;
  uint32_t lastEnd_ = UNKNOWN_SOURCE_OFFSET;
  bool hasWords_ = false;
  bool lastHyphenated_ = false;
};

// Cuts text into pieces the engine can speak in bounded memory: at sentence
// ends and paragraph breaks, or else at the last clause or word break that
// keeps a piece within maxChars bytes.
class SpeechChunker {
 public:
  explicit SpeechChunker(size_t maxChars) : maxChars_(maxChars) {}

  void append(std::string_view text) { pending_.append(text); }
  // Next piece. Without flush, an unfinished last sentence waits for more text.
  bool next(std::string& out, bool flush);
  void clear() { pending_.clear(); }

 private:
  size_t boundaryWithin(size_t limit) const;
  size_t breakWithin(size_t limit) const;

  std::string pending_;
  size_t maxChars_;
};

}  // namespace tts
