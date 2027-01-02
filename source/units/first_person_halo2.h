/*
FIRST_PERSON_HALO2.H

Halo 2's first-person arms and weapons: each local user's two weapon
slots, their animation graphs' poses, and the models the view draws for
the unit it looks through (the arms, each held weapon, the body).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/include/cameras/first_person_storage.h,
first_person_render_models.h; K/src/cameras/first_person_users.cpp,
first_person_user_unit.cpp; K/src/animation/animation_graph_lookups.cpp
(animation_graph_map_model_nodes, animation_graph_build_node_matrices).

Ours: the users' state is this module's, not the game state's block (K
keeps it in the game state); it ticks only while a first-person view is
drawn (first_person_halo2_enable). The shared simulation is the same with
or without it: its graphs' variants draw from the machine's own seed, as
K's do (their states have no fixed seed). Not yet: sway, recoil, the movement, charge,
aiming and ammunition overlays, the arms' grip on the weapon, the random
idle (it draws from the local seed), sounds, the offhand's mirroring and
the weapon states' animations (K first_person_weapon_play_state).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __FIRST_PERSON_HALO2_H
#define __FIRST_PERSON_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

/* ---------- constants */

enum
{
	/* K MAXIMUM_FIRST_PERSON_USERS, _WEAPONS, _NODES */
	FIRST_PERSON_HALO2_USER_LIMIT = 4,
	FIRST_PERSON_HALO2_WEAPON_LIMIT = 2,
	FIRST_PERSON_HALO2_NODE_LIMIT = 64,
	/* K k_first_person_model_limit */
	FIRST_PERSON_HALO2_MODEL_LIMIT = 4,
	/* K k_body_render_flags, k_arms_and_weapon_render_flags: bit 0 draws
	the model with a reduced depth range */
	FIRST_PERSON_HALO2_BODY_FLAGS = 0,
	FIRST_PERSON_HALO2_FOREGROUND_FLAGS = 1,
};

/* ---------- structures */

/* K s_first_person_model: one model to draw, its nodes in the world */
struct first_person_halo2_model
{
	long render_model_index;
	long object_index; /* the object that supplies it (its lighting) */
	long render_flags;
	real_matrix4x3 nodes[FIRST_PERSON_HALO2_NODE_LIMIT];
};

/* ---------- prototypes/FIRST_PERSON_HALO2.C */

/* (ours) the users tick and the view draws them only while enabled */
void first_person_halo2_enable(boolean enabled);
boolean first_person_halo2_enabled(void);
/* K first_person_users_reset_all (@retail 0x165ce5): every user detached */
void first_person_halo2_reset_all(void);
/* K first_person_users_tick_all (@retail 0x165dc1) */
void first_person_halo2_tick_all(void);
/* K camera_apply_player_look (unit_cameras.cpp @retail 0x23c110) and
camera_build_first_person_command (@retail 0x23bd70): the local user's
view from its unit's eyes along its view angles, and the field of view;
FALSE without a unit (ours: on foot only, unzoomed) */
boolean first_person_halo2_view(long user_index, real position[3], real forward[3], real up[3], real *field_of_view);
/* K first_person_weapons_get_models (@retail 0x165f16): the models of the
user's view of the unit from the camera (position, forward, up), the count */
long first_person_halo2_get_models(long user_index, long unit_index, real const position[3], real const forward[3],
	real const up[3], long maximum_count, struct first_person_halo2_model *models);
/* K e_held_weapon_view_state (first_person_users.h): the states a weapon
or unit gives the first-person view (those handled so far) */
enum
{
	_first_person_halo2_state_idle = 0,
	_first_person_halo2_state_fire_0 = 1,
	_first_person_halo2_state_fire_1 = 2,
	_first_person_halo2_state_failed_shot_0 = 3,
	_first_person_halo2_state_failed_shot_1 = 4,
};
/* K weapon_notify_player_view (weapons.cpp @retail) and
first_person_weapon_play_state (@retail 0x168896): the weapon's state in
the view of the local user who holds it (ours: the animation only; K
first_person_weapon_apply_state's unit requests and fire blend ticks, the
game's, not yet) */
void first_person_halo2_weapon_state(long weapon_index, long state);
/* the unit of a local user's player, or NONE */
long first_person_halo2_user_unit(long user_index);

#endif

#endif
