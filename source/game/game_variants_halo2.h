/*
GAME_VARIANTS_HALO2.H

Halo 2's game variants (game_variants_halo2.c): a multiplayer game's rules,
the defaults of each game type, the checks saved and network games go
through, and the settings the menus and presets change by number. The
session carries the same 0x130 bytes (port/common/halo2/net,
network_halo2_game_variant).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/game_rules/game_variant_validation.h,
K/src/game_rules/game_variant_validation.cpp,
K/src/game_rules/game_variant_fields.cpp,
K/include/saves/saved_game_variant_types.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GAME_VARIANTS_HALO2_H
#define __GAME_VARIANTS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include <stdint.h>

/* ---------- constants */

/* K saved_game_variant_types.h e_match_engine */
enum
{
	GAME_ENGINE_HALO2_TYPE_INACTIVE = 0,
	GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG = 1,
	GAME_ENGINE_HALO2_TYPE_SLAYER = 2,
	GAME_ENGINE_HALO2_TYPE_ODDBALL = 3,
	GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL = 4,
	GAME_ENGINE_HALO2_TYPE_JUGGERNAUT = 7,
	GAME_ENGINE_HALO2_TYPE_TERRITORIES = 8,
	GAME_ENGINE_HALO2_TYPE_ASSAULT = 9,
};

enum
{
	/* K game_variant_validation.h */
	GAME_VARIANT_HALO2_SIZE = 0x130, /* k_game_variant_size */
	GAME_VARIANT_HALO2_ENGINE_SETTINGS_OFFSET = 0xF0, /* k_game_variant_engine_settings_offset */
	GAME_VARIANT_HALO2_NAME_CAPACITY = 0x20, /* k_variant_name_capacity */
	GAME_VARIANT_HALO2_NAME_LIMIT = GAME_VARIANT_HALO2_NAME_CAPACITY - 1,
	GAME_VARIANT_HALO2_TEAMS_FLAG = 1, /* k_variant_teams_flag */
	GAME_VARIANT_HALO2_PLAYER_LIMIT = 16, /* K k_variant_player_limit */
	GAME_VARIANT_HALO2_TEAM_LIMIT = 8, /* K k_variant_team_limit */
	GAME_VARIANT_HALO2_SETTING_COUNT = 0x70, /* K k_variant_setting_count */

	/* K e_variant_defaults (saved_game_variant_types.h) */
	_game_variant_defaults_halo2_slayer = 0,
	_game_variant_defaults_halo2_oddball,
	_game_variant_defaults_halo2_juggernaut,
	_game_variant_defaults_halo2_king_of_the_hill,
	_game_variant_defaults_halo2_capture_the_flag,
	_game_variant_defaults_halo2_assault,
	_game_variant_defaults_halo2_territories,
	GAME_VARIANT_DEFAULTS_HALO2_COUNT,

	/* K e_saved_game_type, the variants' (saved_game_variant_types.h) */
	_saved_game_type_halo2_slayer = 1,
	_saved_game_type_halo2_king_of_the_hill,
	_saved_game_type_halo2_race,
	_saved_game_type_halo2_oddball,
	_saved_game_type_halo2_juggernaut,
	_saved_game_type_halo2_headhunter,
	_saved_game_type_halo2_capture_the_flag,
	_saved_game_type_halo2_assault,
	_saved_game_type_halo2_territories,
	SAVED_GAME_TYPE_HALO2_FIRST_VARIANT = _saved_game_type_halo2_slayer,
	SAVED_GAME_TYPE_HALO2_LAST_VARIANT = _saved_game_type_halo2_territories,

	/* K saved_game_storage.h k_saved_game_builtin_file_count: the most built-ins the cache holds */
	GAME_VARIANT_HALO2_BUILTIN_LIMIT = 101,
	/* K game_variant_presets.h k_last_preset_text_index */
	GAME_VARIANT_HALO2_LAST_PRESET_TEXT_INDEX = 100,
};

/* ---------- structures */

/* K s_game_variant_flag_settings: Capture the Flag's and Assault's */
struct game_variant_halo2_flag_settings
{
	uint32_t flags;
	int32_t reset_time;
	int32_t carrier_speed;
	int32_t carrier_damage;
	int32_t marker_mode;
	int32_t objective_mode;
	int16_t bomb_arming_time;
	int16_t bomb_fuse_time;
};

/* K s_game_variant_ball_settings: Oddball's */
struct game_variant_halo2_ball_settings
{
	uint32_t flags;
	int16_t ball_count;
	int16_t carrier_damage;
	int16_t carrier_speed;
	int16_t marker_mode;
};

/* K s_game_variant_king_settings: King of the Hill's and Juggernaut's */
struct game_variant_halo2_king_settings
{
	uint32_t flags;
	int16_t mode_parameter;
};

/* K s_game_variant_territories_settings */
struct game_variant_halo2_territories_settings
{
	int16_t territory_count;
	int16_t neutralization_time;
	int16_t capture_time;
};

/* K s_game_variant: saved files and the session keep the same bytes */
struct game_variant_halo2
{
	uint16_t flags;
	unsigned char unknown02;
	signed char preset_text_index; /* NONE: no preset description */
	uint16_t name[GAME_VARIANT_HALO2_NAME_CAPACITY];
	int32_t engine_type; /* K e_match_engine (GAME_ENGINE_HALO2_TYPE_*) */
	uint32_t rule_flags; /* K e_variant_rule_bit; bit 0 teams */
	int32_t round_limit;
	int32_t score_limit;
	int32_t round_time_limit;
	int32_t menu_setting_0e;
	unsigned char unknown5c[0x74 - 0x5C];
	int32_t menu_setting_0f;
	int32_t living_player_limit;
	int32_t starting_lives;
	int32_t respawn_time;
	int32_t suicide_penalty_time;
	int32_t shield_mode;
	unsigned char unknown8c[0xA4 - 0x8C];
	int32_t team_scoring;
	int32_t team_respawn_mode;
	int32_t betrayal_penalty_time;
	int32_t reserved_zero;
	int32_t team_limit; /* 1 to 8; 0 allows eight */
	unsigned char unknownb8[0xCC - 0xB8];
	signed char vehicle_respawn_rate;
	signed char first_vehicle_choice;
	signed char second_vehicle_choice;
	signed char third_vehicle_choice;
	signed char fourth_vehicle_choice;
	signed char fifth_vehicle_choice;
	signed char sixth_vehicle_choice;
	signed char seventh_vehicle_choice;
	signed char map_pickup_palette;
	signed char weapon_respawn_rate;
	signed char primary_starting_weapon;
	signed char secondary_starting_weapon;
	unsigned char unknownd8[GAME_VARIANT_HALO2_ENGINE_SETTINGS_OFFSET - 0xD8];
	union
	{
		uint32_t engine_flags;
		struct game_variant_halo2_flag_settings flag;
		struct game_variant_halo2_ball_settings ball;
		struct game_variant_halo2_king_settings king;
		struct game_variant_halo2_territories_settings territories;
		unsigned char engine_settings[GAME_VARIANT_HALO2_SIZE - GAME_VARIANT_HALO2_ENGINE_SETTINGS_OFFSET];
	} settings;
};

/* ---------- prototypes/GAME_VARIANTS_HALO2.C */

/* K game_variant_initialize_defaults (@retail 0x19d220, with the inline
variant_defaults_initialize): the game type's default rules and its name
from the multiplayer globals' string list */
struct game_variant_halo2 *game_variant_halo2_initialize_defaults(struct game_variant_halo2 *variant, long defaults_index);
/* K game_variant_validate_or_reset (@retail 0x19d650): true if nothing had
to change; otherwise the whole variant becomes Slayer's defaults */
int game_variant_halo2_validate_or_reset(struct game_variant_halo2 *variant);
/* K game_variant_is_valid: the check on a copy */
int game_variant_halo2_is_valid(struct game_variant_halo2 const *variant);
/* K game_variant_set_setting (@retail 0x2373be): a menu setting by its
number (K g_game_variant_fields_table) */
void game_variant_halo2_set_setting(long setting_index, struct game_variant_halo2 *variant, long value);
/* K game_variant_read_menu_option (@retail 0x2374f0) */
long game_variant_halo2_read_setting(struct game_variant_halo2 const *variant, long setting_index);
/* K game_variant_get_file_type (@retail 0x216ab0) and
saved_game_get_variant_index (@retail 0x216b00) */
long game_variant_halo2_file_type(long defaults_index);
long game_variant_halo2_defaults_index(long file_type);
/* K saved_game_file_type_from_variant: the variant's saved type by its engine */
long game_variant_halo2_file_type_from_variant(struct game_variant_halo2 const *variant);
/* K teams_enabled */
int game_variant_halo2_has_teams(struct game_variant_halo2 const *variant);
/* K ui_game_variant_build_default (@retail 0x1489b5): a saved type's
defaults with the game variant settings tag's settings for it (settings_tag
may be NULL) */
void game_variant_halo2_build_default(struct game_variant_halo2 *variant, long file_type, void const *settings_tag);
/* K game_variant_settings_add_presets (@retail 0x149f88): the settings
tag's presets as the built-in variants, each over its type's defaults, the
valid ones kept (ours: the list starts over at each call) */
void game_variant_halo2_add_presets(void const *settings_tag);
/* K saved_game_list_by_type, the built-ins' part: the indices of a saved
type's built-in variants in the order they were added; the count */
long game_variant_halo2_builtins_by_type(long file_type, long *indices, long capacity);
/* K game_variant_load of a built-in file: NULL for an index past the list */
struct game_variant_halo2 const *game_variant_halo2_builtin_get(long index);

#endif

#endif
