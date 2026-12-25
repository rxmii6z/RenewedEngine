# Changelog

## 0.4.1

A clean-up. The engines sound the same as in 0.4.0.

- **Any ASI loader.** The mod now also starts with loaders that only load the file.
- **Any folder.** The settings, the log and the engines are found next to the asi, in `scripts` or next to
  `gta_sa.exe`.
- **A clear message** when the game is not version 1.0 US. The game then starts without the mod.
- **New game and loading a save**: the cars of the game before are forgotten.
- **Big mod packs**: all the vehicles are followed when a limit adjuster makes room for more.
- **Telemetry**: the "Knock" line of the diesels always showed 0.
- **Removed**: `CylinderModel` and the old sounds it brought back.
- **License**: AGPL-3.0 since 25 December 2026 (GPL-3.0 before). The files of the mod are the same.
- A shorter log, a new README, and a lot of unused code gone.

## 0.4.0

A new sound for the petrol engines, the original driving left untouched, and traffic you hear coming from afar.

- **A new engine sound.** Every four-stroke petrol engine now plays on the sound core of the author's engine bench:
  cylinders that breathe through real pipes, with a cleaner, fuller note. Each car keeps its own engine, exhaust, turbo
  and gearbox. Diesels, the rotary, the two-strokes and all the pops keep their sound. `CylinderModel=2` in the ini
  brings the old one back.
- **The original driving, untouched.** The game's push now goes through the mod without even a rounding. Only
  `[RealisticGearbox]` changes the driving, and it is off by default.
- **No more limiter at top speed.** With `LimiterAtTopSpeed=0`, some cars sat on the rev limiter long before their top
  speed. That setting is gone, and the revs now level off below the limiter, downhill and on nitro too.
- **No more white noise.** The rush of gas and its turbulence drowned the engine's note on the Hermes, and on most old
  V8s, vans and heavy trucks. Both are now kept under the engine on every car.
- **Stock cars sound stock.** Factory mufflers let more of the highs through than sport ones: standard cars rasped like
  tuned ones. They are now rounder and quieter, and old V8s hardly spit flames until you fit an exhaust.
- **Emperor and Wayfarer.** They were missing from the list and kept the game's sound.
- **Small economy cars** (Bravura, Previon, Cadrona, Primo, Rumpo): rougher and a little louder. They hummed on one smooth
  note.
- **Tuning exhausts no longer saturate.** Some were squashed two thirds of the time. Each is now set just under the limit:
  only the short cracks touch it.
- **Traffic heard from far away.** Up to 12 cars within 150 m instead of 4 within 50, and they fade in and out instead of
  being cut. Far cars use a synth that costs half as much.
- **The car you leave keeps running.** Taking another car no longer cuts its sound, and an engine that is switched off
  runs down to a stop.
- **Engine braking follows the exhaust.** With a tuning exhaust, lifting off was as quiet as stock and got lost next to
  the pull. It is now as loud as that exhaust makes it.
- **A much shorter ini.** Old ini files still work.

## 0.3.0

Every cylinder is now simulated, each type of engine has its own way of running, and the turbos, the exhausts and the
gear changes are reworked.

### Engines
- **Simulated cylinders.** Engines no longer play a drawn exhaust pulse: each cylinder's piston, valves, gas and burn
  are followed, and the sound is the gas that really leaves. Compression, bore and stroke, rod length, valve count, cams
  and spark timing now shape each engine. `CylinderModel=0` in the ini plays the simpler pulses instead.
- **A real rotary.** Three faces per rotor, three turns of the shaft per cycle, ports the apex seals uncover, a long
  burn that is still going when the exhaust opens, and an exhaust that is never shut. The ZR-350 buzzes harder and lopes
  a little at idle.
- **Real two-strokes.** The crankcase pumps, the reeds open, the ports sweep the cylinder. The scooters four-stroke at
  idle by themselves, and the NRG-500 has its expansion chambers and bogs below its power band.
- **Each engine type has its own rhythm.** A longer pipe on one bank gives trucks and sedans their V8 rumble, and the
  air-cooled flat-four its uneven beat. Gear trains whirr in big diesels and in the race V8.
- **Old engines burble, modern ones run even.** Cylinders are more or less uneven depending on the fuel system.
- **The block is heard.** The burn's pressure shakes it (hard on a diesel), pistons slap when cold, valves click exactly
  when they close.
- **Engine braking you can hear.** Off the gas with the revs up, the engine stays clearly present, from the moment you
  lift and all the way down.

### Turbo and intake
- **The whistle, redone against real recordings.** It glides up as the turbo spools and down as you lift, instead of a
  steady beep. It is also quieter.
- **A new "stu-tu-tu".** Each beat of the flutter is now a hoarse, short "tu" that falls as the wheel slows, with a
  breath over it.
- **Airbox or cone filter.** A stock car breathes through a closed airbox, which muffles its turbo. Fitting a tuning
  exhaust also fits a cone filter: the turbo and the intake come out clearly.

### Exhaust
- **Cars that no longer share one voice.** Real silencer types (perforated and wool-packed, chambered, S-flow, stock),
  true dual exhausts with an H or X pipe, side-branch resonators, and each car's own mechanical noises and loudness.
- **The gas is turbulent.** The eddies in the pipes make every firing a little different above 1 kHz. Before, each one
  was the same sound repeated, which gave the synthesizer away.
- **Brighter, livelier exhausts.** Loud pulses steepen in the pipes, which gives every car the harmonics it lacked above
  2 kHz. The rush of gas at the tailpipe rises with the revs and depends on the engine and its tips.

### Gearbox
- **Better gear choice.** A car driven hard keeps its gear when you lift, so the engine braking is heard, and drops gears
  on the way down. Floored again in too high a gear, it kicks straight down to the right one. The clutch only slips to
  get the car moving: the revs no longer hang on one note in the higher gears. With `VanillaDriving=1` only the sound
  changes, not the driving.
- **`[RealisticGearbox]`** (off by default). Your car is pushed by its own engine: torque, turbo lag, gearing, flywheel
  and weight, with the push cut while shifting and engine braking off the gas. This changes the driving. Top speeds
  stay the game's, and traffic is untouched.

### Still there since 0.1.0
- **Tunnels echo.** In a tunnel or a covered car park, the engines, the pops and the turbos bounce off the walls.
  `TunnelEcho=0` turns it off. A car hidden by the scenery sounds muffled.

### Performance
- A car costs 4 to 8 % of one CPU core (4 to 7 % before). Faster code pays for most of the new models.

### New ini keys
`CylinderModel` (1), and a new section `[RealisticGearbox]`: `Enabled` (0), `Power` (1.0), `EngineBraking` (1). Add them
to your own `RenewedEngine.ini`, or take the new one.

## 0.2.0

The engines' heat, the game's weather, flames out of the pipes, and a flywheel for each engine.

### Sound
- **A flywheel for each engine.** With the clutch in, in neutral, with the wheels in the air, or on a lift while the
  clutch or the converter slips, the revs used to fall at the same rate on every car, like a light race flywheel.
  Now each engine slows by its own friction and pumping, against its own flywheel, and its fuel system holds the
  revs up: a modern ECU a lot, a carburettor less, a race engine not at all. From the limiter to idle: Sultan 3.7 s,
  Infernus 3.6 s, Admiral 3.0 s, Sabre 2.2 s, Elegy 1.9 s, Monster 1.0 s. It was about 1.3 s for all.
- **A turbo that sounds like one.** The turbo sound is rebuilt from four sources: the whistle at the shaft's speed,
  the inlet whoosh, the tip clearance noise and the blade passing. The whistle rises on boost and falls as the wheel
  runs down. New surge flutter (*stu-tu-tu*) and a new blow-off valve (*pshhh*). The valve type depends on the car:
  blow-off on the Sultan, the ZR-350 and the supercars, recirculating on the Euros and the Alpha, none on the
  diesels.
- **A rotary that crackles.** The ZR-350 now pops and crackles on a lift, as a rotary does.
- **Tuning exhausts are decat.** The Transfender, Wheel Arch Angels and Loco Low Co. lines keep only the final
  muffler. They are 1.5 to 2.5 dB louder, and an ignition-cut car bangs on the limiter.
- **The monster trucks' own engine.** `v8-monster` is a 9 L methanol big-block under a Roots blower, with eight
  open zoomies and a lumpy 1300 rpm idle.
- **Temperature you can hear.** As the engine warms up, the exhaust's resonances rise by 17 % on the Sultan and the
  Admiral, and by 31 % on the ZR-350. The exhaust pipes heat up and cool down slowly, so the bangs depend on the last
  minute of driving.

### Weather and flames
- **The game's weather sets the air the engines breathe.** Its temperature and humidity come from the weather type,
  the region and the hour. Rain cools the radiator, the intercooler and the exhaust line, and the wind changes the
  cooling airflow. The combustion follows the air's density: a desert afternoon sounds slightly brighter than San
  Fierro's rain. The game has no temperature value of its own, so it is estimated.
- **Flames out of the exhaust.** A bang at the tip, or past the last muffler, spits the game's muzzle flash. The
  flames come out where the game's exhaust smoke does, on both sides for a double exhaust. They come from open
  pipes and decat tuning lines, not from a stock car's muffler. `ExhaustFlames=0` turns them off.

### Telemetry
- **A telemetry panel.** Turn it on with `Telemetry=1` in the ini, and hide it with F7 (`TelemetryKey`). It shows
  the engine (revs, load, manifold pressure, lambda, misfires, pops), the temperatures (intake, water, oil, an EGT
  probe, the manifold, the turbine housing, the catalytic converter, the tip), the turbo (shaft rpm, boost and its
  target, wastegate, valve, surge), the gearbox and the weather.

### Fixes
- The monster trucks sat on the limiter in first up to 66 km/h. An automatic's shift point ignored its converter's
  slip, and the engine's own revs now trigger the up-shift.
- The Sultan's turbine housing stayed under 100 C after minutes of driving. It now reaches about 290 C at a hot
  idle.
- The exhaust temperatures jumped hundreds of degrees in half a second. The panel now reads a probe with its own
  thermal mass.
- The monster trucks banged far too much: 129 bangs in the offline city run, down from 970.

### New ini keys
`ExhaustFlames` (1), `Telemetry` (0), `TelemetryKey` (0x76, F7), `TelemetryScale` (1). Add them to your own
`RenewedEngine.ini`, or take the new one.

## 0.1.0

First public build. Every car and bike of GTA San Andreas PC 1.0 US gets its own engine sound, simulated live
instead of played from a loop.

- 158 vehicles on 37 engines, each with its stock exhaust and the tuning exhausts it can get.
- Each car's own gearbox drives the sound, always shifted for you. The cars drive exactly as in the vanilla game.
- A simulated turbo, pops and bangs on the overrun, and each engine's own rev limiter.
- The 4 nearest traffic cars get the same engine sound.
- Cars hidden by the scenery are muffled, and the engines echo in tunnels.
