/*
AI_SCRIPTS_HALO2.C

Halo 2's AI script functions (ai_halo2.h): the ai_* evaluators the
scripts' runtime binds beside the game's (hs_runtime_halo2.c), by the name
of Kirk's each replaces. The others stay the runtime's stubs, counted.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/scripts/hs_game_evaluators.cpp (the evaluators),
K/src/scripts/ai_script_commands.cpp (ai_create_team_alliance, the AI
index iterators); each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "memory/data_halo2.h"
#include "main/main_halo2.h"
#include "hs/hs_runtime_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K ai_script_commands.cpp */
	AI_SCRIPTS_HALO2_ALLIANCE_INCIDENT_LIMIT = 5,
};

/* K k_easy_incident_decay_seconds ... k_legendary_incident_decay_seconds */
static real const ai_scripts_halo2_incident_decay_seconds[4] = { 10.0f, 15.0f, 40.0f, 90.0f };

/* ---------- private code */

static struct ai_globals_halo2 *ai_scripts_halo2_globals(void)
{
	return (struct ai_globals_halo2 *)main_halo2_storage.ai_globals;
}

/* K ai_actor_iterator_new and ai_actor_iterator_next, the first: an
actor's own, a squad's first member, a group's first squad's, or the
first actor from a starting location */
static struct actor_halo2 *ai_scripts_halo2_first_actor(
	long ai_index)
{
	struct data_halo2_array *actors = main_halo2_storage.actors;
	long type, value, index;

	if (ai_index == NONE || !actors || !actors->valid)
		return NULL;
	type = ((unsigned long)ai_index) >> AI_INDEX_HALO2_TYPE_SHIFT;
	value = ai_index & AI_INDEX_HALO2_VALUE_MASK;
	if (type == _ai_index_halo2_actor)
		return data_halo2_datum_get_absolute(actors, value);
	for (index = 0; index < actors->high_water_index; index++)
	{
		struct actor_halo2 *actor = data_halo2_datum_get_absolute(actors, index);
		struct squad_definition_halo2 *definition;
		long squad;

		if (!actor || actor->squad_index == NONE)
			continue;
		squad = actor->squad_index & AI_INDEX_HALO2_VALUE_MASK;
		definition = ai_squads_halo2_definition(squad);
		if (type == _ai_index_halo2_squad && squad == value)
			return actor;
		if (type == _ai_index_halo2_squad_group && definition && definition->parent == value)
			return actor;
		if (type == _ai_index_halo2_starting_location &&
			squad == ((ai_index >> 16) & AI_INDEX_HALO2_LOCATION_SQUAD_MASK) && definition)
		{
			struct squad_starting_location_halo2 const *location = TAG_BLOCK_HALO2_GET(&definition->starting_locations,
				value, struct squad_starting_location_halo2);

			if (location && location->location_name == actor->starting_location_name)
				return actor;
		}
	}
	return NULL;
}

/* K ai_create_team_alliance (ai_script_commands.cpp): an alliance with the
player's team breaks at five incidents that expire by the difficulty */
static void ai_scripts_halo2_create_team_alliance(
	short team_a,
	short team_b)
{
	struct main_halo2_current_game *game = main_halo2_current_game();
	short ai_team = NONE, incident_threshold = NONE, incident_decay_ticks = NONE;
	boolean player_alliance = FALSE;

	if (team_a == NONE || team_b == NONE)
		return;
	if (team_a == _ai_halo2_team_player)
		ai_team = team_b;
	else if (team_b == _ai_halo2_team_player)
		ai_team = team_a;
	if (ai_team != NONE)
	{
		struct main_halo2_game_time *time = main_halo2_game_time();
		short difficulty = game && game->options.game_mode == _main_halo2_game_mode_campaign_level ?
			game->options.difficulty : 1;
		short ticks_per_second = time && time->ticks_per_second > 0 ? time->ticks_per_second : 30;

		if (difficulty < 0 || difficulty > 3)
			difficulty = 1;
		player_alliance = TRUE;
		incident_threshold = AI_SCRIPTS_HALO2_ALLIANCE_INCIDENT_LIMIT;
		incident_decay_ticks = (short)floor(ai_scripts_halo2_incident_decay_seconds[difficulty] * ticks_per_second + 0.5f);
	}
	game_allegiances_halo2_set(team_a, team_b, player_alliance && team_a == ai_team,
		player_alliance && team_b == ai_team, incident_threshold, incident_decay_ticks);
}

/* K hs_ai_set_enabled (@retail 0x2a4cf0), [278] */
static void ai_scripts_halo2_set_enabled(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		if (ai_scripts_halo2_globals())
			ai_scripts_halo2_globals()->enabled = arguments[0].boolean;
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_ai_is_enabled (@retail 0x2a4d40), [279] */
static void ai_scripts_halo2_is_enabled(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value result;

	(void)function_index;
	(void)initialize;
	result.bits = 0;
	result.boolean = ai_scripts_halo2_globals() ? ai_scripts_halo2_globals()->enabled : FALSE;
	hs_halo2_thread_return_value(thread_index, (long)result.bits);
}

/* K hs_ai_allow_grenades (@retail 0x2a4d70), [280] */
static void ai_scripts_halo2_allow_grenades(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		if (ai_scripts_halo2_globals())
			ai_scripts_halo2_globals()->grenades_enabled = arguments[0].boolean;
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_ai_allow_vocalizations (@retail 0x2a4dc0), [281] */
static void ai_scripts_halo2_allow_vocalizations(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		if (ai_scripts_halo2_globals())
			ai_scripts_halo2_globals()->vocalizations_enabled = arguments[0].boolean;
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_evaluate_ai_unit (@retail 0x2a4e10), [284, 285]: the first selected
actor's unit */
static void ai_scripts_halo2_unit(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		struct actor_halo2 *actor = ai_scripts_halo2_first_actor(arguments[0].long_integer);

		hs_halo2_thread_return_value(thread_index, actor ? actor->unit_index : NONE);
	}
}

/* K hs_ai_spawn (@retail 0x2a4fd0), [290]: ai_place */
static void ai_scripts_halo2_spawn(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		ai_squads_halo2_spawn_selection(arguments[0].long_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_ai_spawn_counted (@retail 0x2a5010), [291]: a squad's count, if
positive; any index but NONE is the last spawn selection */
static void ai_scripts_halo2_spawn_counted(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		short actor_count = arguments[1].short_integer;
		long ai_index = arguments[0].long_integer;

		if (ai_index != NONE)
		{
			if (!(((unsigned long)ai_index) >> AI_INDEX_HALO2_TYPE_SHIFT) && actor_count > 0)
				ai_squads_halo2_spawn(actor_count, (short)ai_index, NONE, TRUE);
			if (ai_scripts_halo2_globals())
				ai_scripts_halo2_globals()->last_spawn_selection = ai_index;
		}
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_ai_create_alliance (@retail 0x2a54f0), [309] */
static void ai_scripts_halo2_create_alliance(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		ai_scripts_halo2_create_team_alliance(arguments[0].short_integer, arguments[1].short_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_ai_remove_alliance, [310] (K allegiance_remove) */
static void ai_scripts_halo2_remove_alliance(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		if (arguments[0].short_integer != NONE && arguments[1].short_integer != NONE)
			game_allegiances_halo2_disband(arguments[0].short_integer, arguments[1].short_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_ai_spawn_count, [334]: how many the squad has spawned (a squad
only; the others give zero) */
static void ai_scripts_halo2_spawn_count(short function_index, long thread_index, boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		long ai_index = arguments[0].long_integer;
		union hs_halo2_value result;
		struct squad_halo2 *squad = NULL;

		result.bits = 0;
		if (ai_index != NONE && (((unsigned long)ai_index) >> AI_INDEX_HALO2_TYPE_SHIFT) == _ai_index_halo2_squad)
			squad = squad_halo2_get(ai_index & AI_INDEX_HALO2_VALUE_MASK);
		result.short_integer = squad ? squad->spawn_count : 0;
		hs_halo2_thread_return_value(thread_index, (long)result.bits);
	}
}

/* ---------- public code */

struct hs_halo2_evaluator_name const hs_halo2_ai_evaluators[] =
{
	{ "hs_ai_set_enabled", ai_scripts_halo2_set_enabled },
	{ "hs_ai_is_enabled", ai_scripts_halo2_is_enabled },
	{ "hs_ai_allow_grenades", ai_scripts_halo2_allow_grenades },
	{ "hs_ai_allow_vocalizations", ai_scripts_halo2_allow_vocalizations },
	{ "hs_evaluate_ai_unit", ai_scripts_halo2_unit },
	{ "hs_ai_spawn", ai_scripts_halo2_spawn },
	{ "hs_ai_spawn_counted", ai_scripts_halo2_spawn_counted },
	{ "hs_ai_create_alliance", ai_scripts_halo2_create_alliance },
	{ "hs_ai_remove_alliance", ai_scripts_halo2_remove_alliance },
	{ "hs_ai_spawn_count", ai_scripts_halo2_spawn_count },
};

long const hs_halo2_ai_evaluator_count = (long)NUMBEROF(hs_halo2_ai_evaluators);

#endif
