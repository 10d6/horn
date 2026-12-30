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
    // Four partial sums, so that it can run four samples at a time.
    float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
    int i = 0;
    for (; i + 4 <= n; i += 4) {
      s0 += h[i] * x[i];
      s1 += h[i + 1] * x[i + 1];
      s2 += h[i + 2] * x[i + 2];
      s3 += h[i + 3] * x[i + 3];
    }
    for (; i < n; ++i) s0 += h[i] * x[i];
    return (s0 + s1) + (s2 + s3);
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

  // From silence. midi, the fingering: kLowestNote to kHighestNote. loudness: 0 pp, 1 mf,
  // 2 ff. ratio: how far the pitch is from that note in equal temperament at A = 440.
  void start(int midi, double loudness, double ratio = 1, const Style& style = {}, std::uint32_t seed = 1);
  // The same with the player's settings given, for fitting and tests.
  void start(int midi, const Hold& hold, double ratio = 1, const Style& style = {}, std::uint32_t seed = 1);
  // While it sounds. The change is spread over the next `frames`.
  void set(double loudness, double ratio, int frames);
  // On to another note without the tongue: the lips and the tube both move, over `seconds`.
  void slur(int midi, double loudness, double ratio, double seconds);
  void setUnsteadiness(double wanderCents, double grainCents) { note.setUnsteadiness(wanderCents, grainCents); }
  void stop(double seconds = Note::kDefaultStop) { note.stop(seconds); }
  static constexpr double kMaxBend = 1.26;   // about 4 semitones either way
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
  double wantedHz() const;
  void listen(float x);

  const Filters* filters = nullptr;
  int fingering = 0;                       // what the lips are playing or moving to
  int fingerings[Lips::kTubes] = {};       // and what each tube of theirs is
  double loudness = 0, ratio = 1;   // ratio: the bore's tuning, the drift taken off
  double wanted = 1;                // the pitch asked for, over the fingering's in equal temperament
  bool alive = false;
  int quietFrames = 0;
  float shares[Lips::kTubes] = {1};
  Lips lips;
  Note note;
  Ear ear;
  int tries = 0;
  Steepening steepening;
  History<256> pressure, flow, fast;    // at the fast rate
  History<512> wave;                    // at the output's
  History<16> smoothed;
  History<2048> steep;
};

}  // namespace horn
