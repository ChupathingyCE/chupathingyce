/*
SESSION_MESSAGE_DISPATCH_HALO2.C

Halo 2's session messages to their handlers (K c_session_message_dispatcher):
the ones from an address, the ones on a connection, each to the session
it names.

Here too the System Link search (K session_search_lists.cpp): a searching
machine broadcasts its query, each host answers with its session's
description, and the replies are kept as the found sessions.

What is ours for now: one session, so the lookup by session id is a
compare; the found sessions are a list here, not the session browser's.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/network/session_message_dispatch.cpp, session_disband_message.cpp,
session_boot_message.cpp, session_search_lists.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "network_session_game_halo2.h"

#include <string.h>

#ifndef NONE
#define NONE -1
#endif

enum
{
	SEARCH_QUERY_INTERVAL = 1500, /* K k_system_link_query_interval */
	SEARCH_REPLY_TIMEOUT = 2000, /* K k_system_link_reply_timeout */
};

/* K g_network_link_globals.system_link and its results */
static struct
{
	int active;
	struct network_halo2_session_id search_id;
	int32_t last_query_time;
	struct network_halo2_search_result results[NETWORK_HALO2_SEARCH_RESULT_COUNT];
} search;

void network_halo2_system_link_search_start(struct network_halo2_session_id const *search_id)
{
	memset(&search, 0, sizeof(search));
	search.active = 1;
	search.search_id = *search_id;
	search.last_query_time = network_halo2_clock_now() - SEARCH_QUERY_INTERVAL - 1;
}

void network_halo2_system_link_search_stop(void)
{
	memset(&search, 0, sizeof(search));
}

struct network_halo2_search_result const *network_halo2_system_link_search_results(void)
{
	return search.active ? search.results : NULL;
}

/* K system_link_search_update (@retail 0xb2ea0): the query again every
1.5 seconds to every machine's gateway, and the hosts silent for two
seconds dropped */
void network_halo2_system_link_search_update(struct network_halo2_message_gateway *gateway)
{
	int32_t i;

	if (!search.active)
		return;
	if (network_halo2_clock_now() - search.last_query_time > SEARCH_QUERY_INTERVAL)
	{
		struct network_halo2_session_query query;
		struct network_halo2_address address;

		memset(&query, 0, sizeof(query));
		query.version = NETWORK_HALO2_SESSION_QUERY_VERSION;
		query.session_id = search.search_id;
		memset(&address, 0, sizeof(address));
		address.address_length = NETWORK_HALO2_IPV4_ADDRESS_LENGTH;
		address.address.ipv4_address = 0xFFFFFFFFU; /* every machine */
		address.port = NETWORK_HALO2_MESSAGE_GATEWAY_PORT;
		network_message_gateway_halo2_queue(gateway, &address, _network_halo2_message_broadcast_search, &query);
		search.last_query_time = network_halo2_clock_now();
	}
	for (i = 0; i < NETWORK_HALO2_SEARCH_RESULT_COUNT; i++)
	{
		if (search.results[i].used && network_halo2_clock_now() - search.results[i].time_found > SEARCH_REPLY_TIMEOUT)
			memset(&search.results[i], 0, sizeof(search.results[i]));
	}
}

/* K system_link_search_store_reply (@retail 0xb2fc0): the reply in the
host's slot, else a free one, else in place of a public game further on */
static void search_store_reply(struct network_halo2_search_reply const *message)
{
	int32_t free_index = NONE, match = NONE, replacement = NONE, index, i;

	for (i = 0; i < NETWORK_HALO2_SEARCH_RESULT_COUNT; i++)
	{
		struct network_halo2_search_result const *entry = &search.results[i];

		if (!entry->used)
		{
			if (free_index == NONE)
				free_index = i;
		}
		else if (!memcmp(entry->description.host_address, message->description.host_address, sizeof(entry->description.host_address)))
		{
			match = i;
			break;
		}
		else if (message->description.state != 0 && message->description.privacy == 0 &&
			message->description.state < entry->description.state)
			replacement = i;
	}
	index = match != NONE ? match : free_index != NONE ? free_index : replacement;
	if (index == NONE)
		return;
	if (index != match)
		memset(&search.results[index], 0, sizeof(search.results[index]));
	search.results[index].description = message->description;
	search.results[index].used = 1;
	search.results[index].time_found = network_halo2_clock_now();
}

/* K network_message_answer_search (@retail 0x93fa0): a host's answer to a
search that isn't its own, its session's description to every machine */
static void answer_search(struct network_halo2_game_session *session, struct network_halo2_session_query const *query)
{
	static struct network_halo2_search_reply reply;
	struct network_halo2_address broadcast;

	if (query->version != NETWORK_HALO2_SESSION_QUERY_VERSION)
		return;
	if (search.active && !memcmp(&query->session_id, &search.search_id, sizeof(search.search_id)))
		return;
	if (!network_halo2_session_is_host(session))
		return;
	memset(&reply, 0, sizeof(reply));
	if (!network_halo2_session_build_browser_summary(session, &reply.description))
		return;
	reply.search_id = query->session_id;
	reply.version = NETWORK_HALO2_SESSION_QUERY_VERSION;
	memset(&broadcast, 0, sizeof(broadcast));
	broadcast.address_length = NETWORK_HALO2_IPV4_ADDRESS_LENGTH;
	broadcast.address.ipv4_address = 0xFFFFFFFFU; /* every machine */
	broadcast.port = NETWORK_HALO2_MESSAGE_GATEWAY_PORT;
	network_message_gateway_halo2_queue(session->out_of_band_sender, &broadcast, _network_halo2_message_broadcast_reply, &reply);
}

/* K network_session_manager_find_session (@retail 0x93840) */
static struct network_halo2_game_session *find_session(struct network_halo2_game_session *session, struct network_halo2_session_id const *id)
{
	if (session->state == _network_halo2_session_state_none)
		return NULL;
	return !memcmp(id, &session->session_id, sizeof(*id)) ? session : NULL;
}

/* K c_session_message_dispatcher::handle_election (@retail 0x94520): a
proposal to the session it names; a refusal goes back out of band unless
the session says none is due */
static void handle_election(struct network_halo2_game_session *session, struct network_halo2_address const *address,
	struct network_halo2_election const *message)
{
	struct network_halo2_game_session *found = find_session(session, &message->session_id);
	struct network_halo2_election_refuse reply;
	struct network_halo2_member_identity identity;
	int32_t reason = 0;
	int has_identity = 0;

	memset(&identity, 0, sizeof(identity));
	if (found)
	{
		if (network_halo2_session_handle_election(found, address, message, &reason, &has_identity, &identity))
			return;
	}
	else
		reason = 1; /* K _election_refusal_no_session */
	memset(&reply, 0, sizeof(reply));
	reply.session_id = message->session_id;
	reply.reason = reason;
	reply.has_identity = (unsigned char)(has_identity != 0);
	if (has_identity)
		reply.identity = identity;
	network_message_gateway_halo2_queue(session->out_of_band_sender, address, _network_halo2_message_election_refuse, &reply);
}

int network_halo2_session_dispatch_from_address(struct network_halo2_game_session *session, struct network_halo2_address const *address,
	int32_t type, void const *message)
{
	struct network_halo2_game_session *found;

	switch (type)
	{
	case _network_halo2_message_broadcast_search:
		answer_search(session, message);
		return 1;
	case _network_halo2_message_broadcast_reply:
	{
		/* K network_message_handle_search_reply (@retail 0x940b0) */
		struct network_halo2_search_reply const *reply = message;

		if (reply->version == NETWORK_HALO2_SESSION_QUERY_VERSION && search.active &&
			!memcmp(&reply->search_id, &search.search_id, sizeof(search.search_id)))
			search_store_reply(reply);
		return 1;
	}
	case _network_halo2_message_connect_request:
		network_halo2_observer_answer_connect_request(session->observer, address, message);
		return 1;
	case _network_halo2_message_join_request:
	{
		/* K c_session_message_dispatcher::receive_session_join_request (@retail 0x94100) */
		struct network_halo2_joining_request const *request = message;

		if (request->version != NETWORK_HALO2_SESSION_QUERY_VERSION)
			return 1;
		found = find_session(session, &request->session_id);
		if (found && network_halo2_session_is_host(found))
			network_halo2_session_handle_join_request(found, request, address);
		return 1;
	}
	case _network_halo2_message_join_abort:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_join_abort(found, address, message);
		return 1;
	case _network_halo2_message_join_refuse:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_join_refuse(found, address);
		return 1;
	case _network_halo2_message_leave_acknowledge:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_leave_acknowledge(found, address);
		return 1;
	case _network_halo2_message_session_disband:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_session_disband(found, address);
		return 1;
	case _network_halo2_message_session_boot:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_session_boot(found, address);
		return 1;
	case _network_halo2_message_time_synchronize:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_time_synchronize(found, message, address);
		return 1;
	case _network_halo2_message_leave_session:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_leave(found, address);
		return 1;
	case _network_halo2_message_election:
		handle_election(session, address, message);
		return 1;
	case _network_halo2_message_election_refuse:
		/* K c_session_message_dispatcher::handle_election_refuse (@retail 0x945d0) */
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_election_refuse(found, address);
		return 1;
	case _network_halo2_message_host_reestablish:
		/* K c_session_message_dispatcher::handle_host_reestablish (@retail 0x94420) */
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_host_reestablish(found, address);
		return 1;
	default:
		return 0;
	}
}

int network_halo2_session_dispatch_connection(struct network_halo2_game_session *session, int32_t connection_index, int32_t type,
	void const *message)
{
	struct network_halo2_link_connection const *connection = network_halo2_link_connection_get(connection_index);
	struct network_halo2_game_session *found;

	if (connection->state != _network_halo2_link_connection_state_established)
		return 0;
	switch (type)
	{
	case _network_halo2_message_leave_session:
		if ((found = find_session(session, message)) != NULL && network_halo2_session_is_host(found))
			network_halo2_session_handle_leave(found, &connection->address);
		return 1;
	case _network_halo2_message_session_disband:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_session_disband(found, &connection->address);
		return 1;
	case _network_halo2_message_session_boot:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_session_boot(found, &connection->address);
		return 1;
	case _network_halo2_message_host_decline:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_host_decline(found, connection_index);
		return 1;
	case _network_halo2_message_peer_establish:
		/* K c_session_message_dispatcher::handle_peer_establish (@retail 0x944a0) */
		found = find_session(session, message);
		if (!found || !network_halo2_session_handle_peer_establish(found, connection_index))
		{
			struct network_halo2_host_decline reply;
			struct network_halo2_link_connection *reply_connection = network_halo2_link_connection_get(connection_index);

			memset(&reply, 0, sizeof(reply));
			reply.session_id = *(struct network_halo2_session_id const *)message;
			network_halo2_link_connection_queue_message(reply_connection, _network_halo2_message_host_decline,
				session->out_of_band_sender->codec_table->types[_network_halo2_message_host_decline].maximum_size, &reply);
		}
		return 1;
	case _network_halo2_message_membership_update:
		if ((found = find_session(session, message)) != NULL && network_halo2_session_connection_is_host(found, connection_index))
			network_halo2_session_handle_membership_update(found, message);
		return 1;
	case _network_halo2_message_peer_properties:
		if ((found = find_session(session, message)) != NULL && network_halo2_session_is_host(found))
			network_halo2_session_handle_peer_properties(found, connection_index, message);
		return 1;
	case _network_halo2_message_player_add:
		if ((found = find_session(session, message)) != NULL && network_halo2_session_is_host(found))
			network_halo2_session_handle_player_add(found, connection_index, message);
		return 1;
	case _network_halo2_message_player_refuse:
		if ((found = find_session(session, message)) != NULL && network_halo2_session_connection_is_host(found, connection_index))
			network_halo2_session_handle_player_refuse(found, message);
		return 1;
	case _network_halo2_message_player_remove:
		if ((found = find_session(session, message)) != NULL && network_halo2_session_is_host(found))
			network_halo2_session_handle_player_remove(found, connection_index, message);
		return 1;
	case _network_halo2_message_player_properties:
		if ((found = find_session(session, message)) != NULL && network_halo2_session_is_host(found))
			network_halo2_session_handle_player_properties(found, connection_index, message);
		return 1;
	case _network_halo2_message_parameters_update:
		if ((found = find_session(session, message)) != NULL && network_halo2_session_connection_is_host(found, connection_index))
			network_halo2_session_handle_parameters_update(found, message);
		return 1;
	case _network_halo2_message_mode_acknowledge:
		if ((found = find_session(session, message)) != NULL && network_halo2_session_is_live(found) && network_halo2_session_is_host(found))
			network_halo2_session_handle_mode_acknowledge(found, message, connection_index);
		return 1;
	case _network_halo2_message_host_handoff:
		/* K c_session_message_dispatcher::handle_host_handoff (@retail 0x94350) */
		if ((found = find_session(session, message)) != NULL && network_halo2_session_connection_is_host(found, connection_index))
			network_halo2_session_handle_host_handoff(found, message);
		return 1;
	case _network_halo2_message_peer_handoff:
		/* K c_session_message_dispatcher::handle_host_handoff_acknowledge (@retail 0x94380) */
		if ((found = find_session(session, message)) != NULL && network_halo2_session_is_live(found) && network_halo2_session_is_host(found))
			network_halo2_session_handle_host_handoff_acknowledge(found, connection_index, message);
		return 1;
	case _network_halo2_message_host_transition:
		/* K c_session_message_dispatcher::handle_host_transition (@retail 0x943d0) */
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_host_transition(found, connection_index);
		return 1;
	case _network_halo2_message_host_reestablish:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_host_reestablish(found, &connection->address);
		return 1;
	case _network_halo2_message_peer_reestablish:
		/* K c_session_message_dispatcher::handle_peer_ready (@retail 0x94460) */
		if ((found = find_session(session, message)) != NULL && network_halo2_session_is_host(found))
			network_halo2_session_handle_peer_ready(found, connection_index);
		return 1;
	case _network_halo2_message_election:
		handle_election(session, &connection->address, message);
		return 1;
	case _network_halo2_message_election_refuse:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_election_refuse(found, &connection->address);
		return 1;
	case _network_halo2_message_delegate_leader:
	case _network_halo2_message_boot_machine:
	case _network_halo2_message_parameters_request:
		/* (the leader's requests: not yet) */
		return 1;
	case _network_halo2_message_countdown_timer:
		if ((found = find_session(session, message)) != NULL)
			network_halo2_session_handle_countdown_timer(found, message, connection_index);
		return 1;
	default:
		return 0;
	}
}

#endif
