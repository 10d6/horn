#include "Horn.h"

#include "Simd.h"

#include <algorithm>
#include <cmath>

namespace horn {

static constexpr float kSilence = 1e-4f;   // Pa: 14 dB SPL
static constexpr double kListenAfterStart = 0.2, kListenAfterSlur = 0.06;   // s
static constexpr int kMaxTries = 8;

void Steepening::process(float* wave, int n) {
  // Each step writes its result two places earlier than it read it, where nothing reads
  // any more, and the next step begins there: the wave walks down the buffer.
  float room[2 * kSteps + kMaxBlock + 2];
  float* x = room + 2 * kSteps;
  std::copy(wave, wave + n, x + 2);
  const F4 steep = F4::all(amount), none = F4::all(0), whole = F4::all(1), falling = F4::all(-amount);
  for (auto& b : before) {
    x[0] = b.older;
    x[1] = b.newer;
    b.older = x[n];
    b.newer = x[n + 1];
    // Each sample takes a little of the next one (a crest: it arrives early) or
    // of the last (a trough: late).
    int i = 0;
    for (; i + 4 <= n; i += 4) {
      const F4 now = F4::load(x + i + 1);
      const F4 early = min(max(steep * now, none), whole), late = min(max(falling * now, none), whole);
      (now + early * (F4::load(x + i + 2) - now) + late * (F4::load(x + i) - now)).store(x + i);
    }
    for (; i < n; ++i) {
      const float now = x[i + 1];
      const float early = std::min(std::max(amount * now, 0.f), 1.f), late = std::min(std::max(-amount * now, 0.f), 1.f);
      x[i] = now + early * (x[i + 2] - now) + late * (x[i] - now);
    }
    x -= 2;
  }
  std::copy(x + 2, x + 2 + n, wave);
}

void Horn::prepare(const Filters& f) {
  filters = &f;
  const double fastRate = f.rate * f.oversampling;
  lips.setRate(fastRate);
  note.setRate(fastRate);
  ear.setRate(f.rate);
  dulling = static_cast<float>(1 - std::exp(-2 * kPi * 500 / f.rate));
  evenly = static_cast<float>(std::sqrt(f.rate / 44100));   // the same noise at every rate
  reset();
}

void Horn::reset() {
  pressure.clear();
  flow.clear();
  fast.clear();
  wave.clear();
  smoothed.clear();
  steep.clear();
  rush.fill(0);
  steepening.clear();
  ear.clear();
  alive = false;
}

// The lowest notes don't sound stopped. There the hand goes no further than half.
static constexpr int kLowestStopped = kLowestNote + 6;
// Once stopped, it has to open this much further before the fingering changes back.
static constexpr double kKeepsStopped = 0.05;
bool Horn::stops(int midi) const {
  return midi >= kLowestStopped && hand > kStops - (stopped[lips.current()] ? kKeepsStopped : 0);
}

// Finger a note on one of the tubes, with the hand where it is.
void Horn::take(int tube, int midi) {
  fingerings[tube] = midi - kLowestNote;
  stopped[tube] = stops(midi);
  follows[tube] = true;
  shape(tube);
  ratios[tube] = ratioOf(tube);
}

// As the hand closes, each resonance slides down towards the one below.
void Horn::shape(int tube) {
  const double x = halves[tube] = stopped[tube] ? 0 : half();
  if (x <= 0) return;
  const Bore &open = kBores[fingerings[tube]], &closer = kHalf[fingerings[tube]];
  Bore& b = between[tube];
  b = open;
  const auto mix = [x](double from, double to) { return from + (to - from) * x; };
  b.resonanceHz = mix(open.resonanceHz, closer.resonanceHz);
  b.steepening = mix(open.steepening, closer.steepening);
  b.modeCount = std::min(open.modeCount, closer.modeCount);
  for (int i = 0; i < b.modeCount; ++i) {
    const Mode &p = open.modes[i], &q = closer.modes[i];
    b.modes[i] = {mix(p.sRe, q.sRe), mix(p.sIm, q.sIm), mix(p.cRe, q.cRe), mix(p.cIm, q.cIm)};
  }
}

const Bore& Horn::bore(int tube) const {
  return stopped[tube] ? kStopped[fingerings[tube]] : halves[tube] > 0 ? between[tube] : kBores[fingerings[tube]];
}

Hold Horn::holdOn(int tube) const {
  Hold h = holdFor(bore(tube), loudness, ratios[tube]);
  if (stopped[tube] && !easing) {   // blown harder, through lips as much further apart: that gives the metallic edge
    const double blow = stoppedBlow(fingerings[tube] + kLowestNote, loudness);
    h.breath *= blow;
    h.opening *= blow;
    h.rest *= blow;
    const double slower = 1 + (kStoppedSwell - 1) * std::clamp(loudness, 0.0, 1.0);
    h.buzz *= kStoppedTongue;
    h.swell *= slower;
    h.buzzCentre *= slower;
  } else if (halves[tube] > 0 && loudness > 1) {
    // Half-stopped, the resonances are weaker, and loud notes from F#3 to B3 fall off them. Tighter lips hold on.
    h.lipHz *= std::exp2(kHalfTighter / 1200 * halves[tube] * std::min(loudness - 1, 1.0) * std::clamp((72 - kLowestNote - fingerings[tube]) / 6.0, 0.0, 1.0));
  }
  return h;
}

// A fingering's tuning for the pitch wanted, less what the note would drift.
double Horn::ratioOf(int tube) const {
  const int i = fingerings[tube], midi = i + kLowestNote;
  const double x = halves[tube];
  double drift = stopped[tube] ? handDriftFor(2, midi, loudness) : driftFor(midi, loudness);
  if (x > 0) {
    const double middle = handDriftFor(0, midi, loudness);
    drift = x < 0.5 ? drift + (middle - drift) * 2 * x : middle + (handDriftFor(1, midi, loudness) - middle) * (2 * x - 1);
  }
  // The hand's own pull on the resonance is made up for with a shorter tube.
  return kBores[i].resonanceHz / bore(tube).resonanceHz * std::exp2((pitch - midi - (drift + pullFor(midi, pitch - midi)) / 100) / 12);
}

static double inReach(double pitch) { return std::clamp(pitch, Horn::kLowestPitch, Horn::kHighestPitch); }
static int nearest(double pitch) { return std::clamp(static_cast<int>(std::lround(pitch)), kLowestNote, kHighestNote); }

void Horn::start(double wanted, double howLoud, const Style& style, std::uint32_t seed, int midi) {
  pitch = inReach(wanted);
  loudness = howLoud;
  const int tube = lips.current();
  stopped[tube] = false;
  take(tube, midi < 0 ? nearest(pitch) : midi);
  begin(holdOn(tube), style, seed);
}

void Horn::start(int midi, const Hold& hold, double ratio, const Style& style, std::uint32_t seed) {
  const int key = std::clamp(midi, kLowestNote, kHighestNote), tube = lips.current();
  hand = 0;
  stopped[tube] = false;
  take(tube, key);
  ratios[tube] = ratio;
  pitch = key + 12 * std::log2(ratio);
  begin(hold, style, seed);
}

void Horn::begin(const Hold& hold, const Style& style, std::uint32_t seed) {
  for (auto& f : follows) f = true;
  drift = 0;
  next = -1;
  easing = false;
  lips.setBore(bore(lips.current()), ratios[lips.current()]);
  note.start(hold, style, seed);
  chance.seed(seed ^ 0x5bd1e995u);
  air = static_cast<float>(style.air);
  lips.rest(note.now());
  for (int t = 0; t < Lips::kTubes; ++t) {
    shares[t] = static_cast<float>(lips.share(t));
    halfShares[t] = static_cast<float>(halves[t]);
  }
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
  easing = false;
  const int samples = static_cast<int>(seconds * filters->rate * filters->oversampling), tube = lips.spareTube();
  const bool wasStopped = stopped[lips.current()];
  for (auto& f : follows) f = false;
  take(tube, nearest(pitch));
  // From a stopped note to an open one the breath has to halve before the bell is open, or it flares and may miss.
  const bool opens = wasStopped && !stopped[tube];
  const int change = opens ? 4 * samples : samples;
  lips.changeBore(bore(tube), ratios[tube], change);
  note.slurTo(holdOn(tube), samples, opens ? 1.5 : 1);
  tries = 0;
  hear(change / (filters->rate * filters->oversampling) + kListenAfterSlur);
}

void Horn::set(double howLoud, double wanted, int frames) {
  wanted = inReach(wanted);
  const double lately = 1 - std::exp(-frames / (0.02 * filters->rate));
  drift += ((wanted - pitch) * filters->rate / frames - drift) * lately;
  const bool moved = wanted != pitch || howLoud != loudness || (!stopped[lips.current()] && halves[lips.current()] != half());
  pitch = wanted;
  loudness = howLoud;
  if (std::abs(pitch - heardPitch) > 0.3) hear(kListenAfterSlur);   // on the move: judge it when it stops
  refinger(frames);
  if (!moved) return;
  for (int t = 0; t < Lips::kTubes; ++t) {
    if (!follows[t] || (lips.share(t) <= 0 && t != next)) continue;
    if (halves[t] != half()) shape(t);
    ratios[t] = ratioOf(t);
    lips.tune(t, bore(t), ratios[t]);
  }
  const int tube = lips.current();
  note.moveTo(holdOn(tube), frames * filters->oversampling);
}

// What the lips' tension does to the pitch now: cents for each of theirs. More on a low stopped note.
double Horn::leanNow() const {
  const int tube = lips.current(), midi = fingerings[tube] + kLowestNote;
  return kLean[fingerings[tube]] * (stopped[tube] ? 1.2 + 1.1 * std::clamp((58 - midi) / 9.0, 0.0, 1.0) : 1);
}
double Horn::pullReach() const { return leanLimit(fingerings[lips.current()] + kLowestNote) * kLean[fingerings[lips.current()]]; }
void Horn::pull(double cents, int frames) {
  const double reach = pullReach();
  setEmbouchure(std::clamp(cents, -reach, reach) / leanNow(), frames);
}

// A tube can be stretched a long way, but the further, the less it sounds like
// the note. Past kStretch the horn goes over to a nearer fingering, unheard. So it does
// when the hand stops the bell or opens it again: a stopped note has a fingering of its own.
void Horn::refinger(int frames) {
  constexpr double kStretch = 3.5;                        // semitones
  constexpr double kReadyFor = 0.05;                           // s
  const bool handMoves = stops(fingerings[lips.current()] + kLowestNote) != stopped[lips.current()];
  const double goOver = std::clamp(1 / (std::abs(drift) + 1e-9), 0.05, handMoves ? 0.06 : 0.1);   // quicker when the pitch moves fast
  if (next >= 0) {
    untilNext -= frames;
    if (untilNext > 0) return;
    // The lips' settings go over with it: each tube's resonance is at its own distance from the note.
    const int samples = static_cast<int>(goOver * filters->rate * filters->oversampling);
    ratios[next] = ratioOf(next);
    lips.tune(next, bore(next), ratios[next]);
    const bool closes = !stopped[lips.current()] && stopped[next];
    lips.goOver(next, samples, closes ? stoppedBlow(fingerings[next] + kLowestNote, loudness) : 1);   // it is about to be blown harder
    note.moveTo(holdOn(next), samples);
    easing = false;
    next = -1;
    return;
  }
  const int tube = lips.current(), key = fingerings[tube] + kLowestNote;
  const bool far = std::abs(pitch - key) > kStretch;
  if (!lips.settled() || (!far && !handMoves)) return;
  // Where the pitch will be when the new tube has taken over.
  const int midi = far ? nearest(pitch + std::clamp(drift * (kReadyFor + goOver / 2), -5.0, 5.0)) : key;
  if (midi == key && !handMoves) return;
  next = lips.spareTube();
  take(next, midi);
  lips.ready(bore(next), ratios[next]);
  // The bell is about to open and let ten times as much out. The player eases off first, or the note would flare.
  if (stopped[tube] && !stopped[next]) {
    easing = true;
    note.moveTo(holdOn(tube), static_cast<int>(kReadyFor * filters->rate * filters->oversampling));
  }
  untilNext = static_cast<int>(kReadyFor * filters->rate);
}

// The rush of air between the lips, as sound in the mouthpiece (Pa): it comes and goes with the
// flow in every cycle, and is dark there; the steepening makes it brighter as the horn gets
// louder. Strength and colour fitted to what lies between the harmonics of the Iowa horn.
float Horn::blow(float flow, float puff) {
  if (air <= 0) return 0;
  constexpr float kStrength = 1.4e9f;
  rush[0] += dulling * (static_cast<float>(chance.uniform() * 2 - 1) - rush[0]);
  rush[1] += dulling * (rush[0] - rush[1]);
  rush[2] += dulling * (rush[1] - rush[2]);
  return kStrength * air * puff * evenly * flow * flow * rush[2];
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
    wave.push(pressure.through(filters->fromPressure) + flow.through(filters->fromFlow) + blow(static_cast<float>(lips.flow), static_cast<float>(note.puff())));
    smoothed.push(wave.through(filters->smooth));
    for (int k = 0; k < over; ++k) block[i * over + k] = smoothed.through(filters->up[static_cast<std::size_t>(k)]);
  }
  // While the tube changes, the way out is some of each too.
  float before[Lips::kTubes], after[Lips::kTubes], halfBefore[Lips::kTubes], halfAfter[Lips::kTubes];
  double travel = 0;
  for (int t = 0; t < Lips::kTubes; ++t) {
    before[t] = shares[t];
    after[t] = shares[t] = static_cast<float>(lips.share(t));
    halfBefore[t] = halfShares[t];
    halfAfter[t] = halfShares[t] = static_cast<float>(halves[t]);
    travel += lips.share(t) * bore(t).steepening;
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
      if (share <= 0) continue;
      const int f = fingerings[t];
      const float closed = halfBefore[t] + (halfAfter[t] - halfBefore[t]) * x;
      if (stopped[t]) out[i] += share * steep.through(filters->stoppedBell[f]);
      else if (closed <= 0) out[i] += share * steep.through(filters->bell[f]);
      else out[i] += share * ((1 - closed) * steep.through(filters->bell[f]) + closed * steep.through(filters->halfBell[f]));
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
