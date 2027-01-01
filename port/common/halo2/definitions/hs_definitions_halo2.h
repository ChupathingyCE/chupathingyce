/*
HS_DEFINITIONS_HALO2.H

Halo 2's script data in the scenario ('scnr'): the scripts, the globals and
the compiled expression nodes, with the script types their values carry.
The scenario's blocks hold them (scenario_definitions_halo2.h: scripts,
globals, expression_nodes, script_literal_data); the script runtime
(source/hs/hs_runtime_halo2.c) reads them in place.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/include/scripts/hs.h (e_hs_type),
K/include/scripts/hs_scheduler.h (s_hs_script, s_hs_global,
s_hs_expression_node, e_level_script_kind, e_hs_expression_node_flags).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __HS_DEFINITIONS_HALO2_H
#define __HS_DEFINITIONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "tag_links_halo2.h"

/* ---------- constants */

enum
{
	HS_HALO2_NAME_SIZE = 32,
	/* K k_hs_type_count: the cast table has a row and a column per type */
	HS_HALO2_TYPE_COUNT = 0x3E,
};

/* K e_hs_type: the types in compiled expressions */
enum
{
	_hs_halo2_type_unparsed = 0,
	_hs_halo2_type_special_form,
	_hs_halo2_type_function_name,
	_hs_halo2_type_passthrough,
	_hs_halo2_type_void,
	_hs_halo2_type_boolean,
	_hs_halo2_type_real,
	_hs_halo2_type_short_integer,
	_hs_halo2_type_long_integer,
	_hs_halo2_type_string,
	_hs_halo2_type_script,
	_hs_halo2_type_string_id,
	_hs_halo2_type_unit_seat_mapping,
	_hs_halo2_type_trigger_volume,
	_hs_halo2_type_cutscene_flag,
	_hs_halo2_type_cutscene_camera_point,
	_hs_halo2_type_cutscene_title,
	_hs_halo2_type_cutscene_recording,
	_hs_halo2_type_device_group,
	_hs_halo2_type_ai,
	_hs_halo2_type_ai_command_list,
	_hs_halo2_type_ai_command_script,
	_hs_halo2_type_ai_behavior,
	_hs_halo2_type_ai_orders,
	_hs_halo2_type_starting_profile,
	_hs_halo2_type_conversation,
	_hs_halo2_type_structure_bsp,
	_hs_halo2_type_navpoint,
	_hs_halo2_type_point_reference,
	_hs_halo2_type_style,
	_hs_halo2_type_hud_message,
	_hs_halo2_type_object_list,
	_hs_halo2_type_sound,
	_hs_halo2_type_effect,
	_hs_halo2_type_damage,
	_hs_halo2_type_looping_sound,
	_hs_halo2_type_animation_graph,
	_hs_halo2_type_damage_effect,
	_hs_halo2_type_object_definition,
	_hs_halo2_type_bitmap,
	_hs_halo2_type_shader,
	_hs_halo2_type_render_model,
	_hs_halo2_type_structure_definition,
	_hs_halo2_type_lightmap_definition,
	_hs_halo2_type_game_difficulty,
	_hs_halo2_type_team,
	_hs_halo2_type_actor_type,
	_hs_halo2_type_hud_corner,
	_hs_halo2_type_model_state,
	_hs_halo2_type_network_event,
	_hs_halo2_type_object,
	_hs_halo2_type_unit,
	_hs_halo2_type_vehicle,
	_hs_halo2_type_weapon,
	_hs_halo2_type_device,
	_hs_halo2_type_scenery,
	_hs_halo2_type_object_name,
	_hs_halo2_type_unit_name,
	_hs_halo2_type_vehicle_name,
	_hs_halo2_type_weapon_name,
	_hs_halo2_type_device_name,
	_hs_halo2_type_scenery_name,
};

/* K e_level_script_kind: when the scheduler starts a script. (3 and 4 are
the static scripts and stubs other scripts call; the scheduler leaves them) */
enum
{
	_hs_halo2_script_startup = 0,
	_hs_halo2_script_dormant = 1,
	_hs_halo2_script_continuous = 2,
	_hs_halo2_script_static = 3,
	_hs_halo2_script_stub = 4,
	_hs_halo2_script_command = 5,
};

/* K e_hs_expression_node_flags */
enum
{
	_hs_halo2_node_primitive_bit = 0x1,
	_hs_halo2_node_script_call_bit = 0x2,
	_hs_halo2_node_global_reference_bit = 0x4,
	_hs_halo2_node_permanent_bit = 0x8,
};

/* ---------- structures */

/* a scenario script: it starts at its root node (K s_hs_script) */
struct hs_script_halo2
{
	char name[HS_HALO2_NAME_SIZE];
	short type; /* _hs_halo2_script_* */
	short return_type; /* _hs_halo2_type_* */
	long root_node_index;
};
HALO2_CHECK_SIZE(struct hs_script_halo2, 0x28);
HALO2_CHECK_OFFSET(struct hs_script_halo2, root_node_index, 0x24);

/* a scenario global and the expression of its first value (K s_hs_global) */
struct hs_global_halo2
{
	char name[HS_HALO2_NAME_SIZE];
	short type; /* _hs_halo2_type_* */
	byte unknown22[2];
	long initial_value_node_index;
};
HALO2_CHECK_SIZE(struct hs_global_halo2, 0x28);
HALO2_CHECK_OFFSET(struct hs_global_halo2, type, 0x20);
HALO2_CHECK_OFFSET(struct hs_global_halo2, initial_value_node_index, 0x24);

/* a compiled expression (K s_hs_expression_node). The flags say whether
the union is a function's number, a script's or a constant's type; type is
what the parent wants. A call's value is the node naming the function, its
arguments chained after it. A used node's salt isn't 0 */
struct hs_expression_node_halo2
{
	short salt;
	short function_index; /* or the script's index, or the constant's type */
	short type;
	byte flags; /* _hs_halo2_node_*_bit */
	byte unknown07;
	long next_node_index; /* NONE ends the arguments */
	long source_offset; /* a string's offset in the script literal data */
	long value; /* a constant, a global's index, or a call's name node */
};
HALO2_CHECK_SIZE(struct hs_expression_node_halo2, 0x14);
HALO2_CHECK_OFFSET(struct hs_expression_node_halo2, next_node_index, 8);
HALO2_CHECK_OFFSET(struct hs_expression_node_halo2, value, 0x10);

#endif

#endif
