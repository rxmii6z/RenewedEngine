// A car's spec sheet (port of src/client/physics/carSpec.ts, read from game/data/cars.json).
#pragma once
#include <array>
#include <string>
#include <utility>
#include <vector>

#include "grw/json.h"

namespace grw {

struct AxleSpec {
  double springRate = 0, bumpDamping = 0, reboundDamping = 0, antiRollBar = 0;
  double bumpTravel = 0, droopTravel = 0, rollCenterHeight = 0;
  double staticCamber = 0, camberGain = 0, toe = 0, bumpSteer = 0, unsprungMass = 0;
};

enum class Drive { RWD, FWD, AWD };
enum class EngineType { Piston, Rotary, Diesel, TwoStroke };  // TwoStroke: a RenewedEngine addition

struct CarSpec {
  std::string id, name, description;
  std::vector<std::pair<std::string, std::string>> facts;

  double curbMass = 0, curbFrontFraction = 0.5, curbCgHeight = 0.5;
  struct Driver { double mass = 75, fromFrontAxle = 1.3, right = 0.35, height = 0.45; } driver;
  std::array<double, 3> inertia{};

  double wheelbase = 0, trackFront = 0, trackRear = 0, length = 0, width = 0, height = 0;
  double frontOverhang = 0, groundClearance = 0;
  // sound sources (design frame: x = left, y = above the ground, z = forward, origin at mid-wheelbase)
  std::vector<std::array<double, 3>> exhaustPos;   // exhaust tips
  std::array<double, 3> intakePos{0, 0.8, 1.4};    // intake mouth
  std::array<double, 3> intakeAxis{0, 0, 1};       // direction it opens towards
  std::array<double, 3> enginePos{0, 0.55, 1.1};   // engine block
  // exhaust line tuning (menu, not in the sheet): elements replaced by a straight pipe
  // 1 catalytic converter(s), 2 centre muffler, 4 rear muffler
  int exhaustMods = 0;

  double wheelRadius = 0.3, wheelInertia = 1, tyreStiffness = 200000, tyreDamping = 400;
  double mu = 1, loadSensitivity = 0.08, peakSlipRatio = 0.1, peakSlipAngleFront = 0.1, peakSlipAngleRear = 0.1;
  double slideGrip = 0.88, relaxationLength = 0.4, casterTrail = 0.02, pneumaticTrail = 0.035;
  double brakeFadeTemp = 450;  // °C: above it, the brakes lose efficiency (carbon: much higher)
  double brakeHeatCapacity = 3500, fuelCapacity = 50, fuelStart = 30, fuelTankFromFrontAxle = 2.5;

  AxleSpec front, rear;
  bool rearLiveAxle = false;

  double idleRpm = 800, redlineRpm = 7000, limiterRpm = 7200;
  std::vector<std::array<double, 2>> torqueCurve;
  double engineInertia = 0.15;
  std::array<double, 2> engineFriction{10, 0.004};
  int cylinders = 4;
  EngineType engineType = EngineType::Piston;
  bool bridgePort = false;
  bool turbo = false, turboParallel = false;
  std::array<double, 2> turboSpool{2500, 2000};
  double turboBoost = 0.7, turboLag = 0.4;

  std::vector<double> gears;
  double finalDrive = 4, drivetrainEfficiency = 0.9, clutchMaxTorque = 400, launchRpm = 0, shiftTime = 0.3;
  double lsdPreload = 0, lsdPowerRamp = 0;
  Drive drive = Drive::RWD;
  std::array<double, 2> awdFront{0.1, 0.5};

  double brakeTorqueFront = 0, brakeTorqueRear = 0, handbrakeTorque = 0, maxSteer = 0.6, steerSpeed = 2;
  double dragCoefficient = 0.35, frontalArea = 1.9, liftAreaFront = 0, liftAreaRear = 0;
  unsigned bodyColor = 0xffffff, lowerColor = 0x222222;

  /** the whole original sheet (acoustics, exhausts...: read by the engine synth) */
  json::Value raw;
};

CarSpec carFromJson(const json::Value& v);
std::vector<CarSpec> loadCars(const std::string& path, std::string* err = nullptr);

}  // namespace grw
