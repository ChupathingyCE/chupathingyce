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
	GAME_RESULTS_HALO2_MEDAL_COUNT = 32,
	GAME_RESULTS_HALO2_PLAYER_COUNT = 16,
	GAME_RESULTS_HALO2_TEAM_COUNT = 8,
	GAME_RESULTS_HALO2_STATISTIC_COUNT = 45,
};

/* K e_game_statistic, the named ones */
enum
{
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
/* (ours) the results from zero at the game's start */
void game_results_halo2_reset(void);

#endif

#endif
