#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

class HalMemory {
 public:
  struct HeapStats {
    size_t freeBytes;
    size_t totalBytes;
    size_t minFreeBytes;
    size_t largestBlockBytes;
  };

  struct PsramDeleter {
    void operator()(uint8_t* buffer) const;
  };
  using PsramBuffer = std::unique_ptr<uint8_t[], PsramDeleter>;
  // Never falls back to internal RAM. Null on allocation failure or absent PSRAM.
  static PsramBuffer allocatePsram(size_t bytes);

  // Default-capability memory includes PSRAM when registered with the allocator.
  // Each of the three walks its heap with interrupts off to find the largest free
  // block (about 0.25 ms for PSRAM on the Metalio E-Ink4-Plus, where a screen
  // refresh in flight then shows a doubled strip): never call them once per loop.
  static HeapStats getDefaultHeap();
  static HeapStats getInternalHeap();
  static HeapStats getPsramHeap();
  // True when the allocator has PSRAM. A counter read: no heap walk.
  static bool hasPsram();
  // While on, every malloc and new in the firmware tries PSRAM first, whatever its
  // size; off restores the build's limit (small ones from internal RAM first).
  // One user at a time: the setting is global. No-op without PSRAM.
  static void setSmallAllocationsPreferPsram(bool on);
};
