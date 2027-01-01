/*
PROJECTILES_HALO2.C

Halo 2's projectiles (projectiles_halo2.h): a barrel's shot made into
projectiles (K weapon_barrel_create_projectiles), the projectile object
(K projectile_initialize) and its flight (K projectile_advance_flight):
the acceleration curve, gravity, the range, the path traced through the
physics seam's rays and each hit resolved (K projectile_resolve_collision)
with the impact damage. The material responses' bounces, pass-throughs
and attachments, detonations' effects and area damage, guidance, contrails
and sounds come with their systems: a shot that hits stops there.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/weapons/weapons.cpp, K/src/weapons/projectiles.cpp,
K/include/weapons/projectile_datum.h, K/src/base/math/random_numbers.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "items/projectiles_halo2.h"
#include "items/items_halo2.h"
#include "items/weapons_halo2.h"
#include "items/random_unit_vectors_halo2.h"
#include "objects/damage_halo2.h"
#include "objects/objects_halo2.h"
#include "units/units_halo2.h"
#include "physics/physlib_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "main/main_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

#define PROJECTILE_DEFINITION_HALO2_GROUP_TAG 0x70726F6AUL /* 'proj' */

enum
{
	PROJECTILE_HALO2_SIZE = 0x1AC,

	/* K s_projectile's flags */
	_projectile_halo2_rotating_bit = 0,
	_projectile_halo2_tracer_bit = 1,
	_projectile_halo2_hit_floor_bit = 2,
	_projectile_halo2_attached_bit = 3,
	_projectile_halo2_near_rest_bit = 4,
	_projectile_halo2_timer_started_bit = 5,
	_projectile_halo2_speed_override_bit = 8,
	_projectile_halo2_hit_bit = 11,
	_projectile_halo2_resting_on_platform_bit = 14,

	/* K e_projectile_action */
	_projectile_halo2_continue = 0,
	_projectile_halo2_go_off,
	_projectile_halo2_remove,

	/* K e_projectile_timer_start */
	_projectile_halo2_timer_on_floor_hit = 1,
	_projectile_halo2_timer_near_rest,
	_projectile_halo2_timer_on_any_hit,

	/* K s_projectile_definition's flags */
	_projectile_definition_halo2_scale_damage_by_distance_bit = 4,
	_projectile_definition_halo2_flies_at_launch_bit = 5,
	_projectile_definition_halo2_difficulty_scaled_bit = 10,

	/* K k_maximum_hits_per_tick, the placement's no-cluster flag */
	PROJECTILE_HALO2_MAXIMUM_HITS_PER_TICK = 10,
	PROJECTILE_HALO2_UNIT_PROJECT_AIM_ORIGIN_BIT = 3,
};

#define PROJECTILE_HALO2_PLAYER_SPEED_SCALE 1.5f /* K k_player_projectile_speed_scale */
#define PROJECTILE_HALO2_FLOOR_NORMAL 0.3f       /* K k_floor_normal_threshold */
#define PROJECTILE_HALO2_EPSILON 0.0001f
#define PROJECTILE_HALO2_RANDOM_SCALE (1.0f / 65535.0f)

/* ---------- structures */

/* K s_projectile (projectile_datum.h): the object, then the shot */
struct projectile_halo2
{
	struct object_halo2 object;
	unsigned long flags;
	short action;
	short material_index;
	real_vector3d surface_normal;
	long ignore_object_index;
	long target_object_index;
	short target_marker_index;
	unsigned char unknown14a[2];
	long attachment_index;
	unsigned char saved_hit_target[8];
	real lifetime_fraction;
	real lifetime_step;
	real arming_fraction;
	real arming_step;
	real distance_traveled;
	real speed_scale;
	real damage_range;
	real_vector3d rotation_axis;
	real rotation_sine;
	real rotation_cosine;
	real damage_scale;
	real guidance_angular_speed;
	real curve_speed;
	real curve_distance;
	real_point3d initial_position;
	long weapon_definition_index;
	short shot_id;
	short age_ticks;
};
typedef char projectile_halo2_size_check[sizeof(struct projectile_halo2) == PROJECTILE_HALO2_SIZE ? 1 : -1];
typedef char projectile_halo2_ignore_check[offsetof(struct projectile_halo2, ignore_object_index) == 0x140 ? 1 : -1];
typedef char projectile_halo2_shot_check[offsetof(struct projectile_halo2, shot_id) == 0x1A8 ? 1 : -1];

/* K s_projectile_definition (projectile_datum.h), the parts flight reads */
struct projectile_definition_halo2
{
	struct object_definition_halo2 object;
	unsigned long flags;
	short timer_start_condition;
	unsigned short impact_noise;
	byte unknownc4[4];
	real collision_radius;
	real arming_seconds;
	real hazard_radius;
	real minimum_fuse_time;
	real maximum_fuse_time;
	real minimum_speed;
	real maximum_range;
	byte unknowne4[0x128 - 0xE4];
	byte damage_reporting_type;
	byte unknown129[0x14C - 0x129];
	long impact_damage_index;
	byte unknown150[0x164 - 0x150];
	real gravity_scale;
	byte unknown168[4];
	real air_damage_range;
	real underwater_gravity_scale;
	byte unknown174[4];
	real water_damage_range;
	real launch_speed;
	real terminal_speed;
	real minimum_guidance_angular_speed;
	real maximum_guidance_angular_speed;
	real acceleration_start_distance;
	byte unknown190[4];
	real inverse_acceleration_distance;
	real target_lead_factor;
	struct tag_block_halo2 material_responses;
};
typedef char projectile_definition_halo2_check[offsetof(struct projectile_definition_halo2, material_responses) == 0x19C ? 1 : -1];
typedef char projectile_definition_halo2_damage_check[offsetof(struct projectile_definition_halo2, impact_damage_index) == 0x14C ? 1 : -1];

/* ---------- globals */

static struct
{
	long shots;
	long waiting;
	long hits;
	long level_hits;
} projectiles_halo2;

/* ---------- private code */

static struct projectile_halo2 *projectile_halo2_get(
	long projectile_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(projectile_index);

	return header && header->type == _object_halo2_projectile ? (struct projectile_halo2 *)object_halo2_get(projectile_index) : NULL;
}

static struct projectile_definition_halo2 const *projectile_halo2_definition(
	struct projectile_halo2 const *projectile)
{
	return tag_get(PROJECTILE_DEFINITION_HALO2_GROUP_TAG, projectile->object.definition_index);
}

static real projectile_halo2_random_real(
	unsigned int *seed,
	real lower,
	real upper)
{
	return lower + (upper - lower) * ((real)main_halo2_random(seed) * PROJECTILE_HALO2_RANDOM_SCALE);
}

/* K random_unit_vector (random_numbers.cpp @retail 0x1462e0) */
static void projectile_halo2_random_unit_vector(
	unsigned int *seed,
	real_vector3d *result)
{
	unsigned int value = main_halo2_random(seed);
	short index = (short)((value * RANDOM_HALO2_UNIT_VECTOR_COUNT) >> 16);

	result->i = random_halo2_unit_vectors[index][0];
	result->j = random_halo2_unit_vectors[index][1];
	result->k = random_halo2_unit_vectors[index][2];
}

/* K normalize3d (normalize3d.h): the length, 0 and unchanged below 0.0001 */
static real projectile_halo2_normalize(
	real_vector3d *vector)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (fabsf(length) < PROJECTILE_HALO2_EPSILON)
		return 0.0f;
	vector->i *= 1.0f / length;
	vector->j *= 1.0f / length;
	vector->k *= 1.0f / length;
	return length;
}

/* K vector3d_apply_axis_rotation (random_numbers.cpp), the sum in its order */
static void projectile_halo2_rotate(
	real_vector3d *direction,
	real_vector3d const *axis,
	real sine,
	real cosine)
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

/* K random_vector_in_cone (random_numbers.cpp @retail 0x146320) */
static void projectile_halo2_random_vector_in_cone(
	unsigned int *seed,
	real_vector3d *direction,
	real minimum_angle,
	real maximum_angle)
{
	real_vector3d random, axis;

	projectile_halo2_random_unit_vector(seed, &random);
	axis.i = direction->j * random.k - direction->k * random.j;
	axis.j = direction->k * random.i - direction->i * random.k;
	axis.k = direction->i * random.j - direction->j * random.i;
	if (projectile_halo2_normalize(&axis) > 0.0f)
	{
		real angle = projectile_halo2_random_real(seed, minimum_angle, maximum_angle);

		projectile_halo2_rotate(direction, &axis, (real)sin(angle), (real)cos(angle));
	}
}

/* K vector3f_get_any_perpendicular (@retail 0x11d000): the smallest
component zeroed, the others swapped with a sign */
static void projectile_halo2_any_perpendicular(
	real_vector3d const *vector,
	real_vector3d *result)
{
	real i = fabsf(vector->i), j = fabsf(vector->j), k = fabsf(vector->k);

	if (i <= j && i <= k)
	{
		result->i = 0.0f;
		result->j = -vector->k;
		result->k = vector->j;
	}
	else if (j <= k)
	{
		result->i = vector->k;
		result->j = 0.0f;
		result->k = -vector->i;
	}
	else
	{
		result->i = -vector->j;
		result->j = vector->i;
		result->k = 0.0f;
	}
}

static void projectile_halo2_request_end_action(
	struct projectile_halo2 *projectile,
	short action)
{
	if (action > projectile->action)
		projectile->action = action;
}

/* K projectile_path_has_collision (@retail 0xfc030): the shot's line
(K collision_trace_line with k_collision_shot_mask) leaving out the object
it ignores: the level and its instances through the collision BSP
(collision_bsp_halo2), the objects through the physics seam's bodies until
the objects' collision models come, the nearer hit first. (Fog planes, and
the side lines of a player's shot with a collision radius, come with the
objects' query) */
static boolean projectile_halo2_path_hit(
	long projectile_index,
	real_point3d const *point,
	struct halo2_physics_hit *hit,
	long *hit_object)
{
	struct projectile_halo2 const *projectile = projectile_halo2_get(projectile_index);
	struct collision_halo2_result level;
	struct halo2_physics_hit body;
	real_vector3d vector;
	float from[3], to[3];
	int excluded = projectile->ignore_object_index != NONE ? (int)(projectile->ignore_object_index & 0xFFFF) : -1;
	boolean level_hit, body_hit = FALSE;
	long body_object = NONE;

	vector.i = point->x - projectile->object.position.x;
	vector.j = point->y - projectile->object.position.y;
	vector.k = point->z - projectile->object.position.z;
	level_hit = collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK,
		&projectile->object.position, &vector, projectile->ignore_object_index, &level);
	from[0] = projectile->object.position.x;
	from[1] = projectile->object.position.y;
	from[2] = projectile->object.position.z;
	to[0] = point->x;
	to[1] = point->y;
	to[2] = point->z;
	if (halo2_physics_ray(from, to, -1, excluded, &body))
	{
		body_object = physlib_halo2_component_object(body.user);
		body_hit = body_object != NONE && (!level_hit || body.fraction < level.t);
	}
	if (body_hit)
	{
		*hit = body;
		*hit_object = body_object;
		return TRUE;
	}
	if (!level_hit)
		return FALSE;
	memset(hit, 0, sizeof(*hit));
	hit->fraction = level.t;
	hit->point[0] = level.point.x;
	hit->point[1] = level.point.y;
	hit->point[2] = level.point.z;
	hit->normal[0] = level.plane.n.i;
	hit->normal[1] = level.plane.n.j;
	hit->normal[2] = level.plane.n.k;
	hit->user = 0xFFFFFFFFU;
	*hit_object = NONE;
	return TRUE;
}

/* K projectile_resolve_collision (@retail 0xfaa60), the parts that exist:
the impact damage of an object hit (scaled by the distance flown when the
tag says so), then the shot stops, the material responses' bounce, pass
and attach waiting: a stopped shot below its minimum speed goes off.
(Breakable surfaces, fog planes, effects and sounds come with them) */
static void projectile_halo2_resolve_collision(
	long projectile_index,
	real_vector3d *velocity,
	struct halo2_physics_hit const *hit,
	long hit_object,
	real_point3d *end_point)
{
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
	struct projectile_definition_halo2 const *definition = projectile_halo2_definition(projectile);
	real_point3d point;
	real damage_scale;

	point.x = hit->point[0];
	point.y = hit->point[1];
	point.z = hit->point[2];
	if ((definition->flags >> _projectile_definition_halo2_scale_damage_by_distance_bit) & 1)
	{
		real dx = point.x - projectile->object.position.x;
		real dy = point.y - projectile->object.position.y;
		real dz = point.z - projectile->object.position.z;

		/* K basis_dot_xzy: the sum in x, z, y order */
		damage_scale = 1.0f - ((real)sqrt(dx * dx + dz * dz + dy * dy) + projectile->distance_traveled) / projectile->damage_range;
		damage_scale = projectile->damage_scale * damage_scale;
		damage_scale = damage_scale < 0.0f ? 0.0f : (damage_scale > 1.0f ? 1.0f : damage_scale);
	}
	else
	{
		damage_scale = projectile->damage_scale;
	}
	if (hit_object != NONE && definition->impact_damage_index != NONE)
	{
		struct damage_halo2_event damage;

		damage_halo2_event_initialize(&damage, definition->impact_damage_index);
		damage.damage_kind = definition->damage_reporting_type;
		damage.scale = damage_scale;
		damage.shot_identifier = projectile->shot_id;
		damage.owner.object_index = projectile->object.owner_object_index;
		damage.owner.player_index = projectile->object.credited_player_index;
		damage.owner.team = projectile->object.owner_team;
		damage.origin = point;
		damage.position = point;
		damage.direction = *velocity;
		projectile_halo2_normalize(&damage.direction);
		damage_halo2_apply_to_object(&damage, hit_object, NONE, NONE, NONE);
		projectiles_halo2.hits++;
		projectile = projectile_halo2_get(projectile_index);
	}
	if (hit_object == NONE)
		projectiles_halo2.level_hits++;
	projectile->surface_normal.i = hit->normal[0];
	projectile->surface_normal.j = hit->normal[1];
	projectile->surface_normal.k = hit->normal[2];
	*end_point = point;
	velocity->i = velocity->j = velocity->k = 0.0f;
	if (definition->minimum_speed > 0.0f || definition->maximum_fuse_time == 0.0f)
		projectile_halo2_request_end_action(projectile, _projectile_halo2_go_off);
	else
		projectile_halo2_request_end_action(projectile, _projectile_halo2_remove);
}

/* K projectile_advance_flight (@retail 0xf8eb0), the parts that exist:
arming and the fuse, the acceleration curve, gravity, the range, the
traced path and its hits (up to ten a tick), the move; at the end a shot
that goes off or is removed is deleted. (Guidance, spin, contrails, the
flyby sound and the detonation's effects and area damage come with them) */
static void projectile_halo2_advance_flight(
	long projectile_index)
{
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
	struct projectile_definition_halo2 const *definition = projectile_halo2_definition(projectile);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real remaining = time->seconds_per_tick;
	float const *physics = main_halo2_storage.physics;
	real gravity_constant = physics ? physics[0] : 4.1712594f;
	short collision_count = 0;
	boolean start_timer;

	projectile->arming_fraction += projectile->arming_step;
	projectile->age_ticks++;
	switch (definition->timer_start_condition)
	{
	case _projectile_halo2_timer_on_floor_hit:
		start_timer = (projectile->flags >> _projectile_halo2_hit_floor_bit) & 1;
		break;
	case _projectile_halo2_timer_near_rest:
		start_timer = (projectile->flags >> _projectile_halo2_near_rest_bit) & 1;
		break;
	case _projectile_halo2_timer_on_any_hit:
		start_timer = (projectile->flags >> _projectile_halo2_hit_bit) & 1;
		break;
	default:
		start_timer = TRUE;
		break;
	}
	if (((projectile->flags >> _projectile_halo2_timer_started_bit) & 1) ||
		((projectile->flags >> _projectile_halo2_attached_bit) & 1) || start_timer)
	{
		projectile->flags |= 1UL << _projectile_halo2_timer_started_bit;
		projectile->lifetime_fraction += projectile->lifetime_step;
		if (projectile->lifetime_fraction >= 1.0f)
			projectile_halo2_request_end_action(projectile, _projectile_halo2_go_off);
	}
	while (remaining > 0.0f &&
		(projectile->action == _projectile_halo2_continue ||
			(projectile->action == _projectile_halo2_go_off && projectile->arming_step != 0.0f && projectile->arming_fraction < 1.0f)) &&
		!((projectile->flags >> _projectile_halo2_attached_bit) & 1) &&
		!((projectile->object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1) &&
		!((projectile->flags >> _projectile_halo2_resting_on_platform_bit) & 1) &&
		projectile->object.parent_index == NONE)
	{
		real_vector3d velocity = projectile->object.linear_velocity, average_velocity = velocity;
		real speed = (real)sqrt(velocity.i * velocity.i + velocity.j * velocity.j + velocity.k * velocity.k);
		real average_speed = speed, gravity, drop, fraction, step_distance;
		real_point3d end_point;
		boolean hit = FALSE, traced = FALSE;

		if (!((projectile->flags >> _projectile_halo2_speed_override_bit) & 1) &&
			definition->launch_speed != 0.0f && definition->terminal_speed != 0.0f)
		{
			real_vector3d forward = projectile->object.forward;
			real interpolation = (projectile->curve_distance - definition->acceleration_start_distance * projectile->speed_scale) *
				definition->inverse_acceleration_distance;
			real new_speed, change, new_magnitude;

			interpolation = interpolation < 0.0f ? 0.0f : (interpolation > 1.0f ? 1.0f : interpolation);
			new_speed = ((definition->terminal_speed - definition->launch_speed) * interpolation + definition->launch_speed) *
				projectile->speed_scale;
			change = new_speed - projectile->curve_speed;
			projectile->curve_speed = new_speed;
			projectile->curve_distance += new_speed * remaining;
			velocity.i += forward.i * change;
			velocity.j += forward.j * change;
			velocity.k += forward.k * change;
			average_velocity.i = (projectile->object.linear_velocity.i + velocity.i) * 0.5f;
			average_velocity.j = (projectile->object.linear_velocity.j + velocity.j) * 0.5f;
			average_velocity.k = (projectile->object.linear_velocity.k + velocity.k) * 0.5f;
			new_magnitude = (real)sqrt(velocity.i * velocity.i + velocity.j * velocity.j + velocity.k * velocity.k);
			average_speed = (new_magnitude + speed) * 0.5f;
			if (definition->maximum_range == 0.0f && definition->maximum_fuse_time == 0.0f &&
				projectile->distance_traveled >= projectile->damage_range)
			{
				projectile_halo2_request_end_action(projectile, _projectile_halo2_remove);
			}
		}
		gravity = definition->gravity_scale * gravity_constant;
		drop = gravity * remaining;
		velocity.k -= drop;
		average_velocity.k -= drop * 0.5f;
		if (definition->maximum_range != 0.0f &&
			projectile->distance_traveled + (step_distance = average_speed * remaining) > definition->maximum_range)
		{
			fraction = average_speed != 0.0f ? (definition->maximum_range - projectile->distance_traveled) / step_distance : 0.0f;
			projectile_halo2_request_end_action(projectile, _projectile_halo2_go_off);
		}
		else
		{
			fraction = 1.0f;
		}
		end_point.x = average_velocity.i * (fraction * remaining) + projectile->object.position.x;
		end_point.y = average_velocity.j * (fraction * remaining) + projectile->object.position.y;
		end_point.z = average_velocity.k * (fraction * remaining) + projectile->object.position.z;
		if (collision_count != PROJECTILE_HALO2_MAXIMUM_HITS_PER_TICK)
		{
			if (projectile->action != _projectile_halo2_remove)
			{
				struct halo2_physics_hit collision;
				long hit_object = NONE;

				traced = TRUE;
				hit = projectile_halo2_path_hit(projectile_index, &end_point, &collision, &hit_object);
				if (hit)
				{
					real t = collision.fraction;

					remaining = (1.0f - t) * remaining;
					velocity.i = projectile->object.linear_velocity.i + (velocity.i - projectile->object.linear_velocity.i) * t;
					velocity.j = projectile->object.linear_velocity.j + (velocity.j - projectile->object.linear_velocity.j) * t;
					velocity.k = projectile->object.linear_velocity.k + (velocity.k - projectile->object.linear_velocity.k) * t;
					projectile->flags |= 1UL << _projectile_halo2_hit_bit;
					if (collision.normal[2] > PROJECTILE_HALO2_FLOOR_NORMAL)
						projectile->flags |= 1UL << _projectile_halo2_hit_floor_bit;
					projectile->ignore_object_index = NONE;
					collision_count++;
					projectile_halo2_resolve_collision(projectile_index, &velocity, &collision, hit_object, &end_point);
					projectile = projectile_halo2_get(projectile_index);
				}
			}
		}
		else
		{
			projectile_halo2_request_end_action(projectile, _projectile_halo2_go_off);
		}
		if (!hit)
			remaining = 0.0f;
		if (traced && !((projectile->flags >> _projectile_halo2_attached_bit) & 1))
		{
			real dx = end_point.x - projectile->object.position.x;
			real dy = end_point.y - projectile->object.position.y;
			real dz = end_point.z - projectile->object.position.z;

			projectile->distance_traveled += (real)sqrt(dx * dx + dy * dy + dz * dz);
			projectile->object.position = end_point;
			projectile->object.linear_velocity = velocity;
			if (velocity.i * velocity.i + velocity.j * velocity.j + velocity.k * velocity.k > PROJECTILE_HALO2_EPSILON)
				object_halo2_wake(projectile_index);
		}
	}
	/* a shot that goes off waits for arming (the detonation's effects and
	area damage come with the effects) */
	if (projectile->action == _projectile_halo2_go_off &&
		(projectile->arming_step == 0.0f || projectile->arming_fraction >= 1.0f))
	{
		object_halo2_request_deletion(projectile_index);
	}
	else if (projectile->action == _projectile_halo2_remove)
	{
		object_halo2_request_deletion(projectile_index);
	}
}

/* ---------- public code */

/* K projectile_initialize (projectiles.cpp @retail 0xf8200), the parts
that exist: a tracer with no target, ignoring the shooter's root, full
damage, the speed scale (1.5 for a player's shot of a difficulty-scaled
kind), the guidance rate, the fuse and arming rates, the launch speed
along forward added to the placement's velocity, the air's damage range.
(Water, spin, contrails and platforms come with them) */
boolean projectile_halo2_create(
	long projectile_index,
	struct object_halo2_placement const *placement)
{
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
	struct projectile_definition_halo2 const *definition = projectile ? projectile_halo2_definition(projectile) : NULL;
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real ticks, arming_ticks, speed;
	long root;

	if (!definition || !time)
		return FALSE;
	projectile->flags = 1UL << _projectile_halo2_tracer_bit;
	projectile->target_object_index = NONE;
	projectile->target_marker_index = NONE;
	projectile->action = _projectile_halo2_continue;
	projectile->material_index = NONE;
	projectile->surface_normal.i = 0.0f;
	projectile->surface_normal.j = 0.0f;
	projectile->surface_normal.k = 1.0f;
	for (root = placement->owner_object_index; root != NONE && object_halo2_get(root)->parent_index != NONE;
		root = object_halo2_get(root)->parent_index)
	{
	}
	projectile->ignore_object_index = root;
	projectile->damage_scale = 1.0f;
	projectile->shot_id = NONE;
	projectile->age_ticks = 0;
	projectile->speed_scale = 1.0f;
	if ((definition->flags >> _projectile_definition_halo2_difficulty_scaled_bit) & 1)
	{
		/* (the difficulty table's Normal column for shots without a player
		comes with the difficulty table: 1 until then) */
		projectile->speed_scale = placement->owner_player_index != NONE ? PROJECTILE_HALO2_PLAYER_SPEED_SCALE : 1.0f;
	}
	if (definition->minimum_guidance_angular_speed == definition->maximum_guidance_angular_speed)
		projectile->guidance_angular_speed = definition->minimum_guidance_angular_speed;
	else
		projectile->guidance_angular_speed = projectile_halo2_random_real(main_halo2_deterministic_seed(),
			definition->minimum_guidance_angular_speed, definition->maximum_guidance_angular_speed);
	if (definition->minimum_fuse_time == definition->maximum_fuse_time)
		ticks = (real)time->ticks_per_second * definition->minimum_fuse_time;
	else
		ticks = projectile_halo2_random_real(main_halo2_deterministic_seed(), definition->minimum_fuse_time,
			definition->maximum_fuse_time) * (real)time->ticks_per_second;
	if (ticks >= 1.0f)
		projectile->lifetime_step = 1.0f / ticks;
	arming_ticks = (real)time->ticks_per_second * definition->arming_seconds;
	if (arming_ticks >= 1.0f)
		projectile->arming_step = 1.0f / arming_ticks;
	projectile->attachment_index = NONE;
	speed = projectile->speed_scale * definition->launch_speed;
	projectile->object.linear_velocity.i += projectile->object.forward.i * speed;
	projectile->object.linear_velocity.j += projectile->object.forward.j * speed;
	projectile->object.linear_velocity.k += projectile->object.forward.k * speed;
	projectile->curve_speed = projectile->speed_scale * definition->launch_speed;
	projectile->damage_range = definition->air_damage_range;
	projectile->object.object_flags |= 1UL << _object_halo2_shadow_disabled_bit;
	projectile->initial_position = placement->position;
	projectile->weapon_definition_index = NONE;
	return TRUE;
}

/* K projectile_on_simulation_tick (@retail 0xf8de0): a tick of flight,
awake. (Platforms come with them) */
boolean projectile_halo2_update(
	long projectile_index)
{
	if (!projectile_halo2_get(projectile_index))
		return FALSE;
	projectile_halo2_advance_flight(projectile_index);
	return TRUE;
}

/* K weapon_barrel_create_projectiles (weapons.cpp @retail 0x104150), the
parts that exist: one muzzle, at the eyes of a living holder (the markers
come with the models) along its aim, projected and moved by the barrel's
aim offsets for a player; the inherited speed along the aim; the tracer
count; the spread blended and the random cone from the deterministic seed
(none when zoomed if the barrel says so); the fan; the placement owned by
the operating unit, its player and team; the damage scale; the shot's
first tick for a kind that flies at launch. (The shot log, aim assist,
tracked targets, actors, damaged muzzles, platforms and the network's
shots come with their systems) */
void projectile_halo2_create_from_barrel(
	long weapon_index,
	short barrel_index,
	real barrel_blend)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon ?
		tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->item.object.definition_index) : NULL;
	struct weapon_barrel_definition_halo2 const *barrel_definition;
	struct weapon_halo2_barrel *barrel;
	long unit_index, owner_index, projectile_definition_index;
	real_point3d origin;
	real_vector3d direction, motion = { 0.0f, 0.0f, 0.0f };
	real inherited_speed = 0.0f;
	short projectile_count, i;
	boolean original_unit_has_player = FALSE;

	if (!definition)
		return;
	barrel_definition = TAG_BLOCK_HALO2_GET(&definition->barrels, barrel_index, struct weapon_barrel_definition_halo2);
	barrel = &weapon->barrels[barrel_index];
	if (!barrel_definition)
		return;
	if ((definition->flags >> _weapon_definition_halo2_uses_dual_wield_spread_bit) & 1)
		barrel_blend = weapon->item.object.parent_index != NONE && unit_halo2_get(weapon->item.item.unit_index) &&
			unit_halo2_get(weapon->item.item.unit_index)->secondary_weapon_slot != NONE ? 1.0f : 0.0f;
	unit_index = ((weapon->item.item.flags >> _item_halo2_carried_bit) & 1) ? weapon->item.item.unit_index : NONE;
	object_halo2_world_position(weapon_index, &origin);
	direction = weapon->item.object.forward;
	if (!((barrel_definition->flags >> _weapon_barrel_halo2_uses_marker_aim_bit) & 1) && unit_index != NONE)
	{
		struct unit_halo2 const *unit = unit_halo2_get(unit_index);

		if (unit && !((unit->object.vitality_flags >> _damage_halo2_body_depleted_bit) & 1))
		{
			struct unit_definition_halo2 const *unit_definition = tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG, unit->object.definition_index);
			boolean project = unit_definition && ((unit_definition->unit.flags >> PROJECTILE_HALO2_UNIT_PROJECT_AIM_ORIGIN_BIT) & 1);
			long aiming_index = unit_index, player_index = unit->controlling_player;
			boolean use_aim = unit->gunner_index == NONE;
			struct unit_halo2 const *aiming = unit;

			if (player_index != NONE)
				original_unit_has_player = TRUE;
			while (aiming->gunner_index != NONE)
			{
				aiming_index = aiming->gunner_index;
				aiming = unit_halo2_get(aiming_index);
				player_index = aiming->controlling_player;
			}
			/* the muzzle stands at the eyes until the markers come */
			unit_halo2_eye_position(aiming_index, &origin);
			unit_halo2_aim_origin(aiming_index, &origin, &direction, &motion,
				player_index != NONE ? barrel_definition->aim_offsets : NULL, project, use_aim);
			inherited_speed = motion.i * direction.i + motion.j * direction.j + motion.k * direction.k;
			if (inherited_speed < 0.0f)
				inherited_speed = 0.0f;
		}
	}
	if (barrel_index == 0 && weapon->second_barrel_projectile_multiplier > 0 && definition->barrels.count > 1)
	{
		struct weapon_barrel_definition_halo2 const *second = TAG_BLOCK_HALO2_GET(&definition->barrels, 1,
			struct weapon_barrel_definition_halo2);

		projectile_definition_index = second->projectile_definition_index;
		projectile_count = (short)(barrel_definition->projectile_count * weapon->second_barrel_projectile_multiplier);
		weapon->second_barrel_projectile_multiplier = 0;
	}
	else
	{
		projectile_definition_index = barrel_definition->projectile_definition_index;
		projectile_count = barrel_definition->projectile_count;
	}
	if (barrel->extra_shots > 0)
	{
		projectile_count = (short)(projectile_count * (barrel->extra_shots + 1));
		barrel->extra_shots = 0;
	}
	if (projectile_definition_index == NONE)
		return;
	owner_index = weapon_halo2_operating_unit(weapon_index);
	for (i = 0; i < projectile_count; i++)
	{
		struct object_halo2_placement creation;
		boolean tracer = FALSE;
		real spread, low, high, fraction, minimum;
		long projectile_index;

		object_halo2_placement_set_defaults(&creation, projectile_definition_index);
		if (owner_index != NONE)
		{
			struct unit_halo2 const *owner = unit_halo2_get(owner_index);

			creation.owner_object_index = owner_index;
			creation.owner_player_index = owner->controlling_player;
			creation.owner_team = owner->team;
		}
		creation.position = origin;
		creation.forward = direction;
		(void)original_unit_has_player;
		if (barrel->firing_level == 0.0f || barrel->shots_since_tracer++ >= barrel_definition->tracer_interval)
		{
			tracer = TRUE;
			barrel->shots_since_tracer = 0;
		}
		fraction = barrel->spread_fraction;
		low = barrel_definition->alternate_spread_minimum == 0.0f ? barrel_definition->spread_minimum :
			barrel_definition->alternate_spread_minimum;
		high = barrel_definition->alternate_spread_maximum == 0.0f ? barrel_definition->spread_maximum :
			barrel_definition->alternate_spread_maximum;
		low = low * barrel_blend + barrel_definition->spread_minimum * (1.0f - barrel_blend);
		high = high * barrel_blend + barrel_definition->spread_maximum * (1.0f - barrel_blend);
		spread = low + (high - low) * fraction;
		if (!(((barrel_definition->flags >> _weapon_barrel_halo2_no_random_spread_when_zoomed_bit) & 1) &&
			(weapon->input_commands & WEAPON_HALO2_CONTROL_ZOOM)))
		{
			minimum = barrel_definition->alternate_minimum_angle * barrel_blend + barrel_definition->minimum_angle * (1.0f - barrel_blend);
			projectile_halo2_random_vector_in_cone(main_halo2_deterministic_seed(), &creation.forward, minimum, spread);
		}
		projectile_halo2_any_perpendicular(&creation.forward, &creation.up);
		projectile_halo2_normalize(&creation.up);
		if (projectile_count > 1)
		{
			/* K weapon_projectile_spread_direction: the fan about up */
			real offset, sine, cosine;

			if (projectile_count & 1)
			{
				short step = (short)(i - 1);

				offset = !i ? 0.0f : (real)((step & 1) ? (step >> 1) : -(step >> 1));
			}
			else
			{
				offset = (real)(i >> 1) - 0.5f;
				if (i & 1)
					offset = -offset;
			}
			cosine = (real)cos(offset * barrel_definition->projectile_spacing);
			sine = (real)sin(offset * barrel_definition->projectile_spacing);
			if (barrel_definition->spread_mode == _weapon_spread_halo2_fan)
				projectile_halo2_rotate(&creation.forward, &creation.up, sine, cosine);
		}
		creation.linear_velocity.i = creation.forward.i * inherited_speed;
		creation.linear_velocity.j = creation.forward.j * inherited_speed;
		creation.linear_velocity.k = creation.forward.k * inherited_speed;
		projectile_index = object_halo2_new(&creation);
		if (projectile_index != NONE)
		{
			struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
			struct projectile_definition_halo2 const *projectile_definition = projectile_halo2_definition(projectile);

			projectile->damage_scale = (1.0f - barrel_blend) + barrel_definition->alternate_damage_scale * barrel_blend;
			if (!tracer)
				projectile->flags &= ~(1UL << _projectile_halo2_tracer_bit);
			projectile->weapon_definition_index = weapon->item.object.definition_index;
			projectiles_halo2.shots++;
			if ((projectile_definition->flags >> _projectile_definition_halo2_flies_at_launch_bit) & 1)
				projectile_halo2_advance_flight(projectile_index);
		}
		weapon = weapon_halo2_get(weapon_index);
		barrel = &weapon->barrels[barrel_index];
	}
}

void projectiles_halo2_statistics(
	long *shots,
	long *waiting)
{
	*shots = projectiles_halo2.shots;
	*waiting = projectiles_halo2.waiting;
}

void projectiles_halo2_hit_counts(
	long *object_hits,
	long *level_hits)
{
	*object_hits = projectiles_halo2.hits;
	*level_hits = projectiles_halo2.level_hits;
}

/* K projectile_get_function_value (projectiles.cpp @retail 0xfbe70): the
shot's lifetime, tracer, range, acceleration and attachment by name, on
above zero (not clamped); FALSE leaves both alone */
boolean projectile_halo2_query_function_value(
	long projectile_index,
	long name,
	real *value,
	boolean *active)
{
	struct projectile_halo2 const *projectile = projectile_halo2_get(projectile_index);
	struct projectile_definition_halo2 const *definition = projectile ? projectile_halo2_definition(projectile) : NULL;
	real output;

	if (!definition)
		return FALSE;
	switch (string_id_halo2_to_kirk(name))
	{
	case _halo2_projectile_function_lifetime:
		output = projectile->lifetime_fraction;
		break;
	case _halo2_projectile_function_tracer:
		output = (projectile->flags & (1UL << _projectile_halo2_tracer_bit)) ? 1.0f : 0.0f;
		break;
	case _halo2_projectile_function_range_fraction:
		output = definition->maximum_range != 0.0f ? projectile->distance_traveled / definition->maximum_range : 0.0f;
		break;
	case _halo2_projectile_function_acceleration:
		if (projectile->flags & (1UL << _projectile_halo2_speed_override_bit))
			output = 1.0f;
		else if (definition->launch_speed == 0.0f || definition->terminal_speed == 0.0f)
			output = 1.0f;
		else
		{
			output = (projectile->distance_traveled - definition->acceleration_start_distance) *
				definition->inverse_acceleration_distance;
			output = output < 0.0f ? 0.0f : output > 1.0f ? 1.0f : output;
		}
		break;
	case _halo2_projectile_function_attached:
		output = (projectile->flags & (1UL << _projectile_halo2_attached_bit)) ? 1.0f : 0.0f;
		break;
	default:
		return FALSE;
	}
	*value = output;
	*active = output > 0.0f;
	return TRUE;
}

#endif
