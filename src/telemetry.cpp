// RenewedEngine: the telemetry panel (see telemetry.h). Drawn with CFont and CSprite2d::DrawRect (GTA SA 1.0 US).
#include "telemetry.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace re {
namespace {

constexpr uintptr_t kScreenW = 0xC17044, kScreenH = 0xC17048;  // RsGlobal.maximumWidth / maximumHeight

struct CRect { float left, bottom, right, top; };
template <class F> F* Fn(uintptr_t a) { return reinterpret_cast<F*>(a); }
auto DrawRect        = Fn<void __cdecl(const CRect&, const uint32_t&)>(0x727B60);  // CSprite2d::DrawRect
auto PrintString     = Fn<void __cdecl(float, float, const char*)>(0x71A700);       // CFont::PrintString
auto SetScale        = Fn<void __cdecl(float, float)>(0x719380);
auto SetColor        = Fn<void __cdecl(uint32_t)>(0x719430);
auto SetDropColor    = Fn<void __cdecl(uint32_t)>(0x719510);
auto SetEdge         = Fn<void __cdecl(int8_t)>(0x719590);
auto SetOrientation  = Fn<void __cdecl(uint8_t)>(0x719610);
auto SetJustify      = Fn<void __cdecl(bool)>(0x719600);
auto SetCentreSize   = Fn<void __cdecl(float)>(0x7194E0);
auto SetWrapx        = Fn<void __cdecl(float)>(0x7194D0);
auto SetFontStyle    = Fn<void __cdecl(uint8_t)>(0x719490);
auto SetProportional = Fn<void __cdecl(bool)>(0x7195B0);
auto SetBackground   = Fn<void __cdecl(bool, bool)>(0x7195C0);

constexpr uint32_t Rgba(int r, int g, int b, int a = 255) {
  return uint32_t(r) | uint32_t(g) << 8 | uint32_t(b) << 16 | uint32_t(a) << 24;
}
const uint32_t kHead = Rgba(255, 210, 90), kLabel = Rgba(175, 175, 175), kValue = Rgba(255, 255, 255),
               kWarm = Rgba(255, 170, 60), kHot = Rgba(255, 80, 60), kCool = Rgba(110, 190, 255), kDim = Rgba(120, 120, 120);

float W() { return float(*reinterpret_cast<const int*>(kScreenW)); }
float H() { return float(*reinterpret_cast<const int*>(kScreenH)); }
float SX(float v) { return v * W() / 640.0f; }
float SY(float v) { return v * H() / 448.0f; }

void Rect(float x1, float y1, float x2, float y2, uint32_t c) { DrawRect(CRect{x1, y2, x2, y1}, c); }

// align: 0 centre, 1 left, 2 right
void Text(float x, float y, const char* s, float size, uint32_t color, uint8_t align) {
  SetBackground(false, false);
  SetProportional(true);
  SetJustify(false);
  SetFontStyle(1);  // the subtitles' font
  SetScale(SX(size * 0.36f), SY(size));  // narrower than the game's subtitles: a table, not a sentence
  SetOrientation(align);
  SetWrapx(W());
  SetCentreSize(W());
  SetEdge(1);
  SetDropColor(Rgba(0, 0, 0, 255));
  SetColor(color);
  PrintString(x, y, s);
}

struct Row {
  std::string label, value;
  uint32_t color = kValue;
  bool head = false;
};

std::string F(const char* fmt, ...) {
  char b[96];
  va_list a;
  va_start(a, fmt);
  vsnprintf(b, sizeof b, fmt, a);
  va_end(a);
  return b;
}

uint32_t TempColor(double c, double warm, double hot) { return c >= hot ? kHot : c >= warm ? kWarm : kValue; }

const char* LimiterName(int k) {
  switch (k) {
    case 0: return "hard cut";
    case 2: return "ignition cut";
    case 3: return "soft cut";
    case 4: return "governor";
    default: return "fuel cut";
  }
}

}  // namespace

bool TelemetryKey(int vk) {
  static bool down[256];
  DWORD pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &pid);
  const bool now = pid == GetCurrentProcessId() && (GetAsyncKeyState(vk) & 0x8000);
  const bool pressed = now && !down[vk & 0xFF];
  down[vk & 0xFF] = now;
  return pressed;
}

void TelemetryDraw(const EngineTelemetry& tel, const GameTelemetry& g, float scale) {
  const grw::EngineSynth::Telemetry& e = tel.e;
  std::vector<Row> a, b;  // two columns
  auto head = [](std::vector<Row>& v, const std::string& s) { v.push_back({s, "", kHead, true}); };
  auto row = [](std::vector<Row>& v, const std::string& l, const std::string& val, uint32_t c = kValue) {
    v.push_back({l, val, c, false});
  };

  // ---- engine
  head(a, "ENGINE  " + g.engine);
  row(a, "Revs", F("%.0f / %.0f rpm", e.rpm, e.redline), e.rpm > e.redline ? kWarm : kValue);
  row(a, "Limiter", std::string(e.limiter ? "ON (" : "off (") + LimiterName(e.limiterKind) + ")", e.limiter ? kHot : kDim);
  row(a, "Throttle", F("%.0f %%", e.throttle * 100));
  row(a, "Load", F("%+.0f %%", e.load * 100), e.load < 0 ? kCool : kValue);
  row(a, "Manifold", F("%.2f bar abs", e.manifoldBar));
  if (e.diesel) row(a, "Fuel", e.fuelCut ? "cut (overrun)" : "injecting", e.fuelCut ? kCool : kValue);
  else row(a, "Fuel", e.fuelCut ? "cut (overrun)" : e.cutShare > 0.01 ? F("%.0f %% charges cut", e.cutShare * 100) : "injecting",
           e.fuelCut || e.cutShare > 0.01 ? kCool : kValue);
  if (!e.diesel)
    row(a, "Ignition", e.flatShift ? "cut (flat shift)" : e.retard > 0.05 ? F("retarded %.0f %%", e.retard * 100) : "normal",
        e.flatShift ? kWarm : kValue);
  if (e.afterfire) {
    row(a, "Lambda", e.lambda > 20 ? std::string("air only") : F("%.2f", e.lambda),
        e.lambda < 0.9 ? kWarm : e.lambda > 1.3 && e.lambda < 20 ? kCool : kValue);
    row(a, "Misfires", F("%d", e.misfires));
    row(a, "Pops", F("%d", e.pops));
  }
  if (e.hasVtec) row(a, "VTEC", e.vtec ? "on" : "off", e.vtec ? kWarm : kValue);
  if (e.diesel) row(a, "Knock", F("%.0f %%", std::min(1.0, e.knock) * 100));

  // ---- intake and cooling
  head(a, "INTAKE / COOLING");
  row(a, "Weather", g.weather, kDim);
  row(a, "Outside", F("%.0f C, %.0f %% RH", g.airC, g.humidity * 100), g.airC > 35 ? kWarm : g.airC < 10 ? kCool : kValue);
  if (g.rain > 0.02) row(a, "Rain", F("%.0f %%", g.rain * 100), kCool);
  row(a, "Airflow", F("%.0f km/h (wind %.0f)", g.airSpeed * 3.6, g.wind * 3.6));
  row(a, "Intake air", F("%.0f C", e.th.iatC), TempColor(e.th.iatC, 55, 75));
  row(a, "Coolant", F("%.0f C", e.th.coolantC), e.th.coolantC < 60 ? kCool : TempColor(e.th.coolantC, 100, 110));
  row(a, "Oil", F("%.0f C", e.th.oilC), e.th.oilC < 60 ? kCool : TempColor(e.th.oilC, 120, 135));
  row(a, "Fan", e.th.fan > 0.02 ? F("%.0f %%", e.th.fan * 100) : std::string("off"));

  // ---- gearbox
  head(a, "GEARBOX");
  row(a, "Gear", (g.gear < 0 ? std::string("R") : g.gear == 0 ? std::string("N") : F("%d", g.gear)) + F(" of %d", g.gears) +
                     (g.shifting ? "  shifting" : ""), g.shifting ? kWarm : kValue);
  row(a, "Speed", F("%.0f km/h", g.kmh));
  row(a, "Torque", F("%.0f Nm", g.torque));
  if (g.lockup > 0.01 && g.lockup < 0.99) row(a, "Lock-up", F("%.0f %%", g.lockup * 100));
  if (g.real) row(a, "Push", F("%+.2f g (real)", g.accel / 9.81));
  else if (!g.vanillaDrive) row(a, "Push", F("x%.2f the game's", g.thrustMul));

  // ---- turbo
  if (e.turbo) {
    head(b, e.turbos > 1 ? "TURBOS" : "TURBO");
    row(b, "Shaft", F("%.0fk rpm (%.0f %%)", e.shaftRpm[0] / 1000, e.shaftShare * 100));
    if (e.turbos > 1) row(b, "Shaft 2", F("%.0fk rpm", e.shaftRpm[1] / 1000));
    row(b, "Boost", F("%+.2f bar", e.boostBar), e.boostTarget > 0 && e.boostBar > e.boostTarget * 1.1 ? kWarm : kValue);
    if (e.boostTarget > 0) row(b, "Target", F("%.2f bar", e.boostTarget), kDim);
    row(b, "Wastegate", F("%.0f %% open", e.gate * 100));
    if (e.hasValve)
      row(b, "Blow-off", e.bov > 0.05 ? F("open %.0f %%", e.bov * 100) : std::string("shut"), e.bov > 0.05 ? kWarm : kValue);
    if (e.surge < 0) row(b, "Compressor", "SURGE", kHot);
    else if (e.surge < 1) row(b, "Compressor", "near surge", kWarm);
    else row(b, "Compressor", F("%.1f x surge", std::min(e.surge, 99.0)));
    if (e.th.turbWallK > 0) row(b, "Housing", F("%.0f C", e.th.turbWallK - 273.15), TempColor(e.th.turbWallK - 273.15, 700, 850));
  }

  // ---- exhaust: what a probe and the metal read (the gas at the valve changes within a few cycles)
  head(b, "EXHAUST  " + g.line);
  row(b, "EGT probe", F("%.0f C", e.th.probeK - 273.15), TempColor(e.th.probeK - 273.15, 850, 950));
  row(b, "Valve gas", F("%.0f C", e.th.egtK - 273.15), kDim);
  if (e.th.manWallK > 0) row(b, "Manifold", F("%.0f C", e.th.manWallK - 273.15), TempColor(e.th.manWallK - 273.15, 600, 750));
  row(b, "Mid pipe", F("%.0f C", e.th.wallMidK - 273.15), TempColor(e.th.wallMidK - 273.15, 600, 750));
  if (e.th.catWallK > 0)
    row(b, "Catalyst", F("%.0f C %s", e.th.catWallK - 273.15, e.th.catWallK > 560 ? "lit" : "cold"), e.th.catWallK > 560 ? kValue : kCool);
  row(b, "Tip gas", F("%.0f C", e.th.tailK - 273.15));
  if (e.afterfire) {
    // the flame's peak, held a moment (a flame lasts milliseconds)
    static double hold = 0;
    static ULONGLONG last = 0;
    const ULONGLONG now = GetTickCount64();
    hold = std::max(e.hottestC, hold - 400.0 * double(now - last) / 1000.0);
    last = now;
    row(b, "Unburnt", F("%.2f charges", e.unburnt), e.unburnt > 0.3 ? kWarm : kValue);
    row(b, "Flame", e.flame ? "burning" : "none", e.flame ? kHot : kValue);
    row(b, "Flame peak", F("%.0f C", hold), TempColor(hold, 900, 1100));
  }
  head(b, "SYNTH");
  row(b, "Cost", F("%.1f %% of a core", g.cpu), kDim);  // all the voices
  row(b, "Voices", F("%d", g.voices), kDim);

  // ---- draw: two columns at the top left, on a dark panel; labels, then the values in a column of their own
  const float k = std::max(0.5f, std::min(2.0f, scale));
  const float size = 0.5f * k, step = SY(8.5f * k), colW = SX(122 * k), valX = SX(50 * k), gap = SX(8 * k);
  const float x0 = SX(6), y0 = SY(10);
  const size_t n = std::max(a.size(), b.size());
  Rect(x0 - SX(3), y0 - SY(3), x0 + 2 * colW + gap + SX(3), y0 + step * float(n) + SY(3), Rgba(0, 0, 0, 150));
  auto col = [&](const std::vector<Row>& v, float x) {
    float y = y0;
    for (const Row& r : v) {
      if (r.head) Text(x, y, r.label.c_str(), size, r.color, 1);
      else {
        Text(x + SX(3 * k), y, r.label.c_str(), size, kLabel, 1);
        Text(x + valX, y, r.value.c_str(), size, r.color, 1);
      }
      y += step;
    }
  };
  col(a, x0);
  col(b, x0 + colW + gap);
}

}  // namespace re
