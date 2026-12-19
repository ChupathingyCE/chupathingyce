# Elite (character "elite", 01b Cairo Station, Normal) - spec round 1

Read `ai-model.md` first. Evidence keys: `evidence.md`. Elite Major / Spec-Ops / Spec-Ops commander were only seen idle
(03b start, 08b start); everything below is the minor "elite" of 01b.

## Vitality and shield
- E-V1 Body 30, shield 70 (Normal; max fields read 30 / 70; 6-point rounds take 0.0857 of the shield each). (E-6)
- E-V2 Shield recharge: once recharging, the shield rises at a constant 1/180 of full per tick (full in 180 ticks =
  6.0 s; 0.0056/tick in 30 of 30 recharges). The delay before recharge starts after damage is **not measured** (our
  test reset shields by hand; gap). (E-5)
- E-V3 Damage spills from shield to body with nothing lost: a 15-point round on 10 points of shield takes 10 from the
  shield and 5 from the body (7 cases; also 4+11, 3+12, 7+8, 9+6; BR 1+5, 3.5+2.5). (E-6)
- E-V4 An Elite's body reads -0.1667 (fraction) at death (n=20); i.e. -5 points; inferred clamp like the grunt's.

## Movement (measured)
- Moving speed median 2.0-2.1 wu/s, 90th percentile 2.53, top 2.6-2.9 wu/s (n=6059 fight ticks). Faster than grunts
  (1.76) and marines (2.06). (E-1)
- Fight approach +0.5..+1.06 wu/s toward the target; median distance to target in fight 4.5-6.8 wu (closer than grunts'
  7.5-9.2). (E-1)

## Rules
- E-R1 **Shield gone -> self-preservation/cover.** Elites entered self-preservation/cover only with the shield at 0
  (7 of 7 entries, body 0.23-0.8 at entry). In cover they back away (-0.4 wu/s relative to the target) and break line of
  sight (status 9 -> 6 or 4 in 35 of 106 cover ticks). (E-4, E-5)
- E-R2 **Pause with a drained shield.** From fight they drop into engage/wait (5) for a few ticks; 13 of 14 sampled
  entries had shield below 0.6 (4 at 0). Inferred: a "hold fire / reconsider" step that comes before cover. (E-1)
- E-R3 **Search.** Told about a target (status 4), an Elite goes engage/search/investigate and walks to the reported
  position at full speed (2.1 wu/s median); 14 of 15 fight starts after search happened when it saw the target (status
  8/9). (E-1)
- E-R4 **Firing - plasma rifle (AI).** Bursts of 6 rounds most often (49 of 136; 7: 33, 5: 15, 3: 11), 4-5 ticks
  between rounds (594 of 607), pause median 26 ticks (p25 23, p75 68, p90 99). In the 4 natural fights (marines as
  targets) pauses were longer: median 85. (E-1, E-5)
- E-R5 **Firing - plasma pistol (AI Elite).** Bursts 1-4 (3 most common), 6-8 ticks between rounds, pause median 38
  (p10 27, p90 75). (E-1)
- E-R6 **Accuracy (plasma rifle).** At Johnson's turret and marines 5-10 wu away: 227 of 453 bolts hit a unit (50 %),
  118 hit scenery in between (26 %). (E-5)
- E-R7 **Leader death (Elite as leader).** Grunts of the same wave did not flee (see ai-grunt.md G-R3). A second Elite
  near a dying Elite (0.5-1.9 wu) did not change behaviour in 4 of 5 cases; in 1 case it went search -> fight -> cover
  within 118 ticks (its shield was gone). (E-1, E-5)
- E-R8 Elites hop/jump a lot in this arena ("airborne" anim 16-67 ticks per fight) - level geometry (steps), not a
  dodge behaviour (no evade/dive animation seen for Elites). Grenades, melee, berserk, charge: **not seen** (gap).

## Gaps
Grenades, melee, charge/berserk (often tied to shield-break / ally death in Halo 2), dodging, Elite rank differences
(Major/Ultra/Spec-Ops), Legendary.

# Round 2 (03a test range, Normal; evidence E-20..E-30)

## Vitality per rank
| Character | Body / shield, Normal | Legendary (tag) | Shield recharge delay / time (tag, inferred names) | Seen in |
|---|---|---|---|---|
| elite (minor) | 30 / 70 (measured) | 45 / 105 | 15 s / 6 s | 01b, 03a |
| elite_major | 45 / 105 (body measured in 03a; shield runtime 105 in 03b/08b) | 60 / 150 | 10 s / 4 s | 03a, 03b, 08b |
| elite_ultra | (tag 90 / 200) | 120 / 300 | 5 s / 2 s | 03a on Legendary (one placement) |
- E-V2b The minor Elite's measured refill rate 1/180 per tick (6 s, round 1) matches the tag's 6 s; the delay before
  refill is longer than 155 ticks after damage (Q8, natural fights; no rise seen). The tag value 15 s (450 ticks) is
  the best estimate; not measured (gap). Measured on the MP Elite body (elite_mp dummy, Coagulation, MP rules):
  151 ticks delay, 1/60 per tick (see combat-damage.md D-18) - a different (player-style) vitality.
- Rank upgrade is random per placement (03a squads gave elite or elite_major for the same slot; Legendary gave
  elite_ultra) (E-21, E-24).

## Rules
- E-R9 **An Elite in a squad with Grunts is their leader**: its death makes the squad's Grunts roll their flee chance
  (ai-grunt.md G-F1). An Elite of another squad is not (01b). (measured)
- E-R10 **Elites do not wait in cover for the shield** (answers Q8): all 4 cover exits at shield 0.000, 9-41 ticks after
  the last damage; cover bouts 6-88 ticks. (measured, small sample)
- E-R11 Damage to the player from an Elite's plasma rifle on Normal: 10.5 shield points per bolt = 10 x 0.7 (Normal
  enemy factor) x 1.5 (plasma on shields). Measured 40+ hits per run (spec2-frag-e1). (measured)
- E-R12 Status-3 Elites placed 20-25 wu from a standing player: one saw him at 19.9 wu after 111 ticks (e25); none at
  29-35 wu in 850-1 000 ticks; a battle-rifle burst within ~22 wu makes them search (status 4) (ai-perception.md).
- Grenades, melee, berserk/charge by Elites: **not seen** in round 2 either (natural threat fights E-30: see the result
  line in ai-jackal-brute.md / answers if any appeared). Tags: Elites carry 1-2 plasma grenades (census), grenade
  chance 0.25 (generic), range 2-15 wu, minimum 1 enemy within 4 wu of the target point; charge block: melee range
  1.15 wu, melee chance 0.5 (normal set), 0.25 (timid), 0.75 (aggressive). No berserk parameter found in the tags.
