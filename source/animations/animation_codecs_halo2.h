/*
ANIMATION_CODECS_HALO2.H

Halo 2's pose sampling (kind 2, docs/halo2-engine.md): a clip's node
tracks decoded from the formats the maps store them in (Kirk's nine
codecs: static, uncompressed, quantized rotations, byte and word keyframes
and their reverse forms, blend screens), then written, blended or laid
over a pose of node orientations, with the parent corrections of the nodes
a clip places in object space and the node maps of inherited graphs.

The formats are the Xbox's, and MCC's maps store the same bytes (the clips'
data is in their tags there, the animation cache reads the Xbox's).

One difference from the Xbox, on purpose: Kirk's decoders normalize
rotations with the processor's approximate inverse square root (rsqrtps,
about 12 bits) and divide by a key interval with rcpss. Ours divide
exactly, so a pose is the same on every platform; it differs from the
Xbox's by that estimate's rounding.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/animation/animation_node_sampling.cpp, animation_channel_decoders.cpp,
animation_keyframe_decoders.cpp, animation_uncompressed_decoders.cpp,
K/include/animation/animation_node_decoders.h, animation_sampling.h,
animation_channel_decoders.h, K/src/base/math/quaternion_and_segment_math.cpp
and vector_basis_and_quaternion.cpp; each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __ANIMATION_CODECS_HALO2_H
#define __ANIMATION_CODECS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "animations/animation_graph_halo2.h"

/* ---------- constants */

enum
{
	/* K animation_graph_lookups.h k_animation_node_limit */
	ANIMATION_HALO2_NODE_LIMIT = 255,
	/* K animation_node_decoders.h k_animation_codec_count */
	ANIMATION_HALO2_CODEC_COUNT = 9,

	/* K e_animation_type */
	_animation_halo2_type_base = 0,
	_animation_halo2_type_overlay = 1,

	/* K e_animation_codec_storage */
	_animation_codec_halo2_static = 0,
	_animation_codec_halo2_per_frame,
	_animation_codec_halo2_keyframes,

	/* K animation_graph_lookups.h k_graph_inherits_only_rotations_except_root_flag */
	ANIMATION_GRAPH_HALO2_INHERITS_ONLY_ROTATIONS_EXCEPT_ROOT_FLAG = 1
};

/* ---------- structures */

/* K quaternionf */
struct animation_quaternion_halo2
{
	real i, j, k, w;
};

/* K real_quaternion_transform, rigid_transform_scaled and s_animation_output
(the same 0x20 bytes): a node's orientation relative to its parent */
struct animation_orientation_halo2
{
	struct animation_quaternion_halo2 rotation;
	real_point3d position;
	real scale;
};

/* K s_object_space_parent_node (animation_node_sampling.cpp, 0x1c): a node a
clip places in object space, and which parts of its children's transforms
it corrects (bits 0 rotation, 1 translation, 2 scale) */
struct animation_object_space_parent_halo2
{
	short node_index;
	unsigned short flags;
	short rotation[4];
	real_point3d translation;
	real scale;
};

/* ---------- prototypes/ANIMATION_CODECS_HALO2.C */

/* K g_animation_codec_table's names and storage kinds, NULL and NONE for a
byte past the table */
char const *animation_codec_halo2_name(long codec);
long animation_codec_halo2_storage(long codec);

/* K animation_graph_resolve_node_mapping (@retail 0x1daff0): the
inheritance whose node map places an inherited clip, NULL for the graph's
own clip or an inheritance without a usable map */
struct animation_graph_inheritance_halo2 *animation_graph_halo2_resolve_node_mapping(struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id);

/* K animation_sample_clip_nodes (@retail 0x2798a0): the clip's pose at frame
applied by weight to the nodes node_mask selects (NULL all) */
void animation_halo2_sample_clip_nodes(struct animation_data_halo2 const *data, real frame, real weight,
	struct animation_graph_halo2 *graph, struct animation_halo2 const *animation, long node_count,
	struct animation_graph_inheritance_halo2 const *inheritance, unsigned long const *node_mask,
	struct animation_orientation_halo2 *transforms, boolean interpolate, boolean blend_frames, real blend_frame,
	real blend_fraction);

/* K animation_graph_sample_frame (@retail 0x279d80): a clip of the graph at
frame; FALSE (the pose untouched) if its bytes can't be read */
boolean animation_graph_halo2_sample_frame(struct animation_graph_halo2 *graph, struct animation_in_graph_halo2 animation_id,
	long node_count, real frame, real weight, struct animation_graph_inheritance_halo2 const *inheritance,
	unsigned long const *node_mask, struct animation_orientation_halo2 *transforms, boolean interpolate);

/* K animation_sample_aiming_screen (@retail 0x279e40): the grid's pose for a
yaw (negative right) and pitch (negative down) in radians; FALSE (the pose
untouched) without the clip's bytes */
boolean animation_halo2_sample_aiming_screen(struct animation_blend_screen_halo2 const *screen,
	struct animation_graph_halo2 *graph, struct animation_in_graph_halo2 animation_id, long node_count, real yaw,
	real pitch, real weight, struct animation_graph_inheritance_halo2 const *inheritance, unsigned long const *node_mask,
	struct animation_orientation_halo2 *transforms);

/* K node_masks_combine (@retail 0x279d40): the two masks' common nodes, NULL
for all; two distinct masks give a shared buffer the next call overwrites */
unsigned long const *animation_halo2_node_masks_combine(unsigned long const *mask, unsigned long const *other);

/* K quaternion_product (vector_basis_and_quaternion.cpp @retail 0x11d820),
quaternion_transform_multiply (@retail 0x11dbb0: inner, then outer) and
quaternion_transform_invert (@retail 0x11dd80) */
void animation_quaternion_halo2_product(struct animation_quaternion_halo2 const *left,
	struct animation_quaternion_halo2 const *right, struct animation_quaternion_halo2 *out);
void animation_orientation_halo2_multiply(struct animation_orientation_halo2 const *outer,
	struct animation_orientation_halo2 *out, struct animation_orientation_halo2 const *inner);
void animation_orientation_halo2_invert(struct animation_orientation_halo2 const *in, struct animation_orientation_halo2 *out);

#endif

#endif
