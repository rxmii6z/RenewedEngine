// The engine catalog: data/engines.json + data/exhausts.json + data/vehicles.json, put together into one synth
// profile per (engine, exhaust line) actually used. See docs/DATA_FORMAT.md.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "gearbox.h"
#include "grw/car_spec.h"

namespace re {

struct CatalogVehicle {
  std::string name;                  // model name of data/vehicles.ide, lower case
  std::string engine;                // engine id
  int stock = -1;                    // profile with the stock exhaust line
  std::map<std::string, int> parts;  // exhaust tuning part (model name, lower case) -> profile
  // "exhaustAt": where the exhaust is heard from when the model's exhaust frame is wrong (side pipes, zoomies):
  // side (-1 left .. 1 right, 0 = both sides), along (0 front .. 1 back), height (0 bottom .. 1 top) of the car's box
  bool exhaustSet = false;
  float exhaustAt[3] = {0, 1, 0.3f};
};

/** the car's own gearbox ("transmission" in the engine or the car, see docs/DATA_FORMAT.md); -1 = the default of
 *  its type and style */
struct Transmission {
  BoxKind kind = BoxKind::DualClutch;
  std::string style;                  // calm, normal, sporty, truck
  double upTime = -1, downTime = -1;  // s
  double slip = -1;                   // torque converter slip at full throttle (0.03 = 3 %)
  double stall = -1;                  // rpm the engine reaches at full throttle from standstill
  double upLight = -1, upFull = -1;   // up-shift rpm at light and full throttle, share of the redline
  int lockup = -1;                    // converter: lock-up from this gear (0 = none)
  int blip = -1;                      // driver: blip on the way down (0 / 1)
};

struct Catalog {
  std::vector<grw::CarSpec> profiles;
  std::vector<Transmission> boxes;  // one per profile
  std::map<std::string, CatalogVehicle> vehicles;  // only the cars whose engine exists
  int engines = 0, exhausts = 0, planned = 0;      // planned: cars waiting for their engine
};

using CatalogLog = void (*)(const char* fmt, ...);

/** Reads the three files of `dir`. `engineOverride` (car -> engine id, or "off") comes from the ini; `mountable`
 *  (car -> its tuning parts, data/carmods.dat) keeps only the exhaust parts a car can get (a car not in it: all). */
Catalog LoadCatalog(const std::string& dir, const std::map<std::string, std::string>& engineOverride,
                    const std::map<std::string, std::vector<std::string>>& mountable, CatalogLog log);

/** the gearbox's behaviour from the car's transmission */
void ApplyTransmission(GearboxSpec& gs, const Transmission& t, const grw::CarSpec& sp);

const char* BoxName(BoxKind k);

}  // namespace re
