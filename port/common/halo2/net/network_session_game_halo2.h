/*
NETWORK_SESSION_GAME_HALO2.H

Halo 2's session (K c_network_game_session): one machine's view of a
party of up to 16 machines (the members), each with up to four players.
The host keeps the roster (the membership) and the settings (the
parameters) and sends them to the other machines (the peers) on their
channels, in full or as the changes since the version a peer has; a peer
joins, reports its machine and its players, follows the host's roster and
settings, and leaves. The observer (session_channel_observer_halo2.h)
keeps the channels. The dispatcher (session_message_dispatch_halo2.c)
brings the messages.

A host that leaves hands the session to a peer first (the handoff: it
proposes a successor, the peers agree, the successor takes over and the
peers confirm it); the peers of a host that is lost elect one of them
(each proposes a host in a peer map, and a machine that has every
remaining vote takes over).

What is ours for now: one session (the party, owner 0) where the Xbox
keeps three (the party, the one being joined, the match); no
reservations and no listener (System Link's custom games have none).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/network/network_session_records.h,
K/src/network/network_session_host_and_peers.cpp,
network_session_membership.cpp, network_session_player_add.cpp,
network_session_client.cpp (the game roster), session_message_dispatch.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef NETWORK_SESSION_GAME_HALO2_H
#define NETWORK_SESSION_GAME_HALO2_H

#include "network_messages_halo2.h"
#include "session_channel_observer_halo2.h"

/* K e_network_session_state */
enum
{
	_network_halo2_session_state_none,
	_network_halo2_session_state_joining,
	_network_halo2_session_state_leaving_join,
	_network_halo2_session_state_established,
	_network_halo2_session_state_leaving,
	_network_halo2_session_state_hosting,
	_network_halo2_session_state_disbanding,
	_network_halo2_session_state_host_handoff,
	_network_halo2_session_state_host_transition,
	_network_halo2_session_state_election,
	_network_halo2_session_state_disconnected,
	NETWORK_HALO2_SESSION_STATE_COUNT
};

#define NETWORK_HALO2_SESSION_STATE_IS_LIVE(state) \
	((state) > _network_halo2_session_state_leaving_join && (state) <= _network_halo2_session_state_host_transition)
#define NETWORK_HALO2_SESSION_STATE_IS_HOSTING(state) \
	((state) == _network_halo2_session_state_hosting || (state) == _network_halo2_session_state_disbanding || \
	(state) == _network_halo2_session_state_host_handoff || (state) == _network_halo2_session_state_host_transition)

/* K e_network_session_mode (the ones System Link uses) */
enum
{
	_network_halo2_session_mode_none,
	_network_halo2_session_mode_lobby,
	_network_halo2_session_mode_start_game,
	_network_halo2_session_mode_start_game_alternate,
	_network_halo2_session_mode_in_game,
	_network_halo2_session_mode_post_game,
};

/* K e_network_session_type, e_map_load_status, e_session_simulation_kind */
enum
{
	_network_halo2_session_type_offline,
	_network_halo2_session_type_system_link,
	_network_halo2_session_type_online,

	_network_halo2_map_load_status_none = 0,
	_network_halo2_map_load_status_failed,
	_network_halo2_map_load_status_copying,
	_network_halo2_map_load_status_ready,
	_network_halo2_map_load_status_in_game,

	_network_halo2_session_simulation_local = 0,
	_network_halo2_session_simulation_synchronous,
	_network_halo2_session_simulation_distributed,
};

/* K e_join_refusal (the rest of it) */
enum
{
	_network_halo2_join_refusal_member_without_channel = 5,
	_network_halo2_join_refusal_no_channel = 7,
	_network_halo2_join_refusal_canceled,
	_network_halo2_join_refusal_cancel_failed,
};

/* K s_session_member (0x10c) */
struct network_halo2_session_member
{
	struct network_halo2_member_identity identity;
	unsigned char properties_valid;
	unsigned char pad25[3];
	struct network_halo2_member_properties properties;
	struct network_halo2_session_id party_session_id;
	int32_t player_count;
	int32_t player_indices[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE];
};

/* K s_network_session_player (0x13c) */
struct network_halo2_session_player
{
	struct network_halo2_xuid identity; /* K user_id and user_flags */
	int32_t member_index;
	int32_t slot;
	int32_t controller_index; /* NONE until the player gives its settings */
	struct network_halo2_player_properties requested_properties;
	struct network_halo2_player_properties assigned_properties;
	int32_t voice_flags;
};

/* K s_network_session_membership */
struct network_halo2_session_membership
{
	int32_t version; /* NONE before the first roster */
	int32_t leader_index;
	int32_t member_count;
	struct network_halo2_session_member members[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t player_count;
	uint32_t player_mask;
	struct network_halo2_session_player players[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
};

/* K s_network_session_member_state */
struct network_halo2_session_member_state
{
	unsigned char is_initialized;
	unsigned char has_channel;
	unsigned char owes_mode_ack;
	unsigned char needs_reestablishment;
	int32_t channel_index;
	int32_t last_membership_version;
	int32_t last_parameters_version;
	int32_t join_time;
};

/* K s_network_session_joining_data, _leaving_join_data, _leaving_data */
struct network_halo2_session_joining
{
	int32_t host_channel_index;
	struct network_halo2_member_identity host_identity;
	struct network_halo2_address host_address;
	struct network_halo2_join_request request;
	int32_t start_time;
	int32_t channel_connected_time;
	int32_t request_count;
	int32_t request_time;
};

struct network_halo2_session_leaving_join
{
	struct network_halo2_member_identity host_identity;
	struct network_halo2_address host_address;
	struct network_halo2_member_identity member_identity;
	int32_t nonce[2];
	int32_t join_start_time;
	int32_t start_time;
	int32_t last_send_time;
};

struct network_halo2_session_leaving
{
	int32_t start_time;
	int32_t last_request_time;
};

/* K s_network_session_handoff_data (0x24): the host looks for a successor */
struct network_halo2_session_handoff
{
	unsigned char is_leaving; /* leave after the handoff, or disband when it fails */
	unsigned char pad01[3];
	uint32_t candidate_mask; /* the members still considered */
	int32_t search_start_time;
	int32_t selected_host_index; /* NONE while searching */
	unsigned char is_proposed;
	unsigned char pad11[3];
	int32_t proposal_time;
	uint32_t acknowledged_mask; /* the members that accepted the proposal */
	unsigned char is_committed;
	unsigned char pad1d[3];
	int32_t commit_time;
};

/* K s_network_session_transition_data (0x18): the new host waits for the peers */
struct network_halo2_session_transition
{
	unsigned char is_leaving;
	unsigned char should_find_better_host;
	unsigned char pad02[2];
	int32_t former_host_index;
	int32_t start_time;
	uint32_t notified_mask;
	uint32_t ready_mask;
	uint32_t leaving_mask;
};

/* K s_network_session_election_data (0x118): the peers of a lost host agree on a new one */
struct network_halo2_session_election
{
	int32_t start_time;
	int32_t send_time; /* the last proposal sent, zero at first */
	int32_t selection_time; /* the wait starts again when the choice or the votes change */
	int32_t selected_host_index;
	struct network_halo2_peer_map map;
	uint32_t participating_member_mask; /* roster indices: this machine and the peers with recent proposals */
	uint32_t failed_member_mask; /* the former host and the peers that dropped out */
	int32_t answer_times[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
};

/* K c_network_game_session (a host record: our own layout) */
/* K s_network_session_reservation (network_session_records.h): the host
holds a place for a player that is on its way */
struct network_halo2_session_reservation
{
	unsigned char active;
	unsigned char joined;
	unsigned char party_session_id[8];
	struct network_halo2_xuid identity;
	int32_t hopper_level; /* NONE outside a playlist */
	int32_t time; /* when it was made (ms) */
	int32_t timeout; /* ms, or NONE: it never ends */
};

struct network_halo2_game_session
{
	struct network_halo2_message_gateway *out_of_band_sender;
	struct network_halo2_observer *observer;
	int32_t owner_index;
	int32_t network_type; /* NONE at first */
	struct network_halo2_session_id session_id;
	unsigned char has_session_key;
	int32_t key_index;
	int32_t uses_local_addresses;
	int32_t host_member_index;
	int32_t pending_host_index;
	unsigned char has_membership_error;
	struct network_halo2_session_membership membership;
	struct network_halo2_session_membership baseline_membership; /* version NONE: the next roster whole */
	struct network_halo2_parameters_snapshot parameters; /* version NONE before the first settings */
	struct network_halo2_parameters_snapshot baseline_parameters;
	int32_t local_member_index;
	struct network_halo2_session_member_state member_states[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t state;
	union
	{
		int32_t established_time;
		struct network_halo2_session_joining joining;
		struct network_halo2_session_leaving_join leaving_join;
		struct network_halo2_session_leaving leaving;
		struct network_halo2_session_handoff handoff;
		struct network_halo2_session_transition transition;
		struct network_halo2_session_election election;
		int32_t disconnect_reason;
		unsigned char is_leaving_after_handoff; /* the first byte of both the handoff and the transition */
	} state_data;
	int32_t membership_change_count;
	int32_t user_reset_count;
	uint32_t refused_player_mask; /* K refused_players: the local slots the host refused */
	int32_t last_sync_reply_time;
	int32_t last_sync_request_time;
	unsigned char is_awaiting_mode_acks;
	int32_t previous_mode;
	int32_t mode_ack_start_time;
	struct network_halo2_session_reservation reservations[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t mode_acks_completed; /* (ours, for the log) the mode changes every member acknowledged */
	unsigned char has_clock_offset;
	int32_t clock_offset_milliseconds;
	int32_t creation_time;
};



/* ---------- life */

/* K network_session_initialize (@retail 0x59ad0) */
void network_halo2_session_initialize(struct network_halo2_game_session *session, int32_t owner_index,
	struct network_halo2_observer *observer, struct network_halo2_message_gateway *out_of_band_sender);
/* K network_session_host (@retail 0x59bd0): this machine hosts and leads; the identity is its XNADDR */
int network_halo2_session_host(struct network_halo2_game_session *session, int32_t network_type,
	struct network_halo2_member_identity const *identity, struct network_halo2_session_id const *session_id);
/* K network_session_join (@retail 0x59e50): one machine's players ask to join the host's session */
int network_halo2_session_join(struct network_halo2_game_session *session, int32_t network_type,
	struct network_halo2_session_id const *session_id, struct network_halo2_member_identity const *host,
	struct network_halo2_member_identity const *identity, int32_t player_count, struct network_halo2_xuid const *identities);
/* K c_network_game_session::leave (@retail 0x5a400), network_session_close (@retail 0x5a520) */
void network_halo2_session_leave(struct network_halo2_game_session *session, int immediately);
void network_halo2_session_close(struct network_halo2_game_session *session);
/* K network_session_run_state (@retail 0x5a090): once a frame */
void network_halo2_session_run_state(struct network_halo2_game_session *session);

/* ---------- this machine's requests */

/* K network_session_set_local_properties (@retail 0x5a790) */
int network_halo2_session_set_local_properties(struct network_halo2_game_session *session,
	struct network_halo2_member_properties const *properties);
/* K network_session_player_add (@retail 0x5a880) */
int network_halo2_session_player_add(struct network_halo2_game_session *session, int32_t slot, struct network_halo2_xuid const *identity,
	int32_t controller_index, struct network_halo2_player_properties const *properties, int32_t voice_flags);
/* K network_session_player_set_properties (@retail 0x5a9c0) */
int network_halo2_session_player_set_properties(struct network_halo2_game_session *session, int32_t slot,
	struct network_halo2_player_properties const *properties, int32_t controller_index, int32_t voice_flags);
/* K network_session_host_set_player_properties (@retail 0x5aed0) */
int network_halo2_session_host_set_player_properties(struct network_halo2_game_session *session, int32_t player_index,
	struct network_halo2_player_properties const *properties);
/* K network_session_set_mode (@retail 0x5a220) and the settings the host sets */
void network_halo2_session_set_mode(struct network_halo2_game_session *session, int32_t mode);
/* the lobby's countdown (K network_session_request_countdown_change,
_stop_countdown, session_get_countdown: NONE unless it runs) and the host's
next game (K network_session_host_prepare_game) */
int network_halo2_session_request_countdown_change(struct network_halo2_game_session *session, int start, int32_t countdown,
	int32_t mode, uint32_t const *delaying_player_id);
int network_halo2_session_stop_countdown(struct network_halo2_game_session *session);
int32_t network_halo2_session_countdown(struct network_halo2_game_session const *session);
void network_halo2_session_host_prepare_game(struct network_halo2_game_session *session);
/* K network_session_build_game_roster: the host's roster of the next game, in the parameters; true while hosting */
int network_halo2_session_build_game_roster(struct network_halo2_game_session *session);
/* K s_session_search_result: a session a search found */
enum { NETWORK_HALO2_SEARCH_RESULT_COUNT = 16 };
struct network_halo2_search_result
{
	int used;
	int32_t time_found;
	struct network_halo2_session_description description;
};

/* the System Link search (K session_search_lists.cpp): a query to every
machine now and every 1.5 seconds while it is on; the sessions that answered
in the last two seconds (NULL when no search is on) */
void network_halo2_system_link_search_start(struct network_halo2_session_id const *search_id);
void network_halo2_system_link_search_stop(void);
void network_halo2_system_link_search_update(struct network_halo2_message_gateway *gateway);
struct network_halo2_search_result const *network_halo2_system_link_search_results(void);
/* K network_session_build_browser_summary: the session's listing for the search replies; true if it is live */
int network_halo2_session_build_browser_summary(struct network_halo2_game_session const *session,
	struct network_halo2_session_description *output);
/* K network_session_build_game_roster (@retail 0x6e720): the host's game roster in its settings */
int network_halo2_session_build_game_roster(struct network_halo2_game_session *session);

/* ---------- queries */

int network_halo2_session_is_host(struct network_halo2_game_session const *session);
int network_halo2_session_is_live(struct network_halo2_game_session const *session);
int network_halo2_session_has_begun_leaving(struct network_halo2_game_session const *session);
/* K network_session_find_member_by_channel (@retail 0x5f5c0), _find_member (@retail 0x5f760),
_find_member_by_address (@retail 0x5f6a0), _find_member_by_connection */
int32_t network_halo2_session_find_member_by_channel(struct network_halo2_game_session const *session, int32_t channel_index);
int32_t network_halo2_session_find_member(struct network_halo2_game_session const *session,
	struct network_halo2_member_identity const *identity);
int32_t network_halo2_session_find_member_by_address(struct network_halo2_game_session const *session,
	struct network_halo2_address const *address);
int32_t network_halo2_session_find_member_by_connection(struct network_halo2_game_session const *session, int32_t connection_index);
/* K network_session_connection_is_host (@retail 0x5f600), _address_is_host (@retail 0x5f7c0) */
int network_halo2_session_connection_is_host(struct network_halo2_game_session const *session, int32_t connection_index);
int network_halo2_session_address_is_host(struct network_halo2_game_session const *session, struct network_halo2_address const *address);
/* the session's time (K network_session_time_since_start, @retail 0x758c0) */
int32_t network_halo2_session_time_since_start(struct network_halo2_game_session const *session);
/* a member's channel index's member, from a message's connection: the
member's channel established */
int network_halo2_session_member_channel_established(struct network_halo2_game_session const *session, int32_t member_index);
/* K network_session_send_to_member (@retail 0x62d20): on the channel */
void network_halo2_session_send_to_member_channel(struct network_halo2_game_session *session, int32_t member_index, int32_t message_type,
	void const *message);

/* ---------- the messages (K network_session_handle_*) */

int network_halo2_session_handle_join_request(struct network_halo2_game_session *session, struct network_halo2_joining_request const *message,
	struct network_halo2_address const *address);
void network_halo2_session_handle_join_abort(struct network_halo2_game_session *session, struct network_halo2_address const *address,
	struct network_halo2_session_id const *message);
void network_halo2_session_handle_join_refuse(struct network_halo2_game_session *session, struct network_halo2_address const *address);
void network_halo2_session_handle_leave(struct network_halo2_game_session *session, struct network_halo2_address const *address);
void network_halo2_session_handle_leave_acknowledge(struct network_halo2_game_session *session,
	struct network_halo2_address const *address);
int network_halo2_session_handle_session_disband(struct network_halo2_game_session *session, struct network_halo2_address const *address);
int network_halo2_session_handle_session_boot(struct network_halo2_game_session *session, struct network_halo2_address const *address);
int network_halo2_session_handle_time_synchronize(struct network_halo2_game_session *session,
	struct network_halo2_time_synchronize const *message, struct network_halo2_address const *address);
int network_halo2_session_handle_membership_update(struct network_halo2_game_session *session,
	struct network_halo2_membership_update const *update);
int network_halo2_session_handle_peer_properties(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_peer_properties const *message);
int network_halo2_session_handle_peer_establish(struct network_halo2_game_session *session, int32_t connection_index);
int network_halo2_session_handle_host_decline(struct network_halo2_game_session *session, int32_t connection_index);
int network_halo2_session_handle_player_add(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_player_add const *message);
int network_halo2_session_handle_player_refuse(struct network_halo2_game_session *session, struct network_halo2_player_refuse const *message);
int network_halo2_session_handle_player_remove(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_player_remove const *message);
int network_halo2_session_handle_player_properties(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_player_properties_message const *message);
int network_halo2_session_handle_parameters_update(struct network_halo2_game_session *session,
	struct network_halo2_parameters_update const *update);
/* the change of host (K network_session_host_and_peers.cpp) */
int network_halo2_session_handle_host_handoff(struct network_halo2_game_session *session, struct network_halo2_handoff const *message);
int network_halo2_session_handle_host_handoff_acknowledge(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_handoff const *message);
void network_halo2_session_handle_host_transition(struct network_halo2_game_session *session, int32_t connection_index);
int network_halo2_session_handle_host_reestablish(struct network_halo2_game_session *session, struct network_halo2_address const *address);
int network_halo2_session_handle_peer_ready(struct network_halo2_game_session *session, int32_t connection_index);
/* K network_session_handle_election (@retail 0x5e7f0): true if no refusal is due; else the reason (and the
host this machine follows, when has_host_identity) */
int network_halo2_session_handle_election(struct network_halo2_game_session *session, struct network_halo2_address const *address,
	struct network_halo2_election const *message, int32_t *refusal_reason, int *has_host_identity,
	struct network_halo2_member_identity *host_identity);
int network_halo2_session_handle_election_refuse(struct network_halo2_game_session *session, struct network_halo2_address const *address);
int network_halo2_session_handle_countdown_timer(struct network_halo2_game_session *session,
	struct network_halo2_countdown_timer const *message, int32_t connection_index);
int network_halo2_session_handle_mode_acknowledge(struct network_halo2_game_session *session,
	struct network_halo2_mode_acknowledge const *message, int32_t connection_index);

/* ---------- the settings (network_session_parameters_halo2.c) */

/* K network_session_build_parameters_update (@retail 0x609e0), _merge_parameters_update (@retail 0x5d5a0) */
void network_halo2_session_build_parameters_update(struct network_halo2_game_session const *session,
	struct network_halo2_parameters_snapshot const *current, struct network_halo2_parameters_snapshot const *previous,
	struct network_halo2_parameters_update *update);
int network_halo2_session_merge_parameters_update(struct network_halo2_game_session const *session,
	struct network_halo2_parameters_update const *update, struct network_halo2_parameters_snapshot *output);

/* K c_session_message_dispatcher (session_message_dispatch_halo2.c): a
message from an address (the gateway) or on a connection to the session's
handlers; false for one that isn't the session's (the simulation's, the
caller's) */
int network_halo2_session_dispatch_from_address(struct network_halo2_game_session *session, struct network_halo2_address const *address,
	int32_t type, void const *message);
int network_halo2_session_dispatch_connection(struct network_halo2_game_session *session, int32_t connection_index, int32_t type,
	void const *message);

/* the names, for the log */
extern char const *const network_halo2_session_state_names[NETWORK_HALO2_SESSION_STATE_COUNT];

#endif
