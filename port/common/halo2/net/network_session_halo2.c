/*
NETWORK_SESSION_HALO2.C

Halo 2's System Link session, the first cut (network_halo2.h): a host, a
machine that joins it, and a leave, in Halo 2's own messages through its
gateway (network_link_halo2.c), with the roster the host keeps and sends
(K s_membership_update) as the Xbox's does.

The steps are the Xbox's (K network_session_host_and_peers.cpp,
network_session_membership.cpp): the joining machine opens its channel
(connect-request, connect-establish), asks to join (join-request, with its
machine's identity and its players), and the host adds its machine and
players to the roster and sends the whole roster (membership-update, no
base version); the joiner reports its machine (peer-properties). Leaving
is leave-session, answered by leave-acknowledge, and the host sends the
roster without that machine. What is ours until the rest comes over: the
host's state machine here in place of Kirk's c_network_game_session (the
parameters, the election, the host handoff and the matchmaking parts are
not here), the channel messages carried by the gateway in place of the
observer's channels (the Xbox sends the roster on the channel), and the
join's session id: the joiner asks for "the session at this address"
(zero) where the Xbox's learns it from the host's broadcast reply (its
session description is not ported yet), then keeps the id the roster
gives it.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "network_halo2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void platform_log(char const *format, ...);
unsigned long system_milliseconds(void);
void Sleep(unsigned long milliseconds);

#ifndef NONE
#define NONE -1
#endif

enum
{
	SESSION_MAXIMUM_MEMBERS = 16,
	SESSION_RESEND_MILLISECONDS = 250,
	SESSION_LEAVE_MILLISECONDS = 3000,
	SESSION_QUERY_VERSION = NETWORK_HALO2_SESSION_QUERY_VERSION,
};

enum
{
	_session_role_none,
	_session_role_host,
	_session_role_peer,
};

enum
{
	_session_state_none,
	_session_state_hosting,
	_session_state_connecting,
	_session_state_joining,
	_session_state_joined,
	_session_state_leaving,
	_session_state_left,
	_session_state_refused,
};

static char const *const session_state_names[] =
{
	"none", "hosting", "connecting", "joining", "joined", "leaving", "left", "refused",
};

struct session_member
{
	unsigned char valid;
	struct network_halo2_member_identity identity;
	struct network_halo2_address address; /* (the host's own: none) */
	uint16_t machine_name[NETWORK_HALO2_MACHINE_NAME_LENGTH];
	int32_t map_load_status;
	int32_t map_load_percent;
};

struct session_player
{
	unsigned char valid;
	struct network_halo2_xuid identity;
	int16_t member_index;
	int16_t local_user_index;
	struct network_halo2_player_properties properties;
};

static struct
{
	int role;
	int state;
	struct network_halo2_message_table table;
	struct network_halo2_link link;
	struct network_halo2_message_gateway gateway;
	struct network_halo2_session_id session_id;
	int32_t update_version;
	struct session_member members[SESSION_MAXIMUM_MEMBERS];
	struct session_player players[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t local_member_index;
	struct network_halo2_member_identity local_identity;
	struct network_halo2_xuid local_player;
	uint16_t local_name[NETWORK_HALO2_PLAYER_NAME_LENGTH];
	struct network_halo2_address host_address;
	uint32_t connect_sequence;
	unsigned long next_send;
	int logged_members;
	int logged_players;
	int32_t logged_version;
	int32_t joins;
	/* (the synchronous game) */
	int32_t players_to_start; /* the host's: members before the first tick (HALO_H2_NET_PLAYERS) */
	unsigned char game_started;
	unsigned char member_in_game[SESSION_MAXIMUM_MEMBERS]; /* the host's: sent the synchronous join */
	int32_t member_acknowledged[SESSION_MAXIMUM_MEMBERS]; /* the host's: the last tick each applied */
	int32_t next_update; /* the peer's: the tick it takes next */
	int32_t queue_first, queue_count;
	int32_t action_sequence;
	int32_t updates_sent, updates_applied, updates_dropped;
	int32_t leaves;
} session;

/* the peer's queue of the host's ticks, oldest first (K s_simulation_block) */
enum { SESSION_TICK_QUEUE = 32 };
static struct simulation_halo2_block tick_queue[SESSION_TICK_QUEUE];

/* ---------- helpers */

static void word_string_from(uint16_t *words, int32_t count, char const *text)
{
	int32_t i;

	for (i = 0; i < count - 1 && text[i]; i++)
		words[i] = (unsigned char)text[i];
	for (; i < count; i++)
		words[i] = 0;
}

static void word_string_to(char *text, int32_t size, uint16_t const *words, int32_t count)
{
	int32_t i;

	for (i = 0; i < size - 1 && i < count && words[i]; i++)
		text[i] = words[i] < 0x80 ? (char)words[i] : '?';
	text[i] = 0;
}

static char const *address_text(struct network_halo2_address const *address)
{
	static char text[24];

	return network_transport_halo2_address_text(address, text);
}

static int member_count(void)
{
	int i, count = 0;

	for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
		count += session.members[i].valid != 0;
	return count;
}

static int player_count(void)
{
	int i, count = 0;

	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		count += session.players[i].valid != 0;
	return count;
}

static void log_membership(char const *why)
{
	int members = member_count(), players = player_count(), i;

	if (members == session.logged_members && players == session.logged_players && session.update_version == session.logged_version)
		return;
	session.logged_members = members;
	session.logged_players = players;
	session.logged_version = session.update_version;
	platform_log("halo2 net: membership (%s): %d member%s, %d player%s, version %ld, session %08lx%08lx", why, members,
		members == 1 ? "" : "s", players, players == 1 ? "" : "s", (long)session.update_version,
		(unsigned long)(uint32_t)session.session_id.high, (unsigned long)(uint32_t)session.session_id.low);
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		char name[NETWORK_HALO2_PLAYER_NAME_LENGTH + 1];

		if (!session.players[i].valid)
			continue;
		word_string_to(name, (int32_t)sizeof(name), session.players[i].properties.name, NETWORK_HALO2_PLAYER_NAME_LENGTH);
		platform_log("halo2 net:   player %d \"%s\" on machine %d", i, name, (int)session.players[i].member_index);
	}
}

static void send_message(struct network_halo2_address const *address, int32_t type, void const *message)
{
	if (!network_message_gateway_halo2_queue(&session.gateway, address, type, message))
		platform_log("halo2 net: %s did not fit a packet", session.table.types[type].name);
}

/* the player's properties this machine asks for (K s_player_properties):
its name, the rest the Xbox's defaults */
static void local_properties(struct network_halo2_player_properties *properties)
{
	memset(properties, 0, sizeof(*properties));
	memcpy(properties->name, session.local_name, sizeof(properties->name));
	properties->team = NONE;
	properties->hopper_index = NONE;
	properties->hopper_level = NONE;
	properties->adjusted_level = NONE;
	properties->hopper_rating = NONE;
}

/* ---------- the roster (K s_membership_update) */

/* the whole roster from the host's records (K
network_session_build_membership_update (@retail 0x60400) with no
previous roster) */
static void build_roster(struct network_halo2_membership_update *update)
{
	int i;

	memset(update, 0, sizeof(*update));
	update->session_id = session.session_id;
	update->update_version = session.update_version;
	update->base_version = NONE;
	for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
	{
		struct network_halo2_member_change *change;

		if (!session.members[i].valid)
			continue;
		change = &update->member_changes[update->member_change_count++];
		change->previous_member_index = NONE;
		change->new_member_index = (int16_t)i;
		memcpy(change->machine_identity, &session.members[i].identity, sizeof(change->machine_identity));
		change->has_property_update = 1;
		change->has_valid_properties = 1;
		change->properties.names_changed = 1;
		memcpy(change->properties.machine_name, session.members[i].machine_name, sizeof(change->properties.machine_name));
		change->properties.map_status_changed = 1;
		change->properties.map_load_status = session.members[i].map_load_status;
		change->properties.map_load_percent = session.members[i].map_load_percent;
	}
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		struct network_halo2_player_change *change;

		if (!session.players[i].valid)
			continue;
		change = &update->player_changes[update->player_change_count++];
		change->player_index = (int16_t)i;
		change->kind = _network_halo2_player_change_add;
		memcpy(change->user_identity, &session.players[i].identity, sizeof(change->user_identity));
		change->member_index = session.players[i].member_index;
		change->local_user_index = session.players[i].local_user_index;
		change->has_property_update = 1;
		change->controller_index = session.players[i].local_user_index;
		change->requested_properties = session.players[i].properties;
		change->assigned_properties = session.players[i].properties;
	}
	update->has_leader = 1;
	update->leader_index = session.local_member_index;
}

static void host_send_roster(void)
{
	static struct network_halo2_membership_update update;
	int i;

	build_roster(&update);
	for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
	{
		if (session.members[i].valid && i != session.local_member_index)
			send_message(&session.members[i].address, _network_halo2_message_membership_update, &update);
	}
}

/* a peer's copy of the host's roster (K
network_session_handle_membership_update, @retail 0x5cb80: the whole roster
or the changes on the version it has) */
static void peer_apply_roster(struct network_halo2_membership_update const *update)
{
	int i;

	if (update->base_version == NONE)
	{
		memset(session.members, 0, sizeof(session.members));
		memset(session.players, 0, sizeof(session.players));
	}
	else if (update->base_version != session.update_version)
		return; /* (a change on a roster this machine doesn't have: the next whole one sets it right) */
	for (i = 0; i < update->member_change_count; i++)
	{
		struct network_halo2_member_change const *change = &update->member_changes[i];

		if (change->previous_member_index != NONE && change->previous_member_index < SESSION_MAXIMUM_MEMBERS)
			memset(&session.members[change->previous_member_index], 0, sizeof(session.members[0]));
		if (change->new_member_index != NONE && change->new_member_index < SESSION_MAXIMUM_MEMBERS)
		{
			struct session_member *member = &session.members[change->new_member_index];

			member->valid = 1;
			memcpy(&member->identity, change->machine_identity, sizeof(member->identity));
			if (change->has_property_update && change->properties.names_changed)
				memcpy(member->machine_name, change->properties.machine_name, sizeof(member->machine_name));
			if (change->has_property_update && change->properties.map_status_changed)
			{
				member->map_load_status = change->properties.map_load_status;
				member->map_load_percent = change->properties.map_load_percent;
			}
			if (!memcmp(&member->identity, &session.local_identity, sizeof(member->identity)))
				session.local_member_index = change->new_member_index;
		}
	}
	for (i = 0; i < update->player_change_count; i++)
	{
		struct network_halo2_player_change const *change = &update->player_changes[i];
		struct session_player *player;

		if (change->player_index < 0 || change->player_index >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION)
			continue;
		player = &session.players[change->player_index];
		if (change->kind == _network_halo2_player_change_remove)
			memset(player, 0, sizeof(*player));
		else
		{
			if (change->kind == _network_halo2_player_change_add)
			{
				player->valid = 1;
				memcpy(&player->identity, change->user_identity, sizeof(player->identity));
				player->member_index = change->member_index;
				player->local_user_index = change->local_user_index;
			}
			if (change->has_property_update)
				player->properties = change->assigned_properties;
		}
	}
	session.session_id = update->session_id;
	session.update_version = update->update_version;
}

/* ---------- the host */

static int host_member_at(struct network_halo2_address const *address)
{
	int i;

	for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
	{
		if (session.members[i].valid && i != session.local_member_index &&
			network_transport_halo2_address_is_equal(&session.members[i].address, address, 0))
			return i;
	}
	return NONE;
}

static int session_id_is(struct network_halo2_session_id const *id)
{
	return id->low == session.session_id.low && id->high == session.session_id.high;
}

static void host_remove_member(int member_index)
{
	int i;

	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		if (session.players[i].valid && session.players[i].member_index == member_index)
			memset(&session.players[i], 0, sizeof(session.players[i]));
	memset(&session.members[member_index], 0, sizeof(session.members[member_index]));
	session.member_in_game[member_index] = 0;
	session.update_version++;
}

/* K network_session_handle_join_request (@retail 0x63080): the machine and
its players added, the whole roster to everyone (ours: the host admits the
machine itself, with no listener and no reservations) */
static void host_handle_join_request(struct network_halo2_address const *address, struct network_halo2_joining_request const *message)
{
	struct network_halo2_join_refusal refusal;
	int member_index = host_member_at(address), i, free_players = 0;

	memset(&refusal, 0, sizeof(refusal));
	refusal.session_id = message->session_id;
	if (message->version != SESSION_QUERY_VERSION ||
		((message->session_id.low || message->session_id.high) && !session_id_is(&message->session_id)))
	{
		refusal.reason = _network_halo2_join_refusal_closed;
		send_message(address, _network_halo2_message_join_refuse, &refusal);
		return;
	}
	if (member_index != NONE)
	{
		host_send_roster(); /* (the roster lost on the way: again) */
		return;
	}
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		free_players += !session.players[i].valid;
	for (i = 0; i < SESSION_MAXIMUM_MEMBERS && member_index == NONE; i++)
		if (!session.members[i].valid)
			member_index = i;
	if (member_index == NONE || message->request.player_count > free_players || message->request.player_count > NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE)
	{
		refusal.reason = _network_halo2_join_refusal_full;
		send_message(address, _network_halo2_message_join_refuse, &refusal);
		return;
	}
	session.members[member_index].valid = 1;
	session.members[member_index].identity = message->request.member_identity;
	session.members[member_index].address = *address;
	for (i = 0; i < message->request.player_count; i++)
	{
		int slot;

		for (slot = 0; slot < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION && session.players[slot].valid; slot++)
			;
		session.players[slot].valid = 1;
		session.players[slot].identity = message->request.player_identities[i];
		session.players[slot].member_index = (int16_t)member_index;
		session.players[slot].local_user_index = (int16_t)i;
		/* (the name comes with the machine's player-add; until then the Xbox shows the player's slot) */
		word_string_from(session.players[slot].properties.name, NETWORK_HALO2_PLAYER_NAME_LENGTH, "(joining)");
		session.players[slot].properties.team = NONE;
		session.players[slot].properties.hopper_index = NONE;
		session.players[slot].properties.hopper_level = NONE;
		session.players[slot].properties.adjusted_level = NONE;
		session.players[slot].properties.hopper_rating = NONE;
	}
	session.update_version++;
	session.joins++;
	platform_log("halo2 net: %s joins as machine %d with %ld player%s", address_text(address), member_index,
		(long)message->request.player_count, message->request.player_count == 1 ? "" : "s");
	host_send_roster();
	log_membership("join");
}

static void host_dispatch(struct network_halo2_address const *address, int32_t type, void const *message)
{
	int member_index = host_member_at(address);

	switch (type)
	{
	case _network_halo2_message_connect_request:
	{
		/* K link connection: the channel's handshake answered */
		struct network_halo2_connection_request const *request = message;
		struct network_halo2_connection_established established;

		established.receiver_sequence = (int32_t)request->sequence;
		established.sender_sequence = (int32_t)++session.connect_sequence;
		send_message(address, _network_halo2_message_connect_establish, &established);
		break;
	}
	case _network_halo2_message_join_request:
		host_handle_join_request(address, message);
		break;
	case _network_halo2_message_peer_properties:
	{
		struct network_halo2_peer_properties const *properties = message;
		char name[NETWORK_HALO2_MACHINE_NAME_LENGTH + 1];

		if (member_index == NONE || !session_id_is(&properties->session_id))
			break;
		memcpy(session.members[member_index].machine_name, properties->machine_name, sizeof(session.members[0].machine_name));
		session.members[member_index].map_load_status = properties->map_load_status;
		session.members[member_index].map_load_percent = properties->map_load_percent;
		word_string_to(name, (int32_t)sizeof(name), properties->machine_name, NETWORK_HALO2_MACHINE_NAME_LENGTH);
		platform_log("halo2 net: machine %d is \"%s\", map %ld at %ld%%", member_index, name, (long)properties->map_load_status,
			(long)properties->map_load_percent);
		break;
	}
	case _network_halo2_message_player_add:
	{
		/* K network_session_handle_player_add (@retail 0x5efd0): a machine's player's properties */
		struct network_halo2_player_add const *add = message;
		int i;

		if (member_index == NONE || !session_id_is(&add->session_id))
			break;
		for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		{
			if (session.players[i].valid && session.players[i].member_index == member_index &&
				session.players[i].local_user_index == add->slot)
			{
				session.players[i].properties = add->properties;
				session.update_version++;
				host_send_roster();
				log_membership("player properties");
			}
		}
		break;
	}
	case _network_halo2_message_leave_session:
	{
		struct network_halo2_session_id const *id = message;

		/* (an answer for a machine gone already: it asks again when ours was lost) */
		if (!session_id_is(id))
			break;
		send_message(address, _network_halo2_message_leave_acknowledge, &session.session_id);
		if (member_index == NONE)
			break;
		platform_log("halo2 net: machine %d (%s) leaves", member_index, address_text(address));
		host_remove_member(member_index);
		session.leaves++;
		host_send_roster();
		log_membership("leave");
		break;
	}
	case _network_halo2_message_synchronous_actions:
	{
		/* K the host's simulation: a client's actions and the last tick it applied (the actions come into the
		tick with the players' input; here the acknowledgment alone) */
		struct simulation_halo2_synchronous_actions const *actions = message;

		if (member_index != NONE && session.member_in_game[member_index] && actions->acknowledged_update > session.member_acknowledged[member_index])
			session.member_acknowledged[member_index] = actions->acknowledged_update;
		break;
	}
	case _network_halo2_message_ping:
	{
		struct network_halo2_echo_request const *ping = message;
		struct network_halo2_echo_reply pong;

		memset(&pong, 0, sizeof(pong));
		pong.identifier = ping->identifier;
		pong.timestamp = ping->timestamp;
		pong.state = NETWORK_HALO2_PONG_STATE;
		send_message(address, _network_halo2_message_pong, &pong);
		break;
	}
	default:
		break;
	}
}

/* ---------- the peer */

static void peer_send_join_request(void)
{
	static struct network_halo2_joining_request request;

	memset(&request, 0, sizeof(request));
	request.version = SESSION_QUERY_VERSION;
	request.session_id = session.session_id;
	request.request.player_count = 1;
	request.request.player_identities[0] = session.local_player;
	request.request.hopper_levels[0] = NONE;
	request.request.hopper_ratings[0] = NONE;
	request.request.member_identity = session.local_identity;
	request.request.nonce[0] = (int32_t)session.local_player.words[0];
	request.request.nonce[1] = (int32_t)session.connect_sequence;
	send_message(&session.host_address, _network_halo2_message_join_request, &request);
}

static void peer_send_properties(void)
{
	struct network_halo2_peer_properties properties;
	struct network_halo2_player_add add;

	memset(&properties, 0, sizeof(properties));
	properties.session_id = session.session_id;
	{
		char name[NETWORK_HALO2_MACHINE_NAME_LENGTH];

		snprintf(name, sizeof(name), "lab %d", network_transport_halo2_lab_index());
		word_string_from(properties.machine_name, NETWORK_HALO2_MACHINE_NAME_LENGTH, name);
	}
	properties.map_load_status = 3; /* (K _map_load_status_ready: the map was loaded before the session) */
	properties.map_load_percent = 100;
	properties.minimum_latency = NONE;
	properties.average_latency = NONE;
	properties.maximum_latency = NONE;
	send_message(&session.host_address, _network_halo2_message_peer_properties, &properties);
	memset(&add, 0, sizeof(add));
	add.session_id = session.session_id;
	add.slot = 0;
	memcpy(add.identity, &session.local_player, sizeof(add.identity));
	local_properties(&add.properties);
	send_message(&session.host_address, _network_halo2_message_player_add, &add);
}

static void peer_dispatch(struct network_halo2_address const *address, int32_t type, void const *message)
{
	if (!network_transport_halo2_address_is_equal(address, &session.host_address, 0))
		return;
	switch (type)
	{
	case _network_halo2_message_connect_establish:
	{
		struct network_halo2_connection_established const *established = message;

		if (session.state == _session_state_connecting && (uint32_t)established->receiver_sequence == session.connect_sequence)
		{
			platform_log("halo2 net: channel to %s open", address_text(address));
			session.state = _session_state_joining;
			session.next_send = 0;
		}
		break;
	}
	case _network_halo2_message_join_refuse:
	{
		struct network_halo2_join_refusal const *refusal = message;

		if (session.state == _session_state_joining)
		{
			platform_log("halo2 net: the host refused the join (reason %ld)", (long)refusal->reason);
			session.state = _session_state_refused;
		}
		break;
	}
	case _network_halo2_message_membership_update:
	{
		int was_joining = session.state == _session_state_joining;

		if (session.state != _session_state_joining && session.state != _session_state_joined)
			break;
		peer_apply_roster(message);
		if (was_joining)
		{
			session.state = _session_state_joined;
			platform_log("halo2 net: joined session %08lx%08lx as machine %ld", (unsigned long)(uint32_t)session.session_id.high,
				(unsigned long)(uint32_t)session.session_id.low, (long)session.local_member_index);
			peer_send_properties();
		}
		log_membership(was_joining ? "join" : "update");
		break;
	}
	case _network_halo2_message_leave_acknowledge:
		if (session.state == _session_state_leaving && session_id_is(message))
		{
			platform_log("halo2 net: left the session");
			session.state = _session_state_left;
			memset(session.members, 0, sizeof(session.members));
			memset(session.players, 0, sizeof(session.players));
		}
		break;
	case _network_halo2_message_synchronous_join:
	{
		struct simulation_halo2_synchronous_join const *join = message;

		if (session.state == _session_state_joined && !session.game_started)
		{
			session.game_started = 1;
			session.next_update = join->starting_update_number;
			platform_log("halo2 net: the game starts at tick %ld", (long)join->starting_update_number);
		}
		break;
	}
	case _network_halo2_message_synchronous_update:
	{
		/* K the synchronous client's queue: the ticks in order (a lost one stalls the game until the channels,
		which resend, carry the updates) */
		struct simulation_halo2_block const *block = message;

		if (!session.game_started || block->tick_sequence != session.next_update + session.queue_count ||
			session.queue_count >= SESSION_TICK_QUEUE)
		{
			session.updates_dropped++;
			break;
		}
		tick_queue[(session.queue_first + session.queue_count) % SESSION_TICK_QUEUE] = *block;
		session.queue_count++;
		break;
	}
	case _network_halo2_message_session_disband:
		if (session_id_is(message))
		{
			platform_log("halo2 net: the host disbanded the session");
			session.state = _session_state_left;
		}
		break;
	default:
		break;
	}
}

static void dispatch(void *context, struct network_halo2_address const *address, int32_t type, void const *message)
{
	(void)context;
	if (session.role == _session_role_host)
		host_dispatch(address, type, message);
	else
		peer_dispatch(address, type, message);
}

/* ---------- the interface */

static int parse_address(char const *text, struct network_halo2_address *address)
{
	unsigned a, b, c, d;

	memset(address, 0, sizeof(*address));
	if (sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || a > 255 || b > 255 || c > 255 || d > 255)
		return 0;
	address->address.ipv4_address = (a << 24) | (b << 16) | (c << 8) | d;
	address->port = NETWORK_HALO2_MESSAGE_GATEWAY_PORT;
	address->address_length = NETWORK_HALO2_IPV4_ADDRESS_LENGTH;
	return 1;
}

/* this machine's identity (K s_session_member_identity, an XNADDR): its
address, then its machine bytes at 0xA (ours: 00 50 f2 and the address's
last three bytes) */
static void make_local_identity(uint32_t address, unsigned long seed)
{
	unsigned char *bytes = session.local_identity.bytes;

	memset(&session.local_identity, 0, sizeof(session.local_identity));
	bytes[0] = (unsigned char)(address >> 24);
	bytes[1] = (unsigned char)(address >> 16);
	bytes[2] = (unsigned char)(address >> 8);
	bytes[3] = (unsigned char)address;
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 0] = 0x00;
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 1] = 0x50;
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 2] = 0xF2;
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 3] = (unsigned char)(address >> 16 ^ seed);
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 4] = (unsigned char)(address >> 8 ^ seed >> 8);
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 5] = (unsigned char)address;
	session.local_player.words[0] = (uint32_t)(seed * 2654435761UL) ^ address;
	session.local_player.words[1] = 0x00090000 | (address & 0xFFFF);
	session.local_player.words[2] = 0;
}

int network_halo2_start_from_environment(void)
{
	char const *mode = getenv("HALO_H2_NET");
	char const *name = getenv("HALO_H2_NET_NAME");
	/* (the clock since the start and the time of day: two runs' ids and identities differ) */
	unsigned long now = system_milliseconds() ^ ((unsigned long)time(NULL) * 2246822519UL);
	char default_name[NETWORK_HALO2_PLAYER_NAME_LENGTH];

	memset(&session, 0, sizeof(session));
	if (!mode || !*mode)
		return 0;
	if (!strcmp(mode, "host"))
		session.role = _session_role_host;
	else if (!strncmp(mode, "join:", 5) && parse_address(mode + 5, &session.host_address))
		session.role = _session_role_peer;
	else
	{
		platform_log("halo2 net: HALO_H2_NET=%s: host, or join:<address>", mode);
		return 0;
	}
	if (!network_transport_halo2_start())
		return 0;
	network_messages_halo2_register(&session.table);
	network_link_halo2_initialize(&session.link);
	if (!session.link.open)
	{
		platform_log("halo2 net: FAILED: the link's endpoints did not open");
		network_transport_halo2_stop();
		session.role = _session_role_none;
		return 0;
	}
	network_message_gateway_halo2_initialize(&session.gateway, &session.link, &session.table, dispatch, NULL);
	make_local_identity(network_transport_halo2_local_address(), now);
	snprintf(default_name, sizeof(default_name), "Lab %d", network_transport_halo2_lab_index());
	word_string_from(session.local_name, NETWORK_HALO2_PLAYER_NAME_LENGTH, name && *name ? name : default_name);
	session.local_member_index = 0;
	if (session.role == _session_role_host)
	{
		/* (ours) this machine the session's first member, its player the first */
		session.session_id.low = (int32_t)(now * 2654435761UL ^ network_transport_halo2_local_address());
		session.session_id.high = (int32_t)0x48320000 | (network_transport_halo2_local_address() & 0xFFFF);
		session.members[0].valid = 1;
		session.members[0].identity = session.local_identity;
		word_string_from(session.members[0].machine_name, NETWORK_HALO2_MACHINE_NAME_LENGTH, "host");
		session.members[0].map_load_status = 3;
		session.members[0].map_load_percent = 100;
		session.players[0].valid = 1;
		session.players[0].identity = session.local_player;
		session.players[0].member_index = 0;
		local_properties(&session.players[0].properties);
		session.update_version = 1;
		session.state = _session_state_hosting;
		platform_log("halo2 net: hosting session %08lx%08lx", (unsigned long)(uint32_t)session.session_id.high,
			(unsigned long)(uint32_t)session.session_id.low);
		log_membership("host");
	}
	else
	{
		session.connect_sequence = (uint32_t)(now * 40503UL) | 1;
		session.state = _session_state_connecting;
		platform_log("halo2 net: joining %s", address_text(&session.host_address));
	}
	return 1;
}

int network_halo2_active(void)
{
	return session.role != _session_role_none;
}

/* K network_update_services (network_frame.cpp), the parts here: the link
read, the session's sends, the gateway's packets out */
void network_halo2_update(void)
{
	unsigned long now;

	if (session.role == _session_role_none)
		return;
	network_link_halo2_receive(&session.link);
	now = system_milliseconds();
	if (session.role == _session_role_peer && (long)(now - session.next_send) >= 0)
	{
		session.next_send = now + SESSION_RESEND_MILLISECONDS;
		if (session.state == _session_state_connecting)
		{
			struct network_halo2_connection_request request;

			request.sequence = session.connect_sequence;
			request.flags = 0;
			send_message(&session.host_address, _network_halo2_message_connect_request, &request);
		}
		else if (session.state == _session_state_joining)
			peer_send_join_request();
		else if (session.state == _session_state_leaving)
			send_message(&session.host_address, _network_halo2_message_leave_session, &session.session_id);
	}
	network_message_gateway_halo2_send_pending(&session.gateway);
}

/* a peer leaves (K c_network_game_session::leave), waiting for the host's
answer a while; a host disbands; then the link closes */
void network_halo2_stop(void)
{
	if (session.role == _session_role_none)
		return;
	if (session.role == _session_role_peer && session.state == _session_state_joined)
	{
		unsigned long start = system_milliseconds();

		session.state = _session_state_leaving;
		session.next_send = 0;
		while (session.state == _session_state_leaving && system_milliseconds() - start < SESSION_LEAVE_MILLISECONDS)
		{
			network_halo2_update();
			Sleep(10);
		}
		if (session.state == _session_state_leaving)
			platform_log("halo2 net: the host did not answer the leave");
	}
	else if (session.role == _session_role_host)
	{
		int i;

		for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
			if (session.members[i].valid && i != session.local_member_index)
				send_message(&session.members[i].address, _network_halo2_message_session_disband, &session.session_id);
		network_message_gateway_halo2_send_pending(&session.gateway);
	}
	if (session.updates_sent || session.updates_applied)
	{
		int i;
		long acknowledged = NONE;

		for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
			if (session.member_acknowledged[i] > acknowledged)
				acknowledged = session.member_acknowledged[i];
		platform_log("halo2 net: ticks: %ld sent, %ld applied, %ld dropped, the peers' last acknowledged %ld", (long)session.updates_sent,
			(long)session.updates_applied, (long)session.updates_dropped, session.role == _session_role_host ? acknowledged : (long)NONE);
	}
	platform_log("halo2 net: %s, %d member%s, %d player%s; %ld joined, %ld left; packets %ld sent, %ld read, %ld refused",
		session_state_names[session.state], member_count(), member_count() == 1 ? "" : "s", player_count(),
		player_count() == 1 ? "" : "s", (long)session.joins, (long)session.leaves, (long)session.gateway.packets_sent,
		(long)session.gateway.packets_received, (long)session.gateway.packets_refused);
	network_link_halo2_close(&session.link);
	network_transport_halo2_stop();
	session.role = _session_role_none;
}

int network_halo2_session_members(void)
{
	return member_count();
}

int network_halo2_session_players(void)
{
	return player_count();
}

/* ---------- the synchronous game (K simulation_world_and_updates.cpp, the
synchronous parts): the host sends each tick it runs; a client runs a tick
only when the host's has come, so both run the same ticks. What is ours for
now: the game starts when HALO_H2_NET_PLAYERS machines are in the session,
at tick 0 on the freshly loaded map, so the host sends no saved game
(synchronous-gamestate) */

enum
{
	SESSION_START_MILLISECONDS = 60000,
	SESSION_TICK_WAIT_MILLISECONDS = 10000,
};

/* the machines not yet in the game told which tick comes next (a machine
that comes late is out of step: the saved game that would bring it to that
tick is not sent yet) */
static void host_start_members(int32_t tick)
{
	struct simulation_halo2_synchronous_join join;
	int i;

	join.starting_update_number = tick;
	for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
	{
		if (session.members[i].valid && i != session.local_member_index && !session.member_in_game[i])
		{
			session.member_in_game[i] = 1;
			session.member_acknowledged[i] = NONE;
			send_message(&session.members[i].address, _network_halo2_message_synchronous_join, &join);
		}
	}
}

int network_halo2_begin_tick(int32_t tick, int32_t game_time, uint32_t random_seed, struct simulation_halo2_block *applied)
{
	unsigned long start = system_milliseconds();

	if (session.role == _session_role_host)
	{
		static struct simulation_halo2_block block;
		int i;

		if (!session.game_started)
		{
			char const *players = getenv("HALO_H2_NET_PLAYERS");

			session.players_to_start = players && *players ? atoi(players) : 1;
			while (member_count() < session.players_to_start && system_milliseconds() - start < SESSION_START_MILLISECONDS)
			{
				network_halo2_update();
				Sleep(5);
			}
			if (member_count() < session.players_to_start)
			{
				platform_log("halo2 net: FAILED: %d of %ld machines came", member_count(), (long)session.players_to_start);
				return 0;
			}
			session.game_started = 1;
			platform_log("halo2 net: the game starts at tick %ld with %d machines", (long)tick, member_count());
		}
		host_start_members(tick);
		/* K the host's tick: its sequence, the game time at its start, the seed (no input yet: no actions) */
		memset(&block, 0, sizeof(block));
		block.tick_sequence = tick;
		block.game_time = game_time;
		block.random_seed = random_seed;
		for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
			if (session.members[i].valid && session.member_in_game[i])
				send_message(&session.members[i].address, _network_halo2_message_synchronous_update, &block);
		session.updates_sent++;
		network_message_gateway_halo2_send_pending(&session.gateway);
		if (applied)
			*applied = block;
		return 1;
	}
	if (session.role != _session_role_peer)
		return 1;
	/* the peer: the host's tick, in order */
	while (session.queue_count == 0 && (session.state == _session_state_connecting || session.state == _session_state_joining ||
			session.state == _session_state_joined) &&
		system_milliseconds() - start < (session.game_started ? SESSION_TICK_WAIT_MILLISECONDS : SESSION_START_MILLISECONDS))
	{
		network_halo2_update();
		if (session.queue_count == 0)
			Sleep(1);
	}
	if (session.queue_count == 0)
	{
		platform_log("halo2 net: no tick from the host after tick %ld (%s)", (long)session.next_update - 1,
			session_state_names[session.state]);
		return 0;
	}
	{
		struct simulation_halo2_block const *block = &tick_queue[session.queue_first];
		struct simulation_halo2_synchronous_actions actions;

		/* K: a synchronous client checks the tick's number, game time and seed before it applies it */
		if (block->tick_sequence != tick || block->game_time != game_time || block->random_seed != random_seed)
			platform_log("halo2 net: OUT OF SYNC at tick %ld: the host's tick %ld, game time %ld, seed %08lx; ours %ld, %08lx",
				(long)tick, (long)block->tick_sequence, (long)block->game_time, (unsigned long)block->random_seed, (long)game_time,
				(unsigned long)random_seed);
		if (applied)
			*applied = *block;
		session.queue_first = (session.queue_first + 1) % SESSION_TICK_QUEUE;
		session.queue_count--;
		session.next_update++;
		session.updates_applied++;
		/* K message_synchronous_actions: this machine's actions (none yet) and the tick it applied */
		memset(&actions, 0, sizeof(actions));
		actions.action_sequence = session.action_sequence++;
		actions.acknowledged_update = tick;
		send_message(&session.host_address, _network_halo2_message_synchronous_actions, &actions);
		network_message_gateway_halo2_send_pending(&session.gateway);
	}
	return 1;
}

int network_halo2_synchronous_client(void)
{
	return session.role == _session_role_peer;
}

#endif
