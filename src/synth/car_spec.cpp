#include <algorithm>
#include "grw/car_spec.h"

namespace grw {

namespace {
AxleSpec axle(const json::Value& a) {
  AxleSpec s;
  s.springRate = a["springRate"].number();
  s.bumpDamping = a["bumpDamping"].number();
  s.reboundDamping = a["reboundDamping"].number();
  s.antiRollBar = a["antiRollBar"].number();
  s.bumpTravel = a["bumpTravel"].number();
  s.droopTravel = a["droopTravel"].number();
  s.rollCenterHeight = a["rollCenterHeight"].number();
  s.staticCamber = a["staticCamber"].number();
  s.camberGain = a["camberGain"].number();
  s.toe = a["toe"].number();
  s.bumpSteer = a["bumpSteer"].number();
  s.unsprungMass = a["unsprungMass"].number();
  return s;
}
std::array<double, 2> pair(const json::Value& v, std::array<double, 2> def) {
  return v.isArray() ? std::array<double, 2>{v[0].number(def[0]), v[1].number(def[1])} : def;
}
}  // namespace

CarSpec carFromJson(const json::Value& v) {
  CarSpec c;
  c.id = v["id"].string();
  c.name = v["name"].string();
  c.description = v["description"].string();
  for (const json::Value& f : v["facts"].arr) c.facts.emplace_back(f[0].string(), f[1].string());
#define N(field) c.field = v[#field].number(c.field)
  N(curbMass); N(curbFrontFraction); N(curbCgHeight);
  c.driver.mass = v["driver"]["mass"].number(c.driver.mass);
  c.driver.fromFrontAxle = v["driver"]["fromFrontAxle"].number(c.driver.fromFrontAxle);
  c.driver.right = v["driver"]["right"].number(c.driver.right);
  c.driver.height = v["driver"]["height"].number(c.driver.height);
  for (int i = 0; i < 3; i++) c.inertia[i] = v["inertia"][i].number();
  N(wheelbase); N(trackFront); N(trackRear); N(length); N(width); N(height); N(frontOverhang); N(groundClearance);
  N(wheelRadius); N(wheelInertia); N(tyreStiffness); N(tyreDamping); N(mu); N(loadSensitivity); N(peakSlipRatio);
  N(peakSlipAngleFront); N(peakSlipAngleRear); N(slideGrip); N(relaxationLength); N(casterTrail); N(pneumaticTrail);
  N(brakeHeatCapacity); N(brakeFadeTemp); N(fuelCapacity); N(fuelStart); N(fuelTankFromFrontAxle);
  c.front = axle(v["front"]);
  c.rear = axle(v["rear"]);
  c.rearLiveAxle = v["rearLiveAxle"].boolean();
  N(idleRpm); N(redlineRpm); N(limiterRpm);
  for (const json::Value& p : v["torqueCurve"].arr) c.torqueCurve.push_back({p[0].number(), p[1].number()});
  N(engineInertia);
  c.engineFriction = pair(v["engineFriction"], c.engineFriction);
  c.cylinders = int(v["cylinders"].number(4));
  const std::string& et = v["engineType"].string();
  c.engineType = et == "rotary" ? EngineType::Rotary : et == "diesel" ? EngineType::Diesel : et == "2-stroke" ? EngineType::TwoStroke : EngineType::Piston;
  c.bridgePort = v["rotaryPort"].string() == "bridge";
  c.turbo = v["turbo"].boolean();
  c.turboParallel = v["turboParallel"].boolean();
  c.turboSpool = pair(v["turboSpool"], c.turboSpool);
  N(turboBoost); N(turboLag);
  for (const json::Value& g : v["gears"].arr) c.gears.push_back(g.number());
  N(finalDrive); N(drivetrainEfficiency); N(clutchMaxTorque); N(launchRpm); N(shiftTime); N(lsdPreload); N(lsdPowerRamp);
  const std::string& d = v["drive"].string();
  c.drive = d == "fwd" ? Drive::FWD : d == "awd" ? Drive::AWD : Drive::RWD;
  c.awdFront = pair(v["awdFront"], c.awdFront);
  N(brakeTorqueFront); N(brakeTorqueRear); N(handbrakeTorque); N(maxSteer); N(steerSpeed);
  N(dragCoefficient); N(frontalArea); N(liftAreaFront); N(liftAreaRear);
#undef N
  for (const json::Value& e : v["exhaust"].arr) c.exhaustPos.push_back({e[0].number(), e[1].number(), e[2].number()});
  {
    // default: front engine, air intake behind the grille
    const double front = c.wheelbase / 2;
    c.intakePos = {0, std::max(0.5, c.height * 0.6), front + c.frontOverhang * 0.6};
    c.enginePos = {0, std::max(0.35, c.height * 0.42), front - 0.1};
    const json::Value& ss = v["soundSources"];
    auto vec = [](const json::Value& a, std::array<double, 3>& o) {
      if (a.arr.size() == 3) o = {a[0].number(), a[1].number(), a[2].number()};
    };
    vec(ss["intake"], c.intakePos);
    vec(ss["intakeAxis"], c.intakeAxis);
    vec(ss["engine"], c.enginePos);
  }
  c.bodyColor = unsigned(v["colors"]["body"].number(c.bodyColor));
  c.lowerColor = unsigned(v["colors"]["lower"].number(c.lowerColor));
  c.raw = v;
  return c;
}

std::vector<CarSpec> loadCars(const std::string& path, std::string* err) {
  std::vector<CarSpec> out;
  json::Value v = json::parseFile(path, err);
  for (const json::Value& c : v.arr) out.push_back(carFromJson(c));
  return out;
}

}  // namespace grw
