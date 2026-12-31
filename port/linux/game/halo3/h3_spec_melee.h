/*
H3_SPEC_MELEE.H

Halo 3's melee (h3_spec_melee.c): the rules h3_title_rules.c points the
titles' shared melee and sword runtimes at, and the entry points damage.c
and h3_spec_rules.c call.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef H3_SPEC_MELEE_H
#define H3_SPEC_MELEE_H

/* ---------- the titles' melee (titles/title_rules.h) */

boolean h3_spec_melee_lunges(void);
void h3_spec_melee_striker_measure(long biped_index, real x, real y, real z);
boolean h3_spec_melee_reachable(real gap, real yaw, real pitch, boolean turning);
boolean h3_spec_melee_target_better(real gap, real yaw, real best_gap, real best_yaw);
real h3_spec_melee_lunge_turn(real yaw_start, real yaw);
void h3_spec_melee_lunge_start(long slot, long unit_index, long target_index);
boolean h3_spec_melee_lunge_step(long slot, long unit_index, long target_index, real contact);
long h3_spec_melee_blow_target(long unit_index);

/* ---------- the sword's (titles/title_rules.h) */

real h3_spec_sword_lunge_range(real range);
boolean h3_spec_sword_plain_strike(long definition_index, boolean by_trigger);
void h3_spec_sword_swing_alone(long definition_index, char *ticks, char *attack_tick);
long h3_spec_sword_dash_ticks(long definition_index, real distance);
void h3_spec_sword_blow_blast(long unit_index, long damage_effect_index, boolean log);

/* ---------- entry points */

/* (h3_spec_rules.c, each tick before the objects move) the strikes' ways to their targets */
void h3_spec_melee_lunge_update(void);
/* (damage.c) whether a hit from POINT kills the unit outright, an assassination */
boolean h3_spec_unit_can_be_assassinated(long unit_index, real_point3d const *point, short owner_team_index);

#endif
