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
call included. Only cars with full physics go through it, which is mostly a car that has just been hit. So every frame
(from the sound volume hook) the plugin walks the vehicle pool (`CPools::ms_pVehiclePool`, 0xB74494) and looks at every
car with its engine on (`bEngineOn`), somebody at the wheel and not wrecked:

- a car the drive hook saw in the last 3 frames is stepped there, with its driver's real pedal and speed;
- any other car gets its speed from how far it moved along its nose, over the game clock (smoothed over 0.2 s), and
  a pedal guessed from how fast that speed changes (at most 0.7: traffic drives gently): a push to speed up, a
  little to hold a cruise, none to coast, the brake to slow down. Measuring over the game clock matters: with
  several physics steps a frame (Renewed120) the time step is shorter than the time the car moved in.

For a car somebody else drives:

- it is followed when it comes within 1.2 × `[Traffic] Distance` of the camera. It gets its own gearbox, set up like
  the player's from its profile and its handling, and its own sound sources from its model;
- that gearbox only listens: it takes the car's speed and its driver's pedal and brake, and gives the gear, the revs,
  the shifts and the load. The push it returns is thrown away: AI driving stays exactly the game's;
- every 0.2 s the nearest followed cars within the distance get a voice, up to `[Traffic] Cars`. A car that already
  has one counts as 20 % nearer, so two cars at the same distance do not swap back and forth. The game's engine
  sound of a voiced car is muted, and comes back when it loses its voice;
- a car is dropped when it has no driver, when its engine stops, or when it has not been seen for 1 s (deleted);
- the budget: each voice costs about 5 % of a core on the audio thread. Above 55 % the plugin allows one traffic car
  less, below 35 % one more, up to the setting;
- when the player takes a traffic car, its voice goes on with the player's gearbox.

The car the player leaves with its engine running keeps its voice. Once it stands still the game puts its physics to
sleep and stops calling the drive hook, so the same per-frame scan keeps it idling and its game engine sound muted
(otherwise the two sounds would swap every second). It is let go when its engine stops, when it is wrecked, when the
camera is 90 m away, or when the game deletes it.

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
- **The turbo.** `src/synth/turbo.cpp` simulates the turbo instead of drawing a whistle from a curve. The turbine is
  driven by the exhaust's flow and temperature (the spouting speed of its expansion), its back pressure set once at
  load so the boost reaches ~90 % of the target at the engine's spool rpm. The compressor's flow follows a
  Moore-Greitzer characteristic through its duct (Greitzer's equation), so a closed throttle can stall it and surge it
  back and forth; it takes the work its pressure ratio needs. The charge piping is a plenum the engine breathes from at
  its throttle's share. The wastegate's actuator opens with the charge pressure, and the boost asked for follows the
  pedal (cruising, the gate stands open; a diesel's follows the fuel, so off the fuel the turbo winds down). The relief
  valve is a sprung piston between the charge and the manifold that bounces on its seat; the manifold's vacuum holds it
  open on a lift, so it vents what the spinning wheel still pumps, the hiss falling with the wheel (`atmo`: to the air,
  the "pshhh"; `recirc`: back to the inlet, muffled). Its jet leaves through the thin ring under the piston (a bright
  hiss) and the valve's mouth (the body); a jet's noise power grows with about the seventh power of its speed, so the
  first burst is the loud "psh" and the tail darkens and fades as the wheel runs down; the valve snapping open adds
  the "p". With no valve (`none`) the charge surges back through the wheel:
  the duct (filter to charge pipes, ~1.6 m) and the charge piping set the cycle, 10-15 Hz, and the rotor's inertia
  (1.4e-4 kg·m² at a 46 mm inducer: the nickel-alloy turbine wheel weighs far more than the compressor's) how long it
  lasts (~3 s); each reversal's noise is its energy, the wheel's speed squared, so it only fades as the revs fall; the gate's spring keeps it shut on a lift, so the turbine still turns the wheel. Each
  reversal is a soft puff (~8 ms rise, ~30 ms fall) of air hissing back through the wheel over the inlet pipe's
  quarter-wave ring: the "stu-tu-tu", matched on three recordings (period, puff shape, spectrum). Twin turbos share the
  flow; the rotary's sequential second turbo is pre-spun by its exhaust valve and its outlet opens once it has caught
  up. The sound comes from that state: the inlet's whoosh rising with the wheel, an airy whistle from the leak over the
  blade tips (about half the blade passing), the blade-pass tones riding on the flow's turbulence and softened by the
  inlet pipe, the airbox and the bonnet, faint buzz-saw orders when the tips pass the speed of sound, the stall and
  surge noise, the inlet's thumps, the relief valve's jet, and on the exhaust side the turbine whine and the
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
  full-throttle point with the smoothed pedal (a keyboard gives 0 or 1, holding it means "hurry"). There is a
  kickdown, an up-shift when the foot stays off, and down-shifts when braking (earlier for a sporty driver).
- **Each car has its own gearbox** (`transmission` in `vehicles.json`):
  - **torque converter**: the engine meets the wheels through the converter. At a stop it sits just under idle (the
    car creeps). At full throttle it flares to the stall speed, then the wheels catch up and the slip shrinks to a
    few percent. The shifts slide the revs from one gear to the next while the push only sags. The lock-up clutch
    of the 80s-90s automatics couples the engine in the top gears when cruising and opens under heavy throttle.
  - **manual, shifted for you**: lift (the throttle closes), clutch in (the engine is free and loses revs at the rate
    its inertia allows: about 5000 rpm/s for a light four, 600 for a truck), next gear, clutch out (the engine is
    dragged to the new gear's revs). A sporty driver blips the throttle on the way down. A slipping clutch at a
    launch.
  - **dual clutch**: the clutches hand over in about 0.15 s. Going up under power the ignition is cut with the
    throttle open (flat shift). Going down, a blip.
  - a **style** (calm, normal, sporty, truck) sets the shift points and the shift times.
- **Thrust** (only with `VanillaDriving=0`; by default the game's push is left whole and the gearbox only makes the
  sound, as for traffic): game thrust × (torque(rpm) × boost × real ratio) / (the game's per-gear factor), with one scale factor
  per car. That factor is set so a full-throttle run lasts as long as with the game's gearbox, which keeps the
  game's performance.
- **Final drive**: scaled so that top gear reaches the limiter just under the game's top speed (`LimiterAtTopSpeed`).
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
| `CModelInfo::ms_modelInfoPtrs` (the array itself) | 0xA9B0C8 |
| `gVehicleAudioSettings` (0x24 bytes per model from 400; +2 engine bank) | 0x860AF0 |
| `CVehicle`: audio entity, handling, driver, gas pedal, brake, gear, flags | +0x138, +0x384, +0x460, +0x49C, +0x4A0, +0x4B4, +0x428 (handbrake bit 0x20) |
| `tHandlingData` → `cTransmission` (gears, count +0x4A, flags +0x4C, top speed +0x58) | +0x2C |
| `CAEVehicleAudioEntity`: 12 engine sounds {index, CAESound*} | +0xE4 |
| `CTimer::ms_fTimeStep` | 0xB7CB5C |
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
