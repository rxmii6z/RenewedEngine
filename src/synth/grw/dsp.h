// Small fast functions for the per-sample code.
#pragma once
#include <emmintrin.h>
#include <pmmintrin.h>
#include <xmmintrin.h>

#include "grw/jsmath.h"

namespace grw {

/** filters fading to silence end in denormal numbers, a hundred times slower to compute: flushed to zero. To call on
 *  every thread that runs a synth */
inline void flushDenormals() {
  _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
  _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
}

// sin(2 pi p), p in [0, 1): within 4e-6 (-108 dB), several times cheaper than std::sin
inline double sin1(double p) {
  double x = p - 0.5;  // sin(2 pi p) = -sin(2 pi x)
  if (x > 0.25) x = 0.5 - x;
  else if (x < -0.25) x = -0.5 - x;
  const double a = x * (2 * kPi), b = a * a;
  return -a * (1 + b * (-1.0 / 6 + b * (1.0 / 120 + b * (-1.0 / 5040 + b * (1.0 / 362880)))));
}

inline double frac(double p) { return p - int(p); }  // (p >= 0)

}  // namespace grw
