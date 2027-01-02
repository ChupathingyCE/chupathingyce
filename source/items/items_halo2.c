/*
ITEMS_HALO2.C

Halo 2's items (items_halo2.h): an item's creation and the inventory's
part of it, owner, stowing and the hand.

A loose item's tick (K item_advance_tick @retail 0x10b4d0 and
item_update_motion @retail 0x10b850): it falls, bounces, spins and comes
to rest on the level or on an object, follows an object it rests on, and
can count down to a detonation. Impulses push it (K item_apply_impulse).

Not here yet, each labeled where Kirk calls it: moving platforms (nothing
marks a rider), scrolling surfaces' flow, breakable surfaces (none breaks
yet, so a support is always intact), the garbage list, the lights and
cluster records of hidden items, the network entities, and the structure
section change's recheck (K item_on_structure_loaded @retail 0x10b190).

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/weapons/items.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "items/items_halo2.h"
#include "items/weapons_halo2.h"
#include "game/game_engine_halo2.h"
#include "units/units_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_markers_halo2.h"
#include "../../port/common/halo2/definitions/string_ids_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"
#include "items/projectiles_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "objects/damage_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "physics/physlib_halo2.h"
#include "effects/effects_halo2.h"
#include "effects/material_effects_halo2.h"
#include "sound/sound_halo2.h"
#include "math/real_math.h"
#include "cache/cache_files_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

typedef char item_halo2_size_check[sizeof(struct item_halo2) == ITEM_HALO2_SIZE ? 1 : -1];
typedef char item_halo2_support_check[offsetof(struct item_halo2, item.support_object_index) == 0x13C ? 1 : -1];
typedef char item_halo2_unit_check[offsetof(struct item_halo2, item.unit_index) == 0x154 ? 1 : -1];

enum
{
	/* K items.cpp k_object_item_creation_flag */
	ITEM_HALO2_CREATION_OBJECT_FLAG = 0x1000,
};

/* K items.cpp */
#define ITEM_HALO2_MINIMUM_SCALE 0.5f
#define ITEM_HALO2_MAXIMUM_SCALE 3.0f
#define ITEM_HALO2_EPSILON 0.0001f
#define ITEM_HALO2_MINIMUM_SPIN_SPEED 0.001f
#define ITEM_HALO2_WAKE_IMPULSE_SQUARED 0.0001f
#define ITEM_HALO2_SURFACE_CLEARANCE 0.05f
#define ITEM_HALO2_SPIN_FACTOR 1.5707964f
#define ITEM_HALO2_FULL_IMPACT_SOUND_SPEED 3.0f
#define ITEM_HALO2_MINIMUM_SUPPORT_NORMAL_Z 0.7071f
#define ITEM_HALO2_SLOW_IMPACT_SPEED 1.5f
#define ITEM_HALO2_WEAK_BOUNCE_SPEED 1.0f
#define ITEM_HALO2_WEAK_BOUNCE_FACTOR -1.4f
#define ITEM_HALO2_STRONG_BOUNCE_FACTOR -1.8f
#define ITEM_HALO2_MAXIMUM_OBJECT_BOUNCE 15.0f
#define ITEM_HALO2_REST_SPIN_DECAY 0.9f
/* K object_velocity_change.h k_object_wake_speed_squared */
#define ITEM_HALO2_OBJECT_WAKE_SPEED_SQUARED 0.0001f
/* K sound_random_parameters.h k_maximum_random_word */
#define ITEM_HALO2_RANDOM_SCALE (1.0f / 65535.0f)
/* (ours) the seam's gravity without the physics globals, as the projectiles' */
#define ITEM_HALO2_DEFAULT_GRAVITY 4.1712594f
/* (ours) how many bodies of types items pass through one trace steps past */
#define ITEM_HALO2_BODY_TRACE_STEPS 4

enum
{
	/* K items.cpp, s_item_definition::flags */
	_item_definition_halo2_upright_bit = 0,
	_item_definition_halo2_no_gravity_bit = 2,
	/* K items.cpp k_slow_bounces_before_rest, k_maximum_slow_impact_count */
	ITEM_HALO2_SLOW_BOUNCES_BEFORE_REST = 4,
	ITEM_HALO2_MAXIMUM_SLOW_IMPACT_COUNT = 0xFE,
	/* K collision_flags.h: a surface's flags */
	ITEM_HALO2_SURFACE_BREAKABLE_FLAG = 8,
	ITEM_HALO2_SURFACE_MOVES_THINGS_FLAG = 0x20,
	/* K e_collision_hit's object */
	_item_halo2_hit_object = 4,
};

/* the object types K k_collision_item_placement_mask meets: scenery,
machines, controls and crates (K k_collision_camera_obstruction_mask and
k_collision_control_flag); bipeds, vehicles and items pass through */
#define ITEM_HALO2_PLACEMENT_OBJECT_MASK (OBJECT_HALO2_TYPE_BIT(_object_halo2_scenery) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_machine) | OBJECT_HALO2_TYPE_BIT(_object_halo2_control) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_crate))

/* ---------- structures */

/* K s_item_impact (items.cpp): what a moving item hit, the fields read here */
struct item_halo2_impact
{
	long type; /* _collision_halo2_hit_level, _instance, or _item_halo2_hit_object */
	real t;
	real_point3d point;
	real_vector3d normal;
	short material_type;
	long geometry_instance_index;
	long struck_object_index;
	short node_index;
	long surface_index;
	unsigned char surface_flags;
	unsigned char breakable_index;
};

/* ---------- private code */

/* K item_update_scale (@retail 0x10dad0): a loose item takes its tag's
scale (multiplayer's in a multiplayer game), clamped; a carried one 1.
(K object_change_scale's nodes come with the animations) */
static void item_halo2_update_scale(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct main_halo2_current_game const *game = main_halo2_current_game();
	real scale = 1.0f;

	if (!((item->item.flags >> _item_halo2_carried_bit) & 1))
	{
		struct item_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, item->object.definition_index);
		real tag_scale = definition ? (game && game->options.game_mode == _main_halo2_game_mode_multiplayer ?
			definition->scale_multiplayer : definition->scale) : 0.0f;

		if (tag_scale > 0.0f)
		{
			scale = tag_scale < ITEM_HALO2_MINIMUM_SCALE ? ITEM_HALO2_MINIMUM_SCALE :
				(tag_scale > ITEM_HALO2_MAXIMUM_SCALE ? ITEM_HALO2_MAXIMUM_SCALE : tag_scale);
		}
	}
	item->object.scale = scale;
}

static void item_halo2_set_flag(
	struct item_halo2 *item,
	long bit,
	boolean value)
{
	if (value)
		item->item.flags |= (unsigned short)(1U << bit);
	else
		item->item.flags &= (unsigned short)~(1U << bit);
}

/* ---------- private code: motion */

/* K normalize3d (vector3f_normalize_get_length): the length, 0 and the
vector unchanged below 0.0001 */
static real item_halo2_normalize(
	real_vector3d *vector)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (fabsf(length) < ITEM_HALO2_EPSILON)
		return 0.0f;
	vector->i /= length;
	vector->j /= length;
	vector->k /= length;
	return length;
}

/* K item_cross_product (items.cpp): j and k before i is stored, so either
input may be the result */
static void item_halo2_cross(
	real_vector3d const *left,
	real_vector3d const *right,
	real_vector3d *result)
{
	real k = left->i * right->j - left->j * right->i;
	real j = left->k * right->i - left->i * right->k;

	result->i = left->j * right->k - left->k * right->j;
	result->j = j;
	result->k = k;
}

static real item_halo2_dot(
	real_vector3d const *a,
	real_vector3d const *b)
{
	return a->i * b->i + a->j * b->j + a->k * b->k;
}

/* K vector3f_rotate_about_axis (axis_rotation.h) */
static void item_halo2_rotate_about_axis(
	real_vector3d *vector,
	real_vector3d const *axis,
	real sine,
	real cosine)
{
	real projection = (axis->i * vector->i + axis->j * vector->j + axis->k * vector->k) * (1.0f - cosine);
	real cross_i = vector->j * axis->k - vector->k * axis->j;
	real cross_j = vector->k * axis->i - vector->i * axis->k;
	real cross_k = vector->i * axis->j - vector->j * axis->i;

	vector->i = vector->i * cosine + projection * axis->i - cross_i * sine;
	vector->j = vector->j * cosine + projection * axis->j - cross_j * sine;
	vector->k = vector->k * cosine + projection * axis->k - cross_k * sine;
}

static struct item_definition_halo2 const *item_halo2_definition(
	struct item_halo2 const *item)
{
	return tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, item->object.definition_index);
}

/* K physics_gravity_get: the physics globals' gravity */
static real item_halo2_gravity(
	void)
{
	float const *physics = main_halo2_storage.physics;

	return physics ? physics[0] : ITEM_HALO2_DEFAULT_GRAVITY;
}

static boolean item_halo2_at_rest(
	struct item_halo2 const *item)
{
	return (item->object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1;
}

static boolean item_halo2_marker_get(
	long item_index,
	long name,
	struct object_marker_halo2 *marker)
{
	return object_halo2_find_markers(item_index, name, marker, 1) != 0;
}

/* K item_get_support_plane (items.cpp, inline): the supporting surface's
plane in the world; a geometry instance's turned, scaled and moved */
static boolean item_halo2_support_plane(
	struct item_halo2 const *item,
	real_plane3d *plane)
{
	return collision_halo2_surface_plane(item->item.rest_instance_index, item->item.rest_surface_index, plane);
}

/* K object_change_velocities_and_wake (object_velocity_change.cpp @retail
0xb77d0): the velocities stored (K object_store_velocities @retail 0xb7740;
an item has no bodies for K physlib_object_set_velocity @retail 0x1c4b00);
a speed above 0.01 wakes it with its parents and asks for the late update */
static void item_halo2_change_velocities_and_wake(
	long object_index,
	real_vector3d const *linear,
	real_vector3d const *angular)
{
	struct object_halo2 *object = object_halo2_get(object_index);

	if (linear)
		object->linear_velocity = *linear;
	if (angular)
		object->angular_velocity = *angular;
	if ((linear && item_halo2_dot(linear, linear) > ITEM_HALO2_OBJECT_WAKE_SPEED_SQUARED) ||
		(angular && item_halo2_dot(angular, angular) > ITEM_HALO2_OBJECT_WAKE_SPEED_SQUARED))
	{
		object_halo2_set_physics_at_rest(object_index, FALSE);
		object_halo2_wake(object_index);
		object_halo2_request_late_update(object_index);
	}
}

/* K item_update_spin (@retail 0x10d5f0): one tick's turn about the angular
velocity; none at rest or at 0.001 radians a second or less */
static void item_halo2_update_spin(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real_vector3d axis = item->object.angular_velocity;
	real length = item_halo2_normalize(&axis);

	if (length > ITEM_HALO2_MINIMUM_SPIN_SPEED && !item_halo2_at_rest(item))
	{
		real angle = length * time->seconds_per_tick;

		item_halo2_set_flag(item, _item_halo2_spinning_bit, TRUE);
		item->item.spin_axis = axis;
		item->item.spin_sine = (real)sin(angle);
		item->item.spin_cosine = (real)cos(angle);
	}
	else
	{
		item_halo2_set_flag(item, _item_halo2_spinning_bit, FALSE);
		item->item.spin_sine = 0.0f;
		item->item.spin_cosine = 1.0f;
	}
}

/* K item_align_to_surface (@retail 0x10d710): the ground marker's up turned
onto the normal by the shortest turn and the marker moved to origin (NULL:
where it is); position gets the item's place. An attached or carried item,
or one without a ground marker, is left alone */
static void item_halo2_align_to_surface(
	long item_index,
	real_vector3d const *surface_normal,
	real_point3d const *origin,
	real_point3d *position)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct object_marker_halo2 marker;
	real_vector3d forward;
	real_matrix4x3 transform;
	real dot, square;

	if (item->object.parent_index != NONE || ((item->item.flags >> _item_halo2_carried_bit) & 1))
		return;
	if (!item_halo2_marker_get(item_index, string_id_halo2_resolve(_halo2_marker_item_ground), &marker))
		return;
	if (!origin)
		origin = &marker.matrix.position;
	dot = item_halo2_dot(surface_normal, &marker.matrix.up);
	square = (dot + 1.0f) * 2.0f;
	if (square > ITEM_HALO2_EPSILON)
	{
		/* the shortest turn onto the normal; root is twice the cosine of
		half its angle (K quaternion_rotate_point) */
		real root = (real)sqrt(square);
		struct { real i, j, k, w; } rotation;
		real_vector3d axis, t, u;
		real_vector3d const *v = &marker.matrix.forward;

		item_halo2_cross(&marker.matrix.up, surface_normal, &axis);
		rotation.i = axis.i / root;
		rotation.j = axis.j / root;
		rotation.k = axis.k / root;
		rotation.w = root * 0.5f;
		/* v' = v + 2w (q x v) + 2 q x (q x v) */
		t.i = 2.0f * (rotation.j * v->k - rotation.k * v->j);
		t.j = 2.0f * (rotation.k * v->i - rotation.i * v->k);
		t.k = 2.0f * (rotation.i * v->j - rotation.j * v->i);
		u.i = rotation.j * t.k - rotation.k * t.j;
		u.j = rotation.k * t.i - rotation.i * t.k;
		u.k = rotation.i * t.j - rotation.j * t.i;
		forward.i = v->i + rotation.w * t.i + u.i;
		forward.j = v->j + rotation.w * t.j + u.j;
		forward.k = v->k + rotation.w * t.k + u.k;
	}
	else
	{
		/* opposite normals: the old heading projected onto the surface */
		real_vector3d side;

		item_halo2_cross(surface_normal, &marker.matrix.forward, &side);
		item_halo2_cross(&side, surface_normal, &forward);
	}
	item_halo2_normalize(&forward);
	matrix4x3_from_point_and_vectors(&transform, origin, &forward, surface_normal);
	transform.scale = item->object.scale;
	object_halo2_move_by_marker(item_index, &marker, &transform);
	item = item_halo2_get(item_index);
	if (position)
		*position = item->object.position;
}

/* K item_play_impact_effects (@retail 0x10c880): the material effects (the
smaller impact sound size of two objects) and the item's impact sound,
scaled by the speed up to 3 world units a second */
static void item_halo2_play_impact_effects(
	long item_index,
	real_vector3d const *velocity,
	struct item_halo2_impact const *impact,
	real_point3d const *sound_position)
{
	struct item_halo2 const *item = item_halo2_get(item_index);
	struct item_definition_halo2 const *definition = item_halo2_definition(item);
	real_vector3d direction = *velocity;
	real length = item_halo2_normalize(&direction);
	real scale;

	if (length == 0.0f)
	{
		/* K vector3f_normalize_or_default: world down */
		direction.i = 0.0f;
		direction.j = 0.0f;
		direction.k = -1.0f;
	}
	scale = length * (1.0f / ITEM_HALO2_FULL_IMPACT_SOUND_SPEED);
	scale = scale < 0.0f ? 0.0f : (scale > 1.0f ? 1.0f : scale);
	if (definition->object.footstep_effects.index != NONE)
	{
		long sound_size = definition->object.impact_sound_size;

		if (impact->type == _item_halo2_hit_object)
		{
			struct object_halo2 const *other = object_halo2_get(impact->struck_object_index);
			struct object_definition_halo2 const *other_definition = other ?
				tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, other->definition_index) : NULL;

			if (other_definition && sound_size > other_definition->impact_sound_size)
				sound_size = other_definition->impact_sound_size;
		}
		material_effects_halo2_play(definition->object.footstep_effects.index, item_index,
			sound_size + _material_effect_halo2_impact_size_0, sound_size, impact->material_type, &impact->point,
			&impact->normal, &direction, scale);
	}
	if (definition->impact_sound.index != NONE)
		sound_halo2_play_at_position(definition->impact_sound.index, NONE, sound_position, &impact->normal, scale);
}

/* K collision_test_points with k_collision_item_placement_mask (items.cpp
item_update_motion): the level and its instances through the collision
BSP, the objects (ours) through the physics seam's bodies until the
objects' collision models come, the nearer hit first. Only scenery,
machines, controls and crates stop an item; a body of another type is
stepped past */
static boolean item_halo2_trace(
	long item_index,
	real_point3d const *start,
	real_point3d const *end,
	long ignore_object_index,
	struct item_halo2_impact *impact)
{
	struct collision_halo2_result level;
	real_vector3d vector;
	boolean level_hit;
	float from[3], to[3];
	long step;

	(void)item_index;
	vector.i = end->x - start->x;
	vector.j = end->y - start->y;
	vector.k = end->z - start->z;
	level_hit = collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK |
		COLLISION_HALO2_ADJUST_HIT_POINT_FLAG, start, &vector, ignore_object_index, &level);
	memset(impact, 0, sizeof(*impact));
	impact->material_type = NONE;
	impact->geometry_instance_index = NONE;
	impact->struck_object_index = NONE;
	impact->node_index = NONE;
	impact->surface_index = NONE;
	from[0] = start->x; from[1] = start->y; from[2] = start->z;
	to[0] = end->x; to[1] = end->y; to[2] = end->z;
	for (step = 0; step < ITEM_HALO2_BODY_TRACE_STEPS; step++)
	{
		struct halo2_physics_hit body;
		long object_index;
		struct object_halo2_header const *header;
		real t;

		if (!halo2_physics_ray(from, to, -1,
			ignore_object_index != NONE ? (int)(ignore_object_index & 0xFFFF) : -1, &body))
		{
			break;
		}
		/* the fraction of the whole line */
		t = ((body.point[0] - start->x) * vector.i + (body.point[1] - start->y) * vector.j +
			(body.point[2] - start->z) * vector.k);
		{
			real length_squared = item_halo2_dot(&vector, &vector);

			t = length_squared > 0.0f ? t / length_squared : 0.0f;
		}
		if (level_hit && t >= level.t)
			break;
		object_index = physlib_halo2_component_object(body.user);
		header = object_index != NONE ? object_halo2_header_get(object_index) : NULL;
		if (header && object_index != item_index && (OBJECT_HALO2_TYPE_BIT(header->type) & ITEM_HALO2_PLACEMENT_OBJECT_MASK))
		{
			impact->type = _item_halo2_hit_object;
			impact->t = t;
			impact->point.x = body.point[0];
			impact->point.y = body.point[1];
			impact->point.z = body.point[2];
			impact->normal.i = body.normal[0];
			impact->normal.j = body.normal[1];
			impact->normal.k = body.normal[2];
			impact->struck_object_index = object_index;
			/* (ours) the seam's bodies are grouped on the object's root:
			the contact point follows node 0 */
			impact->node_index = 0;
			return TRUE;
		}
		/* step past a body the item passes through */
		from[0] = body.point[0] + (to[0] - from[0]) * 0.001f;
		from[1] = body.point[1] + (to[1] - from[1]) * 0.001f;
		from[2] = body.point[2] + (to[2] - from[2]) * 0.001f;
	}
	if (!level_hit)
		return FALSE;
	impact->type = level.type;
	impact->t = level.t;
	impact->point = level.point;
	impact->normal = level.plane.n;
	impact->material_type = level.material_type;
	impact->geometry_instance_index = level.geometry_instance_index;
	impact->surface_index = level.surface_index;
	impact->surface_flags = level.surface_flags;
	impact->breakable_index = level.breakable_index;
	return TRUE;
}

/* K object_move_with_platform (moving_platforms.cpp @retail 0x109a00):
FALSE, as K's carried_object_motion_apply is for an object no platform
carries (ours: nothing marks a rider until the moving platforms come) */
static boolean item_halo2_move_with_platform(
	long item_index,
	real_vector3d *platform_velocity,
	real_vector3d *impact_velocity)
{
	(void)item_index;
	(void)platform_velocity;
	(void)impact_velocity;
	return FALSE;
}

/* K item_update_motion (@retail 0x10b850): in the level's clusters, a
loose item keeps its node orientations and stands up if its tag says so;
moving, it falls (without the tag's no-gravity flag) and traces its path.
A hit plays the impact effects and either settles the item (slow on a flat
support of the level, scenery, devices or an object that carries objects,
or slow four times in a row, but never on a surface that moves things) or
bounces it. A spinning item turns, at rest about its ground marker */
static void item_halo2_update_motion(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct item_definition_halo2 const *definition = item_halo2_definition(item);

	if (!((item->object.object_flags >> _object_halo2_in_clusters_bit) & 1))
		return;
	if (!object_halo2_keeps_node_orientations(item_index))
		object_halo2_set_keeps_node_orientations(item_index, TRUE);
	item_halo2_stand_upright(item_index);
	item = item_halo2_get(item_index);
	if (!item_halo2_at_rest(item))
	{
		real seconds = main_halo2_game_time()->seconds_per_tick;
		real_vector3d platform_velocity, velocity, angular_velocity;
		real_vector3d impact_velocity = item->object.linear_velocity;
		real_point3d end_point;
		boolean came_to_rest = FALSE, update_position = TRUE, moved_with_platform;
		struct item_halo2_impact collision;

		/* impact_velocity decides between landing and bounce; velocity,
		relative to the platform, sets the path and takes the bounce */
		moved_with_platform = item_halo2_move_with_platform(item_index, &platform_velocity, &impact_velocity);
		velocity = item->object.linear_velocity;
		angular_velocity = item->object.angular_velocity;
		if (!((definition->flags >> _item_definition_halo2_no_gravity_bit) & 1))
		{
			velocity.k -= item_halo2_gravity() * seconds;
			impact_velocity.k -= item_halo2_gravity() * seconds;
		}
		end_point.x = item->object.position.x + velocity.i * seconds;
		end_point.y = item->object.position.y + velocity.j * seconds;
		end_point.z = item->object.position.z + velocity.k * seconds;
		if (item_halo2_trace(item_index, &item->object.position, &end_point, item->item.ignore_object_index, &collision))
		{
			/* only the speed into the surface counts toward a slow landing */
			boolean flat = collision.normal.k > ITEM_HALO2_MINIMUM_SUPPORT_NORMAL_Z;
			boolean slow = -item_halo2_dot(&collision.normal, &impact_velocity) < ITEM_HALO2_SLOW_IMPACT_SPEED;
			boolean can_rest = FALSE;

			/* the sound 0.05 along the normal from the path's end */
			end_point.x += collision.normal.i * ITEM_HALO2_SURFACE_CLEARANCE;
			end_point.y += collision.normal.j * ITEM_HALO2_SURFACE_CLEARANCE;
			end_point.z += collision.normal.k * ITEM_HALO2_SURFACE_CLEARANCE;
			item_halo2_play_impact_effects(item_index, &velocity, &collision, &end_point);
			item = item_halo2_get(item_index);
			switch (collision.type)
			{
			case _collision_halo2_hit_level:
			case _collision_halo2_hit_instance:
				can_rest = TRUE;
				break;
			case _item_halo2_hit_object:
				{
					struct object_halo2_header const *header = object_halo2_header_get(collision.struck_object_index);

					/* scenery and devices settle it; others only if they carry objects */
					if (OBJECT_HALO2_TYPE_BIT(header->type) & (OBJECT_HALO2_DEVICE_MASK | OBJECT_HALO2_TYPE_BIT(_object_halo2_scenery)))
					{
						can_rest = TRUE;
					}
					else
					{
						struct object_definition_halo2 const *other_definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG,
							object_halo2_get(collision.struck_object_index)->definition_index);

						can_rest = other_definition && ((other_definition->flags >> _object_definition_halo2_carries_objects_bit) & 1);
					}
				}
				break;
			}
			if (((can_rest && flat && slow) || (slow && item->item.slow_impact_count >= ITEM_HALO2_SLOW_BOUNCES_BEFORE_REST)) &&
				!(collision.surface_flags & ITEM_HALO2_SURFACE_MOVES_THINGS_FLAG))
			{
				real spin;

				item->item.slow_impact_count = 0;
				end_point = collision.point;
				item_halo2_align_to_surface(item_index, &collision.normal, &collision.point, &end_point);
				item = item_halo2_get(item_index);
				velocity.i = velocity.j = velocity.k = 0.0f;
				update_position = FALSE;
				spin = item_halo2_dot(&angular_velocity, &collision.normal);
				angular_velocity.i = collision.normal.i * spin;
				angular_velocity.j = collision.normal.j * spin;
				angular_velocity.k = collision.normal.k * spin;
				item->item.spin_axis = collision.normal;
				came_to_rest = TRUE;
				object_halo2_set_physics_at_rest(item_index, TRUE);
				item = item_halo2_get(item_index);
				/* the surface, to check for breakage, or the node to follow */
				if (collision.type == _item_halo2_hit_object)
				{
					real_matrix4x3 const *matrices;
					long count = 0;

					item_halo2_set_flag(item, _item_halo2_rests_on_structure_bit, FALSE);
					item_halo2_set_flag(item, _item_halo2_rests_on_object_bit, TRUE);
					item->item.support_object_index = collision.struck_object_index;
					item->item.support_node_index = (unsigned char)collision.node_index;
					matrices = object_halo2_node_matrices_get(collision.struck_object_index, &count);
					if (matrices && collision.node_index >= 0 && collision.node_index < count)
					{
						real_matrix4x3 inverse;

						matrix4x3_inverse(&matrices[collision.node_index], &inverse);
						matrix4x3_transform_point(&inverse, &collision.point, &item->item.support_point);
					}
					else
					{
						item->item.support_point = collision.point;
					}
				}
				else
				{
					item_halo2_set_flag(item, _item_halo2_rests_on_structure_bit, TRUE);
					item_halo2_set_flag(item, _item_halo2_rests_on_object_bit, FALSE);
					item->item.rest_bsp_index = cache_files_halo2_loaded_structure_index();
					item->item.rest_instance_index = (short)collision.geometry_instance_index;
					item->item.rest_surface_index = (short)collision.surface_index;
					item->item.rest_surface_flags = collision.surface_flags;
					item->item.rest_breakable_index = collision.breakable_index;
				}
			}
			else
			{
				/* the bounce cancels the speed into the surface and adds a
				rebound of 0.4 of it on flat supports or above 1 world unit
				a second into the surface, otherwise 0.8; an object adds at
				most 15 along the normal. (A scrolling surface's flow, K
				structure_get_surface_velocity @retail 0x181db0, comes with
				the structure's surface velocities) */
				real normal_velocity, bounce;

				item->item.slow_impact_count = slow ? (unsigned char)(item->item.slow_impact_count + 1 > ITEM_HALO2_MAXIMUM_SLOW_IMPACT_COUNT ?
					ITEM_HALO2_MAXIMUM_SLOW_IMPACT_COUNT : item->item.slow_impact_count + 1) : 0;
				normal_velocity = item_halo2_dot(&collision.normal, &impact_velocity);
				if ((can_rest && flat) || -normal_velocity > ITEM_HALO2_WEAK_BOUNCE_SPEED)
					bounce = normal_velocity * ITEM_HALO2_WEAK_BOUNCE_FACTOR;
				else
					bounce = normal_velocity * ITEM_HALO2_STRONG_BOUNCE_FACTOR;
				if (collision.type != _collision_halo2_hit_level && collision.type != _collision_halo2_hit_instance &&
					bounce > ITEM_HALO2_MAXIMUM_OBJECT_BOUNCE)
				{
					bounce = ITEM_HALO2_MAXIMUM_OBJECT_BOUNCE;
				}
				velocity.i += collision.normal.i * bounce;
				velocity.j += collision.normal.j * bounce;
				velocity.k += collision.normal.k * bounce;
				end_point = collision.point;
				/* a hit inside solid geometry steps out along the normal,
				else back to the previous place */
				if (collision_halo2_point_is_inside_solid(COLLISION_HALO2_LEVEL_GEOMETRY_MASK, &end_point, item_index, NONE))
				{
					end_point.x = collision.point.x + collision.normal.i * ITEM_HALO2_SURFACE_CLEARANCE;
					end_point.y = collision.point.y + collision.normal.j * ITEM_HALO2_SURFACE_CLEARANCE;
					end_point.z = collision.point.z + collision.normal.k * ITEM_HALO2_SURFACE_CLEARANCE;
				}
				if (collision_halo2_point_is_inside_solid(COLLISION_HALO2_LEVEL_GEOMETRY_MASK, &end_point, item_index, NONE))
					end_point = item->object.position;
			}
			item->item.ignore_object_index = NONE;
		}
		if (update_position)
			object_halo2_set_position_and_axes(item_index, &end_point, NULL, NULL);
		item = item_halo2_get(item_index);
		if (moved_with_platform)
		{
			velocity.i += platform_velocity.i;
			velocity.j += platform_velocity.j;
			velocity.k += platform_velocity.k;
		}
		/* K object_store_velocities; an item has no bodies for K
		physlib_object_set_velocity */
		item->object.linear_velocity = velocity;
		item->object.angular_velocity = angular_velocity;
		if (came_to_rest)
			item_halo2_update_spin(item_index);
		/* (K object_garbage_update's 15 more seconds for a listed item
		come with the garbage list) */
	}
	/* at rest about the ground marker, if any; otherwise the axes turn */
	item = item_halo2_get(item_index);
	if ((item->item.flags >> _item_halo2_spinning_bit) & 1)
	{
		struct object_marker_halo2 marker;
		real_vector3d side;

		if (item_halo2_at_rest(item) &&
			item_halo2_marker_get(item_index, string_id_halo2_resolve(_halo2_marker_item_ground), &marker))
		{
			real_matrix4x3 matrix = marker.matrix;

			item_halo2_rotate_about_axis(&matrix.forward, &item->item.spin_axis, item->item.spin_sine, item->item.spin_cosine);
			item_halo2_rotate_about_axis(&matrix.up, &item->item.spin_axis, item->item.spin_sine, item->item.spin_cosine);
			item_halo2_cross(&matrix.up, &matrix.forward, &matrix.left);
			item_halo2_cross(&matrix.left, &matrix.up, &matrix.forward);
			item_halo2_normalize(&matrix.forward);
			item_halo2_normalize(&matrix.left);
			item_halo2_normalize(&matrix.up);
			object_halo2_move_by_marker(item_index, &marker, &matrix);
			item = item_halo2_get(item_index);
		}
		else
		{
			item_halo2_rotate_about_axis(&item->object.forward, &item->item.spin_axis, item->item.spin_sine, item->item.spin_cosine);
			item_halo2_rotate_about_axis(&item->object.up, &item->item.spin_axis, item->item.spin_sine, item->item.spin_cosine);
		}
		item_halo2_normalize(&item->object.up);
		item_halo2_cross(&item->object.up, &item->object.forward, &side);
		item_halo2_cross(&side, &item->object.up, &item->object.forward);
		item_halo2_normalize(&item->object.forward);
	}
}


/* ---------- public code */

struct item_halo2 *item_halo2_get(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || !(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_ITEM_MASK))
		return NULL;
	return (struct item_halo2 *)object_halo2_get(object_index);
}

/* K item_create (@retail 0x10b2c0) */
boolean item_halo2_create(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();

	if (!item)
		return FALSE;
	item->object.object_flags |= ITEM_HALO2_CREATION_OBJECT_FLAG;
	item->item.spin_sine = 0.0f;
	item->item.spin_cosine = 1.0f;
	item->item.ignore_object_index = NONE;
	item->item.unit_index = NONE;
	item->item.spin_axis.i = 0.0f;
	item->item.spin_axis.j = 0.0f;
	item->item.spin_axis.k = 1.0f;
	item->item.cleanup_start_time = time ? time->game_time : 0;
	item_halo2_update_scale(item_index);
	return TRUE;
}

/* (ours) the weapon is a multiplayer objective (K s_weapon is_objective) */
static boolean item_halo2_is_objective(
	long item_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(item_index);

	return weapon && ((weapon->status_flags >> _weapon_halo2_objective_bit) & 1);
}

/* K item_update_held_by_player (@retail 0x10ccc0): an objective's holder
too (K game_engine_update_objective_holder) */
void item_halo2_update_held_by_player(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	boolean held = FALSE;

	if (!item)
		return;
	if ((item->item.flags >> _item_halo2_carried_bit) & 1)
	{
		struct unit_halo2 const *unit = unit_halo2_get(item->item.unit_index);

		held = unit && unit->controlling_player != NONE;
	}
	item_halo2_set_flag(item, _item_halo2_held_by_player_bit, held);
	if (item_halo2_is_objective(item_index))
		game_engine_halo2_update_objective_holder(item_index);
}

/* K item_get_position_or_carrier_head (items.cpp @retail 0x10da60): a
loose item's place in the world, or a carried one's carrier's head marker
(K object_find_markers' fallback: the carrier's first node) */
void item_halo2_get_position_or_carrier_head(
	long item_index,
	real_point3d *position)
{
	struct item_halo2 const *item = item_halo2_get(item_index);

	if (item && ((item->item.flags >> _item_halo2_carried_bit) & 1))
	{
		struct object_marker_halo2 marker;

		object_halo2_find_markers(item->item.unit_index, string_id_halo2_resolve(_halo2_marker_head), &marker, 1);
		*position = marker.matrix.position;
	}
	else
		object_halo2_world_position(item_index, position);
}

/* K item_set_owner_unit (@retail 0x10ca80): a new owner carries the item,
its node orientations animated again, shown, out of any rest; a drop starts the loose item's lifetime. (The
node orientations, lights, garbage timers, animations and simulation
entities come with their systems) */
void item_halo2_set_owner_unit(
	long item_index,
	long unit_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();

	if (!item)
		return;
	if (unit_index != NONE)
	{
		/* the last pose physics left goes back to animation */
		object_halo2_set_keeps_node_orientations(item_index, FALSE);
		item = item_halo2_get(item_index);
		item_halo2_set_flag(item, _item_halo2_carried_bit, TRUE);
		item_halo2_set_flag(item, _item_halo2_was_picked_up_bit, TRUE);
		item->item.unit_index = unit_index;
		item->object.object_flags &= ~(1UL << _object_halo2_hidden_bit);
		item_halo2_set_flag(item, _item_halo2_stowed_bit, FALSE);
		item_halo2_set_flag(item, _item_halo2_rests_on_structure_bit, FALSE);
		item_halo2_set_flag(item, _item_halo2_rests_on_object_bit, FALSE);
		item_halo2_set_flag(item, _item_halo2_ignores_impulses_bit, FALSE);
		item->object.leaf_index = NONE;
		item->object.cluster_index = NONE;
		item_halo2_update_scale(item_index);
		/* K: an objective's pickup goes to the game engine */
		if (item_halo2_is_objective(item_index))
			game_engine_halo2_on_objective_picked_up(item_index, unit_index);
	}
	else
	{
		long old_owner = item->item.unit_index;

		item->item.cleanup_start_time = time ? time->game_time : 0;
		/* K k_item_drop_mask: no longer carried or held by a player */
		item->item.flags &= (unsigned short)~((1U << _item_halo2_carried_bit) | (1U << _item_halo2_held_by_player_bit));
		item->item.unit_index = NONE;
		item_halo2_update_scale(item_index);
		/* K: an objective's drop, with a game engine */
		if (item_halo2_is_objective(item_index) && game_engine_halo2_is_active())
			game_engine_halo2_on_objective_dropped(item_index, old_owner);
	}
	item_halo2_update_held_by_player(item_index);
}

/* K item_put_in_inventory (@retail 0x10cd50): detached, stowed, hidden, out
of the world; active again from the header's cluster so a stowed weapon
still gets its updates while awake */
void item_halo2_put_in_inventory(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);

	if (!item)
		return;
	if (item->object.parent_index != NONE)
		object_halo2_detach(item_index);
	item = item_halo2_get(item_index);
	item_halo2_set_flag(item, _item_halo2_stowed_bit, TRUE);
	item->object.object_flags |= 1UL << _object_halo2_hidden_bit;
	object_halo2_make_inactive(item_index);
	if ((item->object.object_flags >> _object_halo2_in_clusters_bit) & 1)
		object_halo2_remove_from_clusters(item_index);
	item->object.object_flags |= 1UL << _object_halo2_removed_from_world_bit;
	object_halo2_make_active(item_index);
}

/* K item_take_out_of_inventory (@retail 0x10cdf0): shown and back in the
world. (The preloads and lights come with them) */
void item_halo2_take_out_of_inventory(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);

	if (!item)
		return;
	item_halo2_set_flag(item, _item_halo2_stowed_bit, FALSE);
	item->object.object_flags &= ~(1UL << _object_halo2_removed_from_world_bit);
	item->object.object_flags &= ~(1UL << _object_halo2_hidden_bit);
}

/* K item_attach_to_unit_marker (items.cpp @retail 0x10cec0): out of the
inventory and attached with its marker (its origin for none) on the unit's
(K object_attach_by_markers); hidden if the unit's tag hides attached
items. (The lights' relink and the cluster record come with them) */
void item_halo2_attach_to_unit_marker(
	long item_index,
	long unit_index,
	long parent_marker_name,
	long marker_name)
{
	struct object_halo2 const *unit = object_halo2_get(unit_index);
	struct unit_definition_halo2 const *definition = unit ? tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, unit->definition_index) : NULL;

	item_halo2_take_out_of_inventory(item_index);
	object_halo2_attach_by_markers(unit_index, parent_marker_name, item_index, marker_name);
	if (definition && ((definition->unit.flags >> _unit_definition_halo2_hides_attached_items_bit) & 1))
		object_halo2_get(item_index)->object_flags |= 1UL << _object_halo2_hidden_bit;
}

/* ---------- public code: motion */

void item_halo2_stand_upright(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct item_definition_halo2 const *definition = item ? item_halo2_definition(item) : NULL;
	real_vector3d up, forward, side;

	if (!item || !definition || item->object.parent_index != NONE ||
		((item->object.object_flags >> _object_halo2_removed_from_world_bit) & 1) ||
		!((definition->flags >> _item_definition_halo2_upright_bit) & 1) || fabsf(item->object.up.k - 1.0f) < ITEM_HALO2_EPSILON)
	{
		return;
	}
	up.i = 0.0f;
	up.j = 0.0f;
	up.k = 1.0f;
	forward = item->object.forward;
	item_halo2_cross(&up, &forward, &side);
	item_halo2_cross(&side, &up, &forward);
	if (item_halo2_normalize(&forward) == 0.0f)
	{
		forward.i = 1.0f;
		forward.j = 0.0f;
		forward.k = 0.0f;
	}
	object_halo2_set_position_and_axes(item_index, &item->object.position, &forward, &up);
}

void item_halo2_wake_from_rest(
	long item_index)
{
	struct item_halo2 *item;

	object_halo2_set_physics_at_rest(item_index, FALSE);
	item = item_halo2_get(item_index);
	item->item.slow_impact_count = 0;
	item_halo2_set_flag(item, _item_halo2_rests_on_structure_bit, FALSE);
}

void item_halo2_start_detonation(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct item_definition_halo2 const *definition = item ? item_halo2_definition(item) : NULL;

	if (!definition || item->item.detonation_ticks != 0)
		return;
	{
		unsigned int *seed = main_halo2_deterministic_seed();
		real delay = (definition->delay_upper - definition->delay_lower) *
			((real)main_halo2_random(seed) * ITEM_HALO2_RANDOM_SCALE) + definition->delay_lower;
		struct effect_owner_halo2 owner;
		struct main_halo2_game_time const *time = main_halo2_game_time();

		owner.object_index = item->object.owner_object_index;
		owner.player_index = item->object.credited_player_index;
		owner.team = item->object.owner_team;
		owner.pad = 0;
		if (definition->countdown_effect.index != NONE)
			effects_halo2_new_on_object(definition->countdown_effect.index, &owner, item_index, 0.0f, 0.0f);
		item = item_halo2_get(item_index);
		/* K real_to_long: rounded */
		item->item.detonation_ticks = (short)lrintf((real)time->ticks_per_second * delay);
	}
}

void item_halo2_apply_impulse(
	real_vector3d const *impulse,
	long item_index,
	boolean can_start_countdown)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct main_halo2_current_game const *game = main_halo2_current_game();
	struct object_marker_halo2 marker;
	long const ground = string_id_halo2_resolve(_halo2_marker_item_ground);
	unsigned int *seed = main_halo2_deterministic_seed();
	real_vector3d spin, velocity, angular_velocity;
	real spin_scale;

	if (!item || ((item->item.flags >> _item_halo2_ignores_impulses_bit) & 1) || item->object.parent_index != NONE ||
		((item->item.flags >> _item_halo2_carried_bit) & 1))
	{
		return;
	}
	if (can_start_countdown && !(game && game->options.game_mode == _main_halo2_game_mode_multiplayer))
	{
		struct item_definition_halo2 const *definition = item_halo2_definition(item);

		if ((definition->flags >> _item_definition_halo2_detonates_on_impulse_bit) & 1)
			item_halo2_start_detonation(item_index);
	}
	item = item_halo2_get(item_index);
	if ((item->item.flags >> _item_halo2_rests_on_structure_bit) & 1)
	{
		if (!(ITEM_HALO2_WAKE_IMPULSE_SQUARED > item_halo2_dot(impulse, impulse)))
		{
			/* the origin 0.05 above the ground marker's projection on the plane */
			real_plane3d plane;

			if (item_halo2_marker_get(item_index, ground, &marker) && item_halo2_support_plane(item, &plane))
			{
				real distance = plane.n.i * marker.matrix.position.x + plane.n.j * marker.matrix.position.y +
					plane.n.k * marker.matrix.position.z - plane.d;
				real_point3d position;

				position.x = marker.matrix.position.x + plane.n.i * (ITEM_HALO2_SURFACE_CLEARANCE - distance);
				position.y = marker.matrix.position.y + plane.n.j * (ITEM_HALO2_SURFACE_CLEARANCE - distance);
				position.z = marker.matrix.position.z + plane.n.k * (ITEM_HALO2_SURFACE_CLEARANCE - distance);
				object_halo2_set_position_and_axes(item_index, &position, NULL, NULL);
			}
			item_halo2_wake_from_rest(item_index);
		}
	}
	else
	{
		item_halo2_wake_from_rest(item_index);
	}
	item = item_halo2_get(item_index);
	/* at rest on a support with nothing ignored: about the ground marker's
	up (or world up); otherwise about world up crossed with the impulse */
	if (item->item.ignore_object_index == NONE && item_halo2_at_rest(item) &&
		(((item->item.flags >> _item_halo2_rests_on_structure_bit) & 1) || ((item->item.flags >> _item_halo2_rests_on_object_bit) & 1)))
	{
		real_vector3d axis;

		if (item_halo2_marker_get(item_index, ground, &marker))
		{
			axis = marker.matrix.up;
		}
		else
		{
			axis.i = 0.0f;
			axis.j = 0.0f;
			axis.k = 1.0f;
		}
		/* K random_real_between */
		spin_scale = -ITEM_HALO2_SPIN_FACTOR + (2.0f * ITEM_HALO2_SPIN_FACTOR) * ((real)main_halo2_random(seed) * ITEM_HALO2_RANDOM_SCALE);
		spin.i = axis.i * spin_scale;
		spin.j = axis.j * spin_scale;
		spin.k = axis.k * spin_scale;
	}
	else
	{
		/* a nearly zero impulse still spins it */
		real speed = (real)sqrt((impulse->j * impulse->j + impulse->k * impulse->k) + impulse->i * impulse->i);
		real_vector3d const up = { 0.0f, 0.0f, 1.0f };

		if (speed < ITEM_HALO2_EPSILON)
			speed = (real)main_halo2_random(seed) * ITEM_HALO2_RANDOM_SCALE;
		item_halo2_cross(&up, impulse, &spin);
		if (!(item_halo2_normalize(&spin) > 0.0f))
			projectile_halo2_random_unit_vector(seed, &spin);
		spin_scale = (real)main_halo2_random(seed) * ITEM_HALO2_RANDOM_SCALE;
		spin_scale *= speed;
		spin_scale *= ITEM_HALO2_SPIN_FACTOR;
		spin.i *= spin_scale;
		spin.j *= spin_scale;
		spin.k *= spin_scale;
	}
	/* the impulse and spin on top of the motion it has */
	item = item_halo2_get(item_index);
	velocity.i = item->object.linear_velocity.i + impulse->i;
	velocity.j = item->object.linear_velocity.j + impulse->j;
	velocity.k = item->object.linear_velocity.k + impulse->k;
	angular_velocity.i = spin.i + item->object.angular_velocity.i;
	angular_velocity.j = spin.j + item->object.angular_velocity.j;
	angular_velocity.k = spin.k + item->object.angular_velocity.k;
	item_halo2_change_velocities_and_wake(item_index, &velocity, &angular_velocity);
	item_halo2_update_spin(item_index);
}

/* K item_advance_tick's detonation (items.cpp @retail 0x10b4d0): the blast
at the item's place (K damage_apply_in_radius @retail 0xd6c80, the item
detonation kind), the effect for the same owner, the item deleted */
static void item_halo2_detonate(
	long item_index)
{
	struct item_halo2 const *item = item_halo2_get(item_index);
	struct item_definition_halo2 const *definition = item_halo2_definition(item);
	struct effect_owner_halo2 owner;

	owner.object_index = item->object.owner_object_index;
	owner.player_index = item->object.credited_player_index;
	owner.team = item->object.owner_team;
	owner.pad = 0;
	/* the blast at the item's position, for the search and the distance */
	if (definition->detonation_damage.index != NONE)
	{
		struct damage_halo2_event blast;
		real_point3d position;

		object_halo2_world_position(item_index, &position);
		damage_halo2_event_initialize(&blast, definition->detonation_damage.index);
		blast.damage_kind = _damage_halo2_item_detonation;
		blast.owner.object_index = owner.object_index;
		blast.owner.player_index = owner.player_index;
		blast.owner.team = owner.team;
		blast.scale = 1.0f;
		blast.origin = position;
		blast.position = position;
		damage_halo2_apply_in_radius(&blast, NONE);
		item = item_halo2_get(item_index);
	}
	if (definition->detonation_effect.index != NONE)
		effects_halo2_new_on_object(definition->detonation_effect.index, &owner, item_index, 0.0f, 0.0f);
	object_halo2_request_deletion(item_index);
}

/* K item_advance_tick (@retail 0x10b4d0): in the level's clusters, a
resting item with gravity falls if its support breaks or goes (one tick of
gravity as an impulse), follows the supporting object's node, its spin
decays, a moving one asks for the late update, and the countdown runs to
the detonation (the blast, K damage_apply_in_radius, and the effect; the
item deleted). Then the motion. (The textures' requests come with the
texture cache) */
boolean item_halo2_advance_tick(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct item_definition_halo2 const *definition = item ? item_halo2_definition(item) : NULL;
	struct main_halo2_game_time const *time = main_halo2_game_time();
	boolean keep_awake = FALSE;

	if (!definition)
		return FALSE;
	if ((item->object.object_flags >> _object_halo2_in_clusters_bit) & 1)
	{
		if (item_halo2_at_rest(item))
		{
			if (!((definition->flags >> _item_definition_halo2_no_gravity_bit) & 1))
			{
				if (((item->item.flags >> _item_halo2_rests_on_structure_bit) & 1) &&
					item->item.rest_bsp_index == cache_files_halo2_loaded_structure_index())
				{
					/* a broken support: forgotten, and one tick of gravity.
					(K breakable_surface_is_intact @retail 0x184000: no
					surface breaks yet, so every support is intact) */
					if (item->item.rest_surface_flags & ITEM_HALO2_SURFACE_BREAKABLE_FLAG)
						keep_awake = TRUE;
				}
				else if ((item->item.flags >> _item_halo2_rests_on_object_bit) & 1)
				{
					/* follow the supporting node's contact point with the
					surface's normal kept */
					long support_index = item->item.support_object_index;
					real_matrix4x3 const *matrices;
					long count = 0;

					if (object_halo2_get(support_index))
					{
						real_point3d point = item->item.support_point;
						real_vector3d normal = item->item.spin_axis;

						matrices = object_halo2_node_matrices_get(support_index, &count);
						if (matrices && item->item.support_node_index < count)
							matrix4x3_transform_point(&matrices[item->item.support_node_index], &item->item.support_point, &point);
						item_halo2_align_to_surface(item_index, &normal, &point, NULL);
					}
					else
					{
						real_vector3d velocity;

						velocity.i = 0.0f;
						velocity.j = 0.0f;
						velocity.k = -(time->seconds_per_tick * item_halo2_gravity());
						item_halo2_set_flag(item, _item_halo2_rests_on_object_bit, FALSE);
						item_halo2_apply_impulse(&velocity, item_index, FALSE);
					}
					keep_awake = TRUE;
				}
			}
			/* the spin decays, then ends unless a lost support woke it */
			item = item_halo2_get(item_index);
			if ((item->item.flags >> _item_halo2_spinning_bit) & 1)
			{
				item->object.angular_velocity.i *= ITEM_HALO2_REST_SPIN_DECAY;
				item->object.angular_velocity.j *= ITEM_HALO2_REST_SPIN_DECAY;
				item->object.angular_velocity.k *= ITEM_HALO2_REST_SPIN_DECAY;
				item_halo2_update_spin(item_index);
				keep_awake = TRUE;
			}
		}
		item = item_halo2_get(item_index);
		if (!item_halo2_at_rest(item))
		{
			object_halo2_request_late_update(item_index);
			keep_awake = TRUE;
		}
		if (item->item.detonation_ticks > 0)
		{
			struct main_halo2_current_game const *game = main_halo2_current_game();

			--item->item.detonation_ticks;
			/* a distributed client counts too but leaves the blast to the
			host (ours: every machine runs the game, as the local mode) */
			(void)game;
			if (item->item.detonation_ticks == 0)
				item_halo2_detonate(item_index);
			keep_awake = TRUE;
		}
	}
	item_halo2_update_motion(item_index);
	return keep_awake;
}

#endif
