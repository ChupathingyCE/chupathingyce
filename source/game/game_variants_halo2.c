/*
GAME_VARIANTS_HALO2.C

Halo 2's game variants (game_variants_halo2.h): each game type's default
rules, the check every saved or networked variant goes through, and the
settings by number that presets and the menus change.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/include/game_rules/game_variant_validation.h (variant_defaults_initialize),
K/src/game_rules/game_variant_validation.cpp,
K/src/game_rules/game_variant_fields.cpp,
K/src/saves/saved_game_variant_types.cpp,
K/src/saves/saved_game_storage_blocks.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_variants_halo2.h"
#include "game/game_engine_items_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h" /* port: strings_halo2_copy (K localized_text_copy) */

#include <stddef.h>
#include <string.h>

/* ---------- definitions */

/* K s_game_variant_default_setting (game_variant_settings.h): a menu
value for game_variant_set_setting */
struct game_variant_default_setting_halo2
{
	long setting_index;
	long value;
};

/* K s_game_engine_default_settings: the settings over the built-in
defaults for one saved type */
struct game_engine_default_settings_halo2
{
	byte unknown00[8];
	struct tag_block_halo2 settings; /* game_variant_default_setting_halo2 */
	byte unknown10[4];
};

/* K s_game_variant_preset (game_variant_presets.h) */
struct game_variant_preset_halo2
{
	long name_string; /* in the settings tag's preset string list */
	long defaults_index; /* K e_variant_defaults */
	struct tag_block_halo2 settings; /* game_variant_default_setting_halo2 */
	signed char text_index; /* only 0 to 100 pick a description */
	byte unknown11[3];
};

/* K s_game_variant_settings: the ui shared globals' game variant settings
tag. ui_game_variant_build_default indexes engines by saved type minus one */
struct game_variant_settings_halo2
{
	byte unknown00[0x18];
	struct tag_block_halo2 categories;
	byte unknown20[4];
	long preset_string_list_index;
	struct tag_block_halo2 presets; /* game_variant_preset_halo2 */
	struct game_engine_default_settings_halo2 engines[SAVED_GAME_TYPE_HALO2_LAST_VARIANT - SAVED_GAME_TYPE_HALO2_FIRST_VARIANT + 1];
};

/* ---------- constants */

HALO2_CHECK_SIZE(struct game_variant_halo2, GAME_VARIANT_HALO2_SIZE);
HALO2_CHECK_SIZE(struct game_variant_default_setting_halo2, 0x8);
HALO2_CHECK_SIZE(struct game_engine_default_settings_halo2, 0x14);
HALO2_CHECK_OFFSET(struct game_engine_default_settings_halo2, settings, 0x8);
HALO2_CHECK_SIZE(struct game_variant_preset_halo2, 0x14);
HALO2_CHECK_OFFSET(struct game_variant_preset_halo2, text_index, 0x10);
HALO2_CHECK_OFFSET(struct game_variant_settings_halo2, categories, 0x18);
HALO2_CHECK_OFFSET(struct game_variant_settings_halo2, preset_string_list_index, 0x24);
HALO2_CHECK_OFFSET(struct game_variant_settings_halo2, presets, 0x28);
HALO2_CHECK_OFFSET(struct game_variant_settings_halo2, engines, 0x30);
HALO2_CHECK_SIZE(struct game_variant_settings_halo2, 0xE4);
HALO2_CHECK_OFFSET(struct game_variant_halo2, engine_type, 0x44);
HALO2_CHECK_OFFSET(struct game_variant_halo2, rule_flags, 0x48);
HALO2_CHECK_OFFSET(struct game_variant_halo2, team_limit, 0xB4);
HALO2_CHECK_OFFSET(struct game_variant_halo2, vehicle_respawn_rate, 0xCC);
HALO2_CHECK_OFFSET(struct game_variant_halo2, settings, GAME_VARIANT_HALO2_ENGINE_SETTINGS_OFFSET);
HALO2_CHECK_OFFSET(struct game_variant_halo2, settings.king.mode_parameter, 0xF4);

enum
{
	/* K game_variant_validation.h */
	VARIANT_HEADER_FLAG_MASK = 1,
	VARIANT_RULE_MASK = 0x7FFF,
	VARIANT_FLAG_MODE_MASK = 0xFF,
	VARIANT_SLAYER_MASK = 7,
	VARIANT_BALL_MASK = 7,
	VARIANT_HILL_MASK = 0x1F,
	VARIANT_JUGGERNAUT_MASK = 0x7F,
	VARIANT_SETTING_0E_LIMIT = 2,
	VARIANT_SETTING_0F_LIMIT = 16,
	VARIANT_MAX_SECONDS = 0x7FFF,
	VARIANT_MAX_BOMB_SECONDS = 15,
	VARIANT_MAX_ROUND_LIMIT = 6,
	VARIANT_MAX_SCORE = 0x7FFF,
	VARIANT_MAX_LIVES = 0x7FFF,
	VARIANT_MAX_SHIELD_MODE = 2,
	VARIANT_MAX_TEAM_SCORING = 2,
	VARIANT_MAX_TEAM_RESPAWN_MODE = 2,
	VARIANT_MAX_RESPAWN_RATE = 3,
	VARIANT_MAX_VEHICLE_CHOICE_1_2 = 7,
	VARIANT_MAX_VEHICLE_CHOICE_3_5 = 4,
	VARIANT_MAX_VEHICLE_CHOICE_6_7 = 6,
	VARIANT_MAX_PICKUP_PALETTE = 19,
	VARIANT_MAX_STARTING_WEAPON = 20,
	VARIANT_MAX_SPEED = 2,
	VARIANT_MAX_CARRIER_DAMAGE = 1,
	VARIANT_MAX_MARKER_MODE = 3,
	VARIANT_MAX_OBJECTIVE_MODE = 2,
	VARIANT_MAX_BALLS = 3,
	VARIANT_MAX_TERRITORIES = 8,

	VARIANT_DEFAULT_RULES = 0xF9A,
	VARIANT_DEFAULT_SLAYER_SCORE = 25,
	VARIANT_DEFAULT_JUGGERNAUT_SCORE = 15,
	VARIANT_DEFAULT_HILL_SCORE = 120,
	VARIANT_DEFAULT_BALL_SCORE = 120,
	VARIANT_DEFAULT_TERRITORIES_SCORE = 300,
	VARIANT_DEFAULT_CTF_SCORE = 3,
	VARIANT_DEFAULT_ASSAULT_SCORE = 3,
	VARIANT_DEFAULT_JUGGERNAUT_SPEED = 2,
	VARIANT_DEFAULT_BALL_COUNT = 1,
	VARIANT_DEFAULT_TERRITORY_COUNT = 3,
	VARIANT_DEFAULT_ROUND_SECONDS = 480,
	VARIANT_DEFAULT_TEAM_RESPAWN_SECONDS = 10,
	VARIANT_DEFAULT_RESPAWN_SECONDS = 5,
	VARIANT_DEFAULT_BETRAYAL_SECONDS = 10,
	VARIANT_DEFAULT_HILL_SECONDS = 60,
	VARIANT_DEFAULT_ARM_SECONDS = 5,
	VARIANT_DEFAULT_FUSE_SECONDS = 3,
	VARIANT_DEFAULT_RESET_SECONDS = 30,
	VARIANT_DEFAULT_CAPTURE_SECONDS = 5,
	VARIANT_DEFAULT_NEUTRALIZATION_SECONDS = 5,
	VARIANT_DEFAULT_BALL_MARKER = 0,
	VARIANT_DEFAULT_ASSAULT_MARKER = 1,
	VARIANT_DEFAULT_CTF_MARKER = 0,
	VARIANT_INDIVIDUAL_RESPAWN = 2,

	/* K e_variant_engine_bit */
	_variant_slayer_bonus_bit = 0,
	_variant_objective_overtime_bit,
	_variant_touch_return_bit,
	_variant_home_flag_bit,
	_variant_carrier_vehicle_bit,
	_variant_retained_charge_bit,
	_variant_carrier_resistance_bit,
	_variant_carrier_camouflage_bit,

	SLAYER_DEFAULT_OFF = 5,
	SLAYER_DEFAULT_ON = 2,
	JUGGERNAUT_DEFAULT_OFF = 0x24,
	JUGGERNAUT_DEFAULT_ON = 0x1B,
	ASSAULT_DEFAULT_OFF = (1 << _variant_touch_return_bit) | (1 << _variant_home_flag_bit) |
		(1 << _variant_carrier_vehicle_bit) | (1 << _variant_carrier_resistance_bit) | (1 << _variant_carrier_camouflage_bit),
	ASSAULT_DEFAULT_ON = (1 << _variant_objective_overtime_bit) | (1 << _variant_retained_charge_bit),
	CTF_DEFAULT_OFF = ASSAULT_DEFAULT_OFF | (1 << _variant_retained_charge_bit),
	CTF_DEFAULT_ON = 1 << _variant_objective_overtime_bit,

	/* K string_handles.h: the default names in the multiplayer globals' string list */
	VARIANT_DEFAULT_NAME_SLAYER = 0x0E000780,
	VARIANT_DEFAULT_NAME_ODDBALL = 0x0F000781,
	VARIANT_DEFAULT_NAME_JUGGERNAUT = 0x12000783,
	VARIANT_DEFAULT_NAME_KING_OF_THE_HILL = 0x0C000782,
	VARIANT_DEFAULT_NAME_CAPTURE_THE_FLAG = 0x0B00077F,
	VARIANT_DEFAULT_NAME_ASSAULT = 0x0F000785,
	VARIANT_DEFAULT_NAME_TERRITORIES = 0x13000784,

	/* K e_variant_field_type */
	_variant_field_none = 0,
	_variant_field_word_bit,
	_variant_field_dword_bit,
	_variant_field_boolean,
	_variant_field_byte,
	_variant_field_short,
	_variant_field_long,
};

#define K_VARIANT_DEFAULT_KEEP_MASK 0xFFFF8F9BUL

/* ---------- the fields table */

/* K g_game_variant_fields_table: each setting's field, as K's describe
functions give it (type, offset, bit); every numeric one has scale 1 */
struct variant_field_halo2
{
	unsigned char type;
	unsigned char bit;
	unsigned short offset;
};

#define LONG_FIELD(member) { _variant_field_long, 0, (unsigned short)offsetof(struct game_variant_halo2, member) }
#define SHORT_FIELD(member) { _variant_field_short, 0, (unsigned short)offsetof(struct game_variant_halo2, member) }
#define BYTE_FIELD(member) { _variant_field_byte, 0, (unsigned short)offsetof(struct game_variant_halo2, member) }
#define RULE_BIT(bit) { _variant_field_dword_bit, (bit), (unsigned short)offsetof(struct game_variant_halo2, rule_flags) }
#define ENGINE_BIT(bit) { _variant_field_dword_bit, (bit), (unsigned short)offsetof(struct game_variant_halo2, settings.engine_flags) }
#define NO_FIELD { _variant_field_none, 0, 0 }

#define ROUND_LIMIT LONG_FIELD(round_limit)
#define SCORE_LIMIT LONG_FIELD(score_limit)
#define TIME_LIMIT LONG_FIELD(round_time_limit)
#define MAP_RESET RULE_BIT(3)
#define TIEBREAKER RULE_BIT(4)
#define OPTIONAL_TEAM RULE_BIT(5)
#define SETTING_0E LONG_FIELD(menu_setting_0e)
#define SETTING_0F LONG_FIELD(menu_setting_0f)
#define LIVES LONG_FIELD(starting_lives)
#define RESPAWN_TIME LONG_FIELD(respawn_time)
#define SUICIDE_PENALTY LONG_FIELD(suicide_penalty_time)
#define SHIELDS LONG_FIELD(shield_mode)
#define MOTION_SENSOR RULE_BIT(1)
#define CAMOUFLAGE RULE_BIT(2)
#define TEAM_SWITCHING RULE_BIT(6)
#define TEAM_SCORING LONG_FIELD(team_scoring)
#define FRIENDLY_FIRE RULE_BIT(7)
#define TEAM_RESPAWN LONG_FIELD(team_respawn_mode)
#define BETRAYAL_PENALTY LONG_FIELD(betrayal_penalty_time)
#define SLAYER_BONUS ENGINE_BIT(_variant_slayer_bonus_bit)
#define OBJECTIVE_OVERTIME ENGINE_BIT(_variant_objective_overtime_bit)
#define TOUCH_RETURN ENGINE_BIT(_variant_touch_return_bit)
#define HOME_FLAG ENGINE_BIT(_variant_home_flag_bit)
#define CARRIER_VEHICLE ENGINE_BIT(_variant_carrier_vehicle_bit)
#define RETAINED_CHARGE ENGINE_BIT(_variant_retained_charge_bit)
#define CARRIER_RESISTANCE ENGINE_BIT(_variant_carrier_resistance_bit)
#define CARRIER_CAMOUFLAGE ENGINE_BIT(_variant_carrier_camouflage_bit)
#define MODE_PARAMETER SHORT_FIELD(settings.king.mode_parameter)
#define ODDBALL_DAMAGE SHORT_FIELD(settings.ball.carrier_damage)
#define ODDBALL_SPEED SHORT_FIELD(settings.ball.carrier_speed)
#define ODDBALL_MARKER SHORT_FIELD(settings.ball.marker_mode)
#define OBJECTIVE_MODE LONG_FIELD(settings.flag.objective_mode)
#define OBJECTIVE_RESET LONG_FIELD(settings.flag.reset_time)
#define CARRIER_SPEED LONG_FIELD(settings.flag.carrier_speed)
#define CARRIER_DAMAGE LONG_FIELD(settings.flag.carrier_damage)
#define OBJECTIVE_MARKER LONG_FIELD(settings.flag.marker_mode)
#define BOMB_ARMING SHORT_FIELD(settings.flag.bomb_arming_time)
#define BOMB_FUSE SHORT_FIELD(settings.flag.bomb_fuse_time)
#define TERRITORY_COUNT SHORT_FIELD(settings.territories.territory_count)
#define TERRITORY_NEUTRALIZATION SHORT_FIELD(settings.territories.neutralization_time)

static struct variant_field_halo2 const game_variant_halo2_fields[GAME_VARIANT_HALO2_SETTING_COUNT] =
{
	/* 0x00 through 0x0f */
	ROUND_LIMIT, SCORE_LIMIT, SCORE_LIMIT, SCORE_LIMIT, SCORE_LIMIT, SCORE_LIMIT, SCORE_LIMIT, SCORE_LIMIT,
	SCORE_LIMIT, SCORE_LIMIT, TIME_LIMIT, MAP_RESET, TIEBREAKER, OPTIONAL_TEAM, SETTING_0E, SETTING_0F,
	/* 0x10 through 0x1f */
	LIVES, RESPAWN_TIME, SUICIDE_PENALTY, SHIELDS, MOTION_SENSOR, CAMOUFLAGE, TEAM_SWITCHING, TEAM_SCORING,
	FRIENDLY_FIRE, TEAM_RESPAWN, BETRAYAL_PENALTY, NO_FIELD, SLAYER_BONUS, OBJECTIVE_OVERTIME, TOUCH_RETURN, NO_FIELD,
	/* 0x20 through 0x2f */
	NO_FIELD, NO_FIELD, NO_FIELD, NO_FIELD, NO_FIELD, NO_FIELD, SLAYER_BONUS, OBJECTIVE_OVERTIME,
	MODE_PARAMETER, TOUCH_RETURN, HOME_FLAG, MODE_PARAMETER, ODDBALL_DAMAGE, ODDBALL_SPEED, SLAYER_BONUS, ODDBALL_MARKER,
	/* 0x30 through 0x3f */
	NO_FIELD, NO_FIELD, OBJECTIVE_MODE, OBJECTIVE_OVERTIME, TOUCH_RETURN, HOME_FLAG, OBJECTIVE_RESET, CARRIER_SPEED,
	CARRIER_DAMAGE, CARRIER_VEHICLE, OBJECTIVE_MARKER, OBJECTIVE_MODE, OBJECTIVE_OVERTIME, OBJECTIVE_RESET, HOME_FLAG,
	BOMB_ARMING,
	/* 0x40 through 0x4f */
	CARRIER_SPEED, CARRIER_DAMAGE, CARRIER_VEHICLE, OBJECTIVE_MARKER, HOME_FLAG, CARRIER_VEHICLE, RETAINED_CHARGE,
	OBJECTIVE_OVERTIME, TOUCH_RETURN, SLAYER_BONUS, TERRITORY_COUNT, BYTE_FIELD(vehicle_respawn_rate),
	BYTE_FIELD(first_vehicle_choice), BYTE_FIELD(second_vehicle_choice), BYTE_FIELD(third_vehicle_choice),
	BYTE_FIELD(fourth_vehicle_choice),
	/* 0x50 through 0x5f */
	BYTE_FIELD(fifth_vehicle_choice), BYTE_FIELD(sixth_vehicle_choice), BYTE_FIELD(seventh_vehicle_choice),
	BYTE_FIELD(map_pickup_palette), RULE_BIT(8), RULE_BIT(9), RULE_BIT(10), BYTE_FIELD(weapon_respawn_rate), RULE_BIT(11),
	BYTE_FIELD(primary_starting_weapon), LONG_FIELD(living_player_limit), RULE_BIT(0), TOUCH_RETURN, LONG_FIELD(team_limit),
	BYTE_FIELD(secondary_starting_weapon), BOMB_FUSE,
	/* 0x60 through 0x6f */
	MODE_PARAMETER, RETAINED_CHARGE, TERRITORY_NEUTRALIZATION, MODE_PARAMETER, OBJECTIVE_OVERTIME, CARRIER_VEHICLE,
	TOUCH_RETURN, HOME_FLAG, RULE_BIT(12), RULE_BIT(13), CARRIER_RESISTANCE, CARRIER_CAMOUFLAGE, CARRIER_RESISTANCE,
	CARRIER_RESISTANCE, CARRIER_CAMOUFLAGE, RULE_BIT(14),
};

/* ---------- private code */

static long pin_long(long value, long lower, long upper)
{
	return value < lower ? lower : value > upper ? upper : value;
}

#define PIN_FIELD(field, lower, upper) ((field) = pin_long((long)(field), (lower), (upper)))

/* K flag_settings_verify */
static void flag_settings_verify(
	struct game_variant_halo2_flag_settings *settings)
{
	settings->flags &= VARIANT_FLAG_MODE_MASK;
	PIN_FIELD(settings->reset_time, 0, VARIANT_MAX_SECONDS);
	PIN_FIELD(settings->carrier_speed, 0, VARIANT_MAX_SPEED);
	PIN_FIELD(settings->carrier_damage, 0, VARIANT_MAX_CARRIER_DAMAGE);
	PIN_FIELD(settings->marker_mode, 0, VARIANT_MAX_MARKER_MODE);
	PIN_FIELD(settings->objective_mode, 0, VARIANT_MAX_OBJECTIVE_MODE);
}

/* K king_settings_verify */
static void king_settings_verify(
	struct game_variant_halo2_king_settings *settings,
	unsigned long flags_mask,
	long maximum)
{
	settings->flags &= flags_mask;
	PIN_FIELD(settings->mode_parameter, 0, maximum);
}

/* ---------- public code */

/* K game_variant_initialize_defaults (@retail 0x19d220) with K
variant_defaults_initialize (game_variant_validation.h) */
struct game_variant_halo2 *game_variant_halo2_initialize_defaults(
	struct game_variant_halo2 *variant,
	long defaults_index)
{
	struct game_variant_halo2 result;
	struct globals_halo2 *globals = globals_halo2_get();
	long engine = GAME_ENGINE_HALO2_TYPE_SLAYER;
	long string_handle = 0;
	unsigned short name[LOCALIZED_TEXT_CAPACITY_HALO2];
	int teams_by_default;
	long i;

	memset(&result, 0, sizeof(result));
	switch (defaults_index)
	{
	case _game_variant_defaults_halo2_slayer:
		engine = GAME_ENGINE_HALO2_TYPE_SLAYER;
		string_handle = VARIANT_DEFAULT_NAME_SLAYER;
		break;
	case _game_variant_defaults_halo2_juggernaut:
		engine = GAME_ENGINE_HALO2_TYPE_JUGGERNAUT;
		string_handle = VARIANT_DEFAULT_NAME_JUGGERNAUT;
		break;
	case _game_variant_defaults_halo2_king_of_the_hill:
		engine = GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL;
		string_handle = VARIANT_DEFAULT_NAME_KING_OF_THE_HILL;
		break;
	case _game_variant_defaults_halo2_oddball:
		engine = GAME_ENGINE_HALO2_TYPE_ODDBALL;
		string_handle = VARIANT_DEFAULT_NAME_ODDBALL;
		break;
	case _game_variant_defaults_halo2_capture_the_flag:
		engine = GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG;
		string_handle = VARIANT_DEFAULT_NAME_CAPTURE_THE_FLAG;
		break;
	case _game_variant_defaults_halo2_assault:
		engine = GAME_ENGINE_HALO2_TYPE_ASSAULT;
		string_handle = VARIANT_DEFAULT_NAME_ASSAULT;
		break;
	case _game_variant_defaults_halo2_territories:
		engine = GAME_ENGINE_HALO2_TYPE_TERRITORIES;
		string_handle = VARIANT_DEFAULT_NAME_TERRITORIES;
		break;
	}

	/* the name from the multiplayer globals' string list (K
	s_multiplayer_globals_element::string_list_tag_index, at 0x1c) */
	name[0] = 0;
	if (globals && globals->multiplayer_globals_tag_index != NONE)
	{
		unsigned char const *multiplayer = tag_get(0x6D756C67UL /* 'mulg' */, globals->multiplayer_globals_tag_index);
		unsigned char const *universal = multiplayer ?
			tag_block_halo2_element((struct tag_block_halo2 const *)multiplayer, 0, 0x20) : NULL;

		if (universal)
		{
			int32_t string_list;

			memcpy(&string_list, universal + 0x1C, sizeof(string_list));
			if (string_list != NONE)
				strings_halo2_copy((long)string_list, string_handle, name);
		}
	}
	for (i = 0; i < GAME_VARIANT_HALO2_NAME_LIMIT && name[i]; i++)
		result.name[i] = name[i];
	result.name[i] = 0;
	result.engine_type = (int32_t)engine;
	result.preset_text_index = NONE;

	/* the last three defaults use teams */
	teams_by_default = defaults_index >= _game_variant_defaults_halo2_capture_the_flag &&
		defaults_index <= _game_variant_defaults_halo2_territories;
	if (teams_by_default)
		result.rule_flags |= GAME_VARIANT_HALO2_TEAMS_FLAG;
	else
		result.rule_flags &= ~(uint32_t)GAME_VARIANT_HALO2_TEAMS_FLAG;
	result.rule_flags = (uint32_t)((result.rule_flags & K_VARIANT_DEFAULT_KEEP_MASK) | VARIANT_DEFAULT_RULES);

	result.round_limit = 0; /* K _variant_single_round */
	switch (defaults_index)
	{
	case _game_variant_defaults_halo2_slayer: result.score_limit = VARIANT_DEFAULT_SLAYER_SCORE; break;
	case _game_variant_defaults_halo2_juggernaut: result.score_limit = VARIANT_DEFAULT_JUGGERNAUT_SCORE; break;
	case _game_variant_defaults_halo2_king_of_the_hill: result.score_limit = VARIANT_DEFAULT_HILL_SCORE; break;
	case _game_variant_defaults_halo2_oddball: result.score_limit = VARIANT_DEFAULT_BALL_SCORE; break;
	case _game_variant_defaults_halo2_territories: result.score_limit = VARIANT_DEFAULT_TERRITORIES_SCORE; break;
	case _game_variant_defaults_halo2_capture_the_flag: result.score_limit = VARIANT_DEFAULT_CTF_SCORE; break;
	case _game_variant_defaults_halo2_assault: result.score_limit = VARIANT_DEFAULT_ASSAULT_SCORE; break;
	}

	result.round_time_limit = VARIANT_DEFAULT_ROUND_SECONDS;
	result.menu_setting_0e = 0;
	result.menu_setting_0f = VARIANT_SETTING_0F_LIMIT;
	result.living_player_limit = GAME_VARIANT_HALO2_PLAYER_LIMIT;
	result.starting_lives = 0; /* K _variant_unlimited_lives */
	result.respawn_time = teams_by_default ? VARIANT_DEFAULT_TEAM_RESPAWN_SECONDS : VARIANT_DEFAULT_RESPAWN_SECONDS;
	result.suicide_penalty_time = teams_by_default ? VARIANT_DEFAULT_TEAM_RESPAWN_SECONDS : VARIANT_DEFAULT_RESPAWN_SECONDS;
	result.shield_mode = 0;
	result.team_scoring = 0;
	result.team_respawn_mode = VARIANT_INDIVIDUAL_RESPAWN;
	result.betrayal_penalty_time = VARIANT_DEFAULT_BETRAYAL_SECONDS;
	result.reserved_zero = 0;
	/* the vehicles, weapons and starting weapons as the map has them: all 0 */

	switch (defaults_index)
	{
	case _game_variant_defaults_halo2_slayer:
		result.settings.engine_flags = (result.settings.engine_flags & ~(uint32_t)SLAYER_DEFAULT_OFF) | SLAYER_DEFAULT_ON;
		break;
	case _game_variant_defaults_halo2_juggernaut:
		result.settings.king.mode_parameter = VARIANT_DEFAULT_JUGGERNAUT_SPEED;
		result.settings.king.flags = (result.settings.king.flags & ~(uint32_t)JUGGERNAUT_DEFAULT_OFF) | JUGGERNAUT_DEFAULT_ON;
		break;
	case _game_variant_defaults_halo2_king_of_the_hill:
		result.settings.king.flags &= ~(uint32_t)VARIANT_HILL_MASK;
		result.settings.king.mode_parameter = VARIANT_DEFAULT_HILL_SECONDS;
		break;
	case _game_variant_defaults_halo2_oddball:
		result.settings.ball.flags &= ~(uint32_t)VARIANT_BALL_MASK;
		result.settings.ball.ball_count = VARIANT_DEFAULT_BALL_COUNT;
		result.settings.ball.carrier_damage = 0;
		result.settings.ball.carrier_speed = 0;
		result.settings.ball.marker_mode = VARIANT_DEFAULT_BALL_MARKER;
		break;
	case _game_variant_defaults_halo2_assault:
		result.settings.flag.flags = (result.settings.flag.flags & ~(uint32_t)ASSAULT_DEFAULT_OFF) | ASSAULT_DEFAULT_ON;
		result.settings.flag.carrier_damage = 0;
		result.settings.flag.bomb_arming_time = VARIANT_DEFAULT_ARM_SECONDS;
		result.settings.flag.bomb_fuse_time = VARIANT_DEFAULT_FUSE_SECONDS;
		result.settings.flag.reset_time = VARIANT_DEFAULT_RESET_SECONDS;
		result.settings.flag.carrier_speed = 0;
		result.settings.flag.objective_mode = 0;
		result.settings.flag.marker_mode = VARIANT_DEFAULT_ASSAULT_MARKER;
		break;
	case _game_variant_defaults_halo2_capture_the_flag:
		result.settings.flag.flags = (result.settings.flag.flags & ~(uint32_t)CTF_DEFAULT_OFF) | CTF_DEFAULT_ON;
		result.settings.flag.carrier_damage = 0;
		result.settings.flag.bomb_arming_time = 0;
		result.settings.flag.bomb_fuse_time = 0;
		result.settings.flag.reset_time = VARIANT_DEFAULT_RESET_SECONDS;
		result.settings.flag.carrier_speed = 0;
		result.settings.flag.objective_mode = 0;
		result.settings.flag.marker_mode = VARIANT_DEFAULT_CTF_MARKER;
		break;
	case _game_variant_defaults_halo2_territories:
		result.settings.territories.capture_time = VARIANT_DEFAULT_CAPTURE_SECONDS;
		result.settings.territories.territory_count = VARIANT_DEFAULT_TERRITORY_COUNT;
		result.settings.territories.neutralization_time = VARIANT_DEFAULT_NEUTRALIZATION_SECONDS;
		break;
	}
	*variant = result;
	return variant;
}

/* K game_variant_validate_or_reset (@retail 0x19d650) */
int game_variant_halo2_validate_or_reset(
	struct game_variant_halo2 *variant)
{
	struct game_variant_halo2 original = *variant;

	variant->flags &= VARIANT_HEADER_FLAG_MASK;
	variant->name[GAME_VARIANT_HALO2_NAME_LIMIT] = 0;
	variant->rule_flags &= VARIANT_RULE_MASK;
	PIN_FIELD(variant->round_limit, 0, VARIANT_MAX_ROUND_LIMIT);
	PIN_FIELD(variant->score_limit, 0, VARIANT_MAX_SCORE);
	PIN_FIELD(variant->round_time_limit, 0, VARIANT_MAX_SECONDS);
	PIN_FIELD(variant->menu_setting_0e, 0, VARIANT_SETTING_0E_LIMIT);
	PIN_FIELD(variant->menu_setting_0f, 0, VARIANT_SETTING_0F_LIMIT);
	PIN_FIELD(variant->living_player_limit, 0, GAME_VARIANT_HALO2_PLAYER_LIMIT);
	PIN_FIELD(variant->starting_lives, 0, VARIANT_MAX_LIVES);
	PIN_FIELD(variant->respawn_time, 0, VARIANT_MAX_SECONDS);
	PIN_FIELD(variant->suicide_penalty_time, 0, VARIANT_MAX_SECONDS);
	PIN_FIELD(variant->shield_mode, 0, VARIANT_MAX_SHIELD_MODE);
	PIN_FIELD(variant->team_scoring, 0, VARIANT_MAX_TEAM_SCORING);
	PIN_FIELD(variant->team_respawn_mode, 0, VARIANT_MAX_TEAM_RESPAWN_MODE);
	PIN_FIELD(variant->betrayal_penalty_time, 0, VARIANT_MAX_SECONDS);
	variant->reserved_zero = 0;
	PIN_FIELD(variant->team_limit, 0, GAME_VARIANT_HALO2_TEAM_LIMIT);

	PIN_FIELD(variant->vehicle_respawn_rate, 0, VARIANT_MAX_RESPAWN_RATE);
	PIN_FIELD(variant->first_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_1_2);
	PIN_FIELD(variant->second_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_1_2);
	PIN_FIELD(variant->third_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_3_5);
	PIN_FIELD(variant->fourth_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_3_5);
	PIN_FIELD(variant->fifth_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_3_5);
	PIN_FIELD(variant->sixth_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_6_7);
	PIN_FIELD(variant->seventh_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_6_7);
	PIN_FIELD(variant->map_pickup_palette, 0, VARIANT_MAX_PICKUP_PALETTE);
	PIN_FIELD(variant->weapon_respawn_rate, 0, VARIANT_MAX_RESPAWN_RATE);
	PIN_FIELD(variant->primary_starting_weapon, 0, VARIANT_MAX_STARTING_WEAPON);
	PIN_FIELD(variant->secondary_starting_weapon, 0, VARIANT_MAX_STARTING_WEAPON);

	/* the union only when the engine was in range */
	PIN_FIELD(variant->engine_type, GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG, GAME_ENGINE_HALO2_TYPE_ASSAULT);
	if (variant->engine_type == original.engine_type)
	{
		switch (variant->engine_type)
		{
		case GAME_ENGINE_HALO2_TYPE_ASSAULT:
			PIN_FIELD(variant->settings.flag.bomb_arming_time, 0, VARIANT_MAX_BOMB_SECONDS);
			PIN_FIELD(variant->settings.flag.bomb_fuse_time, 0, VARIANT_MAX_BOMB_SECONDS);
			/* and Capture the Flag's */
		case GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG:
			variant->rule_flags |= GAME_VARIANT_HALO2_TEAMS_FLAG;
			flag_settings_verify(&variant->settings.flag);
			break;
		case GAME_ENGINE_HALO2_TYPE_SLAYER:
			variant->settings.engine_flags &= VARIANT_SLAYER_MASK;
			break;
		case GAME_ENGINE_HALO2_TYPE_ODDBALL:
			variant->settings.ball.flags &= VARIANT_BALL_MASK;
			PIN_FIELD(variant->settings.ball.ball_count, 0, VARIANT_MAX_BALLS);
			PIN_FIELD(variant->settings.ball.carrier_damage, 0, VARIANT_MAX_CARRIER_DAMAGE);
			PIN_FIELD(variant->settings.ball.carrier_speed, 0, VARIANT_MAX_SPEED);
			PIN_FIELD(variant->settings.ball.marker_mode, 0, VARIANT_MAX_MARKER_MODE);
			break;
		case GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL:
			king_settings_verify(&variant->settings.king, VARIANT_HILL_MASK, VARIANT_MAX_SECONDS);
			break;
		case GAME_ENGINE_HALO2_TYPE_JUGGERNAUT:
			variant->rule_flags &= ~(uint32_t)GAME_VARIANT_HALO2_TEAMS_FLAG;
			king_settings_verify(&variant->settings.king, VARIANT_JUGGERNAUT_MASK, VARIANT_MAX_SPEED);
			break;
		case GAME_ENGINE_HALO2_TYPE_TERRITORIES:
			PIN_FIELD(variant->settings.territories.territory_count, 1, VARIANT_MAX_TERRITORIES);
			PIN_FIELD(variant->settings.territories.neutralization_time, 1, VARIANT_MAX_SECONDS);
			PIN_FIELD(variant->settings.territories.capture_time, 1, VARIANT_MAX_SECONDS);
			break;
		default:
			/* K: types 5 and 6 are invalid */
			variant->engine_type = 10; /* K _match_engine_invalid */
			break;
		}
	}
	if (memcmp(&original, variant, sizeof(original)) != 0)
	{
		game_variant_halo2_initialize_defaults(variant, _game_variant_defaults_halo2_slayer);
		return 0;
	}
	return 1;
}

/* K game_variant_is_valid (@retail 0x19d620) */
int game_variant_halo2_is_valid(
	struct game_variant_halo2 const *variant)
{
	struct game_variant_halo2 copy = *variant;

	return game_variant_halo2_validate_or_reset(&copy);
}

/* K game_variant_set_setting (@retail 0x2373be): a nonzero value sets a
flag; numbers are stored without a range check (every scale is 1) */
void game_variant_halo2_set_setting(
	long setting_index,
	struct game_variant_halo2 *variant,
	long value)
{
	struct variant_field_halo2 const *field;
	unsigned char *bytes = (unsigned char *)variant;

	if (!variant || setting_index < 0 || setting_index >= GAME_VARIANT_HALO2_SETTING_COUNT)
		return;
	field = &game_variant_halo2_fields[setting_index];
	switch (field->type)
	{
	case _variant_field_dword_bit:
	{
		uint32_t word;

		memcpy(&word, bytes + field->offset, sizeof(word));
		if (value)
			word |= 1U << field->bit;
		else
			word &= ~(1U << field->bit);
		memcpy(bytes + field->offset, &word, sizeof(word));
		break;
	}
	case _variant_field_byte:
		bytes[field->offset] = (unsigned char)value;
		break;
	case _variant_field_short:
	{
		uint16_t number = (uint16_t)value;

		memcpy(bytes + field->offset, &number, sizeof(number));
		break;
	}
	case _variant_field_long:
	{
		int32_t number = (int32_t)value;

		memcpy(bytes + field->offset, &number, sizeof(number));
		break;
	}
	}
}

/* K game_variant_read_menu_option (@retail 0x2374f0): bytes read unsigned */
long game_variant_halo2_read_setting(
	struct game_variant_halo2 const *variant,
	long setting_index)
{
	struct variant_field_halo2 const *field;
	unsigned char const *bytes = (unsigned char const *)variant;

	if (!variant || setting_index < 0 || setting_index >= GAME_VARIANT_HALO2_SETTING_COUNT)
		return 0;
	field = &game_variant_halo2_fields[setting_index];
	switch (field->type)
	{
	case _variant_field_dword_bit:
	{
		uint32_t word;

		memcpy(&word, bytes + field->offset, sizeof(word));
		return (word & (1U << field->bit)) != 0;
	}
	case _variant_field_byte:
		return bytes[field->offset];
	case _variant_field_short:
	{
		int16_t number;

		memcpy(&number, bytes + field->offset, sizeof(number));
		return number;
	}
	case _variant_field_long:
	{
		int32_t number;

		memcpy(&number, bytes + field->offset, sizeof(number));
		return number;
	}
	}
	return 0;
}

/* K game_variant_get_file_type (@retail 0x216ab0) */
long game_variant_halo2_file_type(
	long defaults_index)
{
	switch (defaults_index)
	{
	case _game_variant_defaults_halo2_oddball: return _saved_game_type_halo2_oddball;
	case _game_variant_defaults_halo2_juggernaut: return _saved_game_type_halo2_juggernaut;
	case _game_variant_defaults_halo2_king_of_the_hill: return _saved_game_type_halo2_king_of_the_hill;
	case _game_variant_defaults_halo2_capture_the_flag: return _saved_game_type_halo2_capture_the_flag;
	case _game_variant_defaults_halo2_assault: return _saved_game_type_halo2_assault;
	case _game_variant_defaults_halo2_territories: return _saved_game_type_halo2_territories;
	default: return _saved_game_type_halo2_slayer;
	}
}

/* K saved_game_get_variant_index (@retail 0x216b00) */
long game_variant_halo2_defaults_index(
	long file_type)
{
	switch (file_type)
	{
	case _saved_game_type_halo2_oddball: return _game_variant_defaults_halo2_oddball;
	case _saved_game_type_halo2_juggernaut: return _game_variant_defaults_halo2_juggernaut;
	case _saved_game_type_halo2_king_of_the_hill: return _game_variant_defaults_halo2_king_of_the_hill;
	case _saved_game_type_halo2_capture_the_flag: return _game_variant_defaults_halo2_capture_the_flag;
	case _saved_game_type_halo2_assault: return _game_variant_defaults_halo2_assault;
	case _saved_game_type_halo2_territories: return _game_variant_defaults_halo2_territories;
	default: return _game_variant_defaults_halo2_slayer;
	}
}

/* K saved_game_file_type_from_variant (@retail 0x216a50); (ours) NONE for
an engine that isn't one of the seven */
long game_variant_halo2_file_type_from_variant(
	struct game_variant_halo2 const *variant)
{
	switch (variant->engine_type)
	{
	case GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG: return _saved_game_type_halo2_capture_the_flag;
	case GAME_ENGINE_HALO2_TYPE_ASSAULT: return _saved_game_type_halo2_assault;
	case GAME_ENGINE_HALO2_TYPE_SLAYER: return _saved_game_type_halo2_slayer;
	case GAME_ENGINE_HALO2_TYPE_ODDBALL: return _saved_game_type_halo2_oddball;
	case GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL: return _saved_game_type_halo2_king_of_the_hill;
	case GAME_ENGINE_HALO2_TYPE_TERRITORIES: return _saved_game_type_halo2_territories;
	case GAME_ENGINE_HALO2_TYPE_JUGGERNAUT: return _saved_game_type_halo2_juggernaut;
	}
	return NONE;
}

/* K teams_enabled (s_game_variant's first rule bit) */
int game_variant_halo2_has_teams(
	struct game_variant_halo2 const *variant)
{
	return variant && (variant->rule_flags & GAME_VARIANT_HALO2_TEAMS_FLAG) != 0;
}

/* K s_saved_game_storage_cache's built-in files, the variants' */
static struct
{
	long count;
	struct game_variant_halo2 variants[GAME_VARIANT_HALO2_BUILTIN_LIMIT];
} game_variant_halo2_builtins;

/* K ui_game_variant_build_default (@retail 0x1489b5) */
void game_variant_halo2_build_default(
	struct game_variant_halo2 *variant,
	long file_type,
	void const *settings_tag)
{
	struct game_variant_settings_halo2 const *settings = (struct game_variant_settings_halo2 const *)settings_tag;

	game_variant_halo2_initialize_defaults(variant, game_variant_halo2_defaults_index(file_type));
	if (settings && file_type >= SAVED_GAME_TYPE_HALO2_FIRST_VARIANT && file_type <= SAVED_GAME_TYPE_HALO2_LAST_VARIANT)
	{
		struct game_engine_default_settings_halo2 const *defaults =
			&settings->engines[file_type - SAVED_GAME_TYPE_HALO2_FIRST_VARIANT];
		long i;

		for (i = 0; i < defaults->settings.count; i++)
		{
			struct game_variant_default_setting_halo2 const *setting =
				TAG_BLOCK_HALO2_GET(&defaults->settings, i, struct game_variant_default_setting_halo2 const);

			if (setting)
				game_variant_halo2_set_setting(setting->setting_index, variant, setting->value);
		}
	}
	game_variant_halo2_validate_or_reset(variant);
}

/* K game_variant_settings_add_presets (@retail 0x149f88) with
saved_game_add_builtin_variant (@retail 0x217080) */
void game_variant_halo2_add_presets(
	void const *settings_tag)
{
	struct game_variant_settings_halo2 const *settings = (struct game_variant_settings_halo2 const *)settings_tag;
	long index;

	game_variant_halo2_builtins.count = 0;
	if (!settings)
		return;
	for (index = 0; index < settings->presets.count; index++)
	{
		struct game_variant_preset_halo2 const *preset =
			TAG_BLOCK_HALO2_GET(&settings->presets, index, struct game_variant_preset_halo2 const);
		struct game_variant_halo2 variant;
		unsigned short name[LOCALIZED_TEXT_CAPACITY_HALO2];
		long setting, i;

		if (!preset || preset->defaults_index < _game_variant_defaults_halo2_slayer ||
			preset->defaults_index >= GAME_VARIANT_DEFAULTS_HALO2_COUNT)
			continue;
		game_variant_halo2_build_default(&variant, game_variant_halo2_file_type(preset->defaults_index), settings);
		/* the translated name, and a description index the menu can show */
		name[0] = 0;
		strings_halo2_copy(settings->preset_string_list_index, preset->name_string, name);
		for (i = 0; i < GAME_VARIANT_HALO2_NAME_LIMIT && name[i]; i++)
			variant.name[i] = name[i];
		variant.name[i] = 0;
		if (preset->text_index >= 0 && preset->text_index <= GAME_VARIANT_HALO2_LAST_PRESET_TEXT_INDEX)
			variant.preset_text_index = preset->text_index;
		for (setting = 0; setting < preset->settings.count; setting++)
		{
			struct game_variant_default_setting_halo2 const *value =
				TAG_BLOCK_HALO2_GET(&preset->settings, setting, struct game_variant_default_setting_halo2 const);

			if (value)
				game_variant_halo2_set_setting(value->setting_index, &variant, value->value);
		}
		if (game_variant_halo2_validate_or_reset(&variant) && game_variant_halo2_builtins.count < GAME_VARIANT_HALO2_BUILTIN_LIMIT)
			game_variant_halo2_builtins.variants[game_variant_halo2_builtins.count++] = variant;
	}
}

/* K saved_game_list_by_type (@retail 0x215900), the built-ins' part */
long game_variant_halo2_builtins_by_type(
	long file_type,
	long *indices,
	long capacity)
{
	long count = 0, i;

	for (i = 0; i < game_variant_halo2_builtins.count && count < capacity; i++)
	{
		if (game_variant_halo2_file_type_from_variant(&game_variant_halo2_builtins.variants[i]) == file_type)
			indices[count++] = i;
	}
	return count;
}

struct game_variant_halo2 const *game_variant_halo2_builtin_get(
	long index)
{
	return index >= 0 && index < game_variant_halo2_builtins.count ? &game_variant_halo2_builtins.variants[index] : NULL;
}

#endif
