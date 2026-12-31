// A pair of microphones somewhere around the horn.
//
// Each hears the bell from its own direction and distance: how bright it is there
// (BellDirections.h), how loud, and how much later than the other. In an ensemble
// each player has a seat, and the pair hears them from left to right. The place is given as
// in 10d6/string-model: an angle round the player (0 in front, 90 on the player's left,
// 180 behind), a height as an angle, and a distance, all as seen from the bell.
//
// The bell points backwards, to the player's right and a little down.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "BellDirections.h"

namespace horn {

class Mics {
 public:
  static constexpr double kReference = 1.5;            // m: where the horn is at its own level
  static constexpr double kBellAngle = -140, kBellHeight = -15;   // degrees (Meyer: the treble's beam is at 140 to the right)
  static constexpr double kNearest = 0.3, kFarthest = 10;         // m

  struct Place {
    double angle = -90, height = 10, distance = 1.5;   // degrees, degrees, m
    double spacing = 0.3;                              // m between the two
    double turn = 0, tilt = 0;                         // the player's sway, degrees
    double seat = 0;                                   // m to the right of where the mics aim, as they see it
  };

  void prepare(double sampleRate) {
    rate = sampleRate;
    follow = 1 - std::exp(-1 / (0.02 * rate));
    for (std::size_t k = 0; k < 4; ++k) {
      const double g = std::tan(3.14159265358979323846 * std::min(kShelfHz[k], 0.45 * rate) / rate);
      low[k] = static_cast<float>(g / (1 + g));
    }
    reset();
  }
  void reset() {
    past.fill(0);
    at = 0;
    for (auto& e : ears) e = {};
    fresh = true;
  }

  // Where they are now. It glides there. Returns the direct sound's power against the
  // horn's own at kReference, so that the player can be turned up or down to match.
  double place(const Place& p) {
    const Vector view = direction(p.angle, p.height), bell = direction(kBellAngle + p.turn, kBellHeight + p.tilt);
    const double a = radians(p.angle), r = std::clamp(p.distance, kNearest, kFarthest);
    const Vector across = {-std::sin(a), std::cos(a), 0};       // level, and square to the view
    double lengths[2], power = 0;
    for (int e = 0; e < 2; ++e) {
      // Facing the horn, the left microphone is on the left.
      const double s = (e == 0 ? -0.5 : 0.5) * p.spacing - p.seat;
      const Vector m = {view.x * r + across.x * s, view.y * r + across.y * s, view.z * r};
      const double d = lengths[e] = std::sqrt(m.x * m.x + m.y * m.y + m.z * m.z);
      const double off = std::acos(std::clamp((m.x * bell.x + m.y * bell.y + m.z * bell.z) / d, -1.0, 1.0)) * 180 / 3.14159265358979323846;
      const double y = std::min(off / 180 * (kDirections - 1), kDirections - 1.001);
      const int i = static_cast<int>(y);
      const double t = y - i;
      const Direction &from = kBellDirections[i], &to = kBellDirections[i + 1];
      for (std::size_t k = 0; k < 4; ++k) ears[static_cast<std::size_t>(e)].goal[k] = static_cast<float>(std::pow(10, (from.shelves[k] + (to.shelves[k] - from.shelves[k]) * t) / 20));
      // The bell isn't a point: close to it the level stops rising.
      const double level = std::sqrt((kReference * kReference + kBell * kBell) / (d * d + kBell * kBell));
      ears[static_cast<std::size_t>(e)].goal[4] = static_cast<float>(level);
      power += 0.5 * level * level * (from.power + (to.power - from.power) * t);
    }
    const double nearer = std::min(lengths[0], lengths[1]);
    for (int e = 0; e < 2; ++e) ears[static_cast<std::size_t>(e)].goal[5] = static_cast<float>((lengths[e] - nearer) / 343.4 * rate);   // samples later
    if (fresh)
      for (auto& e : ears) e.now = e.goal;
    fresh = false;
    return power;
  }

  void process(const float* in, float* left, float* right, int frames) {
    const float step = static_cast<float>(follow);
    for (int i = 0; i < frames; ++i) {
      at = (at + 1) & (kPast - 1);
      past[static_cast<std::size_t>(at)] = in[i];
      left[i] = hear(ears[0], step);
      right[i] = hear(ears[1], step);
    }
  }

 private:
  static constexpr int kPast = 1024;                   // over 3 ms at 192 kHz: more than the widest pair needs
  static constexpr double kBell = 0.155;               // m, its radius

  struct Vector { double x, y, z; };
  static double radians(double degrees) { return degrees * 3.14159265358979323846 / 180; }
  static Vector direction(double angle, double height) {
    const double a = radians(angle), h = radians(height);
    return {std::cos(h) * std::cos(a), std::cos(h) * std::sin(a), std::sin(h)};
  }

  struct Ear {
    std::array<float, 6> goal{}, now{};                // four shelves, level, delay
    std::array<float, 4> memory{};
  };
  float hear(Ear& e, float step) {
    for (std::size_t k = 0; k < 6; ++k) e.now[k] += (e.goal[k] - e.now[k]) * step;
    // Between samples: a cubic through four of them. One sample late at least.
    const float d = std::min(e.now[5], static_cast<float>(kPast - 4)) + 1;
    const int n = static_cast<int>(d);
    const float t = d - static_cast<float>(n);
    const auto ago = [this](int k) { return past[static_cast<std::size_t>((at - k) & (kPast - 1))]; };
    const float a = ago(n - 1), b = ago(n), c = ago(n + 1), f = ago(n + 2);
    float x = b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - f + t * (3 * (b - c) + f - a)));
    for (std::size_t k = 0; k < 4; ++k) {
      const float v = (x - e.memory[k]) * low[k], slow = v + e.memory[k];
      e.memory[k] = slow + v;
      x = slow + e.now[k] * (x - slow);
    }
    return x * e.now[4];
  }

  double rate = 48000, follow = 0;
  std::array<float, 4> low{};
  std::array<float, kPast> past{};
  int at = 0;
  std::array<Ear, 2> ears{};
  bool fresh = true;
};

}  // namespace horn
