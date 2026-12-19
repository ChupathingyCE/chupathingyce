# Weapon timings as fired by the AI (spec round 1, Normal)

One event per round/bolt leaving a barrel (E-7). "Interval" = ticks between rounds inside a burst; a burst ends when the
gap exceeds max(2 x usual interval, usual + 3). Damage per round: `combat-damage.md`.

| Weapon (AI user) | Rounds per burst | In-burst interval | Pause between bursts | Rounds counted |
|---|---|---|---|---|
| Plasma rifle (Elite) | median 6 (6: 49, 7: 33, 5: 15, 3: 11 of 136) | 4 or 5 ticks (alternating: 278 x 4, 316 x 5) | median 26 (p10 20, p75 68, p90 99) | 743 |
| Plasma pistol (Grunt, Elite) | median 3 (3: 245, 2: 108, 1: 50, 4: 40 of 450) | 6-8 ticks (7 most common) | median 40 (p10 30, p25 35, p75 46, p90 78) | 1198 |
| Battle rifle (marine) | always 3 (107 of 107) | 2 ticks | median 28 (p10 17, p25 21, p75 48) | 321 |
| SMG (marine) | 2-11 (11 most common) | 2 ticks | median 194 (long) | 127 |
| Magnum (marine_dress) | 1-7 (2 most common) | 8-13 ticks | median 93 | 92 |
| Human turret AP (Johnson) | median 3 (118 of 158) | 5 ticks | median 50 (p25 45, p75 81) | 430 |

Rules:
- W-1 The plasma rifle's alternating 4/5-tick spacing = 6.67 rounds a second (inferred: a fixed rate of 6.67/s rounded
  to whole ticks). The battle rifle's burst is always 3 rounds 2 ticks apart, also for the AI.
- W-2 Pauses differ by situation: Elite plasma-rifle pauses were median 85 in natural fights against marines and 26 when
  shooting at the player/Johnson's turret from close range (inferred: pause depends on target/distance; not separated yet).
- W-3 Plasma weapons never reloaded; the BR reload hook fired 8-15 times per fight for marines (durations not extracted:
  the reload-finish hook did not fire in these traces - gap).
- W-4 Heat, overheat, charged plasma-pistol shots: not seen used by the AI in round 1 (gap).

# Round 2 (evidence E-22, E-23, E-28)

## Player battle rifle (measured, 03a)
- W-5 **Reload: the magazine is refilled 57 ticks after the reload starts** (2 of 2; the reload starts 3-4 ticks after
  the button). A partial reload takes only the missing rounds from the reserve (30/36 + 108 -> 36 + 102). Same 57-58
  as the gameplay rounds' player value.
- W-6 Burst: 3 rounds 2 ticks apart (as AI, W-1); with the trigger pulled every 12 ticks the bursts started 13-14 ticks
  apart (tag fire recovery 0.26 s ~ 8 ticks after the burst's last round - inferred).

## Tag values for the builder (owner's 03a map, field names inferred from public layouts; E-28)
| Weapon | Rate (rounds/s) | Shots per fire | Magazine | Reload | Heat per round | Overheat at / recovers below | Heat loss /s (overheated) | Error angle |
|---|---|---|---|---|---|---|---|---|
| battle_rifle | 15 | 3 | 36 (108 spare, 144 max) | animation-driven (measured 57 ticks) | - | - | - | 0.3-0.6 deg |
| smg | 15 (accel 1 s / decel 0.2 s) | 1 | 60 (180 spare) | 2.0 s | - | - | - | 1-2.75 deg |
| plasma_rifle | 6-9 (accel 0.8 / decel 0.6) | 1 | - | - | 0.15 | 1.0 / 0.1 | 0.8525 (0.35) | 0.25-0.75 deg |
| plasma_pistol | semi-auto (recovery 0.05 s); charge 0.6 s | 1 | - | - | 0.16 (charged shot 1.0) | 1.0 / 0.1 | 0.6 (0.45) | - |
- W-7 The AI plasma rifle's 6.67 rounds/s (W-1) sits inside the tag's 6-9 range (the rate ramps with the trigger held:
  inferred). Plasma heat by the AI or the player: not measured (no overheat seen; gap).
- AI firing-pattern tags (two sets, read as Normal | Legendary - inferred): plasma rifle burst 0.75-1.1 s | 0.75-0.9 s,
  separation 0.5-1 s | 0.5-0.7 s, rate 6 | 9; plasma pistol burst 0.4-0.7 | 0.4-0.8 s, separation 1-1.5 | 0.5-0.75 s;
  BR separation 0.6-0.8 | 0.2-0.3 s; SMG burst 0.5-0.7 s, separation 1.75-2.25 | 0.3-0.6 s; max error 10 deg | 5 deg.
  These are close to round 1's measured Normal cadences (PR pause median 26 ticks = 0.87 s; PP 40 = 1.33 s; BR 28 = 0.93 s).
