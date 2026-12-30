// The player's lips on the horn's bore: the part that oscillates.
//
// One mass on a spring, pushed open by the breath and partly closed by the
// pressure in the mouthpiece. Air flows through the gap into the bore, whose
// resonances (Tables.h) push back. The lips meet from the corners in, so soft
// notes don't slam shut. instrument-research KB §6.5; horn_lip3.py's run().
#pragma once

#include <algorithm>
#include <cmath>

#include "Tables.h"

namespace horn {

inline constexpr double kPi = 3.14159265358979323846;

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

  void setRate(double rate) { dt = 1 / rate; }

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
  }

  void step(const LipState& s) {
    const double w = 2 * kPi * s.lipHz, w2 = w * w;
    // The lips. Contact is felt by the part of the width that touches.
    const double touching = 1 / (1 + std::exp(std::min(opening / s.closing, 60.0)));
    const double force = (s.breath - kStrike * pressure) / s.mass - w2 * (opening - s.rest) +
                         kContactStiffness * w2 * (gap(opening, s.closing) - opening) + s.push;
    const double damping = w / kQ * (1 - touching) + touching * w * kContactRoot / kContactQ;
    speed = (speed + dt * force) / (1 + dt * damping);
    opening += dt * speed;

    if (changing > 0) {
      --changing;
      const double x = 1 - static_cast<double>(changing) / length, k = x * x * (3 - 2 * x);
      for (int i = 0; i < kTubes; ++i) tubes[i].weight = tubes[i].from * (1 - k) + (i == now ? k : 0);
    }

    // The bore rings on, giving the pressure before this sample's flow.
    double ringing = 0, perFlow = 0;
    for (int i = 0; i < kTubes; ++i) {
      auto& t = tubes[i];
      if (t.weight <= 0) {
        if (i == readied) t.ring();
        continue;
      }
      ringing += t.weight * t.ring();
      perFlow += t.weight * t.perFlow;
    }

    // Bernoulli flow through the gap, solved together with the pressure it makes.
    const double area = kWidth * gap(opening, s.closing) * kFlowRoot;
    const double drop = s.breath - ringing;
    const double g = perFlow * area;
    const double root = (std::sqrt(g * g + 4 * std::abs(drop)) - g) / 2;
    flow = std::copysign(area * root, drop);
    for (int i = 0; i < kTubes; ++i)
      if (tubes[i].weight > 0 || i == readied) tubes[i].blow(flow);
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

  // A bore as its resonances, each ringing by itself.
  struct Tube {
    void set(const Bore& b, double ratio, double dt) {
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
    }
    void clear() {
      std::fill(re, re + kMaxModes, 0.0);
      std::fill(im, im + kMaxModes, 0.0);
    }
    void scale(double by) {
      for (int i = 0; i < count; ++i) { re[i] *= by; im[i] *= by; }
    }
    // One sample on, without new flow; returns the pressure at the lips.
    double ring() {
      double sum = 0;
      for (int i = 0; i < count; ++i) {
        const double r = turnRe[i] * re[i] - turnIm[i] * im[i];
        im[i] = turnIm[i] * re[i] + turnRe[i] * im[i];
        re[i] = r;
        sum += 2 * r;
      }
      return sum;
    }
    void blow(double flow) {
      for (int i = 0; i < count; ++i) {
        re[i] += inRe[i] * flow;
        im[i] += inIm[i] * flow;
      }
    }

    double weight = 0, from = 0;
    double perFlow = 0;   // the pressure a unit of flow makes at once
    int count = 0;
    double turnRe[kMaxModes] = {}, turnIm[kMaxModes] = {}, inRe[kMaxModes] = {}, inIm[kMaxModes] = {};
    double re[kMaxModes] = {}, im[kMaxModes] = {};
  };

  double dt = 1.0 / 176400, speed = 0;

  Tube tubes[kTubes];
  int now = 0, readied = -1, changing = 0, length = 1;
};

}  // namespace horn
