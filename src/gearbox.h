// Gearbox and engine for the player's car (no game code here: testable offline).
// The gearbox is always driven for the player, but it behaves like the car's real one:
//  - Converter: a torque-converter automatic. The engine slips against the converter (the revs flare at a launch
//    and settle as the car gathers speed), shifts are soft and the push never stops, the lock-up clutch of the
//    later automatics couples the engine in the top gears, and the car creeps at a stop.
//  - Driver: a manual gearbox, shifted for you as a driver would: lift, clutch in (the engine falls back by its own
//    inertia), next gear, clutch out; a throttle blip on the way down for a sporty driver; a slipping clutch at a
//    launch.
//  - DualClutch: a quick robotized box: ignition cut going up under power, blips going down.
// Each car also has a style (shift points at light and full throttle), see docs/DATA_FORMAT.md.
// The game's own thrust stays (cTransmission::CalculateDriveAcceleration); this turns the game's per-gear push into
// the push of our engine (torque curve x turbo x real gear ratio, scaled once so that a full-throttle run takes the
// same time as with the game's gearbox), cuts it on the rev limiter, and gives the synth its rpm, throttle and load.
// Everything is computed once per physics step with the real step length (Renewed120: 30 Hz logic).
#pragma once
#include <array>
#include <vector>

namespace re {

enum class BoxKind { Converter, DualClutch, Driver };

struct GearboxSpec {
  std::vector<double> ratios;  // forward gears, 1st first
  double reverse = 3.3;        // reverse ratio (positive)
  double finalDrive = 4;       // the profile's; calibrate() scales it
  double wheelRadius = 0.31;   // m
  double idle = 800, redline = 7000, limiter = 7200;
  BoxKind kind = BoxKind::DualClutch;
  double upTime = 0.3, downTime = 0.3;  // shift times (s)
  double stall = 2800;         // converter stall / launch clutch rpm at full throttle from standstill
  double slip = 0;             // converter slip once coupled, at full throttle (0.04 = 4 %)
  int lockupGear = 0;          // converter: the lock-up clutch works from this gear up (0 = none)
  double upLight = 0.36, upFull = 0.92;  // up-shift rpm at light and at full throttle, share of the redline
  bool blip = false;           // driver: a throttle blip to match the revs on the way down
  // the engine on its own (clutch in, neutral, wheels in the air, a slipping clutch or converter after a lift): it
  // slows by its friction and pumping against its flywheel (freeFall)
  double inertia = 0.15;       // kg m2: crank, flywheel (and the converter's impeller)
  double displacement = 2;     // L
  bool diesel = false;         // no throttle: little pumping loss
  bool twoStroke = false;      // a power stroke every turn: its losses count twice per litre
  int cylinders = 4;           // small cylinders rub more per litre
  double hang = 1;             // the fuel system's share of the fall: an ECU's dashpot holds the revs up (< 1)
  double revDrop = 0;          // rpm/s at 4000 rpm (reported: freeFall's scale)
  std::vector<std::array<double, 2>> torque;  // rpm, Nm (full load, full boost)
  bool turbo = false;
  double spoolStart = 2500, spoolRange = 2000, boostBar = 0.7;
  // [RealisticGearbox]: the push is the engine's own (torque x gearing / wheel radius over the car's weight) instead of
  // the game's: GearboxOut::accel
  bool real = false;
  double mass = 1500;          // kg
  double drag = 0.0008;        // the game's air drag: a = drag v2 (m/s2, m/s)
  double realDrag = 0.0003;    // a real car's: 0.6 x frontal area x Cd / mass
  double efficiency = 0.88;    // gearbox and axle
  double power = 1;            // the ini's Power
};

/** the game's gearbox for this handling: speeds in m/s, index = gear (1..n) */
struct GameGears {
  int n = 5;
  int k = 3;            // thrust factor coefficient (handling flags: 5, 4 or 3)
  double vmax = 40;     // the game's top speed (no thrust above)
  double maxV[7]{}, up[7]{};
};

struct Calibration {
  double fdScale = 1, finalDrive = 4, forceK = 1;
  double limiterKmh = 0;  // speed where top gear reaches the limiter
};

struct GearboxIn {
  double dt = 0;          // s
  double v = 0;           // forward speed, m/s (negative backwards)
  double gas = 0;         // the game's gas pedal, -1..1 (negative = reversing)
  double brake = 0;       // 0..1
  bool onGround = true;   // driven wheels touch the ground
  int vanillaGear = 1;    // the game's own gear (0 = reverse)
  int cheat = 0;          // the game's thrust cheat argument (1: x1.2, 2: fixed factor)
  bool handbrake = false;
  double slope = 0;       // m/s2 that gravity takes from the car (uphill > 0), real mode
};

struct GearboxOut {
  double thrustMul = 1;   // multiplies the game's thrust
  double rpm = 800;       // engine speed
  double throttle = 0;    // 0..1 for the synth
  double load = 0;        // -1..1 for the synth (negative = engine braking)
  double turbo = -1;      // turbine speed for the synth (0..1), -1 = no turbo
  double boost = 0;       // 0..1
  double torque = 0;      // Nm at the flywheel now
  bool limiter = false;
  int gear = 1;           // -1 reverse, 1..n
  int synthGear = 2;      // index in the profile's gear list (0 R, 1 N, 2 = 1st)
  double outRev = 0;      // gearbox output shaft, rev/s (gear whine)
  bool shifting = false;
  int shiftCount = 0;     // increments at each shift start
  bool lastShiftUp = true;
  double lastShiftTime = 0;
  int shiftKind = 0;      // last shift: 0 torque converter, 1 dual clutch, 2 manual (driver)
  double flatShift = 0;   // last shift: ignition cut with the throttle held (s), 0 = none
  double lockup = 0;      // converter lock-up clutch, 0..1
  bool real = false;      // real mode: accel replaces the game's push (not in reverse, nor in a burnout)
  double accel = 0;       // m/s2 at the driven wheels, negative = engine braking
};

class Gearbox {
 public:
  void setSpec(const GearboxSpec& s);
  const GearboxSpec& spec() const { return s_; }
  /** rpm/s the engine loses on its own at this rpm, throttle shut */
  double freeFallAt(double rpm) const { return freeFall(rpm, 0); }
  /** gearing and push scale for the game's gearbox; fdOverride > 0 forces the final drive scale;
      limiterAtTop: top gear reaches the limiter just below the game's top speed (else: same full-throttle shift
      speeds as the game); gamePush: the game pushes the car (traffic, or VanillaDriving), so nothing holds it under the
      limiter: its top speed comes just below the redline instead */
  Calibration calibrate(const GameGears& game, bool limiterAtTop, double fdOverride, bool gamePush = false);
  void reset();
  const GearboxOut& step(const GearboxIn& in);
  const GearboxOut& out() const { return o_; }
  /** engine speed if the wheels drive the engine in gear g at speed v */
  double wheelRpm(int g, double v) const;
  double finalDrive() const { return fd_; }
  /** full-load torque at rpm (Nm) */
  double torqueAt(double rpm) const;
  /** real mode: the hardest first gear pulls (m/s2) */
  double firstGearPull() const { return pull(1, tmax_ * power_); }
  /** the game's per-gear thrust factor */
  double gameFactor(int g) const;

 private:
  void startShift(int to, double dur);
  void chooseGear(const GearboxIn& in, double gasF);
  double ratio(int g) const;
  double steadyBoost(double rpm, double gas) const;
  double ourForce(int g, double rpm) const;  // steady state, in units of the game's top-gear factor
  double coupled(int g, double v, double gas) const;  // engine rpm driven by the wheels in gear g
  double freeFall(double rpm, double thr) const;      // rpm/s the engine loses on its own
  double frictionNm(double rpm, double thr) const;    // its friction and pumping
  double pull(int g, double torque) const;  // m/s2 at the wheels (real mode)
  GearboxSpec s_;
  GameGears game_;
  double power_ = 1;      // the ini's power, more on a car too heavy for its engine (real mode)
  double drag_ = 0.0008;  // the air drag the engine has to beat (real mode)
  bool gamePush_ = false;  // the game pushes the car: its speed never brings the engine to the limiter
  double fd_ = 4, forceK_ = 1, tmax_ = 1;
  GearboxOut o_;
  int gear_ = 1, from_ = 1;
  bool shifting_ = false;
  double shiftT_ = 0, shiftDur_ = 0.3, sinceShift_ = 10;
  double demand_ = 0, prevGas_ = 0, gasOnT_ = 0, liftT_ = 0, spirit_ = 0, accel_ = 0, prevV_ = 0;
  double rpm_ = 800;
  double lock_ = 0;
  double turb_ = 0, boost_ = 0;
  bool limCut_ = false;
  int shiftKind_ = 0;
  double freeHold_ = 0;
};

}  // namespace re
