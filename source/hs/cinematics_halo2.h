/*
CINEMATICS_HALO2.H

Halo 2's cinematic state (docs/halo2-engine.md "Scripts"): what a level's
scripts switch when they play a cutscene, in the game state the Xbox keeps
it in. The cutscene's record (playing, the letterbox and its fade, the
revert switches, the four title slots, the subtitle), the screen's fade to
and from a color, and the scripted camera's record with the switch that
gives it the local cameras. The game loop advances them a tick at a time.

Only the state and the camera's control are here. What draws them (the
bars, the titles, the fade, the view from the scripted camera) is the
renderer's, and reads these records.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/scripts/cutscene_state.h, K/src/scripts/cutscene_state.cpp,
K/src/scripts/cutscene_begin_end.cpp, K/include/cameras/camera_lifecycle.h,
K/src/cameras/camera_lifecycle.cpp, K/src/cameras/camera_modes.cpp,
K/src/scripts/camera_scripting_view.cpp, K/src/cameras/view_limits.cpp,
K/src/effects/camera_effects.cpp, K/include/main/globals.h,
K/src/main/game_loop.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __CINEMATICS_HALO2_H
#define __CINEMATICS_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	CINEMATICS_HALO2_TITLE_SLOTS = 4,
	CINEMATICS_HALO2_LOCAL_PLAYERS = 4,
	CINEMATICS_HALO2_CUTSCENE_SIZE = 0x24,
	CINEMATICS_HALO2_CAMERA_SCRIPTING_SIZE = 0x78,
};

/* K e_camera_scripting_mode (camera_scripting_view.h) */
enum
{
	_cinematics_halo2_camera_none = 0,
	_cinematics_halo2_camera_point,
	_cinematics_halo2_camera_pan,
	_cinematics_halo2_camera_animation,
	_cinematics_halo2_camera_first_person,
};

/* K e_camera_control_mode (camera_modes.h): who moves the local cameras */
enum
{
	_cinematics_halo2_control_player = 0,
	_cinematics_halo2_control_player_without_view_reset,
	_cinematics_halo2_control_director,
	_cinematics_halo2_control_unchanged,
	_cinematics_halo2_control_first_person,
};

/* the update a local camera runs (K s_camera_mode_state::proc, by the
function it names) */
enum
{
	_cinematics_halo2_camera_update_none = 0,
	_cinematics_halo2_camera_update_player_look, /* K camera_apply_player_look */
	_cinematics_halo2_camera_update_follow,      /* K camera_follow_update */
	_cinematics_halo2_camera_update_director,    /* K camera_director_on_update */
	_cinematics_halo2_camera_update_scripted,    /* K camera_scripting_on_director_update */
};

/* ---------- structures */

/* K s_title_state: a scenario title, or NONE for a free slot; ticks count
up from minus the delay */
struct cinematics_halo2_title
{
	short index;
	short ticks;
};

/* K s_cutscene_globals (0x24, in the game state) */
struct cinematics_halo2_cutscene
{
	float letterbox_fade;        /* 0 no bars, 1 full bars */
	unsigned char shows_letterbox;
	unsigned char is_playing;
	unsigned char allows_player_revert;
	unsigned char skips_object_placement;
	struct cinematics_halo2_title titles[CINEMATICS_HALO2_TITLE_SLOTS];
	long subtitle_string_handle; /* K s_cutscene_subtitle: 0 for none */
	float subtitle_seconds_left;
	unsigned char unknown20[2];
	unsigned char requires_revert_check;
	unsigned char unknown23;
};

/* K s_camera_scripting_storage (0x78, in the game state) */
struct cinematics_halo2_camera_scripting
{
	unsigned char is_enabled;
	unsigned char has_new_command; /* cleared when the director takes it */
	short mode;
	float field_of_view_time;      /* seconds since the change began */
	float field_of_view_duration;  /* seconds */
	float field_of_view_start;     /* radians */
	float field_of_view_target;    /* radians; 0 gives the default */
	long ticks;                    /* left on a point transition or an animation */
	float position[3];
	float forward[3];
	float up[3];
	long object_index;
	union
	{
		struct
		{
			short point_index;
			short type;
			float initial_object_position[3];
			float right[3];
		} point;
		struct
		{
			long start_time;
			long graph_tag_index;
			long animation_name;
			short cutscene_flag_index;
		} animation;
		unsigned char bytes[CINEMATICS_HALO2_CAMERA_SCRIPTING_SIZE - 0x40];
	} state;
};

/* K s_camera_effects_globals' first 8 bytes: the screen's fade */
struct cinematics_halo2_screen_fade
{
	long start_time;        /* game tick */
	short ticks;            /* the fade's length, or NONE without one */
	unsigned char holds_color; /* to the color and held, or from it */
	unsigned char unknown07;
};

/* K g_camera_modes (camera_modes.cpp, not in the game state): the local
cameras' control and each one's update */
struct cinematics_halo2_camera_modes
{
	long mode;
	unsigned char reset_pending;
	long updates[CINEMATICS_HALO2_LOCAL_PLAYERS];
};

/* (ours) what the cinematic calls did that waits on another system, for
the log */
struct cinematics_halo2_statistics
{
	long cutscenes_begun;
	long cutscenes_ended;
	long titles_shown;
	long titles_dropped;
	long fades;
	long camera_control_changes;
	long projectile_deletions_waiting; /* K projectile_delete_all: the projectiles */
	long seat_views_waiting;           /* K camera_update_seat_view with a unit: the units */
};

/* ---------- globals */

/* K g_screen_fade_color and g_screen_fade_uses_scenario_color
(globals.h), outside the game state */
extern float cinematics_halo2_screen_fade_color[3];
extern unsigned char cinematics_halo2_screen_fade_uses_scenario_color;
/* K g_cutscene_object_shadows_enabled: objects cast shadows in a cutscene
only once a script asks */
extern unsigned char cinematics_halo2_object_shadows_enabled;
/* K g_camera_default_fov, g_camera_minimum_fov, g_camera_maximum_fov
(view_limits.cpp): 70 degrees, from 1 to 110 */
extern float const cinematics_halo2_default_field_of_view;

/* ---------- prototypes/CINEMATICS_HALO2.C */

/* the game state's records (NULL before their rows' initialize) */
struct cinematics_halo2_cutscene *cinematics_halo2_cutscene(void);
struct cinematics_halo2_camera_scripting *cinematics_halo2_camera_scripting(void);
struct cinematics_halo2_screen_fade *cinematics_halo2_screen_fade(void);
struct cinematics_halo2_camera_modes const *cinematics_halo2_camera_modes(void);
struct cinematics_halo2_statistics const *cinematics_halo2_statistics(void);

/* the subsystem table's rows: camera_initialize's map_begin and map_end
(K camera_modes_reset @retail 0x155380, camera_clear_map_state @0x155490),
camera_effects_allocate's map_begin (K camera_effects_initialize
@0x1538b0), cutscene_initialize's (K cutscene_state_reset @0x13bf60,
cutscene_state_stop @0x13bfc0) */
void cinematics_halo2_camera_modes_reset(void);
void cinematics_halo2_camera_clear_map_state(void);
void cinematics_halo2_camera_effects_initialize(void);
void cinematics_halo2_cutscene_state_reset(void);
void cinematics_halo2_cutscene_state_stop(void);

/* the game loop's part (K game_loop_tick_update @0x137fe0): the cutscene's
tick (K cutscene_update @0x13c680) and the scripted camera's count down */
void cinematics_halo2_tick_update(void);

/* K cutscene_begin @0x13bff0, cutscene_end @0x13ca80 */
void cinematics_halo2_cutscene_begin(void);
void cinematics_halo2_cutscene_end(void);
/* K cutscene_is_playing @0x13cb40 */
boolean cinematics_halo2_cutscene_is_playing(void);
/* K cutscene_title_show @0x13c1e0 */
void cinematics_halo2_title_show(short title_index, float delay_seconds);

/* K screen_fade_from_color @0x154220, screen_fade_to_color @0x1542a0
(thirtieths of a second) */
void cinematics_halo2_screen_fade_from_color(float red, short duration, float green, float blue);
void cinematics_halo2_screen_fade_to_color(short duration, float red, float green, float blue);

/* K camera_scripting_set_enabled @0x155a30 */
void cinematics_halo2_camera_set_enabled(unsigned char is_enabled);
/* K camera_scripting_set_field_of_view @0x16c740 (degrees, thirtieths) */
void cinematics_halo2_camera_set_field_of_view(float degrees, short ticks);
/* K field_of_view_current (camera_scripting_view.cpp) */
float cinematics_halo2_camera_field_of_view(void);

/* the state in the game's log (the headless run's "halo2 cinematics:"
line) */
void cinematics_halo2_log_state(void (*log_line)(char const *format, ...));

#endif

#endif
