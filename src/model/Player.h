// What the player does: how hard to blow, how far to open and how tight to hold
// the lips for a note at a loudness, and how a note is started and stopped.
// instrument-research: horn_low.py's settings() and start(), horn_lip3.py's
// play() and note().
#pragma once

#include <algorithm>
#include <cmath>

#include "Lips.h"

namespace horn {

// A held note: the settings the lips play it with.
struct Hold {
  double resonanceHz = 100;
  double breath = 0, lipHz = 100, rest = 0, mass = 2, closing = 1e-4, opening = 0;
  // The start: breath swells over `swell` seconds, and a soft buzz of the lips
  // near the pitch comes and goes over `buzzPeriods` of theirs.
  double swell = 0.03, buzz = 0, buzzCentre = 0, buzzPeriods = 8;
};

// loudness: 0 = pp, 1 = mf, 2 = ff, and anything between.
inline Hold holdFor(const Bore& bore, double loudness) {
  const double x = std::clamp(loudness, 0.0, 2.0);
  const int i = x < 1 ? 0 : 1;
  const double t = x - i;
  const auto lin = [t](double a, double b) { return a + (b - a) * t; };
  const auto geo = [t](double a, double b) { return a * std::pow(b / a, t); };
  const double f = bore.resonanceHz;
  Hold h;
  h.resonanceHz = f;
  double untensioned;
  if (bore.midi <= kLastLowNote) {
    const LowRule &a = kLow[i], &b = kLow[i + 1];
    const double r = f / 131;
    h.breath = geo(a.breath, b.breath) * std::pow(r, lin(a.breathPower, b.breathPower));
    h.opening = geo(a.opening, b.opening) * std::pow(r, -lin(a.openingPower, b.openingPower));
    h.mass = geo(a.mass, b.mass) * std::pow(r, -lin(a.massPower, b.massPower));
    h.closing = geo(a.closing, b.closing) * std::pow(r, -lin(a.closingPower, b.closingPower));
    h.lipHz = std::max((0.87 * f - 36) * std::exp2(lin(a.tensionCents, b.tensionCents) / 1200),
                       f * lin(a.lowestTension, b.lowestTension));
    untensioned = h.lipHz;
    h.swell = 0.030;
    h.buzz = 8 * std::pow(131 / f, 0.7);
    h.buzzCentre = 1.4 * h.swell;
    h.buzzPeriods = 7 * h.lipHz / f;
  } else {
    const HighRule &a = kHigh[i], &b = kHigh[i + 1];
    const double r = f / 400;
    h.breath = geo(a.breath, b.breath) * std::pow(r, lin(a.breathPower, b.breathPower)) * f;
    h.opening = geo(a.opening, b.opening) * std::pow(r, -lin(a.openingPower, b.openingPower));
    h.mass = 2;
    h.closing = 8e-5 * 200 / f;
    untensioned = 0.996 * f - 66.9;
    h.lipHz = untensioned * std::exp2(lin(a.tensionCents, b.tensionCents) / 1200);
    h.swell = 0.032;
    h.buzz = 2;
    h.buzzCentre = 1.2 * h.swell;
    h.buzzPeriods = 8;
  }
  // The player holds the opening under pressure: the rest position is whatever gives it.
  h.rest = h.opening - h.breath / (h.mass * std::pow(2 * kPi * untensioned, 2));
  return h;
}

// One note in time: the lips' settings at every sample.
class Note {
 public:
  void setRate(double rate) { dt = 1 / rate; }

  void start(const Hold& hold) {
    h = hold;
    time = 0;
    stopping = -1;
  }
  // The breath stops, over `seconds`.
  void stop(double seconds = 0.07) {
    if (stopping >= 0) return;
    stopping = 0;
    stopTime = seconds;
  }
  bool blowing() const { return stopping < stopTime; }

  // The settings now; `advance` moves on by one sample.
  LipState now() const {
    LipState s;
    s.lipHz = h.lipHz;
    s.rest = h.rest;
    s.mass = h.mass;
    s.closing = h.closing;
    s.breath = h.breath;
    if (time < h.swell) s.breath *= 0.5 - 0.5 * std::cos(kPi * time / h.swell);
    if (stopping >= 0) s.breath *= blowing() ? 0.5 + 0.5 * std::cos(kPi * stopping / stopTime) : 0;
    const double length = h.buzzPeriods / h.lipHz, x = time - h.buzzCentre;
    if (std::abs(x) < length / 2)
      s.push = (0.5 + 0.5 * std::cos(2 * kPi * x / length)) * std::cos(2 * kPi * h.resonanceHz * kBuzzSharp * x) *
               4 / length * h.buzz * h.opening * 2 * kPi * h.lipHz;
    return s;
  }
  void advance() {
    time += dt;
    if (stopping >= 0) stopping += dt;
  }

 private:
  static constexpr double kBuzzSharp = 1.0293022366434921;   // 50 cents above the resonance

  Hold h;
  double dt = 1.0 / 176400, time = 0, stopping = -1, stopTime = 0.07;
};

}  // namespace horn
