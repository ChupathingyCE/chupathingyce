/*
EFFECTS_HALO2.C

Halo 2's effects (effects_halo2.h): the effect records in the pools the
subsystem table's "effects_pools_allocate" row made (main_halo2_storage.c),
run as Kirk runs them.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/effects/effect_instances.cpp, K/src/effects/
particle_simulation_and_rendering.cpp, K/src/animation/
render_model_attachment_transforms.cpp (a model's markers),
K/src/base/math/matrix4x3.cpp (matrix3x3_from_quaternion),
K/src/weapons/weapons.cpp.

Ours, where the engine has no piece yet (each marked where it is):
- visibility: an effect counts as seen by the local players while no view
  has been drawn (K location_is_locally_visible reads the views' clusters);
- markers: a model's markers on its default pose at the object (no
  animated nodes yet), the held weapon's at its holder;
- parts: sounds start; lights, decals, objects, damage and the rest are
  counted and wait for their systems;
- particles: a system is made, linked, timed and ended as Kirk's are; its
  emitters and particles come with the particle step.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"
#include "math/real_math.h"
#include "effects/effects_halo2.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "cache/cache_files_halo2.h"
#include "sound/sound_halo2.h"
#include "../../port/common/halo2/render/halo2_render.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K effect_instances.cpp */
	EFFECTS_HALO2_STEP_LIMIT = 8,
	EFFECTS_HALO2_SKIP_LIMIT = 1 << 16,
	EFFECTS_HALO2_NODE_INDEX_MASK = 0x7FFF,
	EFFECTS_HALO2_NODE_IS_FIRST_PERSON = 0x8000,
	EFFECTS_HALO2_FIRST_EVENT = 0,
	EFFECTS_HALO2_VERTICAL_MARKER_COUNT = 2,
	EFFECTS_HALO2_IMPACT_MARKER_COUNT = 6,
	/* K render_model_tag.h: s_render_model_tag_view's marker groups, and the
	sizes of a group and a marker */
	RENDER_MODEL_HALO2_MARKER_GROUPS_OFFSET = 0x58,
	RENDER_MODEL_HALO2_MARKER_GROUP_SIZE = 0xC,
	RENDER_MODEL_HALO2_MARKER_SIZE = 0x24,
};

#define EFFECTS_HALO2_INITIAL_STEP_SECONDS 1.0f
#define EFFECTS_HALO2_DEFAULT_INVERSE_LIFETIME 1.0f
#define EFFECTS_HALO2_TIME_CONSUMED -1.0f
#define EFFECTS_HALO2_DEFAULT_COLOR 0xFF808080UL
#define RENDER_MODEL_HALO2_GROUP_TAG 0x6D6F6465UL /* 'mode' */
#define SOUND_EFFECT_PART_HALO2_GROUP_TAG 0x736E6421UL /* 'snd!' */

/* K s_render_model_marker */
struct render_model_marker_halo2
{
	signed char region_index;
	signed char permutation_index;
	unsigned char node_index;
	unsigned char unknown03;
	real translation[3];
	real rotation[4]; /* i, j, k, w */
	real scale;
};

/* K s_object_marker */
struct object_marker_halo2
{
	short node_index;
	struct transform_halo2 node_matrix;
	struct transform_halo2 matrix;
	real scale;
};

/* ---------- globals */

static struct effects_halo2_statistics effects_halo2_counts;
static boolean effects_halo2_trace_on = -1;

/* ---------- private code */

static boolean effects_halo2_tracing(
	void)
{
	if (effects_halo2_trace_on == (boolean)-1)
		effects_halo2_trace_on = getenv("HALO_H2_ENGINE_EFFECT_TRACE") != NULL;
	return effects_halo2_trace_on;
}

static long effects_halo2_tick(
	void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	return time ? time->game_time : 0;
}

static struct effect_halo2 *effect_halo2_get(
	long effect_index)
{
	return main_halo2_storage.effects ? data_halo2_datum_get(main_halo2_storage.effects, effect_index) : NULL;
}

static struct particle_system_halo2 *particle_system_halo2_get(
	long index)
{
	return main_halo2_storage.particle_systems ? data_halo2_datum_get(main_halo2_storage.particle_systems, index) : NULL;
}

static struct effect_definition_halo2 *effect_halo2_definition(
	long tag_index)
{
	return tag_index == NONE ? NULL : cache_files_halo2_tag_get(EFFECT_HALO2_GROUP_TAG, tag_index);
}

static struct effect_event_halo2 *effect_halo2_event(
	struct effect_definition_halo2 *definition,
	long event_index)
{
	return TAG_BLOCK_HALO2_GET(&definition->events, event_index, struct effect_event_halo2);
}

static long effect_halo2_location_name(
	struct effect_definition_halo2 const *definition,
	long index)
{
	long const *name = TAG_BLOCK_HALO2_GET(&definition->locations, index, long);

	return name ? *name : 0;
}

#define EFFECT_HALO2_TEST(effect, bit) (((effect)->flags >> (bit)) & 1)
#define EFFECT_HALO2_SET(effect, bit, on) \
	((effect)->flags = (unsigned short)((on) ? ((effect)->flags | (1U << (bit))) : ((effect)->flags & ~(1U << (bit)))))

/* K effect_choose_random_stream @retail 0x177c20: a deterministic tag's
draws from the shared seed, the rest from the machine's own */
static unsigned int *effect_halo2_random_stream(
	long tag_index)
{
	struct effect_definition_halo2 *definition = effect_halo2_definition(tag_index);
	unsigned int *seeds = main_halo2_storage.random;

	if (!seeds || (definition && (definition->flags & (1UL << _effect_definition_halo2_is_deterministic_bit))))
		return main_halo2_deterministic_seed();
	return &seeds[1];
}

/* K random_next_real and random_real_between (real_math_types.h) */
static real effect_halo2_random_real(
	unsigned int *seed)
{
	return (real)main_halo2_random(seed) * (1.0f / 65535.0f);
}

static real effect_halo2_random_between(
	unsigned int *seed,
	real lower,
	real upper)
{
	return lower + (upper - lower) * effect_halo2_random_real(seed);
}

/* K matrix3x3_from_quaternion @retail 0x141e10 (Kirk's rows) */
static void transform_halo2_from_quaternion(
	struct transform_halo2 *out,
	real const quaternion[4])
{
	real norm = quaternion[0] * quaternion[0] + quaternion[1] * quaternion[1] + quaternion[2] * quaternion[2] +
		quaternion[3] * quaternion[3];
	real scale = norm > 0.0001f ? 2.0f / norm : 0.0f;
	real xs = quaternion[0] * scale, ys = quaternion[1] * scale, zs = quaternion[2] * scale;
	real wx = quaternion[3] * xs, wy = quaternion[3] * ys, wz = quaternion[3] * zs;
	real xx = quaternion[0] * xs, xy = quaternion[0] * ys, xz = quaternion[0] * zs;
	real yy = quaternion[1] * ys, yz = quaternion[1] * zs, zz = quaternion[2] * zs;

	out->forward.i = 1.0f - (yy + zz);
	out->left.i = xy - wz;
	out->up.i = xz + wy;
	out->forward.j = xy + wz;
	out->left.j = 1.0f - (xx + zz);
	out->up.j = yz - wx;
	out->forward.k = xz - wy;
	out->left.k = yz + wx;
	out->up.k = 1.0f - (xx + yy);
}

static void transform_halo2_vector(
	struct transform_halo2 const *matrix,
	real_vector3d const *vector,
	real_vector3d *out)
{
	real_vector3d v = *vector;

	out->i = matrix->forward.i * v.i + matrix->left.i * v.j + matrix->up.i * v.k;
	out->j = matrix->forward.j * v.i + matrix->left.j * v.j + matrix->up.j * v.k;
	out->k = matrix->forward.k * v.i + matrix->left.k * v.j + matrix->up.k * v.k;
}

static void transform_halo2_point(
	struct transform_halo2 const *matrix,
	real_point3d const *point,
	real_point3d *out)
{
	real_vector3d v, r;

	v.i = point->x * matrix->scale;
	v.j = point->y * matrix->scale;
	v.k = point->z * matrix->scale;
	transform_halo2_vector(matrix, &v, &r);
	out->x = r.i + matrix->position.x;
	out->y = r.j + matrix->position.y;
	out->z = r.k + matrix->position.z;
}

/* K matrix4x3_concatenate: a then b (b's place in a's frame) */
static void transform_halo2_concatenate(
	struct transform_halo2 const *a,
	struct transform_halo2 const *b,
	struct transform_halo2 *out)
{
	struct transform_halo2 result;

	transform_halo2_vector(a, &b->forward, &result.forward);
	transform_halo2_vector(a, &b->left, &result.left);
	transform_halo2_vector(a, &b->up, &result.up);
	transform_halo2_point(a, &b->position, &result.position);
	result.scale = a->scale * b->scale;
	*out = result;
}

static void transform_halo2_cross(
	real_vector3d const *a,
	real_vector3d const *b,
	real_vector3d *out)
{
	out->i = a->j * b->k - a->k * b->j;
	out->j = a->k * b->i - a->i * b->k;
	out->k = a->i * b->j - a->j * b->i;
}

/* the object's place: its own, or a held object's holder's (ours: a child
has no node of its parent's placed yet) */
static boolean effect_halo2_object_transform(
	long object_index,
	struct transform_halo2 *out)
{
	struct object_halo2 const *object = object_halo2_get(object_index);

	while (object && object->parent_index != NONE)
		object = object_halo2_get(object->parent_index);
	if (!object)
		return FALSE;
	out->scale = object->scale > 0.0f ? object->scale : 1.0f;
	out->forward = object->forward;
	out->up = object->up;
	transform_halo2_cross(&object->up, &object->forward, &out->left);
	out->position = object->position;
	return TRUE;
}

/* K object_find_markers @retail (object_attachment.cpp) over K
render_model_marker_group_index @retail 0x1d8f00 and
render_model_get_group_markers @retail 0x1d8f50: the named markers of the
object's model, on its nodes (ours: the default pose, effects_halo2.c's
notice); none found: node 0's place in markers[0] and 0 (1 for no name) */
static long effect_halo2_object_find_markers(
	long object_index,
	long marker_name,
	struct object_marker_halo2 *markers,
	long count)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition =
		object ? cache_files_halo2_tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index) : NULL;
	struct model_definition_halo2 const *model = definition && definition->model.index != NONE ?
		cache_files_halo2_tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index) : NULL;
	unsigned char const *render_model = model && model->render_model_index != NONE ?
		cache_files_halo2_tag_get(RENDER_MODEL_HALO2_GROUP_TAG, model->render_model_index) : NULL;
	static real_matrix4x3 nodes[RENDER_MODEL_HALO2_MAXIMUM_NODES];
	static real_vector3d const forward = { { 1.0f, 0.0f, 0.0f } };
	static real_vector3d const up = { { 0.0f, 0.0f, 1.0f } };
	static real_point3d const origin = { { 0.0f, 0.0f, 0.0f } };
	real_matrix4x3 identity;
	long node_count = NONE;
	struct transform_halo2 world;
	long result = 0;

	if (!effect_halo2_object_transform(object_index, &world))
		return 0;
	if (render_model && marker_name != NONE && marker_name != 0)
	{
		struct tag_block_halo2 groups;
		long group_index;

		memcpy(&groups, render_model + RENDER_MODEL_HALO2_MARKER_GROUPS_OFFSET, sizeof(groups));
		for (group_index = 0; group_index < groups.count && !result; group_index++)
		{
			unsigned char const *group = tag_block_halo2_element(&groups, group_index, RENDER_MODEL_HALO2_MARKER_GROUP_SIZE);
			struct tag_block_halo2 list;
			long name, i;

			if (!group)
				break;
			memcpy(&name, group, sizeof(name));
			if (name != marker_name)
				continue;
			memcpy(&list, group + 4, sizeof(list));
			for (i = 0; i < list.count && result < count; i++)
			{
				struct render_model_marker_halo2 const *marker =
					tag_block_halo2_element(&list, i, RENDER_MODEL_HALO2_MARKER_SIZE);
				struct object_marker_halo2 *out = &markers[result];
				struct transform_halo2 node;

				if (!marker)
					break;
				out->node_index = marker->node_index;
				out->node_matrix.scale = 1.0f;
				transform_halo2_from_quaternion(&out->node_matrix, marker->rotation);
				out->node_matrix.position.x = marker->translation[0];
				out->node_matrix.position.y = marker->translation[1];
				out->node_matrix.position.z = marker->translation[2];
				out->scale = marker->scale;
				/* the node's default place in the model, then the object's */
				if (node_count < 0)
				{
					matrix4x3_from_point_and_vectors(&identity, &origin, &forward, &up);
					node_count = render_model_halo2_placed_nodes(model->render_model_index, &identity, nodes);
				}
				if (marker->node_index < node_count)
				{
					node.scale = nodes[marker->node_index].scale;
					node.forward = nodes[marker->node_index].forward;
					node.left = nodes[marker->node_index].left;
					node.up = nodes[marker->node_index].up;
					node.position = nodes[marker->node_index].position;
					transform_halo2_concatenate(&world, &node, &node);
				}
				else
				{
					node = world;
				}
				transform_halo2_concatenate(&node, &out->node_matrix, &out->matrix);
				result++;
			}
		}
	}
	if (!result)
	{
		markers->node_index = 0;
		memset(&markers->node_matrix, 0, sizeof(markers->node_matrix));
		markers->node_matrix.scale = 1.0f;
		markers->node_matrix.forward.i = 1.0f;
		markers->node_matrix.left.j = 1.0f;
		markers->node_matrix.up.k = 1.0f;
		markers->matrix = world;
		markers->scale = 0.0f;
		if (!marker_name)
			result = 1;
	}
	return result;
}

/* K effect_fill_location_indices @retail 0x17b750 and
effect_clear_particle_system_slots @retail 0x178ad0 */
static void effect_halo2_clear_lists(
	struct effect_halo2 *effect)
{
	long i;

	for (i = 0; i < EFFECT_HALO2_LOCATION_LIMIT; i++)
		effect->location_indices[i] = NONE;
	for (i = 0; i < EFFECT_HALO2_PARTICLE_SYSTEM_SLOT_LIMIT; i++)
	{
		effect->particle_system_slots[i].definition_address = 0;
		effect->particle_system_slots[i].particle_system_index = NONE;
	}
}

/* K effect_delete_locations @retail 0x1773a0 */
static void effect_halo2_delete_locations(
	struct effect_halo2 *effect)
{
	long i;

	for (i = 0; i < EFFECT_HALO2_LOCATION_LIMIT; i++)
	{
		long index = effect->location_indices[i];

		while (index != NONE)
		{
			struct effect_location_halo2 *location = data_halo2_datum_get(main_halo2_storage.effect_locations, index);
			long next = location ? location->next_index : NONE;

			data_halo2_datum_delete(main_halo2_storage.effect_locations, index);
			index = next;
		}
		effect->location_indices[i] = NONE;
	}
}

/* K effect_location_next @retail 0x17ae50 */
static struct effect_location_halo2 *effect_halo2_location_next(
	long *location_index,
	short location_mode)
{
	while (*location_index != NONE)
	{
		struct effect_location_halo2 *location = data_halo2_datum_get(main_halo2_storage.effect_locations, *location_index);
		boolean on_first_person;

		if (!location)
		{
			*location_index = NONE;
			break;
		}
		*location_index = location->next_index;
		if (location_mode == _effect_location_halo2_any)
			return location;
		on_first_person = location->node_index != NONE && (location->node_index & EFFECTS_HALO2_NODE_IS_FIRST_PERSON);
		if (on_first_person == (location_mode == _effect_location_halo2_first_person))
			return location;
	}
	return NULL;
}

/* K effect_add_location @retail 0x1785c0 (no sky) */
static long effect_halo2_add_location(
	struct object_marker_halo2 const *marker,
	struct effect_halo2 *effect,
	short location_index)
{
	long index = data_halo2_datum_new(main_halo2_storage.effect_locations);
	struct effect_location_halo2 *location;

	if (index == NONE || !(location = data_halo2_datum_get(main_halo2_storage.effect_locations, index)))
		return NONE;
	/* (ours: K keeps the marker's node and its place on it; no node is
	followed yet, so the place in the world is kept) */
	location->node_index = NONE;
	location->matrix = marker->matrix;
	location->next_index = effect->location_indices[location_index];
	effect->location_indices[location_index] = index;
	return index;
}

/* K effect_marker_get_node_transform @retail 0x1786f0: a supplied marker
in the world (ours: the node isn't followed) */
static void effect_halo2_marker_transform(
	struct effect_marker_halo2 const *marker,
	struct object_marker_halo2 *out)
{
	real_vector3d any_up = { { 0.0f, 0.0f, 1.0f } };
	real length;

	out->node_index = NONE;
	out->scale = 1.0f;
	memset(&out->matrix, 0, sizeof(out->matrix));
	out->matrix.scale = 1.0f;
	out->matrix.forward = marker->forward;
	if (fabsf(marker->forward.k) > 0.99f)
	{
		any_up.i = 1.0f;
		any_up.k = 0.0f;
	}
	transform_halo2_cross(&any_up, &marker->forward, &out->matrix.left);
	length = sqrtf(out->matrix.left.i * out->matrix.left.i + out->matrix.left.j * out->matrix.left.j +
		out->matrix.left.k * out->matrix.left.k);
	if (length > 0.0f)
	{
		out->matrix.left.i /= length;
		out->matrix.left.j /= length;
		out->matrix.left.k /= length;
	}
	transform_halo2_cross(&marker->forward, &out->matrix.left, &out->matrix.up);
	out->matrix.position = marker->position;
	out->node_matrix = out->matrix;
}

/* K effect_create_locations @retail 0x178360 (no first person) */
static void effect_halo2_create_locations(
	struct effect_halo2 *effect,
	long object_index,
	struct effect_marker_halo2 const *markers,
	long marker_count)
{
	struct effect_definition_halo2 *definition = effect_halo2_definition(effect->tag_index);
	long any = string_id_halo2_resolve(_halo2_string_id_any);
	long given_at_start = string_id_halo2_resolve(_halo2_marker_effect_given_at_start);
	long node_zero = string_id_halo2_resolve(_halo2_marker_effect_node_zero_fallback);
	long default_marker_index = NONE;
	long location_index, i;

	effect_halo2_delete_locations(effect);
	for (i = 0; i < marker_count; i++)
	{
		if (markers[i].name == any)
		{
			default_marker_index = i;
			break;
		}
	}
	for (location_index = 0; definition && location_index < definition->locations.count &&
		location_index < EFFECT_HALO2_LOCATION_LIMIT; location_index++)
	{
		struct object_marker_halo2 found[EFFECT_HALO2_MARKERS_PER_LOCATION_LIMIT];
		long name = effect_halo2_location_name(definition, location_index);
		long count = 0, marker_index = NONE;

		if (name == given_at_start)
			name = effect->marker_name;
		if (!name)
			continue;
		for (i = 0; i < marker_count; i++)
		{
			if (markers[i].name == name)
			{
				marker_index = i;
				break;
			}
		}
		if (marker_index != NONE)
		{
			effect_halo2_marker_transform(&markers[marker_index], found);
			count = 1;
		}
		else
		{
			if (object_index != NONE)
			{
				count = effect_halo2_object_find_markers(object_index, name, found, EFFECT_HALO2_MARKERS_PER_LOCATION_LIMIT);
				if (count == 0 && name == node_zero)
					count = 1;
			}
			if (count == 0 && default_marker_index != NONE)
			{
				effect_halo2_marker_transform(&markers[default_marker_index], found);
				count = 1;
			}
		}
		for (i = 0; i < count; i++)
		{
			if (effect_halo2_add_location(&found[i], effect, (short)location_index) == NONE)
				break;
		}
	}
}

/* K effect_update_location @retail 0x1789f0 */
static boolean effect_halo2_update_location(
	struct effect_halo2 *effect)
{
	struct effect_definition_halo2 *definition = effect_halo2_definition(effect->tag_index);
	struct effect_location_halo2 *location = NULL;
	long i;

	for (i = 0; definition && i < definition->locations.count && i < EFFECT_HALO2_LOCATION_LIMIT; i++)
	{
		long index = effect->location_indices[i];

		if (index != NONE)
		{
			location = effect_halo2_location_next(&index, _effect_location_halo2_third_person);
			break;
		}
	}
	effect->location.bsp_index = cache_files_halo2_loaded_structure_index();
	effect->location.leaf_index = NONE;
	effect->location.cluster_index = NONE;
	if (location)
		object_halo2_location_for_point(&location->matrix.position, &effect->location.leaf_index, &effect->location.cluster_index);
	return effect->location.cluster_index != NONE;
}

/* K particle_system_link @retail 0x175070 */
static void particle_system_halo2_link(
	long index,
	long *first_index,
	long *last_index)
{
	struct particle_system_halo2 *system = particle_system_halo2_get(index);
	struct particle_system_halo2 *last = *last_index != NONE ? particle_system_halo2_get(*last_index) : NULL;

	system->next_index = NONE;
	if (*first_index == NONE)
		*first_index = index;
	if (last)
	{
		last->next_index = index;
		system->previous_index = *last_index;
	}
	else
	{
		system->previous_index = NONE;
	}
	*last_index = index;
}

/* K particle_system_unlink @retail 0x175100 */
static void particle_system_halo2_unlink(
	long index,
	long *first_index,
	long *last_index)
{
	struct particle_system_halo2 *system = particle_system_halo2_get(index);
	struct particle_system_halo2 *next, *previous;

	if (!system)
		return;
	if (system->next_index != NONE && (next = particle_system_halo2_get(system->next_index)) != NULL)
		next->previous_index = system->previous_index;
	if (system->previous_index != NONE && (previous = particle_system_halo2_get(system->previous_index)) != NULL)
		previous->next_index = system->next_index;
	if (*first_index == index)
		*first_index = system->next_index;
	if (*last_index == index)
		*last_index = system->previous_index;
	system->next_index = NONE;
	system->previous_index = NONE;
}

/* K effect_remove_particle_system_slot @retail 0x178b80 */
static void effect_halo2_remove_slot(
	struct effect_halo2 *effect,
	long particle_system_index)
{
	long i;

	for (i = 0; i < EFFECT_HALO2_PARTICLE_SYSTEM_SLOT_LIMIT; i++)
	{
		if (effect->particle_system_slots[i].particle_system_index == particle_system_index)
		{
			effect->particle_system_slots[i].particle_system_index = NONE;
			effect->particle_system_slots[i].definition_address = 0;
			return;
		}
	}
}

/* K particle_system_destroy_tree @retail (particle_simulation_and_rendering.cpp) */
static void particle_system_halo2_destroy_tree(
	long index)
{
	struct particle_system_halo2 *system = particle_system_halo2_get(index);
	long child;

	if (!system)
		return;
	child = system->first_child_index;
	while (child != NONE)
	{
		struct particle_system_halo2 *record = particle_system_halo2_get(child);
		long next = record ? record->next_index : NONE;

		particle_system_halo2_unlink(child, &system->first_child_index, &system->last_child_index);
		particle_system_halo2_destroy_tree(child);
		child = next;
	}
	if (system->effect_index != NONE && cache_files_halo2_tag_is_group(system->tag_index, EFFECT_HALO2_GROUP_TAG))
	{
		struct effect_halo2 *effect = effect_halo2_get(system->effect_index);

		if (effect)
			effect_halo2_remove_slot(effect, index);
	}
	data_halo2_datum_delete(main_halo2_storage.particle_systems, index);
	effects_halo2_counts.particle_systems_deleted++;
}

/* K effect_delete_particle_systems @retail 0x177460 */
static void effect_halo2_delete_particle_systems(
	struct effect_halo2 *effect)
{
	long index = effect->last_particle_system_index;

	while (index != NONE)
	{
		struct particle_system_halo2 *system = particle_system_halo2_get(index);
		long previous = system ? system->previous_index : NONE;

		particle_system_halo2_unlink(index, &effect->first_particle_system_index, &effect->last_particle_system_index);
		particle_system_halo2_destroy_tree(index);
		index = previous;
	}
	effect->first_particle_system_index = NONE;
	effect->last_particle_system_index = NONE;
	effect_halo2_clear_lists(effect);
}

/* K effect_release @retail 0x1774f0 (no looping sound or liquids yet) */
static void effect_halo2_release(
	long effect_index)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);

	if (!effect)
		return;
	effect_halo2_delete_locations(effect);
	effect_halo2_delete_particle_systems(effect);
	if (effects_halo2_tracing())
		platform_log("effect release tick %ld effect %ld", effects_halo2_tick(), effect_index & 0xFFFF);
	data_halo2_datum_delete(main_halo2_storage.effects, effect_index);
	effects_halo2_counts.effects_released++;
}

/* K effect_finish @retail 0x177610: TRUE if it's gone at once */
static boolean effect_halo2_finish(
	long effect_index)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);
	long index;

	if (!effect)
		return TRUE;
	if (effect->first_particle_system_index == NONE)
	{
		effect_halo2_release(effect_index);
		return TRUE;
	}
	for (index = effect->last_particle_system_index; index != NONE;)
	{
		struct particle_system_halo2 *system = particle_system_halo2_get(index);

		if (!system)
			break;
		system->flags &= (unsigned short)~(1U << _particle_system_halo2_is_emitting_bit);
		index = system->previous_index;
	}
	EFFECT_HALO2_SET(effect, _effect_halo2_is_stopped_bit, TRUE);
	EFFECT_HALO2_SET(effect, _effect_halo2_is_finishing_bit, TRUE);
	return FALSE;
}

/* K effect_switch_particle_systems @retail 0x17add0 */
static void effect_halo2_switch_particle_systems(
	struct effect_halo2 *effect)
{
	long index = effect->first_particle_system_index;

	while (index != NONE)
	{
		struct particle_system_halo2 *system = particle_system_halo2_get(index);

		if (!system)
			break;
		if (system->event_index == effect->event_index)
		{
			system->flags |= 1U << _particle_system_halo2_is_emitting_bit;
			system->normalized_age = 0.0f;
			system->inverse_lifetime = effect->event_phase_duration > 0.0f ? 1.0f / effect->event_phase_duration :
				EFFECTS_HALO2_DEFAULT_INVERSE_LIFETIME;
		}
		else if (system->event_index == effect->previous_event_index)
		{
			system->flags &= (unsigned short)~(1U << _particle_system_halo2_is_emitting_bit);
		}
		index = system->next_index;
	}
}

/* K effect_start_event @retail 0x1782a0 */
static void effect_halo2_start_event(
	long effect_index,
	short event_index)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);
	struct effect_definition_halo2 *definition = effect ? effect_halo2_definition(effect->tag_index) : NULL;
	struct effect_event_halo2 *event;

	if (!definition || event_index < 0 || event_index >= definition->events.count ||
		!(event = effect_halo2_event(definition, event_index)))
	{
		return;
	}
	EFFECT_HALO2_SET(effect, _effect_halo2_is_event_active_bit, FALSE);
	effect->event_index = event_index;
	effect->event_elapsed_time = 0.0f;
	if (event->delay.lower == event->delay.upper)
		effect->event_phase_duration = event->delay.lower;
	else
		effect->event_phase_duration = effect_halo2_random_between(effect_halo2_random_stream(effect->tag_index),
			event->delay.lower, event->delay.upper);
	effect_halo2_switch_particle_systems(effect);
}

/* K effect_start @retail 0x177310 (no looping sound yet) */
static void effect_halo2_start(
	long effect_index)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);

	if (!effect)
		return;
	EFFECT_HALO2_SET(effect, _effect_halo2_is_stopped_bit, FALSE);
	effect_halo2_start_event(effect_index, EFFECTS_HALO2_FIRST_EVENT);
}

/* K effect_particle_mode_is_allowed: the biped mode */
static boolean effect_halo2_biped_mode_allowed(
	struct effect_halo2 const *effect,
	short mode)
{
	return EFFECT_HALO2_TEST(effect, _effect_halo2_uses_dead_biped_parts_bit) ?
		mode != _effect_biped_mode_halo2_not_dead : mode != _effect_biped_mode_halo2_only_dead;
}

/* K particle_system_create @retail 0x173fd0 (the prt3 and PRTM tags) */
static long particle_system_halo2_create(
	struct effect_particle_system_definition_halo2 const *definition,
	long effect_index,
	long source_tag_index,
	short definition_index,
	long event_index)
{
	struct effect_halo2 *effect = effect_index != NONE ? effect_halo2_get(effect_index) : NULL;
	struct particle_system_halo2 *system;
	unsigned int *seeds = main_halo2_storage.random;
	long index, i;

	if ((definition->flags & (1U << _effect_particle_system_halo2_is_disabled_bit)) || definition->particle_tag_index == NONE ||
		!(cache_files_halo2_tag_is_group(definition->particle_tag_index, PARTICLE_HALO2_GROUP_TAG) ||
		cache_files_halo2_tag_is_group(definition->particle_tag_index, PARTICLE_MODEL_HALO2_GROUP_TAG)) ||
		definition->emitters.count <= 0)
	{
		return NONE;
	}
	if (effect)
	{
		for (i = 0; i < EFFECT_HALO2_PARTICLE_SYSTEM_SLOT_LIMIT; i++)
			if (effect->particle_system_slots[i].particle_system_index == NONE && !effect->particle_system_slots[i].definition_address)
				break;
		if (i == EFFECT_HALO2_PARTICLE_SYSTEM_SLOT_LIMIT)
			return NONE;
	}
	index = data_halo2_datum_new(main_halo2_storage.particle_systems);
	if (index == NONE || !(system = particle_system_halo2_get(index)))
		return NONE;
	system->flags = (1U << _particle_system_halo2_is_emitting_bit) | (1U << _particle_system_halo2_simulates_particles_bit);
	if (definition->flags & (1U << _effect_particle_system_halo2_stops_on_first_expiry_bit))
		system->flags |= 1U << _particle_system_halo2_stops_on_first_expiry_bit;
	if (definition->flags & (1U << _effect_particle_system_halo2_persists_offscreen_bit))
		system->flags |= 1U << _particle_system_halo2_persists_offscreen_bit;
	if (definition->flags & (1U << _effect_particle_system_halo2_recycles_particles_bit))
		system->flags |= 1U << _particle_system_halo2_recycles_particles_bit;
	for (i = 0; i < 2; i++)
		system->random[i] = seeds ? effect_halo2_random_real(&seeds[1]) : 0.0f;
	system->tag_index = source_tag_index;
	system->effect_index = effect_index;
	system->next_index = NONE;
	system->previous_index = NONE;
	system->first_location_index = NONE;
	system->last_location_index = NONE;
	system->definition_index = (unsigned short)definition_index;
	system->event_index = event_index;
	system->first_child_index = NONE;
	system->last_child_index = NONE;
	system->parent = 0;
	system->parent_particle_index = NONE;
	system->color = EFFECTS_HALO2_DEFAULT_COLOR;
	if (effect)
	{
		system->location = effect->location;
		for (i = 0; i < EFFECT_HALO2_PARTICLE_SYSTEM_SLOT_LIMIT; i++)
		{
			if (effect->particle_system_slots[i].particle_system_index == NONE && !effect->particle_system_slots[i].definition_address)
			{
				effect->particle_system_slots[i].particle_system_index = index;
				effect->particle_system_slots[i].definition_address = (long)xbox_address(definition);
				break;
			}
		}
	}
	effects_halo2_counts.particle_systems_created++;
	return index;
}

/* K effect_emit_particle_system: an emission step of a system at its
locations (ours: the step is kept, the emitters come with the particle
step) */
static void effect_halo2_emit_particle_system(
	struct particle_system_halo2 *system,
	real elapsed_seconds,
	real step_seconds)
{
	(void)elapsed_seconds;
	(void)step_seconds;
	system->flags |= 1U << _particle_system_halo2_has_current_emission_bit;
	effects_halo2_counts.emission_steps++;
}

/* K effect_create_particle_system @retail 0x178eb0 (no water test yet) */
static struct particle_system_halo2 *effect_halo2_create_particle_system(
	long effect_index,
	struct effect_event_halo2 *event,
	long definition_index)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);
	struct effect_particle_system_definition_halo2 *definition =
		TAG_BLOCK_HALO2_GET(&event->particle_systems, definition_index, struct effect_particle_system_definition_halo2);
	struct particle_system_halo2 *system;
	long location_index, system_index;

	if (!definition || definition->location_index == NONE || definition->location_index < 0 ||
		definition->location_index >= EFFECT_HALO2_LOCATION_LIMIT)
	{
		return NULL;
	}
	location_index = effect->location_indices[definition->location_index];
	if (!effect_halo2_location_next(&location_index, (short)definition->location_mode))
		return NULL;
	system_index = particle_system_halo2_create(definition, effect_index, effect->tag_index, (short)definition_index,
		effect->event_index);
	if (system_index == NONE || !(system = particle_system_halo2_get(system_index)))
		return NULL;
	system->flags |= 1U << _particle_system_halo2_is_emitting_bit;
	system->normalized_age = 0.0f;
	system->inverse_lifetime = effect->event_phase_duration > 0.0f ? 1.0f / effect->event_phase_duration :
		EFFECTS_HALO2_DEFAULT_INVERSE_LIFETIME;
	particle_system_halo2_link(system_index, &effect->first_particle_system_index, &effect->last_particle_system_index);
	system->source_location_index = definition->location_index;
	if (effects_halo2_tracing())
		platform_log("effect system tick %ld effect %ld event %d system %ld %s", effects_halo2_tick(), effect_index & 0xFFFF,
			effect->event_index, definition_index, cache_files_halo2_tag_name(definition->particle_tag_index));
	effect_halo2_emit_particle_system(system, 0.0f, 0.0f);
	return system;
}

/* K effect_emit_event_particles @retail 0x179020 (one local user, third
person) */
static void effect_halo2_emit_event_particles(
	long effect_index,
	real elapsed_seconds,
	real step_seconds)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);
	struct effect_definition_halo2 *definition = effect_halo2_definition(effect->tag_index);
	struct effect_event_halo2 *event = definition ? effect_halo2_event(definition, effect->event_index) : NULL;
	long i, j;

	for (i = 0; event && i < event->particle_systems.count; i++)
	{
		struct effect_particle_system_definition_halo2 *system_definition =
			TAG_BLOCK_HALO2_GET(&event->particle_systems, i, struct effect_particle_system_definition_halo2);
		struct particle_system_halo2 *system = NULL;

		if (!system_definition || !effect_halo2_biped_mode_allowed(effect, system_definition->create_in_mode) ||
			system_definition->location_mode == _effect_location_halo2_first_person)
		{
			continue;
		}
		for (j = 0; j < EFFECT_HALO2_PARTICLE_SYSTEM_SLOT_LIMIT; j++)
		{
			if ((unsigned long)effect->particle_system_slots[j].definition_address == xbox_address(system_definition))
			{
				system = particle_system_halo2_get(effect->particle_system_slots[j].particle_system_index);
				break;
			}
		}
		if (system || (system = effect_halo2_create_particle_system(effect_index, event, i)) != NULL)
		{
			if (system_definition->location_index != NONE)
				effect_halo2_emit_particle_system(system, elapsed_seconds, step_seconds);
		}
	}
}

/* K effect_create_part (effect_instances.cpp): a part at a location */
static void effect_halo2_create_part(
	struct effect_halo2 *effect,
	long effect_index,
	struct effect_part_halo2 const *part,
	real_point3d const *point,
	real_vector3d const *forward,
	real scale)
{
	if (part->type.group_tag == SOUND_EFFECT_PART_HALO2_GROUP_TAG)
	{
		/* K: sound_play_on_node for an attached sound, else
		sound_play_at_position; both at the point here */
		long sound_index = sound_halo2_play_at_position(part->type.index,
			!(part->flags & (1U << _effect_part_halo2_is_detached_bit)) ? effect->object_index : NONE, point, forward, scale);

		effects_halo2_counts.sounds_started++;
		if (effects_halo2_tracing())
			platform_log("effect part tick %ld effect %ld event %d sound %s at %.3f %.3f %.3f%s", effects_halo2_tick(),
				effect_index & 0xFFFF, effect->event_index, cache_files_halo2_tag_name(part->type.index), point->x, point->y,
				point->z, sound_index == NONE ? " (not played)" : "");
	}
	else
	{
		effects_halo2_counts.parts_waiting++;
		if (effects_halo2_tracing())
			platform_log("effect part tick %ld effect %ld event %d waiting %s", effects_halo2_tick(), effect_index & 0xFFFF,
				effect->event_index, cache_files_halo2_tag_name(part->type.index));
	}
	effects_halo2_counts.parts_started++;
}

/* K effect_create_event_parts @retail 0x17a380 (no free-space search or
water test yet) */
static void effect_halo2_create_event_parts(
	long effect_index)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);
	struct effect_definition_halo2 *definition = effect_halo2_definition(effect->tag_index);
	struct effect_event_halo2 *event = definition ? effect_halo2_event(definition, effect->event_index) : NULL;
	long i;

	for (i = 0; event && i < event->parts.count; i++)
	{
		struct effect_part_halo2 const *part = TAG_BLOCK_HALO2_GET(&event->parts, i, struct effect_part_halo2);
		long next_index;
		struct effect_location_halo2 *location;

		if (!part || part->location < 0 || part->location >= definition->locations.count ||
			part->location >= EFFECT_HALO2_LOCATION_LIMIT || part->type.index == NONE ||
			!effect_halo2_biped_mode_allowed(effect, part->create_in_mode))
		{
			continue;
		}
		next_index = effect->location_indices[part->location];
		while ((location = effect_halo2_location_next(&next_index, _effect_location_halo2_third_person)) != NULL)
		{
			real_point3d point = location->matrix.position;
			real_vector3d forward = location->matrix.forward;
			real scale = 1.0f;

			if (part->flags & (1U << _effect_part_halo2_faces_down_bit))
			{
				forward.i = 0.0f;
				forward.j = 0.0f;
				forward.k = -1.0f;
			}
			if (part->create_in == _effect_placement_halo2_nowhere)
				continue;
			if (part->a_scales & (1UL << _effect_scales_halo2_part_bit))
				scale = effect->scale_a;
			if (part->b_scales & (1UL << _effect_scales_halo2_part_bit))
				scale = effect->scale_b * scale;
			if (!EFFECT_HALO2_TEST(effect, _effect_halo2_suppresses_object_parts_bit) ||
				part->base_group_tag != OBJECT_DEFINITION_HALO2_GROUP_TAG)
			{
				effect_halo2_create_part(effect, effect_index, part, &point, &forward, scale);
			}
		}
	}
}

/* K effect_choose_next_event @retail 0x179190 */
static long effect_halo2_choose_next_event(
	struct effect_halo2 *effect)
{
	struct effect_definition_halo2 *definition = effect_halo2_definition(effect->tag_index);
	long restart_index = definition->restart_event_index;
	long last_index = definition->events.count - 1;
	long event_index = effect->event_index;
	boolean loops = EFFECT_HALO2_TEST(effect, _effect_halo2_uses_object_functions_bit) ||
		EFFECT_HALO2_TEST(effect, _effect_halo2_is_sustained_bit);
	long skipped = 0;

	if (loops && restart_index == NONE)
		restart_index = EFFECTS_HALO2_FIRST_EVENT;
	for (;;)
	{
		struct effect_event_halo2 *event;

		if (loops && event_index == last_index && restart_index != NONE)
			event_index = restart_index;
		else
			event_index++;
		if (event_index >= definition->events.count || !(event = effect_halo2_event(definition, event_index)))
			break;
		if (!(event->skip_chance > 0.0f))
			break;
		if (!(effect_halo2_random_real(effect_halo2_random_stream(effect->tag_index)) < event->skip_chance))
			break;
		if (++skipped >= EFFECTS_HALO2_SKIP_LIMIT)
			return definition->events.count;
	}
	return event_index;
}

/* K effect_advance_events @retail 0x1792b0 (no accelerations yet): TRUE
if the effect is gone */
static boolean effect_halo2_advance_events(
	long effect_index,
	real dt)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);
	struct effect_definition_halo2 *definition = effect_halo2_definition(effect->tag_index);
	long iterations = 0;

	if (EFFECT_HALO2_TEST(effect, _effect_halo2_is_finishing_bit))
		return FALSE;
	while (dt >= 0.0f)
	{
		real remaining, start, step;
		boolean finished;

		if (EFFECT_HALO2_TEST(effect, _effect_halo2_is_stopped_bit) || iterations >= EFFECTS_HALO2_STEP_LIMIT)
			break;
		remaining = effect->event_phase_duration - effect->event_elapsed_time;
		start = effect->event_elapsed_time;
		step = remaining > dt ? dt : remaining;
		if (dt >= remaining)
		{
			finished = TRUE;
			effect->event_elapsed_time = effect->event_phase_duration;
			dt -= remaining;
		}
		else
		{
			finished = FALSE;
			effect->event_elapsed_time += dt;
			dt = EFFECTS_HALO2_TIME_CONSUMED;
		}
		if (EFFECT_HALO2_TEST(effect, _effect_halo2_is_event_active_bit))
		{
			if (!EFFECT_HALO2_TEST(effect, _effect_halo2_is_hidden_bit))
				effect_halo2_emit_event_particles(effect_index, start, step);
			if (finished)
			{
				long event_index = effect_halo2_choose_next_event(effect);

				if (event_index >= definition->events.count)
				{
					if (effect_halo2_finish(effect_index))
						return TRUE;
					break;
				}
				effect_halo2_start_event(effect_index, (short)event_index);
			}
		}
		else if (finished)
		{
			struct effect_event_halo2 *event = effect_halo2_event(definition, effect->event_index);

			EFFECT_HALO2_SET(effect, _effect_halo2_is_event_active_bit, TRUE);
			effect->event_elapsed_time = 0.0f;
			effect->unknown68 = -1.0f;
			if (!event)
				effect->event_phase_duration = 0.0f;
			else if (event->duration.lower == event->duration.upper)
				effect->event_phase_duration = event->duration.lower;
			else
				effect->event_phase_duration = effect_halo2_random_between(effect_halo2_random_stream(effect->tag_index),
					event->duration.lower, event->duration.upper);
			effects_halo2_counts.events_started++;
			if (effects_halo2_tracing())
				platform_log("effect event tick %ld effect %ld event %d active for %.4f", effects_halo2_tick(),
					effect_index & 0xFFFF, effect->event_index, effect->event_phase_duration);
			if (!EFFECT_HALO2_TEST(effect, _effect_halo2_is_hidden_bit))
				effect_halo2_create_event_parts(effect_index);
			effect_halo2_switch_particle_systems(effect);
			effect->previous_event_index = effect->event_index;
		}
		iterations++;
	}
	EFFECT_HALO2_SET(effect, _effect_halo2_is_sustained_bit, FALSE);
	return FALSE;
}

/* K effect_update_from_object @retail 0x1794e0 (no object functions or
colors yet): TRUE if the effect is gone */
static boolean effect_halo2_update_from_object(
	long effect_index)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);
	struct object_halo2 const *root;

	if (effect->object_index == NONE)
		return FALSE;
	if (!object_halo2_get(effect->object_index))
	{
		effect_halo2_release(effect_index);
		return TRUE;
	}
	root = object_halo2_get(effect->object_index);
	while (root && root->parent_index != NONE)
		root = object_halo2_get(root->parent_index);
	if (root && root->cluster_index != NONE)
	{
		effect->velocity = root->linear_velocity;
		effect->location.leaf_index = root->leaf_index;
		effect->location.cluster_index = root->cluster_index;
		effect->location.bsp_index = root->location_bsp_index;
	}
	else
	{
		effect->location.leaf_index = NONE;
		effect->location.cluster_index = NONE;
		effect->location.bsp_index = cache_files_halo2_loaded_structure_index();
	}
	return FALSE;
}

/* K effect_hide_or_end_unseen @retail 0x179730 (ours: every located
effect is seen until the views keep their clusters) */
static boolean effect_halo2_hide_or_end_unseen(
	long effect_index)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);
	boolean hidden = effect->location.cluster_index == NONE;

	if (hidden != (boolean)EFFECT_HALO2_TEST(effect, _effect_halo2_is_hidden_bit))
	{
		EFFECT_HALO2_SET(effect, _effect_halo2_is_hidden_bit, hidden);
		if (hidden && !EFFECT_HALO2_TEST(effect, _effect_halo2_uses_object_functions_bit) &&
			!EFFECT_HALO2_TEST(effect, _effect_halo2_is_sustained_bit) && effect_halo2_finish(effect_index))
		{
			return TRUE;
		}
	}
	return FALSE;
}

/* K effect_delete_if_finished @retail 0x179810 */
static boolean effect_halo2_delete_if_finished(
	long effect_index)
{
	struct effect_halo2 *effect = effect_halo2_get(effect_index);

	if (EFFECT_HALO2_TEST(effect, _effect_halo2_is_finishing_bit) && effect->first_particle_system_index == NONE)
	{
		effect_halo2_release(effect_index);
		return TRUE;
	}
	return FALSE;
}

/* K effect_advance_single @retail 0x179850 */
static void effect_halo2_advance_single(
	long effect_index,
	real dt)
{
	if (!effect_halo2_update_from_object(effect_index) && !effect_halo2_hide_or_end_unseen(effect_index) &&
		!effect_halo2_delete_if_finished(effect_index))
	{
		effect_halo2_advance_events(effect_index, dt);
	}
}

/* K effects_delete_one_cosmetic @retail 0x178060 */
static boolean effects_halo2_delete_one_cosmetic(
	void)
{
	struct data_halo2_iterator iterator;
	struct effect_halo2 *effect;

	data_halo2_iterator_new(&iterator, main_halo2_storage.effects);
	while ((effect = data_halo2_iterator_next(&iterator)) != NULL)
	{
		struct effect_definition_halo2 *definition = effect_halo2_definition(effect->tag_index);

		if (!definition || !(definition->flags & (1UL << _effect_definition_halo2_is_deterministic_bit)))
		{
			effect_halo2_release(iterator.datum_index);
			return TRUE;
		}
	}
	return FALSE;
}

/* K effect_allocate_and_start_first_event @retail 0x178120 */
static long effect_halo2_allocate(
	long tag_index,
	struct effect_owner_halo2 const *owner,
	boolean force)
{
	struct effect_definition_halo2 *definition = effect_halo2_definition(tag_index);
	boolean deterministic;
	struct effect_halo2 *effect;
	long effect_index;

	if (!definition || !main_halo2_storage.effects)
		return NONE;
	deterministic = (definition->flags & (1UL << _effect_definition_halo2_is_deterministic_bit)) != 0;
	if ((!force && deterministic) || definition->events.count <= 0)
		return NONE;
	effect_index = data_halo2_datum_new(main_halo2_storage.effects);
	if (effect_index == NONE && deterministic && effects_halo2_delete_one_cosmetic())
		effect_index = data_halo2_datum_new(main_halo2_storage.effects);
	if (effect_index == NONE || !(effect = effect_halo2_get(effect_index)))
		return NONE;
	effect->tag_index = tag_index;
	if (owner)
	{
		effect->owner = *owner;
	}
	else
	{
		effect->owner.player_index = NONE;
		effect->owner.object_index = NONE;
		effect->owner.team = NONE;
	}
	effect_halo2_clear_lists(effect);
	effect->looping_sound_index = NONE;
	effect->object_index = NONE;
	effect->weapon_view_index = NONE;
	effect->flags = 0;
	effect->first_particle_system_index = NONE;
	effect->last_particle_system_index = NONE;
	effect->light_color = EFFECTS_HALO2_DEFAULT_COLOR;
	effect->surface_color = EFFECTS_HALO2_DEFAULT_COLOR;
	effect->previous_event_index = NONE;
	effect->spawn_half_width = 0.0f;
	effect->spawn_half_height = 0.0f;
	effect_halo2_start_event(effect_index, EFFECTS_HALO2_FIRST_EVENT);
	return effect_index;
}

/* K effect_new_from_parameters @retail 0x175fa0 (forced or in range; no
large-match suppression, light colors or spawn area yet) */
static long effect_halo2_new(
	long tag_index,
	struct effect_owner_halo2 const *owner,
	long object_index,
	boolean attached,
	real scale_a,
	real scale_b,
	struct effect_marker_halo2 const *markers,
	long marker_count,
	boolean force)
{
	struct effect_definition_halo2 *definition = effect_halo2_definition(tag_index);
	long effect_index = effect_halo2_allocate(tag_index, owner, force);
	struct effect_halo2 *effect;

	if (effect_index == NONE || !(effect = effect_halo2_get(effect_index)))
	{
		effects_halo2_counts.effects_failed++;
		return NONE;
	}
	effects_halo2_counts.effects_created++;
	effect->marker_name = 0;
	if (attached)
	{
		if (object_halo2_get(object_index))
			effect->object_index = object_index;
		EFFECT_HALO2_SET(effect, _effect_halo2_is_attached_bit, TRUE);
	}
	else
	{
		effect->object_index = NONE;
		effect->velocity.i = effect->velocity.j = effect->velocity.k = 0.0f;
	}
	effect->scale_a = scale_a;
	effect->scale_b = scale_b;
	effect->tint_color.x = effect->tint_color.y = effect->tint_color.z = 1.0f;
	effect->direction.j = 0.0f;
	effect->direction.k = 0.0f;
	effect_halo2_clear_lists(effect);
	effect_halo2_create_locations(effect, effect->object_index, markers, marker_count);
	if (!attached)
		effect_halo2_update_location(effect);
	if (effects_halo2_tracing())
		platform_log("effect new tick %ld effect %ld %s object %ld scales %.3f %.3f", effects_halo2_tick(),
			effect_index & 0xFFFF, cache_files_halo2_tag_name(tag_index), object_index == NONE ? -1L : (object_index & 0xFFFF),
			scale_a, scale_b);
	effect_halo2_start(effect_index);
	if ((definition->flags & (1UL << _effect_definition_halo2_advances_on_creation_bit)) &&
		!EFFECT_HALO2_TEST(effect, _effect_halo2_uses_object_functions_bit) &&
		!EFFECT_HALO2_TEST(effect, _effect_halo2_is_sustained_bit))
	{
		effect_halo2_advance_single(effect_index, EFFECTS_HALO2_INITIAL_STEP_SECONDS);
	}
	else
	{
		effect_halo2_advance_single(effect_index, 0.0f);
	}
	return effect_halo2_get(effect_index) ? effect_index : NONE;
}

/* K particle_system_advance_tree (particle_simulation_and_rendering.cpp;
no particles or children yet): FALSE when the system is done */
static boolean particle_system_halo2_advance(
	struct particle_system_halo2 *system,
	real dt)
{
	(void)dt;
	if (system->flags & (1U << _particle_system_halo2_has_current_emission_bit))
		system->flags |= 1U << _particle_system_halo2_has_previous_emission_bit;
	else
		system->flags &= (unsigned short)~(1U << _particle_system_halo2_has_previous_emission_bit);
	system->flags &= (unsigned short)~(1U << _particle_system_halo2_has_current_emission_bit);
	system->flags &= (unsigned short)~(1U << _particle_system_halo2_is_emitting_bit);
	return system->first_child_index != NONE || (system->flags & (1U << _particle_system_halo2_has_previous_emission_bit));
}

/* ---------- public code */

void effects_halo2_map_begin(
	void)
{
	struct data_halo2_array *arrays[] = { main_halo2_storage.effects, main_halo2_storage.effect_locations,
		main_halo2_storage.particle_systems, main_halo2_storage.particles, main_halo2_storage.particle_emitters,
		main_halo2_storage.particle_locations };
	long i;

	for (i = 0; i < (long)(sizeof(arrays) / sizeof(arrays[0])); i++)
	{
		if (arrays[i])
			data_halo2_make_valid(arrays[i]);
	}
}

void effects_halo2_map_end(
	void)
{
	effects_halo2_delete_all();
}

void effects_halo2_advance_tick(
	void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();
	struct data_halo2_iterator iterator;

	if (!main_halo2_storage.effects || !time)
		return;
	data_halo2_iterator_new(&iterator, main_halo2_storage.effects);
	while (data_halo2_iterator_next(&iterator))
	{
		long effect_index = iterator.datum_index;

		if (!effect_halo2_update_from_object(effect_index) && !effect_halo2_hide_or_end_unseen(effect_index) &&
			!effect_halo2_delete_if_finished(effect_index))
		{
			effect_halo2_advance_events(effect_index, time->seconds_per_tick);
		}
	}
}

/* K effects_advance_frame @retail 0x176f60 with
particle_systems_advance_roots @retail 0x174990 (the systems follow
nothing yet) */
void effects_halo2_advance_frame(
	real seconds)
{
	struct data_halo2_iterator iterator;
	struct particle_system_halo2 *system;

	if (!main_halo2_storage.particle_systems)
		return;
	data_halo2_iterator_new(&iterator, main_halo2_storage.particle_systems);
	while ((system = data_halo2_iterator_next(&iterator)) != NULL)
	{
		long index = iterator.datum_index;

		system->normalized_age += seconds * system->inverse_lifetime;
		if (system->parent_particle_index == NONE && !particle_system_halo2_advance(system, seconds))
		{
			struct effect_halo2 *effect = system->effect_index != NONE ? effect_halo2_get(system->effect_index) : NULL;

			/* K effect_remove_particle_system @retail 0x17afd0 */
			if (effect)
				particle_system_halo2_unlink(index, &effect->first_particle_system_index, &effect->last_particle_system_index);
			system->effect_index = NONE;
			if (effect)
				effect_halo2_remove_slot(effect, index);
			if (effects_halo2_tracing())
				platform_log("effect system done tick %ld system %ld", effects_halo2_tick(), index & 0xFFFF);
			particle_system_halo2_destroy_tree(index);
		}
	}
}

void effects_halo2_delete_all(
	void)
{
	struct data_halo2_iterator iterator;

	if (!main_halo2_storage.effects)
		return;
	data_halo2_iterator_new(&iterator, main_halo2_storage.effects);
	while (data_halo2_iterator_next(&iterator))
		effect_halo2_release(iterator.datum_index);
}

long effects_halo2_new_on_object(
	long tag_index,
	struct effect_owner_halo2 const *owner,
	long object_index,
	real scale_a,
	real scale_b)
{
	struct effect_marker_halo2 markers[EFFECTS_HALO2_VERTICAL_MARKER_COUNT];
	real_point3d point = { { 0.0f, 0.0f, 0.0f } };

	object_halo2_world_position(object_index, &point);
	/* K effect_markers_set_vertical @retail 0x176330 */
	markers[0].name = string_id_halo2_resolve(_halo2_marker_effect_down);
	markers[0].position = point;
	markers[0].forward.i = 0.0f;
	markers[0].forward.j = 0.0f;
	markers[0].forward.k = -1.0f;
	markers[1].name = string_id_halo2_resolve(_halo2_marker_effect_up);
	markers[1].position = point;
	markers[1].forward.i = 0.0f;
	markers[1].forward.j = 0.0f;
	markers[1].forward.k = 1.0f;
	return effect_halo2_new(tag_index, owner, object_index, TRUE, scale_a, scale_b, markers,
		EFFECTS_HALO2_VERTICAL_MARKER_COUNT, TRUE);
}

void effects_halo2_new_from_impact(
	real_point3d const *point,
	real_vector3d const *direction,
	real_vector3d const *normal,
	long tag_index)
{
	struct effect_marker_halo2 markers[EFFECTS_HALO2_IMPACT_MARKER_COUNT];
	real twice;
	real length;
	long i;

	if (tag_index == NONE || !point || !direction || !normal)
		return;
	/* K effect_markers_from_impact @retail 0x1763a0 */
	for (i = 0; i < EFFECTS_HALO2_IMPACT_MARKER_COUNT; i++)
		markers[i].position = *point;
	markers[0].name = string_id_halo2_resolve(_halo2_marker_effect_normal);
	markers[1].name = string_id_halo2_resolve(_halo2_marker_effect_direction);
	markers[2].name = string_id_halo2_resolve(_halo2_marker_effect_reverse);
	markers[3].name = string_id_halo2_resolve(_halo2_marker_effect_reflection);
	markers[4].name = string_id_halo2_resolve(_halo2_marker_effect_down);
	markers[5].name = string_id_halo2_resolve(_halo2_marker_effect_up);
	markers[0].forward = *normal;
	markers[2].forward.i = direction->i * -1.0f;
	markers[2].forward.j = direction->j * -1.0f;
	markers[2].forward.k = direction->k * -1.0f;
	twice = (direction->i * normal->i + (direction->j * normal->j + direction->k * normal->k)) * 2.0f;
	markers[3].forward.i = direction->i - normal->i * twice;
	markers[3].forward.j = direction->j - normal->j * twice;
	markers[3].forward.k = direction->k - normal->k * twice;
	markers[1].forward = *direction;
	length = sqrtf(direction->i * direction->i + direction->j * direction->j + direction->k * direction->k);
	if (length > 0.0f)
	{
		markers[1].forward.i /= length;
		markers[1].forward.j /= length;
		markers[1].forward.k /= length;
	}
	markers[4].forward.i = 0.0f;
	markers[4].forward.j = 0.0f;
	markers[4].forward.k = -1.0f;
	markers[5].forward.i = 0.0f;
	markers[5].forward.j = 0.0f;
	markers[5].forward.k = 1.0f;
	/* K effect_parameters_set_markers: not forced (the range test passes:
	no distances yet) */
	effect_halo2_new(tag_index, NULL, NONE, FALSE, 1.0f, 1.0f, markers, EFFECTS_HALO2_IMPACT_MARKER_COUNT, FALSE);
}

boolean effects_halo2_restart_if_same_tag(
	long effect_index,
	long tag_index)
{
	/* K effect_restart_if_same_tag @retail 0x17b5d0: a running effect of
	the tag restarts at its first event */
	struct effect_halo2 *effect = effect_index != NONE ? effect_halo2_get(effect_index) : NULL;

	if (!effect || effect->tag_index != tag_index || EFFECT_HALO2_TEST(effect, _effect_halo2_is_finishing_bit))
		return FALSE;
	effect_halo2_start(effect_index);
	return TRUE;
}

long effects_halo2_weapon_play(
	long weapon_index,
	long holder_index,
	long tag_index,
	long effect_index,
	real scale_a,
	real scale_b)
{
	real_point3d origin = { { 0.0f, 0.0f, 0.0f } };
	real_vector3d forward = { { 1.0f, 0.0f, 0.0f } };

	if (tag_index == NONE)
		return NONE;
	if (cache_files_halo2_tag_is_group(tag_index, EFFECT_HALO2_GROUP_TAG))
	{
		if (effects_halo2_restart_if_same_tag(effect_index, tag_index))
			return effect_index;
		return effects_halo2_new_on_object(tag_index, NULL, weapon_index, scale_a, scale_b);
	}
	if (cache_files_halo2_tag_is_group(tag_index, SOUND_EFFECT_PART_HALO2_GROUP_TAG))
	{
		/* K sound_play_on_node(unit, NONE, origin, forward, scale_a): the
		holder's node 0, here its place */
		if (holder_index != NONE)
			object_halo2_world_position(holder_index, &origin);
		else
			object_halo2_world_position(weapon_index, &origin);
		sound_halo2_play_at_position(tag_index, holder_index, &origin, &forward, scale_a);
		effects_halo2_counts.sounds_started++;
		if (effects_halo2_tracing())
			platform_log("effect weapon sound tick %ld %s", effects_halo2_tick(), cache_files_halo2_tag_name(tag_index));
	}
	return NONE;
}

struct effects_halo2_statistics const *effects_halo2_statistics(
	void)
{
	effects_halo2_counts.effects_live = main_halo2_storage.effects ? main_halo2_storage.effects->actual_count : 0;
	effects_halo2_counts.particle_systems_live =
		main_halo2_storage.particle_systems ? main_halo2_storage.particle_systems->actual_count : 0;
	return &effects_halo2_counts;
}

/* ---------- the tag check */

static long effects_halo2_check_failures, effects_halo2_check_blocks;

static void effects_halo2_check_block(
	char const *tag_name,
	char const *what,
	struct tag_block_halo2 const *block,
	long element_size)
{
	effects_halo2_check_blocks++;
	if (!tag_block_halo2_valid(block, element_size))
	{
		if (effects_halo2_check_failures++ < 20)
			platform_log("halo2 effect check: %s: block %s (%ld at 0x%08lx)", tag_name, what, (long)block->count,
				(unsigned long)block->address);
	}
}

static void effects_halo2_check_reference(
	char const *tag_name,
	char const *what,
	long tag_index,
	unsigned long group_a,
	unsigned long group_b)
{
	if (tag_index == NONE)
		return;
	if (!cache_files_halo2_tag_is_group(tag_index, group_a) && (!group_b || !cache_files_halo2_tag_is_group(tag_index, group_b)))
	{
		if (effects_halo2_check_failures++ < 20)
			platform_log("halo2 effect check: %s: %s 0x%08lx is a %08lx", tag_name, what, (unsigned long)tag_index,
				(unsigned long)cache_files_halo2_tag_group(tag_index));
	}
}

static void effects_halo2_check_property(
	char const *tag_name,
	struct particle_property_halo2 const *property)
{
	effects_halo2_check_blocks++;
	if (property->function_size < 0 || (property->function_size > 0 &&
		!tag_block_halo2_element(&(struct tag_block_halo2){ property->function_size, property->function_address }, 0, 1)))
	{
		if (effects_halo2_check_failures++ < 20)
			platform_log("halo2 effect check: %s: a property's function (%ld)", tag_name, (long)property->function_size);
	}
}

static void effects_halo2_check_systems(
	char const *name,
	struct tag_block_halo2 const *systems)
{
	long k, m;

	effects_halo2_check_block(name, "particle systems", systems, sizeof(struct effect_particle_system_definition_halo2));
	for (k = 0; k < systems->count; k++)
	{
		struct effect_particle_system_definition_halo2 const *system =
			TAG_BLOCK_HALO2_GET(systems, k, struct effect_particle_system_definition_halo2);

		if (!system)
			break;
		effects_halo2_check_reference(name, "a particle", system->particle_tag_index, PARTICLE_HALO2_GROUP_TAG,
			PARTICLE_MODEL_HALO2_GROUP_TAG);
		effects_halo2_check_block(name, "emitters", &system->emitters, sizeof(struct particle_emitter_definition_halo2));
		for (m = 0; m < system->emitters.count; m++)
		{
			struct particle_emitter_definition_halo2 const *emitter =
				TAG_BLOCK_HALO2_GET(&system->emitters, m, struct particle_emitter_definition_halo2);

			if (!emitter)
				break;
			effects_halo2_check_reference(name, "motion rules", emitter->motion_rules_index, PARTICLE_PHYSICS_HALO2_GROUP_TAG, 0);
			effects_halo2_check_property(name, &emitter->rate);
			effects_halo2_check_property(name, &emitter->lifetime);
			effects_halo2_check_property(name, &emitter->scale);
			effects_halo2_check_property(name, &emitter->alpha);
			if (emitter->shape < 0 || emitter->shape > _particle_emitter_shape_halo2_line)
			{
				if (effects_halo2_check_failures++ < 20)
					platform_log("halo2 effect check: %s: an emitter's shape %ld", name, (long)emitter->shape);
			}
		}
	}
}

long effects_halo2_check_tags(
	void)
{
	long counts[5] = { 0, 0, 0, 0, 0 };
	long at, tag_index, i, j;

	effects_halo2_check_failures = 0;
	effects_halo2_check_blocks = 0;
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, EFFECT_HALO2_GROUP_TAG)) != NONE; counts[0]++)
	{
		struct effect_definition_halo2 const *effect = cache_files_halo2_tag_get(EFFECT_HALO2_GROUP_TAG, tag_index);
		char const *name = cache_files_halo2_tag_name(tag_index);

		if (!effect)
			continue;
		effects_halo2_check_block(name, "locations", &effect->locations, 4);
		effects_halo2_check_block(name, "events", &effect->events, sizeof(struct effect_event_halo2));
		effects_halo2_check_reference(name, "the looping sound", effect->looping_sound_tag_index, 0x6C736E64UL, 0);
		for (i = 0; i < effect->events.count; i++)
		{
			struct effect_event_halo2 const *event = TAG_BLOCK_HALO2_GET(&effect->events, i, struct effect_event_halo2);

			if (!event)
				break;
			effects_halo2_check_block(name, "parts", &event->parts, sizeof(struct effect_part_halo2));
			effects_halo2_check_block(name, "accelerations", &event->accelerations, sizeof(struct effect_acceleration_halo2));
			for (j = 0; j < event->parts.count; j++)
			{
				struct effect_part_halo2 const *part = TAG_BLOCK_HALO2_GET(&event->parts, j, struct effect_part_halo2);

				if (part)
					effects_halo2_check_reference(name, "a part", part->type.index, part->type.group_tag, 0);
				if (part && part->location != NONE && part->location >= effect->locations.count)
				{
					if (effects_halo2_check_failures++ < 20)
						platform_log("halo2 effect check: %s: a part's location %d", name, part->location);
				}
			}
			effects_halo2_check_systems(name, &event->particle_systems);
		}
	}
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, PARTICLE_HALO2_GROUP_TAG)) != NONE; counts[1]++)
	{
		struct particle_definition_halo2 const *particle = cache_files_halo2_tag_get(PARTICLE_HALO2_GROUP_TAG, tag_index);
		char const *name = cache_files_halo2_tag_name(tag_index);

		if (!particle)
			continue;
		effects_halo2_check_block(name, "marker names", &particle->marker_names, 4);
		effects_halo2_check_block(name, "shaders", &particle->shaders, 1);
		effects_halo2_check_property(name, &particle->color);
		effects_halo2_check_property(name, &particle->size);
		/* (found: an effect, a sound or a material effect) */
		if (!cache_files_halo2_tag_is_group(particle->impact_effect.index, MATERIAL_EFFECTS_HALO2_GROUP_TAG))
			effects_halo2_check_reference(name, "the impact effect", particle->impact_effect.index, EFFECT_HALO2_GROUP_TAG,
				SOUND_EFFECT_PART_HALO2_GROUP_TAG);
		if (!cache_files_halo2_tag_is_group(particle->death_effect.index, MATERIAL_EFFECTS_HALO2_GROUP_TAG))
			effects_halo2_check_reference(name, "the death effect", particle->death_effect.index, EFFECT_HALO2_GROUP_TAG,
				SOUND_EFFECT_PART_HALO2_GROUP_TAG);
		effects_halo2_check_systems(name, &particle->particle_systems);
	}
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, PARTICLE_MODEL_HALO2_GROUP_TAG)) != NONE; counts[2]++)
	{
		struct particle_model_definition_halo2 const *model = cache_files_halo2_tag_get(PARTICLE_MODEL_HALO2_GROUP_TAG, tag_index);
		char const *name = cache_files_halo2_tag_name(tag_index);

		if (!model)
			continue;
		effects_halo2_check_block(name, "spans", &model->spans, 8);
		effects_halo2_check_property(name, &model->scale_x);
		effects_halo2_check_systems(name, &model->particle_systems);
	}
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, PARTICLE_PHYSICS_HALO2_GROUP_TAG)) != NONE; counts[3]++)
	{
		struct particle_motion_rules_halo2 const *rules = cache_files_halo2_tag_get(PARTICLE_PHYSICS_HALO2_GROUP_TAG, tag_index);
		char const *name = cache_files_halo2_tag_name(tag_index);

		if (!rules)
			continue;
		effects_halo2_check_block(name, "rules", &rules->rules, sizeof(struct particle_motion_rule_halo2));
		for (i = 0; i < rules->rules.count; i++)
		{
			struct particle_motion_rule_halo2 const *rule = TAG_BLOCK_HALO2_GET(&rules->rules, i, struct particle_motion_rule_halo2);

			if (rule && rule->kind > _particle_motion_rule_halo2_wind)
			{
				if (effects_halo2_check_failures++ < 20)
					platform_log("halo2 effect check: %s: a rule of kind %d", name, rule->kind);
			}
		}
	}
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, WEATHER_HALO2_GROUP_TAG)) != NONE; counts[4]++)
	{
		struct weather_definition_halo2 const *weather = cache_files_halo2_tag_get(WEATHER_HALO2_GROUP_TAG, tag_index);
		char const *name = cache_files_halo2_tag_name(tag_index);

		if (!weather)
			continue;
		effects_halo2_check_block(name, "particle volumes", &weather->particle_volumes, sizeof(struct weather_particle_volume_halo2));
		effects_halo2_check_block(name, "fog banks", &weather->fog_banks, sizeof(struct weather_layers_halo2));
		for (i = 0; i < weather->particle_volumes.count; i++)
		{
			struct weather_particle_volume_halo2 const *volume =
				TAG_BLOCK_HALO2_GET(&weather->particle_volumes, i, struct weather_particle_volume_halo2);

			if (!volume)
				break;
			effects_halo2_check_reference(name, "a volume's bitmap", volume->bitmap.index, BITMAP_HALO2_GROUP_TAG, 0);
			if (!(volume->width > 0.0f && volume->height > 0.0f && volume->depth > 0.0f &&
				volume->minimum_size <= volume->maximum_size))
			{
				if (effects_halo2_check_failures++ < 20)
					platform_log("halo2 effect check: %s: a volume's box %.3f %.3f %.3f", name, volume->width, volume->height,
						volume->depth);
			}
		}
	}
	platform_log("halo2 effect tags effects %ld particles %ld models %ld motion %ld weather %ld blocks %ld failures %ld", counts[0],
		counts[1], counts[2], counts[3], counts[4], effects_halo2_check_blocks, effects_halo2_check_failures);
	return effects_halo2_check_failures;
}
