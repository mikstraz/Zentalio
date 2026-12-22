#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

// The meditation history behind the Meditate page: day streak, minutes this week and
// totals. No hardware or file access here, so host tests can drive it; the SD card side
// is MeditationLog.h.
//
// The log is text, one line for each entry:
//   <local day> <minutes>[ <sessions>]
// local day counts days since 1970-01-01, as readingstats::localDay() gives it.
// sessions is left out when it is 1. A line with day 0 holds the totals of history
// older than the log keeps by day.
namespace meditationlog {

struct Entry {
  int32_t day = 0;
  uint32_t minutes = 0;
  uint32_t sessions = 1;
};

constexpr uint32_t MAX_SESSION_MINUTES = 24 * 60;
// Longest line formatLine() writes, with its newline and a closing zero.
constexpr size_t MAX_LINE = 40;

// Parses one line without its newline; false when it is not an entry.
bool parseLine(const char* line, size_t length, Entry& out);
// Writes the entry's line with its newline. Returns its length, or 0 when size is too small.
size_t formatLine(const Entry& entry, char* out, size_t size);

struct Summary {
  bool valid = false;        // false while the clock is not set
  uint16_t streakDays = 0;   // days in a row with a session, up to today or yesterday
  uint32_t weekMinutes = 0;  // this week, Monday to Sunday
  uint32_t todayMinutes = 0;
  uint32_t totalSessions = 0;
  uint32_t totalMinutes = 0;
};

class Aggregator {
 public:
  // Days looked at for the streak; a longer streak shows as this many days.
  static constexpr int HISTORY_DAYS = 400;

  // today is the local day number; 0 or less means the clock is not set.
  explicit Aggregator(int32_t today);
  void add(const Entry& entry);
  Summary finish();

 private:
  Summary summary;
  int32_t today;
  int32_t weekStart = 0;
  uint8_t practised[(HISTORY_DAYS + 7) / 8] = {};  // one bit a day; bit 0 is today
};

// Rewrites a log that has grown: one line for each of the KEPT_DAYS days up to
// newestDay, and one totals line for everything else.
class Compactor {
 public:
  static constexpr int KEPT_DAYS = 400;

  // newestDay: the newest day to keep by date. Entries dated after it (logged with a
  // clock that ran ahead) join the totals. ok() is false when memory is short.
  explicit Compactor(int32_t newestDay);
  bool ok() const { return days != nullptr; }
  void add(const Entry& entry);
  // The lines of the compacted log, oldest first. Returns the line's length, 0 at the end.
  size_t nextLine(char* out, size_t size);

 private:
  struct Day {
    uint32_t minutes = 0;
    uint32_t sessions = 0;
  };
  int32_t newest;
  Entry older;                  // day 0: the totals line
  std::unique_ptr<Day[]> days;  // index 0 is newestDay
  int next = KEPT_DAYS;         // KEPT_DAYS: the totals line; then KEPT_DAYS - 1 down to 0
};

}  // namespace meditationlog
