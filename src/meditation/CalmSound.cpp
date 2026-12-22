#include "CalmSound.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace meditation {

namespace {

constexpr int TABLE_BITS = 10;
constexpr int TABLE_SIZE = 1 << TABLE_BITS;
constexpr int32_t FULL = 1 << 28;  // gain of full scale
constexpr int32_t UNITY = 32768;   // 1.0 in 15 fractional bits

// sin(2 pi turns) for turns in [0, 1], by its series; exact enough for a 16-bit table.
constexpr double sineOfTurns(double turns) {
  if (turns > 0.75) {
    turns -= 1.0;
  } else if (turns > 0.25) {
    turns = 0.5 - turns;
  }
  const double angle = turns * 6.283185307179586;
  const double square = angle * angle;
  double term = angle;
  double sum = angle;
  for (int n = 1; n <= 9; ++n) {
    term *= -square / ((2 * n) * (2 * n + 1));
    sum += term;
  }
  return sum;
}

// One cycle and a guard entry for interpolation. Kept in flash.
constexpr std::array<int16_t, TABLE_SIZE + 1> makeSineTable() {
  std::array<int16_t, TABLE_SIZE + 1> table{};
  for (int i = 0; i <= TABLE_SIZE; ++i) {
    const double value = sineOfTurns(static_cast<double>(i) / TABLE_SIZE) * 32767.0;
    table[i] = static_cast<int16_t>(value >= 0 ? value + 0.5 : value - 0.5);
  }
  return table;
}
constexpr std::array<int16_t, TABLE_SIZE + 1> SINE = makeSineTable();

// phase: 2^32 is one cycle. Result -32767..32767.
inline int32_t sine(const uint32_t phase) {
  const uint32_t index = phase >> (32 - TABLE_BITS);
  const int32_t fraction = (phase >> (32 - TABLE_BITS - 16)) & 0xFFFF;
  const int32_t a = SINE[index];
  const int32_t b = SINE[index + 1];
  return a + (((b - a) * fraction) >> 16);
}

// The drone: A3 with its fifth and octaves, two of them doubled a little sharp so they
// beat every few seconds. Levels as a fraction of full scale. Each partial swells and
// sinks with its own period; the periods share no factor, so the texture does not
// repeat audibly.
constexpr double DRONE_HZ[] = {220.0, 330.0, 330.13, 440.0, 440.19, 660.0, 880.0};
constexpr double DRONE_LEVEL[] = {0.050, 0.060, 0.030, 0.060, 0.030, 0.035, 0.015};
constexpr double DRONE_SWELL_SECONDS[] = {31.0, 43.0, 37.0, 53.0, 47.0, 61.0, 29.0};
// A swell moves a partial between a quarter and all of its level.
constexpr int32_t SWELL_MID = 20480;
constexpr int32_t SWELL_DEPTH = 12288;

// Bowl pitches: A major pentatonic from E4 to E5. The bell uses A4.
constexpr double PITCH_HZ[] = {330.0, 366.667, 440.0, 495.0, 550.0, 660.0};
constexpr int BELL_PITCH = 2;
// A struck bowl: partials near 1 : 2.71 : 5.15. The lower two are pairs a fraction of a
// hertz apart, which gives the slow wobble of a singing bowl.
constexpr double PARTIAL_RATIO[] = {1.0, 2.71, 5.15};
constexpr double PAIR_BEAT_HZ[] = {0.7, 1.1};
// Peak level of each partial, for the bell; a bowl stroke is under half of it.
constexpr double BELL_LEVEL[] = {0.24, 0.09, 0.03};
constexpr double BOWL_SCALE = 0.45;
// Seconds for a partial to fall by 60 dB: bell, then bowl.
constexpr double FALL_SECONDS[2][3] = {{24.0, 12.0, 5.0}, {16.0, 8.0, 3.5}};
constexpr double ATTACK_MS[2] = {24.0, 60.0};
// How a pair shares its partial's level (of 32768). Uneven, so the wobble stays slight.
constexpr int32_t PAIR_SHARE[2][2] = {{26870, 5898}, {26214, 6554}};

constexpr double RING_GAP_SECONDS = 3.4;
constexpr double AMBIENT_FADE_SECONDS = 4.0;
constexpr double FADE_OUT_SECONDS = 2.5;
constexpr uint32_t FIRST_BOWL_SECONDS[2] = {10, 18};
constexpr uint32_t BOWL_GAP_SECONDS[2] = {25, 45};
constexpr uint32_t BOWL_AFTER_BELL_SECONDS = 6;
constexpr uint8_t MAX_RINGS_PENDING = 9;
// A partial below this (-66 dB) is taken as silent.
constexpr int32_t SILENT_LEVEL = FULL >> 11;

// Above half scale the output bends towards 88 % and never reaches it.
constexpr int32_t LIMIT_KNEE = 16384;
constexpr int32_t LIMIT_SPAN = 28800 - LIMIT_KNEE;

inline int32_t limit(const int32_t value) {
  const int32_t size = value < 0 ? -value : value;
  if (size <= LIMIT_KNEE) return value;
  const int32_t over = size - LIMIT_KNEE;
  const auto bent = LIMIT_KNEE + static_cast<int32_t>(int64_t{LIMIT_SPAN} * over / (over + LIMIT_SPAN));
  return value < 0 ? -bent : bent;
}

inline int32_t scale(const int32_t value, const int32_t factor) {
  return static_cast<int32_t>((int64_t{value} * factor) >> 15);
}

}  // namespace

CalmSound::CalmSound(const uint32_t sampleRate, const uint32_t seed)
    : rate_(std::clamp<uint32_t>(sampleRate, 8000, 48000)), rng_(seed ? seed : 1) {
  const double rate = rate_;
  // A partial too close to half the sample rate is left out.
  const auto stepOf = [rate](const double hz) {
    return hz < rate * 0.45 ? static_cast<uint32_t>(hz * 4294967296.0 / rate + 0.5) : 0u;
  };
  const double updates = rate / BLOCK;
  updatesPerSecond_ = static_cast<uint32_t>(updates + 0.5);

  for (int i = 0; i < DRONE_COUNT; ++i) {
    osc_[i].step = stepOf(DRONE_HZ[i]);
    osc_[i].phase = random();
    droneLevel_[i] = osc_[i].step ? static_cast<int32_t>(DRONE_LEVEL[i] * FULL) : 0;
    swellStep_[i] = static_cast<uint32_t>(4294967296.0 / (DRONE_SWELL_SECONDS[i] * updates) + 0.5);
    swellPhase_[i] = random();
  }
  for (int pitch = 0; pitch < PITCH_COUNT; ++pitch) {
    const double hz = PITCH_HZ[pitch];
    pitchStep_[pitch][0] = stepOf(hz);
    pitchStep_[pitch][1] = stepOf(hz + PAIR_BEAT_HZ[0]);
    pitchStep_[pitch][2] = stepOf(hz * PARTIAL_RATIO[1]);
    pitchStep_[pitch][3] = stepOf(hz * PARTIAL_RATIO[1] + PAIR_BEAT_HZ[1]);
    pitchStep_[pitch][4] = stepOf(hz * PARTIAL_RATIO[2]);
  }
  for (int kind = 0; kind < 2; ++kind) {
    attack_[kind] = static_cast<uint16_t>(std::max(1.0, ATTACK_MS[kind] * updates / 1000.0));
    for (int partial = 0; partial < BOWL_PARTIALS; ++partial) {
      const double perUpdate = std::pow(10.0, -3.0 / (FALL_SECONDS[kind][partial] * updates));
      decay_[kind][partial] = static_cast<uint32_t>(perUpdate * 4294967296.0);
    }
  }
  ringGap_ = static_cast<uint32_t>(RING_GAP_SECONDS * updates);
  ambientStep_ = std::max<int32_t>(1, static_cast<int32_t>(UNITY / (AMBIENT_FADE_SECONDS * updates)));
  masterStep_ = std::max<int32_t>(1, static_cast<int32_t>(FULL / (FADE_OUT_SECONDS * updates)));
}

uint32_t CalmSound::random() {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return rng_;
}

uint32_t CalmSound::randomBetween(const uint32_t low, const uint32_t high) {
  return low + static_cast<uint32_t>((uint64_t{random()} * (high - low + 1)) >> 32);
}

void CalmSound::setAmbient(const bool on) {
  if (fading_) {
    ambientAfterFade_ = on;
    return;
  }
  if (on == ambientOn_) return;
  ambientOn_ = on;
  if (on) {
    silent_ = false;
    ambientWait_ = randomBetween(FIRST_BOWL_SECONDS[0] * updatesPerSecond_, FIRST_BOWL_SECONDS[1] * updatesPerSecond_);
  }
}

void CalmSound::strikeBell(const uint8_t rings) {
  if (rings == 0) return;
  uint8_t& pending = fading_ ? ringsAfterFade_ : ringsPending_;
  pending = static_cast<uint8_t>(std::min<int>(pending + rings, MAX_RINGS_PENDING));
  silent_ = false;
}

void CalmSound::fadeOut() {
  if (silent_) return;  // nothing sounds or waits
  fading_ = true;
  ambientAfterFade_ = false;
  ringsAfterFade_ = 0;
}

// Moves gain to target over the next BLOCK samples.
void CalmSound::aim(int32_t& gain, int32_t& ramp, const int32_t target) {
  ramp = (target - gain) / BLOCK;
  if (ramp == 0) gain = target;
}

void CalmSound::strike(const bool ambient, const int pitch) {
  // A free bowl, else the one that has died away the most.
  int chosen = 0;
  for (int i = 0; i < BOWL_COUNT; ++i) {
    if (!bowls_[i].active) {
      chosen = i;
      break;
    }
    if (bowls_[i].level[0] < bowls_[chosen].level[0]) chosen = i;
  }
  Bowl& bowl = bowls_[chosen];
  Osc* oscs = osc_ + DRONE_COUNT + chosen * BOWL_OSCS;
  for (int i = 0; i < BOWL_OSCS; ++i) {
    oscs[i].step = pitchStep_[pitch][i];
    if (!bowl.active) oscs[i].phase = 0;
  }
  // Bowl strokes vary a little in strength.
  const int32_t strength =
      ambient ? scale(static_cast<int32_t>(BOWL_SCALE * UNITY), static_cast<int32_t>(randomBetween(24576, UNITY)))
              : UNITY;
  for (int partial = 0; partial < BOWL_PARTIALS; ++partial) {
    bowl.level[partial] = scale(static_cast<int32_t>(BELL_LEVEL[partial] * FULL), strength);
  }
  bowl.active = true;
  bowl.ambient = ambient;
  bowl.age = 0;
}

// The fade has reached silence: back to the start, then on with what was asked for since.
void CalmSound::finishFade() {
  for (Osc& osc : osc_) osc.gain = osc.ramp = 0;
  for (Bowl& bowl : bowls_) bowl = Bowl{};
  master_ = masterTarget_ = FULL;
  masterRamp_ = 0;
  ambient_ = 0;
  ambientOn_ = false;
  ringsPending_ = 0;
  ringWait_ = 0;
  fading_ = false;
  silent_ = true;
  setAmbient(ambientAfterFade_);
  strikeBell(ringsAfterFade_);
}

// Runs every BLOCK samples: timing, fades, and the level each oscillator moves to next.
void CalmSound::control() {
  if (fading_) {
    if (master_ == 0) {
      finishFade();
    } else {
      masterTarget_ = std::max<int32_t>(0, masterTarget_ - masterStep_);
      aim(master_, masterRamp_, masterTarget_);
    }
  }

  ambient_ =
      ambientOn_ ? std::min<int32_t>(UNITY, ambient_ + ambientStep_) : std::max<int32_t>(0, ambient_ - ambientStep_);
  // Squared, so the fade sounds even.
  const int32_t ambientGain = scale(ambient_, ambient_);

  if (ringsPending_ > 0 && ringWait_ == 0) {
    strike(false, BELL_PITCH);
    --ringsPending_;
    ringWait_ = ringGap_;
  } else if (ringWait_ > 0) {
    --ringWait_;
  }
  if (ambientOn_) {
    if (ambientWait_ > 0) --ambientWait_;
    if (ambientWait_ == 0) {
      if (ringsPending_ > 0 || ringWait_ > 0) {
        // Leave the bell alone.
        ambientWait_ = BOWL_AFTER_BELL_SECONDS * updatesPerSecond_;
      } else {
        int pitch = static_cast<int>(randomBetween(0, PITCH_COUNT - 2));
        if (pitch >= lastPitch_) ++pitch;  // never the same pitch twice in a row
        lastPitch_ = static_cast<uint8_t>(pitch);
        strike(true, pitch);
        ambientWait_ = randomBetween(BOWL_GAP_SECONDS[0] * updatesPerSecond_, BOWL_GAP_SECONDS[1] * updatesPerSecond_);
      }
    }
  }

  bool sounding = ambientOn_ || ambient_ > 0 || ringsPending_ > 0;
  for (int i = 0; i < DRONE_COUNT; ++i) {
    swellPhase_[i] += swellStep_[i];
    const int32_t swell = SWELL_MID + ((SWELL_DEPTH * sine(swellPhase_[i])) >> 15);
    aim(osc_[i].gain, osc_[i].ramp, scale(scale(droneLevel_[i], swell), ambientGain));
    sounding = sounding || osc_[i].gain != 0;
  }

  for (int b = 0; b < BOWL_COUNT; ++b) {
    Bowl& bowl = bowls_[b];
    if (!bowl.active) continue;
    Osc* oscs = osc_ + DRONE_COUNT + b * BOWL_OSCS;
    const int kind = bowl.ambient ? 1 : 0;
    const uint16_t attack = attack_[kind];
    // The level rises along half a cosine, which starts and ends without a corner.
    int32_t rise = UNITY;
    if (bowl.age < attack && ++bowl.age < attack) {
      const auto halfTurn = static_cast<uint32_t>((uint64_t{bowl.age} << 31) / attack);
      rise = (UNITY - sine(halfTurn + (1u << 30))) >> 1;
    }
    for (int partial = 0; partial < BOWL_PARTIALS; ++partial) {
      bowl.level[partial] =
          static_cast<int32_t>((uint64_t{static_cast<uint32_t>(bowl.level[partial])} * decay_[kind][partial]) >> 32);
    }
    if (bowl.age >= attack && bowl.level[0] < SILENT_LEVEL) {
      for (int32_t& level : bowl.level) level = 0;
    }
    const int32_t gain = bowl.ambient ? scale(rise, ambientGain) : rise;
    const int32_t targets[BOWL_OSCS] = {
        scale(scale(bowl.level[0], PAIR_SHARE[0][0]), gain), scale(scale(bowl.level[0], PAIR_SHARE[0][1]), gain),
        scale(scale(bowl.level[1], PAIR_SHARE[1][0]), gain), scale(scale(bowl.level[1], PAIR_SHARE[1][1]), gain),
        scale(bowl.level[2], gain)};
    bool ringing = false;
    for (int i = 0; i < BOWL_OSCS; ++i) {
      // A partial above the usable range has no step and stays silent.
      aim(oscs[i].gain, oscs[i].ramp, oscs[i].step ? targets[i] : 0);
      ringing = ringing || oscs[i].gain != 0;
    }
    if (!ringing && bowl.age >= attack) bowl.active = false;
    sounding = sounding || bowl.active;
  }
  silent_ = !sounding;
}

void CalmSound::render(int16_t* out, const size_t frames) {
  for (size_t i = 0; i < frames; ++i) {
    if (blockPos_ == 0) control();
    blockPos_ = static_cast<uint8_t>((blockPos_ + 1) & (BLOCK - 1));
    int32_t mix = 0;
    for (Osc& osc : osc_) {
      if ((osc.gain | osc.ramp) == 0) continue;
      osc.phase += osc.step;
      osc.gain += osc.ramp;
      // Rounded, so the sum carries no offset.
      mix += (sine(osc.phase) * (osc.gain >> 12) + 32768) >> 16;
    }
    master_ += masterRamp_;
    out[i] = static_cast<int16_t>(limit(static_cast<int32_t>((int64_t{mix} * (master_ >> 13) + 16384) >> 15)));
  }
}

}  // namespace meditation
