# Combat damage rules (spec round 1, Normal)

Evidence keys: `evidence.md` (E-6 = damage table over 14 traces; each row pairs one damage event with the target's
shield/body change in the same tick, only ticks where exactly one damage event hit that target).

## 1. Points per round (measured)

| Damage source | vs shield | vs unshielded body | Samples |
|---|---|---|---|
| Battle rifle round | 6 | 6 | 123 shield / 31 body (Elite, Grunt, turret) |
| SMG round | 4.75 | 4.75 | 22 / 22 |
| Magnum round | 8 | 8 | 10 / 3 |
| Human turret (AP) round | 15 | 15 | 97 / 273 |
| Plasma pistol bolt (uncharged) | **7.35** | **4.9** | 87 / 34 |
| Plasma rifle bolt | **10.5** | **7.0** | 72 / 8 |

- D-1 **Plasma vs shields x1.5.** Both plasma weapons do 1.5x their body damage to shields (7.35 = 4.9 x 1.5,
  10.5 = 7.0 x 1.5) - measured on the player's shield and on Elite shields alike. Bullets do the same to shield and body.
- D-2 **Vehicles/turrets take plasma at x0.35.** The human turret (vehicle, body 50) took 1.715 per plasma-pistol bolt
  (4.9 x 0.35, 37 hits) and 2.45 per plasma-rifle bolt (7.0 x 0.35, 81 hits); bullets did their full 6 to it. Inferred:
  a material/armour factor of the target, not of the weapon.
- D-3 (**corrected in round 2**, see D-11) The plasma numbers above already include the **Normal "enemy damage" factor
  x0.7** (plasma pistol bolt 7 -> 4.9, plasma rifle bolt 10 -> 7.0): every plasma hit in round 1 came from Covenant AI.
  The same 4.9 / 7.0 hit the player, marines and Elites alike.
- D-4 **Spill-over.** When a round takes more than the remaining shield, the rest goes to the body 1:1 (15-point turret
  rounds: 10+5, 9+6, 7+8, 4+11, 3+12; 6-point BR rounds: 1+5, 3.5+2.5). Nothing is lost or multiplied at the boundary.
- D-5 **Seated-unit protection (inferred).** Johnson seated in the turret took plasma at x0.75 or x0.5625 of body damage
  (see ai-marine.md M-V2). Cause not identified.

## 2. Vitality (measured, Normal)

| Unit | Body | Shield |
|---|---|---|
| Player (Master Chief) | 30 | 70 |
| Elite (minor, 01b) | 30 | 70 |
| Grunt | 25 | 0 |
| Marine / marine_female | 100 | 0 |
| marine_dress | 130 | 0 |
| Human turret (vehicle) | 50 | 0 |
| Johnson (01b, scripted) | 10 000 | 0 |

- D-6 Shield recharge rate: 1/180 of the full shield per tick (Elite, 30 of 30 recharges; the player's was not
  measured because the test kept it full). Recharge delay: not measured.
- D-7 Death marks: Grunts read body -0.2 and Elites -0.1667 (= -5 points) on the death tick, every time; the overkill of
  the killing hit is not stored (inferred clamp). Consequence: killing-hit sizes cannot be read from vitality.

## 3. Headshots (inferred, small samples)
- D-8 A single BR round removed an unshielded Elite with 0.95 body (28.5 points) - at least x4.75 of the 6-point round;
  single magnum rounds (5) and single BR rounds (2) killed full-health Grunts (25 points) - at least x3.1 and x4.2.
  These are consistent with a head-hit multiplier on bullets; the exact multiplier needs a controlled head/body test
  (gap). Plasma bolts never produced a one-shot kill.

## 4. Area damage and melee
- No AI grenade or melee in round 1. The only area damage seen is the scripted 01b door blast (frag-grenade explosion
  effect, 6 area events per run hitting 6 objects each) - see earlier rounds' xemu blast notes for the obstruction rule
  (one straight line, objects block); not re-measured here. Melee and area falloff: gaps.
- Collision damage: units falling ~10.8 wu took 30.25 points per impact (9 events, all on marines).

# Round 2 additions (evidence E-22, E-23, E-27, E-28, E-29)

## 4. Damage numbers: what a round does (answers Q3)
- D-9 **A projectile's damage is its damage effect's upper bound, fixed** (no random roll, not the lower bound): spread
  0 over every bullet/bolt type in 17 traces; the SMG's effect has lower bound 0 and every SMG round did 4.75 (measured;
  table in answers.md Q3). Values: BR 6, SMG 4.75, magnum 8, human turret 15, plasma pistol bolt 7, plasma rifle bolt 10
  (before the factors below).
- D-10 **Material factor of the target** (globals damage-group table, owner's maps; measured where marked):
  plasma (plasma_slow) x1.5 on energy shields (measured), x0.35 on thin metal (turret, measured);
  **explosions (explosion_small: frag, plasma grenade) x0.5 on energy shields** (measured, D-13);
  bullets (bullet_fast/slow) x1.0 on shields and flesh. Full table: evidence E-28.
- D-11 **Difficulty factor of the shooter ("enemy damage")**: Covenant AI's damage x **0.7 on Normal** (plasma pistol
  7 -> 4.9, plasma rifle 10 -> 7.0 on every target, measured). The globals' difficulty table: Easy 0.1 / Normal 0.7 /
  Heroic 1.0 / Legendary 1.5 (tag). **Legendary measured** (difficulty switched before placement, runs
  `spec2-kill2-e11L/e12L`): plasma pistol bolt 15.75 (= 7 x 1.5 x 1.5) on the player's shield (26 hits), plasma rifle
  bolt 22.5 (= 10 x 1.5 x 1.5) (21 hits). Allied AI (marines, Johnson) and the player: x1.0 (BR 6, turret 15, SMG 4.75
  on Covenant; the player's SMG 4.75 on a Coagulation dummy).
- D-11b **Legendary vitality (measured):** grunt_major 75 body, elite_major 60 / 150; the player stays 30 / 70. (tags:
  grunt 40, jackal 60/60, jackal_major 90/90, elite 45/105, brute 250, marine 150).
- Order: base (upper bound) x shooter's difficulty factor x target material factor; spill-over from shield to body (D-4)
  is done on the raw amount, then the body's own material factor applies (D-13).

## 5. Area damage (frag / plasma grenade) - the formula (answers "builds ~10 points off")
- D-12 **Damage at distance d** (measured; d = from the blast point to the nearest point of the target, see below):
  `raw = lower + (upper - lower) * s`, `s = clamp((r_max - d) / (r_max - r_min), 0, 1)`, and **nothing beyond r_max**
  (a hard edge: the damage at r_max is `lower`, not 0).
  - Frag grenade explosion: r_min 0.75, r_max 1.75, lower 50, upper 150 (tags) -> 150 inside 0.75 wu, falling 100 per wu
    to 50 at 1.75 wu, then 0.
  - Plasma grenade explosion: r_min 0.75, r_max 1.5, lower 50, upper 120 (tags) -> 70 per 0.75 wu.
  - The hook's own numbers agree exactly: the area event carries d and s, s = (1.75 - d) / 1.0 for frags
    (d 0.981 -> s 0.769, 1.527 -> 0.223, 1.669 -> 0.081, 0.772 -> 0.978, 0.845 -> 0.905; s = 0 at d 1.919, 2.026, 3.5-4.7).
- D-13 **Then the material factor:** on a full energy shield an explosion counts x0.5 (shield points = raw x 0.5);
  the part of `raw` not used up by the shield (raw - shield_left / 0.5) goes to the body at x1.0. Measured on the
  Coagulation MP dummy (45 body / 70 shield): d 0.772, raw 147.8 -> shield -70 (all), body -7.8 (147.8 - 140);
  d 0.845, raw 140.5, shield 1.2 left -> body -138.2 (killed, overkill kept). Campaign self-frags on the player (no
  vitality rewrite, `spec2-selffrag-a/c`): d 1.405 -> s 0.345 -> raw 84.5 -> shield 1.0 -> 0.3963 (formula 0.396);
  d 1.608 -> s 0.142 -> raw 64.2 -> 0.5417 (formula 0.5414); d 1.669 -> 29.03 points (`spec2-frag-g1`); every blast with
  d >= 1.91 did nothing (12 cases).
- D-14 **Where d is measured:** to the target's nearest surface, not its origin. The round-5 flat-ground table (player
  origin to blast: 1.40 -> 50.64, 1.60 -> 40.72, 1.80 -> 30.78, 1.90 -> 25.80, 1.95 -> 0; plasma 1.00 -> 55.71, 1.36 ->
  39.12, 1.50 -> 32.64, 1.60 -> 28.00, 1.70 -> 0) fits D-12 + x0.5 exactly with d = (origin distance - 0.165 wu): e.g.
  frag at 1.40 -> d 1.235 -> raw 101.5 -> 50.7 on the shield (measured 50.64); frag at 1.90 -> d 1.735 -> 25.8 (25.80);
  plasma at 1.60 -> d 1.435 -> raw 56.0 -> 28.0 (28.00). The last damaging origin distances are 1.90 (frag) and 1.60
  (plasma), the first non-damaging 1.95 / 1.70: the edges r_max + 0.165 = 1.915 / 1.665. This is the "~0.2 wu short /
  ~10 points under" gap of our builds: a falloff measured from the origin to 0 at r_max loses both the 0.165 and the
  50-point floor at the edge.
- D-15 Obstruction: one straight line from the blast to the target that objects block (rounds 4-5, unchanged).

## 6. Melee (measured on the Coagulation dummies, MP rules; E-29)
- D-16 **The player's melee does 20 points per strike** when it lands within **75 deg of the target's facing**
  (measured at 0, 45, 60, 75 deg: 20 each on the Elite-MP shield, 1.0 -> 0.714 -> 0.429; 20 on the Master-Chief-MP
  shield; **20 on the body** with the shield down, and a strike on 10.5 points of shield did 10.5 + 9.5 = 20 - spill-over
  1:1). The weapon's melee effect (strike_melee) has lower bound 20 / upper 60 (tags): the standing strike does the
  lower bound (inferred: more with a lunge; not measured).
- D-17 **At 90 deg or more from the target's facing (side or back), one strike kills**: shield -70 and body -65 (45 +
  20 overkill) at 90, 122 and 180 deg (4 of 4). Cut-off between 75 and 90 deg (measured).
- Campaign melee on AI (Grunt, Jackal, Elite): the strikes at 1.0 wu did not connect (only the attacker's response
  effect fired); round-2 runs at 0.45-0.5 wu: `spec2-melee2-*` if recorded (gap otherwise). Melee by AI: none seen yet.

## 7. Shield recharge (measured)
- D-18 **MP player body (masterchief_mp / elite_mp dummy, Coagulation): recharge starts 151 ticks after the last
  damage and refills at 1/60 of the shield per tick (full in 60 ticks)** (`spec2-coag2-rech`: hits at +13/+15, first rise
  at +166, 0.016667 per tick to full at +174 from 0.864). Same 151 as the gameplay rounds' player value.
- D-19 Campaign Elite: the shield does **not** start rising within 155 ticks of damage (natural fights, Q8); tags read
  15 s delay / 6 s recharge for the minor Elite, 10 / 4 for the Major, 12 / 2 for Jackals (inferred field names). Rate
  measured (round 1, after a write): 1/180 per tick = 6 s for the minor Elite - consistent with the 6 s tag value. Delay
  value: not measured (gap; needs a > 450-tick recording after one hit on a campaign Elite).
- Write tests note: setting a shield by memory write starts recharge at once (no delay): any recharge test must damage.

## 8. Headshots
- D-20 **A battle-rifle round to the head of an unshielded unit kills it outright** (measured once, inferred rule):
  a grunt (75 body, 0 shield) hit 0.45 wu above its origin (head height for a Grunt) lost 81 points from one round: its
  whole 75 plus the round's 6 (body ends at -6 points, i.e. the kill + the round's damage). Round 1's cases agree (one BR
  round removed 28.5 points from an unshielded Elite; single BR/magnum rounds killed full Grunts). The multiplier form
  (x k) does not fit 81 = 75 + 6 as well as "kill + round". Body hits stayed 6. The SMG at an MP dummy's head height
  did 4.75 (no bonus; its damage group is bullet_slow). Shielded heads: no case. Gap: more head cases (Elites, MP
  bodies with a BR).
