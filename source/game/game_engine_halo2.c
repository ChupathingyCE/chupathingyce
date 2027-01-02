/*
GAME_ENGINE_HALO2.C

Halo 2's multiplayer game engine (game_engine_halo2.h): the match state,
the game types' table, teams and bases, rounds and the round clock, the
score table (the statborg), deaths and respawns, standings and the game's
end. Slayer's rules are here too (game_engine_defaults.cpp,
slayer_player_targets.cpp); the other game types come with their files.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/game_engine_shared_rules.cpp,
K/src/game_rules/multiplayer_match_transitions.cpp,
K/src/game_rules/multiplayer_score_tracking.cpp,
K/src/game_rules/game_engine_standings.cpp,
K/src/game_rules/game_engine_state_queries.cpp,
K/src/game_rules/game_engine_round_clock.cpp,
K/src/game_rules/game_engine_respawn_rules.cpp,
K/src/game_rules/game_engine_defaults.cpp,
K/src/game_rules/slayer_player_targets.cpp,
K/src/game_rules/game_allegiances.cpp, K/src/base/array_sort.cpp,
K/src/main/game_loop.cpp; each function cites its original.

What isn't here yet, each where Kirk has it: the events and their
announcements (K game_engine_event_send, game_engine_event_responses.cpp),
the game results and medals (K game_results_*.cpp), the simulation
entities of a distributed game (K game_engine_entity_definitions.cpp: ours
is synchronous, every machine runs the same ticks), the status messages,
teleporters, the camouflage and shield bonuses' timers, the local fades,
name fades and markers, the betrayal prompt, abandoned objects and the
map's cleanup between rounds (K game_engine_clear_map_for_round).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_engine_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "game/game_engine_events_halo2.h"
#include "game/game_results_halo2.h"
#include "sound/game_event_sounds_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h"
#include "game/game_allegiances_halo2.h"
#include "game/game_engine_items_halo2.h"
#include "game/player_spawn_influences_halo2.h"
#include "game/players_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/damage_halo2.h"
#include "objects/object_markers_halo2.h"
#include "saved games/game_state_halo2.h"
#include "memory/data_halo2.h"
#include "units/units_halo2.h"
#include "items/items_halo2.h"
#include "items/weapons_halo2.h"
#include "../../port/common/halo2/definitions/weapon_definitions_halo2.h"
#include "../../port/common/halo2/definitions/scenario_definitions_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/string_ids_halo2.h"

#include <float.h>
#include <stdio.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

HALO2_CHECK_SIZE(struct statborg_halo2_player, 0x1C);
HALO2_CHECK_SIZE(struct statborg_halo2_team, 0x12);
HALO2_CHECK_SIZE(struct statborg_halo2, GAME_ENGINE_HALO2_STATBORG_SIZE);
HALO2_CHECK_SIZE(struct game_engine_halo2_score_display, 0xFC);
HALO2_CHECK_SIZE(struct game_engine_halo2_standings, GAME_ENGINE_HALO2_STANDINGS_SIZE);
HALO2_CHECK_SIZE(struct game_engine_halo2_player_state, 0x18);
HALO2_CHECK_SIZE(struct game_engine_halo2_objective, 0x10);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, team_designators, 0x10);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, round_state, 0x6C);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, round_start_time, 0x70);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, previous_standings, 0x74);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, local_fades, 0xE4);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, inactive_ticks, 0xFA);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, game_type_state, 0xFC);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, statborg, 0x304);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, players, 0x558);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, connection_statistics, 0x6DC);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, netgame_entries, 0x7DC);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, teleporters, 0xAFC);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, round_transition_ticks, 0xC00);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, cleanup_population, 0xC0C);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, engine_index, 0xC14);
HALO2_CHECK_OFFSET(struct game_engine_halo2_globals, objectives, 0xC1C);
HALO2_CHECK_SIZE(struct game_engine_halo2_globals, GAME_ENGINE_HALO2_GLOBALS_SIZE);

/* ---------- constants */

enum
{
	/* K game_loop.h e_simulation_mode */
	GAME_ENGINE_HALO2_SIMULATION_DISTRIBUTED_CLIENT = 4,
	/* K e_match_engine: the table's size (K globals.cpp g_game_engine_table) */
	GAME_ENGINE_HALO2_TABLE_SIZE = 11,
	/* K s_spawn_influence_settings (player_spawn_influences.h): its size
	and its kill_plane_height */
	GAME_ENGINE_HALO2_SPAWN_SETTINGS_SIZE = 0x60,
	GAME_ENGINE_HALO2_KILL_PLANE_OFFSET = 0x8,

	/* K game_engine_shared_rules.h */
	GAME_ENGINE_HALO2_SCORES_CHANGED = 0x20,      /* k_scores_changed */
	GAME_ENGINE_HALO2_DAMAGE_MODIFIER_MASK = 0xC0, /* K k_damage_modifier_mask */
	GAME_ENGINE_HALO2_HEADSHOT_MODIFIER = 0x40,    /* K k_headshot_modifier */
	GAME_ENGINE_HALO2_AT_LEAST_SEVEN = 2,         /* k_at_least_seven_players */
	GAME_ENGINE_HALO2_AT_LEAST_FIVE = 4,
	GAME_ENGINE_HALO2_AT_LEAST_NINE = 8,
	GAME_ENGINE_HALO2_RESPAWN_HOLD_BIT = 14,      /* k_player_respawn_hold_bit */

	/* K game_engine_shared_rules.cpp */
	GAME_ENGINE_HALO2_RESPAWN_FIRST_NOTICE_SECONDS = 3,
	GAME_ENGINE_HALO2_RESPAWN_SECOND_NOTICE_SECONDS = 2,
	/* K k_team_change_respawn_seconds, k_silent_team_change_through_tick */
	GAME_ENGINE_HALO2_TEAM_CHANGE_RESPAWN_SECONDS = 2,
	GAME_ENGINE_HALO2_SILENT_TEAM_CHANGE_THROUGH_TICK = 1,
	/* K k_join_notice_delay_seconds */
	GAME_ENGINE_HALO2_JOIN_NOTICE_SECONDS = 1,
	GAME_ENGINE_HALO2_MAXIMUM_RESPAWN_SECONDS = 0x3FF,
	GAME_ENGINE_HALO2_RESPAWN_STAGGER_TICKS = 32,
	GAME_ENGINE_HALO2_LAST_UNSTAGGERED_SPAWN_TICK = 3,
	GAME_ENGINE_HALO2_VARIANT_MAX_SECONDS = 0x7FFF, /* K k_variant_max_seconds */

	/* K multiplayer_match_transitions.cpp */
	GAME_ENGINE_HALO2_SMALL_MATCH_PLAYER_LIMIT = 8,
	GAME_ENGINE_HALO2_LARGE_MATCH_FLAG = 1,
	GAME_ENGINE_HALO2_ROUND_RESULTS_SECONDS = 5,

	/* K game_variant_validation.h */
	_game_engine_halo2_variant_teams_bit = 0,
	_game_engine_halo2_variant_tiebreaker_bit = 4,
	_game_engine_halo2_variant_friendly_fire_bit = 7,
	/* K s_engine_player::handicap */
	_game_engine_halo2_handicap_full = 0,
	_game_engine_halo2_handicap_three_quarters = 1,
	_game_engine_halo2_handicap_half = 2,
	_game_engine_halo2_handicap_quarter = 3,
	_game_engine_halo2_variant_camouflage_bit = 2,
	_game_engine_halo2_variant_damage_boost_bit = 12,
	_game_engine_halo2_variant_damage_resistance_bit = 13,
	_game_engine_halo2_variant_respawn_balance_bit = 14,
	/* K e_variant_shields */
	_game_engine_halo2_normal_shields = 0,
	_game_engine_halo2_no_shields = 1,
	_game_engine_halo2_triple_shields = 2,
	/* K game_engine_shared_rules.cpp k_juggernaut_extra_shields
	(_variant_objective_overtime_bit) */
	GAME_ENGINE_HALO2_JUGGERNAUT_EXTRA_SHIELDS_FLAG = 1 << 1,
	GAME_ENGINE_HALO2_SECONDS_PER_MINUTE = 60,
	GAME_ENGINE_HALO2_LOWEST_DISPLAY_SCORE = -32768, /* K k_lowest_display_score */
	_game_engine_halo2_single_round = 0,
	_game_engine_halo2_play_two_rounds = 1,
	_game_engine_halo2_play_four_rounds = 2,
	_game_engine_halo2_play_six_rounds = 3,
	_game_engine_halo2_first_to_two_rounds = 4,
	_game_engine_halo2_first_to_three_rounds = 5,
	_game_engine_halo2_first_to_four_rounds = 6,
	_game_engine_halo2_add_team_points = 0,
	_game_engine_halo2_team_score_lowest = 1,
	_game_engine_halo2_team_score_highest = 2,
	_game_engine_halo2_respawn_with_teammate = 0,
	_game_engine_halo2_respawn_in_waves = 1,
	_game_engine_halo2_individual_respawn = 2,

	/* K damage.h: the reported damage kinds (e_damage_reporting_kind) and
	the modifier in the top two bits */
	GAME_ENGINE_HALO2_DAMAGE_REPORTING_MASK = 0x3F,
	GAME_ENGINE_HALO2_DAMAGE_MODIFIER_SHIFT = 6,
	_game_engine_halo2_damage_fatal_fall = 1,
	_game_engine_halo2_damage_collision = 2,
	_game_engine_halo2_damage_melee_ordinary = 3,
	_game_engine_halo2_damage_melee_battery_drain = 0x14,
	_game_engine_halo2_damage_sticky = 0x16,
	_game_engine_halo2_damage_melee_17 = 0x17,
	_game_engine_halo2_damage_melee_18 = 0x18,
	_game_engine_halo2_damage_melee_1a = 0x1A,
	_game_engine_halo2_damage_blocked_teleporter = 0x29,
	_game_engine_halo2_damage_sniper_medal_first = 0xD,
	_game_engine_halo2_damage_sniper_medal_second = 0xE,
	_game_engine_halo2_damage_bomb_blast = 0x19,

	/* K's kill bonus subtypes (game_engine_shared_rules.cpp) */
	_game_engine_halo2_bonus_chain_2 = 0,
	_game_engine_halo2_bonus_chain_3 = 1,
	_game_engine_halo2_bonus_chain_4 = 2,
	_game_engine_halo2_bonus_streak_5 = 3,
	_game_engine_halo2_bonus_streak_10 = 4,
	_game_engine_halo2_bonus_end_streak = 6,
	_game_engine_halo2_bonus_chain_5 = 7,
	_game_engine_halo2_bonus_chain_6 = 8,
	_game_engine_halo2_bonus_chain_7 = 9,
	_game_engine_halo2_bonus_streak_15 = 10,
	_game_engine_halo2_bonus_streak_20 = 11,
	_game_engine_halo2_bonus_extended_streak = 12,
	_game_engine_halo2_modifier_headshot = 1,
	_game_engine_halo2_modifier_stealth_or_stuck = 2,
	_game_engine_halo2_modifier_collision = 3,

	/* K game_engine_shared_rules.cpp e_kill_award */
	_game_engine_halo2_kill_award_melee = 0,
	_game_engine_halo2_kill_award_collision = 1,
	_game_engine_halo2_kill_award_stuck = 2,
	_game_engine_halo2_kill_award_chain_2 = 3,
	_game_engine_halo2_kill_award_chain_3 = 4,
	_game_engine_halo2_kill_award_chain_4 = 5,
	_game_engine_halo2_kill_award_chain_5 = 6,
	_game_engine_halo2_kill_award_chain_6 = 7,
	_game_engine_halo2_kill_award_chain_7 = 8,
	_game_engine_halo2_kill_award_streak_5 = 9,
	_game_engine_halo2_kill_award_streak_10 = 10,
	_game_engine_halo2_kill_award_streak_15 = 11,
	_game_engine_halo2_kill_award_streak_20 = 12,
	_game_engine_halo2_kill_award_extended_streak = 13,
	_game_engine_halo2_kill_award_headshot = 14,

	/* K game_engine_defaults.cpp: Slayer's engine flags */
	GAME_ENGINE_HALO2_SLAYER_BONUS_POINTS_FLAG = 1,
	GAME_ENGINE_HALO2_SLAYER_SUICIDE_PENALTY_FLAG = 2,
	GAME_ENGINE_HALO2_SLAYER_DEATH_PENALTY_FLAG = 4,
	GAME_ENGINE_HALO2_SLAYER_POINT_PENALTY = -1,
	GAME_ENGINE_HALO2_LAST_BONUS_AWARD = 0xE,

	/* K multiplayer_score_tracking.cpp: every attacker a unit remembers, and
	the driver of the killer's vehicle */
	GAME_ENGINE_HALO2_ASSIST_CAPACITY = UNIT_HALO2_DAMAGE_SOURCE_COUNT + 1,

	/* K game_engine_standings.cpp e_rank_criterion */
	_game_engine_halo2_rank_stayed_in_game = 0,
	_game_engine_halo2_rank_player_connected = 1,
	_game_engine_halo2_rank_player_has_lives = 2,
	_game_engine_halo2_rank_player_has_team = 3,
	_game_engine_halo2_rank_player_wins = 4,
	_game_engine_halo2_rank_player_round_score = 5,
	_game_engine_halo2_rank_player_total_score = 6,
	_game_engine_halo2_rank_player_kills = 7,
	_game_engine_halo2_rank_player_deaths = 8,
	_game_engine_halo2_rank_player_assists = 9,
	_game_engine_halo2_rank_team_has_members = 10,
	_game_engine_halo2_rank_team_in_play = 11,
	_game_engine_halo2_rank_team_wins = 12,
	_game_engine_halo2_rank_team_round_score = 13,
	_game_engine_halo2_rank_team_total_score = 14,
	_game_engine_halo2_rank_team_kills = 15,
	_game_engine_halo2_rank_team_deaths = 16,
	_game_engine_halo2_rank_team_assists = 17,
	_game_engine_halo2_rank_team_index = 18,
	_game_engine_halo2_rank_end = 0xFF,
	GAME_ENGINE_HALO2_RANK_TIE_FLAG = 1,

	/* K array_sort.cpp */
	GAME_ENGINE_HALO2_SORT_SELECTION_CUTOFF = 8,
	GAME_ENGINE_HALO2_SORT_STACK_SIZE = 32,

	MULTIPLAYER_GLOBALS_HALO2_TAG = 0x6D756C67, /* 'mulg' */
	GAME_ENGINE_HALO2_MULTIPLAYER_DATA_SIZE = 0x568, /* K s_multiplayer_globals_data */
	/* K s_multiplayer_globals_data's constants block (its pointer at 0x534)
	and K s_map_item_constants' size */
	GAME_ENGINE_HALO2_MAP_ITEM_CONSTANTS_OFFSET = 0x530,
	GAME_ENGINE_HALO2_MAP_ITEM_CONSTANTS_SIZE = 0xF4,
	/* K s_game_options players (the starting roster, 0xE4 each) */
	GAME_ENGINE_HALO2_OPTIONS_PLAYERS_OFFSET = 0x2D4,
};

/* K k_camouflage_strength_cap */
#define GAME_ENGINE_HALO2_CAMOUFLAGE_STRENGTH_CAP 0.5f

/* K game_engine_shared_rules.cpp, multiplayer_score_tracking.cpp, game_loop.h */
#define GAME_ENGINE_HALO2_MINIMUM_RESPAWN_SECONDS 1.0f
#define GAME_ENGINE_HALO2_KILL_CHAIN_SECONDS 4.0f
#define GAME_ENGINE_HALO2_KILL_CREDIT_SECONDS 6.0f
#define GAME_ENGINE_HALO2_ASSIST_DAMAGE_FRACTION 0.4f
#define GAME_ENGINE_HALO2_INVALID_DEATH_HEIGHT 500.0f
#define GAME_ENGINE_HALO2_FINISH_COUNTDOWN_SECONDS 7.0f
#define GAME_ENGINE_HALO2_FINISH_SOUND_FADE_SECONDS 2.0f
#define GAME_ENGINE_HALO2_SPAWN_PROTECTION_DAMAGE_SCALE 0.1f /* K k_spawn_protection_damage_scale */
#define GAME_ENGINE_HALO2_BONUS_DAMAGE_MULTIPLIER 1.5f /* K k_bonus_damage_multiplier */
#define GAME_ENGINE_HALO2_SPEED_RECOVERY_PER_SECOND 0.15f /* K k_speed_recovery_per_second */

/* ---------- structures */


/* ---------- globals */

static struct game_engine_halo2_globals *game_engine_halo2_match;

/* K g_game_engine_clock_change_announced (game_engine_round_clock.cpp) */
static boolean game_engine_halo2_clock_change_announced;

/* (ours, for the log) the tick the finish countdown began, NONE before */
static long game_engine_halo2_finish_started_time = NONE;

/* ---------- private code: the table */

static boolean game_engine_halo2_slayer_set_up_for_map(void);
static void game_engine_halo2_slayer_on_player_joined(long player_index);
static void game_engine_halo2_slayer_on_player_kill(long killer, long victim, boolean kill_uncredited, long kill_award);

/* K c_kill_scoring_engine (game_engine_defaults.cpp, slayer_player_targets.cpp) */
/* K c_kill_scoring_engine::on_player_ready (slayer_player_targets.cpp
@retail 0x2bbfa0): the opening announcement to the newly ready player */
static void game_engine_halo2_slayer_on_player_ready(
	long player_index)
{
	game_engine_halo2_send_opening_event(_game_event_halo2_group_slayer, _slayer_event_halo2_opening, player_index);
}

/* K c_kill_scoring_engine::draw_player_hud (game_engine_teammate_markers.cpp
@retail 0x24dc60) */
static void game_engine_halo2_slayer_draw_player_hud(
	long local_user_index)
{
	game_engine_halo2_draw_teammate_markers(game_engine_halo2_local_user_player(local_user_index));
}

static struct game_engine_halo2_type const game_engine_halo2_slayer =
{
	GAME_ENGINE_HALO2_TYPE_SLAYER,
	game_engine_halo2_slayer_set_up_for_map,
	game_engine_halo2_slayer_on_player_joined,
	game_engine_halo2_slayer_on_player_kill,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	game_engine_halo2_slayer_on_player_ready,
	game_engine_halo2_slayer_draw_player_hud,
	NULL,
};

/* K globals.cpp g_game_engine_table: CTF (1) and Assault (9) share an
engine (ours: a row each), Slayer (2), Oddball (3), King of the Hill (4),
Juggernaut (7), Territories (8); 0, 5, 6 and 10 none */
static struct game_engine_halo2_type const *const game_engine_halo2_table[GAME_ENGINE_HALO2_TABLE_SIZE] =
{
	NULL,
	&game_engine_halo2_ctf,
	&game_engine_halo2_slayer,
	&game_engine_halo2_oddball,
	&game_engine_halo2_king,
	NULL,
	NULL,
	&game_engine_halo2_juggernaut,
	&game_engine_halo2_territories,
	&game_engine_halo2_assault,
	NULL,
};

/* K game_engine_get (game_engine_shared_rules.h): the current game type,
NULL for none (an index of NONE selects nothing) */
struct game_engine_halo2_type const *game_engine_halo2_get(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;

	if (!globals || globals->engine_index < 0 || globals->engine_index >= GAME_ENGINE_HALO2_TABLE_SIZE)
		return NULL;
	return game_engine_halo2_table[globals->engine_index];
}

/* ---------- private code: the game and its options */

static struct main_halo2_current_game *game_engine_halo2_game(
	void)
{
	return main_halo2_current_game();
}

/* K s_current_game's copy of the variant (the options' multiplayer_rules) */
struct game_variant_halo2 const *game_engine_halo2_variant(
	void)
{
	struct main_halo2_current_game *game = game_engine_halo2_game();

	return game ? (struct game_variant_halo2 const *)game->options.multiplayer_rules : NULL;
}

boolean game_engine_halo2_distributed_client(
	void)
{
	struct main_halo2_current_game *game = game_engine_halo2_game();

	return game && game->options.simulation_mode == GAME_ENGINE_HALO2_SIMULATION_DISTRIBUTED_CLIENT;
}

long game_engine_halo2_ticks_per_second(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time && time->ticks_per_second > 0 ? time->ticks_per_second : 30;
}

long game_engine_halo2_game_time(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time ? time->game_time : 0;
}

static real game_engine_halo2_seconds_per_tick(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time && time->seconds_per_tick > 0.0f ? time->seconds_per_tick : 1.0f / 30.0f;
}

/* K engine_seconds_to_ticks and real_to_long (the FPU's rounding) */
static long game_engine_halo2_seconds_to_ticks(
	real seconds)
{
	return (long)lrintf((real)game_engine_halo2_ticks_per_second() * seconds);
}

/* K game_engine_is_team_variant (game_engine_shared_rules.h) */
boolean game_engine_halo2_is_team_variant(
	void)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();

	return game_engine_halo2_get() && variant && ((variant->rule_flags >> _game_engine_halo2_variant_teams_bit) & 1);
}

/* ---------- private code: the players */

short game_engine_halo2_player_team(
	struct player_halo2 const *player)
{
	return (short)player->settings.team_index;
}

/* K player_iterator_next: the players who haven't left (with_left: every
record, K data_iterator_next) */
long game_engine_halo2_next_player(
	long index,
	boolean with_left)
{
	while ((index = players_halo2_next_index(index)) != NONE)
	{
		struct player_halo2 const *player = player_halo2_get(index);

		if (with_left || !((player->flags >> _player_halo2_has_left_bit) & 1))
			break;
	}
	return index;
}

boolean game_engine_halo2_player_flag(
	struct player_halo2 const *player,
	long bit)
{
	return (player->flags >> bit) & 1;
}

/* K player_is_out_of_lives (game_engine_respawn_rules.cpp @retail 0x15db30) */
boolean game_engine_halo2_player_is_out_of_lives(
	long player_index)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct player_halo2 const *player = player_halo2_get(player_index);

	return variant && variant->starting_lives > 0 && player && player->unit_index == NONE && player->remaining_life_count == 0;
}

/* K game_engine_player_is_in_play (@retail 0x158a50) */
static boolean game_engine_halo2_player_is_in_play(
	long player_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);

	if (!player || !game_engine_halo2_player_flag(player, _player_halo2_connected_bit) ||
		game_engine_halo2_player_flag(player, _player_halo2_has_left_bit) || game_engine_halo2_player_team(player) == NONE)
	{
		return FALSE;
	}
	if (player->unit_index != NONE)
		return TRUE;
	return !game_engine_halo2_player_flag(player, GAME_ENGINE_HALO2_RESPAWN_HOLD_BIT) &&
		!game_engine_halo2_player_is_out_of_lives(player_index);
}

/* K game_engine_team_has_players (game_engine_team_lookup.cpp @retail 0x161e80) */
boolean game_engine_halo2_team_has_players(
	long team)
{
	return game_engine_halo2_is_team_variant() && team >= 0 && team < GAME_ENGINE_HALO2_TEAM_LIMIT &&
		(game_engine_halo2_match->playing_teams & (1 << team)) != 0;
}

/* K game_engine_next_playing_team (game_engine_team_lookup.cpp @retail
0x161eb0): the next of the seven teams after team (from team 0 for NONE)
with players, wrapping from 7 to 0; NONE for none */
long game_engine_halo2_next_playing_team(
	long team)
{
	long i;

	for (i = 0; i < GAME_ENGINE_HALO2_TEAM_LIMIT - 1; i++)
	{
		team++;
		if (team == GAME_ENGINE_HALO2_TEAM_LIMIT)
			team = 0;
		if (game_engine_halo2_match->playing_teams & (1 << team))
			return team;
	}
	return NONE;
}

/* K game_engine_team_is_eliminated (@retail 0x15db80) */
static boolean game_engine_halo2_team_is_eliminated(
	long team)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	long index;

	if (!game_engine_halo2_is_team_variant() || !variant || variant->starting_lives <= 0)
		return FALSE;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 const *player = player_halo2_get(index);

		if (game_engine_halo2_player_team(player) == team && (player->unit_index != NONE || player->remaining_life_count != 0))
			return FALSE;
	}
	return TRUE;
}

/* ---------- private code: the score table */

static short *game_engine_halo2_player_column(
	struct statborg_halo2 *statborg,
	long player_index,
	long column)
{
	return &((short *)&statborg->players[player_index & 0xFFFF])[column];
}

static short game_engine_halo2_clamp_statistic(
	long value)
{
	if (value < -GAME_ENGINE_HALO2_STATISTIC_LIMIT)
		return -GAME_ENGINE_HALO2_STATISTIC_LIMIT;
	if (value > GAME_ENGINE_HALO2_STATISTIC_LIMIT)
		return GAME_ENGINE_HALO2_STATISTIC_LIMIT;
	return (short)value;
}

/* K game_engine_add_team_statistic (multiplayer_score_tracking.cpp @retail
0x1e9df0). (The game results' counter comes with the results) */
static void game_engine_halo2_add_team_statistic(
	long team,
	struct statborg_halo2 *statborg,
	long column,
	long counter,
	short delta)
{
	short *entry = &((short *)&statborg->teams[team])[column];

	*entry = game_engine_halo2_clamp_statistic(*entry + delta);
	/* K: the game results' counter (NONE: none) takes the new total */
	if (counter != NONE)
		game_results_halo2_set_statistic(NONE, team, counter, *entry);
}

/* K game_engine_add_player_statistic (@retail 0x1e9ce0), and with by_team
the player's team's row too */
static void game_engine_halo2_add_player_statistic(
	long player_index,
	long counter,
	struct statborg_halo2 *statborg,
	long column,
	long delta,
	boolean by_team)
{
	short *entry = game_engine_halo2_player_column(statborg, player_index, column);

	*entry = game_engine_halo2_clamp_statistic(*entry + (short)delta);
	if (counter != NONE)
		game_results_halo2_set_statistic(player_index & 0xFFFF, NONE, counter, *entry);
	if (by_team && game_engine_halo2_is_team_variant())
	{
		struct player_halo2 const *player = data_halo2_datum_get_absolute(main_halo2_storage.players, player_index & 0xFFFF);

		if (player && game_engine_halo2_player_team(player) != NONE)
			game_engine_halo2_add_team_statistic(game_engine_halo2_player_team(player), statborg, column, counter, (short)delta);
	}
}

/* K game_engine_reset_player_statistics (@retail 0x1e9f40) */
static void game_engine_halo2_reset_player_statistics(
	long player_index,
	struct statborg_halo2 *statborg)
{
	memset(&statborg->players[player_index & 0xFFFF], 0, sizeof(statborg->players[0]));
}

/* K game_engine_accumulate_round_scores (@retail 0x1e97b0): each round
score into its total and the streaks and chains ended; the last round's
scores stay once the finish countdown has begun */
static void game_engine_halo2_accumulate_round_scores(
	struct statborg_halo2 *statborg)
{
	struct main_halo2_current_game *game = game_engine_halo2_game();
	long i;

	for (i = 0; i < PLAYERS_HALO2_LIMIT; i++)
	{
		struct statborg_halo2_player *row = &statborg->players[i];

		row->kills_this_life = 0;
		row->last_kill_time = 0;
		row->rapid_kill_chain = 0;
		if (row->round_score != 0)
		{
			row->total_score += row->round_score;
			if (!game->finish_countdown_started)
				row->round_score = 0;
		}
	}
	for (i = 0; i < GAME_ENGINE_HALO2_TEAM_LIMIT; i++)
	{
		struct statborg_halo2_team *row = &statborg->teams[i];

		if (row->round_score != 0)
		{
			row->total_score += row->round_score;
			if (!game->finish_countdown_started)
				row->round_score = 0;
		}
	}
}

/* K game_engine_record_betrayer (the victim's prompt names the first) */
static void game_engine_halo2_record_betrayer(
	long victim_index,
	long player_index)
{
	struct player_halo2 *victim = player_halo2_get(victim_index);

	if (victim && victim->betrayer_player_index == NONE)
		victim->betrayer_player_index = player_index;
}

/* K game_engine_record_death (@retail 0x1ea770), with the game results'
damage categories. (The local player's betrayal count, K
player_betrayal_record_kill, comes with it) */
static void game_engine_halo2_record_death(
	long damage_code,
	long victim_index,
	struct statborg_halo2 *statborg,
	long killer_index,
	boolean suicide,
	boolean betrayal)
{
	struct statborg_halo2_player *row = &statborg->players[victim_index & 0xFFFF];
	long damage_category = game_results_halo2_category_from_damage_type(damage_code);

	game_engine_halo2_add_player_statistic(victim_index, _game_statistic_halo2_deaths, statborg, _game_engine_halo2_deaths_field, 1,
		TRUE);
	game_results_halo2_add_category_statistic(victim_index & 0xFFFF, _game_category_statistic_halo2_deaths, damage_category, 1);
	if (suicide)
	{
		game_engine_halo2_add_player_statistic(victim_index, _game_statistic_halo2_suicides, statborg,
			_game_engine_halo2_suicides_field, 1, TRUE);
		game_results_halo2_add_category_statistic(victim_index & 0xFFFF, _game_category_statistic_halo2_suicides, damage_category,
			1);
	}
	else if (betrayal && killer_index != NONE)
	{
		game_engine_halo2_add_player_statistic(killer_index, _game_statistic_halo2_betrayals, statborg,
			_game_engine_halo2_betrayals_field, 1, TRUE);
		game_results_halo2_add_category_statistic(killer_index & 0xFFFF, _game_category_statistic_halo2_betrayals, damage_category,
			1);
		game_engine_halo2_record_betrayer(victim_index, killer_index);
	}
	row->kills_this_life = 0;
	row->rapid_kill_chain = 0;
	row->last_kill_time = NONE;
	game_engine_halo2_match->flags |= GAME_ENGINE_HALO2_SCORES_CHANGED;
}

/* K game_engine_record_kill (@retail 0x1ea5b0): the kill (in the game
results by its damage's category, a headshot also as one), the streak
(the player's and the team's longest in the results) and the chain */
static void game_engine_halo2_record_kill(
	long player_index,
	struct statborg_halo2 *statborg,
	long chain_cutoff,
	long damage_code)
{
	struct statborg_halo2_player *row = &statborg->players[player_index & 0xFFFF];
	struct player_halo2 const *player = player_halo2_get(player_index);
	long damage_category = game_results_halo2_category_from_damage_type(damage_code);
	long slot = player_index & 0xFFFF, best;

	game_engine_halo2_add_player_statistic(player_index, _game_statistic_halo2_kills, statborg, _game_engine_halo2_kills_field, 1,
		TRUE);
	game_results_halo2_add_category_statistic(slot, _game_category_statistic_halo2_kills, damage_category, 1);
	if ((damage_code & GAME_ENGINE_HALO2_DAMAGE_MODIFIER_MASK) == GAME_ENGINE_HALO2_HEADSHOT_MODIFIER)
		game_results_halo2_add_category_statistic(slot, _game_category_statistic_halo2_headshots, damage_category, 1);
	best = game_results_halo2_peek_statistic(slot, _game_statistic_halo2_longest_kill_streak, NONE);
	row->kills_this_life++;
	if ((short)best < row->kills_this_life)
		game_results_halo2_set_statistic(slot, NONE, _game_statistic_halo2_longest_kill_streak, row->kills_this_life);
	if (game_engine_halo2_is_team_variant() && player && game_engine_halo2_player_team(player) != NONE)
	{
		short team = game_engine_halo2_player_team(player);

		if ((short)game_results_halo2_peek_statistic(NONE, _game_statistic_halo2_longest_kill_streak, team) < row->kills_this_life)
			game_results_halo2_set_statistic(NONE, team, _game_statistic_halo2_longest_kill_streak, row->kills_this_life);
	}
	if (row->last_kill_time >= chain_cutoff)
		row->rapid_kill_chain++;
	else
		row->rapid_kill_chain = 1;
	row->last_kill_time = game_engine_halo2_game_time();
	game_engine_halo2_match->flags |= GAME_ENGINE_HALO2_SCORES_CHANGED;
}

/* K game_engine_record_betrayal_assist (@retail 0x1ea880) */
static void game_engine_halo2_record_betrayal_assist(
	long victim_index,
	long player_index,
	struct statborg_halo2 *statborg)
{
	short *entry;

	if (player_index == NONE || victim_index == player_index)
		return;
	game_engine_halo2_record_betrayer(victim_index, player_index);
	entry = game_engine_halo2_player_column(statborg, player_index, _game_engine_halo2_betrayal_assists_field);
	*entry = game_engine_halo2_clamp_statistic(*entry + 1);
}

/* ---------- private code: the sorter (K c_array_sorter) */

typedef boolean (*game_engine_halo2_is_after)(long first, long second, void const *context);

/* K c_array_sorter::shortsort_4byte (array_sort.cpp @retail 0x13e0e0) */
static void game_engine_halo2_shortsort(
	long *lo,
	long *hi,
	game_engine_halo2_is_after compare,
	void const *context)
{
	while (hi > lo)
	{
		long *max = lo, *element, swap;

		for (element = lo + 1; element <= hi; element++)
		{
			if (compare(*element, *max, context))
				max = element;
		}
		swap = *max;
		*max = *hi;
		*hi = swap;
		hi--;
	}
}

/* K c_array_sorter::sort_4byte (@retail 0x13de30): the middle element as
the pivot, small partitions by selection */
static void game_engine_halo2_sort(
	long *elements,
	unsigned long count,
	game_engine_halo2_is_after compare,
	void const *context)
{
	long *lo_stack[GAME_ENGINE_HALO2_SORT_STACK_SIZE];
	long *hi_stack[GAME_ENGINE_HALO2_SORT_STACK_SIZE];
	long stack_index = 0;
	long *lo, *hi;

	if (count < 2)
		return;
	lo = elements;
	hi = elements + (count - 1);
	for (;;)
	{
		unsigned long size = (unsigned long)(hi - lo) + 1;

		if (size <= GAME_ENGINE_HALO2_SORT_SELECTION_CUTOFF)
			game_engine_halo2_shortsort(lo, hi, compare, context);
		else
		{
			long *middle = lo + (size / 2);
			long swap = *middle;
			long *lo_scan = lo, *hi_scan = hi + 1;

			*middle = *lo;
			*lo = swap;
			for (;;)
			{
				do
					lo_scan++;
				while (lo_scan <= hi && !compare(*lo_scan, *lo, context));
				do
					hi_scan--;
				while (hi_scan > lo && !compare(*lo, *hi_scan, context));
				if (hi_scan < lo_scan)
					break;
				swap = *lo_scan;
				*lo_scan = *hi_scan;
				*hi_scan = swap;
			}
			swap = *lo;
			*lo = *hi_scan;
			*hi_scan = swap;
			if (hi_scan - 1 - lo >= hi - lo_scan)
			{
				if (lo + 1 < hi_scan)
				{
					lo_stack[stack_index] = lo;
					hi_stack[stack_index] = hi_scan - 1;
					stack_index++;
				}
				if (lo_scan < hi)
				{
					lo = lo_scan;
					continue;
				}
			}
			else
			{
				if (lo_scan < hi)
				{
					lo_stack[stack_index] = lo_scan;
					hi_stack[stack_index] = hi;
					stack_index++;
				}
				if (lo + 1 < hi_scan)
				{
					hi = hi_scan - 1;
					continue;
				}
			}
		}
		stack_index--;
		if (stack_index < 0)
			break;
		lo = lo_stack[stack_index];
		hi = hi_stack[stack_index];
	}
}

/* ---------- private code: the standings (game_engine_standings.cpp) */

struct game_engine_halo2_sort_context
{
	unsigned char const *criteria;
	boolean break_ties_by_team_index;
};

static unsigned char const game_engine_halo2_final_criteria[] =
{
	_game_engine_halo2_rank_stayed_in_game, _game_engine_halo2_rank_player_has_lives, _game_engine_halo2_rank_player_has_team,
	_game_engine_halo2_rank_team_has_members, _game_engine_halo2_rank_team_wins, _game_engine_halo2_rank_team_total_score,
	_game_engine_halo2_rank_team_index, _game_engine_halo2_rank_player_wins, _game_engine_halo2_rank_player_total_score,
	_game_engine_halo2_rank_end
};
static unsigned char const game_engine_halo2_tiebreaker_criteria[] =
{
	_game_engine_halo2_rank_stayed_in_game, _game_engine_halo2_rank_player_has_lives, _game_engine_halo2_rank_player_has_team,
	_game_engine_halo2_rank_team_has_members, _game_engine_halo2_rank_team_wins, _game_engine_halo2_rank_team_total_score,
	_game_engine_halo2_rank_team_kills, _game_engine_halo2_rank_team_deaths, _game_engine_halo2_rank_team_assists,
	_game_engine_halo2_rank_team_index, _game_engine_halo2_rank_player_wins, _game_engine_halo2_rank_player_total_score,
	_game_engine_halo2_rank_player_kills, _game_engine_halo2_rank_player_deaths, _game_engine_halo2_rank_player_assists,
	_game_engine_halo2_rank_end
};
static unsigned char const game_engine_halo2_round_criteria[] =
{
	_game_engine_halo2_rank_stayed_in_game, _game_engine_halo2_rank_player_has_lives, _game_engine_halo2_rank_player_has_team,
	_game_engine_halo2_rank_team_has_members, _game_engine_halo2_rank_team_round_score, _game_engine_halo2_rank_team_index,
	_game_engine_halo2_rank_player_round_score, _game_engine_halo2_rank_end
};
static unsigned char const game_engine_halo2_empty_criteria[] = { _game_engine_halo2_rank_end };

/* K score_criteria */
static unsigned char const *game_engine_halo2_criteria(
	long mode)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();

	switch (mode)
	{
	case _game_engine_halo2_rank_current_round:
		return game_engine_halo2_round_criteria;
	case _game_engine_halo2_rank_whole_game:
		return variant && ((variant->rule_flags >> _game_engine_halo2_variant_tiebreaker_bit) & 1) ?
			game_engine_halo2_tiebreaker_criteria : game_engine_halo2_final_criteria;
	}
	return game_engine_halo2_empty_criteria;
}

/* K score_has_teams */
static boolean game_engine_halo2_score_has_teams(
	void)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();

	return game_engine_halo2_get() && variant && (variant->rule_flags & GAME_VARIANT_HALO2_TEAMS_FLAG);
}

/* K game_engine_compare_team_criterion (@retail 0x23f990): positive puts
the second team ahead */
static long game_engine_halo2_compare_team_criterion(
	long first,
	long second,
	unsigned char criterion,
	boolean break_ties_by_team_index)
{
	struct statborg_halo2 const *table = game_engine_halo2_get() ? &game_engine_halo2_match->statborg : NULL;

	if (first == NONE || second == NONE || !game_engine_halo2_score_has_teams() || first == second || !table)
		return 0;
	switch (criterion)
	{
	case _game_engine_halo2_rank_team_has_members:
		return (game_engine_halo2_team_has_players(second) ? 1L : 0L) - (game_engine_halo2_team_has_players(first) ? 1L : 0L);
	case _game_engine_halo2_rank_team_in_play:
		return (long)!game_engine_halo2_team_is_eliminated(second) - (long)!game_engine_halo2_team_is_eliminated(first);
	case _game_engine_halo2_rank_team_wins:
		return table->teams[second].rounds_won - table->teams[first].rounds_won;
	case _game_engine_halo2_rank_team_round_score:
		return table->teams[second].round_score - table->teams[first].round_score;
	case _game_engine_halo2_rank_team_total_score:
		return table->teams[second].total_score - table->teams[first].total_score - table->teams[first].round_score +
			table->teams[second].round_score;
	case _game_engine_halo2_rank_team_kills:
		return table->teams[second].kills - table->teams[first].kills;
	case _game_engine_halo2_rank_team_deaths:
		return table->teams[first].deaths - table->teams[second].deaths;
	case _game_engine_halo2_rank_team_assists:
		return table->teams[second].assists - table->teams[first].assists;
	case _game_engine_halo2_rank_team_index:
		return break_ties_by_team_index ? first - second : 0;
	}
	return 0;
}

/* K game_engine_compare_teams (@retail 0x23fba0) */
static long game_engine_halo2_compare_teams(
	unsigned char const *criteria,
	long first,
	long second,
	boolean break_ties_by_team_index)
{
	long result = 0, i;

	for (i = 0; criteria[i] != _game_engine_halo2_rank_end; i++)
	{
		result = game_engine_halo2_compare_team_criterion(first, second, criteria[i], break_ties_by_team_index);
		if (result)
			break;
	}
	return result;
}

/* K the player at the slot, without the salt's check */
static struct player_halo2 const *game_engine_halo2_player_at(
	long player_index)
{
	return data_halo2_datum_get_absolute(main_halo2_storage.players, player_index & 0xFFFF);
}

/* K game_engine_compare_player_criterion (@retail 0x23f760) */
static long game_engine_halo2_compare_player_criterion(
	long first,
	long second,
	unsigned char criterion,
	boolean break_ties_by_team_index)
{
	struct statborg_halo2 const *table = game_engine_halo2_get() ? &game_engine_halo2_match->statborg : NULL;
	struct player_halo2 const *first_player = game_engine_halo2_player_at(first);
	struct player_halo2 const *second_player = game_engine_halo2_player_at(second);
	struct statborg_halo2_player const *a, *b;

	if (!first_player || !second_player)
		return 0;
	a = table ? &table->players[first & 0xFFFF] : NULL;
	b = table ? &table->players[second & 0xFFFF] : NULL;
	switch (criterion)
	{
	case _game_engine_halo2_rank_stayed_in_game:
		if (!game_engine_halo2_is_team_game())
			return (long)!game_engine_halo2_player_flag(second_player, _player_halo2_has_left_bit) -
				(long)!game_engine_halo2_player_flag(first_player, _player_halo2_has_left_bit);
		return 0;
	case _game_engine_halo2_rank_player_connected:
		return (long)game_engine_halo2_player_flag(second_player, _player_halo2_connected_bit) -
			(long)game_engine_halo2_player_flag(first_player, _player_halo2_connected_bit);
	case _game_engine_halo2_rank_player_has_lives:
		return (long)!game_engine_halo2_player_is_out_of_lives(second) - (long)!game_engine_halo2_player_is_out_of_lives(first);
	case _game_engine_halo2_rank_player_has_team:
		return (long)(game_engine_halo2_player_team(second_player) != NONE) - (long)(game_engine_halo2_player_team(first_player) != NONE);
	case _game_engine_halo2_rank_player_wins:
		return table ? b->rounds_won - a->rounds_won : 0;
	case _game_engine_halo2_rank_player_round_score:
		return table ? b->round_score - a->round_score : 0;
	case _game_engine_halo2_rank_player_total_score:
		return table ? b->total_score - a->total_score - a->round_score + b->round_score : 0;
	case _game_engine_halo2_rank_player_kills:
		return table ? b->kills - a->kills : 0;
	case _game_engine_halo2_rank_player_deaths:
		return table ? a->deaths - b->deaths : 0;
	case _game_engine_halo2_rank_player_assists:
		return table ? b->assists - a->assists : 0;
	case _game_engine_halo2_rank_team_has_members:
	case _game_engine_halo2_rank_team_in_play:
	case _game_engine_halo2_rank_team_wins:
	case _game_engine_halo2_rank_team_round_score:
	case _game_engine_halo2_rank_team_total_score:
	case _game_engine_halo2_rank_team_kills:
	case _game_engine_halo2_rank_team_deaths:
	case _game_engine_halo2_rank_team_assists:
	case _game_engine_halo2_rank_team_index:
		return game_engine_halo2_compare_team_criterion(game_engine_halo2_player_team(first_player),
			game_engine_halo2_player_team(second_player), criterion, break_ties_by_team_index);
	}
	return 0;
}

/* K game_engine_compare_players (@retail 0x23fb60) */
static long game_engine_halo2_compare_players(
	unsigned char const *criteria,
	long first,
	long second,
	boolean break_ties_by_team_index)
{
	long result = 0, i;

	for (i = 0; criteria[i] != _game_engine_halo2_rank_end; i++)
	{
		result = game_engine_halo2_compare_player_criterion(first, second, criteria[i], break_ties_by_team_index);
		if (result)
			break;
	}
	return result;
}

/* K scoreboard_player_is_after (@retail 0x23fbe0) */
static boolean game_engine_halo2_player_is_after(
	long first,
	long second,
	void const *context)
{
	struct game_engine_halo2_sort_context const *sort = context;

	return game_engine_halo2_compare_players(sort->criteria, first, second, sort->break_ties_by_team_index) > 0;
}

/* K scoreboard_team_is_after (@retail 0x23fc10) */
static boolean game_engine_halo2_team_is_after(
	long first,
	long second,
	void const *context)
{
	struct game_engine_halo2_sort_context const *sort = context;

	return game_engine_halo2_compare_teams(sort->criteria, (short)first, (short)second, sort->break_ties_by_team_index) > 0;
}

/* K scoreboard_get_player_rank (@retail 0x23fc40) */
static long game_engine_halo2_scoreboard_player_rank(
	long mode,
	long player_index,
	struct game_engine_halo2_standings const *standings)
{
	unsigned char const *criteria = game_engine_halo2_criteria(mode);
	long better = 0, tied = 0, i;

	for (i = 0; i < standings->player_count; i++)
	{
		long other = standings->players[i];

		if (player_index != other)
		{
			long order = game_engine_halo2_compare_players(criteria, player_index, other, FALSE);

			if (order > 0)
				better++;
			else if (order == 0)
				tied++;
			else
				break;
		}
	}
	return (tied > 0) + 2 * better;
}

/* K scoreboard_get_team_rank (@retail 0x23fd10) */
static long game_engine_halo2_scoreboard_team_rank(
	long mode,
	long team,
	struct game_engine_halo2_standings const *standings)
{
	unsigned char const *criteria = game_engine_halo2_criteria(mode);
	long better = 0, tied = 0, i;

	for (i = 0; i < standings->team_count; i++)
	{
		long other = standings->teams[i];

		if (team != other)
		{
			long order = game_engine_halo2_compare_teams(criteria, team, other, FALSE);

			if (order > 0)
				better++;
			else if (order == 0)
				tied++;
			else
				break;
		}
	}
	return (tied > 0) + 2 * better;
}

/* K game_engine_get_sole_leader (game_engine_state_queries.cpp @retail
0x15b330): the team or player leading the round alone, NONE for a tie */
static long game_engine_halo2_get_sole_leader(
	void)
{
	struct game_engine_halo2_standings standings;

	game_engine_halo2_build_standings(&standings, _game_engine_halo2_rank_current_round, FALSE);
	if (game_engine_halo2_score_has_teams())
	{
		if (standings.team_count > 0 && standings.team_ranks[0] == 0)
			return standings.teams[0];
	}
	else if (standings.player_count > 0 && standings.player_ranks[0] == 0)
		return standings.players[0];
	return NONE;
}

/* K score_player_rank and score_team_rank (game_engine_standings.cpp):
the rank of a player or team in the standings, NONE if missing */
static long game_engine_halo2_standings_rank(
	struct game_engine_halo2_standings const *standings,
	boolean teams,
	long identifier)
{
	long i;

	if (teams)
	{
		for (i = 0; i < GAME_ENGINE_HALO2_TEAM_LIMIT; i++)
		{
			if (identifier == standings->teams[i])
				return standings->team_ranks[i];
		}
	}
	else
	{
		for (i = 0; i < PLAYERS_HALO2_LIMIT; i++)
		{
			if (identifier == standings->players[i])
				return standings->player_ranks[i];
		}
	}
	return NONE;
}

static void game_engine_halo2_send_lead_event(
	long event_code,
	boolean teams,
	long identifier)
{
	struct game_engine_event_halo2 event;

	game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, event_code);
	if (teams)
		event.cause_team = identifier;
	else
		event.cause_player_index = identifier;
	game_engine_event_halo2_send(&event);
}

/* K game_engine_send_lead_events (game_engine_standings.cpp @retail
0x23fdd0): the leaders who lose or take the lead alone, then those who
come up from below first place (a rank over two is the place, the low bit
a tie); games scored in seconds don't announce a tie */
static void game_engine_halo2_send_lead_events(
	struct game_engine_halo2_standings const *previous,
	struct game_engine_halo2_standings const *current)
{
	enum { k_rank_tie_flag = 1, k_second_place_rank = 2 };
	boolean teams = game_engine_halo2_is_team_variant();
	long previous_count = teams ? previous->team_count : previous->player_count;
	long current_count = teams ? current->team_count : current->player_count;
	long engine_index = game_engine_halo2_match->engine_index;
	long i;

	for (i = 0; i < previous_count; i++)
	{
		long previous_rank = teams ? previous->team_ranks[i] : previous->player_ranks[i];
		long identifier = teams ? previous->teams[i] : previous->players[i];
		long current_rank, event_code = NONE;

		if (previous_rank / 2 > 0)
			break;
		current_rank = game_engine_halo2_standings_rank(current, teams, identifier);
		if (current_rank != NONE)
		{
			boolean current_top = current_rank < k_second_place_rank;

			if (current_top)
			{
				if ((previous_rank & k_rank_tie_flag) && current_rank != k_rank_tie_flag)
					event_code = teams ? _match_event_halo2_team_took_lead : _match_event_halo2_player_took_lead;
			}
			else
				event_code = teams ? _match_event_halo2_team_lost_lead : _match_event_halo2_player_lost_lead;
		}
		if (event_code != NONE)
			game_engine_halo2_send_lead_event(event_code, teams, identifier);
	}
	for (i = 0; i < current_count; i++)
	{
		long current_rank = teams ? current->team_ranks[i] : current->player_ranks[i];
		long identifier = teams ? current->teams[i] : current->players[i];
		long previous_rank, event_code = NONE;

		if (current_rank >= k_second_place_rank)
			break;
		previous_rank = game_engine_halo2_standings_rank(previous, teams, identifier);
		if (previous_rank != NONE && previous_rank >= k_second_place_rank)
		{
			if (current_rank == k_rank_tie_flag)
			{
				if (engine_index != GAME_ENGINE_HALO2_TYPE_ODDBALL && engine_index != GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL &&
					engine_index != GAME_ENGINE_HALO2_TYPE_TERRITORIES)
					event_code = teams ? _match_event_halo2_team_tied_lead : _match_event_halo2_player_tied_lead;
			}
			else
				event_code = teams ? _match_event_halo2_team_took_lead : _match_event_halo2_player_took_lead;
		}
		if (event_code != NONE)
			game_engine_halo2_send_lead_event(event_code, teams, identifier);
	}
}

/* K game_engine_refresh_round_leaders (@retail 0x23f6e0): the standings
rebuilt after a score change and the changes in the lead announced */
static void game_engine_halo2_refresh_round_leaders(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_engine_halo2_standings standings;

	if (game_engine_halo2_is_round_active() && (globals->flags & GAME_ENGINE_HALO2_SCORES_CHANGED))
	{
		game_engine_halo2_build_standings(&standings, _game_engine_halo2_rank_current_round, FALSE);
		if (!game_engine_halo2_distributed_client())
			game_engine_halo2_send_lead_events(&globals->previous_standings, &standings);
		memcpy(&globals->previous_standings, &standings, sizeof(standings));
		globals->flags &= ~GAME_ENGINE_HALO2_SCORES_CHANGED;
	}
}

/* ---------- private code: teams */

/* K game_engine_update_teams_with_players (@retail 0x158140), with the
game results' active teams */
static void game_engine_halo2_update_teams_with_players(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	unsigned long playing = 0, with_records = 0;
	long index;

	for (index = game_engine_halo2_next_player(NONE, TRUE); index != NONE; index = game_engine_halo2_next_player(index, TRUE))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		long team = game_engine_halo2_player_team(player);

		if (team != NONE)
		{
			with_records |= 1UL << team;
			if (!game_engine_halo2_player_flag(player, _player_halo2_has_left_bit))
				playing |= 1UL << team;
		}
	}
	if (playing != globals->playing_teams || with_records != globals->participating_teams)
	{
		globals->playing_teams = (unsigned short)playing;
		globals->participating_teams |= (unsigned short)with_records;
		game_results_halo2_mark_active_teams();
	}
}

/* K game_engine_find_supported_teams (@retail 0x157970): the bases the
game type can use (K can_use_base; every base by default) */
static void game_engine_halo2_find_supported_teams(
	void)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	unsigned short present = 0;
	long base;

	if (!game_engine_halo2_is_team_variant())
		return;
	for (base = 0; base < GAME_ENGINE_HALO2_TEAM_LIMIT; base++)
		if (!engine || !engine->can_use_base || engine->can_use_base(base))
			present |= (unsigned short)(1 << base);
	game_engine_halo2_match->present_bases = present;
}

/* K game_engine_choose_teams (@retail 0x157790): every team a player of
the roster picked, then more in order up to the team limit and the bases */
static void game_engine_halo2_choose_teams(
	void)
{
	struct main_halo2_current_game *game = game_engine_halo2_game();
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct session_player_halo2 const *players =
		(struct session_player_halo2 const *)((unsigned char const *)&game->options + GAME_ENGINE_HALO2_OPTIONS_PLAYERS_OFFSET);
	unsigned short teams = 0;
	long count = 0, maximum, present = 0, i;

	for (i = 0; i < PLAYERS_HALO2_LIMIT; i++)
	{
		if (players[i].active)
		{
			short team = (short)(signed char)players[i].team_index;

			if (team != NONE && !(teams & (1 << team)))
			{
				teams |= (unsigned short)(1 << team);
				count++;
			}
		}
	}
	maximum = variant->team_limit ? variant->team_limit : GAME_ENGINE_HALO2_TEAM_LIMIT;
	for (i = 0; i < GAME_ENGINE_HALO2_TEAM_LIMIT; i++)
		if (globals->present_bases & (1 << i))
			present++;
	if (maximum > present)
		maximum = present;
	if (count > 0 && count < maximum)
	{
		for (i = 0; i < GAME_ENGINE_HALO2_TEAM_LIMIT; i++)
		{
			if (!(teams & (1 << i)))
			{
				teams |= (unsigned short)(1 << i);
				if (++count == maximum)
					break;
			}
		}
	}
	globals->chosen_teams = teams;
}

/* K game_engine_assign_team_designators (@retail 0x157670): a free base
for each chosen team, from the game type's first team (K get_first_team,
team zero for NONE). (K players_reapply_configurations comes with the
players' configurations) */
void game_engine_halo2_assign_team_designators(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	long team = engine && engine->get_first_team ? engine->get_first_team() : NONE, count;

	team = team == NONE ? 0 : team;

	globals->assigned_bases = 0;
	globals->selectable_teams = 0;
	memset(globals->team_designators, 0xFF, sizeof(globals->team_designators));
	for (count = 0; count < GAME_ENGINE_HALO2_TEAM_LIMIT; count++, team++)
	{
		if (team == GAME_ENGINE_HALO2_TEAM_LIMIT)
			team = 0;
		if (globals->chosen_teams & (1 << team))
		{
			long i;

			for (i = 0; i < GAME_ENGINE_HALO2_TEAM_DESIGNATOR_COUNT; i++)
				if ((globals->present_bases & (1 << i)) && !(globals->assigned_bases & (1 << i)))
					break;
			if (i != GAME_ENGINE_HALO2_TEAM_DESIGNATOR_COUNT)
			{
				globals->assigned_bases |= (unsigned short)(1 << i);
				globals->selectable_teams |= (unsigned short)(1 << team);
				globals->team_designators[i] = (short)team;
			}
		}
	}
}

/* K game_engine_refresh_teams (@retail 0x1579f0) */
static void game_engine_halo2_refresh_teams(
	void)
{
	if (game_engine_halo2_distributed_client() || !game_engine_halo2_is_team_variant())
		return;
	if (game_engine_halo2_match->chosen_teams == 0)
		game_engine_halo2_choose_teams();
	game_engine_halo2_assign_team_designators();
	game_engine_halo2_update_teams_with_players();
}

/* ---------- private code: rounds */

/* K game_engine_reset_player_life_timers (@retail 0x157a80) */
static void game_engine_halo2_reset_player_life_timers(
	void)
{
	long index;

	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 *player = player_halo2_get(index);

		player->dead_ticks = 0;
		player->alive_ticks = NONE;
	}
}

/* K game_engine_reset_respawn_times (@retail 0x15dc40) */
static void game_engine_halo2_reset_respawn_times(
	void)
{
	long index;

	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		player_halo2_get(index)->respawn_ticks = 0;
		game_engine_halo2_match->players[index & 0xFFFF].has_death_marker = FALSE;
	}
}

/* K game_engine_bank_round_scores (@retail 0x15dd10) */
static void game_engine_halo2_bank_round_scores(
	void)
{
	game_engine_halo2_accumulate_round_scores(&game_engine_halo2_match->statborg);
	game_engine_halo2_match->flags |= GAME_ENGINE_HALO2_SCORES_CHANGED;
}

/* K game_engine_request_round_state (@retail 0x15fe50) */
static void game_engine_halo2_request_round_state(
	long round_state)
{
	if (!game_engine_halo2_distributed_client())
		game_engine_halo2_match->requested_round_state = round_state;
}

/* K game_engine_request_round_end (@retail 0x15b980): announced unless
the whole game is ending (K's skip_event is always false from its one
caller, game_engine_win_round) */
static void game_engine_halo2_request_round_end(
	void)
{
	struct main_halo2_current_game *game = game_engine_halo2_game();

	if (game_engine_halo2_distributed_client())
		return;
	game_engine_halo2_match->requested_round_state = _game_engine_halo2_round_ended;
	if (!game->finish_countdown_started)
	{
		struct game_engine_event_halo2 event;

		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, _match_event_halo2_round_end);
		game_engine_event_halo2_send(&event);
	}
}

/* K game_engine_finish_game (@retail 0x15ba00) */
static void game_engine_halo2_finish_game(
	void)
{
	struct main_halo2_current_game *game = game_engine_halo2_game();

	if (!game->finish_countdown_started && !game_engine_halo2_distributed_client())
		game_engine_halo2_finish_countdown_start();
}

/* K game_engine_win_round (@retail 0x15b3a0): the round's winner credited
(NONE a draw); the round and win limits, or finish_game, end the game */
void game_engine_halo2_win_round(
	long player_or_team,
	boolean finish_game)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct main_halo2_current_game *game = game_engine_halo2_game();
	long wins = 0, limit_kind;
	short round_index = globals->current_round_index;

	if (player_or_team != NONE)
	{
		if (game_engine_halo2_is_team_variant())
		{
			long index;

			game_engine_halo2_add_team_statistic(player_or_team, &globals->statborg, _game_engine_halo2_rounds_won_field,
				_game_statistic_halo2_rounds_won, 1);
			for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
			{
				if (game_engine_halo2_player_team(player_halo2_get(index)) == player_or_team)
				{
					short *rounds_won = &globals->statborg.players[index & 0xFFFF].rounds_won;

					*rounds_won = game_engine_halo2_clamp_statistic(*rounds_won + 1);
					/* K game_results_set_player_counter */
					game_results_halo2_set_statistic(index & 0xFFFF, NONE, _game_statistic_halo2_rounds_won, *rounds_won);
				}
			}
			wins = globals->statborg.teams[player_or_team].rounds_won;
		}
		else if (player_halo2_get(player_or_team))
		{
			game_engine_halo2_add_player_statistic(player_or_team, _game_statistic_halo2_rounds_won, &globals->statborg,
				_game_engine_halo2_rounds_won_field, 1, FALSE);
			wins = globals->statborg.players[player_or_team & 0xFFFF].rounds_won;
		}
	}
	limit_kind = variant->round_limit;
	if ((limit_kind == _game_engine_halo2_single_round && round_index >= 0) ||
		(limit_kind == _game_engine_halo2_play_two_rounds && round_index >= 1) ||
		(limit_kind == _game_engine_halo2_play_four_rounds && round_index >= 3) ||
		(limit_kind == _game_engine_halo2_play_six_rounds && round_index >= 5) ||
		(limit_kind == _game_engine_halo2_first_to_two_rounds && player_or_team != NONE && wins >= 2) ||
		(limit_kind == _game_engine_halo2_first_to_three_rounds && player_or_team != NONE && wins >= 3) ||
		(limit_kind == _game_engine_halo2_first_to_four_rounds && player_or_team != NONE && wins >= 4))
	{
		finish_game = TRUE;
	}
	if (round_index >= GAME_ENGINE_HALO2_LAST_ROUND_INDEX || finish_game)
	{
		if (!game_engine_halo2_distributed_client())
			globals->requested_round_state = _game_engine_halo2_round_ended;
		if (!game->finish_countdown_started && !game_engine_halo2_distributed_client())
			game_engine_halo2_finish_countdown_start();
	}
	else
		game_engine_halo2_request_round_end();
	globals->flags |= GAME_ENGINE_HALO2_SCORES_CHANGED;
}

/* K game_engine_add_team_score (@retail 0x15b650): add, or the team's
lowest or highest player, with the change in the game results' flag,
ball or bomb counter; a rise to the score to win wins the round */
static void game_engine_halo2_add_team_score(
	long team,
	long delta)
{
	struct statborg_halo2 *statborg = &game_engine_halo2_match->statborg;
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	long old_score = statborg->teams[team].round_score;
	long score;
	boolean first = TRUE;

	if (variant->team_scoring == _game_engine_halo2_add_team_points)
		score = old_score + delta;
	else
	{
		long index;

		score = 0;
		for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
		{
			if (game_engine_halo2_player_team(player_halo2_get(index)) == team)
			{
				long current = statborg->players[index & 0xFFFF].round_score;

				if (first)
				{
					score = current;
					first = FALSE;
				}
				else if (variant->team_scoring == _game_engine_halo2_team_score_lowest && score > current)
					score = current;
				else if (variant->team_scoring == _game_engine_halo2_team_score_highest && score <= current)
					score = current;
			}
		}
		/* (K starts at k_lowest_score: no teammate leaves it there, below any old score) */
		if (first || score <= old_score)
			return;
	}
	if (score != old_score)
	{
		game_engine_halo2_add_team_statistic(team, statborg, _game_engine_halo2_round_score_field, NONE, (short)(score - old_score));
		/* K: the change, uncapped, to the flag, ball or bomb counter in the
		game results (K k_flag_points_stat, k_ball_points_stat, k_assault_points_stat) */
		switch (game_engine_halo2_match->engine_index)
		{
		case GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG:
			game_results_halo2_add_statistic(NONE, team, _game_statistic_halo2_flag_scores, score - old_score);
			break;
		case GAME_ENGINE_HALO2_TYPE_ODDBALL:
			game_results_halo2_add_statistic(NONE, team, _game_statistic_halo2_time_with_ball, score - old_score);
			break;
		case GAME_ENGINE_HALO2_TYPE_ASSAULT:
			game_results_halo2_add_statistic(NONE, team, _game_statistic_halo2_bomb_scores, score - old_score);
			break;
		}
	}
	if (score > old_score && variant->score_limit && score >= variant->score_limit)
		game_engine_halo2_win_round(team, FALSE);
}

/* K game_engine_add_player_score (@retail 0x15b7c0): only in an active
round; a team game adds to the team, a lone player's score to win wins */
boolean game_engine_halo2_add_player_score(
	long delta,
	long player_index)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct player_halo2 const *player;
	short *score;

	if (!game_engine_halo2_get() || globals->round_state != _game_engine_halo2_round_active ||
		(!game_engine_halo2_distributed_client() && globals->requested_round_state != _game_engine_halo2_round_active) ||
		player_index == NONE)
	{
		return FALSE;
	}
	player = game_engine_halo2_player_at(player_index);
	score = &globals->statborg.players[player_index & 0xFFFF].round_score;
	*score = game_engine_halo2_clamp_statistic(*score + (short)delta);
	if (game_engine_halo2_is_team_variant() && game_engine_halo2_player_team(player) != NONE)
		game_engine_halo2_add_team_score(game_engine_halo2_player_team(player), delta);
	else if (!game_engine_halo2_is_team_variant() && delta > 0 && variant->score_limit && *score >= variant->score_limit)
		game_engine_halo2_win_round(player_index, FALSE);
	globals->flags |= GAME_ENGINE_HALO2_SCORES_CHANGED;
	return TRUE;
}

/* K game_engine_round_ticks_remaining (game_engine_round_clock.cpp
@retail 0x162470), with the overtime's announcement */
static long game_engine_halo2_round_ticks_remaining(
	boolean announce_changes)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	long elapsed = game_engine_halo2_game_time() - game_engine_halo2_match->round_start_time;
	long time_left, unadjusted;

	if (elapsed < 0)
		elapsed = 0;
	time_left = game_engine_halo2_ticks_per_second() * variant->round_time_limit - elapsed;
	if (time_left < 0)
		time_left = 0;
	unadjusted = time_left;
	if (engine && engine->get_round_ticks_remaining)
		time_left = engine->get_round_ticks_remaining(time_left, announce_changes, TRUE);
	if (announce_changes)
	{
		/* the clock's change (overtime) announced once */
		if (time_left != unadjusted)
		{
			if (!game_engine_halo2_clock_change_announced)
			{
				struct game_engine_event_halo2 event;

				game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, _match_event_halo2_round_clock_adjusted);
				game_engine_event_halo2_send(&event);
				game_engine_halo2_clock_change_announced = TRUE;
			}
		}
		else
			game_engine_halo2_clock_change_announced = FALSE;
	}
	return time_left;
}

/* K game_engine_update_round_clock (@retail 0x15be20): a timed round's
seconds left, with the warnings at 30, 15 and 5 minutes, a minute, 30 and
10 seconds, and its end at zero; an untimed round's seconds played */
static void game_engine_halo2_update_round_clock(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();

	if (!game_engine_halo2_is_round_active() || game_engine_halo2_distributed_client())
		return;
	if (variant->round_time_limit)
	{
		long ticks = game_engine_halo2_round_ticks_remaining(TRUE);
		long seconds = (long)((real)ticks * game_engine_halo2_seconds_per_tick());

		if (seconds != globals->round_time)
		{
			long subtype = NONE;

			globals->round_time = (short)seconds;
			switch (seconds)
			{
			case 1800: subtype = _match_event_halo2_thirty_minutes; break;
			case 900: subtype = _match_event_halo2_fifteen_minutes; break;
			case 300: subtype = _match_event_halo2_five_minutes; break;
			case 60: subtype = _match_event_halo2_one_minute; break;
			case 30: subtype = _match_event_halo2_thirty_seconds; break;
			case 10: subtype = _match_event_halo2_ten_seconds; break;
			}
			if (subtype != NONE)
			{
				struct game_engine_event_halo2 event;

				game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, subtype);
				game_engine_event_halo2_send(&event);
			}
		}
		if (ticks <= 0)
		{
			struct game_engine_event_halo2 event;

			game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, _match_event_halo2_time_up);
			game_engine_event_halo2_send(&event);
			game_engine_halo2_win_round(game_engine_halo2_get_sole_leader(), FALSE);
		}
	}
	else
	{
		long ticks = game_engine_halo2_game_time() - globals->round_start_time;
		long seconds;

		if (ticks < 0)
			ticks = 0;
		seconds = (long)((real)ticks * game_engine_halo2_seconds_per_tick());
		if (seconds > GAME_ENGINE_HALO2_VARIANT_MAX_SECONDS)
			seconds = GAME_ENGINE_HALO2_VARIANT_MAX_SECONDS;
		if (seconds != globals->round_time)
			globals->round_time = (short)seconds;
	}
}

/* K game_engine_prepare_round (@retail 0x157ae0). (The map's cleanup from
the second round, K game_engine_clear_map_for_round, and the results'
lock come with them) */
static void game_engine_halo2_prepare_round(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();

	if (!game_engine_halo2_get())
		return;
	memset(&globals->previous_standings, 0, sizeof(globals->previous_standings));
	globals->round_time = (short)variant->round_time_limit;
	if (!game_engine_halo2_distributed_client())
	{
		game_engine_halo2_reset_respawn_times();
		game_engine_items_halo2_start((short)globals->engine_index);
		game_engine_halo2_accumulate_round_scores(&globals->statborg);
		globals->flags |= GAME_ENGINE_HALO2_SCORES_CHANGED;
	}
	game_engine_halo2_reset_player_life_timers();
	if (game_engine_halo2_get()->prepare_round)
		game_engine_halo2_get()->prepare_round();
}

/* K game_engine_on_round_state_changed (@retail 0x15cba0): King of the
Hill prepares its round again at the start. (The map's cleanup on waiting
comes with the cleanup) */
static void game_engine_halo2_on_round_state_changed(
	long round_state)
{
	if (round_state == _game_engine_halo2_round_active)
	{
		game_engine_halo2_match->round_start_time = game_engine_halo2_game_time();
		game_engine_halo2_reset_player_life_timers();
		if (game_engine_halo2_get() && game_engine_halo2_get()->type == GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL &&
			game_engine_halo2_get()->prepare_round)
		{
			game_engine_halo2_get()->prepare_round();
		}
	}
}

/* K game_engine_apply_round_state (multiplayer_match_transitions.cpp
@retail 0x15c550) */
static void game_engine_halo2_apply_round_state(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	long requested = globals->requested_round_state;

	if (requested == globals->round_state)
		return;
	switch (requested)
	{
	case _game_engine_halo2_round_waiting:
		globals->current_round_index++;
		globals->round_transition_ticks = game_engine_halo2_ticks_per_second();
		break;
	case _game_engine_halo2_round_ended:
		globals->statborg.valid = FALSE;
		globals->round_transition_ticks = game_engine_halo2_ticks_per_second() * GAME_ENGINE_HALO2_ROUND_RESULTS_SECONDS;
		break;
	case _game_engine_halo2_round_active:
		game_engine_halo2_prepare_round();
		globals->statborg.valid = TRUE;
		globals->round_start_time = game_engine_halo2_game_time();
		if (!game_engine_halo2_distributed_client())
		{
			long index;

			for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
			{
				struct player_halo2 *player = player_halo2_get(index);

				player->remaining_life_count = (short)(variant->starting_lives ? variant->starting_lives : NONE);
				player->flags |= 1U << _player_halo2_initial_spawn_bit;
			}
		}
		break;
	}
	game_engine_halo2_on_round_state_changed(globals->requested_round_state);
	/* K: the game type sees the request before the new state is kept */
	if (game_engine_halo2_get() && game_engine_halo2_get()->on_round_state_changed)
		game_engine_halo2_get()->on_round_state_changed(globals->requested_round_state);
	globals->round_state = (short)globals->requested_round_state;
}

/* K game_engine_count_sides (@retail 0x158ab0) */
static long game_engine_halo2_count_sides(
	void)
{
	long count = 0;

	if (game_engine_halo2_is_team_variant())
	{
		long team;

		for (team = 0; team < GAME_ENGINE_HALO2_TEAM_LIMIT; team++)
			if (game_engine_halo2_team_has_participated(team))
				count++;
	}
	else
	{
		long index;

		for (index = game_engine_halo2_next_player(NONE, TRUE); index != NONE; index = game_engine_halo2_next_player(index, TRUE))
			count++;
	}
	return count;
}

/* K game_engine_count_teams_still_in_play (@retail 0x158c00) */
static void game_engine_halo2_count_teams_still_in_play(
	long *last_player_index,
	long *active_count,
	long *team_count)
{
	unsigned long active_teams = 0, teams = 0;
	long index;

	*active_count = 0;
	*team_count = 0;
	for (index = game_engine_halo2_next_player(NONE, TRUE); index != NONE; index = game_engine_halo2_next_player(index, TRUE))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		long team = game_engine_halo2_player_team(player);

		if (!game_engine_halo2_player_flag(player, _player_halo2_has_left_bit) && team >= 0 && team < 32)
		{
			unsigned long bit = 1UL << team;

			if (!(teams & bit))
			{
				teams |= bit;
				(*team_count)++;
			}
			if (game_engine_halo2_player_is_in_play(index) ||
				!(player->flags & ((1U << _player_halo2_connected_bit) | (1U << _player_halo2_has_left_bit))))
			{
				*last_player_index = index;
				if (!(active_teams & bit))
				{
					active_teams |= bit;
					(*active_count)++;
				}
			}
		}
	}
}

/* K game_engine_find_last_side_in_play (@retail 0x158d20). (The one-sided
flag or bomb game's defenders come with CTF and Assault) */
static boolean game_engine_halo2_find_last_side_in_play(
	long *winner,
	boolean *few_teams)
{
	long player_index = NONE, active_count, team_count, total;
	boolean result;

	*few_teams = FALSE;
	if (!game_engine_halo2_get())
		return FALSE;
	total = (short)game_engine_halo2_count_sides();
	game_engine_halo2_count_teams_still_in_play(&player_index, &active_count, &team_count);
	if (total > 1)
	{
		result = active_count < 2;
		*few_teams = team_count < 2;
	}
	else
	{
		result = active_count <= 0;
		*few_teams = team_count <= 0;
	}
	if (result && active_count == 1 && player_index != NONE)
		*winner = game_engine_halo2_is_team_game() ? game_engine_halo2_player_team(player_halo2_get(player_index)) : player_index;
	return result;
}

/* K game_engine_check_round_survivors (@retail 0x15ba20) */
static void game_engine_halo2_check_round_survivors(
	void)
{
	long winner = NONE;
	boolean few_teams = FALSE;

	if (game_engine_halo2_is_round_active() && game_engine_halo2_find_last_side_in_play(&winner, &few_teams))
		game_engine_halo2_win_round(winner, few_teams);
}

/* K game_engine_set_player_count_flags (@retail 0x158e20) */
static void game_engine_halo2_set_player_count_flags(
	void)
{
	long count = 0, index;

	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
		count++;
	if (count > 6)
		game_engine_halo2_match->flags |= GAME_ENGINE_HALO2_AT_LEAST_SEVEN;
	if (count >= 5)
		game_engine_halo2_match->flags |= GAME_ENGINE_HALO2_AT_LEAST_FIVE;
	if (count >= 9)
		game_engine_halo2_match->flags |= GAME_ENGINE_HALO2_AT_LEAST_NINE;
}

/* K game_engine_update_player_timers (@retail 0x15bb20), the parts that
run on every machine: spawn protection, the seat timer and the dead and
alive timers. (The seconds alive go to the game results; the scoreboard's
opening on the local controller comes with the scoreboard) */
static void game_engine_halo2_update_player_timers(
	long player_index)
{
	struct player_halo2 *player = player_halo2_get(player_index);

	if (player->spawn_protection_ticks > 0)
		player->spawn_protection_ticks--;
	if (player->unit_index != NONE)
	{
		struct unit_halo2 const *unit = unit_halo2_get(player->unit_index);

		if (unit && unit->object.parent_index != NONE && unit->parent_seat_index != NONE)
		{
			if (player->seat_ticks == (unsigned char)NONE)
				player->seat_ticks = (unsigned char)(game_engine_halo2_ticks_per_second() * 2);
			else if (player->seat_ticks > 0)
				player->seat_ticks--;
		}
		else
			player->seat_ticks = (unsigned char)NONE;
		if (player->dead_ticks != (unsigned char)NONE && game_engine_halo2_distributed_client())
			player->spawn_count++;
		player->dead_ticks = (unsigned char)NONE;
		if (player->alive_ticks == NONE)
		{
			player->alive_ticks = 0;
			if (!game_engine_halo2_distributed_client())
				player->betrayer_player_index = NONE;
		}
		else if (player->alive_ticks < 0x7F)
			player->alive_ticks++;
	}
	else
	{
		if (player->dead_ticks == (unsigned char)NONE)
			player->dead_ticks = (unsigned char)game_engine_halo2_ticks_per_second();
		else if (player->dead_ticks > 0)
			player->dead_ticks--;
		player->alive_ticks = NONE;
	}
}

/* K player_join_team_respawn (@retail 0x15d6c0): the shortest friendly
countdown of at least minimum, the maximum if none is shorter */
static void game_engine_halo2_player_join_team_respawn(
	long player_index,
	long maximum,
	long minimum)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	struct player_halo2 *player = player_halo2_get(player_index);
	long index;

	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 const *other = player_halo2_get(index);
		boolean hostile = engine->teams_are_hostile ? engine->teams_are_hostile(game_engine_halo2_player_team(other),
			game_engine_halo2_player_team(player)) : game_engine_halo2_player_team(other) != game_engine_halo2_player_team(player);

		if (other->respawn_ticks > 0 && !hostile && other->respawn_ticks >= minimum && other->respawn_ticks < maximum)
			maximum = other->respawn_ticks;
	}
	player->respawn_ticks = maximum;
}

/* K game_engine_player_death (@retail 0x15ce70): the respawn countdown,
the lives, the death marker, the kill's award, then the game type's
scoring, with the death's announcement, the kill bonus's and the medals */
static void game_engine_halo2_player_death(
	long attacker_index,
	long victim_index,
	boolean kill_uncredited,
	unsigned char damage)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct main_halo2_current_game *game = game_engine_halo2_game();
	struct player_halo2 *victim;
	struct game_engine_halo2_player_state *marker_state;
	long kill_award = NONE, damage_type, damage_modifier, interval, minimum, penalty, delay, total, mode, now;
	long subtype = NONE;
	boolean melee;

	if (!engine)
		return;
	victim = player_halo2_get(victim_index);
	damage_type = damage & GAME_ENGINE_HALO2_DAMAGE_REPORTING_MASK;
	damage_modifier = damage >> GAME_ENGINE_HALO2_DAMAGE_MODIFIER_SHIFT;
	melee = damage_type == _game_engine_halo2_damage_melee_ordinary || damage_type == _game_engine_halo2_damage_melee_1a ||
		damage_type == _game_engine_halo2_damage_melee_18 || damage_type == _game_engine_halo2_damage_melee_17 ||
		damage_type == _game_engine_halo2_damage_melee_battery_drain;
	now = game_engine_halo2_game_time() - globals->round_start_time;
	victim->death_round_ticks = now > 0 ? now : 0;
	if (attacker_index != NONE)
	{
		struct player_halo2 *attacker = player_halo2_get(attacker_index);
		boolean are_enemies = game_engine_halo2_is_opposing_team(game_engine_halo2_player_team(attacker),
			game_engine_halo2_player_team(victim));

		if (attacker_index == victim_index)
			victim->respawn_penalty_ticks += game_engine_halo2_seconds_to_ticks((real)variant->suicide_penalty_time);
		else if (!are_enemies && !victim->respawn_ticks)
			attacker->respawn_penalty_ticks += game_engine_halo2_seconds_to_ticks((real)variant->betrayal_penalty_time);
	}
	if (game->options.game_mode == _main_halo2_game_mode_multiplayer && !game_engine_halo2_distributed_client() &&
		game_engine_halo2_is_round_active() && victim->remaining_life_count != NONE)
	{
		victim->remaining_life_count = (short)(victim->remaining_life_count - 1 > 0 ? victim->remaining_life_count - 1 : 0);
	}
	marker_state = &globals->players[(short)victim_index];
	interval = game_engine_halo2_seconds_to_ticks((real)variant->respawn_time);
	minimum = game_engine_halo2_seconds_to_ticks(GAME_ENGINE_HALO2_MINIMUM_RESPAWN_SECONDS);
	penalty = victim->respawn_penalty_ticks;
	delay = penalty > minimum ? penalty : minimum;
	total = penalty + interval > minimum ? penalty + interval : minimum;
	mode = game_engine_halo2_is_team_variant() ? variant->team_respawn_mode : _game_engine_halo2_individual_respawn;
	switch (mode)
	{
	case _game_engine_halo2_respawn_with_teammate:
		game_engine_halo2_player_join_team_respawn(victim_index, total, delay);
		break;
	case _game_engine_halo2_respawn_in_waves:
	{
		long next;

		now = now > 0 ? now : 0;
		next = interval > 0 ? (now / interval + 1) * interval : now + delay;
		while (interval > 0 && next < now + delay)
			next += interval;
		victim->respawn_ticks = next - now;
		break;
	}
	case _game_engine_halo2_individual_respawn:
		victim->respawn_ticks = total;
		break;
	}
	victim->respawn_penalty_ticks = 0;
	if (victim->unit_index != NONE)
	{
		struct object_marker_halo2 marker;

		marker_state->has_death_marker = TRUE;
		object_halo2_find_markers(victim->unit_index, string_id_halo2_resolve(_halo2_marker_head), &marker, 1);
		marker_state->death_position = marker.matrix.position;
	}
	else
	{
		marker_state->has_death_marker = FALSE;
		marker_state->death_position.x = 0.0f;
		marker_state->death_position.y = 0.0f;
		marker_state->death_position.z = GAME_ENGINE_HALO2_INVALID_DEATH_HEIGHT;
	}
	marker_state->death_marker_duration_ticks = (short)victim->respawn_ticks;
	marker_state->death_marker_remaining_ticks = (short)victim->respawn_ticks;
	/* the general announcement and the game type's award */
	if (damage_type != _game_engine_halo2_damage_blocked_teleporter)
	{
		if (game_engine_halo2_player_flag(victim, _player_halo2_has_left_bit))
			subtype = _match_event_halo2_left;
		else if (attacker_index == NONE)
		{
			if (damage_type == _game_engine_halo2_damage_fatal_fall)
				subtype = _match_event_halo2_fatal_fall;
			else if (damage_type != _game_engine_halo2_damage_bomb_blast)
				subtype = _match_event_halo2_no_attacker;
		}
		else if (attacker_index == victim_index)
			subtype = damage_type == _game_engine_halo2_damage_fatal_fall ? _match_event_halo2_fatal_fall :
				_match_event_halo2_suicide;
		else if (kill_uncredited)
			subtype = _match_event_halo2_betrayal;
		else
		{
			if (melee)
			{
				kill_award = _game_engine_halo2_kill_award_melee;
				subtype = damage_modifier == _game_engine_halo2_modifier_stealth_or_stuck ? _match_event_halo2_stealth :
					_match_event_halo2_melee;
			}
			else if (damage_type == _game_engine_halo2_damage_collision || damage_modifier == _game_engine_halo2_modifier_collision)
			{
				subtype = _match_event_halo2_collision;
				kill_award = _game_engine_halo2_kill_award_collision;
			}
			else if (damage_type == _game_engine_halo2_damage_sticky && damage_modifier == _game_engine_halo2_modifier_stealth_or_stuck)
			{
				subtype = _match_event_halo2_stuck;
				kill_award = _game_engine_halo2_kill_award_stuck;
			}
			else
				subtype = damage_type == _game_engine_halo2_damage_sniper_medal_first ||
					damage_type == _game_engine_halo2_damage_sniper_medal_second ? _match_event_halo2_sniper_kill :
					_match_event_halo2_kill;
			if (damage_modifier == _game_engine_halo2_modifier_headshot)
				kill_award = _game_engine_halo2_kill_award_headshot;
		}
	}
	/* the game type may replace it (K c_game_engine::get_kill_event @retail 0x24dd90: NONE) */
	if (engine->get_kill_event)
	{
		long override_subtype = engine->get_kill_event(attacker_index, victim_index, kill_uncredited);

		if (override_subtype != NONE)
			subtype = override_subtype;
	}
	if (subtype != NONE)
	{
		struct game_engine_event_halo2 event;

		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, subtype);
		if (attacker_index != NONE)
			game_engine_event_halo2_set_cause_player(&event, attacker_index);
		game_engine_event_halo2_set_effect_player(&event, victim_index);
		game_engine_event_halo2_send(&event);
	}
	if (attacker_index != NONE && attacker_index != victim_index && !kill_uncredited)
	{
		long attacker_slot = attacker_index & 0xFFFF;
		long chain = globals->statborg.players[attacker_slot].rapid_kill_chain;
		long streak = globals->statborg.players[attacker_slot].kills_this_life;
		long victim_streak = globals->statborg.players[victim_index & 0xFFFF].kills_this_life;
		long bonus_message = NONE;

		/* the medals for rapid kills, kills in one life and the way of the kill */
		game_results_halo2_kill_medals(attacker_slot, chain, streak, damage_type, damage_modifier, melee);
		/* a chain before a streak for the extra announcement */
		if (chain >= 7)
			bonus_message = _game_engine_halo2_bonus_chain_7, kill_award = _game_engine_halo2_kill_award_chain_7;
		else if (chain == 6)
			bonus_message = _game_engine_halo2_bonus_chain_6, kill_award = _game_engine_halo2_kill_award_chain_6;
		else if (chain == 5)
			bonus_message = _game_engine_halo2_bonus_chain_5, kill_award = _game_engine_halo2_kill_award_chain_5;
		else if (chain == 4)
			bonus_message = _game_engine_halo2_bonus_chain_4, kill_award = _game_engine_halo2_kill_award_chain_4;
		else if (chain == 3)
			bonus_message = _game_engine_halo2_bonus_chain_3, kill_award = _game_engine_halo2_kill_award_chain_3;
		else if (chain == 2)
			bonus_message = _game_engine_halo2_bonus_chain_2, kill_award = _game_engine_halo2_kill_award_chain_2;
		else if (streak == 5)
			bonus_message = _game_engine_halo2_bonus_streak_5, kill_award = _game_engine_halo2_kill_award_streak_5;
		else if (streak == 10)
			bonus_message = _game_engine_halo2_bonus_streak_10, kill_award = _game_engine_halo2_kill_award_streak_10;
		else if (streak == 15)
			bonus_message = _game_engine_halo2_bonus_streak_15, kill_award = _game_engine_halo2_kill_award_streak_15;
		else if (streak == 20)
			bonus_message = _game_engine_halo2_bonus_streak_20, kill_award = _game_engine_halo2_kill_award_streak_20;
		else if (streak > 20 && streak % 5 == 0)
			bonus_message = _game_engine_halo2_bonus_extended_streak, kill_award = _game_engine_halo2_kill_award_extended_streak;
		/* ending a streak of five or more, with no award */
		else if (victim_streak >= 5)
			bonus_message = _game_engine_halo2_bonus_end_streak;
		if (bonus_message != NONE)
		{
			struct game_engine_event_halo2 event;

			game_engine_event_halo2_initialize(&event, _game_event_halo2_group_kill_bonus, bonus_message);
			game_engine_event_halo2_set_cause_player(&event, attacker_index);
			game_engine_event_halo2_set_effect_player(&event, victim_index);
			game_engine_event_halo2_send(&event);
		}
	}
	if (engine->on_player_kill)
		engine->on_player_kill(attacker_index, victim_index, kill_uncredited, kill_award);
}

/* ---------- private code: Slayer (K c_kill_scoring_engine) */

/* K c_kill_scoring_engine::set_up_for_map (slayer_player_targets.cpp
@retail 0x2bbf50): Slayer's four words cleared */
static boolean game_engine_halo2_slayer_set_up_for_map(
	void)
{
	memset(game_engine_halo2_match->game_type_state, 0, 0x10);
	return TRUE;
}

/* K c_kill_scoring_engine::on_player_joined (@retail 0x2bbf70): no target */
static void game_engine_halo2_slayer_on_player_joined(
	long player_index)
{
	player_halo2_get(player_index)->game_type_state = NONE;
}

/* K c_kill_scoring_engine::on_player_kill (game_engine_defaults.cpp
@retail 0x2bc000): a credited kill +1; an uncredited one -1 (a suicide only
with the suicide penalty); the death penalty; the bonus points */
static void game_engine_halo2_slayer_on_player_kill(
	long killer,
	long victim,
	boolean kill_uncredited,
	long kill_award)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	unsigned long flags = variant->settings.engine_flags;

	if (game_engine_halo2_distributed_client())
		return;
	if (killer != NONE && !game_engine_halo2_player_flag(game_engine_halo2_player_at(victim), _player_halo2_has_left_bit))
	{
		if (!kill_uncredited)
			game_engine_halo2_add_player_score(1, killer);
		else if (victim != killer || (flags & GAME_ENGINE_HALO2_SLAYER_SUICIDE_PENALTY_FLAG))
			game_engine_halo2_add_player_score(GAME_ENGINE_HALO2_SLAYER_POINT_PENALTY, killer);
	}
	if (flags & GAME_ENGINE_HALO2_SLAYER_DEATH_PENALTY_FLAG)
		game_engine_halo2_add_player_score(GAME_ENGINE_HALO2_SLAYER_POINT_PENALTY, victim);
	if (flags & GAME_ENGINE_HALO2_SLAYER_BONUS_POINTS_FLAG)
	{
		long bonus_points = 0;

		if (kill_award != NONE && kill_award >= 0 && kill_award <= GAME_ENGINE_HALO2_LAST_BONUS_AWARD)
			bonus_points = 1;
		if (killer != NONE && killer != victim && !kill_uncredited)
		{
			long excluded_team = game_engine_halo2_is_team_game() ? game_engine_halo2_player_team(game_engine_halo2_player_at(killer)) : NONE;

			if (game_engine_halo2_get_player_rank(victim, excluded_team, _game_engine_halo2_rank_current_round) / 2 == 0)
				bonus_points++;
		}
		game_engine_halo2_add_player_score(bonus_points, killer);
	}
}

/* ---------- public code */

/* K game_engine_state_allocate (@retail 0x157450): the block, no game
type; the spawn influences' settings cleared */
void game_engine_halo2_state_allocate(
	void)
{
	struct game_engine_halo2_globals *match =
		game_state_halo2_reserve_block("unknown", "unknown", GAME_ENGINE_HALO2_GLOBALS_SIZE);

	game_engine_halo2_match = match;
	main_halo2_storage.match = match;
	spawn_influences_halo2_clear();
	if (match)
	{
		memset(match, 0, sizeof(*match));
		match->engine_index = NONE;
	}
}

/* K game_engine_set_up_for_map (@retail 0x1574c0), with the event sounds'
queue (the teleporters come with them) */
void game_engine_halo2_set_up_for_map(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct game_engine_halo2_type const *engine;
	long i;

	if (!globals)
		return;
	memset(globals, 0, sizeof(*globals));
	globals->engine_index = variant ? variant->engine_type : NONE;
	globals->globals_entity_index = NONE;
	globals->statborg_entity_index = NONE;
	for (i = 0; i < PLAYERS_HALO2_LIMIT; i++)
		globals->player_entity_indices[i] = NONE;
	memset(globals->team_designators, 0xFF, sizeof(globals->team_designators));
	game_engine_halo2_finish_started_time = NONE;
	game_engine_halo2_clock_change_announced = FALSE;
	if (game_engine_halo2_get())
	{
		struct globals_halo2 *tags = globals_halo2_get();
		unsigned char const *multiplayer = tags && tags->multiplayer_globals_tag_index != NONE ?
			tag_get(MULTIPLAYER_GLOBALS_HALO2_TAG, tags->multiplayer_globals_tag_index) : NULL;

		/* a map without the multiplayer globals' runtime block can't start a match */
		if (!multiplayer || !((struct tag_block_halo2 const *)(multiplayer + 0x8))->count)
			globals->engine_index = GAME_ENGINE_HALO2_TYPE_INACTIVE;
	}
	/* (ours) the events' counts and the HUD's messages (K hud_reset_for_map,
	its own row) from zero */
	game_engine_events_halo2_reset();
	game_results_halo2_reset();
	hud_messages_halo2_reset();
	/* K string_table_load (main_map_resources.cpp) runs for every map; the
	interface loads it with a device, a headless run here (ours) */
	if (!strings_halo2_loaded())
		strings_halo2_initialize();
	engine = game_engine_halo2_get();
	if (engine)
	{
		spawn_influences_halo2_initialize();
		game_event_sounds_halo2_initialize();
		for (i = 0; i < GAME_ENGINE_HALO2_NETGAME_ENTRY_COUNT; i++)
			globals->netgame_entries[i].index = NONE;
		if (engine->set_up_for_map && !engine->set_up_for_map())
			globals->engine_index = NONE;
		game_engine_halo2_find_supported_teams();
		game_engine_halo2_refresh_teams();
	}
	globals->statborg.valid = TRUE;
}

/* K game_engine_close_for_map (@retail 0x157bb0). (No game type cleans up
after its map yet) */
void game_engine_halo2_close_for_map(
	void)
{
	/* K simulation_map_dispose: unfinished results close as incomplete */
	game_results_halo2_finish_incomplete();
	if (game_engine_halo2_get())
		game_engine_halo2_match->engine_index = NONE;
	game_engine_items_halo2_stop();
}

struct game_engine_halo2_globals *game_engine_halo2_globals(
	void)
{
	return game_engine_halo2_match;
}

boolean game_engine_halo2_is_active(
	void)
{
	return game_engine_halo2_get() != NULL;
}

/* K game_engine_is_round_active (game_engine_state_queries.cpp @retail 0x15b2f0) */
boolean game_engine_halo2_is_round_active(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;

	return game_engine_halo2_get() && globals->round_state == _game_engine_halo2_round_active &&
		(game_engine_halo2_distributed_client() || globals->requested_round_state == _game_engine_halo2_round_active);
}

boolean game_engine_halo2_carrier_can_use_vehicles(
	void)
{
	/* (K game_engine_carrier_barred_from_vehicles: _match_engine_capture_the_flag
	1 and _assault 9 read flag_and_bomb_rules, _oddball 3 its own rules;
	every other engine bars nothing) */
	return TRUE;
}

boolean game_engine_halo2_is_team_game(
	void)
{
	return game_engine_halo2_is_team_variant();
}

/* K game_engine_is_opposing_team (game_allegiances.cpp:462) */
boolean game_engine_halo2_is_opposing_team(
	short team,
	short other_team)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();

	if (!engine)
		return FALSE;
	/* K c_game_engine::teams_are_hostile (game_engine_defaults.cpp @retail 0x24dd70) */
	return engine->teams_are_hostile ? engine->teams_are_hostile(team, other_team) : team != other_team;
}

struct statborg_halo2 *game_engine_halo2_get_statborg(
	void)
{
	return game_engine_halo2_get() ? &game_engine_halo2_match->statborg : NULL;
}

long game_engine_halo2_get_individual_score(
	long player_index)
{
	struct statborg_halo2 *statborg = game_engine_halo2_get_statborg();

	return statborg ? statborg->players[player_index & 0xFFFF].round_score : 0;
}

long game_engine_halo2_get_team_score(
	long team)
{
	struct statborg_halo2 *statborg = game_engine_halo2_get_statborg();

	if (statborg && game_engine_halo2_is_team_variant() && game_engine_halo2_team_has_participated(team))
		return statborg->teams[team].round_score;
	return NONE;
}

/* K game_engine_team_has_participated (game_engine_statistics_access.cpp @retail 0x161e60) */
boolean game_engine_halo2_team_has_participated(
	long team)
{
	return game_engine_halo2_is_team_variant() && team >= 0 && team < GAME_ENGINE_HALO2_TEAM_LIMIT &&
		(game_engine_halo2_match->participating_teams & (1 << team)) != 0;
}

long game_engine_halo2_get_player_rank(
	long player_index,
	long excluded_team,
	long mode)
{
	unsigned char const *criteria = game_engine_halo2_criteria(mode);
	long better = 0, tied = 0, other;

	for (other = game_engine_halo2_next_player(NONE, TRUE); other != NONE; other = game_engine_halo2_next_player(other, TRUE))
	{
		if (player_index != other && game_engine_halo2_player_team(player_halo2_get(other)) != (short)excluded_team)
		{
			long order = game_engine_halo2_compare_players(criteria, player_index, other, FALSE);

			if (order > 0)
				better++;
			else if (order == 0)
				tied++;
		}
	}
	return (tied > 0) + 2 * better;
}

long game_engine_halo2_get_team_rank(
	long team,
	long mode)
{
	unsigned char const *criteria = game_engine_halo2_criteria(mode);
	long better = 0, tied = 0, i;

	for (i = 0; i < GAME_ENGINE_HALO2_TEAM_LIMIT; i++)
	{
		if (team != i)
		{
			long order = game_engine_halo2_compare_teams(criteria, team, i, FALSE);

			if (order > 0)
				better++;
			else if (order == 0)
				tied++;
		}
	}
	return (tied > 0) + 2 * better;
}

void game_engine_halo2_build_standings(
	struct game_engine_halo2_standings *standings,
	long mode,
	boolean break_ties_by_team_index)
{
	struct game_engine_halo2_sort_context context;
	long player, i;

	memset(standings, 0, sizeof(*standings));
	context.criteria = game_engine_halo2_criteria(mode);
	context.break_ties_by_team_index = break_ties_by_team_index;
	for (player = game_engine_halo2_next_player(NONE, TRUE); player != NONE && standings->player_count < PLAYERS_HALO2_LIMIT;
		player = game_engine_halo2_next_player(player, TRUE))
	{
		standings->players[standings->player_count++] = player;
	}
	game_engine_halo2_sort(standings->players, (unsigned long)standings->player_count, game_engine_halo2_player_is_after, &context);
	for (i = 0; i < standings->player_count; i++)
		standings->player_ranks[i] = (signed char)game_engine_halo2_scoreboard_player_rank(mode, standings->players[i], standings);
	if (game_engine_halo2_score_has_teams())
	{
		long teams[GAME_ENGINE_HALO2_TEAM_LIMIT];
		long team;

		for (team = 0; team < GAME_ENGINE_HALO2_TEAM_LIMIT; team++)
			if (game_engine_halo2_team_has_participated(team))
				teams[standings->team_count++] = team;
		/* (K sort_2byte: eight teams at most, always its selection sort) */
		game_engine_halo2_sort(teams, (unsigned long)standings->team_count, game_engine_halo2_team_is_after, &context);
		for (i = 0; i < standings->team_count; i++)
			standings->teams[i] = (short)teams[i];
		for (i = 0; i < standings->team_count; i++)
			standings->team_ranks[i] = (signed char)game_engine_halo2_scoreboard_team_rank(mode, standings->teams[i], standings);
	}
}

short game_engine_halo2_find_team_designator(
	long team)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	long i;

	for (i = 0; i < GAME_ENGINE_HALO2_TEAM_DESIGNATOR_COUNT; i++)
		if ((globals->assigned_bases & (1 << i)) && globals->team_designators[i] == team)
			return (short)i;
	return NONE;
}

/* K game_engine_start_game (@retail 0x158530). (The local fades, and a
distributed game's entities, come with them) */
void game_engine_halo2_start_game(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;

	if (!game_engine_halo2_get())
		return;
	if (!game_engine_halo2_distributed_client())
		game_engine_halo2_prepare_round();
	globals->round_state = _game_engine_halo2_round_active;
	globals->requested_round_state = _game_engine_halo2_round_active;
	if (game_engine_halo2_distributed_client())
		game_engine_halo2_on_round_state_changed(_game_engine_halo2_round_active);
	/* (K's game type entities come with a distributed game) */
	if (game_engine_halo2_get()->on_game_started)
		game_engine_halo2_get()->on_game_started();
	game_engine_halo2_set_player_count_flags();
}

/* K game_engine_on_player_joined (@retail 0x157be0), with the join's
announcement after the first second. (The game results' roster: K
game_results_rearrange_players moves records for a new machine's
players, ours marks a joined player active in game_results_halo2_update) */
void game_engine_halo2_on_player_joined(
	long player_index)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();

	if (!engine)
		return;
	if (!game_engine_halo2_distributed_client() && game_engine_halo2_is_team_variant())
		game_engine_halo2_update_teams_with_players();
	if (engine->on_player_joined)
		engine->on_player_joined(player_index);
	if (!game_engine_halo2_distributed_client())
		game_engine_halo2_reset_player_statistics(player_index, &game_engine_halo2_match->statborg);
	/* a join after the first second is announced (dispatched only, as K) */
	if ((real)game_engine_halo2_game_time() * game_engine_halo2_seconds_per_tick() > GAME_ENGINE_HALO2_JOIN_NOTICE_SECONDS)
	{
		struct game_engine_event_halo2 event;

		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, _match_event_halo2_joined);
		event.cause_player_index = player_index;
		event.cause_team = game_engine_halo2_player_team(player_halo2_get(player_index));
		game_engine_event_halo2_dispatch(&event);
	}
	if (!game_engine_halo2_distributed_client())
		player_halo2_get(player_index)->remaining_life_count = (short)(variant->starting_lives ? variant->starting_lives : NONE);
}

void game_engine_halo2_on_player_ready(
	long player_index)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();

	if (engine && engine->on_player_ready)
		engine->on_player_ready(player_index);
}

/* the game types' opening announcement to a newly ready player (K
c_kill_scoring_engine::on_player_ready @retail 0x2bbfa0 and the others'):
a distributed client waits for the host's */
void game_engine_halo2_send_opening_event(
	long type,
	long subtype,
	long player_index)
{
	struct game_engine_event_halo2 event;

	if (game_engine_halo2_distributed_client())
		return;
	game_engine_event_halo2_initialize(&event, type, subtype);
	event.recipient_player_index = player_index;
	game_engine_event_halo2_send(&event);
}

/* K game_engine_get_player_score (game_engine_points.cpp @retail
0x19fc70): a player's score, the team's in a team game (0 without one) */
long game_engine_halo2_get_player_score(
	long player_index)
{
	struct statborg_halo2 *statborg = game_engine_halo2_get_statborg();
	struct player_halo2 const *player = player_halo2_get(player_index);

	if (!statborg || !player)
		return 0;
	if (game_engine_halo2_is_team_variant())
	{
		long team = game_engine_halo2_player_team(player);

		return team != NONE ? statborg->teams[team].round_score : 0;
	}
	return statborg->players[player_index & 0xFFFF].round_score;
}

/* K player_announce_points_to_win (player_queries.cpp @retail 0x19f470):
exactly 10, 30 or 60 points left to win announced, naming the scorer */
void game_engine_halo2_announce_points_to_win(
	long player_index,
	long score)
{
	static struct { long left, subtype, team_subtype; } const warnings[] = {
		{ 10, _match_event_halo2_ten_points_left, _match_event_halo2_team_ten_points_left },
		{ 30, _match_event_halo2_thirty_points_left, _match_event_halo2_team_thirty_points_left },
		{ 60, _match_event_halo2_sixty_points_left, _match_event_halo2_team_sixty_points_left },
	};
	long left = game_engine_halo2_variant()->score_limit - score;
	long i;

	for (i = 0; i < (long)(sizeof(warnings) / sizeof(warnings[0])); i++)
	{
		if (left == warnings[i].left)
		{
			struct game_engine_event_halo2 event;

			game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general,
				game_engine_halo2_is_team_variant() ? warnings[i].team_subtype : warnings[i].subtype);
			game_engine_event_halo2_set_cause_player(&event, player_index);
			game_engine_event_halo2_send(&event);
		}
	}
}

/* K player_weaken_camouflage (game_engine_shared_rules.cpp @retail
0x15fe70): an objective's carrier without the camouflage bonus keeps at
most half of an active camouflage (K k_camouflage_strength_cap). (The
power-ups that turn camouflage on, K player_powerup_effect_begin
@retail 0x152240, aren't here yet, so no unit has it) */
void game_engine_halo2_player_weaken_camouflage(
	long player_index)
{
	struct player_halo2 const *player = player_index != NONE ? player_halo2_get(player_index) : NULL;
	struct unit_halo2 *unit;

	if (!player || player->unit_index == NONE || !(unit = unit_halo2_get(player->unit_index)))
		return;
	if ((unit->state_flags >> _unit_halo2_active_camouflage_bit) & 1)
	{
		if (unit->camouflage_strength > GAME_ENGINE_HALO2_CAMOUFLAGE_STRENGTH_CAP)
			unit->camouflage_strength = GAME_ENGINE_HALO2_CAMOUFLAGE_STRENGTH_CAP;
	}
}

/* K game_loop_tick_update's game_results_update reads the flag */
boolean game_engine_halo2_scores_changed(
	void)
{
	return game_engine_halo2_match && (game_engine_halo2_match->flags & GAME_ENGINE_HALO2_SCORES_CHANGED) != 0;
}

/* K game_engine_teams_are_all_tied (game_engine_shared_rules.cpp @retail
0x158eb0): every team that took part ranks first */
static boolean game_engine_halo2_teams_are_all_tied(
	long mode)
{
	long team;

	for (team = 0; team < GAME_ENGINE_HALO2_TEAM_LIMIT; team++)
		if (game_engine_halo2_team_has_participated(team) && game_engine_halo2_get_team_rank(team, mode) / 2 > 0)
			return FALSE;
	return TRUE;
}

/* K game_engine_players_are_all_tied (@retail 0x158f50): every remaining
player ranks first; one player alone isn't a tie */
static boolean game_engine_halo2_players_are_all_tied(
	long mode)
{
	long index, count = 0;

	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		count++;
		if (game_engine_halo2_get_player_rank(index, NONE, mode) / 2 > 0)
			return FALSE;
	}
	return count != 1;
}

/* K game_engine_record_final_scores (multiplayer_match_transitions.cpp
@retail 0x15c6f0): each player's total score and standing in the results
(those who left too), games completed for those still here and games won
for first place (a tie for first counts unless everyone ties); in a team
game each team's once */
static void game_engine_halo2_record_final_scores(
	void)
{
	struct statborg_halo2 const *statborg = &game_engine_halo2_match->statborg;
	struct main_halo2_current_game const *game = game_engine_halo2_game();
	long mode = game && game->finish_countdown_started ? _game_engine_halo2_rank_whole_game : _game_engine_halo2_rank_current_round;
	boolean teams = game_engine_halo2_is_team_variant();
	boolean all_tied = teams ? game_engine_halo2_teams_are_all_tied(mode) : game_engine_halo2_players_are_all_tied(mode);
	unsigned long recorded_teams = 0;
	long slot;

	for (slot = 0; slot < GAME_RESULTS_HALO2_PLAYER_COUNT; slot++)
	{
		struct player_halo2 const *player = player_halo2_get_by_slot(slot);
		short team;
		long player_index;

		if (!player || (team = game_engine_halo2_player_team(player)) == NONE)
			continue;
		player_index = data_halo2_index_to_datum_index(main_halo2_storage.players, slot);
		game_results_halo2_set_player_score(slot, statborg->players[slot].total_score,
			(short)(game_engine_halo2_get_player_rank(player_index, NONE, mode) / 2));
		if (!game_engine_halo2_player_flag(player, _player_halo2_has_left_bit))
		{
			game_results_halo2_set_statistic(slot, teams ? team : NONE, _game_statistic_halo2_games_completed, 1);
			if (!all_tied && (teams ? game_engine_halo2_get_team_rank(team, mode) / 2 == 0 :
				game_engine_halo2_get_player_rank(player_index, NONE, mode) / 2 == 0))
			{
				game_results_halo2_set_statistic(slot, teams ? team : NONE, _game_statistic_halo2_games_won, 1);
			}
		}
		if (teams && !(recorded_teams & (1UL << team)))
		{
			game_results_halo2_set_team_score(team, statborg->teams[team].total_score,
				(char)(game_engine_halo2_get_team_rank(team, mode) / 2));
			recorded_teams |= 1UL << team;
		}
	}
}

/* K game_results_add_player_counter (game_engine_shared_rules.cpp @retail
0x15b930): the player's counter, and the team's if asked */
void game_engine_halo2_add_player_counter(
	long player_index,
	boolean by_team,
	long counter,
	long delta)
{
	struct player_halo2 const *player = player_halo2_get(player_index);

	game_results_halo2_add_statistic(player_index & 0xFFFF, by_team && player ? (long)game_engine_halo2_player_team(player) :
		NONE, counter, delta);
}

/* K game_engine_kill_player_changing_team (@retail 0x158090): an unscored
kill before a team change in a team game, the unit let go and two seconds
to the respawn. (Ours: the unit is made inactive as K
damage_apply_default_kill's depleted body would, until it is ported) */
void game_engine_halo2_kill_player_changing_team(
	long player_index,
	short new_team)
{
	struct player_halo2 *player = player_halo2_get(player_index);

	if (!game_engine_halo2_is_team_variant() || game_engine_halo2_distributed_client() || !player)
		return;
	if (new_team != game_engine_halo2_player_team(player) && player->unit_index != NONE)
	{
		damage_halo2_mark_body_depleted(player->unit_index);
		if (player->unit_index != NONE)
		{
			player_halo2_set_unit(player_index, NONE);
			player->respawn_ticks = GAME_ENGINE_HALO2_TEAM_CHANGE_RESPAWN_SECONDS * game_engine_halo2_ticks_per_second();
		}
	}
}

/* K game_engine_on_player_team_changed (@retail 0x1582d0): in a team game
the round score cleared, the game type told, the teams updated, and after
tick 1 the change announced (the new team in both fields, as K) */
void game_engine_halo2_on_player_team_changed(
	long player_index)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	struct player_halo2 *player = player_halo2_get(player_index);

	if (!engine || !player || !game_engine_halo2_is_team_variant())
		return;
	if (!game_engine_halo2_distributed_client())
		game_engine_halo2_match->statborg.players[player_index & 0xFFFF].round_score = 0;
	if (engine->on_player_team_changed)
		engine->on_player_team_changed(player_index);
	if (!game_engine_halo2_distributed_client())
		game_engine_halo2_update_teams_with_players();
	if (game_engine_halo2_game_time() > GAME_ENGINE_HALO2_SILENT_TEAM_CHANGE_THROUGH_TICK)
	{
		struct game_engine_event_halo2 event;

		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, _match_event_halo2_changed_team);
		event.cause_player_index = player_index;
		event.cause_team = game_engine_halo2_player_team(player);
		event.effect_team = game_engine_halo2_player_team(player);
		game_engine_event_halo2_send(&event);
	}
}

/* K game_engine_update_player_speeds (game_engine_shared_rules.cpp
@retail 0x15c000): each player with a unit moves its speed toward the game
type's, at once down and 0.15 a second up. (Ours: nothing reads the
player's speed_scale yet; K's biped movement that does isn't in the
decomp's units code) */
static void game_engine_halo2_update_player_speeds(
	void)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	long index;

	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 *player = player_halo2_get(index);
		real current = player->speed_scale;
		real target = 1.0f;

		if (player->unit_index == NONE)
			continue;
		if (engine && engine->get_player_speed_multiplier)
			target = engine->get_player_speed_multiplier(index);
		if (current != target)
		{
			if (current > target)
				current = target;
			else
			{
				current += GAME_ENGINE_HALO2_SPEED_RECOVERY_PER_SECOND / (real)game_engine_halo2_ticks_per_second();
				current = current < 0.0f ? 0.0f : current > target ? target : current;
			}
			/* (waiting: unit speed) nothing reads speed_scale yet */
			player->speed_scale = current;
		}
	}
}

/* K k_marker_activity_seconds (player_marker_activity.cpp) */
#define GAME_ENGINE_HALO2_MARKER_ACTIVITY_SECONDS 0.5f

static unsigned char game_engine_halo2_marker_activity_ticks(
	void)
{
	/* K real_to_long: to the nearest */
	return (unsigned char)(long)floor((real)game_engine_halo2_ticks_per_second() * GAME_ENGINE_HALO2_MARKER_ACTIVITY_SECONDS + 0.5f);
}

/* K player_marker_update (player_marker_activity.cpp @retail 0x162a30):
the activity counted down and the queued one shown, except on a
distributed client (the host's comes in its updates); the death marker
counted down on every machine. (ours) K marks the player's entity changed
for the clients; the lab's machines run the same ticks */
static void game_engine_halo2_player_marker_update(
	long player_index)
{
	struct game_engine_halo2_player_state *state = &game_engine_halo2_match->players[player_index & 0xFFFF];

	if (!game_engine_halo2_distributed_client())
	{
		if (state->activity_ticks_remaining != 0 && --state->activity_ticks_remaining == 0)
		{
			if (state->queued_activity != _hud_marker_activity_halo2_none)
			{
				state->marker_activity = (unsigned char)state->queued_activity;
				state->activity_ticks_remaining = game_engine_halo2_marker_activity_ticks();
				state->queued_activity = _hud_marker_activity_halo2_none;
			}
			else
			{
				state->marker_activity = _hud_marker_activity_halo2_none;
				state->activity_ticks_remaining = 0;
			}
		}
	}
	if (state->death_marker_duration_ticks != 0)
	{
		long time = state->death_marker_remaining_ticks - 1;

		time = time > 0 ? time : 0;
		state->death_marker_remaining_ticks = (short)time;
		if ((short)time == 0)
		{
			state->has_death_marker = FALSE;
			state->death_marker_duration_ticks = 0;
			state->death_marker_remaining_ticks = 0;
		}
	}
}

void game_engine_halo2_player_marker_set_activity(
	long player_index,
	long activity)
{
	struct game_engine_halo2_player_state *state;

	if (!game_engine_halo2_get() || game_engine_halo2_distributed_client() || player_index == NONE)
		return;
	state = &game_engine_halo2_match->players[player_index & 0xFFFF];
	/* K: clearing also cancels the waiting one */
	if (activity == _hud_marker_activity_halo2_none)
	{
		state->marker_activity = _hud_marker_activity_halo2_none;
		state->activity_ticks_remaining = 0;
		state->queued_activity = _hud_marker_activity_halo2_none;
	}
	else if (state->marker_activity == _hud_marker_activity_halo2_none)
	{
		state->marker_activity = (unsigned char)activity;
		state->activity_ticks_remaining = game_engine_halo2_marker_activity_ticks();
	}
	else if (activity != state->marker_activity)
	{
		if (activity != state->queued_activity)
		{
			if (state->queued_activity == _hud_marker_activity_halo2_none)
			{
				state->queued_activity = (signed char)activity;
			}
			else
			{
				/* K: a third advances the queue unless a hit is showing */
				if (state->marker_activity != _hud_marker_activity_halo2_damaged)
				{
					state->marker_activity = (unsigned char)state->queued_activity;
					state->activity_ticks_remaining = game_engine_halo2_marker_activity_ticks();
				}
				state->queued_activity = (signed char)activity;
			}
		}
	}
	/* K: a repeat extends it unless a hit waits */
	else if (activity == _hud_marker_activity_halo2_damaged || state->queued_activity != _hud_marker_activity_halo2_damaged)
	{
		state->activity_ticks_remaining = game_engine_halo2_marker_activity_ticks();
	}
}

/* K game_engine_player_take_hit (@retail 0x15cbf0): the victim's marker
shows the hit. (ours) No game type has on_player_hit in our rows (K's are
all c_game_engine's empty one) */
void game_engine_halo2_player_take_hit(
	long attacker_index,
	long victim_index,
	boolean nonhostile)
{
	(void)attacker_index;
	(void)nonhostile;
	if (victim_index != NONE && player_halo2_get(victim_index))
		game_engine_halo2_player_marker_set_activity(victim_index, _hud_marker_activity_halo2_damaged);
}

struct game_engine_halo2_player_state const *game_engine_halo2_player_marker_state(
	long player_index)
{
	if (!game_engine_halo2_get() || player_index == NONE)
		return NULL;
	return &game_engine_halo2_match->players[player_index & 0xFFFF];
}

long game_engine_halo2_local_user_player(
	long local_user_index)
{
	struct players_halo2_globals *globals = players_halo2_globals();

	if (!globals || local_user_index < 0 || local_user_index >= PLAYERS_HALO2_LOCAL_LIMIT)
		return NONE;
	return globals->players_by_user[local_user_index];
}

void game_engine_halo2_draw_teammate_markers(
	long player_index)
{
	struct player_halo2 const *viewer;
	long index;

	if (player_index == NONE || !(viewer = player_halo2_get(player_index)) || viewer->unit_index == NONE)
		return;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct hud_marker_halo2 marker;

		if (index == player_index || game_engine_halo2_is_opposing_team(game_engine_halo2_player_team(player_halo2_get(index)),
			game_engine_halo2_player_team(viewer)))
		{
			continue;
		}
		if (hud_markers_halo2_build_player(index, &marker))
			hud_markers_halo2_draw(&marker);
	}
}

void game_engine_halo2_render_hud_for_player(
	long local_user_index)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();

	if (engine && local_user_index != NONE && engine->draw_player_hud)
		engine->draw_player_hud(local_user_index);
}

void game_engine_halo2_render_world_for_player(
	void)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	long player_index = game_engine_halo2_local_user_player(hud_markers_halo2_local_user());

	game_engine_halo2_rings_begin_frame();
	if (engine && player_index != NONE && engine->draw_objective_markers)
		engine->draw_objective_markers(player_index);
}

/* K game_engine_tick_gameplay (multiplayer_match_transitions.cpp @retail
0x15c150): the clock, the map's items, the shield rule and each player,
the game type, the speeds, the survivors and leaders, the respawn holds */
void game_engine_halo2_tick_gameplay(
	void)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	long player_count = 0, index;

	if (!engine)
		return;
	game_engine_halo2_update_round_clock();
	game_event_sounds_halo2_queue_update();
	game_engine_items_halo2_update();
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		player_count++;
		/* the shield rule: no shields empties the unit's */
		if (!game_engine_halo2_player_has_shields(index))
		{
			struct player_halo2 const *player = player_halo2_get(index);

			if (player->unit_index != NONE)
				object_halo2_get(player->unit_index)->shield_vitality = 0.0f;
		}
		game_engine_halo2_update_player_timers(index);
		if (engine->update_player)
			engine->update_player(index);
		game_engine_halo2_player_marker_update(index);
	}
	globals->cleanup_population = player_count > GAME_ENGINE_HALO2_SMALL_MATCH_PLAYER_LIMIT;
	if (player_count > GAME_ENGINE_HALO2_SMALL_MATCH_PLAYER_LIMIT)
		globals->match_size_flags |= GAME_ENGINE_HALO2_LARGE_MATCH_FLAG;
	else
		globals->match_size_flags &= (unsigned short)~GAME_ENGINE_HALO2_LARGE_MATCH_FLAG;
	if (engine->update)
		engine->update();
	if (!game_engine_halo2_distributed_client())
	{
		game_engine_halo2_update_player_speeds();
		game_engine_halo2_check_round_survivors();
		game_engine_halo2_refresh_round_leaders();
	}
	game_engine_halo2_update_respawn_holds();
	if (game_engine_halo2_is_round_active())
		globals->inactive_ticks = 0;
	else
		globals->inactive_ticks++;
}

/* K game_engine_update_round_transitions (multiplayer_match_transitions.cpp
@retail 0x15ca10), with the game over event once the game finishes */
void game_engine_halo2_update_round_transitions(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct main_halo2_current_game *game = game_engine_halo2_game();

	if (!game_engine_halo2_get() || game_engine_halo2_distributed_client())
		return;
	if (!game->finish_countdown_started)
	{
		switch (globals->round_state)
		{
		case _game_engine_halo2_round_waiting:
			if (--globals->round_transition_ticks <= 0)
			{
				game_engine_halo2_request_round_state(_game_engine_halo2_round_active);
				globals->flags |= GAME_ENGINE_HALO2_SCORES_CHANGED;
			}
			break;
		case _game_engine_halo2_round_ended:
			if (--globals->round_transition_ticks <= 0)
			{
				if (globals->current_round_index < GAME_ENGINE_HALO2_LAST_ROUND_INDEX)
					game_engine_halo2_request_round_state(_game_engine_halo2_round_waiting);
				else
					game_engine_halo2_finish_game();
			}
			break;
		}
		game_engine_halo2_apply_round_state();
	}
	else if (!globals->has_finished)
	{
		globals->has_finished = TRUE;
		if (globals->round_state == _game_engine_halo2_round_active)
		{
			if (globals->requested_round_state == _game_engine_halo2_round_active)
				game_engine_halo2_win_round(game_engine_halo2_get_sole_leader(), FALSE);
			if (globals->requested_round_state != _game_engine_halo2_round_active)
				game_engine_halo2_apply_round_state();
		}
		/* the game over event once (K multiplayer_match_transitions.cpp:305),
		then the results' final record */
		game_engine_halo2_bank_round_scores();
		{
			struct game_engine_event_halo2 event;

			game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, _match_event_halo2_game_over);
			game_engine_event_halo2_send(&event);
		}
		/* K: the results unlocked for the standings and the end time, then final */
		if (game_results_halo2_is_open())
		{
			game_engine_halo2_record_final_scores();
			game_results_halo2_finish();
		}
	}
}

/* K game_engine_update_player_respawn (@retail 0x15dd40), with the
countdown's events at three, two and one seconds and the respawn */
boolean game_engine_halo2_update_player_respawn(
	long player_index)
{
	struct player_halo2 *player;
	boolean result;

	if (!game_engine_halo2_get())
		return TRUE;
	player = player_halo2_get(player_index);
	if (!game_engine_halo2_player_is_in_play(player_index) || !game_engine_halo2_is_round_active())
		return FALSE;
	if (player->respawn_ticks > 0)
	{
		long ticks = game_engine_halo2_ticks_per_second();

		/* the countdown's notices at three and two seconds and one, then the respawn's */
		if (player->respawn_ticks == ticks * GAME_ENGINE_HALO2_RESPAWN_FIRST_NOTICE_SECONDS ||
			player->respawn_ticks == ticks * GAME_ENGINE_HALO2_RESPAWN_SECOND_NOTICE_SECONDS || player->respawn_ticks == ticks ||
			player->respawn_ticks == 1)
		{
			struct game_engine_event_halo2 event;

			game_engine_event_halo2_initialize(&event, _game_event_halo2_group_general, player->respawn_ticks == 1 ?
				_match_event_halo2_respawning : _match_event_halo2_respawn_countdown);
			event.cause_player_index = player_index;
			event.recipient_player_index = player_index;
			game_engine_event_halo2_send(&event);
		}
		player->respawn_ticks--;
		player->respawn_seconds = player->respawn_ticks / game_engine_halo2_ticks_per_second();
		if (player->respawn_seconds < 0)
			player->respawn_seconds = 0;
		else if (player->respawn_seconds > GAME_ENGINE_HALO2_MAXIMUM_RESPAWN_SECONDS)
			player->respawn_seconds = GAME_ENGINE_HALO2_MAXIMUM_RESPAWN_SECONDS;
	}
	result = player->respawn_ticks == 0;
	if (result)
	{
		long elapsed = game_engine_halo2_game_time() - game_engine_halo2_match->round_start_time;

		if (elapsed >= 0 && elapsed > GAME_ENGINE_HALO2_LAST_UNSTAGGERED_SPAWN_TICK &&
			elapsed % GAME_ENGINE_HALO2_RESPAWN_STAGGER_TICKS != (player_index & 0xFFFF) % GAME_ENGINE_HALO2_RESPAWN_STAGGER_TICKS)
		{
			result = FALSE;
		}
	}
	return result;
}

/* K player_respawn_is_queued (game_engine_respawn_rules.cpp @retail
0x15d770): a dead player waits for a place under the living limit */
boolean game_engine_halo2_player_respawn_is_queued(
	long player_index)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct player_halo2 const *player = player_halo2_get(player_index);
	long slot = player_index & 0xFFFF, living = 0, ahead = 0, index;
	boolean teams = game_engine_halo2_is_team_variant();

	if (variant->living_player_limit <= 0 || player->unit_index != NONE)
		return FALSE;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 const *other = player_halo2_get(index);

		if ((!teams || game_engine_halo2_player_team(player) == game_engine_halo2_player_team(other)) &&
			other->unit_index != NONE && other != player)
		{
			living++;
		}
	}
	if (variant->living_player_limit <= living)
		return TRUE;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 const *other = player_halo2_get(index);

		if ((!teams || game_engine_halo2_player_team(player) == game_engine_halo2_player_team(other)) &&
			other->unit_index == NONE && other != player && !game_engine_halo2_player_is_out_of_lives(index) &&
			other->death_round_ticks <= player->death_round_ticks &&
			(other->death_round_ticks != player->death_round_ticks || slot >= (index & 0xFFFF)))
		{
			ahead++;
		}
	}
	return ahead >= variant->living_player_limit - living;
}

void game_engine_halo2_update_respawn_holds(
	void)
{
	long index;

	if (game_engine_halo2_distributed_client() || !game_engine_halo2_get())
		return;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 *player = player_halo2_get(index);
		/* (the team balance's hold, K player_respawn_is_balance_limited @retail
		0x15d920, comes with its variant setting's menus) */
		boolean blocked = game_engine_halo2_player_respawn_is_queued(index);

		if (blocked)
			player->flags |= 1U << GAME_ENGINE_HALO2_RESPAWN_HOLD_BIT;
		else
			player->flags &= (unsigned short)~(1U << GAME_ENGINE_HALO2_RESPAWN_HOLD_BIT);
	}
}

/* K player_list_contains (multiplayer_score_tracking.cpp) */
static boolean game_engine_halo2_list_contains(
	long const *players,
	long count,
	long player_index)
{
	long i;

	for (i = 0; i < count; i++)
		if (players[i] == player_index)
			return TRUE;
	return FALSE;
}

/* K game_engine_score_unit_death (@retail 0x1e9fa0): the killer from the
report and the unit's recent damage, the kill or the uncredited kill, the
assists, the death with its respawn and the game type's scoring, with
the game results' kill event and versus counts */
void game_engine_halo2_score_unit_death(
	long object_index,
	long reported_player,
	short reported_team,
	unsigned char reported_damage_kind)
{
	struct statborg_halo2 *statistics = game_engine_halo2_get_statborg();
	struct unit_halo2 *unit = unit_halo2_get(object_index);
	long victim, victim_team = NONE, killer_team = NONE, killer = NONE, chain_cutoff, credit_cutoff, now;
	long assists[GAME_ENGINE_HALO2_ASSIST_CAPACITY], betrayal_assists[GAME_ENGINE_HALO2_ASSIST_CAPACITY];
	long assist_count = 0, betrayal_assist_count = 0, i;
	short reported_index = NONE, selected_index = NONE;
	boolean consider_others = TRUE, kill_uncredited = FALSE;
	unsigned char damage_code = reported_damage_kind;
	real most_damage = -FLT_MAX, assist_threshold = 0.0f;

	if (!statistics || !statistics->valid || !unit)
		return;
	/* K unit_get_player_index: the unit's controlling player */
	victim = unit->controlling_player;
	if (victim != NONE && player_halo2_get(victim))
		victim_team = game_engine_halo2_player_team(player_halo2_get(victim));
	else
		victim = NONE;
	now = game_engine_halo2_game_time();
	chain_cutoff = now - game_engine_halo2_seconds_to_ticks(GAME_ENGINE_HALO2_KILL_CHAIN_SECONDS);
	credit_cutoff = now - game_engine_halo2_seconds_to_ticks(GAME_ENGINE_HALO2_KILL_CREDIT_SECONDS);
	if (reported_player != NONE && game_allegiances_halo2_team_hostile((short)victim_team, reported_team))
		consider_others = FALSE;
	for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
	{
		struct unit_halo2_damage_source const *record = &unit->damage_sources[i];

		if (record->player_index == NONE)
			continue;
		if (record->player_index == reported_player)
			reported_index = (short)i;
		else
		{
			struct player_halo2 const *player;

			if (!consider_others)
				continue;
			player = player_halo2_get(record->player_index);
			if (!player || !game_allegiances_halo2_team_hostile((short)victim_team, game_engine_halo2_player_team(player)))
				continue;
		}
		if ((unsigned long)record->time > (unsigned long)credit_cutoff && record->amount > most_damage)
		{
			selected_index = (short)i;
			most_damage = record->amount;
		}
	}
	if (selected_index == NONE)
		selected_index = reported_index;
	if (selected_index != NONE)
	{
		struct unit_halo2_damage_source const *selected = &unit->damage_sources[selected_index];

		damage_code = unit->damage_codes[selected_index];
		if (player_halo2_get(selected->player_index))
		{
			killer = selected->player_index;
			assist_threshold = selected->amount * GAME_ENGINE_HALO2_ASSIST_DAMAGE_FRACTION;
		}
	}
	if (killer != NONE && killer == reported_player)
		damage_code = reported_damage_kind;
	if (killer == NONE && reported_player != NONE && player_halo2_get(reported_player))
	{
		killer = reported_player;
		damage_code = reported_damage_kind;
	}
	if (killer != NONE)
	{
		struct player_halo2 *player = player_halo2_get(killer);

		killer_team = game_engine_halo2_player_team(player);
		if (game_allegiances_halo2_team_hostile((short)victim_team, (short)killer_team) && victim != NONE)
		{
			game_results_halo2_record_kill(killer, victim, damage_code);
			game_engine_halo2_record_kill(killer, statistics, chain_cutoff, damage_code);
		}
		else
		{
			player->uncredited_kills++;
			kill_uncredited = TRUE;
		}
	}
	if (assist_threshold > 0.0f && victim != NONE)
	{
		for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
		{
			struct unit_halo2_damage_source const *record = &unit->damage_sources[i];
			struct player_halo2 const *player = record->player_index != NONE ? player_halo2_get(record->player_index) : NULL;

			if (player && record->player_index != killer &&
				(record->player_index == reported_player || record->amount > assist_threshold))
			{
				if (game_allegiances_halo2_team_hostile((short)victim_team, game_engine_halo2_player_team(player)))
					assists[assist_count++] = record->player_index;
				else
					betrayal_assists[betrayal_assist_count++] = record->player_index;
			}
		}
	}
	if (killer != NONE && victim != NONE)
	{
		struct player_halo2 const *player = player_halo2_get(killer);

		if (game_allegiances_halo2_team_hostile((short)victim_team, game_engine_halo2_player_team(player)) &&
			player->unit_index != NONE)
		{
			long root = player->unit_index;
			struct unit_halo2 const *root_unit;

			while (object_halo2_get(root)->parent_index != NONE)
				root = object_halo2_get(root)->parent_index;
			root_unit = unit_halo2_get(root);
			if (root_unit && root_unit->driver_index != NONE && root_unit->driver_index != player->unit_index)
			{
				struct unit_halo2 const *driver = unit_halo2_get(root_unit->driver_index);

				if (driver && driver->controlling_player != NONE && player_halo2_get(driver->controlling_player) &&
					game_allegiances_halo2_team_hostile((short)victim_team,
						game_engine_halo2_player_team(player_halo2_get(driver->controlling_player))) &&
					assist_count < GAME_ENGINE_HALO2_ASSIST_CAPACITY)
				{
					assists[assist_count++] = driver->controlling_player;
				}
			}
		}
	}
	if (victim != NONE)
	{
		game_engine_halo2_player_death(killer, victim, kill_uncredited, damage_code);
		if (killer != NONE)
		{
			game_results_halo2_add_versus_statistic(killer & 0xFFFF, _versus_statistic_halo2_kills, victim & 0xFFFF, 1);
			game_results_halo2_add_versus_statistic(victim & 0xFFFF, _versus_statistic_halo2_deaths, killer & 0xFFFF, 1);
		}
	}
	for (i = 0; i < assist_count; i++)
	{
		if (!game_engine_halo2_list_contains(assists, i, assists[i]))
		{
			game_engine_halo2_add_player_statistic(assists[i], _game_statistic_halo2_assists, statistics, _game_engine_halo2_assists_field,
				1, TRUE);
			game_engine_halo2_match->flags |= GAME_ENGINE_HALO2_SCORES_CHANGED;
		}
	}
	for (i = 0; i < betrayal_assist_count; i++)
		if (!game_engine_halo2_list_contains(betrayal_assists, i, betrayal_assists[i]))
			game_engine_halo2_record_betrayal_assist(victim, betrayal_assists[i], statistics);
	if (victim != NONE)
	{
		boolean suicide = reported_player == victim;
		boolean betrayal = game_engine_halo2_is_team_game() && victim_team != NONE && killer_team != NONE && victim_team == killer_team;

		game_engine_halo2_record_death(damage_code, victim, statistics, killer, suicide, betrayal);
	}
}

struct game_engine_halo2_globals *game_engine_halo2_match_state(
	void)
{
	return game_engine_halo2_match;
}

/* K c_game_engine::player_has_bonus (game_engine_defaults.cpp @retail
0x24dda0) */
boolean game_engine_halo2_default_player_has_bonus(
	long player_index,
	long bonus)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();

	(void)player_index;
	if (!variant)
		return FALSE;
	if (bonus == _game_engine_halo2_bonus_extra_damage)
		return (variant->rule_flags >> _game_engine_halo2_variant_damage_boost_bit) & 1;
	if (bonus == _game_engine_halo2_bonus_damage_resistance)
		return (variant->rule_flags >> _game_engine_halo2_variant_damage_resistance_bit) & 1;
	if (bonus == _game_engine_halo2_bonus_camouflage)
		return (variant->rule_flags >> _game_engine_halo2_variant_camouflage_bit) & 1;
	return FALSE;
}

/* K game_engine_player_has_bonus (@retail 0x15ff50) */
boolean game_engine_halo2_player_has_bonus(
	long player_index,
	long bonus)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();

	if (!engine)
		return FALSE;
	return engine->player_has_bonus ? engine->player_has_bonus(player_index, bonus) :
		game_engine_halo2_default_player_has_bonus(player_index, bonus);
}

/* K game_engine_player_has_shields (@retail 0x15eb20): the juggernaut's
extra shields keep its own */
boolean game_engine_halo2_player_has_shields(
	long player_index)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;

	if (!game_engine_halo2_get() || player_index == NONE)
		return TRUE;
	if (globals->engine_index == GAME_ENGINE_HALO2_TYPE_JUGGERNAUT && game_engine_halo2_juggernaut_is((short)player_index) &&
		(variant->settings.engine_flags & GAME_ENGINE_HALO2_JUGGERNAUT_EXTRA_SHIELDS_FLAG))
	{
		return TRUE;
	}
	return variant->shield_mode != _game_engine_halo2_no_shields;
}

/* K game_engine_get_maximum_shield (@retail 0x1588b0), the player's limit
(K k_player_shield_limit_selector): the shield option, the juggernaut's
triple shields, then the handicap, even on triple shields */
real game_engine_halo2_get_maximum_shield(
	long player_index)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct player_halo2 const *player = player_halo2_get(player_index);
	real result = 1.0f;

	if (!variant || !player)
		return 1.0f;
	if (game_engine_halo2_match && game_engine_halo2_match->engine_index == GAME_ENGINE_HALO2_TYPE_JUGGERNAUT &&
		game_engine_halo2_juggernaut_is((short)(player_index & 0xFFFF)))
	{
		if (variant->settings.engine_flags & GAME_ENGINE_HALO2_JUGGERNAUT_EXTRA_SHIELDS_FLAG)
			result = 3.0f;
		else
			result = variant->shield_mode == _game_engine_halo2_no_shields ? 0.0f : 1.0f;
	}
	else if (variant->shield_mode == _game_engine_halo2_no_shields)
		result = 0.0f;
	else if (variant->shield_mode == _game_engine_halo2_triple_shields)
		result = 3.0f;
	switch (player->settings.handicap)
	{
	case _game_engine_halo2_handicap_three_quarters:
		result *= 0.75f;
		break;
	case _game_engine_halo2_handicap_half:
		result *= 0.5f;
		break;
	case _game_engine_halo2_handicap_quarter:
		result *= 0.25f;
		break;
	}
	return result;
}

/* ---------- public code: the objective items */

/* K game_engine_object_entry (game_engine_shared_rules.cpp, inline): the
last entry for the item, NULL for none */
static struct game_engine_halo2_objective *game_engine_halo2_object_entry(
	long object_index)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_engine_halo2_objective *result = NULL;
	long i;

	for (i = 0; i < globals->objective_count; i++)
	{
		if (globals->objectives[i].object_index == object_index)
			result = &globals->objectives[i];
	}
	return result;
}

/* K game_engine_find_objective_entry (game_engine_team_lookup.cpp) */
struct game_engine_halo2_objective *game_engine_halo2_find_objective_entry(
	short objective_slot)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	long i;

	if (!game_engine_halo2_get())
		return NULL;
	for (i = 0; i < globals->objective_count; i++)
	{
		if (globals->objectives[i].slot == objective_slot)
			return &globals->objectives[i];
	}
	return NULL;
}

/* K game_engine_update_objective_holder (@retail 0x15e300) */
void game_engine_halo2_update_objective_holder(
	long object_index)
{
	struct game_engine_halo2_objective *entry;

	if (!game_engine_halo2_get())
		return;
	entry = game_engine_halo2_object_entry(object_index);
	if (entry && entry->carrier_unit_index != NONE)
		entry->carrier_player_index = unit_halo2_get(entry->carrier_unit_index)->controlling_player;
}

/* K game_engine_on_objective_picked_up (@retail 0x15e250) */
void game_engine_halo2_on_objective_picked_up(
	long object_index,
	long unit_index)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	struct game_engine_halo2_objective *entry;

	if (!engine)
		return;
	entry = game_engine_halo2_object_entry(object_index);
	entry->carrier_unit_index = unit_index;
	entry->carrier_player_index = unit_halo2_get(unit_index)->controlling_player;
	weapon_halo2_get(object_index)->status_flags |= 1U << _weapon_halo2_objective_has_carrier_bit;
	if (engine->on_objective_picked_up)
		engine->on_objective_picked_up(object_index, unit_index);
}

/* K game_engine_on_objective_dropped (@retail 0x15e460) */
void game_engine_halo2_on_objective_dropped(
	long object_index,
	long unit_index)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	struct game_engine_halo2_objective *entry = game_engine_halo2_object_entry(object_index);

	weapon_halo2_get(object_index)->status_flags &= (unsigned short)~(1U << _weapon_halo2_objective_has_carrier_bit);
	entry->carrier_unit_index = NONE;
	entry->carrier_player_index = NONE;
	if (engine->on_objective_dropped)
		engine->on_objective_dropped(object_index, unit_index);
}

/* K item_is_below_kill_plane (item_abandonment_tests.cpp @retail
0x162b90): the item (or its carrier's head) below the kill plane of the
scenario's first spawn settings (K s_spawn_influence_settings
kill_plane_height, +0x8); a height of zero turns the test off, and an
item index of zero is never below */
boolean game_engine_halo2_item_is_below_kill_plane(
	long item_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	unsigned char const *settings;
	real height;
	real_point3d position;

	if (!scenario || scenario->spawn_settings.count <= 0 ||
		!(settings = tag_block_halo2_element(&scenario->spawn_settings, 0, GAME_ENGINE_HALO2_SPAWN_SETTINGS_SIZE)))
	{
		return FALSE;
	}
	memcpy(&height, settings + GAME_ENGINE_HALO2_KILL_PLANE_OFFSET, sizeof(height));
	if (height == 0.0f || !item_index)
		return FALSE;
	item_halo2_get_position_or_carrier_head(item_index, &position);
	return height > position.z;
}

/* K game_engine_return_objective (game_engine_shared_rules.cpp @retail
0x15e360): with a game type, the objective item moved to the point, facing
K's forward and up; a carrier drops it first (K unit_drop_weapon, the next
weapon selected), and it moves even if the drop fails. Stopped and its
physics made again there (K object_reset_for_teleport), its loose time and
its ignored unit cleared. (K's lighting cache entry, has_light, comes with
the objects' lighting cache) */
void game_engine_halo2_return_objective(
	real_point3d const *point,
	long object_index)
{
	static real_vector3d const forward = { 1.0f, 0.0f, 0.0f }, up = { 0.0f, 0.0f, 1.0f };
	struct weapon_halo2 *weapon;

	if (!game_engine_halo2_get() || !(weapon = weapon_halo2_get(object_index)))
		return;
	if ((weapon->status_flags >> _weapon_halo2_objective_has_carrier_bit) & 1)
		unit_halo2_drop_weapon(weapon->item.item.unit_index, object_index, TRUE);
	object_halo2_set_position_and_axes(object_index, point, &forward, &up);
	object_halo2_reset_for_teleport(object_index);
	weapon = weapon_halo2_get(object_index);
	weapon->item.item.cleanup_start_time = NONE;
	weapon->item.item.ignore_object_index = NONE;
}

/* K game_engine_register_objective (@retail 0x15e050): one of the eight
entries, and the pickup if a unit holds it already */
void game_engine_halo2_register_objective(
	long object_index,
	short objective_slot)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	struct weapon_halo2 *weapon = weapon_halo2_get(object_index);
	struct game_engine_halo2_objective *entry;

	if (!engine || !weapon || globals->objective_count >= GAME_ENGINE_HALO2_OBJECTIVE_LIMIT)
		return;
	entry = &globals->objectives[globals->objective_count++];
	weapon->status_flags |= 1U << _weapon_halo2_objective_bit;
	weapon->objective_index = objective_slot;
	entry->slot = objective_slot;
	entry->object_index = object_index;
	entry->carrier_unit_index = NONE;
	entry->carrier_player_index = NONE;
	if (engine->on_objective_registered)
		engine->on_objective_registered(object_index);
	if (weapon->item.item.unit_index != NONE)
		game_engine_halo2_on_objective_picked_up(object_index, weapon->item.item.unit_index);
}

/* K game_engine_unregister_objective (@retail 0x15e130): off the list, a
drop first if it has a carrier; the last entry moves into its place. (K
on_objective_removed: no game type here has one) */
void game_engine_halo2_unregister_objective(
	long object_index)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct game_engine_halo2_objective *entry;
	struct weapon_halo2 *weapon;
	long index;

	if (!game_engine_halo2_get() || !(entry = game_engine_halo2_object_entry(object_index)) ||
		!(weapon = weapon_halo2_get(object_index)))
	{
		return;
	}
	if (entry->carrier_unit_index != NONE)
		game_engine_halo2_on_objective_dropped(object_index, weapon->item.item.unit_index);
	weapon = weapon_halo2_get(object_index);
	weapon->status_flags &= (unsigned short)~(1U << _weapon_halo2_objective_bit);
	weapon->objective_index = NONE;
	index = (long)(entry - globals->objectives);
	if (index < globals->objective_count - 1)
		globals->objectives[index] = globals->objectives[globals->objective_count - 1];
	globals->objective_count--;
}

/* K game_engine_delete_all_objectives (@retail 0x15e4d0): every objective
off the list and its deletion asked, from a copy of the list */
void game_engine_halo2_delete_all_objectives(
	void)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	long objects[GAME_ENGINE_HALO2_OBJECTIVE_LIMIT];
	long count = 0, i;

	for (i = 0; i < globals->objective_count; i++)
		objects[count++] = globals->objectives[i].object_index;
	for (i = 0; i < count; i++)
	{
		game_engine_halo2_unregister_objective(objects[i]);
		object_halo2_request_deletion(objects[i]);
	}
}

/* K weapon_get_special_kind: the weapon definition's objective type, 0
for none or not a weapon */
short game_engine_halo2_weapon_objective_type(
	long object_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(object_index);
	struct weapon_definition_halo2 const *definition = weapon ?
		tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->item.object.definition_index) : NULL;

	return definition ? definition->objective_type : 0;
}

/* K game_engine_on_player_at_weapon (game_engine_shared_rules.cpp @retail
0x15e8e0): with a game type, a touched objective goes to the game type
and an ordinary weapon's cleanup timer starts again */
void game_engine_halo2_on_player_at_weapon(
	long object_index,
	long player_index)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();
	struct weapon_halo2 *weapon;
	struct weapon_definition_halo2 const *definition;

	if (!engine || !(weapon = weapon_halo2_get(object_index)))
		return;
	definition = tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->item.object.definition_index);
	if (definition && definition->objective_type)
	{
		if (engine->on_player_at_objective)
			engine->on_player_at_objective(player_index, object_index);
	}
	else
		weapon->item.item.cleanup_start_time = game_engine_halo2_game_time();
}

/* K c_game_engine::meets_objective_conditions, through the game type: a
spawn zone's objective conditions (TRUE by default) */
boolean game_engine_halo2_meets_objective_conditions(
	long player_index,
	unsigned long objective_conditions)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();

	return !engine || !engine->meets_objective_conditions || engine->meets_objective_conditions(player_index, objective_conditions);
}

/* K mp_globals_block()->constants (engine_object_definition.h,
multiplayer_starting_weapons.h s_map_item_constants): the multiplayer
globals' runtime block's item constants (the block at +0x530), NULL
without them */
unsigned char const *game_engine_halo2_map_item_constants(
	void)
{
	struct globals_halo2 *tags = globals_halo2_get();
	unsigned char const *multiplayer, *data;

	if (!tags || tags->multiplayer_globals_tag_index == NONE)
		return NULL;
	multiplayer = tag_get(MULTIPLAYER_GLOBALS_HALO2_TAG, tags->multiplayer_globals_tag_index);
	data = multiplayer ? tag_block_halo2_element((struct tag_block_halo2 const *)(multiplayer + 0x8), 0,
		GAME_ENGINE_HALO2_MULTIPLAYER_DATA_SIZE) : NULL;
	return data ? tag_block_halo2_element((struct tag_block_halo2 const *)(data + GAME_ENGINE_HALO2_MAP_ITEM_CONSTANTS_OFFSET), 0,
		GAME_ENGINE_HALO2_MAP_ITEM_CONSTANTS_SIZE) : NULL;
}

/* K player_find_unit_item_of_type (player_queries.cpp): the first weapon of
the player's unit with this objective type, NONE for none */
long game_engine_halo2_player_find_unit_item_of_type(
	long player_index,
	long objective_type)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct unit_halo2 const *unit;
	long i;

	if (!player || player->unit_index == NONE || !(unit = unit_halo2_get(player->unit_index)))
		return NONE;
	for (i = 0; i < UNIT_HALO2_WEAPON_SLOT_COUNT; i++)
	{
		long item_index = unit->weapon_object_indices[i];

		if (item_index != NONE)
		{
			struct weapon_definition_halo2 const *definition =
				tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, object_halo2_get(item_index)->definition_index);

			if (definition && definition->objective_type == objective_type)
				return item_index;
		}
	}
	return NONE;
}

/* K game_engine_can_pick_up_objective (through the unit's pickup options,
K unit_get_weapon_pickup_options): the game type's say, TRUE by default */
boolean game_engine_halo2_can_pick_up_objective(
	long player_index,
	long object_index)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();

	return !engine || !engine->can_pick_up_objective || engine->can_pick_up_objective(player_index, object_index);
}

/* K game_engine_get()->add_spawn_influences, from spawn_influences_collect */
void game_engine_halo2_add_spawn_influences(
	long player_index,
	struct spawn_influence_halo2_list *list)
{
	struct game_engine_halo2_type const *engine = game_engine_halo2_get();

	if (engine && engine->add_spawn_influences)
		engine->add_spawn_influences(player_index, list);
}

/* K engine_object_definition (engine_object_definition.h): the flag's,
bomb's or ball's tag in the multiplayer globals' runtime block, NONE
without a game type */
long game_engine_halo2_engine_object_definition(
	long engine_object)
{
	struct globals_halo2 *tags = globals_halo2_get();
	unsigned char const *multiplayer, *data;
	long offset, tag_index;

	if (!game_engine_halo2_get() || !tags || tags->multiplayer_globals_tag_index == NONE)
		return NONE;
	multiplayer = tag_get(MULTIPLAYER_GLOBALS_HALO2_TAG, tags->multiplayer_globals_tag_index);
	data = multiplayer ? tag_block_halo2_element((struct tag_block_halo2 const *)(multiplayer + 0x8), 0,
		GAME_ENGINE_HALO2_MULTIPLAYER_DATA_SIZE) : NULL;
	switch (engine_object)
	{
	case _game_engine_halo2_engine_object_flag: offset = 0x4; break;
	case _game_engine_halo2_engine_object_bomb: offset = 0x3C; break;
	case _game_engine_halo2_engine_object_held_item: offset = 0xC; break;
	default: return NONE;
	}
	if (!data)
		return NONE;
	memcpy(&tag_index, data + offset, sizeof(tag_index));
	return tag_index;
}

/* K marker_find_matching (marker_search.cpp @retail 0x19ec40), without a
point (every caller so far passes none): the scenario's markers by type,
base and number (NONE: any), up to maximum_count */
long game_engine_halo2_marker_find_matching(
	short marker_type,
	short team_designator,
	short marker_number,
	long maximum_count,
	long *results)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long count = 0;
	short marker_index;

	if (!scenario)
		return 0;
	for (marker_index = 0; marker_index < scenario->markers.count; marker_index++)
	{
		struct scenario_marker_halo2 const *entry = TAG_BLOCK_HALO2_GET(&scenario->markers, marker_index, struct scenario_marker_halo2);

		if ((marker_type == NONE || marker_type == entry->marker_type) &&
			(team_designator == NONE || team_designator == entry->team_designator) &&
			(marker_number == NONE || marker_number == entry->marker_number) && count < maximum_count)
		{
			results[count++] = marker_index;
		}
	}
	return count;
}

/* K g_scenario->marker_entries[marker_index] */
struct scenario_marker_halo2 const *game_engine_halo2_marker_get(
	long marker_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();

	if (!scenario || marker_index < 0 || marker_index >= scenario->markers.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&scenario->markers, marker_index, struct scenario_marker_halo2);
}

/* K game_engine_damage_scale_between_players (game_engine_shared_rules.cpp
@retail 0x15dec0): the attacker's handicap, the damage and resistance
bonuses, the victim's spawn protection and friendly fire off between
teammates */
real game_engine_halo2_damage_scale_between_players(
	long attacker_index,
	long victim_index)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct player_halo2 const *attacker, *victim;
	real result = 1.0f;

	if (!game_engine_halo2_get() || attacker_index == victim_index || attacker_index == NONE ||
		!(attacker = player_halo2_get(attacker_index)))
	{
		return 1.0f;
	}
	switch (attacker->settings.handicap)
	{
	case _game_engine_halo2_handicap_three_quarters:
		result *= 0.75f;
		break;
	case _game_engine_halo2_handicap_half:
		result *= 0.5f;
		break;
	case _game_engine_halo2_handicap_quarter:
		result *= 0.25f;
		break;
	}
	if (victim_index != NONE && (victim = player_halo2_get(victim_index)) != NULL)
	{
		if (game_engine_halo2_player_has_bonus(attacker_index, _game_engine_halo2_bonus_extra_damage))
			result *= GAME_ENGINE_HALO2_BONUS_DAMAGE_MULTIPLIER;
		if (game_engine_halo2_player_has_bonus(victim_index, _game_engine_halo2_bonus_damage_resistance))
			result *= 0.5f;
		if (victim->spawn_protection_ticks > 0)
			result *= GAME_ENGINE_HALO2_SPAWN_PROTECTION_DAMAGE_SCALE;
		if (!((variant->rule_flags >> _game_engine_halo2_variant_friendly_fire_bit) & 1) &&
			!game_engine_halo2_is_opposing_team(game_engine_halo2_player_team(attacker), game_engine_halo2_player_team(victim)))
		{
			result = 0.0f;
		}
	}
	return result;
}

/* K game_finish_countdown_start (game_loop.cpp @retail 0x1389c0) */
void game_engine_halo2_finish_countdown_start(
	void)
{
	struct main_halo2_current_game *game = game_engine_halo2_game();

	if (!game || game->finish_countdown_started)
		return;
	game->finish_countdown_started = TRUE;
	game->finish_ticks_left = game_engine_halo2_seconds_to_ticks(GAME_ENGINE_HALO2_FINISH_COUNTDOWN_SECONDS);
	game->finish_sound_faded = FALSE;
	game_engine_halo2_finish_started_time = game_engine_halo2_game_time();
}

/* K game_finish_countdown_done (@retail 0x138a10) */
boolean game_engine_halo2_finish_countdown_done(
	void)
{
	struct main_halo2_current_game *game = game_engine_halo2_game();

	return game && game->finish_countdown_started && game->finish_ticks_left == 0;
}

/* K game_finish_countdown_update (@retail 0x138eb0). (The sound classes'
fade, K sound_classes_fade_on_finish, comes with the sound classes) */
void game_engine_halo2_finish_countdown_update(
	void)
{
	struct main_halo2_current_game *game = game_engine_halo2_game();

	if (!game || !game->finish_countdown_started || game->finish_ticks_left <= 0)
		return;
	game->finish_ticks_left--;
	if (!game->finish_sound_faded &&
		GAME_ENGINE_HALO2_FINISH_SOUND_FADE_SECONDS >= (real)game->finish_ticks_left * game_engine_halo2_seconds_per_tick())
	{
		game->finish_sound_faded = TRUE;
	}
}

void game_engine_halo2_describe(
	char const *when,
	void (*print)(char const *format, ...))
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	struct main_halo2_current_game *game = game_engine_halo2_game();
	char line[512];
	long used = 0, index;

	if (!globals || !game_engine_halo2_get())
	{
		print("halo2 game engine: %s: no game type", when);
		return;
	}
	print("halo2 game engine: %s: type %ld, teams %s, round %d state %d (requested %ld), round time %d, finish %s%s%s",
		when, globals->engine_index, game_engine_halo2_is_team_variant() ? "on" : "off", (int)globals->current_round_index,
		(int)globals->round_state, globals->requested_round_state, (int)globals->round_time,
		game->finish_countdown_started ? "started" : "not started",
		game_engine_halo2_finish_countdown_done() ? ", done" : "", globals->has_finished ? ", finished" : "");
	if (!strcmp(when, "start"))
	{
		spawn_influences_halo2_describe(print);
		if (game_engine_halo2_get()->describe_map)
			game_engine_halo2_get()->describe_map(print);
	}
	if (game_engine_halo2_finish_started_time != NONE)
		print("halo2 game engine: %s: the game ended at game time %ld", when, game_engine_halo2_finish_started_time);
	for (index = game_engine_halo2_next_player(NONE, TRUE); index != NONE; index = game_engine_halo2_next_player(index, TRUE))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		struct statborg_halo2_player const *row = &globals->statborg.players[index & 0xFFFF];

		used += snprintf(line + used, sizeof(line) - (size_t)used, "%s player %ld team %d: score %d total %d kills %d deaths %d "
			"suicides %d betrayals %d assists %d, respawn %ld, spawns %d", used ? ";" : "", index & 0xFFFF,
			(int)game_engine_halo2_player_team(player), (int)row->round_score, (int)row->total_score, (int)row->kills,
			(int)row->deaths, (int)row->suicides, (int)row->betrayals, (int)row->assists, player->respawn_ticks,
			(int)player->spawn_count);
		if (used >= (long)sizeof(line) - 1)
			break;
	}
	print("halo2 game engine: %s: scores:%s", when, used ? line : " no players");
	if (game_engine_halo2_is_team_variant())
	{
		long team;

		used = 0;
		for (team = 0; team < GAME_ENGINE_HALO2_TEAM_LIMIT; team++)
		{
			if (!game_engine_halo2_team_has_participated(team))
				continue;
			used += snprintf(line + used, sizeof(line) - (size_t)used, "%s team %ld (base %d): score %d total %d kills %d "
				"betrayals %d", used ? ";" : "", team, (int)game_engine_halo2_find_team_designator(team),
				(int)globals->statborg.teams[team].round_score, (int)globals->statborg.teams[team].total_score,
				(int)globals->statborg.teams[team].kills, (int)globals->statborg.teams[team].betrayals);
			if (used >= (long)sizeof(line) - 1)
				break;
		}
		print("halo2 game engine: %s: teams:%s", when, used ? line : " none");
	}
}

/* (ours, for the log) the spawns since the last line */
static struct
{
	unsigned long pending;
	short location_index[PLAYERS_HALO2_LIMIT];
} game_engine_halo2_spawns;

void game_engine_halo2_note_spawn(
	long player_index,
	short location_index)
{
	game_engine_halo2_spawns.pending |= 1UL << (player_index & 0xF);
	game_engine_halo2_spawns.location_index[player_index & 0xF] = location_index;
}

void game_engine_halo2_log_score_changes(
	long tick,
	void (*print)(char const *format, ...))
{
	static struct statborg_halo2 previous;
	static long previous_round_state = NONE;
	struct game_engine_halo2_globals *globals = game_engine_halo2_match;
	char line[512] = "";
	long used = 0, index;

	if (!globals || !game_engine_halo2_get())
		return;
	for (index = 0; index < PLAYERS_HALO2_LIMIT; index++)
	{
		if (game_engine_halo2_spawns.pending & (1UL << index))
		{
			struct player_halo2 const *player = data_halo2_datum_get_absolute(main_halo2_storage.players, index);
			struct object_halo2 const *unit = player && player->unit_index != NONE ? object_halo2_get(player->unit_index) : NULL;

			print("halo2 game engine: tick %ld, game time %ld, player %ld spawned at start %d%s%.4f %.4f %.4f", tick,
				game_engine_halo2_game_time(), index, (int)game_engine_halo2_spawns.location_index[index], unit ? ": " : "",
				unit ? unit->position.x : 0.0f, unit ? unit->position.y : 0.0f, unit ? unit->position.z : 0.0f);
		}
	}
	game_engine_halo2_spawns.pending = 0;
	/* (ours) the game type's own state, whenever it changes */
	{
		static char previous_state[256];
		struct game_engine_halo2_type const *engine = game_engine_halo2_get();
		char state[256] = "";

		if (engine->describe_state)
			engine->describe_state(state, sizeof(state));
		if (strcmp(state, previous_state))
		{
			strcpy(previous_state, state);
			if (state[0])
				print("halo2 game engine: tick %ld, game time %ld, %s", tick, game_engine_halo2_game_time(), state);
		}
	}
	if (!memcmp(previous.players, globals->statborg.players, sizeof(previous.players)) &&
		!memcmp(previous.teams, globals->statborg.teams, sizeof(previous.teams)) && previous_round_state == globals->round_state)
	{
		return;
	}
	memcpy(&previous, &globals->statborg, sizeof(previous));
	previous_round_state = globals->round_state;
	for (index = game_engine_halo2_next_player(NONE, TRUE); index != NONE; index = game_engine_halo2_next_player(index, TRUE))
	{
		struct statborg_halo2_player const *row = &globals->statborg.players[index & 0xFFFF];

		used += snprintf(line + used, sizeof(line) - (size_t)used, " %ld:%d/%d/%d/%d", index & 0xFFFF, (int)row->round_score,
			(int)row->kills, (int)row->deaths, (int)row->suicides);
		if (used >= (long)sizeof(line) - 1)
			break;
	}
	if (game_engine_halo2_is_team_variant() && used < (long)sizeof(line) - 1)
	{
		long team;

		used += snprintf(line + used, sizeof(line) - (size_t)used, ", teams");
		for (team = 0; team < GAME_ENGINE_HALO2_TEAM_LIMIT && used < (long)sizeof(line) - 1; team++)
			if (game_engine_halo2_team_has_participated(team))
				used += snprintf(line + used, sizeof(line) - (size_t)used, " %ld:%d", team, (int)globals->statborg.teams[team].round_score);
	}
	print("halo2 game engine: tick %ld, game time %ld, round state %d, scores (player:score/kills/deaths/suicides)%s", tick,
		game_engine_halo2_game_time(), (int)globals->round_state, line);
	{
		long index;

		for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
			game_engine_halo2_describe_score_display(index, print);
	}
}

/* ---------- public code: the score display */

static void game_engine_halo2_widen(
	char const *ascii,
	unsigned short *text,
	long capacity)
{
	long i;

	if (capacity <= 0)
		return;
	for (i = 0; ascii[i] && i < capacity - 1; i++)
		text[i] = (unsigned short)(unsigned char)ascii[i];
	text[i] = 0;
}

void game_engine_halo2_format_time(
	long seconds,
	unsigned short *text,
	long capacity)
{
	char minutes_text[16];
	char seconds_text[16];
	char ascii[40];
	long minutes = seconds / GAME_ENGINE_HALO2_SECONDS_PER_MINUTE;
	long remainder = seconds - minutes * GAME_ENGINE_HALO2_SECONDS_PER_MINUTE;

	/* K: a space in place of no minutes, the seconds in two digits */
	if (minutes == 0)
		snprintf(minutes_text, sizeof(minutes_text), " ");
	else
		snprintf(minutes_text, sizeof(minutes_text), "%ld", minutes);
	if (remainder <= 9)
		snprintf(seconds_text, sizeof(seconds_text), "0%ld", remainder);
	else
		snprintf(seconds_text, sizeof(seconds_text), "%ld", remainder);
	snprintf(ascii, sizeof(ascii), "%s:%s", minutes_text, seconds_text);
	game_engine_halo2_widen(ascii, text, capacity);
}

void game_engine_halo2_score_to_text(
	long score,
	unsigned short *text,
	long capacity)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_globals();
	char ascii[16];

	/* K: as a time in the games that count seconds, else as a number */
	switch (globals ? globals->engine_index : NONE)
	{
	case GAME_ENGINE_HALO2_TYPE_ODDBALL:
	case GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL:
	case GAME_ENGINE_HALO2_TYPE_TERRITORIES:
		game_engine_halo2_format_time(score, text, capacity);
		break;
	default:
		snprintf(ascii, sizeof(ascii), "%ld", score);
		game_engine_halo2_widen(ascii, text, capacity);
		break;
	}
}

/* K game_engine_get_clock_text (@retail 0x15ea80): the round clock, zero
when it's negative */
static void game_engine_halo2_get_clock_text(
	unsigned short *text,
	long capacity)
{
	struct game_engine_halo2_globals *globals = game_engine_halo2_globals();
	long seconds = globals && globals->round_time > 0 ? globals->round_time : 0;

	game_engine_halo2_format_time(seconds, text, capacity);
}

boolean game_engine_halo2_build_score_display(
	long player_index,
	struct game_engine_halo2_score_display *display)
{
	struct statborg_halo2 *stats = game_engine_halo2_get_statborg();
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	struct game_engine_halo2_globals *globals = game_engine_halo2_globals();
	struct game_engine_halo2_definition const *engine = game_engine_halo2_get();
	struct player_halo2 *player;
	boolean rounds;
	short team;
	long best = NONE;
	long best_score = GAME_ENGINE_HALO2_LOWEST_DISPLAY_SCORE;
	long score;

	memset(display, 0, sizeof(*display));
	if (player_index == NONE || !stats || !variant || !globals)
		return FALSE;
	player = player_halo2_get(player_index);
	if (!player)
		return FALSE;
	team = game_engine_halo2_player_team(player);
	if (team == NONE)
		return FALSE;
	/* K: a score limit of one counts rounds won */
	rounds = variant->score_limit == 1;
	memcpy(display->name, variant->name, sizeof(display->name));
	display->name[GAME_ENGINE_HALO2_HUD_VARIANT_NAME_CAPACITY - 1] = 0;
	if (engine)
	{
		switch (globals->engine_index)
		{
		case GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG:
			display->score_display_type = _game_engine_halo2_score_display_flag;
			break;
		case GAME_ENGINE_HALO2_TYPE_ASSAULT:
			display->score_display_type = _game_engine_halo2_score_display_bomb;
			break;
		default:
			display->score_display_type = _game_engine_halo2_score_display_normal;
			break;
		}
	}
	else
	{
		display->score_display_type = _game_engine_halo2_score_display_none;
	}
	/* K: the clock only for timed rounds */
	if (variant->round_time_limit == 0)
	{
		display->timer = FALSE;
	}
	else
	{
		display->timer = TRUE;
		game_engine_halo2_get_clock_text(display->timer_text, GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY);
	}
	if (rounds)
	{
		switch (variant->round_limit)
		{
		case _game_engine_halo2_single_round: display->limit = 1; break;
		case _game_engine_halo2_play_two_rounds: display->limit = 2; break;
		case _game_engine_halo2_play_four_rounds: display->limit = 4; break;
		case _game_engine_halo2_play_six_rounds: display->limit = 6; break;
		case _game_engine_halo2_first_to_two_rounds: display->limit = 2; break;
		case _game_engine_halo2_first_to_three_rounds: display->limit = 3; break;
		case _game_engine_halo2_first_to_four_rounds: display->limit = 4; break;
		default: display->limit = 1; break;
		}
	}
	else
	{
		display->limit = variant->score_limit;
	}
	display->teams = game_engine_halo2_is_team_game();
	if (display->teams)
	{
		/* K: against the leading rival team that still has players */
		long other;

		score = rounds ? stats->teams[team].rounds_won : stats->teams[team].round_score;
		display->player_index = NONE;
		display->rival_index = NONE;
		for (other = 0; other < GAME_ENGINE_HALO2_TEAM_LIMIT; other++)
		{
			if (other != team && game_engine_halo2_team_has_players(other))
			{
				long candidate = rounds ? stats->teams[other].rounds_won : stats->teams[other].round_score;

				if (candidate > best_score)
				{
					best = other;
					best_score = candidate;
				}
			}
		}
		if (best != NONE)
		{
			game_engine_halo2_score_to_text(best_score, display->rival_text, GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY);
			player_halo2_team_color((short)best, &display->rival_color);
			display->rival_score = best_score;
			display->leading = score > best_score;
			display->rival = TRUE;
		}
		else
		{
			display->rival = FALSE;
			display->leading = TRUE;
		}
		game_engine_halo2_score_to_text(score, display->score_text, GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY);
		display->score = score;
		player_halo2_team_color(team, &display->color);
	}
	else
	{
		/* K: against the leading remaining opponent, in their primary color;
		a tie leaves the player without the lead */
		real_rgb_color colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT];
		long index;

		score = rounds ? stats->players[player_index & 0xFFFF].rounds_won : stats->players[player_index & 0xFFFF].round_score;
		display->player_index = player_index;
		for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
		{
			if (index != player_index)
			{
				long candidate = rounds ? stats->players[index & 0xFFFF].rounds_won : stats->players[index & 0xFFFF].round_score;

				if (candidate > best_score)
				{
					best = index;
					best_score = candidate;
				}
			}
		}
		if (best != NONE)
		{
			struct player_halo2 *other = player_halo2_get(best);

			game_engine_halo2_score_to_text(best_score, display->rival_text, GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY);
			player_halo2_get_colors(&other->settings.appearance, NONE, colors);
			display->rival_color = colors[0];
			display->rival_score = best_score;
			display->rival_index = best;
			display->leading = score > best_score;
			display->rival = TRUE;
		}
		else
		{
			display->rival = FALSE;
			display->leading = TRUE;
		}
		game_engine_halo2_score_to_text(score, display->score_text, GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY);
		display->score = score;
		player_halo2_get_colors(&player->settings.appearance, NONE, colors);
		display->color = colors[0];
	}
	/* K: with no score limit, the bars' scale is the higher score, at least one */
	if (!rounds && display->limit == 0)
	{
		display->limit = display->rival_score > display->score ? display->rival_score : display->score;
		if (display->limit < 1)
			display->limit = 1;
	}
	/* K: Territories' bars, a territory with a marker each */
	display->zone_count = 0;
	if (globals->engine_index == GAME_ENGINE_HALO2_TYPE_TERRITORIES)
		game_engine_halo2_territories_score_zones(display);
	/* K: the charge bar, the bomb in hand's arming or the territory's
	progress; (ours) K fills it also when the display can't be drawn */
	if (player->unit_index != NONE)
	{
		long weapon = unit_halo2_current_weapon(player->unit_index);

		if (game_engine_halo2_is_assault_bomb(weapon))
		{
			real charge = game_engine_halo2_assault_bomb_arming_progress(weapon);

			if (charge > 0.0f)
			{
				display->charge = TRUE;
				display->charge_fraction = charge;
			}
		}
		else if (globals->engine_index == GAME_ENGINE_HALO2_TYPE_TERRITORIES &&
			game_engine_halo2_territories_player_charge(player_index, &display->charge_fraction))
		{
			display->charge = TRUE;
		}
	}
	return TRUE;
}

void game_engine_halo2_describe_score_display(
	long player_index,
	void (*print)(char const *format, ...))
{
	struct game_engine_halo2_score_display display;
	char score_text[GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY];
	char rival_text[GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY];
	char timer_text[GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY];
	long i;

	if (!game_engine_halo2_build_score_display(player_index, &display))
	{
		print("halo2 game engine: score display: player %ld: none", player_index & 0xFFFF);
		return;
	}
	for (i = 0; i < GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY; i++)
	{
		score_text[i] = (char)display.score_text[i];
		rival_text[i] = (char)display.rival_text[i];
		timer_text[i] = (char)display.timer_text[i];
	}
	score_text[i - 1] = rival_text[i - 1] = timer_text[i - 1] = 0;
	{
		char zones[GAME_ENGINE_HALO2_HUD_ZONE_CAPACITY * 24] = "";
		long used = 0;

		for (i = 0; i < display.zone_count && used < (long)sizeof(zones) - 1; i++)
			used += snprintf(zones + used, sizeof(zones) - (size_t)used, " %06lx:%.3f", display.zone_colors[i] & 0xFFFFFF,
				display.zone_progress[i]);
		print("halo2 game engine: score display: player %ld: %s, score \"%s\" of %ld, %s, rival %s \"%s\", timer %s \"%s\", "
			"color %.3f %.3f %.3f, charge %s %.3f, zones %ld%s",
			player_index & 0xFFFF, display.teams ? "teams" : "free for all", score_text, display.limit,
			display.leading ? "leading" : "not leading", display.rival ? "yes" : "no", rival_text,
			display.timer ? "yes" : "no", timer_text, display.color.red, display.color.green, display.color.blue,
			display.charge ? "yes" : "no", display.charge_fraction, display.zone_count, zones);
	}
}

#endif
