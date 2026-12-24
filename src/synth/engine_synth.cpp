// Port of public/engine-worklet.js. The detailed physical explanations are in the JavaScript version; here we
// keep the same structure (Pipe, Junction, TwoPort, OpenEnd, Gearbox, EngineProcessor) and the same constants.
#include "grw/engine_synth.h"

#include <algorithm>
#include <cmath>
#include <array>
#include <string>
#include <mutex>
#include <map>
#include <deque>

#include "grw/cylinders.h"
#include "grw/dsp.h"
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
  // the two waves' rings, as short as the pipe allows at the coldest gas: every pipe of an engine then fits the L1 cache
  int N = 64, MASK = 63;
  std::vector<float> ring;  // both waves side by side (back, forward), the first three pairs repeated at the end
  int i = 0;
  double d = 4, k, g, sr;
  int di = 5;      // the delay, split: the older sample's age and the newer one's share (set with the temperature)
  double fr = 0;
  // the delay's fraction is read through four samples (Lagrange): through two, every pipe of the chain shaved the highs
  // a little, and ten of them in a row gave every engine the same dull top
  alignas(16) float c01[4] = {}, c23[4] = {};
  double lp[2] = {}, aA = 0, aB = 0, oA = 0, oB = 0;  // (aA, aB side by side)
  double leak = 0;  // RenewedEngine: the share of the highs a straight-through silencer's core lets by, past its wool
  // the gas is full of eddies: they hurry or hold back each stretch of the wave a little (see EngineSynth::eddies)
  const double* eddy = nullptr;
  double eddyK = 0;  // samples (rms)
  double steep = 0, dc = 0;  // RenewedEngine: finite-amplitude waves (exhaust only), relative speed-up per unit of pressure
  Pipe(double len_, double area_, double tempK_, double lossHz, double lossG, double sr_)
      : len(len_), area(area_), tempK(tempK_), k(1 - std::exp((-2 * PI * lossHz) / sr_)), g(lossG), sr(sr_) {
    const double dMax = len / (331 * std::sqrt(220.0 / 273)) * sr + 20;  // (-53 C)
    while (N < dMax && N < 4096) N *= 2;
    MASK = N - 1;
    ring.assign(size_t(N + 3) * 2, 0.f);
    setDelay(331 * std::sqrt(tempK / 273));
  }
  void setDelay(double c) {
    d = std::max(2.0, std::min(double(N - 16), (len / c) * sr));
    di = int(d) + 1;
    fr = di - d;
    float w[4];
    weights(fr, w);
    c01[0] = c01[1] = w[0]; c01[2] = c01[3] = w[1];
    c23[0] = c23[1] = w[2]; c23[2] = c23[3] = w[3];
  }
  // four points, the read point between the second and the third (f = 0: on the second)
  static void weights(double f, float* w) {
    const double a = f + 1, b = f - 1, c = f - 2;
    w[0] = float(-f * b * c / 6);
    w[1] = float(a * b * c / 2);
    w[2] = float(-a * f * c / 2);
    w[3] = float(a * f * b / 6);
  }
  // gas temperature (K): speed of sound, and admittance A/(ρc) ∝ A·√T (hot gas is less dense: at the boundary
  // between hot and cooled gas, part of the wave is reflected)
  void setTempK(double T) {
    setDelay(331 * std::sqrt(T / 273));
    yT = std::sqrt(T / 900);
  }
  // an exhaust pulse is no small sound wave: its crest runs in hotter, already moving gas, faster than its foot
  // (c + u: +0.86 p/p0), so its front steepens along the pipe, up to a shock. That is where the highs of a loud
  // exhaust come from: the valve's own puff has little above ~1.5 kHz
  // (around the mean: the steady part is the mean flow, already in the tuned lengths)
  double readSteep(double v0) {
    dc += (v0 - dc) * 5e-4;
    v0 -= dc;
    double sh = steep * v0 * d;
    sh = 12 * sh / (12 + std::fabs(sh));  // (a shock front is a few samples wide: past that it no longer folds)
    if (eddy) sh += eddyK * *eddy;
    const double ds = std::max(2.0, d - sh);
    const int q = int(ds) + 1;
    const float* r = &ring[size_t((i - q - 1) & MASK) * 2 + 1];
    float w[4];
    weights(q - ds, w);
    return r[0] * w[0] + r[2] * w[1] + r[4] * w[2] + r[6] * w[3];
  }
  void arrive() {
    const float* q = &ring[size_t((i - di - 1) & MASK) * 2];
    const __m128 r = _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(q), _mm_load_ps(c01)), _mm_mul_ps(_mm_loadu_ps(q + 4), _mm_load_ps(c23)));
    __m128d x = _mm_cvtps_pd(_mm_add_ps(r, _mm_movehl_ps(r, r)));
    if (steep > 0) x = _mm_unpacklo_pd(x, _mm_set_sd(readSteep(_mm_cvtsd_f64(_mm_unpackhi_pd(x, x)))));
    __m128d l = _mm_loadu_pd(lp);
    l = _mm_add_pd(l, _mm_mul_pd(_mm_sub_pd(x, l), _mm_set1_pd(k)));
    _mm_storeu_pd(lp, l);
    if (leak > 0) l = _mm_add_pd(l, _mm_mul_pd(_mm_sub_pd(x, l), _mm_set1_pd(leak)));
    _mm_storeu_pd(&aA, _mm_mul_pd(l, _mm_set1_pd(g)));
  }
  void commit() {
    float* r = &ring[size_t(i) * 2];
    r[0] = float(oB);
    r[1] = float(oA);
    if (i < 3) { ring[size_t(N + i) * 2] = r[0]; ring[size_t(N + i) * 2 + 1] = r[1]; }
    i = (i + 1) & MASK;
  }
};

using End = std::pair<Pipe*, int>;

struct Junction {
  // one pipe's end here: where its wave arrives, where the wave sent back goes, its weight (2 Y / sum of Y)
  struct Port { const double* in; double* out; double w; };
  std::vector<End> ends;
  std::vector<double> yMul;
  std::vector<Port> ports;
  double ext = 0, p = 0;
  explicit Junction(std::vector<End> e) : ends(std::move(e)), yMul(ends.size(), 1.0) {
    for (auto& [pipe, end] : ends) ports.push_back({end == 0 ? &pipe->aA : &pipe->aB, end == 0 ? &pipe->oA : &pipe->oB, 0});
    weigh();
  }
  /** the admittances' weights: to call when a temperature or yMul changes */
  void weigh() {
    double y = 0;
    for (size_t j = 0; j < ends.size(); j++) y += ports[j].w = ends[j].first->area * ends[j].first->yT * yMul[j];
    for (Port& q : ports) q.w *= 2 / y;
  }
  void scatter() {
    double s = ext;
    for (const Port& q : ports) s += q.w * *q.in;
    p = s;
    for (const Port& q : ports) *q.out = s - *q.in;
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

// a tuning line's ceiling at the output, over the stock one (+1.9 dB: what the mix still takes without its limiter)
/** the render lifts the intake outside, for the older network: undone, the bench's mix is already as it should be */
double pipeIntakeLift(double throttle) { return 2.5 + 1.5 * std::min(1.0, std::max(0.0, throttle) / 0.5); }
constexpr double kPipeStock = -10, kPipeTuned = -5, kPipeIdle = 20, kPipeTop = 1.85;  // the pipes' level at full gas (dB, above 300 Hz)
constexpr double kTunedTop = 1.25;

struct OpenEnd {
  Pipe* pipe;
  double k, kr, kh;
  double lp = 0, prevU = 0, out = 0, jet = 0, hpX = 0, hpY = 0, jl = 0, gain = 1, ms = 1e-6;
  double loss = 0;  // RenewedEngine: a strong wave tears vortices off the tip's edge: it comes back weaker
  OpenEnd(Pipe* p, double fc, double radHz, double sr)
      : pipe(p), k(1 - std::exp((-2 * PI * fc) / sr)), kr(1 - std::exp((-2 * PI * radHz) / sr)), kh(1 - std::exp((-2 * PI * 7000) / sr)) {}
  void scatter(double nz) {  // nz: white noise, -1..1
    const double a = pipe->aB;
    lp += (a - lp) * k;
    const double r = -0.96 * lp / (1 + loss * std::fabs(lp));
    pipe->oB = r;
    const double u = a - r;
    out += (u - prevU - out) * kr;
    prevU = u;
    const double hp = nz - hpX + 0.9 * hpY;
    hpX = nz;
    hpY = hp;
    jl += (hp - jl) * kh;
    // the jet's noise breathes with the pulses that ride on the mean flow (its level: see jetLvl_)
    ms += (u * u - ms) * 2e-4;
    const double v = std::max(0.0, std::min(3.0, 1 + 0.6 * u / std::sqrt(ms + 1e-9)));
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
    const double amIn = sin1(frac(phIn)), amOut = sin1(frac(phOut));
    for (size_t j = 0; j <= meshes.size(); j++) {
      Mesh& m = j < meshes.size() ? meshes[j] : fd;
      auto& a = m.a;
      auto& t = m.t;
      for (int q = 0; q < 4; q++) a[q] += (t[q] - a[q]) * 0.004;
      if (a[0] < 1e-6 && t[0] == 0) continue;
      const double f = (j < meshes.size() ? nIn * m.e : nOut * zPin) * fm;
      m.ph += f / SR; if (m.ph > 1) m.ph -= 1;
      const double s1 = sin1(frac(m.ph));
      double v = a[0] * s1;
      if (a[1] > 1e-7) {
        const double c2 = 2 * sin1(frac(m.ph + 0.25));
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
      y += md.a * sin1(frac(md.ph));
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
  std::string dual;  // RenewedEngine: two banks, two whole lines: "true", or joined by an "h" or "x" pipe (else one line)
  struct { int n = 1; double len = 0.2, d = 45; } tips;
  struct {
    double runner[2] = {0.32, 38};
    bool itb = false;
    double tb = 60, plenum[2] = {0.3, 80}, duct[2] = {0.5, 65}, airbox[2] = {0.3, 160}, snorkel[2] = {0.3, 60};
    bool cone = false;  // RenewedEngine: an open cone filter in the bay instead of the closed airbox and its snorkel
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
  std::vector<Pipe*> closed;  // RenewedEngine: side branches shut at their far end (a silencer's tuning tubes)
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
  // a gear train drives the camshaft of big diesels (and of some race engines) where others have a chain or a belt
  gearK_ = 0.014 * p["acoustics"]["gearDrive"].number(0);
  gearTeeth_ = 38 + 14 * (sp.idleRpm > 700 ? 1 : 0);
  // no two models of car share a pulley, a tappet clearance or a fan: small differences of each one's own, always the
  // same for a given car
  {
    uint32_t h = 2166136261u;
    for (char c : sp.id) h = (h ^ uint8_t(c)) * 16777619u;
    for (double& o : own_) { h ^= h << 13; h ^= h >> 17; h ^= h << 5; o = (h >> 8) / 16777216.0; }
  }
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
  // (a stock rotary lopes a little at idle, a bridge port one wholly)
  lopeK = diesel ? 0 : std::max(0.0, std::min(1.0, t["lope"].number(rotary && !drawnPuffs ? (brap ? 1 : 0.15) : 0)));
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
    G.exCam[0] = G.exCam[1] = 393; G.inCam[0] = G.inCam[1] = sp.bridgePort ? 400 : 288;  // (a bridge port breathes in long before the exhaust shuts)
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
    G.dual = A["dual"].string();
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
      in.cone = (*I)["filter"].string() == "cone";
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
    // a factory setting, 0..1: a carburettor jetted for clean running misses and drips less
    afFactory = std::max(0.0, std::min(1.0, num("factory", 0)));
    afAtom *= 1 - afFactory;
    afFilm *= 1 - 0.6 * afFactory;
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
  // every cylinder its own strength (RenewedEngine): one carburettor shares its mixture badly between them, a
  // single-point injection a little better, one injector each evens them out. The differences are what puts half
  // orders between the firing ones (the burble of an old engine), and each burn differs from the last likewise
  {
    const json::Value* AF = p.find("afterfire");
    const std::string fs = AF ? (*AF)["fuel"].string() : "";
    const double sp1 = fs == "carb" ? 0.1 : fs == "spi" ? 0.075 : fs == "race" ? 0.05 : diesel ? 0.05 : 0.04;
    burnCov_ = fs == "carb" ? 0.045 : fs == "spi" ? 0.035 : 0.022;
    for (int i = 0; i < (rotary ? 2 : cyl); i++) cylK.push_back(1 + sp1 * std::max(-1.8, std::min(1.8, gauss())));
  }
  // RenewedEngine: every engine runs on simulated cylinders (cylinders.h): valves, a rotary's faces, a two-stroke's ports
  cylOn_ = !drawnPuffs;
  pipesOn_ = cylOn_ && !oldSound && !rotary && !twoStroke && !diesel;  // (a diesel keeps the older network's clatter)
  pipeLpA_ = 1 - std::pow(1 - 0.16, 48000 / SR);
  if (cylOn_) {
    CylinderSpec cs;
    const std::string fs = p.find("afterfire") ? (*p.find("afterfire"))["fuel"].string() : "";
    const Geom& G = *geom;
    if (G.bore > 0 && G.stroke > 0) { cs.bore = G.bore / 1000; cs.stroke = G.stroke / 1000; }
    cs.diesel = diesel;
    cs.valves = std::max(2, std::min(5, int(A["valves"].number(fs == "carb" ? 2 : 4))));
    cs.cr = std::max(6.0, std::min(24.0, A["compression"].number(diesel ? 18 : turbo ? 8.8 : fs == "carb" ? 9 : 10.2)));
    cs.rod = std::max(2.6, std::min(5.0, A["rodRatio"].number(3.3)));
    cs.lobeSep = std::max(98.0, std::min(120.0, A["lobeSeparation"].number(110)));
    for (int i = 0; i < 2; i++) { cs.exCam[i] = G.exCam[i]; cs.inCam[i] = G.inCam[i]; }
    pipeCr_ = cs.cr;
    pipeLobe_ = cs.lobeSep;
    pipeValves_ = cs.valves;
    const int nCh = rotary ? 6 : cyl;  // (two rotors of three faces)
    if (rotary) {
      cs.kind = CylinderKind::Rotary;
      cs.chamber = vcyl;
      cs.bore = 0.086;
      // the faces fire in turn, one rotor then the other, half a turn apart, over three turns of the shaft
      for (int i = 0; i < nCh; i++) cs.at.push_back(std::fmod((i * 180 + 60) / 1080.0, 1.0));
    } else if (twoStroke) {
      cs.kind = CylinderKind::TwoStroke;
      cs.cr = std::max(8.0, std::min(18.0, A["compression"].number(12)));
      cs.caseCr = std::max(1.2, std::min(1.6, A["caseCompression"].number(1.4)));
      cs.inArea = kPi / 4 * std::pow(G.intake.runner[1] / 1000, 2);
      double top = 0;
      for (const auto& q : sp.torqueCurve) top = std::max(top, q[1]);
      for (const auto& q : sp.torqueCurve) pull_.push_back({q[0], q[1] / std::max(1e-6, top)});
    }
    // the event "k" of the cycle is this cylinder's spark (60 degrees before its top dead centre)
    for (int i = 0; i < cyl && !rotary; i++) {
      const double ev = fireAt.empty() ? double(i) / cyl : fireAt[size_t(i)];
      cs.at.push_back(std::fmod(ev + 60.0 / (twoStroke ? 360 : 720), 1.0));
    }
    cyls_.init(cs, SR);
    exP_.assign(size_t(rotary ? 2 : cyl), {});
    inP_.assign(size_t(rotary ? 2 : cyl), {});
    charge_.assign(size_t(nCh), {});
    exA_ = kPi / 4 * std::pow(G.manifold.primary[1] / 1000, 2);
    inA_ = kPi / 4 * std::pow(G.intake.runner[1] / 1000, 2);
    inertia_ = std::max(0.01, p["engineInertia"].number(0.15));
    // the block: its panels and the bonnet pass ~1 to 3 kHz best (lower on a big engine); in the bore, a diesel's knock
    // rings at the chamber's first mode (1.84 c / pi B)
    if (diesel) blockK_ *= 3;  // (its block is built around that hammering, and rings with it)
    const double sz = std::sqrt(0.086 / cs.bore) * (0.85 + 0.3 * own_[1]);
    blockF_[0].set(1050 * sz, 1.6, SR);
    blockF_[1].set(2300 * sz, 2.2, SR);
    ringF_.set(std::min(9000.0, 0.586 * 880 / cs.bore), 9, SR);
    slapF_.set((rotary ? 2700 : 1500) * sz, 2.5, SR);
    slapK_ = rotary ? 0.007 : twoStroke ? 0.02 : 0.012;  // (apex seals chattering on the housing; a two-stroke's loose piston)
  }
  const bool cylinders = cylOn_;
  cylOn_ = false;
  reset();

  // level calibration: full throttle at 3000, 4500 and 6000 rpm
  // the warm engine is worked out once (minutes of driving), then put back for each measure
  std::array<double, 5> warmT{};
  std::vector<std::pair<double, double>> warmC, warmA;
  auto warm = [&]() {
    if (warmC.empty()) {
      setWarm(1);
      warmT = {tBlock, tCool, tOil, tIat, egtK};
      for (auto& c : tcells) warmC.push_back({c.Tw, c.Tg});
      for (auto& c : cells) warmA.push_back({c.Tw, c.T});
      return;
    }
    tBlock = warmT[0]; tCool = warmT[1]; tOil = warmT[2]; tIat = warmT[3]; egtK = warmT[4];
    for (size_t i = 0; i < tcells.size() && i < warmC.size(); i++) { tcells[i].Tw = warmC[i].first; tcells[i].Tg = warmC[i].second; }
    for (size_t i = 0; i < cells.size() && i < warmA.size(); i++) { cells[i].Tw = warmA[i].first; cells[i].T = warmA[i].second; }
  };
  // (measured once per model of car: the next ones start at once)
  static std::mutex calMx;
  static std::map<std::string, std::array<double, 5>> calDone;
  const std::string calKey = sp.id + (cylinders ? "|c" : "|d") + std::to_string(int(SR));
  bool known = false;
  if (!sp.id.empty()) {
    std::lock_guard<std::mutex> lock(calMx);
    if (auto it = calDone.find(calKey); it != calDone.end()) {
      known = true;
      if (pipesOn_) pipeOut_ = it->second[0];
      else norm = it->second[0];
      idleFixDb_ = it->second[1];
      idleAir_ = it->second[2];
      ovrRef_ = it->second[3];
      exTrim_ = it->second[4];
      cylOn_ = cylinders;
    }
  }
  // the ear's measure of the engine at these revs and throttle (without the deepest rumble)
  std::vector<float> outAbs;  // the exhaust's output in the last measures
  double hold = 1e9;          // what the output holds: beyond, nothing is heard
  auto level = [&](double r, double th, double secs) {
    reset();
    warm();
    for (double t = 0; t < 20; t += 0.1) thermStep(0.1, r, th, turbo && th > 0 ? 0.8 : 0, 30, 0, 0, 1);
    thermApply();
    rpm = r; thr = load = thrS = loadS = th; map = th > 0 || diesel ? 1 : idleMapK > 0 ? idleMapK : 0.4;
    if (cylOn_ && !pipes_) setCylGas();
    if (turbo && th > 0) { wt = 0.95; boost = 0.8; tb_.setEngine(r, 1, tb_.tDesign(), 1); tb_.settle(1.5); }
    const int N = int(SR * std::max(secs, 264 / r));  // (at least two cycles: the second half is measured)
    double lp = 0, sum = 0;
    const double kl = 1 - std::exp(-2 * kPi * ovrHz_ / SR);
    for (int i = 0; i < N; i++) {
      engineSample(r, th, th, true);
      const double x = std::max(-hold, std::min(hold, lastPhys));
      lp += (x - lp) * kl;
      if (i > N / 2) {
        sum += (x - lp) * (x - lp);
        outAbs.push_back(float(0.75 * std::fabs(outEx_)));
      }
    }
    return sum / (N - N / 2);
  };
  auto pullLevel = [&]() { return level(redline * 0.55, 1, 0.07) + level(redline * 0.72, 1, 0.07) + level(redline * 0.9, 1, 0.07); };
  if (pipesOn_) {  // (its level is set at the end, on the line it really has)
    cylOn_ = true;
    norm = 1;
    known = true;
  }
  if (!known) {
    norm = 1;
    double e = 0;
    int m = 0;
    for (double r : {3000.0, 4500.0, 6000.0}) {
      reset();
      // line at the temperature of a sustained pull at this rpm
      warm();
      for (double t = 0; t < 20; t += 0.1) thermStep(0.1, r, 1, turbo ? 0.8 : 0, 30, 0, 0, 1);
      thermApply();
      const int N = int(jsRound(SR * 0.15));
      rpm = r; thr = 1; load = 1; map = 1;
      if (turbo) { wt = 0.95; boost = 0.8; tb_.setEngine(r, 1, tb_.tDesign(), 1); tb_.settle(1.5); }
      for (int i = 0; i < N; i++) {
        engineSample(r, 1, 1, true);
        if (i > N / 3) { e += lastPhys * lastPhys; m++; }
      }
    }
    double rms = std::sqrt(e / m);
    if (!(rms > 0)) rms = 1;
    norm = 0.32 / rms;
    // the catalog's levels (gainScale, idleGain) were set by ear on the drawn puffs: the cylinders play each car as loud,
    // in its own rev range and at idle. The ear's measure: without the deepest rumble
    if (cylinders) {
      double pull[2], idl[2];
      for (int c = 0; c < 2; c++) {
        cylOn_ = c == 1;
        pull[c] = pullLevel();
        idl[c] = level(idle, 0, (c ? 0.8 : 0.5) * (brap ? 2 : 1));  // (the cylinders' idle air settles first)
      }
      if (pull[0] > 0 && pull[1] > 0 && idl[0] > 0 && idl[1] > 0) {
        norm *= std::sqrt(pull[0] / pull[1]);
        idleFixDb_ = std::max(-8.0, std::min(14.0, 10 * std::log10((idl[0] / pull[0]) / (idl[1] / pull[1])) - 2.5));
        ovrRef_ = pull[1] / 3;
      }
      reset();
    }
    if (!sp.id.empty()) {
      std::lock_guard<std::mutex> lock(calMx);
      calDone[calKey] = {norm, idleFixDb_, idleAir_, ovrRef_, exTrim_};
    }
  }
  calibrated_ = true;  // (the jet is left out of the calibration)
  // the calibration plays every engine as loud; a real street does not: the power it makes, and what stands between it
  // and the tip (a silencer's worth ~2 dB on the ear next to a whole car's noise)
  {
    double nm = 0, quiet = 0;
    for (const auto& q : sp.torqueCurve) nm = std::max(nm, q[1]);
    for (const auto& e : geom->line) quiet += e.k == "cat" ? 0.4 : e.k == "res" ? 0.7 : e.k == "muffler" ? (e.type == "straight" ? 0.8 : e.type == "turbo" ? 1.2 : 1.6) : 0;
    const double kW = nm * redline / 9549;
    // (the calibration ran on the stock line: a well hushed one, all lows, was turned up for it. Only its tuned line hears it)
    const bool hushed = quiet > 2.2, tuned = A.isObject() && A.find("tunedLine");
    loudDb_ = nm > 0 ? std::max(-4.5, std::min(3.0, 1.5 * std::log2(kW / 150) - (hushed && tuned ? 3.5 : 1.3) * (quiet - 2.2))) : 0;
    if (hushed && !tuned) loudDb_ += 2;
    tone.gain *= std::pow(10, loudDb_ / 20);
  }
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
      geom->intake.cone = true;  // whoever fits a tuning exhaust fits a cone filter with it
      geom->line.clear();
      for (auto& e : L->arr) geom->line.push_back({e["k"].string(), e["len"].number(), e["d"].number(), e["type"].string()});
    }
    if (const json::Value* T = A.find("tunedTips"))
      geom->tips = {int((*T)["n"].number(1)), (*T)["len"].number(0.2), (*T)["d"].number(45)};
    // the engine braking is set against the pull (ovrRef_): the tuned line's own, or it would stay as quiet as stock.
    // Measured higher up: a big V8's is mostly rumble there, which the ear hears less than the level says
    if (A.find("tunedLine")) { ovrHz_ = 900; satTop_ = kTunedTop; }
    if (!known && ovrRef_ > 0 && A.find("tunedLine")) {
      warmC.clear();
      warmA.clear();
      reset();
      // a freer line comes out louder, up to what the output holds: only the short cracks of the waves may touch its
      // ceiling (6 % of the time), or the body of the sound is squashed into a buzz
      outAbs.clear();
      pullLevel();
      const size_t q = size_t(0.94 * outAbs.size());
      std::nth_element(outAbs.begin(), outAbs.begin() + q, outAbs.end());
      exTrim_ = std::min(1.25, 0.6 * kTunedTop / std::max(1e-3, double(outAbs[q])));
      // the pull as heard, its cracks held by the ceiling
      hold = 0.95 * kTunedTop / (0.75 * norm * tone.gain);
      ovrRef_ = pullLevel() / 3;
      if (!sp.id.empty()) {
        std::lock_guard<std::mutex> lock(calMx);
        calDone[calKey][3] = ovrRef_;
        calDone[calKey][4] = exTrim_;
      }
    }
  }
  // the bench's compressor plays every engine at much the same level: the car's own loudness (its power, its silencers,
  // a tuning line) is put back here
  if (pipesOn_ && pipeOut_ == 1) {
    const bool tuned = A.isObject() && A.find("tunedLine");
    warmC.clear();
    warmA.clear();
    double e = 0;
    std::vector<float> peaks;
    pipePeaks_ = &peaks;
    for (double q : {0.55, 0.72, 0.9}) e += level(redline * q, 1, 0.24);
    pipePeaks_ = nullptr;
    const double dB = tuned ? kPipeTuned + 0.5 * loudDb_ : kPipeStock + 0.6 * loudDb_;
    ovrRef_ = e / 3;
    // a small engine behind big silencers all but vanishes at idle: brought to a fixed step under its own pull
    idleFixDb_ = std::max(0.0, std::min(14.0, 10 * std::log10(ovrRef_ / std::max(1e-12, level(idle, 0, 0.5))) - kPipeIdle));
    pipeOut_ = std::pow(10, dB / 20) / std::sqrt(std::max(1e-9, e / 3));
    // up to what the output holds: a booming engine is nearly all lows, its level says little of the room it takes
    if (!peaks.empty()) {
      const size_t q = size_t(0.97 * peaks.size());
      std::nth_element(peaks.begin(), peaks.begin() + q, peaks.end());
      pipeOut_ = std::min(pipeOut_, kPipeTop / std::max(1e-3, double(peaks[q])));
    }
    if (!sp.id.empty()) {
      std::lock_guard<std::mutex> lock(calMx);
      calDone[calKey] = {pipeOut_, idleFixDb_, 0, ovrRef_, 1};
    }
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

// eight slow noises (the size of the eddies: ~0.2 U / D), new every 8 samples and slid between
void EngineSynth::eddies() {
  if (eddyT_-- <= 0) {
    eddyT_ = 7;
    const double a = 1 - std::exp(-2 * kPi * eddyHz_ * 8 / SR), q = 2 - a;
    const double k = 1 / std::sqrt(a * (2 - 2 * a + a * a) / (q * q * q) / 3);
    for (int i = 0; i < 8; i++) {
      eddyA_[i] += (rand() - eddyA_[i]) * a;
      eddyB_[i] += (eddyA_[i] - eddyB_[i]) * a;
      eddyD_[i] = (std::max(-2.5, std::min(2.5, eddyB_[i] * k)) - eddy_[i]) / 8;
    }
  }
  for (int i = 0; i < 8; i++) eddy_[i] += eddyD_[i];
}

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

bool EngineSynth::afEvent(bool sparkOK, double thrT, AfCharge& ch) {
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
    double pm = (0.25 * sstep(0.18, 0.45, dil) + sstep(1.45, 2.1, lam)) * (overrun ? 1 - afFactory : 1) + 0.8 * sstep(0.75, 0.55, lam) + atom;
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
  ch = {uf, uo, Tin, late, air + (als ? 0.35 * air + 0.15 : 0), burn};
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

// the exhaust valve opens: what the charge left (unburnt fuel, oxygen, hot gas, a flame still burning) enters the line
void EngineSynth::afRelease(const AfCharge& ch) {
  if (ch.n <= 0) return;
  AfCell& c = cells[0];
  if (ch.burn && ch.late > 0.2 && mrand() < ch.late) c.ig = std::max(c.ig, 0.002 + 0.004 * ch.late);
  const double air = std::max(0.04, map + 0.8 * boost);
  const double r = std::min(1.0, air * ch.T / 300 / afCellCap0);
  c.T = (c.T + r * ch.T) / (1 + r);
  c.f += ch.f;
  c.o += ch.o;
  c.n += ch.n;
}

void EngineSynth::afBang(Junction* j, double energy, double rise, double gainK, int zone, double x) {
  (void)j; (void)rise;
  // a pocket that burns at once holds at most about a cylinder's charge: more fuel than that is spread along the
  // line and burns as several smaller pops or a flame, not one gunshot
  energy = std::min(energy, 1.2);
  const double amp = 0.9 * std::tanh(0.55 * afScale * std::pow(energy, 0.6) * gainK / 0.9);
  if (amp < 0.03) return;
  double blockX = 0;
  for (const AfElem& el : afElems) if (el.k == 1 || el.k == 3) blockX = std::max(blockX, el.x1);
  if (popLegacy || zone == 5) spawnBlast(amp, energy, zone, x, -mrand() * 32);
  else spawnPop(energy, zone, x);
  if (amp > 0.3 && zone != 0 && zone != 2) pops_++;
  telBangs_++;
  // a bang inside a muffler or a catalytic converter stays in it; at the tip, or past the last one, it spits a flame
  {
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
    const double p = popW + kPopRing - D;  // (> 0)
    const int i = int(p);
    const double u = p - i;
    return r[size_t(i & m)] * (1 - u) + r[size_t((i + 1) & m)] * u;
  };
  auto put = [&](std::vector<float>& r, double off, double v) {
    const double p = popW + kPopRing - off;
    const int i = int(p);
    const double u = p - i;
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
  phase = 0; rpm = 900; thr = 0; load = 0; thrS = 0; loadS = 0; sampleCount = 0;
  if (pipesOn_) {
    if (!pipes_) pipes_ = std::make_unique<PipeEngine>();
    pipes_->init(pipeSpec(), SR, seed_);
    pipeLp_ = 0;
  }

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
    // (a plain pipe's wall takes ~1 dB a metre off 10 kHz in a 50 mm bore, about twice that with the flow's turbulence:
    // a loss that grows slowly with the frequency, not a low-pass, or a chain of pipes would swallow every high)
    auto pp = std::make_unique<Pipe>(len, AREA(d), tempAt(x + len / 2), fc >= 0 ? fc : 4500, gg, SR);
    if (fc < 0) pp->leak = std::pow(10, -0.11 * len * 50 / d);
    pp->dmm = d;
    pp->xm = x + len / 2;
    segs.push_back({x, x + len, d, segDOut > 0 ? segDOut : d, double(segKind)});
    Pipe* r = pp.get();
    pp->steep = testSteep;
    pp->eddy = &eddy_[X.pipes.size() % 8];
    X.pipes.push_back(std::move(pp));
    return r;
  };
  auto J = [&](std::vector<End> ends) {
    X.junctions.push_back(std::make_unique<Junction>(std::move(ends)));
    return X.junctions.back().get();
  };
  std::vector<End> pend;
  bool main = true;  // (the first of two lines: the one the afterfire's places refer to)
  auto add = [&](Pipe* pp) {
    std::vector<End> e = pend;
    e.push_back({pp, 0});
    Junction* j = J(e);
    pend = {{pp, 1}};
    if (main) X.lineJ.push_back({x, j});
    x += pp->len;
    return j;
  };
  std::vector<Pipe*> prim;
  for (int i = 0; i < nPorts; i++) {
    const int cylIdx = (i < int(G.firing.size()) && G.firing[i] ? G.firing[i] : i + 1) - 1;
    const double len = !M.primaryLens.empty() ? M.primaryLens[cylIdx] : M.primary[0] * (1 + 0.015 * (((i * 7) % 5) - 2));
    prim.push_back(P(len, M.primary[1], -1, 0.997));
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
  } else if (M.layout == "chambers") {
    // RenewedEngine, a two-stroke's expansion chambers, one per cylinder: the header opens into a cone that sucks the
    // cylinder clean, then the back cone sends a wave home that pushes the lost charge back in before the port shuts, if
    // the revs suit its length; only a narrow stinger lets the gas out (secondary: belly, dump: stinger)
    std::vector<End> np;
    const double d0 = M.primary[1], D1 = M.secondary[1], lb = M.secondary[0], xs = x;
    for (int i = 0; i < nPorts; i++) {
      x = xs;
      End last{prim[size_t(i)], 1};
      auto next = [&](double len, double d) {
        Pipe* q = P(len * (1 + 0.012 * (((i * 5) % 4) - 1.5)), d, -1, 0.995);
        J({last, {q, 0}});
        last = {q, 1};
        x += len;
      };
      const double g = D1 / d0;
      next(lb * 0.55, d0 * std::pow(g, 0.35));
      next(lb * 0.55, d0 * std::pow(g, 0.72));
      next(lb * 0.7, D1);
      next(lb * 0.35, D1 * 0.74);
      next(lb * 0.35, D1 * 0.46);
      next(M.dump[0], M.dump[1]);
      np.push_back(last);
    }
    pend = np;
  } else if (M.layout == "3-1x2") {
    std::vector<End> np;
    for (int b = 0; b < 2; b++) {
      // (one bank's pipe has the engine to go round before it meets the other's: cross)
      Pipe* o = P(M.dump[0] * (b ? 1.05 : 1) + (b && M.hasCross ? M.cross[0] : 0), M.dump[1]);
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
  // a silencer's tuning tube: a side branch shut at its end, which eats the notes whose quarter wave fits it (its length
  // is the car's own: what gives each model's silenced sound its hollow spots)
  auto branch = [&](double len, double d) {
    auto pp = std::make_unique<Pipe>(len, AREA(d), tempAt(x), 9000, 0.985, SR);
    pp->dmm = d;
    pp->xm = x;
    X.closed.push_back(pp.get());
    pend.push_back({pp.get(), 0});
    X.pipes.push_back(std::move(pp));
  };
  std::vector<Pipe*> tipEnds;
  // two banks, two lines, when the car has them: an uneven V8's banks each keep their own broken rhythm to the tip
  const bool two = !G.dual.empty() && pend.size() == 2;
  const std::vector<End> banks = pend;
  const double xStart = x;
  Pipe* cross = nullptr;
  for (int side = 0; side < (two ? 2 : 1); side++) {
    main = side == 0;
    x = xStart;
    curD = lineD;
    if (two) pend = {banks[size_t(side)]};
    const double lk = side ? 1.045 : 1;  // (the two sides never quite match)
    int nMuf = 0;
    for (size_t idx = 0; idx < G.line.size(); idx++) {
      const auto& e = G.line[idx];
      const double x0 = x, dIn = curD, len = e.len * lk;
      Junction* j;
      segKind = e.k == "pipe" ? 1 : e.k == "cat" ? 2 : e.k == "res" ? 3 : 4;
      segDOut = e.k == "pipe" ? 0 : e.d;
      if (e.k == "pipe") { j = add(P(len, e.d)); curD = e.d; }
      else if (e.k == "cat") {
        const double dm = std::sqrt(curD * e.d);
        j = add(P(0.07, (curD + dm) / 2, -1, 0.99));
        add(P(len, dm, 4500, 0.95));
        add(P(0.07, (curD + dm) / 2, -1, 0.99));
      } else if (e.k == "res") {
        // a perforated core in a little wool
        Pipe *a = P(len * 0.5, curD, 1800, 0.96), *b = P(len * 0.5, std::sqrt(curD * e.d) * 0.8, 1600, 0.95);
        a->leak = b->leak = 0.2;
        j = add(a);
        add(b);
      } else if (e.type == "straight") {
        // a perforated core through packed wool: next to no chamber, the wool takes the middle and part of the highs (the
        // longer and the slimmer, the more), the rest beams straight down the core
        const double fc = std::max(900.0, std::min(4000.0, 1700 * std::sqrt((curD / 60) * (0.4 / std::max(0.1, len)))));
        Pipe *a = P(len * 0.55, curD * 1.12, fc, 0.97), *b = P(len * 0.45, curD * 1.06, fc * 1.3, 0.97);
        a->leak = b->leak = 0.42;
        j = add(a);
        add(b);
      } else {
        // chambers: "chambered" (an old car's steel box: big hollow rooms, no wool, it booms), "turbo" (the gas turns
        // twice through small rooms), or a modern maker's (default: rooms, wool and tuning tubes)
        const std::string ty = !e.type.empty() ? e.type : afCarb ? "chambered" : "oem";
        const bool hollow = ty == "chambered", tur = ty == "turbo";
        const double dm = hollow ? std::pow(curD, 0.35) * std::pow(e.d, 0.65) : std::sqrt(curD * e.d);
        const double split = 0.32 + 0.16 * own_[size_t(nMuf)];
        // (a maker fits it to hush the engine: it takes more of the highs than any sport silencer)
        const double fc = hollow ? 2200 : tur ? 1500 : 1050;
        j = add(P(len * split, dm, fc, hollow ? 0.985 : 0.97));
        if (!tur) branch((hollow ? 0.12 : 0.16) + (hollow ? 0.16 : 0.3) * own_[size_t(2 + nMuf)], curD * (hollow ? 0.95 : 0.75));
        add(P(len * 0.22, curD * (tur ? 1.05 : 0.9), 2.5 * fc));
        if (ty == "oem" && nMuf == 0) branch(0.07 + 0.1 * own_[4], curD * 0.7);
        add(P(len * (0.78 - split), dm * (0.9 + 0.2 * own_[5]), fc * 0.9, hollow ? 0.98 : 0.96));
        nMuf = std::min(1, nMuf + 1);
      }
      if (main) {
        if (idx == 0) X.popJ = j;
        if (idx > 0 && e.k != "pipe" && !X.bangJ) X.bangJ = j;
        if (e.k != "pipe") X.zones.push_back({x0, x, e.k == "cat" ? 2.0 : 3.0});
        afElems.push_back({x0, x, e.len, e.d, dIn, e.k == "pipe" ? 0 : e.k == "cat" ? 1 : e.k == "res" ? 2 : 3});
      }
      // the pipe between the two lines: narrow and long (h), or the two pressed together (x)
      if (two && idx == 0 && (G.dual == "h" || G.dual == "x")) {
        if (!cross) {
          const bool h = G.dual == "h";
          auto pp = std::make_unique<Pipe>(h ? 0.45 : 0.05, AREA(curD * (h ? 0.8 : 1.0)), tempAt(x), 16000, 0.99, SR);
          pp->dmm = curD;
          pp->xm = x;
          cross = pp.get();
          X.pipes.push_back(std::move(pp));
          pend.push_back({cross, 0});
        } else pend.push_back({cross, 1});
      }
    }
    segKind = 5;
    segDOut = 0;
    const int nT = two ? std::max(1, G.tips.n / 2) : G.tips.n;
    std::vector<End> e = pend;
    for (int k = 0; k < nT; k++) {
      tipEnds.push_back(P(G.tips.len * (1 + 0.06 * k) * lk, G.tips.d, -1, 0.995));
      e.push_back({tipEnds.back(), 0});
    }
    Junction* tj = J(e);
    if (main) {
      tipJ = tj;
      X.lineJ.push_back({x, tipJ});
      if (X.manJ.empty()) X.manJ.push_back(X.lineJ.front().second);
      X.len = x + G.tips.len;
    }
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
    // (past ka = 1 the tip beams its highs backwards, where the camera is: they fall later than all around the car)
    X.opens.push_back(std::make_unique<OpenEnd>(t, std::min(9000.0, ka1 * 1.4 * tone.bright), std::min(15000.0, 2.2 * ka1 * tone.bright), SR));
    X.opens.back()->gain = AREA(G.tips.d) / double(tipEnds.size());
    if (cylOn_) X.opens.back()->loss = 0.5;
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
  if (I.cone) {
    // the cone: a short straight pipe that breathes right in the bay, nothing between the engine's gulps and the air
    Pipe* mouth = aAdd(Q(0.18, std::max(70.0, I.snorkel[1] * 1.15), 9000, 0.99));
    D.opens.push_back(std::make_unique<OpenEnd>(mouth, 4000, 3200, SR));
  } else {
    aAdd(Q(I.airbox[0], I.airbox[1], 3000, 0.93));
    Pipe* snork = aAdd(Q(I.snorkel[0], I.snorkel[1], 8000, 0.995));
    D.opens.push_back(std::make_unique<OpenEnd>(snork, 1800, 1300, SR));
  }
  if (turbo) tb_.setCone(I.cone);
  D.open = D.opens.back().get();
  intakeJ = D.junctions.empty() ? nullptr : D.junctions.front().get();
  ibangs.clear(); blasts.clear(); blLp = 0; blEnv = 0;

  ports.assign(nPorts, Port{});
  if (cylOn_) {
    cyls_.reset();
    for (auto& c : charge_) c = {};
  }
  face_ = 0;
  crankE_ = crankW_ = crankK_ = 0;
  slap_ = 0;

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
  wt = 0.05; wt2 = 0; boost = 0; wg = 0;
  if (turbo) tb_.reset();
  turboEx_ = 0;
  hissF = {};
  hissF.set(2300 + 2000 * own_[14], 1.2 + own_[15], SR);
  tIatSet_ = 0;
  ctl_ = 0;
  thrASet_ = -1;
  mechPhase = 0;
  fireEv = false; flatLeft = 0; flat = false;
  // (tappets, their covers, the alternator's pulley: another pitch on each model of car)
  tickF = {}; tickF.set((afCarb ? 3300 : 4600) + 3600 * own_[6], 1.6 + 2.4 * own_[7], SR); tick = 0;
  tickK_ = (afCarb ? 1.3 : 0.7) + 0.6 * own_[9];
  altOrder_ = 5.2 + 4.1 * own_[10];
  efanHz_ = (36 + 14 * own_[11]) * int(5 + 4.99 * own_[12]);
  fanPh = 0; fanF = {}; fanF.set(1000, 0.9, SR);
  blowPh = 0; blowF = {}; blowF.set(2600, 1.4, SR);
  efanPh = 0; efanF = {}; efanF.set(800 + 700 * own_[13], 0.7, SR);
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
  // the slow curves (pedal, revs, manifold): every 8 samples (6 kHz), far faster than they move
  const bool ctl = ctl_-- <= 0;
  if (ctl) ctl_ = 7;

  if (hasVtec) {
    const bool want = vtOn ? rpm > vtecRelease && thrT > 0.2 : rpm > vtecEngage && thrT > 0.5;
    if (want != vtOn) { vtOn = want; vtKick = want ? 1 : 0; }
    vt += ((vtOn ? 1 : 0) - vt) * (vtOn ? 0.0016 : 0.0006);
  }

  // closed-throttle vacuum: measured from idle (an F1 car idles at 4500 rpm, not on overrun)
  if (ctl) {
    const double idleMap = idleMapK > 0 ? idleMapK : rotary ? 0.5 : 0.4;
    const double minMap = closedMapK > 0 ? closedMapK : cylOn_ ? 0.25 : 0.2;
    const double closedMap = idleMap - (idleMap - minMap) * std::min(1.0, std::max(0.0, (rpm - std::max(1000.0, idle + 200)) / 3500));
    mapT_ = diesel ? 1 : closedMap + (1 - closedMap) * std::pow(charge, 0.8);
    mapA_ = std::max(400.0, rpm) / (rotary ? 120 : 180) / SR;
  }
  map += (mapT_ - map) * std::min(1.0, mapT_ > map ? 5 * mapA_ : mapA_);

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
  const double cycleHz = (rpm * (1 + 0.035 * idleW * wander + 0.035 * bw * lopeV) * (1 + crankK_)) / (twoStroke ? 60 : 120);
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
    const int evPrev = int(prev * nEv), evNow = int(phase * nEv);
    if (evNow != evPrev) k = evNow % nEv;
  }
  if (k >= 0) {
    fireEv = true;
    face_ = (face_ + 1) % 6;  // (a rotary: the face whose turn it is)
    const int kc = rotary ? face_ : k;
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
    AfCharge left{};
    if (afOn) {
      fires = afEvent(firingOK, thrT, left);
      if (cylOn_) charge_[size_t(kc)] = left;  // (leaves when this cylinder's exhaust valve opens)
      else afRelease(left);
    }
    else {
      fires = firingOK && !evCut;
      if (fires && idleish > 0.3 && mrand() < 0.004) fires = false;
    }
    // a two-stroke at light load does not scavenge well: it fires every other turn, irregularly ("four-stroking")
    // (the simulated one finds it by itself: a cylinder still full of burnt gas does not light)
    if (!cylOn_ && fires && twoStroke && mrand() < 0.45 * std::max(0.0, 1 - charge * 2.2) * (0.4 + 0.6 * idleish)) fires = false;
    const double fuel = diesel ? std::max(cylOn_ ? 0.16 : 0.07, charge) : 1;
    if (pipes_) pipeCharge(kc, fires, idleish, left);
    else if (cylOn_) cylBurn(kc, fires, fuel, idleish, bw, left);
    else {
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
        pEvo *= 1 + gauss() * (burnCov_ + 0.1 * idleish + (rotary ? 0.05 : 0) + 0.05 * coldCool) + 0.22 * vt;
        pEvo *= 1 + (ck - 1) * (0.6 + 0.4 * idleish);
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
  }
  if (phase >= 1) phase -= 1;

  double exhaust = 0, inMix = 0, hiss = 0;
  if (pipes_) pipeStep(cycleHz, firingOK, ctl);
  else {
  // ---- exhaust network
  Net& X = *ex;
  eddies();
  for (auto& pp : X.pipes) pp->arrive();
  Net& D = *ad;
  for (auto& pp : D.pipes) pp->arrive();
  if (cylOn_) cylStep(firingOK);
  else for (size_t i = 0; i < X.valves.size(); i++) {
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
  for (Pipe* c : X.closed) c->oB = 0.95 * c->aB;
  double jet = 0;
  for (auto& o : X.opens) { o->scatter(rand()); exhaust += o->out * o->gain * (cylOn_ ? o->pipe->yT : 1); jet += o->jet * o->gain; }
  lastJet = jet;
  // (jetLvl_ is an absolute level, norm the engine's: a pull's rms is 0.32)
  // (off the gas the pulses that stir the flow are gone: a diesel, which still pumps all its air, hissed like a hose)
  if (calibrated_) exhaust += jet * jetLvl_ * (0.3 + 0.7 * std::min(1.0, 1.5 * charge01())) * testJet / norm;
  exhaust *= exTrim_;
  for (auto& pp : X.pipes) pp->commit();

  // ---- intake network
  if (!cylOn_) for (size_t i = 0; i < D.valves.size(); i++) {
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
  if (ctl) {
    const double thrA = diesel ? 1 : 0.03 + 0.97 * std::pow(thr, 1.4);
    if (std::fabs(thrA - thrASet_) > 1e-5) {
      thrASet_ = thrA;
      for (auto& [j, k] : D.thr) { j->yMul[k] = thrA; j->weigh(); }
    }
    inGain_ = (1 + (intakeK - 1) * std::pow(thr, 2.5)) * (0.1 + 0.2 * T.roar);
    ovrT_ = sstep(0.65, 0.4, map);
    if (cylOn_) setCylGas();
  }
  if (ctl && D.vis) {
    visOpen += ((rpm > G.intake.visRpm && thr > 0.3 ? 1 : 0) - visOpen) * 0.016;
    const double a = G.intake.visArea + (1 - G.intake.visArea) * visOpen;
    for (size_t k = 0; k < D.valves.size(); k++) D.vis->yMul[k] = a;
    D.vis->weigh();
  }
  for (auto& j : D.junctions) j->scatter();
  for (auto& tp : D.twoports) tp->scatter();
  D.open->scatter(rand());
  for (auto& pp : D.pipes) pp->commit();
  const double intake = D.open->out;
  hissF.tick(rand());
  // closed-throttle hiss: the air goes sonic there once the vacuum passes ~0.5 bar; it depends on the
  // throttle and the vacuum, not on the injection (it rises with the pressure drop, not at the cut)
  ovr += (ovrT_ - ovr) * 0.0005;
  hiss = (diesel ? 0 : 1) * hissF.bp * (1 - thr) * std::min(1.0, rpm / 6000) * (0.01 + 0.022 * ovr) * (1 + interior);

  inMix = intake * inGain_ * (1 + 0.6 * vt);
  }
  const double phys = pipes_ ? pipeEx_ + pipeIn_ + pipeMe_ : exhaust + inMix * (1 + 1.5 * interior);
  lastPhys = phys;
  if (probe && !pipes_) { probe->ex2 += exhaust * exhaust * norm * norm; probe->in2 += inMix * inMix * norm * norm; probe->q1 += ex->valves[0]->oA; probe->k++; }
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

  mechPhase += ((rpm / 60) * altOrder_) / SR;
  if (mechPhase > 1) mechPhase -= 1;
  if (!pipes_) s += sin1(mechPhase) * (rotary ? 0.004 : 0.01) * (0.3 + own_[8]) * (rpm / 7000);
  if (!rotary && !twoStroke && !pipes_) {  // a two-stroke has no valves
    // the valves drop on their seats: exactly when this engine's cams let them
    if (cylOn_ ? cyls_.seated != 0 : false) tick = 0.6 + 0.4 * mrand();
    tick *= 0.995;
    tickF.tick(rand() * tick);
    // cold oil: noisier tappets and piston clearances
    s += tickF.bp * tickK_ * (0.008 * (0.3 + rpm / 8000) + 0.002 * idleW) * (diesel ? 0.7 : 1) * (1 + 0.9 * coldOil);
  }
  if (gearK_ > 0) {  // the timing gears, meshing in time with the crank's jerks
    if (ctl) gearF_.set(std::min(7000.0, rpm / 60 * gearTeeth_), 3.5, SR);
    gearF_.tick(rand());
    s += gearF_.bp * gearK_ * (0.25 + rpm / redline) * (1 + std::min(2.0, 60 * std::fabs(crankK_)));
  }
  if (pipes_) {}  // (the block is in the bench's own mix)
  else if (cylOn_) s += blockSample();
  else if (diesel) {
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
    s += (0.5 * sin1(blowPh) + 0.2 * sin1(frac(2 * blowPh)) + 0.08 * sin1(frac(3 * blowPh)) +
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
    s += (0.3 * sin1(fanPh) + 0.12 * sin1(frac(2 * fanPh)) + fanF.bp * 1.4) * lvl;
  }
  // electric radiator fan (thermal switch): blowing and blade frequency, spins up in ~1 s, stops in ~5 s
  efan += ((efanOn ? 1.0 : 0.0) - efan) * (efanOn ? 1 / (1.2 * SR) : 1 / (5 * SR));
  if (efan > 0.002) {
    efanPh += (efanHz_ * efan) / SR;
    if (efanPh > 1) efanPh -= 1;
    efanF.tick(rand());
    s += (0.25 * sin1(efanPh) + 1.2 * efanF.bp) * 0.006 * efan * efan * (1 - 0.3 * interior);
  }
  if (vtKick > 0.003) {
    s += rand() * vtKick * 0.12;
    vtKick *= 0.9986;
  }
  if (pipes_) {
    // from inside, the cabin's walls: the lows and a little of the rest
    const double g = pipeOut_ * (pipeUpS_ += (pipeUp_ - pipeUpS_) * 0.002), x = phys * g;
    pipeLp_ += (x - pipeLp_) * pipeLpA_;
    pipeMono_ = x + (pipeLp_ * 1.25 + x * 0.12 - x) * interior;
    outEx_ = pipeEx_ * g + turboEx_ * T.gain;
    outIn_ = pipeIn_ * g / pipeIntakeLift(thrT) + sIn * T.gain;
    outMech_ = pipeMe_ * g + (s - sIn) * T.gain;
    pipeMain_ = x;
    return x + (s + turboEx_) * T.gain;
  }
  outEx_ = (exhaust * norm + turboEx_) * T.gain;
  outIn_ = (inMix * norm + sIn) * T.gain;
  outMech_ = (s - sIn) * T.gain;
  return (phys * norm + s + turboEx_) * T.gain;
}

// ---------------- the simulated cylinders (cylinders.h)

void EngineSynth::setCylGas() {
  const double gauge = turbo ? std::max(-0.3, calibrated_ ? tb_.boostBar() : tb_.boostTargetBar() * boost) * 1e5 : 0;
  // (the vapour of humid air takes the place of some of it)
  const double man = (101325 + gauge) * std::max(0.05, std::min(1.0, map + idleAir_ * idleOn_)) * dryK_;
  // the port warms the air; the turbine holds the manifold's gas back
  cyls_.setGas(man, tIat + 18, 102000 + 0.8 * std::max(0.0, gauge), std::max(450.0, egtK), exA_, inA_, vt);
}

// this cylinder's spark is near: how its charge will burn
void EngineSynth::cylBurn(int k, bool fires, double fuel, double idleish, double bw, const AfCharge& left) {
  Cylinders::Burn b;
  // (the injectors cut one by one at the end of the overrun's delay: each cylinder fades out at its own moment, so the
  // sound neither hiccups nor falls into a hole)
  double share = fires ? 1 : 0;
  if (!diesel && cutK > 0 && (fires || evCut)) {
    const double turn = std::fmod(k * 0.618 + 0.3, 1.0);
    share = std::max(0.0, std::min(1.0, (1 - cutK) * 1.7 - 0.7 * turn));
  }
  if (share <= 0) { cyls_.setBurn(k, b); return; }
  const double ck = cylK[size_t(k) % cylK.size()], xr = cyls_.residual(k), fill = std::min(1.5, cyls_.filling(k));
  // the idle's air: a wild cam breathes its own exhaust back at a closed throttle, so its idle needs the throttle cracked
  // open further. As on a real engine, it is set for the air the cylinders really get
  idleOn_ = std::min(1.0, idleish * 1.2);
  if (!diesel && idleish > 0.5) idleAir_ = std::max(0.0, std::min(0.4, idleAir_ + ((rotary ? 0.33 : twoStroke ? 0.16 : 0.23) - fill) * 0.6 / cyl));
  const double cov = burnCov_ + 0.05 * coldCool + 0.08 * idleish;
  double heat = share * (1 + (ck - 1) * 1.2) * (1 + gauss() * cov);
  if (diesel) {
    // ignition delay: long in a cold, slow or lightly loaded engine, and all the fuel injected during it burns at once
    const double delay = (0.35 + 0.5 * (1 - std::min(1.0, fill)) + 0.35 * (1 - fuel) + 0.7 * coldCool) * (0.85 + 0.3 * mrand());
    b.premix = std::max(0.08, std::min(0.75, 0.5 * delay * (1.15 - 0.45 * std::min(1.0, boost))));
    b.dur = 32 + 34 * fuel;
    b.a50 = 9 + 5 * idleish;
    b.fuel = fuel;
  } else if (rotary) {
    // the flame crosses a long, flat chamber: half has burnt ~32 degrees of the shaft after the top (a stroke lasts 270),
    // and a share goes on burning in the trailing end until the port opens. The last face's exhaust stays behind in it, so
    // no two burns are alike at a closed throttle: the choppy idle
    const double thin = std::max(0.0, 1 - fill), dil = std::max(0.0, xr - 0.1);
    b.dur = std::min(200.0, (96 + 14 * rpm / redline) * (1 + 0.35 * thin + 1.5 * dil));
    b.a50 = 30 + 16 * idleish + 40 * retK * (1 - 0.5 * charge01()) + 10 * coldCool * (1 - charge01()) + 8 * std::min(1.0, boost) +
            gauss() * (3 + 9 * idleish + 40 * dil);
    b.tail = std::min(0.45, 0.14 + 0.12 * thin + 0.5 * dil);
    if (xr > 0.3) heat *= 1 - std::min(0.92, (xr - 0.3) * 4) * mrand();
    // (the idle: every few faces one hardly burns, and the next, with only air left in it, burns hard)
    if (idleish > 0.05 && mrand() < 0.3 * idleish) heat *= 0.05 + 0.4 * mrand();
    else heat *= 1 + 0.45 * idleish * mrand();
    heat *= 1 - 0.25 * coldCool * mrand() * idleish;
  } else if (twoStroke) {
    // a small, hot chamber burns fast; what the sweep left behind slows it, then puts it out
    const double dil = std::max(0.0, xr - 0.2);
    b.dur = std::min(100.0, (38 + 8 * rpm / redline) * (1 + 0.3 * std::max(0.0, 1 - fill) + 1.4 * dil));
    b.a50 = 8 + 8 * idleish + 26 * retK * (1 - 0.5 * charge01()) + gauss() * (1.5 + 3 * idleish + 14 * dil);
    // off its power band the pipe's wave comes home at the wrong time: part of the charge is lost, the rest burns badly,
    // unevenly, now and then not at all. On the band it all comes together at once
    double on = 1;
    if (pull_.size() > 1) {
      size_t i = 1;
      while (i + 1 < pull_.size() && pull_[i][0] < rpm) i++;
      const double f = std::max(0.0, std::min(1.0, (rpm - pull_[i - 1][0]) / std::max(1.0, pull_[i][0] - pull_[i - 1][0])));
      on = pull_[i - 1][1] + (pull_[i][1] - pull_[i - 1][1]) * f;
    }
    const double off = (1 - on) * (1 - idleish);
    heat *= (1 - 0.6 * off) * (1 + 0.35 * off * gauss());
    if (mrand() < std::max(sstep(0.38, 0.6, xr), 0.3 * sstep(0.35, 0.75, off))) heat = 0.03;
  } else {
    // the flame: slower in a thin charge and in burnt gas, so each cycle also differs more; the spark is set so half has
    // burnt ~8 degrees after the top, later at idle (a reserve of torque), cold (to heat the catalytic converter), on
    // boost (knock) and as the foot lifts
    const double thin = std::max(0.0, 1 - fill), dil = std::max(0.0, xr - 0.08);
    b.dur = std::min(110.0, (42 + 10 * rpm / redline) * (1 + 0.55 * thin + 2.2 * dil));
    b.a50 = 8 + 12 * idleish + 26 * retK * (1 - 0.5 * charge01()) + 10 * coldCool * (afCarb ? 0.2 : 1) * (1 - charge01()) + 7 * std::min(1.0, boost) +
            20 * std::max(0.0, left.late - 0.2) + gauss() * (1.2 + 4 * idleish + 22 * dil + 4 * thin * burnCov_ / 0.03);
    // a burn starved by the exhaust gas of the last one goes out early; it leaves less behind for the next: the lope
    if (xr > 0.42) heat *= 1 - std::min(0.7, (xr - 0.42) * 2.5) * mrand();
    heat *= 1 - 0.25 * coldCool * mrand() * idleish;
  }
  if (bw > 0) {  // a race cam's idle (soundTone.lope)
    const int ri = k % 2;
    // (the mixture swings between lean and rich a few times a second: whole groups of cylinders hardly burn, the next
    // ones, fed with what those left, burn hard)
    const double phi = 0.98 + 0.15 * lopeV + 0.03 * gauss() + 0.4 * carry[ri];
    const double eta = 1 / (1 + std::exp(-(phi - 0.97) / 0.025));
    carry[ri] = 0.25 * (1 - eta) * phi;
    const double depth = std::min(1.0, 2.1 * bw);
    heat *= 1 - depth + depth * std::max(0.04, 1.25 * (eta * phi) / 0.97);
  }
  b.heat = std::max(0.02, heat);
  cyls_.setBurn(k, b);
}

double EngineSynth::charge01() const { return std::min(1.0, std::max(thr, std::max(0.0, load))); }

// one sample of the cylinders between the exhaust's and the intake's pipes
void EngineSynth::cylStep(bool) {
  Net &X = *ex, &D = *ad;
  const size_t n = X.valves.size(), nc = size_t(cyls_.count());
  for (size_t i = 0; i < n; i++) { exP_[i].in = X.valves[i]->aA; inP_[i].in = D.valves[i]->aA; }
  cyls_.step(phase, exP_.data(), inP_.data());
  const double nzK = 0.25 * tone.noise, inK = 0.25 * tone.noise * rand();
  // the jet past the valve's edge as the cylinder empties
  for (size_t i = 0; i < nc; i++) {
    const double q = cyls_.flow(int(i));
    if (q > 0.002) exP_[size_t(cyls_.port(int(i)))].out += nzK * std::sqrt(q) * std::min(1.0, cyls_.over(int(i))) * rand();
  }
  for (size_t i = 0; i < n; i++) {
    X.valves[i]->oA = exP_[i].out;
    const double w = 0.88 * inP_[i].in;
    D.valves[i]->oA = w + (inP_[i].out - w) * (1 + inK);
  }
  if (probe) {  // tests (RE_CYLLOG)
    CylProbe& P = *probe;
    for (size_t i = 0; i < nc; i++) {
      if (cyls_.opened >> i & 1) { const double pe = cyls_.evoP(int(i)); P.evo += pe; P.evo2 += pe * pe; P.n++; }
      P.pk = std::max(P.pk, cyls_.pressure(int(i))); P.qMax = std::max(P.qMax, cyls_.flow(int(i))); P.qMin = std::min(P.qMin, cyls_.flow(int(i)));
    }
    P.kMax = std::max(P.kMax, crankK_); P.kMin = std::min(P.kMin, crankK_);
    P.res = cyls_.residual(0) > 0 && (cyls_.top & 1) ? cyls_.lastRes(0) : P.res;
    P.fill = cyls_.lastFill(0);
  }
  if (cyls_.opened && afOn)
    for (size_t i = 0; i < nc; i++) if (cyls_.opened >> i & 1) { afRelease(charge_[i]); charge_[i] = {}; }
  crankStep(cyls_.work);
}

// the crank: each compression slows it, each burn throws it forward, the flywheel evens it out. It is heard as a
// flutter of the firing itself, strongest at idle with a light flywheel and few cylinders
void EngineSynth::crankStep(double work) {
  crankW_ += (work - crankW_) * std::min(0.01, rpm / 120 / SR * 1.5);
  crankE_ += work - crankW_;
  crankE_ *= 1 - std::min(0.01, rpm / 120 / SR * 1.2);
  const double w = rpm * (2 * kPi / 60);
  crankK_ = std::max(-0.12, std::min(0.12, crankE_ / (2.5 * inertia_ * w * w)));
}

// ---------------- the engine bench's sound core (pipes.h): this car's engine and line in its terms

PipeSpec EngineSynth::pipeSpec() const {
  const Geom& G = *geom;
  const auto& M = G.manifold;
  PipeSpec s;
  auto lim = [](double x, double a, double b) { return std::max(a, std::min(b, x)); };
  s.bore = G.bore > 0 ? G.bore : 86;
  s.stroke = G.stroke > 0 ? G.stroke : 86;
  s.cr = pipeCr_;
  s.diesel = diesel;
  s.turbo = turbo;
  s.idle = idle;
  s.red = redline;
  // the cams: durations and the angle between their lobes
  for (int i = 0; i < 2; i++) {
    const double ex = G.exCam[i], in = G.inCam[i], sep = pipeLobe_;
    s.cam[i][0] = lim(in / 2 - sep, -5, 45);
    s.cam[i][1] = lim(in - 180 - s.cam[i][0], 20, 75);
    s.cam[i][3] = lim(ex / 2 - sep, -5, 45);
    s.cam[i][2] = lim(ex - 180 - s.cam[i][3], 25, 75);
  }
  s.highCam = hasVtec;
  s.ai = pipeValves_ >= 4 ? (G.inCam[1] > 244 ? 0.285 : 0.255) : pipeValves_ == 3 ? 0.23 : 0.195;
  s.burn = lim((pipeValves_ >= 4 ? 44 : 50) + 0.12 * (s.bore - 88), 40, 56);
  s.run[0] = lim(G.intake.runner[0], 0.08, 0.6);
  s.run[1] = G.intake.runner[1];
  s.intake = lim(0.6 + 0.4 * intakeK, 0.5, 1.6) * (G.intake.itb ? 1.25 : 1) * (G.intake.cone ? 1.15 : 1);
  // each cylinder, in firing order: its spark comes 60 degrees before its top dead centre
  const bool oneBox = M.layout.rfind("4-1", 0) == 0;
  for (int i = 0; i < cyl; i++) {
    const double at = fireAt.empty() ? double(i) / cyl : fireAt[size_t(i)];
    s.fire.push_back(std::fmod(at * 720 + 60, 720.0));
    s.col.push_back(oneBox || i >= int(bankOf.size()) ? 0 : bankOf[size_t(i)] ? 1 : 0);
    const int c = (i < int(G.firing.size()) && G.firing[size_t(i)] ? G.firing[size_t(i)] : i + 1) - 1;
    s.pri.push_back(lim(c < int(M.primaryLens.size()) ? M.primaryLens[size_t(c)] : M.primary[0] * (1 + 0.035 * ((c * 7) % 5 - 2)), 0.1, 1.2));
  }
  s.priD = M.primary[1];
  s.sec = M.layout == "4-2-1" ? M.secondary[0] : lim(M.dump[0], 0.2, 0.6);
  const bool banks = std::count(s.col.begin(), s.col.end(), 1) > 0 && std::count(s.col.begin(), s.col.end(), 0) > 0;
  if (!banks) std::fill(s.col.begin(), s.col.end(), 0);
  const bool open = M.layout == "zoomies";
  s.lines = banks && !turbo && (open || !G.dual.empty()) ? 2 : 1;
  s.cross = G.dual == "x" ? 0.35 : G.dual == "h" ? 0.18 : 0;
  // the line: what comes before the last silencer, the silencer, what follows
  double w = 0, wd = 0, before = 0, after = 0, quiet = 0;
  int last = -1;
  for (size_t i = 0; i < G.line.size(); i++) if (G.line[i].k == "muffler") last = int(i);
  for (size_t i = 0; i < G.line.size(); i++) {
    const auto& e = G.line[i];
    if (e.k == "pipe") { w += e.len; wd += e.len * e.d; }
    if (int(i) < last || last < 0) before += e.len;
    else if (int(i) > last) after += e.len;
    quiet += e.k == "cat" ? 0.4 : e.k == "res" ? 0.7 : e.k == "muffler" ? (e.type == "straight" ? 0.8 : e.type == "turbo" ? 1.2 : 1.6) : 0;
  }
  s.pipe = w > 0 ? wd / w : M.dump[1];
  if (s.lines == 2 && open) s.pipe = M.primary[1] * 1.2;
  s.mid = lim(0.4 * before, open ? 0.12 : 0.4, 2.4);
  s.tail = lim(after + G.tips.len, open ? 0.12 : 0.25, 1.4);
  s.big = 1.05; s.damp = 0.8; s.baffle = 0.12; s.wall = 0.99;
  if (last >= 0) {
    const auto& e = G.line[size_t(last)];
    const double k = lim(e.len / 0.45, 0.5, 1.5), fat = lim(e.d / s.pipe / 3.4, 0.7, 1.3), tone1 = lim(tone.bright, 0.7, 1.25);
    s.chA = 0.42 * k;
    s.chB = 0.27 * k;
    if (e.type == "straight") { s.big = 1.8 * fat; s.damp = lim(0.5 - 0.1 * (quiet - 0.8), 0.3, 0.55); s.wall = 0.95; }
    else if (e.type == "turbo") { s.big = 2.6 * fat; s.damp = 0.34; s.baffle = 0.25; s.wall = 0.94; }
    else { s.big = 3 * fat; s.damp = lim(0.23 * lim(2.7 / std::max(0.5, quiet), 0.65, 1.6) * tone1, 0.13, 0.4); s.baffle = 0.4; s.wall = 0.93; }
  } else if (open) s.chA = s.chB = 0.1;
  // the turbine's throat, for the size of the engine
  s.turbine = lim((diesel ? 1.15e-4 : 1.75e-4) * dispTot * 1000, 1e-4, 4e-3);
  return s;
}

// this cylinder's spark is near: its fuel, its strength, and whether it lights
void EngineSynth::pipeCharge(int k, bool fires, double idleish, const AfCharge& left) {
  double share = fires ? 1 : 0;
  if (!diesel && cutK > 0 && (fires || evCut)) {  // (the injectors cut one by one, as in cylBurn)
    const double turn = std::fmod(k * 0.618 + 0.3, 1.0);
    share = std::max(0.0, std::min(1.0, (1 - cutK) * 1.7 - 0.7 * turn));
  }
  const double ck = cylK[size_t(k) % cylK.size()];
  const double heat = share * (1 + (ck - 1) * 0.7) * (1 + gauss() * (0.5 * burnCov_ + 0.05 * coldCool + 0.02 * idleish));
  pipes_->charge(k, diesel ? share : 1, std::max(0.0, heat), share > 0.02);
  pipeCtl_.retard = 24 * retK * (1 - 0.5 * charge01()) + 10 * coldCool * (1 - charge01()) + 20 * std::max(0.0, left.late - 0.2);
}

void EngineSynth::pipeStep(double cycleHz, bool firingOK, bool ctl) {
  PipeCtl& c = pipeCtl_;
  if (ctl) {
    c.rpm = std::max(60.0, rpm);
    c.gas = diesel ? charge01() : thr;
    c.boost = turbo ? (calibrated_ ? tb_.boostBar() : tb_.boostTargetBar() * boost)
              : hasBlower ? 0.6 * thr * std::min(1.0, rpm / (0.5 * redline)) : 0;
    c.gate = turbo ? tb_.gate() : 0;
    c.Ti = tIat + (turbo ? 12 : 3);
    c.air = dryK_;
    const Therm t = therm();
    c.midK = std::max(260.0, std::min(1200.0, t.midK));
    c.tailK = std::max(260.0, std::min(1100.0, tailK));
    c.high = vtOn;
    c.inside = interior;
  }
  (void)firingOK;
  c.dth = cycleHz / SR * 720;
  pipes_->control(c);
  pipes_->sample(pipeEx_, pipeIn_, pipeMe_);
  if (pipePeaks_) pipePeaks_->push_back(float(std::fabs(pipeEx_ + pipeIn_ + pipeMe_)));
  if (pipes_->opened && afOn)
    for (size_t i = 0; i < charge_.size(); i++) if (pipes_->opened >> i & 1) { afRelease(charge_[i]); charge_[i] = {}; }
  crankStep(pipes_->work);
}

double EngineSynth::pipeGainDb() const { return 20 * std::log10(pipeOut_); }

// the block: the pressure's rise shakes it (a petrol engine's soft push, a diesel's hammer), the pistons cross their
// bores at the top of the stroke (loose when cold), and both come out through the metal and the bonnet
double EngineSynth::blockSample() {
  const double r = cyls_.rise;
  if (cyls_.top) slap_ = std::min(1.5, slap_ + (0.25 + 0.75 * charge01()) * (0.3 + 1.7 * std::max(coldOil, coldCool)) * std::sqrt(rpm / 3000) * (0.7 + 0.6 * mrand()));
  slap_ *= 0.985;
  blockF_[0].tick(r);
  blockF_[1].tick(r);
  slapF_.tick(rand() * slap_);
  double s = blockK_ * (blockF_[0].bp + 0.8 * blockF_[1].bp) + slapK_ * slapF_.bp;
  if (diesel) {
    ringF_.tick(r - rise1_);
    s += blockK_ * 0.5 * ringF_.bp;
  }
  rise1_ = r;
  return s * (diesel ? knockK : 1) * (1 - 0.4 * interior);
}

double EngineSynth::turboSample(double charge, double thrT) {
  // the simulated turbo: the throttle sets the manifold's share of the charge pressure, the fuel and the gas
  // temperature drive the turbine
  (void)thrT;
  tb_.setEngine(rpm, diesel ? 1 : map, egtK, diesel ? std::max(0.1, charge) : 1 - cutK);
  // the engine breathes through the compressor and blows on the turbine in pulses: the turbo's sound pants with them
  if (fireEv) tb_.firePulse(rotary ? rpm / 30 : rpm * (twoStroke ? 2 : 1) * cyl / 120.0);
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
  dryK_ = dryK;
  const double mAir = std::max(2e-4, dispTot * rpmV / (twoStroke ? 60 : 120) * std::max(0.05, mapV) * 0.9 * 101325 * pr * dryK / (287 * tIat));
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
  // the tailpipe's jet (RenewedEngine): the gas leaves at a mean speed set by the flow, its temperature and the tips'
  // section; its noise grows with that speed (a gentler law than a bare jet's: the muffler hisses too), its band with U / D
  {
    const double D = std::max(0.02, geom->tips.d / 1000);
    const double U = std::min(260.0, mdot * 287 * tailK / (101325 * std::max(1, geom->tips.n) * kPi / 4 * D * D));
    jetU_ = U;
    // a big engine on one small tip blows at 200 m/s and more: left whole, its rush and its eddies turned the engine into
    // white noise. From 50 m/s up the noise levels off (as 95 m/s at most)
    jetN_ = U <= 50 ? U : 50 + 45 * (1 - std::exp(-(U - 50) / 60));
    jetLvl_ = 0.05 * std::pow(jetN_ / 75, 1.6);
    jetLvl_ /= 1 + jetLvl_ / 0.06;
    const double kh = 1 - std::exp(-2 * kPi * std::max(1500.0, std::min(9000.0, 1.6 * jetN_ / D)) / SR);
    if (ex) for (auto& o : ex->opens) o->kh = kh;
  }
  {
    const double mRef = std::max(2e-4, dispTot * redline / (twoStroke ? 60 : 120) * 1.06 * pr);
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
  // the eddies' share of the flow's speed (~12 % in a pipe, more in a silencer's rooms) shifts a wave's crossing time by
  // L u' / c2: nothing for the lows, a good part of a turn for the highs. No two turns of a real engine sound alike above
  // ~1 kHz because of it, however even its burns
  const double tips = AREA(geom->tips.d) * geom->tips.n;
  double sum = 0;
  for (auto& [pp, k] : pipeCell) {
    const TCell& c = tcells[size_t(k)];
    pp->setTempK(c.Tg);
    if (!pp->eddy) continue;
    const double cs = 20.05 * std::sqrt(std::max(250.0, c.Tg)), U = std::min(0.35 * cs, jetN_ * tips / (pp->area * std::max(1.0, c.nPar)));
    pp->eddyK = std::min(0.3 * pp->d, testEddy * 0.12 * (c.kind >= 2 && c.kind <= 4 ? 2.0 : 1.0) * (0.25 * jetN_ + U) * pp->len / (cs * cs) * SR);
    sum += pp->eddyK * pp->eddyK / std::max(1.0, c.nPar);
  }
  // all along the line they may not blur more than the highs: past this the note itself drowned in a hiss
  eddySum_ = std::sqrt(sum);
  if (const double most = 2.5 * testEddy; eddySum_ > most && most > 0)
    for (auto& [pp, k] : pipeCell) if (pp->eddy) pp->eddyK *= most / eddySum_;
  eddyHz_ = std::max(60.0, std::min(120.0, 0.2 * jetN_ / (geom->tips.d / 1000)));
  for (auto& j : ex->junctions) j->weigh();
  if (std::fabs(tIat - tIatSet_) > 0.05) {  // (the intake air warms slowly)
    tIatSet_ = tIat;
    for (auto& pp : ad->pipes) pp->setTempK(tIat);
    for (auto& j : ad->junctions) j->weigh();
  }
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
  if (turbo) {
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
  thermDt_ += n / SR;  // (every 10 ms: metal and gas masses move far slower)
  if (thermDt_ > 0.009) {
    thermStep(thermDt_, rpm, map, turbo ? boost : 0, vSpeed, cutK, retK, std::max(thr, std::max(0.0, load)));
    thermApply();
    thermDt_ = 0;
  }
  const bool split = O.ex || O.in || O.mech;
  // soft saturation of the engine (same curve for the mix and for each separate output)
  const double top = satTop_;
  auto soft = [top](double y) {
    const double ay = std::fabs(y) / top;
    return ay < 0.6 ? y : jsSign(y) * top * (0.6 + 0.35 * std::tanh((ay - 0.6) / 0.35));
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
  if (idleGainDb > 0 || idleFixDb_ != 0 || loudDb_ != 0 || ovrRef_ > 0) {
    const double wR = std::max(0.0, std::min(1.0, 1 - (rpm - idle * 1.05) / 1100));
    const double wT = std::max(0.0, std::min(1.0, 1 - thr / 0.3));
    idleW_ += (wR * wT - idleW_) * std::min(1.0, n / SR / 0.12);
    // foot off with the revs up: the engine braking. The model's lies 10 to 20 dB under the pull; it is brought to ~8 dB
    // under it at the same revs. The gain follows its own level, so the revs where a pipe resonates are not raised too
    double up = 0;
    if (ovrRef_ > 0) {
      const bool tuned = ovrHz_ > 300;
      double aim = 10 * std::log10(ovrRef_) - (diesel ? 9.5 : 8) + 14 * (rpm / redline - 0.72);
      if (tuned) aim -= 1;
      up = std::max(0.0, std::min(tuned ? 24.0 : 14.0, (tuned ? 0.95 : 0.85) * (aim - 10 * std::log10(ovrE_ + 1e-12))));
    }
    const double wO = wT * std::max(0.0, std::min(1.0, (rpm - idle * 1.1) / 1100));
    ovrW_ += (wO - ovrW_) * std::min(1.0, n / SR / 0.06);
    gI = std::pow(10.0, ((pipes_ ? idleFixDb_ : idleGainDb + idleFixDb_ - 0.85 * loudDb_) * idleW_ + up * ovrW_) / 20);  // (idles differ less)
    if (pipes_) { pipeUp_ = gI; gI = 1; }
  }
  auto rnd = [this]() { return rand(); };
  const double ovrK = 1 - std::exp(-2 * kPi * ovrHz_ / SR), ovrT = 1 / (0.12 * SR), ovrF = 1 / (0.035 * SR);  // (falls fast: heard as soon as the foot lifts)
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
    ovrLp_ += (lastPhys - ovrLp_) * ovrK;
    const double ovP = (lastPhys - ovrLp_) * (lastPhys - ovrLp_);
    ovrE_ += (ovP - ovrE_) * (ovP > ovrE_ ? ovrT : ovrF);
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
    // (the pipes come with their own ceiling and cabin)
    const double o = pipes_ ? dcb(s - pipeMain_, dcX, dcY) * 0.75 : soft(dcb(s, dcX, dcY) * 0.75);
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
      double v = (intLp + (pipes_ && !testMute ? pipeMono_ * 0.75 : 0)) * (O.blast ? 1 : duck) + (O.blast ? 0 : blLp) + gs * gMix;
      if (v > 0.95 || v < -0.95) v = jsSign(v) * (0.95 + 0.05 * std::tanh((std::fabs(v) - 0.95) / 0.05));
      O.mono[i] = float(v);
      if (O.blast) O.blast[i] = float(blLp);
    }
    if (split) {
      if (O.ex) {
        const double x = dcb(outEx_, dcEx_[0], dcEx_[1]) * 0.75, y = pipes_ ? x : soft(x);
        O.ex[i] = float(y);
        if (sat) { sat->n++; sat->over += std::fabs(x) > 0.6 * top; sat->peak = std::max(sat->peak, std::fabs(x)); sat->in2 += x * x; sat->err2 += (x - y) * (x - y); }
      }
      if (O.in) O.in[i] = float(soft(dcb(outIn_, dcIn_[0], dcIn_[1]) * 0.75));
      if (O.mech) O.mech[i] = float(dcb(outMech_, dcMe_[0], dcMe_[1]) * 0.75 + gs * 0.55);
      if (O.blastEx) O.blastEx[i] = float((bAll - bIn) * 1.2);
      if (O.blastIn) O.blastIn[i] = float(bIn * 1.2);
    }
  }
}

}  // namespace grw
