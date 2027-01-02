/*
DAMAGE_HALO2.H

Halo 2's damage (kind 1, beside damage.c): an object's vitality limits from
its model, a damage effect's hit on an object (its shield, then its body,
through the globals' armor table) and the body's depletion. Halo 1's
damage.c is untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/weapons/damage.cpp, K/include/weapons/damage.h,
K/include/weapons/damage_event.h, K/include/objects/model_tag.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __DAMAGE_HALO2_H
#define __DAMAGE_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "objects/objects_halo2.h"

/* ---------- constants */

#define DAMAGE_EFFECT_HALO2_GROUP_TAG 0x6A707421UL /* 'jpt!' */

/* the object's vitality_flags (K s_damage_object_flags in damage.cpp) */
enum
{
	_damage_halo2_shield_damaged_bit = 1,
	_damage_halo2_body_depleted_bit = 2,
	_damage_halo2_shield_depleted_bit = 3,
	_damage_halo2_shield_overcharging_bit = 4,
	_damage_halo2_invulnerable_bit = 7,
	_damage_halo2_defers_vehicle_death_bit = 12,
	_damage_halo2_cannot_die_bit = 14,
	/* K s_object_region_state (damage.h): 8 bytes, the damage level at 2 and
	its ticks at 6 */
	DAMAGE_HALO2_REGION_STATE_SIZE = 8,
	DAMAGE_HALO2_REGION_STATE_LEVEL_OFFSET = 2,
	DAMAGE_HALO2_REGION_STATE_LEVEL_TICKS_OFFSET = 6,
};

/* K k_vehicle_exit_minimum_vitality (damage.cpp) */
#define DAMAGE_HALO2_VEHICLE_EXIT_MINIMUM_VITALITY 0.25f

/* ---------- structures */

/* K s_damage_owner */
struct damage_halo2_owner
{
	long object_index;
	long player_index;
	short team;
};

/* K s_damage_event, the parts the hit reads */
struct damage_halo2_event
{
	long definition_index;
	unsigned long flags;
	struct damage_halo2_owner owner;
	real_point3d position;
	real_point3d origin;
	real_vector3d direction;
	real scale;
	real damage_multiplier;
	boolean in_shield_bypass_radius;
	real remaining_vitality;
	short material_index;
	short shot_identifier;
	unsigned char damage_kind;
	/* the blast's parts (K s_damage_event): an object kept out of the
	cover tests, the distance to the target's surface, the direction to
	its center, the cone's direction (zero: no cone), the falloff and the
	players' feedback scale */
	long ignored_object_index;
	real distance;
	real_vector3d node_direction;
	real_vector3d cone_direction;
	real distance_scale;
	real feedback_scale;
	/* where the blast is (K s_damage_event's location: its cluster; NONE
	until a caller gives one) */
	short cluster_index;
};

/* K damage.h e_damage_reporting_type */
enum
{
	_damage_halo2_item_detonation = 4,
	_damage_halo2_bomb_blast = 0x19,
};

/* ---------- prototypes/DAMAGE_HALO2.C */

/* K object_set_vitality_limits (@retail 0xd5c90): the maxima from the
model's damage info, a positive one starting full */
void damage_halo2_set_vitality_limits(long object_index);
/* the same with the maxima given (NULL: the model's) */
void damage_halo2_set_vitality_limits_to(long object_index, real const *maximum_body_vitality,
	real const *maximum_shield_vitality);
/* K object_mark_shield_depleted and object_mark_body_depleted (@retail
0xd6800), the parts that exist */
void damage_halo2_mark_shield_depleted(long object_index);
void damage_halo2_mark_body_depleted(long object_index);
/* K damage_event_initialize (@retail 0xd6660) */
void damage_halo2_event_initialize(struct damage_halo2_event *event, long definition_index);
/* K damage_apply_to_object (@retail 0xd7b80) */
void damage_halo2_apply_to_object(struct damage_halo2_event *event, long object_index, short node_index,
	short region_index, short material_index);
/* K damage_apply_in_radius (@retail 0xd6c80): the blast to the objects
around the event's position; the preferred one hit (a player's unit
first), NONE if none */
long damage_halo2_apply_in_radius(struct damage_halo2_event *event, long ignore_object_index);
/* K damage_on_vehicle_exit (@retail 0xdb670) */
void damage_halo2_on_vehicle_exit(long unit_index, long vehicle_index);
/* the hits and deaths so far, and the hit that first emptied a body (0
none), for the tests */
void damage_halo2_statistics(long *hits, long *depleted, long *first_depleting_hit);

#endif

#endif
