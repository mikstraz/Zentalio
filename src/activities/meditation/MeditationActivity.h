#pragma once

#include "CrossPointSettings.h"

#if CROSSPOINT_MODERN_THEME

#include <cstdint>

#include "activities/Activity.h"
#include "meditation/MeditationLogCore.h"

// The meditation timer of the Zentalio theme, started from Home's Meditate page: a ring
// with one segment for each minute, then a summary. The screen changes once a minute.
// In builds with read aloud, a calm sound and bells play through the speaker.
class MeditationActivity final : public Activity {
 public:
  MeditationActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const uint8_t minutes,
                     const bool calmSound, const bool intervalBell)
      : Activity("Meditation", renderer, mappedInput),
        minutes(minutes),
        calmSound(calmSound),
        intervalBell(intervalBell) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  // A running session keeps the device awake; a paused or finished one may sleep.
  bool preventAutoSleep() override { return state == State::Running; }

 private:
  enum class State : uint8_t { Running, Paused, Done };

  void startSession();
  void togglePause();
  // Stops the timer, rings the end bell when the session ran its length, and logs it.
  void endSession(bool completed);
  // Adds the whole minutes meditated to the history, once, and reads the summary.
  void logSession();
  void changeVolume(int step);
  uint32_t elapsedMs() const;
  int buttonsTop() const;
  void drawRunning() const;
  void drawDone() const;

  const uint8_t minutes;
  const bool calmSound;
  const bool intervalBell;

  State state = State::Running;
  uint32_t ranMs = 0;           // meditated before the last resume
  unsigned long resumedAt = 0;  // millis() at the start or the last resume
  uint8_t minutesLeft = 0;      // as the screen shows it
  uint8_t intervalBells = 0;    // interval bells rung so far
  uint8_t doneMinutes = 0;      // whole minutes meditated, set when the session ends
  bool logged = false;
  bool volumeChanged = false;
  bool startSoundWaiting = false;  // read aloud still held the speaker at the start
  bool cleanPaint = true;          // the next paint is a new screen: refresh it fully
  meditationlog::Summary summary;  // the history after the session, for the summary screen
};

#endif
