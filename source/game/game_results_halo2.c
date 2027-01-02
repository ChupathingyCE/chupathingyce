/*
GAME_RESULTS_HALO2.C

Halo 2's game results (game_results_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/game_results_recording.cpp,
K/src/game_rules/game_results_record_and_updates.cpp,
K/src/game_rules/game_results_queries.cpp,
K/src/game_rules/game_engine_shared_rules.cpp; each function cites its
original. Not here: the host's updates of the record to its clients (K
game_results_build_update, apply_update: every machine here runs the
host's ticks and records the same), the online report and upload, and
the postgame screen's rows (K postgame_statistics_build_rows).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_results_halo2.h"
#include "game/game_engine_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "game/game_variants_halo2.h"
#include "game/players_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"

#include <stdio.h>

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
	GAME_RESULTS_HALO2_DAMAGE_KIND_COUNT = 41,
	GAME_RESULTS_HALO2_DAMAGE_REPORTING_MASK = 0x3F, /* K k_damage_reporting_mask */
	/* K k_first_damage_range, k_first_pair_range, k_first_medal_range */
	GAME_RESULTS_HALO2_FIRST_DAMAGE_RANGE = GAME_RESULTS_HALO2_STATISTIC_COUNT,
	GAME_RESULTS_HALO2_FIRST_PAIR_RANGE = GAME_RESULTS_HALO2_FIRST_DAMAGE_RANGE + GAME_RESULTS_HALO2_CATEGORY_STATISTICS,
	GAME_RESULTS_HALO2_FIRST_MEDAL_RANGE = GAME_RESULTS_HALO2_FIRST_PAIR_RANGE + GAME_RESULTS_HALO2_PAIR_STATISTICS,
	GAME_RESULTS_HALO2_RANGE_COUNT = GAME_RESULTS_HALO2_FIRST_MEDAL_RANGE + GAME_RESULTS_HALO2_MEDAL_COUNT,
	/* K s_game_results_snapshot: in each player row, the medals after the
	statistics, then for each category a flag word and seven counters */
	GAME_RESULTS_HALO2_MEDAL_OFFSET = GAME_RESULTS_HALO2_STATISTIC_COUNT,
	GAME_RESULTS_HALO2_DAMAGE_OFFSET = GAME_RESULTS_HALO2_MEDAL_OFFSET + GAME_RESULTS_HALO2_MEDAL_COUNT + 1,
	GAME_RESULTS_HALO2_DAMAGE_STRIDE = GAME_RESULTS_HALO2_CATEGORY_STATISTICS + 1,
	GAME_RESULTS_HALO2_NO_OTHER_PLAYER = 0xFF,     /* K k_no_other_player */
	GAME_RESULTS_HALO2_HOLDER_SECONDS = 3,         /* K k_holder_time_threshold_seconds */
	GAME_RESULTS_HALO2_NO_STANDING = 0xFF,         /* K k_no_result_standing */
	GAME_RESULTS_HALO2_MINIMUM_SCORE = -0x8000,    /* K k_minimum_result_score */
	GAME_RESULTS_HALO2_MAXIMUM_SCORE = 0x7FFF,     /* K k_maximum_result_score */
};

/* K g_game_results_statistic_table (game_results_record_and_updates.cpp):
the ranges of the players' and teams' statistics (0 to 44), the damage
categories' counters (45 to 51), the counts between players (52, 53) and
the medals (54 to 85); every one's lowest is zero */
static struct
{
	char const *name;
	long maximum;
} const game_results_halo2_statistic_table[GAME_RESULTS_HALO2_RANGE_COUNT] = {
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
	{ "damage-kills", 1023 }, { "damage-deaths", 1023 }, { "damage-betrayals", 1023 }, { "damage-suicides", 1023 },
	{ "damage-shots-fire", 32767 }, { "damage-shots-hit", 32767 }, { "damage-headshots", 32767 },
	{ "player-vs-player-kills", 1023 }, { "player-vs-player-deaths", 1023 },
	{ "medeal-multiple-kill-2", 1023 }, { "medeal-multiple-kill-3", 1023 }, { "medeal-multiple-kill-4", 1023 },
	{ "medeal-multiple-kill-5", 1023 }, { "medeal-multiple-kill-6", 1023 }, { "medeal-multiple-kill-7-or-more", 1023 },
	{ "medeal-sniper-kill", 1023 }, { "medeal-collision-kill", 1023 }, { "medeal-bash-kill", 1023 },
	{ "medeal-stealth-kill", 1023 }, { "medeal-killed-vehicle", 1023 }, { "medeal-boarded-vehicle", 1023 },
	{ "medeal-grenade-stick", 1023 }, { "medeal-5-kills-in-a-row", 1023 }, { "medeal-10-kills-in-a-row", 1023 },
	{ "medeal-15-kills-in-a-row", 1023 }, { "medeal-20-kills-in-a-row", 1023 }, { "medeal-25-kills-in-a-row", 1023 },
	{ "ctf-flag-grab", 1023 }, { "ctf-flag-carrier-kill", 1023 }, { "ctf-flag-returned", 1023 },
	{ "ctf-bomb-planted", 1023 }, { "ctf-bomb-carrier-kill", 1023 }, { "ctf-bomb-defused", 1023 },
	{ "unused1", 1023 }, { "unused2", 1023 }, { "unused3", 1023 }, { "unused4", 1023 }, { "unused5", 1023 },
	{ "unused6", 1023 }, { "unused7", 1023 }, { "unused8", 1023 },
};

/* K game_results_category_from_damage_type (game_results_recording.cpp
@retail 0x196ef0): the category of each damage kind (the code's low six
bits); kinds above 40 count as kind 0's */
static unsigned char const game_results_halo2_damage_categories[GAME_RESULTS_HALO2_DAMAGE_KIND_COUNT] = {
	0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 18, 19, 15,
	22, 23, 24, 25, 26, 40, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 20,
	21,
};

/* ---------- globals */

/* K g_game_results (game_results_object.h): (ours) the recorder's state,
the roster's active, team, standing and score, the teams, the counters
and the events; K's matchmaking, identities, variant copy, map path and
machine records aren't kept (no online services here) */
static struct
{
	boolean enabled;
	boolean locked;
	unsigned long next_event_index;
	long event_time;
	boolean valid;
	boolean final;
	boolean is_incomplete;
	boolean team_mode;
	long game_type;
	boolean has_start_time;
	long start_time;
	boolean has_end_time;
	long end_time;
	struct game_results_halo2_player players[GAME_RESULTS_HALO2_PLAYER_COUNT];
	struct game_results_halo2_team teams[GAME_RESULTS_HALO2_TEAM_COUNT];
	/* K s_game_results_counters: 15-bit values */
	unsigned short player_counters[GAME_RESULTS_HALO2_PLAYER_COUNT][GAME_RESULTS_HALO2_PLAYER_STRIDE];
	unsigned short pairs[GAME_RESULTS_HALO2_PLAYER_COUNT][GAME_RESULTS_HALO2_PLAYER_COUNT][GAME_RESULTS_HALO2_PAIR_STATISTICS];
	unsigned short team_counters[GAME_RESULTS_HALO2_TEAM_COUNT][GAME_RESULTS_HALO2_STATISTIC_COUNT];
	struct game_results_halo2_event events[GAME_RESULTS_HALO2_EVENT_CAPACITY];
} game_results_halo2;

/* ---------- private code */

static unsigned short game_results_halo2_pin(
	long value,
	long range)
{
	long maximum = game_results_halo2_statistic_table[range].maximum;

	return (unsigned short)(value < 0 ? 0 : value > maximum ? maximum : value);
}

static boolean game_results_halo2_recording(
	void)
{
	return game_results_halo2.enabled && !game_results_halo2.locked;
}

/* (ours) the results' clock: the game's seconds, where K reads the wall
clock (time(NULL)); the machines of a game run the same ticks, so their
records agree */
static long game_results_halo2_now(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time && time->ticks_per_second > 0 ? time->game_time / time->ticks_per_second : 0;
}

/* K player_get_body_position (game_results_record_and_updates.cpp
@retail 0x1994d0): the current unit's, else the previous one's */
static boolean game_results_halo2_body_position(
	long player_index,
	real_point3d *position)
{
	struct player_halo2 const *player = player_halo2_get_by_slot(player_index & 0xFFFF);
	long unit_index;

	if (!player)
		return FALSE;
	unit_index = player->unit_index != NONE ? player->unit_index : player->previous_unit_index;
	if (unit_index == NONE || !object_halo2_get(unit_index))
		return FALSE;
	object_halo2_world_position(unit_index, position);
	return TRUE;
}

/* K game_results_append_event (@retail 0x197120): over the oldest once full */
static void game_results_halo2_append_event(
	struct game_results_halo2_event const *event)
{
	if (!game_results_halo2_recording())
		return;
	game_results_halo2.events[game_results_halo2.next_event_index] = *event;
	game_results_halo2.next_event_index = (game_results_halo2.next_event_index + 1) % GAME_RESULTS_HALO2_EVENT_CAPACITY;
}

static void game_results_halo2_event_begin(
	struct game_results_halo2_event *event,
	long type,
	long player_index,
	long other_player_index)
{
	memset(event, 0, sizeof(*event));
	event->type = (unsigned char)type;
	event->player_index = (unsigned char)player_index;
	event->other_player_index = (unsigned char)other_player_index;
	event->time_seconds = game_results_halo2_now() - game_results_halo2.start_time;
}

/* ---------- public code: the record */

void game_results_halo2_reset(
	void)
{
	memset(&game_results_halo2, 0, sizeof(game_results_halo2));
}

/* K game_results_start (game_results_record_and_updates.cpp @retail
0x195a40): the roster from the game's players, the teams of a team game
unranked, and recording on (K: not on a distributed client, which takes
the host's record; ours records on every machine, all running the
host's ticks) */
void game_results_halo2_start(
	void)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	long index;

	game_results_halo2_reset();
	game_results_halo2.event_time = game_results_halo2_now();
	if (!game_engine_halo2_get() || !variant)
		return;
	game_results_halo2.game_type = variant->engine_type;
	for (index = 0; index < GAME_RESULTS_HALO2_PLAYER_COUNT; index++)
	{
		struct player_halo2 const *player = player_halo2_get_by_slot(index);
		struct game_results_halo2_player *record = &game_results_halo2.players[index];

		record->active = player != NULL;
		record->team_index = player ? (signed char)game_engine_halo2_player_team(player) : NONE;
		/* (ours) K's machine slots: the machines aren't recorded */
		record->machine_slot = GAME_RESULTS_HALO2_NO_OTHER_PLAYER;
	}
	game_results_halo2.team_mode = game_engine_halo2_is_team_variant();
	if (game_results_halo2.team_mode)
	{
		for (index = 0; index < GAME_RESULTS_HALO2_PLAYER_COUNT; index++)
		{
			struct game_results_halo2_player const *record = &game_results_halo2.players[index];

			if (record->active && record->team_index != NONE && !game_results_halo2.teams[(long)record->team_index].active)
			{
				struct game_results_halo2_team *team = &game_results_halo2.teams[(long)record->team_index];

				team->active = TRUE;
				team->standing = GAME_RESULTS_HALO2_NO_STANDING;
				team->score = 0;
			}
		}
	}
	game_results_halo2.valid = TRUE;
	game_results_halo2.enabled = TRUE;
	game_results_halo2.locked = FALSE;
	game_results_halo2_mark_active_teams();
	platform_log("halo2 game results: start: game type %ld, %s", game_results_halo2.game_type,
		game_results_halo2.team_mode ? "teams" : "free for all");
}

/* K game_results_mark_active_teams (@retail 0x196780) */
void game_results_halo2_mark_active_teams(
	void)
{
	long team;

	if (!game_results_halo2.enabled || game_results_halo2.final)
		return;
	for (team = 0; team < GAME_RESULTS_HALO2_TEAM_COUNT; team++)
		if (game_engine_halo2_team_has_participated(team))
			game_results_halo2.teams[team].active = TRUE;
}

/* K game_results_update (@retail 0x195ed0): the start time, every team
that takes part, each player's settings and games played, and when the
scores changed the standings (half the rank: ties share one) and the
teams' running scores. (ours) K's machine records and connections aren't
kept */
void game_results_halo2_update(
	boolean scores_changed)
{
	long index;

	if (!game_results_halo2.enabled || game_results_halo2.final)
		return;
	if (!game_results_halo2.has_start_time)
	{
		/* K game_results_set_start_time (@retail 0x199460) */
		game_results_halo2.has_start_time = TRUE;
		game_results_halo2.start_time = game_results_halo2_now();
	}
	for (index = 0; index < GAME_RESULTS_HALO2_TEAM_COUNT; index++)
	{
		if (game_engine_halo2_team_has_participated(index))
		{
			game_results_halo2.teams[index].active = TRUE;
			game_results_halo2.team_mode = TRUE;
		}
	}
	for (index = 0; index < GAME_RESULTS_HALO2_PLAYER_COUNT; index++)
	{
		struct player_halo2 const *player = player_halo2_get_by_slot(index);
		struct game_results_halo2_player *record = &game_results_halo2.players[index];

		if (!player)
			continue;
		/* (ours) a player who joined after the start (K game_results_rearrange_players) */
		record->active = TRUE;
		record->team_index = (signed char)game_engine_halo2_player_team(player);
		record->machine_slot = GAME_RESULTS_HALO2_NO_OTHER_PLAYER;
		if (game_results_halo2.team_mode && record->team_index != NONE)
		{
			struct game_results_halo2_team *team = &game_results_halo2.teams[(long)record->team_index];

			if (!team->active)
			{
				team->active = TRUE;
				team->score = 0;
				team->standing = GAME_RESULTS_HALO2_NO_STANDING;
			}
		}
		game_results_halo2.player_counters[index][_game_statistic_halo2_games_played] = 1;
	}
	if (scores_changed)
	{
		struct game_engine_halo2_standings standings;

		game_engine_halo2_build_standings(&standings, _game_engine_halo2_rank_whole_game, FALSE);
		for (index = 0; index < standings.team_count; index++)
		{
			short team = standings.teams[index];
			long score = game_engine_halo2_get_team_score(team);

			game_results_halo2.teams[team].standing = (unsigned char)(standings.team_ranks[index] / 2);
			game_results_halo2.teams[team].score = (short)(score < 0 ? 0 : score > GAME_RESULTS_HALO2_MAXIMUM_SCORE ?
				GAME_RESULTS_HALO2_MAXIMUM_SCORE : score);
		}
		for (index = 0; index < standings.player_count; index++)
			game_results_halo2.players[standings.players[index] & 0xF].standing = (signed char)(standings.player_ranks[index] / 2);
	}
}

/* K game_results_set_end_time (@retail 0x196430) and game_results_finish
(@retail 0x196390): the record is final (K then reports an online round
and uploads; neither is here) */
void game_results_halo2_finish(
	void)
{
	game_results_halo2.has_end_time = TRUE;
	game_results_halo2.end_time = game_results_halo2_now();
	game_results_halo2.final = TRUE;
	game_results_halo2_describe(platform_log);
}

/* K game_results_finish_incomplete (@retail 0x195e90): leaving the map
first stops the recording and closes the record as incomplete */
void game_results_halo2_finish_incomplete(
	void)
{
	if (!game_engine_halo2_get())
		return;
	game_results_halo2.enabled = FALSE;
	if (!game_results_halo2.final)
	{
		game_results_halo2.is_incomplete = TRUE;
		game_results_halo2_finish();
	}
}

/* K game_results_set_player_score (game_results_queries.cpp @retail
0x196ab0) and game_results_set_team_score (@retail 0x196b00) */
void game_results_halo2_set_player_score(
	long player_slot,
	long score,
	short standing)
{
	if (player_slot < 0 || player_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT)
		return;
	game_results_halo2.players[player_slot].score = (short)score;
	game_results_halo2.players[player_slot].standing = (signed char)standing;
}

void game_results_halo2_set_team_score(
	long team,
	long score,
	char standing)
{
	if (team < 0 || team >= GAME_RESULTS_HALO2_TEAM_COUNT)
		return;
	game_results_halo2.teams[team].active = TRUE;
	game_results_halo2.teams[team].score = (short)(score < GAME_RESULTS_HALO2_MINIMUM_SCORE ? GAME_RESULTS_HALO2_MINIMUM_SCORE :
		score > GAME_RESULTS_HALO2_MAXIMUM_SCORE ? GAME_RESULTS_HALO2_MAXIMUM_SCORE : score);
	game_results_halo2.teams[team].standing = (unsigned char)standing;
}

/* ---------- public code: the counters */

/* K game_results_add_statistic (game_results_record_and_updates.cpp
@retail 0x1967d0): a player's, a team's or both (NONE leaves one out),
within the statistic's range, while recording */
void game_results_halo2_add_statistic(
	long player_slot,
	long team_index,
	long statistic_index,
	long delta)
{
	if (!game_results_halo2_recording() || statistic_index < 0 || statistic_index >= GAME_RESULTS_HALO2_STATISTIC_COUNT)
		return;
	if (player_slot >= 0 && player_slot < GAME_RESULTS_HALO2_PLAYER_COUNT)
	{
		unsigned short *counter = &game_results_halo2.player_counters[player_slot][statistic_index];

		*counter = game_results_halo2_pin(*counter + delta, statistic_index);
	}
	if (team_index >= 0 && team_index < GAME_RESULTS_HALO2_TEAM_COUNT)
	{
		unsigned short *counter = &game_results_halo2.team_counters[team_index][statistic_index];

		*counter = game_results_halo2_pin(*counter + delta, statistic_index);
	}
}

/* K game_results_set_statistic (@retail 0x1968b0) */
void game_results_halo2_set_statistic(
	long player_slot,
	long team_index,
	long statistic_index,
	long value)
{
	if (!game_results_halo2_recording() || statistic_index < 0 || statistic_index >= GAME_RESULTS_HALO2_STATISTIC_COUNT)
		return;
	if (player_slot >= 0 && player_slot < GAME_RESULTS_HALO2_PLAYER_COUNT)
		game_results_halo2.player_counters[player_slot][statistic_index] = game_results_halo2_pin(value, statistic_index);
	if (team_index >= 0 && team_index < GAME_RESULTS_HALO2_TEAM_COUNT)
		game_results_halo2.team_counters[team_index][statistic_index] = game_results_halo2_pin(value, statistic_index);
}

/* K game_results_peek_statistic (@retail 0x196960): the team's if given,
before the record is final */
long game_results_halo2_peek_statistic(
	long player_slot,
	long statistic_index,
	long team_index)
{
	long result = NONE;

	if (statistic_index < 0 || statistic_index >= GAME_RESULTS_HALO2_STATISTIC_COUNT)
		return NONE;
	if (player_slot >= 0 && player_slot < GAME_RESULTS_HALO2_PLAYER_COUNT)
		result = game_results_halo2.player_counters[player_slot][statistic_index];
	if (team_index >= 0 && team_index < GAME_RESULTS_HALO2_TEAM_COUNT)
		result = game_results_halo2.team_counters[team_index][statistic_index];
	return result;
}

/* K game_results_get_statistic (@retail 0x1969a0): the final record's, else NONE */
long game_results_halo2_get_statistic(
	long player_slot,
	long team_index,
	long statistic_index)
{
	return game_results_halo2.final ? game_results_halo2_peek_statistic(player_slot, statistic_index, team_index) : NONE;
}

char const *game_results_halo2_statistic_name(
	long statistic_index)
{
	return statistic_index >= 0 && statistic_index < GAME_RESULTS_HALO2_RANGE_COUNT ?
		game_results_halo2_statistic_table[statistic_index].name : "";
}

/* K game_results_add_medal (game_results_recording.cpp @retail 0x1970a0) */
void game_results_halo2_add_medal(
	long player_slot,
	long medal_index,
	long delta)
{
	unsigned short *counter;

	if (!game_results_halo2_recording() || player_slot < 0 || player_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT ||
		medal_index < 0 || medal_index >= GAME_RESULTS_HALO2_MEDAL_COUNT)
	{
		return;
	}
	counter = &game_results_halo2.player_counters[player_slot][GAME_RESULTS_HALO2_MEDAL_OFFSET + medal_index];
	*counter = game_results_halo2_pin(*counter + delta, GAME_RESULTS_HALO2_FIRST_MEDAL_RANGE + medal_index);
}

/* K game_results_get_player_medal_count (game_results_queries.cpp
@retail 0x196a10); (ours) also before the record is final, for the
engine's logs */
long game_results_halo2_medal_count(
	long player_slot,
	long medal_index)
{
	if (player_slot < 0 || player_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT || medal_index < 0 ||
		medal_index >= GAME_RESULTS_HALO2_MEDAL_COUNT)
	{
		return 0;
	}
	return game_results_halo2.player_counters[player_slot][GAME_RESULTS_HALO2_MEDAL_OFFSET + medal_index];
}

/* K game_results_add_versus_statistic (@retail 0x196dd0): the kills or
deaths against one opponent */
void game_results_halo2_add_versus_statistic(
	long player_slot,
	long statistic_index,
	long opponent_slot,
	long delta)
{
	unsigned short *counter;

	if (!game_results_halo2_recording() || player_slot < 0 || player_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT ||
		opponent_slot < 0 || opponent_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT || statistic_index < 0 ||
		statistic_index >= GAME_RESULTS_HALO2_PAIR_STATISTICS)
	{
		return;
	}
	counter = &game_results_halo2.pairs[player_slot][opponent_slot][statistic_index];
	*counter = game_results_halo2_pin(*counter + delta, GAME_RESULTS_HALO2_FIRST_PAIR_RANGE + statistic_index);
}

/* K game_results_get_player_versus_statistic (@retail 0x196a50) */
long game_results_halo2_versus_statistic(
	long player_slot,
	long opponent_slot,
	long statistic_index)
{
	if (player_slot < 0 || player_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT || opponent_slot < 0 ||
		opponent_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT || statistic_index < 0 ||
		statistic_index >= GAME_RESULTS_HALO2_PAIR_STATISTICS)
	{
		return 0;
	}
	return game_results_halo2.pairs[player_slot][opponent_slot][statistic_index];
}

/* K game_results_add_category_statistic (@retail 0x196e60): one of the
player's counters for a damage category (kills through headshots) */
void game_results_halo2_add_category_statistic(
	long player_slot,
	long statistic_index,
	long damage_category,
	long delta)
{
	unsigned short *counter;

	if (!game_results_halo2_recording() || player_slot < 0 || player_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT ||
		statistic_index < 0 || statistic_index >= GAME_RESULTS_HALO2_CATEGORY_STATISTICS || damage_category < 0 ||
		damage_category >= GAME_RESULTS_HALO2_DAMAGE_CATEGORIES)
	{
		return;
	}
	counter = &game_results_halo2.player_counters[player_slot][GAME_RESULTS_HALO2_DAMAGE_OFFSET +
		damage_category * GAME_RESULTS_HALO2_DAMAGE_STRIDE + statistic_index];
	*counter = game_results_halo2_pin(*counter + delta, GAME_RESULTS_HALO2_FIRST_DAMAGE_RANGE + statistic_index);
}

/* K game_results_get_player_category_statistic (@retail 0x1969d0) */
long game_results_halo2_category_statistic(
	long player_slot,
	long statistic_index,
	long damage_category)
{
	if (player_slot < 0 || player_slot >= GAME_RESULTS_HALO2_PLAYER_COUNT || statistic_index < 0 ||
		statistic_index >= GAME_RESULTS_HALO2_CATEGORY_STATISTICS || damage_category < 0 ||
		damage_category >= GAME_RESULTS_HALO2_DAMAGE_CATEGORIES)
	{
		return 0;
	}
	return game_results_halo2.player_counters[player_slot][GAME_RESULTS_HALO2_DAMAGE_OFFSET +
		damage_category * GAME_RESULTS_HALO2_DAMAGE_STRIDE + statistic_index];
}

/* K game_results_category_from_damage_type (@retail 0x196ef0) */
long game_results_halo2_category_from_damage_type(
	long damage_code)
{
	long kind = damage_code & GAME_RESULTS_HALO2_DAMAGE_REPORTING_MASK;

	return kind < GAME_RESULTS_HALO2_DAMAGE_KIND_COUNT ? game_results_halo2_damage_categories[kind] : 0;
}

/* ---------- public code: the events */

/* K game_results_record_kill (game_results_recording.cpp @retail
0x197160): the killer and victim slots, both positions, the damage's
category and the time; nothing without both positions */
void game_results_halo2_record_kill(
	long killer_index,
	long victim_index,
	long damage_code)
{
	struct game_results_halo2_event event;

	if (!game_results_halo2_recording())
		return;
	game_results_halo2_event_begin(&event, _game_results_halo2_event_kill, killer_index, victim_index);
	event.damage_category = game_results_halo2_category_from_damage_type(damage_code);
	if (game_results_halo2_body_position(killer_index, &event.position) &&
		game_results_halo2_body_position(victim_index, &event.other_position))
	{
		game_results_halo2_append_event(&event);
	}
}

/* K game_results_record_flag_score (@retail 0x197210): the carrier's
position and the flag's slot (the neutral one included) */
void game_results_halo2_record_flag_score(
	long player_index,
	long objective_type,
	long objective_index)
{
	struct game_results_halo2_event event;

	if (!game_results_halo2_recording())
		return;
	game_results_halo2_event_begin(&event, _game_results_halo2_event_flag_score, player_index,
		GAME_RESULTS_HALO2_NO_OTHER_PLAYER);
	event.objective_index = objective_index;
	event.objective_type = objective_type;
	if (game_results_halo2_body_position(player_index, &event.position))
		game_results_halo2_append_event(&event);
}

/* K game_results_record_objective_holder (@retail 0x1972a0): where a
player holds a flag, bomb, ball or hill, at most once for every player
together in K's window: K subtracts the current second from the last
one's as unsigned, so it logs again as soon as the second moves on (and
not within it); a failed position still resets the timer */
void game_results_halo2_record_objective_holder(
	long player_index,
	long objective_type,
	long objective_index)
{
	unsigned long now;

	if (!game_results_halo2_recording())
		return;
	now = (unsigned long)game_results_halo2_now();
	if ((unsigned long)game_results_halo2.event_time - now > GAME_RESULTS_HALO2_HOLDER_SECONDS)
	{
		struct game_results_halo2_event event;

		game_results_halo2_event_begin(&event, _game_results_halo2_event_objective_holder, player_index,
			GAME_RESULTS_HALO2_NO_OTHER_PLAYER);
		event.objective_index = objective_index;
		event.objective_type = objective_type;
		if (game_results_halo2_body_position(player_index, &event.position))
			game_results_halo2_append_event(&event);
		game_results_halo2.event_time = (long)now;
	}
}

/* ---------- public code: the queries and the log */

struct game_results_halo2_player const *game_results_halo2_player(
	long player_slot)
{
	return player_slot >= 0 && player_slot < GAME_RESULTS_HALO2_PLAYER_COUNT ? &game_results_halo2.players[player_slot] : NULL;
}

struct game_results_halo2_team const *game_results_halo2_team(
	long team)
{
	return team >= 0 && team < GAME_RESULTS_HALO2_TEAM_COUNT ? &game_results_halo2.teams[team] : NULL;
}

boolean game_results_halo2_is_final(
	void)
{
	return game_results_halo2.final;
}

/* recording and not yet final (K's test before the game's end) */
boolean game_results_halo2_is_open(
	void)
{
	return game_results_halo2.enabled && !game_results_halo2.final;
}

/* (ours) the record for the logs: each active player's and team's
standing, score and nonzero counters, the pairs, the events and a hash of
the whole record (every machine of a game records the same) */
void game_results_halo2_describe(
	void (*print)(char const *format, ...))
{
	unsigned long hash = 2166136261UL;
	unsigned char const *bytes = (unsigned char const *)&game_results_halo2;
	char line[1024];
	long index, i, used, events;

	for (i = 0; i < (long)sizeof(game_results_halo2); i++)
		hash = (hash ^ bytes[i]) * 16777619UL;
	events = 0;
	for (i = 0; i < GAME_RESULTS_HALO2_EVENT_CAPACITY; i++)
		events += game_results_halo2.events[i].type != 0;
	print("halo2 game results: %s%s, game type %ld, %s, %ld seconds, %ld events, hash %08lx",
		game_results_halo2.final ? "final" : "open", game_results_halo2.is_incomplete ? " (incomplete)" : "",
		game_results_halo2.game_type, game_results_halo2.team_mode ? "teams" : "free for all",
		game_results_halo2.end_time - game_results_halo2.start_time, events, hash & 0xFFFFFFFFUL);
	for (index = 0; index < GAME_RESULTS_HALO2_PLAYER_COUNT; index++)
	{
		struct game_results_halo2_player const *player = &game_results_halo2.players[index];

		if (!player->active)
			continue;
		used = snprintf(line, sizeof(line), "halo2 game results: player %ld: team %d, standing %d, score %d;", index,
			(int)player->team_index, (int)player->standing, (int)player->score);
		for (i = 0; i < GAME_RESULTS_HALO2_PLAYER_STRIDE && used < (long)sizeof(line) - 48; i++)
		{
			long value = game_results_halo2.player_counters[index][i];
			long range, category;

			if (!value)
				continue;
			if (i < GAME_RESULTS_HALO2_MEDAL_OFFSET)
				used += snprintf(line + used, sizeof(line) - (size_t)used, " %s %ld", game_results_halo2_statistic_table[i].name, value);
			else if (i < GAME_RESULTS_HALO2_MEDAL_OFFSET + GAME_RESULTS_HALO2_MEDAL_COUNT)
				used += snprintf(line + used, sizeof(line) - (size_t)used, " medal %ld %ld", i - GAME_RESULTS_HALO2_MEDAL_OFFSET, value);
			else if (i >= GAME_RESULTS_HALO2_DAMAGE_OFFSET)
			{
				category = (i - GAME_RESULTS_HALO2_DAMAGE_OFFSET) / GAME_RESULTS_HALO2_DAMAGE_STRIDE;
				range = (i - GAME_RESULTS_HALO2_DAMAGE_OFFSET) % GAME_RESULTS_HALO2_DAMAGE_STRIDE;
				if (range < GAME_RESULTS_HALO2_CATEGORY_STATISTICS)
					used += snprintf(line + used, sizeof(line) - (size_t)used, " %s/%ld %ld",
						game_results_halo2_statistic_table[GAME_RESULTS_HALO2_FIRST_DAMAGE_RANGE + range].name, category, value);
			}
		}
		for (i = 0; i < GAME_RESULTS_HALO2_PLAYER_COUNT && used < (long)sizeof(line) - 32; i++)
		{
			if (game_results_halo2.pairs[index][i][0] || game_results_halo2.pairs[index][i][1])
				used += snprintf(line + used, sizeof(line) - (size_t)used, " versus %ld %d/%d", i,
					(int)game_results_halo2.pairs[index][i][0], (int)game_results_halo2.pairs[index][i][1]);
		}
		print("%s", line);
	}
	for (index = 0; index < GAME_RESULTS_HALO2_TEAM_COUNT; index++)
	{
		struct game_results_halo2_team const *team = &game_results_halo2.teams[index];

		if (!team->active)
			continue;
		used = snprintf(line, sizeof(line), "halo2 game results: team %ld: standing %d, score %d;", index, (int)team->standing,
			(int)team->score);
		for (i = 0; i < GAME_RESULTS_HALO2_STATISTIC_COUNT && used < (long)sizeof(line) - 48; i++)
			if (game_results_halo2.team_counters[index][i])
				used += snprintf(line + used, sizeof(line) - (size_t)used, " %s %d", game_results_halo2_statistic_table[i].name,
					(int)game_results_halo2.team_counters[index][i]);
		print("%s", line);
	}
	for (i = 0; i < GAME_RESULTS_HALO2_EVENT_CAPACITY; i++)
	{
		struct game_results_halo2_event const *event = &game_results_halo2.events[i];

		if (!event->type)
			continue;
		if (event->type == _game_results_halo2_event_kill)
			print("halo2 game results: event %ld: kill by %d of %d at %.2f %.2f %.2f / %.2f %.2f %.2f, category %ld, second %ld", i,
				(int)event->player_index, (int)event->other_player_index, event->position.x, event->position.y, event->position.z,
				event->other_position.x, event->other_position.y, event->other_position.z, event->damage_category,
				event->time_seconds);
		else
			print("halo2 game results: event %ld: %s by %d at %.2f %.2f %.2f, objective %ld type %ld, second %ld", i,
				event->type == _game_results_halo2_event_flag_score ? "score" : "holder", (int)event->player_index,
				event->position.x, event->position.y, event->position.z, event->objective_index, event->objective_type,
				event->time_seconds);
	}
}

/* K game_engine_player_death's medals (game_engine_shared_rules.cpp @retail
0x15ce70) */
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
