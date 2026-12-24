// The engine's sound core of the author's own engine bench (a web page, moteur.js), ported to C++: each cylinder is a
// mass of gas (pressure, temperature, burnt share) between valves that open into real pipes, and all that is heard is
// the flow that leaves the tail pipe and enters the intake. A compressor at the end, like the ear's, keeps an idle
// audible next to a full pull. Four-strokes (the mod's diesels stay on the older network). The bench's turbo, pops,
// gearbox and car stay out: here they are the mod's own.
#pragma once
#include <cstdint>
#include <vector>

namespace grw {

struct PipeSpec {
  std::vector<double> fire;  // per cylinder: its firing top dead centre (degrees, 0..720)
  std::vector<int> col;      // per cylinder: the collector it blows into (0, 1)
  std::vector<double> pri;   // per cylinder: its exhaust runner (m)
  double bore = 86, stroke = 86, cr = 10;  // mm
  double cam[2][4] = {{4, 44, 44, 8}, {4, 44, 44, 8}};  // intake opens before / shuts after, exhaust the same (degrees); [1]: high cam
  bool highCam = false;
  double ai = 0.26;          // the valves' opening, share of the piston's area
  double run[2] = {0.3, 45};  // intake runner (m, mm)
  double priD = 42, sec = 0.35, pipe = 63;  // runner's bore, collector (m), the line's bore (mm)
  int lines = 1;             // whole lines, side by side
  double cross = 0;          // how much the two lines share (an H or X pipe)
  double mid = 1.35, tail = 0.45, chA = 0.42, chB = 0.27;  // m: to the silencer, after it, its two chambers
  double big = 1.9, damp = 0.42, baffle = 0.12, wall = 0.93;  // the silencer: area ratio, how much of the highs it lets by, its inner wall
  double burn = 46;          // burn duration (degrees)
  double idle = 850, red = 7000;
  bool diesel = false, turbo = false;
  double turbine = 3.5e-4;   // m²: the turbine's throat
  double intake = 1;         // the intake's level
};

/** what the car asks for now */
struct PipeCtl {
  double rpm = 900, dth = 0;   // dth: degrees of crank this sample
  double gas = 0;              // the throttle, 0..1
  double boost = 0, gate = 0;  // charge pressure (bar, gauge), wastegate opening
  double Ti = 303, air = 1;    // intake air (K), its oxygen against a dry day
  double midK = 700, tailK = 550;  // the gas in the line (K)
  double retard = 0;           // spark, degrees late
  bool spark = true, high = false;
  double inside = 0;           // 0 heard from outside, 1 in the cabin
};

class PipeEngine {
 public:
  void init(const PipeSpec& s, double sampleRate, uint32_t seed);
  /** the revs jumped (a test, a new car): no transient */
  void setPhase(double degrees);
  /** cylinder c's next charge: the share of its fuel it gets (0: none), how strong it burns, and whether it lights */
  void charge(int c, double fuel, double heat, bool lights) { fuel_[size_t(c)] = fuel; heat_[size_t(c)] = heat; lit_[size_t(c)] = lights; }
  void control(const PipeCtl& c) { ctl_ = c; }
  /** one sample, with the compressor's gain already on it */
  void sample(double& ex, double& in, double& mech);
  int cylinders() const { return n_; }
  uint32_t opened = 0;  // this sample: the cylinders whose exhaust valve has just opened
  double work = 0;      // J on the crank, this sample
  double exhaustK() const { return exT_; }
  double level() const { return env_; }

 private:
  struct Tube {
    std::vector<float> a, b;
    int mask = 0, i = 0;
    double L = 1, S = 1e-3, Z = 1, n = 2, loss = 1, damp = 1, steep = 0, la = 0, lb = 0, oa = 0, ob = 0;
    void init(double len, double mm, double lossK, double dampK, double steepK, double sr);
    void set(double c, double sr);
    void read();
    void write(double x, double y) { a[size_t(i)] = float(x); b[size_t(i)] = float(y); i = (i + 1) & mask; }
  };
  struct Reson {
    double b1 = 0, b2 = 0, g = 0, y1 = 0, y2 = 0;
    void init(double f, double q, double sr);
    double run(double x) { const double y = x * g + b1 * y1 + b2 * y2; y2 = y1; y1 = y; return y; }
  };
  double rnd();
  void block();
  void temps();
  double cylinders_();
  void exhaust();

  PipeSpec s_;
  PipeCtl ctl_;
  double fs_ = 48000, dt_ = 1 / 48000.0, k48_ = 1;
  uint32_t seed_ = 12345;
  int n_ = 4, nc_ = 1, blk_ = 0;
  double Ap_ = 0, Vs_ = 0, Vd_ = 0, Vc_ = 0, tEO_ = 130, jet_ = 1;
  std::vector<float> tV_, tdV_, camI_[2], camE_[2];
  std::vector<double> p_, V_, m_, fb_, mf_, th_, back_, bS_, bD_, bX_, Q_, pA_, fuel_, heat_;
  std::vector<char> burning_, lit_;
  std::vector<Tube> pri_, run_, sec_, mid_, cha_, chb_, tail_;
  double theta_ = 0, pm_ = 1e5, pc_ = 1e5, Vp_ = 2e-3, At_ = 2e-3, thr_ = 0, sumIn_ = 0, dpB_ = 0, exT_ = 700, exT0_ = 0, Mex_ = 0, Mth_ = 0;
  double isum_ = 0, dfuel_ = 0, phi_ = 1, idleSpark_ = 0, tqAcc_ = 0, tqMean_ = 0, tqLast_ = 0;
  int tqN_ = 0;
  double rl_[2] = {}, tip_[2] = {}, tm_[2] = {};
  Reson body_[3], inR_[3];
  double pI_ = 0, z0_ = 0, z1_ = 0, tick_ = 0, hp_[3] = {}, env_ = 0, tickDeg_ = 0;
  double kTip_ = 0.55, kZ0_ = 0.35, kZ1_ = 0.2, kTick_ = 0.985, kHp_ = 0.0022, kAtk_ = 0.02, kRel_ = 0.99996, kMex_ = 0.004, kMth_ = 0.02;
};

}  // namespace grw
