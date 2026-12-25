# How it works

## Overview

```
game physics step (30-50 Hz)                          audio thread (XAudio2, 10 ms buffers)
 CAutomobile::ProcessControl                           ┌───────────────────────────────────────────┐
  └ cTransmission::CalculateDriveAcceleration  ──hook──▶ frames (speed, pedal, gear, pose)         │
       our gearbox picks the gear, the revs,           │  interpolated one step behind             │
       scales the game's thrust to the torque curve    │  one voice per car: EngineSynth + mix     │
                                                       │  CarRender: cabin or outside mix          │
 CAESoundManager::Service                              └───────────────────────────────────────────┘
  └ CAESound::CalculateVolume ──hook── mutes the engine sounds of the synthesized cars
```

The car the player drives is synthesized (and the car they just left, while its engine runs), and so are the nearest
traffic cars (see below). The others stay vanilla.

## Traffic

Most traffic never reaches the gearbox function. A car on its path with nobody touching it is "simple":
`CAutomobile::ProcessAI` (vtable +0x108) moves it along the path and `ProcessControl` skips the physics, the gearbox
call included. Only cars with full physics go through it, which is mostly a car that has just been hit. So once per
game tick (call at 0x53BFC7, inside `CGame::Process`) the plugin walks the vehicle pool (`CPools::ms_pVehiclePool`, 0xB74494) and looks at every
car with its engine on (`bEngineOn`), somebody at the wheel and not wrecked:

- a car the drive hook saw in the last 3 ticks is stepped there, with its driver's real pedal and speed;
- any other car gets its speed from how far it moved along its nose, over the game clock (smoothed over 0.2 s), and
  a pedal guessed from how fast that speed changes (at most 0.7: traffic drives gently): a push to speed up, a
  little to hold a cruise, none to coast, the brake to slow down. Measuring over the game clock matters: with
  several physics steps a frame (Renewed120) the time step is shorter than the time the car moved in.

For a car somebody else drives:

- it is followed when it comes within 1.2 × `[Traffic] Distance` of the camera. It gets its own gearbox, set up like
  the player's from its profile and its handling, and its own sound sources from its model;
- that gearbox only listens: it takes the car's speed and its driver's pedal and brake, and gives the gear, the revs,
  the shifts and the load. The push it returns is thrown away: AI driving stays exactly the game's;
- every 0.2 s the nearest followed cars within the distance get a voice: `[Traffic] Cars` of them, and 8 more. The
  first ones within 45 m have the full synth; the others a light one, at half the sample rate and half the cost. The two
  cross in 0.15 s when a car comes near. The last third of the distance fades to nothing, and a car that loses its voice
  fades away. A car that already has one counts as 20 % nearer, so two cars at the same distance do not swap back and
  forth; one hidden by the scenery counts as further. The game's engine
  sound of a voiced car is muted, and comes back when it loses its voice;
- when its engine is switched off, its revs run down and stop. It is dropped when it has not been seen for 1 s (deleted);
- the budget: each voice costs about 5 % of a core on the audio thread, a light one half of that. Above 55 % the plugin
  allows one traffic car less, below 42 % one more, up to the setting;
- when the player takes a traffic car, its voice goes on with the player's gearbox.

The car the player leaves with its engine running keeps its voice. Once it stands still the game puts its physics to
sleep and stops calling the drive hook, so the same scan keeps it idling and its game engine sound muted
(otherwise the two sounds would swap every second). When the player takes another car, the first one goes on as a traffic
car with nobody at the wheel, with its voice, its gearbox and its tuned line. Its engine stops when the game stops it.

Each voice has its own synth: two taxis need two synths, each with its own random seed so they do not sound exactly
alike. Synths are built on the worker thread (30-80 ms); a car stays silent while its synth is built, then fades in.
When a car goes away its synth goes back to a pool (10 kept) and the next car of the same profile takes it.

## The synth (`src/synth`)

`grw::EngineSynth` is the author's own physical engine model, taken from their driving simulator (the C++ version,
which matches the web version line by line). No samples are used:

- **Cylinders and combustion.** At each firing event (rpm / 120 × cylinders), a pressure pulse enters the primary pipe
  of that cylinder. The pulse follows the firing order, the exhaust cam duration, the manifold pressure, the mixture
  and cylinder-to-cylinder spread. It also covers unsteady idle, the choppy idle of big cams or rotaries, diesel knock
  and variable cam timing.
- **Waveguide exhaust and intake.** Pipes are pairs of delay lines with losses, joined by scattering junctions. Two-port
  elements model the catalytic converter, the resonator, the muffler and the turbine. An open end radiates the sound and
  adds jet noise. The network is built from the engine's `acoustics`: manifold layout, lengths and diameters, line,
  tips.
- **No programmed harmonics.** The character of a V8, a four or a diesel comes out of the pipe resonances, the geometry
  and the firing order.
- **Load.** `rpm`, `throttle` and `load` drive the model; negative load is engine braking. Overrun fuel cut is
  progressive with retarded ignition, and the limiter cuts fuel or spark. Each engine has its own limiter
  (`limiterType`): the revs overshoot the limit while it fires and fall back during the cut, so the bounce has the
  depth and the rate of that limiter (an old breaker cut, an ECU fuel cut, a race ignition cut, skip-fire, a governor).
- **Afterfire.** Unburnt fuel is carried cell by cell down the exhaust line and can pop or bang. On overrun a
  carburettor only feeds through its idle circuit, at a flow set for idle: the higher the revs, the leaner each cycle,
  so a carburetted V8 burbles with a pop now and then instead of a volley. A pop burns at most about a cylinder's
  charge (more fuel than that burns as several pops or a flame), and its loudness grows with its energy to the power
  0.6, so small overrun pops stay below a real bang. `afterfire.overlap` sets how much burnt gas the cam overlap
  leaves in a closed-throttle charge (slow, late burns): the race V8 uses 0.6.
  A rotary is its own case: its three faces do all the strokes at once, so each face's intake opens while the face
  ahead still exhausts (strong dilution on a closed throttle); its chamber is long, thin and moving, so the flame
  never reaches the trailing end and 5-13 % of the mixture is quenched unburnt, and the exhaust port opens while that
  end still burns (hot, burning gas leaves with it); its oil pump meters oil into the chambers, fuel cut or not. On
  the overrun about a third of its fuelled faces misfire, and their charge goes out into a manifold the burning faces
  keep lit: the rotary crackles on a lift.
- **Loud waves are not small sounds.** The crest of an exhaust pulse runs in hotter, already moving gas and catches up
  with its foot (`Pipe::readSteep`: a delay that depends on the wave's own pressure), so its front steepens along each
  pipe. This is where a loud exhaust gets its harmonics above ~2 kHz.
- **The tailpipe's jet.** Its noise comes from the real speed of the gas at the tips (flow, temperature, section: 40-110
  m/s at the redline on most cars), so it rises with the revs and differs from car to car, and it breathes with the
  pulses.
  Above 50 m/s its noise levels off, and the eddies' blur has a ceiling: an engine on a small tip stays an engine, not a
  hiss.
- **The bench's pipes** (`pipes.cpp`, every four-stroke petrol engine). A port of the sound core of the author's own engine bench, a web page. Each cylinder opens into its own runner; the runners meet in
  collectors, then come the turbine or the catalytic converter, the line, a silencer of two chambers and the tail pipe.
  What is heard is the change of the flow at the tip, the intake's flow, and the block. A compressor keeps an idle
  audible next to a full pull.
  - `EngineSynth::pipeSpec` describes each car in its terms: cams from their durations and lobe angle, runners, banks,
    one or two lines, the silencer from its type and size, a tuning line when one is fitted.
  - The revs, the fuel cuts, the afterfire, the turbo, the gears and the cabin stay the mod's own.
  - The compressor plays every engine as loud, so each car's loudness is put back once, when it is built, up to what the
    output holds. The hiss of the jet is scaled to the engine's size: big engines drowned in it.
- **Simulated cylinders** (`cylinders.cpp`, for the diesels, the rotary and the two-strokes). At every sample each
  cylinder has a volume (rod and crank), a pressure, a mass and a share of burnt gas. It compresses, burns (a Wiebe
  curve; a diesel's premixed knock, then its slower burn), loses heat to its walls, and trades gas through its valves:
  an orifice flow, choked at blowdown, solved together with the wave in the pipe behind. Manifold vacuum, boost, back
  pressure, cam overlap, compression and valve count act through it. The burn is slower in a thin or diluted charge, and
  later at idle, when cold, on boost and as the foot lifts.
  - A cylinder that did not burn sends only 27 % of its breath as a wave (`kSend`): the port's gas just moves back and
    forth. This is a fit, not a measure: without it the overrun was as loud as the pull.
  - The idle opens the throttle until the cylinders get 23 % of a full charge: a wild cam breathes its own exhaust back.
  - The gas torque speeds up and slows down the crank against the flywheel, mostly at idle.
  - The pressure's rise shakes the block (two bands near 1 and 2.3 kHz, lower on a big bore; a diesel's chamber rings
    at 1.84 c / pi B), and a cold piston slaps at the top of its stroke.
  - Levels: `gainScale` and `idleGain` were set by ear on the drawn pulses, so the constructor plays both sources and
    gives the cylinders the same loudness, on a pull and at idle. It is done once per model of car.
- **Engine braking.** The simulated cylinders are 10 to 20 dB quieter off the gas than on it. Off the gas with the revs
  up, the sound below 2 kHz is raised (14 dB at most) towards about 8 dB under the pull. The gain follows the engine's
  own level, so revs where a pipe already resonates are not raised further. This is a mixing choice, not physics.
  With a tuning exhaust, the reference is that line's own pull, its cracks held by the output's ceiling (24 dB at most).
- **A tuning line's level.** A freer line comes out louder by itself, up to what the output holds. When it is built, its
  level is set so that only the short cracks of its waves (6 % of the time) reach the soft ceiling: more, and the body of
  the sound is squashed into a buzz.
- **Engines without valves** (`chambers.cpp`), with the same gas laws.
  - *Rotary*: two rotors of three faces, 1080 degrees of shaft per face, a sine for a volume. The exhaust stays open 393
    degrees, so two faces share it for a while and its pipe is never shut. The burn is long (half at ~32 degrees), and
    14 % or more of it smoulders until the port opens. The apex seals leak. At idle, burns are uneven and some fail.
  - *Two-stroke*: a crankcase with reeds, transfers and an exhaust port opened by the piston. The fresh charge pushes the
    burnt gas out, some follows it and comes back with the pipe's wave. A cylinder still full of burnt gas does not
    light. Off its power band (from the torque curve) it burns badly: set by hand, not a result of the pipe.
- **Uneven cylinders.** Each cylinder has its own strength and each burn differs from the last: 10 % and 4.5 % with a
  carburettor, 7.5 % and 3.5 % with single-point injection, 4 % and 2.2 % with one injector each. The differences put
  half orders between the firing ones: the burble of an old engine.
- **The inlet.** A stock car breathes through a closed airbox and its snorkel. A car with a tuning exhaust
  (`tunedLine`) gets a cone filter with it: a short pipe open to the bay, so the intake is louder and brighter, and the
  turbo is heard through it. The airbox keeps the turbo's highs in (`Turbo::setCone`: a two-pole low-pass at 1.8 kHz,
  -8 dB, with a tenth leaking through, a fifth on a diesel). The relief valve vents under the bonnet, not in the box:
  it is only a little quieter on a stock car. `acoustics.intake.filter: "cone"` gives a cone to any engine.
- **The turbo.** `src/synth/turbo.cpp` simulates the turbo instead of drawing a whistle from a curve. The turbine is
  driven by the exhaust's flow and temperature (the spouting speed of its expansion), its back pressure set once at
  load so the boost reaches ~90 % of the target at the engine's spool rpm. The compressor's flow follows a
  Moore-Greitzer characteristic through its duct (Greitzer's equation), so a closed throttle can stall it and surge it
  back and forth; it takes the work its pressure ratio needs. The charge piping is a plenum the engine breathes from at
  its throttle's share. The wastegate's actuator opens with the charge pressure, and the boost asked for follows the
  pedal (cruising, the gate stands open; a diesel's follows the fuel, so off the fuel the turbo winds down). The relief
  valve is a sprung piston between the charge and the manifold that bounces on its seat; the manifold's vacuum holds it
  open on a lift, so it vents what the spinning wheel still pumps, the hiss falling with the wheel (`atmo`: to the air,
  the "pshhh"; `recirc`: back to the inlet, muffled). Its jet follows the valve-noise laws: power with the 8th power
  of the jet's Mach number, a spectrum peaking at a Strouhal number of ~0.2 (f = 0.2 U / D). While the piston opens
  the jet leaves through the thin ring under it (a bright "ts"); once it is up, the port's jet takes over, and its
  pitch falls with its speed, so the first burst is the loud, bright "psh" and the tail darkens and fades as the
  wheel runs down; above ~0.9 bar the jet is choked and its shock cells add a crackle; the valve snapping open adds
  the "p". With no valve (`none`) the charge surges back through the wheel:
  the duct (filter to charge pipes, ~1.6 m) and the charge piping set the cycle, 10-15 Hz, and the rotor's inertia
  (0.8e-4 kg·m² at a 46 mm inducer: the nickel-alloy turbine wheel weighs far more than the compressor's) how long it
  lasts (~3 s); each reversal's noise is its energy, the wheel's speed squared, so it only fades as the revs fall; the gate's spring keeps it shut on a lift, so the turbine still turns the wheel. Each
  reversal is a "tsu": the flow collapsing at once sends a pressure step up the inlet (the "t", a 4 ms burst of
  highs as loud as the forward flow it stopped), then the air rushes back through the wheel (the "su", a hiss growing
  with the backflow's speed squared, 2 ms rise, 10 ms release), both through a broad band
  that falls as the wheel slows (~800 Hz, then ~300 Hz) and a little colour from the inlet duct, with a breath of the refill flow ~14 dB under it: the "stu-tu-tu", matched on four recordings
  (rate, depth, pulse shape, spectrum). Twin turbos share the
  flow; the rotary's sequential second turbo is pre-spun by its exhaust valve and its outlet opens once it has caught
  up. The sound comes from that state: the whistle, which is the full blades passing: 2-8 kHz while
  the wheel spools up or runs down, fading above ~8.5 kHz on full boost (a recording of an RB26 shows this line and its
  double, and nothing at the shaft's own frequency; that one is kept faint, louder on a truck's big wheels), the inlet's whoosh rising with the wheel, the leak over the
  blade tips (a broad hump under the blade passing), the blade-pass tones riding on the flow's turbulence and softened by the
  inlet pipe, the airbox and the bonnet, faint buzz-saw orders when the tips pass the speed of sound, the stall and
  surge noise, the inlet's thumps, the relief valve's jet (the whistle, the whoosh and the tip noise all
  pant with the cylinders' pulses), and on the exhaust side the turbine whine and the
  wastegate's flow.
- **The sound of a pop.** Each pop travels a waveguide of the car's own line, kept apart from the engine's: the
  runner and collector, the turbine (it chops the wave), the pipes, the catalytic converter (a resistance that eats
  the highs), the resonators and the mufflers by their `type`, then the tips. Each section has a wave going each way
  and a loss per pass; area changes reflect part of the wave, and the tip lets the highs out and sends the lows back.
  The gas temperature in each section sets its delay, so a hot line rings higher. The source is the pocket's burn:
  its length in the pipe is the mixture's volume over the pipe's area, and the turbulent flame crosses it faster in
  hot gas and along a long pocket (a big pocket burns in a fast deflagration, a small one in a soft tick). The flame
  rate flickers, so no two pops are alike. A strong wave steepens into a shock along the plain pipes on its way to the
  tip, which gives the crack, while chambers, wool and the monolith take that strength away. A pocket that lights
  outside the tip is a fireball in the open air: it grows as a sphere and is heard directly. What is heard is the
  change of the flow out of the tips. A stock car with a catalytic converter and chambered mufflers pops dull and
  low ("bloop"); straight-through mufflers and open pipes crack.
- **Heat.** Gas and wall temperatures vary along the line. The speed of sound in each pipe depends on them, so the tone
  changes between a cold and a hot engine.
- **Also modelled:** turbo (spool, whistle, wastegate, blow-off), gear whine and clunks, shift transients, fans, the
  timing drive and closed-throttle hiss.
- **Level calibration.** When a profile is built, the synth runs full throttle at 3000, 4500 and 6000 rpm to set its
  level. That takes about 70 ms per profile in 32-bit, on a worker thread, when you get into the car. The level is set on the
  stock line; a tuning line (`acoustics.tunedLine` / `tunedTips`, a RenewedEngine addition to the synth) is fitted
  afterwards, so a freer line is louder.

## The render (`src/render.cpp`)

The synth gives separate outputs (exhaust, intake, mechanical, pops). `CarRender` mixes them as the simulator's web
client does:

- **Cockpit view** (camera mode 16, the player driving): cabin mix (`interior` = 1, more intake and mechanical
  noise), a light low-pass, a -4 dB 10:1 compressor with make-up gain, pops on top that briefly duck the engine.
- **Outside views**: GTA-like placement, with no Doppler. Three sources (exhaust tip, intake, engine block) are taken
  from the car model (exhaust and engine dummies of the vehicle structure, else the collision box). The intake is at
  the front for a front engine; when the engine frame is behind the middle of the car (mid or rear engine: the Bullet,
  the Infernus, the Comet, a bus) it is on top of the engine. Each source gets a
  soft directivity and air absorption. Constant-power panning follows the camera's right axis, with an ear delay. The
  level is 1 up to 6 m (chase camera) and 1/r beyond. A traffic car the scenery hides from the camera (the game's
  line-of-sight test on buildings and the ground, a few times a second) is muffled: -16 dB, low-passed to ~350 Hz
  (a car in a tunnel under the camera). The game's own sounds of a hidden car (its horn, its siren, the engine of a
  car we do not voice) are lowered by 18 dB the same way (`[Traffic] OccludeGameSounds`). In a tunnel (a ceiling
  within 16 m over the camera and walls on most sides within 20 m, probed with the same test ~4 times a second) the
  walls send back their first reflections (across and back, then twice across, low-passed at 2.5 kHz) and the reverb
  grows into a dark ~1.6 s tail: +1 to +3 dB on a steady engine, a pop's tail ~20 dB under it; in the car it comes
  through the glass, muffled (`TunnelEcho`). A small reverb and a linked stereo limiter finish the mix. The
  intake is raised ×2.5 with the throttle closed, up to ×4 open, so it can be heard from outside. The engine block radiates its mechanical noise and a
  share of the combustion (the exhaust's 300-2500 Hz band, ×0.4): through the block and the bonnet, a real engine is
  heard too, not only its exhaust. From behind the block is 9-12 dB under the exhaust, more from the front. The three
  sources are trimmed by 0.75 so the car stays as loud as before.

## The gearbox (`src/gearbox.cpp`)

The game has no revs and no gear ratios: a "gear" is a speed band, it shifts instantly at fixed speeds, and the
thrust gets a per-gear factor (`1 + k·(1 − (g−1)/(n−1))²`, k = 3, 4 or 5).

RenewedEngine replaces **only the player's gear choice and thrust factor**:

- **The gear choice** is always automatic. The up-shift rpm goes from the car's light-throttle point to its
  full-throttle point with the pedal (floored again, it does not short-shift during the first half second).
  - Floored below 58 % of the redline: straight down to the lowest gear that leaves revs to climb (three gears at most, two
    for a converter).
  - Off the gas: the gear is held, for the engine braking, unless the car has been driven gently for a while. The
    down-shifts come earlier the harder it was driven, on the brakes, and with a sporty driver.
  - `VanillaDriving=1`: the game can push a truck faster than its short gears; it then skips some.
  - A clutch only slips in 1st and reverse. In the other gears the engine turns with the wheels.
- **Each car has its own gearbox** (`transmission` in `vehicles.json`):
  - **torque converter**: the engine meets the wheels through the converter. At a stop it sits just under idle (the
    car creeps). At full throttle it flares to the stall speed, then the wheels catch up and the slip shrinks to a
    few percent. The shifts slide the revs from one gear to the next while the push only sags. The lock-up clutch
    of the 80s-90s automatics couples the engine in the top gears when cruising and opens under heavy throttle.
  - **manual, shifted for you**: lift (the throttle closes), clutch in (the engine is free and loses revs at the rate
    its flywheel allows, see below), next gear, clutch out (the engine is dragged to the new gear's revs). A sporty driver blips the throttle on the way down. A slipping clutch at a
    launch.
  - **dual clutch**: the clutches hand over in about 0.15 s. Going up under power the ignition is cut with the
    throttle open (flat shift). Going down, a blip.
  - a **style** (calm, normal, sporty, truck) sets the shift points and the shift times.
- **The engine on its own** (clutch in, neutral at a standstill, wheels in the air, a lift while the clutch or the
  converter slips): it slows by its friction (0.6 bar plus a rise with the revs, more for small cylinders and
  diesels) and, throttle shut, its pumping against the manifold's vacuum, over its flywheel. The flywheel is
  `engineInertia`, at least what a street car of that size has (0.05 + 0.045 kg m² per litre, 60 % for a race
  engine, a diesel's 0.1 per litre), a converter's impeller adds a quarter. The fuel system holds the revs up: a
  modern ECU's dashpot and idle air (`ecu` 0.6, `soft` 0.5, a diesel's governor 0.6), an old carburettor less
  (`hard` 0.8), a race engine not at all; near idle the idle control lands them softly. From the limiter to idle:
  about 3.5 s for a Sultan or an Infernus, 2.2 s for a Sabre or a PCJ-600, 1.9 s for a tuned Elegy, 1 s for the
  Monster.
- **Thrust** (only with `VanillaDriving=0`; by default the game's push is left whole and the gearbox only makes the
  sound, as for traffic): game thrust × (torque(rpm) × boost × real ratio) / (the game's per-gear factor), with one scale factor
  per car. That factor is set so a full-throttle run lasts as long as with the game's gearbox, which keeps the
  game's performance.
- **`[RealisticGearbox]`** (player's car only, off by default) replaces the push instead of scaling it:
  - the acceleration is torque × boost × ratio × final drive × efficiency / wheel radius, over the handling's mass (a
    bike's × 0.55: the game's are twice too heavy) plus the flywheel seen through the gear. A converter multiplies the
    torque while it slips. Nothing is pushed during a manual's clutch-in or a limiter cut;
  - the game's air is 2-3 times as thick as the real one. The push gives back what a car's engine lacks to reach its
    game top speed, down to a real car's drag. Its gravity is also twice the real one: the push carries half of a climb.
    An engine too small for its car gets at least 50 W/kg (25 for the heaviest), and below ~30 km/h every car climbs;
  - the game wants a speed step per driven wheel, and a wheel moves the car by less than it asks. That share is measured
    while driving (no wheelspin, no steering, no shift), per model;
  - off the gas, the engine's friction and pumping act through the gear. Reverse, burnouts and the wheels in the air
    keep the game's push. Offline, 0-100 km/h: Infernus 3.7 s, Sultan 5.3 s, Sabre 6.8 s, Taxi 7.4 s, Primo 16.5 s.
- **Final drive**: scaled so that top gear reaches the limiter just under the game's top speed.
  When the game pushes the car (traffic, or `VanillaDriving=1`) nothing holds it under the limiter, so its top speed
  comes at 96 % of the redline in top gear instead.
- **Handbrake + throttle at a standstill**: the engine revs freely up to the limiter (burnout start).

## Exhaust parts

The slot of the exhausts is read from the model info of any exhaust part (`CBaseModelInfo +0x12` flags, bits 10-14;
it is 19). Flag 0x100 of the same flags marks a part that *replaces* a frame of the car, and the exhausts are such
parts. `CVehicle::GetReplacementUpgrade(slot)` (0x6D3A50) returns the model of the replacement part in a slot, or -1.
`CVehicle::GetUpgrade(slot)` (0x6D3650) only finds added parts, and it never sees an exhaust. Every 0.5 s
the plugin looks at the player's car. If the part changed, it switches to the profile built for that exhaust line.
All the exhaust lines of a car are built when you get into it, so there is no gap when it gets tuned. Idle synths go
to the pool (see Traffic). Traffic cars always use their stock line.

## Weather and exhaust flames

The game has no temperature or humidity, so they come from its weather (`CWeather` old and new type, their
interpolation, the rain, the wind and its direction) and its clock. Each weather type belongs to a region and has an
afternoon peak, a day-night swing and a relative humidity (Las Venturas 38 C and 15 % on an extra sunny day, the San
Fierro fog 14 C and 97 %); the air is coolest before dawn, rain takes 3 C off and wets it. The air flowing over the
car is its own speed against the wind. The synth's thermal model uses them: the intake air and its density (humid
air holds less oxygen; the combustion pressure follows the density, 1 at 40 C in the intake), the radiator and the
intercooler (more cooling in the rain), the exhaust line (the spray from the wheels in the rain).

A bang at the tip, or past the last muffler and catalytic converter, comes out as a flame: the audio thread counts
them per voice, `AudioPush` hands them to the game thread, which plays the game's muzzle flash (`gunflash`) at the
exhaust, as `Fx_c::TriggerGunshot` does without an entity, where the game's own exhaust smoke comes out
(`CVehicle::AddExhaustParticles` 0x6DE240: the model's exhaust dummy as it is, mirrored for a double exhaust, handling
flag 0x2000), not where the sound is placed (`exhaustAt` moves only the sound).

## Telemetry (`src/telemetry.cpp`)

With `Telemetry=1` a panel over the HUD shows what the engine simulates for the player's car. The audio thread owns
the synth, so the values cross threads without a lock: every 20 ms, after rendering a block of the car whose frame
asks for it, the audio thread copies `EngineSynth::telemetry()` (revs, throttle, load, manifold pressure, limiter, fuel
cut and ignition retard, the last charge's lambda, misfires and pops, unburnt fuel and flames in the line, the thermal
model's temperatures, the turbo's shaft speed, boost, wastegate, relief valve and surge flow) into a snapshot guarded
by a sequence counter. The game thread reads it in `CHud::Draw` (call at 0x53E4FF, chained if another mod hooked it)
and gives up on a torn read rather than wait; a snapshot older than 0.5 s or of another car is not drawn. The
gearbox's values (gear, speed, torque, lock-up) come from the game thread itself. The exhaust temperatures shown
are what a gauge reads, not the gas at the valve (which changes within a few cycles): an EGT probe at the turbine
inlet or the manifold's collector, a 6 mm sheathed thermocouple whose time constant grows as the flow falls
(1.5 s at full flow, up to 10 s at idle), and the metal of the manifold, the turbine housing, the mid pipe and the
catalytic converter. The text is the game's own font
(`CFont`), on a `CSprite2d::DrawRect` panel.

## Renewed120 compatibility

The gear choice runs in the physics step, with the step's own time (`CTimer::ms_fTimeStep`). The revs, the shift
timing and the sound run on the audio thread, interpolating the physics frames one step behind. Nothing depends on
the frame rate.

## Game addresses (gta_sa.exe 1.0 US)

| What | Address |
|---|---|
| `cTransmission::CalculateDriveAcceleration`, called by `CAutomobile::ProcessControl` and `CBike::ProcessControl` | 0x6D05E0, calls at 0x6B27F4 (cars) and 0x6BA63D (bikes, same arguments, the two wheel-speed pointers are null) |
| `cTransmission::InitGearRatios` (speed bands: up at 66.7 %, down at 42 %) | 0x6D0460 |
| `CAESound::CalculateVolume`, called by `CAESoundManager::Service` | 0x4EFA10, call at 0x4F041A |
| `CVehicle::GetReplacementUpgrade(slot)` (exhausts: slot 19) / `CVehicle::GetUpgrade(slot)` | 0x6D3A50 / 0x6D3650 |
| `CModelInfo::ms_modelInfoPtrs` | 0xA9B0C8, read from the instruction at 0x403DA4: a limit adjuster may move it |
| `CPools::ms_pVehiclePool` (its size is read each time) | 0xB74494 |
| Once per game tick, inside `CGame::Process` | call at 0x53BFC7 (to 0x46A000) |
| `CGame::ShutDownForRestart` (new game, loading a save) | 0x53C550, calls at 0x748E04, 0x748E3E, 0x53C758 |
| `gVehicleAudioSettings` (0x24 bytes per model from 400; +2 engine bank) | 0x860AF0 |
| `CVehicle`: audio entity, handling, driver, gas pedal, brake, gear, flags | +0x138, +0x384, +0x460, +0x49C, +0x4A0, +0x4B4, +0x428 (handbrake bit 0x20) |
| `tHandlingData` → `cTransmission` (gears, count +0x4A, flags +0x4C, top speed +0x58) | +0x2C |
| `CAEVehicleAudioEntity`: 12 engine sounds {index, CAESound*} | +0xE4 |
| `CTimer::ms_fTimeStep` | 0xB7CB5C |
| `CHud::Draw`, called by `Render2dStuff` | 0x58FAE0, call at 0x53E4FF |
| `CWeather`: OldWeatherType, NewWeatherType (int16), InterpolationValue, Rain, Wind (float), WindDir (CVector) | 0xC81320, 0xC8131C, 0xC8130C, 0xC81324, 0xC812F0, 0xC813E0 |
| `CClock`: hours, minutes | 0xB70153, 0xB70152 |
| Effects: `FxManager_c` (g_fxMan) / `Fx_c` (g_fx); `FxRwMatrixCreate`, `FxRwMatrixDestroy`, `CreateFxSystem`; `Fx_c::CreateMatFromVec`; `FxSystem_c::CopyParentMatrix`, `PlayAndKill` | 0xA9AE80 / 0xA9AE00; 0x4A9440, 0x4A9460, 0x4A9BE0; 0x49E950; 0x4AA890, 0x4AA3D0 |
| `CFont`: `PrintString`, `SetScale`, `SetColor`, `SetOrientation`, `SetFontStyle` / `CSprite2d::DrawRect` | 0x71A700, 0x719380, 0x719430, 0x719610, 0x719490 / 0x727B60 |
| `TheCamera` (matrix +0x14; active cam +0x59; cams from +0x174, 0x238 each, mode +0xC) | 0xB6F028 |
| `AEAudioHardware` (SFX volume +0x414, fader +0x418) | 0xB5F8B8 |
| `CVehicleModelInfo` vehicle structure (dummies: 6 exhaust, 7 engine) | +0x5C |
| `CBaseModelInfo` colmodel (bounding box min +0, max +0xC) | +0x14 |

## Changes to the synth

The synth is the simulator's own model, kept as close to the original as possible. RenewedEngine adds only:

- `acoustics.tunedLine` / `tunedTips`: a tuning line fitted after the level calibration (see above);
- `soundTone.turbo`: a gain on the turbo whistle (big slow diesels need well under 1);
- the turbo (`turbo.cpp`, `turboSpec`): a simulated turbo replaces the whistle drawn from the spool curve (see "The
  turbo" above); the gearbox's push still uses its own simple spool;
- the diesel idle: the combustion of a diesel stays strong at idle (pressure `mp × (2.6 + 2.0 × fuel)` instead of
  `1.6 + 2.6 × fuel`, which left a weak pulse under a layer of hiss), the clatter is lower and a little longer
  (bands at 1150 and 2400 Hz instead of 1700 and 3600, 2.2 ms decay) and the tappet tick is quieter. Its gain is
  `soundTone.knock` (1 by default);
- `acoustics.blower {ratio, lobes, gain}`: a Roots supercharger. Its whine is a tone at crank speed × ratio × lobes
  with two harmonics, plus the rush of the air (band noise at 2.6 kHz), louder with the revs² and the throttle;
- `engineType: "2-stroke"`: one firing per turn (the cycle is 360 degrees), no valve tick, and at light load a
  random miss on about every other turn ("four-stroking");
- `acoustics.fireAt`: the firing events come at the given angles instead of evenly spaced (a V-twin's 315 / 405
  degrees, a "big bang" V4).
