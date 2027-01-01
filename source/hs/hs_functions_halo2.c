/*
HS_FUNCTIONS_HALO2.C

Halo 2's script functions over the game's systems (docs/halo2-engine.md
"Scripts"): the players' (their units as a list, where the first one
looks, the switches over their control), the game's, and the cinematics'
(the cutscene, the titles, the screen's fade, the scripted camera's
control: cinematics_halo2.c). hs_runtime_halo2.c binds them by the name of
Kirk's evaluator each one is; every other slot stays its counted "not yet"
stub until its system comes.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/scripts/hs_game_evaluators.cpp, K/src/players/player_control_view.cpp,
K/include/players/player_datum.h, player_lifecycle.h, K/include/main/
globals.h (s_player_control_globals_view), main_messages.h
(local_player_first_index).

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
#include "hs/hs_runtime_halo2.h"
#include "hs/cinematics_halo2.h"
#include "sound/sound_halo2.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K s_player_datum (player_datum.h) */
	HS_HALO2_PLAYER_UNIT_INDEX = 0x2C,
	/* K s_players_globals (player_lifecycle.h) */
	HS_HALO2_PLAYERS_CONTROL_DISABLED = 0x6,
	HS_HALO2_PLAYERS_ALLOWS_LOOK_ONLY = 0x7,
	HS_HALO2_PLAYERS_BY_USER = 0xC,
	HS_HALO2_LOCAL_PLAYER_LIMIT = 4,
	/* K s_player_control_globals_view (globals.h) */
	HS_HALO2_PLAYER_CONTROL_ACTION_MASK = 0x4,
	HS_HALO2_PLAYER_CONTROL_SUPPRESSION_MASK = 0x8,
	HS_HALO2_PLAYER_CONTROL_INPUT_LOCK_MASK = 0xC,
	HS_HALO2_PLAYER_CONTROL_LOOK_RESTRICTIONS = 0x10,
	/* the action and lock bits (hs_game_evaluators.cpp) */
	_hs_halo2_script_turn_left_bit = 12,
	_hs_halo2_script_turn_right_bit = 13,
	_hs_halo2_script_force_look_up_bit = 21,
	_hs_halo2_script_force_look_down_bit = 22,
	_hs_halo2_player_look_disabled_bit = 0,
};

/* K g_player_look_pitch_threshold (globals.cpp): 15 degrees */
#define HS_HALO2_PLAYER_LOOK_TEST_PITCH 0.2617994f
/* K k_script_ticks_per_second */
#define HS_HALO2_SCRIPT_TICKS_PER_SECOND 30.0f

/* ---------- globals */

static struct hs_halo2_function_statistics hs_halo2_function_counts;

/* ---------- private code: the players */

static unsigned long *hs_halo2_player_control_mask(
	long offset)
{
	unsigned char *globals = main_halo2_storage.player_control;

	return globals ? (unsigned long *)(globals + offset) : NULL;
}

static unsigned char *hs_halo2_players_byte(
	long offset)
{
	unsigned char *globals = main_halo2_storage.players_globals;

	return globals ? globals + offset : NULL;
}

static long hs_halo2_player_unit(
	long player_index)
{
	unsigned char *player = player_index != NONE && main_halo2_storage.players ?
		data_halo2_datum_get_absolute(main_halo2_storage.players, player_index & 0xFFFF) : NULL;

	return player ? *(long *)(player + HS_HALO2_PLAYER_UNIT_INDEX) : NONE;
}

/* K object_list_from_players (@retail 0x29f480): a list of the players'
units, the last player's first, those without a unit skipped. (K's port
puts the two script slots first with more than two campaign players: a PC
addition, not the Xbox's) */
static long hs_halo2_object_list_from_players(
	void)
{
	struct data_halo2_array *players = main_halo2_storage.players;
	long list_index = hs_halo2_object_list_create();
	long player_index;

	if (list_index == NONE || !players || !players->valid)
		return list_index;
	for (player_index = data_halo2_next_index(players, NONE); player_index != NONE;
		player_index = data_halo2_next_index(players, player_index))
	{
		long unit_index = hs_halo2_player_unit(player_index);

		if (unit_index != NONE)
			hs_halo2_object_list_prepend(list_index, unit_index);
	}
	return list_index;
}

static boolean hs_halo2_object_is_unit(
	long object_index)
{
	struct object_halo2_header *header = object_index != NONE ? object_halo2_header_get(object_index) : NULL;

	return header && (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK) != 0;
}

/* K unit_can_see_object (@retail 0x29f7a0): the unit faces the target
(a unit's head marker, else the bounds' center) within the angle. The test
(K unit_is_facing_point) comes with the units: counted, false */
static boolean hs_halo2_unit_can_see_object(
	long object_index,
	long unit_index,
	float degrees)
{
	(void)unit_index;
	(void)degrees;
	if (object_index == NONE)
		return FALSE;
	hs_halo2_function_counts.units_facing_waiting++;
	return FALSE;
}

/* K object_list_can_see_object (@retail 0x29f850): any of the list's
units; an empty list or no object gives false */
static boolean hs_halo2_object_list_can_see_object(
	long list_index,
	long object_index,
	float degrees)
{
	long reference_index;
	long unit_index;

	for (unit_index = hs_halo2_object_list_first(list_index, &reference_index); unit_index != NONE;
		unit_index = hs_halo2_object_list_next(&reference_index))
	{
		if (hs_halo2_object_is_unit(unit_index) && hs_halo2_unit_can_see_object(object_index, unit_index, degrees))
			return TRUE;
	}
	return FALSE;
}

/* K local_player_first_index (main_messages.h): the first local user with
a player, or NONE */
static long hs_halo2_local_player_first_index(
	void)
{
	unsigned char *globals = main_halo2_storage.players_globals;
	long i;

	if (!globals)
		return NONE;
	for (i = 0; i < HS_HALO2_LOCAL_PLAYER_LIMIT; i++)
	{
		if (((long *)(globals + HS_HALO2_PLAYERS_BY_USER))[i] != NONE)
			return i;
	}
	return NONE;
}

/* K player_control_get_look_pitch (@retail 0x187f30): the first local
player's unit's look pitch above the horizon, 0 without a player or unit.
The unit's look vector comes with the units: counted, 0 */
static float hs_halo2_player_control_get_look_pitch(
	void)
{
	long local_player_index = hs_halo2_local_player_first_index();

	if (local_player_index != NONE)
	{
		long player_index = ((long *)(hs_halo2_players_byte(HS_HALO2_PLAYERS_BY_USER)))[local_player_index];

		if (player_index != NONE && hs_halo2_player_unit(player_index) != NONE)
			hs_halo2_function_counts.unit_look_waiting++;
	}
	return 0.0f;
}

/* ---------- private code: the evaluators */

static void hs_halo2_return_boolean(
	long thread_index,
	boolean value)
{
	hs_halo2_thread_return_value(thread_index, value ? TRUE : FALSE);
}

/* K hs_evaluate_player_units (@retail 0x2a0d10) [28] */
static void hs_halo2_evaluate_player_units(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	hs_halo2_thread_return_value(thread_index, hs_halo2_object_list_from_players());
}

/* K hs_units_can_see_object (@retail 0x2a2760) [112] */
static void hs_halo2_evaluate_can_see_object(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
		hs_halo2_return_boolean(thread_index,
			hs_halo2_object_list_can_see_object(arguments[0].long_integer, arguments[1].long_integer, arguments[2].real));
}

/* K hs_players_enable_control (@retail 0x2a8ee0) [474] */
static void hs_halo2_evaluate_players_enable_control(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		unsigned char *control_disabled = hs_halo2_players_byte(HS_HALO2_PLAYERS_CONTROL_DISABLED);

		if (control_disabled)
			*control_disabled = !arguments[0].boolean;
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_players_allow_look_only (@retail 0x2a8f30) [475] */
static void hs_halo2_evaluate_players_allow_look_only(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		unsigned char *allows_look_only = hs_halo2_players_byte(HS_HALO2_PLAYERS_ALLOWS_LOOK_ONLY);

		if (allows_look_only)
			*allows_look_only = arguments[0].boolean;
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_player_enable_look (@retail 0x2a8fc0) [478]: the setting asked for
is the result */
static void hs_halo2_evaluate_player_enable_look(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		unsigned long *flags = hs_halo2_player_control_mask(HS_HALO2_PLAYER_CONTROL_LOOK_RESTRICTIONS);
		boolean enabled = arguments[0].boolean != 0;

		if (flags)
		{
			if (enabled)
				*flags &= ~(1UL << _hs_halo2_player_look_disabled_bit);
			else
				*flags |= 1UL << _hs_halo2_player_look_disabled_bit;
		}
		hs_halo2_return_boolean(thread_index, enabled);
	}
}

/* K hs_player_reset_actions (@retail 0x2a9020) [479]: the action history
and the suppression cleared; the locks stay */
static void hs_halo2_evaluate_player_reset_actions(
	short function_index,
	long thread_index,
	boolean initialize)
{
	unsigned long *action = hs_halo2_player_control_mask(HS_HALO2_PLAYER_CONTROL_ACTION_MASK);
	unsigned long *suppression = hs_halo2_player_control_mask(HS_HALO2_PLAYER_CONTROL_SUPPRESSION_MASK);

	(void)function_index;
	(void)initialize;
	if (action)
		*action = 0;
	if (suppression)
		*suppression = 0;
	hs_halo2_thread_return_value(thread_index, 0);
}

/* K hs_player_is_looking_up (@retail 0x2a9400) [499] and
hs_player_is_looking_down (@retail 0x2a9430) [500] */
static void hs_halo2_evaluate_player_looking_up(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	hs_halo2_return_boolean(thread_index, hs_halo2_player_control_get_look_pitch() >= HS_HALO2_PLAYER_LOOK_TEST_PITCH);
}

static void hs_halo2_evaluate_player_looking_down(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	hs_halo2_return_boolean(thread_index, -hs_halo2_player_control_get_look_pitch() >= HS_HALO2_PLAYER_LOOK_TEST_PITCH);
}

/* K hs_player_force_look_up (@retail 0x2a9470) [501] and
hs_player_force_look_down (@retail 0x2a94b0) [502]: both turns locked, the
pitch's sign forced */
static void hs_halo2_player_force_look(
	long thread_index,
	long bit)
{
	unsigned long *locks = hs_halo2_player_control_mask(HS_HALO2_PLAYER_CONTROL_INPUT_LOCK_MASK);
	unsigned long *action = hs_halo2_player_control_mask(HS_HALO2_PLAYER_CONTROL_ACTION_MASK);

	if (locks)
		*locks |= (1UL << _hs_halo2_script_turn_left_bit) | (1UL << _hs_halo2_script_turn_right_bit);
	if (action)
		*action |= 1UL << bit;
	hs_halo2_thread_return_value(thread_index, 0);
}

static void hs_halo2_evaluate_player_force_look_up(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	hs_halo2_player_force_look(thread_index, _hs_halo2_script_force_look_up_bit);
}

static void hs_halo2_evaluate_player_force_look_down(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	hs_halo2_player_force_look(thread_index, _hs_halo2_script_force_look_down_bit);
}

/* K hs_game_is_campaign_shared (@retail 0x2a9a30) [569]: a cooperative
campaign (K s_current_game::is_cooperative, the options' byte 0x12C) */
static void hs_halo2_evaluate_game_is_campaign_shared(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct main_halo2_current_game *game = main_halo2_current_game();

	(void)function_index;
	(void)initialize;
	hs_halo2_return_boolean(thread_index,
		game && game->options.game_mode == _main_halo2_game_mode_campaign_level && game->options.rest[0] != 0);
}

/* K hs_game_get_script_flag (@retail 0x2a9a70) [570] */
static void hs_halo2_evaluate_game_get_script_flag(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct main_halo2_current_game *game = main_halo2_current_game();

	(void)function_index;
	(void)initialize;
	hs_halo2_return_boolean(thread_index, game && game->options.script_flag_570);
}

/* ---------- private code: the cinematics' evaluators */

/* K hs_camera_set_control (@retail 0x2a8970) [449] */
static void hs_halo2_evaluate_camera_set_control(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		cinematics_halo2_camera_set_enabled(arguments[0].boolean);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_camera_use_first_person (@retail 0x2a8b80) [456]: through the
unit's eyes; NONE leaves the camera */
static void hs_halo2_evaluate_camera_first_person(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		struct cinematics_halo2_camera_scripting *camera = cinematics_halo2_camera_scripting();
		long unit_index = arguments[0].long_integer;

		if (unit_index != NONE && camera)
		{
			camera->mode = _cinematics_halo2_camera_first_person;
			camera->has_new_command = TRUE;
			camera->object_index = unit_index;
		}
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_evaluate_camera_duration (@retail 0x2a8bd0) [459]: the point
transition's or animation's time left, in thirtieths */
static void hs_halo2_evaluate_camera_duration(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct cinematics_halo2_camera_scripting *camera = cinematics_halo2_camera_scripting();
	struct main_halo2_game_time *time = main_halo2_game_time();
	float ticks = camera && time ? (float)camera->ticks * time->seconds_per_tick * HS_HALO2_SCRIPT_TICKS_PER_SECOND : 0.0f;

	(void)function_index;
	(void)initialize;
	hs_halo2_thread_return_value(thread_index, (short)lrintf(ticks));
}

/* K hs_camera_set_view_angle (@retail 0x2a8c20) [460] */
static void hs_halo2_evaluate_camera_view_angle(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		cinematics_halo2_camera_set_field_of_view(arguments[0].real, arguments[1].short_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_screen_fade_from_color (@retail 0x2a9640) [552] and
hs_screen_fade_to_color (@retail 0x2a9690) [553]: red, green, blue, then
thirtieths */
static void hs_halo2_evaluate_fade_from_color(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		cinematics_halo2_screen_fade_from_color(arguments[0].real, arguments[3].short_integer, arguments[1].real, arguments[2].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

static void hs_halo2_evaluate_fade_to_color(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		cinematics_halo2_screen_fade_to_color(arguments[3].short_integer, arguments[0].real, arguments[1].real, arguments[2].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_cutscene_begin (@retail 0x2a9740) [554], hs_cutscene_end
(@retail 0x2a9760) [555] */
static void hs_halo2_evaluate_cutscene_begin(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	cinematics_halo2_cutscene_begin();
	hs_halo2_thread_return_value(thread_index, 0);
}

static void hs_halo2_evaluate_cutscene_end(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	cinematics_halo2_cutscene_end();
	hs_halo2_thread_return_value(thread_index, 0);
}

/* K hs_cutscene_allow_revert (@retail 0x2a9780) [556],
hs_cutscene_block_revert (@retail 0x2a97a0) [557],
hs_cutscene_require_revert_check (@retail 0x2ac3e0) [881] */
static void hs_halo2_evaluate_cutscene_allow_revert(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();

	(void)function_index;
	(void)initialize;
	if (state)
		state->allows_player_revert = TRUE;
	hs_halo2_thread_return_value(thread_index, 0);
}

static void hs_halo2_evaluate_cutscene_block_revert(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();

	(void)function_index;
	(void)initialize;
	if (state)
		state->allows_player_revert = FALSE;
	hs_halo2_thread_return_value(thread_index, 0);
}

static void hs_halo2_evaluate_cutscene_revert_check(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();

	(void)function_index;
	(void)initialize;
	if (state)
		state->requires_revert_check = TRUE;
	hs_halo2_thread_return_value(thread_index, 0);
}

/* K hs_cutscene_set_letterbox (@retail 0x2a97c0) [558]: the bars fade;
hs_cutscene_snap_letterbox (@retail 0x2a9810) [559]: at once */
static void hs_halo2_evaluate_cutscene_set_letterbox(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();

		if (state)
			state->shows_letterbox = arguments[0].boolean;
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

static void hs_halo2_evaluate_cutscene_snap_letterbox(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();
		unsigned char show_letterbox = arguments[0].boolean;

		if (state)
		{
			state->shows_letterbox = show_letterbox;
			state->letterbox_fade = show_letterbox ? 1.0f : 0.0f;
		}
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_cutscene_show_title (@retail 0x2a9870) [560]: now;
hs_cutscene_schedule_title (@retail 0x2a98c0) [561]: after seconds */
static void hs_halo2_evaluate_cutscene_show_title(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		cinematics_halo2_title_show(arguments[0].short_integer, 0.0f);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

static void hs_halo2_evaluate_cutscene_schedule_title(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		cinematics_halo2_title_show(arguments[0].short_integer, arguments[1].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_cutscene_skip_object_placement (@retail 0x2a9910) [562] */
static void hs_halo2_evaluate_cutscene_skip_placement(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		struct cinematics_halo2_cutscene *state = cinematics_halo2_cutscene();

		if (state)
			state->skips_object_placement = arguments[0].boolean;
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* ---------- private code: the sounds (K hs_game_evaluators.cpp) */

/* K k_script_ticks_per_second */
#define HS_HALO2_SCRIPT_TICKS_PER_SECOND 30.0f

/* K hs_sound_request_first_chunk (@retail 0x2a9d70) [595]: sound_preload */
static void hs_halo2_evaluate_sound_preload(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		sound_halo2_request_first_chunk(arguments[0].long_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_sound_play_impulse (@retail 0x2a9e00) [597]: sound_impulse_start,
the sound once on the object (or nowhere) at the scale */
static void hs_halo2_evaluate_sound_play_impulse(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		sound_halo2_impulse_play(arguments[0].long_integer, arguments[1].long_integer, arguments[2].real, 0.0f, 0.0f, NONE);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_sound_play_with_gains (@retail 0x2a9e60) [598]: the gains in
decibels, which playback ignores as K's */
static void hs_halo2_evaluate_sound_play_with_gains(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		real second = sound_halo2_gain_to_decibels(arguments[4].real);
		real first = sound_halo2_gain_to_decibels(arguments[3].real);

		sound_halo2_impulse_play(arguments[0].long_integer, arguments[1].long_integer, arguments[2].real, first, second, NONE);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_sound_play_labeled_impulse (@retail 0x2a9ed0) [599] */
static void hs_halo2_evaluate_sound_play_labeled(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		sound_halo2_impulse_play(arguments[0].long_integer, arguments[1].long_integer, arguments[2].real, 0.0f, 0.0f,
			arguments[3].long_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_sound_time_left (@retail 0x2a9f30) [600]: thirtieths of a second */
static void hs_halo2_evaluate_sound_time_left(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
		hs_halo2_thread_return_value(thread_index, sound_halo2_impulse_tag_time_left(arguments[0].long_integer));
}

/* K hs_sound_interval_remaining (@retail 0x2a9f70) [601]: the ticks left
of the script's own length, in script ticks */
static void hs_halo2_evaluate_sound_interval_remaining(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		struct main_halo2_game_time *game_time = main_halo2_game_time();
		long ticks = sound_halo2_impulse_remaining_ticks(arguments[0].long_integer, arguments[1].long_integer);
		real seconds_per_tick = game_time ? game_time->seconds_per_tick : 1.0f / 30.0f;

		hs_halo2_thread_return_value(thread_index, (long)floor((real)ticks * seconds_per_tick *
			HS_HALO2_SCRIPT_TICKS_PER_SECOND + 0.5f));
	}
}

/* K hs_sound_permutation_time_left (@retail 0x2a9fe0) [602] */
static void hs_halo2_evaluate_sound_permutation_time_left(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
		hs_halo2_thread_return_value(thread_index, sound_halo2_impulse_permutation_time_left(arguments[0].long_integer));
}

/* K hs_sound_end_tagged (@retail 0x2aa020) [603]: sound_impulse_stop */
static void hs_halo2_evaluate_sound_end_tagged(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		sound_halo2_impulse_fade_and_release(arguments[0].long_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_looping_sound_start (@retail 0x2aa0f0) [606]: looping_sound_start */
static void hs_halo2_evaluate_looping_sound_start(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		looping_sounds_halo2_start_by_tag(arguments[0].long_integer, arguments[1].long_integer, arguments[2].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_looping_sound_request_normal_loop_end (@retail 0x2aa140) [607]:
looping_sound_stop */
static void hs_halo2_evaluate_looping_sound_stop(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		looping_sounds_halo2_stop_by_tag(arguments[0].long_integer, FALSE);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_looping_sound_stop_quickly (@retail 0x2aa180) [608]: looping_sound_fadeout */
static void hs_halo2_evaluate_looping_sound_stop_quickly(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		looping_sounds_halo2_stop_by_tag(arguments[0].long_integer, TRUE);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K sound_classes_fade_script_ticks: the time in script ticks */
static void hs_halo2_sound_classes_fade(
	unsigned long name_address,
	real target_decibels,
	short ticks)
{
	char const *name = xbox_pointer((unsigned int)name_address);

	sound_halo2_classes_fade_by_name(name ? name : "", target_decibels, (real)ticks / HS_HALO2_SCRIPT_TICKS_PER_SECOND);
}

/* K hs_sound_class_fade_gain (@retail 0x2aa2c0) [615]: sound_class_set_gain,
a linear gain */
static void hs_halo2_evaluate_sound_class_gain(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		hs_halo2_sound_classes_fade(arguments[0].bits, sound_halo2_gain_to_decibels(arguments[1].real), arguments[2].short_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_sound_class_fade_decibels (@retail 0x2aa330) [616] */
static void hs_halo2_evaluate_sound_class_decibels(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		hs_halo2_sound_classes_fade(arguments[0].bits, arguments[1].real, arguments[2].short_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_sound_class_set_ducking (@retail 0x2aa3a0) [617] */
static void hs_halo2_evaluate_sound_class_ducking(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		char const *name = xbox_pointer((unsigned int)arguments[0].bits);

		sound_halo2_classes_set_ducking(name ? name : "", arguments[1].boolean);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* ---------- public code */

struct hs_halo2_evaluator_name const hs_halo2_game_evaluators[] =
{
	/* the players */
	{ "hs_evaluate_player_units", hs_halo2_evaluate_player_units },
	{ "hs_units_can_see_object", hs_halo2_evaluate_can_see_object },
	{ "hs_players_enable_control", hs_halo2_evaluate_players_enable_control },
	{ "hs_players_allow_look_only", hs_halo2_evaluate_players_allow_look_only },
	{ "hs_player_enable_look", hs_halo2_evaluate_player_enable_look },
	{ "hs_player_reset_actions", hs_halo2_evaluate_player_reset_actions },
	{ "hs_player_is_looking_up", hs_halo2_evaluate_player_looking_up },
	{ "hs_player_is_looking_down", hs_halo2_evaluate_player_looking_down },
	{ "hs_player_force_look_up", hs_halo2_evaluate_player_force_look_up },
	{ "hs_player_force_look_down", hs_halo2_evaluate_player_force_look_down },
	/* the game */
	{ "hs_game_is_campaign_shared", hs_halo2_evaluate_game_is_campaign_shared },
	{ "hs_game_get_script_flag", hs_halo2_evaluate_game_get_script_flag },
	/* the cinematics */
	{ "hs_camera_set_control", hs_halo2_evaluate_camera_set_control },
	{ "hs_camera_use_first_person", hs_halo2_evaluate_camera_first_person },
	{ "hs_evaluate_camera_duration", hs_halo2_evaluate_camera_duration },
	{ "hs_camera_set_view_angle", hs_halo2_evaluate_camera_view_angle },
	{ "hs_screen_fade_from_color", hs_halo2_evaluate_fade_from_color },
	{ "hs_screen_fade_to_color", hs_halo2_evaluate_fade_to_color },
	{ "hs_cutscene_begin", hs_halo2_evaluate_cutscene_begin },
	{ "hs_cutscene_end", hs_halo2_evaluate_cutscene_end },
	{ "hs_cutscene_allow_revert", hs_halo2_evaluate_cutscene_allow_revert },
	{ "hs_cutscene_block_revert", hs_halo2_evaluate_cutscene_block_revert },
	{ "hs_cutscene_set_letterbox", hs_halo2_evaluate_cutscene_set_letterbox },
	{ "hs_cutscene_snap_letterbox", hs_halo2_evaluate_cutscene_snap_letterbox },
	{ "hs_cutscene_show_title", hs_halo2_evaluate_cutscene_show_title },
	{ "hs_cutscene_schedule_title", hs_halo2_evaluate_cutscene_schedule_title },
	{ "hs_cutscene_skip_object_placement", hs_halo2_evaluate_cutscene_skip_placement },
	{ "hs_cutscene_require_revert_check", hs_halo2_evaluate_cutscene_revert_check },
	/* the sounds */
	{ "hs_sound_request_first_chunk", hs_halo2_evaluate_sound_preload },
	{ "hs_sound_play_impulse", hs_halo2_evaluate_sound_play_impulse },
	{ "hs_sound_play_with_gains", hs_halo2_evaluate_sound_play_with_gains },
	{ "hs_sound_play_labeled_impulse", hs_halo2_evaluate_sound_play_labeled },
	{ "hs_sound_time_left", hs_halo2_evaluate_sound_time_left },
	{ "hs_sound_interval_remaining", hs_halo2_evaluate_sound_interval_remaining },
	{ "hs_sound_permutation_time_left", hs_halo2_evaluate_sound_permutation_time_left },
	{ "hs_sound_end_tagged", hs_halo2_evaluate_sound_end_tagged },
	{ "hs_looping_sound_start", hs_halo2_evaluate_looping_sound_start },
	{ "hs_looping_sound_request_normal_loop_end", hs_halo2_evaluate_looping_sound_stop },
	{ "hs_looping_sound_stop_quickly", hs_halo2_evaluate_looping_sound_stop_quickly },
	{ "hs_sound_class_fade_gain", hs_halo2_evaluate_sound_class_gain },
	{ "hs_sound_class_fade_decibels", hs_halo2_evaluate_sound_class_decibels },
	{ "hs_sound_class_set_ducking", hs_halo2_evaluate_sound_class_ducking },
};

long const hs_halo2_game_evaluator_count = (long)NUMBEROF(hs_halo2_game_evaluators);

struct hs_halo2_function_statistics const *hs_halo2_function_statistics(
	void)
{
	return &hs_halo2_function_counts;
}

void hs_halo2_functions_reset(
	void)
{
	memset(&hs_halo2_function_counts, 0, sizeof(hs_halo2_function_counts));
}

#endif
