/*
CINEMATICS_HALO2.C

Halo 2's cinematic state: the cutscene's record, the screen's fade and the
scripted camera's control, in the Xbox's order (cinematics_halo2.h). Kind 1
beside Halo 1's (source/cutscenes, source/camera): the records are the
Xbox Halo 2's, in its game state blocks (main_halo2_storage.c reserves them
in their rows).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/scripts/
cutscene_state.cpp, cutscene_begin_end.cpp, camera_scripting_view.cpp,
K/src/cameras/camera_lifecycle.cpp, camera_modes.cpp, view_limits.cpp,
K/src/effects/camera_effects.cpp, K/src/main/game_loop.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "cseries.h"
#include "memory/data_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "hs/cinematics_halo2.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K s_camera_effects_globals: 0x30, then a local player's 0xA0 each */
	CINEMATICS_HALO2_CAMERA_EFFECTS_SIZE = 0x30 + CINEMATICS_HALO2_LOCAL_PLAYERS * 0xA0,
	CINEMATICS_HALO2_CAMERA_EFFECTS_INITIALIZATION_TICK = 0x2C,
	/* K s_cutscene_title_definition (cutscene_state.h), 0x24 each */
	CINEMATICS_HALO2_TITLE_DEFINITION_SIZE = 0x24,
	CINEMATICS_HALO2_TITLE_FADE_OUT_START = 0x1C,
	CINEMATICS_HALO2_TITLE_FADE_OUT_TIME = 0x20,
	/* K camera_effects.cpp: a campaign map that opens from white */
	CINEMATICS_HALO2_SCENARIO_STARTS_WHITE = 0x80,
	/* what cutscene_begin and cutscene_end switch in other records
	(K globals.h, object_base_type.h, the size checks there) */
	CINEMATICS_HALO2_OBJECT_GLOBALS_HOLDS_FINAL_POSE = 0x80,
	CINEMATICS_HALO2_OBJECT_GLOBALS_FILTERS_SOUND_CURVES = 0x81,
	CINEMATICS_HALO2_PLAYERS_GLOBALS_CONTROL_DISABLED = 0x6,
	CINEMATICS_HALO2_PLAYERS_GLOBALS_PLAYERS_BY_USER = 0xC,
	CINEMATICS_HALO2_AI_GLOBALS_VOCALIZATIONS_ENABLED = 0x20,
	CINEMATICS_HALO2_LOOPING_SOUND_GLOBALS_CUTSCENE_LOOP_DETAILS = 0x240,
	CINEMATICS_HALO2_TIMED_EFFECTS_SIZE = 0x3FC,
	CINEMATICS_HALO2_TIMED_EFFECTS_CHANNEL_SCALES = 0x180,
	CINEMATICS_HALO2_TIMED_EFFECTS_NEAR_CLIP = 0x190,
	CINEMATICS_HALO2_TIMED_EFFECTS_SCREEN_GAMMA = 0x3F8,
	/* K s_player_datum (player_datum.h) */
	CINEMATICS_HALO2_PLAYER_UNIT_INDEX = 0x2C,
};

#define CINEMATICS_HALO2_SECONDS_PER_THIRTIETH (1.0f / 30.0f)
#define CINEMATICS_HALO2_RADIANS_PER_DEGREE 0.017453292f
#define CINEMATICS_HALO2_MINIMUM_FIELD_OF_VIEW 0.017453292f
#define CINEMATICS_HALO2_MAXIMUM_FIELD_OF_VIEW 1.9198621f

typedef char cinematics_halo2_cutscene_size_check[sizeof(struct cinematics_halo2_cutscene) == CINEMATICS_HALO2_CUTSCENE_SIZE ? 1 : -1];
typedef char cinematics_halo2_titles_check[offsetof(struct cinematics_halo2_cutscene, titles) == 0x8 ? 1 : -1];
typedef char cinematics_halo2_revert_check[offsetof(struct cinematics_halo2_cutscene, requires_revert_check) == 0x22 ? 1 : -1];
typedef char cinematics_halo2_camera_size_check[sizeof(struct cinematics_halo2_camera_scripting) == CINEMATICS_HALO2_CAMERA_SCRIPTING_SIZE ? 1 : -1];
typedef char cinematics_halo2_camera_ticks_check[offsetof(struct cinematics_halo2_camera_scripting, ticks) == 0x14 ? 1 : -1];
typedef char cinematics_halo2_camera_object_check[offsetof(struct cinematics_halo2_camera_scripting, object_index) == 0x3C ? 1 : -1];
typedef char cinematics_halo2_camera_state_check[offsetof(struct cinematics_halo2_camera_scripting, state) == 0x40 ? 1 : -1];
typedef char cinematics_halo2_fade_size_check[sizeof(struct cinematics_halo2_screen_fade) == 8 ? 1 : -1];

/* ---------- globals */

float cinematics_halo2_screen_fade_color[3];
unsigned char cinematics_halo2_screen_fade_uses_scenario_color;
unsigned char cinematics_halo2_object_shadows_enabled;
float const cinematics_halo2_default_field_of_view = 1.2217305f;

static struct cinematics_halo2_camera_modes cinematics_halo2_modes;
static struct cinematics_halo2_statistics cinematics_halo2_counts;

/* ---------- private code */

/* K real_to_long: the x87's rounding, to the nearest (even on a half) */
static long cinematics_halo2_real_to_long(
	float value)
{
	return (long)lrintf(value);
}

static struct main_halo2_game_time *cinematics_halo2_time(
	void)
{
	return main_halo2_game_time();
}

static boolean cinematics_halo2_is_campaign(
	void)
{
	struct main_halo2_current_game *game = main_halo2_current_game();

	return game && game->options.game_mode == _main_halo2_game_mode_campaign_level;
}

static unsigned char *cinematics_halo2_byte(
	void *block,
	long offset)
{
	return block ? (unsigned char *)block + offset : NULL;
}

static void cinematics_halo2_set_byte(
	void *block,
	long offset,
	unsigned char value)
{
	unsigned char *byte = cinematics_halo2_byte(block, offset);

	if (byte)
		*byte = value;
}

/* K titles_clear: every slot's index and ticks NONE */
static void cinematics_halo2_titles_clear(
	struct cinematics_halo2_title *titles)
{
	memset(titles, 0xFF, CINEMATICS_HALO2_TITLE_SLOTS * sizeof(*titles));
}

/* K cutscene_subtitle_update (cutscene_state.cpp, inlined in
cutscene_update) */
static void cinematics_halo2_subtitle_update(
	struct cinematics_halo2_cutscene *state,
	struct main_halo2_game_time const *time)
{
	if (state && state->subtitle_string_handle)
	{
		state->subtitle_seconds_left -= time->seconds_per_tick;
		if (0.0f >= state->subtitle_seconds_left)
		{
			state->subtitle_string_handle = 0;
			state->subtitle_seconds_left = 0.0f;
		}
	}
}

/* K local_player_exists and the player's unit (camera_update_seat_view's
first lines) */
static long cinematics_halo2_local_player_unit(
	long local_index)
{
	unsigned char *globals = main_halo2_storage.players_globals;
	long player_index;
	unsigned char *player;

	if (!globals)
		return NONE;
	player_index = ((long *)(globals + CINEMATICS_HALO2_PLAYERS_GLOBALS_PLAYERS_BY_USER))[local_index];
	if (player_index == NONE || !main_halo2_storage.players)
		return NONE;
	player = data_halo2_datum_get_absolute(main_halo2_storage.players, player_index & 0xFFFF);
	return player ? *(long *)(player + CINEMATICS_HALO2_PLAYER_UNIT_INDEX) : NONE;
}

/* K camera_update_seat_view (@retail 0x155920) forced: the view that suits
the local player's unit. Without a unit it's first person (K
camera_choose_unit_view); a unit's seat view comes with the units */
static void cinematics_halo2_camera_update_seat_view(
	long local_index)
{
	if (cinematics_halo2_local_player_unit(local_index) != NONE)
		cinematics_halo2_counts.seat_views_waiting++;
	cinematics_halo2_modes.updates[local_index] = _cinematics_halo2_camera_update_player_look;
}

/* ---------- public code: the records */

struct cinematics_halo2_cutscene *cinematics_halo2_cutscene(
	void)
{
	return main_halo2_storage.cutscene;
}

struct cinematics_halo2_camera_scripting *cinematics_halo2_camera_scripting(
	void)
{
	return main_halo2_storage.camera_scripting;
}

struct cinematics_halo2_screen_fade *cinematics_halo2_screen_fade(
	void)
{
	return main_halo2_storage.camera_effects;
}

struct cinematics_halo2_camera_modes const *cinematics_halo2_camera_modes(
	void)
{
	return &cinematics_halo2_modes;
}

struct cinematics_halo2_statistics const *cinematics_halo2_statistics(
	void)
{
	return &cinematics_halo2_counts;
}

/* ---------- public code: the rows */

/* K camera_modes_reset (@retail 0x155380): the local cameras cleared, the
players in control, each camera in first person (the player's look) */
void cinematics_halo2_camera_modes_reset(
	void)
{
	long index;

	memset(&cinematics_halo2_modes, 0, sizeof(cinematics_halo2_modes));
	cinematics_halo2_modes.mode = _cinematics_halo2_control_player;
	cinematics_halo2_modes.reset_pending = FALSE;
	for (index = 0; index < CINEMATICS_HALO2_LOCAL_PLAYERS; index++)
		cinematics_halo2_modes.updates[index] = _cinematics_halo2_camera_update_player_look;
	memset(&cinematics_halo2_counts, 0, sizeof(cinematics_halo2_counts));
}

/* K camera_clear_map_state (@retail 0x155490): the local cameras and the
scripting switch cleared; the scripted camera's record stays */
void cinematics_halo2_camera_clear_map_state(
	void)
{
	memset(&cinematics_halo2_modes, 0, sizeof(cinematics_halo2_modes));
	cinematics_halo2_set_byte(main_halo2_storage.camera_flag, 0, FALSE);
}

/* K camera_effects_initialize (@retail 0x1538b0): the effects cleared, no
fade, black; a campaign map opens held on the scenario's color (black, or
white with its flag) until the first fade from a color */
void cinematics_halo2_camera_effects_initialize(
	void)
{
	unsigned char *effects = main_halo2_storage.camera_effects;
	struct cinematics_halo2_screen_fade *fade = (struct cinematics_halo2_screen_fade *)effects;
	struct main_halo2_game_time *time = cinematics_halo2_time();

	if (!effects)
		return;
	memset(effects, 0, CINEMATICS_HALO2_CAMERA_EFFECTS_SIZE);
	fade->ticks = NONE;
	*(long *)(effects + CINEMATICS_HALO2_CAMERA_EFFECTS_INITIALIZATION_TICK) = time ? time->game_time : 0;
	cinematics_halo2_screen_fade_uses_scenario_color = FALSE;
	memset(cinematics_halo2_screen_fade_color, 0, sizeof(cinematics_halo2_screen_fade_color));
	if (cinematics_halo2_is_campaign())
	{
		struct scenario_halo2 *scenario = scenario_halo2_get();

		if (scenario && (scenario->flags & CINEMATICS_HALO2_SCENARIO_STARTS_WHITE))
			cinematics_halo2_screen_fade_to_color(0, 1.0f, 1.0f, 1.0f);
		else
			cinematics_halo2_screen_fade_to_color(0, 0.0f, 0.0f, 0.0f);
		cinematics_halo2_screen_fade_uses_scenario_color = TRUE;
	}
}

/* K cutscene_state_reset (@retail 0x13bf60): cleared with every title slot
free; a campaign map starts with the bars full */
void cinematics_halo2_cutscene_state_reset(
	void)
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();

	if (!state)
		return;
	memset(state, 0, sizeof(*state));
	cinematics_halo2_titles_clear(state->titles);
	if (cinematics_halo2_is_campaign())
	{
		state->shows_letterbox = TRUE;
		state->letterbox_fade = 1.0f;
	}
}

/* K cutscene_state_stop (@retail 0x13bfc0): stopped at the map's end; only
the campaign keeps the bars asked for */
void cinematics_halo2_cutscene_state_stop(
	void)
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();

	if (!state)
		return;
	if (!cinematics_halo2_is_campaign())
		state->shows_letterbox = FALSE;
	state->is_playing = FALSE;
	state->requires_revert_check = FALSE;
}

/* ---------- public code: the tick */

/* K cutscene_update (@retail 0x13c680), then the end of K
game_loop_tick_update: the scripted camera's ticks down to zero and its
field of view's clock on. The bars take a second to come or go; a title's
slot frees when it has faded out */
void cinematics_halo2_tick_update(
	void)
{
	struct main_halo2_game_time *time = cinematics_halo2_time();
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();
	struct cinematics_halo2_camera_scripting *camera = cinematics_halo2_camera_scripting();

	if (!time)
		return;
	cinematics_halo2_subtitle_update(state, time);
	if (state)
	{
		struct scenario_halo2 *scenario = scenario_halo2_get();
		long title_count = scenario ? scenario->cutscene_titles.count : 0;
		long slot;

		if (state->shows_letterbox || state->letterbox_fade > 0.0f)
		{
			float fade;

			if (state->shows_letterbox)
			{
				fade = time->seconds_per_tick + state->letterbox_fade;
				state->letterbox_fade = fade;
				if (fade > 1.0f)
					fade = 1.0f;
			}
			else
			{
				fade = state->letterbox_fade - time->seconds_per_tick;
				state->letterbox_fade = fade;
				if (!(fade > 0.0f))
					fade = 0.0f;
			}
			state->letterbox_fade = fade;
		}
		for (slot = 0; slot < CINEMATICS_HALO2_TITLE_SLOTS; slot++)
		{
			struct cinematics_halo2_title *title = &state->titles[slot];
			short index = title->index;
			long pinned = index < 0 ? 0 : (index > title_count - 1 ? title_count - 1 : index);

			if (pinned == index)
			{
				unsigned char *definition = scenario ? (unsigned char *)tag_block_halo2_element(&scenario->cutscene_titles, index,
					CINEMATICS_HALO2_TITLE_DEFINITION_SIZE) : NULL;
				float duration = definition ? *(float *)(definition + CINEMATICS_HALO2_TITLE_FADE_OUT_TIME) +
					*(float *)(definition + CINEMATICS_HALO2_TITLE_FADE_OUT_START) : 0.0f;

				title->ticks++;
				if ((float)title->ticks * time->seconds_per_tick >= duration)
				{
					title->index = NONE;
					title->ticks = NONE;
				}
			}
		}
	}
	if (camera)
	{
		camera->ticks = camera->ticks - 1 < 0 ? 0 : camera->ticks - 1;
		camera->field_of_view_time += time->seconds_per_tick;
	}
}

/* ---------- public code: the cutscene */

/* K cutscene_begin (@retail 0x13bff0): the players' control and the AI's
speech off, the bars asked for, the objects' scripted animations holding
their last pose with the sound curves filtered, bloom on its cutscene
fades, the camera's view in the visibility, the looping sounds' cutscene
details allowed, no object shadows until a script asks. (Every projectile
deleted: comes with the projectiles, counted) */
void cinematics_halo2_cutscene_begin(
	void)
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();
	struct main_halo2_current_game *game = main_halo2_current_game();

	cinematics_halo2_set_byte(objects_halo2_globals.object_globals, CINEMATICS_HALO2_OBJECT_GLOBALS_FILTERS_SOUND_CURVES, TRUE);
	cinematics_halo2_set_byte(objects_halo2_globals.object_globals, CINEMATICS_HALO2_OBJECT_GLOBALS_HOLDS_FINAL_POSE, TRUE);
	cinematics_halo2_set_byte(main_halo2_storage.players_globals, CINEMATICS_HALO2_PLAYERS_GLOBALS_CONTROL_DISABLED, TRUE);
	cinematics_halo2_set_byte(main_halo2_storage.ai_globals, CINEMATICS_HALO2_AI_GLOBALS_VOCALIZATIONS_ENABLED, FALSE);
	if (state)
	{
		state->shows_letterbox = TRUE;
		state->is_playing = TRUE;
	}
	cinematics_halo2_counts.projectile_deletions_waiting++;
	cinematics_halo2_set_byte(main_halo2_storage.bloom_settings, 0, TRUE);
	if (game)
		game->includes_camera_visibility = TRUE;
	cinematics_halo2_set_byte(main_halo2_storage.looping_sound_globals, CINEMATICS_HALO2_LOOPING_SOUND_GLOBALS_CUTSCENE_LOOP_DETAILS, TRUE);
	cinematics_halo2_object_shadows_enabled = FALSE;
	cinematics_halo2_counts.cutscenes_begun++;
}

/* K cutscene_end (@retail 0x13ca80): control and speech back, the bars
fading out, the timed screen effects reset (the channels and the gamma at
1), bloom back on its gameplay fades, the scripted field of view cancelled */
void cinematics_halo2_cutscene_end(
	void)
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct cinematics_halo2_camera_scripting *camera = cinematics_halo2_camera_scripting();
	unsigned char *timed = main_halo2_storage.timed_effects;

	cinematics_halo2_set_byte(objects_halo2_globals.object_globals, CINEMATICS_HALO2_OBJECT_GLOBALS_FILTERS_SOUND_CURVES, FALSE);
	cinematics_halo2_set_byte(objects_halo2_globals.object_globals, CINEMATICS_HALO2_OBJECT_GLOBALS_HOLDS_FINAL_POSE, FALSE);
	if (game)
		game->includes_camera_visibility = FALSE;
	if (state)
		state->shows_letterbox = FALSE;
	cinematics_halo2_set_byte(main_halo2_storage.players_globals, CINEMATICS_HALO2_PLAYERS_GLOBALS_CONTROL_DISABLED, FALSE);
	cinematics_halo2_set_byte(main_halo2_storage.ai_globals, CINEMATICS_HALO2_AI_GLOBALS_VOCALIZATIONS_ENABLED, TRUE);
	if (state)
		state->is_playing = FALSE;
	if (timed)
	{
		long i;

		memset(timed, 0, CINEMATICS_HALO2_TIMED_EFFECTS_SIZE);
		for (i = 0; i < 4; i++)
			((float *)(timed + CINEMATICS_HALO2_TIMED_EFFECTS_CHANNEL_SCALES))[i] = 1.0f;
		*(float *)(timed + CINEMATICS_HALO2_TIMED_EFFECTS_SCREEN_GAMMA) = 1.0f;
		*(float *)(timed + CINEMATICS_HALO2_TIMED_EFFECTS_NEAR_CLIP) = 0.0f;
	}
	cinematics_halo2_set_byte(main_halo2_storage.bloom_settings, 0, FALSE);
	if (camera)
	{
		camera->field_of_view_time = 0.0f;
		camera->field_of_view_duration = 0.0f;
		camera->field_of_view_start = 0.0f;
		camera->field_of_view_target = 0.0f;
	}
	cinematics_halo2_object_shadows_enabled = FALSE;
	cinematics_halo2_counts.cutscenes_ended++;
}

/* K cutscene_is_playing (@retail 0x13cb40) */
boolean cinematics_halo2_cutscene_is_playing(
	void)
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();

	return state ? state->is_playing : FALSE;
}

/* K cutscene_title_show (@retail 0x13c1e0): the first free slot, its ticks
minus the delay; dropped with all four busy */
void cinematics_halo2_title_show(
	short title_index,
	float delay_seconds)
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();
	struct main_halo2_game_time *time = cinematics_halo2_time();
	short slot;

	if (!state || !time)
		return;
	for (slot = 0; slot < CINEMATICS_HALO2_TITLE_SLOTS; slot++)
	{
		if (state->titles[slot].index == NONE)
			break;
	}
	if (slot < CINEMATICS_HALO2_TITLE_SLOTS)
	{
		state->titles[slot].index = title_index;
		state->titles[slot].ticks = (short)-cinematics_halo2_real_to_long((float)time->ticks_per_second * delay_seconds);
		cinematics_halo2_counts.titles_shown++;
	}
	else
	{
		cinematics_halo2_counts.titles_dropped++;
	}
}

/* ---------- public code: the screen's fade */

/* K screen_fade_from_color (@retail 0x154220): from the color over the
duration; the scenario's color no longer holds */
void cinematics_halo2_screen_fade_from_color(
	float red,
	short duration,
	float green,
	float blue)
{
	struct main_halo2_game_time *time = cinematics_halo2_time();
	struct cinematics_halo2_screen_fade *fade = cinematics_halo2_screen_fade();
	float scaled;

	cinematics_halo2_screen_fade_color[0] = red;
	cinematics_halo2_screen_fade_color[1] = green;
	cinematics_halo2_screen_fade_color[2] = blue;
	if (!time || !fade)
		return;
	scaled = (float)duration * CINEMATICS_HALO2_SECONDS_PER_THIRTIETH;
	scaled = scaled * (float)time->ticks_per_second;
	fade->ticks = (short)cinematics_halo2_real_to_long(scaled);
	fade->holds_color = FALSE;
	fade->start_time = time->game_time;
	cinematics_halo2_screen_fade_uses_scenario_color = FALSE;
	cinematics_halo2_counts.fades++;
}

/* K screen_fade_to_color (@retail 0x1542a0), and the scripts' inlined
screen_fade_to_color_start (hs_game_evaluators.cpp): to the color and held */
void cinematics_halo2_screen_fade_to_color(
	short duration,
	float red,
	float green,
	float blue)
{
	struct main_halo2_game_time *time = cinematics_halo2_time();
	struct cinematics_halo2_screen_fade *fade = cinematics_halo2_screen_fade();
	float scaled;

	cinematics_halo2_screen_fade_color[0] = red;
	cinematics_halo2_screen_fade_color[1] = green;
	cinematics_halo2_screen_fade_color[2] = blue;
	if (!time || !fade)
		return;
	scaled = (float)duration * CINEMATICS_HALO2_SECONDS_PER_THIRTIETH;
	scaled = scaled * (float)time->ticks_per_second;
	fade->ticks = (short)cinematics_halo2_real_to_long(scaled);
	fade->holds_color = TRUE;
	fade->start_time = time->game_time;
	cinematics_halo2_counts.fades++;
}

/* ---------- public code: the scripted camera */

/* K camera_scripting_set_enabled (@retail 0x155a30): every local camera to
the script, or back to its player's view; either way a new command for the
scripted camera */
void cinematics_halo2_camera_set_enabled(
	unsigned char is_enabled)
{
	struct cinematics_halo2_camera_scripting *camera = cinematics_halo2_camera_scripting();
	long index;

	cinematics_halo2_set_byte(main_halo2_storage.camera_flag, 0, is_enabled);
	for (index = 0; index < CINEMATICS_HALO2_LOCAL_PLAYERS; index++)
	{
		if (is_enabled)
			cinematics_halo2_modes.updates[index] = _cinematics_halo2_camera_update_scripted;
		else
			cinematics_halo2_camera_update_seat_view(index);
		if (camera)
		{
			camera->is_enabled = is_enabled;
			camera->has_new_command = TRUE;
		}
	}
	cinematics_halo2_counts.camera_control_changes++;
}

/* K field_of_view_current (camera_scripting_view.cpp): the angle along
its change in a playing cutscene; the default otherwise, or with no
target */
float cinematics_halo2_camera_field_of_view(
	void)
{
	struct cinematics_halo2_camera_scripting *camera = cinematics_halo2_camera_scripting();
	float current = cinematics_halo2_default_field_of_view;

	if (camera && cinematics_halo2_cutscene_is_playing() && camera->field_of_view_target != 0.0f)
	{
		if (camera->field_of_view_time >= camera->field_of_view_duration)
		{
			current = camera->field_of_view_target;
		}
		else
		{
			float fraction = camera->field_of_view_time / camera->field_of_view_duration;

			fraction = fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction);
			current = (camera->field_of_view_target - camera->field_of_view_start) * fraction + camera->field_of_view_start;
		}
	}
	return current;
}

/* K camera_scripting_set_field_of_view (@retail 0x16c740): from the angle
now to the new one in degrees over thirtieths of a second; an angle outside
1 to 110 degrees (or not a number) restores the default */
void cinematics_halo2_camera_set_field_of_view(
	float degrees,
	short ticks)
{
	struct cinematics_halo2_camera_scripting *camera = cinematics_halo2_camera_scripting();
	float current, target;

	if (!camera)
		return;
	if (camera->field_of_view_start == 0.0f)
		camera->field_of_view_start = cinematics_halo2_default_field_of_view;
	current = cinematics_halo2_camera_field_of_view();
	camera->field_of_view_start = current;
	camera->field_of_view_duration = (float)ticks * CINEMATICS_HALO2_SECONDS_PER_THIRTIETH;
	target = degrees * CINEMATICS_HALO2_RADIANS_PER_DEGREE;
	camera->field_of_view_target = target;
	camera->field_of_view_time = 0.0f;
	if (!(isfinite(target) && target >= CINEMATICS_HALO2_MINIMUM_FIELD_OF_VIEW && target <= CINEMATICS_HALO2_MAXIMUM_FIELD_OF_VIEW))
	{
		camera->field_of_view_time = 0.0f;
		camera->field_of_view_duration = 0.0f;
		camera->field_of_view_start = 0.0f;
		camera->field_of_view_target = 0.0f;
	}
}

/* ---------- public code: the log */

void cinematics_halo2_log_state(
	void (*log_line)(char const *format, ...))
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();
	struct cinematics_halo2_camera_scripting *camera = cinematics_halo2_camera_scripting();
	struct cinematics_halo2_screen_fade *fade = cinematics_halo2_screen_fade();
	struct cinematics_halo2_statistics const *counts = &cinematics_halo2_counts;

	if (!state || !camera || !fade)
		return;
	log_line("halo2 cinematics: cutscene %s, letterbox %s fade %.4f, revert %s, revert check %s, titles %d %d %d %d, "
		"subtitle %08lx", state->is_playing ? "playing" : "stopped", state->shows_letterbox ? "on" : "off",
		state->letterbox_fade, state->allows_player_revert ? "allowed" : "blocked", state->requires_revert_check ? "on" : "off",
		state->titles[0].index, state->titles[1].index, state->titles[2].index, state->titles[3].index,
		(unsigned long)state->subtitle_string_handle);
	log_line("halo2 cinematics: fade %s %d ticks from %ld, color %.3f %.3f %.3f%s", fade->holds_color ? "to" : "from",
		fade->ticks, fade->start_time, cinematics_halo2_screen_fade_color[0], cinematics_halo2_screen_fade_color[1],
		cinematics_halo2_screen_fade_color[2], cinematics_halo2_screen_fade_uses_scenario_color ? " (the scenario's)" : "");
	log_line("halo2 cinematics: camera %s, mode %d, ticks %ld, field of view %.4f, local cameras %ld %ld %ld %ld",
		camera->is_enabled ? "scripted" : "players'", camera->mode, camera->ticks, cinematics_halo2_camera_field_of_view(),
		cinematics_halo2_modes.updates[0], cinematics_halo2_modes.updates[1], cinematics_halo2_modes.updates[2],
		cinematics_halo2_modes.updates[3]);
	log_line("halo2 cinematics: %ld begun, %ld ended, %ld titles (%ld dropped), %ld fades, %ld camera changes; waiting: "
		"%ld projectile deletions, %ld seat views", counts->cutscenes_begun, counts->cutscenes_ended, counts->titles_shown,
		counts->titles_dropped, counts->fades, counts->camera_control_changes, counts->projectile_deletions_waiting,
		counts->seat_views_waiting);
}

#endif
