#include "Horn.h"

#include <algorithm>
#include <cmath>

namespace horn {

static constexpr float kSilence = 1e-4f;   // Pa: 14 dB SPL
static constexpr double kListenAfterStart = 0.2, kListenAfterSlur = 0.06;   // s
static constexpr int kMaxTries = 8;

void Steepening::process(float* wave, int n) {
  float in[kMaxBlock + 2], out[kMaxBlock];
  std::copy(wave, wave + n, in + 2);
  for (auto& b : before) {
    in[0] = b.older;
    in[1] = b.newer;
    b.older = in[n];
    b.newer = in[n + 1];
    // Each sample takes a little of the next one (a crest: it arrives early) or
    // of the last (a trough: late).
    for (int i = 0; i < n; ++i) {
      const float x = in[i + 1];
      const float early = std::min(std::max(amount * x, 0.f), 1.f), late = std::min(std::max(-amount * x, 0.f), 1.f);
      out[i] = x + early * (in[i + 2] - x) + late * (in[i] - x);
    }
    std::copy(out, out + n, in + 2);
  }
  std::copy(in + 2, in + 2 + n, wave);
}

void Horn::prepare(const Filters& f) {
  filters = &f;
  const double fastRate = f.rate * f.oversampling;
  lips.setRate(fastRate);
  note.setRate(fastRate);
  ear.setRate(f.rate);
  reset();
}

void Horn::reset() {
  pressure.clear();
  flow.clear();
  fast.clear();
  wave.clear();
  smoothed.clear();
  steep.clear();
  steepening.clear();
  ear.clear();
  alive = false;
}

static double inReach(double ratio) { return std::clamp(ratio, 1 / Horn::kMaxBend, Horn::kMaxBend); }

// The bore's tuning for a pitch wanted, less what the note would drift.
static double inTune(int midi, double loudness, double wanted) {
  return inReach(wanted * std::exp2(-driftFor(midi, loudness) / 1200));
}

void Horn::start(int midi, double howLoud, double tuning, const Style& style, std::uint32_t seed) {
  const int key = std::clamp(midi, kLowestNote, kHighestNote);
  const double asked = inReach(tuning);
  tuning = inTune(key, howLoud, tuning);
  start(key, holdFor(kBores[key - kLowestNote], howLoud, tuning), tuning, style, seed);
  loudness = howLoud;
  wanted = asked;
  ear.retune(wantedHz());
}

void Horn::start(int midi, const Hold& hold, double tuning, const Style& style, std::uint32_t seed) {
  fingering = std::clamp(midi, kLowestNote, kHighestNote) - kLowestNote;
  const Bore& bore = kBores[fingering];
  ratio = tuning;
  lips.setBore(bore, ratio);
  fingerings[lips.current()] = fingering;
  note.start(hold, style, seed);
  lips.rest(note.now());
  for (int t = 0; t < Lips::kTubes; ++t) shares[t] = static_cast<float>(lips.share(t));
  alive = true;
  quietFrames = 0;
  wanted = tuning;
  tries = 0;
  ear.expect(wantedHz(), kListenAfterStart);
}

double Horn::wantedHz() const { return 440 * std::exp2((fingering + kLowestNote - 69) / 12.0) * wanted; }

void Horn::listen(float x) {
  if (!ear.wrong(x) || !note.blowing() || tries >= kMaxTries) return;
  ++tries;
  note.correct(std::min(1 + 0.5 * tries, 2.5));
  ear.expect(wantedHz(), kListenAfterSlur);
}

void Horn::slur(int midi, double howLoud, double tuning, double seconds) {
  fingering = std::clamp(midi, kLowestNote, kHighestNote) - kLowestNote;
  const Bore& bore = kBores[fingering];
  loudness = howLoud;
  wanted = inReach(tuning);
  ratio = inTune(fingering + kLowestNote, howLoud, tuning);
  const int samples = static_cast<int>(seconds * filters->rate * filters->oversampling);
  lips.changeBore(bore, ratio, samples);
  fingerings[lips.current()] = fingering;
  note.slurTo(holdFor(bore, loudness, ratio), samples);
  tries = 0;
  ear.expect(wantedHz(), seconds + kListenAfterSlur);
}

void Horn::set(double howLoud, double tuning, int frames) {
  tuning = inReach(tuning);
  if (tuning != wanted) {
    wanted = tuning;
    ear.retune(wantedHz());
  }
  tuning = inTune(fingering + kLowestNote, howLoud, tuning);
  if (howLoud == loudness && tuning == ratio) return;
  const Bore& bore = kBores[fingering];
  if (tuning != ratio) lips.setBore(bore, tuning);
  loudness = howLoud;
  ratio = tuning;
  note.moveTo(holdFor(bore, loudness, ratio), frames * filters->oversampling);
}

void Horn::render(float* out, int frames) {
  const int over = filters->oversampling;
  float block[kMaxFrames * 4];
  for (int i = 0; i < frames; ++i) {
    for (int k = 0; k < over; ++k) {
      lips.step(note.now());
      note.advance();
      pressure.push(static_cast<float>(lips.pressure));
      flow.push(static_cast<float>(lips.flow));
    }
    listen(static_cast<float>(lips.pressure));
    wave.push(pressure.through(filters->fromPressure) + flow.through(filters->fromFlow));
    smoothed.push(wave.through(filters->smooth));
    for (int k = 0; k < over; ++k) block[i * over + k] = smoothed.through(filters->up[static_cast<std::size_t>(k)]);
  }
  // While the tube changes, the way out is some of each too.
  float before[Lips::kTubes], after[Lips::kTubes];
  double travel = 0;
  for (int t = 0; t < Lips::kTubes; ++t) {
    before[t] = shares[t];
    after[t] = shares[t] = static_cast<float>(lips.share(t));
    travel += lips.share(t) * kBores[fingerings[t]].steepening;
  }
  steepening.set(travel, filters->rate * over);
  steepening.process(block, frames * over);
  for (int i = 0; i < frames; ++i) {
    for (int k = 0; k < over; ++k) fast.push(block[i * over + k]);
    steep.push(fast.through(filters->down));
    const float x = (i + 1.f) / frames;
    out[i] = 0;
    for (int t = 0; t < Lips::kTubes; ++t) {
      const float share = before[t] + (after[t] - before[t]) * x;
      if (share > 0) out[i] += share * steep.through(filters->bell[fingerings[t]]);
    }
  }
  // Rung out: the breath has stopped and nothing has come for longer than the filters' delay.
  float peak = 0;
  for (int i = 0; i < frames; ++i) peak = std::max(peak, std::abs(out[i]));
  quietFrames = !note.blowing() && peak < kSilence ? quietFrames + frames : 0;
  if (quietFrames > 0.02 * filters->rate) alive = false;
}

int Horn::latency() const {
  const double over = filters->oversampling;
  const double fastTaps = (filters->fromPressure.size() - 1) / 2.0 + (filters->down.size() - 1) / 2.0 + Steepening::kSteps +
                          (over > 1 ? filters->up[0].size() * over / 2 : 0);
  const double bellBefore = std::lround(0.7e-3 * filters->rate);
  return static_cast<int>(std::lround(fastTaps / over + (filters->smooth.size() - 1) / 2.0 + bellBefore));
}

}  // namespace horn
