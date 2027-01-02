/*
COLLISION_OBJECTS_HALO2.C

Halo 2's collision against objects (collision_objects_halo2.h). An
object's collision model ('coll') has regions; the object picks one
permutation of each (its region_permutations, through the model's
mappings), and each permutation has BSPs, each on a node of the object.
A trace or a point test goes into each selected BSP in its node's space.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/physics/collision_queries.cpp (collision_object_flags @retail
0x16b430, collision_flags_to_object_flags @retail 0x16b500,
collision_object_test @retail 0x168a10, collision_point_inside_objects
@retail 0x168e20, collision_result_set_surface @retail 0x168b40,
collision_trace_object_chain @retail 0x169510),
K/src/physics/collision_model_segment_trace.cpp
(collision_model_trace_segment @retail 0x1eff40),
K/src/physics/physlib_bsp_surface_keys.cpp
(s_collision_model_lookup::initialize @retail 0x1efb40,
collision_model_bsp_iterator_initialize @retail 0x1efbd0,
s_collision_model_walk::advance @retail 0x1efca0),
K/src/physics/collision_object_containment.cpp
(collision_model_is_point_inside @retail 0x1efdc0),
K/src/weapons/damage.cpp (object_lookup_model_material @retail 0xd8ae0),
K/src/base/math/matrix4x3.cpp (matrix4x3_invert).

Ours: every breakable surface of a model counts as intact, as the level's
(no breakage state yet).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "physics/collision_objects_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/object_definitions_halo2.h"
#include "../../port/common/halo2/definitions/model_definitions_halo2.h"
#include "../../port/common/halo2/definitions/collision_bsp_definitions_halo2.h"

#include <float.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

#define COLLISION_MODEL_HALO2_GROUP_TAG 0x636F6C6CUL /* 'coll' */

enum
{
	/* K collision_queries.cpp: the bits collision_object_flags makes */
	_collision_object_halo2_hidden_or_deleting_bit = 0,
	_collision_object_halo2_excluded_bit = 1,
	_collision_object_halo2_no_pathfinding_bit = 2,
	_collision_object_halo2_no_lightmap_bit = 3,
	_collision_object_halo2_depleted_biped_bit = 4,
	_collision_object_halo2_biped_copied_definition_bit = 5,
	_collision_object_halo2_crate_excluded_from_damage_bit = 6,

	/* K's s_collision_object view: the biped's flags word (its bit 3, copied
	from the definition) and the crate's (its bit 1) */
	COLLISION_OBJECT_HALO2_BIPED_FLAGS_OFFSET = 0x348,
	COLLISION_OBJECT_HALO2_BIPED_COPIED_DEFINITION_BIT = 3,
	COLLISION_OBJECT_HALO2_CRATE_FLAGS_OFFSET = 0x12C,
	COLLISION_OBJECT_HALO2_CRATE_SKIPS_DAMAGE_BIT = 1,
	/* K k_object_has_pathfinding_bit (object_datum.h; object_types_halo2.c
	names it for the scenery) */
	COLLISION_OBJECT_HALO2_HAS_PATHFINDING_BIT = 22,

	/* K k_model_region_limit, k_model_mapping_none, the key's fields */
	COLLISION_MODEL_HALO2_REGION_LIMIT = 16,
	COLLISION_MODEL_HALO2_MAPPING_NONE = 0xFF,
	COLLISION_MODEL_HALO2_KEY_NODE_MASK = 0xFF,
};

/* ---------- structures */

/* K s_collision_model_bsp_entry (collision_model_shapes.h) */
struct collision_model_halo2_bsp_entry
{
	signed char node_index;
	unsigned char unknown01[3];
	struct collision_bsp_halo2 bsp;
};
typedef char collision_model_halo2_bsp_entry_check[sizeof(struct collision_model_halo2_bsp_entry) == 0x44 ? 1 : -1];

/* K s_permutation_physics_shapes */
struct collision_model_halo2_permutation
{
	long unknown00;
	struct tag_block_halo2 bsps; /* collision_model_halo2_bsp_entry */
	struct tag_block_halo2 bsp_trees;
};
typedef char collision_model_halo2_permutation_check[sizeof(struct collision_model_halo2_permutation) == 0x14 ? 1 : -1];

/* K s_collision_model_region */
struct collision_model_halo2_region
{
	long name;
	struct tag_block_halo2 permutations; /* collision_model_halo2_permutation */
};
typedef char collision_model_halo2_region_check[sizeof(struct collision_model_halo2_region) == 0xC ? 1 : -1];

/* K s_collision_model_regions_view: the start of a 'coll' tag */
struct collision_model_halo2_view
{
	unsigned char unknown00[0x1C];
	struct tag_block_halo2 regions; /* collision_model_halo2_region */
};
typedef char collision_model_halo2_view_check[offsetof(struct collision_model_halo2_view, regions) == 0x1C ? 1 : -1];

/* K s_collision_model_lookup */
struct collision_model_halo2_lookup
{
	long object_index;
	struct model_definition_halo2 const *model;
	struct collision_model_halo2_view const *collision_model;
	signed char const *region_permutations;
	real_matrix4x3 const *matrices_by_node;
	long node_count; /* (ours: the matrices there are) */
};

/* K s_collision_model_walk */
struct collision_model_halo2_walk
{
	struct collision_model_halo2_view const *collision_model;
	signed char region_permutations[COLLISION_MODEL_HALO2_REGION_LIMIT];
	unsigned long bsp_key;
	struct collision_bsp_halo2 const *current_bsp;
};

/* K s_lookup_ray_result */
struct collision_model_halo2_ray
{
	unsigned long bsp_key;
	short node_index;
	short region_index;
	struct collision_bsp_halo2_trace hit;
};

/* ---------- private code */

static unsigned char const *collision_halo2_object_bytes(
	long object_index)
{
	return (unsigned char const *)object_halo2_get(object_index);
}

/* K s_collision_model_lookup::initialize (physlib_bsp_surface_keys.cpp
@retail 0x1efb40): both models, the region choices and the node matrices */
static boolean collision_model_halo2_lookup_initialize(
	struct collision_model_halo2_lookup *lookup,
	long object_index)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition;
	struct model_definition_halo2 const *model;
	struct collision_model_halo2_view const *collision_model;
	real_matrix4x3 const *matrices;
	long count = 0;

	if (!object || !(definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index)) ||
		definition->model.index == NONE || !(model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index)) ||
		model->collision_model_index == NONE ||
		!(collision_model = tag_get(COLLISION_MODEL_HALO2_GROUP_TAG, model->collision_model_index)))
	{
		return FALSE;
	}
	matrices = object_halo2_node_matrices_get(object_index, &count);
	if (!matrices || count <= 0)
		return FALSE;
	lookup->object_index = object_index;
	lookup->model = model;
	lookup->collision_model = collision_model;
	lookup->region_permutations = object->region_permutations.offset != NONE ?
		(signed char const *)collision_halo2_object_bytes(object_index) + object->region_permutations.offset : NULL;
	lookup->matrices_by_node = matrices;
	lookup->node_count = count;
	return TRUE;
}

/* K collision_model_bsp_iterator_initialize (@retail 0x1efbd0): the model
regions' choices mapped to the collision model's regions, the first 16;
an unmapped region or choice is left out (no choices: every region's
first permutation) */
static void collision_model_halo2_walk_initialize(
	struct collision_model_halo2_walk *walk,
	struct collision_model_halo2_lookup const *lookup)
{
	walk->collision_model = lookup->collision_model;
	walk->bsp_key = (unsigned long)NONE;
	walk->current_bsp = NULL;
	if (!lookup->region_permutations)
	{
		memset(walk->region_permutations, 0, sizeof(walk->region_permutations));
	}
	else if (!lookup->model)
	{
		memcpy(walk->region_permutations, lookup->region_permutations, sizeof(walk->region_permutations));
	}
	else
	{
		long count = lookup->model->regions.count <= COLLISION_MODEL_HALO2_REGION_LIMIT ?
			lookup->model->regions.count : COLLISION_MODEL_HALO2_REGION_LIMIT;
		long i;

		memset(walk->region_permutations, COLLISION_MODEL_HALO2_MAPPING_NONE, sizeof(walk->region_permutations));
		for (i = 0; i < count; i++)
		{
			struct model_region_halo2 const *region = TAG_BLOCK_HALO2_GET(&lookup->model->regions, i, struct model_region_halo2);
			long permutation_index = lookup->region_permutations[i];

			if (region && (unsigned char)region->collision_index != COLLISION_MODEL_HALO2_MAPPING_NONE &&
				permutation_index >= 0 && permutation_index < region->permutations.count)
			{
				struct model_permutation_halo2 const *permutation =
					TAG_BLOCK_HALO2_GET(&region->permutations, permutation_index, struct model_permutation_halo2);

				if (permutation && (unsigned char)permutation->collision_index != COLLISION_MODEL_HALO2_MAPPING_NONE &&
					region->collision_index >= 0 && region->collision_index < COLLISION_MODEL_HALO2_REGION_LIMIT)
				{
					walk->region_permutations[region->collision_index] = permutation->collision_index;
				}
			}
		}
	}
}

/* K s_collision_model_walk::advance (@retail 0x1efca0): the rest of this
permutation's BSPs, then the next region whose choice has any */
static boolean collision_model_halo2_walk_advance(
	struct collision_model_halo2_walk *walk)
{
	struct collision_model_halo2_view const *model = walk->collision_model;
	struct collision_model_halo2_permutation const *permutation = NULL;
	long current_region = NONE;
	long current_permutation = NONE;
	long next_bsp_index = 0;
	boolean search_next_region = TRUE;

	if (walk->bsp_key != (unsigned long)NONE)
	{
		struct collision_model_halo2_region const *region;
		long current_bsp_index = (walk->bsp_key >> 8) & 0xFF;

		current_region = (walk->bsp_key >> 24) & 0xFF;
		current_permutation = (walk->bsp_key >> 16) & 0xFF;
		region = TAG_BLOCK_HALO2_GET(&model->regions, current_region, struct collision_model_halo2_region);
		permutation = region ? TAG_BLOCK_HALO2_GET(&region->permutations, current_permutation,
			struct collision_model_halo2_permutation) : NULL;
		if (permutation && current_bsp_index + 1 < permutation->bsps.count)
		{
			next_bsp_index = current_bsp_index + 1;
			search_next_region = FALSE;
		}
	}
	if (search_next_region)
	{
		for (;;)
		{
			struct collision_model_halo2_region const *region;

			current_region = current_region == NONE ? 0 : current_region + 1;
			if (current_region >= model->regions.count)
			{
				current_region = NONE;
				break;
			}
			region = TAG_BLOCK_HALO2_GET(&model->regions, current_region, struct collision_model_halo2_region);
			current_permutation = current_region < COLLISION_MODEL_HALO2_REGION_LIMIT ?
				walk->region_permutations[current_region] : NONE;
			if (region && current_permutation >= 0 && current_permutation < region->permutations.count)
			{
				permutation = TAG_BLOCK_HALO2_GET(&region->permutations, current_permutation,
					struct collision_model_halo2_permutation);
				if (permutation && permutation->bsps.count > 0)
				{
					next_bsp_index = 0;
					break;
				}
			}
		}
	}
	if (current_region == NONE)
	{
		walk->current_bsp = NULL;
		walk->bsp_key = (unsigned long)NONE;
	}
	else
	{
		struct collision_model_halo2_bsp_entry const *entry =
			TAG_BLOCK_HALO2_GET(&permutation->bsps, next_bsp_index, struct collision_model_halo2_bsp_entry);

		/* from the high byte down: the region, permutation, BSP and node */
		walk->bsp_key = ((unsigned long)(current_region & 0xFF) << 24) | ((unsigned long)(current_permutation & 0xFF) << 16) |
			((unsigned long)(next_bsp_index & 0xFF) << 8) | (entry ? ((unsigned long)entry->node_index & 0xFF) : 0);
		walk->current_bsp = entry ? &entry->bsp : NULL;
	}
	return walk->current_bsp != NULL;
}

/* K matrix4x3_invert (matrix4x3.cpp): one single-precision reciprocal for
the three coordinates; a scale of 0 gives zeros */
static void collision_halo2_matrix_invert(
	real_matrix4x3 const *in,
	real_matrix4x3 *out)
{
	real x, y, z;
	real swap_value;

	if (in->scale == 0.0f)
	{
		memset(out, 0, sizeof(*out));
		return;
	}
	x = 0.0f - in->position.x;
	y = 0.0f - in->position.y;
	z = 0.0f - in->position.z;
	if (in->scale != 1.0f)
	{
		real inverse = 1.0f / in->scale;

		out->scale = inverse;
		x = x * inverse;
		y = y * inverse;
		z = z * inverse;
	}
	else
	{
		out->scale = 1.0f;
	}
	out->forward.i = in->forward.i;
	out->left.j = in->left.j;
	out->up.k = in->up.k;
	swap_value = in->left.i;
	out->left.i = in->forward.j;
	out->forward.j = swap_value;
	swap_value = in->up.i;
	out->up.i = in->forward.k;
	out->forward.k = swap_value;
	swap_value = in->up.j;
	out->up.j = in->left.k;
	out->left.k = swap_value;
	out->position.x = out->up.i * z + out->forward.i * x + out->left.i * y;
	out->position.y = out->forward.j * x + out->up.j * z + out->left.j * y;
	out->position.z = out->forward.k * x + out->up.k * z + out->left.k * y;
}

/* K transform4x3f_apply_point (collision_model_segment_trace.cpp) */
static void collision_halo2_apply_point(
	real_matrix4x3 const *matrix,
	real_point3d const *point,
	real_point3d *result)
{
	real x = point->x;
	real y = point->y;
	real z = point->z;
	real up_x, forward_x, left_x;

	if (matrix->scale != 1.0f)
	{
		x = matrix->scale * x;
		y = matrix->scale * y;
		z = matrix->scale * z;
	}
	up_x = matrix->up.i * z;
	forward_x = matrix->forward.i * x;
	left_x = matrix->left.i * y;
	result->x = up_x + forward_x + left_x + matrix->position.x;
	result->y = matrix->up.j * z + matrix->left.j * y + matrix->forward.j * x + matrix->position.y;
	result->z = matrix->up.k * z + matrix->left.k * y + matrix->forward.k * x + matrix->position.z;
}

/* K transform4x3f_apply_vector (collision_model_segment_trace.cpp) */
static void collision_halo2_apply_vector(
	real_matrix4x3 const *matrix,
	real_vector3d const *vector,
	real_vector3d *result)
{
	real i = vector->i;
	real j = vector->j;
	real k = vector->k;

	if (matrix->scale != 1.0f)
	{
		i *= matrix->scale;
		j *= matrix->scale;
		k *= matrix->scale;
	}
	result->i = matrix->up.i * k + matrix->left.i * j + matrix->forward.i * i;
	result->j = matrix->up.j * k + matrix->left.j * j + matrix->forward.j * i;
	result->k = matrix->up.k * k + matrix->left.k * j + matrix->forward.k * i;
}

static real_matrix4x3 const *collision_model_halo2_node_matrix(
	struct collision_model_halo2_lookup const *lookup,
	unsigned long bsp_key)
{
	long node = bsp_key & COLLISION_MODEL_HALO2_KEY_NODE_MASK;

	/* (ours: a node past the object's matrices takes its root) */
	return lookup->matrices_by_node + (node < lookup->node_count ? node : 0);
}

/* K collision_model_trace_segment (collision_model_segment_trace.cpp
@retail 0x1eff40): the nearest hit of the selected BSPs, each in its
node's space (the same fraction in every one). A miss leaves the fraction
at FLT_MAX */
static boolean collision_model_halo2_trace_segment(
	struct collision_model_halo2_lookup const *lookup,
	unsigned long test_flags,
	real_point3d const *point,
	real_vector3d const *segment_offset,
	struct collision_model_halo2_ray *result)
{
	struct collision_model_halo2_walk walk;
	boolean found = FALSE;

	result->hit.fraction = FLT_MAX;
	collision_model_halo2_walk_initialize(&walk, lookup);
	while (collision_model_halo2_walk_advance(&walk))
	{
		unsigned long bsp_key = walk.bsp_key;
		real_matrix4x3 inverse;
		real_point3d local_point;
		real_vector3d local_segment_offset;
		real fraction = result->hit.fraction;

		collision_halo2_matrix_invert(collision_model_halo2_node_matrix(lookup, bsp_key), &inverse);
		collision_halo2_apply_point(&inverse, point, &local_point);
		collision_halo2_apply_vector(&inverse, segment_offset, &local_segment_offset);
		if (collision_bsp_halo2_trace_segment(test_flags, walk.current_bsp, &result->hit, fraction, &local_point,
			&local_segment_offset))
		{
			result->bsp_key = bsp_key;
			result->node_index = (short)(bsp_key & COLLISION_MODEL_HALO2_KEY_NODE_MASK);
			result->region_index = (short)((bsp_key >> 24) & 0xFF);
			found = TRUE;
		}
	}
	return found;
}

/* K collision_model_is_point_inside (collision_object_containment.cpp
@retail 0x1efdc0): a selected BSP with no leaf at the point in its node's
space (the local origin for a node of zero scale) */
static boolean collision_model_halo2_is_point_inside(
	struct collision_model_halo2_lookup const *lookup,
	real_point3d const *point)
{
	struct collision_model_halo2_walk walk;

	collision_model_halo2_walk_initialize(&walk, lookup);
	while (collision_model_halo2_walk_advance(&walk))
	{
		real_matrix4x3 const *matrix = collision_model_halo2_node_matrix(lookup, walk.bsp_key);
		real_point3d local_point;

		if (matrix->scale != 0.0f)
		{
			real x = point->x - matrix->position.x;
			real y = point->y - matrix->position.y;
			real z = point->z - matrix->position.z;

			if (matrix->scale != 1.0f)
			{
				real inverse_scale = 1.0f / matrix->scale;

				x *= inverse_scale;
				y *= inverse_scale;
				z *= inverse_scale;
			}
			local_point.x = matrix->forward.k * z + matrix->forward.j * y + matrix->forward.i * x;
			local_point.y = matrix->left.k * z + matrix->left.j * y + matrix->left.i * x;
			local_point.z = matrix->up.k * z + matrix->up.j * y + matrix->up.i * x;
		}
		else
		{
			local_point.x = local_point.y = local_point.z = 0.0f;
		}
		if (object_halo2_bsp3d_find_leaf(walk.current_bsp, &local_point) == NONE)
			return TRUE;
	}
	return FALSE;
}

/* K object_lookup_model_material (damage.cpp @retail 0xd8ae0): the model
material's global material, NONE without a model */
static short collision_halo2_object_material(
	long object_index,
	long model_material_index)
{
	struct object_halo2 const *object = object_index != NONE ? object_halo2_get(object_index) : NULL;
	struct object_definition_halo2 const *definition =
		object ? tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index) : NULL;
	struct model_definition_halo2 const *model;
	unsigned char const *material;

	if (!definition || definition->model.index == NONE ||
		!(model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index)))
	{
		return NONE;
	}
	/* K s_model_surface_material: 0x14 bytes, the global material at +0x10 */
	material = tag_block_halo2_element(&model->materials, model_material_index, 0x14);
	return material ? *(short const *)(material + 0x10) : NONE;
}

/* K object_or_parent_hidden: the object or one of its parents is hidden or
going */
static boolean collision_halo2_object_or_parent_hidden(
	long object_index)
{
	while (object_index != NONE)
	{
		struct object_halo2_header const *header = object_halo2_header_get(object_index);
		struct object_halo2 const *object = object_halo2_get(object_index);

		if (!header || !object || (header->flags & OBJECT_HALO2_HEADER_PENDING_DELETION) ||
			((object->object_flags >> _object_halo2_hidden_bit) & 1))
		{
			return TRUE;
		}
		object_index = object->parent_index;
	}
	return FALSE;
}

/* K segment_intersects_sphere (quaternion_and_segment_math.cpp) */
static boolean collision_halo2_segment_meets_sphere(
	real_point3d const *start,
	real_vector3d const *displacement,
	real_point3d const *center,
	real radius)
{
	real_vector3d delta;
	real c, b, length_squared, discriminant, end_term;

	delta.i = start->x - center->x;
	delta.j = start->y - center->y;
	delta.k = start->z - center->z;
	c = delta.i * delta.i + delta.j * delta.j + delta.k * delta.k - radius * radius;
	if (c < 0.0f)
		return TRUE;
	b = delta.i * displacement->i + delta.j * displacement->j + delta.k * displacement->k;
	if (b >= 0.0f)
		return FALSE;
	length_squared = displacement->i * displacement->i + displacement->j * displacement->j + displacement->k * displacement->k;
	discriminant = b * b - length_squared * c;
	if (discriminant <= 0.0f)
		return FALSE;
	end_term = 0.0f - length_squared - b;
	if (end_term < 0.0f)
		return TRUE;
	return discriminant > end_term * end_term;
}

/* ---------- public code */

/* K collision_object_flags (collision_queries.cpp @retail 0x16b430) */
unsigned short collision_halo2_object_flags(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2 const *object = object_halo2_get(object_index);
	unsigned char const *bytes = (unsigned char const *)object;
	unsigned short result = 0;

	if (!header || !object)
		return 0;
	if ((header->flags & OBJECT_HALO2_HEADER_PENDING_DELETION) || ((object->object_flags >> _object_halo2_hidden_bit) & 1))
		result = 1 << _collision_object_halo2_hidden_or_deleting_bit;
	if ((object->object_flags >> _object_halo2_collision_exclusion_bit) & 1)
		result |= 1 << _collision_object_halo2_excluded_bit;
	if (!((object->object_flags >> COLLISION_OBJECT_HALO2_HAS_PATHFINDING_BIT) & 1))
		result |= 1 << _collision_object_halo2_no_pathfinding_bit;
	if (!((object->object_flags >> _object_halo2_has_lightmap_models_bit) & 1))
		result |= 1 << _collision_object_halo2_no_lightmap_bit;
	if (header->type == _object_halo2_biped)
	{
		if ((object->vitality_flags >> _object_halo2_body_depleted_bit) & 1)
			result |= 1 << _collision_object_halo2_depleted_biped_bit;
		if ((*(unsigned short const *)(bytes + COLLISION_OBJECT_HALO2_BIPED_FLAGS_OFFSET) >>
			COLLISION_OBJECT_HALO2_BIPED_COPIED_DEFINITION_BIT) & 1)
		{
			result |= 1 << _collision_object_halo2_biped_copied_definition_bit;
		}
	}
	else if (header->type == _object_halo2_crate)
	{
		if ((*(unsigned long const *)(bytes + COLLISION_OBJECT_HALO2_CRATE_FLAGS_OFFSET) >>
			COLLISION_OBJECT_HALO2_CRATE_SKIPS_DAMAGE_BIT) & 1)
		{
			result |= 1 << _collision_object_halo2_crate_excluded_from_damage_bit;
		}
	}
	return result;
}

/* K collision_flags_to_object_flags (@retail 0x16b500) */
unsigned short collision_halo2_flags_to_object_flags(
	unsigned long flags)
{
	unsigned short result = 1 << _collision_object_halo2_hidden_or_deleting_bit;

	if (flags & COLLISION_HALO2_SKIP_EXCLUDED_FLAG)
		result |= 1 << _collision_object_halo2_excluded_bit;
	if (flags & COLLISION_HALO2_REQUIRE_PATHFINDING_FLAG)
		result |= 1 << _collision_object_halo2_no_pathfinding_bit;
	if (flags & COLLISION_HALO2_REQUIRE_LIGHTMAP_FLAG)
		result |= 1 << _collision_object_halo2_no_lightmap_bit;
	if (flags & COLLISION_HALO2_SKIP_DEPLETED_BIPEDS_FLAG)
		result |= 1 << _collision_object_halo2_depleted_biped_bit;
	if (flags & COLLISION_HALO2_SKIP_BIPEDS_WITH_DEFINITION_BIT_SET_FLAG)
		result |= 1 << _collision_object_halo2_biped_copied_definition_bit;
	if (flags & COLLISION_HALO2_SKIP_CRATES_EXCLUDED_FROM_DAMAGE_FLAG)
		result |= 1 << _collision_object_halo2_crate_excluded_from_damage_bit;
	return result;
}

/* K collision_object_test (@retail 0x168a10) */
boolean collision_halo2_object_test(
	long object_index,
	unsigned long flags,
	long ignore_object_index,
	long other_ignored_object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2 const *object = object_halo2_get(object_index);
	unsigned short type_flags;

	if (!header || !object || object_index == ignore_object_index || object_index == other_ignored_object_index ||
		(header->flags & OBJECT_HALO2_HEADER_PENDING_DELETION) || ((object->object_flags >> _object_halo2_hidden_bit) & 1))
	{
		return FALSE;
	}
	if (!(flags & (1UL << (header->type + COLLISION_HALO2_FIRST_OBJECT_TYPE_BIT))))
		return FALSE;
	/* the same bits the record keeps, but the hidden one tested above */
	type_flags = collision_halo2_object_flags(object_index) & collision_halo2_flags_to_object_flags(flags) &
		~(1 << _collision_object_halo2_hidden_or_deleting_bit);
	return type_flags == 0;
}

/* K collision_point_inside_objects (collision_queries.cpp @retail 0x168e20):
a failed filter or sphere leaves out the subtree; a model miss doesn't */
boolean collision_halo2_point_inside_objects(
	long object_index,
	boolean skip_object_filters_and_bounds,
	unsigned long flags,
	real_point3d const *point,
	long ignore_object_index,
	long other_ignored_object_index)
{
	do
	{
		struct object_halo2 const *object = object_halo2_get(object_index);

		if (!object)
			return FALSE;
		if (!skip_object_filters_and_bounds)
		{
			real x, y, z;

			if (!collision_halo2_object_test(object_index, flags, ignore_object_index, other_ignored_object_index))
				goto next;
			x = object->world_bounding_sphere_center.x - point->x;
			y = object->world_bounding_sphere_center.y - point->y;
			z = object->world_bounding_sphere_center.z - point->z;
			if (!(x * x + y * y + z * z <= object->world_bounding_sphere_radius * object->world_bounding_sphere_radius))
				goto next;
		}
		{
			struct collision_model_halo2_lookup lookup;

			if (collision_model_halo2_lookup_initialize(&lookup, object_index) &&
				collision_model_halo2_is_point_inside(&lookup, point))
			{
				return TRUE;
			}
		}
		if (!(flags & COLLISION_HALO2_SKIP_CHILDREN_FLAG))
		{
			long child = object->first_child_index;

			if (child != NONE && !collision_halo2_object_or_parent_hidden(child) &&
				collision_halo2_point_inside_objects(child, FALSE, flags, point, ignore_object_index, other_ignored_object_index))
			{
				return TRUE;
			}
		}
	next:
		object_index = object->next_sibling_index;
	}
	while (object_index != NONE);
	return FALSE;
}

/* K collision_reference_get_data (@retail 0x168ce0), the object case, over
K collision_model_object_resolve_bsp_key (@retail 0x1efd80): the key's
region, permutation and BSP bytes (its node byte unused) */
struct collision_bsp_halo2 const *collision_halo2_object_hit_bsp(
	long object_index,
	unsigned long bsp_key)
{
	struct collision_model_halo2_lookup lookup;
	struct collision_model_halo2_region const *region;
	struct collision_model_halo2_permutation const *permutation;
	struct collision_model_halo2_bsp_entry const *entry;

	if (!collision_model_halo2_lookup_initialize(&lookup, object_index))
		return NULL;
	region = TAG_BLOCK_HALO2_GET(&lookup.collision_model->regions, (bsp_key >> 24) & 0xFF, struct collision_model_halo2_region);
	permutation = region ? TAG_BLOCK_HALO2_GET(&region->permutations, (bsp_key >> 16) & 0xFF,
		struct collision_model_halo2_permutation) : NULL;
	entry = permutation ? TAG_BLOCK_HALO2_GET(&permutation->bsps, (bsp_key >> 8) & 0xFF,
		struct collision_model_halo2_bsp_entry) : NULL;
	return entry ? &entry->bsp : NULL;
}

/* K collision_trace_object_chain (collision_queries.cpp @retail 0x169510),
with K collision_result_set_surface (@retail 0x168b40): the hit node's
matrix puts the model's plane in the world */
boolean collision_halo2_trace_object_chain(
	long object_index,
	boolean skip_object_filters_and_bounds,
	unsigned long flags,
	unsigned long test_flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	long other_ignored_object_index,
	struct collision_halo2_result *result)
{
	static struct collision_model_halo2_ray hit;
	boolean found = FALSE;

	do
	{
		struct object_halo2 const *object = object_halo2_get(object_index);

		if (!object)
			break;
		if (skip_object_filters_and_bounds ||
			(collision_halo2_object_test(object_index, flags, ignore_object_index, other_ignored_object_index) &&
				collision_halo2_segment_meets_sphere(point, vector, &object->world_bounding_sphere_center,
					object->world_bounding_sphere_radius)))
		{
			struct collision_model_halo2_lookup lookup;

			if (collision_model_halo2_lookup_initialize(&lookup, object_index) &&
				collision_model_halo2_trace_segment(&lookup, test_flags, point, vector, &hit) &&
				result->t > hit.hit.fraction)
			{
				real_matrix4x3 const *matrix = collision_model_halo2_node_matrix(&lookup, hit.bsp_key);
				real_plane3d const *plane = hit.hit.plane;
				real distance;

				result->type = _collision_halo2_hit_object;
				result->material_type = collision_halo2_object_material(object_index, hit.hit.material_index);
				result->geometry_instance_index = NONE;
				result->region_index = hit.region_index;
				result->node_index = hit.node_index;
				result->bsp_key = hit.bsp_key;
				result->struck_object_index = object_index;
				result->t = hit.hit.fraction;
				result->plane.n.i = matrix->up.i * plane->n.k + matrix->left.i * plane->n.j + matrix->forward.i * plane->n.i;
				result->plane.n.j = matrix->up.j * plane->n.k + matrix->left.j * plane->n.j + matrix->forward.j * plane->n.i;
				result->plane.n.k = matrix->up.k * plane->n.k + matrix->left.k * plane->n.j + matrix->forward.k * plane->n.i;
				distance = matrix->position.z * result->plane.n.k + plane->d * matrix->scale;
				distance += matrix->position.y * result->plane.n.j;
				distance += result->plane.n.i * matrix->position.x;
				result->plane.d = distance;
				if (hit.hit.plane_index & COLLISION_BSP_HALO2_PLANE_REVERSED_FLAG)
				{
					result->plane.n.i = 0.0f - result->plane.n.i;
					result->plane.n.j = 0.0f - result->plane.n.j;
					result->plane.n.k = 0.0f - result->plane.n.k;
					result->plane.d = 0.0f - result->plane.d;
				}
				result->leaf_index = hit.hit.leaf_index;
				result->surface_index = hit.hit.surface_index;
				result->plane_index = hit.hit.plane_index;
				result->surface_flags = hit.hit.surface_flags;
				result->breakable_index = hit.hit.breakable_index;
				result->bsp_material_index = hit.hit.material_index;
				found = TRUE;
				if (flags & COLLISION_HALO2_ANY_HIT_FLAG)
					return found;
			}
			if (!(flags & COLLISION_HALO2_SKIP_CHILDREN_FLAG))
			{
				long child_index = object_halo2_get(object_index)->first_child_index;

				if (child_index != NONE && collision_halo2_trace_object_chain(child_index, FALSE, flags, test_flags, point,
					vector, ignore_object_index, other_ignored_object_index, result))
				{
					found = TRUE;
					if (flags & COLLISION_HALO2_ANY_HIT_FLAG)
						return found;
				}
			}
		}
		object_index = object_halo2_get(object_index)->next_sibling_index;
	}
	while (object_index != NONE);
	return found;
}

#endif
