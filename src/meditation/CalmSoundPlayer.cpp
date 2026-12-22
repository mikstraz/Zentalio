// Not run on hardware yet. The AudioManager and FreeRTOS calls are the ones
// src/tts/ReadAloud.cpp makes; lines marked ASSUMPTION are unchecked on the device.
#if CROSSPOINT_TTS

#include "CalmSoundPlayer.h"

#include <AudioManager.h>
#include <Logging.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstring>
#include <new>

#include "tts/ReadAloud.h"

namespace meditation {

CalmSoundPlayer calmSoundPlayer;

namespace {

// Its own AudioManager. The Metalio speaker has one owner at a time
// (metalio::acquireAudio), so begin() fails while read aloud's object holds it.
freeink::AudioManager speaker;

constexpr uint32_t OUTPUT_RATE = 16000;  // the only rate the Metalio speaker takes
// ASSUMPTION: enough for begin() (UART and I2S driver setup) and play(). The task
// logs its headroom when it ends.
constexpr uint32_t TASK_STACK_BYTES = 6 * 1024;
constexpr int TASK_CORE = 0;
constexpr uint32_t POLL_MS = 20;
// Silence played before the speaker powers down. ASSUMPTION: longer than the I2S
// driver's queue (48 ms on the E-Ink4-Plus, 90 ms otherwise), so the last sound has left the speaker.
constexpr uint32_t CLOSE_AFTER_FRAMES = OUTPUT_RATE / 2;
// shutdown(): a ramp to silence, then enough silence to push it through the queue.
constexpr uint32_t CUT_RAMP_FRAMES = OUTPUT_RATE / 20;
constexpr uint32_t CUT_DRAIN_FRAMES = OUTPUT_RATE * 3 / 20;
constexpr size_t MAX_FRAMES = 128;  // AudioManager asks for no more at a time
constexpr uint8_t MAX_RINGS = 9;

// Mono 16-bit PCM at 16 kHz with a data length no session reaches (18 hours): the
// header read aloud uses.
constexpr uint8_t WAV_HEADER[] = {'R', 'I', 'F', 'F', 0x14, 0x00, 0x00, 0x80, 'W', 'A',  'V',  'E',  'f',  'm',  't',
                                  ' ', 16,  0,   0,   0,    1,    0,    1,    0,   0x80, 0x3E, 0,    0,    0x00, 0x7D,
                                  0,   0,   2,   0,   16,   0,    'd',  'a',  't', 'a',  0xF0, 0xFF, 0xFF, 0x7F};

}  // namespace

bool CalmSoundPlayer::start(const bool ambient, const uint8_t rings, const uint8_t volumePercent) {
  setVolume(volumePercent);
  const bool bell = strikeBell(rings);
  return setAmbient(ambient) && bell;
}

bool CalmSoundPlayer::setAmbient(const bool on) {
  if (!on) {
    ambientWanted_ = false;
    return true;
  }
  if (!canPlay()) return false;
  // Nothing is playing: a bell that missed its moment must not ring now.
  if (!running_) bellsTaken_ = bellsPosted_.load();
  ambientWanted_ = true;
  return ensureRunning();
}

bool CalmSoundPlayer::strikeBell(const uint8_t rings) {
  if (rings == 0) return true;
  if (!canPlay()) return false;
  if (!running_) bellsTaken_ = bellsPosted_.load();
  bellsPosted_ += std::min<uint8_t>(rings, MAX_RINGS);
  return ensureRunning();
}

void CalmSoundPlayer::stop() {
  ambientWanted_ = false;
  // The audio task reads these in the other order, so it never fades without the count.
  bellsDropped_ = bellsPosted_.load();
  ++fadesPosted_;
}

bool CalmSoundPlayer::shutdown(const uint32_t timeoutMs) {
  ambientWanted_ = false;
  if (!running_) return true;
  quit_ = true;
  const TickType_t started = xTaskGetTickCount();
  while (running_) {
    if (xTaskGetTickCount() - started >= pdMS_TO_TICKS(timeoutMs)) {
      LOG_ERR("MED", "Calm sound did not stop in time");
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  return true;
}

void CalmSoundPlayer::setVolume(const uint8_t volumePercent) {
  volume_ = volumePercent;
  // As ReadAloud::setVolume does. On Metalio this only stores the software gain.
  speaker.setVolume(volumePercent);
}

// Read aloud's worker keeps the speaker until it has finished its piece, which can be
// after read aloud was stopped.
bool CalmSoundPlayer::canPlay() const { return tts::readAloud.isIdle() && !(quit_ && running_); }

bool CalmSoundPlayer::ensureRunning() {
  if (running_.exchange(true)) return true;
  quit_ = false;
  if (xTaskCreatePinnedToCore(taskEntry, "calm_sound", TASK_STACK_BYTES, this, tskIDLE_PRIORITY + 1, nullptr,
                              TASK_CORE) == pdPASS) {
    return true;
  }
  LOG_ERR("MED", "Could not start the calm sound task");
  bellsTaken_ = bellsPosted_.load();
  running_ = false;
  return false;
}

bool CalmSoundPlayer::wanted() const { return ambientWanted_ || bellsPosted_.load() != bellsTaken_.load(); }

void CalmSoundPlayer::taskEntry(void* self) { static_cast<CalmSoundPlayer*>(self)->taskMain(); }

// The control task: plays until the audio task closes, powers the speaker down, and
// goes round again when something was asked for meanwhile.
void CalmSoundPlayer::taskMain() {
  for (;;) {
    const bool ok = playUntilClosed();
    // Returns once the audio task has ended; turns the amplifier off and releases the
    // speaker. Does nothing when begin() failed.
    speaker.powerDown();
    const bool quitting = quit_;
    if (!ok && !quitting) LOG_ERR("MED", "Speaker did not play the calm sound");
    // Bells that could not ring are dropped, not kept for later.
    if (!ok || quitting) bellsTaken_ = bellsPosted_.load();
    running_ = false;
    // A request may have come in after the audio task closed: take the speaker again,
    // unless that request has started a new task already.
    if (!ok || quitting || quit_ || !wanted() || running_.exchange(true)) break;
  }
  LOG_INF("MED", "Calm sound task done; stack headroom %u bytes",
          static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
  vTaskDelete(nullptr);
}

// False when the speaker did not start or stopped by itself.
bool CalmSoundPlayer::playUntilClosed() {
  // The audio task is not running here, so its state can be set.
  // A new seed each time, so the bowl does not repeat itself. fadesTaken_ stays: a
  // stop() made while the speaker was coming up still drops the bells before it.
  // Built in place: a temporary would put about 800 bytes on this task's stack.
  new (&sound_) CalmSound(OUTPUT_RATE, esp_random());
  streamPos_ = 0;
  silentFrames_ = 0;
  cutFrames_ = 0;
  ambientApplied_ = false;
  closed_ = false;

  // Blocks about 0.7 s while the audio module starts (metalio::acquireAudio).
  if (!speaker.begin()) return false;
  if (quit_) return true;
  speaker.setVolume(volume_);
  freeink::AudioManager::WavSource source;
  source.read = [this](uint8_t* dst, size_t len) { return readStream(dst, len); };
  source.seek = [this](size_t pos) { return seekStream(pos); };
  if (!speaker.play(source, false)) return false;
  // The amplifier is turned on by AudioManager's task once silence flows.
  while (!closed_) {
    if (!speaker.isPlaying()) return false;  // an I2S write failed
    vTaskDelay(pdMS_TO_TICKS(POLL_MS));
  }
  return true;
}

// AudioManager's task (and play(), for the header): never short, so playback only
// ends when the control task powers the speaker down.
int CalmSoundPlayer::readStream(uint8_t* dst, const size_t len) {
  size_t done = 0;
  while (streamPos_ < sizeof(WAV_HEADER) && done < len) dst[done++] = WAV_HEADER[streamPos_++];

  // Rendered here and copied: dst need not be aligned for int16_t.
  int16_t pcm[MAX_FRAMES];
  while (len - done >= sizeof(int16_t)) {
    const size_t frames = std::min<size_t>((len - done) / sizeof(int16_t), MAX_FRAMES);
    renderFrames(pcm, frames);
    std::memcpy(dst + done, pcm, frames * sizeof(int16_t));
    done += frames * sizeof(int16_t);
  }
  std::memset(dst + done, 0, len - done);
  return static_cast<int>(len);
}

bool CalmSoundPlayer::seekStream(const size_t pos) {
  if (pos > sizeof(WAV_HEADER)) return false;
  streamPos_ = pos;
  return true;
}

void CalmSoundPlayer::renderFrames(int16_t* out, const size_t frames) {
  if (closed_) {
    std::memset(out, 0, frames * sizeof(int16_t));
    return;
  }
  if (quit_) {
    // shutdown(): a short ramp instead of a click, then silence.
    sound_.render(out, frames);
    for (size_t i = 0; i < frames; ++i) {
      const uint32_t left = cutFrames_ < CUT_RAMP_FRAMES ? CUT_RAMP_FRAMES - cutFrames_ : 0;
      out[i] = static_cast<int16_t>(static_cast<int32_t>(out[i]) * static_cast<int32_t>(left) /
                                    static_cast<int32_t>(CUT_RAMP_FRAMES));
      ++cutFrames_;
    }
    if (cutFrames_ >= CUT_RAMP_FRAMES + CUT_DRAIN_FRAMES) closed_ = true;
    return;
  }
  takeRequests();
  sound_.render(out, frames);
  // Closing is decided here, in the task that takes the requests: a request is either
  // played, or still waiting when the control task looks.
  silentFrames_ = sound_.finished() ? silentFrames_ + static_cast<uint32_t>(frames) : 0;
  if (silentFrames_ >= CLOSE_AFTER_FRAMES) closed_ = true;
}

void CalmSoundPlayer::takeRequests() {
  const uint32_t fades = fadesPosted_.load();
  if (fades != fadesTaken_) {
    fadesTaken_ = fades;
    // Bells asked for before the stop go with it.
    const uint32_t dropped = bellsDropped_.load();
    if (static_cast<int32_t>(dropped - bellsTaken_.load()) > 0) bellsTaken_ = dropped;
    sound_.fadeOut();
    ambientApplied_ = false;  // the fade ends with the background off
  }
  const bool ambient = ambientWanted_;
  if (ambient != ambientApplied_) {
    sound_.setAmbient(ambient);
    ambientApplied_ = ambient;
  }
  const uint32_t posted = bellsPosted_.load();
  const uint32_t taken = bellsTaken_.load();
  if (posted != taken) {
    sound_.strikeBell(static_cast<uint8_t>(std::min<uint32_t>(posted - taken, MAX_RINGS)));
    bellsTaken_ = posted;
  }
}

}  // namespace meditation

#endif  // CROSSPOINT_TTS
