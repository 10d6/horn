// The research model's two sets of settings, below and above C4. The horn itself
// uses Range.h; these play the notes in tests/reference/notes.csv and
// traces.csv, to hold the lips, bore, steepening and bell to the research.
#pragma once

#include "../src/model/Player.h"

inline horn::Hold researchHold(const horn::Bore& bore, double loudness) {
  using namespace horn;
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
