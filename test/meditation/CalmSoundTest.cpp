#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "meditation/CalmSound.h"

using meditation::CalmSound;

namespace {

constexpr uint32_t RATE = 16000;  // the rate the device plays at
constexpr double FULL_SCALE = 32768.0;

std::vector<int16_t> render(CalmSound& sound, const double seconds, const uint32_t rate = RATE) {
  std::vector<int16_t> out(static_cast<size_t>(seconds * rate));
  sound.render(out.data(), out.size());
  return out;
}

void append(std::vector<int16_t>& all, const std::vector<int16_t>& more) {
  all.insert(all.end(), more.begin(), more.end());
}

// Level of samples [from, to) in dB below full scale; -200 for silence.
double levelDb(const std::vector<int16_t>& samples, const double fromSeconds, const double toSeconds,
               const uint32_t rate = RATE) {
  const auto from = static_cast<size_t>(fromSeconds * rate);
  const auto to = std::min<size_t>(samples.size(), static_cast<size_t>(toSeconds * rate));
  double sum = 0;
  for (size_t i = from; i < to; ++i) sum += static_cast<double>(samples[i]) * samples[i];
  if (sum == 0 || to <= from) return -200.0;
  return 10.0 * std::log10(sum / static_cast<double>(to - from) / (FULL_SCALE * FULL_SCALE));
}

int peakOf(const std::vector<int16_t>& samples) {
  int peak = 0;
  for (const int16_t sample : samples) peak = std::max<int>(peak, std::abs(static_cast<int>(sample)));
  return peak;
}

bool allZero(const std::vector<int16_t>& samples) {
  return std::all_of(samples.begin(), samples.end(), [](const int16_t sample) { return sample == 0; });
}

// In-place radix-2 FFT; data.size() is a power of two.
void fft(std::vector<std::complex<double>>& data) {
  const size_t n = data.size();
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(data[i], data[j]);
  }
  for (size_t length = 2; length <= n; length <<= 1) {
    const double angle = -2.0 * M_PI / static_cast<double>(length);
    const std::complex<double> step(std::cos(angle), std::sin(angle));
    for (size_t i = 0; i < n; i += length) {
      std::complex<double> w(1.0, 0.0);
      for (size_t k = 0; k < length / 2; ++k) {
        const auto even = data[i + k];
        const auto odd = data[i + k + length / 2] * w;
        data[i + k] = even + odd;
        data[i + k + length / 2] = even - odd;
        w *= step;
      }
    }
  }
}

struct Bands {
  double below180 = 0;
  double from200To2000 = 0;
  double total = 0;
};

// Adds the power of a Hann-windowed block starting at `start` to the bands.
void addSpectrum(const std::vector<int16_t>& samples, const size_t start, Bands& bands) {
  constexpr size_t N = 1 << 15;  // about 2 s; bins are 0.49 Hz apart
  ASSERT_LE(start + N, samples.size());
  std::vector<std::complex<double>> data(N);
  for (size_t i = 0; i < N; ++i) {
    const double window = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i) / (N - 1));
    data[i] = samples[start + i] * window;
  }
  fft(data);
  for (size_t bin = 1; bin < N / 2; ++bin) {
    const double hz = static_cast<double>(bin) * RATE / N;
    const double power = std::norm(data[bin]);
    bands.total += power;
    if (hz < 180.0) bands.below180 += power;
    if (hz >= 200.0 && hz <= 2000.0) bands.from200To2000 += power;
  }
}

// A ten-minute session: start bell, background, a bell every two minutes, end bell.
std::vector<int16_t> renderSession(const uint32_t seed) {
  CalmSound sound(RATE, seed);
  std::vector<int16_t> all;
  all.reserve(RATE * 600);
  sound.strikeBell(1);
  sound.setAmbient(true);
  for (int part = 0; part < 4; ++part) {
    append(all, render(sound, 120));
    sound.strikeBell(1);
  }
  append(all, render(sound, 100));
  sound.strikeBell(3);
  append(all, render(sound, 20));
  return all;
}

}  // namespace

TEST(CalmSound, SameSeedGivesTheSameSound) {
  CalmSound a(RATE, 42);
  CalmSound b(RATE, 42);
  CalmSound other(RATE, 43);
  for (CalmSound* sound : {&a, &b, &other}) {
    sound->setAmbient(true);
    sound->strikeBell(1);
  }
  const auto first = render(a, 60);
  EXPECT_EQ(first, render(b, 60));
  EXPECT_NE(first, render(other, 60));
}

TEST(CalmSound, BlockSizeDoesNotChangeTheSound) {
  CalmSound whole(RATE, 7);
  CalmSound pieces(RATE, 7);
  for (CalmSound* sound : {&whole, &pieces}) {
    sound->setAmbient(true);
    sound->strikeBell(3);
  }
  const auto expected = render(whole, 40);
  std::vector<int16_t> actual(expected.size());
  const size_t sizes[] = {1, 7, 31, 32, 33, 127, 128, 255, 1000, 4099};
  size_t done = 0;
  for (size_t turn = 0; done < actual.size(); ++turn) {
    const size_t count = std::min<size_t>(sizes[turn % std::size(sizes)], actual.size() - done);
    pieces.render(actual.data() + done, count);
    done += count;
  }
  EXPECT_EQ(expected, actual);
}

TEST(CalmSound, StaysBelowFullScaleWithNoOffset) {
  for (const uint32_t seed : {1u, 2u, 3u}) {
    const auto session = renderSession(seed);
    ASSERT_EQ(session.size(), size_t{RATE} * 600);
    EXPECT_LT(peakOf(session), static_cast<int>(0.9 * 32767)) << "seed " << seed;
    double sum = 0;
    for (const int16_t sample : session) sum += sample;
    EXPECT_LT(std::abs(sum / static_cast<double>(session.size())), 1.0) << "seed " << seed;
  }
}

TEST(CalmSound, ManyBellsAtOnceDoNotClip) {
  CalmSound sound(RATE, 5);
  sound.setAmbient(true);
  std::vector<int16_t> all;
  for (int i = 0; i < 20; ++i) {
    sound.strikeBell(9);
    append(all, render(sound, 12));
  }
  EXPECT_LT(peakOf(all), static_cast<int>(0.9 * 32767));
  // Louder than a single bell, so the limiter was at work.
  EXPECT_GT(peakOf(all), static_cast<int>(0.45 * 32767));
}

TEST(CalmSound, BackgroundStaysInAQuietBand) {
  for (const uint32_t seed : {1u, 9u}) {
    CalmSound sound(RATE, seed);
    sound.setAmbient(true);
    const auto samples = render(sound, 300);
    // Before the fade-in ends it is quieter still.
    EXPECT_LT(levelDb(samples, 0, 0.5), -45.0);
    for (int second = 10; second + 5 <= 300; second += 5) {
      const double level = levelDb(samples, second, second + 5);
      EXPECT_GT(level, -36.0) << "seed " << seed << " at " << second << " s";
      EXPECT_LT(level, -18.0) << "seed " << seed << " at " << second << " s";
    }
  }
}

TEST(CalmSound, BellRisesSoftlyThenDiesAway) {
  CalmSound sound(RATE, 1);
  sound.strikeBell(1);
  EXPECT_FALSE(sound.finished());
  const auto samples = render(sound, 60);
  // No click: the first two milliseconds move in small steps.
  for (size_t i = 1; i < RATE / 500; ++i) EXPECT_LT(std::abs(samples[i] - samples[i - 1]), 300) << i;
  EXPECT_GT(levelDb(samples, 0, 0.5), -22.0);
  EXPECT_GT(levelDb(samples, 0, 2), levelDb(samples, 4, 6) + 6.0);
  EXPECT_GT(levelDb(samples, 4, 6), levelDb(samples, 10, 12) + 6.0);
  EXPECT_EQ(levelDb(samples, 50, 60), -200.0);
  EXPECT_TRUE(sound.finished());
}

TEST(CalmSound, BellIsLouderThanTheBackground) {
  CalmSound sound(RATE, 4);
  sound.setAmbient(true);
  auto samples = render(sound, 30);
  const double before = levelDb(samples, 25, 30);
  sound.strikeBell(1);
  const auto withBell = render(sound, 60);
  EXPECT_GT(levelDb(withBell, 0, 0.5), before + 4.0);
  // A minute on, the level is the background's again.
  EXPECT_LT(levelDb(withBell, 55, 60), -18.0);
}

TEST(CalmSound, FadeOutEndsInSilence) {
  CalmSound sound(RATE, 11);
  sound.setAmbient(true);
  sound.strikeBell(3);
  const auto playing = render(sound, 10);
  EXPECT_GT(levelDb(playing, 8, 10), -40.0);
  sound.fadeOut();
  EXPECT_FALSE(sound.finished());
  const auto fade = render(sound, 3);
  // The level falls all the way through the fade.
  EXPECT_GT(levelDb(fade, 0, 0.5), levelDb(fade, 1.5, 2.0) + 6.0);
  EXPECT_TRUE(sound.finished());
  EXPECT_TRUE(allZero(render(sound, 2)));
  // A fade with nothing to fade does not hold up the next bell.
  sound.fadeOut();
  EXPECT_TRUE(sound.finished());
  sound.strikeBell(1);
  EXPECT_FALSE(sound.finished());
  EXPECT_GT(levelDb(render(sound, 1), 0, 0.5), -22.0);
}

TEST(CalmSound, RequestsDuringAFadeStartAfterIt) {
  CalmSound sound(RATE, 6);
  sound.setAmbient(true);
  sound.strikeBell(1);
  render(sound, 10);
  sound.strikeBell(3);  // still waiting when the fade starts: dropped
  sound.fadeOut();
  sound.strikeBell(1);
  sound.setAmbient(true);
  EXPECT_FALSE(sound.finished());
  const auto samples = render(sound, 62);
  // The fade runs to its end first...
  EXPECT_GT(levelDb(samples, 0, 0.4), levelDb(samples, 2.0, 2.45) + 12.0);
  // ...then one bell rings, not four...
  EXPECT_GT(levelDb(samples, 2.6, 3.1), -22.0);
  EXPECT_GT(levelDb(samples, 2.6, 3.1), levelDb(samples, 6.6, 7.1) + 3.0);
  // ...and the background comes back.
  EXPECT_FALSE(sound.finished());
  EXPECT_GT(levelDb(samples, 50, 60), -36.0);
  EXPECT_LT(levelDb(samples, 50, 60), -18.0);

  // A second fade drops what was asked for during the first.
  sound.fadeOut();
  sound.strikeBell(2);
  sound.fadeOut();
  render(sound, 3);
  EXPECT_TRUE(sound.finished());
  EXPECT_TRUE(allZero(render(sound, 5)));
}

TEST(CalmSound, FinishedOnceBackgroundIsOffAndBellsHaveRungOut) {
  CalmSound sound(RATE, 3);
  EXPECT_TRUE(sound.finished());
  EXPECT_TRUE(allZero(render(sound, 1)));
  sound.setAmbient(true);
  EXPECT_FALSE(sound.finished());
  render(sound, 20);
  // The end of a session: three bells while the background fades.
  sound.strikeBell(3);
  sound.setAmbient(false);
  int seconds = 0;
  while (!sound.finished() && seconds < 120) {
    render(sound, 1);
    ++seconds;
  }
  EXPECT_GT(seconds, 8);  // the third bell sounds about 7 s in
  EXPECT_LT(seconds, 45);
  EXPECT_TRUE(allZero(render(sound, 2)));
  // It can start again.
  sound.strikeBell(1);
  EXPECT_FALSE(sound.finished());
  EXPECT_GT(levelDb(render(sound, 1), 0, 0.5), -22.0);
}

TEST(CalmSound, EnergyLiesBetween200And2000Hz) {
  const auto session = renderSession(1);
  Bands bands;
  // Blocks across the session: bell strokes at 0, 120 and 580 s, background between.
  for (const double second : {0.0, 3.0, 30.0, 61.0, 95.0, 120.0, 200.0, 333.0, 480.0, 580.0, 584.0, 590.0}) {
    addSpectrum(session, static_cast<size_t>(second * RATE), bands);
  }
  ASSERT_GT(bands.total, 0.0);
  EXPECT_GT(bands.from200To2000 / bands.total, 0.95);
  EXPECT_LT(bands.below180 / bands.total, 0.005);
}

TEST(CalmSound, WorksAtOtherSampleRates) {
  for (const uint32_t rate : {8000u, 22050u, 48000u}) {
    CalmSound sound(rate, 2);
    EXPECT_EQ(sound.sampleRate(), rate);
    sound.setAmbient(true);
    sound.strikeBell(1);
    const auto samples = render(sound, 30, rate);
    EXPECT_LT(peakOf(samples), static_cast<int>(0.9 * 32767)) << rate;
    EXPECT_GT(levelDb(samples, 0, 0.5, rate), -24.0) << rate;
    EXPECT_GT(levelDb(samples, 20, 30, rate), -36.0) << rate;
    EXPECT_LT(levelDb(samples, 20, 30, rate), -18.0) << rate;
    sound.fadeOut();
    render(sound, 3, rate);
    EXPECT_TRUE(sound.finished()) << rate;
    EXPECT_TRUE(allZero(render(sound, 1, rate))) << rate;
  }
  // Out-of-range rates are brought into range.
  EXPECT_EQ(CalmSound(100).sampleRate(), 8000u);
  EXPECT_EQ(CalmSound(1000000).sampleRate(), 48000u);
}
