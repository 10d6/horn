// A horn has no slide. A glissando runs through the natural notes of one tube:
// the lips tighten or loosen, and the note skips from harmonic to harmonic.
//
// This says which note comes when, for a pitch sliding from one key to another.
// Each step is then a slur (Horn::slur).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace horn {

class Glissando {
 public:
  // From one pitch to another, in semitones. A tongued start stays on the first note for a while.
  void start(double from, double to, bool tongued) {
    // The player fingers the last note on the long F side, where the harmonics lie
    // closest, with as few valves as put it in tune.
    int harmonic = 2;
    double fundamental = 0, best = 1e9;
    for (int valves = 0; valves <= 6 && best > kInTune; ++valves) {
      const double open = kOpenF - valves;
      const int n = std::clamp(static_cast<int>(std::lround(std::exp2((to - open) / 12))), 2, kHighest);
      const double off = std::abs(open + 12 * std::log2(n) - to);
      if (off < best) { best = off; harmonic = n; fundamental = to - 12 * std::log2(n); }
    }
    count = 0;
    notes[0] = from;
    const int way = to > from ? 1 : -1;
    for (int n = way > 0 ? 1 : 2 * kHighest; n != harmonic && count < kMost - 2; n += way) {
      const double p = fundamental + 12 * std::log2(n);
      if (way * (p - from) > kApart && way * (to - p) > kApart) notes[static_cast<std::size_t>(++count)] = p;
    }
    notes[static_cast<std::size_t>(++count)] = to;
    at = 0;
    since = 1e9;
    direction = way;
    leave = tongued ? (notes[0] + notes[1]) / 2 : from;
  }

  // `slid`: how far the slide has got, semitones. True when it is time for the next note.
  bool advance(double slid, double seconds) {
    since += seconds;
    // The lips need a few of the note's periods for each: a fast one skips some.
    const double hz = 440 * std::exp2((note() - 69) / 12);
    if (since < 0.02 + 2.5 / hz) return false;
    const int before = at;
    while (at < count && direction * (slid - (at == 0 ? leave : note())) > 1e-3) ++at;
    if (at == before) return false;
    since = 0;
    return true;
  }
  double note() const { return notes[static_cast<std::size_t>(at)]; }
  bool last() const { return at == count; }

 private:
  static constexpr double kOpenF = 29, kInTune = 0.2, kApart = 0.4;   // semitones
  static constexpr int kHighest = 20, kMost = 24;

  std::array<double, kMost> notes{};
  int count = 0, at = 0, direction = 1;
  double since = 0, leave = 0;
};

}  // namespace horn
