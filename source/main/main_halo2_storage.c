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
	/* rows 28-45 (K CHECK_SIZEs where K has them; otherwise the layout of
	K's struct: the carrier list, kill volumes, bloom settings and overrides,
	the decal cache's table) */
	MAIN_HALO2_CARRIER_LIST_SIZE = 32 * 0xE8 + 32 * 4 + 4 + 4,
	MAIN_HALO2_INTERPOLATED_VALUES_SIZE = 0x304,
	MAIN_HALO2_KILL_VOLUMES_SIZE = 0x24,
	MAIN_HALO2_TIMED_EFFECTS_SIZE = 0x3FC,
	MAIN_HALO2_BLOOM_SETTINGS_SIZE = 4 + 2 * 0x18,
	MAIN_HALO2_BLOOM_OVERRIDES_SIZE = 0x24,
	MAIN_HALO2_FADE_RECORD_SIZE = 0x18,
	MAIN_HALO2_BREAKABLE_SURFACES_SIZE = 0x4201,
	MAIN_HALO2_CAMERA_SCRIPTING_SIZE = 0x78,
	MAIN_HALO2_DECAL_GLOBALS_SIZE = 0x3C2C,
	MAIN_HALO2_DECAL_VERTICES_SIZE = 0x500 << 6,
	MAIN_HALO2_DECAL_VERTEX_CACHE_SIZE = 0x74 + 0x4C + 1024 * 0x18 + (1024 / 32) * 4,
	MAIN_HALO2_SOUND_CLASS_FADES_SIZE = 54 * 0x10,
	MAIN_HALO2_SOUND_PERMUTATION_HISTORY_SIZE = 0x1880,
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

/* K object_carrier_list_initialize (object_carrier_list.cpp @retail
0x109300): 32 entries of 0xE8, their 32 indices, the count and the lock
(0x1D85 laid out: 0x1D88), cleared */
void main_halo2_object_carrier_list_initialize(
	void)
{
	main_halo2_storage.carrier_list = game_state_halo2_reserve_block(NULL, NULL, MAIN_HALO2_CARRIER_LIST_SIZE);
	if (main_halo2_storage.carrier_list)
		memset(main_halo2_storage.carrier_list, 0, MAIN_HALO2_CARRIER_LIST_SIZE);
}

/* K object_interpolated_values_initialize
(object_interpolated_values_setup.cpp @retail 0x10a980): map_active (at
0x300) off */
void main_halo2_object_interpolated_values_initialize(
	void)
{
	unsigned char *values = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_INTERPOLATED_VALUES_SIZE);

	main_halo2_storage.interpolated_values = values;
	if (values)
		values[0x300] = FALSE;
}

/* K kill_volumes_initialize (kill_volumes.cpp @retail 0x1ec420): eight
words of volumes, then enabled (at 0x20) off */
void main_halo2_kill_volumes_initialize(
	void)
{
	unsigned char *volumes = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_KILL_VOLUMES_SIZE);

	main_halo2_storage.kill_volumes = volumes;
	if (volumes)
		volumes[0x20] = FALSE;
}

/* K render_device_initialize (render_device.cpp @retail 0x12560): of the
device's setup only three pieces are the game state's (the rest is D3D,
physical and virtual memory, which the renderer brings): the timed effects
(K timed_effect_initialize @retail 0x1fbb0: cleared, the four channel
scales at 0x180 and the screen's gamma at 0x3F8 at 1), the bloom settings
(0x34, not written), and the bloom overrides (K bloom_overrides_allocate
@retail 0x20eb0: every value -1, not set) */
void main_halo2_render_device_initialize(
	void)
{
	float *timed = game_state_halo2_reserve_block(NULL, NULL, MAIN_HALO2_TIMED_EFFECTS_SIZE);
	unsigned char *overrides;
	long i;

	main_halo2_storage.timed_effects = timed;
	if (timed)
	{
		memset(timed, 0, MAIN_HALO2_TIMED_EFFECTS_SIZE);
		for (i = 0; i < 4; i++)
			timed[0x180 / 4 + i] = 1.0f;
		timed[0x3F8 / 4] = 1.0f;
	}
	main_halo2_storage.bloom_settings = game_state_halo2_reserve_block(NULL, NULL, MAIN_HALO2_BLOOM_SETTINGS_SIZE);
	overrides = game_state_halo2_reserve_block(NULL, NULL, MAIN_HALO2_BLOOM_OVERRIDES_SIZE);
	main_halo2_storage.bloom_overrides = overrides;
	if (overrides)
	{
		overrides[0] = FALSE;
		overrides[1] = FALSE;
		for (i = 0; i < 5; i++)
			((float *)(overrides + 4))[i] = -1.0f;
		overrides[0x18] = TRUE;
		overrides[0x19] = FALSE;
		overrides[0x1A] = FALSE;
		*(float *)(overrides + 0x1C) = -1.0f;
		*(float *)(overrides + 0x20) = -1.0f;
	}
}

/* K render_globals_setup (render_visibility_lists.cpp @retail 0x2b4a0):
the objects' cached render states (K object_render_state_pool_create
@retail 0x3d270), then the weather's fade record (0x18). The render queues
are virtual memory */
void main_halo2_render_globals_setup(
	void)
{
	main_halo2_storage.object_render_states = data_halo2_new("cached object render states", 256, 0x100, 0);
	main_halo2_storage.weather_fade = game_state_halo2_reserve_block(NULL, NULL, MAIN_HALO2_FADE_RECORD_SIZE);
}

/* K breakable_surface_initialize (breakable_surface_state.cpp @retail
0x183e40): 0x4201, taken as 0x4204 */
void main_halo2_breakable_surface_initialize(
	void)
{
	main_halo2_storage.breakable_surfaces = game_state_halo2_reserve_block(NULL, NULL, MAIN_HALO2_BREAKABLE_SURFACES_SIZE);
}

/* K camera_initialize (camera_lifecycle.cpp @retail 0x1552e0): the
scripting flag's word (its first byte off), then the scripted camera's 0x78 */
void main_halo2_camera_initialize(
	void)
{
	unsigned char *flag = game_state_halo2_reserve_block("unknown", "unknown", 4);

	main_halo2_storage.camera_flag = flag;
	if (flag)
		flag[0] = FALSE;
	main_halo2_storage.camera_scripting = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_CAMERA_SCRIPTING_SIZE);
}

/* K camera_observer_initialize (camera_observer_initialize.cpp @retail
0x16efb0): a word, then one for each local player */
void main_halo2_camera_observer_initialize(
	void)
{
	main_halo2_storage.camera_observers = game_state_halo2_reserve_block("unknown", "unknown",
		(1 + MAIN_HALO2_LOCAL_PLAYER_LIMIT) * 4);
}

/* K decals_allocate_pool (decal_records.cpp @retail 0x17d220): the decals,
their globals (0x3C2C), then the vertex cache (K
decal_vertex_cache_initialize @retail 0x43890): its 0x14000-byte buffer from
the video part, and its page cache's table (0x74 + 0x4C + 1024 x 0x18 + 32
words). The table's contents come with the decals */
void main_halo2_decals_allocate_pool(
	void)
{
	main_halo2_storage.decals = data_halo2_new("decals", 1024, 0x40, 0);
	main_halo2_storage.decal_globals = game_state_halo2_reserve_block(NULL, NULL, MAIN_HALO2_DECAL_GLOBALS_SIZE);
	main_halo2_storage.decal_vertices = game_state_halo2_gpu_reserve_block(NULL, NULL, MAIN_HALO2_DECAL_VERTICES_SIZE);
	main_halo2_storage.decal_vertex_cache = game_state_halo2_reserve_block(NULL, NULL, MAIN_HALO2_DECAL_VERTEX_CACHE_SIZE);
}

/* K contrails_pools_allocate (contrail_points.cpp @retail 0x17b7b0) */
void main_halo2_contrails_pools_allocate(
	void)
{
	main_halo2_storage.contrails = data_halo2_new("contrail", 256, 0x48, 0);
	main_halo2_storage.contrail_points = data_halo2_new("contrail point", 1024, 0x38, 0);
}

/* K effects_pools_allocate (effect_instances.cpp @retail 0x175b50), with
the particles' (K particle_allocate_pools @retail 0x173de0) */
void main_halo2_effects_pools_allocate(
	void)
{
	main_halo2_storage.effects = data_halo2_new("effect", 0x100, 0x190, 0);
	main_halo2_storage.effect_locations = data_halo2_new("effect location", 0x200, 0x3C, 0);
	main_halo2_storage.particle_systems = data_halo2_new("particle_system", 0x80, 0x54, 0);
	main_halo2_storage.particles = data_halo2_new("particles", 0x400, 0x40, 0);
	main_halo2_storage.particle_emitters = data_halo2_new("particle_emitter", 0x100, 0x4C, 0);
	main_halo2_storage.particle_locations = data_halo2_new("particle_location", 0x100, 0x34, 0);
}

/* K sound_class_fades_initialize (sound_driver_voices_and_fades.cpp
@retail 0x221850): 54 classes of 0x10, cleared. (K sound_system_initialize,
the next row, takes only static memory) */
void main_halo2_sound_class_fades_initialize(
	void)
{
	main_halo2_storage.sound_class_fades = game_state_halo2_reserve_block("", "", MAIN_HALO2_SOUND_CLASS_FADES_SIZE);
	if (main_halo2_storage.sound_class_fades)
		memset(main_halo2_storage.sound_class_fades, 0, MAIN_HALO2_SOUND_CLASS_FADES_SIZE);
}

/* K sound_permutation_history_initialize (sound_permutation_history.cpp
@retail 0x20aee0): the room kept, not written (the live history is
elsewhere) */
void main_halo2_sound_permutation_history_initialize(
	void)
{
	main_halo2_storage.sound_permutation_history = game_state_halo2_reserve_block(NULL, NULL,
		MAIN_HALO2_SOUND_PERMUTATION_HISTORY_SIZE);
}

/* (the rows' dispose: K clears its pointers; the memory is the state's) */
void main_halo2_storage_dispose(
	void)
{
	memset(&main_halo2_storage, 0, sizeof(main_halo2_storage));
}

#endif
