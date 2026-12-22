#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "stats/ReadingStatsCore.h"

using namespace readingstats;

namespace {

// 2026-12-21 is a Monday; "now" is 10:30 local time at UTC-5.
constexpr int64_t NOW = 1797867000;  // 2026-12-21 15:30 UTC
constexpr int32_t TZ = -300;
constexpr int32_t TODAY = 20808;
constexpr int64_t HOUR = 3600;
constexpr int64_t DAY = 86400;
constexpr const char* DOC_A = "0123456789abcdef0123456789abcdef";
constexpr const char* DOC_B = "fedcba9876543210fedcba9876543210";
constexpr const char* DOC_C = "00112233445566778899aabbccddeeff";
constexpr const char* PATH_A = "/Books/Moby Dick.epub";

// A line in the form ArduinoJson writes it: no spaces, raw UTF-8.
std::string line(const char* doc, const int64_t start, const uint32_t secs, const int tz, const int from, const int to,
                 const char* path = PATH_A, const char* title = "A title") {
  char buffer[512];
  snprintf(
      buffer, sizeof(buffer),
      "{\"doc\":\"%s\",\"start\":%lld,\"secs\":%u,\"tz\":%d,\"from\":%d,\"to\":%d,\"title\":\"%s\",\"path\":\"%s\"}",
      doc, static_cast<long long>(start), secs, tz, from, to, title, path);
  return buffer;
}

void feed(Aggregator& aggregator, const std::string& text) {
  Session session;
  ASSERT_TRUE(parseLine(text.data(), text.size(), session)) << text;
  aggregator.add(session);
}

uint32_t hashOf(const char* text) { return hashString(text, strlen(text)); }

}  // namespace

TEST(ReadingStatsParse, ReadsWrittenLine) {
  const std::string text = line(DOC_A, NOW, 1234, TZ, 100, 250);
  Session session;
  ASSERT_TRUE(parseLine(text.data(), text.size(), session));
  EXPECT_EQ(session.start, NOW);
  EXPECT_EQ(session.seconds, 1234u);
  EXPECT_EQ(session.tzMinutes, TZ);
  EXPECT_EQ(session.fromBp, 100);
  EXPECT_EQ(session.toBp, 250);
  EXPECT_EQ(session.docHash, hashOf(DOC_A));
  EXPECT_EQ(session.pathHash, hashOf(PATH_A));
}

TEST(ReadingStatsParse, PathHashMatchesRawBytesThroughEscapes) {
  // ArduinoJson escapes quote and backslash and keeps UTF-8 raw; \u escapes must hash the same.
  const char* raw = "/Bücher/Say \"hi\"\\x.epub";
  const std::string text =
      "{\"doc\":\"d\",\"start\":2000000000,\"secs\":60,\"path\":\"/B\\u00fccher/Say \\\"hi\\\"\\\\x.epub\","
      "\"clk\":1,\"title\":\"\\ud83d\\ude00 \\n tab\\t\"}";
  Session session;
  ASSERT_TRUE(parseLine(text.data(), text.size(), session));
  EXPECT_EQ(session.pathHash, hashOf(raw));
  const std::string rawUtf8 = "{\"doc\":\"d\",\"start\":2000000000,\"secs\":60,\"path\":\"/Bücher/x\"}";
  ASSERT_TRUE(parseLine(rawUtf8.data(), rawUtf8.size(), session));
  EXPECT_EQ(session.pathHash, hashOf("/Bücher/x"));
}

TEST(ReadingStatsParse, ToleratesSpacesAndKeyOrder) {
  const std::string text = " { \"secs\" : 30 , \"from\":-5, \"to\": 12000, \"start\" : 1800000000, \"doc\" : \"x\" } ";
  Session session;
  ASSERT_TRUE(parseLine(text.data(), text.size(), session));
  EXPECT_EQ(session.fromBp, 0);
  EXPECT_EQ(session.toBp, 10000);
  EXPECT_EQ(session.pathHash, 0u);
}

TEST(ReadingStatsParse, RejectsBrokenLines) {
  const char* bad[] = {
      "",
      "{",
      "{\"doc\":\"x\",\"start\":1800000000}",                        // no secs
      "{\"start\":1800000000,\"secs\":30}",                          // no doc
      "{\"doc\":\"x\",\"start\":1800000000,\"secs\":0}",             // zero seconds
      "{\"doc\":\"x\",\"start\":1800000000,\"secs\":30",             // unfinished
      "{\"doc\":\"x,\"start\":1800000000,\"secs\":30}",              // broken string
      "{\"doc\":\"x\",\"start\":\"1800000000\",\"secs\":30}",        // wrong type
      "{\"doc\":\"x\",\"start\":1800000000,\"secs\":30,\"a\":[1]}",  // nested value
      "{\"doc\":\"x\",\"start\":0,\"secs\":30}",                     // no clock
      "{\"doc\":\"x\\q\",\"start\":1800000000,\"secs\":30}",         // bad escape
      "{\"doc\":\"x\",\"start\":1800000000,\"secs\":999999999}",     // over a week
  };
  for (const char* text : bad) {
    Session session;
    EXPECT_FALSE(parseLine(text, strlen(text), session)) << text;
  }
}

TEST(ReadingStatsCalendar, RoundTripsAndWeekdays) {
  EXPECT_EQ(daysFromCivil(1970, 1, 1), 0);
  EXPECT_EQ(daysFromCivil(2026, 12, 21), TODAY);
  EXPECT_EQ(daysFromCivil(2024, 2, 29), 19782);
  EXPECT_EQ(daysFromCivil(1969, 12, 31), -1);
  EXPECT_EQ(weekdayFromDays(0), 4);  // Thursday
  EXPECT_EQ(weekdayFromDays(-1), 3);
  EXPECT_EQ(weekdayFromDays(TODAY), 1);  // Monday
  for (int32_t days = -800000; days < 800000; days += 97) {
    int year = 0;
    unsigned month = 0;
    unsigned day = 0;
    civilFromDays(days, year, month, day);
    ASSERT_EQ(daysFromCivil(year, month, day), days);
  }
}

TEST(ReadingStatsCalendar, LocalDayUsesTheSessionZone) {
  const int64_t lateSundayEvening = 1797822000;  // 2026-12-21 03:00 UTC = Sunday 22:00 at UTC-5
  EXPECT_EQ(localDay(lateSundayEvening, 0), TODAY);
  EXPECT_EQ(localDay(lateSundayEvening, TZ), TODAY - 1);
  EXPECT_EQ(localDay(-1, 0), -1);
}

TEST(ReadingStatsSummary, NoClockGivesInvalidSummary) {
  Aggregator aggregator(0, 0, 0);
  Session session;
  session.start = NOW;
  session.seconds = 600;
  aggregator.add(session);
  const Summary summary = aggregator.finish();
  EXPECT_FALSE(summary.valid);
  EXPECT_EQ(summary.weekTotal, 0u);
}

TEST(ReadingStatsSummary, DateFieldsFollowTheLocalClock) {
  Aggregator aggregator(NOW, TZ, 0);
  const Summary summary = aggregator.finish();
  ASSERT_TRUE(summary.valid);
  EXPECT_EQ(summary.today, TODAY);
  EXPECT_EQ(summary.year, 2026);
  EXPECT_EQ(summary.month, 12);
  EXPECT_EQ(summary.dayOfMonth, 21);
  EXPECT_EQ(summary.weekday, 1);
  EXPECT_EQ(summary.daysInMonth, 31);
  EXPECT_EQ(summary.hour, 10);
  // Same instant seen from UTC+9: Tuesday 00:30.
  const Summary tokyo = Aggregator(NOW, 540, 0).finish();
  EXPECT_EQ(tokyo.today, TODAY + 1);
  EXPECT_EQ(tokyo.weekday, 2);
  EXPECT_EQ(tokyo.hour, 0);
}

TEST(ReadingStatsSummary, WeekStartsMondayAndMonthBucketsByDay) {
  Aggregator aggregator(NOW, TZ, 0);
  feed(aggregator, line(DOC_A, NOW - 2 * HOUR, 1200, TZ, 0, 100));  // today 08:30
  feed(aggregator, line(DOC_B, 1797822000, 1800, TZ, 0, 100));      // Sunday 22:00 local
  feed(aggregator, line(DOC_A, NOW - 20 * DAY, 600, TZ, 0, 100));   // Dec 1
  feed(aggregator, line(DOC_C, NOW - 21 * DAY, 900, TZ, 0, 100));   // Nov 30
  const Summary summary = aggregator.finish();
  EXPECT_EQ(summary.weekSeconds[0], 1200u);
  EXPECT_EQ(summary.weekTotal, 1200u);
  EXPECT_EQ(summary.monthSeconds[20], 1200u);
  EXPECT_EQ(summary.monthSeconds[19], 1800u);
  EXPECT_EQ(summary.monthSeconds[0], 600u);
  EXPECT_EQ(summary.monthTotal, 3600u);
  EXPECT_EQ(summary.booksReadThisWeek, 1);
  EXPECT_EQ(summary.booksReadThisMonth, 2);
}

TEST(ReadingStatsSummary, WeekCrossesIntoLastMonth) {
  // Tuesday 2026-12-01 09:00 local: the week began on Monday 30 November.
  const int64_t dec1 = 1796133600;  // 2026-12-01 14:00 UTC
  Aggregator aggregator(dec1, TZ, 0);
  feed(aggregator, line(DOC_A, dec1 - DAY, 700, TZ, 0, 100));
  feed(aggregator, line(DOC_A, dec1 - 2 * DAY, 500, TZ, 0, 100));  // Sunday, last week
  const Summary summary = aggregator.finish();
  EXPECT_EQ(summary.dayOfMonth, 1);
  EXPECT_EQ(summary.weekSeconds[0], 700u);
  EXPECT_EQ(summary.weekTotal, 700u);
  EXPECT_EQ(summary.monthTotal, 0u);
  EXPECT_EQ(summary.booksReadThisMonth, 0);
}

TEST(ReadingStatsSummary, StreakCountsBackFromTodayOrYesterday) {
  {
    Aggregator aggregator(NOW, TZ, 0);
    feed(aggregator, line(DOC_A, NOW - HOUR, 300, TZ, 0, 10));
    feed(aggregator, line(DOC_A, NOW - DAY, 300, TZ, 0, 10));
    feed(aggregator, line(DOC_A, NOW - 2 * DAY, 30, TZ, 0, 10));  // too short, ends the streak
    feed(aggregator, line(DOC_A, NOW - 3 * DAY, 300, TZ, 0, 10));
    EXPECT_EQ(aggregator.finish().streakDays, 2);
  }
  {
    Aggregator aggregator(NOW, TZ, 0);  // nothing read yet today
    feed(aggregator, line(DOC_A, NOW - DAY, 300, TZ, 0, 10));
    feed(aggregator, line(DOC_A, NOW - 2 * DAY, 40, TZ, 0, 10));
    feed(aggregator, line(DOC_A, NOW - 2 * DAY + HOUR, 40, TZ, 0, 10));  // two short sessions add up
    EXPECT_EQ(aggregator.finish().streakDays, 2);
  }
  {
    Aggregator aggregator(NOW, TZ, 0);
    feed(aggregator, line(DOC_A, NOW - 2 * DAY, 300, TZ, 0, 10));
    EXPECT_EQ(aggregator.finish().streakDays, 0);
  }
}

TEST(ReadingStatsSummary, FinishedBooksCountOncePerBookThisYear) {
  Aggregator aggregator(NOW, TZ, 0);
  feed(aggregator, line(DOC_A, NOW - 40 * DAY, 900, TZ, 9500, 10000));
  feed(aggregator, line(DOC_A, NOW - 30 * DAY, 900, TZ, 9000, 9950));    // reread, same book
  feed(aggregator, line(DOC_B, NOW - 5 * DAY, 900, TZ, 9950, 10000));    // was already at the end
  feed(aggregator, line(DOC_C, NOW - 360 * DAY, 900, TZ, 9800, 10000));  // 2025
  feed(aggregator, line(DOC_C, NOW - 2 * DAY, 900, TZ, 9000, 9899));     // not quite the end
  EXPECT_EQ(aggregator.finish().booksFinishedThisYear, 1);
}

TEST(ReadingStatsSummary, FutureAndAncientSessionsDoNotBreakBuckets) {
  Aggregator aggregator(NOW, TZ, 0);
  feed(aggregator, line(DOC_A, NOW + 3 * DAY, 500, TZ, 0, 10));     // clock was wrong
  feed(aggregator, line(DOC_A, NOW + 2 * HOUR, 400, TZ, 0, 10));    // a little ahead: today
  feed(aggregator, line(DOC_A, NOW - 3000 * DAY, 300, TZ, 0, 10));  // years ago
  const Summary summary = aggregator.finish();
  EXPECT_EQ(summary.weekTotal, 400u);
  EXPECT_EQ(summary.monthTotal, 400u);
  EXPECT_EQ(summary.streakDays, 1);
}

TEST(ReadingStatsSummary, TimeLeftUsesTheCurrentBookPace) {
  Aggregator aggregator(NOW, TZ, hashOf(PATH_A));
  feed(aggregator, line(DOC_A, NOW - 3 * DAY, 1800, TZ, 1000, 1500));
  feed(aggregator, line(DOC_A, NOW - 2 * DAY, 1800, TZ, 1500, 2000));
  feed(aggregator, line(DOC_A, NOW - DAY, 10, TZ, 2000, 6000));                      // jumped ahead
  feed(aggregator, line(DOC_B, NOW - DAY, 3600, TZ, 0, 9000, "/Books/Other.epub"));  // another book
  const Summary summary = aggregator.finish();
  EXPECT_EQ(summary.bookSeconds, 3600u);
  EXPECT_EQ(summary.bookProgressBp, 1000u);
  // 3600 s per 1000 bp: 4000 bp left is 4 hours.
  EXPECT_EQ(summary.secondsLeft(6000), 4u * 3600u);
  EXPECT_EQ(summary.secondsLeft(10000), 0u);
}

TEST(ReadingStatsSummary, TimeLeftNeedsEnoughReading) {
  Aggregator aggregator(NOW, TZ, hashOf(PATH_A));
  feed(aggregator, line(DOC_A, NOW - DAY, 500, TZ, 1000, 1400));
  const Summary summary = aggregator.finish();
  EXPECT_EQ(summary.secondsLeft(1400), 0u);
}
