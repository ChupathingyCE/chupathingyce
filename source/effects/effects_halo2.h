/*
EFFECTS_HALO2.H

Halo 2's effects (a kind-3 area, docs/halo2-engine.md): an effect tag's
events run at its markers on Kirk's timing, each tick after the objects
finish (K game_loop_tick_update), and their parts start (sounds now;
lights, decals, objects and damage are waiting). An event's particle
systems are made and kept for their lifetimes; their emitters and
particles come with the particle step (PROGRESS: S5j).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/effects/effects.h (the records), K/include/effects/effect_owner.h,
K/src/effects/effect_instances.cpp, K/src/effects/
particle_simulation_and_rendering.cpp (a system's creation, links and
lifetime), K/src/weapons/weapons.cpp (weapon_play_effect).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __EFFECTS_HALO2_H
#define __EFFECTS_HALO2_H
#pragma once

#include "cseries.h"
#include "math/real_math.h"

/* ---------- structures */

/* K s_location */
struct location_halo2
{
	long leaf_index;
	short cluster_index;
	short bsp_index;
};

/* K s_effect_owner */
struct effect_owner_halo2
{
	long player_index;
	long object_index;
	short team;
	short pad;
};

/* K s_effect_marker: a place and a direction the caller gives an effect */
struct effect_marker_halo2
{
	long name; /* the map's string id */
	real_point3d position;
	real_vector3d forward;
};

/* K transform4x3f (Kirk's: scale, forward, left, up, position) */
struct transform_halo2
{
	real scale;
	real_vector3d forward;
	real_vector3d left;
	real_vector3d up;
	real_point3d position;
};

/* K s_effect_particle_system_slot */
struct effect_particle_system_slot_halo2
{
	long definition_address; /* the definition's Xbox address */
	long particle_system_index;
};

/* K s_effect_datum (g_effects, 0x190 each) */
struct effect_halo2
{
	short salt;
	unsigned short flags; /* _effect_halo2_*_bit */
	long tag_index;
	long looping_sound_index;
	long marker_name;
	long scale_a_function;
	long scale_b_function;
	short tint_color_index;
	short unknown1a;
	struct location_halo2 location;
	real_point3d tint_color;
	real_vector3d velocity;
	real_vector3d direction;
	long object_index;
	struct effect_owner_halo2 owner;
	long weapon_view_index;
	short event_index;
	short previous_event_index;
	real event_elapsed_time;
	real event_phase_duration;
	real unknown68;
	real scale_a;
	real scale_b;
	real spawn_half_width;
	real spawn_half_height;
	long location_indices[32];
	long first_particle_system_index;
	long last_particle_system_index;
	unsigned long light_color;
	unsigned long surface_color;
	unsigned char unknown10c[4];
	struct effect_particle_system_slot_halo2 particle_system_slots[16];
};

/* K s_effect_datum's flags */
enum
{
	_effect_halo2_is_event_active_bit = 0,
	_effect_halo2_uses_object_functions_bit,
	_effect_halo2_is_stopped_bit,
	_effect_halo2_is_hidden_bit,
	_effect_halo2_finishes_on_resume_bit,
	_effect_halo2_uses_dead_biped_parts_bit,
	_effect_halo2_is_finishing_bit,
	_effect_halo2_is_attached_bit,
	_effect_halo2_has_no_owner_bit,
	_effect_halo2_is_sustained_bit,
	_effect_halo2_suppresses_object_parts_bit,
};

/* K s_effect_location_datum (g_effect_locations, 0x3C each): node_index
NONE, the matrix in the world; else relative to the node (0x8000: a first
person weapon's) */
struct effect_location_halo2
{
	short salt;
	short node_index;
	long next_index;
	struct transform_halo2 matrix;
};

/* K s_particle_system_datum (g_particle_system_pool, 0x54 each) */
struct particle_system_halo2
{
	short salt;
	short unknown02;
	real normalized_age;
	real inverse_lifetime;
	unsigned short flags; /* _particle_system_halo2_*_bit */
	unsigned short definition_index;
	long tag_index;
	long event_index;
	long effect_index;
	struct location_halo2 location;
	long source_location_index;
	real random[2];
	long first_location_index;
	long last_location_index;
	long next_index;
	long previous_index;
	long first_child_index;
	long last_child_index;
	unsigned long parent; /* an Xbox address, 0 for a root */
	long parent_particle_index;
	unsigned long color;
};

enum
{
	_particle_system_halo2_is_emitting_bit = 0,
	_particle_system_halo2_simulates_particles_bit = 3,
	_particle_system_halo2_stops_on_first_expiry_bit,
	_particle_system_halo2_persists_offscreen_bit,
	_particle_system_halo2_recycles_particles_bit,
	_particle_system_halo2_has_current_emission_bit = 8,
	_particle_system_halo2_has_previous_emission_bit,
	_particle_system_halo2_is_in_sky_bit,
};

/* what the effects have done, for the log and the tests */
struct effects_halo2_statistics
{
	long effects_created, effects_failed, effects_released;
	long events_started, parts_started, sounds_started, parts_waiting;
	long particle_systems_created, particle_systems_deleted, emission_steps;
	long effects_live, particle_systems_live;
};

/* ---------- prototypes/EFFECTS_HALO2.C */

/* the subsystem row's map callbacks: K effects_pools_make_valid @retail
0x175c10 (the effects' pools and K particle_pools_reset's), and K
effects_dispose_from_old_map @retail 0x175c70 (every effect released
here first) */
void effects_halo2_map_begin(void);
void effects_halo2_map_end(void);

/* K effects_advance_tick @retail 0x176e40: each effect a tick's seconds */
void effects_halo2_advance_tick(void);
/* K effects_advance_frame @retail 0x176f60 (the systems' part):
seconds of a frame */
void effects_halo2_advance_frame(real seconds);
/* K effects_delete_all @retail 0x175d70 */
void effects_halo2_delete_all(void);

/* K effect_new_from_parameters @retail 0x175fa0 with the caller's markers
in the world (no object); its index or NONE */
long effects_halo2_new_from_markers(long tag_index, struct effect_owner_halo2 const *owner, real scale_a, real scale_b,
	struct effect_marker_halo2 const *markers, long marker_count, boolean force);
/* K effect_start_at_object_position @retail 0x176780: an effect on an
object at its up and down markers and its model's; its index or NONE */
long effects_halo2_new_on_object(long tag_index, struct effect_owner_halo2 const *owner, long object_index, real scale_a,
	real scale_b);
/* K effect_new_from_impact @retail 0x1765e0 (no fallback marker) and the
impact markers of effect_new_from_parameters: the owner may be NULL; force
(K _effect_forces_creation_bit) lets a deterministic tag start; the
effect's index or NONE */
long effects_halo2_new_from_impact(real_point3d const *point, real_vector3d const *direction, real_vector3d const *normal,
	long tag_index, real scale_a, real scale_b, struct effect_owner_halo2 const *owner, boolean force);
/* K effect_restart_if_same_tag @retail 0x17b5d0 */
boolean effects_halo2_restart_if_same_tag(long effect_index, long tag_index);

/* K weapon_play_effect @retail 0x1039a0: an effe on the object that shows
the weapon, a snd! on the unit holding it; the effect's index or NONE */
long effects_halo2_weapon_play(long weapon_index, long holder_index, long tag_index, long effect_index, real scale_a,
	real scale_b);

struct effects_halo2_statistics const *effects_halo2_statistics(void);

/* shared with particles_halo2.c: the records by index (NULL if free), and
K particle_system_create @retail 0x173fd0, particle_system_link @retail
0x175070, particle_system_unlink @retail 0x175100 and
particle_system_destroy_tree @retail 0x174180 */
struct effect_halo2 *effect_halo2_get(long effect_index);
struct particle_system_halo2 *particle_system_halo2_get(long index);
struct effect_particle_system_definition_halo2;
long particle_system_halo2_create(struct effect_particle_system_definition_halo2 const *definition, long effect_index,
	long source_tag_index, short definition_index, long event_index);
void particle_system_halo2_link(long index, long *first_index, long *last_index);
void particle_system_halo2_unlink(long index, long *first_index, long *last_index);
void particle_system_halo2_destroy_tree(long index);

/* HALO_H2_ENGINE_EFFECT_CHECK: every effe, prt3, PRTM, pmov and weat tag
of the loaded map read with the definitions (their blocks in tag memory,
their references of their groups); one log line, the failures */
long effects_halo2_check_tags(void);

#endif
