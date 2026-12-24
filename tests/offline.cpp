// Offline check of RenewedEngine (no game): a Sultan-like car accelerates from 0 under the game's thrust model,
// with our gearbox in front of it; the synth renders the run to a WAV and the steps go to a CSV.
//   RenewedEngineTest <data dir> <car>[:<exhaust part>] <out dir> [auto|manual|vanilla] [city]
// The car model is the game's (cTransmission::CalculateDriveAcceleration + a drag that gives its top speed), only
// to see the shift points, the revs and the synth's stability and cost; it is not GTA's whole physics.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/catalog.h"
#include "../src/gearbox.h"
#include "../src/render.h"
#include "grw/car_spec.h"
#include "grw/dsp.h"
#include "grw/engine_synth.h"
#include "grw/json.h"

namespace {

// the Sultan: 5 gears, acceleration 28, handling flags bit1 (k = 4); its top speed in the game is 169 km/h (the log)
// other cars: RE_CAR=gears,top speed in game (km/h),acceleration,k  (e.g. RE_CAR=4,136,24,3 for a muscle car)
int kGears = 5;
double kVmaxKmh = 169, kAcc = 28;
int kK = 4;

struct VGears { double maxV[7], up[7], down[7]; };
VGears InitGearRatios() {  // 0x6D0460, speeds in game units (km/h / 180)
  VGears g{};
  const double V = kVmaxKmh / 180, n = kGears;
  for (int i = 1; i <= kGears; i++) g.maxV[i] = V * 0.5 / n + i * (V - V * 0.5 / n) / n;
  g.maxV[0] = 0;
  for (int i = 1; i <= kGears; i++) {
    const double lo = i == 1 ? 0 : g.maxV[i - 1], d = g.maxV[i] - lo;
    g.up[i] = i == kGears ? V : lo + 0.6667 * d;
    const double lo2 = i >= 3 ? g.maxV[i - 2] : 0;
    g.down[i] = i == 1 ? -1 : lo2 + 0.42 * (g.maxV[i - 1] - lo2);
  }
  return g;
}
int VanillaGear(const VGears& g, int gear, double v) {  // speed bands with hysteresis, like the game
  if (gear < 1) gear = 1;
  while (gear < kGears && v > g.up[gear]) gear++;
  while (gear > 1 && v < g.down[gear]) gear--;
  return gear;
}
double Factor(int g, int n, int k) {
  const double x = std::max(0.0, 1.0 - double(g - 1) / double(n - 1));
  return 1 + k * x * x;
}

void WriteWav(const std::string& path, const std::vector<float>& s, int sr, int channels) {
  FILE* f = nullptr;
  if (fopen_s(&f, path.c_str(), "wb") || !f) return;
  std::vector<int16_t> pcm(s.size());
  for (size_t i = 0; i < s.size(); i++) pcm[i] = int16_t(std::clamp(s[i], -1.f, 1.f) * 32767);
  const uint32_t data = uint32_t(pcm.size() * 2), riff = 36 + data, fmt = 16, rate = uint32_t(sr), bps = rate * 2 * channels;
  const uint16_t pcmTag = 1, ch = uint16_t(channels), align = uint16_t(2 * channels), bits = 16;
  fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
  fwrite(&pcmTag, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&bps, 4, 1, f);
  fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
  fwrite(pcm.data(), 2, pcm.size(), f);
  fclose(f);
}

}  // namespace

void LogStdout(const char* fmt, ...) {
  va_list a;
  va_start(a, fmt);
  vprintf(fmt, a);
  va_end(a);
  printf("\n");
}

int main(int argc, char** argv) {
  if (argc < 4) {
    printf("usage: RenewedEngineTest <data dir> <car>[:<exhaust part>] <out dir> [auto|manual|vanilla] [city]\n"
           "  e.g. RenewedEngineTest data sultan:exh_a_s out\n");
    return 1;
  }
  grw::flushDenormals();  // as the audio thread
  // RE_STEEP: the exhaust waves' steepening, RE_JET: the tailpipe jet's level (1 = as set)
  if (getenv("RE_STEEP")) grw::EngineSynth::testSteep = atof(getenv("RE_STEEP"));
  if (getenv("RE_OLD")) grw::EngineSynth::oldSound = true;  // RE_OLD: 0.3.0's sound, for comparison
  if (getenv("RE_NOCYL")) grw::EngineSynth::drawnPuffs = true;  // RE_NOCYL: the drawn puffs, for comparison
  if (getenv("RE_JET")) grw::EngineSynth::testJet = atof(getenv("RE_JET"));
  if (getenv("RE_EDDY")) grw::EngineSynth::testEddy = atof(getenv("RE_EDDY"));  // the exhaust gas's turbulence (1 = as set)
  if (const char* c = getenv("RE_CAR")) {
    if (sscanf_s(c, "%d,%lf,%lf,%d", &kGears, &kVmaxKmh, &kAcc, &kK) != 4 || kGears < 2 || kGears > 6) {
      printf("RE_CAR must be gears,top speed,acceleration,k (2-6 gears)\n");
      return 1;
    }
  }
  // scenario: full (a full-throttle run, the default), city (part throttle), idle (idle, blips, idle)
  std::string mode = argc > 4 ? argv[4] : "full";
  if (mode == "auto") mode = "full";
  const bool city = mode == "city" || (argc > 5 && std::string(argv[5]) == "city");
  const bool popRun = mode == "pops";  // idle, a set of pops (energy x place) every 0.6 s
  const bool idleRun = mode == "idle" || popRun;
  const bool liftRun = mode == "lift";
  const bool driveRun = mode == "drive";  // as with a keyboard: full gas, lifts, brakings, full gas again in a high gear
  const bool limitRun = mode == "limit";  // handbrake + full throttle: 4 s on the rev limiter, then a lift  // full throttle through the gears, then a lift with light braking (revs falling)
  const std::string tag = city ? "city" : mode;
  const re::Catalog cat = re::LoadCatalog(argv[1], {}, {}, &LogStdout);
  std::string car = argv[2], part;
  if (const size_t c = car.find(':'); c != std::string::npos) part = car.substr(c + 1), car.resize(c);
  auto it = cat.vehicles.find(car);
  if (it == cat.vehicles.end()) { printf("car %s has no engine in the catalog\n", car.c_str()); return 1; }
  int prof = it->second.stock;
  if (!part.empty()) {
    auto p = it->second.parts.find(part);
    if (p == it->second.parts.end()) { printf("%s: no exhaust line for part %s\n", car.c_str(), part.c_str()); return 1; }
    prof = p->second;
  }
  const grw::CarSpec* sp = &cat.profiles[size_t(prof)];
  const std::string fileId = car + "_" + (part.empty() ? "stock" : part);
  printf("%s: profile %s (%s)\n", fileId.c_str(), sp->id.c_str(), sp->name.c_str());

  // gearbox as main.cpp sets it up
  const VGears gg = InitGearRatios();
  re::GearboxSpec gs;
  for (size_t i = 2; i < sp->gears.size(); i++) gs.ratios.push_back(sp->gears[i]);
  gs.reverse = std::fabs(sp->gears[0]);
  gs.wheelRadius = sp->wheelRadius;
  gs.idle = sp->idleRpm;
  gs.redline = sp->redlineRpm;
  gs.limiter = std::max(sp->limiterRpm, sp->redlineRpm + 50);
  // the car's own gearbox and the way it is driven
  re::ApplyTransmission(gs, cat.boxes[size_t(prof)], *sp);
  printf("gearbox: %s, shifts %.2f / %.2f s, slip %.2f, stall %.0f rpm\n",
         re::BoxName(gs.kind), gs.upTime, gs.downTime, gs.slip, gs.stall);
  printf("  style: up-shifts at %.0f-%.0f rpm, lock-up from gear %d, blip %d, %.0f rpm/s free at 4000 rpm (%.2f L, %.3f kg m2, hang %.1f)\n",
         gs.upLight * gs.redline, gs.upFull * gs.redline, gs.lockupGear, int(gs.blip), gs.revDrop, gs.displacement, gs.inertia, gs.hang);
  gs.finalDrive = sp->finalDrive;
  for (const auto& p : sp->torqueCurve) gs.torque.push_back({p[0], p[1]});
  gs.turbo = sp->turbo;
  gs.spoolStart = sp->turboSpool[0];
  gs.spoolRange = sp->turboSpool[1];
  gs.boostBar = sp->turboBoost;
  // RE_REAL=<mass kg>,<air drag of handling.cfg>,<grip m/s2>[,<slope m/s2>]: [RealisticGearbox], the engine's own push
  double realGrip = 8, realSlope = 0, realDrag = 2;
  if (const char* r = getenv("RE_REAL")) {
    gs.real = true;
    sscanf_s(r, "%lf,%lf,%lf,%lf", &gs.mass, &realDrag, &realGrip, &realSlope);
    gs.drag = realDrag * 0.0005;
    gs.realDrag = (gs.wheelRadius > 0 && gs.mass < 450 ? 0.27 : 0.42) / gs.mass;
  }
  re::GameGears game;
  game.n = kGears;
  game.k = kK;
  game.vmax = kVmaxKmh / 3.6;
  for (int g = 0; g <= kGears; g++) { game.maxV[g] = gg.maxV[g] * 50; game.up[g] = gg.up[g] * 50; }
  re::Gearbox box;
  box.setSpec(gs);
  const bool limTop = !(argc > 6 && std::string(argv[6]) == "nolimtop");
  const re::Calibration cal = box.calibrate(game, limTop, 0, getenv("RE_VANILLADRIVE") != nullptr);
  const int no = int(gs.ratios.size());
  printf("%s, gearbox %s: final drive %.2f x %.3f = %.2f, limiter in top gear at %.0f km/h, push scale %.3f\n",
         sp->id.c_str(), mode.c_str(), sp->finalDrive, cal.fdScale, cal.finalDrive, cal.limiterKmh, cal.forceK);
  printf("  our up-shifts (km/h):");
  for (int g = 1; g < no; g++) printf(" %.0f", 0.97 * gs.redline / box.wheelRpm(g, 1.0) * 3.6);
  printf("\n  game's up-shifts (km/h):");
  for (int g = 1; g < kGears; g++) printf(" %.0f", gg.up[g] * 180);
  printf("\n");

  const int sr = getenv("RE_SR") ? atoi(getenv("RE_SR")) : 48000;  // (the far cars run at 24000)
  LARGE_INTEGER qf, q0, q1;
  QueryPerformanceFrequency(&qf);
  QueryPerformanceCounter(&q0);
  grw::EngineSynth synth(*sp, sr, false, 1234);
  QueryPerformanceCounter(&q1);
  printf("synth init %.1f ms\n", double(q1.QuadPart - q0.QuadPart) * 1000 / double(qf.QuadPart));
  synth.logAfterfire = getenv("RE_AFLOG") != nullptr || popRun;  // RE_AFLOG: the pops (time, amplitude, zone) in a csv
  synth.popLegacy = getenv("RE_POPLEGACY") != nullptr;           // the old pop sound
  if (getenv("RE_TURBOGAIN")) synth.turboTestK = atof(getenv("RE_TURBOGAIN"));  // the turbo's sound gain
  if (getenv("RE_TBMASK") && synth.turboModelTest()) {  // the turbo's sound components, one gain each
    double* k = synth.turboModelTest()->testK;
    sscanf_s(getenv("RE_TBMASK"), "%lf,%lf,%lf,%lf,%lf", &k[0], &k[1], &k[2], &k[3], &k[4]);
  }
  FILE* tbLog = nullptr;  // RE_TBLOG: the turbo's state every 10 ms (shaft, boost, wastegate, compressor flow)
  if (getenv("RE_TBLOG") && synth.turboModel()) {
    fopen_s(&tbLog, (std::string(argv[3]) + "\\" + std::string(argv[2]) + "_" + mode + "_turbo.csv").c_str(), "w");
    if (tbLog) fprintf(tbLog, "t,rpm,throttle,shaft,shaft2,boostBar,gate,surgeFlow,egt,map,bov,tT,tC,tF\n");
  }
  double tbNext = 0;
  const bool telLog = getenv("RE_TELLOG") != nullptr;
  // RE_AIR=<air C>,<relative humidity 0..1>,<rain 0..1>,<head wind m/s>: the weather (default 20 C, 0.5, 0, 0)
  double airC = 20, airRh = 0.5, airRain = 0, airWind = 0;
  if (const char* a = getenv("RE_AIR")) sscanf_s(a, "%lf,%lf,%lf,%lf", &airC, &airRh, &airRain, &airWind);
  double telNext = 0;
  const bool cylLog = getenv("RE_CYLLOG") != nullptr;
  grw::EngineSynth::SatProbe satP;
  const bool satLog = getenv("RE_SATLOG") != nullptr;
  double satRed = 0, satClip = 0, satM = 0, satOut = 0;
  grw::EngineSynth::CylProbe cylP;
  double cylNext = 0.5;
  if (cylLog) { synth.probe = &cylP; printf("cyl idle %+.1f dB\n", synth.idleFixDb()); }
  synth.testMute = popRun && getenv("RE_POPONLY") != nullptr;     // only the pops
  synth.testTurboOnly = getenv("RE_TURBOONLY") != nullptr;          // only the turbo
  if (getenv("RE_WARM")) synth.setWarm(atof(getenv("RE_WARM")));  // RE_WARM=0: a cold start (air temperature), 1: hot
  // what is heard (RE_VIEW): ext = the chase camera 6 m behind, 1.6 m up (default), in = the in-car mix,
  // old = the synth's own mono mix as before the web render
  char viewBuf[16] = "ext";
  GetEnvironmentVariableA("RE_VIEW", viewBuf, sizeof(viewBuf));
  const std::string view = viewBuf[0] ? viewBuf : "ext";
  re::CarRender mix(sr);
  re::Pose pose;
  pose.exterior = view == "ext";
  if (const char* tw = getenv("RE_TUNNEL")) { pose.tunnel = 1; pose.tunnelW = atof(tw); }  // RE_TUNNEL=<walls, m>: in a tunnel
  pose.car = {0, 0, 0.5};
  pose.right = {1, 0, 0};
  pose.up = {0, 0, 1};
  pose.back = {0, -1, 0};
  pose.lis = {0, -6.0, 2.1};
  pose.lisRight = {1, 0, 0};
  pose.groundZ = 0;
  pose.src[0] = {0.45, -0.2, 2.2};   // exhaust, under the rear bumper on the right
  pose.src[1] = {0, 0.2, -1.8};      // intake
  pose.src[2] = {0, 0.1, -1.3};      // engine block
  const double volume = 0.6;         // RenewedEngine.ini Volume
  printf("view %s\n", view.c_str());

  // scenario (s): idle 1, full throttle to 22, lift 3, half throttle 4, full again (kickdown) 4, brake to 0
  const double tickDt = 1.0 / 30;  // Renewed120: 30 Hz logic
  const double total = popRun ? 11 : idleRun ? 10 : liftRun ? 13 : limitRun ? 9 : 48;
  const int blk = 120;
  const bool driveOnly = getenv("RE_DRIVEONLY") != nullptr;
  std::vector<float> wav;
  wav.reserve(size_t(total * sr));
  std::string csvPath = std::string(argv[3]) + "\\" + fileId + "_" + tag + ".csv";
  FILE* csv = nullptr;
  fopen_s(&csv, csvPath.c_str(), "w");
  if (csv) fprintf(csv, "t,kmh,gas,gear,gameGear,rpm,thrustMul,throttle,load,limiter,torque,boost,wheelRpm\n");
  double v = 0;  // game units per 1/50 s
  int vg = 1;
  double t = 0, nextTick = 0, t100 = -1, tick0 = 0;
  re::GearboxOut o;
  grw::EngineParams P, C;
  bool cInit = false;
  int lastShift = 0, gearPrinted = 0;
  double synthTime = 0;
  double peak = 0, sumsq = 0;
  bool bad = false;
  const double kTop = kVmaxKmh / 180;
  double vMaxSeen = 0, limTopT = 0;
  for (int i = 0; t < total; i++) {
    while (t >= nextTick) {
      const double tt = nextTick;
      double gas = 0, brake = 0;
      bool hb = false;
      if (popRun) {
        hb = true;
        const int k = int((tt - 1) / 0.6 + 1e-6);
        if (tt >= 1 && k < 16 && tt - 1 - k * 0.6 < tickDt * 0.99) {
          static const double E[4] = {0.03, 0.1, 0.3, 0.8}, X[4] = {0.08, 0.45, 0.8, 1};
          synth.testPop(E[k % 4], k / 4 == 3 ? 4 : 1, X[k / 4]);
        }
      } else if (idleRun) {  // idle, two blips in neutral (handbrake), idle
        if (tt > 4 && tt < 4.4) gas = 0.6, hb = true;
        else if (tt > 7 && tt < 7.25) gas = 1, hb = true;
      } else if (driveRun) {
        // away, lift 4 s, gas; lift and coast down, gas; brake to half the speed, gas; short lifts; coast to a stop
        static const double K[][2] = {{0.5, 0}, {9, 1}, {13, 0}, {15, 1}, {23, 0}, {26, 1}, {28.5, -0.5}, {32, 1}, {32.6, 0}, {34, 1}, {34.5, 0}, {36, 1}, {38, -1}, {39.5, 1}, {48, 0}};
        for (const auto& k : K) if (tt < k[0]) { if (k[1] >= 0) gas = k[1]; else brake = -k[1]; break; }
      } else if (limitRun) {
        hb = true;
        if (tt > 0.5 && tt < 5) gas = 1;
      } else if (liftRun) {
        if (tt < 0.5) gas = 0;
        else if (tt < 6) gas = 1;
        else if (tt < 12) brake = 0.25;
      } else if (city) {  // part throttle away, cruise, kickdown, lift, brake
        if (tt < 1) gas = 0;
        else if (tt < 14) gas = tt < 9 ? 0.35 : 0.2;
        else if (tt < 19) gas = 1;
        else if (tt < 24) gas = 0;
        else if (tt < 30) gas = 0.3;
        else if (tt < 34) brake = 0.6;
        else gas = 0;
      } else if (tt < 0.5) gas = 0;
      else if (tt < 3) gas = 1, hb = true;  // handbrake + gas: free revs to the limiter, then launch
      else if (tt < 30) gas = 1;
      else if (tt < 33) gas = 0;
      else if (tt < 37) gas = 0.45;
      else if (tt < 41) gas = 1;
      else brake = 1;
      const double ts = tickDt / 0.02;  // ms_fTimeStep
      vg = VanillaGear(gg, vg, v);
      re::GearboxIn in;
      in.dt = tickDt;
      in.v = v * 50;
      in.gas = gas;
      in.brake = brake;
      in.vanillaGear = vg;
      in.handbrake = hb;
      in.slope = realSlope;
      o = box.step(in);
      // the game's thrust: acc x gear factor x 0.4 x gas x step, tapering near the top speed of the gear
      double thrust = kAcc * Factor(vg, kGears, kK) * 0.4 * gas * ts * 0.00008;  // scale: game units, rough
      if (v > gg.maxV[vg] - 0.05) thrust *= std::max(0.0, (gg.maxV[vg] - v) / 0.05);
      if (v > kTop) thrust = 0;
      if (!getenv("RE_VANILLADRIVE")) thrust *= o.thrustMul;  // RE_VANILLADRIVE: the game's push left whole
      if (gs.real) {
        const double a = std::clamp(o.accel, -realGrip, realGrip) - realSlope;
        thrust = (v * 50 >= game.vmax ? 0 : a) * tickDt / 50 - gs.drag * v * v * 50 * tickDt;
        v += 0.00002 * ts + 0.00008 * (v / kTop) * (v / kTop) * ts;  // (taken off again below: the game's drag is above)
      }
      v += thrust;
      if (hb) v = 0;  // the handbrake holds the car
      // rolling + air: ~11 % of the top-gear push at the top speed (the game settles 1 km/h below it, as in the log)
      v -= (0.00002 + 0.00008 * (v / kTop) * (v / kTop)) * ts;
      vMaxSeen = std::max(vMaxSeen, v);
      if (o.limiter && o.gear == no) limTopT += tickDt;
      if (brake > 0) v -= 0.0035 * ts;
      if (driveRun && gas < 0.01) v -= (gs.real ? 1.3 : 2.4) * tickDt / 50;  // the game's rolling friction off the gas
      if (v < 0) v = 0;
      if (t100 < 0 && gas > 0.5 && v * 180 < 1) tick0 = tt;
      if (t100 < 0 && v * 180 >= 100 && tt > 1) t100 = tt - tick0;
      if (csv) fprintf(csv, "%.3f,%.1f,%.2f,%d,%d,%.0f,%.2f,%.2f,%.2f,%d,%.0f,%.2f,%.0f\n", tt, v * 180, gas, o.gear, vg, o.rpm,
                       o.thrustMul, o.throttle, o.load, int(o.limiter), o.torque, o.boost, box.wheelRpm(o.gear, v * 50));
      if (o.gear != gearPrinted) {
        printf("  t=%5.2f gear %d at %5.1f km/h, %4.0f rpm\n", tt, o.gear, v * 180, o.rpm);
        gearPrinted = o.gear;
      }
      if (o.shiftCount != lastShift) {
        lastShift = o.shiftCount;
        const double d = o.lastShiftTime;
        const double ped = gas;
        if (o.shiftKind == 2) { synth.gearboxEvent("sync", 1, d * 0.55); synth.gearboxEvent("clunk", 0.2 + 0.6 * ped, d + 0.03); }
        else if (o.shiftKind == 1) {
          if (o.flatShift > 0) synth.flatShift(o.flatShift);
          synth.gearboxEvent("dog", 0.6 + 0.4 * std::max(ped, o.lastShiftUp ? 0.0 : 0.6), d * 0.5);
          synth.gearboxEvent("clunk", 0.5 + 0.5 * ped, d);
        } else synth.gearboxEvent("clunk", 0.15 + 0.2 * ped, d * 0.6);
      }
      P.rpm = o.rpm; P.throttle = o.throttle; P.load = o.load; P.gload = o.load; P.gear = o.synthGear;
      P.outRev = o.outRev; P.limiter = o.limiter; P.speed = v * 50; P.turbo = o.turbo; P.ambient = 20;
      nextTick += tickDt;
    }
    if (driveOnly) { t += double(blk) / sr; continue; }  // RE_DRIVEONLY: no sound, only the csv
    const double kP = 1 - std::exp(-double(blk) / (0.012 * sr));
    if (!cInit) { C = P; cInit = true; }
    C.rpm += (P.rpm - C.rpm) * kP; C.throttle += (P.throttle - C.throttle) * kP; C.load += (P.load - C.load) * kP;
    C.outRev += (P.outRev - C.outRev) * kP; C.gload += (P.gload - C.gload) * kP;
    C.gear = P.gear; C.limiter = P.limiter; C.speed = P.speed; C.turbo = P.turbo; C.ambient = airC;
    C.humidity = airRh; C.rain = airRain; C.airSpeed = std::fabs(C.speed + airWind);  // RE_AIR: the wind head-on
    float buf[blk * 2];
    const bool satNow = satLog && C.throttle > 0.95 && C.rpm > 0.4 * sp->redlineRpm;  // RE_SATLOG: at full gas only
    synth.sat = satNow ? &satP : nullptr;
    const auto st0 = mix.stats;
    QueryPerformanceCounter(&q0);
    if (view == "old") {
      C.interior = 0;
      synth.process(buf, blk, C);
      for (int k = blk; k-- > 0;) buf[2 * k] = buf[2 * k + 1] = float(buf[k] * volume);
    } else {
      mix.render(synth, C, pose, volume, buf, blk);
    }
    QueryPerformanceCounter(&q1);
    if (satNow) { satRed += mix.stats.red - st0.red; satClip += mix.stats.clip - st0.clip; satM += mix.stats.m - st0.m; for (float x : buf) satOut += double(x) * x / 2; }
    synthTime += double(q1.QuadPart - q0.QuadPart) / double(qf.QuadPart);
    for (float x : buf) {
      if (!std::isfinite(x)) bad = true;
      peak = std::max(peak, double(std::fabs(x)));
      sumsq += double(x) * x;
      wav.push_back(x);
    }
    t += double(blk) / sr;
    if (cylLog && t >= cylNext) {  // RE_CYLLOG: the cylinders, every 0.5 s
      const auto& p = cylP;
      const double m = p.n ? p.evo / p.n : 0;
      if (p.n) printf("cyl %5.1f s %5.0f rpm thr %.2f: peak %5.1f bar, exhaust opens at %.2f +- %.2f bar, filling %.2f, burnt gas %.2f, wave %.2f..%.2f, crank %+.1f..%+.1f %% | exhaust %.3f intake %.3f mean wave %+.3f\n", t, C.rpm, C.throttle, p.pk / 1e5, m / 1e5,
                      std::sqrt(std::max(0.0, p.evo2 / p.n - m * m)) / 1e5, p.fill, p.res, p.qMin, p.qMax, 100 * p.kMin, 100 * p.kMax, std::sqrt(p.ex2 / p.k), std::sqrt(p.in2 / p.k), p.q1 / p.k);
      cylP = {};
      cylNext = t + 0.5;
    }
    if (telLog && t >= telNext) {  // RE_TELLOG: the telemetry panel's values every 0.5 s
      telNext = t + (atof(getenv("RE_TELLOG")) > 0 && atof(getenv("RE_TELLOG")) < 1 ? atof(getenv("RE_TELLOG")) : 0.5);
      printf("jet %.0f m/s, eddies %.1f | ", synth.jetSpeed(), synth.eddyBlur());
      const auto e = synth.telemetry();
      printf("tel %5.1f s  %5.0f rpm thr %3.0f%% load %+4.0f%% map %.2f | lim %d cut %d %.2f ret %.2f flat %d lam %.2f mis %d pops %d "
             "unb %.2f fl %d hot %.0f cat %.0f probe %.0f man %.0f housing %.0f | iat %.0f cool %.0f oil %.0f fan %.2f egt %.0f mid %.0f wall %.0f tip %.0f | "
             "tb %d %.0f rpm %.0f%% boost %+.2f/%.2f gate %.2f bov %.2f surge %.2f tin %.0f\n",
             t, e.rpm, e.throttle * 100, e.load * 100, e.manifoldBar, int(e.limiter), int(e.fuelCut), e.cutShare, e.retard,
             int(e.flatShift), e.lambda, e.misfires, e.pops, e.unburnt, int(e.flame), e.hottestC, e.th.catWallK - 273.15, e.th.probeK - 273.15, e.th.manWallK - 273.15, e.th.turbWallK - 273.15, e.th.iatC,
             e.th.coolantC, e.th.oilC, e.th.fan, e.th.egtK - 273.15, e.th.midK - 273.15, e.th.wallMidK - 273.15,
             e.th.tailK - 273.15, e.turbos, e.shaftRpm[0], e.shaftShare * 100, e.boostBar, e.boostTarget, e.gate, e.bov,
             e.surge, e.turbineC);
    }
    if (tbLog && t >= tbNext) {
      const grw::Turbo* tb = synth.turboModel();
      fprintf(tbLog, "%.3f,%.0f,%.2f,%.3f,%.3f,%.3f,%.2f,%.2f,%.0f,%.2f,%.2f,%.4f,%.4f,%.4f\n", t, C.rpm, C.throttle, tb->shaft(), tb->shaft2(), tb->boostBar(), tb->gate(), tb->surgeFlow(), tb->egt(), tb->mapIn(), tb->bovOpen(), tb->dbgT, tb->dbgC, tb->dbgF);
      tbNext += 0.01;
    }
  }
  if (tbLog) fclose(tbLog);
  if (csv) fclose(csv);
  if (satLog && satP.n > 0)
    printf("sat: in rms %.2f peak %.2f, over %.1f %%, distortion %.1f dB | limiter %.1f dB, clip %.2f %% | out %.1f dBFS\n", std::sqrt(satP.in2 / satP.n), satP.peak,
           100 * satP.over / satP.n, 10 * std::log10(satP.err2 / satP.in2 + 1e-9), satRed / satM, 100 * satClip / satM, 10 * std::log10(satOut / satM + 1e-12));
  if (mix.stats.n > 0) {
    const char* names[3] = {"exhaust", "intake", "block"};
    printf("sources (rms, synth -> heard on the left, before the limiter):");
    for (int k = 0; k < 3; k++)
      printf("  %s %.3f -> %.3f", names[k], std::sqrt(mix.stats.raw[k] / mix.stats.n), std::sqrt(mix.stats.heard[k] / mix.stats.n));
    printf("\n");
  }
  if (synth.logAfterfire) {
    int n[3] = {0, 0, 0};
    FILE* af = fopen((std::string(argv[3]) + "\\" + fileId + "_" + tag + "_pops.csv").c_str(), "w");
    if (af) fprintf(af, "t,amp,zone,energy\n");
    for (const auto& e : synth.afLog) {
      n[e.amp > 0.3 ? 2 : e.amp > 0.1 ? 1 : 0]++;
      if (af) fprintf(af, "%.4f,%.3f,%d,%.4f\n", e.t, e.amp, e.zone, e.energy);
    }
    if (af) fclose(af);
    printf("pops: %d small (< 0.1), %d medium, %d big (> 0.3); flames out of the tip: %d\n", n[0], n[1], n[2], synth.flames());
  }
  WriteWav(std::string(argv[3]) + "\\" + fileId + "_" + tag + "_" + view + ".wav", wav, sr, 2);
  printf("top %.1f km/h, %.1f s on the limiter in top gear; 0-100 km/h %.2f s; synth cost %.2f %% of a core (32-bit); peak %.2f, rms %.3f, %s\n", vMaxSeen * 180, limTopT, t100,
         100 * synthTime / total, peak, std::sqrt(sumsq / double(wav.size())), bad ? "NaN/Inf FOUND" : "finite");
  return bad ? 2 : 0;
}
