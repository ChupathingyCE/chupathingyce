/*
OBJECT_NODES_HALO2.C

Halo 2's object node matrices (object_nodes_halo2.h). Each function cites
its original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later).

Not here yet, each labeled where Kirk calls it: the nodes physics places
(K physlib_component_update_node_matrices: the bodies follow the nodes
here, physlib_halo2.c), ragdolls, the types' root adjustments (K
object_dispatch_adjust_root_matrix), the network's smoothed position, and the unit overlays and eyes of
K object_nodes_complete_for_rendering.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

/* ---------- headers */

#include "cseries.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "objects/object_types_halo2.h"
#include "objects/object_functions_halo2.h"
#include "animations/animation_state_halo2.h"
#include "animations/animation_codecs_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/render/render_definitions_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

#define RENDER_MODEL_NODES_HALO2_GROUP_TAG 0x6D6F6465UL /* 'mode' */
/* K matrix4x3.cpp k_quaternion_norm_squared_epsilon */
#define OBJECT_NODES_HALO2_QUATERNION_EPSILON 0.0001f

enum
{
	/* K object_datum.h */
	_object_nodes_halo2_keeps_node_orientations_bit = 29,
	_object_nodes_halo2_has_deferred_nodes_bit = 30,
	/* K s_model_tag_view deferred_node_mask (model_tag.h CHECK_OFFSET 0xa4) */
	OBJECT_NODES_HALO2_MODEL_DEFERRED_MASK_OFFSET = 0xA4,
	/* K s_animation internal_flags: the clip places the root in the world */
	OBJECT_NODES_HALO2_ABSOLUTE_ROOT_FLAG = 0x2,
	OBJECT_NODES_HALO2_MATRIX_SIZE = 0x34
};

typedef char object_nodes_halo2_matrix_check[sizeof(real_matrix4x3) == OBJECT_NODES_HALO2_MATRIX_SIZE ? 1 : -1];

/* ---------- globals */

/* K g_scratch_pose: the pose of an object that doesn't keep one */
static struct animation_orientation_halo2 object_nodes_halo2_scratch_pose[ANIMATION_HALO2_NODE_LIMIT];

/* ---------- private code */

static struct model_definition_halo2 const *object_nodes_halo2_model(
	struct object_halo2 const *object)
{
	struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);

	if (!definition || definition->model.index == NONE)
		return NULL;
	return tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index);
}

static struct render_model_tag_halo2 const *object_nodes_halo2_render_model(
	struct model_definition_halo2 const *model)
{
	if (!model || model->render_model_index == NONE)
		return NULL;
	return tag_get(RENDER_MODEL_NODES_HALO2_GROUP_TAG, model->render_model_index);
}

static real_matrix4x3 *object_nodes_halo2_matrices(
	struct object_halo2 *object,
	long *count)
{
	*count = 0;
	if (object->node_matrices.offset == NONE || object->node_matrices.size < OBJECT_NODES_HALO2_MATRIX_SIZE)
		return NULL;
	*count = (unsigned short)object->node_matrices.size / OBJECT_NODES_HALO2_MATRIX_SIZE;
	return (real_matrix4x3 *)((unsigned char *)object + object->node_matrices.offset);
}

static struct animation_orientation_halo2 *object_nodes_halo2_orientations(
	struct object_halo2 *object,
	long *count)
{
	*count = 0;
	if (object->orientations.offset == NONE || object->orientations.size < (short)sizeof(struct animation_orientation_halo2))
		return NULL;
	*count = (unsigned short)object->orientations.size / (long)sizeof(struct animation_orientation_halo2);
	return (struct animation_orientation_halo2 *)((unsigned char *)object + object->orientations.offset);
}

/* K render_model_get_default_orientations (render_model_nodes_and_permutations.cpp
@retail 0x16d940) */
static void object_nodes_halo2_default_orientations(
	struct render_model_tag_halo2 const *render_model,
	struct animation_orientation_halo2 *orientations,
	long count)
{
	long i;

	for (i = 0; i < render_model->nodes.count && i < count; i++)
	{
		struct render_model_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&render_model->nodes, i, struct render_model_node_halo2);

		if (!node)
			break;
		orientations[i].rotation.i = node->default_rotation[0];
		orientations[i].rotation.j = node->default_rotation[1];
		orientations[i].rotation.k = node->default_rotation[2];
		orientations[i].rotation.w = node->default_rotation[3];
		orientations[i].position.x = node->default_translation[0];
		orientations[i].position.y = node->default_translation[1];
		orientations[i].position.z = node->default_translation[2];
		orientations[i].scale = 1.0f;
	}
}

static void object_nodes_halo2_orientation_matrix(
	real_matrix4x3 *out,
	struct animation_orientation_halo2 const *orientation)
{
	real rotation[4];

	rotation[0] = orientation->rotation.i;
	rotation[1] = orientation->rotation.j;
	rotation[2] = orientation->rotation.k;
	rotation[3] = orientation->rotation.w;
	object_halo2_matrix_from_orientation(out, rotation, &orientation->position, orientation->scale);
}

/* K object_build_root_matrix (object_transforms.cpp @retail 0xbdc40): the
placement, below the parent's node; the parent's scale moves the object
but its size and mirroring don't pass on */
static void object_nodes_halo2_build_root_matrix(
	real_point3d const *position,
	real_vector3d const *forward,
	real_vector3d const *up,
	real scale,
	boolean mirrored,
	real_matrix4x3 const *parent,
	boolean parent_mirrored,
	real_matrix4x3 *out)
{
	real_matrix4x3 translation, rotation, temporary;

	matrix4x3_identity(&translation);
	translation.position = *position;
	rotation.scale = 1.0f;
	rotation.forward = *forward;
	rotation.left.i = up->j * forward->k - forward->j * up->k;
	rotation.left.j = forward->i * up->k - up->i * forward->k;
	rotation.left.k = forward->j * up->i - forward->i * up->j;
	rotation.up = *up;
	rotation.position.x = 0.0f;
	rotation.position.y = 0.0f;
	rotation.position.z = 0.0f;
	if (mirrored)
	{
		rotation.left.i = 0.0f - rotation.left.i;
		rotation.left.j = 0.0f - rotation.left.j;
		rotation.left.k = 0.0f - rotation.left.k;
	}
	if (scale != 1.0f)
	{
		matrix4x3_identity(&temporary);
		temporary.scale = scale;
		matrix4x3_multiply(&rotation, &temporary, &rotation);
	}
	if (parent)
	{
		if (parent->scale != 1.0f || parent_mirrored)
		{
			temporary = *parent;
			if (temporary.scale != 1.0f)
			{
				translation.position.x *= temporary.scale;
				translation.position.y *= temporary.scale;
				translation.position.z *= temporary.scale;
				temporary.scale = 1.0f;
			}
			if (parent_mirrored)
			{
				temporary.left.i = 0.0f - temporary.left.i;
				temporary.left.j = 0.0f - temporary.left.j;
				temporary.left.k = 0.0f - temporary.left.k;
			}
			parent = &temporary;
		}
		matrix4x3_multiply(parent, &translation, out);
		matrix4x3_multiply(out, &rotation, out);
	}
	else
	{
		matrix4x3_multiply(&translation, &rotation, out);
	}
}

/* K object_node_transform: the parent's node matrix an attached object hangs
from, NULL without one */
static real_matrix4x3 const *object_nodes_halo2_parent_matrix(
	struct object_halo2 const *object,
	boolean *parent_mirrored)
{
	struct object_halo2 *parent;
	real_matrix4x3 const *matrices;
	long count, node;

	*parent_mirrored = FALSE;
	if (object->parent_index == NONE || !(parent = object_halo2_get(object->parent_index)))
		return NULL;
	*parent_mirrored = (parent->object_flags >> _object_halo2_mirrored_bit) & 1;
	matrices = object_nodes_halo2_matrices(parent, &count);
	node = object->attached_node_index;
	if (!matrices || node < 0 || node >= count)
		node = 0;
	return matrices ? &matrices[node] : NULL;
}

static long object_nodes_halo2_highest_set_bit(
	unsigned long const *mask,
	long count)
{
	long i;

	for (i = count - 1; i >= 0; i--)
	{
		if (mask[i >> 5] & (1UL << (i & 31)))
			return i;
	}
	return NONE;
}

/* K object_sample_animation_pose (object_transforms.cpp @retail 0xbdb60):
the object's animation into the orientations of the nodes the mask
selects (NULL all), the function animations
(object_functions_halo2.c), then each type's adjustment, then the pose
blend from the saved pose */
static void object_nodes_halo2_sample_animation_pose(
	long object_index,
	struct animation_state_halo2 const *state,
	unsigned long const *node_mask,
	long node_count,
	struct animation_orientation_halo2 *orientations)
{
	struct animation_channel_halo2 const *channel = &state->channels[_animation_state_halo2_channel_base];

	if (node_mask)
	{
		long highest = object_nodes_halo2_highest_set_bit(node_mask, node_count);

		if (highest >= 0 && highest + 1 < node_count)
			node_count = highest + 1;
	}
	if (!node_count)
		return;
	if (state->graph_tag_index != NONE && channel->graph_tag_index != NONE && channel->animation_id.index != NONE)
		animation_state_halo2_sample(state, 1.0f, node_mask, node_count, orientations);
	/* (K's state is writable here: the function animations' channels
	start from it) */
	object_halo2_apply_function_animations(object_index, (struct animation_state_halo2 *)state, node_mask, node_count,
		orientations);
	object_halo2_dispatch_adjust_node_orientations(object_index, node_mask, node_count, orientations);
	/* an active blend starts from the saved pose */
	if (state->pose_blend.duration_ticks && !(state->pose_blend.blend_flags & ANIMATION_BLEND_COUNTER_HALO2_HAS_FINISHED_FLAG))
	{
		struct object_halo2 *object = object_halo2_get(object_index);

		if (object->previous_orientations.offset != NONE)
		{
			animation_blend_halo2_node_orientations(&state->pose_blend, node_count, node_mask,
				(struct animation_orientation_halo2 const *)((unsigned char *)object + object->previous_orientations.offset),
				orientations);
		}
	}
}

static void object_nodes_halo2_model_deferred_mask(
	struct model_definition_halo2 const *model,
	unsigned long mask[ANIMATION_HALO2_NODE_MASK_WORDS])
{
	unsigned int raw[ANIMATION_HALO2_NODE_MASK_WORDS];
	long i;

	memcpy(raw, (unsigned char const *)model + OBJECT_NODES_HALO2_MODEL_DEFERRED_MASK_OFFSET, sizeof(raw));
	for (i = 0; i < ANIMATION_HALO2_NODE_MASK_WORDS; i++)
		mask[i] = raw[i];
}

/* K quaternion_from_matrix3x3 (matrix4x3.cpp @retail 0x141f60): the axes'
rotation, w not negative; near a half turn from the largest diagonal */
static void object_nodes_halo2_quaternion_from_axes(
	real_matrix4x3 const *matrix,
	struct animation_orientation_halo2 *out)
{
	real elements[9];
	real quaternion[3];
	real trace = matrix->left.j + matrix->forward.i + matrix->up.k;

	elements[0] = matrix->forward.i; elements[1] = matrix->forward.j; elements[2] = matrix->forward.k;
	elements[3] = matrix->left.i; elements[4] = matrix->left.j; elements[5] = matrix->left.k;
	elements[6] = matrix->up.i; elements[7] = matrix->up.j; elements[8] = matrix->up.k;
	if (trace > 0.0f)
	{
		real root = (real)(sqrt(trace + 1.0f) * 0.5f);
		real inverse = 0.25f / root;

		out->rotation.w = root;
		out->rotation.i = (matrix->left.k - matrix->up.j) * inverse;
		out->rotation.j = (matrix->up.i - matrix->forward.k) * inverse;
		out->rotation.k = (matrix->forward.j - matrix->left.i) * inverse;
	}
	else
	{
		long major = 0, next, third;
		real root, inverse;

		if (matrix->left.j > matrix->forward.i)
			major = 1;
		if (matrix->up.k > elements[major * 4])
			major = 2;
		next = (major + 1) % 3;
		third = (major + 2) % 3;
		root = (real)(sqrt(elements[major * 4] - elements[next * 4] - elements[third * 4] + 1.0f) * 0.5f);
		inverse = 0.25f / root;
		quaternion[major] = root;
		out->rotation.w = (elements[next * 3 + third] - elements[third * 3 + next]) * inverse;
		quaternion[next] = (elements[major * 3 + next] + elements[next * 3 + major]) * inverse;
		quaternion[third] = (elements[major * 3 + third] + elements[third * 3 + major]) * inverse;
		out->rotation.i = quaternion[0];
		out->rotation.j = quaternion[1];
		out->rotation.k = quaternion[2];
	}
	if (out->rotation.w < 0.0f)
	{
		out->rotation.w = 0.0f - out->rotation.w;
		out->rotation.i = 0.0f - out->rotation.i;
		out->rotation.j = 0.0f - out->rotation.j;
		out->rotation.k = 0.0f - out->rotation.k;
	}
}

/* ---------- public code */

/* K matrix4x3_from_rigid_transform (matrix4x3.cpp @retail 0x1421f0), its
rotation as K matrix3x3_from_quaternion (@retail 0x141e10); Kirk's 2 / n
is a reciprocal estimate refined once, ours is exact */
void object_halo2_matrix_from_orientation(
	real_matrix4x3 *out,
	real const rotation[4],
	real_point3d const *position,
	real scale)
{
	real norm_squared = rotation[0] * rotation[0] + rotation[1] * rotation[1] + rotation[2] * rotation[2] +
		rotation[3] * rotation[3];

	if (norm_squared > OBJECT_NODES_HALO2_QUATERNION_EPSILON)
	{
		real s = 2.0f / norm_squared;
		real xs = rotation[0] * s, ys = rotation[1] * s, zs = rotation[2] * s;
		real wx = rotation[3] * xs, wy = rotation[3] * ys, wz = rotation[3] * zs;
		real xx = rotation[0] * xs, xy = rotation[0] * ys, xz = rotation[0] * zs;
		real yy = rotation[1] * ys, yz = rotation[1] * zs, zz = rotation[2] * zs;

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
	else
	{
		out->forward.i = 1.0f;
		out->forward.j = 0.0f;
		out->forward.k = 0.0f;
		out->left.i = 0.0f;
		out->left.j = 1.0f;
		out->left.k = 0.0f;
		out->up.i = 0.0f;
		out->up.j = 0.0f;
		out->up.k = 1.0f;
	}
	out->scale = scale;
	out->position = *position;
}

real_matrix4x3 const *object_halo2_node_matrices_get(
	long object_index,
	long *count)
{
	struct object_halo2 *object = object_index == NONE ? NULL : object_halo2_get(object_index);
	long found = 0;
	real_matrix4x3 const *matrices = object ? object_nodes_halo2_matrices(object, &found) : NULL;

	if (count)
		*count = matrices ? found : 0;
	return matrices;
}

/* K object_nodes_get: the same, to write */
real_matrix4x3 *object_halo2_nodes_get(
	long object_index,
	long *count)
{
	struct object_halo2 *object = object_index == NONE ? NULL : object_halo2_get(object_index);
	long found = 0;
	real_matrix4x3 *matrices = object ? object_nodes_halo2_matrices(object, &found) : NULL;

	if (count)
		*count = matrices ? found : 0;
	return matrices;
}

/* K object_adjust_node_matrices (object_memory_and_update.cpp @retail
0xbe1d0): a model with a render model and a graph lets its types adjust
the built matrices */
void object_halo2_adjust_node_matrices(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct model_definition_halo2 const *model = object ? object_nodes_halo2_model(object) : NULL;

	if (model && model->render_model_index != NONE && model->animation_graph_index != NONE)
	{
		long count;
		real_matrix4x3 *nodes = object_halo2_nodes_get(object_index, &count);

		object_halo2_dispatch_adjust_node_matrices(object_index, count, nodes);
	}
}

/* K object_nodes_build_from_pose (object_transforms.cpp @retail 0xbd090).
(Physics goes first in Kirk's, writing the nodes its bodies place; and a
biped's frozen ragdoll keeps its matrices: neither is here, see the file's
notice) */
void object_halo2_nodes_build_from_pose(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct model_definition_halo2 const *model;
	struct render_model_tag_halo2 const *render_model;
	struct animation_orientation_halo2 *orientations;
	real_matrix4x3 *matrices;
	real_matrix4x3 const *parent;
	boolean parent_mirrored, stores_orientations = TRUE, root_absolute = FALSE;
	long node_count, orientation_count, node;

	if (!object || !(matrices = object_nodes_halo2_matrices(object, &node_count)))
		return;
	object->object_flags &= ~(1UL << _object_nodes_halo2_has_deferred_nodes_bit);
	orientations = object_nodes_halo2_orientations(object, &orientation_count);
	if (!orientations)
	{
		orientations = object_nodes_halo2_scratch_pose;
		orientation_count = ANIMATION_HALO2_NODE_LIMIT;
		stores_orientations = FALSE;
	}
	model = object_nodes_halo2_model(object);
	render_model = object_nodes_halo2_render_model(model);
	parent = object_nodes_halo2_parent_matrix(object, &parent_mirrored);
	if (render_model)
	{
		long render_count = render_model->nodes.count;

		if (render_count > node_count)
			render_count = node_count;
		if (render_count > orientation_count)
			render_count = orientation_count;
		/* the pose: the default orientations, the animation over them */
		if (!((object->object_flags >> _object_nodes_halo2_keeps_node_orientations_bit) & 1))
		{
			struct animation_state_halo2 const *state = animation_state_halo2_get(object_index);

			object_nodes_halo2_default_orientations(render_model, orientations, render_count);
			/* K object_is_settling_after_creation: awake_ticks still count */
			if (state && object->awake_ticks == 0 && state->graph_tag_index != NONE)
			{
				unsigned long sample_mask[ANIMATION_HALO2_NODE_MASK_WORDS];
				unsigned long const *mask = NULL;
				struct animation_channel_halo2 const *base = &state->channels[_animation_state_halo2_channel_base];

				/* an object that keeps its pose leaves the model's deferred
				nodes out, for rendering to sample when it needs them */
				if (stores_orientations)
				{
					long i, empty = TRUE;

					object_nodes_halo2_model_deferred_mask(model, sample_mask);
					for (i = 0; i < ANIMATION_HALO2_NODE_MASK_WORDS; i++)
						empty &= sample_mask[i] == 0;
					if (!empty)
					{
						for (i = 0; i < ANIMATION_HALO2_NODE_MASK_WORDS; i++)
							sample_mask[i] = ~sample_mask[i] & 0xFFFFFFFFUL;
						for (i = node_count; i < ANIMATION_HALO2_NODE_MASK_WORDS * 32; i++)
							sample_mask[i >> 5] &= ~(1UL << (i & 31));
						mask = sample_mask;
					}
				}
				object_nodes_halo2_sample_animation_pose(object_index, state, mask, render_count, orientations);
				if (mask)
					object->object_flags |= 1UL << _object_nodes_halo2_has_deferred_nodes_bit;
				/* the base clip alone says whether the root is absolute */
				if (animation_channel_halo2_valid(base))
				{
					struct animation_halo2 const *clip = animation_channel_halo2_get_clip(base);

					root_absolute = clip && (clip->internal_flags & OBJECT_NODES_HALO2_ABSOLUTE_ROOT_FLAG);
				}
			}
		}
		if (!render_model->nodes.count)
		{
			memset(&orientations[0], 0, sizeof(orientations[0]));
			orientations[0].rotation.w = 1.0f;
			orientations[0].scale = 1.0f;
		}
		/* the root, in the world itself or below the placement. (Kirk's
		shows a client's object at the network's smoothed place, and the
		types adjust the root: neither is here) */
		if (root_absolute)
		{
			object_nodes_halo2_orientation_matrix(&matrices[0], &orientations[0]);
		}
		else
		{
			real_matrix4x3 base, root;

			object_nodes_halo2_build_root_matrix(&object->position, &object->forward, &object->up, object->scale,
				(object->object_flags >> _object_halo2_mirrored_bit) & 1, parent, parent_mirrored, &base);
			object_nodes_halo2_orientation_matrix(&root, &orientations[0]);
			matrix4x3_multiply(&base, &root, &matrices[0]);
		}
		/* the other nodes, each below its parent */
		for (node = 1; node < render_count; node++)
		{
			struct render_model_node_halo2 const *render_node = TAG_BLOCK_HALO2_GET(&render_model->nodes, node,
				struct render_model_node_halo2);
			real_matrix4x3 local;

			if (!render_node || render_node->parent_node_index < 0 || render_node->parent_node_index >= node)
				continue;
			object_nodes_halo2_orientation_matrix(&local, &orientations[node]);
			matrix4x3_multiply(&matrices[render_node->parent_node_index], &local, &matrices[node]);
		}
	}
	else
	{
		/* without a render model only the root */
		object_nodes_halo2_build_root_matrix(&object->position, &object->forward, &object->up, object->scale,
			(object->object_flags >> _object_halo2_mirrored_bit) & 1, parent, parent_mirrored, &matrices[0]);
	}
}

/* K object_blend_node_orientations (object_attachment.cpp @retail 0xba350):
blend from the current pose over the seconds, and wake the object. A blend
with more time left goes on */
void object_halo2_blend_node_orientations(
	long object_index,
	real seconds)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct animation_state_halo2 *state = animation_state_halo2_get(object_index);
	long count;
	struct animation_orientation_halo2 *orientations;

	if (!object || !state || !object_nodes_halo2_model(object) ||
		!(orientations = object_nodes_halo2_orientations(object, &count)) || object->previous_orientations.offset == NONE)
	{
		return;
	}
	animation_state_halo2_begin_pose_blend(state, seconds, count,
		(struct animation_orientation_halo2 *)((unsigned char *)object + object->previous_orientations.offset), orientations);
	object_halo2_wake(object_index);
}

/* K object_cancel_pose_blend (object_regions.cpp @retail 0xba3d0): the new
pose shows at once */
void object_halo2_cancel_pose_blend(
	long object_index)
{
	struct animation_state_halo2 *state = animation_state_halo2_get(object_index);

	if (!state)
		return;
	state->pose_blend.duration_ticks = 0;
	state->pose_blend.progress_ticks = 0;
	state->pose_blend.blend_flags = 0;
	object_halo2_wake(object_index);
}

/* the pose the update blends a transition's end from: the object's current
orientations and the saved ones (NULL, count 0, without them) */
struct animation_orientation_halo2 *object_halo2_pose_orientations_get(
	long object_index,
	struct animation_orientation_halo2 **previous,
	long *count)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct animation_orientation_halo2 *orientations;

	*previous = NULL;
	*count = 0;
	if (!object || !(orientations = object_nodes_halo2_orientations(object, count)) || object->previous_orientations.offset == NONE)
	{
		*count = 0;
		return NULL;
	}
	*previous = (struct animation_orientation_halo2 *)((unsigned char *)object + object->previous_orientations.offset);
	return orientations;
}

/* K unit_action_align_to_root (unit_actions.cpp @retail 0xee460), the
nodes' part: the place and heading that stand the object upright on its
root node (the root's place less its default height; the root's turn
with the model's own root turn removed, flattened, world forward if
none), and then the root's saved pose put back to its default */
boolean object_halo2_root_alignment(
	long object_index,
	real_point3d *position,
	real_vector3d *forward)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct render_model_tag_halo2 const *render_model = object ? object_nodes_halo2_render_model(object_nodes_halo2_model(object)) : NULL;
	struct render_model_node_halo2 const *root = render_model ?
		TAG_BLOCK_HALO2_GET(&render_model->nodes, 0, struct render_model_node_halo2) : NULL;
	real_matrix4x3 const *matrices;
	real_matrix4x3 inverse, matrix;
	long count = 0;

	if (!root || !(matrices = object_nodes_halo2_matrices(object, &count)) || count <= 0)
		return FALSE;
	memcpy(&inverse, root->inverse, sizeof(inverse));
	*position = matrices[0].position;
	position->z = position->z - root->default_translation[2];
	matrix4x3_multiply(&matrices[0], &inverse, &matrix);
	*forward = matrix.forward;
	forward->k = 0.0f;
	if (normalize3d(forward) == 0.0f)
	{
		forward->i = 1.0f;
		forward->j = 0.0f;
		forward->k = 0.0f;
	}
	return TRUE;
}

void object_halo2_reset_root_pose(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct render_model_tag_halo2 const *render_model = object ? object_nodes_halo2_render_model(object_nodes_halo2_model(object)) : NULL;
	struct render_model_node_halo2 const *root = render_model ?
		TAG_BLOCK_HALO2_GET(&render_model->nodes, 0, struct render_model_node_halo2) : NULL;
	struct animation_orientation_halo2 *pose;

	if (!root || object->previous_orientations.offset == NONE)
		return;
	pose = (struct animation_orientation_halo2 *)((unsigned char *)object + object->previous_orientations.offset);
	pose->position.x = root->default_translation[0];
	pose->position.y = root->default_translation[1];
	pose->position.z = root->default_translation[2];
	pose->rotation.i = root->default_rotation[0];
	pose->rotation.j = root->default_rotation[1];
	pose->rotation.k = root->default_rotation[2];
	pose->rotation.w = root->default_rotation[3];
}

/* K object_refresh_nodes_and_bounds (object_memory_and_update.cpp @retail
0xbd020) */
void object_halo2_refresh_nodes(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	long child;

	if (!object)
		return;
	object_halo2_nodes_build_from_pose(object_index);
	object_halo2_update_bounding_sphere(object_index);
	for (child = object_halo2_get(object_index)->first_child_index; child != NONE;)
	{
		struct object_halo2 *child_object = object_halo2_get(child);

		if (!child_object)
			break;
		if (!(OBJECT_HALO2_TYPE_BIT(child_object->object_type) & OBJECT_HALO2_TYPE_BIT(_object_halo2_machine)))
			object_halo2_refresh_nodes(child);
		child = object_halo2_get(child)->next_sibling_index;
	}
}

/* K object_nodes_complete_for_rendering (object_transforms.cpp @retail
0xbd610): the deferred nodes' part. (Kirk's samples them only when one of
the sections drawn needs one; ours whenever the object left them out. The
unit overlays and the eyes are not here) */
void object_halo2_nodes_complete_for_rendering(
	long object_index)
{
	struct object_halo2 *object = object_index == NONE ? NULL : object_halo2_get(object_index);
	struct model_definition_halo2 const *model;
	struct render_model_tag_halo2 const *render_model;
	struct animation_state_halo2 const *state;
	struct animation_orientation_halo2 *orientations;
	real_matrix4x3 *matrices;
	unsigned long mask[ANIMATION_HALO2_NODE_MASK_WORDS];
	long node_count, orientation_count, node;

	if (!object || !((object->object_flags >> _object_nodes_halo2_has_deferred_nodes_bit) & 1) || object->awake_ticks > 0 ||
		((object->object_flags >> _object_nodes_halo2_keeps_node_orientations_bit) & 1))
	{
		return;
	}
	model = object_nodes_halo2_model(object);
	render_model = object_nodes_halo2_render_model(model);
	state = animation_state_halo2_get(object_index);
	matrices = object_nodes_halo2_matrices(object, &node_count);
	orientations = object_nodes_halo2_orientations(object, &orientation_count);
	if (!render_model || !state || !matrices || !orientations)
		return;
	if (node_count > orientation_count)
		node_count = orientation_count;
	if (node_count > render_model->nodes.count)
		node_count = render_model->nodes.count;
	object->object_flags &= ~(1UL << _object_nodes_halo2_has_deferred_nodes_bit);
	object_nodes_halo2_model_deferred_mask(model, mask);
	object_nodes_halo2_sample_animation_pose(object_index, state, mask, node_count, orientations);
	for (node = 1; node < node_count; node++)
	{
		struct render_model_node_halo2 const *render_node;
		real_matrix4x3 local;

		if (!(mask[node >> 5] & (1UL << (node & 31))))
			continue;
		render_node = TAG_BLOCK_HALO2_GET(&render_model->nodes, node, struct render_model_node_halo2);
		if (!render_node || render_node->parent_node_index < 0 || render_node->parent_node_index >= node)
			continue;
		object_nodes_halo2_orientation_matrix(&local, &orientations[node]);
		matrix4x3_multiply(&matrices[render_node->parent_node_index], &local, &matrices[node]);
	}
}


/* K object_orientations_from_matrices (object_transforms.cpp @retail
0xbfa40): each node's orientation from the node matrices, relative to its
parent node or, for a root, to the object's root matrix, so animation can
go on where physics left the nodes. node_mask NULL: every node */
void object_halo2_orientations_from_matrices(
	long object_index,
	unsigned long const *node_mask)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct model_definition_halo2 const *model;
	struct render_model_tag_halo2 const *render_model;
	struct animation_orientation_halo2 *orientations;
	real_matrix4x3 *matrices;
	real_matrix4x3 const *parent;
	real_matrix4x3 root, inverse_root, inverse_parent, relative;
	boolean parent_mirrored;
	long count, matrix_count, i;

	if (!object || object->orientations.offset == NONE)
		return;
	model = object_nodes_halo2_model(object);
	render_model = object_nodes_halo2_render_model(model);
	if (!render_model)
		return;
	orientations = object_nodes_halo2_orientations(object, &count);
	matrices = object_nodes_halo2_matrices(object, &matrix_count);
	if (!orientations || !matrices)
		return;
	/* K's port: no more than the model's nodes (and, ours, the matrices) */
	if (count > render_model->nodes.count)
		count = render_model->nodes.count;
	if (count > matrix_count)
		count = matrix_count;
	parent = object_nodes_halo2_parent_matrix(object, &parent_mirrored);
	object_nodes_halo2_build_root_matrix(&object->position, &object->forward, &object->up, object->scale,
		(object->object_flags >> _object_halo2_mirrored_bit) & 1, parent, parent_mirrored, &root);
	matrix4x3_inverse(&root, &inverse_root);
	for (i = 0; i < count; i++)
	{
		struct render_model_node_halo2 const *node;

		if (node_mask && !(node_mask[i >> 5] & (1UL << (i & 31))))
			continue;
		node = TAG_BLOCK_HALO2_GET(&render_model->nodes, i, struct render_model_node_halo2);
		if (!node)
			break;
		if (node->parent_node_index != NONE && node->parent_node_index >= 0 && node->parent_node_index < count)
		{
			matrix4x3_inverse(&matrices[node->parent_node_index], &inverse_parent);
			matrix4x3_multiply(&inverse_parent, &matrices[i], &relative);
		}
		else
		{
			matrix4x3_multiply(&inverse_root, &matrices[i], &relative);
		}
		object_nodes_halo2_quaternion_from_axes(&relative, &orientations[i]);
		orientations[i].position = relative.position;
		orientations[i].scale = relative.scale;
	}
}

/* K item_set_preserve_node_orientations (items.cpp, inline): whether the
object keeps its node orientations as physics leaves them instead of
having them animated. Clearing a set flag first rebuilds the orientations
from the matrices. Nothing for an object without stored orientations */
void object_halo2_set_keeps_node_orientations(
	long object_index,
	boolean keep)
{
	struct object_halo2 *object = object_index == NONE ? NULL : object_halo2_get(object_index);

	if (!object || object->orientations.offset == NONE)
		return;
	if (keep)
	{
		object->object_flags |= 1UL << _object_nodes_halo2_keeps_node_orientations_bit;
	}
	else
	{
		if ((object->object_flags >> _object_nodes_halo2_keeps_node_orientations_bit) & 1)
			object_halo2_orientations_from_matrices(object_index, NULL);
		object->object_flags &= ~(1UL << _object_nodes_halo2_keeps_node_orientations_bit);
	}
}

/* whether the object keeps its node orientations (K object_datum.h
_object_keeps_node_orientations_bit) */
boolean object_halo2_keeps_node_orientations(
	long object_index)
{
	struct object_halo2 const *object = object_halo2_get(object_index);

	return object && ((object->object_flags >> _object_nodes_halo2_keeps_node_orientations_bit) & 1);
}

#endif
