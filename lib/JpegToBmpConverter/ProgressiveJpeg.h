#pragma once
#include <cstddef>
#include <cstdint>

class HalFile;

// JPEGDEC decodes a progressive JPEG at one eighth of its size only, which
// leaves a cover blurred. A build that sets CROSSPOINT_JPEG_FULL_PROGRESSIVE=1
// (boards with several MB of free PSRAM) decodes such a file in full with
// stb_image instead, when the free memory allows it.
#ifndef CROSSPOINT_JPEG_FULL_PROGRESSIVE
#define CROSSPOINT_JPEG_FULL_PROGRESSIVE 0
#endif

namespace progressiveJpeg {

struct Info {
  int width = 0;
  int height = 0;
  bool progressive = false;
  // What a full decode of a progressive file takes from the heap. 0 when the
  // file is of a kind the full decode does not take.
  size_t decodeBytes = 0;
};

// Reads the frame header of a JPEG and leaves the file at its start. False
// when no frame header is found.
bool probe(HalFile& file, Info& info);

// False for a JPEG that a thumbnail conversion would decode at one eighth of
// its size: a progressive file that the full decode cannot take right now.
// Leaves the file at its start.
bool decodesInFull(HalFile& file);

#if CROSSPOINT_JPEG_FULL_PROGRESSIVE
// The whole image as 8-bit gray, row after row, in PSRAM. Release it with
// release(). nullptr when the free memory is too small or the decode fails;
// the file is then left at its start.
uint8_t* decodeGray(HalFile& file, const Info& info);
void release(uint8_t* pixels);
#endif

}  // namespace progressiveJpeg
