// Four floats or two doubles at a time, the same on every compiler (after
// 10d6/string-model's Simd.h): SSE2 on x86, NEON on 64-bit Arm, simd128 in the
// browser, plain numbers elsewhere. Every lane does what the scalar code would,
// so the results are the same everywhere.
#pragma once

#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#define HORN_SSE 1
#elif defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#define HORN_NEON 1
#elif defined(__wasm_simd128__)
#include <wasm_simd128.h>
#define HORN_WASM 1
#endif

namespace horn {

struct F4 {
#if defined(HORN_SSE)
  __m128 v;
  static F4 load(const float* p) { return {_mm_loadu_ps(p)}; }
  void store(float* p) const { _mm_storeu_ps(p, v); }
  static F4 all(float x) { return {_mm_set1_ps(x)}; }
  friend F4 operator+(F4 a, F4 b) { return {_mm_add_ps(a.v, b.v)}; }
  friend F4 operator-(F4 a, F4 b) { return {_mm_sub_ps(a.v, b.v)}; }
  friend F4 operator*(F4 a, F4 b) { return {_mm_mul_ps(a.v, b.v)}; }
  friend F4 min(F4 a, F4 b) { return {_mm_min_ps(a.v, b.v)}; }
  friend F4 max(F4 a, F4 b) { return {_mm_max_ps(a.v, b.v)}; }
#elif defined(HORN_NEON)
  float32x4_t v;
  static F4 load(const float* p) { return {vld1q_f32(p)}; }
  void store(float* p) const { vst1q_f32(p, v); }
  static F4 all(float x) { return {vdupq_n_f32(x)}; }
  friend F4 operator+(F4 a, F4 b) { return {vaddq_f32(a.v, b.v)}; }
  friend F4 operator-(F4 a, F4 b) { return {vsubq_f32(a.v, b.v)}; }
  friend F4 operator*(F4 a, F4 b) { return {vmulq_f32(a.v, b.v)}; }
  friend F4 min(F4 a, F4 b) { return {vminq_f32(a.v, b.v)}; }
  friend F4 max(F4 a, F4 b) { return {vmaxq_f32(a.v, b.v)}; }
#elif defined(HORN_WASM)
  v128_t v;
  static F4 load(const float* p) { return {wasm_v128_load(p)}; }
  void store(float* p) const { wasm_v128_store(p, v); }
  static F4 all(float x) { return {wasm_f32x4_splat(x)}; }
  friend F4 operator+(F4 a, F4 b) { return {wasm_f32x4_add(a.v, b.v)}; }
  friend F4 operator-(F4 a, F4 b) { return {wasm_f32x4_sub(a.v, b.v)}; }
  friend F4 operator*(F4 a, F4 b) { return {wasm_f32x4_mul(a.v, b.v)}; }
  friend F4 min(F4 a, F4 b) { return {wasm_f32x4_pmin(a.v, b.v)}; }
  friend F4 max(F4 a, F4 b) { return {wasm_f32x4_pmax(a.v, b.v)}; }
#else
  float v[4];
  template <class Op>
  static F4 each(Op op) { return {{op(0), op(1), op(2), op(3)}}; }
  static F4 load(const float* p) { return each([&](int i) { return p[i]; }); }
  void store(float* p) const { for (int i = 0; i < 4; ++i) p[i] = v[i]; }
  static F4 all(float x) { return {{x, x, x, x}}; }
  friend F4 operator+(F4 a, F4 b) { return each([&](int i) { return a.v[i] + b.v[i]; }); }
  friend F4 operator-(F4 a, F4 b) { return each([&](int i) { return a.v[i] - b.v[i]; }); }
  friend F4 operator*(F4 a, F4 b) { return each([&](int i) { return a.v[i] * b.v[i]; }); }
  friend F4 min(F4 a, F4 b) { return each([&](int i) { return b.v[i] < a.v[i] ? b.v[i] : a.v[i]; }); }
  friend F4 max(F4 a, F4 b) { return each([&](int i) { return a.v[i] < b.v[i] ? b.v[i] : a.v[i]; }); }
#endif
};

struct D2 {
#if defined(HORN_SSE)
  __m128d v;
  static D2 load(const double* p) { return {_mm_loadu_pd(p)}; }
  void store(double* p) const { _mm_storeu_pd(p, v); }
  static D2 all(double x) { return {_mm_set1_pd(x)}; }
  double sum() const { return _mm_cvtsd_f64(v) + _mm_cvtsd_f64(_mm_unpackhi_pd(v, v)); }
  friend D2 operator+(D2 a, D2 b) { return {_mm_add_pd(a.v, b.v)}; }
  friend D2 operator-(D2 a, D2 b) { return {_mm_sub_pd(a.v, b.v)}; }
  friend D2 operator*(D2 a, D2 b) { return {_mm_mul_pd(a.v, b.v)}; }
#elif defined(HORN_NEON)
  float64x2_t v;
  static D2 load(const double* p) { return {vld1q_f64(p)}; }
  void store(double* p) const { vst1q_f64(p, v); }
  static D2 all(double x) { return {vdupq_n_f64(x)}; }
  double sum() const { return vgetq_lane_f64(v, 0) + vgetq_lane_f64(v, 1); }
  friend D2 operator+(D2 a, D2 b) { return {vaddq_f64(a.v, b.v)}; }
  friend D2 operator-(D2 a, D2 b) { return {vsubq_f64(a.v, b.v)}; }
  friend D2 operator*(D2 a, D2 b) { return {vmulq_f64(a.v, b.v)}; }
#elif defined(HORN_WASM)
  v128_t v;
  static D2 load(const double* p) { return {wasm_v128_load(p)}; }
  void store(double* p) const { wasm_v128_store(p, v); }
  static D2 all(double x) { return {wasm_f64x2_splat(x)}; }
  double sum() const { return wasm_f64x2_extract_lane(v, 0) + wasm_f64x2_extract_lane(v, 1); }
  friend D2 operator+(D2 a, D2 b) { return {wasm_f64x2_add(a.v, b.v)}; }
  friend D2 operator-(D2 a, D2 b) { return {wasm_f64x2_sub(a.v, b.v)}; }
  friend D2 operator*(D2 a, D2 b) { return {wasm_f64x2_mul(a.v, b.v)}; }
#else
  double v[2];
  static D2 load(const double* p) { return {{p[0], p[1]}}; }
  void store(double* p) const { p[0] = v[0]; p[1] = v[1]; }
  static D2 all(double x) { return {{x, x}}; }
  double sum() const { return v[0] + v[1]; }
  friend D2 operator+(D2 a, D2 b) { return {{a.v[0] + b.v[0], a.v[1] + b.v[1]}}; }
  friend D2 operator-(D2 a, D2 b) { return {{a.v[0] - b.v[0], a.v[1] - b.v[1]}}; }
  friend D2 operator*(D2 a, D2 b) { return {{a.v[0] * b.v[0], a.v[1] * b.v[1]}}; }
#endif
};

}  // namespace horn
