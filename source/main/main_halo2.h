/*
MAIN_HALO2.H

Halo 2's program and main loop (docs/halo2-engine.md): the title switch
(Halo 1's physical memory given back, Halo 2's reserved, and the reverse),
the program's start in the Xbox's order, the subsystem table, a map's load
and start, and the game's ticks.

The subsystem table has the Xbox's 68 slots in the Xbox's order. A slot
with no Halo 2 system here yet is empty; each system that comes over fills
its own slot (main_halo2.c lists them all by the Xbox's names).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/main/program_lifecycle.cpp,
K/src/main/game_subsystem_callbacks.cpp, game_startup.cpp, game_map_begin.cpp,
game_map_end.cpp, game_bsp_begin.cpp, game_bsp_end.cpp, game_loop.cpp,
game_time.cpp, game_options_defaults.cpp, K/src/maps/map_resource_startup.cpp,
main_map_transitions.cpp, main_map_resources.cpp, game_map_shutdown.cpp,
K/src/saves/game_state_lifecycle.cpp; K/include/main/globals.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __MAIN_HALO2_H
#define __MAIN_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	MAIN_HALO2_SUBSYSTEM_COUNT = 68,
	MAIN_HALO2_CURRENT_GAME_SIZE = 0x1200,
	MAIN_HALO2_GAME_OPTIONS_SIZE = 0x1118,
	MAIN_HALO2_GAME_TIME_SIZE = 0x24,
	MAIN_HALO2_MAP_PATH_SIZE = 0x104,
	MAIN_HALO2_CLUSTER_MASK_WORDS = 16,
};

/* K e_game_mode, e_simulation_mode (the local one) */
enum
{
	_main_halo2_game_mode_campaign_level = 1,
	_main_halo2_game_mode_multiplayer = 2,
	_main_halo2_game_mode_main_menu = 3,
	_main_halo2_simulation_local = 1,
};

/* ---------- structures */

/* K s_game_options: what a game starts with. Its fields past the
difficulty (the players, the multiplayer rules) stay the Xbox's bytes
until their systems come over */
struct main_halo2_game_options
{
	long game_mode;
	char simulation_mode;
	unsigned char network_session_type_plus_one;
	short ticks_per_second;
	long game_id[2];
	long initial_random_state;
	long campaign_id;
	long map_id;
	char map_path[MAIN_HALO2_MAP_PATH_SIZE];
	short starting_bsp_index;
	unsigned char pad122[2];
	unsigned char unused_option_flag;
	unsigned char pad125[3];
	unsigned char script_flag_570;
	unsigned char unknown129;
	short difficulty;
	unsigned char is_cooperative;
	unsigned char is_solo_start;
	unsigned char unknown12e[2];
	long hopper_index;
	/* K s_game_variant, the game's rules (game_variants_halo2.h); an
	inactive engine (zero) for the campaign and the main menu */
	unsigned char multiplayer_rules[0x130];
	unsigned char rest[MAIN_HALO2_GAME_OPTIONS_SIZE - 0x264];
};

/* K s_current_game (g_current_game), in the game state: the options from
its 8th byte, then the game's state */
struct main_halo2_current_game
{
	unsigned char is_initializing_map;
	unsigned char map_active;
	short active_bsp_index;
	unsigned char unknown04[4];
	struct main_halo2_game_options options;
	unsigned char is_running;
	unsigned char is_reverting;
	unsigned char unknown1122[2];
	long revert_ticks_left;
	unsigned char finish_countdown_started;
	unsigned char finish_sound_faded;
	unsigned char unknown112a[2];
	long finish_ticks_left;
	long active_ragdoll_count;
	unsigned char unknown1134[4];
	unsigned long visible_clusters[MAIN_HALO2_CLUSTER_MASK_WORDS];
	unsigned long locally_visible_clusters[MAIN_HALO2_CLUSTER_MASK_WORDS];
	unsigned long active_clusters[MAIN_HALO2_CLUSTER_MASK_WORDS];
	unsigned char includes_camera_visibility;
	unsigned char unknown11f9;
	short focus_type;
	long focus_object_index;
};

/* K s_game_time_globals (g_game_time_globals), in the game state */
struct main_halo2_game_time
{
	unsigned char active;
	unsigned char is_paused;
	short ticks_per_second;
	float seconds_per_tick;
	long game_time;
	float scale;
	float leftover_ticks;
	float speed_timer;
	float speed_duration;
	float speed_initial;
	float speed_final;
};

/* K s_subsystem_callbacks: one slot's entries; the Xbox's table never has
a null initialize or dispose (callback_empty), ours may */
typedef void (*main_halo2_callback)(void);
typedef void (*main_halo2_bsp_change_callback)(short next_bsp_index);
typedef void (*main_halo2_cluster_callback)(unsigned long const *old_mask, unsigned long const *new_mask, long cluster_count);
struct main_halo2_subsystem
{
	char const *name;
	main_halo2_callback initialize;
	main_halo2_callback dispose;
	main_halo2_callback map_begin;
	main_halo2_callback map_end;
	main_halo2_callback bsp_begin;
	main_halo2_callback bsp_end;
	main_halo2_bsp_change_callback before_bsp_change;
	main_halo2_cluster_callback visible_clusters_changed;
	main_halo2_cluster_callback active_clusters_changed;
};

/* the blocks of the rows whose systems aren't here yet (main_halo2_storage.c) */
struct main_halo2_storage
{
	void *random;
	void *allegiance;
	struct data_halo2_array *players;
	void *players_globals;
	void *player_control;
	void *player_hints;
	void *match;
	void *physics;
	void *carrier_list;
	void *interpolated_values;
	void *kill_volumes;
	void *timed_effects;
	void *bloom_settings;
	void *bloom_overrides;
	struct data_halo2_array *object_render_states;
	void *weather_fade;
	void *breakable_surfaces;
	void *camera_flag;
	void *camera_scripting;
	void *camera_observers;
	struct data_halo2_array *decals;
	void *decal_globals;
	void *decal_vertices;
	void *decal_vertex_cache;
	struct data_halo2_array *contrails;
	struct data_halo2_array *contrail_points;
	struct data_halo2_array *effects;
	struct data_halo2_array *effect_locations;
	struct data_halo2_array *particle_systems;
	struct data_halo2_array *particles;
	struct data_halo2_array *particle_emitters;
	struct data_halo2_array *particle_locations;
	void *sound_class_fades;
	void *sound_permutation_history;
	struct data_halo2_array *looping_sounds;
	void *looping_sound_globals;
	void *sound_effect_tracks;
	void *rumble;
	void *camera_effects;
	void *hud_flags;
	void *hud_state;
	void *hud_waypoints;
	void *motion_sensor;
	void *new_hud;
	void *first_person_users;
	void *first_person_poses;
	void *mission_objectives;
	void *cutscene;
	struct data_halo2_array *hs_object_lists;
	struct data_halo2_array *hs_list_objects;
	struct data_halo2_array *hs_threads;
	struct data_halo2_array *hs_globals;
	struct data_halo2_array *recorded_animations;
	void *ai_globals;
	void *ai_players;
	struct data_halo2_array *actors;
	void *ai_path_bindings;
	void *ai_firing_position_owners;
	struct data_halo2_array *swarms;
	void *swarm_spawn_slots;
	struct data_halo2_array *props;
	struct data_halo2_array *prop_refs;
	struct data_halo2_array *trackings;
	struct data_halo2_array *squads;
	struct data_halo2_array *squad_groups;
	void *ai_trigger_flags;
	struct data_halo2_array *clumps;
	struct data_halo2_array *joint_states;
	struct data_halo2_array *dynamic_firing_points;
	struct data_halo2_array *command_scripts;
	struct data_halo2_array *joint_command_scripts;
	void *vocalization_queues;
	struct data_halo2_array *vocalization_records;
	void *ai_scene_flags;
	struct data_halo2_array *flocks;
	void *ai_assault;
	void *physics_word;
	void *physics_scenery_map;
	void *machine_portals;
	void *interpolators;
	void *checkpoint_sequence;
};

extern struct main_halo2_storage main_halo2_storage;

/* ---------- prototypes/MAIN_HALO2_STORAGE.C */

void main_halo2_random_initialize(void);
/* K g_random_seeds->deterministic_seed (a seed that is never NULL), and K
_random (real_math_types.h): the seed stepped, its high 16 bits */
unsigned int *main_halo2_deterministic_seed(void);
/* K g_random_seeds->local_seed: the machine's own seed (never NULL) */
unsigned int *main_halo2_local_seed(void);
unsigned int main_halo2_random(unsigned int *seed);
void main_halo2_players_allocate_state(void);
void main_halo2_player_control_allocate_globals(void);
void main_halo2_player_hint_state_initialize(void);
void main_halo2_physics_globals_initialize(void);
void main_halo2_object_carrier_list_initialize(void);
void main_halo2_object_interpolated_values_initialize(void);
void main_halo2_kill_volumes_initialize(void);
void main_halo2_render_device_initialize(void);
void main_halo2_render_globals_setup(void);
void main_halo2_breakable_surface_initialize(void);
void main_halo2_camera_initialize(void);
void main_halo2_camera_observer_initialize(void);
void main_halo2_decals_allocate_pool(void);
void main_halo2_contrails_pools_allocate(void);
void main_halo2_effects_pools_allocate(void);
void main_halo2_sound_class_fades_initialize(void);
void main_halo2_sound_permutation_history_initialize(void);
void main_halo2_object_looping_sounds_initialize(void);
void main_halo2_sound_effect_tracks_allocate(void);
void main_halo2_rumble_allocate_player_states(void);
void main_halo2_camera_effects_allocate(void);
void main_halo2_interface_start_parts(void);
void main_halo2_cutscene_initialize(void);
void main_halo2_recorded_animation_allocate_pool(void);
void main_halo2_physics_allocate_simulation_resources(void);
void main_halo2_machine_portals_initialize(void);
void main_halo2_interpolators_initialize(void);
void main_halo2_checkpoint_sequence_allocate(void);
void main_halo2_storage_dispose(void);

/* ---------- prototypes/MAIN_HALO2.C */

/* the title switch: Halo 1's physical memory given back and Halo 2's
reserved (FALSE, and Halo 1's taken again, if it can't be); and back */
boolean main_halo2_title_enter(void);
void main_halo2_title_leave(void);

/* K program_initialize (@retail 0x12000): what Halo 2's program starts
before the main loop, in the Xbox's order, then the subsystems started
(K game_start_subsystems); and the reverse */
boolean main_halo2_program_initialize(void);
void main_halo2_program_dispose(void);

/* K game_options_set_defaults (@retail 0x138110) */
void main_halo2_game_options_set_defaults(struct main_halo2_game_options *options, long refresh_rate);

/* a map loaded into its stage and started with the options (K
main_load_from_options, main_start_loaded_map); FALSE, with
main_halo2_error() saying why, if it can't */
boolean main_halo2_map_load(struct main_halo2_game_options const *options, char const *map_file);
/* the game ended and the map's stage given back (K main_unload_current_map) */
void main_halo2_map_unload(void);

/* one tick of the game (K game_loop_tick @retail 0x137fe0); the systems
that come over fill K game_loop_tick_update's list */
void main_halo2_game_tick(void);

struct main_halo2_current_game *main_halo2_current_game(void);
struct main_halo2_game_time *main_halo2_game_time(void);
struct main_halo2_subsystem const *main_halo2_subsystems(void);
char const *main_halo2_error(void);

/* the native engine run headless: HALO_H2_ENGINE names a Halo 2 Xbox map
(lockout: the data folder's maps_halo2_xbox/lockout.map; or an Xbox path),
HALO_H2_ENGINE_TICKS the ticks (900 unset). From the start of the
program (shell_xbox.c), Halo 1's memory already taken; FALSE if the
variable is unset. *result is the process's exit code */
boolean main_halo2_run_from_environment(int *result);

/* (ours) a local game on a map (a name of the Xbox set's, or an Xbox
path) for the native engine under the shell: the title switch, the
program, one local player and the map started; FALSE, with
main_halo2_error() saying why, if it can't. main_halo2_title_leave ends it */
boolean main_halo2_local_game_start(char const *map_name);
/* (ours, debug) TRUE while HALO_H2_ENGINE_MARKER_LOG lists a tick's markers */
boolean main_halo2_debug_marker_log_active(void);
/* (ours, debug) TRUE while a frame drawn after such a tick draws */
boolean main_halo2_debug_marker_log_frame(void);

#endif

#endif
