# Engines

RenewedEngine uses **GTA-style engines**: each one is made for the cars of the game that share it. Real engines are
only references for how an engine *of that layout and era* behaves: firing order, header layout, cams, turbo, rev
range. No real engine is copied with its name and numbers.

Cars that have the same engine in this list sound the same with the same exhaust. Their stock exhaust line and their
tuning parts make the difference.

## Where the numbers come from

Each engine starts from the **game's own data** for its cars:

- `handling.cfg`: mass, acceleration, top speed, number of gears, drive (F, R, 4) and engine type (P petrol,
  D diesel, E electric);
- the vanilla **engine sound bank** of each car (`gVehicleAudioSettings`, 0x860AF0 in the exe). Rockstar gave the
  same bank to cars they meant to sound alike, and that grouping is the starting point of the list below;
- the car's look and class (muscle car, 70s land yacht, rally sedan, supercar, truck...).

Then the shape of the engine is estimated from a **real-world class of engine**, such as a "pushrod cross-plane V8 of
the 70s" or a "2.0 L turbo flat-four rally engine". That gives the cylinder count, bore and stroke, firing order, header
layout, cam timing, rev range and a plausible torque curve. The engine's real power does not matter in game, because
the gearbox scales the push so the game's performance stays the same. The torque curve only shapes how the revs
climb and where the shifts happen.

Each entry of `data/engines.json` has a `basis` line that says what it was estimated from.

## The list

Status: **done** = in `data/engines.json`, the cars use it; **planned** = the cars keep the game's sound for now.

| Engine id | Layout | Estimated shape | Vanilla bank | Cars | Status |
|---|---|---|---|---|---|
| `i4-rally-turbo` | flat-4, turbo | 2.0 L, unequal-length headers (rumble), 7500 rpm, ~345 Nm from 4000 rpm | 87 | sultan | **done** |
| `i4-compact` | inline-4 | 1.6 L economy, 6500 rpm, soft cams, small single pipe | 8, 142 | bravura, previon, cadrona, primo, rumpo | **done** |
| `i4-sport` | inline-4 | 2.0 L high-revving, 4-2-1 headers, 8000 rpm, variable cam | 93, 8, 87 | blistac, club, flash, stratum | **done** |
| `i4-turbo-sport` | inline-4, turbo | 2.0 L turbo, 7000 rpm, 4-1 manifold | 8 | uranus | **done** |
| `rotary-turbo` | twin-rotor, twin turbo | 1.3 L rotary, 8000 rpm, the rotary's buzz and choppy idle, crackles on a lift | 8 | zr350 | **done** |
| `i6-turbo-sport` | inline-6, twin turbo | 2.6-3.0 L, 3-1 x2 manifold, 7500 rpm | 8, 93 | elegy, jester | **done** |
| `v6-turbo-sport` | V6, twin turbo | 3.0 L, 7000 rpm | 8, 38 | euros, alpha | **done** |
| `i6-classic` | inline-6 | 4.0 L long-stroke, 4500 rpm, single pipe | 26, 95 | cabbie, manana, peren | **done** |
| `i6-sedan` | inline-6 | 2.8 L smooth European six, 6500 rpm | 87 | sentinel, admiral, emperor | **done** |
| `v6-sedan` | V6 | 3.3 L pushrod, 5500 rpm, quiet | 26, 8 | fortune, intruder, sunrise, vincent, willard, merit, nebula, solair | **done** |
| `v8-sedan` | V8 | 4.6 L overhead-cam cross-plane, injection, 5800 rpm, cat + dual exhaust | 87 | copcarla, copcarsf, copcarvg, premier, taxi | **done** |
| `v8-classic` | V8 | 6.6 L big-block, soft cam, carburettor, log manifolds, 4600 rpm, single exhaust | 17, 35, 93, 95, 87 | glendale, glenshit, oceanic, tornado, hermes, remingtn, broadway, esperant, majestic, tahoma, greenwoo, regina, romero, virgo, washing, elegant, stretch | **done** |
| `v8-muscle` | V8 | 7.0 L big-block, long cam (lumpy idle), four-barrel, headers, 6200 rpm, dual exhaust | 46, 76, 95 | voodoo, stallion, sabre, buccanee, blade, clover, savanna, tampa, hustler, slamvan | **done** |
| `v8-blown` | V8, supercharger | big-block with blower whine, open headers | 71, 76 | bloodra | **done** |
| `v8-monster` | V8, supercharger, methanol | 9.0 L blown big-block, eight zoomies, ignition-cut limiter | 71 | monster, monstera, monsterb | **to check in game** |
| `v8-hotrod-blown` | V8, supercharger | blown Hemi, eight zoomie pipes | 71 | hotknife | **done** |
| `v8-sport` | V8 | 5.0-6.0 L modern, 6800 rpm | 38, 101, 93 | buffalo, phoenix, feltzer | **done** |
| `v8-race` | V8 | oval-racing V8, open pipes, 8000 rpm | 38, 101 | hotring, hotrina, hotrinb | **done** |
| `v8-truck` | V8 | 5.7 L truck V8, 5000 rpm, heavy flywheel | 99, 26, 137 | fbiranch, huntley, patriot, rancher, rnchlure, sandking, yosemite, burrito | **done** |
| `v8-supercar` | V8 flat-plane, twin turbo | 3.0 L, one turbo per bank, 7800 rpm, high-pitched howl | 103 | turismo, supergt | **done** |
| `v6-gt` | V6 60°, mid-engined | 3.5 L race V6, six velocity stacks, long headers, 8000 rpm | 17 | bullet | **done** |
| `v10-sport` | V10 | 8.0 L big-bore pushrod V10, side pipes, 6000 rpm, hoarse bark | 103 | banshee | **done** |
| `v12-supercar` | V12 | 5.7 L, four cams, individual throttles, 7500 rpm, smooth scream | 103, 38 | cheetah, infernus | **done** |
| `v12-luxury` | V12 | 6.0 L, quiet, 6000 rpm | 87, 101 | stafford, windsor | **done** |
| `flat6-sport` | flat-6 | 3.6 L air-cooled, rear-mounted, 7000 rpm, cooling fan whirr | 103 | comet | **done** |
| `flat4-aircooled` | flat-4 | 1.6-2.0 L air-cooled, rattly, small single pipe | 76, 115, 142 | bfinject, bandito, camper | **done** |
| `i4-diesel` | inline-4 diesel | 2.5 L turbodiesel, 4500 rpm, clatter | 8, 95, 26, 89 | mesa, bobcat, sadler, sadlshit, picador, walton | **done** |
| `v8-turbodiesel` | V8 diesel | 6.0 L turbodiesel, 3500 rpm | 99, 137 | landstal, copcarru, ambulan | **done** |
| `diesel-van` | inline-5 diesel | 2.8 L van diesel, 4200 rpm | 137, 142, 79 | pony, mule, boxville, boxburg, journey, newsvan, topfun, towtruck, utility, moonbeam, mrwhoop, hotdog | **done** |
| `i6-diesel-truck` | inline-6 diesel | 12 L turbodiesel, 2200 rpm, exhaust brake | 84, 81, 33, 142 | linerun, rdtrain, petro, packer, flatbed, cement, trash, dft30, firetruk, firela, barracks, enforcer, securica, swatvan, fbitruck, dumper, benson, yankee, duneride, bus, coach | **done** |
| `farm-diesel` | inline-3 diesel | 3.0 L slow farm diesel, 2400 rpm, loud tick-over | 89, 69 | tractor, dozer, combine | **done** |
| `v12-diesel-tank` | V12 diesel | tank engine, 2600 rpm | 84 | rhino | **done** |
| `small-petrol` | single / twin | small utility engine | 62, 127, 11 | kart, mower, sweeper, tug | **done** |
| `i4-bike` | inline-4 bike | 600-1000 cc, 12000 rpm | 125, 115, 41 | pcj600, fcr900, bf400, copbike | **done** |
| `2t-race-bike` | 2-stroke | 500 cc racing two-stroke, 12000 rpm | 125 | nrg500 | **done** |
| `vtwin-cruiser` | V-twin | 1.6 L cruiser, potato-potato idle | 140, 41 | freeway, wayfarer | **done** |
| `single-2t-scooter` | single 2-stroke | 50 cc scooter, buzz | 119 | faggio, pizzaboy | **done** |
| `single-4t-dirt` | single 4-stroke | 400 cc dirt bike thump | 48 | sanchez, quad | **done** |
| none | electric / toy | keeps the game's sound | | baggage, caddy, forklift, rcbandit, rctiger, rccam | |

Boats, planes, helicopters and trains are not in the scope of the mod.

## Synth limits to keep in mind

The synth has these manifold layouts: `4-2-1`, `4-1`, `4-1-turbo`, `3-1x2`, `3-1x2-turbo`, `rotary-turbo`. Each
firing event goes down the primary pipe of its cylinder, and `exhaustBanks` (in firing order) says which bank
collector the pipe joins.

- **Cross-plane V8:** `3-1x2` with 8 cylinders, firing 1-8-4-3-6-5-7-2 and banks `[0, 1, 1, 0, 1, 0, 0, 1]`. Each bank
  gets its pulses at uneven intervals (90°, 180°, 270°), and that unevenness makes the V8 burble. No new layout was
  needed.
- **Flat-plane V8, V10, V12, flat-6:** the same mechanism. A flat-plane V8, a V10, a V12 and a flat-six alternate
  the banks evenly (`[0, 1, 0, 1, ...]`), so each bank gets even pulses: a howl or a scream instead of a burble.
- **Twin turbo:** `3-1x2-turbo` puts one turbo on each bank, with `turboParallel: true`.
- **Air-cooled fan:** `acoustics.fan {ratio, blades}` (its whirr follows the revs) and `soundTone.elecFan: 0`.
- **Supercharger:** `acoustics.blower {ratio, lobes, gain}`, a RenewedEngine addition: a whine locked to the crank
  (ratio × lobes per turn), louder with the revs and the load, and the rush of the air. The torque curve carries the
  boost (a blower has no lag).
- **Two-stroke:** `engineType: "2-stroke"`, a RenewedEngine addition: one firing per turn, no valve tick, and at
  light load it misses every other turn at random ("four-stroking"), the rattle of a two-stroke off the throttle.
- **Uneven firing:** `acoustics.fireAt` (degrees in the cycle, one per cylinder in firing order), a RenewedEngine
  addition: a 45-degree V-twin fires at 0 and 315 degrees, the "potato-potato".
- **Still to write in the synth:** a diesel exhaust brake.

## Done engines in detail

### `i4-rally-turbo` (Sultan)

- Game data: SULTAN handling, 1400 kg, acceleration 28 (among the quickest four-doors), AWD, 5 gears, petrol, top
  speed 169 km/h in game.
- Shape: 2.0 L turbo flat-four (90 x 79 mm), firing 1-3-2-4, unequal-length headers into one turbo (the rumble).
  Redline 7500 rpm, cut at 7600. Boost from 2500 rpm, full at 3900 rpm, 1.0 bar.
- Torque: 345 Nm from 4000 to 4500 rpm, 212 Nm at 7500 rpm.
- Gearbox: 5 speeds, 3.15 / 2.05 / 1.48 / 1.12 / 0.86, final drive 4.11. In game, the final drive is scaled so that
  5th gear reaches the limiter just under the car's top speed.

### `v8-classic` (70s full-size cars)

- Game data: Glendale, Tornado, Broadway, Oceanic, Washington...: 1600-2200 kg, acceleration 16-23, RWD, 4-5 gears,
  top speed 150-180 in the file.
- Shape: 6.6 L big-block pushrod V8 (105 x 95 mm), cross-plane, soft cam (252° / 248°), four-barrel carburettor,
  short cast-iron log manifolds into 1.1 m head pipes, single exhaust with a big round muffler and a long tailpipe.
  Idle 600 rpm, redline 4600 rpm.
- Torque: 500-520 Nm from 2000 to 3000 rpm, nothing left above 4500 rpm.
- Gearbox: 4 speeds, 2.48 / 1.48 / 1.0 / 0.75, final drive 2.93.

### `v8-muscle` (muscle cars, hot rods, the Slamvan)

- Game data: Sabre, Stallion, Buccaneer, Blade, Voodoo...: 1500-1800 kg, acceleration 23-24 (the quickest of the
  American cars), RWD, 4 gears.
- Shape: 7.0 L big-block (107 x 97 mm), cross-plane, long cam (284° / 280°, lumpy idle), four-barrel carburettor,
  0.8 m tube headers, dual exhaust with small turbo-style mufflers. Idle 850 rpm, redline 6200 rpm.
- Torque: 640 Nm at 4000 rpm.
- Gearbox: 4 speeds, 2.52 / 1.88 / 1.46 / 1.0, final drive 3.73.

### `v8-sedan` (police cruisers, Premier, Taxi)

- Game data: the three police cars, Premier, Taxi: 1450-1600 kg, acceleration 19-25, 5 gears, top speed 180-200 in
  the file.
- Shape: 4.6 L overhead-cam V8 (90 x 90 mm), cross-plane, mild cam, fuel injection, cast manifolds, catalytic
  converter, resonator and muffler, twin tips. Idle 650 rpm, redline 5800 rpm.
- Torque: 405 Nm at 3500 rpm.
- Gearbox: 4 speeds, 2.84 / 1.55 / 1.0 / 0.70, final drive 3.27.

## Per car (V8s)

Each car changes its engine's stock line and gearbox in `vehicles.json`. In short:

| Engine | Gearbox | Cars that stand out |
|---|---|---|
| `v8-sedan` | 4-speed torque converter with lock-up in top | police: sporty shifts that hold the gears, shorter final drive, freer muffler; Vegas police: single tip; Taxi and Premier: muffled, calm, the taxi short-shifts and locks up from 3rd |
| `v8-classic` | lazy torque converter without lock-up, 3-speed on the 70s cars; lock-up on the later Greenwood, Washington, Elegant, Stretch | Oceanic, Romero, Stretch: long pipes, big mufflers, darker; Glendale (damaged): holed muffler, raspy, pops, slipping box; Hermes: 50s, softest; lowriders: shorter lines, lumpier idle |
| `v8-muscle` | 4-speed manual, a normal driver | Voodoo, Blade, Savanna, Slamvan, Tampa: lowriders and beaters with a 3-speed torque converter; Hustler: hot rod with very short pipes, 3-speed manual; Clover: worn muffler, raspy |

### `v8-supercar` (Turismo, Super GT)

- Game data: 1400 kg, top speed 230-240 in the file, acceleration 26-30.
- Shape: 3.0 L flat-plane V8 (82 x 71 mm), one turbo per bank (1.1 bar), four cams, 7800 rpm. 530 Nm at 4500 rpm.
- Turismo: AWD, 5-speed manual shifted for you. Super GT: RWD, a 4-speed sport torque converter, softer turbos,
  7200 rpm, a longer and darker line: the grand tourer of the two.

### `v6-gt` (Bullet)

- Game data: 1200 kg (the lightest supercar), top speed 230, acceleration 30, RWD.
- The model: the engine sits behind the seats under a glass cover, a V6 with six open velocity stacks (two rows of
  three). It was a front-sounding V8 at first; the user's screenshot showed the stacks.
- Shape: 3.5 L 60° V6 (94 x 84 mm), even firing (1-4-2-5-3-6), individual throttles, 280° cams, 3-into-1 headers per
  bank (0.75 m), a short racing muffler and four centre tips. 425 Nm at 5800 rpm, 8000 rpm, ignition-cut limiter.
  6-speed manual shifted for you. Its intake is heard on top of the engine, behind the cabin.

### `v10-sport` (Banshee)

- Game data: 1400 kg, acceleration 33 (the strongest of the sports cars), top speed 200, RWD.
- Shape: 8.0 L pushrod V10 (102 x 98 mm), 700 Nm at 3700 rpm, 6000 rpm, two 5-into-1 manifolds into short side pipes.
  5-speed manual shifted for you (a deep 6th overdrive made the low gears far too short against the game's top speed).

### `v12-supercar` (Infernus, Cheetah)

- Game data: 1200-1400 kg, top speed 230-240, acceleration 30.
- Shape: 5.7 L V12 (87 x 80 mm), four cams, individual throttles, two 6-into-1 manifolds. 580 Nm at 5200 rpm, 7500 rpm.
- Infernus: AWD, quick 5-speed manual shifted for you. Cheetah: RWD, milder cams, one throttle, longer primaries,
  7000 rpm, a slower gated shift.
- The most costly engine: about 6.7 % of a core (twelve primaries).

### `flat6-sport` (Comet)

- Game data: 1400 kg, top speed 200, acceleration 30, AWD in the file.
- Shape: 3.6 L air-cooled flat-six (100 x 76 mm), 360 Nm at 5000 rpm, 7000 rpm, a belt-driven cooling fan (11 blades,
  1.6 x engine speed), a big box muffler right behind the engine. Dual-clutch gearbox.

### Everyday engines

| Engine | Shape | Gearbox | Vehicles that stand out |
|---|---|---|---|
| `i4-compact` | 1.6 L two-valve four, cast 4-into-1 log with uneven runners, thin single pipe, 6200 rpm | 3- or 4-speed torque converter | Cadrona: sporty, RWD, freer line, 5-speed manual; Rumpo: minibus, longer line, manual; Primo: bigger 1.8, softer |
| `v6-sedan` | 3.3 L 60° pushrod V6, log manifolds, Y-pipe, single pipe, 5500 rpm | 4-speed torque converter (3-speed on the older ones) | Fortune: hotter cams, twin tips; Solair: long wagon line, slipping 3-speed |
| `i6-classic` | 4.0 L long-stroke overhead-valve six, one log manifold, 4600 rpm | 3-speed torque converter | Manana: small 2.5 L, FWD, 3-speed manual; Cabbie: worn and raspy |
| `i6-sedan` | 2.8 L twin-cam six, two 3-into-1, twin tips, 6800 rpm | 5-speed manual shifted for you | Admiral: softer, FWD, 4-speed automatic; Emperor: calm, RWD, 4-speed automatic |
| `i4-diesel` | 2.5 L turbodiesel four, side exit, 4200 rpm | 5-speed manual | Walton: old, no turbo, 4-speed with a granny first gear; Sadler (damaged): holed muffler, tired turbo |
| `diesel-van` | 2.8 L turbodiesel five, long underfloor pipe, 4200 rpm | 5-speed manual, 4-speed automatic on the box vans | Boxville, Hotdog, Journey: bigger 3.9 L, heavy; Moonbeam, Mr. Whoopee: no turbo |
| `i6-diesel-truck` | 12 L turbodiesel six, 2100 rpm, a heavy flywheel | 8-speed manual on the road tractors, 5-speed automatic on buses, fire trucks and vans | road tractors: vertical stack; rigid trucks and buses: long underfloor pipe (`bus-under`); Dumper: 18 L, huge wheels; Enforcer, FBI truck: smaller 6-7 L |

The turbo whistle of the diesels is turned down (`soundTone.turbo` 0.25-0.3): at full level it covered the engine.

The everyday cars and the taxis are muffled like stock cars: a centre box in the compact, old-six and European-six
lines, bigger mufflers, half the rasp, a quieter intake. The pickups and vans are driven calmly (early shifts, a long
throw), the trucks with slow double-clutched shifts in a narrow band; the city trucks and buses have an automatic
that locks up in top.

### Tuners, sports and specials

| Engine | Shape | Gearbox | Vehicles that stand out |
|---|---|---|---|
| `i4-sport` | 2.0 L twin-cam sixteen-valve four, 4-2-1 headers, variable cam (the voice changes at 5800 rpm), 8000 rpm | 5-speed manual, sporty driver | Blista, Flash: shorter, brighter lines; Club: milder, 7200 rpm; Stratum: AWD wagon, longer line, twin tips. Flash and Stratum take the Wheel Arch Angels parts |
| `i4-turbo-sport` | 2.0 L turbo four, cast 4-into-1 into the turbo, 7000 rpm | 5-speed manual, sporty | Uranus, with its Wheel Arch Angels parts |
| `rotary-turbo` | 1.3 L twin-rotor, sequential twin turbo, 8000 rpm, choppy idle | 5-speed manual, sporty | ZR-350 |
| `i6-turbo-sport` | 2.6 L twin-turbo straight-six, three cylinders per turbo, 7500 rpm | 5-speed manual, sporty | Elegy (RWD), Jester (FWD, brighter, less boost); both take the Wheel Arch Angels parts |
| `v6-turbo-sport` | 3.0 L twin-turbo 60° V6, 7000 rpm | 5-speed manual | Euros: AWD, sporty; Alpha: one big tip, less boost, a calmer driver |
| `v8-sport` | 5.7 L injected small-block, tubular manifolds, X-pipe, 6600 rpm | 5-speed manual | Buffalo: sporty; Phoenix: 70s, the muscle line, a bigger cam; Feltzer: a quiet roadster on a 4-speed automatic with lock-up |
| `v8-truck` | 5.7 L truck small-block, log manifolds, heavy flywheel, 5000 rpm, long single pipe | 4-speed automatic with lock-up | Sandking: desert racer, freer line, a manual driven hard; FBI Rancher: sporty shifts; Yosemite, Burrito: older 3-speed; Huntley: twin tips |
| `v8-blown` | 7.0 L big-block with a Roots blower (whine), big cam, open headers | 4-speed manual, sporty | Bloodring Banger: a beaten muffler line |
| `v8-monster` | 9.0 L methanol big-block (115.6 x 107.9 mm), 14-71 blower under a bug-catcher scoop, constant-flow mechanical injection (a little fuel on the overrun), long cam (308° / 304°), 1300 rpm idle, 7000 rpm ignition-cut limiter; eight zoomies (0.6-0.67 m, 57 mm) pointing up | 2-speed automatic, sporty | Monster: the base; Monster A: longer pipes, more roar; Monster B: shorter, raspier. 5000 kg, 4WD, acceleration 45, top speed 110 in the file |
| `v8-hotrod-blown` | 6.4 L early Hemi (101.6 x 98.4 mm), 6-71 blower, two four-barrels, long cam (292° / 288°), 1000 rpm idle, 6800 rpm limiter; eight zoomies (0.52-0.61 m, 51 mm), four a side behind the front wheels, no collector, no muffler | 4-speed manual, sporty | the Hotknife alone: its pipes are heard from its sides (`exhaustAt`) |
| `v8-race` | 5.9 L oval-track small-block, equal-length headers, side pipes with no muffler, 8500 rpm | 4-speed manual, sporty | the three Hotring racers differ by their pipes; one revs to 8800 |
| `v12-luxury` | 6.0 L two-cam V12, soft timing, two cats and big mufflers per bank, 6000 rpm | 4-speed automatic with lock-up | Stafford: calm; Windsor: a freer line, 6400 rpm |
| `flat4-aircooled` | 1.6-2.0 L air-cooled boxer, heater boxes, belt-driven fan, 4800 rpm | 4-speed manual | BF Injection, Bandito: dune buggies with an open stinger; Camper: stock, calm |
| `v8-turbodiesel` | 6.5 L indirect-injection turbodiesel V8, one turbo, 3400 rpm | 4-speed automatic with lock-up | Ranger: sporty shifts; ambulance: long pipe, RWD |
| `farm-diesel` | 3.0 L direct-injection three, no turbo, heavy flywheel, 2400 rpm, vertical stack | tractor: manual, slow shifts; combine, dozer: automatic | dozer: a turbo |
| `v12-diesel-tank` | 27 L twin-turbo diesel V12, 2600 rpm, armoured grille | automatic, slow | Rhino |
| `small-petrol` | small air-cooled twin, can muffler, 4500 rpm | automatic (centrifugal clutch on the single-speed ones) | kart and mower: a single cylinder and one gear; sweeper, tug: three or four gears |

### Bikes

Bikes go through the same gearbox as the cars, from their own call site (`CBike::ProcessControl`). Their boxes are
sequential: the shifts take 0.12 to 0.2 s.

| Engine | Shape | Gearbox | Vehicles that stand out |
|---|---|---|---|
| `i4-bike` | 600 cc sport four, 4-2-1 header, belly box and side can, 13000 rpm | 5-speed sequential | BF-400: a 400 cc screamer to 14000 rpm; FCR-900: 900 cc, more torque, 11000 rpm; police bike: 1000 cc touring, quieter, calmer shifts |
| `2t-race-bike` | 500 cc two-stroke V4, uneven "big bang" firing, four expansion chambers, 12500 rpm | 5-speed sequential | NRG-500 |
| `single-2t-scooter` | 50 cc two-stroke single, small chamber and can, 8500 rpm | belt CVT (a converter with one ratio: the revs hold near 6000 while it picks up speed) | Faggio; Pizzaboy: a little more muffled |
| `vtwin-cruiser` | 1.6 L 45-degree V-twin, uneven firing (315 / 405 degrees), shotgun pipes, 5500 rpm | 4-speed, slow shifts | Freeway; Wayfarer: tourer, quieter pipes, calmer rider |
| `single-4t-dirt` | 400 cc four-stroke single, long header, spark-arrestor muffler, 10000 rpm | 5-speed sequential | Sanchez; Quad: heavier, 8500 rpm, a calmer driver |

