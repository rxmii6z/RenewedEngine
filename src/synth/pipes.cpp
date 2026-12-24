#include "grw/pipes.h"

#include <algorithm>
#include <cmath>

namespace grw {
namespace {
constexpr double R = 287, P0 = 101325, kPi = 3.14159265358979323846, kLHV = 44e6;
double clampd(double x, double a, double b) { return x < a ? a : x > b ? b : x; }
/** the mass flow through an opening between two waves: M^2 / (2 rho A^2) + Z M = D (exact, always stable) */
double Flow(double D, double Z, double rho, double A) {
  const double k = 1 / (2 * rho * A * A), a = std::fabs(D);
  return 2 * D / (Z + std::sqrt(Z * Z + 4 * k * a));
}
double Orifice(double pr) {
  if (pr < 0.528) return 0.685;
  if (pr >= 1) return 0;
  const double q = (pr - 0.528) / 0.472;
  return 0.685 * std::sqrt(1 - q * q);
}
constexpr int kDeg = 1440;  // tables, half degrees
}  // namespace

void PipeEngine::Tube::init(double len, double mm, double lossK, double dampK, double steepK, double sr) {
  L = len;
  S = kPi * mm * mm / 4e6;
  loss = lossK; damp = dampK; steep = steepK;
  int size = 32;
  while (size < len / 330 * sr * 1.3 + 4) size *= 2;
  a.assign(size_t(size), 0.f);
  b.assign(size_t(size), 0.f);
  mask = size - 1;
  i = 0;
  la = lb = oa = ob = 0;
  set(500, sr);
}
void PipeEngine::Tube::set(double c, double sr) {
  Z = c / S;
  n = clampd(L / c * sr, 1.01, (mask - 2) / 1.25);
}
// the waves that reach the two ends; a crest runs faster than its trough: the front steepens
void PipeEngine::Tube::read() {
  double d = n;
  if (steep > 0) d = std::max(1.01, d * clampd(1 - steep * oa / P0, 0.6, 1.25));
  int k = int(d);
  double f = d - k;
  double x = a[size_t((i - k) & mask)] * (1 - f) + a[size_t((i - k - 1) & mask)] * f;
  la += (x - la) * damp;
  oa = la * loss;
  k = int(n);
  f = n - k;
  x = b[size_t((i - k) & mask)] * (1 - f) + b[size_t((i - k - 1) & mask)] * f;
  lb += (x - lb) * damp;
  ob = lb * loss;
}

void PipeEngine::Reson::init(double f, double q, double sr) {
  const double w = 2 * kPi * f / sr, r = std::exp(-w / 2 / q);
  b1 = 2 * r * std::cos(w);
  b2 = -r * r;
  g = 1 - r;
  y1 = y2 = 0;
}

double PipeEngine::rnd() {
  uint32_t s = seed_;
  s ^= s << 13; s ^= s >> 17; s ^= s << 5;
  seed_ = s;
  return int32_t(s) / 2147483648.0;
}

void PipeEngine::init(const PipeSpec& sp, double sr, uint32_t seed) {
  s_ = sp;
  fs_ = sr; dt_ = 1 / sr;
  seed_ = seed ? seed : 12345;
  const PipeSpec& e = s_;
  n_ = int(e.fire.size());
  // (the constants are the bench's, at 48 kHz)
  k48_ = 48000 / sr;
  auto K = [&](double a) { return a >= 1 ? 1.0 : 1 - std::pow(1 - a, k48_); };
  kTip_ = K(0.55); kZ0_ = K(0.35); kZ1_ = K(0.2); kHp_ = K(0.0022); kAtk_ = K(0.02); kMex_ = K(0.004); kMth_ = K(0.02);
  kTick_ = std::pow(0.985, k48_); kRel_ = std::pow(0.99996, k48_);
  Ap_ = kPi * e.bore * e.bore / 4e6;
  Vs_ = Ap_ * e.stroke / 1000;
  Vd_ = Vs_ * n_;
  Vc_ = Vs_ / (e.cr - 1);
  // the hiss of the jet grows with the square of the flow: right for the bench's two litres, a big engine drowned in it
  jet_ = std::min(1.0, 0.0018 / (Vd_ / e.lines));
  if (jet_ < 1) jet_ *= std::sqrt(jet_);
  jet_ *= e.turbo ? 0.5 : 0.85;  // (a turbine evens out the pulses: the hiss would stand alone)
  tV_.assign(kDeg + 2, 0.f);
  tdV_.assign(kDeg + 2, 0.f);
  const double r = e.stroke / 2000, l = r * 3.4;
  for (int i = 0; i <= kDeg + 1; i++) {
    const double t = i / 2.0 * kPi / 180, s = std::sin(t), q = std::sqrt(l * l - r * r * s * s);
    tV_[size_t(i)] = float(Vc_ + Ap_ * (r + l - r * std::cos(t) - q));
    tdV_[size_t(i)] = float(Ap_ * (r * s + r * r * s * std::cos(t) / q));
  }
  for (int c = 0; c < 2; c++) {
    auto lob = [&](std::vector<float>& T, double o, double f, double A) {
      T.assign(kDeg + 2, 0.f);
      for (int i = 0; i <= kDeg; i++) {
        const double d = i / 2.0;
        if (d > o && d < f) {
          const double x = std::sin(kPi * (d - o) / (f - o));
          T[size_t(i)] = float(A * std::min(1.0, 1.12 * x * x * (1.5 - 0.5 * x)));
        }
      }
    };
    const double* k = e.cam[e.highCam ? c : 0];
    lob(camE_[c], 180 - k[2], 360 + k[3], Ap_ * e.ai * 0.78);
    lob(camI_[c], 360 - k[0], 540 + k[1], Ap_ * e.ai);
  }
  tEO_ = 180 - e.cam[0][2];
  const size_t n = size_t(n_);
  p_.assign(n, P0); V_.assign(n, Vc_); m_.assign(n, 0); fb_.assign(n, 0); mf_.assign(n, 0); th_.assign(n, 0); back_.assign(n, 0);
  bS_.assign(n, 0); bD_.assign(n, 50); bX_.assign(n, 0); Q_.assign(n, 0); pA_.assign(n, 0); fuel_.assign(n, 1); heat_.assign(n, 1);
  burning_.assign(n, 0); lit_.assign(n, 1);
  Vp_ = std::max(0.0015, Vd_ * 0.7);
  At_ = std::max(0.0018, Vd_ * 1.25) * (e.turbo ? 0.8 : 1);
  pm_ = pc_ = P0;
  exT_ = 700; Mex_ = Mth_ = 0; isum_ = 0; thr_ = 0; sumIn_ = 0;
  nc_ = 1 + *std::max_element(e.col.begin(), e.col.end());
  const int nl = e.lines;
  pri_.assign(n, {}); run_.assign(n, {});
  for (size_t c = 0; c < n; c++) {
    pri_[c].init(e.pri[c], e.priD, 0.985, K(0.86), 0.35, sr);
    run_[c].init(e.run[0], e.run[1], 1, K(0.8), 0, sr);
  }
  sec_.assign(size_t(nc_), {});
  for (int c = 0; c < nc_; c++) sec_[size_t(c)].init(e.sec * (1 + 0.13 * c), e.pipe * (nc_ > nl ? 0.78 : 0.92), 0.99, K(0.8), 0.3, sr);
  mid_.assign(size_t(nl), {}); cha_ = chb_ = tail_ = mid_;
  for (int i = 0; i < nl; i++) {
    const double k = 1 + 0.06 * i, d = e.pipe * std::sqrt(e.big) * 1.05;
    const size_t u = size_t(i);
    mid_[u].init(e.mid * k, e.pipe, 0.985, K(0.7), 0.3, sr);
    cha_[u].init(e.chA * k, d, e.wall, K(e.damp), 0, sr);
    chb_[u].init(e.chB * k, d, e.wall, K(std::min(0.8, e.damp * 1.3)), 0, sr);
    tail_[u].init(e.tail * k, e.pipe, 0.99, K(0.82), 0.25, sr);
  }
  for (auto& t : run_) t.set(350, sr);
  body_[0].init(720, 6, sr); body_[1].init(1500, 7, sr); body_[2].init(2900, 6, sr);
  inR_[0].init(150, 2.2, sr); inR_[1].init(420, 2.5, sr); inR_[2].init(1100, 2, sr);
  for (int i = 0; i < 2; i++) rl_[i] = tip_[i] = tm_[i] = 0;
  pI_ = z0_ = z1_ = tick_ = env_ = 0;
  hp_[0] = hp_[1] = hp_[2] = 0;
  blk_ = 0;
  tqAcc_ = tqMean_ = 0; tqN_ = 0;
  temps();
  setPhase(0);
}

void PipeEngine::setPhase(double deg) {
  theta_ = std::fmod(deg + 7200, 720.0);
  for (size_t c = 0; c < size_t(n_); c++) {
    const double t = th_[c] = std::fmod(1440 + theta_ - s_.fire[c], 720.0);
    V_[c] = tV_[size_t(t * 2)];
    p_[c] = P0;
    m_[c] = P0 * V_[c] / (R * 320);
    burning_[c] = 0;
  }
}

void PipeEngine::temps() {
  auto c = [](double T) { return std::sqrt(1.33 * R * std::max(260.0, T)); };
  const double t = exT_;
  for (auto& x : pri_) x.set(c(t), fs_);
  for (auto& x : sec_) x.set(c(t * 0.95), fs_);
  for (auto& x : mid_) x.set(c(ctl_.midK), fs_);
  for (auto& x : cha_) x.set(c(0.6 * ctl_.midK + 0.4 * ctl_.tailK), fs_);
  for (auto& x : chb_) x.set(c(0.4 * ctl_.midK + 0.6 * ctl_.tailK), fs_);
  for (auto& x : tail_) x.set(c(ctl_.tailK), fs_);
  exT0_ = t;
}

// the control unit: every 32 samples
void PipeEngine::block() {
  const PipeSpec& e = s_;
  const double dt = 32 * dt_ / k48_, rpm = ctl_.rpm, g = clampd(ctl_.gas, 0, 1);
  const double fr = 0.62 + (e.diesel ? 0.35 : 0) + rpm * 9e-5 + rpm * rpm * 1.15e-8;  // its friction (bar)
  const bool near = g < 0.03 && rpm < e.idle * 1.5;
  // the idle's air: as much as this engine needs to turn over on its own (a wild cam needs more)
  if (near && tqMean_ != 0) {
    const double err = clampd(fr - tqMean_ / (Vd_ * 1e5 / (4 * kPi)), -1, 1);
    isum_ = e.diesel ? clampd(isum_ + err * dt * 0.25, -0.1, 0.4) : clampd(isum_ + err * dt * 0.02, -0.0055, 0.03);
  }
  idleSpark_ = near ? -12 : 0;
  const double idleA = e.diesel ? 1 : clampd(0.0092 + isum_ + std::max(0.0, rpm - 1200) * 1.1e-6, 0.003, 0.06);
  const double want = e.diesel ? 1 : idleA + (1 - idleA) * (g < 0.999 ? std::pow(g, 1.7) : 1);
  thr_ += (want - thr_) * std::min(1.0, dt * 45);
  dfuel_ = e.diesel ? clampd((g > 0.02 ? 0.06 + g * 0.94 : 0) + (rpm < e.idle * 1.5 ? 0.14 + isum_ : 0), 0, 1) : 0;
  phi_ = g > 0.8 ? 1.12 : 1;
  pc_ = P0 * ctl_.air * (1 + clampd(ctl_.boost, -0.4, 3));
  temps();
}

// the cylinders, between the exhaust runners and the intake runners; returns the gas's torque
double PipeEngine::cylinders_() {
  const PipeSpec& e = s_;
  const int cm = e.highCam && ctl_.high ? 1 : 0;
  const float *I = camI_[cm].data(), *E = camE_[cm].data(), *tV = tV_.data(), *tdV = tdV_.data();
  const bool dl = e.diesel;
  const double dt = dt_, rpm = ctl_.rpm, Ti = ctl_.Ti, hw = std::sqrt(0.3 + rpm / 3000);
  theta_ += ctl_.dth;
  if (theta_ >= 720) theta_ -= 720;
  double tq = 0, sumIn = 0, dpB = 0;
  opened = 0;
  for (size_t c = 0; c < size_t(n_); c++) {
    double th = theta_ - e.fire[c];
    if (th < 0) th += 720;
    const double u = th * 2;
    const int i = int(u);
    const double f = u - i, V = tV[i] + (tV[i + 1] - tV[i]) * f, o = th_[c];
    th_[c] = th;
    if (th >= tEO_ && o < tEO_) opened |= 1u << c;
    double p = p_[c], m = m_[c], fb = fb_[c];
    const double g = burning_[c] ? 1.29 : fb > 0.5 ? 1.28 : 1.36, x = V_[c] / V - 1;
    V_[c] = V;
    const double p1 = p;
    p *= 1 + g * x * (1 + (g - 1) * 0.5 * x);
    double T = p * V / (m * R);
    // the spark (or the injection)
    const double s0 = bS_[c], tt = th > 360 ? th - 720 : th, oo = o > 360 ? o - 720 : o;
    if (tt >= s0 && oo < s0 && tt - oo < 40 && !burning_[c]) {
      const double air = m * (1 - fb);
      if (dl) mf_[c] = fuel_[c] > 0 ? std::min(fuel_[c] * dfuel_ * Vs_ * 2.25 * 1.16 / 21.5, air / 18.5) : 0;
      const bool ok = (dl || (ctl_.spark && lit_[c])) && mf_[c] > (dl ? 0 : air * 0.045) && mf_[c] > 1e-9 && (dl ? T > 540 : fb < 0.5 + 0.08 * rnd());
      if (ok) {
        burning_[c] = 1;
        bX_[c] = 0;
        const double q = std::min(mf_[c], air / (dl ? 15.5 : 14.7));
        Q_[c] = q * kLHV * (dl ? 0.95 : e.turbo ? 0.84 : 0.95) * heat_[c] * (1 + (dl ? 0.015 : 0.025) * rnd());
        bD_[c] *= 1 + (0.05 + fb * 0.35) * rnd();
      }
      mf_[c] = 0;  // (unlit, it is the afterfire's: engine_synth.cpp)
    }
    if (burning_[c]) {
      const double y = (tt - s0) / bD_[c];
      double xb;
      if (dl) {
        const double a = std::min(1.0, y * 6), pm = 0.10 + 0.16 * (1 - dfuel_);
        xb = pm * a * a * (3 - 2 * a) + (1 - pm) * (1 - std::exp(-4.2 * y * std::sqrt(std::max(0.0, y))));
      } else xb = 1 - std::exp(-5 * y * y * y);
      if (y > 1.25) { burning_[c] = 0; xb = 1; }
      const double d = std::max(0.0, xb - bX_[c]);
      bX_[c] = std::max(xb, bX_[c]);
      p += 0.29 / V * Q_[c] * d;
      fb = burning_[c] ? std::max(fb, 0.5 + 0.5 * xb) : 1;
    }
    // heat to the walls
    T = p * V / (m * R);
    const double pb = std::sqrt(p / P0), h = 210 * pb * std::sqrt(pb) * hw, Aw = 2 * Ap_ + 4 * V / (e.bore / 1000);
    p -= 0.3 / V * h * Aw * (T - 440) * dt;
    // exhaust valve
    const double ae = E[i];
    const Tube& pr = pri_[c];
    const double b = pr.ob;
    double M = 0;
    if (ae > 1e-7) {
      const double D = p - P0 - 2 * b;
      M = Flow(D, pr.Z, D > 0 ? p / (R * T) : P0 / (R * exT_), ae);
      M = std::min(M, std::min(ae * p * 0.0404 / std::sqrt(T), m * 0.2 / dt));
      M *= 1 + 0.05 * rnd();
      const double dm = M * dt;
      if (M > 0) {
        exT_ += (T * 0.93 - exT_) * dm * 9 / (Vd_ * 500);
        p -= g * R * T * dm / V;
      } else {
        p -= 1.33 * R * exT_ * dm / V;
        fb = (fb * m - dm) / (m - dm);
      }
      m -= dm;
    }
    pA_[c] = b + pr.Z * M;
    // intake valve
    const double ai = I[i];
    Tube& ru = run_[c];
    const double a = ru.oa;
    double Mi = 0;
    if (ai > 1e-7) {
      const double D = P0 + 2 * a - p;
      Mi = Flow(D, ru.Z, D > 0 ? std::max(3e4, P0 + a) / (R * Ti) : p / (R * T), ai);
      const double pu = D > 0 ? std::max(2e4, P0 + 2 * a) : p, mx = ai * pu * 0.0404 / std::sqrt(D > 0 ? Ti : T);
      Mi = clampd(Mi, -mx, mx);
      double dm = Mi * dt;
      if (dm < -m * 0.2) { dm = -m * 0.2; Mi = dm / dt; }
      if (dm > 0) {
        double br = 0;
        if (back_[c] > 0) { br = std::min(dm, back_[c]); back_[c] -= br; }
        fb = (fb * m + br) / (m + dm);
        if (!dl) mf_[c] += (dm - br) / 14.7 * phi_ * fuel_[c];
        m += dm;
        p += 1.38 * R * Ti * dm / V;
      } else {
        back_[c] -= dm * fb;
        m += dm;
        p += g * R * T * dm / V;
      }
    }
    const double wb = a - ru.Z * Mi, af = (pm_ - P0) * 0.965 - ru.ob * 0.93;
    sumIn += (af - ru.ob) / ru.Z;
    ru.write(af, wb);
    // the next spark
    if (th >= 560 && o < 560) {
      const double d = e.burn * (0.86 + 0.28 * rpm / e.red) * (1 + 1.1 * std::max(0.0, fb - 0.06));
      bD_[c] = dl ? 62 + 14 * dfuel_ : d;
      const double over = std::max(0.0, m * R * 330 / (Vs_ * P0) - 1.05);
      bS_[c] = dl ? -7 - rpm / 700 : 9 - 0.55 * d - idleSpark_ + over * 11 + ctl_.retard;
    }
    p_[c] = p = std::max(p, 5000.0);
    m_[c] = std::max(m, 1e-7);
    fb_[c] = clampd(fb, 0, 1);
    tq += (p - P0) * (tdV[i] + (tdV[i + 1] - tdV[i]) * f);
    dpB += (p - p1) * (burning_[c] ? 1 : 0.12);
  }
  sumIn_ = sumIn;
  dpB_ = dpB / k48_;
  return tq;
}

void PipeEngine::exhaust() {
  const PipeSpec& e = s_;
  const int nl = e.lines;
  double pj[2] = {}, sy[2] = {};
  for (size_t c = 0; c < size_t(n_); c++) {
    const Tube& t = pri_[c];
    const int k = e.col[c];
    pj[k] += t.oa / t.Z;
    sy[k] += 1 / t.Z;
  }
  for (int c = 0; c < nc_; c++) {
    const Tube& t = sec_[size_t(c)];
    pj[c] = 2 * (pj[c] + t.ob / t.Z) / (sy[c] + 1 / t.Z);
  }
  for (size_t c = 0; c < size_t(n_); c++) { Tube& t = pri_[c]; t.write(pA_[c], pj[e.col[c]] - t.oa); }
  double Mt = 0;
  if (nl == 1) {  // the collectors meet: at the turbine, or at the catalytic converter
    double s = 0, y = 0;
    for (const Tube& t : sec_) { s += t.oa / t.Z; y += 1 / t.Z; }
    const double Z1 = 1 / y, a = s * Z1;
    Tube& mid = mid_[0];
    const double b2 = mid.ob, D = 2 * a - 2 * b2;
    const double A = e.turbo ? e.turbine * (1 + ctl_.gate) * (e.diesel ? clampd(Mex_ / 0.075, 0.3, 1) : 1) : mid.S * 0.8;
    const double M = Mt = Flow(D, Z1 + mid.Z, std::max(3e4, P0 + a) / (R * exT_), A), pc = 2 * a - Z1 * M;
    for (size_t c = 0; c < sec_.size(); c++) { Tube& t = sec_[c]; t.write(pj[c] - t.ob, pc - t.oa); }
    mid.write(b2 + mid.Z * M, 0);
  } else {
    Tube &s0 = sec_[0], &s1 = sec_[1], &m0 = mid_[0], &m1 = mid_[1];
    const double x = e.cross, q = 0.5 * (s0.oa + s1.oa + m0.ob + m1.ob);
    auto mx = [x](double a, double b) { return a + (b - a) * x; };
    const double f0 = mx(s0.oa, q - m0.ob), f1 = mx(s1.oa, q - m1.ob), r0 = mx(m0.ob, q - s0.oa), r1 = mx(m1.ob, q - s1.oa);
    s0.write(pj[0] - s0.ob, r0 * 0.97);
    s1.write(pj[1] - s1.ob, r1 * 0.97);
    m0.write(f0 * 0.97, 0);
    m1.write(f1 * 0.97, 0);
  }
  Mex_ += (std::max(0.0, Mt) - Mex_) * kMex_;
  for (size_t l = 0; l < size_t(nl); l++) {
    Tube &m = mid_[l], &a = cha_[l], &d = chb_[l], &t = tail_[l];
    double j = 2 * (m.oa / m.Z + a.ob / a.Z) / (1 / m.Z + 1 / a.Z);
    m.b[size_t((m.i - 1) & m.mask)] = float(j - m.oa);
    const double wa = j - a.ob, rc = e.baffle, tr = 1 - rc;  // the wall between its two chambers
    const double fa = a.oa * tr + d.ob * rc, ra = d.ob * tr + a.oa * rc;
    a.write(wa, ra);
    j = 2 * (d.oa / d.Z + t.ob / t.Z) / (1 / d.Z + 1 / t.Z);
    d.write(fa, j - d.oa);
    rl_[l] += (t.oa - rl_[l]) * kTip_;
    const double r = -0.94 * rl_[l];
    t.write(j - t.ob, r);
    const double M = (t.oa - r) / t.Z;
    tip_[l] = (M - tm_[l]) / k48_;
    tm_[l] = M;
  }
}

void PipeEngine::sample(double& ex, double& in, double& mech) {
  const PipeSpec& e = s_;
  if (blk_-- <= 0) { blk_ = std::max(1, int(32 / k48_)) - 1; block(); }
  for (Tube& t : pri_) t.read();
  for (Tube& t : run_) t.read();
  for (Tube& t : sec_) t.read();
  for (size_t l = 0; l < mid_.size(); l++) { mid_[l].read(); cha_[l].read(); chb_[l].read(); tail_[l].read(); }
  const double tq = cylinders_();
  exhaust();
  // the plenum and the throttle
  {
    const double pu = pc_, dP = pu - pm_, up = std::max(pu, pm_), dn = std::min(pu, pm_);
    double M = (dP > 0 ? 1 : -1) * At_ * thr_ * up / 293.2 * Orifice(dn / up);
    const double cap = std::fabs(dP) * Vp_ / (86000 * dt_) * 0.3;
    M = clampd(M, -cap, cap);
    pm_ = std::max(1e4, pm_ + 86000 * 1.25 * (M - sumIn_) * dt_ / Vp_);
    Mth_ += (M - Mth_) * kMth_;
  }
  const double w = ctl_.rpm * kPi / 30;
  work = tq * w * dt_;
  tqAcc_ += tq;
  tqN_++;
  if (theta_ < tqLast_) { tqMean_ = tqAcc_ / tqN_; tqAcc_ = 0; tqN_ = 0; }
  tqLast_ = theta_;

  // ---- what is heard
  const double n1 = rnd(), inT = ctl_.inside;
  z0_ += (n1 - z0_) * kZ0_;
  const double jn = (n1 - z0_) * 0.02 * e.damp * jet_;
  double e0 = tip_[0] + jn * tm_[0] * tm_[0] * 9;
  if (e.lines > 1) e0 = 0.5 * (e0 + tip_[1] + jn * tm_[1] * tm_[1] * 9);
  const double dI = (sumIn_ - pI_) / k48_;
  pI_ = sumIn_;
  double inn = inR_[0].run(dI) * 5 + inR_[1].run(dI) * 6 + inR_[2].run(dI) * 4 + dI * 0.25;
  inn *= (0.12 + 0.88 * std::min(1.0, thr_ * 1.3)) * (e.turbo ? 0.3 : 1) * (e.diesel ? 0.4 : 1) * e.intake;
  z1_ += (n1 - z1_) * kZ1_;
  inn += z1_ * std::fabs(Mth_) * 0.012;
  tickDeg_ += ctl_.dth;
  if (tickDeg_ >= 90) { tickDeg_ -= 90; tick_ += 0.25 + ctl_.rpm * 4e-5; }
  tick_ *= kTick_;
  const double mx = dpB_ * 1e-7 * (e.diesel ? 1.5 : 1) + tick_ * n1 * 0.004;
  const double me = body_[0].run(mx) * 7 + body_[1].run(mx) * 8 + body_[2].run(mx) * 7;
  double v[3] = {e0 * 7.2 * (1 - 0.5 * inT), inn * 0.85 * (0.62 + 0.88 * inT), me * 0.055 * (0.5 + 0.25 * inT)}, sum = 0;
  for (int i = 0; i < 3; i++) { hp_[i] += (v[i] - hp_[i]) * kHp_; v[i] -= hp_[i]; sum += v[i]; }
  // the compressor: a quiet idle comes up, as the ear does it, and the loudest cracks round off
  const double pk = std::fabs(sum);
  env_ = pk > env_ ? env_ + (pk - env_) * kAtk_ : env_ * kRel_;
  double gn = 0.55 * std::pow(env_ + 0.003, -0.65);
  const double y = pk * gn;
  if (y > 1e-4) gn *= std::tanh(y) / y;
  ex = v[0] * gn; in = v[1] * gn; mech = v[2] * gn;
}

}  // namespace grw
