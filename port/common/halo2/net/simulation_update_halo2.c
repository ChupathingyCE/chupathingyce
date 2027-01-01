/*
SIMULATION_UPDATE_HALO2.C

Halo 2's tick update and the players' actions (simulation_update_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/network/
simulation/simulation_update_encoding.cpp, simulation_position_encoding.cpp,
K/src/players/player_lifecycle.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "simulation_update_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#ifndef NONE
#define NONE -1
#endif

typedef struct bitstream_halo2 stream_t;

/* the Xbox's layouts (K CHECK_SIZE, CHECK_OFFSET) */
_Static_assert(sizeof(struct simulation_halo2_player_action) == 0x5C, "s_player_action");
_Static_assert(offsetof(struct simulation_halo2_player_action, interaction) == 0x1C, "s_player_action flags");
_Static_assert(offsetof(struct simulation_halo2_player_action, weapon_set_identifier) == 0x1E, "weapon_set_identifier");
_Static_assert(offsetof(struct simulation_halo2_player_action, desired_zoom_level) == 0x24, "desired_zoom_level");
_Static_assert(offsetof(struct simulation_halo2_player_action, target_kind) == 0x28, "target");
_Static_assert(offsetof(struct simulation_halo2_player_action, target_object_index) == 0x34, "target_object_index");
_Static_assert(offsetof(struct simulation_halo2_player_action, aimed_player_index) == 0x3C, "aimed_player_index");
_Static_assert(offsetof(struct simulation_halo2_player_action, targeting_flags) == 0x4C, "targeting_weights");
_Static_assert(offsetof(struct simulation_halo2_player_action, shows_on_motion_sensor) == 0x58, "shows_on_motion_sensor");
_Static_assert(sizeof(struct simulation_halo2_machine_list) == 0x64, "s_simulation_machine_list");
_Static_assert(sizeof(struct simulation_halo2_player_update) == 0xC8, "s_simulation_player_update");
_Static_assert(offsetof(struct simulation_halo2_player_update, configuration) == 0x28, "configuration");
_Static_assert(offsetof(struct simulation_halo2_block, actions) == 0xC, "actions");
_Static_assert(offsetof(struct simulation_halo2_block, actor_mask) == 0x5CC, "actor_mask");
_Static_assert(offsetof(struct simulation_halo2_block, actor_states) == 0x610, "actor_states");
_Static_assert(offsetof(struct simulation_halo2_block, has_machine_changes) == 0xDD0, "has_machine_changes");
_Static_assert(offsetof(struct simulation_halo2_block, machine_list) == 0xDD4, "machine_list");
_Static_assert(offsetof(struct simulation_halo2_block, player_update_count) == 0xE38, "player_update_count");
_Static_assert(offsetof(struct simulation_halo2_block, player_updates) == 0xE3C, "player_updates");
_Static_assert(offsetof(struct simulation_halo2_block, run_save_callbacks) == 0x403C, "run_save_callbacks");
_Static_assert(offsetof(struct simulation_halo2_block, game_time) == 0x4040, "game_time");
_Static_assert(sizeof(struct simulation_halo2_block) == SIMULATION_HALO2_BLOCK_SIZE, "s_simulation_block_data");
_Static_assert(sizeof(struct simulation_halo2_synchronous_actions) == 0x180, "s_synchronous_actions_message");
_Static_assert(offsetof(struct simulation_halo2_synchronous_gamestate, payload) == SIMULATION_HALO2_GAMESTATE_HEADER_SIZE, "gamestate");

/* the sizes of the fields in the stream, in bits */
enum
{
	LONG_BITS = 32,
	SESSION_INDEX_BITS = NETWORK_HALO2_SESSION_INDEX_BITS,
	USER_ID_BITS = NETWORK_HALO2_USER_ID_BITS,
	MACHINE_ADDRESS_BITS = NETWORK_HALO2_MACHINE_ADDRESS_BITS,
	MACHINE_PLAYER_SLOT_BITS = NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS,
	CONTROLLER_INDEX_BITS = NETWORK_HALO2_CONTROLLER_INDEX_BITS,
	MACHINE_MASK_BITS = SIMULATION_HALO2_MACHINE_LIMIT,
	SESSION_MASK_BITS = NETWORK_HALO2_SESSION_MASK_BITS,
	TICK_PLAYER_CHANGE_BITS = 3,
	TICK_PLAYER_UPDATE_COUNT_BITS = 5,
	ACTION_FLAG_BITS = 9,
	YAW_BITS = 13,
	PITCH_BITS = 12,
	THROTTLE_BITS = 5,
	PRESSURE_BITS = 5,
	WEAPON_SET_BITS = 5,
	WEAPON_INDEX_BITS = 3,
	GRENADE_INDEX_BITS = 2,
	ZOOM_LEVEL_BITS = 2,
	INTERACTION_KIND_BITS = 4,
	INTERACTION_SEAT_BITS = 5,
	INTERACTION_PICKUP_BITS = 4,
	TARGET_SCORE_BITS = 4,
	TARGET_FLAG_BITS = 2,
	TARGET_MARKER_BITS = 5,

	/* the largest code of each value (the movement axes stop one short, so that zero is in the middle) */
	YAW_MAXIMUM_CODE = 8191,
	PITCH_MAXIMUM_CODE = 4095,
	THROTTLE_MAXIMUM_CODE = 30,
	PRESSURE_MAXIMUM_CODE = 31,
	TARGET_SCORE_MAXIMUM_CODE = 15,

	LOCAL_PLAYER_LIMIT = 4,
	UNIT_WEAPON_SLOT_COUNT = 4,
	UNIT_GRENADE_TYPE_COUNT = 2,
	ZOOM_LEVEL_COUNT = 4,
	UNUSED_CONFIRM_BITS = 0xFE,
	AIM_REQUIRES_TARGET = 1,
	RECORD_POOL_INDEX_MASK = 0xFFFF,
	RECORD_POOL_SALT_SHIFT = 16,
	PLAYER_SLOT_MASK = 0xFFFF,
};

#define UNIT_HALF_TURN 3.1415927f
#define UNIT_FULL_TURN 6.2831855f
#define YAW_CODES_PER_RADIAN 1303.6381f
#define PITCH_CODES_PER_RADIAN 651.7395f
#define THROTTLE_SCALE 15.0f
#define PRESSURE_SCALE 31.0f
#define TARGET_SCORE_SCALE 15.0f

static struct simulation_halo2_game simulation_game;

void simulation_halo2_set_game(struct simulation_halo2_game const *game)
{
	if (game)
		simulation_game = *game;
	else
		memset(&simulation_game, 0, sizeof(simulation_game));
}

/* ---------- an action (K player_lifecycle.cpp) */

void simulation_halo2_player_action_initialize(struct simulation_halo2_player_action *action)
{
	memset(action, 0, sizeof(*action));
	action->weapon_set_identifier = NONE;
	action->weapon_index = NONE;
	action->secondary_weapon_index = NONE;
	action->next_grenade_index = NONE;
	action->desired_zoom_level = NONE;
	action->target_object_index = NONE;
	action->target_marker_index = NONE;
	action->aimed_player_index = NONE;
	action->target_index = NONE;
	action->melee_target_index = NONE;
}

/* K real_value_is_finite: not every exponent bit set */
static int real_is_finite(float value)
{
	uint32_t bits;

	memcpy(&bits, &value, sizeof(bits));
	return (bits & 0x7F800000) != 0x7F800000;
}

/* both pressures finite, the main one alone in 0 to 1; a score or the
target flag needs an aim object */
int simulation_halo2_player_action_is_valid(struct simulation_halo2_player_action const *action)
{
	int scores_in_range, needs_target;

	if (!action)
		return 0;
	if (!real_is_finite(action->facing_pitch) || !real_is_finite(action->facing_yaw) ||
		!real_is_finite(action->main_weapon_pressure) || !real_is_finite(action->offhand_weapon_pressure))
		return 0;
	if (!(action->main_weapon_pressure >= 0.0f && action->main_weapon_pressure <= 1.0f))
		return 0;
	if (!real_is_finite(action->throttle_i) || !real_is_finite(action->throttle_j))
		return 0;
	if (!(action->throttle_i >= -1.0f && action->throttle_i <= 1.0f && action->throttle_j >= -1.0f && action->throttle_j <= 1.0f))
		return 0;
	if (action->weapon_index != NONE && (action->weapon_index < 0 || action->weapon_index >= UNIT_WEAPON_SLOT_COUNT))
		return 0;
	if (action->secondary_weapon_index != NONE && (action->secondary_weapon_index < 0 || action->secondary_weapon_index >= UNIT_WEAPON_SLOT_COUNT))
		return 0;
	if (action->weapon_index != NONE && action->weapon_index == action->secondary_weapon_index)
		return 0;
	if (action->next_grenade_index != NONE && (action->next_grenade_index < 0 || action->next_grenade_index >= UNIT_GRENADE_TYPE_COUNT))
		return 0;
	if (action->desired_zoom_level != NONE && (action->desired_zoom_level < 0 || action->desired_zoom_level >= ZOOM_LEVEL_COUNT))
		return 0;
	if (action->interaction.flag_bytes.confirm_flags & UNUSED_CONFIRM_BITS)
		return 0;
	scores_in_range = action->primary_score >= 0.0f && action->primary_score <= 1.0f &&
		action->secondary_score >= 0.0f && action->secondary_score <= 1.0f;
	needs_target = action->primary_score != 0.0f || action->secondary_score != 0.0f || ((uint16_t)action->targeting_flags & AIM_REQUIRES_TARGET);
	if (needs_target ? !scores_in_range || action->target_object_index == NONE : !scores_in_range)
		return 0;
	if (action->target_kind < 0 || action->target_kind >= SIMULATION_HALO2_INTERACTION_KIND_COUNT)
		return 0;
	if (action->target_kind != _simulation_halo2_interaction_none && action->target_index == NONE)
		return 0;
	return 1;
}

/* ---------- an action's codec (K simulation_update_encoding.cpp) */

/* K action_decode_real: codes 0 to the maximum spaced evenly from low to
high; larger codes high */
static float action_decode_real(int32_t code, int32_t maximum_code, float low, float high)
{
	if (code == 0)
		return low;
	if (code >= maximum_code)
		return high;
	return ((float)(maximum_code - code) * low + (float)code * high) * (1.0f / (float)maximum_code);
}

/* K action_round: the x87's rounding (to nearest, ties to even) */
static int32_t action_round(float value)
{
	return (int32_t)lrintf(value);
}

static void write_checked(stream_t *stream, uint32_t value, int32_t bits)
{
	bitstream_halo2_write_number_checked(stream, value, bits);
}

/* the slot a player index names (K: the PC refuses an index that is
neither NONE nor a place in the object table) */
static int object_index_has_place(int32_t object_index)
{
	int32_t maximum = simulation_game.object_maximum_count ? simulation_game.object_maximum_count() : 0;

	return object_index == NONE || (maximum > 0 && (object_index & RECORD_POOL_INDEX_MASK) < maximum);
}

void simulation_halo2_player_action_encode(stream_t *stream, struct simulation_halo2_player_action const *action)
{
	bitstream_halo2_write_number(stream, action->buttons, LONG_BITS);
	write_checked(stream, action->interaction.flags, ACTION_FLAG_BITS);
	bitstream_halo2_write_number(stream, (uint32_t)action_round(action->facing_yaw * YAW_CODES_PER_RADIAN), YAW_BITS);
	bitstream_halo2_write_number(stream, (uint32_t)action_round((action->facing_pitch - -UNIT_HALF_TURN) * PITCH_CODES_PER_RADIAN), PITCH_BITS);
	bitstream_halo2_write_number(stream, (uint32_t)action_round((action->throttle_i - -1.0f) * THROTTLE_SCALE), THROTTLE_BITS);
	bitstream_halo2_write_number(stream, (uint32_t)action_round((action->throttle_j - -1.0f) * THROTTLE_SCALE), THROTTLE_BITS);
	bitstream_halo2_write_number(stream, (uint32_t)action_round(action->main_weapon_pressure * PRESSURE_SCALE), PRESSURE_BITS);
	bitstream_halo2_write_number(stream, (uint32_t)action_round(action->offhand_weapon_pressure * PRESSURE_SCALE), PRESSURE_BITS);
	/* zero is NONE in each selection */
	write_checked(stream, (uint32_t)(action->weapon_set_identifier + 1), WEAPON_SET_BITS);
	write_checked(stream, (uint32_t)(action->weapon_index + 1), WEAPON_INDEX_BITS);
	write_checked(stream, (uint32_t)(action->secondary_weapon_index + 1), WEAPON_INDEX_BITS);
	write_checked(stream, (uint32_t)(action->next_grenade_index + 1), GRENADE_INDEX_BITS);
	write_checked(stream, (uint32_t)(action->desired_zoom_level + 1), ZOOM_LEVEL_BITS);
	/* the interaction's kind says what follows its object */
	write_checked(stream, (uint32_t)action->target_kind, INTERACTION_KIND_BITS);
	if (action->target_kind)
	{
		bitstream_halo2_write_number(stream, (uint32_t)action->target_index, LONG_BITS);
		switch (action->target_kind)
		{
		case _simulation_halo2_interaction_friendly_occupied_seat:
		case _simulation_halo2_interaction_available_seat:
		case _simulation_halo2_interaction_boarding_seat:
			write_checked(stream, (uint32_t)action->target_detail.vehicle_seat_index, INTERACTION_SEAT_BITS);
			break;
		case _simulation_halo2_interaction_weapon:
		case _simulation_halo2_interaction_objective_weapon:
			write_checked(stream, action->target_detail.weapon_flags, INTERACTION_PICKUP_BITS);
			break;
		}
	}
	bitstream_halo2_write_bit(stream, action->melee_target_index != NONE);
	if (action->melee_target_index != NONE)
		bitstream_halo2_write_number(stream, (uint32_t)action->melee_target_index, LONG_BITS);
	if (action->primary_score > 0.0f || action->secondary_score > 0.0f || (action->targeting_flags & AIM_REQUIRES_TARGET) ||
		action->target_object_index != NONE)
	{
		float primary = action->primary_score > 0.0f ? action->primary_score : 0.0f;
		float secondary = action->secondary_score > 0.0f ? action->secondary_score : 0.0f;

		bitstream_halo2_write_bit(stream, 1);
		bitstream_halo2_write_number(stream, (uint32_t)action_round(primary * TARGET_SCORE_SCALE), TARGET_SCORE_BITS);
		bitstream_halo2_write_number(stream, (uint32_t)action_round(secondary * TARGET_SCORE_SCALE), TARGET_SCORE_BITS);
		write_checked(stream, (uint32_t)(int32_t)action->targeting_flags, TARGET_FLAG_BITS);
		bitstream_halo2_write_number(stream, (uint32_t)action->target_object_index, LONG_BITS);
		if (action->target_object_index != NONE)
		{
			bitstream_halo2_write_bit(stream, action->target_marker_index != NONE);
			if (action->target_marker_index != NONE)
				write_checked(stream, (uint32_t)action->target_marker_index, TARGET_MARKER_BITS);
		}
	}
	else
		bitstream_halo2_write_bit(stream, 0);
	/* (the receiver puts its own identifier on the slot) */
	bitstream_halo2_write_bit(stream, action->aimed_player_index != NONE);
	if (action->aimed_player_index != NONE)
		write_checked(stream, (uint32_t)action->aimed_player_index & PLAYER_SLOT_MASK, SESSION_INDEX_BITS);
}

int simulation_halo2_player_action_decode(stream_t *stream, struct simulation_halo2_player_action *action)
{
	simulation_halo2_player_action_initialize(action);
	action->buttons = bitstream_halo2_read_number(stream, LONG_BITS);
	action->interaction.flags = (uint16_t)bitstream_halo2_read_number(stream, ACTION_FLAG_BITS);
	action->facing_yaw = action_decode_real((int32_t)bitstream_halo2_read_number(stream, YAW_BITS), YAW_MAXIMUM_CODE, 0.0f, UNIT_FULL_TURN);
	action->facing_pitch = action_decode_real((int32_t)bitstream_halo2_read_number(stream, PITCH_BITS), PITCH_MAXIMUM_CODE,
		-UNIT_HALF_TURN, UNIT_HALF_TURN);
	action->throttle_i = action_decode_real((int32_t)bitstream_halo2_read_number(stream, THROTTLE_BITS), THROTTLE_MAXIMUM_CODE, -1.0f, 1.0f);
	action->throttle_j = action_decode_real((int32_t)bitstream_halo2_read_number(stream, THROTTLE_BITS), THROTTLE_MAXIMUM_CODE, -1.0f, 1.0f);
	action->main_weapon_pressure = action_decode_real((int32_t)bitstream_halo2_read_number(stream, PRESSURE_BITS), PRESSURE_MAXIMUM_CODE,
		0.0f, 1.0f);
	action->offhand_weapon_pressure = action_decode_real((int32_t)bitstream_halo2_read_number(stream, PRESSURE_BITS),
		PRESSURE_MAXIMUM_CODE, 0.0f, 1.0f);
	action->weapon_set_identifier = (int16_t)(bitstream_halo2_read_number(stream, WEAPON_SET_BITS) - 1);
	action->weapon_index = (int8_t)(bitstream_halo2_read_number(stream, WEAPON_INDEX_BITS) - 1);
	action->secondary_weapon_index = (int8_t)(bitstream_halo2_read_number(stream, WEAPON_INDEX_BITS) - 1);
	action->next_grenade_index = (int16_t)(bitstream_halo2_read_number(stream, GRENADE_INDEX_BITS) - 1);
	action->desired_zoom_level = (int16_t)(bitstream_halo2_read_number(stream, ZOOM_LEVEL_BITS) - 1);
	action->target_kind = (int16_t)bitstream_halo2_read_number(stream, INTERACTION_KIND_BITS);
	if (action->target_kind)
	{
		action->target_index = (int32_t)bitstream_halo2_read_number(stream, LONG_BITS);
		switch (action->target_kind)
		{
		case _simulation_halo2_interaction_friendly_occupied_seat:
		case _simulation_halo2_interaction_available_seat:
		case _simulation_halo2_interaction_boarding_seat:
			action->target_detail.vehicle_seat_index = (int16_t)bitstream_halo2_read_number(stream, INTERACTION_SEAT_BITS);
			break;
		case _simulation_halo2_interaction_weapon:
		case _simulation_halo2_interaction_objective_weapon:
			action->target_detail.weapon_flags = (unsigned char)bitstream_halo2_read_number(stream, INTERACTION_PICKUP_BITS);
			break;
		}
	}
	else
		action->target_index = NONE;
	action->melee_target_index = bitstream_halo2_read_flag(stream) ? (int32_t)bitstream_halo2_read_number(stream, LONG_BITS) : NONE;
	/* (absent, the targeting keeps the defaults) */
	if (bitstream_halo2_read_flag(stream))
	{
		action->primary_score = action_decode_real((int32_t)bitstream_halo2_read_number(stream, TARGET_SCORE_BITS),
			TARGET_SCORE_MAXIMUM_CODE, 0.0f, 1.0f);
		action->secondary_score = action_decode_real((int32_t)bitstream_halo2_read_number(stream, TARGET_SCORE_BITS),
			TARGET_SCORE_MAXIMUM_CODE, 0.0f, 1.0f);
		action->targeting_flags = (int16_t)bitstream_halo2_read_number(stream, TARGET_FLAG_BITS);
		action->target_object_index = (int32_t)bitstream_halo2_read_number(stream, LONG_BITS);
		if (action->target_object_index != NONE && bitstream_halo2_read_flag(stream))
			action->target_marker_index = (int32_t)bitstream_halo2_read_number(stream, TARGET_MARKER_BITS);
	}
	/* only the slot comes over; this machine's table of players gives the identifier */
	if (bitstream_halo2_read_flag(stream))
	{
		int32_t slot = (int32_t)bitstream_halo2_read_number(stream, SESSION_INDEX_BITS);
		int16_t identifier = 0;

		/* (K PORT_RETURN_IF: the network can run before the game has its table of players) */
		if (!simulation_game.player_identifier || !simulation_game.player_identifier(slot, &identifier))
			return 0;
		action->aimed_player_index = (int32_t)((uint32_t)(uint16_t)identifier << RECORD_POOL_SALT_SHIFT) | slot;
	}
	/* (K PORT_RETURN_IF: an object index that is neither NONE nor a place in the table) */
	if (!object_index_has_place(action->target_index) || !object_index_has_place(action->melee_target_index) ||
		!object_index_has_place(action->target_object_index))
		return 0;
	return simulation_halo2_player_action_is_valid(action);
}

/* ---------- the roster's changes */

/* K simulation_player_update_encode (@retail 0x87930) */
static void player_update_encode(stream_t *stream, struct simulation_halo2_player_update const *update)
{
	write_checked(stream, (uint32_t)update->player_index, SESSION_INDEX_BITS);
	bitstream_halo2_write_buffer(stream, update->key, USER_ID_BITS);
	write_checked(stream, (uint32_t)update->type, TICK_PLAYER_CHANGE_BITS);
	if (update->type == _simulation_halo2_player_change_add)
	{
		bitstream_halo2_write_bit(stream, update->has_left_game != 0);
		if (!update->has_left_game)
		{
			bitstream_halo2_write_buffer(stream, &update->machine, MACHINE_ADDRESS_BITS);
			write_checked(stream, (uint32_t)update->user_index, MACHINE_PLAYER_SLOT_BITS);
			write_checked(stream, (uint32_t)update->controller_index, CONTROLLER_INDEX_BITS);
		}
	}
	if (update->type == _simulation_halo2_player_change_add || update->type == _simulation_halo2_player_change_configuration)
		network_messages_halo2_player_properties_encode(stream, &update->configuration);
	if (update->type == _simulation_halo2_player_change_swap)
	{
		write_checked(stream, (uint32_t)update->other_player_index, SESSION_INDEX_BITS);
		bitstream_halo2_write_buffer(stream, update->other_key, USER_ID_BITS);
	}
}

/* K simulation_player_update_decode (@retail 0x87ac0) */
static int player_update_decode(stream_t *stream, struct simulation_halo2_player_update *update)
{
	int result = 1;

	update->player_index = (int32_t)bitstream_halo2_read_number(stream, SESSION_INDEX_BITS);
	bitstream_halo2_read_buffer(stream, update->key, USER_ID_BITS);
	update->type = (int32_t)bitstream_halo2_read_number(stream, TICK_PLAYER_CHANGE_BITS);
	if (update->player_index < 0 || update->player_index >= SIMULATION_HALO2_PLAYER_LIMIT ||
		update->type < 0 || update->type >= SIMULATION_HALO2_PLAYER_CHANGE_COUNT)
		return 0;
	if (update->type == _simulation_halo2_player_change_add)
	{
		update->has_left_game = (unsigned char)bitstream_halo2_read_flag(stream);
		if (!update->has_left_game)
		{
			bitstream_halo2_read_buffer(stream, &update->machine, MACHINE_ADDRESS_BITS);
			update->user_index = (int32_t)bitstream_halo2_read_number(stream, MACHINE_PLAYER_SLOT_BITS);
			update->controller_index = (int32_t)bitstream_halo2_read_number(stream, CONTROLLER_INDEX_BITS);
			result = update->user_index >= 0 && update->user_index < LOCAL_PLAYER_LIMIT &&
				update->controller_index >= 0 && update->controller_index < LOCAL_PLAYER_LIMIT;
		}
		else
		{
			memset(&update->machine, 0, sizeof(update->machine));
			update->user_index = NONE;
			update->controller_index = NONE;
		}
	}
	if (update->type == _simulation_halo2_player_change_add || update->type == _simulation_halo2_player_change_configuration)
		result = result && network_messages_halo2_player_properties_decode(stream, &update->configuration);
	if (update->type == _simulation_halo2_player_change_swap)
	{
		update->other_player_index = (int32_t)bitstream_halo2_read_number(stream, SESSION_INDEX_BITS);
		bitstream_halo2_read_buffer(stream, update->other_key, USER_ID_BITS);
		if (!result || update->other_player_index < 0 || update->other_player_index >= SIMULATION_HALO2_PLAYER_LIMIT ||
			update->other_player_index == update->player_index)
			return 0;
		result = 1;
	}
	return result;
}

/* K simulation_write_machines (@retail 0x87c00) */
static void write_machines(stream_t *stream, struct simulation_halo2_machine_list const *machines)
{
	int32_t i;

	write_checked(stream, machines->mask, MACHINE_MASK_BITS);
	for (i = 0; i < SIMULATION_HALO2_MACHINE_LIMIT; i++)
		if (machines->mask & (1u << i))
			bitstream_halo2_write_buffer(stream, &machines->machines[i], MACHINE_ADDRESS_BITS);
}

/* K simulation_read_machines (@retail 0x87c80) */
static int read_machines(stream_t *stream, struct simulation_halo2_machine_list *machines)
{
	int32_t i;

	machines->mask = bitstream_halo2_read_number(stream, MACHINE_MASK_BITS);
	for (i = 0; i < SIMULATION_HALO2_MACHINE_LIMIT; i++)
	{
		if (machines->mask & (1u << i))
			bitstream_halo2_read_buffer(stream, &machines->machines[i], MACHINE_ADDRESS_BITS);
		else
			memset(&machines->machines[i], 0, sizeof(machines->machines[i]));
	}
	return !bitstream_halo2_has_failed(stream);
}

/* ---------- the tick */

/* the actions in the player mask, the machine list on a change, the
roster's changes (a count of five bits), the tick's time and seed; the
running flag and the actors stay on the host */
void simulation_halo2_update_encode(stream_t *stream, struct simulation_halo2_block const *block)
{
	int32_t i;

	write_checked(stream, (uint32_t)block->tick_sequence, LONG_BITS);
	write_checked(stream, block->player_mask, SESSION_MASK_BITS);
	for (i = 0; i < SIMULATION_HALO2_PLAYER_LIMIT; i++)
		if (block->player_mask & (1u << i))
			simulation_halo2_player_action_encode(stream, &block->actions[i]);
	bitstream_halo2_write_bit(stream, block->has_machine_changes != 0);
	if (block->has_machine_changes)
		write_machines(stream, &block->machine_list);
	write_checked(stream, (uint32_t)block->player_update_count, TICK_PLAYER_UPDATE_COUNT_BITS);
	for (i = 0; i < block->player_update_count && i < SIMULATION_HALO2_PLAYER_UPDATE_CAPACITY; i++)
		player_update_encode(stream, &block->player_updates[i]);
	bitstream_halo2_write_bit(stream, block->run_save_callbacks != 0);
	write_checked(stream, (uint32_t)block->game_time, LONG_BITS);
	write_checked(stream, block->random_seed, LONG_BITS);
}

/* after a part fails, the rest of the parts' decoders are skipped, but the
flags, the count and the tick's fields are still read */
int simulation_halo2_update_decode(stream_t *stream, struct simulation_halo2_block *block)
{
	int result = 1;
	int32_t i;

	block->tick_sequence = (int32_t)bitstream_halo2_read_number(stream, LONG_BITS);
	block->player_mask = bitstream_halo2_read_number(stream, SESSION_MASK_BITS);
	for (i = 0; i < SIMULATION_HALO2_PLAYER_LIMIT; i++)
		if (block->player_mask & (1u << i))
			result = result && simulation_halo2_player_action_decode(stream, &block->actions[i]);
	block->has_machine_changes = (unsigned char)bitstream_halo2_read_flag(stream);
	if (block->has_machine_changes)
		result = result && read_machines(stream, &block->machine_list);
	block->player_update_count = (int32_t)bitstream_halo2_read_number(stream, TICK_PLAYER_UPDATE_COUNT_BITS);
	if (block->player_update_count >= 0 && block->player_update_count <= SIMULATION_HALO2_PLAYER_UPDATE_CAPACITY)
	{
		for (i = 0; i < block->player_update_count; i++)
			result = result && player_update_decode(stream, &block->player_updates[i]);
	}
	else
		result = 0;
	block->run_save_callbacks = (unsigned char)bitstream_halo2_read_flag(stream);
	block->game_time = (int32_t)bitstream_halo2_read_number(stream, LONG_BITS);
	block->random_seed = bitstream_halo2_read_number(stream, LONG_BITS);
	return result && !bitstream_halo2_has_failed(stream) && block->game_time >= 0 && block->tick_sequence >= 0;
}

/* ---------- the synchronous game's messages (K simulation_message_codecs.cpp) */

enum
{
	CHUNK_OFFSET_BITS = 23,
	CHUNK_SIZE_BITS = 13,
	MAXIMUM_MESSAGE_SIZE = 0xFFFF,
	VARIABLE_SIZE_MESSAGE = 1,
};

/* K message_synchronous_update_encode (@retail 0xb2710), _decode (@retail 0xb2730) */
static void synchronous_update_encode(stream_t *stream, int32_t size, void const *message)
{
	(void)size;
	simulation_halo2_update_encode(stream, message);
}

static int synchronous_update_decode(stream_t *stream, int32_t size, void *message)
{
	(void)size;
	return simulation_halo2_update_decode(stream, message) && !bitstream_halo2_has_failed(stream);
}

/* K message_synchronous_actions_encode (@retail 0xb2790): the applied tick
sent plus one, so that zero is NONE */
static void synchronous_actions_encode(stream_t *stream, int32_t size, void const *data)
{
	struct simulation_halo2_synchronous_actions const *message = data;
	int32_t i;

	(void)size;
	bitstream_halo2_write_number(stream, (uint32_t)message->action_sequence, LONG_BITS);
	bitstream_halo2_write_number(stream, (uint32_t)(message->acknowledged_update + 1), LONG_BITS);
	bitstream_halo2_write_bit(stream, message->is_out_of_sync != 0);
	write_checked(stream, message->user_mask, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE);
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE; i++)
		if (message->user_mask & (1u << i))
			simulation_halo2_player_action_encode(stream, &message->actions[i]);
}

/* K message_synchronous_actions_decode (@retail 0xb2860) */
static int synchronous_actions_decode(stream_t *stream, int32_t size, void *data)
{
	struct simulation_halo2_synchronous_actions *message = data;
	int result = 1;
	int32_t i;

	(void)size;
	message->action_sequence = (int32_t)bitstream_halo2_read_number(stream, LONG_BITS);
	message->acknowledged_update = (int32_t)bitstream_halo2_read_number(stream, LONG_BITS) - 1;
	message->is_out_of_sync = (unsigned char)bitstream_halo2_read_flag(stream);
	message->user_mask = bitstream_halo2_read_number(stream, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE);
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE; i++)
		if (message->user_mask & (1u << i))
			result = result && simulation_halo2_player_action_decode(stream, &message->actions[i]);
	return result && !bitstream_halo2_has_failed(stream) && message->action_sequence >= 0 && message->acknowledged_update >= NONE;
}

/* K message_synchronous_join_encode (@retail 0xb2980), _decode (@retail 0xb29a0) */
static void synchronous_join_encode(stream_t *stream, int32_t size, void const *data)
{
	struct simulation_halo2_synchronous_join const *message = data;

	(void)size;
	bitstream_halo2_write_number(stream, (uint32_t)message->starting_update_number, LONG_BITS);
}

static int synchronous_join_decode(stream_t *stream, int32_t size, void *data)
{
	struct simulation_halo2_synchronous_join *message = data;

	(void)size;
	message->starting_update_number = (int32_t)bitstream_halo2_read_number(stream, LONG_BITS);
	return !bitstream_halo2_has_failed(stream) && message->starting_update_number >= 0;
}

/* K message_synchronous_gamestate_encode (@retail 0xb29e0) */
static void synchronous_gamestate_encode(stream_t *stream, int32_t size, void const *data)
{
	struct simulation_halo2_synchronous_gamestate const *message = data;

	(void)size;
	write_checked(stream, (uint32_t)message->offset, CHUNK_OFFSET_BITS);
	write_checked(stream, (uint32_t)message->size, CHUNK_SIZE_BITS);
	if (message->size > 0)
		bitstream_halo2_write_buffer(stream, message->payload, message->size * 8);
}

/* K message_synchronous_gamestate_decode (@retail 0xb2a90): the payload
fills the message's size after the two fields */
static int synchronous_gamestate_decode(stream_t *stream, int32_t size, void *data)
{
	struct simulation_halo2_synchronous_gamestate *message = data;
	int valid;

	message->offset = (int32_t)bitstream_halo2_read_number(stream, CHUNK_OFFSET_BITS);
	message->size = (int32_t)bitstream_halo2_read_number(stream, CHUNK_SIZE_BITS);
	valid = !bitstream_halo2_has_failed(stream) && message->offset >= 0 && message->size >= 0 &&
		message->size <= MAXIMUM_MESSAGE_SIZE && size == message->size + SIMULATION_HALO2_GAMESTATE_HEADER_SIZE;
	if (valid && message->size > 0)
	{
		bitstream_halo2_read_buffer(stream, message->payload, message->size * 8);
		valid = !bitstream_halo2_has_failed(stream);
	}
	return valid;
}

void simulation_halo2_register_messages(struct network_halo2_message_table *table)
{
	network_messages_halo2_define(table, _network_halo2_message_synchronous_update, "synchronous-update", 0,
		(int32_t)sizeof(struct simulation_halo2_block), (int32_t)sizeof(struct simulation_halo2_block),
		synchronous_update_encode, synchronous_update_decode);
	network_messages_halo2_define(table, _network_halo2_message_synchronous_actions, "synchronous-actions", 0,
		(int32_t)sizeof(struct simulation_halo2_synchronous_actions), (int32_t)sizeof(struct simulation_halo2_synchronous_actions),
		synchronous_actions_encode, synchronous_actions_decode);
	network_messages_halo2_define(table, _network_halo2_message_synchronous_join, "synchronous-join", 0,
		(int32_t)sizeof(struct simulation_halo2_synchronous_join), (int32_t)sizeof(struct simulation_halo2_synchronous_join),
		synchronous_join_encode, synchronous_join_decode);
	network_messages_halo2_define(table, _network_halo2_message_synchronous_gamestate, "synchronous-gamestate", VARIABLE_SIZE_MESSAGE,
		SIMULATION_HALO2_GAMESTATE_HEADER_SIZE, MAXIMUM_MESSAGE_SIZE, synchronous_gamestate_encode, synchronous_gamestate_decode);
}

#endif

/* K simulation_controller_set_action (@retail 0x847d0): a local player's
action through the encoder and back, in a buffer the size of the record */
void simulation_halo2_player_action_quantize(struct simulation_halo2_player_action *action)
{
	unsigned char buffer[sizeof(struct simulation_halo2_player_action)];
	struct bitstream_halo2 stream;

	bitstream_halo2_set_buffer(&stream, buffer, (int32_t)sizeof(buffer));
	bitstream_halo2_begin_writing(&stream, 1);
	simulation_halo2_player_action_encode(&stream, action);
	bitstream_halo2_finish_writing(&stream);
	bitstream_halo2_begin_reading(&stream);
	simulation_halo2_player_action_decode(&stream, action);
}
