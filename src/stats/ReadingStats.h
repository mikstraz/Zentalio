#pragma once

#include <string>

#include "ReadingStatsCore.h"

// Reading statistics for the Modern home, read from the session log on the SD card.
namespace readingStats {

// The summary as of now. The log is read again only when it grew, the local day or zone
// changed, or currentBookPath differs from the last call; otherwise the cached result
// comes back with the hour updated. Call from the activity task, not while rendering.
// summary.valid is false while the clock is not set.
const readingstats::Summary& summary(const std::string& currentBookPath);

}  // namespace readingStats
