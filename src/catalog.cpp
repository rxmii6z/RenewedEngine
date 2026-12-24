#include "catalog.h"

#include <algorithm>
#include <cctype>

#include "grw/json.h"

namespace re {

namespace {

using grw::json::Value;

std::string Lower(std::string s) {
  for (char& c : s) c = char(tolower(static_cast<unsigned char>(c)));
  return s;
}

Value* FindMut(Value& o, std::string_view k) {
  if (!o.isObject()) return nullptr;
  for (auto& [key, v] : o.obj)
    if (key == k) return &v;
  return nullptr;
}
Value& Child(Value& o, const std::string& k) {
  if (!o.isObject()) {
    o = Value();
    o.type = Value::Type::Object;
  }
  if (Value* v = FindMut(o, k)) return *v;
  o.obj.emplace_back(k, Value());
  return o.obj.back().second;
}
Value Num(double x) {
  Value v;
  v.type = Value::Type::Number;
  v.num = x;
  return v;
}
Value Str(const std::string& s) {
  Value v;
  v.type = Value::Type::String;
  v.str = s;
  return v;
}
// objects merge key by key, anything else is replaced
void Merge(Value& dst, const Value& src) {
  if (dst.isObject() && src.isObject()) {
    for (const auto& [k, v] : src.obj) {
      if (Value* d = FindMut(dst, k)) Merge(*d, v);
      else dst.obj.emplace_back(k, v);
    }
  } else {
    dst = src;
  }
}
void Erase(Value& o, std::string_view k) {
  if (!o.isObject()) return;
  o.obj.erase(std::remove_if(o.obj.begin(), o.obj.end(), [&](const auto& p) { return p.first == k; }), o.obj.end());
}

// Puts exhaust line `ex` on profile `p`: its own line and tips, or a change of the line already there (base: stock).
void ApplyExhaust(Value& p, const Value& ex) {
  Value& ac = Child(p, "acoustics");
  if (const Value* own = ex.find("line")) {
    Child(ac, "line") = *own;
    if (const Value* d = ex.find("dual")) Child(ac, "dual") = *d;
    if (const Value* tips = ex.find("tips")) Child(ac, "tips") = *tips;
  } else {
    Value& line = Child(ac, "line");
    if (!line.isArray()) line.type = Value::Type::Array;
    // dropped parts become a plain pipe of the same length (diameter of the pipe before them, else of the one after).
    // "premuffler": every muffler but the last one (a tuning line keeps only its final silencer)
    for (const Value& k : ex["drop"].arr) {
      const std::string want = k.string();
      int lastMuffler = -1;
      for (size_t i = 0; i < line.arr.size(); i++)
        if (line.arr[i]["k"].string() == "muffler") lastMuffler = int(i);
      double lastD = 0;
      for (size_t i = 0; i < line.arr.size(); i++) {
        Value& e = line.arr[i];
        const std::string kind = e["k"].string();
        const bool hit = kind == want || (want == "premuffler" && kind == "muffler" && int(i) != lastMuffler);
        if (kind == "pipe") lastD = e["d"].number();
        else if (hit) {
          double d = lastD;
          for (size_t j = i + 1; d <= 0 && j < line.arr.size(); j++)
            if (line.arr[j]["k"].string() == "pipe") d = line.arr[j]["d"].number();
          Child(e, "k") = Str("pipe");
          if (d > 0) Child(e, "d") = Num(d);
          Erase(e, "type");
        }
      }
    }
    const double pipeK = ex["pipeScale"].number(1), lenK = ex["lenScale"].number(1);
    const Value& mk = ex["mufflerScale"];
    for (Value& e : line.arr) {
      const std::string kind = e["k"].string();
      if (kind == "pipe") Child(e, "d") = Num(e["d"].number() * pipeK);
      if (kind == "pipe") Child(e, "len") = Num(e["len"].number() * lenK);
      if (kind == "muffler" && ex.find("mufflerType")) Child(e, "type") = ex["mufflerType"];
      if (kind == "muffler" && mk.isArray()) {
        Child(e, "len") = Num(e["len"].number() * mk[0].number(1));
        Child(e, "d") = Num(e["d"].number() * mk[1].number(1));
      }
    }
    Value& tips = Child(ac, "tips");
    if (const Value* t = ex.find("tips")) Merge(tips, *t);
    if (const Value* tk = ex.find("tipScale")) Child(tips, "d") = Num(tips["d"].number(45) * tk->number(1));
  }
  if (const Value* st = ex.find("soundTone")) Merge(Child(p, "soundTone"), *st);
  if (const Value* af = ex.find("afterfire")) Merge(Child(p, "afterfire"), *af);
  if (const Value* g = ex.find("gainScale")) {
    Value& tone = Child(p, "soundTone");
    Child(tone, "gain") = Num(tone["gain"].number(1) * g->number(1));
  }
  if (const Value* pa = ex.find("popinessAdd"))
    Child(p, "popiness") = Num(std::clamp(p["popiness"].number(0.6) + pa->number(), 0.0, 1.5));
}

}  // namespace

Catalog LoadCatalog(const std::string& dir, const std::map<std::string, std::string>& engineOverride,
                    const std::map<std::string, std::vector<std::string>>& mountable, CatalogLog log) {
  Catalog cat;
  auto read = [&](const char* file) {
    std::string err;
    Value v = grw::json::parseFile(dir + "\\" + file, &err);
    if (!err.empty() || !v.isObject()) log("%s: %s", file, err.empty() ? "not a JSON object" : err.c_str());
    return v;
  };
  const Value engines = read("engines.json"), exhausts = read("exhausts.json"), vehicles = read("vehicles.json");
  for (const auto& [k, v] : engines.obj) cat.engines += k[0] != '_';
  for (const auto& [k, v] : exhausts.obj) cat.exhausts += k[0] != '_';

  std::map<std::string, int> byId;  // profile id -> index
  // one profile: engine + vehicle overrides + stock line (+ tuning line)
  auto profile = [&](const std::string& car, const std::string& engId, const Value& veh, const std::string& stockId,
                     const std::string& exId) -> int {
    const Value* eng = engines.find(engId);
    const Value* stock = exhausts.find(stockId);
    const Value* ex = exhausts.find(exId);
    if (!stock || !stock->find("line")) {
      log("%s: stock exhaust '%s' missing, or it has no 'line'", car.c_str(), stockId.c_str());
      return -1;
    }
    if (!ex) {
      log("%s: exhaust '%s' missing", car.c_str(), exId.c_str());
      return -1;
    }
    const Value* set = veh.find("set");
    const Value* own = veh.find("line");  // this car's changes to the stock line (the keys of a relative line)
    // a tuning line may change the stock line (base: stock): the stock line is part of the id
    std::string id = engId + "+" + stockId + (exId != stockId ? ">" + exId : "");
    const Value* box = veh.find("transmission");
    if ((set && set->size()) || (own && own->size()) || (box && box->size())) id += "@" + car;
    if (auto it = byId.find(id); it != byId.end()) return it->second;
    Value p = *eng;
    for (const char* k : {"stockExhaust", "basis", "name", "exhaust"}) Erase(p, k);
    if (set) Merge(p, *set);
    // a car that names another gearbox type starts from its own settings, not from the engine's other type
    if (box) {
      if (box->find("type")) Child(p, "transmission") = *box;
      else Merge(Child(p, "transmission"), *box);
    }
    ApplyExhaust(p, *stock);
    if (own && own->isObject()) ApplyExhaust(p, *own);
    if (exId == stockId) {
      // as it left the factory: hushed (stockGain, which a tuning line does not inherit), and its fuelling set clean: it hardly pops
      const Value& tone = p["soundTone"];
      if (const Value* g = stock->find("stockGain")) Child(Child(p, "soundTone"), "gain") = Num(tone["gain"].number(1) * g->number(1));
      bool silenced = false;
      for (const Value& e : p["acoustics"]["line"].arr) silenced |= e["k"].string() == "muffler" && e["type"].string() != "straight";
      if (silenced && p.find("afterfire") && !p["afterfire"].find("factory")) Child(Child(p, "afterfire"), "factory") = Num(0.85);
    } else {
      // the synth calibrates its level on acoustics.line / tips (the stock line), then fits tunedLine / tunedTips:
      // a freer line comes out louder, as it would on a real car
      Value& ac = Child(p, "acoustics");
      const Value stockLine = ac["line"], stockTips = ac["tips"];
      ApplyExhaust(p, *ex);
      Value& ac2 = Child(p, "acoustics");  // copies first: Child() may grow the object and move its members
      const Value tunedLine = ac2["line"], tunedTips = ac2["tips"];
      Child(ac2, "tunedLine") = tunedLine;
      Child(ac2, "tunedTips") = tunedTips;
      Child(ac2, "line") = stockLine;
      Child(ac2, "tips") = stockTips;
    }
    Child(p, "id") = Str(id);
    Child(p, "name") = Str((*eng)["name"].string() + " / " + (*ex)["name"].string());
    cat.profiles.push_back(grw::carFromJson(p));
    Transmission tr;
    const Value& tj = p["transmission"];
    const std::string type = Lower(tj["type"].string());
    tr.kind = type == "converter" ? BoxKind::Converter : type == "driver" ? BoxKind::Driver : BoxKind::DualClutch;
    tr.style = Lower(tj["style"].string());
    tr.upLight = tj["upLight"].number(-1);
    tr.upFull = tj["upFull"].number(-1);
    tr.lockup = int(tj["lockup"].number(-1));
    if (const Value* b = tj.find("blip")) tr.blip = b->boolean() ? 1 : 0;
    tr.upTime = tj["upTime"].number(-1);
    tr.downTime = tj["downTime"].number(-1);
    tr.slip = tj["slip"].number(-1);
    tr.stall = tj["stall"].number(-1);
    cat.boxes.push_back(tr);
    return byId[id] = int(cat.profiles.size() - 1);
  };

  const Value& parts = vehicles["parts"];
  for (const auto& [carKey, veh] : vehicles["vehicles"].obj) {
    const std::string car = Lower(carKey);
    std::string engId = veh["engine"].string();
    if (auto it = engineOverride.find(car); it != engineOverride.end()) engId = it->second;
    if (engId.empty() || engId == "none" || engId == "off") continue;
    const Value* eng = engines.find(engId);
    if (!eng || !eng->isObject()) {
      if (engineOverride.count(car)) log("%s: engine '%s' not found in engines.json", car.c_str(), engId.c_str());
      cat.planned++;
      continue;
    }
    const std::string stockId = veh["exhaust"].string().empty() ? (*eng)["stockExhaust"].string() : veh["exhaust"].string();
    CatalogVehicle cv;
    cv.name = car;
    cv.engine = engId;
    cv.stock = profile(car, engId, veh, stockId, stockId);
    if (cv.stock < 0) continue;
    if (const Value* at = veh.find("exhaustAt"); at && at->isArray() && at->arr.size() == 3) {
      cv.exhaustSet = true;
      for (int k = 0; k < 3; k++) cv.exhaustAt[k] = float(at->arr[size_t(k)].number());
    }
    Value all = parts;  // the generic parts, then this car's own
    if (const Value* own = veh.find("parts")) Merge(all, *own);
    const auto mount = mountable.find(car);
    // a car the game cannot tune (not in carmods.dat) has no exhaust part: its model has no part frames to ask about
    if (!mountable.empty() && mount == mountable.end()) all = Value();
    for (const auto& [part, ex] : all.obj) {
      if (!exhausts.find(ex.string())) continue;  // not written yet: the stock sound stays
      if (mount != mountable.end() && std::find(mount->second.begin(), mount->second.end(), Lower(part)) == mount->second.end())
        continue;
      const int i = profile(car, engId, veh, stockId, ex.string());
      if (i >= 0) cv.parts[Lower(part)] = i;
    }
    cat.vehicles[car] = std::move(cv);
  }
  return cat;
}

const char* BoxName(BoxKind k) {
  return k == BoxKind::Converter ? "torque converter" : k == BoxKind::Driver ? "manual, shifted for you" : "dual clutch";
}

// Defaults by type and style. A style is the way the box is driven: shift points and shift times.
//   calm: short-shifts, slow shifts (an old automatic, a relaxed driver)
//   normal: everyday driving
//   sporty: holds the gears, quick shifts, blips on the way down
//   truck: shifts high in a narrow band, slow shifts
void ApplyTransmission(GearboxSpec& gs, const Transmission& t, const grw::CarSpec& sp) {
  const double launch = sp.launchRpm > 0 ? sp.launchRpm : 0.5 * sp.redlineRpm;
  // [lo, hi] kept in order for slow-revving engines (a truck: idle 600, redline 2100)
  auto band = [&](double v, double lo, double hi) {
    hi = std::min(hi, 0.85 * sp.redlineRpm);
    lo = std::min(lo, hi);
    return std::clamp(v, lo, hi);
  };
  const BoxKind k = t.kind;
  const std::string style = !t.style.empty() ? t.style : k == BoxKind::DualClutch ? "sporty" : "normal";
  const int si = style == "calm" ? 0 : style == "sporty" ? 2 : style == "truck" ? 3 : 1;
  static const double kUpLight[4] = {0.3, 0.36, 0.48, 0.68}, kUpFull[4] = {0.86, 0.92, 0.97, 0.95};
  // shift times by type and style (s)
  static const double kConv[4] = {0.6, 0.45, 0.32, 0.7}, kDriver[4] = {0.85, 0.6, 0.4, 1.1}, kDual[4] = {0.3, 0.22, 0.14, 0.3};
  gs.kind = k;
  double up, down, slip = 0, stall;
  switch (k) {
    case BoxKind::Converter:
      up = kConv[si], down = 0.75 * kConv[si], slip = 0.04;
      // (a truck's engine turns slowly: its converter must not stall near its redline)
      stall = band(0.38 * sp.redlineRpm, std::min(sp.idleRpm + 1200.0, 0.55 * sp.redlineRpm), 3600.0);
      break;
    case BoxKind::Driver:
      up = kDriver[si], down = 0.9 * kDriver[si];
      stall = band(launch, sp.idleRpm + 1000, std::max(0.6 * sp.redlineRpm, sp.idleRpm + 400));
      break;
    default:
      up = kDual[si], down = 1.15 * kDual[si];
      stall = band(launch, sp.idleRpm + 1500, 0.7 * sp.redlineRpm);
  }
  gs.upTime = t.upTime > 0 ? t.upTime : up;
  gs.downTime = t.downTime > 0 ? t.downTime : down;
  gs.slip = t.slip >= 0 ? t.slip : slip;
  gs.stall = t.stall > 0 ? t.stall : stall;
  gs.upLight = t.upLight > 0 ? t.upLight : kUpLight[si];
  gs.upFull = t.upFull > 0 ? t.upFull : kUpFull[si];
  gs.lockupGear = k == BoxKind::Converter ? std::max(0, t.lockup) : 0;
  gs.blip = t.blip >= 0 ? t.blip == 1 : (k != BoxKind::Converter && si == 2);
  // on its own, the engine slows by its friction and pumping against its flywheel (Gearbox::freeFall): its size
  // from the bore and stroke (else its torque), the converter's impeller adds to the flywheel
  const grw::json::Value& A = sp.raw["acoustics"];
  const double bore = A["bore"].number(0), stroke = A["stroke"].number(0);
  double tmax = 0;
  for (const auto& p : sp.torqueCurve) tmax = std::max(tmax, p[1]);
  const bool rotary = sp.engineType == grw::EngineType::Rotary;
  gs.displacement = bore > 0 && stroke > 0 ? 3.14159265 / 4 * bore * bore * stroke * sp.cylinders * 1e-6
                    : std::max(0.05, tmax / (sp.turbo ? 140.0 : 95.0)) * (rotary ? 0.7 : 1);  // a rotary rubs less
  gs.diesel = sp.engineType == grw::EngineType::Diesel;
  gs.twoStroke = sp.engineType == grw::EngineType::TwoStroke;
  gs.cylinders = sp.cylinders;
  // a car's flywheel grows with its engine (a street flywheel: 0.05 + 0.045 kg m2 per litre, a race one ~60 %, a
  // diesel's twice); a bike's (light inertia in the sheet) is its own
  const std::string lt = sp.raw["limiterType"].string();
  const double typical = gs.diesel ? 0.1 * gs.displacement + 0.05 : (lt == "race" ? 0.6 : 1.0) * (0.05 + 0.045 * gs.displacement);
  const double fly = sp.engineInertia >= 0.08 ? std::max(sp.engineInertia, typical) : std::max(0.005, sp.engineInertia);
  gs.inertia = fly * (k == BoxKind::Converter ? 1.25 : 1) + (k == BoxKind::Converter ? 0.008 * gs.displacement : 0);
  // the fuel system: a race engine falls freely, an old carburettor's throttle shuts at once, a modern ECU's
  // dashpot (and its idle air) holds the revs up and lets them down slowly
  gs.hang = lt == "race" ? 1.0 : lt == "hard" ? 0.8 : lt == "soft" ? 0.5 : lt == "governor" ? 0.6 : 0.6;
  {
    Gearbox g;
    g.setSpec(gs);
    gs.revDrop = g.freeFallAt(4000);
  }
}

}  // namespace re
