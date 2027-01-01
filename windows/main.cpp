// RenewedEngine: procedural engine sounds and gearboxes for GTA San Andreas 1.0 US.
//  - sound: a physical engine synth (core/synth), rendered on its own XAudio2 thread; the game's own engine sounds of
//    those cars are muted (horn, radio, tyres, crashes, doors stay vanilla). The engine comes from the catalog
//    (RenewedEngine\<pack>\engines.json, exhausts.json, vehicles.json); the exhaust tuning part fitted picks the exhaust line.
//  - gearbox: it only listens by default (the game's push is left whole) and gives the synth its gear and revs. With
//    [RealisticGearbox] Enabled=1 the player's car is pushed by its engine's torque. AI driving is never touched.
// Every address is for gta_sa.exe 1.0 US.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "audio.h"
#include "catalog.h"
#include "gearbox.h"
#include "telemetry.h"
#include "grw/car_spec.h"
#include "grw/json.h"

namespace {

// ---- log, ini ----------------------------------------------------------------------------------------------------
HMODULE g_self = nullptr;
std::wstring g_base;  // full path of the .asi without its extension: the ini, the log and the data sit next to it
bool g_log = true;
std::mutex g_logM;
void Log(const char* fmt, ...) {
  if (!g_log) return;
  std::lock_guard<std::mutex> lk(g_logM);
  FILE* f = nullptr;
  if (_wfopen_s(&f, (g_base + L".log").c_str(), L"a") != 0 || !f) return;
  SYSTEMTIME t;
  GetLocalTime(&t);
  fprintf(f, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
  va_list a;
  va_start(a, fmt);
  vfprintf(f, fmt, a);
  va_end(a);
  fputc('\n', f);
  fclose(f);
}
std::wstring IniPath() { return g_base + L".ini"; }
std::wstring IniStr(const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
  wchar_t buf[256];
  GetPrivateProfileStringW(sec, key, def, buf, 256, IniPath().c_str());
  std::wstring s = buf;
  const size_t c = s.find(L';');  // a comment after the value
  if (c != std::wstring::npos) s.resize(c);
  while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back();
  return s;
}
bool IniBool(const wchar_t* sec, const wchar_t* key, bool def) { return GetPrivateProfileIntW(sec, key, def, IniPath().c_str()) != 0; }
double IniNum(const wchar_t* sec, const wchar_t* key, double def, double lo, double hi) {
  const std::wstring s = IniStr(sec, key, L"");
  if (s.empty()) return def;
  const double v = wcstod(s.c_str(), nullptr);
  return v < lo ? lo : v > hi ? hi : v;
}
std::string Narrow(const std::wstring& w) {
  std::string s;
  for (wchar_t c : w) s += c < 128 ? char(c) : '?';
  return s;
}
std::string Lower(std::string s) {
  for (char& c : s) c = char(tolower(static_cast<unsigned char>(c)));
  return s;
}
// the full path of a module (the exe, this .asi), however long
std::wstring ModulePath(HMODULE module) {
  std::wstring path(MAX_PATH, L'\0');
  DWORD n;
  while ((n = GetModuleFileNameW(module, path.data(), DWORD(path.size()))) >= path.size()) path.resize(path.size() * 2);
  path.resize(n);
  return path;
}

// ---- the game ------------------------------------------------------------------------------------------------------
template <class T> T& At(const void* base, int off) { return *reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(base) + off); }
template <class T> T& Mem(uintptr_t a) { return *reinterpret_cast<T*>(a); }

using FindPlayerVehicleFn = uint8_t*(__cdecl*)(int, bool);
const auto FindPlayerVehicle = reinterpret_cast<FindPlayerVehicleFn>(0x56E0D0);
void* PlayerPed() { return Mem<void*>(0xB7CD98); }               // CWorld::Players[0].m_pPed
float TimeStep() { return Mem<float>(0xB7CB5C); }                 // CTimer::ms_fTimeStep (1 = 1/50 s)
constexpr uintptr_t ADDR_Camera = 0xB6F028;                       // TheCamera
constexpr uintptr_t ADDR_AudioHw = 0xB5F8B8;                      // AEAudioHardware: +0x414 SFX master, +0x418 SFX fader
// CVehicle
constexpr int kVehSize = 0xA18;  // a place of the vehicle pool
constexpr int V_Model = 0x22, V_Matrix = 0x14, V_Audio = 0x138, V_Handling = 0x384, V_Flags = 0x428, V_Driver = 0x460,
              V_Brake = 0x4A0, V_Gear = 0x4B4, V_AirResistance = 0x98, V_Steer = 0x494, V_WheelState = 0x858;
// CAEVehicleAudioEntity: 12 engine sounds {int index; CAESound* sound} from +0xE4
constexpr int AE_EngineSounds = 0xE4;
// (layout as reversed by gta-reversed) state: 3 = accelerating, 5 = cruising; the audio gear counts from 0
constexpr int AE_State = 0xA9, AE_AudioGear = 0xAA, AE_SoundAccel = 4, S_PlayTime = 0x5C, S_Length = 0x70;
// CAESound
constexpr int S_Entity = 0x4, S_Slot = 0x0, S_Sfx = 0x2, S_FinalVolume = 0x60;

bool GameSilent() {
  return Mem<int>(0xC8D4C0) != 9 || Mem<uint8_t>(0xBA67A4) || Mem<uint8_t>(0xB7CB49) || Mem<uint8_t>(0xB7CB48);
}
float GameSfxVolume() {
  const float m = Mem<float>(ADDR_AudioHw + 0x414), f = Mem<float>(ADDR_AudioHw + 0x418);
  const float v = m * f;
  return v < 0 ? 0 : v > 1.5f ? 1.5f : v;
}
int CamMode() {
  const uint8_t active = Mem<uint8_t>(ADDR_Camera + 0x59);
  return Mem<uint16_t>(ADDR_Camera + 0x174 + active * 0x238 + 0xC);
}

// The vehicle pool: read again each time, limit adjusters make it bigger. Null until the game has made it
struct Pool { uint8_t* objects; int8_t* used; int size; int firstFree; };  // used < 0: a free place
const Pool* VehiclePool() {
  const Pool* p = Mem<const Pool*>(0xB74494);
  return p && p->objects && p->used && p->size > 0 ? p : nullptr;
}
bool InPool(const Pool& p, const uint8_t* veh) {
  const ptrdiff_t off = veh - p.objects;
  return off >= 0 && off % kVehSize == 0 && off / kVehSize < p.size && p.used[off / kVehSize] >= 0;
}
// CModelInfo::ms_modelInfoPtrs (0xA9B0C8): a limit adjuster moves it, so its address is read from an instruction of the
// game that uses it (0x403DA4: mov eax, [eax*4 + table])
uint8_t* const* ModelTable() {
  static uint8_t* const* const table = [] {
    const auto* p = reinterpret_cast<const uint8_t*>(0x403DA4);
    const bool known = p[0] == 0x8B && p[1] == 0x04 && p[2] == 0x85;
    return known ? Mem<uint8_t* const*>(0x403DA7) : reinterpret_cast<uint8_t* const*>(0xA9B0C8);
  }();
  return table;
}
uint8_t* ModelInfo(int model) { return model >= 0 ? ModelTable()[model] : nullptr; }

// ---- hooks -------------------------------------------------------------------------------------------------------
// file name of the module holding this address, for the log
std::string OwnerOf(uintptr_t at) {
  HMODULE m = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<const wchar_t*>(at), &m))
    return "code made in memory";
  const std::wstring path = ModulePath(m);
  return Narrow(path.substr(path.find_last_of(L'\\') + 1));
}
bool Write(uintptr_t at, const void* data, size_t size) {
  auto* p = reinterpret_cast<void*>(at);
  DWORD old;
  if (!VirtualProtect(p, size, PAGE_EXECUTE_READWRITE, &old)) return false;
  std::memcpy(p, data, size);
  VirtualProtect(p, size, old, &old);
  FlushInstructionCache(GetCurrentProcess(), p, size);
  return true;
}
// points a call of the game at our function. If another mod already did, orig is that mod's function: both run
template <class Fn, class Hook>
bool HookCall(const char* what, uintptr_t site, Hook hook, Fn& orig, uintptr_t expected) {
  const auto* p = reinterpret_cast<const uint8_t*>(site);
  if (p[0] != 0xE8) {
    Log("hook %s (%08X): no call there (%02X), changed by another mod: skipped", what, unsigned(site), p[0]);
    return false;
  }
  const uintptr_t target = site + 5 + *reinterpret_cast<const int32_t*>(p + 1);
  if (target != expected) Log("hook %s (%08X): already used by %s, both will run", what, unsigned(site), OwnerOf(target).c_str());
  orig = reinterpret_cast<Fn>(target);
  const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(hook) - (site + 5));
  const bool ok = Write(site + 1, &rel, 4);
  Log("hook %s: %s", what, ok ? "on" : "FAILED");
  return ok;
}
uint32_t ExeSignature() {
  __try { return *reinterpret_cast<const uint32_t*>(0x82457C); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// ---- settings ----------------------------------------------------------------------------------------------------
double g_volume = 0.6, g_fdScale = 0;
// [RealisticGearbox]: the player's car is pushed by its engine's torque through its own gearing, over its own weight
bool g_realDrive = false, g_realBrake = true;
double g_realPower = 1;
bool g_vanillaDrive = true;  // [Gearbox] VanillaDriving: the game's push left whole, the gearbox only gives the sound
bool g_tunnelOn = true;     // [RenewedEngine] TunnelEcho: the echo of a tunnel around the camera
bool g_occludeGame = true;  // [Traffic] OccludeGameSounds: the game's sounds of a hidden car are made quieter too
bool g_muteVanilla = true;
bool g_syncShifts = true;  // [Gearbox] SyncShifts: shift when the game does
re::Catalog g_cat;
std::vector<grw::CarSpec>& g_profiles = g_cat.profiles;
std::map<int, const re::CatalogVehicle*> g_modelCar;  // model id -> its catalog entry
std::map<int, std::string> g_exhaustParts;            // exhaust part model id -> name (exh_*)
int g_exhaustSlot = -2;                               // the game's upgrade slot of exhausts (-2: not read yet)

std::string Trim(std::string s) {
  const size_t c = s.find_first_of(";#");
  if (c != std::string::npos) s.resize(c);
  while (!s.empty() && isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
  while (!s.empty() && isspace(static_cast<unsigned char>(s.front()))) s.erase(0, 1);
  return s;
}
// the lines of a file of the game (from the exe's folder; comments cut, blank lines skipped)
std::vector<std::string> DataLines(const wchar_t* rel) {
  std::vector<std::string> out;
  const std::wstring exe = ModulePath(nullptr);
  FILE* f = nullptr;
  if (_wfopen_s(&f, (exe.substr(0, exe.find_last_of(L'\\') + 1) + rel).c_str(), L"r") != 0 || !f) {
    Log("cannot read %s", Narrow(rel).c_str());
    return out;
  }
  char line[1024];
  while (fgets(line, sizeof line, f))
    if (std::string s = Trim(line); !s.empty()) out.push_back(Lower(s));
  fclose(f);
  return out;
}
std::vector<std::string> SplitComma(const std::string& s) {
  std::vector<std::string> out;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    out.push_back(Trim(s.substr(a, b - a)));
    a = b + 1;
  }
  return out;
}

void LoadCatalog() {
  // data\carmods.dat: the parts each car can get; veh_mods.ide: the exhaust part models
  std::map<std::string, std::vector<std::string>> mountable;
  bool mods = false;
  for (const std::string& l : DataLines(L"data\\carmods.dat")) {
    if (l == "mods" || l == "end") { mods = l == "mods"; continue; }
    if (!mods) continue;
    auto f = SplitComma(l);
    if (f.size() > 1) mountable[f[0]].assign(f.begin() + 1, f.end());
  }
  for (const std::string& l : DataLines(L"data\\maps\\veh_mods\\veh_mods.ide"))
    if (auto f = SplitComma(l); f.size() > 2 && f[1].rfind("exh_", 0) == 0) g_exhaustParts[atoi(f[0].c_str())] = f[1];

  // [Vehicles] of the ini: car = engine id, or off; [Gears]: car = number of gears
  auto carLines = [](const wchar_t* section) {
    std::map<std::string, std::string> out;
    static wchar_t sec[8192];
    const DWORD n = GetPrivateProfileSectionW(section, sec, 8192, IniPath().c_str());
    for (const wchar_t* e = sec; e < sec + n && *e; e += wcslen(e) + 1) {
      const std::string line = Narrow(e);
      const size_t eq = line.find('=');
      if (line[0] == ';' || eq == std::string::npos) continue;
      const std::string car = Lower(Trim(line.substr(0, eq))), value = Lower(Trim(line.substr(eq + 1)));
      if (!car.empty() && !value.empty()) out[car] = value;
    }
    return out;
  };
  const std::map<std::string, std::string> over = carLines(L"Vehicles");
  std::map<std::string, int> gears;
  for (const auto& [car, count] : carLines(L"Gears")) {
    const int n = atoi(count.c_str());
    if (n >= 1 && n <= re::kMaxGears) gears[car] = n;
    else Log("gears of '%s': '%s' is not a number from 1 to %d", car.c_str(), count.c_str(), re::kMaxGears);
  }

  // Pack: the name of a folder of the data (ours, or anybody's)
  const std::string pack = Trim(Narrow(IniStr(L"RenewedEngine", L"Pack", L"Realistic").c_str()));
  g_cat = re::LoadCatalog(g_base, over, mountable, &Log, pack, gears);  // (the folder named like the .asi, next to it)
  Log("pack: %s", g_cat.pack.c_str());
  Log("catalog: %d engines, %d exhaust lines, %d cars with a synthesized engine, %d profiles",
      g_cat.engines, g_cat.exhausts, int(g_cat.vehicles.size()), int(g_cat.profiles.size()));
}

// The model ids of the cars, asked to the game once its models are listed: an added car is found whatever added it
// (Mod Loader, an .ide of its own...). CModelInfo::GetModelInfo(name, &id) (0x4C5940); a limit adjuster keeps it right.
void FindModels() {
  using GetModelInfoFn = uint8_t*(__cdecl*)(const char*, int*);
  using GetTypeFn = uint8_t(__thiscall*)(void*);
  std::string missing;
  for (const auto& [name, car] : g_cat.vehicles) {
    int id = -1;
    uint8_t* mi = reinterpret_cast<GetModelInfoFn>(0x4C5940)(name.c_str(), &id);
    if (mi && id >= 0 && reinterpret_cast<GetTypeFn>(At<void**>(mi, 0)[4])(mi) == 6) g_modelCar[id] = &car;  // (6 = vehicle)
    else missing += " " + name;
  }
  Log("cars found in the game: %d", int(g_modelCar.size()));
  if (!missing.empty()) Log("no such car in the game:%s", missing.c_str());
}

// The exhaust tuning part fitted to the car (its model name), or "" for the stock exhaust.
// The slot of the exhausts is the one of their model info (CBaseModelInfo +0x12 flags, bits 10-14; 19 in the game).
// Flag 0x100 marks a part that replaces a frame of the car (the exhausts do, see AddVehicleUpgrade 0x6E3290):
// CVehicle::GetReplacementUpgrade(slot) (0x6D3A50) finds those, CVehicle::GetUpgrade(slot) (0x6D3650) the others.
// Both return the part's model, or -1. -3: the game failed to answer (this time only: the sound stays as it is).
bool g_exhaustReplaces = true;
int g_exhaustFails = 0;
int ExhaustPartModel(uint8_t* veh, int anyExhaustModel) {
  __try {
    if (g_exhaustSlot == -2) {
      const uint8_t* mi = ModelInfo(anyExhaustModel);
      const uint16_t flags = mi ? At<uint16_t>(mi, 0x12) : 0;
      g_exhaustSlot = mi ? (flags >> 10) & 0x1F : -1;
      g_exhaustReplaces = (flags & 0x100) != 0;
      Log("exhaust upgrade slot: %d (%s part)", g_exhaustSlot, g_exhaustReplaces ? "replacement" : "added");
    }
    if (g_exhaustSlot < 0) return -1;
    using GetUpgradeFn = int(__thiscall*)(void*, int);
    return reinterpret_cast<GetUpgradeFn>(g_exhaustReplaces ? 0x6D3A50 : 0x6D3650)(veh, g_exhaustSlot);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    if (g_exhaustFails++ < 5) Log("reading the exhaust part of this car failed: its sound stays as it is");
    return -3;
  }
}
std::string ExhaustPart(uint8_t* veh, bool* ok) {
  *ok = true;
  if (g_exhaustParts.empty()) return {};
  static int lastModel = -2;
  const int model = ExhaustPartModel(veh, g_exhaustParts.begin()->first);
  if (model == -3) { *ok = false; return {}; }
  auto it = g_exhaustParts.find(model);
  if (model != lastModel) {
    lastModel = model;
    Log("exhaust part on the car: %d (%s)", model, it != g_exhaustParts.end() ? it->second.c_str() : "stock");
  }
  return it != g_exhaustParts.end() ? it->second : std::string();
}
// the profile for this car with the exhaust part it has now (`keep` when the part cannot be read)
int ProfileFor(uint8_t* veh, const re::CatalogVehicle& car, std::string* part, int keep) {
  bool ok = true;
  *part = car.parts.empty() ? std::string() : ExhaustPart(veh, &ok);
  if (!ok) return keep >= 0 ? keep : car.stock;
  auto it = car.parts.find(*part);
  return it != car.parts.end() ? it->second : car.stock;
}

// ---- the synthesized car -----------------------------------------------------------------------------------------
uint8_t* g_veh = nullptr;   // the car we make the sound of (the player's, or the one he just left, engine on)
int g_vehModel = -1;
int g_prof = -1;
double g_partCheck = 0;     // AudioNow() of the last look at the exhaust part
re::Gearbox g_box;
double g_lastTick = -10;    // AudioNow() of the last physics step of g_veh
double g_statT = 0;

// ---- the telemetry panel ([RenewedEngine] Telemetry): the gearbox's side, kept here by the game thread
bool g_telOn = false;        // Telemetry=1
bool g_telShown = true;      // the toggle key
int g_telKey = 0;            // TelemetryKey (virtual key code, 0 = none)
float g_telScale = 1;
re::GameTelemetry g_telGame;
double g_telAt = -10;        // AudioNow() of the player's last physics step

// Where the sound comes from on this model (exhaust, intake, engine block), car frame (right, up, back).
// CBaseModelInfo +0x14 colmodel (bounding box min +0, max +0xC); CVehicleModelInfo +0x5C vehicle structure, its dummies
// from +0 (6 exhaust, 7 engine).
struct Sources {
  re::V3 src[3];
  // where the game's exhaust smoke comes out (CVehicle::AddExhaustParticles 0x6DE240: the exhaust dummy as it is,
  // mirrored for a double exhaust): the flames come out there too. Model frame: x right, y forward, z up
  float pipe[3] = {0, 0, 0};
  bool pipeOk = false;
};
Sources g_srcs;  // the player's car
void SetUpSources(uint8_t* veh, Sources& S, bool log) {
  const int model = At<int16_t>(veh, V_Model);
  const uint8_t* mi = ModelInfo(model);
  const uint8_t* col = mi ? At<uint8_t*>(mi, 0x14) : nullptr;
  const uint8_t* vs = mi ? At<uint8_t*>(mi, 0x5C) : nullptr;
  float mn[3] = {-0.9f, -2.2f, -0.6f}, mx[3] = {0.9f, 2.2f, 0.8f};
  if (col) {
    for (int k = 0; k < 3; k++) { mn[k] = At<float>(col, 4 * k); mx[k] = At<float>(col, 0xC + 4 * k); }
  }
  const float len = mx[1] - mn[1], h = mx[2] - mn[2];
  auto inBox = [&](const float* p) {
    for (int k = 0; k < 3; k++) if (!(p[k] > mn[k] - 0.5f && p[k] < mx[k] + 0.5f)) return false;
    return std::fabs(p[0]) + std::fabs(p[1]) + std::fabs(p[2]) > 0.01f;
  };
  const float* exD = vs ? reinterpret_cast<const float*>(vs + 6 * 12) : nullptr;
  const float* enD = vs ? reinterpret_cast<const float*>(vs + 7 * 12) : nullptr;
  const bool exOk = exD && inBox(exD) && exD[1] < 0, enOk = enD && inBox(enD);
  S.pipeOk = exD && inBox(exD);
  if (S.pipeOk) for (int k = 0; k < 3; k++) S.pipe[k] = exD[k];
  // model frame: x right, y forward, z up
  float ex[3] = {0, mn[1] + 0.1f, mn[2] + 0.3f};
  if (exOk) for (int k = 0; k < 3; k++) ex[k] = exD[k];
  // the car's own place for it (vehicles.json "exhaustAt"), as shares of its box
  const auto mc = g_modelCar.find(model);
  const bool own = mc != g_modelCar.end() && mc->second->exhaustSet;
  if (own) {
    const float* a = mc->second->exhaustAt;
    ex[0] = a[0] * mx[0];
    ex[1] = mx[1] - a[1] * len;
    ex[2] = mn[2] + a[2] * h;
  }
  const float frontAxle = mx[1] - 0.2f * len;
  float en[3] = {0, frontAxle - 0.1f, mn[2] + std::max(0.35f, 0.42f * h)};
  if (enOk) for (int k = 0; k < 3; k++) en[k] = enD[k];
  // a front engine breathes at the front (grille, scoop); a mid or rear engine (the Bullet, the Infernus, the Comet,
  // a bus...) on top of itself, under its cover: its engine frame is behind the middle of the car
  const bool frontEngine = en[1] > (mn[1] + mx[1]) / 2 - 0.1f * len;
  const float in[3] = {0, frontEngine ? std::max(en[1] + 0.3f, mx[1] - 0.08f * len) : en[1],
                       frontEngine ? mn[2] + std::max(0.5f, 0.6f * h) : std::min(mx[2] - 0.1f, en[2] + 0.35f)};
  auto local = [](const float* p) { return re::V3{p[0], p[2], -p[1]}; };
  S.src[0] = local(ex);
  S.src[1] = local(in);
  S.src[2] = local(en);
  if (!log) return;
  Log("sound sources (right, up, back): exhaust %.2f %.2f %.2f (%s), intake %.2f %.2f %.2f (%s), engine %.2f %.2f %.2f (%s)",
      S.src[0].x, S.src[0].y, S.src[0].z, own ? "vehicles.json" : exOk ? "dummy" : "box", S.src[1].x, S.src[1].y, S.src[1].z, frontEngine ? "front" : "on the engine", S.src[2].x, S.src[2].y,
      S.src[2].z, enOk ? "dummy" : "box");
  if (S.pipeOk) Log("exhaust smoke (and flames) at %.2f %.2f %.2f (right, forward, up)%s", S.pipe[0], S.pipe[1], S.pipe[2],
                   (At<uint32_t>(At<uint8_t*>(veh, V_Handling), 0xCC) & 0x2000) ? ", and its mirror" : "");
}

// a model the game laid out differently (another mod) must not take the game down: default sources then
void SetUpSourcesSafe(uint8_t* veh, Sources& S, bool log) {
  __try {
    SetUpSources(veh, S, log);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    S.src[0] = {0.4, -0.25, 2.2};
    S.src[1] = {0, 0.25, -1.8};
    S.src[2] = {0, 0.1, -1.3};
    S.pipeOk = false;
    if (log) Log("sound sources: the model could not be read, default positions");
  }
}

bool IsBike(uint8_t* veh) { return At<int>(veh, 0x590) == 9; }  // CVehicle::m_nVehicleType

// The gearbox for this car: the profile's ratios and engine, geared and scaled against the game's gearbox of this
// handling (top gear on the limiter just below the game's top speed, same full-throttle run time as vanilla).
void SetUpGearbox(uint8_t* veh, int prof, re::Gearbox& box, bool log, bool gamePush) {
  const grw::CarSpec& sp = g_profiles[size_t(prof)];
  const uint8_t* tr = At<uint8_t*>(veh, V_Handling) + 0x2C;  // cTransmission
  const int nv = std::max<int>(1, At<uint8_t>(tr, 0x4A));
  const uint32_t flags = At<uint32_t>(tr, 0x4C);
  re::GearboxSpec gs;
  for (size_t i = 2; i < sp.gears.size(); i++) gs.ratios.push_back(sp.gears[i]);
  if (gs.ratios.empty()) gs.ratios = {3.0, 2.0, 1.4, 1.0, 0.8};
  gs.reverse = sp.gears.empty() ? 3.3 : std::fabs(sp.gears[0]);
  gs.wheelRadius = sp.wheelRadius > 0.1 ? sp.wheelRadius : 0.31;
  gs.idle = sp.idleRpm;
  gs.redline = sp.redlineRpm;
  gs.limiter = std::max(sp.limiterRpm, sp.redlineRpm + 50);
  // the car's own gearbox (torque converter, dual clutch or a manual shifted for you) and the way it is driven
  re::ApplyTransmission(gs, g_cat.boxes[size_t(prof)], sp);
  gs.finalDrive = sp.finalDrive;
  for (const auto& p : sp.torqueCurve) gs.torque.push_back({p[0], p[1]});
  gs.turbo = sp.turbo;
  gs.spoolStart = sp.turboSpool[0];
  gs.spoolRange = sp.turboSpool[1];
  gs.boostBar = sp.turboBoost;
  if (!gamePush && g_realDrive) {
    const uint8_t* h = At<uint8_t*>(veh, V_Handling);
    gs.real = true;
    gs.power = g_realPower;
    // (the game's bikes weigh about twice a real one with its rider)
    gs.mass = std::max(60.0, At<float>(h, 4) * (IsBike(veh) ? 0.55 : 1.0));
    gs.drag = std::clamp<double>(At<float>(veh, V_AirResistance), 1e-4, 5e-3);
    gs.realDrag = (IsBike(veh) ? 0.27 : 0.42) / gs.mass;
    if (sp.drivetrainEfficiency > 0.5) gs.efficiency = sp.drivetrainEfficiency;
  }
  // the game's gearbox of this handling (cTransmission: gears[g] = {max speed, up-shift, down-shift}, 1/50 s units)
  re::GameGears game;
  game.n = std::min(nv, 6);
  game.k = (flags & 1) ? 5 : (flags & 2) ? 4 : 3;
  game.vmax = At<float>(tr, 0x58) * 50.0;
  for (int g = 0; g <= game.n; g++) {
    game.maxV[g] = At<float>(tr, g * 0xC) * 50.0;
    game.up[g] = At<float>(tr, g * 0xC + 4) * 50.0;
  }
  box.setSpec(gs);
  const re::Calibration c = box.calibrate(game, g_fdScale, gamePush);
  const int no = int(gs.ratios.size());
  if (!log) return;
  Log("car model %d -> %s: %d gears (game: %d, k=%d, top speed %.0f km/h), final drive %.2f x %.3f = %.2f, "
      "limiter in top gear at %.0f km/h, push scale %.3f, torque %s%s, %s (shifts %.2f / %.2f s)",
      At<int16_t>(veh, V_Model), sp.id.c_str(), no, nv, game.k, game.vmax * 3.6, sp.finalDrive, c.fdScale, c.finalDrive,
      c.limiterKmh, c.forceK, gs.torque.empty() ? "flat (no curve)" : "curve", gs.turbo ? " + turbo" : "",
      re::BoxName(gs.kind), gs.upTime, gs.downTime);
  if (gs.real) Log("realistic gearbox: %.0f kg, air drag %.5f, power x%.2f, first gear pulls %.1f m/s2", gs.mass, gs.drag, gs.power,
                   box.firstGearPull());
  char line[256];
  int n = 0;
  for (int g = 1; g < no && n < 200; g++) n += snprintf(line + n, sizeof line - n, " %.0f", 0.97 * gs.redline / box.wheelRpm(g, 1.0) * 3.6);
  Log("  full-throttle up-shifts at (km/h):%s", line);
  n = 0;
  for (int j = 1; j < nv && n < 200; j++) n += snprintf(line + n, sizeof line - n, " %.0f", game.up[j] * 3.6);
  Log("  the game's up-shifts at (km/h):%s", line);
}

// ---- the vanilla engine sounds to mute: the audio entities of the cars we make the sound of (game thread only)
struct Mute {
  void* ent;
  double t;  // AudioNow() of its car's last physics step
};
std::vector<Mute> g_mutes;
void MuteSet(void* ent, double now) {
  if (!g_muteVanilla || !re::AudioRunning()) return;  // (no sound of ours: the game's stays)
  for (Mute& m : g_mutes)
    if (m.ent == ent) { m.t = now; return; }
  g_mutes.push_back({ent, now});
}
void MuteClear(void* ent) {
  for (size_t i = 0; i < g_mutes.size(); i++)
    if (g_mutes[i].ent == ent) { g_mutes.erase(g_mutes.begin() + long(i)); return; }
}
// (engineOff: the engine runs down and stops; else its sound fades away)
void StopVoice(uint8_t* veh, bool engineOff = false) {
  MuteClear(veh + V_Audio);
  re::EngineFrame f;
  f.key = reinterpret_cast<uintptr_t>(veh);
  f.active = f.dying = engineOff;
  re::AudioPush(f);
}

void Release(bool engineOff = false) {
  if (!g_veh) return;
  Log(engineOff ? "car released, engine off" : "car released");
  StopVoice(g_veh, engineOff);
  g_veh = nullptr;
  g_prof = -1;
}

// ---- where a car and the camera are
double CamDist(uint8_t* veh) {
  const float* m = At<float*>(veh, V_Matrix);
  const float* cam = Mem<float*>(ADDR_Camera + 0x14);
  if (!m || !cam) return 1e9;
  return std::sqrt((m[12] - cam[12]) * (m[12] - cam[12]) + (m[13] - cam[13]) * (m[13] - cam[13]) + (m[14] - cam[14]) * (m[14] - cam[14]));
}
// CWorld::GetIsLineOfSightClear(from, to, buildings, vehicles, peds, objects, dummies, seeThrough, ignoreCamera)
struct GVec { float x, y, z; };
using LosFn = bool(__cdecl*)(const GVec&, const GVec&, bool, bool, bool, bool, bool, bool, bool);
const LosFn GameLineOfSight = reinterpret_cast<LosFn>(0x56A490);

// The tunnel around the camera, from the game's line-of-sight test on the scenery (buildings and the ground): a ceiling
// within 16 m and walls on most sides within 20 m (a tunnel is open at its ends; a bridge has no walls, a street no
// ceiling). Probed ~4 times a second, for every voice; tunnelW: the mean distance to the walls found. Game thread only.
double g_tunnel = 0, g_tunnelW = 10, g_tunnelT = -1;
void ProbeTunnel(const float* cam, double now) {
  if (g_tunnelT >= 0 && now - g_tunnelT < 0.25 && now >= g_tunnelT) return;
  g_tunnelT = now;
  const GVec c{cam[12], cam[13], cam[14]};
  auto clear = [&](float dx, float dy, float dz) {
    const GVec e{c.x + dx, c.y + dy, c.z + dz};
    return GameLineOfSight(c, e, true, false, false, false, false, true, false);
  };
  double roof = 0;
  if (!clear(0, 0, 8)) roof = 1;
  else if (!clear(0, 0, 16)) roof = 0.7;
  if (roof == 0) { g_tunnel = 0; return; }
  static const float kR[3] = {5, 10, 20};
  int walls = 0;
  double wsum = 0;
  for (int k = 0; k < 8; k++) {
    const float a = float(k * 3.14159265 / 4), ux = std::cos(a), uy = std::sin(a);
    for (float r : kR)
      if (!clear(ux * r, uy * r, 0)) { walls++; wsum += r * 0.75; break; }
  }
  g_tunnel = roof * std::clamp((walls - 3) / 3.0, 0.0, 1.0);
  if (walls) g_tunnelW = wsum / walls;
}

void FillPose(re::Pose& ps, uint8_t* veh, const Sources& S, bool inside) {
  const float* m = At<float*>(veh, V_Matrix);
  const float* cam = Mem<float*>(ADDR_Camera + 0x14);
  if (cam && g_tunnelOn) {
    ProbeTunnel(cam, re::AudioNow());
    ps.tunnel = g_tunnel;
    ps.tunnelW = g_tunnelW;
  }
  ps.exterior = !inside && m && cam;
  if (!ps.exterior) return;
  // matrices: right +0, forward +0x10, up +0x20, position +0x30
  ps.car = {m[12], m[13], m[14]};
  ps.right = {m[0], m[1], m[2]};
  ps.up = {m[8], m[9], m[10]};
  ps.back = {-m[4], -m[5], -m[6]};
  ps.lis = {cam[12], cam[13], cam[14]};
  const double fx = cam[4], fy = cam[5], fz = cam[6], ux = cam[8], uy = cam[9], uz = cam[10];
  re::V3 r{fy * uz - fz * uy, fz * ux - fx * uz, fx * uy - fy * ux};  // forward x up
  const double rl = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
  ps.lisRight = rl > 1e-6 ? re::V3{r.x / rl, r.y / rl, r.z / rl} : re::V3{cam[0], cam[1], cam[2]};
  for (int k = 0; k < 3; k++) ps.src[k] = S.src[k];
  ps.inAxis = {0, 0, -1};  // the intake breathes forwards
}

uint32_t g_tick = 0;  // ticks of the simulation (with Renewed120 the game draws several frames for one)
uint32_t Frame() { return Mem<uint32_t>(0xB7CB4C); }  // CTimer::m_FrameCounter

// ---- the weather: the game has none of a temperature or a humidity, so they come from its weather type (each type
// belongs to a region: Los Santos, San Fierro, Las Venturas, the countryside, the desert), the hour and the rain.
// CWeather: OldWeatherType 0xC81320, NewWeatherType 0xC8131C (int16), InterpolationValue 0xC8130C, Rain 0xC81324,
// Wind 0xC812F0 (floats), WindDir 0xC813E0 (CVector); CClock hours 0xB70153, minutes 0xB70152
struct Weather {
  double tempC = 20, humidity = 0.5, rain = 0, wind = 0;  // wind: m/s
  double windX = 0, windY = 0;                            // m/s, world
  int type = 1;
};
Weather g_weather;
uint32_t g_weatherFrame = 0xFFFFFFFFu;
double g_weatherLog = -100;
// per weather type: afternoon peak (C), day-night swing (C), relative humidity
struct WeatherKind { double peak, swing, rh; const char* name; };
const WeatherKind kWeather[23] = {
    {32, 9, 0.45, "LS extra sunny"}, {29, 9, 0.5, "LS sunny"},       {33, 9, 0.45, "LS smog"},       {30, 8, 0.5, "LS sunny smog"},
    {22, 5, 0.65, "LS cloudy"},      {21, 7, 0.65, "SF sunny"},       {24, 8, 0.6, "SF extra sunny"}, {17, 4, 0.75, "SF cloudy"},
    {13, 3, 0.95, "SF rain"},        {14, 3, 0.97, "SF fog"},         {34, 12, 0.2, "LV sunny"},      {38, 13, 0.15, "LV extra sunny"},
    {27, 7, 0.35, "LV cloudy"},      {30, 11, 0.4, "country extra sunny"}, {27, 10, 0.45, "country sunny"}, {20, 5, 0.65, "country cloudy"},
    {15, 3, 0.95, "country rain"},   {41, 16, 0.1, "desert extra sunny"}, {37, 15, 0.12, "desert sunny"}, {35, 8, 0.15, "sandstorm"},
    {15, 2, 1.0, "underwater"},      {22, 6, 0.5, "extra colours"},   {22, 6, 0.5, "extra colours"}};
const Weather& CurrentWeather() {
  if (Frame() == g_weatherFrame) return g_weather;
  g_weatherFrame = Frame();
  Weather& w = g_weather;
  auto kind = [](int t) -> const WeatherKind& { return kWeather[(t >= 0 && t < 23) ? t : 1]; };
  const int o = Mem<int16_t>(0xC81320), n = Mem<int16_t>(0xC8131C);
  const double k = std::clamp(double(Mem<float>(0xC8130C)), 0.0, 1.0);
  const double hour = Mem<uint8_t>(0xB70153) % 24 + Mem<uint8_t>(0xB70152) % 60 / 60.0;
  const double rain = std::clamp(double(Mem<float>(0xC81324)), 0.0, 1.0);
  // coolest just before dawn (4 h), warmest in the afternoon (15 h)
  const double ph = std::cos(2 * 3.14159265 * (hour - 15) / 24);
  auto temp = [&](const WeatherKind& c) { return c.peak - c.swing * (1 - (hour < 4 || hour > 15 ? ph : std::cos(3.14159265 * (hour - 15) / 11))) / 2; };
  const WeatherKind &a = kind(o), &b = kind(n);
  w.type = k < 0.5 ? o : n;
  w.tempC = temp(a) + (temp(b) - temp(a)) * k - 3 * rain;
  // the air holds as much water at night: its relative humidity rises as it cools
  const double rh = a.rh + (b.rh - a.rh) * k;
  w.humidity = std::clamp(rh + 0.15 * (1 - ph) / 2 * (1 - rh) + 0.5 * rain * (1 - rh), 0.03, 1.0);
  w.rain = rain;
  const double wind = std::clamp(double(Mem<float>(0xC812F0)), 0.0, 2.0);
  const float* wd = reinterpret_cast<const float*>(0xC813E0);
  const double wl = std::sqrt(double(wd[0]) * wd[0] + double(wd[1]) * wd[1]);
  w.wind = wind * 15;  // the game's 0..1 to a breeze..a gale
  w.windX = wl > 1e-4 ? wd[0] / wl * w.wind : 0;
  w.windY = wl > 1e-4 ? wd[1] / wl * w.wind : 0;
  const double now = re::AudioNow();
  if (g_log && now - g_weatherLog > 60) {
    g_weatherLog = now;
    Log("weather: %s -> %s (%.2f), %02d:%02d, rain %.2f, wind %.2f (%.1f m/s): air %.1f C, humidity %.0f %%", a.name, b.name, k,
        int(hour), int((hour - int(hour)) * 60), rain, wind, w.wind, w.tempC, w.humidity * 100);
  }
  return w;
}
const char* WeatherName(int t) { return kWeather[(t >= 0 && t < 23) ? t : 1].name; }

// the car's speed through the air: its own (CPhysical move speed +0x44, per 1/50 s) against the wind
double AirSpeed(uint8_t* veh, const Weather& w) {
  const float* mv = reinterpret_cast<const float*>(veh + 0x44);
  const double vx = mv[0] * 50.0 - w.windX, vy = mv[1] * 50.0 - w.windY, vz = mv[2] * 50.0;
  return std::sqrt(vx * vx + vy * vy + vz * vz);
}

// ---- flames out of the exhaust when it bangs: the game's muzzle flash ("gunflash"), as Fx_c::TriggerGunshot makes
// it without an entity (0x4A0EE6..): Fx_c::CreateMatFromVec 0x49E950,
// FxManager_c::CreateFxSystem 0x4A9BE0, PlayAndKill 0x4AA3D0 (g_fxMan 0xA9AE80, g_fx 0xA9AE00).
// It burns for 0.1 s: the effect keeps reading the matrix it was given, which is moved along with the car.
bool g_flamesOn = true;
void* const kFxMan = reinterpret_cast<void*>(0xA9AE80);
void* const kFx = reinterpret_cast<void*>(0xA9AE00);
struct Flame {
  alignas(16) float mat[16] = {};  // an RwMatrix of ours, always there: an old effect may still point to it
  uint8_t* veh = nullptr;  // null: burnt out
  int model = 0;
  float at[3] = {};        // on the car: right, forward, up
  double end = 0;
};
Flame g_flames[32];
size_t g_nextFlame = 0;
void PlaceFlame(Flame& f) {
  using MatFromVec = void(__thiscall*)(void*, float*, const float*, const float*);
  const float* m = At<float*>(f.veh, V_Matrix);
  if (!m) return;
  const float* v = reinterpret_cast<const float*>(f.veh + 0x44);  // move speed: the car is there at the end of this step
  float pos[3], dir[3];
  for (int i = 0; i < 3; i++) {
    pos[i] = m[12 + i] + m[i] * f.at[0] + m[4 + i] * f.at[1] + m[8 + i] * f.at[2] + v[i] * TimeStep();
    dir[i] = -m[4 + i] + 0.15f * m[8 + i];
  }
  reinterpret_cast<MatFromVec>(0x49E950)(kFx, f.mat, pos, dir);
}
void SpawnFlame(uint8_t* veh, float x, float y, float z) {
  using Create = void*(__thiscall*)(void*, const char*, const float*, void*, bool);
  using SysFn = void(__thiscall*)(void*);
  Flame& f = g_flames[g_nextFlame++ % std::size(g_flames)];
  f.veh = veh;
  f.model = At<int16_t>(veh, V_Model);
  f.at[0] = x, f.at[1] = y, f.at[2] = z;
  f.end = re::AudioNow() + 0.15;
  PlaceFlame(f);
  const float zero[3] = {0, 0, 0};
  if (void* sys = reinterpret_cast<Create>(0x4A9BE0)(kFxMan, "gunflash", zero, f.mat, false)) reinterpret_cast<SysFn>(0x4AA3D0)(sys);
}
void MoveFlames() {
  const Pool* pool = VehiclePool();
  const double now = re::AudioNow();
  for (Flame& f : g_flames) {
    if (!f.veh) continue;
    if (now > f.end || !pool || !InPool(*pool, f.veh) || At<int16_t>(f.veh, V_Model) != f.model) f.veh = nullptr;
    else PlaceFlame(f);
  }
}
// n flames of this energy at the car's exhaust (and its mirror for a double exhaust: handling flag 0x2000, as the
// game's nitro does)
void ExhaustFlames(uint8_t* veh, const Sources& S, int n, double energy) {
  if (!g_flamesOn || n <= 0 || GameSilent() || CamDist(veh) > 70) return;
  const uint8_t* h = At<uint8_t*>(veh, V_Handling);
  const bool dual = h && (At<uint32_t>(h, 0xCC) & 0x2000);
  // where the smoke comes out (else the sound's exhaust: right, up, back to the model frame)
  const float lx = S.pipeOk ? S.pipe[0] : float(S.src[0].x), ly = S.pipeOk ? S.pipe[1] : float(-S.src[0].z),
              lz = S.pipeOk ? S.pipe[2] : float(S.src[0].y);
  const int shots = std::min(n, 2) + (energy / std::max(1, n) > 0.6 ? 1 : 0);  // a big bang: a bigger flash
  for (int side = 0; side < (dual ? 2 : 1); side++) {
    const float x = side ? -lx : lx;
    for (int k = 0; k < shots; k++) SpawnFlame(veh, x, ly - 0.08f * k, lz);  // a second flash a little further out
  }
}

// the synth's state from the gearbox's
void FillFrame(re::EngineFrame& f, uint8_t* veh, int prof, const re::GearboxIn& in, const re::GearboxOut& o) {
  f.key = reinterpret_cast<uintptr_t>(veh);
  f.active = true;
  f.profile = prof;
  f.rpm = o.rpm;
  f.throttle = o.throttle;
  f.load = o.load;
  f.outRev = o.outRev;
  f.speed = in.v;
  f.synthGear = o.synthGear;
  f.limiter = o.limiter;
  f.shiftCount = o.shiftCount;
  f.shiftUp = o.lastShiftUp;
  f.shiftTime = o.lastShiftTime;
  f.shiftKind = o.shiftKind;
  f.flatShift = o.flatShift;
  f.pedal = std::fabs(in.gas);
  const Weather& w = CurrentWeather();
  f.ambientC = w.tempC;
  f.humidity = w.humidity;
  f.rain = w.rain;
  f.airSpeed = AirSpeed(veh, w);
}
re::GearboxIn GearIn(uint8_t* veh, double dt, float gas, uint8_t vanillaGear, float vel, uint8_t wheelsOnGround, uint8_t cheat) {
  re::GearboxIn in;
  in.dt = dt;
  in.v = vel * 50.0;
  in.gas = gas;
  in.brake = At<float>(veh, V_Brake);
  in.onGround = wheelsOnGround > 0;
  in.vanillaGear = vanillaGear;
  in.cheat = cheat;
  in.handbrake = (At<uint8_t>(veh, V_Flags) & 0x20) != 0;  // CVehicle bIsHandbrakeOn
  if (const float* m = At<float*>(veh, V_Matrix)) in.slope = 10.0 * m[6];  // forward vector's z; half the game's gravity
  return in;
}

// The game times its gear-change jolt by its own engine sample (muted by us, still running): read where it is
void FollowGameAudio(uint8_t* veh, re::GearboxIn& in) {
  uint8_t* ae = veh + V_Audio;
  const uint8_t state = At<uint8_t>(ae, AE_State), gear = At<uint8_t>(ae, AE_AudioGear);
  if (state > 8 || gear > 8) return;  // not what we expect: leave the mod's own shifting
  in.follow = true;
  if (state != 3 && state != 5) return;
  in.audioGear = gear + 1;
  if (state != 3) return;
  const uint8_t* snd = At<uint8_t*>(ae, AE_EngineSounds + 8 * AE_SoundAccel + 4);
  if (!snd) return;
  const int16_t t = *reinterpret_cast<const int16_t*>(snd + S_PlayTime), len = *reinterpret_cast<const int16_t*>(snd + S_Length);
  if (len > 200 && t >= 0) in.audioProg = double(t) / double(len - 120);  // the game shifts 120 ms before the end
}

// ---- traffic: the nearest cars somebody else drives get the synth too. Their gearbox only listens: the gear and the
// revs come from their speed and pedal, and their push stays the game's (AI driving is never changed).
struct TrafficCar {
  int model = -1, prof = -1;
  re::Gearbox box;
  Sources src;
  double seen = 0, dist = 1e9;
  bool voiced = false;
  uint32_t hookTick = 0x80000000u;  // the last tick the drive hook saw it
  bool havePos = false;              // the path cars: where it was last frame, its speed and how fast that changes
  double pos[3] = {0, 0, 0}, lastV = 0, acc = 0;
  uint32_t ms = 0;  // the game clock when pos was taken
  bool hidden = false;  // the scenery hides it from the camera
  bool light = false;     // the light synth
};
std::map<uint8_t*, TrafficCar> g_traffic;
bool g_trafficOn = true;
int g_trafficCars = 4, g_trafficCap = 4;
double g_trafficDist = 150, g_trafficGain = 1;
// beyond the nearest cars ([Traffic] Cars), this many more, further away, with the light synth (audio.cpp)
constexpr int kFarCars = 8;
constexpr double kFarFrom = 45;  // m: past this even the nearest ones are light
bool IsFar(double dist, bool was) { return dist > (was ? kFarFrom * 0.85 : kFarFrom); }
/** the last third of the distance fades to nothing: no car is cut off at the edge */
double DistFade(double dist) {
  const double u = std::clamp((dist / g_trafficDist - 0.65) / 0.35, 0.0, 1.0);
  return (1 - u) * (1 - u) * (1 + 2 * u);
}
// the cars he left with the engine running: they keep their sound (and their tuned line) with nobody at the wheel
struct LeftCar { int model, prof; };
std::map<uint8_t*, LeftCar> g_left;
bool g_leftFar = false;  // the car he just got out of
double g_selT = 0, g_capT = 0;
int g_trafficLogged = 0;

void TrafficStop(uint8_t* veh, TrafficCar& t, bool engineOff = false) {
  if (!t.voiced) return;
  t.voiced = false;
  StopVoice(veh, engineOff);
}

// every 0.2 s: the nearest cars (within the distance, the ones already heard and the ones in view favoured) get a voice,
// the first few the full synth, the others the light one
void TrafficSelect(double now) {
  g_selT = now;
  // the audio thread's budget: fewer traffic cars while it is busy
  if (now - g_capT > 1) {
    g_capT = now;
    const double cpu = re::AudioCpu();
    if (cpu > 55 && g_trafficCap > 0) {
      g_trafficCap--;
      Log("synth at %.0f %% of a core: %d traffic cars at most", cpu, g_trafficCap);
    } else if (cpu < 42 && g_trafficCap < g_trafficCars + kFarCars) g_trafficCap++;
  }
  std::vector<std::pair<double, uint8_t*>> cands;
  for (auto it = g_traffic.begin(); it != g_traffic.end();) {
    TrafficCar& t = it->second;
    if (now - t.seen > 1.0) {  // gone (deleted, or its engine off)
      TrafficStop(it->first, t);
      it = g_traffic.erase(it);
      continue;
    }
    if (now - t.seen < 0.3 && t.dist < g_trafficDist) cands.push_back({t.dist * (t.voiced ? 0.8 : 1.0) * (t.hidden ? 1.8 : 1.0), it->first});
    ++it;
  }
  std::sort(cands.begin(), cands.end());
  std::set<uint8_t*> keep;
  for (size_t i = 0; i < cands.size() && int(i) < g_trafficCap; i++) {
    keep.insert(cands[i].second);
    TrafficCar& t = g_traffic[cands[i].second];
    t.light = int(i) >= std::max(1, g_trafficCars) || IsFar(t.dist, t.light);
  }
  for (auto& [veh, t] : g_traffic) {
    if (!keep.count(veh)) TrafficStop(veh, t);
    else if (!t.voiced) {
      t.voiced = true;
      if (g_trafficLogged < 20) {
        g_trafficLogged++;
        Log("traffic car %d -> %s at %.0f m", t.model, g_profiles[size_t(t.prof)].id.c_str(), t.dist);
      }
    }
  }
}

// the car followed (set up the first time it comes near), or null
TrafficCar* TrafficFollow(uint8_t* veh, double now) {
  if (now - g_selT > 0.2) TrafficSelect(now);
  auto found = g_traffic.find(veh);
  const int model = At<int16_t>(veh, V_Model);
  auto mc = g_modelCar.find(model);
  auto left = g_left.find(veh);
  if (left != g_left.end() && left->second.model != model) {  // (another car at the same address)
    g_left.erase(left);
    left = g_left.end();
  }
  // no engine of ours, or nobody at the wheel (a car already heard goes on: its driver just got out)
  if (mc == g_modelCar.end() || (!At<void*>(veh, V_Driver) && left == g_left.end() && (found == g_traffic.end() || !found->second.voiced))) {
    if (found != g_traffic.end()) {
      TrafficStop(veh, found->second);
      g_traffic.erase(found);
    }
    return nullptr;
  }
  const double dist = CamDist(veh);
  if (found == g_traffic.end()) {
    if (dist > g_trafficDist * 1.2) return nullptr;
    found = g_traffic.emplace(veh, TrafficCar{}).first;
  }
  TrafficCar& t = found->second;
  if (t.model != model) {  // a new car, or another car at the same address
    TrafficStop(veh, t);
    t = TrafficCar{};
    t.model = model;
    t.prof = left != g_left.end() ? left->second.prof : mc->second->stock;
    SetUpGearbox(veh, t.prof, t.box, false, true);
    SetUpSourcesSafe(veh, t.src, false);
  }
  t.seen = now;
  t.dist = dist;
  return &t;
}

// A car the scenery hides from the camera (buildings and the ground: a wall, a tunnel under the camera): tested a few
// times a second, eased over ~0.3 s (a car coming round a corner). 0 in view .. 1 hidden. Game thread only.
struct Hide { double occl = 0, occlT = 0, losT = -1, at = 0; };
std::map<uint8_t*, Hide> g_hide;
double g_hidePurge = 0;
double Hidden(uint8_t* veh, double now, double maxDist = 1e9) {
  const float* m = At<float*>(veh, V_Matrix);
  const float* cam = Mem<float*>(ADDR_Camera + 0x14);
  if (!m || !cam) return 0;
  const double dx = m[12] - cam[12], dy = m[13] - cam[13], dz = m[14] - cam[14];
  if (dx * dx + dy * dy + dz * dz > maxDist * maxDist) return 0;
  Hide& h = g_hide[veh];
  const bool first = h.losT < 0;
  if (first || now - h.losT > 0.15 || now < h.losT) {
    h.losT = now;
    const GVec a{cam[12], cam[13], cam[14]}, c{m[12], m[13], m[14] + 0.6f};
    h.occlT = GameLineOfSight(a, c, true, false, false, false, false, true, false) ? 0 : 1;
  }
  if (first) h.occl = h.occlT;
  else if (now != h.at) h.occl += (h.occlT - h.occl) * std::min(1.0, std::clamp(now - h.at, 0.0, 0.3) / 0.3);
  h.at = now;
  if (now - g_hidePurge > 2) {  // forget the cars not heard for a while (their address may be another car's next)
    g_hidePurge = now;
    for (auto it = g_hide.begin(); it != g_hide.end();) it = now - it->second.at > 2 ? g_hide.erase(it) : std::next(it);
  }
  return h.occl;
}

void TrafficSound(uint8_t* veh, TrafficCar& t, const re::GearboxIn& in, const re::GearboxOut& o, double now) {
  if (!t.voiced) return;
  re::EngineFrame f;
  FillFrame(f, veh, t.prof, in, o);
  f.gain = g_trafficGain * DistFade(t.dist);
  f.soft = true;
  f.light = t.light;
  FillPose(f.pose, veh, t.src, false);
  if (f.pose.exterior) {
    f.pose.occl = Hidden(veh, now);
    t.hidden = f.pose.occl > 0.5;
  }
  double fe = 0;
  const int fl = re::AudioPush(f, &fe);
  if (fl < 0) return;  // no voice free: the game's sound stays
  ExhaustFlames(veh, t.src, fl, fe);
  MuteSet(veh + V_Audio, now);
}

// a car with full physics: the drive hook has its pedal and speed
double OnTraffic(uint8_t* veh, double thrust, float gas, uint8_t vanillaGear, float vel, uint8_t wheelsOnGround, uint8_t cheat) {
  const double now = re::AudioNow();
  TrafficCar* t = TrafficFollow(veh, now);
  if (!t) return thrust;
  t->hookTick = g_tick;
  t->lastV = vel * 50.0;
  t->havePos = false;
  const re::GearboxIn in = GearIn(veh, TimeStep() * 0.02, At<void*>(veh, V_Driver) ? gas : 0, vanillaGear, vel, wheelsOnGround, cheat);
  TrafficSound(veh, *t, in, t->box.step(in), now);
  return thrust;  // the game's push: AI driving is left alone
}

// He takes another car (or somebody else takes his): the one he left goes on as a traffic car, same voice, same gearbox
void LeaveCar() {
  if (!g_veh || g_prof < 0) return;
  if (!(At<uint8_t>(g_veh, V_Flags) & 0x10) || (At<uint8_t>(g_veh, 0x36) >> 3) == 5) {  // engine off, or wrecked
    Release(true);
    return;
  }
  const int model = At<int16_t>(g_veh, V_Model);
  g_left[g_veh] = {model, g_prof};
  TrafficCar& t = g_traffic[g_veh] = TrafficCar{};
  t.model = model;
  t.prof = g_prof;
  t.box = g_box;
  t.src = g_srcs;
  t.seen = re::AudioNow();
  t.dist = CamDist(g_veh);
  t.voiced = true;
  Log("car left, engine running");
  g_veh = nullptr;
  g_prof = -1;
}

// The car he left with its engine running: once it stands still the game puts its physics to sleep and stops calling
// the drive hook. Its engine still runs, so it keeps its voice (idling) and the game's engine sound stays muted.
void ParkedTick(const Pool& pool, double now) {
  if (!g_veh || g_prof < 0 || now - g_lastTick < 0.1) return;  // the drive hook steps it
  if (!InPool(pool, g_veh) || At<int16_t>(g_veh, V_Model) != g_vehModel) {  // streamed out, or another car in its place
    Release();
    return;
  }
  if (!(At<uint8_t>(g_veh, V_Flags) & 0x10) || (At<uint8_t>(g_veh, 0x36) >> 3) == 5) {
    Release(true);  // engine off, or wrecked
    return;
  }
  const double dist = CamDist(g_veh);
  if (dist > g_trafficDist) {
    LeaveCar();
    return;
  }
  re::GearboxIn in;
  in.dt = TimeStep() * 0.02;
  in.v = 0;
  in.gas = 0;
  in.brake = 0;
  in.onGround = true;
  in.vanillaGear = 1;
  const re::GearboxOut& o = g_box.step(in);
  re::EngineFrame f;
  FillFrame(f, g_veh, g_prof, in, o);
  // he may still sit in it (a car standing still sleeps with him inside too): his in-car view then
  const bool inIt = FindPlayerVehicle(-1, false) == g_veh;
  FillPose(f.pose, g_veh, g_srcs, inIt && CamMode() == 16);
  if (!inIt) {
    f.gain = DistFade(dist);
    f.light = g_leftFar = IsFar(dist, g_leftFar);
  }
  if (re::AudioPush(f) >= 0) MuteSet(g_veh + V_Audio, now);
}
// Most traffic never reaches the drive hook: a car on its path with nobody near it is "simple" (CAutomobile::ProcessAI,
// vtable +0x108, moves it along the path and skips the physics) until something hits it. Every tick, each car with
// its engine on and somebody at the wheel is looked at here; the ones the hook did not see get their speed from how far
// they moved, and a pedal guessed from how fast that speed changes.
void TrafficScan() {
  const Pool* pool = VehiclePool();
  if (!pool) return;
  const uint32_t ms = Mem<uint32_t>(0xB7CB84);  // CTimer::m_snTimeInMilliseconds
  const double now = re::AudioNow();
  ParkedTick(*pool, now);
  for (auto it = g_left.begin(); it != g_left.end();) it = InPool(*pool, it->first) ? std::next(it) : g_left.erase(it);  // streamed out
  if (!g_trafficOn && g_left.empty() && g_traffic.empty()) return;
  uint8_t* player = FindPlayerVehicle(-1, false);
  for (int i = 0; i < pool->size; i++) {
    if (pool->used[i] < 0) continue;
    uint8_t* veh = pool->objects + size_t(i) * kVehSize;
    if (veh == g_veh || veh == player) continue;
    if (!g_trafficOn && !g_left.count(veh)) continue;
    if (!(At<uint8_t>(veh, V_Flags) & 0x10) || (At<uint8_t>(veh, 0x36) >> 3) == 5) {  // engine off, or wrecked
      g_left.erase(veh);
      if (auto t = g_traffic.find(veh); t != g_traffic.end()) {
        TrafficStop(veh, t->second, true);
        g_traffic.erase(t);
      }
      continue;
    }
    const float* m = At<float*>(veh, V_Matrix);
    if (!m) continue;
    auto it = g_traffic.find(veh);
    if (it != g_traffic.end() && g_tick - it->second.hookTick < 3) continue;  // full physics: the hook steps it
    if (it == g_traffic.end() && CamDist(veh) > g_trafficDist * 1.2) continue;
    TrafficCar* t = TrafficFollow(veh, now);
    if (!t) continue;
    // its speed along its nose, from how far it moved (the game's own speed is not kept up on the path)
    // over the game clock
    const double dx = m[12] - t->pos[0], dy = m[13] - t->pos[1], dz = m[14] - t->pos[2];
    const double dt = (ms - t->ms) * 0.001;
    if (t->havePos && dt < 0.004) continue;
    const bool jump = !t->havePos || dt > 0.25 || dx * dx + dy * dy + dz * dz > 25;
    t->pos[0] = m[12], t->pos[1] = m[13], t->pos[2] = m[14];
    t->ms = ms;
    if (jump) {
      t->havePos = true;
      continue;
    }
    const double fwd = (dx * m[4] + dy * m[5] + dz * m[6]) / dt;
    const double v = t->lastV + (fwd - t->lastV) * std::min(1.0, dt / 0.2);
    t->acc += ((v - t->lastV) / dt - t->acc) * std::min(1.0, dt / 0.5);
    t->lastV = v;
    // the pedal it would need: a push to speed up, a little to hold a cruise, the brake to slow down. Traffic drives
    // gently: the pedal stays below 0.7 (no kickdown to the limiter)
    double gas = 0, brake = 0;
    if (t->acc > 0.4) gas = std::min(0.7, 0.25 + t->acc / 5.0);
    else if (std::fabs(v) > 2) gas = t->acc > -0.8 ? 0.15 : 0.0;
    if (t->acc < -1.5) brake = std::min(1.0, -t->acc / 6.0);
    if (v < -0.5) gas = -gas;
    re::GearboxIn in;
    in.dt = dt;
    in.v = v;
    in.gas = gas;
    in.brake = brake;
    in.onGround = true;
    in.vanillaGear = v < -0.5 ? 0 : std::max<int>(1, At<uint8_t>(veh, V_Gear));
    in.cheat = 0;
    in.handbrake = false;
    const re::GearboxOut& o = t->box.step(in);
    TrafficSound(veh, *t, in, o, now);
  }
}

// ---- cTransmission::CalculateDriveAcceleration, called at 0x6B27F4 by CAutomobile::ProcessControl -------------------
// (double: the push comes back in st0, a float would round it; the game's driving must stay the same to the bit)
using DriveFn = double(__thiscall*)(void*, float*, uint8_t*, float*, float*, float*, float*, uint8_t, uint8_t);
DriveFn g_origDrive = nullptr;

// The push of the realistic gearbox (m/s2) in the game's units: a speed (1 = 50 m/s) given to each driven wheel at every
// step. A wheel moves the car by less than it asks (its push also twists the body), by how much depends on the car and
// on its handling: measured while driving, from what the car really gained.
struct PushGain {
  double k = 0.6, seen = 0;                   // share of the push that moves the car, seconds of measuring
  double lastV = 0, lastA = 0, lastDt = 0;    // the last step: speed, push asked (m/s2)
  bool ok = false;                            // the last step can be measured
};
std::map<int, PushGain> g_gain;  // by model

float RealThrust(uint8_t* veh, float thrust, const re::GearboxIn& in, const re::GearboxOut& o, uint8_t wheelsOnGround) {
  PushGain& G = g_gain[At<int16_t>(veh, V_Model)];
  const double ts = TimeStep();
  const uint8_t* h = At<uint8_t*>(veh, V_Handling);
  const bool bike = IsBike(veh);
  if (G.ok && in.dt > 0 && in.v > 3 && in.v < 40) {
    const double drag = At<float>(veh, V_AirResistance) * G.lastV * G.lastV;
    const double r = ((in.v - G.lastV) / G.lastDt + drag + 2 * in.slope) / G.lastA;  // (in.slope: half the game's gravity)
    if (r > 0.05 && r < 3) {
      G.seen += G.lastDt;
      G.k = std::clamp(G.k + (r - G.k) * std::min(1.0, G.lastDt / (G.seen < 1.5 ? 0.35 : 2.5)), 0.25, 1.5);
    }
  }
  G.ok = false;
  if (!o.real) return thrust;  // reverse, a burnout, in the air: the game's own
  // the game's top speed stays (missions and races count on it)
  if (in.v >= At<float>(h + 0x2C, 0x58) * 50.0 * (in.cheat == 1 ? 1.2 : 1.0) && o.accel > 0) return 0;
  double a = o.accel;
  if (a < 0 && (!g_realBrake || in.gas > 0.01)) return 0;  // (off the gas the game asks for none)
  // the game's gravity is twice the real one: the push carries half of a climb, so that it costs what a real one does
  if (in.gas > 0.01 && a > 0 && in.slope > 0) a += in.slope * std::min(1.0, double(in.gas));
  const int driven = bike ? 1 : At<char>(h, 0x74) == '4' ? 4 : 2;
  const double out = a / 2500 * ts / (driven * G.k);
  if (in.gas > 0.5 && a > 1.0 && in.cheat == 0 && !o.shifting && in.brake < 0.01 && !in.handbrake && ts > 0) {
    bool grip = wheelsOnGround >= (bike ? 1 : driven);
    if (!bike) {
      for (int i = 0; i < 4; i++) grip = grip && At<int>(veh, V_WheelState + 4 * i) == 0;  // (1 spinning, 2 sliding, 3 locked)
      grip = grip && std::fabs(At<float>(veh, V_Steer)) < 0.12f;
    }
    G.ok = grip;
    G.lastV = in.v;
    G.lastA = a / G.k;
    G.lastDt = in.dt;
  }
  return float(out);
}

double OnDrive(uint8_t* veh, double thrust, float gas, uint8_t vanillaGear, float vel, uint8_t wheelsOnGround, uint8_t cheat) {
  void* ped = PlayerPed();
  const bool playerDrives = ped && veh == FindPlayerVehicle(-1, false) && At<void*>(veh, V_Driver) == ped;
  if (playerDrives) {
    auto it = g_modelCar.find(At<int16_t>(veh, V_Model));
    if (it == g_modelCar.end()) {
      if (veh == g_veh) Release();
      return thrust;
    }
    if (veh != g_veh || it->first != g_vehModel) {
      std::string part;
      if (veh != g_veh) LeaveCar();
      g_left.erase(veh);
      // a traffic car he takes: its voice goes on, with his gearbox now
      if (auto tr = g_traffic.find(veh); tr != g_traffic.end()) g_traffic.erase(tr);
      g_veh = veh;
      g_vehModel = it->first;
      g_prof = ProfileFor(veh, *it->second, &part, -1);
      g_partCheck = re::AudioNow();
      // this car's line now, its other lines next (no gap when it gets tuned)
      std::vector<int> lines{g_prof, it->second->stock};
      for (const auto& [name, p] : it->second->parts) lines.push_back(p);
      re::AudioPrepare(lines);
      SetUpGearbox(veh, g_prof, g_box, true, g_vanillaDrive);  // the exhaust line does not change the gearbox: set up once per car
      SetUpSourcesSafe(veh, g_srcs, true);
      if (!part.empty()) Log("exhaust part %s -> %s", part.c_str(), g_profiles[size_t(g_prof)].id.c_str());
    } else if (re::AudioNow() - g_partCheck > 0.5) {  // tuned in a garage: the exhaust line changes the sound
      std::string part;
      g_partCheck = re::AudioNow();
      if (const int p = ProfileFor(veh, *it->second, &part, g_prof); p != g_prof) {
        g_prof = p;
        Log("exhaust part %s -> %s", part.empty() ? "(stock)" : part.c_str(), g_profiles[size_t(p)].id.c_str());
      }
    }
  } else if (veh != g_veh) {
    return g_trafficOn || g_left.count(veh) ? OnTraffic(veh, thrust, gas, vanillaGear, vel, wheelsOnGround, cheat) : thrust;
  } else if (At<void*>(veh, V_Driver) && At<void*>(veh, V_Driver) != ped) {
    LeaveCar();  // somebody else drives it now
    return thrust;
  }
  const double now = re::AudioNow();
  const double dt = TimeStep() * 0.02;
  const double dist = playerDrives ? 0 : CamDist(veh);
  if (dist > g_trafficDist) {
    LeaveCar();
    return thrust;
  }

  re::GearboxIn in = GearIn(veh, dt, playerDrives ? gas : 0, vanillaGear, vel, wheelsOnGround, cheat);
  if (g_syncShifts && g_vanillaDrive && playerDrives) FollowGameAudio(veh, in);
  const re::GearboxOut& o = g_box.step(in);
  if (playerDrives && g_realDrive) thrust = RealThrust(veh, float(thrust), in, o, wheelsOnGround);
  else if (playerDrives && !g_vanillaDrive) thrust *= o.thrustMul;

  // where it is heard from
  re::EngineFrame f;
  FillFrame(f, veh, g_prof, in, o);
  const int mode = CamMode();
  const bool inside = playerDrives && mode == 16;  // MODE_1STPERSON: the bonnet / bumper view
  FillPose(f.pose, veh, g_srcs, inside);
  if (!playerDrives) {
    f.gain = DistFade(dist);
    f.light = g_leftFar = IsFar(dist, g_leftFar);
  }
  if (playerDrives && g_telOn) {
    f.telemetry = true;
    const std::string& id = g_profiles[size_t(g_prof)].id;  // engine+line(>part line)
    const size_t plus = id.find('+');
    g_telGame.engine = id.substr(0, plus);
    g_telGame.line = plus == std::string::npos ? "" : id.substr(plus + 1);
    if (const size_t at = g_telGame.line.find('@'); at != std::string::npos) g_telGame.line.resize(at);  // the car's own variant
    if (const size_t gt = g_telGame.line.find('>'); gt != std::string::npos) g_telGame.line = g_telGame.line.substr(gt + 1);
    g_telGame.gear = o.gear;
    g_telGame.gears = int(g_box.spec().ratios.size());
    g_telGame.kmh = in.v * 3.6;
    g_telGame.torque = o.torque;
    g_telGame.lockup = o.lockup;
    g_telGame.thrustMul = o.thrustMul;
    g_telGame.real = g_realDrive;
    g_telGame.accel = o.accel;
    g_telGame.shifting = o.shifting;
    g_telGame.vanillaDrive = g_vanillaDrive;
    {
      const Weather& w = CurrentWeather();
      char b[64];
      snprintf(b, sizeof b, "%s, %02d:%02d", WeatherName(w.type), int(Mem<uint8_t>(0xB70153)), int(Mem<uint8_t>(0xB70152)));
      g_telGame.weather = b;
      g_telGame.airC = w.tempC;
      g_telGame.humidity = w.humidity;
      g_telGame.rain = w.rain;
      g_telGame.wind = w.wind;
      g_telGame.airSpeed = f.airSpeed;
    }
    g_telAt = now;
  }
  double fe = 0;
  const int fl = re::AudioPush(f, &fe);
  ExhaustFlames(veh, g_srcs, fl, fe);
  g_lastTick = now;
  if (fl >= 0) MuteSet(veh + V_Audio, now);

  if (g_log) {
    if (now - g_statT > 30) {
      g_statT = now;
      Log("%.0f km/h, gear %d, %.0f rpm, thrust x%.2f, torque %.0f Nm, boost %.2f, synth %.1f %% of a core, %d voices "
          "(%d traffic cars near, %d at most), game SFX volume %.2f",
          in.v * 3.6, o.gear, o.rpm, o.thrustMul, o.torque, o.boost, re::AudioCpu(), re::AudioVoices(), int(g_traffic.size()),
          g_trafficCap, GameSfxVolume());
    }
  }
  return thrust;
}

// ---- CHud::Draw, called at 0x53E4FF by Render2dStuff: the telemetry panel over the HUD
using HudFn = void(__cdecl*)();
HudFn g_origHud = nullptr;
void __cdecl HudHook() {
  g_origHud();
  if (g_telKey && re::TelemetryKey(g_telKey)) g_telShown = !g_telShown;
  if (!g_telShown || GameSilent()) return;
  const double now = re::AudioNow();
  if (now - g_telAt > 0.3 || !g_veh) return;  // not driving a synthesized car
  re::EngineTelemetry t;
  if (!re::AudioTelemetry(t) || now - t.time > 0.5 || t.profile != g_prof) return;
  g_telGame.cpu = re::AudioCpu();
  g_telGame.voices = re::AudioVoices();
  re::TelemetryDraw(t, g_telGame, g_telScale);
}

double __fastcall DriveHook(void* tr, void*, float* gas, uint8_t* gear, float* gcc, float* vel, float* in1, float* in2,
                           uint8_t wheelsOnGround, uint8_t cheat) {
  const double thrust = g_origDrive(tr, gas, gear, gcc, vel, in1, in2, wheelsOnGround, cheat);
  if (!gear || !gas || !vel || g_modelCar.empty()) return thrust;
  return OnDrive(gear - V_Gear, thrust, *gas, *gear, *vel, wheelsOnGround, cheat);
}
DriveFn g_origBikeDrive = nullptr;
double __fastcall BikeDriveHook(void* tr, void*, float* gas, uint8_t* gear, float* gcc, float* vel, float* in1, float* in2,
                               uint8_t wheelsOnGround, uint8_t cheat) {
  const double thrust = g_origBikeDrive(tr, gas, gear, gcc, vel, in1, in2, wheelsOnGround, cheat);
  if (!gear || !gas || !vel || g_modelCar.empty()) return thrust;
  return OnDrive(gear - V_Gear, thrust, *gas, *gear, *vel, wheelsOnGround, cheat);
}

// ---- CAESound::CalculateVolume, called for every sound at 0x4F041A by CAESoundManager::Service ---------------------
// The engine sounds of the synthesized cars get no volume; its other sounds are left alone.
using CalcFn = void(__thiscall*)(void*);
CalcFn g_origCalc = nullptr;
std::map<int, int> g_seenEngine;  // log: slot << 16 | sfx -> engine index
void __fastcall CalcHook(uint8_t* s) {
  g_origCalc(s);
  void* ent = At<void*>(s, S_Entity);
  // the game's own sounds of a car the scenery hides (its horn, its siren, its engine if not ours): quieter, as ours
  // (the game has no occlusion: cars in a tunnel under the camera honked as if next to it)
  if (g_occludeGame && ent) {
    uint8_t* veh = static_cast<uint8_t*>(ent) - V_Audio;
    if (At<void*>(ent, 4) == veh && (At<uint8_t>(veh, 0x36) & 7) == 2 && veh != FindPlayerVehicle(-1, false)) {
      const double k = Hidden(veh, re::AudioNow(), 150);
      if (k > 0.001) At<float>(s, S_FinalVolume) -= float(18 * k);
    }
  }
  if (g_mutes.empty()) return;
  const Mute* mu = nullptr;
  for (const Mute& m : g_mutes)
    if (m.ent == ent) { mu = &m; break; }
  if (!mu || re::AudioNow() - mu->t > 1.0) return;
  for (int i = 0; i < 12; i++) {
    if (At<uint8_t*>(ent, AE_EngineSounds + 8 * i + 4) != s) continue;
    At<float>(s, S_FinalVolume) = -100.0f;
    if (g_log && g_seenEngine.size() < 64) {
      const int key = (At<int16_t>(s, S_Slot) << 16) | uint16_t(At<int16_t>(s, S_Sfx));
      if (!g_seenEngine.count(key)) {
        g_seenEngine[key] = i;
        Log("vanilla engine sound muted: engine slot %d (type %d), bank slot %d, sfx %d", i, At<int>(ent, AE_EngineSounds + 8 * i),
            At<int16_t>(s, S_Slot), At<int16_t>(s, S_Sfx));
      }
    }
    return;
  }
}

// ---- once per tick of the simulation, not while paused: the call to CTheScripts::Process inside CGame::Process
using VoidFn = void(__cdecl*)();
VoidFn g_origTick = nullptr;
void __cdecl TickHook() {
  g_origTick();
  static bool first = true;
  if (first) {
    first = false;
    const Pool* pool = VehiclePool();
    Log("first tick: room for %d vehicles, model table at %08X", pool ? pool->size : 0, unsigned(reinterpret_cast<uintptr_t>(ModelTable())));
    FindModels();
  }
  g_tick++;
  MoveFlames();
  TrafficScan();
}

// ---- a new game or a load: CGame::ShutDownForRestart deletes every car. Its three calls, the same target
VoidFn g_origRestart[3] = {};
void ForgetCars() {
  Release();
  for (auto& [veh, t] : g_traffic) TrafficStop(veh, t);
  g_traffic.clear();
  g_left.clear();
  g_hide.clear();
  g_mutes.clear();
  for (Flame& f : g_flames) f.veh = nullptr;
}
template <int I> void __cdecl RestartHook() {
  ForgetCars();
  g_origRestart[I]();
}

// ---- start -------------------------------------------------------------------------------------------------------
void ReadSettings() {
  const wchar_t *main = L"RenewedEngine", *real = L"RealisticGearbox", *box = L"Gearbox", *traffic = L"Traffic";
  g_volume = IniNum(main, L"Volume", 0.6, 0.0, 4.0);
  g_muteVanilla = IniBool(main, L"MuteVanillaEngine", true);
  g_syncShifts = IniBool(L"Gearbox", L"SyncShifts", true);
  g_tunnelOn = IniBool(main, L"TunnelEcho", true);
  g_flamesOn = IniBool(main, L"ExhaustFlames", true);
  g_telOn = IniBool(main, L"Telemetry", false);
  g_telKey = int(IniNum(main, L"TelemetryKey", VK_F7, 0, 255));
  g_telScale = float(IniNum(main, L"TelemetryScale", 1.0, 0.5, 2.0));
  g_realDrive = IniBool(real, L"Enabled", false);
  g_realBrake = IniBool(real, L"EngineBraking", true);
  g_realPower = IniNum(real, L"Power", 1.0, 0.3, 3.0);
  g_vanillaDrive = !g_realDrive && IniBool(box, L"VanillaDriving", true);
  g_fdScale = IniNum(box, L"FinalDriveScale", 0, 0, 5);
  g_trafficCars = int(IniNum(traffic, L"Cars", 4, 0, 10));
  g_trafficOn = IniBool(traffic, L"Enabled", true) && g_trafficCars > 0;
  g_trafficCap = g_trafficCars + kFarCars;
  g_trafficDist = IniNum(traffic, L"Distance", 150, 10, 300);
  g_trafficGain = IniNum(traffic, L"Volume", 1.0, 0.0, 2.0);
  g_occludeGame = IniBool(traffic, L"OccludeGameSounds", true);
  Log("volume %.2f, mute vanilla %d, vanilla driving %d", g_volume, int(g_muteVanilla), int(g_vanillaDrive));
  if (g_realDrive) Log("realistic gearbox: on (power x%.2f, engine braking %d): the car is pushed by its own engine", g_realPower, int(g_realBrake));
  Log("traffic: %s, %d cars near and %d further, within %.0f m, volume %.2f", g_trafficOn ? "on" : "off", g_trafficCars, kFarCars, g_trafficDist, g_trafficGain);
}

void Init() {
  g_base = ModulePath(g_self);
  const size_t dot = g_base.find_last_of(L'.'), slash = g_base.find_last_of(L'\\');
  if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash)) g_base.resize(dot);
  g_log = IniBool(L"RenewedEngine", L"Log", true);
  if (g_log) { FILE* f = nullptr; if (_wfopen_s(&f, (g_base + L".log").c_str(), L"w") == 0 && f) fclose(f); }
  Log("RenewedEngine %s", RE_VERSION);
  Log("sync shifts with the game: %d", int(g_syncShifts));
  if (const uint32_t sig = ExeSignature(); sig != 0x94BF) {
    Log("this gta_sa.exe is not version 1.0 US (0x82457C = %08X): RenewedEngine does nothing", unsigned(sig));
    // before the game opens its window, so it cannot end up behind a fullscreen picture
    MessageBoxW(nullptr, L"RenewedEngine needs GTA San Andreas version 1.0 US.\n\nThis gta_sa.exe is another version: the game "
        L"will start without the mod.", L"RenewedEngine", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    return;
  }
  if (!IniBool(L"RenewedEngine", L"Enabled", true)) { Log("off (Enabled=0)"); return; }
  ReadSettings();
  LoadCatalog();
  if (g_cat.vehicles.empty()) { Log("no car has a synthesized engine: nothing to do"); return; }

  // cTransmission::CalculateDriveAcceleration, for the cars and for the bikes (in1, in2 are null there)
  if (!HookCall("cars", 0x6B27F4, &DriveHook, g_origDrive, 0x6D05E0)) return;
  HookCall("bikes", 0x6BA63D, &BikeDriveHook, g_origBikeDrive, 0x6D05E0);
  HookCall("sound volume", 0x4F041A, &CalcHook, g_origCalc, 0x4EFA10);
  HookCall("tick", 0x53BFC7, &TickHook, g_origTick, 0x46A000);
  HookCall("restart 1", 0x748E04, &RestartHook<0>, g_origRestart[0], 0x53C550);
  HookCall("restart 2", 0x748E3E, &RestartHook<1>, g_origRestart[1], 0x53C550);
  HookCall("restart 3", 0x53C758, &RestartHook<2>, g_origRestart[2], 0x53C550);
  if (g_telOn) g_telOn = HookCall("telemetry panel", 0x53E4FF, &HudHook, g_origHud, 0x58FAE0);

  re::AudioHooks h;
  h.volume = &GameSfxVolume;
  h.silent = &GameSilent;
  h.log = &Log;
  re::AudioStart(&g_profiles, h, g_volume, 48000);
}
void StartOnce() {
  static bool done = false;
  if (done) return;
  done = true;
  Init();
}

// Most ASI loaders only load the file, and little is allowed inside DllMain. The game's WinMain begins with
// SystemParametersInfoA(SPI_SETFOREGROUNDLOCKTIMEOUT): the mod starts there, whatever loaded it.
using SysParamsFn = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT);
SysParamsFn g_origSysParams = nullptr;
BOOL WINAPI HookedSysParams(UINT action, UINT param, PVOID data, UINT flags) {
  if (action == SPI_SETFOREGROUNDLOCKTIMEOUT) StartOnce();
  return g_origSysParams(action, param, data, flags);
}
void HookGameStart() {
  auto* const base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
  if (!imports) return;
  for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); d->Name; ++d) {
    if (_stricmp(reinterpret_cast<const char*>(base + d->Name), "user32.dll") != 0 || !d->OriginalFirstThunk) continue;
    auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
    auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
    for (; name->u1.AddressOfData; ++name, ++slot) {
      if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) ||
          std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name, "SystemParametersInfoA") != 0) continue;
      g_origSysParams = reinterpret_cast<SysParamsFn>(slot->u1.Function);
      const auto hook = reinterpret_cast<uintptr_t>(&HookedSysParams);
      Write(reinterpret_cast<uintptr_t>(slot), &hook, sizeof hook);
      return;
    }
  }
}

}  // namespace

// called by Ultimate ASI Loader, before the game's own code
#ifndef RE_NO_EXPORT  // (a test build without it stands for the loaders that only load the file)
extern "C" __declspec(dllexport) void InitializeASI() { StartOnce(); }
#endif

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    g_self = module;
    DisableThreadLibraryCalls(module);
    HookGameStart();
  }
  return TRUE;
}
