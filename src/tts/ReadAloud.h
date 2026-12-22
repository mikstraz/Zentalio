#pragma once

#if CROSSPOINT_TTS

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "Resampler.h"

namespace tts {

enum class Voice : uint8_t { Cassidy = 0, Mark = 1 };

// Reads book text aloud. The reader queues the text of each page in reading
// order; a worker task speaks it through the speaker and reports each page
// whose audio has finished playing, so the reader can turn the page.
//
// Threads: the reader calls the public methods; the worker synthesizes and
// fills a PSRAM ring buffer; AudioManager's task drains it at 16 kHz.
class ReadAloud {
 public:
  static constexpr size_t MAX_PENDING_PAGES = 2;

  // Starts the worker. False if a previous worker is still finishing a piece
  // or memory is short. Voice and speaker problems show up as hasFailed().
  bool start(Voice voice, uint8_t volumePercent);
  // Silences the speaker at once. The worker exits after its current piece.
  void stop();
  // stop(), then waits up to timeoutMs for the worker and powers the speaker
  // down. For deep sleep.
  void shutdown(uint32_t timeoutMs);
  void setVolume(uint8_t volumePercent);

  bool isActive() const { return active_; }
  // False from start() until the worker has ended and let go of the speaker, which
  // can be some seconds after stop().
  bool isIdle() const { return !active_ && !workerRunning_; }
  // Audio is waiting to be played: with the reader covered by another screen,
  // reading continues only until the queued pages run out.
  bool isSpeaking() const {
    return active_ && !failed_ && written_.load(std::memory_order_acquire) != played_.load(std::memory_order_acquire);
  }
  // Home's Read aloud button: the reader starts reading once its page is shown.
  void requestStartOnOpen() { startOnOpen_ = true; }
  bool takeStartOnOpen() {
    const bool requested = startOnOpen_;
    startOnOpen_ = false;
    return requested;
  }
  bool hasFailed() const { return failed_; }

  // Text of the next page. chapterEnd also speaks an unfinished last sentence.
  void queuePage(std::string text, bool chapterEnd);
  size_t pagesPending() const { return pagesQueued_ - pagesFinished_; }
  // True once for each queued page whose audio has played to the end.
  bool takeFinishedPage();

 private:
  static void workerEntry(void* self);
  void workerMain();
  bool popPage(std::string& text, bool& chapterEnd);
  void pushMarker(uint32_t endSample);
  static void onSamples(const float* samples, size_t count, void* self);
  static bool isCancelled(void* self);
  void writeRing(const int16_t* samples, size_t count);
  int readStream(uint8_t* dst, size_t len);
  bool seekStream(size_t pos);
  bool waitForWorker(uint32_t timeoutMs) const;

  // Set by the reader thread.
  std::atomic<bool> active_{false};
  std::atomic<bool> stopRequested_{false};
  size_t pagesQueued_ = 0;
  size_t pagesFinished_ = 0;
  Voice voice_ = Voice::Cassidy;
  uint8_t volume_ = 70;

  // Set by the worker.
  std::atomic<bool> workerRunning_{false};
  std::atomic<bool> failed_{false};
  Resampler24To16 resampler_;

  // Ring buffer: the worker advances written_, the audio task played_.
  int16_t* ring_ = nullptr;
  std::atomic<uint32_t> written_{0};
  std::atomic<uint32_t> played_{0};
  size_t streamPos_ = 0;

  // Pages handed over to the worker, and the sample count at which each
  // spoken page ends. Guarded by lock_.
  void* lock_ = nullptr;  // SemaphoreHandle_t
  bool startOnOpen_ = false;
  std::string pageText_[MAX_PENDING_PAGES];
  bool pageChapterEnd_[MAX_PENDING_PAGES] = {};
  size_t pageHead_ = 0;
  size_t pageCount_ = 0;
  uint32_t markers_[MAX_PENDING_PAGES + 1] = {};
  size_t markerHead_ = 0;
  size_t markerCount_ = 0;
};

extern ReadAloud readAloud;

}  // namespace tts

#endif  // CROSSPOINT_TTS
