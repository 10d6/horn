#include "Filters.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>

namespace horn {
namespace {

constexpr double kPi = 3.14159265358979323846;
using Complex = std::complex<double>;

double fadeOut(double hz, double from, double to) { return std::clamp((to - hz) / (to - from), 0.0, 1.0); }

// A finite filter with the response `spectrum` (at bin * rate / (2 * bins)), its
// time zero `before` taps in, faded at both ends over the taps given.
Filter design(const std::vector<Complex>& spectrum, int before, int after, int fadeBefore, int fadeAfter) {
  const int bins = static_cast<int>(spectrum.size()) - 1, n = before + after + 1;
  Filter f;
  f.taps.resize(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) {
    const int t = i - before;
    const Complex turn = std::polar(1.0, kPi * t / bins);
    Complex e = 1;
    double sum = 0.5 * spectrum[0].real();
    for (int k = 1; k <= bins; ++k) {
      e *= turn;
      sum += (k == bins ? 0.5 : 1.0) * (spectrum[static_cast<std::size_t>(k)] * e).real();
    }
    double window = 1;
    if (t < fadeBefore - before) window = 0.5 + 0.5 * std::cos(kPi * (fadeBefore - before - t) / (fadeBefore + 1.0));
    else if (t > after - fadeAfter) window = 0.5 + 0.5 * std::cos(kPi * (t - (after - fadeAfter)) / (fadeAfter + 1.0));
    f.taps[static_cast<std::size_t>(n - 1 - i)] = static_cast<float>(sum / bins * window);
  }
  return f;
}

// A plain low-pass, symmetrical: Kaiser window, about 80 dB down.
Filter lowpass(double cut, double rate, int n, double gain = 1) {
  Filter f;
  f.taps.resize(static_cast<std::size_t>(n));
  const auto bessel = [](double x) {
    double s = 1, t = 1;
    for (int k = 1; k < 30; ++k) { t *= x / (2 * k) * (x / (2 * k)); s += t; }
    return s;
  };
  double sum = 0;
  std::vector<double> h(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) {
    const double t = i - (n - 1) / 2.0, x = 2 * cut / rate * t, u = 2 * t / n;
    const double sinc = std::abs(x) < 1e-12 ? 1 : std::sin(kPi * x) / (kPi * x);
    sum += h[static_cast<std::size_t>(i)] = sinc * bessel(8 * std::sqrt(std::max(0.0, 1 - u * u)));
  }
  for (int i = 0; i < n; ++i) f.taps[static_cast<std::size_t>(i)] = static_cast<float>(h[static_cast<std::size_t>(i)] / sum * gain);
  return f;
}

Complex mouthpiece(const Response* r, double hz) {
  const double x = std::min(hz / kMouthpieceStepHz, kMouthpiecePoints - 1.001);
  const int i = static_cast<int>(x);
  const double t = x - i;
  return {r[i].re + (r[i + 1].re - r[i].re) * t, r[i].im + (r[i + 1].im - r[i].im) * t};
}

Complex bellAt(const Response* r, double hz) {
  if (hz <= kBellHz[0]) return Complex(r[0].re, r[0].im) * (hz / kBellHz[0]);
  if (hz >= kBellHz[kBellPoints - 1]) return {r[kBellPoints - 1].re, r[kBellPoints - 1].im};
  int i = 0;
  while (kBellHz[i + 1] < hz) ++i;
  const double t = (hz - kBellHz[i]) / (kBellHz[i + 1] - kBellHz[i]);
  return {r[i].re + (r[i + 1].re - r[i].re) * t, r[i].im + (r[i + 1].im - r[i].im) * t};
}

double toneDb(double hz) {
  constexpr int n = static_cast<int>(sizeof(kTone) / sizeof(kTone[0]));
  if (hz <= kTone[0].hz) return kTone[0].db;
  for (int i = 1; i < n; ++i)
    if (hz < kTone[i].hz)
      return kTone[i - 1].db + (kTone[i].db - kTone[i - 1].db) * std::log(hz / kTone[i - 1].hz) / std::log(kTone[i].hz / kTone[i - 1].hz);
  return kTone[n - 1].db;
}

// The tone correction with the least delay that goes with its levels (minimum phase, by its cepstrum).
std::vector<Complex> tone(double rate, int bins) {
  std::vector<double> level(static_cast<std::size_t>(bins) + 1);
  for (int k = 0; k <= bins; ++k) level[static_cast<std::size_t>(k)] = toneDb(k * rate / 2 / bins) * std::log(10.0) / 20;
  std::vector<double> phase(level.size(), 0.0);
  const int length = std::min(bins, 512);
  for (int n = 1; n < length; ++n) {
    double c = 0.5 * (level[0] + (n % 2 ? -1 : 1) * level[static_cast<std::size_t>(bins)]);
    const Complex turn = std::polar(1.0, kPi * n / bins);
    Complex e = 1;
    for (int k = 1; k < bins; ++k) { e *= turn; c += level[static_cast<std::size_t>(k)] * e.real(); }
    c *= 2.0 / bins;   // doubled: the cepstrum's other half is folded over
    e = 1;
    for (int k = 1; k <= bins; ++k) { e *= turn; phase[static_cast<std::size_t>(k)] -= c * e.imag(); }
  }
  std::vector<Complex> r(level.size());
  for (std::size_t k = 0; k < r.size(); ++k) r[k] = std::polar(std::exp(level[k]), phase[k]);
  return r;
}

}  // namespace

const Filters& Filters::at(double sampleRate) {
  struct Kept {
    Filters filters;
    Kept* next = nullptr;
  };
  // A list that only grows. A lock would do, but the browser build has none.
  struct List {
    std::atomic<Kept*> first{nullptr};
    ~List() {
      for (Kept* k = first; k;) { Kept* next = k->next; delete k; k = next; }
    }
    const Filters* find(double rate) const {
      for (const Kept* k = first; k; k = k->next)
        if (k->filters.rate == rate) return &k->filters;
      return nullptr;
    }
  };
  static List list;
  if (const Filters* f = list.find(sampleRate)) return *f;
  Kept* made = new Kept;
  made->filters.prepare(sampleRate);
  made->next = list.first;
  while (!list.first.compare_exchange_weak(made->next, made)) {}   // two threads may both add a rate: harmless
  return made->filters;
}

void Filters::prepare(double sampleRate) {
  if (sampleRate == rate) return;
  rate = sampleRate;
  oversampling = rate < 64000 ? 4 : rate < 128000 ? 2 : 1;
  const double fast = rate * oversampling;
  const auto taps = [](double seconds, double r) { return static_cast<int>(std::lround(seconds * r)); };

  // Lips to outgoing wave. It reaches 0.2 ms each way: the length of the mouthpiece.
  {
    const int bins = 1024, n = taps(0.35e-3, fast);
    std::vector<Complex> p(bins + 1), u(bins + 1);
    for (int k = 0; k <= bins; ++k) {
      const double hz = k * fast / 2 / bins, g = fadeOut(hz, 6500, std::min(rate - 6500, fast / 2));
      const double s = g * g * (3 - 2 * g);
      p[static_cast<std::size_t>(k)] = s * mouthpiece(kWaveFromPressure, hz);
      u[static_cast<std::size_t>(k)] = s * mouthpiece(kWaveFromFlow, hz);
    }
    fromPressure = design(p, n, n, n / 3, n / 3);
    fromFlow = design(u, n, n, n / 3, n / 3);
  }
  {
    const int bins = 1024, n = taps(1.1e-3, rate);
    std::vector<Complex> s(bins + 1);
    for (int k = 0; k <= bins; ++k) s[static_cast<std::size_t>(k)] = fadeOut(k * rate / 2 / bins, 5000, 6000);
    smooth = design(s, n, n, n / 2, n / 2);
  }

  // Up to the fast rate and down again.
  up.assign(static_cast<std::size_t>(oversampling), {});
  if (oversampling == 1) {
    up[0].taps = {1};
    down.taps = {1};
  } else {
    const int perPhase = 8;
    const Filter whole = lowpass(rate / 2, fast, perPhase * oversampling + 1, oversampling);
    for (int i = 0; i < oversampling; ++i) {
      auto& t = up[static_cast<std::size_t>(i)].taps;
      t.resize(perPhase);
      for (int k = 0; k < perPhase; ++k) t[static_cast<std::size_t>(perPhase - 1 - k)] = whole.taps[static_cast<std::size_t>(k * oversampling + i)];
    }
    down = lowpass(rate / 2, fast, taps(0.36e-3, fast) | 1);
  }

  // The bell and the tone correction.
  const int bins = std::max(1024, static_cast<int>(rate / 44));
  const auto voice = tone(rate, bins);
  std::vector<Complex> s(static_cast<std::size_t>(bins) + 1);
  const int before = taps(0.7e-3, rate), after = taps(6e-3, rate);
  for (int b = 0; b <= kHighestNote - kLowestNote; ++b) {
    for (int k = 0; k <= bins; ++k) {
      const double hz = k * rate / 2 / bins;
      s[static_cast<std::size_t>(k)] = bellAt(kBell[b], hz) * voice[static_cast<std::size_t>(k)] * fadeOut(hz, 12000, 16000);
    }
    bell[b] = design(s, before, after, before, after * 3 / 10);
  }
}

}  // namespace horn
