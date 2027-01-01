/*
SESSION_MESSAGE_DISPATCH_HALO2.C

Halo 2's session messages to their handlers (K c_session_message_dispatcher):
the ones from an address, the ones on a connection, each to the session
it names.

What is ours for now: one session, so the lookup by session id is a
compare; a join request with no session id asks for the session this
machine hosts, and a machine joining with no session id takes the host's
from the first roster on the host's connection (until the System Link
search gives the joining machine the id, S13d step 2).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/network/session_message_dispatch.cpp, session_disband_message.cpp,
session_boot_message.cpp.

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

enum { DISPATCH_QUERY_VERSION = 2 }; /* K k_session_query_version */

static int session_id_is_zero(struct network_halo2_session_id const *id)
{
	return !id->low && !id->high;
}

/* K network_session_manager_find_session (@retail 0x93840) */
static struct network_halo2_game_session *find_session(struct network_halo2_game_session *session, struct network_halo2_session_id const *id)
{
	if (session->state == _network_halo2_session_state_none)
		return NULL;
	return !memcmp(id, &session->session_id, sizeof(*id)) ? session : NULL;
}

int network_halo2_session_dispatch_from_address(struct network_halo2_game_session *session, struct network_halo2_address const *address,
	int32_t type, void const *message)
{
	struct network_halo2_game_session *found;

	switch (type)
	{
	case _network_halo2_message_connect_request:
		network_halo2_observer_answer_connect_request(session->observer, address, message);
		return 1;
	case _network_halo2_message_join_request:
	{
		/* K c_session_message_dispatcher::receive_session_join_request (@retail 0x94100) */
		struct network_halo2_joining_request const *request = message;

		if (request->version != DISPATCH_QUERY_VERSION)
			return 1;
		found = session_id_is_zero(&request->session_id) && network_halo2_session_is_host(session) ? session :
			find_session(session, &request->session_id);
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
	case _network_halo2_message_election_refuse:
	case _network_halo2_message_host_reestablish:
		/* (the change of host: S13d step 3) */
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
	/* (ours: a machine joining with no id takes the host's from the host's first message) */
	if (session->state == _network_halo2_session_state_joining && session_id_is_zero(&session->session_id) &&
		type == _network_halo2_message_membership_update && network_halo2_session_connection_is_host(session, connection_index))
	{
		session->session_id = *(struct network_halo2_session_id const *)message;
		network_halo2_observer_set_owner_key(session->observer, session->owner_index, session->key_index, &session->session_id,
			session->uses_local_addresses);
	}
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
	case _network_halo2_message_peer_handoff:
	case _network_halo2_message_host_transition:
	case _network_halo2_message_host_reestablish:
	case _network_halo2_message_peer_reestablish:
	case _network_halo2_message_election:
	case _network_halo2_message_election_refuse:
	case _network_halo2_message_delegate_leader:
	case _network_halo2_message_boot_machine:
	case _network_halo2_message_parameters_request:
	case _network_halo2_message_countdown_timer:
		/* (the change of host and the leader's requests: not yet) */
		return 1;
	default:
		return 0;
	}
}

#endif
