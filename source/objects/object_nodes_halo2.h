/*
OBJECT_NODES_HALO2.H

Halo 2's object node matrices (kind 2, docs/halo2-engine.md): each node of
an object's model in the world, built after physics from the model's
default pose with the object's animation sampled over it, below the
object's placement and the node of the parent it is attached to.

For other systems: object_halo2_node_matrices_get gives the matrices (the
Xbox's layout, K transform4x3f = real_matrix4x3). The render model's
default pose stays the fallback for an object that has none.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/objects/object_transforms.cpp (object_nodes_build_from_pose,
object_sample_animation_pose, object_build_root_matrix,
object_nodes_complete_for_rendering), K/src/base/math/matrix4x3.cpp
(matrix4x3_from_rigid_transform), K/src/objects/render_model_nodes_and_permutations.cpp
(render_model_get_default_orientations); each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __OBJECT_NODES_HALO2_H
#define __OBJECT_NODES_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

/* ---------- prototypes/OBJECT_NODES_HALO2.C */

/* the provider: the object's node matrices in the world and their count,
NULL (count 0) for an object without them. A model's deferred nodes (K
s_model_tag_view.deferred_node_mask: fingers and the like) keep their
default pose here until object_halo2_nodes_complete_for_rendering */
real_matrix4x3 const *object_halo2_node_matrices_get(long object_index, long *count);

/* K object_nodes_get: the matrices to write */
real_matrix4x3 *object_halo2_nodes_get(long object_index, long *count);
/* K object_adjust_node_matrices (@retail 0xbe1d0) */
void object_halo2_adjust_node_matrices(long object_index);

/* K object_nodes_build_from_pose (@retail 0xbd090) */
void object_halo2_nodes_build_from_pose(long object_index);
/* K object_refresh_nodes_and_bounds (object_memory_and_update.cpp @retail
0xbd020), the nodes: the object's, then its children's except machines'
(the bounds come with their system) */
void object_halo2_refresh_nodes(long object_index);
/* K object_nodes_complete_for_rendering (@retail 0xbd610), its deferred
nodes' part: an object that left them out samples them now and rebuilds
their matrices in place. For the renderer, before it reads the matrices */
void object_halo2_nodes_complete_for_rendering(long object_index);
/* K object_orientations_from_matrices (object_transforms.cpp @retail
0xbfa40): the node orientations rebuilt from the node matrices (node_mask
NULL: every node) */
void object_halo2_orientations_from_matrices(long object_index, unsigned long const *node_mask);
/* K item_set_preserve_node_orientations (items.cpp): keep the node
orientations as physics leaves them, or give them back to animation */
void object_halo2_set_keeps_node_orientations(long object_index, boolean keep);
boolean object_halo2_keeps_node_orientations(long object_index);

/* K unit_action_align_to_root (@retail 0xee460), its nodes' part: the
upright place and flat heading from the root node (FALSE without nodes),
and the root's saved pose reset to the model's default */
boolean object_halo2_root_alignment(long object_index, real_point3d *position, real_vector3d *forward);
void object_halo2_reset_root_pose(long object_index);

struct animation_orientation_halo2;
/* K object_blend_node_orientations (@retail 0xba350): blend from the
current pose over the seconds */
void object_halo2_blend_node_orientations(long object_index, real seconds);
/* K object_cancel_pose_blend (@retail 0xba3d0) */
void object_halo2_cancel_pose_blend(long object_index);
/* the object's current orientations, with the saved pose in previous (NULL,
count 0, without them) */
struct animation_orientation_halo2 *object_halo2_pose_orientations_get(long object_index,
	struct animation_orientation_halo2 **previous, long *count);

/* K matrix4x3_from_rigid_transform (matrix4x3.cpp @retail 0x1421f0): a node
orientation (rotation i j k w, position, scale) as a matrix, Kirk's way
(Halo 1's matrix4x3_from_orientation is its transpose) */
void object_halo2_matrix_from_orientation(real_matrix4x3 *out, real const rotation[4], real_point3d const *position,
	real scale);

#endif

#endif
