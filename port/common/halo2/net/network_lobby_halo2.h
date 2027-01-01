/*
NETWORK_LOBBY_HALO2.H

Halo 2's lobby, as the menus ask the session (README.md): what the lobby
shows and the leader's start. The one net header the interface's screens
include (port/common/halo2/ui/screens_halo2.c); the session stays behind it,
in network_session_halo2.c. Kirk's K/src/menus_and_screens/session_lobby.cpp,
network_session_screens.cpp and the network interface of
K/src/network/session_local_users.cpp.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef NETWORK_LOBBY_HALO2_H
#define NETWORK_LOBBY_HALO2_H

#include <stdint.h>

enum
{
	/* K e_session_menu_state (session_lobby.h): the part of the menus that
	fits the session */
	_network_halo2_session_menu_none = 0,
	_network_halo2_session_menu_browser,
	_network_halo2_session_menu_matchmaking,
	_network_halo2_session_menu_lobby,
	_network_halo2_session_menu_playing,
	_network_halo2_session_menu_unused_5,
	_network_halo2_session_menu_results,
	_network_halo2_session_menu_joining,

	/* K e_lobby_status (session_lobby.h), the ones a System Link custom game
	gives */
	_network_halo2_lobby_status_no_party = 0,
	_network_halo2_lobby_status_not_in_lobby = 1,
	_network_halo2_lobby_status_loading_map = 4,
	_network_halo2_lobby_status_map_failed_elsewhere,
	_network_halo2_lobby_status_map_failed_here,
	_network_halo2_lobby_status_wrong_players_or_teams,
	_network_halo2_lobby_status_waiting_for_leader,
	_network_halo2_lobby_status_ready,
	_network_halo2_lobby_status_counting_down,

	/* K session_lobby.h */
	NETWORK_HALO2_COUNTDOWN_LEAST_SECONDS = 3, /* k_countdown_least_seconds */
	NETWORK_HALO2_COUNTDOWN_RESTART_SECONDS = 10, /* k_countdown_restart_seconds */
	NETWORK_HALO2_COUNTDOWN_STEP_SECONDS = 1, /* k_countdown_step_seconds */
};

/* K session_lobby_get_menu_state (@retail 0x19a279) */
int32_t network_halo2_lobby_menu_state(void);
/* K session_lobby_get_status (@retail 0x19a2ce), without progress */
int32_t network_halo2_lobby_status(void);
/* K network_session_manager_is_leader (@retail 0x592f0) */
int network_halo2_lobby_is_leader(void);
/* K network_session_interface_local_is_lobby_leader (@retail 0x63f00) */
int network_halo2_lobby_local_is_lobby_leader(void);
/* K session_lobby_countdown_seconds (@retail 0x19a8d0) */
int32_t network_halo2_lobby_countdown_seconds(void);
/* K session_lobby_is_counting_down_starting_or_playing (@retail 0x19a902) */
int network_halo2_lobby_is_counting_down_starting_or_playing(void);
/* K session_lobby_advance_countdown (@retail 0x19a78e) for the local user
(ours: the machine's one player, user 0) */
int network_halo2_lobby_advance_countdown(int32_t countdown, int32_t minimum);
/* K session_lobby_interrupt_countdown (@retail 0x19a7e9) */
int network_halo2_lobby_interrupt_countdown(int32_t seconds);
/* K session_lobby_start_countdown (@retail 0x25106c): true if the request
was made (the caller plays the error sound outside the countdown) */
int network_halo2_lobby_start_countdown(void);

/* ---------- the way to the lobby: the squad browser, hosting, joining,
leaving, and the party's players (the menus' own path, HALO_H2_NET=menu) */

enum
{
	NETWORK_HALO2_LOBBY_NAME_LENGTH = 32, /* the description's names (NETWORK_HALO2_PLAYER_NAME_LENGTH) */
	NETWORK_HALO2_LOBBY_PLAYER_LIMIT = 16, /* K k_session_description_maximum_players */
};

/* a squad the System Link search found, as the browser shows it (K
s_session_description's fields) */
struct network_halo2_lobby_squad
{
	uint16_t name[NETWORK_HALO2_LOBBY_NAME_LENGTH];
	int32_t state; /* K e_session_manager_state */
	int32_t privacy; /* K e_network_session_privacy */
	int32_t engine_type;
	int32_t map_id;
	int32_t player_count;
	int32_t teams;
	uint16_t player_names[NETWORK_HALO2_LOBBY_PLAYER_LIMIT][NETWORK_HALO2_LOBBY_NAME_LENGTH];
	int16_t player_teams[NETWORK_HALO2_LOBBY_PLAYER_LIMIT];
	int own; /* this machine's own session (K: the host address is the title address) */
};

/* K transport_is_started: the network is up */
int network_halo2_lobby_network_available(void);
/* K session_search_menu_open (@retail 0x199b33) and session_search_menu_set_running
(@retail 0x199b5b): the System Link search on, for the browser */
void network_halo2_lobby_search_open(void);
/* K session_search_menu_close (@retail 0x199b45) */
void network_halo2_lobby_search_close(void);
/* K session_search_menu_next (@retail 0x199b6a): the next result after index
(NONE: the first), or NONE */
int32_t network_halo2_lobby_search_next(int32_t index);
/* K session_search_menu_get_description (@retail 0x199bbf): false without one */
int network_halo2_lobby_search_get(int32_t index, struct network_halo2_lobby_squad *squad);
/* K session_search_menu_join (@retail 0x199c47): false if it could not start */
int network_halo2_lobby_search_join(int32_t index);
/* K session_lobby_host_new_game (@retail 0x199df9) for System Link: the
machine hosts a new party; false if it could not */
int network_halo2_lobby_host_new_game(void);
/* K session_lobby_leave_both (@retail 0x199e2e), the party's part: a peer
leaves, a host hands the party over or disbands it */
void network_halo2_lobby_leave(void);
/* K session_lobby_set_names (@retail 0x199bef): the signed-in profile's name
is the machine's player's and the session's (ours: before hosting or joining) */
void network_halo2_lobby_set_local_name(uint16_t const *name);
/* the party's players in the roster's order (K network_session_interface_get_player_*):
the number, and one's name, team (NONE: none) and whether it is this machine's */
int32_t network_halo2_lobby_player_count(void);
int network_halo2_lobby_get_player(int32_t index, uint16_t *name, int32_t *team, int *is_local);
/* K session_party_machine_count: the machines in the party, this one with them */
int32_t network_halo2_lobby_machine_count(void);
/* the game's K player_name_choose_random (@retail 0x7f5b0): the host gives
a player whose name another has a random name with it (K
player_name_choose_unique); NULL: the name asked for stays */
void network_halo2_lobby_set_random_name_proc(int (*proc)(uint16_t *name, int32_t capacity));
/* K session_party_get_leader's first player's name (the leader machine's
first player, as K parse_leader shows it); false with no party */
int network_halo2_lobby_get_leader_name(uint16_t *name);
/* the session's game variant's name (K get_game_variant()->name, as K
parse_variant shows it); false with no party. (Ours: the lobby's first
game is Slayer with an empty name until the defaults come, K
session_lobby_restore_custom_game) */
int network_halo2_lobby_get_variant_name(uint16_t *name);

/* ---------- the party's game: its map and variant (K session_lobby.cpp,
session_local_users.cpp, network_session_host_and_peers.cpp) */

enum
{
	NETWORK_HALO2_LOBBY_VARIANT_SIZE = 0x130, /* K sizeof(s_game_variant) */
	NETWORK_HALO2_LOBBY_SCENARIO_PATH_LENGTH = 0x80, /* the parameters' path */
	NETWORK_HALO2_LOBBY_HIGHEST_REQUESTED_TEAM = 16, /* K player_slot_state.cpp k_highest_requested_team */
};

/* K network_session_interface_get_map_selection (@retail 0x64970): the
live session's campaign id (NONE: multiplayer), map id and scenario path
(path may be NULL); false without a map */
int network_halo2_lobby_get_map(int32_t *campaign_id, int32_t *map_id, char *path);
/* K network_session_interface_set_map_selection_and_stop_countdown
(@retail 0x63ff0) with K network_session_parameters_set_map_selection
(@retail 0x5b790): the lobby's leader asks for a map and the countdown's
stop; true if both were asked. (Ours: the leader is the host; a leader
that isn't asks nothing yet, the parameters-request isn't handled) */
int network_halo2_lobby_set_map(int32_t campaign_id, int32_t map_id, char const *path);
/* K network_session_interface_get_game_variant (@retail 0x649c0): the
live session's rules (K s_game_variant, NETWORK_HALO2_LOBBY_VARIANT_SIZE
bytes) into variant; false outside a live session */
int network_halo2_lobby_get_variant(void *variant);
/* K set_team_choice_open's close: this machine's player asks for a team
(NONE for none), kept for its next requests; and the team it asks for */
int network_halo2_lobby_set_local_team(int32_t team);
int32_t network_halo2_lobby_local_team(void);
/* K network_session_interface_set_variant (@retail 0x64060) with K
network_session_parameters_set_game_variant (@retail 0x5b9d0) and
_set_simulation_kind (@retail 0x5b8e0): the leader's rules (NULL or an
inactive engine: none), the synchronous simulation and the countdown's
stop; true if all three were asked */
int network_halo2_lobby_set_variant(void const *variant);

#endif
