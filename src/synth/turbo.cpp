// RenewedEngine: the turbocharger (see grw/turbo.h).
#include "grw/turbo.h"

#include <algorithm>
#include <cmath>

#include "grw/dsp.h"

namespace grw {

namespace {
constexpr double kSing = 0.34, kHiss = 0.1;  // a surge's note and its hiss
constexpr double kGRT = 1.4 * 287 * 320;  // gamma R T of the charge air (after the intercooler)
double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
double sstep(double e0, double e1, double x) {
  const double t = clamp01((x - e0) / (e1 - e0));
  return t * t * (3 - 2 * t);
}
}  // namespace

void Turbo::BP::set(double fc, double q, double sr) {
  const double g = std::tan(kPi * std::min(fc, sr * 0.45) / sr);
  k = 1 / q;
  a1 = 1 / (1 + g * (g + k));
  a2 = g * a1;
  a3 = g * a2;
}
double Turbo::BP::tick(double v0) {
  const double v3 = v0 - ic2;
  const double v1 = a1 * ic1 + a2 * v3;
  const double v2 = ic2 + a2 * ic1 + a3 * v3;
  ic1 = 2 * v1 - ic1;
  ic2 = 2 * v2 - ic2;
  return v1;
}

// the band's noise with its random swells mostly taken out: a hoarse note of a steady level, about 1 (the band-pass and
// the low-pass are a quarter turn apart, so together they give its envelope)
double Turbo::BP::voiced(double v0) {
  const double v3 = v0 - ic2;
  const double v1 = a1 * ic1 + a2 * v3;
  const double v2 = ic2 + a2 * ic1 + a3 * v3;
  ic1 = 2 * v1 - ic1;
  ic2 = 2 * v2 - ic2;
  return v1 / (0.05 + std::sqrt(v1 * v1 + v2 * v2));
}

double Turbo::rnd() {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return double(rng_) / 2147483648.0 - 1;
}

void Turbo::init(const TurboSpec& s, double sr, uint32_t seed) {
  s_ = s;
  sr_ = sr;
  rng_ = seed | 1;
  n_ = std::max(1, std::min(2, s.count));
  unitK_ = 1 / std::sqrt(double(n_));  // two smaller turbos are not twice as loud as one
  amp_ = 2.6 * s.gain;
  // the shaft's own whistle (its unbalance): faint on a balanced car turbo, clear on a truck's big wheels
  toneK_ = 0.05;
  syncK_ = s.diesel ? 0.018 : 0.0025;
  s_.spoolRpm = std::min(s_.spoolRpm, 0.9 * s_.redline);
  atmo_ = s_.valve == "atmo";
  hasValve_ = !s_.diesel && s_.valve != "none";
  extGate_ = s_.gate == "external";
  const double per = s_.dispL / n_;
  const double ind = std::max(30.0, std::min(100.0, s_.inducerMm > 0 ? s_.inducerMm : 46 * std::sqrt(per / 2) * (s_.diesel ? 1.08 : 1)));
  indMm_ = ind;
  vB = (s_.pipingL > 0 ? s_.pipingL : 3 + 2.5 * s_.dispL) / 1000;
  // the compressor is matched to the engine: its design flow is the engine at the redline and full boost
  const double pbMax = kP0 + s_.boostBar * 1e5;
  mDesign = pbMax / (kR * kTb) * (s_.dispL / 1000) * s_.redline / 120 * 0.9 / n_;
  dpPk = std::max(1.2, 1.6 * s_.boostBar + 0.6) * 1e5;  // the map's peak at the top speed, above the target
  aBov = kPi / 4 * std::pow(atmo_ ? 0.03 : 0.028, 2);
  for (int i = 0; i < 2; i++) {
    Unit& u = u_[i];
    u = Unit{};
    u.rEx = 0.5 * 1.45 * ind / 1000;  // exducer (wheel tip), 1.45 x the inducer
    u.rT = 0.9 * u.rEx;
    u.Ac = 0.8 * kPi / 4 * (ind / 1000) * (ind / 1000);
    u.Lc = 1.2 + 0.01 * ind;  // the duct: from the air filter through the wheel to the charge pipes
    u.wMax = uMax / u.rEx;
    // the rotor: the aluminium compressor wheel and the far heavier nickel-alloy turbine wheel on their shaft
    // (a 47 mm recording's whistle falls from 7.7 to 3.1 kHz in 1.2 s of flutter: a lighter rotor than first set)
    u.J = 0.8e-4 * std::pow(ind / 46, 5) * (i ? 1.05 : 0.97);  // two wheels are never quite the same
    u.mPk = mDesign / 1.15;  // surge flow at the top speed: the redline point sits to its right
    // shaft orders of a supersonic inducer: each blade a little different, so each wheel its own set
    for (int k = 1; k <= 24; k++) {
      const double g = std::exp(0.7 * (rnd() + rnd() + rnd()) * 0.577);
      u.order[k] = g / (1 + 0.12 * k);
    }
  }
  bovA.set(2500, 1.2, sr_);
  bovA2.set(5000, 0.8, sr_);
  bovS.set(5000, 1.5, sr_);
  bovB.set(5500, 0.9, sr_);
  bovC.set(7000, 0.7, sr_);
  boxA_ = 1 - std::exp(-2 * kPi * 1800 / sr_);
  popA_ = 1 - std::exp(-2 * kPi * 300 / sr_);
  hoodA_ = 1 - std::exp(-2 * kPi * 7000 / sr_);
  surgeAtk_ = 1 - std::exp(-1 / (0.008 * sr_));
  surgeRel_ = 1 - std::exp(-1 / (0.012 * sr_));
  singAtk_ = 1 - std::exp(-1 / (0.008 * sr_));
  singRel_ = 1 - std::exp(-1 / (0.024 * sr_));
  chuffA_ = 1 - std::exp(-2 * kPi * 150 / sr_);
  jitA_ = 1 - std::exp(-2 * kPi * 120 / sr_);
  gateF.set(extGate_ ? 3200 : 2200, extGate_ ? 1.0 : 0.8, sr_);
  recLp.set(1100, 0.7, sr_);
  for (Unit& u : u_) {
    u.rush.set(1800, 0.7, sr_);
    u.stall.set(850, 1.0, sr_);
    u.surge.set(6000, 0.6, sr_);
    // the inlet pipe's own note, which every "tu" is sung on: a longer, wider pipe on a bigger wheel, and no two alike
    u.f0 = 640 * std::sqrt(46 / ind) * (1 + 0.06 * rnd());
    u.sing[0].set(u.f0, 3, sr_);
    u.sing[1].set(2.6 * u.f0, 4, sr_);
    u.singT[0].set(u.f0, 1.6, sr_);
    u.singT[1].set(2.6 * u.f0, 2, sr_);
    u.tip.set(4000, 2.5, sr_);
    u.tick.set(6500, 0.6, sr_);
  }
  tickDecay_ = std::exp(-1 / (0.004 * sr_));
  // the turbine housing's size (its A/R: how much back pressure a given flow builds, so how hard the gas spins the
  // wheel): full throttle at spoolRpm makes ~90 % of the target boost
  double lo = 0.05, hi = 40;
  for (int it = 0; it < 12; it++) {
    const double k = std::sqrt(lo * hi);
    kT = k / (mDesign * mDesign);
    reset();
    setEngine(s_.spoolRpm, 1, tDesign(), 1);
    settle(2.0);
    if (boost() < 0.9) lo = k; else hi = k;
  }
  kT = std::sqrt(lo * hi) / (mDesign * mDesign);
  reset();
}

void Turbo::reset() {
  pb_ = kP0;
  bovX = bovV = mBov = dpbS = 0;
  seqOn_ = ccvOpen_ = false;
  for (int i = 0; i < 2; i++) {
    Unit& u = u_[i];
    u.w = 0.12 * u.wMax;
    u.mc = u.mcPrev = 0;
    u.gate = 0;
    u.share = s_.sequential ? (i ? 0 : 1) : 1.0 / n_;
    u.zr = 1; u.zi = 0; u.whinePh = 0;
    u.chuff = u.mt = u.mwg = u.c0 = u.loadT = u.buzz = 0;
    u.fwdPk = u.tickA = u.tickEnv = u.surgeEnv = u.singA = u.singEnv = u.surging = 0;
    u.armed = true;
    u.tip.ic1 = u.tip.ic2 = u.rush.ic1 = u.rush.ic2 = u.stall.ic1 = u.stall.ic2 = 0;
  }
  bovA.ic1 = bovA.ic2 = bovB.ic1 = bovB.ic2 = gateF.ic1 = gateF.ic2 = recLp.ic1 = recLp.ic2 = 0;
  chuffLp = 0;
  tick_ = 15;  // (the first sample runs control and voice)
}

void Turbo::settle(double seconds) {
  const double dt = 1.0 / 1000;
  for (double t = 0; t < seconds; t += dt) control(dt, false);
}

// pressure rise of a compressor (Pa) at its shaft speed and flow: Moore-Greitzer's cubic, scaled by the tip speed
// squared (pressure) and its power 1.4 (flow: the surge line leans left at low speeds, as on a real map); reversed
// flow meets the wheel as a resistance
// (un: the tip speed's share of its maximum, un14: its power 1.4)
double Turbo::dpComp(const Unit& u, double mc, double un, double un14) const {
  const double P0 = 0.62 * dpPk, H = 0.19 * dpPk;
  const double loss = mc * mc / (2 * kRho0 * u.Ac * u.Ac);
  if (mc >= 0) {
    const double W = std::max(1e-5, 0.5 * u.mPk * un14);
    const double x = std::min(3.0, mc / W - 1);
    return un * un * (P0 + H * (1 + 1.5 * x - 0.5 * x * x * x)) - 0.5 * loss;
  }
  return un * un * P0 + 2 * loss;
}

void Turbo::control(double dt, bool sound) {
  const double rho = pb_ / (kR * kTb);
  const double Qe = s_.dispL / 1000 * std::max(0.0, rpm_) / 120 * 0.9;
  const double mapR = s_.diesel ? 1 : std::max(0.05, std::min(1.0, mapR_));
  const double mEng = rho * Qe * mapR;
  // (a diesel's control asks its boost from the fuel it injects: off the fuel it opens the gate or the vanes, and
  // the turbo winds down instead of feeding itself on the engine's pumped air)
  // (a petrol engine's control likewise asks for boost only as the pedal goes down: cruising, the gate stands open;
  // with the throttle shut it lets go, and the actuator's spring alone holds the gate: shut while the turbo runs down)
  const double tgtK = s_.diesel ? 0.1 + 0.9 * clamp01(fuel_)
                                : std::max(0.05 + 0.95 * clamp01((mapR - 0.6) / 0.35), clamp01((0.35 - mapR) / 0.1));
  const double tgt = s_.boostBar * 1e5 * tgtK;
  // relief valve: a piston between the charge pressure and the manifold's, on a spring; it bounces on its seat
  mBov = 0;
  if (hasValve_) {
    const double dP = pb_ * (1 - mapR);
    // (the manifold's vacuum holds it open after the charge has gone: it vents what the spinning wheel still
    // pumps, the long hiss of a lift)
    const double xT = clamp01((dP - 0.6e5) / 0.15e5);
    const double wv = 2 * kPi * 32, z = 0.3;
    bovV += (wv * wv * (xT - bovX) - 2 * z * wv * bovV) * dt;
    bovX += bovV * dt;
    if (bovX < 0) { bovX = 0; if (bovV < 0) bovV = -0.35 * bovV; }
    if (bovX > 1) { bovX = 1; if (bovV > 0) bovV = 0; }
    mBov = bovX * 0.75 * aBov * std::sqrt(2 * rho * std::min(std::max(0.0, pb_ - kP0), 0.9e5));
  }
  // sequential: the second turbo comes in high and loaded, and stays in through a shift; its exhaust valve
  // pre-spins it first, and its outlet valve opens only once it has caught up with the first (shut, it would drain
  // the charge back through a wheel too slow to hold it)
  if (s_.sequential && n_ == 2) {
    if (rpm_ > 4500 && mapR > 0.7) seqOn_ = true;
    else if (rpm_ < 3800 || mapR < 0.25) seqOn_ = false;
    if (!seqOn_) ccvOpen_ = false;
    else if (u_[1].w > 0.85 * u_[0].w) ccvOpen_ = true;
    const double t2 = seqOn_ ? 0.5 : 0;
    u_[1].share += (t2 - u_[1].share) * std::min(1.0, dt / 0.25);
    u_[0].share = 1 - u_[1].share;
  }
  const double mExh = mEng * (1 + fuel_ / 14.5);
  double sumMc = 0;
  for (int i = 0; i < n_; i++) {
    Unit& u = u_[i];
    // wastegate: its actuator opens the gate as the charge pressure passes ~85 % of the target
    const double gT = clamp01((pb_ - kP0 - 0.8 * tgt) / (0.4 * tgt + 0.05e5));
    u.gate += (gT - u.gate) * std::min(1.0, dt / 0.01);
    const double me = mExh * u.share;
    u.mt = me * (1 - 0.97 * u.gate);
    u.mwg = me - u.mt;
    // turbine: spouting speed of the gas over its expansion, impulse wheel (torque falls as the wheel catches up)
    // (the back pressure grows with the gas volume: its mass flow squared times its temperature)
    const double prT = std::min(4.5, 1 + kT * u.mt * u.mt * std::max(300.0, egt_) / tDesign());
    u.c0 = std::sqrt(2 * 1150 * std::max(300.0, egt_ - 40) * (1 - std::pow(prT, -0.248)));
    double tauT = 1.5 * u.mt * (u.c0 - u.w * u.rT) * u.rT;
    if (tauT < 0) tauT *= 0.1;  // a wheel faster than the gas: the thin flow drags it a little
    // compressor: the work it gives the air it moves (its pressure ratio, at an efficiency that falls away from the
    // design flow), plus the churning of a stalled or reversed flow; bearings and windage
    const double U = u.w * u.rEx;
    const double un = U / uMax, un14 = std::pow(un, 1.4);
    double pC;
    {
      const double phi = u.mc / (u.mPk * un14 + 1e-4);  // 1 = surge line, ~1.5 = best, ~2 = choke
      const double eta = std::max(0.35, 0.74 * (1 - 0.35 * (phi - 1.5) * (phi - 1.5)));
      const double pr = 1 + std::max(0.0, std::min(pb_ - kP0, dpComp(u, u.mc, un, un14))) / kP0;  // what the wheel itself gives
      pC = u.mc > 0 ? u.mc * 1005 * 300 * (std::pow(pr, 0.2857) - 1) / eta : 0;
      pC += 0.03 * std::fabs(u.mc) * U * U * (u.mc < 0 ? 2 : phi < 1 ? 1 + (1 - phi) : 1);
    }
    const double tauC = pC / std::max(50.0, u.w);
    const double tauF = u.J * u.w / 6.0;
    if (i == 0) { dbgT = tauT; dbgC = tauC; dbgF = tauF; }
    u.w = std::max(0.0, std::min(1.2 * u.wMax, u.w + (tauT - tauC - tauF) / u.J * dt));
    u.mcPrev = u.mc;
    if (s_.sequential && i == 1 && !ccvOpen_) u.mc *= 1 - std::min(1.0, dt / 0.01);
    else {
      // the duct's air: linearly implicit where the characteristic falls (stiff near choke), explicit where it
      // rises (the surge region, whose instability is the physics)
      const double k = u.Ac / u.Lc, dpb0 = pb_ - kP0, eps = 1e-4 + 1e-3 * std::fabs(u.mc);
      const double f0 = k * (dpComp(u, u.mc, un, un14) - dpb0), f1 = k * (dpComp(u, u.mc + eps, un, un14) - dpb0);
      const double jac = (f1 - f0) / eps;
      u.mc += jac < 0 ? dt * f0 / (1 - dt * jac) : dt * f0;
    }
    sumMc += u.mc;
    if (sound) {
      // the surge's reversals, step by step (what only colours the sound: see voice)
      // (a reversal's noise is its energy: the flow pushed back against the pressure the wheel can still hold, so it
      // falls with the wheel's speed squared and a slow wheel's surges are only breaths)
      // (the air rushing back is a jet through the blades: its noise grows far faster than its flow, so a reversal
      // is loud and short and the refill between two is quiet)
      const double rv = std::min(2.0, 3 * std::max(0.0, -u.mc) / u.mPk);
      // (between two reversals the wheel refills the pipes at a high flow near its stall: a breath ~14 dB under them)
      u.surging *= 1 - std::min(1.0, dt / 0.25);
      u.surgeA = std::max(0.5 * rv * rv, 0.1 * u.surging) * 2.2 * un * un;
      // (the pipe sings as long as the air runs backwards through it, and faintly while it fills again)
      u.singA = std::max(std::min(1.0, 1.6 * rv) * (1 + 0.15 * u.vary), 0.12 * u.surging) * std::pow(un, 1.5);
      // the "t" of each reversal: the flow collapsing at once sends a pressure step up the inlet, as loud as the
      // forward flow it stopped and the pressure the wheel held
      if (u.mc > 0) u.fwdPk = std::max(u.fwdPk, u.mc / u.mPk);
      if (u.armed && u.mc < -0.05 * u.mPk) {
        u.tickA = std::min(1.5, u.fwdPk) * un * un;
        u.surging = 1;
        u.vary = rnd();  // (no two reversals are quite the same)
        u.armed = false;
        u.fwdPk = 0;
      } else if (!u.armed && u.mc > 0.3 * u.mPk) u.armed = true;
      u.chuff = (u.mc - u.mcPrev) / dt * std::min(1.0, 2 * un * un);  // (the pressure behind it: the wheel's speed squared)
    }
  }
  const double dpb = kGRT / vB * (sumMc - mEng - mBov);
  dpbS += (dpb - dpbS) * std::min(1.0, dt / 0.05);
  pb_ += dpb * dt;
  pb_ = std::max(0.3 * kP0, std::min(4 * kP0, pb_));
  if (sound) {
    bovPop_ = (mBov - mBovPrev_) / dt;
    mBovPrev_ = mBov;
  }
}

// what the sound needs of the state: levels and filters, every 16 samples (3 kHz; the flow itself runs every 4)
void Turbo::voice(double dt) {
  for (int i = 0; i < n_; i++) {
    Unit& u = u_[i];
    const double U = u.w * u.rEx, un = U / uMax, un14 = std::pow(un, 1.4);
    const double pk = u.mPk * un14 + 1e-4;
    u.loadT = clamp01(u.mc / pk / 1.5);
    const double cax = u.mc / (kRho0 * u.Ac);
    const double mRel = std::sqrt(std::pow(0.69 * U, 2) + cax * cax) / 340;
    u.buzz = sstep(0.92, 1.12, mRel);
    u.rushA = std::min(2.0, std::pow(std::fabs(cax) / 150, 2)) * (0.3 + 0.7 * un);
    u.rush.set(400 + 2600 * un, 0.9, sr_);
    u.stallA = clamp01(1 - u.mc / (0.7 * pk)) * un * un;
    // (the shaft never spins quite evenly: the gas pulses and the bearings' oil film make it wander a few tenths of
    // a percent, so its tones are never pure)
    u.fm += (rnd() - u.fm) * std::min(1.0, dt / 0.03);
    const double fs = u.w / (2 * kPi) * (1 + 0.004 * u.fm + 0.004 * (pulse_ - 0.37));
    u.rc = std::cos(2 * kPi * fs / sr_);
    u.rs = std::sin(2 * kPi * fs / sr_);
    const double m = std::sqrt(u.zr * u.zr + u.zi * u.zi);
    if (m > 0) { u.zr /= m; u.zi /= m; }
    // tip clearance noise: a broad hump under the blade passing (~3-5.5 kHz on a car's turbo), with the load
    u.tip.set(std::max(2500.0, std::min(6500.0, 0.4 * s_.bladesFull * fs)), 1.4, sr_);
    u.tcnA = std::pow(un, 2.5) * (0.3 + 0.7 * u.loadT);
    // the blades' whistle: what recordings show as "the turbo" is the full blades' passing, 3 to 8 kHz as the wheel
    // spools or runs down, then it climbs out of hearing and leaves the rush
    u.toneA = std::pow(un, 1.3) * (0.4 + 0.6 * u.loadT);
    // a surge's note: the pipe's, gliding down as the wheel slows and within each "tu" as the slug of air runs out
    {
      const double f = u.f0 * (1 + 0.05 * u.vary) * (0.5 + 0.5 * un) * (0.9 + 0.2 * std::min(1.0, u.singEnv / (std::pow(un, 1.5) + 0.02)));
      u.sing[0].set(f, 3, sr_);
      u.sing[1].set(2.6 * f, 4, sr_);
      u.singT[0].set(f, 1.6, sr_);
      u.singT[1].set(2.6 * f, 2, sr_);
    }
    // the turbo's whistle: the shaft's own frequency (0.5-2.5 kHz on a car's turbo) and its second order, from the
    // rotor's residual unbalance (a force with the speed squared) and the pulsing of the wheel's flow; it carries out
    // of the inlet more under load, and a surge's reversals chop it
    u.syncA = un * un * (0.3 + 0.7 * u.loadT);
    u.whineA = un * un * std::min(1.5, u.mt / mDesign);
    u.gateA = std::min(1.5, u.mwg / mDesign) * std::pow(u.c0 / 500, 2);
    // the orders heard now (tone): every blade's passing, the first two, and all of them once the tips are supersonic
    const double f1 = u.w / (2 * kPi);
    const int nB = std::min(24, s_.bladesFull + s_.bladesSplit), nF = std::min(24, s_.bladesFull);
    u.nTone = 0;
    for (int k = 1; k <= nB; k++) {
      u.tw[k] = 0;
      const double f = k * f1;
      if (f > 18500 || f > 0.45 * sr_) break;
      const double w = (k == nB ? 0.35 : 0) + (k == nF ? 1.0 : 0) + (k <= 2 ? 0.01 : 0) + 0.2 * u.buzz * u.order[k];
      const double q = f / 8500, q2 = q * q;
      u.tw[k] = w / (1 + q2 * q2) * (f < 15000 ? 1 : (18500 - f) / 3500);
      u.nTone = k;
    }
  }
  const double rho = pb_ / (kR * kTb);
  const double dpo = std::max(0.0, pb_ - kP0);
  bovUj = std::min(340.0, std::sqrt(2 * dpo / rho));
  // relief valve: the jet leaves through the thin ring between the piston and its seat (a few mm: a bright hiss,
  // higher as it barely opens) and then the valve's mouth (~25 mm: the body of the "shhh"); a jet's noise power
  // grows with about the seventh power of its speed (Lighthill: the eighth, for a free jet), so the first burst, at full charge, is far the loudest and the
  // tail darkens and fades as the charge and the wheel run down; the valve snapping open is the "p"
  // (once the piston is fully up, the ring is wider than the port and the port's jet takes over: the bright "ts"
  // of the opening becomes the "shhh", whose pitch falls with the jet's speed: a jet's noise peaks at a Strouhal
  // number of ~0.2, f = 0.2 U / D)
  const double dMouth = atmo_ ? 0.03 : 0.028;
  if (bovX > 0.002) {
    const double gap = 0.007 * std::max(0.15, bovX);
    bovA.set(std::max(500.0, 0.2 * bovUj / dMouth), 0.8, sr_);
    bovA2.set(std::max(1200.0, 0.5 * bovUj / dMouth), 0.7, sr_);
    bovB.set(std::min(13000.0, std::max(1500.0, 0.2 * bovUj / gap)), 0.9, sr_);
    bovC.set(std::min(15000.0, std::max(2500.0, 0.32 * bovUj / gap)), 0.7, sr_);
  }
  const double uj = bovUj / 300;
  bovK_ = std::sqrt(std::min(1.5, mBov / (0.3 * mDesign))) * std::pow(std::min(1.0, uj), 3.5);
  bovK_ /= 1 + bovK_ / 0.5;  // (a mix choice: the burst kept under the saturation, the tail heard over the engine)
  bovBright_ = std::min(1.2, uj);
  bovGap_ = 0.3 + 0.7 * (1 - bovX) * (1 - bovX);
  // above ~0.9 bar the jet is choked: shock cells in it add a hard, crackling noise (its power grows with
  // beta^4, beta^2 = Mj^2 - 1), peaking near 0.7 U / (L (1 + 0.7 M)), the cells ~1.1 beta D long
  {
    const double pr = (kP0 + std::max(0.0, pb_ - kP0)) / kP0;
    const double mj2 = 5 * (std::pow(pr, 0.2857) - 1);
    const double beta = std::sqrt(std::max(0.0, mj2 - 1));
    bovShock_ = std::min(1.0, 6 * beta * beta);
    if (beta > 0.05) bovS.set(std::min(12000.0, 0.7 * 320 / (1.1 * std::max(0.25, beta) * dMouth * 1.7)), 1.5, sr_);
  }
}

void Turbo::sample(double& inSide, double& exSide) {
  if ((++tick_ & 3) == 0) {
    control(4 / sr_, true);
    if ((tick_ & 15) == 0) voice(16 / sr_);
  }
  double in = 0, ex = 0;
  double chuff = 0, gateA = 0;
  pulse_ *= pulseK_;
  const double breath = 1 + 0.6 * (pulse_ - 0.37);
  for (int i = 0; i < n_; i++) {
    Unit& u = u_[i];
    const double fs = u.w / (2 * kPi);
    const double zr = u.zr * u.rc - u.zi * u.rs, zi = u.zr * u.rs + u.zi * u.rc;
    u.zr = zr; u.zi = zi;
    // compressor tones: blade passing (all blades, and the full blades alone), the shaft's own orders (balance),
    // and every order once the inducer tip is supersonic; past ~18 kHz nothing is heard
    double tone = 0, pr = zr, pi = zi;
    for (int k = 1; k <= u.nTone; k++) {
      tone += u.tw[k] * pi;
      const double r2 = pr * zr - pi * zi;
      pi = pr * zi + pi * zr;
      pr = r2;
    }
    // (the tones ride on the turbulence of the flow: never a clean sine, an airy whistle)
    u.jit += (rnd() - u.jit) * jitA_;
    double hi = toneK_ * u.toneA * tone * (1 + 10 * u.jit) * breath * testK[0];
    // the highs leave through the inlet pipe, the airbox and the bonnet: they lose most of what lies past ~6 kHz
    u.hood1 += (hi - u.hood1) * hoodA_;
    u.hood2 += (u.hood1 - u.hood2) * hoodA_;
    in += u.hood2;
    // the whistle (see control), then the leak over the blade tips: a broad hump under the blade passing
    {
      const double s1 = zi, s2 = 2 * zr * zi, s3 = zi * (3 - 4 * zi * zi);
      in += syncK_ * u.syncA * (s1 + 0.45 * s2 + 0.12 * s3) * (1 + 4 * u.jit) * testK[0];
    }
    in += 0.06 * u.tcnA * u.tip.tick(rnd()) * breath * testK[1];
    // the inlet's rush (the spool's whoosh, rising with the wheel), the stalled wheel's churn, and the surge: the
    // charge pushed back through the spinning wheel, a burst of air at every reversal ("stu-tu-tu")
    in += 0.09 * u.rushA * u.rush.tick(rnd()) * breath * testK[2];
    in += 0.03 * u.stallA * u.stall.tick(rnd()) * testK[3];
    // a surge, "stu": the flow collapses (the "t": a short burst of highs) and the air runs back through the wheel for
    // ~50 ms: the inlet pipe is blown like a flute from its far end and sings one hoarse, low note, a hiss over it
    // (recordings: a narrow hump at 300-650 Hz with little below it, a second one ~2.6 times higher, the hiss ~10 dB under)
    if (u.tickA > 0) { u.tickEnv = std::max(u.tickEnv, u.tickA); u.tickA = 0; }
    u.tickEnv *= tickDecay_;
    u.surgeEnv += (u.surgeA - u.surgeEnv) * (u.surgeA > u.surgeEnv ? surgeAtk_ : surgeRel_);
    u.singEnv += (u.singA - u.singEnv) * (u.singA > u.singEnv ? singAtk_ : singRel_);
    if (u.surgeEnv > 1e-4 || u.tickEnv > 1e-4 || u.singEnv > 1e-4) {
      const double e = rnd();
      const double note = u.singT[0].tick(u.sing[0].voiced(e)) / 1.6 + 0.3 * u.singT[1].tick(u.sing[1].voiced(rnd())) / 2;
      const double sg = kSing * u.singEnv * note + kHiss * u.surgeEnv * u.surge.tick(e) + 0.02 * u.tick.tick(u.tickEnv * e);
      in += (cone_ ? 1.0 : 0.65) * sg / (1 + std::fabs(sg) / 0.8) * testK[3];
    }
    chuff += u.chuff;
    // turbine blade passing, heard down the exhaust
    const double fw = s_.turbineBlades * fs;
    if (fw < 18000) {
      u.whinePh += fw / sr_;
      if (u.whinePh > 1) u.whinePh -= 1;
      ex += 0.006 * u.whineA * sin1(u.whinePh);
    }
    gateA += u.gateA;
  }
  // the inlet breathes the flow's changes (a surge's thumps, the valve's opening)
  chuffLp += (chuff - chuffLp) * chuffA_;
  {
    const double c = 0.0004 * chuffLp;  // (a soft limit: a valve slamming open is a thump, not a crack)
    in += c / (1 + std::fabs(c) / 0.08) * testK[4];
  }
  // all this leaves through the inlet. A stock car's is a closed box: a chamber, a paper filter and a snorkel, which
  // keep the highs (the whistle, the hiss) in; only a breath of them gets through the plastic. A cone has nothing around
  box1_ += (in - box1_) * boxA_;
  box2_ += (box1_ - box2_) * boxA_;
  // (a truck's is a big canister on a wide pipe: more of the whistle comes out)
  in = cone_ ? 0.58 * in : 0.4 * box2_ + (s_.diesel ? 0.2 : 0.1) * in;
  // relief valve (see control): to the air, or back into the inlet (muffled, no "p")
  bovPopLp_ += (bovPop_ - bovPopLp_) * popA_;
  if (bovX > 0.002 && mBov > 0) {
    const double e = rnd();
    const double c = e * e * e;  // (a shock's noise crackles: rare strong spikes)
    const double j = bovK_ * (bovA.tick(e) + 0.7 * bovA2.tick(e) +
                              bovGap_ * bovBright_ * (0.8 * bovB.tick(e) + 0.45 * bovC.tick(e)) +
                              0.5 * bovShock_ * bovS.tick(e + c));
    if (atmo_) {
      const double p = 0.002 * bovPopLp_ / mDesign;
      const double jc = 0.56 * j;  // (soft-limited: the noise's rare spikes kept under the saturation)
      // (under the bonnet, not in the airbox; a stock car's bay is lined and closed)
      in += (cone_ ? 0.6 : 0.45) * (jc / (1 + std::fabs(jc) / 0.7) + p / (1 + std::fabs(p) / 0.05));
    } else {
      in += (cone_ ? 0.1 : 0.04) * recLp.tick(j);
    }
  }
  // wastegate: the bypassed gas rushes through the gate, into the downpipe or its own pipe
  if (gateA > 0.002) ex += (extGate_ ? 0.06 : 0.025) * gateA * gateF.tick(rnd());
  inSide = in * amp_ * unitK_;
  exSide = 0.55 * ex * amp_ * unitK_;
}

double Turbo::shaft() const { return u_[0].w / u_[0].wMax; }
double Turbo::shaft2() const { return n_ > 1 ? u_[1].w / u_[1].wMax : 0; }
double Turbo::boost() const { return std::max(0.0, (pb_ - kP0) / (s_.boostBar * 1e5)); }
double Turbo::surgeFlow() const { return u_[0].mc / std::max(1e-4, u_[0].mPk * std::pow(u_[0].w * u_[0].rEx / uMax, 1.4)); }

}  // namespace grw
