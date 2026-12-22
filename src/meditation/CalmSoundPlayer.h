#pragma once

// Speaker output only exists in the read-aloud build (CROSSPOINT_TTS): no other
// build links AudioManager. Elsewhere this file is empty.
#if CROSSPOINT_TTS

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "CalmSound.h"

namespace meditation {

// Plays CalmSound through the speaker for the meditation timer.
//
// The speaker is on only while something sounds: the first request brings it up
// (about a second), and it powers down by itself half a second after the last bell
// has rung out with the background off.
//
// Threads: call the methods from the main loop only. A small control task brings the
// speaker up and powers it down. AudioManager's task pulls the samples: the sound is
// made inside its read callback, so there is no buffer to run empty.
//
// The speaker has one owner. Read aloud and this player must not run together:
// requests are refused while read aloud is active, and shutdown() must have returned
// true before read aloud starts.
class CalmSoundPlayer {
 public:
  // A session's start: volume, `rings` bell strokes (0 for none) and the background.
  bool start(bool ambient, uint8_t rings, uint8_t volumePercent);
  // Background on or off, with a fade of about four seconds: off to pause or end,
  // on to resume. False when refused (read aloud is active, or shutdown() is not done).
  bool setAmbient(bool on);
  // Bell strokes: 1 for an interval, 3 for the end. False when refused.
  bool strikeBell(uint8_t rings);
  // Fades out all that sounds or waits, in about 2.5 s. Returns at once.
  void stop();
  // Silences the speaker in about a fifth of a second and waits up to timeoutMs for
  // it to be released. True once it is. For leaving the timer, before read aloud
  // starts, and before deep sleep.
  bool shutdown(uint32_t timeoutMs);
  void setVolume(uint8_t volumePercent);

  // Bells or a fade still sound and no background is wanted. The main loop holds off
  // auto-sleep and keeps the CPU at full speed meanwhile. The background alone does
  // not count: the timer's screen keeps the device awake while a session runs, and a
  // session under another screen must not keep it awake for ever.
  bool ringingOut() const { return running_ && !ambientWanted_; }
  // False while read aloud still holds the speaker or shutdown() is not done: a bell
  // or setAmbient(true) is refused then, and the caller asks again later.
  bool canPlay() const;

 private:
  static void taskEntry(void* self);
  void taskMain();
  bool ensureRunning();
  bool playUntilClosed();
  int readStream(uint8_t* dst, size_t len);
  bool seekStream(size_t pos);
  void renderFrames(int16_t* out, size_t frames);
  void takeRequests();
  bool wanted() const;

  // Requests, set by the main loop.
  std::atomic<bool> ambientWanted_{false};
  std::atomic<uint32_t> bellsPosted_{0};   // bell strokes asked for, in total
  std::atomic<uint32_t> bellsDropped_{0};  // bellsPosted_ at the last stop()
  std::atomic<uint32_t> fadesPosted_{0};
  std::atomic<bool> quit_{false};  // shutdown() is waiting
  std::atomic<uint8_t> volume_{70};

  // Set by the control task and the audio task.
  std::atomic<bool> running_{false};     // a control task owns the speaker
  std::atomic<bool> closed_{false};      // the audio task takes no more requests: power down
  std::atomic<uint32_t> bellsTaken_{0};  // bell strokes handed to the sound, or dropped

  // Used by the audio task while it plays, and by the control task around that.
  CalmSound sound_{16000};
  size_t streamPos_ = 0;
  uint32_t fadesTaken_ = 0;
  uint32_t silentFrames_ = 0;
  uint32_t cutFrames_ = 0;
  bool ambientApplied_ = false;
};

extern CalmSoundPlayer calmSoundPlayer;

}  // namespace meditation

#endif  // CROSSPOINT_TTS
