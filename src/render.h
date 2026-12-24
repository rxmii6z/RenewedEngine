// What the player hears of the synth, ported from the web demo's CarAudioRender (src/client/audio/carAudio.ts):
//  - from inside (bonnet / bumper view): the synth's in-car mix, a gentle low-pass, a limiter (-4 dB, 10:1) with make-up,
//    the detonations on top (they briefly duck the engine);
//  - from outside: three sources (exhaust, intake, engine block), placed the game's way rather than the demo's (the
//    user found the demo's exterior unnatural in game): one 1/r distance for the car, no Doppler, no ground reflection,
//    the intake lifted as in the car; each source keeps its side (pan + interaural delay) and a mild directivity; then
//    the demo's small reverb, linked stereo limiter and detonations on top.
// The demo's tyre, road, wind and impact noises are left to the game, and so are its ray-traced echoes (no acoustic
// scene here).
#pragma once
#include <vector>

namespace grw {
class EngineSynth;
struct EngineParams;
}

namespace re {

struct V3 {
  double x = 0, y = 0, z = 0;
};

/** where the car and the listener are, in the game's world (metres, z up) */
struct Pose {
  bool exterior = false;
  V3 car;                                                      // the car's origin
  V3 right{1, 0, 0}, up{0, 0, 1}, back{0, -1, 0};              // its axes
  V3 lis;                                                      // the camera
  V3 lisRight{1, 0, 0};                                        // the camera's right
  double groundZ = 0;                                          // the ground under the car
  V3 src[3];                                                   // exhaust, intake, engine block: car frame (right, up, back)
  V3 inAxis{0, 0, -1};                                         // where the intake opens, car frame
  double occl = 0;                                             // 0 in view of the camera, 1 behind the scenery
  double tunnel = 0, tunnelW = 10;                             // the camera in a tunnel (0..1), the distance to its walls (m)
};

class CarRender {
 public:
  static constexpr int kMaxBlock = 128;
  explicit CarRender(double sampleRate);
  /** a new car or a cut: the paths start again */
  void reset();
  /** renders n <= kMaxBlock stereo frames (interleaved) from the smoothed parameters P (its interior is set here) */
  void render(grw::EngineSynth& eng, grw::EngineParams& P, const Pose& pose, double volume, float* out, int n);
  /** level check (offline test): sum of squares per source, as the synth gives it and as it is heard */
  struct Stats { double raw[3] = {}, heard[3] = {}; double n = 0, red = 0, clip = 0, m = 0; } stats;

 private:
  static constexpr int kSrc = 3, kTaps = 1, kN = kSrc * kTaps, kLine = 1 << 10;
  struct Geo {
    double gain[kN] = {}, gl[kN], gr[kN], itd[kN] = {}, lp[kN];
    bool jump[kN] = {};
    double rev = 0, revT = 1, agc = 1;
  };
  struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    void lowpass(double f, double qDb, double sr);
    double tick(double x);
  };
  void computeGeo(const Pose& pose);
  void taps(int n, int wp0, bool pops);

  double sr_;
  Geo g_;
  bool havePose_ = false, lastExterior_ = false;
  V3 lastCar_, lastLis_;
  double interior_ = 1, extT_ = 0, ext_ = 0;
  Biquad directLp_;
  double env_ = 0, envX_ = 0, popEnv_ = 0, popEnvX_ = 0;
  std::vector<float> line_[kSrc];
  int wp_ = 0;
  double thrNow_ = 0;  // the throttle now (0..1 over the first half of the pedal): the intake's level outside
  double bodyLp_ = 0, bodyHp_ = 0, bodyA_[2] = {1, 0}, bodyId_ = -1, bodyK_ = 0.4;  // the block's share of the combustion (band-pass)
  int popLeft_ = 0;  // samples during which a detonation is still in the paths
  double sG_[kN] = {}, sGl_[kN], sGr_[kN], sItd_[kN] = {}, sLp_[kN];
  double zl_[kN] = {}, zr_[kN] = {}, bl_[kN] = {}, br_[kN] = {}, bl2_[kN] = {}, br2_[kN] = {};
  double rG0_[kN] = {}, rDg_[kN] = {}, rGl0_[kN] = {}, rDgl_[kN] = {}, rGr0_[kN] = {}, rDgr_[kN] = {};
  double rLp0_[kN] = {}, rDlp_[kN] = {}, rItd0_[kN] = {}, rDitd_[kN] = {};
  bool rOn_[kN] = {};
  double tunnel_ = 0, tunnelW_ = 10;  // the tunnel around the camera (eased) and its walls' distance
  std::vector<float> er_;             // the walls' first reflections (a delay line)
  int erP_ = 0;
  double erLp_[2] = {}, cabL_ = 0, cabR_ = 0, kCabLp = 0.1;
  std::vector<float> fdn_[4];
  int fdnP_[4] = {};
  double fdnLp_[4] = {}, revG_[4] = {}, revSend_ = 0;
  double agc_ = 1, agcB0_ = 1;
  float mono_[kMaxBlock], blast_[kMaxBlock], ex_[kMaxBlock], in_[kMaxBlock], mech_[kMaxBlock], bEx_[kMaxBlock], bIn_[kMaxBlock];
  double bufIn_[kMaxBlock], bufExt_[kMaxBlock], bufPL_[kMaxBlock], bufPR_[kMaxBlock], bufBL_[kMaxBlock], bufBR_[kMaxBlock],
      bufRin_[kMaxBlock];
};

}  // namespace re
