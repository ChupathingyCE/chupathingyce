/*
PLAYER_SPAWN_INFLUENCES_HALO2.H

Halo 2's spawn influences (player_spawn_influences_halo2.c): the places
that make the multiplayer spawn points near them more or less likely for a
player, each spawn point's score and the test that the player fits there.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/players/player_spawn_influences.h,
K/src/players/player_spawn_influences.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PLAYER_SPAWN_INFLUENCES_HALO2_H
#define __PLAYER_SPAWN_INFLUENCES_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

/* ---------- constants */

enum
{
	SPAWN_INFLUENCES_HALO2_LIMIT = 0x80, /* K k_maximum_spawn_influences */

	/* K e_spawn_influence_type */
	_spawn_influence_halo2_enemy = 0,
	_spawn_influence_halo2_teammate = 1,
	_spawn_influence_halo2_vehicle_with_enemy = 2,
	_spawn_influence_halo2_vehicle_without_enemy = 3,
	_spawn_influence_halo2_vehicle_without_bipeds = 4,
	_spawn_influence_halo2_ball_added_second = 5, /* Oddball adds both at each ball, 6 before 5 */
	_spawn_influence_halo2_ball_added_first = 6,
	_spawn_influence_halo2_death_marker = 10,
	SPAWN_INFLUENCE_HALO2_TYPE_COUNT = 12,
};

/* ---------- structures */

/* K s_spawn_influence */
struct spawn_influence_halo2
{
	real_point3d point;
	real inner_radius;
	real outer_radius;
	real upper_height;
	real lower_height;
	real weight;
};

/* K s_spawn_influence_list */
struct spawn_influence_halo2_list
{
	long count;
	struct spawn_influence_halo2 influences[SPAWN_INFLUENCES_HALO2_LIMIT];
};

/* ---------- prototypes/PLAYER_SPAWN_INFLUENCES_HALO2.C */

/* K game_engine_state_allocate's clearing of the settings */
void spawn_influences_halo2_clear(void);
/* K spawn_influences_initialize (@retail 0x23aea0): the types' reach and
weight from the multiplayer globals, then the scenario's overrides */
void spawn_influences_halo2_initialize(void);
/* K spawn_influences_collect (@retail 0x23bc40) */
void spawn_influences_halo2_collect(long player_index, struct spawn_influence_halo2_list *list);
/* K spawn_influence_add_by_type (@retail 0x23ba10): the type's radii and weight at the point */
void spawn_influence_halo2_add_by_type(long type, real_point3d const *point, struct spawn_influence_halo2_list *list);
/* K spawn_point_score (@retail 0x23ba90), deterministic: the influences'
weight plus a share of the random weight, the seed stepped */
real spawn_point_halo2_score(real_point3d const *point, struct spawn_influence_halo2_list *list, unsigned long *seed);
/* K spawn_point_has_room (@retail 0x23bb70): the biped's first pill just
above the point touches no living biped (no biped tag: room) */
boolean spawn_point_halo2_has_room(long tag_index, real_point3d const *position);
/* (ours, for the log) the settings in use */
void spawn_influences_halo2_describe(void (*print)(char const *format, ...));

#endif

#endif
