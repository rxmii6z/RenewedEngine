#include "gearbox.h"

#include <algorithm>
#include <cmath>

namespace re {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kRolling = 0.13;  // m/s2: the tyres' rolling drag, which the game does not have
double clampd(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
double smooth(double x) {
  x = clampd(x, 0, 1);
  return x * x * (3 - 2 * x);
}
}  // namespace

void Gearbox::setSpec(const GearboxSpec& s) {
  s_ = s;
  if (s_.ratios.empty()) s_.ratios = {3.0, 2.0, 1.4, 1.0, 0.8};
  tmax_ = 0;
  for (const auto& p : s_.torque) tmax_ = std::max(tmax_, p[1]);
  if (tmax_ <= 0) tmax_ = 1;
  fd_ = s_.finalDrive;
  drag_ = s_.drag;
  power_ = s_.power;
  forceK_ = 1;
  reset();
}

double Gearbox::torqueAt(double rpm) const {
  const auto& c = s_.torque;
  if (c.empty()) return tmax_;
  if (rpm <= c.front()[0]) return c.front()[1];
  for (size_t i = 1; i < c.size(); i++)
    if (rpm <= c[i][0]) {
      const double span = c[i][0] - c[i - 1][0];
      return span > 0 ? c[i - 1][1] + (c[i][1] - c[i - 1][1]) * (rpm - c[i - 1][0]) / span : c[i][1];
    }
  return c.back()[1];
}

// the boost the turbo settles at for this rpm and pedal
double Gearbox::steadyBoost(double rpm, double gas) const {
  if (!s_.turbo || gas <= 0) return 0;
  const double flow = std::min(1.2, rpm / s_.redline * (0.15 + 0.85 * gas));
  const double sp = clampd((rpm - s_.spoolStart) / std::max(1.0, s_.spoolRange), 0, 1);
  const double w = std::min(1.1, 1.05 * sp * std::sqrt(gas) * (0.4 + 0.5 * flow));
  return std::min(1.0, 1.15 * w * w) * (0.25 + 0.75 * gas);
}

double Gearbox::ourForce(int g, double rpm) const {
  return forceK_ * torqueAt(rpm) / tmax_ * ratio(g) / s_.ratios.back();
}

double Gearbox::gameFactor(int g) const {
  const int n = game_.n;
  if (n <= 1) return 1;
  g = std::clamp(g, 1, n);
  const double x = 1.0 - double(g - 1) / double(n - 1);
  return 1 + game_.k * x * x;
}

Calibration Gearbox::calibrate(const GameGears& game, double fdOverride, bool gamePush) {
  game_ = game;
  gamePush_ = gamePush;
  const int no = int(s_.ratios.size());
  const double fd0 = s_.finalDrive;
  const double upFull = 0.97 * s_.redline;
  auto rpmAt = [&](int g, double v, double fd) { return v / s_.wheelRadius * ratio(g) * fd * 60.0 / (2 * kPi); };
  double scale = 1;
  if (fdOverride > 0) {
    scale = fdOverride;
  } else if (s_.real) {
    // real push: the speed where the engine's power meets the air, or the game's top speed if that comes first. Top gear
    // reaches the limiter there (a weak engine: a little past its best revs)
    double kw = 0;
    for (double r = s_.idle; r <= s_.redline; r += 50) kw = std::max(kw, torqueAt(r) * r * 2 * kPi / 60);
    // one engine serves several cars, and some of the game's are very heavy (a 63 kW saloon of 1.6 t, a 5.5 t van): at least
    // a loaded family car's power for its weight, a truck's for the heaviest
    const double least = 50 - 25 * clampd((s_.mass - 3000) / 4000, 0, 1);  // W/kg
    power_ = s_.power * std::max(1.0, least * s_.mass / std::max(1.0, kw));
    const double P = kw * power_ * s_.efficiency / s_.mass;
    // the game's air is two to three times as thick as the real one: an honest engine would never reach the car's top
    // speed. The push gives back what is missing for it, down to a real car's drag
    if (game.vmax > 1) drag_ = std::clamp((P / game.vmax - kRolling) / (game.vmax * game.vmax), std::min(s_.drag, s_.realDrag), s_.drag);
    double vt = 1;
    while (vt < 150 && P / vt > drag_ * vt * vt + kRolling) vt += 0.1;
    const double top = game.vmax > 1 ? std::min(0.98 * game.vmax, 1.03 * vt) : vt;
    scale = (s_.limiter / (1 + s_.slip)) / rpmAt(no, top, fd0);
  } else if (gamePush && game.vmax > 1) {
    // the game's push takes the car to its top speed: top gear there just under the redline, off the limiter
    scale = (0.96 * s_.redline / (1 + s_.slip)) / rpmAt(no, game.vmax, fd0);
  } else if (game.vmax > 1) {
    // top gear on the limiter (with the converter slip) at 98 % of the game's top speed
    scale = (s_.limiter / (1 + s_.slip)) / rpmAt(no, 0.98 * game.vmax, fd0);
  }
  fd_ = fd0 * scale;
  forceK_ = 1;

  // push scale: a full-throttle run (steady boost, no drag) to 90 % of the top speed takes as long as the game's
  const double vLim = s_.limiter / (1 + s_.slip) / rpmAt(no, 1.0, fd_);
  const double vEnd = std::min(0.9 * game.vmax, 0.95 * vLim);
  double tv = 0, to = 0;
  if (vEnd > 1) {
    const int steps = 2000;
    const double dv = vEnd / steps;
    int gv = 1, g = 1;
    for (int i = 0; i < steps; i++) {
      const double v = (i + 0.5) * dv;
      while (gv < game.n && v > game.up[gv]) gv++;
      const double fv = gameFactor(gv) * clampd((game.maxV[gv] - v) / 2.5, 0, 1);
      while (g < no && rpmAt(g, v, fd_) > upFull) g++;
      const double rpm = std::max(rpmAt(g, v, fd_) * (1 + s_.slip), s_.stall);
      const double fo = ourForce(g, rpm);
      if (fv <= 1e-4 || fo <= 1e-4) break;
      tv += dv / fv;
      to += dv / fo;
    }
  }
  if (tv > 0 && to > 0) forceK_ = to / tv;
  reset();
  Calibration c;
  c.fdScale = scale;
  c.finalDrive = fd_;
  c.forceK = forceK_;
  c.limiterKmh = vLim * 3.6;
  return c;
}

void Gearbox::reset() {
  gear_ = from_ = 1;
  shifting_ = false;
  shiftT_ = 0;
  sinceShift_ = 10;
  demand_ = prevGas_ = 0;
  gasOnT_ = spirit_ = accel_ = prevV_ = 0;
  liftT_ = 0;
  rpm_ = s_.idle;
  turb_ = boost_ = 0;
  limCut_ = false;
  lock_ = 0;
  freeHold_ = 0;
  lastAudioGear_ = 0;
  o_ = GearboxOut{};
  o_.rpm = s_.idle;
}

double Gearbox::ratio(int g) const {
  if (g < 0) return s_.reverse;
  if (g == 0) return 0;
  const int n = int(s_.ratios.size());
  return s_.ratios[size_t(std::min(g, n) - 1)];
}


double Gearbox::wheelRpm(int g, double v) const {
  return std::fabs(v) / s_.wheelRadius * ratio(g) * fd_ * 60.0 / (2 * kPi);
}

// rpm/s the free engine loses: friction (a modern engine's: 0.6 bar plus a rise with speed) and, throttle shut, the
// pumping against the manifold's vacuum, over the flywheel; near idle the idle control catches it (a soft landing)
double Gearbox::freeFall(double rpm, double thr) const {
  const double alpha = frictionNm(rpm, thr) / std::max(0.005, s_.inertia) * 60 / (2 * kPi) * s_.hang;  // rpm/s
  const double land = clampd((rpm - s_.idle) / 700, 0.08, 1);
  return alpha * land;
}

double Gearbox::frictionNm(double rpm, double thr) const {
  const double n = rpm / 1000;
  const double fmep = s_.diesel ? 0.9 + 0.15 * n + 0.04 * n * n : 0.6 + 0.12 * n + 0.03 * n * n;  // bar
  const double pump = (s_.diesel ? 0.15 : 0.85) * (1 - std::min(1.0, thr * 3));          // bar
  const double small = 1 + 0.04 / std::max(0.03, s_.displacement / std::max(1, s_.cylinders));
  return (fmep * small + pump) * 1e5 * s_.displacement * 1e-3 / ((s_.twoStroke ? 2 : 4) * kPi);
}

// What this torque gives at the wheels in gear g. In the low gears a good part of it only spins up the flywheel
double Gearbox::pull(int g, double torque) const {
  const double G = ratio(g) * fd_ / s_.wheelRadius;  // rad/s of the engine per m/s
  return torque * G * s_.efficiency / (1.04 * s_.mass + s_.inertia * G * G);
}

// Engine speed when the wheels drive it in gear g.
//  - Converter: the engine and the wheels meet through the converter. Stopped, the engine sits a little below
//    idle (the converter drags it: creep); at full throttle it climbs to the stall speed, then the wheels catch up and
//    the slip shrinks to a few percent. The lock-up clutch (later automatics, top gears, light throttle) removes it.
//  - Driver / dual clutch: a clutch that slips up to the launch rpm at a start, then locks.
double Gearbox::coupled(int g, double v, double gas) const {
  const double rw = wheelRpm(g, v);
  if (s_.kind == BoxKind::Converter) {
    // in the higher gears it slips far less: a box that kicks down does not sit there flaring
    const double st = (s_.idle * 0.97 + (s_.stall - s_.idle * 0.97) * std::pow(gas, 0.8)) * (g > 1 ? 0.8 : 1);
    const double rs = rw * (1 + s_.slip * gas);
    const double conv = g > 1 ? std::pow(std::pow(rs, 5) + std::pow(st, 5), 0.2) : std::cbrt(rs * rs * rs + st * st * st);
    return conv + (rw - conv) * lock_;
  }
  // a clutch only slips to get the car moving: in 1st (or reverse), and the revs keep climbing while it bites. In the
  // other gears the engine turns with the wheels (held at the launch revs, it droned on one note until they caught up)
  if (g > 1) return std::max(rw, s_.idle);
  const double st = s_.idle + (0.85 * s_.stall - s_.idle) * std::pow(gas, 0.8);
  if (gas < 0.02) return std::max(rw, s_.idle);
  return std::max(s_.idle, std::pow(std::pow(rw, 4) + std::pow(st, 4), 0.25));
}

void Gearbox::startShift(int to, double dur) {
  from_ = gear_;
  gear_ = to;
  shifting_ = true;
  shiftT_ = 0;
  shiftDur_ = dur;
  sinceShift_ = 0;
  shiftKind_ = s_.kind == BoxKind::Driver ? 2 : s_.kind == BoxKind::DualClutch ? 1 : 0;
  o_.shiftCount++;
  o_.lastShiftUp = to > from_;
  o_.lastShiftTime = dur;
  o_.shiftKind = shiftKind_;
  // dual clutch, up under power: the ignition is cut while the throttle stays open (bangs, as a sequential box)
  o_.flatShift = (shiftKind_ == 1 && o_.lastShiftUp && prevGas_ > 0.5) ? std::min(0.2, dur) : 0;
}

// The driver (or the gearbox's computer) picks the gear.
void Gearbox::chooseGear(const GearboxIn& in, double gasF) {
  const int n = int(s_.ratios.size());
  const double v = in.v;
  const bool conv = s_.kind == BoxKind::Converter, driver = s_.kind == BoxKind::Driver;
  if (std::fabs(v) < 0.8 && gear_ > 1) {
    gear_ = from_ = 1;  // stopped: first gear (a driver has the clutch in while rolling to a stop)
    return;
  }
  if (!in.onGround) return;
  const double rw = wheelRpm(gear_, v);
  const bool braking = in.brake > 0.3, hard = gasF > 0.8;
  // shortest time between two shifts
  const double gap = braking ? s_.downTime + 0.12 : s_.kind == BoxKind::DualClutch ? 0.3 : hard ? 0.5 : 0.6;
  if (sinceShift_ < gap) return;
  // up-shift: early at light throttle (a calm driver, a converter automatic short-shifts), late at full throttle
  const double upLight = std::max(s_.idle + (conv ? 800 : 700), s_.upLight * s_.redline);
  const double upFull = std::max(upLight, s_.upFull * s_.redline);
  // a converter's slip puts the engine above the wheels: with a high shift point the engine met the limiter first and
  // sat on it (the monster trucks in first gear), so the engine's own revs also call the shift
  const bool atLimit = gasF > 0.5 && coupled(gear_, v, gasF) > s_.limiter - 150;
  // (the pedal itself too: floored again, the car must not short-shift while the smoothed one catches up)
  double upRpm = upLight + (upFull - upLight) * std::pow(std::max(demand_, gasF), 1.3);
  if (gasOnT_ < 0.5) upRpm = std::max(upRpm, 0.9 * s_.redline);
  // real push: no higher gear while it could not hold the speed (a climb, the air), with what the shift itself loses: it
  // would come straight back down
  bool stay = false;
  if (s_.real && gear_ >= 1 && gear_ < n && gasF > 0.05) {
    const double loss = drag_ * v * v + kRolling + in.slope;
    const double r2 = coupled(gear_ + 1, std::max(0.5, v - 0.7 * s_.upTime * loss), gasF);
    const double next = pull(gear_ + 1, torqueAt(r2) * power_ * std::max(gasF, 0.6));
    stay = next < 1.05 * loss || (in.slope > 0.5 && !o_.lastShiftUp && sinceShift_ < 3);
  }
  // down-shift. Off the gas the lower gears keep the engine braking: as early as the car is driven hard, earlier still on
  // the brakes and for a sporty driver, late in an old automatic. 1st only comes near a stop
  double downRpm;
  if (gasF < 0.05) {
    const double k = braking ? (conv ? 0.3 : s_.blip ? 0.45 : 0.38) : (conv ? 0.22 : s_.blip ? 0.34 : 0.28);
    downRpm = std::max(s_.idle + 300, (0.18 + (k - 0.18) * smooth(spirit_ / 0.7)) * s_.redline);
    if (gear_ == 2) downRpm = std::min(downRpm, s_.idle + 300);
  } else {
    downRpm = s_.idle + 300 + (0.45 * s_.redline - s_.idle - 300) * demand_ * demand_;
  }
  const double lowerMax = gasF < 0.05 ? (braking ? 0.78 : 0.68) * s_.redline : upRpm - 300;
  // floored: the lowest gear that leaves some revs to climb, in one shift
  int kick = gear_;
  if (hard && rw < 0.58 * s_.redline) {
    const int most = conv ? 2 : 3;
    while (kick > 1 && kick > gear_ - most && wheelRpm(kick - 1, v) < (kick == 2 ? 0.65 : 0.78) * s_.redline) --kick;
  }
  if (gear_ < n && !stay && ((rw > upRpm && gasF > 0.05) || rw > 1.01 * s_.redline || atLimit)) {
    // a truck pushed hard outruns its short gears: skip those that would already be at their shift point once in
    const double soon = v + std::max(0.0, accel_) * s_.upTime;
    int to = gear_ + 1;
    while (!s_.real && to < n && to < gear_ + 4 && wheelRpm(to, soon) > 0.92 * upRpm && wheelRpm(to + 1, v) > 0.58 * s_.redline) ++to;
    startShift(to, s_.upTime);
  } else if (kick < gear_) {
    startShift(kick, s_.downTime);
  } else if (gear_ > 1 && rw < downRpm && wheelRpm(gear_ - 1, v) < lowerMax) {
    startShift(gear_ - 1, s_.downTime);
  } else if (gear_ < n && gasF < 0.05 && in.brake < 0.05 && spirit_ < 0.45 && liftT_ > (driver ? 2.0 : 1.5) && sinceShift_ > 1.0 &&
             rw > upLight + 400 && wheelRpm(gear_ + 1, v) > s_.idle + 700) {
    startShift(gear_ + 1, s_.upTime);  // driven gently, off the gas for a while: cruise in a higher gear
  }
}

const GearboxOut& Gearbox::step(const GearboxIn& in) {
  const double dt = std::max(0.0, in.dt);
  const int n = int(s_.ratios.size());
  const double gasF = std::max(0.0, in.gas);
  const double gasAbs = std::fabs(in.gas);
  const double v = in.v;

  // driver demand: the pedal smoothed (a keyboard gives 0 or 1; holding it means "hurry")
  demand_ += (gasF - demand_) * (1 - std::exp(-dt / (gasF > demand_ ? 0.35 : 0.6)));
  prevGas_ = gasF;
  if (dt > 0) accel_ += ((v - prevV_) / dt - accel_) * (1 - std::exp(-dt / 0.2));
  prevV_ = v;
  gasOnT_ = gasF > 0.05 ? gasOnT_ + dt : 0;
  // how hard the car is driven lately: decides whether a lift keeps the gear for the engine braking
  spirit_ += (gasF - spirit_) * (1 - std::exp(-dt / (gasF > spirit_ ? 1.0 : gasF > 0.05 ? 3.0 : 15.0)));
  liftT_ = gasF < 0.05 ? liftT_ + dt : 0;
  sinceShift_ += dt;

  const bool backwards = v < -0.5 || (in.gas < -0.01 && v < 1.0);
  if (backwards) {
    if (gear_ != -1) gear_ = from_ = -1, shifting_ = false;
  } else if (gear_ < 1) {
    gear_ = from_ = 1;
    shifting_ = false;
  }
  if (gear_ > n) gear_ = n;
  const bool follow = in.follow && gamePush_ && n >= 2 && gear_ >= 1;
  if (follow) {
    const double quick = std::min(s_.upTime, 0.22);
    if (in.audioGear > 0) {
      const int want = std::min(in.audioGear, n);
      // a step up of the game's sample is a shift even when our box has no higher gear: the car jolts there
      const bool stepped = lastAudioGear_ > 0 && in.audioGear > lastAudioGear_;
      if (want != gear_ || stepped) startShift(want, quick);
      lastAudioGear_ = in.audioGear;
    } else {
      lastAudioGear_ = 0;
      const int low = std::clamp(in.vanillaGear, 1, n);  // off the gas: only ever down, with the game
      if (!shifting_ && low < gear_ && sinceShift_ > 0.4) startShift(low, quick);
    }
  } else {
    lastAudioGear_ = 0;
    if (!shifting_ && gear_ >= 1) chooseGear(in, gasF);
  }
  if (shifting_) {
    shiftT_ += dt;
    if (shiftT_ >= shiftDur_) shifting_ = false;
  }
  const double a = shifting_ ? clampd(shiftT_ / shiftDur_, 0, 1) : 1.0;
  const double as = smooth(a);
  const bool up = o_.lastShiftUp;

  // ---- converter lock-up clutch: the top gears, light throttle, cruising
  const double rwNow = wheelRpm(gear_, v);
  const bool lockWanted = s_.kind == BoxKind::Converter && s_.lockupGear > 0 && gear_ >= s_.lockupGear && !shifting_ &&
                          gasAbs < 0.75 && rwNow > s_.idle + 500;
  lock_ += ((lockWanted ? 1.0 : 0.0) - lock_) * std::min(1.0, (lockWanted ? 1.5 : 6.0) * dt);

  // ---- engine speed: a target and how fast the engine may get there
  const bool revFree = std::fabs(v) < 2.0 && in.onGround && gasAbs > 0.05 && (in.handbrake || in.brake > 0.5);
  double tgt, upRate = 25000, downRate = 25000;
  bool free = false;
  double thr = gasAbs;   // the pedal the engine sees
  double push = 1;       // share of the push that reaches the wheels while shifting
  if (revFree) {
    // stopped with the handbrake (or the brake) and the gas: in neutral, the engine revs freely to the limiter
    tgt = s_.idle + (s_.limiter + 60 - s_.idle) * gasAbs;
    upRate = 11000, downRate = freeFall(rpm_, gasAbs);
    free = true;
  } else if (!in.onGround && gear_ != 0) {
    tgt = gasAbs > 0.05 ? s_.idle + (s_.limiter - s_.idle) * gasAbs : s_.idle;  // wheels spin freely in the air
    upRate = 6000, downRate = freeFall(rpm_, gasAbs) * 1.3;  // the wheels' own inertia drags a little
    free = true;
  } else if (!shifting_) {
    tgt = coupled(gear_, v, gasAbs);
  } else if (shiftKind_ == 0) {
    // converter: the revs move through the converter from one gear to the next; the push only sags
    tgt = coupled(from_, v, gasAbs) + (coupled(gear_, v, gasAbs) - coupled(from_, v, gasAbs)) * as;
    upRate = downRate = 9000;
    push = 1 - (up ? 0.35 : 0.2) * std::sin(kPi * a);
  } else if (shiftKind_ == 2) {
    // driver: lift (0-20 %), clutch in (20-70 %: the engine is free and falls by its inertia, or is blipped up to
    // the lower gear's revs), clutch out (70-100 %: the engine meets the wheels)
    if (a < 0.2) {
      tgt = coupled(from_, v, gasAbs);
      thr = gasAbs * (1 - a / 0.2);
      push = 1 - a / 0.2;
    } else if (a < 0.7) {
      thr = 0;
      push = 0;
      if (!up && (s_.blip || gasAbs > 0.5)) {
        tgt = wheelRpm(gear_, v) * 1.03;
        thr = 0.45 + 0.3 * gasAbs;
        upRate = 12000;
        downRate = freeFall(rpm_, 0);
      } else {
        tgt = s_.idle;
        upRate = 0;
        downRate = freeFall(rpm_, 0);
      }
    } else {
      tgt = coupled(gear_, v, gasAbs);
      const double k = (a - 0.7) / 0.3;
      thr = gasAbs * k;
      push = k;
      upRate = downRate = 7000;  // the clutch drags the engine to the new gear (a jolt without a blip)
    }
  } else {
    // dual clutch: one clutch hands over to the other; going up under power the ignition is cut
    tgt = coupled(from_, v, gasAbs) + (coupled(gear_, v, gasAbs) - coupled(from_, v, gasAbs)) * as;
    if (up) {
      thr = o_.flatShift > 0 ? gasAbs : (a < 0.6 ? 0.0 : gasAbs);
      push = std::max(0.0, (a - 0.6) / 0.4);
    } else {
      thr = std::max(gasAbs * (a > 0.6 ? 1.0 : 0.0), 0.75 * std::sin(kPi * a));
      push = 0.6;
    }
  }
  // following the game: the revs climb with its acceleration sample, so they peak where it shifts
  if (follow && in.audioGear > 0 && !free) {
    const double hi = 0.93 * s_.redline;
    const double lo = gear_ == 1 ? std::max(s_.idle + 600, 0.32 * s_.redline) : 0.66 * s_.redline;
    tgt = in.audioProg >= 0 ? lo + (hi - lo) * clampd(in.audioProg, 0, 1) : 0.86 * s_.redline;
    upRate = 9000;
    downRate = 9000;
  }
  // the game pushes the car as fast as it likes (downhill, nitro): the revs level off below the limiter
  if (gamePush_ && !free) {
    const double cap = s_.limiter - 150, from = std::min(0.94 * s_.redline, cap - 100);
    if (gear_ == n && tgt > from) tgt = from + (cap - from) * (1 - std::exp(-(tgt - from) / (cap - from)));
    tgt = std::min(tgt, cap);
  }
  if (freeHold_ > 0 && !free) downRate = std::min(downRate, 7000.0);  // let go of the handbrake: the clutch bites
  // a lift with the clutch or the converter slipping (above the wheels' revs): the engine slows by itself, the
  // converter's fluid pulls it down a little faster
  if (!free && tgt < rpm_ && tgt > wheelRpm(shifting_ ? from_ : gear_, v) * 1.02 + 30)
    downRate = std::min(downRate, freeFall(rpm_, thr) * (s_.kind == BoxKind::Converter ? 1.8 : 1.0));
  freeHold_ = free ? 0.6 : std::max(0.0, freeHold_ - dt);
  rpm_ += clampd(tgt - rpm_, -downRate * dt, upRate * dt);
  rpm_ = clampd(rpm_, s_.idle * 0.9, s_.limiter + 20);

  // rev limiter: fuel cut at the limiter, back on 80 rpm lower
  if (rpm_ >= s_.limiter) limCut_ = true;
  else if (rpm_ < s_.limiter - 80) limCut_ = false;

  // ---- turbo: the turbine spins up with the exhaust flow (lag), the boost follows it and the pedal
  double tf = 1;  // torque now / steady-state torque at this rpm and pedal
  if (s_.turbo) {
    const double flow = std::min(1.2, rpm_ / s_.redline * (0.15 + 0.85 * thr));
    const double sp = clampd((rpm_ - s_.spoolStart) / std::max(1.0, s_.spoolRange), 0, 1);
    const double wT = std::min(1.1, 1.05 * sp * std::sqrt(thr) * (0.4 + 0.5 * flow));
    turb_ += (wT - turb_) * std::min(1.0, (wT > turb_ ? 0.9 + 3.2 * flow : 0.45) * dt);
    const double bT = std::min(1.0, 1.15 * turb_ * turb_) * (0.25 + 0.75 * thr);
    boost_ += (bT - boost_) * std::min(1.0, (bT > boost_ ? 6.0 : 10.0) * dt);
    const double B = 0.8 * s_.boostBar;
    tf = (1 + B * boost_) / (1 + B * steadyBoost(rpm_, gasAbs));
    o_.boost = boost_;
  } else {
    o_.boost = 0;
  }
  const double torqueFull = torqueAt(rpm_) * tf;  // full pedal, at this boost
  o_.torque = torqueFull * thr;

  // ---- thrust: the push of our engine in our gear (torque x boost x ratio, calibrated) instead of the game's
  // per-gear factor (with its taper near the gear's top speed), less while shifting, nothing on the limiter
  o_.thrustMul = 1;
  if (gear_ >= 1 && in.gas > 0 && in.onGround && in.cheat != 2 && !revFree) {
    const double cm = in.cheat == 1 ? 1.2 : 1.0;
    const int gv = std::clamp(in.vanillaGear, 1, std::max(1, game_.n));
    const double taper = clampd((game_.maxV[gv] * cm - v) / 2.5, 0, 1);
    const double vanilla = gameFactor(gv) * taper;
    const double ours = forceK_ * torqueFull / tmax_ * ratio(gear_) / s_.ratios.back();
    double mul = std::min(25.0, ours / std::max(vanilla, 0.04)) * push;
    if (limCut_) mul = 0;
    o_.thrustMul = mul;
  }

  // ---- real mode: the push itself, from the torque, the gearing and the weight
  o_.real = false;
  o_.accel = 0;
  if (s_.real && gear_ >= 1 && in.gas >= 0 && in.onGround && !revFree) {
    o_.real = true;
    const double rw = wheelRpm(gear_, v);
    if (in.gas > 0.01) {
      // the converter multiplies the torque while it slips a lot (a launch)
      // (a single gear is a scooter's or a kart's belt drive: it gears itself down at low speed)
      const double tm = s_.ratios.size() == 1 ? clampd(0.6 * s_.limiter / std::max(1.0, rw), 1, 3)
                        : s_.kind == BoxKind::Converter ? 1 + 0.9 * (1 - lock_) * clampd(1 - rw / std::max(1.0, rpm_) / 0.85, 0, 1) : 1;
      const double shot = in.cheat == 2 ? 1.6 : in.cheat == 1 ? 1.2 : 1;  // (2: the nitro)
      const double T = limCut_ ? 0 : torqueFull * gasF * push * power_ * tm * shot;
      double a = pull(gear_, T) - (v > 1 ? kRolling : 0.0) + (s_.drag - drag_) * v * v;
      // the game is full of climbs no loaded truck could take: up to about 30 km/h every car gets up them
      const double crawl = clampd((11 - v) / 7, 0, 1) * gasF;
      if (crawl > 0) a = std::max(a, crawl * ((shifting_ ? 0.0 : 0.8) + std::max(0.0, in.slope)));
      o_.accel = a;
    } else if (in.brake < 0.01 && v > 2) {
      // off the gas: the engine's friction and pumping hold the car back through the gear (little through a converter)
      const bool open = shifting_ && shiftKind_ == 2 && a >= 0.2 && a < 0.7;
      const double hold = open || rw < s_.idle ? 0 : s_.kind == BoxKind::Converter ? 0.4 + 0.6 * lock_ : 1;
      const double G = ratio(gear_) * fd_ / s_.wheelRadius;
      o_.accel = -(kRolling + hold * frictionNm(rpm_, 0) * G / s_.efficiency / s_.mass) * clampd((v - 2) / 2, 0, 1);
    }
  }

  // ---- what the synth hears: load = torque / max torque
  double load;
  const bool clutchIn = shifting_ && shiftKind_ == 2 && a >= 0.2 && a < 0.7;
  if (clutchIn || (shifting_ && shiftKind_ == 1 && up && o_.flatShift <= 0 && a < 0.6)) {
    load = thr > 0.1 ? 0.15 : 0;  // no load on the engine (a blip is a light note)
  } else if (thr > 0.04) {
    load = limCut_ ? 0.1 : clampd(thr * torqueFull / tmax_, 0.05, 1.0);
    if (shifting_ && shiftKind_ == 0) load *= push;
    if (revFree && !limCut_) load = std::min(load, 0.35 + 0.3 * gasAbs);  // no load on the wheels: a lighter note
  } else {
    load = (!free && gear_ != 0 && rpm_ > s_.idle + 300) ? -0.45 * (1 - 0.6 * (1 - lock_) * (shiftKind_ == 0)) : 0.0;
  }
  o_.rpm = rpm_;
  o_.throttle = thr;
  o_.load = load;
  o_.limiter = gasAbs > 0.5 && rpm_ >= s_.limiter - 120;
  o_.gear = gear_;
  o_.synthGear = gear_ < 0 ? 0 : gear_ == 0 ? 1 : gear_ + 1;
  o_.outRev = std::fabs(v) / s_.wheelRadius / (2 * kPi) * fd_;
  o_.shifting = shifting_;
  o_.lockup = lock_;
  return o_;
}

}  // namespace re
