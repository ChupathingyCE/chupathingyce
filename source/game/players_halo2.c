/*
PLAYERS_HALO2.C

Halo 2's players (players_halo2.h): the records made from the game's
options, the local player's control state and action, the player's unit,
team and colors, and the tick's spawns and actions.

What the Xbox does here that isn't yet: the simulation's entities and
its control packets (the network), the AI's players, the game engine's
notices (joins, team changes, respawn rules), the HUD and first person,
the interaction search (pickups come with the weapons), the gamepad (the
headless input stands in for K player_control_read_gamepad).

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/players/player_lifecycle.cpp, player_creation.cpp,
game_players_setup.cpp, player_control_view.cpp,
player_control_action_builder.cpp, player_interaction.cpp,
player_team_colors.cpp, K/src/game_rules/game_engine_player_colors.cpp,
K/src/saves/player_profile_storage.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/players_halo2.h"
#include "game/game_engine_items_halo2.h"
#include "game/game_engine_halo2.h"
#include "units/units_halo2.h"
#include "units/unit_animation_halo2.h"
#include "items/weapons_halo2.h"
#include "units/vehicles_halo2.h"
#include "units/bipeds_halo2.h"
#include "memory/data_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/weapon_definitions_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h" /* port: strings_halo2_copy (K localized_text_copy) */

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---------- constants */

/* (K's CHECK_SIZEs and CHECK_OFFSETs) */
typedef char player_halo2_size_check[sizeof(struct player_halo2) == PLAYER_HALO2_SIZE ? 1 : -1];
typedef char player_halo2_user_check[offsetof(struct player_halo2, user_index) == 0x28 ? 1 : -1];
typedef char player_halo2_unit_check[offsetof(struct player_halo2, unit_index) == 0x2C ? 1 : -1];
typedef char player_halo2_settings_check[offsetof(struct player_halo2, settings) == 0x44 ? 1 : -1];
typedef char player_halo2_appearance_check[offsetof(struct player_halo2, settings.appearance) == 0x84 ? 1 : -1];
typedef char player_halo2_team_check[offsetof(struct player_halo2, settings.team_index) == 0xC0 ? 1 : -1];
typedef char player_halo2_submitted_check[offsetof(struct player_halo2, submitted_settings) == 0xD4 ? 1 : -1];
typedef char player_halo2_respawn_check[offsetof(struct player_halo2, respawn_ticks) == 0x164 ? 1 : -1];
typedef char player_halo2_speed_check[offsetof(struct player_halo2, speed_scale) == 0x19C ? 1 : -1];
typedef char player_halo2_alive_check[offsetof(struct player_halo2, alive_ticks) == 0x1A8 ? 1 : -1];
typedef char player_halo2_shots_check[offsetof(struct player_halo2, shot_log) == 0x1D8 ? 1 : -1];
typedef char player_halo2_spawn_count_check[offsetof(struct player_halo2, spawn_count) == 0x218 ? 1 : -1];
typedef char players_halo2_globals_size_check[sizeof(struct players_halo2_globals) == PLAYERS_HALO2_GLOBALS_SIZE ? 1 : -1];
typedef char players_halo2_globals_delay_check[offsetof(struct players_halo2_globals, respawn_delay_ticks) == 0xA0 ? 1 : -1];
typedef char players_halo2_globals_reserved_check[offsetof(struct players_halo2_globals, reserved_unit_index) == 0xAC ? 1 : -1];
typedef char player_control_halo2_state_size_check[sizeof(struct player_control_halo2_state) == PLAYER_CONTROL_HALO2_STATE_SIZE ? 1 : -1];
typedef char player_control_halo2_state_facing_check[offsetof(struct player_control_halo2_state, facing_yaw) == 0x10 ? 1 : -1];
typedef char player_control_halo2_state_weapons_check[offsetof(struct player_control_halo2_state, weapon_set_identifier) == 0x28 ? 1 : -1];
typedef char player_control_halo2_state_zoom_check[offsetof(struct player_control_halo2_state, desired_zoom_level) == 0x2E ? 1 : -1];
typedef char player_control_halo2_state_carrier_check[offsetof(struct player_control_halo2_state, carrier_forward) == 0x34 ? 1 : -1];
typedef char player_control_halo2_state_aim_check[offsetof(struct player_control_halo2_state, aim_primary_score) == 0x44 ? 1 : -1];
typedef char player_control_halo2_state_targets_check[offsetof(struct player_control_halo2_state, interaction_type) == 0x6C ? 1 : -1];
typedef char player_control_halo2_state_hold_check[offsetof(struct player_control_halo2_state, yaw_hold_time) == 0x78 ? 1 : -1];
typedef char player_control_halo2_state_switch_check[offsetof(struct player_control_halo2_state, is_weapon_switch_held) == 0x8E ? 1 : -1];
typedef char player_control_halo2_globals_size_check[
	sizeof(struct player_control_halo2_globals) == PLAYER_CONTROL_HALO2_GLOBALS_SIZE ? 1 : -1];
typedef char player_action_halo2_size_check[sizeof(struct player_action_halo2) == PLAYER_ACTION_HALO2_SIZE ? 1 : -1];
typedef char player_action_halo2_flags_check[offsetof(struct player_action_halo2, flags) == 0x1C ? 1 : -1];
typedef char player_action_halo2_zoom_check[offsetof(struct player_action_halo2, desired_zoom_level) == 0x24 ? 1 : -1];
typedef char player_action_halo2_target_check[offsetof(struct player_action_halo2, target_type) == 0x28 ? 1 : -1];
typedef char player_action_halo2_aim_check[offsetof(struct player_action_halo2, target_object_index) == 0x34 ? 1 : -1];
typedef char player_action_halo2_sensor_check[offsetof(struct player_action_halo2, shows_on_motion_sensor) == 0x58 ? 1 : -1];
typedef char session_player_halo2_size_check[sizeof(struct session_player_halo2) == SESSION_PLAYER_HALO2_SIZE ? 1 : -1];
typedef char session_player_halo2_name_check[offsetof(struct session_player_halo2, name) == 0x1C ? 1 : -1];
typedef char session_player_halo2_team_check[offsetof(struct session_player_halo2, team_index) == 0x98 ? 1 : -1];
typedef char session_player_halo2_hopper_check[offsetof(struct session_player_halo2, hopper_index) == 0xA0 ? 1 : -1];

enum
{
	/* K players_allocate_state: the pool's alignment */
	PLAYERS_HALO2_ALIGNMENT_BITS = 0,
	/* K game_loop.h _simulation_distributed_client */
	PLAYERS_HALO2_SIMULATION_DISTRIBUTED_CLIENT = 4,
	/* K player_lifecycle.cpp */
	PLAYER_HALO2_MAXIMUM_HANDICAP = 3,
	_player_halo2_campaign_standard_hud = 0,
	_player_halo2_campaign_alternate_hud = 1,
	_player_halo2_multiplayer_standard_hud = 2,
	_player_halo2_multiplayer_alternate_hud = 3,
	PLAYER_HALO2_USE_FLAGS = 0xF,
	PLAYER_HALO2_SWITCH_FLAGS = 0xF0,
	/* K k_drop_unstowable_weapon_buttons (player_lifecycle.cpp): primary
	fire held (K _input_primary_fire_held_bit, 16) and the grenade (K
	_input_throw_grenade_bit, 26) */
	PLAYERS_HALO2_DROP_UNSTOWABLE_WEAPON_BUTTONS = (1 << 16) | (1 << 26),
	/* K k_use_player_colors_flag */
	PLAYER_HALO2_USE_PLAYER_COLORS_FLAG = 8,
	/* K k_variant_team_limit */
	PLAYERS_HALO2_TEAM_LIMIT = 8,
	/* K e_respawn_block_reason _respawn_clear */
	PLAYERS_HALO2_RESPAWN_CLEAR = 0,
	/* the headless input's lines */
	PLAYERS_HALO2_INPUT_LIMIT = 4096,
};

/* K k_latched_buttons: held, they count as one press */
#define PLAYER_HALO2_LATCHED_BUTTONS ((1UL << _player_halo2_input_light_bit) | (1UL << _player_halo2_input_equipment_bit) | \
	(1UL << _player_halo2_input_melee_bit) | (1UL << _player_halo2_input_fire_bit) | \
	(1UL << _player_halo2_input_main_switch_bit) | (1UL << _player_halo2_input_offhand_switch_bit) | \
	(1UL << _player_halo2_input_throw_grenade_bit) | (1UL << _player_halo2_input_reload_bit))

/* K player_control_view.cpp k_view_pitch_limit: 85.5 degrees */
#define PLAYER_CONTROL_HALO2_PITCH_LIMIT 1.4922565f
/* K k_seat_exit_delay_seconds (player_lifecycle.cpp) */
#define PLAYERS_HALO2_SEAT_EXIT_DELAY_SECONDS 1.0f

/* ---------- structures */

/* the options' players (K s_game_options from the machines) */
struct game_options_players_halo2
{
	unsigned char before[0x268];
	long machine_mask;
	unsigned char machines[PLAYERS_HALO2_LIMIT][6];
	unsigned char local_machine_valid;
	unsigned char local_machine[6];
	unsigned char unknown2d3;
	struct session_player_halo2 players[PLAYERS_HALO2_LIMIT];
	unsigned char unknown1114[4];
};
typedef char game_options_players_halo2_size_check[sizeof(struct game_options_players_halo2) == MAIN_HALO2_GAME_OPTIONS_SIZE ? 1 : -1];
typedef char game_options_players_halo2_local_check[offsetof(struct game_options_players_halo2, local_machine) == 0x2CD ? 1 : -1];
typedef char game_options_players_halo2_players_check[offsetof(struct game_options_players_halo2, players) == 0x2D4 ? 1 : -1];

/* one line of the headless input: held for its ticks */
struct players_halo2_input_line
{
	long ticks;
	real yaw, pitch, forward, left;
	unsigned long buttons;
	real fire;
	unsigned long flags;             /* the interaction flags (use held ...) */
	short aim_at;                    /* (a lab aid) "enemy", "other", "item", "hill" or "goal" for the yaw and pitch: 1 to 5 */
};

/* ---------- globals */

static struct
{
	struct players_halo2_input_line lines[PLAYERS_HALO2_INPUT_LIMIT];
	long line_count;
	long line_index;
	long line_tick;
	boolean open;
} players_halo2_input;

/* the machines of the game's current tick (K the simulation world's
machine list, which simulation_machine_is_ready reads); none given: the
local machine alone (the headless run without a network) */
static struct
{
	boolean valid;
	unsigned long mask;
	unsigned char machines[PLAYERS_HALO2_LIMIT][6];
} players_halo2_ready_machines;

/* ---------- private code */

static struct data_halo2_array *players_halo2_array(
	void)
{
	return main_halo2_storage.players;
}

struct players_halo2_globals *players_halo2_globals(
	void)
{
	return (struct players_halo2_globals *)main_halo2_storage.players_globals;
}

struct player_control_halo2_globals *player_control_halo2_globals(
	void)
{
	return (struct player_control_halo2_globals *)main_halo2_storage.player_control;
}

struct player_halo2 *player_halo2_get(
	long player_index)
{
	struct data_halo2_array *players = players_halo2_array();

	if (!players || !players->valid || player_index == NONE)
		return NULL;
	return (struct player_halo2 *)data_halo2_datum_get(players, player_index);
}

/* a slot's record (K datum_get_absolute with the salt's check), NULL if free */
struct player_halo2 *player_halo2_get_by_slot(
	long slot)
{
	struct data_halo2_array *players = players_halo2_array();

	if (!players || !players->valid || slot < 0 || slot >= players->high_water_index)
		return NULL;
	return (struct player_halo2 *)data_halo2_datum_get_absolute(players, slot);
}

long players_halo2_next_index(
	long player_index)
{
	struct data_halo2_array *players = players_halo2_array();

	return players && players->valid ? data_halo2_next_index(players, player_index) : NONE;
}

static struct main_halo2_current_game *players_halo2_game(
	void)
{
	return main_halo2_current_game();
}

/* K game_engine_is_team_variant (game_engine_shared_rules.h): a game
engine runs and the game's variant has teams. (Ours: the engine runs in a
multiplayer game whose options' variant has a game type) */
static boolean players_halo2_teams_enabled(
	void)
{
	struct main_halo2_current_game *game = players_halo2_game();
	struct game_variant_halo2 variant;

	if (!game || game->options.game_mode != _main_halo2_game_mode_multiplayer)
		return FALSE;
	memcpy(&variant, game->options.multiplayer_rules, sizeof(variant));
	return variant.engine_type != GAME_ENGINE_HALO2_TYPE_INACTIVE && game_variant_halo2_has_teams(&variant);
}

/* K player_color_from_index (player_profile_storage.cpp @retail 0x1a06a0) */
static void players_halo2_color_from_index(
	long index,
	real_rgb_color *color)
{
	struct globals_halo2 *globals = globals_halo2_get();
	real_rgb_color const *entry = globals && index >= 0 ?
		tag_block_halo2_element(&globals->player_colors, index, sizeof(real_rgb_color)) : NULL;

	if (entry)
	{
		*color = *entry;
	}
	else
	{
		color->red = color->green = color->blue = 1.0f;
	}
}

/* K team_get_color (player_team_colors.cpp @retail 0x7f720): the
multiplayer globals' team color, or pink */
void player_halo2_team_color(
	short team,
	real_rgb_color *color)
{
	struct globals_halo2 *globals = globals_halo2_get();
	unsigned char const *multiplayer;
	struct tag_block_halo2 const *universal_block;
	unsigned char const *universal;

	color->red = 1.0f;
	color->green = 0.0f;
	color->blue = 1.0f;
	if (!globals || globals->multiplayer_globals_tag_index == NONE)
		return;
	multiplayer = tag_get(0x6D756C67UL /* 'mulg' */, globals->multiplayer_globals_tag_index);
	if (!multiplayer)
		return;
	universal_block = (struct tag_block_halo2 const *)multiplayer;
	universal = tag_block_halo2_element(universal_block, 0, 0x20);
	if (universal)
	{
		struct tag_block_halo2 const *colors = (struct tag_block_halo2 const *)(universal + 0x10);
		real_rgb_color const *entry = tag_block_halo2_element(colors, team, sizeof(real_rgb_color));

		if (team >= 0 && entry)
			*color = *entry;
	}
}

/* K g_random_seeds->local_seed, made as K random_initialize (@retail
0x146240) makes it: the time, a random number and the tick count mixed;
(ours) made at its first use */
static unsigned long players_halo2_local_seed;
static boolean players_halo2_local_seed_made;

/* K player_name_choose_random (player_team_colors.cpp @retail 0x7f5b0): one
of the multiplayer globals' hundred player names, by a number from the
local seed; FALSE (the name untouched) without the list */
boolean player_halo2_name_choose_random(
	unsigned short *name,
	long capacity)
{
	enum { k_random_player_name_count = 100, k_random_result_shift = 16 };
	struct globals_halo2 *globals = globals_halo2_get();
	unsigned char const *multiplayer;
	unsigned char const *universal;
	unsigned short text[LOCALIZED_TEXT_CAPACITY_HALO2];
	long names_index;
	long name_index;
	long i;

	if (!globals || globals->multiplayer_globals_tag_index == NONE || capacity <= 0)
		return FALSE;
	multiplayer = tag_get(0x6D756C67UL /* 'mulg' */, globals->multiplayer_globals_tag_index);
	if (!multiplayer)
		return FALSE;
	universal = tag_block_halo2_element((struct tag_block_halo2 const *)multiplayer, 0, 0x20);
	if (!universal)
		return FALSE;
	/* K s_multiplayer_globals_element::player_names, its tag's index after the group */
	memcpy(&names_index, universal + 4, sizeof(int32_t));
	names_index = (long)(int32_t)names_index;
	if (names_index == NONE)
		return FALSE;
	if (!players_halo2_local_seed_made)
	{
		players_halo2_local_seed = ((unsigned long)rand() ^ (unsigned long)clock() ^ (unsigned long)time(NULL)) & 0xFFFFFFFFUL;
		players_halo2_local_seed_made = TRUE;
	}
	/* K: scale a sample from the local seed to a numbered name */
	players_halo2_local_seed = (1664525UL * players_halo2_local_seed + 1013904223UL) & 0xFFFFFFFFUL;
	name_index = (long)(short)(((players_halo2_local_seed >> k_random_result_shift) * k_random_player_name_count) >>
		k_random_result_shift);
	text[0] = 0;
	/* K string_get_number_handle (@retail 0x19fd00): 0 to 9, then 10 on */
	strings_halo2_copy(names_index, name_index < 10 ? 0x100030AL + name_index : 0x2000314L + (name_index - 10), text);
	for (i = 0; i < capacity - 1 && text[i]; i++)
		name[i] = text[i];
	name[i] = 0;
	return TRUE;
}

/* K player_control_local_state: a local user's control entry */
static struct player_control_halo2_state *player_control_halo2_state(
	long user_index)
{
	struct player_control_halo2_globals *globals = player_control_halo2_globals();

	if (!globals || user_index < 0 || user_index >= PLAYERS_HALO2_LOCAL_LIMIT)
		return NULL;
	return &globals->entries[user_index];
}

/* K player_control_set_unit (player_control_view.cpp @retail 0x1872d0) */
static void player_control_halo2_set_unit(
	long user_index,
	long unit_index)
{
	struct player_control_halo2_globals *globals = player_control_halo2_globals();
	struct player_control_halo2_state *entry = player_control_halo2_state(user_index);

	if (!entry || (globals->initialized && entry->unit_index == unit_index))
		return;
	memset(entry, 0, sizeof(*entry));
	entry->maximum_pitch = PLAYER_CONTROL_HALO2_PITCH_LIMIT;
	entry->minimum_pitch = -PLAYER_CONTROL_HALO2_PITCH_LIMIT;
	entry->unit_index = unit_index;
	entry->weapon_set_identifier = NONE;
	entry->main_hand_slot = NONE;
	entry->offhand_slot = NONE;
	entry->next_grenade_index = NONE;
	entry->desired_zoom_level = NONE;
	entry->aim_object_index = NONE;
	entry->aim_marker_index = NONE;
	entry->aim_player_index = NONE;
	entry->interaction_index = NONE;
	entry->melee_target_index = NONE;
	if (unit_index != NONE)
	{
		struct unit_halo2 const *unit = unit_halo2_get(unit_index);

		if (unit)
		{
			/* K player_control_entry_set_facing: the yaw and pitch of the
			unit's facing goal */
			entry->facing_yaw = (real)atan2(unit->facing_goal.j, unit->facing_goal.i);
			entry->facing_pitch = (real)atan2(unit->facing_goal.k,
				sqrt(unit->facing_goal.i * unit->facing_goal.i + unit->facing_goal.j * unit->facing_goal.j));
			entry->weapon_set_identifier = unit->weapon_selection_version;
			entry->main_hand_slot = unit->desired_primary_slot;
			entry->offhand_slot = unit->desired_secondary_slot;
			entry->next_grenade_index = unit->next_grenade_index;
			entry->desired_zoom_level = unit->desired_zoom_level;
		}
	}
}

/* K player_set_local_user (@retail 0x14f190) */
static void player_halo2_set_local_user(
	long player_index,
	long user_index)
{
	struct player_halo2 *player = player_halo2_get(player_index);
	struct players_halo2_globals *globals = players_halo2_globals();

	if (!player || player->user_index == user_index)
		return;
	if (user_index == NONE)
	{
		player_control_halo2_set_unit(player->user_index, NONE);
		globals->players_by_user[player->user_index] = NONE;
		globals->user_count--;
		player->user_index = NONE;
	}
	else
	{
		player_halo2_set_local_user(player_index, NONE);
		player->user_index = (short)user_index;
		globals->players_by_user[user_index] = player_index;
		globals->user_count++;
		player_control_halo2_set_unit(player->user_index, player->unit_index);
		/* (first person's unit and model come with first person) */
	}
}

/* K player_update_controller_binding (@retail 0x14f270) */
static void player_halo2_update_controller_binding(
	long player_index,
	long controller_index)
{
	struct player_halo2 *player = player_halo2_get(player_index);
	struct players_halo2_globals *globals = players_halo2_globals();

	if (!player || player->controller_index == controller_index)
		return;
	if (controller_index == NONE)
	{
		globals->controller_player_indices[player->controller_index] = NONE;
		globals->bound_gamepad_count--;
		player->controller_index = NONE;
	}
	else
	{
		player_halo2_update_controller_binding(player_index, NONE);
		player->controller_index = controller_index;
		globals->controller_player_indices[controller_index] = player_index;
		globals->bound_gamepad_count++;
	}
}

/* K player_configuration_verify (@retail 0x14bc80): the settings clamped.
(Campaign models from the starting locations come with the campaign) */
static void player_halo2_configuration_verify(
	struct player_halo2_settings *settings)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct main_halo2_current_game *game = players_halo2_game();
	long representations = globals ? globals->player_representations.count : 0;

	if (game && game->options.game_mode == _main_halo2_game_mode_campaign_level)
	{
		settings->team_index = 1;
		settings->appearance.model = 0;
	}
	if (settings->appearance.model != NONE)
	{
		if (settings->appearance.model > representations - 1)
			settings->appearance.model = (signed char)(representations - 1);
		if (settings->appearance.model < 0)
			settings->appearance.model = 0;
	}
	if (settings->rated_playlist_index == NONE || settings->rated_playlist_index < 0)
	{
		settings->rated_playlist_index = NONE;
		settings->rating_points = NONE;
		settings->hopper_skill_level = NONE;
		settings->adjusted_skill_level = NONE;
	}
	if (settings->handicap < 0)
		settings->handicap = 0;
	if (settings->handicap > PLAYER_HALO2_MAXIMUM_HANDICAP)
		settings->handicap = PLAYER_HALO2_MAXIMUM_HANDICAP;
	/* (a team the variant doesn't offer becomes NONE, with the variants) */
}

/* K player_apply_object_appearance (@retail 0x14bfc0): the unit's team,
emblem and colors from the player */
static void player_halo2_apply_object_appearance(
	long player_index,
	long object_index)
{
	struct player_halo2 *player = player_halo2_get(player_index);
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2 *object = object_halo2_get(object_index);
	real_rgb_color colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT];

	if (!player || !header || !object)
		return;
	if (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK)
		((struct unit_halo2 *)object)->team = player->settings.team_index;
	memcpy(&object->emblem_settings, (unsigned char const *)player + 0x89, sizeof(object->emblem_settings));
	if (player_halo2_get_colors(&player->settings.appearance, player->settings.team_index, colors))
	{
		long i;

		for (i = 0; i < PLAYER_HALO2_APPEARANCE_COLOR_COUNT; i++)
			object_halo2_change_color_store(object_index, i, &colors[i]);
	}
	else
	{
		object_halo2_choose_tint_colors(object_index, 0, NULL);
	}
}

/* K player_set_configuration (@retail 0x14be90) */
void player_halo2_set_configuration(
	long player_index,
	struct player_halo2_settings const *configuration)
{
	struct player_halo2 *player = player_halo2_get(player_index);
	struct player_halo2_settings verified = *configuration;
	signed char previous_team = player->settings.team_index;

	player->submitted_settings = *configuration;
	player_halo2_configuration_verify(&verified);
	game_engine_halo2_kill_player_changing_team(player_index, verified.team_index);
	player->settings = verified;
	/* the game engine's team notice (K's handicap notice,
	game_engine_on_player_handicap_changed, comes with the shields' rules) */
	if (previous_team != player->settings.team_index)
		game_engine_halo2_on_player_team_changed(player_index);
	if (player->unit_index != NONE)
		player_halo2_apply_object_appearance(player_index, player->unit_index);
}

/* K player_initialize_from_record (@retail 0x14c090) */
static void player_halo2_initialize_from_record(
	long player_index,
	boolean initial_spawn,
	struct session_player_halo2 const *record)
{
	struct player_halo2 *player = player_halo2_get(player_index);
	struct players_halo2_globals *globals = players_halo2_globals();
	long machine_index = NONE;
	long i;

	if (!record->has_left_game)
	{
		for (i = 0; i < PLAYERS_HALO2_LIMIT; i++)
		{
			if (((globals->machine_valid_mask >> i) & 1) && !memcmp(record->machine, globals->machine_addresses[i], 6))
			{
				machine_index = i;
				break;
			}
		}
	}
	player->flags = initial_spawn ? (1U << _player_halo2_initial_spawn_bit) : 0;
	player->leave_time = NONE;
	memcpy(player->key, record->id, sizeof(player->key));
	player->machine_index = (short)machine_index;
	memcpy(player->machine_address, record->machine, sizeof(player->machine_address));
	player->machine_user_index = record->machine_user_index;
	player->machine_controller_index = record->controller;
	player->outside_world_ticks = 0;
	player->sprint_rest_ticks = 0;
	player->sprint_ticks = 0;
	player->spawn_protection_ticks = 0;
	player->latched_ticks = 0;
	player->dead_ticks = 0;
	player->betrayal_prompt_start_time = 0;
	player->user_index = NONE;
	player->controller_index = NONE;
	player->unit_index = NONE;
	player->previous_unit_index = NONE;
	player->kept_unit_index = NONE;
	player->cluster_index = NONE;
	player->last_shot_target_index = NONE;
	player->latched_object_index = NONE;
	player->latched_marker_index = NONE;
	player->speed_scale = 1.0f;
	player->unused_after_join = NONE;
	player->name_target_index = NONE;
	player->betrayer_player_index = NONE;
	player->alive_ticks = NONE;
	for (i = 0; i < PLAYER_HALO2_SHOT_LOG_CAPACITY; i++)
		player->shot_log[i].identifier = NONE;
	/* the record's name through its rating are one settings block */
	player_halo2_set_configuration(player_index, (struct player_halo2_settings const *)record->name);
	if (player->machine_index != NONE && player->machine_index == globals->local_machine_index)
	{
		player_halo2_set_local_user(player_index, record->machine_user_index);
		player_halo2_update_controller_binding(player_index, record->controller);
	}
	if (record->has_left_game)
	{
		player->flags |= 1U << _player_halo2_has_left_bit;
		player->leave_time = main_halo2_game_time() ? main_halo2_game_time()->game_time : 0;
	}
}

/* K player_create (player_creation.cpp @retail 0x14bc00). (The
simulation, the AI and the game engine are told with their systems) */
static long player_halo2_create(
	long slot_index,
	struct session_player_halo2 const *record)
{
	long player_index = data_halo2_datum_new_at_index(players_halo2_array(), slot_index);

	if (player_index != NONE)
	{
		player_halo2_initialize_from_record(player_index, TRUE, record);
		player_halo2_get(player_index)->spawn_count = 0;
		if (!record->has_left_game)
			players_halo2_globals()->player_count++;
		/* K player_create: the game engine told (K game_engine_on_player_joined) */
		game_engine_halo2_on_player_joined(player_index);
	}
	return player_index;
}

/* K players_set_machines (@retail 0x14c630), without a session to leave:
the options' machines */
static void players_halo2_set_machines(
	unsigned long valid_mask,
	unsigned char const machines[PLAYERS_HALO2_LIMIT][6])
{
	struct players_halo2_globals *globals = players_halo2_globals();

	globals->machine_valid_mask = valid_mask;
	memcpy(globals->machine_addresses, machines, sizeof(globals->machine_addresses));
}

/* K players_set_local_machine (@retail 0x14c880): the last valid match is
this machine's index */
static void players_halo2_set_local_machine(
	unsigned char const *address)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	long machine_index = NONE;
	long i;

	if (address)
	{
		for (i = 0; i < PLAYERS_HALO2_LIMIT; i++)
		{
			if (((globals->machine_valid_mask >> i) & 1) && !memcmp(address, globals->machine_addresses[i], 6))
				machine_index = i;
		}
	}
	globals->local_machine_valid = address != NULL;
	globals->local_machine_index = machine_index;
	if (address)
		memcpy(globals->local_machine_address, address, 6);
	else
		memset(globals->local_machine_address, 0, 6);
}

void players_halo2_set_ready_machines(
	unsigned long machine_mask,
	unsigned char const machines[PLAYERS_HALO2_LIMIT][6])
{
	players_halo2_ready_machines.valid = TRUE;
	players_halo2_ready_machines.mask = machine_mask;
	memcpy(players_halo2_ready_machines.machines, machines, sizeof(players_halo2_ready_machines.machines));
}

/* K simulation_machine_is_ready (@retail 0x686e0), on the machine list above */
static boolean players_halo2_machine_is_ready(
	unsigned char const address[6])
{
	struct players_halo2_globals const *globals = players_halo2_globals();
	long i;

	if (!players_halo2_ready_machines.valid)
		return globals->local_machine_valid && !memcmp(address, globals->local_machine_address, 6);
	for (i = 0; i < PLAYERS_HALO2_LIMIT; i++)
	{
		if (((players_halo2_ready_machines.mask >> i) & 1) && !memcmp(address, players_halo2_ready_machines.machines[i], 6))
			return TRUE;
	}
	return FALSE;
}

/* K players_update_connections (@retail 0x14d2a0): a player is connected
while its machine is ready; a new connection tells the game type
(on_player_ready: the opening announcement). Distributed clients leave it
to the host */
static void players_halo2_update_connections(
	void)
{
	struct data_halo2_array *players = players_halo2_array();
	struct players_halo2_globals *globals = players_halo2_globals();
	long index;

	for (index = data_halo2_next_index(players, NONE); index != NONE; index = data_halo2_next_index(players, index))
	{
		struct player_halo2 *player = player_halo2_get(index);
		boolean connected;

		if ((player->flags >> _player_halo2_has_left_bit) & 1)
			continue;
		connected = players_halo2_machine_is_ready(player->machine_address);
		if (((player->flags >> _player_halo2_connected_bit) & 1) != (unsigned)connected && connected &&
			!game_engine_halo2_distributed_client())
		{
			player->flags |= 1U << _player_halo2_connected_bit;
			game_engine_halo2_on_player_ready(index);
		}
		if (connected)
			player->flags |= 1U << _player_halo2_connected_bit;
		else
			player->flags &= ~(1U << _player_halo2_connected_bit);
	}
}

/* K player_action_update_latches (@retail 0x14f6f0) */
static void player_halo2_action_update_latches(
	long player_index,
	struct player_action_halo2 *action)
{
	struct player_halo2 *player = player_halo2_get(player_index);
	unsigned long buttons = action->buttons;
	boolean use_down = (action->flags >> _player_halo2_interaction_use_down_bit) & 1;
	boolean switch_down = (action->flags >> _player_halo2_interaction_switch_down_bit) & 1;
	boolean use_was_down = (player->latched_flags >> _player_halo2_interaction_use_down_bit) & 1;
	boolean switch_was_down = (player->latched_flags >> _player_halo2_interaction_switch_down_bit) & 1;

	action->buttons = buttons & ~player->latched_buttons;
	player->latched_buttons = buttons & PLAYER_HALO2_LATCHED_BUTTONS;
#define PLAYERS_HALO2_SET_BIT(flags, bit, value) \
	((value) ? ((flags) |= (unsigned short)(1U << (bit))) : ((flags) &= (unsigned short)~(1U << (bit))))
	PLAYERS_HALO2_SET_BIT(action->flags, _player_halo2_interaction_use_pressed_bit, use_down && !use_was_down);
	PLAYERS_HALO2_SET_BIT(action->flags, _player_halo2_interaction_use_released_bit, !use_down && use_was_down);
	PLAYERS_HALO2_SET_BIT(player->latched_flags, _player_halo2_interaction_use_down_bit, use_down);
	PLAYERS_HALO2_SET_BIT(action->flags, _player_halo2_interaction_switch_pressed_bit, switch_down && !switch_was_down);
	PLAYERS_HALO2_SET_BIT(action->flags, _player_halo2_interaction_switch_released_bit, !switch_down && switch_was_down);
	PLAYERS_HALO2_SET_BIT(player->latched_flags, _player_halo2_interaction_switch_down_bit, switch_down);
	if ((player->flags >> _player_halo2_use_consumed_bit) & 1)
	{
		action->flags &= ~PLAYER_HALO2_USE_FLAGS;
		PLAYERS_HALO2_SET_BIT(player->flags, _player_halo2_use_consumed_bit, use_down);
	}
	if ((player->flags >> _player_halo2_switch_consumed_bit) & 1)
	{
		action->flags &= ~PLAYER_HALO2_SWITCH_FLAGS;
		PLAYERS_HALO2_SET_BIT(player->flags, _player_halo2_switch_consumed_bit, switch_down);
	}
#undef PLAYERS_HALO2_SET_BIT
}

/* K player_apply_unit_controls (player_interaction.cpp @retail 0x1505f0):
the action's aim as a direction, the movement in the aim's level frame.
(K player_align_facing_to_movement turns a walking biped's body to its
travel with K unit_snap_facing_to_axis; here the body faces the aim's
level part and the movement stays as given, clamped to one: the same
travel) */
static void player_halo2_apply_unit_controls(
	long player_index,
	long unit_index,
	struct player_action_halo2 const *input)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_halo2_control_input control;
	real cos_pitch = (real)cos(input->facing_pitch);
	real_vector3d facing;
	real_vector3d heading;
	real i = input->throttle_i, j = input->throttle_j, square;

	(void)player_index;
	if (!unit)
		return;
	facing.i = (real)(cos(input->facing_yaw) * cos_pitch);
	facing.j = (real)(sin(input->facing_yaw) * cos_pitch);
	facing.k = (real)sin(input->facing_pitch);
	heading.i = (real)cos(input->facing_yaw);
	heading.j = (real)sin(input->facing_yaw);
	heading.k = 0.0f;
	square = i * i + j * j;
	if (square > 1.0f)
	{
		real inverse = 1.0f / (real)sqrt(square);

		i *= inverse;
		j *= inverse;
	}
	unit_halo2_control_state_set_defaults(&control);
	control.buttons = input->buttons;
	control.target_direction = facing;
	control.head_direction = facing;
	control.desired_heading = heading;
	control.throttle.i = i;
	control.throttle.j = j;
	control.throttle.k = 0.0f;
	memcpy(&control.main_fire_pull, &input->main_weapon_pressure, sizeof(control.main_fire_pull));
	memcpy(&control.offhand_fire_pull, &input->offhand_weapon_pressure, sizeof(control.offhand_fire_pull));
	control.weapon_set_identifier = input->weapon_set_identifier;
	control.main_hand_slot = input->weapon_index;
	control.offhand_slot = input->secondary_weapon_index;
	control.grenade_index = input->next_grenade_index;
	control.magnification_step = input->desired_zoom_level;
	memcpy(&control.aim_target, &input->target_object_index, sizeof(control.aim_target));
	if (input->shows_on_motion_sensor)
		unit->state_flags |= 1UL << _unit_halo2_shows_on_motion_sensor_bit;
	else
		unit->state_flags &= ~(1UL << _unit_halo2_shows_on_motion_sensor_bit);
	unit_halo2_apply_control_state(unit_index, &control);
}

/* K players_update_dead_flags (player_lifecycle.cpp), the flags the
revert countdown reads */
static void players_halo2_update_dead_flags(
	void)
{
	struct data_halo2_array *players = players_halo2_array();
	struct players_halo2_globals *globals = players_halo2_globals();
	boolean all_dead = TRUE, any_dead = FALSE;
	long index;

	for (index = data_halo2_next_index(players, NONE); index != NONE; index = data_halo2_next_index(players, index))
	{
		struct player_halo2 const *player = player_halo2_get(index);

		if ((player->flags >> _player_halo2_has_left_bit) & 1)
			continue;
		if (player->unit_index == NONE)
			any_dead = TRUE;
		else
			all_dead = FALSE;
	}
	globals->every_player_is_dead = all_dead && players->actual_count > 0;
	globals->any_player_dead = any_dead;
}

static unsigned long players_halo2_hash_bytes(
	unsigned long hash,
	void const *bytes,
	long size)
{
	unsigned char const *p = bytes;
	long i;

	for (i = 0; i < size; i++)
		hash = (hash ^ p[i]) * 16777619UL & 0xFFFFFFFFUL;
	return hash;
}

/* ---------- private code: the headless input */

static boolean players_halo2_input_parse_line(
	char const *text,
	struct players_halo2_input_line *line)
{
	char *end;
	char const *p = text;

	while (*p && isspace((unsigned char)*p))
		p++;
	if (!*p || *p == '#')
		return FALSE;
	memset(line, 0, sizeof(*line));
	line->ticks = strtol(p, &end, 10);
	if (end == p || line->ticks <= 0)
		return FALSE;
	p = end;
	while (*p && isspace((unsigned char)*p))
		p++;
	if (!strncmp(p, "enemy", 5) || !strncmp(p, "other", 5))
	{
		line->aim_at = *p == 'e' ? 1 : 2;
		p += 5;
	}
	else if (!strncmp(p, "item", 4) || !strncmp(p, "hill", 4) || !strncmp(p, "goal", 4))
	{
		line->aim_at = *p == 'i' ? 3 : *p == 'h' ? 4 : 5;
		p += 4;
	}
	else
	{
		line->yaw = (real)strtod(p, &end); p = end;
		line->pitch = (real)strtod(p, &end); p = end;
	}
	line->forward = (real)strtod(p, &end); p = end;
	line->left = (real)strtod(p, &end); p = end;
	line->buttons = strtoul(p, &end, 0); p = end;
	line->fire = (real)strtod(p, &end); p = end;
	line->flags = strtoul(p, &end, 0);
	return TRUE;
}

/* K k_item_touch_distance (player_interaction.cpp) */
#define PLAYER_HALO2_ITEM_TOUCH_DISTANCE 0.3f

/* an object's bounding sphere (ours until K object_refresh_nodes_and_bounds:
the definition's offset turned by the object's axes, its cull radius
scaled) */
void player_halo2_object_bounds(
	long object_index,
	real_point3d *center,
	real *radius)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
	real_vector3d left;

	object_halo2_world_position(object_index, center);
	*radius = 0.0f;
	if (!definition)
		return;
	left.i = object->up.j * object->forward.k - object->up.k * object->forward.j;
	left.j = object->up.k * object->forward.i - object->up.i * object->forward.k;
	left.k = object->up.i * object->forward.j - object->up.j * object->forward.i;
	center->x += (object->forward.i * definition->bounding_offset.x + left.i * definition->bounding_offset.y +
		object->up.i * definition->bounding_offset.z) * object->scale;
	center->y += (object->forward.j * definition->bounding_offset.x + left.j * definition->bounding_offset.y +
		object->up.j * definition->bounding_offset.z) * object->scale;
	center->z += (object->forward.k * definition->bounding_offset.x + left.k * definition->bounding_offset.y +
		object->up.k * definition->bounding_offset.z) * object->scale;
	*radius = definition->cull_radius * object->scale;
}

void player_halo2_object_bounds_center(
	long object_index,
	real_point3d *center)
{
	real radius;

	player_halo2_object_bounds(object_index, center, &radius);
}

/* is the loose object within the player's unit's reach (its bounds plus the
touch distance: K player_touch_item's test) */
static boolean player_halo2_within_reach(
	long unit_index,
	long object_index)
{
	real_point3d unit_center, center;
	real unit_radius, radius, dx, dy, dz, reach;

	player_halo2_object_bounds(unit_index, &unit_center, &unit_radius);
	player_halo2_object_bounds(object_index, &center, &radius);
	dx = center.x - unit_center.x;
	dy = center.y - unit_center.y;
	dz = center.z - unit_center.z;
	reach = unit_radius + PLAYER_HALO2_ITEM_TOUCH_DISTANCE;
	return dy * dy + dx * dx + dz * dz < reach * reach;
}

/* a loose weapon in reach that the player's unit could take, the nearest
first (ours until K player_find_interaction_target @retail 0x151110 and
its weapon candidates, player_interaction_consider_weapon @retail 0x151780,
which score the aim too) */
static long player_halo2_interaction_weapon(
	long player_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	long index, best = NONE;
	real best_distance = 0.0f;

	if (!player || player->unit_index == NONE || !objects_halo2_globals.headers)
		return NONE;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct weapon_halo2 const *weapon = weapon_halo2_get(index);
		boolean options[UNIT_HALO2_PICKUP_OPTION_COUNT];
		real_point3d a, b;
		real distance;

		if (!weapon || weapon->item.object.parent_index != NONE || weapon->item.item.unit_index != NONE ||
			(object_halo2_header_get(index)->flags & OBJECT_HALO2_HEADER_PENDING_DELETION) ||
			!player_halo2_within_reach(player->unit_index, index) ||
			!unit_halo2_get_weapon_pickup_options(player->unit_index, index, options))
		{
			continue;
		}
		object_halo2_world_position(index, &a);
		object_halo2_world_position(player->unit_index, &b);
		distance = (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z);
		if (best == NONE || distance < best_distance)
		{
			best = index;
			best_distance = distance;
		}
	}
	return best;
}

/* K player_interaction_pick_up_weapon (player_interaction.cpp @retail
0x151940): a loose weapon added to or replacing the hand's, as the unit's
pickup request does it (K unit_pickup_request's end, unit_give_weapon) */
static boolean player_halo2_pick_up_weapon(
	long player_index,
	boolean primary,
	long weapon_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct weapon_halo2 const *weapon = weapon_halo2_get(weapon_index);
	boolean options[UNIT_HALO2_PICKUP_OPTION_COUNT];
	short mode;

	if (!player || !weapon || weapon->item.item.unit_index != NONE ||
		!unit_halo2_get_weapon_pickup_options(player->unit_index, weapon_index, options))
		return FALSE;
	if (primary)
	{
		if (options[_unit_halo2_pickup_add_primary])
			mode = _unit_halo2_give_weapon_primary;
		else if (options[_unit_halo2_pickup_replace_primary])
			mode = _unit_halo2_give_weapon_replace_primary;
		else
			return FALSE;
	}
	else
	{
		if (options[_unit_halo2_pickup_add_offhand])
			mode = _unit_halo2_give_weapon_offhand;
		else if (options[_unit_halo2_pickup_replace_offhand])
			mode = _unit_halo2_give_weapon_replace_offhand;
		else
			return FALSE;
	}
	return unit_halo2_give_weapon(player->unit_index, weapon_index, mode);
}

/* K player_can_auto_pick_up_weapon (player_interaction.cpp @retail
0x150dd0): a unit with no weapon; outside multiplayer one with a free slot
too. (The campaign's free slot and dual wield test come with campaign) */
static boolean player_halo2_can_auto_pick_up_weapon(
	long player_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);

	return unit_halo2_find_next_weapon_slot(player->unit_index, NONE, 0) == NONE;
}

/* K player_touch_item (player_interaction.cpp @retail 0x150e30), the parts
that exist: an item in reach (not attached, not one the unit just
dropped); the automatic pickup of a weapon as the primary when the unit
carries none. (Taking ammunition from a weapon, grenades, power-ups, the
HUD's messages and the game engine's cleanup timer come with their
systems) */
static void player_halo2_touch_item(
	long player_index,
	long object_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct item_halo2 const *item = item_halo2_get(object_index);
	boolean options[UNIT_HALO2_PICKUP_OPTION_COUNT];

	if (!player || player->unit_index == NONE || !item)
		return;
	if (item->object.parent_index != NONE || item->item.ignore_object_index == player->unit_index)
		return;
	if (!player_halo2_within_reach(player->unit_index, object_index))
		return;
	if (weapon_halo2_get(object_index) && unit_halo2_get_weapon_pickup_options(player->unit_index, object_index, options) &&
		options[_unit_halo2_pickup_add_primary] && player_halo2_can_auto_pick_up_weapon(player_index))
	{
		unit_halo2_give_weapon(player->unit_index, object_index, _unit_halo2_give_weapon_primary);
	}
	/* K: even without a pickup, the game type hears of a touched objective,
	and an ordinary weapon's cleanup timer starts again */
	game_engine_halo2_on_player_at_weapon(object_index, player_index);
}

/* K player_touch_nearby_items (player_interaction.cpp @retail 0x1508e0):
the items in reach of a unit without a parent. (The search by radius
through the partitions comes with them: every loose item is tried) */
static void player_halo2_touch_nearby_items(
	long player_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	long index;

	if (!player || player->unit_index == NONE || object_halo2_get(player->unit_index)->parent_index != NONE ||
		!objects_halo2_globals.headers)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2_header const *header = object_halo2_header_get(index);

		if ((OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_ITEM_MASK) && !(header->flags & OBJECT_HALO2_HEADER_PENDING_DELETION))
			player_halo2_touch_item(player_index, index);
	}
}

/* ---------- public code */

/* K players_reset_on_map_load (@retail 0x14b580) */
void players_halo2_map_begin(
	void)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	struct data_halo2_array *players = players_halo2_array();

	if (!globals || !players)
		return;
	memset(globals, 0, sizeof(*globals));
	memset(globals->players_by_user, 0xFF, sizeof(globals->players_by_user));
	memset(globals->controller_player_indices, 0xFF, sizeof(globals->controller_player_indices));
	globals->bsp_switch_trigger_index = NONE;
	globals->reserved_unit_index = NONE;
	globals->respawn_block_reason = PLAYERS_HALO2_RESPAWN_CLEAR;
	data_halo2_make_valid(players);
	data_halo2_delete_all(players);
	/* (K ai_players_reset: the AI's players come with the AI) */
	globals->local_machine_index = NONE;
}

/* K players_deactivate_on_map_unload (@retail 0x14b600) */
void players_halo2_map_end(
	void)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	struct data_halo2_array *players = players_halo2_array();

	players_halo2_ready_machines.valid = FALSE;
	if (!globals || !players)
		return;
	players->valid = FALSE;
	globals->player_count = 0;
	globals->user_count = 0;
	globals->bound_gamepad_count = 0;
	memset(globals->players_by_user, 0xFF, sizeof(globals->players_by_user));
	memset(globals->controller_player_indices, 0xFF, sizeof(globals->controller_player_indices));
}

/* K player_control_reset_users (player_control_view.cpp @retail 0x185b00) */
void player_control_halo2_reset_users(
	void)
{
	struct player_control_halo2_globals *globals = player_control_halo2_globals();
	long i;

	if (!globals)
		return;
	globals->suppression_mask = 0;
	globals->action_mask = 0;
	globals->input_lock_mask = 0;
	globals->look_restrictions = 0;
	for (i = 0; i < PLAYERS_HALO2_LOCAL_LIMIT; i++)
		player_control_halo2_set_unit(i, NONE);
	globals->initialized = TRUE;
}

/* (ours) the options the Xbox's lobby would give one local player: this
machine (address 0) in slot 0, user 0, controller 0 */
void players_halo2_options_add_local_player(
	struct main_halo2_game_options *options,
	short team_index,
	signed char const colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT])
{
	struct game_options_players_halo2 *view = (struct game_options_players_halo2 *)options;
	struct session_player_halo2 *player = &view->players[0];
	static char const name[] = "Player";
	long i;

	view->machine_mask |= 1;
	memset(view->machines[0], 0, sizeof(view->machines[0]));
	view->local_machine_valid = TRUE;
	memset(view->local_machine, 0, sizeof(view->local_machine));
	memset(player, 0, sizeof(*player));
	player->active = TRUE;
	player->machine_user_index = 0;
	player->controller = 0;
	for (i = 0; name[i] && i < PLAYER_HALO2_NAME_CAPACITY - 1; i++)
		player->name[i] = (unsigned short)name[i];
	for (i = 0; i < PLAYER_HALO2_APPEARANCE_COLOR_COUNT; i++)
		player->appearance.colors[i] = colors[i];
	player->appearance.model = _player_halo2_campaign_standard_hud;
	player->team_index = team_index == NONE ? PLAYER_HALO2_NO_TEAM : (unsigned char)team_index;
	player->hopper_index = NONE;
	player->adjusted_level = NONE;
	player->hopper_level = NONE;
	player->hopper_rating = NONE;
	/* displayed and highest levels NONE (the settings' +0x7E, +0x7F) */
	player->other_properties[1] = 0xFF;
	player->other_properties[2] = 0xFF;
}

void players_halo2_options_set_players(
	struct main_halo2_game_options *options,
	unsigned long machine_mask,
	unsigned char const machines[PLAYERS_HALO2_LIMIT][6],
	unsigned char const local_machine[6],
	struct session_player_halo2 const players[PLAYERS_HALO2_LIMIT])
{
	struct game_options_players_halo2 *view = (struct game_options_players_halo2 *)options;

	view->machine_mask = (long)machine_mask;
	memcpy(view->machines, machines, sizeof(view->machines));
	view->local_machine_valid = TRUE;
	memcpy(view->local_machine, local_machine, sizeof(view->local_machine));
	memcpy(view->players, players, sizeof(view->players));
}

/* K game_add_players_from_options (game_players_setup.cpp @retail 0x137e40) */
void players_halo2_add_from_options(
	void)
{
	struct main_halo2_current_game *game = players_halo2_game();
	struct game_options_players_halo2 const *options;
	long slot;

	if (!game || !players_halo2_globals() || !players_halo2_array())
		return;
	options = (struct game_options_players_halo2 const *)&game->options;
	players_halo2_set_machines((unsigned long)options->machine_mask, options->machines);
	players_halo2_set_local_machine(options->local_machine_valid ? options->local_machine : NULL);
	for (slot = 0; slot < PLAYERS_HALO2_LIMIT; slot++)
	{
		if (options->players[slot].active)
			player_halo2_create(slot, &options->players[slot]);
	}
}

/* K game_engine_get_player_colors (game_engine_player_colors.cpp @retail
0x15f330) and K player_get_appearance_colors (@retail 0x7f790) */
boolean player_halo2_get_colors(
	struct player_halo2_appearance const *appearance,
	short team_index,
	real_rgb_color colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT])
{
	struct main_halo2_current_game *game = players_halo2_game();
	short color_team = NONE;
	boolean use_default = team_index == NONE;
	boolean apply = FALSE;
	long i;

	if ((game && game->options.game_mode == _main_halo2_game_mode_multiplayer) ||
		(appearance->emblem_flags & PLAYER_HALO2_USE_PLAYER_COLORS_FLAG))
	{
		if (players_halo2_teams_enabled() && team_index >= 0 && team_index < PLAYERS_HALO2_TEAM_LIMIT)
			color_team = team_index;
		apply = TRUE;
	}
	for (i = 0; i < PLAYER_HALO2_APPEARANCE_COLOR_COUNT; i++)
		players_halo2_color_from_index(appearance->colors[i], &colors[i]);
	if (use_default)
	{
		colors[0].red = colors[0].green = colors[0].blue = 1.0f;
		colors[1] = colors[0];
	}
	else if (color_team != NONE)
	{
		player_halo2_team_color(color_team, &colors[0]);
		players_halo2_color_from_index(appearance->colors[0], &colors[1]);
	}
	return apply;
}

/* K player_set_unit (@retail 0x14cad0). (The simulation's notes, first
person, the HUD and the engine's shield come with their systems) */
void player_halo2_set_unit(
	long player_index,
	long unit_index)
{
	struct player_halo2 *player = player_halo2_get(player_index);
	struct unit_halo2 *unit;

	if (!player || player->unit_index == unit_index)
		return;
	if (player->unit_index != NONE)
	{
		unit = unit_halo2_get(player->unit_index);
		if (player->user_index != NONE)
			player_control_halo2_set_unit(player->user_index, NONE);
		if (unit)
		{
			unit->controlling_player = NONE;
			unit->previous_player_index = player_index;
			unit_halo2_set_active(player->unit_index, FALSE);
		}
		player->unit_index = NONE;
	}
	player->latched_buttons = 0;
	player->latched_flags = 0;
	player->sprint_ticks = 0;
	player->sprint_rest_ticks = 0;
	if (unit_index != NONE && (unit = unit_halo2_get(unit_index)) != NULL)
	{
		unit->controlling_player = player_index;
		unit->previous_player_index = NONE;
		unit_halo2_set_active(unit_index, TRUE);
		player->unit_index = unit_index;
		player->previous_unit_index = NONE;
		if (player->user_index != NONE)
			player_control_halo2_set_unit(player->user_index, unit_index);
	}
	players_halo2_update_dead_flags();
}

/* K player_spawn_unit (@retail 0x14f2e0), for a multiplayer game or a new
campaign unit: the player's model at the start the score picks, the
player's team, emblem and colors; the game type's starting equipment.
(Campaign's kept units and starting profiles, the reserved unit, the
simulation and the camera's resets come with their systems) */
boolean player_halo2_spawn_unit(
	long player_index)
{
	struct player_halo2 *player = player_halo2_get(player_index);
	struct main_halo2_current_game *game = players_halo2_game();
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct scenario_starting_location_halo2 const *location;
	struct object_halo2_placement creation;
	real_rgb_color colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT];
	long tag_index = NONE, model_variant = NONE, unit_index;
	short location_index;

	if (!player || !game || !scenario)
		return FALSE;
	game_engine_items_halo2_player_representation(player->settings.appearance.model, &tag_index, &model_variant);
	location_index = game_engine_items_halo2_choose_spawn_location(player_index, tag_index);
	if (location_index == NONE || tag_index == NONE)
		return FALSE;
	location = TAG_BLOCK_HALO2_GET(&scenario->starting_locations, location_index, struct scenario_starting_location_halo2);
	object_halo2_placement_set_defaults(&creation, tag_index);
	creation.model_variant_override = model_variant;
	creation.position = location->position;
	creation.forward.i = (real)cos(location->yaw);
	creation.forward.j = (real)sin(location->yaw);
	creation.forward.k = 0.0f;
	creation.up.i = 0.0f;
	creation.up.j = 0.0f;
	creation.up.k = 1.0f;
	creation.owner_player_index = player_index;
	creation.owner_team = player->settings.team_index;
	memcpy(&creation.emblem_settings, (unsigned char const *)player + 0x89, sizeof(creation.emblem_settings));
	if (player_halo2_get_colors(&player->settings.appearance, player->settings.team_index, colors))
	{
		creation.tint_mask |= 0xF;
		memcpy(creation.tint_colors, colors, sizeof(colors));
	}
	unit_index = object_halo2_new(&creation);
	if (unit_index == NONE)
		return FALSE;
	player_halo2_set_unit(player_index, unit_index);
	if (game->options.game_mode == _main_halo2_game_mode_multiplayer)
		game_engine_items_halo2_give_starting_equipment(unit_index);
	game_engine_items_halo2_player_spawned(player_index, location_index, unit_index);
	game_engine_halo2_note_spawn(player_index, location_index);
	memset(player->effect_timers, 0, sizeof(player->effect_timers));
	player->sprint_ticks = 0;
	player->sprint_rest_ticks = 0;
	player->spawn_protection_ticks = main_halo2_game_time() ? main_halo2_game_time()->ticks_per_second : 0;
	/* K player_spawn_unit: the game type's shield limit (K game_engine_get_maximum_shield) */
	if (game_engine_halo2_is_active())
		object_halo2_get(unit_index)->shield_vitality = game_engine_halo2_get_maximum_shield(player_index);
	players_halo2_update_dead_flags();
	player->flags &= ~(1U << _player_halo2_initial_spawn_bit);
	return TRUE;
}

/* K player_action_initialize (@retail 0x14d040) */
void player_action_halo2_initialize(
	struct player_action_halo2 *action)
{
	memset(action, 0, sizeof(*action));
	action->weapon_set_identifier = NONE;
	action->weapon_index = NONE;
	action->secondary_weapon_index = NONE;
	action->next_grenade_index = NONE;
	action->desired_zoom_level = NONE;
	action->target_object_index = NONE;
	action->target_marker_index = NONE;
	action->aimed_player_index = NONE;
	action->target_index = NONE;
	action->melee_target_index = NONE;
}

/* K player_control_build_action (player_control_action_builder.cpp
@retail 0x186ab0), the parts that exist: the unit's new weapon choice
taken and the grenade type kept to one the unit has, then the action from
the control state. (The gamepad's sample, the weapon and grenade cycling, zoom, recentering, the lowered weapon and the
interaction search come with their systems; the headless input wrote the
state) */
void player_control_halo2_build_action(
	long player_index,
	struct player_action_halo2 *action)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct player_control_halo2_state *state = player ? player_control_halo2_state(player->user_index) : NULL;

	player_action_halo2_initialize(action);
	if (!state)
		return;
	if (state->unit_index != NONE)
	{
		struct unit_halo2 const *unit = unit_halo2_get(state->unit_index);

		if (unit && state->weapon_set_identifier != unit->weapon_selection_version)
		{
			state->weapon_set_identifier = unit->weapon_selection_version;
			state->main_hand_slot = unit->desired_primary_slot;
			state->offhand_slot = unit->desired_secondary_slot;
		}
		/* the unit's grenade choice when ours ran out, then the first type
		with grenades from it (the press that cycles comes with the
		gamepad's sample) */
		if (unit && !unit_halo2_grenades_left_of_type(state->unit_index, state->next_grenade_index))
			state->next_grenade_index = unit->next_grenade_index;
		if (unit && (state->next_grenade_index == NONE ||
			!unit_halo2_grenades_left_of_type(state->unit_index, state->next_grenade_index)))
		{
			short start = state->next_grenade_index == NONE ? 0 : state->next_grenade_index;
			short type = start, available_type = NONE;

			do
			{
				if (unit->grenade_counts[type] > 0)
				{
					available_type = type;
					if (type != start)
						break;
				}
				type = type == UNIT_HALO2_GRENADE_TYPE_COUNT - 1 ? 0 : (short)(type + 1);
			} while (type != start);
			state->next_grenade_index = available_type;
		}
	}
	action->facing_yaw = state->facing_yaw;
	action->facing_pitch = state->facing_pitch;
	action->flags = (unsigned short)state->interaction_flags;
	action->buttons = state->action_buttons;
	action->weapon_set_identifier = state->weapon_set_identifier;
	action->weapon_index = state->main_hand_slot;
	action->secondary_weapon_index = state->offhand_slot;
	action->next_grenade_index = state->next_grenade_index;
	action->desired_zoom_level = state->desired_zoom_level;
	action->throttle_i = state->movement_i;
	action->throttle_j = state->movement_j;
	action->main_weapon_pressure = state->main_fire_pressure;
	action->offhand_weapon_pressure = state->offhand_fire_pressure;
	action->target_type = state->interaction_type;
	action->target_index = state->interaction_index;
	action->melee_target_index = state->melee_target_index;
	memcpy(&action->target_object_index, &state->aim_object_index, sizeof(long) * 3);
	action->target_point = state->aim_point;
	action->targeting_flags = state->aim_flags;
	action->primary_score = state->aim_primary_score;
	action->secondary_score = state->aim_secondary_score;
}

/* K player_drop_hand_weapon (player_interaction.cpp @retail 0x151b80): the
hand's weapon dropped, if the player has a unit and the hand a weapon
(K's drop request: unit_halo2_drop_hand_weapon until the unit's actions;
a distributed client's request to the host comes with the simulation) */
static boolean player_halo2_drop_hand_weapon(
	long player_index,
	boolean primary)
{
	struct player_halo2 const *player = player_halo2_get(player_index);

	if (!player || player->unit_index == NONE)
		return FALSE;
	return unit_halo2_drop_hand_weapon(player->unit_index, primary ? _unit_halo2_hand_primary : _unit_halo2_hand_offhand);
}

/* K players_update_spawns_and_actions (@retail 0x14d3a0): the
connections, the spawns (a multiplayer player with no unit spawns on its
first try; the respawn countdown comes with the game engine's rules), each
player's last cluster, then the actions: latched, and the movement, aim,
triggers and weapons handed to the unit. (The single requests, melee,
vehicles, sprint and hints come with their systems) */
void players_halo2_update_spawns_and_actions(
	unsigned long player_mask,
	struct player_action_halo2 const *actions)
{
	struct data_halo2_array *players = players_halo2_array();
	struct players_halo2_globals *globals = players_halo2_globals();
	struct main_halo2_current_game *game = players_halo2_game();
	long pending[PLAYERS_HALO2_LIMIT], pending_count = 0;
	long index;

	if (!players || !players->valid || !globals || !game)
		return;
	players_halo2_update_connections();
	/* multiplayer spawns queued (the game engine's respawn countdown, K
	game_engine_update_player_respawn), campaign starts tried */
	for (index = data_halo2_next_index(players, NONE); index != NONE; index = data_halo2_next_index(players, index))
	{
		struct player_halo2 *player = player_halo2_get(index);

		if (((player->flags >> _player_halo2_has_left_bit) & 1) || !((player->flags >> _player_halo2_connected_bit) & 1) ||
			player->unit_index != NONE)
		{
			continue;
		}
		if (game->options.game_mode == _main_halo2_game_mode_multiplayer)
		{
			/* (K player_predict_spawn_resources, when it waits, comes with the resources) */
			if (game->options.simulation_mode != PLAYERS_HALO2_SIMULATION_DISTRIBUTED_CLIENT &&
				game_engine_halo2_update_player_respawn(index) && pending_count < PLAYERS_HALO2_LIMIT)
			{
				pending[pending_count++] = index;
			}
		}
		else if (game->options.game_mode == _main_halo2_game_mode_campaign_level &&
			((player->flags >> _player_halo2_initial_spawn_bit) & 1))
		{
			player_halo2_spawn_unit(index);
		}
	}
	/* the queued players spawned in a random order (the shared seed); each
	spawn can change who may come back next */
	while (pending_count > 0)
	{
		long selected = 0;

		if (pending_count > 1)
			selected = (long)(main_halo2_random(main_halo2_deterministic_seed()) % (unsigned int)pending_count);
		index = pending[selected];
		if (game_engine_halo2_update_player_respawn(index))
		{
			player_halo2_spawn_unit(index);
			game_engine_halo2_update_respawn_holds();
		}
		else
		{
			struct player_halo2 *player = player_halo2_get(index);
			struct main_halo2_game_time const *time = main_halo2_game_time();
			struct game_variant_halo2 const *variant = (struct game_variant_halo2 const *)game->options.multiplayer_rules;

			if (((player->flags >> _player_halo2_initial_spawn_bit) & 1) && time)
				player->respawn_ticks = (long)lrintf((real)variant->respawn_time * (real)time->ticks_per_second);
		}
		if (selected != pending_count - 1)
			pending[selected] = pending[pending_count - 1];
		pending_count--;
	}
	for (index = data_halo2_next_index(players, NONE); index != NONE; index = data_halo2_next_index(players, index))
	{
		struct player_halo2 *player = player_halo2_get(index);
		long unit_index = player->unit_index != NONE ? player->unit_index : player->previous_unit_index;
		long root = NONE, current;

		if (unit_index == NONE)
			continue;
		for (current = unit_index; current != NONE; current = object_halo2_get(current)->parent_index)
			root = current;
		if (object_halo2_get(root)->cluster_index != NONE)
			player->cluster_index = object_halo2_get(root)->cluster_index;
	}
	for (index = data_halo2_next_index(players, NONE); index != NONE; index = data_halo2_next_index(players, index))
	{
		struct player_halo2 *player = player_halo2_get(index);
		long slot = index & 0xFFFF;
		struct unit_halo2 *unit;
		struct player_action_halo2 current;

		if (!actions || !((player_mask >> slot) & 1))
			continue;
		if (!isfinite(actions[slot].facing_yaw) || !isfinite(actions[slot].facing_pitch) ||
			!isfinite(actions[slot].main_weapon_pressure) || !isfinite(actions[slot].offhand_weapon_pressure))
		{
			continue;
		}
		unit = player->unit_index != NONE ? unit_halo2_get(player->unit_index) : NULL;
		if (!unit || !((unit->state_flags >> _unit_halo2_active_bit) & 1))
			continue;
		if (globals->control_disabled)
			continue;
		current = actions[slot];
		if (globals->allows_look_only && player->user_index != NONE)
		{
			real yaw = current.facing_yaw, pitch = current.facing_pitch;

			player_action_halo2_initialize(&current);
			current.facing_yaw = yaw;
			current.facing_pitch = pitch;
		}
		player_halo2_action_update_latches(index, &current);
		player_halo2_apply_unit_controls(index, player->unit_index, &current);
		/* K player_perform_action_requests (@retail 0x14f820), the pickups:
		holding use takes a weapon as the primary, holding switch as the
		offhand. (Flipping vehicles, using the target, the weapon view and
		dropping the offhand on release come with their systems) */
		if ((current.flags >> _player_halo2_interaction_use_held_bit) & 1)
		{
			long weapon_index;

			/* a vehicle's seat ranks above a weapon (K e_interaction_kind);
			a use that's taken is cleared (K clears k_use_held) */
			if (vehicle_halo2_player_enter(index))
			{
				player->flags |= 1U << _player_halo2_use_consumed_bit;
				current.flags &= ~(1U << _player_halo2_interaction_use_held_bit);
			}
			else if ((weapon_index = player_halo2_interaction_weapon(index)) != NONE &&
				player_halo2_pick_up_weapon(index, TRUE, weapon_index))
			{
				player->flags |= 1U << _player_halo2_use_consumed_bit;
				current.flags &= ~(1U << _player_halo2_interaction_use_held_bit);
			}
		}
		if ((current.flags >> _player_halo2_interaction_switch_held_bit) & 1)
		{
			long weapon_index = player_halo2_interaction_weapon(index);

			if (weapon_index != NONE && player_halo2_pick_up_weapon(index, FALSE, weapon_index))
				player->flags |= 1U << _player_halo2_switch_consumed_bit;
		}
		/* K player_perform_action_requests, the seated exit: use pressed or
		held asks to get out, except in the first second of a seat entry (K
		k_seat_exit_delay_seconds); the use is taken if the request is.
		(A boarding seat's grenade throw and the distributed client's
		request come with theirs) */
		unit = unit_halo2_get(player->unit_index);
		if (unit->object.parent_index != NONE && unit->parent_seat_index != NONE &&
			(current.flags & ((1U << _player_halo2_interaction_use_held_bit) | (1U << _player_halo2_interaction_use_pressed_bit))) &&
			(!unit_animation_halo2_is_seat_entry(player->unit_index) ||
				!(unit_animation_halo2_get_elapsed_time(player->unit_index, NULL) < PLAYERS_HALO2_SEAT_EXIT_DELAY_SECONDS)) &&
			unit_halo2_request_vehicle_exit(player->unit_index, FALSE))
		{
			player->flags |= 1U << _player_halo2_use_consumed_bit;
			current.flags &= ~((1U << _player_halo2_interaction_use_held_bit) | (1U << _player_halo2_interaction_use_pressed_bit));
		}
		/* K player_perform_action_requests, the grenade: a main weapon that
		blocks grenade input clears the button, else the button asks the
		unit for a throw (K unit_request_dispatch, _unit_request_throw_grenade).
		(The boarding seat's grenade press comes with the boarding) */
		unit = unit_halo2_get(player->unit_index);
		if (unit->primary_weapon_slot != NONE && unit->weapon_object_indices[unit->primary_weapon_slot] != NONE)
		{
			struct weapon_definition_halo2 const *definition = tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG,
				object_halo2_get(unit->weapon_object_indices[unit->primary_weapon_slot])->definition_index);

			if (definition && ((definition->flags >> _weapon_definition_halo2_blocks_grenade_input_bit) & 1))
				current.buttons &= ~(1UL << _player_halo2_input_throw_grenade_bit);
		}
		if ((current.buttons >> _player_halo2_input_throw_grenade_bit) & 1)
			unit_halo2_request_throw_grenade(player->unit_index, FALSE, NULL, NULL);
		/* K player_perform_action_requests, the weapon that can't be put away:
		with one hand's slot empty and a main weapon that can't be stowed (a
		ball, a flag, a bomb), primary fire held or a grenade drops it (K
		k_drop_unstowable_weapon_buttons). (K's desired weapons from the unit
		come with the weapon switch) */
		unit = unit_halo2_get(player->unit_index);
		if (!(unit->primary_weapon_slot != NONE && unit->secondary_weapon_slot != NONE) && unit->primary_weapon_slot != NONE &&
			(current.buttons & PLAYERS_HALO2_DROP_UNSTOWABLE_WEAPON_BUTTONS))
		{
			long weapon_index = unit->weapon_object_indices[unit->primary_weapon_slot];
			struct weapon_definition_halo2 const *definition = weapon_index != NONE ?
				tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, object_halo2_get(weapon_index)->definition_index) : NULL;

			if (definition && ((definition->flags >> _weapon_definition_halo2_cannot_be_stowed_bit) & 1))
				player_halo2_drop_hand_weapon(index, TRUE);
		}
	}
}

/* K players_late_update (player_lifecycle.cpp @retail 0x14d8b0), the part
that exists: each player's pickups by touch. (The timed effects, BSP
switches, hints, the kill for a unit outside the world and teleporter
blocking come with their systems) */
void players_halo2_late_update(
	void)
{
	struct data_halo2_array *players = players_halo2_array();
	long index;

	if (!players || !players->valid)
		return;
	for (index = data_halo2_next_index(players, NONE); index != NONE; index = data_halo2_next_index(players, index))
		player_halo2_touch_nearby_items(index);
}

boolean players_halo2_input_open(
	char const *text_or_path)
{
	FILE *file;
	char line[256];
	struct players_halo2_input_line parsed;

	players_halo2_input_close();
	if (!text_or_path || !*text_or_path)
		return FALSE;
	file = strchr(text_or_path, ';') ? NULL : fopen(text_or_path, "r");
	if (file)
	{
		while (fgets(line, sizeof(line), file) && players_halo2_input.line_count < PLAYERS_HALO2_INPUT_LIMIT)
		{
			if (players_halo2_input_parse_line(line, &parsed))
				players_halo2_input.lines[players_halo2_input.line_count++] = parsed;
		}
		fclose(file);
	}
	else
	{
		char const *p = text_or_path;

		while (*p && players_halo2_input.line_count < PLAYERS_HALO2_INPUT_LIMIT)
		{
			char const *end = strchr(p, ';');
			size_t length = end ? (size_t)(end - p) : strlen(p);

			if (length >= sizeof(line))
				length = sizeof(line) - 1;
			memcpy(line, p, length);
			line[length] = 0;
			if (players_halo2_input_parse_line(line, &parsed))
				players_halo2_input.lines[players_halo2_input.line_count++] = parsed;
			if (!end)
				break;
			p = end + 1;
		}
	}
	players_halo2_input.open = TRUE;
	return players_halo2_input.line_count > 0;
}

void players_halo2_input_close(
	void)
{
	players_halo2_input.line_count = 0;
	players_halo2_input.line_index = 0;
	players_halo2_input.line_tick = 0;
	players_halo2_input.open = FALSE;
}

/* (ours, a lab aid for the headless input's "enemy" and "other") the yaw
and pitch from local player 0's eye to the body's center of the nearest
other living player (with enemies_only, on another team); kept without one */
static void players_halo2_input_aim_at(
	boolean enemies_only,
	real *yaw,
	real *pitch)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	struct player_halo2 const *shooter = player_halo2_get(globals->players_by_user[0]);
	real best = -1.0f;
	real_point3d eye;
	long index;

	if (!shooter || shooter->unit_index == NONE)
		return;
	unit_halo2_eye_position(shooter->unit_index, &eye);
	for (index = players_halo2_next_index(NONE); index != NONE; index = players_halo2_next_index(index))
	{
		struct player_halo2 const *other = player_halo2_get(index);
		real_point3d center;
		real radius, dx, dy, dz, distance;

		if (other == shooter || other->unit_index == NONE ||
			(enemies_only && other->settings.team_index == shooter->settings.team_index))
		{
			continue;
		}
		player_halo2_object_bounds(other->unit_index, &center, &radius);
		dx = center.x - eye.x;
		dy = center.y - eye.y;
		dz = center.z - eye.z;
		distance = dx * dx + dy * dy + dz * dz;
		if (best < 0.0f || distance < best)
		{
			best = distance;
			*yaw = (real)atan2(dy, dx);
			*pitch = (real)atan2(dz, sqrt(dx * dx + dy * dy));
		}
	}
}

/* (ours, a lab aid for the headless input's "item") the yaw and pitch
from local player 0's eye to the nearest objective item no unit carries
and the game type lets the player take (the game engine's objectives: a
ball, an enemy flag, a bomb); kept without one */
static void players_halo2_input_aim_at_objective(
	real *yaw,
	real *pitch)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	struct player_halo2 const *shooter = player_halo2_get(globals->players_by_user[0]);
	struct game_engine_halo2_globals const *match = game_engine_halo2_globals();
	real best = -1.0f;
	real_point3d eye;
	long i;

	if (!shooter || shooter->unit_index == NONE || !match || !game_engine_halo2_is_active())
		return;
	unit_halo2_eye_position(shooter->unit_index, &eye);
	for (i = 0; i < match->objective_count; i++)
	{
		struct game_engine_halo2_objective const *entry = &match->objectives[i];
		real_point3d center;
		real radius, dx, dy, dz, distance;

		if (entry->object_index == NONE || entry->carrier_unit_index != NONE ||
			!game_engine_halo2_can_pick_up_objective(globals->players_by_user[0], entry->object_index))
		{
			continue;
		}
		player_halo2_object_bounds(entry->object_index, &center, &radius);
		dx = center.x - eye.x;
		dy = center.y - eye.y;
		dz = center.z - eye.z;
		distance = dx * dx + dy * dy + dz * dz;
		if (best < 0.0f || distance < best)
		{
			best = distance;
			*yaw = (real)atan2(dy, dx);
			*pitch = (real)atan2(dz, sqrt(dx * dx + dy * dy));
		}
	}
}

/* (ours, a lab aid for the headless input's "hill") local player 0's
yaw toward King of the Hill's hill, or in Territories the nearest
territory its team doesn't hold, level; kept without one */
static void players_halo2_input_aim_at_hill(
	real *yaw,
	real *pitch)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	struct player_halo2 const *player = player_halo2_get(globals->players_by_user[0]);
	real_point3d center, eye;

	if (!player || player->unit_index == NONE)
		return;
	unit_halo2_eye_position(player->unit_index, &eye);
	if (!game_engine_halo2_king_hill_center(&center) &&
		!game_engine_halo2_territory_to_take(globals->players_by_user[0], &eye, &center))
	{
		return;
	}
	*yaw = (real)atan2(center.y - eye.y, center.x - eye.x);
	*pitch = 0.0f;
}

/* (ours, a lab aid for the headless input's "goal") local player 0's
yaw toward the goal where its team scores in Capture the Flag or Assault,
level; kept without one */
static void players_halo2_input_aim_at_goal(
	real *yaw,
	real *pitch)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	struct player_halo2 const *player = player_halo2_get(globals->players_by_user[0]);
	real_point3d goal, eye;

	if (!player || player->unit_index == NONE ||
		!game_engine_halo2_ctf_goal_position(player->settings.team_index, &goal))
	{
		return;
	}
	unit_halo2_eye_position(player->unit_index, &eye);
	*yaw = (real)atan2(goal.y - eye.y, goal.x - eye.x);
	*pitch = 0.0f;
}

/* the headless tick's players: local player 0's control state from the
input's line (as K player_control_read_gamepad would fill it), the action
built for each local player (K player_control_build_action), and the
players updated with them (K players_update_spawns_and_actions, as the
simulation hands them the tick's controls) */
void players_halo2_input_update(
	void)
{
	struct players_halo2_globals *globals = players_halo2_globals();

	if (!globals || !players_halo2_input.open || globals->players_by_user[0] == NONE)
		return;
	{
		struct player_control_halo2_state *state = player_control_halo2_state(0);

		if (state && players_halo2_input.line_index < players_halo2_input.line_count)
		{
			struct players_halo2_input_line const *line = &players_halo2_input.lines[players_halo2_input.line_index];

			state->facing_yaw = line->yaw;
			state->facing_pitch = line->pitch;
			if (line->aim_at == 3)
				players_halo2_input_aim_at_objective(&state->facing_yaw, &state->facing_pitch);
			else if (line->aim_at == 4)
				players_halo2_input_aim_at_hill(&state->facing_yaw, &state->facing_pitch);
			else if (line->aim_at == 5)
				players_halo2_input_aim_at_goal(&state->facing_yaw, &state->facing_pitch);
			else if (line->aim_at)
				players_halo2_input_aim_at(line->aim_at == 1, &state->facing_yaw, &state->facing_pitch);
			state->movement_i = line->forward;
			state->movement_j = line->left;
			state->action_buttons = line->buttons;
			state->main_fire_pressure = line->fire;
			state->interaction_flags = (short)line->flags;
			if (++players_halo2_input.line_tick >= line->ticks)
			{
				players_halo2_input.line_tick = 0;
				players_halo2_input.line_index++;
			}
		}
		else if (state)
		{
			state->movement_i = state->movement_j = 0.0f;
			state->action_buttons = 0;
			state->main_fire_pressure = 0.0f;
			state->interaction_flags = 0;
		}
	}
}

unsigned long players_halo2_collect_actions(
	struct player_action_halo2 actions[PLAYERS_HALO2_LIMIT],
	players_halo2_remote_action_function remote)
{
	struct data_halo2_array *players = players_halo2_array();
	unsigned long mask = 0;
	long index;

	if (!players || !players->valid || !players_halo2_globals())
		return 0;
	for (index = data_halo2_next_index(players, NONE); index != NONE; index = data_halo2_next_index(players, index))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		long slot = index & 0xFFFF;

		if (player->user_index != NONE)
		{
			player_control_halo2_build_action(index, &actions[slot]);
			mask |= 1UL << slot;
		}
		else if (remote && !((player->flags >> _player_halo2_has_left_bit) & 1) &&
			remote(player->machine_address, player->machine_user_index, &actions[slot]))
		{
			mask |= 1UL << slot;
		}
	}
	return mask;
}

unsigned long players_halo2_local_user_actions(
	struct player_action_halo2 actions[PLAYERS_HALO2_LOCAL_LIMIT])
{
	struct players_halo2_globals const *globals = players_halo2_globals();
	unsigned long mask = 0;
	long user;

	if (!globals || !players_halo2_array() || !players_halo2_array()->valid)
		return 0;
	for (user = 0; user < PLAYERS_HALO2_LOCAL_LIMIT; user++)
	{
		long player_index = globals->players_by_user[user];

		if (player_index != NONE && player_halo2_get(player_index))
		{
			player_control_halo2_build_action(player_index, &actions[user]);
			mask |= 1UL << user;
		}
	}
	return mask;
}

/* (the next tick's actions, from the network: used once) */
static struct
{
	boolean valid;
	unsigned long mask;
	struct player_action_halo2 actions[PLAYERS_HALO2_LIMIT];
} players_halo2_given_actions;

void players_halo2_use_actions(
	unsigned long player_mask,
	struct player_action_halo2 const *actions)
{
	long slot;

	players_halo2_given_actions.valid = TRUE;
	players_halo2_given_actions.mask = player_mask;
	for (slot = 0; slot < PLAYERS_HALO2_LIMIT; slot++)
	{
		if ((player_mask >> slot) & 1)
			players_halo2_given_actions.actions[slot] = actions[slot];
	}
}

void players_halo2_tick(
	void)
{
	struct player_action_halo2 actions[PLAYERS_HALO2_LIMIT];
	unsigned long mask;

	if (!players_halo2_array() || !players_halo2_array()->valid || !players_halo2_globals())
		return;
	if (players_halo2_given_actions.valid)
	{
		players_halo2_given_actions.valid = FALSE;
		players_halo2_update_spawns_and_actions(players_halo2_given_actions.mask, players_halo2_given_actions.actions);
		return;
	}
	players_halo2_input_update();
	mask = players_halo2_collect_actions(actions, NULL);
	players_halo2_update_spawns_and_actions(mask, actions);
}

/* (ours, for the log) each player: its record, its unit and the unit's
control, and the state's hash */
void players_halo2_describe(
	char const *when,
	void (*print)(char const *format, ...))
{
	struct data_halo2_array *players = players_halo2_array();
	struct players_halo2_globals const *globals = players_halo2_globals();
	long index;

	if (!players || !players->valid || !globals)
		return;
	print("halo2 engine: %s: players: %d in the game, %d local, machine %ld, hash %08lx", when, (int)globals->player_count,
		(int)globals->user_count, globals->local_machine_index, players_halo2_state_hash());
	for (index = data_halo2_next_index(players, NONE); index != NONE; index = data_halo2_next_index(players, index))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		struct unit_halo2 const *unit = unit_halo2_get(player->unit_index);
		struct player_control_halo2_state const *control = player_control_halo2_state(player->user_index);

		print("halo2 engine: %s: player %08lx: user %d, controller %ld, team %d, colors %d %d %d %d, flags %08lx, spawns %d, unit %08lx",
			when, (unsigned long)index, (int)player->user_index, player->controller_index, (int)player->settings.team_index,
			(int)player->settings.appearance.colors[0], (int)player->settings.appearance.colors[1],
			(int)player->settings.appearance.colors[2], (int)player->settings.appearance.colors[3],
			(unsigned long)player->flags, (int)player->spawn_count, (unsigned long)player->unit_index);
		if (unit)
		{
			print("halo2 engine: %s: player %08lx's unit: controlled by %08lx, team %d, state %08lx, facing %.4f %.4f %.4f, throttle %.4f %.4f",
				when, (unsigned long)index, (unsigned long)unit->controlling_player, (int)unit->team,
				(unsigned long)unit->state_flags, unit->facing_goal.i, unit->facing_goal.j, unit->facing_goal.k,
				unit->throttle.i, unit->throttle.j);
		}
		if (unit && unit->object.object_type == 0)
		{
			struct biped_halo2 const *biped = biped_halo2_get(player->unit_index);

			print("halo2 engine: %s: player %08lx's biped: at %.4f %.4f %.4f, velocity %.4f %.4f %.4f, forward %.4f %.4f, mode %d, %s %d, ground %.4f %.4f %.4f",
				when, (unsigned long)index, biped->unit.object.position.x, biped->unit.object.position.y,
				biped->unit.object.position.z, biped->unit.object.linear_velocity.i, biped->unit.object.linear_velocity.j,
				biped->unit.object.linear_velocity.k, biped->unit.object.forward.i, biped->unit.object.forward.j,
				(int)biped->physics_mode, ((biped->biped_flags >> 0) & 1) ? "airborne" : "grounded", (int)biped->airborne_ticks,
				biped->walker.normal.i, biped->walker.normal.j, biped->walker.normal.k);
		}
		if (unit)
		{
			long slot;

			print("halo2 engine: %s: player %08lx's weapons: %08lx %08lx %08lx %08lx, primary %d, desired %d, offhand %d, grenades %d %d",
				when, (unsigned long)index, (unsigned long)unit->weapon_object_indices[0],
				(unsigned long)unit->weapon_object_indices[1], (unsigned long)unit->weapon_object_indices[2],
				(unsigned long)unit->weapon_object_indices[3], (int)unit->primary_weapon_slot, (int)unit->desired_primary_slot,
				(int)unit->secondary_weapon_slot, (int)unit->grenade_counts[0], (int)unit->grenade_counts[1]);
			for (slot = 0; slot < UNIT_HALO2_WEAPON_SLOT_COUNT; slot++)
			{
				long weapon_index = unit->weapon_object_indices[slot];
				short loaded = 0, unloaded = 0;

				if (weapon_index == NONE)
					continue;
				weapon_halo2_rounds(weapon_index, 0, &loaded, &unloaded);
				print("halo2 engine: %s: player %08lx's weapon %ld: %08lx tag %08lx, parent %08lx, rounds %d %d", when,
					(unsigned long)index, slot, (unsigned long)weapon_index,
					(unsigned long)object_halo2_get(weapon_index)->definition_index,
					(unsigned long)object_halo2_get(weapon_index)->parent_index, (int)loaded, (int)unloaded);
			}
		}
		if (control)
		{
			print("halo2 engine: %s: player %08lx's control: unit %08lx, yaw %.4f, pitch %.4f, pitch limits %.4f %.4f", when,
				(unsigned long)index, (unsigned long)control->unit_index, control->facing_yaw, control->facing_pitch,
				control->minimum_pitch, control->maximum_pitch);
		}
	}
}

unsigned long players_halo2_state_hash(
	void)
{
	struct data_halo2_array *players = players_halo2_array();
	unsigned long hash = 2166136261UL;
	long index;

	if (!players || !players->valid)
		return 0;
	for (index = data_halo2_next_index(players, NONE); index != NONE; index = data_halo2_next_index(players, index))
		hash = players_halo2_hash_bytes(hash, player_halo2_get(index), sizeof(struct player_halo2));
	if (player_control_halo2_globals())
		hash = players_halo2_hash_bytes(hash, player_control_halo2_globals(), sizeof(struct player_control_halo2_globals));
	if (players_halo2_globals())
		hash = players_halo2_hash_bytes(hash, players_halo2_globals(), sizeof(struct players_halo2_globals));
	return hash;
}

#endif
