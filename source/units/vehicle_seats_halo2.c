/*
VEHICLE_SEATS_HALO2.C

Halo 2's vehicle seats (vehicles_halo2.h): which seat a unit may take, the
best one offered to it, getting in, and the vehicle's driver and gunner.

What the Xbox does that isn't here yet (each waits for its system):
- the seat's entry animation (S5f): the search skips K
  unit_choose_seat_entry_animation and the seat label's mode test, and
  measures only to the seat's marker; entry skips the animation as K's
  skips_entry_animation path does, so seating finishes at once;
- unit actions (K unit_actions.cpp): the rider's pose reset, the offhand
  drop, stowing a weapon it can't use there, the seat's closing animation;
- boarding, ejection, exits, the flip, AI riders and seat reservations;
- weapons that keep a unit out of a driver's or gunner's seat, the
  objects in the player's line to the vehicle (the trace sees the level
  only, collision_bsp_halo2.c).
Markers are the default pose's (object_markers_halo2.c).

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/characters/unit_object_type.cpp, unit_actions.cpp, units.cpp;
K/src/players/player_interaction.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "units/vehicles_halo2.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_markers_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "units/unit_animation_halo2.h"
#include "units/bipeds_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "animations/animation_state_halo2.h"
#include "physics/physlib_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "game/players_halo2.h"
#include "game/game_engine_halo2.h"
#include "tag_files/tag_groups.h"
#include "cache/cache_files_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K unit_record.h _unit_block_player_entry_bit */
	_vehicle_seats_halo2_block_player_entry_bit = 12,
	/* K k_unit_entry_marker_count */
	VEHICLE_SEATS_HALO2_ENTRY_MARKERS = 4,
	/* K k_unit_seat_search_limit */
	VEHICLE_SEATS_HALO2_SEARCH_LIMIT = 64,
	/* K unit_object_type.cpp _unit_gun_for_parent_bit */
	VEHICLE_SEATS_HALO2_GUN_FOR_PARENT_BIT = 25,
};

/* K _seat_rank_* (unit_object_type.h) */
enum
{
	_vehicle_seat_halo2_rank_none = 0,
	_vehicle_seat_halo2_rank_friendly_occupant,
	_vehicle_seat_halo2_rank_available,
	_vehicle_seat_halo2_rank_boarding,
};

/* K k_non_driver_distance_scale, k_unit_half_turn */
#define VEHICLE_SEATS_HALO2_NON_DRIVER_DISTANCE_SCALE 1.5f
#define VEHICLE_SEATS_HALO2_HALF_TURN 3.1415927f

/* ---------- globals */

/* the headless seat test (ours): the vehicle kind to stand the player by */
static struct
{
	boolean checked;
	char const *kind;
	boolean placed;
	long vehicle_index;
	/* HALO_H2_ENGINE_SEAT_EXIT: the game tick the seated player is asked
	to get out at (-1 never), and whether it was */
	long exit_time;
	boolean exited;
	long exit_unit_index, exit_vehicle_index;
} vehicle_seats_halo2_test;

/* ---------- private code */

static struct unit_seat_definition_halo2 const *vehicle_seats_halo2_seat(
	long vehicle_index,
	short seat_index)
{
	struct unit_halo2 const *vehicle = unit_halo2_get(vehicle_index);
	struct unit_definition_halo2 const *definition = vehicle ?
		tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG, vehicle->object.definition_index) : NULL;

	if (!definition || seat_index < 0 || seat_index >= definition->unit.seats.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&definition->unit.seats, seat_index, struct unit_seat_definition_halo2);
}

static boolean vehicle_seats_halo2_flag(
	struct unit_seat_definition_halo2 const *seat,
	long bit)
{
	return (seat->flags >> bit) & 1;
}

static real vehicle_seats_halo2_normalize(
	real_vector3d *vector)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (length > 0.0f)
	{
		vector->i /= length;
		vector->j /= length;
		vector->k /= length;
	}
	return length;
}

/* K unit_vector3f_angle_between: the angle of two unit vectors */
static real vehicle_seats_halo2_angle_between(
	real_vector3d const *a,
	real_vector3d const *b)
{
	real dot = a->i * b->i + a->j * b->j + a->k * b->k;

	dot = dot > 1.0f ? 1.0f : (dot < -1.0f ? -1.0f : dot);
	return (real)acos(dot);
}

/* K object_root_read_velocities, the linear part: the topmost parent's */
static void vehicle_seats_halo2_root_velocity(
	long object_index,
	real_vector3d *velocity)
{
	struct object_halo2 const *object = object_halo2_get(object_index);

	while (object && object->parent_index != NONE)
		object = object_halo2_get(object->parent_index);
	*velocity = object ? object->linear_velocity : *velocity;
}

/* K vehicle_seat_accepts_approach (unit_object_type.cpp @retail 0xc9040):
the seat's marker in reach of the unit's eyes, within its aim and against
the marker's forward, the roots' relative speed within bounds */
static boolean vehicle_seats_halo2_accepts_approach(
	long vehicle_index,
	long unit_index,
	struct unit_seat_definition_halo2 const *seat,
	real_point3d const *position,
	real_vector3d const *forward)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	real_point3d eye;
	real_vector3d direction, unit_velocity, vehicle_velocity;
	real distance, dx, dy, dz;

	unit_halo2_eye_position(unit_index, &eye);
	direction.i = position->x - eye.x;
	direction.j = position->y - eye.y;
	direction.k = position->z - eye.z;
	distance = vehicle_seats_halo2_normalize(&direction);
	if (!(seat->entry_distance > distance &&
		seat->maximum_aim_angle >= vehicle_seats_halo2_angle_between(&unit->aim_direction, &direction) &&
		seat->maximum_approach_angle >= VEHICLE_SEATS_HALO2_HALF_TURN - vehicle_seats_halo2_angle_between(forward, &direction)))
	{
		return FALSE;
	}
	memset(&unit_velocity, 0, sizeof(unit_velocity));
	memset(&vehicle_velocity, 0, sizeof(vehicle_velocity));
	vehicle_seats_halo2_root_velocity(unit_index, &unit_velocity);
	vehicle_seats_halo2_root_velocity(vehicle_index, &vehicle_velocity);
	dx = unit_velocity.i - vehicle_velocity.i;
	dy = unit_velocity.j - vehicle_velocity.j;
	dz = unit_velocity.k - vehicle_velocity.k;
	return seat->maximum_relative_speed >= (real)sqrt(dz * dz + dy * dy + dx * dx);
}

/* K vehicle_seat_is_in_reach (@retail 0xc6fb0): one of the seat's entry
markers, at most four, passes the approach */
static boolean vehicle_seats_halo2_in_reach(
	long vehicle_index,
	long unit_index,
	short seat_index)
{
	struct unit_seat_definition_halo2 const *seat = vehicle_seats_halo2_seat(vehicle_index, seat_index);
	struct object_marker_halo2 markers[VEHICLE_SEATS_HALO2_ENTRY_MARKERS];
	long count, i;

	if (!seat)
		return FALSE;
	count = object_halo2_find_markers(vehicle_index, seat->entry_marker_name, markers, VEHICLE_SEATS_HALO2_ENTRY_MARKERS);
	for (i = 0; i < count; i++)
	{
		if (vehicle_seats_halo2_accepts_approach(vehicle_index, unit_index, seat, &markers[i].matrix.position,
			&markers[i].matrix.forward))
		{
			return TRUE;
		}
	}
	return FALSE;
}

/* K unit_seat_find_seated_child (units.cpp): the unit in the seat, NONE */
static long vehicle_seats_halo2_seated_child(
	long vehicle_index,
	short seat_index)
{
	long child_index;

	for (child_index = object_halo2_get(vehicle_index)->first_child_index; child_index != NONE;
		child_index = object_halo2_get(child_index)->next_sibling_index)
	{
		struct unit_halo2 const *child = unit_halo2_get(child_index);

		if (child && child->parent_seat_index == seat_index)
			return child_index;
	}
	return NONE;
}

/* K vehicle_seat_can_take_unit (unit_object_type.cpp @retail 0xc92c0):
access, occupancy and, for a player, a clear line to the vehicle's root.
Outside multiplayer an enemy aboard rules out ordinary seats */
static boolean vehicle_seats_halo2_can_take_unit(
	long unit_index,
	long vehicle_index,
	short seat_index,
	long *blocker_index,
	boolean *is_boarding_seat)
{
	struct unit_halo2 const *vehicle = unit_halo2_get(vehicle_index);
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct unit_seat_definition_halo2 const *seat = vehicle_seats_halo2_seat(vehicle_index, seat_index);
	struct main_halo2_current_game *game = main_halo2_current_game();
	boolean result = TRUE, occupied = FALSE, boarding, enemy_aboard = FALSE, target_hostile = FALSE;
	long occupant_index = NONE, child_index, target_seat;

	if (!vehicle || !unit || !seat)
		return FALSE;
	boarding = vehicle_seats_halo2_flag(seat, _unit_seat_halo2_is_boarding_seat_bit);
	target_seat = boarding ? seat->boarding_target_seat : NONE;
	if (unit_index == vehicle_index)
		result = FALSE;
	if (unit->controlling_player != NONE && ((vehicle->state_flags >> _vehicle_seats_halo2_block_player_entry_bit) & 1))
		result = FALSE;
	if (unit->controlling_player == NONE && vehicle_seats_halo2_flag(seat, _unit_seat_halo2_excludes_nonplayers_bit))
		result = FALSE;
	if (unit->controlling_player != NONE && vehicle_seats_halo2_flag(seat, _unit_seat_halo2_excludes_players_bit))
		result = FALSE;
	/* (K unit_rider_iterator: the vehicle's seated children) */
	for (child_index = vehicle->object.first_child_index; child_index != NONE;
		child_index = object_halo2_get(child_index)->next_sibling_index)
	{
		struct unit_halo2 const *rider = unit_halo2_get(child_index);

		if (!rider)
			continue;
		if (rider->parent_seat_index == seat_index)
		{
			occupied = TRUE;
			occupant_index = child_index;
		}
		else if (boarding && rider->parent_seat_index == target_seat)
		{
			target_hostile = game_allegiances_halo2_team_hostile(unit->team, rider->team);
		}
		else if (rider->parent_seat_index != NONE && unit->team != NONE &&
			game_allegiances_halo2_team_hostile(unit->team, rider->team))
		{
			enemy_aboard = TRUE;
		}
	}
	if (result)
	{
		if (!boarding)
		{
			if (occupied || (enemy_aboard && !(game && game->options.game_mode == _main_halo2_game_mode_multiplayer)))
				result = FALSE;
		}
		else if (occupied)
		{
			result = FALSE;
		}
		else if (target_seat == NONE)
		{
			if (vehicle_seats_halo2_flag(seat, _unit_seat_halo2_requires_enemy_bit) && !enemy_aboard)
				result = FALSE;
		}
		else if (!target_hostile)
		{
			result = FALSE;
		}
	}
	if (blocker_index)
		*blocker_index = occupant_index;
	if (is_boarding_seat)
		*is_boarding_seat = boarding;
	if (result && unit->controlling_player != NONE)
	{
		/* the level between the player's center of mass and the root's */
		long root_index = vehicle_index;
		real_point3d origin, target;
		real_vector3d direction;
		struct collision_halo2_result collision;

		while (object_halo2_get(root_index)->parent_index != NONE)
			root_index = object_halo2_get(root_index)->parent_index;
		physlib_halo2_object_center_of_mass(unit_index, &origin);
		physlib_halo2_object_center_of_mass(root_index, &target);
		direction.i = target.x - origin.x;
		direction.j = target.y - origin.y;
		direction.k = target.z - origin.z;
		if (collision_halo2_trace_line(COLLISION_HALO2_LEVEL_FLAG | COLLISION_HALO2_INSTANCES_FLAG, &origin, &direction,
			unit_index, &collision))
		{
			result = FALSE;
		}
	}
	return result;
}

/* the best seat found so far (K unit_find_best_seat's outputs) */
struct vehicle_seats_halo2_search
{
	long vehicle_index;
	short seat_index;
	short rank;
	real distance;
	boolean driver_seat;
};

/* K unit_find_best_seat (unit_object_type.cpp @retail 0xc8bb0) over the
vehicle's own seats (K unit_collect_seats also visits its attached
units): in reach, admitted, the highest rank or the nearest, the best
kept across every vehicle searched; while a driver's seat leads, the
others count 1.5 times as far. (A friendly actor's
seat, ranked lowest, comes with the AI's riders) */
static void vehicle_seats_halo2_find_best(
	long unit_index,
	long vehicle_index,
	struct vehicle_seats_halo2_search *best)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct unit_halo2 const *vehicle = unit_halo2_get(vehicle_index);
	struct unit_definition_halo2 const *definition = vehicle ?
		tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG, vehicle->object.definition_index) : NULL;
	short seat;
	real_point3d center;

	if (!unit || !definition)
		return;
	if (unit->controlling_player != NONE && ((vehicle->state_flags >> _vehicle_seats_halo2_block_player_entry_bit) & 1))
		return;
	/* (K measures from bounds_center, which the objects don't keep yet: the
	unit's center of mass stands in) */
	physlib_halo2_object_center_of_mass(unit_index, &center);
	for (seat = 0; seat < definition->unit.seats.count && seat < VEHICLE_SEATS_HALO2_SEARCH_LIMIT; seat++)
	{
		struct unit_seat_definition_halo2 const *seat_definition = vehicle_seats_halo2_seat(vehicle_index, seat);
		struct object_marker_halo2 marker;
		boolean boarding = FALSE, driver;
		long blocker = NONE;
		short seat_rank;
		real distance, scale, dx, dy, dz;

		if (!seat_definition)
			continue;
		if (unit->controlling_player == NONE ? vehicle_seats_halo2_flag(seat_definition, _unit_seat_halo2_excludes_nonplayers_bit) :
			vehicle_seats_halo2_flag(seat_definition, _unit_seat_halo2_excludes_players_bit))
		{
			continue;
		}
		if (!vehicle_seats_halo2_in_reach(vehicle_index, unit_index, seat))
			continue;
		/* (the entry animation's start: S5f; the seat's marker only) */
		object_halo2_find_markers(vehicle_index, seat_definition->marker_name, &marker, 1);
		dx = center.x - marker.matrix.position.x;
		dy = center.y - marker.matrix.position.y;
		dz = center.z - marker.matrix.position.z;
		distance = (real)sqrt(dz * dz + dy * dy + dx * dx);
		if (vehicle_seats_halo2_flag(seat_definition, _unit_seat_halo2_requires_driver_bit) && vehicle->driver_index == NONE)
			continue;
		if (seat_definition->label == NONE)
			continue;
		if (vehicle_seats_halo2_can_take_unit(unit_index, vehicle_index, seat, &blocker, &boarding))
			seat_rank = boarding ? _vehicle_seat_halo2_rank_boarding : _vehicle_seat_halo2_rank_available;
		else
			continue;
		driver = vehicle_seats_halo2_flag(seat_definition, _unit_seat_halo2_can_steer_bit);
		scale = best->driver_seat && !driver ? VEHICLE_SEATS_HALO2_NON_DRIVER_DISTANCE_SCALE : 1.0f;
		if (best->seat_index == NONE || seat_rank > best->rank || best->distance > scale * distance)
		{
			best->vehicle_index = vehicle_index;
			best->seat_index = seat;
			best->rank = seat_rank;
			best->distance = distance;
			best->driver_seat = driver;
		}
	}
}

/* K unit_action_attach_to_seat (unit_actions.cpp @retail 0xea1f0), with no
entry animation (K unit_action_vehicle_entry @retail 0xea830 then seats it
at once: unit_action_finalize_seat_occupancy @retail 0xea6b0): the rider
attached at the seat's marker (K object_attach_by_markers), its seat, the
vehicle's driver and gunner, the player's view turned to the vehicle's
facing for a driver's seat */
static boolean vehicle_seats_halo2_attach(
	long unit_index,
	long vehicle_index,
	short seat_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_halo2 *vehicle = unit_halo2_get(vehicle_index);
	struct unit_seat_definition_halo2 const *seat = vehicle_seats_halo2_seat(vehicle_index, seat_index);
	struct object_marker_halo2 marker;

	if (!unit || !vehicle || !seat || unit->object.parent_index != NONE ||
		!vehicle_seats_halo2_can_take_unit(unit_index, vehicle_index, seat_index, NULL, NULL))
	{
		return FALSE;
	}
	object_halo2_find_markers(vehicle_index, seat->marker_name, &marker, 1);
	object_halo2_attach(vehicle_index, unit_index);
	if (unit->object.parent_index != vehicle_index)
		return FALSE;
	/* K object_attach_by_markers: the child's origin at the marker, on its node */
	unit->object.attached_node_index = (signed char)marker.node_index;
	unit->object.position = marker.node_matrix.position;
	unit->object.forward = marker.node_matrix.forward;
	unit->object.up = marker.node_matrix.up;
	unit->parent_seat_index = seat_index;
	vehicle_halo2_update_driver_and_gunner(vehicle_index);
	/* a rider that isn't a vehicle: its weapon checked against the seat,
	then the seat's label as its mode, the idle without an entry animation
	(K unit_animation_base_change, tries-default-set) */
	if (object_halo2_header_get(unit_index)->type != _object_halo2_vehicle)
	{
		long const current = string_id_halo2_resolve(_halo2_string_id_current);
		long weapon_index = unit->primary_weapon_slot != NONE ? unit->weapon_object_indices[unit->primary_weapon_slot] : NONE;

		/* the offhand's weapon dropped (K's request again), then a primary
		the seat's mode can't ready: dropped with the hand left empty if
		it can't be stowed, unless multiplayer lets a carrier drive, else
		stowed; then the hand takes its default names (K unit_actions.cpp's
		unit_action_attach_to_seat) */
		unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_offhand);
		unit = unit_halo2_get(unit_index);
		weapon_index = unit->primary_weapon_slot != NONE ? unit->weapon_object_indices[unit->primary_weapon_slot] : NONE;
		if (weapon_index == NONE)
			unit_halo2_reset_weapon_animations(unit_index, TRUE);
		else if (!unit_halo2_can_ready_weapon(unit_index, NONE, weapon_index))
		{
			struct object_halo2 const *weapon = object_halo2_get(weapon_index);
			struct weapon_definition_halo2 const *definition = weapon ?
				tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->definition_index) : NULL;
			struct main_halo2_current_game const *game = main_halo2_current_game();

			if (definition && ((definition->flags >> _weapon_definition_halo2_cannot_be_stowed_bit) & 1) &&
				!(game && game->options.game_mode == _main_halo2_game_mode_multiplayer &&
					game_engine_halo2_carrier_can_use_vehicles()))
			{
				unit_halo2_action_drop_weapon(unit_index, _unit_halo2_hand_primary, TRUE);
			}
			else
			{
				unit_halo2_stow_weapon(unit_index, TRUE);
			}
			unit_halo2_reset_weapon_animations(unit_index, TRUE);
		}
		unit = unit_halo2_get(unit_index);
		unit_animation_halo2_base_change(unit_index, seat->label, current, current,
			string_id_halo2_resolve(_halo2_animation_idle), 0.0f, FALSE, ANIMATION_SET_HALO2_TRIES_DEFAULT_SET_FLAG);
	}
	/* no entry animation: no blend into the seat (K object_cancel_pose_blend) */
	if (animation_state_halo2_get(unit_index))
		object_halo2_cancel_pose_blend(unit_index);
	memset(&unit->smoothed_ride_acceleration, 0, sizeof(unit->smoothed_ride_acceleration));
	memset(&unit->local_ride_acceleration, 0, sizeof(unit->local_ride_acceleration));
	unit->seat_impulse_ticks = 0;
	/* the rider's nodes before the game hears of the seat (K
	object_refresh_nodes_and_bounds) */
	object_halo2_refresh_nodes(unit_index);
	/* K unit_action_finalize_seat_occupancy: the rider hidden or shown as the
	seat says (K object_hide_or_show; hiding by region and the seat's
	closing come with damage regions and the vehicle's animations) */
	if (vehicle_seats_halo2_flag(seat, _unit_seat_halo2_hides_rider_bit))
		unit->object.object_flags |= 1UL << _object_halo2_hidden_bit;
	else
		unit->object.object_flags &= ~(1UL << _object_halo2_hidden_bit);
	if (unit->controlling_player != NONE && vehicle_seats_halo2_flag(seat, _unit_seat_halo2_can_steer_bit))
		unit->facing_goal = vehicle->object.forward; /* (K player_control_point_view) */
	return TRUE;
}

/* ---------- public code */

/* K unit_action_leave_vehicle_seat (unit_actions.cpp @retail 0xea8e0): the
rider out of its seat: the vehicle remembered as its last, detached (its
bodies back in the world) and woken, shown; a rider that isn't a vehicle
with an empty main hand draws its most recent weapon for the stance's mode,
then stands up on its root (K unit_action_align_to_root @retail 0xee460:
the airborne action, idle when hurried); the vehicle's driver and gunner
chosen again; a biped placed clear of the vehicle (K
biped_place_after_vehicle_exit); the nodes refreshed; the ride measured
again. (Not here: the seat's opening animation, K
vehicle_seat_request_opening, comes with the vehicles' animations; the
network's changed flag with the replication; the AI's and the player's
exit notices, K ai_actor_vehicle_exited and ai_player_vehicle_exited,
with the AI's vehicles; K damage_on_vehicle_exit with the vehicles'
damage) */
void unit_halo2_action_leave_vehicle_seat(
	long unit_index,
	boolean hurried)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	boolean is_vehicle = object_halo2_header_get(unit_index)->type == _object_halo2_vehicle;
	long vehicle_index = unit->object.parent_index;
	long mode_name = NONE, action_name = NONE;

	if (vehicle_index == NONE || unit->parent_seat_index == NONE)
		return;
	if (!is_vehicle)
	{
		mode_name = unit_animation_halo2_mode_from_stance(unit_index, FALSE, TRUE);
		action_name = string_id_halo2_resolve(hurried ? _halo2_animation_idle : _halo2_animation_airborne);
	}
	unit->last_vehicle_index = vehicle_index;
	unit->last_vehicle_interaction_time = time ? time->game_time : 0;
	unit->parent_seat_index = NONE;
	object_halo2_detach(unit_index);
	object_halo2_set_physics_at_rest(unit_index, FALSE);
	unit = unit_halo2_get(unit_index);
	unit->object.object_flags &= ~(1UL << _object_halo2_hidden_bit);
	if (!is_vehicle)
	{
		real_point3d position;
		real_vector3d forward;
		real_vector3d const up = { 0.0f, 0.0f, 1.0f };

		if (unit->primary_weapon_slot == NONE || unit->weapon_object_indices[unit->primary_weapon_slot] == NONE)
		{
			unit->desired_primary_slot = (signed char)unit_halo2_find_next_weapon_slot(unit_index, NONE, 0);
			unit_halo2_draw_weapon(unit_index, mode_name);
		}
		/* K unit_action_align_to_root */
		if (object_halo2_root_alignment(unit_index, &position, &forward))
			object_halo2_set_position_and_axes(unit_index, &position, &forward, &up);
		if (mode_name != NONE && action_name != NONE)
		{
			long const current = string_id_halo2_resolve(_halo2_string_id_current);

			unit_animation_halo2_base_change(unit_index, mode_name, current, current, action_name, 0.0f, FALSE,
				ANIMATION_SET_HALO2_TRIES_DEFAULT_SET_FLAG);
		}
		object_halo2_reset_root_pose(unit_index);
		object_halo2_refresh_nodes(unit_index);
	}
	vehicle_halo2_update_driver_and_gunner(vehicle_index);
	if (!is_vehicle && object_halo2_header_get(unit_index)->type == _object_halo2_biped)
		biped_halo2_place_after_vehicle_exit(unit_index, vehicle_index);
	object_halo2_refresh_nodes(unit_index);
	unit_halo2_reset_ride_acceleration(unit_index);
}

boolean unit_halo2_request_vehicle_exit_immediate(
	long unit_index)
{
	object_halo2_wake(unit_index);
	unit_halo2_action_leave_vehicle_seat(unit_index, FALSE);
	return TRUE;
}

/* K vehicle_update_driver_and_gunner (unit_object_type.cpp @retail
0xcc810): a parent unit as the gunner where the tag says so; then each
seated child on the ordinary pass (boarders, whose pass needs the board
action, come with boarding): a steering seat drives while the vehicle has
no controller and no driver, a weapon seat (or a player gunner's seat)
guns and may take over from a driver who guns too; an unseated child that
guns for its parent; each child's own riders in turn. (The AI's driver
change comes with the AI) */
void vehicle_halo2_update_driver_and_gunner(
	long vehicle_index)
{
	struct unit_halo2 *vehicle = unit_halo2_get(vehicle_index);
	struct unit_definition_halo2 const *definition = vehicle ?
		tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG, vehicle->object.definition_index) : NULL;
	long child_index;

	if (!vehicle || !definition)
		return;
	vehicle->driver_index = NONE;
	vehicle->gunner_index = NONE;
	if (((definition->unit.flags >> _unit_definition_halo2_parent_is_gunner_bit) & 1) &&
		vehicle->object.parent_index != NONE && vehicle->actor_index == NONE && unit_halo2_get(vehicle->object.parent_index))
	{
		vehicle->gunner_index = vehicle->object.parent_index;
	}
	for (child_index = vehicle->object.first_child_index; child_index != NONE;
		child_index = object_halo2_get(child_index)->next_sibling_index)
	{
		struct unit_halo2 const *child = unit_halo2_get(child_index);

		if (!child)
			continue;
		if (child->parent_seat_index != NONE)
		{
			struct unit_seat_definition_halo2 const *seat = vehicle_seats_halo2_seat(vehicle_index, child->parent_seat_index);
			boolean driver, gunner;

			if (!seat || vehicle_seats_halo2_flag(seat, _unit_seat_halo2_is_boarding_seat_bit))
				continue;
			driver = vehicle_seats_halo2_flag(seat, _unit_seat_halo2_can_steer_bit);
			gunner = vehicle_seats_halo2_flag(seat, _unit_seat_halo2_controls_weapon_bit) ||
				(vehicle_seats_halo2_flag(seat, _unit_seat_halo2_player_gunner_bit) && child->controlling_player != NONE);
			if (driver && !((vehicle->state_flags >> _unit_halo2_controlled_bit) & 1) && vehicle->driver_index == NONE)
			{
				vehicle->driver_index = child_index;
				if (gunner && vehicle->gunner_index == NONE)
					vehicle->gunner_index = child_index;
			}
			else if (gunner && (vehicle->gunner_index == NONE || vehicle->gunner_index == vehicle->driver_index))
			{
				vehicle->gunner_index = child_index;
			}
		}
		else
		{
			struct unit_definition_halo2 const *child_definition = tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG,
				child->object.definition_index);

			if (child_definition && ((child_definition->unit.flags >> VEHICLE_SEATS_HALO2_GUN_FOR_PARENT_BIT) & 1) &&
				(vehicle->gunner_index == NONE || vehicle->gunner_index == vehicle->driver_index))
			{
				vehicle->gunner_index = child_index;
			}
		}
		vehicle_halo2_update_driver_and_gunner(child_index);
	}
}

/* K player_interaction_consider_vehicle (player_interaction.cpp @retail
0x151430) over every vehicle, then the seat's entry (K
player_perform_action_requests, _interaction_available_seat): TRUE once
the player's unit is seated. (Over the vehicles in reach: K's search by
the partitions comes with them; overturned vehicles' flips come with the
flip) */
boolean vehicle_halo2_player_enter(
	long player_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct unit_halo2 const *unit = player && player->unit_index != NONE ? unit_halo2_get(player->unit_index) : NULL;
	struct vehicle_seats_halo2_search best = { NONE, NONE, _vehicle_seat_halo2_rank_none, 0.0f, FALSE };
	long index;

	if (!unit || unit->object.parent_index != NONE || !objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return FALSE;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct vehicle_halo2 const *vehicle = vehicle_halo2_get(index);

		if (!vehicle || ((vehicle->unit.object.vitality_flags >> _object_halo2_body_depleted_bit) & 1))
			continue;
		vehicle_seats_halo2_find_best(player->unit_index, index, &best);
	}
	if (best.vehicle_index == NONE || best.rank < _vehicle_seat_halo2_rank_available)
		return FALSE;
	return vehicle_seats_halo2_attach(player->unit_index, best.vehicle_index, best.seat_index);
}

/* (ours, the seat test's exit, HALO_H2_ENGINE_SEAT_EXIT=<game tick>): at
that tick a seated player's unit is asked to get out as K's scripts and
AI ask (the immediate exit request), and the log says where it went:
"now: seat test: exit: unit U left vehicle V at x y z, vehicle at x y z
forward i j, parent P, overlaps N, vehicle overlapped 0|1" (what its
body's shape overlaps where it stands: the vehicle's main body among them
or not), and the same line at the end of the run ("end: ...") */
static void vehicle_seats_halo2_test_describe_exit(
	char const *when,
	long unit_index,
	long vehicle_index,
	void (*print)(char const *format, ...))
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct object_halo2 const *vehicle = object_halo2_get(vehicle_index);
	int overlapped[16];
	int overlaps = 0, body = physlib_halo2_object_main_body(unit_index), vehicle_body = physlib_halo2_object_main_body(vehicle_index), i;
	boolean vehicle_overlapped = FALSE;
	float position[3], rotation[4];

	if (!unit || !vehicle)
		return;
	if (body >= 0)
	{
		halo2_physics_body_get(body, position, rotation);
		overlaps = halo2_physics_body_overlaps(body, position, rotation, HALO2_LAYER_BIPED, (int)(unit_index & 0xFFFF),
			overlapped, 16);
		for (i = 0; i < overlaps && i < 16; i++)
			vehicle_overlapped = vehicle_overlapped || overlapped[i] == vehicle_body;
	}
	print("halo2 engine: %s: seat test: exit: unit %08lx left vehicle %08lx at %.4f %.4f %.4f, vehicle at %.4f %.4f %.4f "
		"forward %.4f %.4f, parent %08lx, overlaps %d, vehicle overlapped %d",
		when, (unsigned long)unit_index, (unsigned long)vehicle_index, unit->object.position.x, unit->object.position.y,
		unit->object.position.z, vehicle->position.x, vehicle->position.y, vehicle->position.z, vehicle->forward.i,
		vehicle->forward.j, (unsigned long)unit->object.parent_index, overlaps, vehicle_overlapped ? 1 : 0);
}

static void vehicle_seats_halo2_test_exit(
	void (*print)(char const *format, ...))
{
	struct players_halo2_globals *globals = players_halo2_globals();
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long player_index = globals ? globals->players_by_user[0] : NONE;
	struct player_halo2 const *player = player_index != NONE ? player_halo2_get(player_index) : NULL;
	long unit_index = player ? player->unit_index : NONE;
	struct unit_halo2 const *unit = unit_index != NONE ? unit_halo2_get(unit_index) : NULL;

	if (!time || time->game_time < vehicle_seats_halo2_test.exit_time || !unit || unit->object.parent_index == NONE ||
		unit->parent_seat_index == NONE)
	{
		return;
	}
	vehicle_seats_halo2_test.exited = TRUE;
	vehicle_seats_halo2_test.exit_unit_index = unit_index;
	vehicle_seats_halo2_test.exit_vehicle_index = unit->object.parent_index;
	unit_halo2_request_vehicle_exit_immediate(unit_index);
	vehicle_seats_halo2_test_describe_exit("now", unit_index, vehicle_seats_halo2_test.exit_vehicle_index, print);
}

/* the headless seat test (ours, HALO_H2_ENGINE_SEAT_TEST=<part of a vehicle
tag's name>): once such a vehicle rests, local player 0's unit is stood
one world unit out along the driver seat's entry marker's forward, on the
ground below, and the yaw that faces the marker is logged for the
scripted input to use. Temporary test scaffolding, not Kirk's */
void vehicle_halo2_seat_test_update(
	void (*print)(char const *format, ...))
{
	struct players_halo2_globals *globals = players_halo2_globals();
	long index, player_index, unit_index, seat;
	struct player_halo2 const *player;

	if (!vehicle_seats_halo2_test.checked)
	{
		vehicle_seats_halo2_test.checked = TRUE;
		vehicle_seats_halo2_test.kind = getenv("HALO_H2_ENGINE_SEAT_TEST");
		vehicle_seats_halo2_test.vehicle_index = NONE;
		vehicle_seats_halo2_test.exit_time = getenv("HALO_H2_ENGINE_SEAT_EXIT") ? atol(getenv("HALO_H2_ENGINE_SEAT_EXIT")) : -1;
	}
	if (vehicle_seats_halo2_test.placed && vehicle_seats_halo2_test.exit_time >= 0 && !vehicle_seats_halo2_test.exited)
		vehicle_seats_halo2_test_exit(print);
	if (!vehicle_seats_halo2_test.kind || vehicle_seats_halo2_test.placed || !globals ||
		!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
	{
		return;
	}
	player_index = globals->players_by_user[0];
	player = player_index != NONE ? player_halo2_get(player_index) : NULL;
	unit_index = player ? player->unit_index : NONE;
	if (unit_index == NONE)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct vehicle_halo2 const *vehicle = vehicle_halo2_get(index);
		struct unit_definition_halo2 const *definition;

		if (!vehicle || !strstr(cache_files_halo2_tag_name(vehicle->unit.object.definition_index), vehicle_seats_halo2_test.kind) ||
			!((vehicle->unit.object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1))
		{
			continue;
		}
		definition = tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG, vehicle->unit.object.definition_index);
		for (seat = 0; definition && seat < definition->unit.seats.count; seat++)
		{
			struct unit_seat_definition_halo2 const *seat_definition = vehicle_seats_halo2_seat(index, (short)seat);
			struct object_marker_halo2 marker;
			struct collision_halo2_result collision;
			real_point3d stand;
			real_vector3d down = { { 0.0f, 0.0f, -4.0f } };
			float position[3], rotation[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
			int body = physlib_halo2_object_main_body(unit_index);
			struct unit_halo2 *unit = unit_halo2_get(unit_index);

			if (!seat_definition || !vehicle_seats_halo2_flag(seat_definition, _unit_seat_halo2_can_steer_bit))
				continue;
			object_halo2_find_markers(index, seat_definition->entry_marker_name, &marker, 1);
			stand.x = marker.matrix.position.x + marker.matrix.forward.i;
			stand.y = marker.matrix.position.y + marker.matrix.forward.j;
			stand.z = marker.matrix.position.z + 1.0f;
			if (collision_halo2_trace_line(COLLISION_HALO2_LEVEL_FLAG | COLLISION_HALO2_INSTANCES_FLAG, &stand, &down, NONE, &collision))
			{
				/* the unit's height above the ground where it stands now, kept */
				struct collision_halo2_result here;
				real_point3d from = unit->object.position;
				real height = 0.0f;

				from.z += 1.0f;
				if (collision_halo2_trace_line(COLLISION_HALO2_LEVEL_FLAG | COLLISION_HALO2_INSTANCES_FLAG, &from, &down, NONE, &here))
					height = unit->object.position.z - here.point.z;
				stand = collision.point;
				stand.z += height;
			}
			unit->object.position = stand;
			memset(&unit->object.linear_velocity, 0, sizeof(unit->object.linear_velocity));
			if (body >= 0)
			{
				float zero[3] = { 0.0f, 0.0f, 0.0f };

				position[0] = stand.x;
				position[1] = stand.y;
				position[2] = stand.z;
				halo2_physics_body_set(body, position, rotation, 1);
				halo2_physics_body_set_velocity(body, zero, zero);
			}
			vehicle_seats_halo2_test.placed = TRUE;
			vehicle_seats_halo2_test.vehicle_index = index;
			print("halo2 engine: seat test: player %08lx by vehicle %08lx seat %ld at %.4f %.4f %.4f, yaw %.6f, vehicle yaw %.6f",
				(unsigned long)unit_index, (unsigned long)index, seat, stand.x, stand.y, stand.z,
				(double)atan2(-marker.matrix.forward.j, -marker.matrix.forward.i),
				(double)atan2(vehicle->unit.object.forward.j, vehicle->unit.object.forward.i));
			return;
		}
	}
}

/* (ours, for the headless log) the seated units: "seat: unit U in vehicle V
seat S (driver D, gunner G)" */
void vehicle_halo2_describe_riders(
	char const *when,
	void (*print)(char const *format, ...))
{
	long index;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	if (vehicle_seats_halo2_test.exited)
		vehicle_seats_halo2_test_describe_exit(when, vehicle_seats_halo2_test.exit_unit_index,
			vehicle_seats_halo2_test.exit_vehicle_index, print);
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct unit_halo2 const *unit = unit_halo2_get(index);
		struct unit_halo2 const *parent;
		long sibling;
		boolean linked = FALSE;

		if (!unit || unit->object.parent_index == NONE || unit->parent_seat_index == NONE)
			continue;
		parent = unit_halo2_get(unit->object.parent_index);
		for (sibling = parent ? parent->object.first_child_index : NONE; sibling != NONE;
			sibling = object_halo2_get(sibling)->next_sibling_index)
		{
			linked = linked || sibling == index;
		}
		print("halo2 engine: %s: seat: unit %08lx in vehicle %08lx seat %d (driver %08lx, gunner %08lx), %s, player %08lx, "
			"power %.6f %.6f",
			when, (unsigned long)index, (unsigned long)unit->object.parent_index, unit->parent_seat_index,
			(unsigned long)(parent ? parent->driver_index : NONE), (unsigned long)(parent ? parent->gunner_index : NONE),
			linked ? "linked" : "unlinked", (unsigned long)unit->controlling_player,
			parent ? (double)parent->seat_power[_unit_halo2_driver_power] : 0.0,
			parent ? (double)parent->seat_power[_unit_halo2_gunner_power] : 0.0);
	}
}

#endif
