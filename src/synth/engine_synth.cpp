// Port of public/engine-worklet.js. The detailed physical explanations are in the JavaScript version; here we
// keep the same structure (Pipe, Junction, TwoPort, OpenEnd, Gearbox, EngineProcessor) and the same constants.
#include "grw/engine_synth.h"

#include <algorithm>
#include <cmath>
#include <deque>

#include "grw/jsmath.h"

namespace grw {

namespace synth {

constexpr double PI = kPi;

void SVF::set(double fc, double q, double sr) {
  const double g = std::tan((PI * std::min(fc, sr * 0.45)) / sr);
  k = 1 / q;
  a1 = 1 / (1 + g * (g + k));
  a2 = g * a1;
  a3 = g * a2;
}
double SVF::tick(double v0) {
  const double v3 = v0 - ic2;
  const double v1 = a1 * ic1 + a2 * v3;
  const double v2 = ic2 + a2 * ic1 + a3 * v3;
  ic1 = 2 * v1 - ic1;
  ic2 = 2 * v2 - ic2;
  lp = v2;
  bp = v1;
  return v2;
}

struct Pipe {
  double len, area, tempK, dmm = 0, xm = 0, yT = 1;
  static constexpr int N = 2048, MASK = N - 1;
  std::vector<float> fwd, bwd;
  int i = 0;
  double d = 4, k, g, sr;
  double lpA = 0, lpB = 0, aA = 0, aB = 0, oA = 0, oB = 0;
  Pipe(double len_, double area_, double tempK_, double lossHz, double lossG, double sr_)
      : len(len_), area(area_), tempK(tempK_), fwd(N, 0.f), bwd(N, 0.f), k(1 - std::exp((-2 * PI * lossHz) / sr_)), g(lossG), sr(sr_) {
    setTemp(1);
  }
  void setTemp(double f) {
    const double c = 331 * std::sqrt((tempK * f) / 273);
    d = std::max(1.5, std::min(double(N - 4), (len / c) * sr));
  }
  // gas temperature (K): speed of sound, and admittance A/(ρc) ∝ A·√T (hot gas is less dense: at the boundary
  // between hot and cooled gas, part of the wave is reflected)
  void setTempK(double T) {
    const double c = 331 * std::sqrt(T / 273);
    d = std::max(1.5, std::min(double(N - 4), (len / c) * sr));
    yT = std::sqrt(T / 900);
  }
  double read(const std::vector<float>& buf) const {
    double p = i - d;
    if (p < 0) p += N;
    const int i0 = int(p);
    const double fr = p - i0;
    const double a = buf[i0 & MASK], b = buf[(i0 + 1) & MASK];
    return a + (b - a) * fr;
  }
  void arrive() {
    lpB += (read(fwd) - lpB) * k;
    lpA += (read(bwd) - lpA) * k;
    aB = lpB * g;
    aA = lpA * g;
  }
  void commit() {
    fwd[i] = float(oA);
    bwd[i] = float(oB);
    i = (i + 1) & MASK;
  }
};

using End = std::pair<Pipe*, int>;

struct Junction {
  std::vector<End> ends;
  std::vector<double> yMul;
  double ext = 0, p = 0;
  explicit Junction(std::vector<End> e) : ends(std::move(e)), yMul(ends.size(), 1.0) {}
  void scatter() {
    double s = 0, y = 0;
    for (size_t j = 0; j < ends.size(); j++) {
      const auto& [pipe, end] = ends[j];
      const double Y = pipe->area * pipe->yT * yMul[j];
      s += Y * (end == 0 ? pipe->aA : pipe->aB);
      y += Y;
    }
    const double pJ = (2 * s) / y + ext;
    p = pJ;
    for (auto& [pipe, end] : ends) {
      if (end == 0) pipe->oA = pJ - pipe->aA;
      else pipe->oB = pJ - pipe->aB;
    }
  }
};

struct TwoPort {
  Pipe *up, *down;
  double T, R, k, l1 = 0, l2 = 0;
  bool secondary = false;
  TwoPort(Pipe* u, Pipe* dn, double T_, double R_, double fc, double sr)
      : up(u), down(dn), T(T_), R(R_), k(1 - std::exp((-2 * PI * fc) / sr)) {}
  void scatter() {
    const double a1 = up->aB, a2 = down->aA;
    l1 += (a1 - l1) * k;
    l2 += (a2 - l2) * k;
    up->oB = R * a1 + T * l2;
    down->oA = T * l1 + R * a2;
  }
};

struct OpenEnd {
  Pipe* pipe;
  double k, kr, kh;
  double lp = 0, prevU = 0, out = 0, jet = 0, hpX = 0, hpY = 0, jl = 0, gain = 1;
  OpenEnd(Pipe* p, double fc, double radHz, double sr)
      : pipe(p), k(1 - std::exp((-2 * PI * fc) / sr)), kr(1 - std::exp((-2 * PI * radHz) / sr)), kh(1 - std::exp((-2 * PI * 7000) / sr)) {}
  template <class Rng>
  void scatter(Rng& mrand) {
    const double a = pipe->aB;
    lp += (a - lp) * k;
    const double r = -0.96 * lp;
    pipe->oB = r;
    const double u = a - r;
    out += (u - prevU - out) * kr;
    prevU = u;
    const double nz = mrand() * 2 - 1;
    const double hp = nz - hpX + 0.9 * hpY;
    hpX = nz;
    hpY = hp;
    jl += (hp - jl) * kh;
    const double v = u > 0 ? u : 0;
    jet = jl * v * v;
  }
};

// ---------------------------------------------------------------- gearbox and final drive

struct ShiftSound {
  std::vector<std::array<double, 3>> modes;
  std::array<double, 3> noise;
  double amp;
};
const ShiftSound* shiftSound(const std::string& kind) {
  static const ShiftSound sync{{{2350, 0.012, 1}, {3720, 0.008, 0.7}, {5150, 0.005, 0.5}}, {4200, 0.005, 0.8}, 0.010};
  static const ShiftSound dog{{{880, 0.03, 0.7}, {1640, 0.024, 1}, {2790, 0.016, 0.8}, {4310, 0.01, 0.55}}, {3000, 0.004, 1.2}, 0.05};
  static const ShiftSound clunk{{{68, 0.07, 1}, {142, 0.045, 0.5}, {310, 0.022, 0.35}}, {700, 0.008, 0.4}, 0.045};
  if (kind == "sync") return &sync;
  if (kind == "dog") return &dog;
  if (kind == "clunk") return &clunk;
  return nullptr;
}

class Gearbox {
 public:
  struct Mesh {
    double e = 0;
    bool spur = false, loaded = true;
    double ph = 0;
    std::array<double, 4> a{}, t{};
  };
  std::vector<double> gears;
  int sh;
  double zPin;
  bool seq = false;
  std::vector<double> e;
  std::vector<std::array<double, 3>> res;
  std::vector<Mesh> meshes;
  Mesh fd;
  int gear = -2;
  double nIn = 0, nOut = 0, T = 0, phIn = 0, phOut = 0, aj = 0, pj = 0;
  std::deque<std::array<double, 2>> rq;
  double rN = 0, rLeft = 0, rattle = 0;
  SVF rF1, rF2, rF3, tnF;
  struct Ev { int64_t n; std::string kind; double amp; };
  std::vector<Ev> evq;
  struct Mode { double f, ph, a, d; };
  std::deque<Mode> modes;
  double tnA = 0, tnD = 0;
  double SR;
  std::mt19937* mt;
  std::uniform_real_distribution<double> uni{0.0, 1.0};
  double mrand() { return uni(*mt); }

  Gearbox(const std::vector<double>& g, int shafts, double pinion, double seedK, double sr, std::mt19937* m)
      : gears(g), sh(shafts == 2 ? 2 : 3), zPin(pinion), SR(sr), mt(m) {
    const double CK = 20.0 / 32;
    for (size_t i = 0; i < gears.size(); i++) {
      const double a = std::fabs(gears[i]);
      double v;
      if (i == 1) v = 0;
      else if (i == 0) v = sh == 3 ? CK * 13 : 12;
      else if (sh == 3) {
        if (std::fabs(a - 1) < 0.03) v = -1;
        else v = CK * jsRound(52 / (1 + a / 1.6));
      } else v = jsRound(56 / (1 + a));
      e.push_back(v);
    }
    // casing randomness: same generator as the web game (JavaScript double arithmetic)
    int64_t s = int32_t(uint32_t(int64_t(seedK * 7919)));
    auto rnd = [&]() {
      const double v = double(s) * 1103515245.0 + 12345.0;
      s = int64_t(v) & 0x7fffffff;
      return double(s) / 0x7fffffff;
    };
    for (int k = 0; k < 3; k++) {
      const double fr = 700 + k * 900 + rnd() * 800;
      const double bw = fr * (0.05 + 0.04 * rnd());
      const double a = 1 + 1.5 * rnd();
      res.push_back({fr, bw, a});
    }
    fd.e = zPin;
    rF1.set(2700, 4, SR);
    rF2.set(4900, 5, SR);
    rF3.set(1300, 2, SR);
  }

  void build(int g) {
    gear = g;
    const std::vector<Mesh> old = meshes;
    std::vector<Mesh> M;
    auto add = [&](double ee, bool spur, bool loaded) {
      if (!(ee > 0)) return;
      const Mesh* prev = nullptr;
      for (auto& m : old) if (std::fabs(m.e - ee) < 1e-6) { prev = &m; break; }
      Mesh m;
      m.e = ee; m.spur = spur; m.loaded = loaded;
      m.ph = prev ? prev->ph : mrand();
      if (prev) m.a = prev->a;
      M.push_back(m);
    };
    const int n = int(e.size());
    if (sh == 3) {
      const bool direct = g >= 2 && e[g] < 0;
      add(20, seq, g == 0 || (g >= 2 && !direct));
      if (g == 0) add(e[0], true, true);
      for (int i = 2; i < n; i++) add(e[i], seq, i == g);
    } else {
      if (g == 0) add(e[0], true, true);
      for (int i = 2; i < n; i++) add(e[i], seq, i == g);
    }
    meshes = M;
  }

  void queue(const std::string& kind, double amp, double delay) {
    if (evq.size() < 8) evq.push_back({std::max<int64_t>(0, int64_t(jsRound(delay * SR))), kind, amp});
  }

  void fire(const std::string& kind, double amp) {
    const ShiftSound* S = shiftSound(kind);
    if (!S) return;
    const double k = S->amp * amp * (seq && kind == "clunk" ? 1.6 : 1);
    for (auto& [f, tau, a] : S->modes) {
      if (modes.size() >= 16) modes.pop_front();
      const double ff = f * (0.96 + 0.08 * mrand());
      const double ph = mrand();
      const double aa = k * a * (0.8 + 0.4 * mrand());
      modes.push_back({ff, ph, aa, std::exp(-1 / (tau * SR))});
    }
    tnF.set(S->noise[0] * (0.9 + 0.2 * mrand()), 1.2, SR);
    tnA = std::max(tnA, k * S->noise[2]);
    tnD = std::exp(-1 / (S->noise[1] * SR));
  }

  double resK(double f) const {
    double r = 1;
    for (auto& [fr, bw, a] : res) { const double x = (f - fr) / bw; r += a / (1 + x * x); }
    return r;
  }

  void block(int g, double outRev, double Tq, double rpm, bool sq) {
    if (sq != seq) { seq = sq; gear = -2; }
    if (g != gear) build(g);
    nOut = std::fabs(outRev);
    nIn = g == 1 ? rpm / 60 : nOut * std::fabs(g < int(gears.size()) ? gears[g] : 0);
    T += (Tq - T) * 0.3;
    const double aT = std::min(1.5, std::fabs(T));
    static const double HEL[4] = {1, 0.22, 0.07, 0}, SPUR[4] = {1, 0.55, 0.32, 0.18};
    auto setM = [&](Mesh& m, double f, double base, double L) {
      const double* H = m.spur ? SPUR : HEL;
      const double spd = std::min(1.4, std::pow(f / 1200, 0.7));
      for (int k = 0; k < 4; k++) {
        const double fk = f * (k + 1);
        m.t[k] = f > 25 && fk < 15000 && (m.loaded || k == 0) ? base * L * spd * H[k] * resK(fk) : 0;
      }
    };
    for (Mesh& m : meshes) {
      const double f = nIn * m.e;
      if (m.loaded) {
        const double L = m.spur ? 0.35 + 0.65 * aT : 0.1 + 0.9 * aT;
        setM(m, f, m.spur ? (seq && g != 0 ? 0.03 : 0.075) : 0.0075, L);
      } else setM(m, f, m.spur ? 0.004 : 0.0007, 1);
    }
    fd.loaded = true;
    fd.spur = false;
    setM(fd, nOut * zPin, 0.0032, (0.12 + 0.88 * aT) * (T < 0 ? 1.4 : 1));
    double rk = 0;
    if (g == 1) rk = std::min(1.0, std::max(0.0, (1700 - rpm) / 700)) * (seq ? 0.5 : 0.3);
    else if (g >= 2) rk = 0.5 * std::min(1.0, std::max(0.0, (1700 - rpm) / 600)) * std::min(1.0, aT * 2);
    rattle = rk * (seq ? 1.2 : 0.75);
  }

  template <class Rand>
  double sample(bool fireEv, Rand& rand) {
    double y = 0;
    aj += (rand() - aj) * 0.02;
    pj += (rand() - pj) * 0.005;
    const double fm = 1 + 0.003 * pj;
    phIn += nIn / SR; if (phIn > 1) phIn -= 1;
    phOut += nOut / SR; if (phOut > 1) phOut -= 1;
    const double amIn = std::sin(phIn * 6.283185307), amOut = std::sin(phOut * 6.283185307);
    for (size_t j = 0; j <= meshes.size(); j++) {
      Mesh& m = j < meshes.size() ? meshes[j] : fd;
      auto& a = m.a;
      auto& t = m.t;
      for (int q = 0; q < 4; q++) a[q] += (t[q] - a[q]) * 0.004;
      if (a[0] < 1e-6 && t[0] == 0) continue;
      const double f = (j < meshes.size() ? nIn * m.e : nOut * zPin) * fm;
      m.ph += f / SR; if (m.ph > 1) m.ph -= 1;
      const double w = m.ph * 6.283185307;
      const double s1 = std::sin(w);
      double v = a[0] * s1;
      if (a[1] > 1e-7) {
        const double c2 = 2 * std::cos(w);
        const double s2 = c2 * s1, s3 = c2 * s2 - s1, s4 = c2 * s3 - s2;
        v += a[1] * s2 + a[2] * s3 + a[3] * s4;
      }
      const double mk = m.spur ? 1.5 : 1;
      y += v * (1 + 0.14 * mk * amIn) * (1 + 0.1 * mk * amOut) * (1 + 0.3 * aj);
    }
    if (fireEv && rattle > 0.02 && rq.size() < 6) {
      const int n = 1 + int(std::floor(mrand() * 3));
      double d = 0;
      for (int i = 0; i < n; i++) {
        d += jsRound((0.0003 + mrand() * 0.0012) * SR);
        rq.push_back({d, rattle * (0.4 + 0.6 * mrand()) / (1 + i)});
      }
    }
    for (size_t i = rq.size(); i-- > 0;) {
      if (--rq[i][0] <= 0) { rN = std::max(rN, rq[i][1]); rLeft = 0.01 * SR; rq.erase(rq.begin() + i); }
    }
    if (rLeft > 0) {
      rLeft--;
      const double x = rand() * rN;
      rN *= 0.8;
      rF1.tick(x); rF2.tick(x); rF3.tick(x);
      y += (rF1.bp + 0.8 * rF2.bp + 0.5 * rF3.bp) * 0.3;
    }
    for (size_t i = evq.size(); i-- > 0;) {
      if (--evq[i].n <= 0) { const Ev ev = evq[i]; evq.erase(evq.begin() + i); fire(ev.kind, ev.amp); }
    }
    for (size_t i = modes.size(); i-- > 0;) {
      Mode& md = modes[i];
      md.ph += md.f / SR; if (md.ph > 1) md.ph -= 1;
      y += md.a * std::sin(md.ph * 6.283185307);
      md.a *= md.d;
      if (md.a < 1e-5) modes.erase(modes.begin() + i);
    }
    if (tnA > 1e-5) {
      tnF.tick(rand() * tnA);
      y += tnF.bp * 2;
      tnA *= tnD;
    }
    return y;
  }
};

}  // namespace synth

using namespace synth;

// ---------------------------------------------------------------- geometry (`acoustics` format of carSpec.ts)

struct EngineSynth::Geom {
  double exCam[2] = {230, 230}, inCam[2] = {230, 230};
  std::vector<int> firing;
  double bore = 0, stroke = 0;
  struct {
    std::string layout = "4-2-1";
    double primary[2] = {0.4, 37};
    std::vector<double> primaryLens;
    double secondary[2] = {0.45, 43}, uppipe[2] = {0, 0}, cross[2] = {0, 0}, dump[2] = {0.45, 62};
    bool hasCross = false;
  } manifold;
  bool hasFan = false;
  double fanRatio = 0, fanBlades = 0;
  struct LineEl { std::string k; double len, d; std::string type; };  // type: muffler build (chambered, straight, turbo)
  std::vector<LineEl> line;
  struct { int n = 1; double len = 0.2, d = 45; } tips;
  struct {
    double runner[2] = {0.32, 38};
    bool itb = false;
    double tb = 60, plenum[2] = {0.3, 80}, duct[2] = {0.5, 65}, airbox[2] = {0.3, 160}, snorkel[2] = {0.3, 60};
    bool hasDuct = true, hasVis = false;
    double visRpm = 0, visArea = 1;
  } intake;
};

namespace {
void pair2(const json::Value& v, double* out) {
  if (v.isArray()) { out[0] = v[0].number(out[0]); out[1] = v[1].number(out[1]); }
}
void cam2(const json::Value& v, double* out) {
  if (v.isNumber()) out[0] = out[1] = v.num;
  else if (v.isArray()) { out[0] = v[0].number(); out[1] = v[1].number(); }
}
constexpr double D0 = 40;
inline double AREA(double d) { return (d / D0) * (d / D0); }
}  // namespace

struct EngineSynth::Net {
  std::vector<std::unique_ptr<Pipe>> pipes;
  std::vector<std::unique_ptr<Junction>> junctions;
  std::vector<std::unique_ptr<TwoPort>> twoports;
  std::vector<Pipe*> valves;
  std::vector<TwoPort*> turbines;
  std::vector<std::unique_ptr<OpenEnd>> opens;
  Junction* popJ = nullptr;
  Junction* bangJ = nullptr;
  std::vector<std::pair<double, Junction*>> lineJ;  // junctions of the line and their position (m from the valves)
  std::vector<Junction*> manJ;                      // manifold(s), before the line
  std::vector<std::array<double, 3>> zones;         // [x0, x1, zone]: 2 catalytic converter, 3 muffler / resonator
  double xLine = 0, len = 0;
  std::vector<std::pair<Junction*, int>> thr;
  Junction* vis = nullptr;
  OpenEnd* open = nullptr;
};

EngineSynth::EngineSynth(const CarSpec& sp, double sampleRate, bool ext, uint32_t sd)
    : SR(sampleRate), mt_(sd ? sd : std::random_device{}()) {
  const json::Value& p = sp.raw;
  cyl = sp.cylinders > 0 ? sp.cylinders : 4;
  rotary = sp.engineType == EngineType::Rotary;
  diesel = sp.engineType == EngineType::Diesel;
  twoStroke = sp.engineType == EngineType::TwoStroke;
  idle = sp.idleRpm > 0 ? sp.idleRpm : 800;
  brap = rotary && sp.bridgePort;
  turbo = sp.turbo;
  turboParallel = sp.turboParallel;
  spool = p["turboSpool"].isArray() ? sp.turboSpool : std::array<double, 2>{1800, 1900};
  if (const json::Value* v = p.find("vtec")) {
    hasVtec = true;
    vtecEngage = (*v)["engage"].number();
    vtecRelease = (*v)["release"].number();
  }
  external = ext;
  popiness = diesel ? 0 : p["popiness"].number(0.6);
  redline = sp.redlineRpm > 0 ? sp.redlineRpm : 7500;
  const json::Value& t = p["soundTone"];
  tone.bright = t["bright"].number(tone.bright);
  tone.rasp = t["rasp"].number(tone.rasp);
  tone.roar = t["roar"].number(tone.roar);
  tone.pulse = t["pulse"].number(tone.pulse);
  tone.noise = t["noise"].number(tone.noise);
  tone.gain = t["gain"].number(tone.gain);
  idleMapK = t["idleMap"].number(0);
  idleGainDb = std::max(0.0, std::min(18.0, t["idleGain"].number(0)));
  closedMapK = t["closedMap"].number(0);
  lopeK = rotary || diesel ? 0 : std::max(0.0, std::min(1.0, t["lope"].number(0)));
  if (lopeK > 0) brap = true;
  intakeK = std::max(0.0, t["intake"].number(1));
  turboK = std::max(0.0, t["turbo"].number(1));
  knockK = std::max(0.0, t["knock"].number(1));
  if (p["exhaustBanks"].isArray()) for (auto& b : p["exhaustBanks"].arr) bankOf.push_back(int(b.number()));
  else bankOf = {0, 1, 0, 1};

  // geometry: default values (defaultGeom), then the car's sheet (key by key, like Object.assign)
  geom = std::make_unique<Geom>();
  Geom& G = *geom;
  G.line = {{"pipe", 0.4, 50}, {"cat", 0.3, 115}, {"pipe", 1.0, 50}, {"res", 0.35, 100}, {"pipe", 1.2, 50}, {"muffler", 0.45, 180}};
  if (rotary) {
    G.exCam[0] = G.exCam[1] = 393; G.inCam[0] = G.inCam[1] = 330;
    G.manifold.layout = turbo ? "rotary-turbo" : "4-1";
    G.manifold.primary[0] = 0.16; G.manifold.primary[1] = 48;
    G.manifold.dump[0] = 0.45; G.manifold.dump[1] = 62;
    G.tips = {2, 0.15, 60};
  } else if (cyl >= 6) {
    G.exCam[0] = G.exCam[1] = 236; G.inCam[0] = G.inCam[1] = 240;
    G.firing = {1, 5, 3, 6, 2, 4};
    G.manifold.layout = turbo ? "3-1x2-turbo" : "4-1";
    G.manifold.primary[0] = 0.25; G.manifold.primary[1] = 38;
    G.manifold.dump[0] = 0.7; G.manifold.dump[1] = 58;
    G.tips = {1, 0.2, 70};
  } else {
    G.firing = {1, 3, 4, 2};
  }
  const json::Value& A = p["acoustics"];
  if (A.isObject()) {
    if (A.find("bore")) G.bore = A["bore"].number();
    if (A.find("stroke")) G.stroke = A["stroke"].number();
    if (A.find("firing")) { G.firing.clear(); for (auto& f : A["firing"].arr) G.firing.push_back(int(f.number())); }
    if (A.find("exCam")) cam2(A["exCam"], G.exCam);
    if (A.find("inCam")) cam2(A["inCam"], G.inCam);
    if (const json::Value* M = A.find("manifold")) {
      auto& m = G.manifold;
      m = {};
      m.layout = (*M)["layout"].string();
      pair2((*M)["primary"], m.primary);
      if ((*M)["primaryLens"].isArray()) for (auto& l : (*M)["primaryLens"].arr) m.primaryLens.push_back(l.number());
      pair2((*M)["secondary"], m.secondary);
      pair2((*M)["uppipe"], m.uppipe);
      if ((*M)["cross"].isArray()) { m.hasCross = true; pair2((*M)["cross"], m.cross); }
      pair2((*M)["dump"], m.dump);
    }
    if (const json::Value* F = A.find("fan")) { G.hasFan = true; G.fanRatio = (*F)["ratio"].number(); G.fanBlades = (*F)["blades"].number(); }
    fireAt.clear();
    if (A["fireAt"].isArray() && !rotary && int(A["fireAt"].arr.size()) == cyl) {  // RenewedEngine: degrees in the cycle
      const double per = twoStroke ? 360 : 720;
      for (auto& f : A["fireAt"].arr) fireAt.push_back(std::fmod(f.number() / per + 1, 1.0));
    }
    if (const json::Value* B = A.find("blower")) {  // RenewedEngine
      hasBlower = true;
      blowerRatio = (*B)["ratio"].number(1.5);
      blowerLobes = (*B)["lobes"].number(6);
      blowerK = std::max(0.0, (*B)["gain"].number(1));
    }
    if (const json::Value* L = A.find("line")) {
      G.line.clear();
      for (auto& e : L->arr) G.line.push_back({e["k"].string(), e["len"].number(), e["d"].number(), e["type"].string()});
    }
    if (const json::Value* T = A.find("tips")) G.tips = {int((*T)["n"].number(1)), (*T)["len"].number(0.2), (*T)["d"].number(45)};
    if (const json::Value* I = A.find("intake")) {
      auto& in = G.intake;
      in = {};
      pair2((*I)["runner"], in.runner);
      in.itb = (*I)["throttle"].string() == "itb";
      in.tb = (*I)["tb"].number(60);
      pair2((*I)["plenum"], in.plenum);
      in.hasDuct = (*I)["duct"].isArray();
      pair2((*I)["duct"], in.duct);
      pair2((*I)["airbox"], in.airbox);
      pair2((*I)["snorkel"], in.snorkel);
      if (const json::Value* V = I->find("vis")) { in.hasVis = true; in.visRpm = (*V)["rpm"].number(); in.visArea = (*V)["area"].number(1); }
    }
  }
  hasFan = G.hasFan;
  fanRatio = G.fanRatio;
  fanBlades = G.fanBlades;

  seed_ = 12345 + uint32_t(mrand() * 1e6);
  const double vcc = rotary ? 654 : G.bore > 0 && G.stroke > 0 ? (kPi / 4) * G.bore * G.bore * G.stroke / 1000 : 400;
  // afterfire: the car's injection / ignition strategy (sheet's "afterfire")
  vcyl = vcc * 1e-6;
  dispTot = vcyl * (rotary ? 4 : std::max(1, cyl));
  eSize = std::max(0.4, dispTot / 0.002) * (turbo ? 1.4 : 1);
  elecFan = !hasFan && t["elecFan"].number(1) > 0.5;
  afOn = !diesel && !external;
  if (const json::Value* AF = p.find("afterfire")) {
    // defaults of the fuel system type, then the sheet's settings
    std::string fs = (*AF)["fuel"].string();
    if (fs.empty()) fs = (*AF)["overrunFuel"].number(0) > 0 && (*AF)["limiter"].string() == "ignition" ? "race" : "mpi";
    struct FS { double overrun, cutDelay, film, lamOv, up, down, atom; };
    // carburettor: no overrun cut, rich idle circuit, big wet film, accelerator pump, misfires at high revs with a
    // closed throttle; single point: wet manifold film, old ECU that half corrects, slow cut;
    // multi point: leaner overrun then cut, film compensated; direct: no film;
    // race ECU: rich map kept on part of the overrun cycles
    const FS d = fs == "carb" ? FS{1, 0, 1.0, 1.15, 1.3, 0, 0.1}
               : fs == "spi"  ? FS{0, 0.45, 0.75, 1.0, 0.6, 0.5, 0.04}
               : fs == "di"   ? FS{0, 0.25, 0.02, 1.1, 1, 1, 0}
               : fs == "race" ? FS{0.4, 0, 0.6, 0.9, 0.8, 0.6, 0.08}
                              : FS{0, 0.3, 0.35, 1.08, 0.9, 0.9, 0};
    auto num = [&](const char* k, double def) { const json::Value* v = AF->find(k); return v ? v->number(def) : def; };
    afOverrun = std::max(0.0, std::min(1.0, num("overrunFuel", d.overrun)));
    afCutDelay = std::max(0.0, num("cutDelay", d.cutDelay));
    afIgnLim = (*AF)["limiter"].string() == "ignition";
    afIgnShift = (*AF)["shiftCut"].string() == "ignition";
    afFilm = std::max(0.0, std::min(1.0, num("film", d.film)));
    afLamOv = std::max(0.6, num("lambdaOverrun", d.lamOv));
    afCompUp = d.up;
    afCompDown = d.down;
    afAtom = d.atom;
    afCarb = fs == "carb";
    afAls = (*AF)["als"].boolean(false);
    afOverlapK = (*AF)["overlap"].number(-1);
  }
  // RenewedEngine: the rev limiter of this engine ("limiterType"), by default from its fuel system: a carburettor's
  // breaker or rotor cut (old cars), an ECU's fuel cut, a race ECU's ignition cut, a diesel's governor
  {
    std::string lt = p["limiterType"].string();
    if (lt.empty()) {
      const json::Value* AF = p.find("afterfire");
      const std::string fs = AF ? (*AF)["fuel"].string() : "";
      lt = diesel ? "governor" : fs == "carb" ? "hard" : afIgnLim ? "race" : "ecu";
    }
    // the cut's hysteresis and the engine's run-up and fall (rpm, rpm/s) set the bounce and its rate; a high-revving
    // engine (light flywheel) runs up and falls faster
    struct LK { int kind; double over, hyst, rise, fall; };
    const LK k = lt == "hard"     ? LK{0, 40, 260, 3600, 4400}   // ~7 Hz, a deep "ra-ta-ta"
               : lt == "race"     ? LK{2, 20, 150, 7000, 6000}   // ~20 Hz, sharp, with bangs (ignition cut)
               : lt == "soft"     ? LK{3, 15, 25, 3000, 3000}    // skip-fire: steady revs, a rough hum
               : lt == "governor" ? LK{4, 0, 0, 0, 0}            // no cut: the fuel tapers off
                                  : LK{1, 30, 180, 5000, 5000};  // ~12 Hz, a quick "brrrap"
    // (a bike's limit lies higher: same rate, a deeper drop in rpm)
    const double fast = std::max(1.0, std::min(2.0, redline / 6500));
    limKind = k.kind; limOver = k.over * fast; limHyst = k.hyst * fast; limRise = k.rise * fast; limFall = k.fall * fast;
  }
  tbMax = 0.0026 * std::sqrt(vcc / 400);
  if (turbo) {
    // RenewedEngine: the turbo's hardware (engine sheet "turboSpec"), the rest from the engine
    TurboSpec ts;
    const json::Value& TS = p["turboSpec"];
    ts.inducerMm = TS["inducer"].number(0);
    if (TS["blades"].isArray()) { ts.bladesFull = int(TS["blades"][0].number(6)); ts.bladesSplit = int(TS["blades"][1].number(6)); }
    ts.turbineBlades = int(TS["turbineBlades"].number(11));
    ts.diesel = diesel;
    ts.valve = TS["valve"].string().empty() ? (diesel ? "none" : "recirc") : TS["valve"].string();
    ts.gate = TS["gate"].string().empty() ? "internal" : TS["gate"].string();
    ts.pipingL = TS["piping"].number(0);
    ts.gain = TS["gain"].number(1);
    ts.boostBar = sp.turboBoost > 0 ? sp.turboBoost : 0.8;
    ts.spoolRpm = spool[0] + spool[1];
    ts.dispL = dispTot * 1000;
    ts.redline = redline;
    ts.count = rotary || turboParallel ? 2 : 1;
    ts.sequential = rotary;
    tb_.init(ts, SR, seed_);
  }
  for (int i = 0; i < (rotary ? 2 : cyl); i++) cylK.push_back(1 + 0.06 * gauss());
  jetK = 0;
  reset();

  // level calibration: full throttle at 3000, 4500 and 6000 rpm
  norm = 1;
  double e = 0, ej = 0;
  int m = 0;
  for (double r : {3000.0, 4500.0, 6000.0}) {
    reset();
    // line at the temperature of a sustained pull at this rpm
    setWarm(1);
    for (double t = 0; t < 20; t += 0.1) thermStep(0.1, r, 1, turbo ? 0.8 : 0, 30, 0, 0, 1);
    thermApply();
    const int N = int(jsRound(SR * 0.15));
    rpm = r; thr = 1; load = 1; map = 1;
    if (turbo) { wt = 0.95; boost = 0.8; tb_.setEngine(r, 1, tb_.tDesign(), 1); tb_.settle(1.5); }
    for (int i = 0; i < N; i++) {
      engineSample(r, 1, 1, true);
      if (i > N / 3) { e += lastPhys * lastPhys; ej += lastJet * lastJet; m++; }
    }
  }
  double rms = std::sqrt(e / m);
  if (!(rms > 0)) rms = 1;
  norm = 0.32 / rms;
  double jr = std::sqrt(ej / m);
  if (!(jr > 0)) jr = 1;
  jetK = (0.06 * rms) / jr;
  // tuning: removed elements become a straight pipe of the same length, at the line's diameter. The level
  // stays calibrated on the original line (otherwise the calibration would cancel what removing a muffler gained)
  if (sp.exhaustMods) {
    auto& L = geom->line;
    for (size_t i = 0; i < L.size(); i++) {
      auto& e = L[i];
      const bool drop = (e.k == "cat" && (sp.exhaustMods & 1)) || (e.k == "res" && (sp.exhaustMods & 2)) ||
                        (e.k == "muffler" && (sp.exhaustMods & 4));
      if (!drop) continue;
      double d = -1;
      for (size_t j = i; j-- > 0;) if (L[j].k == "pipe") { d = L[j].d; break; }
      if (d < 0) for (size_t j = i + 1; j < L.size(); j++) if (L[j].k == "pipe") { d = L[j].d; break; }
      if (d < 0) d = std::max(geom->tips.d, geom->manifold.primary[1] * 1.25);
      e.k = "pipe";
      e.d = d;
    }
  }
  // RenewedEngine: a whole tuning line (acoustics.tunedLine / tunedTips) fitted after the calibration, which ran on
  // the stock line (acoustics.line / tips): like exhaustMods, a freer line comes out louder
  if (A.isObject()) {
    if (const json::Value* L = A.find("tunedLine")) {
      geom->line.clear();
      for (auto& e : L->arr) geom->line.push_back({e["k"].string(), e["len"].number(), e["d"].number(), e["type"].string()});
    }
    if (const json::Value* T = A.find("tunedTips"))
      geom->tips = {int((*T)["n"].number(1)), (*T)["len"].number(0.2), (*T)["d"].number(45)};
  }
  reset();
  setWarm(1);

  if (!external && sp.gears.size() > 2) {
    double seedK = 0;
    for (double r : sp.gears) seedK += std::fabs(r) * 1000;
    const json::Value& gb = p["gearbox"];
    const int shafts = gb.isObject() ? int(gb["shafts"].number(3)) : 3;
    const double pin = gb.isObject() && gb["fd"].isArray() ? gb["fd"][0].number(10) : 10;
    gbx = std::make_unique<Gearbox>(sp.gears, shafts, pin, seedK, SR, &mt_);
  }
}

EngineSynth::~EngineSynth() = default;

double EngineSynth::rand() {
  uint32_t x = seed_;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  seed_ = x;
  return (double(x) / 4294967296.0) * 2 - 1;
}

void EngineSynth::gearboxEvent(const char* kind, double amp, double delay) {
  if (gbx) gbx->queue(kind, amp, delay);
}
void EngineSynth::flatShift(double seconds) { flatLeft = int64_t(jsRound(std::min(0.2, seconds) * SR)); }

void EngineSynth::spawnBang(double amp, bool big, bool force) {
  if (external && !force) return;
  if (bangs.size() >= 24) bangs.erase(bangs.begin());
  bangs.push_back({0, amp, (big ? 0.0015 + mrand() * 0.002 : 0.0003 + mrand() * 0.0007) * SR, ex->popJ});
  if (amp > 0.3) pops_++;
}

// ---------------------------------------------------------------- afterfire
// What leaves unburnt into the exhaust (misfires, slow combustions, intake film that evaporates,
// ignition cut at the limiter or on shifts, anti-lag) is carried by the gas down the line. Each
// cell keeps its fuel, its oxygen and its temperature; a rich enough mixture ignites the faster
// the hotter the gas and the wall, and the pop enters the waveguide where it happens
// (manifold, pipe, catalytic converter, muffler). What still leaves hot burns in the open air at the tip.

static double sstep(double e0, double e1, double x) {
  const double t = std::min(1.0, std::max(0.0, (x - e0) / (e1 - e0)));
  return t * t * (3 - 2 * t);
}

bool EngineSynth::afEvent(bool sparkOK, double thrT) {
  const Geom& G = *geom;
  const double air = std::max(0.04, map + 0.8 * boost);  // filling (1 = full charge at atmospheric pressure)
  const bool overrun = thrT < 0.05 && load < -0.02;
  // injection: cut on overrun (stock), reduced, or kept (carburettors / race throttle bodies);
  // a limiter or a shift with a fuel cut only sends air
  bool inj = !evCut;
  if (!sparkOK && !(flat ? afIgnShift : afIgnLim)) inj = false;
  // on overrun without a cut, the race ECU only injects (slightly rich) on part of the cycles
  if (inj && overrun && afOverrun > 0 && mrand() >= afOverrun) inj = false;
  double fuel = inj ? (overrun ? air / afLamOv : air) : 0;
  // carburettor on overrun: only the idle circuit feeds, at a flow set for idle. The faster the engine turns, the
  // less each cycle gets: lean cycles that misfire or burn slowly, and only now and then a pocket rich enough to pop
  if (inj && overrun && afCarb) fuel = std::min(fuel, 0.55 * idle / std::max(rpm, idle) / afLamOv);
  // fuel film on the intake walls: builds up at high filling, evaporates when the vacuum rises;
  // the ECU compensates (more or less well depending on the injection), the carburettor only has its accelerator pump
  const double filmTgt = afFilm * 0.14 * std::min(1.2, air);
  double dF = (filmTgt - film) * 0.25;
  if (dF > 0) dF = std::min(dF, fuel);
  film += dF;
  fuel -= dF;
  if (inj) fuel = std::max(0.0, fuel + dF * (dF > 0 ? afCompUp : afCompDown));
  const bool als = afAls && turbo && thrT < 0.15 && rpm > 2800;
  if (als) fuel += air * 0.5;
  // cam overlap: with a closed throttle, burnt gas flows back and dilutes the next charge
  double ovl = afOverlapK;
  if (ovl < 0) {
    if (rotary) ovl = 1.0;  // (each face's intake opens while the face ahead still exhausts)
    else {
      const double ec = G.exCam[0] + (G.exCam[1] - G.exCam[0]) * vt, ic = G.inCam[0] + (G.inCam[1] - G.inCam[0]) * vt;
      ovl = std::min(1.3, std::max(0.0, ((ec + ic) / 2 - 210) / 110));
    }
  }
  const double dil = 0.05 + 0.34 * ovl * std::min(1.0, std::max(0.0, 1 - air / 0.75));
  const double lam = fuel > 1e-5 ? air / fuel : 99;
  bool burn = sparkOK && fuel > 1e-5;
  if (burn) {
    // carburettor with a closed throttle: the idle circuit atomises poorly under strong vacuum, the more so at high revs
    const double atom = overrun ? afAtom * sstep(0.38, 0.22, map) * sstep(1500, 4500, rpm) : 0;
    double pm = 0.25 * sstep(0.18, 0.45, dil) + sstep(1.45, 2.1, lam) + 0.8 * sstep(0.75, 0.55, lam) + atom;
    // a rotary on the overrun: a thin charge, diluted by the exhaust of the face ahead, in a long chamber the spark
    // only lights at one end: about a third of the fuelled faces misfire, and their whole charge goes out hot
    if (rotary && overrun) pm += 0.3 * sstep(0.6, 0.25, air);
    if (mrand() < pm) { burn = false; telMisfires_++; }  // misfire: the whole charge goes into the exhaust
  }
  telLam_ = lam;
  double uf, uo, Tin, late = 0;
  if (burn) {
    late = std::min(1.0, sstep(0.10, 0.36, dil) + (als ? 0.7 : 0));  // slow combustion, still burning when the exhaust opens
    double eta = std::max(0.25, 1 - 0.5 * late);
    if (rotary) {
      // a rotary's chamber is long, thin and moving: the flame never reaches its trailing end, where the mixture
      // is quenched on the cold housing (5 % of the charge at full load, ~13 % light), and the exhaust port opens
      // while that end still burns: hot, burning gas and fresh mixture leave together
      eta *= 1 - (0.05 + 0.08 * std::max(0.0, 1 - std::min(1.0, air)));
      late = std::max(late, 0.3 + 0.2 * std::max(0.0, 1 - std::min(1.0, air)));
    }
    const double b = eta * std::min(air, fuel);
    uf = fuel - b;
    uo = air - b;
    Tin = 780 + 430 * std::min(1.0, b + 0.1) + 320 * late + (rotary ? 60 : 0);
  } else {
    uf = fuel;
    uo = air;
    Tin = 470 + 90 * air;
  }
  if (als) uo += 0.35 * air + 0.15;  // bypass air blown into the manifold
  // a rotary's oil pump meters oil into the chambers for the apex seals, fuel cut or not: it burns with the charge,
  // and what does not leaves as unburnt hydrocarbons
  if (rotary) uf += 0.006 * air;
  AfCell& c = cells[0];
  // combustion still burning when the exhaust opens: the flame goes out into the manifold
  if (burn && late > 0.2 && mrand() < late) c.ig = std::max(c.ig, 0.002 + 0.004 * late);
  const double r = std::min(1.0, air * Tin / 300 / afCellCap0);
  c.T = (c.T + r * Tin) / (1 + r);
  c.f += uf;
  c.o += uo;
  c.n += air + (als ? 0.35 * air + 0.15 : 0);
  // backfire at the intake: slow flame still alight when the intake reopens (big overlap, part load)
  if (burn && late > 0.65 && ovl > 0.6 && thrT > 0.05 && thrT < 0.45 && intakeJ && mrand() < 0.04 * late) {
    const double amp = std::min(0.5, 0.35 * afScale * std::sqrt(air));
    if (ibangs.size() < 6) ibangs.push_back({-mrand() * 16, amp * 0.35, (0.0004 + 0.0008 * mrand()) * SR, intakeJ});
    spawnBlast(amp * 0.7, air * 0.1, 5, 0, 0);
    if (logAfterfire) afLog.push_back({afClock, amp, 5, air * 0.1});
    telBangs_++;
  }
  return burn || als;
}

void EngineSynth::afBang(Junction* j, double energy, double rise, double gainK, int zone, double x) {
  (void)j; (void)rise;
  // a pocket that burns at once holds at most about a cylinder's charge: more fuel than that is spread along the
  // line and burns as several smaller pops or a flame, not one gunshot
  energy = std::min(energy, 1.2);
  const double amp = 0.9 * std::tanh(0.55 * afScale * std::pow(energy, 0.6) * gainK / 0.9);
  if (amp < 0.03) return;
  if (popLegacy || zone == 5) spawnBlast(amp, energy, zone, x, -mrand() * 32);
  else spawnPop(energy, zone, x);
  if (amp > 0.3 && zone != 0 && zone != 2) pops_++;
  telBangs_++;
  // a bang inside a muffler or a catalytic converter stays in it; at the tip, or past the last one, it spits a flame
  {
    double blockX = 0;
    for (const AfElem& el : afElems) if (el.k == 1 || el.k == 3) blockX = std::max(blockX, el.x1);
    if (zone == 4 || (zone != 2 && zone != 3 && zone != 5 && x >= blockX)) { flames_++; flameE_ += energy; }
  }
  if (logAfterfire) afLog.push_back({afClock, amp, zone, energy});
}

// Sound of a pop, built from the exhaust line:
//  - the burning pocket of mixture fills a pipe length = burnt (hot) volume / area: that is the length of the
//    pressure wave (a big pocket in a thin pipe = long low push, a small one = sharp crack);
//  - each muffler or resonator downstream lets the lows through and eats the highs according to its area ratio,
//    a catalytic converter a little;
//  - the tip radiates the derivative of the flow below ka = 1 (frequency set by the tip diameter): a steep
//    front makes the "gunshot", the push that follows gives the body;
//  - the surroundings send back a diffuse tail (low pitchless noise) that grows with the energy.
void EngineSynth::spawnBlast(double amp, double energy, int zone, double x, double delay) {
  if (blasts.size() >= 8) blasts.erase(blasts.begin());
  Blast b{};
  const double e = std::min(1.0, std::sqrt(energy));
  const double cGas = 550;  // speed of sound in exhaust gas (m/s)
  // the burnt pocket expands (~x6.5) and the puff takes time to cross the area: length of the push
  const double pocket = energy * vcyl * 3.3 * 6.5 / afArea;  // length of the expanded puff (m)
  const double lineD = 2000 * std::sqrt(afArea / kPi);
  b.tau = std::min(0.006, std::max(0.0004, pocket / cGas * 0.35 + 0.0002 * lineD / 55)) * (0.85 + 0.3 * mrand()) * SR;
  b.tr = (0.00004 + 0.0002 / (1 + 4 * energy)) * SR;  // the steeper the front, the more violent the pop
  double fLP = 16000, attH = 1;
  if (zone == 5) { fLP = 1800; attH = 0.5; }  // backfire at the intake: through the airbox
  else if (zone != 4) {
    // pop in the manifold, before the turbine: the wheel chops and absorbs the wave (the turbo is a muffler)
    if (x < afTurbX) { attH *= 0.35; fLP = 2500; }
    for (auto& el : afElems) {
      if (el.x1 <= x) continue;
      if (el.k == 1) { attH *= 0.8; fLP = std::min(fLP, 6000.0); continue; }  // catalytic converter
      if (el.k == 0) { fLP = std::min(fLP, 9000.0); continue; }
      const double m = (el.d / el.dIn) * (el.d / el.dIn), q = m - 1 / m;
      const double tl = 1 / std::sqrt(1 + 0.25 * q * q);  // expansion loss (chamber)
      if (el.k == 2) { attH *= std::sqrt(tl); fLP = std::min(fLP, cGas / (2 * el.len)); }  // resonator
      else { attH *= tl; fLP = std::min(fLP, cGas / (2 * el.len)); }                      // muffler (wool)
    }
  }
  b.lpA = 1 - std::exp(-2 * kPi * fLP / SR);
  b.attH = attH;
  const double fka = 343 / (2 * kPi * (afTipD / 2000));
  b.hpA = 1 / (1 + 2 * kPi * fka / SR);
  // low body: the bigger the tip and the longer the pocket, the more of it is left
  b.body = 0.7 + 0.3 * std::min(1.2, afTipD / 80) * e;
  b.tailA = (0.08 + 0.16 * e) * (zone == 4 ? 1 : 0.8);
  b.tailTau = (0.03 + 0.11 * e) * SR;
  // body: the gas column of the tip oscillates on the volume of the last muffler (Helmholtz, heavily damped);
  // a fireball in the open air sounds higher and drier
  b.res.set(zone == 4 ? afBodyF * 2.2 * (0.9 + 0.2 * mrand()) : afBodyF * (0.92 + 0.16 * mrand()), zone == 4 ? 0.7 : 1.1, SR);
  // level: the body (push) carries the volume; the crack (radiated front) is set to what it would be without
  // mufflers, so a pop muffled by the line loses its crack
  {
    double hp = 0, hpX = 0, pk = 1e-6, bpk = 1e-6;
    synth::SVF r = b.res;
    double lp = 0;
    const int n = int(b.tr + 3 * b.tau + 0.02 * SR);
    for (int k = 0; k < n; k++) {
      const double p = k < b.tr ? (k / b.tr) * (k / b.tr) * (3 - 2 * k / b.tr) : std::exp(-(k - b.tr) / b.tau);
      hp = b.hpA * (hp + p - hpX);
      hpX = p;
      pk = std::max(pk, std::fabs(hp));
      lp += b.lpA * (p - lp);
      bpk = std::max(bpk, std::fabs(r.tick(lp + b.attH * (p - lp))));
    }
    b.norm = 1 / pk;
    b.bnorm = 1 / bpk;
  }
  b.t = delay;
  b.intake = zone == 5;
  b.amp = amp;
  blasts.push_back(b);
}

double EngineSynth::blastSample(double* intakePart) {
  double s = 0, si = 0;
  for (size_t i = blasts.size(); i-- > 0;) {
    Blast& b = blasts[i];
    const double t = b.t++;
    if (t < 0) continue;
    // pressure at the end of the pocket: steep front then expansion
    double p;
    if (t < b.tr) { const double u = t / b.tr; p = u * u * (3 - 2 * u); }
    else p = std::exp(-(t - b.tr) / b.tau);
    // mufflers downstream: lows kept, highs damped
    b.lp += b.lpA * (p - b.lp);
    const double y = b.lp + b.attH * (p - b.lp);
    // radiation of the tip (high-pass at ka = 1)
    b.hp = b.hpA * (b.hp + y - b.hpX);
    b.hpX = y;
    // diffuse tail of the surroundings
    b.tl += 0.12 * (rand() - b.tl);
    const double tail = t > b.tr ? b.tl * 3.2 * b.tailA * std::exp(-t / b.tailTau) * std::min(1.0, t / (0.004 * SR)) : 0;
    const double v = b.amp * (b.body * b.bnorm * b.res.tick(y) + 0.6 * b.norm * b.hp + tail);
    s += v;
    if (b.intake) si += v;
    if (t > 12 * b.tau + b.tr + 0.05 * SR && t > 6 * b.tailTau) blasts.erase(blasts.begin() + i);
  }
  if (intakePart) *intakePart = si;
  return s + popSample();
}

// ---------------------------------------------------------------- pops: the line's own waveguide
// A pop is a pocket of mixture that burns in the pipe: the flame crosses it in a millisecond or two and the gas it
// heats swells, pushing a pressure wave both ways. That wave then travels the car's own line: the area changes
// (catalytic converter, chambers, tips) reflect part of it, the monolith and the wool eat it (the highs first), the
// gas temperature sets its speed (the pipe's notes), a strong wave steepens into a shock along a plain pipe (the
// crack), and the tip lets the highs out and sends the lows back (the boom that rings a little). What is heard
// outside is the flow out of the tips, derived (a small source radiates the change of its flow).

static double popLpA(double fc, double sr) { return 1 - std::exp(-2 * kPi * std::min(fc, sr * 0.45) / sr); }

void EngineSynth::buildPopLine(double xLine, double lineD) {
  const Geom& G = *geom;
  const auto& M = G.manifold;
  popSec.clear();
  popSrc.clear();
  popRun = 0;
  popU = popLp0 = popTipLp = popOutLp = 0;
  auto area = [](double d) { return kPi * (d / 2000) * (d / 2000); };
  double x = 0;
  auto add = [&](double len, double d, double g, double fc, bool pipe, double A = -1) {
    if (len < 0.005) return;
    const int parts = std::max(1, int(std::ceil(len / 2.0)));  // long sections cut so that their delay fits the ring
    for (int i = 0; i < parts && popSec.size() < 60; i++) {
      PopSec sc;
      sc.x0 = x;
      sc.len = len / parts;
      sc.A = A > 0 ? A : area(d);
      sc.g = std::pow(g, 1.0 / parts);
      sc.lpA = popLpA(fc * std::sqrt(double(parts)), SR);
      sc.pipe = pipe;
      sc.f.assign(kPopRing, 0.f);
      sc.b.assign(kPopRing, 0.f);
      popSec.push_back(std::move(sc));
      x += len / parts;
    }
  };
  // plain pipe: friction and heat at the wall, joints and bends (more in a thin or a long pipe)
  auto pipe = [&](double len, double d) {
    const double fc = std::min(16000.0, std::max(2500.0, 9000 * std::sqrt(d / 50) / std::sqrt(std::max(0.3, len))));
    add(len, d, std::exp(-len * (0.05 + 2.5 / d)), fc, true);
  };
  // manifold: the runner of the cylinder that pops, then the collector (and the turbine, which chops the wave)
  const double run = std::min(M.primary[0], std::max(0.05, xLine));
  pipe(run, M.primary[1]);
  if (afTurbX >= 0 && afTurbX < xLine + 0.05) {
    pipe(afTurbX - x, M.primary[1] * 1.3);
    add(0.06, M.primary[1] * 1.3, 0.4, 2500, false);
  }
  if (xLine - x > 0.005) pipe(xLine - x, lineD);
  double curD = lineD;
  for (const auto& e : G.line) {
    if (e.k == "pipe") { pipe(e.len, e.d); curD = e.d; }
    else if (e.k == "cat") {
      // the monolith: thousands of 1 mm channels, a resistance that eats the wave, the highs most
      const double dm = std::sqrt(curD * e.d);
      add(0.07, (curD + dm) / 2, 1, 14000, false);
      add(e.len, dm, 0.72, 3500, false);
      add(0.07, (curD + dm) / 2, 1, 14000, false);
    } else if (e.k == "res") {
      // straight perforated core in wool: the wave goes through, the wool eats the highs
      add(e.len * 0.5, curD, 0.95, 5000, false);
      add(e.len * 0.5, std::sqrt(curD * e.d) * 0.8, 0.9, 3000, false);
    } else if (e.type == "straight") {
      // glasspack, race can: a straight perforated core in wool, the pop goes through with its crack a little dulled
      add(e.len, curD * 1.05, 0.88, 3200, false);
    } else {
      // chambered (default): baffles and chambers send the wave back and forth (a dull, boomy pop);
      // turbo: the gas goes through in an S, little of the wave gets out, and muffled
      const bool tur = e.type == "turbo";
      const double dc = std::sqrt(curD * e.d) * 1.15;
      add(e.len * 0.4, dc, tur ? 0.75 : 0.86, tur ? 1300 : 2200, false);
      add(e.len * 0.25, curD * 0.9, tur ? 0.85 : 0.95, tur ? 3000 : 7000, false);
      add(e.len * 0.35, dc, tur ? 0.75 : 0.86, tur ? 1300 : 2200, false);
    }
  }
  // tips (zoomies: each runner has its own)
  const bool zoom = M.layout == "zoomies" && G.line.empty();
  popTipA = (zoom ? 1 : std::max(1, G.tips.n)) * area(G.tips.d);
  add(std::max(0.02, G.tips.len), G.tips.d, 1, 16000, true, popTipA);
  // the engine end: closed valves and the other runners (a turbine reflects less)
  popR0 = afTurbX >= 0 ? 0.45 : 0.6;
  popLp0A = popLpA(2500, SR);
  popOutLpA = popLpA(14000, SR);
  popK_.assign(popSec.size(), 0);
  popTemps();
}

void EngineSynth::popTemps() {
  if (popSec.empty() || cells.empty()) return;
  const int N = int(cells.size());
  auto Tat = [&](double x) { return cells[std::max(0, std::min(N - 1, int(x / afLen * N)))].T; };
  for (auto& sc : popSec) {
    const double c = 20.05 * std::sqrt(std::max(250.0, Tat(sc.x0 + sc.len / 2)));
    sc.D = std::max(1.0, std::min(kPopRing - 4.0, sc.len / c * SR));
    sc.Z = 1 / (sc.A * c);  // rho c / A, rho c = gamma p / c
  }
  for (size_t i = 0; i + 1 < popSec.size(); i++) {
    const double z0 = popSec[i].Z, z1 = popSec[i + 1].Z;
    popK_[i] = (z1 - z0) / (z1 + z0);
  }
  // open end: below ka ~ 1 the tip sends the wave back (inverted), above it lets it out; the gas flowing out
  // damps the reflection a little
  popTipC = 20.05 * std::sqrt(std::max(250.0, cells.back().T));
  popTipR = 0.82;
  popTipLpA = popLpA(0.6 * popTipC / (2 * kPi * (geom->tips.d / 2000)), SR);
}

void EngineSynth::spawnPop(double energy, int zone, double x) {
  if (popSec.empty()) return;
  const int n = int(popSec.size());
  const bool tip = zone == 4;
  int si = n - 1;
  double sf = 1;
  if (!tip)
    for (int i = 0; i < n; i++)
      if (x < popSec[i].x0 + popSec[i].len || i == n - 1) { si = i; sf = std::max(0.0, std::min(1.0, (x - popSec[i].x0) / popSec[i].len)); break; }
  const int Nc = int(cells.size());
  const double T = tip ? std::max(600.0, cells.back().T) : cells[std::max(0, std::min(Nc - 1, int(x / afLen * Nc)))].T;
  const double c = 20.05 * std::sqrt(std::max(250.0, T));
  const PopSec& S = popSec[si];
  // the pocket: the mixture (about twice the fuel's share of a charge), at the gas temperature
  const double Vp = energy * vcyl * 2.2 * (T / 300);
  double ta, tb;
  if (tip) {
    // out of the tip, a ball of mixture in the open air: the flame crosses its radius at a turbulent jet's speed,
    // the burnt volume grows as a sphere
    const double r = std::cbrt(3 * Vp / (4 * kPi));
    const double Sf = (8 + 10 * mrand()) * std::pow(T / 800, 1.5);
    tb = std::max(2e-4, r / Sf);
    ta = 0;
  } else {
    // in the pipe, the pocket fills a length of it; the flame wrinkles and speeds up along it (a long pocket burns
    // in a fast deflagration, a crack; a small one in a soft tick), and faster in hot gas
    const double Lp = std::max(0.01, std::min(2.0, Vp / S.A));
    double Sf = 30 * std::pow(T / 800, 1.5) * (1 + 5 * std::min(2.0, Lp / 0.3)) * (0.75 + 0.5 * mrand());
    Sf = std::max(10.0, std::min(350.0, Sf));
    const double a = mrand() * Lp;  // where it lights: two flame fronts until the nearer end is reached
    ta = std::min(a, Lp - a) / Sf;
    tb = std::max(1.2e-4, std::max(a, Lp - a) / Sf);
  }
  // volume the burn adds (heat of the pocket at constant pressure): ~9.7 x its share of a cylinder
  const double dV = energy * vcyl * 9.7;
  // the end: in a pipe the flame meets the pocket's ends at once (sharp); a fireball burns out raggedly
  const int nb = std::max(4, int(tb * SR)), nEnd = std::max(2, int(((tip ? 0.4 : 0.06) * tb + 0.00004) * SR));
  const int nNeg = int((2.5 * tb + 0.001) * SR);
  const double tauN = 0.003 + 0.015 * std::sqrt(std::min(1.0, energy));  // the rest burning out, turbulent
  const int nNz = int(5 * tauN * SR);
  std::vector<double> q(size_t(nb + nEnd + nNeg + nNz), 0.0);
  // flicker and rumble of a turbulent flame: slow (two poles), their sound falls off above a few hundred Hz
  double sum = 0, fl = 0, fl2 = 0;
  const double flA = popLpA(tip ? 500 : 1500, SR), nzA = popLpA(700, SR);
  for (int i = 0; i < nb + nEnd; i++) {
    const double t = (i + 0.5) / SR;
    double r = tip ? std::pow(std::min(1.0, t / tb), 2) : (t < ta ? 2 : 1) * (0.35 + 0.65 * std::min(1.0, t / (0.5 * tb)));
    if (i >= nb) r *= 0.5 * (1 + std::cos(kPi * (i - nb + 0.5) / nEnd));
    fl += flA * (rand() - fl);
    fl2 += flA * (fl - fl2);
    r *= std::max(0.2, 1 + 1.2 * fl2);  // the burning rate flickers: every pop its own
    q[i] = r;
    sum += r;
  }
  const double kq = dV * SR / sum;  // m³/s
  double qPk = 0;
  for (int i = 0; i < nb + nEnd; i++) { q[i] *= kq; qPk = std::max(qPk, q[i]); }
  // the hot gas overshoots, then cools and draws back a little
  double sn = 0;
  for (int j = 0; j < nNeg; j++) sn += std::pow(std::sin(kPi * (j + 0.5) / nNeg), 2);
  for (int j = 0; j < nNeg; j++) q[size_t(nb + nEnd + j)] -= 0.15 * dV * SR / std::max(1e-9, sn) * std::pow(std::sin(kPi * (j + 0.5) / nNeg), 2);
  // what is left of the pocket burns out in a turbulent rumble
  double nz = 0, nz2 = 0;
  for (int j = 0; j < nNeg + nNz; j++) {
    nz += nzA * (rand() - nz);
    nz2 += nzA * (nz - nz2);
    q[size_t(nb + nEnd + j)] += 0.5 * qPk * nz2 * std::exp(-double(j) / (tauN * SR)) * std::min(1.0, j / (0.0005 * SR));
  }
  PopSrc src;
  if (tip) {  // the fireball radiates straight into the air: the change of the volume it adds
    double prev = 0;
    for (double v : q) { src.dir.push_back(float((v - prev) * SR)); prev = v; }
    src.dir.push_back(float(-prev * SR));
    if (popSrc.size() >= 8) popSrc.erase(popSrc.begin());
    popRun = std::max(popRun, int(src.dir.size() + 0.05 * SR));
    popSrc.push_back(std::move(src));
    return;
  }
  // pressure of the wave each way (share of the atmosphere), the pipe's area and the gas setting it
  const double kE = 1.33 / c / (2 * S.A);
  std::vector<double> e(q.size());
  for (size_t i = 0; i < q.size(); i++) e[i] = 1.5 * std::tanh(q[i] * kE / 1.5);
  src.sec = si;
  src.s = sf;
  for (double v : e) src.bw.push_back(float(v));
  // steepening toward the tip: the crest runs faster than the foot (by (gamma + 1) / 2 gamma of its share of the
  // atmosphere), over the plain pipes it crosses; chambers, wool and the monolith take most of the strength away
  double dist = 0, w = 1;
  for (int i = si; i < n; i++) {
    const PopSec& sc = popSec[i];
    const double l = i == si ? sc.len * (1 - sf) : sc.len;
    if (sc.pipe) dist += l * w;
    else w *= sc.g * 0.6;
  }
  const double kS = dist / c * 0.876 * SR;
  std::vector<double> tau(e.size());
  double tMin = 0;
  for (size_t i = 0; i < e.size(); i++) {
    tau[i] = double(i) - kS * std::max(0.0, e[i]);
    if (i > 0) tau[i] = std::max(tau[i], tau[i - 1]);  // a shock: the front stands vertical
    tMin = std::min(tMin, tau[i]);
  }
  for (auto& v : tau) v -= tMin;
  const int L = int(std::ceil(tau.back())) + 1;
  src.fw.assign(size_t(L), 0.f);
  size_t j = 0;
  for (int k = 0; k < L; k++) {
    while (j + 1 < tau.size() && tau[j + 1] < k) j++;
    if (j + 1 >= tau.size()) break;
    const double d = tau[j + 1] - tau[j];
    const double u = d > 1e-9 ? std::max(0.0, std::min(1.0, (k - tau[j]) / d)) : 1;
    src.fw[size_t(k)] = float(e[j] + (e[j + 1] - e[j]) * u);
  }
  if (popSrc.size() >= 8) popSrc.erase(popSrc.begin());
  popRun = std::max(popRun, int(std::max(src.fw.size(), src.bw.size()) + 0.4 * SR));
  popSrc.push_back(std::move(src));
}

double EngineSynth::popSample() {
  if (popRun <= 0 || popSec.empty()) return 0;
  popRun--;
  const int n = int(popSec.size()), m = kPopRing - 1;
  popW = (popW + 1) & m;
  auto rd = [&](const std::vector<float>& r, double D) {
    const double p = popW - D, f = std::floor(p);
    const int i = int(f);
    const double u = p - f;
    return r[size_t(i & m)] * (1 - u) + r[size_t((i + 1) & m)] * u;
  };
  auto put = [&](std::vector<float>& r, double off, double v) {
    const double p = popW - off, f = std::floor(p);
    const int i = int(f);
    const double u = p - f;
    r[size_t(i & m)] += float(v * (1 - u));
    r[size_t((i + 1) & m)] += float(v * u);
  };
  for (auto& sc : popSec) {
    sc.lpF += sc.lpA * (rd(sc.f, sc.D) - sc.lpF);
    sc.fo = sc.g * sc.lpF;
    sc.lpB += sc.lpA * (rd(sc.b, sc.D) - sc.lpB);
    sc.bo = sc.g * sc.lpB;
  }
  double fIn[64], bIn[64];
  popLp0 += popLp0A * (popSec[0].bo - popLp0);
  fIn[0] = popR0 * popLp0;
  for (int i = 0; i + 1 < n; i++) {
    const double k = popK_[size_t(i)];
    fIn[i + 1] = (1 + k) * popSec[size_t(i)].fo - k * popSec[size_t(i + 1)].bo;
    bIn[i] = k * popSec[size_t(i)].fo + (1 - k) * popSec[size_t(i + 1)].bo;
  }
  const double fl = popSec[size_t(n - 1)].fo;
  popTipLp += popTipLpA * (fl - popTipLp);
  bIn[n - 1] = -popTipR * popTipLp;
  // flow out of the tips (m³/s); the far field is its rate of change
  const double u = (fl - bIn[n - 1]) * popTipA * popTipC / 1.33;
  double out = (u - popU) * SR;
  popU = u;
  for (int i = 0; i < n; i++) {
    popSec[size_t(i)].f[size_t(popW)] = float(fIn[i]);
    popSec[size_t(i)].b[size_t(popW)] = float(bIn[i]);
  }
  for (size_t k = popSrc.size(); k-- > 0;) {
    PopSrc& q = popSrc[k];
    PopSec& sc = popSec[size_t(q.sec)];
    if (q.n < q.fw.size()) put(sc.f, sc.D * q.s, q.fw[q.n]);
    if (q.n < q.bw.size()) put(sc.b, sc.D * (1 - q.s), q.bw[q.n]);
    if (q.n < q.dir.size()) out += q.dir[q.n];
    if (++q.n >= std::max(q.dir.size(), std::max(q.fw.size(), q.bw.size()))) popSrc.erase(popSrc.begin() + long(k));
  }
  popOutLp += popOutLpA * (out * popGain - popOutLp);
  return 0.95 * std::tanh(popOutLp / 0.95);
}

void EngineSynth::testPop(double energy, int zone, double xShare) { afBang(nullptr, energy, 0, 1.0, zone, xShare * afLen); }

void EngineSynth::afStep(double dt) {
  popTemps();
  const int N = int(cells.size());
  double Tm = 0;
  for (auto& c : cells) Tm += c.T;
  Tm /= N;
  // gas flow (swept volume x filling x expansion) -> speed in the line
  const double evHz = rotary ? rpm / 60 * 2 : rpm / (twoStroke ? 60 : 120) * cyl;
  const double Q = evHz * vcyl * std::max(0.08, map + 0.8 * boost) * (Tm / 300);
  // each cell empties in proportion to its volume: a muffler or a resonator (big area) keeps the gas much
  // longer than a pipe, it cools and mixes there
  const double dx = afLen / N;
  auto outF = [&](const AfCell& c) { return std::min(0.9, std::min(150.0 * c.A, Q) * dt / (c.A * dx)); };
  {
    const double oL = outF(cells[N - 1]);
    tipF += cells[N - 1].f * oL;
    tipFl = std::max(tipFl, cells[N - 1].fl);
  }
  for (int i = N - 1; i >= 0; i--) {
    AfCell& c = cells[i];
    const double oc = outF(c);
    const double kf = 1 - oc;
    double fi = 0, oi = 0, ni = 0, Ti = 0, fli = 0, igi = 0;
    if (i > 0) {
      const AfCell& u = cells[i - 1];
      const double ou = outF(u);
      fi = u.f * ou; oi = u.o * ou; ni = u.n * ou; Ti = u.T; fli = u.fl; igi = u.ig;
    }
    const double nk = c.n * kf, nn = nk + ni;
    if (nn > 1e-9) {
      c.T = (c.T * nk + Ti * ni) / nn;
      const double w = ni / nn;
      c.fl = std::max(c.fl * (1 - w), fli * w);
      c.ig = std::max(c.ig * (1 - w), igi * w);
    }
    c.f = c.f * kf + fi;
    c.o = c.o * kf + oi;
    c.n = nn;
  }
  const double flameLife = 0.004;  // a flame starved of fuel dies out in a few ms
  // share of stoichiometric mixture below which a flame no longer spreads (the rest: burnt gas, excess air)
  const double kFlam = 0.45;
  for (int i = 0; i < N; i++) {
    AfCell& c = cells[i];
    const double xr = c.x / afLen;
    c.fl = std::max(0.0, c.fl - dt);
    c.ig = std::max(0.0, c.ig - dt);
    // gas <-> wall exchange, wall -> ambient air (the tip cools faster);
    // wall at equilibrium ≈ 0.8 x gas + 66 K (1150 K of gas -> ≈ 990 K of wall, dark red). The wall's own mass: a
    // 1.5 mm steel pipe (~1.9 kg a metre) heats in 20-50 s and cools in 40-80 s, not in a few seconds (the
    // telemetry showed it): the line remembers the last minute of driving
    constexpr double kWallMass = 8;
    c.T += (c.Tw - c.T) * (1 - std::exp(-dt / c.tw));
    c.Tw += ((c.T - c.Tw) * dt / (2.5 + 4 * xr) + (330 - c.Tw) * dt / (10 - 5 * xr)) / kWallMass;
    c.Tw = std::min(c.Tw, 1150.0);
    const double comb = std::min(c.f, c.o);
    if (comb < 1e-6) continue;
    const double cap = std::max(c.n, 1e-4);  // gas held (charges): the concentration is relative to all the gas
    if (c.zone == 2 && c.Tw > 560) {            // lit catalytic converter: flameless oxidation
      const double b = comb * (1 - std::exp(-dt * 1500));
      c.f -= b; c.o -= b;
      c.T = std::min(1400.0, c.T + 900 * b / cap);
    }
    const double cb = std::min(c.f, c.o), conc = cb / cap;
    if (c.fl > 0) {
      // flame already established: the incoming mixture burns as it comes (torch), with no new shock wave
      const double b = cb * (1 - std::exp(-dt * 600));
      c.f -= b; c.o -= b;
      c.T = std::min(2300.0, c.T + 1700 * b / cap);
      if (conc >= kFlam) c.fl = flameLife;  // only a mixture within the flammability limits keeps the flame going
      continue;
    }
    if (c.ig > 0 && conc < kFlam) {  // charge still burning on the way out: finishes burning without a bang
      const double b = cb * (1 - std::exp(-dt * 600));
      c.f -= b; c.o -= b;
      c.T = std::min(2300.0, c.T + 1700 * b / cap);
      continue;
    }
    if (conc < kFlam) {  // too lean to spread a flame: slow, silent oxidation
      const double b = cb * (1 - std::exp(-dt * 2 * std::exp((c.T - 900) / 90)));
      c.f -= b; c.o -= b;
      continue;
    }
    // auto-ignition delay (hot wall and gas, burnt gas of the next cycle): a few ms at 1100 K,
    // a few tenths of a second below 900 K; a burning neighbour lights the pocket almost at once
    const bool flameNext = c.ig > 0 || (i > 0 && (cells[i - 1].fl > 0 || cells[i - 1].ig > 0)) ||
                           (i + 1 < N && (cells[i + 1].fl > 0 || cells[i + 1].ig > 0));
    const double haz = flameNext ? 2000 : 6 * std::exp(std::min(7.0, (c.T - 950) / 60));
    if (mrand() >= 1 - std::exp(-haz * dt)) continue;
    // the flame crosses the whole flammable pocket at once (rich enough neighbour cells): a single pop
    int lo = i, hi = i;
    auto rich = [&](int k) {
      const double ck = std::min(cells[k].f, cells[k].o);
      return cells[k].fl <= 0 && ck / std::max(cells[k].n, 1e-4) >= kFlam;
    };
    while (lo > 0 && rich(lo - 1)) lo--;
    while (hi + 1 < N && rich(hi + 1)) hi++;
    double E = 0;
    for (int k = lo; k <= hi; k++) {
      AfCell& ck = cells[k];
      const double e = std::min(ck.f, ck.o) * (0.93 + 0.07 * mrand());
      ck.f -= e; ck.o -= e;
      ck.T = std::min(2300.0, ck.T + 1700 * e / std::max(ck.n, 1e-4));
      ck.fl = flameLife;
      E += e;
    }
    const double gk = c.zone == 2 ? 0.45 : c.zone == 3 ? 0.8 : 1.0;
    (void)gk;
    afBang(c.j, E, 0, 1.0, c.zone, cells[lo].x);
    i = hi;
  }
  // the fuel that leaves mixes into the air; a rich and hot enough puff ignites at once at the tip,
  // a lean trickle or a flame that is already alight burns as a torch without a bang
  tipF *= std::exp(-dt / 0.04);
  tipFl = std::max(0.0, tipFl - dt);
  const double Tt = cells[N - 1].T;
  if (Tt > 750 && tipF > 0.004) {
    if (tipFl > 0) tipF *= std::exp(-dt * 600);
    else if (tipF > 0.06 && mrand() < 1 - std::exp(-dt * 40 * std::exp(std::min(6.0, (Tt - 850) / 70)))) {
      const double E = tipF * 0.95;
      tipF -= E;
      tipFl = flameLife;
      afBang(tipJ, E, 0, 1.0, 4, afLen + 1);
    } else if (tipF < 0.06) tipF *= std::exp(-dt * 30 * std::exp(std::min(4.0, (Tt - 850) / 100)));
  }
}

void EngineSynth::reset() {
  const Geom& G = *geom;
  phase = 0; rpm = 900; thr = 0; load = 0; thrS = 0; loadS = 0; egt = 0.4; sampleCount = 0;

  // ---------------- exhaust
  ex = std::make_unique<Net>();
  Net& X = *ex;
  const int nPorts = rotary ? 2 : cyl;
  const auto& M = G.manifold;
  double x = 0;
  bool afterTurbo = false;
  auto tempAt = [&](double xm) { return std::max(480.0, 1120 - 140 * xm - (afterTurbo ? 130 : 0)); };
  // sections for the thermal model: start, end, inner and outer diameter (mm), kind (0 manifold, 1 pipe,
  // 2 catalytic converter, 3 resonator, 4 muffler, 5 tip)
  std::vector<std::array<double, 5>> segs;
  int segKind = 0;
  double segDOut = 0;
  auto P = [&](double len, double d, double fc = -1, double g = -1) {
    const double gg = g >= 0 ? g : std::max(0.9, std::exp((-0.0016 * len) / (d / 1000)));
    auto pp = std::make_unique<Pipe>(len, AREA(d), tempAt(x + len / 2), fc >= 0 ? fc : 12000 / (1 + 0.5 * len), gg, SR);
    pp->dmm = d;
    pp->xm = x + len / 2;
    segs.push_back({x, x + len, d, segDOut > 0 ? segDOut : d, double(segKind)});
    Pipe* r = pp.get();
    X.pipes.push_back(std::move(pp));
    return r;
  };
  auto J = [&](std::vector<End> ends) {
    X.junctions.push_back(std::make_unique<Junction>(std::move(ends)));
    return X.junctions.back().get();
  };
  std::vector<End> pend;
  auto add = [&](Pipe* pp) {
    std::vector<End> e = pend;
    e.push_back({pp, 0});
    Junction* j = J(e);
    pend = {{pp, 1}};
    X.lineJ.push_back({x, j});
    x += pp->len;
    return j;
  };
  std::vector<Pipe*> prim;
  for (int i = 0; i < nPorts; i++) {
    const int cylIdx = (i < int(G.firing.size()) && G.firing[i] ? G.firing[i] : i + 1) - 1;
    const double len = !M.primaryLens.empty() ? M.primaryLens[cylIdx] : M.primary[0] * (1 + 0.015 * (((i * 7) % 5) - 2));
    prim.push_back(P(len, M.primary[1], 10000, 0.997));
  }
  X.valves = prim;
  x = M.primary[0];
  afTurbX = -1;
  std::vector<End> bankEnds[2];
  for (int i = 0; i < nPorts; i++) bankEnds[i < int(bankOf.size()) ? (bankOf[i] ? 1 : 0) : 0].push_back({prim[i], 1});
  auto turbine = [&](Pipe* stub, Pipe* out, bool secondary) {
    X.twoports.push_back(std::make_unique<TwoPort>(stub, out, 0.7, 0.25, 3200, SR));
    X.twoports.back()->secondary = secondary;
    X.turbines.push_back(X.twoports.back().get());
  };
  auto cat = [](std::vector<End> a, const std::vector<End>& b) { a.insert(a.end(), b.begin(), b.end()); return a; };
  if (M.layout == "4-2-1") {
    std::vector<End> np;
    for (int b = 0; b < 2; b++) {
      Pipe* s = P(M.secondary[0] * (b ? 1.025 : 1), M.secondary[1]);
      J(cat(bankEnds[b], {{s, 0}}));
      np.push_back({s, 1});
    }
    x += M.secondary[0];
    pend = np;
  } else if (M.layout == "3-1x2-turbo") {
    std::vector<End> np;
    for (int b = 0; b < 2; b++) {
      Pipe* stub = P(0.06, M.primary[1] * 1.5);
      J(cat(bankEnds[b], {{stub, 0}}));
      afTurbX = x + 0.06;
      afterTurbo = true;
      Pipe* o = P(M.dump[0] * (b ? 1.08 : 1), M.dump[1]);
      afterTurbo = false;
      turbine(stub, o, false);
      np.push_back({o, 1});
    }
    afterTurbo = true;
    x += M.dump[0];
    pend = np;
  } else if (M.layout == "rotary-turbo") {
    Pipe* coll = P(0.08, M.primary[1] * 1.3);
    J({{prim[0], 1}, {prim[1], 1}, {coll, 0}});
    Pipe* s1 = P(0.04, M.primary[1]);
    Pipe* s2 = P(0.07, M.primary[1]);
    J({{coll, 1}, {s1, 0}, {s2, 0}});
    afTurbX = x + 0.12;
    afterTurbo = true;
    Pipe* o1 = P(M.dump[0], M.dump[1]);
    Pipe* o2 = P(M.dump[0] * 0.75, M.dump[1]);
    turbine(s1, o1, false);
    turbine(s2, o2, true);
    x += M.dump[0];
    pend = {{o1, 1}, {o2, 1}};
  } else if (M.layout == "4-1-turbo") {
    Pipe* up = P(M.uppipe[0], M.uppipe[1]);
    if (M.hasCross) {
      Pipe* cr = P(M.cross[0], M.cross[1]);
      J(cat(bankEnds[1], {{cr, 0}}));
      J(cat(bankEnds[0], {{cr, 1}, {up, 0}}));
    } else J(cat(cat(bankEnds[0], bankEnds[1]), {{up, 0}}));
    x += M.uppipe[0];
    afTurbX = x;
    afterTurbo = true;
    Pipe* o = P(M.dump[0], M.dump[1]);
    turbine(up, o, false);
    x += M.dump[0];
    pend = {{o, 1}};
  } else if (M.layout == "3-1x2") {
    std::vector<End> np;
    for (int b = 0; b < 2; b++) {
      Pipe* o = P(M.dump[0] * (b ? 1.05 : 1), M.dump[1]);
      J(cat(bankEnds[b], {{o, 0}}));
      np.push_back({o, 1});
    }
    x += M.dump[0];
    pend = np;
  } else {
    // "4-1" and "zoomies" (RenewedEngine: one open pipe per cylinder, with no line and a tip per pipe, every primary
    // ends at the tips' junction, which is as wide as all of them: an open end)
    pend = cat(bankEnds[0], bankEnds[1]);
  }
  afElems.clear();
  afTipD = G.tips.d;
  double lineD = M.primary[1] * 1.25;
  for (auto& e : G.line) if (e.k == "pipe") { lineD = e.d; break; }
  double curD = lineD;
  for (auto& jj : X.junctions) X.manJ.push_back(jj.get());
  X.xLine = x;
  for (size_t idx = 0; idx < G.line.size(); idx++) {
    const auto& e = G.line[idx];
    const double x0 = x, dIn = curD;
    Junction* j;
    segKind = e.k == "pipe" ? 1 : e.k == "cat" ? 2 : e.k == "res" ? 3 : 4;
    segDOut = e.k == "pipe" ? 0 : e.d;
    if (e.k == "pipe") { j = add(P(e.len, e.d)); curD = e.d; }
    else if (e.k == "cat") {
      const double dm = std::sqrt(curD * e.d);
      j = add(P(0.07, (curD + dm) / 2, 9000, 0.99));
      add(P(e.len, dm, 4500, 0.95));
      add(P(0.07, (curD + dm) / 2, 9000, 0.99));
    } else if (e.k == "res") {
      j = add(P(e.len * 0.5, curD, 3500, 0.96));
      add(P(e.len * 0.5, std::sqrt(curD * e.d) * 0.8, 3000, 0.95));
    } else {
      const double dm = std::sqrt(curD * e.d);
      j = add(P(e.len * 0.4, dm, 4000, 0.97));
      add(P(e.len * 0.25, curD * 0.9, 7000));
      add(P(e.len * 0.35, dm, 3500, 0.96));
    }
    if (idx == 0) X.popJ = j;
    if (idx > 0 && e.k != "pipe" && !X.bangJ) X.bangJ = j;
    if (e.k != "pipe") X.zones.push_back({x0, x, e.k == "cat" ? 2.0 : 3.0});
    afElems.push_back({x0, x, e.len, e.d, dIn, e.k == "pipe" ? 0 : e.k == "cat" ? 1 : e.k == "res" ? 2 : 3});
  }
  segKind = 5;
  segDOut = 0;
  std::vector<Pipe*> tipEnds;
  for (int k = 0; k < G.tips.n; k++) tipEnds.push_back(P(G.tips.len * (1 + 0.06 * k), G.tips.d, 9000, 0.995));
  {
    std::vector<End> e = pend;
    for (Pipe* t : tipEnds) e.push_back({t, 0});
    tipJ = J(e);
    X.lineJ.push_back({x, tipJ});
    if (X.manJ.empty()) X.manJ.push_back(X.lineJ.front().second);
    X.len = x + G.tips.len;
  }
  // line cut into cells for the afterfire; walls hot as after a few minutes of driving
  {
    const int N = 28;
    cells.assign(N, AfCell{});
    afLen = std::max(0.5, X.len);
    afArea = kPi * (lineD / 2000) * (lineD / 2000);
    afCellCap0 = afArea * afLen / N / vcyl;
    afScale = std::sqrt(vcyl / 0.0005) * std::pow(0.0024 / afArea, 0.25);
    for (int i = 0; i < N; i++) {
      AfCell& c = cells[i];
      c.x = (i + 0.5) * afLen / N;
      c.zone = c.x < X.xLine ? 0 : 1;
      for (auto& z : X.zones) if (c.x >= z[0] && c.x < z[1]) c.zone = int(z[2]);
      c.j = nullptr;
      if (c.zone != 0) for (auto& [jx, jp] : X.lineJ) if (jx <= c.x) c.j = jp;
      if (c.zone != 0 && !c.j) c.j = X.lineJ.front().second;
      c.Tw = c.T = 760 - 260 * c.x / afLen;
      // area and heat exchange: pipe (the bigger, the slower to cool), catalytic converter (monolith: the gas
      // takes the brick's temperature), resonator, muffler (perforated pipe in wool: a lot of wall)
      double d = lineD, tw = 0.045;
      for (auto& el : afElems) {
        if (c.x < el.x0 || c.x >= el.x1) continue;
        if (el.k == 0) { d = el.d; tw = 0.045 * std::sqrt(el.d / 50); }
        else if (el.k == 1) { d = std::sqrt(el.dIn * el.d) * 0.85; tw = 0.006; }
        else if (el.k == 2) { d = el.d; tw = 0.05; }
        else { d = el.d; tw = 0.03; }
      }
      c.A = kPi * (d / 2000) * (d / 2000);
      c.tw = tw;
    }
    film = 0; tipF = 0; tipFl = 0; afTick = 0;
    // frequency of the "boom": Helmholtz of the last muffler with the tip (hot gas), else quarter wave of the last pipe
    {
      const double cG = 550, At = G.tips.n * kPi * (G.tips.d / 2000) * (G.tips.d / 2000);
      const double Lt = G.tips.len + 0.6 * (G.tips.d / 2000) * 2;
      double V = 0, tailLen = G.tips.len;
      for (auto& el : afElems) {
        if (el.k == 3) { V = kPi * (el.d / 2000) * (el.d / 2000) * el.len; tailLen = G.tips.len; }
        else if (el.k == 0) tailLen += el.len;
      }
      afBodyF = V > 0 ? cG / (2 * kPi) * std::sqrt(At / (V * Lt)) : cG / (4 * std::max(0.3, tailLen));
      afBodyF = std::min(260.0, std::max(55.0, afBodyF));
    }
    buildPopLine(X.xLine, lineD);
  }
  // thermal line: even slices; each slice takes the pipes that cross it (in parallel: manifolds,
  // two banks); the wall has the mass of the metal (and of the converter's brick, of the muffler's wool)
  {
    const int K = 32;
    const double dx = X.len / K;
    tcells.assign(K, TCell{});
    nCatCells = 0;
    const double turbMult = 12;  // the turbine's hot surface against a pipe of its length
    const bool castMan = turbo;
    for (int k = 0; k < K; k++) {
      TCell& c = tcells[k];
      c.x = (k + 0.5) * dx;
      c.dx = dx;
      int n = 0, kind = -1;
      double ds = 0, dO = 0;
      for (auto& sg : segs)
        if (c.x >= sg[0] && c.x < sg[1]) { n++; ds += sg[2]; dO = std::max(dO, sg[3]); if (kind < 0) kind = int(sg[4]); }
      if (n == 0) {
        if (k > 0) { c = tcells[k - 1]; c.x = (k + 0.5) * dx; c.turb = false; }
        else { c.nPar = 1; c.d = lineD / 1000; c.dOut = c.d; c.kind = 1; }
      } else {
        c.nPar = n; c.d = ds / n / 1000; c.dOut = dO / 1000; c.kind = kind;
      }
      const double d = c.d, dO2 = c.dOut;
      if (c.kind == 2) {
        c.Cw = kPi * dO2 * 0.0015 * dx * 7850 * 500 + 450 * kPi * dO2 * dO2 / 4 * dx * 1000;
        c.Aout = kPi * dO2 * dx; c.mult = 30; c.eps = 0.55;
        nCatCells++;
      } else if (c.kind == 3 || c.kind == 4) {
        c.Cw = 2 * kPi * dO2 * 0.0012 * dx * 7850 * 500 + 120 * kPi * dO2 * dO2 / 4 * dx * 840;
        c.Aout = kPi * dO2 * dx; c.mult = c.kind == 3 ? 2.5 : 6; c.eps = 0.6;
      } else {
        const double t = c.kind == 0 && castMan ? 0.005 : 0.0016;
        c.Cw = c.nPar * 7850 * kPi * d * t * dx * 500;
        c.Aout = c.nPar * kPi * (d + 2 * t) * dx;
        c.mult = c.kind == 0 ? 2.5 : c.kind == 1 ? 1.3 : 1.0;
        c.eps = c.kind == 0 && castMan ? 0.7 : 0.8;
      }
      // the turbine: its cast-iron housing (~4.5 kg for a 46 mm inducer, with the size^2.5, each turbo its own),
      // and the volute, the wheel and the swirl after it give the gas far more hot surface than a pipe of the same
      // length (a pipe's surface and 13 kg left the housing under 100 C after minutes of driving)
      if (afTurbX >= 0 && afTurbX >= c.x - dx / 2 && afTurbX < c.x + dx / 2) {
        c.turb = true;
        c.Cw += turbo ? 2100 * tb_.count() * std::pow(tb_.inducerMm() / 46, 2.5) : 2100;
        c.mult = turbMult;
        c.Aout *= 2;
        c.eps = 0.8;
      }
    }
    nCatCells = std::max(1, nCatCells);
    pipeCell.clear();
    for (auto& pp : X.pipes) pipeCell.push_back({pp.get(), std::max(0, std::min(K - 1, int(pp->xm / dx)))});
  }
  const double ka1 = 343 / (2 * kPi * (G.tips.d / 2000));
  for (Pipe* t : tipEnds) {
    X.opens.push_back(std::make_unique<OpenEnd>(t, std::min(9000.0, ka1 * 1.4 * tone.bright), std::min(7000.0, ka1 * tone.bright), SR));
    X.opens.back()->gain = AREA(G.tips.d) / G.tips.n;
  }
  if (!X.popJ) X.popJ = X.junctions.back().get();
  if (!X.bangJ) X.bangJ = X.popJ;

  // ---------------- intake
  const auto& I = G.intake;
  ad = std::make_unique<Net>();
  Net& D = *ad;
  auto Q = [&](double len, double d, double fc = -1, double g = -1) {
    D.pipes.push_back(std::make_unique<Pipe>(len, AREA(d), 300, fc >= 0 ? fc : 8000 / (1 + len), g >= 0 ? g : 0.985, SR));
    return D.pipes.back().get();
  };
  auto JA = [&](std::vector<End> ends) {
    D.junctions.push_back(std::make_unique<Junction>(std::move(ends)));
    return D.junctions.back().get();
  };
  std::vector<Pipe*> runners;
  for (int i = 0; i < nPorts; i++) runners.push_back(Q(I.runner[0] * (1 + 0.01 * i), I.runner[1], 5000, 0.97));
  D.valves = runners;
  std::vector<End> apend;
  if (I.itb) {
    Pipe* plen = Q(I.plenum[0], I.plenum[1], 3000, 0.95);
    std::vector<End> trumpets;
    for (Pipe* r : runners) {
      Pipe* tb = Q(0.05, I.tb);
      Junction* j = JA({{r, 1}, {tb, 0}});
      D.thr.push_back({j, 1});
      trumpets.push_back({tb, 1});
    }
    trumpets.push_back({plen, 0});
    JA(trumpets);
    apend = {{plen, 1}};
  } else {
    Pipe* plen = Q(I.plenum[0], I.plenum[1], 3000, 0.95);
    std::vector<End> e;
    for (Pipe* r : runners) e.push_back({r, 1});
    e.push_back({plen, 0});
    Junction* pj = JA(e);
    if (I.hasVis) D.vis = pj;
    Pipe* tb = Q(0.08, I.tb);
    Junction* j = JA({{plen, 1}, {tb, 0}});
    D.thr.push_back({j, 1});
    apend = {{tb, 1}};
  }
  auto aAdd = [&](Pipe* pp) {
    std::vector<End> e = apend;
    e.push_back({pp, 0});
    JA(e);
    apend = {{pp, 1}};
    return pp;
  };
  if (I.hasDuct) aAdd(Q(I.duct[0], I.duct[1]));
  if (turbo) {
    Pipe* cin = Q(0.05, I.hasDuct ? I.duct[1] : 60);
    Pipe* last = apend[0].first;
    D.twoports.push_back(std::make_unique<TwoPort>(last, cin, 0.5, 0.3, 2500, SR));
    apend = {{cin, 1}};
  }
  aAdd(Q(I.airbox[0], I.airbox[1], 3000, 0.93));
  Pipe* snork = aAdd(Q(I.snorkel[0], I.snorkel[1], 8000, 0.995));
  D.opens.push_back(std::make_unique<OpenEnd>(snork, 1800, 1300, SR));
  D.open = D.opens.back().get();
  intakeJ = D.junctions.empty() ? nullptr : D.junctions.front().get();
  ibangs.clear(); blasts.clear(); blLp = 0; blEnv = 0;

  ports.assign(nPorts, Port{});

  limPhase = 0; limDuty = 0.5; limWasFiring = true; limiterOn = false;
  limOff = 0; limFire = true; limHystNow = limHyst;
  armed = false; highTime = 0; crackLeft = 0;
  bangs.clear(); popWindow = 0; nextCrackle = 0;
  visOpen = 0; wander = 0;
  knock = 0; knockF = {}; knockF2 = {};
  // RenewedEngine: the diesel clatter sits lower (a hard knock of 1-2.5 kHz, not a hiss)
  if (diesel) { knockF.set(1150, 1.6, SR); knockF2.set(2400, 2.6, SR); }
  else { knockF.set(1700, 2.2, SR); knockF2.set(3600, 3.5, SR); }
  lopePh = 0; lopeF = 4.2; lopeV = 0; carry[0] = carry[1] = 0;
  vtOn = false; vt = 0; vtKick = 0;
  wt = 0.05; wt2 = 0; boost = 0; wg = 0; bov = 0; bovTime = 0;
  if (turbo) tb_.reset();
  turboEx_ = 0;
  tbPh = 0; tbPh2 = 0; bladePh = 0;
  tbF = {}; bovF = {}; wgF = {}; hissF = {};
  bovF.set(4200, 0.9, SR); wgF.set(1800, 1.2, SR); hissF.set(3200, 1.5, SR);
  mechPhase = 0;
  fireEv = false; flatLeft = 0; flat = false;
  tickF = {}; tickF.set(6500, 3, SR); tick = 0; lastCam = -1;
  fanPh = 0; fanF = {}; fanF.set(1000, 0.9, SR);
  blowPh = 0; blowF = {}; blowF.set(2600, 1.4, SR);
  efanPh = 0; efanF = {}; efanF.set(1100, 0.7, SR);
  dcX = 0; dcY = 0; intLp = 0;
  fuelCut = false; fcT = 0; cutK = 0; cutAcc = 0; evCut = false;
  extW = -1;
  map = rotary ? 0.5 : 0.4;
  ovr = 0;
  interior = 0;
}

double EngineSynth::engineSample(double rpmT, double thrT, double loadT, bool firingOK) {
  const Tone& T = tone;
  const Geom& G = *geom;
  sampleCount++;
  rpm += (rpmT - rpm) * 0.0015;
  // throttle and torque do not flip in one frame: pedal or drive-by-wire travel, the ECU's torque filter
  // on tip-in and lift-off (~70-80 ms end to end); without it the sound jumps 15 dB in 20 ms ("tac")
  thrS += std::max(-1 / (0.07 * SR), std::min(1 / (0.08 * SR), thrT - thrS));
  loadS += std::max(-2 / (0.08 * SR), std::min(2 / (0.08 * SR), loadT - loadS));
  thr += (thrS - thr) * 0.004;
  load += (loadS - load) * 0.002;
  const double charge = std::max(thr, std::max(0.0, load));

  if (hasVtec) {
    const bool want = vtOn ? rpm > vtecRelease && thrT > 0.2 : rpm > vtecEngage && thrT > 0.5;
    if (want != vtOn) { vtOn = want; vtKick = want ? 1 : 0; }
    vt += ((vtOn ? 1 : 0) - vt) * (vtOn ? 0.0016 : 0.0006);
  }

  // closed-throttle vacuum: measured from idle (an F1 car idles at 4500 rpm, not on overrun)
  const double idleMap = idleMapK > 0 ? idleMapK : rotary ? 0.5 : 0.4;
  const double minMap = closedMapK > 0 ? closedMapK : 0.2;
  const double closedMap = idleMap - (idleMap - minMap) * std::min(1.0, std::max(0.0, (rpm - std::max(1000.0, idle + 200)) / 3500));
  const double mapT = diesel ? 1 : closedMap + (1 - closedMap) * std::pow(charge, 0.8);
  const double tauM = ((rotary ? 120 : 180) / std::max(400.0, rpm)) * (mapT > map ? 0.2 : 1);
  map += (mapT - map) / (tauM * SR);

  const bool cutWanted = thrT < 0.03 && load < -0.05 && rpm > (fuelCut ? 1200 : 1500) && !(afOn && afOverrun > 0);
  fcT = cutWanted ? fcT + 1 / SR : 0;
  const double cutDly = afOn ? afCutDelay : 0.06;
  fuelCut = cutWanted && fcT > cutDly;
  if (fuelCut) carry[0] = carry[1] = 0;
  // the ECU does not cut every cylinder at once: ignition retards as soon as the foot lifts (combustion ends late,
  // the puff comes out stronger), then the injectors are cut one by one at the end of the delay; otherwise the
  // engine-braking sound drops all at once after a dead time
  {
    const double ramp = std::max(0.03, std::min(0.25, cutDly - 0.04));
    // on tip-in, injection also comes back over a few cycles (wall film to rebuild, torque restored
    // gently by the ECU): the first puff does not leave at full load at once
    if (cutWanted) cutK = fuelCut ? 1 : cutRamp ? std::max(cutK, sstep(cutDly - ramp, cutDly, fcT)) : 0;
    else cutK = cutRamp ? std::max(0.0, cutK - 1 / (0.07 * SR)) : 0;
    retK += ((cutWanted && cutRamp ? 1.0 : 0.0) - retK) * (cutWanted ? 1 / (0.06 * SR) : 1 / (0.08 * SR));
  }

  const double idleW = std::max(0.0, 1 - (rpm - idle + 200) / 1200) * (1 - charge);
  wander += (rand() - wander) * 0.0003;
  const double bw = brap ? std::min(1.0, std::max(0.0, 1 - (rpm - idle - 1100) / 1600)) * (1 - 0.75 * std::min(1.0, charge * 1.6)) * (lopeK > 0 ? lopeK : 1) : 0;
  if (bw > 0) {
    lopePh += lopeF / SR;
    if (lopePh > 1) { lopePh -= 1; lopeF = 3.2 + 2.2 * std::fabs(rand()); }
    lopeV = std::sin(lopePh * 2 * kPi);
  }
  const double cycleHz = (rpm * (1 + 0.035 * idleW * wander + 0.035 * bw * lopeV)) / (twoStroke ? 60 : 120);
  const double prev = phase;
  phase += cycleHz / SR;
  const int nEv = rotary ? 4 : cyl;
  int k = -1;
  if (!fireAt.empty()) {  // RenewedEngine: uneven intervals (a V-twin's "potato-potato")
    for (size_t i = 0; i < fireAt.size() && k < 0; i++) {
      const double fa = fireAt[i];
      if ((prev < fa && phase >= fa) || (prev < fa + 1 && phase >= fa + 1)) k = int(i);
    }
  } else {
    const int64_t evPrev = int64_t(std::floor(prev * nEv)), evNow = int64_t(std::floor(phase * nEv));
    if (evNow != evPrev) k = int(((evNow % nEv) + nEv) % nEv);
  }
  if (k >= 0) {
    fireEv = true;
    Port& port = ports[rotary ? k % 2 : k];
    const double portPeriod = rotary ? 0.5 / cycleHz : 1 / cycleHz;
    const double mp = map + 0.8 * boost;
    const double idleish = std::max(0.0, 1 - (rpm - idle + 200) / 1400) * (1 - charge);
    evCut = fuelCut;
    if (!evCut && cutK > 0) {  // progressive cut: cylinders cut at regular intervals
      cutAcc += cutK;
      if (cutAcc >= 1) { cutAcc -= 1; evCut = true; }
    } else if (cutK <= 0) cutAcc = 0;
    bool fires;
    if (afOn) fires = afEvent(firingOK, thrT);
    else {
      fires = firingOK && !evCut;
      if (fires && idleish > 0.3 && mrand() < 0.004) fires = false;
    }
    // a two-stroke at light load does not scavenge well: it fires every other turn, irregularly ("four-stroking")
    if (fires && twoStroke && mrand() < 0.45 * std::max(0.0, 1 - charge * 2.2) * (0.4 + 0.6 * idleish)) fires = false;
    const double fuel = diesel ? std::max(0.07, charge) : 1;
    double pEvo = fires ? (diesel ? mp * (2.6 + 2.0 * fuel) : 4.6 * mp) : 0.95 * mp;
    const double ck = cylK[size_t(k) % cylK.size()];
    if (fires && diesel) {
      const double kq = (0.45 + 0.55 * (1 - std::min(1.0, charge * 1.4))) * (0.75 + 0.25 * std::min(1.0, rpm / 3000));
      knock = kq * (0.8 + 0.4 * mrand()) * ck * (1 + 0.6 * coldCool);  // harder knock when cold
    }
    if (fires && !diesel) pEvo *= 1 + 0.8 * retK * (1 - charge);  // retarded ignition: late combustion
    // the air's density (RenewedEngine): cold, dry air holds more oxygen, a bigger charge burns to a higher pressure;
    // hot or humid air the other way (1 at 40 C in the intake, a warm engine on an ordinary day). A diesel is limited
    // by its fuel: half the effect
    if (fires) pEvo *= diesel ? std::sqrt(rhoK_) : rhoK_;
    if (fires) {
      // cold engine: mixture enriched on cold walls, more irregular combustion
      pEvo *= 1 + gauss() * (0.03 + 0.1 * idleish + (rotary ? 0.05 : 0) + 0.05 * coldCool) + 0.22 * vt;
      pEvo *= 1 + (ck - 1) * (0.35 + 0.65 * idleish);
      if (bw > 0) {
        const int ri = k % 2;
        const double phi = 0.95 + 0.13 * lopeV + 0.02 * gauss() + carry[ri];
        const double eta = 1 / (1 + std::exp(-(phi - 0.97) / 0.025));
        carry[ri] = 0.25 * (1 - eta) * phi;
        const double burn = std::max(0.12, (eta * phi) / 0.97);
        pEvo *= 1 - bw + bw * burn;
      } else if (rotary && rpm < idle + 800 && mrand() < 0.2) pEvo *= 0.45 + 0.35 * mrand();
    }
    const double pExh = 1.05 + (turbo ? 0.5 * boost : 0);
    double dP = (pEvo - pExh) / 3.55;
    // during the progressive cut, each puff slides from late combustion (overpressure) to the driven engine
    // (vacuum) with continuous energy: a linear mix would go through zero (a hole), drawing the cut cylinders at
    // random would alternate two opposite sounds (a hiccupping engine)
    const bool ramping = !diesel && cutK > 0 && cutK < 1 && (fires || evCut);
    if (ramping) {
      const double dF = (4.6 * mp * (1 + 0.8 * retK * (1 - charge)) * (1 + gauss() * 0.03) - pExh) / 3.55;
      const double dM = (0.95 * mp - pExh) / 3.55;
      const double lin = dF + (dM - dF) * cutK;
      dP = std::sqrt((1 - cutK) * dF * dF + cutK * dM * dM) * (lin >= 0 ? 1 : -1);
      pEvo = pExh + 3.55 * dP;
    }
    port.exT = 0;
    port.exAmp = dP;
    auto camOf = [&](const double* c) { return c[0] + (c[1] - c[0]) * vt; };
    const double per = rotary || twoStroke ? 360 : 720;
    const double cam = camOf(G.exCam);
    port.exDur = portPeriod * (cam / per);
    const double degPerS = rpm * 6;
    const double tauR = std::max(0.00004, T.pulse * (rotary ? 0.12 : 0.3) * (1 - 0.35 * vt));
    const double pr = std::max(pEvo, pExh) / std::max(0.05, std::min(pEvo, pExh));
    const double soft = std::min(1.0, std::max(0.0, (2.8 - pr) / 0.95));
    const double tr = tauR + (((rotary ? 0.03 : 0.08) * cam) / degPerS) * soft;
    const double td = std::max(tbMax * (1 - 0.3 * vt), 1.3 * tr);
    const double pw = 1 + 2 * soft;
    const double tPk = tr * std::log(1 + (pw * td) / tr);
    port.bNorm = 1 / (std::pow(1 - std::exp(-tPk / tr), pw) * std::exp(-tPk / td));
    port.pw = pw;
    port.kr = std::exp(-1 / (tr * SR));
    port.kd = std::exp(-1 / (td * SR));
    port.er = 1; port.ed = 1;
    port.td = td;
    port.exRamp = std::max(0.01, (rotary ? 0.06 : 0.2) * soft);
    port.disp = 0.13 * std::min(1.4, rpm / 6000) * (ramping ? 1 + 0.25 * cutK : fires ? 1 : 1.25);
    // jet noise on opening: only when the cylinder empties into the exhaust; a cylinder under vacuum
    // (closed throttle without combustion) instead draws gas from the line, and that jet stays in the cylinder
    port.nz = std::fabs(dP) * std::sqrt(std::fabs(dP)) * (rotary ? 0.35 + 0.35 * thr : T.noise) * 0.35 * (1 - 0.85 * soft) *
              (dP > 0 ? 1.0 : 0.08);
    port.inWait = int64_t(jsRound(((rotary ? 0.45 : 210.0 / 720) / cycleHz) * SR));
    port.inAmp = (0.15 + 0.85 * map) * (0.25 + rpm / 7000) * (1 + 1.1 * vt) * (1 + 0.4 * boost);
    port.inQ = 1 - 0.5 * vt;
    port.inRev = 0.45 * std::max(0.0, pExh - mp);
    const double ov = 25 / degPerS;
    port.revA = std::max(0.00012, 0.2 * ov);
    port.revB = std::max(0.0005, 0.7 * ov);
    port.inDur = portPeriod * std::min(0.95, camOf(G.inCam) / per);
  }
  if (phase >= 1) phase -= 1;

  // ---- exhaust network
  Net& X = *ex;
  for (auto& pp : X.pipes) pp->arrive();
  for (size_t i = 0; i < X.valves.size(); i++) {
    Port& port = ports[i];
    Pipe* pipe = X.valves[i];
    const double t = port.exT / SR;
    port.exT++;
    double src = 0, r = 0.96;
    if (t < port.exDur) {
      const double lift = std::sin((kPi * t) / port.exDur);
      r = 0.96 - 0.61 * std::min(1.0, lift / port.exRamp / 3.1);
      port.er *= port.kr;
      port.ed *= port.kd;
      const double blow = port.pw == 1 ? (1 - port.er) * port.ed : std::pow(1 - port.er, port.pw) * port.ed;
      src = port.exAmp * port.bNorm * blow + port.disp * std::sin((kPi * t) / port.exDur);
      if (port.nz > 0.002) src += port.nz * rand() * std::exp(-t / (port.td * 1.6));
    }
    pipe->oA = r * pipe->aA + src;
  }
  for (auto& jj : X.junctions) jj->ext = 0;
  if (intakeJ) intakeJ->ext = 0;
  auto pulse = [&](std::vector<Bang>& L, double k) {
    for (size_t j = L.size(); j-- > 0;) {
      Bang& bg = L[j];
      const double t = bg.t++;
      if (t < 0) continue;
      const double u = t / bg.tr;
      bg.j->ext += k * bg.amp * u * std::exp(1 - u) * (1 + 0.35 * rand() * std::exp(-0.5 * u));
      if (u > 14) L.erase(L.begin() + j);
    }
  };
  pulse(bangs, 0.58);
  pulse(ibangs, 0.5);
  for (TwoPort* tp : X.turbines) {
    const double base = 0.68 + 0.2 * wg;
    if (tp->secondary) {
      const double o = std::min(1.0, wt2 / std::max(0.05, wt));
      tp->T = base * o;
      tp->R = 0.25 + 0.7 * (1 - o);
    } else tp->T = base;
  }
  for (auto& j : X.junctions) j->scatter();
  for (auto& tp : X.twoports) tp->scatter();
  double exhaust = 0, jet = 0;
  auto mr = [this]() { return mrand(); };
  for (auto& o : X.opens) { o->scatter(mr); exhaust += o->out * o->gain; jet += o->jet * o->gain; }
  lastJet = jet;
  const double jv = std::min(1.0, (rpm * (map + 0.8 * boost)) / 2500);
  exhaust += jet * jetK * jv * jv;
  for (auto& pp : X.pipes) pp->commit();

  // ---- intake network
  Net& D = *ad;
  for (auto& pp : D.pipes) pp->arrive();
  for (size_t i = 0; i < D.valves.size(); i++) {
    Port& port = ports[i];
    Pipe* pipe = D.valves[i];
    if (port.inWait >= 0) { if (port.inWait-- == 0) port.inT = 0; }
    const double t = port.inT / SR;
    port.inT++;
    double src = 0, r = 0.86;
    if (t < port.inDur) {
      r = 0.4;
      const double sn = std::sin((kPi * t) / port.inDur);
      src = -port.inAmp * (port.inQ < 0.99 ? std::pow(sn, port.inQ) : sn) * (1 + 0.25 * T.noise * rand());
      if (port.inRev > 0.005 && t < 6 * port.revB)
        src += port.inRev * (1 - std::exp(-t / port.revA)) * std::exp(-t / port.revB) * (1 + 0.4 * rand());
    }
    pipe->oA = r * pipe->aA + src;
  }
  const double thrA = diesel ? 1 : 0.03 + 0.97 * std::pow(thr, 1.4);
  for (auto& [j, k] : D.thr) j->yMul[k] = thrA;
  if (D.vis) {
    visOpen += ((rpm > G.intake.visRpm && thr > 0.3 ? 1 : 0) - visOpen) * 0.002;
    const double a = G.intake.visArea + (1 - G.intake.visArea) * visOpen;
    for (size_t k = 0; k < D.valves.size(); k++) D.vis->yMul[k] = a;
  }
  for (auto& j : D.junctions) j->scatter();
  for (auto& tp : D.twoports) tp->scatter();
  D.open->scatter(mr);
  for (auto& pp : D.pipes) pp->commit();
  const double intake = D.open->out;
  hissF.tick(rand());
  // closed-throttle hiss: the air goes sonic there once the vacuum passes ~0.5 bar; it depends on the
  // throttle and the vacuum, not on the injection (it rises with the pressure drop, not at the cut)
  ovr += (sstep(0.65, 0.4, map) - ovr) * 0.0005;
  const double hiss = (diesel ? 0 : 1) * hissF.bp * (1 - thr) * std::min(1.0, rpm / 6000) * (0.01 + 0.022 * ovr) * (1 + interior);

  const double inMix = intake * (1 + (intakeK - 1) * std::pow(thr, 2.5)) * (0.1 + 0.2 * T.roar) * (1 + 0.6 * vt);
  const double phys = exhaust + inMix * (1 + 1.5 * interior);
  lastPhys = phys;
  lastHiss = hiss; lastExh = exhaust; lastIn = inMix * (1 + 1.5 * interior);
  double s = hiss * (1 + 0.6 * vt);

  double tbIn = 0;
  if (turbo) { tbIn = turboSample(charge, thrT); s += tbIn; }
  // (the turbo's part of each output, kept out of the idle gain: the gain lifts the engine's body, not a turbo
  // running down as the revs reach idle)
  tbOutIn_ = tbIn * T.gain;
  tbOutEx_ = (turbo ? turboEx_ : 0) * T.gain;
  // separate outputs (spatial sound): exhaust, intake (+ hiss, turbo), mechanical (the rest)
  const double sIn = s;

  mechPhase += ((rpm / 60) * 6.5) / SR;
  if (mechPhase > 1) mechPhase -= 1;
  s += std::sin(mechPhase * kPi * 2) * (rotary ? 0.004 : 0.01) * (rpm / 7000);
  if (!rotary && !twoStroke) {  // a two-stroke has no valves
    const int64_t camEv = int64_t(std::floor(phase * cyl * 2));
    if (camEv != lastCam) { lastCam = camEv; tick = 0.6 + 0.4 * mrand(); }
    tick *= 0.995;
    tickF.tick(rand() * tick);
    // cold oil: noisier tappets and piston clearances
    s += tickF.bp * (0.008 * (0.3 + rpm / 8000) + 0.002 * idleW) * (diesel ? 0.7 : 1) * (1 + 0.9 * coldOil);
  }
  if (diesel) {
    knock *= 0.9905;  // RenewedEngine: a slightly longer knock (2.2 ms), heard as a clack
    const double e = rand() * knock;
    knockF.tick(e);
    knockF2.tick(e);
    s += (knockF.bp * 0.2 + knockF2.bp * 0.045) * knockK * (1 - 0.4 * interior);  // the upper band halved (2026-12-15: harsh)
  }
  if (hasBlower) {
    // RenewedEngine: the blower's rotors pump the air in pulses (whine), and the air rushes through (hiss); louder
    // with the revs and the load (the boost it makes)
    blowPh += (rpm / 60) * blowerRatio * blowerLobes / SR;
    if (blowPh > 1) blowPh -= 1;
    blowF.tick(rand());
    const double r = rpm / 6000;
    const double lvl = blowerK * 0.03 * r * r * (0.3 + 0.7 * thr) * (1 + 0.8 * interior);
    s += (0.5 * std::sin(blowPh * kPi * 2) + 0.2 * std::sin(blowPh * kPi * 4) + 0.08 * std::sin(blowPh * kPi * 6) +
          blowF.bp * 0.6 * thr) * lvl;
  }
  if (hasFan) {
    const double fr = (rpm / 60) * fanRatio;
    fanPh += (fr * fanBlades) / SR;
    if (fanPh > 1) fanPh -= 1;
    fanF.tick(rand());
    const double r = rpm / 6000;
    // viscous coupling: the fan only really turns once the water is hot
    const double lvl = (0.016 * r * r * (1 + 1.2 * interior) + 0.0015 * r) * (0.35 + 0.65 * fanVisc);
    s += (0.3 * std::sin(fanPh * kPi * 2) + 0.12 * std::sin(fanPh * kPi * 4) + fanF.bp * 1.4) * lvl;
  }
  // electric radiator fan (thermal switch): blowing and blade frequency, spins up in ~1 s, stops in ~5 s
  efan += ((efanOn ? 1.0 : 0.0) - efan) * (efanOn ? 1 / (1.2 * SR) : 1 / (5 * SR));
  if (efan > 0.002) {
    efanPh += (44 * efan * 7) / SR;
    if (efanPh > 1) efanPh -= 1;
    efanF.tick(rand());
    s += (0.25 * std::sin(efanPh * kPi * 2) + 1.2 * efanF.bp) * 0.006 * efan * efan * (1 - 0.3 * interior);
  }
  if (vtKick > 0.003) {
    s += rand() * vtKick * 0.12;
    vtKick *= 0.9986;
  }
  if (thermLegacy) egt += (0.25 + 0.75 * charge * std::min(1.0, rpm / redline) - egt) / (SR * 3);
  outEx_ = (exhaust * norm + turboEx_) * T.gain;
  outIn_ = (inMix * norm + sIn) * T.gain;
  outMech_ = (s - sIn) * T.gain;
  return (phys * norm + s + turboEx_) * T.gain;
}

double EngineSynth::turboSample(double charge, double thrT) {
  if (!turboLegacy) {
    // the simulated turbo: the throttle sets the manifold's share of the charge pressure, the fuel and the gas
    // temperature drive the turbine
    tb_.setEngine(rpm, diesel ? 1 : map, egtK, diesel ? std::max(0.1, charge) : 1 - cutK);
    double a = 0, b = 0;
    tb_.sample(a, b);
    wt = 0.05 + 0.95 * tb_.shaft();
    wt2 = tb_.shaft2();
    boost = std::min(1.2, tb_.boost());
    // the exhaust's own model opens its turbine path with wg near overboost (a gate at its usual working opening,
    // ~0.5 at full boost, leaves the engine's sound as calibrated)
    wg = std::max(0.0, std::min(1.0, (tb_.gate() - 0.5) / 0.5));
    turboEx_ = b * turboK * turboTestK;
    return a * turboK * turboTestK;
  }
  const double dt = 1 / SR;
  const double flow = std::min(1.2, (rpm / redline) * (0.15 + 0.85 * charge));
  const double sp = std::min(1.0, std::max(0.0, (rpm - spool[0]) / spool[1]));
  if (extW >= 0) {
    wt += (0.15 + 0.85 * std::sqrt(extW) - wt) * 30 * dt;
  } else {
    const double target = 0.08 + 1.05 * sp * std::sqrt(charge) * (0.4 + (0.6 * flow) / 1.2);
    const double up = 0.9 + 3.2 * flow;
    wt += (target - wt) * (target > wt ? up : 0.45) * dt;
  }
  if (rotary) {
    const bool on = rpm > 4500 && thr > 0.6;
    wt2 += ((on ? wt : 0.03) - wt2) * (on ? 2.5 : 0.6) * dt;
  }
  const double raw = std::max(0.0, wt - 0.15) / 0.85;
  const double bTarget = std::min(1.0, raw * raw * 1.15) * (0.25 + 0.75 * thr);
  boost += (bTarget - boost) * (bTarget > boost ? 6 : 10) * dt;
  wg += (std::min(1.0, std::max(0.0, (raw * raw * 1.15 - 1) * 4)) * thr - wg) * 20 * dt;
  double s = 0;
  const double f = 900 + 5200 * wt;
  tbPh += f / SR; if (tbPh > 1) tbPh -= 1;
  bladePh += (f * 7.3) / SR; if (bladePh > 1) bladePh -= 1;
  tbF.set(f * 1.5, 6, SR);
  tbF.tick(rand());
  const double lvl = wt * wt * (0.35 + 0.65 * std::min(1.0, flow)) * turboK;
  const double k = turboParallel ? 0.75 : 1;
  s += (std::sin(tbPh * kPi * 2) * 0.03 + std::sin(bladePh * kPi * 2) * 0.008 + tbF.bp * 0.045) * lvl * k;
  if (rotary && wt2 > 0.05) {
    tbPh2 += (f * 1.17) / SR; if (tbPh2 > 1) tbPh2 -= 1;
    s += std::sin(tbPh2 * kPi * 2) * 0.025 * wt2 * wt2;
  }
  if (diesel) wg = 0;
  if (wg > 0.02) { wgF.tick(rand()); s += wgF.bp * wg * 0.025 * (0.6 + 0.4 * mrand()); }
  if (!diesel && thrT < 0.18 && boost > 0.25 && bov <= 0.002) { bov = boost; bovTime = 0; }
  if (bov > 0.002) {
    bovTime += dt;
    bovF.tick(rand());
    const double flutter = turboParallel
        ? 0.45 + 0.55 * (std::sin(bovTime * kPi * 2 * (7 + 9 * bov)) > 0 ? 1 : 0) * std::min(1.0, bov * 2.2)
        : 1;
    s += bovF.bp * bov * 0.5 * flutter;
    bov *= turboParallel ? 0.99987 : 0.99991;
    boost *= 0.9998;
  }
  return s * turboTestK;
}

// ---------------- thermal
// No hand-set temperature: the gas leaves the valve at a temperature that depends on the load, the rpm and the
// ignition (injection cut: air goes through), then it heats or cools the walls of the line slice
// by slice (turbulent exchange, Dittus-Boelter); the walls have their mass (thin pipe, cast iron, converter brick,
// muffler wool) and cool in the air that passes under the car and by radiation. The lit catalytic converter
// heats the gas (oxidation of unburnt fuel), the turbine expands it. Engine side: block, water (thermostat, radiator,
// fan) and oil, and the intake air (under the bonnet, after the compressor and the intercooler).
void EngineSynth::thermStep(double dt, double rpmV, double mapV, double boostV, double speedV, double cutV, double retV, double chargeV) {
  const double rpmN = std::min(1.0, rpmV / redline);
  coldOil = sstep(348.0, 298.0, tOil);
  coldCool = sstep(343.0, 293.0, tCool);
  const double pr = turbo ? 1 + 1.5 * std::max(0.0, boostV) : 1;
  const double tBay = tAmb + 10 + 35 * std::exp(-speedV / 15);
  // intake air: heated under the bonnet at a standstill, by the compression (the intercooler takes three quarters back)
  const double dTc = tAmb * (std::pow(pr, 0.286) - 1) / 0.7;
  // (rain on the intercooler takes more back)
  const double iatT = tAmb + 22 * std::exp(-speedV / 6) + 0.3 * (1 - 0.3 * rain_) * dTc;
  tIat += (iatT - tIat) * std::min(1.0, dt / 12);
  // humid air: the water vapour takes the place of some air (Magnus formula for its saturation pressure)
  const double tC = tAmb - 273.15, pv = humid_ * 610.94 * std::exp(17.625 * tC / (tC + 243.04));
  const double dryK = 1 - 0.378 * pv / 101325;
  const double mAir = std::max(2e-4, dispTot * rpmV / 120 * std::max(0.05, mapV) * 0.9 * 101325 * pr * dryK / (287 * tIat));
  rhoK_ = std::max(0.75, std::min(1.25, 313.0 / tIat * dryK / 0.989));
  const double fuelFrac = diesel ? std::max(0.07, chargeV) / 20 : (1 - cutV) / 14.7;
  const double mdot = mAir * (1 + fuelFrac);
  const double pFuel = mAir * fuelFrac * 43e6;
  // gas at the valve
  double Tf = diesel ? 470 + 480 * std::max(0.07, chargeV) * (0.5 + 0.5 * rpmN)
                     : 620 + 560 * std::sqrt(std::max(0.0, chargeV)) * (0.45 + 0.55 * rpmN) + 150 * retV + (rotary ? 90 : 0);
  Tf -= 60 * coldCool;
  Tf -= 400 * (1 - dryK);  // the vapour slows the burn and soaks up heat: a little cooler gas
  const double egtT = Tf * (1 - cutV) + 480 * cutV;
  egtK += (egtT - egtK) * std::min(1.0, dt / 0.25);

  const double cp = 1100, sig = 5.67e-8;
  double Tin = egtK;
  // the EGT probe (telemetry): at the turbine inlet, else at the end of the manifold; a 6 mm sheathed thermocouple
  // follows the gas with a time constant that grows as the flow falls (its film coefficient goes with the flow^0.6):
  // ~1.5 s at full flow, up to 10 s at idle
  int probeAt = -1;
  for (size_t i = 0; i < tcells.size(); i++) if (tcells[i].turb || tcells[i].kind == 0) { probeAt = int(i); if (tcells[i].turb) break; }
  double probeGas = egtK;
  for (auto& c : tcells) {
    const double mp = mdot / c.nPar;
    const double Tm = std::max(300.0, c.Tg);
    const double mu = 3.3e-5 * std::pow(Tm / 700, 0.7), kg = 0.052 * std::pow(Tm / 700, 0.8);
    const double Re = 4 * mp / (kPi * c.d * mu);
    const double h = std::max(4.0, 0.023 * std::pow(Re, 0.8) * 0.87) * kg / c.d;
    const double ntu = h * c.mult * kPi * c.d * c.dx / (mp * cp);
    double Tout = c.Tw + (Tin - c.Tw) * std::exp(-ntu);
    double Q = mdot * cp * (Tin - Tout);
    if (c.kind == 2) {
      const double qx = sstep(500.0, 620.0, c.Tw) * 0.012 * pFuel / nCatCells;
      Tout += 0.6 * qx / (mdot * cp);
      Q += 0.4 * qx;
    }
    if (c.turb) Tout *= 1 - 0.7 * (1 - std::pow(pr, -0.25));
    c.Tg = 0.5 * (Tin + Tout);
    const bool bay = c.kind == 0 || c.turb;  // the manifold and the turbine sit in the engine bay
    const double Tair = bay ? tBay : tAmb;
    double hout = bay ? 7 + 1.5 * std::pow(speedV, 0.6) : 5 + 2.2 * std::pow(speedV, 0.75);
    // rain: the spray from the wheels on the line under the car (boiling off a hot pipe), less in the bay
    hout *= 1 + rain_ * (bay ? 0.4 : 2.5 * std::min(1.0, 0.2 + speedV / 15));  // line in the tunnel, under heat shields
    const double Tw2 = c.Tw * c.Tw, Ta2 = Tair * Tair;
    const double loss = c.Aout * (hout * (c.Tw - Tair) + c.eps * sig * (Tw2 * Tw2 - Ta2 * Ta2));
    c.Tw += (Q - loss) * dt / c.Cw;
    if (&c - tcells.data() == probeAt) probeGas = c.Tg;
    Tin = Tout;
  }
  tailK = Tin;
  {
    const double mRef = std::max(2e-4, dispTot * redline / 120 * 1.06 * pr);
    const double tau = std::min(10.0, std::max(1.5, 1.5 * std::pow(mRef / mdot, 0.6)));
    if (egtProbe < 0) egtProbe = probeGas;
    egtProbe += (probeGas - egtProbe) * std::min(1.0, dt / tau);
  }

  // engine: combustion heats the block, which heats the water and the oil; thermostat (85 -> 95 °C), radiator (the air
  // of the speed, the fan), thermal switch of the electric fan (100 / 94 °C), viscous coupling of the mechanical fan
  if (elecFan) { if (tCool > 373) efanOn = true; else if (tCool < 367) efanOn = false; }
  fanVisc = 0.3 + 0.7 * sstep(361.0, 371.0, tCool);
  const double ths = std::max(0.04, sstep(357.0, 368.0, tCool));
  const double ua = eSize * (30 + 45 * speedV + (efanOn ? 450 : 0) + (hasFan ? 500 * rpmN * fanVisc : 0)) * ths * (1 + 0.4 * rain_);
  const double qComb = (diesel ? 0.26 : 0.30) * pFuel + 1500 * rpmN * eSize;
  const double qbc = 2200 * eSize * (tBlock - tCool);
  const double qbo = (450 + 400 * rpmN) * eSize * (tBlock - tOil);
  const double qbA = (6 + 0.8 * speedV) * eSize * (tBlock - tBay);
  const double qoA = (10 + 2 * speedV) * eSize * (tOil - tAmb);
  tBlock += (qComb - qbc - qbo - qbA) * dt / (55000 * eSize);
  tCool += (qbc - ua * (tCool - tAmb)) * dt / (30000 * eSize);
  tOil += (qbo - qoA + 600 * rpmN * rpmN * eSize) * dt / (12000 * eSize);
}

void EngineSynth::thermApply() {
  for (auto& [pp, k] : pipeCell) pp->setTempK(tcells[size_t(k)].Tg);
  for (auto& pp : ad->pipes) pp->setTempK(tIat);
}

EngineSynth::Telemetry EngineSynth::telemetry() const {
  Telemetry t;
  t.rpm = rpm; t.idle = idle; t.redline = redline; t.throttle = thr; t.load = load;
  t.limiterKind = limKind; t.limiter = limiterOn; t.fuelCut = fuelCut; t.flatShift = flat;
  t.cutShare = cutK; t.retard = retK; t.knock = diesel ? knock : 0;
  t.hasVtec = hasVtec; t.vtec = vtOn;
  t.lambda = telLam_; t.misfires = telMisfires_; t.pops = telBangs_;
  t.afterfire = afOn;
  for (const AfCell& c : cells) {
    t.unburnt += c.f;
    if (c.fl > 0 || c.ig > 0) t.flame = true;
    t.hottestC = std::max(t.hottestC, c.T - 273.15);
    if (c.zone == 2) t.catC = std::max(t.catC, c.Tw - 273.15);
  }
  t.th = therm();
  t.diesel = diesel; t.rotary = rotary; t.turbo = turbo;
  if (turbo && !turboLegacy) {
    t.turbos = tb_.count();
    for (int i = 0; i < 2; i++) t.shaftRpm[i] = tb_.shaftRpm(i);
    t.shaftShare = tb_.shaft();
    t.boostBar = tb_.boostBar();
    t.gate = tb_.gate();
    t.bov = tb_.bovOpen();
    t.surge = tb_.surgeFlow();
    t.turbineC = tb_.egt() - 273.15;
    t.hasValve = tb_.hasValve();
    t.boostTarget = tb_.boostTargetBar();
    t.manifoldBar = (1.01325 + std::max(-1.0, t.boostBar)) * std::max(0.05, std::min(1.0, map));
  } else {
    t.manifoldBar = 1.01325 * std::max(0.05, std::min(1.0, map)) * (turbo ? 1 + 0.9 * boost : 1);
    t.boostBar = turbo ? 0.9 * boost : 0;
  }
  return t;
}

EngineSynth::Therm EngineSynth::therm() const {
  Therm t{};
  t.egtK = egtK;
  t.tailK = tailK;
  if (!tcells.empty()) {
    const TCell& m = tcells[tcells.size() / 2];
    t.midK = m.Tg;
    t.wallMidK = m.Tw;
  }
  t.coolantC = tCool - 273.15;
  t.oilC = tOil - 273.15;
  t.iatC = tIat - 273.15;
  t.fan = efan;
  t.probeK = egtProbe < 0 ? egtK : egtProbe;
  for (const TCell& c : tcells) {
    if (c.kind == 0) t.manWallK = std::max(t.manWallK, c.Tw);
    if (c.turb) t.turbWallK = c.Tw;
    if (c.kind == 2) t.catWallK = std::max(t.catWallK, c.Tw);
  }
  return t;
}

void EngineSynth::setWarm(double w, double ambientC) {
  tAmb = ambientC + 273.15;
  tBlock = tCool = tOil = tIat = tAmb;
  egtK = tAmb;
  egtProbe = -1;
  for (auto& c : tcells) c.Tw = c.Tg = tAmb;
  // the afterfire's line too: hot as after a few minutes of driving, or at the air's temperature when cold
  for (auto& c : cells) c.Tw = c.T = tAmb + (760 - 260 * c.x / std::max(0.5, afLen) - tAmb) * std::max(0.0, std::min(1.0, w));
  if (w > 0) {
    // link: a few minutes of driving at half load, then the wait at the start, engine idling
    tBlock = tAmb + (360 - tAmb) * w;
    tCool = tAmb + (355 - tAmb) * w;
    tOil = tAmb + (345 - tAmb) * w;
    const double cruise = 0.42 * redline;
    for (double t = 0; t < 300 * w; t += 0.1) thermStep(0.1, cruise, 0.45, 0.2, 20, 0, 0, 0.35);
    for (double t = 0; t < 60 * w; t += 0.1) thermStep(0.1, idle, rotary ? 0.5 : 0.4, 0, 0, 0, 0, 0);
  }
  efanOn = false;
  efan = 0;
  thermApply();
}

void EngineSynth::process(float* out, int n, const EngineParams& P) {
  SynthOut o;
  o.mono = out;
  render(o, n, P);
}

void EngineSynth::render(const SynthOut& O, int n, const EngineParams& P) {
  const double rpmT = P.rpm, thrT = P.throttle, loadT = P.load, intr = P.interior;
  const bool limReq = P.limiter;
  Gearbox* gb = gbx.get();
  const bool gOn = gb && P.gear >= 0 && P.gear < int(gb->gears.size());
  if (gOn) gb->block(P.gear, P.outRev, P.gload, rpm, P.seq);
  const double gMix = 0.55 + 0.45 * intr;
  interior = intr;
  extW = P.turbo;
  if (hasFan) fanF.set(std::min(9000.0, std::max(150.0, (rpm / 60) * fanRatio * fanBlades * 1.3)), 0.8, SR);
  tAmb = P.ambient + 273.15;
  vSpeed = P.airSpeed >= 0 ? P.airSpeed : P.speed;
  humid_ = std::max(0.0, std::min(1.0, P.humidity));
  rain_ = std::max(0.0, std::min(1.0, P.rain));
  if (thermLegacy) {
    for (auto& pp : ex->pipes) { pp->setTemp(0.8 + 0.45 * egt); pp->yT = 1; }
  } else {
    thermStep(n / SR, rpm, map, turbo ? boost : 0, vSpeed, cutK, retK, std::max(thr, std::max(0.0, load)));
    thermApply();
  }
  const bool split = O.ex || O.in || O.mech;
  // soft saturation of the engine (same curve for the mix and for each separate output)
  auto soft = [](double y) {
    const double ay = std::fabs(y);
    return ay < 0.6 ? y : jsSign(y) * (0.6 + 0.35 * std::tanh((ay - 0.6) / 0.35));
  };
  auto dcb = [](double x, double& X, double& Y) {
    const double y = x - X + 0.9993 * Y;
    X = x;
    Y = y;
    return y;
  };

  // soundTone.idleGain: a quiet idle brought up, as an ear (or the game's mix) hears it next to the full-throttle roar;
  // it fades out as the revs or the throttle rise, so the pull itself is unchanged
  double gI = 1;
  if (idleLpA_ <= 0) idleLpA_ = 1 - std::exp(-2 * kPi * 2000 / SR);
  if (idleGainDb > 0) {
    const double wR = std::max(0.0, std::min(1.0, 1 - (rpm - idle * 1.05) / 1100));
    const double wT = std::max(0.0, std::min(1.0, 1 - thr / 0.3));
    idleW_ += (wR * wT - idleW_) * std::min(1.0, n / SR / 0.12);
    gI = std::pow(10.0, idleGainDb * idleW_ / 20);
  }
  auto rnd = [this]() { return rand(); };
  for (int i = 0; i < n; i++) {
    if (limReq && thrT > 0.4) limiterOn = true;
    else if (!limReq || thrT < 0.25) limiterOn = false;
    bool firing = true;
    double thrE = thrT;
    if (limiterOn) {
      // the engine overshoots its limit while it fires, the cut lets it fall back below (rpm offset limOff), then it
      // fires again: the bounce, its depth and its rate are the limiter's own (limKind)
      if (limKind == 4) {
        // governor: the fuel tapers off near the limit, the revs hunt a little around it
        limPhase += 2.2 / SR;
        if (limPhase >= 1) limPhase -= 1;
        limOff = 18 * std::sin(limPhase * 2 * kPi);
        thrE = std::min(thrT, 0.32 + 0.08 * std::sin(limPhase * 2 * kPi + 1.2));
      } else if (limKind == 3) {
        // soft: the ECU skips cylinders (more the further over) and retards the rest: the revs stay put
        limOff += (limFire ? limRise : -limFall) / SR;
        if (fireEv) limFire = mrand() >= std::max(0.0, std::min(1.0, 0.5 + limOff / (2 * limHyst)));
        firing = limFire;
      } else {
        limOff += (limFire ? limRise : -limFall) / SR;
        if (limFire && limOff >= limOver) limFire = false;
        else if (!limFire && limOff <= -limHystNow) { limFire = true; limHystNow = limHyst * (0.8 + 0.4 * mrand()); }
        firing = limFire;
      }
      limWasFiring = firing;
    } else {
      limWasFiring = limFire = true;
      limOff *= 1 - 1 / (0.05 * SR);
    }
    flat = flatLeft > 0;
    if (flat) { flatLeft--; firing = false; }

    if (afOn && ++afTick >= 32) { afTick = 0; afStep(32 / SR); }
    afClock += 1 / SR;
    fireEv = false;
    // the idle gain lifts what lies below ~2 kHz only (the engine's body): lifted whole, the flow noise, the intake's
    // hiss and the radiator fan above it were a constant breath at a stop
    double s = engineSample(rpmT + limOff, thrE, loadT, firing);
    if (testMute) s = outEx_ = outIn_ = outMech_ = tbOutIn_ = tbOutEx_ = 0;
    if (testTurboOnly) { s = tbOutIn_ + tbOutEx_; outEx_ = tbOutEx_; outIn_ = tbOutIn_; outMech_ = 0; }
    {
      double* L = idleLp_;
      L[0] += (s - tbOutIn_ - tbOutEx_ - L[0]) * idleLpA_;
      L[1] += (outEx_ - tbOutEx_ - L[1]) * idleLpA_;
      L[2] += (outIn_ - tbOutIn_ - L[2]) * idleLpA_;
      L[3] += (outMech_ - L[3]) * idleLpA_;
      if (gI > 1.0001) {
        s += (gI - 1) * L[0];
        outEx_ += (gI - 1) * L[1];
        outIn_ += (gI - 1) * L[2];
        outMech_ += (gI - 1) * L[3];
      }
    }
    const double o = soft(dcb(s, dcX, dcY) * 0.75);
    intLp += (o - intLp) * (1 - intr * 0.75);
    double bIn = 0;
    const double bAll = blastSample(&bIn);
    // pops: added after the engine's saturation (no clipping), a little muffled inside
    blLp += (bAll * 1.2 - blLp) * (1 - intr * 0.4);
    // a pop briefly crushes the rest (as to the ear or a microphone): it goes through without saturating
    const double ab = std::fabs(blLp);
    blEnv = ab > blEnv ? ab : blEnv * 0.9995;
    const double duck = 1 - std::min(0.6, 1.1 * blEnv);
    const double gs = gOn ? gb->sample(fireEv, rnd) : 0;
    if (O.mono) {
      double v = intLp * (O.blast ? 1 : duck) + (O.blast ? 0 : blLp) + gs * gMix;
      if (v > 0.95 || v < -0.95) v = jsSign(v) * (0.95 + 0.05 * std::tanh((std::fabs(v) - 0.95) / 0.05));
      O.mono[i] = float(v);
      if (O.blast) O.blast[i] = float(blLp);
    }
    if (split) {
      if (O.ex) O.ex[i] = float(soft(dcb(outEx_, dcEx_[0], dcEx_[1]) * 0.75));
      if (O.in) O.in[i] = float(soft(dcb(outIn_, dcIn_[0], dcIn_[1]) * 0.75));
      if (O.mech) O.mech[i] = float(dcb(outMech_, dcMe_[0], dcMe_[1]) * 0.75 + gs * 0.55);
      if (O.blastEx) O.blastEx[i] = float((bAll - bIn) * 1.2);
      if (O.blastIn) O.blastIn[i] = float(bIn * 1.2);
    }
  }
}

}  // namespace grw
