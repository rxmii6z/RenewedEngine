// RenewedEngine: the telemetry panel. What the engine simulates (revs, pressures, temperatures, turbo, afterfire) and
// what the gearbox does, drawn with the game's own font over the HUD while the player drives a synthesized car.
#pragma once
#include <string>

#include "audio.h"

namespace re {

// the game thread's side: the gearbox and the car
struct GameTelemetry {
  std::string engine, line;  // the engine's and the exhaust line's names
  int gear = 1, gears = 5;
  double kmh = 0, torque = 0, lockup = 0, thrustMul = 1;
  bool shifting = false, vanillaDrive = true;
  bool real = false;  // the realistic gearbox pushes the car: accel (m/s2)
  double accel = 0;
  double cpu = 0;
  std::string weather;  // the game's weather and hour
  double airC = 20, humidity = 0.5, rain = 0, wind = 0, airSpeed = 0;
  int voices = 0;
};

/** draws the panel; scale 1 = the default size. Game thread, from the HUD's drawing */
void TelemetryDraw(const EngineTelemetry& t, const GameTelemetry& g, float scale);

/** key pressed since the last call, only while the game window is in front */
bool TelemetryKey(int vk);

}  // namespace re
