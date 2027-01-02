/*
DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the one
header the rest of the engine includes for them. The records are the Xbox's,
read in place in the window through tag_get (cache_files_halo2.c is its
Halo 2 branch), as Halo 1's are:

	struct weapon_definition_halo2 *weapon = tag_get('weap', weapon_index);
	struct weapon_barrel_definition_halo2 *barrel =
		TAG_BLOCK_HALO2_GET(&weapon->barrels, 0, struct weapon_barrel_definition_halo2);

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors); each header names the
Kirk files its records come from.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __DEFINITIONS_HALO2_H
#define __DEFINITIONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "tag_links_halo2.h"
#include "object_definitions_halo2.h"
#include "model_definitions_halo2.h"
#include "weapon_definitions_halo2.h"
#include "vehicle_definitions_halo2.h"
#include "scenario_definitions_halo2.h"
#include "globals_definitions_halo2.h"
#include "physics_model_definitions_halo2.h"
#include "collision_bsp_definitions_halo2.h"
#include "sound_definitions_halo2.h"
#include "hs_definitions_halo2.h"
#include "ai_definitions_halo2.h"
#include "ui_definitions_halo2.h"
#include "hud_definitions_halo2.h"
#include "text_definitions_halo2.h"
#include "string_ids_halo2.h"
#include "animation_definitions_halo2.h"
#include "effect_definitions_halo2.h"
#include "pathfinding_definitions_halo2.h"

/* ---------- macros */

/* the block's element at index as type, or NULL (definitions_halo2.c) */
#define TAG_BLOCK_HALO2_GET(block, index, type) \
	((type *)tag_block_halo2_element((block), (index), (long)sizeof(type)))

/* ---------- prototypes/DEFINITIONS_HALO2.C */

/* the element at index of a block of element_size-byte elements, read
through the window; NULL if index is outside the block or the element lies
outside the loaded map's tag memory */
void *tag_block_halo2_element(struct tag_block_halo2 const *block, long index, long element_size);

/* whether a block of element_size-byte elements lies wholly in the loaded
map's tag memory (an empty block does) */
boolean tag_block_halo2_valid(struct tag_block_halo2 const *block, long element_size);

/* the loaded map's globals and scenario tags, through tag_get (NULL if no
Halo 2 map is loaded) */
struct globals_halo2 *globals_halo2_get(void);
struct scenario_halo2 *scenario_halo2_get(void);

#endif

#endif
