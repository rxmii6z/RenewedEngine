// Small math helpers.
#pragma once
#include <cmath>

namespace grw {

inline constexpr double kPi = 3.141592653589793;

/** rounds to the nearest integer, halves upwards */
inline double RoundUp(double x) {
  const double r = std::floor(x);
  return x - r >= 0.5 ? r + 1 : r;
}
inline double Sign(double x) { return x > 0 ? 1.0 : x < 0 ? -1.0 : x; }

}  // namespace grw
