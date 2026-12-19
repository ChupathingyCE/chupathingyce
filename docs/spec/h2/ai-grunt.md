# Grunt (character "grunt", 01b Cairo Station, Normal) - spec round 1

Read `ai-model.md` first (status scale, behaviour names). Evidence keys: `evidence.md`.

## Vitality
- G-V1 Body 25, no shield (measured: hit by 6-point rounds goes 1.0 -> 0.76 -> 0.52 ...; max body field 25). (E-6)
- G-V2 A grunt's body reads -0.2 (fraction) on the death tick in every death (n=40+); inferred: the killing hit is
  applied, then the value is clamped/marked at -0.2 for dead grunts (overkill amount is not kept). (E-6)

## Movement (measured, frames on flat floor, not airborne)
- Moving speed: median 1.0-1.2 wu/s, 90th percentile 1.76-1.88 wu/s, top 2.15-2.3 wu/s (n=13 482 fight ticks). Higher
  single-tick values (6 wu/s) are knock-backs. (E-1)
- In fight they close distance: approach rate +0.85..+1.06 wu/s toward the target on average (median distance to target
  7.5-9.2 wu). (E-1)

## Behaviour use (approximate share of actor-ticks, 6 natural fights + 7 controlled)
| Stack | Share | What it looks like |
|---|---|---|
| idle (104/5) | ~20 % | walking out of the boarding craft, status 3 |
| engage/fight (14/15) | ~60 % | walk toward the target, fire plasma pistol in bursts |
| engage/search/investigate (14/34/35) | ~15 % | status 4: walk toward where the target was, turning |
| engage/search/look (14/34/36) | ~1 % | stop and turn left/right |
| engage/presearch/investigate (14/27/35) | ~1 % | status 6, short |
| engage/wait (14/5) | ~1 % | 2-40 ticks pauses |
| self-preservation/cover (42/43) | ~2 % (more when hurt) | after being hit at status 9 |

## Rules
- G-R1 **First reaction.** A grunt that sees a target itself goes idle -> fight; one told by a squad mate goes idle ->
  search/investigate (moves toward the reported position) and switches to fight on first sight (8 of 8 later fight
  entries came from search at status 8/9). (E-1)
- G-R2 **Take cover when hurt.** From fight, a grunt switches to self-preservation/cover after being hit while at status
  9: 13 of 14 sampled entries were from fight at status 9, the hit 3-18 ticks before. Body at entry was 0.4-1.0 (no
  threshold seen). It stays 8-140 ticks, then null (1 tick) -> emerge (1 tick) -> fight or search. (E-1, E-5)
- G-R3 **Leader death does not make 01b grunts flee (Normal).** 23 observed Elite deaths with live grunts of the same wave
  nearby (0.4-12 wu): no flee/cower behaviour ever started; grunts kept fighting or, if in cover, emerged within 8-12
  ticks and went back to fight (2 of 3 protected-grunt runs) . (E-1, E-5) - **inferred**: the flee trigger in Halo 2
  needs more than one leader death (e.g. a squad/morale condition or a character setting these 01b grunts lack). Gap G-g1.
- G-R4 **Firing (plasma pistol, AI).** Bursts of 3 rounds most often (41 of 62 bursts; 1: 11, 2: 10), 7-8 ticks between
  rounds in a burst (92 of 101), pause between bursts median 45 ticks (p10 27, p90 65). (E-1, holder-matched traces)
  All AI plasma-pistol data (grunts + elites, 450 bursts): 3 rounds median, mean 2.7; pause median 40, p25 35, p75 46.
- G-R5 **Accuracy.** Against a standing player at ~8.5 wu, 58 of 140 bolts hit (41 %), one fight (E-4). Against
  Johnson's stationary turret and marines at 5-10 wu: ~25 % of plasma-pistol bolts hit a unit, ~24 % hit scenery
  (E-5). Distance dependence not measured (gap G-g2).
- G-R6 **No fire at a non-threatening target ... mostly.** Against the passive unarmed player, 2 of 3 grunts fired
  (68-70 actor-ticks with the trigger flag), the third and the Elite never fired in 75 s while at status 8 (E-4).
  Inferred: an actor needs a clear firing position as well as clear_los; not a rule yet.
- G-R7 Grenades, melee, dodge, berserk, flee: **never seen** in 14 fights (G-g3). Grunt "smash" animations (obstacle
  smash) appear when a grunt pushes through a chair (damage effect `grunt_obstacle_smash`, 6 events). (E-5)

## Gaps
- G-g1 flee triggers; G-g2 accuracy vs distance and difficulty; G-g3 grenades (no AI grenade request or grenade projectile from any AI in 01b; the actor's grenade field read 0 throughout, meaning unverified: check on 03a/05a); Legendary not run.

# Round 2 (03a Outskirts test range, Normal; evidence E-21..E-24, E-28)

Setup: squads placed by the game's own ai_place in 03a (Grunts, grunt_major, grunt_ultra with an Elite in the **same
squad**), level scripts frozen, the armed player 10-12 wu away with a clear line; the experiment weakens the squad's
Elite (body 0.02, shield 0) and the player kills it with the battle rifle. Runs `spec2-kill-e11c`, `spec2-kill2-*`.

## Vitality per rank (measured: runtime max fields, 03a; tag values E-28)
| Character | Body (Normal) | Body (Legendary, tag) | Shield |
|---|---|---|---|
| grunt | 25 | 40 | 0 |
| grunt_major | 50 | 75 | 0 |
| grunt_ultra | (seen, not measured) | | 0 |
Grunts carry a plasma pistol and 1-2 plasma grenades (random per actor: 1 or 2 seen in 03a placements, E-24).
Rank upgrades are random per placement: the same 03a squad gave grunt / grunt_major / grunt_ultra in different runs
(the globals' "major upgrade" chance on Normal reads 0.1 / 0.3 depending on the squad's setting, E-28 - inferred).

## G-F1 Flee when the squad's leader dies (measured; answers Q1)
- **Trigger: the death of the Elite in the Grunt's own squad.** On the tick after the Elite's death (+1 tick in all 4
  kills) the squad's Grunts switch to the root's **flee composite (56)**:
  - plain grunt: **8 of 8** fled (e11c 2, kill2-e11a 2, e12a 2, e14a 2);
  - grunt_major: **3 of 6** (e11c 1/1, kill2-e11a 1/1, e12a 0/2, e14a 1/2);
  - grunt_ultra: 0 of 1.
  This matches the characters' "leader dead retreat chance" in the tags: grunt 1.0, grunt_major 0.5 (E-28). So: each
  Grunt rolls its own character's chance once, at the leader's death.
- **Distance does not matter within the squad:** fleeing Grunts were 0.4-3.9 wu from the Elite when it died.
- **Not a trigger:** an Elite of *another* squad. In 01b every boarding wave puts its Elite and its Grunts in different
  squads, and 23 Elite deaths gave no flee (round 1 G-R3: that was the squad rule, not "never on Normal").
- **Peer deaths** (another Grunt of the squad dying): tag chances grunt 0.25 (peer) / 0.5 (second peer), grunt_major
  0 / 0.25. Measured in round 2: see G-F5 (runs `spec2-kill2-g*`).
- **Other flee entries seen (measured, few):** a grunt entered flee 15-33 ticks after being hit (body 0.52, e11c), and
  two entered it with no death and no damage while the player was 2.2 wu away (perc-e12b) or after a dive (e14a):
  danger / proximity triggers (tags: danger threshold 9.5, proximity threshold 1.25 wu, scary-target threshold 14 -
  inferred, not separated).

## G-F2 What flee looks like (measured)
- Two sub-behaviours under 56: **56/58 "run away"** when the Grunt sees the threat (status 8/9) and **56/59 "cower"**
  (59/2, and 59/71 for ~29 ticks at a time) when it does not (status 4). A Grunt moves between them as its status changes.
- **No firing while fleeing** (0 trigger ticks in 1 900 flee ticks).
- **One grenade on the way out:** in 3 of 4 leader kills one Grunt threw a plasma grenade on the very tick of the
  leader's death (the decision hook fires with the flee switch; tag "retreat grenade chance" 1.0 for grunts). Throw
  animation `throw_grenade` inside the flee.
- Movement: 0.3-9.2 wu over the flee, mostly away from the player (10.6 -> 15.6, 10.1 -> 13.3) but cowering Grunts may
  stay put; jumps/landings (`airborne`, `land_hard`) when the path drops a level.
- **Duration 81-596 ticks** (median ~380; n = 11). It ends through the 70/2 step (1 tick) into search (14/34/35, status 4)
  and then fight again when the target is seen (as G-R2's cover exit). A short root leaf 128 (8-40 ticks) was seen once
  after flee (inferred: "recover / regroup").

## G-F3 Grenade throws by Grunts (measured, 7 throws in round 2)
- Thrown from fight (14/15) at status 8 with the player 4.5-8.2 wu away (4 throws), and at the leader's death (3, see
  G-F2). The tags give the grunt's grenade block: plasma grenade, minimum 1 enemy, range 2-15 wu, chance 0.35, throw
  delay 6 s; seen gap between one Grunt's two throws 100 ticks (one case). Within 15 wu only (no throw seen beyond 9.7).

## G-F4 Dodge (measured once)
- A grunt_major in fight dived (root leaf 45, `dive_left` animation, 24 ticks) after the player's shots, then fled.
  Tag evasion chance 0.5 (danger threshold 4, delay 4 s). Gap: frequency.

## G-F5 Peer death (Grunt killed first) (measured, 3 runs)
- kill2-g11a: a grunt killed -> both other plain grunts of the squad entered flee (56/59, cower) on the next tick
  (207 and 326 ticks); the two grunt_majors did not.
- kill2-gm11a: a grunt_major killed -> nobody fled. kill2-g12a: a grunt killed 650 ticks into the fight -> nobody fled.
- Tags: peer dead retreat chance grunt 0.25 | 0.5 | 0 (the three behaviour sets), second peer dead 0.5 | 1 | 0.25,
  grunt_major 0 / 0.25. Inferred rule: each surviving Grunt rolls its peer chance once per squad-mate death.
  The sample is too small to confirm the numbers.
- Legendary (kill2-e11L, difficulty switched before placement): the same squad came out as elite_ultra, grunt_majors
  and grunt_ultras - more upgrades (globals' major-upgrade chance rises with difficulty).
