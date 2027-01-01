/*
SIMULATION_UPDATE_HALO2.H

Halo 2's tick update: what the host of a synchronous game sends its
clients for each tick (K s_simulation_block_data, 0x4048 bytes), the
players' actions in it, and their codecs. A synchronous client runs a tick
only when the host's update for it has come, so every machine runs the
same ticks with the same input.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/network/
simulation/simulation_update_encoding.cpp, simulation_position_encoding.cpp
(the machine list), K/src/players/player_lifecycle.cpp (an action's
defaults and its checks), with the records of K/include/players/
player_action.h and K/include/network/simulation/simulation_view_records.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef SIMULATION_UPDATE_HALO2_H
#define SIMULATION_UPDATE_HALO2_H

#include "bitstream_halo2.h"
#include "network_messages_halo2.h"

enum
{
	SIMULATION_HALO2_PLAYER_LIMIT = 16, /* K k_variant_player_limit */
	SIMULATION_HALO2_MACHINE_LIMIT = 16, /* K k_machine_mask_bits */
	SIMULATION_HALO2_PLAYER_UPDATE_CAPACITY = 64,
	SIMULATION_HALO2_ACTOR_CAPACITY = 16,
	SIMULATION_HALO2_ACTOR_STATE_BYTES = 0x7C,
	SIMULATION_HALO2_BLOCK_SIZE = 0x4048,
};

/* K e_interaction_kind (the ones the codec tells apart) */
enum
{
	_simulation_halo2_interaction_none = 0,
	_simulation_halo2_interaction_weapon = 1,
	_simulation_halo2_interaction_friendly_occupied_seat = 4,
	_simulation_halo2_interaction_available_seat = 5,
	_simulation_halo2_interaction_boarding_seat = 6,
	_simulation_halo2_interaction_objective_weapon = 7,
	SIMULATION_HALO2_INTERACTION_KIND_COUNT = 9,
};

/* K's what an s_simulation_player_update does to a player slot */
enum
{
	_simulation_halo2_player_change_leave,
	_simulation_halo2_player_change_swap,
	_simulation_halo2_player_change_remove,
	_simulation_halo2_player_change_add,
	_simulation_halo2_player_change_configuration,
	SIMULATION_HALO2_PLAYER_CHANGE_COUNT
};

/* K s_player_action (0x5c) */
struct simulation_halo2_player_action
{
	uint32_t buttons;
	float facing_yaw;
	float facing_pitch;
	float throttle_i;
	float throttle_j;
	float main_weapon_pressure;
	float offhand_weapon_pressure;
	union
	{
		uint16_t flags;
		struct
		{
			unsigned char low_flags;
			unsigned char confirm_flags;
		} flag_bytes;
	} interaction;
	int16_t weapon_set_identifier;
	int8_t weapon_index;
	int8_t secondary_weapon_index;
	int16_t next_grenade_index;
	int16_t desired_zoom_level;
	unsigned char unknown26[2];
	/* K s_player_action_target */
	int16_t target_kind;
	union
	{
		int16_t vehicle_seat_index;
		unsigned char weapon_flags;
	} target_detail;
	int32_t target_index;
	int32_t melee_target_index;
	int32_t target_object_index;
	int32_t target_marker_index;
	int32_t aimed_player_index;
	float target_point[3];
	/* K s_player_targeting_weights */
	int16_t targeting_flags;
	unsigned char unknown4e[2];
	float primary_score;
	float secondary_score;
	unsigned char shows_on_motion_sensor;
	unsigned char unknown59[3];
};

/* K s_simulation_machine_list (0x64) */
struct simulation_halo2_machine_list
{
	uint32_t mask;
	struct network_halo2_machine_address machines[SIMULATION_HALO2_MACHINE_LIMIT];
};

/* K s_simulation_player_update (0xc8) */
struct simulation_halo2_player_update
{
	int32_t player_index;
	uint32_t key[3];
	int32_t type;
	struct network_halo2_machine_address machine;
	unsigned char unknown1a[2];
	int32_t user_index;
	int32_t controller_index;
	unsigned char has_left_game;
	unsigned char unknown25[3];
	struct network_halo2_player_properties configuration;
	int32_t other_player_index;
	uint32_t other_key[3];
};

/* K s_simulation_block_data: s_simulation_tick_controls (0xdd0), then the
roster's changes and the tick's fields (0x4048) */
struct simulation_halo2_block
{
	int32_t tick_sequence;
	unsigned char running; /* (the host's alone: not sent) */
	unsigned char unknown05[3];
	uint32_t player_mask;
	struct simulation_halo2_player_action actions[SIMULATION_HALO2_PLAYER_LIMIT];
	uint32_t actor_mask;
	int32_t actor_indices[SIMULATION_HALO2_ACTOR_CAPACITY];
	unsigned char actor_states[SIMULATION_HALO2_ACTOR_CAPACITY][SIMULATION_HALO2_ACTOR_STATE_BYTES];
	unsigned char has_machine_changes;
	unsigned char unknowndd1[3];
	struct simulation_halo2_machine_list machine_list;
	int32_t player_update_count;
	struct simulation_halo2_player_update player_updates[SIMULATION_HALO2_PLAYER_UPDATE_CAPACITY];
	unsigned char run_save_callbacks;
	unsigned char unknown403d[3];
	int32_t game_time;
	uint32_t random_seed;
};

/* K s_synchronous_actions_message (0x180): a client's local players'
actions and the last host tick it applied */
struct simulation_halo2_synchronous_actions
{
	int32_t action_sequence;
	int32_t acknowledged_update;
	unsigned char is_out_of_sync;
	unsigned char unknown09[3];
	uint32_t user_mask;
	struct simulation_halo2_player_action actions[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE];
};

/* K s_synchronous_join_message: the first tick after the saved game */
struct simulation_halo2_synchronous_join
{
	int32_t starting_update_number;
};

/* K s_synchronous_gamestate_message: a piece of the compressed saved game
(its header, then size bytes); a size of zero ends it, the offset the whole */
struct simulation_halo2_synchronous_gamestate
{
	int32_t offset;
	int32_t size;
	unsigned char payload[1];
};
enum { SIMULATION_HALO2_GAMESTATE_HEADER_SIZE = 8 };

/* what the decoder asks of the game (K g_object_headers, g_player_records):
the object table's size (0: no table yet), and a player slot's identifier,
the high half of its index (0: no table of players yet) */
struct simulation_halo2_game
{
	int32_t (*object_maximum_count)(void);
	int (*player_identifier)(int32_t slot, int16_t *identifier);
};

void simulation_halo2_set_game(struct simulation_halo2_game const *game);

/* K player_action_initialize (@retail 0x14d040), player_action_input_has_valid_values (@retail 0x14d0a0) */
void simulation_halo2_player_action_initialize(struct simulation_halo2_player_action *action);
int simulation_halo2_player_action_is_valid(struct simulation_halo2_player_action const *action);
/* K player_action_encode (@retail 0x86f90), player_action_decode (@retail 0x874c0) */
void simulation_halo2_player_action_encode(struct bitstream_halo2 *stream, struct simulation_halo2_player_action const *action);
int simulation_halo2_player_action_decode(struct bitstream_halo2 *stream, struct simulation_halo2_player_action *action);
/* K simulation_controller_set_action (@retail 0x847d0), a synchronous
game's local player: the action encoded and decoded, so it has a sent one's
precision */
void simulation_halo2_player_action_quantize(struct simulation_halo2_player_action *action);
/* K simulation_update_encode (@retail 0x87d00), simulation_update_decode (@retail 0x87e90) */
void simulation_halo2_update_encode(struct bitstream_halo2 *stream, struct simulation_halo2_block const *block);
int simulation_halo2_update_decode(struct bitstream_halo2 *stream, struct simulation_halo2_block *block);

/* K network_message_types_register_synchronous (@retail 0xb2b30):
synchronous-update, -actions, -join and -gamestate */
void simulation_halo2_register_messages(struct network_halo2_message_table *table);

#endif
