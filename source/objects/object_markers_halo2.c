/*
OBJECT_MARKERS_HALO2.C

Halo 2's object markers (object_markers_halo2.h).

The nodes are the object's node matrices (object_nodes_halo2.h); an
object without them falls back to the render model's default pose. Still
temporary (labeled): a region's marker counts
for the default permutation (0) only, not the object's chosen permutation.
The parent's markers for an attached object (K object_get_marker_source)
are not searched.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/objects/object_attachment.cpp (object_find_markers @retail 0xb8d30),
K/src/animation/render_model_attachment_transforms.cpp (the markers' placement),
K/src/base/math/matrix4x3.cpp,
K/include/rendering/render_model_tag.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "objects/object_markers_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/render/render_definitions_halo2.h"

#include <stddef.h>
#include <string.h>

/* ---------- constants */

#define RENDER_MODEL_MARKERS_HALO2_GROUP_TAG 0x6D6F6465UL /* 'mode' */

enum
{
	/* K s_render_model_tag_view marker_group_count (0x58) and marker_groups */
	RENDER_MODEL_HALO2_MARKER_GROUPS_OFFSET = 0x58,
	OBJECT_MARKERS_HALO2_NODE_LIMIT = 256,
};

/* ---------- structures */

/* K s_render_model_marker: a named place relative to a node; region NONE is
always shown */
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
typedef char render_model_marker_halo2_size_check[sizeof(struct render_model_marker_halo2) == 0x24 ? 1 : -1];

/* K s_render_model_marker_group: the model's markers of one name */
struct render_model_marker_group_halo2
{
	long name;
	struct tag_block_halo2 markers; /* render_model_marker_halo2 */
};
typedef char render_model_marker_group_halo2_size_check[sizeof(struct render_model_marker_group_halo2) == 0xC ? 1 : -1];

/* ---------- private code */

static struct render_model_tag_halo2 const *object_markers_halo2_render_model(
	long object_index)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition = object ? tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index) : NULL;
	struct model_definition_halo2 const *model;

	if (!definition || definition->model.index == NONE)
		return NULL;
	model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index);
	if (!model || model->render_model_index == NONE)
		return NULL;
	return tag_get(RENDER_MODEL_MARKERS_HALO2_GROUP_TAG, model->render_model_index);
}

/* K matrix3x3_from_quaternion (K/src/base/math/matrix4x3.cpp @retail
0x141e10) with a
translation and a scale of 1, as K render_model_build_marker_transform
builds a marker's. (Halo 1's matrix4x3_from_orientation turns the other
way: its rotation is this one's transpose) */
static void object_markers_halo2_matrix_from_quaternion(
	real_matrix4x3 *matrix,
	real const rotation[4],
	real const translation[3])
{
	real norm_squared = rotation[0] * rotation[0] + rotation[1] * rotation[1] +
		rotation[2] * rotation[2] + rotation[3] * rotation[3];
	real scale = norm_squared > 0.0001f ? 2.0f / norm_squared : 0.0f;
	real xs = rotation[0] * scale, ys = rotation[1] * scale, zs = rotation[2] * scale;
	real wx = rotation[3] * xs, wy = rotation[3] * ys, wz = rotation[3] * zs;
	real xx = rotation[0] * xs, xy = rotation[0] * ys, xz = rotation[0] * zs;
	real yy = rotation[1] * ys, yz = rotation[1] * zs, zz = rotation[2] * zs;

	matrix->scale = 1.0f;
	matrix->forward.i = 1.0f - (yy + zz);
	matrix->left.i = xy - wz;
	matrix->up.i = xz + wy;
	matrix->forward.j = xy + wz;
	matrix->left.j = 1.0f - (xx + zz);
	matrix->up.j = yz - wx;
	matrix->forward.k = xz - wy;
	matrix->left.k = yz + wx;
	matrix->up.k = 1.0f - (xx + yy);
	matrix->position.x = translation[0];
	matrix->position.y = translation[1];
	matrix->position.z = translation[2];
}

/* the default pose's node in the object's space: its parents' default
orientations in turn (as render_model_halo2.c's default pose) */
static boolean object_markers_halo2_node_matrix(
	struct render_model_tag_halo2 const *model,
	long node_index,
	real_matrix4x3 *matrix)
{
	long chain[OBJECT_MARKERS_HALO2_NODE_LIMIT];
	long depth = 0;
	long k;

	matrix4x3_identity(matrix);
	while (node_index >= 0 && node_index < model->nodes.count && depth < OBJECT_MARKERS_HALO2_NODE_LIMIT)
	{
		struct render_model_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&model->nodes, node_index,
			struct render_model_node_halo2);

		if (!node)
			return FALSE;
		chain[depth++] = node_index;
		node_index = node_index == 0 ? NONE : node->parent_node_index;
	}
	for (k = depth - 1; k >= 0; k--)
	{
		struct render_model_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&model->nodes, chain[k],
			struct render_model_node_halo2);
		real_matrix4x3 local, parent = *matrix;

		object_markers_halo2_matrix_from_quaternion(&local, node->default_rotation, node->default_translation);
		matrix4x3_multiply(&parent, &local, matrix);
	}
	return TRUE;
}

/* ---------- public code */

void object_halo2_world_matrix(
	long object_index,
	real_matrix4x3 *matrix)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	real_point3d position;

	object_halo2_world_position(object_index, &position);
	matrix4x3_from_point_and_vectors(matrix, &position, &object->forward, &object->up);
	if (object->scale > 0.0f)
		matrix->scale = object->scale;
}

long object_halo2_find_markers(
	long object_index,
	long name,
	struct object_marker_halo2 *markers,
	long count)
{
	struct render_model_tag_halo2 const *model = object_markers_halo2_render_model(object_index);
	real_matrix4x3 world, node;
	long found = 0, node_count = 0;
	/* the object's node matrices (S5i's provider), the default pose without them */
	real_matrix4x3 const *nodes = object_halo2_node_matrices_get(object_index, &node_count);

	object_halo2_world_matrix(object_index, &world);
	if (model && name)
	{
		struct tag_block_halo2 const *groups = (struct tag_block_halo2 const *)
			((unsigned char const *)model + RENDER_MODEL_HALO2_MARKER_GROUPS_OFFSET);
		long g, m;

		for (g = 0; g < groups->count && !found; g++)
		{
			struct render_model_marker_group_halo2 const *group = TAG_BLOCK_HALO2_GET(groups, g,
				struct render_model_marker_group_halo2);

			if (!group || group->name != name)
				continue;
			for (m = 0; m < group->markers.count && found < count; m++)
			{
				struct render_model_marker_halo2 const *marker = TAG_BLOCK_HALO2_GET(&group->markers, m,
					struct render_model_marker_halo2);
				real_matrix4x3 object_space;

				if (!marker || (marker->region_index != NONE && marker->permutation_index != 0))
					continue;
				if (nodes && marker->node_index < node_count)
				{
					markers[found].node_index = marker->node_index;
					object_markers_halo2_matrix_from_quaternion(&markers[found].node_matrix, marker->rotation, marker->translation);
					matrix4x3_multiply(&nodes[marker->node_index], &markers[found].node_matrix, &markers[found].matrix);
					found++;
					continue;
				}
				if (!object_markers_halo2_node_matrix(model, marker->node_index, &node))
					continue;
				markers[found].node_index = marker->node_index;
				object_markers_halo2_matrix_from_quaternion(&markers[found].node_matrix, marker->rotation, marker->translation);
				matrix4x3_multiply(&node, &markers[found].node_matrix, &object_space);
				matrix4x3_multiply(&world, &object_space, &markers[found].matrix);
				found++;
			}
		}
	}
	if (!found && count > 0)
	{
		/* K's fallback: the object's first node */
		markers[0].node_index = 0;
		matrix4x3_identity(&markers[0].node_matrix);
		if (nodes && node_count > 0)
			markers[0].matrix = nodes[0];
		else if (model && object_markers_halo2_node_matrix(model, 0, &node))
			matrix4x3_multiply(&world, &node, &markers[0].matrix);
		else
			markers[0].matrix = world;
		if (!name)
			found = 1;
	}
	return found;
}

#endif
