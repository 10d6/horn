// One horn and its player, from the breath to the pressure 1.5 m from the bell.
//
//   Note -> Lips and bore -> outgoing wave -> steepening -> bell, hand, tone
//           (4x rate)        (1x)            (4x)          (1x)
//
// Loud waves steepen on their way through the tube: crests travel faster than
// troughs. That gives nearly everything above 1 kHz. It happens after the lips,
// outside their feedback loop.
#pragma once

#include <array>

#include "Filters.h"
#include "Lips.h"
#include "Player.h"
#include "Simd.h"

namespace horn {

// The last samples of a signal, always contiguous for a filter to run over.
template <int Size>
class History {
 public:
  void clear() { data.fill(0); at = 0; }
  void push(float x) {
    data[static_cast<std::size_t>(at)] = data[static_cast<std::size_t>(at + Size)] = x;
    at = at + 1 == Size ? 0 : at + 1;
  }
  float through(const Filter& f) const {
    const int n = f.size();
    const float* x = data.data() + at + Size - n;
    const float* h = f.taps.data();
    F4 sum = F4::all(0);
    int i = 0;
    for (; i + 4 <= n; i += 4) sum = sum + F4::load(h + i) * F4::load(x + i);
    float four[4];
    sum.store(four);
    for (; i < n; ++i) four[0] += h[i] * x[i];
    return (four[0] + four[1]) + (four[2] + four[3]);
  }

 private:
  std::array<float, 2 * Size> data{};
  int at = 0;
};

// Crests overtake: y(t) = w(t + steepening * y). Done in many short steps, each
// moving the wave by less than a sample, which stays stable once it breaks.
class Steepening {
 public:
  static constexpr int kSteps = 80;       // one sample of delay each
  static constexpr int kMaxBlock = 128;

  void clear() { before.fill({}); }
  void set(double secondsPerPascal, double rate) { amount = static_cast<float>(secondsPerPascal * rate / kSteps); }
  void process(float* wave, int n);       // n <= kMaxBlock

 private:
  struct Two { float older = 0, newer = 0; };
  std::array<Two, kSteps> before{};
  float amount = 0;
};

class Horn {
 public:
  static constexpr int kMaxFrames = 32;

  // `filters` is shared and must outlive the horn. Call after its prepare().
  void prepare(const Filters& filters);
  void reset();

  // Pitches are in semitones, as MIDI notes with fractions; 69 is 440 Hz. The horn
  // takes the nearest fingering and tunes its tube the rest of the way.
  static constexpr double kLowestPitch = kLowestNote - 3, kHighestPitch = kHighestNote + 3;

  // From silence. loudness: 0 pp, 1 mf, 2 ff. midi: another fingering than the nearest, for tests.
  void start(double pitch, double loudness, const Style& style = {}, std::uint32_t seed = 1, int midi = -1);
  // With the player's settings given, for fitting and tests.
  void start(int midi, const Hold& hold, double ratio = 1, const Style& style = {}, std::uint32_t seed = 1);
  // While it sounds: call it for each block, before render(). The change is spread over the
  // next `frames`. The pitch may go anywhere: far from the fingering, the horn takes another.
  void set(double loudness, double pitch, int frames);
  // On to another note without the tongue: the lips and the tube both move, over `seconds`.
  void slur(double pitch, double loudness, double seconds);
  // The lips tighter or looser by `cents` of their own, with the tube left alone: how a
  // player makes vibrato. pull() of the note's pitch is `cents` of pitch, up to pullReach().
  void setEmbouchure(double cents, int frames) { note.setEmbouchure(cents, frames * filters->oversampling); }
  void pull(double cents, int frames);
  double pullReach() const;
  // The right hand, 0 to 1: from its usual place, closing to half-stopped at kHalfStopped, and past
  // kStops the bell is stopped, with the fingering changed for it. The note keeps its pitch. Taken up
  // by the next start(), slur() or set().
  void setHand(double closed) { hand = std::clamp(closed, 0.0, 1.0); }
  static constexpr double kHalfStopped = 0.6, kStops = 0.75;
  void setUnsteadiness(double wanderCents, double grainCents) { note.setUnsteadiness(wanderCents, grainCents); }
  // The noise of the breath: 0 none, 1 as on the Iowa horn.
  void setAir(double amount) { air = static_cast<float>(amount); }
  void stop(double seconds = Note::kDefaultStop) { note.stop(seconds); }
  bool blowing() const { return note.blowing(); }
  // How often this note has been missed and corrected.
  int corrections() const { return tries; }
  // False once a stopped note has rung out, and before the first.
  bool sounding() const { return alive; }

  // Pressure at 1.5 m, Pa. frames <= kMaxFrames.
  void render(float* out, int frames);

  // From the breath to the output's first sound, in output samples: the filters' delay.
  int latency() const;

 private:
  void begin(const Hold& hold, const Style& style, std::uint32_t seed);
  double leanNow() const;
  double half() const { return std::min(hand / kHalfStopped, 1.0); }
  bool stops(int midi) const;
  void take(int tube, int midi);
  void shape(int tube);
  const Bore& bore(int tube) const;
  Hold holdOn(int tube) const;
  double ratioOf(int tube) const;
  void hear(double after);
  void listen(float x);
  float blow(float flow, float puff);
  void refinger(int frames);

  const Filters* filters = nullptr;
  // Each of the lips' tubes: its fingering (from 0), its tuning, and whether it goes with the
  // pitch (one left behind by a slur doesn't).
  int fingerings[Lips::kTubes] = {};
  double ratios[Lips::kTubes] = {1, 1, 1};
  bool follows[Lips::kTubes] = {true};
  // Its hand: stopped, or somewhere from open (0) to half-stopped (1), and then the bore in between.
  bool stopped[Lips::kTubes] = {};
  double halves[Lips::kTubes] = {};
  Bore between[Lips::kTubes] = {};
  double hand = 0;
  double loudness = 0, pitch = 60;
  double heardPitch = 60;         // where the ear last began to listen
  double drift = 0;               // semitones a second, lately
  int next = -1, untilNext = 0;   // the tube being readied, and frames until it takes over
  bool easing = false;            // off, before the hand opens a stopped bell
  bool alive = false;
  int quietFrames = 0;
  float shares[Lips::kTubes] = {1}, halfShares[Lips::kTubes] = {};
  Lips lips;
  Note note;
  Ear ear;
  int tries = 0;
  Steepening steepening;
  Random chance;
  std::array<float, 3> rush{};          // the breath's noise, through three low-passes
  float air = 0, dulling = 0, evenly = 1;
  History<256> pressure, flow, fast;    // at the fast rate
  History<512> wave;                    // at the output's
  History<16> smoothed;
  History<2048> steep;
};

}  // namespace horn
