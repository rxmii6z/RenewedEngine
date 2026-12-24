#include "grw/cylinders.h"

#include <algorithm>
#include <cmath>

#include "grw/jsmath.h"

namespace grw {

namespace {
constexpr double kR = 287, kG = 1.32, kP0 = 101325, kWallT = 450;
constexpr int kVol = 1024, kTab = 256;
constexpr double kSend = 0.27;  // share of an unburnt cylinder's breath that leaves the port as a wave
constexpr double kDue = 660.0 / 720;  // the burn is decided 60 degrees before top dead centre
inline double look(const std::vector<float>& t, double x) {  // x: 0..size-1
  const int i = int(x);
  return t[size_t(i)] + (t[size_t(i) + 1] - t[size_t(i)]) * (x - i);
}
}  // namespace

void Cylinders::init(const CylinderSpec& s, double sr) {
  s_ = s;
  sr_ = sr;
  dt_ = 1 / sr;
  Vd_ = kPi / 4 * s.bore * s.bore * s.stroke;
  mRef_ = kP0 * Vd_ / (kR * 298);
  // effective flow area at full lift: a head with four valves fits a third more of them in the same bore
  const double b2 = s.bore * s.bore;
  cdEx_ = (s.valves >= 4 ? 0.080 : s.valves == 3 ? 0.070 : 0.060) * b2;
  cdIn_ = (s.valves >= 5 ? 0.128 : s.valves == 4 ? 0.118 : s.valves == 3 ? 0.102 : 0.088) * b2;
  // the volume over a turn (share of the swept volume, clearance in), the valves' lift, the burn's rate
  vol_.resize(kVol + 2);
  for (int i = 0; i < kVol + 2; i++) {
    const double a = 2 * kPi * i / kVol, q = std::sin(a) / s.rod;
    vol_[size_t(i)] = float(0.5 * (1 - std::cos(a) + s.rod * (1 - std::sqrt(1 - q * q))) + 1 / (s.cr - 1));
  }
  lift_.resize(kTab + 2);
  burn_.resize(kTab + 2);
  for (int i = 0; i < kTab + 2; i++) {
    const double u = std::min(1.0, double(i) / kTab), sn = std::sin(kPi * u);
    // the durations are given at 1 mm of lift, so a gap is there within a few degrees (the closing ramp sets the
    // valve down gently); then the port itself is the restriction
    const double l = std::pow(sn, 1.3), e = std::min(1.0, 80 * u) * std::min(1.0, 8 * (1 - u));
    lift_[size_t(i)] = float(std::min(1.0, 0.16 * e * e * (3 - 2 * e) + 1.9 * l / (1 + 1.1 * l * l)));
    burn_[size_t(i)] = float(15 * u * u * std::exp(-5 * u * u * u));
  }
  if (s.kind == CylinderKind::Rotary) initRotary();
  if (s.kind == CylinderKind::TwoStroke) initTwoStroke();
  c_.assign(s.at.size(), Cyl{});
  for (size_t i = 0; i < c_.size(); i++) c_[i].at = s.at[i];
  reset();
}

void Cylinders::reset() {
  lastPhase_ = 0;
  rpmA_ = 0;
  work = rise = 0;
  due = opened = top = seated = 0;
  for (Cyl& c : c_) {
    const double at = c.at;
    c = Cyl{};
    c.at = at;
    c.a = 1 - at;
    if (c.a >= 1) c.a -= 1;
    const double t = c.a * 2;
    c.V = Vd_ * look(vol_, (t - int(t)) * kVol);
    c.p = 0.9 * kP0;
    c.m = c.p * c.V / (kR * 500);
    c.res = 0.5 * c.m;
    c.evo = 130.0 / 720; c.evc = 370.0 / 720; c.ivo = 350.0 / 720; c.ivc = 590.0 / 720;
    c.kx = 1 / (c.evc - c.evo); c.ki = 1 / (c.ivc - c.ivo);
  }
  if (s_.kind != CylinderKind::FourStroke) resetChambers();
}

void Cylinders::setGas(double man, double tIn, double back, double tEx, double exA, double inA, double vt) {
  pMan_ = man;
  tIn_ = tIn;
  pBack_ = back;
  tEx_ = tEx;
  vt_ = vt;
  // a wave's pressure per flow in the pipe: rho c u = (c / A) mdot
  zEx_ = std::sqrt(1.33 * kR * tEx) / exA;
  zIn_ = std::sqrt(1.4 * kR * tIn) / inA;
}

// flow through a valve (kg/s) under the pressure difference d, with the pipe's own answer in it (its pressure moves by
// z times the flow): the root of q^2 = k2 (d - z q), choked past the speed of sound (k2 = 2 (Cd A)^2 rho)
double Cylinders::flowInto(double d, double k2, double z, double pUp) const {
  const double kz = k2 * z, q = 0.5 * (std::sqrt(kz * kz + 4 * k2 * d) - kz), ch = 0.223 * k2 * pUp;
  return q * q > ch ? std::sqrt(ch) : q;
}

void Cylinders::step(double phase, Pipe* ex, Pipe* in) {
  double da = phase - lastPhase_;
  if (da < -0.5) da += 1;
  lastPhase_ = phase;
  da = std::max(0.0, da);
  // heat to the walls: faster with the piston's speed (turbulence), slower in a big bore
  if (std::fabs(da - rpmA_) > 0.002 * rpmA_ + 1e-9) {
    rpmA_ = da;
    const double rpm = da * sr_ * (s_.kind == CylinderKind::TwoStroke ? 60 : 120);
    kW_ = 18 * std::pow(std::max(200.0, rpm) / 3000, 0.75) * (0.086 / s_.bore) * dt_;
  }
  work = rise = 0;
  due = opened = top = seated = 0;
  if (s_.kind == CylinderKind::Rotary) return stepRotary(da, ex, in);
  if (s_.kind == CylinderKind::TwoStroke) return stepTwoStroke(phase, da, ex, in);
  const size_t n = c_.size();
  for (size_t i = 0; i < n; i++) {
    Cyl& c = c_[i];
    const double a0 = c.a;
    double a = phase - c.at;
    if (a < 0) a += 1;
    if (a >= 1) a -= 1;
    c.a = a;
    const unsigned bit = 1u << i;
    if (a < a0 && a0 > 0.5) {
      top |= bit;
      // the exhaust valve's timing for this cycle (the cams may change: vtec)
      const double d = s_.exCam[0] + (s_.exCam[1] - s_.exCam[0]) * vt_, l = 360 - s_.lobeSep;
      c.evo = (l - d / 2) / 720; c.evc = (l + d / 2) / 720; c.kx = 1 / (c.evc - c.evo);
    }
    if (a0 < kDue && a >= kDue) { due |= bit; c.res0 = c.res / c.m; c.fill0 = (c.m - c.res) / mRef_; }
    if (a0 < 0.3 && a >= 0.3) {
      const double d = s_.inCam[0] + (s_.inCam[1] - s_.inCam[0]) * vt_, l = 360 + s_.lobeSep;
      c.ivo = (l - d / 2) / 720; c.ivc = (l + d / 2) / 720; c.ki = 1 / (c.ivc - c.ivo);
    }
    const double t = a * 2, V = Vd_ * look(vol_, (t - int(t)) * kVol), iv = 1 / V;
    // compression, expansion
    const double x = c.V * iv - 1, p0 = c.p;
    c.p *= 1 + x * (kG + 0.5 * kG * (kG - 1) * x);
    work += (0.5 * (p0 + c.p) - kP0) * (V - c.V);
    c.V = V;
    // combustion
    if (c.lit) {
      const double deg = (a > 0.5 ? a - 1 : a) * 720;
      double r = 0;
      if (s_.diesel) {
        // the fuel injected during the ignition delay burns at once (the knock), the rest as it mixes
        const double u1 = (deg - (c.b.a50 - 12)) / 9, u2 = (deg - (c.b.a50 - 9)) / c.b.dur;
        if (u1 > 0 && u1 < 1) r += c.b.premix * look(burn_, u1 * kTab) / 9;
        if (u2 > 0 && u2 < 1) r += (1 - c.b.premix) * look(burn_, u2 * kTab) / c.b.dur;
        if (u2 >= 1) c.lit = false;
      } else {
        const double u = (deg - (c.b.a50 - 0.518 * c.b.dur)) / c.b.dur;
        if (u > 0 && u < 1) r = look(burn_, u * kTab) / c.b.dur;
        if (u >= 1 && a < 0.5) c.lit = false;
      }
      if (r > 0) {
        const double fresh = std::max(0.0, c.m - c.res);
        c.p += 0.29 * iv * fresh * (s_.diesel ? 2.05e6 * c.b.fuel : 3.1e6) * c.b.heat * r * da * 720;
      }
    }
    // heat to the walls
    c.p += (c.m * kR * kWallT * iv - c.p) * kW_ * (1 + 0.25 * std::min(8.0, c.p * 1e-5));
    rise += (c.p - p0) * 1e-5;
    // exhaust valve
    c.qx = 0;
    ex[i].out = 0.96 * ex[i].in;
    if (a > c.evo && a < c.evc) {
      if (a0 <= c.evo) {
        opened |= bit;
        c.pEvo = c.p;
        // a cylinder that did not burn only breathes the gas standing in the port, back and forth: little of it leaves as
        // a wave. A burnt charge empties the port in front of it
        const double u = std::max(0.0, std::min(1.0, (c.p * 1e-5 - 0.4) / 0.8));
        c.send = kSend + (1 - kSend) * u * u * (3 - 2 * u);
        c.lit = false;
        c.res = c.m;  // (all of it burnt or on its way out)
      }
      const double cd = cdEx_ * (1 + 0.15 * vt_) * look(lift_, (a - c.evo) * c.kx * kTab);
      const double pp = pBack_ + 2 * ex[i].in * kUnit, d = c.p - pp;
      double q;
      if (d > 0) {
        q = flowInto(d, 2 * cd * cd * c.m * iv, zEx_, c.p);
        const double s = std::min(0.25, q * dt_ / c.m);
        c.p *= 1 - kG * s;
        c.res *= 1 - s;
        c.m *= 1 - s;
      } else {
        const double pu = std::max(2e4, pp);
        // (backwards, the gas meets the valve's sharp side: the flow separates, about half of the area works)
        q = -flowInto(-d, 0.5 * cd * cd * pu / (kR * tEx_), zEx_, pu);
        const double s = std::min(0.25 * c.m + 1e-7, -q * dt_);
        c.p += kG * kR * tEx_ * s * iv;
        c.m += s;
        c.res += s;
      }
      c.qx = zEx_ * q / kUnit;
      ex[i].out += c.send * c.qx;
    } else if (a0 < c.evc && a >= c.evc) seated |= bit;
    // intake valve
    in[i].out = 0.88 * in[i].in;
    if (a > c.ivo && a < c.ivc) {
      const double cd = cdIn_ * (1 + 0.15 * vt_) * look(lift_, (a - c.ivo) * c.ki * kTab);
      const double pp = std::max(5e3, pMan_ + 2 * in[i].in * kUnit), d = pp - c.p;
      double q;
      if (d > 0) {
        q = flowInto(d, 2 * cd * cd * pp / (kR * tIn_), zIn_, pp);
        const double s = std::min(0.25 * c.m + 1e-7, q * dt_);
        // the burnt gas pushed back into the runner comes home early, with fresh air already mixed in
        const double bk = std::min(c.back, 0.6 * s);
        c.back -= bk;
        c.res += bk;
        c.p += kG * kR * (tIn_ * (s - bk) + 700 * bk) * iv;
        c.m += s;
      } else {
        q = -flowInto(-d, 2 * cd * cd * c.m * iv, zIn_, c.p);
        const double s = std::min(0.25, -q * dt_ / c.m);
        c.back = std::min(0.2 * mRef_, c.back + c.res * s);
        c.p *= 1 - kG * s;
        c.res *= 1 - s;
        c.m *= 1 - s;
      }
      in[i].out -= zIn_ * q / kUnit;
    } else if (a0 < c.ivc && a >= c.ivc) {
      seated |= bit << 16;
      c.back *= 0.25;  // (the rest spreads through the manifold)
    }
  }
}

}  // namespace grw
