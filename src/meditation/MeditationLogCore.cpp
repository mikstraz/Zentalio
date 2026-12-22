#include "MeditationLogCore.h"

#include <algorithm>
#include <cstdio>
#include <new>

#include "stats/ReadingStatsCore.h"

namespace meditationlog {

namespace {

// Reads a decimal number of at most 10 digits and moves p past it.
bool readNumber(const char*& p, const char* end, uint32_t& out) {
  const char* start = p;
  uint64_t value = 0;
  while (p < end && *p >= '0' && *p <= '9' && p - start < 10) value = value * 10 + static_cast<uint64_t>(*p++ - '0');
  if (p == start || value > UINT32_MAX || (p < end && *p >= '0' && *p <= '9')) return false;
  out = static_cast<uint32_t>(value);
  return true;
}

void addCapped(uint32_t& total, const uint32_t value) {
  total = value > UINT32_MAX - total ? UINT32_MAX : total + value;
}

}  // namespace

bool parseLine(const char* line, size_t length, Entry& out) {
  if (length > 0 && line[length - 1] == '\r') --length;
  const char* p = line;
  const char* end = line + length;
  uint32_t day = 0;
  Entry entry;
  if (!readNumber(p, end, day) || day > INT32_MAX) return false;
  if (p == end || *p++ != ' ') return false;
  if (!readNumber(p, end, entry.minutes)) return false;
  if (p < end) {
    if (*p++ != ' ' || !readNumber(p, end, entry.sessions)) return false;
  }
  if (p != end || entry.minutes == 0 || entry.sessions == 0) return false;
  // A dated line holds one day: no more minutes than its sessions could last.
  if (day != 0 && entry.minutes / entry.sessions > MAX_SESSION_MINUTES) return false;
  entry.day = static_cast<int32_t>(day);
  out = entry;
  return true;
}

size_t formatLine(const Entry& entry, char* out, const size_t size) {
  const int length =
      entry.sessions == 1
          ? snprintf(out, size, "%ld %lu\n", static_cast<long>(entry.day), static_cast<unsigned long>(entry.minutes))
          : snprintf(out, size, "%ld %lu %lu\n", static_cast<long>(entry.day),
                     static_cast<unsigned long>(entry.minutes), static_cast<unsigned long>(entry.sessions));
  return length > 0 && static_cast<size_t>(length) < size ? static_cast<size_t>(length) : 0;
}

Aggregator::Aggregator(const int32_t todayDay) : today(todayDay) {
  if (today <= 0) return;
  summary.valid = true;
  // Weeks start on Monday, as in the reading statistics.
  weekStart = today - (readingstats::weekdayFromDays(today) + 6) % 7;
}

void Aggregator::add(const Entry& entry) {
  if (!summary.valid) return;
  addCapped(summary.totalSessions, entry.sessions);
  addCapped(summary.totalMinutes, entry.minutes);
  if (entry.day <= 0) return;  // totals of older history
  // A session dated a little ahead (clock adjusted since) counts as today; one dated
  // further ahead was logged with a wrong clock and counts in the totals only.
  if (entry.day > today + 1) return;
  const int32_t day = std::min<int32_t>(entry.day, today);
  const int32_t age = today - day;
  if (age < HISTORY_DAYS) practised[age / 8] |= static_cast<uint8_t>(1u << (age % 8));
  if (day >= weekStart) addCapped(summary.weekMinutes, entry.minutes);
  if (day == today) addCapped(summary.todayMinutes, entry.minutes);
}

Summary Aggregator::finish() {
  if (!summary.valid) return summary;
  const auto on = [this](const int age) { return (practised[age / 8] >> (age % 8)) & 1u; };
  // No session yet today keeps yesterday's streak alive.
  int age = on(0) ? 0 : 1;
  while (age < HISTORY_DAYS && on(age)) {
    ++summary.streakDays;
    ++age;
  }
  return summary;
}

Compactor::Compactor(const int32_t newestDay) : newest(newestDay), days(new (std::nothrow) Day[KEPT_DAYS]()) {
  older.sessions = 0;
}

void Compactor::add(const Entry& entry) {
  if (!days) return;
  const int64_t age = int64_t{newest} - entry.day;
  if (entry.day > 0 && age >= 0 && age < KEPT_DAYS) {
    addCapped(days[age].minutes, entry.minutes);
    addCapped(days[age].sessions, entry.sessions);
  } else {
    addCapped(older.minutes, entry.minutes);
    addCapped(older.sessions, entry.sessions);
  }
}

size_t Compactor::nextLine(char* out, const size_t size) {
  if (!days) return 0;
  if (next == KEPT_DAYS) {
    --next;
    if (older.sessions > 0 && older.minutes > 0) return formatLine(older, out, size);
  }
  while (next >= 0) {
    const int age = next--;
    if (days[age].sessions == 0 || days[age].minutes == 0) continue;
    Entry entry;
    entry.day = newest - age;
    entry.minutes = days[age].minutes;
    entry.sessions = days[age].sessions;
    return formatLine(entry, out, size);
  }
  return 0;
}

}  // namespace meditationlog
