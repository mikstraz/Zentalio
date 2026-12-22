#pragma once

// Read-only files in the "voice" flash partition, mounted at VOICE_FS_BASE so
// the TTS engine's fopen()/fread() reads flash directly. The partition holds a
// 4 KB table (scripts/pack_voice_data.py) followed by 4 KB-aligned files.

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VOICE_FS_BASE "/voice"

// Finds the partition, checks its table and registers the VFS. Safe to call
// again; later calls return the first result.
bool voiceFsMount(void);

// True when `name` (e.g. "lexicon.alx") is in the mounted table.
bool voiceFsHasFile(const char* name);

#ifdef __cplusplus
}
#endif
