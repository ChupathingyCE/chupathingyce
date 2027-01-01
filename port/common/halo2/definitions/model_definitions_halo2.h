/*
MODEL_DEFINITIONS_HALO2.H

Halo 2's model tags ('hlmt'): what an object's model names (its render,
collision, animation and physics tags) and the counts that size a new
object (nodes, regions, damage regions). Only the fields the engine reads
so far are named; the rest keep Kirk's offsets.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/include/objects/model_tag.h (s_model_tag_view,
s_damage_info).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __MODEL_DEFINITIONS_HALO2_H
#define __MODEL_DEFINITIONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "tag_links_halo2.h"

/* ---------- constants */

#define MODEL_DEFINITION_HALO2_GROUP_TAG 0x686C6D74UL /* 'hlmt' */

/* ---------- structures */

/* A model's damage info: its vitality, shields and damage regions. Only the
regions' count is read so far (K s_damage_info) */
struct model_damage_info_halo2
{
	byte unknown00[0xBC];
	struct tag_block_halo2 regions; /* 0xbc: one s_object_region_state each in a live object */
	byte unknowncc[0xF8 - 0xC4];
};
HALO2_CHECK_OFFSET(struct model_damage_info_halo2, regions.count, 0xBC);
HALO2_CHECK_SIZE(struct model_damage_info_halo2, 0xF8);

/* A variant's choice of one look (K s_model_variant_alternative,
render_model_nodes_and_permutations.cpp): an alternative to its entry's
permutation, for a damage state and state flags */
struct model_variant_alternative_halo2
{
	byte unknown00[4];
	signed char permutation_index;
	byte state_flags;
	word damage_state;
	byte unknown08[4];
	long effect_tag_index;
	long effect_marker_name;
	real weight;
};
HALO2_CHECK_OFFSET(struct model_variant_alternative_halo2, permutation_index, 0x4);
HALO2_CHECK_OFFSET(struct model_variant_alternative_halo2, effect_tag_index, 0xC);
HALO2_CHECK_SIZE(struct model_variant_alternative_halo2, 0x18);

/* One entry of a variant's region (K s_model_variant_permutation): a
permutation of the model's region, its weight, its alternatives */
struct model_variant_permutation_halo2
{
	byte unknown00[4];
	signed char permutation_index;
	byte unknown05[3];
	real weight;
	struct tag_block_halo2 alternatives; /* 0x0c, model_variant_alternative_halo2 */
	byte unknown14[0x20 - 0x14];
};
HALO2_CHECK_OFFSET(struct model_variant_permutation_halo2, weight, 0x8);
HALO2_CHECK_OFFSET(struct model_variant_permutation_halo2, alternatives.count, 0xC);
HALO2_CHECK_SIZE(struct model_variant_permutation_halo2, 0x20);

/* The permutations a variant allows for one region (K
s_variant_region_choices) */
struct model_variant_region_halo2
{
	byte unknown00[8];
	struct tag_block_halo2 permutations; /* 0x08, model_variant_permutation_halo2 */
	short transparent_sort_level;
	byte unknown12[2];
};
HALO2_CHECK_OFFSET(struct model_variant_region_halo2, permutations.count, 0x8);
HALO2_CHECK_SIZE(struct model_variant_region_halo2, 0x14);

/* An object the variant attaches (K s_model_variant_child): at the parent
marker, by the child marker (its origin for zero or NONE); NONE skips it */
struct model_variant_child_halo2
{
	long parent_marker_name;
	long child_marker_name;
	byte unknown08[4];
	long child_tag_index;
};
HALO2_CHECK_OFFSET(struct model_variant_child_halo2, child_marker_name, 0x4);
HALO2_CHECK_OFFSET(struct model_variant_child_halo2, child_tag_index, 0xC);
HALO2_CHECK_SIZE(struct model_variant_child_halo2, 0x10);

#define MODEL_HALO2_REGION_LIMIT 16 /* K k_model_region_limit */

/* A model variant (K s_model_variant): each model region's entry in the
variant's regions (NONE: the model chooses), and the children */
struct model_variant_halo2
{
	long name;
	signed char region_indices[MODEL_HALO2_REGION_LIMIT];
	struct tag_block_halo2 regions; /* 0x14, model_variant_region_halo2 */
	struct tag_block_halo2 children; /* 0x1c, model_variant_child_halo2 */
	byte unknown24[0x2C - 0x24];
	long playback_label;
	byte unknown30[4];
	long dialogue_tag_index;
};
HALO2_CHECK_OFFSET(struct model_variant_halo2, region_indices, 0x4);
HALO2_CHECK_OFFSET(struct model_variant_halo2, regions.count, 0x14);
HALO2_CHECK_OFFSET(struct model_variant_halo2, children.count, 0x1C);
HALO2_CHECK_OFFSET(struct model_variant_halo2, dialogue_tag_index, 0x34);
HALO2_CHECK_SIZE(struct model_variant_halo2, 0x38);

/* A permutation of a model region (K s_model_permutation_mapping): bit 0
of flags keeps it out of the random draw */
struct model_permutation_halo2
{
	long name;
	byte flags;
	signed char collision_index;
	signed char physics_index;
	byte unknown07;
};
HALO2_CHECK_OFFSET(struct model_permutation_halo2, flags, 0x4);
HALO2_CHECK_SIZE(struct model_permutation_halo2, 0x8);

/* A model region (K s_model_region_mapping) */
struct model_region_halo2
{
	long name;
	signed char collision_index;
	signed char physics_index;
	byte unknown06[2];
	struct tag_block_halo2 permutations; /* 0x08, model_permutation_halo2 */
};
HALO2_CHECK_OFFSET(struct model_region_halo2, permutations.count, 0x8);
HALO2_CHECK_SIZE(struct model_region_halo2, 0x10);

/* 'hlmt' (K s_model_tag_view). Each tag index is NONE without that tag */
struct model_definition_halo2
{
	byte unknown00[4];
	long render_model_index; /* 0x04, 'mode' */
	byte unknown08[4];
	long collision_model_index; /* 0x0c, 'coll': the object is collidable with one */
	byte unknown10[4];
	long animation_graph_index; /* 0x14, 'jmad' */
	byte unknown18[0x24 - 0x18];
	long physics_model_index; /* 0x24, 'phmo' */
	byte distance_settings[0x50 - 0x28];
	struct tag_block_halo2 variants; /* 0x50 */
	struct tag_block_halo2 materials; /* 0x58 */
	struct tag_block_halo2 damage_info; /* 0x60, model_damage_info_halo2 */
	struct tag_block_halo2 targets; /* 0x68 */
	struct tag_block_halo2 regions; /* 0x70 */
	struct tag_block_halo2 nodes; /* 0x78 */
	byte unknown80[0x90 - 0x80];
	long dialogue_tag_index; /* 0x90 */
	byte unknown94[0xFC - 0x94];
};
HALO2_CHECK_OFFSET(struct model_definition_halo2, render_model_index, 0x4);
HALO2_CHECK_OFFSET(struct model_definition_halo2, collision_model_index, 0xC);
HALO2_CHECK_OFFSET(struct model_definition_halo2, animation_graph_index, 0x14);
HALO2_CHECK_OFFSET(struct model_definition_halo2, physics_model_index, 0x24);
HALO2_CHECK_OFFSET(struct model_definition_halo2, variants.count, 0x50);
HALO2_CHECK_OFFSET(struct model_definition_halo2, damage_info.count, 0x60);
HALO2_CHECK_OFFSET(struct model_definition_halo2, damage_info.address, 0x64);
HALO2_CHECK_OFFSET(struct model_definition_halo2, regions.count, 0x70);
HALO2_CHECK_OFFSET(struct model_definition_halo2, nodes.count, 0x78);
HALO2_CHECK_OFFSET(struct model_definition_halo2, dialogue_tag_index, 0x90);
HALO2_CHECK_SIZE(struct model_definition_halo2, 0xFC);

#endif

#endif
