# Exhaust lines

In a real car the engine makes the pulses, and the exhaust line decides a large part of what you hear: the pipe
diameters and lengths, the catalytic converter, the resonator, the muffler and the tips. RenewedEngine simulates that
line, so **changing the exhaust changes the sound**, as it would in real life.

Each car has a **stock line**. Each exhaust tuning part of the game selects another line. **Every tuning line drops
the catalytic converter and the resonator, and keeps only the final muffler** (any muffler before it becomes a plain
pipe): the unburnt fuel no longer burns in the cat, so the pops and bangs come through, and the car is louder.
Each part then has its own muffler, pipe and tips. The game tells which part is
fitted (`CVehicle::GetReplacementUpgrade`, slot 19), and the sound changes within half a second.

## The game's exhaust parts

From `data/maps/veh_mods/veh_mods.ide` and `data/carmods.dat`:

| Shop | Part models | Cars |
|---|---|---|
| Transfender (generic) | `exh_b_s` (1022), `exh_b_m` (1021), `exh_b_l` (1020), `exh_b_t` (1019), `exh_b_ts` (1018) | about 35 cars: see `carmods.dat` |
| Wheel Arch Angels: Alien / X-Flow | sultan `exh_a_s` / `exh_c_s` (1028 / 1029); elegy `exh_a_l` / `exh_c_l` (1034 / 1037); flash `exh_a_f` / `exh_c_f` (1046 / 1045); stratum `exh_a_st` / `exh_c_st` (1064 / 1059); jester `exh_a_j` / `exh_c_j` (1065 / 1066); uranus `exh_a_u` / `exh_c_u` (1092 / 1089) | |
| Loco Low Co. | broadway `exh_lr_br1` / `br2` (1044 / 1043); blade `exh_lr_bl1` / `bl2` (1104 / 1105); slamvan `exh_lr_slv1` / `slv2` (1113 / 1114); remingtn `exh_lr_rem1` / `rem2` (1126 / 1127); savanna `exh_lr_sv1` / `sv2` (1129 / 1132); tornado `exh_lr_t1` / `t2` (1136 / 1135) | |

## Generic lines (Transfender)

The Transfender parts fit many different cars, so their lines **change the car's stock line** (`"base": "stock"`)
instead of replacing it. A large exhaust on a small four is still a small four with a louder exhaust.

| Part | Line | Effect |
|---|---|---|
| `exh_b_s` | `tf-small`: no cat or resonator, the stock final muffler, slightly bigger tip | louder, more pops |
| `exh_b_m` | `tf-medium`: no cat or resonator, bigger tip | louder, more drone |
| `exh_b_l` | `tf-large`: no cat or resonator, wider pipe, straight-through muffler, large tip | loud, deep, pops |
| `exh_b_t` | `tf-twin`: no cat or resonator, sport muffler, twin tips | louder, raspier |
| `exh_b_ts` | `tf-upswept`: no cat or resonator, short straight-through muffler, twin long tips | loudest of the generic parts |

## Per-car lines

| Car | Stock | Parts | State |
|---|---|---|---|
| Sultan | `sultan-stock`: cat, resonator, muffler, single 90 mm tip | Alien `exh_a_s` → `sultan-alien`: no cat, 76 mm pipe, no resonator, short straight-through muffler, single 120 mm tip (deep, boomy, more pops). X-Flow `exh_c_s` → `sultan-xflow`: no cat, no resonator, short sport muffler, twin 70 mm tips (raspy, higher) | **done**; check by ear in game |
| `v8-classic` cars | `v8-classic-single`: single 57 mm pipe, big round muffler, long tailpipe | Transfender: generic lines. Loco Low (Tornado, Remington, Broadway): see below | **done** |
| `v8-muscle` cars | `v8-muscle-dual`: 70 mm pipe, small turbo-style mufflers, twin tips | Transfender: generic lines. Loco Low (Blade, Savanna, Slamvan): see below | **done** |
| `v8-sedan` cars | `v8-sedan-dual`: cat, resonator, muffler, twin tips | Transfender: generic lines | **done** |
| Supercars | `supercar-twin-turbo`, `gt-quad` (four centre tips), `v10-side` (side pipes), `v12-supercar-stock`, `flat6-rear` | Transfender (Cheetah only): generic lines, `exh_b_ts` is +5 dB | **done** |
| Everyday cars, vans and trucks | `compact-single`, `v6-single`, `i6-classic-single`, `i6-sedan-twin`, `pickup-side`, `van-under`, `truck-stack`, `bus-under` | Transfender: generic lines | **done** |
| Tuners | `sport-compact-stock`, `tuner-turbo-stock`, `rotary-stock`, `i6-turbo-stock`, `v6-turbo-stock` | Wheel Arch Angels (Uranus, Jester, Elegy, Flash, Stratum): Alien → `waa-alien` (no cat, wider pipe, no resonator, one huge tip, pops), X-Flow → `waa-xflow` (no cat, no resonator, short sport muffler, twin tips); both change the car's own stock line. Transfender: generic lines | **done** |
| Sports, trucks and specials | `v8-sport-dual`, `v8-truck-single`, `blown-zoomies` (open headers), `hotrod-zoomies` (eight open pipes, the Hotknife), `race-side` (side pipes, no muffler), `v12-luxury-twin`, `flat4-rear`, `buggy-open`, `diesel-v8-under`, `farm-stack`, `tank-grille`, `small-single` | Transfender: generic lines | **done** |

## Loco Low lines

All six Loco Low cars have two exhaust parts (`exh_lr_<car>1` and `exh_lr_<car>2`). They use two shared lines that
change the car's stock line:

| Part | Line | Effect |
|---|---|---|
| `exh_lr_*1` | `loco-low-1`: no cat or resonator, glasspack instead of the muffler, twin chrome tips | louder, a long hollow burble |
| `exh_lr_*2` | `loco-low-2`: no cat or resonator, 12 % wider pipe, short straight-through muffler, one big tip | loudest, deep, pops |

## How loud a tuning line is

The synth sets its level on the **stock** line (full throttle at 3000, 4500 and 6000 rpm), then fits the tuning
line (`tunedLine` / `tunedTips` in the built profile). A freer line therefore comes out louder by itself, as on a
real car. `gainScale` is only a correction on top of that.

Measured offline (full-throttle run, chase camera, exhaust level):

| Car and line | Level over stock |
|---|---|
| Sultan Alien | +3.6 dB |
| Sultan X-Flow | +1.4 dB |
| Tornado Loco Low 1 | +1.9 dB |
| Tornado Loco Low 2 | +4.3 dB |
| Blade Loco Low 1 | +1.9 dB |
| Blade Loco Low 2 | +5.6 dB |
| Washington `exh_b_l` | +3.9 dB |

## Muffling an everyday car

The stock lines of the compact, the old six and the European six have a centre box before the rear muffler, as on a
real stock car. A bigger muffler does not always make a darker sound in this model: its volume moves the resonances
of the line (more boom, and sometimes more energy at 1.5-3 kHz once the level is set). Each everyday car's muffler
size was therefore picked among a few by measuring the share of the sound above 1.5 kHz, at full throttle and when
cruising (2-4 % and 1.5-3 % now, against 11-18 % before).
