# Jackals, Brutes and other characters - spec round 1: NOT YET OBSERVED

- 08b start snapshot (`r4-08b-start`): only Spec-Ops Elites and a Spec-Ops commander, all at status 2 (alert) in
  idle (104/5) for the whole 33 s recording, no movement - the Brutes are further into the level (trace
  `spec1-08b-r1`). (E-9)
- 03b start (`r4-03b-start`): Elites and an Elite Major seated in vehicles (vehicle/null, 4/2), Elite Majors standing in
  idle leaves 107/109, marines and a turret gunner at status 1-2. No Jackal or Brute. (E-9)
- No Jackal appears in 01b.

Next round: make snapshots at a Jackal encounter (03a after the first area, or 05a) and a Brute encounter (06b/07a/08a)
and repeat the round-1 method (natural fights x4, player-only fights, leader/shield tests). Until then builders should
not invent Jackal/Brute rules from this round.

# Round 2: Jackals (03a test range, Normal; evidence E-24, E-25, E-30, tags E-28)

## Vitality and kit (measured unless marked)
- J-V1 jackal body 40, jackal_major body 60 (runtime max fields, 03a placements). Character shield 40 / 60 (tags;
  Legendary 60/60 and 90/90 - tag); shield recharge 12 s delay / 2 s (tag, inferred names). The hand shield as a
  separate damage section: not measured (gap).
- J-V2 Weapon: plasma pistol (jackal_major sometimes none seen in the census holder list - one case); 1-2 plasma
  grenades each (census) - but **no Jackal threw one** in 4 fights (0 of ~12 Jackals, ~5 800 Jackal ticks). Tag grenade
  chance 0.25 (generic). Inferred: rare; not seen.

## Behaviour (measured, 4 runs: spec2-fight-23a, -16a, spec2-perc-j07c, -j07d)
- J-R1 **Crouched behind the shield most of the time:** 46-65 % of all Jackal ticks in the `crouch` animation mode
  (idle 2 640 / 5 786, move 1 376 in fight-23a; 3 757 / 5 860 crouch-idle in fight-16a), including while firing in
  fight (14/15). Stand (`combat` mode) for moves and turns.
- J-R2 **Fight distance:** median 7.0-7.7 wu (p10 4.4-7.0) from the player - about the Grunts' 7.5-9 (round 1) and
  farther than Elites' 4.5-6.8. Tag normal combat range for the jackal's plasma pistol 0.5-8 wu, max firing range 12.
- J-R3 **Accuracy with the plasma pistol at ~7 wu: 51-62 %** (Grunts with the same weapon ~30 %) (ai-model.md R-AC1).
- J-R4 **Evade:** Jackals side-step out of crouch (`evade_left` / `evade_right`, 25 ticks each) under fire (j07d: twice);
  leaf 18 under engage (477 ticks in j07d) and leaf 39 (282 ticks in fight-16a) are Jackal-specific fight variants
  (names inferred: "shield-up hold" / "advance with shield"; the slot indices are what is measured).
- J-R5 Waking: asleep Jackals that see the player switch 1 -> 8 directly (1-4 ticks at 7 wu) and spend ~25-34 ticks in
  composite 7/2 (a wake / surprise step) before fight (j07c/j07d/fight-23a). Hit reactions `h_ping` seen in crouch.
- J-R6 Threat rhythm: under the player's bursts every 50 ticks (missing on purpose) each Jackal goes 8 -> 9 within
  ~20 ticks of a burst and back to 9 -> 8 after **29 ticks** (fight-23a, >20 cycles) - consistent with the 20-30 tick
  threat memory of ai-model.md R-AS3b.
- Flee: no Jackal fled (tag leader/peer retreat chances 0 for jackals; the elite of squad 23 survived in fight-23a,
  so the leader case was not tested). Melee by Jackals: none.

# Round 2: Brutes - NOT RUN (tag values only)
Brutes exist in 06a, 07a, 08a, 08b (owner's maps). The 08b start snapshot exists (`r4-08b-start`) and ai_place works,
but no Brute session was recorded this round. Tag values for the builder until measured (E-28, field names inferred):
brute body 175 (Legendary 250), brute_major 150 (200), no shield; body recharge delay 14 s / 4 s (brute) - Brutes
regenerate body; grenade: plasma, chance 0.1, range 3-20 wu, velocity 6-10; melee: consider range 2 wu, chance 0.75,
attack range 1.5, abort 4; cover vitality threshold 0.8; evasion as Elites. Their weapons come from the generic
character (brute plasma rifle, brute shot firing patterns: weapons.md tag table).
