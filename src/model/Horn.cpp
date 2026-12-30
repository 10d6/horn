#include "Horn.h"

#include <algorithm>
#include <cmath>

namespace horn {

static constexpr float kSilence = 1e-4f;   // Pa: 14 dB SPL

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
  alive = false;
}

// The bore's tuning for a pitch wanted, less what the note would drift.
static double inTune(int midi, double loudness, double wanted) {
  return std::clamp(wanted * std::exp2(-driftFor(midi, loudness) / 1200), 1 / Horn::kMaxBend, Horn::kMaxBend);
}

void Horn::start(int midi, double howLoud, double tuning, const Style& style, std::uint32_t seed) {
  const int key = std::clamp(midi, kLowestNote, kHighestNote);
  tuning = inTune(key, howLoud, tuning);
  start(key, holdFor(kBores[key - kLowestNote], howLoud, tuning), tuning, style, seed);
  loudness = howLoud;
}

void Horn::start(int midi, const Hold& hold, double tuning, const Style& style, std::uint32_t seed) {
  fingering = std::clamp(midi, kLowestNote, kHighestNote) - kLowestNote;
  const Bore& bore = kBores[fingering];
  ratio = tuning;
  lips.setBore(bore, ratio);
  steepening.set(bore.steepening, filters->rate * filters->oversampling);
  note.start(hold, style, seed);
  lips.rest(note.now());
  alive = true;
  quietFrames = 0;
}

void Horn::set(double howLoud, double tuning, int frames) {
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
    wave.push(pressure.through(filters->fromPressure) + flow.through(filters->fromFlow));
    smoothed.push(wave.through(filters->smooth));
    for (int k = 0; k < over; ++k) block[i * over + k] = smoothed.through(filters->up[static_cast<std::size_t>(k)]);
  }
  steepening.process(block, frames * over);
  for (int i = 0; i < frames; ++i) {
    for (int k = 0; k < over; ++k) fast.push(block[i * over + k]);
    steep.push(fast.through(filters->down));
    out[i] = steep.through(filters->bell[fingering]);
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
