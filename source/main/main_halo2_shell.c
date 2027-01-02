/*
MAIN_HALO2_SHELL.C

(ours) Halo 2's native engine in the real program: run after
shell_initialize (shell_xbox.c, through the title table,
port/common/titles/title_extensions.c), so the platform, the window and
its device, input, config.toml, Delta's services and the Guide's host
exist for it. It plays one local game on a map (Lockout unless
HALO_H2_NATIVE_MAP names another) in the window, with the player's live
input (player_control_input_halo2.c) and a first-person view.

Kirk's frame (K main_loop_frame.cpp, game_loop.cpp): the input read each
frame, the game's ticks for the real time gone by at its tick rate
(half the refresh: 30 a second), the frame drawn and presented, the
sound's update after it. The view is a stand-in until the camera
director comes over (the render lane's first_person_halo2_view): the
unit's eyes (K unit_get_eye_position) looking along the control state's
facing, at display.field_of_view.

Lab aids, for the tests: HALO_H2_NATIVE_FRAMES ends the run after that
many frames (0 or unset: until the window closes), HALO_H2_NATIVE_SHOT_FRAME
saves that frame as HALO_H2_NATIVE_SHOT (default "native-shell") in
debug.screenshot_directory, and HALO_H2_ENGINE_INPUT's scripted controls
replace the live ones, as in the headless run.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "main/main_halo2.h"
#include "main/main_halo2_shell.h"
#include "game/players_halo2.h"
#include "game/player_control_input_halo2.h"
#include "game/game_engine_halo2.h"
#include "units/units_halo2.h"
#include "objects/objects_halo2.h"
#include "effects/effects_halo2.h"
#include "sound/sound_halo2.h"
#include "render/render_halo2.h"
#include "rasterizer/rasterizer_halo2.h"
#include "input/input.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);
void platform_mouse_capture(int capture); /* port: sdl_platform.c */
double config_real(const char *name); /* port: port_config.c */

/* ---------- constants */

#define MAIN_HALO2_SHELL_DEFAULT_MAP "lockout"
/* (a frame longer than this is a hitch: the game's time doesn't try to
catch it up, as K main_loop_frame clamps its elapsed time) */
#define MAIN_HALO2_SHELL_LONGEST_FRAME 0.25f
#define MAIN_HALO2_SHELL_LOG_FRAMES 300
#define MAIN_HALO2_SHELL_RADIANS_PER_DEGREE 0.017453292f

/* ---------- globals */

static struct
{
	boolean running;
	boolean paused;
	boolean scripted;
	long frames;
	long ticks;
	struct rasterizer_halo2_camera camera;
} main_halo2_shell;

/* ---------- private code */

/* the view from local user 0's unit: its eyes, the control state's facing
(a stand-in for K's director until the render lane's lands) */
static void main_halo2_shell_player_view(
	struct rasterizer_halo2_camera *camera)
{
	struct players_halo2_globals const *globals = players_halo2_globals();
	struct player_control_halo2_globals const *control = player_control_halo2_globals();
	struct player_halo2 const *player;
	real degrees = (real)config_real("display.field_of_view");
	real_point3d eye;
	real yaw, pitch;

	camera->horizontal_field_of_view = PIN(degrees > 0.0f ? degrees : 70.0f, 50.0f, 120.0f) * MAIN_HALO2_SHELL_RADIANS_PER_DEGREE;
	if (!globals || !control || globals->players_by_user[0] == NONE)
		return;
	player = player_halo2_get(globals->players_by_user[0]);
	if (!player || player->unit_index == NONE || !object_halo2_get(player->unit_index))
		return;
	unit_halo2_eye_position(player->unit_index, &eye);
	yaw = control->entries[0].facing_yaw;
	pitch = control->entries[0].facing_pitch;
	camera->position[0] = eye.x;
	camera->position[1] = eye.y;
	camera->position[2] = eye.z;
	camera->forward[0] = (real)(cos(yaw) * cos(pitch));
	camera->forward[1] = (real)(sin(yaw) * cos(pitch));
	camera->forward[2] = (real)sin(pitch);
	camera->up[0] = (real)(-cos(yaw) * sin(pitch));
	camera->up[1] = (real)(-sin(yaw) * sin(pitch));
	camera->up[2] = (real)cos(pitch);
}

static void main_halo2_shell_log_player(
	char const *when)
{
	struct players_halo2_globals const *globals = players_halo2_globals();
	struct player_control_halo2_globals const *control = player_control_halo2_globals();
	struct player_halo2 const *player;
	struct object_halo2 const *object;

	if (!globals || !control || globals->players_by_user[0] == NONE)
		return;
	player = player_halo2_get(globals->players_by_user[0]);
	object = player && player->unit_index != NONE ? object_halo2_get(player->unit_index) : NULL;
	platform_log("halo2 shell: %s: frame %ld, tick %ld, player at %.3f %.3f %.3f, facing %.4f %.4f, moving %.2f %.2f, buttons %08lx%s",
		when, main_halo2_shell.frames, main_halo2_shell.ticks, object ? object->position.x : 0.0f,
		object ? object->position.y : 0.0f, object ? object->position.z : 0.0f, control->entries[0].facing_yaw,
		control->entries[0].facing_pitch, control->entries[0].movement_i, control->entries[0].movement_j,
		(unsigned long)control->entries[0].action_buttons, main_halo2_shell.paused ? ", paused" : "");
}

static long main_halo2_shell_environment_number(
	char const *name,
	long fallback)
{
	char const *text = getenv(name);

	return text && *text ? strtol(text, NULL, 10) : fallback;
}

/* ---------- public code */

boolean main_halo2_shell_run(
	void)
{
	extern char halo_screenshot_name[64];
	char const *map_name = getenv("HALO_H2_NATIVE_MAP");
	char const *shot_name = getenv("HALO_H2_NATIVE_SHOT");
	long frame_limit = main_halo2_shell_environment_number("HALO_H2_NATIVE_FRAMES", 0);
	long shot_frame = main_halo2_shell_environment_number("HALO_H2_NATIVE_SHOT_FRAME", NONE);
	struct render_halo2_frame_statistics statistics;
	unsigned long last_milliseconds;
	real leftover = 0.0f;

	memset(&main_halo2_shell, 0, sizeof(main_halo2_shell));
	if (!map_name || !*map_name)
		map_name = MAIN_HALO2_SHELL_DEFAULT_MAP;
	platform_log("halo2 shell: the native engine under the shell, %s", map_name);
	/* the sound through the shell's mixer, as the headless run's
	HALO_H2_ENGINE_SOUND has it */
	sound_halo2_set_hardware_available(TRUE);
	if (!main_halo2_local_game_start(map_name))
	{
		platform_log("halo2 shell: FAILED: %s", main_halo2_error());
		main_halo2_title_leave();
		return TRUE;
	}
	if (!render_halo2_map_begin())
	{
		platform_log("halo2 shell: FAILED: nothing to draw with (render_halo2_map_begin)");
		main_halo2_title_leave();
		return TRUE;
	}
	render_halo2_camera_default(&main_halo2_shell.camera);
	main_halo2_shell.running = TRUE;
	main_halo2_shell.scripted = getenv("HALO_H2_ENGINE_INPUT") && *getenv("HALO_H2_ENGINE_INPUT");
	platform_mouse_capture(TRUE);
	main_halo2_shell_log_player("start");
	last_milliseconds = system_milliseconds();
	while (main_halo2_shell.running)
	{
		struct main_halo2_game_time const *time = main_halo2_game_time();
		real seconds_per_tick = time && time->seconds_per_tick > 0.0f ? time->seconds_per_tick : 1.0f / 30.0f;
		unsigned long now;
		real frame_seconds;

		/* K main_loop_frame: the input first (the platform's events pumped
		with it: xinput_sdl.c) */
		input_frame_begin();
		input_update();
		now = system_milliseconds();
		frame_seconds = (real)(now - last_milliseconds) / 1000.0f;
		last_milliseconds = now;
		if (frame_seconds > MAIN_HALO2_SHELL_LONGEST_FRAME)
			frame_seconds = MAIN_HALO2_SHELL_LONGEST_FRAME;
		if (!main_halo2_shell.scripted)
		{
			struct player_control_input_halo2_sample sample;

			if (main_halo2_shell.paused)
			{
				/* (the pause: the player's view and movement let go; only the pause's own press read) */
				player_control_input_halo2_read(0, 0.0f, &sample);
				player_control_input_halo2_release(0);
			}
			else
			{
				player_control_input_halo2_read(0, frame_seconds, &sample);
			}
			if (sample.pause_pressed)
			{
				main_halo2_shell.paused = !main_halo2_shell.paused;
				platform_mouse_capture(!main_halo2_shell.paused);
				if (main_halo2_shell.paused)
					player_control_input_halo2_release(0);
				main_halo2_shell_log_player(main_halo2_shell.paused ? "paused" : "resumed");
			}
		}
		/* the game's ticks for the time gone by */
		if (!main_halo2_shell.paused)
		{
			leftover += frame_seconds;
			while (leftover >= seconds_per_tick)
			{
				leftover -= seconds_per_tick;
				main_halo2_game_tick();
				effects_halo2_advance_frame(seconds_per_tick);
				main_halo2_shell.ticks++;
			}
		}
		input_frame_end();
		/* the frame: the player's view, drawn and presented */
		main_halo2_shell_player_view(&main_halo2_shell.camera);
		if (main_halo2_shell.frames == shot_frame)
			snprintf(halo_screenshot_name, 64, "%s", shot_name && *shot_name ? shot_name : "native-shell");
		render_halo2_frame(&main_halo2_shell.camera, &statistics);
		sound_halo2_system_update();
		main_halo2_shell.frames++;
		if (main_halo2_shell.frames % MAIN_HALO2_SHELL_LOG_FRAMES == 0)
			main_halo2_shell_log_player("frame");
		if (frame_limit > 0 && main_halo2_shell.frames >= frame_limit)
			main_halo2_shell.running = FALSE;
		/* K main_game_frame: the game's end once its finish countdown is done */
		if (game_engine_halo2_finish_countdown_done())
		{
			platform_log("halo2 shell: the game is over");
			main_halo2_shell.running = FALSE;
		}
	}
	main_halo2_shell_log_player("end");
	platform_log("halo2 shell: %ld frames, %ld ticks", main_halo2_shell.frames, main_halo2_shell.ticks);
	platform_mouse_capture(FALSE);
	render_halo2_map_end();
	main_halo2_title_leave();
	return TRUE;
}

#endif
