#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Reading statistics from the session history (src/sync/ReadingSessionLog.h).
// No hardware or file access here, so host tests can drive it.
namespace readingstats {

// One line of the history. Hashes are FNV-1a over the decoded strings.
struct Session {
  int64_t start = 0;  // UTC seconds of the first counted page
  uint32_t seconds = 0;
  int32_t tzMinutes = 0;  // UTC offset at the start
  uint16_t fromBp = 0;    // whole-book progress, basis points
  uint16_t toBp = 0;
  uint32_t docHash = 0;
  uint32_t pathHash = 0;
};

uint32_t hashString(const char* text, size_t length);

// Parses one JSON line; false when it is not a session.
bool parseLine(const char* line, size_t length, Session& out);

// Days since 1970-01-01 for a civil date, and back (proleptic Gregorian).
int32_t daysFromCivil(int year, unsigned month, unsigned day);
void civilFromDays(int32_t days, int& year, unsigned& month, unsigned& day);
// 0 = Sunday.
int weekdayFromDays(int32_t days);
int32_t localDay(int64_t utcSeconds, int32_t tzMinutes);
int localHour(int64_t utcSeconds, int32_t tzMinutes);

// A book counts as finished in the session that takes it to this progress.
constexpr uint16_t FINISHED_BP = 9900;

struct Summary {
  bool valid = false;  // false while the clock is not set
  int32_t today = 0;   // local day number
  int year = 0;
  uint8_t month = 0;       // 1..12
  uint8_t dayOfMonth = 0;  // 1..31
  uint8_t weekday = 0;     // 0 = Sunday
  uint8_t daysInMonth = 0;
  uint8_t hour = 0;              // local hour now
  uint32_t weekSeconds[7] = {};  // Monday..Sunday of this week
  uint32_t monthSeconds[31] = {};
  uint32_t weekTotal = 0;
  uint32_t monthTotal = 0;
  uint16_t booksFinishedThisYear = 0;
  uint16_t booksReadThisWeek = 0;
  uint16_t booksReadThisMonth = 0;
  uint16_t streakDays = 0;
  // Reading measured in the current book: time and the progress it covered.
  uint32_t bookSeconds = 0;
  uint32_t bookProgressBp = 0;

  // Seconds left in the current book at the measured pace; 0 when unknown.
  uint32_t secondsLeft(uint16_t currentBp) const;
};

class Aggregator {
 public:
  // Days kept for the streak; a longer streak shows as this many days.
  static constexpr int HISTORY_DAYS = 400;

  Aggregator(int64_t nowUtc, int32_t nowTzMinutes, uint32_t currentBookPathHash);
  void add(const Session& session);
  Summary finish();

 private:
  static void addUnique(std::vector<uint32_t>& set, uint32_t value);

  Summary summary;
  int32_t weekStart = 0;
  int32_t monthStart = 0;
  int32_t yearStart = 0;
  uint32_t currentBook = 0;
  std::unique_ptr<uint32_t[]> daySeconds;  // index 0 = today
  std::vector<uint32_t> finishedThisYear;
  std::vector<uint32_t> readThisWeek;
  std::vector<uint32_t> readThisMonth;
};

}  // namespace readingstats
