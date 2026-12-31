// The filters between the lips and the listener, worked out once per sample rate
// from the responses in Tables.h and shared by every player.
#pragma once

#include <vector>

#include "Hand.h"
#include "Tables.h"

namespace horn {

struct Filter {
  std::vector<float> taps;   // reversed: taps[0] meets the oldest sample
  int size() const { return static_cast<int>(taps.size()); }
};

struct Filters {
  void prepare(double sampleRate);   // allocates

  // The filters for a rate, built the first time it is asked for (tens of ms)
  // and shared by every horn in the process from then on. From any thread, but
  // not the audio thread.
  static const Filters& at(double sampleRate);

  double rate = 0;        // the output's sample rate
  int oversampling = 4;   // the lips and the steepening run this much faster

  Filter fromPressure, fromFlow;   // lips -> outgoing wave, from the fast rate to the output's
  Filter smooth;                   // the wave's top end: nothing is known above 6 kHz
  std::vector<Filter> up;          // back to the fast rate, one phase per fast sample
  Filter down;                     // and to the output's again, after the steepening
  static constexpr int kNotes = kHighestNote - kLowestNote + 1;
  Filter bell[kNotes];             // losses, hand, bell and tone correction, per fingering
  Filter halfBell[kNotes], stoppedBell[kNotes];   // the same with the hand further in (Hand.h)
};

}  // namespace horn
