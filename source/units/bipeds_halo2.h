/*
BIPEDS_HALO2.H

Halo 2's bipeds (kind 1, beside bipeds.c): a biped's part of the objects'
memory after its unit's (K s_biped), its creation, and its walking on the
level through its character body. Halo 1's bipeds.c is untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/characters/bipeds.cpp, biped_physics_reset.cpp,
character_motion_and_contacts.cpp, character_physics_walking.cpp;
K/include/characters/character_physics_records.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __BIPEDS_HALO2_H
#define __BIPEDS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "units/units_halo2.h"

/* ---------- constants */

enum
{
	BIPED_HALO2_SIZE = 0x464,
	BIPED_HALO2_WALKER_SIZE = 0x74,
};

/* K e_biped_physics_mode */
enum
{
	_biped_halo2_physics_none = 0,
	_biped_halo2_physics_walking,
	_biped_halo2_physics_flying,
	_biped_halo2_physics_fallen,
	_biped_halo2_physics_lunge,
	_biped_halo2_physics_animation,
	_biped_halo2_physics_vertical_animation,
};

/* K bipeds.cpp biped_flags */
enum
{
	_biped_halo2_airborne_bit = 0,
	_biped_halo2_slipping_bit = 1,
};

/* ---------- structures */

/* K s_walker_state (character_physics_records.h): what a walker remembers */
struct biped_halo2_walker
{
	real_vector3d platform_velocity;
	long last_input_tick;
	real_vector3d last_requested_velocity;
	long support_component_index;
	long support_rigid_body_index;
	real matrix[13];                 /* K transform4x3f: scale, forward, left, up, position */
	long cleared_with_material;
	long support_object_index;
	short material;
	unsigned char walk_ticks;
	unsigned char unused_by_walking;
	real_vector3d normal;
	real landing_speed;
};

/* K s_biped: the unit, then the biped's own state, then from physics_mode
its character physics */
struct biped_halo2
{
	struct unit_halo2 unit;
	unsigned short biped_flags;
	unsigned char animation_movement_class;
	unsigned char ragdoll_mode;
	short landing_kind;
	unsigned char landing_ticks;
	unsigned char landing_duration_ticks;
	long ground_probe_time;
	long ground_surface_index;
	long ground_sector_index;
	long ground_instance_index;
	long ground_object_index;
	long ground_bsp_key;
	real_point3d last_ground_position;
	real_vector3d contact_normal;
	real_point3d ground_hit_position;
	long last_fall_dialogue_time;
	long melee_target_index;
	long bump_object_index;
	unsigned char bump_ticks;
	signed char airborne_ticks;
	unsigned char slipping_ticks;
	unsigned char pivot_effect_ticks;
	signed char jump_ticks;
	unsigned char biped_stun_ticks;
	unsigned char jump_hold_ticks;
	unsigned char footstep_scale;
	real bank_angle;
	real torso_lean_fraction;
	unsigned char idle_transition_state[2];
	signed char lunge_height_steps;
	unsigned char long_fall_ticks;
	unsigned char unknown3ac[0x3C8 - 0x3AC];
	unsigned char has_camera_offset;
	unsigned char unknown3c9[3];
	real_point3d camera_head_offset;
	long character_definition_index;
	unsigned char physics_mode;
	unsigned char lunge_countdown;
	unsigned char unknown3de[2];
	long physics_object_index;
	long carrier_object_index;
	long settled_carrier_index;
	struct biped_halo2_walker walker;  /* (the walking mode's state) */
	unsigned char unknown460[4];
};

/* ---------- prototypes/BIPEDS_HALO2.C */

/* K biped_place_after_vehicle_exit (bipeds.cpp @retail 0xe0070): upright,
airborne, and moved clear of the vehicle it left */
void biped_halo2_place_after_vehicle_exit(long biped_index, long vehicle_index);
/* K biped_is_airborne (biped_airborne.cpp) */
boolean biped_halo2_is_airborne(long biped_index);
/* the biped of a biped object, or NULL */
struct biped_halo2 *biped_halo2_get(long object_index);

/* K biped_on_create (bipeds.cpp @retail 0xdc540), after the unit's */
boolean biped_halo2_create(long biped_index, struct object_halo2_placement const *placement);

/* K biped_tick_movement_and_animation (@retail 0xdd360), after the unit's
update: the walking velocity given to the body; TRUE to stay awake */
boolean biped_halo2_update(long biped_index);

/* K physlib_component_add_character_body (physlib_component_body_creation.cpp
@retail 0x1d6d00): the living biped's one pill; the seam's part, the mass
and the body's center in the body's frame (world axes at the object's
position). FALSE without a pill or sphere */
boolean biped_halo2_character_shape(long biped_index, float a[3], float b[3], float *radius, float *mass);
/* a biped tag's pill by index (0 standing): its ends in the biped's frame
and its radius, FALSE without one */
boolean biped_halo2_definition_pill(long tag_index, long index, float a[3], float b[3], float *radius);

/* K biped_apply_damage_impulse (bipeds.cpp @retail 0xde620) */
void biped_halo2_apply_damage_impulse(long biped_index, real_vector3d const *impulse);

#endif

#endif
