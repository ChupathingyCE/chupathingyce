/*
MATERIAL_EFFECTS_HALO2.H

Halo 2's material effects ('foot' tags): the sounds and effects a contact
plays by the material it hit (material_effects_halo2.c).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/effects/material_impact_response.cpp and
K/include/effects/material_effect_events.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef MATERIAL_EFFECTS_HALO2_H
#define MATERIAL_EFFECTS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

struct effect_owner_halo2;

/* ---------- constants */

#ifndef MATERIAL_EFFECTS_HALO2_GROUP_TAG
#define MATERIAL_EFFECTS_HALO2_GROUP_TAG 0x666F6F74UL /* 'foot' (effect_definitions_halo2.h) */
#endif

/* K e_material_effect_event */
enum
{
	_material_effect_halo2_impact_size_0 = 10,
	_material_effect_halo2_sliding = 13,
	_material_effect_halo2_rolling = 14,
	_material_effect_halo2_detonate = 15,
	_material_effect_halo2_projectile_remove = 16,
	_material_effect_halo2_penetrate = 17,
	_material_effect_halo2_attach = 18,
	_material_effect_halo2_reflect = 19,
	_material_effect_halo2_alternate_bounce = 20,
};

/* K e_material_effect_slot */
enum
{
	_material_effect_halo2_slot_primary = 0,
	_material_effect_halo2_slot_hit_material,
	_material_effect_halo2_slot_secondary,
	MATERIAL_EFFECTS_HALO2_SLOT_COUNT
};

/* ---------- structures */

struct material_effects_halo2_statistics
{
	long selections;
	long effects_started;
	long sounds_started;
};

/* ---------- prototypes/MATERIAL_EFFECTS_HALO2.C */

/* K global_material_get_by_index @retail 0x188690: TRUE for a material of
the globals' table */
boolean material_effects_halo2_material_exists(short material_index);
/* K material_effects_select_tags @retail 0x1883e0: each slot's sound and
effect tag, NONE for none (either array may be NULL) */
void material_effects_halo2_select_tags(long tag_index, boolean ignore_distance, real_point3d const *point,
	short source_material_index, short hit_material_index, long event_index, long variant, long *sounds, long *effects);
/* K material_effects_play @retail 0x188180 */
void material_effects_halo2_play(long tag_index, long object_index, long event_index, long variant,
	short hit_material_index, real_point3d const *point, real_vector3d const *surface_normal,
	real_vector3d const *impact_direction, real sound_scale);
/* the effects and sounds started so far, for the tests */
struct material_effects_halo2_statistics const *material_effects_halo2_statistics(void);
/* a line for each effect a hit starts (HALO_H2_ENGINE_EFFECT_TRACE) */
void material_effects_halo2_trace(char const *source, long tag_index, short material_index, long event_index,
	long effect_tag_index, real_point3d const *point);

#endif

#endif
