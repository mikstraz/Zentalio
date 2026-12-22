#if CROSSPOINT_TTS

#include "VoiceFs.h"

#include <errno.h>
#include <esp_log.h>
#include <esp_partition.h>
#include <esp_vfs.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>

#define TAG "VOICEFS"
#define VOICE_PARTITION_SUBTYPE 0x40
#define VOICE_TABLE_BYTES 4096
#define VOICE_MAX_FILES 8
#define VOICE_MAX_OPEN 4

// Must match scripts/pack_voice_data.py.
static const char VOICE_MAGIC[8] = {'C', 'P', 'V', 'O', 'I', 'C', 'E', '1'};

typedef struct {
  char name[24];
  uint32_t offset;  // from the partition start
  uint32_t size;
} VoiceEntry;

typedef struct {
  char magic[8];
  uint32_t count;
  uint32_t reserved;
  VoiceEntry entries[VOICE_MAX_FILES];
} VoiceTable;

typedef struct {
  const VoiceEntry* entry;  // NULL = free slot
  uint32_t pos;
} OpenFile;

static const esp_partition_t* s_partition;
// The whole partition mapped into the data address space, or NULL when the MMU
// has no room left; reads then go through esp_partition_read().
static const uint8_t* s_mapped;
static esp_partition_mmap_handle_t s_mapHandle;
static VoiceTable s_table;
static OpenFile s_open[VOICE_MAX_OPEN];
static bool s_mountTried;
static bool s_mounted;

static const VoiceEntry* findEntry(const char* name) {
  while (*name == '/') ++name;
  for (uint32_t i = 0; i < s_table.count; ++i) {
    if (strncmp(s_table.entries[i].name, name, sizeof(s_table.entries[i].name)) == 0) return &s_table.entries[i];
  }
  return NULL;
}

static int vfsOpen(void* ctx, const char* path, int flags, int mode) {
  (void)ctx;
  (void)mode;
  if ((flags & O_ACCMODE) != O_RDONLY) {
    errno = EROFS;
    return -1;
  }
  const VoiceEntry* entry = findEntry(path);
  if (!entry) {
    errno = ENOENT;
    return -1;
  }
  for (int fd = 0; fd < VOICE_MAX_OPEN; ++fd) {
    if (!s_open[fd].entry) {
      s_open[fd].entry = entry;
      s_open[fd].pos = 0;
      return fd;
    }
  }
  errno = ENFILE;
  return -1;
}

static OpenFile* fileFor(int fd) {
  if (fd < 0 || fd >= VOICE_MAX_OPEN || !s_open[fd].entry) {
    errno = EBADF;
    return NULL;
  }
  return &s_open[fd];
}

static ssize_t vfsRead(void* ctx, int fd, void* dst, size_t size) {
  (void)ctx;
  OpenFile* file = fileFor(fd);
  if (!file) return -1;
  const uint32_t left = file->entry->size - file->pos;
  if (size > left) size = left;
  if (size == 0) return 0;
  const uint32_t at = file->entry->offset + file->pos;
  if (s_mapped) {
    memcpy(dst, s_mapped + at, size);
  } else if (esp_partition_read(s_partition, at, dst, size) != ESP_OK) {
    errno = EIO;
    return -1;
  }
  file->pos += size;
  return (ssize_t)size;
}

static off_t vfsLseek(void* ctx, int fd, off_t offset, int whence) {
  (void)ctx;
  OpenFile* file = fileFor(fd);
  if (!file) return -1;
  off_t base = 0;
  if (whence == SEEK_CUR) {
    base = file->pos;
  } else if (whence == SEEK_END) {
    base = file->entry->size;
  } else if (whence != SEEK_SET) {
    errno = EINVAL;
    return -1;
  }
  const off_t target = base + offset;
  if (target < 0 || target > (off_t)file->entry->size) {
    errno = EINVAL;
    return -1;
  }
  file->pos = (uint32_t)target;
  return target;
}

static int vfsFstat(void* ctx, int fd, struct stat* st) {
  (void)ctx;
  OpenFile* file = fileFor(fd);
  if (!file) return -1;
  memset(st, 0, sizeof(*st));
  st->st_mode = S_IFREG | 0444;
  st->st_size = file->entry->size;
  return 0;
}

static int vfsClose(void* ctx, int fd) {
  (void)ctx;
  OpenFile* file = fileFor(fd);
  if (!file) return -1;
  file->entry = NULL;
  return 0;
}

static const esp_vfs_fs_ops_t s_ops = {
    .lseek_p = vfsLseek,
    .read_p = vfsRead,
    .open_p = vfsOpen,
    .close_p = vfsClose,
    .fstat_p = vfsFstat,
};

static bool tableValid(void) {
  if (memcmp(s_table.magic, VOICE_MAGIC, sizeof(VOICE_MAGIC)) != 0) return false;
  if (s_table.count == 0 || s_table.count > VOICE_MAX_FILES) return false;
  for (uint32_t i = 0; i < s_table.count; ++i) {
    const VoiceEntry* e = &s_table.entries[i];
    if (memchr(e->name, '\0', sizeof(e->name)) == NULL) return false;
    if (e->offset < VOICE_TABLE_BYTES || e->offset > s_partition->size ||
        e->size > s_partition->size - e->offset) {
      return false;
    }
  }
  return true;
}

bool voiceFsMount(void) {
  if (s_mountTried) return s_mounted;
  s_mountTried = true;
  s_partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, VOICE_PARTITION_SUBTYPE, "voice");
  if (!s_partition) {
    ESP_LOGW(TAG, "no voice partition");
    return false;
  }
  if (esp_partition_read(s_partition, 0, &s_table, sizeof(s_table)) != ESP_OK || !tableValid()) {
    ESP_LOGW(TAG, "voice partition is empty or invalid; flash the voice data");
    return false;
  }
  const void* mapped = NULL;
  if (esp_partition_mmap(s_partition, 0, s_partition->size, ESP_PARTITION_MMAP_DATA, &mapped, &s_mapHandle) ==
      ESP_OK) {
    s_mapped = (const uint8_t*)mapped;
  } else {
    ESP_LOGW(TAG, "mmap failed; reading voice data through the flash driver");
  }
  if (esp_vfs_register_fs(VOICE_FS_BASE, &s_ops, ESP_VFS_FLAG_CONTEXT_PTR | ESP_VFS_FLAG_READONLY_FS | ESP_VFS_FLAG_STATIC,
                          NULL) != ESP_OK) {
    ESP_LOGE(TAG, "VFS register failed");
    if (s_mapped) esp_partition_munmap(s_mapHandle);
    s_mapped = NULL;
    return false;
  }
  s_mounted = true;
  ESP_LOGI(TAG, "voice data: %u files%s", (unsigned)s_table.count, s_mapped ? ", mapped" : "");
  return true;
}

bool voiceFsHasFile(const char* name) { return s_mounted && findEntry(name) != NULL; }

#endif  // CROSSPOINT_TTS
