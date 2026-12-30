// Checks src/model/Tables.h without the research repo: that it is complete and
// physically sensible, and that the reference numbers cover the same notes.
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <string>

#include "../src/model/Tables.h"

static int failures = 0;
static void check(bool ok, int midi, const char* what) {
  if (!ok) { std::printf("FAIL  note %d: %s\n", midi, what); ++failures; }
}

static double impedance(const horn::Bore& b, double hz) {
  const std::complex<double> jw(0, 2 * M_PI * hz);
  std::complex<double> z = 0;
  for (int i = 0; i < b.modeCount; ++i) {
    const auto& m = b.modes[i];
    const std::complex<double> s(m.sRe, m.sIm), c(m.cRe, m.cIm);
    z += c / (jw - s) + std::conj(c) / (jw - std::conj(s));
  }
  return std::abs(z);
}

int main(int argc, char** argv) {
  int expected = horn::kLowestNote;
  for (const auto& b : horn::kBores) {
    check(b.midi == expected++, b.midi, "every semitone, in order");
    check(b.harmonic >= 2 && b.harmonic <= b.modeCount && b.modeCount <= 24, b.midi, "its harmonic is among its resonances");
    check(b.valves >= 0 && b.valves <= 6 && std::abs(b.slide) <= 1.2, b.midi, "playable valves and slide");
    check(b.steepening > 1e-8 && b.steepening < 2e-7, b.midi, "steepening is a few dozen microseconds per kPa");
    for (int i = 0; i < b.modeCount; ++i) {
      check(b.modes[i].sRe < 0, b.midi, "every resonance dies away");
      // Above the played one the fit may use a broad term, out of order, to
      // follow the impedance's background.
      check(i == 0 || i >= b.harmonic || b.modes[i].sIm > b.modes[i - 1].sIm, b.midi, "resonances rise in frequency up to the played one");
    }
    // The note sounds a little above its resonance, never far from it.
    const double cents = 1200 * std::log2(440 * std::exp2((b.midi - 69) / 12.0) / b.resonanceHz);
    check(cents > -60 && cents < 200, b.midi, "the resonance is near the note");
    // The impedance rebuilt from the resonances really peaks there.
    const double top = impedance(b, b.resonanceHz);
    check(top > impedance(b, b.resonanceHz - 6) && top > impedance(b, b.resonanceHz + 6), b.midi, "the impedance peaks at the resonance");
    check(top > 5e6 && top < 1e9, b.midi, "the peak has a horn's height");
  }
  check(expected == horn::kHighestNote + 1, horn::kHighestNote, "the table reaches the top note");

  std::ifstream notes(std::string(argc > 1 ? argv[1] : ".") + "/tests/reference/notes.csv");
  std::string line;
  int rows = 0;
  while (std::getline(notes, line))
    if (!line.empty() && line[0] >= '0' && line[0] <= '9') ++rows;
  check(rows == 3 * (horn::kHighestNote - horn::kLowestNote + 1), 0, "a reference for every note at pp, mf and ff");

  if (!failures) std::printf("OK: %d fingerings, %d reference notes\n", expected - horn::kLowestNote, rows);
  return failures != 0;
}
