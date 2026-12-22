#pragma once

#include <cstddef>
#include <cstdint>

namespace meditation {

// Calm sound for the meditation timer, made from sine waves: a slow drone, a soft
// singing-bowl stroke now and then, and bells on request. Mono 16-bit samples.
//
// Integer maths only once constructed; no heap, no files. The same seed gives the same
// sound. Not thread-safe: one task calls it.
//
// Cost, estimated and not measured on the device: about 12 integer operations per
// sample for each oscillator that sounds, so about 330 per sample with the drone and
// all four bowls ringing.
class CalmSound {
 public:
  // sampleRate from 8000 to 48000 Hz. seed chooses the pitches and timing of the bowl.
  explicit CalmSound(uint32_t sampleRate, uint32_t seed = 1);

  // The background layer: drone and bowl. It fades in and out over about four seconds.
  void setAmbient(bool on);
  // Bell strokes, louder than the background: the first at once, the others about
  // 3.4 s apart. 1 for the start and interval bells, 3 for the end bell.
  void strikeBell(uint8_t rings = 1);
  // Fades out all that sounds or waits, in about 2.5 s. What is asked for during the
  // fade starts when it is over.
  void fadeOut();
  // True while nothing sounds and nothing is waiting to: before the first request,
  // after fadeOut() has finished, or once the background is off and the bells have
  // rung out. The output is then all zeros.
  bool finished() const { return silent_; }

  void render(int16_t* out, size_t frames);

  uint32_t sampleRate() const { return rate_; }

 private:
  static constexpr int BLOCK = 32;  // samples between level updates
  static constexpr int DRONE_COUNT = 7;
  static constexpr int BOWL_COUNT = 4;
  static constexpr int BOWL_OSCS = 5;  // two pairs that beat slowly, and one high partial
  static constexpr int BOWL_PARTIALS = 3;
  static constexpr int PITCH_COUNT = 6;
  static constexpr int OSC_COUNT = DRONE_COUNT + BOWL_COUNT * BOWL_OSCS;

  // gain and ramp: 1 << 28 is full scale; ramp is added every sample.
  struct Osc {
    uint32_t phase = 0;
    uint32_t step = 0;
    int32_t gain = 0;
    int32_t ramp = 0;
  };
  struct Bowl {
    bool active = false;
    bool ambient = false;
    uint16_t age = 0;                   // level updates since the stroke, up to the attack length
    int32_t level[BOWL_PARTIALS] = {};  // each partial's level, dying away
  };

  void control();
  void strike(bool ambient, int pitch);
  void finishFade();
  uint32_t random();
  uint32_t randomBetween(uint32_t low, uint32_t high);
  static void aim(int32_t& gain, int32_t& ramp, int32_t target);

  uint32_t rate_;
  uint32_t rng_;
  uint8_t blockPos_ = 0;
  bool silent_ = true;
  bool ambientOn_ = false;
  bool fading_ = false;
  bool ambientAfterFade_ = false;  // asked for during a fade
  uint8_t ringsAfterFade_ = 0;
  uint8_t ringsPending_ = 0;
  uint8_t lastPitch_ = 0;
  int32_t ambient_ = 0;  // background fade position, 0..32768
  int32_t ambientStep_ = 1;
  int32_t master_ = 1 << 28;
  int32_t masterRamp_ = 0;
  int32_t masterTarget_ = 1 << 28;
  int32_t masterStep_ = 1;
  uint32_t ringWait_ = 0;     // level updates until the next bell stroke may sound
  uint32_t ambientWait_ = 0;  // level updates until the next bowl stroke
  uint32_t ringGap_ = 0;
  uint32_t updatesPerSecond_ = 0;
  uint16_t attack_[2] = {};                // level updates of attack: bell, bowl
  uint32_t decay_[2][BOWL_PARTIALS] = {};  // per update, as a fraction of 2^32

  Osc osc_[OSC_COUNT];
  uint32_t swellPhase_[DRONE_COUNT] = {};
  uint32_t swellStep_[DRONE_COUNT] = {};
  int32_t droneLevel_[DRONE_COUNT] = {};
  Bowl bowls_[BOWL_COUNT];
  uint32_t pitchStep_[PITCH_COUNT][BOWL_OSCS] = {};
};

}  // namespace meditation
