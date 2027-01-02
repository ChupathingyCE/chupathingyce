/*
MAIN_HALO2.C

Halo 2's program and main loop (main_halo2.h). Each function cites its
original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later).

What the Xbox's program does that isn't here yet, in its place in the
order, is said where it goes ("(comes with ...)"), so each system that
comes over knows its slot.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "cache/physical_memory_map.h"
#include "cache/physical_memory_map_halo2.h"
#include "cache/cache_files_halo2.h"
#include "objects/damage_halo2.h"
#include "saved games/game_state_halo2.h"
#include "memory/data_halo2.h"
#include "main/main_halo2.h"
#include "units/first_person_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_placement_halo2.h"
#include "hs/hs_runtime_halo2.h"
#include "hs/cinematics_halo2.h"
#include "sound/sound_halo2.h"
#include "sound/sound_cache_halo2.h"
#include "sound/sound_mcc_halo2.h"
#include "sound/sound_wma_halo2.h"
#include <math.h>
#include "audio_probe.h" /* port: port/linux/game/audio_probe.h, the mixer's recording */
#include "render/render_halo2.h"
#include "rasterizer/rasterizer_halo2.h"
#include "../../port/common/halo2/render/halo2_render.h"
#include "hs/hs_runtime_halo2.h"
#include "physics/physlib_halo2.h"
#include "objects/object_types_halo2.h"
#include "objects/object_variants_halo2.h"
#include "game/game_engine_items_halo2.h"
#include "game/game_engine_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "game/game_results_halo2.h"
#include "game/game_variants_halo2.h"
#include "../../port/common/halo2/net/network_halo2.h" /* port: Halo 2's System Link session */
#include "../../port/common/halo2/net/network_lobby_halo2.h" /* port: the lobby's names */
#include "../../port/common/halo2/ui/halo2_ui.h" /* port: levels_halo2_map_file, the session map's file */
#include "game/game_engine_events_halo2.h"
#include "sound/game_event_sounds_halo2.h"
#include "game/players_halo2.h"
#include "items/weapons_halo2.h"
#include "items/projectiles_halo2.h"
#include "units/vehicles_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "ai/ai_halo2.h"
#include "animations/animation_graph_halo2.h"
#include "units/unit_animation_halo2.h"
#include "objects/object_functions_halo2.h"
#include "devices/devices_halo2.h"
#include "effects/effects_halo2.h"
#include "effects/particles_halo2.h"
#include "effects/material_effects_halo2.h"
#include "units/unit_animation_halo2.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

/* (K's CHECK_SIZE/CHECK_OFFSET, the same in every build) */
typedef char main_halo2_options_size_check[sizeof(struct main_halo2_game_options) == MAIN_HALO2_GAME_OPTIONS_SIZE ? 1 : -1];
typedef char main_halo2_options_path_check[offsetof(struct main_halo2_game_options, map_path) == 0x1C ? 1 : -1];
typedef char main_halo2_options_difficulty_check[offsetof(struct main_halo2_game_options, difficulty) == 0x12A ? 1 : -1];
typedef char main_halo2_options_rules_check[offsetof(struct main_halo2_game_options, multiplayer_rules) == 0x134 ? 1 : -1];
typedef char main_halo2_game_size_check[sizeof(struct main_halo2_current_game) == MAIN_HALO2_CURRENT_GAME_SIZE ? 1 : -1];
typedef char main_halo2_game_mode_check[offsetof(struct main_halo2_current_game, options) == 8 ? 1 : -1];
typedef char main_halo2_game_path_check[offsetof(struct main_halo2_current_game, options.map_path) == 0x24 ? 1 : -1];
typedef char main_halo2_game_bsp_check[offsetof(struct main_halo2_current_game, options.starting_bsp_index) == 0x128 ? 1 : -1];
typedef char main_halo2_game_running_check[offsetof(struct main_halo2_current_game, is_running) == 0x1120 ? 1 : -1];
typedef char main_halo2_game_clusters_check[offsetof(struct main_halo2_current_game, visible_clusters) == 0x1138 ? 1 : -1];
typedef char main_halo2_time_size_check[sizeof(struct main_halo2_game_time) == MAIN_HALO2_GAME_TIME_SIZE ? 1 : -1];

enum
{
	/* K game_options_defaults.cpp */
	MAIN_HALO2_REFRESHES_PER_GAME_TICK = 2,
	MAIN_HALO2_DEFAULT_REFRESH_RATE = 60,
	MAIN_HALO2_INITIAL_RANDOM_SEED = 0x78A8,
	MAIN_HALO2_DIFFICULTY_NORMAL = 1,
	MAIN_HALO2_DEFAULT_TICKS = 900,
};

/* the Xbox set's folder in the data folder (the map folder layout) */
#define MAIN_HALO2_XBOX_MAPS_FOLDER "maps_halo2_xbox"

/* ---------- globals */

static struct
{
	boolean title_entered;
	boolean program_initialized;
	boolean subsystems_started;
	boolean map_loaded;
	boolean stage_begun;
	char error[256];
} main_halo2_globals;

/* K g_current_game, g_game_time_globals */
static struct main_halo2_current_game *main_halo2_game;
static struct main_halo2_game_time *main_halo2_time;

/* ---------- private code */

static boolean main_halo2_fail(
	char const *what)
{
	snprintf(main_halo2_globals.error, sizeof(main_halo2_globals.error), "%s", what);
	return FALSE;
}

/* K game_state_allocate_storage's row: the storage is already there
(game_start_subsystems takes it first) */
static void main_halo2_game_state_initialize(
	void)
{
	game_state_halo2_allocate_storage();
}

/* K game_state_map_begin (@retail, game_state_lifecycle.cpp): the header
written for the map (the session options with the game options) */
static void main_halo2_game_state_map_begin(
	void)
{
	struct cache_file_halo2_header const *header = cache_files_halo2_header();
	struct game_state_halo2_header *saved = game_state_halo2_header();

	if (!saved || !header)
		return;
	memset(saved, 0, sizeof(*saved));
	game_state_halo2_header_stamp(header->scenario_name, header->build_version, header->map_identifier);
	memcpy(saved->options, &main_halo2_game->options, sizeof(saved->options));
}

/* K game_state_bsp_begin (game_state_lifecycle.cpp) */
static void main_halo2_game_state_bsp_begin(
	void)
{
	struct game_state_halo2_header *saved = game_state_halo2_header();

	if (saved)
		saved->loaded_level_part = cache_files_halo2_loaded_structure_index();
}

/* K game_time_globals_allocate (@retail 0x146550) */
static void main_halo2_game_time_allocate(
	void)
{
	main_halo2_time = game_state_halo2_reserve_block("game time", "game time", sizeof(struct main_halo2_game_time));
	if (main_halo2_time)
		memset(main_halo2_time, 0, sizeof(*main_halo2_time));
}

/* K game_time_globals_initialize (@retail 0x1465b0) */
static void main_halo2_game_time_initialize(
	void)
{
	short ticks = main_halo2_game->options.ticks_per_second;

	memset(main_halo2_time, 0, sizeof(*main_halo2_time));
	main_halo2_time->ticks_per_second = ticks;
	main_halo2_time->seconds_per_tick = 1.0f / (float)ticks;
	main_halo2_time->scale = 1.0f;
	main_halo2_time->active = TRUE;
}

/* K game_time_stop (@retail 0x146610) */
static void main_halo2_game_time_stop(
	void)
{
	if (main_halo2_time && main_halo2_time->active)
		main_halo2_time->active = FALSE;
}

/* K g_game_subsystem_callback_table (K/src/main/game_subsystem_callbacks.cpp):
the Xbox's 68 rows in its order, named by each row's first function. The
order fixes a saved game's layout (each row's initialize reserves its
pieces of the game state), so a row stays where it is; an empty one waits
for its system */
static struct main_halo2_subsystem const main_halo2_subsystem_table[MAIN_HALO2_SUBSYSTEM_COUNT] =
{
	{ "transport_layer_create" },
	{ "(empty)" },
	{ "static_memory_pool" },
	{ "random_initialize", main_halo2_random_initialize },
	{ "network_create_subsystems" },
	{ "(empty)" },
	{ "(empty)" },
	{ "(empty)" },
	{ "(empty)" },
	{ "saved_game_storage_initialize" },
	{ "input_gamepad_state_initialize" },
	{ "bink_playback_register_memory_callbacks" },
	{ "(empty)" },
	{ "level_handle_tables_initialize" },
	{ "visibility_allocate_queries" },
	{ "player_betrayal_timers_initialize" },
	{ "game_state_allocate_storage", main_halo2_game_state_initialize, game_state_halo2_release_storage,
		main_halo2_game_state_map_begin, NULL, main_halo2_game_state_bsp_begin },
	{ "game_time_globals_allocate", main_halo2_game_time_allocate, NULL,
		main_halo2_game_time_initialize, main_halo2_game_time_stop },
	{ "game_allegiance_globals_allocate", game_allegiances_halo2_allocate, NULL, game_allegiances_halo2_reset_for_map },
	{ "players_allocate_state", main_halo2_players_allocate_state, main_halo2_storage_dispose,
		players_halo2_map_begin, players_halo2_map_end },
	{ "player_control_allocate_globals", main_halo2_player_control_allocate_globals, NULL,
		player_control_halo2_reset_users },
	{ "player_hint_state_initialize", main_halo2_player_hint_state_initialize },
	{ "game_engine_state_allocate", game_engine_halo2_state_allocate, NULL, game_engine_halo2_set_up_for_map,
		game_engine_halo2_close_for_map },
	{ "simulation_initialize" },
	{ "level_wind" },
	{ "physics_globals_initialize", main_halo2_physics_globals_initialize },
	{ "(empty)" },
	{ "objects_system_create", objects_halo2_system_create, objects_halo2_system_dispose,
		objects_halo2_system_begin_map, objects_halo2_system_end_map, objects_halo2_enter_structure_bsp,
		objects_halo2_leave_structure_bsp, NULL, NULL, objects_halo2_update_active_clusters },
	{ "object_carrier_list_initialize", main_halo2_object_carrier_list_initialize },
	{ "object_interpolated_values_initialize", main_halo2_object_interpolated_values_initialize, NULL,
		object_halo2_interpolated_values_open, object_halo2_interpolated_values_close },
	{ "kill_volumes_initialize", main_halo2_kill_volumes_initialize },
	{ "render_device_initialize", main_halo2_render_device_initialize },
	{ "render_globals_setup", main_halo2_render_globals_setup },
	{ "(empty)" },
	{ "breakable_surface_initialize", main_halo2_breakable_surface_initialize },
	{ "camera_initialize", main_halo2_camera_initialize, NULL, cinematics_halo2_camera_modes_reset,
		cinematics_halo2_camera_clear_map_state },
	{ "camera_observer_initialize", main_halo2_camera_observer_initialize },
	{ "decals_allocate_pool", main_halo2_decals_allocate_pool },
	{ "(empty)" },
	{ "contrails_pools_allocate", main_halo2_contrails_pools_allocate },
	{ "effects_pools_allocate", main_halo2_effects_pools_allocate, NULL, effects_halo2_map_begin, effects_halo2_map_end },
	{ "placement_visible_nodes" },
	{ "physics_initialize_medium_masses" },
	{ "sound_class_fades_initialize", main_halo2_sound_class_fades_initialize },
	{ "sound_system_initialize", sound_halo2_system_initialize, sound_halo2_system_dispose, sound_halo2_system_reset_for_map,
		sound_halo2_system_fade_out_and_stop_all, sound_halo2_update_locations },
	{ "sound_permutation_history_initialize", main_halo2_sound_permutation_history_initialize },
	{ "object_looping_sounds_initialize", main_halo2_object_looping_sounds_initialize },
	{ "sound_effect_tracks_allocate", main_halo2_sound_effect_tracks_allocate },
	{ "rumble_allocate_player_states", main_halo2_rumble_allocate_player_states },
	{ "camera_effects_allocate", main_halo2_camera_effects_allocate, NULL, cinematics_halo2_camera_effects_initialize },
	{ "window_manager_initialize" },
	{ "interface_start_parts", main_halo2_interface_start_parts },
	{ "(empty)" },
	{ "cutscene_initialize", main_halo2_cutscene_initialize, NULL, cinematics_halo2_cutscene_state_reset,
		cinematics_halo2_cutscene_state_stop },
	{ "hs_init", hs_halo2_initialize, hs_halo2_dispose, hs_halo2_map_begin, hs_halo2_map_end },
	{ "recorded_animation_allocate_pool", main_halo2_recorded_animation_allocate_pool },
	{ "(empty)" },
	{ "object_placement_allocate_globals", object_placement_halo2_allocate_globals, NULL,
		object_placement_halo2_map_begin, NULL, object_placement_halo2_bsp_begin, NULL,
		object_placement_halo2_before_bsp_change },
	{ "ai_allocate_game_state", ai_halo2_allocate_game_state, NULL, ai_halo2_map_begin, ai_halo2_map_end },
	/* (the Xbox's Havok rows: Rukus's, through the physics seam) */
	{ "physlib_allocate_simulation_resources", main_halo2_physics_allocate_simulation_resources, NULL,
		physlib_halo2_scenery_map_clear, NULL,
		physlib_halo2_start_structure_simulation, physlib_halo2_stop_structure_simulation },
	{ "players_relocate_after_bsp_load" },
	{ "(empty)" },
	{ "(empty)" },
	{ "machine_portals_initialize", main_halo2_machine_portals_initialize },
	{ "interpolators_initialize", main_halo2_interpolators_initialize },
	{ "(empty)" },
	{ "checkpoint_sequence_allocate", main_halo2_checkpoint_sequence_allocate },
	{ "(empty)" },
};

/* K game_start_subsystems (@retail 0x137c20): the storage, the game's
globals first in it, then the rows in order */
static boolean main_halo2_start_subsystems(
	void)
{
	long i;

	if (!game_state_halo2_allocate_storage())
		return main_halo2_fail("the game state has no room in Halo 2's memory");
	main_halo2_game = game_state_halo2_reserve_block("current game", "globals", sizeof(struct main_halo2_current_game));
	if (!main_halo2_game)
		return main_halo2_fail("the game state has no room for the game's globals");
	memset(main_halo2_game, 0, sizeof(*main_halo2_game));
	main_halo2_game->active_bsp_index = NONE;
	for (i = 0; i < MAIN_HALO2_SUBSYSTEM_COUNT; i++)
	{
		if (main_halo2_subsystem_table[i].initialize)
			main_halo2_subsystem_table[i].initialize();
	}
	main_halo2_globals.subsystems_started = TRUE;
	return TRUE;
}

/* K game_dispose_subsystems (main_run_and_shut_down.cpp): the rows in
reverse */
static void main_halo2_dispose_subsystems(
	void)
{
	long i;

	if (!main_halo2_globals.subsystems_started)
		return;
	for (i = MAIN_HALO2_SUBSYSTEM_COUNT - 1; i >= 0; i--)
	{
		if (main_halo2_subsystem_table[i].dispose)
			main_halo2_subsystem_table[i].dispose();
	}
	main_halo2_game = NULL;
	main_halo2_time = NULL;
	main_halo2_globals.subsystems_started = FALSE;
}

/* K game_map_begin (@retail 0x137ca0), with K game_options_apply
(@retail 0x137dd0): the options copied in, the rows' map_begin in order.
The random numbers all machines share start from the options' seed. (The
variant check comes with its system) */
static void main_halo2_game_map_begin(
	struct main_halo2_game_options const *options)
{
	long i;

	main_halo2_game->is_initializing_map = TRUE;
	main_halo2_game->options = *options;
	main_halo2_game->options.unused_option_flag = FALSE;
	*main_halo2_deterministic_seed() = (unsigned int)main_halo2_game->options.initial_random_state;
	main_halo2_game->is_reverting = FALSE;
	main_halo2_game->finish_countdown_started = FALSE;
	main_halo2_game->focus_type = 0;
	main_halo2_game->active_ragdoll_count = 0;
	for (i = 0; i < MAIN_HALO2_SUBSYSTEM_COUNT; i++)
	{
		if (main_halo2_subsystem_table[i].map_begin)
			main_halo2_subsystem_table[i].map_begin();
	}
	main_halo2_game->is_initializing_map = FALSE;
	main_halo2_game->map_active = TRUE;
}

/* K game_map_end (@retail 0x137d00) */
static void main_halo2_game_map_end(
	void)
{
	long i;

	main_halo2_game->is_running = FALSE;
	for (i = MAIN_HALO2_SUBSYSTEM_COUNT - 1; i >= 0; i--)
	{
		if (main_halo2_subsystem_table[i].map_end)
			main_halo2_subsystem_table[i].map_end();
	}
	main_halo2_game->map_active = FALSE;
}

/* K game_bsp_begin (@retail 0x137d40) */
static void main_halo2_game_bsp_begin(
	void)
{
	long i;

	memset(main_halo2_game->visible_clusters, 0, sizeof(main_halo2_game->visible_clusters));
	memset(main_halo2_game->locally_visible_clusters, 0, sizeof(main_halo2_game->locally_visible_clusters));
	memset(main_halo2_game->active_clusters, 0, sizeof(main_halo2_game->active_clusters));
	main_halo2_game->active_bsp_index = cache_files_halo2_loaded_structure_index();
	for (i = 0; i < MAIN_HALO2_SUBSYSTEM_COUNT; i++)
	{
		if (main_halo2_subsystem_table[i].bsp_begin)
			main_halo2_subsystem_table[i].bsp_begin();
	}
}

/* K game_bsp_end (@retail 0x137da0) */
static void main_halo2_game_bsp_end(
	void)
{
	long i;

	for (i = MAIN_HALO2_SUBSYSTEM_COUNT - 1; i >= 0; i--)
	{
		if (main_halo2_subsystem_table[i].bsp_end)
			main_halo2_subsystem_table[i].bsp_end();
	}
	main_halo2_game->active_bsp_index = NONE;
}

/* K structure_change (scenario_structure_change.cpp), the parts that
exist: the section left, the new one loaded, its start told. NONE leaves
the current one */
static boolean main_halo2_structure_change(
	short structure_index)
{
	long i;

	if (main_halo2_game->active_bsp_index != NONE)
	{
		for (i = 0; i < MAIN_HALO2_SUBSYSTEM_COUNT; i++)
		{
			if (main_halo2_subsystem_table[i].before_bsp_change)
				main_halo2_subsystem_table[i].before_bsp_change(structure_index);
		}
		main_halo2_game_bsp_end();
		cache_files_halo2_unload_structure_bsp();
	}
	if (structure_index == NONE)
		return TRUE;
	if (!cache_files_halo2_load_structure_bsp(structure_index))
		return main_halo2_fail("the starting section of the level doesn't load");
	main_halo2_game_bsp_begin();
	return TRUE;
}

/* (the headless run's lines, in the game's log) */
static void main_halo2_log(
	char const *format,
	...)
{
	char line[512];
	va_list arguments;

	va_start(arguments, format);
	vsnprintf(line, sizeof(line), format, arguments);
	va_end(arguments);
	platform_log("%s", line);
}

/* the physics after the run: "physics: C components, B bodies (M moving,
A awake), hash H; crates: N resting, lowest drop D" (the physics test reads
it) */
static void main_halo2_log_physics(
	char const *when)
{
	long components, bodies, moving, awake, index, resting = 0, crates = 0;
	unsigned long hash;

	physlib_halo2_statistics(&components, &bodies, &moving, &awake, &hash);
	if (objects_halo2_globals.headers && objects_halo2_globals.headers->valid)
	{
		for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
			index = data_halo2_next_index(objects_halo2_globals.headers, index))
		{
			struct object_halo2_header const *header = object_halo2_header_get(index);
			struct object_halo2 const *object = object_halo2_get(index);

			if (header->type != _object_halo2_crate)
				continue;
			crates++;
			if ((object->rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1)
				resting++;
			main_halo2_log("halo2 engine: %s: crate %ld at %.4f %.4f %.4f%s", when, index & 0xFFFF, object->position.x,
				object->position.y, object->position.z, header->cluster_index == NONE ? " (outside)" : "");
		}
	}
	{
		long mapped, skipping, shadowless, skipping_damage;

		object_types_halo2_statistics(&mapped, &skipping, &shadowless, &skipping_damage);
		main_halo2_log("halo2 engine: %s: types: %ld scenery mapped, %ld scenery not obstacles, %ld sound scenery without shadows, %ld crates skip damage",
			when, mapped, skipping, shadowless, skipping_damage);
	}
	main_halo2_log("halo2 engine: %s: physics: %ld components, %ld bodies (%ld moving, %ld awake), hash %08lx; crates: %ld of %ld resting",
		when, components, bodies, moving, awake, hash, resting, crates);
}

/* the map items and the player: "items: 12 of 14 placements have objects
(weapon 9, ...); player 0 at start 3: biped at x y z" */
static void main_halo2_log_items(
	char const *when)
{
	static char const *const names[OBJECT_HALO2_TYPE_COUNT] =
	{
		"biped", "vehicle", "weapon", "equipment", "garbage", "projectile", "scenery", "machine", "control",
		"light_fixture", "sound_scenery", "crate", "creature"
	};
	long placements, matching, with_objects, by_type[OBJECT_HALO2_TYPE_COUNT], unit, type;
	short location;
	char line[256];
	int used = 0;

	game_engine_items_halo2_statistics(&placements, &matching, &with_objects, by_type, &location, &unit);
	line[0] = 0;
	for (type = 0; type < OBJECT_HALO2_TYPE_COUNT; type++)
	{
		if (by_type[type] && used < (int)sizeof(line))
			used += snprintf(line + used, sizeof(line) - used, "%s%s %ld", used ? ", " : "", names[type], by_type[type]);
	}
	main_halo2_log("halo2 engine: %s: items: %ld of %ld placements for the game type, %ld with objects (%s)", when, matching,
		placements, with_objects, line);
	if (unit != NONE)
	{
		struct object_halo2_header const *header = object_halo2_header_get(unit);
		struct object_halo2 const *object = object_halo2_get(unit);

		main_halo2_log("halo2 engine: %s: player 0 at start %d: %s at %.4f %.4f %.4f%s", when, (int)location,
			header->type < OBJECT_HALO2_TYPE_COUNT ? names[header->type] : "object", object->position.x, object->position.y,
			object->position.z, header->cluster_index == NONE ? " (outside)" : "");
	}
	else
	{
		main_halo2_log("halo2 engine: %s: player 0 has no unit", when);
	}
}

/* the objects placed, by type, against the scenario's placements: "objects
placed: scenery 12 of 14, ..." (the Lockout test reads it) */
static void main_halo2_log_objects(
	void)
{
	static char const *const names[OBJECT_HALO2_TYPE_COUNT] =
	{
		"biped", "vehicle", "weapon", "equipment", "garbage", "projectile", "scenery", "machine", "control",
		"light_fixture", "sound_scenery", "crate", "creature"
	};
	long placed[OBJECT_HALO2_TYPE_COUNT], placements[OBJECT_HALO2_TYPE_COUNT];
	char line[512];
	long type, used = 0, total = 0;

	objects_halo2_count_by_type(placed);
	object_placement_halo2_counts(placements);
	line[0] = 0;
	for (type = 0; type < OBJECT_HALO2_TYPE_COUNT; type++)
	{
		total += placed[type];
		if (!placed[type] && !placements[type])
			continue;
		used += snprintf(line + used, sizeof(line) - used, "%s%s %ld of %ld", used ? ", " : "", names[type],
			placed[type], placements[type]);
		if (used >= (long)sizeof(line))
			break;
	}
	main_halo2_log("halo2 engine: %ld objects placed, %ld failed: %s", total, object_placement_halo2_failure_count(),
		total ? line : "none");
}

/* ---------- public code */

/* the title switch (ours: the Xbox runs one title per boot) */
boolean main_halo2_title_enter(
	void)
{
	if (main_halo2_globals.title_entered)
		return TRUE;
	physical_memory_free();
	if (!physical_memory_halo2_reserve())
	{
		physical_memory_allocate();
		return main_halo2_fail("Halo 2's memory range (0x80061000 up) can't be reserved");
	}
	main_halo2_globals.title_entered = TRUE;
	return TRUE;
}

void main_halo2_title_leave(
	void)
{
	if (!main_halo2_globals.title_entered)
		return;
	main_halo2_map_unload();
	main_halo2_program_dispose();
	physical_memory_halo2_release();
	physical_memory_allocate();
	main_halo2_globals.title_entered = FALSE;
}

/* K program_initialize (@retail 0x12000), after program_run's first
stage (physical_memory_halo2_reserve). The rows the Xbox runs before the
game state: (comes with the fonts: fonts_initialize), (comes with the
map cache's copies: cache_files_reset_and_open; ours read in place),
(comes with the animation graphs: animation_cache_initialize, virtual
memory, not the stages). After the game state: (render_device_initialize,
input_open_devices: with the renderer and input), then
sound_system_initialize, its cache's memory after the renderer's */
boolean main_halo2_program_initialize(
	void)
{
	if (main_halo2_globals.program_initialized)
		return TRUE;
	if (!physical_memory_halo2_reserved())
		return main_halo2_fail("Halo 2's memory isn't reserved");
	if (!game_state_halo2_allocate_storage())
		return main_halo2_fail("the game state has no room in Halo 2's memory");
	sound_halo2_system_initialize();
	/* K main_run_and_shut_down.cpp: the subsystems start before the loop */
	if (!main_halo2_start_subsystems())
		return FALSE;
	main_halo2_globals.program_initialized = TRUE;
	return TRUE;
}

void main_halo2_program_dispose(
	void)
{
	if (!main_halo2_globals.program_initialized)
		return;
	main_halo2_dispose_subsystems();
	/* K program_dispose (@retail 0x12080) */
	sound_halo2_system_dispose();
	main_halo2_globals.program_initialized = FALSE;
}

/* K game_options_set_defaults (@retail 0x138110): the tick rate half the
display's refresh (30 at 60 Hz, 25 at 50 Hz). (The game's id comes from
the transport's random bytes with the network) */
void main_halo2_game_options_set_defaults(
	struct main_halo2_game_options *options,
	long refresh_rate)
{
	memset(options, 0, sizeof(*options));
	options->game_mode = _main_halo2_game_mode_campaign_level;
	options->simulation_mode = _main_halo2_simulation_local;
	if (refresh_rate <= 0)
		refresh_rate = MAIN_HALO2_DEFAULT_REFRESH_RATE;
	options->difficulty = MAIN_HALO2_DIFFICULTY_NORMAL;
	options->ticks_per_second = (short)(refresh_rate / MAIN_HALO2_REFRESHES_PER_GAME_TICK);
	options->campaign_id = NONE;
	options->map_id = NONE;
	options->initial_random_state = MAIN_HALO2_INITIAL_RANDOM_SEED;
}

/* K main_load_from_options (map_resource_startup.cpp) and K
main_start_loaded_map (@retail 0x18f000): the map's stage begun (K
main_map_enter_loading_state @retail 0x18ec20), its tags loaded, the game
begun on it and its starting section loaded. (Object placement, lights,
players, the game engine and squads come with their systems) */
boolean main_halo2_map_load(
	struct main_halo2_game_options const *options,
	char const *map_file)
{
	if (!main_halo2_globals.program_initialized)
		return main_halo2_fail("Halo 2's program isn't started");
	main_halo2_map_unload();
	if (!physical_memory_halo2_begin_nested_heap())
		return main_halo2_fail("Halo 2's memory has no stage left for the map");
	main_halo2_globals.stage_begun = TRUE;
	if (!cache_files_halo2_load_map(map_file))
	{
		snprintf(main_halo2_globals.error, sizeof(main_halo2_globals.error), "the map doesn't load: %s",
			cache_files_halo2_error());
		physical_memory_halo2_end_nested_heap();
		main_halo2_globals.stage_begun = FALSE;
		return FALSE;
	}
	main_halo2_globals.map_loaded = TRUE;
	/* K game_memory_stage_callbacks.cpp: the animation cache's memory in the
	map's stage (K animation_cache_memory_initialize), before the game begins */
	if (!animation_cache_halo2_initialize_for_new_map(options->game_mode == _main_halo2_game_mode_campaign_level))
		main_halo2_log("halo2 engine: no room in the map's stage for the animation cache: clips in resources won't read");
	main_halo2_game_map_begin(options);
	object_placement_halo2_spawn_map_objects(FALSE);
	players_halo2_add_from_options();
	if (!main_halo2_structure_change(options->starting_bsp_index))
	{
		char reason[sizeof(main_halo2_globals.error)];

		memcpy(reason, main_halo2_globals.error, sizeof(reason));
		main_halo2_game_map_end();
		main_halo2_map_unload();
		memcpy(main_halo2_globals.error, reason, sizeof(reason));
		return FALSE;
	}
	/* K main_start_loaded_map: the game engine's start after the section
	(K game_engine_start_game @retail 0x158530), before the squads */
	if (main_halo2_game->options.game_mode == _main_halo2_game_mode_multiplayer)
	{
		game_engine_halo2_start_game();
		/* K simulation_world's start: the game results' record */
		game_results_halo2_start();
	}
	/* K main_start_loaded_map: the squads that start on the map, after the
	section (K squad_spawn_on_map_start @retail 0x200d80; a distributed
	client's come with the network's) */
	if (main_halo2_game->options.game_mode == _main_halo2_game_mode_campaign_level ||
		main_halo2_game->options.game_mode == _main_halo2_game_mode_multiplayer)
		ai_squads_halo2_spawn_on_map_start();
	main_halo2_game->is_running = TRUE;
	return TRUE;
}

/* K main_unload_current_map (@retail 0x18eb80): the section left, the game
ended, the map disposed and its stage given back with everything in it */
void main_halo2_map_unload(
	void)
{
	if (main_halo2_game && main_halo2_game->is_running)
	{
		main_halo2_structure_change(NONE);
		main_halo2_game_map_end();
	}
	animation_cache_halo2_dispose_from_old_map();
	if (main_halo2_globals.map_loaded)
		cache_files_halo2_dispose_map();
	main_halo2_globals.map_loaded = FALSE;
	if (main_halo2_globals.stage_begun)
		physical_memory_halo2_end_nested_heap();
	main_halo2_globals.stage_begun = FALSE;
}

/* K game_loop_tick (@retail 0x137fe0): a local game's update always runs.
The scripts run in their place (K hs_scheduler_update), the cutscene and
the scripted camera in theirs (K cutscene_update and the camera's count
down: cinematics_halo2_tick_update). (The simulation's update, and the rest
of K game_loop_tick_update's systems in its order: players, the seed, AI,
recorded animation, sound cooldowns, the game engine, results, [scripts],
clusters, objects, physics, impacts, effects, lights, rounds, countdowns,
checkpoints, [cutscenes], the animation cache, betrayal, first person,
camera effects, the HUD, resource waits, [the scripted camera]: each with
its system) */
/* K game_clusters_update (game_loop.cpp @retail), a stand-in until the
players and their views come over: with no one to see from, every cluster
of the loaded section is active (the headless run's camera sees it all).
The rows are told of a change, as K tells them */
static void main_halo2_game_clusters_update(
	void)
{
	unsigned long old_active[MAIN_HALO2_CLUSTER_MASK_WORDS];
	long count = objects_halo2_structure_cluster_count(), i;

	if (count > MAIN_HALO2_CLUSTER_MASK_WORDS * 32)
		count = MAIN_HALO2_CLUSTER_MASK_WORDS * 32;
	memcpy(old_active, main_halo2_game->active_clusters, sizeof(old_active));
	memset(main_halo2_game->active_clusters, 0, sizeof(main_halo2_game->active_clusters));
	for (i = 0; i < count; i++)
		main_halo2_game->active_clusters[i >> 5] |= 1UL << (i & 31);
	memcpy(main_halo2_game->visible_clusters, main_halo2_game->active_clusters, sizeof(main_halo2_game->visible_clusters));
	if (memcmp(old_active, main_halo2_game->active_clusters, sizeof(old_active)))
	{
		for (i = 0; i < MAIN_HALO2_SUBSYSTEM_COUNT; i++)
		{
			if (main_halo2_subsystem_table[i].active_clusters_changed)
				main_halo2_subsystem_table[i].active_clusters_changed(old_active, main_halo2_game->active_clusters, count);
		}
	}
}

/* K game_loop_tick (@retail 0x137fe0) and game_loop_tick_update, the parts
that exist: the players' spawns and actions (K
players_update_spawns_and_actions), the
map items (K game_engine_tick_gameplay), the clusters, the physics step and
the objects' motion after it, the clock */
void main_halo2_game_tick(
	void)
{
	if (!main_halo2_game || !main_halo2_game->is_running || !main_halo2_time)
		return;
	players_halo2_tick();
	/* K ai_run_tick @retail 0x1c83c0 (after the players and the seed's stir,
	in K game_loop_tick_update's order) */
	ai_halo2_run_tick();
	/* K sound_update_cooldowns @retail 0x20b660 (after the players, in
	K game_loop_tick_update's order) */
	sound_halo2_update_cooldowns();
	/* K game_engine_tick_gameplay @retail 0x15c150 (the map's items in it) */
	game_engine_halo2_tick_gameplay();
	/* K game_loop_tick_update: the game results after the game engine */
	game_results_halo2_update(game_engine_halo2_scores_changed());
	/* K game_loop_tick_update (game_loop.cpp): the scripts after the game
	engine's gameplay tick and before the clusters and objects */
	hs_halo2_scheduler_update();
	main_halo2_game_clusters_update();
	objects_halo2_run_tick_updates();
	physlib_halo2_world_step();
	objects_halo2_update_after_physics();
	objects_halo2_finish_tick();
	/* K game_loop_tick_update: impacts_update (waiting), then
	effects_advance_tick, before the lights and the players' late update */
	effects_halo2_advance_tick();
	/* K game_loop_tick_update: the rounds' transitions before the players'
	late update, the finish countdown after it */
	game_engine_halo2_update_round_transitions();
	players_halo2_late_update();
	game_engine_halo2_finish_countdown_update();
	cinematics_halo2_tick_update();
	/* K animation_cache_update (game_loop.cpp:201, after cutscene_update) */
	animation_cache_halo2_update();
	/* K first_person_users_tick_all (game_loop.cpp:203, after the
	animation cache) */
	first_person_halo2_tick_all();
	unit_animation_halo2_trace_tick();
	object_functions_halo2_trace_tick();
	devices_halo2_trace_tick();
	/* K hud_tick_all_players (game_loop.cpp:205): the HUD's messages age */
	hud_messages_halo2_tick();
	main_halo2_time->game_time++;
}

struct main_halo2_current_game *main_halo2_current_game(
	void)
{
	return main_halo2_game;
}

struct main_halo2_game_time *main_halo2_game_time(
	void)
{
	return main_halo2_time;
}

struct main_halo2_subsystem const *main_halo2_subsystems(
	void)
{
	return main_halo2_subsystem_table;
}

char const *main_halo2_error(
	void)
{
	return main_halo2_globals.error;
}

/* (ours) the camera's visibility query's result in the log: its cluster
and the clusters found, in the order found */
static void main_halo2_log_visibility(
	char const *name,
	struct rasterizer_halo2_camera const *camera)
{
	struct visibility_halo2_result const *result = visibility_halo2_camera_result();
	char list[VISIBILITY_HALO2_VISIBLE_CLUSTER_LIMIT * 5 + 1];
	long used = 0;
	long index;

	list[0] = 0;
	for (index = 0; index < result->cluster_count && used < (long)sizeof(list) - 6; index++)
		used += snprintf(list + used, sizeof(list) - used, "%s%d", index ? " " : "", (int)result->clusters[index]);
	main_halo2_log("halo2 engine: visibility %s: view %dx%d, camera cluster %d%s, %d clusters (%s), %ld windows%s", name,
		(int)(camera->right - camera->left), (int)(camera->bottom - camera->top), (int)result->camera_cluster,
		result->camera_outside ? " (outside: its last)" : "", (int)result->cluster_count, list, result->windows,
		result->complete ? "" : ", out of room");
}

/* (ours) HALO_H2_ENGINE_VISIBILITY_CAMERAS: each camera file's visibility
query run headless (no device) and logged, files separated by ';' */
static void main_halo2_visibility_cameras(
	char const *files)
{
	char path[512];
	char const *start = files;

	while (start && *start)
	{
		char const *end = strchr(start, ';');
		size_t length = end ? (size_t)(end - start) : strlen(start);
		struct rasterizer_halo2_camera camera;

		if (length > 0 && length < sizeof(path))
		{
			memcpy(path, start, length);
			path[length] = 0;
			if (render_halo2_camera_load(path, &camera))
			{
				visibility_halo2_camera_run(&camera);
				main_halo2_log_visibility(path, &camera);
			}
			else
			{
				main_halo2_log("halo2 engine: visibility %s: the camera file can't be read", path);
			}
		}
		start = end ? end + 1 : NULL;
	}
}

/* (ours) frames of the native engine drawn from a fixed camera
(HALO_H2_ENGINE_FRAMES; HALO_H2_ENGINE_CAMERA a file in the debug camera's
format, else the default), a tick before each, the frame
HALO_H2_ENGINE_SHOT_FRAME (default: 8 before the last) saved as
HALO_H2_ENGINE_SHOT (default "native") in debug.screenshot_directory. The
player's view comes with the players and the director; until then the
ticks run after the frames */
static long main_halo2_render_frames(
	long frames)
{
	extern char halo_screenshot_name[64];
	char const *camera_file = getenv("HALO_H2_ENGINE_CAMERA");
	char const *shot_text = getenv("HALO_H2_ENGINE_SHOT_FRAME");
	char const *shot_name = getenv("HALO_H2_ENGINE_SHOT");
	long shot_frame = shot_text && *shot_text ? strtol(shot_text, NULL, 10) : frames - 8;
	struct rasterizer_halo2_camera camera;
	struct render_halo2_frame_statistics statistics;
	long frame;

	if (!render_halo2_map_begin())
	{
		main_halo2_log("halo2 engine: nothing to draw with (render_halo2_map_begin: the device, or %ld bytes of the "
			"map's memory left for the geometry cache)", physical_memory_halo2_available());
		return 0;
	}
	/* (HALO_H2_ENGINE_BITMAP_CHECK=<host file>: every bitmap read, a line
	each, bitmaps_halo2.c) */
	if (getenv("HALO_H2_ENGINE_BITMAP_CHECK") && *getenv("HALO_H2_ENGINE_BITMAP_CHECK"))
	{
		long checked, read, failed;

		bitmaps_halo2_check(getenv("HALO_H2_ENGINE_BITMAP_CHECK"), &checked, &read, &failed);
		main_halo2_log("halo2 engine: bitmap check: %ld bitmaps, %ld read, %ld not read", checked, read, failed);
	}
	if (!camera_file || !*camera_file || !render_halo2_camera_load(camera_file, &camera))
	{
		if (camera_file && *camera_file)
			main_halo2_log("halo2 engine: the camera file %s can't be read: the default camera", camera_file);
		render_halo2_camera_default(&camera);
	}
	main_halo2_log("halo2 engine: camera at %.3f %.3f %.3f looking %.3f %.3f %.3f, %.4f across, view %dx%d",
		camera.position[0], camera.position[1], camera.position[2], camera.forward[0], camera.forward[1], camera.forward[2],
		camera.horizontal_field_of_view, (int)(camera.right - camera.left), (int)(camera.bottom - camera.top));
	memset(&statistics, 0, sizeof(statistics));
	for (frame = 0; frame < frames; frame++)
	{
		if (frame == shot_frame)
			snprintf(halo_screenshot_name, 64, "%s", shot_name && *shot_name ? shot_name : "native");
		render_halo2_frame(&camera, &statistics);
	}
	main_halo2_log("halo2 engine: drew %ld frames: %ld of %ld clusters, %ld of %ld parts (%ld triangles), passes %ld found "
		"%ld missing, %ld textured, %ld vertex programs (%ld failed), %ld geometry blocks read (%ld bytes), %ld bitmaps read "
		"(%ld bytes, %ld failed), %ld sky parts, %ld of %ld objects drawn (%ld parts)", frames,
		statistics.clusters_linked, statistics.clusters, statistics.parts_drawn, statistics.parts, statistics.triangles,
		statistics.passes_found, statistics.passes_missing, statistics.passes_textured, statistics.programs,
		statistics.program_failures, statistics.geometry_reads, statistics.geometry_bytes, statistics.bitmap_reads,
		statistics.bitmap_bytes, statistics.bitmap_failures, statistics.sky_parts, statistics.objects_drawn, statistics.objects,
		statistics.object_parts);
	main_halo2_log_visibility("frame", &camera);
	render_halo2_map_end();
	return frames;
}

/* (ours) HALO_H2_NET_LOBBY=<menu map>: the session's lobby on that map
(K's lobby lives on the main menu's map, mainmenu) until its game
launches: each pass of the session's wait draws a frame, which runs the
menus and their scripted presses (HALO_H2_ENGINE_MENU_INPUT), so a
player's start in the lobby's screen begins the countdown. The game's map
loads after it, as the game's launch loads it on the Xbox */
struct main_halo2_lobby_frames
{
	struct rasterizer_halo2_camera camera;
	struct render_halo2_frame_statistics statistics;
	long frames;
};

static void main_halo2_lobby_frame(
	void *context)
{
	extern char halo_screenshot_name[64];
	struct main_halo2_lobby_frames *lobby = (struct main_halo2_lobby_frames *)context;
	unsigned long start = system_milliseconds();
	char const *shots = getenv("HALO_H2_ENGINE_LOBBY_SHOTS");
	long elapsed;

	/* (HALO_H2_ENGINE_LOBBY_SHOTS=<frame>:<name>,...: shots of the menus at those frames, in
	debug.screenshot_directory) */
	while (shots && *shots)
	{
		char const *end = strchr(shots, ',');
		char const *colon = strchr(shots, ':');
		size_t length = end ? (size_t)(end - shots) : strlen(shots);

		if (colon && colon < shots + length && strtol(shots, NULL, 10) == lobby->frames)
		{
			size_t name_length = (size_t)(shots + length - (colon + 1));

			if (name_length > 63)
				name_length = 63;
			memcpy(halo_screenshot_name, colon + 1, name_length);
			halo_screenshot_name[name_length] = 0;
		}
		shots = end ? end + 1 : NULL;
	}
	render_halo2_frame(&lobby->camera, &lobby->statistics);
	lobby->frames++;
	/* the menus' clock steps 33 ms a frame (ui_halo2.c) */
	elapsed = (long)(system_milliseconds() - start);
	if (elapsed < 33)
		Sleep((unsigned long)(33 - elapsed));
}

/* (ours, a lab aid) the variant a headless game plays without the menus:
the defaults of the game type HALO_H2_ENGINE_GAME_TYPE names (an engine
number, Slayer's 2 by default; K game_variant_initialize_defaults) with
HALO_H2_ENGINE_TEAMS (1 on, 0 off), HALO_H2_ENGINE_SCORE_LIMIT,
HALO_H2_ENGINE_TIME_LIMIT (seconds), HALO_H2_ENGINE_RESPAWN_TIME (seconds)
HALO_H2_ENGINE_ROUNDS (the round limit's choice),
HALO_H2_ENGINE_FRIENDLY_FIRE (1 on, 0 off) and HALO_H2_ENGINE_MODE_PARAMETER
(the game type's one setting: King of the Hill's seconds to a move) set
over them */
#define MAIN_HALO2_LAB_FRIENDLY_FIRE_FLAG 0x80 /* K _variant_friendly_fire_bit 7 */
#define MAIN_HALO2_MCC_MAP_VERSION 13      /* HALO2_MCC_VERSION */
#define MAIN_HALO2_MCC_MAP_TYPE_OFFSET 0x18
static void main_halo2_lab_variant(
	struct game_variant_halo2 *variant)
{
	char const *type = getenv("HALO_H2_ENGINE_GAME_TYPE");
	char const *teams = getenv("HALO_H2_ENGINE_TEAMS");
	char const *score = getenv("HALO_H2_ENGINE_SCORE_LIMIT");
	char const *time_limit = getenv("HALO_H2_ENGINE_TIME_LIMIT");
	char const *respawn = getenv("HALO_H2_ENGINE_RESPAWN_TIME");
	char const *rounds = getenv("HALO_H2_ENGINE_ROUNDS");
	char const *friendly_fire = getenv("HALO_H2_ENGINE_FRIENDLY_FIRE");
	char const *mode_parameter = getenv("HALO_H2_ENGINE_MODE_PARAMETER");
	long engine = type && *type ? atol(type) : GAME_ENGINE_HALO2_TYPE_SLAYER;
	long defaults_index;

	switch (engine)
	{
	case GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG: defaults_index = _game_variant_defaults_halo2_capture_the_flag; break;
	case GAME_ENGINE_HALO2_TYPE_ODDBALL: defaults_index = _game_variant_defaults_halo2_oddball; break;
	case GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL: defaults_index = _game_variant_defaults_halo2_king_of_the_hill; break;
	case GAME_ENGINE_HALO2_TYPE_JUGGERNAUT: defaults_index = _game_variant_defaults_halo2_juggernaut; break;
	case GAME_ENGINE_HALO2_TYPE_TERRITORIES: defaults_index = _game_variant_defaults_halo2_territories; break;
	case GAME_ENGINE_HALO2_TYPE_ASSAULT: defaults_index = _game_variant_defaults_halo2_assault; break;
	default: defaults_index = _game_variant_defaults_halo2_slayer; break;
	}
	game_variant_halo2_initialize_defaults(variant, defaults_index);
	if (teams && *teams)
	{
		if (atol(teams))
			variant->rule_flags |= GAME_VARIANT_HALO2_TEAMS_FLAG;
		else
			variant->rule_flags &= ~(uint32_t)GAME_VARIANT_HALO2_TEAMS_FLAG;
	}
	if (score && *score)
		variant->score_limit = (int32_t)atol(score);
	if (time_limit && *time_limit)
		variant->round_time_limit = (int32_t)atol(time_limit);
	if (respawn && *respawn)
		variant->respawn_time = (int32_t)atol(respawn);
	if (rounds && *rounds)
		variant->round_limit = (int32_t)atol(rounds);
	if (friendly_fire && *friendly_fire)
	{
		if (atol(friendly_fire))
			variant->rule_flags |= MAIN_HALO2_LAB_FRIENDLY_FIRE_FLAG;
		else
			variant->rule_flags &= ~(uint32_t)MAIN_HALO2_LAB_FRIENDLY_FIRE_FLAG;
	}
	if (mode_parameter && *mode_parameter)
		variant->settings.king.mode_parameter = (int16_t)atol(mode_parameter);
}

/* (ours) the session's game type and its teams, from the game's roster (K game_options' variant) */
static long main_halo2_session_engine_type = GAME_ENGINE_HALO2_TYPE_INACTIVE;
static boolean main_halo2_session_variant_teams = FALSE;

/* K player_name_choose_random for the session's host (network_lobby_halo2.h), from the lobby map's globals */
static int main_halo2_random_player_name(
	uint16_t *name,
	int32_t capacity)
{
	return player_halo2_name_choose_random((unsigned short *)name, (long)capacity) ? 1 : 0;
}

static boolean main_halo2_wait_in_lobby(
	char const *lobby_map,
	struct network_halo2_game_roster *roster)
{
	static struct main_halo2_lobby_frames lobby;
	struct main_halo2_game_options lobby_options;
	char lobby_file[MAIN_HALO2_MAP_PATH_SIZE];
	boolean waited;

	snprintf(lobby_file, sizeof(lobby_file), "d:\\%s\\%s.map", MAIN_HALO2_XBOX_MAPS_FOLDER, lobby_map);
	main_halo2_game_options_set_defaults(&lobby_options, MAIN_HALO2_DEFAULT_REFRESH_RATE);
	strncpy(lobby_options.map_path, lobby_file, sizeof(lobby_options.map_path) - 1);
	lobby_options.game_mode = _main_halo2_game_mode_main_menu;
	if (!main_halo2_map_load(&lobby_options, lobby_file))
	{
		main_halo2_log("halo2 engine: FAILED: the lobby's map: %s", main_halo2_error());
		return FALSE;
	}
	if (!render_halo2_map_begin())
	{
		main_halo2_log("halo2 engine: nothing to draw with (render_halo2_map_begin: the device, or %ld bytes of the "
			"map's memory left for the geometry cache)", physical_memory_halo2_available());
		main_halo2_map_unload();
		return FALSE;
	}
	memset(&lobby, 0, sizeof(lobby));
	render_halo2_camera_default(&lobby.camera);
	main_halo2_log("halo2 engine: the lobby on %s", lobby_file);
	network_halo2_lobby_set_random_name_proc(main_halo2_random_player_name);
	waited = network_halo2_wait_for_game_in_lobby(roster, main_halo2_lobby_frame, &lobby) != 0;
	network_halo2_lobby_set_random_name_proc(NULL);
	main_halo2_log("halo2 engine: left the lobby after %ld frames", lobby.frames);
	render_halo2_map_end();
	main_halo2_map_unload();
	return waited;
}

/* (ours) the game's random seed (K the first of the random block's two) */
static unsigned long main_halo2_random_seed(
	void)
{
	unsigned int const *seeds = main_halo2_storage.random;

	return seeds ? seeds[0] : 0;
}

/* (ours) a hash of the game's state for the network's tests: the game time,
the seed, the physics world's moving bodies and every object's type, place,
facing and motion (FNV-1a) */
static unsigned long main_halo2_state_hash(
	void)
{
	unsigned long hash = 2166136261UL;
	long components, bodies, moving, awake, index;
	unsigned long physics_hash;
	unsigned int words[4];
	int i;

#define MAIN_HALO2_HASH(data, count) \
	for (i = 0; i < (int)(count); i++) \
		hash = ((hash ^ ((unsigned char const *)(data))[i]) * 16777619UL) & 0xFFFFFFFFUL
	physlib_halo2_statistics(&components, &bodies, &moving, &awake, &physics_hash);
	words[0] = (unsigned int)main_halo2_time->game_time;
	words[1] = (unsigned int)main_halo2_random_seed();
	words[2] = (unsigned int)physics_hash;
	words[3] = (unsigned int)moving;
	MAIN_HALO2_HASH(words, sizeof(words));
	if (objects_halo2_globals.headers && objects_halo2_globals.headers->valid)
	{
		for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
			index = data_halo2_next_index(objects_halo2_globals.headers, index))
		{
			struct object_halo2_header const *header = object_halo2_header_get(index);
			struct object_halo2 const *object = object_halo2_get(index);

			words[0] = (unsigned int)index;
			words[1] = (unsigned int)header->type;
			MAIN_HALO2_HASH(words, 2 * sizeof(words[0]));
			MAIN_HALO2_HASH(&object->position, sizeof(object->position));
			MAIN_HALO2_HASH(&object->forward, sizeof(object->forward));
			MAIN_HALO2_HASH(&object->linear_velocity, sizeof(object->linear_velocity));
		}
	}
#undef MAIN_HALO2_HASH
	return hash;
}

/* the actions carry over the network as the Xbox's bytes */
typedef char main_halo2_action_size_check[sizeof(struct player_action_halo2) == sizeof(struct simulation_halo2_player_action) &&
	sizeof(struct simulation_halo2_player_action) == PLAYER_ACTION_HALO2_SIZE ? 1 : -1];
typedef char main_halo2_machine_size_check[sizeof(struct network_halo2_machine_address) == 6 ? 1 : -1];

/* (the host's) a remote player's action for the tick (network_halo2.h) */
static boolean main_halo2_remote_action(
	unsigned char const machine[6],
	short machine_user_index,
	struct player_action_halo2 *action)
{
	return network_halo2_remote_action((struct network_halo2_machine_address const *)machine, machine_user_index,
		(int32_t)main_halo2_time->game_time, main_halo2_time->seconds_per_tick, (struct simulation_halo2_player_action *)action) != 0;
}

/* (ours, for the network's log) each player's unit's position */
static void main_halo2_player_positions(
	char *text,
	size_t size)
{
	size_t length = 0;
	long index;

	text[0] = 0;
	for (index = players_halo2_next_index(NONE); index != NONE; index = players_halo2_next_index(index))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		struct object_halo2 const *object;

		if (!player || player->unit_index == NONE || !(object = object_halo2_get(player->unit_index)))
			continue;
		if (length < size)
			length += (size_t)snprintf(text + length, size - length, " %ld at %.4f %.4f %.4f", index & 0xFFFF, object->position.x,
				object->position.y, object->position.z);
	}
}

/* (ours, debug) HALO_H2_ENGINE_MARKER_LOG=<tick>,...: the ticks whose
markers the log lists; a frame drawn after one of those ticks lists them
with their places on the screen */
static long main_halo2_marker_log_current_tick = NONE;

static boolean main_halo2_marker_log_wants(
	long tick)
{
	char const *list = getenv("HALO_H2_ENGINE_MARKER_LOG");

	while (list && *list)
	{
		char *end;
		long value = strtol(list, &end, 10);

		if (end == list)
			break;
		if (value == tick)
			return TRUE;
		list = *end == ',' ? end + 1 : NULL;
	}
	return FALSE;
}

boolean main_halo2_debug_marker_log_active(
	void)
{
	return main_halo2_marker_log_current_tick != NONE;
}

static boolean main_halo2_marker_log_frame = FALSE;

boolean main_halo2_debug_marker_log_frame(
	void)
{
	return main_halo2_marker_log_frame;
}

static void main_halo2_marker_log_tick(
	long tick)
{
	if (!main_halo2_marker_log_wants(tick))
		return;
	main_halo2_log("halo2 hud markers: tick %ld", tick);
	main_halo2_marker_log_current_tick = tick;
	hud_markers_halo2_begin_frame(TRUE);
	game_engine_halo2_render_hud_for_player(hud_markers_halo2_local_user());
	game_engine_halo2_render_world_for_player();
	main_halo2_log("halo2 hud markers: tick %ld, %ld markers", tick, hud_markers_halo2_frame_count());
	main_halo2_marker_log_current_tick = NONE;
	/* and the score bars the HUD draws with them */
	if (game_engine_halo2_local_user_player(hud_markers_halo2_local_user()) != NONE)
		game_engine_halo2_describe_score_display(game_engine_halo2_local_user_player(hud_markers_halo2_local_user()), main_halo2_log);
}

/* (ours, debug) frames drawn while the game ticks:
HALO_H2_ENGINE_FRAME_TICKS=<tick>[:<name>],... draws a frame after each of
the game's ticks from HALO_H2_ENGINE_FRAME_TICKS_FROM (default 50 before the
first listed tick, so the device's shader compiles are done by the first
shot) to the last listed one, through render_halo2_frame as the windowed
game does, and saves the frame after each listed tick as <name> (default
native-tick<tick>) in debug.screenshot_directory. The camera is
HALO_H2_ENGINE_CAMERA's (else the default); HALO_H2_ENGINE_CAMERA_LOOK_AT=
<player index> turns it each frame toward that player's unit (a lab aid, not
Kirk's: his director comes later). The frames only read the game: the
ticks, their traces and the state's hashes are the same without them
(HALO_H2_ENGINE_STATE_TRACE checks it) */
#define MAIN_HALO2_FRAME_TICKS_LIMIT 32
#define MAIN_HALO2_FRAME_TICKS_WARM_UP 50
#define MAIN_HALO2_FRAME_TICKS_STILL_FRAMES 4
struct main_halo2_frame_ticks
{
	boolean active;
	boolean begun;
	long count;
	long ticks[MAIN_HALO2_FRAME_TICKS_LIMIT];
	char names[MAIN_HALO2_FRAME_TICKS_LIMIT][64];
	long first_tick;
	long last_tick;
	long look_at_player;
	long look_at_object; /* object:<index> (its absolute index) */
	long frames;
	long first_person_user; /* NONE: the debug camera */
	struct rasterizer_halo2_camera camera;
	struct render_halo2_frame_statistics statistics;
};

static struct main_halo2_frame_ticks main_halo2_frame_ticks;

static void main_halo2_frame_ticks_open(
	void)
{
	struct main_halo2_frame_ticks *frames = &main_halo2_frame_ticks;
	char const *list = getenv("HALO_H2_ENGINE_FRAME_TICKS");
	char const *from = getenv("HALO_H2_ENGINE_FRAME_TICKS_FROM");
	char const *look_at = getenv("HALO_H2_ENGINE_CAMERA_LOOK_AT");
	char const *camera_file = getenv("HALO_H2_ENGINE_CAMERA");
	long index;

	memset(frames, 0, sizeof(*frames));
	frames->look_at_player = NONE;
	frames->look_at_object = NONE;
	frames->first_person_user = NONE;
	if (look_at && strncmp(look_at, "object:", 7) == 0)
		frames->look_at_object = strtol(look_at + 7, NULL, 0) & 0xFFFF;
	else if (look_at && *look_at)
		frames->look_at_player = strtol(look_at, NULL, 10);
	while (list && *list && frames->count < MAIN_HALO2_FRAME_TICKS_LIMIT)
	{
		char const *end = strchr(list, ',');
		size_t length = end ? (size_t)(end - list) : strlen(list);
		char const *colon = memchr(list, ':', length);
		long tick = strtol(list, NULL, 10);

		index = frames->count++;
		frames->ticks[index] = tick;
		if (colon && (size_t)(list + length - (colon + 1)) > 0)
		{
			size_t name_length = (size_t)(list + length - (colon + 1));

			if (name_length > sizeof(frames->names[0]) - 1)
				name_length = sizeof(frames->names[0]) - 1;
			memcpy(frames->names[index], colon + 1, name_length);
			frames->names[index][name_length] = 0;
		}
		else
		{
			snprintf(frames->names[index], sizeof(frames->names[index]), "native-tick%ld", tick);
		}
		if (index == 0 || tick < frames->first_tick)
			frames->first_tick = tick;
		if (index == 0 || tick > frames->last_tick)
			frames->last_tick = tick;
		list = end ? end + 1 : NULL;
	}
	if (frames->count == 0)
		return;
	frames->active = TRUE;
	/* (ours) HALO_H2_ENGINE_FIRST_PERSON=<local user>: the frames look
	through that user's unit (K camera_apply_player_look) and draw its
	first-person models, the users ticking from the start */
	{
		char const *first_person = getenv("HALO_H2_ENGINE_FIRST_PERSON");

		if (first_person && *first_person)
		{
			frames->first_person_user = strtol(first_person, NULL, 10);
			first_person_halo2_enable(TRUE);
			render_halo2_first_person_user_set(frames->first_person_user);
		}
	}
	frames->first_tick = from && *from ? strtol(from, NULL, 10) : frames->first_tick - MAIN_HALO2_FRAME_TICKS_WARM_UP;
	if (frames->first_tick < 0)
		frames->first_tick = 0;
	if (!camera_file || !*camera_file || !render_halo2_camera_load(camera_file, &frames->camera))
	{
		if (camera_file && *camera_file)
			main_halo2_log("halo2 engine: the camera file %s can't be read: the default camera", camera_file);
		render_halo2_camera_default(&frames->camera);
	}
	main_halo2_log("halo2 engine: frame ticks: %ld shots, a frame after each tick from %ld to %ld", frames->count,
		frames->first_tick, frames->last_tick);
}

/* (ours) the camera turned toward an object, a little above its origin
(a unit's chest) */
static void main_halo2_frame_ticks_look_at_object(
	struct rasterizer_halo2_camera *camera,
	struct object_halo2 const *object)
{
	{
		real direction[3], length, side[3], up[3];

		direction[0] = object->position.x - camera->position[0];
		direction[1] = object->position.y - camera->position[1];
		direction[2] = object->position.z + 0.5f - camera->position[2];
		length = (real)sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
		if (length < 0.001f)
			return;
		direction[0] /= length;
		direction[1] /= length;
		direction[2] /= length;
		/* up: world up made square to the forward */
		side[0] = direction[1];
		side[1] = -direction[0];
		side[2] = 0.0f;
		up[0] = side[1] * direction[2] - side[2] * direction[1];
		up[1] = side[2] * direction[0] - side[0] * direction[2];
		up[2] = side[0] * direction[1] - side[1] * direction[0];
		length = (real)sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
		if (length < 0.001f)
			return;
		memcpy(camera->forward, direction, sizeof(direction));
		camera->up[0] = up[0] / length;
		camera->up[1] = up[1] / length;
		camera->up[2] = up[2] / length;
	}
}

/* (ours) the camera turned toward the player's unit, or an object by its
absolute index */
static void main_halo2_frame_ticks_look_at(
	struct rasterizer_halo2_camera *camera,
	long player_number,
	long object_number)
{
	long index;

	if (object_number != NONE)
	{
		struct data_halo2_iterator iterator;
		struct object_halo2_header *entry;

		if (!objects_halo2_globals.headers)
			return;
		data_halo2_iterator_new(&iterator, objects_halo2_globals.headers);
		while ((entry = data_halo2_iterator_next(&iterator)) != NULL)
		{
			if ((iterator.datum_index & 0xFFFF) == object_number && entry->object)
			{
				main_halo2_frame_ticks_look_at_object(camera, xbox_pointer(entry->object));
				return;
			}
		}
		return;
	}
	for (index = players_halo2_next_index(NONE); index != NONE; index = players_halo2_next_index(index))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		struct object_halo2 const *object;

		if ((index & 0xFFFF) != player_number || !player || player->unit_index == NONE ||
			!(object = object_halo2_get(player->unit_index)))
		{
			continue;
		}
		main_halo2_frame_ticks_look_at_object(camera, object);
		return;
	}
}

/* after the game's tick: that tick's frame, if it has one */
static void main_halo2_frame_ticks_after_tick(
	long tick)
{
	extern char halo_screenshot_name[64];
	struct main_halo2_frame_ticks *frames = &main_halo2_frame_ticks;
	long index;

	if (!frames->active || tick < frames->first_tick || tick > frames->last_tick)
		return;
	if (!frames->begun)
	{
		if (!render_halo2_map_begin())
		{
			main_halo2_log("halo2 engine: nothing to draw with (render_halo2_map_begin: the device, or %ld bytes of the "
				"map's memory left for the geometry cache)", physical_memory_halo2_available());
			frames->active = FALSE;
			return;
		}
		frames->begun = TRUE;
	}
	for (index = 0; index < frames->count; index++)
	{
		if (frames->ticks[index] == tick)
		{
			snprintf(halo_screenshot_name, 64, "%s", frames->names[index]);
			break;
		}
	}
	if (frames->look_at_player != NONE || frames->look_at_object != NONE)
		main_halo2_frame_ticks_look_at(&frames->camera, frames->look_at_player, frames->look_at_object);
	if (frames->first_person_user != NONE)
	{
		real field_of_view;

		if (first_person_halo2_view(frames->first_person_user, frames->camera.position, frames->camera.forward,
			frames->camera.up, &field_of_view))
		{
			frames->camera.horizontal_field_of_view = field_of_view;
		}
	}
	render_halo2_frame(&frames->camera, &frames->statistics);
	frames->frames++;
	if (index < frames->count)
	{
		main_halo2_log("halo2 engine: frame tick %ld (%s): camera at %.3f %.3f %.3f looking %.3f %.3f %.3f, %ld of %ld parts, "
			"%ld of %ld objects drawn, %ld first-person models (%ld parts)", tick, frames->names[index],
			frames->camera.position[0], frames->camera.position[1],
			frames->camera.position[2], frames->camera.forward[0], frames->camera.forward[1], frames->camera.forward[2],
			frames->statistics.parts_drawn, frames->statistics.parts, frames->statistics.objects_drawn,
			frames->statistics.objects, frames->statistics.first_person_models, frames->statistics.first_person_parts);
	}
}

static void main_halo2_frame_ticks_close(
	void)
{
	struct main_halo2_frame_ticks *frames = &main_halo2_frame_ticks;

	if (frames->begun)
	{
		long still;

		main_halo2_log("halo2 engine: frame ticks: drew %ld frames", frames->frames);
		/* the device reads a shot back over the frames after it: a few more
		(the game's time stands still in them) so the last one is saved */
		for (still = 0; still < MAIN_HALO2_FRAME_TICKS_STILL_FRAMES; still++)
			render_halo2_frame(&frames->camera, &frames->statistics);
		render_halo2_map_end();
	}
	if (frames->first_person_user != NONE)
	{
		first_person_halo2_enable(FALSE);
		render_halo2_first_person_user_set(NONE);
	}
	memset(frames, 0, sizeof(*frames));
}

/* (ours, debug) HALO_H2_ENGINE_STATE_TRACE=<host file>: a line a tick, the
state hash the network's tests use and an FNV-1a of the game state's
every allocated byte, to show that a change leaves the game alone. A
drawn frame changes the second as Kirk's frame does on the Xbox: K
render_map_begin's bloom fades, K object_nodes_complete_for_rendering's
deferred nodes, and the cosmetic effects it feeds (the particle locations'
last_visible_frame, so the local seed, the effect and particle arrays and
a weapon's effect index); the machines' shared simulation, the first
hash, never */
FILE *platform_host_fopen(char const *path, char const *mode); /* port: a host path, not the Xbox's */
static FILE *main_halo2_state_trace;

static void main_halo2_state_trace_tick(
	long tick)
{
	unsigned char const *bytes;
	unsigned long hash = 2166136261UL;
	long count, i;

	if (!main_halo2_state_trace)
		return;
	bytes = (unsigned char const *)game_state_halo2_base();
	count = bytes ? game_state_halo2_cpu_used() : 0;
	for (i = 0; i < count; i++)
		hash = ((hash ^ bytes[i]) * 16777619UL) & 0xFFFFFFFFUL;
	fprintf(main_halo2_state_trace, "tick %ld game time %ld state %08lx game state %08lx (%ld bytes)\n", tick,
		main_halo2_time->game_time, main_halo2_state_hash(), hash, count);
}

/* a map's file by its name: the Xbox set's, in the data folder's
maps_halo2_xbox, as the map folders are laid out; or an Xbox path, d:\\... */
static void main_halo2_map_file_of(
	char const *map_name,
	char *map_file,
	size_t size)
{
	if (strchr(map_name, '\\'))
		snprintf(map_file, size, "%s", map_name);
	else
		snprintf(map_file, size, "d:\\%s\\%s.map", MAIN_HALO2_XBOX_MAPS_FOLDER, map_name);
}

/* the mode from the map's type, K e_map_type, as the Xbox's menus pick it:
a multiplayer map plays multiplayer, a menu map the menu */
static void main_halo2_options_mode_from_map(
	struct main_halo2_game_options *options,
	char const *map_file)
{
	FILE *file = fopen(map_file, "rb");
	short type = NONE;

	if (file)
	{
		long version = 0;

		/* (an MCC map's header, version 13, has its type at +0x18: halo2_mcc_map.c) */
		if (fseek(file, offsetof(struct cache_file_halo2_header, version), SEEK_SET) ||
			fread(&version, sizeof(version), 1, file) != 1)
		{
			version = 0;
		}
		if (fseek(file, version == MAIN_HALO2_MCC_MAP_VERSION ? MAIN_HALO2_MCC_MAP_TYPE_OFFSET :
			(long)offsetof(struct cache_file_halo2_header, type), SEEK_SET) || fread(&type, sizeof(type), 1, file) != 1)
		{
			type = NONE;
		}
		fclose(file);
	}
	if (type == 1)
		options->game_mode = _main_halo2_game_mode_multiplayer;
	else if (type == 2)
		options->game_mode = _main_halo2_game_mode_main_menu;
}

/* (ours) the native engine headless, from the program's start */
boolean main_halo2_run_from_environment(
	int *result)
{
	char const *map_name = getenv("HALO_H2_ENGINE");
	char map_file[MAIN_HALO2_MAP_PATH_SIZE];
	char const *ticks_text = getenv("HALO_H2_ENGINE_TICKS");
	long ticks = ticks_text && *ticks_text ? strtol(ticks_text, NULL, 10) : MAIN_HALO2_DEFAULT_TICKS;
	struct main_halo2_game_options options;
	struct cache_file_halo2_header const *header;
	long tick;
	/* (HALO_H2_ENGINE_SOUND=1: the sound system with our mixer, the ticks
	in real time as the main loop's frames are; HALO_H2_ENGINE_SOUND_WAV: the
	mixer recorded to files of that prefix, -final.wav the output) */
	char const *sound_text = getenv("HALO_H2_ENGINE_SOUND");
	char const *sound_wav = getenv("HALO_H2_ENGINE_SOUND_WAV");
	boolean sound = (sound_text && *sound_text && *sound_text != '0') || (sound_wav && *sound_wav);
	boolean recording = FALSE;
	boolean networked;
	char impulse_name[256];
	long impulse_tick, impulse_tag, loop_tick, loop_tag;

	if (!map_name || !*map_name)
		return FALSE;
	*result = 1;
	main_halo2_map_file_of(map_name, map_file, sizeof(map_file));
	main_halo2_log("halo2 engine: %s, %ld ticks", map_file, ticks);
	sound_halo2_set_hardware_available(sound);
	if (!main_halo2_title_enter() || !main_halo2_program_initialize())
	{
		main_halo2_log("halo2 engine: FAILED: %s", main_halo2_error());
		main_halo2_title_leave();
		return TRUE;
	}
	main_halo2_log("halo2 engine: game state at %08x, the game's globals at %08x, checksum %08lx, %ld bytes taken, %ld of video",
		xbox_address(game_state_halo2_base()), xbox_address(main_halo2_game), (unsigned long)game_state_halo2_checksum(),
		game_state_halo2_cpu_used(), game_state_halo2_gpu_used());
	main_halo2_game_options_set_defaults(&options, MAIN_HALO2_DEFAULT_REFRESH_RATE);
	strncpy(options.map_path, map_file, sizeof(options.map_path) - 1);
	main_halo2_options_mode_from_map(&options, map_file);
	/* (HALO_H2_NET=host or join:<address>: Halo 2's System Link session
	beside the game, the ticks in real time; network_halo2.h. The game's
	machines and players come from the session, before the map loads) */
	networked = network_halo2_start_from_environment() != 0;
	if (networked)
	{
		/* (ours, a lab aid: the headless leader's variant, main_halo2_lab_variant) */
		{
			struct game_variant_halo2 lab_variant;

			main_halo2_lab_variant(&lab_variant);
			network_halo2_set_lab_variant(&lab_variant);
		}
		static struct network_halo2_game_roster roster;
		static struct session_player_halo2 records[PLAYERS_HALO2_LIMIT];
		long slot;

		char const *lobby_map = getenv("HALO_H2_NET_LOBBY");
		char const *net_mode = getenv("HALO_H2_NET");

		/* (HALO_H2_NET=menu: the way to the lobby through the menus, on the main menu's map unless another is named) */
		if ((!lobby_map || !*lobby_map) && net_mode && !strcmp(net_mode, "menu"))
			lobby_map = "mainmenu";

		if (lobby_map && *lobby_map ? !main_halo2_wait_in_lobby(lobby_map, &roster) : !network_halo2_wait_for_game(&roster))
		{
			network_halo2_stop();
			main_halo2_title_leave();
			return TRUE;
		}
		memset(records, 0, sizeof(records));
		for (slot = 0; slot < PLAYERS_HALO2_LIMIT; slot++)
		{
			struct network_halo2_game_player const *entry = &roster.players[slot];

			if (!entry->active)
				continue;
			/* K session_player_table_build_entry (@retail 0x6e910): the record from the session's player */
			records[slot].active = TRUE;
			records[slot].machine_user_index = entry->machine_user_index;
			records[slot].controller = entry->controller;
			memcpy(records[slot].machine, entry->machine.bytes, sizeof(records[slot].machine));
			memcpy(records[slot].id, &entry->id, sizeof(records[slot].id));
			memcpy(records[slot].name, &entry->properties, sizeof(entry->properties));
		}
		players_halo2_options_set_players(&options, roster.machine_mask, (unsigned char const (*)[6])roster.machines,
			roster.local_machine.bytes, records);
		/* K network_session_start_game: the session's seed in the game's options */
		options.initial_random_state = (long)roster.initial_random_state;
		/* K network_session_start_game (@retail 0x6ec80): the session's game id, low half first */
		options.game_id[0] = (long)roster.game_id_low;
		options.game_id[1] = (long)roster.game_id_high;
		/* K network_session_start_game: the session's map and rules (K game_options' scenario path and
		variant). (Ours: the map's file by its scenario path, the Xbox set's or MCC's; a session without a
		map, the lab's leader, plays the map HALO_H2_ENGINE names) */
		if (roster.map_id != NONE && roster.scenario_path[0])
		{
			if (levels_halo2_map_file(roster.scenario_path, map_file, sizeof(map_file)))
			{
				memset(options.map_path, 0, sizeof(options.map_path));
				strncpy(options.map_path, map_file, sizeof(options.map_path) - 1);
				options.game_mode = _main_halo2_game_mode_multiplayer;
				main_halo2_log("halo2 engine: the session's map %ld, %s: %s", (long)roster.map_id, roster.scenario_path, map_file);
			}
			else
				main_halo2_log("halo2 engine: the session's map %ld (%s) isn't here; playing %s", (long)roster.map_id,
					roster.scenario_path, map_file);
		}
		/* K game_options' multiplayer_rules: the session's variant */
		memcpy(options.multiplayer_rules, &roster.multiplayer_rules, sizeof(options.multiplayer_rules));
		if (roster.multiplayer_rules.engine_type != GAME_ENGINE_HALO2_TYPE_INACTIVE)
		{
			main_halo2_session_engine_type = roster.multiplayer_rules.engine_type;
			main_halo2_session_variant_teams = (roster.multiplayer_rules.rule_flags & GAME_VARIANT_HALO2_TEAMS_FLAG) != 0;
			main_halo2_log("halo2 engine: the session's game type %ld, teams %s", (long)main_halo2_session_engine_type,
				main_halo2_session_variant_teams ? "on" : "off");
		}
		main_halo2_log("halo2 net: the game's seed %08lx", (unsigned long)(uint32_t)roster.initial_random_state);
		main_halo2_log("halo2 net: the game's id %08lx%08lx", (unsigned long)(uint32_t)roster.game_id_high,
			(unsigned long)(uint32_t)roster.game_id_low);
		players_halo2_input_open(getenv("HALO_H2_ENGINE_INPUT"));
	}
	else
	/* (the lobby's one local player, K game_add_players_from_options's
	record; HALO_H2_ENGINE_INPUT names its scripted controls). In a
	multiplayer game its team is its roster index, 0, as the host gives a
	player without the variant's teams (K network_session_interface_update_
	player_properties @retail 0x65cb0, session_player_table_build_entry
	@retail 0x6e910); the campaign's team comes with the campaign */
	{
		/* K player_profile_initialize (player_profile_storage.cpp @retail
		0x1a07b0): a new profile's colors, the outer one (10) first and
		last, the inner one (0) between */
		static signed char const colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT] = { 10, 0, 0, 10 };

		players_halo2_options_add_local_player(&options, options.game_mode == _main_halo2_game_mode_multiplayer ? 0 : NONE,
			colors);
		/* (ours, a lab aid: the variant without a session, main_halo2_lab_variant) */
		if (options.game_mode == _main_halo2_game_mode_multiplayer)
			main_halo2_lab_variant((struct game_variant_halo2 *)options.multiplayer_rules);
		players_halo2_input_open(getenv("HALO_H2_ENGINE_INPUT"));
	}
	if (!main_halo2_map_load(&options, map_file))
	{
		main_halo2_log("halo2 engine: FAILED: %s", main_halo2_error());
		main_halo2_title_leave();
		return TRUE;
	}
	header = cache_files_halo2_header();
	main_halo2_log("halo2 engine: %s loaded (%s), mode %ld, %ld tags, section %d of %ld, tags at %08x", header->name,
		header->scenario_name, main_halo2_game->options.game_mode, cache_files_halo2_tag_count(), (int)main_halo2_game->active_bsp_index,
		cache_files_halo2_structure_count(), (unsigned int)CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS);
	main_halo2_log_objects();
	/* (HALO_H2_ENGINE_EFFECT_CHECK=1: every effect, particle, motion and
	weather tag read with the definitions, effects_halo2.c) */
	if (getenv("HALO_H2_ENGINE_EFFECT_CHECK"))
		effects_halo2_check_tags();
	/* (HALO_H2_ENGINE_SOUND_CHECK=1 on an MCC map: every sound decoded and
	measured against its tag, sound_mcc_halo2.c) */
	if (getenv("HALO_H2_ENGINE_SOUND_CHECK") && sound_mcc_halo2_active())
	{
		struct sound_mcc_halo2_check check;

		sound_mcc_halo2_set_map(options.map_path);
		sound_mcc_halo2_check(&check);
		main_halo2_log("halo2 engine: mcc sounds %ld (%ld unread, %ld no codec; opus %ld, adpcm %ld, wma %ld), permutations %ld, "
			"decoded %ld, failed %ld, exact %ld, frames %llu, rms %.4f", check.sounds, check.unread, check.unplayable,
			check.kinds[1], check.kinds[2], check.kinds[3], check.permutations, check.permutations - check.failed, check.failed,
			check.exact, check.frames, check.samples ? sqrt(check.sum_of_squares / (double)check.samples) : 0.0);
		main_halo2_log("halo2 engine: mcc sounds failed: opus %ld, adpcm %ld, wma %ld; unread %ld, not started %ld, ok-but-empty %ld, "
			"read failed %ld, bad stream %ld, unsupported %ld, bad arguments %ld", check.kinds_failed[1], check.kinds_failed[2],
			check.kinds_failed[3], check.statuses[0], check.statuses[1], check.statuses[2], check.statuses[3], check.statuses[4],
			check.statuses[5], check.statuses[6]);
	}
	/* (HALO_H2_ENGINE_SOUND_CHECK=1 on an Xbox map: every WMA permutation
	decoded and its length held against its ASF header's and its tag's,
	sound_wma_halo2.c) */
	if (getenv("HALO_H2_ENGINE_SOUND_CHECK") && !sound_mcc_halo2_active())
	{
		struct sound_wma_halo2_check check;

		sound_wma_halo2_check(&check);
		main_halo2_log("halo2 engine: wma sounds %ld (%ld of another format), permutations %ld (%ld unread, %ld at another rate), "
			"decoded %ld, failed %ld, header exact %ld, durations by bytes %ld, tag durations %.0f ms of %.0f ms decoded, "
			"frames %llu, rms %.4f",
			check.sounds, check.other_format, check.permutations, check.unread, check.other_rate, check.decoded, check.failed,
			check.header_exact, check.duration_from_bytes, check.duration_milliseconds, check.decoded_milliseconds, check.frames,
			check.samples ? sqrt(check.sum_of_squares / (double)check.samples) / 32768.0 : 0.0);
	}
	if (sound && sound_wav && *sound_wav)
		recording = audio_capture_start(sound_wav) != 0;
	main_halo2_log_physics("start");
	if (main_halo2_game->options.game_mode == _main_halo2_game_mode_multiplayer)
		game_engine_halo2_describe("start", main_halo2_log);
	/* (HALO_H2_ENGINE_AI_PLACE=name[:team],...: squads placed at the start;
	HALO_H2_ENGINE_AI_TRACE=<file>: the encounter's trace, a line per awake
	actor per tick; ai_halo2.h) */
	if (getenv("HALO_H2_ENGINE_AI_TRACE"))
		main_halo2_log("halo2 ai: trace to %s%s", getenv("HALO_H2_ENGINE_AI_TRACE"),
			ai_actors_halo2_trace_open(getenv("HALO_H2_ENGINE_AI_TRACE")) ? "" : " (can't write it)");
	else
		ai_actors_halo2_trace_open(NULL);
	/* (HALO_H2_ENGINE_ANIMATION_TRACE=<file>: every biped's base animation
	each tick; unit_animation_halo2.h) */
	unit_animation_halo2_trace_open();
	if (getenv("HALO_H2_ENGINE_ANIMATION_TRACE"))
		main_halo2_log("halo2 animation: trace to %s", getenv("HALO_H2_ENGINE_ANIMATION_TRACE"));
	/* (HALO_H2_ENGINE_FUNCTION_TRACE=<file>: the units' and weapons' object
	functions each tick; object_functions_halo2.h) */
	object_functions_halo2_trace_open();
	if (getenv("HALO_H2_ENGINE_FUNCTION_TRACE"))
		main_halo2_log("halo2 functions: trace to %s", getenv("HALO_H2_ENGINE_FUNCTION_TRACE"));
	/* (HALO_H2_ENGINE_DEVICE_TRACE=<file>: the devices' changes each tick;
	devices_halo2.h) */
	devices_halo2_trace_open();
	if (getenv("HALO_H2_ENGINE_DEVICE_TRACE"))
		main_halo2_log("halo2 devices: trace to %s", getenv("HALO_H2_ENGINE_DEVICE_TRACE"));
	if (getenv("HALO_H2_ENGINE_AI_SQUADS"))
		ai_squads_halo2_describe(main_halo2_log);
	if (getenv("HALO_H2_ENGINE_AI_PLACE"))
		main_halo2_log("halo2 ai: placed %ld squads from HALO_H2_ENGINE_AI_PLACE",
			ai_squads_halo2_place_from_text(getenv("HALO_H2_ENGINE_AI_PLACE")));
	if (getenv("HALO_H2_ENGINE_WAKE") && atoi(getenv("HALO_H2_ENGINE_WAKE")))
	{
		main_halo2_game_clusters_update();
		physlib_halo2_wake_all(getenv("HALO_H2_ENGINE_LIFT") ? (float)atof(getenv("HALO_H2_ENGINE_LIFT")) : 0.0f);
	}
	if (getenv("HALO_H2_ENGINE_VISIBILITY_CAMERAS"))
		main_halo2_visibility_cameras(getenv("HALO_H2_ENGINE_VISIBILITY_CAMERAS"));
	{
		char const *state_trace = getenv("HALO_H2_ENGINE_STATE_TRACE");

		main_halo2_state_trace = state_trace && *state_trace ? platform_host_fopen(state_trace, "w") : NULL;
	}
	main_halo2_frame_ticks_open();
	{
		char const *frames_text = getenv("HALO_H2_ENGINE_FRAMES");
		/* (HALO_H2_ENGINE_TICKS_FIRST: that many of the ticks run before the
		frames, so the players have spawned for the HUD) */
		char const *first_text = getenv("HALO_H2_ENGINE_TICKS_FIRST");
		long first_ticks = first_text && *first_text ? strtol(first_text, NULL, 10) : 0;

		if (frames_text && *frames_text && strtol(frames_text, NULL, 10) > 0)
		{
			for (; first_ticks > 0 && ticks > 0; first_ticks--, ticks--)
			{
				main_halo2_game_tick();
				effects_halo2_advance_frame(main_halo2_time->seconds_per_tick);
			}
			main_halo2_render_frames(strtol(frames_text, NULL, 10));
		}
	}
	/* (HALO_H2_ENGINE_SOUND_IMPULSE=<tag name>@<tick>: that sound played
	once, with no object, as a script's sound_impulse_start calls it) */
	{
		char const *impulse_text = getenv("HALO_H2_ENGINE_SOUND_IMPULSE");
		char const *at = impulse_text ? strrchr(impulse_text, '@') : NULL;

		impulse_tick = at ? strtol(at + 1, NULL, 10) : NONE;
		impulse_tag = NONE;
		if (at && at > impulse_text && (size_t)(at - impulse_text) < sizeof(impulse_name))
		{
			memcpy(impulse_name, impulse_text, (size_t)(at - impulse_text));
			impulse_name[at - impulse_text] = 0;
			impulse_tag = cache_files_halo2_tag_loaded(0x736E6421UL /* snd! */, impulse_name);
			main_halo2_log("halo2 engine: sound: impulse %s at tick %ld (%s)", impulse_name, impulse_tick,
				impulse_tag != NONE ? "found" : "no such sound");
		}
	}
	/* (HALO_H2_ENGINE_SOUND_LOOP=<tag name>@<tick>: that looping sound
	begun, with no object, as a script's looping_sound_start begins it) */
	{
		char const *loop_text = getenv("HALO_H2_ENGINE_SOUND_LOOP");
		char const *at = loop_text ? strrchr(loop_text, '@') : NULL;

		loop_tick = at ? strtol(at + 1, NULL, 10) : NONE;
		loop_tag = NONE;
		if (at && at > loop_text && (size_t)(at - loop_text) < sizeof(impulse_name))
		{
			memcpy(impulse_name, loop_text, (size_t)(at - loop_text));
			impulse_name[at - loop_text] = 0;
			loop_tag = cache_files_halo2_tag_loaded(0x6C736E64UL /* lsnd */, impulse_name);
			main_halo2_log("halo2 engine: sound: loop %s at tick %ld (%s)", impulse_name, loop_tick,
				loop_tag != NONE ? "found" : "no such looping sound");
		}
	}
	for (tick = 0; tick < ticks; tick++)
	{
		unsigned long frame_start = system_milliseconds();

		/* K main_loop_frame.cpp: the network's update before the game's tick
		(network_update_services); in a synchronous game the host's tick
		first (a client runs it when it comes) */
		if (networked)
		{
			static struct simulation_halo2_block block;
			struct player_action_halo2 actions[PLAYERS_HALO2_LIMIT];
			struct player_action_halo2 local_actions[PLAYERS_HALO2_LOCAL_LIMIT];
			unsigned long player_mask = 0, user_mask = 0;
			int begun;

			network_halo2_update();
			/* the players' actions: the host's for every player (its own and the last each machine sent), a
			client's for its own users, to send; both run the host's. A client the session makes the host
			gathers them again, as the host */
			players_halo2_input_update();
		gather_actions:
			player_mask = 0;
			user_mask = 0;
			if (network_halo2_synchronous_client())
				user_mask = players_halo2_local_user_actions(local_actions);
			else
			{
				long index;

				player_mask = players_halo2_collect_actions(actions, main_halo2_remote_action);
				/* K simulation_controller_set_action: the host's own players' actions as precise as the sent ones */
				for (index = players_halo2_next_index(NONE); index != NONE; index = players_halo2_next_index(index))
					if (player_halo2_get(index)->user_index != NONE && ((player_mask >> (index & 0xFFFF)) & 1))
						simulation_halo2_player_action_quantize((struct simulation_halo2_player_action *)&actions[index & 0xFFFF]);
			}
			begun = network_halo2_begin_tick((int32_t)tick, (int32_t)main_halo2_time->game_time, main_halo2_random_seed(),
				(uint32_t)player_mask, (struct simulation_halo2_player_action const *)actions, (uint32_t)user_mask,
				(struct simulation_halo2_player_action const *)local_actions, &block);
			if (begun == NETWORK_HALO2_TICK_AS_HOST)
				goto gather_actions;
			if (!begun)
				break;
			if (block.has_machine_changes)
				players_halo2_set_ready_machines(block.machine_list.mask, (unsigned char const (*)[6])block.machine_list.machines);
			players_halo2_use_actions(block.player_mask, (struct player_action_halo2 const *)block.actions);
		}
		if (tick == impulse_tick && impulse_tag != NONE)
			sound_halo2_impulse_play(impulse_tag, NONE, 1.0f, 0.0f, 0.0f, NONE);
		if (tick == loop_tick && loop_tag != NONE)
			looping_sounds_halo2_start_by_tag(loop_tag, NONE, 1.0f);
		if (tick == 1 && getenv("HALO_H2_ENGINE_TARGET"))
			weapons_halo2_place_test_target((real)atof(getenv("HALO_H2_ENGINE_TARGET")));
		/* (ours, for the tests) HALO_H2_ENGINE_BLAST "tick x y z damage tag":
		a blast there for no one (K damage_apply_in_radius) */
		if (getenv("HALO_H2_ENGINE_BLAST"))
		{
			long blast_tick = 0;
			float x = 0.0f, y = 0.0f, z = 0.0f;
			char name[256];

			if (sscanf(getenv("HALO_H2_ENGINE_BLAST"), "%ld %f %f %f %255[^\n]", &blast_tick, &x, &y, &z, name) == 5 &&
				tick == blast_tick)
			{
				long damage_index = cache_files_halo2_tag_loaded(DAMAGE_EFFECT_HALO2_GROUP_TAG, name);
				struct damage_halo2_event blast;

				if (damage_index != NONE)
				{
					damage_halo2_event_initialize(&blast, damage_index);
					blast.position.x = x;
					blast.position.y = y;
					blast.position.z = z;
					blast.origin = blast.position;
					main_halo2_log("halo2 engine: blast at %.4f %.4f %.4f: preferred %lx", x, y, z,
						damage_halo2_apply_in_radius(&blast, NONE));
				}
				else
				{
					main_halo2_log("halo2 engine: blast: no damage tag %s", name);
				}
			}
		}
		vehicle_halo2_seat_test_update(main_halo2_log);
		main_halo2_game_tick();
		if (main_halo2_game->options.game_mode == _main_halo2_game_mode_multiplayer)
			game_engine_halo2_log_score_changes(tick, main_halo2_log);
		/* K game_loop_frame_update follows a frame's ticks: run headless, a
		frame of one tick's seconds (the effects' particle systems) */
		effects_halo2_advance_frame(main_halo2_time->seconds_per_tick);
		main_halo2_state_trace_tick(tick);
		/* (HALO_H2_ENGINE_FRAME_TICKS: the frame after the tick, as the
		windowed game draws one after its ticks) */
		main_halo2_marker_log_frame = main_halo2_marker_log_wants(tick);
		main_halo2_frame_ticks_after_tick(tick);
		main_halo2_marker_log_frame = FALSE;
		/* (ours, a lab aid) HALO_H2_ENGINE_MARKER_LOG=<tick>,...: at those
		ticks the game type's markers for the local user, as the HUD would be
		handed them (headless: not drawn) and its rings */
		main_halo2_marker_log_tick(tick);
		/* (ours, a lab aid) HALO_H2_ENGINE_POSITIONS: the line without a network too */
		if (networked || getenv("HALO_H2_ENGINE_POSITIONS"))
		{
			char positions[512];

			main_halo2_player_positions(positions, sizeof(positions));
			main_halo2_log("halo2 net: tick %ld, game time %ld, state %08lx, players%s", tick, main_halo2_time->game_time,
				main_halo2_state_hash(), positions);
		}
		if (networked && !sound && !network_halo2_synchronous_client())
		{
			long milliseconds = 1000 / (main_halo2_time->ticks_per_second > 0 ? main_halo2_time->ticks_per_second : 30);
			long elapsed = (long)(system_milliseconds() - frame_start);

			if (elapsed < milliseconds)
				Sleep((unsigned long)(milliseconds - elapsed));
		}
		if (sound)
		{
			/* K main_loop_frame.cpp: the sound's update after the frame's
			render, one a frame (ours: a frame a tick, at the tick rate) */
			long milliseconds = 1000 / (main_halo2_time->ticks_per_second > 0 ? main_halo2_time->ticks_per_second : 30);
			long elapsed;

			sound_halo2_system_update();
			if (recording)
				audio_capture_update();
			elapsed = (long)(system_milliseconds() - frame_start);
			if (elapsed < milliseconds)
				Sleep((unsigned long)(milliseconds - elapsed));
		}
		/* K main_game_frame: the game's end once the finish countdown is done
		(K game_finish_countdown_done; ours: the run ends there) */
		if (game_engine_halo2_finish_countdown_done())
		{
			main_halo2_log("halo2 game engine: the game is over at tick %ld, game time %ld", tick, main_halo2_time->game_time);
			ticks = tick + 1;
			break;
		}
	}
	if (sound)
		main_halo2_log("halo2 engine: sound: %ld voices, %ld packets played, %ld chunks back, cache %ld entries, %ld pages, %ld reads, %ld misses",
			sound_halo2_voices_playing(), sound_halo2_packets_submitted(), sound_halo2_chunks_finished(), sound_cache_halo2_entry_count(),
			sound_cache_halo2_used_pages(), sound_cache_halo2_reads(), sound_cache_halo2_misses());
	if (sound)
	{
		struct sound_halo2_statistics const *statistics = sound_halo2_statistics();

		main_halo2_log("halo2 engine: sound: %ld starts, %ld failed (%ld skipped, %ld rate limited, %ld not made, %ld unheard, %ld unavailable), "
			"peak %ld voices, %ld bound, impulses %ld played %ld failed, cooldown steps %ld",
			statistics->starts, statistics->start_failures[0] + statistics->start_failures[1] + statistics->start_failures[2] +
			statistics->start_failures[3] + statistics->start_failures[4] + statistics->start_failures[5],
			statistics->start_failures[1], statistics->start_failures[2], statistics->start_failures[3], statistics->start_failures[4],
			statistics->start_failures[5], statistics->peak_voices, statistics->voices_bound, statistics->impulses_played, statistics->impulses_failed,
			statistics->cooldown_steps);
		main_halo2_log("halo2 engine: sound: listener cluster %d at %.2f %.2f %.2f, %ld loops (%ld started, %ld details), "
			"ambience %ld loops, primary %ld, %ld switches, gain %.3f",
			(int)statistics->listener_cluster, statistics->listener_position.x, statistics->listener_position.y,
			statistics->listener_position.z, statistics->looping_sounds, statistics->loops_started, statistics->details_started,
			statistics->ambience_loops, statistics->ambience_primary, statistics->ambience_switches, statistics->ambience_gain);
	}
	if (recording)
	{
		main_halo2_log("halo2 engine: sound: recorded %lu frames at %lu", audio_capture_frames(), audio_capture_rate());
		audio_capture_stop();
	}
	main_halo2_frame_ticks_close();
	if (main_halo2_state_trace)
	{
		fclose(main_halo2_state_trace);
		main_halo2_state_trace = NULL;
	}
	if (networked)
		network_halo2_stop();
	main_halo2_log_physics("end");
	if (main_halo2_game->options.game_mode == _main_halo2_game_mode_multiplayer)
		main_halo2_log_items("end");
	players_halo2_describe("end", main_halo2_log);
	weapons_halo2_describe("end", main_halo2_log);
	vehicles_halo2_describe("end", main_halo2_log);
	object_variants_halo2_describe("end", main_halo2_log);
	vehicle_halo2_describe_riders("end", main_halo2_log);
	if (main_halo2_game->options.game_mode == _main_halo2_game_mode_multiplayer)
	{
		struct game_engine_events_halo2_statistics const *events = game_engine_events_halo2_statistics();
		struct game_event_sounds_halo2_statistics const *sounds = game_event_sounds_halo2_statistics();

		main_halo2_log("halo2 game events: %ld sent, %ld presented (%ld messages, %ld timed texts, %ld sounds asked); "
			"announcer %ld asked, %ld queued, %ld played now, %ld from the queue, %ld failed, %ld held back", events->sent,
			events->presented, events->messages, events->timed_texts, events->sounds_requested, sounds->requested,
			sounds->queued, sounds->played_now, sounds->played_queued, sounds->failed, sounds->suppressed);
		hud_messages_halo2_log(0, "end");
	}
	{
		struct effects_halo2_statistics const *effects = effects_halo2_statistics();

		main_halo2_log("halo2 effects: %ld made (%ld failed, %ld released, %ld live), %ld events, %ld parts (%ld sounds, %ld "
			"waiting), %ld particle systems (%ld ended, %ld live), %ld emission steps", effects->effects_created,
			effects->effects_failed, effects->effects_released, effects->effects_live, effects->events_started,
			effects->parts_started, effects->sounds_started, effects->parts_waiting, effects->particle_systems_created,
			effects->particle_systems_deleted, effects->particle_systems_live, effects->emission_steps);
		{
			struct particles_halo2_statistics const *particles = particles_halo2_statistics();

			main_halo2_log("halo2 particles: %ld born (%ld failed), %ld died, %ld live, %ld emitters, %ld locations, %ld child "
				"systems, %ld collisions, %ld impact effects, %ld death effects", particles->particles_born,
				particles->births_failed, particles->particles_died, particles->particles_live, particles->emitters_live,
				particles->locations_live, particles->child_systems_created, particles->collisions, particles->impact_effects,
				particles->death_effects);
		}
		{
			struct material_effects_halo2_statistics const *materials = material_effects_halo2_statistics();
			long impact_effects, impact_sounds;

			projectiles_halo2_impact_counts(&impact_effects, &impact_sounds);
			main_halo2_log("halo2 material effects: %ld selections, %ld effects, %ld sounds; shots' impacts: %ld effects, %ld "
				"sounds", materials->selections, materials->effects_started, materials->sounds_started, impact_effects,
				impact_sounds);
		}
	}
	weapons_halo2_describe_test_target("end", main_halo2_log);
	if (main_halo2_game->options.game_mode == _main_halo2_game_mode_multiplayer)
		game_engine_halo2_describe("end", main_halo2_log);
	game_engine_items_halo2_stop();
	players_halo2_input_close();
	main_halo2_log("halo2 engine: ran %ld ticks at %d a second, game time %ld", ticks,
		(int)main_halo2_time->ticks_per_second, main_halo2_time->game_time);
	hs_halo2_log_state(main_halo2_log);
	ai_halo2_log_state(main_halo2_log);
	{
		struct unit_halo2_grenade_statistics grenades;
		long bounces, timers, detonations, blasts;

		unit_halo2_grenade_counts(&grenades);
		projectiles_halo2_grenade_counts(&bounces, &timers, &detonations, &blasts);
		main_halo2_log("halo2 grenades: %ld requests, %ld started, %ld created, %ld thrown, refused %ld empty %ld animation; "
			"projectiles: %ld bounces, %ld fuses, %ld detonations (%ld effects), %ld blasts", grenades.requests, grenades.started,
			grenades.created, grenades.thrown, grenades.refused_empty, grenades.refused_animation, bounces, timers,
			detonations, projectiles_halo2_detonation_effect_count(), blasts);
		if (grenades.thrown > 0)
		{
			long detonation_time;
			real_point3d detonation;

			projectiles_halo2_last_detonation(&detonation_time, &detonation);
			main_halo2_log("halo2 grenades: last thrown (object %08lx) at game time %ld from %.3f %.3f %.3f at %.3f %.3f %.3f; last "
				"detonation at game time %ld at %.3f %.3f %.3f", (unsigned long)grenades.last_throw_object_index, grenades.last_throw_time, grenades.last_throw_position.x,
				grenades.last_throw_position.y, grenades.last_throw_position.z, grenades.last_throw_velocity.i,
				grenades.last_throw_velocity.j, grenades.last_throw_velocity.k, detonation_time, detonation.x, detonation.y,
				detonation.z);
		}
	}
	{
		long trace_lines;
		unsigned long trace_hash = ai_actors_halo2_trace_digest(&trace_lines);

		main_halo2_log("halo2 ai: trace %ld lines, hash %08lx", trace_lines, trace_hash);
	}
	ai_actors_halo2_trace_close();
	{
		long trace_lines;
		unsigned long trace_hash = unit_animation_halo2_trace_digest(&trace_lines);

		if (getenv("HALO_H2_ENGINE_ANIMATION_TRACE"))
			main_halo2_log("halo2 animation: trace %ld lines, hash %08lx", trace_lines, trace_hash);
	}
	unit_animation_halo2_trace_close();
	{
		long trace_lines;
		unsigned long trace_hash = object_functions_halo2_trace_digest(&trace_lines);

		if (getenv("HALO_H2_ENGINE_FUNCTION_TRACE"))
			main_halo2_log("halo2 functions: trace %ld lines, hash %08lx", trace_lines, trace_hash);
		main_halo2_log("halo2 functions: %ld function animations sampled", object_functions_halo2_function_animation_count());
	}
	object_functions_halo2_trace_close();
	{
		long trace_lines;
		unsigned long trace_hash = devices_halo2_trace_digest(&trace_lines);

		if (getenv("HALO_H2_ENGINE_DEVICE_TRACE"))
			main_halo2_log("halo2 devices: trace %ld lines, hash %08lx", trace_lines, trace_hash);
		devices_halo2_describe(main_halo2_log);
	}
	devices_halo2_trace_close();
	*result = main_halo2_time->game_time == ticks ? 0 : 1;
	main_halo2_title_leave();
	main_halo2_log("halo2 engine: done, Halo 1's memory taken again");
	return TRUE;
}

/* (ours) a local game on a map, for the native engine under the shell
(main_halo2_shell.c): the title switch, the program, the options as the
headless run builds them without a network (one local player, the lab's
variant on a multiplayer map: Slayer unless HALO_H2_ENGINE_GAME_TYPE says
another) and the map loaded and started */
boolean main_halo2_local_game_start(
	char const *map_name)
{
	char map_file[MAIN_HALO2_MAP_PATH_SIZE];
	struct main_halo2_game_options options;
	/* K player_profile_initialize (player_profile_storage.cpp @retail
	0x1a07b0): a new profile's colors, as the headless run gives them */
	static signed char const colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT] = { 10, 0, 0, 10 };

	main_halo2_map_file_of(map_name, map_file, sizeof(map_file));
	main_halo2_log("halo2 engine: %s under the shell", map_file);
	if (!main_halo2_title_enter() || !main_halo2_program_initialize())
		return FALSE;
	main_halo2_game_options_set_defaults(&options, MAIN_HALO2_DEFAULT_REFRESH_RATE);
	strncpy(options.map_path, map_file, sizeof(options.map_path) - 1);
	main_halo2_options_mode_from_map(&options, map_file);
	players_halo2_options_add_local_player(&options, options.game_mode == _main_halo2_game_mode_multiplayer ? 0 : NONE,
		colors);
	if (options.game_mode == _main_halo2_game_mode_multiplayer)
		main_halo2_lab_variant((struct game_variant_halo2 *)options.multiplayer_rules);
	players_halo2_input_open(getenv("HALO_H2_ENGINE_INPUT"));
	if (!main_halo2_map_load(&options, map_file))
		return FALSE;
	main_halo2_log_objects();
	if (main_halo2_game->options.game_mode == _main_halo2_game_mode_multiplayer)
		game_engine_halo2_describe("start", main_halo2_log);
	return TRUE;
}

#endif
