# Marines and Sergeant Johnson (allies, 01b Cairo Station, Normal) - spec round 1

Read `ai-model.md` first. Evidence keys: `evidence.md`.

## Vitality
- M-V1 Marines: body 100 (marine, marine_female), 130 (marine_dress); no shield. Johnson (marine_johnson_dress) in 01b:
  body 10 000 (scripted near-invulnerable). (E-6)
- M-V2 Damage to Johnson while seated in the turret was scaled: plasma pistol 4.9 -> 3.68 (x0.75, 120 hits) or 2.76
  (x0.5625, 33 hits); plasma rifle 7.0 -> 5.25 (x0.75) or 3.94 (x0.5625). Plain marines on foot took full damage.
  Inferred: a seat/turret protection factor; which factor applies when is not known (gap). (E-6)
- M-V3 Falling from ~10 wu killed marines (body 100 -> dead, collision damage 30.25 per impact recorded, 9 events). (E-5)

## Movement
- Marines move at 2.06 wu/s (the 90th percentile and the max are both 2.06: one fixed run speed), median 0.4-0.9
  in combat (they hold positions). (E-1)

## Rules
- M-R1 **Default stance with enemies around = self-preservation/cover** (42/43), not fight: 1692 marine-ticks in cover vs 34 in fight over two
  natural fights. They stand behind cover and strafe left/right a little (move_left/right animations), fire about
  10 % of ticks. Fight leaf (14/15) is short and rare for marines (34 ticks in one fight). (E-1)
- M-R2 **Follow.** Without a target, marines alternate idle (104/5) and follow (98/5) (status 3); follow is entered when
  the player is far (not measured how far). (E-1)
- M-R3 **After the enemy is dead** a marine goes from cover/fight straight back to idle (status 9 -> 3 in 18 cases;
  "cheer" animations in idle afterwards: 100 ticks in one fight). (E-1)
- M-R4 **Firing - battle rifle (AI).** Always 3-round bursts (107 of 107), 2 ticks between rounds, pause median 28 ticks
  (p10 17, p25 21, p75 48). (E-1)
- M-R5 **SMG (AI).** Bursts of 2-11 rounds (11 most common, 7 of 15), 2 ticks between rounds; long pauses (median 194).
- M-R6 **Magnum (AI).** Bursts of 1-7 shots (2 most common), 8-13 ticks between shots, pause median 93. (E-1)
- M-R7 **Johnson enters the turret**: vehicle composite -> enter-vehicle leaf for ~79 ticks ("deploy" animation 47
  ticks) -> seated (vehicle/null). In the turret he fires 3-round bursts (118 of 158), 5 ticks between rounds, pause
  median 50 ticks. (E-1, E-5)
- M-R8 **Turret targeting.** Johnson's turret killed every Grunt and Elite in the runs without other marines. A
  first-wave Elite left at body 0.05 with no shield (one hit from death) still lived 342-576 ticks while the turret
  killed 2 Grunts first (3 of 3 runs); later-wave weakened Elites lived 193-361 ticks. Inferred: the ally does not
  prefer the weakest target; nearest/most visible first (target scoring is gap G-3). (E-5)

## Gaps
Follow distance, vehicle driving, grenade throws by marines (none seen), marine flee/cower, ally reaction to the
player's damage (friendly fire).
