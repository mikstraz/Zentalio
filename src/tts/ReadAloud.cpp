#if CROSSPOINT_TTS

#include "ReadAloud.h"

#include <AudioManager.h>
#include <Logging.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <nanovoice_api.h>

#include <algorithm>
#include <cstring>

#include "SpeechText.h"
#include "VoiceFs.h"

namespace tts {

ReadAloud readAloud;

namespace {

freeink::AudioManager speaker;

constexpr uint32_t OUTPUT_RATE = 16000;
// 20 s of speech, 640 KB in PSRAM: enough to cover the slowest piece.
constexpr uint32_t RING_SAMPLES = OUTPUT_RATE * 20;
// About 10 s of speech per piece. Synthesis memory grows with the piece: the
// engine holds three float copies of its audio at 24 kHz (~3 MB for 10 s).
constexpr size_t MAX_PIECE_CHARS = 160;
constexpr int MAX_FRAMES = 80 * 20;  // 80 frames per second; 20 s hard cap
constexpr uint32_t WORKER_STACK_BYTES = 16 * 1024;
constexpr int WORKER_CORE = 0;
constexpr int MAX_FAILURES_IN_ROW = 3;

// Speaker index of each Voice in the Atom model.
constexpr int SPEAKER_OF_VOICE[] = {2 /* cassidy */, 5 /* mark */};

// Mono 16-bit PCM at 16 kHz, with a data length no book reaches (18 hours).
constexpr uint8_t WAV_HEADER[] = {'R', 'I', 'F', 'F', 0x14, 0x00, 0x00, 0x80, 'W', 'A',  'V',  'E',  'f',  'm',  't',
                                  ' ', 16,  0,   0,   0,    1,    0,    1,    0,   0x80, 0x3E, 0,    0,    0x00, 0x7D,
                                  0,   0,   2,   0,   16,   0,    'd',  'a',  't', 'a',  0xF0, 0xFF, 0xFF, 0x7F};

class LockGuard {
 public:
  explicit LockGuard(void* lock) : lock_(static_cast<SemaphoreHandle_t>(lock)) { xSemaphoreTake(lock_, portMAX_DELAY); }
  ~LockGuard() { xSemaphoreGive(lock_); }

 private:
  SemaphoreHandle_t lock_;
};

}  // namespace

bool ReadAloud::start(const Voice voice, const uint8_t volumePercent) {
  if (active_) return true;
  if (workerRunning_ && !waitForWorker(6000)) {
    LOG_ERR("TTS", "Previous read-aloud worker still running");
    return false;
  }
  if (!lock_) lock_ = xSemaphoreCreateMutex();
  if (!lock_) return false;

  ring_ = static_cast<int16_t*>(heap_caps_malloc(RING_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM));
  if (!ring_) {
    LOG_ERR("TTS", "OOM: audio buffer (%u bytes)", static_cast<unsigned>(RING_SAMPLES * sizeof(int16_t)));
    return false;
  }
  voice_ = voice;
  volume_ = volumePercent;
  written_ = 0;
  played_ = 0;
  streamPos_ = 0;
  pagesQueued_ = 0;
  pagesFinished_ = 0;
  pageHead_ = pageCount_ = 0;
  markerHead_ = markerCount_ = 0;
  for (auto& text : pageText_) std::string().swap(text);
  resampler_.reset();
  failed_ = false;
  stopRequested_ = false;
  workerRunning_ = true;
  // Priority 0 (idle): synthesis takes only time the reader leaves free.
  if (xTaskCreatePinnedToCore(workerEntry, "read_aloud", WORKER_STACK_BYTES, this, tskIDLE_PRIORITY, nullptr,
                              WORKER_CORE) != pdPASS) {
    workerRunning_ = false;
    heap_caps_free(ring_);
    ring_ = nullptr;
    LOG_ERR("TTS", "Could not start the read-aloud worker");
    return false;
  }
  active_ = true;
  return true;
}

void ReadAloud::stop() {
  active_ = false;
  stopRequested_ = true;
}

void ReadAloud::shutdown(const uint32_t timeoutMs) {
  stop();
  if (waitForWorker(timeoutMs)) return;  // the worker powered the speaker down
  // Still inside one synthesis step. Only the worker may power the speaker down;
  // sleep turns the amplifier off (HalPowerManager) and resets the chip.
  LOG_ERR("TTS", "Read-aloud worker did not stop in time");
}

void ReadAloud::setVolume(const uint8_t volumePercent) {
  volume_ = volumePercent;
  speaker.setVolume(volumePercent);
}

void ReadAloud::queuePage(std::string text, const bool chapterEnd) {
  if (!active_ || !lock_) return;
  LockGuard guard(lock_);
  if (pageCount_ == MAX_PENDING_PAGES) return;  // caller checks pagesPending()
  const size_t slot = (pageHead_ + pageCount_) % MAX_PENDING_PAGES;
  pageText_[slot] = std::move(text);
  pageChapterEnd_[slot] = chapterEnd;
  ++pageCount_;
  ++pagesQueued_;
}

bool ReadAloud::takeFinishedPage() {
  if (!lock_) return false;
  LockGuard guard(lock_);
  if (markerCount_ == 0) return false;
  // Modular: the counters wrap after 74 hours of speech.
  if (static_cast<int32_t>(played_.load(std::memory_order_acquire) - markers_[markerHead_]) < 0) return false;
  markerHead_ = (markerHead_ + 1) % (MAX_PENDING_PAGES + 1);
  --markerCount_;
  ++pagesFinished_;
  return true;
}

bool ReadAloud::popPage(std::string& text, bool& chapterEnd) {
  LockGuard guard(lock_);
  if (pageCount_ == 0) return false;
  text = std::move(pageText_[pageHead_]);
  chapterEnd = pageChapterEnd_[pageHead_];
  pageHead_ = (pageHead_ + 1) % MAX_PENDING_PAGES;
  --pageCount_;
  return true;
}

void ReadAloud::pushMarker(const uint32_t endSample) {
  LockGuard guard(lock_);
  if (markerCount_ == MAX_PENDING_PAGES + 1) return;
  markers_[(markerHead_ + markerCount_) % (MAX_PENDING_PAGES + 1)] = endSample;
  ++markerCount_;
}

bool ReadAloud::waitForWorker(const uint32_t timeoutMs) const {
  const TickType_t started = xTaskGetTickCount();
  while (workerRunning_) {
    if (xTaskGetTickCount() - started >= pdMS_TO_TICKS(timeoutMs)) return false;
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  return true;
}

void ReadAloud::workerEntry(void* self) { static_cast<ReadAloud*>(self)->workerMain(); }

void ReadAloud::workerMain() {
  bool ok = voiceFsMount();
  if (!ok) LOG_ERR("TTS", "Voice data missing: flash the TTS factory image");
  ok = ok && nanovoice::load(VOICE_FS_BASE "/atom.gguf", VOICE_FS_BASE "/lexicon.alx");
  if (!ok) LOG_ERR("TTS", "Could not load the voice");
  ok = ok && speaker.begin();
  if (ok) {
    speaker.setVolume(volume_);
    freeink::AudioManager::WavSource source;
    source.read = [this](uint8_t* dst, size_t len) { return readStream(dst, len); };
    source.seek = [this](size_t pos) { return seekStream(pos); };
    ok = !stopRequested_ && speaker.play(source, false);
    if (!ok && !stopRequested_) LOG_ERR("TTS", "Speaker did not start");
  }
  if (!ok && !stopRequested_) failed_ = true;

  SpeechChunker chunker(MAX_PIECE_CHARS);
  std::string text;
  std::string piece;
  bool chapterEnd = false;
  int failuresInRow = 0;
  const int speakerIndex = SPEAKER_OF_VOICE[static_cast<uint8_t>(voice_)];
  while (ok && !stopRequested_) {
    if (!popPage(text, chapterEnd)) {
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }
    chunker.append(text);
    while (!stopRequested_ && chunker.next(piece, chapterEnd)) {
      if (nanovoice::speak(piece.c_str(), speakerIndex, MAX_FRAMES, onSamples, this, isCancelled, this)) {
        failuresInRow = 0;
        continue;
      }
      if (stopRequested_) break;
      // The engine refuses a piece whose audio would clip; skip it.
      LOG_ERR("TTS", "Could not speak %u bytes", static_cast<unsigned>(piece.size()));
      if (++failuresInRow == MAX_FAILURES_IN_ROW) {
        failed_ = true;
        ok = false;
        break;
      }
    }
    pushMarker(written_.load(std::memory_order_relaxed));
  }

  // Returns once the audio task no longer reads the ring, and turns the
  // amplifier off until the next start.
  speaker.powerDown();
  nanovoice::unload();
  LOG_INF("TTS", "Read-aloud worker done; stack headroom %u bytes",
          static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
  heap_caps_free(ring_);
  ring_ = nullptr;
  workerRunning_ = false;
  vTaskDelete(nullptr);
}

void ReadAloud::onSamples(const float* samples, const size_t count, void* self) {
  auto* readAloudSelf = static_cast<ReadAloud*>(self);
  constexpr size_t MAX_IN = 512;  // engine contract
  int16_t pcm[Resampler24To16::maxOutput(MAX_IN)];
  for (size_t done = 0; done < count; done += MAX_IN) {
    const size_t n = std::min(MAX_IN, count - done);
    readAloudSelf->writeRing(pcm, readAloudSelf->resampler_.process(samples + done, n, pcm));
  }
}

bool ReadAloud::isCancelled(void* self) { return static_cast<ReadAloud*>(self)->stopRequested_; }

void ReadAloud::writeRing(const int16_t* samples, size_t count) {
  while (count && !stopRequested_) {
    const uint32_t written = written_.load(std::memory_order_relaxed);
    const uint32_t space = RING_SAMPLES - (written - played_.load(std::memory_order_acquire));
    if (space == 0) {
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    const uint32_t at = written % RING_SAMPLES;
    const size_t n = std::min<size_t>({count, space, RING_SAMPLES - at});
    std::memcpy(ring_ + at, samples, n * sizeof(int16_t));
    written_.store(written + n, std::memory_order_release);
    samples += n;
    count -= n;
  }
}

// AudioManager's task: header first, then speech, or silence when the worker
// is behind or reading was stopped. Never short, so playback never ends.
int ReadAloud::readStream(uint8_t* dst, const size_t len) {
  size_t done = 0;
  while (streamPos_ < sizeof(WAV_HEADER) && done < len) dst[done++] = WAV_HEADER[streamPos_++];

  const uint32_t played = played_.load(std::memory_order_relaxed);
  uint32_t available = stopRequested_ ? 0 : written_.load(std::memory_order_acquire) - played;
  size_t samples = std::min<size_t>((len - done) / sizeof(int16_t), available);
  uint32_t at = played % RING_SAMPLES;
  for (size_t left = samples; left;) {
    const size_t n = std::min<size_t>(left, RING_SAMPLES - at);
    std::memcpy(dst + done, ring_ + at, n * sizeof(int16_t));
    done += n * sizeof(int16_t);
    at = (at + n) % RING_SAMPLES;
    left -= n;
  }
  played_.store(played + samples, std::memory_order_release);
  std::memset(dst + done, 0, len - done);
  return static_cast<int>(len);
}

bool ReadAloud::seekStream(const size_t pos) {
  if (pos > sizeof(WAV_HEADER)) return false;
  streamPos_ = pos;
  return true;
}

}  // namespace tts

#endif  // CROSSPOINT_TTS
