/*
PLAYER_CONTROL_INPUT_HALO2.C

Halo 2's live input (player_control_input_halo2.h). The stick's turn is
Kirk's (K player_control_read_gamepad @retail 0x185be0: the base rates,
the globals tag's response curve and hold ramps, the diagonal scale); the
mouse's turn is added after it, where K player_control_build_action
(@retail 0x186ab0) adds its port's mouse look; the view is turned and its
pitch held in its limits as K player_control_apply_look_delta turns it.
The buttons follow K's mapping of the Xbox's default layout onto the
unit's action bits.

(Ours) the devices: the keyboard and mouse through Halo 1's bindings
(halo_keyboard_actions: controls.* in config.toml) and mouse look
(halo_linux_mouse_look: input.mouse_sensitivity, input.invert_mouse), the
controller through the platform's first pad (input_get_gamepad_state, the
same XInput read Halo 1 uses). Not here yet: aim assist (K
player_find_aim_target), zoom and weapon cycling requests (they need
their halves in player_control_halo2_build_action), dual wield's offhand
trigger, the seat's turn rates and the stun penalty, the profile's stick
sensitivity and invert (the defaults until Halo 2's profile settings
come over).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/player_control_input_halo2.h"
#include "game/players_halo2.h"
#include "units/bipeds_halo2.h"
#include "input/input.h"
#include "halo_keyboard.h" /* port: port/linux/include/halo_keyboard.h */
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/globals_definitions_halo2.h"

#include <math.h>
#include <string.h>

int halo_linux_mouse_look(short gamepad_index, float *yaw, float *pitch); /* port: xinput_sdl.c */

/* ---------- constants */

/* K input_gamepad_preferences.cpp (@retail 0x218420): a new profile's
look sensitivity, degrees a second at full deflection */
#define PLAYER_CONTROL_INPUT_HALO2_YAW_DEGREES 120.0f
#define PLAYER_CONTROL_INPUT_HALO2_PITCH_DEGREES 60.0f
/* K player_control_gamepad_input.cpp */
#define PLAYER_CONTROL_INPUT_HALO2_DIAGONAL_THRESHOLD 0.1f
#define PLAYER_CONTROL_INPUT_HALO2_CROUCH_STICK_SQUARED 0.25f
/* K player_control_view.cpp (k_view_pitch_limit) */
#define PLAYER_CONTROL_INPUT_HALO2_PITCH_LIMIT 1.4922565f
#define PLAYER_CONTROL_INPUT_HALO2_FULL_TURN 6.2831855f
#define PLAYER_CONTROL_INPUT_HALO2_RADIANS_PER_DEGREE 0.017453292f
/* (ours) a stick's dead zone, XInput's own for the thumbsticks; a trigger
counts from the Xbox's analog threshold */
#define PLAYER_CONTROL_INPUT_HALO2_STICK_DEAD_ZONE 7849
#define PLAYER_CONTROL_INPUT_HALO2_TRIGGER_THRESHOLD 30

/* K s_player_look_settings (player_control_gamepad_input.h): the fields read here */
enum
{
	PLAYER_CONTROL_INPUT_HALO2_RAMP_THRESHOLD = 0x48,
	PLAYER_CONTROL_INPUT_HALO2_YAW_RAMP = 0x4C,
	PLAYER_CONTROL_INPUT_HALO2_PITCH_RAMP = 0x54,
	PLAYER_CONTROL_INPUT_HALO2_CURVE_COUNT = 0x74,
	PLAYER_CONTROL_INPUT_HALO2_CURVE = 0x78,
	PLAYER_CONTROL_INPUT_HALO2_HOLD_SECONDS = 0x7C,
};

/* the Xbox's default layout (K's gamepad actions), our words for them */
enum
{
	_live_jump,
	_live_crouch,
	_live_fire,
	_live_grenade,
	_live_melee,
	_live_use,
	_live_switch_weapon,
	_live_switch_grenade,
	_live_flashlight,
	_live_pause,
	NUMBER_OF_LIVE_ACTIONS
};

/* ---------- globals */

/* (ours) each local user's held actions last frame and how long use and
switch have been held, in seconds */
static struct
{
	boolean down[PLAYERS_HALO2_LOCAL_LIMIT][NUMBER_OF_LIVE_ACTIONS];
	real held_seconds[PLAYERS_HALO2_LOCAL_LIMIT][NUMBER_OF_LIVE_ACTIONS];
} player_control_input_halo2;

/* ---------- private code */

static struct player_control_halo2_state *player_control_input_halo2_state(
	long user_index)
{
	struct player_control_halo2_globals *globals = player_control_halo2_globals();

	if (!globals || user_index < 0 || user_index >= PLAYERS_HALO2_LOCAL_LIMIT)
		return NULL;
	return &globals->entries[user_index];
}

/* K g_globals_tag->player_control_settings, or NULL */
static unsigned char const *player_control_input_halo2_settings(
	void)
{
	struct globals_halo2 *globals = globals_halo2_get();

	return globals && globals->player_control ? (unsigned char const *)xbox_pointer(globals->player_control) : NULL;
}

static real player_control_input_halo2_real(
	unsigned char const *settings,
	long offset,
	real fallback)
{
	real value;

	if (!settings)
		return fallback;
	memcpy(&value, settings + offset, sizeof(value));
	return value;
}

/* K player_control_sample_response_curve (player_control_view.cpp
@retail 0x185b30); with no curve, the deflection itself */
static real player_control_input_halo2_curve(
	unsigned char const *settings,
	real deflection)
{
	short count = 0;
	unsigned long curve_address = 0;
	real const *samples;
	boolean negative = deflection < 0.0f;
	long last;
	real position, result;
	short index, next;

	if (settings)
	{
		memcpy(&count, settings + PLAYER_CONTROL_INPUT_HALO2_CURVE_COUNT, sizeof(count));
		memcpy(&curve_address, settings + PLAYER_CONTROL_INPUT_HALO2_CURVE, 4);
	}
	if (count <= 0 || !curve_address)
		return deflection;
	samples = (real const *)xbox_pointer((XPTR(void))curve_address);
	last = count - 1;
	position = (real)(fabs(deflection) * last);
	if (0.0f > position)
		position = 0.0f;
	else if (position > (real)count - 1.0f)
		position = (real)count - 1.0f;
	index = (short)position;
	index = (short)(index < 0 ? 0 : (index > last ? last : index));
	next = (short)(index + 1 <= last ? index + 1 : last);
	result = (samples[next] - samples[index]) * (position - index) + samples[index];
	return negative ? -result : result;
}

/* K player_control_ramp_turn_rate (player_control_gamepad_input.cpp) */
static void player_control_input_halo2_ramp(
	real *turn,
	real *hold_time,
	real stick,
	real threshold,
	unsigned char const *settings,
	long ramp_offset,
	real frame_seconds)
{
	real seconds = player_control_input_halo2_real(settings, ramp_offset, 0.0f);
	real multiplier = player_control_input_halo2_real(settings, ramp_offset + 4, 1.0f);

	if (settings && fabs(stick) >= threshold)
	{
		real fraction = seconds > 0.0f ? PIN(*hold_time / seconds, 0.0f, 1.0f) : 1.0f;

		*turn *= (multiplier - 1.0f) * fraction + 1.0f;
		*hold_time += frame_seconds;
	}
	else
	{
		*hold_time = 0.0f;
	}
}

/* (ours) a stick's axis, -1 to 1 past the dead zone */
static real player_control_input_halo2_axis(
	short value)
{
	real magnitude = (real)(value < 0 ? -(long)value : (long)value);

	if (magnitude <= PLAYER_CONTROL_INPUT_HALO2_STICK_DEAD_ZONE)
		return 0.0f;
	magnitude = (magnitude - PLAYER_CONTROL_INPUT_HALO2_STICK_DEAD_ZONE) / (32767.0f - PLAYER_CONTROL_INPUT_HALO2_STICK_DEAD_ZONE);
	if (magnitude > 1.0f)
		magnitude = 1.0f;
	return value < 0 ? -magnitude : magnitude;
}

/* (ours) the actions held on the keyboard, the mouse and the first pad, in
the Xbox's default layout: A jump, B melee, X use and reload, Y switch
weapon, the left stick's click crouch, black the grenade switch, white
the flashlight, the left trigger a grenade, the right one fire */
static void player_control_input_halo2_actions(
	struct gamepad_state const *pad,
	boolean down[NUMBER_OF_LIVE_ACTIONS])
{
	unsigned long keys = halo_keyboard_actions(0);

#define LIVE_KEY(action) ((keys >> (action)) & 1)
#define LIVE_PAD(button) (pad && pad->buttons[(button)] != 0)
#define LIVE_TRIGGER(button) (pad && pad->analog_buttons[(button)] > PLAYER_CONTROL_INPUT_HALO2_TRIGGER_THRESHOLD)
	down[_live_jump] = LIVE_KEY(HALO_KEYBOARD_JUMP) || LIVE_PAD(_gamepad_analog_button_a);
	down[_live_crouch] = LIVE_KEY(HALO_KEYBOARD_CROUCH) || LIVE_PAD(_gamepad_binary_button_left_thumb);
	down[_live_fire] = LIVE_KEY(HALO_KEYBOARD_FIRE) || LIVE_TRIGGER(_gamepad_analog_button_right_trigger);
	down[_live_grenade] = LIVE_KEY(HALO_KEYBOARD_THROW_GRENADE) || LIVE_TRIGGER(_gamepad_analog_button_left_trigger);
	down[_live_melee] = LIVE_KEY(HALO_KEYBOARD_MELEE) || LIVE_PAD(_gamepad_analog_button_b);
	down[_live_use] = LIVE_KEY(HALO_KEYBOARD_RELOAD) || LIVE_KEY(HALO_KEYBOARD_ACTION) || LIVE_PAD(_gamepad_analog_button_x);
	down[_live_switch_weapon] = LIVE_KEY(HALO_KEYBOARD_SWITCH_WEAPON) || LIVE_PAD(_gamepad_analog_button_y);
	down[_live_switch_grenade] = LIVE_KEY(HALO_KEYBOARD_SWITCH_GRENADE) || LIVE_PAD(_gamepad_analog_button_black);
	down[_live_flashlight] = LIVE_KEY(HALO_KEYBOARD_FLASHLIGHT) || LIVE_PAD(_gamepad_analog_button_white);
	down[_live_pause] = LIVE_KEY(HALO_KEYBOARD_PAUSE) || LIVE_PAD(_gamepad_binary_button_start);
#undef LIVE_KEY
#undef LIVE_PAD
#undef LIVE_TRIGGER
}

/* ---------- public code */

boolean player_control_input_halo2_read(
	long user_index,
	real frame_seconds,
	struct player_control_input_halo2_sample *sample)
{
	struct player_control_halo2_state *state = player_control_input_halo2_state(user_index);
	unsigned char const *settings = player_control_input_halo2_settings();
	struct gamepad_state const *pad = input_has_gamepad(0) ? input_get_gamepad_state(0) : NULL;
	boolean down[NUMBER_OF_LIVE_ACTIONS];
	boolean *was_down;
	real *held;
	real forward = 0.0f, left = 0.0f, look_yaw = 0.0f, look_pitch = 0.0f;
	real yaw_delta, pitch_delta, mouse_yaw = 0.0f, mouse_pitch = 0.0f;
	unsigned long buttons = 0;
	short interaction = 0;
	real hold_seconds;
	long action;

	memset(sample, 0, sizeof(*sample));
	if (!state)
		return FALSE;
	was_down = player_control_input_halo2.down[user_index];
	held = player_control_input_halo2.held_seconds[user_index];
	player_control_input_halo2_actions(pad, down);
	for (action = 0; action < NUMBER_OF_LIVE_ACTIONS; action++)
		held[action] = down[action] ? held[action] + frame_seconds : 0.0f;

	/* the movement: the keys' whole way, the stick's deflection */
	{
		unsigned long keys = halo_keyboard_actions(0);

		forward = (real)((long)((keys >> HALO_KEYBOARD_MOVE_FORWARD) & 1) - (long)((keys >> HALO_KEYBOARD_MOVE_BACKWARD) & 1));
		left = (real)((long)((keys >> HALO_KEYBOARD_STRAFE_LEFT) & 1) - (long)((keys >> HALO_KEYBOARD_STRAFE_RIGHT) & 1));
	}
	if (pad)
	{
		forward += player_control_input_halo2_axis(pad->sticks[_gamepad_stick_left].y);
		left -= player_control_input_halo2_axis(pad->sticks[_gamepad_stick_left].x);
		look_yaw = -player_control_input_halo2_axis(pad->sticks[_gamepad_stick_right].x);
		look_pitch = player_control_input_halo2_axis(pad->sticks[_gamepad_stick_right].y);
	}
	forward = PIN(forward, -1.0f, 1.0f);
	left = PIN(left, -1.0f, 1.0f);

	/* K player_control_read_gamepad: the stick's turn, the diagonal scaled
	so a full diagonal turns fully on both axes, the response curve on the
	profile's base rate, then the hold ramps */
	{
		real pitch_magnitude = (real)fabs(look_pitch);
		real yaw_magnitude = (real)fabs(look_yaw);
		real diagonal_scale = 1.0f;
		real threshold = player_control_input_halo2_real(settings, PLAYER_CONTROL_INPUT_HALO2_RAMP_THRESHOLD, 1.0f);
		real yaw_rate, pitch_rate;

		if (pitch_magnitude > PLAYER_CONTROL_INPUT_HALO2_DIAGONAL_THRESHOLD &&
			yaw_magnitude > PLAYER_CONTROL_INPUT_HALO2_DIAGONAL_THRESHOLD)
		{
			if (pitch_magnitude > yaw_magnitude)
			{
				yaw_magnitude /= pitch_magnitude;
				pitch_magnitude = 1.0f;
			}
			else
			{
				pitch_magnitude /= yaw_magnitude;
				yaw_magnitude = 1.0f;
			}
			diagonal_scale = (real)sqrt(yaw_magnitude * yaw_magnitude + pitch_magnitude * pitch_magnitude);
		}
		look_yaw = PIN(diagonal_scale * look_yaw, -1.0f, 1.0f);
		look_pitch = PIN(diagonal_scale * look_pitch, -1.0f, 1.0f);
		yaw_rate = player_control_input_halo2_curve(settings, look_yaw) *
			PLAYER_CONTROL_INPUT_HALO2_YAW_DEGREES * PLAYER_CONTROL_INPUT_HALO2_RADIANS_PER_DEGREE;
		pitch_rate = player_control_input_halo2_curve(settings, look_pitch) *
			PLAYER_CONTROL_INPUT_HALO2_PITCH_DEGREES * PLAYER_CONTROL_INPUT_HALO2_RADIANS_PER_DEGREE;
		player_control_input_halo2_ramp(&yaw_rate, &state->yaw_hold_time, look_yaw, threshold, settings,
			PLAYER_CONTROL_INPUT_HALO2_YAW_RAMP, frame_seconds);
		player_control_input_halo2_ramp(&pitch_rate, &state->pitch_hold_time, look_pitch, threshold, settings,
			PLAYER_CONTROL_INPUT_HALO2_PITCH_RAMP, frame_seconds);
		yaw_delta = yaw_rate * frame_seconds;
		pitch_delta = pitch_rate * frame_seconds;
	}
	/* K player_control_build_action: the mouse's turn added to the stick's */
	halo_linux_mouse_look(0, &mouse_yaw, &mouse_pitch);
	yaw_delta += mouse_yaw;
	pitch_delta += mouse_pitch;

	/* K player_control_apply_look_delta (player_control_view.cpp): the
	yaw turned, the pitch held in the view's limits */
	{
		real minimum = state->maximum_pitch > state->minimum_pitch ? state->minimum_pitch : -PLAYER_CONTROL_INPUT_HALO2_PITCH_LIMIT;
		real maximum = state->maximum_pitch > state->minimum_pitch ? state->maximum_pitch : PLAYER_CONTROL_INPUT_HALO2_PITCH_LIMIT;

		state->facing_yaw = (real)fmod((double)(state->facing_yaw + yaw_delta + PLAYER_CONTROL_INPUT_HALO2_FULL_TURN),
			(double)PLAYER_CONTROL_INPUT_HALO2_FULL_TURN);
		state->facing_pitch = PIN(state->facing_pitch + pitch_delta, minimum, maximum);
	}

	/* K player_control_read_gamepad's buttons. A crouch starts on its
	first frame only with the movement under half (or in the air) */
	if (down[_live_crouch] && !was_down[_live_crouch])
	{
		boolean airborne = FALSE;

		if (state->unit_index != NONE)
		{
			struct biped_halo2 const *biped = biped_halo2_get(state->unit_index);

			airborne = biped && (biped->biped_flags & 1) != 0;
		}
		if (airborne || forward * forward + left * left < PLAYER_CONTROL_INPUT_HALO2_CROUCH_STICK_SQUARED)
			state->is_crouch_held = TRUE;
	}
	else if (!down[_live_crouch])
	{
		state->is_crouch_held = FALSE;
	}
	if (state->is_crouch_held)
		buttons |= 1UL << _player_halo2_input_crouch_bit;
	if (down[_live_fire])
		buttons |= (1UL << _player_halo2_input_fire_bit) | (1UL << _player_halo2_input_primary_fire_held_bit);
	if (down[_live_grenade])
		buttons |= 1UL << _player_halo2_input_throw_grenade_bit;
	if (down[_live_melee])
		buttons |= (1UL << _player_halo2_input_melee_bit) | (1UL << _player_halo2_input_equipment_bit);
	if (down[_live_flashlight])
		buttons |= (1UL << _player_halo2_input_light_bit) | (1UL << _player_halo2_input_main_switch_bit) |
			(1UL << _player_halo2_input_offhand_switch_bit);
	/* K: a jump held through a cutscene stays blocked until let go (no
	cutscene in a multiplayer game: the press as it is) */
	if (down[_live_jump])
		buttons |= 1UL << _player_halo2_input_jump_bit;
	/* K: use and switch, down and past the globals' hold time */
	hold_seconds = player_control_input_halo2_real(settings, PLAYER_CONTROL_INPUT_HALO2_HOLD_SECONDS, 0.3f);
	if (down[_live_use])
		interaction |= 1 << _player_halo2_interaction_use_down_bit;
	if (down[_live_use] && held[_live_use] >= hold_seconds)
		interaction |= 1 << _player_halo2_interaction_use_held_bit;
	if (down[_live_switch_weapon])
		interaction |= 1 << _player_halo2_interaction_switch_down_bit;
	if (down[_live_switch_weapon] && held[_live_switch_weapon] >= hold_seconds)
		interaction |= 1 << _player_halo2_interaction_switch_held_bit;

	state->movement_i = forward;
	state->movement_j = left;
	state->action_buttons = buttons;
	state->interaction_flags = interaction;
	state->main_fire_pressure = down[_live_fire] ? 1.0f : 0.0f;
	if (pad && pad->analog_buttons[_gamepad_analog_button_right_trigger] > PLAYER_CONTROL_INPUT_HALO2_TRIGGER_THRESHOLD)
		state->main_fire_pressure = pad->analog_buttons[_gamepad_analog_button_right_trigger] / 255.0f;
	state->offhand_fire_pressure = 0.0f;

	sample->yaw_delta = yaw_delta;
	sample->pitch_delta = pitch_delta;
	sample->forward = forward;
	sample->left = left;
	sample->buttons = buttons;
	sample->interaction_flags = interaction;
	sample->pause_pressed = down[_live_pause] && !was_down[_live_pause];
	memcpy(was_down, down, sizeof(down));
	return TRUE;
}

void player_control_input_halo2_release(
	long user_index)
{
	struct player_control_halo2_state *state = player_control_input_halo2_state(user_index);

	if (!state)
		return;
	state->movement_i = state->movement_j = 0.0f;
	state->action_buttons = 0;
	state->interaction_flags = 0;
	state->main_fire_pressure = state->offhand_fire_pressure = 0.0f;
	state->is_crouch_held = FALSE;
}

#endif
