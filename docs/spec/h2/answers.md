# Answers to the builder's questions Q1-Q9 (spec round 2)

Questions: `work/h2-build1/impl.md` "Questions for the spec writer". Evidence keys (E-n) are in `evidence.md`;
"measured" = counted in the referee's traces or read from the owner's map files; "inferred" = best reading.

## Q1 Grunt flee: what triggers it?
**Grunts flee when the leader of their own squad dies; the roll is per Grunt, using its character's chance.** It is not
"never on Normal": 01b never shows it because every 01b wave puts its Elite and its Grunts in **different squads**.
Measured in the 03a range, Normal (E-21), squads holding an Elite + Grunts, the player killing the Elite:
- On the tick after the Elite's death the squad's Grunts enter the flee composite (56): plain grunt **8 of 8**,
  grunt_major **3 of 6**, grunt_ultra 0 of 1 (4 kills). Tag chances (leader dead retreat chance): grunt 1.0,
  grunt_major 0.5 - consistent.
- Distance to the dead leader 0.4-3.9 wu (no radius seen inside the squad).
- **Peer death** (a Grunt of the squad killed first): 1 run of 3 gave flee - both plain grunts of the squad fled on the
  next tick (kill2-g11a, 2 of 2); killing a grunt_major (gm11a) or a grunt that died late in a fight (g12a) gave none.
  Tags: peer dead chance grunt 0.25 (0.5 in the "timid" set), second peer dead 0.5 (1.0 timid), grunt_major 0 / 0.25.
  Inferred: same per-Grunt roll on a squad mate's death with these chances (n too small to confirm the values).
- Other triggers seen (few cases, inferred): damage (a Grunt fled 15-33 ticks after being hit, body 0.52) and a close
  player (2.2 wu, no damage). Tags: danger threshold 9.5, proximity 1.25 wu.
- Flee = no firing, run (56/58) when seeing the threat or cower (56/59) when not, 81-596 ticks, often one plasma
  grenade thrown at the moment of the leader's death (3 of 4 kills). Details: ai-grunt.md G-F1..G-F5.
- **Keep the port's leader-dead retreat but make "leader" = the squad's leader** (an Elite in the same squad) and the
  chance per character (grunt 1.0, grunt_major 0.5, grunt_ultra 0 in our sample); do not flee on other squads' Elites.
- Legendary: one placement gave elite_ultra + grunt_majors + grunt_ultras (more rank upgrades); the flee test there did
  not run (no plain "elite" to kill). Gap.

## Q2 Marines in cover (42/43): line of sight, status, distance
Measured over 6 natural 01b catwalk fights (14 356 marine rows in 42/43, 65 in 42/44) (E-1, E-20):
- **Mostly no line of sight.** Status while in cover: 4 (target not seen) 50 %, 9 22 %, 8 14 %, 7 6 %, 6 5 %, 3 3 %.
- **Firing in cover is rare: 5.3 % of cover ticks** (not ~10 % as M-R1 said; M-R1 is corrected). By status: 8 -> 14.7 %,
  9 -> 9.8 %, 3 -> 4.9 %, 7 -> 2.4 %, 4 -> 1.6 %, 6 -> 0.4 %. The 42/44 leaf (marine_female only) fires at status 9 only.
- **Distance:** target distance in cover median 5.9 wu (p25 4.6, p75 7.4); in fight (14/15) median 4.0 wu. Fight bouts
  are short (median 2 ticks, max 27) and fire 35 % of ticks (status 8 in 88 % of fight ticks).
- **Into cover:** from search/investigate at status 4 (32 entries), from fight at 8 (9), from search at 9 (9).
- **Out of cover:** never straight to fight. 40 of 49 complete bouts end in idle because the target died: 5-11 ticks after
  the death if the marine saw it (status 9/8/3), or **exactly 150 ticks** after it if the marine sat at status 4 (about 7
  separate cases: an unseen target is dropped 150 ticks after its death - measured). The rest go cover -> 42/2 (1 tick) ->
  54 -> search (5 bouts) or 42/2 -> wait 14/5 at status 7/9 (3). Fight (14/15) starts from idle on a new sighting (8),
  from search (7) and from wait 14/5 (7).
- Cover bout length (marines, 49 complete): median 165 ticks, p10 91, p90 368, range 68-396 (see Q8).

## Q3 Is each round's damage fixed or random?
**Fixed: the round does the damage effect's upper bound, every time** (measured spread 0 over every weapon and target
type in 17 traces: BR 6.0 x 167, turret 15.0 x 299, SMG 4.75 x 46, magnum 8.0 x 14, plasma pistol 4.9 body / 7.35 shield,
plasma rifle 7.0 / 10.5; the only off values are explained by a shield recharging in the same tick or a dead target).
The damage effect tags (owner's 01b map) hold lower bound / upper bound pair: BR 6 / 6,6; SMG **0** / 4.75,4.75;
magnum 8 / 8,8; turret 15 / 15,15; plasma pistol bolt 4 / 7,7; plasma rifle bolt 6 / 10,10. The SMG (lower bound 0, every
round 4.75) shows it is not the lower bound and not a roll in the range (E-6, E-22).
Then two multipliers apply (measured from the numbers, mechanism inferred):
- **The shooter's difficulty factor: Covenant AI's damage x0.7 on Normal** (plasma pistol 7 -> 4.9, plasma rifle 10 -> 7.0).
  The globals' difficulty table row reads 0.1 / 0.7 / 1.0 / 1.5 for Easy / Normal / Heroic / Legendary. Marines' and
  Johnson's bullets were x1.0 (BR 6, turret 15, SMG 4.75 against Covenant). The player's own rounds: x1.0 (BR 6 on Grunt bodies and Elite
  shields in the round-2 kill runs, E-21; SMG 4.75 on the MP dummy, E-23). This corrects round 1's D-3 ("no difficulty scaling"): the 0.7 was in every plasma
  number already.
- **The target material's factor:** plasma ("plasma_slow" damage group) x1.5 against energy shields and x0.35 against
  hard metal (the turret); bullets x1.0 (globals material table).
A shotgun/needler/sniper at two distances was not measured this round (no such weapon held by the player).

## Q4 Status with no target: 1, 2 or 3
Measured:
- 01b (15 traces): every actor without a target is at **3**, on foot or in Johnson's turret, before contact and after
  combat (a marine whose target died goes 9 or 4 -> 3).
- 03b start: squad 1 (marines on foot) 2, squad 2 (marines in vehicles + Johnson) 1, generic turrets 1, Elite squads 3
  (also those in Ghosts). 08b start: Spec-Ops Elites 2 throughout (E-9).
- **03a, squads placed by the game's own ai_place (round 2, E-24):** most squads appear at 3; e1_cov_inf0_0 and
  e1_cov_inf0_3 (Grunts / Jackals on patrol command scripts) appear at **1**, e1_cov_inf0_1 at **2**. In all 03a squads
  that started at 1 or 2 a squad field (u16 at squad +0x38 in the scenario's squad block) is 0; squads starting at 3 have
  1 there (one exception: the Drone squad e1_cov_inf2_4 has 0 and started at 3 - fliers).
Rule: **the starting status is level data, set per squad when it is placed: 1, 2 or 3 (default 3).** It is not set by
vehicle/seat (Elites in Ghosts start at 3). After a target is lost the actor does not go back to 1: originally-asleep
(1) actors that heard a shot went 1 -> 4 and, not finding anything, **4 -> 2** after 20-110 ticks (E-25); active (3) ones go
4 -> 3. Ours "1 unless it has fought" is wrong for 01b (should be 3 for everything there).
Status-1 actors run the 106 composite (asleep/idle-at-1), status 2/3 run 104 (idle).

## Q5 marine_female body: 50 or 100?
**100 at runtime** (measured: 394 events with max body 100; a 4.9-point bolt took 0.049 of the fraction, a 7.0 bolt 0.07).
The 50 is the marine_female *model's* maximum body vitality; the *character* tag wins: `marine` has a vitality block
(Normal body 100, shield 0; Legendary body 150) and `marine_female` has none of its own and inherits from its parent
character `marine`. The model's value is seen for one instant at creation (03b: 50 then 100 in the same tick) before the
character's is applied. Same for every unit: Grunt model 30 -> character 25, Elite 30/70, elite_major 45/105,
marine_dress 130 (E-20, E-22).

## Q6 What keeps status 9 ("dangerous")?
Measured (E-1, E-20):
- Covenant: when **their target's trigger** went on in the previous tick, the next row is 9 in 84 of 87 cases (Elites)
  and 232 of 245 (Grunts). Without a target shot, 8 -> 9 is rare (23 in 5 624 Elite rows, 42 in 16 878 Grunt rows).
  Damage to the actor itself also coincides (Elites 53 of 107 within 2 ticks) but the target's fire alone suffices.
- Marines/Johnson: the target's own trigger gives 9 only 25 of 59 times; **any enemy's** shot does (64 of 75 within 0-2 ticks).
- 9 -> 8: for Grunts **20 ticks after the target's last trigger** (90 of 199; 25 ticks in 32); Elites 20 (25), 25 (12), 45 (13).
- Round 2 (E-25): an unarmed passive player is never a threat (round 1); an armed player firing **into the air** (no target)
  did not raise anyone already at 8 to 9 in the perception runs (they were at 1/3/4) - only gunfire-heard 4.
Rule (inferred): status 9 is entered on the tick after the target (for allies: any enemy) fires, and falls back to 8
~20 ticks after the last shot that counts. Not every shot refreshes it (spikes at 25/30/45 = 20 + multiples of a 5-tick
weapon interval); most likely only shots toward the actor count (not proven).

## Q7 Which squads share a target ("one wave")?
**None by squad: the target spreads by gunfire.** Measured in the 03a range (E-26: an asleep Jackal pair (squad
e1_cov_inf0_3) next to the player + a second squad placed 4-28 wu away; no shot by the player):
- On the **first shot fired at the target** (here a Jackal's plasma pistol), every Covenant actor within earshot gets
  the target as status 4 **on the next tick**, whatever its squad or squad group: squad e1_cov_inf1_0 (another group,
  8-10 wu from the shooter) at +1 tick after the first round (q7-8-9: sighting +12, first round +28, told +29);
  e1_cov_inf2_0 (another group, ~4 wu) +1 tick (q7-8-11: first round +24, told +25); a member of the *seeing* squad 15 wu
  away was told only at the first shot, 295 ticks after its squad mates saw the player (q7-8-5: first round +294,
  told +295).
- **Without a shot nothing spreads:** squad e1_cov_inf4_1 ~28 wu away stayed asleep (status 1) for the whole 35 s while
  the Jackals saw the player and did not fire (q7-8-23); the seeing actor's own squad mate within ~2 wu only woke 1 -> 3
  (4 ticks) and saw the player by itself 30-40 ticks later.
- Round 1's "the whole wave within 0-12 ticks" = the first shot came 0-12 ticks after the first sighting, and all
  wave members were within earshot (0.3-2.8 wu).
Rule: no squad/wave link; a shot at a target is a noise (P-H1: battle rifle ~22 wu; plasma pistol >= 15 wu) and every
hearer gets that target at status 4 on the next tick. (measured, 5 runs; the plasma-pistol reach not bounded above.)

## Q8 Cover duration; does an Elite wait in cover for its shield?
Measured (E-1, E-5, E-20): complete cover bouts (42/43 incl. the 42/2 step):

| Character | Bouts | Median | p10-p90 | Range |
|---|---|---|---|---|
| Marine | 49 | 165 | 91-368 | 68-396 |
| Grunt | 15 | 140 | 74-295 | 34-383 |
| Elite | 4 | - | - | 6, 8, 8, 88 (3 more ended by death) |

- **Elites do not wait for the shield:** all 4 Elite cover exits had shield 0.000, 9-41 ticks after the last damage.
- **The Elite shield does not start recharging soon after damage:** no Elite shield rose in any natural fight; damage-free
  stretches below full shield lasted up to 155 ticks without a rise. Round 1's 1/180-per-tick rate came from the
  experiment writing the shield to 0 (a write is not damage, so no delay ran). The delay of the campaign Elite is still
  not measured (tag 15 s); the MP body's is 151 ticks: combat-damage.md D-18/D-19 (E-27).

## Q9 Was D-3 (damage to the player) measured with the player invincible?
The player was **not** invincible; the experiment rewrote his body/shield fractions to 1.0 every 3 ticks from outside
(unsynchronised). Per-hit numbers come from the vitality change between consecutive tick rows, so a rewrite between a
hit and the next row hides that hit (no event) but never changes a recorded one (measured: 112 of 158 hits matched in
spec1-duel-r1, 47 of 59 in spec1-solo-r2; every matched value an exact multiple of 7.35 / 10.5). The shield was 1.0 before
150 of 158 hits. So: per-hit shield numbers are valid; **body damage, spill-over, recharge and death of the player were
never measured in round 1.** Round 2 measured shield recharge without any rewrite on the Coagulation MP dummy (151-tick delay, 1/60 per tick,
E-27); the campaign player's recharge is still not measured.
