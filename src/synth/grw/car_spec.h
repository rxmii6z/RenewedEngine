// What the synth and the gearbox read of a car: the numbers they share, and the whole sheet for the rest.
#pragma once
#include <array>
#include <string>
#include <vector>

#include "grw/json.h"

namespace grw {

enum class EngineType { Piston, Rotary, Diesel, TwoStroke };

struct CarSpec {
  std::string id, name;
  double wheelRadius = 0.3;
  double idleRpm = 800, redlineRpm = 7000, limiterRpm = 7200;
  std::vector<std::array<double, 2>> torqueCurve;  // {rpm, Nm}
  double engineInertia = 0.15;
  int cylinders = 4;
  EngineType engineType = EngineType::Piston;
  bool bridgePort = false;
  bool turbo = false, turboParallel = false;
  std::array<double, 2> turboSpool{2500, 2000};
  double turboBoost = 0.7;
  std::vector<double> gears;  // reverse, neutral, 1st...
  double finalDrive = 4, drivetrainEfficiency = 0.9, launchRpm = 0;

  /** the whole sheet (acoustics, tone, afterfire...: read by the engine synth) */
  json::Value raw;
};

CarSpec carFromJson(const json::Value& v);

}  // namespace grw
