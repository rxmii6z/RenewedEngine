# Roadmap

Goal: every car of San Andreas gets a simulated engine sound and a believable gearbox. The game's behaviour stays
vanilla: handling, performance, traffic AI and missions. The exhaust tuning parts change the sound, and the traffic
sounds realistic too.

## Status (2026-12-15)

- **Done:** the synth, the render, the gearbox, the engine catalog (engines + exhaust lines + cars), exhaust part
  detection, the English ini and the docs.
- **Sultan:** `i4-rally-turbo` with three exhaust lines (stock, Alien, X-Flow). Tried in game: the parts are detected
  and switch the sound.
- **V8s:** `v8-classic`, `v8-muscle` and `v8-sedan`, 32 cars, with their stock lines, the Transfender lines and the
  Loco Low lines. Each car has its own line, gearbox and small engine differences. Tested offline, not tried in game
  yet.
- **Supercars:** `v8-supercar` (Turismo, Super GT), `v6-gt` (Bullet), `v10-sport` (Banshee), `v12-supercar`
  (Infernus, Cheetah), `flat6-sport` (Comet). Tested offline, not tried in game yet.
- **Everyday vehicles:** `i4-compact`, `v6-sedan`, `i6-classic`, `i6-sedan`, `i4-diesel`, `diesel-van`,
  `i6-diesel-truck`: 57 cars, vans, pickups, trucks and buses. Tested offline, not tried in game yet.
- **Gearboxes:** always shifted for the player (no gearbox setting in the ini, no manual mode for now), but every
  car has its real kind of gearbox and its own way of shifting: a torque converter with or without lock-up, a manual
  shifted by a calm, normal or sporty driver, a truck's slow box, a dual clutch.
- **Rule for every new car:** its own `line` and `transmission` (and `set` when it differs) in `vehicles.json`. Two
  cars must never sound the same.
- **Every other car:** the tuners with their Wheel Arch Angels parts, the sports, truck, blown and racing V8s, the
  luxury V12, the air-cooled flat-fours, the diesel V8, the farm machines, the tank and the small utility engines:
  15 engines for 45 cars. Tested offline, not tried in game yet. A supercharger whine was added to the synth.
- **Bikes:** the sport fours, the NRG-500's two-stroke V4, the scooters, the Freeway's V-twin, the Sanchez and the
  Quad: 5 engines for 10 bikes, through a second hook (`CBike`). Tested offline, not tried in game yet.

### To check in game

- The bench's pipes against `CylinderModel=2` (0.3.0's sound): a pull, a lift, the muscle cars' lumpy idle, a
  cold start.
- The V8s: the burble at idle (lumpy on the muscle cars), the soft pull of the 70s cars, the police V8.
- Two cars with the same engine (Glendale / Oceanic / Stretch, Sabre / Buccaneer) sound different.
- The gearboxes: the 3-speed torque converter of the 70s cars (slow, the revs flare and settle), the taxi's early
  shifts and its lock-up when cruising, the muscle cars' manual (lift, clutch in, the revs fall, clutch out), the
  supercars' blips going down, a truck's slow shifts, the Comet's and the Sultan's quick shifts.
- The diesel idle: a deep chug with a clatter, no hiss. The everyday cars and the taxi sound like stock cars (muffled),
  and every car is about as loud as the others of its kind.
- The supercars: the Turismo's turbo howl, the Bullet's burble turning to a bark, the Banshee's side pipes, the
  V12 scream of the Infernus against the softer Cheetah, the Comet's fan whirr.
- Traffic-type vehicles: a V6 sedan against an inline-six, a diesel pickup's clatter, a truck's chug and turbo on
  an 8-speed box, a bus's slow automatic.
- The turbos: the Sultan's and the Elegy's "stu-tu-tu" on a lift (no valve), the "pshhh" of the Uranus, ZR-350 and
  supercars (atmo valve), the muffled recirc of the Euros, a whistle that is airy rather than shrill, a diesel's
  whistle winding down off the throttle, the Rhino's slow big turbo.
- The sound starts a few tens of ms after getting into a car (the synth is built then): no hitch in the game.
- The Loco Low parts on the Tornado, Blade, Savanna, Slamvan, Remington and Broadway; a Transfender part on a V8.
- The tuning lines are louder than before (the level is set on the stock line now): Alien and X-Flow by ear again.
- Outside view: left and right are not swapped (the camera's right axis is forward × up of its matrix); the sources
  written to the log.
- The volume follows the menu's SFX slider; the game's engine sound is muted (the log lists the muted sounds).
- The new cars: the tuners and their Wheel Arch Angels parts, the ZR-350's rotary, the Hotknife's blower whine,
  the Hotring's side pipes, the tank, the tractor, the kart.
- Traffic: the voices (log lines `traffic car ... at ... m` and the [10 s] voices count), the cost, AI shifts
  that hunt or sound wrong, the vanilla sound coming back when a car loses its voice.
- The bikes: that the bike hook runs and the game's bike engine sound is muted, the NRG-500, the Faggio's CVT,
  the Freeway's potato-potato.
- The cockpit view (camera 16), how the shifts feel.

## Plan

1. **Sultan** (done, tried in game).
2. **Synth work for the other engine families:**
   - cross-plane V8: done with the existing `3-1x2` layout and 8 cylinders (see ENGINES.md);
   - flat-plane V8, V10, V12 and flat-6: the same mechanism, firing orders and banks to write and check by ear;
   - a supercharger (whine, no lag): done (`acoustics.blower`);
   - an inline-5 and an inline-3;
   - a diesel exhaust brake;
   - two-stroke engines (bikes): done.
3. **Engines**, by how often you meet the cars: `v8-classic`, `v8-muscle`, `v8-sedan` (done), `v6-sedan`,
   `diesel-van`, `i6-diesel-truck`, `i4-compact`, then the sports cars and the rest. Each engine comes with its
   stock line and its cars' Wheel Arch Angels and Loco Low lines.
4. **Traffic** (done, not tried in game yet). AI cars get the synth too, on a budget:
   - the N nearest cars (default 4) within a distance (default 50 m), a fade back to the vanilla sound beyond N or
     the distance. Still to do: a lighter model (fewer pipes, 24 kHz) for the distant ones;
   - AI cars have no revs: an "audio gearbox" derives the gear and revs from their speed and pedal (+0x49C), and AI
     physics is never changed;
   - cost budget about 1.5 to 2 % of a core per light car, all on the audio thread;
   - check against RenewedWorld (denser traffic).
5. **Bikes** (done offline): hook `CBike` (0x6BA63D) the same way; bike engines (inline-4, two-stroke, V-twin, singles).
6. **Polish:** starter and shut-down, damaged engine (misfires below 400 health), nitro, cutscenes and scripted
   driving. (Profiles are already built on demand, on a worker thread, when the player gets into a car.)
7. **Release:** GitHub repository (public, no workflows), licence, zip with the asi, the ini and the data folder.

## History

- **First try in game.** The user liked the sound and found two problems. There was no rev limiter in top gear: the
  final drive is now fitted to the game's top speed. The push did not match the engine: thrust now follows
  torque × boost × real ratio, scaled to keep the game's run time.
- **Second try.** The user asked for a free rev to the limiter with the handbrake held: added. Shifts sounded like a
  US automatic, so the Sport style (dual clutch, flat shifts, blips) is now the default.
- **Web render.** The user asked for the simulator's web audio model. The synth was already its line-by-line twin; the
  web client's render around it (cabin and outside mixes) was ported to `src/render.cpp`.
- **Third try.** A crash when spawning the Sultan: the model-info table was read as a pointer to the array instead of
  the array. That is fixed, and an exception guard was added. The outside sound was unnatural (intake 37 dB below the
  exhaust, Doppler), so the outside mix was rebuilt the GTA way: one distance for the car, no Doppler, no ground
  reflection, and the intake raised.
- **Open-source restructure.** The real-car profiles of the simulator were replaced by GTA-style engines in a
  catalog (engines, exhaust lines, cars). Exhaust tuning parts now change the sound. The project is now in English,
  with this documentation. The Sultan was remade first.
- **Exhaust parts in game.** Fitting a part did nothing: the exhaust is a replacement part, and only
  `GetReplacementUpgrade` (0x6D3A50) finds it. Fixed; the user confirmed the sound now changes.
- **V8s.** `v8-classic`, `v8-muscle` and `v8-sedan` (32 cars) and the Loco Low lines. A cross-plane V8 needed no new
  layout. The synth now sets its level on the stock line and then fits the tuning line, so a freer line is louder by
  itself, as on a real car. Before, every line was brought back to the same level.
- **Every car its own sound and gearbox.** The user wants each car to sound a little different and to have its own
  gearbox. Each car now has its own changes to the stock line (`line`: pipe lengths, muffler, tips, tone), its own
  automatic (`transmission`: torque converter, dual clutch, or a manual shifted for you) and its own gears and idle.
  Synths are now built on demand on a worker thread, as there are too many profiles to build them all at start-up.
- **Supercars.** Five new engines for seven cars. The Bullet got its own engine (a GT V8) instead of sharing the
  Turismo's. The synth needed nothing new: twin turbos, individual throttles, the air-cooling fan and any cylinder
  count were already there.
- **Everyday vehicles.** Seven engines for 57 vehicles. Three fixes came with them: a gearbox type set by a car
  no longer inherits the engine's other type's times; the stall rpm stays in range on slow-revving trucks; the
  manuals use closer ratios, because the game's low top speeds made first gear end at 27 km/h. The turbo whistle got
  a gain (`soundTone.turbo`): on the diesels it drowned the engine.
- **Gearboxes redone, sound fixes.** The user found the diesel idle bad, the everyday cars and taxis too sporty
  (not muffled enough), some cars too quiet, and wanted each car's gearbox to really match the car, always shifted
  for the player. The gearbox has no modes or keys any more. A converter now couples through a real converter (creep,
  flare, lock-up), a manual is shifted by a virtual driver (the revs fall with the clutch in at the rate the engine's
  inertia allows), and each car has a style (calm, normal, sporty, truck) with its own shift points and times. The
  diesel combustion stays strong at idle and its clatter is lower (the idle was a weak pulse under a hiss). The
  everyday cars got a centre box, bigger mufflers and less rasp; every car was brought to the loudness of its class,
  measured A-weighted against the Sultan.
- **Fix: exhaust parts stopped working.** Getting into a car the game cannot tune (the bus) made the game's part
  lookup fail, and the plugin then turned tuning sounds off for the whole session. Cars that are not in
  `carmods.dat` no longer have exhaust parts, and a failed lookup only keeps the current sound.
- **Every car.** The last 45 cars: tuners (sport fours, turbo four, rotary, twin-turbo sixes), sports, truck, blown
  and racing V8s, luxury V12, air-cooled flat-fours, diesel V8, farm diesel, tank and small engines. The Wheel Arch
  Angels parts of the Uranus, Jester, Elegy, Flash and Stratum are written as changes of each car's own stock line
  (`waa-alien`, `waa-xflow`). The blown V8s needed a supercharger: `acoustics.blower`. Levels set like the others.
- **Bikes.** A second hook on the same gearbox function, called by `CBike::ProcessControl`. Two synth additions:
  two-stroke engines (`engineType: "2-stroke"`) and uneven firing (`acoustics.fireAt`). 5 engines for 10 bikes; the
  scooters have a belt CVT (a converter with one ratio). The Sultan's render is unchanged, bit for bit.
- **Traffic.** The nearest traffic cars (4 by default and 8 lighter ones, within 150 m, `[Traffic]` in the ini) get the synth: one voice
  per car, each with its own synth (a pool of built synths), and a gearbox per car that only listens (gear and revs
  from the AI's speed and pedal; its push is thrown away, AI driving stays the game's). The game's engine sound is
  muted per car. The number of traffic voices drops while the audio thread is busy.
- **Traffic on its path.** First test in game: only a car that had just been hit got the synth. AI cars on their path
  are "simple" and skip the physics, gearbox call included. A scan of the vehicle pool once a frame now follows them
  too, with the speed from how far they moved and a pedal guessed from their acceleration.
- **Fewer pops.** In game the Blade popped all through a lift, louder than at full throttle. Offline the city run
  gave 444 pops for the Blade, 722 for the Hotknife and 906 for the Hotring. The carburettor's overrun fuel is now
  capped by its idle circuit, a pop burns at most 1.2 charges, its level grows as energy^0.6 instead of ^0.4, and the
  race V8 has `overlap` 0.6. City run now: Blade 1, Voodoo 0, Hotknife 57, Hotring 27; fuel-injected engines unchanged
  (the Sultan's render is identical). The test tool writes the pops with `RE_AFLOG=1`.
- **Idle level.** In game the idle sounded weak on many cars. Offline, most petrol engines idled 33-38 dBA under
  their full-throttle run (diesels -17, the muscle V8s -22, a real car about -20). A new `soundTone.idleGain` (dB)
  brings the idle up and fades out as the revs or the throttle rise; 93 cars got one, measured so the idle lands
  21 dB under full throttle (22-24 for the quiet sedans, the V12 limousines and the small engines). Diesels and
  blown V8s unchanged.
- **Hotknife.** Its own engine, `v8-hotrod-blown` (a blown Hemi), and a `zoomies` manifold: eight open pipes, four a
  side behind the front wheels, heard from there (`exhaustAt` in vehicles.json).
- **A car left running.** Standing next to it, its sound swapped between the game's and the synth's: a car standing
  still sleeps and skips the drive hook, and the mute ran out after 1 s. The per-frame scan now keeps it idling.
- **The engine, not only the exhaust.** In game only the exhaust was heard. From behind the intake was 15-20 dB and the
  block 27-30 dB under the exhaust. The block now carries the combustion's mid band (as through the bonnet) and its
  mechanical noise louder, the intake is raised: block 9-12 dB under the exhaust from behind, intake 6-14 dB, same
  overall level (trim 0.75). The idle gains were measured again (82 cars adjusted, idle still 21 dB under full
  throttle).
- **Bullet.** Its model shows a mid-mounted V6 with six velocity stacks: the `v8-gt` became `v6-gt` (3.5 L race V6,
  8000 rpm). Every mid or rear-engined car now has its intake on top of its engine, not at its front bumper.
- **Diesel crackle.** A harsh high crackle at light throttle on the diesels: the block's mechanical noise had been
  raised ×3 with the rest, and with it the diesel knock (3-6 kHz 8-9 dB over the Sultan). Back to ×1 (the block keeps
  its combustion share), and the knock's upper band (2.4 kHz) halved.
- **A breath at a stop.** Petrol cars had a constant hiss at idle: the idle gain (up to +16 dB) lifted the
  closed-throttle hiss with the engine. The idle gain now leaves the hiss out (3-8 kHz at idle: median -24 -> -27 dB
  of the sound, the worst -12 -> -18.5); the idle gains were measured again (73 cars, about +1 dB).
- **Still a breath.** Measured on its A-weighted level, the idle gain reached its target mostly by lifting what lies
  above 2 kHz (flow noise, intake hiss, the radiator fan): a V8's idle thump barely counts in dBA. The idle gain now
  lifts only what lies below 2 kHz, the same gains kept: the lows unchanged, 2-4 kHz -4 dB, 4-8 kHz -7 dB, above
  8 kHz -10 dB. The intake outside is x2.5 with the throttle closed, up to x4 open.
- **Pops that sound like the car.** In game every pop sounded the same, "a slap": one smooth 5 ms bump through fixed
  filters, then a hiss. A pop now travels a waveguide of the car's own line (temperature-dependent delays, area
  reflections, converter and wool losses, the tips' radiation), from a pocket that burns at a flame speed set by its
  size and the gas temperature, steepening into a shock along the plain pipes. Fireballs at the tip radiate as a
  sphere. Mufflers got a `type` (chambered, straight, turbo); 17 lines set one. Offline, with 16 test pops per car
  (`pops` mode, `RE_POPONLY`, `RE_POPLEGACY` for the old sound): the spectral centroid went from ~1.37 kHz on every
  car to 330-1200 Hz by line, the level from equal everywhere to -17 dB (stock sedans) up to about 0 dB (open pipes)
  against the old one; in a city lift and on the limiter, open-pipe cars stay within 1-2.5 dB of the old level.
  Same CPU cost.
- **A turbo that is simulated.** The whistle was a curve of the gearbox's spool: always the same sound. The turbo is
  now a model (shaft, turbine, compressor with stall and surge, charge plenum, wastegate, relief valve, sequential
  twins), and its sound comes from that state. `turboSpec` in the engine sheet sets the hardware; the 11 turbo engines
  got one. In game the first version screamed ("a mouse") and never went "pshhh" or "stu-tu-tu": the whistle is now
  mostly the inlet's whoosh and an airy tip whistle around 5 kHz (the pure blade tones softened, the shaft's low
  orders nearly gone), the relief valve stays open on a lift and hisses for ~0.5 s, and the boost follows the pedal
  (no part-throttle surge). Valves: none on the Sultan and the Elegy/Jester (stu-tu-tu), atmo on the Uranus,
  ZR-350 and the supercars (pshhh), recirc on the Euros/Alpha, none on the diesels. Offline (`RE_TBLOG`
  for its state, `RE_TURBOLEGACY` for the old sound): steady boost on target in the pulls, the shaft spinning down
  over ~1 s on a lift, surge flutter with no valve, diesels winding down off the fuel; the turbo's level within ±3 dB
  of the old one by engine; +0.3-0.7 % of a core.
- **A real "stu-tu-tu".** In game the surge "rattled like plastic": sharp clicks at ~25 Hz for one second. Matched on
  three recordings of a flutter (10-14 Hz, 2-4 s, a soft puff of hiss over a 200-500 Hz body each cycle): a longer
  duct (1.6 m) and piping (12 litres on the Sultan and Elegy) slow the cycle to 10-15 Hz; a heavier rotor
  (5.5e-5 kg·m² at 46 mm) and the wastegate held shut by its spring on a lift make it last ~2 s; the compressor's work
  counts only the pressure its wheel gives; each reversal is a puff (8 ms rise, 30 ms fall) of hiss with the inlet
  pipe's quarter-wave ring; the inlet's thump is low-passed at 150 Hz. Offline the folded cycle matches the recording
  (81 ms period, same puff shape).
- **A turbo with mass.** In game the wheel "had no mass", the flutter came back louder as the revs fell, and the
  "pshhh" was flat. The rotor now weighs what it should (1.4e-4 kg·m² at 46 mm, the turbine wheel included): ~1.5 s to
  spool, 2-3 s to run down. Surge, stall and the inlet's thumps scale with the wheel's speed squared (their energy),
  so the flutter fades steadily (~12 dB/s, as in the recordings) instead of growing back as the engine's flow falls.
  The relief valve's jet: a bright ring hiss and a body, its level with the jet's speed to the 3.5 (the first burst
  loud, the tail darker: centroid 5.6 -> 3.2 kHz over a second), a "p" as it snaps open, held open by the manifold's
  vacuum down to idle. Offline: a new `lift` scenario (full throttle, then a lift with light braking, revs falling to
  idle).
- **The idle gain leaves the turbo alone.** In game the flutter still came back loud near idle: the idle gain (up to
  +16 dB below 2 kHz as the revs reach idle) lifted the turbo too, its puffs and thumps sitting at 200-900 Hz. The
  turbo's part of each output is now kept out of it: on a lift the turbo fades steadily to idle (Sultan -26 -> -65 dB)
  while the engine's idle is lifted as before.
- **Vanilla driving.** In game the gearbox's push gave odd behaviours; the user wants the game's driving untouched.
  `[Gearbox] VanillaDriving=1` (the default) leaves the game's push whole: the gearbox only listens and makes the
  sound, as for traffic (`0` gives the old push back: torque, turbo, shift and limiter cuts). With the game pushing,
  top gear is geared to 96 % of the redline at the game's top speed (traffic too), not on the limiter. Offline:
  `RE_VANILLADRIVE=1`.
- **Each engine its own limiter.** Every car had the same 11 Hz cut. The limiter is now a bounce: the engine overshoots
  its limit while it fires, the cut lets it fall back by the cut's hysteresis, then it fires again; the depth and the
  rate come from the limiter (`limiterType`): `hard` for the old carburettor cars (~7 Hz, ~260 rpm deep), `ecu` for
  the injected road cars (~12 Hz), `race` for the sports cars and bikes with an ignition cut (~18 Hz, bangs), `soft`
  for the V10 and V12s (skip-fire, the revs hold), `governor` for the diesels and the small engines (no cut). Offline:
  a new `limit` scenario (4 s on the limiter, handbrake on).
- **Traffic behind the scenery.** In the middle of the San Fierro airport the user heard cars drive and honk with
  none in sight: the airport's roads run ~9 m under the runways (path nodes at z 4-5, the runways at ~14), and
  neither the game's sounds nor ours knew about walls. A traffic car the game's line-of-sight test (buildings and the
  ground) finds hidden is now muffled (-16 dB, ~350 Hz). The game's own sounds of a hidden car (horn, siren, the
  engine of the cars we do not voice) are lowered by 18 dB (`[Traffic] OccludeGameSounds=1`, within 150 m).
- **Tunnels echo.** The camera's surroundings are probed with the same test (up 8 / 16 m, 8 directions at 5 / 10 /
  20 m): a ceiling and walls on most sides make a tunnel (a bridge has no walls, a street no ceiling). There the
  walls' first reflections (delays from the walls' distance) and a 1.6 s dark tail are added, outside and, muffled,
  in the car; eased over 0.4 s driving in or out. Kept mild: +1 to +3 dB on a steady engine. Offline:
  `RE_TUNNEL=<walls, m>`.
- **Tuning exhausts are decat.** Every tuning line (Transfender, Wheel Arch Angels, Loco Low) drops the catalytic
  converter and the resonator and keeps only the final muffler (`drop: "premuffler"`). The unburnt fuel no longer burns
  in the cat: an ignition-cut car bangs on the limiter (the Elegy's Alien: 43 big pops in the offline run, now ~400,
  all on the limiter; none more on a lift with a fuel cut), and the lines are 1.5 to 2.5 dB louder.
- **A better "stu-tu-tu" and "pshhh".** In game both were "not great"; only the spool was fine. Measured against the
  three flutter recordings, the surge had the right rate (12 Hz) and spectrum but no shape: its hiss followed the
  backflow linearly with a 30 ms release, so reversal and refill differed by 5 dB (9-14 dB recorded) and every pulse
  was a block. Now each reversal is a "t" (the flow collapsing: a 4 ms burst of highs, as loud as the forward flow it
  stopped) and a "su" (the backflow's hiss, which grows with its speed squared, 2 ms rise, 10 ms release), both through
  four modes of the inlet duct (~430, 1650, 4200, 6700 Hz, lower on a bigger turbo, each wheel its own) that give the
  "tu" its pitch, with a breath of the refill ~14 dB under it. Offline on the Sultan: depth 12 dB, rise 17 ms / fall
  29 ms (recorded ~14 / ~28), 1.2 dB less per pulse (0.8-1.4). The relief valve's jet follows the valve-noise laws
  (power with the 8th power of the jet's Mach number, peak at a Strouhal number of 0.2): the bright ring hiss while
  the piston opens, then the port's jet, whose pitch falls with its speed (centroid 6.4 kHz at the burst, 4 then
  3.1 kHz in the tail), and the crackle of a choked jet above ~0.9 bar (shock cells, beta^4). The tail is 4.7 dB
  louder, now over the engine on the overrun; the burst is soft-limited (peaks under 0.86). Offline: `RE_TURBOONLY=1`
  renders the turbo alone.
- **A turbo that whistles like one.** Still "not a real turbo" in game, spooling or letting go. Offline the turbo sat
  14-18 dB under the engine on boost, and its only tone was the blade passing at 10-15 kHz (the rest a hiss). Its
  sound is now built on the four parts the turbocharger noise literature names: the **synchronous whistle** at the
  shaft's own frequency and its second order (the rotor's unbalance, a force with the speed squared: 0.5-2.4 kHz on
  the Sultan, lower on a bigger turbo), louder under load, its pitch wandering a few tenths of a percent with the
  gas pulses; the **whoosh** of the inlet (1-4 kHz); the **tip clearance noise**, a broad hump at 3-6.5 kHz under the
  blade passing; and the blade passing itself, airy and high. Spooling, the whistle rises with the shaft; on a lift it
  falls as the wheel runs down, under the "pshhh", or chopped by the surge's reversals into the "stu-tu-tu". On
  boost the turbo is now ~9 dB under the engine (whistle -11, whoosh -14, tip noise -16 dB); peaks stay under 0.9 on
  the 11 turbo engines, same CPU cost.
- **A rotary that crackles.** The ZR-350 made no pop at all (0 in every offline run): its combustion burnt like a
  piston engine's. A rotary's faces do all the strokes at once, and that is now in the afterfire: the long, thin,
  moving chamber leaves 5-13 % of the mixture unburnt at its trailing end, the exhaust port opens while that end still
  burns (hotter gas, a flame carried into the manifold), each face's intake opens on the exhaust of the face ahead
  (dilution 1.0), the oil pump adds a little unburnt oil, and on the overrun a third of the fuelled faces misfire.
  Its ECU now fuels 60 % of the overrun cycles (`overrunFuel` 0.6, was 0.1). Offline: ~14 pops a second for the first
  second of a lift, down to ~3000 rpm (25 per lift, 35 with a Transfender exhaust), 168 in the city run (was 0), a
  rare one at idle; none on the limiter (its ECU cuts the fuel). Other engines unchanged.
- **Telemetry.** `Telemetry=1` in the ini shows a panel while you drive a synthesized car: what the engine simulates
  (revs, throttle and load, manifold pressure, limiter, fuel cut and ignition retard, lambda, misfires, pops, unburnt
  fuel and flames in the line), the thermal model (intake air, water, oil, gas at the port, mid-line and tip, the
  wall, the catalytic converter), the turbo (shaft rpm, boost against its target, wastegate, relief valve, surge) and
  the gearbox (gear, speed, torque, lock-up). F7 hides it. The audio thread publishes a snapshot every 20 ms that the
  game thread reads without waiting.
- **A turbine housing that gets hot.** The telemetry showed the exhaust temperatures jumping hundreds of degrees in
  half a second: the panel showed the gas at the valve, which does change within a few cycles. It now shows what a
  gauge reads, an EGT probe with its own thermal mass (850 -> 390 C in 0.5 s became 533 -> 401 C over 6 s on a lift)
  and the metal (manifold, turbine housing, pipe, catalytic converter). It also showed a real fault: the Sultan's
  turbine housing sat under 100 C after minutes of driving (13 kg of cast iron, heated through a pipe's surface,
  cooled like a pipe under the car). Its mass now follows its size (~4.5 kg for a 46 mm inducer), the volute and the
  wheel give it 12 times a pipe's hot surface, and it sits in the engine bay: 290 C at a hot idle, about +9 C a
  second at full throttle. Peaks unchanged on the 11 turbo engines (0.91 at most).
- **The monster trucks' own engine.** They shared the Bloodring Banger's `v8-blown`. They now have `v8-monster`: a
  9 L methanol big-block under a big Roots blower, mechanical injection that keeps feeding on the overrun, a 1300 rpm
  lumpy idle, eight open zoomies pointing up, a two-speed automatic and an ignition-cut limiter that bangs. A gearbox
  fault showed up with it: a converter automatic's shift point ignored the converter's slip, so a box with a high
  shift point sat on the limiter before shifting (the monster trucks in first, up to 66 km/h). The engine's own revs
  now also call the up-shift. Offline the pull stays under 0.84; the limiter's bangs (a burnout against the brake,
  top speed on the limiter) reach the soft clip, as the old engine did.
- **Temperature that the sound follows.** Checked offline (`RE_WARM=0` / `1`): from a cold to a hot engine the
  exhaust's resonances rise x1.17 (Sultan, Admiral) to x1.31 (ZR-350), the speed of sound in each pipe following its
  gas. The pops' own line had no thermal mass: its walls heated in 2.5-6.5 s and cooled in 5-10 s. They now take
  20-50 s and 40-80 s (a 1.5 mm steel pipe), with the same equilibrium, so the bangs depend on the last minute of
  driving; a cold start also cools that line (ZR-350 lift: 6 bangs cold, 18 hot).
- **Weather, and flames.** The game's weather, clock, rain and wind now set the air the engines breathe: its
  temperature and humidity (from the weather type, its region and the hour), the rain on the radiator, the
  intercooler and the line, the wind in the cooling airflow; the combustion pressure follows the air's density
  (offline, a desert afternoon against San Fierro's rain: -0.5 dB, a brighter tone, 74 against 40 C in the intake).
  The telemetry shows them. A bang at the tip or past the last muffler spits the game's muzzle flash out of the
  exhaust (`ExhaustFlames`): the open pipes and the decat tuning lines, not a stock car's muffler. The monster
  trucks bang far less (970 -> 129 in the city run: `overlap` 0.65, `overrunFuel` 0.15).
- **A flywheel for each engine.** The free engine (clutch in, neutral, wheels in the air, a lift with the clutch or
  the converter slipping) used to fall at one rate for every car (5000 rpm/s in neutral): it now slows by its own
  friction and pumping over its own flywheel, held up by its fuel system (a modern ECU's dashpot, a carburettor's
  shut throttle, a race engine's nothing). Limiter to idle: Sultan 3.7 s, Infernus 3.6 s, Admiral 3.0 s, Sabre
  2.2 s, Elegy 1.9 s, Monster 1.0 s (it was about 1.3 s for all).
- **The turbo against real recordings, and a full audit.** Against four recordings (an RB26 and three flutters), the
  simulated whistle was the wrong line: a steady beep at the shaft's frequency (~2 kHz), where the recording has the
  full blades passing, gliding from 3.2 to 7.7 kHz and back in 1.2 s. The whistle is now that line; the rotor is lighter
  (0.8e-4 kg m2), and the sound pants with the cylinders. The flutter rang on four fixed bands; its body now falls with
  the wheel. Sultan: 12.5 Hz, 11 dB deep, -0.6 dB a pulse (recorded: 11-14 Hz, 12-14 dB, -0.7 to -0.8 dB). The trucks'
  turbo is 8 dB louder. The audit found two faults on every car: no harmonics above ~2 kHz (now steepened waves), and
  the same tailpipe noise on all cars, flat above 2500 rpm (now from the gas speed). Cylinders are uneven by fuel
  system. 38 engines, 4 runs each: all finite, mean level within 0.3 dB of 0.2.0, about 13 % more CPU. The blow-off
  valve was not checked against a recording.
- **Airbox or cone.** In game the new turbo was too loud. A stock car now has a closed airbox: on a pull the turbo drops
  10 to 14 dB (the Sultan's from 11 to 25 dB under the whole). A tuning exhaust brings a cone filter: the turbo is only
  4 to 5 dB down, and the engine's own intake comes up (Flash +6 dB, Savanna +11 dB).
- **Whole code gone over, then simulated cylinders.** First the same sound for ~40 % less CPU (pipes and the 3D mix in
  SSE2, slow curves every 8 samples, no denormals). Then the cylinders. Three faults showed on the way: the overrun rang
  as loud as the pull (an unburnt cylinder's breath now mostly stays in the port), the muscle V8 choked on its own
  exhaust at idle, and its lope was flat (3 dB; now 7-8 dB at ~4 Hz, against 17 dB with the drawn pulses). 38 engines, 5
  runs each: all finite; a pull is within 0.4 dB of before on average, the overrun -2.7 dB, the idle +2 dB, and engines
  differ from each other as much as before. Measured offline only. A two-stroke's gas flow was also counted by half.
- **No more common voice, a new flutter, a realistic gearbox.** In game the pshhh was good, the flutter not yet, and every
  car still sounded like the same audio engine. Measured on the 38 engines: a loudness spread of 2.5 dB, the same
  mechanical noises, and above 800 Hz a sound that repeats itself from one cycle to the next (0.93) where a recorded
  engine does not (0.3-0.5). Now 3.8 dB, noises of each car's own, silencer types, dual lines, and turbulence in the pipes
  (0.4-0.9). The flutter's "tu" is a voiced, falling note, as in the recordings. `[RealisticGearbox]` pushes the player's
  car with its own engine. Checked offline only: 38 engines x 5 runs finite, 152 cars driven flat and uphill. To check
  in game: the "push gain" lines of the log and the 0-100 times.
- **Gear choice reworked after the first drive.** In game: up-shifts with the foot off hid the engine braking, and in too
  high a gear the slipping clutch droned on one note. On 152 cars in the `drive` scenario: up-shifts off the gas 1.5 -> 0.1
  per run, short-shifts at full gas 1.3 -> 0. The vanilla driving's speeds are identical. To check in game.
- **Every engine type simulated.** The rotary and the two-strokes still played drawn pulses. They now have their own
  chambers. Types that ran too even got their real manifolds: share of the sound below the firing order, truck V8 5 ->
  48 %, police V8 29 -> 41 %, family V6 2 -> 18 %. 38 engines x 5 runs finite. The expansion chambers barely move the
  simulated filling with the revs (0.4-0.5): the power band comes from the torque curve. To check in game.
- **Rotary levels, engine braking.** In game the ZR-350 was loud at idle and weak on the gas, and engine braking was
  barely heard on any car. Its idle flag had given it the bridge port's intake timing (poor filling at low revs), and the
  idle correction added 10 dB. Idle against the pull at 80 % revs, stock ZR-350: 15 -> 24 dB under. Engine braking, mean
  of 38 engines: +6 to +8 dB outside. 38 engines x 6 runs finite. To check in game.
- **White noise on the Hermes.** In game. A 6.6 L V8 on one 57 mm tip blows at 230 m/s: the jet's noise and the eddies
  followed that speed. Measured on 152 cars, the note (periodicity from 300 Hz to 2 kHz) of the worst ones: full gas 0.39
  -> 0.77, cruise 0.40 -> 0.67, off the gas 0.32 -> 0.62. The jet levels off above 50 m/s, the eddies have a ceiling along
  the whole line (2.5 samples), and the old V8s' line has a resonator and a 64 mm pipe. To check in game.
- **Stock cars that sounded tuned.** In game. At full gas a stock Sunrise had 85 % of its A-weighted sound between 0.8 and
  5 kHz, 66 % with a Transfender exhaust: the factory mufflers' losses began at 3.6 kHz, the sport ones' at 1.7. Now 1.05
  kHz (`oem`), 1.5 (`turbo`), 2.2 (`chambered`): 52 % on that car. Stock muscle cars and V12s are 2 to 3 dB quieter
  (`stockGain`), stock fuelling is clean (`afterfire.factory`). `popiness` is read but nothing uses it since the simulated
  afterfire. To check in game.
- **Engine braking on a tuning exhaust.** In game. Its level was set against the stock line's pull: 11 to 15 dB under the
  tuned one. It is now set against the tuned line's own pull, measured from 900 Hz up and after the output's squeeze: 2 to
  9 dB under. All 126 car and part pairs finite. To check in game.
- **Saturation, far traffic, the car left behind.** In game. Tuned lines, 126 car and part pairs at full gas: time over the
  output's knee 23 % on average (77 % at most) -> 6 % (14 %), 1.6 dB quieter on average. Far cars at 24 kHz: within 2 dB of
  the full synth, half the cost; 13 voices cost 50 % of a core. Mixer checked on a simulated clock (a car passing from
  150 m, a car gone, an engine switched off): no cut, no click. The game side is still to check.
- **`i4-compact`, Emperor, Wayfarer.** In game. The economy four was the smoothest of the petrol fours: half orders 14 dB
  under the whole at full gas (sport four: 6 to 8). A log manifold with uneven runners brings them to 5 to 11. The Emperor
  and the Wayfarer had been missed: their lines of `vehicles.ide` have tabs, not commas, between two fields.
- **The bench's sound.** The author's engine bench plugged in as the sound of the petrol four-strokes. Against the bench
  itself: within ~2 dB per band on the gas. 126 tuned pairs: over the output's knee 0.2 % of the time (1.5 % before). Tried
  in game: the diesels and the pops were better before, so both are back on the older sound.
