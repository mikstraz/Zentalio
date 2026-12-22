// Runtime hooks for the vendored Atom path. Upstream defines these in
// synthesizer.cpp, which also links the v1 acoustic model and vocoder.
#include <esp_cpu.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include "../ggml/include/ggml-backend.h"
#include "inflect-nano.h"

// ggml-backend.cpp asks whether a buffer belongs to the multi-device "meta"
// backend (ggml-backend-meta.cpp, ~2,300 lines). That backend is not vendored,
// so no such buffer can exist.
extern "C" bool ggml_backend_buffer_is_meta(ggml_backend_buffer_t) { return false; }

namespace inflect {
namespace {
RuntimeConfig g_runtime_config;

// Internal RAM is scarce next to the reader; only small scratch stays there.
constexpr size_t INTERNAL_SCRATCH_LIMIT = 8 * 1024;

void* allocScratch(const size_t bytes, const ScratchMemoryKind kind) {
  switch (kind) {
    case ScratchMemoryKind::InternalRequired:
      return heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    case ScratchMemoryKind::InternalPreferred:
      if (bytes <= INTERNAL_SCRATCH_LIMIT) {
        if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) return p;
      }
      break;
    case ScratchMemoryKind::Default:
    case ScratchMemoryKind::Psram:
      break;
  }
  if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return p;
  if (kind == ScratchMemoryKind::Psram || bytes > INTERNAL_SCRATCH_LIMIT) return nullptr;
  return std::malloc(bytes);
}
}  // namespace

void configure_runtime(const RuntimeConfig& config) { g_runtime_config = config; }

const RuntimeConfig& runtime_config() { return g_runtime_config; }

BackendBufferType runtime_weight_buffer_type() {
  if (g_runtime_config.weight_buffer_type) {
    if (BackendBufferType buft = g_runtime_config.weight_buffer_type()) return buft;
  }
  return ggml_backend_cpu_buffer_type();
}

uint32_t runtime_now_ms() {
  return g_runtime_config.now_ms ? g_runtime_config.now_ms() : static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

uint32_t runtime_now_cycles() {
  return g_runtime_config.now_cycles ? g_runtime_config.now_cycles() : esp_cpu_get_cycle_count();
}

void* runtime_alloc_scratch(const size_t bytes, const ScratchMemoryKind kind) {
  return g_runtime_config.scratch_alloc ? g_runtime_config.scratch_alloc(bytes, kind) : allocScratch(bytes, kind);
}

void runtime_free_scratch(void* ptr) {
  if (!ptr) return;
  if (g_runtime_config.scratch_free) {
    g_runtime_config.scratch_free(ptr);
    return;
  }
  heap_caps_free(ptr);
}

void runtime_trace_heap(const char* label) {
  if (g_runtime_config.trace_heap) g_runtime_config.trace_heap(label);
}

void runtime_log(const char* format, ...) {
  char line[256];
  va_list args;
  va_start(args, format);
  std::vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  if (g_runtime_config.log) {
    g_runtime_config.log(line);
  } else {
    ESP_LOGD("NanoVoice", "%s", line);
  }
}

bool runtime_cancelled() {
  return g_runtime_config.cancelled && g_runtime_config.cancelled(g_runtime_config.cancellation_user);
}
}  // namespace inflect
