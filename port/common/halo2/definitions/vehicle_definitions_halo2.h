/*
VEHICLE_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
vehicle tag ('vehi'), its physics (hover points, friction points, contact
geometry) and its gears.

Kirk's notice (K/include/vehicles/vehicle_tag_definition.h):
	A vehicle tag adds driving controls, gears and ground contacts to a
	unit. Start with s_vehicle_tag_definition. Its physics member
	(s_vehicle_physics_definition) holds the hover points, the friction
	points and the shapes used to find the ground under the vehicle.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/vehicles/vehicle_tag_definition.h, vehicle_ground_forces.h (the
hover and friction points), K/src/vehicles/vehicles.cpp:2026-2050 (the gear
and torque curve). Kirk's record derives from s_unit_definition; here it
starts with the whole unit (object_definitions_halo2.h). Count and pointer
pairs are blocks (their address an XPTR); bit fields Kirk names are bit
numbers (_..._bit).

MCC: the MCC reader still lists 'vehi' as pending (halo2_mcc_layouts.inc):
the contact geometry's element is 0x2A0 bytes on the Xbox and 0x310 on MCC.
That note names no other difference; the MCC check is S5g step 3's run
(PROGRESS-S5g.md).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __VEHICLE_DEFINITIONS_HALO2_H
#define __VEHICLE_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"
#include "object_definitions_halo2.h"

/* ---------- constants */

#define VEHICLE_DEFINITION_HALO2_GROUP_TAG 0x76656869UL /* 'vehi' */

/* K e_vehicle_physics_type (s_vehicle_definition_halo2.type) */
enum
{
	_vehicle_halo2_differential_drive = 0, /* turns by driving its two sides at different speeds */
	_vehicle_halo2_wheel_drive = 1,        /* steers with its wheels */
	_vehicle_halo2_hover = 3,              /* thrusts forward, sideways, up and down */
	_vehicle_halo2_skating = 4,            /* glides forward or sideways while it has grip */
	_vehicle_halo2_flight = 5,             /* flies forward, banks in turns and can roll or loop */
	_vehicle_halo2_no_drive = 6,           /* no driver controls, such as a fixed gun */
};

/* K e_vehicle_steering_mode */
enum
{
	_vehicle_halo2_steer_toward_heading = 0, /* toward the facing goal */
	_vehicle_halo2_steer_direct = 2,         /* by the stick's direction, which also picks forward or reverse */
};

/* K e_vehicle_specific_type */
enum
{
	_vehicle_halo2_skating_slope_sensitive = 1,
	_vehicle_halo2_skating_blended_turn_2 = 2,
	_vehicle_halo2_skating_blended_turn_3 = 3,
	_vehicle_halo2_hover_turn_boost = 4,
};

/* K e_vehicle_hint_type */
enum
{
	_vehicle_halo2_hint_none = 0,
	_vehicle_halo2_hint_offhand_trigger = 1,
	_vehicle_halo2_hint_fire_and_boost = 3,
	_vehicle_halo2_hint_tricks = 4,
};

/* bits of the vehicle tag's flags: K s_vehicle_definition_bits
(vehicles.cpp) and vehicle_tag_definition.h's named bits */
enum
{
	_vehicle_definition_halo2_drive_prevents_sleep_bit = 0,
	_vehicle_definition_halo2_steering_prevents_sleep_bit = 1,
	_vehicle_definition_halo2_driver_prevents_sleep_bit = 2,
	_vehicle_definition_halo2_gunner_prevents_sleep_bit = 3,
	_vehicle_definition_halo2_brakes_on_reverse_bit = 4,
	_vehicle_definition_halo2_slide_prevents_sleep_bit = 5,
	_vehicle_definition_halo2_can_damage_falling_riders_bit = 6,
	_vehicle_definition_halo2_ai_collision_hazard_bit = 7,
	_vehicle_definition_halo2_aim_along_facing_bit = 8,
	_vehicle_definition_halo2_actor_steering_bit = 11,
	_vehicle_definition_halo2_flight_bit = 12,
	_vehicle_definition_halo2_strafe_bit = 13,
	_vehicle_definition_halo2_has_handbrake_bit = 17,
};

enum
{
	/* K k_vehicle_disable_physics_step, in the physics' flags */
	VEHICLE_PHYSICS_HALO2_DISABLE_STEP = 1 << 0,
	/* K k_vehicle_has_query_bounds, k_vehicle_shape_children,
	k_vehicle_shape_list_header_size (the contact geometry) */
	VEHICLE_CONTACT_GEOMETRY_HALO2_HAS_QUERY_BOUNDS = 1 << 0,
	VEHICLE_CONTACT_GEOMETRY_HALO2_CHILDREN = 4,
	VEHICLE_CONTACT_GEOMETRY_HALO2_LIST_HEADER_SIZE = 0x18,
	/* the contact geometry block's element on the Xbox: Kirk's 0x60-byte
	record with its sphere sets after it (measured from the maps; MCC's is
	0x310, see the top) */
	VEHICLE_CONTACT_GEOMETRY_HALO2_ELEMENT_SIZE = 0x2A0,
	/* K k_vehicle_hover_point_capacity, k_vehicle_contact_capacity,
	k_hover_damage_state_count (vehicle_ground_forces.h) */
	VEHICLE_HALO2_HOVER_POINT_CAPACITY = 16,
	VEHICLE_HALO2_CONTACT_CAPACITY = 16,
	VEHICLE_HALO2_HOVER_DAMAGE_STATES = 5,
};

/* the friction point's flags (K s_friction_point_flags) and the hover
point's (K vehicles.cpp _hover_wobble_by_damage_bit) */
enum
{
	_friction_point_halo2_powered_bit = 1,
	_friction_point_halo2_steers_with_input_bit = 2,
	_friction_point_halo2_steers_against_input_bit = 3,
	_friction_point_halo2_uses_handbrake_bit = 4,
	_friction_point_halo2_can_be_destroyed_bit = 5,
	_hover_point_halo2_wobble_by_damage_bit = 0,
};

/* ---------- structures */

/* K s_vehicle_rates: both speed limits are magnitudes. Forward or left
reaches maximum, reverse or right reaches -negative_limit. Acceleration and
deceleration give the change per second away from zero and back */
struct vehicle_rates_halo2
{
	real maximum;
	real negative_limit;
	real acceleration;
	real deceleration;
};
HALO2_CHECK_SIZE(struct vehicle_rates_halo2, 0x10);
HALO2_CHECK_OFFSET(struct vehicle_rates_halo2, negative_limit, 0x4);
HALO2_CHECK_OFFSET(struct vehicle_rates_halo2, deceleration, 0xC);

/* K s_vehicle_torque_curve: torque runs linearly from min_torque at rest to
max_torque at peak_torque_scale times full engine speed (at least 0.001),
then the exponent shapes the way to the torque at full speed; past both,
the line through full and twice full speed */
struct vehicle_torque_curve_halo2
{
	real min_torque;
	real max_torque;
	real peak_torque_scale;
	real past_peak_torque_exponent;
	real torque_at_max_angular_velocity;
	real torque_at_2x_max_angular_velocity;
};
HALO2_CHECK_SIZE(struct vehicle_torque_curve_halo2, 0x18);

/* K s_vehicle_gear: engine load blends the cruising curve into the loaded
one. Shift thresholds are fractions of the engine's full speed; the delays
are seconds */
struct vehicle_gear_halo2
{
	struct vehicle_torque_curve_halo2 loaded;
	struct vehicle_torque_curve_halo2 cruising;
	real min_time_to_upshift;
	real engine_upshift_scale;
	real gear_ratio;
	real min_time_to_downshift;
	real engine_downshift_scale;
};
HALO2_CHECK_SIZE(struct vehicle_gear_halo2, 0x44);
HALO2_CHECK_OFFSET(struct vehicle_gear_halo2, cruising, 0x18);
HALO2_CHECK_OFFSET(struct vehicle_gear_halo2, gear_ratio, 0x38);

/* K s_hover_point_definition: compression is full within radius and falls to
zero over the next height units; its square scales the gravity term. The up
axis's vertical part scales damped lift between slope_none and slope_full */
struct hover_point_definition_halo2
{
	long marker_name; /* string id */
	unsigned long flags;
	real strength;
	real offset; /* no code reads it */
	real height;
	real damping;
	real slope_full;
	real slope_none;
	real radius;
	byte unknown24[0x32 - 0x24];
	short region_index; /* outside the region array, damage causes no wobble */
	byte unknown34[4];
	real wobble_by_damage_state[VEHICLE_HALO2_HOVER_DAMAGE_STATES];
};
HALO2_CHECK_SIZE(struct hover_point_definition_halo2, 0x4C);
HALO2_CHECK_OFFSET(struct hover_point_definition_halo2, radius, 0x20);
HALO2_CHECK_OFFSET(struct hover_point_definition_halo2, region_index, 0x32);
HALO2_CHECK_OFFSET(struct hover_point_definition_halo2, wobble_by_damage_state, 0x38);

/* K s_friction_point_definition: one wheel or other ground contact. Slip
above sliding_speed starts a slide; braking or locking counts all motion
along the surface for the test. Speeds in world units per second */
struct friction_point_definition_halo2
{
	long marker_name; /* string id */
	unsigned long flags; /* _friction_point_halo2_*_bit */
	real mass_fraction; /* scales the friction force */
	real radius;
	real damaged_radius; /* no code reads it */
	byte unknown14[4];
	real sliding_speed;
	real brake_sliding_friction;
	real brake_friction;
	real brake_sliding_speed;
	byte unknown28[0x40 - 0x28];
	short material; /* K c_surface_material_index */
	short damage_state_threshold;
	long damage_region_name;
	long region_index; /* NONE: damage never disables this point */
};
HALO2_CHECK_SIZE(struct friction_point_definition_halo2, 0x4C);
HALO2_CHECK_OFFSET(struct friction_point_definition_halo2, flags, 0x4);
HALO2_CHECK_OFFSET(struct friction_point_definition_halo2, radius, 0xC);
HALO2_CHECK_OFFSET(struct friction_point_definition_halo2, sliding_speed, 0x18);
HALO2_CHECK_OFFSET(struct friction_point_definition_halo2, brake_sliding_speed, 0x24);
HALO2_CHECK_OFFSET(struct friction_point_definition_halo2, material, 0x40);
HALO2_CHECK_OFFSET(struct friction_point_definition_halo2, damage_state_threshold, 0x42);
HALO2_CHECK_OFFSET(struct friction_point_definition_halo2, damage_region_name, 0x44);
HALO2_CHECK_OFFSET(struct friction_point_definition_halo2, region_index, 0x48);

/* K s_vehicle_query_bounds: the local box of the contact query */
struct vehicle_query_bounds_halo2
{
	struct real_bounds_halo2 x;
	struct real_bounds_halo2 y;
	struct real_bounds_halo2 z;
};
HALO2_CHECK_SIZE(struct vehicle_query_bounds_halo2, 0x18);

/* K s_vehicle_sphere_set_child: a set of up to eight contact spheres */
struct vehicle_sphere_set_child_halo2
{
	XPTR(void) sphere_set;
	long collision_filter; /* map loading clears it */
};
HALO2_CHECK_SIZE(struct vehicle_sphere_set_child_halo2, 0x8);

/* K s_vehicle_contact_geometry: map loading builds the tag's shape list over
its header and children (the header's inner bytes are the physics
library's, left unnamed); the sphere sets follow the record */
struct vehicle_contact_geometry_halo2
{
	byte list_header[VEHICLE_CONTACT_GEOMETRY_HALO2_LIST_HEADER_SIZE];
	struct vehicle_sphere_set_child_halo2 children[VEHICLE_CONTACT_GEOMETRY_HALO2_CHILDREN];
	long sphere_set_count;
	unsigned long flags;
	byte unknown40[8];
	struct vehicle_query_bounds_halo2 bounds; /* with _HAS_QUERY_BOUNDS only */
};
HALO2_CHECK_SIZE(struct vehicle_contact_geometry_halo2, 0x60);
HALO2_CHECK_OFFSET(struct vehicle_contact_geometry_halo2, children, 0x18);
HALO2_CHECK_OFFSET(struct vehicle_contact_geometry_halo2, sphere_set_count, 0x38);
HALO2_CHECK_OFFSET(struct vehicle_contact_geometry_halo2, flags, 0x3C);
HALO2_CHECK_OFFSET(struct vehicle_contact_geometry_halo2, bounds, 0x48);

/* K s_vehicle_physics_definition: hover points lift; friction points (wheels)
support and grip. At rest, one contact compressed by ground_depth pushes
with the vehicle's weight along the ground normal. slope_full and
slope_none are the normal's vertical part at full and no grip */
struct vehicle_physics_definition_halo2
{
	unsigned long flags; /* VEHICLE_PHYSICS_HALO2_* */
	real ground_friction;
	real ground_depth;
	real ground_damping;
	real ground_sliding_friction;
	real slope_full;
	real slope_none;
	byte unknown1c[0x2C - 0x1C];
	real bank_lift; /* changes the hover probes' reach on opposite sides */
	real bank_scale;
	real lift;
	byte unknown38[4];
	struct tag_block_halo2 hover_points; /* hover_point_definition_halo2 */
	struct tag_block_halo2 friction_points; /* friction_point_definition_halo2 */
	struct tag_block_halo2 geometry; /* VEHICLE_CONTACT_GEOMETRY_HALO2_ELEMENT_SIZE each */
};
HALO2_CHECK_SIZE(struct vehicle_physics_definition_halo2, 0x54);
HALO2_CHECK_OFFSET(struct vehicle_physics_definition_halo2, ground_friction, 0x4);
HALO2_CHECK_OFFSET(struct vehicle_physics_definition_halo2, slope_none, 0x18);
HALO2_CHECK_OFFSET(struct vehicle_physics_definition_halo2, bank_lift, 0x2C);
HALO2_CHECK_OFFSET(struct vehicle_physics_definition_halo2, bank_scale, 0x30);
HALO2_CHECK_OFFSET(struct vehicle_physics_definition_halo2, lift, 0x34);
HALO2_CHECK_OFFSET(struct vehicle_physics_definition_halo2, hover_points, 0x3C);
HALO2_CHECK_OFFSET(struct vehicle_physics_definition_halo2, friction_points, 0x44);
HALO2_CHECK_OFFSET(struct vehicle_physics_definition_halo2, geometry, 0x4C);

/* K s_vehicle_tag_definition: all vehicle physics types share this layout.
maximum_steering_angle is in degrees, maximum_turn_rate in degrees per
second, unmanned_pitch in radians. physics.lift scales gravity
(vehicle_scale_gravity) and, in flight, the lift against it */
struct vehicle_definition_halo2
{
	struct object_definition_halo2 object; /* 0x00 */
	struct unit_struct_definition_halo2 unit; /* 0xbc */
	unsigned long flags; /* 0x1ec, _vehicle_definition_halo2_*_bit */
	short type; /* _vehicle_halo2_* */
	short steering_mode;
	struct vehicle_rates_halo2 speed;
	/* the wheels' limits in degrees: lo holds the upper limit, hi the lower.
	Flight also scales its bank angle by lo */
	struct real_bounds_halo2 steering_angles;
	real wheel_spin_period; /* world units a wheel rolls before its animation starts again */
	real maximum_turn_rate;
	real region_switch_speed; /* from this speed either way the model shows its fast regions */
	short specific_type;
	short hint_type;
	long flip_prompt; /* string id */
	real steering_scale;
	byte unknown224[8];
	struct vehicle_rates_halo2 slide;
	struct real_bounds_halo2 flip_rate;
	/* a rider ignores moving vehicles ranked at or below its own */
	short ai_hazard_rank;
	byte unknown246[6];
	real unmanned_pitch;
	real maximum_steering_angle; /* zero uses one degree */
	real steering_exponent; /* zero is linear */
	byte unknown258[4];
	real crouch_transition_rate; /* crouch fraction per second */
	real engine_inertia;
	real maximum_angular_velocity;
	struct tag_block_halo2 gears; /* vehicle_gear_halo2 */
	real turn_torque_scale;
	real seat_entry_impulse_scale;
	real seat_exit_impulse_scale;
	real idle_friction_scale;
	real traction;
	byte unknown284[4];
	long suspension_sound_index; /* NONE: no sound */
	byte unknown28c[0x2A0 - 0x28C];
	long engine_wash_effect_index; /* NONE: no wash */
	byte unknown2a4[8];
	struct vehicle_physics_definition_halo2 physics;
};
HALO2_CHECK_SIZE(struct vehicle_definition_halo2, 0x300);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, object.model.index, 0x38);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, unit.boost, 0x1D0);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, flags, 0x1EC);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, type, 0x1F0);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, steering_mode, 0x1F2);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, speed.maximum, 0x1F4);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, speed.negative_limit, 0x1F8);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, steering_angles, 0x204);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, wheel_spin_period, 0x20C);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, maximum_turn_rate, 0x210);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, region_switch_speed, 0x214);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, specific_type, 0x218);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, hint_type, 0x21A);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, flip_prompt, 0x21C);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, steering_scale, 0x220);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, slide.maximum, 0x22C);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, slide.negative_limit, 0x230);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, flip_rate, 0x23C);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, ai_hazard_rank, 0x244);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, unmanned_pitch, 0x24C);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, maximum_steering_angle, 0x250);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, steering_exponent, 0x254);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, crouch_transition_rate, 0x25C);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, engine_inertia, 0x260);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, maximum_angular_velocity, 0x264);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, gears, 0x268);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, turn_torque_scale, 0x270);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, seat_entry_impulse_scale, 0x274);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, seat_exit_impulse_scale, 0x278);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, idle_friction_scale, 0x27C);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, traction, 0x280);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, suspension_sound_index, 0x288);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, engine_wash_effect_index, 0x2A0);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, physics, 0x2AC);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, physics.lift, 0x2E0);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, physics.hover_points, 0x2E8);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, physics.friction_points, 0x2F0);
HALO2_CHECK_OFFSET(struct vehicle_definition_halo2, physics.geometry, 0x2F8);

#endif
