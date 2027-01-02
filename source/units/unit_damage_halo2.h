/*
UNIT_DAMAGE_HALO2.H

What a Halo 2 unit does when damage reaches it (unit_damage_halo2.c): it
remembers who hurt it for the kill's credit, and on its death lets go of
its player and drops the weapons in its hands.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/characters/unit_object_type.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __UNIT_DAMAGE_HALO2_H
#define __UNIT_DAMAGE_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "objects/damage_halo2.h"

/* ---------- structures */

/* K s_damage_report, the parts that exist */
struct unit_damage_halo2_report
{
	long definition_index;
	struct damage_halo2_owner owner;
	real shield_damage;
	real body_damage;
	short damage_category;
	unsigned char damage_kind;
	boolean body_depleted;
	/* the reaction's parts (K s_damage_report's direction,
	reaction_animation_index and reaction_type; the event's no-reaction
	flag and the result's forced reaction; the effect's hit rules, side
	effect and impulse, which K reads from the tag) */
	real_vector3d direction;
	short reaction_animation_index;
	boolean no_reaction;
	boolean force_reaction;
	unsigned long effect_flags;
	short side_effect;
	real impulse;
	long reaction_type; /* _unit_animation_halo2_reaction_* */
};

/* ---------- prototypes/UNIT_DAMAGE_HALO2.C */

/* K unit_remember_attacker (unit_object_type.cpp @retail 0xca700) */
void unit_damage_halo2_remember_attacker(long unit_index, real amount, short damage_category, boolean was_fatal,
	long attacker_player_index, short attacker_team, long attacker_object_index, unsigned char damage_code);
/* K unit_set_reaction_to_damage (@retail 0xc9e70): the report's
reaction_type chosen (K unit_choose_damage_reaction @retail 0xc9770, K
unit_get_flinch_severity @retail 0xc96b0) */
void unit_damage_halo2_set_reaction_to_damage(long unit_index, struct unit_damage_halo2_report *report);
/* K unit_play_damage_reaction (@retail 0xc98a0): the flinch or death for
a reaction from the blow's direction; always FALSE */
boolean unit_damage_halo2_play_damage_reaction(long unit_index, long reaction_type, short variant,
	real_vector3d const *direction);
/* K unit_on_damaged (@retail 0xccfa0), the parts that exist */
void unit_damage_halo2_on_damaged(long unit_index, struct unit_damage_halo2_report const *report);
/* K unit_on_death (@retail 0xcaa60), the parts that exist */
void unit_damage_halo2_on_death(long unit_index);

#endif

#endif
