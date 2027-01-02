/*
NETWORK_HALO2.H

Halo 2's network layer (README.md): the only header the rest of the engine
includes from here: the bit stream, the messages, the transport, the
link, the connections and their streams, the session and the synchronous
game's updates.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef NETWORK_HALO2_H
#define NETWORK_HALO2_H

#include "bitstream_halo2.h"
#include "network_messages_halo2.h"
#include "network_transport_halo2.h"
#include "network_link_halo2.h"
#include "network_streams_halo2.h"
#include "link_connection_halo2.h"
#include "simulation_update_halo2.h"

/* ---------- the session (network_session_halo2.c) */

/* from HALO_H2_NET (host, or join:<address>), HALO_H2_NET_NAME and the
lab's HALO_H2_NET_LAB, HALO_H2_NET_LAB_BASE; 0 when there is no session */
int network_halo2_start_from_environment(void);
int network_halo2_active(void);
/* once a frame: packets in, the session's sends, packets out */
void network_halo2_update(void);
/* the connections' packets and the gateway's out now */
void network_halo2_flush(void);
/* a peer leaves, a host disbands; the link closed */
void network_halo2_stop(void);
int network_halo2_session_members(void);
int network_halo2_session_players(void);

/* (ours) the wire this run speaks: "lab", "plain" or "por2" (Kirk's PC
build's, por2/por2_halo2.h) */
char const *network_halo2_wire_name(void);
/* (ours) whether a machine of the session (its member index) gets Delta's
extras: verified names, nameplates, badges, grants. Never on Kirk's PC wire:
its machines play the way a Legacy machine plays a Halo 1 game, the game
itself whole and none of the extras. Nothing in Halo 2 asks Delta yet (S15),
so it is 0 on every wire for now; the extras, when they come, ask it first */
int network_halo2_machine_has_delta_extras(int32_t member_index);

/* ---------- the synchronous game */

/* the game's machines and players (K s_game_roster_machines and the
s_session_player records of network_session_build_game_roster) */
struct network_halo2_game_player
{
	unsigned char active;
	int16_t machine_user_index;
	int32_t controller;
	struct network_halo2_machine_address machine;
	struct network_halo2_xuid id;
	struct network_halo2_player_properties properties;
};

struct network_halo2_game_roster
{
	uint32_t machine_mask;
	struct network_halo2_machine_address machines[SIMULATION_HALO2_MACHINE_LIMIT];
	struct network_halo2_machine_address local_machine;
	struct network_halo2_game_player players[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t initial_random_state; /* the game's seed, from the host's start-game settings (K network_session_start_game) */
	/* the game's id, the session's (K network_session_start_game: session->get_game_id() into the options' game_id) */
	int32_t game_id_low;
	int32_t game_id_high;
	/* the game's map and rules, the session's (K network_session_start_game's options) */
	int32_t campaign_id; /* NONE: multiplayer */
	int32_t map_id;
	char scenario_path[NETWORK_HALO2_SCENARIO_PATH_LENGTH];
	struct network_halo2_game_variant multiplayer_rules;
};

/* before the map loads: the game through the session's modes; the host's
leader counts down once HALO_H2_NET_PLAYERS machines are ready and the host
starts the game (each is told tick 0 comes next); a peer waits until its
game launched and it is told. The game's roster out; false: no game */
int network_halo2_wait_for_game(struct network_halo2_game_roster *roster);
/* (ours, a lab aid) the variant (K s_game_variant, 0x130) the headless
leader sets once before its countdown; NULL none */
void network_halo2_set_lab_variant(void const *variant);
/* the same with the lobby's screen: frame(context) runs once a pass in place
of the wait (the menus drawn and their input taken), and the countdown
starts only when a player asks for it there (network_lobby_halo2.h); no lab
leader */
int network_halo2_wait_for_game_in_lobby(struct network_halo2_game_roster *roster, void (*frame)(void *context), void *context);
/* (the host's) a remote player's last action, if it is valid and recent */
int network_halo2_remote_action(struct network_halo2_machine_address const *machine, int32_t user_index, int32_t game_time,
	float seconds_per_tick, struct simulation_halo2_player_action *action);
/* before each tick: the host sends the tick (the players in player_mask
with their actions) to the machines in the game; a peer sends its local
users' actions and waits for the host's tick, checking it against its own
(the tick, the game time, the seed). The tick to run (its actions and
machines) in applied; false: no tick (the session is gone, or nothing came
in time); NETWORK_HALO2_TICK_AS_HOST: the session made this peer its host,
so the caller gathers every player's actions and calls again */
enum { NETWORK_HALO2_TICK_AS_HOST = 2 };
int network_halo2_begin_tick(int32_t tick, int32_t game_time, uint32_t random_seed, uint32_t player_mask,
	struct simulation_halo2_player_action const *actions, uint32_t local_user_mask,
	struct simulation_halo2_player_action const *local_actions, struct simulation_halo2_block *applied);
/* a peer runs its ticks on the host's (no pacing of its own) */
int network_halo2_synchronous_client(void);

#endif
