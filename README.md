# RenewedEngine

**Every car in GTA San Andreas gets its own engine sound, simulated live instead of played from a loop.**

An ASI plugin for **GTA San Andreas PC 1.0 US**. Nothing is pre-recorded. Each cylinder is simulated and fires into the exhaust manifold,
pressure waves run down the pipes, through the catalytic converter, the resonator and the muffler, and you hear what
comes out of the tips. The intake, the turbo, the gears, the pops and the rev limiter come out of the same model.
A carburetted muscle car burbles and cracks on the overrun, a turbo four whistles and goes *stu-tu-tu* when you lift,
a diesel van clatters, and a superbike screams to 13 000 rpm.

Every other part of the game is left as it was. The cars drive exactly as in the vanilla game, and missions, traffic AI,
handling, horns, radio, tyres and crashes are not touched.

---

## For players

### What you get

- **158 vehicles with their own engine.** Every car and bike of the game uses one of 38 engines written for GTA's
  cars: a 60s big-block V8, a 90s cop-car V8, a rally turbo flat-four, a rotary, a V12 supercar, a farm diesel, a
  two-stroke scooter, and more. Cars that share an engine still sound different, because each has its own exhaust
  line, its own idle and its own gearing. The list is in [docs/VEHICLES.md](docs/VEHICLES.md).
- **Exhaust tuning parts change the sound.** Transfender, Loco Low Co. and Wheel Arch Angels exhausts each have their
  own pipes and muffler, so fitting one in a garage changes how the car sounds.
- **Each car's gearbox, heard.** The sound follows that car's own gearbox:
  - a lazy 3-speed automatic, or a 90s automatic with lock-up;
  - a manual, shifted by a calm or a sporty driver;
  - a truck's slow crash box, or a dual clutch.

  The gears are always shifted for you, so you drive as in the game. If you want the car itself to follow its engine
  (torque, turbo lag, engine braking), turn on `[RealisticGearbox]` in the ini.
- **A simulated turbo.** It spools up with the exhaust flow, and its whistle rises with the wheel's speed. When you
  lift, it flutters (*stu-tu-tu*) or the blow-off valve opens (*pshhh*), depending on the car.
- **Pops, bangs and flames.** Unburnt fuel on the overrun pops in the exhaust. A carburettor pops differently from a
  90s injection system or a race ECU. A bang out of an open pipe or a decat tuning exhaust spits a flame.
- **A flywheel for each engine.** Free revs fall by each engine's own friction over its own flywheel: an old luxury
  car's slowly, a race engine's fast.
- **Heat and weather.** The engine warms up, and its sound with it. The game's weather, hour, rain and wind set the
  air it breathes and how it cools.
- **Telemetry.** An optional panel shows what the engine simulates: revs, boost, temperatures, gearbox, weather.
- **Each car's own rev limiter.** An old car's breaker cut goes *ra-ta-ta*, an injected car's fuel cut goes *brrrap*,
  a sports car's ignition cut bangs, and a V12 just holds its revs. A diesel has no limiter: its governor tapers the
  fuel off.
- **Traffic too.** The 4 nearest cars driven by somebody else get the same engine sound. Beyond that, traffic keeps
  the game's sound.
- **Walls and tunnels.** A car hidden by the scenery sounds muffled: behind a building, or in a tunnel under your
  feet. In a tunnel or a covered car park, the engines echo off the concrete.
- **Inside and outside.** In the bonnet or bumper view you hear the cabin: more intake, more mechanical noise. From
  outside, the exhaust, the intake and the engine each come from their own place on the car.

### Requirements

- GTA San Andreas PC **1.0 US**. The plugin checks the exe and does nothing on any other version (the log says so).
- An ASI loader, such as [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) or the one that
  comes with most mod packs.
- Windows 10 or 11. The sound uses XAudio2 2.9, which ships with Windows.

### Install

1. Download the latest release.
2. Copy `RenewedEngine.asi`, `RenewedEngine.ini` and the `RenewedEngine` folder into the game's `scripts` folder.
3. Start the game and get in a car.

To uninstall, delete those three.

### Settings

Everything is in `RenewedEngine.ini`, with a comment above each line. If you delete a line, that setting goes back to
its default.

| Setting | Default | What it does |
|---|---|---|
| `Volume` | `0.6` | engine volume; the game's SFX slider applies on top |
| `MuteVanillaEngine` | `1` | mutes the game's own engine sound on the cars that have a synthesized engine |
| `CylinderModel` | `1` | each engine is simulated cylinder by cylinder; `0` plays the simpler exhaust pulses of 0.2.0 |
| `TunnelEcho` | `1` | in a tunnel or a covered car park, the engines echo off the walls |
| `ExhaustFlames` | `1` | a flame out of the exhaust when it bangs at the tip or past the last muffler (open pipes, the decat tuning lines) |
| `Telemetry` | `0` | `1` shows a panel of what the engine simulates while you drive: revs, manifold pressure, fuel and ignition cuts, lambda, misfires and pops, intake, water and oil temperatures, exhaust gas and wall temperatures, catalytic converter, turbo (shaft speed, boost, wastegate, relief valve, surge) and the gearbox. `TelemetryKey` hides or shows it (default `118` = F7), `TelemetryScale` sets its size |
| `[Gearbox] VanillaDriving` | `1` | the cars drive exactly as in the game, and the gearbox only makes the sound; `0` lets the simulated engine push the car (its torque, its turbo, the cuts while shifting and on the limiter) |
| `[Gearbox] LimiterAtTopSpeed` | `1` | how the gearing is fitted to each car's top speed |
| `[RealisticGearbox] Enabled` | `0` | `1` = your car is pushed by its own engine (torque, turbo lag, gears, weight) instead of the game's acceleration; the driving changes. `Power` scales it, `EngineBraking` holds the car back off the gas |
| `[Traffic] Enabled`, `Cars`, `Distance`, `Volume` | `1`, `4`, `50`, `1.0` | the traffic cars that get the synthesized sound: how many, within how many metres, and how loud |
| `[Traffic] OccludeGameSounds` | `1` | a car hidden by the scenery is muffled, its horn and siren too |
| `[Vehicles]` | | give a car another engine (`sultan=v8-muscle`), or `off` to keep the game's sound for it |

### Compatibility

- **Renewed120** (high frame rate): compatible. Everything runs on the physics step or on the audio thread, never
  per frame.
- **SilentPatch, Widescreen Fix, Limit Adjuster, CheatMenu, GInputSA, SkyGFX**: no known conflict.
- **Handling mods**: supported. The gearing is fitted to the handling it finds (number of gears, top speed).
- **Other audio mods** that hook `CAESound::CalculateVolume`: RenewedEngine chains the hook.
- **Vehicle replacement mods**: the engine follows the model id, so a replaced Sultan gets the Sultan's engine. Give
  it another one in `[Vehicles]`.

### Performance

The engine is simulated on its own audio thread, so it does not lower the frame rate.

- **Your car:** 4 to 8 % of one CPU core.
- **Traffic:** each traffic car costs about 5 % of a core. When the audio thread is busy, fewer traffic cars are voiced.
- **Getting into a car:** the first time, its exhaust lines are calibrated in the background in 0.1 to 0.2 s.

### Troubleshooting

- **No sound change at all:** check that the game is 1.0 US and that an ASI loader is installed. With `Log=1` (the
  default), `RenewedEngine.log` appears next to the ini and says what the plugin found.
- **A car sounds wrong, or too quiet / too loud next to the others:** open an issue with its name, and attach
  `RenewedEngine.log` if you can.
- **You prefer the game's sound on one car:** add `name=off` under `[Vehicles]`, for example `kart=off`.

---

## For developers

### How it works, in short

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
  `VanillaDriving=0` it also scales the game's thrust by the engine's torque curve.
- **The synth** (`src/synth`) is a physical engine model. Each cylinder (or rotor face) has its own volume, gas, burn and
  valves or ports. A waveguide network carries what leaves it through the manifold and the exhaust line. A thermal
  model sets the gas temperature and so the speed of sound in the pipes. On top of that run the intake, a mechanical
  turbo model (compressor map, surge, wastegate, blow-off valve), the afterfire (unburnt fuel carried cell by cell down
  the line) and the rev limiter.
- **The render** (`src/render.cpp`) places the exhaust, the intake and the engine block on the car model, makes the
  cabin mix for the in-car view, and adds occlusion, the tunnel's reflections and a small reverb.

The full description, with every game address used, is in [docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md).

### Source layout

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

### Build

Visual Studio 2022 (C++20), **32-bit**, because the game is 32-bit:

```
cmake -S . -B build -A Win32
cmake --build build --config Release
```

`build/Release/RenewedEngine.asi` is the plugin. The C runtime is linked statically, so no redistributable is needed.
To install a build, copy the asi into the game's `scripts` folder and `data/*.json` into `scripts/RenewedEngine/`.

### Offline test tool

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
- `RE_NOCYL=1` plays the drawn pulses instead of the simulated cylinders; `RE_CYLLOG=1` prints the cylinders' pressures.
- `RE_AIR=<air C>,<humidity 0..1>,<rain 0..1>,<head wind m/s>` sets the weather.
- `RE_WARM=0` starts with a cold engine and a cold line (`1`: hot, the default).
- `RE_AFLOG=1` logs the pops to a CSV.

### Adding or changing an engine

The engines, exhaust lines and cars are data, not code:
- **`data/engines.json`:** one entry per engine. It holds the cylinders and their layout, the rev range, the torque
  curve, the gears, the turbo hardware, the fuel system and the limiter type.
- **`data/exhausts.json`:** the exhaust lines, pipe by pipe.
- **`data/vehicles.json`:** each game model's engine, its own tuning, its transmission, and which tuning part selects
  which exhaust line.

Every field is described in [docs/DATA_FORMAT.md](docs/DATA_FORMAT.md), and where each engine's numbers come from is
in [docs/ENGINES.md](docs/ENGINES.md). [docs/AI_ENGINE_GUIDE.md](docs/AI_ENGINE_GUIDE.md) walks through making one,
with typical values and the offline checks; point an AI agent at it. Render the car with `RenewedEngineTest` before trying it in game.

### Documentation

- [docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md): the synth, the gearbox, the render, the game hooks and addresses
- [docs/DATA_FORMAT.md](docs/DATA_FORMAT.md): the JSON files, field by field
- [docs/AI_ENGINE_GUIDE.md](docs/AI_ENGINE_GUIDE.md): how to make an engine, step by step (written for AI agents, useful to anyone)
- [docs/ENGINES.md](docs/ENGINES.md): the engines and the basis of their numbers
- [docs/EXHAUSTS.md](docs/EXHAUSTS.md): the exhaust lines and the tuning parts that select them
- [docs/VEHICLES.md](docs/VEHICLES.md): every vehicle of the game, its engine and its state
- [CHANGELOG.md](CHANGELOG.md): what changed in each release
- [docs/ROADMAP.md](docs/ROADMAP.md): history, what is done and what is left

### Contributing

Issues and pull requests are welcome. For a sound report, give:
- the car and its exhaust part;
- what you did (idle, full throttle, lift, limiter);
- what you expected;
- if you can, a recording of the real thing.

For code, keep the game thread light: nothing on it may wait on the audio.

### Credits

The engine synth in `src/synth` is the author's own physical engine model, taken from their driving simulator. Its
mix (`src/render.cpp`) is ported from the same simulator's web audio render. Everything else was written for this
plugin. No code from other GTA mods is used.

### License

GNU General Public License v3.0: see [LICENSE](LICENSE).
