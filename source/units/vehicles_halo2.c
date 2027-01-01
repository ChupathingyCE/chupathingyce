/*
VEHICLES_HALO2.C

Halo 2's vehicles (vehicles_halo2.h): creation, placing and the tick.

What the Xbox does that isn't here yet (each waits for its system):
- animations (S5f): the open, close and idle base changes at creation and
  placing (K unit_animation_base_change), the driving overlays, the
  suspension's pose and unit_animation_advance_channels in the tick;
- phantoms (the Wraith's and Spectre's) and their forces;
- the flip, tricks, the engine wash and ground spray, fast regions, the
  fall damage to riders, the flight limits, a placed-dead unit.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/vehicles/vehicles.cpp, K/src/characters/unit_object_type.cpp.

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
#include "physics/physlib_halo2.h"
#include "cache/cache_files_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K unit_object_type.h k_unit_placement_*, unit_object_type.cpp
	k_object_exempt_from_cleanup, unit_record.h _unit_block_player_entry_bit */
	UNIT_PLACEMENT_HALO2_DEAD = 1 << 0,
	UNIT_PLACEMENT_HALO2_CLOSED = 1 << 1,
	UNIT_PLACEMENT_HALO2_BLOCK_ENTRY = 1 << 2,
	OBJECT_HALO2_EXEMPT_FROM_CLEANUP = 0x8000,
	_unit_halo2_block_player_entry_bit = 12,
};

/* the layout (K CHECK_SIZE and CHECK_OFFSET, vehicles.cpp) */
typedef char vehicle_halo2_size_check[sizeof(struct vehicle_halo2) == VEHICLE_HALO2_SIZE ? 1 : -1];
typedef char vehicle_halo2_driving_flags_check[offsetof(struct vehicle_halo2, driving_flags) == 0x348 ? 1 : -1];
typedef char vehicle_halo2_lift_speed_check[offsetof(struct vehicle_halo2, lift_speed) == 0x370 ? 1 : -1];
typedef char vehicle_halo2_contact_flags_check[offsetof(struct vehicle_halo2, contact_flags) == 0x38E ? 1 : -1];
typedef char vehicle_halo2_squad_check[offsetof(struct vehicle_halo2, squad_index) == 0x3A0 ? 1 : -1];
typedef char vehicle_halo2_overlays_check[offsetof(struct vehicle_halo2, acceleration_overlays) == 0x41C ? 1 : -1];
typedef char vehicle_halo2_driver_check[offsetof(struct vehicle_halo2, unit.driver_index) == 0x248 ? 1 : -1];
typedef char vehicle_halo2_power_check[offsetof(struct vehicle_halo2, unit.seat_power) == 0x25C ? 1 : -1];

/* ---------- private code */

static struct vehicle_definition_halo2 const *vehicle_halo2_definition(
	struct vehicle_halo2 const *vehicle)
{
	return tag_get(VEHICLE_DEFINITION_HALO2_GROUP_TAG, vehicle->unit.object.definition_index);
}

/* K vehicle_on_physics_detached (@retail 0xee9b0): the driving controls,
engine, suspension and tricks reset, the ground and animation caches
cleared, and a suspension update asked for at rest. A new vehicle starts
this way too */
static void vehicle_halo2_on_physics_detached(
	long vehicle_index)
{
	struct vehicle_halo2 *vehicle = vehicle_halo2_get(vehicle_index);
	long i;

	vehicle->idle_ticks = 0;
	vehicle->driving_flags = 0;
	vehicle->inverted_contact_ticks = 0;
	vehicle->airborne_ticks = 0;
	vehicle->flip_mode = 0;
	vehicle->flip_ticks = 0;
	vehicle->contact_ticks = 0;
	vehicle->trick = 0;
	vehicle->brake_ticks = 0;
	vehicle->shift_ticks = 0;
	vehicle->time_in_gear_ticks = 0;
	vehicle->upshift_ticks = 0;
	vehicle->downshift_ticks = 0;
	vehicle->contact_flags = 0;
	vehicle->trick_ticks = (unsigned char)NONE;
	vehicle->speed = 0.0f;
	vehicle->turn = 0.0f;
	vehicle->steering_angle = 0.0f;
	vehicle->unit.boost_cycle_time = 0.0f;
	vehicle->unit.boost_cooldown_time = 0.0f;
	vehicle->wheel_spin = 0.0f;
	vehicle->braked_wheel_spin = 0.0f;
	vehicle->left_wheel_spin = 0.0f;
	vehicle->right_wheel_spin = 0.0f;
	vehicle->turn_rate_fraction = 0.0f;
	vehicle->lift_speed = 0.0f;
	vehicle->engine_angular_velocity = 0.0f;
	vehicle->load_torque = 0.0f;
	vehicle->pending_gear = (signed char)VEHICLE_HALO2_NO_PENDING_GEAR;
	vehicle->engine_load = 0.0f;
	vehicle->gear = NONE;
	memset(vehicle->suspension_compression, 0, sizeof(vehicle->suspension_compression));
	memset(vehicle->suspension_samples, 0, sizeof(vehicle->suspension_samples));
	vehicle->script_query_value = 0;
	vehicle->driving_flags |= 1U << _vehicle_halo2_update_suspension_bit;
	physlib_halo2_object_center_of_mass(vehicle_index, &vehicle->support_position);
	vehicle->ground_query_time = NONE;
	vehicle->ground_surface_index = NONE;
	vehicle->ground_object_index = NONE;
	vehicle->ground_sector_index = NONE;
	vehicle->ground_bsp_key = NONE;
	vehicle->animation_graph_index = NONE;
	for (i = 0; i < VEHICLE_HALO2_DRIVING_OVERLAYS * VEHICLE_HALO2_OVERLAY_INDICES; i++)
		vehicle->driving_overlays[i] = NONE;
	for (i = 0; i < 3; i++)
	{
		vehicle->acceleration_overlays[i][0] = NONE;
		vehicle->acceleration_overlays[i][1] = NONE;
	}
}

/* K unit_apply_placement (unit_object_type.cpp @retail 0xc42e0), the
living part: the placed body fraction, players kept out, no cleanup. (A
unit placed dead waits for the units' death) */
static void vehicle_halo2_unit_apply_placement(
	long unit_index,
	struct scenario_unit_placement_halo2 const *placement)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);

	if (placement->initial_body_vitality > 0.0f)
		unit->object.body_vitality = placement->initial_body_vitality;
	if (placement->flags & UNIT_PLACEMENT_HALO2_BLOCK_ENTRY)
		unit->state_flags |= 1UL << _unit_halo2_block_player_entry_bit;
	unit->object.object_flags |= OBJECT_HALO2_EXEMPT_FROM_CLEANUP;
}

/* ---------- public code */

struct vehicle_halo2 *vehicle_halo2_get(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || header->type != _object_halo2_vehicle)
		return NULL;
	return (struct vehicle_halo2 *)object_halo2_get(object_index);
}

boolean vehicle_halo2_has_fixed_motion(
	long vehicle_index)
{
	struct vehicle_halo2 const *vehicle = vehicle_halo2_get(vehicle_index);

	return vehicle && ((vehicle->driving_flags >> _vehicle_halo2_fixed_motion_bit) & 1);
}

/* K vehicle_create (@retail 0xeeb80), after the unit's creation (K's type
hierarchy): a vehicle needs a physics model. (The open or idle animation
waits for S5f) */
boolean vehicle_halo2_create(
	long vehicle_index,
	struct object_halo2_placement const *placement)
{
	struct vehicle_halo2 *vehicle;
	struct vehicle_definition_halo2 const *definition;
	struct model_definition_halo2 const *model;

	if (!unit_halo2_create(vehicle_index, placement))
		return FALSE;
	vehicle = vehicle_halo2_get(vehicle_index);
	definition = vehicle ? vehicle_halo2_definition(vehicle) : NULL;
	model = definition && definition->object.model.index != NONE ?
		tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->object.model.index) : NULL;
	if (!model || model->physics_model_index == NONE)
		return FALSE;
	vehicle->squad_index = NONE;
	vehicle->next_squad_vehicle_index = NONE;
	vehicle->starting_location_name = 0; /* K _string_id_none */
	vehicle->script_reserved_seats = 0;
	vehicle->actor_reserved_seats = 0;
	vehicle_halo2_on_physics_detached(vehicle_index);
	if (definition->physics.flags & VEHICLE_PHYSICS_HALO2_DISABLE_STEP)
		object_halo2_set_physics_at_rest(vehicle_index, TRUE);
	return TRUE;
}

/* K vehicle_place (@retail 0xee910): the unit's placement. (A vehicle placed
closed skips to the end of its closing animation: S5f) */
void vehicle_halo2_place(
	long vehicle_index,
	void const *placement_record)
{
	vehicle_halo2_unit_apply_placement(vehicle_index, placement_record);
}

/* K vehicle_on_simulation_tick (@retail 0xefde0): TRUE to stay awake. Here
so far: the unit's tick and its driver's controls, the awake body's time,
an attached vehicle held at rest, a free one's drive (vehicle_drive_halo2.c),
the ground cache cleared and the support position. (Phantoms, the flip, crouch, regions, the riders' fall damage and
the animation channels wait for their systems) */
boolean vehicle_halo2_update(
	long vehicle_index)
{
	struct vehicle_halo2 *vehicle = vehicle_halo2_get(vehicle_index);
	struct vehicle_definition_halo2 const *definition = vehicle ? vehicle_halo2_definition(vehicle) : NULL;
	struct main_halo2_game_time const *time = main_halo2_game_time();
	boolean keep_awake = FALSE;

	if (!vehicle || !definition)
		return FALSE;
	keep_awake = unit_halo2_update(vehicle_index);
	if (!((vehicle->unit.object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1))
	{
		vehicle->unit.object.last_active_time = time ? time->game_time : 0;
		keep_awake = TRUE;
	}
	if (vehicle_halo2_take_crew_input(vehicle_index))
		keep_awake = TRUE;
	if (definition->type != _vehicle_halo2_no_drive &&
		((vehicle->unit.object.rigid_body_flags >> _object_halo2_physics_active_bit) & 1))
	{
		if (vehicle->unit.object.parent_index != NONE)
			object_halo2_set_physics_at_rest(vehicle_index, TRUE);
		else if (vehicle_halo2_drive(vehicle_index))
			keep_awake = TRUE;
	}
	/* a free body that isn't at rest wants the late update */
	if (vehicle->unit.object.parent_index == NONE && (vehicle->unit.object.physics_component_index == NONE ||
		!((vehicle->unit.object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1)))
	{
		keep_awake = TRUE;
	}
	vehicle->ground_surface_index = NONE;
	vehicle->unused_ground_index = NONE;
	vehicle->ground_object_index = NONE;
	vehicle->ground_bsp_key = NONE;
	physlib_halo2_object_center_of_mass(vehicle_index, &vehicle->support_position);
	return keep_awake;
}

void vehicles_halo2_describe(
	char const *when,
	void (*print)(char const *format, ...))
{
	long index, count = 0, resting = 0, with_bodies = 0;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct vehicle_halo2 const *vehicle = vehicle_halo2_get(index);

		if (!vehicle)
			continue;
		count++;
		if ((vehicle->unit.object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1)
			resting++;
		if (physlib_halo2_object_main_body(index) >= 0)
			with_bodies++;
	}
	print("halo2 engine: %s: vehicles: %ld (%ld resting, %ld with bodies)", when, count, resting, with_bodies);
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct vehicle_halo2 const *vehicle = vehicle_halo2_get(index);
		struct vehicle_definition_halo2 const *definition = vehicle ? vehicle_halo2_definition(vehicle) : NULL;

		if (!vehicle)
			continue;
		print("halo2 engine: %s: vehicle %08lx: %s type %d at %.4f %.4f %.4f up %.4f %.4f %.4f, speed %.4f, "
			"body %d, %s, parent %08lx, driver %08lx, gear %d, engine %.4f",
			when, (unsigned long)index, cache_files_halo2_tag_name(vehicle->unit.object.definition_index),
			definition ? definition->type : -1, vehicle->unit.object.position.x, vehicle->unit.object.position.y,
			vehicle->unit.object.position.z, vehicle->unit.object.up.i, vehicle->unit.object.up.j,
			vehicle->unit.object.up.k, vehicle->speed, physlib_halo2_object_main_body(index),
			((vehicle->unit.object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1) ? "resting" : "moving",
			(unsigned long)vehicle->unit.object.parent_index, (unsigned long)vehicle->unit.driver_index,
			vehicle->gear, vehicle->engine_angular_velocity);
	}
}

#endif
