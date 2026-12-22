#if CROSSPOINT_TTS

#include "SpeechText.h"

#include <initializer_list>

namespace tts {
namespace {

bool isSpace(const char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }

bool isLower(const char c) { return c >= 'a' && c <= 'z'; }

// Byte length of the UTF-8 sequence at text[i] if it is one of `marks`.
size_t matchAny(std::string_view text, const size_t i, std::initializer_list<std::string_view> marks) {
  for (const auto mark : marks) {
    if (text.substr(i, mark.size()) == mark) return mark.size();
  }
  return 0;
}

size_t sentenceEndAt(std::string_view text, const size_t i) {
  return matchAny(text, i, {".", "!", "?", "\xE2\x80\xA6" /* … */});
}

size_t closerAt(std::string_view text, const size_t i) {
  return matchAny(text, i, {"\"", "'", ")", "]", "\xE2\x80\x99" /* ’ */, "\xE2\x80\x9D" /* ” */, "\xC2\xBB" /* » */});
}

size_t clauseBreakAt(std::string_view text, const size_t i) {
  return matchAny(text, i, {",", ";", ":", "\xE2\x80\x94" /* — */, "\xE2\x80\x93" /* – */});
}

// Removes leading whitespace, a no-break space or an em-space indent.
std::string_view cleanWord(std::string_view word) {
  for (;;) {
    if (!word.empty() && isSpace(word.front())) {
      word.remove_prefix(1);
    } else if (word.substr(0, 2) == "\xC2\xA0") {
      word.remove_prefix(2);
    } else if (word.substr(0, 3) == "\xE2\x80\x83") {
      word.remove_prefix(3);
    } else {
      return word;
    }
  }
}

}  // namespace

void SpeechTextBuilder::addWord(std::string_view word, const uint32_t sourceStart, const uint32_t sourceEnd,
                                const bool paragraphStart, const bool discretionaryHyphen) {
  word = cleanWord(word);
  if (word.empty()) return;

  if (hasWords_) {
    const bool sourceKnown = lastEnd_ != UNKNOWN_SOURCE_OFFSET && sourceStart != UNKNOWN_SOURCE_OFFSET;
    if (paragraphStart) {
      text_.push_back('\n');
    } else if (sourceKnown ? sourceStart > lastEnd_ : !lastHyphenated_) {
      text_.push_back(' ');
    }
  }
  if (discretionaryHyphen && word.back() == '-') word.remove_suffix(1);
  text_.append(word);
  hasWords_ = true;
  lastEnd_ = sourceEnd;
  lastHyphenated_ = discretionaryHyphen;
}

std::string SpeechTextBuilder::take() {
  std::string out;
  out.swap(text_);
  return out;
}

// End of the first sentence or paragraph that finishes within `limit` bytes,
// or 0. A full stop followed by a lower-case word (e.g. "etc. and") does not
// end a sentence; one at the very end of the text does.
size_t SpeechChunker::boundaryWithin(const size_t limit) const {
  const std::string_view text(pending_);
  for (size_t i = 0; i < text.size() && i < limit; ++i) {
    if (text[i] == '\n') return i + 1;
    size_t end = sentenceEndAt(text, i);
    if (end == 0) continue;
    end += i;
    while (end < text.size()) {
      const size_t more = sentenceEndAt(text, end) + closerAt(text, end);
      if (more == 0) break;
      end += more;
    }
    if (end > limit) return 0;
    if (end == text.size()) return end;
    if (!isSpace(text[end])) {
      i = end - 1;
      continue;
    }
    size_t next = end;
    while (next < text.size() && isSpace(text[next])) ++next;
    if (next < text.size() && isLower(text[next])) {
      i = end - 1;
      continue;
    }
    return end;
  }
  return 0;
}

// Last clause break, else last space, that keeps the piece within `limit`.
size_t SpeechChunker::breakWithin(const size_t limit) const {
  const std::string_view text(pending_);
  size_t clause = 0;
  size_t space = 0;
  for (size_t i = 0; i < text.size() && i < limit; ++i) {
    if (const size_t len = clauseBreakAt(text, i); len != 0 && i + len <= limit) clause = i + len;
    if (isSpace(text[i])) space = i;
  }
  if (clause != 0) return clause;
  if (space != 0) return space;
  // One word longer than the limit: cut at a UTF-8 character start.
  size_t cut = limit;
  while (cut > 1 && (static_cast<uint8_t>(text[cut]) & 0xC0) == 0x80) --cut;
  return cut;
}

bool SpeechChunker::next(std::string& out, const bool flush) {
  size_t start = 0;
  while (start < pending_.size() && isSpace(pending_[start])) ++start;
  pending_.erase(0, start);
  if (pending_.empty()) return false;

  size_t end = boundaryWithin(maxChars_);
  if (end == 0) {
    if (pending_.size() > maxChars_) {
      end = breakWithin(maxChars_);
    } else if (flush) {
      end = pending_.size();
    } else {
      return false;
    }
  }
  out.assign(pending_, 0, end);
  while (!out.empty() && isSpace(out.back())) out.pop_back();
  pending_.erase(0, end);
  return true;
}

}  // namespace tts

#endif  // CROSSPOINT_TTS
