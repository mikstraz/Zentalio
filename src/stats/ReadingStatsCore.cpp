#include "ReadingStatsCore.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace readingstats {
namespace {

constexpr uint32_t FNV_OFFSET = 2166136261u;
constexpr uint32_t FNV_PRIME = 16777619u;
constexpr int32_t SECONDS_PER_DAY = 86400;
// A day counts toward the streak from one minute of reading.
constexpr uint32_t STREAK_MIN_SECONDS = 60;
// The pace estimate needs this much measured reading.
constexpr uint32_t PACE_MIN_SECONDS = 600;
constexpr uint32_t PACE_MIN_BP = 200;
// Faster than this is a jump (chapter list, percent selection), not reading.
constexpr uint32_t PACE_MAX_BP_PER_SECOND = 4;

int64_t floorDiv(const int64_t a, const int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

uint32_t hashByte(const uint32_t hash, const uint8_t byte) { return (hash ^ byte) * FNV_PRIME; }

uint32_t hashUtf8(uint32_t hash, const uint32_t cp) {
  if (cp < 0x80) return hashByte(hash, static_cast<uint8_t>(cp));
  if (cp < 0x800) {
    hash = hashByte(hash, static_cast<uint8_t>(0xC0 | (cp >> 6)));
  } else if (cp < 0x10000) {
    hash = hashByte(hash, static_cast<uint8_t>(0xE0 | (cp >> 12)));
    hash = hashByte(hash, static_cast<uint8_t>(0x80 | ((cp >> 6) & 0x3F)));
  } else {
    hash = hashByte(hash, static_cast<uint8_t>(0xF0 | (cp >> 18)));
    hash = hashByte(hash, static_cast<uint8_t>(0x80 | ((cp >> 12) & 0x3F)));
    hash = hashByte(hash, static_cast<uint8_t>(0x80 | ((cp >> 6) & 0x3F)));
  }
  return hashByte(hash, static_cast<uint8_t>(0x80 | (cp & 0x3F)));
}

// Minimal reader for the flat objects the history holds.
class LineReader {
 public:
  LineReader(const char* text, const size_t length) : p(text), end(text + length) {}

  void skipSpace() {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
  }
  bool consume(const char c) {
    skipSpace();
    if (p >= end || *p != c) return false;
    ++p;
    return true;
  }
  bool peek(const char c) {
    skipSpace();
    return p < end && *p == c;
  }

  // Reads a string after its opening quote; hashes the decoded text and
  // copies up to keySize - 1 bytes into key when given.
  bool string(uint32_t* hash, char* key, const size_t keySize) {
    uint32_t h = FNV_OFFSET;
    size_t keyLength = 0;
    const auto put = [&](const uint32_t cp) {
      h = hashUtf8(h, cp);
      if (key && cp < 0x80 && keyLength + 1 < keySize) key[keyLength++] = static_cast<char>(cp);
    };
    while (p < end) {
      const auto c = static_cast<uint8_t>(*p++);
      if (c == '"') {
        if (key) key[keyLength] = '\0';
        if (hash) *hash = h;
        return true;
      }
      if (c != '\\') {
        // Raw UTF-8 bytes hash as they are.
        h = hashByte(h, c);
        if (key && c < 0x80 && keyLength + 1 < keySize) key[keyLength++] = static_cast<char>(c);
        continue;
      }
      if (p >= end) return false;
      const char e = *p++;
      switch (e) {
        case '"':
        case '\\':
        case '/':
          put(static_cast<uint8_t>(e));
          break;
        case 'b':
          put('\b');
          break;
        case 'f':
          put('\f');
          break;
        case 'n':
          put('\n');
          break;
        case 'r':
          put('\r');
          break;
        case 't':
          put('\t');
          break;
        case 'u': {
          uint32_t cp = 0;
          if (!hex4(cp)) return false;
          if (cp >= 0xD800 && cp < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
            p += 2;
            uint32_t low = 0;
            if (!hex4(low)) return false;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
          }
          put(cp);
          break;
        }
        default:
          return false;
      }
    }
    return false;
  }

  bool number(int64_t& out) {
    skipSpace();
    bool negative = false;
    if (p < end && *p == '-') {
      negative = true;
      ++p;
    }
    if (p >= end || *p < '0' || *p > '9') return false;
    int64_t value = 0;
    while (p < end && *p >= '0' && *p <= '9') {
      value = value * 10 + (*p++ - '0');
      if (value > (int64_t{1} << 53)) return false;
    }
    // Fractions are not expected; skip them if present.
    if (p < end && *p == '.') {
      ++p;
      while (p < end && *p >= '0' && *p <= '9') ++p;
    }
    out = negative ? -value : value;
    return true;
  }

  // Skips a value whose content is not needed.
  bool skipValue() {
    skipSpace();
    if (p >= end) return false;
    if (*p == '"') {
      ++p;
      return string(nullptr, nullptr, 0);
    }
    if (*p == '-' || (*p >= '0' && *p <= '9')) {
      int64_t ignored = 0;
      return number(ignored);
    }
    if (*p == '{' || *p == '[') return false;       // not used by the history
    while (p < end && *p >= 'a' && *p <= 'z') ++p;  // true, false, null
    return true;
  }

 private:
  bool hex4(uint32_t& out) {
    if (end - p < 4) return false;
    out = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = *p++;
      out <<= 4;
      if (c >= '0' && c <= '9') {
        out |= c - '0';
      } else if (c >= 'a' && c <= 'f') {
        out |= c - 'a' + 10;
      } else if (c >= 'A' && c <= 'F') {
        out |= c - 'A' + 10;
      } else {
        return false;
      }
    }
    return true;
  }

  const char* p;
  const char* end;
};

uint16_t clampBp(const int64_t value) { return static_cast<uint16_t>(std::clamp<int64_t>(value, 0, 10000)); }

}  // namespace

uint32_t hashString(const char* text, const size_t length) {
  uint32_t hash = FNV_OFFSET;
  for (size_t i = 0; i < length; ++i) hash = hashByte(hash, static_cast<uint8_t>(text[i]));
  return hash;
}

bool parseLine(const char* line, const size_t length, Session& out) {
  LineReader reader(line, length);
  if (!reader.consume('{')) return false;
  Session session;
  bool haveDoc = false;
  bool haveStart = false;
  bool haveSeconds = false;
  if (!reader.peek('}')) {
    do {
      if (!reader.consume('"')) return false;
      char key[8];
      if (!reader.string(nullptr, key, sizeof(key))) return false;
      if (!reader.consume(':')) return false;
      int64_t number = 0;
      if (strcmp(key, "doc") == 0 || strcmp(key, "path") == 0) {
        if (!reader.consume('"')) return false;
        uint32_t hash = 0;
        if (!reader.string(&hash, nullptr, 0)) return false;
        if (key[0] == 'd') {
          session.docHash = hash;
          haveDoc = true;
        } else {
          session.pathHash = hash;
        }
      } else if (strcmp(key, "start") == 0 || strcmp(key, "secs") == 0 || strcmp(key, "tz") == 0 ||
                 strcmp(key, "from") == 0 || strcmp(key, "to") == 0) {
        if (!reader.number(number)) return false;
        if (key[0] == 's' && key[1] == 't') {
          session.start = number;
          haveStart = true;
        } else if (key[0] == 's') {
          if (number <= 0 || number > 7 * SECONDS_PER_DAY) return false;
          session.seconds = static_cast<uint32_t>(number);
          haveSeconds = true;
        } else if (key[0] == 't' && key[1] == 'z') {
          session.tzMinutes = static_cast<int32_t>(std::clamp<int64_t>(number, -720, 840));
        } else if (key[0] == 'f') {
          session.fromBp = clampBp(number);
        } else {
          session.toBp = clampBp(number);
        }
      } else if (!reader.skipValue()) {
        return false;
      }
    } while (reader.consume(','));
  }
  if (!reader.consume('}')) return false;
  if (!haveDoc || !haveStart || !haveSeconds || session.start <= 0) return false;
  out = session;
  return true;
}

int32_t daysFromCivil(int year, const unsigned month, const unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const auto yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + static_cast<int32_t>(dayOfEra) - 719468;
}

void civilFromDays(int32_t days, int& year, unsigned& month, unsigned& day) {
  days += 719468;
  const int era = (days >= 0 ? days : days - 146096) / 146097;
  const auto dayOfEra = static_cast<unsigned>(days - era * 146097);
  const unsigned yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
  const unsigned dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
  const unsigned mp = (5 * dayOfYear + 2) / 153;
  day = dayOfYear - (153 * mp + 2) / 5 + 1;
  month = mp < 10 ? mp + 3 : mp - 9;
  year = static_cast<int>(yearOfEra) + era * 400 + (month <= 2);
}

int weekdayFromDays(const int32_t days) { return static_cast<int>(floorDiv(int64_t{days} + 4, 7) * -7 + days + 4); }

int32_t localDay(const int64_t utcSeconds, const int32_t tzMinutes) {
  return static_cast<int32_t>(floorDiv(utcSeconds + int64_t{tzMinutes} * 60, SECONDS_PER_DAY));
}

int localHour(const int64_t utcSeconds, const int32_t tzMinutes) {
  const int64_t local = utcSeconds + int64_t{tzMinutes} * 60;
  return static_cast<int>((local - floorDiv(local, SECONDS_PER_DAY) * SECONDS_PER_DAY) / 3600);
}

uint32_t Summary::secondsLeft(const uint16_t currentBp) const {
  if (bookSeconds < PACE_MIN_SECONDS || bookProgressBp < PACE_MIN_BP || currentBp >= 10000) return 0;
  return static_cast<uint32_t>(uint64_t{10000u - currentBp} * bookSeconds / bookProgressBp);
}

Aggregator::Aggregator(const int64_t nowUtc, const int32_t nowTzMinutes, const uint32_t currentBookPathHash)
    : currentBook(currentBookPathHash), daySeconds(new (std::nothrow) uint32_t[HISTORY_DAYS]()) {
  if (nowUtc <= 0) return;
  summary.valid = true;
  summary.today = localDay(nowUtc, nowTzMinutes);
  int year = 0;
  unsigned month = 0;
  unsigned day = 0;
  civilFromDays(summary.today, year, month, day);
  summary.year = year;
  summary.month = static_cast<uint8_t>(month);
  summary.dayOfMonth = static_cast<uint8_t>(day);
  summary.weekday = static_cast<uint8_t>(weekdayFromDays(summary.today));
  summary.hour = static_cast<uint8_t>(localHour(nowUtc, nowTzMinutes));
  monthStart = daysFromCivil(year, month, 1);
  const int32_t nextMonth = month == 12 ? daysFromCivil(year + 1, 1, 1) : daysFromCivil(year, month + 1, 1);
  summary.daysInMonth = static_cast<uint8_t>(nextMonth - monthStart);
  yearStart = daysFromCivil(year, 1, 1);
  weekStart = summary.today - (summary.weekday + 6) % 7;  // weeks start on Monday
}

void Aggregator::addUnique(std::vector<uint32_t>& set, const uint32_t value) {
  if (std::find(set.begin(), set.end(), value) == set.end()) set.push_back(value);
}

void Aggregator::add(const Session& session) {
  if (!summary.valid) return;
  int32_t day = localDay(session.start, session.tzMinutes);
  // A session stamped a little ahead (clock adjusted since) counts as today.
  if (day > summary.today + 1) return;
  day = std::min(day, summary.today);
  const int32_t age = summary.today - day;
  if (daySeconds && age < HISTORY_DAYS) daySeconds[age] += session.seconds;
  if (day >= weekStart) {
    summary.weekSeconds[day - weekStart] += session.seconds;
    addUnique(readThisWeek, session.docHash);
  }
  if (day >= monthStart) {
    summary.monthSeconds[day - monthStart] += session.seconds;
    addUnique(readThisMonth, session.docHash);
  }
  if (day >= yearStart && session.toBp >= FINISHED_BP && session.fromBp < FINISHED_BP) {
    addUnique(finishedThisYear, session.docHash);
  }
  if (currentBook != 0 && session.pathHash == currentBook && session.toBp > session.fromBp) {
    const uint32_t covered = session.toBp - session.fromBp;
    if (covered <= session.seconds * PACE_MAX_BP_PER_SECOND) {
      summary.bookSeconds += session.seconds;
      summary.bookProgressBp += covered;
    }
  }
}

Summary Aggregator::finish() {
  if (!summary.valid) return summary;
  for (const uint32_t s : summary.weekSeconds) summary.weekTotal += s;
  for (const uint32_t s : summary.monthSeconds) summary.monthTotal += s;
  summary.booksFinishedThisYear = static_cast<uint16_t>(finishedThisYear.size());
  summary.booksReadThisWeek = static_cast<uint16_t>(readThisWeek.size());
  summary.booksReadThisMonth = static_cast<uint16_t>(readThisMonth.size());
  if (daySeconds) {
    // Today not read yet keeps yesterday's streak alive.
    int age = daySeconds[0] >= STREAK_MIN_SECONDS ? 0 : 1;
    while (age < HISTORY_DAYS && daySeconds[age] >= STREAK_MIN_SECONDS) {
      ++summary.streakDays;
      ++age;
    }
  }
  return summary;
}

}  // namespace readingstats
