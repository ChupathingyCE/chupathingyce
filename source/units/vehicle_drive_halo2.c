/*
VEHICLE_DRIVE_HALO2.C

Halo 2's vehicle driving (vehicles_halo2.h): the driver's controls, the
wheel drive (the Warthog's: engine, gears, brakes, steering) and the
ground forces of the friction points, applied to the vehicle's main body
through the physics seam as a change of velocity, as Kirk's physics step
does it.

What isn't here yet, each labeled where it would go:
- the ground contact query (K physlib_component_query_ground_contacts:
  the nearest ground within each friction point's sphere, through the
  vehicle's contact sphere sets). Temporary stand-in: a seam ray from the
  sphere's center along the vehicle's down axis over the sphere's radius;
- hover points (the Ghost's), the differential, hover, skating and flight
  drives, boost and tricks, the flip, suspension and ground effects,
  pushes of loose bodies under a wheel, the wheels' impacts and sounds,
  damage regions (no wheel is destroyed), the animation's seat events (a
  driver takes the controls at once).

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/vehicles/vehicles.cpp, vehicle_physics_setup.cpp,
vehicle_physics_step.cpp, vehicle_ground_forces.cpp;
K/src/characters/unit_object_type.cpp (unit_update_control_input).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "units/vehicles_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_markers_halo2.h"
#include "physics/physlib_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K vehicles.cpp: gears, buttons and counters */
	_vehicle_drive_halo2_reverse_gear = 0,
	_vehicle_drive_halo2_first_forward_gear = 1,
	VEHICLE_DRIVE_HALO2_NO_PENDING_GEAR = 0xFE,
	VEHICLE_DRIVE_HALO2_BRAKE_BUTTON = 2,
	VEHICLE_DRIVE_HALO2_COUNTER_MAX = 0xFF,
	VEHICLE_DRIVE_HALO2_COUNTER_BEFORE_NONE = 0xFE,
	VEHICLE_DRIVE_HALO2_IDLE_TICKS_MAX = 0x7E,
	/* K unit_object_type.h k_unit_boost_button (the handbrake on wheels) */
	VEHICLE_DRIVE_HALO2_BOOST_BUTTON = 0x800,
	/* K unit_object_type.cpp k_driver_buttons */
	VEHICLE_DRIVE_HALO2_DRIVER_BUTTONS = 0xFFFF,
	/* K k_vehicle_contact_capacity */
	VEHICLE_DRIVE_HALO2_CONTACTS = 16,
};

/* K k_object_wake_speed_squared (object_velocity_change.cpp) */
#define VEHICLE_DRIVE_HALO2_OBJECT_WAKE_SPEED_SQUARED 0.0001f
#define VEHICLE_DRIVE_HALO2_RADIANS_PER_DEGREE 0.017453292f /* K angles.h */
#define VEHICLE_DRIVE_HALO2_HALF_TURN 3.1415927f
#define VEHICLE_DRIVE_HALO2_EPSILON 0.0001f /* K k_real_epsilon */
#define VEHICLE_DRIVE_HALO2_PARKING_SPEED_SQUARED 3.0625f
#define VEHICLE_DRIVE_HALO2_ENGINE_LOAD_RATE 45.454544f
#define VEHICLE_DRIVE_HALO2_BRAKE_HOLD_SECONDS 0.5f
#define VEHICLE_DRIVE_HALO2_UNMANNED_GEAR_SECONDS 1.0f
#define VEHICLE_DRIVE_HALO2_GEAR_SHIFT_SECONDS 0.05f
#define VEHICLE_DRIVE_HALO2_PARKING_DELAY_SECONDS 0.45f
#define VEHICLE_DRIVE_HALO2_PARKING_BRAKE_RATE 1.25f
#define VEHICLE_DRIVE_HALO2_MINIMUM_CONTACT_COMPRESSION 0.001f
#define VEHICLE_DRIVE_HALO2_ENGINE_CURVE_EPSILON 0.001f
#define VEHICLE_DRIVE_HALO2_ENGINE_MINIMUM_CURVE_SPAN 0.0001f
#define VEHICLE_DRIVE_HALO2_ENGINE_NEUTRAL_SPEED_FRACTION 0.25f
#define VEHICLE_DRIVE_HALO2_ENGINE_LOAD_SPEED_LOWER_LIMIT -0.5f
#define VEHICLE_DRIVE_HALO2_ENGINE_LOAD_SPEED_LIMIT 1.5f
#define VEHICLE_DRIVE_HALO2_ENGINE_MINIMUM_SPEED_FRACTION 0.05f
#define VEHICLE_DRIVE_HALO2_ENGINE_MAXIMUM_SPEED_FRACTION 1.3f
#define VEHICLE_DRIVE_HALO2_ENGINE_NEUTRAL_SPEED_DECAY 0.95f
#define VEHICLE_DRIVE_HALO2_WHEEL_SPIN_MINIMUM_PERIOD 0.001f
#define VEHICLE_DRIVE_HALO2_IDLE_INPUT_THRESHOLD 0.001f
/* K vehicle_physics_step.cpp */
#define VEHICLE_DRIVE_HALO2_MAXIMUM_LINEAR_BRAKING 270.0f
#define VEHICLE_DRIVE_HALO2_MAXIMUM_ANGULAR_BRAKING 18.0f
/* K vehicle_ground_forces.cpp k_ground_friction_scale */
#define VEHICLE_DRIVE_HALO2_GROUND_FRICTION_SCALE 0.9f

/* ---------- structures */

/* K s_physics_point and s_friction_point (vehicle_ground_forces.h): one
friction point's state for the step */
struct vehicle_drive_halo2_contact
{
	real_matrix4x3 matrix; /* the vehicle's, turned by the steering for a steered wheel */
	real_point3d position; /* the marker's, in the world */
	real_vector3d offset; /* from the center of mass */
	real_vector3d velocity;
	real_vector3d force;
	real_vector3d torque;
	real_vector3d normal;
	real_vector3d support;
	real compression;
	real load;
	real speed;
	real slip;
	boolean touching;
	boolean sliding;
	boolean braking;
	boolean locked;
	boolean destroyed;
};

/* K s_vehicle_physics_state (vehicle_ground_forces.h), the parts the wheel
drive reads */
struct vehicle_drive_halo2_state
{
	long object_index;
	struct vehicle_physics_definition_halo2 const *definition;
	int body;
	real_matrix4x3 matrix;
	real inverse_inertia[3][3]; /* the main body's, in its own axes */
	real_point3d mass_center;
	real mass;
	real engine_load_torque;
	real_vector3d movement_input;
	struct vehicle_drive_halo2_contact contacts[VEHICLE_DRIVE_HALO2_CONTACTS];
};

/* the stand-in ground query's result (K s_query_batch_result's fields the
contact reads) */
struct vehicle_drive_halo2_ground
{
	boolean found;
	real distance;
	real_vector3d normal;
};

/* ---------- private code */

static real vehicle_drive_halo2_dt(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time && time->seconds_per_tick > 0.0f ? time->seconds_per_tick : 1.0f / 30.0f;
}

/* K physics_gravity_get: the physics globals' gravity, as physlib_halo2.c
gives the seam's world */
static real vehicle_drive_halo2_gravity(
	void)
{
	float const *physics = main_halo2_storage.physics;

	return physics ? physics[0] : 4.1712594f;
}

static struct vehicle_definition_halo2 const *vehicle_drive_halo2_definition(
	struct vehicle_halo2 const *vehicle)
{
	return tag_get(VEHICLE_DEFINITION_HALO2_GROUP_TAG, vehicle->unit.object.definition_index);
}

static real vehicle_drive_halo2_dot(
	real_vector3d const *a,
	real_vector3d const *b)
{
	return a->i * b->i + a->j * b->j + a->k * b->k;
}

static void vehicle_drive_halo2_cross(
	real_vector3d const *a,
	real_vector3d const *b,
	real_vector3d *result)
{
	real_vector3d out;

	out.i = a->j * b->k - a->k * b->j;
	out.j = a->k * b->i - a->i * b->k;
	out.k = a->i * b->j - a->j * b->i;
	*result = out;
}

static void vehicle_drive_halo2_add_scaled(
	real_vector3d *a,
	real_vector3d const *b,
	real scale)
{
	a->i += b->i * scale;
	a->j += b->j * scale;
	a->k += b->k * scale;
}

static real vehicle_drive_halo2_length(
	real_vector3d const *v)
{
	return (real)sqrt(vehicle_drive_halo2_dot(v, v));
}

/* K contact_normalize: a vector under 0.0001 stays and gives zero */
static real vehicle_drive_halo2_normalize(
	real_vector3d *v)
{
	real length = vehicle_drive_halo2_length(v);

	if (fabs(length) < VEHICLE_DRIVE_HALO2_EPSILON)
		return 0.0f;
	v->i /= length;
	v->j /= length;
	v->k /= length;
	return length;
}

static real vehicle_drive_halo2_pin(
	real value,
	real minimum,
	real maximum)
{
	return value < minimum ? minimum : (value > maximum ? maximum : value);
}

/* K object_root_read_velocities through the seam: the main body's */
static void vehicle_drive_halo2_read_velocities(
	int body,
	real_vector3d *linear,
	real_vector3d *angular)
{
	float l[3] = { 0.0f, 0.0f, 0.0f }, a[3] = { 0.0f, 0.0f, 0.0f };

	if (body >= 0)
		halo2_physics_body_velocity(body, l, a);
	linear->i = l[0], linear->j = l[1], linear->k = l[2];
	if (angular)
		angular->i = a[0], angular->j = a[1], angular->k = a[2];
}

/* K vehicle_is_braking (@retail 0xf5d70) */
static boolean vehicle_drive_halo2_is_braking(
	struct vehicle_halo2 const *vehicle)
{
	return vehicle->brake_ticks && (VEHICLE_DRIVE_HALO2_BRAKE_HOLD_SECONDS > vehicle->brake_ticks * vehicle_drive_halo2_dt() ||
		(vehicle->unit.input_buttons & VEHICLE_DRIVE_HALO2_BRAKE_BUTTON));
}

/* K vehicle_control_apply_acceleration (@retail 0x2053c0) */
static void vehicle_drive_halo2_apply_acceleration(
	real *value,
	struct vehicle_rates_halo2 const *rates,
	real signed_input,
	real dt)
{
	real acceleration_step, deceleration_step;

	if (signed_input == 0.0f)
		return;
	acceleration_step = (real)(fabs(signed_input) * rates->acceleration * dt);
	deceleration_step = (real)(fabs(signed_input) * rates->deceleration * dt);
	if (signed_input > 0.0f)
	{
		if (*value <= -deceleration_step)
			*value += deceleration_step;
		else if (*value >= 0.0f)
			*value += acceleration_step;
		else
			*value = (*value / deceleration_step + 1.0f) * acceleration_step;
		*value = *value > rates->maximum ? rates->maximum : *value;
	}
	else
	{
		if (*value >= deceleration_step)
			*value -= deceleration_step;
		else if (*value <= 0.0f)
			*value -= acceleration_step;
		else
			*value = (*value / deceleration_step - 1.0f) * acceleration_step;
		*value = *value > -rates->negative_limit ? *value : -rates->negative_limit;
	}
}

/* K vehicle_control_approach_target (@retail 0x2054b0) */
static void vehicle_drive_halo2_approach_target(
	real *value,
	struct vehicle_rates_halo2 const *rates,
	real input_magnitude,
	real dt,
	real target)
{
	if (*value > target)
	{
		vehicle_drive_halo2_apply_acceleration(value, rates, -input_magnitude, dt);
		if (*value <= target)
			*value = target;
	}
	else if (*value < target)
	{
		vehicle_drive_halo2_apply_acceleration(value, rates, input_magnitude, dt);
		if (*value >= target)
			*value = target;
	}
}

/* K vehicle_approach (vehicles.cpp): toward a target by the rates, without
passing it */
static void vehicle_drive_halo2_approach(
	real *value,
	struct vehicle_rates_halo2 const *rates,
	real target,
	real dt)
{
	if (*value > target)
	{
		vehicle_drive_halo2_apply_acceleration(value, rates, -1.0f, dt);
		if (target >= *value)
			*value = target;
	}
	else if (target > *value)
	{
		vehicle_drive_halo2_apply_acceleration(value, rates, 1.0f, dt);
		if (*value >= target)
			*value = target;
	}
}

/* K vehicle_steer_toward_heading (@retail 0xeec90): the speed and slide
commands, then the wheels turned at a limited rate toward the eased
heading error, reversed in reverse gear. (Tricks and boost come with
them: never braking through one here) */
static void vehicle_drive_halo2_steer_toward_heading(
	struct vehicle_halo2 *vehicle,
	struct vehicle_definition_halo2 const *definition,
	real *heading_error)
{
	real dt = vehicle_drive_halo2_dt();
	real_vector3d const *forward = &vehicle->unit.object.forward;
	real_vector3d const *goal = &vehicle->unit.facing_goal;
	real_vector3d left;
	real angle, maximum_angle, exponent, ratio, sign, eased, target, rate, minimum, maximum, difference;

	vehicle_drive_halo2_cross(&vehicle->unit.object.up, forward, &left);
	angle = (real)atan2(vehicle_drive_halo2_dot(&left, goal), vehicle_drive_halo2_dot(goal, forward));
	if ((vehicle->driving_flags >> _vehicle_halo2_braking_bit) & 1)
	{
		vehicle_drive_halo2_approach_target(&vehicle->speed, &definition->speed, 1.0f, dt, 0.0f);
		vehicle_drive_halo2_approach_target(&vehicle->turn, &definition->slide, 1.0f, dt, 0.0f);
	}
	else
	{
		real throttle = vehicle->unit.throttle.i;
		real turn_input = vehicle->unit.throttle.j;

		vehicle_drive_halo2_approach(&vehicle->speed, &definition->speed,
			(0.0f > throttle ? definition->speed.negative_limit : definition->speed.maximum) * throttle, dt);
		vehicle_drive_halo2_approach(&vehicle->turn, &definition->slide,
			(0.0f > turn_input ? definition->slide.negative_limit : definition->slide.maximum) * turn_input, dt);
	}
	maximum_angle = (definition->maximum_steering_angle == 0.0f ? 1.0f : definition->maximum_steering_angle) *
		VEHICLE_DRIVE_HALO2_RADIANS_PER_DEGREE;
	exponent = definition->steering_exponent == 0.0f ? 1.0f : definition->steering_exponent;
	angle = vehicle_drive_halo2_pin(angle, -VEHICLE_DRIVE_HALO2_HALF_TURN, VEHICLE_DRIVE_HALO2_HALF_TURN);
	ratio = (real)fabs(angle / maximum_angle);
	sign = angle >= 0.0f ? 1.0f : -1.0f;
	eased = (real)pow(ratio, exponent) * sign * maximum_angle;
	eased = vehicle_drive_halo2_pin(eased, -VEHICLE_DRIVE_HALO2_HALF_TURN, VEHICLE_DRIVE_HALO2_HALF_TURN);
	target = vehicle->gear == _vehicle_drive_halo2_reverse_gear ? 0.0f - eased : eased;
	rate = definition->maximum_turn_rate * VEHICLE_DRIVE_HALO2_RADIANS_PER_DEGREE;
	/* the tag stores the upper limit first */
	minimum = definition->steering_angles.upper * VEHICLE_DRIVE_HALO2_RADIANS_PER_DEGREE;
	maximum = definition->steering_angles.lower * VEHICLE_DRIVE_HALO2_RADIANS_PER_DEGREE;
	difference = target - vehicle->steering_angle;
	if (difference != 0.0f)
	{
		real direction = difference > 0.0f ? 1.0f : -1.0f;
		real remaining;

		vehicle->steering_angle = direction * rate * dt + vehicle->steering_angle;
		vehicle->steering_angle = vehicle_drive_halo2_pin(vehicle->steering_angle, minimum, maximum);
		remaining = target - vehicle->steering_angle;
		if (remaining != 0.0f)
			remaining = remaining > 0.0f ? 1.0f : -1.0f;
		if (direction != remaining)
			vehicle->steering_angle = target;
	}
	*heading_error = eased;
}

/* K vehicle_update_controls (@retail 0xef4f0): braking (the button, or
throttle against the motion where the tag says), the handbrake on the boost
button, then the steering. (Flight's minimum throttle, boost, tricks,
direct steering and root motion come with those vehicles) */
static void vehicle_drive_halo2_update_controls(
	struct vehicle_halo2 *vehicle,
	struct vehicle_definition_halo2 const *definition,
	real *heading_error)
{
	real throttle = vehicle->unit.throttle.i;
	boolean braking = (vehicle->unit.input_buttons & VEHICLE_DRIVE_HALO2_BRAKE_BUTTON) ||
		(((definition->flags >> _vehicle_definition_halo2_brakes_on_reverse_bit) & 1) &&
		((throttle > 0.0f && 0.0f > vehicle->speed) || (0.0f > throttle && vehicle->speed > 0.0f)));

	*heading_error = 0.0f;
	vehicle->driving_flags = (unsigned short)((vehicle->driving_flags & ~(1U << _vehicle_halo2_braking_bit)) |
		((braking ? 1U : 0U) << _vehicle_halo2_braking_bit));
	if ((definition->flags >> _vehicle_definition_halo2_has_handbrake_bit) & 1)
	{
		boolean handbrake = (vehicle->unit.input_buttons & VEHICLE_DRIVE_HALO2_BOOST_BUTTON) != 0;

		vehicle->driving_flags = (unsigned short)((vehicle->driving_flags & ~(1U << _vehicle_halo2_handbrake_bit)) |
			((handbrake ? 1U : 0U) << _vehicle_halo2_handbrake_bit));
	}
	vehicle->driving_flags &= (unsigned short)~(1U << _vehicle_halo2_boosting_bit);
	if (definition->steering_mode == _vehicle_halo2_steer_toward_heading)
		vehicle_drive_halo2_steer_toward_heading(vehicle, definition, heading_error);
}

/* K vehicle_has_active_controls (@retail 0xefb60) */
static boolean vehicle_drive_halo2_has_active_controls(
	struct vehicle_halo2 const *vehicle,
	struct vehicle_definition_halo2 const *definition)
{
	unsigned long flags = definition->flags;

	return (((flags >> _vehicle_definition_halo2_drive_prevents_sleep_bit) & 1) && (vehicle->speed != 0.0f || vehicle->gear != NONE)) ||
		(((flags >> _vehicle_definition_halo2_steering_prevents_sleep_bit) & 1) && vehicle->steering_angle != 0.0f) ||
		(((flags >> _vehicle_definition_halo2_driver_prevents_sleep_bit) & 1) && vehicle->unit.seat_power[0] != 0.0f) ||
		(((flags >> _vehicle_definition_halo2_gunner_prevents_sleep_bit) & 1) && vehicle->unit.seat_power[1] != 0.0f) ||
		(((flags >> _vehicle_definition_halo2_slide_prevents_sleep_bit) & 1) && vehicle->turn != 0.0f);
}

/* the 3x3 inverse, for the tag's inertia (K keeps the motion's inverse) */
static boolean vehicle_drive_halo2_invert3(
	real const m[3][3],
	real out[3][3])
{
	real det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
		m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
		m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);

	if (fabs(det) < 1e-12)
		return FALSE;
	out[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) / det;
	out[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) / det;
	out[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) / det;
	out[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) / det;
	out[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) / det;
	out[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) / det;
	out[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) / det;
	out[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) / det;
	out[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) / det;
	return TRUE;
}

/* K vehicle_prepare_physics_state (vehicle_physics_setup.cpp @retail
0x205be0): the main body's mass, inertia and center of mass, the world
matrix, the controls and each friction point at its marker (the first
node's transform for a missing one), braking with the handbrake where it
uses it. (Hover points, destroyed wheels and the query volumes' move come
with their systems) */
static boolean vehicle_drive_halo2_prepare_state(
	struct vehicle_drive_halo2_state *state,
	long vehicle_index)
{
	struct vehicle_halo2 const *vehicle = vehicle_halo2_get(vehicle_index);
	struct vehicle_definition_halo2 const *definition = vehicle_drive_halo2_definition(vehicle);
	struct vehicle_physics_definition_halo2 const *physics = &definition->physics;
	struct physics_model_rigid_body_halo2 const *rigid_body;
	real inertia[3][3];
	long i, k;

	if (vehicle->unit.object.physics_component_index == NONE || (physics->flags & VEHICLE_PHYSICS_HALO2_DISABLE_STEP))
		return FALSE;
	rigid_body = physlib_halo2_object_rigid_body(vehicle_index, &state->body);
	if (!rigid_body || state->body < 0)
		return FALSE;
	for (k = 0; k < 3; k++)
	{
		inertia[0][k] = (&rigid_body->inertia.columns[k].i)[0];
		inertia[1][k] = (&rigid_body->inertia.columns[k].i)[1];
		inertia[2][k] = (&rigid_body->inertia.columns[k].i)[2];
	}
	if (!vehicle_drive_halo2_invert3(inertia, state->inverse_inertia))
		memset(state->inverse_inertia, 0, sizeof(state->inverse_inertia));
	physlib_halo2_object_center_of_mass(vehicle_index, &state->mass_center);
	state->object_index = vehicle_index;
	state->definition = physics;
	state->mass = halo2_physics_body_mass(state->body);
	if (!(state->mass > 0.0f))
		state->mass = rigid_body->mass > 0.0f ? rigid_body->mass : 1.0f;
	state->engine_load_torque = 0.0f;
	object_halo2_world_matrix(vehicle_index, &state->matrix);
	state->movement_input = vehicle->unit.throttle;
	memset(state->contacts, 0, sizeof(state->contacts));
	for (i = 0; i < physics->friction_points.count && i < VEHICLE_DRIVE_HALO2_CONTACTS; i++)
	{
		struct friction_point_definition_halo2 const *point = TAG_BLOCK_HALO2_GET(&physics->friction_points, i,
			struct friction_point_definition_halo2);
		struct object_marker_halo2 marker;

		if (!point)
			continue;
		object_halo2_find_markers(vehicle_index, point->marker_name, &marker, 1);
		state->contacts[i].matrix = state->matrix;
		state->contacts[i].position = marker.matrix.position;
		state->contacts[i].braking = ((point->flags >> _friction_point_halo2_uses_handbrake_bit) & 1) &&
			((vehicle->driving_flags >> _vehicle_halo2_handbrake_bit) & 1);
	}
	return TRUE;
}

/* the ground under one friction point. Temporary stand-in for K
physlib_component_query_ground_contacts (physlib_contact_queries.h): a
seam ray from the sphere's center along the vehicle's down axis over its
radius, against what the vehicle's layer meets, leaving out the vehicle's
own bodies; ground steeper than minimum_normal_z misses */
static void vehicle_drive_halo2_query_ground(
	struct vehicle_drive_halo2_state const *state,
	long contact_index,
	real radius,
	real minimum_normal_z,
	struct vehicle_drive_halo2_ground *ground)
{
	struct vehicle_drive_halo2_contact const *contact = &state->contacts[contact_index];
	struct halo2_physics_hit hit;
	float from[3], to[3];

	memset(ground, 0, sizeof(*ground));
	from[0] = contact->position.x;
	from[1] = contact->position.y;
	from[2] = contact->position.z;
	to[0] = from[0] - state->matrix.up.i * radius;
	to[1] = from[1] - state->matrix.up.j * radius;
	to[2] = from[2] - state->matrix.up.k * radius;
	if (radius > 0.0f && halo2_physics_ray(from, to, HALO2_LAYER_VEHICLE, (int)(state->object_index & 0xFFFF), &hit) &&
		hit.normal[2] > minimum_normal_z)
	{
		ground->found = TRUE;
		ground->distance = hit.fraction * radius;
		ground->normal.i = hit.normal[0];
		ground->normal.j = hit.normal[1];
		ground->normal.k = hit.normal[2];
	}
}

/* K vehicle_compute_ground_forces (vehicle_ground_forces.cpp @retail
0x206090), the friction points: each intact one's support (compression
against the ground's depth, damped along the normal) and its friction
(powered wheels slip against their drive speed, free ones roll; braking
or locked ones oppose all motion along the ground; sliding past the
point's speed uses a unit direction), summed into force and torque about
the center of mass; the engine's load from the powered wheels. TRUE if the
parking brake can hold: more than half the intact points grip and the
vehicle stands within slope_none. (The contact result, K
vehicle_apply_contact_result @retail 0x207ab0, is inline) */
static boolean vehicle_drive_halo2_ground_forces(
	struct vehicle_drive_halo2_state *state,
	real_vector3d *net_force,
	real_vector3d *net_torque)
{
	struct vehicle_physics_definition_halo2 const *definition = state->definition;
	real dt = vehicle_drive_halo2_dt();
	real gravity = vehicle_drive_halo2_gravity();
	real_vector3d linear_velocity, angular_velocity;
	long i, gripping_count = 0, intact_count = 0;
	long count = definition->friction_points.count < VEHICLE_DRIVE_HALO2_CONTACTS ?
		definition->friction_points.count : VEHICLE_DRIVE_HALO2_CONTACTS;

	vehicle_drive_halo2_read_velocities(state->body, &linear_velocity, &angular_velocity);
	memset(net_force, 0, sizeof(*net_force));
	memset(net_torque, 0, sizeof(*net_torque));
	/* (hover points: none on a wheel drive yet) */
	for (i = 0; i < count; i++)
	{
		struct vehicle_drive_halo2_contact *contact = &state->contacts[i];
		struct friction_point_definition_halo2 const *point = TAG_BLOCK_HALO2_GET(&definition->friction_points, i,
			struct friction_point_definition_halo2);
		struct vehicle_drive_halo2_ground ground;
		real_vector3d friction = { { 0.0f, 0.0f, 0.0f } };
		boolean powered;

		if (!point || contact->destroyed)
			continue;
		powered = (point->flags >> _friction_point_halo2_powered_bit) & 1;
		contact->offset.i = contact->position.x - state->mass_center.x;
		contact->offset.j = contact->position.y - state->mass_center.y;
		contact->offset.k = contact->position.z - state->mass_center.z;
		intact_count++;
		vehicle_drive_halo2_cross(&angular_velocity, &contact->offset, &contact->velocity);
		vehicle_drive_halo2_add_scaled(&contact->velocity, &linear_velocity, 1.0f);
		/* K vehicle_apply_contact_result */
		contact->normal.i = contact->normal.j = 0.0f;
		contact->normal.k = 1.0f;
		contact->compression = 0.0f;
		vehicle_drive_halo2_query_ground(state, i, point->radius, definition->slope_none, &ground);
		if (ground.found)
		{
			contact->normal = ground.normal;
			contact->compression = vehicle_drive_halo2_pin(point->radius - ground.distance,
				VEHICLE_DRIVE_HALO2_MINIMUM_CONTACT_COMPRESSION, point->radius);
		}
		if (contact->compression > VEHICLE_DRIVE_HALO2_EPSILON)
		{
			real normal_speed = vehicle_drive_halo2_dot(&contact->velocity, &contact->normal);
			real_vector3d forward, tangential;

			contact->load = (gravity / definition->ground_depth * contact->compression -
				definition->ground_damping * normal_speed) * state->mass;
			contact->support = contact->normal;
			contact->support.i *= contact->load;
			contact->support.j *= contact->load;
			contact->support.k *= contact->load;
			/* (a loose body under the wheel is pushed: with the query) */
			/* the rolling direction: the contact's forward on the ground */
			forward = contact->matrix.forward;
			vehicle_drive_halo2_add_scaled(&forward, &contact->normal,
				-vehicle_drive_halo2_dot(&contact->normal, &contact->matrix.forward));
			if (vehicle_drive_halo2_normalize(&forward) != 0.0f)
			{
				real_vector3d slip, rolling;
				real slip_speed, motion_speed, sliding_friction, sliding_speed, nonsliding_friction, slope_friction_scale;
				real_vector3d const *motion;
				boolean stopping, sliding;

				tangential = contact->velocity;
				vehicle_drive_halo2_add_scaled(&tangential, &contact->normal,
					-vehicle_drive_halo2_dot(&contact->normal, &contact->velocity));
				if (powered)
				{
					slip = tangential;
					vehicle_drive_halo2_add_scaled(&slip, &forward, -contact->speed);
				}
				else
				{
					real rolling_speed = vehicle_drive_halo2_dot(&tangential, &forward);

					rolling = forward;
					rolling.i *= rolling_speed;
					rolling.j *= rolling_speed;
					rolling.k *= rolling_speed;
					slip = tangential;
					vehicle_drive_halo2_add_scaled(&slip, &rolling, -1.0f);
					contact->speed = vehicle_drive_halo2_length(&rolling) *
						(vehicle_drive_halo2_dot(&rolling, &forward) > 0.0f ? 1.0f : -1.0f);
				}
				slip_speed = vehicle_drive_halo2_length(&slip);
				contact->slip = slip_speed;
				stopping = contact->braking || contact->locked;
				sliding_friction = contact->braking ? point->brake_sliding_friction : definition->ground_sliding_friction;
				sliding_speed = contact->braking ? point->brake_sliding_speed : point->sliding_speed;
				nonsliding_friction = contact->braking ? point->brake_friction : definition->ground_friction;
				motion_speed = stopping ? vehicle_drive_halo2_length(&tangential) : slip_speed;
				motion = stopping ? &tangential : &slip;
				slope_friction_scale = 1.0f - vehicle_drive_halo2_pin((definition->slope_full - contact->normal.k) /
					(definition->slope_full - definition->slope_none), 0.0f, 1.0f);
				sliding = motion_speed > sliding_speed;
				if (sliding)
				{
					real coefficient = (real)sqrt(sliding_friction * VEHICLE_DRIVE_HALO2_GROUND_FRICTION_SCALE);
					real_vector3d heading = *motion;

					vehicle_drive_halo2_normalize(&heading);
					vehicle_drive_halo2_add_scaled(&friction, &heading,
						0.0f - (point->mass_fraction * coefficient * slope_friction_scale) * contact->load);
					contact->sliding = TRUE;
				}
				else
				{
					vehicle_drive_halo2_add_scaled(&friction, motion,
						-(((real)sqrt(nonsliding_friction * VEHICLE_DRIVE_HALO2_GROUND_FRICTION_SCALE) *
						point->mass_fraction * dt * slope_friction_scale) * contact->load));
					gripping_count++;
				}
			}
			contact->touching = TRUE;
			/* (the wheel's impacts and sounds come with them) */
		}
		vehicle_drive_halo2_add_scaled(&contact->force, &contact->support, 1.0f);
		vehicle_drive_halo2_add_scaled(&contact->force, &friction, 1.0f);
		vehicle_drive_halo2_cross(&contact->offset, &contact->force, &contact->torque);
		vehicle_drive_halo2_add_scaled(net_force, &contact->force, 1.0f);
		vehicle_drive_halo2_add_scaled(net_torque, &contact->torque, 1.0f);
		if (powered && contact->touching)
		{
			real along = vehicle_drive_halo2_dot(&friction, &contact->matrix.forward);
			real_vector3d drive = contact->matrix.forward;

			drive.i *= along;
			drive.j *= along;
			drive.k *= along;
			if (vehicle_drive_halo2_dot(&contact->matrix.forward, &friction) > 0.0f)
				state->engine_load_torque -= vehicle_drive_halo2_length(&drive);
			else
				state->engine_load_torque += vehicle_drive_halo2_length(&drive);
		}
	}
	return count && gripping_count > (intact_count >> 1) && state->matrix.up.k > definition->slope_none;
}

/* K vehicle_apply_physics_step (vehicle_physics_step.cpp @retail 0x2056e0):
the ground's force and torque over the main body's mass and inertia (its
axes turned to the world's) for one tick, the parking brake (where the
ground can hold it) against horizontal and angular motion, the new
velocities set on the body and woken; the contact flags of the points that
slide or miss */
static void vehicle_drive_halo2_physics_step(
	struct vehicle_halo2 *vehicle,
	struct vehicle_drive_halo2_state *state,
	real braking)
{
	real dt = vehicle_drive_halo2_dt();
	real_vector3d force, torque, linear_velocity, angular_velocity, angular_acceleration;
	real world_inverse[3][3], rotation[3][3];
	float l[3], a[3];
	long i, j, k;

	if (!vehicle_drive_halo2_ground_forces(state, &force, &torque))
		braking = 0.0f;
	vehicle_drive_halo2_read_velocities(state->body, &linear_velocity, &angular_velocity);
	force.i /= state->mass;
	force.j /= state->mass;
	force.k /= state->mass;
	/* R * I^-1 * R^T, R's columns the vehicle's axes */
	for (k = 0; k < 3; k++)
	{
		rotation[k][0] = (&state->matrix.forward.i)[k];
		rotation[k][1] = (&state->matrix.left.i)[k];
		rotation[k][2] = (&state->matrix.up.i)[k];
	}
	for (i = 0; i < 3; i++)
	{
		for (j = 0; j < 3; j++)
		{
			real sum = 0.0f;
			long m, n;

			for (m = 0; m < 3; m++)
				for (n = 0; n < 3; n++)
					sum += rotation[i][m] * state->inverse_inertia[m][n] * rotation[j][n];
			world_inverse[i][j] = sum;
		}
	}
	angular_acceleration.i = world_inverse[0][0] * torque.i + world_inverse[0][1] * torque.j + world_inverse[0][2] * torque.k;
	angular_acceleration.j = world_inverse[1][0] * torque.i + world_inverse[1][1] * torque.j + world_inverse[1][2] * torque.k;
	angular_acceleration.k = world_inverse[2][0] * torque.i + world_inverse[2][1] * torque.j + world_inverse[2][2] * torque.k;
	vehicle_drive_halo2_add_scaled(&linear_velocity, &force, dt);
	vehicle_drive_halo2_add_scaled(&angular_velocity, &angular_acceleration, dt);
	if (braking > 0.0f)
	{
		real scale = -(braking / dt);
		real_vector3d linear_brake, angular_brake;
		real length;

		linear_brake.i = linear_velocity.i * scale;
		linear_brake.j = linear_velocity.j * scale;
		linear_brake.k = 0.0f;
		length = vehicle_drive_halo2_length(&linear_brake);
		if (length > VEHICLE_DRIVE_HALO2_MAXIMUM_LINEAR_BRAKING)
		{
			linear_brake.i *= VEHICLE_DRIVE_HALO2_MAXIMUM_LINEAR_BRAKING / length;
			linear_brake.j *= VEHICLE_DRIVE_HALO2_MAXIMUM_LINEAR_BRAKING / length;
		}
		angular_brake = angular_velocity;
		angular_brake.i *= scale;
		angular_brake.j *= scale;
		angular_brake.k *= scale;
		length = vehicle_drive_halo2_length(&angular_brake);
		if (length > VEHICLE_DRIVE_HALO2_MAXIMUM_ANGULAR_BRAKING)
		{
			angular_brake.i *= VEHICLE_DRIVE_HALO2_MAXIMUM_ANGULAR_BRAKING / length;
			angular_brake.j *= VEHICLE_DRIVE_HALO2_MAXIMUM_ANGULAR_BRAKING / length;
			angular_brake.k *= VEHICLE_DRIVE_HALO2_MAXIMUM_ANGULAR_BRAKING / length;
		}
		vehicle_drive_halo2_add_scaled(&linear_velocity, &linear_brake, dt);
		vehicle_drive_halo2_add_scaled(&angular_velocity, &angular_brake, dt);
	}
	/* K object_change_velocities_and_wake (object_velocity_change.cpp
	@retail 0xb77d0): the velocities kept and given to the body; only a
	speed above 0.01 takes the vehicle off rest, wakes it with its parents
	and asks for its late update */
	vehicle->unit.object.linear_velocity = linear_velocity;
	vehicle->unit.object.angular_velocity = angular_velocity;
	l[0] = linear_velocity.i, l[1] = linear_velocity.j, l[2] = linear_velocity.k;
	a[0] = angular_velocity.i, a[1] = angular_velocity.j, a[2] = angular_velocity.k;
	halo2_physics_body_set_velocity(state->body, l, a);
	if (linear_velocity.i * linear_velocity.i + linear_velocity.j * linear_velocity.j + linear_velocity.k * linear_velocity.k >
			VEHICLE_DRIVE_HALO2_OBJECT_WAKE_SPEED_SQUARED ||
		angular_velocity.i * angular_velocity.i + angular_velocity.j * angular_velocity.j + angular_velocity.k * angular_velocity.k >
			VEHICLE_DRIVE_HALO2_OBJECT_WAKE_SPEED_SQUARED)
	{
		object_halo2_set_physics_at_rest(state->object_index, FALSE);
		object_halo2_wake(state->object_index);
		object_halo2_request_late_update(state->object_index);
	}
	vehicle->contact_flags = 0;
	for (i = 0; i < state->definition->friction_points.count && i < VEHICLE_DRIVE_HALO2_CONTACTS; i++)
	{
		if (!(!state->contacts[i].sliding && state->contacts[i].touching))
			vehicle->contact_flags |= (short)(1 << i);
	}
}

/* K vehicle_get_gear_ratio (@retail 0xf14f0) */
static real vehicle_drive_halo2_gear_ratio(
	struct vehicle_definition_halo2 const *definition,
	long gear)
{
	struct vehicle_gear_halo2 const *entry = gear != NONE ?
		TAG_BLOCK_HALO2_GET(&definition->gears, gear, struct vehicle_gear_halo2) : NULL;

	return entry ? entry->gear_ratio : 0.0f;
}

/* K vehicle_evaluate_torque_curve (@retail 0xf15d0) */
static real vehicle_drive_halo2_torque_curve(
	struct vehicle_definition_halo2 const *definition,
	struct vehicle_torque_curve_halo2 const *curve,
	real angular_velocity)
{
	real peak_scale = VEHICLE_DRIVE_HALO2_ENGINE_CURVE_EPSILON > curve->peak_torque_scale ?
		VEHICLE_DRIVE_HALO2_ENGINE_CURVE_EPSILON : curve->peak_torque_scale;
	real full = definition->maximum_angular_velocity;
	real peak = full * peak_scale;

	if (peak > angular_velocity)
	{
		if (peak > VEHICLE_DRIVE_HALO2_ENGINE_CURVE_EPSILON)
			return (curve->max_torque - curve->min_torque) / peak * angular_velocity + curve->min_torque;
		return 0.0f;
	}
	if (angular_velocity >= full)
	{
		real slope = (curve->torque_at_2x_max_angular_velocity - curve->torque_at_max_angular_velocity) / full;

		return curve->torque_at_max_angular_velocity - full * slope + slope * angular_velocity;
	}
	{
		real range = full - peak;

		if (fabs(range) > VEHICLE_DRIVE_HALO2_ENGINE_MINIMUM_CURVE_SPAN && fabs(curve->max_torque) > VEHICLE_DRIVE_HALO2_ENGINE_CURVE_EPSILON)
		{
			real slope = (curve->torque_at_max_angular_velocity - curve->max_torque) / range;
			real intercept = curve->max_torque - slope * peak;
			real fraction = (slope * angular_velocity + intercept) / curve->max_torque;

			if (vehicle_drive_halo2_pin(fraction, 0.0f, 1.0f) == fraction)
				fraction = (real)pow(fraction, curve->past_peak_torque_exponent);
			return fraction * curve->max_torque;
		}
	}
	return 0.0f;
}

/* K vehicle_get_gear_torque (@retail 0xf1540): the cruising and loaded
curves blended by the engine's load */
static real vehicle_drive_halo2_gear_torque(
	struct vehicle_halo2 const *vehicle,
	struct vehicle_definition_halo2 const *definition,
	long gear,
	real angular_velocity)
{
	struct vehicle_gear_halo2 const *entry = TAG_BLOCK_HALO2_GET(&definition->gears, gear, struct vehicle_gear_halo2);

	if (!entry)
		return 0.0f;
	return vehicle_drive_halo2_torque_curve(definition, &entry->cruising, angular_velocity) * (1.0f - vehicle->engine_load) +
		vehicle_drive_halo2_torque_curve(definition, &entry->loaded, angular_velocity) * vehicle->engine_load;
}

/* K vehicle_select_gear (@retail 0xf1740): neutral at zero throttle and
low engine speed (or unmanned a second in gear); for a wheel drive reverse
on negative throttle, first from neutral, timed shifts up and down */
static long vehicle_drive_halo2_select_gear(
	struct vehicle_halo2 const *vehicle,
	struct vehicle_definition_halo2 const *definition,
	real throttle_input)
{
	real dt = vehicle_drive_halo2_dt();
	boolean braking = vehicle_drive_halo2_is_braking(vehicle);
	long current = vehicle->gear, gear = current;

	if (definition->maximum_angular_velocity >= VEHICLE_DRIVE_HALO2_ENGINE_CURVE_EPSILON)
	{
		real throttle = braking ? 0.0f : throttle_input;
		real angular_velocity = vehicle->engine_angular_velocity;
		real ratio = vehicle_drive_halo2_pin(angular_velocity / definition->maximum_angular_velocity, 0.0f, 1.0f);

		if (throttle == 0.0f)
		{
			if (definition->maximum_angular_velocity * VEHICLE_DRIVE_HALO2_ENGINE_NEUTRAL_SPEED_FRACTION > angular_velocity ||
				(vehicle->unit.driver_index == NONE && vehicle->time_in_gear_ticks * dt > VEHICLE_DRIVE_HALO2_UNMANNED_GEAR_SECONDS))
			{
				return NONE;
			}
		}
		else if (definition->type == _vehicle_halo2_wheel_drive)
		{
			if (0.0f > throttle)
			{
				if (!braking)
					return _vehicle_drive_halo2_reverse_gear;
			}
			else if (current < _vehicle_drive_halo2_first_forward_gear)
			{
				if (!braking)
					return _vehicle_drive_halo2_first_forward_gear;
			}
			else
			{
				struct vehicle_gear_halo2 const *entry = TAG_BLOCK_HALO2_GET(&definition->gears, current, struct vehicle_gear_halo2);

				if (!entry)
					return gear;
				if (vehicle->upshift_ticks * dt > entry->min_time_to_upshift && throttle >= ratio && ratio > entry->engine_upshift_scale)
				{
					long higher = current + 1;

					gear = higher < _vehicle_drive_halo2_first_forward_gear ? _vehicle_drive_halo2_first_forward_gear :
						(higher > definition->gears.count - 1 ? definition->gears.count - 1 : higher);
				}
				if (vehicle->downshift_ticks * dt > entry->min_time_to_downshift && entry->engine_downshift_scale > ratio)
				{
					if (gear <= _vehicle_drive_halo2_reverse_gear)
						return _vehicle_drive_halo2_first_forward_gear;
					gear = (long)vehicle_drive_halo2_pin((real)(current - 1), (real)_vehicle_drive_halo2_first_forward_gear,
						(real)(definition->gears.count - 1));
				}
			}
		}
	}
	return gear;
}

static unsigned char vehicle_drive_halo2_count(
	unsigned char value)
{
	return (unsigned char)(value + 1 > VEHICLE_DRIVE_HALO2_COUNTER_MAX ? VEHICLE_DRIVE_HALO2_COUNTER_MAX : value + 1);
}

/* K vehicle_update_engine (@retail 0xf1950): the load follows throttle
against the engine's relative speed; shifts out of neutral or across
forward and back at once, others after 0.05 seconds; in gear the engine's
torque and the wheels' load turn it, in neutral it slows */
static void vehicle_drive_halo2_update_engine(
	struct vehicle_halo2 *vehicle,
	struct vehicle_definition_halo2 const *definition,
	real throttle_input,
	long new_gear)
{
	real dt = vehicle_drive_halo2_dt();
	real full = definition->maximum_angular_velocity;
	real throttle, gear_ratio, fraction;
	boolean crosses;

	if (!(full > VEHICLE_DRIVE_HALO2_ENGINE_CURVE_EPSILON))
		return;
	throttle = !vehicle->shift_ticks && !vehicle_drive_halo2_is_braking(vehicle) ? throttle_input : 0.0f;
	gear_ratio = vehicle_drive_halo2_gear_ratio(definition, vehicle->gear);
	fraction = vehicle_drive_halo2_pin(vehicle->engine_angular_velocity, full * VEHICLE_DRIVE_HALO2_ENGINE_LOAD_SPEED_LOWER_LIMIT,
		full * VEHICLE_DRIVE_HALO2_ENGINE_LOAD_SPEED_LIMIT) / full;
	crosses = new_gear != (long)(signed char)VEHICLE_DRIVE_HALO2_NO_PENDING_GEAR &&
		(new_gear >= _vehicle_drive_halo2_first_forward_gear) != (vehicle->gear >= _vehicle_drive_halo2_first_forward_gear);
	vehicle->engine_load = vehicle_drive_halo2_pin(vehicle->engine_load + (throttle - fraction) * (dt * VEHICLE_DRIVE_HALO2_ENGINE_LOAD_RATE),
		0.0f, 1.0f);
	if (crosses || (vehicle->gear == NONE && new_gear != vehicle->gear))
	{
		vehicle->gear = (signed char)new_gear;
		vehicle->pending_gear = (signed char)VEHICLE_DRIVE_HALO2_NO_PENDING_GEAR;
		vehicle->time_in_gear_ticks = vehicle->upshift_ticks = vehicle->shift_ticks = vehicle->downshift_ticks = 0;
	}
	else if (vehicle->pending_gear == (signed char)VEHICLE_DRIVE_HALO2_NO_PENDING_GEAR && new_gear == vehicle->gear)
	{
		vehicle->shift_ticks = 0;
		vehicle->time_in_gear_ticks = vehicle_drive_halo2_count(vehicle->time_in_gear_ticks);
		if (vehicle->gear >= _vehicle_drive_halo2_reverse_gear)
		{
			struct vehicle_gear_halo2 const *entry = TAG_BLOCK_HALO2_GET(&definition->gears, vehicle->gear, struct vehicle_gear_halo2);

			if (entry)
			{
				vehicle->upshift_ticks = fraction > entry->engine_upshift_scale ? vehicle_drive_halo2_count(vehicle->upshift_ticks) : 0;
				vehicle->downshift_ticks = entry->engine_downshift_scale > fraction ? vehicle_drive_halo2_count(vehicle->downshift_ticks) : 0;
			}
		}
	}
	else
	{
		struct main_halo2_game_time const *time = main_halo2_game_time();
		long delay = (long)((time && time->ticks_per_second > 0 ? time->ticks_per_second : 30) * VEHICLE_DRIVE_HALO2_GEAR_SHIFT_SECONDS);

		if (delay <= 1)
			delay = 1;
		if (!vehicle->shift_ticks)
		{
			vehicle->pending_gear = (signed char)new_gear;
			vehicle->shift_ticks = 1;
		}
		else if (vehicle->shift_ticks == delay)
		{
			vehicle->gear = vehicle->pending_gear;
			vehicle->pending_gear = (signed char)VEHICLE_DRIVE_HALO2_NO_PENDING_GEAR;
			vehicle->time_in_gear_ticks = vehicle->upshift_ticks = vehicle->shift_ticks = vehicle->downshift_ticks = 0;
		}
		else
		{
			vehicle->shift_ticks++;
		}
	}
	if (vehicle->gear >= _vehicle_drive_halo2_reverse_gear)
	{
		real torque = vehicle_drive_halo2_gear_torque(vehicle, definition, vehicle->gear, vehicle->engine_angular_velocity);
		real angular_velocity = vehicle->engine_angular_velocity +
			(vehicle->load_torque * gear_ratio + torque) / definition->engine_inertia * dt;

		vehicle->engine_angular_velocity = vehicle_drive_halo2_pin(angular_velocity, full * VEHICLE_DRIVE_HALO2_ENGINE_MINIMUM_SPEED_FRACTION,
			full * VEHICLE_DRIVE_HALO2_ENGINE_MAXIMUM_SPEED_FRACTION);
	}
	else
	{
		vehicle->engine_angular_velocity *= VEHICLE_DRIVE_HALO2_ENGINE_NEUTRAL_SPEED_DECAY;
	}
}

/* K vehicle_update_brake_timer (@retail 0xf5bf0): braking ticks for a wheel
drive, the button or throttle against motion above a unit a second */
static void vehicle_drive_halo2_update_brake_timer(
	struct vehicle_halo2 *vehicle,
	struct vehicle_definition_halo2 const *definition,
	int body)
{
	boolean braking = FALSE;

	if (definition->type == _vehicle_halo2_wheel_drive)
	{
		if (vehicle->unit.input_buttons & VEHICLE_DRIVE_HALO2_BRAKE_BUTTON)
			braking = TRUE;
		else if (vehicle->unit.throttle.i != 0.0f)
		{
			real_vector3d velocity;
			real along;

			vehicle_drive_halo2_read_velocities(body, &velocity, NULL);
			if (vehicle_drive_halo2_normalize(&velocity) > 1.0f)
			{
				along = vehicle_drive_halo2_dot(&velocity, &vehicle->unit.object.forward);
				braking = (0.0f > vehicle->unit.throttle.i && along > 0.0f) || (vehicle->unit.throttle.i > 0.0f && 0.0f > along);
			}
		}
	}
	vehicle->brake_ticks = braking ? (unsigned char)(vehicle->brake_ticks + 1 > VEHICLE_DRIVE_HALO2_COUNTER_BEFORE_NONE ?
		VEHICLE_DRIVE_HALO2_COUNTER_BEFORE_NONE : vehicle->brake_ticks + 1) : 0;
}

static real vehicle_drive_halo2_speed_squared(
	struct vehicle_halo2 const *vehicle)
{
	return vehicle_drive_halo2_dot(&vehicle->unit.object.linear_velocity, &vehicle->unit.object.linear_velocity);
}

/* K vehicle_get_parking_brake_strength (@retail 0xf5e00) */
static real vehicle_drive_halo2_parking_brake(
	struct vehicle_halo2 const *vehicle)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real dt = vehicle_drive_halo2_dt();
	long delay = (long)floor((time && time->ticks_per_second > 0 ? time->ticks_per_second : 30) *
		VEHICLE_DRIVE_HALO2_PARKING_DELAY_SECONDS + 0.5f);

	if ((signed char)vehicle->idle_ticks > delay &&
		(vehicle->unit.driver_index == NONE || VEHICLE_DRIVE_HALO2_PARKING_SPEED_SQUARED > vehicle_drive_halo2_speed_squared(vehicle)))
	{
		return vehicle_drive_halo2_pin(((signed char)vehicle->idle_ticks * dt - VEHICLE_DRIVE_HALO2_PARKING_DELAY_SECONDS) *
			VEHICLE_DRIVE_HALO2_PARKING_BRAKE_RATE, 0.0f, 1.0f);
	}
	return 0.0f;
}

/* K vehicle_update_idle_timer (@retail 0xf5ee0) */
static void vehicle_drive_halo2_update_idle_timer(
	struct vehicle_halo2 *vehicle,
	struct vehicle_definition_halo2 const *definition)
{
	boolean pushed = fabs(vehicle->unit.throttle.i) > VEHICLE_DRIVE_HALO2_IDLE_INPUT_THRESHOLD;

	if (definition->type != _vehicle_halo2_wheel_drive)
	{
		pushed = vehicle_drive_halo2_dot(&vehicle->unit.throttle, &vehicle->unit.throttle) >
			VEHICLE_DRIVE_HALO2_IDLE_INPUT_THRESHOLD * VEHICLE_DRIVE_HALO2_IDLE_INPUT_THRESHOLD;
	}
	if ((!pushed || vehicle_drive_halo2_is_braking(vehicle)) &&
		vehicle->contact_flags != (1 << definition->physics.friction_points.count) - 1 &&
		(vehicle->unit.driver_index == NONE || !(vehicle_drive_halo2_speed_squared(vehicle) > VEHICLE_DRIVE_HALO2_PARKING_SPEED_SQUARED)))
	{
		vehicle->idle_ticks = (unsigned char)((signed char)vehicle->idle_ticks + 1 > VEHICLE_DRIVE_HALO2_IDLE_TICKS_MAX ?
			VEHICLE_DRIVE_HALO2_IDLE_TICKS_MAX : (signed char)vehicle->idle_ticks + 1);
	}
	else
	{
		vehicle->idle_ticks = 0;
	}
}

/* K vehicle_wheel_spin_wrap */
static void vehicle_drive_halo2_wheel_spin(
	real *spin,
	real delta,
	real period)
{
	*spin += delta;
	*spin = period > VEHICLE_DRIVE_HALO2_WHEEL_SPIN_MINIMUM_PERIOD ? (real)fmod(*spin, period) : 0.0f;
	if (0.0f > *spin)
		*spin += period;
}

/* K vehicle_contact_steer: the contact's axes turned about the vehicle's up
by the half angle's sine and cosine (K matrix3x3_from_quaternion of
(0, 0, sine, cosine)) */
static void vehicle_drive_halo2_contact_steer(
	struct vehicle_drive_halo2_state const *state,
	struct vehicle_drive_halo2_contact *contact,
	real sine,
	real cosine)
{
	real_matrix4x3 turn;
	real zz = 2.0f * sine * sine, wz = 2.0f * cosine * sine;

	matrix4x3_identity(&turn);
	turn.forward.i = 1.0f - zz;
	turn.forward.j = wz;
	turn.left.i = -wz;
	turn.left.j = 1.0f - zz;
	matrix4x3_multiply(&state->matrix, &turn, &contact->matrix);
}

/* K vehicle_update_wheel_drive (@retail 0xf1f80): the brake timer, the
engine and gear, each wheel's drive speed (none while braking, which locks
them) and steering, the physics step with the parking brake, the engine's
feedback (K vehicle_update_engine_feedback @retail 0xf1c80), the idle
timer and the wheels' spin */
static void vehicle_drive_halo2_update_wheel_drive(
	struct vehicle_halo2 *vehicle,
	struct vehicle_definition_halo2 const *definition,
	struct vehicle_drive_halo2_state *state)
{
	real dt = vehicle_drive_halo2_dt();
	real half_angle = vehicle->steering_angle * 0.5f;
	real cosine = (real)cos(half_angle), sine = (real)sin(half_angle);
	real throttle = (real)fabs(vehicle->unit.throttle.i);
	real drive_speed;
	boolean braking, touching = FALSE;
	long i;

	vehicle_drive_halo2_update_brake_timer(vehicle, definition, state->body);
	braking = vehicle_drive_halo2_is_braking(vehicle);
	vehicle_drive_halo2_update_engine(vehicle, definition, throttle,
		vehicle_drive_halo2_select_gear(vehicle, definition, vehicle->unit.throttle.i));
	drive_speed = braking || vehicle->gear == NONE ? 0.0f :
		vehicle_drive_halo2_gear_ratio(definition, vehicle->gear) * vehicle->engine_angular_velocity;
	for (i = 0; i < definition->physics.friction_points.count && i < VEHICLE_DRIVE_HALO2_CONTACTS; i++)
	{
		struct friction_point_definition_halo2 const *point = TAG_BLOCK_HALO2_GET(&definition->physics.friction_points, i,
			struct friction_point_definition_halo2);
		struct vehicle_drive_halo2_contact *contact = &state->contacts[i];

		contact->speed = drive_speed;
		if (braking)
			contact->locked = TRUE;
		if (point && ((point->flags >> _friction_point_halo2_steers_with_input_bit) & 1))
			vehicle_drive_halo2_contact_steer(state, contact, sine, cosine);
		else if (point && ((point->flags >> _friction_point_halo2_steers_against_input_bit) & 1))
			vehicle_drive_halo2_contact_steer(state, contact, 0.0f - sine, cosine);
		else
			contact->matrix = state->matrix;
	}
	vehicle_drive_halo2_physics_step(vehicle, state, vehicle_drive_halo2_parking_brake(vehicle));
	vehicle->load_torque = state->engine_load_torque;
	for (i = 0; i < definition->physics.friction_points.count && i < VEHICLE_DRIVE_HALO2_CONTACTS; i++)
		touching = touching || state->contacts[i].touching;
	if (!touching)
		vehicle->upshift_ticks = 0;
	vehicle_drive_halo2_update_idle_timer(vehicle, definition);
	vehicle_drive_halo2_wheel_spin(&vehicle->wheel_spin, drive_speed * dt, definition->wheel_spin_period);
	if (!((vehicle->driving_flags >> _vehicle_halo2_handbrake_bit) & 1))
		vehicle_drive_halo2_wheel_spin(&vehicle->braked_wheel_spin, drive_speed * dt, definition->wheel_spin_period);
}

/* ---------- public code */

/* K unit_update_control_input (unit_object_type.cpp @retail 0xc49b0), the
crew's part for a vehicle: the driver's buttons, facing and throttle.
(Here, after the unit's own update, until units_halo2.c's control input
has the crew; the seat animation's events, which time a driver taking the
controls, come with the animations, and the gunner's aim with weapons on
vehicles). TRUE with a driver: a driven vehicle stays awake */
boolean vehicle_halo2_take_crew_input(
	long vehicle_index)
{
	struct vehicle_halo2 *vehicle = vehicle_halo2_get(vehicle_index);
	struct unit_halo2 const *driver;

	if (!vehicle || vehicle->unit.driver_index == NONE ||
		((vehicle->unit.object.vitality_flags >> _object_halo2_body_depleted_bit) & 1))
	{
		return FALSE;
	}
	driver = unit_halo2_get(vehicle->unit.driver_index);
	if (!driver)
		return FALSE;
	vehicle->unit.input_buttons |= driver->input_buttons & VEHICLE_DRIVE_HALO2_DRIVER_BUTTONS;
	vehicle->unit.facing_goal = driver->facing_goal;
	vehicle->unit.throttle = driver->throttle;
	return TRUE;
}

/* K vehicle_on_simulation_tick (@retail 0xefde0), the drive: a free,
physics-active vehicle that drives takes its controls; one at rest with
nothing to keep it awake skips the step (its suspension's last settle
comes with the suspension); otherwise the state is prepared and its type's
drive runs. TRUE to stay awake. (Only the wheel drive is here) */
boolean vehicle_halo2_drive(
	long vehicle_index)
{
	struct vehicle_halo2 *vehicle = vehicle_halo2_get(vehicle_index);
	struct vehicle_definition_halo2 const *definition = vehicle ? vehicle_drive_halo2_definition(vehicle) : NULL;
	static struct vehicle_drive_halo2_state state;
	real heading_error = 0.0f;

	if (!vehicle || !definition || definition->type == _vehicle_halo2_no_drive ||
		((vehicle->unit.object.vitality_flags >> _object_halo2_body_depleted_bit) & 1) ||
		!((vehicle->unit.object.rigid_body_flags >> _object_halo2_physics_active_bit) & 1) ||
		vehicle->unit.object.parent_index != NONE || (definition->physics.flags & VEHICLE_PHYSICS_HALO2_DISABLE_STEP))
	{
		return FALSE;
	}
	vehicle_drive_halo2_update_controls(vehicle, definition, &heading_error);
	if (((vehicle->unit.object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1) &&
		!vehicle_drive_halo2_has_active_controls(vehicle, definition))
	{
		return FALSE;
	}
	if (!vehicle_drive_halo2_prepare_state(&state, vehicle_index))
		return TRUE;
	if (!((vehicle->driving_flags >> _vehicle_halo2_fixed_motion_bit) & 1) && definition->type == _vehicle_halo2_wheel_drive)
		vehicle_drive_halo2_update_wheel_drive(vehicle, definition, &state);
	return TRUE;
}

#endif
