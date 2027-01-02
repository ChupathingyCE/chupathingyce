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
#include "effects/effects_halo2.h"
#include "effects/material_effects_halo2.h"
#include "sound/sound_halo2.h"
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
	_projectile_halo2_detonated_bit = 12,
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
	_projectile_definition_halo2_aims_with_gravity_bit = 1,
	_projectile_definition_halo2_scale_damage_by_distance_bit = 4,
	_projectile_definition_halo2_flies_at_launch_bit = 5,
	_projectile_definition_halo2_difficulty_scaled_bit = 10,

	/* K k_maximum_hits_per_tick, the placement's no-cluster flag */
	PROJECTILE_HALO2_MAXIMUM_HITS_PER_TICK = 10,
	PROJECTILE_HALO2_UNIT_PROJECT_AIM_ORIGIN_BIT = 3,

	/* K e_projectile_response */
	_projectile_response_halo2_detonate = 0,
	_projectile_response_halo2_vanish,
	_projectile_response_halo2_pass_through,
	_projectile_response_halo2_attach,
	_projectile_response_halo2_bounce,
	_projectile_response_halo2_bounce_with_minimum_damage,
	_projectile_response_halo2_vanish_with_bounce_effects,
	/* K k_response_units_only, k_response_exclude_units */
	PROJECTILE_HALO2_RESPONSE_UNITS_ONLY = 1,
	PROJECTILE_HALO2_RESPONSE_EXCLUDE_UNITS = 2,
	/* K _scale_effects_by_damage, _scale_effects_by_angle */
	PROJECTILE_HALO2_SCALE_EFFECTS_BY_DAMAGE = 0,
	PROJECTILE_HALO2_SCALE_EFFECTS_BY_ANGLE = 1,
	/* K k_projectile_material_variant */
	PROJECTILE_HALO2_MATERIAL_VARIANT = 0,
	/* K s_global_material: 0xb4, its parent at +8 */
	PROJECTILE_HALO2_GLOBAL_MATERIAL_SIZE = 0xB4,
	PROJECTILE_HALO2_GLOBAL_MATERIAL_PARENT_OFFSET = 8,
};

#define PROJECTILE_HALO2_UNIT_TYPE_MASK OBJECT_HALO2_UNIT_MASK /* K k_object_unit_mask */
#define PROJECTILE_HALO2_HALF_TURN 3.1415927f            /* K g_vector_half_turn_radians */
#define PROJECTILE_HALO2_INVERSE_RIGHT_ANGLE 0.63661975f /* K k_inverse_right_angle */
#define PROJECTILE_HALO2_IMPACT_EFFECT_SPEED 0.25f       /* K k_impact_effect_speed */

#define PROJECTILE_HALO2_PLAYER_SPEED_SCALE 1.5f /* K k_player_projectile_speed_scale */
#define PROJECTILE_HALO2_FLOOR_NORMAL 0.3f       /* K k_floor_normal_threshold */
#define PROJECTILE_HALO2_EPSILON 0.0001f
#define PROJECTILE_HALO2_RANDOM_SCALE (1.0f / 65535.0f)
/* K k_half_pi */
#define PROJECTILE_HALO2_HALF_PI 1.5707964f
/* K game_loop.h _simulation_distributed_client */
#define PROJECTILE_HALO2_SIMULATION_DISTRIBUTED_CLIENT 4
#define PROJECTILE_HALO2_STOP_SPEED_SQUARED 0.09f       /* K k_stop_speed_squared */
#define PROJECTILE_HALO2_MINIMUM_SCALED_ARC_TIME 0.001f /* K k_minimum_scaled_arc_time */
#define PROJECTILE_HALO2_GRAVITY 4.1712594f             /* the physics globals' gravity */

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
	byte unknowne4[0xF4 - 0xE4];
	long airburst_effect_index;
	byte unknownf8[4];
	long detonation_effect_index;
	byte unknown100[4];
	long detonation_area_damage_index;
	byte unknown108[0x128 - 0x108];
	byte damage_reporting_type;
	byte unknown129[0x134 - 0x129];
	real airburst_probe_length; /* zero skips the search for a surface below */
	byte unknown138[0x144 - 0x138];
	long material_effect_index;
	byte unknown148[4];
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
typedef char projectile_definition_halo2_effect_check[offsetof(struct projectile_definition_halo2, detonation_effect_index) == 0xFC &&
	offsetof(struct projectile_definition_halo2, airburst_effect_index) == 0xF4 &&
	offsetof(struct projectile_definition_halo2, airburst_probe_length) == 0x134 ? 1 : -1];
typedef char projectile_definition_halo2_area_check[offsetof(struct projectile_definition_halo2, detonation_area_damage_index) == 0x104 ? 1 : -1];

static void projectile_halo2_trigger_explosion(long projectile_index);

/* K s_projectile_material_response (projectile_impact_rules.h) */
struct projectile_material_response_halo2
{
	unsigned short flags;
	short response;
	struct tag_reference_halo2 response_effect;
	byte unknown0c[4];
	short material_index;
	byte unknown12[2];
	short potential_response;
	unsigned short potential_flags;
	real potential_chance;
	real potential_angle[2];
	real potential_velocity[2];
	struct tag_reference_halo2 potential_effect;
	short scale_effects_by;
	byte unknown36[2];
	real angular_noise;
	real velocity_noise;
	struct tag_reference_halo2 third_effect;
	real initial_friction;
	byte unknown4c[4];
	real parallel_friction;
	real perpendicular_friction;
};
typedef char projectile_material_response_halo2_check[sizeof(struct projectile_material_response_halo2) == 0x58 ? 1 : -1];
typedef char projectile_material_response_halo2_noise_check[offsetof(struct projectile_material_response_halo2, angular_noise) == 0x38 ? 1 : -1];
typedef char projectile_definition_halo2_material_effect_check[offsetof(struct projectile_definition_halo2, material_effect_index) == 0x144 ? 1 : -1];

/* ---------- globals */

static struct
{
	long shots;
	long waiting;
	long hits;
	long level_hits;
	long impact_effects;
	long impact_sounds;
	/* (ours) the log's grenade counts */
	long bounces;
	long timers_started;
	long detonations;
	long area_damages;
	long detonation_effects;
	long last_detonation_time;
	real_point3d last_detonation_position;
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
void projectile_halo2_random_unit_vector(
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
void projectile_halo2_random_vector_in_cone(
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

/* K g_physics_globals->gravity (physics_gravity_get) */
static real projectile_halo2_gravity_constant(
	void)
{
	float const *physics = main_halo2_storage.physics;

	return physics ? physics[0] : PROJECTILE_HALO2_GRAVITY;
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
	long *hit_object,
	short *material_type)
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
	level_hit = collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK |
		COLLISION_HALO2_ADJUST_HIT_POINT_FLAG,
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
	/* (ours: an object's surface material comes with the objects' collision
	models; the damage's material stands in below) */
	*material_type = NONE;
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
	*material_type = level.material_type;
	return TRUE;
}

/* K projectile_get_material_response @retail 0xfd4c0: the response to the
material or its nearest parent with one, else K g_projectile_impact_fallback
(all zero: detonate, effects scaled by the damage) */
static struct projectile_material_response_halo2 const *projectile_halo2_material_response(
	struct projectile_definition_halo2 const *definition,
	short material_index)
{
	static struct projectile_material_response_halo2 const fallback;
	struct globals_halo2 *globals = globals_halo2_get();

	while (globals && material_index != NONE && material_index >= 0 && material_index < globals->materials.count)
	{
		long i;

		for (i = 0; i < definition->material_responses.count; i++)
		{
			struct projectile_material_response_halo2 const *response =
				TAG_BLOCK_HALO2_GET(&definition->material_responses, i, struct projectile_material_response_halo2);

			if (response && response->material_index == material_index)
				return response;
		}
		material_index = *(short const *)((unsigned char const *)tag_block_halo2_element(&globals->materials, material_index,
			PROJECTILE_HALO2_GLOBAL_MATERIAL_SIZE) + PROJECTILE_HALO2_GLOBAL_MATERIAL_PARENT_OFFSET);
	}
	return &fallback;
}

/* K vector3f_angle_between @retail 0x11ce20 */
static real projectile_halo2_angle_between(
	real_vector3d const *first,
	real_vector3d const *second)
{
	real product = (second->i * second->i + second->j * second->j + second->k * second->k) *
		(first->i * first->i + first->j * first->j + first->k * first->k);
	real result = 0.0f;

	if (product != 0.0f)
	{
		real dot = second->k * first->k + second->j * first->j + second->i * first->i;
		real cosine = dot / product * dot * 2.0f - 1.0f;

		cosine = cosine < -1.0f ? -1.0f : (cosine > 1.0f ? 1.0f : cosine);
		result = (real)acos(cosine) * 0.5f;
		if (dot < 0.0f)
			result = PROJECTILE_HALO2_HALF_TURN - result;
	}
	return result;
}

/* K projectile_resolve_collision (@retail 0xfaa60), the parts that exist:
the impact damage of an object hit (scaled by the distance flown when the
tag says so), the material's response and its effects and sounds (the
material effects tag, K projectile_select_collision_effects @retail
0xfd7d0), then the shot stops; vanishing removes it, detonating sets it
off. (The bounce, pass and attach, breakable surfaces, fog planes and the
attached effect wait: those responses stop the shot, and one below its
minimum speed goes off) */
static void projectile_halo2_resolve_collision(
	long projectile_index,
	real_vector3d *velocity,
	struct halo2_physics_hit const *hit,
	long hit_object,
	short material_type,
	real_point3d *end_point,
	real_vector3d *bounce_velocity)
{
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
	struct projectile_definition_halo2 const *definition = projectile_halo2_definition(projectile);
	struct projectile_material_response_halo2 const *response;
	unsigned int *seed = main_halo2_deterministic_seed();
	long sounds[MATERIAL_EFFECTS_HALO2_SLOT_COUNT] = { NONE, NONE, NONE };
	long effects[MATERIAL_EFFECTS_HALO2_SLOT_COUNT] = { NONE, NONE, NONE };
	short material_index = material_type;
	real remaining_target_vitality = 0.0f;
	real effect_strength = 1.0f;
	real_vector3d direction = *velocity, normal;
	real_point3d point;
	real damage_scale, speed, normal_speed, angle;
	boolean use_alternate;
	short response_type;
	long effect_slot;

	point.x = hit->point[0];
	point.y = hit->point[1];
	point.z = hit->point[2];
	normal.i = hit->normal[0];
	normal.j = hit->normal[1];
	normal.k = hit->normal[2];
	speed = (real)sqrt(direction.i * direction.i + direction.j * direction.j + direction.k * direction.k);
	if (speed != 0.0f)
	{
		direction.i /= speed;
		direction.j /= speed;
		direction.k /= speed;
	}
	else
	{
		direction.i = 0.0f;
		direction.j = 0.0f;
		direction.k = 1.0f;
	}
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
		/* the damage's material can stand for the surface's */
		if (material_effects_halo2_material_exists(damage.material_index))
			material_index = damage.material_index;
		remaining_target_vitality = damage.remaining_vitality;
		projectiles_halo2.hits++;
		projectile = projectile_halo2_get(projectile_index);
	}
	if (hit_object == NONE)
		projectiles_halo2.level_hits++;
	projectile->material_index = material_index;
	projectile->surface_normal = normal;
	/* the response; its noise and chance draw from the shared seed */
	response = projectile_halo2_material_response(definition, material_index);
	normal_speed = 0.0f - (velocity->i * normal.i + velocity->j * normal.j + velocity->k * normal.k);
	if (response->velocity_noise > 0.0f)
		normal_speed -= projectile_halo2_random_real(seed, 0.0f, response->velocity_noise);
	angle = projectile_halo2_angle_between(&direction, &normal) - PROJECTILE_HALO2_HALF_TURN * 0.5f;
	if (response->angular_noise > 0.0f)
		angle += projectile_halo2_random_real(seed, -response->angular_noise, response->angular_noise);
	use_alternate = response->potential_chance > 0.0f;
	if (response->potential_angle[1] != 0.0f)
		use_alternate = use_alternate && angle >= response->potential_angle[0] && angle <= response->potential_angle[1];
	if (response->potential_velocity[1] != 0.0f)
		use_alternate = use_alternate && speed >= response->potential_velocity[0] && speed <= response->potential_velocity[1];
	if (response->potential_flags & (PROJECTILE_HALO2_RESPONSE_EXCLUDE_UNITS | PROJECTILE_HALO2_RESPONSE_UNITS_ONLY))
	{
		struct object_halo2_header const *header = hit_object != NONE ? object_halo2_header_get(hit_object) : NULL;
		boolean unit = header && (OBJECT_HALO2_TYPE_BIT(header->type) & PROJECTILE_HALO2_UNIT_TYPE_MASK);

		if (response->potential_flags & PROJECTILE_HALO2_RESPONSE_EXCLUDE_UNITS)
			use_alternate = use_alternate && !unit;
		if (response->potential_flags & PROJECTILE_HALO2_RESPONSE_UNITS_ONLY)
			use_alternate = use_alternate && unit;
	}
	if (response->potential_chance < 1.0f)
		use_alternate = use_alternate && projectile_halo2_random_real(seed, 0.0f, 1.0f) < response->potential_chance;
	response_type = use_alternate ? response->potential_response : response->response;
	switch (response_type)
	{
	case _projectile_response_halo2_detonate:
		effect_slot = _material_effect_halo2_detonate;
		break;
	case _projectile_response_halo2_vanish:
		effect_slot = _material_effect_halo2_projectile_remove;
		break;
	case _projectile_response_halo2_pass_through:
		effect_slot = _material_effect_halo2_penetrate;
		break;
	case _projectile_response_halo2_attach:
		effect_slot = _material_effect_halo2_attach;
		break;
	case _projectile_response_halo2_bounce:
		effect_slot = _material_effect_halo2_reflect;
		break;
	case _projectile_response_halo2_bounce_with_minimum_damage:
	case _projectile_response_halo2_vanish_with_bounce_effects:
		effect_slot = _material_effect_halo2_alternate_bounce;
		break;
	default:
		effect_slot = NONE;
		break;
	}
	/* (K: a replicated shot's host skips the distance test; no replication
	yet) */
	if (effect_slot != NONE && definition->object.footstep_effects.index != NONE)
		material_effects_halo2_select_tags(definition->object.footstep_effects.index, FALSE, &point, NONE, material_index,
			effect_slot, PROJECTILE_HALO2_MATERIAL_VARIANT, sounds, effects);
	*end_point = point;
	/* K: a pass-through goes on through an object, slowed by the
	response's friction and ignoring it until the next hit; at any other
	surface it sticks with a fuse, else detonates. (Fog planes come with
	the water) */
	if (response_type == _projectile_response_halo2_pass_through)
	{
		if (hit_object != NONE)
		{
			real scale = 1.0f - response->initial_friction;

			velocity->i *= scale;
			velocity->j *= scale;
			velocity->k *= scale;
			projectile->ignore_object_index = hit_object;
		}
		else if (definition->maximum_fuse_time != 0.0f)
		{
			projectile->flags |= (1UL << _projectile_halo2_hit_floor_bit) | (1UL << _projectile_halo2_hit_bit) |
				(1UL << _projectile_halo2_near_rest_bit);
			response_type = _projectile_response_halo2_attach;
		}
		else
		{
			response_type = _projectile_response_halo2_detonate;
		}
	}
	/* K: later hits take the minimum damage */
	if (response_type == _projectile_response_halo2_bounce_with_minimum_damage)
		projectile->damage_scale = 0.0f;
	if (response_type == _projectile_response_halo2_bounce || response_type == _projectile_response_halo2_bounce_with_minimum_damage)
	{
		projectiles_halo2.bounces++;
		/* K vector3f_split_by_normal: the tick's starting velocity reflected,
		each part slowed by its friction, and only the change added, so
		gravity and guidance don't reflect */
		real distance = bounce_velocity->i * normal.i + bounce_velocity->j * normal.j + bounce_velocity->k * normal.k;
		real parallel_scale = 1.0f - response->parallel_friction;
		real perpendicular_scale = 1.0f - response->perpendicular_friction;
		real_vector3d perpendicular, parallel, reflected;

		perpendicular.i = distance * normal.i;
		perpendicular.j = distance * normal.j;
		perpendicular.k = distance * normal.k;
		parallel.i = bounce_velocity->i - perpendicular.i;
		parallel.j = bounce_velocity->j - perpendicular.j;
		parallel.k = bounce_velocity->k - perpendicular.k;
		reflected.i = parallel.i * parallel_scale - perpendicular.i * perpendicular_scale;
		reflected.j = parallel.j * parallel_scale - perpendicular.j * perpendicular_scale;
		reflected.k = parallel.k * parallel_scale - perpendicular.k * perpendicular_scale;
		velocity->i = velocity->i + (reflected.i - bounce_velocity->i);
		velocity->j = velocity->j + (reflected.j - bounce_velocity->j);
		velocity->k = velocity->k + (reflected.k - bounce_velocity->k);
		*bounce_velocity = reflected;
	}
	else if (response_type != _projectile_response_halo2_pass_through)
	{
		velocity->i = velocity->j = velocity->k = 0.0f;
	}
	/* K: the outgoing velocity's noise before the stop test */
	if (response->angular_noise > 0.0f)
		projectile_halo2_random_vector_in_cone(seed, velocity, 0.0f, response->angular_noise);
	if (response->velocity_noise != 0.0f)
	{
		real_vector3d unit = *velocity;
		real length = projectile_halo2_normalize(&unit);

		if (length != 0.0f)
		{
			real scaled = length + projectile_halo2_random_real(seed, -response->velocity_noise, response->velocity_noise);

			velocity->i = unit.i * scaled;
			velocity->j = unit.j * scaled;
			velocity->k = unit.k * scaled;
		}
	}
	{
		real speed_squared = velocity->i * velocity->i + velocity->j * velocity->j + velocity->k * velocity->k;

		if (response_type != _projectile_response_halo2_attach &&
			speed_squared < definition->minimum_speed * definition->minimum_speed)
			projectile_halo2_request_end_action(projectile, _projectile_halo2_go_off);
		/* K: below 0.3 a second the shot can stop on a floor (platforms
		come with them: an object hit is never the platform here) */
		if (speed_squared < PROJECTILE_HALO2_STOP_SPEED_SQUARED)
		{
			projectile->flags |= 1UL << _projectile_halo2_near_rest_bit;
			if (normal.k > PROJECTILE_HALO2_FLOOR_NORMAL && hit_object == NONE)
			{
				velocity->i = velocity->j = velocity->k = 0.0f;
				object_halo2_set_physics_at_rest(projectile_index, TRUE);
				if (definition->maximum_fuse_time == 0.0f)
					projectile_halo2_request_end_action(projectile, _projectile_halo2_go_off);
			}
		}
	}
	if (response->scale_effects_by == PROJECTILE_HALO2_SCALE_EFFECTS_BY_ANGLE)
		effect_strength = angle * PROJECTILE_HALO2_INVERSE_RIGHT_ANGLE;
	else if (response->scale_effects_by == PROJECTILE_HALO2_SCALE_EFFECTS_BY_DAMAGE)
		effect_strength = damage_scale;
	effect_strength = effect_strength < 0.0f ? 0.0f : (effect_strength > 1.0f ? 1.0f : effect_strength);
	remaining_target_vitality = remaining_target_vitality < 0.0f ? 0.0f :
		(remaining_target_vitality > 1.0f ? 1.0f : remaining_target_vitality);
	if (normal_speed > PROJECTILE_HALO2_IMPACT_EFFECT_SPEED)
	{
		struct effect_owner_halo2 owner;
		real_vector3d forward = direction;
		long i;

		owner.object_index = projectile->object.owner_object_index;
		owner.player_index = projectile->object.credited_player_index;
		owner.team = projectile->object.owner_team;
		/* (ours: an object's impact effects stay in the world, not on its
		node) */
		for (i = 0; i < MATERIAL_EFFECTS_HALO2_SLOT_COUNT; i++)
		{
			if (effects[i] != NONE)
			{
				material_effects_halo2_trace("projectile", definition->object.footstep_effects.index, material_index, effect_slot,
					effects[i], &point);
				effects_halo2_new_from_impact(&point, &forward, &normal, effects[i], effect_strength, remaining_target_vitality,
					&owner, FALSE);
				projectiles_halo2.impact_effects++;
			}
		}
		if (definition->material_effect_index != NONE && material_index != NONE)
		{
			effects_halo2_new_from_impact(&point, &forward, &normal, definition->material_effect_index, effect_strength,
				remaining_target_vitality, &owner, TRUE);
			projectiles_halo2.impact_effects++;
		}
		for (i = 0; i < MATERIAL_EFFECTS_HALO2_SLOT_COUNT; i++)
		{
			if (sounds[i] != NONE)
			{
				sound_halo2_play_at_position(sounds[i], NONE, &point, &direction, 1.0f);
				projectiles_halo2.impact_sounds++;
			}
		}
	}
	switch (response_type)
	{
	case _projectile_response_halo2_vanish:
	case _projectile_response_halo2_vanish_with_bounce_effects:
		projectile_halo2_request_end_action(projectile, _projectile_halo2_remove);
		break;
	case _projectile_response_halo2_detonate:
		projectile_halo2_request_end_action(projectile, _projectile_halo2_go_off);
		break;
	case _projectile_response_halo2_attach:
		/* (ours until K projectile_attach_at_impact: the shot stays where
		it hit, attached, which starts its fuse; it doesn't ride an object
		it hit) */
		projectile->flags |= 1UL << _projectile_halo2_attached_bit;
		object_halo2_set_physics_at_rest(projectile_index, TRUE);
		break;
	}
}

/* K projectile_advance_flight (@retail 0xf8eb0), the parts that exist:
arming and the fuse, the acceleration curve, gravity, the range, the
traced path and its hits (up to ten a tick), the move; at the end a shot
that goes off or is removed is deleted. (Guidance, spin, contrails, the
flyby sound and the detonation's effects and area damage come with them) */
static void projectile_halo2_advance_flight(
	long projectile_index,
	real_vector3d *bounce_velocity)
{
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
	struct projectile_definition_halo2 const *definition = projectile_halo2_definition(projectile);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real remaining = time->seconds_per_tick;
	real gravity_constant = projectile_halo2_gravity_constant();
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
		if (!((projectile->flags >> _projectile_halo2_timer_started_bit) & 1))
			projectiles_halo2.timers_started++;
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
				short material_type = NONE;

				traced = TRUE;
				hit = projectile_halo2_path_hit(projectile_index, &end_point, &collision, &hit_object, &material_type);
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
					projectile_halo2_resolve_collision(projectile_index, &velocity, &collision, hit_object, material_type,
						&end_point, bounce_velocity);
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
			/* K object_set_position_and_axes: the nodes, the clusters and
			the bodies follow the shot */
			object_halo2_set_position_and_axes(projectile_index, &end_point, NULL, NULL);
			projectile = projectile_halo2_get(projectile_index);
			projectile->object.linear_velocity = velocity;
			if (velocity.i * velocity.i + velocity.j * velocity.j + velocity.k * velocity.k > PROJECTILE_HALO2_EPSILON)
				object_halo2_wake(projectile_index);
		}
	}
	/* a shot that goes off waits for arming, then detonates (K
	projectile_trigger_explosion) */
	if (projectile->action == _projectile_halo2_go_off &&
		(projectile->arming_step == 0.0f || projectile->arming_fraction >= 1.0f))
	{
		projectile_halo2_trigger_explosion(projectile_index);
		object_halo2_request_deletion(projectile_index);
	}
	else if (projectile->action == _projectile_halo2_remove)
	{
		object_halo2_request_deletion(projectile_index);
	}
}

/* the detonation's effect in K projectile_trigger_explosion (projectiles.cpp
@retail 0xfc330): a loose shot not at rest with a probe length that finds
no surface straight below (K g_projectile_detonation_probe_table) bursts in
the air; K projectile_spawn_detonation_effect (@retail 0xfcbc0) then
starts the airburst or the ordinary detonation effect at the shot with its
forward, down, up and reverse markers, forced. (The probe meets the level
only until the object traces; the combined blast and the material effects
of the surface found come with them) */
static void projectile_halo2_spawn_detonation_effect(
	long projectile_index,
	struct projectile_definition_halo2 const *definition)
{
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
	struct effect_marker_halo2 markers[4];
	struct effect_owner_halo2 owner;
	real_point3d position;
	real_vector3d forward = projectile->object.forward;
	boolean airburst = TRUE;
	long effect_index, i;

	object_halo2_world_position(projectile_index, &position);
	if (definition->airburst_probe_length == 0.0f || projectile->object.parent_index != NONE ||
		((projectile->object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1))
	{
		airburst = FALSE;
	}
	else
	{
		struct collision_halo2_result collision;
		real_vector3d vector;

		vector.i = 0.0f;
		vector.j = 0.0f;
		vector.k = -definition->airburst_probe_length;
		memset(&collision, 0, sizeof(collision));
		if (collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK, &position, &vector,
				projectile_index, &collision))
			airburst = FALSE;
	}
	effect_index = airburst ? definition->airburst_effect_index : definition->detonation_effect_index;
	if (effect_index == NONE)
		return;
	for (i = 0; i < 4; i++)
		markers[i].position = position;
	markers[0].name = string_id_halo2_resolve(_halo2_marker_effect_direction);
	markers[0].forward = forward;
	markers[1].name = string_id_halo2_resolve(_halo2_marker_effect_down);
	markers[1].forward.i = 0.0f;
	markers[1].forward.j = 0.0f;
	markers[1].forward.k = -1.0f;
	markers[2].name = string_id_halo2_resolve(_halo2_marker_effect_up);
	markers[2].forward.i = 0.0f;
	markers[2].forward.j = 0.0f;
	markers[2].forward.k = 1.0f;
	markers[3].name = string_id_halo2_resolve(_halo2_marker_effect_reverse);
	markers[3].forward.i = -forward.i;
	markers[3].forward.j = -forward.j;
	markers[3].forward.k = -forward.k;
	owner.object_index = projectile->object.owner_object_index;
	owner.player_index = projectile->object.credited_player_index;
	owner.team = projectile->object.owner_team;
	if (effects_halo2_new_from_markers(effect_index, &owner, 1.0f, 1.0f, markers, 4, TRUE) != NONE)
		projectiles_halo2.detonation_effects++;
}

/* K projectile_trigger_explosion (projectiles.cpp @retail 0xfc330), the
parts that exist: once only; the detonation's effect (or the airburst's);
on a machine that runs the game, the detonation's area damage at the
shot's place along its facing, for its owner (K damage_apply_in_radius).
(Combined and seat-grenade blasts, the direct damage to a parent, the
sound, the surface's material effects, the contrail, the widgets and the
AI's stimulus come with them) */
static void projectile_halo2_trigger_explosion(
	long projectile_index)
{
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
	struct projectile_definition_halo2 const *definition = projectile ? projectile_halo2_definition(projectile) : NULL;
	struct main_halo2_current_game *game = main_halo2_current_game();

	if (!definition || ((projectile->flags >> _projectile_halo2_detonated_bit) & 1))
		return;
	projectile->flags |= 1U << _projectile_halo2_detonated_bit;
	projectiles_halo2.detonations++;
	projectiles_halo2.last_detonation_time = main_halo2_game_time() ? main_halo2_game_time()->game_time : 0;
	object_halo2_world_position(projectile_index, &projectiles_halo2.last_detonation_position);
	projectile_halo2_spawn_detonation_effect(projectile_index, definition);
	if (!(game && game->options.simulation_mode == PROJECTILE_HALO2_SIMULATION_DISTRIBUTED_CLIENT) &&
		definition->detonation_area_damage_index != NONE)
	{
		struct damage_halo2_event damage;
		real_point3d position;

		object_halo2_world_position(projectile_index, &position);
		damage_halo2_event_initialize(&damage, definition->detonation_area_damage_index);
		damage.damage_kind = definition->damage_reporting_type;
		damage.owner.object_index = projectile->object.owner_object_index;
		damage.owner.player_index = projectile->object.credited_player_index;
		damage.owner.team = projectile->object.owner_team;
		damage.scale = projectile->damage_scale;
		damage.origin = position;
		damage.position = position;
		damage.direction = projectile->object.forward;
		damage.shot_identifier = projectile->shot_id;
		damage_halo2_apply_in_radius(&damage, NONE);
		projectiles_halo2.area_damages++;
	}
}

/* K projectile_update_spin (projectiles.cpp @retail 0xfbd40): one tick's
turn from the angular velocity, or none */
static void projectile_halo2_update_spin(
	struct projectile_halo2 *projectile)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real_vector3d axis = projectile->object.angular_velocity;
	real speed = projectile_halo2_normalize(&axis);

	if (speed > PROJECTILE_HALO2_EPSILON)
	{
		real angle = speed * (time ? time->seconds_per_tick : 1.0f / 30.0f);

		projectile->flags |= 1U << _projectile_halo2_rotating_bit;
		projectile->rotation_axis = axis;
		projectile->rotation_sine = (real)sin(angle);
		projectile->rotation_cosine = (real)cos(angle);
	}
	else
	{
		projectile->flags &= ~(1U << _projectile_halo2_rotating_bit);
		projectile->rotation_sine = 0.0f;
		projectile->rotation_cosine = 1.0f;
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
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
	real_vector3d bounce_velocity;

	if (!projectile)
		return FALSE;
	/* K: bounces reflect the tick's starting velocity */
	bounce_velocity = projectile->object.linear_velocity;
	projectile_halo2_advance_flight(projectile_index, &bounce_velocity);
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
			/* K projectile_run_launch_tick (@retail 0xfa100) */
			if ((projectile_definition->flags >> _projectile_definition_halo2_flies_at_launch_bit) & 1)
			{
				real_vector3d bounce_velocity = projectile->object.linear_velocity;

				projectile_halo2_advance_flight(projectile_index, &bounce_velocity);
			}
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

void projectiles_halo2_grenade_counts(
	long *bounces,
	long *timers_started,
	long *detonations,
	long *area_damages)
{
	*bounces = projectiles_halo2.bounces;
	*timers_started = projectiles_halo2.timers_started;
	*detonations = projectiles_halo2.detonations;
	*area_damages = projectiles_halo2.area_damages;
}

long projectiles_halo2_detonation_effect_count(void)
{
	return projectiles_halo2.detonation_effects;
}

void projectiles_halo2_last_detonation(
	long *game_time,
	real_point3d *position)
{
	*game_time = projectiles_halo2.last_detonation_time;
	*position = projectiles_halo2.last_detonation_position;
}

void projectiles_halo2_impact_counts(
	long *effects,
	long *sounds)
{
	*effects = projectiles_halo2.impact_effects;
	*sounds = projectiles_halo2.impact_sounds;
}

/* K clump_score_prop_candidate (ai_clumps.cpp @retail 0x269e60), its
projectile case: a hazard to the AI has a hazard radius and is loose or
has its timer started */
boolean projectile_halo2_is_ai_hazard(
	long projectile_index)
{
	struct projectile_halo2 const *projectile = projectile_halo2_get(projectile_index);
	struct projectile_definition_halo2 const *definition = projectile ? projectile_halo2_definition(projectile) : NULL;

	return definition && definition->hazard_radius > 0.0f && (projectile->object.parent_index == NONE ||
		((projectile->flags >> _projectile_halo2_timer_started_bit) & 1));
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

/* K projectile_apply_impulse (projectiles.cpp @retail 0xfa820): a loose
shot takes the push and a random spin about a random axis, up to a
quarter turn per unit of push, and leaves rest */
void projectile_halo2_apply_impulse(
	long projectile_index,
	real_vector3d const *impulse)
{
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);
	unsigned int *seed = main_halo2_deterministic_seed();
	real_vector3d axis;
	real spin;

	if (!projectile || projectile->object.parent_index != NONE)
		return;
	projectile->object.linear_velocity.i += impulse->i;
	projectile->object.linear_velocity.j += impulse->j;
	projectile->object.linear_velocity.k += impulse->k;
	projectile_halo2_random_unit_vector(seed, &axis);
	spin = (real)main_halo2_random(seed) * PROJECTILE_HALO2_RANDOM_SCALE;
	spin *= (real)sqrt(impulse->i * impulse->i + impulse->j * impulse->j + impulse->k * impulse->k);
	projectile->object.angular_velocity.i += axis.i * spin * PROJECTILE_HALO2_HALF_PI;
	projectile->object.angular_velocity.j += axis.j * spin * PROJECTILE_HALO2_HALF_PI;
	projectile->object.angular_velocity.k += axis.k * spin * PROJECTILE_HALO2_HALF_PI;
	projectile_halo2_update_spin(projectile);
	object_halo2_set_physics_at_rest(projectile_index, FALSE);
}

/* K projectile_aim_straight (projectiles.cpp @retail 0xfa580): straight at
the target, always TRUE; a target closer than 0.0001 points up with no
distance, and a speed at or below 0.0001 gives no flight time */
static boolean projectile_halo2_aim_straight(
	real speed,
	real_point3d const *origin,
	real_point3d const *target,
	real_vector3d *direction,
	real *distance,
	real *speed_out,
	real *time)
{
	real_vector3d vector;
	real length, seconds = 0.0f;

	vector.i = target->x - origin->x;
	vector.j = target->y - origin->y;
	vector.k = target->z - origin->z;
	length = projectile_halo2_normalize(&vector);
	if (length == 0.0f)
	{
		vector.i = 0.0f;
		vector.j = 0.0f;
		vector.k = 1.0f;
	}
	if (speed > PROJECTILE_HALO2_EPSILON)
		seconds = length / speed;
	*direction = vector;
	if (distance)
		*distance = length;
	if (speed_out)
		*speed_out = speed;
	if (time)
		*time = seconds;
	return TRUE;
}

/* K vector3f_normalize_get_length: length one and the old length, a
vector shorter than 0.0001 left alone with zero */
static real projectile_halo2_normalize_get_length(
	real_vector3d *vector)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (fabs(length) < PROJECTILE_HALO2_EPSILON)
		return 0.0f;
	vector->i /= length;
	vector->j /= length;
	vector->k /= length;
	return length;
}

/* K projectile_solve_ballistic_arc (projectiles.cpp @retail 0xfa1a0): the
launch direction for an arc at the chosen speed (the longer flight for the
high arc), TRUE if it works; else FALSE with the minimum-speed arc. With
no gravity, or a target within 0.0001 across and up, straight aim */
boolean projectile_halo2_solve_ballistic_arc(
	real speed,
	real gravity_scale,
	real_point3d const *origin,
	real_point3d const *target,
	real *minimum_speed,
	real const *time_scale,
	real const *forced_speed,
	boolean high_arc,
	real_vector3d *direction,
	real *speed_out,
	real *time_out,
	real *distance,
	real *vertical_speed,
	real *horizontal_speed)
{
	real gravity_constant = projectile_halo2_gravity_constant();
	real_vector3d delta;
	real horizontal_squared, horizontal;
	boolean result = TRUE, has_gravity;

	delta.i = target->x - origin->x;
	delta.j = target->y - origin->y;
	horizontal_squared = delta.j * delta.j + delta.i * delta.i;
	horizontal = (real)sqrt(horizontal_squared);
	delta.k = target->z - origin->z;
	has_gravity = !(0.0f > gravity_constant * gravity_scale) && gravity_constant * gravity_scale > 0.0f;
	if (has_gravity && (horizontal > PROJECTILE_HALO2_EPSILON || delta.k > PROJECTILE_HALO2_EPSILON))
	{
		/* K: with gravity g, speed v, straight distance d and height h, the
		flight time t solves (g*g/4) t^4 + (g*h - v*v) t^2 + d*d = 0 */
		real gravity = gravity_constant * gravity_scale;
		real gravity_term = gravity * gravity * 0.25f;
		real distance_squared = delta.k * delta.k + horizontal_squared;
		real discriminant_base = distance_squared * gravity_term * 4.0f;
		real negative_root = -(real)sqrt(discriminant_base);
		real minimum_speed_time = (real)sqrt(negative_root * (-1.0f / (2.0f * gravity_term)));
		real height_term = gravity * delta.k;
		real minimum_speed_squared = height_term - negative_root;
		real minimum_speed_value = 0.0f > minimum_speed_squared ? 0.0f : (real)sqrt(minimum_speed_squared);
		real chosen_speed, time = 0.0f, horizontal_speed_value, vertical, launch_speed_times_time;
		real_vector3d velocity;
		boolean found = FALSE;

		if (minimum_speed)
			*minimum_speed = minimum_speed_value;
		if (forced_speed)
		{
			chosen_speed = *forced_speed;
		}
		else
		{
			chosen_speed = speed;
			if (time_scale && *time_scale > 0.0f)
			{
				real scaled_time = *time_scale * minimum_speed_time;
				real negative_speed_term, scaled_time_speed;

				if (PROJECTILE_HALO2_MINIMUM_SCALED_ARC_TIME > scaled_time)
					scaled_time = PROJECTILE_HALO2_MINIMUM_SCALED_ARC_TIME;
				else if (scaled_time > minimum_speed_time)
					scaled_time = minimum_speed_time;
				negative_speed_term = -(distance_squared / (scaled_time * scaled_time) + scaled_time * scaled_time * gravity_term);
				scaled_time_speed = (real)sqrt(height_term - negative_speed_term);
				if (speed > scaled_time_speed)
					chosen_speed = scaled_time_speed;
			}
		}
		if (chosen_speed >= minimum_speed_value)
		{
			real time_coefficient = height_term - chosen_speed * chosen_speed;
			real discriminant = time_coefficient * time_coefficient - discriminant_base;

			if (0.0f > time_coefficient && discriminant >= 0.0f)
			{
				real time_squared = ((real)sqrt(discriminant) * (high_arc ? 1 : -1) - time_coefficient) / (2.0f * gravity_term);

				if (time_squared > 0.0f)
				{
					time = (real)sqrt(time_squared);
					found = TRUE;
				}
			}
		}
		if (!found)
		{
			result = FALSE;
			time = minimum_speed_time;
			chosen_speed = minimum_speed_value;
		}
		/* K: the vertical speed gravity takes over half the flight added back */
		velocity.i = delta.i * (1.0f / time);
		velocity.j = delta.j * (1.0f / time);
		velocity.k = delta.k * (1.0f / time);
		velocity.k += time * gravity * 0.5f;
		horizontal_speed_value = (real)sqrt(velocity.i * velocity.i + velocity.j * velocity.j);
		vertical = velocity.k;
		launch_speed_times_time = time * chosen_speed;
		if (projectile_halo2_normalize_get_length(&velocity) == 0.0f)
		{
			result = FALSE;
			velocity = delta;
			if (projectile_halo2_normalize_get_length(&velocity) == 0.0f)
			{
				velocity.i = 0.0f;
				velocity.j = 0.0f;
				velocity.k = 1.0f;
			}
		}
		*direction = velocity;
		if (distance)
			*distance = launch_speed_times_time;
		if (speed_out)
			*speed_out = chosen_speed;
		if (vertical_speed)
			*vertical_speed = vertical;
		if (horizontal_speed)
			*horizontal_speed = horizontal_speed_value;
		if (time_out)
			*time_out = time;
		return result;
	}
	return projectile_halo2_aim_straight(speed, origin, target, direction, distance, speed_out, time_out);
}

boolean projectile_halo2_solve_launch_trajectory(
	long definition_index,
	real const *speed_override,
	real_point3d const *origin,
	real_point3d const *target,
	real *minimum_speed,
	real const *time_scale,
	real const *forced_speed,
	boolean high_arc,
	real_vector3d *direction,
	real *speed_out,
	real *time,
	real *distance,
	boolean *linear)
{
	struct projectile_definition_halo2 const *definition = tag_get(PROJECTILE_DEFINITION_HALO2_GROUP_TAG, definition_index);
	real speed;
	boolean result;

	if (!definition)
		return FALSE;
	/* (K's difficulty-scaled shots take the difficulty table's speed row,
	which comes with the difficulty table: 1 until then, as at creation) */
	speed = speed_override ? *speed_override : definition->launch_speed;
	if (((definition->flags >> _projectile_definition_halo2_aims_with_gravity_bit) & 1) && definition->gravity_scale > 0.0f)
	{
		result = projectile_halo2_solve_ballistic_arc(speed, definition->gravity_scale, origin, target, minimum_speed,
			time_scale, forced_speed, high_arc, direction, speed_out, time, distance, NULL, NULL);
		if (linear)
			*linear = FALSE;
		return result;
	}
	result = projectile_halo2_aim_straight(speed, origin, target, direction, distance, speed_out, time);
	if (linear)
		*linear = TRUE;
	return result;
}

real projectile_halo2_get_gravity(
	long definition_index)
{
	struct projectile_definition_halo2 const *definition = tag_get(PROJECTILE_DEFINITION_HALO2_GROUP_TAG, definition_index);

	return definition ? 0.0f - definition->gravity_scale * projectile_halo2_gravity_constant() : 0.0f;
}

void projectile_halo2_perpendicular(
	real_vector3d const *vector,
	real_vector3d *perpendicular)
{
	projectile_halo2_any_perpendicular(vector, perpendicular);
	projectile_halo2_normalize_get_length(perpendicular);
}

boolean projectile_halo2_on_parent_destroyed(
	long projectile_index)
{
	struct projectile_halo2 *projectile = projectile_halo2_get(projectile_index);

	if (!projectile)
		return FALSE;
	projectile->arming_fraction = 1.0f;
	projectile->lifetime_fraction = 1.0f;
	projectile->flags &= ~(1UL << _projectile_halo2_attached_bit);
	object_halo2_detach(projectile_index);
	return TRUE;
}

#endif
