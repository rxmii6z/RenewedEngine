// RenewedEngine: a turbocharger simulated rather than drawn.
//
// The shaft is driven by the exhaust gas (its flow and temperature, minus what the wastegate lets by) and braked by
// the compressor; its inertia comes from the wheel size. The compressor feeds the charge pipes and intercooler (one
// volume) through its own characteristic (Greitzer's model: pressure rise from the shaft speed and the flow, the air
// in the compressor duct has its inertia), the engine draws from them through the throttle, and on a lift a relief
// valve vents them (to the air or back to the inlet). Without a valve the compressor surges against the closed
// throttle: the flow stalls and reverses a few times a second ("stu-tu-tu"), as the model gives by itself.
//
// The sound follows that state: blade passing of the compressor (full and splitter blades) and of the turbine, the
// shaft orders when the inducer tip goes supersonic ("buzz-saw", every wheel its own), the flow noise near the blade
// tips, the rush of the inlet, the pulse of the inlet flow (surge thumps), the relief valve's jet and its chatter,
// the wastegate's flow.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>

namespace grw {

struct TurboSpec {
  double inducerMm = 0;        // compressor inducer diameter (0 = from the displacement per turbo)
  int bladesFull = 6, bladesSplit = 6, turbineBlades = 11;
  std::string valve = "recirc";    // on a lift: atmo (vents to the air), recirc (back to the inlet), none (surge)
  std::string gate = "internal";   // wastegate into the downpipe, or external (its own pipe)
  double pipingL = 0;          // charge pipes and intercooler (litres, all turbos; 0 = from the displacement)
  double boostBar = 0.8;       // wastegate target over the atmosphere
  double spoolRpm = 4000;      // full throttle: the boost reaches ~90 % of the target here (sets the turbine)
  double dispL = 2;            // engine displacement (litres)
  double redline = 7000;
  int count = 1;               // turbos sharing the flow
  bool sequential = false;     // the second turbo only high and loaded (rotary)
  bool diesel = false;         // no throttle plate: no relief valve, no surge
  double gain = 1;             // the sound's level (a hand trim: the casing, the airbox, how near the driver it sits)
};

class Turbo {
 public:
  void init(const TurboSpec& s, double sr, uint32_t seed);
  void reset();
  // engine state: rpm, manifold pressure behind the throttle (share of the charge pressure, 1 = open throttle),
  // gas temperature at the turbine (K), fuel burning (0..1)
  void setEngine(double rpm, double mapR, double egtK, double fuel) { rpm_ = rpm; mapR_ = mapR; egt_ = egtK; fuel_ = fuel; }
  // the inlet: a closed airbox (stock), or an open cone filter
  void setCone(bool cone) { cone_ = cone; }
  // a cylinder fires (at this rate, Hz): the flow through both wheels pulses with the engine
  void firePulse(double hz) { pulse_ = 1; pulseK_ = std::exp(-2.5 * std::max(10.0, hz) / sr_); }
  // physics only, no sound (calibration, a warm start)
  void settle(double seconds);
  // one sample of sound: intake side (compressor inlet, relief valve) and exhaust side (turbine, wastegate)
  void sample(double& inSide, double& exSide);

  double shaft() const;    // first turbo, 0..1 of its top speed
  double shaft2() const;   // second turbo (count 2), 0..1
  double boost() const;    // charge pressure over the atmosphere, share of the target
  double gate() const { return u_[0].gate; }
  double boostBar() const { return (pb_ - kP0) / 1e5; }
  double egt() const { return egt_; }  // the gas temperature it was given (K)
  double mapIn() const { return mapR_; }  // the manifold share it was given
  double bovOpen() const { return bovX; }
  double tDesign() const { return s_.diesel ? 900 : 1100; }  // the gas temperature at full load (K)
  double surgeFlow() const;  // first compressor's flow / its surge flow (< 0: reversed)
  double shaftRpm(int i) const { return i < n_ ? u_[i].w * 9.5492966 : 0; }  // telemetry: shaft speed (rpm)
  int count() const { return n_; }
  bool hasValve() const { return hasValve_; }
  double inducerMm() const { return indMm_; }  // compressor inducer (mm)
  double boostTargetBar() const { return s_.boostBar; }
  double dbgT = 0, dbgC = 0, dbgF = 0;  // tests: the first shaft's torques (turbine, compressor, friction)
  double testK[5] = {1, 1, 1, 1, 1};  // tests: tones (whistle, blade passing), tip clearance noise, inlet rush, surge, inlet pulse

 private:
  static constexpr double kP0 = 101325, kR = 287, kTb = 320, kRho0 = 1.18;
  struct BP {  // state-variable band-pass
    double ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0, k = 1;
    void set(double fc, double q, double sr);
    double tick(double v);
    double voiced(double v);  // the band as a hoarse note of a steady level (about 1)
  };
  struct Unit {
    double J = 3e-5, w = 0, wMax = 1, rEx = 0.033, rT = 0.03, Ac = 0.0013, Lc = 0.35;
    double mc = 0, mcPrev = 0, share = 1, gate = 0, mPk = 0.1, kTurb = 1;
    double ph = 0, zr = 1, zi = 0;  // shaft phase
    double tw[25] = {};             // the orders' levels now, and how many are heard (see voice)
    int nTone = 0;
    double order[25] = {};          // shaft order weights (buzz-saw: every wheel its own)
    double chuff = 0, mt = 0, mwg = 0, c0 = 0, loadT = 0;
    double buzz = 0, rushA = 0, stallA = 0, rc = 1, rs = 0, toneA = 0, whineA = 0, gateA = 0;  // sound, per control step
    BP tip, rush, stall, surge, sing[2], singT[2], tick;
    double f0 = 700, singA = 0, singEnv = 0, vary = 0;  // a surge's note: the inlet pipe's own, its level
    double surgeA = 0, surgeEnv = 0, jit = 0, hood1 = 0, hood2 = 0;
    double fwdPk = 0, tickA = 0, tickEnv = 0, surging = 0;  // surge: the forward flow before a reversal, its "t"
    bool armed = true;
    double whinePh = 0;
    double fm = 0, syncA = 0, tcnA = 0;  // the shaft's speed wander, the unbalance whistle, the tip clearance noise
  };
  void control(double dt, bool sound);
  void voice(double dt);
  double dpComp(const Unit& u, double mc, double un, double un14) const;
  double rnd();

  TurboSpec s_;
  double sr_ = 48000;
  int n_ = 1;
  Unit u_[2];
  double pb_ = kP0, dpbS = 0, bovX = 0, bovV = 0, mBov = 0, aBov = 0.0005, vB = 0.008;
  double dpPk = 2e5, uMax = 520, mDesign = 0.2, kT = 30;
  double rpm_ = 900, mapR_ = 0.3, egt_ = 700, fuel_ = 0;
  unsigned tick_ = 0;
  uint32_t rng_ = 1;
  // sound state
  BP bovA, bovA2, bovB, bovC, bovS, gateF, recLp;
  double hoodA_ = 0.4, jitA_ = 0.02, surgeAtk_ = 0.003, surgeRel_ = 0.001, singAtk_ = 0.003, singRel_ = 0.001, chuffA_ = 0.02;
  double bovK_ = 0, bovBright_ = 0, bovGap_ = 0, bovShock_ = 0, bovPop_ = 0, bovPopLp_ = 0, mBovPrev_ = 0, popA_ = 0.04;
  double tickDecay_ = 0.99;
  double toneK_ = 0.05, syncK_ = 0.005;  // the blades' and the shaft's whistles
  bool cone_ = false;
  double box1_ = 0, box2_ = 0, boxA_ = 0.2;  // the airbox's low-pass
  double pulse_ = 0, pulseK_ = 0.99;  // the engine's breathing
  double chuffLp = 0, amp_ = 1, unitK_ = 1, bovUj = 0;
  bool seqOn_ = false, ccvOpen_ = false;  // sequential: second turbo asked for, its outlet valve open
  bool atmo_ = false, hasValve_ = true, extGate_ = false;
  double indMm_ = 46;
};

}  // namespace grw
