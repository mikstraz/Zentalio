#include "ProgressiveJpeg.h"

#include <HalStorage.h>

#if CROSSPOINT_JPEG_FULL_PROGRESSIVE

#include <Logging.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// Only the JPEG decoder is built, with its memory taken from PSRAM. STATIC
// keeps its functions out of the way of any other copy in the program.
// LUMA_ONLY is this firmware's change to stb_image: see lib/StbImage/README.md.
#define STBI_CROSSPOINT_LUMA_ONLY
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_ASSERT(x)
#define STBI_MALLOC(size) heap_caps_malloc((size), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define STBI_REALLOC(pointer, size) heap_caps_realloc((pointer), (size), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define STBI_FREE(pointer) heap_caps_free(pointer)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
// By path: another stb_image.h on the include path (the desktop simulator has
// one) must not take the place of this firmware's copy.
#include "../StbImage/stb_image.h"
#pragma GCC diagnostic pop

// The memory estimate below holds only for the patched decoder.
#ifndef STBI_CROSSPOINT_LUMA_ONLY_PATCH
#error "lib/StbImage/stb_image.h lacks the luma-only change: see lib/StbImage/README.md"
#endif

namespace {

// Left free for everything else that takes PSRAM while a cover is decoded.
constexpr size_t MEMORY_RESERVE = 1536 * 1024;
// stb_image asks for 128 bytes at a time. The other tasks get a turn about
// every 8 KB, as they do in the JPEGDEC path.
constexpr uint16_t READS_PER_YIELD = 64;

// stb_image asks "at the end?" for every byte of a scan it skips, so the
// answer is counted here and costs no call into the storage layer.
struct Source {
  HalFile* file;
  size_t left;  // bytes of the file not yet read or skipped
  uint16_t reads;
};

int readSource(void* user, char* data, const int size) {
  auto* source = static_cast<Source*>(user);
  const int count = source->file->read(data, size);
  if (++source->reads >= READS_PER_YIELD) {
    source->reads = 0;
    vTaskDelay(1);
  }
  if (count <= 0) {
    source->left = 0;
    return 0;
  }
  source->left -= static_cast<size_t>(count) < source->left ? static_cast<size_t>(count) : source->left;
  return count;
}

void skipSource(void* user, const int count) {
  auto* source = static_cast<Source*>(user);
  source->file->seekCur(count);
  if (count < 0) {
    source->left += static_cast<size_t>(-count);
  } else {
    source->left -= static_cast<size_t>(count) < source->left ? static_cast<size_t>(count) : source->left;
  }
}

int sourceAtEnd(void* user) { return static_cast<Source*>(user)->left == 0 ? 1 : 0; }

// A counter, not a walk over the heap: safe while the screen refreshes.
bool fitsNow(const progressiveJpeg::Info& info) {
  return info.decodeBytes != 0 && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= info.decodeBytes + MEMORY_RESERVE;
}

}  // namespace

#endif  // CROSSPOINT_JPEG_FULL_PROGRESSIVE

namespace {
// For gray output stb_image keeps the luma plane only: every coefficient
// (2 bytes) and every decoded sample (1 byte) of it. The coefficients are freed
// before the output is allocated. Measured on a PC with 99 progressive covers:
// at most 19 KB above this.
constexpr size_t BYTES_PER_LUMA_SAMPLE = 3;
constexpr size_t DECODER_OVERHEAD = 64 * 1024;
}  // namespace

bool progressiveJpeg::probe(HalFile& file, Info& info) {
  info = Info{};
  uint8_t head[18];
  bool found = false;
  if (file.seek(0) && file.read(head, 2) == 2 && head[0] == 0xFF && head[1] == 0xD8) {
    // Walk the segments up to the frame header. Real files carry far fewer than 64.
    for (int segment = 0; segment < 64 && !found; segment++) {
      if (file.read(head, 4) != 4 || head[0] != 0xFF) break;
      const uint8_t marker = head[1];
      const size_t length = (static_cast<size_t>(head[2]) << 8) | head[3];
      if (length < 2 || marker == 0xDA) break;
      // SOF0 to SOF2: baseline, extended and progressive Huffman frames.
      if (marker >= 0xC0 && marker <= 0xC2) {
        // Precision, height, width, component count, then id, sampling factors
        // and table for each component.
        if (file.read(head, 6) != 6) break;
        info.height = (head[1] << 8) | head[2];
        info.width = (head[3] << 8) | head[4];
        info.progressive = marker == 0xC2;
        const int components = head[5];
        if (info.width <= 0 || info.height <= 0 || components < 1 || components > 4) break;
        if (file.read(head, components * 3) != components * 3) break;
        int widest = 1;
        int tallest = 1;
        bool valid = true;
        for (int i = 0; i < components; i++) {
          const int across = head[i * 3 + 1] >> 4;
          const int down = head[i * 3 + 1] & 0x0F;
          if (across < 1 || across > 4 || down < 1 || down > 4) valid = false;
          widest = across > widest ? across : widest;
          tallest = down > tallest ? down : tallest;
        }
        if (!valid) break;
        // The luma plane is the first component of a gray or Y, Cb, Cr image. Files
        // with other components (R, G, B or four inks) are left to the 1/8 decode.
        const bool rgb = components == 3 && head[0] == 'R' && head[3] == 'G' && head[6] == 'B';
        if ((components == 1 || components == 3) && !rgb) {
          // The plane is stored in whole blocks: the image size rounded up to whole
          // coding units, times the luma sampling factors.
          const size_t unitsAcross = (static_cast<size_t>(info.width) + 8 * widest - 1) / (8 * widest);
          const size_t unitsDown = (static_cast<size_t>(info.height) + 8 * tallest - 1) / (8 * tallest);
          const size_t lumaSamples = unitsAcross * (head[1] >> 4) * 8 * unitsDown * (head[1] & 0x0F) * 8;
          info.decodeBytes = lumaSamples * BYTES_PER_LUMA_SAMPLE + DECODER_OVERHEAD;
        }
        found = true;
        break;
      }
      if (!file.seek(file.position() + length - 2)) break;
    }
  }
  file.seek(0);
  return found;
}

bool progressiveJpeg::decodesInFull(HalFile& file) {
  Info info;
  // A file that is not understood here is left to the converter to judge.
  if (!probe(file, info) || !info.progressive) return true;
#if CROSSPOINT_JPEG_FULL_PROGRESSIVE
  return fitsNow(info);
#else
  return false;
#endif
}

#if CROSSPOINT_JPEG_FULL_PROGRESSIVE

uint8_t* progressiveJpeg::decodeGray(HalFile& file, const Info& info) {
  if (!fitsNow(info)) {
    LOG_DBG("JPG", "Progressive JPEG %dx%d needs %u bytes, %u free: not decoded in full", info.width, info.height,
            static_cast<unsigned>(info.decodeBytes), static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    return nullptr;
  }

  file.seek(0);
  Source source{&file, file.size(), 0};
  const stbi_io_callbacks callbacks{readSource, skipSource, sourceAtEnd};
  int width = 0;
  int height = 0;
  int components = 0;
  uint8_t* pixels = stbi_load_from_callbacks(&callbacks, &source, &width, &height, &components, 1);
  if (pixels && (width != info.width || height != info.height)) {
    stbi_image_free(pixels);
    pixels = nullptr;
  }
  if (!pixels) {
    LOG_ERR("JPG", "Progressive JPEG %dx%d: full decode failed", info.width, info.height);
    file.seek(0);
  }
  return pixels;
}

void progressiveJpeg::release(uint8_t* pixels) { stbi_image_free(pixels); }

#endif  // CROSSPOINT_JPEG_FULL_PROGRESSIVE
