/*
AI_GRENADES_HALO2.C

Halo 2's AI grenades (ai_halo2.h): an actor plans a throw at a target
(actor_plan_grenade_throw: a throw animation, a target in range, no friend
near the blast, and a clear arc), which gives it a second to ask its unit
for the throw (the weapon fire's grenade attempt); at the release the unit
asks the actor for the launch (actor_get_grenade_launch_velocity), which
can follow a moving target. The combat trigger _behavior_infantry_grenade
starts plans by chance after the cooldown.

What is ours until Kirk's pieces come, each marked in the code: the
difficulty and the skulls (campaign modifiers) count as 1 and off; the
traces meet the level only (objects come with the object traces); the
dialogue lines come with the dialogue; there are no swarms.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/ai/actor_grenade_preparation.cpp in its order, with
K/src/ai/actor_targeting.cpp (the trajectory, the target, the blast area,
the release), K/src/ai/ai_projectile_clearance.cpp, K/src/ai/ai.cpp
(the friendly-fire capsules), K/src/ai/character_tag_accessors.cpp,
K/src/ai/actor_firing_patterns.cpp (actor_try_set_grenade_target),
K/src/ai/actor_state_and_controls.cpp (actor_request_grenade_throw),
K/src/ai/behaviors/actor_behavior_rally.cpp (the infantry grenade
trigger), K/src/characters/bipeds.cpp (biped_get_collision_capsule) and
K/src/base/math/quaternion_and_segment_math.cpp; each function cites its
original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "game/players_halo2.h"
#include "items/projectiles_halo2.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "tag_files/tag_groups.h"
#include "units/bipeds_halo2.h"
#include "units/unit_animation_halo2.h"
#include "units/units_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/globals_definitions_halo2.h"
#include "../../port/common/halo2/definitions/object_definitions_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

#define AI_GRENADES_HALO2_EPSILON 0.0001f
/* K k_clump_outer_radius (ai_clumps.h) */
#define AI_GRENADES_HALO2_CLUMP_OUTER_RADIUS 6.0f
/* K actor_targeting.cpp */
#define AI_GRENADES_HALO2_RETRY_SPEED_INCREMENT 0.01f
#define AI_GRENADES_HALO2_TRACKING_HEIGHT 0.2f
#define AI_GRENADES_HALO2_SIDEWAYS_ROTATION_SCALE 0.5f
#define AI_GRENADES_HALO2_COSINE_30_DEGREES 0.8660254f
/* K ai_projectile_clearance.cpp */
#define AI_GRENADES_HALO2_TESTED_FLIGHT_FRACTION 0.9f
#define AI_GRENADES_HALO2_PROJECTILE_STEP_SECONDS 0.2f
/* K k_friendly_fire_capsule_margin (ai.cpp) */
#define AI_GRENADES_HALO2_CAPSULE_MARGIN 0.15f

enum
{
	/* K k_maximum_friendly_fire_capsules, and room for the players K
	appends past it */
	AI_GRENADES_HALO2_MAXIMUM_CAPSULES = 16,
	AI_GRENADES_HALO2_CAPSULE_ROOM = AI_GRENADES_HALO2_MAXIMUM_CAPSULES + 16,
	/* K s_biped_physics flags: the shape centered, a sphere */
	_ai_grenades_halo2_centered_shape_bit = 0,
	_ai_grenades_halo2_sphere_bit = 1,
	/* K e_actor_radius_filter */
	_ai_grenades_halo2_radius_all = 2,
};

/* ---------- structures */

/* K s_ai_capsule_view (ai.h) */
struct ai_grenades_halo2_capsule
{
	real_point3d center;
	real_vector3d axis;
	real radius;
	boolean is_sphere;
	long prop_ref_index;
	long object_index;
};

/* ---------- private code: math */

static real ai_grenades_halo2_dot_reversed(
	real_vector3d const *a,
	real_vector3d const *b)
{
	return a->k * b->k + a->j * b->j + a->i * b->i;
}

static real ai_grenades_halo2_clamp_fraction(
	real fraction)
{
	return fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction);
}

static void ai_grenades_halo2_cross(
	real_vector3d const *a,
	real_vector3d const *b,
	real_vector3d *out)
{
	out->i = a->j * b->k - b->j * a->k;
	out->j = a->k * b->i - a->i * b->k;
	out->k = b->j * a->i - a->j * b->i;
}

static void ai_grenades_halo2_point_at(
	real_point3d const *origin,
	real_vector3d const *direction,
	real fraction,
	real_point3d *out)
{
	out->x = direction->i * fraction + origin->x;
	out->y = direction->j * fraction + origin->y;
	out->z = direction->k * fraction + origin->z;
}

/* K segment_intersects_sphere (quaternion_and_segment_math.cpp) */
static boolean ai_grenades_halo2_segment_intersects_sphere(
	real_point3d const *start,
	real_vector3d const *displacement,
	real_point3d const *center,
	real radius)
{
	real_vector3d delta;
	real c, b, length_squared, discriminant, t;

	delta.i = start->x - center->x;
	delta.j = start->y - center->y;
	delta.k = start->z - center->z;
	c = ai_grenades_halo2_dot_reversed(&delta, &delta) - radius * radius;
	if (c < 0.0f)
		return TRUE;
	b = ai_grenades_halo2_dot_reversed(&delta, displacement);
	if (b >= 0.0f)
		return FALSE;
	length_squared = ai_grenades_halo2_dot_reversed(displacement, displacement);
	discriminant = b * b - length_squared * c;
	if (discriminant <= 0.0f)
		return FALSE;
	/* the entry's fraction must fall within the segment */
	t = (-b - (real)sqrt(discriminant)) / length_squared;
	return t <= 1.0f;
}

/* K parallel_segments_get_fractions (quaternion_and_segment_math.cpp) */
static void ai_grenades_halo2_parallel_fractions(
	real_vector3d const *first,
	real_vector3d const *second,
	real_vector3d const *delta,
	real *first_fraction,
	real *second_fraction)
{
	real vector_dot = ai_grenades_halo2_dot_reversed(first, second);
	real first_squared = first->j * first->j + first->k * first->k + first->i * first->i;
	real second_squared = second->j * second->j + second->k * second->k + second->i * second->i;

	if (first_squared > AI_GRENADES_HALO2_EPSILON)
	{
		real inverse = 1.0f / first_squared;
		real start = ai_grenades_halo2_dot_reversed(first, delta) * inverse;
		real end = vector_dot * inverse + start;

		*first_fraction = (ai_grenades_halo2_clamp_fraction(start) + ai_grenades_halo2_clamp_fraction(end)) * 0.5f;
	}
	else
	{
		*first_fraction = 0.0f;
	}
	if (second_squared > AI_GRENADES_HALO2_EPSILON)
	{
		real inverse = 1.0f / second_squared;
		real start = 0.0f - ai_grenades_halo2_dot_reversed(second, delta) * inverse;
		real end = vector_dot * inverse + start;

		*second_fraction = (ai_grenades_halo2_clamp_fraction(start) + ai_grenades_halo2_clamp_fraction(end)) * 0.5f;
	}
	else
	{
		*second_fraction = 0.0f;
	}
}

/* K segments_are_within_radius (quaternion_and_segment_math.cpp @retail
0x11ea30): the two segments come within the radius */
static boolean ai_grenades_halo2_segments_within_radius(
	real_point3d const *first_start,
	real_vector3d const *first_vector,
	real_point3d const *second_start,
	real_vector3d const *second_vector,
	real radius)
{
	real_vector3d delta, normal, difference;
	real_point3d first_point, second_point;
	real normal_squared, first_fraction, second_fraction;

	delta.i = second_start->x - first_start->x;
	delta.j = second_start->y - first_start->y;
	delta.k = second_start->z - first_start->z;
	ai_grenades_halo2_cross(first_vector, second_vector, &normal);
	normal_squared = ai_grenades_halo2_dot_reversed(&normal, &normal);
	if (!(fabs(normal_squared) < AI_GRENADES_HALO2_EPSILON))
	{
		real inverse = 1.0f / normal_squared;
		real_vector3d first_cross, second_cross;
		boolean first_outside, second_outside;

		normal.i *= inverse;
		normal.j *= inverse;
		normal.k *= inverse;
		ai_grenades_halo2_cross(&delta, second_vector, &first_cross);
		first_fraction = ai_grenades_halo2_dot_reversed(&first_cross, &normal);
		ai_grenades_halo2_cross(&delta, first_vector, &second_cross);
		second_fraction = ai_grenades_halo2_dot_reversed(&second_cross, &normal);
		first_outside = first_fraction < 0.0f || first_fraction > 1.0f;
		second_outside = second_fraction < 0.0f || second_fraction > 1.0f;
		if (first_outside || second_outside)
		{
			real_point3d first_end, second_end;

			if (first_outside)
				ai_grenades_halo2_point_at(first_start, first_vector, first_fraction < 0.0f ? 0.0f : 1.0f, &first_end);
			if (second_outside)
				ai_grenades_halo2_point_at(second_start, second_vector, second_fraction < 0.0f ? 0.0f : 1.0f, &second_end);
			return (first_outside && ai_grenades_halo2_segment_intersects_sphere(second_start, second_vector, &first_end, radius)) ||
				(second_outside && ai_grenades_halo2_segment_intersects_sphere(first_start, first_vector, &second_end, radius));
		}
	}
	else
	{
		ai_grenades_halo2_parallel_fractions(first_vector, second_vector, &delta, &first_fraction, &second_fraction);
	}
	ai_grenades_halo2_point_at(first_start, first_vector, first_fraction, &first_point);
	ai_grenades_halo2_point_at(second_start, second_vector, second_fraction, &second_point);
	difference.i = second_point.x - first_point.x;
	difference.j = second_point.y - first_point.y;
	difference.k = second_point.z - first_point.z;
	return ai_grenades_halo2_dot_reversed(&difference, &difference) <= radius * radius;
}

/* K normalize2d: length one and the old length; a vector shorter than
0.0001 is left alone with zero */
static real ai_grenades_halo2_normalize2d(
	real *x,
	real *y)
{
	real length = (real)sqrt(*x * *x + *y * *y);

	if (fabs(length) < AI_GRENADES_HALO2_EPSILON)
		return 0.0f;
	*x /= length;
	*y /= length;
	return length;
}

/* ---------- private code: the AI's state */

static struct ai_globals_halo2 *ai_grenades_halo2_globals(void)
{
	return (struct ai_globals_halo2 *)main_halo2_storage.ai_globals;
}

static long ai_grenades_halo2_game_time(void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time ? time->game_time : 0;
}

/* K team_is_enemy (slot_handler.h) */
static boolean ai_grenades_halo2_team_is_enemy(short team_a, short team_b)
{
	if (team_a == NONE || team_b == NONE)
		return TRUE;
	return game_allegiances_halo2_team_hostile(team_a, team_b);
}

/* the next clump while the AI is active (K clump_datum_walk_next) */
static long ai_grenades_halo2_next_clump(long clump_index)
{
	struct ai_globals_halo2 *globals = ai_grenades_halo2_globals();
	struct data_halo2_array *clumps = main_halo2_storage.clumps;

	if (!globals || !globals->active || !clumps || !clumps->valid)
		return NONE;
	return data_halo2_next_index(clumps, clump_index);
}

/* K clump_next_member over the members' links */
static long ai_grenades_halo2_next_member(long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	return actor ? actor->next_clump_actor_index : NONE;
}

static long ai_grenades_halo2_next_player(long player_index)
{
	struct data_halo2_array *players = main_halo2_storage.players;

	return players && players->valid ? data_halo2_next_index(players, player_index) : NONE;
}

/* ---------- private code: the character */

/* K character_grenade_settings_get (character_tag_accessors.cpp @retail
0x1e53e0): the character's settings for the type, or its parents' */
static struct character_grenade_halo2 *ai_grenades_halo2_character_settings(
	long character_index,
	short grenade_type)
{
	long depth;

	for (depth = 0; character_index != NONE && depth < 16; depth++)
	{
		struct character_definition_halo2 *character = tag_get(CHARACTER_HALO2_GROUP_TAG, character_index);
		short i;

		if (!character)
			return NULL;
		for (i = 0; i < character->grenades.count; i++)
		{
			struct character_grenade_halo2 *entry = TAG_BLOCK_HALO2_GET((struct tag_block_halo2 const *)&character->grenades, i,
				struct character_grenade_halo2);

			if (entry && entry->grenade_type == grenade_type)
				return entry;
		}
		character_index = character->parent_index;
	}
	return NULL;
}

/* K actor_get_current_grenade_settings (@retail 0x1e5380): the rules for
the grenade type the unit has selected */
static struct character_grenade_halo2 *ai_grenades_halo2_current_settings(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct unit_halo2 const *unit = actor && actor->unit_index != NONE ? unit_halo2_get(actor->unit_index) : NULL;

	if (!unit || unit->current_grenade_index == NONE)
		return NULL;
	return ai_grenades_halo2_character_settings(actor->character_index, unit->current_grenade_index);
}

/* ---------- private code: the trajectory */

/* the projectile a grenade type throws (K grenade_type_entry_get,
grenade_type_projectile_index) */
static long ai_grenades_halo2_projectile_definition(
	short grenade_type)
{
	struct unit_action_grenade_halo2 const *grenade = unit_halo2_grenade_definition(grenade_type);

	return grenade && grenade->projectile_tag_index != NONE ? grenade->projectile_tag_index : NONE;
}

/* K actor_solve_grenade_trajectory (actor_targeting.cpp @retail 0x1ff200):
the launch from origin to target at the speed, TRUE for an arc or straight
aim; a failed first try with a minimum speed below the speed tries again
just above that minimum. The gravity is the projectile's unless the aim was
straight */
static boolean ai_grenades_halo2_solve_trajectory(
	short grenade_type,
	real_point3d const *origin,
	real speed,
	real_point3d const *target,
	real const *time_scale,
	boolean high_arc,
	real_vector3d *direction,
	real *speed_out,
	real *flight_time_out,
	real_vector3d *velocity,
	real *gravity)
{
	long definition_index = ai_grenades_halo2_projectile_definition(grenade_type);
	real minimum_speed = 0.0f;
	boolean linear = FALSE;

	if (definition_index == NONE)
		return FALSE;
	if (!projectile_halo2_solve_launch_trajectory(definition_index, &speed, origin, target, &minimum_speed, time_scale,
			NULL, high_arc, direction, speed_out, flight_time_out, NULL, &linear))
	{
		real retry;

		if (!(minimum_speed > 0.0f && speed > minimum_speed))
			return FALSE;
		retry = minimum_speed + AI_GRENADES_HALO2_RETRY_SPEED_INCREMENT;
		if (!projectile_halo2_solve_launch_trajectory(definition_index, &retry, origin, target, NULL, time_scale, NULL,
				high_arc, direction, speed_out, flight_time_out, NULL, &linear))
			return FALSE;
	}
	if (velocity)
	{
		velocity->i = direction->i * *speed_out;
		velocity->j = direction->j * *speed_out;
		velocity->k = direction->k * *speed_out;
	}
	if (gravity)
		*gravity = linear ? 0.0f : projectile_halo2_get_gravity(definition_index);
	return TRUE;
}

/* K actor_is_grenade_target_valid (actor_targeting.cpp @retail 0x1ff6c0):
the point strictly inside the grenade's range, and a prop (if any) a living
hostile perceived or just lost, or remembered with its last position not
yet checked; a valid prop gives its vehicle */
static boolean ai_grenades_halo2_target_is_valid(
	long actor_index,
	long prop_ref_index,
	real_point3d const *point,
	long *target_vehicle_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_grenade_halo2 *ranges = ai_grenades_halo2_current_settings(actor_index);
	real_vector3d delta;
	real distance;

	if (!ranges)
		return FALSE;
	delta.i = point->x - actor->position.x;
	delta.j = point->y - actor->position.y;
	delta.k = point->z - actor->position.z;
	distance = (real)sqrt(delta.j * delta.j + delta.k * delta.k + delta.i * delta.i);
	if (!(distance > ranges->minimum_distance && ranges->maximum_distance > distance))
		return FALSE;
	if (prop_ref_index != NONE)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
		struct ai_observation_halo2 *observation = ai_actors_halo2_observe(prop_ref_index);
		struct ai_prop_halo2 *prop = reference ? ai_prop_halo2_get(reference->prop_index) : NULL;
		boolean unchecked = FALSE;

		if (!reference || !observation || !prop)
			return FALSE;
		/* K prop_has_unchecked_position (actor_props.cpp @retail 0x25d970) */
		if (reference->state >= _prop_halo2_remembered && reference->tracking_index != NONE)
		{
			struct ai_prop_tracking_halo2 *tracking = ai_props_halo2_tracking_get(reference->tracking_index);

			unchecked = tracking && !tracking->view.is_last_position_checked;
		}
		if (!(prop->is_hostile && !observation->has_depleted_body &&
				((reference->state >= _prop_halo2_perceived && reference->state <= _prop_halo2_just_lost) || unchecked)))
			return FALSE;
		*target_vehicle_index = observation->vehicle_index;
	}
	return TRUE;
}

/* K actor_is_blast_area_safe (actor_targeting.cpp @retail 0x1ff7d0) over K
actor_radius_iterator_initialize (@retail 0x1e4770) and
actor_find_next_nearby (@retail 0x1e47d0): no teammate or other nonhostile
actor or player inside the friendly radius; the enemies inside the enemy
radius counted. (No swarms: an actor counts one) */
static boolean ai_grenades_halo2_blast_area_is_safe(
	long actor_index,
	real_point3d const *point,
	real enemy_radius,
	real friendly_radius,
	short *count_out)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	real radius = enemy_radius > friendly_radius ? enemy_radius : friendly_radius;
	real enemy_squared = enemy_radius * enemy_radius, friendly_squared = friendly_radius * friendly_radius;
	boolean result = TRUE;
	short count = 0;
	long clump_index, player_index;

	for (clump_index = ai_grenades_halo2_next_clump(NONE); result && clump_index != NONE;
		clump_index = ai_grenades_halo2_next_clump(clump_index))
	{
		struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
		real_vector3d delta;
		long member;

		delta.i = clump->center.x - point->x;
		delta.j = clump->center.y - point->y;
		delta.k = clump->center.z - point->z;
		if (!((real)sqrt(delta.i * delta.i + delta.j * delta.j + delta.k * delta.k) < radius + AI_GRENADES_HALO2_CLUMP_OUTER_RADIUS))
			continue;
		for (member = clump->first_actor_index; member != NONE; member = ai_grenades_halo2_next_member(member))
		{
			struct actor_halo2 *other = actor_halo2_get(member);
			real squared;

			if (!other)
				break;
			delta.i = point->x - other->position.x;
			delta.j = point->y - other->position.y;
			delta.k = point->z - other->position.z;
			squared = delta.i * delta.i + delta.j * delta.j + delta.k * delta.k;
			if (!(squared < radius * radius))
				continue;
			if (actor->team != other->team && game_allegiances_halo2_team_hostile(actor->team, other->team))
			{
				if (enemy_squared > squared)
					count++;
			}
			else if (friendly_squared > squared)
			{
				result = FALSE;
				break;
			}
		}
	}
	for (player_index = result ? ai_grenades_halo2_next_player(NONE) : NONE; player_index != NONE;
		player_index = ai_grenades_halo2_next_player(player_index))
	{
		struct player_halo2 *player = player_halo2_get(player_index);
		struct object_halo2 const *object = player && player->unit_index != NONE ? object_halo2_get(player->unit_index) : NULL;
		real_vector3d delta;
		real squared;

		if (!object)
			continue;
		delta.i = object->bounds_center.x - point->x;
		delta.j = object->bounds_center.y - point->y;
		delta.k = object->bounds_center.z - point->z;
		squared = delta.k * delta.k + delta.j * delta.j + delta.i * delta.i;
		if (actor->team != AI_HALO2_PLAYER_TEAM && ai_grenades_halo2_team_is_enemy(actor->team, AI_HALO2_PLAYER_TEAM))
		{
			if (enemy_squared > squared)
				count++;
		}
		else if (friendly_squared > squared)
		{
			result = FALSE;
			break;
		}
	}
	if (count_out)
		*count_out = count;
	return result;
}

/* ---------- private code: the friendly-fire test */

/* K biped_get_collision_capsule (bipeds.cpp @retail 0xdf5f0): the pill's
lower center, its height between the sphere centers, and its radius */
static void ai_grenades_halo2_biped_capsule(
	long object_index,
	real_point3d *center,
	real *height,
	real *radius)
{
	struct unit_halo2 const *biped = unit_halo2_get(object_index);
	struct biped_definition_halo2 const *definition = biped ?
		tag_get(BIPED_DEFINITION_HALO2_GROUP_TAG, biped->object.definition_index) : NULL;
	struct biped_physics_halo2 const *physics = definition ? &definition->biped.physics : NULL;

	object_halo2_world_position(object_index, center);
	*height = 0.0f;
	*radius = 0.0f;
	if (!physics)
		return;
	if (!((physics->flags >> _ai_grenades_halo2_centered_shape_bit) & 1))
		center->z += physics->radius;
	*radius = physics->radius;
	if (!((physics->flags >> _ai_grenades_halo2_sphere_bit) & 1))
		*height = (physics->height_crouching - physics->height_standing) * biped->crouch + physics->height_standing -
			physics->radius * 2.0f;
}

/* K ai_build_biped_capsule (ai.cpp @retail 0x1c8940) */
static void ai_grenades_halo2_build_capsule(
	long prop_ref_index,
	long object_index,
	struct ai_grenades_halo2_capsule *capsule)
{
	real height, radius;

	ai_grenades_halo2_biped_capsule(object_index, &capsule->center, &height, &radius);
	capsule->is_sphere = height == 0.0f;
	capsule->axis.i = 0.0f;
	capsule->axis.j = 0.0f;
	capsule->axis.k = height;
	capsule->radius = radius + AI_GRENADES_HALO2_CAPSULE_MARGIN;
	capsule->prop_ref_index = prop_ref_index;
	capsule->object_index = object_index;
}

static boolean ai_grenades_halo2_is_biped(long object_index)
{
	struct object_halo2_header const *header = object_index != NONE ? object_halo2_header_get(object_index) : NULL;

	return header && header->type == _object_halo2_biped;
}

/* K ai_collect_friendly_fire_capsules (ai.cpp @retail 0x1c89b0): the
other clump members on foot, the perceived nonhostile living bipeds on
foot, up to the limit; then, unless players are enemies, every player
biped outside the actor's vehicle. (Ours: a player's capsule carries no
prop reference; nothing here reads it) */
static short ai_grenades_halo2_collect_capsules(
	long actor_index,
	short maximum_count,
	struct ai_grenades_halo2_capsule *capsules)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	long count = 0, member, prop_ref_index, player_index;

	if (actor->clump_index != NONE)
	{
		struct ai_clump_halo2 *clump = ai_clump_halo2_get(actor->clump_index);

		for (member = clump ? clump->first_actor_index : NONE; member != NONE; member = ai_grenades_halo2_next_member(member))
		{
			struct actor_halo2 *other = actor_halo2_get(member);

			if (!other)
				break;
			if (member != actor_index && (short)count < maximum_count && other->unit_index != NONE &&
				other->vehicle_index == NONE && ai_grenades_halo2_is_biped(other->unit_index))
			{
				ai_grenades_halo2_build_capsule(NONE, other->unit_index, &capsules[count++]);
			}
		}
	}
	for (prop_ref_index = actor_halo2_get(actor_index)->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
		struct ai_prop_halo2 *prop = reference ? ai_prop_halo2_get(reference->prop_index) : NULL;
		struct ai_observation_halo2 *state = reference ? ai_actors_halo2_observe(prop_ref_index) : NULL;

		if (!reference)
			break;
		if (prop && state && !prop->is_hostile && !state->has_depleted_body && reference->state == _prop_halo2_perceived &&
			state->vehicle_index == NONE && ai_grenades_halo2_is_biped(reference->object_index) &&
			(short)count < maximum_count)
		{
			ai_grenades_halo2_build_capsule(prop_ref_index, reference->object_index, &capsules[count++]);
		}
		prop_ref_index = reference->next_index;
	}
	actor = actor_halo2_get(actor_index);
	if (!ai_grenades_halo2_team_is_enemy(actor->team, AI_HALO2_PLAYER_TEAM))
	{
		for (player_index = ai_grenades_halo2_next_player(NONE); player_index != NONE;
			player_index = ai_grenades_halo2_next_player(player_index))
		{
			struct player_halo2 *player = player_halo2_get(player_index);
			long object_index = player ? player->unit_index : NONE;
			struct object_halo2 const *object;

			if (object_index == NONE || !ai_grenades_halo2_is_biped(object_index) || count >= AI_GRENADES_HALO2_CAPSULE_ROOM)
				continue;
			object = object_halo2_get(object_index);
			if (object->parent_index != NONE)
			{
				long parent = object->parent_index, controlling = parent;

				/* K object_get_controlling_parent (object_search.cpp @retail
				0xbaf40): past the parents the model variant made */
				while (controlling != NONE &&
					((object_halo2_get(controlling)->object_flags >> _object_halo2_variant_child_bit) & 1))
					controlling = object_halo2_get(controlling)->parent_index;
				if (controlling != NONE && object_halo2_header_get(controlling)->type == _object_halo2_vehicle)
					parent = controlling;
				if (parent == actor->vehicle_index)
					continue;
			}
			ai_grenades_halo2_build_capsule(NONE, object_index, &capsules[count++]);
		}
	}
	return (short)count;
}

/* K ai_projectile_path_is_clear (ai_projectile_clearance.cpp @retail
0x1c9290): the first 90% of the flight, in straight steps of at most a
fifth of a second, meets nothing and passes no friendly biped's capsule.
(Ours until the object traces: the trace meets the level only, so the
ignored object and the vehicles can't be met) */
static boolean ai_grenades_halo2_path_is_clear(
	long actor_index,
	real_point3d const *origin,
	real_vector3d const *velocity,
	real flight_time,
	real gravity,
	long ignored_object_index,
	boolean ignore_vehicles)
{
	struct ai_grenades_halo2_capsule capsules[AI_GRENADES_HALO2_CAPSULE_ROOM];
	short capsule_count = ai_grenades_halo2_collect_capsules(actor_index, AI_GRENADES_HALO2_MAXIMUM_CAPSULES, capsules);
	real_point3d position = *origin;
	real_vector3d current_velocity = *velocity;
	real step_start = 0.0f, step_end;
	boolean is_clear;

	(void)ignore_vehicles;
	flight_time *= AI_GRENADES_HALO2_TESTED_FLIGHT_FRACTION;
	step_end = flight_time < AI_GRENADES_HALO2_PROJECTILE_STEP_SECONDS ? flight_time : AI_GRENADES_HALO2_PROJECTILE_STEP_SECONDS;
	do
	{
		struct collision_halo2_result collision;
		real_point3d next;
		real_vector3d step;
		real elapsed = step_end - step_start;
		short i;

		/* K ai_projectile_predict_position */
		next.x = current_velocity.i * elapsed + position.x;
		next.y = current_velocity.j * elapsed + position.y;
		next.z = current_velocity.k * elapsed + position.z;
		next.z = (elapsed - 0.0f) * (elapsed - 0.0f) * gravity * 0.5f + next.z;
		step.i = next.x - position.x;
		step.j = next.y - position.y;
		step.k = next.z - position.z;
		memset(&collision, 0, sizeof(collision));
		ai_halo2_statistics()->grenade_path_traces++;
		is_clear = !collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK |
			COLLISION_HALO2_LEAVING_SOLID_FLAG | COLLISION_HALO2_ANY_HIT_FLAG, &position, &step, ignored_object_index, &collision);
		if (!is_clear)
			break;
		for (i = 0; i < capsule_count; i++)
		{
			if (ai_grenades_halo2_segments_within_radius(&position, &step, &capsules[i].center, &capsules[i].axis,
					capsules[i].radius))
			{
				ai_halo2_statistics()->grenade_friendly_fire_blocks++;
				return FALSE;
			}
		}
		current_velocity.k += elapsed * gravity;
		position = next;
		step_start = step_end;
		step_end += AI_GRENADES_HALO2_PROJECTILE_STEP_SECONDS;
		if (step_end > flight_time)
			step_end = flight_time;
	} while (flight_time > step_start);
	return is_clear;
}

/* ---------- private code: actor_grenade_preparation.cpp */

/* K actor_prepare_grenade_throw (@retail 0x1ffa30): a clear low arc from
the head saved as the throw, with a second to attempt it */
static boolean ai_grenades_halo2_prepare_throw(
	struct path_node_position_halo2 const *target_point,
	long actor_index,
	long prop_ref_index,
	long target_vehicle_index,
	boolean tracks_target)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_grenade_halo2 *settings = ai_grenades_halo2_current_settings(actor_index);
	real_point3d target_position, origin;
	real_vector3d direction, velocity;
	real speed, flight_time, gravity;

	ai_path_halo2_world_position(target_point, &target_position);
	if (!settings)
		return FALSE;
	origin = actor->head_position;
	if (!ai_grenades_halo2_solve_trajectory(settings->grenade_type, &origin, settings->throw_speed, &target_position, NULL,
			FALSE, &direction, &speed, &flight_time, &velocity, &gravity))
	{
		ai_halo2_statistics()->grenade_trajectories_failed++;
		return FALSE;
	}
	actor = actor_halo2_get(actor_index);
	if (!ai_grenades_halo2_path_is_clear(actor_index, &origin, &velocity, flight_time, gravity, target_vehicle_index,
			actor->vehicle_index != NONE))
	{
		ai_halo2_statistics()->grenade_paths_blocked++;
		return FALSE;
	}
	actor = actor_halo2_get(actor_index);
	actor->grenade_attempt_ticks = main_halo2_game_time()->ticks_per_second;
	actor->planned_destination = *target_point;
	actor->grenade_target_prop_ref_index = prop_ref_index;
	actor->grenade_target_vehicle_index = target_vehicle_index;
	actor->throw_direction = direction;
	actor->throw_speed = speed;
	actor->uses_high_throw_arc = FALSE;
	actor->tracks_target_flag = (unsigned char)tracks_target;
	ai_halo2_statistics()->grenade_throws_planned++;
	return TRUE;
}

/* K actor_has_friend_near_point (@retail 0x255d60): a nonhostile clump
member (the actor too) or, unless players are enemies, a player unit
inside the larger radius; the hostile members inside the enemy radius
counted */
static boolean ai_grenades_halo2_has_friend_near_point(
	long actor_index,
	real_point3d const *point,
	real enemy_radius,
	real friend_radius,
	short *enemy_count)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	real friend_range = enemy_radius > friend_radius ? enemy_radius : friend_radius;
	real friend_range_squared = friend_range * friend_range, enemy_radius_squared = enemy_radius * enemy_radius;
	boolean is_friend_near = FALSE;
	long enemies_near = 0, clump_index, player_index;

	for (clump_index = ai_grenades_halo2_next_clump(NONE); clump_index != NONE; clump_index = ai_grenades_halo2_next_clump(clump_index))
	{
		struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
		boolean is_hostile = game_allegiances_halo2_team_hostile(actor->team, clump->team);
		real_vector3d offset;
		long member;

		offset.i = point->x - clump->center.x;
		offset.j = point->y - clump->center.y;
		offset.k = point->z - clump->center.z;
		if (!(sqrt(offset.i * offset.i + offset.j * offset.j + offset.k * offset.k) < friend_range + AI_GRENADES_HALO2_CLUMP_OUTER_RADIUS))
			continue;
		for (member = clump->first_actor_index; member != NONE; member = ai_grenades_halo2_next_member(member))
		{
			struct actor_halo2 *other = actor_halo2_get(member);
			real_point3d position;
			real distance_squared;

			if (!other)
				break;
			if (other->unit_index == NONE)
				continue;
			object_halo2_world_position(other->unit_index, &position);
			offset.i = position.x - point->x;
			offset.j = position.y - point->y;
			offset.k = position.z - point->z;
			distance_squared = offset.i * offset.i + offset.j * offset.j + offset.k * offset.k;
			if (is_hostile)
			{
				if (enemy_radius_squared > distance_squared)
					enemies_near++;
			}
			else if (friend_range_squared > distance_squared)
			{
				is_friend_near = TRUE;
				break;
			}
		}
	}
	if (!is_friend_near && !ai_grenades_halo2_team_is_enemy(actor->team, AI_HALO2_PLAYER_TEAM))
	{
		for (player_index = ai_grenades_halo2_next_player(NONE); player_index != NONE;
			player_index = ai_grenades_halo2_next_player(player_index))
		{
			struct player_halo2 *player = player_halo2_get(player_index);
			struct object_halo2 const *object = player && player->unit_index != NONE ? object_halo2_get(player->unit_index) : NULL;
			real_vector3d offset;

			if (!object)
				continue;
			offset.i = object->bounds_center.x - point->x;
			offset.j = object->bounds_center.y - point->y;
			offset.k = object->bounds_center.z - point->z;
			if (friend_range_squared > offset.i * offset.i + offset.j * offset.j + offset.k * offset.k)
			{
				is_friend_near = TRUE;
				break;
			}
		}
	}
	if (enemy_count)
		*enemy_count = (short)enemies_near;
	return is_friend_near;
}

/* K actor_plan_grenade_throw (@retail 0x255b10): a throw overlay for the
stored names or a throw action, a clump, a point not behind, the settings,
a valid target, no friend near it, and a clear arc */
static boolean ai_grenades_halo2_plan_throw(
	long actor_index,
	struct path_node_position_halo2 const *target_point,
	long prop_ref_index,
	boolean tracks_target)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	long target_vehicle_index = NONE;
	struct character_grenade_halo2 *settings;
	real_point3d world_point;
	real x, y;
	short enemy_count;

	ai_path_halo2_world_position(target_point, &world_point);
	ai_halo2_statistics()->grenade_plans++;
	if (!unit_animation_halo2_has_throw_animation(actor->unit_index) || actor->clump_index == NONE)
		return FALSE;
	/* a point straight to either side qualifies; behind, or at the same
	place across, doesn't */
	x = world_point.x - actor->position.x;
	y = world_point.y - actor->position.y;
	if (!(ai_grenades_halo2_normalize2d(&x, &y) > 0.0f && actor->forward.i * x + actor->forward.j * y >= 0.0f))
		return FALSE;
	settings = ai_grenades_halo2_current_settings(actor_index);
	if (!settings || !ai_grenades_halo2_target_is_valid(actor_index, prop_ref_index, &world_point, &target_vehicle_index))
		return FALSE;
	if (ai_grenades_halo2_has_friend_near_point(actor_index, &world_point, settings->enemy_radius, settings->friend_radius,
			&enemy_count))
	{
		ai_halo2_statistics()->grenade_friends_near++;
		return FALSE;
	}
	return ai_grenades_halo2_prepare_throw(target_point, actor_index, prop_ref_index, target_vehicle_index, tracks_target);
}

/* K actor_refresh_grenade_throw (@retail 0x255ce0): the saved throw
planned again, unless an animation blocks a new action or the body took
damage just now */
static boolean ai_grenades_halo2_refresh_throw(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct object_halo2 const *unit = object_halo2_get(actor->unit_index);

	if (!unit || unit_animation_halo2_blocks_new_action(actor->unit_index) || unit->recent_body_damage != 0.0f)
		return FALSE;
	return ai_grenades_halo2_plan_throw(actor_index, &actor->planned_destination, actor->grenade_target_prop_ref_index,
		actor->tracks_target_flag);
}

/* ---------- private code: the release */

/* K actor_try_set_grenade_target (actor_firing_patterns.cpp @retail): the
new destination kept if the blast there is safe */
static boolean ai_grenades_halo2_try_set_target(
	struct path_node_position_halo2 const *target,
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_grenade_halo2 *settings = ai_grenades_halo2_current_settings(actor_index);
	real_point3d point;

	ai_path_halo2_world_position(target, &point);
	if (!settings || !ai_grenades_halo2_blast_area_is_safe(actor_index, &point, settings->enemy_radius, settings->friend_radius, NULL))
		return FALSE;
	actor->planned_destination = *target;
	return TRUE;
}

/* K actor_adjust_throw_at_release (actor_targeting.cpp @retail 0x1ff010):
the throw solved again from the release at the prepared speed, kept if it
leaves within 30 degrees of the actor's forward and its arc is clear */
static boolean ai_grenades_halo2_adjust_throw_at_release(
	long actor_index,
	real_point3d const *origin)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_grenade_halo2 *settings = ai_grenades_halo2_current_settings(actor_index);
	long definition_index;
	real_point3d target_point;
	real_vector3d direction, velocity;
	real speed, flight_time, gravity, x, y;
	boolean is_linear;

	if (!settings)
		return FALSE;
	ai_path_halo2_world_position(&actor->planned_destination, &target_point);
	definition_index = ai_grenades_halo2_projectile_definition(settings->grenade_type);
	if (definition_index == NONE ||
		!projectile_halo2_solve_launch_trajectory(definition_index, NULL, origin, &target_point, NULL, NULL, &actor->throw_speed,
			actor->uses_high_throw_arc, &direction, &speed, &flight_time, NULL, &is_linear))
		return FALSE;
	x = direction.i;
	y = direction.j;
	actor = actor_halo2_get(actor_index);
	if (!(ai_grenades_halo2_normalize2d(&x, &y) > 0.0f && x * actor->forward.i + actor->forward.j * y > AI_GRENADES_HALO2_COSINE_30_DEGREES))
		return FALSE;
	velocity.i = direction.i * speed;
	velocity.j = direction.j * speed;
	velocity.k = direction.k * speed;
	gravity = is_linear ? 0.0f : projectile_halo2_get_gravity(definition_index);
	if (!ai_grenades_halo2_path_is_clear(actor_index, origin, &velocity, flight_time, gravity, actor->grenade_target_vehicle_index,
			actor->vehicle_index != NONE))
		return FALSE;
	actor = actor_halo2_get(actor_index);
	actor->throw_direction = direction;
	actor->throw_speed = speed;
	return TRUE;
}

/* ---------- public code */

long ai_halo2_actor_grenade_launch_velocity(
	long actor_index,
	real_point3d const *release_origin,
	real_vector3d *velocity)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	long object_index = NONE, prop_ref_index;
	real_vector3d direction;
	real speed;

	if (!actor)
	{
		velocity->i = velocity->j = velocity->k = 0.0f;
		return NONE;
	}
	prop_ref_index = actor->grenade_target_prop_ref_index;
	if (prop_ref_index != NONE)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);

		if (reference)
		{
			if (reference->state >= _prop_halo2_perceived)
				object_index = reference->object_index;
			if (reference->state > _prop_halo2_unnoticed && actor->tracks_target_flag)
			{
				struct ai_observation_halo2 *observation = ai_actors_halo2_observe(prop_ref_index);

				ai_path_halo2_prop_update_location(prop_ref_index);
				if (observation)
				{
					struct path_node_position_halo2 point = observation->path_position;

					point.point.z += AI_GRENADES_HALO2_TRACKING_HEIGHT;
					ai_grenades_halo2_try_set_target(&point, actor_index);
				}
			}
		}
	}
	/* a rejected target keeps the old destination, a failed adjustment the
	prepared throw */
	ai_grenades_halo2_adjust_throw_at_release(actor_index, release_origin);
	actor = actor_halo2_get(actor_index);
	direction = actor->throw_direction;
	if (actor->vehicle_index == NONE)
	{
		real x = direction.i, y = direction.j;
		real magnitude = ai_grenades_halo2_normalize2d(&x, &y);

		/* a backward throw on foot turns sideways at the same horizontal
		speed (K vector3d_rotate_about_axis about up by a half sine and a
		zero cosine) */
		if (magnitude > 0.0f && actor->forward.i * x + actor->forward.j * y < 0.0f)
		{
			boolean left = actor->forward.i * y - actor->forward.j * x > 0.0f;
			real sine = (left ? 1.0f : -1.0f) * AI_GRENADES_HALO2_SIDEWAYS_ROTATION_SCALE;
			real turned_x = -actor->forward.j * sine, turned_y = actor->forward.i * sine;

			if (ai_grenades_halo2_normalize2d(&turned_x, &turned_y) > 0.0f)
			{
				direction.i = turned_x * magnitude;
				direction.j = turned_y * magnitude;
			}
		}
	}
	speed = actor->throw_speed;
	velocity->i = speed * direction.i;
	velocity->j = speed * direction.j;
	velocity->k = speed * direction.k;
	ai_halo2_statistics()->grenade_releases++;
	return object_index;
}

boolean ai_halo2_actor_update_grenade_attempt(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_grenade_halo2 *settings;

	if (!actor || actor->grenade_attempt_ticks <= 0)
		return FALSE;
	settings = ai_grenades_halo2_current_settings(actor_index);
	/* K actor_update_weapon_fire (actor_firing_update.cpp): replanning
	renews the second and supplies a grenade if needed; a failed attempt
	costs a tick */
	if (ai_grenades_halo2_refresh_throw(actor_index))
	{
		if (settings && unit_halo2_grenades_left_of_type(actor->unit_index, settings->grenade_type) == 0)
			unit_halo2_give_grenades(actor->unit_index, settings->grenade_type, 1);
		/* K actor_request_grenade_throw (actor_state_and_controls.cpp
		@retail 0x1e4310): the time saved only on acceptance */
		actor = actor_halo2_get(actor_index);
		if (unit_halo2_request_throw_grenade(actor->unit_index, FALSE, NULL, NULL))
		{
			actor = actor_halo2_get(actor_index);
			actor->last_throw_time = ai_grenades_halo2_game_time();
			/* (the throw's dialogue line comes with the dialogue) */
			ai_clumps_halo2_record_grenade_throw(actor->clump_index);
			actor->grenade_attempt_ticks = 0;
			ai_halo2_statistics()->grenade_throws_requested++;
			return TRUE;
		}
		actor_halo2_get(actor_index)->grenade_attempt_ticks--;
	}
	else
	{
		actor_halo2_get(actor_index)->grenade_attempt_ticks--;
	}
	return FALSE;
}

short ai_halo2_actor_infantry_grenade_trigger(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_globals_halo2 *globals = ai_grenades_halo2_globals();
	struct ai_prop_reference_halo2 *node;
	struct ai_observation_halo2 *observation;
	struct character_grenade_halo2 *settings;
	struct main_halo2_game_time const *time = main_halo2_game_time();

	if (!actor || actor->current_target_prop_ref_index == NONE || actor->is_pursuing_aggressively)
		return NONE;
	node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	observation = node ? ai_actors_halo2_observe(actor->current_target_prop_ref_index) : NULL;
	if (!node || !observation || !(node->state >= _prop_halo2_perceived && node->state <= _prop_halo2_just_lost) ||
		observation->vehicle_index != NONE)
		return NONE;
	if (unit_animation_halo2_blocks_new_action(actor->unit_index))
		return NONE;
	settings = ai_grenades_halo2_current_settings(actor_index);
	if (!globals || !globals->grenades_enabled || !settings || settings->throw_setting == NONE || !time)
		return NONE;
	/* (ours until the difficulty table and the skulls: K's cooldown and
	chance modifiers are 1, and grenades without a pause is off) */
	if (actor->last_throw_time == NONE ||
		(real)(time->game_time - actor->last_throw_time) * time->seconds_per_tick >= settings->throw_cooldown_time)
	{
		real chance = settings->infantry_throw_chance;
		real throw_chance;

		chance = chance < 0.0f ? 0.0f : (chance > 1.0f ? 1.0f : chance);
		/* K ai_probability_per_tick (ai.cpp @retail 0x1c9ee0) */
		throw_chance = 1.0f - (real)pow(1.0f - chance, time->seconds_per_tick);
		ai_halo2_statistics()->grenade_trigger_rolls++;
		/* K random_draw_fraction */
		if (throw_chance > (real)main_halo2_random(main_halo2_deterministic_seed()) * (1.0f / 65535.0f) &&
			actor_halo2_get(actor_index)->clump_index != NONE)
		{
			ai_path_halo2_prop_update_location(actor->current_target_prop_ref_index);
			observation = ai_actors_halo2_observe(actor_halo2_get(actor_index)->current_target_prop_ref_index);
			if (observation)
				ai_grenades_halo2_plan_throw(actor_index, &observation->path_position,
					actor_halo2_get(actor_index)->current_target_prop_ref_index, TRUE);
		}
	}
	return NONE;
}

struct character_grenade_halo2 *ai_halo2_character_grenade_settings(
	long character_index,
	short grenade_type)
{
	return ai_grenades_halo2_character_settings(character_index, grenade_type);
}

#endif
