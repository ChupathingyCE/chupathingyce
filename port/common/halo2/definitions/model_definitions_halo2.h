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
