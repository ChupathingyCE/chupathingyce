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

#endif
