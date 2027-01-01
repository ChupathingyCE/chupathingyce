/*
ANIMATION_GRAPH_HALO2.H

Halo 2's animation graphs (kind 2, docs/halo2-engine.md): a graph's clips
found by mode, weapon class, weapon type and set with Kirk's "any"
fallbacks, their variants, their bytes (in the tag, or read into the
animation cache from the map), and the movement each frame stores.

The names given are the map's string ids: a caller with one of Kirk's
constants resolves it first (string_id_halo2_resolve, string_ids_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/animation/animation_graph_lookups.cpp, sorted_array.cpp,
animation_frame_motion.cpp, animation_cache.cpp; each function cites its
original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __ANIMATION_GRAPH_HALO2_H
#define __ANIMATION_GRAPH_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "../../port/common/halo2/definitions/definitions_halo2.h"

/* ---------- constants */

enum
{
	/* K animation_cache.cpp: 2 KB pages, 4 MB in the shared stage and 3 MB
	in a campaign's, 512 blocks */
	ANIMATION_CACHE_HALO2_PAGE_SHIFT = 11,
	ANIMATION_CACHE_HALO2_SHARED_SIZE = 0x400000,
	ANIMATION_CACHE_HALO2_CAMPAIGN_SIZE = 0x300000,
	ANIMATION_CACHE_HALO2_BLOCK_CAPACITY = 0x200,
	/* K animation_frame_motion.cpp: a frame's movement record (point2f,
	s_animation_xy_turn, s_animation_xyz_turn) */
	ANIMATION_HALO2_MOVEMENT_XY_SIZE = 0x8,
	ANIMATION_HALO2_MOVEMENT_XY_TURN_SIZE = 0xC,
	ANIMATION_HALO2_MOVEMENT_XYZ_TURN_SIZE = 0x10
};

/* ---------- structures */

/* K s_animation_data (s_animation_motion_data): a clip as the codecs and the
movement readers take it */
struct animation_data_halo2
{
	byte *data;
	struct animation_data_sizes_halo2 const *sizes;
	byte node_count;
	byte frame_info_type; /* _animation_halo2_movement_* */
	short frame_count;
};

/* K s_graph_weapon_type_iterator: step's bits put "any" in for the weapon
type (1), class (2) and mode (4); the search ends at 8 */
struct animation_weapon_type_iterator_halo2
{
	struct animation_graph_halo2 *graph;
	long mode;
	long weapon_class;
	long weapon_type;
	unsigned long step;
	struct animation_graph_mode_halo2 *mode_entry;
	struct animation_graph_mode_halo2 *class_entry;
};

/* K s_graph_pair_iterator: a limb marker and the marker it reaches; step
is the search's fallback ("any" for the class, then the mode, then both) */
struct animation_pair_iterator_halo2
{
	long marker_name;
	long target_marker_name;
	short index; /* NONE before the first pair */
	short step;
	long mode;
	long weapon_class;
};

/* ---------- prototypes/ANIMATION_GRAPH_HALO2.C */

/* K animation_marker_pair_iterator_reset: before the first pair */
void animation_pair_iterator_halo2_reset(struct animation_pair_iterator_halo2 *iterator);
/* K animation_graph_next_mode_pair (@retail 0x1dcf20): the next pair of the
iterator's mode, then of "any" */
boolean animation_graph_halo2_next_mode_pair(struct animation_graph_halo2 *graph,
	struct animation_pair_iterator_halo2 *iterator);
/* K animation_graph_next_weapon_pair (@retail 0x1dcfa0): the next pair of
the mode and weapon class, then "any" for the class, the mode, both */
boolean animation_graph_halo2_next_weapon_pair(struct animation_graph_halo2 *graph,
	struct animation_pair_iterator_halo2 *iterator);

/* the graph of a tag index ('jmad'), NULL none */
struct animation_graph_halo2 *animation_graph_halo2_get(long graph_tag_index);
/* K graph_inherited_get: the inherited graph at graph_index, NULL past the
list or for a missing tag */
struct animation_graph_halo2 *animation_graph_halo2_inherited(struct animation_graph_halo2 *graph, long graph_index);
/* K graph_animation_get, with the bounds the Xbox's leaves out: NULL for
NONE or past the graph's clips */
struct animation_halo2 *animation_graph_halo2_animation(struct animation_graph_halo2 *graph, long index);
/* K animation_graph_resolve_clip (@retail 0x1dd880): the graph a clip is in
and its entry, both NULL for none */
void animation_graph_halo2_resolve_clip(struct animation_graph_halo2 *graph, struct animation_in_graph_halo2 animation_id,
	struct animation_graph_halo2 **clip_graph, struct animation_halo2 **animation);

/* K s_graph_tag::transition_find (@retail 0x1dc8c0): the first transition
clip from the source set to the destination; index NONE none */
struct animation_in_graph_halo2 animation_graph_halo2_transition_find(struct animation_graph_halo2 *graph, long mode,
	long weapon_class, long weapon_type, long source_set, signed char source_key_0, signed char source_key_1,
	long destination_mode, long destination_set, signed char destination_key_0, signed char destination_key_1,
	signed char event_kind);
struct animation_orientation_halo2;
/* K animation_graph_get_initial_transform (@retail 0x1dd8f0): the root's
stored first frame (the identity and FALSE without one) */
boolean animation_graph_halo2_initial_transform(struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id, struct animation_orientation_halo2 *out);

/* K animation_graph_get_aiming_screen (@retail 0x1daf30): the clip's aiming
grid (Kirk's points past its name), NULL for none */
struct animation_blend_screen_halo2 const *animation_graph_halo2_get_aiming_screen(struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id);

/* K sorted_array_find_by_key (sorted_array.cpp @retail 0x1dd560): the
element of a block sorted by its first long, NULL none */
void *animation_halo2_sorted_find(struct tag_block_halo2 const *block, long key, long element_size);

/* K graph_weapon_type_iterate (@retail 0x2963f0) */
void animation_weapon_type_iterator_halo2_new(struct animation_weapon_type_iterator_halo2 *iterator,
	struct animation_graph_halo2 *graph, long mode, long weapon_class, long weapon_type);
struct animation_weapon_type_halo2 *animation_weapon_type_iterator_halo2_next(
	struct animation_weapon_type_iterator_halo2 *iterator, long *found_mode, long *found_weapon_class,
	long *found_weapon_type);

/* K s_graph_tag::animation_get (@retail 0x1db170) and overlay_get: a base
clip or overlay of the set, the names last tried in the found_ outputs
(each may be NULL); index NONE none */
struct animation_in_graph_halo2 animation_graph_halo2_animation_get(struct animation_graph_halo2 *graph, long mode,
	long weapon_class, long weapon_type, long set, long *found_mode, long *found_weapon_class, long *found_weapon_type);
struct animation_in_graph_halo2 animation_graph_halo2_overlay_get(struct animation_graph_halo2 *graph, long mode,
	long weapon_class, long weapon_type, long set, long *found_mode, long *found_weapon_class, long *found_weapon_type);
/* K s_graph_tag::animation_find (@retail 0x1dc790): a set's clip by item
(a hit's side) and animation (its variant) index; index NONE none */
struct animation_in_graph_halo2 animation_graph_halo2_animation_find(struct animation_graph_halo2 *graph, long mode,
	long weapon_class, long weapon_type, long set, long item_index, long animation_index, long *found_mode,
	long *found_weapon_class, long *found_weapon_type);
/* K s_graph_tag::animation_by_name (@retail 0x1dd0b0): the graph's own
clips, then its inherited graphs' in order */
struct animation_in_graph_halo2 animation_graph_halo2_animation_by_name(struct animation_graph_halo2 *graph, long name);

/* K animation_graph_get_variant_root and animation_graph_choose_variant
(@retail 0x1dd630) */
struct animation_in_graph_halo2 animation_graph_halo2_variant_root(struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id);
struct animation_in_graph_halo2 animation_graph_halo2_choose_variant(struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id, boolean use_deterministic_seed);

/* K animation_graph_get_clip_bytes (@retail 0x1dd7c0): the clip's data, in
the tag or read into the animation cache; NULL if it can't be read */
byte *animation_graph_halo2_clip_bytes(struct animation_graph_halo2 *graph, struct animation_in_graph_halo2 animation_id);
/* K animation_graph_get_codec_input (@retail 0x1ddb40): FALSE (out as it
was) without a clip or its bytes */
boolean animation_graph_halo2_codec_input(struct animation_data_halo2 *out, struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id);

/* K s_animation_motion_data::movement_get (animation_frame_motion.cpp
@retail 0x20aa70): a frame's movement and turn, zero for what the clip
doesn't store */
void animation_data_halo2_movement_get(struct animation_data_halo2 const *clip, long frame, real_vector3d *movement,
	real *turn);
/* K animation_compute_average_movement (@retail 0x20ab60) */
void animation_data_halo2_average_movement(struct animation_data_halo2 const *clip, real_vector3d *movement, real *turn);
/* (ours) the bytes a clip's parts take, movement and position keys
included: what its data must hold */
long animation_data_halo2_size(struct animation_data_sizes_halo2 const *sizes);

/* ---------- prototypes/ANIMATION_CACHE_HALO2.C */

/* K animation_cache_memory_initialize (@retail 0x123230) and
animation_cache_initialize (@retail 0x123180) for the map's stage; K
animation_cache_memory_dispose (@retail 0x1232e0) */
boolean animation_cache_halo2_initialize_for_new_map(boolean campaign);
void animation_cache_halo2_dispose_from_old_map(void);
/* K animation_cache_update: the cache's clock a tick on */
void animation_cache_halo2_update(void);
/* K animation_cache_get_resource (@retail 0x1237e0): a resource's block,
read now if it isn't in the cache; NULL if it can't be */
void *animation_cache_halo2_get_resource(struct animation_resource_halo2 *resource);
/* (ours) the reads and the blocks freed, for the logs and tests */
void animation_cache_halo2_statistics(long *reads, long *evictions);

#endif

#endif
