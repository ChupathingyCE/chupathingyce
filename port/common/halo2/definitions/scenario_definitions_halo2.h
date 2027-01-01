/*
SCENARIO_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
scenario tag ('scnr') and the placement records its blocks lead to.

Kirk's notice (K/include/main/globals.h s_loaded_scenario):
	The scenario tag of the current map. Each structure reference names one
	BSP. g_scenario_loaded_structure is the index of the active reference,
	or NONE. Kill volumes refer to trigger volumes by index. Each placement
	and palette block starts with a count followed by a pointer. The object
	type supplies both block offsets and the size of one placement.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/main/globals.h (s_loaded_scenario, s_scenario_starting_location,
s_marker_entry), K/include/maps/scenario_object_placement.h
(s_scenario_palette_entry, s_scenario_object_placement),
K/include/characters/unit_object_type.h (s_scenario_unit_placement),
K/src/objects/scenery.cpp (s_scenery_placement), K/src/weapons/weapons.cpp
(s_scenario_weapon_view) and K/src/game_rules/game_engine_shared_rules.cpp
(s_scenario_netgame_equipment). Kirk's count and pointer pairs are blocks
here (their address an XPTR); a pointer Kirk gives without its count stays a
lone XPTR. The structure references are cache_files_halo2.h's
(cache_file_halo2_structure_reference).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SCENARIO_DEFINITIONS_HALO2_H
#define __SCENARIO_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define SCENARIO_HALO2_GROUP_TAG 0x73636E72UL /* 'scnr' */

/* what a map is for (the cache header's type, scenario_halo2.type; K/include/maps/map_types.h) */
enum map_type_halo2
{
	_map_type_halo2_campaign = 0,
	_map_type_halo2_multiplayer,
	_map_type_halo2_main_menu,
	_map_type_halo2_shared,
	_map_type_halo2_campaign_shared,
	NUMBER_OF_MAP_TYPES_HALO2
};

enum
{
	SCENARIO_PLACEMENT_TINT_COLOR_COUNT_HALO2 = 4,
	SCENARIO_PLACEMENT_GAME_TYPE_COUNT_HALO2 = 4,
	/* the bytes every placement starts with (K k_unit_placement_common_bytes) */
	SCENARIO_PLACEMENT_COMMON_SIZE_HALO2 = 0x4C
};

/* ---------- structures: placements */

/* One entry in the scenario palette for an object type. Several placements
can share the same tag (K s_scenario_palette_entry) */
struct scenario_palette_entry_halo2
{
	byte unknown00[4];
	long tag_index; /* NONE if the tag is missing */
	byte unknown08[0x28 - 0x8];
};
HALO2_CHECK_OFFSET(struct scenario_palette_entry_halo2, tag_index, 0x4);
HALO2_CHECK_SIZE(struct scenario_palette_entry_halo2, 0x28);

/* The first 0x4c bytes of every placement are common. Only units, weapons,
scenery and crates use the model and tint fields. The 0x5c bytes here fit
scenery. In flags, bit 0 prevents automatic creation, bit 6 prevents creation
and bit 8 starts the physics at rest. In multiplayer_flags (scenery only),
bits 0 to 6 allow capture the flag, slayer, oddball, king of the hill,
juggernaut, territories and assault. For these multiplayer engines, the mask
replaces bit 6 of flags unless multiplayer_flags equals 0 or 0x7f
(K s_scenario_object_placement) */
struct scenario_object_placement_halo2
{
	short palette_index;
	short name_index;
	unsigned long flags;
	real_point3d position;
	real_vector3d rotation; /* yaw, pitch and roll in radians */
	real scale; /* 1 unless this is positive */
	byte unknown24[2];
	word bsp_mask;
	/* the eight bytes of a placement identifier (K placement_identifier.h) start here */
	long unique_id;
	short origin_bsp_index; /* NONE for a placement that belongs to no BSP */
	char type;
	char source;
	char bsp_policy; /* K e_scenario_bsp_policy in scenario_object_placement.cpp */
	byte unknown31[3];
	long model_choice_id;
	long tint_mask;
	unsigned long tint_colors[SCENARIO_PLACEMENT_TINT_COLOR_COUNT_HALO2];
	byte type_specific[0x5A - 0x4C];
	word multiplayer_flags;
};
HALO2_CHECK_OFFSET(struct scenario_object_placement_halo2, name_index, 0x2);
HALO2_CHECK_OFFSET(struct scenario_object_placement_halo2, position, 0x8);
HALO2_CHECK_OFFSET(struct scenario_object_placement_halo2, unique_id, 0x28);
HALO2_CHECK_OFFSET(struct scenario_object_placement_halo2, origin_bsp_index, 0x2C);
HALO2_CHECK_OFFSET(struct scenario_object_placement_halo2, type, 0x2E);
HALO2_CHECK_OFFSET(struct scenario_object_placement_halo2, source, 0x2F);
HALO2_CHECK_OFFSET(struct scenario_object_placement_halo2, type_specific, SCENARIO_PLACEMENT_COMMON_SIZE_HALO2);
HALO2_CHECK_OFFSET(struct scenario_object_placement_halo2, multiplayer_flags, 0x5A);
HALO2_CHECK_SIZE(struct scenario_object_placement_halo2, 0x5C);

/* a scenery placement's own fields after the common ones (K/src/objects/scenery.cpp s_scenery_placement) */
struct scenario_scenery_placement_halo2
{
	byte common[SCENARIO_PLACEMENT_COMMON_SIZE_HALO2];
	short pathfinding_policy;
	byte unknown4e[2];
	struct tag_block_halo2 bsp_entries;
	/* one-based index in the physics scenery map. Zero leaves the object out */
	short mapping_index;
	word multiplayer_flags;
};
HALO2_CHECK_OFFSET(struct scenario_scenery_placement_halo2, pathfinding_policy, 0x4C);
HALO2_CHECK_OFFSET(struct scenario_scenery_placement_halo2, bsp_entries.address, 0x54);
HALO2_CHECK_OFFSET(struct scenario_scenery_placement_halo2, mapping_index, 0x58);
HALO2_CHECK_SIZE(struct scenario_scenery_placement_halo2, 0x5C);

/* Each scenario biped or vehicle starts with the common object placement.
Only a positive body fraction overrides the default
(K/include/characters/unit_object_type.h s_scenario_unit_placement) */
struct scenario_unit_placement_halo2
{
	byte common[SCENARIO_PLACEMENT_COMMON_SIZE_HALO2];
	real initial_body_vitality;
	byte flags; /* K k_unit_placement_dead, _closed and _block_entry */
	byte unknown51[3];
};
HALO2_CHECK_SIZE(struct scenario_unit_placement_halo2, 0x54);
HALO2_CHECK_OFFSET(struct scenario_unit_placement_halo2, initial_body_vitality, 0x4C);
HALO2_CHECK_OFFSET(struct scenario_unit_placement_halo2, flags, 0x50);

/* scenario_weapon_placement_halo2.flags */
enum
{
	_scenario_weapon_placement_halo2_at_rest_bit = 0,
	_scenario_weapon_placement_halo2_accelerates_bit = 2
};

/* Scenario placement supplies the ammunition and initial physics settings
(K/src/weapons/weapons.cpp s_scenario_weapon_view) */
struct scenario_weapon_placement_halo2
{
	byte common[SCENARIO_PLACEMENT_COMMON_SIZE_HALO2];
	short rounds_total;
	short rounds_loaded;
	unsigned long flags; /* _scenario_weapon_placement_halo2_*_bit */
};
HALO2_CHECK_SIZE(struct scenario_weapon_placement_halo2, 0x54);
HALO2_CHECK_OFFSET(struct scenario_weapon_placement_halo2, rounds_total, 0x4C);

/* A place in the map where a player can start or respawn. The first player
start selects which campaign loadout carries over. Model 1 selects the
alternate (K s_scenario_starting_location) */
struct scenario_starting_location_halo2
{
	real_point3d position;
	real yaw; /* radians */
	byte unknown10[0x2C - 0x10];
	short representation_index; /* campaign player model, or NONE */
	byte unknown2e[0x34 - 0x2E];
};
HALO2_CHECK_SIZE(struct scenario_starting_location_halo2, 0x34);
HALO2_CHECK_OFFSET(struct scenario_starting_location_halo2, representation_index, 0x2C);

/* A base, objective or teleporter endpoint. For flags and bombs, bits 0 to 2
select one item per team, one defending team or a neutral item, respectively
(K s_marker_entry) */
struct scenario_marker_halo2
{
	real_point3d position;
	real facing_angle; /* yaw in radians */
	short marker_type;
	short team_designator; /* base for a flag goal */
	/* identifies a numbered objective or pairs a teleporter entrance and exit */
	short marker_number;
	word flags;
	byte unknown18[8];
};
HALO2_CHECK_SIZE(struct scenario_marker_halo2, 0x20);

/* a multiplayer item or vehicle placement (K s_scenario_netgame_equipment) */
struct scenario_netgame_equipment_halo2
{
	byte flags;
	byte unknown01[3];
	short game_types[SCENARIO_PLACEMENT_GAME_TYPE_COUNT_HALO2];
	byte unknown0c[2];
	short spawn_time;
	short abandonment_seconds;
	short respawn_condition;
	char kind;
	byte unknown15[0x40 - 0x15];
	real_point3d position;
	real_vector3d rotation;
	unsigned long group_tag;
	long tag_index;
	byte unknown60[0x90 - 0x60];
};
HALO2_CHECK_SIZE(struct scenario_netgame_equipment_halo2, 0x90);
HALO2_CHECK_OFFSET(struct scenario_netgame_equipment_halo2, game_types, 0x4);
HALO2_CHECK_OFFSET(struct scenario_netgame_equipment_halo2, spawn_time, 0xE);
HALO2_CHECK_OFFSET(struct scenario_netgame_equipment_halo2, abandonment_seconds, 0x10);
HALO2_CHECK_OFFSET(struct scenario_netgame_equipment_halo2, respawn_condition, 0x12);
HALO2_CHECK_OFFSET(struct scenario_netgame_equipment_halo2, kind, 0x14);
HALO2_CHECK_OFFSET(struct scenario_netgame_equipment_halo2, position, 0x40);
HALO2_CHECK_OFFSET(struct scenario_netgame_equipment_halo2, rotation, 0x4C);
HALO2_CHECK_OFFSET(struct scenario_netgame_equipment_halo2, group_tag, 0x58);
HALO2_CHECK_OFFSET(struct scenario_netgame_equipment_halo2, tag_index, 0x5C);

/* ---------- structures: the scenario */

/* the scenario tag ('scnr'; K s_loaded_scenario). Element records named
K s_... without a record here are still Kirk's to bring in with their system */
struct scenario_halo2
{
	byte unknown00[8];
	struct tag_block_halo2 skies; /* tag references */
	short type; /* a map_type_halo2 */
	/* Bit 1 gives clusters without a sky the first sky. In Capture the Flag
	and Assault, bit 3 starts base assignment with the first playing team
	among teams 0 through 6, or team 0 if none qualifies. Without it,
	assignment starts with the defender or team 0 if there is no defender.
	Bit 5 lets players first spawn with the loadout saved for them. Bit 7
	opens a campaign map from white instead of black */
	byte flags;
	byte unknown13[0x1C - 0x13];
	real north_angle; /* radians */
	byte unknown20[0x48 - 0x20];
	struct tag_block_halo2 object_names; /* K s_scenario_object_name, 0x24 each */

	/* A placement gives an object's position and an index into its palette,
	a list of object tags */
	struct tag_block_halo2 scenery_placements; /* scenario_scenery_placement_halo2 */
	struct tag_block_halo2 scenery_palette; /* scenario_palette_entry_halo2 */
	struct tag_block_halo2 biped_placements; /* scenario_unit_placement_halo2 */
	struct tag_block_halo2 biped_palette;
	struct tag_block_halo2 vehicle_placements; /* scenario_unit_placement_halo2 */
	struct tag_block_halo2 vehicle_palette;
	struct tag_block_halo2 equipment_placements; /* K s_scenario_equipment_view */
	struct tag_block_halo2 equipment_palette;
	struct tag_block_halo2 weapon_placements; /* scenario_weapon_placement_halo2 */
	struct tag_block_halo2 weapon_palette;

	struct tag_block_halo2 device_groups; /* K s_scenario_device_group, 0x28 each */
	struct tag_block_halo2 machine_placements; /* K s_scenario_machine_placement, 0x48 each */
	struct tag_block_halo2 machine_palette;
	struct tag_block_halo2 control_placements; /* K s_scenario_control_view */
	struct tag_block_halo2 control_palette;
	struct tag_block_halo2 light_fixture_placements; /* K s_scenario_light_fixture_view, 0x54 each */
	struct tag_block_halo2 light_fixture_palette;
	struct tag_block_halo2 sound_scenery_placements; /* K s_sound_emitter_placement */
	struct tag_block_halo2 sound_scenery_palette;
	struct tag_block_halo2 light_placements; /* K s_light_placement */
	struct tag_block_halo2 light_palette; /* K s_placed_light_kind */

	struct tag_block_halo2 starting_profiles;
	struct tag_block_halo2 starting_locations; /* scenario_starting_location_halo2 */
	struct tag_block_halo2 trigger_volumes; /* K s_scenario_trigger_volume, 0x44 each */
	struct tag_block_halo2 recorded_animations; /* K s_scenario_recorded_animation, 0x34 each */
	struct tag_block_halo2 markers; /* scenario_marker_halo2 */

	/* Multiplayer placements select item and vehicle collections. The match
	tracks their respawns */
	struct tag_block_halo2 netgame_equipment; /* scenario_netgame_equipment_halo2 */
	/* starting weapons by game type (K s_weapon_rule in multiplayer_starting_weapons.cpp) */
	struct tag_block_halo2 starting_weapon_rules;
	/* volumes that switch to another BSP when a player enters them (K player_relocation.h) */
	struct tag_block_halo2 bsp_switch_triggers;
	byte unknown138[0x144 - 0x138];
	XPTR(struct tag_reference_halo2) decal_palette;
	byte unknown148[0x150 - 0x148];

	/* AI placements and the zones that hold their firing positions */
	struct tag_block_halo2 styles;
	struct tag_block_halo2 squad_groups; /* K s_squad_tree_group_definition */
	struct tag_block_halo2 squads; /* K s_squad_placement_definition */
	struct tag_block_halo2 zones; /* K s_scenario_firing_zone */
	struct tag_block_halo2 ai_scenes; /* K s_ai_scene */
	struct tag_block_halo2 characters; /* tag references */
	byte unknown180[0x198 - 0x180];

	/* command scripts use the name at the start of each 0x28-byte entry to find a recording */
	struct tag_block_halo2 recording_names;
	byte unknown1a0[0x1B4 - 0x1A0];
	long script_literal_data; /* add this address to each string expression's source offset */
	struct tag_block_halo2 scripts; /* K s_hs_script */
	struct tag_block_halo2 globals; /* K s_hs_global */
	byte unknown1c8[0x1D0 - 0x1C8];
	/* a positive count skips string binding only when there are no scripts */
	long string_binding_skip_block_count;
	byte unknown1d4[4];
	struct tag_block_halo2 scripting_data; /* K s_scenario_scripting_data */

	struct tag_block_halo2 cutscene_flags; /* K s_cutscene_flag */
	struct tag_block_halo2 camera_points; /* K s_cutscene_camera_point */
	struct tag_block_halo2 cutscene_titles; /* K s_cutscene_title_definition */
	byte unknown1f8[0x204 - 0x1F8];
	long title_strings_index; /* string list for cutscene titles */
	byte unknown208[0x20C - 0x208];
	long hud_messages_tag_index; /* the texts and timed messages of the map, or NONE */

	/* cache_file_halo2_structure_reference (cache_files_halo2.h), 0x44 each */
	struct tag_block_halo2 structure_references;
	byte unknown218[0x22C - 0x218];
	XPTR(void) seat_filters; /* K s_seat_filter */
	/* trigger volume index for each kill volume (shorts), or NONE to skip it */
	struct tag_block_halo2 kill_volume_triggers;
	struct tag_block_halo2 expression_nodes; /* K s_hs_expression_node */
	struct tag_block_halo2 orders; /* K s_scenario_order, 0x7c each */
	struct tag_block_halo2 ai_triggers; /* K s_ai_trigger */
	byte unknown250[0x318 - 0x250];

	/* the map can override the default weights and distances used to choose a spawn point */
	struct tag_block_halo2 spawn_settings; /* K s_spawn_influence_settings */
	byte unknown320[4];
	long sound_playback_tag_index;
	struct tag_block_halo2 crate_placements; /* K s_scenario_crate_view, 0x4c each */
	struct tag_block_halo2 crate_palette;
	byte unknown338[4];
	long lighting_parameters_index; /* or NONE, for those of the globals tag */
	struct tag_block_halo2 fog_entries; /* K s_fog_entry */
	struct tag_block_halo2 planar_fogs; /* K s_planar_fog_entry */
	struct tag_block_halo2 flocks; /* K s_scenario_flock, 0x84 each */
	byte unknown358[4];
	long subtitle_strings_index;
	byte unknown360[8];
	/* the creature type supplies the stride in K creature_object_type.cpp */
	struct tag_block_halo2 creature_placements;
	struct tag_block_halo2 creature_palette;
	/* the tags of the models that placement_tables in the BSP repeats. Each batch there names one by index */
	struct tag_block_halo2 placement_definitions; /* tag references */
	struct tag_block_halo2 bsp_transition_volumes; /* K s_bsp_transition_volume_reference */
	byte unknown388[0x3A4 - 0x388];
	long territory_string_list_index;
	byte unknown3a8[0x3B0 - 0x3A8];
	struct tag_block_halo2 dialogue_tag_references; /* tag references */
	byte unknown3b8[0x3BC - 0x3B8];
	long objectives_string_list_index; /* the texts of the mission's objectives, or NONE */
	/* the values that change over time (K scenario_value_interpolation.h), 0x18 each */
	struct tag_block_halo2 interpolators;
	byte unknown3c8[0x3D0 - 0x3C8];
	/* effects over the whole picture, such as blur, that the map's scripts
	fade in and out (K screen_effects.h), 0x24 each */
	struct tag_block_halo2 screen_effects;
};
HALO2_CHECK_OFFSET(struct scenario_halo2, skies, 0x8);
HALO2_CHECK_OFFSET(struct scenario_halo2, type, 0x10);
HALO2_CHECK_OFFSET(struct scenario_halo2, flags, 0x12);
HALO2_CHECK_OFFSET(struct scenario_halo2, north_angle, 0x1C);
HALO2_CHECK_OFFSET(struct scenario_halo2, object_names, 0x48);
HALO2_CHECK_OFFSET(struct scenario_halo2, scenery_placements, 0x50);
HALO2_CHECK_OFFSET(struct scenario_halo2, weapon_placements, 0x90);
HALO2_CHECK_OFFSET(struct scenario_halo2, weapon_palette, 0x98);
HALO2_CHECK_OFFSET(struct scenario_halo2, starting_locations, 0x100);
HALO2_CHECK_OFFSET(struct scenario_halo2, netgame_equipment, 0x120);
HALO2_CHECK_OFFSET(struct scenario_halo2, starting_weapon_rules, 0x128);
HALO2_CHECK_OFFSET(struct scenario_halo2, ai_scenes, 0x170);
HALO2_CHECK_OFFSET(struct scenario_halo2, script_literal_data, 0x1B4);
HALO2_CHECK_OFFSET(struct scenario_halo2, hud_messages_tag_index, 0x20C);
HALO2_CHECK_OFFSET(struct scenario_halo2, structure_references, 0x210);
HALO2_CHECK_OFFSET(struct scenario_halo2, seat_filters, 0x22C);
HALO2_CHECK_OFFSET(struct scenario_halo2, kill_volume_triggers, 0x230);
HALO2_CHECK_OFFSET(struct scenario_halo2, ai_triggers, 0x248);
HALO2_CHECK_OFFSET(struct scenario_halo2, spawn_settings, 0x318);
HALO2_CHECK_OFFSET(struct scenario_halo2, lighting_parameters_index, 0x33C);
HALO2_CHECK_OFFSET(struct scenario_halo2, creature_placements, 0x368);
HALO2_CHECK_OFFSET(struct scenario_halo2, territory_string_list_index, 0x3A4);
HALO2_CHECK_OFFSET(struct scenario_halo2, objectives_string_list_index, 0x3BC);
HALO2_CHECK_OFFSET(struct scenario_halo2, screen_effects, 0x3D0);
HALO2_CHECK_SIZE(struct scenario_halo2, 0x3D8);

#endif
