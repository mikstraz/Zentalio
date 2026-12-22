#pragma once

#include <cstdint>

#include "MeditationLogCore.h"

// The meditation history on the SD card. The line format is in MeditationLogCore.h.
// Both calls read or write the card: call them from the activity task.
namespace meditationLog {

constexpr char PATH[] = "/.crosspoint/meditation.log";

// Adds a finished session to today's history. False when the clock is not set, minutes
// is 0, or the card refuses the write.
bool append(uint32_t minutes);

// The summary as of now. The log is read again only when it changed or the local day
// did. summary.valid is false while the clock is not set.
const meditationlog::Summary& summary();

}  // namespace meditationLog
