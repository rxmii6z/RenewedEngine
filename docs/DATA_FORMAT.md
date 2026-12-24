# Data format

To make a new engine step by step, with typical values and the checks to run, see
[AI_ENGINE_GUIDE.md](AI_ENGINE_GUIDE.md).

The plugin reads three JSON files from `scripts\RenewedEngine\` (`data/` in the source tree). Keys that start with `_`
are comments. At start-up, the plugin builds **one synth profile per (car, exhaust line)**:

```
profile = engine  +  the car's "set" and "transmission"  +  stock exhaust line  +  the car's "line"  (+ tuning line)
```

Cars that share an engine and change nothing share their profiles. The synth of a profile is only built (calibrated)
when you get into the car, on a worker thread, along with the car's other exhaust lines.

The log (`RenewedEngine.log`) lists every car it found and the profiles it built, and it names any id that is
missing.

## vehicles.json

```json
{
  "parts": { "exh_b_l": "tf-large", ... },
  "vehicles": {
    "sultan": { "engine": "i4-rally-turbo", "parts": { "exh_a_s": "sultan-alien", "exh_c_s": "sultan-xflow" } },
    "tornado": { "engine": "v8-classic", "line": {"lenScale": 0.95, "tips": {"n": 1}},
                 "transmission": {"upTime": 0.5}, "set": {"gears": [-2.08, 0, 2.48, 1.48, 1.0]} }
  }
}
```

| Key | Meaning |
|---|---|
| `parts` (top level) | exhaust parts that fit many cars → exhaust line id. A car only gets the parts `data\carmods.dat` lets it mount |
| `vehicles.<model>` | the car's model name from `data\vehicles.ide` |
| `engine` | engine id in `engines.json`. `none`: keep the game's sound. An id that is not written yet: the car keeps the game's sound until it is |
| `exhaust` | stock exhaust line id (default: the engine's `stockExhaust`) |
| `parts` | this car's own exhaust parts → line id (added to, or replacing, the generic ones) |
| `line` | this car's changes to the stock line, with the fields of a change of the stock line (below). Every car should have one: two cars with the same engine must not sound the same. Tuning parts then apply on top of it |
| `transmission` | this car's gearbox and the way it is driven: merged over the engine's, or replacing it when it has a `type` (below) |
| `set` | any engine field for this car only: `gears`, `finalDrive`, `idleRpm`, `shiftTime`, `soundTone`... |
| `exhaustAt` | where the exhaust is heard from, when the model's exhaust frame is wrong (side pipes, zoomies): `[side, along, height]` as shares of the car's box: side -1 left to 1 right (0: both sides), along 0 front to 1 back, height 0 bottom to 1 top. The Hotknife: `[0, 0.33, 0.42]` |

### transmission

Set in the engine (the usual gearbox for that engine) and per car: every car should have its own. The gearbox is
always shifted for the player, but it behaves like the real one.

| Field | Meaning |
|---|---|
| `type` | `converter`: torque converter automatic. The revs flare at a launch and settle as the converter couples, shifts are soft and the push never stops, the car creeps at a stop. `driver`: a manual gearbox shifted for you. Lift, clutch in (the engine falls back by its own inertia: fast for a light engine, slowly for a truck), next gear, clutch out, and a slipping clutch at a launch. `dual`: dual clutch / robotized. Quick, ignition cut going up under power, blips going down |
| `style` | the way it is driven: `calm` (short-shifts, slow shifts: an old automatic, a relaxed driver), `normal`, `sporty` (holds the gears, quick shifts, blips going down), `truck` (shifts high in a narrow band, slow double-clutched shifts). Default `normal`, `sporty` for `dual` |
| `upTime`, `downTime` | shift times in seconds. Defaults by type and style: converter 0.6 / 0.45 / 0.32 / 0.7 (calm, normal, sporty, truck), driver 0.85 / 0.6 / 0.4 / 1.1, dual 0.3 / 0.22 / 0.14 / 0.3; down-shifts a little quicker |
| `upLight`, `upFull` | up-shift rpm at light and at full throttle, as a share of the redline. Defaults: calm 0.30 / 0.86, normal 0.36 / 0.92, sporty 0.48 / 0.97, truck 0.68 / 0.95 |
| `lockup` | converter: the lock-up clutch couples the engine from this gear up when cruising (light throttle); heavy throttle unlocks it. 0 or absent = none (the automatics of the 50s-70s) |
| `blip` | driver: blip the throttle on the way down (`true` / `false`; default: sporty style) |
| `slip` | torque converter slip at full throttle once coupled (0.04 = 4 %) |
| `stall` | rpm the engine reaches at full throttle from standstill (converter stall, or the launch clutch) |

The number of gears comes from `gears` (a 3-speed automatic for the 70s cars, for example), independently of the
game's own gear count.
| `set` | any engine field, changed for this car only (for example `{"gears": [...], "finalDrive": 3.9}`) |

The ini can change a car's engine without touching the files: `[Vehicles] sultan=i4-rally-turbo` (or `off`).

## engines.json

One object per engine id. The fields are those of the synth (the same as the profiles of the original simulator):

| Field | Meaning |
|---|---|
| `name`, `basis` | display name; what the numbers were estimated from |
| `cylinders`, `engineType` | cylinder count; `piston` (default), `rotary`, `diesel` or `2-stroke` (a RenewedEngine addition) |
| `turbo`, `turboSpool [start rpm, range]`, `turboBoost` (bar), `turboLag` (s), `turboParallel` | turbo |
| `turboSpec` | the turbo's hardware (a RenewedEngine addition): `inducer` (compressor inducer, mm; 0 or absent = from the displacement), `blades [full, splitter]`, `turbineBlades`, `valve` (`atmo`: vents to the air, `recirc`: back to the inlet, `none`: the charge surges back through the compressor; default `recirc`, `none` on a diesel), `gate` (`internal` or `external`), `piping` (charge pipes and intercooler, litres; 0 = from the displacement), `gain` (a level trim, 1 by default) |
| `idleRpm`, `redlineRpm`, `limiterRpm` | rev range |
| `limiterType` (RenewedEngine) | the engine's rev limiter: `hard` (an old car's breaker or rotor cut: a deep "ra-ta-ta", ~7 Hz), `ecu` (an ECU's fuel cut: a quick "brrrap", ~12 Hz), `race` (a race ECU's ignition cut: sharp, ~18 Hz, with bangs), `soft` (an ECU that skips cylinders and retards the rest: the revs hold, a rough hum), `governor` (a diesel's or a small engine's governor: no cut, the fuel tapers off and the revs hunt a little). By default from the fuel system: carburettor `hard`, diesel `governor`, ignition cut `race`, else `ecu` |
| `torqueCurve [[rpm, Nm], ...]` | full-load torque; shapes the push and the shifts (the push is scaled to the game's performance) |
| `engineInertia` | the flywheel (kg·m²): how fast the free engine loses its revs; a car's is at least a street flywheel for its size |
| `gears [reverse, 0, 1st, 2nd, ...]`, `finalDrive`, `shiftTime`, `launchRpm`, `wheelRadius`, `drive` (`fwd`, `rwd`, `awd`) | gearbox; the final drive is fitted to the game's top speed in game |
| `gearbox {shafts, fd [teeth, teeth]}` | gear whine |
| `exhaustBanks` | which manifold each cylinder feeds |
| `popiness` | how much the exhaust pops on lift-off (0 to 1.5) |
| `acoustics` | the engine geometry: `bore`, `stroke` (mm), `compression` (ratio), `valves` (per cylinder, 2-5), `rodRatio` (rod length / crank radius, ~3.3), `lobeSeparation` (cam lobe centres, degrees, 98-120: smaller = more overlap), `firing` order, `exCam`, `inCam` (degrees), `manifold {layout, primary [len m, d mm], primaryLens, cross, uppipe, secondary, dump}`, `intake {runner, throttle: single or itb, tb, plenum, duct, airbox, snorkel, filter: "cone" for an open cone instead of the airbox (automatic with a tuning exhaust)}`, `fan {ratio, blades}` (engine-driven fan), `fireAt` (degrees in the cycle where each cylinder fires, in firing order, for uneven firing such as a V-twin; a RenewedEngine addition), `blower {ratio, lobes, gain}` (a Roots supercharger's whine: crank ratio, pulses per blower turn, level; a RenewedEngine addition), `gearDrive` (0-1: the whirr of a timing gear train, big diesels and race engines), `caseCompression` (two-stroke: compression ratio of the crankcase, ~1.4) |
| `soundTone` | mix of the synth: `bright`, `rasp`, `roar`, `pulse`, `noise`, `gain`, `intake`, `idleMap`, `closedMap`, `lope` (lumpy idle of a big cam), `elecFan`, `turbo` (gain of the turbo whistle, 1 by default) and `knock` (gain of the diesel clatter, 1 by default): both RenewedEngine additions; `idleGain` (dB, RenewedEngine): brings a quiet idle up below 2 kHz (its body, not its hiss nor the turbo), fading out as the revs or the throttle rise (set per car in its `line`, so the tuning lines keep it) |
| `afterfire` | `fuel` (`carb`, `spi`, `mpi`, `di`, `race`), `overrunFuel`, `cutDelay`, `film`, `lambdaOverrun`, `limiter` and `shiftCut` (`fuel` or `ignition`), `als` (anti-lag), `overlap`, `factory` (0 to 1: how clean the factory's fuelling is set, fewer misfires and pops off the gas; 0.85 by itself on a stock line with a muffler that is not `straight`) |
| `stockExhaust` | the exhaust line of this engine's cars, unless a car says otherwise |

Manifold layouts the synth knows: `4-2-1`, `4-1`, `4-1-turbo`, `3-1x2`, `3-1x2-turbo`, `rotary-turbo`, and `zoomies`
(RenewedEngine): one open pipe per cylinder, with an empty `line` and one tip per pipe. `chambers` (RenewedEngine): a
two-stroke's expansion chamber per cylinder: `primary` = header, `secondary` = belly, `dump` = stinger. With `3-1x2`,
`cross` [length, diameter] makes the second bank's pipe that much longer: an uneven V8 keeps its rumble past the junction.

## exhausts.json

A **complete line** (from the turbo or the headers to the tips):

```json
"sultan-stock": {
  "name": "Stock: cat, resonator, muffler, single tip",
  "line": [ {"k": "pipe", "len": 0.35, "d": 63}, {"k": "cat", "len": 0.3, "d": 118}, ... ],
  "tips": {"n": 1, "len": 0.15, "d": 90}
}
```

Line elements, from front to back: `pipe`, `cat` (catalytic converter), `res` (resonator) and `muffler`. Each has a
length in metres and a diameter in millimetres. `tips`: number of tips, their length and their diameter.

A `muffler` can carry `type`, which shapes the engine's sound and the pops: `chambered` (baffles and hollow chambers, it
booms; the default of a carburettor engine), `straight` (straight-through perforated core in wool: glasspack, sport or
race can, the highs and the pops get through), `turbo` (S-flow, between the two), or none (a stock silencer, the most
muffled; `oem` asks for it on a carburettor engine).

A line can carry `dual`, for an engine with two banks: each bank gets its own pipe to the tips. `true` = nothing links
them, `h` = an H pipe between the two, `x` = they cross. Without it the banks join into one line.

A **change of the stock line** (`"base": "stock"`), for parts that fit many cars:

| Field | Meaning |
|---|---|
| `drop: ["res", "cat", "muffler", "premuffler"]` | those elements become a plain pipe of the same length (`premuffler`: every muffler but the last one). The tuning lines drop `cat`, `res` and `premuffler` |
| `pipeScale` | multiplies the pipe diameters |
| `mufflerScale [len, d]` | multiplies the muffler's length and diameter (smaller = less silencing) |
| `mufflerType` | the mufflers' `type` (see above) |
| `lenScale` | multiplies the pipe lengths (moves the pipe resonances: a long car, a lower and darker note) |
| `tips {...}`, `tipScale` | changes the tips (only the keys given), multiplies their diameter |

Both kinds can also carry:

| Field | Meaning |
|---|---|
| `gainScale` | multiplies the loudness (`soundTone.gain`). A freer line is already louder, because the level is set on the stock line; in a car's `line` it brings the car to the loudness of its kind (measured A-weighted at full throttle against the Sultan: everyday cars 1 dB under it, trucks and supercars 0.5 to 1 dB over) |
| `stockGain` | on a stock line only: multiplies the loudness of the car as it left the factory. Its tuning lines do not inherit it |
| `popinessAdd` | adds to the engine's `popiness` |
| `soundTone {...}`, `afterfire {...}` | replace those engine fields |
