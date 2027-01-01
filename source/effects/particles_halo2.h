/*
PARTICLES_HALO2.H

Halo 2's particles (kind 2, beside effects_halo2.c): a particle system's
locations, each location's emitters and each emitter's particles, in the
pools the subsystem table's "effects_pools_allocate" row made. The
emitters spawn from their shapes at their rates, the particles age and
move, the motion rules (pmov) change their velocity and spin, and a
particle can carry child systems of its own, as Kirk runs them.

Kirk's notice (K/include/effects/particle_records.h):
	Each particle system owns locations. Each location has emitters in
	g_particle_emitter_pool, each with a list of particles in
	g_particle_pool. An emitter definition in the system's tag sets
	emission, initial properties, motion rules and drawn properties.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/effects/particle_records.h, particle_locations.h,
particle_properties.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PARTICLES_HALO2_H
#define __PARTICLES_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "effects/effects_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

struct effect_particle_system_definition_halo2;

/* ---------- constants */

enum
{
	/* K particle_records.h: a particle's flags */
	PARTICLE_HALO2_DEAD_FLAG = 1,
	PARTICLE_HALO2_TOUCHES_SURFACE_FLAG = 2,
	PARTICLE_HALO2_CREATED_FLAG = 4,
	PARTICLE_HALO2_AT_REST_FLAG = 8,
	PARTICLE_HALO2_ON_FLOOR_FLAG = 0x10,
	PARTICLE_HALO2_FLAGS_MASK = 0x1FFF,
	PARTICLE_HALO2_COLLISION_COUNTDOWN_SHIFT = 13,
	PARTICLE_HALO2_COLLISION_COUNTDOWN_MASK = 0xE000,
	PARTICLE_HALO2_COLLISION_TEST_INTERVAL = 5,
	PARTICLE_HALO2_RANDOM_SEED_COUNT = 4,
};

/* ---------- structures */

/* K s_particle_datum (g_particle_pool, 0x40 each): in the world, or
relative to its emitter when the system moves with its effect */
struct particle_halo2
{
	short salt;
	unsigned short flags; /* PARTICLE_HALO2_*; the collision countdown in the top three bits */
	long next_index;
	real normalized_age;
	real inverse_lifetime; /* per second */
	real system_age_at_birth;
	unsigned short random_seeds[PARTICLE_HALO2_RANDOM_SEED_COUNT]; /* horizontal flip, sequence, property, mesh */
	real_point3d position;
	real_vector3d velocity; /* per second */
	real rotation_rate; /* turns per second */
	real rotation_phase; /* turns */
	unsigned long color;
};

/* K matrix3x3 */
struct rotation_halo2
{
	real_vector3d forward;
	real_vector3d left;
	real_vector3d up;
};

/* K s_particle_emitter_datum (g_particle_emitter_pool, 0x4C each) */
struct particle_emitter_halo2
{
	short salt;
	unsigned short particle_count;
	long first_particle_index;
	long next_index;
	real emission_accumulator; /* the part of a particle due and not made */
	struct rotation_halo2 rotation;
	real_point3d position;
	real_point3d previous_position;
};

/* K s_particle_location_datum (g_particle_location_pool, 0x34 each) */
struct particle_location_halo2
{
	short salt;
	unsigned char for_first_person;
	unsigned char random; /* 0..254 */
	long first_emitter_index;
	long last_emitter_index;
	long next_index;
	real_point3d position;
	real distance_fade; /* 1 seen, 0 too near or too far */
	real_point3d bounds_center;
	real bounds_radius;
	unsigned long last_visible_frame;
};

/* K s_particle_system_spawn: one emission step in seconds; location_index
the next location to move, NONE for a new one */
struct particle_system_spawn_halo2
{
	real elapsed_seconds;
	real step_seconds;
	long location_index;
};

/* what the particles have done, for the log and the tests */
struct particles_halo2_statistics
{
	long particles_born, particles_died, particles_live, births_failed;
	long emitters_live, locations_live, child_systems_created;
	long collisions, impact_effects, death_effects;
};

/* K s_particle_input_cache: the inputs worked out so far (mask), for a
system, location and particle (host pointers, never game state) */
struct particle_input_cache_halo2
{
	real values[PARTICLE_INPUT_HALO2_COUNT];
	unsigned long mask;
	struct particle_system_halo2 *system;
	struct particle_location_halo2 *location;
	struct particle_halo2 *particle;
};

/* K t_particle_draw_callback: a particle in world space, its emitter's
color (alpha, red, green, blue) and scale */
typedef void (*particle_halo2_draw_callback)(struct particle_halo2 *particle, struct particle_input_cache_halo2 *inputs,
	real_point3d const *position, real_vector3d const *velocity, real scale, real const *color, void *context);

/* ---------- prototypes/PARTICLES_HALO2.C */

/* K s_particle_system_datum::find_definition @retail 0x1751d0: the
definition the system was made from (an effect event's, or a parent
particle tag's for a child), NULL for another source */
struct effect_particle_system_definition_halo2 *particle_system_halo2_find_definition(
	struct particle_system_halo2 const *system);

/* K particle_system_emit_at_transform @retail 0x175270: one step at a
place; spawn->location_index moves to the next location */
void particle_system_halo2_emit_at_transform(struct particle_system_halo2 *system,
	struct particle_system_spawn_halo2 *spawn, struct transform_halo2 const *matrix, boolean for_first_person);
/* K particle_location_move_emitters (particle_emitter_transforms.cpp): a
location's emitters follow a moved place (systems in emitter space) */
void particle_location_halo2_move_emitters(long location_index, struct particle_system_halo2 *system,
	struct transform_halo2 const *matrix, boolean for_first_person);
/* K s_particle_system_datum::particle_system_set_tint @retail 0x175a80 */
void particle_system_halo2_set_tint(struct particle_system_halo2 *system, unsigned long light_color,
	unsigned long surface_color);
/* K particle_system_advance_tree @retail 0x174a30: FALSE when the system
(and its children) are done */
boolean particle_system_halo2_advance_tree(struct particle_system_halo2 *system, real dt);
/* K particle_system_clear_locations @retail 0x1753f0 */
void particle_system_halo2_clear_locations(struct particle_system_halo2 *system);
/* K particle_system_count_particles @retail 0x1753a0 */
long particle_system_halo2_count_particles(struct particle_system_halo2 const *system);

/* the camera that fades particles by distance (K g_camera_observer_cameras'
first user's view: ours, the render's camera when a frame is drawn, else
the first local player's eyes) */
void particles_halo2_view_set(real const *position, real const *forward, real const *up, real field_of_view_ratio);
/* K g_render_frame_number: the renderer advances it once a frame */
/* K camera_observer_is_near_point (unscaled): a local camera within
radius of the point (ours: particles_halo2.c's camera) */
boolean particles_halo2_camera_is_near_point(real_point3d const *point, real radius);
void particles_halo2_frame_advance(void);
unsigned long particles_halo2_frame_number(void);

/* the renderer's reads (render/particle_render_halo2.c; read-only hooks:
they change no record of the simulation) */
struct particle_halo2 *particle_halo2_get(long index);
struct particle_emitter_halo2 *particle_emitter_halo2_get(long index);
struct particle_location_halo2 *particle_location_halo2_get(long index);
long particle_systems_halo2_next_index(long index);
/* K particle_evaluate_scalar_property @retail 0x246cd0 and
particle_evaluate_color_property @retail 0x246d80 */
real particle_property_halo2_scalar(struct particle_property_halo2 const *property, real const *values);
void particle_property_halo2_color(struct particle_property_halo2 const *property, real const *values, real *rgb);
void particle_input_cache_halo2_clear(struct particle_input_cache_halo2 *cache);
/* K s_particle_input_cache::particle_inputs_ensure @retail 0x173c10 */
void particle_input_cache_halo2_ensure(struct particle_input_cache_halo2 *cache, unsigned long mask);
/* K particle_get_distance_fade @retail 0x249bb0 */
real particle_system_halo2_distance_fade(struct effect_particle_system_definition_halo2 const *definition, real distance);
/* K particle_location_visit_particles @retail 0x175610 */
void particle_location_halo2_visit_particles(struct particle_input_cache_halo2 *cache, struct particle_system_halo2 *system,
	struct particle_location_halo2 *location, particle_halo2_draw_callback callback, void *context);

struct particles_halo2_statistics const *particles_halo2_statistics(void);
/* HALO_H2_ENGINE_PARTICLE_TRACE: each live system's particle count and
the first particle's place, a line per system at the tick */
void particles_halo2_trace_tick(long tick);

#endif

#endif
