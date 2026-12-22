#include "ReadingStats.h"

#include "CrossPointSettings.h"

#if CROSSPOINT_MODERN_THEME

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <cstring>

#include "sync/ReadingSessionLog.h"

namespace {
constexpr size_t CHUNK_BYTES = 4096;
// ReadingSessionLog writes at most 512 bytes a line; anything longer is not a session.
constexpr size_t MAX_LINE = 512;

struct Cache {
  bool filled = false;
  size_t logSize = 0;
  int32_t today = 0;
  int32_t tzMinutes = 0;
  uint32_t book = 0;
  readingstats::Summary summary;
};
Cache cache;

// Feeds every complete line to the aggregator. An unfinished last line is left out, as upload() does.
void scan(HalFile& file, readingstats::Aggregator& aggregator) {
  const auto buffer = makeUniqueNoThrow<char[]>(CHUNK_BYTES);
  if (!buffer) {
    LOG_ERR("STAT", "No memory to read the session log");
    return;
  }
  char* data = buffer.get();
  size_t kept = 0;
  bool overlong = false;
  for (;;) {
    const int got = file.read(data + kept, CHUNK_BYTES - kept);
    if (got <= 0) break;
    const size_t filled = kept + static_cast<size_t>(got);
    size_t lineStart = 0;
    while (const void* newline = memchr(data + lineStart, '\n', filled - lineStart)) {
      const size_t lineEnd = static_cast<const char*>(newline) - data;
      readingstats::Session session;
      if (!overlong && readingstats::parseLine(data + lineStart, lineEnd - lineStart, session)) {
        aggregator.add(session);
      }
      overlong = false;
      lineStart = lineEnd + 1;
    }
    kept = filled - lineStart;
    if (kept > MAX_LINE) {
      overlong = true;
      kept = 0;
    } else {
      memmove(data, data + lineStart, kept);
    }
  }
}
}  // namespace

const readingstats::Summary& readingStats::summary(const std::string& currentBookPath) {
  const int64_t now = readingSessionLog::clockNow();
  if (now <= 0) {
    cache = Cache{};
    return cache.summary;
  }
  const int32_t tz = readingSessionLog::utcOffsetMinutes(now);
  const int32_t today = readingstats::localDay(now, tz);
  const uint32_t book =
      currentBookPath.empty() ? 0 : readingstats::hashString(currentBookPath.data(), currentBookPath.size());

  HalFile file = Storage.open(readingSessionLog::PATH);
  const size_t logSize = file ? file.size() : 0;
  if (cache.filled && cache.logSize == logSize && cache.today == today && cache.tzMinutes == tz && cache.book == book) {
    cache.summary.hour = static_cast<uint8_t>(readingstats::localHour(now, tz));
    return cache.summary;
  }

  readingstats::Aggregator aggregator(now, tz, book);
  if (file) scan(file, aggregator);
  cache.summary = aggregator.finish();
  cache.filled = true;
  cache.logSize = logSize;
  cache.today = today;
  cache.tzMinutes = tz;
  cache.book = book;
  LOG_DBG("STAT", "Log %u bytes: week %us, month %us, streak %u", static_cast<unsigned>(logSize),
          static_cast<unsigned>(cache.summary.weekTotal), static_cast<unsigned>(cache.summary.monthTotal),
          static_cast<unsigned>(cache.summary.streakDays));
  return cache.summary;
}

#endif  // CROSSPOINT_MODERN_THEME
