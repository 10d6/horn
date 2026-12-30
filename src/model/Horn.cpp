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

// A fingering's tuning for the pitch wanted, less what the note would drift.
static double ratioFor(int midi, double pitch, double loudness) {
  return std::exp2((pitch - midi - (driftFor(midi, loudness) + pullFor(midi, pitch - midi)) / 100) / 12);
}
double Horn::ratioOf(int tube) const { return ratioFor(fingerings[tube] + kLowestNote, pitch, loudness); }

static double inReach(double pitch) { return std::clamp(pitch, Horn::kLowestPitch, Horn::kHighestPitch); }
static int nearest(double pitch) { return std::clamp(static_cast<int>(std::lround(pitch)), kLowestNote, kHighestNote); }

void Horn::start(double wanted, double howLoud, const Style& style, std::uint32_t seed, int midi) {
  pitch = inReach(wanted);
  loudness = howLoud;
  const int key = midi < 0 ? nearest(pitch) : midi, tube = lips.current();
  fingerings[tube] = key - kLowestNote;
  const double ratio = ratioOf(tube), asked = pitch;
  start(key, holdFor(kBores[key - kLowestNote], loudness, ratio), ratio, style, seed);
  pitch = asked;
  hear(kListenAfterStart);
}

void Horn::start(int midi, const Hold& hold, double ratio, const Style& style, std::uint32_t seed) {
  const int key = std::clamp(midi, kLowestNote, kHighestNote), tube = lips.current();
  fingerings[tube] = key - kLowestNote;
  ratios[tube] = ratio;
  for (auto& f : follows) f = true;
  pitch = key + 12 * std::log2(ratio);
  drift = 0;
  next = -1;
  lips.setBore(kBores[fingerings[tube]], ratio);
  note.start(hold, style, seed);
  lips.rest(note.now());
  for (int t = 0; t < Lips::kTubes; ++t) shares[t] = static_cast<float>(lips.share(t));
  alive = true;
  quietFrames = 0;
  tries = 0;
  hear(kListenAfterStart);
}

// Listen for the pitch as it is now, from `after` seconds on.
void Horn::hear(double after) {
  heardPitch = pitch;
  ear.expect(440 * std::exp2((pitch - 69) / 12), after);
}

void Horn::listen(float x) {
  if (!ear.wrong(x) || !note.blowing() || tries >= kMaxTries) return;
  ++tries;
  note.correct(std::min(1 + 0.5 * tries, 2.5));
  hear(kListenAfterSlur);
}

void Horn::slur(double wanted, double howLoud, double seconds) {
  pitch = inReach(wanted);
  loudness = howLoud;
  drift = 0;
  next = -1;
  const int samples = static_cast<int>(seconds * filters->rate * filters->oversampling), midi = nearest(pitch);
  const Bore& bore = kBores[midi - kLowestNote];
  const double ratio = ratioFor(midi, pitch, loudness);
  lips.changeBore(bore, ratio, samples);
  const int tube = lips.current();
  for (auto& f : follows) f = false;
  follows[tube] = true;
  fingerings[tube] = midi - kLowestNote;
  ratios[tube] = ratio;
  note.slurTo(holdFor(bore, loudness, ratio), samples);
  tries = 0;
  hear(seconds + kListenAfterSlur);
}

void Horn::set(double howLoud, double wanted, int frames) {
  wanted = inReach(wanted);
  const double lately = 1 - std::exp(-frames / (0.02 * filters->rate));
  drift += ((wanted - pitch) * filters->rate / frames - drift) * lately;
  const bool moved = wanted != pitch || howLoud != loudness;
  pitch = wanted;
  loudness = howLoud;
  if (std::abs(pitch - heardPitch) > 0.3) hear(kListenAfterSlur);   // on the move: judge it when it stops
  refinger(frames);
  if (!moved) return;
  for (int t = 0; t < Lips::kTubes; ++t) {
    if (!follows[t] || (lips.share(t) <= 0 && t != next)) continue;
    ratios[t] = ratioOf(t);
    lips.tune(t, kBores[fingerings[t]], ratios[t]);
  }
  const int tube = lips.current();
  note.moveTo(holdFor(kBores[fingerings[tube]], loudness, ratios[tube]), frames * filters->oversampling);
}

double Horn::pullReach() const {
  const int i = fingerings[lips.current()];
  return leanLimit(i + kLowestNote) * kLean[i];
}
void Horn::pull(double cents, int frames) {
  const double reach = pullReach();
  setEmbouchure(std::clamp(cents, -reach, reach) / kLean[fingerings[lips.current()]], frames);
}

// A tube can be stretched a long way, but the further, the less it sounds like
// the note. Past kStretch the horn goes over to a nearer fingering, unheard.
void Horn::refinger(int frames) {
  constexpr double kStretch = 3.5;                        // semitones
  constexpr double kReadyFor = 0.05;                           // s
  const double goOver = std::clamp(1 / (std::abs(drift) + 1e-9), 0.05, 0.1);   // quicker when the pitch moves fast
  if (next >= 0) {
    untilNext -= frames;
    if (untilNext > 0) return;
    // The lips' settings go over with it: each tube's resonance is at its own distance from the note.
    const int samples = static_cast<int>(goOver * filters->rate * filters->oversampling);
    ratios[next] = ratioOf(next);
    lips.tune(next, kBores[fingerings[next]], ratios[next]);
    lips.goOver(next, samples);
    note.moveTo(holdFor(kBores[fingerings[next]], loudness, ratios[next]), samples);
    next = -1;
    return;
  }
  if (!lips.settled() || std::abs(pitch - (fingerings[lips.current()] + kLowestNote)) <= kStretch) return;
  // Where the pitch will be when the new tube has taken over.
  const int midi = nearest(pitch + std::clamp(drift * (kReadyFor + goOver / 2), -5.0, 5.0));
  if (midi - kLowestNote == fingerings[lips.current()]) return;
  const Bore& bore = kBores[midi - kLowestNote];
  const double ratio = ratioFor(midi, pitch, loudness);
  next = lips.ready(bore, ratio);
  fingerings[next] = midi - kLowestNote;
  ratios[next] = ratio;
  follows[next] = true;
  untilNext = static_cast<int>(kReadyFor * filters->rate);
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
