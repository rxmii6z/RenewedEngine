# How to make an engine (a guide for AI agents)

This guide is written for an AI agent (or a person) asked to **add or change an engine** in RenewedEngine. Engines
are data: you edit JSON files, not C++. Follow the steps in order. Every check below can be run without the game.

You cannot hear the result. Measure what you can with the offline tool, then **ask the human to listen in game**
before you call an engine done. Never claim that an engine "sounds right" from the numbers alone.

## 0. Ground rules

- **GTA-style engines, not real ones.** An engine is written for the game's cars that use it. A real engine may be used
  as an example of what an engine *of that kind* is like (its layout, its rev range, its torque shape), but the entry
  is not named after a real product and does not claim to be one.
- **Say where the numbers come from.** Every engine has a `basis`: the game data it was fitted to and the kind of
  engine it follows. Every number you invent must be plausible for that kind of engine.
- **No recordings and no code from other mods** go into the project.
- **English** everywhere: names, `basis`, comments, docs.
- **Keep the JSON valid.** Keys that start with `_` are comments. After every edit, parse the file (for example
  `python -c "import json; json.load(open('data/engines.json', encoding='utf-8'))"`).
- **Change data, not code.** If an engine seems to need a code change, stop and say so instead.

## 1. The files

| File | What you do there |
|---|---|
| `data/engines.json` | the engine itself: one entry per engine id |
| `data/exhausts.json` | the exhaust lines; reuse one, or add one |
| `data/vehicles.json` | which game models use the engine, and each car's own changes |
| `docs/ENGINES.md` | a row in the engine table and a short section on its basis |
| `docs/VEHICLES.md` | generated: run `python tools/vehicle_table.py <game folder>` after changing `vehicles.json` |

Every field is described in [DATA_FORMAT.md](DATA_FORMAT.md). This guide says how to choose the values.

## 2. Gather the game data

For each car that will use the engine, note:

| From | What |
|---|---|
| `data/vehicles.ide` | the model name (the key in `vehicles.json`) and the class (car, bike, truck…) |
| `data/handling.cfg` | mass, drive (F, R, 4), number of gears, max velocity, acceleration, engine type (petrol, diesel, electric) |
| `docs/VEHICLES.md` | the same, already in a table, with the engine the car has today |

The cars that share an engine should be close: same kind of car, similar mass and acceleration. If two of them differ
a lot, they need two engines.

## 3. Start from the closest engine

Do not write an engine from nothing. Copy the closest existing one and change it. The list with each engine's basis
is in [ENGINES.md](ENGINES.md). A quick map:

| Kind | Start from |
|---|---|
| inline 4, old, carburettor or single-point | `i4-compact` |
| inline 4, sporty, revs high | `i4-sport` |
| inline 4 turbo | `i4-turbo-sport`, `i4-rally-turbo` (flat-four rally) |
| inline 6 | `i6-classic` (old), `i6-sedan` (90s), `i6-turbo-sport` (turbo) |
| V6 | `v6-sedan`, `v6-gt`, `v6-turbo-sport` |
| V8 | `v8-classic` (70s big-block), `v8-muscle`, `v8-sedan` (90s cop car), `v8-sport`, `v8-truck`, `v8-race`, `v8-blown` (supercharged), `v8-supercar` (twin turbo), `v8-hotrod-blown` (open headers) |
| V10 / V12 | `v10-sport`, `v12-supercar`, `v12-luxury` |
| flat engines | `flat4-aircooled`, `flat6-sport` |
| rotary | `rotary-turbo` |
| diesel | `i4-diesel`, `diesel-van` (5 cyl.), `i6-diesel-truck`, `v8-turbodiesel`, `farm-diesel` (3 cyl.), `v12-diesel-tank` |
| small utility engine | `small-petrol` (kart, mower) |
| bikes | `i4-bike`, `2t-race-bike`, `single-2t-scooter`, `vtwin-cruiser`, `single-4t-dirt` |

## 4. Fill in the engine

Give the new entry an id in the form `<layout>-<kind>`, in lower case with dashes (`v6-van`, `i5-turbo-rally`). Then go
through the fields in this order.

### Identity and rev range

| Field | How to choose it |
|---|---|
| `name` | a plain description: "3.0 V6, 90s van, injection" |
| `basis` | the cars it was fitted to (with their handling numbers) and the kind of engine it follows |
| `cylinders` | the cylinder count (a rotary: 2 rotors) |
| `engineType` | `piston` (default), `diesel`, `2-stroke` or `rotary` |
| `idleRpm` | 600-700 big or old engines and diesel trucks, 650-850 most cars, 850-1100 sports and race engines, 1300-2000 bikes |
| `redlineRpm` | big old engine 4500-5000; 90s sedan 5500-6800; sports 6500-8500; diesel car or van 3400-4200, truck 2100-2600; bikes 5500 (V-twin) to 13000 |
| `limiterRpm` | 100-300 above the redline |
| `limiterType` | `hard` (carburettor, old), `ecu` (injected road car), `race` (sports ECU with an ignition cut), `soft` (V10/V12, modern luxury), `governor` (diesel, small utility engines) |

### Torque and gearing

| Field | How to choose it |
|---|---|
| `torqueCurve` | `[[rpm, Nm], ...]` from 0 to 200-500 rpm above the limiter, every 500 rpm. The peak sets the character: low and flat for a big V8 or a diesel, rising late for a sports engine, a step where a turbo spools. It must stay above 0 everywhere |
| `engineInertia` | kg·m²: 0.01-0.06 bikes, 0.1-0.15 small and sports engines, 0.15-0.3 most cars and V8s, 0.4-1.5 diesel trucks |
| `gears` | `[reverse, 0, 1st, 2nd, ...]`; the reverse is negative and the second entry is always `0`. A 70s automatic has 3 forward gears, a 90s car 4-5, a truck 5-10 |
| `finalDrive` | 2.9-3.7 big engines, 3.9-4.6 small or sporty ones, more for utility vehicles and small bikes. In game it is fitted to the car's top speed, so only the ratio between the gears really matters |
| `shiftTime`, `launchRpm`, `wheelRadius`, `drive` | copy them from the engine you started from; `drive` is `fwd`, `rwd` or `awd`, matching the handling |
| `transmission` | the usual gearbox for these cars: `{"type": "converter"|"driver"|"dual", "style": "calm"|"normal"|"sporty"|"truck"}` (see DATA_FORMAT) |

### Geometry (`acoustics`), the part that shapes the sound most

| Field | How to choose it |
|---|---|
| `bore`, `stroke` | mm. Displacement = cylinders × π/4 × bore² × stroke must match the `name` (a 4.6 L V8: bore 90, stroke 90 gives 4.58 L) |
| `firing` | the firing order, by cylinder number from 1: one entry per cylinder, each number once. Use the usual order for the layout (inline 4: `1,3,4,2`; inline 6: `1,5,3,6,2,4`; cross-plane V8: `1,8,4,3,6,5,7,2`) |
| `exCam`, `inCam` | cam durations in degrees: 220-245 road, 250-265 sporty, 280-300 race or blown (a lumpy idle); two-strokes use their port timing (180-200) |
| `manifold.layout` | `4-1` (all pipes into one), `4-2-1` (pairs, then one), `3-1x2` (one collector per bank: V engines, boxers), `4-1-turbo` (one turbo), `3-1x2-turbo` (one turbo per bank), `rotary-turbo`, `zoomies` (one open pipe per cylinder, no line) |
| `manifold.primary` | `[length m, diameter mm]`: 0.12-0.3 m for cast manifolds, 0.35-0.8 m for tuned headers; 32-48 mm for cars, 50-70 mm for big blown or diesel engines, 22-40 mm for bikes and small engines. `primaryLens`: one length per **cylinder number**, a few cm apart (cast manifolds are uneven) |
| `manifold.dump`, `secondary`, `uppipe`, `cross` | the pipes after the primaries, as in the engine you copied |
| `intake` | `runner`, `throttle` (`single` or `itb` for one throttle per cylinder), `tb` (throttle diameter mm), `plenum`, `duct`, `airbox`, `snorkel` |
| `fireAt` | only for uneven firing (a V-twin, a big-bang engine): the crank angle of each firing, in firing order |
| `blower` | only for a Roots supercharger: `{ratio, lobes, gain}` |

`exhaustBanks` (at the top level, not in `acoustics`) is one entry per cylinder **in firing order** (0 or 1): which
bank's collector that cylinder feeds. For an inline engine with a single collector, use all `0` or split them as
the engine you copied does.

### Turbo (only if the engine has one)

`turbo: true`, `turboSpool [start rpm, range rpm]` (boost builds from `start` and is full at `start + range`),
`turboBoost` (bar: 0.9-1.1 for the petrol turbos of the game, 0.7-0.9 diesel cars and vans, 1.2-1.6 diesel trucks), `turboLag` (s), `turboParallel` (twin turbo), and
`turboSpec`:

| Key | How to choose it |
|---|---|
| `inducer` | compressor inducer in mm, per turbo: 38-47 for a 2-3 L engine, ~52 for a 6.5 L V8 diesel, 72-76 for a truck or a tank |
| `blades` | `[full, splitter]`, usually `[6, 6]`, `[5, 5]` small, `[7, 7]` big |
| `valve` | `atmo` (blow-off to the air: *pshhh*), `recirc` (muffled), `none` (no valve: the turbo flutters, *stu-tu-tu*; also every diesel) |
| `piping` | litres of charge pipes and intercooler: 5-8 small, 10-16 big intercooler, 25-40 truck. More piping, slower flutter |
| `gain` | level trim of the turbo's sound, 1 by default |

### Fuel system and pops

| Field | How to choose it |
|---|---|
| `afterfire.fuel` | `carb`, `spi` (single-point), `mpi` (multi-point), `di` (direct), `race`. Diesels have no `afterfire` |
| `afterfire.limiter`, `shiftCut` | `fuel` or `ignition` (an ignition cut sends raw fuel into the exhaust: bangs) |
| `popiness` | 0.15-0.3 everyday car, 0.35-0.6 sporty, 0.7-0.8 race or blown (the maximum is 1.5) |

### Mix

`soundTone` balances the synth: `bright`, `rasp`, `roar`, `pulse`, `noise`, `gain`, `intake`, `lope`, `knock`
(diesel), `turbo`. Copy the values of the engine you started from, then change one at a time by small steps (±20 %).
`stockExhaust` names the exhaust line of the engine's cars.

## 5. The exhaust line

Reuse a line from `data/exhausts.json` if one fits (a van's line for a van). Otherwise add one: a list of `pipe`,
`cat`, `res` and `muffler` elements from front to back, each with `len` (m) and `d` (mm), and `tips`. The whole line
of a car is 2-5 m long. A car's own changes go in its `line` in `vehicles.json`, not in a new line.

## 6. Give it to the cars

In `data/vehicles.json`, under `vehicles`, set `"engine": "<your id>"` for each model. **Give every car its own `line`**:
two cars with the same engine must not sound the same. Small changes are enough:
- `lenScale` 0.9-1.1 (a longer car: a lower note);
- `mufflerScale`;
- `gainScale`;
- a `soundTone` change.

Also give each car its own `transmission`, and its own `set` (`idleRpm`, `gears`, `finalDrive`) if it needs one. Map
its tuning exhaust parts in `parts` if it can take any (see [EXHAUSTS.md](EXHAUSTS.md)).

## 7. Check it offline

Build once (`cmake -S . -B build -A Win32`, then `cmake --build build --config Release`). The test tool drives the
car with the Sultan's handling unless told otherwise: give it the car's own with
`RE_CAR=<gears>,<top speed km/h>,<acceleration>,<k>`. The first three are in `docs/VEHICLES.md` (or `handling.cfg`).
`k` is 5 when the handling flags have `1G_BOOST` (bit 0), 4 with `2G_BOOST` (bit 1), and 3 otherwise. Then render
each car:

```
export RE_CAR=5,160,15,3
build/Release/RenewedEngineTest data <car> out full
build/Release/RenewedEngineTest data <car> out idle
build/Release/RenewedEngineTest data <car> out lift
build/Release/RenewedEngineTest data <car> out limit
RE_VIEW=in build/Release/RenewedEngineTest data <car> out full
```

Read the last line of each run, and the lines above it:

| Check | Pass |
|---|---|
| the run ends with `finite` | always: otherwise the synth blew up; change the geometry back toward the engine you copied |
| `peak` | under 0.9 |
| `synth cost` | under ~8 % of a core (a V12 is the costliest at ~7 %) |
| loudness (`rms` of `full`) | compare with `sultan` run the same way: everyday cars ~1 dB under it, trucks and supercars 0.5-1 dB over. Fix with the car's `gainScale` |
| `our up-shifts` vs `game's up-shifts` | close to each other: if ours are far off, change the gear ratios |
| `idle` | the revs hold steady and the level is steady (no pumping); a big cam may lope |
| `lift` | the revs fall to idle without stalling; a turbo engine fades out and does not come back louder |
| `limit` | the limiter has the rate of its type |
| `RE_VIEW=in` | the cabin mix is not louder than the outside one |

The CSV next to each WAV has the revs, the gear, the throttle and the load per step. `RE_TBLOG=1` adds the turbo's state
(boost, surge flow, blow-off valve), and `RE_AFLOG=1` adds the pops. If you can, make a spectrogram of the WAV: a clean
engine shows steady firing harmonics that follow the revs.

## 8. Document it

- `docs/ENGINES.md`: one row in the table (engine id, layout, estimated shape, vanilla sound bank, cars, status), and
  a section with the basis and the game data. Mark its state `**to check in game**` until the human has listened to it.
- `docs/VEHICLES.md`: regenerate it with `tools/vehicle_table.py`.
- `docs/ROADMAP.md`: one line in the history.

## 9. Hand over to the human

Say which cars to try, and what to listen for: the idle, a full-throttle pull, a lift, the limiter, and the cockpit
view. Copy the asi and `data/*.json` to the game's `scripts` folder (the json files go in `scripts/RenewedEngine/`).
`RenewedEngine.log` lists the profiles it built and names any id it could not find.

## Common mistakes

- `firing`, `primaryLens` and `exhaustBanks` must each have one entry per cylinder.
- `primaryLens` is indexed by cylinder number, while `exhaustBanks` follows the firing order.
- `limiterRpm` is at or below `redlineRpm`.
- `torqueCurve` stops before the limiter, or drops to 0.
- A diesel left with an `afterfire` block or a `hard` limiter.
- `gears` without the `0` in second place.
- Two cars with the same engine and no `line` of their own.
- A `soundTone` changed by large steps: change it ±20 % at a time and measure again.
- Editing `docs/VEHICLES.md` by hand: it is generated.
