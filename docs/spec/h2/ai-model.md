# Halo 2 AI model: alert status, behaviour tree, behaviour switching (spec round 1)

Source: the retail Xbox game (owner's disc) observed in xemu through the H2 referee, Normal difficulty, level 01b
(Cairo Station catwalk boarding fight), plus short looks at 03b and 08b starts. Evidence keys (E-n) are listed at the
end and in `evidence.md`. "measured" = counted in the traces; "inferred" = the best reading of the traces, not proven.
Time unit: game ticks (30 per second). Distances: world units (wu).

## 1. Alert status (one integer per actor, 0..9)

Each actor carries one alert status. The names below are the public Halo 2 scripting names of the same scale
(`ai_combat_status` help text: asleep, idle, alert, active, uninspected, definite, certain, visible, clear_los,
dangerous); every value we saw behaves as its name says.

| Value | Name | Seen when (measured) |
|---|---|---|
| 1 | idle | 03b start: units sitting in turrets / waiting in vehicles before anything happens (E-9) |
| 2 | alert | 08b start: Spec-Ops Elites standing ready before the fight; 03b marines moving before contact (E-9) |
| 3 | active | no target; the actor runs its idle composite (boarders walking out of the boarding craft, marines at their posts) |
| 4 | uninspected | the actor has a target it has not seen itself (told by a squad mate, or lost long enough ago) |
| 5 | definite | never seen in 01b |
| 6 | certain | target was visible a moment ago and is now hidden |
| 7 | visible | target in view, but no clear line of fire |
| 8 | clear_los | target in view with a clear line of fire |
| 9 | dangerous | as 8, and the target is a threat (it has been shooting / doing damage) |

Rules (measured unless marked):

- R-AS1 **visible decays to certain after exactly 10 ticks.** When an actor at 7 does not regain a line of sight, it
  drops to 6 after 10 ticks (marines 46 of 46 cases, grunts 6/6, elites 7 of 9 at 10 ticks, the rest at 2-35 when another
  event intervened). (E-1, E-2)
- R-AS2 **certain decays to uninspected after ~15-16 ticks** (marines: 34 cases, median 15, max 17; grunts 3 cases at 16;
  elites 2-4 ticks in 3 cases - inferred: elites re-evaluate faster or were interrupted). (E-1)
- R-AS3 **dangerous needs a threatening target.** Against an unarmed player that never fires, all Covenant stayed at 8
  (clear_los) for the whole 75 s (grunts 3285 actor-ticks, elite 1033; zero ticks at 9). In every fight where the target
  fired, actors reached 9. 9 falls back to 8 after a median 42 ticks (grunts, n=37) / 29 ticks (marines, n=51) / 48 ticks
  (elites, n=8) without new threat (inferred: a "threat recently" timer of ~1-1.5 s). (E-1, E-4)
- R-AS4 8 -> 9: median 20 ticks (grunts, n=60), 16 (marines, n=70), 24 (elites, n=20) after reaching 8, i.e. as soon as
  the target's fire is noticed. (E-1)
- R-AS5 Status never jumps 3 -> 6/7; the first detection goes 3 -> 8 (actor sees the target itself) or 3 -> 4 (told).

## 2. Target acquisition and squad knowledge (measured)

- R-TK1 **Shared knowledge.** When one member of a boarding group first acquires a target (status 3 -> 8), the other
  members get the same target within 0-12 ticks with status 4 (uninspected), even when they are in a different squad
  (the Elite leader of wave 1 is its own squad, its Grunts another; in all 14 wave-1 starts the whole wave had the
  target within 0-12 ticks of the first one). Later waves of 4-5 actors often switch on the very same tick (e.g. 5 actors
  at +23, +9, +20, +17, +18 ticks after appearing in five different runs). (E-1, E-3, E-5)
- R-TK2 **Time to first contact** from appearing (stepping out of the boarding craft) with marines firing nearby:
  34-50 ticks for wave 1 (12 runs, a near-deterministic opening), 3-109 ticks for later waves. With only a passive unarmed
  player in view and no gunfire: 139-176 ticks (2 runs). Inferred: gunfire (sound) and moving/firing targets are
  noticed far sooner than a silent standing one. (E-1, E-4)
- R-TK3 Target switches are frequent: the target-set event fired 2000+ times in a 60-80 s fight (most are re-sets to
  the same target), 77-114 real target changes per fight across ~15 actors. Target scoring itself is not yet measured
  (gap G-3).

## 3. Behaviour tree (structure: measured from the game's behaviour table; names: inferred from observation)

The game keeps a table of 131 behaviour slots (indices 0..130; 16 are empty: 16 composites, 55 leaves, 44 impulses). Each slot is one of three kinds:

- **composite**: has an ordered child list; it picks the first child that wants to run (priority order).
- **leaf**: does the work (moves, fires, waits).
- **impulse**: a tiny entry with only a trigger test; when it fires it starts a *different* behaviour (redirect).
  Example: composite 27 lists impulse 31 among its children, and the actor is then seen running leaf 35 under 27.

An actor runs a stack of up to 4 levels (root -> composite -> composite/leaf -> leaf). The stack is re-evaluated
every tick; the fight leaf is "re-started" ~2400 times in 14 fights (re-selection does not reset visible state).

### 3.1 Root (index 1) children, in priority order

128, 4, 47i, 8i, 56, 68i, 60i, 61i, 64i, 65i, 45, 92i, 90, 94i, 91i, **42**, 77i, 76, 78i, 93, 89, **14**, 88, **98**, **104**, **106**
(i = impulse). Composites in bold were seen running.

### 3.2 Names from observation

| Index | Kind | Name (inferred) | Evidence |
|---|---|---|---|
| 1 | composite | root | always level 0 |
| 104 | composite | idle (status 3/2) | every actor with no target; children 95i, 96i, 5 |
| 5 | leaf | idle / wait (generic "nothing to do here" leaf) | under idle, engage, follow, presearch. Under engage it is a short pause between fight periods: grunts enter it from fight at status 7/8/9 (5/4/5 of 14 sampled entries), stay 2-40 ticks, mostly standing; elites enter it from fight at status 9 with a partly drained shield (13 of 14 entries had shield below 0.6) - inferred: "hold / wait for a shot" |
| 107, 109 | leaf | idle variants under 106/104 (guard / stand-in-place, inferred) | 03b Elite Majors standing at posts |
| 106 | composite | asleep/idle-at-status-1 (inferred) | turret gunners and parked units at status 1 in 03b; children 110i, 109, 107, 5, 2 |
| 98 | composite | follow (allies following the player) | marines only, status 3; children 101, 5 |
| 4 | composite | vehicle | Johnson boarding the turret: 4/130 then 4/2; Elites already in Ghosts at 03b: 4/2 |
| 130 | leaf | enter vehicle | "deploy"/move animations then seated (E-1) |
| 2 | leaf | null / hold (inferred) | in vehicle after entering (4/2); also a 1-tick step 42/2 between cover and fight |
| 14 | composite | **engage** | every actor with a target and no self-preservation reason |
| 15 | leaf | **fight** | approaches to fighting distance and fires; ~70 % of all combat ticks |
| 27 | composite | **presearch** (target certain but hidden) | grunts enter it at status 6 (target just hidden) in 11 of 14 sampled entries (9 straight from fight); children 32, 31i, 29, 28i, 30, 5 |
| 34 | composite | **search** (target uninspected) | entered at status 4 (grunts 511 of 529 ticks at 4); children 35, 40i, 36, 37, 38 |
| 35 | leaf | investigate (move to the last known position) | runs under both presearch and search; elites move at 2.0-2.5 wu/s toward the old target point, distance to target unchanged |
| 36 | leaf | search-look (stop and turn) | turn-left/right animations, speed 0.4-0.8 |
| 42 | composite | **self-preservation** | Elites enter it only with shield at 0 (7 of 7); Grunts after taking damage (17 entries, damage 3-18 ticks earlier); marines use it as their main defensive mode |
| 43 | leaf | **cover** (move to / hold a covered spot) | elites back away (-0.4 wu/s from target) and lose sight (status 9 -> 6/4); marines strafe left/right in place |
| 44 | leaf | cover-peek / fire from cover (inferred) | marine_female, fires 18 % of ticks, no movement |
| 54 | leaf (root level) | emerge from cover (inferred) | always 42/2 -> 54 -> engage or search within 1-12 ticks |
| 129 | leaf (root level) | dead-body / no-op (inferred) | a marine that fell out of the level (not in combat) |
| 18 | leaf | under engage, seen once (marine) | gap |

Everything else in the table (grenade, flee, berserk, charge, retreat, dive, vehicle-exit, ...) was **not seen
running** in the 14 fights of this round (gap G-1). The full child lists are in `evidence.md` so a builder can lay out
the same priorities; leaves we have not named should keep their slot (unused) until a later round names them.

### 3.3 Switch rules seen (measured counts; 14 traces)

| From -> to | Trigger observed |
|---|---|
| idle -> engage/fight | target acquired at status 8 (seen it) |
| idle -> engage/search/investigate | target acquired at status 4 (told) - most common first switch for squad mates |
| search/investigate -> fight | target seen again (status 8/9) |
| fight -> engage/wait (5) | short pauses; elites with a drained shield; grunts at any combat status |
| fight -> presearch/investigate | status 6 (target hidden) |
| fight -> self-preservation/cover | Elite: shield reaches 0. Grunt: hit recently while at status 9 |
| cover -> null(2) -> emerge(54) -> fight/search | after 8-140 ticks in cover; twice right after the squad's Elite died (+8..+12 ticks) |
| fight -> idle (marines) | target dead and nothing else known (status 9 -> 3) |

## 4. Gaps for this file
- G-1 most behaviour slots not seen (no grenades, flee, berserk, charge, melee, dodge, retreat in 01b on Normal).
- G-2 perception ranges/angles and hearing: not measured (needs a level where enemies stand idle and the player can
  approach; 01b boarders always come out already in a fight).
- G-3 target scoring (which of several targets is preferred).

Evidence: see `evidence.md` (E-1 natural catwalk fights, E-2 status decay, E-3 squad knowledge, E-4 passive player,
E-5 leader-death runs, E-9 03b/08b starts).

# Round 2 additions (03a test range; evidence E-20..E-29)

## 5. Starting status and status without a target (answers Q4)
- R-AS6 **The status an actor has before any contact is level data, set per squad at placement: 1, 2 or 3.** Default 3
  (01b: every actor, every character, on foot or seated, before and after combat; 03a: most squads). Squads placed at 1
  (03a e1_cov_inf0_0 / _3, patrolling Grunts and Jackals) or 2 (e1_cov_inf0_1; 03b's marines on foot; 08b's Spec-Ops)
  keep it until something happens. Measured (E-20, E-24).
- R-AS7 Status-1 actors run composite 106 (asleep/idle at 1), status 2/3 run 104 (idle).
- R-AS8 **After losing an unfound noise target**, an actor that was at 1 goes 4 -> **2** (27-125 ticks after hearing);
  one that was at 3 goes 4 -> 3 (~330-440 ticks). An actor never returns to 1 by itself. (E-25)
- R-AS9 A squad mate (within ~2 wu) of an actor that sees a target wakes 1 -> 3 in 1-4 ticks (no target yet); it gets
  the target as 4 when the first shot is fired (R-TK1b), or sees it itself. (E-25, E-26)
- R-AS10 An unseen (status 4) target that has died is dropped exactly 150 ticks after its death; a seen one at once
  (5-11 ticks). Measured on marines (Q2, E-20).

## 6. Threat (status 9) - refined (answers Q6)
- R-AS3b Covenant: 8 -> 9 on the tick after **their target fires** (Elites 84/87, Grunts 232/245); marines/Johnson:
  after **any enemy** fires (64/75). 9 -> 8 about **20 ticks after the last shot that counts** (Grunts 90/199 exactly 20,
  32 at 25). Not every shot refreshes it (inferred: only shots toward the actor). Firing into the air (no target) did not
  raise status 8 actors to 9 in the perception runs. (E-20, E-25)

## 7. Shared target knowledge (answers Q7) - corrects R-TK1
- R-TK1b **Target knowledge spreads by gunfire, not by squad:** the first round fired at a target gives every Covenant
  actor within earshot that target at status 4 on the next tick, whatever its squad or squad group; with no shot
  nothing spreads (a squad 28 wu away stayed asleep; a squad mate 15 wu away was told only by the first shot, 295 ticks
  after its mates saw the player). A squad mate within ~2 wu of a spotter wakes 1 -> 3 within 4 ticks (no target).
  Measured, runs `spec2-q7-*` (E-26); details answers.md Q7.

## 8. Behaviour indices named in round 2 (measured)
| Index | Kind | Name | Evidence |
|---|---|---|---|
| 56 | composite (root child, priority above self-preservation 42 and engage 14) | **flee / retreat** | Grunts on their squad leader's death (+1 tick), after damage, at close range of the player (E-21) |
| 58 | leaf under 56 and 59 | **flee: run away** (status 8/9: sees the threat); no firing; may throw one grenade | E-21 |
| 59 | composite under 56 (children 73i, 72i, 58, 71) | **cower** (status 4: threat not seen) | E-21 |
| 71 | leaf under 59 | cower variant (~29-tick spells) | E-21 |
| 70 | composite (child 2) | 1-tick step out of flee (70/2) before search/fight | E-21 |
| 45 | leaf (root level) | **dive / evade** (`dive_left` animation, 24 ticks) | E-21 (grunt_major after the player's shots) |
| 128 | leaf (root level, first in the root list) | short state after flee (8-40 ticks), inferred "recover" | E-21 |
Not yet seen: berserk/charge, melee by AI (no unit melee request from any AI in round 2 either), vehicle exit.

## 9. Perception
New file `ai-perception.md` (hearing 22 wu for a battle-rifle burst, 3-5 tick reaction, sight times by distance).

## 10. Accuracy against the player (measured, 03a range; E-30, tool s2acc.py)
All AI shots in these runs target the player (allies erased); the player stands still and is kept alive. Hit share =
plasma bolts that damaged the player / bolts fired. Firing distance = median distance of the actors holding the trigger.
| Shooter (weapon) | Normal | Legendary |
|---|---|---|
| Jackals (plasma pistol), ~7 wu | 51-62 % (j07, j07c, j07d: 199 of 336) | - |
| Jackals, ~1 wu | 81 % (j07b, 38 of 47) | - |
| Grunts (+ grunt_major/ultra) (plasma pistol), 5-9 wu | 17-45 %, overall 31 % (9 runs, 270 of 873) | 39-42 % at 8 wu (41 of 103) |
| Elites (plasma rifle), 6-7 wu | 39-72 % (e11b 78/109, e17a 25/64, g11a 44/84, gm11a 28/77) | - |
| Elites (plasma rifle), ~8-9 wu | 55 % (g12a 33/60) | 62-75 % at 8 wu (31 of 46) |
| Elites (plasma rifle), ~1 wu | 65-81 % | - |
- R-AC1 Jackals are clearly more accurate than Grunts with the same weapon at the same range (~55 % vs ~30 % at 7 wu).
  Tags agree in direction: accuracy bounds/time grunt 0-0.3 over 15 s, jackal 0-0.6 over 5 s (Normal) (E-28).
- R-AC2 Legendary raises plasma-pistol hits from ~30 % to ~40 % and plasma-rifle hits from ~55 % to ~70 % at 8 wu
  (2 runs each; inferred trend). Tags: rate of fire x1.5, burst separation x0.5, Legendary firing-pattern errors halved.
- Distance dependence beyond 10 wu: not measured (the 03a fights stayed within 10 wu). Gap.
