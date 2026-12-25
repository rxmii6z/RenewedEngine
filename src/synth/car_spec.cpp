#include "grw/car_spec.h"

namespace grw {

CarSpec carFromJson(const json::Value& v) {
  CarSpec c;
  c.id = v["id"].string();
  c.name = v["name"].string();
#define N(field) c.field = v[#field].number(c.field)
  N(wheelRadius);
  N(idleRpm); N(redlineRpm); N(limiterRpm);
  N(engineInertia);
  N(turboBoost);
  N(finalDrive); N(drivetrainEfficiency); N(launchRpm);
#undef N
  for (const json::Value& p : v["torqueCurve"].arr) c.torqueCurve.push_back({p[0].number(), p[1].number()});
  c.cylinders = int(v["cylinders"].number(4));
  const std::string& et = v["engineType"].string();
  c.engineType = et == "rotary" ? EngineType::Rotary : et == "diesel" ? EngineType::Diesel : et == "2-stroke" ? EngineType::TwoStroke : EngineType::Piston;
  c.bridgePort = v["rotaryPort"].string() == "bridge";
  c.turbo = v["turbo"].boolean();
  c.turboParallel = v["turboParallel"].boolean();
  if (const json::Value& s = v["turboSpool"]; s.isArray()) c.turboSpool = {s[0].number(c.turboSpool[0]), s[1].number(c.turboSpool[1])};
  for (const json::Value& g : v["gears"].arr) c.gears.push_back(g.number());
  c.raw = v;
  return c;
}

}  // namespace grw
