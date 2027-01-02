/*
AI_LOOKING_HALO2.C

Where a Halo 2 actor points its weapon and where it looks (ai_halo2.h):
the behaviors' aim and gaze requests resolved to directions, the
character's limits on both, idle aims and glances chosen along clear rays
when nothing is asked, a more open way to face when the way ahead is
blocked, and the facing, aim and gaze the unit is given. The steering's
aim comes from here too.

What is ours until Kirk's pieces come, each marked in the code: the unit's
poses (cover, peek, perch) and its action blocking come with the unit
actions, so no pose is ever set and no animation blocks a new direction;
the aim at a point is the straight line from the aim origin (K's own
fallback when the barrel aim fails: the barrel aim comes with the firing
update), the aim origin is the actor's head (K's fallback without a
muzzle: the muzzle markers come with the weapons), the target's aim point
is its body marker (K's fallback without a target marker), and the
drivers' and riders' aim limits come with the vehicles.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/ai/actor_aim_and_gaze.cpp, K/src/ai/character_tag_accessors.cpp
(character_looking_settings_get) and K/src/base/math/random_numbers.cpp
(vector3d_apply_axis_rotation); each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_markers_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "units/units_halo2.h"
#include "units/bipeds_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/string_ids_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K actor_aim_and_gaze.cpp, actor_behavior.h */
	_ai_looking_halo2_aim_default = 0,
	_ai_looking_halo2_aim_idle = 1,
	_ai_looking_halo2_aim_requested = 2,
	_ai_looking_halo2_aim_while_moving = 3,
	_ai_looking_halo2_aim_to_fire = 4,
	_ai_looking_halo2_look_default = 0,
	_ai_looking_halo2_look_idle = 1,
	_ai_looking_halo2_look_requested = 2,
	AI_LOOKING_HALO2_DEFAULT_IDLE_SECONDS = 3,
	AI_LOOKING_HALO2_IDLE_DIRECTION_ATTEMPTS = 10,
	AI_LOOKING_HALO2_IDLE_CHOICE_BIT_MASK = 0x8000,
	AI_LOOKING_HALO2_PRECISE_FACING_FLAG = 8,
	AI_LOOKING_HALO2_LOOK_POINT_FLAG = 0x8000,
	/* K actor_datum.h */
	AI_LOOKING_HALO2_FIRE_OVERRIDE_PRIORITY = 1,
	AI_LOOKING_HALO2_DEFAULT_OVERRIDE_PRIORITY = 0,
	AI_LOOKING_HALO2_ALERT_HAZARD = 2,
	AI_LOOKING_HALO2_ALERT_FAST_NOTICE = 3,
	_ai_looking_halo2_hazard_none = 0,
	/* K e_prop_threat_level */
	_ai_looking_halo2_threat_remembered = 4,
	/* K e_actor_steering_mode */
	_ai_looking_halo2_skip_steering = 1,
	/* K e_yaw_limit */
	_ai_looking_halo2_yaw_negative = 0,
	_ai_looking_halo2_yaw_positive = 1,
	AI_LOOKING_HALO2_OPEN_DIRECTION_COUNT = 8,
};

#define AI_LOOKING_HALO2_EXTENDED_IDLE_TIME_SCALE 1.5f
#define AI_LOOKING_HALO2_IDLE_RAY_SCALE 3.0f
#define AI_LOOKING_HALO2_NEXT_LEG_DISTANCE 1.0f
#define AI_LOOKING_HALO2_LOOK_LIMIT_TOLERANCE 0.01
#define AI_LOOKING_HALO2_IDLE_PITCH_LIMIT 0.17453292f
#define AI_LOOKING_HALO2_IDLE_YAW_RANGE 0.17453292f
#define AI_LOOKING_HALO2_IDLE_PITCH_RANGE 0.08726646f
#define AI_LOOKING_HALO2_VEHICLE_STEERING_ANGLE_SCALE 0.6f
#define AI_LOOKING_HALO2_BLOCKED_AHEAD_DISTANCE 1.25f
#define AI_LOOKING_HALO2_OPEN_DIRECTION_DISTANCE 5.0f
#define AI_LOOKING_HALO2_INVERSE_OPEN_DIRECTION_DISTANCE 0.2f
#define AI_LOOKING_HALO2_MINIMUM_FACING_WEIGHT 0.6f
#define AI_LOOKING_HALO2_OPEN_DIRECTION_DOT_LIMIT 0.7f
#define AI_LOOKING_HALO2_UNIT_EIGHTH_TURN 0.78539819f
#define AI_LOOKING_HALO2_MINIMUM_LENGTH 0.0001f
#define AI_LOOKING_HALO2_RANDOM_SCALE (1.0f / 65535.0f)

/* the direction fields of the actor, read from their type fields as K's
ACTOR_DIRECTION does */
#define AI_LOOKING_HALO2_DIRECTION(actor, field) ((struct ai_direction_halo2 *)&(actor)->field##_direction_type)

/* ---------- private code: small math */

static real ai_looking_halo2_dot(real_vector3d const *a, real_vector3d const *b)
{
	return a->i * b->i + a->j * b->j + a->k * b->k;
}

/* K vector3f_normalize_get_length: the length, zero (and the vector kept)
when too short */
static real ai_looking_halo2_normalize(real_vector3d *vector)
{
	real length = (real)sqrt(ai_looking_halo2_dot(vector, vector));

	if (fabs(length) < AI_LOOKING_HALO2_MINIMUM_LENGTH)
		return 0.0f;
	vector->i *= 1.0f / length;
	vector->j *= 1.0f / length;
	vector->k *= 1.0f / length;
	return length;
}

/* K normalize2d */
static real ai_looking_halo2_normalize2d(real *x, real *y)
{
	real length = (real)sqrt(*x * *x + *y * *y);

	if (fabs(length) < AI_LOOKING_HALO2_MINIMUM_LENGTH)
		return 0.0f;
	*x *= 1.0f / length;
	*y *= 1.0f / length;
	return length;
}

static void ai_looking_halo2_vector_between(real_point3d const *from, real_point3d const *to, real_vector3d *out)
{
	out->i = to->x - from->x;
	out->j = to->y - from->y;
	out->k = to->z - from->z;
}

/* K vector2f_signed_angle_between: the planar angle from one direction to
the other, positive counterclockwise */
static real ai_looking_halo2_signed_angle(real_vector3d const *from, real_vector3d const *to)
{
	real cosine = from->i * to->i + from->j * to->j;
	real angle;

	cosine = cosine < -1.0f ? -1.0f : cosine > 1.0f ? 1.0f : cosine;
	angle = (real)acos(cosine);
	if (from->i * to->j - from->j * to->i < 0.0f)
		angle = 0.0f - angle;
	return angle;
}

/* K arccosine_clamped */
static real ai_looking_halo2_arccosine(real cosine)
{
	return (real)acos(cosine < -1.0f ? -1.0f : cosine > 1.0f ? 1.0f : cosine);
}

/* K vector3d_apply_axis_rotation (random_numbers.cpp), the sum in its order */
static void ai_looking_halo2_rotate(real_vector3d *direction, real_vector3d const *axis, real sine, real cosine)
{
	real dot = direction->i * axis->i + direction->j * axis->j + direction->k * axis->k;
	real projection = dot * (1.0f - cosine);
	real cross_i = direction->j * axis->k - direction->k * axis->j;
	real cross_j = direction->k * axis->i - direction->i * axis->k;
	real cross_k = direction->i * axis->j - direction->j * axis->i;

	direction->i = direction->i * cosine + projection * axis->i - cross_i * sine;
	direction->j = direction->j * cosine + projection * axis->j - cross_j * sine;
	direction->k = direction->k * cosine + projection * axis->k - cross_k * sine;
}

/* K random_real_between on the deterministic seed */
static real ai_looking_halo2_random_between(real lower, real upper)
{
	real fraction = (real)main_halo2_random(main_halo2_deterministic_seed()) * AI_LOOKING_HALO2_RANDOM_SCALE;

	return lower + (upper - lower) * fraction;
}

static short ai_looking_halo2_ticks_per_second(void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	return time && time->ticks_per_second > 0 ? time->ticks_per_second : 30;
}

/* ---------- private code: the settings and the unit */

/* K character_looking_settings_get (character_tag_accessors.cpp @retail
0x1e5160): the character's or its parents' */
static struct character_looking_halo2 *ai_looking_halo2_settings(struct actor_halo2 const *actor)
{
	return character_halo2_block(actor->character_index, offsetof(struct character_definition_halo2, looking_settings),
		sizeof(struct character_looking_halo2), 0);
}

static boolean ai_looking_halo2_object_is_unit(long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	return header && (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK);
}

/* K unit_locate_head (unit_object_type.cpp @retail 0xcaf60) */
static void ai_looking_halo2_unit_head(long unit_index, real_point3d *position)
{
	struct object_marker_halo2 marker;

	object_halo2_find_markers(unit_index, string_id_halo2_resolve(_halo2_marker_head), &marker, 1);
	*position = marker.matrix.position;
}

/* K ai_object_get_position (ai.cpp @retail 0x1caa40): a unit's body marker,
else (ours until the physics bodies' centers of mass) the object's bounds
center */
static void ai_looking_halo2_object_position(long object_index, real_point3d *position)
{
	struct object_halo2 const *object = object_halo2_get(object_index);

	if (ai_looking_halo2_object_is_unit(object_index))
	{
		struct object_marker_halo2 marker;

		object_halo2_find_markers(object_index, string_id_halo2_resolve(_halo2_marker_unit_body), &marker, 1);
		*position = marker.matrix.position;
	}
	else if (object)
		*position = object->bounds_center;
}

/* the player-controlled unit's viewpoint (K's test object_type in the unit
mask and controlling_player) */
static boolean ai_looking_halo2_is_player_unit(long object_index)
{
	struct unit_halo2 const *unit = ai_looking_halo2_object_is_unit(object_index) ? unit_halo2_get(object_index) : NULL;

	return unit && unit->controlling_player != NONE;
}

/* (ours until the unit's action blocking, K unit_animation_blocks_new_action
@retail 0x110ab0) no animation blocks a new action */
static boolean ai_looking_halo2_animation_blocks_new_action(long unit_index)
{
	(void)unit_index;
	return FALSE;
}

/* ---------- private code: the idle directions */

/* K actor_reset_idle_directions (@retail 0x297560) */
static void ai_looking_halo2_reset_idle_directions(struct actor_halo2 *actor)
{
	long ticks = lrintf((real)ai_looking_halo2_ticks_per_second());
	struct ai_direction_halo2 *aiming = AI_LOOKING_HALO2_DIRECTION(actor, idle_aiming);
	struct ai_direction_halo2 *looking = AI_LOOKING_HALO2_DIRECTION(actor, idle_looking);

	actor->idle_aiming_timer = (short)ticks;
	actor->idle_looking_timer = (short)ticks;
	aiming->type = _actor_halo2_direction_vector;
	aiming->target.vector = actor->forward;
	looking->type = _actor_halo2_direction_vector;
	looking->target.vector = actor->forward;
}

/* K actor_count_down_idle_look (@retail 0x297600) */
static void ai_looking_halo2_count_down_idle_look(struct actor_halo2 *actor)
{
	real aim_ticks = (real)(actor->idle_aiming_timer - 1);
	real look_ticks = (real)(actor->idle_looking_timer - 1);

	actor->idle_aiming_timer = (long)(aim_ticks > 0.0f ? aim_ticks : 0.0f);
	actor->idle_looking_timer = (long)(look_ticks > 0.0f ? look_ticks : 0.0f);
}

/* K actor_direction_is_within_cone (@retail 0x296d60) */
static boolean ai_looking_halo2_is_within_cone(real cosine, real_vector3d const *reference, real_vector3d const *aim,
	boolean three_dimensional)
{
	real aim_x = aim->i, aim_y = aim->j, reference_x = reference->i, reference_y = reference->j;

	if (three_dimensional)
		return reference->k * aim->k + reference->j * aim->j + reference->i * aim->i > cosine;
	if (ai_looking_halo2_normalize2d(&aim_x, &aim_y) > 0.0f && ai_looking_halo2_normalize2d(&reference_x, &reference_y) > 0.0f)
		return reference_x * aim_x + reference_y * aim_y > cosine;
	return FALSE;
}

/* K actor_get_look_limits (@retail 0x2973f0). (The drivers' and riders'
aim limits come with the vehicles) */
static boolean ai_looking_halo2_get_look_limits(struct actor_halo2 const *actor, real *looking_cosine, real *aiming_cosine,
	real *negative_yaw_cosine, real *positive_yaw_cosine)
{
	struct character_looking_halo2 *properties = ai_looking_halo2_settings(actor);

	if (!properties)
		return FALSE;
	*aiming_cosine = properties->aiming_cosine;
	*looking_cosine = properties->looking_cosine;
	if (actor->activity_mode == _actor_halo2_activity_alert)
	{
		*negative_yaw_cosine = (real)cos(properties->alert_yaw_limits[_ai_looking_halo2_yaw_negative]);
		*positive_yaw_cosine = (real)cos(properties->alert_yaw_limits[_ai_looking_halo2_yaw_positive]);
	}
	else
	{
		*negative_yaw_cosine = (real)cos(properties->idle_yaw_limits[_ai_looking_halo2_yaw_negative]);
		*positive_yaw_cosine = (real)cos(properties->idle_yaw_limits[_ai_looking_halo2_yaw_positive]);
	}
	return TRUE;
}

/* K actor_choose_idle_look_duration (@retail 0x297c10) */
static long ai_looking_halo2_choose_idle_look_duration(struct actor_halo2 const *actor, boolean use_aiming_time,
	boolean extended)
{
	struct character_looking_halo2 *properties = ai_looking_halo2_settings(actor);
	struct real_bounds_halo2 const *bounds;
	real lower, upper, fraction;

	if (!properties)
		return ai_looking_halo2_ticks_per_second() * AI_LOOKING_HALO2_DEFAULT_IDLE_SECONDS;
	if (actor->alert_state >= AI_LOOKING_HALO2_ALERT_HAZARD)
		bounds = use_aiming_time ? &properties->alert_idle_aiming_time : &properties->alert_idle_looking_time;
	else
		bounds = use_aiming_time ? &properties->idle_aiming_time : &properties->idle_looking_time;
	lower = bounds->lower;
	upper = bounds->upper;
	if (extended)
	{
		lower *= AI_LOOKING_HALO2_EXTENDED_IDLE_TIME_SCALE;
		upper *= AI_LOOKING_HALO2_EXTENDED_IDLE_TIME_SCALE;
	}
	fraction = (real)main_halo2_random(main_halo2_deterministic_seed()) * AI_LOOKING_HALO2_RANDOM_SCALE;
	return lrintf((lower + (upper - lower) * fraction) * (real)ai_looking_halo2_ticks_per_second());
}

/* K actor_can_choose_idle_direction (@retail 0x2982f0) */
static boolean ai_looking_halo2_can_choose_idle_direction(struct actor_halo2 const *actor)
{
	struct object_halo2_header const *header = object_halo2_header_get(actor->unit_index);

	if (actor->is_airborne)
		return FALSE;
	if (header && header->type == _object_halo2_biped)
	{
		struct biped_halo2 const *biped = biped_halo2_get(actor->unit_index);

		if (biped && biped->physics_mode == _biped_halo2_physics_vertical_animation)
			return FALSE;
	}
	if (actor->activity_mode >= _actor_halo2_activity_alert && actor->moving_flag)
		return FALSE;
	return !ai_looking_halo2_animation_blocks_new_action(actor->unit_index);
}

/* K actor_sample_clear_direction (@retail 0x296e60): up to ten random
directions in the bounds, each ray three times the rotated forward; the
first clear one wins, else the farthest reaching */
static boolean ai_looking_halo2_sample_clear_direction(real_point3d const *origin, real_vector3d const *forward,
	boolean test_collision, real yaw_lower, real yaw_upper, real pitch_lower, real pitch_upper, real_vector3d *direction)
{
	real_vector3d best_direction = { 1.0f, 0.0f, 0.0f };
	real_vector3d pitch_axis, up = { 0.0f, 0.0f, 1.0f };
	real best_fraction = 0.0f;
	boolean clear = TRUE;
	short attempt;

	pitch_axis.i = -forward->j;
	pitch_axis.j = forward->i;
	pitch_axis.k = 0.0f;
	if (ai_looking_halo2_normalize(&pitch_axis) == 0.0f)
	{
		pitch_axis.i = 0.0f;
		pitch_axis.j = 1.0f;
		pitch_axis.k = 0.0f;
	}
	for (attempt = 0; attempt < AI_LOOKING_HALO2_IDLE_DIRECTION_ATTEMPTS; attempt++)
	{
		real yaw = ai_looking_halo2_random_between(yaw_lower, yaw_upper);
		real pitch = ai_looking_halo2_random_between(pitch_lower, pitch_upper);
		real_vector3d candidate = *forward;

		clear = TRUE;
		ai_looking_halo2_rotate(&candidate, &pitch_axis, (real)sin(pitch), (real)cos(pitch));
		ai_looking_halo2_rotate(&candidate, &up, (real)sin(yaw), (real)cos(yaw));
		if (test_collision)
		{
			struct collision_halo2_result result;
			real_vector3d ray;

			memset(&result, 0, sizeof(result));
			result.material_type = NONE;
			ray.i = candidate.i * AI_LOOKING_HALO2_IDLE_RAY_SCALE;
			ray.j = candidate.j * AI_LOOKING_HALO2_IDLE_RAY_SCALE;
			ray.k = candidate.k * AI_LOOKING_HALO2_IDLE_RAY_SCALE;
			clear = !collision_halo2_trace_line(COLLISION_HALO2_LEVEL_FLAG | COLLISION_HALO2_ENTERING_SOLID_FLAG |
				COLLISION_HALO2_ANY_HIT_FLAG, origin, &ray, NONE, &result);
			if (clear)
			{
				ai_looking_halo2_normalize(&candidate);
				*direction = candidate;
				return TRUE;
			}
			if (result.t > best_fraction)
			{
				best_fraction = result.t;
				best_direction = candidate;
			}
		}
	}
	if (!clear && best_fraction > 0.0f)
	{
		ai_looking_halo2_normalize(&best_direction);
		*direction = best_direction;
		return TRUE;
	}
	return FALSE;
}

/* K actor_choose_idle_direction (@retail 0x297660) */
static boolean ai_looking_halo2_choose_idle_direction(long actor_index, struct actor_halo2 *actor,
	boolean use_aiming_direction, boolean use_character_bounds, struct ai_direction_halo2 *specification)
{
	struct character_looking_halo2 *properties = ai_looking_halo2_settings(actor);
	real yaw_lower = 0.0f, yaw_upper = 0.0f, pitch_lower = 0.0f, pitch_upper = 0.0f;
	real scale = 1.0f;
	boolean result = FALSE;

	if (properties)
	{
		real_vector3d base;

		if (actor->steering_mode > _ai_looking_halo2_skip_steering)
			scale = AI_LOOKING_HALO2_VEHICLE_STEERING_ANGLE_SCALE;
		if (use_character_bounds)
		{
			real yaw = properties->aiming_yaw * scale;
			real pitch = properties->aiming_pitch * scale;
			real minimum = 0.0f - AI_LOOKING_HALO2_IDLE_PITCH_LIMIT;
			real lower = 0.0f - pitch;

			base = actor->forward;
			base.k = 0.0f;
			if (ai_looking_halo2_normalize(&base) == 0.0f)
			{
				base.i = 1.0f;
				base.j = 0.0f;
				base.k = 0.0f;
			}
			yaw_upper = yaw;
			yaw_lower = 0.0f - yaw;
			pitch_lower = minimum > lower ? minimum : lower;
			pitch_upper = AI_LOOKING_HALO2_IDLE_PITCH_LIMIT > pitch ? pitch : AI_LOOKING_HALO2_IDLE_PITCH_LIMIT;
		}
		else
		{
			real_vector3d horizontal;

			if (use_aiming_direction)
				base = actor->aiming_direction;
			else if (!ai_looking_halo2_resolve_direction(actor_index, AI_LOOKING_HALO2_DIRECTION(actor, idle_aiming), FALSE,
				&base, NULL, NULL))
				base = actor->forward;
			horizontal = base;
			horizontal.k = 0.0f;
			if (ai_looking_halo2_normalize(&horizontal) != 0.0f)
			{
				real_vector3d aiming_horizontal = actor->aiming_direction;

				aiming_horizontal.k = 0.0f;
				if (ai_looking_halo2_normalize(&aiming_horizontal) != 0.0f)
				{
					/* a glance uses only the negative limit, for both sides */
					real const *yaw_limits = actor->activity_mode == _actor_halo2_activity_alert ? properties->alert_yaw_limits :
						properties->idle_yaw_limits;

					if (use_aiming_direction)
					{
						yaw_lower = 0.0f - yaw_limits[_ai_looking_halo2_yaw_negative];
						yaw_upper = yaw_limits[_ai_looking_halo2_yaw_positive];
						pitch_lower = -AI_LOOKING_HALO2_IDLE_PITCH_LIMIT;
						pitch_upper = AI_LOOKING_HALO2_IDLE_PITCH_LIMIT;
					}
					else
					{
						real yaw = ai_looking_halo2_signed_angle(&aiming_horizontal, &horizontal);
						real pitch = ai_looking_halo2_arccosine(ai_looking_halo2_dot(&horizontal, &base));
						real yaw_minimum, yaw_maximum, pitch_minimum, pitch_maximum;
						real yaw_limit, negative_yaw_limit, pitch_lower_limit, pitch_upper_limit;

						if (base.k < 0.0f)
							pitch = 0.0f - pitch;
						yaw_minimum = yaw - AI_LOOKING_HALO2_IDLE_YAW_RANGE;
						yaw_maximum = yaw + AI_LOOKING_HALO2_IDLE_YAW_RANGE;
						pitch_minimum = pitch - AI_LOOKING_HALO2_IDLE_PITCH_RANGE;
						pitch_maximum = pitch + AI_LOOKING_HALO2_IDLE_PITCH_RANGE;
						yaw_limit = yaw_limits[_ai_looking_halo2_yaw_negative] * scale;
						negative_yaw_limit = 0.0f - yaw_limit;
						if (!(yaw_minimum > negative_yaw_limit))
							yaw_minimum = negative_yaw_limit;
						if (yaw_maximum > yaw_limit)
							yaw_maximum = yaw_limit;
						pitch_lower_limit = scale * -AI_LOOKING_HALO2_IDLE_PITCH_LIMIT;
						if (!(pitch_minimum > pitch_lower_limit))
							pitch_minimum = pitch_lower_limit;
						pitch_upper_limit = scale * AI_LOOKING_HALO2_IDLE_PITCH_LIMIT;
						if (pitch_maximum > pitch_upper_limit)
							pitch_maximum = pitch_upper_limit;
						yaw_lower = yaw_minimum - yaw;
						yaw_upper = yaw_maximum - yaw;
						pitch_lower = pitch_minimum - pitch;
						pitch_upper = pitch_maximum - pitch;
					}
				}
			}
		}
		specification->type = _actor_halo2_direction_vector;
		result = ai_looking_halo2_sample_clear_direction(&actor->head_position, &base, TRUE, yaw_lower, yaw_upper,
			pitch_lower, pitch_upper, &specification->target.vector);
	}
	if (!result)
	{
		specification->type = _actor_halo2_direction_vector;
		specification->target.vector = actor->forward;
	}
	return result;
}

/* K actor_find_open_direction (@retail 0x297d30): when the way ahead is
blocked within 1.25, the best of eight turns out to 5 units by clear
distance and alignment, if it turns far enough */
static boolean ai_looking_halo2_find_open_direction(long actor_index, struct actor_halo2 *actor,
	struct ai_direction_halo2 *specification)
{
	real_vector3d forward, up = { 0.0f, 0.0f, 1.0f };
	real distance;

	if (actor->vehicle_index != NONE || actor->flying || actor->is_airborne)
		return FALSE;
	ai_path_halo2_update_actor_location(actor_index);
	if (actor->path_location_sector_index == NONE)
		return FALSE;
	forward = actor->forward;
	forward.k = 0.0f;
	if (!(ai_looking_halo2_normalize(&forward) > 0.0f))
		return FALSE;
	ai_path_halo2_node_vector(actor->path_location_point.binding_index, &forward, FALSE, &forward);
	if (ai_path_halo2_trace_along_sectors(actor->path_location_sector_index, &actor->path_location_point.point, &forward,
		AI_LOOKING_HALO2_BLOCKED_AHEAD_DISTANCE, &distance))
	{
		real_vector3d directions[AI_LOOKING_HALO2_OPEN_DIRECTION_COUNT];
		short best_index = NONE, turn;
		real best_score = 0.0f;

		for (turn = 0; turn < AI_LOOKING_HALO2_OPEN_DIRECTION_COUNT; turn++)
		{
			real fraction = 1.0f, score;
			real angle = (real)turn * AI_LOOKING_HALO2_UNIT_EIGHTH_TURN;

			directions[turn] = actor->forward;
			ai_looking_halo2_rotate(&directions[turn], &up, (real)sin(angle), (real)cos(angle));
			if (ai_path_halo2_trace_along_sectors(actor->path_location_sector_index, &actor->path_location_point.point,
				&directions[turn], AI_LOOKING_HALO2_OPEN_DIRECTION_DISTANCE, &distance))
				fraction = distance * AI_LOOKING_HALO2_INVERSE_OPEN_DIRECTION_DISTANCE;
			score = ai_looking_halo2_dot(&directions[turn], &forward);
			score = (AI_LOOKING_HALO2_MINIMUM_FACING_WEIGHT > score ? AI_LOOKING_HALO2_MINIMUM_FACING_WEIGHT : score) * fraction;
			if (score > best_score)
			{
				best_score = score;
				best_index = turn;
			}
		}
		if (best_index != NONE && AI_LOOKING_HALO2_OPEN_DIRECTION_DOT_LIMIT > ai_looking_halo2_dot(&directions[best_index], &forward))
		{
			ai_path_halo2_node_vector(actor->path_location_point.binding_index, &directions[best_index], TRUE,
				&directions[best_index]);
			specification->type = _actor_halo2_direction_vector;
			specification->target.vector = directions[best_index];
			return TRUE;
		}
	}
	return FALSE;
}

/* K actor_is_within_look_limits (@retail 0x297a50) */
static boolean ai_looking_halo2_is_within_look_limits(long actor_index, struct actor_halo2 const *actor, boolean aiming,
	struct ai_direction_halo2 const *specification)
{
	struct character_looking_halo2 *properties = ai_looking_halo2_settings(actor);
	real_vector3d direction;

	if (actor->can_turn_freely)
		return TRUE;
	if (properties && ai_looking_halo2_resolve_direction(actor_index, specification, aiming, &direction, NULL, NULL))
	{
		real_vector3d forward = actor->forward, horizontal = direction;

		forward.k = 0.0f;
		horizontal.k = 0.0f;
		if (ai_looking_halo2_normalize(&horizontal) != 0.0f && ai_looking_halo2_normalize(&forward) != 0.0f)
		{
			real pitch = ai_looking_halo2_arccosine(ai_looking_halo2_dot(&horizontal, &direction));
			real yaw = ai_looking_halo2_signed_angle(&forward, &horizontal);

			if (direction.k < 0.0f)
				pitch = 0.0f - pitch;
			if (aiming)
				return !(fabs(yaw) > properties->aiming_yaw + AI_LOOKING_HALO2_LOOK_LIMIT_TOLERANCE ||
					fabs(pitch) > properties->aiming_pitch + AI_LOOKING_HALO2_LOOK_LIMIT_TOLERANCE);
			return !(fabs(yaw) > properties->looking_yaw + AI_LOOKING_HALO2_LOOK_LIMIT_TOLERANCE ||
				fabs(pitch) > properties->looking_pitch + AI_LOOKING_HALO2_LOOK_LIMIT_TOLERANCE);
		}
	}
	return TRUE;
}

/* K actor_update_idle_direction (@retail 0x2980d0): always TRUE */
static boolean ai_looking_halo2_update_idle_direction(long actor_index, struct actor_halo2 *actor, boolean looking,
	boolean use_aiming_limits, real_vector3d *direction)
{
	struct ai_direction_halo2 *idle_aiming = AI_LOOKING_HALO2_DIRECTION(actor, idle_aiming);
	struct ai_direction_halo2 *idle_looking = AI_LOOKING_HALO2_DIRECTION(actor, idle_looking);
	boolean resolved;

	if (use_aiming_limits && actor->can_turn_freely && actor->can_update_path &&
		ai_looking_halo2_find_open_direction(actor_index, actor, idle_aiming))
	{
		actor->idle_aiming_timer = ai_looking_halo2_choose_idle_look_duration(actor, use_aiming_limits, TRUE);
		actor->idle_looking_timer = ai_looking_halo2_choose_idle_look_duration(actor, use_aiming_limits, FALSE);
		*idle_looking = *idle_aiming;
		actor->requires_precise_facing = TRUE;
	}
	else
	{
		if (actor->idle_aiming_timer == 0 || !ai_looking_halo2_is_within_look_limits(actor_index, actor, use_aiming_limits,
			idle_aiming))
		{
			if (use_aiming_limits &&
				(main_halo2_random(main_halo2_deterministic_seed()) & AI_LOOKING_HALO2_IDLE_CHOICE_BIT_MASK) > 0 &&
				actor->idle_looking_timer > ai_looking_halo2_ticks_per_second() &&
				ai_looking_halo2_is_within_look_limits(actor_index, actor, use_aiming_limits, idle_looking))
				*idle_aiming = *idle_looking;
			else
				ai_looking_halo2_choose_idle_direction(actor_index, actor, TRUE, use_aiming_limits, idle_aiming);
			actor->idle_aiming_timer = ai_looking_halo2_choose_idle_look_duration(actor, use_aiming_limits, TRUE);
			actor->idle_looking_timer = ai_looking_halo2_choose_idle_look_duration(actor, use_aiming_limits, FALSE);
			*idle_looking = *idle_aiming;
		}
		if (looking && (actor->idle_looking_timer == 0 ||
			!ai_looking_halo2_is_within_look_limits(actor_index, actor, use_aiming_limits, idle_looking)))
		{
			ai_looking_halo2_choose_idle_direction(actor_index, actor, FALSE, use_aiming_limits, idle_looking);
			actor->idle_looking_timer = ai_looking_halo2_choose_idle_look_duration(actor, use_aiming_limits, FALSE);
		}
	}
	resolved = ai_looking_halo2_resolve_direction(actor_index, looking ? idle_looking : idle_aiming, use_aiming_limits,
		direction, NULL, NULL);
	if (!resolved)
		*direction = actor->forward;
	return TRUE;
}

/* ---------- public code */

/* K actor_get_aim_origin (@retail 0x1fc710). (Ours until the weapons' muzzle
markers, K weapon_barrel_get_position @retail 0x101b80: the head, K's
fallback without a muzzle) */
void ai_looking_halo2_aim_origin(
	long actor_index,
	real_point3d *position)
{
	struct actor_halo2 const *actor = actor_halo2_get(actor_index);

	if (!actor)
		return;
	if (actor->weapon_holder_index != NONE)
		unit_halo2_eye_position(actor->unit_index, position);
	else
		*position = actor->head_position;
}

boolean ai_looking_halo2_is_aiming_at_target(
	long actor_index)
{
	struct actor_halo2 const *actor = actor_halo2_get(actor_index);
	struct ai_direction_halo2 const *aiming;

	if (!actor || !actor->aiming || actor->aiming_mode < _ai_looking_halo2_aim_requested)
		return FALSE;
	aiming = (struct ai_direction_halo2 const *)&actor->aiming_direction_type;
	return aiming->type == _actor_halo2_direction_target || (aiming->type == _actor_halo2_direction_prop &&
		aiming->target.index == actor->current_target_prop_ref_index);
}

boolean ai_looking_halo2_is_looking_at_target(
	long actor_index)
{
	struct actor_halo2 const *actor = actor_halo2_get(actor_index);
	struct ai_direction_halo2 const *looking;

	if (!actor)
		return FALSE;
	if (actor->looking_mode == _ai_looking_halo2_look_default)
		return actor->alert_state >= AI_LOOKING_HALO2_ALERT_FAST_NOTICE && ai_looking_halo2_is_aiming_at_target(actor_index);
	if (actor->looking_mode != _ai_looking_halo2_look_requested)
		return FALSE;
	looking = (struct ai_direction_halo2 const *)&actor->looking_direction_type;
	return looking->type == _actor_halo2_direction_target || (looking->type == _actor_halo2_direction_prop &&
		looking->target.index == actor->current_target_prop_ref_index);
}

boolean ai_looking_halo2_resolve_direction(
	long actor_index,
	struct ai_direction_halo2 const *specification,
	boolean aiming,
	real_vector3d *direction,
	boolean *has_target_point,
	real_point3d *aim_position)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	boolean targets_point = FALSE;
	real_point3d point = { 0.0f, 0.0f, 0.0f };

	if (!actor)
		return FALSE;
	switch (specification->type)
	{
	case _actor_halo2_direction_path:
		if (!actor->moving_flag)
			return FALSE;
		*direction = actor->path_direction;
		/* at alert, on a path and on foot, the next leg when the move is short */
		if (ai_movement_halo2_is_following_path(actor_index) && actor->vehicle_index == NONE &&
			actor->activity_mode == _actor_halo2_activity_alert && actor->path_index < actor->path_count - 1 &&
			(real)sqrt(ai_looking_halo2_dot(&actor->path_direction, &actor->path_direction)) < AI_LOOKING_HALO2_NEXT_LEG_DISTANCE)
			ai_path_halo2_points_vector(&actor->path[actor->path_index].point, &actor->path[actor->path_index + 1].point,
				direction);
		return ai_looking_halo2_normalize(direction) > 0.0f;
	case _actor_halo2_direction_target:
	case _actor_halo2_direction_prop:
	{
		boolean is_target = specification->type == _actor_halo2_direction_target;
		long prop_ref_index = is_target ? actor->current_target_prop_ref_index : specification->target.index;
		struct ai_prop_reference_halo2 *reference = prop_ref_index != NONE ? ai_prop_reference_halo2_get(prop_ref_index) : NULL;
		struct ai_observation_halo2 *state;

		if (!reference)
			return FALSE;
		state = ai_actors_halo2_observe(prop_ref_index);
		if (!state)
			return FALSE;
		targets_point = TRUE;
		if (reference->state >= _prop_halo2_perceived && reference->state <= _prop_halo2_just_lost)
		{
			long object_index = reference->object_index;

			if (is_target)
			{
				/* (ours until the target markers, K actor_select_target_marker
				@retail 0x1ffe00) the aim at the recorded torso, K's fallback */
				if (aiming)
					point = state->torso_marker_point;
				else if (ai_looking_halo2_is_player_unit(object_index))
					unit_halo2_eye_position(object_index, &point);
				else
					point = state->sight_point;
			}
			else if (ai_looking_halo2_object_is_unit(object_index) && !aiming)
			{
				if (ai_looking_halo2_is_player_unit(object_index))
					unit_halo2_eye_position(object_index, &point);
				else
					ai_looking_halo2_unit_head(object_index, &point);
			}
			else
				ai_looking_halo2_object_position(object_index, &point);
		}
		else if ((is_target || reference->state >= _prop_halo2_perceived) && state->sample_ticks != NONE)
		{
			ai_path_halo2_world_position(&state->path_position, &point);
			if (!aiming)
				ai_firing_positions_halo2_actor_predict_aim_origin(reference->object_index, 1, &point, &point);
		}
		else
			return FALSE;
		break;
	}
	case _actor_halo2_direction_point:
		point = specification->target.point;
		targets_point = TRUE;
		break;
	case _actor_halo2_direction_vector:
		*direction = specification->target.vector;
		return ai_looking_halo2_normalize(direction) > 0.0f;
	case _actor_halo2_direction_hazard:
	{
		/* K s_actor_view::hazard_type at 0x358, hazard_position at 0x370 */
		short hazard_type;

		memcpy(&hazard_type, actor->hazard_bytes, sizeof(hazard_type));
		if (hazard_type <= _ai_looking_halo2_hazard_none)
			return FALSE;
		memcpy(&point, actor->hazard_bytes + (0x370 - 0x358), sizeof(point));
		targets_point = TRUE;
		break;
	}
	case _actor_halo2_direction_object:
	{
		long object_index = specification->target.index;

		if (object_index == actor->unit_index || !object_halo2_get(object_index))
			return FALSE;
		if (ai_looking_halo2_object_is_unit(object_index) && !aiming)
		{
			if (ai_looking_halo2_is_player_unit(object_index))
				unit_halo2_eye_position(object_index, &point);
			else
				ai_looking_halo2_unit_head(object_index, &point);
		}
		else
			ai_looking_halo2_object_position(object_index, &point);
		targets_point = TRUE;
		break;
	}
	default:
		return FALSE;
	}
	/* the aim at a point: (ours until the barrel aim, K
	actor_aim_weapon_barrel @retail 0x1ffbd0) the straight line from the aim
	origin, K's fallback when the barrel aim fails */
	if (aiming && actor->unit_index != NONE && unit_halo2_current_weapon(actor->unit_index) != NONE)
	{
		real_point3d origin;

		ai_looking_halo2_aim_origin(actor_index, &origin);
		ai_looking_halo2_vector_between(&origin, &point, direction);
		if (!(ai_looking_halo2_normalize(direction) > 0.0f))
			return FALSE;
	}
	else
	{
		/* gaze and unarmed aim start at the head */
		ai_looking_halo2_vector_between(&actor->head_position, &point, direction);
		if (!(ai_looking_halo2_normalize(direction) > 0.0f))
			return FALSE;
	}
	if (targets_point && has_target_point && aim_position)
	{
		*has_target_point = TRUE;
		*aim_position = point;
	}
	return TRUE;
}

void ai_looking_halo2_update_movement_aim(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	if (!actor)
		return;
	if (actor->aiming_direction_type == _actor_halo2_direction_path && !actor->has_valid_path)
	{
		actor->aiming_mode = _ai_looking_halo2_aim_default;
		return;
	}
	actor->movement_aiming_valid = actor->aiming_mode >= _ai_looking_halo2_aim_while_moving &&
		ai_looking_halo2_resolve_direction(actor_index, AI_LOOKING_HALO2_DIRECTION(actor, aiming), TRUE,
			&actor->movement_aiming_direction, NULL, NULL);
}

/* K actor_update_looking. (The cover, peek and perch poses come with the
unit actions: no unit is in one, so their branches never run) */
void ai_looking_halo2_update(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	boolean using_idle_direction = FALSE, has_target_point = FALSE;
	real looking_cosine, aiming_cosine, yaw_limit_cosines[2];
	real_point3d look_point;

	if (!actor)
		return;
	ai_looking_halo2_count_down_idle_look(actor);
	actor->aiming_direction = actor->forward;
	actor->looking_direction = actor->forward;
	if (ai_looking_halo2_get_look_limits(actor, &looking_cosine, &aiming_cosine, &yaw_limit_cosines[0],
		&yaw_limit_cosines[1]))
	{
		real_vector3d direction, looking;
		boolean has_aim_direction = FALSE, ignore_aim_cone = FALSE, has_look_direction = FALSE;

		/* K actor_is_firing_at_target (actor_firing_patterns.cpp @retail
		0x1fdd90): a target and a burst, unless the firing direction is
		ignored (K s_actor_view::ignores_firing_direction, 0x48a) */
		if (actor->target_type > _actor_halo2_target_none && actor->firing_state == _actor_halo2_firing_burst &&
			!actor->firing_override_flags[1])
		{
			direction = actor->combat_direction;
			has_aim_direction = ai_looking_halo2_normalize(&direction) > 0.0f;
		}
		else if (actor->activity_mode < _actor_halo2_activity_alert && actor->override_ticks > 0 &&
			(actor->aiming_mode < _ai_looking_halo2_aim_to_fire || actor->override_priority >= AI_LOOKING_HALO2_FIRE_OVERRIDE_PRIORITY))
		{
			if (ai_looking_halo2_resolve_direction(actor_index, AI_LOOKING_HALO2_DIRECTION(actor, override), TRUE, &direction,
				NULL, NULL))
			{
				has_aim_direction = TRUE;
				ignore_aim_cone = TRUE;
			}
		}
		else
		{
			switch (actor->aiming_mode)
			{
			case _ai_looking_halo2_aim_default:
				/* during alert movement default aim follows the movement */
				if (actor->activity_mode >= _actor_halo2_activity_alert && actor->moving_flag)
				{
					struct ai_direction_halo2 movement;

					memset(&movement, 0, sizeof(movement));
					movement.type = _actor_halo2_direction_path;
					if (ai_looking_halo2_resolve_direction(actor_index, &movement, TRUE, &direction, NULL, NULL))
					{
						has_aim_direction = TRUE;
						ignore_aim_cone = TRUE;
					}
				}
				/* fall through */
			case _ai_looking_halo2_aim_idle:
				if (ai_looking_halo2_can_choose_idle_direction(actor) &&
					ai_looking_halo2_update_idle_direction(actor_index, actor, FALSE, TRUE, &direction))
				{
					has_aim_direction = TRUE;
					using_idle_direction = TRUE;
				}
				break;
			case _ai_looking_halo2_aim_requested:
			case _ai_looking_halo2_aim_while_moving:
			case _ai_looking_halo2_aim_to_fire:
				if (ai_looking_halo2_resolve_direction(actor_index, AI_LOOKING_HALO2_DIRECTION(actor, aiming), TRUE, &direction,
					NULL, NULL))
					has_aim_direction = TRUE;
				break;
			}
		}
		if (has_aim_direction && (actor->can_turn_freely || ignore_aim_cone ||
			ai_looking_halo2_is_within_cone(aiming_cosine, &actor->forward, &direction, actor->flying)))
		{
			actor->aiming_direction = direction;
			actor->aiming = TRUE;
		}
		else
		{
			actor->aiming_direction = actor->reference_facing;
			actor->aiming = FALSE;
		}
		/* gaze can follow an override even during alert activity */
		if (actor->override_ticks > 0 &&
			(actor->aiming_mode < _ai_looking_halo2_aim_to_fire || actor->override_priority >= AI_LOOKING_HALO2_FIRE_OVERRIDE_PRIORITY))
		{
			if (ai_looking_halo2_resolve_direction(actor_index, AI_LOOKING_HALO2_DIRECTION(actor, override), FALSE, &direction,
				&has_target_point, &look_point))
			{
				looking = direction;
				has_look_direction = TRUE;
			}
		}
		else
		{
			switch (actor->looking_mode)
			{
			case _ai_looking_halo2_look_default:
			case _ai_looking_halo2_look_idle:
				if (actor->aiming_mode >= _ai_looking_halo2_aim_to_fire ||
					actor->threat_level >= _ai_looking_halo2_threat_remembered ||
					(actor->activity_mode >= _actor_halo2_activity_alert && actor->moving_flag) ||
					!ai_looking_halo2_can_choose_idle_direction(actor) ||
					(using_idle_direction && actor->alert_state >= AI_LOOKING_HALO2_ALERT_FAST_NOTICE))
				{
					looking = actor->aiming_direction;
					has_look_direction = TRUE;
				}
				else if (ai_looking_halo2_update_idle_direction(actor_index, actor, TRUE, FALSE, &direction))
				{
					looking = direction;
					has_look_direction = TRUE;
					using_idle_direction = TRUE;
				}
				break;
			case _ai_looking_halo2_look_requested:
				if (ai_looking_halo2_resolve_direction(actor_index, AI_LOOKING_HALO2_DIRECTION(actor, looking), FALSE, &direction,
					&has_target_point, &look_point))
				{
					looking = direction;
					has_look_direction = TRUE;
				}
				break;
			}
		}
		actor->looking_direction = has_look_direction ? looking : actor->forward;
		if (!using_idle_direction)
			ai_looking_halo2_reset_idle_directions(actor);
		if (actor->can_turn_freely)
		{
			actor->reference_facing = actor->aiming_direction;
			actor->can_turn_freely = FALSE;
		}
	}
	/* non-flying actors level the reference */
	if (!actor->flying)
	{
		actor->reference_facing.k = 0.0f;
		if (ai_looking_halo2_normalize(&actor->reference_facing) == 0.0f)
			actor->reference_facing = actor->forward;
	}
	if (actor->override_ticks > 0 && --actor->override_ticks <= 0)
		actor->override_priority = AI_LOOKING_HALO2_DEFAULT_OVERRIDE_PRIORITY;
	/* (the perch turns come with the poses; the dialogue blend with the
	dialogue: its timer still runs out) */
	if (actor->dialogue_animation_ticks > 0)
		--actor->dialogue_animation_ticks;
	actor->output_facing = actor->reference_facing;
	actor->output_aiming = actor->aiming_direction;
	actor->output_looking = actor->looking_direction;
	if (actor->requires_precise_facing)
		actor->unit_action_requests |= AI_LOOKING_HALO2_PRECISE_FACING_FLAG;
	else
		actor->unit_action_requests &= ~(unsigned long)AI_LOOKING_HALO2_PRECISE_FACING_FLAG;
	if (has_target_point)
	{
		actor->unit_action_requests |= AI_LOOKING_HALO2_LOOK_POINT_FLAG;
		actor->output_point = look_point;
	}
	actor->output_aiming_mode = actor->alert_state < AI_LOOKING_HALO2_ALERT_HAZARD;
}

#endif
