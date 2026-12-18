# Changelog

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
