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
