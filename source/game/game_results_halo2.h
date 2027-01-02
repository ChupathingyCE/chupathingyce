/*
GAME_RESULTS_HALO2.H

Halo 2's game results (kind 1 beside Halo 1's game engine): what a
multiplayer match records for the post-game carnage report: each player's
medals (a double kill, a killing spree, a flag taken) and statistics.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/game_rules/game_results_queries.h,
K/src/game_rules/game_results_recording.cpp,
K/src/game_rules/game_engine_shared_rules.cpp (game_engine_player_death's
medals).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GAME_RESULTS_HALO2_H
#define __GAME_RESULTS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

/* ---------- constants */

/* K e_game_medal */
enum
{
	_medal_halo2_chain_2 = 0,
	_medal_halo2_chain_3,
	_medal_halo2_chain_4,
	_medal_halo2_chain_5,
	_medal_halo2_chain_6,
	_medal_halo2_chain_7,
	_medal_halo2_sniper_kill,
	_medal_halo2_collision,
	_medal_halo2_melee,
	_medal_halo2_stealth,
	_medal_halo2_boarding = 11,
	_medal_halo2_stuck,
	_medal_halo2_streak_5,
	_medal_halo2_streak_10,
	_medal_halo2_streak_15,
	_medal_halo2_streak_20,
	_medal_halo2_streak_25,
	_medal_halo2_ctf_flag_grab,
	_medal_halo2_ctf_flag_carrier_kill,
	_medal_halo2_ctf_flag_returned,
	_medal_halo2_assault_bomb_planted,
	_medal_halo2_assault_bomb_carrier_kill,
	GAME_RESULTS_HALO2_MEDAL_COUNT = 32,               /* K k_game_medal_count */
	GAME_RESULTS_HALO2_PLAYER_COUNT = 16,              /* K k_results_slot_count */
	GAME_RESULTS_HALO2_TEAM_COUNT = 16,                /* K k_results_slot_count: the team rows */
	GAME_RESULTS_HALO2_STATISTIC_COUNT = 45,           /* K k_results_statistic_count */
	GAME_RESULTS_HALO2_DAMAGE_CATEGORIES = 45,         /* K k_results_damage_categories */
	GAME_RESULTS_HALO2_CATEGORY_STATISTICS = 7,        /* K k_results_category_statistics */
	GAME_RESULTS_HALO2_PAIR_STATISTICS = 2,            /* K k_results_pair_statistics */
	GAME_RESULTS_HALO2_PLAYER_STRIDE = 0x1B5,          /* K k_results_player_stride */
	GAME_RESULTS_HALO2_EVENT_CAPACITY = 1000,          /* K k_results_event_capacity */
};

/* K e_game_category_statistic, e_versus_statistic */
enum
{
	_game_category_statistic_halo2_kills = 0,
	_game_category_statistic_halo2_deaths,
	_game_category_statistic_halo2_betrayals,
	_game_category_statistic_halo2_suicides,
	_game_category_statistic_halo2_shots_fired,
	_game_category_statistic_halo2_shots_hit,
	_game_category_statistic_halo2_headshots,
	_versus_statistic_halo2_kills = 0,
	_versus_statistic_halo2_deaths = 1
};

/* K e_result_event_type and e_result_objective_type */
enum
{
	_game_results_halo2_event_kill = 1,
	_game_results_halo2_event_objective_holder = 2,
	_game_results_halo2_event_flag_score = 3,
	_game_results_halo2_objective_flag = 1,
	_game_results_halo2_objective_bomb,
	_game_results_halo2_objective_ball,
	_game_results_halo2_objective_hill
};

/* K s_game_results_player_view's active, machine, team, standing and score */
struct game_results_halo2_player
{
	boolean active;
	unsigned char machine_slot;
	signed char team_index;
	signed char standing;
	short score;
};

/* K s_game_results_team_entry's active, standing and score */
struct game_results_halo2_team
{
	boolean active;
	unsigned char standing;
	short score;
};

/* K s_result_event: a kill (both positions) or an objective's holder or score */
struct game_results_halo2_event
{
	unsigned char type;
	unsigned char player_index;
	unsigned char other_player_index;
	real_point3d position;
	real_point3d other_position;
	long objective_index;
	long objective_type;
	long damage_category;
	long time_seconds;
};

/* K e_game_statistic, the named ones */
enum
{
	_game_statistic_halo2_games_played = 0,
	_game_statistic_halo2_games_completed = 3,
	_game_statistic_halo2_games_won = 4,
	_game_statistic_halo2_rounds_won = 6,
	_game_statistic_halo2_kills = 7,
	_game_statistic_halo2_assists = 8,
	_game_statistic_halo2_deaths = 9,
	_game_statistic_halo2_betrayals = 10,
	_game_statistic_halo2_suicides = 11,
	_game_statistic_halo2_longest_kill_streak = 12,
	_game_statistic_halo2_seconds_alive = 13,
	_game_statistic_halo2_flag_scores = 14,
	_game_statistic_halo2_flags_grabbed = 15,
	_game_statistic_halo2_flag_carriers_killed = 16,
	_game_statistic_halo2_flag_returns = 17,
	_game_statistic_halo2_bomb_scores = 18,
	_game_statistic_halo2_bomb_plants = 19,
	_game_statistic_halo2_bomb_carriers_killed = 20,
	_game_statistic_halo2_bombs_grabbed = 21,
	_game_statistic_halo2_bomb_returns = 22,
	_game_statistic_halo2_time_with_ball = 23,
	_game_statistic_halo2_kills_as_ball_carrier = 25,
	_game_statistic_halo2_ball_carriers_killed = 26,
	_game_statistic_halo2_kills_from_the_hill = 27,
	_game_statistic_halo2_kills_of_hill_occupants = 28,
	_game_statistic_halo2_juggernauts_killed = 38,
	_game_statistic_halo2_kills_as_juggernaut = 39,
	_game_statistic_halo2_juggernaut_time = 40,
	_game_statistic_halo2_territories_taken = 43,
	_game_statistic_halo2_territories_lost = 44,
};

/* ---------- prototypes/GAME_RESULTS_HALO2.C */

/* K game_results_add_medal (game_results_recording.cpp @retail 0x1970a0) */
void game_results_halo2_add_medal(long player_slot, long medal_index, long delta);
/* K game_engine_player_death's medals (@retail 0x15ce70): the rapid
kills', the streak's and the kill's way, for a credited kill */
void game_results_halo2_kill_medals(long attacker_slot, long chain, long streak, long damage_type, long damage_modifier,
	boolean melee);
/* K game_results_get_player_medal_count (without K's final test) */
long game_results_halo2_medal_count(long player_slot, long medal_index);
/* K game_results_add_statistic (@retail 0x1967d0): NONE leaves the
player or the team out */
void game_results_halo2_add_statistic(long player_slot, long team_index, long statistic_index, long delta);
/* K game_results_peek_statistic (@retail 0x196960) */
long game_results_halo2_peek_statistic(long player_slot, long statistic_index, long team_index);
char const *game_results_halo2_statistic_name(long statistic_index);
/* (ours) the results from zero at the map's start */
void game_results_halo2_reset(void);
/* K game_results_start (game_results_record_and_updates.cpp @retail 0x195a40) */
void game_results_halo2_start(void);
/* K game_results_mark_active_teams (@retail 0x196780) */
void game_results_halo2_mark_active_teams(void);
/* K game_results_update (@retail 0x195ed0): each tick; the standings
when the scores changed */
void game_results_halo2_update(boolean scores_changed);
/* K game_results_finish (@retail 0x196390) and finish_incomplete (@retail 0x195e90) */
void game_results_halo2_finish(void);
void game_results_halo2_finish_incomplete(void);
/* K game_results_set_player_score (@retail 0x196ab0), set_team_score (@retail 0x196b00) */
void game_results_halo2_set_player_score(long player_slot, long score, short standing);
void game_results_halo2_set_team_score(long team, long score, char standing);
/* K game_results_set_statistic (@retail 0x1968b0), get_statistic (@retail 0x1969a0) */
void game_results_halo2_set_statistic(long player_slot, long team_index, long statistic_index, long value);
long game_results_halo2_get_statistic(long player_slot, long team_index, long statistic_index);
/* K game_results_add_versus_statistic (@retail 0x196dd0), get_player_versus_statistic (@retail 0x196a50) */
void game_results_halo2_add_versus_statistic(long player_slot, long statistic_index, long opponent_slot, long delta);
long game_results_halo2_versus_statistic(long player_slot, long opponent_slot, long statistic_index);
/* K game_results_add_category_statistic (@retail 0x196e60),
get_player_category_statistic (@retail 0x1969d0), category_from_damage_type (@retail 0x196ef0) */
void game_results_halo2_add_category_statistic(long player_slot, long statistic_index, long damage_category, long delta);
long game_results_halo2_category_statistic(long player_slot, long statistic_index, long damage_category);
long game_results_halo2_category_from_damage_type(long damage_code);
/* K game_results_record_kill (@retail 0x197160), record_flag_score
(@retail 0x197210), record_objective_holder (@retail 0x1972a0) */
void game_results_halo2_record_kill(long killer_index, long victim_index, long damage_code);
void game_results_halo2_record_flag_score(long player_index, long objective_type, long objective_index);
void game_results_halo2_record_objective_holder(long player_index, long objective_type, long objective_index);
/* the roster, the teams and whether the record is final */
struct game_results_halo2_player const *game_results_halo2_player(long player_slot);
struct game_results_halo2_team const *game_results_halo2_team(long team);
boolean game_results_halo2_is_final(void);
boolean game_results_halo2_is_open(void);
/* (ours) the record for the logs, with its hash */
void game_results_halo2_describe(void (*print)(char const *format, ...));

#endif

#endif
