/*
OBJECT_FUNCTIONS_HALO2.H

Halo 2's object functions (kind 2, docs/halo2-engine.md): the named values
an object exports (its vitality, a weapon's barrel spin, a unit's aim
speed), each from the first of its types that knows the name, or from a
function of its definition that turns one of them into another, or from a
value a script blends. Shaders, sounds, attachments and the function
animations of the pose read them by name.

For other systems: object_halo2_find_named_value is Kirk's
object_find_named_value; the names are the loaded map's string ids (an
MCC map's differ from the Xbox's, string_ids_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/objects/object_function_lookup.cpp, object_function_evaluate.cpp,
object_dispatch_sse.cpp (object_dispatch_query_function_value),
object_base_type.cpp (object_query_function_value),
object_interpolated_values.cpp, object_interpolated_values_setup.cpp,
object_value_fades.cpp, object_transforms.cpp
(object_apply_function_animations), K/src/characters/unit_object_type.cpp
(unit_get_function_value), biped_object_callbacks.cpp,
K/src/weapons/weapons.cpp (weapon_get_function_value), weapon_holder.cpp,
K/src/scripts/hs_game_evaluators.cpp [59-62]; each function cites its
original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __OBJECT_FUNCTIONS_HALO2_H
#define __OBJECT_FUNCTIONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "../../port/common/halo2/render/shader_animations_halo2.h"

/* ---------- structures */

/* K s_object_function_definition (object_regions.h): one element of the
object definition's functions block (0x64) */
struct object_function_definition_halo2
{
	unsigned long flags;
	long input_name;
	long output_name;
	long enable_name;
	real threshold;
	struct tag_function_data_halo2 curve;
	long scale_name;
};
HALO2_CHECK_SIZE(struct object_function_definition_halo2, 0x20);

/* ---------- prototypes/OBJECT_FUNCTIONS_HALO2.C */

/* K object_find_named_value (@retail 0xbab40): the object's value of the
name (0 to 1) and whether it is on */
boolean object_halo2_find_named_value(long object_index, long name, real *value);
/* K object_dispatch_query_function_value (@retail 0x108d90): the first of
the object's types that knows the name; FALSE if none does */
boolean object_halo2_dispatch_query_function_value(long object_index, long name, real *value, boolean *enabled);
/* K object_function_evaluate (@retail 0xba8c0) */
boolean object_halo2_function_evaluate(struct object_function_definition_halo2 const *function, long object_index,
	real *value);

struct animation_state_halo2;
struct animation_orientation_halo2;

/* K object_apply_function_animations (object_transforms.cpp @retail
0xbd970): the graph's function animations, by the object's named values,
onto the pose (object_nodes_halo2.c's object_sample_animation_pose) */
void object_halo2_apply_function_animations(long object_index, struct animation_state_halo2 *state,
	unsigned long const *node_mask, long node_count, struct animation_orientation_halo2 *orientations);
/* (ours) the function animations sampled since the map began */
long object_functions_halo2_function_animation_count(void);

/* K object_interpolated_value_get (@retail 0x10aac0), _start (@0x10ab80),
_clear (@0x10aca0), object_interpolated_values_clear_all (@0x10ace0): the
values scripts blend, over frames at 30 a second */
boolean object_halo2_interpolated_value_get(long object_index, long name, real *value, long *blend_index);
void object_halo2_interpolated_value_start(long object_index, long name, real target, real frames);
void object_halo2_interpolated_value_clear(long object_index, long name);
void object_halo2_interpolated_values_clear_all(long object_index);
/* K object_interpolated_values_open (@retail 0x10a9e0) and _close
(@0x10aab0), the subsystem row's map begin and end (main_halo2.c) */
void object_halo2_interpolated_values_open(void);
void object_halo2_interpolated_values_close(void);

/* (ours) HALO_H2_ENGINE_FUNCTION_TRACE=<file>: each tick, every unit's
and weapon's definition functions, barrel spin and the values they read;
the lines' count and hash for the log */
void object_functions_halo2_trace_open(void);
void object_functions_halo2_trace_tick(void);
unsigned long object_functions_halo2_trace_digest(long *lines);
void object_functions_halo2_trace_close(void);

#endif

#endif
