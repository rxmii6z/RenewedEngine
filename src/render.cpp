// Port of the driving simulator's web audio render (CarAudioRender, carAudio.ts): same constants, same order.
#include "render.h"

#include <grw/engine_synth.h>

#include <emmintrin.h>

#include <algorithm>
#include <cmath>

namespace re {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDirectGain = 3.0 / 3.5;
const double kDirectCut = 18000 * std::exp(-3.5 / 350) * 0.65;
constexpr double kPan = 0.70710678;
// limiter (WebAudio DynamicsCompressor: -4 dB, 4 dB knee, 10:1, 2 ms / 200 ms) and make-up
constexpr double kThr = -4, kKnee = 4, kRatio = 10;
double CurveDb(double x) {
  if (x < kThr - kKnee / 2) return x;
  if (x > kThr + kKnee / 2) return kThr + (x - kThr) / kRatio;
  const double d = x - kThr + kKnee / 2;
  return x + ((1 / kRatio - 1) * d * d) / (2 * kKnee);
}
const double kMakeup = std::pow(1 / std::pow(10, CurveDb(0) / 20), 0.6);
constexpr double kPopIn = 4.0, kPopEx = 3.5;
constexpr int kFdnLen[4] = {1693, 2251, 2903, 3491};
constexpr int kEr = 1 << 13;  // the first reflections' line (170 ms at 48 kHz)
// the tunnel: reverb send and decay (s), the first reflections' level, the cabin's share in the tunnel and what of
// the tunnel comes back in through the glass
constexpr double kTunnelSend = 0.35, kTunnelRt = 1.6, kTunnelEr = 0.7, kTunnelCabin = 1.0, kTunnelInCar = 0.6;
constexpr double kLn10 = 2.302585092994046;
// exterior, the game's way (see computeGeo)
constexpr double kChaseDist = 6.0;    // m: the chase camera hears the car at gain 1
constexpr double kFarPow = 0.85;      // further, a little less than 1/r: a far engine is still heard over the game
constexpr double kNearGain = 1.6;     // closer than that, up to +4 dB
// intake level outside: x2.5 as the synth lifts it in the car (1 + 1.5 x interior), up to x4 with the throttle open
// (closed, the trickle of air through the throttle is a breath, not the engine)
constexpr double kIntakeExt = 2.5, kIntakeExtOpen = 4;
// The engine block outside: in game (2026-12-15) only the exhaust was heard. A real engine also radiates its
// combustion through the block and the bonnet (structure-borne: the mid band of what the exhaust carries), on top of
// its mechanical noise.
constexpr double kBody = 0.4, kMechExt = 1, kBodyLo = 300, kBodyHi = 2500;  // Hz
constexpr float kExtTrim = 0.75f;  // the block and intake add ~2.5 dB: the car stays as loud as before outside
constexpr double kFixedDelay = 32;    // samples: room for the interaural delay only

V3 Add(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 Sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 Mul(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double Len(V3 a) { return std::sqrt(Dot(a, a)); }
/** air absorption + diffusion */
double FcAir(double r) { return 20000 / (1 + r / 40); }
/** soft saturation above 0.7: the pops' peaks pass without crackling */
double Clip(double v) {
  const double a = std::fabs(v);
  return a < 0.7 ? v : (v < 0 ? -1 : 1) * (0.7 + 0.3 * std::tanh((a - 0.7) / 0.3));
}
/** the limiter's gain reduction (dB) at this level: none under its knee (-6 dB) */
double Reduction(double a) {
  if (a < 0.5) return 0;
  const double lvl = 20 * std::log10(a);
  return lvl - CurveDb(lvl);
}
double GainDb(double red) { return red < 1e-4 ? 1.0 : std::exp(-red * kLn10 / 20); }

}  // namespace

void CarRender::Biquad::lowpass(double f, double qDb, double sr) {
  const double w0 = (2 * kPi * std::min(f, sr * 0.49)) / sr;
  const double alpha = std::sin(w0) / (2 * std::pow(10, qDb / 20));
  const double c = std::cos(w0), a0 = 1 + alpha;
  b0 = (1 - c) / 2 / a0;
  b1 = (1 - c) / a0;
  b2 = b0;
  a1 = (-2 * c) / a0;
  a2 = (1 - alpha) / a0;
}
double CarRender::Biquad::tick(double x) {
  const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
  x2 = x1;
  x1 = x;
  y2 = y1;
  y1 = y;
  return y;
}

CarRender::CarRender(double sampleRate) : sr_(sampleRate) {
  directLp_.lowpass(kDirectCut, 0.5, sr_);
  kCabLp = 1 - std::exp(-2 * kPi * 900 / sr_);  // the glass lets the lows through
  bodyA_[0] = 1 - std::exp(-2 * kPi * kBodyHi / sr_);
  bodyA_[1] = 1 - std::exp(-2 * kPi * kBodyLo / sr_);
  for (auto& l : line_) l.assign(size_t(kLine) * 2, 0.f);
  for (int j = 0; j < 4; j++) fdn_[j].assign(size_t(kFdnLen[j]), 0.f);
  er_.assign(size_t(kEr), 0.f);
  reset();
}

void CarRender::reset() {
  havePose_ = false;
  for (int i = 0; i < kN; i++) {
    g_.gl[i] = g_.gr[i] = 0.7;
    g_.lp[i] = 1;
    sGl_[i] = sGr_[i] = 0.7;
    sLp_[i] = 1;
    sG_[i] = 0;
    rOn_[i] = false;
    zl_[i] = zr_[i] = bl_[i] = br_[i] = bl2_[i] = br2_[i] = 0;
  }
  for (auto& l : line_) std::fill(l.begin(), l.end(), 0.f);
  bodyLp_ = bodyHp_ = 0;
  for (int j = 0; j < 4; j++) {
    std::fill(fdn_[j].begin(), fdn_[j].end(), 0.f);
    fdnLp_[j] = revG_[j] = 0;
  }
  revSend_ = 0;
  std::fill(er_.begin(), er_.end(), 0.f);
  erLp_[0] = erLp_[1] = cabL_ = cabR_ = 0;
  env_ = envX_ = popEnv_ = popEnvX_ = 0;
  directLp_.x1 = directLp_.x2 = directLp_.y1 = directLp_.y2 = 0;
}

// geometry of the exterior sound (the demo's computeGeo, without its ray-traced echoes and terrain occlusion)
void CarRender::computeGeo(const Pose& ps) {
  const double SR = sr_;
  // a cut (camera change, teleport): the delays jump, the sound fades back in
  bool cut = !havePose_ || ps.exterior != lastExterior_ || Len(Sub(ps.lis, lastLis_)) > 4 || Len(Sub(ps.car, lastCar_)) > 8;
  havePose_ = true;
  lastExterior_ = ps.exterior;
  lastLis_ = ps.lis;
  lastCar_ = ps.car;
  const V3 L = ps.lis;
  auto toWorldDir = [&](V3 o) { return Add(Add(Mul(ps.right, o.x), Mul(ps.up, o.y)), Mul(ps.back, o.z)); };
  const V3 back = ps.back, inAx = toWorldDir(ps.inAxis);
  // In game (first try, 2026-12-14) the demo's exterior render sounded unnatural: the Doppler of the delay lines, the
  // comb of the ground reflection, and an intake ~37 dB under the exhaust behind the car. Here, as the game places its
  // own sounds: one distance for the whole car (1/r past the chase camera), no delay change, no reflection; each source
  // keeps its side (pan) and a mild directivity, and the intake (+ turbo, throttle hiss) is lifted as in the car.
  double dg = 1, df = 20000;
  auto directivity = [&](int s, V3 d) {
    if (s == 0) { const double c = Dot(d, back); dg = 0.85 + 0.15 * c; df = 5000 * std::pow(3.6, (1 + c) / 2); }
    else if (s == 1) { const double c = Dot(d, inAx); dg = (kIntakeExt + (kIntakeExtOpen - kIntakeExt) * thrNow_) * (0.9 + 0.1 * c); df = 6000 * std::pow(2, (1 + c) / 2); }
    else { dg = 1; df = 9000; }
  };
  auto pan = [&](V3 a, int i) {
    const double x = std::clamp(Dot(a, ps.lisRight), -1.0, 1.0);
    const double th = ((0.8 * x + 1) * kPi) / 4;
    g_.gl[i] = std::cos(th) * 1.41421356;  // 1 in the middle, as the mod had it (the demo: 0.7)
    g_.gr[i] = std::sin(th) * 1.41421356;
    g_.itd[i] = 0.0004 * x * SR;
  };
  auto lpk = [&](double fc) { return fc >= 0.45 * SR ? 1.0 : 1 - std::exp((-2 * kPi * fc) / SR); };
  const double r0 = std::max(0.05, Len(Sub(ps.car, L)));
  const double gDist = std::min(kNearGain, r0 < kChaseDist ? kChaseDist / r0 : std::pow(kChaseDist / r0, kFarPow));
  // a car behind the scenery (a wall, the ground over a tunnel): only its low end comes through, much quieter (the
  // game's own sounds have no occlusion; a car under the ground sounded as if it drove next to the camera)
  const double oc = std::clamp(ps.occl, 0.0, 1.0);
  const double gOcc = 1 - 0.85 * oc, fOcc = 20000 * std::pow(350.0 / 20000, oc);
  for (int s = 0; s < kSrc; s++) {
    const V3 P = Add(ps.car, toWorldDir(ps.src[s]));
    const int i = s * kTaps;
    const V3 v = Sub(P, L);
    const double r = std::max(0.05, Len(v));
    directivity(s, Mul(Sub(L, P), 1 / r));
    g_.gain[i] = gDist * dg * gOcc;
    g_.lp[i] = lpk(std::min(std::min(FcAir(r0), df), fOcc));
    pan(Mul(v, 1 / r), i);
    g_.jump[i] = g_.jump[i] || cut;
  }
  g_.rev = 0.008;  // the demo's open-air send (no enclosure known here)
  g_.agc = 1;      // no "TV microphone": a far car is as quiet as in the game
  g_.revT = 0.5;
}

// the paths, one at a time over the whole block, both ears together (SSE2; read at least one sample behind)
void CarRender::taps(int n, int wp0, bool pops) {
  constexpr int LM = kLine - 1;
  std::fill(bufPL_, bufPL_ + n, 0.0);
  std::fill(bufPR_, bufPR_ + n, 0.0);
  std::fill(bufBL_, bufBL_ + n, 0.0);
  std::fill(bufBR_, bufBR_ + n, 0.0);
  std::fill(bufRin_, bufRin_ + n, 0.0);
  // (in a tunnel the reverb is much bigger: the detonations get less of it, or their tail would cover the engine)
  const double kRin = (2.0 * kPopEx) / 3.5 * (1 - 0.55 * tunnel_);
  auto sum = [](__m128d v) { return _mm_cvtsd_f64(_mm_add_sd(v, _mm_unpackhi_pd(v, v))); };
  for (int s = 0; s < kSrc; s++) {
    if (!rOn_[s]) continue;
    const float* line = line_[s].data();
    __m128d gain = _mm_set_pd(rG0_[s] * rGr0_[s], rG0_[s] * rGl0_[s]);
    const __m128d gain1 = _mm_set_pd((rG0_[s] + rDg_[s] * n) * (rGr0_[s] + rDgr_[s] * n), (rG0_[s] + rDg_[s] * n) * (rGl0_[s] + rDgl_[s] * n));
    const __m128d dGain = _mm_mul_pd(_mm_sub_pd(gain1, gain), _mm_set1_pd(1.0 / n));
    __m128d lp = _mm_set1_pd(rLp0_[s]);
    const __m128d dLp = _mm_set1_pd(rDlp_[s]);
    __m128d Z = _mm_set_pd(zr_[s], zl_[s]), B = _mm_set_pd(br_[s], bl_[s]), B2 = _mm_set_pd(br2_[s], bl2_[s]), heard = _mm_setzero_pd();
    // the read positions: a whole part and a fraction per ear, sliding with the interaural delay
    double hl = kFixedDelay + rItd0_[s] * 0.5, hr = kFixedDelay - rItd0_[s] * 0.5;
    const double dh = rDitd_[s] * 0.5;
    const bool blast = pops && s < 2;  // the engine block has no detonations
    for (int i = 0; i < n; i++, hl += dh, hr -= dh) {
      const int ql = int(hl) + 1, qr = int(hr) + 1, w = wp0 + i + kLine;
      const float *l0 = line + ((w - ql) & LM) * 2, *l1 = line + ((w - ql + 1) & LM) * 2;
      const float *r0 = line + ((w - qr) & LM) * 2, *r1 = line + ((w - qr + 1) & LM) * 2;
      const __m128d f = _mm_set_pd(qr - hr, ql - hl);
      const __m128d x0 = _mm_set_pd(r0[0], l0[0]), x1 = _mm_set_pd(r1[0], l1[0]);
      const __m128d x = _mm_add_pd(x0, _mm_mul_pd(_mm_sub_pd(x1, x0), f));
      Z = _mm_add_pd(Z, _mm_mul_pd(_mm_sub_pd(x, Z), lp));
      const __m128d out = _mm_mul_pd(Z, gain);
      heard = _mm_add_pd(heard, _mm_mul_pd(out, out));
      _mm_storel_pd(bufPL_ + i, _mm_add_sd(_mm_load_sd(bufPL_ + i), out));
      _mm_storel_pd(bufPR_ + i, _mm_add_sd(_mm_load_sd(bufPR_ + i), _mm_unpackhi_pd(out, out)));
      double rin = sum(Z) * 0.5;
      if (blast) {
        // detonations: two low-passes in series (12 dB/octave)
        const __m128d y0 = _mm_set_pd(r0[1], l0[1]), y1 = _mm_set_pd(r1[1], l1[1]);
        const __m128d y = _mm_add_pd(y0, _mm_mul_pd(_mm_sub_pd(y1, y0), f));
        B = _mm_add_pd(B, _mm_mul_pd(_mm_sub_pd(y, B), lp));
        B2 = _mm_add_pd(B2, _mm_mul_pd(_mm_sub_pd(B, B2), lp));
        const __m128d bo = _mm_mul_pd(B2, gain);
        _mm_storel_pd(bufBL_ + i, _mm_add_sd(_mm_load_sd(bufBL_ + i), bo));
        _mm_storel_pd(bufBR_ + i, _mm_add_sd(_mm_load_sd(bufBR_ + i), _mm_unpackhi_pd(bo, bo)));
        // the surroundings send the detonations back: their echo carries further than the steady sound
        rin += sum(B2) * kRin;
      }
      bufRin_[i] += rin;
      gain = _mm_add_pd(gain, dGain);
      lp = _mm_add_pd(lp, dLp);
    }
    stats.heard[s] += _mm_cvtsd_f64(heard);
    _mm_storel_pd(&zl_[s], Z); _mm_storeh_pd(&zr_[s], Z);
    if (blast) {
      _mm_storel_pd(&bl_[s], B); _mm_storeh_pd(&br_[s], B);
      _mm_storel_pd(&bl2_[s], B2); _mm_storeh_pd(&br2_[s], B2);
    } else bl_[s] = br_[s] = bl2_[s] = br2_[s] = 0;
  }
}

void CarRender::render(grw::EngineSynth& eng, grw::EngineParams& P, const Pose& pose, double vol, float* out, int n) {
  n = std::min(n, kMaxBlock);
  const double SR = sr_;
  constexpr int LM = kLine - 1;
  extT_ = pose.exterior ? 1 : 0;
  thrNow_ = std::min(1.0, std::max(0.0, P.throttle) / 0.5);
  // the bonnet and the bay colour what the block radiates: each model of car its own band and level
  if (const double id = eng.own(0) + eng.own(3); id != bodyId_) {
    bodyId_ = id;
    bodyA_[0] = 1 - std::exp(-2 * kPi * kBodyHi * (0.6 + 0.9 * eng.own(0)) / sr_);
    bodyA_[1] = 1 - std::exp(-2 * kPi * kBodyLo * (0.6 + 1.0 * eng.own(3)) / sr_);
    bodyK_ = kBody * (0.6 + 0.8 * eng.own(9));
  }
  if (pose.exterior) computeGeo(pose);
  else havePose_ = false;  // back outside later: a cut

  // outside, the engine is heard without the cabin
  const double kP = 1 - std::exp(-double(n) / (0.012 * SR));
  interior_ += ((extT_ > 0.5 ? 0.0 : 1.0) - interior_) * kP;
  P.interior = interior_;
  grw::SynthOut O;
  O.mono = mono_;
  O.blast = blast_;
  O.ex = ex_;
  O.in = in_;
  O.mech = mech_;
  O.blastEx = bEx_;
  O.blastIn = bIn_;
  eng.render(O, n, P);

  auto kTau = [&](double tau) { return 1 - std::exp(-1 / (tau * SR)); };
  const double kExt = kTau(0.12);
  // a tunnel (or a covered car park) around the camera: concrete on every side but the ends. Its walls send the first
  // reflections back (one crossing, then two), and the sound builds up into a long, dark tail (~1.6 s); in the car it
  // comes through the glass, muffled. Eased over ~0.4 s (driving in or out)
  {
    const double kT = 1 - std::exp(-n / (0.4 * SR));
    tunnel_ += (std::clamp(pose.tunnel, 0.0, 1.0) - tunnel_) * kT;
    tunnelW_ += (std::clamp(pose.tunnelW, 3.0, 25.0) - tunnelW_) * kT;
    if (tunnel_ < 1e-4) tunnel_ = 0;
  }
  const double popRel = std::exp(-1 / (0.12 * SR));
  const double atk = std::exp(-1 / (0.002 * SR)), rel = std::exp(-1 / (0.2 * SR)), relX = std::exp(-1 / (0.1 * SR));
  const bool spat = ext_ > 1e-3 || extT_ > 0;
  const bool reverb = spat || tunnel_ > 0;
  const double kBlk = 1 - std::exp(-n / (0.03 * SR));
  if (reverb) {
    const double rv = (spat ? g_.rev : 0.008) + kTunnelSend * tunnel_, rt = (spat ? g_.revT : 0.5) + (kTunnelRt - 0.5) * tunnel_;
    revSend_ += (rv - revSend_) * kBlk;
    for (int j = 0; j < 4; j++) {
      const double tg = std::pow(10, (-3.0 * kFdnLen[j]) / (std::max(0.2, rt) * SR));
      revG_[j] += (tg - revG_[j]) * kBlk;
    }
  }
  if (spat) {
    for (int i = 0; i < kN; i++) {
      if (g_.jump[i]) {
        // camera change: the sound fades back in
        sG_[i] = 0;
        sGl_[i] = g_.gl[i]; sGr_[i] = g_.gr[i]; sLp_[i] = g_.lp[i]; sItd_[i] = g_.itd[i];
        g_.jump[i] = false;
      }
      const double S0 = sG_[i], ng = S0 + (g_.gain[i] - S0) * kBlk;
      const double ngl = sGl_[i] + (g_.gl[i] - sGl_[i]) * kBlk, ngr = sGr_[i] + (g_.gr[i] - sGr_[i]) * kBlk;
      const double nlp = sLp_[i] + (g_.lp[i] - sLp_[i]) * kBlk, nitd = sItd_[i] + (g_.itd[i] - sItd_[i]) * kBlk;
      rG0_[i] = S0; rDg_[i] = (ng - S0) / n;
      rGl0_[i] = sGl_[i]; rDgl_[i] = (ngl - sGl_[i]) / n;
      rGr0_[i] = sGr_[i]; rDgr_[i] = (ngr - sGr_[i]) / n;
      rLp0_[i] = sLp_[i]; rDlp_[i] = (nlp - sLp_[i]) / n;
      rItd0_[i] = sItd_[i]; rDitd_[i] = (nitd - sItd_[i]) / n;
      rOn_[i] = S0 > 1e-5 || ng > 1e-5;
      sG_[i] = ng; sGl_[i] = ngl; sGr_[i] = ngr; sLp_[i] = nlp; sItd_[i] = nitd;
    }
    agcB0_ = agc_;
    agc_ += (g_.agc - agc_) * (1 - std::exp(-n / (1.2 * SR)));
  }
  const int wp0 = wp_;
  const double body = eng.onPipes() ? 0 : bodyK_;  // (the bench's mix has its own block)
  // detonations sound for as long as something is left of them in the lines and the filters
  popLeft_ = std::max(0, popLeft_ - n);
  for (int i = 0; i < n; i++) if (std::fabs(bEx_[i]) > 1e-7f || std::fabs(bIn_[i]) > 1e-7f) { popLeft_ = kLine + int(0.05 * SR); break; }
  // the in-car mix is only worked out while it is heard
  const bool cabin = extT_ < 0.5 || ext_ < 0.9999;
  for (int i = 0; i < n; i++) {
    ext_ += (extT_ - ext_) * kExt;
    // in-car mix
    double inL = 0;
    if (cabin) {
      double y = directLp_.tick(mono_[i] * 0.9) * kDirectGain * kPan;
      y *= vol;
      const double red = Reduction(std::fabs(y));
      env_ = red > env_ ? red + (env_ - red) * atk : red + (env_ - red) * rel;
      // a detonation briefly flattens the rest: the engine fades under it
      const double bp = blast_[i] * vol * kPopIn * kPan;
      popEnv_ = std::fabs(bp) > popEnv_ ? std::fabs(bp) : popEnv_ * popRel;
      inL = (y * GainDb(env_) * kMakeup) / (1 + 2.5 * popEnv_) + bp;
    }
    // outside: the sources go into their delay lines
    const int w2 = ((wp0 + i) & LM) * 2;
    stats.raw[0] += double(ex_[i]) * ex_[i]; stats.raw[1] += double(in_[i]) * in_[i]; stats.raw[2] += double(mech_[i]) * mech_[i]; stats.n++;
    line_[0][w2] = ex_[i] * 0.9f * kExtTrim; line_[0][w2 + 1] = bEx_[i] * kExtTrim;
    line_[1][w2] = in_[i] * 0.9f * kExtTrim; line_[1][w2 + 1] = bIn_[i] * kExtTrim;
    bodyLp_ += (ex_[i] - bodyLp_) * bodyA_[0];
    bodyHp_ += (bodyLp_ - bodyHp_) * bodyA_[1];
    line_[2][w2] = float((mech_[i] * kMechExt + (bodyLp_ - bodyHp_) * body) * 0.9) * kExtTrim; line_[2][w2 + 1] = 0;
    bufIn_[i] = inL;
    bufExt_[i] = ext_;
  }
  if (spat) taps(n, wp0, popLeft_ > 0);
  else std::fill(bufRin_, bufRin_ + n, 0.0);
  // the walls' first reflections: across the tunnel and back (left), twice across (right), the ceiling in between
  const int erD1 = std::clamp(int(2 * tunnelW_ / 343 * SR), 32, kEr - 2), erD2 = std::clamp(int(4 * tunnelW_ / 343 * SR), 64, kEr - 2);
  const int erD3 = std::clamp(int(3 * tunnelW_ / 343 * SR), 48, kEr - 2);
  const double erA = 1 - std::exp(-2 * kPi * 2500 / SR);  // concrete keeps the lows, the highs scatter
  for (int i = 0; i < n; i++) {
    const double inL = bufIn_[i], ext = bufExt_[i];
    double oL = inL, oR = inL;
    // in the car the cabin's sound feeds the tunnel too (vol is already in it)
    const double rin = bufRin_[i] * ext + (vol > 1e-6 ? inL / vol : 0.0) * (1 - ext) * kTunnelCabin * tunnel_;
    double eL = 0, eR = 0;
    if (tunnel_ > 0) {
      er_[size_t(erP_)] = float(rin);
      auto rd = [&](int d) { return double(er_[size_t((erP_ - d) & (kEr - 1))]); };
      const double a = rd(erD1), b = rd(erD2), c = rd(erD3);
      erLp_[0] += ((0.42 * a + 0.24 * c) - erLp_[0]) * erA;
      erLp_[1] += ((0.36 * b + 0.24 * c) - erLp_[1]) * erA;
      eL = erLp_[0] * kTunnelEr * tunnel_;
      eR = erLp_[1] * kTunnelEr * tunnel_;
      erP_ = (erP_ + 1) & (kEr - 1);
    }
    double fL = 0, fR = 0;
    if (reverb) {
      // a small reverb (4 lines, Hadamard, damped in the highs)
      float* f[4] = {fdn_[0].data(), fdn_[1].data(), fdn_[2].data(), fdn_[3].data()};
      const double f0 = f[0][fdnP_[0]], f1 = f[1][fdnP_[1]], f2 = f[2][fdnP_[2]], f3 = f[3][fdnP_[3]];
      const double rv = rin * revSend_;
      fdnLp_[0] += ((f0 + f1 + f2 + f3) * 0.5 * revG_[0] - fdnLp_[0]) * 0.35;
      fdnLp_[1] += ((f0 - f1 + f2 - f3) * 0.5 * revG_[1] - fdnLp_[1]) * 0.35;
      fdnLp_[2] += ((f0 + f1 - f2 - f3) * 0.5 * revG_[2] - fdnLp_[2]) * 0.35;
      fdnLp_[3] += ((f0 - f1 - f2 + f3) * 0.5 * revG_[3] - fdnLp_[3]) * 0.35;
      for (int j = 0; j < 4; j++) {
        f[j][fdnP_[j]] = float(fdnLp_[j] + rv);
        if (++fdnP_[j] >= kFdnLen[j]) fdnP_[j] = 0;
      }
      fL = (f0 - f2) * 0.7 + eL;
      fR = (f1 - f3) * 0.7 + eR;
    }
    if (spat) {
      double pL = bufPL_[i] + fL, pR = bufPR_[i] + fR, bL = bufBL_[i], bR = bufBR_[i];
      // linked stereo limiter, then the detonations on top
      const double agc = agcB0_ + ((agc_ - agcB0_) * i) / n;
      pL *= vol * agc;
      pR *= vol * agc;
      // the "TV microphone" gain lifts the detonations only half as much
      const double sa = std::sqrt(agc);
      bL *= sa;
      bR *= sa;
      const double red = Reduction(std::max(std::fabs(pL), std::fabs(pR)));
      envX_ = red > envX_ ? red + (envX_ - red) * atk : red + (envX_ - red) * relX;
      const double gk = GainDb(envX_) * kMakeup;
      stats.red += envX_;
      const double pbL = bL * vol * kPopEx, pbR = bR * vol * kPopEx;
      const double ap = std::max(std::fabs(pbL), std::fabs(pbR));
      popEnvX_ = ap > popEnvX_ ? ap : popEnvX_ * popRel;
      const double duck = 1 / (1 + 1.2 * popEnvX_);
      const double xL = pL * gk * duck + pbL, xR = pR * gk * duck + pbR;
      oL = inL * (1 - ext) + xL * ext;
      oR = inL * (1 - ext) + xR * ext;
    }
    if (tunnel_ > 0 && ext < 1) {  // in the car: the tunnel through the glass
      cabL_ += (fL - cabL_) * kCabLp;
      cabR_ += (fR - cabR_) * kCabLp;
      oL += cabL_ * vol * (1 - ext) * kTunnelInCar;
      oR += cabR_ * vol * (1 - ext) * kTunnelInCar;
    }
    stats.m++;
    stats.clip += std::fabs(oL) > 0.7;
    out[i * 2] = float(Clip(oL));
    out[i * 2 + 1] = float(Clip(oR));
  }
  wp_ = (wp0 + n) & LM;
}

}  // namespace re
