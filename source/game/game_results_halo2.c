/*
GAME_RESULTS_HALO2.C

Halo 2's game results (game_results_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/game_results_recording.cpp,
K/src/game_rules/game_engine_shared_rules.cpp; each function cites its
original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_results_halo2.h"

#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K damage.h and the modifiers (game_engine_halo2.c has the same) */
	GAME_RESULTS_HALO2_DAMAGE_COLLISION = 2,
	GAME_RESULTS_HALO2_DAMAGE_SNIPER_FIRST = 0xD,
	GAME_RESULTS_HALO2_DAMAGE_SNIPER_SECOND = 0xE,
	GAME_RESULTS_HALO2_DAMAGE_STICKY = 0x16,
	GAME_RESULTS_HALO2_MODIFIER_STEALTH_OR_STUCK = 2,
	GAME_RESULTS_HALO2_MODIFIER_COLLISION = 3,
	/* K g_game_results_statistic_table's medal ranges */
	GAME_RESULTS_HALO2_MEDAL_MAXIMUM = 1023,
};

/* K g_game_results_statistic_table (game_results_record_and_updates.cpp):
the players' and teams' statistics, their names and highest values (every
one's lowest is zero) */
static struct
{
	char const *name;
	long maximum;
} const game_results_halo2_statistic_table[GAME_RESULTS_HALO2_STATISTIC_COUNT] = {
	{ "games-played", 1 }, { "games-quit", 1 }, { "games-disconnected", 1 }, { "games-completed", 1 },
	{ "games-won", 1 }, { "games-tied", 1 }, { "rounds-won", 32 }, { "kills", 1023 }, { "assists", 1023 },
	{ "deaths", 1023 }, { "betrayals", 1023 }, { "suicides", 1023 }, { "most-kills-in-a-row", 255 },
	{ "seconds-alive", 32767 }, { "ctf-flag-scores", 1023 }, { "ctf-flag-grabs", 1023 },
	{ "ctf-flag-carrier-kills", 1023 }, { "ctf-flag-returns", 1023 }, { "ctf-bomb-scores", 1023 },
	{ "ctf-bomb-plants", 1023 }, { "ctf-bomb-carrier-kills", 1023 }, { "ctf-bomb-grabs", 1023 },
	{ "ctf-bomb-returns", 1023 }, { "oddball-time-with-ball", 32767 }, { "oddball-unused", 1023 },
	{ "oddball-kills-as-carrier", 32767 }, { "oddball-ball-carrier-kills", 1023 }, { "king-time-on-hill", 32767 },
	{ "king-total-control-time", 32767 }, { "king-unused", 1023 }, { "king-unused", 32767 }, { "unused", 1023 },
	{ "unused", 32767 }, { "unused", 32767 }, { "unused", 1023 }, { "unused", 1023 }, { "unused", 1023 },
	{ "unused", 1023 }, { "juggernaut-kills", 1023 }, { "juggernaut-kills-as-juggernaut", 1023 },
	{ "juggernaut-total-control-time", 32767 }, { "juggernaut-unused", 1023 }, { "juggernaut-unused", 32767 },
	{ "territories-taken", 1023 }, { "territories-lost", 1023 },
};

/* ---------- globals */

/* K g_game_results.counters.player_counters' medals (ours: the medals
alone until the whole record comes) */
static long game_results_halo2_medals[GAME_RESULTS_HALO2_PLAYER_COUNT][GAME_RESULTS_HALO2_MEDAL_COUNT];
/* K g_game_results.counters: the players' and the teams' statistics */
static long game_results_halo2_player_statistics[GAME_RESULTS_HALO2_PLAYER_COUNT][GAME_RESULTS_HALO2_STATISTIC_COUNT];
static long game_results_halo2_team_statistics[GAME_RESULTS_HALO2_TEAM_COUNT][GAME_RESULTS_HALO2_STATISTIC_COUNT];

static long game_results_halo2_pin(
	long value,
	long maximum)
{
	return value < 0 ? 0 : value > maximum ? maximum : value;
}

/* ---------- public code */

void game_results_halo2_reset(
	void)
{
	memset(game_results_halo2_medals, 0, sizeof(game_results_halo2_medals));
	memset(game_results_halo2_player_statistics, 0, sizeof(game_results_halo2_player_statistics));
	memset(game_results_halo2_team_statistics, 0, sizeof(game_results_halo2_team_statistics));
}

/* K game_results_add_statistic (game_results_record_and_updates.cpp
@retail 0x1967d0): a player's, a team's or both (NONE leaves one out),
within the statistic's range */
void game_results_halo2_add_statistic(
	long player_slot,
	long team_index,
	long statistic_index,
	long delta)
{
	long maximum;

	if (statistic_index < 0 || statistic_index >= GAME_RESULTS_HALO2_STATISTIC_COUNT)
		return;
	maximum = game_results_halo2_statistic_table[statistic_index].maximum;
	if (player_slot >= 0 && player_slot < GAME_RESULTS_HALO2_PLAYER_COUNT)
	{
		long *counter = &game_results_halo2_player_statistics[player_slot][statistic_index];

		*counter = game_results_halo2_pin(*counter + delta, maximum);
		platform_log("halo2 game results: player %ld %s now %ld", player_slot,
			game_results_halo2_statistic_table[statistic_index].name, *counter);
	}
	if (team_index >= 0 && team_index < GAME_RESULTS_HALO2_TEAM_COUNT)
	{
		long *counter = &game_results_halo2_team_statistics[team_index][statistic_index];

		*counter = game_results_halo2_pin(*counter + delta, maximum);
		platform_log("halo2 game results: team %ld %s now %ld", team_index,
			game_results_halo2_statistic_table[statistic_index].name, *counter);
	}
}

/* K game_results_peek_statistic (@retail 0x196960): the team's if given */
long game_results_halo2_peek_statistic(
	long player_slot,
	long statistic_index,
	long team_index)
{
	long result = NONE;

	if (statistic_index < 0 || statistic_index >= GAME_RESULTS_HALO2_STATISTIC_COUNT)
		return NONE;
	if (player_slot >= 0 && player_slot < GAME_RESULTS_HALO2_PLAYER_COUNT)
		result = game_results_halo2_player_statistics[player_slot][statistic_index];
	if (team_index >= 0 && team_index < GAME_RESULTS_HALO2_TEAM_COUNT)
		result = game_results_halo2_team_statistics[team_index][statistic_index];
	return result;
}

char const *game_results_halo2_statistic_name(
	long statistic_index)
{
	return statistic_index >= 0 && statistic_index < GAME_RESULTS_HALO2_STATISTIC_COUNT ?
		game_results_halo2_statistic_table[statistic_index].name : "";
}

void game_results_halo2_add_medal(
	long player_slot,
	long medal_index,
	long delta)
{
	long value;

	if (player_slot < 0 || player_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT || medal_index < 0 ||
		medal_index >= GAME_RESULTS_HALO2_MEDAL_COUNT)
		return;
	value = game_results_halo2_medals[player_slot][medal_index] + delta;
	game_results_halo2_medals[player_slot][medal_index] = value < 0 ? 0 : value > GAME_RESULTS_HALO2_MEDAL_MAXIMUM ?
		GAME_RESULTS_HALO2_MEDAL_MAXIMUM : value;
	platform_log("halo2 game results: player %ld medal %ld now %ld", player_slot, medal_index,
		game_results_halo2_medals[player_slot][medal_index]);
}

long game_results_halo2_medal_count(
	long player_slot,
	long medal_index)
{
	if (player_slot < 0 || player_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT || medal_index < 0 ||
		medal_index >= GAME_RESULTS_HALO2_MEDAL_COUNT)
		return 0;
	return game_results_halo2_medals[player_slot][medal_index];
}

void game_results_halo2_kill_medals(
	long attacker_slot,
	long chain,
	long streak,
	long damage_type,
	long damage_modifier,
	boolean melee)
{
	if (chain >= 7)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_chain_7, 1);
	else if (chain == 6)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_chain_6, 1);
	else if (chain == 5)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_chain_5, 1);
	else if (chain == 4)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_chain_4, 1);
	else if (chain == 3)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_chain_3, 1);
	else if (chain == 2)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_chain_2, 1);
	if (streak == 5)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_streak_5, 1);
	else if (streak == 10)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_streak_10, 1);
	else if (streak == 15)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_streak_15, 1);
	else if (streak == 20)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_streak_20, 1);
	else if (streak == 25)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_streak_25, 1);
	if (damage_type == GAME_RESULTS_HALO2_DAMAGE_SNIPER_FIRST || damage_type == GAME_RESULTS_HALO2_DAMAGE_SNIPER_SECOND)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_sniper_kill, 1);
	if (damage_type == GAME_RESULTS_HALO2_DAMAGE_COLLISION || damage_modifier == GAME_RESULTS_HALO2_MODIFIER_COLLISION)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_collision, 1);
	if (damage_type == GAME_RESULTS_HALO2_DAMAGE_STICKY && damage_modifier == GAME_RESULTS_HALO2_MODIFIER_STEALTH_OR_STUCK)
		game_results_halo2_add_medal(attacker_slot, _medal_halo2_stuck, 1);
	if (melee)
		game_results_halo2_add_medal(attacker_slot, damage_modifier == GAME_RESULTS_HALO2_MODIFIER_STEALTH_OR_STUCK ?
			_medal_halo2_stealth : _medal_halo2_melee, 1);
}

#endif
