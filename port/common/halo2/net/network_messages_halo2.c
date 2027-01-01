/*
NETWORK_MESSAGES_HALO2.C

Halo 2's network messages (network_messages_halo2.h): the header, the
table and the codecs of the ported families, each as Kirk's code writes
and reads it (the decoders' checks included).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/network/message_type_and_size.cpp, network_messages_connection.cpp,
join_and_election_messages.cpp, network_messages_membership.cpp,
simulation_message_codecs.cpp; K/src/network/network_session_codecs.cpp
(player_properties_*, player_appearance_*); K/src/players/
player_configuration_checks.cpp (player_appearance_is_valid).

The session's settings (the parameters family), the broadcast reply and
game-results are in network_messages_parameters_halo2.c, the synchronous
family in simulation_update_halo2.c.

Ours: the join request's player count is checked against the arrays before
they are read (the PC form of K's PORT_RETURN_IF; the Xbox reads up to 31);
a decoder never reads past the record it was given.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "network_messages_halo2.h"
#include "simulation_update_halo2.h"

#include <string.h>

#ifndef NONE
#define NONE -1
#endif

/* ---------- the Xbox's layouts (K's CHECK_SIZE and CHECK_OFFSET) */

#define NETWORK_HALO2_CHECK_SIZE(type, size) _Static_assert(sizeof(struct type) == (size), #type)
#define NETWORK_HALO2_CHECK_OFFSET(type, field, offset) _Static_assert(offsetof(struct type, field) == (offset), #type "." #field)

NETWORK_HALO2_CHECK_SIZE(network_halo2_session_id, 0x8);
NETWORK_HALO2_CHECK_SIZE(network_halo2_xuid, 0xC);
NETWORK_HALO2_CHECK_SIZE(network_halo2_machine_address, 0x6);
NETWORK_HALO2_CHECK_SIZE(network_halo2_member_identity, 0x24);
NETWORK_HALO2_CHECK_SIZE(network_halo2_echo_request, 0xC);
NETWORK_HALO2_CHECK_SIZE(network_halo2_echo_reply, 0xC);
NETWORK_HALO2_CHECK_SIZE(network_halo2_session_query, 0xC);
NETWORK_HALO2_CHECK_SIZE(network_halo2_connection_request, 0x8);
NETWORK_HALO2_CHECK_SIZE(network_halo2_connection_refusal, 0x8);
NETWORK_HALO2_CHECK_SIZE(network_halo2_connection_established, 0x8);
NETWORK_HALO2_CHECK_SIZE(network_halo2_connect_closed, 0xC);
NETWORK_HALO2_CHECK_SIZE(network_halo2_join_details, 0x2C);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_join_details, search_time, 0xC);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_join_details, common_clan_id, 0x20);
NETWORK_HALO2_CHECK_SIZE(network_halo2_join_request, 0x1AC);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_join_request, hopper_levels, 0xC4);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_join_request, party_session_id, 0x144);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_join_request, reservation_timeout, 0x150);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_join_request, details, 0x154);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_join_request, nonce, 0x180);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_join_request, member_identity, 0x188);
NETWORK_HALO2_CHECK_SIZE(network_halo2_joining_request, 0x1B8);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_joining_request, request, 0xC);
NETWORK_HALO2_CHECK_SIZE(network_halo2_join_abort, 0x10);
NETWORK_HALO2_CHECK_SIZE(network_halo2_join_refusal, 0xC);
NETWORK_HALO2_CHECK_SIZE(network_halo2_handoff, 0x2E);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_handoff, member_index, 0x2C);
NETWORK_HALO2_CHECK_SIZE(network_halo2_host_decline, 0x30);
NETWORK_HALO2_CHECK_SIZE(network_halo2_peer_map, 0xC0);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_peer_map, membership_version, 0x48);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_peer_map, reachable_mask, 0xB8);
NETWORK_HALO2_CHECK_SIZE(network_halo2_election, 0xC8);
NETWORK_HALO2_CHECK_SIZE(network_halo2_election_refuse, 0x34);
NETWORK_HALO2_CHECK_SIZE(network_halo2_time_synchronize, 0x1C);
NETWORK_HALO2_CHECK_SIZE(network_halo2_player_appearance, 0x10);
NETWORK_HALO2_CHECK_SIZE(network_halo2_player_properties, 0x90);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_player_properties, clan_id, 0x70);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_player_properties, team, 0x7C);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_player_properties, hopper_rating, 0x8C);
NETWORK_HALO2_CHECK_SIZE(network_halo2_member_properties, 0xC8);
NETWORK_HALO2_CHECK_SIZE(network_halo2_member_properties_update, 0xD8);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_member_properties_update, member_latency, 0x7C);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_member_properties_update, hopper_map_status, 0x90);
NETWORK_HALO2_CHECK_SIZE(network_halo2_member_change, 0x104);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_member_change, has_property_update, 0x28);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_member_change, properties, 0x2C);
NETWORK_HALO2_CHECK_SIZE(network_halo2_player_change, 0x140);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_player_change, member_index, 0x10);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_player_change, controller_index, 0x18);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_player_change, requested_properties, 0x1C);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_player_change, assigned_properties, 0xAC);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_player_change, voice_flags, 0x13C);
NETWORK_HALO2_CHECK_SIZE(network_halo2_membership_update, 0x489C);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_membership_update, member_changes, 0x14);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_membership_update, player_changes, 0x2094);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_membership_update, has_leader, 0x4894);
NETWORK_HALO2_CHECK_OFFSET(network_halo2_membership_update, leader_index, 0x4898);
NETWORK_HALO2_CHECK_SIZE(network_halo2_peer_properties, 0xD0);
NETWORK_HALO2_CHECK_SIZE(network_halo2_peer_identity, 0x2C);
NETWORK_HALO2_CHECK_SIZE(network_halo2_player_add, 0xB0);
NETWORK_HALO2_CHECK_SIZE(network_halo2_player_refuse, 0x18);
NETWORK_HALO2_CHECK_SIZE(network_halo2_player_remove, 0xC);
NETWORK_HALO2_CHECK_SIZE(network_halo2_player_properties_message, 0xA4);
NETWORK_HALO2_CHECK_SIZE(network_halo2_view_establishment, 0x8);
NETWORK_HALO2_CHECK_SIZE(network_halo2_player_acknowledge, 0xC8);
NETWORK_HALO2_CHECK_SIZE(network_halo2_test, 0x8);

/* ---------- globals */

static struct network_halo2_message_clocks message_clocks;

/* (K g_network_empty_identifier: an id of zeros is none) */
static unsigned char const empty_identifier[12];

/* ---------- shorthand */

typedef struct bitstream_halo2 stream_t;

#define write_number bitstream_halo2_write_number
#define write_checked bitstream_halo2_write_number_checked
#define read_number bitstream_halo2_read_number
#define write_bit bitstream_halo2_write_bit
#define read_flag bitstream_halo2_read_flag
#define write_buffer bitstream_halo2_write_buffer
#define read_buffer bitstream_halo2_read_buffer
#define overflowed bitstream_halo2_has_failed

static uint32_t clock_local(void)
{
	return message_clocks.local_milliseconds ? message_clocks.local_milliseconds() : 0;
}

static int32_t clock_session(struct network_halo2_session_id const *session_id)
{
	return message_clocks.session_milliseconds ? message_clocks.session_milliseconds(session_id) : 0;
}

/* ---------- the header (K message_type_and_size.cpp) */

/* K network_message_write_header (@retail 0x937e0) */
void network_messages_halo2_write_header(
	stream_t *stream,
	int32_t type,
	int32_t size)
{
	write_checked(stream, (uint32_t)type, NETWORK_HALO2_MESSAGE_TYPE_BITS);
	write_checked(stream, (uint32_t)size, NETWORK_HALO2_MESSAGE_SIZE_BITS);
}

/* K network_message_read_header (@retail 0x93860): the type registered, the
size within its limits */
int network_messages_halo2_read_header(
	stream_t *stream,
	int32_t *type,
	struct network_halo2_message_table const *table,
	int32_t *size)
{
	*type = (int32_t)read_number(stream, NETWORK_HALO2_MESSAGE_TYPE_BITS);
	*size = (int32_t)read_number(stream, NETWORK_HALO2_MESSAGE_SIZE_BITS);
	if (!overflowed(stream) && *type >= 0 && *type < NETWORK_HALO2_MESSAGE_TYPE_COUNT)
	{
		struct network_halo2_message_type const *definition = &table->types[*type];

		if (definition->initialized && *size >= definition->minimum_size && *size <= definition->maximum_size)
			return !overflowed(stream);
	}
	return 0;
}

void network_messages_halo2_encode(
	struct network_halo2_message_table const *table,
	stream_t *stream,
	int32_t type,
	void const *message)
{
	network_messages_halo2_encode_sized(table, stream, type, table->types[type].maximum_size, message);
}

void network_messages_halo2_encode_sized(
	struct network_halo2_message_table const *table,
	stream_t *stream,
	int32_t type,
	int32_t size,
	void const *message)
{
	struct network_halo2_message_type const *definition = &table->types[type];

	network_messages_halo2_write_header(stream, type, size);
	definition->encode(stream, size, message);
}

int network_messages_halo2_decode(
	struct network_halo2_message_table const *table,
	stream_t *stream,
	int32_t *type,
	void *message,
	int32_t message_capacity)
{
	int32_t size = 0;

	*type = NONE;
	if (!network_messages_halo2_read_header(stream, type, table, &size) || size > message_capacity)
		return 0;
	memset(message, 0, (size_t)size);
	return table->types[*type].decode(stream, size, message);
}

/* ---------- discovery and connections (K network_messages_connection.cpp) */

/* K message_ping_encode (@retail 0xac490), _decode (@retail 0xac530) */
static void ping_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_echo_request const *message = data;

	(void)size;
	write_checked(stream, message->identifier, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	write_number(stream, (uint32_t)message->timestamp, NETWORK_HALO2_LONG_BITS);
	write_bit(stream, message->ignored_flag);
}

static int ping_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_echo_request *message = data;

	(void)size;
	message->identifier = (uint16_t)read_number(stream, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	message->timestamp = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->ignored_flag = (unsigned char)read_flag(stream);
	return !overflowed(stream);
}

/* K message_pong_encode (@retail 0xac580), _decode (@retail 0xac610) */
static void pong_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_echo_reply const *message = data;

	(void)size;
	write_checked(stream, message->identifier, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	write_number(stream, (uint32_t)message->timestamp, NETWORK_HALO2_LONG_BITS);
	write_checked(stream, (uint32_t)message->state, NETWORK_HALO2_PONG_STATE_BITS);
}

static int pong_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_echo_reply *message = data;

	(void)size;
	message->identifier = (uint16_t)read_number(stream, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	message->timestamp = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->state = (int32_t)read_number(stream, NETWORK_HALO2_PONG_STATE_BITS);
	return !overflowed(stream) && message->state >= 0 && message->state < NETWORK_HALO2_PONG_STATE_COUNT;
}

/* K message_broadcast_search_encode (@retail 0xac670), _decode (@retail 0xac6e0) */
static void broadcast_search_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_session_query const *message = data;

	(void)size;
	write_checked(stream, message->version, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
}

static int broadcast_search_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_session_query *message = data;

	(void)size;
	message->version = (uint16_t)read_number(stream, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	return !overflowed(stream);
}

/* K message_connect_request_encode (@retail 0xac8a0), _decode (@retail 0xac900) */
static void connect_request_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_connection_request const *message = data;

	(void)size;
	write_number(stream, message->sequence, NETWORK_HALO2_LONG_BITS);
	write_checked(stream, message->flags, NETWORK_HALO2_CONNECTION_FLAG_BITS);
}

static int connect_request_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_connection_request *message = data;

	(void)size;
	message->sequence = read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->flags = read_number(stream, NETWORK_HALO2_CONNECTION_FLAG_BITS);
	return !overflowed(stream);
}

/* K message_connect_refuse_encode (@retail 0xac940), _decode (@retail 0xac9a0) */
static void connect_refuse_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_connection_refusal const *message = data;

	(void)size;
	write_number(stream, (uint32_t)message->receiver_sequence, NETWORK_HALO2_LONG_BITS);
	write_checked(stream, (uint32_t)message->reason, NETWORK_HALO2_CONNECT_REFUSAL_BITS);
}

static int connect_refuse_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_connection_refusal *message = data;

	(void)size;
	message->receiver_sequence = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->reason = (int32_t)read_number(stream, NETWORK_HALO2_CONNECT_REFUSAL_BITS);
	return !overflowed(stream);
}

/* K message_connect_establish_encode (@retail 0xac9e0), _decode (@retail 0xaca00) */
static void connect_establish_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_connection_established const *message = data;

	(void)size;
	write_number(stream, (uint32_t)message->receiver_sequence, NETWORK_HALO2_LONG_BITS);
	write_number(stream, (uint32_t)message->sender_sequence, NETWORK_HALO2_LONG_BITS);
}

static int connect_establish_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_connection_established *message = data;

	(void)size;
	message->receiver_sequence = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->sender_sequence = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	return !overflowed(stream);
}

/* K message_connect_closed_encode (@retail 0xaca40), _decode (@retail 0xacab0) */
static void connect_closed_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_connect_closed const *message = data;

	(void)size;
	write_number(stream, (uint32_t)message->receiver_sequence, NETWORK_HALO2_LONG_BITS);
	write_number(stream, (uint32_t)message->sender_sequence, NETWORK_HALO2_LONG_BITS);
	write_checked(stream, (uint32_t)message->reason, NETWORK_HALO2_CLOSE_REASON_BITS);
}

static int connect_closed_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_connect_closed *message = data;

	(void)size;
	message->receiver_sequence = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->sender_sequence = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->reason = (int32_t)read_number(stream, NETWORK_HALO2_CLOSE_REASON_BITS);
	return !overflowed(stream) && message->reason >= 0 && message->reason < NETWORK_HALO2_CLOSE_REASON_COUNT;
}

/* ---------- joins, hosts and clocks (K join_and_election_messages.cpp) */

/* K mask_fits: bits only for the first count machines */
static int mask_fits(uint32_t mask, uint32_t count)
{
	return count >= NETWORK_HALO2_LONG_BITS || (mask >> count) == 0;
}

/* K message_join_request_encode (@retail 0xacc20): each player's level and
rating go as one more than they are, so that zero is NONE */
static void join_request_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_joining_request const *message = data;
	struct network_halo2_join_request const *request = &message->request;
	int32_t i;

	(void)size;
	write_checked(stream, message->version, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_buffer(stream, request->nonce, (int32_t)sizeof(request->nonce) * 8);
	write_buffer(stream, request->party_session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_buffer(stream, &request->member_identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	write_checked(stream, (uint32_t)request->player_count, NETWORK_HALO2_SESSION_COUNT_BITS);
	for (i = 0; i < request->player_count && i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		write_buffer(stream, &request->player_identities[i], NETWORK_HALO2_USER_ID_BITS);
		write_checked(stream, (uint32_t)(request->hopper_levels[i] + 1), NETWORK_HALO2_JOIN_LEVEL_BITS);
		write_checked(stream, (uint32_t)(request->hopper_ratings[i] + 1), NETWORK_HALO2_JOIN_RATING_BITS);
	}
	write_bit(stream, request->reserves_places);
	if (request->reserves_places)
		write_buffer(stream, &request->reservation_timeout, NETWORK_HALO2_LONG_BITS);
	write_checked(stream, (uint32_t)request->details.join_type, NETWORK_HALO2_JOIN_TYPE_BITS);
	if (request->details.join_type == NETWORK_HALO2_JOIN_TYPE_MATCHMAKING)
	{
		int has_clan;

		write_checked(stream, (uint32_t)request->details.average_level, NETWORK_HALO2_HOPPER_LEVEL_BITS);
		write_checked(stream, (uint32_t)request->details.maximum_level, NETWORK_HALO2_HOPPER_LEVEL_BITS);
		write_checked(stream, (uint32_t)request->details.minimum_level, NETWORK_HALO2_HOPPER_LEVEL_BITS);
		write_buffer(stream, &request->details.host_downstream_bandwidth, NETWORK_HALO2_LONG_BITS);
		write_buffer(stream, &request->details.host_upstream_bandwidth, NETWORK_HALO2_LONG_BITS);
		write_buffer(stream, &request->details.median_round_trip_time, NETWORK_HALO2_LONG_BITS);
		write_buffer(stream, &request->details.search_time, NETWORK_HALO2_LONG_BITS);
		has_clan = memcmp(request->details.common_clan_id, empty_identifier, sizeof(request->details.common_clan_id)) != 0;
		write_bit(stream, has_clan);
		if (has_clan)
			write_buffer(stream, request->details.common_clan_id, NETWORK_HALO2_USER_ID_BITS);
	}
}

/* K message_join_request_decode (@retail 0xacfa0) */
static int join_request_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_joining_request *message = data;
	struct network_halo2_join_request *request = &message->request;
	int32_t i;

	(void)size;
	message->version = (uint16_t)read_number(stream, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	read_buffer(stream, request->nonce, (int32_t)sizeof(request->nonce) * 8);
	read_buffer(stream, request->party_session_id, NETWORK_HALO2_SESSION_ID_BITS);
	read_buffer(stream, &request->member_identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	request->player_count = (int32_t)read_number(stream, NETWORK_HALO2_SESSION_COUNT_BITS);
	/* (K PORT_RETURN_IF: the count can say 31) */
	if (request->player_count > NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION)
		return 0;
	for (i = 0; i < request->player_count; i++)
	{
		read_buffer(stream, &request->player_identities[i], NETWORK_HALO2_USER_ID_BITS);
		request->hopper_levels[i] = (int32_t)read_number(stream, NETWORK_HALO2_JOIN_LEVEL_BITS) - 1;
		request->hopper_ratings[i] = (int32_t)read_number(stream, NETWORK_HALO2_JOIN_RATING_BITS) - 1;
	}
	request->reserves_places = (unsigned char)read_flag(stream);
	if (request->reserves_places)
		read_buffer(stream, &request->reservation_timeout, NETWORK_HALO2_LONG_BITS);
	request->details.join_type = (int32_t)read_number(stream, NETWORK_HALO2_JOIN_TYPE_BITS);
	if (request->details.join_type == NETWORK_HALO2_JOIN_TYPE_MATCHMAKING)
	{
		request->details.average_level = (int32_t)read_number(stream, NETWORK_HALO2_HOPPER_LEVEL_BITS);
		request->details.maximum_level = (int32_t)read_number(stream, NETWORK_HALO2_HOPPER_LEVEL_BITS);
		request->details.minimum_level = (int32_t)read_number(stream, NETWORK_HALO2_HOPPER_LEVEL_BITS);
		read_buffer(stream, &request->details.host_downstream_bandwidth, NETWORK_HALO2_LONG_BITS);
		read_buffer(stream, &request->details.host_upstream_bandwidth, NETWORK_HALO2_LONG_BITS);
		read_buffer(stream, &request->details.median_round_trip_time, NETWORK_HALO2_LONG_BITS);
		read_buffer(stream, &request->details.search_time, NETWORK_HALO2_LONG_BITS);
		if (read_flag(stream))
			read_buffer(stream, request->details.common_clan_id, NETWORK_HALO2_USER_ID_BITS);
		else
			memset(request->details.common_clan_id, 0, sizeof(request->details.common_clan_id));
	}
	return !overflowed(stream) && request->player_count >= 0;
}

/* K message_join_abort_encode (@retail 0xad1c0), _decode (@retail 0xad1e0) */
static void join_abort_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_join_abort const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_buffer(stream, message->nonce, (int32_t)sizeof(message->nonce) * 8);
}

static int join_abort_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_join_abort *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	read_buffer(stream, message->nonce, (int32_t)sizeof(message->nonce) * 8);
	return !overflowed(stream);
}

/* K message_join_refuse_encode (@retail 0xad230), _decode (@retail 0xad290) */
static void join_refuse_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_join_refusal const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_checked(stream, (uint32_t)message->reason, NETWORK_HALO2_JOIN_REFUSAL_BITS);
}

static int join_refuse_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_join_refusal *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->reason = (int32_t)read_number(stream, NETWORK_HALO2_JOIN_REFUSAL_BITS);
	return !overflowed(stream);
}

/* K leave_session_encode (@retail 0xad5a0) and the SESSION_ID_ENCODE
messages (leave-acknowledge, session-disband, session-boot, host-transition,
host-reestablish, peer-reestablish, peer-establish), which share its code */
static void session_id_encode(stream_t *stream, int32_t size, void const *data)
{
	(void)size;
	write_buffer(stream, data, NETWORK_HALO2_SESSION_ID_BITS);
}

/* K leave_session_decode (@retail 0xad2e0), session_disband_decode
(@retail 0xad3f0) and their copies */
static int session_id_decode(stream_t *stream, int32_t size, void *data)
{
	(void)size;
	read_buffer(stream, data, NETWORK_HALO2_SESSION_ID_BITS);
	return !overflowed(stream);
}

/* K handoff_encode (@retail 0xad320), handoff_decode (@retail 0xad390) */
static void handoff_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_handoff const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_checked(stream, (uint32_t)(int32_t)message->member_index, NETWORK_HALO2_SESSION_INDEX_BITS);
	write_buffer(stream, &message->identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
}

static int handoff_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_handoff *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->member_index = (int16_t)read_number(stream, NETWORK_HALO2_SESSION_INDEX_BITS);
	read_buffer(stream, &message->identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	return !overflowed(stream);
}

/* K host_decline_encode (@retail 0xad430), host_decline_decode (@retail 0xad530) */
static void host_decline_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_host_decline const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_bit(stream, message->has_details);
	if (message->has_details)
	{
		write_bit(stream, message->recognizes_sender);
		write_bit(stream, message->has_identity);
		if (message->has_identity)
			write_buffer(stream, &message->identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	}
}

static int host_decline_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_host_decline *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->has_details = (unsigned char)read_flag(stream);
	if (message->has_details)
	{
		message->recognizes_sender = (unsigned char)read_flag(stream);
		message->has_identity = (unsigned char)read_flag(stream);
		if (message->has_identity)
			read_buffer(stream, &message->identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	}
	return !overflowed(stream);
}

/* K election_encode (@retail 0xad5c0), election_decode (@retail 0xad710) */
static void election_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_election const *message = data;
	int32_t index;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_buffer(stream, &message->map.previous_host, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	write_buffer(stream, &message->map.proposed_host, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	write_number(stream, (uint32_t)message->map.membership_version, NETWORK_HALO2_LONG_BITS);
	write_checked(stream, (uint32_t)message->map.host_member_index, NETWORK_HALO2_SESSION_INDEX_BITS);
	write_buffer(stream, &message->map.host_bandwidth_estimate, NETWORK_HALO2_LONG_BITS);
	write_checked(stream, (uint32_t)message->map.machine_count, NETWORK_HALO2_SESSION_COUNT_BITS);
	for (index = 0; index < message->map.machine_count && index < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; index++)
		write_buffer(stream, &message->map.machines[index], NETWORK_HALO2_MACHINE_ADDRESS_BITS);
	write_checked(stream, message->map.reachable_mask, NETWORK_HALO2_SESSION_MASK_BITS);
	write_checked(stream, message->map.agreement_mask, NETWORK_HALO2_SESSION_MASK_BITS);
}

static int election_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_election *message = data;
	int valid = 1;
	int32_t index;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	read_buffer(stream, &message->map.previous_host, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	read_buffer(stream, &message->map.proposed_host, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	message->map.membership_version = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->map.host_member_index = (int32_t)read_number(stream, NETWORK_HALO2_SESSION_INDEX_BITS);
	read_buffer(stream, &message->map.host_bandwidth_estimate, NETWORK_HALO2_LONG_BITS);
	message->map.machine_count = (int32_t)read_number(stream, NETWORK_HALO2_SESSION_COUNT_BITS);
	if (message->map.machine_count >= 0 && message->map.machine_count <= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION)
	{
		for (index = 0; index < message->map.machine_count; index++)
			read_buffer(stream, &message->map.machines[index], NETWORK_HALO2_MACHINE_ADDRESS_BITS);
	}
	else
		valid = 0;
	message->map.reachable_mask = read_number(stream, NETWORK_HALO2_SESSION_MASK_BITS);
	message->map.agreement_mask = read_number(stream, NETWORK_HALO2_SESSION_MASK_BITS);
	return valid && !overflowed(stream) &&
		mask_fits(message->map.reachable_mask, (uint32_t)message->map.machine_count) &&
		mask_fits(message->map.agreement_mask, (uint32_t)message->map.machine_count);
}

/* K election_refuse_encode (@retail 0xad820), _decode (@retail 0xad8d0) */
static void election_refuse_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_election_refuse const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_checked(stream, (uint32_t)message->reason, NETWORK_HALO2_ELECTION_REFUSAL_BITS);
	write_bit(stream, message->has_identity);
	if (message->has_identity)
		write_buffer(stream, &message->identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
}

static int election_refuse_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_election_refuse *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->reason = (int32_t)read_number(stream, NETWORK_HALO2_ELECTION_REFUSAL_BITS);
	message->has_identity = (unsigned char)read_flag(stream);
	if (message->has_identity)
		read_buffer(stream, &message->identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	return !overflowed(stream) && message->reason > 0 && message->reason < NETWORK_HALO2_ELECTION_REFUSAL_END;
}

/* K time_synchronize_encode (@retail 0xad940): a request carries the
peer's clock, a reply echoes it and adds the host's receive and send times
on the session clock */
static void time_synchronize_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_time_synchronize const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_checked(stream, message->type, NETWORK_HALO2_TIME_SYNCHRONIZE_BITS);
	if (message->type == _network_halo2_time_synchronize_request)
	{
		write_number(stream, clock_local(), NETWORK_HALO2_LONG_BITS);
	}
	else
	{
		uint32_t time = (uint32_t)clock_session(&message->session_id);

		write_number(stream, (uint32_t)message->times[_network_halo2_peer_send_time], NETWORK_HALO2_LONG_BITS);
		write_number(stream, (uint32_t)message->times[_network_halo2_host_receive_time], NETWORK_HALO2_LONG_BITS);
		write_number(stream, time, NETWORK_HALO2_LONG_BITS);
	}
}

/* K time_synchronize_decode (@retail 0xad9e0): the receiver's arrival time
added; no overflow check after the times, as on the Xbox */
static int time_synchronize_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_time_synchronize *message = data;
	int result;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->type = (uint16_t)read_number(stream, NETWORK_HALO2_TIME_SYNCHRONIZE_BITS);
	result = !overflowed(stream) && message->type < NETWORK_HALO2_TIME_SYNCHRONIZE_TYPE_COUNT;
	if (result)
	{
		if (message->type == _network_halo2_time_synchronize_request)
		{
			message->times[_network_halo2_peer_send_time] = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
			message->times[_network_halo2_peer_receive_time] = NONE;
			message->times[_network_halo2_host_receive_time] = clock_session(&message->session_id);
			message->times[_network_halo2_host_send_time] = NONE;
		}
		else
		{
			message->times[_network_halo2_peer_send_time] = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
			message->times[_network_halo2_peer_receive_time] = (int32_t)clock_local();
			message->times[_network_halo2_host_receive_time] = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
			message->times[_network_halo2_host_send_time] = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
		}
	}
	return result;
}

/* ---------- a player's properties (K network_session_codecs.cpp) */

/* K player_appearance_is_valid (player_configuration_checks.cpp @retail 0x153750) */
static int player_appearance_is_valid(struct network_halo2_player_appearance const *appearance)
{
	int32_t i;

	for (i = 0; i < 4; i++)
	{
		if (appearance->colors[i] < NONE || appearance->colors[i] >= NETWORK_HALO2_PLAYER_PALETTE_COUNT)
			return 0;
	}
	return appearance->model >= NONE && appearance->model < NETWORK_HALO2_PLAYER_MODEL_COUNT &&
		appearance->emblem_foreground < NETWORK_HALO2_EMBLEM_FOREGROUND_COUNT &&
		appearance->emblem_background < NETWORK_HALO2_EMBLEM_BACKGROUND_COUNT &&
		!(appearance->emblem_flags & NETWORK_HALO2_INVALID_EMBLEM_FLAGS);
}

/* K player_appearance_encode (@retail 0x7ee10): each color and the model one more than they are */
void network_messages_halo2_player_appearance_encode(stream_t *stream, struct network_halo2_player_appearance const *appearance)
{
	write_checked(stream, (uint32_t)(appearance->colors[0] + 1), NETWORK_HALO2_APPEARANCE_COLOR_BITS);
	write_checked(stream, (uint32_t)(appearance->colors[1] + 1), NETWORK_HALO2_APPEARANCE_COLOR_BITS);
	write_checked(stream, (uint32_t)(appearance->colors[2] + 1), NETWORK_HALO2_APPEARANCE_COLOR_BITS);
	write_checked(stream, (uint32_t)(appearance->colors[3] + 1), NETWORK_HALO2_APPEARANCE_COLOR_BITS);
	write_checked(stream, (uint32_t)(appearance->model + 1), NETWORK_HALO2_APPEARANCE_MODEL_BITS);
	write_checked(stream, appearance->emblem_foreground, NETWORK_HALO2_EMBLEM_INDEX_BITS);
	write_checked(stream, appearance->emblem_background, NETWORK_HALO2_EMBLEM_INDEX_BITS);
	write_checked(stream, appearance->emblem_flags, NETWORK_HALO2_EMBLEM_FLAG_BITS);
}

/* K player_appearance_decode (@retail 0x7efa0) */
int network_messages_halo2_player_appearance_decode(stream_t *stream, struct network_halo2_player_appearance *appearance)
{
	memset(appearance, 0, sizeof(*appearance));
	appearance->colors[0] = (int8_t)(read_number(stream, NETWORK_HALO2_APPEARANCE_COLOR_BITS) - 1);
	appearance->colors[1] = (int8_t)(read_number(stream, NETWORK_HALO2_APPEARANCE_COLOR_BITS) - 1);
	appearance->colors[2] = (int8_t)(read_number(stream, NETWORK_HALO2_APPEARANCE_COLOR_BITS) - 1);
	appearance->colors[3] = (int8_t)(read_number(stream, NETWORK_HALO2_APPEARANCE_COLOR_BITS) - 1);
	appearance->model = (int8_t)(read_number(stream, NETWORK_HALO2_APPEARANCE_MODEL_BITS) - 1);
	appearance->emblem_foreground = (unsigned char)read_number(stream, NETWORK_HALO2_EMBLEM_INDEX_BITS);
	appearance->emblem_background = (unsigned char)read_number(stream, NETWORK_HALO2_EMBLEM_INDEX_BITS);
	appearance->emblem_flags = (unsigned char)read_number(stream, NETWORK_HALO2_EMBLEM_FLAG_BITS);
	return player_appearance_is_valid(appearance);
}

/* K player_properties_encode (@retail 0x7c5a0) */
void network_messages_halo2_player_properties_encode(
	stream_t *stream,
	struct network_halo2_player_properties const *properties)
{
	int has_clan;

	bitstream_halo2_write_word_string(stream, properties->name, NETWORK_HALO2_PLAYER_NAME_LENGTH);
	network_messages_halo2_player_appearance_encode(stream, &properties->appearance);
	has_clan = memcmp(properties->clan_id, empty_identifier, sizeof(properties->clan_id)) != 0;
	write_bit(stream, has_clan);
	if (has_clan)
	{
		write_buffer(stream, properties->clan_id, NETWORK_HALO2_USER_ID_BITS);
		bitstream_halo2_write_word_string(stream, properties->clan_name, NETWORK_HALO2_CLAN_NAME_LENGTH);
	}
	write_bit(stream, properties->team != NONE);
	if (properties->team != NONE)
		write_checked(stream, (uint32_t)properties->team, NETWORK_HALO2_PLAYER_TEAM_BITS);
	write_bit(stream, properties->displayed_level != NONE);
	if (properties->displayed_level != NONE)
		write_checked(stream, (uint32_t)properties->displayed_level, NETWORK_HALO2_HOPPER_LEVEL_BITS);
	write_bit(stream, properties->highest_level != NONE);
	if (properties->highest_level != NONE)
		write_checked(stream, (uint32_t)properties->highest_level, NETWORK_HALO2_HOPPER_LEVEL_BITS);
	write_bit(stream, properties->hopper_index != NONE);
	if (properties->hopper_index != NONE)
	{
		write_checked(stream, (uint32_t)properties->hopper_index, NETWORK_HALO2_PAYLOAD_HOPPER_INDEX_BITS);
		write_bit(stream, properties->adjusted_level != NONE);
		if (properties->adjusted_level != NONE)
			write_checked(stream, (uint32_t)properties->adjusted_level, NETWORK_HALO2_HOPPER_LEVEL_BITS);
		write_bit(stream, properties->hopper_level != NONE);
		if (properties->hopper_level != NONE)
			write_checked(stream, (uint32_t)properties->hopper_level, NETWORK_HALO2_HOPPER_LEVEL_BITS);
		write_bit(stream, properties->hopper_rating != NONE);
		if (properties->hopper_rating != NONE)
			write_checked(stream, (uint32_t)properties->hopper_rating, NETWORK_HALO2_HOPPER_RATING_BITS);
	}
	/* (the handicap sent as a signed byte, the betrayal flag tested as one) */
	write_checked(stream, (uint32_t)(int32_t)(int8_t)properties->handicap, NETWORK_HALO2_PLAYER_HANDICAP_BITS);
	write_bit(stream, properties->has_reached_betrayal_limit > 0);
	write_checked(stream, (uint32_t)properties->access_level, NETWORK_HALO2_PLAYER_ACCESS_LEVEL_BITS);
}

static int32_t word_string_length(uint16_t const *string, int32_t count)
{
	int32_t length = 0;

	while (length < count && string[length])
		length++;
	return length;
}

/* K player_properties_decode (@retail 0x7ca70) */
int network_messages_halo2_player_properties_decode(
	stream_t *stream,
	struct network_halo2_player_properties *properties)
{
	int appearance_valid;

	bitstream_halo2_read_word_string(stream, properties->name, NETWORK_HALO2_PLAYER_NAME_LENGTH);
	appearance_valid = network_messages_halo2_player_appearance_decode(stream, &properties->appearance);
	if (read_flag(stream))
	{
		read_buffer(stream, properties->clan_id, NETWORK_HALO2_USER_ID_BITS);
		bitstream_halo2_read_word_string(stream, properties->clan_name, NETWORK_HALO2_CLAN_NAME_LENGTH);
	}
	else
	{
		memset(properties->clan_id, 0, sizeof(properties->clan_id));
		memset(properties->clan_name, 0, sizeof(properties->clan_name));
	}
	properties->team = read_flag(stream) ? (int8_t)read_number(stream, NETWORK_HALO2_PLAYER_TEAM_BITS) : (int8_t)NONE;
	properties->displayed_level = read_flag(stream) ? (int8_t)read_number(stream, NETWORK_HALO2_HOPPER_LEVEL_BITS) : (int8_t)NONE;
	properties->highest_level = read_flag(stream) ? (int8_t)read_number(stream, NETWORK_HALO2_HOPPER_LEVEL_BITS) : (int8_t)NONE;
	if (read_flag(stream))
	{
		properties->hopper_index = (int32_t)read_number(stream, NETWORK_HALO2_PAYLOAD_HOPPER_INDEX_BITS);
		properties->adjusted_level = read_flag(stream) ? (int16_t)read_number(stream, NETWORK_HALO2_HOPPER_LEVEL_BITS) : (int16_t)NONE;
		properties->hopper_level = read_flag(stream) ? (int16_t)read_number(stream, NETWORK_HALO2_HOPPER_LEVEL_BITS) : (int16_t)NONE;
		properties->hopper_rating = read_flag(stream) ? (int32_t)read_number(stream, NETWORK_HALO2_HOPPER_RATING_BITS) : NONE;
	}
	else
	{
		properties->hopper_index = NONE;
		properties->hopper_level = NONE;
		properties->adjusted_level = NONE;
		properties->hopper_rating = NONE;
	}
	properties->handicap = (unsigned char)read_number(stream, NETWORK_HALO2_PLAYER_HANDICAP_BITS);
	properties->has_reached_betrayal_limit = read_flag(stream) != 0;
	properties->access_level = (int8_t)read_number(stream, NETWORK_HALO2_PLAYER_ACCESS_LEVEL_BITS);
	return word_string_length(properties->name, NETWORK_HALO2_PLAYER_NAME_LENGTH) < NETWORK_HALO2_PLAYER_NAME_LENGTH &&
		appearance_valid &&
		(properties->team == NONE || (properties->team >= 0 && properties->team < (1 << NETWORK_HALO2_PLAYER_TEAM_BITS))) &&
		properties->access_level >= 0 && properties->access_level < NETWORK_HALO2_PLAYER_ACCESS_LEVEL_COUNT;
}

/* ---------- the roster (K network_messages_membership.cpp) */

/* K message_membership_update_encode (@retail 0xadef0): the whole roster
(no base version) or the changes since one; a count of 32 goes out as 0 */
static void membership_update_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_membership_update const *message = data;
	int32_t i, j;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_number(stream, (uint32_t)message->update_version, NETWORK_HALO2_LONG_BITS);
	if (message->base_version == NONE)
		write_bit(stream, 1);
	else
	{
		write_bit(stream, 0);
		write_number(stream, (uint32_t)message->base_version, NETWORK_HALO2_LONG_BITS);
	}
	write_checked(stream, (uint32_t)(int32_t)message->member_change_count, NETWORK_HALO2_CHANGE_COUNT_BITS);
	write_checked(stream, (uint32_t)(int32_t)message->player_change_count, NETWORK_HALO2_CHANGE_COUNT_BITS);
	for (i = 0; i < message->member_change_count && i < NETWORK_HALO2_MEMBERSHIP_UPDATE_MAXIMUM_CHANGES; i++)
	{
		struct network_halo2_member_change const *change = &message->member_changes[i];
		struct network_halo2_member_properties_update const *properties = &change->properties;

		if (change->previous_member_index == NONE)
			write_bit(stream, 0);
		else
		{
			write_bit(stream, 1);
			write_checked(stream, (uint32_t)(int32_t)change->previous_member_index, NETWORK_HALO2_SESSION_INDEX_BITS);
		}
		if (change->new_member_index == NONE)
			write_bit(stream, 0);
		else
		{
			write_bit(stream, 1);
			write_checked(stream, (uint32_t)(int32_t)change->new_member_index, NETWORK_HALO2_SESSION_INDEX_BITS);
		}
		write_buffer(stream, change->machine_identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
		write_bit(stream, change->has_property_update != 0);
		if (!change->has_property_update)
			continue;
		write_bit(stream, change->has_valid_properties != 0);
		write_bit(stream, properties->names_changed != 0);
		if (properties->names_changed)
		{
			bitstream_halo2_write_word_string(stream, properties->machine_name, NETWORK_HALO2_MACHINE_NAME_LENGTH);
			bitstream_halo2_write_word_string(stream, properties->session_name, NETWORK_HALO2_SESSION_NAME_LENGTH);
		}
		write_bit(stream, properties->map_status_changed != 0);
		if (properties->map_status_changed)
		{
			write_checked(stream, (uint32_t)properties->map_load_status, NETWORK_HALO2_MAP_LOAD_STATUS_BITS);
			write_checked(stream, (uint32_t)properties->map_load_percent, NETWORK_HALO2_MAP_LOAD_PERCENT_BITS);
		}
		write_bit(stream, properties->network_quality_changed != 0);
		if (properties->network_quality_changed)
		{
			write_buffer(stream, &properties->downstream_bandwidth, NETWORK_HALO2_LONG_BITS);
			write_buffer(stream, &properties->estimated_bandwidth, NETWORK_HALO2_LONG_BITS);
			write_checked(stream, (uint32_t)properties->address_translation_mode, NETWORK_HALO2_ADDRESS_TRANSLATION_BITS);
			write_checked(stream, (uint32_t)properties->member_latency[0], NETWORK_HALO2_SESSION_MASK_BITS);
			write_checked(stream, (uint32_t)properties->member_latency[1], NETWORK_HALO2_LATENCY_BITS);
			write_checked(stream, (uint32_t)properties->member_latency[2], NETWORK_HALO2_LATENCY_BITS);
			write_checked(stream, (uint32_t)properties->member_latency[3], NETWORK_HALO2_LATENCY_BITS);
		}
		write_bit(stream, properties->hopper_map_status_changed != 0);
		if (properties->hopper_map_status_changed)
		{
			for (j = 0; j < NETWORK_HALO2_HOPPER_COUNT; j++)
				write_checked(stream, (uint32_t)properties->hopper_map_status[j], NETWORK_HALO2_HOPPER_MAP_STATUS_BITS);
		}
		write_bit(stream, properties->online_round_status_changed != 0);
		if (properties->online_round_status_changed)
			write_checked(stream, (uint32_t)properties->online_round_status, NETWORK_HALO2_ONLINE_ROUND_STATUS_BITS);
	}
	for (i = 0; i < message->player_change_count && i < NETWORK_HALO2_MEMBERSHIP_UPDATE_MAXIMUM_CHANGES; i++)
	{
		struct network_halo2_player_change const *change = &message->player_changes[i];

		write_checked(stream, (uint32_t)(int32_t)change->player_index, NETWORK_HALO2_SESSION_INDEX_BITS);
		write_checked(stream, (uint32_t)(int32_t)change->kind, NETWORK_HALO2_PLAYER_CHANGE_KIND_BITS);
		if (change->kind == _network_halo2_player_change_add)
		{
			write_buffer(stream, change->user_identity, NETWORK_HALO2_USER_ID_BITS);
			write_checked(stream, (uint32_t)(int32_t)change->member_index, NETWORK_HALO2_SESSION_INDEX_BITS);
			write_checked(stream, (uint32_t)(int32_t)change->local_user_index, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
		}
		write_bit(stream, change->has_property_update != 0);
		if (change->has_property_update)
		{
			write_checked(stream, (uint32_t)change->controller_index, NETWORK_HALO2_CONTROLLER_INDEX_BITS);
			network_messages_halo2_player_properties_encode(stream, &change->requested_properties);
			network_messages_halo2_player_properties_encode(stream, &change->assigned_properties);
			write_number(stream, (uint32_t)change->voice_flags, NETWORK_HALO2_LONG_BITS);
		}
	}
	write_bit(stream, message->has_leader != 0);
	if (message->has_leader)
		write_checked(stream, (uint32_t)message->leader_index, NETWORK_HALO2_SESSION_INDEX_BITS);
}

static int index_in(int32_t value, int32_t count)
{
	return value >= 0 && value < count;
}

/* K message_membership_update_decode (@retail 0xae7f0) */
static int membership_update_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_membership_update *message = data;
	int valid = 1;
	int32_t i, j;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->update_version = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->base_version = read_flag(stream) ? NONE : (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	message->member_change_count = (int16_t)read_number(stream, NETWORK_HALO2_CHANGE_COUNT_BITS);
	message->player_change_count = (int16_t)read_number(stream, NETWORK_HALO2_CHANGE_COUNT_BITS);
	if (message->member_change_count < 0 || message->member_change_count > NETWORK_HALO2_MEMBERSHIP_UPDATE_MAXIMUM_CHANGES ||
		message->player_change_count < 0 || message->player_change_count > NETWORK_HALO2_MEMBERSHIP_UPDATE_MAXIMUM_CHANGES)
		valid = 0;
	else
	{
		for (i = 0; i < message->member_change_count; i++)
		{
			struct network_halo2_member_change *change = &message->member_changes[i];
			struct network_halo2_member_properties_update *properties = &change->properties;

			if (read_flag(stream))
			{
				change->previous_member_index = (int16_t)read_number(stream, NETWORK_HALO2_SESSION_INDEX_BITS);
				valid = valid && index_in(change->previous_member_index, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION);
			}
			else
				change->previous_member_index = NONE;
			if (read_flag(stream))
			{
				change->new_member_index = (int16_t)read_number(stream, NETWORK_HALO2_SESSION_INDEX_BITS);
				valid = valid && index_in(change->new_member_index, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION);
			}
			else
				change->new_member_index = NONE;
			/* (a change with neither index adds, moves and removes nothing) */
			valid = valid && (change->previous_member_index != NONE || change->new_member_index != NONE);
			read_buffer(stream, change->machine_identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
			change->has_property_update = (unsigned char)read_flag(stream);
			if (!change->has_property_update)
				continue;
			change->has_valid_properties = (unsigned char)read_flag(stream);
			properties->names_changed = (unsigned char)read_flag(stream);
			if (properties->names_changed)
			{
				bitstream_halo2_read_word_string(stream, properties->machine_name, NETWORK_HALO2_MACHINE_NAME_LENGTH);
				bitstream_halo2_read_word_string(stream, properties->session_name, NETWORK_HALO2_SESSION_NAME_LENGTH);
			}
			properties->map_status_changed = (unsigned char)read_flag(stream);
			if (properties->map_status_changed)
			{
				properties->map_load_status = (int32_t)read_number(stream, NETWORK_HALO2_MAP_LOAD_STATUS_BITS);
				properties->map_load_percent = (int32_t)read_number(stream, NETWORK_HALO2_MAP_LOAD_PERCENT_BITS);
				valid = valid && index_in(properties->map_load_status, NETWORK_HALO2_MAP_LOAD_STATUS_COUNT) &&
					properties->map_load_percent >= 0 && properties->map_load_percent <= 100;
			}
			properties->network_quality_changed = (unsigned char)read_flag(stream);
			if (properties->network_quality_changed)
			{
				read_buffer(stream, &properties->downstream_bandwidth, NETWORK_HALO2_LONG_BITS);
				read_buffer(stream, &properties->estimated_bandwidth, NETWORK_HALO2_LONG_BITS);
				properties->address_translation_mode = (int32_t)read_number(stream, NETWORK_HALO2_ADDRESS_TRANSLATION_BITS);
				properties->member_latency[0] = (int32_t)read_number(stream, NETWORK_HALO2_SESSION_MASK_BITS);
				properties->member_latency[1] = (int32_t)read_number(stream, NETWORK_HALO2_LATENCY_BITS);
				properties->member_latency[2] = (int32_t)read_number(stream, NETWORK_HALO2_LATENCY_BITS);
				properties->member_latency[3] = (int32_t)read_number(stream, NETWORK_HALO2_LATENCY_BITS);
				for (j = 1; j < 4; j++)
					valid = valid && properties->member_latency[j] >= 0 && properties->member_latency[j] <= NETWORK_HALO2_MEMBER_LATENCY_MAXIMUM;
			}
			properties->hopper_map_status_changed = (unsigned char)read_flag(stream);
			if (properties->hopper_map_status_changed)
			{
				for (j = 0; j < NETWORK_HALO2_HOPPER_COUNT; j++)
					properties->hopper_map_status[j] = (int32_t)read_number(stream, NETWORK_HALO2_HOPPER_MAP_STATUS_BITS);
				for (j = 0; j < NETWORK_HALO2_HOPPER_COUNT; j++)
					valid = valid && index_in(properties->hopper_map_status[j], NETWORK_HALO2_HOPPER_MAP_STATUS_COUNT);
			}
			properties->online_round_status_changed = (unsigned char)read_flag(stream);
			if (properties->online_round_status_changed)
			{
				properties->online_round_status = (int32_t)read_number(stream, NETWORK_HALO2_ONLINE_ROUND_STATUS_BITS);
				valid = valid && index_in(properties->online_round_status, NETWORK_HALO2_ONLINE_ROUND_STATUS_COUNT);
			}
		}
		for (i = 0; i < message->player_change_count; i++)
		{
			struct network_halo2_player_change *change = &message->player_changes[i];

			change->player_index = (int16_t)read_number(stream, NETWORK_HALO2_SESSION_INDEX_BITS);
			change->kind = (int16_t)read_number(stream, NETWORK_HALO2_PLAYER_CHANGE_KIND_BITS);
			valid = valid && index_in(change->player_index, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION) &&
				index_in(change->kind, NETWORK_HALO2_PLAYER_CHANGE_KIND_COUNT);
			if (change->kind == _network_halo2_player_change_add)
			{
				read_buffer(stream, change->user_identity, NETWORK_HALO2_USER_ID_BITS);
				change->member_index = (int16_t)read_number(stream, NETWORK_HALO2_SESSION_INDEX_BITS);
				change->local_user_index = (int16_t)read_number(stream, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
				valid = valid && index_in(change->member_index, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION) &&
					index_in(change->local_user_index, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE);
			}
			change->has_property_update = (unsigned char)read_flag(stream);
			if (change->has_property_update)
			{
				int entry_valid, requested_valid, assigned_valid;

				change->controller_index = (int32_t)read_number(stream, NETWORK_HALO2_CONTROLLER_INDEX_BITS);
				entry_valid = valid && index_in(change->controller_index, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE);
				requested_valid = network_messages_halo2_player_properties_decode(stream, &change->requested_properties);
				entry_valid = entry_valid && requested_valid;
				assigned_valid = network_messages_halo2_player_properties_decode(stream, &change->assigned_properties);
				valid = entry_valid && assigned_valid;
				change->voice_flags = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
			}
		}
	}
	message->has_leader = (unsigned char)read_flag(stream);
	if (message->has_leader)
		message->leader_index = (int32_t)read_number(stream, NETWORK_HALO2_SESSION_INDEX_BITS);
	return valid && !overflowed(stream) && (message->base_version == NONE || message->base_version < message->update_version);
}

/* K message_peer_properties_encode (@retail 0xaedb0) */
static void peer_properties_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_peer_properties const *message = data;
	int32_t i;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	bitstream_halo2_write_word_string(stream, message->machine_name, NETWORK_HALO2_MACHINE_NAME_LENGTH);
	bitstream_halo2_write_word_string(stream, message->session_name, NETWORK_HALO2_SESSION_NAME_LENGTH);
	write_checked(stream, (uint32_t)message->map_load_status, NETWORK_HALO2_MAP_LOAD_STATUS_BITS);
	write_checked(stream, (uint32_t)message->map_load_percent, NETWORK_HALO2_MAP_LOAD_PERCENT_BITS);
	write_buffer(stream, &message->downstream_bandwidth, NETWORK_HALO2_LONG_BITS);
	write_buffer(stream, &message->estimated_bandwidth, NETWORK_HALO2_LONG_BITS);
	write_checked(stream, (uint32_t)message->address_translation_mode, NETWORK_HALO2_ADDRESS_TRANSLATION_BITS);
	write_checked(stream, (uint32_t)message->reachable_member_mask, NETWORK_HALO2_SESSION_MASK_BITS);
	write_checked(stream, (uint32_t)message->minimum_latency, NETWORK_HALO2_LATENCY_BITS);
	write_checked(stream, (uint32_t)message->average_latency, NETWORK_HALO2_LATENCY_BITS);
	write_checked(stream, (uint32_t)message->maximum_latency, NETWORK_HALO2_LATENCY_BITS);
	for (i = 0; i < NETWORK_HALO2_HOPPER_COUNT; i++)
		write_checked(stream, (uint32_t)message->hopper_map_status[i], NETWORK_HALO2_HOPPER_MAP_STATUS_BITS);
	write_checked(stream, (uint32_t)message->online_round_status, NETWORK_HALO2_ONLINE_ROUND_STATUS_BITS);
}

/* K message_peer_properties_decode (@retail 0xaf050) */
static int peer_properties_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_peer_properties *message = data;
	int valid;
	int32_t i;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	bitstream_halo2_read_word_string(stream, message->machine_name, NETWORK_HALO2_MACHINE_NAME_LENGTH);
	bitstream_halo2_read_word_string(stream, message->session_name, NETWORK_HALO2_SESSION_NAME_LENGTH);
	message->map_load_status = (int32_t)read_number(stream, NETWORK_HALO2_MAP_LOAD_STATUS_BITS);
	message->map_load_percent = (int32_t)read_number(stream, NETWORK_HALO2_MAP_LOAD_PERCENT_BITS);
	read_buffer(stream, &message->downstream_bandwidth, NETWORK_HALO2_LONG_BITS);
	read_buffer(stream, &message->estimated_bandwidth, NETWORK_HALO2_LONG_BITS);
	message->address_translation_mode = (int32_t)read_number(stream, NETWORK_HALO2_ADDRESS_TRANSLATION_BITS);
	message->reachable_member_mask = (int32_t)read_number(stream, NETWORK_HALO2_SESSION_MASK_BITS);
	message->minimum_latency = (int32_t)read_number(stream, NETWORK_HALO2_LATENCY_BITS);
	message->average_latency = (int32_t)read_number(stream, NETWORK_HALO2_LATENCY_BITS);
	message->maximum_latency = (int32_t)read_number(stream, NETWORK_HALO2_LATENCY_BITS);
	for (i = 0; i < NETWORK_HALO2_HOPPER_COUNT; i++)
		message->hopper_map_status[i] = (int32_t)read_number(stream, NETWORK_HALO2_HOPPER_MAP_STATUS_BITS);
	message->online_round_status = (int32_t)read_number(stream, NETWORK_HALO2_ONLINE_ROUND_STATUS_BITS);
	valid = !overflowed(stream) && index_in(message->map_load_status, NETWORK_HALO2_MAP_LOAD_STATUS_COUNT) &&
		message->map_load_percent >= 0 && message->map_load_percent <= 100;
	for (i = 0; i < NETWORK_HALO2_HOPPER_COUNT; i++)
		valid = valid && index_in(message->hopper_map_status[i], NETWORK_HALO2_HOPPER_MAP_STATUS_COUNT);
	return valid && index_in(message->online_round_status, NETWORK_HALO2_ONLINE_ROUND_STATUS_COUNT);
}

/* K message_delegate_leadership_encode (@retail 0xaf1f0), _decode (@retail
0xaf220): delegate-leader and boot-machine */
static void peer_identity_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_peer_identity const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_buffer(stream, &message->identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
}

static int peer_identity_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_peer_identity *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	read_buffer(stream, &message->identity, NETWORK_HALO2_MEMBER_IDENTITY_BITS);
	return !overflowed(stream);
}

/* K message_player_add_encode (@retail 0xaf270), _decode (@retail 0xaf320) */
static void player_add_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_player_add const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_checked(stream, (uint32_t)message->slot, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
	write_buffer(stream, message->identity, NETWORK_HALO2_USER_ID_BITS);
	write_checked(stream, (uint32_t)message->controller_index, NETWORK_HALO2_CONTROLLER_INDEX_BITS);
	network_messages_halo2_player_properties_encode(stream, &message->properties);
	write_number(stream, (uint32_t)message->voice_flags, NETWORK_HALO2_LONG_BITS);
}

static int player_add_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_player_add *message = data;
	int valid;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->slot = (int32_t)read_number(stream, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
	read_buffer(stream, message->identity, NETWORK_HALO2_USER_ID_BITS);
	message->controller_index = (int32_t)read_number(stream, NETWORK_HALO2_CONTROLLER_INDEX_BITS);
	valid = network_messages_halo2_player_properties_decode(stream, &message->properties);
	message->voice_flags = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	return valid && !overflowed(stream) && index_in(message->slot, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE) &&
		index_in(message->controller_index, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE);
}

/* K message_player_refuse_encode (@retail 0xaf3c0), _decode (@retail 0xaf430) */
static void player_refuse_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_player_refuse const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_checked(stream, (uint32_t)message->slot, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
	write_buffer(stream, message->identity, NETWORK_HALO2_USER_ID_BITS);
}

static int player_refuse_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_player_refuse *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->slot = (int32_t)read_number(stream, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
	read_buffer(stream, message->identity, NETWORK_HALO2_USER_ID_BITS);
	return !overflowed(stream) && index_in(message->slot, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE);
}

/* K message_player_remove_encode (@retail 0xaf490), _decode (@retail 0xaf4f0) */
static void player_remove_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_player_remove const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_checked(stream, (uint32_t)message->slot, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
}

static int player_remove_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_player_remove *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->slot = (int32_t)read_number(stream, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
	return !overflowed(stream) && index_in(message->slot, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE);
}

/* K message_player_properties_encode (@retail 0xaf540), _decode (@retail 0xaf5f0) */
static void player_properties_message_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_player_properties_message const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	write_checked(stream, (uint32_t)message->slot, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
	write_checked(stream, (uint32_t)message->controller_index, NETWORK_HALO2_CONTROLLER_INDEX_BITS);
	network_messages_halo2_player_properties_encode(stream, &message->properties);
	write_number(stream, (uint32_t)message->voice_flags, NETWORK_HALO2_LONG_BITS);
}

static int player_properties_message_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_player_properties_message *message = data;
	int valid;

	(void)size;
	read_buffer(stream, &message->session_id, NETWORK_HALO2_SESSION_ID_BITS);
	message->slot = (int32_t)read_number(stream, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
	message->controller_index = (int32_t)read_number(stream, NETWORK_HALO2_CONTROLLER_INDEX_BITS);
	valid = network_messages_halo2_player_properties_decode(stream, &message->properties);
	message->voice_flags = (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS);
	return valid && !overflowed(stream) && index_in(message->slot, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE) &&
		index_in(message->controller_index, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE);
}

/* ---------- views and the test (K simulation_message_codecs.cpp) */

/* K message_view_establishment_encode (@retail 0xb2440), _decode (@retail 0xb24e0) */
static void view_establishment_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_view_establishment const *message = data;

	(void)size;
	write_checked(stream, (uint32_t)message->state, NETWORK_HALO2_VIEW_STATE_BITS);
	write_bit(stream, message->id != NONE);
	if (message->id != NONE)
		write_number(stream, (uint32_t)message->id, NETWORK_HALO2_LONG_BITS);
}

static int view_establishment_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_view_establishment *message = data;

	(void)size;
	message->state = (int32_t)read_number(stream, NETWORK_HALO2_VIEW_STATE_BITS);
	message->id = read_flag(stream) ? (int32_t)read_number(stream, NETWORK_HALO2_LONG_BITS) : NONE;
	return !overflowed(stream) && index_in(message->state, NETWORK_HALO2_VIEW_STATE_COUNT) &&
		(message->id == NONE || message->id >= 0);
}

/* K message_player_acknowledge_encode (@retail 0xb2550), _decode (@retail 0xb2600) */
static void player_acknowledge_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_player_acknowledge const *message = data;
	int32_t i;

	(void)size;
	write_checked(stream, message->player_mask, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION);
	write_checked(stream, message->in_game_mask, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION);
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		if (message->player_mask & (1UL << i))
			write_buffer(stream, message->keys[i], NETWORK_HALO2_PLAYER_KEY_BITS);
	}
}

static int player_acknowledge_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_player_acknowledge *message = data;
	int32_t i;

	(void)size;
	message->player_mask = read_number(stream, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION);
	message->in_game_mask = read_number(stream, NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION);
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		if (message->player_mask & (1UL << i))
			read_buffer(stream, message->keys[i], NETWORK_HALO2_PLAYER_KEY_BITS);
	}
	return !overflowed(stream) && (message->in_game_mask & ~message->player_mask) == 0;
}

/* K message_test_encode (@retail 0xb2d10), _decode (@retail 0xb2da0) */
static void test_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_test const *message = data;

	(void)size;
	write_bit(stream, message->test_bit);
	write_checked(stream, (uint32_t)message->test_number, NETWORK_HALO2_TEST_NUMBER_BITS);
}

static int test_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_test *message = data;

	(void)size;
	message->test_bit = (unsigned char)read_flag(stream);
	message->test_number = (int32_t)read_number(stream, NETWORK_HALO2_TEST_NUMBER_BITS);
	return !overflowed(stream);
}

/* ---------- the table */

void network_messages_halo2_define(
	struct network_halo2_message_table *table,
	int32_t type,
	char const *name,
	int32_t flags,
	int32_t minimum_size,
	int32_t maximum_size,
	network_halo2_message_encode encode,
	network_halo2_message_decode decode)
{
	struct network_halo2_message_type *definition = &table->types[type];

	definition->name = name;
	definition->flags = flags;
	definition->minimum_size = minimum_size;
	definition->maximum_size = maximum_size;
	definition->encode = encode;
	definition->decode = decode;
	definition->initialized = 1;
}

#define DEFINE(type, name, record, codec) \
	network_messages_halo2_define(table, _network_halo2_message_##type, name, 0, (int32_t)sizeof(struct record), \
		(int32_t)sizeof(struct record), codec##_encode, codec##_decode)

/* K network_message_types_register_discovery (@retail 0xac800), _connection
(@retail 0xacb10), _join_and_host (@retail 0xadab0), _session_membership
(@retail 0xaf680), _view_establishment (@retail 0xb2680), _test (@retail
0xb2de0), in the Xbox's order, then the session's settings, the broadcast
reply and game-results (network_messages_parameters_halo2.c) and the
synchronous game's (simulation_update_halo2.c) */
void network_messages_halo2_register(
	struct network_halo2_message_table *table)
{
	memset(table, 0, sizeof(*table));
	DEFINE(ping, "ping", network_halo2_echo_request, ping);
	DEFINE(pong, "pong", network_halo2_echo_reply, pong);
	DEFINE(broadcast_search, "broadcast-search", network_halo2_session_query, broadcast_search);
	DEFINE(connect_request, "connect-request", network_halo2_connection_request, connect_request);
	DEFINE(connect_refuse, "connect-refuse", network_halo2_connection_refusal, connect_refuse);
	DEFINE(connect_establish, "connect-establish", network_halo2_connection_established, connect_establish);
	DEFINE(connect_closed, "connect-closed", network_halo2_connect_closed, connect_closed);
	DEFINE(join_request, "join-request", network_halo2_joining_request, join_request);
	DEFINE(join_abort, "join-abort", network_halo2_join_abort, join_abort);
	DEFINE(join_refuse, "join-refuse", network_halo2_join_refusal, join_refuse);
	DEFINE(leave_session, "leave-session", network_halo2_session_id, session_id);
	DEFINE(leave_acknowledge, "leave-acknowledge", network_halo2_session_id, session_id);
	DEFINE(session_disband, "session-disband", network_halo2_session_id, session_id);
	DEFINE(session_boot, "session-boot", network_halo2_session_id, session_id);
	DEFINE(host_handoff, "host-handoff", network_halo2_handoff, handoff);
	DEFINE(peer_handoff, "peer-handoff", network_halo2_handoff, handoff);
	DEFINE(host_transition, "host-transition", network_halo2_session_id, session_id);
	DEFINE(host_reestablish, "host-reestablish", network_halo2_session_id, session_id);
	DEFINE(host_decline, "host-decline", network_halo2_host_decline, host_decline);
	DEFINE(peer_reestablish, "peer-reestablish", network_halo2_session_id, session_id);
	DEFINE(peer_establish, "peer-establish", network_halo2_session_id, session_id);
	DEFINE(election, "election", network_halo2_election, election);
	DEFINE(election_refuse, "election-refuse", network_halo2_election_refuse, election_refuse);
	DEFINE(time_synchronize, "time-synchronize", network_halo2_time_synchronize, time_synchronize);
	DEFINE(membership_update, "membership-update", network_halo2_membership_update, membership_update);
	DEFINE(peer_properties, "peer-properties", network_halo2_peer_properties, peer_properties);
	DEFINE(delegate_leader, "delegate-leadership", network_halo2_peer_identity, peer_identity);
	DEFINE(boot_machine, "boot-machine", network_halo2_peer_identity, peer_identity);
	DEFINE(player_add, "player-add", network_halo2_player_add, player_add);
	DEFINE(player_refuse, "player-refuse", network_halo2_player_refuse, player_refuse);
	DEFINE(player_remove, "player-remove", network_halo2_player_remove, player_remove);
	DEFINE(player_properties, "player-properties", network_halo2_player_properties_message, player_properties_message);
	DEFINE(view_establishment, "view-establishment", network_halo2_view_establishment, view_establishment);
	DEFINE(player_acknowledge, "player-acknowledge", network_halo2_player_acknowledge, player_acknowledge);
	DEFINE(test, "test", network_halo2_test, test);
	network_messages_halo2_register_parameters(table);
	simulation_halo2_register_messages(table);
}

void network_messages_halo2_set_clocks(
	struct network_halo2_message_clocks const *clocks)
{
	memset(&message_clocks, 0, sizeof(message_clocks));
	if (clocks)
		message_clocks = *clocks;
}

#endif
