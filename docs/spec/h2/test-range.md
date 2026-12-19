# Test range (spec round 2): how behaviours are provoked in the retail game

For builders: this file says what setups the round-2 numbers come from, so the same setups can be rebuilt in our
engine for side-by-side checks. Emulator details (addresses, tools) are in `evidence.md` and the referee's folder only.

## Campaign range: 03a (Outskirts), Normal
- Start: the level's first playable moment (after the intro), player armed with the battle rifle (36 + 108 rounds),
  4 frag + 4 plasma grenades; **all allies removed** (the four ally squads erased with the game's own ai_erase), and the
  level's running scripts frozen at the start of each run, so no encounter starts by itself.
- Enemies are created with the game's own **ai_place** of a scenario squad, at that squad's own starting points
  (fixed spots). Squads used (characters vary per placement by the random rank upgrade):

| Squad (03a) | Where (x, y, z) | Who (seen) | Starting status |
|---|---|---|---|
| e1_cov_inf0_0 | (-581.6,-620.0,0) / (-579.4,-605.7,0) | grunt_major x2, grunt | 1 (patrol scripts) |
| e1_cov_inf0_1 | (-587.9,-606.9,1.7) | grunt_major, grunt | 2 |
| e1_cov_inf0_2 | (-585.5,-595.1,1.7) upper floor | elite (or elite_major), grunt_major, grunt | 3 |
| e1_cov_inf0_3 | (-574.3,-601.3,-0.1) | jackal x2 (or jackal_major + jackal) | 1 |
| e1_cov_inf1_0 | (-567.3,-597.8,4.4) | elite_major, 2 grunt_major, grunt | 3 |
| e1_cov_inf2_0 | (-571.1,-600.5,0.1) | elite, 2 grunt_major, 2 grunts (or grunt_ultra) | 3 |
| e1_cov_inf2_1 | (-564.3,-599.0,1.1) | elite, 3 grunt_major/grunt | 3 |
| e1_cov_inf2_3 | (-565.2,-592.8,0) | elite, 2 grunt_major, 2 grunts | 3 |
| e1_cov_inf2_4 | (-567.1,-620.9,3.6) | 3 Drones (bugger), 2 Elites | 3 |
| e1_cov_inf2_5 | (-588.4,-625.9,1.3) next to the start | elite_major, 4 jackals | 3 |
| e1_cov_inf2_6 | (-565.5,-599.5,1.1) | elite_major, 2 grunt_major, 2 grunts | 3 |
| e1_cov_inf4_1 | (-585.8,-625.9,1.2) | elite_major, 3 jackals, jackal_major | 3 |

- Player spots used (ground points): start (-592.15,-629.95,1.57); A (-579.4,-605.7,0.1) - clear view of the e1 yard
  (the leader-kill and Jackal runs); B (-581.6,-620.0,0.1); C (-585.8,-625.9,1.3); D (-587.9,-606.9,1.8) (no view of the
  upper floor squads: walls).
- Difficulty for a run can be switched to Legendary before the squads are placed (test setup).

## MP range: Coagulation (the owner's pick), one-player split-screen custom Slayer, no time limit
- The player spawns at (71.0,-179.8,4.0) with the SMG (map default) and 2 frags; the map's own weapons and vehicles are in
  place. **Dummies**: Elite-MP and two Master-Chief-MP bipeds created with the game's own object creation at fixed
  points 4-8 wu in front of the spawn; they have no AI and no player: they stand, face +x, and take damage like players
  (45 body / 70 shield, recharge 151 ticks after damage, 1/60 per tick).
- AI on Coagulation: **not possible** with the retail data - the MP map has no Covenant/marine characters (only the
  generic ones) and its scenario has no squads. AI behaviour therefore uses the 03a range.
- Not working yet: creating weapons/grenades/vehicles by the same call hung the game (a Warthog worked once at another
  point); moving the map's BR to the player did not let him pick it up. Headshot tests with the BR need another way.

## Measured with it (round 2)
Perception (hearing 22 wu, sight), flee on leader death, grenade throws, area damage formula, melee front/side,
MP shield recharge, BR reload 57 ticks, AI difficulty factor; see the topic files.
