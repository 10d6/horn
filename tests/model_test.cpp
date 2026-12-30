// The C++ horn against the research model it was ported from (tests/reference/).
//
//   lips     the oscillation, sample for sample, for six notes
//   notes    all 129: pitch, level, harmonics, how fast they speak, how they stop
//   rates    the same horn at 48 and 96 kHz
//   blocks   the output doesn't depend on how it is asked for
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

#include "../src/model/Horn.h"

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
    n.start(horn::holdFor(bore, loudnessOf(loud)));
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

static Sound play(const horn::Filters& f, int midi, double loudness, double seconds, double stopAt = 1e9, int blockSize = horn::Horn::kMaxFrames) {
  static auto h = std::make_unique<horn::Horn>();
  h->prepare(f);
  h->start(midi, loudness);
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
    const Sound s = play(filters, midi, loudnessOf(row[1]), 1.25, 0.95);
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

  for (double rate : {48000.0, 96000.0}) {
    filters->prepare(rate);
    compare(*filters, rows, 7, {3, 1.2, 3});
  }
  if (!failures) std::puts("OK");
  return failures != 0;
}
