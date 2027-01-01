// The C++ horn, first against the research model it was ported from, played with
// the research's settings (research_rules.h, tests/reference/notes.csv, traces.csv):
//
//   lips     the oscillation, sample for sample, for six notes
//   notes    all 129: pitch, level, harmonics, how fast they speak, how they stop,
//            at 44.1 kHz, and some at 48 and 96 kHz
//
// then as it plays now:
//
//   range    every note at five loudnesses: in tune, near the real horn's level and
//            brightness (targets.csv), and no step from one note to the next
//   blocks   the output doesn't depend on how it is asked for
//   slurs    up and down by up to an octave: they arrive, without a hole or a bump
//   bends    slides of up to an octave, through changes of fingering: in tune, unbroken
//   glides   from key to key through the natural notes between: in tune at the end, unbroken
//   vibrato  made by the lips: as deep as asked, and the loudness swings little
//   hand     half-stopped and stopped: in tune, darker or brighter as they should be; closing and
//            opening the bell while a note sounds, and slurs between, without a flare
//   mics     bright in front of the bell and dark behind it, as measured; the farther one later; no
//            clicks while they move
//   steady   soft notes hold their level with settling, wander and grain at their defaults
//   alive    a held note's pitch flutters, and air rushes between its harmonics, as much as on the
//            real horn; the same at every sample rate, and gone when the note is
//   ear      it can tell the wanted note from the harmonics beside it
//   playing  attacks, loudness and pitch moved while a note sounds, chance, clean endings
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../src/model/Glissando.h"
#include "../src/model/Horn.h"
#include "../src/model/Mics.h"
#include "research_rules.h"

using horn::kPi;

static int failures = 0;
template <class... A>
static void fail(const char* format, A... a) {
  std::printf("FAIL  ");
  std::printf(format, a...);
  std::printf("\n");
  ++failures;
}

static int loudnessOf(const std::string& s) { return s == "pp" ? 0 : s == "mf" ? 1 : 2; }

static std::vector<std::vector<std::string>> readCsv(const std::string& path) {
  std::ifstream f(path);
  if (!f) fail("can't read %s", path.c_str());
  std::vector<std::vector<std::string>> rows;
  for (std::string line; std::getline(f, line);) {
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> row;
    std::stringstream s(line);
    for (std::string cell; std::getline(s, cell, ',');) row.push_back(cell);
    rows.push_back(row);
  }
  return rows;
}

static void lips(const std::string& reference) {
  const auto rows = readCsv(reference + "/traces.csv");
  if (rows.size() < 2) return;
  constexpr int kLeadIn = 7056;   // the research renders 40 ms of silence first
  double worst = 0;
  for (std::size_t c = 1; c < rows[0].size(); c += 2) {
    int midi = 0;
    char loud[8] = {};
    std::sscanf(rows[0][c].c_str(), "p_%d_%7s", &midi, loud);
    const auto& bore = horn::kBores[midi - horn::kLowestNote];
    horn::Lips l;
    horn::Note n;
    l.setRate(176400);
    n.setRate(176400);
    l.setBore(bore);
    n.start(researchHold(bore, loudnessOf(loud)));
    l.rest(n.now());
    double error = 0, signal = 0;
    int at = 0;
    for (std::size_t r = 1; r < rows.size(); ++r) {
      const int sample = std::stoi(rows[r][0]) - kLeadIn;
      if (sample < 0) continue;
      for (; at <= sample; ++at) { l.step(n.now()); n.advance(); }
      const double ref = std::stod(rows[r][c]);
      error += (l.pressure - ref) * (l.pressure - ref);
      signal += ref * ref;
    }
    worst = std::max(worst, std::sqrt(error / signal));
    if (!(error < 1e-10 * signal)) fail("lips: note %d %s differs from the research model by %.2g of its size", midi, loud, std::sqrt(error / signal));
  }
  std::printf("lips    %zu notes, worst difference %.1g of the signal\n", (rows[0].size() - 1) / 2, worst);
}

struct Sound {
  std::vector<float> x;   // from the breath on, the filters' delay taken out
  double rate = 0;
};

static Sound play(const horn::Filters& f, int midi, double loudness, double seconds, double stopAt = 1e9, int blockSize = horn::Horn::kMaxFrames,
                  bool research = false) {
  static auto h = std::make_unique<horn::Horn>();
  h->prepare(f);
  if (research) h->start(midi, researchHold(horn::kBores[midi - horn::kLowestNote], loudness));
  else h->start(midi, loudness);
  Sound s;
  s.rate = f.rate;
  const int total = static_cast<int>(seconds * f.rate) + h->latency(), stop = stopAt < seconds ? static_cast<int>(stopAt * f.rate) : total;
  float block[horn::Horn::kMaxFrames];
  for (int i = 0; i < total;) {
    if (i == stop) h->stop();
    const int n = std::min({blockSize, total - i, i < stop ? stop - i : total});
    h->render(block, n);
    s.x.insert(s.x.end(), block, block + n);
    i += n;
  }
  s.x.erase(s.x.begin(), s.x.begin() + h->latency());
  return s;
}

static double rms(const Sound& s, double from, double to) {
  double e = 0;
  const auto a = static_cast<std::size_t>(from * s.rate), b = std::min(s.x.size(), static_cast<std::size_t>(to * s.rate));
  for (auto i = a; i < b; ++i) e += double(s.x[i]) * s.x[i];
  return std::sqrt(e / static_cast<double>(b - a));
}

// The complex size of one frequency over a stretch, Hann window.
static std::complex<double> partial(const Sound& s, double hz, double from, double length) {
  const auto a = static_cast<std::size_t>(from * s.rate), n = static_cast<std::size_t>(length * s.rate);
  const auto turn = std::polar(1.0, -2 * kPi * hz / s.rate);
  std::complex<double> e = 1, sum = 0;
  for (std::size_t i = 0; i < n; ++i) {
    sum += double(s.x[a + i]) * (0.5 - 0.5 * std::cos(2 * kPi * double(i) / double(n))) * e;
    e *= turn;
  }
  return sum * 4.0 / double(n);
}

struct Limits { double cents, level, harmonics; };
struct Worst { double cents = 0, level = 0, harmonics = 0, slowest = 0, tail = -200; };

static void compare(const horn::Filters& filters, const std::vector<std::vector<std::string>>& rows, int every, Limits limit) {
  Worst w;
  int count = 0;
  for (std::size_t r = 1; r < rows.size(); r += static_cast<std::size_t>(every)) {
    const auto& row = rows[r];
    const int midi = std::stoi(row[0]);
    const char* loud = row[1].c_str();
    const double refHz = std::stod(row[2]), refLevel = std::stod(row[3]);
    const Sound s = play(filters, midi, loudnessOf(row[1]), 1.25, 0.95, horn::Horn::kMaxFrames, true);
    ++count;
    if (!std::all_of(s.x.begin(), s.x.end(), [](float x) { return std::isfinite(x); })) { fail("note %d %s: not finite", midi, loud); continue; }

    const double level = 20 * std::log10(rms(s, 0.61, 0.91) / 2e-5) - refLevel;
    w.level = std::max(w.level, std::abs(level));
    if (std::abs(level) > limit.level) fail("note %d %s: level %+.2f dB from the reference", midi, loud, level);

    // Harmonics that matter: within 40 dB of the strongest.
    double got[16], top = 0, sum = 0, n = 0;
    int strongest = 1;
    for (int k = 0; k < 16; ++k) {
      got[k] = std::abs(partial(s, refHz * (k + 1), 0.61, 0.3));
      if (got[k] > top) { top = got[k]; strongest = k + 1; }
    }
    for (int k = 0; k < 16; ++k) {
      const double ref = std::stod(row[static_cast<std::size_t>(7 + k)]);
      if (ref < -40) continue;
      const double d = 20 * std::log10(got[k] / top) - ref;
      sum += d * d;
      ++n;
    }
    const double harmonics = std::sqrt(sum / n);
    w.harmonics = std::max(w.harmonics, harmonics);
    if (harmonics > limit.harmonics) fail("note %d %s: harmonics %.2f dB rms from the reference", midi, loud, harmonics);

    // Pitch: how far the strongest harmonic turns against the reference in 0.1 s.
    const double hz = refHz * strongest;
    const auto a = partial(s, hz, 0.61, 0.2), b = partial(s, hz, 0.71, 0.2);
    const double cents = 1200 * std::log2(1 + std::arg(b * std::conj(a) * std::polar(1.0, -2 * kPi * hz * (std::floor(0.71 * s.rate) - std::floor(0.61 * s.rate)) / s.rate)) / (2 * kPi * 0.1 * hz));
    w.cents = std::max(w.cents, std::abs(cents));
    if (std::abs(cents) > limit.cents) fail("note %d %s: %+.2f cents from the reference", midi, loud, cents);

    // It speaks: half its level about as soon as the reference has made its attack (periods, 3 to 70 %; soft low notes
    // take long). It stops: 40 dB down a quarter of a second after.
    const double steady = rms(s, 0.61, 0.91), window = std::max(0.01, 1.5 / refHz);
    double speaks = 9;
    for (double t = 0; t < 0.5; t += 0.002)
      if (rms(s, t, t + window) > 0.5 * steady) { speaks = t + window / 2; break; }
    w.slowest = std::max(w.slowest, speaks);
    if (speaks > 0.05 + std::max(0.03, std::stod(row[5]) / refHz)) fail("note %d %s: takes %.0f ms to speak", midi, loud, speaks * 1000);
    const double tail = 20 * std::log10(rms(s, 1.2, 1.25) / steady + 1e-12);
    w.tail = std::max(w.tail, tail);
    if (tail > -40) fail("note %d %s: still at %.0f dB, 0.25 s after it was stopped", midi, loud, tail);
  }
  std::printf("%2.0f kHz  %d notes. Worst: %.2f cents, %.2f dB level, %.2f dB rms harmonics, %.0f ms to speak, tail %.0f dB\n", filters.rate / 1000, count, w.cents, w.level, w.harmonics, w.slowest * 1000, w.tail);
}

// How far the strongest of the first three harmonics is from where it should be, cents.
static double centsOff(const Sound& s, double hz, double from) {
  double top = 0, at = 0;
  for (int k = 1; k <= 3; ++k) {
    const double size = std::abs(partial(s, hz * k, from, 0.1));
    if (size > top) { top = size; at = hz * k; }
  }
  const double gap = 0.02;
  const auto a = partial(s, at, from, 0.1), b = partial(s, at, from + gap, 0.1);
  const double steps = std::floor((from + gap) * s.rate) - std::floor(from * s.rate);
  return 1200 * std::log2(1 + std::arg(b * std::conj(a) * std::polar(1.0, -2 * kPi * at * steps / s.rate)) / (2 * kPi * gap * at));
}

// How late a note builds up: its average shortfall over the first 0.35 s from where it passes 5 %, seconds.
static double lateness(const Sound& s, double hz) {
  const double window = std::max(0.01, 1.5 / hz), steady = rms(s, 0.6, 0.85);
  double on = -1, sum = 0;
  for (double t = 0; t < 0.45; t += 0.002) {
    const double e = rms(s, t, t + window) / steady;
    if (on < 0 && e > 0.05) on = t;
    if (on >= 0 && t < on + 0.35) sum += 0.002 * std::max(0.0, 1 - e);
  }
  return sum;
}

static void range(const horn::Filters& f, const std::string& reference) {
  std::map<std::pair<int, int>, std::pair<double, double>> target;   // level dB, centroid Hz
  for (const auto& r : readCsv(reference + "/targets.csv"))
    if (r[0] != "midi") target[{std::stoi(r[0]), loudnessOf(r[1])}] = {std::stod(r[2]), std::stod(r[3])};
  double offPitch = 0, offLevel = 0, offBright = 0, step = 0, jump = 0;
  for (int half = 0; half <= 4; ++half) {
    double lastLevel = 0, lastLate = 0;
    for (int midi = horn::kLowestNote; midi <= horn::kHighestNote; ++midi) {
      const double hz = 440 * std::exp2((midi - 69) / 12.0), loudness = half / 2.0;
      const auto &a = target[{midi, half / 2}], &b = target[{midi, (half + 1) / 2}];
      const double wantLevel = (a.first + b.first) / 2;
      const Sound s = play(f, midi, loudness, 1);
      const double level = 20 * std::log10(rms(s, 0.6, 0.95) / 2e-5) - wantLevel, cents = centsOff(s, hz, 0.8), late = lateness(s, hz);
      offPitch = std::max(offPitch, std::abs(cents));
      if (!(std::abs(cents) < 6)) fail("note %d at loudness %.1f is %.0f cents off", midi, loudness, cents);
      if (half % 2 == 0) {   // the targets are for pp, mf and ff
        double top = 0, sum = 0;
        for (int k = 1; k <= 30 && k * hz < 5500; ++k) {
          const double size = std::abs(partial(s, hz * k, 0.6, 0.35));
          top += size * hz * k;
          sum += size;
        }
        const double bright = top / sum / a.second;
        offLevel = std::max(offLevel, std::abs(level));
        offBright = std::max(offBright, std::abs(bright - 1));
        if (!(std::abs(level) < 2.5)) fail("note %d %s is %+.1f dB from the real horn", midi, half == 0 ? "pp" : half == 2 ? "mf" : "ff", level);
        if (!(std::abs(bright - 1) < 0.15)) fail("note %d %s has %.2f of the real horn's brightness", midi, half == 0 ? "pp" : half == 2 ? "mf" : "ff", bright);
      }
      if (midi > horn::kLowestNote) {
        step = std::max(step, std::abs(level - lastLevel));
        jump = std::max(jump, std::abs(std::log2(late / lastLate)));
        if (!(std::abs(level - lastLevel) < 3.5)) fail("from note %d to %d at loudness %.1f the level steps by %.1f dB", midi - 1, midi, loudness, level - lastLevel);
        if (!(std::abs(std::log2(late / lastLate)) < 1)) fail("from note %d to %d at loudness %.1f the attack goes from %.0f to %.0f ms", midi - 1, midi, loudness, lastLate * 1000, late * 1000);
      }
      lastLevel = level;
      lastLate = late;
    }
  }
  std::printf("range   worst: %.1f cents, %.1f dB and %.0f %% of brightness from the real horn; from note to note %.1f dB, attack times %.2f\n", offPitch, offLevel, offBright * 100, step, std::exp2(jump));
}

static void slurs(const horn::Filters& f) {
  auto h = std::make_unique<horn::Horn>();
  int count = 0;
  double off = 0, hole = 0, bump = 0;
  for (int from = horn::kLowestNote; from <= horn::kHighestNote; from += 2)
    for (int by : {-12, -7, -4, -2, -1, 1, 2, 4, 7, 12})
      for (int loud = 0; loud < 3; ++loud) {
        const int to = from + by;
        if (to < horn::kLowestNote || to > horn::kHighestNote) continue;
        h->prepare(f);
        h->start(from, loud);
        Sound s;
        s.rate = f.rate;
        const int slurAt = static_cast<int>(0.45 * f.rate) / horn::Horn::kMaxFrames;
        float block[horn::Horn::kMaxFrames];
        for (int i = 0; i * horn::Horn::kMaxFrames < 1.0 * f.rate; ++i) {
          if (i == slurAt) h->slur(to, loud, 0.02);
          h->render(block, horn::Horn::kMaxFrames);
          s.x.insert(s.x.end(), block, block + horn::Horn::kMaxFrames);
        }
        ++count;
        const double hz = 440 * std::exp2((to - 69) / 12.0), cents = centsOff(s, hz, 0.86);
        off = std::max(off, std::abs(cents));
        if (!(std::abs(cents) < 30)) fail("slur %d to %d, %s: %.0f cents off", from, to, loud == 0 ? "pp" : loud == 1 ? "mf" : "ff", cents);
        const double w = std::max(0.012, 1.5 * std::exp2((69 - std::min(from, to)) / 12.0) / 440), before = rms(s, 0.38, 0.44), after = rms(s, 0.85, 0.98);
        double least = 1e9, most = 0;
        for (double t = 0.45; t < 0.75; t += 0.004) { const double e = rms(s, t, t + w); least = std::min(least, e); most = std::max(most, e); }
        const double dip = 20 * std::log10(least / std::min(before, after)), over = 20 * std::log10(most / std::max(before, after));
        hole = std::min(hole, dip);
        bump = std::max(bump, over);
        if (dip < -24) fail("slur %d to %d, loudness %d: the sound drops by %.0f dB", from, to, loud, -dip);
        if (over > 9) fail("slur %d to %d, loudness %d: a bump of %.0f dB", from, to, loud, over);
      }
  std::printf("slurs   %d, worst: %.0f cents off, %.0f dB hole, %.0f dB bump\n", count, off, hole, bump);
}

static void bends(const horn::Filters& f) {
  auto h = std::make_unique<horn::Horn>();
  int count = 0;
  double off = 0, hole = 0;
  for (int from = horn::kLowestNote; from <= horn::kHighestNote; from += 3)
    for (int by : {-12, -7, -4, -2, 2, 4, 7, 12})
      for (double over : {0.3, 1.0}) {
        const int to = from + by, loud = count % 3;
        if (to < horn::kLowestNote || to > horn::kHighestNote) continue;
        h->prepare(f);
        h->start(from, loud);
        Sound s;
        s.rate = f.rate;
        float block[horn::Horn::kMaxFrames];
        for (double t = 0; t < over + 0.9; t += horn::Horn::kMaxFrames / f.rate) {
          h->set(loud, from + by * std::clamp((t - 0.4) / over, 0.0, 1.0), horn::Horn::kMaxFrames);
          h->render(block, horn::Horn::kMaxFrames);
          s.x.insert(s.x.end(), block, block + horn::Horn::kMaxFrames);
        }
        ++count;
        const double cents = centsOff(s, 440 * std::exp2((to - 69) / 12.0), over + 0.75);
        off = std::max(off, std::abs(cents));
        if (!(std::abs(cents) < 25)) fail("bend from %d by %d in %.1f s ends %.0f cents off", from, by, over, cents);
        if (over < 1) continue;   // fast wide ones may thin out on the way
        const double w = std::max(0.015, 2.5 * std::exp2((69 - std::min(from, to)) / 12.0) / 440), before = rms(s, 0.3, 0.4), after = rms(s, over + 0.6, over + 0.85);
        double least = 0;
        for (double t = 0.4; t < over + 0.5; t += 0.01) {
          const double x = std::clamp((t + w / 2 - 0.4) / over, 0.0, 1.0);
          least = std::min(least, 20 * std::log10(rms(s, t, t + w) / (std::pow(before, 1 - x) * std::pow(after, x))));
        }
        hole = std::min(hole, least);
        if (least < -9) fail("bend from %d by %d in %.1f s: the sound drops by %.0f dB on the way", from, by, over, -least);
      }
  std::printf("bends   %d, worst: %.0f cents off, %.0f dB hole\n", count, off, hole);
}

// (Built with -DEVERY=1 it tries every pair of notes up to two octaves apart.)
#ifndef EVERY
#define EVERY 0
#endif
static void glides(const horn::Filters& f) {
  auto h = std::make_unique<horn::Horn>();
  int count = 0, notes = 0;
  double off = 0, hole = 0, bump = 0;
  for (int from = horn::kLowestNote; from <= horn::kHighestNote; from += EVERY ? 1 : 3)
    for (int by = EVERY ? -24 : -19; by <= (EVERY ? 24 : 19); by += EVERY ? 1 : 6)
      for (double over : {0.1, 0.3, 1.0})
        for (int loud = EVERY ? 0 : count % 3, first = loud; loud < (EVERY ? 3 : first + 1); ++loud) {
          const int to = from + by;
          if (by == 0 || to < horn::kLowestNote || to > horn::kHighestNote) continue;
          h->prepare(f);
          h->start(from, loud);
          horn::Glissando g;
          g.start(from, to, false);
          Sound s;
          s.rate = f.rate;
          float block[horn::Horn::kMaxFrames];
          const double dt = horn::Horn::kMaxFrames / f.rate;
          for (double t = 0; t < over + 1; t += dt) {
            if (g.advance(from + by * std::clamp((t - 0.45) / over, 0.0, 1.0), dt)) h->slur(g.note(), loud, 0.02), ++notes;
            else h->set(loud, g.note(), horn::Horn::kMaxFrames);
            h->render(block, horn::Horn::kMaxFrames);
            s.x.insert(s.x.end(), block, block + horn::Horn::kMaxFrames);
          }
          ++count;
          const double cents = centsOff(s, 440 * std::exp2((to - 69) / 12.0), over + 0.85);
          off = std::max(off, std::abs(cents));
          if (!(std::abs(cents) < 30)) fail("glide from %d by %d in %.1f s at loudness %d ends %.0f cents off", from, by, over, loud, cents);
          const double w = std::max(0.015, 2.5 * std::exp2((69 - std::min(from, to)) / 12.0) / 440), before = rms(s, 0.38, 0.44), after = rms(s, over + 0.8, over + 0.98);
          double least = 1e9, most = 0;
          for (double t = 0.45; t < over + 0.7; t += 0.005) { const double e = rms(s, t, t + w); least = std::min(least, e); most = std::max(most, e); }
          const double dip = 20 * std::log10(least / std::min(before, after)), up = 20 * std::log10(most / std::max(before, after));
          hole = std::min(hole, dip);
          bump = std::max(bump, up);
          if (dip < -24) fail("glide from %d by %d in %.1f s at loudness %d: the sound drops by %.0f dB", from, by, over, loud, -dip);
          if (up > 10) fail("glide from %d by %d in %.1f s at loudness %d: a bump of %.0f dB", from, by, over, loud, up);
        }
  std::printf("glides  %d (%d steps), worst: %.0f cents off, %.0f dB hole, %.0f dB bump\n", count, notes, off, hole, bump);
}

// How far something swings at `hz`, each way.
static double swingOf(const std::vector<double>& x, double dt, double hz) {
  std::complex<double> sum = 0;
  double mean = 0;
  for (double v : x) mean += v / static_cast<double>(x.size());
  for (std::size_t i = 0; i < x.size(); ++i) sum += (x[i] - mean) * std::polar(1.0, -2 * horn::kPi * hz * static_cast<double>(i) * dt);
  return 2 * std::abs(sum) / static_cast<double>(x.size());
}

static void vibratos(const horn::Filters& f) {
  auto h = std::make_unique<horn::Horn>();
  double least = 1e9, most = 0, loudest = 0;
  for (int midi = horn::kLowestNote; midi <= horn::kHighestNote; ++midi)
    for (int loud = 0; loud < 3; ++loud) {
      h->prepare(f);
      h->start(midi, loud);
      Sound s;
      s.rate = f.rate;
      float block[horn::Horn::kMaxFrames];
      for (double t = 0; t < 1.7; t += horn::Horn::kMaxFrames / f.rate) {
        h->pull(20 * std::sin(2 * horn::kPi * 5 * t), horn::Horn::kMaxFrames);
        h->render(block, horn::Horn::kMaxFrames);
        s.x.insert(s.x.end(), block, block + horn::Horn::kMaxFrames);
      }
      // A second of it: its pitch by the phase of the first harmonic, and its level, every 5 ms.
      const double hz = 440 * std::exp2((midi - 69) / 12.0), w = 4 / hz, dt = 0.005;
      std::vector<double> cents, level;
      double was = 0;
      for (int i = 0; i <= 200; ++i) {
        const double t = 0.55 + i * dt;
        std::complex<double> sum = 0;
        const int a = static_cast<int>(t * f.rate), n = static_cast<int>(w * f.rate);
        for (int k = 0; k < n; ++k) sum += static_cast<double>(s.x[static_cast<std::size_t>(a + k)]) * (1 - std::cos(2 * horn::kPi * k / n)) * std::polar(1.0, -2 * horn::kPi * hz * (a + k) / f.rate);
        const double phase = std::arg(sum), turned = std::remainder(phase - was, 2 * horn::kPi);
        if (i > 0) {
          cents.push_back(1200 / std::log(2.0) * turned / (2 * horn::kPi * dt * hz));
          level.push_back(20 * std::log10(rms(s, t, t + w)));
        }
        was = phase;
      }
      const double c = swingOf(cents, dt, 5), l = swingOf(level, dt, 5);
      least = std::min(least, c);
      most = std::max(most, c);
      loudest = std::max(loudest, l);
      if (c < 12 || c > 28) fail("vibrato on %d at loudness %d: %.0f cents for 20", midi, loud, c);
      if (l > 4.5) fail("vibrato on %d at loudness %d: the level swings by %.1f dB", midi, loud, l);
    }
  std::printf("vibrato 20 cents asked: %.0f to %.0f, level %.1f dB at most\n", least, most, loudest);
}

static void hands(const horn::Filters& f) {
  auto h = std::make_unique<horn::Horn>();
  float block[horn::Horn::kMaxFrames];
  const auto run = [&](Sound& s, double loud, double pitch, double until) {
    while (static_cast<double>(s.x.size()) < until * f.rate) {
      h->set(loud, pitch, horn::Horn::kMaxFrames);
      h->render(block, horn::Horn::kMaxFrames);
      s.x.insert(s.x.end(), block, block + horn::Horn::kMaxFrames);
    }
  };
  // How much of the energy lies between two frequencies, dB.
  const auto share = [&](const Sound& s, double hz, double lo, double hi) {
    double in = 0, all = 0;
    const int a = static_cast<int>(0.6 * f.rate), n = static_cast<int>(std::lround(0.3 * hz) / hz * f.rate);
    for (int k = 1; k * hz < 12000; ++k) {
      std::complex<double> sum = 0;
      for (int i = 0; i < n; ++i) sum += static_cast<double>(s.x[static_cast<std::size_t>(a + i)]) * (1 - std::cos(2 * horn::kPi * i / n)) * std::polar(1.0, -2 * horn::kPi * k * hz * i / f.rate);
      all += std::norm(sum);
      if (k * hz >= lo && k * hz < hi) in += std::norm(sum);
    }
    return 10 * std::log10(in / all + 1e-12);
  };
  double off = 0, flare = 0, hole = 0;
  int count = 0;
  for (int midi = horn::kLowestNote; midi <= horn::kHighestNote; ++midi)
    for (int loud = 0; loud < 3; ++loud) {
      const double hz = 440 * std::exp2((midi - 69) / 12.0);
      Sound s[3];
      for (int k = 0; k < 3; ++k) {
        h->prepare(f);
        h->setHand(k == 0 ? 0 : k == 1 ? 0.6 : 1);
        h->start(midi, loud);
        s[k].rate = f.rate;
        run(s[k], loud, midi, 1);
        const double cents = centsOff(s[k], hz, 0.86);
        off = std::max(off, std::abs(cents));
        if (!(std::abs(cents) < 12)) fail("hand %d on %d at loudness %d: %.0f cents off", k, midi, loud, cents);
      }
      if (midi < 53) continue;
      // Measured on a stopped horn (Meyer, in Ebihara & Yoshikawa 2013): a peak around 3 kHz.
      if (loud == 2 && share(s[2], hz, 2600, 3600) < share(s[2], hz, 2000, 2600) - 1.5) fail("stopped %d: no peak at 3 kHz%s", midi, "");
      if (loud > 0 && share(s[2], hz, 2600, 6000) < share(s[0], hz, 2600, 6000) + 6) fail("stopped %d at loudness %d: not brighter than open", midi, loud);
      // (Fainter than -40 dB isn't heard.)
      if (share(s[1], hz, 2600, 6000) > std::max(share(s[0], hz, 2600, 6000) + 3, -40.0)) fail("half-stopped %d at loudness %d: brighter than open", midi, loud);
    }
  for (int midi = 41; midi <= horn::kHighestNote; midi += 3)
    for (int loud = 0; loud < 3; ++loud)
      for (int by : {0, -5, 2})
        for (int way = 0; way < 2; ++way) {   // to stopped, to open
          const int to = midi + by;
          if (to < 41 || to > horn::kHighestNote || to > 75) continue;
          h->prepare(f);
          h->setHand(way);
          h->start(midi, loud);
          Sound s;
          s.rate = f.rate;
          run(s, loud, midi, 0.5);
          h->setHand(1 - way);
          if (by) h->slur(to, loud, 0.02);
          run(s, loud, to, 1.4);
          ++count;
          const double cents = centsOff(s, 440 * std::exp2((to - 69) / 12.0), 1.25);
          if (!(std::abs(cents) < 30)) fail("hand to %d on %d by %d: %.0f cents off", 1 - way, midi, by, cents);
          const double w = std::max(0.015, 2.5 * std::exp2((69 - std::min(midi, to)) / 12.0) / 440), before = rms(s, 0.38, 0.48), after = rms(s, 1.2, 1.38);
          double least = 1e9, most = 0;
          for (double t = 0.49; t < 1; t += 0.005) { const double e = rms(s, t, t + w); least = std::min(least, e); most = std::max(most, e); }
          const double dip = 20 * std::log10(least / std::min(before, after)), up = 20 * std::log10(most / std::max(before, after));
          hole = std::min(hole, dip);
          flare = std::max(flare, up);
          if (dip < -24) fail("hand to %d on %d by %d: the sound drops by %.0f dB", 1 - way, midi, by, -dip);
          if (up > 11) fail("hand to %d on %d by %d: a flare of %.0f dB", 1 - way, midi, by, up);
        }
  // Stopped notes start as gently as open ones: no sooner, and without a burst of highs. Nor late: PR 13's soft
  // ones took up to 0.2 s.
  double burst = -99, latest = 0;
  for (int midi = 41; midi <= horn::kHighestNote; midi += 2)
    for (int loud = 0; loud < 3; ++loud) {
      h->prepare(f);
      h->setHand(1);
      h->start(midi, loud);
      Sound s;
      s.rate = f.rate;
      run(s, loud, midi, 0.8);
      Sound highs = s;
      for (int pass = 0; pass < 3; ++pass)
        for (std::size_t i = highs.x.size() - 1; i > 0; --i) highs.x[i] -= 0.9f * highs.x[i - 1];
      const double w = std::max(0.012, 2 * std::exp2((69 - midi) / 12.0) / 440), steady = rms(highs, 0.55, 0.75), level = rms(s, 0.55, 0.75);
      double most = 0;
      for (double t = 0.01; t < 0.4; t += 0.005) most = std::max(most, rms(highs, t, t + w));
      const double up = 20 * std::log10(most / steady);
      burst = std::max(burst, up);
      if (up > 12) fail("stopped %d at loudness %d starts with a burst of highs, %.0f dB", midi, loud, up);
      if (rms(s, 0.01, 0.01 + w) > 0.7 * level) fail("stopped %d at loudness %d starts at once%s", midi, loud, "");
      double speaks = 0.01;
      while (speaks < 0.5 && rms(s, speaks, speaks + w) < 0.7 * level) speaks += 0.002;
      if (midi >= 54) latest = std::max(latest, speaks);
      if (midi >= 54 && speaks > 0.15) fail("stopped %d at loudness %d speaks after %.2f s", midi, loud, speaks);
    }
  std::printf("stopped notes start with at most %.0f dB more highs than they keep, and speak within %.0f ms\n", burst, 1000 * latest);
  std::printf("hand    worst: %.0f cents off; %d moves: %.0f dB hole, %.0f dB flare\n", off, count, hole, flare);
}

static void mics(double rate) {
  horn::Mics m;
  // The level of a tone, dB, at a place. Left and right.
  const auto level = [&](const horn::Mics::Place& p, double hz) {
    m.prepare(rate);
    m.place(p);
    const int n = static_cast<int>(rate / 4);
    std::vector<float> in(static_cast<std::size_t>(n)), l(in.size()), r(in.size());
    for (int i = 0; i < n; ++i) in[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(2 * horn::kPi * hz * i / rate));
    m.process(in.data(), l.data(), r.data(), n);
    double a = 0, b = 0;
    for (std::size_t i = l.size() / 2; i < l.size(); ++i) { a += l[i] * l[i]; b += r[i] * r[i]; }
    return std::pair(10 * std::log10(a / (n / 4.0)), 10 * std::log10(b / (n / 4.0)));
  };
  horn::Mics::Place bell{horn::Mics::kBellAngle, horn::Mics::kBellHeight, 1.5, 0}, back = bell;
  back.angle = 0;
  // Meyer's directivity index for a horn, at 500, 1000 and 3000 Hz.
  const double hz[] = {500, 1000, 3000}, index[] = {4.5, 7.5, 13.6};
  double off = 0;
  for (int k = 0; k < 3; ++k) {
    const double got = level(bell, hz[k]).first;
    off = std::max(off, std::abs(got - index[k]));
    if (std::abs(got - index[k]) > 2) fail("mics: %.1f dB on the bell's axis at %.0f Hz, not %.1f", got, hz[k], index[k]);
  }
  const double turned = level(bell, 1700).first - level(back, 1700).first;
  if (turned < 15 || turned > 28) fail("mics: %.0f dB between bell and front at 1.7 kHz%s", turned, "");
  const auto nearFar = level({-90, 0, 0.5, 1}, 200);
  if (std::abs(level({-90, 0, 3, 0}, 200).first - level({-90, 0, 1.5, 0}, 200).first + 6) > 0.5) fail("mics: not 6 dB less at twice the distance%s", "");
  if (!std::isfinite(nearFar.first) || !std::isfinite(nearFar.second)) fail("mics: broken close up%s", "");
  // Moved about quickly while a low tone sounds: nothing up high.
  m.prepare(rate);
  double highs = 0, all = 0;
  float before[4] = {};
  for (int b = 0; b < static_cast<int>(rate / 32); ++b) {
    const double t = b * 32 / rate;
    m.place({180 * std::sin(9 * t), 30 + 50 * std::sin(7 * t), 0.3 + 4 * (1 + std::sin(11 * t)), 1});
    float in[32], l[32], r[32];
    for (int i = 0; i < 32; ++i) in[i] = static_cast<float>(std::sin(2 * horn::kPi * 150 * (b * 32 + i) / rate));
    m.process(in, l, r, 32);
    for (int i = 0; i < 32; ++i) {
      const float x = l[i], d = x - 4 * before[0] + 6 * before[1] - 4 * before[2] + before[3];
      before[3] = before[2];
      before[2] = before[1];
      before[1] = before[0];
      before[0] = x;
      if (b > 10) { highs = std::max(highs, static_cast<double>(std::abs(d))); all = std::max(all, static_cast<double>(std::abs(x))); }
    }
  }
  if (highs > 2e-3 * all) fail("mics: clicks as they move, %.1e%s", highs / all, "");
  std::printf("mics    %.1f dB off the measured beam at most, %.0f dB from bell to front; moving: %.0e\n", off, turned, highs / all);
}

// A soft note can be had by holding the lips at the very edge of sounding, but then
// the player's own unsteadiness makes it come and go.
static void steady(const horn::Filters& f) {
  auto h = std::make_unique<horn::Horn>();
  horn::Style style;
  style.settling = 0.5;
  style.spread = 0.25;
  style.wander = 1;
  style.grain = 3;
  style.air = 1;
  double worst = 0;
  for (int midi = horn::kLowestNote; midi <= horn::kHighestNote; ++midi)
    for (double loudness : {0.0, 0.25})
      for (std::uint32_t seed : {1u, 2u}) {
        h->prepare(f);
        h->start(midi, loudness, style, seed * 97 + static_cast<std::uint32_t>(midi));
        Sound s;
        s.rate = f.rate;
        float block[horn::Horn::kMaxFrames];
        for (double t = 0; t < 1.4; t += horn::Horn::kMaxFrames / f.rate) {
          h->render(block, horn::Horn::kMaxFrames);
          s.x.insert(s.x.end(), block, block + horn::Horn::kMaxFrames);
        }
        double least = 1e9, most = 0;
        for (double t = 0.35; t < 1.2; t += 0.05) { const double e = rms(s, t, t + 0.15); least = std::min(least, e); most = std::max(most, e); }
        const double swing = 20 * std::log10(most / least);
        worst = std::max(worst, swing);
        if (swing > 6) fail("note %d at loudness %.2f swings by %.1f dB while it is held", midi, loudness, swing);
      }
  std::printf("steady  soft notes swing by at most %.1f dB\n", worst);
}

// What 96 recorded notes of the Iowa horn do while they are held (medians): the pitch flutters by 1.1 to
// 1.9 cents rms between 4 and 12 Hz from C3 up, and 3 to 4 below; the noise between the harmonics is about 40 dB
// under the note at 0.5 to 1 kHz, and by 2 to 4 kHz falls to 65 under at mf but only 44 at ff.
static void alive(const horn::Filters& at44, const horn::Filters& at96) {
  const auto held = [](const horn::Filters& f, int midi, double loudness, double wander, double air, std::uint32_t seed) {
    auto h = std::make_unique<horn::Horn>();
    horn::Style style;
    style.wander = wander;
    style.air = air;
    h->prepare(f);
    h->start(midi, loudness, style, seed);
    Sound s;
    s.rate = f.rate;
    float block[horn::Horn::kMaxFrames];
    bool stopped = false;
    for (double t = 0; t < 3; t += horn::Horn::kMaxFrames / f.rate) {
      if (t > 2.4 && !stopped) { h->stop(); stopped = true; }
      h->render(block, horn::Horn::kMaxFrames);
      s.x.insert(s.x.end(), block, block + horn::Horn::kMaxFrames);
    }
    return s;
  };
  // The fundamental's pitch every 10 ms, less its average over the quarter second around it.
  const auto flutter = [](const Sound& s, double hz) {
    std::vector<double> cents;
    const int hop = static_cast<int>(s.rate / 100), wide = static_cast<int>(s.rate * std::max(0.04, 4 / hz));
    std::complex<double> last = 0;
    for (int at = static_cast<int>(0.5 * s.rate); at + wide < 2.3 * s.rate; at += hop) {
      std::complex<double> z = 0;
      for (int i = 0; i < wide; ++i)
        z += (0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / wide)) * static_cast<double>(s.x[static_cast<std::size_t>(at + i)]) * std::polar(1.0, -2 * kPi * hz * (at + i) / s.rate);
      if (last != 0.0) cents.push_back(std::arg(z / last) * s.rate / hop / (2 * kPi * hz) * 1200 / std::log(2.0));
      last = z;
    }
    double sum = 0;
    int n = 0;
    for (std::size_t i = 12; i + 12 < cents.size(); ++i, ++n) {
      double mean = 0;
      for (std::size_t k = i - 12; k <= i + 12; ++k) mean += cents[k] / 25;
      sum += (cents[i] - mean) * (cents[i] - mean);
    }
    return std::sqrt(sum / n);
  };
  double low = 0, high = 0;
  for (std::uint32_t seed = 1; seed <= 6; ++seed) {
    low += flutter(held(at44, 41, 1, 1, 0, seed), 440 * std::exp2((41 - 69) / 12.0)) / 6;
    high += flutter(held(at44, 64, 1, 1, 0, seed), 440 * std::exp2((64 - 69) / 12.0)) / 6;
  }
  const double still = flutter(held(at44, 64, 1, 0, 0, 1), 440 * std::exp2((64 - 69) / 12.0));
  if (low < 1.5 || low > 5 || high < 0.8 || high > 2.5) fail("pitch flutters by %.1f cents on F2 and %.1f on E4", low, high);
  if (still > 0.3) fail("with no wander the pitch still moves by %.1f cents", still);
  // The noise doesn't reach the lips, so it is what is left when the same note without it is taken away.
  double worst = 0;
  std::printf("alive   flutter %.1f cents on F2, %.1f on E4; air", low, high);
  for (int midi : {41, 53, 64, 74})
    for (double loudness : {0.0, 1.0, 2.0}) {
      double level[2];
      for (int k = 0; k < 2; ++k) {
        const horn::Filters& f = k ? at96 : at44;
        const Sound with = held(f, midi, loudness, 0, 1, 5);
        Sound air = held(f, midi, loudness, 0, 0, 5);
        for (std::size_t i = 0; i < air.x.size(); ++i) air.x[i] = with.x[i] - air.x[i];
        level[k] = 20 * std::log10(rms(air, 0.5, 2.3) / rms(with, 0.5, 2.3));
        if (rms(air, 2.9, 3) > 1e-3 * rms(air, 0.5, 2.3)) fail("note %d: the breath goes on after it has ended%s", midi, "");
      }
      std::printf(" %.0f", level[0]);
      if (level[0] < -62 || level[0] > -24) fail("note %d at %.0f: the breath is %.0f dB under the note", midi, loudness, level[0]);
      worst = std::max(worst, std::abs(level[1] - level[0]));
    }
  std::printf(" dB\n");
  if (worst > 2) fail("the breath's level depends on the sample rate, by %.1f dB%s", worst, "");
}

static void ear() {
  // The note itself, a little out, must pass; the harmonic above or below must not.
  for (double rate : {44100.0, 48000.0, 96000.0})
    for (double hz : {62.0, 110.0, 220.0, 440.0, 698.0})
      for (double off : {1.0, 1.012, 0.988, 5.0 / 6, 7.0 / 6, 3.0 / 4, 5.0 / 4}) {
        horn::Ear e;
        e.setRate(rate);
        e.expect(hz, 0.05);
        bool wrong = false;
        for (int i = 0; i < rate / 2; ++i) {
          const double t = 2 * kPi * hz * off * i / rate;
          wrong |= e.wrong(static_cast<float>(std::sin(t) + 0.5 * std::sin(2 * t) + 0.2 * std::sin(3 * t)));
        }
        const bool should = std::abs(off - 1) > 0.05;
        if (wrong != should) fail("the ear %s %.0f Hz when %.0f Hz is wanted", wrong ? "rejects" : "accepts", hz * off, hz);
      }
}

static void playing(const horn::Filters& f) {
  auto h = std::make_unique<horn::Horn>();
  const auto render = [&](int midi, const horn::Style& style, std::uint32_t seed, double seconds, double stopAt, auto&& eachBlock) {
    h->prepare(f);
    eachBlock(-1.0);
    h->start(midi, 1, style, seed);
    Sound s;
    s.rate = f.rate;
    float block[horn::Horn::kMaxFrames];
    for (double t = 0; t < seconds; t += horn::Horn::kMaxFrames / f.rate) {
      eachBlock(t);
      if (t >= stopAt) h->stop();
      h->render(block, horn::Horn::kMaxFrames);
      s.x.insert(s.x.end(), block, block + horn::Horn::kMaxFrames);
    }
    return s;
  };
  const auto nothing = [](double) {};
  const auto hzOf = [](double midi) { return 440 * std::exp2((midi - 69) / 12); };
  double off = 0, burst = -99;
  for (int midi = horn::kLowestNote; midi <= horn::kHighestNote; midi += 3) {
    for (double attack : {0.0, 1.0}) {
      horn::Style style;
      style.attack = attack;
      const double c = centsOff(render(midi, style, 1, 1, 9, nothing), hzOf(midi), 0.8);
      off = std::max(off, std::abs(c));
      if (!(std::abs(c) < 30)) fail("note %d with attack %.0f is %.0f cents off", midi, attack, c);
    }
    // From mf to pp, ff and back, then up a semitone and a half.
    const Sound s = render(midi, {}, 1, 2, 9, [&](double t) {
      const double loud = t < 0.4 ? 1 : t < 0.7 ? 1 - (t - 0.4) / 0.3 : t < 1.2 ? std::min(2.0, (t - 0.7) / 0.25) : 1;
      h->set(loud, midi + 1.5 * std::clamp((t - 1.3) / 0.2, 0.0, 1.0), horn::Horn::kMaxFrames);
    });
    const double c = centsOff(s, hzOf(midi + 1.5), 1.8);
    off = std::max(off, std::abs(c));
    if (!(std::abs(c) < 30)) fail("note %d, moved in loudness and pitch, is %.0f cents off", midi, c);

    // No burst above 2.5 kHz as it stops (on a real horn: under 2 dB), and it reports its end.
    const Sound end = render(midi, {}, 1, 1.4, 0.7, nothing);
    if (h->sounding()) fail("note %d still says it sounds 0.7 s after it was stopped", midi);
    Sound highs = end;
    for (int pass = 0; pass < 4; ++pass) {
      const double k = std::exp(-2 * kPi * 2500 / f.rate);
      double y = 0, last = 0;
      for (auto& x : highs.x) { y = k * (y + x - last); last = x; x = static_cast<float>(y); }
    }
    double steady = 0, late = 0;
    for (double t = 0.45; t < 0.68; t += 0.005) steady = std::max(steady, rms(highs, t, t + 0.02));
    for (double t = 0.72; t < 1.2; t += 0.005) late = std::max(late, rms(highs, t, t + 0.01));
    const double rise = 20 * std::log10(late / steady);
    burst = std::max(burst, rise);
    if (rise > 6) fail("note %d ends with a burst of noise, %.0f dB up", midi, rise);
  }
  horn::Style human;
  human.settling = 0.5;
  human.spread = 0.25;
  human.wander = 1;
  human.grain = 3;
  human.air = 1;
  const auto a = render(60, human, 7, 0.3, 9, nothing), b = render(60, human, 7, 0.3, 9, nothing), c = render(60, human, 8, 0.3, 9, nothing);
  if (a.x != b.x) fail("the same seed plays differently%s", "");
  if (a.x == c.x) fail("two seeds play the same%s", "");
  std::printf("playing worst: %.0f cents off, highs %+.1f dB at the end of a note\n", off, burst);
}

int main(int argc, char** argv) {
  const std::string reference = std::string(argc > 1 ? argv[1] : ".") + "/tests/reference";
  lips(reference);
  const auto rows = readCsv(reference + "/notes.csv");
  auto filters = std::make_unique<horn::Filters>();
  filters->prepare(44100);
  compare(*filters, rows, 1, {3, 1.2, 3});

  const Sound whole = play(*filters, 57, 1.5, 0.4, 0.3), pieces = play(*filters, 57, 1.5, 0.4, 0.3, 7), single = play(*filters, 57, 1.5, 0.4, 0.3, 1);
  if (whole.x != pieces.x || whole.x != single.x) fail("the sound depends on the block size%s", "");
  else std::printf("blocks  the same in blocks of 32, 7 and 1\n");

  range(*filters, reference);
  slurs(*filters);
  bends(*filters);
  glides(*filters);
  vibratos(*filters);
  hands(*filters);
  mics(48000);
  mics(96000);
  steady(*filters);
  {
    auto at96 = std::make_unique<horn::Filters>();
    at96->prepare(96000);
    alive(*filters, *at96);
  }
  ear();
  playing(*filters);

  for (double rate : {48000.0, 96000.0}) {
    filters->prepare(rate);
    compare(*filters, rows, 7, {3, 1.2, 3});
  }
  if (!failures) std::puts("OK");
  return failures != 0;
}
