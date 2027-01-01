/*
MAIN_HALO2_STORAGE.C

Rows of Halo 2's subsystem table (main_halo2.c) whose systems aren't here
yet but whose pieces of the game state are: each takes the Xbox's block,
of the Xbox's size, in the Xbox's order, and sets what the Xbox's sets
when it takes it. That keeps a saved game's layout and its checksum the
Xbox's while the systems come over. A system that comes over takes its
row's function from here into its own file, and keeps the block.

Sizes and first values from Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later): each
function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/data_halo2.h"
#include "saved games/game_state_halo2.h"
#include "main/main_halo2.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---------- constants */

enum
{
	/* K CHECK_SIZEs (K/include/main/globals.h, players/player_lifecycle.h,
	physics/physics_globals.h) */
	MAIN_HALO2_RANDOM_SIZE = 0x8,
	MAIN_HALO2_ALLEGIANCE_SIZE = 0xE4,
	MAIN_HALO2_PLAYER_LIMIT = 0x10,
	MAIN_HALO2_PLAYER_SIZE = 0x21C,
	MAIN_HALO2_PLAYERS_GLOBALS_SIZE = 0x130,
	MAIN_HALO2_LOCAL_PLAYER_LIMIT = 4,
	/* s_player_control_globals_view: 0x14, then four 0x94 views */
	MAIN_HALO2_PLAYER_CONTROL_SIZE = 0x14 + 4 * 0x94,
	MAIN_HALO2_PLAYER_HINTS_SIZE = 0x6C8,
	MAIN_HALO2_MATCH_STATE_SIZE = 0xC9C,
	MAIN_HALO2_MATCH_ENGINE_INDEX_OFFSET = 0xC14,
	MAIN_HALO2_PHYSICS_SIZE = 0x1C,
	/* K random_numbers.cpp */
	MAIN_HALO2_INITIAL_RANDOM_SEED = 0x78A8,
};

/* ---------- globals */

struct main_halo2_storage main_halo2_storage;

/* ---------- public code */

/* K random_initialize (random_numbers.cpp): the shared seed, and the
machine's own from the clock */
void main_halo2_random_initialize(
	void)
{
	unsigned int *seeds = game_state_halo2_reserve_block("random", "random", MAIN_HALO2_RANDOM_SIZE);

	main_halo2_storage.random = seeds;
	if (seeds)
	{
		seeds[0] = MAIN_HALO2_INITIAL_RANDOM_SEED;
		seeds[1] = (unsigned int)rand() ^ (unsigned int)time(NULL);
	}
}

/* K game_allegiance_globals_allocate (game_allegiances.cpp) */
void main_halo2_game_allegiance_globals_allocate(
	void)
{
	main_halo2_storage.allegiance = game_state_halo2_reserve_block("game allegiance globals", "game_allegiance_globals",
		MAIN_HALO2_ALLEGIANCE_SIZE);
	if (main_halo2_storage.allegiance)
		memset(main_halo2_storage.allegiance, 0, MAIN_HALO2_ALLEGIANCE_SIZE);
}

/* K players_allocate_state (@retail 0x14b4b0): the players' array, then
their globals with no local player bound (players_by_user and
controller_player_indices, at 0xC and 0x1C, all NONE) */
void main_halo2_players_allocate_state(
	void)
{
	unsigned char *globals;

	main_halo2_storage.players = data_halo2_new("players", MAIN_HALO2_PLAYER_LIMIT, MAIN_HALO2_PLAYER_SIZE, 0);
	globals = game_state_halo2_reserve_block("players globals", "players_global", MAIN_HALO2_PLAYERS_GLOBALS_SIZE);
	main_halo2_storage.players_globals = globals;
	if (globals)
	{
		*(short *)(globals + 0x8) = 0;
		*(short *)(globals + 0xA) = 0;
		memset(globals + 0xC, 0xFF, MAIN_HALO2_LOCAL_PLAYER_LIMIT * 4);
		memset(globals + 0x1C, 0xFF, MAIN_HALO2_LOCAL_PLAYER_LIMIT * 4);
	}
}

/* K player_control_allocate_globals (player_control_allocation.cpp) */
void main_halo2_player_control_allocate_globals(
	void)
{
	main_halo2_storage.player_control = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_PLAYER_CONTROL_SIZE);
	if (main_halo2_storage.player_control)
		*(unsigned char *)main_halo2_storage.player_control = FALSE;
}

/* K player_hint_state_initialize (player_hint_state.cpp) */
void main_halo2_player_hint_state_initialize(
	void)
{
	main_halo2_storage.player_hints = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_PLAYER_HINTS_SIZE);
}

/* K game_engine_state_allocate (game_engine_shared_rules.cpp): no game
engine yet. (The spawn influences it clears are outside the game state) */
void main_halo2_game_engine_state_allocate(
	void)
{
	unsigned char *match = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_MATCH_STATE_SIZE);

	main_halo2_storage.match = match;
	if (match)
	{
		memset(match, 0, MAIN_HALO2_MATCH_STATE_SIZE);
		*(long *)(match + MAIN_HALO2_MATCH_ENGINE_INDEX_OFFSET) = NONE;
	}
}

/* K physics_globals_initialize (physics_globals.cpp): gravity, the two
densities (water's 1), no medium velocity, no adhesion pause */
void main_halo2_physics_globals_initialize(
	void)
{
	float *globals = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_PHYSICS_SIZE);

	main_halo2_storage.physics = globals;
	if (globals)
	{
		globals[0] = 4.1712594f;
		globals[1] = 1.0f;
		globals[2] = 0.0011f;
		globals[3] = globals[4] = globals[5] = 0.0f;
		*(long *)&globals[6] = 0;
	}
}

/* (the rows' dispose: K clears its pointers; the memory is the state's) */
void main_halo2_storage_dispose(
	void)
{
	memset(&main_halo2_storage, 0, sizeof(main_halo2_storage));
}

#endif
