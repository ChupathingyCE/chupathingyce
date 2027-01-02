/*
PHYSLIB_HALO2.C

Halo 2's physics components (physlib_halo2.h): each object with bodies
gets a component, its bodies are built from its physics model ('phmo') and
put in the section's world through the seam (physics_halo2.h), the world
steps once a tick, and the objects take their bodies' motion after it.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later), game code
only (K/src/physics, the game's layer; never K/src/physics_library).

The physics model's shapes are the Xbox's in-memory shapes. Where their
inner layout is only the library's (a box's half extents, a hull's counts),
the offsets here were measured from the shipped maps' own data (every box
and hull of Lockout, the tutorial and Ascension), not read from any
library's code: a box's half extents at +0x30 with its placement at +0x40;
a hull's vertex blocks' count at +0x54, up to three blocks inline at +0x60,
its vertex count at +0xF0.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "objects/object_markers_halo2.h"
#include "objects/object_variants_halo2.h"
#include "physics/physlib_halo2.h"
#include "main/main_halo2.h"
#include "cache/cache_files_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"
#include "../../port/common/halo2/render/render_definitions_halo2.h"
#include "units/bipeds_halo2.h"
#include "units/vehicles_halo2.h"
#include "physics/collision_bsp_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K k_physlib_component_maximum_count */
	PHYSLIB_HALO2_COMPONENT_LIMIT = 512,
	/* K k_maximum_assembled_bodies */
	PHYSLIB_HALO2_COMPONENT_BODY_LIMIT = 32,
	/* the parts one body's shape can have (a list's children, flattened) */
	PHYSLIB_HALO2_PART_LIMIT = 64,
	PHYSLIB_HALO2_HULL_POINT_LIMIT = 1024,
	PHYSLIB_HALO2_LIST_DEPTH_LIMIT = 8,

	/* K's model body simulation modes (physlib_component_model_bodies.cpp) */
	_physlib_halo2_model_keyframed = 4,
	_physlib_halo2_model_fixed = 5,

	/* component flags (K physlib_components.h) */
	PHYSLIB_HALO2_COMPONENT_USED = 1 << 0,
	PHYSLIB_HALO2_COMPONENT_WAS_ACTIVE_AT_BUILD = 1 << 1,
	PHYSLIB_HALO2_COMPONENT_SINGLE_ROOT_BODY = 1 << 2,
	PHYSLIB_HALO2_COMPONENT_USES_PHYSICS_MODEL = 1 << 3,
	PHYSLIB_HALO2_COMPONENT_LATE_UPDATE = 1 << 4,
	/* K k_physlib_component_rotation_locked_flag, _ignores_gravity_flag */
	PHYSLIB_HALO2_COMPONENT_ROTATION_LOCKED = 1 << 5,
	PHYSLIB_HALO2_COMPONENT_IGNORES_GRAVITY = 1 << 6,
	/* K k_component_normalize_axes (physlib_component_reposition.cpp):
	set by a move of the bodies, cleared while one is awake */
	PHYSLIB_HALO2_COMPONENT_NORMALIZE_AXES = 1 << 7,

	/* the shape element offsets measured from the maps (see the top) */
	PHYSLIB_HALO2_SHAPE_RADIUS_OFFSET = 0x2C,
	PHYSLIB_HALO2_BOX_HALF_EXTENTS_OFFSET = 0x30,
	PHYSLIB_HALO2_HULL_BLOCK_COUNT_OFFSET = 0x54,
	PHYSLIB_HALO2_HULL_INLINE_BLOCKS_OFFSET = 0x60,
	PHYSLIB_HALO2_HULL_INLINE_BLOCK_LIMIT = 3,
	PHYSLIB_HALO2_HULL_VERTEX_COUNT_OFFSET = 0xF0,
	/* a transform shape's matrix (physics_model_transform_halo2.transform) */
	PHYSLIB_HALO2_TRANSFORM_MATRIX_OFFSET = 0x10,
};

/* K physlib_component_body_creation.cpp: a character body's mean velocity
motion (5); and (ours) the inertia that stands for none inverse */
#define PHYSLIB_HALO2_CHARACTER_MOTION 5
#define PHYSLIB_HALO2_CHARACTER_INERTIA 1.0e12f

#define PHYSLIB_HALO2_ELIGIBLE_MASK ((1UL << _object_halo2_biped) | (1UL << _object_halo2_vehicle) | \
	(1UL << _object_halo2_machine) | (1UL << _object_halo2_crate) | (1UL << _object_halo2_creature))

/* K k_placement_direction_count and k_placement_downward_direction_count
(physlib_components.cpp); (ours) the reach ray's steps past a surface
seen from behind, and how far past it (of the ray) */
#define PHYSLIB_HALO2_PLACEMENT_DIRECTION_COUNT 27
#define PHYSLIB_HALO2_PLACEMENT_DOWNWARD_DIRECTION_COUNT 9
#define PHYSLIB_HALO2_REACH_RAY_STEPS 8
#define PHYSLIB_HALO2_REACH_RAY_STEP_PAST 1e-4f
/* K k_physlib_minimum_acceleration_scale (physlib_world.cpp) */
#define PHYSLIB_HALO2_MINIMUM_ACCELERATION_SCALE 0.001f

/* ---------- structures */

/* one object's physics (K s_physlib_component, the parts the seam needs) */
struct physlib_halo2_component
{
	unsigned long flags;
	long object_index;
	long body_count;
	int bodies[PHYSLIB_HALO2_COMPONENT_BODY_LIMIT];
	short model_bodies[PHYSLIB_HALO2_COMPONENT_BODY_LIMIT];
	/* each body's motion (HALO2_MOTION_*: K m_motion->kind_code()) */
	signed char motions[PHYSLIB_HALO2_COMPONENT_BODY_LIMIT];
	/* each body's center of mass in its own frame, as given to the seam */
	float centers[PHYSLIB_HALO2_COMPONENT_BODY_LIMIT][3];
	signed char main_body;
	signed char main_node;
	long maximum_body_level;
};

/* ---------- globals */

static struct
{
	boolean components_enabled;      /* K g_physlib_components_enabled */
	boolean world;
	struct physlib_halo2_component components[PHYSLIB_HALO2_COMPONENT_LIMIT];
	struct halo2_physics_part parts[PHYSLIB_HALO2_PART_LIMIT];
	long part_count;
	float points[PHYSLIB_HALO2_HULL_POINT_LIMIT * 3];
	long point_count;
	struct halo2_physics_level level;
} physlib_halo2;

/* ---------- private code */

static struct physlib_halo2_component *physlib_halo2_component_get(
	long component_index)
{
	if (component_index < 0 || component_index >= PHYSLIB_HALO2_COMPONENT_LIMIT ||
		!(physlib_halo2.components[component_index].flags & PHYSLIB_HALO2_COMPONENT_USED))
	{
		return NULL;
	}
	return &physlib_halo2.components[component_index];
}

/* the seam's rotation from an object's forward and up (the matrix's
columns forward, left, up) */
static void physlib_halo2_quaternion_from_axes(
	real_vector3d const *forward,
	real_vector3d const *up,
	float rotation[4])
{
	float m[3][3];
	float trace;

	m[0][0] = forward->i; m[1][0] = forward->j; m[2][0] = forward->k;
	m[0][1] = up->j * forward->k - up->k * forward->j;
	m[1][1] = up->k * forward->i - up->i * forward->k;
	m[2][1] = up->i * forward->j - up->j * forward->i;
	m[0][2] = up->i; m[1][2] = up->j; m[2][2] = up->k;
	trace = m[0][0] + m[1][1] + m[2][2];
	if (trace > 0.0f)
	{
		float s = sqrtf(trace + 1.0f) * 2.0f;
		rotation[3] = 0.25f * s;
		rotation[0] = (m[2][1] - m[1][2]) / s;
		rotation[1] = (m[0][2] - m[2][0]) / s;
		rotation[2] = (m[1][0] - m[0][1]) / s;
	}
	else if (m[0][0] > m[1][1] && m[0][0] > m[2][2])
	{
		float s = sqrtf(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2.0f;
		rotation[3] = (m[2][1] - m[1][2]) / s;
		rotation[0] = 0.25f * s;
		rotation[1] = (m[0][1] + m[1][0]) / s;
		rotation[2] = (m[0][2] + m[2][0]) / s;
	}
	else if (m[1][1] > m[2][2])
	{
		float s = sqrtf(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2.0f;
		rotation[3] = (m[0][2] - m[2][0]) / s;
		rotation[0] = (m[0][1] + m[1][0]) / s;
		rotation[1] = 0.25f * s;
		rotation[2] = (m[1][2] + m[2][1]) / s;
	}
	else
	{
		float s = sqrtf(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2.0f;
		rotation[3] = (m[1][0] - m[0][1]) / s;
		rotation[0] = (m[0][2] + m[2][0]) / s;
		rotation[1] = (m[1][2] + m[2][1]) / s;
		rotation[2] = 0.25f * s;
	}
}

/* v turned by the rotation */
static void physlib_halo2_rotate(
	float const rotation[4],
	float const v[3],
	float out[3])
{
	float x = rotation[0], y = rotation[1], z = rotation[2], w = rotation[3];
	float tx = 2.0f * (y * v[2] - z * v[1]);
	float ty = 2.0f * (z * v[0] - x * v[2]);
	float tz = 2.0f * (x * v[1] - y * v[0]);

	out[0] = v[0] + w * tx + (y * tz - z * ty);
	out[1] = v[1] + w * ty + (z * tx - x * tz);
	out[2] = v[2] + w * tz + (x * ty - y * tx);
}

/* a transform's three columns and translation, as the tag keeps them
(s_physlib_vector4 x 4), into a part's place and turn */
static void physlib_halo2_part_placement(
	float const *matrix,
	struct halo2_physics_part *part)
{
	real_vector3d forward, up;

	forward.i = matrix[0]; forward.j = matrix[1]; forward.k = matrix[2];
	up.i = matrix[8]; up.j = matrix[9]; up.k = matrix[10];
	physlib_halo2_quaternion_from_axes(&forward, &up, part->rotation);
	part->position[0] = matrix[12];
	part->position[1] = matrix[13];
	part->position[2] = matrix[14];
}

static struct halo2_physics_part *physlib_halo2_part_new(
	void)
{
	struct halo2_physics_part *part;

	if (physlib_halo2.part_count >= PHYSLIB_HALO2_PART_LIMIT)
		return NULL;
	part = &physlib_halo2.parts[physlib_halo2.part_count++];
	memset(part, 0, sizeof(*part));
	part->rotation[3] = 1.0f;
	part->friction = 1.0f;
	return part;
}

/* a shape's element in its block */
static unsigned char const *physlib_halo2_shape_element(
	struct tag_block_halo2 const *block,
	long index,
	long size)
{
	return tag_block_halo2_element(block, index, size);
}

/* the parts of the shape a key names, into physlib_halo2.parts (K builds
these shapes at load; the seam builds its own from the same values).
hulls_before: the four-vector blocks the model's hulls before this one
take from polyhedron_four_vectors */
static boolean physlib_halo2_add_shape(
	struct physics_model_halo2 const *model,
	struct physics_model_key_halo2 key,
	long depth)
{
	struct halo2_physics_part *part;
	unsigned char const *element;
	long i;

	if (depth > PHYSLIB_HALO2_LIST_DEPTH_LIMIT)
		return FALSE;
	switch (key.type)
	{
	case _physics_model_shape_halo2_sphere:
		element = physlib_halo2_shape_element(&model->spheres, key.index, PHYSICS_MODEL_SPHERE_SIZE_HALO2);
		if (!element || !(part = physlib_halo2_part_new()))
			return FALSE;
		part->type = HALO2_PART_SPHERE;
		part->radius = *(float const *)(element + PHYSLIB_HALO2_SHAPE_RADIUS_OFFSET);
		{
			float const *matrix = (float const *)(element + PHYSICS_MODEL_SPHERE_TRANSFORM_OFFSET_HALO2 +
				PHYSLIB_HALO2_TRANSFORM_MATRIX_OFFSET);

			part->a[0] = matrix[12];
			part->a[1] = matrix[13];
			part->a[2] = matrix[14];
		}
		return TRUE;
	case _physics_model_shape_halo2_pill:
	{
		struct physics_model_pill_halo2 const *pill = (struct physics_model_pill_halo2 const *)
			physlib_halo2_shape_element(&model->pills, key.index, PHYSICS_MODEL_PILL_SIZE_HALO2);

		if (!pill || !(part = physlib_halo2_part_new()))
			return FALSE;
		part->type = HALO2_PART_PILL;
		part->radius = pill->radius;
		part->a[0] = pill->ends[0].i; part->a[1] = pill->ends[0].j; part->a[2] = pill->ends[0].k;
		part->b[0] = pill->ends[1].i; part->b[1] = pill->ends[1].j; part->b[2] = pill->ends[1].k;
		return TRUE;
	}
	case _physics_model_shape_halo2_box:
		element = physlib_halo2_shape_element(&model->boxes, key.index, PHYSICS_MODEL_BOX_SIZE_HALO2);
		if (!element || !(part = physlib_halo2_part_new()))
			return FALSE;
		part->type = HALO2_PART_BOX;
		part->radius = *(float const *)(element + PHYSLIB_HALO2_SHAPE_RADIUS_OFFSET);
		memcpy(part->half, element + PHYSLIB_HALO2_BOX_HALF_EXTENTS_OFFSET, sizeof(part->half));
		physlib_halo2_part_placement((float const *)(element + PHYSICS_MODEL_BOX_TRANSFORM_OFFSET_HALO2 +
			PHYSLIB_HALO2_TRANSFORM_MATRIX_OFFSET), part);
		return TRUE;
	case _physics_model_shape_halo2_polyhedron:
	{
		long blocks, vertices, first_external = 0;
		struct physics_model_polyhedron_four_vectors_halo2 const *rows;

		element = physlib_halo2_shape_element(&model->polyhedra, key.index, PHYSICS_MODEL_POLYHEDRON_SIZE_HALO2);
		if (!element)
			return FALSE;
		blocks = *(long const *)(element + PHYSLIB_HALO2_HULL_BLOCK_COUNT_OFFSET);
		vertices = *(long const *)(element + PHYSLIB_HALO2_HULL_VERTEX_COUNT_OFFSET);
		/* a larger hull takes its blocks in turn from the model's block */
		for (i = 0; i < key.index; i++)
		{
			unsigned char const *before = physlib_halo2_shape_element(&model->polyhedra, i, PHYSICS_MODEL_POLYHEDRON_SIZE_HALO2);
			long count = before ? *(long const *)(before + PHYSLIB_HALO2_HULL_BLOCK_COUNT_OFFSET) : 0;

			if (count > PHYSLIB_HALO2_HULL_INLINE_BLOCK_LIMIT)
				first_external += count;
		}
		if (blocks <= 0 || vertices <= 0 || vertices > blocks * 4 ||
			physlib_halo2.point_count + vertices > PHYSLIB_HALO2_HULL_POINT_LIMIT || !(part = physlib_halo2_part_new()))
		{
			return FALSE;
		}
		if (blocks <= PHYSLIB_HALO2_HULL_INLINE_BLOCK_LIMIT)
		{
			rows = (struct physics_model_polyhedron_four_vectors_halo2 const *)(element + PHYSLIB_HALO2_HULL_INLINE_BLOCKS_OFFSET);
		}
		else
		{
			if (first_external + blocks > model->polyhedron_four_vectors.count)
				return FALSE;
			rows = TAG_BLOCK_HALO2_GET(&model->polyhedron_four_vectors, first_external,
				struct physics_model_polyhedron_four_vectors_halo2);
			if (!rows)
				return FALSE;
		}
		part->type = HALO2_PART_HULL;
		part->radius = *(float const *)(element + PHYSLIB_HALO2_SHAPE_RADIUS_OFFSET);
		part->points = &physlib_halo2.points[physlib_halo2.point_count * 3];
		part->point_count = (int)vertices;
		for (i = 0; i < vertices; i++)
		{
			float const *lanes = (float const *)&rows[i / 4];
			float *point = &physlib_halo2.points[(physlib_halo2.point_count + i) * 3];

			point[0] = lanes[0 * 4 + (i & 3)];
			point[1] = lanes[1 * 4 + (i & 3)];
			point[2] = lanes[2 * 4 + (i & 3)];
		}
		physlib_halo2.point_count += vertices;
		return TRUE;
	}
	case _physics_model_shape_halo2_list:
	{
		struct physics_model_list_halo2 const *list = TAG_BLOCK_HALO2_GET(&model->lists, key.index, struct physics_model_list_halo2);
		long first = 0;

		if (!list || list->child_count < 0)
			return FALSE;
		if (list->child_count > PHYSICS_MODEL_LIST_INLINE_CHILDREN_HALO2)
		{
			for (i = 0; i < key.index; i++)
			{
				struct physics_model_list_halo2 const *before = TAG_BLOCK_HALO2_GET(&model->lists, i, struct physics_model_list_halo2);

				if (before && before->child_count > PHYSICS_MODEL_LIST_INLINE_CHILDREN_HALO2)
					first += before->child_count;
			}
		}
		for (i = 0; i < list->child_count; i++)
		{
			struct physics_model_list_element_halo2 const *child = list->child_count <= PHYSICS_MODEL_LIST_INLINE_CHILDREN_HALO2 ?
				&list->inline_children[i] :
				TAG_BLOCK_HALO2_GET(&model->list_elements, first + i, struct physics_model_list_element_halo2);

			if (!child || !physlib_halo2_add_shape(model, child->shape, depth + 1))
				return FALSE;
		}
		return TRUE;
	}
	case _physics_model_shape_halo2_tree:
	{
		struct physics_model_tree_halo2 const *tree = TAG_BLOCK_HALO2_GET(&model->trees, key.index, struct physics_model_tree_halo2);

		return tree && physlib_halo2_add_shape(model, tree->list, depth + 1);
	}
	}
	/* (triangles, multi-spheres and phantoms come with the types that use
	them) */
	return FALSE;
}

#define PHYSLIB_HALO2_RENDER_MODEL_GROUP_TAG 0x6D6F6465UL /* 'mode' */

/* the render model node's inverse default transform (K s_render_model_node
inverse: model space to the node in the default pose); FALSE without one */
static boolean physlib_halo2_node_inverse(
	struct object_halo2 const *object,
	long node_index,
	real_matrix4x3 *inverse)
{
	struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
	struct model_definition_halo2 const *model;
	struct render_model_tag_halo2 const *render_model;
	struct render_model_node_halo2 const *node;

	if (node_index == NONE || !definition || definition->model.index == NONE)
		return FALSE;
	model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index);
	if (!model || model->render_model_index == NONE)
		return FALSE;
	render_model = tag_get(PHYSLIB_HALO2_RENDER_MODEL_GROUP_TAG, model->render_model_index);
	if (!render_model || node_index >= render_model->nodes.count)
		return FALSE;
	node = TAG_BLOCK_HALO2_GET(&render_model->nodes, node_index, struct render_model_node_halo2);
	if (!node)
		return FALSE;
	memcpy(inverse, node->inverse, sizeof(*inverse));
	return TRUE;
}

/* a body's pose as a matrix (its turn applied to the axes) */
static void physlib_halo2_body_matrix(
	float const position[3],
	float const rotation[4],
	real_matrix4x3 *matrix)
{
	float axis[3], turned[3];

	matrix->scale = 1.0f;
	axis[0] = 1.0f; axis[1] = 0.0f; axis[2] = 0.0f;
	physlib_halo2_rotate(rotation, axis, turned);
	matrix->forward.i = turned[0]; matrix->forward.j = turned[1]; matrix->forward.k = turned[2];
	axis[0] = 0.0f; axis[1] = 1.0f;
	physlib_halo2_rotate(rotation, axis, turned);
	matrix->left.i = turned[0]; matrix->left.j = turned[1]; matrix->left.k = turned[2];
	axis[1] = 0.0f; axis[2] = 1.0f;
	physlib_halo2_rotate(rotation, axis, turned);
	matrix->up.i = turned[0]; matrix->up.j = turned[1]; matrix->up.k = turned[2];
	matrix->position.x = position[0];
	matrix->position.y = position[1];
	matrix->position.z = position[2];
}

/* the object's physics model, or NULL (K object_model_bind_transforms's
physics_model_data) */
static struct physics_model_halo2 const *physlib_halo2_object_physics_model(
	struct object_halo2 const *object)
{
	struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
	struct model_definition_halo2 const *model;

	if (!definition || definition->model.index == NONE)
		return NULL;
	model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index);
	if (!model || model->physics_model_index == NONE)
		return NULL;
	return tag_get(PHYSICS_MODEL_HALO2_GROUP_TAG, model->physics_model_index);
}

/* the limits of K's tables (physlib_component_model_bodies.cpp: 64 bodies,
256 nodes) */
#define PHYSLIB_HALO2_MODEL_BODY_LIMIT 64
#define PHYSLIB_HALO2_MODEL_NODE_LIMIT 256

/* one build's view of the model (K s_physics_node_matrices with its
s_physics_node_body_lists, the parts the walk reads) */
struct physlib_halo2_model_build
{
	struct object_halo2 const *object;
	struct physics_model_halo2 const *model;
	/* each model body's motion (K motion_kinds); and whether the object
	uses it (its region's active permutation) */
	signed char motions[PHYSLIB_HALO2_MODEL_BODY_LIMIT];
	boolean active[PHYSLIB_HALO2_MODEL_BODY_LIMIT];
	unsigned long visited[PHYSLIB_HALO2_MODEL_NODE_LIMIT / 32];
	unsigned long links[PHYSLIB_HALO2_MODEL_NODE_LIMIT * 4 / 32];
};

/* K object_model_find_active_permutation (physics_model_body_groups.cpp
@retail 0x181cf0): TRUE when the object shows the physics permutation in
its region: the first model region mapped to the physics region, and the
object's permutation there mapped to the physics permutation */
static boolean physlib_halo2_body_permutation_active(
	long object_index,
	struct physics_model_rigid_body_halo2 const *rigid_body)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
	struct model_definition_halo2 const *model = definition && definition->model.index != NONE ?
		tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index) : NULL;
	signed char const *permutations;
	long region, count;

	if (!model)
		return FALSE;
	permutations = object_halo2_region_permutations(object_index, &count);
	for (region = 0; region < model->regions.count; region++)
	{
		struct model_region_halo2 const *entry = TAG_BLOCK_HALO2_GET(&model->regions, region, struct model_region_halo2);
		struct model_permutation_halo2 const *permutation;

		if (!entry || entry->physics_index != rigid_body->region)
			continue;
		if (!permutations || region >= count || (unsigned char)permutations[region] == 0xFF)
			return FALSE;
		permutation = TAG_BLOCK_HALO2_GET(&entry->permutations, permutations[region], struct model_permutation_halo2);
		return permutation && permutation->physics_index == rigid_body->permutation;
	}
	return FALSE;
}

/* K physics_model_build_node_body_lists (physics_model_body_groups.cpp
@retail 0x181a80), one node's list: the active bodies on it, in order */
static long physlib_halo2_node_bodies(
	struct physlib_halo2_model_build const *build,
	long node_index,
	long bodies[PHYSLIB_HALO2_MODEL_BODY_LIMIT])
{
	long i, count = 0;

	for (i = 0; i < build->model->rigid_bodies.count && i < PHYSLIB_HALO2_MODEL_BODY_LIMIT; i++)
	{
		struct physics_model_rigid_body_halo2 const *rigid_body = TAG_BLOCK_HALO2_GET(&build->model->rigid_bodies, i,
			struct physics_model_rigid_body_halo2);

		if (rigid_body && build->active[i] && rigid_body->node_index == node_index)
			bodies[count++] = i;
	}
	return count;
}

/* K physics_model_build_link_mask (physics_model_body_assembly.cpp @retail
0x1d6560): a link without constraints, or with one that holds its nodes
in one body. (Damage loosens none yet) */
static void physlib_halo2_build_link_mask(
	struct physlib_halo2_model_build *build)
{
	long i, j;

	memset(build->links, 0, sizeof(build->links));
	for (i = 0; i < build->model->node_edges.count && i < PHYSLIB_HALO2_MODEL_NODE_LIMIT * 4; i++)
	{
		struct physics_model_link_halo2 const *link = TAG_BLOCK_HALO2_GET(&build->model->node_edges, i,
			struct physics_model_link_halo2);

		if (!link)
			continue;
		if (!link->constraints.count)
			build->links[i >> 5] |= 1UL << (i & 31);
		for (j = 0; j < link->constraints.count; j++)
		{
			struct physics_model_link_constraint_halo2 const *constraint = TAG_BLOCK_HALO2_GET(&link->constraints, j,
				struct physics_model_link_constraint_halo2);

			if (constraint && (constraint->flags >> _physics_model_link_constraint_halo2_holds_body_bit) & 1)
			{
				build->links[i >> 5] |= 1UL << (i & 31);
				break;
			}
		}
	}
}

/* K physics_model_collect_linked_bodies (physics_model_body_assembly.cpp
@retail 0x1d6630): the node's bodies, then through the masked links to
unvisited nodes whose first body isn't keyframed. A link with constraints
needs an intact one (damage breaks none yet: any); one without can't join
a fixed first body; a link to the world anchors the group. (Replacement
bodies come with phantoms) */
static void physlib_halo2_collect_linked_bodies(
	struct physlib_halo2_model_build *build,
	long current,
	long *output,
	long *output_count,
	boolean *anchored)
{
	long here[PHYSLIB_HALO2_MODEL_BODY_LIMIT], next_bodies[PHYSLIB_HALO2_MODEL_BODY_LIMIT];
	long here_count = physlib_halo2_node_bodies(build, current, here), i;

	if (!here_count)
		return;
	for (i = 0; i < here_count && *output_count < PHYSLIB_HALO2_MODEL_BODY_LIMIT; i++)
		output[(*output_count)++] = here[i];
	if (current != NONE && current < PHYSLIB_HALO2_MODEL_NODE_LIMIT)
		build->visited[current >> 5] |= 1UL << (current & 31);
	for (i = 0; i < build->model->node_edges.count && i < PHYSLIB_HALO2_MODEL_NODE_LIMIT * 4; i++)
	{
		struct physics_model_link_halo2 const *link = TAG_BLOCK_HALO2_GET(&build->model->node_edges, i,
			struct physics_model_link_halo2);
		long next, next_count = 0, first_body = NONE;
		boolean joined = TRUE;

		if (!link || !((build->links[i >> 5] >> (i & 31)) & 1))
			continue;
		if (link->nodes[0] != current && link->nodes[1] != current)
			continue;
		next = link->nodes[0] == current ? link->nodes[1] : link->nodes[0];
		if (next != NONE && (next < 0 || next >= PHYSLIB_HALO2_MODEL_NODE_LIMIT))
			continue;
		if (next != NONE)
			next_count = physlib_halo2_node_bodies(build, next, next_bodies);
		if (next_count)
			first_body = next_bodies[0];
		if (first_body != NONE && (build->motions[first_body] == HALO2_MOTION_KEYFRAMED ||
			((build->visited[next >> 5] >> (next & 31)) & 1)))
		{
			continue;
		}
		if (next == NONE)
			joined = link->constraints.count > 0;
		else if (next_count)
		{
			if (!link->constraints.count)
				joined = build->motions[here[0]] != HALO2_MOTION_FIXED && build->motions[first_body] != HALO2_MOTION_FIXED;
			else
				joined = TRUE;
		}
		if (joined)
		{
			if (next == NONE)
				*anchored = TRUE;
			else if (first_body != NONE)
				physlib_halo2_collect_linked_bodies(build, next, output, output_count, anchored);
		}
	}
}

/* a part moved into another frame (K's child transform on a group's
shape: the relative matrix with the part's own placement) */
static void physlib_halo2_part_transform(
	struct halo2_physics_part *part,
	real_matrix4x3 const *relative)
{
	real_point3d point, moved;
	float turn[4], own[4];
	long i;

	point.x = part->a[0]; point.y = part->a[1]; point.z = part->a[2];
	matrix4x3_transform_point(relative, &point, &moved);
	part->a[0] = moved.x; part->a[1] = moved.y; part->a[2] = moved.z;
	point.x = part->b[0]; point.y = part->b[1]; point.z = part->b[2];
	matrix4x3_transform_point(relative, &point, &moved);
	part->b[0] = moved.x; part->b[1] = moved.y; part->b[2] = moved.z;
	point.x = part->position[0]; point.y = part->position[1]; point.z = part->position[2];
	matrix4x3_transform_point(relative, &point, &moved);
	part->position[0] = moved.x; part->position[1] = moved.y; part->position[2] = moved.z;
	/* the turn: relative's, then the part's own (quaternion product) */
	physlib_halo2_quaternion_from_axes(&relative->forward, &relative->up, turn);
	memcpy(own, part->rotation, sizeof(own));
	part->rotation[0] = turn[3] * own[0] + turn[0] * own[3] + turn[1] * own[2] - turn[2] * own[1];
	part->rotation[1] = turn[3] * own[1] - turn[0] * own[2] + turn[1] * own[3] + turn[2] * own[0];
	part->rotation[2] = turn[3] * own[2] + turn[0] * own[1] - turn[1] * own[0] + turn[2] * own[3];
	part->rotation[3] = turn[3] * own[3] - turn[0] * own[0] - turn[1] * own[1] - turn[2] * own[2];
	if (part->type == HALO2_PART_HULL && part->points)
	{
		for (i = 0; i < part->point_count; i++)
		{
			float *p = (float *)&part->points[i * 3];

			point.x = p[0]; point.y = p[1]; point.z = p[2];
			matrix4x3_transform_point(relative, &point, &moved);
			p[0] = moved.x; p[1] = moved.y; p[2] = moved.z;
		}
	}
}

/* K physics_model_build_group_shape (physics_model_body_assembly.cpp
@retail 0x1d5ec0): the linked bodies' parts in the first body's frame (its
node's, the model's without one), and their mass. One body keeps its own
mass, center and inertia. For several, the sum (K's call into the physics
library; ours: the parallel axis sum of each body's mass, center and
inertia, turned and moved into the first body's frame). FALSE for an empty
group */
static boolean physlib_halo2_build_group_shape(
	struct physlib_halo2_model_build *build,
	long node_index,
	long *bodies,
	long *body_count,
	boolean *anchored,
	long *highest_level,
	float *mass,
	float center[3],
	float inertia[9])
{
	struct physics_model_rigid_body_halo2 const *first;
	real_matrix4x3 root, node_to_model, relative;
	double total = 0.0, sum[3] = { 0.0, 0.0, 0.0 }, tensor[9];
	float centers[PHYSLIB_HALO2_MODEL_BODY_LIMIT][3];
	long i, r, c, k;

	*body_count = 0;
	*anchored = FALSE;
	physlib_halo2_build_link_mask(build);
	physlib_halo2_collect_linked_bodies(build, node_index, bodies, body_count, anchored);
	if (!*body_count)
		return FALSE;
	physlib_halo2.part_count = 0;
	physlib_halo2.point_count = 0;
	first = TAG_BLOCK_HALO2_GET(&build->model->rigid_bodies, bodies[0], struct physics_model_rigid_body_halo2);
	*highest_level = first->level;
	if (first->node_index == NONE || !physlib_halo2_node_inverse(build->object, first->node_index, &root))
		matrix4x3_identity(&root);
	memset(tensor, 0, sizeof(tensor));
	for (i = 0; i < *body_count; i++)
	{
		struct physics_model_rigid_body_halo2 const *rigid_body = TAG_BLOCK_HALO2_GET(&build->model->rigid_bodies, bodies[i],
			struct physics_model_rigid_body_halo2);
		long parts_before = physlib_halo2.part_count, points_before = physlib_halo2.point_count;
		boolean transformed = i > 0 && rigid_body->node_index != first->node_index;

		if (*highest_level < rigid_body->level)
			*highest_level = rigid_body->level;
		matrix4x3_identity(&relative);
		if (transformed && physlib_halo2_node_inverse(build->object, rigid_body->node_index, &node_to_model))
		{
			real_matrix4x3 inverse = node_to_model;

			matrix4x3_inverse(&inverse, &node_to_model);
			matrix4x3_multiply(&root, &node_to_model, &relative);
		}
		if (!physlib_halo2_add_shape(build->model, rigid_body->shape, 0))
		{
			physlib_halo2.part_count = parts_before;
			physlib_halo2.point_count = points_before;
		}
		else if (transformed)
		{
			for (k = parts_before; k < physlib_halo2.part_count; k++)
				physlib_halo2_part_transform(&physlib_halo2.parts[k], &relative);
		}
		/* the body's center in the first body's frame */
		{
			real_point3d point, moved;

			point.x = rigid_body->center_of_mass.i;
			point.y = rigid_body->center_of_mass.j;
			point.z = rigid_body->center_of_mass.k;
			matrix4x3_transform_point(&relative, &point, &moved);
			centers[i][0] = moved.x; centers[i][1] = moved.y; centers[i][2] = moved.z;
		}
		if (*body_count == 1)
		{
			*mass = rigid_body->mass;
			memcpy(center, centers[0], sizeof(centers[0]));
			for (k = 0; k < 3; k++)
			{
				inertia[k * 3 + 0] = (&rigid_body->inertia.columns[k].i)[0];
				inertia[k * 3 + 1] = (&rigid_body->inertia.columns[k].i)[1];
				inertia[k * 3 + 2] = (&rigid_body->inertia.columns[k].i)[2];
			}
			return physlib_halo2.part_count > 0;
		}
		/* (ours) the turned inertia about its own center: R I R^T, with
		R's columns the relative frame's axes */
		{
			float const *axes[3];

			axes[0] = &relative.forward.i;
			axes[1] = &relative.left.i;
			axes[2] = &relative.up.i;
			for (r = 0; r < 3; r++)
			{
				for (c = 0; c < 3; c++)
				{
					double value = 0.0;
					long a, b;

					for (a = 0; a < 3; a++)
						for (b = 0; b < 3; b++)
							value += axes[a][r] * (&rigid_body->inertia.columns[b].i)[a] * axes[b][c];
					tensor[r * 3 + c] += value;
				}
			}
		}
		total += rigid_body->mass;
		for (k = 0; k < 3; k++)
			sum[k] += rigid_body->mass * centers[i][k];
	}
	/* (ours) a nonpositive total leaves the sum zero, as K's does */
	if (total <= 0.0)
	{
		*mass = 0.0f;
		memset(center, 0, sizeof(float) * 3);
		memset(inertia, 0, sizeof(float) * 9);
		return physlib_halo2.part_count > 0;
	}
	for (k = 0; k < 3; k++)
		center[k] = (float)(sum[k] / total);
	for (i = 0; i < *body_count; i++)
	{
		struct physics_model_rigid_body_halo2 const *rigid_body = TAG_BLOCK_HALO2_GET(&build->model->rigid_bodies, bodies[i],
			struct physics_model_rigid_body_halo2);
		double d[3], length;

		for (k = 0; k < 3; k++)
			d[k] = centers[i][k] - center[k];
		length = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
		for (r = 0; r < 3; r++)
			for (c = 0; c < 3; c++)
				tensor[r * 3 + c] += rigid_body->mass * ((r == c ? length : 0.0) - d[r] * d[c]);
	}
	*mass = (float)total;
	for (k = 0; k < 9; k++)
		inertia[k] = (float)tensor[k];
	return physlib_halo2.part_count > 0;
}

/* K physlib_component_build_from_model (physlib_component_model_bodies.cpp
@retail 0x1d5940): the active bodies grouped by their links (K
physlib_component_build_model_body @0x1d5bf0 for each group: those
without a node first, then each node no group reached), each group one
body starting at its first body's node matrix in the object's pose. (The
links' joints come with the seam's joints) */
static long physlib_halo2_build_from_model(
	long component_index,
	struct physlib_halo2_component *component,
	boolean all_fixed,
	boolean all_keyframed)
{
	struct object_halo2_header const *header = object_halo2_header_get(component->object_index);
	struct object_halo2 const *object = object_halo2_get(component->object_index);
	struct physics_model_halo2 const *model = physlib_halo2_object_physics_model(object);
	static struct physlib_halo2_model_build build;
	long highest_level = 0, i, node, lowest_node = 0x7FFFFFFF;
	float rotation[4];

	if (!model)
		return 0;
	/* K: an object past the tables' limits is treated as one without a model */
	if (model->rigid_bodies.count > PHYSLIB_HALO2_MODEL_BODY_LIMIT || model->nodes.count > PHYSLIB_HALO2_MODEL_NODE_LIMIT)
		return 0;
	/* outside the active set only machines keep bodies that move */
	if (!(header->flags & OBJECT_HALO2_HEADER_ACTIVE) && header->type != _object_halo2_machine)
		all_fixed = TRUE;
	memset(&build, 0, sizeof(build));
	build.object = object;
	build.model = model;
	for (i = 0; i < model->rigid_bodies.count; i++)
	{
		struct physics_model_rigid_body_halo2 const *rigid_body = TAG_BLOCK_HALO2_GET(&model->rigid_bodies, i,
			struct physics_model_rigid_body_halo2);
		long motion;

		if (!rigid_body)
			continue;
		switch (rigid_body->motion_type)
		{
		case _physlib_halo2_model_keyframed: motion = HALO2_MOTION_KEYFRAMED; break;
		case _physlib_halo2_model_fixed: motion = HALO2_MOTION_FIXED; break;
		default: motion = HALO2_MOTION_MOVING + rigid_body->motion_type; break;
		}
		if (all_fixed)
			motion = HALO2_MOTION_FIXED;
		if (all_keyframed && motion != HALO2_MOTION_FIXED)
		{
			struct physics_model_node_halo2 const *model_node = rigid_body->node_index != NONE ?
				TAG_BLOCK_HALO2_GET(&model->nodes, rigid_body->node_index, struct physics_model_node_halo2) : NULL;

			if (!model_node || !((model_node->flags >> _physics_model_node_halo2_keeps_motion_bit) & 1))
				motion = HALO2_MOTION_KEYFRAMED;
		}
		build.motions[i] = (signed char)motion;
		build.active[i] = physlib_halo2_body_permutation_active(component->object_index, rigid_body);
	}
	physlib_halo2_quaternion_from_axes(&object->forward, &object->up, rotation);
	for (node = NONE; node < model->nodes.count && component->body_count < PHYSLIB_HALO2_COMPONENT_BODY_LIMIT; node++)
	{
		struct physics_model_rigid_body_halo2 const *rigid_body;
		struct halo2_physics_body_desc desc;
		long bodies[PHYSLIB_HALO2_MODEL_BODY_LIMIT], body_count, body_level = 0, motion, body;
		boolean anchored;

		if (node != NONE && ((build.visited[node >> 5] >> (node & 31)) & 1))
			continue;
		halo2_physics_body_desc_init(&desc);
		if (!physlib_halo2_build_group_shape(&build, node, bodies, &body_count, &anchored, &body_level,
				&desc.mass, desc.center_of_mass, desc.inertia))
		{
			continue;
		}
		rigid_body = TAG_BLOCK_HALO2_GET(&model->rigid_bodies, bodies[0], struct physics_model_rigid_body_halo2);
		motion = anchored ? HALO2_MOTION_FIXED : build.motions[bodies[0]];
		desc.parts = physlib_halo2.parts;
		desc.part_count = (int)physlib_halo2.part_count;
		/* K physlib_component_build_model_body (@retail 0x1d5bf0): the body
		starts at its first model body's node matrix (K
		s_physics_node_matrices.bone_transforms, the object's node matrices:
		object_nodes_halo2.h's provider, which the object built from its
		pose first), the object's own without a node. An object without
		node matrices takes the node's default place: the object's matrix
		times the inverse of the node's inverse */
		{
			real_matrix4x3 inverse, node_matrix, world, placed;
			real_matrix4x3 const *node_matrices;
			long node_matrix_count;

			desc.position[0] = object->position.x;
			desc.position[1] = object->position.y;
			desc.position[2] = object->position.z;
			memcpy(desc.rotation, rotation, sizeof(rotation));
			node_matrices = object_halo2_node_matrices_get(component->object_index, &node_matrix_count);
			if (rigid_body->node_index != NONE && node_matrices && rigid_body->node_index < node_matrix_count)
			{
				placed = node_matrices[rigid_body->node_index];
				desc.position[0] = placed.position.x;
				desc.position[1] = placed.position.y;
				desc.position[2] = placed.position.z;
				physlib_halo2_quaternion_from_axes(&placed.forward, &placed.up, desc.rotation);
			}
			else if (physlib_halo2_node_inverse(object, rigid_body->node_index, &inverse))
			{
				matrix4x3_inverse(&inverse, &node_matrix);
				matrix4x3_from_point_and_vectors(&world, &object->position, &object->forward, &object->up);
				matrix4x3_multiply(&world, &node_matrix, &placed);
				desc.position[0] = placed.position.x;
				desc.position[1] = placed.position.y;
				desc.position[2] = placed.position.z;
				physlib_halo2_quaternion_from_axes(&placed.forward, &placed.up, desc.rotation);
			}
		}
		desc.motion = (int)motion;
		desc.layer = halo2_physics_select_layer(header->type, (int)motion, body_level, rigid_body->flags, 0);
		desc.object_index = (int)(component->object_index & 0xFFFF);
		desc.has_center_of_mass = 1;
		desc.linear_drag = rigid_body->linear_drag;
		desc.angular_drag = rigid_body->angular_drag;
		desc.user = (unsigned int)component_index;
		desc.sleep_scale = model->strict_sleep_scale;
		body = halo2_physics_body_create(&desc);
		if (body < 0)
			continue;
		component->bodies[component->body_count] = (int)body;
		component->model_bodies[component->body_count] = (short)bodies[0];
		component->motions[component->body_count] = (signed char)motion;
		memcpy(component->centers[component->body_count], desc.center_of_mass, sizeof(desc.center_of_mass));
		component->body_count++;
		if (highest_level < body_level)
			highest_level = body_level;
	}

	/* K physlib_component_select_main_body (@retail 0x1d6ad0) */
	component->main_body = NONE;
	component->main_node = NONE;
	for (i = 0; i < component->body_count; i++)
	{
		struct physics_model_rigid_body_halo2 const *rigid_body = TAG_BLOCK_HALO2_GET(&model->rigid_bodies,
			component->model_bodies[i], struct physics_model_rigid_body_halo2);

		if (rigid_body->node_index == NONE)
		{
			component->main_body = (signed char)i;
			component->main_node = NONE;
			break;
		}
		if (rigid_body->node_index < lowest_node)
		{
			component->main_body = (signed char)i;
			lowest_node = rigid_body->node_index;
			component->main_node = (signed char)lowest_node;
		}
	}
	if (component->body_count == 1 && component->main_node == NONE)
		component->flags |= PHYSLIB_HALO2_COMPONENT_SINGLE_ROOT_BODY;
	else
		component->flags &= ~PHYSLIB_HALO2_COMPONENT_SINGLE_ROOT_BODY;
	component->flags |= PHYSLIB_HALO2_COMPONENT_USES_PHYSICS_MODEL;
	return highest_level;
}

/* K physlib_component_add_character_body (physlib_component_body_creation.cpp
@retail 0x1d6d00), a living biped's (K physlib_component_build_biped_bodies
@retail 0x1d6b80): one pill at the object's position with world axes, no
friction or restitution, the definition's mass, no turning, moving by mean
velocities in the active set (fixed outside it), the seam's gravity left
off (walking gives its own), in the living bipeds' layer. (The seam has no
zero inverse inertia: a very large one, with the turn reset after each
step. The ragdoll and the fallen sphere come with death) */
static void physlib_halo2_build_character_body(
	long component_index,
	struct physlib_halo2_component *component)
{
	struct object_halo2_header const *header = object_halo2_header_get(component->object_index);
	struct object_halo2 const *object = object_halo2_get(component->object_index);
	struct halo2_physics_part *part;
	struct halo2_physics_body_desc desc;
	float radius, mass;
	int body;

	physlib_halo2.part_count = 0;
	part = physlib_halo2_part_new();
	if (!part || !biped_halo2_character_shape(component->object_index, part->a, part->b, &radius, &mass))
		return;
	part->type = HALO2_PART_PILL;
	part->radius = radius;
	part->friction = 0.0f;
	part->restitution = 0.0f;
	halo2_physics_body_desc_init(&desc);
	desc.parts = physlib_halo2.parts;
	desc.part_count = 1;
	desc.position[0] = object->position.x;
	desc.position[1] = object->position.y;
	desc.position[2] = object->position.z;
	desc.rotation[0] = desc.rotation[1] = desc.rotation[2] = 0.0f;
	desc.rotation[3] = 1.0f;
	desc.motion = (header->flags & OBJECT_HALO2_HEADER_ACTIVE) ? PHYSLIB_HALO2_CHARACTER_MOTION : HALO2_MOTION_FIXED;
	desc.layer = HALO2_LAYER_BIPED;
	desc.object_index = (int)(component->object_index & 0xFFFF);
	desc.mass = mass > 0.0f ? mass : 1.0f;
	desc.inertia[0] = desc.inertia[4] = desc.inertia[8] = PHYSLIB_HALO2_CHARACTER_INERTIA;
	desc.center_of_mass[0] = (part->a[0] + part->b[0]) * 0.5f;
	desc.center_of_mass[1] = (part->a[1] + part->b[1]) * 0.5f;
	desc.center_of_mass[2] = (part->a[2] + part->b[2]) * 0.5f;
	desc.has_center_of_mass = 1;
	desc.user = (unsigned int)component_index;
	desc.no_gravity = 1;
	body = halo2_physics_body_create(&desc);
	if (body < 0)
		return;
	component->bodies[0] = body;
	component->model_bodies[0] = NONE;
	component->motions[0] = (signed char)desc.motion;
	memcpy(component->centers[0], desc.center_of_mass, sizeof(desc.center_of_mass));
	component->body_count = 1;
	component->main_body = 0;
	component->main_node = NONE;
	component->flags |= PHYSLIB_HALO2_COMPONENT_ROTATION_LOCKED | PHYSLIB_HALO2_COMPONENT_IGNORES_GRAVITY |
		PHYSLIB_HALO2_COMPONENT_SINGLE_ROOT_BODY;
}

/* K physlib_component_build_for_object (physlib_components.cpp @retail
0x1cf120): crates (K physlib_component_build_crate_bodies @retail
0x1d56a0) and machines (keyframed) from their models, a living biped's
character body, a vehicle's model bodies (K
physlib_component_build_vehicle_bodies, physlib_component_query_volumes.cpp
@retail 0x1d56f0: fixed with fixed motion). (The vehicle's two contact
query volumes are the library's; its ground contacts are found by seam
rays instead, vehicles_halo2.c. Creatures come with them) */
static void physlib_halo2_build_for_object(
	long component_index)
{
	struct physlib_halo2_component *component = &physlib_halo2.components[component_index];
	struct object_halo2_header const *header = object_halo2_header_get(component->object_index);

	switch (header->type)
	{
	case _object_halo2_crate:
		component->maximum_body_level = physlib_halo2_build_from_model(component_index, component, FALSE, FALSE);
		break;
	case _object_halo2_machine:
		component->maximum_body_level = physlib_halo2_build_from_model(component_index, component, FALSE, TRUE);
		break;
	case _object_halo2_biped:
		physlib_halo2_build_character_body(component_index, component);
		break;
	case _object_halo2_vehicle:
		component->maximum_body_level = physlib_halo2_build_from_model(component_index, component,
			vehicle_halo2_has_fixed_motion(component->object_index), FALSE);
		break;
	default:
		break;
	}
	if (header->flags & OBJECT_HALO2_HEADER_ACTIVE)
		component->flags |= PHYSLIB_HALO2_COMPONENT_WAS_ACTIVE_AT_BUILD;
	else
		component->flags &= ~PHYSLIB_HALO2_COMPONENT_WAS_ACTIVE_AT_BUILD;
}

/* K physlib_component_add_to_world (physlib_component_insertion.cpp): the
bodies are in the world from their making; an object at rest puts them to
sleep, and they take the object's velocities */
static void physlib_halo2_component_add_to_world(
	struct physlib_halo2_component *component)
{
	struct object_halo2 const *object = object_halo2_get(component->object_index);
	boolean at_rest = (object->rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1;
	long i;

	for (i = 0; i < component->body_count; i++)
	{
		halo2_physics_body_set_velocity(component->bodies[i], object->linear_velocity.n, object->angular_velocity.n);
		if (at_rest)
			halo2_physics_body_sleep(component->bodies[i]);
	}
}

static void physlib_halo2_component_release_bodies(
	struct physlib_halo2_component *component)
{
	long i;

	for (i = 0; i < component->body_count; i++)
		halo2_physics_body_destroy(component->bodies[i]);
	component->body_count = 0;
}

/* the seam's events: a body that wakes or sleeps wants its object's late
update (K physlib_entity_request_late_update) */
static void physlib_halo2_on_activation(
	void *context,
	int body,
	unsigned int user,
	int awake)
{
	struct physlib_halo2_component *component = physlib_halo2_component_get((long)user);

	(void)context;
	(void)body;
	(void)awake;
	if (component)
		component->flags |= PHYSLIB_HALO2_COMPONENT_LATE_UPDATE;
}

/* the object's root (K object_get_root) */
static long physlib_halo2_object_root(
	long object_index)
{
	struct object_halo2 const *object = object_halo2_get(object_index);

	while (object && object->parent_index != NONE)
	{
		object_index = object->parent_index;
		object = object_halo2_get(object_index);
	}
	return object_index;
}

/* K object_copy_physics_motion (object_attachment.cpp @retail 0xbc5e0) */
void physlib_halo2_copy_physics_motion(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct physlib_halo2_component *component;
	boolean active = FALSE, at_rest;
	long i;

	if (!((object->rigid_body_flags >> _object_halo2_physics_active_bit) & 1))
	{
		at_rest = object->parent_index == NONE ||
			((object_halo2_get(object->parent_index)->rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1);
	}
	else
	{
		component = physlib_halo2_component_get(object->physics_component_index);
		for (i = 0; component && i < component->body_count; i++)
			active = active || halo2_physics_body_active(component->bodies[i]);
		if (component && active)
			component->flags &= ~PHYSLIB_HALO2_COMPONENT_NORMALIZE_AXES;
		if (component && component->body_count > 0 &&
			(active || ((object->rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1)))
		{
			int main_body = component->main_body == NONE ? -1 : component->bodies[component->main_body];

			/* K physlib_component_main_rigid_body_movable (physlib_components.cpp):
			neither fixed nor keyframed (an animation moves a machine's) */
			if (main_body >= 0 && halo2_physics_body_layer(main_body) != HALO2_LAYER_FIXED &&
				component->motions[component->main_body] != HALO2_MOTION_KEYFRAMED)
			{
				float position[3], rotation[4], axis[3], turned[3];
				float linear[3], angular[3];

				real_matrix4x3 inverse, body_matrix, object_matrix;
				boolean on_node;

				/* K physlib_component_body_to_object (physlib_components.cpp
				@retail 0x1d43d0): one root body is the object's pose; a
				main body on a node takes that node's inverse default
				transform. (A biped's lunge offset comes with the lunge) */
				halo2_physics_body_get(main_body, position, rotation);
				on_node = !(component->flags & PHYSLIB_HALO2_COMPONENT_SINGLE_ROOT_BODY) && component->main_node != NONE &&
					physlib_halo2_node_inverse(object, component->main_node, &inverse);
				if (on_node)
				{
					physlib_halo2_body_matrix(position, rotation, &body_matrix);
					matrix4x3_multiply(&body_matrix, &inverse, &object_matrix);
					position[0] = object_matrix.position.x;
					position[1] = object_matrix.position.y;
					position[2] = object_matrix.position.z;
				}
				object->position.x = position[0];
				object->position.y = position[1];
				object->position.z = position[2];
				if (component->flags & PHYSLIB_HALO2_COMPONENT_ROTATION_LOCKED)
				{
					/* a character body doesn't turn: the object keeps its
					axes (the walker turns them), the body its identity */
					rotation[0] = rotation[1] = rotation[2] = 0.0f;
					rotation[3] = 1.0f;
					halo2_physics_body_set(main_body, position, rotation, 0);
					halo2_physics_body_velocity(main_body, linear, angular);
					angular[0] = angular[1] = angular[2] = 0.0f;
					halo2_physics_body_set_velocity(main_body, linear, angular);
					memcpy(object->linear_velocity.n, linear, sizeof(linear));
					memset(&object->angular_velocity, 0, sizeof(object->angular_velocity));
					at_rest = FALSE;
					goto done;
				}
				if (on_node)
				{
					object->forward = object_matrix.forward;
					object->up = object_matrix.up;
				}
				else
				{
					axis[0] = 1.0f; axis[1] = 0.0f; axis[2] = 0.0f;
					physlib_halo2_rotate(rotation, axis, turned);
					object->forward.i = turned[0]; object->forward.j = turned[1]; object->forward.k = turned[2];
					axis[0] = 0.0f; axis[2] = 1.0f;
					physlib_halo2_rotate(rotation, axis, turned);
					object->up.i = turned[0]; object->up.j = turned[1]; object->up.k = turned[2];
				}
				if (active)
				{
					halo2_physics_body_velocity(component->bodies[0], linear, angular);
					memcpy(object->linear_velocity.n, linear, sizeof(linear));
					memcpy(object->angular_velocity.n, angular, sizeof(angular));
				}
				else
				{
					memset(&object->linear_velocity, 0, sizeof(object->linear_velocity));
					memset(&object->angular_velocity, 0, sizeof(object->angular_velocity));
				}
			}
			else
			{
				memset(&object->linear_velocity, 0, sizeof(object->linear_velocity));
				memset(&object->angular_velocity, 0, sizeof(object->angular_velocity));
			}
		}
		at_rest = !active;
	}
done:
	if (at_rest)
		object->rigid_body_flags |= 1U << _object_halo2_physics_at_rest_bit;
	else
		object->rigid_body_flags &= ~(1U << _object_halo2_physics_at_rest_bit);
}

/* K physlib_bsp_create_structure_shapes (physlib_bsp_rigid_body.cpp): the
section's collision BSP's element arrays for the seam's level */
static boolean physlib_halo2_level_from_structure(
	struct halo2_physics_level *level)
{
	struct collision_bsp_halo2 const *bsp = objects_halo2_structure_collision_bsp();

	memset(level, 0, sizeof(*level));
	if (!bsp)
		return FALSE;
	level->plane_count = (int)bsp->planes.count;
	level->planes = bsp->planes.address ? xbox_pointer(bsp->planes.address) : NULL;
	level->surface_count = (int)bsp->surfaces.count;
	level->surfaces = bsp->surfaces.address ? xbox_pointer(bsp->surfaces.address) : NULL;
	level->edge_count = (int)bsp->edges.count;
	level->edges = bsp->edges.address ? xbox_pointer(bsp->edges.address) : NULL;
	level->vertex_count = (int)bsp->vertices.count;
	level->vertices = bsp->vertices.address ? xbox_pointer(bsp->vertices.address) : NULL;
	return TRUE;
}

/* ---------- public code */

/* K physlib_start_structure_simulation (physlib_bsp_lifecycle.cpp @retail
0x1c2690): components cleared and enabled, the level's fixed body and the
world (the seam makes both), every object given its component (K
physlib_objects_rebuild @retail 0x1c2a10) */
void physlib_halo2_start_structure_simulation(
	void)
{
	struct halo2_physics_world_desc desc;
	float const *physics = main_halo2_storage.physics;
	long index;

	memset(physlib_halo2.components, 0, sizeof(physlib_halo2.components));
	physlib_halo2.components_enabled = TRUE;
	if (!physlib_halo2_level_from_structure(&physlib_halo2.level))
		return;
	halo2_physics_world_desc_init(&desc);
	desc.gravity = physics ? physics[0] : 4.1712594f;
	desc.events.activation = physlib_halo2_on_activation;
	if (halo2_physics_world_exists())
		halo2_physics_world_dispose();
	physlib_halo2.world = (boolean)halo2_physics_world_create(&desc, &physlib_halo2.level);
	if (!physlib_halo2.world || !objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		object_halo2_get(index)->physics_component_index = NONE;
	}
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		physlib_halo2_object_attach(index);
	}
}

/* K physlib_stop_structure_simulation (@retail 0x1c27a0) */
void physlib_halo2_stop_structure_simulation(
	void)
{
	long index;

	if (objects_halo2_globals.headers && objects_halo2_globals.headers->valid)
	{
		for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
			index = data_halo2_next_index(objects_halo2_globals.headers, index))
		{
			physlib_halo2_object_detach(index);
		}
	}
	if (halo2_physics_world_exists())
		halo2_physics_world_dispose();
	physlib_halo2.world = FALSE;
	physlib_halo2.components_enabled = FALSE;
}

/* K physlib_object_attach (physlib_world.cpp @retail 0x1c35f0) */
void physlib_halo2_object_attach(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2_header const *root;
	struct object_halo2 *object;
	long component_index;
	long *count = (long *)main_halo2_storage.physics_word;

	if (!header || !(PHYSLIB_HALO2_ELIGIBLE_MASK & (1UL << header->type)) || (header->flags & OBJECT_HALO2_HEADER_PENDING_DELETION))
		return;
	root = object_halo2_header_get(physlib_halo2_object_root(object_index));
	if (!root || root->cluster_index == NONE || !physlib_halo2.components_enabled || !physlib_halo2.world)
		return;
	object = object_halo2_get(object_index);
	if (object->physics_component_index != NONE)
		return;
	/* K physlib_component_new (physlib_components.cpp @retail 0x1cf0b0) */
	for (component_index = 0; component_index < PHYSLIB_HALO2_COMPONENT_LIMIT; component_index++)
	{
		if (!(physlib_halo2.components[component_index].flags & PHYSLIB_HALO2_COMPONENT_USED))
			break;
	}
	if (component_index == PHYSLIB_HALO2_COMPONENT_LIMIT)
		return;
	memset(&physlib_halo2.components[component_index], 0, sizeof(physlib_halo2.components[component_index]));
	physlib_halo2.components[component_index].flags = PHYSLIB_HALO2_COMPONENT_USED;
	physlib_halo2.components[component_index].object_index = object_index;
	physlib_halo2.components[component_index].main_body = NONE;
	physlib_halo2.components[component_index].main_node = NONE;
	object->physics_component_index = component_index;
	if (count)
		(*count)++;
	physlib_halo2_build_for_object(component_index);
	if ((object->rigid_body_flags >> _object_halo2_physics_active_bit) & 1)
		physlib_halo2_component_add_to_world(&physlib_halo2.components[component_index]);
}

/* K physlib_object_detach: the component's bodies out of the world and the
component given back */
void physlib_halo2_object_detach(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct physlib_halo2_component *component;
	long *count = (long *)main_halo2_storage.physics_word;

	if (!object)
		return;
	component = physlib_halo2_component_get(object->physics_component_index);
	if (component)
	{
		physlib_halo2_component_release_bodies(component);
		component->flags = 0;
		if (count && *count > 0)
			(*count)--;
	}
	object->physics_component_index = NONE;
}

/* K physlib_object_on_activation (@retail 0x1c3850), with K
physlib_object_rebuild_component (@retail 0x1c3770) */
void physlib_halo2_object_on_activation(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct physlib_halo2_component *component = object ? physlib_halo2_component_get(object->physics_component_index) : NULL;

	if (!component || (component->flags & PHYSLIB_HALO2_COMPONENT_WAS_ACTIVE_AT_BUILD))
		return;
	physlib_halo2_component_release_bodies(component);
	component->flags = PHYSLIB_HALO2_COMPONENT_USED;
	physlib_halo2_build_for_object(object->physics_component_index);
	if ((object->rigid_body_flags >> _object_halo2_physics_active_bit) & 1)
		physlib_halo2_component_add_to_world(component);
}

/* K object_physics_remove_from_world (object_transforms.cpp @retail
0xb8840) over K physlib_component_remove_from_world (physlib_component_removal.cpp
@retail 0x1d1260): the component leaves the world but stays the object's.
The seam keeps no bodies outside its world, so they are released here
and built again when the component comes back */
void physlib_halo2_object_remove_from_world(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct physlib_halo2_component *component = object ? physlib_halo2_component_get(object->physics_component_index) : NULL;

	if (!object)
		return;
	if (component)
	{
		physlib_halo2_component_release_bodies(component);
		component->main_body = NONE;
		component->main_node = NONE;
	}
	object->rigid_body_flags &= ~(1U << _object_halo2_physics_active_bit);
}

/* K object_physics_add_to_world (object_transforms.cpp @retail 0xb8890)
over K physlib_component_add_to_world (physlib_component_insertion.cpp
@retail 0x1d1540): a component out of the world gets its bodies again, at
the object's place, with its velocities */
void physlib_halo2_object_add_to_world(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct physlib_halo2_component *component = object ? physlib_halo2_component_get(object->physics_component_index) : NULL;

	if (!object)
		return;
	if (component && !component->body_count && physlib_halo2.world)
	{
		component->flags = PHYSLIB_HALO2_COMPONENT_USED;
		physlib_halo2_build_for_object(object->physics_component_index);
		physlib_halo2_component_add_to_world(component);
	}
	object->rigid_body_flags |= 1U << _object_halo2_physics_active_bit;
}

int physlib_halo2_object_main_body(
	long object_index)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct physlib_halo2_component const *component = object ? physlib_halo2_component_get(object->physics_component_index) : NULL;

	if (!component || component->main_body == NONE || component->main_body >= component->body_count)
		return -1;
	return component->bodies[component->main_body];
}

/* K object_get_center_of_mass (unit_eye_position.cpp @retail 0xb9ef0): the
main body's center of mass of the object's topmost parent, in the world;
the object's own position without one */
void physlib_halo2_object_center_of_mass(
	long object_index,
	real_point3d *center)
{
	long root_index = physlib_halo2_object_root(object_index);
	struct object_halo2 const *root = object_halo2_get(root_index);
	struct physlib_halo2_component const *component = root ? physlib_halo2_component_get(root->physics_component_index) : NULL;

	if (component && component->main_body != NONE && component->main_body < component->body_count)
	{
		float position[3], rotation[4], turned[3];

		halo2_physics_body_get(component->bodies[component->main_body], position, rotation);
		physlib_halo2_rotate(rotation, component->centers[component->main_body], turned);
		center->x = position[0] + turned[0];
		center->y = position[1] + turned[1];
		center->z = position[2] + turned[2];
		return;
	}
	object_halo2_world_position(object_index, center);
}

struct physics_model_rigid_body_halo2 const *physlib_halo2_object_rigid_body(
	long object_index,
	int *body)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct physlib_halo2_component const *component = object ? physlib_halo2_component_get(object->physics_component_index) : NULL;
	struct physics_model_halo2 const *model;

	if (body)
		*body = -1;
	if (!component || component->main_body == NONE || component->main_body >= component->body_count ||
		component->model_bodies[component->main_body] == NONE)
	{
		return NULL;
	}
	model = physlib_halo2_object_physics_model(object);
	if (!model)
		return NULL;
	if (body)
		*body = component->bodies[component->main_body];
	return TAG_BLOCK_HALO2_GET(&model->rigid_bodies, component->model_bodies[component->main_body],
		struct physics_model_rigid_body_halo2);
}

/* K g_physlib_component_placement_direction_table (physlib_components.cpp):
the directions the clear-position search steps in from its target, as
the bits of three reals each: zero first (the target itself), the axes
and diagonals, the nine downward ones last. 0x3f800000 is 1, 0x3f3504f3
1/sqrt(2), 0x3f13cd3a 1/sqrt(3) */
static unsigned long const physlib_halo2_placement_directions[PHYSLIB_HALO2_PLACEMENT_DIRECTION_COUNT * 3] =
{
	0x0, 0x0, 0x0, 0x3f800000, 0x0, 0x0, 0x0, 0x0, 0x3f800000,
	0x3f3504f3, 0x0, 0x3f3504f3, 0x3f13cd3a, 0x3f13cd3a, 0x3f13cd3a, 0x3f13cd3a, 0xbf13cd3a, 0x3f13cd3a,
	0x3f3504f3, 0x3f3504f3, 0x0, 0x3f3504f3, 0xbf3504f3, 0x0, 0x0, 0x3f3504f3, 0x3f3504f3,
	0x0, 0xbf3504f3, 0x3f3504f3, 0xbf800000, 0x0, 0x0, 0x0, 0x3f800000, 0x0,
	0x0, 0xbf800000, 0x0, 0xbf3504f3, 0xbf3504f3, 0x0, 0xbf3504f3, 0x3f3504f3, 0x0,
	0xbf3504f3, 0x0, 0x3f3504f3, 0xbf13cd3a, 0xbf13cd3a, 0x3f13cd3a, 0xbf13cd3a, 0x3f13cd3a, 0x3f13cd3a,
	0x0, 0x0, 0xbf800000, 0x3f3504f3, 0x0, 0xbf3504f3, 0xbf3504f3, 0x0, 0xbf3504f3,
	0x0, 0x3f3504f3, 0xbf3504f3, 0x0, 0xbf3504f3, 0xbf3504f3, 0x3f13cd3a, 0x3f13cd3a, 0xbf13cd3a,
	0x3f13cd3a, 0xbf13cd3a, 0xbf13cd3a, 0xbf13cd3a, 0xbf13cd3a, 0xbf13cd3a, 0xbf13cd3a, 0x3f13cd3a, 0xbf13cd3a
};

static real physlib_halo2_placement_direction(
	long index,
	long axis)
{
	union { unsigned int bits; float value; } word;

	word.bits = (unsigned int)physlib_halo2_placement_directions[index * 3 + axis];
	return word.value;
}

/* the clear-position search's ray from the root's center of mass (K's
bounded ray, physlib_bounded_ray_find_nearest, as physlib_components.h
describes it): only a hit before the end whose normal faces back along
the ray blocks; the root's bodies and the object's own don't count. (ours)
The seam gives the first hit; one that faces away is stepped past and the
ray goes on, at most PHYSLIB_HALO2_REACH_RAY_STEPS times. K clamps the ray
to a box around the search; every point tested lies in that box, so the
whole segment is the box's */
static boolean physlib_halo2_reach_blocked(
	real_point3d const *root_point,
	real_point3d const *end,
	long collision_layer,
	long root_object_index,
	long object_index,
	int own_body)
{
	float from[3], to[3], direction[3];
	long step;

	from[0] = root_point->x; from[1] = root_point->y; from[2] = root_point->z;
	to[0] = end->x; to[1] = end->y; to[2] = end->z;
	direction[0] = to[0] - from[0];
	direction[1] = to[1] - from[1];
	direction[2] = to[2] - from[2];
	for (step = 0; step < PHYSLIB_HALO2_REACH_RAY_STEPS; step++)
	{
		struct halo2_physics_hit hit;
		float along;

		if (root_object_index != NONE)
		{
			if (!halo2_physics_ray_ignoring(from, to, (int)collision_layer, (int)(root_object_index & 0xFFFF), own_body, &hit))
				return FALSE;
		}
		else if (!halo2_physics_ray(from, to, (int)collision_layer, (int)(object_index & 0xFFFF), &hit))
		{
			return FALSE;
		}
		if (hit.normal[0] * direction[0] + hit.normal[1] * direction[1] + hit.normal[2] * direction[2] < 0.0f)
			return TRUE;
		/* (a surface seen from behind: on past it) */
		along = hit.fraction + PHYSLIB_HALO2_REACH_RAY_STEP_PAST;
		if (along >= 1.0f)
			return FALSE;
		from[0] += (to[0] - from[0]) * along;
		from[1] += (to[1] - from[1]) * along;
		from[2] += (to[2] - from[2]) * along;
	}
	return FALSE;
}

/* K s_physlib_component::physlib_component_find_clear_position
(physlib_components.cpp @retail 0x1d48f0), over the seam's queries (K asks
its library with a shape volume and a bounds volume; the seam answers
with halo2_physics_body_overlaps and halo2_physics_ray_ignoring, over
Rukus). For each direction of the table (the nine downward ones only with
allow_downward; a positive minimum_radius skips the vertical and zero ones
and pushes each out by it along its heading), the candidate is target
plus direction times radius. It must pass, in K's order:
- the main body's own shape there (its turn kept) overlaps nothing the
  layer meets, the object's own bodies left out;
- the candidate plus offset (the object's center of mass from its origin)
  is not inside solid (K collision_point_is_inside_solid with
  k_collision_clear_position_mask; no objects are solid here yet);
- with root_point, no surface facing the ray blocks the line from it to
  the candidate plus offset, the root object's bodies left out;
- the object's origin there (K physlib_component_body_to_object) lies in
  a cluster.
TRUE at the first that passes, its place in clear_position, its leaf and
cluster in leaf_index and cluster_index. A failed test can still write
them, as K's does. (K's swept shape gives way to its child: the seam's
bodies have no swept shapes) */
boolean physlib_halo2_find_clear_position(
	long object_index,
	long collision_layer,
	real_point3d const *target,
	real_vector3d const *offset,
	real minimum_radius,
	real radius,
	boolean allow_downward,
	real_point3d const *root_point,
	long root_object_index,
	real_point3d *clear_position,
	long *leaf_index,
	short *cluster_index)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct physlib_halo2_component const *component = object ? physlib_halo2_component_get(object->physics_component_index) : NULL;
	struct object_halo2 const *root = root_object_index != NONE ? object_halo2_get(root_object_index) : NULL;
	long const direction_count = PHYSLIB_HALO2_PLACEMENT_DIRECTION_COUNT -
		(allow_downward ? 0 : PHYSLIB_HALO2_PLACEMENT_DOWNWARD_DIRECTION_COUNT);
	long reach_root = NONE;
	float body_position[3], body_rotation[4];
	real_matrix4x3 inverse;
	boolean on_node;
	int body;
	long direction_index;

	*leaf_index = NONE;
	*cluster_index = NONE;
	if (!component || component->main_body == NONE || component->main_body >= component->body_count)
		return FALSE;
	body = component->bodies[component->main_body];
	/* K's ray ignores the root's component only when it has one */
	if (root && physlib_halo2_component_get(root->physics_component_index))
		reach_root = root_object_index;
	halo2_physics_body_get(body, body_position, body_rotation);
	on_node = !(component->flags & PHYSLIB_HALO2_COMPONENT_SINGLE_ROOT_BODY) && component->main_node != NONE &&
		physlib_halo2_node_inverse(object, component->main_node, &inverse);
	for (direction_index = 0; direction_index < direction_count; direction_index++)
	{
		real_vector3d direction;
		real_point3d offset_point;
		float candidate[3];

		direction.i = physlib_halo2_placement_direction(direction_index, 0);
		direction.j = physlib_halo2_placement_direction(direction_index, 1);
		direction.k = physlib_halo2_placement_direction(direction_index, 2);
		if (minimum_radius > 0.0f)
		{
			real_vector3d flat = direction;
			real shortening;

			flat.k = 0.0f;
			if (normalize3d(&flat) == 0.0f)
				continue;
			shortening = (radius - minimum_radius) / radius;
			direction.i = direction.i * shortening + flat.i * minimum_radius;
			direction.j = direction.j * shortening + flat.j * minimum_radius;
			direction.k = direction.k * shortening + flat.k * minimum_radius;
		}
		clear_position->x = direction.i * radius + target->x;
		clear_position->y = direction.j * radius + target->y;
		clear_position->z = direction.k * radius + target->z;
		candidate[0] = clear_position->x;
		candidate[1] = clear_position->y;
		candidate[2] = clear_position->z;
		if (halo2_physics_body_overlaps(body, candidate, body_rotation, (int)collision_layer, (int)(object_index & 0xFFFF), NULL, 0))
			continue;
		offset_point.x = clear_position->x + offset->i;
		offset_point.y = clear_position->y + offset->j;
		offset_point.z = clear_position->z + offset->k;
		if (collision_halo2_point_is_inside_solid(COLLISION_HALO2_CLEAR_POSITION_MASK, &offset_point, object_index, NONE))
			continue;
		if (root_point &&
			physlib_halo2_reach_blocked(root_point, &offset_point, collision_layer, reach_root, object_index, body))
		{
			continue;
		}
		/* K physlib_component_body_to_object: the object's origin, which
		for a main body on a node differs from the body's */
		if (on_node)
		{
			real_matrix4x3 body_matrix, object_matrix;

			physlib_halo2_body_matrix(candidate, body_rotation, &body_matrix);
			matrix4x3_multiply(&body_matrix, &inverse, &object_matrix);
			*clear_position = object_matrix.position;
		}
		object_halo2_location_for_point(clear_position, leaf_index, cluster_index);
		if (*cluster_index != NONE)
			return TRUE;
	}
	return FALSE;
}

/* K physlib_component_object_matrix_get (physlib_components.cpp @retail
0x1d4360) over K physlib_component_body_to_object (@retail 0x1d43d0): the
object's matrix as its main body places it (the main body's node's
inverse default transform after it); FALSE without a main body */
static boolean physlib_halo2_component_object_matrix(
	struct object_halo2 const *object,
	struct physlib_halo2_component const *component,
	real_matrix4x3 *result)
{
	real_matrix4x3 body_matrix, inverse;
	float position[3], rotation[4];

	if (component->main_body == NONE || component->main_body >= component->body_count)
		return FALSE;
	halo2_physics_body_get(component->bodies[component->main_body], position, rotation);
	physlib_halo2_body_matrix(position, rotation, &body_matrix);
	if (component->main_node != NONE && physlib_halo2_node_inverse(object, component->main_node, &inverse))
		matrix4x3_multiply(&body_matrix, &inverse, result);
	else
		*result = body_matrix;
	return TRUE;
}

/* K physlib_object_sync_body_placement (physlib_object_transform.cpp
@retail 0x1c4a80) over K physlib_component_reposition_bodies
(physlib_component_reposition.cpp @retail 0x1d3fc0): the bodies to the
object's placement. Locked rotation with no position given, and
machines without force, leave them. A lone root body takes the object's
place (ours: a character body keeps the identity turn, as
physlib_halo2_copy_physics_motion keeps it; K's lunge offset comes with
the lunge). Otherwise every body moves by the object's change, from the
place its main body gives it (K physlib_component_object_matrix_get
@retail 0x1d4360 over physlib_component_body_to_object @retail 0x1d43d0)
to its new one, so the bodies keep their poses to one another; after the
first move since a body was awake, their axes are made square again (K
k_component_normalize_axes). (A component fixed to the world by a joint
is rebuilt in K: the seam's joints aren't on components yet) */
void physlib_halo2_object_sync_body_placement(
	long object_index,
	boolean position_omitted,
	boolean force)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct physlib_halo2_component *component = object ? physlib_halo2_component_get(object->physics_component_index) : NULL;
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	float position[3], rotation[4];

	if (!component || !component->body_count)
		return;
	if ((component->flags & PHYSLIB_HALO2_COMPONENT_ROTATION_LOCKED) && position_omitted)
		return;
	if (header->type == _object_halo2_machine && !force)
		return;
	if (!(component->flags & PHYSLIB_HALO2_COMPONENT_SINGLE_ROOT_BODY))
	{
		real_matrix4x3 old_object, old_inverse, new_object, delta, old_body, new_body;
		long i;

		if (!physlib_halo2_component_object_matrix(object, component, &old_object))
			return;
		matrix4x3_from_point_and_vectors(&new_object, &object->position, &object->forward, &object->up);
		matrix4x3_inverse(&old_object, &old_inverse);
		matrix4x3_multiply(&new_object, &old_inverse, &delta);
		for (i = 0; i < component->body_count; i++)
		{
			halo2_physics_body_get(component->bodies[i], position, rotation);
			physlib_halo2_body_matrix(position, rotation, &old_body);
			matrix4x3_multiply(&delta, &old_body, &new_body);
			if (component->flags & PHYSLIB_HALO2_COMPONENT_NORMALIZE_AXES)
			{
				real projection;

				normalize3d(&new_body.forward);
				normalize3d(&new_body.up);
				projection = dot_product3d(&new_body.forward, &new_body.up);
				new_body.up.i -= new_body.forward.i * projection;
				new_body.up.j -= new_body.forward.j * projection;
				new_body.up.k -= new_body.forward.k * projection;
				normalize3d(&new_body.up);
			}
			position[0] = new_body.position.x;
			position[1] = new_body.position.y;
			position[2] = new_body.position.z;
			physlib_halo2_quaternion_from_axes(&new_body.forward, &new_body.up, rotation);
			halo2_physics_body_set(component->bodies[i], position, rotation, 0);
		}
		component->flags |= PHYSLIB_HALO2_COMPONENT_NORMALIZE_AXES;
		return;
	}
	position[0] = object->position.x;
	position[1] = object->position.y;
	position[2] = object->position.z;
	if (component->flags & PHYSLIB_HALO2_COMPONENT_ROTATION_LOCKED)
	{
		rotation[0] = rotation[1] = rotation[2] = 0.0f;
		rotation[3] = 1.0f;
	}
	else
	{
		physlib_halo2_quaternion_from_axes(&object->forward, &object->up, rotation);
	}
	halo2_physics_body_set(component->bodies[0], position, rotation, 0);
}

/* K physlib_world_step (@retail 0x1c3d30): one tick, then a late update
asked for each object whose body is awake (the seam's activation events
add the ones that fell asleep) */
void physlib_halo2_world_step(
	void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();
	long i, k;

	if (!physlib_halo2.world || !time)
		return;
	halo2_physics_world_step(time->seconds_per_tick);
	for (i = 0; i < PHYSLIB_HALO2_COMPONENT_LIMIT; i++)
	{
		struct physlib_halo2_component *component = &physlib_halo2.components[i];

		if (!(component->flags & PHYSLIB_HALO2_COMPONENT_USED))
			continue;
		for (k = 0; k < component->body_count; k++)
		{
			if (halo2_physics_body_active(component->bodies[k]))
				component->flags |= PHYSLIB_HALO2_COMPONENT_LATE_UPDATE;
		}
		if (component->flags & PHYSLIB_HALO2_COMPONENT_LATE_UPDATE)
		{
			struct object_halo2_header *header = object_halo2_header_get(physlib_halo2_object_root(component->object_index));

			if (header && (header->flags & OBJECT_HALO2_HEADER_ACTIVE))
				header->flags |= OBJECT_HALO2_HEADER_LATE_UPDATE;
		}
		component->flags &= ~PHYSLIB_HALO2_COMPONENT_LATE_UPDATE;
	}
}

void physlib_halo2_statistics(
	long *components,
	long *bodies,
	long *moving,
	long *awake,
	unsigned long *hash)
{
	long i, k;

	*components = *bodies = *moving = *awake = 0;
	for (i = 0; i < PHYSLIB_HALO2_COMPONENT_LIMIT; i++)
	{
		struct physlib_halo2_component const *component = &physlib_halo2.components[i];

		if (!(component->flags & PHYSLIB_HALO2_COMPONENT_USED))
			continue;
		(*components)++;
		for (k = 0; k < component->body_count; k++)
		{
			(*bodies)++;
			if (halo2_physics_body_layer(component->bodies[k]) != HALO2_LAYER_FIXED)
				(*moving)++;
			if (halo2_physics_body_active(component->bodies[k]))
				(*awake)++;
		}
	}
	*hash = physlib_halo2.world ? halo2_physics_state_hash() : 0;
}

/* K physlib_component_rigid_bodies_activate (physlib_components.cpp
@retail 0x1d1c60): a component in the world has its bodies woken (the
seam keeps no bodies outside its world, and waking a fixed one does
nothing). (ours) Only sleeping bodies: the seam's wake also starts an awake
body's count to sleep again, so a vehicle whose drive wakes it every tick
(K object_change_velocities_and_wake) would never sleep */
void physlib_halo2_component_rigid_bodies_activate(
	long component_index)
{
	struct physlib_halo2_component const *component = physlib_halo2_component_get(component_index);
	long i;

	if (!component || !physlib_halo2.world)
		return;
	for (i = 0; i < component->body_count; i++)
	{
		if (!halo2_physics_body_active(component->bodies[i]))
			halo2_physics_body_wake(component->bodies[i]);
	}
}

/* K physlib_component_find_node_body (physlib_component_node_body.cpp
@retail 0x183c60): the component body a hit on a node pushes, the highest
node with a body at or below the node (the first found kept even above
it); NONE without. (Each of our component bodies keeps one model body:
the first of a group) */
static long physlib_halo2_component_find_node_body(
	struct object_halo2 const *object,
	struct physlib_halo2_component const *component,
	long maximum_node_index)
{
	struct physics_model_halo2 const *model = physlib_halo2_object_physics_model(object);
	long i, best_node_index = NONE, best_body_index = NONE;

	if (maximum_node_index == NONE || !model)
		return NONE;
	for (i = 0; i < component->body_count; i++)
	{
		struct physics_model_rigid_body_halo2 const *rigid_body = TAG_BLOCK_HALO2_GET(&model->rigid_bodies,
			component->model_bodies[i], struct physics_model_rigid_body_halo2);

		if (rigid_body && rigid_body->node_index != NONE &&
			(best_node_index == NONE || (rigid_body->node_index <= maximum_node_index && rigid_body->node_index > best_node_index)))
		{
			best_node_index = rigid_body->node_index;
			best_body_index = i;
		}
	}
	return best_body_index;
}

boolean physlib_halo2_object_apply_impulse(
	long object_index,
	long node_index,
	real_point3d const *point,
	real_vector3d const *velocity_change,
	real_vector3d const *spin,
	long *owner_index,
	real_vector3d *linear_velocity,
	real_vector3d *angular_velocity)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	long root_index, i, count, indices[PHYSLIB_HALO2_COMPONENT_BODY_LIMIT];
	struct object_halo2 const *root;
	struct physlib_halo2_component *component;
	float change[3] = { 0.0f, 0.0f, 0.0f }, torque[3] = { 0.0f, 0.0f, 0.0f };
	boolean result = FALSE;

	if (!object || object->physics_component_index == NONE || !physlib_halo2.world)
		return FALSE;
	root_index = physlib_halo2_object_root(object_index);
	root = object_halo2_get(root_index);
	if (!root || !(component = physlib_halo2_component_get(root->physics_component_index)))
		return FALSE;
	if (velocity_change)
	{
		change[0] = velocity_change->i;
		change[1] = velocity_change->j;
		change[2] = velocity_change->k;
	}
	if (spin)
	{
		torque[0] = spin->i;
		torque[1] = spin->j;
		torque[2] = spin->k;
	}
	/* an attached object's changes scaled by the root's acceleration scale
	over its own (none at 0.001 or less) */
	if (root_index != object_index)
	{
		struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
		struct object_definition_halo2 const *root_definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, root->definition_index);

		if (definition && root_definition && definition->acceleration_scale > PHYSLIB_HALO2_MINIMUM_ACCELERATION_SCALE)
		{
			real scale = root_definition->acceleration_scale / definition->acceleration_scale;

			for (i = 0; i < 3; i++)
			{
				change[i] *= scale;
				torque[i] *= scale;
			}
		}
	}
	/* the sleeping component's bodies woken */
	for (i = 0; i < component->body_count; i++)
	{
		if (halo2_physics_body_active(component->bodies[i]))
			break;
	}
	if (i == component->body_count)
		physlib_halo2_component_rigid_bodies_activate(root->physics_component_index);
	count = 0;
	if (node_index != NONE && root_index == object_index)
	{
		long index = physlib_halo2_component_find_node_body(root, component, node_index);

		if (index != NONE)
			indices[count++] = index;
	}
	if (!count)
	{
		for (i = 0; i < component->body_count; i++)
			indices[count++] = i;
	}
	for (i = 0; i < count; i++)
	{
		long index = indices[i];
		int body = component->bodies[index];

		if (component->motions[index] == HALO2_MOTION_FIXED || component->motions[index] == HALO2_MOTION_KEYFRAMED)
			continue;
		/* an off-center push can turn the body too; a rotation lock keeps
		only the linear push and no spin */
		if (velocity_change)
		{
			float at[3];

			if (point && !(component->flags & PHYSLIB_HALO2_COMPONENT_ROTATION_LOCKED))
			{
				at[0] = point->x;
				at[1] = point->y;
				at[2] = point->z;
				halo2_physics_body_push(body, change, at);
			}
			else
			{
				halo2_physics_body_push(body, change, NULL);
			}
		}
		if (spin && !(component->flags & PHYSLIB_HALO2_COMPONENT_ROTATION_LOCKED))
		{
			float linear[3], angular[3];

			/* (K's torque add: here the spin joins the angular velocity) */
			halo2_physics_body_velocity(body, linear, angular);
			angular[0] += torque[0];
			angular[1] += torque[1];
			angular[2] += torque[2];
			halo2_physics_body_set_velocity(body, linear, angular);
		}
		if (index == component->main_body)
		{
			float linear[3], angular[3];

			halo2_physics_body_velocity(body, linear, angular);
			*owner_index = component->object_index;
			linear_velocity->i = linear[0];
			linear_velocity->j = linear[1];
			linear_velocity->k = linear[2];
			angular_velocity->i = angular[0];
			angular_velocity->j = angular[1];
			angular_velocity->k = angular[2];
			result = TRUE;
		}
	}
	return result;
}

void physlib_halo2_wake_all(
	float lift)
{
	long i, k;

	for (i = 0; i < PHYSLIB_HALO2_COMPONENT_LIMIT; i++)
	{
		struct physlib_halo2_component const *component = &physlib_halo2.components[i];

		if (!(component->flags & PHYSLIB_HALO2_COMPONENT_USED))
			continue;
		for (k = 0; k < component->body_count; k++)
		{
			if (lift != 0.0f && halo2_physics_body_layer(component->bodies[k]) != HALO2_LAYER_FIXED)
			{
				float position[3], rotation[4];

				halo2_physics_body_get(component->bodies[k], position, rotation);
				position[2] += lift;
				halo2_physics_body_set(component->bodies[k], position, rotation, 1);
			}
			halo2_physics_body_wake(component->bodies[k]);
		}
	}
}

/* the object a body the seam's queries hit belongs to (their user is the
component's index; the level's is none): NONE for the level */
long physlib_halo2_component_object(
	unsigned int user)
{
	struct physlib_halo2_component const *component = physlib_halo2_component_get((long)user);

	return component ? component->object_index : NONE;
}

/* (the machines', devices_halo2.c) K machine_keyframe_rigid_bodies
(machine_object_type.cpp @retail 0x115b10): each body follows its first
model body's node (the object's root matrix for NONE), snapped there with
its velocities cleared, or keyframed to arrive in one tick. A machine's
bodies are all keyframed (K tests each body's motion). TRUE when the
machine has bodies and node matrices */
boolean physlib_halo2_machine_keyframe_bodies(
	long object_index,
	boolean snap_immediately)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct physlib_halo2_component *component;
	struct physics_model_halo2 const *model;
	real_matrix4x3 const *node_matrices;
	real_matrix4x3 root;
	struct main_halo2_game_time const *time = main_halo2_game_time();
	float seconds = time ? time->seconds_per_tick : 1.0f / 30.0f;
	long node_matrix_count = 0;
	long i;

	if (!object || object->physics_component_index == NONE ||
		!(component = physlib_halo2_component_get(object->physics_component_index)) ||
		!(model = physlib_halo2_object_physics_model(object)) ||
		!(node_matrices = object_halo2_node_matrices_get(object_index, &node_matrix_count)))
	{
		return FALSE;
	}
	object_halo2_world_matrix(object_index, &root);
	for (i = 0; i < component->body_count; i++)
	{
		struct physics_model_rigid_body_halo2 const *rigid_body;
		real_matrix4x3 const *matrix = &root;
		float position[3], rotation[4];

		if (component->model_bodies[i] == NONE || component->motions[i] != HALO2_MOTION_KEYFRAMED)
			continue;
		rigid_body = TAG_BLOCK_HALO2_GET(&model->rigid_bodies, component->model_bodies[i], struct physics_model_rigid_body_halo2);
		if (!rigid_body)
			continue;
		if (rigid_body->node_index != NONE && rigid_body->node_index < node_matrix_count)
			matrix = &node_matrices[rigid_body->node_index];
		position[0] = matrix->position.x;
		position[1] = matrix->position.y;
		position[2] = matrix->position.z;
		physlib_halo2_quaternion_from_axes(&matrix->forward, &matrix->up, rotation);
		if (snap_immediately)
		{
			float const zero[3] = { 0.0f, 0.0f, 0.0f };

			halo2_physics_body_set_velocity(component->bodies[i], zero, zero);
			halo2_physics_body_set(component->bodies[i], position, rotation, 0);
		}
		else
		{
			/* K physlib_component_keyframe_body: the velocities that bring
			it there in one tick */
			halo2_physics_body_keyframe(component->bodies[i], position, rotation, seconds);
		}
	}
	return TRUE;
}

/* K machine_clear_keyframed_velocities (@retail 0x115c70), the bodies' part */
void physlib_halo2_machine_clear_keyframed_velocities(
	long object_index)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct physlib_halo2_component *component;
	float const zero[3] = { 0.0f, 0.0f, 0.0f };
	long i;

	if (!object || object->physics_component_index == NONE ||
		!(component = physlib_halo2_component_get(object->physics_component_index)))
	{
		return;
	}
	for (i = 0; i < component->body_count; i++)
	{
		if (component->motions[i] == HALO2_MOTION_KEYFRAMED)
			halo2_physics_body_set_velocity(component->bodies[i], zero, zero);
	}
}

#endif
