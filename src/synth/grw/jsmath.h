// Math functions that behave exactly like JavaScript's (Math.round, Math.sign, Math.hypot,
// Number.toFixed): the C++ port must reproduce the same roads and the same physics as the web version.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace grw {

inline constexpr double kPi = 3.141592653589793;
inline constexpr double kTau = kPi * 2;

/** Math.round: rounds to the nearest integer, halves towards +∞ */
inline double jsRound(double x) {
  double r = std::floor(x);
  return x - r >= 0.5 ? r + 1 : r;
}
/** Math.sign (0 for 0) */
inline double jsSign(double x) { return x > 0 ? 1.0 : x < 0 ? -1.0 : x; }
inline double clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
inline double sq(double x) { return x * x; }

/** Math.hypot (JavaScriptCore / V8): scaling by the largest term + Kahan summation */
inline double jsHypot(std::initializer_list<double> xs) {
  double mx = 0;
  for (double x : xs) {
    if (std::isinf(x)) return INFINITY;
    mx = std::fmax(std::fabs(x), mx);
  }
  if (mx == 0) mx = 1;
  double sum = 0, comp = 0;
  for (double x : xs) {
    double a = x / mx;
    double summand = a * a - comp;
    double pre = summand + sum;
    comp = (pre - sum) - summand;
    sum = pre;
  }
  return std::sqrt(sum) * mx;
}
inline double jsHypot(double a, double b) { return jsHypot({a, b}); }
inline double jsHypot(double a, double b, double c) { return jsHypot({a, b, c}); }

/** +x.toFixed(d): decimal rounding, then read back */
inline double toFixed(double x, int digits) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.*f", digits, x);
  return std::strtod(buf, nullptr);
}

/** deterministic PRNG mulberry32 (same as stage.ts) */
struct Mulberry {
  uint32_t a;
  explicit Mulberry(double seed) : a(uint32_t(int32_t(int64_t(seed)))) {}
  double operator()() {
    a += 0x6d2b79f5u;
    uint32_t t = (a ^ (a >> 15)) * (1u | a);
    t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
    return double(t ^ (t >> 14)) / 4294967296.0;
  }
};

}  // namespace grw
