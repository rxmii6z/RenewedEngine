// Physical engine acoustics (port of public/engine-worklet.js): exhaust and intake waveguides built from the car's
// sheet, combustion, turbo, gearbox and final drive, diesel, the "brap" idle of the bridge-port rotary.
// Mono output, processed in blocks (k-rate parameters, as in the web game).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "grw/car_spec.h"
#include "grw/cylinders.h"
#include "grw/pipes.h"
#include "grw/turbo.h"

namespace grw {

struct EngineParams {
  double rpm = 900, throttle = 0, load = 0;
  int gear = -1;  // index in the sheet's gears (0 = R, 1 = N), -1 = no gearbox
  double outRev = 0, gload = 0;
  bool seq = false;
  double interior = 0;
  bool limiter = false;
  double turbo = -1;  // turbine speed from the physics (0..1), -1 = internal model
  double speed = 0;     // car speed (m/s): cooling of the line, the radiator, the air under the bonnet
  double ambient = 15;  // air temperature (°C)
  // RenewedEngine: the weather. Relative humidity (0..1), rain (0..1), the air flowing over the car (its speed and
  // the wind, m/s; -1 = the car's speed)
  double humidity = 0.5, rain = 0, airSpeed = -1;
};

namespace synth {
struct Pipe;
struct Junction;
struct TwoPort;
struct OpenEnd;
struct SVF {
  double ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0, k = 1, lp = 0, bp = 0;
  void set(double fc, double q, double sr);
  double tick(double v0);
};
class Gearbox;
}  // namespace synth

/** render outputs: mono mix (cabin view) and/or separate outputs for spatial sound (nullptr = unused) */
struct SynthOut {
  float* mono = nullptr;     // mix as heard in the car
  float* blast = nullptr;    // if given: the pops are not in mono but here (to add after the limiter)
  float* ex = nullptr;       // exhaust (out of the tips)
  float* in = nullptr;       // intake (+ turbo, hiss)
  float* mech = nullptr;     // mechanical (gearbox, timing drive, fan...)
  float* blastEx = nullptr;  // pops at the exhaust
  float* blastIn = nullptr;  // backfires at the intake
};

class EngineSynth {
 public:
  static inline double testSteep = 0.3, testJet = 1, testEddy = 1;  // the exhaust waves' steepening (0.86 x ~0.35 bar a unit); tests
  static inline bool drawnPuffs = false;  // CylinderModel=0: the drawn puffs instead of the simulated cylinders
  static inline bool oldSound = false;    // CylinderModel=2: every engine on 0.3.0's sound, not the bench's pipes
  EngineSynth(const CarSpec& spec, double sampleRate, bool external = false, uint32_t seed = 0);
  ~EngineSynth();
  /** n samples (one block) with parameters constant over the block */
  void process(float* out, int n, const EngineParams& p);
  void render(const SynthOut& o, int n, const EngineParams& p);
  /** shift transients: "sync", "dog", "clunk"; delay in s */
  void gearboxEvent(const char* kind, double amp, double delay);
  /** ignition cut of a flat shift (s) */
  void flatShift(double seconds);
  /** number of pops since the start (exhaust flames) */
  int pops() const { return pops_; }
  double eddyBlur() const { return eddySum_; }  // samples (rms), all along the line
  double jetSpeed() const { return jetU_; }  // m/s, at the tips
  /** RenewedEngine: bangs that come out of the tip as a flame (at the tip, or downstream of the last muffler and
    *  catalytic converter), since the start, and their energy (cylinder charges) */
  int flames() const { return flames_; }
  double flameEnergy() const { return flameE_; }
  /** thermal state (test probes): gas at the valve, in the middle and at the end of the line, wall in the middle (K),
    *  water, oil, intake air (°C), electric fan (0..1) */
  struct Therm { double egtK, midK, tailK, wallMidK, coolantC, oilC, iatC, fan;
                 // RenewedEngine (telemetry): what a gauge reads. A sheathed EGT probe in the manifold's collector (or at
                 // the turbine inlet) has its own thermal mass; the manifold's, the turbine housing's and the
                 // catalytic converter's metal (K, -1 = none)
                 double probeK = 0, manWallK = -1, turbWallK = -1, catWallK = -1; };
  Therm therm() const;
  /** telemetry: what the engine simulates now (the in-game panel) */
  struct Telemetry {
    double rpm = 0, idle = 0, redline = 0, throttle = 0, load = 0;
    double manifoldBar = 1;     // absolute pressure behind the throttle
    int limiterKind = 1;        // 0 hard, 1 ECU fuel cut, 2 ignition cut, 3 soft, 4 governor
    bool limiter = false, fuelCut = false, flatShift = false, vtec = false, hasVtec = false;
    double cutShare = 0, retard = 0, knock = 0;
    double lambda = 1;          // last fuelled charge (99: air only)
    int misfires = 0, pops = 0;
    bool afterfire = false;
    double unburnt = 0;         // unburnt fuel in the line (cylinder charges)
    bool flame = false;         // a flame in the line now
    double hottestC = 0, catC = -1000;
    Therm th{};
    bool turbo = false, diesel = false, rotary = false;
    int turbos = 0;
    double shaftRpm[2] = {0, 0}, shaftShare = 0, boostBar = 0, boostTarget = 0, gate = 0, bov = 0, surge = 1, turbineC = 0;
    bool hasValve = false;
  };
  Telemetry telemetry() const;
  /** starting thermal state: 0 = cold engine (air temperature), 1 = hot, as after the drive to the start */
  void setWarm(double w, double ambientC = 15);
  /** one thermal step (dt in s): rpm, manifold pressure, boost pressure (0..1), speed (m/s),
    *  share of cylinders cut, ignition retard, load */
  void thermStep(double dt, double rpmV, double mapV, double boostV, double speedV, double cutV, double retV, double chargeV);

  /** pop log for the tests: time (s), amplitude, zone (0 manifold, 1 line, 2 catalytic converter,
    *  3 muffler, 4 tip, 5 intake), energy (cylinder charges burnt) */
  struct AfLog { double t, amp; int zone; double energy; };
  bool logAfterfire = false;
  std::vector<AfLog> afLog;
  /** tests: a pop of this energy (cylinder charges) at this share of the line's length (zone as in AfLog) */
  void testPop(double energy, int zone, double xShare);
  bool testTurboOnly = false;  // tests: only the turbo
  bool testMute = false;   // tests: the engine silent, only the pops (and the gearbox)
  bool popLegacy = false;
  double turboTestK = 1;     // tests: the turbo's sound gain (0 = without it)
  const Turbo* turboModel() const { return turbo ? &tb_ : nullptr; }
  Turbo* turboModelTest() { return turbo ? &tb_ : nullptr; }  // tests: the old pop sound (one shaped pulse through fixed filters), for comparison

 private:
  struct Port {
    double exT = 1e9, exDur = 0.005, exAmp = 0, inT = 1e9, inDur = 0.005, inAmp = 0;
    int64_t inWait = -1;
    double bNorm = 1, kr = 0, kd = 0, er = 1, ed = 1, td = 0.003, disp = 0, nz = 0, inRev = 0, inQ = 1, pw = 1;
    double exRamp = 0.2, revA = 0.00015, revB = 0.0007;
  };
  struct Bang { double t, amp, tr; synth::Junction* j; };
  // exhaust line cell: unburnt fuel, oxygen and total gas n (in cylinder charges), gas and wall temperature
  // (K), sustained flame fl and late-combustion flame ig (s left), zone (0 manifold, 1 pipe, 2 catalytic converter, 3 muffler), acoustic injection point
  // A: flow area (m², big volumes slow the gas down); tw: gas <-> wall exchange time constant (s)
  struct AfCell { double f = 0, o = 0, n = 0, T = 700, Tw = 700, fl = 0, ig = 0; int zone = 1; synth::Junction* j = nullptr; double x = 0, A = 0.003, tw = 0.045; };
  // what a cycle leaves for the exhaust: unburnt fuel, oxygen, gas temperature (K), how late it burns, gas (charges)
  struct AfCharge { double f = 0, o = 0, T = 800, late = 0, n = 0; bool burn = false; };
  bool afEvent(bool sparkOK, double thrT, AfCharge& ch);
  void afRelease(const AfCharge& ch);
  // ---- simulated cylinders (cylinders.h): four-stroke engines
  void setCylGas();
  void cylBurn(int k, bool fires, double fuel, double idleish, double bw, const AfCharge& left);
  void cylStep(bool firingOK);
  double blockSample();
 public:
  struct CylProbe { double evo = 0, evo2 = 0, pk = 0, qMax = 0, qMin = 0, kMax = 0, kMin = 0, res = 0, fill = 0, ex2 = 0, in2 = 0, q1 = 0; int n = 0, k = 0; };
  /** 0..1: this model of car's own small differences (the bonnet's and the body's sound, for the render) */
  double own(int i) const { return own_[i & 15]; }
  double loudDb() const { return loudDb_; }
  /** the four-strokes play on the engine bench's pipes (pipes.h); a rotary and a two-stroke on the older network */
  bool onPipes() const { return pipes_ != nullptr; }
  double pipeGainDb() const;
  double idleFixDb() const { return idleFixDb_; }
  double ovrRef() const { return ovrRef_; }
  /** tests: what goes into the exhaust's saturation (its knee is at 0.6) */
  struct SatProbe { double n = 0, over = 0, peak = 0, in2 = 0, err2 = 0; };
  SatProbe* sat = nullptr;
  CylProbe* probe = nullptr;  // tests: what the cylinders do
 private:
  double charge01() const;
  bool cylOn_ = false;
  // ---- the engine bench's sound core (pipes.h)
  std::unique_ptr<PipeEngine> pipes_;
  bool pipesOn_ = false;
  double pipeOut_ = 1, pipeEx_ = 0, pipeIn_ = 0, pipeMe_ = 0, pipeMono_ = 0, pipeMain_ = 0, pipeUp_ = 1, pipeUpS_ = 1, pipeLp_ = 0, pipeLpA_ = 0.16;
  double pipeCr_ = 10, pipeLobe_ = 110;
  int pipeValves_ = 4;
  std::vector<float>* pipePeaks_ = nullptr;  // (calibration only)
  PipeCtl pipeCtl_;
  PipeSpec pipeSpec() const;
  void pipeCharge(int k, bool fires, double idleish, const AfCharge& left);
  void pipeStep(double cycleHz, bool firingOK, bool ctl);
  void crankStep(double work);
  std::vector<std::array<double, 2>> pull_;  // two-stroke: torque against its best, by rpm (the pipe's power band)
  int face_ = 0;  // rotary: the face firing now (0..5)
  Cylinders cyls_;
  std::vector<Cylinders::Pipe> exP_, inP_;
  std::vector<AfCharge> charge_;
  double exA_ = 1e-3, inA_ = 1e-3, inertia_ = 0.15, dryK_ = 1;
  double crankE_ = 0, crankW_ = 0, crankK_ = 0;  // energy in the crank against its mean (J), the mean work, its speed's change
  double slap_ = 0, rise1_ = 0, blockK_ = 0.02, slapK_ = 0.012, gearK_ = 0, gearTeeth_ = 40;
  synth::SVF blockF_[2], ringF_, slapF_, gearF_;
  void afStep(double dt);
  void afBang(synth::Junction* j, double energy, double rise, double gainK, int zone, double x);
  // direct sound of a pop (what the ear hears outside the pipe): N wave, broadband noise that falls fast,
  // low thump; more muffled when it happens far down the line
  struct Blast { double t = 0, amp = 0, tr = 1, tau = 1, lpA = 1, attH = 1, hpA = 1, body = 0, tailA = 0, tailTau = 1, norm = 1, bnorm = 1;
                 double lp = 0, hp = 0, hpX = 0, tl = 0; bool intake = false; synth::SVF res; };
  // line element on a pop's path to the tip: x0, x1 (m), length, diameter, inlet diameter,
  // kind (0 pipe, 1 catalytic converter, 2 resonator, 3 muffler)
  struct AfElem { double x0, x1, len, d, dIn; int k; };
  void spawnBlast(double amp, double energy, int zone, double x, double delay);
  double blastSample(double* intakePart = nullptr);
  // ---- pops in the exhaust: their own waveguide of the car's line (manifold runner, turbine, pipes, catalytic
  // converter, resonators and mufflers by type, tips), linear, so every pop in flight shares it. Each section has a
  // wave going to the tip and one coming back (rings of kPopRing samples), a delay set by the gas temperature in it
  // and a loss per pass (walls, wool, monolith); the area changes reflect part of the wave
  static constexpr int kPopRing = 1024;
  struct PopSec {
    double x0 = 0, len = 0.1, A = 0.003, g = 1, lpA = 1, D = 4, Z = 1, lpF = 0, lpB = 0, fo = 0, bo = 0;
    bool pipe = true;  // a plain pipe: where a strong wave steepens into a shock
    std::vector<float> f, b;
  };
  struct PopSrc { std::vector<float> fw, bw, dir; int sec = 0; double s = 0; size_t n = 0; };  // dir: radiated straight out (fireball at the tip)
  std::vector<PopSec> popSec;
  std::vector<PopSrc> popSrc;
  std::vector<double> popK_;            // reflection at each junction (pressure waves)
  int popW = 0, popRun = 0;             // write index, samples left to run
  double popR0 = 0.6, popLp0 = 0, popLp0A = 1, popTipR = 0.82, popTipLp = 0, popTipLpA = 1, popU = 0, popTipA = 0.003, popTipC = 550;
  double popOutLp = 0, popOutLpA = 1, popGain = 2e-4;
  void buildPopLine(double xLine, double lineD);
  void popTemps();
  double popSample();
  void spawnPop(double energy, int zone, double x);
  struct Geom;

  void reset();
  // ---- thermal (per block): exhaust line cut in slices (gas and wall), engine (block, water, oil),
  // intake air; the speed of sound in each pipe follows the temperature of the gas in it
  struct TCell { double x = 0, dx = 0.1, d = 0.05, dOut = 0.05, nPar = 1, Cw = 500, Aout = 0.01, mult = 1, eps = 0.8, Tw = 500, Tg = 600; int kind = 1; bool turb = false; };
  std::vector<TCell> tcells;
  std::vector<std::pair<synth::Pipe*, int>> pipeCell;
  void thermApply();
  double tAmb = 288, egtK = 750, tailK = 600, tBlock = 365, tCool = 361, tOil = 355, tIat = 300, dispTot = 0.002, eSize = 1;
  double coldOil = 0, coldCool = 0, fanVisc = 1;
  double egtProbe = -1;  // telemetry: the EGT probe's own temperature (K)
  double humid_ = 0.5, rain_ = 0;  // the weather (EngineParams)
  double rhoK_ = 1;  // the intake air's density against 40 C (combustion pressure)
  bool elecFan = true, efanOn = false;
  double efan = 0, efanPh = 0, vSpeed = 0;
  int nCatCells = 1;
  synth::SVF efanF;
  double engineSample(double rpmT, double thrT, double loadT, bool firingOK);
  double turboSample(double charge, double thrT);
  double rand();
  double gauss() { return (rand() + rand() + rand()) * 0.577; }
  double mrand() { return uni_(mt_); }  // Math.random()

  double SR;
  int cyl;
  bool rotary, diesel, brap, turbo, turboParallel, external;
  bool twoStroke = false;  // RenewedEngine: one firing per turn, four-stroking at light load
  double idle;
  std::array<double, 2> spool;
  bool hasVtec = false;
  double vtecEngage = 0, vtecRelease = 0;
  double popiness, redline;
  struct Tone { double bright = 1, rasp = 0.1, roar = 0.2, pulse = 0.0009, noise = 0.25, gain = 1; } tone;
  std::vector<int> bankOf;
  std::unique_ptr<Geom> geom;
  uint32_t seed_;
  std::mt19937 mt_;
  std::uniform_real_distribution<double> uni_{0.0, 1.0};
  double tbMax;
  std::vector<double> cylK;
  double norm = 1;
  bool calibrated_ = false;
  double burnCov_ = 0.03;  // spread of the burns, one to the next
  double jetU_ = 0, jetN_ = 0;  // the gas speed at the tips (m/s), and what its noise takes of it
  double eddySum_ = 0;          // the eddies' blur all along the line (samples, before its ceiling)
  double jetLvl_ = 0;  // the tailpipe jet's level
  std::unique_ptr<synth::Gearbox> gbx;

  // state
  double phase = 0, rpm = 900, thr = 0, load = 0;
  double thrS = 0, loadS = 0;  // rate-limited targets (throttle travel, torque filter)
  int64_t sampleCount = 0;
  struct Net;
  std::unique_ptr<Net> ex, ad;
  std::vector<Port> ports;
  double limPhase = 0, limDuty = 0.5;
  bool limWasFiring = true, limiterOn = false;
  // the engine's own rev limiter (limiterType): 0 hard (breaker / rotor), 1 ECU fuel cut, 2 race ignition cut,
  // 3 soft (skip-fire), 4 governor; the rpm offset of its bounce, its overshoot, hysteresis, run-up and fall
  int limKind = 1;
  double limOff = 0, limOver = 30, limHyst = 120, limHystNow = 120, limRise = 5000, limFall = 5000;
  bool limFire = true;
  bool armed = false;
  double highTime = 0;
  int crackLeft = 0;
  std::vector<Bang> bangs;
  double popWindow = 0, nextCrackle = 0;
  double visOpen = 0, wander = 0;
  double knock = 0;
  synth::SVF knockF, knockF2;
  double lopePh = 0, lopeF = 4.2, lopeV = 0;
  double carry[2] = {0, 0};
  bool vtOn = false;
  double vt = 0, vtKick = 0;
  double wt = 0.05, wt2 = 0, boost = 0, wg = 0;
  Turbo tb_;              // RenewedEngine: the simulated turbo
  double turboEx_ = 0;    // its exhaust side (turbine, wastegate) this sample
  double tbOutIn_ = 0, tbOutEx_ = 0;  // the turbo's part of the intake and exhaust outputs (this sample)
  synth::SVF hissF;
  // slow curves, refreshed every 8 samples (engineSample)
  int ctl_ = 0;
  double thermDt_ = 0;  // time since the last thermal step
  double mapT_ = 0.4, mapA_ = 1e-3, inGain_ = 0.1, ovrT_ = 0, thrASet_ = -1, tIatSet_ = 0;
  double mechPhase = 0;
  bool fireEv = false;
  int64_t flatLeft = 0;
  bool flat = false;
  synth::SVF tickF;
  double tick = 0;
  bool hasFan = false;
  double fanRatio = 0, fanBlades = 0, fanPh = 0;
  synth::SVF fanF;
  double dcX = 0, dcY = 0, intLp = 0;
  bool fuelCut = false, evCut = false;
  bool cutRamp = true;
  double cutK = 0, cutAcc = 0, retK = 0;  // progressive cut (share of cylinders cut), ignition retard on overrun
  double fcT = 0, extW = -1, map = 0.4, ovr = 0, interior = 0;
  double intakeK = 1;  // soundTone.intake: gain of the intake noise (throttle bodies, open air intake)
  double turboK = 1;   // soundTone.turbo (RenewedEngine): gain of the turbo whistle (a big slow diesel: well under 1)
  double knockK = 1;   // soundTone.knock (RenewedEngine): gain of the diesel clatter
  // acoustics.blower (RenewedEngine): a Roots supercharger's whine, locked to the crank (ratio x lobes per turn)
  bool hasBlower = false;
  std::vector<double> fireAt;  // RenewedEngine: uneven firing, the share of the cycle where each event comes
  double blowerRatio = 0, blowerLobes = 0, blowerK = 1, blowPh = 0;
  synth::SVF blowF;
  double lopeK = 0;  // soundTone.lope: choppy idle of piston engines with a big cam overlap (0 = none)
  double idleAir_ = 0, idleOn_ = 0;  // more manifold pressure (share of outside) for the idle, and how much applies
  double exTrim_ = 1, satTop_ = 1;  // a tuning line: its level set under the output's ceiling, and that ceiling
  double ovrHz_ = 300;  // the ear's measure starts here (Hz)
  double idleFixDb_ = 0, ovrRef_ = 0, ovrW_ = 0, ovrLp_ = 0, ovrE_ = 0;  // the cylinders' idle against the drawn puffs' (dB)
  double own_[16] = {};  // RenewedEngine: this model of car's own small differences (0..1, from its id)
  double tickK_ = 1, altOrder_ = 6.5, efanHz_ = 308;  // tappets' level, the alternator's order, the fan blades' rate
  void eddies();
  double eddy_[8] = {}, eddyA_[8] = {}, eddyB_[8] = {}, eddyD_[8] = {}, eddyHz_ = 200;  // the turbulence of the exhaust gas
  int eddyT_ = 0;
  double loudDb_ = 0;  // this car's loudness against the others at full throttle (dB)
  double idleGainDb = 0, idleW_ = 0;  // soundTone.idleGain (dB) and how much of it applies now
  double idleLp_[4] = {}, idleLpA_ = 0;  // mix, exhaust, intake, block below ~2 kHz: what the idle gain lifts
  double idleMapK = 0, closedMapK = 0;  // soundTone.idleMap: manifold pressure at idle (race engines: throttles well open); soundTone.closedMap: lowest closed-throttle pressure (0.2 on the road)
  double lastPhys = 0, lastJet = 0, lastHiss = 0, lastExh = 0, lastIn = 0;  // last values per output (probes)
  int pops_ = 0;

  // ---- afterfire / backfire: settings from the sheet's "afterfire"
  bool afOn = false;
  double telLam_ = 1;  // telemetry: the last charge's air / fuel (stoichiometric = 1)
  int telMisfires_ = 0, telBangs_ = 0;
  int flames_ = 0;
  double flameE_ = 0;  // telemetry: misfires, pops (any size)
  double afOverrun = 0;     // fuel kept on overrun (0 = stock injection cut, 1 = carburettor / race ITB)
  double afCutDelay = 0.4;  // delay before the overrun injection cut (s)
  bool afIgnLim = false;    // limiter by ignition cut (the mixture goes raw into the exhaust)
  bool afIgnShift = false;  // ignition cut on flat shifts
  double afFilm = 0.5;      // fuel film on the intake walls (0 direct injection ... 1 carburettor / ITB)
  // fuel system (sheet's "afterfire.fuel"): carb, spi (single point), mpi (multi point), di (direct), race (race ECU)
  double afLamOv = 1.08;    // mixture on overrun before the cut (λ; carburettor: rich idle circuit)
  double afCompUp = 0.9;    // extra fuel for the film laid down on opening (ECU, or the carburettor's accelerator pump)
  double afCompDown = 0.9;  // less fuel for the film that evaporates on lift-off (0: carburettor, nothing corrects it)
  bool afCarb = false;      // carburettor: on overrun only the idle circuit feeds
  double afAtom = 0;        // misfires from poor atomisation at closed throttle and high revs (carburettor)
  double afFactory = 0;
  double afTurbX = -1;      // turbine position on the line (m), -1 without turbo
  bool afAls = false;       // anti-lag (rally turbo)
  double afOverlapK = -1;   // forced cam overlap (otherwise computed from the cams)
  double vcyl = 0.0005;     // displacement of one cylinder (m³)
  double afArea = 0.003;    // flow area of the line (m²)
  double afLen = 3;         // total length of the line (m)
  double afCellCap0 = 1;    // cell volume / one cylinder's displacement
  double afScale = 1;       // reference amplitude (cylinder size, line area)
  // state
  std::vector<AfCell> cells;
  double film = 0, tipF = 0, tipFl = 0, afClock = 0;
  int afTick = 0;
  std::vector<Bang> ibangs;
  std::vector<Blast> blasts;
  double blLp = 0, blEnv = 0;
  double outEx_ = 0, outIn_ = 0, outMech_ = 0, dcEx_[2] = {0, 0}, dcIn_[2] = {0, 0}, dcMe_[2] = {0, 0};
  std::vector<AfElem> afElems;
  double afTipD = 60, afBodyF = 120;
  synth::Junction* intakeJ = nullptr;
  synth::Junction* tipJ = nullptr;
};

}  // namespace grw
