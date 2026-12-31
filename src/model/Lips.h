// The player's lips on the horn's bore: the part that oscillates.
//
// One mass on a spring, pushed open by the breath and partly closed by the
// pressure in the mouthpiece. Air flows through the gap into the bore, whose
// resonances (Tables.h) push back. The lips meet from the corners in, so soft
// notes don't slam shut. instrument-research KB §6.5; horn_lip3.py's run().
#pragma once

#include <algorithm>
#include <cmath>

#include "Simd.h"
#include "Tables.h"

namespace horn {

inline constexpr double kPi = 3.14159265358979323846;

// How lips meet from the corners in: for y = opening / closing, the mean gap is
// closing * log(1 + e^y), and its slope says how much of the width is open. The
// lips ask at every step, so it is looked up: a cubic between points 1/32 apart,
// right to 3 parts in 10 billion of `closing`.
class SoftGap {
 public:
  static constexpr double kEnd = 40;      // beyond it they are simply open, or shut
  struct Value { double gap, open; };     // gap in units of `closing`

  // Built the first time it is asked for: not on the audio thread.
  static const SoftGap& table() {
    static const SoftGap t;
    return t;
  }
  // -kEnd <= y <= kEnd
  Value at(double y) const {
    const double x = (y + kEnd) * kPerUnit;
    const int i = std::min(static_cast<int>(x), kSteps - 1);
    const double t = x - i;
    const Point &a = points[i], &b = points[i + 1];
    return {cubic(a.gap, a.open * kStep, b.gap, b.open * kStep, t), cubic(a.open, a.slope * kStep, b.open, b.slope * kStep, t)};
  }

 private:
  static constexpr int kPerUnit = 32, kSteps = 80 * kPerUnit;
  static constexpr double kStep = 1.0 / kPerUnit;
  struct Point { double gap, open, slope; };
  SoftGap() {
    for (int i = 0; i <= kSteps; ++i) {
      const double y = i * kStep - kEnd, open = 1 / (1 + std::exp(-y));
      points[i] = {std::log1p(std::exp(y)), open, open * (1 - open)};
    }
  }
  static double cubic(double a, double da, double b, double db, double t) {
    const double d = b - a;
    return a + t * (da + t * ((3 * d - 2 * da - db) + t * (da + db - 2 * d)));
  }
  Point points[kSteps + 1];
};

struct LipState {
  double breath = 0;     // pressure in the mouth, Pa
  double lipHz = 100;    // the lips' own frequency: their tension
  double rest = 0;       // where they'd sit without breath, m; negative: pressed together
  double mass = 2;       // kg/m2
  double closing = 1e-4; // the lips meet over this range of opening, m
  double push = 0;       // the tongue, m/s2
};

class Lips {
 public:
  static constexpr double kWidth = 12e-3;       // m
  static constexpr double kAirDensity = 1.2;    // kg/m3
  static constexpr double kQ = 5;               // the lips' damping, open
  static constexpr double kStrike = 0.6;        // how much the mouthpiece pressure closes them
  static constexpr double kContactStiffness = 3, kContactQ = 0.5;   // closed lips: stiffer, and heavily damped

  void setRate(double rate) {
    dt = 1 / rate;
    soft = &SoftGap::table();
  }

  // The bore under the lips. `ratio` tunes it: the whole tube shorter (above 1)
  // or longer. It can change while the bore rings.
  void setBore(const Bore& b, double ratio = 1) { tubes[now].set(b, ratio, dt); }
  void tune(int tube, const Bore& b, double ratio) { tubes[tube].set(b, ratio, dt); }

  // The tube that changeBore() or ready() will take next: the one heard least, but not the current one.
  int spareTube() const {
    int next = now == 0 ? 1 : 0;
    for (int i = 0; i < kTubes; ++i)
      if (i != now && tubes[i].weight < tubes[next].weight) next = i;
    return next;
  }

  // Valves: the air goes over to another tube in `samples`, while the lips move
  // on. Both are driven meanwhile, and the lips feel some of each.
  void changeBore(const Bore& b, double ratio, int samples) {
    const int next = spareTube();
    if (tubes[next].weight <= 0) tubes[next].clear();
    tubes[next].set(b, ratio, dt);
    goOver(next, samples);
  }

  // The same without a seam, for another tube at the same pitch: first it is
  // blown along unheard, until it rings as the current one does. Returns which it is.
  int ready(const Bore& b, double ratio) {
    const int next = spareTube();
    tubes[next].clear();
    tubes[next].weight = 0;
    tubes[next].set(b, ratio, dt);
    readied = next;
    return next;
  }
  // `ease`: what it has rung up to so far, times this, for lips that are about to blow it more or less.
  void goOver(int next, int samples, double ease = 1) {
    if (ease != 1) tubes[next].scale(ease);
    for (auto& t : tubes) t.from = t.weight;
    now = next;
    readied = -1;
    changing = length = std::max(samples, 1);
  }
  bool settled() const { return changing == 0 && readied < 0; }

  // How much of the sound each tube has; they add up to 1.
  static constexpr int kTubes = 3;
  double share(int tube) const { return tubes[tube].weight; }
  int current() const { return now; }

  // Still air, and the lips where they rest before the breath comes.
  void rest(const LipState& s) {
    for (int i = 0; i < kTubes; ++i) {
      tubes[i].clear();
      tubes[i].weight = i == now ? 1 : 0;
    }
    changing = 0;
    readied = -1;
    speed = pressure = flow = 0;
    // Bisect: the net spring force only falls as h rises.
    const double w2 = square(2 * kPi * s.lipHz);
    double lo = std::min(s.rest, 0.0) - 1e-3, hi = std::max(s.rest, 0.0) + 1e-3;
    for (int i = 0; i < 50; ++i) {
      const double h = (lo + hi) / 2;
      const double f = s.push - w2 * (h - s.rest) + kContactStiffness * w2 * (gap(h, s.closing) - h);
      (f > 0 ? lo : hi) = h;
    }
    opening = (lo + hi) / 2;
    contact = {};
  }

  void step(const LipState& s) {
    const double w = 2 * kPi * s.lipHz, w2 = w * w;
    // The lips. Contact is felt by the part of the width that touches.
    if (s.closing != contact.closing) contact = meet(opening, s.closing);
    const double touching = contact.touching;
    const double force = (s.breath - kStrike * pressure) / s.mass - w2 * (opening - s.rest) +
                         kContactStiffness * w2 * (contact.gap - opening) + s.push;
    const double damping = w * ((1 - touching) * (1 / kQ) + touching * (kContactRoot / kContactQ));
    speed = (speed + dt * force) / (1 + dt * damping);
    opening += dt * speed;

    if (changing > 0) {
      --changing;
      const double x = 1 - static_cast<double>(changing) / length, k = x * x * (3 - 2 * x);
      for (int i = 0; i < kTubes; ++i) tubes[i].weight = tubes[i].from * (1 - k) + (i == now ? k : 0);
    }

    // The bore rings on, giving the pressure before this sample's flow. Nearly
    // always there is just the one tube.
    const bool alone = changing == 0 && readied < 0 && tubes[now].weight == 1;
    double ringing = 0, perFlow = 0;
    if (alone) {
      ringing = tubes[now].ring();
      perFlow = tubes[now].perFlow;
    } else {
      for (int i = 0; i < kTubes; ++i) {
        auto& t = tubes[i];
        if (t.weight <= 0) {
          if (i == readied) t.ring();
          continue;
        }
        ringing += t.weight * t.ring();
        perFlow += t.weight * t.perFlow;
      }
    }

    // Bernoulli flow through the gap, solved together with the pressure it makes.
    contact = meet(opening, s.closing);   // the next step begins with it
    const double area = kWidth * contact.gap * kFlowRoot;
    const double drop = s.breath - ringing;
    const double g = perFlow * area;
    const double root = (std::sqrt(g * g + 4 * std::abs(drop)) - g) / 2;
    flow = std::copysign(area * root, drop);
    if (alone) {
      tubes[now].blow(flow);
    } else {
      for (int i = 0; i < kTubes; ++i)
        if (tubes[i].weight > 0 || i == readied) tubes[i].blow(flow);
    }
    pressure = ringing + perFlow * flow;
  }

  double opening = 0;    // m
  double pressure = 0;   // in the mouthpiece, Pa
  double flow = 0;       // into it, m3/s

 private:
  static constexpr int kMaxModes = 24;
  static constexpr double kContactRoot = 2;                      // sqrt(1 + kContactStiffness)
  static constexpr double kFlowRoot = 1.2909944487358056;        // sqrt(2 / kAirDensity)

  static double square(double x) { return x * x; }
  // The mean gap when the lips are `h` apart: h when open, 0 when shut, smooth between.
  static double gap(double h, double closing) {
    const double y = h / closing;
    return y > 40 ? h : y < -40 ? 0 : closing * std::log1p(std::exp(y));
  }

  // The gap and how much of the width touches, together: they share the costly part.
  struct Contact { double closing = 0, gap = 0, touching = 0; };
  double perClosing = 0, closingWas = 0;   // 1 / closing: it seldom changes
  Contact meet(double h, double closing) {
    if (closing != closingWas) {
      closingWas = closing;
      perClosing = 1 / closing;
    }
    const double y = h * perClosing;
    if (y > SoftGap::kEnd) return {closing, h, 0};
    if (y < -SoftGap::kEnd) return {closing, 0, 1};
    const auto v = soft->at(y);
    return {closing, closing * v.gap, 1 - v.open};
  }

  // A bore as its resonances, each ringing by itself.
  struct Tube {
    void set(const Bore& b, double ratio, double dt) {
      settle();
      count = b.modeCount;
      perFlow = 0;
      for (int i = 0; i < count; ++i) {
        const auto& m = b.modes[i];
        const double r = std::exp(m.sRe * ratio * dt);
        turnRe[i] = r * std::cos(m.sIm * ratio * dt);
        turnIm[i] = r * std::sin(m.sIm * ratio * dt);
        inRe[i] = m.cRe * ratio * dt;
        inIm[i] = m.cIm * ratio * dt;
        perFlow += 2 * inRe[i];
      }
      for (int i = count; i < kMaxModes; ++i) turnRe[i] = turnIm[i] = inRe[i] = inIm[i] = 0;
    }
    void clear() {
      std::fill(re, re + kMaxModes, 0.0);
      std::fill(im, im + kMaxModes, 0.0);
      blown = 0;
    }
    void scale(double by) {
      settle();
      for (int i = 0; i < count; ++i) { re[i] *= by; im[i] *= by; }
    }
    // One sample on, without new flow; returns the pressure at the lips. The last
    // sample's flow is added here, to go over the resonances only once.
    double ring() {
      const D2 flow = D2::all(blown);
      blown = 0;
      D2 a = D2::all(0), b = a;
      for (int i = 0; i < count; i += 4) {
        a = a + turn(i, flow);
        b = b + turn(i + 2, flow);
      }
      return 2 * (a + b).sum();
    }
    void blow(double flow) { blown = flow; }

   private:
    D2 turn(int i, D2 flow) {
      const D2 x = D2::load(re + i) + D2::load(inRe + i) * flow, y = D2::load(im + i) + D2::load(inIm + i) * flow;
      const D2 c = D2::load(turnRe + i), s = D2::load(turnIm + i), r = c * x - s * y;
      (s * x + c * y).store(im + i);
      r.store(re + i);
      return r;
    }
    void settle() {
      for (int i = 0; i < count; ++i) { re[i] += inRe[i] * blown; im[i] += inIm[i] * blown; }
      blown = 0;
    }

   public:
    double weight = 0, from = 0;
    double perFlow = 0;   // the pressure a unit of flow makes at once
    double blown = 0;     // the flow still to be added
    int count = 0;
    double turnRe[kMaxModes] = {}, turnIm[kMaxModes] = {}, inRe[kMaxModes] = {}, inIm[kMaxModes] = {};
    double re[kMaxModes] = {}, im[kMaxModes] = {};
  };

  double dt = 1.0 / 176400, speed = 0;
  Contact contact;
  const SoftGap* soft = nullptr;

  Tube tubes[kTubes];
  int now = 0, readied = -1, changing = 0, length = 1;
};

}  // namespace horn
