/*
AI_MOVEMENT_HALO2.C

Halo 2's actor movement (ai_halo2.h): the movement goal a behavior sets
(a firing position here), the route to it, the route followed step by
step, and the steering that turns the next step into the unit's facing
and throttle, as a player's stick would.
What is ours until Kirk's pieces come (docs/halo2-engine.md "The AI"): the
route comes from the path search (ai_path_halo2.c) without the obstacle
detours, and the steering is the walking biped's: flight, vehicles,
poses, perches, links, weaving, jumps and the sector probes before a step
come with their systems.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/ai/movement/actor_movement_goals.cpp, actor_path_planning.cpp,
actor_path_following.cpp, actor_movement.cpp, actor_biped_steering.cpp;
K/src/ai/actor_lifecycle.cpp (actor_get_arrival_radius,
actor_schedule_periodic_updates); K/src/characters/unit_facing_axes.cpp;
each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "cache/cache_files_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "units/units_halo2.h"
#include "units/bipeds_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K e_movement_axis (actor_path_maneuvers.h) and _facing_axis_
	(unit_facing_axes.h) */
	_ai_movement_halo2_axis_forward = 0,
	_ai_movement_halo2_axis_backward,
	_ai_movement_halo2_axis_right,
	_ai_movement_halo2_axis_left,
	_ai_movement_halo2_facing_forward = 0,
	_ai_movement_halo2_facing_backward,
	_ai_movement_halo2_facing_left,
	_ai_movement_halo2_facing_right,
	/* K actor_movement.cpp */
	AI_MOVEMENT_HALO2_LAST_PATH_EXCLUSION_MASK = 0x1F,
	AI_MOVEMENT_HALO2_ISOLATED_SEARCH_LIMIT = 5,
	/* K k_movement_no_crouch_flag (character_tag_accessors.h) */
	AI_MOVEMENT_HALO2_NO_CROUCH_FLAG = 0x40,
	/* K k_actor_crouch_request_flag: the unit's crouch button */
	AI_MOVEMENT_HALO2_CROUCH_REQUEST_FLAG = 1 << _unit_halo2_input_crouch_bit,
	/* K k_requires_stationary_fire_flag */
	AI_MOVEMENT_HALO2_STATIONARY_FIRE_FLAG = 1,
	/* K s_structure_bsp: the pathfinding block */
};

/* K actor_movement_goals.cpp k_goal_point_tolerance */
#define AI_MOVEMENT_HALO2_GOAL_POINT_TOLERANCE 0.1f
/* K actor_lifecycle.cpp */
#define AI_MOVEMENT_HALO2_ARRIVAL_RADIUS 0.3f
#define AI_MOVEMENT_HALO2_VEHICLE_ARRIVAL_RADIUS 0.5f
#define AI_MOVEMENT_HALO2_MINIMUM_ARRIVAL_RADIUS 0.2f
#define AI_MOVEMENT_HALO2_PERIODIC_UPDATE_INTERVAL 0.5f
/* K actor_path_planning.cpp, actor_path_following.cpp */
#define AI_MOVEMENT_HALO2_FIRING_POSITION_ARRIVAL_MARGIN 0.2f
#define AI_MOVEMENT_HALO2_ARRIVAL_RECHECK_SCALE 3.0f
#define AI_MOVEMENT_HALO2_VEHICLE_PASS_THROUGH_MARGIN 0.5f
/* K actor_movement.cpp */
#define AI_MOVEMENT_HALO2_STUCK_DISTANCE_SQUARED 0.0009f
#define AI_MOVEMENT_HALO2_STUCK_SECONDS 2.0f
/* K actor_movement_goals.cpp */
#define AI_MOVEMENT_HALO2_BRAKING_MAXIMUM_SPEED 2.5f
#define AI_MOVEMENT_HALO2_BRAKING_ACCELERATION 15.0f
#define AI_MOVEMENT_HALO2_BRAKING_DECELERATION 24.0f
/* K actor_biped_steering.cpp, actor_path_maneuvers.h */
#define AI_MOVEMENT_HALO2_INITIAL_FACING_COSINE 0.8660254f
#define AI_MOVEMENT_HALO2_BIPED_MINIMUM_ARRIVAL_RADIUS 0.05f
#define AI_MOVEMENT_HALO2_BIPED_DEFAULT_ARRIVAL_RADIUS 0.2f
#define AI_MOVEMENT_HALO2_FINAL_APPROACH_DISTANCE 0.8f
#define AI_MOVEMENT_HALO2_TRANSITION_FACING_COSINE 0.99f
#define AI_MOVEMENT_HALO2_STOPPING_MARGIN 0.05f
#define AI_MOVEMENT_HALO2_HALF_THROTTLE 0.5f
/* K unit_facing_axes.cpp */
#define AI_MOVEMENT_HALO2_SIDEWAYS_AIM_LIMIT 0.3f
#define AI_MOVEMENT_HALO2_HOLD_SIDEWAYS_AIM_LIMIT 0.4f
#define AI_MOVEMENT_HALO2_SIDEWAYS_FACING_LIMIT 0.5f
#define AI_MOVEMENT_HALO2_VERTICAL_AIM_THRESHOLD 0.9f

/* ---------- private code */

static real ai_movement_halo2_dot(real_vector3d const *a, real_vector3d const *b)
{
	return a->i * b->i + a->j * b->j + a->k * b->k;
}

static real ai_movement_halo2_normalize(real_vector3d *vector)
{
	real length = (real)sqrt(ai_movement_halo2_dot(vector, vector));

	if (length > 0.0f)
	{
		vector->i /= length;
		vector->j /= length;
		vector->k /= length;
	}
	return length;
}

static struct main_halo2_game_time *ai_movement_halo2_time(void)
{
	return main_halo2_game_time();
}

/* K's firing_position_reference shares goal_target's first bytes */
static struct ai_reference_halo2 ai_movement_halo2_goal_reference(struct actor_halo2 const *actor)
{
	struct ai_reference_halo2 reference;

	memcpy(&reference, &actor->goal_target, sizeof(reference));
	return reference;
}

static void ai_movement_halo2_set_goal_reference(struct actor_halo2 *actor, struct ai_reference_halo2 reference)
{
	memcpy(&actor->goal_target, &reference, sizeof(reference));
}

static struct character_movement_halo2 *ai_movement_halo2_settings(struct actor_halo2 const *actor)
{
	return character_halo2_block(actor->character_index, offsetof(struct character_definition_halo2, movement_settings),
		sizeof(struct character_movement_halo2), 0);
}

/* K actor_movement_goal_clear_record (actor_movement_goals.cpp) */
static void ai_movement_halo2_clear_goal_record(struct actor_halo2 *actor)
{
	actor->goal_type = _actor_halo2_goal_none;
	actor->can_pass_through = FALSE;
	actor->pass_through_speed = 0.0f;
	actor->speed_scale = 0.0f;
	actor->arrival_radius_override = 0.0f;
	actor->prop_radius = 0.0f;
	actor->has_pass_direction = FALSE;
	actor->has_facing_override = FALSE;
	actor->target_object_index = NONE;
	actor->is_cover_goal = FALSE;
}

/* K actor_has_reached_destination (actor_path_following.cpp @retail
0x1f3230) */
static boolean ai_movement_halo2_has_reached_destination(long actor_index, real radius)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	real_point3d target;
	real_vector3d delta;
	real distance_squared;

	ai_path_halo2_world_position(&actor->destination, &target);
	delta.i = actor->position.x - target.x;
	delta.j = actor->position.y - target.y;
	delta.k = actor->position.z - target.z;
	distance_squared = ai_movement_halo2_dot(&delta, &delta);
	if (actor->vehicle_index == NONE && actor->can_pass_through)
	{
		if (actor->path_index == actor->path_count - 1)
		{
			real_point3d from;
			real_vector3d segment, offset;

			ai_path_halo2_world_position(actor->path_index - 1 >= 0 ? &actor->path[actor->path_index - 1].point :
				&actor->path_start, &from);
			segment.i = target.x - from.x;
			segment.j = target.y - from.y;
			segment.k = target.z - from.z;
			offset.i = target.x - actor->position.x;
			offset.j = target.y - actor->position.y;
			offset.k = target.z - actor->position.z;
			return ai_movement_halo2_dot(&offset, &segment) < 0.0f;
		}
		return FALSE;
	}
	if (radius * radius > distance_squared)
		return TRUE;
	if (actor->can_pass_through)
	{
		radius += AI_MOVEMENT_HALO2_VEHICLE_PASS_THROUGH_MARGIN;
		if (radius * radius > distance_squared)
		{
			struct object_halo2 *unit = object_halo2_get(actor->unit_index);
			real_vector3d offset;

			offset.i = target.x - actor->position.x;
			offset.j = target.y - actor->position.y;
			offset.k = target.z - actor->position.z;
			if (unit && ai_movement_halo2_dot(&unit->linear_velocity, &offset) < 0.0f)
				return TRUE;
		}
	}
	return FALSE;
}

/* (ours) for the log and the tests: each actor's incomplete route waiting
for its replan, and a replanned way waiting for its end */
static unsigned char ai_movement_halo2_route_pending[AI_HALO2_MAXIMUM_ACTORS];
static unsigned char ai_movement_halo2_route_replanned[AI_HALO2_MAXIMUM_ACTORS];

static long ai_movement_halo2_route_slot(long actor_index)
{
	return (actor_index & 0xFFFF) % AI_HALO2_MAXIMUM_ACTORS;
}

/* (ours) an incomplete way given up for a new goal, or its actor gone */
static void ai_movement_halo2_close_route(long actor_index, boolean actor_gone)
{
	long slot = ai_movement_halo2_route_slot(actor_index);
	struct ai_halo2_statistics *counts = ai_halo2_statistics();

	if (!ai_movement_halo2_route_pending[slot] && !ai_movement_halo2_route_replanned[slot])
		return;
	if (ai_movement_halo2_route_pending[slot])
	{
		if (actor_gone)
			counts->routes_pending_actor_gone++;
		else
			counts->routes_pending_new_goal++;
	}
	else if (actor_gone)
		counts->routes_replanned_actor_gone++;
	else
		counts->routes_replanned_new_goal++;
	ai_movement_halo2_route_pending[slot] = FALSE;
	ai_movement_halo2_route_replanned[slot] = FALSE;
}

void ai_movement_halo2_note_route(
	long actor_index,
	boolean complete)
{
	long slot = ai_movement_halo2_route_slot(actor_index);

	if (ai_movement_halo2_route_pending[slot])
	{
		ai_halo2_statistics()->routes_replanned++;
		ai_movement_halo2_route_pending[slot] = FALSE;
		ai_movement_halo2_route_replanned[slot] = TRUE;
	}
	if (!complete)
		ai_movement_halo2_route_pending[slot] = TRUE;
}

void ai_movement_halo2_forget_routes(
	long actor_index)
{
	ai_movement_halo2_close_route(actor_index, TRUE);
}

void ai_movement_halo2_count_open_routes(
	void)
{
	long slot;

	for (slot = 0; slot < AI_HALO2_MAXIMUM_ACTORS; slot++)
	{
		if (ai_movement_halo2_route_pending[slot] || ai_movement_halo2_route_replanned[slot])
			ai_halo2_statistics()->routes_open++;
	}
}

/* K actor_record_path_failure (actor_path_planning.cpp @retail 0x1f8750) */
static void ai_movement_halo2_record_path_failure(struct actor_halo2 *actor)
{
	actor->path_failure_count++;
	actor->has_valid_path = FALSE;
	actor->route_status = _actor_halo2_route_failed;
}

/* K actor_on_path_arrival (actor_path_planning.cpp @retail 0x1f8780).
(The flying bipeds' landing comes with flight) */
static void ai_movement_halo2_on_path_arrival(long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	actor->has_valid_path = TRUE;
	actor->route_status = _actor_halo2_route_arrived;
	{
		long slot = ai_movement_halo2_route_slot(actor_index);

		if (ai_movement_halo2_route_replanned[slot] && !ai_movement_halo2_route_pending[slot])
		{
			ai_halo2_statistics()->routes_replanned_arrived++;
			ai_movement_halo2_route_replanned[slot] = FALSE;
		}
	}
	if (!actor->reached_firing_position_flag)
	{
		short goal = actor->goal_type;
		struct ai_reference_halo2 reference = ai_movement_halo2_goal_reference(actor);

		if ((goal == _actor_halo2_goal_firing_position || goal == _actor_halo2_goal_perch ||
			goal == _actor_halo2_goal_direct_firing_position) &&
			ai_firing_positions_halo2_squad_has(actor_index, reference, FALSE))
		{
			struct firing_position_halo2 *position = ai_firing_positions_halo2_resolve(reference);
			real_point3d spot;
			real_vector3d delta;

			if (position)
			{
				ai_path_halo2_world_position((struct path_node_position_halo2 const *)position, &spot);
				delta.i = spot.x - actor->position.x;
				delta.j = spot.y - actor->position.y;
				delta.k = spot.z - actor->position.z;
				if ((real)sqrt(ai_movement_halo2_dot(&delta, &delta)) <=
					ai_movement_halo2_arrival_radius(actor_index) + AI_MOVEMENT_HALO2_FIRING_POSITION_ARRIVAL_MARGIN)
					actor->reached_firing_position_flag = TRUE;
			}
		}
		else if (actor->is_cover_goal)
			actor->reached_firing_position_flag = TRUE;
	}
}

/* K actor_plan_path (actor_path_planning.cpp @retail 0x1f8a70), the goals
that exist (points and firing positions on the ground), with a search
the firing-position selection left or a new one. (Flight, perches, props
and the hazards' repeller come with their systems) */
static boolean ai_movement_halo2_plan_path(long actor_index, struct ai_path_halo2_search *search)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	boolean route_found = FALSE;

	if (actor->is_passenger)
	{
		ai_movement_halo2_reset_goal(actor_index);
		return FALSE;
	}
	if (actor->should_stop_moving)
		return TRUE;
	if (actor->route_status == _actor_halo2_route_arrived &&
		ai_movement_halo2_has_reached_destination(actor_index,
			ai_movement_halo2_arrival_radius(actor_index) * AI_MOVEMENT_HALO2_ARRIVAL_RECHECK_SCALE))
	{
		ai_movement_halo2_on_path_arrival(actor_index);
		return TRUE;
	}
	if (actor->goal_type == _actor_halo2_goal_none || actor->goal_type == _actor_halo2_goal_hold_position)
	{
		ai_movement_halo2_reset_goal(actor_index);
		return TRUE;
	}
	actor->has_valid_path = FALSE;
	actor->blocking_object_index = NONE;
	actor->obstacle_action = NONE;
	actor->route_status = _actor_halo2_route_none;
	actor->reached_waypoint_flag = FALSE;
	{
		boolean resolved = TRUE, use_flight_route = actor->flying != 0;

		switch (actor->goal_type)
		{
		case _actor_halo2_goal_point:
			actor->destination = actor->goal_target;
			actor->destination_sector_index = actor->goal_sector_index;
			actor->destination_radius = 0.0f;
			break;
		case _actor_halo2_goal_firing_position:
		case _actor_halo2_goal_direct_firing_position:
		{
			struct firing_position_halo2 *target = ai_firing_positions_halo2_resolve(ai_movement_halo2_goal_reference(actor));

			if (!target)
			{
				resolved = FALSE;
				break;
			}
			memcpy(&actor->destination, target, sizeof(actor->destination));
			actor->destination_sector_index = actor->goal_type == _actor_halo2_goal_firing_position ? target->sector_index : NONE;
			actor->destination_radius = 0.0f;
			if (actor->goal_type == _actor_halo2_goal_direct_firing_position)
				use_flight_route = TRUE;
			break;
		}
		case _actor_halo2_goal_prop:
		{
			/* K: a prop is an object or swarm the actor knows about; the
			sector route goes to its known ground point */
			long prop_ref_index;
			struct ai_observation_halo2 *state;

			memcpy(&prop_ref_index, &actor->goal_target, sizeof(prop_ref_index));
			ai_path_halo2_prop_update_location(prop_ref_index);
			state = ai_actors_halo2_observe(prop_ref_index);
			if (!state)
			{
				resolved = FALSE;
				break;
			}
			actor->destination = state->path_position;
			actor->destination_sector_index = state->sector_index;
			actor->destination_radius = actor->prop_radius;
			break;
		}
		default:
			resolved = FALSE;
			break;
		}
		/* the flight routes come with flight: a direct goal fails here */
		if (resolved && !use_flight_route && (actor->destination_radius != 0.0f || actor->destination_sector_index != NONE))
		{
			if (search)
			{
				ai_path_halo2_set_destination(search, &actor->destination, actor->destination_sector_index,
					actor->destination_radius);
				route_found = ai_path_halo2_finalize_actor_route(actor_index, search);
			}
			else
			{
				struct ai_path_halo2_source source;
				struct ai_path_halo2_settings settings;
				struct ai_path_halo2_search *state;

				ai_path_halo2_initialize_actor_source(actor_index, &source);
				if (actor->target_object_index != NONE)
					source.ignored_object_index = actor->target_object_index;
				ai_path_halo2_build_settings(actor_index, &settings);
				state = ai_path_halo2_scratch_get();
				if (state)
				{
					ai_path_halo2_search_initialize(state, (struct ai_path_halo2_link_exclusions const *)&actor->path_exclusion_mask,
						&settings, &source);
					ai_path_halo2_set_destination(state, &actor->destination, actor->destination_sector_index,
						actor->destination_radius);
					if (ai_path_halo2_search_run(state))
					{
						route_found = ai_path_halo2_finalize_actor_route(actor_index, state);
						if (!route_found && actor->is_goal_obstructed[0] && actor->goal_type == _actor_halo2_goal_firing_position)
							ai_firing_positions_halo2_remember(actor_index, ai_movement_halo2_goal_reference(actor), FALSE);
					}
					else
						memcpy(&actor->path_exclusion_mask, ai_path_halo2_search_exclusions(state),
							sizeof(struct ai_path_halo2_link_exclusions));
					ai_path_halo2_scratch_release(state);
				}
			}
		}
		if (resolved)
			actor->has_attempted_path_search = TRUE;
	}
	ai_halo2_statistics()->paths_planned++;
	if (!route_found)
		ai_halo2_statistics()->path_failures++;
	if (route_found)
	{
		actor->route_status = _actor_halo2_route_following;
		actor->isolated_search_count = 0;
	}
	else
		ai_movement_halo2_record_path_failure(actor);
	return route_found;
}

/* K actor_path_update_direction (actor_path_following.cpp @retail
0x1f2fe0) */
static void ai_movement_halo2_path_update_direction(struct actor_halo2 *actor)
{
	real_point3d position = actor->position, world;

	actor->reached_waypoint_flag = FALSE;
	actor->moving_flag = TRUE;
	if (actor->flying)
		object_halo2_world_position(actor->vehicle_index != NONE ? actor->vehicle_index : actor->unit_index, &position);
	ai_path_halo2_world_position(&actor->path[actor->path_index].point, &world);
	actor->path_direction.i = world.x - position.x;
	actor->path_direction.j = world.y - position.y;
	actor->path_direction.k = world.z - position.z;
}

/* K actor_path_advance (actor_path_following.cpp @retail 0x1f3100) */
static boolean ai_movement_halo2_path_advance(long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	if (actor->route_status != _actor_halo2_route_following || !actor->has_valid_path)
		return FALSE;
	if (actor->path_index < actor->path_count - 1)
	{
		actor->path_index++;
		ai_movement_halo2_path_update_direction(actor);
		return TRUE;
	}
	if (actor->is_path_complete)
		ai_movement_halo2_on_path_arrival(actor_index);
	else
	{
		actor->route_status = _actor_halo2_route_incomplete;
		ai_halo2_statistics()->routes_end_before_replan++;
	}
	actor->moving_flag = FALSE;
	return FALSE;
}

/* K actor_path_finish_on_arrival (actor_path_following.cpp @retail
0x1f3430) */
static boolean ai_movement_halo2_finish_on_arrival(long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	boolean result = FALSE;

	if (actor->has_valid_path && actor->route_status == _actor_halo2_route_following)
	{
		result = actor->path_index >= actor->path_count ||
			ai_movement_halo2_has_reached_destination(actor_index, ai_movement_halo2_arrival_radius(actor_index));
		if (result)
			ai_movement_halo2_on_path_arrival(actor_index);
	}
	return result;
}

/* K actor_estimate_braking_travel (actor_movement_goals.cpp @retail
0x1f40b0), on foot. (Flying bipeds and strafing vehicles come with flight
and the vehicles) */
static void ai_movement_halo2_estimate_braking_travel(
	struct actor_halo2 *actor,
	real *stopping_distance,
	real *accelerate_and_stop_distance)
{
	real maximum_speed = AI_MOVEMENT_HALO2_BRAKING_MAXIMUM_SPEED;
	real acceleration = AI_MOVEMENT_HALO2_BRAKING_ACCELERATION;
	real deceleration = AI_MOVEMENT_HALO2_BRAKING_DECELERATION;
	real speed = 0.0f;

	if (actor->vehicle_index == NONE && actor->unit_index != NONE)
	{
		struct object_halo2_header const *header = object_halo2_header_get(actor->unit_index);
		struct object_halo2 *unit = object_halo2_get(actor->unit_index);

		if (header && unit && header->type == _object_halo2_biped)
			speed = ai_movement_halo2_dot(&unit->linear_velocity, &unit->forward);
	}
	*stopping_distance = speed * speed / (deceleration * 2.0f);
	if (speed > maximum_speed)
		maximum_speed = speed;
	*accelerate_and_stop_distance = (maximum_speed * maximum_speed - speed * speed) / (acceleration * 2.0f) +
		maximum_speed * maximum_speed / (deceleration * 2.0f);
}

/* K unit_snap_facing_to_axis (unit_facing_axes.cpp @retail 0xe64e0), on
the ground */
static void ai_movement_halo2_snap_facing_to_axis(
	real_vector3d const *movement,
	real_vector3d const *aim,
	real_vector3d const *current_facing,
	real_vector3d *result,
	short *axis_index)
{
	real_vector3d axes[4];
	real facing_forward_dot, aim_forward_dot, aim_left_dot, threshold = AI_MOVEMENT_HALO2_SIDEWAYS_AIM_LIMIT;
	short index;

	axes[_ai_movement_halo2_facing_forward] = *movement;
	axes[_ai_movement_halo2_facing_forward].k = 0.0f;
	if (ai_movement_halo2_normalize(&axes[_ai_movement_halo2_facing_forward]) == 0.0f)
	{
		*axis_index = _ai_movement_halo2_facing_forward;
		*result = *aim;
		result->k = 0.0f;
		if (ai_movement_halo2_normalize(result) == 0.0f)
			*result = *current_facing;
		return;
	}
	axes[_ai_movement_halo2_facing_left].i = -axes[_ai_movement_halo2_facing_forward].j;
	axes[_ai_movement_halo2_facing_left].j = axes[_ai_movement_halo2_facing_forward].i;
	axes[_ai_movement_halo2_facing_left].k = 0.0f;
	axes[_ai_movement_halo2_facing_backward].i = -axes[_ai_movement_halo2_facing_forward].i;
	axes[_ai_movement_halo2_facing_backward].j = -axes[_ai_movement_halo2_facing_forward].j;
	axes[_ai_movement_halo2_facing_backward].k = -axes[_ai_movement_halo2_facing_forward].k;
	axes[_ai_movement_halo2_facing_right].i = -axes[_ai_movement_halo2_facing_left].i;
	axes[_ai_movement_halo2_facing_right].j = -axes[_ai_movement_halo2_facing_left].j;
	axes[_ai_movement_halo2_facing_right].k = -axes[_ai_movement_halo2_facing_left].k;
	facing_forward_dot = current_facing->i * axes[0].i + current_facing->j * axes[0].j;
	aim_forward_dot = aim->i * axes[0].i + aim->j * axes[0].j;
	aim_left_dot = aim->i * axes[_ai_movement_halo2_facing_left].i + aim->j * axes[_ai_movement_halo2_facing_left].j;
	if (fabs(facing_forward_dot) < AI_MOVEMENT_HALO2_SIDEWAYS_FACING_LIMIT)
		threshold = AI_MOVEMENT_HALO2_HOLD_SIDEWAYS_AIM_LIMIT;
	if (fabs(aim_forward_dot) > threshold || fabs(aim->k) > AI_MOVEMENT_HALO2_VERTICAL_AIM_THRESHOLD)
		index = aim_forward_dot >= 0.0f ? _ai_movement_halo2_facing_forward : _ai_movement_halo2_facing_backward;
	else
		index = aim_left_dot >= 0.0f ? _ai_movement_halo2_facing_left : _ai_movement_halo2_facing_right;
	*axis_index = index;
	*result = axes[index];
}

/* K actor_update_biped_movement (actor_biped_steering.cpp @retail
0x1f6090), a walking biped on foot. (Poses, perches, vertical and jump
links, the retreat weapon, the pending animations, weaving, the axis
override, the sector probe before a step and the firing line's crouch
come with their systems) */
static void ai_movement_halo2_update_biped_movement(
	long actor_index,
	struct actor_halo2 *actor,
	real_vector3d const *path_offset,
	real_vector3d *facing_out,
	short *axis_out,
	real_vector3d *movement_out,
	unsigned char *turning,
	unsigned char *reached)
{
	struct character_movement_halo2 *movement = ai_movement_halo2_settings(actor);
	short axis = actor->movement_axis;
	real_vector3d facing = actor->forward;
	real_vector3d throttle = { 0.0f, 0.0f, 0.0f };
	real_vector3d travel_direction = *path_offset;
	real throttle_scale = 1.0f, facing_threshold = AI_MOVEMENT_HALO2_INITIAL_FACING_COSINE;
	real distance, arrival_radius;

	travel_direction.k = 0.0f;
	distance = ai_movement_halo2_normalize(&travel_direction);
	if (distance == 0.0f)
		travel_direction = actor->forward;
	if (movement)
		arrival_radius = movement->arrival_radius > AI_MOVEMENT_HALO2_BIPED_MINIMUM_ARRIVAL_RADIUS ? movement->arrival_radius :
			AI_MOVEMENT_HALO2_BIPED_MINIMUM_ARRIVAL_RADIUS;
	else
		arrival_radius = AI_MOVEMENT_HALO2_BIPED_DEFAULT_ARRIVAL_RADIUS;
	if (actor->has_valid_path && actor->route_status == _actor_halo2_route_following)
		*reached = arrival_radius > distance;
	else
		*reached = FALSE;
	if (actor->is_passenger)
	{
		actor->moving_flag = FALSE;
		actor->movement_axis = _ai_movement_halo2_axis_forward;
	}
	else if (actor->is_airborne && !actor->flying)
	{
		actor->moving_flag = FALSE;
		actor->can_turn_freely = TRUE;
	}
	if (actor->moving_flag && !*reached)
	{
		if (distance > AI_MOVEMENT_HALO2_FINAL_APPROACH_DISTANCE && facing_threshold > 0.0f)
			facing_threshold = 0.0f;
		if (actor->movement_aiming_valid)
			ai_movement_halo2_snap_facing_to_axis(path_offset, &actor->movement_aiming_direction, &actor->forward, &facing,
				&axis);
		else
		{
			facing = travel_direction;
			axis = _ai_movement_halo2_axis_forward;
		}
		{
			real facing_cosine = ai_movement_halo2_dot(&actor->forward, &facing);
			real stopping_distance, accelerate_and_stop_distance;
			boolean aligned_to_walk;

			if (actor->turning_in_place_flag && !(facing_threshold > AI_MOVEMENT_HALO2_TRANSITION_FACING_COSINE))
				facing_threshold = AI_MOVEMENT_HALO2_TRANSITION_FACING_COSINE;
			aligned_to_walk = facing_cosine > facing_threshold;
			ai_movement_halo2_estimate_braking_travel(actor, &stopping_distance, &accelerate_and_stop_distance);
			if (!actor->can_pass_through && stopping_distance > distance)
			{
				if (distance > accelerate_and_stop_distance + AI_MOVEMENT_HALO2_STOPPING_MARGIN &&
					stopping_distance > accelerate_and_stop_distance)
				{
					if (1.0f > (distance - accelerate_and_stop_distance) / (stopping_distance - accelerate_and_stop_distance))
						throttle_scale = (distance - accelerate_and_stop_distance) /
							(stopping_distance - accelerate_and_stop_distance);
				}
				else
					throttle_scale = 0.0f;
			}
			if (aligned_to_walk)
			{
				switch (axis)
				{
				case _ai_movement_halo2_axis_forward:
					throttle.i = 1.0f;
					break;
				case _ai_movement_halo2_axis_backward:
					throttle.i = -1.0f;
					break;
				case _ai_movement_halo2_axis_right:
					throttle.j = -1.0f;
					break;
				case _ai_movement_halo2_axis_left:
					throttle.j = 1.0f;
					break;
				}
				if (actor->uses_half_throttle)
					throttle_scale = AI_MOVEMENT_HALO2_HALF_THROTTLE;
				if (movement && movement->maximum_throttle_scale > 0.0f && throttle_scale > movement->maximum_throttle_scale)
					throttle_scale = movement->maximum_throttle_scale;
				throttle.i *= throttle_scale;
				throttle.j *= throttle_scale;
				throttle.k *= throttle_scale;
				actor->turning_in_place_flag = FALSE;
				*turning = FALSE;
			}
			else
			{
				actor->turning_in_place_flag = TRUE;
				actor->requires_precise_facing = TRUE;
				*turning = TRUE;
			}
		}
	}
	else
		actor->turning_in_place_flag = FALSE;
	*axis_out = axis;
	*facing_out = facing;
	*movement_out = throttle;
	(void)actor_index;
}

/* ---------- public code */

boolean ai_movement_halo2_set_firing_position_goal(
	long actor_index,
	short goal_type,
	struct ai_reference_halo2 reference,
	struct ai_path_halo2_search *search,
	boolean can_pass_through)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 current;

	if (!actor)
		return FALSE;
	current = ai_movement_halo2_goal_reference(actor);
	if (actor->goal_type == goal_type && current.entry_index == reference.entry_index &&
		current.block_or_type == reference.block_or_type)
	{
		if (actor->can_update_path && !actor->has_attempted_path_search)
		{
			if (actor->path_exclusion_mask > 0)
				search = NULL;
			return ai_movement_halo2_plan_path(actor_index, search);
		}
		return TRUE;
	}
	ai_movement_halo2_reset_goal(actor_index);
	if (search)
		memcpy(&actor->path_exclusion_mask, ai_path_halo2_search_exclusions(search), sizeof(struct ai_path_halo2_link_exclusions));
	ai_movement_halo2_clear_goal_record(actor);
	actor->goal_type = goal_type;
	ai_movement_halo2_set_goal_reference(actor, reference);
	/* K is_final_perch_approach, after the reference in the same union */
	((unsigned char *)&actor->goal_target)[sizeof(struct ai_reference_halo2)] = FALSE;
	actor->has_evaded = FALSE;
	actor->can_pass_through = can_pass_through;
	return ai_movement_halo2_plan_path(actor_index, search);
}

/* K path_point_distance_squared (path_point_positions.cpp): between two
path points, in the first one's frame */
static real ai_movement_halo2_path_point_distance_squared(
	struct path_node_position_halo2 const *first,
	struct path_node_position_halo2 const *second)
{
	real_vector3d delta;

	ai_path_halo2_points_vector(first, second, &delta);
	return ai_movement_halo2_dot(&delta, &delta);
}

/* K actor_set_point_goal (actor_movement_goals.cpp @retail 0x1f4460): a
ground actor needs the point's sector; the same point (within 0.1 in the
same sector) keeps the old goal */
boolean ai_movement_halo2_set_point_goal(
	long actor_index,
	struct path_node_position_halo2 const *point,
	long sector_index,
	long target_object_index,
	boolean can_pass_through)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 none;

	if (!actor)
		return FALSE;
	if (!actor->flying && sector_index == NONE)
	{
		ai_movement_halo2_reset_goal(actor_index);
		return FALSE;
	}
	none.entry_index = NONE;
	none.block_or_type = NONE;
	ai_firing_positions_halo2_claim(actor_index, none);
	if (actor->goal_type == _actor_halo2_goal_point && actor->goal_sector_index == sector_index &&
		!(ai_movement_halo2_path_point_distance_squared(point, &actor->goal_target) >
			AI_MOVEMENT_HALO2_GOAL_POINT_TOLERANCE * AI_MOVEMENT_HALO2_GOAL_POINT_TOLERANCE))
	{
		if (actor->can_update_path && !actor->has_attempted_path_search)
			return ai_movement_halo2_plan_path(actor_index, NULL);
		return TRUE;
	}
	ai_movement_halo2_reset_goal(actor_index);
	ai_movement_halo2_clear_goal_record(actor);
	actor->goal_type = _actor_halo2_goal_point;
	actor->can_pass_through = can_pass_through;
	actor->goal_target = *point;
	actor->goal_sector_index = sector_index;
	actor->target_object_index = target_object_index;
	/* (the flight's steering reset comes with flight) */
	return ai_movement_halo2_plan_path(actor_index, NULL);
}

/* K actor_set_prop_goal (actor_movement_goals.cpp @retail 0x1f4810): the
prop's known ground point, the goal rebuilt when the prop is farther than
the radius from where the route leads; a tracked prop is marked
unreachable on failure (K prop_mark_unreachable @retail 0x265c30, its
score waiting with the scores). (Flyers measure to the torso: flight comes
later) */
boolean ai_movement_halo2_set_prop_goal(
	long actor_index,
	long prop_ref_index,
	real goal_radius,
	boolean can_pass_through)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_reference_halo2 none;
	struct ai_prop_view_halo2 *view;
	boolean reset = FALSE, result;
	long goal_prop_ref_index;

	if (!actor || !node)
		return FALSE;
	none.entry_index = NONE;
	none.block_or_type = NONE;
	ai_firing_positions_halo2_claim(actor_index, none);
	actor->can_pass_through = can_pass_through;
	/* K goal_prop_ref_index shares goal_target's first bytes */
	memcpy(&goal_prop_ref_index, &actor->goal_target, sizeof(goal_prop_ref_index));
	if (actor->goal_type == _actor_halo2_goal_prop && goal_prop_ref_index == prop_ref_index &&
		actor->prop_radius == goal_radius)
	{
		struct ai_observation_halo2 *state;
		real separation = 0.0f;

		ai_path_halo2_prop_update_location(prop_ref_index);
		state = ai_actors_halo2_observe(prop_ref_index);
		if (state)
		{
			actor->destination = state->path_position;
			if (actor->path_destination.binding_index == state->path_position.binding_index &&
				actor->path_destination_sector_index == state->sector_index)
				separation = (real)sqrt(ai_movement_halo2_path_point_distance_squared(&actor->path_destination,
					&state->path_position));
			else
				reset = TRUE;
		}
		if (separation > goal_radius)
			reset = TRUE;
	}
	else
		reset = TRUE;
	if (reset)
	{
		struct ai_observation_halo2 *state = ai_actors_halo2_observe(prop_ref_index);

		ai_movement_halo2_reset_goal(actor_index);
		ai_movement_halo2_clear_goal_record(actor);
		actor->goal_type = _actor_halo2_goal_prop;
		memcpy(&actor->goal_target, &prop_ref_index, sizeof(prop_ref_index));
		actor->prop_radius = goal_radius;
		actor->target_object_index = state && state->vehicle_index != NONE ? state->vehicle_index : node->object_index;
	}
	result = ai_movement_halo2_plan_path(actor_index, NULL);
	view = ai_props_halo2_view(prop_ref_index);
	if (view)
		view->unreachable_time = !result ? main_halo2_game_time()->game_time : NONE;
	return result;
}

boolean ai_movement_halo2_hold_position(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 none;

	if (!actor)
		return FALSE;
	/* K's forward flight passes through its position: it comes with flight */
	none.entry_index = NONE;
	none.block_or_type = NONE;
	ai_firing_positions_halo2_claim(actor_index, none);
	actor->goal_type = _actor_halo2_goal_hold_position;
	return ai_movement_halo2_plan_path(actor_index, NULL);
}

void ai_movement_halo2_reset_goal(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	if (!actor)
		return;
	ai_movement_halo2_close_route(actor_index, FALSE);
	actor->has_valid_path = FALSE;
	actor->blocking_object_index = NONE;
	actor->obstacle_action = NONE;
	actor->path_exclusion_mask = 0;
	actor->saved_link_count = 0;
	actor->goal_type = _actor_halo2_goal_none;
	actor->route_status = _actor_halo2_route_none;
}

boolean ai_movement_halo2_is_following_path(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	return actor && actor->has_valid_path && actor->route_status == _actor_halo2_route_following;
}

real ai_movement_halo2_remaining_path_length(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	real_point3d previous;
	real total = 0.0f;
	short step;

	if (!ai_movement_halo2_is_following_path(actor_index))
		return 0.0f;
	previous = actor->position;
	for (step = actor->path_index; step < actor->path_count; step++)
	{
		real_point3d position;
		real_vector3d offset;

		ai_path_halo2_world_position(&actor->path[step].point, &position);
		offset.i = previous.x - position.x;
		offset.j = previous.y - position.y;
		offset.k = previous.z - position.z;
		total += (real)sqrt(offset.k * offset.k + offset.i * offset.i + offset.j * offset.j);
		previous = position;
	}
	return total;
}

real ai_movement_halo2_arrival_radius(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	real radius;

	if (!actor)
		return AI_MOVEMENT_HALO2_MINIMUM_ARRIVAL_RADIUS;
	radius = actor->arrival_radius_override;
	if (radius == 0.0f)
	{
		/* the characters' vehicle entries come with the vehicles */
		if (actor->vehicle_index != NONE)
			radius = AI_MOVEMENT_HALO2_VEHICLE_ARRIVAL_RADIUS;
		else
		{
			struct character_movement_halo2 *movement = ai_movement_halo2_settings(actor);

			if (movement)
				radius = movement->arrival_radius;
			if (radius <= 0.0f)
				radius = AI_MOVEMENT_HALO2_ARRIVAL_RADIUS;
		}
	}
	return radius > AI_MOVEMENT_HALO2_MINIMUM_ARRIVAL_RADIUS ? radius : AI_MOVEMENT_HALO2_MINIMUM_ARRIVAL_RADIUS;
}

void ai_movement_halo2_update_path_following(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	if (!actor)
		return;
	if (actor->can_update_path && !actor->has_attempted_path_search &&
		(ai_movement_halo2_is_following_path(actor_index) || actor->route_status == _actor_halo2_route_failed))
		ai_movement_halo2_plan_path(actor_index, NULL);
	ai_movement_halo2_finish_on_arrival(actor_index);
	if (actor->has_valid_path && actor->route_status == _actor_halo2_route_following)
		ai_movement_halo2_path_update_direction(actor);
	else
	{
		actor->moving_flag = FALSE;
		actor->reached_waypoint_flag = FALSE;
		actor->has_valid_path = FALSE;
	}
}

void ai_movement_halo2_update_movement(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct main_halo2_game_time *time = ai_movement_halo2_time();
	real seconds_per_tick = time && time->seconds_per_tick > 0.0f ? time->seconds_per_tick : 1.0f / 30.0f;
	struct character_movement_halo2 *movement;
	boolean should_crouch = FALSE;

	if (!actor)
		return;
	ai_looking_halo2_update_movement_aim(actor_index);
	actor->reference_facing = actor->forward;
	actor->requires_precise_facing = FALSE;
	actor->can_turn_freely = TRUE;
	if (actor->has_direct_movement)
	{
		actor->path_direction = actor->direct_movement_vector;
		actor->moving_flag = TRUE;
		actor->can_turn_freely = FALSE;
	}
	if (actor->movement_pause_ticks > 0)
	{
		actor->movement_pause_ticks--;
		actor->should_stop_moving = TRUE;
	}
	if (actor->should_stop_moving)
		actor->moving_flag = FALSE;
	else
	{
		struct character_weapon_halo2 *weapon = ai_actors_halo2_weapon_settings(actor);

		if (weapon && (weapon->flags & AI_MOVEMENT_HALO2_STATIONARY_FIRE_FLAG) &&
			actor->firing_state == _actor_halo2_firing_burst)
			actor->moving_flag = FALSE;
	}
	/* the steering modes other than a walking biped's come with flight and
	the vehicles */
	do
	{
		struct object_halo2_header const *header = object_halo2_header_get(actor->unit_index);

		if (actor->steering_mode == 0 && !actor->flying && header && header->type == _object_halo2_biped)
			ai_movement_halo2_update_biped_movement(actor_index, actor, &actor->path_direction, &actor->reference_facing,
				&actor->movement_axis, &actor->movement, &actor->is_steering_blocked, &actor->reached_waypoint_flag);
		else
		{
			actor->moving_flag = FALSE;
			actor->reached_waypoint_flag = FALSE;
			actor->movement_axis = _ai_movement_halo2_axis_forward;
		}
	}
	while (!actor->has_direct_movement && actor->reached_waypoint_flag && ai_movement_halo2_path_advance(actor_index) &&
		actor->moving_flag);
	if (actor->reached_waypoint_flag)
		actor->moving_flag = FALSE;
	if (actor->moving_flag)
	{
		real_vector3d displacement;

		displacement.i = actor->stuck_reference_position.x - actor->position.x;
		displacement.j = actor->stuck_reference_position.y - actor->position.y;
		displacement.k = actor->stuck_reference_position.z - actor->position.z;
		if (AI_MOVEMENT_HALO2_STUCK_DISTANCE_SQUARED > ai_movement_halo2_dot(&displacement, &displacement))
			actor->stuck_ticks++;
		else
		{
			actor->stuck_ticks = 0;
			actor->stuck_reference_position = actor->position;
		}
		if ((real)actor->stuck_ticks * seconds_per_tick > AI_MOVEMENT_HALO2_STUCK_SECONDS)
		{
			actor->stuck_flag = TRUE;
			if (ai_movement_halo2_is_following_path(actor_index))
			{
				if (++actor->path_exclusion_mask > AI_MOVEMENT_HALO2_LAST_PATH_EXCLUSION_MASK)
					actor->path_exclusion_mask = 0;
				actor->stuck_ticks = 0;
			}
		}
	}
	else
	{
		actor->stuck_flag = FALSE;
		actor->stuck_reference_position = actor->position;
		actor->stuck_ticks = 0;
	}
	/* the path recovery behavior comes with the behaviors */
	if (actor->isolated_search_count > AI_MOVEMENT_HALO2_ISOLATED_SEARCH_LIMIT)
		actor->isolated_search_count = 0;
	if (actor->moving_flag)
		actor->can_turn_freely = FALSE;
	movement = ai_movement_halo2_settings(actor);
	if ((!movement || !(movement->flags & AI_MOVEMENT_HALO2_NO_CROUCH_FLAG)) && !actor->is_passenger)
		should_crouch = actor->has_valid_path && actor->moving_flag ? actor->should_crouch_while_moving :
			actor->should_crouch_at_rest;
	actor->is_crouching = should_crouch;
	if (should_crouch)
		actor->unit_action_requests |= AI_MOVEMENT_HALO2_CROUCH_REQUEST_FLAG;
	else
		actor->unit_action_requests &= ~AI_MOVEMENT_HALO2_CROUCH_REQUEST_FLAG;
	/* the idle animations come with the animations */
}

void ai_movement_halo2_schedule_periodic_updates(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_globals_halo2 *globals = (struct ai_globals_halo2 *)main_halo2_storage.ai_globals;
	struct main_halo2_game_time *time = ai_movement_halo2_time();
	real seconds_per_tick = time && time->seconds_per_tick > 0.0f ? time->seconds_per_tick : 1.0f / 30.0f;
	boolean update_path = FALSE, update_tracking = FALSE;

	if (!actor || !globals)
		return;
	actor->path_update_ticks++;
	actor->tracking_update_ticks++;
	if (ai_path_halo2_actor_can_update_location(actor_index))
	{
		if (!globals->path_update_used && actor->path_update_ticks > globals->path_wait_threshold &&
			(real)actor->path_update_ticks * seconds_per_tick > AI_MOVEMENT_HALO2_PERIODIC_UPDATE_INTERVAL)
		{
			actor->path_update_ticks = 0;
			globals->path_update_used = TRUE;
			update_path = TRUE;
		}
		else if (actor->path_update_ticks > globals->longest_path_wait)
			globals->longest_path_wait = actor->path_update_ticks;
	}
	actor->can_update_path = update_path;
	if (!globals->tracking_update_used && actor->tracking_update_ticks > globals->tracking_wait_threshold &&
		(real)actor->tracking_update_ticks * seconds_per_tick > AI_MOVEMENT_HALO2_PERIODIC_UPDATE_INTERVAL)
	{
		actor->tracking_update_ticks = 0;
		globals->tracking_update_used = TRUE;
		update_tracking = TRUE;
	}
	else if (actor->tracking_update_ticks > globals->longest_tracking_wait)
		globals->longest_tracking_wait = actor->tracking_update_ticks;
	actor->is_tracking_update_due = update_tracking;
}

#endif
