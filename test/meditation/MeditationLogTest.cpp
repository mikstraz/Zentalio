#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "meditation/MeditationLogCore.h"
#include "stats/ReadingStatsCore.h"

using namespace meditationlog;

namespace {

// 2026-12-21, a Monday: the same day the reading statistics tests use.
constexpr int32_t TODAY = 20808;

bool parse(const std::string& text, Entry& out) { return parseLine(text.data(), text.size(), out); }

std::string format(const int32_t day, const uint32_t minutes, const uint32_t sessions = 1) {
  Entry entry;
  entry.day = day;
  entry.minutes = minutes;
  entry.sessions = sessions;
  char line[MAX_LINE];
  const size_t length = formatLine(entry, line, sizeof(line));
  return std::string(line, length);
}

// Reads a whole log the way the storage layer does: complete lines only, skipping what
// does not parse.
template <typename Sink>
void feedText(const std::string& text, Sink& sink) {
  size_t start = 0;
  for (size_t end; (end = text.find('\n', start)) != std::string::npos; start = end + 1) {
    Entry entry;
    if (parseLine(text.data() + start, end - start, entry)) sink.add(entry);
  }
}

Summary summarise(const std::string& text, const int32_t today = TODAY) {
  Aggregator aggregator(today);
  feedText(text, aggregator);
  return aggregator.finish();
}

std::string compact(const std::string& text, const int32_t newestDay) {
  Compactor compactor(newestDay);
  EXPECT_TRUE(compactor.ok());
  feedText(text, compactor);
  std::string out;
  char line[MAX_LINE];
  while (const size_t length = compactor.nextLine(line, sizeof(line))) out.append(line, length);
  return out;
}

size_t lineCount(const std::string& text) { return static_cast<size_t>(std::count(text.begin(), text.end(), '\n')); }

void expectSame(const Summary& a, const Summary& b) {
  EXPECT_EQ(a.valid, b.valid);
  EXPECT_EQ(a.streakDays, b.streakDays);
  EXPECT_EQ(a.weekMinutes, b.weekMinutes);
  EXPECT_EQ(a.todayMinutes, b.todayMinutes);
  EXPECT_EQ(a.totalSessions, b.totalSessions);
  EXPECT_EQ(a.totalMinutes, b.totalMinutes);
}

}  // namespace

TEST(MeditationLogParse, ReadsWrittenLines) {
  EXPECT_EQ(format(TODAY, 15), "20808 15\n");
  EXPECT_EQ(format(TODAY, 45, 3), "20808 45 3\n");
  EXPECT_EQ(format(0, 1200, 80), "0 1200 80\n");

  Entry entry;
  ASSERT_TRUE(parse("20808 15", entry));
  EXPECT_EQ(entry.day, TODAY);
  EXPECT_EQ(entry.minutes, 15u);
  EXPECT_EQ(entry.sessions, 1u);

  ASSERT_TRUE(parse("20808 45 3", entry));
  EXPECT_EQ(entry.minutes, 45u);
  EXPECT_EQ(entry.sessions, 3u);

  // A line ending written by another tool.
  ASSERT_TRUE(parse("20807 20\r", entry));
  EXPECT_EQ(entry.day, TODAY - 1);
  EXPECT_EQ(entry.minutes, 20u);

  // The totals line may hold more minutes than a day has.
  ASSERT_TRUE(parse("0 100000 900", entry));
  EXPECT_EQ(entry.day, 0);
  EXPECT_EQ(entry.minutes, 100000u);
  EXPECT_EQ(entry.sessions, 900u);

  // The largest values still fit a line.
  const std::string widest = format(INT32_MAX, UINT32_MAX, UINT32_MAX);
  EXPECT_EQ(widest.size() + 1, size_t{34});
  EXPECT_LE(widest.size() + 1, MAX_LINE);
}

TEST(MeditationLogParse, FormatNeedsRoomForTheLine) {
  Entry entry;
  entry.day = TODAY;
  entry.minutes = 15;
  char line[MAX_LINE];
  EXPECT_EQ(formatLine(entry, line, 9), 0u);  // "20808 15\n" needs 10 bytes with its zero
  EXPECT_EQ(formatLine(entry, line, 10), 9u);
}

TEST(MeditationLogParse, RejectsDamagedLines) {
  Entry entry;
  entry.minutes = 77;
  for (const char* bad : {"",
                          " ",
                          "abc",
                          "20808",
                          "20808 ",
                          "20808 x",
                          "20808 15x",
                          "20808  15",
                          " 20808 15",
                          "20808 15 ",
                          "20808 15 2 9",
                          "20808 15 two",
                          "-5 10",
                          "20808 -10",
                          "20808 0",
                          "20808 15 0",
                          "20808,15",
                          "20808\t15",
                          "2080815",
                          "99999999999 10",  // more than ten digits
                          "20808 99999999999",
                          "4294967295 10",     // not a day number
                          "20808 4294967296",  // past 32 bits
                          "20808 1441",        // longer than a day
                          "20808 2882 2",
                          "{\"day\":20808}"}) {
    EXPECT_FALSE(parse(bad, entry)) << "'" << bad << "'";
  }
  // A failed parse leaves the entry alone.
  EXPECT_EQ(entry.minutes, 77u);

  EXPECT_TRUE(parse("20808 1440", entry));
  EXPECT_TRUE(parse("20808 2880 2", entry));
}

TEST(MeditationLogSummary, EmptyLogIsValidAndZero) {
  const Summary summary = summarise("");
  EXPECT_TRUE(summary.valid);
  EXPECT_EQ(summary.streakDays, 0);
  EXPECT_EQ(summary.weekMinutes, 0u);
  EXPECT_EQ(summary.todayMinutes, 0u);
  EXPECT_EQ(summary.totalSessions, 0u);
  EXPECT_EQ(summary.totalMinutes, 0u);
}

TEST(MeditationLogSummary, StreakCountsConsecutiveDays) {
  std::string log;
  for (int age = 5; age >= 0; --age) log += format(TODAY - age, 10);
  Summary summary = summarise(log);
  EXPECT_EQ(summary.streakDays, 6);
  EXPECT_EQ(summary.totalSessions, 6u);
  EXPECT_EQ(summary.totalMinutes, 60u);
  EXPECT_EQ(summary.todayMinutes, 10u);

  // Two sessions on one day are one day of the streak; the order of lines does not matter.
  log = format(TODAY, 5) + format(TODAY - 2, 10) + format(TODAY - 1, 10) + format(TODAY, 20);
  summary = summarise(log);
  EXPECT_EQ(summary.streakDays, 3);
  EXPECT_EQ(summary.todayMinutes, 25u);
  EXPECT_EQ(summary.totalSessions, 4u);
}

TEST(MeditationLogSummary, GapEndsTheStreak) {
  const std::string log = format(TODAY - 6, 10) + format(TODAY - 5, 10) + format(TODAY - 4, 10) +
                          format(TODAY - 2, 10) + format(TODAY - 1, 10) + format(TODAY, 10);
  EXPECT_EQ(summarise(log).streakDays, 3);
}

TEST(MeditationLogSummary, YesterdayKeepsTheStreakAlive) {
  const std::string log = format(TODAY - 3, 10) + format(TODAY - 2, 10) + format(TODAY - 1, 10);
  Summary summary = summarise(log);
  EXPECT_EQ(summary.streakDays, 3);
  EXPECT_EQ(summary.todayMinutes, 0u);

  // The session of the day adds to it.
  EXPECT_EQ(summarise(log + format(TODAY, 10)).streakDays, 4);

  // A day later with no session, the streak is over.
  summary = summarise(log, TODAY + 1);
  EXPECT_EQ(summary.streakDays, 0);
  EXPECT_EQ(summary.totalSessions, 3u);
}

TEST(MeditationLogSummary, WeekStartsOnMonday) {
  ASSERT_EQ(readingstats::weekdayFromDays(TODAY), 1);  // Monday
  // Sunday to the Monday after: 1, 2, 4, 8 ... minutes, so sums name their days.
  std::string log;
  for (int offset = -1; offset <= 7; ++offset) log += format(TODAY + offset, 1u << (offset + 1));

  // Monday: Sunday's session belongs to last week.
  Summary summary = summarise(log, TODAY);
  EXPECT_EQ(summary.weekMinutes, 2u + 4u);  // today, and tomorrow's line counted as today
  // Thursday: Monday to Thursday, and Friday's line counted as today.
  summary = summarise(log, TODAY + 3);
  EXPECT_EQ(summary.weekMinutes, 2u + 4u + 8u + 16u + 32u);
  // Sunday: the whole week, Monday to Sunday; the next Monday's line counts as today.
  summary = summarise(log, TODAY + 6);
  EXPECT_EQ(summary.weekMinutes, 2u + 4u + 8u + 16u + 32u + 64u + 128u + 256u);
  // The Monday after: a new week.
  summary = summarise(log, TODAY + 7);
  EXPECT_EQ(summary.weekMinutes, 256u);
  EXPECT_EQ(summary.todayMinutes, 256u);
  EXPECT_EQ(summary.streakDays, 9);

  // Without lines from the future the sums are exact.
  log = format(TODAY - 1, 30) + format(TODAY, 12) + format(TODAY + 2, 20);
  summary = summarise(log, TODAY + 2);
  EXPECT_EQ(summary.weekMinutes, 32u);
  EXPECT_EQ(summary.todayMinutes, 20u);
}

TEST(MeditationLogSummary, UnsetClockGivesNoSummary) {
  const std::string log = format(TODAY - 1, 10) + format(TODAY, 10) + format(1, 10) + format(0, 500, 40);
  for (const int32_t today : {0, -1, -20000}) {
    const Summary summary = summarise(log, today);
    EXPECT_FALSE(summary.valid);
    EXPECT_EQ(summary.streakDays, 0);
    EXPECT_EQ(summary.weekMinutes, 0u);
    EXPECT_EQ(summary.todayMinutes, 0u);
    EXPECT_EQ(summary.totalSessions, 0u);
    EXPECT_EQ(summary.totalMinutes, 0u);
  }
}

TEST(MeditationLogSummary, SessionsFromTheFuture) {
  // A day ahead (the clock was set back a little): counts as today.
  Summary summary = summarise(format(TODAY - 1, 10) + format(TODAY + 1, 15));
  EXPECT_EQ(summary.streakDays, 2);
  EXPECT_EQ(summary.todayMinutes, 15u);
  EXPECT_EQ(summary.weekMinutes, 15u);

  // Further ahead (logged with a wrong clock): in the totals only.
  summary = summarise(format(TODAY - 1, 10) + format(TODAY + 2, 15) + format(TODAY + 900, 20));
  EXPECT_EQ(summary.streakDays, 1);
  EXPECT_EQ(summary.todayMinutes, 0u);
  EXPECT_EQ(summary.weekMinutes, 0u);
  EXPECT_EQ(summary.totalSessions, 3u);
  EXPECT_EQ(summary.totalMinutes, 45u);
}

TEST(MeditationLogSummary, TotalsLineAndOldDays) {
  const std::string log = format(0, 5000, 300) + format(TODAY - 1000, 30) + format(TODAY, 10, 2);
  const Summary summary = summarise(log);
  EXPECT_EQ(summary.totalSessions, 303u);
  EXPECT_EQ(summary.totalMinutes, 5040u);
  EXPECT_EQ(summary.streakDays, 1);
  EXPECT_EQ(summary.weekMinutes, 10u);
}

TEST(MeditationLogSummary, LongStreakStopsAtTheHistoryLength) {
  std::string log;
  for (int age = 449; age >= 0; --age) log += format(TODAY - age, 5);
  const Summary summary = summarise(log);
  EXPECT_EQ(summary.streakDays, Aggregator::HISTORY_DAYS);
  EXPECT_EQ(summary.totalSessions, 450u);
}

TEST(MeditationLogSummary, DamagedLinesAreSkipped) {
  const std::string log = "garbage\n" + format(TODAY - 2, 10) + "20807\n" + "\n" + "\r\n" + format(TODAY - 1, 10) +
                          std::string(300, 'x') + "\n" + "20808 15 0\n" + format(TODAY, 20) +
                          "20808 7";  // cut off by a power loss: not a line until it is ended
  const Summary summary = summarise(log);
  EXPECT_TRUE(summary.valid);
  EXPECT_EQ(summary.streakDays, 3);
  EXPECT_EQ(summary.totalSessions, 3u);
  EXPECT_EQ(summary.totalMinutes, 40u);
  EXPECT_EQ(summary.todayMinutes, 20u);
}

TEST(MeditationLogSummary, TotalsDoNotWrap) {
  const std::string log = format(0, UINT32_MAX - 5, UINT32_MAX - 1) + format(TODAY, 10, 3);
  const Summary summary = summarise(log);
  EXPECT_EQ(summary.totalMinutes, UINT32_MAX);
  EXPECT_EQ(summary.totalSessions, UINT32_MAX);
  EXPECT_EQ(summary.todayMinutes, 10u);
}

TEST(MeditationLogCompact, OneLineForEachDayOldestFirst) {
  const std::string log =
      format(TODAY, 10) + format(TODAY - 2, 5) + format(TODAY, 20) + format(TODAY - 2, 7, 2) + format(TODAY - 1, 15);
  EXPECT_EQ(compact(log, TODAY), "20806 12 3\n20807 15\n20808 30 2\n");
}

TEST(MeditationLogCompact, OldDaysJoinTheTotalsLine) {
  const int32_t oldestKept = TODAY - (Compactor::KEPT_DAYS - 1);
  const std::string log = format(0, 100, 10) + format(oldestKept - 1, 30) + format(oldestKept - 500, 20, 2) +
                          format(oldestKept, 11) + format(TODAY, 12);
  const std::string compacted = compact(log, TODAY);
  EXPECT_EQ(compacted, "0 150 13\n" + format(oldestKept, 11) + format(TODAY, 12));
  // Compacting again changes nothing.
  EXPECT_EQ(compact(compacted, TODAY), compacted);
}

TEST(MeditationLogCompact, DaysAfterTheNewestJoinTheTotals) {
  const std::string log = format(TODAY, 10) + format(TODAY + 1, 20) + format(TODAY + 300, 40);
  // The storage layer keeps days up to tomorrow by date.
  EXPECT_EQ(compact(log, TODAY + 1), "0 40\n" + format(TODAY, 10) + format(TODAY + 1, 20));
}

TEST(MeditationLogCompact, EmptyLogStaysEmpty) {
  EXPECT_EQ(compact("", TODAY), "");
  EXPECT_EQ(compact("garbage\n\n20808\n", TODAY), "");
}

TEST(MeditationLogCompact, KeepsTheSummaryAndBoundsTheSize) {
  // Four years with three sessions a day, a missed day now and then, and some damage.
  std::string log = format(0, 900, 60);
  for (int age = 1500; age >= 0; --age) {
    if (age % 37 == 5) {
      log += "damaged line\n";
      continue;
    }
    log += format(TODAY - age, 10) + format(TODAY - age, 5 + static_cast<uint32_t>(age % 3)) + format(TODAY - age, 20);
  }
  log += format(TODAY + 1, 9) + format(TODAY + 40, 8);
  ASSERT_GT(lineCount(log), size_t{4000});

  const std::string compacted = compact(log, TODAY + 1);
  EXPECT_LE(lineCount(compacted), size_t{Compactor::KEPT_DAYS} + 1);
  EXPECT_LT(compacted.size(), size_t{8 * 1024});

  for (const int32_t today : {TODAY, TODAY + 1, TODAY + 3, TODAY + 30}) {
    expectSame(summarise(log, today), summarise(compacted, today));
  }
  const Summary summary = summarise(compacted);
  EXPECT_EQ(summary.streakDays, 5);  // the day five days ago was missed
  EXPECT_GT(summary.totalSessions, 4000u);
}
