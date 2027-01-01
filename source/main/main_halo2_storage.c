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
#include "structures/cluster_partitions_halo2.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---------- constants */

enum
{
	/* K CHECK_SIZEs (K/include/main/globals.h, players/player_lifecycle.h,
	physics/physics_globals.h) */
	MAIN_HALO2_RANDOM_SIZE = 0x8,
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
	/* rows 46-66 (the same: looping sound globals, rumble, camera effects,
	the joint states and joint command scripts from K's layouts) */
	MAIN_HALO2_LOOPING_SOUND_GLOBALS_SIZE = 0x244,
	MAIN_HALO2_RUMBLE_SIZE = 4 * 0x88 + 0xC,
	MAIN_HALO2_CAMERA_EFFECTS_SIZE = 0x30 + 4 * 0xA0,
	MAIN_HALO2_HUD_STATE_SIZE = 0x13A8,
	MAIN_HALO2_MOTION_SENSOR_SIZE = 0xBC8,
	MAIN_HALO2_NEW_HUD_SIZE = 0x1E4,
	MAIN_HALO2_FIRST_PERSON_USER_SIZE = 0x20CC,
	/* 4 users x 2 weapons x 2 poses x 64 nodes x 32 bytes */
	MAIN_HALO2_FIRST_PERSON_POSES_SIZE = 4 * 2 * 2 * 64 * 32,
	MAIN_HALO2_CUTSCENE_SIZE = 0x24,
	MAIN_HALO2_INTERPOLATORS_SIZE = 0x204,
	/* K random_numbers.cpp */
	MAIN_HALO2_INITIAL_RANDOM_SEED = 0x78A8,
};

/* ---------- globals */

struct main_halo2_storage main_halo2_storage;

/* ---------- public code */

unsigned int *main_halo2_deterministic_seed(
	void)
{
	static unsigned int none = 0;

	return main_halo2_storage.random ? (unsigned int *)main_halo2_storage.random : &none;
}

/* K _random (real_math_types.h): k_random_multiplier 1664525,
k_random_increment 1013904223, k_random_result_shift 16 */
unsigned int main_halo2_random(
	unsigned int *seed)
{
	*seed = *seed * 1664525U + 1013904223U;
	return *seed >> 16;
}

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
		/* (ours, test-only: HALO_H2_ENGINE_LOCAL_SEED fixes the machine's own
		seed, which the cosmetic effects and particles draw from; never the
		shared seed, which the machines keep in step) */
		if (getenv("HALO_H2_ENGINE_LOCAL_SEED") && *getenv("HALO_H2_ENGINE_LOCAL_SEED"))
			seeds[1] = (unsigned int)strtoul(getenv("HALO_H2_ENGINE_LOCAL_SEED"), NULL, 0);
	}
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

/* K object_looping_sounds_initialize (object_looping_sound_lifecycle.cpp
@retail 0x1887d0): the looping sounds, then their globals (0x244, filled at
the map's start) */
void main_halo2_object_looping_sounds_initialize(
	void)
{
	main_halo2_storage.looping_sounds = data_halo2_new("object looping sounds", 1024, 0x18, 0);
	main_halo2_storage.looping_sound_globals = game_state_halo2_reserve_block("object looping sounds", NULL,
		MAIN_HALO2_LOOPING_SOUND_GLOBALS_SIZE);
}

/* K sound_effect_tracks_allocate (sound_effect_tracks.cpp @retail
0x225a40): two tracks of 0x14 */
void main_halo2_sound_effect_tracks_allocate(
	void)
{
	main_halo2_storage.sound_effect_tracks = game_state_halo2_reserve_block("unknown", "unknown", 2 * 0x14);
}

/* K rumble_allocate_player_states (gamepad_rumble.cpp @retail 0x2229d0) */
void main_halo2_rumble_allocate_player_states(
	void)
{
	main_halo2_storage.rumble = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_RUMBLE_SIZE);
}

/* K camera_effects_allocate (camera_effects_memory.cpp @retail 0x153870) */
void main_halo2_camera_effects_allocate(
	void)
{
	main_halo2_storage.camera_effects = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_CAMERA_EFFECTS_SIZE);
}

/* K interface_start_parts (interface.cpp @retail 0x13e5c7): the HUD's
flags (3 bytes), its state, the scripted waypoints, the motion sensor, the
new HUD, the first-person users, their weapons' poses (aligned to 16) and
the mission objectives. (K window_manager_initialize, the row before, takes
only static memory) */
void main_halo2_interface_start_parts(
	void)
{
	main_halo2_storage.hud_flags = game_state_halo2_reserve_block("hud", NULL, 3);
	main_halo2_storage.hud_state = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_HUD_STATE_SIZE);
	main_halo2_storage.hud_waypoints = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_LOCAL_PLAYER_LIMIT * 4 * 0xC);
	main_halo2_storage.motion_sensor = game_state_halo2_reserve_block("motion sensor", NULL, MAIN_HALO2_MOTION_SENSOR_SIZE);
	main_halo2_storage.new_hud = game_state_halo2_reserve_block("new hud", NULL, MAIN_HALO2_NEW_HUD_SIZE);
	main_halo2_storage.first_person_users = game_state_halo2_reserve_block("unknown", "unknown",
		MAIN_HALO2_LOCAL_PLAYER_LIMIT * MAIN_HALO2_FIRST_PERSON_USER_SIZE);
	main_halo2_storage.first_person_poses = game_state_halo2_malloc_aligned("unknown", "unknown",
		MAIN_HALO2_FIRST_PERSON_POSES_SIZE, 4);
	main_halo2_storage.mission_objectives = game_state_halo2_reserve_block("mission objectives", NULL, 5 * 4);
}

/* K cutscene_initialize (cutscene_state.cpp @retail 0x13bf00), cleared */
void main_halo2_cutscene_initialize(
	void)
{
	main_halo2_storage.cutscene = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_CUTSCENE_SIZE);
	if (main_halo2_storage.cutscene)
		memset(main_halo2_storage.cutscene, 0, MAIN_HALO2_CUTSCENE_SIZE);
}

/* (row 53, K hs_init: the scripts' runtime, source/hs/hs_runtime_halo2.c) */

/* K recorded_animation_allocate_pool (scenario_unit_playback.cpp @retail
0x1fb2f0) */
void main_halo2_recorded_animation_allocate_pool(
	void)
{
	main_halo2_storage.recorded_animations = data_halo2_new("recorded animations", 1, 0xA0, 0);
}

/* K physlib_allocate_simulation_resources (physlib_world.cpp @retail
0x1c25a0), the game's side: the word kept for the simulation (0), and the
scenery map's 2000 words (K physlib_scenery_map_setup.cpp @retail 0x1edbc0,
taken once). The rest is the physics library's, not the game state's
(Rukus, through the physics seam) */
void main_halo2_physics_allocate_simulation_resources(
	void)
{
	main_halo2_storage.physics_word = game_state_halo2_reserve_block("havok", NULL, 4);
	if (main_halo2_storage.physics_word)
		*(long *)main_halo2_storage.physics_word = 0;
	if (!main_halo2_storage.physics_scenery_map)
		main_halo2_storage.physics_scenery_map = game_state_halo2_reserve_block("unknown", "unknown", 2000 * 4);
}

/* K machine_portals_initialize (machine_portal_storage.cpp @retail
0x210db0): a bit for each of 512 portals */
void main_halo2_machine_portals_initialize(
	void)
{
	main_halo2_storage.machine_portals = game_state_halo2_reserve_block("unknown", "unknown", 512 / 8);
}

/* K interpolators_initialize (interpolator_globals.cpp @retail 0x134d90) */
void main_halo2_interpolators_initialize(
	void)
{
	main_halo2_storage.interpolators = game_state_halo2_reserve_block("unknown", "unknown", MAIN_HALO2_INTERPOLATORS_SIZE);
}

/* K checkpoint_sequence_allocate (checkpoint_sequence.cpp @retail 0x225f80) */
void main_halo2_checkpoint_sequence_allocate(
	void)
{
	main_halo2_storage.checkpoint_sequence = game_state_halo2_reserve_block("unknown", "unknown", 4);
}

/* (the rows' dispose: K clears its pointers; the memory is the state's) */
void main_halo2_storage_dispose(
	void)
{
	memset(&main_halo2_storage, 0, sizeof(main_halo2_storage));
}

#endif
