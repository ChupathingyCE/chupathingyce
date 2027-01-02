/*
NETWORK_SESSION_GAME_HALO2.C

Halo 2's session (network_session_game_halo2.h): hosting, joining and
leaving, the host's roster and its updates, the peers' reports of their
machines and players, the clock, and what a lost channel does.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/network/network_session_host_and_peers.cpp,
network_session_membership.cpp, network_session_player_add.cpp,
network_session_leave_query.cpp, network_session_state_queries.cpp,
network_tuning_defaults.cpp (the session's times).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "network_session_game_halo2.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef NONE
#define NONE -1
#endif

/* K network_configuration_set_session_defaults (network_tuning_defaults.cpp), in milliseconds */
enum
{
	SESSION_JOIN_REQUEST_RETRY_TIME = 1000,
	SESSION_JOIN_CHANNEL_WAIT_TIME = 8000,
	SESSION_JOIN_STATE_WAIT_TIME = 8000,
	SESSION_JOIN_ABORT_RETRY_TIME = 200,
	SESSION_JOIN_ABORT_WAIT_TIME = 1000,
	SESSION_MEMBER_PROPERTIES_GRACE_TIME = 6000,
	SESSION_LEAVE_REQUEST_WAIT_TIME = 1500,
	SESSION_LEAVE_REQUEST_RETRY_TIME = 500,
	SESSION_CLOCK_SYNC_REFRESH_TIME = 120000,
	SESSION_CLOCK_SYNC_RETRY_TIME = 5000,
	SESSION_QUERY_VERSION = 2, /* K k_session_query_version */
	SESSION_JOINING_HOST_INDEX = 0, /* K k_joining_host_index */
	SESSION_JOINING_LOCAL_INDEX = 1,
	SESSION_JOIN_CHANNEL_TIME_UNSET = 0,
	SESSION_TIME_SYNCHRONIZE_REQUEST = 0, /* K e_time_synchronize_type */
	SESSION_TIME_SYNCHRONIZE_REPLY = 1,
	SESSION_PEER_SEND_TIME = 0, /* K e_time_synchronize_time */
	SESSION_PEER_RECEIVE_TIME,
	SESSION_HOST_RECEIVE_TIME,
	SESSION_HOST_SEND_TIME,
	SESSION_PRIVACY_PRIVATE = 1, /* K _network_session_privacy_private */
};
#define SESSION_INITIAL_RANDOM_SEED 0xdeadbeef /* K k_session_initial_random_seed */
#define SESSION_DESCRIPTION_VERSION 2 /* K k_session_description_version */
#define SESSION_GAME_BUILD_NUMBER 0x2651 /* K k_game_build_number */
#define SESSION_PARTY_PURPOSE_OWN_GAME 1 /* K _party_purpose_own_game */

/* K e_session_send_route */
enum { SEND_ON_CHANNEL, SEND_TO_ADDRESS, SEND_BOTH_WAYS };

char const *const network_halo2_session_state_names[NETWORK_HALO2_SESSION_STATE_COUNT] =
{
	"none", "joining", "leaving join", "established", "leaving", "hosting", "disbanding", "host handoff",
	"host transition", "election", "disconnected",
};

static int32_t session_time_now(void)
{
	return network_halo2_clock_now();
}

static int32_t session_time_since(int32_t time)
{
	return network_halo2_clock_now() - time;
}

int network_halo2_session_is_host(struct network_halo2_game_session const *session)
{
	return NETWORK_HALO2_SESSION_STATE_IS_HOSTING(session->state);
}

int network_halo2_session_is_live(struct network_halo2_game_session const *session)
{
	return NETWORK_HALO2_SESSION_STATE_IS_LIVE(session->state);
}

/* K network_session_has_begun_leaving (network_session_leave_query.cpp) */
int network_halo2_session_has_begun_leaving(struct network_halo2_game_session const *session)
{
	switch (session->state)
	{
	case _network_halo2_session_state_leaving_join:
	case _network_halo2_session_state_leaving:
	case _network_halo2_session_state_disbanding:
		return 1;
	case _network_halo2_session_state_host_handoff:
	case _network_halo2_session_state_host_transition:
		return session->state_data.is_leaving_after_handoff;
	default:
		return 0;
	}
}

/* K network_session_is_ending_or_moving (@retail 0x5aea0) */
static int session_is_ending_or_moving(struct network_halo2_game_session const *session)
{
	return session->state == _network_halo2_session_state_host_handoff || session->state == _network_halo2_session_state_disbanding ||
		session->state == _network_halo2_session_state_host_transition;
}

static void session_enter_state(struct network_halo2_game_session *session, int32_t state)
{
	memset(&session->state_data, 0, sizeof(session->state_data));
	session->state = state;
}

int32_t network_halo2_session_time_since_start(struct network_halo2_game_session const *session)
{
	return session->has_clock_offset ? network_halo2_clock_now() + session->clock_offset_milliseconds : 0;
}

/* ---------- lookups (K network_session_find_*) */

int32_t network_halo2_session_find_member_by_channel(struct network_halo2_game_session const *session, int32_t channel_index)
{
	int32_t i;

	if (channel_index == NONE)
		return NONE;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		if (session->member_states[i].is_initialized && session->member_states[i].channel_index == channel_index)
			return i;
	return NONE;
}

int32_t network_halo2_session_find_member(struct network_halo2_game_session const *session,
	struct network_halo2_member_identity const *identity)
{
	int32_t i;

	if (session->state == _network_halo2_session_state_none || session->membership.version == NONE)
		return NONE;
	for (i = 0; i < session->membership.member_count; i++)
		if (!memcmp(identity, &session->membership.members[i].identity, sizeof(*identity)))
			return i;
	return NONE;
}

/* K network_session_find_member_by_machine (@retail 0x5f6f0) */
static int32_t session_find_member_by_machine(struct network_halo2_game_session const *session,
	struct network_halo2_machine_address const *address)
{
	int32_t i;

	if (session->state == _network_halo2_session_state_none || session->membership.version == NONE)
		return NONE;
	for (i = 0; i < session->membership.member_count; i++)
		if (!memcmp(session->membership.members[i].identity.bytes + NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET, address,
			sizeof(*address)))
			return i;
	return NONE;
}

/* K network_session_find_player (@retail 0x5f890) */
static int32_t session_find_player(struct network_halo2_game_session const *session, struct network_halo2_xuid const *identity)
{
	int32_t i;

	if (session->state == _network_halo2_session_state_none || session->membership.version == NONE)
		return NONE;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		if ((session->membership.player_mask & (1U << i)) &&
			!memcmp(identity, &session->membership.players[i].identity, sizeof(*identity)))
			return i;
	return NONE;
}

/* ---------- the host's reservations (K network_session_reservation_find.cpp, network_session_membership.cpp) */

enum { SESSION_JOIN_RESERVATION_TIME = 3000 }; /* K k_join_reservation_ms (network_tuning_defaults.cpp) */

/* K network_session_find_reservation (@retail 0x62f40): the player's first active one */
static struct network_halo2_session_reservation *session_find_reservation(struct network_halo2_game_session *session,
	struct network_halo2_xuid const *identity)
{
	int32_t i;

	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		if (session->reservations[i].active && !memcmp(&session->reservations[i].identity, identity, sizeof(*identity)))
			return &session->reservations[i];
	return NULL;
}

/* K network_session_add_reservation (@retail 0x62eb0): false if all 16 are in use; one for a player already there
starts filled */
static int session_add_reservation(struct network_halo2_game_session *session, struct network_halo2_xuid const *identity,
	unsigned char const *party_session_id, int32_t timeout, int32_t hopper_level)
{
	int32_t i;

	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		struct network_halo2_session_reservation *reservation = &session->reservations[i];

		if (reservation->active)
			continue;
		reservation->identity = *identity;
		reservation->time = network_halo2_clock_now();
		reservation->timeout = timeout;
		memcpy(reservation->party_session_id, party_session_id, sizeof(reservation->party_session_id));
		reservation->hopper_level = hopper_level;
		reservation->active = 1;
		reservation->joined = session_find_player(session, identity) != NONE;
		return 1;
	}
	return 0;
}

/* K network_session_expire_reservations (@retail 0x62de0) */
static void session_expire_reservations(struct network_halo2_game_session *session)
{
	int32_t i;

	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		struct network_halo2_session_reservation *reservation = &session->reservations[i];

		if (reservation->active && reservation->timeout != NONE &&
			(uint32_t)network_halo2_clock_elapsed(reservation->time) > (uint32_t)reservation->timeout)
			reservation->active = 0;
	}
}

/* the reservations not filled yet */
static int32_t session_pending_reservations(struct network_halo2_game_session const *session)
{
	int32_t i, pending = 0;

	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		pending += session->reservations[i].active && !session->reservations[i].joined;
	return pending;
}

/* K network_session_get_open_slot_count (@retail 0x62e30): the places open to players without a reservation */
static int32_t session_open_slot_count(struct network_halo2_game_session const *session)
{
	return session->parameters.max_player_count - session->membership.player_count - session_pending_reservations(session);
}

/* K network_session_players_fit (@retail 0x5afc0): unfilled reservations take room; unless
ignore_own_reservations, each incoming player with a reservation brings its place */
static int session_players_fit(struct network_halo2_game_session const *session, int32_t player_count, struct network_halo2_xuid const *identities,
	int ignore_own_reservations)
{
	int32_t own = 0, i;

	if (!ignore_own_reservations)
		for (i = 0; i < player_count; i++)
			own += session_find_reservation((struct network_halo2_game_session *)session, &identities[i]) != NULL;
	return player_count <= session->parameters.max_player_count - session->membership.player_count - session_pending_reservations(session) + own;
}

int32_t network_halo2_session_find_member_by_address(struct network_halo2_game_session const *session,
	struct network_halo2_address const *address)
{
	struct network_halo2_member_identity identity;

	if (session->state == _network_halo2_session_state_none || !session->has_session_key)
		return NONE;
	if (!network_halo2_security_resolve_address(address, session->uses_local_addresses, &identity))
		return NONE;
	return network_halo2_session_find_member(session, &identity);
}

int32_t network_halo2_session_find_member_by_connection(struct network_halo2_game_session const *session, int32_t connection_index)
{
	return network_halo2_session_find_member_by_channel(session,
		network_halo2_observer_find_channel(session->observer, session->owner_index, connection_index));
}

int network_halo2_session_connection_is_host(struct network_halo2_game_session const *session, int32_t connection_index)
{
	int32_t member_index;

	if (!network_halo2_session_is_live(session) && session->state != _network_halo2_session_state_joining)
		return 0;
	if (network_halo2_session_is_host(session))
		return 0;
	member_index = network_halo2_session_find_member_by_connection(session, connection_index);
	return member_index != NONE && member_index == session->host_member_index;
}

/* K network_session_address_is_joining_host (@retail 0x5f850), _address_is_join_abort_host: the saved
address, any port */
static int session_address_matches(struct network_halo2_address const *address, struct network_halo2_address const *saved)
{
	int16_t length = address->address_length < saved->address_length ? address->address_length : saved->address_length;

	return address->address_length > 0 && address->address_length == saved->address_length &&
		!memcmp(address, saved, (size_t)length);
}

static int session_address_is_joining_host(struct network_halo2_game_session const *session,
	struct network_halo2_address const *address)
{
	return session->state == _network_halo2_session_state_joining &&
		session_address_matches(address, &session->state_data.joining.host_address);
}

static int session_address_is_join_abort_host(struct network_halo2_game_session const *session,
	struct network_halo2_address const *address)
{
	return session->state == _network_halo2_session_state_leaving_join &&
		session_address_matches(address, &session->state_data.leaving_join.host_address);
}

int network_halo2_session_address_is_host(struct network_halo2_game_session const *session, struct network_halo2_address const *address)
{
	int32_t member_index;

	if (session_address_is_joining_host(session, address))
		return 1;
	if (!network_halo2_session_is_live(session) && session->state != _network_halo2_session_state_joining)
		return 0;
	member_index = network_halo2_session_find_member_by_address(session, address);
	return member_index != NONE && member_index != session->local_member_index && member_index == session->host_member_index;
}

int network_halo2_session_member_channel_established(struct network_halo2_game_session const *session, int32_t member_index)
{
	struct network_halo2_session_member_state const *state = &session->member_states[member_index];

	return state->has_channel && session->observer->channels[state->channel_index].state == _network_halo2_channel_state_established;
}

/* ---------- member records */

/* K network_session_member_state_initialize (@retail 0x5f900) */
static void session_member_state_initialize(struct network_halo2_game_session *session, int32_t member_index, int has_channel,
	int32_t channel_index)
{
	struct network_halo2_session_member_state *state = &session->member_states[member_index];

	memset(state, 0, sizeof(*state));
	state->is_initialized = 1;
	state->has_channel = (unsigned char)has_channel;
	state->channel_index = channel_index;
	state->last_membership_version = NONE;
	state->last_parameters_version = NONE;
	if (has_channel && session->is_awaiting_mode_acks)
		state->owes_mode_ack = 1;
	state->join_time = session_time_now();
}

/* K network_session_member_state_dispose (@retail 0x5f970) */
static void session_member_state_dispose(struct network_halo2_game_session *session, int32_t member_index)
{
	struct network_halo2_session_member_state *state = &session->member_states[member_index];

	if (state->channel_index != NONE && state->is_initialized)
		network_halo2_observer_remove_owner(session->observer, state->channel_index, session->owner_index);
	memset(state, 0, sizeof(*state));
	state->channel_index = NONE;
}

/* K network_session_add_member (@retail 0x5fbd0) */
static void session_add_member(struct network_halo2_game_session *session, int32_t member_index,
	struct network_halo2_member_identity const *identity, int has_channel, int32_t channel_index,
	struct network_halo2_session_id const *party_session_id)
{
	struct network_halo2_session_member *member = &session->membership.members[member_index];
	int32_t i;

	session->membership.member_count++;
	memset(member, 0, sizeof(*member));
	member->properties.map_load_status = _network_halo2_map_load_status_none;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE; i++)
		member->player_indices[i] = NONE;
	/* (K _online_nat_type_unknown, _hopper_map_status_unknown, _online_round_status_none: zero) */
	member->identity = *identity;
	if (party_session_id)
		member->party_session_id = *party_session_id;
	session_member_state_initialize(session, member_index, has_channel, channel_index);
}

/* K network_session_send_to_member (@retail 0x62d20), _send_to_members (@retail 0x62da0) */
static void session_send_to_member(struct network_halo2_game_session *session, int32_t member_index, int route, int32_t type,
	void const *message)
{
	struct network_halo2_session_member_state const *state = &session->member_states[member_index];

	if (!state->has_channel)
		return;
	if (route == SEND_ON_CHANNEL || (route == SEND_BOTH_WAYS &&
		session->observer->channels[state->channel_index].state == _network_halo2_channel_state_established))
		network_halo2_observer_send_message(session->observer, session->owner_index, state->channel_index, 0, type, message);
	if (route == SEND_TO_ADDRESS || route == SEND_BOTH_WAYS)
		network_halo2_observer_send_message(session->observer, session->owner_index, state->channel_index, 1, type, message);
}

void network_halo2_session_send_to_member_channel(struct network_halo2_game_session *session, int32_t member_index, int32_t message_type,
	void const *message)
{
	session_send_to_member(session, member_index, SEND_ON_CHANNEL, message_type, message);
}

static void session_send_to_members(struct network_halo2_game_session *session, int route, int32_t type, void const *message)
{
	int32_t i;

	for (i = 0; i < session->membership.member_count; i++)
		session_send_to_member(session, i, route, type, message);
}

static void session_send_to_host(struct network_halo2_game_session *session, int32_t type, void const *message)
{
	struct network_halo2_session_member_state const *state = &session->member_states[session->host_member_index];

	if (state->has_channel)
		network_halo2_observer_send_message(session->observer, session->owner_index, state->channel_index, 0, type, message);
}

static void session_roster_changed(struct network_halo2_game_session *session)
{
	session->membership.version++;
	session->membership_change_count++;
}

/* K network_session_add_player (@retail 0x600f0): on the host, the player's reservation is filled */
static void session_add_player(struct network_halo2_game_session *session, int32_t member_index, struct network_halo2_xuid const *xuid,
	int32_t player_index, int32_t slot)
{
	struct network_halo2_session_player *player = &session->membership.players[player_index];

	player->identity = *xuid;
	player->slot = slot;
	player->member_index = member_index;
	player->controller_index = NONE;
	memset(&player->requested_properties, 0, sizeof(player->requested_properties));
	memset(&player->assigned_properties, 0, sizeof(player->assigned_properties));
	session->membership.members[member_index].player_indices[slot] = player_index;
	session->membership.members[member_index].player_count++;
	session->membership.player_mask |= 1U << player_index;
	session->membership.player_count++;
	if (network_halo2_session_is_host(session))
	{
		struct network_halo2_session_reservation *reservation = session_find_reservation(session, xuid);

		if (reservation)
			reservation->joined = 1;
	}
}

/* K network_session_remove_player (@retail 0x60200): on the host, an active reservation holds the place again */
static void session_remove_player(struct network_halo2_game_session *session, int32_t player_index)
{
	struct network_halo2_session_player const *player = &session->membership.players[player_index];

	if (network_halo2_session_is_host(session))
	{
		struct network_halo2_session_reservation *reservation = session_find_reservation(session, &player->identity);

		if (reservation)
			reservation->joined = 0;
	}

	session->membership.members[player->member_index].player_indices[player->slot] = NONE;
	session->membership.members[player->member_index].player_count--;
	session->membership.player_mask &= ~(1U << player_index);
	session->membership.player_count--;
}

/* K network_session_check_mode_acknowledged (@retail 0x5a2e0) */
static void session_check_mode_acknowledged(struct network_halo2_game_session *session)
{
	int32_t i;

	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session) || !session->is_awaiting_mode_acks)
		return;
	for (i = 0; i < session->membership.member_count; i++)
		if (session->member_states[i].owes_mode_ack)
			return;
	session->is_awaiting_mode_acks = 0;
}

/* K network_session_remove_member (@retail 0x5fe20) */
static void session_remove_member(struct network_halo2_game_session *session, int32_t member_index)
{
	struct network_halo2_session_membership *membership = &session->membership;
	int32_t following = membership->member_count - member_index - 1, slot, i;

	for (slot = 0; slot < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE; slot++)
	{
		int32_t player_index = membership->members[member_index].player_indices[slot];

		if (player_index != NONE)
		{
			session_remove_player(session, player_index);
			session_roster_changed(session);
		}
	}
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		if ((membership->player_mask & (1U << i)) && membership->players[i].member_index > member_index)
			membership->players[i].member_index--;
	if (membership->leader_index == member_index)
		membership->leader_index = 0;
	session_member_state_dispose(session, member_index);
	if (following > 0)
	{
		memmove(&membership->members[member_index], &membership->members[member_index + 1],
			(size_t)following * sizeof(membership->members[0]));
		memmove(&session->member_states[member_index], &session->member_states[member_index + 1],
			(size_t)following * sizeof(session->member_states[0]));
		if (session->host_member_index > member_index)
			session->host_member_index--;
		if (session->local_member_index > member_index)
			session->local_member_index--;
		if (membership->leader_index > member_index)
			membership->leader_index--;
	}
	memset(&membership->members[membership->member_count - 1], 0, sizeof(membership->members[0]));
	memset(&session->member_states[membership->member_count - 1], 0, sizeof(session->member_states[0]));
	session->member_states[membership->member_count - 1].channel_index = NONE;
	membership->member_count--;
	session_roster_changed(session);
	session_check_mode_acknowledged(session);
}

/* K network_session_disband_member (@retail 0x5fda0) */
static void session_disband_member(struct network_halo2_game_session *session, int32_t member_index)
{
	struct network_halo2_session_id message = session->session_id;

	session_send_to_member(session, member_index, SEND_BOTH_WAYS, _network_halo2_message_session_disband, &message);
	session_remove_member(session, member_index);
}

/* K network_session_add_local_player (@retail 0x60000) (no listener): a reserved place or an open one */
static int32_t session_add_local_player(struct network_halo2_game_session *session, int32_t member_index, int32_t slot,
	struct network_halo2_xuid const *identity)
{
	int32_t player_index = session->membership.members[member_index].player_indices[slot], i;

	if (player_index != NONE)
	{
		if (!memcmp(&session->membership.players[player_index].identity, identity, sizeof(*identity)))
			return player_index;
		session_remove_player(session, player_index);
		session_roster_changed(session);
		player_index = NONE;
	}
	if (session_find_player(session, identity) == NONE &&
		(session_find_reservation(session, identity) || session_open_slot_count(session) > 0))
	{
		for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		{
			if (!(session->membership.player_mask & (1U << i)))
			{
				player_index = i;
				break;
			}
		}
		session_add_player(session, member_index, identity, player_index, slot);
		session_roster_changed(session);
	}
	return player_index;
}

/* ---------- states */

/* K network_session_reset_refusals_and_clock (@retail 0x62b40) */
static void session_reset_refusals_and_clock(struct network_halo2_game_session *session)
{
	session->user_reset_count++;
	session->refused_player_mask = 0;
	session->last_sync_reply_time = NONE;
	session->last_sync_request_time = NONE;
}

/* K network_session_reset_membership (@retail 0x60fa0) */
static void session_reset_membership(struct network_halo2_game_session *session, int reset_limits)
{
	int32_t i;

	memset(&session->baseline_membership, 0, sizeof(session->baseline_membership));
	session->baseline_membership.version = NONE;
	memset(&session->baseline_parameters, 0, sizeof(session->baseline_parameters));
	session->baseline_parameters.version = NONE;
	memset(session->reservations, 0, sizeof(session->reservations));
	session->is_awaiting_mode_acks = 0;
	session->pending_host_index = NONE;
	for (i = 0; i < session->membership.member_count; i++)
	{
		session->member_states[i].owes_mode_ack = 0;
		session->member_states[i].last_membership_version = NONE;
		session->member_states[i].last_parameters_version = NONE;
		session->member_states[i].needs_reestablishment = 0;
	}
	if (reset_limits)
	{
		session->parameters.max_member_count = NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION;
		session->parameters.max_player_count = NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION;
		session->parameters.version++;
	}
}

/* K network_session_enter_state_hosting (@retail 0x61390) */
static void session_enter_state_hosting(struct network_halo2_game_session *session)
{
	if (!NETWORK_HALO2_SESSION_STATE_IS_HOSTING(session->state))
	{
		int has_any_channel = 0;
		int32_t i;

		session_reset_membership(session, 1);
		for (i = 0; i < session->membership.member_count; i++)
		{
			session->member_states[i].owes_mode_ack = session->member_states[i].has_channel;
			if (session->member_states[i].has_channel)
				has_any_channel = 1;
		}
		if (has_any_channel)
		{
			session->previous_mode = session->parameters.mode;
			session->is_awaiting_mode_acks = 1;
			session->mode_ack_start_time = network_halo2_clock_now();
		}
		session->host_member_index = session->local_member_index;
	}
	session_enter_state(session, _network_halo2_session_state_hosting);
}

/* K network_session_send_time_synchronize (@retail 0x62990) */
static void session_send_time_synchronize(struct network_halo2_game_session *session)
{
	struct network_halo2_session_member_state const *member = &session->member_states[session->host_member_index];
	struct network_halo2_time_synchronize message;

	if (session->observer->channels[member->channel_index].state != _network_halo2_channel_state_established ||
		network_halo2_session_has_begun_leaving(session))
		return;
	if (session->last_sync_reply_time != NONE && session_time_since(session->last_sync_reply_time) <= SESSION_CLOCK_SYNC_REFRESH_TIME)
		return;
	if (session->last_sync_request_time != NONE && session_time_since(session->last_sync_request_time) <= SESSION_CLOCK_SYNC_RETRY_TIME)
		return;
	memset(&message, 0, sizeof(message));
	message.type = SESSION_TIME_SYNCHRONIZE_REQUEST;
	message.session_id = session->session_id;
	memset(message.times, 0xff, sizeof(message.times));
	network_halo2_observer_send_message(session->observer, session->owner_index, member->channel_index, 1,
		_network_halo2_message_time_synchronize, &message);
	session->last_sync_request_time = session_time_now();
}

/* K network_session_enter_state_established (@retail 0x612c0) */
static void session_enter_state_established(struct network_halo2_game_session *session)
{
	int32_t established_time = session_time_now();

	session->user_reset_count++;
	session->refused_player_mask = 0;
	session->last_sync_reply_time = NONE;
	session->last_sync_request_time = NONE;
	session_enter_state(session, _network_halo2_session_state_established);
	session->state_data.established_time = established_time;
	session_send_time_synchronize(session);
}

/* K network_session_release_key (@retail 0x5fb60), _set_key (@retail 0x5fb00) (no XNet key: the owner's
address lookups only) */
static void session_release_key(struct network_halo2_game_session *session)
{
	if (!session->has_session_key)
		return;
	session->observer->owners[session->owner_index].key_index = NONE;
	network_halo2_security_release_key(session->key_index);
	memset(&session->session_id, 0, sizeof(session->session_id));
	session->uses_local_addresses = NONE;
	session->has_session_key = 0;
}

static void session_set_key(struct network_halo2_game_session *session, int32_t uses_local_addresses,
	struct network_halo2_session_id const *id)
{
	session->has_session_key = 1;
	session->session_id = *id;
	session->uses_local_addresses = uses_local_addresses;
	network_halo2_security_set_key(session->key_index, id);
	network_halo2_observer_set_owner_key(session->observer, session->owner_index, session->key_index, id, uses_local_addresses);
}

void network_halo2_session_close(struct network_halo2_game_session *session)
{
	int32_t i;

	if (session->state == _network_halo2_session_state_none)
		return;
	network_halo2_session_leave(session, 1);
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		if (session->member_states[i].is_initialized)
			session_member_state_dispose(session, i);
	session->local_member_index = NONE;
	session->user_reset_count++;
	session->refused_player_mask = 0;
	session->last_sync_reply_time = NONE;
	session->last_sync_request_time = NONE;
	session->has_clock_offset = 0;
	session->is_awaiting_mode_acks = 0;
	session_release_key(session);
	memset(&session->session_id, 0, sizeof(session->session_id));
	session->has_membership_error = 0;
	session->host_member_index = NONE;
	memset(&session->membership, 0, sizeof(session->membership));
	session->membership.version = NONE;
	memset(&session->parameters, 0, sizeof(session->parameters));
	session->parameters.version = NONE;
	memset(session->reservations, 0, sizeof(session->reservations));
	session->state = _network_halo2_session_state_none;
}

/* K network_session_update_leaving_join (@retail 0x623e0) */
static void session_update_leaving_join(struct network_halo2_game_session *session)
{
	struct network_halo2_session_leaving_join *cancellation = &session->state_data.leaving_join;

	if (session_time_since(cancellation->last_send_time) > SESSION_JOIN_ABORT_RETRY_TIME)
	{
		struct network_halo2_join_abort message;

		memset(&message, 0, sizeof(message));
		message.session_id = session->session_id;
		message.nonce[0] = cancellation->nonce[0];
		message.nonce[1] = cancellation->nonce[1];
		network_message_gateway_halo2_queue(session->out_of_band_sender, &cancellation->host_address, _network_halo2_message_join_abort,
			&message);
		cancellation->last_send_time = session_time_now();
	}
}

/* K network_session_update_leaving (@retail 0x62480) */
static void session_update_leaving(struct network_halo2_game_session *session)
{
	struct network_halo2_session_leaving *leaving = &session->state_data.leaving;

	if (leaving->last_request_time == NONE || session_time_since(leaving->last_request_time) > SESSION_LEAVE_REQUEST_RETRY_TIME)
	{
		struct network_halo2_session_id message = session->session_id;

		session_send_to_member(session, session->host_member_index, SEND_BOTH_WAYS, _network_halo2_message_leave_session, &message);
		leaving->last_request_time = session_time_now();
	}
}

/* K network_session_leave_joining (@retail 0x61180) */
static void session_leave_joining(struct network_halo2_game_session *session)
{
	struct network_halo2_session_joining const joining = session->state_data.joining;
	struct network_halo2_session_leaving_join cancellation;
	int32_t i;

	memset(&cancellation, 0, sizeof(cancellation));
	cancellation.host_identity = joining.host_identity;
	cancellation.host_address = joining.host_address;
	cancellation.member_identity = joining.request.member_identity;
	cancellation.nonce[0] = joining.request.nonce[0];
	cancellation.nonce[1] = joining.request.nonce[1];
	cancellation.join_start_time = joining.start_time;
	cancellation.start_time = session_time_now();
	session_reset_refusals_and_clock(session);
	memset(&session->parameters, 0, sizeof(session->parameters));
	session->parameters.version = NONE;
	memset(&session->membership, 0, sizeof(session->membership));
	session->membership.version = NONE;
	session->host_member_index = NONE;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		if (session->member_states[i].is_initialized)
			session_member_state_dispose(session, i);
	session->local_member_index = NONE;
	session_enter_state(session, _network_halo2_session_state_leaving_join);
	session->state_data.leaving_join = cancellation;
	session_update_leaving_join(session);
}

/* K network_session_begin_leave (@retail 0x61330) */
static void session_begin_leave(struct network_halo2_game_session *session)
{
	session_enter_state(session, _network_halo2_session_state_leaving);
	session->state_data.leaving.start_time = session_time_now();
	session->state_data.leaving.last_request_time = NONE;
	session_update_leaving(session);
}

/* K network_session_disband (@retail 0x61450) */
static void session_disband(struct network_halo2_game_session *session)
{
	struct network_halo2_session_id message = session->session_id;

	session_send_to_members(session, SEND_BOTH_WAYS, _network_halo2_message_session_disband, &message);
	session_enter_state(session, _network_halo2_session_state_disbanding);
}

static void session_begin_host_handoff(struct network_halo2_game_session *session, int leave, int32_t peer_index);

void network_halo2_session_leave(struct network_halo2_game_session *session, int immediately)
{
	if (session->state == _network_halo2_session_state_none || network_halo2_session_has_begun_leaving(session) ||
		session->has_membership_error)
		return;
	switch (session->state)
	{
	case _network_halo2_session_state_established:
		session_begin_leave(session);
		break;
	case _network_halo2_session_state_joining:
		session_leave_joining(session);
		break;
	case _network_halo2_session_state_hosting:
	case _network_halo2_session_state_host_handoff:
		/* a host that leaves hands the session over first; at once, it disbands */
		if (immediately)
			session_disband(session);
		else if (session->state == _network_halo2_session_state_host_handoff)
			session->state_data.is_leaving_after_handoff = 1;
		else
			session_begin_host_handoff(session, 1, NONE);
		break;
	case _network_halo2_session_state_host_transition:
		session->state_data.is_leaving_after_handoff = 1;
		break;
	case _network_halo2_session_state_election:
		if (immediately)
		{
			/* the others' vote goes on without this machine */
			struct network_halo2_election_refuse message;

			memset(&message, 0, sizeof(message));
			message.session_id = session->session_id;
			message.reason = 10; /* K _election_refusal_closed */
			session_send_to_members(session, SEND_BOTH_WAYS, _network_halo2_message_election_refuse, &message);
			break;
		}
		network_halo2_session_close(session);
		break;
	case _network_halo2_session_state_disconnected:
		if (!immediately)
			network_halo2_session_close(session);
		break;
	default:
		break;
	}
}

/* ---------- the change of host (K network_session_host_and_peers.cpp,
network_session_membership.cpp, network_session_host_choice.cpp) */

static void session_send_membership_updates(struct network_halo2_game_session *session);
static void session_send_parameters_updates(struct network_halo2_game_session *session);
static void session_enter_state_election(struct network_halo2_game_session *session);

/* K network_configuration_set_session_defaults' times for a change of host (network_tuning_defaults.cpp), in milliseconds */
enum
{
	SESSION_HOST_PROPOSAL_WAIT_TIME = 3000,
	SESSION_SUCCESSOR_SEARCH_TIME = 10000,
	SESSION_HOST_COMMIT_WAIT_TIME = 10000,
	SESSION_HOST_TRANSITION_TIME = 12000,
	SESSION_FORMER_HOST_NOTIFICATION_TIME = 5000,
	SESSION_HOST_ELECTION_TIME = 45000,
	SESSION_ELECTION_PEER_WAIT_TIME = 4000,
	SESSION_ELECTION_STABILITY_TIME = 6000,
	SESSION_ELECTION_RESEND_TIME = 1000,
	SESSION_ELECTION_EARLY_RESEND_TIME = 500, /* K k_election_early_resend_time */
};

/* K e_election_refusal */
enum
{
	ELECTION_REFUSAL_NO_SESSION = 1,
	ELECTION_REFUSAL_JOINING,
	ELECTION_REFUSAL_LEAVING,
	ELECTION_REFUSAL_HOST_RESPONDS,
	ELECTION_REFUSAL_UNKNOWN_TO_HOST,
	ELECTION_REFUSAL_OTHER_HOST,
	ELECTION_REFUSAL_OTHER_CANDIDATE,
	ELECTION_REFUSAL_NO_ROSTER,
	ELECTION_REFUSAL_UNKNOWN_SENDER,
	ELECTION_REFUSAL_CLOSED,
};

/* K e_member_latency_index: the words of a member's latency report */
enum { MEMBER_LATENCY_REACHABLE_MASK, MEMBER_LATENCY_MINIMUM, MEMBER_LATENCY_AVERAGE, MEMBER_LATENCY_MAXIMUM };

/* K network_configuration's host choice (network_tuning_defaults.cpp) */
#define SESSION_HOST_BANDWIDTH_WEIGHT 1.0172526e-05f
#define SESSION_HOST_LATENCY_SCALE 0.0125f
#define SESSION_HOST_LATENCY_EXPONENT 2.0f
#define SESSION_REQUIRED_HOST_SCORE_LEAD 0.3f /* K k_required_host_score_lead */

static uint32_t session_all_members_mask(struct network_halo2_game_session const *session)
{
	return (1U << session->membership.member_count) - 1;
}

/* K count_bits (@retail 0x63ca0) */
static int32_t session_count_bits(uint32_t value)
{
	value = ((value >> 1) & 0x55555555U) + (value & 0x55555555U);
	value = ((value >> 2) & 0x33333333U) + (value & 0x33333333U);
	value = ((value >> 4) & 0x0F0F0F0FU) + (value & 0x0F0F0F0FU);
	value = ((value >> 8) & 0x00FF00FFU) + (value & 0x00FF00FFU);
	return (int32_t)((value >> 16) + (value & 0xFFFFU));
}

/* K network_configuration's host_bandwidth_caps[member_count] (network_tuning_defaults.cpp): the upload above
which a host gains nothing, by the machines in the session */
static int32_t session_host_bandwidth_cap(int32_t member_count)
{
	int32_t cap_per_machine;

	if (member_count <= 1)
		return 0;
	if (member_count < 4) /* K k_constant_rate_player_count */
		cap_per_machine = 40960;
	else
		cap_per_machine = (int32_t)lrintf((float)(member_count - 4) * 0.083333336f * 30720.0f + 40960.0f);
	return (member_count - 1) * cap_per_machine + 61440;
}

/* K session_member_score_order: the first member leads the second by more than the required lead */
static int session_member_score_order(struct network_halo2_session_member const *first, struct network_halo2_session_member const *second,
	int32_t member_count)
{
	int32_t first_latency = first->properties.member_latency[MEMBER_LATENCY_AVERAGE];
	int32_t second_latency = second->properties.member_latency[MEMBER_LATENCY_AVERAGE];
	int32_t maximum = session_host_bandwidth_cap(member_count);
	int32_t first_value = first->properties.estimated_bandwidth, second_value = second->properties.estimated_bandwidth;
	float score, delta;

	if (first_value > maximum)
		first_value = maximum;
	if (second_value <= maximum)
		maximum = second_value;
	score = (float)(first_value - maximum) * SESSION_HOST_BANDWIDTH_WEIGHT;
	delta = (float)(second_latency - first_latency) * SESSION_HOST_LATENCY_SCALE;
	if (delta > 0.0f)
		score += (float)pow((double)delta, (double)SESSION_HOST_LATENCY_EXPONENT);
	else
		score -= (float)pow((double)-delta, (double)SESSION_HOST_LATENCY_EXPONENT);
	return score > SESSION_REQUIRED_HOST_SCORE_LEAD;
}

/* K network_session_member_is_better_host (@retail 0x619b0): the member that reaches more machines, then the one
with fewer players, then the bandwidth and latency score */
static int session_member_is_better_host(struct network_halo2_session_member const *members, int32_t first_index, int32_t second_index,
	int32_t member_count)
{
	struct network_halo2_session_member const *first = &members[first_index], *second = &members[second_index];
	int32_t first_bits = session_count_bits((uint32_t)first->properties.member_latency[MEMBER_LATENCY_REACHABLE_MASK]);
	int32_t second_bits = session_count_bits((uint32_t)second->properties.member_latency[MEMBER_LATENCY_REACHABLE_MASK]);

	if (first_bits != second_bits)
		return first_bits > second_bits;
	if (first->player_count != second->player_count)
		return first->player_count < second->player_count;
	return session_member_score_order(first, second, member_count);
}

/* K network_session_remove_host_candidate (@retail 0x61950) */
static void session_remove_host_candidate(struct network_halo2_game_session *session, int32_t member_index)
{
	struct network_halo2_session_handoff *handoff = &session->state_data.handoff;

	handoff->candidate_mask &= ~(1U << member_index);
	if (handoff->selected_host_index == member_index)
	{
		handoff->is_committed = 0;
		handoff->is_proposed = 0;
		handoff->selected_host_index = NONE;
		handoff->search_start_time = session_time_now();
	}
}

/* K network_session_begin_host_handoff (@retail 0x614a0): the host looks for a successor; leave says whether it
goes once another has taken over; a host alone that leaves disbands */
static void session_begin_host_handoff(struct network_halo2_game_session *session, int leave, int32_t peer_index)
{
	if (session->membership.member_count > 1)
	{
		struct network_halo2_session_handoff handoff;

		memset(&handoff, 0, sizeof(handoff));
		handoff.is_leaving = (unsigned char)(leave != 0);
		handoff.selected_host_index = NONE;
		handoff.search_start_time = session_time_now();
		if (peer_index == NONE)
			handoff.candidate_mask = session_all_members_mask(session) & ~(1U << session->local_member_index);
		else
			handoff.candidate_mask = 1U << peer_index;
		session_enter_state(session, _network_halo2_session_state_host_handoff);
		session->state_data.handoff = handoff;
	}
	else if (leave)
		network_halo2_session_leave(session, 1);
}

/* K network_session_update_host_handoff (@retail 0x61ac0): a successor among the peers that have the latest roster
and settings, proposed to every peer; committed when all agree (at the deadline, when the successor does) */
static void session_update_host_handoff(struct network_halo2_game_session *session)
{
	struct network_halo2_session_handoff *handoff = &session->state_data.handoff;
	int search_over = 0;
	int32_t i;

	if (handoff->selected_host_index == NONE)
	{
		if (handoff->candidate_mask)
		{
			int32_t selected = handoff->is_leaving ? NONE : session->local_member_index;
			uint32_t eligible_mask = 0;

			for (i = 0; i < session->membership.member_count; i++)
			{
				if ((handoff->candidate_mask & (1U << i)) &&
					session->member_states[i].last_membership_version == session->membership.version &&
					session->member_states[i].last_parameters_version == session->parameters.version &&
					(handoff->is_leaving ||
						(uint32_t)session->membership.members[i].properties.member_latency[MEMBER_LATENCY_REACHABLE_MASK] ==
							session_all_members_mask(session)))
				{
					eligible_mask |= 1U << i;
					if (selected == NONE || session_member_is_better_host(session->membership.members, i, selected,
						session->membership.member_count))
						selected = i;
				}
			}
			if (selected == session->local_member_index)
			{
				if (eligible_mask == handoff->candidate_mask)
					search_over = 1;
			}
			else if (selected != NONE)
			{
				handoff->selected_host_index = selected;
				handoff->candidate_mask &= ~(1U << selected);
			}
		}
		else
			search_over = 1;
	}
	if (handoff->selected_host_index != NONE)
	{
		if (!handoff->is_proposed)
		{
			struct network_halo2_handoff message;

			memset(&message, 0, sizeof(message));
			message.session_id = session->session_id;
			message.member_index = (int16_t)handoff->selected_host_index;
			message.identity = session->membership.members[handoff->selected_host_index].identity;
			session_send_to_members(session, SEND_ON_CHANNEL, _network_halo2_message_host_handoff, &message);
			handoff->is_proposed = 1;
			handoff->proposal_time = session_time_now();
			handoff->acknowledged_mask = 1U << session->local_member_index;
		}
		if (handoff->is_proposed && !handoff->is_committed)
		{
			int confirm = 0;

			if (handoff->acknowledged_mask == session_all_members_mask(session))
				confirm = 1;
			else if (session_time_since(handoff->proposal_time) >= SESSION_HOST_PROPOSAL_WAIT_TIME)
			{
				if (handoff->acknowledged_mask & (1U << handoff->selected_host_index))
					confirm = 1;
				else
					session_remove_host_candidate(session, handoff->selected_host_index);
			}
			if (confirm)
			{
				struct network_halo2_session_id id = session->session_id;
				struct network_halo2_session_member_state const *member = &session->member_states[handoff->selected_host_index];

				if (member->has_channel)
					network_halo2_observer_send_message(session->observer, session->owner_index, member->channel_index, 0,
						_network_halo2_message_host_transition, &id);
				handoff->is_committed = 1;
				handoff->commit_time = session_time_now();
				session->pending_host_index = handoff->selected_host_index;
			}
		}
		if (handoff->is_committed && session_time_since(handoff->commit_time) >= SESSION_HOST_COMMIT_WAIT_TIME)
			session_remove_host_candidate(session, handoff->selected_host_index);
	}
	else if (session_time_since(handoff->search_start_time) >= SESSION_SUCCESSOR_SEARCH_TIME)
		search_over = 1;
	if (search_over)
	{
		int leave = handoff->is_leaving;

		session_enter_state_hosting(session);
		if (leave)
			network_halo2_session_leave(session, 1);
	}
}

/* K network_session_send_host_reestablish (@retail 0x62550): the new host announces itself on each established
channel; to the former host only once every other member is ready or leaving, or after a wait */
static void session_send_host_reestablish(struct network_halo2_game_session *session)
{
	struct network_halo2_session_transition *transition = &session->state_data.transition;
	uint32_t accounted_for = (1U << transition->former_host_index) | transition->leaving_mask | transition->ready_mask;
	int notify_former_host = accounted_for == session_all_members_mask(session) ||
		session_time_since(transition->start_time) >= SESSION_FORMER_HOST_NOTIFICATION_TIME;
	int32_t i;

	for (i = 0; i < session->membership.member_count; i++)
	{
		struct network_halo2_session_member_state const *state = &session->member_states[i];

		if (i == transition->former_host_index && !notify_former_host)
			continue;
		if (!(transition->notified_mask & (1U << i)) && state->has_channel &&
			session->observer->channels[state->channel_index].state == _network_halo2_channel_state_established)
		{
			struct network_halo2_session_id id = session->session_id;

			network_halo2_observer_send_message(session->observer, session->owner_index, state->channel_index, 0,
				_network_halo2_message_host_reestablish, &id);
			transition->notified_mask |= 1U << i;
		}
	}
}

/* K network_session_become_host (@retail 0x61570): this machine takes over, counts itself ready and asks the
peers to confirm it */
static void session_become_host(struct network_halo2_game_session *session, int should_find_better_host)
{
	if (session->membership.member_count > 1)
	{
		struct network_halo2_session_transition transition;
		int32_t previous_host = session->host_member_index, i;

		if (!network_halo2_session_is_host(session))
		{
			session_reset_membership(session, 1);
			session->host_member_index = session->local_member_index;
		}
		memset(&transition, 0, sizeof(transition));
		transition.start_time = session_time_now();
		transition.former_host_index = previous_host;
		transition.should_find_better_host = (unsigned char)(should_find_better_host != 0);
		transition.notified_mask = 1U << session->local_member_index;
		transition.ready_mask = transition.notified_mask;
		session_enter_state(session, _network_halo2_session_state_host_transition);
		session->state_data.transition = transition;
		for (i = 0; i < session->membership.member_count; i++)
		{
			struct network_halo2_session_member_state const *member = &session->member_states[i];

			if (member->has_channel && session->observer->channels[member->channel_index].state == _network_halo2_channel_state_closed)
				network_halo2_observer_request_channel(session->observer, member->channel_index);
		}
		session_send_host_reestablish(session);
	}
	else
		session_enter_state_hosting(session);
}

/* K network_session_update_host_transition (@retail 0x61e00): once every peer is ready or leaving, or the wait
ends, the new host hosts, drops the rest, and sends the roster and settings */
static void session_update_host_transition(struct network_halo2_game_session *session)
{
	struct network_halo2_session_transition *transition = &session->state_data.transition;

	session_send_host_reestablish(session);
	if ((transition->ready_mask | transition->leaving_mask) == session_all_members_mask(session) ||
		session_time_since(transition->start_time) >= SESSION_HOST_TRANSITION_TIME)
	{
		int leave = transition->is_leaving, find_better_host = transition->should_find_better_host;
		uint32_t remove_mask = (session_all_members_mask(session) & ~transition->ready_mask) | transition->leaving_mask;
		int32_t i;

		session_enter_state_hosting(session);
		for (i = session->membership.member_count - 1; remove_mask && i >= 0; i--)
			if (i != session->local_member_index && (remove_mask & (1U << i)))
				session_disband_member(session, i);
		session_send_membership_updates(session);
		session_send_parameters_updates(session);
		if (leave)
			network_halo2_session_leave(session, 0);
		else if (find_better_host)
			session_begin_host_handoff(session, 0, NONE);
	}
}

/* ---------- the election's peer map (K network_session_membership.cpp) */

static struct network_halo2_machine_address session_identity_machine(struct network_halo2_member_identity const *identity)
{
	struct network_halo2_machine_address machine;

	memcpy(machine.bytes, identity->bytes + NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET, sizeof(machine.bytes));
	return machine;
}

/* K session_peer_map_find_machine (@retail 0x63ba0): the last place of the member's machine, or NONE */
static int32_t session_peer_map_find_machine(struct network_halo2_peer_map const *map, struct network_halo2_member_identity const *member)
{
	struct network_halo2_machine_address machine = session_identity_machine(member);
	int32_t result = NONE, i;

	for (i = 0; i < map->machine_count; i++)
		if (!memcmp(&machine, &map->machines[i], sizeof(machine)))
			result = i;
	return result;
}

/* K session_peer_map_add_machine */
static int32_t session_peer_map_add_machine(struct network_halo2_peer_map *map, struct network_halo2_member_identity const *member)
{
	if ((uint32_t)map->machine_count >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION)
		return NONE;
	map->machines[map->machine_count] = session_identity_machine(member);
	return map->machine_count++;
}

/* K session_peer_map_add_reachable (@retail 0x63c00), _add_agreement (@retail 0x63c50) */
static int32_t session_peer_map_add_reachable(struct network_halo2_peer_map *map, struct network_halo2_member_identity const *member)
{
	int32_t index = session_peer_map_find_machine(map, member);

	if (index == NONE)
		index = session_peer_map_add_machine(map, member);
	if (index != NONE)
		map->reachable_mask |= 1U << index;
	return index;
}

static int32_t session_peer_map_add_agreement(struct network_halo2_peer_map *map, struct network_halo2_member_identity const *member)
{
	int32_t index = session_peer_map_find_machine(map, member);

	if (index == NONE)
		index = session_peer_map_add_machine(map, member);
	if (index != NONE)
		map->agreement_mask |= 1U << index;
	return index;
}

static int session_peer_map_is_reachable(struct network_halo2_peer_map const *map, struct network_halo2_member_identity const *member)
{
	int32_t index = session_peer_map_find_machine(map, member);

	return index != NONE && (map->reachable_mask & (1U << index));
}

static int session_peer_map_agrees(struct network_halo2_peer_map const *map, struct network_halo2_member_identity const *member)
{
	int32_t index = session_peer_map_find_machine(map, member);

	return index != NONE && (map->agreement_mask & (1U << index));
}

/* K session_peer_map_update_reachable (@retail 0x62c20): two machines reach each other; the map changes only if
one of them is its proposed host; true if that adds a machine the host reaches */
static int session_peer_map_update_reachable(struct network_halo2_member_identity const *first, struct network_halo2_peer_map *map,
	struct network_halo2_member_identity const *second)
{
	struct network_halo2_member_identity const *other;

	if (!memcmp(&map->proposed_host, first, sizeof(*first)))
		other = second;
	else if (!memcmp(&map->proposed_host, second, sizeof(*second)))
		other = first;
	else
		return 0;
	if (session_peer_map_is_reachable(map, other))
		return 0;
	return session_peer_map_add_reachable(map, other) != NONE;
}

/* K session_peer_map_set_agreement (@retail 0x62ca0): true when the member's vote changes */
static int session_peer_map_set_agreement(struct network_halo2_peer_map *map, struct network_halo2_member_identity const *member, int agrees)
{
	int already_agrees = session_peer_map_agrees(map, member);

	if (agrees)
	{
		if (already_agrees)
			return 0;
		session_peer_map_add_agreement(map, member);
		return 1;
	}
	if (already_agrees)
	{
		int32_t index = session_peer_map_find_machine(map, member);

		if (index != NONE)
			map->agreement_mask &= ~(1U << index);
		return 1;
	}
	return 0;
}

/* K network_session_build_peer_map (@retail 0x62b70): this machine's own proposal, itself first */
static int32_t session_build_peer_map(struct network_halo2_game_session const *session, struct network_halo2_peer_map *map)
{
	struct network_halo2_session_member const *local = &session->membership.members[session->local_member_index];

	memset(map, 0, sizeof(*map));
	map->previous_host = session->membership.members[session->host_member_index].identity;
	map->proposed_host = local->identity;
	map->membership_version = session->membership.version;
	map->host_member_index = session->local_member_index;
	map->host_bandwidth_estimate = local->properties.estimated_bandwidth;
	map->machines[0] = session_identity_machine(&local->identity);
	map->machine_count = 1;
	map->reachable_mask = 1;
	map->agreement_mask = 1;
	return session->local_member_index;
}

/* K network_session_enter_state_election (@retail 0x616e0): this machine proposes itself; the former host counts
as failed */
static void session_enter_state_election(struct network_halo2_game_session *session)
{
	struct network_halo2_session_election election;

	memset(&election, 0, sizeof(election));
	election.start_time = session_time_now();
	election.selected_host_index = session_build_peer_map(session, &election.map);
	election.selection_time = session_time_now();
	election.participating_member_mask = 1U << session->local_member_index;
	election.failed_member_mask = 1U << session->host_member_index;
	session_reset_refusals_and_clock(session);
	session_enter_state(session, _network_halo2_session_state_election);
	session->state_data.election = election;
}

/* K network_session_update_election (@retail 0x61ef0): silent peers fail; this machine takes over when it is the
choice and every remaining member agrees (with failures, after the reply deadline and a stable vote); it proposes
itself again when its choice fails; the proposal goes to every member, sooner when it changed; the election ends
the session at its deadline */
static void session_update_election(struct network_halo2_game_session *session)
{
	struct network_halo2_session_election *election = &session->state_data.election;
	int32_t i;

	for (i = 0; i < session->membership.member_count; i++)
	{
		uint32_t bit = 1U << i;

		if (i == session->local_member_index)
			continue;
		if (election->participating_member_mask & bit)
		{
			if (session_time_since(election->answer_times[i]) >= SESSION_ELECTION_PEER_WAIT_TIME)
			{
				election->participating_member_mask &= ~bit;
				election->failed_member_mask |= bit;
			}
			if (election->participating_member_mask & bit)
				continue;
		}
		if (!(election->failed_member_mask & bit) && session_time_since(election->start_time) >= SESSION_ELECTION_PEER_WAIT_TIME)
			election->failed_member_mask |= bit;
	}
	if (election->selected_host_index == session->local_member_index)
	{
		int32_t failed_count = 0, missing_votes = 0;

		for (i = 0; i < session->membership.member_count; i++)
		{
			if (election->failed_member_mask & (1U << i))
				failed_count++;
			else
			{
				int32_t machine_index = session_peer_map_find_machine(&election->map, &session->membership.members[i].identity);

				if (machine_index == NONE || !(election->map.agreement_mask & (1U << machine_index)))
					missing_votes++;
			}
		}
		if ((failed_count <= 0 || (session_time_since(election->start_time) >= SESSION_ELECTION_PEER_WAIT_TIME &&
			session_time_since(election->selection_time) >= SESSION_ELECTION_STABILITY_TIME)) && !missing_votes)
			session_become_host(session, 1);
	}
	else if (election->failed_member_mask & (1U << election->selected_host_index))
	{
		election->selected_host_index = session_build_peer_map(session, &election->map);
		election->selection_time = session_time_now();
	}
	if (session->state != _network_halo2_session_state_election)
		return;
	if (!election->send_time || session_time_since(election->send_time) >= SESSION_ELECTION_RESEND_TIME ||
		(election->selection_time - election->send_time > 0 && session_time_since(election->send_time) >= SESSION_ELECTION_EARLY_RESEND_TIME))
	{
		struct network_halo2_election message;

		memset(&message, 0, sizeof(message));
		message.session_id = session->session_id;
		message.map = election->map;
		for (i = 0; i < session->membership.member_count; i++)
		{
			struct network_halo2_session_member_state const *member = &session->member_states[i];

			if (member->has_channel)
				network_halo2_observer_send_message(session->observer, session->owner_index, member->channel_index, 1,
					_network_halo2_message_election, &message);
		}
		election->send_time = session_time_now();
	}
	if (session_time_since(election->start_time) >= SESSION_HOST_ELECTION_TIME)
		network_halo2_session_close(session);
}

/* K network_session_host_lost (@retail 0x62ab0): an established peer with a roster of two or more machines (the
lost host counts) elects a host; else the session closes */
static void session_host_lost(struct network_halo2_game_session *session)
{
	int32_t state = session->state;

	switch (state)
	{
	case _network_halo2_session_state_leaving_join:
	case _network_halo2_session_state_leaving:
	case _network_halo2_session_state_disbanding:
		network_halo2_session_close(session);
		return;
	case _network_halo2_session_state_host_handoff:
	case _network_halo2_session_state_host_transition:
		if (session->state_data.is_leaving_after_handoff)
		{
			network_halo2_session_close(session);
			return;
		}
		break;
	default:
		break;
	}
	if (NETWORK_HALO2_SESSION_STATE_IS_LIVE(state) && !NETWORK_HALO2_SESSION_STATE_IS_HOSTING(state) &&
		session->membership.version != NONE && session->membership.member_count > 1)
	{
		network_halo2_observer_close_channel(session->observer, session->member_states[session->host_member_index].channel_index);
		session_enter_state_election(session);
	}
	else
		network_halo2_session_close(session);
}


/* ---------- life */

void network_halo2_session_initialize(struct network_halo2_game_session *session, int32_t owner_index,
	struct network_halo2_observer *observer, struct network_halo2_message_gateway *out_of_band_sender)
{
	static struct network_halo2_channel_owner channel_owner;
	int32_t i;

	memset(session, 0, sizeof(*session));
	session->key_index = owner_index;
	session->out_of_band_sender = out_of_band_sender;
	session->observer = observer;
	session->owner_index = owner_index;
	session->network_type = NONE;
	session->host_member_index = NONE;
	session->membership.version = NONE;
	session->baseline_membership.version = NONE;
	session->parameters.version = NONE;
	session->baseline_parameters.version = NONE;
	session->state = _network_halo2_session_state_none;
	session->local_member_index = NONE;
	session->last_sync_reply_time = NONE;
	session->last_sync_request_time = NONE;
	session->uses_local_addresses = NONE;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		session->member_states[i].channel_index = NONE;
	{
		extern struct network_halo2_channel_owner const network_halo2_session_channel_owner_methods;

		channel_owner = network_halo2_session_channel_owner_methods;
		channel_owner.context = session;
		network_halo2_observer_register_owner(observer, owner_index, &channel_owner);
	}
}

int network_halo2_session_host(struct network_halo2_game_session *session, int32_t network_type,
	struct network_halo2_member_identity const *identity, struct network_halo2_session_id const *session_id)
{
	struct network_halo2_parameters_snapshot *parameters = &session->parameters;
	uint32_t game_id[2];

	session_release_key(session);
	session_set_key(session, 0, session_id);
	session->network_type = network_type;
	memset(parameters, 0, sizeof(*parameters));
	parameters->mode = _network_halo2_session_mode_lobby;
	parameters->mode_change_count = 0;
	parameters->mode_start_time = session_time_now();
	parameters->version = 0;
	parameters->language = 0; /* (K get_current_language: English) */
	parameters->privacy = 0; /* K _network_session_privacy_public */
	parameters->max_member_count = NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION;
	parameters->max_player_count = NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION;
	parameters->party_purpose = 0;
	parameters->hopper_index = NONE;
	parameters->campaign_id = NONE;
	parameters->map_id = NONE;
	/* (K transport_get_random_bytes: from the session id, which is random already) */
	game_id[0] = (uint32_t)session_id->low ^ 0x9e3779b9u;
	game_id[1] = (uint32_t)session_id->high ^ (uint32_t)network_halo2_clock_now();
	parameters->game_id_low = (int32_t)game_id[0];
	parameters->game_id_high = (int32_t)game_id[1];
	parameters->selected_difficulty = NONE;
	parameters->countdown_time_at_delay = NONE;
	parameters->voice_relay_index = NONE;
	parameters->initial_random_state = (int32_t)SESSION_INITIAL_RANDOM_SEED;
	parameters->simulation_kind = _network_halo2_session_simulation_synchronous;
	parameters->is_countdown_active = 0;
	parameters->countdown_time = 0; /* K k_countdown_stopped */
	parameters->countdown_mode = 0;
	/* (ours: the lobby's first game, Slayer with its settings zero, where the Xbox's lobby sets the variant it
	shows, K network_session_parameters_set_game_variant; an engine of zero isn't a valid variant) */
	parameters->multiplayer_rules.engine_type = _network_halo2_match_engine_slayer;

	memset(session->reservations, 0, sizeof(session->reservations));
	memset(&session->membership, 0, sizeof(session->membership));
	session->has_membership_error = 0;
	session->host_member_index = 0;
	session->local_member_index = 0;
	session_add_member(session, session->membership.member_count, identity, 0, NONE, NULL);
	session->membership_change_count++;
	session->membership.leader_index = 0;
	session->membership.version = 0;
	memset(&session->baseline_membership, 0, sizeof(session->baseline_membership));
	session->baseline_membership.version = NONE;
	memset(&session->baseline_parameters, 0, sizeof(session->baseline_parameters));
	session->baseline_parameters.version = NONE;
	session->has_clock_offset = 1;
	session->clock_offset_milliseconds = -session_time_now();
	session->creation_time = 0;
	session_enter_state_hosting(session);
	return 1;
}

/* K network_session_send_join_request (@retail 0x62300) */
static void session_send_join_request(struct network_halo2_game_session *session)
{
	struct network_halo2_session_joining *joining = &session->state_data.joining;
	static struct network_halo2_joining_request message;

	if (network_halo2_observer_channel_connect_status(session->observer, joining->host_channel_index) != _network_halo2_connect_status_connected)
		return;
	if (session_time_since(joining->request_time) <= SESSION_JOIN_REQUEST_RETRY_TIME)
		return;
	memset(&message, 0, sizeof(message));
	message.version = SESSION_QUERY_VERSION;
	message.session_id = session->session_id;
	message.request = joining->request;
	network_message_gateway_halo2_queue(session->out_of_band_sender, &joining->host_address, _network_halo2_message_join_request, &message);
	joining->request_count++;
	joining->request_time = session_time_now();
}

/* K network_session_update_joining (@retail 0x617c0) */
static void session_update_joining(struct network_halo2_game_session *session)
{
	struct network_halo2_session_joining *joining = &session->state_data.joining;

	if (network_halo2_observer_channel_connect_status(session->observer, joining->host_channel_index) != _network_halo2_connect_status_connected)
	{
		if (session_time_since(joining->start_time) > SESSION_JOIN_CHANNEL_WAIT_TIME)
		{
			network_halo2_session_leave(session, 0);
			return;
		}
	}
	else
	{
		if (joining->channel_connected_time == SESSION_JOIN_CHANNEL_TIME_UNSET)
			joining->channel_connected_time = session_time_now();
		if (session->membership.version != NONE && session->parameters.version != NONE)
		{
			struct network_halo2_session_id id = session->session_id;
			struct network_halo2_session_member_state const *member;

			session_enter_state_established(session);
			member = &session->member_states[session->membership.leader_index];
			if (member->has_channel)
				network_halo2_observer_send_message(session->observer, session->owner_index, member->channel_index, 0,
					_network_halo2_message_peer_establish, &id);
		}
		else if (session_time_since(joining->channel_connected_time) > SESSION_JOIN_STATE_WAIT_TIME)
		{
			network_halo2_session_leave(session, 0);
			return;
		}
	}
	if (session->state == _network_halo2_session_state_joining)
		session_send_join_request(session);
}

/* K network_session_enter_state_joining (@retail 0x61050) */
static void session_enter_state_joining(struct network_halo2_game_session *session, int32_t channel_index,
	struct network_halo2_member_identity const *host, struct network_halo2_join_request const *request,
	struct network_halo2_address const *address)
{
	struct network_halo2_session_joining *joining;

	session_enter_state(session, _network_halo2_session_state_joining);
	joining = &session->state_data.joining;
	joining->host_channel_index = channel_index;
	joining->host_identity = *host;
	joining->host_address = *address;
	joining->start_time = session_time_now();
	joining->channel_connected_time = SESSION_JOIN_CHANNEL_TIME_UNSET;
	joining->request = *request;
	/* (K transport_get_random_identifier: the machine and the time) */
	joining->request.nonce[0] = (int32_t)(((uint32_t)request->member_identity.bytes[3] << 24) ^ (uint32_t)network_halo2_clock_now());
	joining->request.nonce[1] = (int32_t)(0x5bd1e995u * (uint32_t)network_halo2_clock_now());
	session->user_reset_count++;
	session->refused_player_mask = 0;
	session->host_member_index = SESSION_JOINING_HOST_INDEX;
	session->last_sync_reply_time = NONE;
	session->last_sync_request_time = NONE;
	session_add_member(session, SESSION_JOINING_HOST_INDEX, host, 1, channel_index, NULL);
	session_add_member(session, SESSION_JOINING_LOCAL_INDEX, &request->member_identity, 0, NONE, NULL);
	session->local_member_index = SESSION_JOINING_LOCAL_INDEX;
	session_send_join_request(session);
}

int network_halo2_session_join(struct network_halo2_game_session *session, int32_t network_type,
	struct network_halo2_session_id const *session_id, struct network_halo2_member_identity const *host,
	struct network_halo2_member_identity const *identity, int32_t player_count, struct network_halo2_xuid const *identities)
{
	struct network_halo2_address address;
	static struct network_halo2_join_request request;
	int32_t host_channel_index, i;

	if (session->state != _network_halo2_session_state_none)
		network_halo2_session_close(session);
	session_release_key(session);
	session_set_key(session, 0, session_id);
	if (!network_halo2_security_find_address(session->key_index, session->uses_local_addresses, NETWORK_HALO2_MESSAGE_GATEWAY_PORT, host,
		&address) || network_transport_halo2_address_is_loopback(&address))
	{
		session_release_key(session);
		return 0;
	}
	host_channel_index = network_halo2_observer_attach_channel(session->observer, session->owner_index, host);
	if (host_channel_index == NONE)
	{
		session_release_key(session);
		return 0;
	}
	session->network_type = network_type;
	memset(&session->parameters, 0, sizeof(session->parameters));
	session->parameters.version = NONE;
	session->has_membership_error = 0;
	memset(&session->membership, 0, sizeof(session->membership));
	session->membership.version = NONE;
	session->host_member_index = NONE;
	memset(session->member_states, 0, sizeof(session->member_states));
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		session->member_states[i].channel_index = NONE;
	session->local_member_index = NONE;
	session->clock_offset_milliseconds = -session_time_now();
	session->has_clock_offset = 1;
	memset(&request, 0, sizeof(request));
	request.player_count = player_count;
	for (i = 0; i < player_count && i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		request.player_identities[i] = identities[i];
		request.hopper_levels[i] = NONE;
		request.hopper_ratings[i] = NONE;
	}
	/* a machine that joins alone asks the host to hold its players' places (K session_state_joining_update_alone,
	@retail 0x6fcc0: session_state_joining_connect with reserve, g_network_configuration.join_reservation_time) */
	request.reserves_places = 1;
	request.reservation_timeout = SESSION_JOIN_RESERVATION_TIME;
	request.member_identity = *identity;
	session_enter_state_joining(session, host_channel_index, host, &request, &address);
	return 1;
}

/* ---------- the host's admission */

/* K network_session_evaluate_join_request (@retail 0x62fe0) */
static int32_t session_evaluate_join_request(struct network_halo2_game_session const *session, struct network_halo2_join_request const *request)
{
	if (!network_halo2_session_is_host(session))
		return _network_halo2_join_refusal_unavailable;
	if (session->parameters.privacy > SESSION_PRIVACY_PRIVATE)
		return _network_halo2_join_refusal_closed;
	if (session_is_ending_or_moving(session))
		return _network_halo2_join_refusal_unavailable;
	if (network_halo2_session_find_member(session, &request->member_identity) == NONE)
	{
		/* K network_session_would_exceed_limits (@retail 0x5af70), then session_players_fit */
		if (session->membership.member_count + 1 > session->parameters.max_member_count ||
			session->membership.player_count + request->player_count > session->parameters.max_player_count ||
			!session_players_fit(session, request->player_count, request->player_identities, request->reserves_places))
			return _network_halo2_join_refusal_full;
	}
	return _network_halo2_join_refusal_none;
}

/* K network_session_admit_machine (@retail 0x5c720); a request that reserves places replaces each player's
reservation with a new one (which can fail without refusing the machine) */
static int session_admit_machine(struct network_halo2_game_session *session, struct network_halo2_join_request const *request,
	int32_t *refusal_reason)
{
	struct network_halo2_member_identity const *identity = &request->member_identity;
	struct network_halo2_machine_address machine;
	int32_t member_index, channel_index;

	memcpy(&machine, identity->bytes + NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET, sizeof(machine));
	member_index = session_find_member_by_machine(session, &machine);
	if (member_index == NONE)
	{
		channel_index = network_halo2_observer_attach_channel(session->observer, session->owner_index, identity);
		if (channel_index == NONE)
		{
			*refusal_reason = _network_halo2_join_refusal_no_channel;
			return 0;
		}
	}
	else
	{
		struct network_halo2_session_member_state const *state = &session->member_states[member_index];

		if (!state->has_channel)
		{
			*refusal_reason = _network_halo2_join_refusal_member_without_channel;
			return 0;
		}
		if (!memcmp(&session->membership.members[member_index].identity, identity, sizeof(*identity)) &&
			!session->membership.members[member_index].properties_valid &&
			session_time_now() - state->join_time < SESSION_MEMBER_PROPERTIES_GRACE_TIME)
			return 1;
		session_remove_member(session, member_index);
		channel_index = network_halo2_observer_attach_channel(session->observer, session->owner_index, identity);
		if (channel_index == NONE)
		{
			*refusal_reason = _network_halo2_join_refusal_no_channel;
			return 0;
		}
		network_halo2_observer_close_channel(session->observer, channel_index);
	}
	if (request->reserves_places)
	{
		int32_t i;

		for (i = 0; i < request->player_count && i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		{
			struct network_halo2_session_reservation *reservation = session_find_reservation(session, &request->player_identities[i]);

			if (reservation)
				reservation->active = 0;
			session_add_reservation(session, &request->player_identities[i], request->party_session_id, request->reservation_timeout,
				request->hopper_levels[i]);
		}
	}
	session_add_member(session, session->membership.member_count, identity, 1, channel_index, NULL);
	network_halo2_observer_request_channel(session->observer, channel_index);
	session_roster_changed(session);
	return 1;
}

/* K network_session_reply_join_request (@retail 0x630f0) */
static int session_reply_join_request(struct network_halo2_game_session *session, struct network_halo2_address const *address,
	struct network_halo2_join_request const *request, int32_t refusal_reason)
{
	struct network_halo2_join_refusal message;

	if (refusal_reason == _network_halo2_join_refusal_none && session_admit_machine(session, request, &refusal_reason))
		return 1;
	memset(&message, 0, sizeof(message));
	message.session_id = session->session_id;
	message.reason = refusal_reason;
	network_message_gateway_halo2_queue(session->out_of_band_sender, address, _network_halo2_message_join_refuse, &message);
	return 0;
}

/* K join_request_names_its_sender (network_session_host_and_peers.cpp, the PC's check) */
static int join_request_names_its_sender(struct network_halo2_join_request const *request, struct network_halo2_address const *address,
	int32_t uses_local_addresses)
{
	struct network_halo2_member_identity sender;

	/* (ours in place of XNet's key exchange: the machine named in the request at the address it came from) */
	if (address->address_length == NETWORK_HALO2_IPV4_ADDRESS_LENGTH &&
		(((uint32_t)request->member_identity.bytes[0] << 24) | ((uint32_t)request->member_identity.bytes[1] << 16) |
			((uint32_t)request->member_identity.bytes[2] << 8) | request->member_identity.bytes[3]) == address->address.ipv4_address)
		network_halo2_security_remember(&request->member_identity);
	if (!network_halo2_security_resolve_address(address, uses_local_addresses, &sender))
		return 0;
	return !memcmp(&sender, &request->member_identity, sizeof(sender));
}

int network_halo2_session_handle_join_request(struct network_halo2_game_session *session, struct network_halo2_joining_request const *message,
	struct network_halo2_address const *address)
{
	if (!join_request_names_its_sender(&message->request, address, session->uses_local_addresses))
		return 1;
	session_reply_join_request(session, address, &message->request, session_evaluate_join_request(session, &message->request));
	return 1;
}

void network_halo2_session_handle_join_abort(struct network_halo2_game_session *session, struct network_halo2_address const *address,
	struct network_halo2_session_id const *message)
{
	/* K network_message_handle_join_abort (@retail 0x94150) */
	struct network_halo2_join_refusal reply;
	int32_t member_index;
	int success = 1;

	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session))
		return;
	member_index = network_halo2_session_find_member_by_address(session, address);
	if (member_index != NONE && member_index != session->local_member_index)
	{
		/* K network_session_member_leave (@retail 0x5c9e0) */
		if (!session_is_ending_or_moving(session))
		{
			struct network_halo2_session_id acknowledge = session->session_id;

			network_halo2_observer_send_message(session->observer, session->owner_index, session->member_states[member_index].channel_index,
				1, _network_halo2_message_leave_acknowledge, &acknowledge);
			session_remove_member(session, member_index);
		}
		else
			success = 0;
	}
	memset(&reply, 0, sizeof(reply));
	reply.session_id = *message;
	reply.reason = success ? _network_halo2_join_refusal_canceled : _network_halo2_join_refusal_cancel_failed;
	network_message_gateway_halo2_queue(session->out_of_band_sender, address, _network_halo2_message_join_refuse, &reply);
}

void network_halo2_session_handle_join_refuse(struct network_halo2_game_session *session, struct network_halo2_address const *address)
{
	/* K network_message_end_refused_join (@retail 0x94220), network_session_handle_join_abort_reply (@retail 0x5c990) */
	if (session_address_is_joining_host(session, address))
		network_halo2_session_close(session);
	else if (session_address_is_join_abort_host(session, address))
		network_halo2_session_close(session);
}

/* K network_session_member_leave (@retail 0x5c9e0): the host lets the member go; while the host changes the
roster stays: the outgoing host drops it from its candidates, the new host marks it leaving */
static void session_member_leave(struct network_halo2_game_session *session, int32_t member_index)
{
	if (!session_is_ending_or_moving(session))
	{
		struct network_halo2_session_id message = session->session_id;

		network_halo2_observer_send_message(session->observer, session->owner_index, session->member_states[member_index].channel_index, 1,
			_network_halo2_message_leave_acknowledge, &message);
		session_remove_member(session, member_index);
	}
	else if (session->state == _network_halo2_session_state_host_handoff)
		session_remove_host_candidate(session, member_index);
	else if (session->state == _network_halo2_session_state_host_transition)
		session->state_data.transition.leaving_mask |= 1U << member_index;
}

void network_halo2_session_handle_leave(struct network_halo2_game_session *session, struct network_halo2_address const *address)
{
	/* K c_session_message_dispatcher::remove_leaving_member (@retail 0x94270) */
	int32_t member_index;

	if (!network_halo2_session_is_host(session))
		return;
	member_index = network_halo2_session_find_member_by_address(session, address);
	if (member_index != NONE && member_index != session->local_member_index)
		session_member_leave(session, member_index);
}

void network_halo2_session_handle_leave_acknowledge(struct network_halo2_game_session *session,
	struct network_halo2_address const *address)
{
	/* K network_message_finish_leaving (@retail 0x942d0) */
	if (network_halo2_session_has_begun_leaving(session) && session->state == _network_halo2_session_state_leaving &&
		network_halo2_session_find_member_by_address(session, address) == session->host_member_index)
		network_halo2_session_close(session);
}

int network_halo2_session_handle_session_disband(struct network_halo2_game_session *session, struct network_halo2_address const *address)
{
	if (!network_halo2_session_address_is_host(session, address))
		return 0;
	if (session_address_is_joining_host(session, address))
		network_halo2_session_close(session);
	else
		session_host_lost(session);
	return 1;
}

int network_halo2_session_handle_session_boot(struct network_halo2_game_session *session, struct network_halo2_address const *address)
{
	if (!network_halo2_session_address_is_host(session, address))
		return 0;
	if (session_address_is_joining_host(session, address))
		network_halo2_session_close(session);
	else
	{
		/* K network_session_disconnect (@retail 0x616b0): _network_session_disconnect_reason_booted */
		session_enter_state(session, _network_halo2_session_state_disconnected);
		session->state_data.disconnect_reason = 1;
	}
	return 1;
}

int network_halo2_session_handle_time_synchronize(struct network_halo2_game_session *session,
	struct network_halo2_time_synchronize const *message, struct network_halo2_address const *address)
{
	if (!network_halo2_session_is_live(session) && session->state != _network_halo2_session_state_joining)
		return 0;
	if (network_halo2_session_is_host(session))
	{
		int32_t member_index = network_halo2_session_find_member_by_address(session, address);

		if (member_index != NONE && member_index != session->local_member_index && message->type == SESSION_TIME_SYNCHRONIZE_REQUEST &&
			!network_halo2_session_has_begun_leaving(session))
		{
			struct network_halo2_time_synchronize reply = *message;

			reply.type = SESSION_TIME_SYNCHRONIZE_REPLY;
			network_message_gateway_halo2_queue(session->out_of_band_sender, address, _network_halo2_message_time_synchronize, &reply);
			return 1;
		}
	}
	else if (network_halo2_session_address_is_host(session, address) && message->type == SESSION_TIME_SYNCHRONIZE_REPLY)
	{
		int32_t offset_at_request = message->times[SESSION_HOST_RECEIVE_TIME] - message->times[SESSION_PEER_SEND_TIME];
		int32_t offset_at_reply = message->times[SESSION_HOST_SEND_TIME] - message->times[SESSION_PEER_RECEIVE_TIME];

		session->clock_offset_milliseconds = (offset_at_request + offset_at_reply) / 2;
		session->has_clock_offset = 1;
		session->last_sync_reply_time = session_time_now();
		return 1;
	}
	return 0;
}

/* ---------- the roster's updates */

/* K session_member_properties_build_update (@retail 0x602b0) */
static void member_properties_build_update(struct network_halo2_member_properties const *properties,
	struct network_halo2_member_properties const *old, struct network_halo2_member_properties_update *update)
{
	if (!old || memcmp(properties->machine_name, old->machine_name, sizeof(old->machine_name)) ||
		memcmp(properties->session_name, old->session_name, sizeof(old->session_name)))
	{
		update->names_changed = 1;
		memcpy(update->machine_name, properties->machine_name, sizeof(update->machine_name));
		update->machine_name[NETWORK_HALO2_MACHINE_NAME_LENGTH - 1] = 0;
		memcpy(update->session_name, properties->session_name, sizeof(update->session_name));
		update->session_name[NETWORK_HALO2_SESSION_NAME_LENGTH - 1] = 0;
	}
	if (!old || properties->map_load_status != old->map_load_status || properties->map_load_percent != old->map_load_percent)
	{
		update->map_status_changed = 1;
		update->map_load_status = properties->map_load_status;
		update->map_load_percent = properties->map_load_percent;
	}
	if (!old || properties->downstream_bandwidth != old->downstream_bandwidth || properties->estimated_bandwidth != old->estimated_bandwidth ||
		properties->address_translation_mode != old->address_translation_mode ||
		memcmp(properties->member_latency, old->member_latency, sizeof(old->member_latency)))
	{
		update->network_quality_changed = 1;
		update->downstream_bandwidth = (uint32_t)properties->downstream_bandwidth;
		update->estimated_bandwidth = (uint32_t)properties->estimated_bandwidth;
		update->address_translation_mode = properties->address_translation_mode;
		memcpy(update->member_latency, properties->member_latency, sizeof(update->member_latency));
	}
	if (!old || memcmp(properties->hopper_map_status, old->hopper_map_status, sizeof(old->hopper_map_status)))
	{
		update->hopper_map_status_changed = 1;
		memcpy(update->hopper_map_status, properties->hopper_map_status, sizeof(update->hopper_map_status));
	}
	if (!old || properties->online_round_status != old->online_round_status)
	{
		update->online_round_status_changed = 1;
		update->online_round_status = properties->online_round_status;
	}
}

/* K session_member_properties_apply_update (@retail 0x5cac0) */
static void member_properties_apply_update(struct network_halo2_member_properties *properties,
	struct network_halo2_member_properties_update const *update)
{
	if (update->names_changed)
	{
		memcpy(properties->machine_name, update->machine_name, sizeof(properties->machine_name));
		properties->machine_name[NETWORK_HALO2_MACHINE_NAME_LENGTH - 1] = 0;
		memcpy(properties->session_name, update->session_name, sizeof(properties->session_name));
		properties->session_name[NETWORK_HALO2_SESSION_NAME_LENGTH - 1] = 0;
	}
	if (update->map_status_changed)
	{
		properties->map_load_status = update->map_load_status;
		properties->map_load_percent = update->map_load_percent;
	}
	if (update->network_quality_changed)
	{
		properties->downstream_bandwidth = (int32_t)update->downstream_bandwidth;
		properties->estimated_bandwidth = (int32_t)update->estimated_bandwidth;
		properties->address_translation_mode = update->address_translation_mode;
		memcpy(properties->member_latency, update->member_latency, sizeof(properties->member_latency));
	}
	if (update->hopper_map_status_changed)
		memcpy(properties->hopper_map_status, update->hopper_map_status, sizeof(properties->hopper_map_status));
	if (update->online_round_status_changed)
		properties->online_round_status = update->online_round_status;
}

/* K network_session_build_membership_update (@retail 0x60400) */
static void session_build_membership_update(struct network_halo2_game_session const *session,
	struct network_halo2_session_membership const *current, struct network_halo2_session_membership const *previous,
	struct network_halo2_membership_update *update)
{
	int32_t old_to_new[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION], new_to_old[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION], i, j;
	uint32_t retained = 0;

	memset(update, 0, sizeof(*update));
	update->session_id = session->session_id;
	update->update_version = current->version;
	update->base_version = previous ? previous->version : NONE;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		old_to_new[i] = new_to_old[i] = NONE;
	if (previous)
	{
		for (i = 0; i < previous->member_count; i++)
			for (j = 0; j < current->member_count; j++)
				if (!memcmp(&previous->members[i].identity, &current->members[j].identity, sizeof(current->members[j].identity)))
				{
					old_to_new[i] = j;
					new_to_old[j] = i;
				}
		for (i = 0; i < previous->member_count; i++)
		{
			if (old_to_new[i] == NONE)
			{
				struct network_halo2_member_change *entry = &update->member_changes[update->member_change_count++];

				entry->previous_member_index = (int16_t)i;
				entry->new_member_index = NONE;
				memcpy(entry->machine_identity, &previous->members[i].identity, sizeof(entry->machine_identity));
				entry->has_property_update = 0;
			}
		}
	}
	for (i = 0; i < current->member_count; i++)
	{
		struct network_halo2_session_member const *member = &current->members[i];

		if (new_to_old[i] == NONE)
		{
			struct network_halo2_member_change *entry = &update->member_changes[update->member_change_count++];

			entry->previous_member_index = NONE;
			entry->new_member_index = (int16_t)i;
			memcpy(entry->machine_identity, &member->identity, sizeof(entry->machine_identity));
			entry->has_property_update = 1;
			entry->has_valid_properties = member->properties_valid;
			member_properties_build_update(&member->properties, NULL, &entry->properties);
		}
		else
		{
			struct network_halo2_session_member const *old_member = &previous->members[new_to_old[i]];
			int changed = member->properties_valid != old_member->properties_valid ||
				memcmp(&member->properties, &old_member->properties, sizeof(member->properties));

			if (changed || i != new_to_old[i])
			{
				struct network_halo2_member_change *entry = &update->member_changes[update->member_change_count++];

				entry->previous_member_index = (int16_t)new_to_old[i];
				entry->new_member_index = (int16_t)i;
				memcpy(entry->machine_identity, &member->identity, sizeof(entry->machine_identity));
				if (changed)
				{
					entry->has_property_update = 1;
					entry->has_valid_properties = member->properties_valid;
					member_properties_build_update(&member->properties, &old_member->properties, &entry->properties);
				}
			}
		}
	}
	if (previous)
	{
		for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		{
			uint32_t bit = 1U << i;

			if (previous->player_mask & bit)
			{
				struct network_halo2_session_player const *player = &current->players[i];
				struct network_halo2_session_player const *old_player = &previous->players[i];

				if ((current->player_mask & bit) && !memcmp(&player->identity, &old_player->identity, sizeof(player->identity)) &&
					old_to_new[old_player->member_index] != NONE && player->member_index == old_to_new[old_player->member_index] &&
					player->slot == old_player->slot)
					retained |= bit;
				else if (old_to_new[old_player->member_index] != NONE)
				{
					struct network_halo2_player_change *entry = &update->player_changes[update->player_change_count++];

					entry->player_index = (int16_t)i;
					entry->kind = _network_halo2_player_change_remove;
				}
			}
		}
	}
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		struct network_halo2_session_player const *player = &current->players[i], *old_player = NULL;
		struct network_halo2_player_change *entry;

		if (!(current->player_mask & (1U << i)))
			continue;
		if (retained & (1U << i))
			old_player = &previous->players[i];
		if (old_player && player->controller_index == old_player->controller_index &&
			!memcmp(&player->requested_properties, &old_player->requested_properties, sizeof(player->requested_properties)) &&
			!memcmp(&player->assigned_properties, &old_player->assigned_properties, sizeof(player->assigned_properties)) &&
			player->voice_flags == old_player->voice_flags)
			continue;
		entry = &update->player_changes[update->player_change_count++];
		entry->player_index = (int16_t)i;
		if (!old_player)
		{
			entry->kind = _network_halo2_player_change_add;
			memcpy(entry->user_identity, &player->identity, sizeof(entry->user_identity));
			entry->member_index = (int16_t)player->member_index;
			entry->local_user_index = (int16_t)player->slot;
		}
		else
			entry->kind = _network_halo2_player_change_update;
		if (player->controller_index == NONE)
			entry->has_property_update = 0;
		else
		{
			entry->has_property_update = 1;
			entry->controller_index = player->controller_index;
			entry->requested_properties = player->requested_properties;
			entry->assigned_properties = player->assigned_properties;
			entry->voice_flags = player->voice_flags;
		}
	}
	if (!previous || current->leader_index != previous->leader_index)
	{
		update->has_leader = 1;
		update->leader_index = current->leader_index;
	}
}

/* K network_session_send_membership_updates (@retail 0x62640) */
static void session_send_membership_updates(struct network_halo2_game_session *session)
{
	static struct network_halo2_membership_update delta, full;
	uint32_t delta_mask = 0, full_mask = 0;
	int32_t i;

	for (i = 0; i < session->membership.member_count; i++)
	{
		struct network_halo2_session_member_state const *state = &session->member_states[i];

		if (state->has_channel && !state->needs_reestablishment &&
			session->observer->channels[state->channel_index].state == _network_halo2_channel_state_established &&
			state->last_membership_version != session->membership.version)
		{
			if (network_halo2_observer_channel_must_wait(session->observer, session->owner_index, state->channel_index,
				_network_halo2_message_membership_update))
				network_halo2_observer_mark_message(session->observer, session->owner_index, state->channel_index,
					_network_halo2_message_membership_update);
			else if (session->state != _network_halo2_session_state_host_transition)
			{
				if (state->last_membership_version != NONE && state->last_membership_version == session->baseline_membership.version)
					delta_mask |= 1U << i;
				else
					full_mask |= 1U << i;
			}
		}
	}
	if (full_mask)
		session_build_membership_update(session, &session->membership, NULL, &full);
	if (delta_mask)
		session_build_membership_update(session, &session->membership, &session->baseline_membership, &delta);
	for (i = 0; i < session->membership.member_count; i++)
	{
		struct network_halo2_membership_update const *message;

		if (delta_mask & (1U << i))
			message = &delta;
		else if (full_mask & (1U << i))
			message = &full;
		else
			continue;
		session->member_states[i].last_membership_version = session->membership.version;
		session_send_to_member(session, i, SEND_ON_CHANNEL, _network_halo2_message_membership_update, message);
	}
	session->baseline_membership = session->membership;
}

/* K network_session_send_parameters_updates (@retail 0x627e0) */
static void session_send_parameters_updates(struct network_halo2_game_session *session)
{
	static struct network_halo2_parameters_update delta, full;
	uint32_t delta_mask = 0, full_mask = 0;
	int32_t i;

	for (i = 0; i < session->membership.member_count; i++)
	{
		struct network_halo2_session_member_state const *state = &session->member_states[i];

		if (state->has_channel && !state->needs_reestablishment &&
			session->observer->channels[state->channel_index].state == _network_halo2_channel_state_established &&
			state->last_parameters_version != session->parameters.version)
		{
			if (network_halo2_observer_channel_must_wait(session->observer, session->owner_index, state->channel_index,
				_network_halo2_message_parameters_update))
				network_halo2_observer_mark_message(session->observer, session->owner_index, state->channel_index,
					_network_halo2_message_parameters_update);
			else if (session->state != _network_halo2_session_state_host_transition)
			{
				if (state->last_parameters_version != NONE && state->last_parameters_version == session->baseline_parameters.version)
					delta_mask |= 1U << i;
				else
					full_mask |= 1U << i;
			}
		}
	}
	if (full_mask)
		network_halo2_session_build_parameters_update(session, &session->parameters, NULL, &full);
	if (delta_mask)
		network_halo2_session_build_parameters_update(session, &session->parameters, &session->baseline_parameters, &delta);
	for (i = 0; i < session->membership.member_count; i++)
	{
		struct network_halo2_parameters_update const *message;

		if (delta_mask & (1U << i))
			message = &delta;
		else if (full_mask & (1U << i))
			message = &full;
		else
			continue;
		session->member_states[i].last_parameters_version = session->parameters.version;
		session_send_to_member(session, i, SEND_ON_CHANNEL, _network_halo2_message_parameters_update, message);
	}
	session->baseline_parameters = session->parameters;
}

/* K network_session_handle_membership_update (@retail 0x5cb80) */
int network_halo2_session_handle_membership_update(struct network_halo2_game_session *session,
	struct network_halo2_membership_update const *update)
{
	static struct network_halo2_session_membership previous;
	struct network_halo2_session_member_state previous_states[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	struct network_halo2_session_membership *membership = &session->membership;
	int32_t old_to_new[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION], i, j;
	uint32_t added_mask = 0, moved_mask = 0, removed_mask = 0, retained_mask = 0;
	int result = update->base_version == NONE || update->base_version == membership->version;

	if (!result)
	{
		session_host_lost(session);
		return 0;
	}
	previous = *membership;
	memcpy(previous_states, session->member_states, sizeof(previous_states));
	membership->version = update->update_version;
	session->membership_change_count++;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		old_to_new[i] = NONE;
	if (update->base_version != NONE)
		for (i = 0; i < membership->member_count; i++)
			old_to_new[i] = i;

	/* the old slots mapped to the new first, so an arriving machine can take a vacated slot */
	for (i = 0; result && i < update->member_change_count; i++)
	{
		struct network_halo2_member_change const *change = &update->member_changes[i];

		if (change->previous_member_index == NONE)
		{
			if (change->new_member_index < 0 || change->new_member_index >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION ||
				!change->has_property_update)
				result = 0;
		}
		else if (update->base_version == NONE || change->previous_member_index < 0 || change->previous_member_index >= previous.member_count ||
			memcmp(&previous.members[change->previous_member_index].identity, change->machine_identity, sizeof(change->machine_identity)) ||
			old_to_new[change->previous_member_index] != change->previous_member_index)
			result = 0;
		else if (change->new_member_index == NONE)
		{
			if (change->has_property_update)
				result = 0;
			else
				old_to_new[change->previous_member_index] = NONE;
		}
		else if (change->new_member_index < 0 || change->new_member_index >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION)
			result = 0;
		else
			old_to_new[change->previous_member_index] = change->new_member_index;
	}

	/* then the members' records added, removed and moved, from the saved roster */
	if (result)
	{
		if (update->base_version != NONE)
			retained_mask = (1U << previous.member_count) - 1;
		for (i = 0; result && i < update->member_change_count; i++)
		{
			struct network_halo2_member_change const *change = &update->member_changes[i];
			int valid = 0;

			if (change->previous_member_index == NONE)
			{
				struct network_halo2_session_member *added = &membership->members[change->new_member_index];
				int occupied = 0;

				if (update->base_version != NONE)
					for (j = 0; j < previous.member_count; j++)
						if (old_to_new[j] == change->new_member_index)
							occupied = 1;
				if (!occupied)
				{
					memset(added, 0, sizeof(*added));
					added->properties_valid = change->has_valid_properties;
					memcpy(&added->identity, change->machine_identity, sizeof(added->identity));
					for (j = 0; j < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE; j++)
						added->player_indices[j] = NONE;
					member_properties_apply_update(&added->properties, &change->properties);
					added_mask |= 1U << change->new_member_index;
					valid = 1;
				}
			}
			else if (change->new_member_index == NONE)
			{
				removed_mask |= 1U << change->previous_member_index;
				retained_mask &= ~(1U << change->previous_member_index);
				valid = 1;
			}
			else
			{
				struct network_halo2_session_member const *previous_member = &previous.members[change->previous_member_index];
				struct network_halo2_session_member *moved = &membership->members[change->new_member_index];

				if (change->previous_member_index != change->new_member_index)
					*moved = *previous_member;
				if (change->has_property_update)
				{
					moved->properties_valid = change->has_valid_properties;
					member_properties_apply_update(&moved->properties, &change->properties);
				}
				if (change->previous_member_index != change->new_member_index)
				{
					old_to_new[change->previous_member_index] = change->new_member_index;
					moved_mask |= 1U << change->new_member_index;
					retained_mask &= ~(1U << change->previous_member_index);
				}
				valid = change->has_property_update || change->previous_member_index != change->new_member_index;
			}
			if (!valid)
				result = 0;
		}
	}

	/* the members counted; a full roster matched to the old by identity, to keep their channels */
	if (result)
	{
		if (update->base_version == NONE)
		{
			if (added_mask == (1U << update->member_change_count) - 1)
			{
				membership->member_count = update->member_change_count;
				for (i = 0; i < previous.member_count; i++)
				{
					for (j = 0; j < membership->member_count; j++)
						if (!memcmp(&previous.members[i].identity, &membership->members[j].identity, sizeof(membership->members[j].identity)))
							old_to_new[i] = j;
					if (old_to_new[i] == NONE)
						removed_mask |= 1U << i;
				}
			}
			else
				result = 0;
		}
		else
		{
			uint32_t occupied_mask = retained_mask | moved_mask | added_mask;
			int32_t first_free = NONE;

			for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
			{
				if (occupied_mask & (1U << i))
				{
					if (first_free != NONE)
					{
						result = 0;
						break;
					}
				}
				else if (first_free == NONE)
					first_free = i;
			}
			membership->member_count = first_free == NONE ? NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION : first_free;
		}
	}

	/* the channels follow their members; each newcomer gets one */
	if (result)
	{
		int32_t new_to_old[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];

		for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
			new_to_old[i] = NONE;
		for (i = 0; i < previous.member_count; i++)
			if (!(removed_mask & (1U << i)) && old_to_new[i] != NONE)
				new_to_old[old_to_new[i]] = i;
		for (i = 0; i < previous.member_count; i++)
			if (removed_mask & (1U << i))
			{
				session->member_states[i] = previous_states[i];
				session_member_state_dispose(session, i);
				previous_states[i].is_initialized = 0;
			}
		memset(session->member_states, 0, sizeof(session->member_states));
		for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
			session->member_states[i].channel_index = NONE;
		for (i = 0; i < membership->member_count; i++)
		{
			if (new_to_old[i] != NONE)
				session->member_states[i] = previous_states[new_to_old[i]];
			else
			{
				int32_t channel = network_halo2_observer_attach_channel(session->observer, session->owner_index, &membership->members[i].identity);

				if (channel != NONE)
					session_member_state_initialize(session, i, 1, channel);
				else
					result = 0;
			}
		}
	}

	/* the host and this machine kept; a partial update moves the players with their machines */
	if (result)
	{
		if (old_to_new[session->host_member_index] == NONE)
			result = 0;
		else
			session->host_member_index = old_to_new[session->host_member_index];
		if (old_to_new[session->local_member_index] == NONE)
			result = 0;
		else
			session->local_member_index = old_to_new[session->local_member_index];
		if (update->base_version != NONE)
		{
			for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
			{
				if (membership->player_mask & (1U << i))
				{
					int32_t new_member_index = old_to_new[membership->players[i].member_index];

					if (new_member_index == NONE)
					{
						membership->player_mask &= ~(1U << i);
						membership->player_count--;
					}
					else
						membership->players[i].member_index = new_member_index;
				}
			}
		}
	}

	if (result)
	{
		if (update->base_version == NONE && !update->has_leader)
			result = 0;
		else if (update->has_leader)
		{
			if (update->leader_index < 0 || update->leader_index >= membership->member_count)
				result = 0;
			else
				membership->leader_index = update->leader_index;
		}
	}

	/* the players' changes last, as additions use the new member indices */
	if (result)
	{
		if (update->base_version == NONE)
		{
			membership->player_count = 0;
			membership->player_mask = 0;
			for (i = 0; i < membership->member_count; i++)
			{
				for (j = 0; j < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE; j++)
					membership->members[i].player_indices[j] = NONE;
				membership->members[i].player_count = 0;
			}
		}
		for (i = 0; result && i < update->player_change_count; i++)
		{
			struct network_halo2_player_change const *change = &update->player_changes[i];
			int32_t player_index = change->player_index;

			if (player_index < 0 || player_index >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION)
			{
				result = 0;
				break;
			}
			switch (change->kind)
			{
			case _network_halo2_player_change_remove:
				if (membership->player_mask & (1U << player_index))
					session_remove_player(session, player_index);
				else
					result = 0;
				break;
			case _network_halo2_player_change_add:
			{
				struct network_halo2_xuid id;

				memcpy(&id, change->user_identity, sizeof(id));
				if ((membership->player_mask & (1U << player_index)) || change->member_index < 0 ||
					change->member_index >= membership->member_count || change->local_user_index < 0 ||
					change->local_user_index >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE ||
					membership->members[change->member_index].player_indices[change->local_user_index] != NONE ||
					session_find_player(session, &id) != NONE)
				{
					result = 0;
					break;
				}
				session_add_player(session, change->member_index, &id, player_index, change->local_user_index);
			}
			/* fall through: an addition copies the properties too (zeros where the message has none) */
			case _network_halo2_player_change_update:
				if (membership->player_mask & (1U << player_index))
				{
					struct network_halo2_session_player *player = &membership->players[player_index];

					player->controller_index = change->controller_index;
					player->requested_properties = change->requested_properties;
					player->assigned_properties = change->assigned_properties;
					player->voice_flags = change->voice_flags;
				}
				else
					result = 0;
				break;
			default:
				result = 0;
				break;
			}
		}
	}
	if (!result)
	{
		session->has_membership_error = 1;
		network_halo2_session_close(session);
	}
	return result;
}

int network_halo2_session_handle_parameters_update(struct network_halo2_game_session *session,
	struct network_halo2_parameters_update const *update)
{
	/* K network_session_handle_parameters_update (@retail 0x5d9e0) */
	static struct network_halo2_parameters_snapshot parameters;
	int result = network_halo2_session_merge_parameters_update(session, update, &parameters);

	if (result)
	{
		session->parameters = parameters;
		if (update->has_mode_update && update->requires_mode_acknowledgement)
		{
			struct network_halo2_mode_acknowledge reply;

			memset(&reply, 0, sizeof(reply));
			reply.session_id = session->session_id;
			reply.mode = session->parameters.mode;
			reply.mode_count = session->parameters.mode_change_count;
			session_send_to_member(session, session->host_member_index, SEND_ON_CHANNEL, _network_halo2_message_mode_acknowledge, &reply);
		}
	}
	else
		session_host_lost(session);
	return result;
}

/* K network_session_build_browser_summary (@retail 0x64d70): the
session's listing for other machines' browsers, in its search replies;
true if the session is live. (Ours: one session, the session manager's
state not ported (none), no game running to give scores or a clock, so
the players are in their roster order as K's sort leaves them then) */
int network_halo2_session_build_browser_summary(struct network_halo2_game_session const *session,
	struct network_halo2_session_description *output)
{
	struct network_halo2_session_membership const *membership = &session->membership;
	struct network_halo2_parameters_snapshot const *parameters = &session->parameters;
	int32_t used, machine_limit, i, count = 0;

	if (!session->network_type || session->network_type == NONE || !NETWORK_HALO2_SESSION_STATE_IS_LIVE(session->state) ||
		session->host_member_index == NONE)
		return 0;
	memset(output, 0, sizeof(*output));
	output->version = SESSION_DESCRIPTION_VERSION;
	output->unlisted = 0;
	output->protocol = NETWORK_HALO2_SESSION_PROTOCOL;
	output->build = SESSION_GAME_BUILD_NUMBER;
	output->compatible_build = SESSION_GAME_BUILD_NUMBER;
	output->network_type = (int16_t)session->network_type;
	output->session_kind = 0; /* (K c_network_game_session::session_kind: the party's) */
	output->privacy = (int16_t)parameters->privacy;
	if (membership->leader_index >= 0 && membership->leader_index < membership->member_count)
	{
		memcpy(output->name, membership->members[membership->leader_index].properties.session_name, sizeof(output->name));
		output->name[NETWORK_HALO2_PLAYER_NAME_LENGTH - 1] = 0;
	}
	memcpy(output->session_id, &session->session_id, sizeof(output->session_id));
	memcpy(output->host_address, membership->members[session->host_member_index].identity.bytes, sizeof(output->host_address));
	used = membership->player_count;
	machine_limit = parameters->max_member_count;
	/* (once every machine's place is taken, the browser shows no openings) */
	switch (output->privacy)
	{
	case 0: /* K _network_session_privacy_public */
		output->public_used = (int16_t)used;
		if (membership->member_count < machine_limit)
			output->public_open = (int16_t)(parameters->max_player_count - used);
		break;
	case SESSION_PRIVACY_PRIVATE:
		output->private_used = (int16_t)used;
		if (membership->member_count < machine_limit)
			output->private_open = (int16_t)(parameters->max_player_count - used);
		break;
	default: /* K _network_session_privacy_closed */
		output->private_used = (int16_t)used;
		break;
	}
	output->party_purpose = SESSION_PARTY_PURPOSE_OWN_GAME;
	output->state = 0; /* K _session_manager_state_none */
	output->engine_type = parameters->multiplayer_rules.engine_type;
	output->campaign_id = parameters->campaign_id;
	output->difficulty = parameters->selected_difficulty;
	output->map_id = parameters->map_id;
	output->teams = (parameters->multiplayer_rules.rule_flags & SESSION_VARIANT_TEAMS_FLAG) != 0;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		struct network_halo2_session_player const *player = &membership->players[i];

		if (!(membership->player_mask & (1U << i)))
			continue;
		memcpy(output->player_id_list[count], &player->identity, sizeof(output->player_id_list[count]));
		memcpy(output->player_names[count], player->assigned_properties.name, sizeof(output->player_names[count]));
		output->player_scores[count] = 0;
		output->player_teams[count] = player->assigned_properties.team;
		output->player_appearances[count] = player->assigned_properties.appearance;
		count++;
	}
	output->player_count = (int16_t)count;
	return 1;
}

/* K session_player_table_build_entry (@retail 0x6e910), without a hopper:
one player of the game's roster from the session's record of it. A team
game clamps an assigned team to the eight; a game without teams puts each
player on a side of its own (default_team, its roster index); a player
without a team stays without one */
static void session_player_table_build_entry(struct network_halo2_session_player const *player,
	struct network_halo2_machine_address const *machines, struct network_halo2_game_variant const *rules, int8_t default_team,
	struct network_halo2_parameters_update_player *output)
{
	output->is_present = 1;
	output->has_left = 0;
	output->address = machines[player->member_index];
	output->local_user_index = (int16_t)player->slot;
	output->controller_index = (uint32_t)player->controller_index;
	memcpy(output->user_identity, &player->identity, sizeof(output->user_identity));
	output->player_properties = player->assigned_properties;
	if (rules && output->player_properties.team != NONE)
	{
		if (rules->rule_flags & SESSION_VARIANT_TEAMS_FLAG) /* (K teams_enabled) */
		{
			if (output->player_properties.team < 0)
				output->player_properties.team = 0;
			else if (output->player_properties.team > NETWORK_HALO2_DESCRIPTION_MAXIMUM_TEAMS - 1)
				output->player_properties.team = NETWORK_HALO2_DESCRIPTION_MAXIMUM_TEAMS - 1;
		}
		else
			output->player_properties.team = default_team;
	}
}

/* K network_session_build_game_roster (@retail 0x6e720): the host's
roster of the next game in the session's parameters, the members' machines
and the players with a controller, once (a roster that is there stays);
true only while hosting. (The difficulty's two-player limit is for the
campaign, which this session doesn't start) */
int network_halo2_session_build_game_roster(struct network_halo2_game_session *session)
{
	struct network_halo2_parameters_snapshot *parameters = &session->parameters;
	int32_t i;

	if (session->state != _network_halo2_session_state_hosting)
		return 0;
	if (!parameters->has_game_roster)
	{
		struct network_halo2_game_roster_machines machines;
		struct network_halo2_parameters_update_player player;

		memset(&machines, 0, sizeof(machines));
		machines.machine_mask = (1U << session->membership.member_count) - 1;
		for (i = 0; i < session->membership.member_count; i++)
			memcpy(&machines.machines[i], session->membership.members[i].identity.bytes + NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET,
				sizeof(machines.machines[i]));
		memset(parameters->game_players, 0, sizeof(parameters->game_players));
		for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		{
			if (!(session->membership.player_mask & (1U << i)) || session->membership.players[i].controller_index == NONE)
				continue;
			memset(&player, 0, sizeof(player));
			session_player_table_build_entry(&session->membership.players[i], machines.machines, &parameters->multiplayer_rules,
				(int8_t)i, &player);
			memcpy(parameters->game_players[i], &player, sizeof(player));
		}
		/* K c_network_game_session::set_game_roster */
		parameters->has_game_roster = 1;
		parameters->game_machines = machines;
		parameters->version++;
	}
	return 1;
}

/* K network_session_set_mode (@retail 0x5a220) */
void network_halo2_session_set_mode(struct network_halo2_game_session *session, int32_t mode)
{
	int waiting = 0;
	int32_t i;

	if (session->parameters.mode == mode)
		return;
	for (i = 0; i < session->membership.member_count; i++)
	{
		if (session->member_states[i].has_channel)
		{
			session->member_states[i].owes_mode_ack = 1;
			waiting = 1;
		}
	}
	session->previous_mode = session->parameters.mode;
	session->is_awaiting_mode_acks = 1;
	session->mode_ack_start_time = session_time_now();
	session->parameters.mode = mode;
	session->parameters.mode_change_count++;
	session->parameters.mode_start_time = session_time_now();
	session->parameters.version++;
	if (!waiting)
		session->is_awaiting_mode_acks = 0;
}

int network_halo2_session_handle_mode_acknowledge(struct network_halo2_game_session *session,
	struct network_halo2_mode_acknowledge const *message, int32_t connection_index)
{
	int32_t member_index = network_halo2_session_find_member_by_connection(session, connection_index), i;
	struct network_halo2_session_member_state *state;

	if (member_index == NONE || member_index == session->local_member_index || !session->is_awaiting_mode_acks ||
		message->mode_count != session->parameters.mode_change_count || message->mode != session->parameters.mode)
		return 0;
	state = &session->member_states[member_index];
	if (!state->owes_mode_ack)
		return 0;
	state->owes_mode_ack = 0;
	for (i = 0; i < session->membership.member_count; i++)
		if (session->member_states[i].has_channel && session->member_states[i].owes_mode_ack)
			return 1;
	session->is_awaiting_mode_acks = 0;
	session->mode_acks_completed++;
	return 1;
}

/* ---------- the countdown and the next game */

/* K network_session_set_countdown (@retail 0x5df30): the host applies a
countdown request (seconds); true if the settings change. Only a request
credited to the leader starts or stops it; fewer seconds than at the start
of a delay clear the delay first, and a new delay applies only to a
countdown that runs and stays running */
static int session_set_countdown(struct network_halo2_game_session *session, int start, int32_t countdown, int32_t mode,
	int32_t member_index, uint32_t const *delaying_player_id)
{
	struct network_halo2_parameters_snapshot *parameters = &session->parameters;
	int apply_delay = 0, changed = 0;

	if (member_index != session->membership.leader_index)
		start = parameters->is_countdown_active;
	if (parameters->countdown_mode != _network_halo2_countdown_delay_none && parameters->countdown_time_at_delay > countdown)
	{
		parameters->countdown_mode = _network_halo2_countdown_delay_none;
		parameters->countdown_time_at_delay = NONE;
		memset(parameters->delaying_player_id, 0, sizeof(parameters->delaying_player_id));
		parameters->version++;
		changed = 1;
	}
	if (mode != _network_halo2_countdown_delay_none && start && parameters->is_countdown_active)
		apply_delay = 1;
	if ((int)parameters->is_countdown_active != (start != 0) || parameters->countdown_time != countdown || parameters->countdown_mode != mode)
	{
		parameters->is_countdown_active = (unsigned char)(start != 0);
		parameters->countdown_time = countdown;
		if (apply_delay)
		{
			parameters->countdown_mode = mode;
			parameters->countdown_time_at_delay = countdown;
			if (mode == _network_halo2_countdown_delay_by_player)
			{
				memcpy(parameters->delaying_player_id, delaying_player_id, sizeof(parameters->delaying_player_id));
				parameters->version++;
				return 1;
			}
		}
		else
		{
			parameters->countdown_mode = _network_halo2_countdown_delay_none;
			parameters->countdown_time_at_delay = NONE;
		}
		memset(parameters->delaying_player_id, 0, sizeof(parameters->delaying_player_id));
		parameters->version++;
		changed = 1;
	}
	return changed;
}

/* K network_session_stop_countdown (@retail 0x5bec0) */
int network_halo2_session_stop_countdown(struct network_halo2_game_session *session)
{
	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session))
		return 0;
	session_set_countdown(session, 0, 0 /* K k_countdown_stopped */, _network_halo2_countdown_delay_none,
		session->membership.leader_index, NULL);
	return 1;
}

/* K network_session_request_countdown_change (@retail 0x5bf10): the host
applies it, a peer sends it to the host (countdown-timer); true while the
session is live, even if nothing changes */
int network_halo2_session_request_countdown_change(struct network_halo2_game_session *session, int start, int32_t countdown,
	int32_t mode, uint32_t const *delaying_player_id)
{
	if (!network_halo2_session_is_live(session))
		return 0;
	if (network_halo2_session_is_host(session))
		session_set_countdown(session, start, countdown, mode, session->local_member_index, delaying_player_id);
	else
	{
		struct network_halo2_countdown_timer message;

		memset(&message, 0, sizeof(message));
		message.session_id = session->session_id;
		message.start = (unsigned char)(start != 0);
		message.countdown = countdown;
		message.countdown_mode = mode;
		if (mode == _network_halo2_countdown_delay_by_player)
			memcpy(message.delaying_player_id, delaying_player_id, sizeof(message.delaying_player_id));
		session_send_to_member(session, session->host_member_index, SEND_ON_CHANNEL, _network_halo2_message_countdown_timer, &message);
	}
	return 1;
}

/* K network_session_handle_countdown_timer (@retail 0x5dea0): a member's
request on the host; the sender's channel says whether the leader made it */
int network_halo2_session_handle_countdown_timer(struct network_halo2_game_session *session,
	struct network_halo2_countdown_timer const *message, int32_t connection_index)
{
	int32_t member_index;

	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session))
		return 0;
	member_index = network_halo2_session_find_member_by_connection(session, connection_index);
	if (member_index == NONE || member_index == session->local_member_index)
		return 0;
	session_set_countdown(session, message->start, message->countdown, message->countdown_mode, member_index,
		message->countdown_mode == _network_halo2_countdown_delay_by_player ? message->delaying_player_id : NULL);
	return 1;
}

/* K session_get_countdown (session_states.cpp): the seconds left, or NONE
without a live session and a running countdown; zero: it ran out */
int32_t network_halo2_session_countdown(struct network_halo2_game_session const *session)
{
	if (!network_halo2_session_is_live(session) || !session->parameters.is_countdown_active)
		return NONE;
	return session->parameters.countdown_time;
}

/* K network_session_host_prepare_game (@retail 0x6e620): the host's next
game in start-game mode, with a new id and seed and no roster or finish
request yet (c_network_game_session::set_game_id, write_initial_random_seed,
clear_end_requested, set_game_roster(NULL)); the seed is Kirk's, rand() ^
GetTickCount() ^ time(), which every machine's game starts with (K
network_session_start_game @retail 0x6ec80). (Ours: the id comes from the
clock and the old id, where XNet gives random bytes) */
void network_halo2_session_host_prepare_game(struct network_halo2_game_session *session)
{
	struct network_halo2_parameters_snapshot *parameters = &session->parameters;
	uint32_t low, high;

	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session) ||
		parameters->mode != _network_halo2_session_mode_start_game)
		return;
	low = ((uint32_t)parameters->game_id_low * 2654435761u) ^ (uint32_t)session_time_now();
	high = ((uint32_t)parameters->game_id_high * 2246822519u) ^ (uint32_t)session->session_id.low;
	parameters->game_id_low = (int32_t)low;
	parameters->game_id_high = (int32_t)high;
	/* (ours, a lab aid: HALO_H2_NET_LAB_GAME_ID=<16 hex digits, high half
	first> fixes the game's id, so a lab test's spawns, which the id seeds,
	are the same from run to run) */
	{
		char const *fixed = getenv("HALO_H2_NET_LAB_GAME_ID");

		if (fixed && *fixed)
		{
			unsigned long fixed_high = 0, fixed_low = 0;

			/* (16 digits: the high half, then the low; fewer: the high half alone) */
			sscanf(fixed, "%8lx%8lx", &fixed_high, &fixed_low);
			parameters->game_id_low = (int32_t)(uint32_t)fixed_low;
			parameters->game_id_high = (int32_t)(uint32_t)fixed_high;
		}
	}
	parameters->version++;
	parameters->initial_random_state = (int32_t)((uint32_t)rand() ^ (uint32_t)session_time_now() ^ (uint32_t)time(NULL));
	/* (ours, a lab aid: HALO_H2_NET_LAB_SEED=<hex> fixes the game's seed the same way) */
	{
		char const *fixed = getenv("HALO_H2_NET_LAB_SEED");

		if (fixed && *fixed)
			parameters->initial_random_state = (int32_t)(uint32_t)strtoul(fixed, NULL, 16);
	}
	parameters->version++;
	parameters->is_end_requested = 0;
	parameters->version++;
	parameters->has_game_roster = 0;
	memset(&parameters->game_machines, 0, sizeof(parameters->game_machines));
	memset(parameters->game_players, 0, sizeof(parameters->game_players));
	parameters->version++;
}

/* ---------- the peers' requests */

int network_halo2_session_set_local_properties(struct network_halo2_game_session *session,
	struct network_halo2_member_properties const *properties)
{
	if (!network_halo2_session_is_live(session))
		return 0;
	if (network_halo2_session_is_host(session))
	{
		session->membership.members[session->local_member_index].properties_valid = 1;
		session->membership.members[session->local_member_index].properties = *properties;
		session_roster_changed(session);
	}
	else
	{
		struct network_halo2_peer_properties message;

		memset(&message, 0, sizeof(message));
		message.session_id = session->session_id;
		/* (the same bytes: the member's properties after the session id) */
		memcpy((unsigned char *)&message + sizeof(message.session_id), properties, sizeof(*properties));
		session_send_to_host(session, _network_halo2_message_peer_properties, &message);
	}
	return 1;
}

int network_halo2_session_player_add(struct network_halo2_game_session *session, int32_t slot, struct network_halo2_xuid const *identity,
	int32_t controller_index, struct network_halo2_player_properties const *properties, int32_t voice_flags)
{
	if (!network_halo2_session_is_live(session))
		return 0;
	if (network_halo2_session_is_host(session))
	{
		int32_t player_index = session_add_local_player(session, session->local_member_index, slot, identity);
		struct network_halo2_session_player *player;

		if (player_index == NONE)
			return 0;
		player = &session->membership.players[player_index];
		player->controller_index = controller_index;
		player->requested_properties = *properties;
		player->voice_flags = voice_flags;
	}
	else
	{
		struct network_halo2_player_add message;

		memset(&message, 0, sizeof(message));
		message.session_id = session->session_id;
		message.slot = slot;
		memcpy(message.identity, identity, sizeof(message.identity));
		message.controller_index = controller_index;
		message.properties = *properties;
		message.voice_flags = voice_flags;
		session_send_to_host(session, _network_halo2_message_player_add, &message);
	}
	return 1;
}

/* K network_session_player_set_properties (@retail 0x5a9c0): a local
player's request, the host's own at once (the assigned settings left to the
host's update), a peer's sent to the host */
int network_halo2_session_player_set_properties(struct network_halo2_game_session *session, int32_t slot,
	struct network_halo2_player_properties const *properties, int32_t controller_index, int32_t voice_flags)
{
	if (!network_halo2_session_is_live(session) || slot < 0 || slot >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE)
		return 0;
	if (network_halo2_session_is_host(session))
	{
		int32_t player_index = session->membership.members[session->local_member_index].player_indices[slot];
		struct network_halo2_session_player *player;

		if (player_index == NONE)
			return 0;
		player = &session->membership.players[player_index];
		player->controller_index = controller_index;
		player->requested_properties = *properties;
		player->voice_flags = voice_flags;
		session_roster_changed(session);
	}
	else
	{
		struct network_halo2_player_properties_message message;

		memset(&message, 0, sizeof(message));
		message.session_id = session->session_id;
		message.slot = slot;
		message.controller_index = controller_index;
		message.voice_flags = voice_flags;
		message.properties = *properties;
		session_send_to_host(session, _network_halo2_message_player_properties, &message);
	}
	return 1;
}

int network_halo2_session_host_set_player_properties(struct network_halo2_game_session *session, int32_t player_index,
	struct network_halo2_player_properties const *properties)
{
	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session) || session_is_ending_or_moving(session))
		return 0;
	session->membership.players[player_index].assigned_properties = *properties;
	session_roster_changed(session);
	return 1;
}

/* ---------- the host's handlers */

int network_halo2_session_handle_peer_properties(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_peer_properties const *message)
{
	struct network_halo2_session_member *member;
	int32_t member_index;
	int became_valid = 0;

	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session))
		return 0;
	member_index = network_halo2_session_find_member_by_connection(session, connection_index);
	if (member_index == NONE || member_index == session->local_member_index)
		return 0;
	member = &session->membership.members[member_index];
	if (!member->properties_valid)
	{
		member->properties_valid = 1;
		became_valid = 1;
	}
	if (memcmp(&member->properties, (unsigned char const *)message + sizeof(message->session_id), sizeof(member->properties)))
		memcpy(&member->properties, (unsigned char const *)message + sizeof(message->session_id), sizeof(member->properties));
	else if (!became_valid)
		return 1;
	session_roster_changed(session);
	return 1;
}

int network_halo2_session_handle_peer_establish(struct network_halo2_game_session *session, int32_t connection_index)
{
	int32_t channel_index = network_halo2_observer_find_channel(session->observer, session->owner_index, connection_index);
	int32_t member_index = network_halo2_session_find_member_by_channel(session, channel_index);

	if (network_halo2_session_is_host(session) && member_index != NONE && member_index != session->local_member_index)
	{
		session->member_states[member_index].needs_reestablishment = 0;
		return 1;
	}
	if (!network_halo2_session_is_host(session))
	{
		struct network_halo2_host_decline message;

		memset(&message, 0, sizeof(message));
		message.session_id = session->session_id;
		message.has_details = 1;
		message.recognizes_sender = member_index != NONE;
		if (network_halo2_session_is_live(session))
		{
			message.has_identity = 1;
			message.identity = session->membership.members[session->host_member_index].identity;
		}
		if (channel_index != NONE)
			network_halo2_observer_send_message(session->observer, session->owner_index, channel_index, 0, _network_halo2_message_host_decline,
				&message);
		return 1;
	}
	return 0;
}

int network_halo2_session_handle_host_decline(struct network_halo2_game_session *session, int32_t connection_index)
{
	int32_t member_index = network_halo2_session_find_member_by_connection(session, connection_index);

	if (network_halo2_session_is_live(session) && !network_halo2_session_is_host(session))
	{
		if (member_index == session->host_member_index)
			session_host_lost(session);
	}
	else if (session->state == _network_halo2_session_state_joining && member_index == session->host_member_index)
		network_halo2_session_leave(session, 0);
	return 1;
}

int network_halo2_session_handle_player_add(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_player_add const *message)
{
	int32_t member_index, player_index;
	struct network_halo2_xuid identity;

	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session))
		return 0;
	member_index = network_halo2_session_find_member_by_connection(session, connection_index);
	if (member_index == NONE || member_index == session->local_member_index)
		return 0;
	if (message->slot < 0 || message->slot >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE)
		return 0;
	memcpy(&identity, message->identity, sizeof(identity));
	player_index = session_add_local_player(session, member_index, message->slot, &identity);
	if (player_index != NONE)
	{
		struct network_halo2_session_player *player = &session->membership.players[player_index];

		player->controller_index = message->controller_index;
		player->requested_properties = message->properties;
		player->voice_flags = message->voice_flags;
	}
	else
	{
		struct network_halo2_player_refuse refuse;

		memset(&refuse, 0, sizeof(refuse));
		refuse.session_id = session->session_id;
		refuse.slot = message->slot;
		memcpy(refuse.identity, message->identity, sizeof(refuse.identity));
		if (session->member_states[member_index].has_channel)
			network_halo2_observer_send_message(session->observer, session->owner_index, session->member_states[member_index].channel_index, 0,
				_network_halo2_message_player_refuse, &refuse);
	}
	return 1;
}

int network_halo2_session_handle_player_refuse(struct network_halo2_game_session *session, struct network_halo2_player_refuse const *message)
{
	if (message->slot >= 0 && message->slot < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE &&
		session->membership.members[session->local_member_index].player_indices[message->slot] == NONE)
		session->refused_player_mask |= 1U << message->slot;
	return 0;
}

int network_halo2_session_handle_player_remove(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_player_remove const *message)
{
	int32_t member_index, player_index;

	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session))
		return 0;
	member_index = network_halo2_session_find_member_by_connection(session, connection_index);
	if (member_index == NONE || member_index == session->local_member_index || message->slot < 0 ||
		message->slot >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE)
		return 0;
	player_index = session->membership.members[member_index].player_indices[message->slot];
	if (player_index == NONE)
		return 0;
	session_remove_player(session, player_index);
	session_roster_changed(session);
	return 1;
}

int network_halo2_session_handle_player_properties(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_player_properties_message const *message)
{
	struct network_halo2_session_player *player;
	int32_t member_index, player_index;
	int changed = 0;

	if (!network_halo2_session_is_live(session) || !network_halo2_session_is_host(session))
		return 0;
	member_index = network_halo2_session_find_member_by_connection(session, connection_index);
	if (member_index == NONE || member_index == session->local_member_index || message->slot < 0 ||
		message->slot >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE)
		return 0;
	player_index = session->membership.members[member_index].player_indices[message->slot];
	if (player_index == NONE)
		return 0;
	player = &session->membership.players[player_index];
	if (player->controller_index != message->controller_index)
	{
		player->controller_index = message->controller_index;
		changed = 1;
	}
	if (memcmp(&player->requested_properties, &message->properties, sizeof(player->requested_properties)))
	{
		player->requested_properties = message->properties;
		changed = 1;
	}
	if (player->voice_flags != message->voice_flags)
	{
		player->voice_flags = message->voice_flags;
		changed = 1;
	}
	if (changed)
		session_roster_changed(session);
	return 1;
}

/* ---------- the change of host's messages */

/* K network_session_handle_host_handoff (@retail 0x5e210): the host's choice of a successor, saved and echoed when
it names another member (unless this machine is the one named and is leaving); outside a live session this
machine leaves */
int network_halo2_session_handle_host_handoff(struct network_halo2_game_session *session, struct network_halo2_handoff const *message)
{
	int32_t member_index = message->member_index;

	if (!network_halo2_session_is_live(session))
	{
		network_halo2_session_leave(session, 0);
		return 0;
	}
	if (member_index < 0 || member_index >= session->membership.member_count ||
		memcmp(&message->identity, &session->membership.members[member_index].identity, sizeof(message->identity)) ||
		member_index == session->host_member_index)
		return 0;
	if (member_index != session->local_member_index || !network_halo2_session_has_begun_leaving(session))
	{
		struct network_halo2_handoff reply;

		memset(&reply, 0, sizeof(reply));
		reply.session_id = session->session_id;
		session->pending_host_index = member_index;
		reply.member_index = message->member_index;
		reply.identity = message->identity;
		session_send_to_host(session, _network_halo2_message_peer_handoff, &reply);
	}
	return 1;
}

/* K network_session_handle_host_handoff_acknowledge (@retail 0x5e340): a peer agrees on the proposed successor */
int network_halo2_session_handle_host_handoff_acknowledge(struct network_halo2_game_session *session, int32_t connection_index,
	struct network_halo2_handoff const *message)
{
	struct network_halo2_session_handoff *handoff = &session->state_data.handoff;
	int32_t member_index, proposed;

	if (session->state != _network_halo2_session_state_host_handoff || !handoff->is_proposed)
		return 0;
	member_index = network_halo2_session_find_member_by_connection(session, connection_index);
	if (member_index == NONE || member_index == session->local_member_index || member_index == session->host_member_index)
		return 0;
	proposed = message->member_index;
	if (proposed < 0 || proposed >= session->membership.member_count || proposed != handoff->selected_host_index ||
		memcmp(&message->identity, &session->membership.members[proposed].identity, sizeof(message->identity)))
		return 0;
	handoff->acknowledged_mask |= 1U << member_index;
	return 1;
}

/* K c_session_message_dispatcher::handle_host_transition (@retail 0x943d0): the host's order to the chosen
successor, which takes over (and looks for a better host after, if a game is running) */
void network_halo2_session_handle_host_transition(struct network_halo2_game_session *session, int32_t connection_index)
{
	if (network_halo2_session_connection_is_host(session, connection_index) && session->pending_host_index == session->local_member_index)
		session_become_host(session, session->parameters.mode == _network_halo2_session_mode_in_game);
}

/* K network_session_handle_host_reestablish (@retail 0x5e3f0): a machine says it is the host. A peer in an election
takes it, as does one whose choice it is or whose host no longer answers; a host steps down, telling its peers who
takes over (and leaves after, if it was leaving). This machine confirms the host it follows. True if the sender is
that host */
int network_halo2_session_handle_host_reestablish(struct network_halo2_game_session *session, struct network_halo2_address const *address)
{
	int32_t sender_index = network_halo2_session_find_member_by_address(session, address);
	int was_host = 0, leave_after_handoff = 0;

	if (sender_index != NONE && sender_index != session->local_member_index)
	{
		int32_t state = session->state;
		int accept_host = 0;

		if (state == _network_halo2_session_state_election)
			accept_host = 1;
		else if (NETWORK_HALO2_SESSION_STATE_IS_LIVE(state) && sender_index != session->host_member_index)
		{
			if (sender_index == session->pending_host_index)
				accept_host = 1;
			else if (!network_halo2_session_is_host(session))
			{
				int32_t channel_index = session->member_states[session->host_member_index].channel_index;

				if (channel_index == NONE ||
					!network_halo2_observer_channel_is_responsive(session->observer, session->owner_index, channel_index))
					accept_host = 1;
			}
		}
		if (accept_host)
		{
			if (network_halo2_session_is_host(session))
			{
				struct network_halo2_host_decline message;

				memset(&message, 0, sizeof(message));
				message.session_id = session->session_id;
				message.has_details = 1;
				message.recognizes_sender = 1;
				message.has_identity = 1;
				message.identity = session->membership.members[sender_index].identity;
				session_send_to_members(session, SEND_ON_CHANNEL, _network_halo2_message_host_decline, &message);
				was_host = 1;
				if (session->state == _network_halo2_session_state_host_handoff && session->state_data.handoff.is_leaving)
					leave_after_handoff = 1;
			}
			session->host_member_index = sender_index;
			session->pending_host_index = NONE;
			if (was_host)
				session_reset_membership(session, 0);
			if (session->state != _network_halo2_session_state_leaving)
				session_enter_state_established(session);
		}
	}
	if (network_halo2_session_address_is_host(session, address))
	{
		struct network_halo2_session_member_state const *member_state = &session->member_states[session->host_member_index];
		struct network_halo2_session_id id = session->session_id;

		if (member_state->has_channel)
			network_halo2_observer_send_message(session->observer, session->owner_index, member_state->channel_index, 0,
				_network_halo2_message_peer_reestablish, &id);
		if (leave_after_handoff)
			network_halo2_session_leave(session, 0);
		return 1;
	}
	return 0;
}

/* K network_session_handle_peer_ready (@retail 0x5e640): a peer confirms the new host */
int network_halo2_session_handle_peer_ready(struct network_halo2_game_session *session, int32_t connection_index)
{
	int32_t member_index;

	if (session->state != _network_halo2_session_state_host_transition)
		return 0;
	member_index = network_halo2_session_find_member_by_connection(session, connection_index);
	if (member_index == NONE || member_index == session->local_member_index || member_index == session->host_member_index)
		return 0;
	session->state_data.transition.ready_mask |= 1U << member_index;
	session->member_states[member_index].needs_reestablishment = 0;
	return 1;
}

/* K network_session_handle_election_refuse (@retail 0x5ece0): a peer out of the vote */
int network_halo2_session_handle_election_refuse(struct network_halo2_game_session *session, struct network_halo2_address const *address)
{
	struct network_halo2_session_election *election = &session->state_data.election;
	int32_t member_index;
	uint32_t bit;

	if (session->state != _network_halo2_session_state_election)
		return 0;
	member_index = network_halo2_session_find_member_by_address(session, address);
	if (member_index == NONE || member_index == session->local_member_index)
		return 0;
	bit = 1U << member_index;
	election->participating_member_mask &= ~bit;
	election->failed_member_mask |= bit;
	if (session_peer_map_set_agreement(&election->map, &session->membership.members[member_index].identity, 0))
		election->selection_time = session_time_now();
	return 1;
}

/* K network_session_handle_election (@retail 0x5e7f0): a peer's proposal. This machine compares it with its own
(a known candidate with a newer roster wins; at the same version, the one that reaches more machines, then the
higher bandwidth, then the lower roster index), tells the sender it is the host, or ignores it. True if no
refusal is due */
int network_halo2_session_handle_election(struct network_halo2_game_session *session, struct network_halo2_address const *address,
	struct network_halo2_election const *message, int32_t *refusal_reason, int *has_host_identity,
	struct network_halo2_member_identity *host_identity)
{
	int32_t sender = network_halo2_session_find_member_by_address(session, address);
	int32_t state = session->state;
	int result = 0, compare_proposals = 0, reestablish_host = 0, suppress_refusal = 0;

	if (state == _network_halo2_session_state_none || state == _network_halo2_session_state_disconnected)
		*refusal_reason = ELECTION_REFUSAL_NO_SESSION;
	else if (state == _network_halo2_session_state_election)
		compare_proposals = 1;
	else if (state <= _network_halo2_session_state_leaving_join || state > _network_halo2_session_state_host_transition)
		*refusal_reason = ELECTION_REFUSAL_JOINING;
	else if (network_halo2_session_has_begun_leaving(session) && !network_halo2_session_is_host(session))
		*refusal_reason = ELECTION_REFUSAL_LEAVING;
	else if (state == _network_halo2_session_state_host_transition)
	{
		suppress_refusal = 1;
		if (sender != NONE)
			reestablish_host = 1;
	}
	else
	{
		int32_t host_index = session->host_member_index;
		struct network_halo2_member_identity const *identity = &session->membership.members[host_index].identity;
		struct network_halo2_session_member_state const *host_state = &session->member_states[host_index];
		int same_previous_host = !memcmp(identity, &message->map.previous_host, sizeof(*identity));

		if (network_halo2_session_is_host(session))
		{
			if (sender == NONE)
			{
				*refusal_reason = ELECTION_REFUSAL_UNKNOWN_TO_HOST;
				*has_host_identity = 1;
				*host_identity = *identity;
			}
			else
			{
				suppress_refusal = 1;
				reestablish_host = 1;
			}
		}
		else if (host_state->channel_index != NONE &&
			network_halo2_observer_channel_is_responsive(session->observer, session->owner_index, host_state->channel_index))
		{
			*refusal_reason = same_previous_host ? ELECTION_REFUSAL_HOST_RESPONDS : ELECTION_REFUSAL_OTHER_HOST;
			*has_host_identity = 1;
			*host_identity = *identity;
		}
		else if (session->membership.version == NONE)
			*refusal_reason = ELECTION_REFUSAL_NO_ROSTER;
		else if (host_state->channel_index != NONE &&
			session->observer->channels[host_state->channel_index].state == _network_halo2_channel_state_established && !same_previous_host)
			suppress_refusal = 1;
		else
			compare_proposals = 1;
	}
	if (compare_proposals)
	{
		/* (K: on the Xbox a stranger's proposal starts an election too; Kirk's PC build, followed here, needs a member) */
		if (session->state != _network_halo2_session_state_election && sender != NONE)
			session_enter_state_election(session);
		if (sender == NONE || sender == session->local_member_index)
			*refusal_reason = ELECTION_REFUSAL_UNKNOWN_SENDER;
		else
		{
			struct network_halo2_session_election *election = &session->state_data.election;
			struct network_halo2_peer_map proposal = message->map, *map = &election->map;
			struct network_halo2_member_identity const *sender_identity = &session->membership.members[sender].identity;
			struct network_halo2_member_identity const *local_identity =
				&session->membership.members[session->local_member_index].identity;
			int prefer_proposal = 0, same_candidate = 0, invalid_candidate = 0;
			int32_t candidate_index;

			session_peer_map_update_reachable(local_identity, &proposal, sender_identity);
			session_peer_map_update_reachable(local_identity, map, sender_identity);
			candidate_index = network_halo2_session_find_member(session, &proposal.proposed_host);
			if (proposal.membership_version > map->membership_version)
			{
				if (candidate_index != NONE)
					prefer_proposal = 1;
			}
			else if (proposal.membership_version == map->membership_version)
			{
				if (candidate_index == NONE || candidate_index != proposal.host_member_index)
				{
					election->participating_member_mask &= ~(1U << sender);
					election->failed_member_mask |= 1U << sender;
					*refusal_reason = ELECTION_REFUSAL_OTHER_CANDIDATE;
					invalid_candidate = 1;
				}
				else if (candidate_index == map->host_member_index)
					same_candidate = 1;
				else
				{
					int32_t current_reach = session_count_bits(map->reachable_mask);
					int32_t proposed_reach = session_count_bits(proposal.reachable_mask);

					if (proposed_reach > current_reach)
						prefer_proposal = 1;
					else if (proposed_reach == current_reach)
					{
						if (proposal.host_bandwidth_estimate > map->host_bandwidth_estimate)
							prefer_proposal = 1;
						else if (proposal.host_bandwidth_estimate == map->host_bandwidth_estimate &&
							proposal.host_member_index < map->host_member_index)
							prefer_proposal = 1;
					}
				}
			}
			if (!invalid_candidate)
			{
				election->participating_member_mask |= 1U << sender;
				election->failed_member_mask &= ~(1U << sender);
				election->answer_times[sender] = session_time_now();
				if (same_candidate)
				{
					if (session_peer_map_set_agreement(map, sender_identity, 1))
						election->selection_time = session_time_now();
				}
				else if (prefer_proposal)
				{
					*map = proposal;
					election->selected_host_index = candidate_index;
					election->selection_time = session_time_now();
					session_peer_map_set_agreement(map, local_identity, 1);
				}
				result = 1;
			}
			if (!same_candidate && !prefer_proposal && session_peer_map_set_agreement(map, sender_identity, 0))
				election->selection_time = session_time_now();
		}
	}
	if (reestablish_host)
	{
		struct network_halo2_session_member_state *member = &session->member_states[sender];
		struct network_halo2_session_id id = session->session_id;

		if (member->has_channel)
		{
			if (session->observer->channels[member->channel_index].state == _network_halo2_channel_state_established)
				network_halo2_observer_send_message(session->observer, session->owner_index, member->channel_index, 0,
					_network_halo2_message_host_reestablish, &id);
			network_halo2_observer_send_message(session->observer, session->owner_index, member->channel_index, 1,
				_network_halo2_message_host_reestablish, &id);
		}
		member->last_membership_version = NONE;
		member->last_parameters_version = NONE;
		member->needs_reestablishment = 1;
		if (session->state == _network_halo2_session_state_host_handoff)
			session_remove_host_candidate(session, sender);
	}
	if (!result && suppress_refusal)
		result = 1;
	return result;
}

/* ---------- the observer's owner (K c_network_game_session's c_network_channel_owner methods) */

/* K c_network_game_session::accepts_channel (@retail 0x5f360) */
static int session_accepts_channel(void *context, int32_t channel_index)
{
	struct network_halo2_game_session const *session = context;
	int32_t member_index;

	if (!network_halo2_session_is_live(session))
		return 0;
	member_index = network_halo2_session_find_member_by_channel(session, channel_index);
	if (member_index == session->host_member_index)
		return 1;
	return session->local_member_index == session->host_member_index && member_index != NONE;
}

/* K c_network_game_session::channel_may_retry_connection (@retail 0x5f3c0) */
static int session_channel_may_retry_connection(void *context, int32_t channel_index, int was_connected)
{
	struct network_halo2_game_session const *session = context;
	int32_t member_index = network_halo2_session_find_member_by_channel(session, channel_index);

	if (member_index == NONE)
		return 0;
	if (network_halo2_session_is_host(session) && !was_connected &&
		(!network_halo2_session_is_live(session) || !session->membership.members[member_index].player_count))
		return 0;
	if (network_halo2_session_has_begun_leaving(session) && !network_halo2_session_is_host(session))
		return 0;
	return 1;
}

/* K c_network_game_session::channel_connection_changed (@retail 0x5f480) */
static void session_channel_connection_changed(void *context, int32_t channel_index, int32_t local_sequence, int connected)
{
	struct network_halo2_game_session *session = context;
	int32_t member_index = network_halo2_session_find_member_by_channel(session, channel_index);

	(void)local_sequence;
	if (member_index == NONE)
		return;
	if (connected)
	{
		if (NETWORK_HALO2_SESSION_STATE_IS_LIVE(session->state) && member_index == session->host_member_index &&
			session->member_states[member_index].has_channel)
		{
			struct network_halo2_session_id id = session->session_id;

			network_halo2_observer_send_message(session->observer, session->owner_index, session->member_states[member_index].channel_index, 0,
				_network_halo2_message_peer_establish, &id);
		}
	}
	else
	{
		struct network_halo2_session_member_state *state = &session->member_states[member_index];

		if (NETWORK_HALO2_SESSION_STATE_IS_HOSTING(session->state))
		{
			state->last_membership_version = NONE;
			state->last_parameters_version = NONE;
			state->needs_reestablishment = 1;
		}
		else if (member_index == session->host_member_index)
			session_reset_refusals_and_clock(session);
		if (session->state == _network_halo2_session_state_host_transition)
		{
			session->state_data.transition.notified_mask &= ~(1U << member_index);
			session->state_data.transition.ready_mask &= ~(1U << member_index);
		}
	}
}

static int32_t session_find_member_by_channel_method(void *context, int32_t channel_index)
{
	return network_halo2_session_find_member_by_channel(context, channel_index);
}

struct network_halo2_channel_owner const network_halo2_session_channel_owner_methods =
{
	NULL,
	session_accepts_channel,
	session_accepts_channel, /* K channel_is_trusted (@retail 0x5f3b0): the same */
	session_channel_may_retry_connection,
	session_channel_connection_changed,
	NULL,
	session_find_member_by_channel_method,
};

/* ---------- once a frame */

/* K network_session_request_member_channels (@retail 0x62240) */
static void session_request_member_channels(struct network_halo2_game_session *session)
{
	int32_t i;

	if (session->state == _network_halo2_session_state_none)
		return;
	for (i = 0; i < session->membership.member_count; i++)
	{
		struct network_halo2_session_member_state const *member = &session->member_states[i];

		if (!member->has_channel)
			continue;
		if (!NETWORK_HALO2_SESSION_STATE_IS_HOSTING(session->state))
		{
			if (network_halo2_session_has_begun_leaving(session) || session->membership.version == NONE)
				continue;
			if ((NETWORK_HALO2_SESSION_STATE_IS_LIVE(session->state) || session->state == _network_halo2_session_state_joining) &&
				!session->membership.members[i].properties_valid)
				continue;
		}
		if (session->observer->channels[member->channel_index].state != _network_halo2_channel_state_closed)
			network_halo2_observer_request_channel(session->observer, member->channel_index);
	}
}

void network_halo2_session_run_state(struct network_halo2_game_session *session)
{
	int32_t i;

	if (session->state == _network_halo2_session_state_none || session->state == _network_halo2_session_state_disconnected)
		return;
	switch (session->state)
	{
	case _network_halo2_session_state_joining:
		session_update_joining(session);
		break;
	case _network_halo2_session_state_leaving_join:
		/* K network_session_update_leaving_join_timeout (@retail 0x618d0) */
		if (session_time_since(session->state_data.leaving_join.start_time) > SESSION_JOIN_ABORT_WAIT_TIME)
			network_halo2_session_close(session);
		else
			session_update_leaving_join(session);
		break;
	case _network_halo2_session_state_leaving:
		/* K network_session_update_leaving_timeout (@retail 0x61910) */
		if (session_time_since(session->state_data.leaving.start_time) > SESSION_LEAVE_REQUEST_WAIT_TIME)
			network_halo2_session_close(session);
		else
			session_update_leaving(session);
		break;
	case _network_halo2_session_state_disbanding:
		network_halo2_session_close(session);
		break;
	case _network_halo2_session_state_host_handoff:
		session_update_host_handoff(session);
		break;
	case _network_halo2_session_state_host_transition:
		session_update_host_transition(session);
		break;
	case _network_halo2_session_state_election:
		session_update_election(session);
		break;
	default:
		break;
	}
	if (session->state == _network_halo2_session_state_none)
		return;
	if (network_halo2_session_is_host(session))
	{
		session_expire_reservations(session);
		if (!session_is_ending_or_moving(session))
		{
			for (i = 0; i < session->membership.member_count; i++)
			{
				struct network_halo2_session_member_state const *member = &session->member_states[i];

				if (member->has_channel && session->observer->channels[member->channel_index].state == _network_halo2_channel_state_closed)
					session_disband_member(session, i);
			}
		}
	}
	else if (NETWORK_HALO2_SESSION_STATE_IS_LIVE(session->state))
	{
		if (session->observer->channels[session->member_states[session->host_member_index].channel_index].state ==
			_network_halo2_channel_state_closed)
			session_host_lost(session);
		if (NETWORK_HALO2_SESSION_STATE_IS_LIVE(session->state))
			session_send_time_synchronize(session);
	}
	if (session->state == _network_halo2_session_state_none)
		return;
	session_request_member_channels(session);
	if (network_halo2_session_is_host(session))
	{
		session_send_membership_updates(session);
		session_send_parameters_updates(session);
	}
}

#endif
