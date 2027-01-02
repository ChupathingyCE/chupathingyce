/*
GLOBALS_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
globals tag ('matg').

Kirk's notice (K/include/main/globals.h s_tag_header_globals):
	The globals tag of the loaded map. Blocks pair a count with the address
	of the first entry. The members named ..._present or has_... are counts
	too: their readers test them as pointers, just for zero.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/main/globals.h (s_tag_header_globals, s_sound_globals_head).
Kirk's count and pointer pairs (and his ..._present counts with their
pointers) are blocks here, their address an XPTR; a pointer Kirk gives
without its count stays a lone XPTR.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GLOBALS_DEFINITIONS_HALO2_H
#define __GLOBALS_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define GLOBALS_HALO2_GROUP_TAG 0x6D617467UL /* 'matg' */

/* ---------- structures */

/* the sound globals block's element in the globals tag (K
s_sound_globals_head, and K s_globals_sound_view in
K/src/sound/sound_playback.cpp for the sound mix and the sound globals).
(S8, ours from the maps: the four references' groups, and the sound
globals' bare tag index at +0x20) */
struct globals_sound_halo2
{
	unsigned long sound_classes_group_tag; /* 'sncl' */
	long sound_classes_tag_index;
	struct tag_reference_halo2 sound_effects; /* 'sfx+' */
	struct tag_reference_halo2 sound_mix; /* 'snmx': K sound_mix_index at +0x14 */
	struct tag_reference_halo2 combat_dialogue_constants; /* 'spk!' */
	long sound_globals_tag_index; /* 'ugh!' (sound_definitions_halo2.h) */
};
HALO2_CHECK_OFFSET(struct globals_sound_halo2, sound_classes_tag_index, 0x4);
HALO2_CHECK_OFFSET(struct globals_sound_halo2, sound_mix.index, 0x14);
HALO2_CHECK_OFFSET(struct globals_sound_halo2, sound_globals_tag_index, 0x20);
HALO2_CHECK_SIZE(struct globals_sound_halo2, 0x24);

/* ---------- the menus' levels (K/include/maps/level_definitions.h, level_catalog.h) */

enum
{
	LEVEL_HALO2_LANGUAGE_COUNT = 9, /* K k_language_count */
	LEVEL_HALO2_NAME_LENGTH = 0x20, /* K k_level_name_length */
	LEVEL_HALO2_DESCRIPTION_LENGTH = 0x80, /* K k_level_description_length */
	LEVEL_HALO2_PATH_LENGTH = 0x100, /* K k_level_path_length */
	LEVEL_HALO2_GAME_TYPE_LIMIT = 16, /* K k_level_game_type_limit */
	LEVEL_HALO2_MULTIPLAYER_LIMIT = 50, /* K k_multiplayer_level_limit */
	LEVEL_HALO2_IS_DOWNLOADED_FLAG = 1 << 0, /* K k_multiplayer_level_is_downloaded_flag */
};

/* K s_campaign_level_entry: a campaign level's menu entry */
struct campaign_level_halo2
{
	long unknown00;
	long map_id;
	struct tag_reference_halo2 picture;
	unsigned short names[LEVEL_HALO2_LANGUAGE_COUNT][LEVEL_HALO2_NAME_LENGTH];
	unsigned short descriptions[LEVEL_HALO2_LANGUAGE_COUNT][LEVEL_HALO2_DESCRIPTION_LENGTH];
};
HALO2_CHECK_OFFSET(struct campaign_level_halo2, names, 0x10);
HALO2_CHECK_OFFSET(struct campaign_level_halo2, descriptions, 0x250);
HALO2_CHECK_SIZE(struct campaign_level_halo2, 0xB50);

/* K s_multiplayer_level_entry: a multiplayer map's menu entry, its
scenario's path, its place in the list and the teams each game type allows */
struct multiplayer_level_halo2
{
	long map_id; /* NONE in a free slot */
	struct tag_reference_halo2 picture;
	unsigned short names[LEVEL_HALO2_LANGUAGE_COUNT][LEVEL_HALO2_NAME_LENGTH];
	unsigned short descriptions[LEVEL_HALO2_LANGUAGE_COUNT][LEVEL_HALO2_DESCRIPTION_LENGTH];
	char map_path[LEVEL_HALO2_PATH_LENGTH];
	long display_order; /* lower first */
	byte flags; /* LEVEL_HALO2_IS_DOWNLOADED_FLAG */
	byte unknownc51[3];
	byte maximum_teams[LEVEL_HALO2_GAME_TYPE_LIMIT]; /* by K e_match_engine; zero reads as one */
};
HALO2_CHECK_OFFSET(struct multiplayer_level_halo2, names, 0xC);
HALO2_CHECK_OFFSET(struct multiplayer_level_halo2, descriptions, 0x24C);
HALO2_CHECK_OFFSET(struct multiplayer_level_halo2, map_path, 0xB4C);
HALO2_CHECK_OFFSET(struct multiplayer_level_halo2, display_order, 0xC4C);
HALO2_CHECK_OFFSET(struct multiplayer_level_halo2, flags, 0xC50);
HALO2_CHECK_SIZE(struct multiplayer_level_halo2, 0xC64);

/* K s_campaign_path_entry (level_catalog.h) */
struct campaign_path_halo2
{
	long campaign_id;
	long map_id;
	char map_path[LEVEL_HALO2_PATH_LENGTH];
};
HALO2_CHECK_SIZE(struct campaign_path_halo2, 0x108);

/* K s_multiplayer_level_table (level_catalog.cpp): the level definitions'
element, the campaign's entries and the multiplayer maps' */
struct level_definitions_halo2
{
	byte unknown00[8];
	struct tag_block_halo2 campaign_levels; /* campaign_level_halo2 */
	struct tag_block_halo2 multiplayer_levels; /* multiplayer_level_halo2 */
};
HALO2_CHECK_OFFSET(struct level_definitions_halo2, campaign_levels, 0x8);
HALO2_CHECK_OFFSET(struct level_definitions_halo2, multiplayer_levels, 0x10);
HALO2_CHECK_SIZE(struct level_definitions_halo2, 0x18);

/* K s_unit_action_grenade (unit_request_ticks.h): an element of the
globals' grenades, by grenade type */
struct unit_action_grenade_halo2
{
	short maximum_count;
	byte unknown02[6];
	long throw_effect_index; /* the tag reference's index */
	byte unknown0c[0x20 - 0xC];
	long pickup_tag_index; /* the item a dropped grenade becomes */
	byte unknown24[4];
	long projectile_tag_index; /* the grenade a throw puts in the unit's hand */
};
HALO2_CHECK_OFFSET(struct unit_action_grenade_halo2, throw_effect_index, 0x8);
HALO2_CHECK_OFFSET(struct unit_action_grenade_halo2, pickup_tag_index, 0x20);
HALO2_CHECK_OFFSET(struct unit_action_grenade_halo2, projectile_tag_index, 0x28);
HALO2_CHECK_SIZE(struct unit_action_grenade_halo2, 0x2C);

/* K s_unit_player_settings (unit_view_scaling.h), the part the throw
reads: the release point's offsets along the three aiming axes */
struct unit_player_settings_halo2
{
	byte unknown00[0x60];
	real grenade_forward_offset;
	real grenade_left_offset;
	real grenade_up_offset;
};
HALO2_CHECK_OFFSET(struct unit_player_settings_halo2, grenade_forward_offset, 0x60);
HALO2_CHECK_OFFSET(struct unit_player_settings_halo2, grenade_up_offset, 0x68);

/* the globals tag ('matg'; K s_tag_header_globals) */
struct globals_halo2
{
	byte unknown00[0xAC];
	long language; /* the map's language for subtitles */
	byte unknownb0[4];
	/* optional effect when physics removes an object (K s_physics_effect_globals) */
	XPTR(void) physics_effect;
	byte unknownb8[4];
	XPTR(struct tag_reference_halo2) collision_damage;
	struct tag_block_halo2 sound_globals; /* globals_sound_halo2 */
	struct tag_block_halo2 ai_globals; /* K s_ai_globals_definition */
	byte unknownd0[4];
	XPTR(void) damage_table; /* K s_damage_table */
	byte unknownd8[0xEC - 0xD8];
	/* the default camera track, then transition times (K s_camera_defaults in camera_modes.cpp) */
	XPTR(struct tag_reference_halo2) camera_tracks;
	byte unknownf0[0xF4 - 0xF0];
	XPTR(void) player_control; /* K s_player_look_settings */
	struct tag_block_halo2 difficulty; /* reals: the difficulty modifiers */
	struct tag_block_halo2 grenades; /* K s_unit_action_grenade */
	struct tag_block_halo2 render_settings;
	struct tag_block_halo2 interface_tags; /* K s_ui_tag_references */
	byte unknown118[0x134 - 0x118];
	/* the player's zoom and movement settings (K s_unit_player_settings) */
	XPTR(void) player_information;
	struct tag_block_halo2 player_representations; /* player models and first-person arms */
	byte unknown140[4];
	XPTR(void) falling_damage;
	byte unknown148[0x150 - 0x148];
	struct tag_block_halo2 materials;
	byte unknown158[8];
	struct tag_block_halo2 player_colors; /* real_rgb_color */
	byte unknown168[4];
	long multiplayer_globals_tag_index;
	struct tag_block_halo2 campaign_paths; /* K s_campaign_path_table */
	struct tag_block_halo2 level_definitions; /* K s_campaign_level_table */
	byte unknown180[0x184 - 0x180];
	long lighting_parameters_index; /* default when the scenario specifies NONE */
};
HALO2_CHECK_OFFSET(struct globals_halo2, language, 0xAC);
HALO2_CHECK_OFFSET(struct globals_halo2, physics_effect, 0xB4);
HALO2_CHECK_OFFSET(struct globals_halo2, collision_damage, 0xBC);
HALO2_CHECK_OFFSET(struct globals_halo2, sound_globals.count, 0xC0);
HALO2_CHECK_OFFSET(struct globals_halo2, sound_globals.address, 0xC4);
HALO2_CHECK_OFFSET(struct globals_halo2, ai_globals.count, 0xC8);
HALO2_CHECK_OFFSET(struct globals_halo2, ai_globals.address, 0xCC);
HALO2_CHECK_OFFSET(struct globals_halo2, damage_table, 0xD4);
HALO2_CHECK_OFFSET(struct globals_halo2, camera_tracks, 0xEC);
HALO2_CHECK_OFFSET(struct globals_halo2, player_control, 0xF4);
HALO2_CHECK_OFFSET(struct globals_halo2, difficulty, 0xF8);
HALO2_CHECK_OFFSET(struct globals_halo2, grenades.count, 0x100);
HALO2_CHECK_OFFSET(struct globals_halo2, grenades.address, 0x104);
HALO2_CHECK_OFFSET(struct globals_halo2, render_settings, 0x108);
HALO2_CHECK_OFFSET(struct globals_halo2, interface_tags, 0x110);
HALO2_CHECK_OFFSET(struct globals_halo2, player_information, 0x134);
HALO2_CHECK_OFFSET(struct globals_halo2, player_representations.count, 0x138);
HALO2_CHECK_OFFSET(struct globals_halo2, player_representations.address, 0x13C);
HALO2_CHECK_OFFSET(struct globals_halo2, falling_damage, 0x144);
HALO2_CHECK_OFFSET(struct globals_halo2, materials.count, 0x150);
HALO2_CHECK_OFFSET(struct globals_halo2, materials.address, 0x154);
HALO2_CHECK_OFFSET(struct globals_halo2, player_colors.count, 0x160);
HALO2_CHECK_OFFSET(struct globals_halo2, player_colors.address, 0x164);
HALO2_CHECK_OFFSET(struct globals_halo2, multiplayer_globals_tag_index, 0x16C);
HALO2_CHECK_OFFSET(struct globals_halo2, campaign_paths, 0x170);
HALO2_CHECK_OFFSET(struct globals_halo2, level_definitions, 0x178);
HALO2_CHECK_OFFSET(struct globals_halo2, lighting_parameters_index, 0x184);
HALO2_CHECK_SIZE(struct globals_halo2, 0x188);

#endif
