# RenewedEngine for developers

## How it works, in short

```
game thread                                  audio thread (XAudio2, 48 kHz)
-----------                                  ------------------------------
drive hook (speed, pedal, gear)              synth: cylinders -> manifold -> pipes -> muffler
  -> gearbox (revs, throttle, load)                 + intake, turbo, gears, afterfire, limiter
  -> car matrix, camera, occlusion, tunnel   render: placement on the car, cabin mix,
  -> EngineFrame  ------------------------>          occlusion, tunnel reflections, reverb
sound volume hook (mutes the game's engine,
  muffles the hidden cars)
```

- **The game thread** only reads a few values per physics step (speed, pedal, gear, the car's matrix and the
  camera), runs the gearbox and pushes a small frame. It never waits for the audio.
- **The gearbox** (`src/gearbox.cpp`) turns the game's speed and pedal into the revs, the throttle and the load of
  that car's own transmission: converter slip and lock-up, clutch, shift times, blips, flat shifts. With
  `[RealisticGearbox]` it also gives the car its push.
- **The synth** (`src/synth`) is a physical engine model. Each cylinder (or rotor face) has its own volume, gas, burn and
  valves or ports. A waveguide network carries what leaves it through the manifold and the exhaust line. A thermal
  model sets the gas temperature and so the speed of sound in the pipes. On top of that run the intake, a mechanical
  turbo model (compressor map, surge, wastegate, blow-off valve), the afterfire (unburnt fuel carried cell by cell down
  the line) and the rev limiter.
- **The render** (`src/render.cpp`) places the exhaust, the intake and the engine block on the car model, makes the
  cabin mix for the in-car view, and adds occlusion, the tunnel's reflections and a small reverb.

The full description, with every game address used, is in [HOW_IT_WORKS.md](HOW_IT_WORKS.md).

## Source layout

| Path | What it is |
|---|---|
| `src/main.cpp` | the ASI: hooks, the player's car, traffic selection, occlusion and tunnel probes, the ini |
| `src/gearbox.*` | each car's transmission, fitted to the game's handling |
| `src/catalog.*` | loads `engines.json`, `exhausts.json` and `vehicles.json` and merges them into one spec per car and exhaust part |
| `src/audio.*` | the XAudio2 thread, voices, synth pool and background calibration |
| `src/render.*` | placement, cabin mix, occlusion, tunnel, reverb, limiter |
| `src/synth/` | the engine synth (`engine_synth.cpp`), the turbo (`turbo.cpp`), the car spec and a small JSON reader |
| `tests/offline.cpp` | `RenewedEngineTest`: renders a car offline to WAV + CSV, no game needed |
| `data/` | the engines, exhaust lines, vehicles, and the default ini |
| `tools/vehicle_table.py` | rebuilds the vehicle table of `docs/VEHICLES.md` from the game's data files |

## Build

Visual Studio 2022 (C++20), **32-bit**, because the game is 32-bit:

```
cmake -S . -B build -A Win32
cmake --build build --config Release
```

`build/Release/RenewedEngine.asi` is the plugin. The C runtime is linked statically, so no redistributable is needed.
To install a build, copy the asi into the game's `scripts` folder and `data/*.json` into `scripts/RenewedEngine/`.

## Settings that are not in the ini

They work when you add them to `RenewedEngine.ini`, in their section.

| Setting | Default | What it does |
|---|---|---|
| `[RenewedEngine] Enabled` | `1` | `0` = the mod does nothing |
| `[RenewedEngine] Log` | `1` | writes `RenewedEngine.log` next to the asi |
| `[RenewedEngine] TelemetryKey` | `118` | the key that hides or shows the panel (a Windows virtual key code, 118 = F7) |
| `[RenewedEngine] TelemetryScale` | `1.0` | size of the panel |
| `[Gearbox] VanillaDriving` | `1` | `0` = the game's push follows the engine's torque and ratios, with the same overall performance |
| `[Gearbox] FinalDriveScale` | `0` | `0` = the final drive is fitted to the top speed of the car; a number multiplies the one of its engine instead |
| `[Traffic] Distance` | `150` | how far, in metres, the traffic gets the new sound |
| `[Traffic] OccludeGameSounds` | `1` | the horn and the siren of a car hidden by the scenery are muffled too |

## Offline test tool

`RenewedEngineTest` drives a car through a scenario, with the game's thrust model and the gearbox, and writes the
sound (`<car>_<exhaust part>_<scenario>_<view>.wav`) and the steps (`.csv`):

```
RenewedEngineTest <data dir> <car>[:<exhaust part>] <out dir> [scenario]
RenewedEngineTest data sultan:exh_a_s out full
```

| Scenario | What it does |
|---|---|
| `full` (default) | free revs, launch, full throttle through the gears, lift, part throttle, kickdown, brake |
| `city` | part-throttle driving: away, cruise, kickdown, lift, brake |
| `drive` | as with a keyboard: full gas, lifts, brakings, full gas again in a high gear |
| `idle` | idle with two blips in neutral |
| `pops` | idle with a set of afterfire pops of growing energy |
| `lift` | full throttle, then a lift with light braking down to idle (turbo flutter, blow-off) |
| `limit` | 4 s on the rev limiter with the handbrake on |

Environment variables:
- `RE_VIEW=in` renders the cabin mix instead of the chase camera.
- `RE_CAR=gears,top speed,acceleration,k` sets the handling of another car.
- `RE_TUNNEL=<metres to the walls>` puts the car in a tunnel.
- `RE_VANILLADRIVE=1` uses the game's thrust.
- `RE_REAL=<kg>,<air drag of handling.cfg>,<grip m/s2>[,<slope m/s2>]` drives with `[RealisticGearbox]`.
- `RE_DRIVEONLY=1` writes the driving csv only, without the sound (fast).
- `RE_EDDY=<k>` sets the exhaust gas's turbulence (1 = as set, 0 = off).
- `RE_TBLOG=1` logs the turbo to a CSV.
- `RE_TURBOONLY=1` renders the turbo alone.
- `RE_TELLOG=1` prints the telemetry panel's values every 0.5 s (`RE_TELLOG=0.1`: every 0.1 s).
- `RE_STEEP=<k>` and `RE_JET=<k>` set the exhaust waves' steepening (0.3) and the tailpipe jet's gain (1); 0 = off.
- `RE_CYLLOG=1` prints the cylinders' pressures.
- `RE_AIR=<air C>,<humidity 0..1>,<rain 0..1>,<head wind m/s>` sets the weather.
- `RE_WARM=0` starts with a cold engine and a cold line (`1`: hot, the default).
- `RE_AFLOG=1` logs the pops to a CSV.

## Adding or changing an engine

The engines, exhaust lines and cars are data, not code:
- **`data/engines.json`:** one entry per engine. It holds the cylinders and their layout, the rev range, the torque
  curve, the gears, the turbo hardware, the fuel system and the limiter type.
- **`data/exhausts.json`:** the exhaust lines, pipe by pipe.
- **`data/vehicles.json`:** each game model's engine, its own tuning, its transmission, and which tuning part selects
  which exhaust line.

Every field is described in [DATA_FORMAT.md](DATA_FORMAT.md), and where each engine's numbers come from is
in [ENGINES.md](ENGINES.md). [AI_ENGINE_GUIDE.md](AI_ENGINE_GUIDE.md) walks through making one,
with typical values and the offline checks; point an AI agent at it. Render the car with `RenewedEngineTest` before trying it in game.

## Contributing

Issues and pull requests are welcome. For a sound report, give:
- the car and its exhaust part;
- what you did (idle, full throttle, lift, limiter);
- what you expected;
- if you can, a recording of the real thing.

For code, keep the game thread light: nothing on it may wait on the audio.
