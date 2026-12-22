#include "MeditationLog.h"

#include "CrossPointSettings.h"

#if CROSSPOINT_MODERN_THEME

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>

#include "stats/ReadingStatsCore.h"
#include "sync/ReadingSessionLog.h"

namespace {
using meditationLog::PATH;
constexpr char TEMP_PATH[] = "/.crosspoint/meditation.tmp";
constexpr size_t CHUNK_BYTES = 1024;
// About 1300 sessions. Compacting leaves one line a day for 400 days, under 6 KB.
constexpr size_t COMPACT_ABOVE_BYTES = 12 * 1024;

struct Cache {
  bool filled = false;
  size_t logSize = 0;
  int32_t today = 0;
  meditationlog::Summary summary;
};
Cache cache;

// Today's local day number by the clock the reading statistics use; 0 while it is not set.
int32_t localToday() {
  const int64_t now = readingSessionLog::clockNow();
  if (now <= 0) return 0;
  return readingstats::localDay(now, readingSessionLog::utcOffsetMinutes(now));
}

// Calls onEntry for every complete, well-formed line. False when memory is short.
template <typename OnEntry>
bool scan(HalFile& file, OnEntry&& onEntry) {
  const auto buffer = makeUniqueNoThrow<char[]>(CHUNK_BYTES);
  if (!buffer) {
    LOG_ERR("MED", "No memory to read the meditation log");
    return false;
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
      meditationlog::Entry entry;
      if (!overlong && meditationlog::parseLine(data + lineStart, lineEnd - lineStart, entry)) onEntry(entry);
      overlong = false;
      lineStart = lineEnd + 1;
    }
    kept = filled - lineStart;
    if (kept >= meditationlog::MAX_LINE) {
      overlong = true;
      kept = 0;
    } else {
      memmove(data, data + lineStart, kept);
    }
  }
  return true;
}

// Rewrites the log with one line a day. The log is replaced only after the new file is
// complete; on any failure the old log stays.
void compact(const int32_t today) {
  HalFile file = Storage.open(PATH);
  if (!file) return;
  int32_t newest = 0;
  // Entries dated after tomorrow were logged with a clock that ran ahead.
  bool ok = scan(file, [&](const meditationlog::Entry& entry) {
    if (entry.day <= today + 1) newest = std::max<int32_t>(newest, entry.day);
  });
  meditationlog::Compactor compactor(newest);
  ok = ok && compactor.ok() && file.seek(0) &&
       scan(file, [&](const meditationlog::Entry& entry) { compactor.add(entry); });
  file.close();
  // No entry with a usable date: leave the log as it is.
  if (!ok || newest <= 0) return;

  HalFile out = Storage.open(TEMP_PATH, O_RDWR | O_CREAT | O_TRUNC);
  if (!out) return;
  char line[meditationlog::MAX_LINE];
  while (const size_t length = compactor.nextLine(line, sizeof(line))) {
    if (out.write(line, length) != length) {
      ok = false;
      break;
    }
  }
  out.close();
  if (!ok || !Storage.remove(PATH) || !Storage.rename(TEMP_PATH, PATH)) {
    LOG_ERR("MED", "Could not compact the meditation log");
    // Without the old log, the complete new file is the history: try the rename once more.
    if (ok && !Storage.exists(PATH)) Storage.rename(TEMP_PATH, PATH);
    if (Storage.exists(PATH)) Storage.remove(TEMP_PATH);
  }
}
}  // namespace

bool meditationLog::append(const uint32_t minutes) {
  const int32_t today = localToday();
  if (today <= 0 || minutes == 0) return false;
  meditationlog::Entry entry;
  entry.day = today;
  entry.minutes = std::min<uint32_t>(minutes, meditationlog::MAX_SESSION_MINUTES);
  // One spare byte in front for a newline that ends an unfinished line already in the log.
  char buffer[meditationlog::MAX_LINE + 1];
  char* line = buffer + 1;
  size_t length = meditationlog::formatLine(entry, line, meditationlog::MAX_LINE);
  if (length == 0) return false;

  Storage.mkdir("/.crosspoint");
  // A compaction that lost power between removing the old log and renaming the new one.
  if (!Storage.exists(PATH) && Storage.exists(TEMP_PATH)) Storage.rename(TEMP_PATH, PATH);
  HalFile file = Storage.open(PATH, O_RDWR | O_CREAT | O_APPEND);
  if (!file) {
    LOG_ERR("MED", "Failed to open the meditation log");
    return false;
  }
  const size_t sizeBefore = file.size();
  // A power cut can leave an unfinished line, which would swallow this one.
  char last = '\n';
  if (sizeBefore > 0 && file.seek(sizeBefore - 1)) file.read(&last, 1);
  if (last != '\n') {
    *--line = '\n';
    ++length;
  }
  const bool written = file.write(line, length) == length;
  if (!written) file.truncate(sizeBefore);
  file.close();
  cache.filled = false;
  if (!written) {
    LOG_ERR("MED", "Failed to append a meditation session");
    return false;
  }
  if (sizeBefore + length > COMPACT_ABOVE_BYTES) compact(today);
  return true;
}

const meditationlog::Summary& meditationLog::summary() {
  const int32_t today = localToday();
  if (today <= 0) {
    cache = Cache{};
    return cache.summary;
  }
  if (!Storage.exists(PATH) && Storage.exists(TEMP_PATH)) Storage.rename(TEMP_PATH, PATH);
  HalFile file = Storage.open(PATH);
  const size_t logSize = file ? file.size() : 0;
  if (cache.filled && cache.logSize == logSize && cache.today == today) return cache.summary;

  meditationlog::Aggregator aggregator(today);
  if (file) scan(file, [&](const meditationlog::Entry& entry) { aggregator.add(entry); });
  cache.summary = aggregator.finish();
  cache.filled = true;
  cache.logSize = logSize;
  cache.today = today;
  return cache.summary;
}

#endif  // CROSSPOINT_MODERN_THEME
