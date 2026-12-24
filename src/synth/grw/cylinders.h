// RenewedEngine: the four-stroke cylinders. Each one is a real volume of gas whose pressure, mass and burnt share are
// followed at every sample: the piston moves (rod and crank), the charge comes in and leaves through the valves (orifice
// flow, choked at blowdown, solved together with the wave in the pipe behind), the mixture burns (Wiebe curve; a diesel's
// premixed knock, then its diffusion burn) and the walls take heat. What the exhaust and the intake play is that flow:
// reversion at a closed throttle, tuning of the runners, a cam's overlap, compression ratio, valve count and spark timing
// all come out of it instead of being drawn. A rotary's chambers and a two-stroke's cylinders (chambers.cpp) follow the
// same gas laws with their own volumes and ports.
#pragma once
#include <algorithm>
#include <vector>

namespace grw {

enum class CylinderKind { FourStroke, Rotary, TwoStroke };

struct CylinderSpec {
  CylinderKind kind = CylinderKind::FourStroke;
  double bore = 0.086, stroke = 0.086;  // m
  double cr = 10;                       // compression ratio
  double rod = 3.3;                     // rod length / crank radius
  double chamber = 654e-6;              // rotary: swept volume of a chamber (m3)
  double caseCr = 1.4;                  // two-stroke: compression ratio of the crankcase
  double inArea = 1e-3;                 // two-stroke: the inlet's bore behind the reeds (m2)
  int valves = 4;                       // per cylinder
  bool diesel = false;
  double exCam[2] = {240, 240}, inCam[2] = {240, 240};  // valve open durations (degrees; second cam: vtec)
  double lobeSep = 110;                 // lobe centres from the gas exchange's top dead centre (degrees)
  std::vector<double> at;               // when each cylinder fires, share of the cycle
};

class Cylinders {
 public:
  /** one cylinder's burn, decided shortly before its spark */
  struct Burn {
    double heat = 0;      // share of the fuel that burns (0: no combustion)
    double fuel = 1;      // the fuel (diesel: share of full load)
    double a50 = 8;       // where half has burnt (degrees after top dead centre)
    double dur = 50;      // length of the burn (degrees)
    double premix = 0;    // diesel: share that burns at once after the ignition delay
    double tail = 0;      // rotary: share still burning slowly in the trailing end of the chamber
  };
  /** the pipe behind a valve: wave arriving, what it becomes */
  struct Pipe { double in = 0, out = 0; };

  void init(const CylinderSpec& s, double sampleRate);
  void reset();
  int count() const { return int(c_.size()); }
  /** gas states around the cylinders; vt: 0..1, share of the second cam; areas in m2 */
  void setGas(double manifoldPa, double intakeK, double backPa, double exhaustK, double exArea, double inArea, double vt);
  /** this cylinder's coming burn (called when due(i)) */
  void setBurn(int i, const Burn& b) { c_[size_t(i)].b = b; c_[size_t(i)].lit = b.heat > 0; }
  /** share of burnt gas in the charge trapped now, and the fresh charge against a full cylinder of outside air */
  double residual(int i) const { return c_[size_t(i)].m > 0 ? c_[size_t(i)].res / c_[size_t(i)].m : 0; }
  double filling(int i) const { return (c_[size_t(i)].m - c_[size_t(i)].res) / mRef_; }
  double pressure(int i) const { return c_[size_t(i)].p; }
  // of this cycle: pressure as the exhaust valve opened, residual share and filling at the spark
  double evoP(int i) const { return c_[size_t(i)].pEvo; }
  double lastRes(int i) const { return c_[size_t(i)].res0; }
  double lastFill(int i) const { return c_[size_t(i)].fill0; }

  /** one sample at this phase of the cycle (0..1): ex[i], in[i] are the pipes behind the valves (a rotary: one of each per
   *  rotor, shared by its three faces) */
  void step(double phase, Pipe* ex, Pipe* in);
  /** the pipe a cylinder empties into */
  int port(int i) const { return s_.kind == CylinderKind::Rotary ? i % 2 : i; }

  // what happened in this step
  double flow(int i) const { return c_[size_t(i)].qx; }  // exhaust flow, in wave units (> 0: out)
  /** how far the cylinder's pressure is above the pipe's (1: the jet goes sonic) */
  double over(int i) const { return 1.1 * std::max(0.0, c_[size_t(i)].p / pBack_ - 1); }
  double work = 0;    // J given to the crank
  double rise = 0;    // pressure change of all the cylinders (bar): what shakes the block
  unsigned due = 0;       // cylinders about to fire (bit per cylinder): setBurn now
  unsigned opened = 0;    // exhaust valves that just opened
  unsigned top = 0;       // pistons at firing top dead centre
  unsigned seated = 0;    // valves that just closed (exhaust: bit i, intake: bit i + 16)

  static constexpr double kUnit = 35000;  // Pa of a wave of 1 in the pipes

 private:
  struct Cyl {
    double at = 0, a = 0;                    // where it fires, its angle (share of the cycle, 0 = firing TDC)
    double p = 1e5, m = 5e-4, res = 0, V = 1e-3;
    double back = 0;                         // burnt gas pushed back into the intake runner (kg)
    double qx = 0, pEvo = 0, send = 1, res0 = 0, fill0 = 0;
    double pc = 1e5, mc = 1e-3, Vc = 1e-3, reed = 0, lost = 0;  // two-stroke: crankcase, reeds, fresh charge gone into the pipe
    double evo = 0, evc = 0, ivo = 0, ivc = 0, kx = 0, ki = 0;  // this cycle's valve events
    bool lit = false;
    Burn b;
  };
  double flowInto(double d, double k2, double z, double pUp) const;
  void initRotary();
  void initTwoStroke();
  void resetChambers();
  void stepRotary(double da, Pipe* ex, Pipe* in);
  void stepTwoStroke(double phase, double da, Pipe* ex, Pipe* in);
  void outOf(Cyl& c, double share, double burntShare);
  double turn_ = 0;                // rotary: where the shaft is in the three turns of a face's cycle (0..1)
  std::vector<float> exPort_, trPort_;  // two-stroke: port areas over a turn (m2)
  CylinderSpec s_;
  std::vector<Cyl> c_;
  std::vector<float> vol_, lift_, burn_;
  double sr_ = 48000, dt_ = 1 / 48000.0, Vd_ = 5e-4, mRef_ = 6e-4, kW_ = 0, rpmA_ = 0, lastPhase_ = 0;
  double cdEx_ = 5e-4, cdIn_ = 7e-4;
  double pMan_ = 4e4, tIn_ = 310, pBack_ = 1.02e5, tEx_ = 900, zEx_ = 5e5, zIn_ = 3e5, vt_ = 0;
};

}  // namespace grw
