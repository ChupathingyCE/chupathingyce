/*
VEHICLES_HALO2.H

Halo 2's vehicles (kind 3, beside vehicles.c): a vehicle's part of the
objects' memory after its unit's (K s_vehicle), its creation and placing,
its tick, its seats and its drive over the physics seam. Halo 1's
vehicles.c is untouched: nothing of it fits Halo 2's bodies.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/vehicles/vehicles.cpp, vehicle_physics_setup.cpp,
vehicle_ground_forces.cpp, vehicle_physics_step.cpp;
K/include/vehicles/vehicle_ground_forces.h. His physics library
(K/src/physics_library) is never read.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __VEHICLES_HALO2_H
#define __VEHICLES_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "units/units_halo2.h"

/* ---------- constants */

enum
{
	VEHICLE_HALO2_SIZE = 0x428,
	/* K k_vehicle_suspension_words: 0x390..0x3A0 */
	VEHICLE_HALO2_SUSPENSION_WORDS = 2,
	/* K k_driving_overlay_count, k_vehicle_overlay_index_count */
	VEHICLE_HALO2_DRIVING_OVERLAYS = 6,
	VEHICLE_HALO2_OVERLAY_INDICES = 2,
	/* K s_vehicle::gear and pending_gear */
	VEHICLE_HALO2_REVERSE_GEAR = 0,
	VEHICLE_HALO2_NO_PENDING_GEAR = 0xFE,
};

/* K s_vehicle_driving_flags (vehicle_ground_forces.h), by bit */
enum
{
	_vehicle_halo2_fast_regions_bit = 0,
	_vehicle_halo2_masked_fast_regions_bit = 1,
	_vehicle_halo2_fixed_motion_bit = 2,
	_vehicle_halo2_braking_bit = 3,
	_vehicle_halo2_boosting_bit = 4,
	_vehicle_halo2_handbrake_bit = 5,
	_vehicle_halo2_flipping_bit = 6,
	_vehicle_halo2_tracks_root_bit = 7,
	_vehicle_halo2_update_suspension_bit = 8,
	_vehicle_halo2_reversing_bit = 9,
};

/* ---------- structures */

/* K s_vehicle: the unit, then from driving_flags the vehicle's own state */
struct vehicle_halo2
{
	struct unit_halo2 unit;
	unsigned short driving_flags;    /* _vehicle_halo2_*_bit */
	unsigned char idle_ticks;
	unsigned char inverted_contact_ticks;
	unsigned char airborne_ticks;
	unsigned char flip_mode;
	unsigned char flip_ticks;
	unsigned char contact_ticks;
	unsigned char trick;
	unsigned char trick_ticks;
	unsigned short damage_flags;
	real speed;                      /* K s_vehicle_controls: forward or reverse */
	real turn;                       /* sideways or turning speed */
	real steering_angle;             /* radians */
	real wheel_spin;
	real braked_wheel_spin;
	real left_wheel_spin;
	real right_wheel_spin;
	real lift_speed;
	real turn_rate_fraction;
	real engine_angular_velocity;
	real load_torque;
	real engine_load;
	unsigned char brake_ticks;
	unsigned char shift_ticks;
	unsigned char time_in_gear_ticks;
	unsigned char upshift_ticks;
	unsigned char downshift_ticks;
	unsigned char unknown389[2];
	signed char gear;                /* NONE in neutral */
	signed char pending_gear;
	unsigned char unknown38d;
	short contact_flags;             /* a bit per friction point that slides or misses */
	long suspension_samples[VEHICLE_HALO2_SUSPENSION_WORDS];
	long suspension_compression[VEHICLE_HALO2_SUSPENSION_WORDS];
	long squad_index;
	long next_squad_vehicle_index;
	long starting_location_name;
	long script_query_value;
	long script_reserved_seats;
	long actor_reserved_seats;
	long ground_query_time;
	long ground_surface_index;
	long ground_sector_index;
	long unused_ground_index;
	long ground_object_index;
	long ground_bsp_key;
	real_point3d support_position;
	real root_speed;
	real root_throttle;
	real_point3d previous_root_position;
	real_vector3d root_displacement;
	real average_hover_compression;
	long animation_graph_index;
	short driving_overlays[VEHICLE_HALO2_DRIVING_OVERLAYS * VEHICLE_HALO2_OVERLAY_INDICES];
	short acceleration_overlays[3][VEHICLE_HALO2_OVERLAY_INDICES];
};

/* K s_object_child_iterator (unit_accessors.h): the walk over a unit's
riders */
struct unit_halo2_rider_iterator
{
	long root;
	long current; /* the root, or the variant child whose children are walked */
	long next; /* the next sibling to test, or NONE */
	long parent_index;
	long child_index;
	short parent_seat_index; /* NONE for a unit attached outside a seat */
};

/* ---------- prototypes/VEHICLES_HALO2.C */

/* the vehicle of a vehicle object, or NULL */
struct vehicle_halo2 *vehicle_halo2_get(long object_index);

/* the vehicle type's callbacks (object_types_halo2.c): K vehicle_create
(@retail 0xeeb80), vehicle_place (@retail 0xee910), vehicle_on_simulation_tick
(@retail 0xefde0) */
boolean vehicle_halo2_create(long vehicle_index, struct object_halo2_placement const *placement);
void vehicle_halo2_place(long vehicle_index, void const *placement_record);
boolean vehicle_halo2_update(long vehicle_index);

/* K physlib_component_build_vehicle_bodies's test: bodies fixed while the
vehicle has fixed motion */
boolean vehicle_halo2_has_fixed_motion(long vehicle_index);

/* ---------- prototypes/VEHICLE_SEATS_HALO2.C */

/* K vehicle_update_driver_and_gunner (unit_object_type.cpp @retail 0xcc810) */
void vehicle_halo2_update_driver_and_gunner(long vehicle_index);
/* K player_interaction_consider_vehicle and the seat's entry: TRUE once the
player's unit is seated */
boolean vehicle_halo2_player_enter(long player_index);
/* K unit_rider_iterator_begin (@retail 0xd0620) and unit_rider_iterator_next
(@retail 0xd0690) */
void unit_halo2_rider_iterator_begin(struct unit_halo2_rider_iterator *iterator, long object_index);
boolean unit_halo2_rider_iterator_next(struct unit_halo2_rider_iterator *iterator);
/* K vehicle_is_overturned (@retail 0xf5dc0) */
boolean vehicle_halo2_is_overturned(long object_index);
/* (ours, the headless seat test: HALO_H2_ENGINE_SEAT_TEST) */
void vehicle_halo2_seat_test_update(void (*print)(char const *format, ...));
/* (ours, for the headless log) the seated units */
void vehicle_halo2_describe_riders(char const *when, void (*print)(char const *format, ...));

/* ---------- prototypes/VEHICLE_DRIVE_HALO2.C */

/* K unit_update_control_input's crew part: the driver's controls; TRUE
with a driver */
boolean vehicle_halo2_take_crew_input(long vehicle_index);
/* K vehicle_on_simulation_tick's drive: TRUE to stay awake */
boolean vehicle_halo2_drive(long vehicle_index);

/* (ours, for the headless log and tests) "vehicles: N (R resting, B with
bodies)", then each vehicle's line */
void vehicles_halo2_describe(char const *when, void (*print)(char const *format, ...));

#endif

#endif
