# Perception: hearing, sight, first contact (spec round 2)

Source: the retail game in the referee, 03a (Outskirts) test range, Normal. Squads placed by the game's own ai_place at
their scenario starting points; the level's running scripts frozen (no other encounter starts); the armed player
teleported to fixed ground points at 7-35 wu, standing still, kept at full vitality; at +360 ticks the player fires
one battle-rifle burst straight up (no target). Evidence E-25 (traces `spec2-perc-*`), tag values E-28.
Read `ai-model.md` first (status scale).

## 1. Hearing gunfire (measured)
- P-H1 **A battle-rifle burst is heard to ~22 wu.** Every actor within 21.6 wu of the shooter reacted (20 actors in 9 runs:
  asleep Jackals/Grunts at status 1 and active Elites/Grunts at 3); no actor at 23.1 wu or more reacted (10 actors in 4
  runs: 23.1, 23.2, 25.7, 27.6, 28.2, 29.6-36.8). Line of sight did not matter (most hearers could not see the player).
  Inferred boundary 22-23 wu. (Tags: the generic character's hearing distance fields read 40/80/50/50 - the sound's own
  reach, not the character's, sets the 22 wu; the sound's value was not read.)
- P-H2 **Reaction on the tick after the round leaves the barrel** (status 4 one tick after the first round in every
  case; the 3-5 ticks counted from the button press include the 2-3 tick input delay before the first round).
- P-H3 **Hearing gives status 4 (uninspected), never 7/8/9**: the actor gets the shooter's position as an unseen
  target and starts search/investigate toward it (walks there). An actor already at 8 (seeing the player) is not changed.
- P-H4 **When nothing is found, status decays: 4 -> 2 for actors that were asleep (1) before**, 27-125 ticks after
  hearing (8 cases: 27, 28, 44, 45, 92, 104, 108, 125); **4 -> 3 for actors that were active (3)** after ~330-440 ticks
  (2 cases). Asleep actors never go back to 1 by themselves (measured over up to 1 000 ticks).
- P-H5 A nearby squad mate (~2 wu) wakes 1 -> 3 (awake, no target) within 1-4 ticks of a mate's sighting; it gets
  the target (4) with the first shot fired at it (answers.md Q7) or by seeing it (j07c, j07d, q7 runs).

## 2. Sight and first contact (measured, with the caveat below)
| Actor (status before) | Distance | Angle off its facing | Time to first sighting (-> 8) | Run |
|---|---|---|---|---|
| jackal_major (1, asleep) | 7.0 | 7 deg | 1 tick | j07c |
| jackal_major (1) | 6.6 | 7 deg | 3 ticks | j07d |
| jackal (1) | 6.9 | - | 4 ticks | j07b |
| jackal_major (1, patrol script running) | 7.4 | - | 240 ticks | j07 (no freeze) |
| elite (3, active) | 19.9 | 10 deg | 111 ticks | e25 |
| grunt_major (4, searching) | 18.8 | 4 deg | 21 ticks after hearing | e25 |
| asleep Jackals facing the player (1) | 14.3-14.8 | 38-42 deg | not in 961 ticks | j15b |
| asleep Jackals facing the player (1) | 20.1-20.3 | 4-9 deg | not in 1 021 ticks | j21b |
| active Elite/Grunts (3) | 29-35 | 0-150 deg | not in 850-1 000 ticks | e31, e36 |
| active (3) at 10-12 wu, upper floor | 10-12 | 6-8 deg | not until they came within 1.5-2.2 wu after investigating | e12a/e12b (no line of sight: wall) |

- P-S1 **Close and in front: seen almost at once** (1-4 ticks at ~7 wu for asleep Jackals; status jumps 1 -> 8 directly).
- P-S2 **Asleep actors do not see 14-20 wu away** even facing the player (2 runs, 4 actors, ~32 s each); active ones
  can (Elite at 19.9 wu after 111 ticks). Nobody saw the player at 25 wu or more.
- P-S3 First sighting goes straight to 8 (or 7 when no clear line of fire), never through 4-6 (as round 1 R-AS5).
- Caveat: the referee does not compute line of sight; runs where the player stood below a floor edge (e12a/b) show no
  sighting at 10-12 wu for 18 s. The table keeps only what was seen; "not seen" rows may be blocked lines.
- Tag values in the same direction (owner's maps, E-28; field names from public tag layouts, so inferred): the generic
  character has 4 perception sets: vision distance 30 / 90 / 30 / 20 wu, central angle 20 / 10 / 15 / 20 deg, maximum
  angle 50 / 40 / 30 / 50 deg, peripheral 105 deg within 4 / 20 / 2 / 3 wu, combat / guard / non-combat perception time
  0 / 0 / 0 s, 0.5 / 1 / 2 s, 1 / 1 / 1 s, 0.5 / 0.5 / 0.5 s. The measured asleep limit (seen at 7, not at 14-20) fits the
  last set (20 wu, 50 deg) if sight also needs the central cone at longer range (inferred). Which set applies when is not
  measured.

## 3. Builder notes
- Use 22 wu as the reach of a battle-rifle burst's noise; noise sets 4 (position known, not seen) for every actor in
  reach on the next tick, regardless of walls. An AI's plasma-pistol shot reached at least 15 wu (Q7 runs).
- Gunfire is also how a target spreads between Covenant squads (answers.md Q7).
- Asleep (1) actors: see only close (about 7 wu certain, 14 wu not); a sighting jumps 1 -> 8; squad mates wake to 3.
- Decay of an unfound noise: back to 2 (if it was asleep) after ~1-4 s, to 3 (if it was active) after ~11-15 s.
- Gaps: noise of other weapons and of grenades; a measured view cone (needs a line-of-sight-clear arena: the
  Coagulation range has no AI, see `test-range.md`); Legendary.
