#include "MeditationActivity.h"

#if CROSSPOINT_MODERN_THEME

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "components/themes/modern/ModernDraw.h"
#include "components/themes/modern/ModernMeditate.h"
#include "meditation/CalmSoundPlayer.h"
#include "meditation/MeditationLog.h"

using namespace modernDraw;
using namespace modernMeditate;

namespace {

constexpr uint32_t MINUTE_MS = 60 * 1000UL;
constexpr int BOTTOM_MARGIN = 32;
constexpr int BUTTON_GAP = 16;
constexpr int BUTTON_WIDTH = (INNER_WIDTH - BUTTON_GAP) / 2;
constexpr int RUN_RING_RADIUS = 200;
constexpr int RUN_RING_STROKE = 30;
constexpr int DONE_RING_RADIUS = 150;
constexpr int DONE_RING_STROKE = 26;
// STR_THREE_RINGS on the Meditate page names this number.
constexpr uint8_t END_RINGS = 3;
// How long leaving the timer waits for the speaker to power down.
constexpr uint32_t SPEAKER_RELEASE_MS = 2500;

// The speaker exists only in builds with read aloud; elsewhere the timer is silent.
#if CROSSPOINT_TTS
// False while read aloud still holds the speaker: it can for some seconds after it was stopped.
bool soundReady() { return meditation::calmSoundPlayer.canPlay(); }
void soundStart(const bool ambient) { meditation::calmSoundPlayer.start(ambient, 1, SETTINGS.readAloudVolume); }
void soundAmbient(const bool on) { meditation::calmSoundPlayer.setAmbient(on); }
void soundBell(const uint8_t rings) { meditation::calmSoundPlayer.strikeBell(rings); }
void soundStop() { meditation::calmSoundPlayer.stop(); }
void soundRelease() { meditation::calmSoundPlayer.shutdown(SPEAKER_RELEASE_MS); }
void soundVolume() { meditation::calmSoundPlayer.setVolume(SETTINGS.readAloudVolume); }
#else
bool soundReady() { return true; }
void soundStart(bool) {}
void soundAmbient(bool) {}
void soundBell(uint8_t) {}
void soundStop() {}
void soundRelease() {}
void soundVolume() {}
#endif

}  // namespace

void MeditationActivity::onEnter() {
  Activity::onEnter();
  startSession();
}

void MeditationActivity::onExit() {
  // The render lock is held here. Left by the Home gesture or by sleep: keep the
  // minutes meditated so far.
  if (state != State::Done && !logged) {
    const auto meditated = static_cast<uint8_t>(elapsedMs() / MINUTE_MS);
    if (meditated > 0) meditationLog::append(meditated);
    logged = true;
  }
  soundRelease();
#if CROSSPOINT_TTS
  if (volumeChanged) SETTINGS.saveToFile();
#endif
  Activity::onExit();
}

void MeditationActivity::startSession() {
  {
    RenderLock lock;
    state = State::Running;
    ranMs = 0;
    resumedAt = millis();
    minutesLeft = minutes;
    intervalBells = 0;
    doneMinutes = 0;
    logged = false;
    cleanPaint = true;
  }
  // When the speaker is not free yet, loop() starts the sound as soon as it is.
  startSoundWaiting = !soundReady();
  if (!startSoundWaiting) soundStart(calmSound);
  requestUpdate();
}

uint32_t MeditationActivity::elapsedMs() const {
  const uint32_t total = static_cast<uint32_t>(minutes) * MINUTE_MS;
  const uint32_t ran = state == State::Running ? ranMs + static_cast<uint32_t>(millis() - resumedAt) : ranMs;
  return std::min(ran, total);
}

void MeditationActivity::togglePause() {
  {
    RenderLock lock;
    if (state == State::Running) {
      ranMs = elapsedMs();
      state = State::Paused;
    } else if (state == State::Paused) {
      resumedAt = millis();
      state = State::Running;
    }
  }
  if (calmSound) soundAmbient(state == State::Running);
  requestUpdate();
}

void MeditationActivity::endSession(const bool completed) {
  startSoundWaiting = false;
  const auto meditated = static_cast<uint8_t>(completed ? minutes : elapsedMs() / MINUTE_MS);
  if (meditated == 0) {
    // Stopped within the first minute: nothing to show or to log.
    soundStop();
    finish();
    return;
  }
  {
    RenderLock lock;
    ranMs = elapsedMs();
    state = State::Done;
    doneMinutes = meditated;
    cleanPaint = true;
  }
  if (completed) {
    soundAmbient(false);
    soundBell(END_RINGS);
  } else {
    soundStop();
  }
  logSession();
  requestUpdate();
}

// Takes the render lock: not for onExit().
void MeditationActivity::logSession() {
  if (logged || doneMinutes == 0) return;
  logged = true;
  meditationLog::append(doneMinutes);
  const meditationlog::Summary fresh = meditationLog::summary();
  RenderLock lock;
  summary = fresh;
}

void MeditationActivity::changeVolume(const int step) {
#if CROSSPOINT_TTS
  const int volume =
      std::clamp<int>(SETTINGS.readAloudVolume + step * CrossPointSettings::READ_ALOUD_VOLUME_STEP,
                      CrossPointSettings::READ_ALOUD_VOLUME_MIN, CrossPointSettings::READ_ALOUD_VOLUME_MAX);
  if (volume == SETTINGS.readAloudVolume) return;
  SETTINGS.readAloudVolume = static_cast<uint8_t>(volume);
  volumeChanged = true;
  soundVolume();
#else
  (void)step;
#endif
}

int MeditationActivity::buttonsTop() const {
  const GfxRenderer::PhysicalScope physical(renderer);
  return renderer.getScreenHeight() - BOTTOM_MARGIN - BUTTON_HEIGHT;
}

void MeditationActivity::loop() {
  // Both screens end in two buttons side by side; Confirm presses the right one.
  // Back ends a session, and leaves the summary.
  enum class Press : uint8_t { None, Left, Right, Back };
  Press press = Press::None;
  int tapX = 0;
  int tapY = 0;
  if (mappedInput.wasScreenTapped(tapX, tapY)) {
    // Taps arrive in logical units; the screen is laid out in panel pixels.
    const int x = static_cast<int>(lroundf(static_cast<float>(tapX) * GfxRenderer::uiScale()));
    const int y = static_cast<int>(lroundf(static_cast<float>(tapY) * GfxRenderer::uiScale()));
    if (y >= buttonsTop() - BUTTON_GAP) press = x < DESIGN_WIDTH / 2 ? Press::Left : Press::Right;
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    press = Press::Right;
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    press = Press::Back;
  }

  if (state == State::Done) {
    if (press == Press::Left) {
      haptic_feedback::touchAction();
      startSession();
    } else if (press != Press::None) {
      haptic_feedback::touchAction();
      finish();
    }
    return;
  }

  if (press == Press::Left || press == Press::Back) {
    haptic_feedback::touchAction();
    endSession(false);
    return;
  }
  if (press == Press::Right) {
    haptic_feedback::touchAction();
    togglePause();
    return;
  }
  // The side buttons set the sound's volume.
  if (mappedInput.wasReleased(MappedInputManager::Button::Up)) changeVolume(1);
  if (mappedInput.wasReleased(MappedInputManager::Button::Down)) changeVolume(-1);
  if (state != State::Running) return;

  if (startSoundWaiting && soundReady()) {
    startSoundWaiting = false;
    soundStart(calmSound);
  }

  const uint32_t elapsed = elapsedMs();
  const uint32_t total = static_cast<uint32_t>(minutes) * MINUTE_MS;
  if (elapsed >= total) {
    endSession(true);
    return;
  }
  if (intervalBell) {
    const auto due = static_cast<uint8_t>(elapsed / (INTERVAL_MINUTES * MINUTE_MS));
    if (due > intervalBells) {
      intervalBells = due;
      soundBell(1);
    }
  }
  // The screen follows the minutes: one e-ink refresh a minute.
  const auto left = static_cast<uint8_t>((total - elapsed + MINUTE_MS - 1) / MINUTE_MS);
  if (left != minutesLeft) {
    {
      RenderLock lock;
      minutesLeft = left;
    }
    requestUpdate();
  }
}

void MeditationActivity::render(RenderLock&&) {
  const GfxRenderer::PhysicalScope physical(renderer);
  renderer.clearScreen();
  if (state == State::Done) {
    drawDone();
  } else {
    drawRunning();
  }
  // The minute ticks are fast refreshes; the start and the summary clean the panel.
  renderer.displayBuffer(cleanPaint ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  cleanPaint = false;
}

void MeditationActivity::drawRunning() const {
  char session[64];
  snprintf(session, sizeof(session), tr(STR_N_MIN_SESSION), static_cast<int>(minutes));
  drawStatusRow(renderer, session);

  const int cx = DESIGN_WIDTH / 2;
  const int bottom = buttonsTop();
  const bool paused = state == State::Paused;
  // The ring and the line under it, centered between the status row and the buttons.
  constexpr int RING = 2 * RUN_RING_RADIUS + RUN_RING_STROKE;
  constexpr int LINE_GAP = 56;
  constexpr int LINE = 40;
  const int top = MAIN_TOP + std::max(0, (bottom - 24 - MAIN_TOP - RING - LINE_GAP - LINE) / 2);
  const int cy = top + RING / 2;
  drawSegmentRing(renderer, cx, cy, RUN_RING_RADIUS, RUN_RING_STROKE, minutes, minutes - minutesLeft);
  char left[8];
  snprintf(left, sizeof(left), "%u", static_cast<unsigned>(minutesLeft));
  textCentered(renderer, Role::FigureL, cx, cy + 20, left, true, EpdFontFamily::BOLD);
  textCentered(renderer, Role::Body, cx, cy + 66, paused ? tr(STR_MEDITATE_PAUSED_SHORT) : tr(STR_MIN_LEFT));

  const auto lines =
      renderer.wrappedText(font(Role::Quote), paused ? tr(STR_MEDITATE_PAUSED) : tr(STR_MEDITATE_BREATHE), INNER_WIDTH,
                           2, EpdFontFamily::ITALIC);
  int baseline = top + RING + LINE_GAP + 30;
  for (const auto& line : lines) {
    textCentered(renderer, Role::Quote, cx, baseline, line.c_str(), true, EpdFontFamily::ITALIC);
    baseline += 48;
  }

  drawButton(renderer, SIDE, bottom, BUTTON_WIDTH, tr(STR_MEDITATE_END), false, Glyph::Stop);
  drawButton(renderer, DESIGN_WIDTH - SIDE - BUTTON_WIDTH, bottom, BUTTON_WIDTH,
             paused ? tr(STR_RESUME) : tr(STR_MEDITATE_PAUSE), true, paused ? Glyph::Play : Glyph::Pause);
}

void MeditationActivity::drawDone() const {
  drawStatusRow(renderer);
  const int cx = DESIGN_WIDTH / 2;
  const int bottom = buttonsTop();
  constexpr int RING = 2 * DONE_RING_RADIUS + DONE_RING_STROKE;
  constexpr int TEXT_BLOCK = 92;
  constexpr int TILE_HEIGHT = 150;
  constexpr int GAP = 36;
  const int top = MAIN_TOP + std::max(0, (bottom - 24 - MAIN_TOP - RING - GAP - TEXT_BLOCK - GAP - TILE_HEIGHT) / 2);
  const int cy = top + RING / 2;
  drawSegmentRing(renderer, cx, cy, DONE_RING_RADIUS, DONE_RING_STROKE, minutes, minutes);
  drawCheck(renderer, cx, cy);

  const int textTop = top + RING + GAP;
  // The title steps down a size when a translation is too wide.
  const Role titleRole = width(renderer, Role::Title, tr(STR_SESSION_COMPLETE), EpdFontFamily::BOLD) <= INNER_WIDTH
                             ? Role::Title
                             : Role::Heading;
  textCentered(renderer, titleRole, cx, textTop + 44, tr(STR_SESSION_COMPLETE), true, EpdFontFamily::BOLD);
  char quiet[64];
  snprintf(quiet, sizeof(quiet), tr(STR_N_MIN_OF_QUIET), static_cast<int>(doneMinutes));
  textCentered(renderer, Role::Body, cx, textTop + 84, quiet);

  // The history needs the clock; without it the tiles stay away.
  if (summary.valid) {
    const int tilesTop = textTop + TEXT_BLOCK + GAP;
    char streak[12];
    snprintf(streak, sizeof(streak), "%u", static_cast<unsigned>(summary.streakDays));
    char week[12];
    snprintf(week, sizeof(week), "%u", static_cast<unsigned>(summary.weekMinutes));
    drawTile(renderer, SIDE, tilesTop, BUTTON_WIDTH, TILE_HEIGHT, true, TileIcon::Flame, Role::FigureS, streak,
             tr(STR_DAY_STREAK));
    drawTile(renderer, DESIGN_WIDTH - SIDE - BUTTON_WIDTH, tilesTop, BUTTON_WIDTH, TILE_HEIGHT, false, TileIcon::Clock,
             Role::FigureS, week, tr(STR_MINUTES_THIS_WEEK));
  }

  drawButton(renderer, SIDE, bottom, BUTTON_WIDTH, tr(STR_MEDITATE_AGAIN), false);
  drawButton(renderer, DESIGN_WIDTH - SIDE - BUTTON_WIDTH, bottom, BUTTON_WIDTH, tr(STR_DONE), true);
}

#endif
