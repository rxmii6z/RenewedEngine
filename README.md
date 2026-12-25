<p align="center"><img src="docs/banner.jpg" width="820" alt="RenewedEngine: a tuned Elegy on the rev limiter, flames out of the exhaust"></p>

<p align="center">
  <b>Every car of GTA San Andreas gets its own engine sound, simulated live.</b><br>
  <a href="https://github.com/rxmii6z/RenewedEngine/releases">Download</a> &middot;
  <a href="CHANGELOG.md">Changelog</a> &middot;
  <a href="docs/VEHICLES.md">Cars and engines</a> &middot;
  <a href="https://github.com/rxmii6z/RenewedEngine/issues">Report a bug</a>
</p>

In San Andreas, dozens of cars share the same few engine loops.

RenewedEngine plays no recording at all. It simulates the engine while you drive: the cylinders fire, the pressure runs
through the exhaust, and you hear what comes out of the tailpipe. The rest of the game stays the same.

<p align="center"><a href="https://youtu.be/ayt5U5SXtfc"><img src="docs/video.jpg" width="640" alt="Watch the video: every car, new sound"></a><br>
<a href="https://youtu.be/ayt5U5SXtfc">Watch the video</a> (2 minutes, sound on)</p>

![A tuned Elegy on its rev limiter in Las Venturas, with the telemetry panel](docs/limiter.jpg)

*A tuned Elegy on its rev limiter. The panel shows what the mod simulates.*

## What you get

- **154 cars and bikes, 38 engines**: muscle V8s, a V12, a rotary, rally turbos, diesels, two-strokes... Cars with the
  same engine still sound different: each has its own exhaust and gears.
- **Tuning you can hear**: every exhaust from the garages has its own sound.
- **Turbos** that spool up, whistle, flutter or go *pshh* when you lift.
- **Pops, bangs and flames** from the exhaust.
- **A real gearbox for each car**: lazy automatic, manual, truck or dual clutch. It shifts for you.
- **Traffic too**: up to 12 cars around you, muffled behind buildings, echoing in tunnels.
- **Heat and weather**: a cold engine, a hot day or the rain change the sound.

The cars drive exactly as in the original game. For something more realistic, turn on `[RealisticGearbox]`.

![An Infernus on the Gant Bridge](docs/infernus.jpg)

## Install

1. You need GTA San Andreas **1.0 US**, Windows 10 or 11, and an ASI loader, such as
   [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
2. Download the zip from the [releases](https://github.com/rxmii6z/RenewedEngine/releases).
3. Extract its `scripts` folder next to `gta_sa.exe`.

That's all. With another version of the game (Steam for example), the mod says so at startup and does nothing.

To uninstall, delete `RenewedEngine.asi`, `RenewedEngine.ini` and the `RenewedEngine` folder.

## Settings

In `RenewedEngine.ini`:

| Setting | Default | What it does |
|---|---|---|
| `Volume` | `0.6` | engine volume |
| `MuteVanillaEngine` | `1` | mutes the game's own engine sound |
| `TunnelEcho` | `1` | echo in tunnels |
| `ExhaustFlames` | `1` | flames when the exhaust bangs |
| `Telemetry` | `0` | `1` = the panel of the pictures |
| `[RealisticGearbox] Enabled` | `0` | `1` = the car is pushed by its simulated engine: the driving changes |
| `[RealisticGearbox] Power`, `EngineBraking` | `1.0`, `1` | its power, and whether the engine slows the car |
| `[Traffic] Enabled`, `Cars`, `Volume` | `1`, `4`, `1.0` | the traffic: on or off, how many cars near you (8 more further away), how loud |
| `[Vehicles]` | | another engine for a car (`sultan=v8-muscle`), or `off` to keep the game's sound |

## Telemetry

Set `Telemetry=1` in the ini to see inside the engine while you drive: revs, boost, fuel, temperatures, gearbox,
weather. **F7** hides or shows the panel.

![A Savanna in Grove Street](docs/savanna.jpg)

![A Monster on the desert airstrip](docs/monster.jpg)

## Works with

Tried together in the game: **Renewed120**, **SilentPatch**, **Widescreen Fix**, **III.VC.SA.LimitAdjuster**,
**SkyGFX**, **GInput** and **CheatMenu**.

- **Handling mods**: the gears are fitted to the handling the mod finds.
- **Car replacement mods**: a car that replaces the Sultan gets the Sultan's engine. Choose another in `[Vehicles]`.

## Performance

A live simulation costs more than playing a loop. Measured on a Ryzen 7 5800X:

- your car: 4 to 8 % of one CPU core;
- each traffic car near you: about 5 %, a car further away: about half of that;
- the worst case, 13 cars at once: about 50 % of one core.

It runs on its own thread, so it should barely touch the frame rate if your processor has a free core. When it gets too heavy,
the mod plays fewer traffic cars by itself. On an old or dual-core processor, set `Cars=2` under `[Traffic]`, or
`Enabled=0` to keep only your own car.

## How it works

<details>
<summary>The technical part</summary>

- **Cylinders**: each one has its volume, pressure, valves and burn, followed at every sample.
- **Pipes**: the waves travel through the manifold, the turbine or the catalytic converter, the muffler and the tail pipe.
- **Turbo**: a compressor map, a wastegate, a relief valve and surge. The flutter is the surge itself.
- **Afterfire**: unburnt fuel is carried down the line, and pops where it is hot enough.
- **Gearbox**: turns the game's speed and pedal into revs, with that car's clutch or converter.
- **Render**: the exhaust, the intake and the engine are heard from their own place on the car.

The game only reads a few values per physics step, whatever the frame rate, and never waits for the sound.

- [How it works, in full](docs/HOW_IT_WORKS.md), with the game addresses used
- [For developers](docs/DEVELOPERS.md): source, build, test tool, more settings
- [Make or change an engine](docs/AI_ENGINE_GUIDE.md) and the [data format](docs/DATA_FORMAT.md): engines are data, not code
- [Engines](docs/ENGINES.md), [exhausts](docs/EXHAUSTS.md), [vehicles](docs/VEHICLES.md), [roadmap](docs/ROADMAP.md)

</details>

## Problems?

**No new sound, and there is no `RenewedEngine.log`**: the ASI loader is missing, or does not read the folder where you
put the mod.

**No new sound, but there is a log**: the `RenewedEngine` folder must be next to `RenewedEngine.asi`.

**A car sounds wrong**: [open an issue](https://github.com/rxmii6z/RenewedEngine/issues) with its name and your
`RenewedEngine.log`. You can also give it back the game's sound: `kart=off` under `[Vehicles]`.

## License

Copyright (C) 2026 rxmii6z. [AGPL-3.0](LICENSE): you can use, share and modify this mod, but what you publish from it must
stay under the same license, with its full source code given to its users. That also covers a website or an online service
that uses a modified version. No code from other GTA mods is used, and no game files are included.
