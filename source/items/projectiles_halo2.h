/*
PROJECTILES_HALO2.H

Halo 2's projectiles (kind 1, beside projectiles.c): the shots a weapon's
barrel makes, the projectile object and its flight. Halo 1's
projectiles.c is untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/weapons/weapons.cpp
(weapon_barrel_create_projectiles), K/src/weapons/projectiles.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PROJECTILES_HALO2_H
#define __PROJECTILES_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "objects/objects_halo2.h"

/* ---------- prototypes/PROJECTILES_HALO2.C */

/* the projectile type's creation (K projectile_initialize @retail 0xf8200)
and its tick (K projectile_on_simulation_tick @retail 0xf8de0) */
boolean projectile_halo2_create(long projectile_index, struct object_halo2_placement const *placement);
boolean projectile_halo2_update(long projectile_index);

/* K weapon_barrel_create_projectiles (weapons.cpp @retail 0x104150): the
barrel's queued shot made into projectiles; barrel_blend is the weight of
the alternate spread and damage */
void projectile_halo2_create_from_barrel(long weapon_index, short barrel_index, real barrel_blend);

/* K random_vector_in_cone (random_numbers.cpp @retail 0x146320): the
direction turned a random angle between the two (radians) about a random
axis across it, from the seed */
/* K random_unit_vector (random_numbers.cpp @retail 0x1462e0): one of the
table's unit vectors, by the seed */
void projectile_halo2_random_unit_vector(unsigned int *seed, real_vector3d *result);
/* K projectile_apply_impulse (@retail 0xfa820) */
void projectile_halo2_apply_impulse(long projectile_index, real_vector3d const *impulse);
void projectile_halo2_random_vector_in_cone(unsigned int *seed, real_vector3d *direction, real minimum_angle,
	real maximum_angle);

/* how many shots were made and how many waited for a system that isn't
here (ours, for the headless log and the tests) */
void projectiles_halo2_statistics(long *shots, long *waiting);
/* K projectile_get_function_value (@retail 0xfbe70), the projectile's
named values (object_functions_halo2.c) */
boolean projectile_halo2_query_function_value(long projectile_index, long name, real *value, boolean *active);
/* the AI's test of a projectile as a hazard (K clump_score_prop_candidate) */
boolean projectile_halo2_is_ai_hazard(long projectile_index);
/* the hits so far on objects and on the level (ours, for the tests) */
void projectiles_halo2_hit_counts(long *object_hits, long *level_hits);
/* the impact effects and sounds the shots' hits started, for the tests */
void projectiles_halo2_impact_counts(long *effects, long *sounds);

#endif

#endif
