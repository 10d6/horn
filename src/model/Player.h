// What the player does: how hard to blow, how far to open and how tight to hold
// the lips for a note at a loudness (Range.h), and how a note is started and
// stopped. The start and the settling follow instrument-research's horn_lip3.py.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "Lips.h"
#include "Range.h"

namespace horn {

// A held note: the settings the lips play it with.
struct Hold {
  double resonanceHz = 100;
  double breath = 0, lipHz = 100, rest = 0, mass = 2, closing = 1e-4, opening = 0;
  double sure = 0;     // how much surer of its pitch the note starts: 1 at ff from C4 up, 0 up to mf or up to A3
  double pull = 0.2;   // cents of pitch for each cent of the lips' tension (kLean)
  // The start: breath swells over `swell` seconds, and a soft buzz of the lips
  // near the pitch comes and goes over `buzzPeriods` of theirs.
  double swell = 0.03, buzz = 0, buzzCentre = 0, buzzPeriods = 8;
  double slurBuzz = 0, slurPeriods = 8;   // the same when it is slurred to
};

// loudness: 0 = pp, 1 = mf, 2 = ff, and anything between. ratio: the bore's tuning (Lips::setBore).
inline Hold holdFor(const Bore& bore, double loudness, double ratio = 1) {
  const double f = bore.resonanceHz * ratio;
  const double x = std::clamp(std::log2(f / kRangeFirstHz) / kRangeOctaves, 0.0, kRangePoints - 1.0);
  const double y = std::clamp(loudness, 0.0, 2.0);
  const int i = std::min(static_cast<int>(x), kRangePoints - 2), j = y < 1 ? 0 : 1;
  // Between four of the table's settings: in pitch, then in loudness. On a log
  // scale, but for the two that say when and how long.
  const double p = x - i, q = y - j, weight[4] = {(1 - p) * (1 - q), p * (1 - q), (1 - p) * q, p * q};
  const Setting* corner[4] = {&kRange[j][i], &kRange[j][i + 1], &kRange[j + 1][i], &kRange[j + 1][i + 1]};
  const auto mix = [&](double Setting::* v) {
    double sum = 0;
    for (int k = 0; k < 4; ++k) sum += weight[k] * std::log(corner[k]->*v);
    return std::exp(sum);
  };
  Hold h;
  h.resonanceHz = f;
  h.breath = mix(&Setting::breath);
  h.opening = mix(&Setting::opening);
  h.lipHz = f * mix(&Setting::tension);
  h.mass = mix(&Setting::mass);
  h.closing = mix(&Setting::closing);
  h.swell = mix(&Setting::swell);
  h.buzz = mix(&Setting::buzz);
  h.buzzCentre = h.swell * mix(&Setting::buzzCentre);
  h.buzzPeriods = mix(&Setting::buzzPeriods);
  h.slurBuzz = mix(&Setting::slurBuzz);
  h.slurPeriods = mix(&Setting::slurPeriods);
  h.pull = kLean[bore.midi - kLowestNote];
  h.sure = std::clamp(loudness - 1, 0.0, 1.0) * std::clamp((bore.midi - 57) / 3.0, 0.0, 1.0);
  // The player holds the opening under pressure: the rest position is whatever gives it.
  h.rest = h.opening - h.breath / (h.mass * std::pow(2 * kPi * h.lipHz, 2));
  return h;
}

// How far off a note would be at this loudness, cents, if the player let it drift.
inline double driftFor(int midi, double loudness) {
  const double y = std::clamp(loudness, 0.0, 2.0) * 2;
  const int j = std::min(static_cast<int>(y), 3);
  const double* row = kDrift[midi - kLowestNote];
  return row[j] + (row[j + 1] - row[j]) * (y - j);
}

// The same with the hand further in: 0 halfway to half-stopped, 1 half-stopped, 2 stopped.
inline double handDriftFor(int place, int midi, double loudness) {
  const double y = 2 * std::clamp(loudness, 0.0, 2.0);
  const int j = std::min(static_cast<int>(y), 3);
  const double* row = kHandDrift[place][midi - kLowestNote];
  return row[j] + (row[j + 1] - row[j]) * (y - j);
}

// Stopped notes are blown this much harder than open ones, and the lips held as much
// further apart: twice at ff. The wave in the mouthpiece then climbs by 35 to 40 MPa/s, as
// measured on a stopped horn (Ebihara & Yoshikawa 2013: about 40). Softer notes need less
// (that is judgement), or they sound like loud ones. The lowest burst as they start if they
// are overblown, so they get none.
inline double stoppedBlow(int midi, double loudness) {
  return std::exp2((0.5 + 0.25 * std::clamp(loudness, 0.0, 2.0)) * std::clamp((midi - 46) / 4.0, 0.0, 1.0));
}
// Their tongue, against an open note's, and how much slower their breath comes from mf up: with the same, they speak
// a third sooner and brighter. Soft ones don't, and would be late with it.
inline constexpr double kStoppedTongue = 0.45;
inline constexpr double kStoppedSwell = 1.8;
inline constexpr double kHalfTighter = 100;   // cents of the lips' frequency, at ff

// How far off it would be with its tube stretched to another pitch, `semitones` away: cents.
inline double pullFor(int midi, double semitones) {
  const double y = (std::clamp(semitones, -4.0, 4.0) + 4) / 2;
  const int j = std::min(static_cast<int>(y), 3);
  const double* row = kPull[midi - kLowestNote];
  return row[j] + (row[j + 1] - row[j]) * (y - j);
}

// How far the lips may tighten or loosen from the note's own tension, in cents of
// theirs. Further, and notes start to break; the highest go first.
inline double leanLimit(int midi) { return midi < 73 ? 200 : 150; }

// Small repeatable random numbers.
class Random {
 public:
  void seed(std::uint32_t s) { state = s * 747796405u + 2891336453u; }
  double uniform() {   // 0 to 1
    state = state * 747796405u + 2891336453u;
    const std::uint32_t w = ((state >> ((state >> 28) + 4)) ^ state) * 277803737u;
    return ((w >> 22) ^ w) * (1.0 / 4294967296.0);
  }
  double normal() { return std::sqrt(-2 * std::log(1 - uniform())) * std::cos(2 * kPi * uniform()); }

 private:
  std::uint32_t state = 1;
};

// Random values of size 1 (rms) at each step, joined smoothly.
class Drift {
 public:
  void start(double hz, double rate, Random& r) {
    step = hz / rate;
    at = 0;
    from = r.normal();
    to = r.normal();
  }
  void setSpeed(double hz, double rate) { step = hz / rate; }
  // The value `samples` on; fewer than a step's worth.
  double skip(int samples, Random& r) {
    const double one = step;
    step *= samples;
    const double v = next(r);
    step = one;
    return v;
  }
  double next(Random& r) {
    const double v = from + (to - from) * at * at * (3 - 2 * at);
    at += step;
    if (at >= 1) {
      at -= 1;
      from = to;
      to = r.normal();
    }
    return v;
  }

 private:
  double step = 0, at = 0, from = 0, to = 0;
};

// A player's vibrato: pitch, and a little loudness with it, not quite regular.
class Vibrato {
 public:
  // `anywhere`: it starts anywhere in its swing, so that no two players swing together.
  void start(double rate, std::uint32_t seed, bool anywhere = false) {
    random.seed(seed);
    time = 0;
    phase = anywhere ? random.uniform() : 0;
    quicker.start(1.3, rate, random);
    wider.start(0.9, rate, random);
  }
  // Moves on by `samples`. depth: cents either way, `reach` at
  // most. It waits `delay` seconds, then grows.
  void advance(int samples, double rate, double depth, double hz, double delay, double reach) {
    time += samples / rate;
    const double q = quicker.skip(samples, random), w = wider.skip(samples, random);
    phase += samples / rate * hz * (1 + 0.04 * q);
    phase -= std::floor(phase);
    const double grown = std::clamp((time - delay) / kGrows, 0.0, 1.0);
    swing = std::min(depth * std::max(0.0, 1 + 0.15 * w), reach) * grown * grown * (3 - 2 * grown) * std::sin(2 * kPi * phase);
  }
  double cents() const { return swing; }

 private:
  static constexpr double kGrows = 0.5;         // s

  Random random;
  Drift quicker, wider;
  double time = 0, phase = 0, swing = 0;
};

// The player's ear: whether the horn sounds the note that was meant. A lip slur
// can catch the harmonic beside it, or two at once, or slip to one a little
// later, and would stay there.
//
// It asks, again and again, how well the sound repeats after two periods of the
// wanted note: at least 0.89 of 1 when it is right (750 random lines), and 0.6
// or less when it isn't. One period is too few to tell close harmonics apart.
class Ear {
 public:
  void setRate(double rate) {
    every = std::max(1, static_cast<int>(std::lround(rate / 44100)));
    listenRate = rate / every;
    clear();
  }
  void clear() {
    heard.fill(0);
    waiting = -1;
  }
  // Judge the next note from `after` seconds on.
  void expect(double hz, double after) {
    period = std::clamp(static_cast<int>(std::lround(2 * listenRate / hz)), 1, kLongest - 1);   // two of them
    waiting = static_cast<int>(after * listenRate) + period;
    window = std::max(3 * period, static_cast<int>(0.04 * listenRate));
    left = window;
    same = all = 0;
  }
  void retune(double hz) { period = std::clamp(static_cast<int>(std::lround(2 * listenRate / hz)), 1, kLongest - 1); }
  // True when what it has just heard isn't the note.
  bool wrong(float x) {
    if (++skipped < every) return false;
    skipped = 0;
    heard[static_cast<std::size_t>(at)] = x;
    const float before = heard[static_cast<std::size_t>((at - period + kLongest) % kLongest)];
    at = (at + 1) % kLongest;
    if (waiting < 0 || waiting-- > 0) return false;
    waiting = 0;   // waited long enough
    same += x * before;
    all += 0.5f * (x * x + before * before);
    if (--left > 0) return false;
    const bool missed = same < kAlike * all;
    same = all = 0;
    left = window;
    return missed;
  }

 private:
  static constexpr int kLongest = 2048;     // samples: two periods of 43 Hz
  static constexpr float kAlike = 0.75f;

  std::array<float, kLongest> heard{};
  double listenRate = 44100;
  float same = 0, all = 0;
  int every = 1, skipped = 0, at = 0, period = 100, waiting = -1, window = 0, left = 0;
};

// How a note is begun and how steadily it is held. The defaults here are a
// machine's: no settling, wander, grain or breath noise, and the research's start.
struct Style {
  double attack = 0.5;    // 0 breathed, 0.5 as the research starts notes, 1 hard
  double settling = 0;    // the slide into pitch: 1 as measured on the Iowa horn, 0 none
  double speed = 1;       // of the settling; 2 = in half the time
  double spread = 0;      // how much the settling differs from note to note, and how far off notes start
  double wander = 0;      // slow unsteadiness and flutter of pitch, about cents rms each; low notes more
  double air = 0;         // the breath's noise: 1 as on the Iowa horn
  double grain = 0;       // difference between one cycle and the next, cents rms
};

// One note in time: the lips' settings at every sample.
class Note {
 public:
  void setRate(double r) { rate = r; dt = 1 / r; }

  void start(const Hold& hold, const Style& style = {}, std::uint32_t seed = 1) {
    h = goal = hold;
    left = leanLeft = 0;
    lean = {};
    time = 0;
    stopping = -1;
    random.seed(seed);
    const double a = std::clamp(style.attack, 0.0, 1.0);
    // Softer: a slower breath and less tongue. Harder: the reverse.
    const double slower = std::pow(a < 0.5 ? kSoftSwell : kHardSwell, std::abs(2 * a - 1));
    swell = hold.swell * slower;
    const double strength = hold.buzz * (a < 0.5 ? kSoftBuzz + (1 - kSoftBuzz) * 2 * a : 1 + (kHardBuzz - 1) * (2 * a - 1));
    const double f = hold.resonanceHz;
    settleFor(f);
    settling = style.settling * std::min(1.0, std::pow(400 / f, 1.5)) * std::clamp(1 + style.spread * random.normal(), 0.0, 1.6);
    speed = style.speed;
    // Nobody buzzes exactly the note to start it: a little off, by chance, and the horn pulls the lips right.
    // Loud, a bad miss or a very flat start would go on beating against the echo from the bell: rough for 0.2 s. Lower
    // notes only brighten sooner for it, and they do that too soon already.
    const double astray = 85 * std::sqrt(std::max(0.0, style.spread)) * std::clamp(random.normal(), hold.sure - 2, 2 - hold.sure);   // cents
    // The tongue lets go with a puff: about 10 dB more air than later, on the Iowa horn.
    burst = 15 * strength / std::max(hold.buzz, 1e-9);
    fading = std::exp(-dt / kPuff);
    // The settling's two curves, carried on from step to step: it begins flat, and is a little sharp up to 0.44 s.
    flat = 1;
    flatBy = 32 * (1 - 0.5 * hold.sure);
    sharp = std::exp(-0.44 / 0.06);
    flatter = std::exp(-dt * speed / 0.055);
    sharper = std::exp(dt * speed / 0.06);
    slow.start(kSlow, rate, random);
    flutter.start(kFlutter, rate, random);
    quick.start(f, rate, random);
    setUnsteadiness(style.wander, style.grain);
    move();
    aim(hold, strength, hold.buzzCentre * slower, hold.buzzPeriods);
    buzzHz *= std::exp2(astray / 1200);
  }

  // The player changes the hold, over the next `samples`, or by the end of a
  // longer change already under way.
  void moveTo(const Hold& hold, int samples) {
    goal = hold;
    left = std::max({samples, left, 1});
  }
  // To another note, without the tongue. The lips keep vibrating towards it: a
  // buzz at the new pitch, just as the change is done. Without it most slurs
  // leave a hole in the sound, and many stick on another harmonic.
  // `firmer`: that much more of it.
  void slurTo(const Hold& hold, int samples, double firmer = 1) {
    left = 0;
    moveTo(hold, samples);
    const double seconds = samples * dt, slower = std::clamp(std::sqrt(seconds / 0.02), 1.0, 1.8);
    aim(hold, hold.slurBuzz * slower * firmer, time + seconds + 0.005, 1.2 * hold.slurPeriods);
    settleFor(hold.resonanceHz);
    quick.setSpeed(hold.resonanceHz, rate);
  }
  // Missed: buzz towards it again, harder each time.
  void correct(double times) { aim(goal, goal.slurBuzz * times, time + 0.01, 1.2 * goal.slurPeriods); }
  void setUnsteadiness(double wanderCents, double grainCents) {
    wander = kWander * wanderCents * restless;
    fluttering = kFlutterCents * wanderCents * restless;
    grain = kGrainGain * grainCents * grainy;
  }

  // The embouchure tighter (above 0) or looser than the note's own, by `cents` of
  // the lips' frequency, reached over the next `samples`. The tube stays as it is.
  // Tighter, less of the lips moves: with the tension alone, the sound would swell
  // and fade by 2 dB for 20 cents of vibrato, and now it is about 1.
  void setEmbouchure(double cents, int samples) {
    leanTo = {std::exp2(cents / 1200), std::exp2(-kLighter * cents / 1200)};
    leanLeft = std::max(samples, 1);
  }

  // The breath falls away over `seconds`, and the lips relax with it. Pressed
  // together as hard as before, they would snap shut on the ringing tube: a
  // burst of noise at the end of every note.
  void stop(double seconds = kDefaultStop) {
    if (stopping >= 0) return;
    stopping = 0;
    stopTime = seconds;
  }
  bool blowing() const { return stopping < stopTime; }

  // The settings now; `advance` moves on by one sample.
  LipState now() const {
    LipState s;
    s.lipHz = h.lipHz * tension * lean.tension;
    s.mass = h.mass * lean.mass / (sway * sway);
    s.closing = h.closing;
    s.breath = h.breath;
    // The breath holds them open by this much. The opening stays as it is.
    const double open = (h.opening - h.rest) / (lean.mass * lean.tension * lean.tension);
    s.rest = h.opening - open;
    if (time < swell) s.breath *= 0.5 - 0.5 * std::cos(kPi * time / swell);
    if (stopping >= 0) {
      const double g = blowing() ? 0.5 + 0.5 * std::cos(kPi * stopping / stopTime) : 0;
      s.breath *= g;
      s.rest = h.opening * (kRelaxed + (1 - kRelaxed) * g) - open * g;
    }
    const double x = time - buzzCentre;
    if (std::abs(x) < buzzLength / 2 && stopping < 0)
      s.push = buzz * (0.5 + 0.5 * std::cos(2 * kPi * x / buzzLength)) * std::cos(2 * kPi * buzzHz * x);
    return s;
  }
  void advance() {
    time += dt;
    if (stopping >= 0) stopping += dt;
    if (left > 0) {
      const double k = 1.0 / left--;
      const auto move = [k](double& a, double b) { a += (b - a) * k; };
      move(h.breath, goal.breath);
      move(h.lipHz, goal.lipHz);
      move(h.rest, goal.rest);
      move(h.mass, goal.mass);
      move(h.closing, goal.closing);
      move(h.opening, goal.opening);
      move(h.pull, goal.pull);
      move(h.resonanceHz, goal.resonanceHz);
    }
    if (leanLeft > 0) {
      const double k = 1.0 / leanLeft--;
      lean.tension += (leanTo.tension - lean.tension) * k;
      lean.mass += (leanTo.mass - lean.mass) * k;
    }
    if (settling != 0) {
      flat *= flatter;
      sharp *= sharper;
      if (sharp > 1e18 && flat < 1e-18) settling = 0;   // over
    }
    if (time > swell / 2 && burst > 0) burst = burst > 0.001 ? burst * fading : 0;
    move();
  }
  // The breath's noise, against what it is later in the note.
  double puff() const { return 1 + burst; }

  static constexpr double kDefaultStop = 0.2;

 private:
  static constexpr double kLighter = 2;                      // less lip in motion as it tightens
  static constexpr double kBuzzSharp = 1.0293022366434921;   // 50 cents above the resonance
  static constexpr double kRelaxed = 0.5;                    // the opening after the breath has stopped
  static constexpr double kPitchPerTension = 0.126;          // cents of pitch per cent of tension, as a note starts
  static constexpr double kPuff = 0.03;                      // s: how fast the rush of air at the start dies down
  static constexpr double kGrainGain = 2;
  // Wander: new values a second, slow and quick, and their sizes. Fitted to 96 Iowa notes.
  static constexpr double kSlow = 5, kFlutter = 14, kWander = 1.3, kFlutterCents = 3.2;
  static constexpr double kSoftSwell = 2.5, kHardSwell = 0.6, kSoftBuzz = 0.3, kHardBuzz = 1.8;

  // A buzz of the lips for a note: swelling and fading over some of their periods, near its pitch.
  void aim(const Hold& to, double strength, double centre, double periods) {
    const double lips = to.lipHz * tension;
    buzzLength = periods / lips;
    buzzCentre = centre;
    buzzHz = to.resonanceHz * kBuzzSharp;
    buzz = 4 / buzzLength * strength * to.opening * 2 * kPi * lips;   // m/s2
  }

  // Measured on 96 Iowa notes: pitch moves alike from C4 up, and more the lower it is.
  void settleFor(double f) {
    restless = std::max(1.0, 200 / f);
    grainy = std::min(1.0, f / 262);
  }

  // e^x. This runs at every step and x is small, so a series does, to 15 digits.
  static double power(double x) {
    if (std::abs(x) > 0.35) return std::exp(x);
    const double x2 = x * x, x4 = x2 * x2;
    return (1 + x) + x2 * (1.0 / 2 + x * (1.0 / 6)) + x4 * ((1.0 / 24 + x * (1.0 / 120)) + x2 * (1.0 / 720 + x * (1.0 / 5040))) +
           x4 * x4 * ((1.0 / 40320 + x * (1.0 / 362880)) + x2 * (1.0 / 3628800 + x * (1.0 / 39916800)));
  }

  // The lips are never still. Settling into pitch, wander and flutter are the player's: as in
  // the vibrato, less of the lips moves as they tighten, or the sound would swell and fade with
  // them. The grain, from one cycle to the next, is only the tension's.
  void move() {
    double cents = wander * slow.next(random) + fluttering * flutter.next(random);
    double own = grain * quick.next(random);
    if (settling != 0) {   // while it is flat the lips are only looser: heavier too, they would speak late
      own -= settling * flatBy * flat / kPitchPerTension;
      cents += settling * 5.5 / (1 + sharp);
    }
    constexpr double kCent = 0.69314718055994530942 / 1200;
    sway = cents == 0 ? 1 : power(cents / h.pull * kCent);
    tension = sway * (own == 0 ? 1 : power(own * kCent));
  }

  double burst = 0, fading = 1, flatBy = 32;
  Hold h, goal;
  Random random;
  Drift slow, flutter, quick;
  int left = 0;
  double rate = 176400, dt = 1.0 / 176400, time = 0, stopping = -1, stopTime = kDefaultStop;
  double swell = 0.03, buzz = 0, buzzCentre = 0, buzzLength = 1, buzzHz = 100;
  double tension = 1, sway = 1, fluttering = 0, settling = 0, speed = 1, wander = 0, grain = 0, restless = 1, grainy = 1;
  double flat = 1, flatter = 1, sharp = 0, sharper = 1;
  struct Lean { double tension = 1, mass = 1; } lean, leanTo;   // the embouchure's share
  int leanLeft = 0;
};

}  // namespace horn
