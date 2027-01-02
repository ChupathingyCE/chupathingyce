/*
BIPEDS_HALO2.C

Halo 2's bipeds (bipeds_halo2.h): creation, the turn toward the facing
goal, and walking: the player's speeds from the globals' player settings
made into a velocity on the ground (or in the air under gravity), given to
the biped's character body, which the physics step moves against the level
and the other bodies.

What the Xbox does that isn't here yet: animations (their movement rates
and turns in place for bipeds without player speeds), crouch, jump,
flight, lunges, ragdolls and death, landing recovery, platforms and
support bodies, conveyors, stun, and the contact search that finds the
support (K character_physics_update_ground_contact @retail 0x1f19c0): the
ground here is one ray down through the seam at the pill's foot (the way K
biped_probe_ground @retail 0xdf880 asks the level), with the contact
search's distances.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/characters/bipeds.cpp, biped_physics_reset.cpp,
character_motion_and_contacts.cpp, character_physics_walking.cpp;
K/src/physics/physlib_component_body_creation.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "units/bipeds_halo2.h"
#include "units/unit_animation_halo2.h"
#include "units/units_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "physics/physlib_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/mcc/halo2_mcc.h"
#include "../../port/common/halo2/physics/physics_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

typedef char biped_halo2_size_check[sizeof(struct biped_halo2) == BIPED_HALO2_SIZE ? 1 : -1];
typedef char biped_halo2_flags_check[offsetof(struct biped_halo2, biped_flags) == 0x348 ? 1 : -1];
typedef char biped_halo2_airborne_check[offsetof(struct biped_halo2, airborne_ticks) == 0x399 ? 1 : -1];
typedef char biped_halo2_jump_check[offsetof(struct biped_halo2, jump_ticks) == 0x39C ? 1 : -1];
typedef char biped_halo2_idle_check[offsetof(struct biped_halo2, idle_transition_state) == 0x3A8 ? 1 : -1];
typedef char biped_halo2_camera_check[offsetof(struct biped_halo2, camera_head_offset) == 0x3CC ? 1 : -1];
typedef char biped_halo2_mode_check[offsetof(struct biped_halo2, physics_mode) == 0x3DC ? 1 : -1];
typedef char biped_halo2_carrier_check[offsetof(struct biped_halo2, carrier_object_index) == 0x3E4 ? 1 : -1];
typedef char biped_halo2_support_check[offsetof(struct biped_halo2, walker.support_component_index) == 0x408 ? 1 : -1];
typedef char biped_halo2_material_check[offsetof(struct biped_halo2, walker.material) == 0x44C ? 1 : -1];
typedef char biped_halo2_normal_check[offsetof(struct biped_halo2, walker.normal) == 0x450 ? 1 : -1];
typedef char biped_halo2_landing_check[offsetof(struct biped_halo2, walker.landing_speed) == 0x45C ? 1 : -1];
typedef char biped_halo2_walker_check[sizeof(struct biped_halo2_walker) == BIPED_HALO2_WALKER_SIZE ? 1 : -1];

enum
{
	/* K bipeds.cpp */
	BIPED_HALO2_MAX_COUNTER = 0x7F,
	_biped_halo2_movement_idle_or_turn = 0,
	/* K s_biped_movement flags (biped_physics_halo2) */
	_biped_halo2_movement_player_speeds_bit = 2,
	_biped_halo2_movement_follows_surfaces_bit = 3,
	_biped_halo2_movement_flies_bit = 4,
	/* K s_physics_movement_settings (character_motion_and_contacts.cpp),
	at the globals' player_information */
	BIPED_HALO2_SETTINGS_FORWARD_OFFSET = 0x2C,
	BIPED_HALO2_SETTINGS_BACKWARD_OFFSET = 0x30,
	BIPED_HALO2_SETTINGS_SIDEWAYS_OFFSET = 0x34,
	BIPED_HALO2_SETTINGS_ACCELERATION_OFFSET = 0x38,
	BIPED_HALO2_SETTINGS_AIRBORNE_ACCELERATION_OFFSET = 0x4C,
	/* K s_physics_capsule_element: radius, then the two ends */
	BIPED_HALO2_PILL_RADIUS_OFFSET = 0x2C,
	BIPED_HALO2_PILL_ENDS_OFFSET = 0x30,
	/* MCC's (halo2_mcc_layouts.inc, the pills 0x50 -> 0x70): the same
	element with its Havok header grown, the radius and the ends 0xC on */
	BIPED_HALO2_MCC_PILL_SIZE = 0x70,
	BIPED_HALO2_MCC_PILL_RADIUS_OFFSET = 0x38,
	BIPED_HALO2_MCC_PILL_ENDS_OFFSET = 0x40,
	/* K physlib_component_body_creation.cpp: mean velocity motion */
	BIPED_HALO2_MOTION_MEAN_VELOCITY = 5,
	/* K landing kinds */
	_biped_halo2_landing_hard = 1,
};

/* K e_movement_direction (character_physics_records.h); 0 none */
enum
{
	BIPED_HALO2_MOVEMENT_DIRECTION_NONE = 0,
	BIPED_HALO2_MOVEMENT_DIRECTION_IDLE = 1,
	BIPED_HALO2_MOVEMENT_DIRECTION_RIGHT = 2,
	BIPED_HALO2_MOVEMENT_DIRECTION_LEFT = 3,
	BIPED_HALO2_MOVEMENT_DIRECTION_FORWARD = 4,
	BIPED_HALO2_MOVEMENT_DIRECTION_BACK = 5
};

/* K character_motion_and_contacts.cpp k_minimum_rotation_rate,
k_facing_snap_cosine_limit, k_facing_near_aligned_cosine,
k_unlimited_walking_acceleration */
#define BIPED_HALO2_MINIMUM_ROTATION_RATE 0.0001f
#define BIPED_HALO2_FACING_SNAP_COSINE_LIMIT 0.5f
#define BIPED_HALO2_FACING_NEAR_ALIGNED_COSINE 0.99f
#define BIPED_HALO2_UNLIMITED_WALKING_ACCELERATION 3.4028234663852886e+38f
/* K bipeds.cpp _control_tight_turn_bit, in the control flags (0x148, our input_buttons) */
#define BIPED_HALO2_CONTROL_TIGHT_TURN_BIT 3

/* K bipeds.cpp k_movement_input_threshold */
#define BIPED_HALO2_MOVEMENT_INPUT_THRESHOLD 0.1f
/* K character_motion_and_contacts.cpp k_default_movement_acceleration */
#define BIPED_HALO2_DEFAULT_ACCELERATION 4.8f
/* K character_physics_walking.cpp */
#define BIPED_HALO2_GROUND_ADHESION_SPEED 0.234f
#define BIPED_HALO2_GROUND_MINIMUM_NORMAL_Z 0.001f
#define BIPED_HALO2_WALL_VERTICAL_MOVEMENT_SCALE 5.0f
#define BIPED_HALO2_CONTACT_AIRBORNE_MAX_DISTANCE 0.1f
#define BIPED_HALO2_CONTACT_GROUNDED_MAX_DISTANCE 0.2f
/* (ours) how far above the pill's foot the ground ray starts, so a foot
pressed a little into the floor still finds it */
#define BIPED_HALO2_PROBE_LEAD 0.25f
/* K k_airborne_delay_seconds (biped_airborne.cpp), k_exit_placement_attempts (bipeds.cpp) */
#define BIPED_HALO2_AIRBORNE_DELAY_SECONDS 0.18f
#define BIPED_HALO2_EXIT_PLACEMENT_ATTEMPTS 2
/* (ours) the seam has no zero inverse inertia: an inertia this large, and
the turn reset each tick, keep the character body upright */
#define BIPED_HALO2_LOCKED_INERTIA 1.0e12f

/* K bipeds.cpp: _unit_definition_block_impulses_and_idle_turns_bit,
_biped_align_to_surface_bit, k_strong_damage_impulse, k_impulse_spin_angle,
k_biped_random_fraction; K biped_airborne.h k_airborne_delay_seconds */
#define BIPED_HALO2_BLOCK_IMPULSES_BIT 20
#define BIPED_HALO2_ALIGN_TO_SURFACE_BIT 3
#define BIPED_HALO2_STRONG_DAMAGE_IMPULSE 1.4f
#define BIPED_HALO2_IMPULSE_SPIN_ANGLE 1.5707964f
#define BIPED_HALO2_RANDOM_FRACTION 1.5259022e-05f
#define BIPED_HALO2_AIRBORNE_DELAY_SECONDS 0.18f

/* ---------- structures */

/* what the walking code reads (K s_biped_movement_input, its parts) */
struct biped_halo2_movement_input
{
	boolean physics_active, airborne, slipping, player_speeds;
	real scale;
	real gravity;
	real acceleration;
	real airborne_acceleration;
	real_vector3d control;
	real_vector3d facing;
	real_vector3d facing_goal;
	real_vector3d direction;
	real_vector3d up;
	real_vector3d velocity;          /* requested, local: forward, left, up */
	real_vector3d body_velocity;
	real_vector3d support_normal;
	struct biped_ground_physics_halo2 const *ground;
	/* K k_movement_input_facing_goal_reached_flag: the animation's turn
	reached the facing goal (idle may interrupt) */
	boolean facing_goal_reached, may_interrupt;
};

/* ---------- private code */

static struct biped_definition_halo2 const *biped_halo2_definition(
	struct biped_halo2 const *biped)
{
	return tag_get(0x62697064UL /* 'bipd' */, biped->unit.object.definition_index);
}

static real biped_halo2_normalize(
	real_vector3d *vector)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (length > 0.0001f)
	{
		vector->i /= length;
		vector->j /= length;
		vector->k /= length;
		return length;
	}
	return 0.0f;
}

static real biped_halo2_settings_real(
	long offset)
{
	struct globals_halo2 *globals = globals_halo2_get();
	unsigned char const *settings = globals && globals->player_information ? xbox_pointer(globals->player_information) : NULL;
	real value;

	if (!settings)
		return 0.0f;
	memcpy(&value, settings + offset, sizeof(value));
	return value;
}

/* K character_physics_reset_walker (character_physics_walking.cpp @retail
0x1f03e0) */
static void biped_halo2_reset_walker(
	struct biped_halo2_walker *walker)
{
	memset(walker, 0, sizeof(*walker));
	walker->last_input_tick = NONE;
	walker->normal.k = 1.0f;
	walker->material = NONE;
	walker->cleared_with_material = NONE;
	walker->support_object_index = NONE;
	walker->support_component_index = NONE;
	walker->support_rigid_body_index = NONE;
	/* the identity transform: scale 1, forward, left, up */
	walker->matrix[0] = 1.0f;
	walker->matrix[1] = 1.0f;
	walker->matrix[5] = 1.0f;
	walker->matrix[9] = 1.0f;
}

/* K biped_restore_default_physics (biped_physics_reset.cpp @retail
0xe5930), a living biped's: walking, or flight for a flyer (which comes
with flight; it walks here) */
static void biped_halo2_restore_default_physics(
	struct biped_halo2 *biped)
{
	biped->physics_mode = _biped_halo2_physics_walking;
	biped_halo2_reset_walker(&biped->walker);
}

/* K biped_on_physics_detached (bipeds.cpp @retail 0xde4c0) */
static void biped_halo2_on_physics_detached(
	long biped_index)
{
	struct biped_halo2 *biped = biped_halo2_get(biped_index);

	biped->biped_flags = 0;
	biped->animation_movement_class = _biped_halo2_movement_idle_or_turn;
	biped->ragdoll_mode = 0;
	biped->landing_ticks = 0;
	biped->landing_duration_ticks = 0;
	biped->landing_kind = NONE;
	biped->last_fall_dialogue_time = NONE;
	biped->melee_target_index = NONE;
	biped->bump_object_index = NONE;
	biped->bump_ticks = 0;
	biped->airborne_ticks = 0;
	biped->slipping_ticks = 0;
	biped->pivot_effect_ticks = 0;
	biped->jump_ticks = BIPED_HALO2_MAX_COUNTER;
	biped->biped_stun_ticks = 0;
	biped->jump_hold_ticks = 0;
	biped->unit.crouch = 0.0f;
	biped->bank_angle = 0.0f;
	biped->torso_lean_fraction = 0.0f;
	biped->last_ground_position = biped->unit.object.position;
	biped->ground_surface_index = NONE;
	biped->ground_sector_index = NONE;
	biped->ground_instance_index = NONE;
	biped->ground_object_index = NONE;
	biped->ground_bsp_key = NONE;
	biped->ground_probe_time = NONE;
	biped->character_definition_index = NONE;
	biped->physics_object_index = biped_index;
	biped->physics_mode = _biped_halo2_physics_none;
	biped->carrier_object_index = NONE;
	biped->settled_carrier_index = NONE;
	biped_halo2_restore_default_physics(biped);
}

/* the pill's foot: the lowest point of the shape, from the object's place */
static real biped_halo2_foot_height(
	long biped_index)
{
	float a[3], b[3], radius, mass;

	if (!biped_halo2_character_shape(biped_index, a, b, &radius, &mass))
		return 0.0f;
	return (a[2] < b[2] ? a[2] : b[2]) - radius;
}

/* the support: a ray down from the pill's foot (K biped_probe_ground
@retail 0xdf880 asks the level this way), as far as the contact search
reaches (K k_contact_grounded_max_distance, or airborne
k_contact_airborne_max_distance); a slope steeper than the definition's
is no support (K character_physics_find_walkable_support @retail 0x1f2250) */
static boolean biped_halo2_find_support(
	long biped_index,
	struct biped_definition_halo2 const *definition,
	real_vector3d *normal)
{
	struct biped_halo2 *biped = biped_halo2_get(biped_index);
	real reach = ((biped->biped_flags >> _biped_halo2_airborne_bit) & 1) ?
		BIPED_HALO2_CONTACT_AIRBORNE_MAX_DISTANCE : BIPED_HALO2_CONTACT_GROUNDED_MAX_DISTANCE;
	real foot = biped->unit.object.position.z + biped_halo2_foot_height(biped_index);
	float from[3], to[3];
	struct halo2_physics_hit hit;

	from[0] = to[0] = biped->unit.object.position.x;
	from[1] = to[1] = biped->unit.object.position.y;
	from[2] = foot + BIPED_HALO2_PROBE_LEAD;
	to[2] = foot - reach;
	if (!halo2_physics_ray(from, to, HALO2_LAYER_BIPED, (int)(biped_index & 0xFFFF), &hit))
		return FALSE;
	if (hit.normal[2] < definition->biped.physics.ground_physics.cosine_maximum_slope_angle)
		return FALSE;
	normal->i = hit.normal[0];
	normal->j = hit.normal[1];
	normal->k = hit.normal[2];
	biped->ground_hit_position.x = hit.point[0];
	biped->ground_hit_position.y = hit.point[1];
	biped->ground_hit_position.z = hit.point[2];
	return TRUE;
}

/* K biped_update_facing (bipeds.cpp @retail 0xe01d0), a walker's turn
about world up at the definition's moving turn speed, stopping on the
goal. (The turns in place of idle animations come with the animations) */
static void biped_halo2_update_facing(
	struct biped_halo2 *biped,
	struct biped_definition_halo2 const *definition)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real_vector3d direction = biped->unit.facing_goal;
	real_vector3d turned = biped->unit.object.forward;
	real side, angle, sine, cosine, overshoot, i, length;
	boolean right;

	direction.k = 0.0f;
	length = (real)sqrt(direction.i * direction.i + direction.j * direction.j);
	if (length == 0.0f)
		return;
	direction.i /= length;
	direction.j /= length;
	side = direction.i * biped->unit.object.forward.j - direction.j * biped->unit.object.forward.i;
	right = side > 0.0f;
	angle = (time ? time->seconds_per_tick : 1.0f / 30.0f) * definition->biped.moving_turning_speed;
	cosine = (real)cos(angle);
	sine = (real)sin(angle);
	if (right)
		sine = -sine;
	i = turned.i * cosine - turned.j * sine;
	turned.j = turned.i * sine + turned.j * cosine;
	turned.i = i;
	overshoot = direction.i * turned.j - direction.j * turned.i;
	if (right ? overshoot < 0.0f : overshoot > 0.0f)
	{
		turned.i = direction.i;
		turned.j = direction.j;
		turned.k = 0.0f;
		biped->unit.object.up.i = 0.0f;
		biped->unit.object.up.j = 0.0f;
		biped->unit.object.up.k = 1.0f;
	}
	biped_halo2_normalize(&turned);
	biped->unit.object.forward = turned;
}

/* K rotate_direction (biped_lunge_and_ragdoll.cpp): a vector turned about a
unit axis by an angle's sine and cosine */
static void biped_halo2_rotate_about(
	real_vector3d *vector,
	real_vector3d const *axis,
	real sine,
	real cosine)
{
	real dot = vector->i * axis->i + vector->j * axis->j + vector->k * axis->k;
	real projected = dot * (1.0f - cosine);
	real cross_i = vector->j * axis->k - vector->k * axis->j;
	real cross_j = vector->k * axis->i - vector->i * axis->k;
	real cross_k = vector->i * axis->j - vector->j * axis->i;

	vector->i = vector->i * cosine + projected * axis->i - cross_i * sine;
	vector->j = vector->j * cosine + projected * axis->j - cross_j * sine;
	vector->k = vector->k * cosine + projected * axis->k - cross_k * sine;
}

/* K biped_build_movement_input (bipeds.cpp @retail 0xdc5c0) with K
character_physics_initialize_movement_input (@retail 0x1e5bb0) and K
character_physics_set_walking_input (@retail 0x1e6120): the player's
speeds from the globals' player settings scaled by the control, in the
facing goal's frame */
static void biped_halo2_build_movement_input(
	long biped_index,
	struct biped_definition_halo2 const *definition,
	int body,
	struct biped_halo2_movement_input *input)
{
	struct biped_halo2 *biped = biped_halo2_get(biped_index);
	float const *physics = main_halo2_storage.physics;
	float linear[3], angular[3];

	memset(input, 0, sizeof(*input));
	input->physics_active = (biped->unit.object.rigid_body_flags >> _object_halo2_physics_active_bit) & 1;
	input->airborne = (biped->biped_flags >> _biped_halo2_airborne_bit) & 1;
	input->slipping = (biped->biped_flags >> _biped_halo2_slipping_bit) & 1;
	input->player_speeds = (definition->biped.physics.flags >> _biped_halo2_movement_player_speeds_bit) & 1;
	input->scale = biped->landing_kind == _biped_halo2_landing_hard ? 0.0f : 1.0f;
	input->gravity = physics ? physics[0] : 4.1712594f;
	input->control = biped->unit.throttle;
	input->up = biped->unit.object.up;
	input->facing_goal = biped->unit.facing_goal;
	input->facing = biped->unit.aim_direction;
	input->support_normal = biped->walker.normal;
	input->ground = &definition->biped.physics.ground_physics;
	input->acceleration = BIPED_HALO2_DEFAULT_ACCELERATION;
	input->direction = biped->unit.object.forward;
	if (body >= 0)
	{
		halo2_physics_body_velocity(body, linear, angular);
		input->body_velocity.i = linear[0];
		input->body_velocity.j = linear[1];
		input->body_velocity.k = linear[2];
	}
	if (input->player_speeds)
	{
		real_vector3d control = input->control;
		real squared = control.k * control.k + control.j * control.j + control.i * control.i;

		if (squared > 1.0f)
		{
			double scale = 1.0 / sqrt(squared);

			control.i = (real)(control.i * scale);
			control.j = (real)(control.j * scale);
		}
		/* (crouch blends in the crouched speeds; it comes with crouch) */
		input->velocity.i = control.i > 0.0f ? biped_halo2_settings_real(BIPED_HALO2_SETTINGS_FORWARD_OFFSET) :
			biped_halo2_settings_real(BIPED_HALO2_SETTINGS_BACKWARD_OFFSET);
		input->velocity.j = biped_halo2_settings_real(BIPED_HALO2_SETTINGS_SIDEWAYS_OFFSET);
		input->velocity.k = 0.0f;
		input->acceleration = biped_halo2_settings_real(BIPED_HALO2_SETTINGS_ACCELERATION_OFFSET);
		input->airborne_acceleration = biped_halo2_settings_real(BIPED_HALO2_SETTINGS_AIRBORNE_ACCELERATION_OFFSET);
		input->velocity.i *= control.i;
		input->velocity.j *= control.j;
		input->direction = input->facing_goal;
	}
	else
	{
		/* K character_physics_initialize_movement_input (character_motion_and_contacts.cpp
		@retail 0x1e5bb0, :576): a biped without player speeds moves by its
		base animation's frame movement, scaled, and turns by its turn
		rate about up, snapping to the facing goal in a turn animation
		under a tight turn; then K character_physics_set_walking_input
		(@retail 0x1e6120) walks along the turned forward, with no
		acceleration limit on firm footing */
		struct animation_state_halo2 *state = animation_state_halo2_get(biped_index);
		struct unit_animation_control_halo2 const *control = unit_animation_halo2_control(biped_index);
		boolean holds_death_pose = control && (control->flags & UNIT_ANIMATION_HALO2_HOLDS_DEATH_POSE_FLAG);

		if (state && state->graph_tag_index != NONE &&
			state->channels[_animation_state_halo2_channel_base].graph_tag_index != NONE &&
			state->channels[_animation_state_halo2_channel_base].animation_id.index != NONE && !holds_death_pose)
		{
			real_vector3d movement;
			real turn_rate;

			animation_state_halo2_movement_rate_get(state, biped_index, &movement, &turn_rate);
			input->velocity.i = movement.i * input->scale;
			input->velocity.j = movement.j * input->scale;
			input->velocity.k = movement.k * input->scale;
			if (!(fabs(turn_rate) < BIPED_HALO2_MINIMUM_ROTATION_RATE))
			{
				struct main_halo2_game_time const *time = main_halo2_game_time();
				long const current_set = string_id_halo2_to_kirk(state->current.set);
				boolean turning = current_set == _halo2_animation_turn_left || current_set == _halo2_animation_turn_right;
				boolean snap = (biped->unit.input_buttons >> BIPED_HALO2_CONTROL_TIGHT_TURN_BIT) & 1;
				real rotation = turn_rate * (time ? time->seconds_per_tick : 1.0f / 30.0f);
				real_vector3d rotated = input->direction;

				biped_halo2_rotate_about(&rotated, &input->up, (real)sin(rotation), (real)cos(rotation));
				if (snap && turning)
				{
					real_vector3d const *goal = &input->facing_goal, *forward = &input->direction;
					real alignment = goal->i * forward->i + goal->j * forward->j + goal->k * forward->k;

					if (alignment > BIPED_HALO2_FACING_SNAP_COSINE_LIMIT)
					{
						real_vector3d old_cross, new_cross;
						boolean moved_away;

						old_cross.i = goal->j * forward->k - goal->k * forward->j;
						old_cross.j = goal->k * forward->i - goal->i * forward->k;
						old_cross.k = goal->i * forward->j - goal->j * forward->i;
						new_cross.i = goal->j * rotated.k - goal->k * rotated.j;
						new_cross.j = goal->k * rotated.i - goal->i * rotated.k;
						new_cross.k = goal->i * rotated.j - goal->j * rotated.i;
						moved_away = alignment > BIPED_HALO2_FACING_NEAR_ALIGNED_COSINE &&
							alignment > goal->i * rotated.i + goal->j * rotated.j + goal->k * rotated.k;
						if ((input->up.i * old_cross.i + input->up.j * old_cross.j + input->up.k * old_cross.k) *
							(input->up.i * new_cross.i + input->up.j * new_cross.j + input->up.k * new_cross.k) <= 0.0f ||
							moved_away)
						{
							rotated = *goal;
							input->facing_goal_reached = TRUE;
							input->may_interrupt = TRUE;
						}
					}
				}
				/* (K's walker takes its forward from the input in
				character_physics_orient_walker: the turned forward is the
				biped's) */
				input->direction = rotated;
				biped->unit.object.forward = rotated;
			}
		}
		if (!input->slipping && !input->airborne)
			input->acceleration = BIPED_HALO2_UNLIMITED_WALKING_ACCELERATION;
	}
}

/* K character_physics_compute_walking_velocity (character_physics_walking.cpp
@retail 0x1f0870), without support bodies or platforms (K
character_physics_step_walker @retail 0x1f0450 adds their velocity) and
without surface followers: the next velocity in the world */
static void biped_halo2_compute_walking_velocity(
	struct biped_halo2 *biped,
	struct biped_halo2_movement_input const *input,
	real_vector3d *out)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real step_time = time ? time->seconds_per_tick : 1.0f / 30.0f;
	real_vector3d const *current = &input->body_velocity;
	boolean slipping = input->slipping;

	if (!input->physics_active)
	{
		real_vector3d left;

		left.i = input->up.j * input->direction.k - input->up.k * input->direction.j;
		left.j = input->up.k * input->direction.i - input->up.i * input->direction.k;
		left.k = input->up.i * input->direction.j - input->up.j * input->direction.i;
		out->i = input->direction.i * input->velocity.i * input->scale + left.i * input->velocity.j * input->scale +
			input->up.i * input->velocity.k * input->scale;
		out->j = input->direction.j * input->velocity.i * input->scale + left.j * input->velocity.j * input->scale +
			input->up.j * input->velocity.k * input->scale;
		out->k = input->direction.k * input->velocity.i * input->scale + left.k * input->velocity.j * input->scale +
			input->up.k * input->velocity.k * input->scale;
		slipping = FALSE;
	}
	else if (input->airborne)
	{
		real x = (input->direction.i * input->velocity.i - input->direction.j * input->velocity.j) * input->scale;
		real y = (input->direction.j * input->velocity.i + input->direction.i * input->velocity.j) * input->scale;
		real dx = x - current->i, dy = y - current->j;
		real step = input->airborne_acceleration * step_time;
		real length = (real)sqrt(dx * dx + dy * dy);

		if (length > step && length > 0.0f)
		{
			dx = dx / length * step;
			dy = dy / length * step;
		}
		out->i = current->i + dx;
		out->j = current->j + dy;
		out->k = current->k - input->gravity * step_time;
	}
	else
	{
		real magnitude = (real)sqrt(input->velocity.i * input->velocity.i + input->velocity.j * input->velocity.j +
			input->velocity.k * input->velocity.k);
		real_vector3d desired, delta, limited;
		real step, length;
		boolean limited_step;

		if (input->support_normal.k > BIPED_HALO2_GROUND_MINIMUM_NORMAL_Z)
		{
			desired.i = input->direction.i * input->velocity.i - input->direction.j * input->velocity.j;
			desired.j = input->direction.j * input->velocity.i + input->direction.i * input->velocity.j;
			desired.k = input->velocity.k - (input->support_normal.i * desired.i + input->support_normal.j * desired.j) /
				input->support_normal.k;
		}
		else
		{
			real_vector3d forward = input->facing, left;
			real dot;

			left.i = -forward.j;
			left.j = forward.i;
			left.k = 0.0f;
			biped_halo2_normalize(&left);
			dot = forward.i * input->support_normal.i + forward.j * input->support_normal.j + forward.k * input->support_normal.k;
			forward.i -= input->support_normal.i * dot;
			forward.j -= input->support_normal.j * dot;
			forward.k -= input->support_normal.k * dot;
			dot = left.i * input->support_normal.i + left.j * input->support_normal.j + left.k * input->support_normal.k;
			left.i -= input->support_normal.i * dot;
			left.j -= input->support_normal.j * dot;
			left.k -= input->support_normal.k * dot;
			desired.i = input->velocity.j * left.i + forward.i * input->velocity.i;
			desired.j = input->velocity.j * left.j + forward.j * input->velocity.i;
			desired.k = (input->velocity.j * left.k + forward.k * input->velocity.i + input->velocity.k) *
				BIPED_HALO2_WALL_VERTICAL_MOVEMENT_SCALE;
		}
		biped_halo2_normalize(&desired);
		/* the slopes' speed scales; the original compares with the downhill
		falloff twice, so its second arm is never taken */
		if (input->ground->negative_sine_downhill_falloff_angle >= desired.k)
			magnitude *= input->ground->downhill_velocity_scale;
		else if (desired.k >= input->ground->sine_uphill_cutoff_angle)
			magnitude *= input->ground->uphill_velocity_scale;
		else if (desired.k > input->ground->sine_uphill_falloff_angle)
			magnitude *= 1.0f + (desired.k - input->ground->sine_uphill_falloff_angle) *
				(input->ground->uphill_velocity_scale - 1.0f) /
				(input->ground->sine_uphill_cutoff_angle - input->ground->sine_uphill_falloff_angle);
		magnitude *= input->scale;
		delta.i = desired.i * magnitude - current->i;
		delta.j = desired.j * magnitude - current->j;
		delta.k = desired.k * magnitude - current->k;
		step = input->acceleration * step_time;
		limited = delta;
		length = biped_halo2_normalize(&limited);
		limited_step = length > step;
		if (limited_step)
		{
			limited.i *= step;
			limited.j *= step;
			limited.k *= step;
		}
		else
		{
			limited = delta;
			slipping = FALSE;
		}
		/* ground adhesion (K g_physics_globals ground_adhesion_resume_time:
		the pause comes with the scripts) */
		limited.i -= input->support_normal.i * BIPED_HALO2_GROUND_ADHESION_SPEED;
		limited.j -= input->support_normal.j * BIPED_HALO2_GROUND_ADHESION_SPEED;
		limited.k -= input->support_normal.k * BIPED_HALO2_GROUND_ADHESION_SPEED;
		if (slipping)
			limited.k -= input->gravity * step_time;
		out->i = current->i + limited.i;
		out->j = current->j + limited.j;
		out->k = current->k + limited.k;
	}
	if (slipping)
		biped->biped_flags |= 1U << _biped_halo2_slipping_bit;
	else
		biped->biped_flags &= ~(1U << _biped_halo2_slipping_bit);
	biped->walker.walk_ticks = (unsigned char)(biped->walker.walk_ticks + 1 > 0x7F ? 0x7F : biped->walker.walk_ticks + 1);
}

/* K biped_apply_physics_movement (bipeds.cpp @retail 0xe24f0), its
animation part: the step's direction from the control (K
character_physics_select_animation_direction @retail 0x1e5b50 and
character_physics_select_step_direction, character_physics_walking.cpp
@retail 0x1f1930), the set for it (K biped_choose_movement_animation
@retail 0xe2e90), then the strides blended by speed (player speeds) or by
the control. (A hard landing's and flight's modes, the delayed idle after a
step or a fall, and the platforms' velocity come with them) */
static void biped_halo2_choose_movement_animation(
	long biped_index,
	struct biped_definition_halo2 const *definition,
	struct biped_halo2_movement_input const *input,
	real_vector3d const *velocity,
	struct unit_animation_request_halo2 *request)
{
	struct biped_halo2 *biped = biped_halo2_get(biped_index);
	struct animation_state_halo2 *state = animation_state_halo2_get(biped_index);
	real_vector3d const *control = &input->control;
	long direction = BIPED_HALO2_MOVEMENT_DIRECTION_NONE;

	if (!state)
		return;
	if (input->facing_goal_reached)
	{
		direction = BIPED_HALO2_MOVEMENT_DIRECTION_IDLE;
	}
	else if (control->i != 0.0f || control->j != 0.0f || control->k != 0.0f)
	{
		if (fabs(control->i) < fabs(control->j))
			direction = control->j < 0.0f ? BIPED_HALO2_MOVEMENT_DIRECTION_RIGHT : BIPED_HALO2_MOVEMENT_DIRECTION_LEFT;
		else
			direction = control->i < 0.0f ? BIPED_HALO2_MOVEMENT_DIRECTION_BACK : BIPED_HALO2_MOVEMENT_DIRECTION_FORWARD;
	}
	if (biped->landing_kind != _biped_halo2_landing_hard && request->set == string_id_halo2_resolve(_halo2_animation_idle))
	{
		switch (direction)
		{
		case BIPED_HALO2_MOVEMENT_DIRECTION_RIGHT:
			request->set = string_id_halo2_resolve(_halo2_animation_move_right);
			break;
		case BIPED_HALO2_MOVEMENT_DIRECTION_LEFT:
			request->set = string_id_halo2_resolve(_halo2_animation_move_left);
			break;
		case BIPED_HALO2_MOVEMENT_DIRECTION_FORWARD:
			request->set = string_id_halo2_resolve(_halo2_animation_move_forward);
			break;
		case BIPED_HALO2_MOVEMENT_DIRECTION_BACK:
			request->set = string_id_halo2_resolve(_halo2_animation_move_back);
			break;
		}
		/* whether idle may interrupt the current set */
		if (direction)
			request->allow_idle = input->may_interrupt;
	}
	/* blend by speed or by the control */
	if (state->graph_tag_index != NONE && animation_channel_halo2_valid(&state->channels[_animation_state_halo2_channel_base]) &&
		state->current.set != string_id_halo2_resolve(_halo2_animation_scripted) && !(biped->unit.object.awake_ticks > 0))
	{
		if ((definition->biped.physics.flags >> _biped_halo2_movement_player_speeds_bit) & 1)
		{
			/* the velocity in the biped's frame (K matrix4x3_from_forward_and_up,
			matrix4x3_unapply_vector) */
			real_vector3d const *forward = &biped->unit.object.forward, *up = &biped->unit.object.up;
			real_vector3d left, local;

			left.i = up->j * forward->k - up->k * forward->j;
			left.j = up->k * forward->i - up->i * forward->k;
			left.k = up->i * forward->j - up->j * forward->i;
			local.i = velocity->i * forward->i + velocity->j * forward->j + velocity->k * forward->k;
			local.j = velocity->i * left.i + velocity->j * left.j + velocity->k * left.k;
			local.k = velocity->i * up->i + velocity->j * up->j + velocity->k * up->k;
			animation_state_halo2_blend_by_speed(state, biped_index, &local);
		}
		else
		{
			animation_state_halo2_blend_by_input(state, biped_index, control);
		}
	}
}

/* ---------- public code */

struct biped_halo2 *biped_halo2_get(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || header->type != _object_halo2_biped)
		return NULL;
	return (struct biped_halo2 *)object_halo2_get(object_index);
}

/* K biped_on_create (@retail 0xdc540): the unit's creation (K's type
chain runs the unit's first), then a clean, detached biped */
boolean biped_halo2_create(
	long biped_index,
	struct object_halo2_placement const *placement)
{
	if (!unit_halo2_create(biped_index, placement))
		return FALSE;
	biped_halo2_on_physics_detached(biped_index);
	return TRUE;
}

boolean biped_halo2_character_shape(
	long biped_index,
	float a[3],
	float b[3],
	float *radius,
	float *mass)
{
	struct biped_halo2 const *biped = biped_halo2_get(biped_index);
	struct biped_definition_halo2 const *definition = biped ? biped_halo2_definition(biped) : NULL;
	struct biped_physics_halo2 const *physics;
	unsigned char const *pill;
	long index, radius_offset, ends_offset;
	boolean mcc;

	if (!definition)
		return FALSE;
	physics = &definition->biped.physics;
	/* K character_physics_get_living_shape: entry 0 standing, 1 crouched */
	index = ((biped->unit.state_flags >> _unit_halo2_crouching_bit) & 1) && physics->pill_shapes.count > 1 ? 1 : 0;
	mcc = halo2_mcc_loaded();
	pill = tag_block_halo2_element(&physics->pill_shapes, index,
		mcc ? BIPED_HALO2_MCC_PILL_SIZE : BIPED_PHYSICS_HALO2_PILL_SIZE);
	if (!pill)
		return FALSE;
	radius_offset = mcc ? BIPED_HALO2_MCC_PILL_RADIUS_OFFSET : BIPED_HALO2_PILL_RADIUS_OFFSET;
	ends_offset = mcc ? BIPED_HALO2_MCC_PILL_ENDS_OFFSET : BIPED_HALO2_PILL_ENDS_OFFSET;
	memcpy(radius, pill + radius_offset, sizeof(*radius));
	memcpy(a, pill + ends_offset, 3 * sizeof(float));
	memcpy(b, pill + ends_offset + 0x10, 3 * sizeof(float));
	*mass = physics->mass;
	return TRUE;
}

/* K biped_apply_damage_impulse (bipeds.cpp @retail 0xde620): unless the
unit's definition blocks impulses, the push (halved for a living biped)
makes it slip; a dead, surface-aligned or flying biped is also spun about
the horizontal axis across the push, by a random share of the push; a
strong push marks it airborne (K biped_mark_airborne @retail 0xe57e0: the
flag, the airborne delay's ticks, off rest); then the push and the spin go
to its body (K object_apply_impulse). (The fallen body's platform and
ragdoll, and the strong push turning a loose non-player biped, come with
ragdolls and the AI) */
void biped_halo2_apply_damage_impulse(
	long biped_index,
	real_vector3d const *impulse)
{
	struct biped_halo2 *biped = biped_halo2_get(biped_index);
	struct biped_definition_halo2 const *definition = biped ? biped_halo2_definition(biped) : NULL;
	boolean strong, request_spin = FALSE, request_push, dead;
	real_vector3d velocity, spin = { 0.0f, 0.0f, 0.0f };
	real_point3d position;

	if (!definition || ((definition->unit.flags >> BIPED_HALO2_BLOCK_IMPULSES_BIT) & 1))
		return;
	strong = impulse->i * impulse->i + impulse->j * impulse->j + impulse->k * impulse->k >
		BIPED_HALO2_STRONG_DAMAGE_IMPULSE * BIPED_HALO2_STRONG_DAMAGE_IMPULSE;
	dead = (biped->unit.object.vitality_flags >> _object_halo2_body_depleted_bit) & 1;
	velocity = *impulse;
	if (!dead)
	{
		velocity.i *= 0.5f;
		velocity.j *= 0.5f;
		velocity.k *= 0.5f;
	}
	biped->biped_flags |= 1U << _biped_halo2_slipping_bit;
	if (dead || ((definition->biped.physics.flags >> BIPED_HALO2_ALIGN_TO_SURFACE_BIT) & 1) ||
		biped->physics_mode == _biped_halo2_physics_flying)
	{
		real_vector3d axis;
		real length, magnitude, angle;

		/* up x velocity */
		axis.i = -velocity.j;
		axis.j = velocity.i;
		axis.k = 0.0f;
		length = (real)sqrt(axis.i * axis.i + axis.j * axis.j + axis.k * axis.k);
		if (length > 0.0f)
		{
			axis.i /= length;
			axis.j /= length;
		}
		magnitude = (real)sqrt(velocity.i * velocity.i + velocity.k * velocity.k + velocity.j * velocity.j);
		angle = (real)main_halo2_random(main_halo2_deterministic_seed()) * BIPED_HALO2_RANDOM_FRACTION * magnitude *
			BIPED_HALO2_IMPULSE_SPIN_ANGLE;
		spin.i = axis.i * angle;
		spin.j = axis.j * angle;
		spin.k = axis.k * angle;
		request_spin = strong || !dead;
	}
	if (strong)
	{
		struct main_halo2_game_time const *time = main_halo2_game_time();

		biped->biped_flags |= 1U << _biped_halo2_airborne_bit;
		biped->airborne_ticks = (signed char)lroundf((time ? time->ticks_per_second : 30) * BIPED_HALO2_AIRBORNE_DELAY_SECONDS);
		object_halo2_set_physics_at_rest(biped_index, FALSE);
	}
	request_push = biped->physics_mode != _biped_halo2_physics_fallen || strong;
	if (request_push || request_spin)
	{
		object_halo2_world_position(biped_index, &position);
		object_halo2_apply_impulse(biped_index, NONE, &position, request_push ? &velocity : NULL, request_spin ? &spin : NULL);
	}
}

/* a biped tag's pill (K s_physics_capsule_element: 0 standing, 1
crouched): its ends in the biped's frame and its radius; FALSE without one
(K spawn_point_has_room reads the first) */
boolean biped_halo2_definition_pill(
	long tag_index,
	long index,
	float a[3],
	float b[3],
	float *radius)
{
	struct biped_definition_halo2 const *definition = tag_get(0x62697064UL /* 'bipd' */, tag_index);
	unsigned char const *pill;
	boolean mcc = halo2_mcc_loaded();

	if (!definition || index < 0 || index >= definition->biped.physics.pill_shapes.count)
		return FALSE;
	pill = tag_block_halo2_element(&definition->biped.physics.pill_shapes, index,
		mcc ? BIPED_HALO2_MCC_PILL_SIZE : BIPED_PHYSICS_HALO2_PILL_SIZE);
	if (!pill)
		return FALSE;
	memcpy(radius, pill + (mcc ? BIPED_HALO2_MCC_PILL_RADIUS_OFFSET : BIPED_HALO2_PILL_RADIUS_OFFSET), sizeof(*radius));
	memcpy(a, pill + (mcc ? BIPED_HALO2_MCC_PILL_ENDS_OFFSET : BIPED_HALO2_PILL_ENDS_OFFSET), 3 * sizeof(float));
	memcpy(b, pill + (mcc ? BIPED_HALO2_MCC_PILL_ENDS_OFFSET : BIPED_HALO2_PILL_ENDS_OFFSET) + 0x10, 3 * sizeof(float));
	return TRUE;
}

/* K biped_tick_movement_and_animation (bipeds.cpp @retail 0xdd360), a
walker's: the unit's update first, the level facing goal, small controls
dropped, the airborne count, the turn, then the velocity to the body; a
rider's: its set, the late update asked of its root, its channels.
Without a component (K keeps a seated rider's, out of the world) nothing
runs. (The stun, landings, skids and the camera come with them) */
boolean biped_halo2_update(
	long biped_index)
{
	struct biped_halo2 *biped = biped_halo2_get(biped_index);
	struct biped_definition_halo2 const *definition = biped ? biped_halo2_definition(biped) : NULL;
	struct biped_halo2_movement_input input;
	struct main_halo2_game_time const *time = main_halo2_game_time();
	boolean keep_awake = unit_halo2_update(biped_index);
	struct unit_animation_request_halo2 request;
	int body;
	real_vector3d velocity, normal;
	float linear[3], angular[3] = { 0.0f, 0.0f, 0.0f };

	biped = biped_halo2_get(biped_index);
	if (!biped || !definition || biped->unit.object.physics_component_index == NONE)
		return keep_awake;
	/* the request starts as the current mode's idle */
	request.mode = string_id_halo2_resolve(_halo2_string_id_current);
	request.set = string_id_halo2_resolve(_halo2_animation_idle);
	request.allow_idle = FALSE;
	request.crouched = FALSE;
	if (biped->unit.object.parent_index != NONE)
	{
		/* a rider follows its parent, kept awake: on a biped, the live or
		dead biped's set. (On a vehicle K asks for the airborne dialogue,
		checks a fatal descent and a forced exit from an overturned vehicle:
		with the vehicles' contacts and the unit's requests) */
		struct object_halo2_header const *parent = object_halo2_header_get(biped->unit.object.parent_index);

		if (parent && parent->type == _object_halo2_biped)
		{
			struct object_halo2 const *parent_object = object_halo2_get(biped->unit.object.parent_index);

			request.set = (parent_object->vitality_flags >> _object_halo2_body_depleted_bit) & 1 ?
				string_id_halo2_resolve(_halo2_animation_on_dead_biped) : string_id_halo2_resolve(_halo2_animation_on_live_biped);
		}
		/* K's tail for every biped with a component: unless it is a dead
		body at rest (whose unfinished animation and the camera offset come
		with them), the active time and the update after physics, asked of
		the root; then the animation channels */
		if (!(((biped->unit.object.vitality_flags >> _object_halo2_body_depleted_bit) & 1) &&
			((biped->unit.object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1)))
		{
			biped->unit.object.last_active_time = time ? time->game_time : 0;
			object_halo2_request_late_update(biped_index);
		}
		/* the unit's active requests before the channels (K
		unit_action_advance_active_requests) */
		unit_halo2_action_advance_active_requests(biped_index);
		return unit_animation_halo2_advance_channels(biped_index, &request) | TRUE;
	}
	body = physlib_halo2_object_main_body(biped_index);
	biped->unit.facing_goal.k = 0.0f;
	if (biped_halo2_normalize(&biped->unit.facing_goal) == 0.0f)
	{
		biped->unit.facing_goal.i = 1.0f;
		biped->unit.facing_goal.j = 0.0f;
		biped->unit.facing_goal.k = 0.0f;
	}
	if (BIPED_HALO2_MOVEMENT_INPUT_THRESHOLD * BIPED_HALO2_MOVEMENT_INPUT_THRESHOLD >
		biped->unit.throttle.i * biped->unit.throttle.i + biped->unit.throttle.j * biped->unit.throttle.j +
		biped->unit.throttle.k * biped->unit.throttle.k)
	{
		memset(&biped->unit.throttle, 0, sizeof(biped->unit.throttle));
	}
	/* the support this tick (K's contact search, from the last step) */
	if (body >= 0 && biped_halo2_find_support(biped_index, definition, &normal))
	{
		if ((biped->biped_flags >> _biped_halo2_airborne_bit) & 1)
		{
			biped->walker.landing_speed = -biped->unit.object.linear_velocity.k;
			biped->jump_ticks = BIPED_HALO2_MAX_COUNTER;
		}
		biped->biped_flags &= ~(1U << _biped_halo2_airborne_bit);
		biped->walker.normal = normal;
		biped->contact_normal = normal;
		biped->last_ground_position = biped->unit.object.position;
		biped->ground_probe_time = time ? time->game_time : 0;
	}
	else if (body >= 0)
	{
		biped->biped_flags |= 1U << _biped_halo2_airborne_bit;
		biped->walker.normal.i = 0.0f;
		biped->walker.normal.j = 0.0f;
		biped->walker.normal.k = 1.0f;
	}
	if ((biped->biped_flags >> _biped_halo2_airborne_bit) & 1)
	{
		if (biped->airborne_ticks < BIPED_HALO2_MAX_COUNTER)
			biped->airborne_ticks++;
	}
	else
	{
		biped->airborne_ticks = 0;
	}
	biped_halo2_update_facing(biped, definition);
	if (body < 0)
	{
		unit_animation_halo2_advance_channels(biped_index, &request);
		return TRUE;
	}
	biped_halo2_build_movement_input(biped_index, definition, body, &input);
	biped_halo2_compute_walking_velocity(biped, &input, &velocity);
	biped_halo2_choose_movement_animation(biped_index, definition, &input, &velocity, &request);
	linear[0] = velocity.i;
	linear[1] = velocity.j;
	linear[2] = velocity.k;
	halo2_physics_body_set_velocity(body, linear, angular);
	halo2_physics_body_wake(body);
	biped->unit.object.last_active_time = time ? time->game_time : 0;
	object_halo2_header_get(biped_index)->flags |= OBJECT_HALO2_HEADER_LATE_UPDATE;
	/* K: the crouched byte, then the unit's active requests (K
	unit_action_advance_active_requests), then the animation channels */
	request.crouched = (biped->unit.state_flags >> _unit_halo2_crouching_bit) & 1;
	unit_halo2_action_advance_active_requests(biped_index);
	unit_animation_halo2_advance_channels(biped_index, &request);
	return TRUE;
}

/* K biped_place_after_vehicle_exit (bipeds.cpp @retail 0xe0070): the
biped stood upright (its facing flattened, world up), marked airborne (K
biped_mark_airborne @retail 0xe57e0: the airborne delay's ticks given at
once, woken), then a clear spot near itself at twice its capsule's radius,
else near the vehicle's bounds at their radius; both searches may go
downward, and only the first pass needs a player's clear line from the
vehicle (the vehicle is the controlling parent: the first up the chain
that its parent's variant didn't make) */
void biped_halo2_place_after_vehicle_exit(
	long biped_index,
	long vehicle_index)
{
	struct biped_halo2 *biped = biped_halo2_get(biped_index);
	struct biped_definition_halo2 const *definition = biped_halo2_definition(biped);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long controlling_parent_index = vehicle_index;
	long attempt;
	boolean success = FALSE;

	while (controlling_parent_index != NONE &&
		((object_halo2_get(controlling_parent_index)->object_flags >> _object_halo2_variant_child_bit) & 1))
	{
		controlling_parent_index = object_halo2_get(controlling_parent_index)->parent_index;
	}
	if (controlling_parent_index != NONE && object_halo2_header_get(controlling_parent_index)->type == _object_halo2_vehicle)
		vehicle_index = controlling_parent_index;
	biped->unit.object.forward.k = 0.0f;
	if (normalize3d(&biped->unit.object.forward) == 0.0f)
	{
		biped->unit.object.forward.i = 1.0f;
		biped->unit.object.forward.j = 0.0f;
		biped->unit.object.forward.k = 0.0f;
	}
	biped->unit.object.up.i = 0.0f;
	biped->unit.object.up.j = 0.0f;
	biped->unit.object.up.k = 1.0f;
	/* K biped_mark_airborne (biped_airborne_and_motion.cpp) */
	biped->biped_flags |= 1U << _biped_halo2_airborne_bit;
	biped->airborne_ticks = (signed char)(long)floorf((time ? (real)time->ticks_per_second : 30.0f) *
		BIPED_HALO2_AIRBORNE_DELAY_SECONDS + 0.5f);
	object_halo2_set_physics_at_rest(biped_index, FALSE);
	for (attempt = vehicle_index == NONE; !success && attempt < BIPED_HALO2_EXIT_PLACEMENT_ATTEMPTS; attempt++)
	{
		long path_source_index = attempt == 0 ? vehicle_index : NONE;
		/* K biped_get_collision_capsule (@retail 0xdf5f0): only its radius is read */
		real radius = definition ? definition->biped.physics.radius : 0.0f;

		success = object_halo2_move_to_clear_spot(biped_index, path_source_index, NULL, NULL, 0.0f, radius * 2.0f, TRUE);
		if (!success)
		{
			struct object_halo2 const *vehicle = object_halo2_get(vehicle_index);
			real_point3d point = vehicle->bounds_center;

			success = object_halo2_move_to_clear_spot(biped_index, path_source_index, &point, NULL, 0.0f,
				vehicle->bounds_radius, TRUE);
		}
	}
}

/* K biped_is_airborne (biped_airborne.cpp): moving, flagged airborne for
K k_airborne_delay_seconds (0.18 s) of ticks, walking or fallen, and on no
parent */
boolean biped_halo2_is_airborne(
	long biped_index)
{
	struct biped_halo2 const *biped = biped_halo2_get(biped_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long delay_ticks = (long)floorf((time ? (real)time->ticks_per_second : 30.0f) * BIPED_HALO2_AIRBORNE_DELAY_SECONDS + 0.5f);

	return biped && !((biped->unit.object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1) &&
		((biped->biped_flags >> _biped_halo2_airborne_bit) & 1) && biped->airborne_ticks >= delay_ticks &&
		(biped->physics_mode == _biped_halo2_physics_walking || biped->physics_mode == _biped_halo2_physics_fallen) &&
		biped->unit.object.parent_index == NONE;
}

#endif
