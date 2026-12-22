#include "HalMemory.h"

#include <esp_heap_caps.h>
// Host tests build this file without an ESP-IDF configuration.
#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>
#endif

#include <cstdint>

namespace {
HalMemory::HeapStats readHeapStats(uint32_t capabilities) {
  return {heap_caps_get_free_size(capabilities), heap_caps_get_total_size(capabilities),
          heap_caps_get_minimum_free_size(capabilities), heap_caps_get_largest_free_block(capabilities)};
}
}  // namespace

HalMemory::HeapStats HalMemory::getDefaultHeap() { return readHeapStats(MALLOC_CAP_DEFAULT); }

HalMemory::HeapStats HalMemory::getInternalHeap() { return readHeapStats(MALLOC_CAP_INTERNAL); }

HalMemory::HeapStats HalMemory::getPsramHeap() { return readHeapStats(MALLOC_CAP_SPIRAM); }

bool HalMemory::hasPsram() { return heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0; }

void HalMemory::setSmallAllocationsPreferPsram([[maybe_unused]] const bool on) {
#ifdef CONFIG_SPIRAM_USE_MALLOC
  // ESP-IDF has no getter for the limit; the build's value is what startup sets.
  heap_caps_malloc_extmem_enable(on ? 0 : CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL);
#endif
}

void HalMemory::PsramDeleter::operator()(uint8_t* buffer) const { heap_caps_free(buffer); }

HalMemory::PsramBuffer HalMemory::allocatePsram(size_t bytes) {
  // Capability allocation is required to keep image caches out of internal RAM;
  // the owning handle releases this block through the matching heap API.
  return PsramBuffer(static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
}
