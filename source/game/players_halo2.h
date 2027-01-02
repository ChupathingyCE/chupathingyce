/*
PLAYERS_HALO2.H

Halo 2's players (kind 1, beside players.c): the player records in the
game state's players array, their globals, the local players' control
state (K g_player_control_globals) and the action a player gives each
tick, all in the Xbox's layouts; the players made from the game's options,
their units, teams and colors, and the actions handed to the units.
Halo 1's players.c is untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/include/players/player_datum.h, player_action.h,
player_control_gamepad_input.h, player_lifecycle.h, player_team_colors.h,
K/include/main/globals.h, game_option_records.h; K/src/players/.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PLAYERS_HALO2_H
#define __PLAYERS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

/* ---------- constants */

enum
{
	/* K k_variant_player_limit, k_local_player_limit */
	PLAYERS_HALO2_LIMIT = 16,
	PLAYERS_HALO2_LOCAL_LIMIT = 4,
	PLAYER_HALO2_SIZE = 0x21C,
	PLAYERS_HALO2_GLOBALS_SIZE = 0x130,
	PLAYER_HALO2_NAME_CAPACITY = 32,
	PLAYER_HALO2_APPEARANCE_COLOR_COUNT = 4,
	PLAYER_HALO2_SHOT_LOG_CAPACITY = 8,
	PLAYER_CONTROL_HALO2_STATE_SIZE = 0x94,
	PLAYER_CONTROL_HALO2_GLOBALS_SIZE = 0x14 + PLAYERS_HALO2_LOCAL_LIMIT * PLAYER_CONTROL_HALO2_STATE_SIZE,
	PLAYER_ACTION_HALO2_SIZE = 0x5C,
	SESSION_PLAYER_HALO2_SIZE = 0xE4,
	/* K player_datum.h */
	PLAYER_HALO2_NO_TEAM = 0xFF,
};

/* K player_datum.h flags, player_lifecycle.cpp */
enum
{
	_player_halo2_connected_bit = 0,
	_player_halo2_has_left_bit = 1,
	_player_halo2_initial_spawn_bit = 3,
	_player_halo2_use_consumed_bit = 4,
	_player_halo2_switch_consumed_bit = 5,
};

/* K player_control_gamepad_input.h: the action's buttons (the unit's
buttons, s_player_action_buttons) */
enum
{
	_player_halo2_input_crouch_bit = 0,
	_player_halo2_input_jump_bit = 1,
	_player_halo2_input_light_bit = 2,
	_player_halo2_input_equipment_bit = 4,
	_player_halo2_input_melee_bit = 5,
	_player_halo2_input_fire_bit = 6,
	_player_halo2_input_primary_fire_held_bit = 16,
	_player_halo2_input_secondary_fire_held_bit = 17,
	_player_halo2_input_main_switch_bit = 20,
	_player_halo2_input_offhand_switch_bit = 25,
	_player_halo2_input_throw_grenade_bit = 26,
	_player_halo2_input_reload_bit = 28,
	/* the interaction flags: use and switch down, held, pressed, released */
	_player_halo2_interaction_use_down_bit = 0,
	_player_halo2_interaction_use_held_bit = 1,
	_player_halo2_interaction_use_pressed_bit = 2,
	_player_halo2_interaction_use_released_bit = 3,
	_player_halo2_interaction_switch_down_bit = 4,
	_player_halo2_interaction_switch_held_bit = 5,
	_player_halo2_interaction_switch_pressed_bit = 6,
	_player_halo2_interaction_switch_released_bit = 7,
	_player_halo2_interaction_confirm_bit = 8,
};

/* ---------- structures */

/* K s_player_appearance (player_team_colors.h): four palette indices,
the model and the emblem */
struct player_halo2_appearance
{
	signed char colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT];
	signed char model;
	unsigned char emblem_foreground;
	unsigned char emblem_background;
	unsigned char emblem_flags;
	unsigned char unknown08[8];
};

/* K s_player_settings_block: the settings the session sends for a player
(name, appearance, clan, team, handicap, levels) */
struct player_halo2_settings
{
	unsigned short name[PLAYER_HALO2_NAME_CAPACITY];
	struct player_halo2_appearance appearance;   /* the colors at +0x40, the model at +0x44 */
	unsigned char clan[0x7C - 0x50];
	signed char team_index;
	signed char handicap;
	signed char displayed_level;
	signed char highest_level;
	unsigned char has_reached_betrayal_limit;
	signed char playlist_access_level;
	unsigned char unknown82[2];
	long rated_playlist_index;
	short adjusted_skill_level;
	short hopper_skill_level;
	long rating_points;
};

/* K s_player_shot */
struct player_halo2_shot
{
	short identifier;
	unsigned char damage_type;
	unsigned char unknown03;
	long time;
};

/* K s_player_datum: one entry of the players array (K g_player_records) */
struct player_halo2
{
	short identifier;
	unsigned short flags;            /* _player_halo2_*_bit */
	unsigned long key[3];
	long leave_time;
	unsigned char machine_address[6];
	short machine_index;
	short machine_user_index;
	unsigned char unknown1e[2];
	long machine_controller_index;
	long controller_index;
	short user_index;
	short cluster_index;
	long unit_index;
	long previous_unit_index;
	long kept_unit_index;
	unsigned long latched_buttons;
	unsigned short latched_flags;
	unsigned char outside_world_ticks;
	signed char melee_ticks;
	signed char secondary_melee_ticks;
	unsigned char unknown41[3];
	struct player_halo2_settings settings;           /* verified; the team at +0xC0 */
	struct player_halo2_settings submitted_settings;
	long respawn_ticks;
	long respawn_penalty_ticks;
	long death_warning_ticks;
	long respawn_seconds;
	long last_shot_target_index;
	long last_shot_target_time;
	short sprint_ticks;
	short sprint_rest_ticks;
	short vehicle_entry_ban_ticks;
	unsigned char unknown182[2];
	long latched_object_index;
	short latched_marker_index;
	unsigned char unknown18a[2];
	long latched_ticks;
	long betrayal_prompt_start_time;
	long spawn_protection_ticks;
	short effect_timers[2];
	real speed_scale;
	long name_target_index;
	short unused_after_join;
	unsigned char seat_ticks;
	unsigned char dead_ticks;
	signed char alive_ticks;
	unsigned char unknown1a9;
	short name_opacity;
	short remaining_life_count;
	unsigned char unknown1ae[2];
	long betrayer_player_index;
	long death_round_ticks;
	/* the game type's (K: Slayer's target, King of the Hill's ticks_in_hill) */
	union
	{
		long game_type_state;
		short ticks_in_hill;
	};
	unsigned char unknown1bc[0x1C4 - 0x1BC];
	short uncredited_kills;
	unsigned char unknown1c6[0x1D8 - 0x1C6];
	struct player_halo2_shot shot_log[PLAYER_HALO2_SHOT_LOG_CAPACITY];
	short spawn_count;
	unsigned char unknown21a[2];
};

/* K s_players_globals (player_lifecycle.h), the players array's globals in
the game state */
struct players_halo2_globals
{
	long player_count;
	unsigned char every_player_is_dead;
	unsigned char any_player_dead;
	unsigned char control_disabled;
	unsigned char allows_look_only;
	short user_count;
	short bound_gamepad_count;
	long players_by_user[PLAYERS_HALO2_LOCAL_LIMIT];
	long controller_player_indices[PLAYERS_HALO2_LOCAL_LIMIT];
	unsigned long machine_valid_mask;
	unsigned char machine_addresses[PLAYERS_HALO2_LIMIT][6];
	unsigned char local_machine_valid;
	unsigned char local_machine_address[6];
	unsigned char unknown97;
	long local_machine_index;
	short respawn_block_reason;
	unsigned char is_respawn_pending;
	unsigned char bypass_respawn_checks;
	long respawn_delay_ticks;
	short bsp_switch_trigger_index;
	short bsp_switch_ticks;
	long bsp_switch_player_index;
	long reserved_unit_index;
	unsigned char unknownb0[PLAYERS_HALO2_GLOBALS_SIZE - 0xB0];
};

/* K s_player_control_action_state (player_control_gamepad_input.h): one
local player's view, choices and held buttons */
struct player_control_halo2_state
{
	long unit_index;
	unsigned long action_buttons;
	short interaction_flags;
	unsigned char unknown0a[2];
	unsigned short blocked_buttons;
	unsigned short blocked_until_release;
	real facing_yaw;
	real facing_pitch;
	real movement_i;                 /* forward */
	real movement_j;                 /* left */
	real main_fire_pressure;
	real offhand_fire_pressure;
	short weapon_set_identifier;
	signed char main_hand_slot;
	signed char offhand_slot;
	short next_grenade_index;
	short desired_zoom_level;
	unsigned char can_recenter_pitch;
	signed char recenter_frame_count;
	unsigned char unknown32[2];
	real_vector3d carrier_forward;
	long carrier_object_index;
	/* K s_aim_target: the scores, the object, marker and player, flags */
	real aim_primary_score;
	real aim_secondary_score;
	long aim_object_index;
	long aim_marker_index;
	long aim_player_index;
	real_point3d aim_point;
	unsigned short aim_flags;
	unsigned char unknown66[2];
	unsigned char has_aim_assist;
	unsigned char unknown69[3];
	/* K s_player_action_target: the interaction (kind, index), the melee target */
	long interaction_type;
	long interaction_index;
	long melee_target_index;
	real yaw_hold_time;
	real pitch_hold_time;
	real minimum_pitch;
	real maximum_pitch;
	unsigned char is_crouch_held;
	unsigned char is_zoom_held;
	short previous_zoom_level;
	short zoom_hold_frame_count;
	unsigned char is_weapon_switch_held;
	unsigned char is_switch_blocked;
	unsigned char is_dual_fire_held;
	unsigned char wants_weapon_lowered;
	unsigned char is_lower_button_held;
	unsigned char is_jump_blocked;
};

/* K s_player_control_globals_view (globals.h), in the game state */
struct player_control_halo2_globals
{
	unsigned char initialized;
	unsigned char unknown01[3];
	unsigned long action_mask;
	unsigned long suppression_mask;
	unsigned long input_lock_mask;
	unsigned long look_restrictions;
	struct player_control_halo2_state entries[PLAYERS_HALO2_LOCAL_LIMIT];
};

/* K s_player_action (player_action.h): one player's input for one tick */
struct player_action_halo2
{
	unsigned long buttons;
	real facing_yaw;
	real facing_pitch;
	real throttle_i;
	real throttle_j;
	real main_weapon_pressure;
	real offhand_weapon_pressure;
	unsigned short flags;            /* the interaction flags */
	short weapon_set_identifier;
	signed char weapon_index;
	signed char secondary_weapon_index;
	short next_grenade_index;
	short desired_zoom_level;
	unsigned char unknown26[2];
	long target_type;
	long target_index;
	long melee_target_index;
	long target_object_index;        /* the aim target, in K s_unit_aim_target's layout to the weights' end */
	long target_marker_index;
	long aimed_player_index;
	real_point3d target_point;
	unsigned short targeting_flags;
	unsigned char unknown4e[2];
	real primary_score;
	real secondary_score;
	unsigned char shows_on_motion_sensor;
	unsigned char unknown59[3];
};

/* K s_session_player (game_option_records.h): a player in the game's
options */
struct session_player_halo2
{
	unsigned char active;
	unsigned char has_left_game;
	short machine_user_index;
	long controller;
	unsigned char machine[6];
	unsigned char id[12];
	unsigned char unknown1a[2];
	unsigned short name[PLAYER_HALO2_NAME_CAPACITY];   /* +0x1C, the settings block from here */
	struct player_halo2_appearance appearance;
	unsigned char clan_data[0x98 - 0x6C];
	unsigned char team_index;
	unsigned char other_properties[0xA0 - 0x99];
	long hopper_index;
	short adjusted_level;
	short hopper_level;
	long hopper_rating;
	unsigned char loadouts[SESSION_PLAYER_HALO2_SIZE - 0xAC];
};

struct main_halo2_game_options;

/* ---------- prototypes/PLAYERS_HALO2.C */

/* the game state's players (rows 19 and 20), or NULL */
struct player_halo2 *player_halo2_get(long player_index);
struct player_halo2 *player_halo2_get_by_slot(long slot);
/* the player after player_index (NONE: the first), or NONE */
long players_halo2_next_index(long player_index);
struct players_halo2_globals *players_halo2_globals(void);
struct player_control_halo2_globals *player_control_halo2_globals(void);

/* K players_reset_on_map_load (@retail 0x14b580) and
players_deactivate_on_map_unload (@retail 0x14b600): row 19 */
void players_halo2_map_begin(void);
void players_halo2_map_end(void);
/* K player_control_reset_users (@retail 0x185b00): row 20's map begin */
void player_control_halo2_reset_users(void);

/* the options' machines and players (K s_game_options +0x268, +0x2D4):
(ours, the headless run) one local player in slot 0 on this machine */
void players_halo2_options_add_local_player(struct main_halo2_game_options *options, short team_index,
	signed char const colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT]);
/* the options' machines and players from a network game's roster (K
s_game_options +0x268, +0x2CD, +0x2D4, as network_session_build_game_roster
fills them) */
void players_halo2_options_set_players(struct main_halo2_game_options *options, unsigned long machine_mask,
	unsigned char const machines[PLAYERS_HALO2_LIMIT][6], unsigned char const local_machine[6],
	struct session_player_halo2 const players[PLAYERS_HALO2_LIMIT]);
/* the machines of the tick (K the simulation world's machine list, which
players_update_connections asks of each player's machine); until it is
given, the local machine alone */
void players_halo2_set_ready_machines(unsigned long machine_mask, unsigned char const machines[PLAYERS_HALO2_LIMIT][6]);
/* K game_add_players_from_options (@retail 0x137e40): after the map's
objects, before its section */
void players_halo2_add_from_options(void);

/* K player_set_unit (@retail 0x14cad0) */
void player_halo2_set_unit(long player_index, long unit_index);
/* K player_set_configuration (@retail 0x14be90): the settings as given
and verified; a team change tells the game engine */
void player_halo2_set_configuration(long player_index, struct player_halo2_settings const *configuration);
/* K player_spawn_unit (@retail 0x14f2e0): TRUE if the player has a unit */
boolean player_halo2_spawn_unit(long player_index);
/* an object's bounding sphere's center in the world (ours until K
object_update_bounding_sphere keeps the object's bounds_center: the
definition's offset turned by the object's axes) */
void player_halo2_object_bounds_center(long object_index, real_point3d *center);
/* an object's bounding sphere (ours until K object_refresh_nodes_and_bounds) */
void player_halo2_object_bounds(long object_index, real_point3d *center, real *radius);
/* K team_get_color (player_team_colors.cpp @retail 0x7f720): the
multiplayer globals' team color, or pink */
void player_halo2_team_color(short team, real_rgb_color *color);
/* K game_engine_get_player_colors (@retail 0x15f330) with K
player_get_appearance_colors (@retail 0x7f790): the four colors, TRUE to
apply them */
boolean player_halo2_get_colors(struct player_halo2_appearance const *appearance, short team_index,
	real_rgb_color colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT]);

/* K player_action_initialize (@retail 0x14d040) */
void player_action_halo2_initialize(struct player_action_halo2 *action);
/* K player_control_build_action (@retail 0x186ab0): the local player's
action from its control state */
void player_control_halo2_build_action(long player_index, struct player_action_halo2 *action);
/* K player_name_choose_random (player_team_colors.cpp @retail 0x7f5b0): a
random name from the multiplayer globals' list, at most capacity - 1
characters; FALSE without the list */
boolean player_halo2_name_choose_random(unsigned short *name, long capacity);
/* K players_update_spawns_and_actions (@retail 0x14d3a0), before the
objects' tick: actions[slot] for each player in player_mask */
void players_halo2_update_spawns_and_actions(unsigned long player_mask, struct player_action_halo2 const *actions);

/* (ours, headless) a per-tick input: HALO_H2_ENGINE_INPUT is a file or an
inline list ("ticks yaw pitch forward left [buttons] [fire]" per line, or ';'
between them), played into local player 0's control state; FALSE unset */
boolean players_halo2_input_open(char const *text_or_path);
void players_halo2_input_close(void);
/* the scripted input into local user 0's control state, once a tick */
void players_halo2_input_update(void);
/* K simulation_world_collect_controls (@retail 0x69110): each local
player's action (K player_control_build_action) and, through remote, each
other player's last one; the mask of players with an action */
typedef boolean (*players_halo2_remote_action_function)(unsigned char const machine[6], short machine_user_index,
	struct player_action_halo2 *action);
unsigned long players_halo2_collect_actions(struct player_action_halo2 actions[PLAYERS_HALO2_LIMIT],
	players_halo2_remote_action_function remote);
/* the local users' actions (K the synchronous client's, for
send_player_update); the mask of users with one */
unsigned long players_halo2_local_user_actions(struct player_action_halo2 actions[PLAYERS_HALO2_LOCAL_LIMIT]);
/* the next tick's actions given (a network game's tick): that tick skips
the input and the collection */
void players_halo2_use_actions(unsigned long player_mask, struct player_action_halo2 const *actions);
/* the headless tick's players: the input into the control state, the
action built and the players updated */
void players_halo2_tick(void);
/* K players_late_update (player_lifecycle.cpp @retail 0x14d8b0): after
the objects, each player's pickups by touch */
void players_halo2_late_update(void);

/* (ours, for the logs and tests) a hash of every player record and the
control state */
unsigned long players_halo2_state_hash(void);

/* (ours, for the log) each player's record, unit and control */
void players_halo2_describe(char const *when, void (*print)(char const *format, ...));

#endif

#endif
