/*
LINK_CONNECTION_HALO2.C

Halo 2's connections (link_connection_halo2.h): Kirk's link_connection.cpp
in C, function for function, with the link's routes and connection
packets (link_endpoints_and_routes.cpp, link_entries.cpp), the
connection's own client (simulation_entity_table.cpp) and the handshake's
answers (session_message_dispatch.cpp).

A connection's packet, on the wire: each client's part in the clients'
order (the acknowledgement stream, the message stream, the own client's
bit, then a view's client once it is established), then a bit for
"padding follows" (with 14 bits of its length and the zero bits), in
whole bytes, rounded up to eight.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "link_connection_halo2.h"

#include <math.h>
#include <string.h>

#ifndef NONE
#define NONE -1
#endif

#define k_invalid_connection_flags 0xffffff00U
#define k_callback_client_flag 0x80000000U
#define k_client_index_mask 0x7fffffff

enum
{
	k_padding_count_bits = 14,
	k_connection_client_limit = NETWORK_HALO2_CONNECTION_HANDLER_CAPACITY + NETWORK_HALO2_CONNECTION_CALLBACK_HANDLER_CAPACITY,
	k_all_connection_clients = 0,
	k_link_payload_alignment = 8, /* K k_link_payload_alignment */
	k_link_byte_alignment = 1,
	k_decoded_message_bytes = 0x10000,
};

/* ---------- the pools (K network_memory_initialize's) */

static struct
{
	int running; /* K g_network_subsystems_running */
	int32_t capacity; /* K g_link_connection_capacity */
	struct network_halo2_link *link;
	struct network_halo2_message_gateway *gateway;
	struct network_halo2_message_table const *table;
	network_halo2_connection_dispatch dispatch;
	void *dispatch_context;
	struct network_halo2_link_connection connections[NETWORK_HALO2_MAXIMUM_LINK_CONNECTIONS];
	struct network_halo2_acknowledgement_stream acknowledgement_streams[NETWORK_HALO2_MAXIMUM_LINK_CONNECTIONS];
	struct network_halo2_message_stream message_streams[NETWORK_HALO2_MAXIMUM_LINK_CONNECTIONS];
} pools;

static struct network_halo2_connection_client_methods const own_client_methods;

/* K s_link_connection::s_link_connection (@retail 0x81390) */
static void connection_construct(struct network_halo2_link_connection *connection)
{
	memset(connection, 0, sizeof(*connection));
	connection->acknowledgement_stream_index = NONE;
	connection->message_stream_index = NONE;
	connection->local_sequence = NONE;
	connection->remote_sequence = NONE;
	connection->state = _network_halo2_link_connection_state_free;
	connection->close_reason = _network_halo2_close_reason_none;
	network_halo2_link_connection_reset_timers(connection);
}

int network_halo2_connections_initialize(struct network_halo2_link *link, struct network_halo2_message_gateway *gateway,
	struct network_halo2_message_table const *table, network_halo2_connection_dispatch dispatch, void *dispatch_context)
{
	int32_t i;

	memset(&pools, 0, sizeof(pools));
	pools.link = link;
	pools.gateway = gateway;
	pools.table = table;
	pools.dispatch = dispatch;
	pools.dispatch_context = dispatch_context;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_LINK_CONNECTIONS; i++)
	{
		connection_construct(&pools.connections[i]);
		network_halo2_acknowledgement_stream_construct(&pools.acknowledgement_streams[i]);
		network_halo2_message_stream_construct(&pools.message_streams[i]);
	}
	pools.capacity = NETWORK_HALO2_MAXIMUM_LINK_CONNECTIONS;
	pools.running = 1;
	return 1;
}

void network_halo2_connections_dispose(void)
{
	int32_t i;

	if (!pools.running)
		return;
	for (i = 0; i < pools.capacity; i++)
		if (pools.connections[i].state != _network_halo2_link_connection_state_free)
			network_halo2_link_connection_dispose(&pools.connections[i]);
	pools.running = 0;
}

struct network_halo2_link_connection *network_halo2_link_connection_get(int32_t index)
{
	return &pools.connections[index];
}

struct network_halo2_acknowledgement_stream *network_halo2_acknowledgement_stream_get(int32_t index)
{
	return &pools.acknowledgement_streams[index];
}

struct network_halo2_message_stream *network_halo2_message_stream_get(int32_t index)
{
	return &pools.message_streams[index];
}

static struct network_halo2_acknowledgement_stream *connection_acknowledgement_stream(struct network_halo2_link_connection *connection)
{
	return network_halo2_acknowledgement_stream_get(connection->acknowledgement_stream_index);
}

static struct network_halo2_message_stream *connection_message_stream(struct network_halo2_link_connection *connection)
{
	return network_halo2_message_stream_get(connection->message_stream_index);
}

/* K network_acknowledgement_stream_allocate (@retail 0x820f0) */
static int32_t acknowledgement_stream_allocate(int32_t owner)
{
	int32_t i;

	if (!pools.running || pools.capacity <= 0)
		return NONE;
	for (i = 0; i < pools.capacity; i++)
	{
		struct network_halo2_acknowledgement_stream *stream = &pools.acknowledgement_streams[i];

		if (!stream->active)
		{
			network_halo2_acknowledgement_stream_reset(stream);
			stream->owner = owner;
			stream->active = 1;
			return i;
		}
	}
	return NONE;
}

/* K network_message_stream_allocate (@retail 0x82150) */
static int32_t message_stream_allocate(int32_t owner)
{
	int32_t i;

	if (!pools.running || pools.capacity <= 0)
		return NONE;
	for (i = 0; i < pools.capacity; i++)
	{
		struct network_halo2_message_stream *stream = &pools.message_streams[i];

		if (!stream->active)
		{
			network_halo2_message_stream_reset(stream);
			stream->owner = owner;
			stream->active = 1;
			stream->codec_table = pools.table;
			return i;
		}
	}
	return NONE;
}

/* ---------- flags, closing, timers */

/* K link_connection_flags_valid (@retail 0x880b0) */
int network_halo2_link_connection_flags_valid(uint32_t flags)
{
	int valid = !(flags & k_invalid_connection_flags) &&
		(!(flags & _network_halo2_link_connection_near_end_flag) || !(flags & _network_halo2_link_connection_far_end_flag)) &&
		(!(flags & _network_halo2_link_connection_loopback_first_flag) || !(flags & _network_halo2_link_connection_loopback_second_flag));

	if (flags & _network_halo2_link_connection_unacknowledged_flag)
		valid = valid && !(flags & _network_halo2_link_connection_acknowledgement_stream_flag);
	if (!(flags & _network_halo2_link_connection_acknowledgement_stream_flag))
		valid = valid && !(flags & (_network_halo2_link_connection_message_stream_flag | _network_halo2_link_connection_own_client_flag));
	if (!(flags & _network_halo2_link_connection_message_stream_flag))
		valid = valid && !(flags & _network_halo2_link_connection_own_client_flag);
	return valid;
}

/* K link_connection_close (@retail 0x88650) */
void network_halo2_link_connection_close(struct network_halo2_link_connection *connection, int32_t reason)
{
	if (connection->state == _network_halo2_link_connection_state_established && reason != _network_halo2_close_reason_replaced)
	{
		struct network_halo2_connect_closed message;

		message.sender_sequence = connection->local_sequence;
		message.receiver_sequence = connection->remote_sequence;
		message.reason = reason;
		network_message_gateway_halo2_queue(connection->out_of_band_gateway, &connection->address,
			_network_halo2_message_connect_closed, &message);
	}
	if (connection->callback)
		connection->callback->function(connection->callback->context);
	network_link_halo2_remove_route(connection->packet_link, connection->id);
	connection->previous_address = connection->address;
	connection->state = _network_halo2_link_connection_state_closed;
	connection->close_reason = reason;
	connection->local_sequence = NONE;
	connection->remote_sequence = NONE;
}

/* K link_connection_dispose (@retail 0x886e0) */
void network_halo2_link_connection_dispose(struct network_halo2_link_connection *connection)
{
	if (connection->state > _network_halo2_link_connection_state_closed)
		network_halo2_link_connection_close(connection, _network_halo2_close_reason_disposed);
	connection->owner = NULL;
	if (connection->message_stream_index != NONE)
	{
		struct network_halo2_message_stream *stream = connection_message_stream(connection);

		network_halo2_message_stream_reset(stream);
		stream->active = 0;
		stream->owner = 0;
		connection->message_stream_index = NONE;
	}
	if (connection->acknowledgement_stream_index != NONE)
	{
		struct network_halo2_acknowledgement_stream *stream = connection_acknowledgement_stream(connection);

		stream->active = 0;
		stream->owner = 0;
		connection->acknowledgement_stream_index = NONE;
	}
	connection->state = _network_halo2_link_connection_state_free;
}

/* K link_connection_reset_timers (@retail 0x88d20), link_connection_reset_timer (@retail 0x88d70) */
void network_halo2_link_connection_reset_timers(struct network_halo2_link_connection *connection)
{
	int32_t i;

	for (i = 0; i < NETWORK_HALO2_CONNECTION_TIMER_COUNT; i++)
		connection->timers[i].time = network_halo2_clock_now();
}

void network_halo2_link_connection_reset_timer(struct network_halo2_link_connection *connection, int32_t index)
{
	connection->timers[index].time = network_halo2_clock_now();
}

/* ---------- what is under way (K @retail 0x88fd0 .. 0x89070) */

int32_t network_halo2_link_connection_get_reliable_bytes(struct network_halo2_link_connection *connection)
{
	if (connection->state == _network_halo2_link_connection_state_established &&
		(connection->flags & _network_halo2_link_connection_acknowledgement_stream_flag))
		return connection_acknowledgement_stream(connection)->outstanding_bytes;
	return 0;
}

int32_t network_halo2_link_connection_get_reliable_pending(struct network_halo2_link_connection *connection)
{
	if (connection->state == _network_halo2_link_connection_state_established &&
		(connection->flags & _network_halo2_link_connection_acknowledgement_stream_flag))
	{
		struct network_halo2_acknowledgement_stream *stream = connection_acknowledgement_stream(connection);

		return stream->send_window.newest - stream->last_processed_sequence;
	}
	return 0;
}

int32_t network_halo2_link_connection_get_reliable_window(struct network_halo2_link_connection *connection)
{
	if (connection->state == _network_halo2_link_connection_state_established &&
		(connection->flags & _network_halo2_link_connection_acknowledgement_stream_flag))
	{
		struct network_halo2_acknowledgement_stream *stream = connection_acknowledgement_stream(connection);

		return stream->highest_acknowledged_sequence - stream->send_window.newest + NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE;
	}
	return 0;
}

int32_t network_halo2_link_connection_send_capacity(struct network_halo2_link_connection *connection)
{
	if (connection->state == _network_halo2_link_connection_state_established &&
		(connection->flags & _network_halo2_link_connection_message_stream_flag))
	{
		struct network_halo2_sequence_window const *window = &connection_message_stream(connection)->outgoing_window;

		return (window->last_retired - window->newest + NETWORK_HALO2_STREAM_WINDOW_SIZE) << NETWORK_HALO2_STREAM_FRAGMENT_SIZE_SHIFT;
	}
	return 0;
}

void network_halo2_link_connection_queue_message(struct network_halo2_link_connection *connection, int32_t type, int32_t size,
	void const *message)
{
	if (connection->message_stream_index != NONE)
		network_halo2_message_stream_queue_message(connection_message_stream(connection), type, size, message);
}

/* ---------- the handshake */

/* K link_connection_update_handshake (@retail 0x890b0) */
static void connection_update_handshake(struct network_halo2_link_connection *connection)
{
	if (network_halo2_clock_elapsed(connection->handshake_time) >= connection->config->connect_timeout)
	{
		network_halo2_link_connection_close(connection, _network_halo2_close_reason_connect_timeout);
		return;
	}
	if (network_halo2_clock_elapsed(connection->handshake_next_time) >= 0 &&
		connection->handshake_count < connection->config->retry_count)
	{
		struct network_halo2_connection_request message;

		message.flags = connection->flags;
		message.sequence = (uint32_t)connection->local_sequence;
		network_message_gateway_halo2_queue(connection->out_of_band_gateway, &connection->address,
			_network_halo2_message_connect_request, &message);
		connection->handshake_next_time = network_halo2_clock_now() + connection->config->retry_interval;
	}
}

/* K link_connection_send_acknowledge (@retail 0x89180) */
static void connection_send_acknowledge(struct network_halo2_link_connection *connection, int first_handshake)
{
	struct network_halo2_connection_established message;

	message.sender_sequence = connection->local_sequence;
	message.receiver_sequence = connection->remote_sequence;
	if (connection->flags & _network_halo2_link_connection_message_stream_flag)
	{
		if (first_handshake)
			network_halo2_message_stream_queue_message(connection_message_stream(connection), _network_halo2_message_connect_establish,
				(int32_t)sizeof(message), &message);
	}
	else
		network_message_gateway_halo2_queue(connection->out_of_band_gateway, &connection->address,
			_network_halo2_message_connect_establish, &message);
}

/* K link_connection_establish (@retail 0x88360) */
void network_halo2_link_connection_establish(struct network_halo2_link_connection *connection, int32_t remote_sequence)
{
	int first_handshake = 0;

	if (connection->state == _network_halo2_link_connection_state_connecting)
	{
		connection->state = _network_halo2_link_connection_state_establishing;
		connection->establish_time = network_halo2_clock_now();
		connection->remote_sequence = remote_sequence;
		first_handshake = 1;
		network_halo2_link_connection_reset_timers(connection);
		if (!(connection->flags & _network_halo2_link_connection_message_stream_flag))
			connection->state = _network_halo2_link_connection_state_established;
	}
	connection_send_acknowledge(connection, first_handshake);
}

/* ---------- the clients */

/* K s_connection_client_iterator */
struct client_iterator
{
	uint32_t required_flags;
	int32_t index;
	int32_t absolute_index;
	struct network_halo2_connection_handler const *handler;
};

static void client_iterator_new(struct client_iterator *iterator, uint32_t required_flags)
{
	iterator->required_flags = required_flags;
	iterator->index = NONE;
	iterator->absolute_index = NONE;
	iterator->handler = NULL;
}

/* K link_connection_next_client (@retail 0x891e0): the connection's own
handlers, then the view's; absolute_index counts across both */
static int connection_next_client(struct network_halo2_link_connection *connection, struct client_iterator *iterator)
{
	int32_t index = iterator->index, absolute_index = iterator->absolute_index;
	struct network_halo2_connection_handler const *handler;

	do
	{
		int advanced = 0;

		handler = NULL;
		if (index == NONE)
		{
			index = 0;
			absolute_index = 0;
			advanced = 1;
		}
		if (!((uint32_t)index & k_callback_client_flag))
		{
			int32_t local_index = index & k_client_index_mask;

			if (!advanced)
			{
				local_index++;
				advanced = 1;
				index = local_index & k_client_index_mask;
				absolute_index = local_index;
			}
			if (local_index >= 0 && local_index < connection->handler_count)
				handler = &connection->handlers[local_index];
			else
			{
				absolute_index = connection->handler_count;
				index = (int32_t)k_callback_client_flag;
				advanced = 1;
			}
		}
		if (!handler && ((uint32_t)index & k_callback_client_flag))
		{
			struct network_halo2_connection_handler const *handlers = NULL;
			int32_t count = 0, local_index = index & k_client_index_mask;

			if (!advanced)
			{
				absolute_index = connection->handler_count;
				local_index++;
				index = (int32_t)((uint32_t)local_index | k_callback_client_flag);
				absolute_index += local_index;
			}
			if (connection->callback)
			{
				handlers = connection->callback->handlers;
				count = connection->callback->handler_count;
			}
			if (local_index >= 0 && local_index < count)
				handler = &handlers[local_index];
			else
			{
				index = NONE;
				absolute_index = NONE;
			}
		}
	} while (index != NONE && (handler->client_flags & iterator->required_flags) != iterator->required_flags);
	iterator->index = index;
	iterator->absolute_index = absolute_index;
	iterator->handler = index == NONE ? NULL : handler;
	return index != NONE;
}

static uint32_t connection_required_flags(struct network_halo2_link_connection const *connection)
{
	return connection->callback && connection->callback->is_established ? k_all_connection_clients :
		_network_halo2_connection_client_packets_flag;
}

/* K link_connection_update_acknowledgement_stream (@retail 0x88db0) */
static void connection_update_acknowledgement_stream(struct network_halo2_link_connection *connection)
{
	struct network_halo2_acknowledgement_stream *stream;
	int32_t event, packet_sequence, size, elapsed_time, retired_event, retired_sequence;

	if (!(connection->flags & _network_halo2_link_connection_acknowledgement_stream_flag))
		return;
	stream = connection_acknowledgement_stream(connection);
	while (network_halo2_acknowledgement_stream_retire_oldest(stream, 0, &retired_event, &retired_sequence))
		;
	for (event = network_halo2_acknowledgement_stream_get_next_event(stream, &packet_sequence, &size, &elapsed_time);
		event != _network_halo2_packet_event_none;
		event = network_halo2_acknowledgement_stream_get_next_event(stream, &packet_sequence, &size, &elapsed_time))
	{
		struct client_iterator iterator;

		if (event == _network_halo2_packet_event_delivered_early || event == _network_halo2_packet_event_delivered)
		{
			connection->timers[_network_halo2_connection_timer_acknowledged].time = network_halo2_clock_now();
			if (connection->state == _network_halo2_link_connection_state_establishing)
				connection->state = _network_halo2_link_connection_state_established;
			if (connection->owner && connection->owner->packet_acknowledged)
				connection->owner->packet_acknowledged(connection->owner->context, connection->id, size, elapsed_time);
		}
		if (event == _network_halo2_packet_event_delivered_early)
		{
			client_iterator_new(&iterator, _network_halo2_connection_client_delivered_flag);
			while (connection_next_client(connection, &iterator))
				iterator.handler->methods->packet_delivered(iterator.handler->client, packet_sequence);
		}
		else if (event == _network_halo2_packet_event_delivered || event == _network_halo2_packet_event_early_turn ||
			event == _network_halo2_packet_event_lost)
		{
			int delivered = event != _network_halo2_packet_event_lost;

			client_iterator_new(&iterator, _network_halo2_connection_client_retired_flag);
			while (connection_next_client(connection, &iterator))
				iterator.handler->methods->packet_retired(iterator.handler->client, packet_sequence, delivered);
			if (connection->owner && connection->owner->packet_retired)
			{
				int late = 1;

				if (delivered)
				{
					int32_t scaled_limit = (int32_t)lrintf((float)stream->round_trip_minimum *
						network_halo2_stream_configuration.late_message_rtt_multiplier);
					int32_t late_threshold = stream->round_trip_minimum + network_halo2_stream_configuration.late_message_padding_time;

					if (scaled_limit > late_threshold)
						late_threshold = scaled_limit;
					late = elapsed_time >= late_threshold;
				}
				connection->owner->packet_retired(connection->owner->context, connection->id, delivered, late);
			}
		}
	}
}

static void connection_dispatch_message(int32_t connection_index, int32_t type, int32_t size, void const *message);

/* K link_connection_read_packet (@retail 0x88750) */
int network_halo2_link_connection_read_packet(struct network_halo2_link_connection *connection, struct bitstream_halo2 *stream,
	int32_t packet_size, int out_of_band)
{
	static unsigned char message[k_decoded_message_bytes];
	int32_t sequence = NONE, status = _network_halo2_packet_read_done;
	struct client_iterator iterator;
	int result = 0;

	if (!out_of_band)
		bitstream_halo2_begin_reading(stream);
	connection->read_by_all_clients = connection->callback && connection->callback->is_established;
	client_iterator_new(&iterator, connection_required_flags(connection));
	while (connection_next_client(connection, &iterator))
	{
		status = iterator.handler->methods->read_packet(iterator.handler->client, &sequence, stream);
		if (status != _network_halo2_packet_read_done)
			break;
	}
	if (status == _network_halo2_packet_read_done && bitstream_halo2_read_flag(stream))
	{
		unsigned char padding[NETWORK_HALO2_PACKET_PAYLOAD_BYTES];
		int32_t padding_bits = (int32_t)bitstream_halo2_read_number(stream, k_padding_count_bits);

		if (padding_bits > 0 && padding_bits <= (int32_t)sizeof(padding) * 8)
		{
			bitstream_halo2_read_buffer(stream, padding, padding_bits);
			if (bitstream_halo2_has_failed(stream))
				status = _network_halo2_packet_read_malformed;
		}
		else
			status = _network_halo2_packet_read_malformed;
	}
	if (bitstream_halo2_has_failed(stream))
		status = _network_halo2_packet_read_malformed;
	switch (status)
	{
	case _network_halo2_packet_read_discard_rest:
		stream->bit_position = 8 * stream->size_in_bytes;
		/* accepted all the same */
	case _network_halo2_packet_read_done:
		stream->mode = _bitstream_halo2_mode_read;
		result = 1;
		if (!out_of_band)
		{
			network_halo2_link_connection_reset_timer(connection, _network_halo2_connection_timer_packet_received);
			connection_update_acknowledgement_stream(connection);
			if (connection->flags & _network_halo2_link_connection_acknowledgement_stream_flag)
				network_halo2_acknowledgement_stream_mark_received(connection_acknowledgement_stream(connection), sequence);
			if (connection->flags & _network_halo2_link_connection_message_stream_flag)
			{
				int32_t message_type, message_size;

				while (connection->message_stream_index != NONE &&
					network_halo2_message_stream_read_message(connection_message_stream(connection), &message_type, &message_size, message))
					connection_dispatch_message(connection->id, message_type, message_size, message);
			}
		}
		break;
	default:
		break;
	}
	if (connection->owner && connection->owner->packet_arrived && !out_of_band)
		connection->owner->packet_arrived(connection->owner->context, connection->id, packet_size);
	return result;
}

/* K link_next_sequence: a handshake's number, never NONE */
static int32_t link_next_sequence(struct network_halo2_link *link)
{
	int32_t sequence = link->sequence;

	link->sequence = sequence + 1;
	if (link->sequence == NONE)
		link->sequence = 0;
	return sequence;
}

/* K link_connection_connect (@retail 0x88220) */
void network_halo2_link_connection_connect(struct network_halo2_address const *address, struct network_halo2_link_connection *connection,
	int initiator)
{
	int32_t sequence;

	connection->address = *address;
	connection->state = _network_halo2_link_connection_state_connecting;
	connection->initiator = (unsigned char)(initiator != 0);
	if (!network_transport_halo2_address_is_loopback(address))
		connection->flags &= ~(uint32_t)_network_halo2_link_connection_loopback_flags;
	sequence = link_next_sequence(connection->packet_link);
	connection->local_sequence = sequence;
	connection->remote_sequence = NONE;
	if (network_link_halo2_add_route(connection->packet_link, connection->id, sequence, &connection->address))
	{
		if (connection->initiator)
		{
			connection->handshake_time = network_halo2_clock_now();
			connection->handshake_next_time = network_halo2_clock_now();
			connection->handshake_count = 0;
			connection_update_handshake(connection);
		}
		network_halo2_link_connection_reset_timers(connection);
		if (connection->acknowledgement_stream_index != NONE)
			network_halo2_acknowledgement_stream_reset(connection_acknowledgement_stream(connection));
		if (connection->message_stream_index != NONE)
			network_halo2_message_stream_reset(connection_message_stream(connection));
	}
	else
		network_halo2_link_connection_close(connection, _network_halo2_close_reason_no_route);
}

static void connection_add_handler(struct network_halo2_link_connection *connection, uint32_t client_flags, void *client,
	struct network_halo2_connection_client_methods const *methods)
{
	struct network_halo2_connection_handler *handler = &connection->handlers[connection->handler_count++];

	handler->client_flags = client_flags;
	handler->client = client;
	handler->methods = methods;
}

/* K link_connection_initialize (@retail 0x88110) */
static int connection_initialize(struct network_halo2_link_connection *connection, int32_t id, uint32_t flags)
{
	int result = 1;

	connection->state = _network_halo2_link_connection_state_initialized;
	connection->close_reason = _network_halo2_close_reason_none;
	memset(&connection->previous_address, 0, sizeof(connection->previous_address));
	connection->id = id;
	connection->flags = flags;
	connection->packet_link = pools.link;
	connection->out_of_band_gateway = pools.gateway;
	connection->local_sequence = NONE;
	connection->remote_sequence = NONE;
	connection->config = &network_halo2_stream_configuration.connection;
	connection->handler_count = 0;
	memset(connection->handlers, 0, sizeof(connection->handlers));
	connection->callback = NULL;
	connection->owner = NULL;
	if (connection->flags & _network_halo2_link_connection_acknowledgement_stream_flag)
	{
		connection->acknowledgement_stream_index = acknowledgement_stream_allocate(0);
		if (connection->acknowledgement_stream_index == NONE)
			result = 0;
		else
			connection_add_handler(connection,
				_network_halo2_connection_client_packets_flag | _network_halo2_connection_client_can_close_flag |
					_network_halo2_connection_client_priority_flag,
				connection_acknowledgement_stream(connection), &network_halo2_acknowledgement_stream_methods);
	}
	if (result && (connection->flags & _network_halo2_link_connection_message_stream_flag))
	{
		connection->message_stream_index = message_stream_allocate(0);
		if (connection->message_stream_index == NONE)
			result = 0;
		else
			connection_add_handler(connection,
				_network_halo2_connection_client_packets_flag | _network_halo2_connection_client_retired_flag |
					_network_halo2_connection_client_can_close_flag,
				connection_message_stream(connection), &network_halo2_message_stream_methods);
	}
	if (result && (connection->flags & _network_halo2_link_connection_own_client_flag))
		connection_add_handler(connection, _network_halo2_connection_client_packets_flag, connection, &own_client_methods);
	if (!result)
		network_halo2_link_connection_dispose(connection);
	return result;
}

/* K link_connection_allocate (@retail 0x82060): the first free slot only */
int32_t network_halo2_link_connection_allocate(uint32_t flags)
{
	int32_t i;

	if (!pools.running || pools.capacity <= 0)
		return NONE;
	for (i = 0; i < pools.capacity; i++)
	{
		if (pools.connections[i].state == _network_halo2_link_connection_state_free)
			return connection_initialize(&pools.connections[i], i, flags) ? i : NONE;
	}
	return NONE;
}

/* ---------- a packet out */

/* K link_connection_send_packet (@retail 0x88980) */
static void connection_send_packet(int reliable, struct network_halo2_link_connection *connection, struct bitstream_halo2 *stream,
	int pad, int32_t voice_size, void const *voice, int32_t *packet_size, int32_t *stream_size, int32_t *sent_voice_size)
{
	int32_t sequence = NONE, estimated_wire_bytes = 0, aligned_payload_bytes = 0, voice_bytes = 0;
	int client_deferred_data = 0, ready = 1;

	if (reliable)
	{
		sequence = network_halo2_acknowledgement_stream_allocate_sequence(connection_acknowledgement_stream(connection),
			network_halo2_clock_now());
		ready = sequence != NONE;
	}
	if (ready)
	{
		int32_t reserved[k_connection_client_limit], reserved_bits = 0, capacity, size;
		struct client_iterator iterator;
		uint32_t required_flags;

		bitstream_halo2_begin_writing(stream, k_link_payload_alignment);
		capacity = stream->size_in_bytes * 8 - stream->bit_position;
		required_flags = connection_required_flags(connection);
		connection->sent_to_all_clients = required_flags == k_all_connection_clients;
		client_iterator_new(&iterator, required_flags);
		memset(reserved, 0, sizeof(reserved));
		while (connection_next_client(connection, &iterator))
		{
			int32_t bits = iterator.handler->methods->reserve_bits(iterator.handler->client, capacity, capacity - reserved_bits);

			reserved_bits += bits;
			reserved[iterator.absolute_index] = bits;
		}
		reserved_bits++;
		if (reserved_bits > capacity)
			goto done;
		client_iterator_new(&iterator, required_flags);
		while (connection_next_client(connection, &iterator))
		{
			int32_t bits = reserved[iterator.absolute_index];

			reserved_bits -= bits;
			if (iterator.handler->methods->write_packet(iterator.handler->client, sequence, stream, bits, reserved_bits))
				client_deferred_data = 1;
			if (stream->size_in_bytes * 8 - stream->bit_position < reserved_bits)
				goto done;
		}
		if (pad && stream->size_in_bytes * 8 - stream->bit_position > 1 + k_padding_count_bits)
		{
			int32_t bits = stream->size_in_bytes * 8 - stream->bit_position - (1 + k_padding_count_bits);
			unsigned char padding[NETWORK_HALO2_PACKET_PAYLOAD_BYTES];

			bitstream_halo2_write_bit(stream, 1);
			bitstream_halo2_write_number_checked(stream, (uint32_t)bits, k_padding_count_bits);
			memset(padding, 0, (size_t)((bits + 7) / 8));
			bitstream_halo2_write_buffer(stream, padding, bits);
		}
		else
			bitstream_halo2_write_bit(stream, 0);
		size = (stream->bit_position + 7) / 8;
		stream->size_in_bytes = size;
		if (size % stream->byte_alignment)
			stream->size_in_bytes = size + stream->byte_alignment - size % stream->byte_alignment;
		stream->mode = _bitstream_halo2_mode_written;
		network_link_halo2_send_connection_packet(connection->packet_link, connection->id, stream, voice_size, voice, &estimated_wire_bytes);
		if (estimated_wire_bytes > 0)
		{
			aligned_payload_bytes = stream->size_in_bytes;
			voice_bytes = voice_size;
		}
		if (sequence != NONE)
			network_halo2_acknowledgement_stream_set_packet_size(connection_acknowledgement_stream(connection), sequence,
				estimated_wire_bytes);
		if (connection->owner && connection->owner->packet_sent)
			connection->owner->packet_sent(connection->owner->context, connection->id, estimated_wire_bytes, client_deferred_data);
	}
done:
	if (packet_size)
		*packet_size = estimated_wire_bytes;
	if (stream_size)
		*stream_size = aligned_payload_bytes;
	if (sent_voice_size)
		*sent_voice_size = voice_bytes;
}

/* K link_connection_update (@retail 0x883c0) */
void network_halo2_link_connection_update(struct network_halo2_link_connection *connection)
{
	if (connection->state == _network_halo2_link_connection_state_connecting && connection->initiator)
		connection_update_handshake(connection);
	if (connection->state == _network_halo2_link_connection_state_establishing &&
		network_halo2_clock_elapsed(connection->establish_time) > connection->config->establish_timeout)
		network_halo2_link_connection_close(connection, _network_halo2_close_reason_establish_timeout);
	if (connection->state >= _network_halo2_link_connection_state_establishing)
	{
		struct client_iterator iterator;

		client_iterator_new(&iterator, _network_halo2_connection_client_can_close_flag);
		while (connection_next_client(connection, &iterator))
		{
			int32_t reason = _network_halo2_close_reason_none;

			if (iterator.handler->methods->should_close(iterator.handler->client, &reason))
			{
				network_halo2_link_connection_close(connection, reason);
				break;
			}
		}
	}
	if (connection->state >= _network_halo2_link_connection_state_establishing)
	{
		int ordinary = 0, priority = 0, reliable = 0, send_reliable, pad, send;
		int32_t capacity, voice_size;
		unsigned char voice[NETWORK_HALO2_PACKET_VOICE_BYTES];
		struct client_iterator iterator;

		client_iterator_new(&iterator, connection_required_flags(connection));
		while (connection_next_client(connection, &iterator))
		{
			int client_reliable = 0;

			if (iterator.handler->methods->has_data(iterator.handler->client, &client_reliable))
			{
				if (iterator.handler->client_flags & _network_halo2_connection_client_priority_flag)
					priority = 1;
				else
					ordinary = 1;
				if (client_reliable)
					reliable = 1;
			}
		}
		if (!(connection->flags & _network_halo2_link_connection_acknowledgement_stream_flag) && reliable)
			reliable = 0;
		if (connection->owner && connection->owner->build_packet)
			send = connection->owner->build_packet(connection->owner->context, connection->id, ordinary, priority, reliable,
				&send_reliable, &pad, &capacity, &voice_size, (int32_t)sizeof(voice), voice);
		else
		{
			send = ordinary || priority;
			send_reliable = reliable;
			pad = 0;
			capacity = NETWORK_HALO2_PACKET_PAYLOAD_BYTES;
			voice_size = 0;
		}
		if (send)
		{
			unsigned char payload[NETWORK_HALO2_PACKET_PAYLOAD_BYTES];
			struct bitstream_halo2 stream;
			int32_t packet_size, stream_size, sent_voice_size;

			bitstream_halo2_set_buffer(&stream, payload, capacity);
			stream.byte_alignment = k_link_byte_alignment;
			connection_send_packet(send_reliable, connection, &stream, pad, voice_size, voice_size > 0 ? voice : NULL, &packet_size,
				&stream_size, &sent_voice_size);
			network_halo2_link_connection_reset_timer(connection, _network_halo2_connection_timer_packet_sent);
			if (send_reliable)
				network_halo2_link_connection_reset_timer(connection, _network_halo2_connection_timer_reliable_sent);
			if (voice_size > 0)
				network_halo2_link_connection_reset_timer(connection, _network_halo2_connection_timer_voice_sent);
		}
	}
	if (connection->state >= _network_halo2_link_connection_state_establishing)
		connection_update_acknowledgement_stream(connection);
}

/* ---------- the connection's own client (K c_link_connection_own_client,
simulation_entity_table.cpp) */

static int own_client_should_close(void *client, int32_t *reason)
{
	(void)client;
	(void)reason;
	return 0;
}

static int own_client_has_data(void *client, int *reliable)
{
	(void)client;
	(void)reliable;
	return 0;
}

static int32_t own_client_reserve_bits(void *client, int32_t capacity, int32_t available)
{
	(void)client;
	(void)capacity;
	(void)available;
	return 1;
}

/* K c_link_connection_own_client::write_packet (@retail 0x89340) */
static int own_client_write_packet(void *client, int32_t sequence, struct bitstream_halo2 *stream, int32_t bits, int32_t remaining)
{
	struct network_halo2_link_connection const *connection = client;

	(void)sequence;
	(void)bits;
	(void)remaining;
	bitstream_halo2_write_bit(stream, connection->sent_to_all_clients);
	return 0;
}

/* K c_link_connection_own_client::read_packet (@retail 0x89390) */
static int32_t own_client_read_packet(void *client, int32_t *sequence, struct bitstream_halo2 *stream)
{
	struct network_halo2_link_connection const *connection = client;

	(void)sequence;
	if (bitstream_halo2_read_flag(stream) != (connection->read_by_all_clients != 0))
		return _network_halo2_packet_read_discard_rest;
	return _network_halo2_packet_read_done;
}

static void own_client_packet_delivered(void *client, int32_t sequence)
{
	(void)client;
	(void)sequence;
}

static void own_client_packet_retired(void *client, int32_t sequence, int delivered)
{
	(void)client;
	(void)sequence;
	(void)delivered;
}

static struct network_halo2_connection_client_methods const own_client_methods =
{
	own_client_should_close,
	own_client_has_data,
	own_client_reserve_bits,
	own_client_write_packet,
	own_client_read_packet,
	own_client_packet_delivered,
	own_client_packet_retired,
};

/* ---------- the handshake's answers (K session_message_dispatch.cpp) */

/* K link_connection_get_address (@retail 0x75930) */
static int connection_get_address(struct network_halo2_link_connection const *connection, struct network_halo2_address *address)
{
	if (connection->state == _network_halo2_link_connection_state_free ||
		connection->state == _network_halo2_link_connection_state_initialized)
		return 0;
	*address = connection->address;
	return 1;
}

/* K network_message_handle_connect_refuse (@retail 0x94ae0) */
void network_halo2_connection_handle_refuse(int32_t connection_index, struct network_halo2_connection_refusal const *message)
{
	struct network_halo2_link_connection *connection = network_halo2_link_connection_get(connection_index);

	if (connection->state > _network_halo2_link_connection_state_closed &&
		connection->state != _network_halo2_link_connection_state_established &&
		connection->local_sequence == message->receiver_sequence)
	{
		switch (message->reason)
		{
		case _network_halo2_connect_refusal_close_0:
		case _network_halo2_connect_refusal_invalid_request:
		case _network_halo2_connect_refusal_close_2:
		case _network_halo2_connect_refusal_close_5:
		case _network_halo2_connect_refusal_close_6:
			network_halo2_link_connection_close(connection, _network_halo2_close_reason_refused);
			break;
		default:
			break;
		}
	}
}

/* K network_message_handle_connect_establish (@retail 0x94b40) */
void network_halo2_connection_handle_establish(int32_t connection_index, struct network_halo2_connection_established const *message)
{
	struct network_halo2_link_connection *connection = network_halo2_link_connection_get(connection_index);

	if (connection->state > _network_halo2_link_connection_state_closed && connection->local_sequence == message->receiver_sequence)
	{
		if (connection->state >= _network_halo2_link_connection_state_establishing && connection->remote_sequence != message->sender_sequence)
		{
			struct network_halo2_address address;

			connection_get_address(connection, &address);
			network_halo2_link_connection_close(connection, _network_halo2_close_reason_replaced);
			network_halo2_link_connection_connect(&address, connection, 0);
		}
		network_halo2_link_connection_establish(connection, message->sender_sequence);
	}
}

/* K network_message_handle_connect_closed (@retail 0x94bb0) */
void network_halo2_connection_handle_closed(int32_t connection_index, struct network_halo2_connect_closed const *message)
{
	struct network_halo2_link_connection *connection = network_halo2_link_connection_get(connection_index);

	if (connection->state > _network_halo2_link_connection_state_closed && connection->local_sequence == message->receiver_sequence)
		network_halo2_link_connection_close(connection, _network_halo2_close_reason_closed_by_peer);
}

/* K c_session_message_dispatcher::dispatch_connection_message (@retail
0x93aa0): the handshake's answer here, the rest to the session */
static void connection_dispatch_message(int32_t connection_index, int32_t type, int32_t size, void const *message)
{
	if (type == _network_halo2_message_connect_establish)
	{
		network_halo2_connection_handle_establish(connection_index, message);
		return;
	}
	if (pools.dispatch)
		pools.dispatch(pools.dispatch_context, connection_index, type, size, message);
}

int network_halo2_connection_dispatch_out_of_band(struct network_halo2_link *link, struct network_halo2_address const *address,
	int32_t type, void const *message)
{
	int32_t connection_index;

	switch (type)
	{
	case _network_halo2_message_connect_refuse:
	case _network_halo2_message_connect_establish:
	case _network_halo2_message_connect_closed:
		break;
	default:
		return 0;
	}
	connection_index = network_link_halo2_find_connection(link, _network_halo2_link_endpoint_connection, address);
	if (connection_index == NONE)
		return 1;
	if (type == _network_halo2_message_connect_refuse)
		network_halo2_connection_handle_refuse(connection_index, message);
	else if (type == _network_halo2_message_connect_establish)
		network_halo2_connection_handle_establish(connection_index, message);
	else
		network_halo2_connection_handle_closed(connection_index, message);
	return 1;
}

/* ---------- the routes (K link_endpoints_and_routes.cpp, link_entries.cpp) */

/* K link_address_match: the same length and bytes; the port left out */
static int link_address_match(struct network_halo2_address const *first, struct network_halo2_address const *second)
{
	int16_t length = first->address_length > second->address_length ? second->address_length : first->address_length;

	return first->address_length > 0 && first->address_length == second->address_length && memcmp(first, second, (size_t)length) == 0;
}

/* K network_link_find_route (@retail 0x92e50) */
int32_t network_link_halo2_find_route(struct network_halo2_link *link, int32_t endpoint_index, struct network_halo2_address const *address)
{
	int32_t i;

	for (i = 0; i < link->route_count; i++)
	{
		struct network_halo2_link_route *route = &link->routes[i];

		if (link_address_match(address, &route->address))
		{
			struct network_halo2_link_connection *connection = network_halo2_link_connection_get(route->connection_index);
			int found;

			switch (endpoint_index)
			{
			case _network_halo2_link_endpoint_loopback_first:
				found = connection->state > _network_halo2_link_connection_state_closed &&
					(connection->flags & _network_halo2_link_connection_loopback_second_flag);
				break;
			case _network_halo2_link_endpoint_loopback_second:
				found = connection->state > _network_halo2_link_connection_state_closed &&
					(connection->flags & _network_halo2_link_connection_loopback_first_flag);
				break;
			default:
				found = 1;
				break;
			}
			if (found)
				return i;
		}
	}
	return NONE;
}

/* K network_link_find_connection (@retail 0x92ef0) */
int32_t network_link_halo2_find_connection(struct network_halo2_link *link, int32_t endpoint_index,
	struct network_halo2_address const *address)
{
	int32_t index = network_link_halo2_find_route(link, endpoint_index, address);

	return index != NONE ? link->routes[index].connection_index : NONE;
}

/* K network_link_add_route (@retail 0x92d10) */
int network_link_halo2_add_route(struct network_halo2_link *link, int32_t connection_index, int32_t local_sequence,
	struct network_halo2_address const *address)
{
	struct network_halo2_link_connection *connection = network_halo2_link_connection_get(connection_index);
	int32_t existing;
	int result = 1;

	if (connection->state > _network_halo2_link_connection_state_closed && (connection->flags & _network_halo2_link_connection_loopback_second_flag))
		existing = network_link_halo2_find_connection(link, _network_halo2_link_endpoint_loopback_first, address);
	else if (connection->state > _network_halo2_link_connection_state_closed &&
		(connection->flags & _network_halo2_link_connection_loopback_first_flag))
		existing = network_link_halo2_find_connection(link, _network_halo2_link_endpoint_loopback_second, address);
	else
		existing = network_link_halo2_find_connection(link, _network_halo2_link_endpoint_connection, address);
	if (existing != connection_index)
	{
		if (existing != NONE)
		{
			if (connection->local_sequence - network_halo2_link_connection_get(existing)->local_sequence == 0)
				result = 0;
			else
				network_halo2_link_connection_dispose(network_halo2_link_connection_get(existing));
		}
		if (result)
		{
			if (link->route_count < NETWORK_HALO2_LINK_ROUTE_CAPACITY)
			{
				struct network_halo2_link_route *route = &link->routes[link->route_count++];

				route->connection_index = connection_index;
				route->local_sequence = local_sequence;
				route->host_unreachable = 0;
				route->address = *address;
			}
			else
				result = 0;
		}
	}
	return result;
}

/* K network_link_remove_route (@retail 0x92e00) */
int network_link_halo2_remove_route(struct network_halo2_link *link, int32_t connection_index)
{
	int32_t index;

	for (index = 0; index < link->route_count; index++)
	{
		if (link->routes[index].connection_index == connection_index)
		{
			link->route_count--;
			if (index < link->route_count)
				link->routes[index] = link->routes[link->route_count];
			return 1;
		}
	}
	return 0;
}

/* K network_link_close_connections (@retail 0x92f10) */
void network_link_halo2_close_connections(struct network_halo2_link *link)
{
	int32_t i;

	for (i = 0; i < link->route_count; i++)
		network_halo2_link_connection_close(network_halo2_link_connection_get(link->routes[i].connection_index),
			_network_halo2_close_reason_link_closed);
	link->route_count = 0;
}

/* K network_link_update_connections (@retail 0x93090) */
void network_link_halo2_update_connections(struct network_halo2_link *link)
{
	int32_t i;

	for (i = 0; i < link->route_count; i++)
	{
		struct network_halo2_link_route *route = &link->routes[i];
		struct network_halo2_link_connection *connection = network_halo2_link_connection_get(route->connection_index);

		network_halo2_link_connection_update(connection);
		if (route->host_unreachable)
		{
			if (connection->state > _network_halo2_link_connection_state_closed)
				network_halo2_link_connection_close(connection, _network_halo2_close_reason_host_unreachable);
			route->host_unreachable = 0;
		}
	}
}

/* K network_link_send_connection_packet (@retail 0x931a0) */
void network_link_halo2_send_connection_packet(struct network_halo2_link *link, int32_t connection_index,
	struct bitstream_halo2 const *stream, int32_t voice_size, void const *voice, int32_t *size_out)
{
	static struct network_halo2_link_packet packet;
	struct network_halo2_link_connection *connection = network_halo2_link_connection_get(connection_index);
	int32_t result = 0;

	memset(&packet, 0, sizeof(packet));
	if (connection->state != _network_halo2_link_connection_state_free && connection->state != _network_halo2_link_connection_state_initialized)
	{
		packet.address = connection->address;
		if (network_transport_halo2_address_is_loopback(&packet.address))
		{
			if (connection->state > _network_halo2_link_connection_state_closed &&
				(connection->flags & _network_halo2_link_connection_loopback_first_flag))
				packet.endpoint_index = _network_halo2_link_endpoint_loopback_first;
			else if (connection->state > _network_halo2_link_connection_state_closed &&
				(connection->flags & _network_halo2_link_connection_loopback_second_flag))
				packet.endpoint_index = _network_halo2_link_endpoint_loopback_second;
			else
				goto done;
		}
		else
			packet.endpoint_index = _network_halo2_link_endpoint_connection;
		if (stream)
		{
			packet.payload_size = stream->size_in_bytes;
			if (stream->size_in_bytes > (int32_t)sizeof(packet.payload))
				goto done;
			memcpy(packet.payload, stream->data, (size_t)stream->size_in_bytes);
		}
		if (voice_size > 0)
		{
			packet.voice_size = voice_size;
			if (voice_size > (int32_t)sizeof(packet.voice))
				goto done;
			memcpy(packet.voice, voice, (size_t)voice_size);
		}
		result = network_link_halo2_send_packet(link, &packet);
	}
done:
	if (size_out)
		*size_out = result;
}

#endif
