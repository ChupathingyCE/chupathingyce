/*
NETWORK_LINK_HALO2.C

Halo 2's packet link and message gateway (network_link_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/network/
link_endpoints_and_routes.cpp, out_of_band_packets.cpp. The link's
connections, routes and traffic statistics come over with the channels
(link_connection.cpp); until then a connection packet that arrives has no
route and is dropped, as the Xbox drops one from an unknown address.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "link_connection_halo2.h"

#include <string.h>

#ifndef NONE
#define NONE -1
#endif

/* ---------- the link */

/* K network_link_open_endpoint (@retail 0x92ae0): at the port on every
local address (the lab's machine in the lab) */
static int link_open_endpoint(int16_t protocol, uint16_t port, int broadcast, struct network_halo2_endpoint *endpoint)
{
	struct network_halo2_address address;
	int success;

	network_transport_halo2_endpoint_initialize(endpoint, protocol);
	memset(&address, 0, sizeof(address));
	address.address_length = NETWORK_HALO2_IPV4_ADDRESS_LENGTH;
	address.address.ipv4_address = 0;
	address.port = port;
	success = network_transport_halo2_endpoint_open_at_local_address(endpoint, &address) &&
		network_transport_halo2_endpoint_set_nonblocking(endpoint);
	if (broadcast)
		success = success && network_transport_halo2_endpoint_set_broadcast(endpoint, 1);
	if (!success)
		network_transport_halo2_endpoint_close(endpoint);
	return success;
}

void network_link_halo2_close(struct network_halo2_link *link)
{
	int i;

	for (i = 0; i < NETWORK_HALO2_LINK_ENDPOINT_COUNT; i++)
		network_transport_halo2_endpoint_close(&link->endpoints[i]);
	link->open = 0;
}

/* all four open together; only the gateway's can broadcast */
int network_link_halo2_open(struct network_halo2_link *link)
{
	if (link_open_endpoint(_network_halo2_endpoint_vdp, NETWORK_HALO2_CONNECTION_PORT, 0,
			&link->endpoints[_network_halo2_link_endpoint_connection]) &&
		link_open_endpoint(_network_halo2_endpoint_udp, NETWORK_HALO2_MESSAGE_GATEWAY_PORT, 1,
			&link->endpoints[_network_halo2_link_endpoint_out_of_band]) &&
		link_open_endpoint(_network_halo2_endpoint_vdp, NETWORK_HALO2_LOOPBACK_FIRST_PORT, 0,
			&link->endpoints[_network_halo2_link_endpoint_loopback_first]) &&
		link_open_endpoint(_network_halo2_endpoint_vdp, NETWORK_HALO2_LOOPBACK_SECOND_PORT, 0,
			&link->endpoints[_network_halo2_link_endpoint_loopback_second]))
	{
		link->open = 1;
	}
	else
		network_link_halo2_close(link);
	return link->open;
}

/* (the traffic statistics come with the connections) */
int network_link_halo2_initialize(struct network_halo2_link *link)
{
	int i;

	memset(link, 0, sizeof(*link));
	for (i = 0; i < NETWORK_HALO2_LINK_ENDPOINT_COUNT; i++)
		network_transport_halo2_endpoint_initialize(&link->endpoints[i], _network_halo2_endpoint_udp);
	network_link_halo2_open(link);
	link->initialized = 1;
	return 1;
}

/* a connection packet's length word, little-endian as the Xbox stores it */
void network_link_halo2_flatten_packet(struct network_halo2_link_packet const *packet, int32_t *size, unsigned char *buffer)
{
	if (packet->endpoint_index != _network_halo2_link_endpoint_out_of_band)
	{
		buffer[0] = (unsigned char)packet->payload_size;
		buffer[1] = (unsigned char)(packet->payload_size >> 8);
		memcpy(buffer + 2, packet->payload, (size_t)packet->payload_size);
		memcpy(buffer + 2 + packet->payload_size, packet->voice, (size_t)packet->voice_size);
		*size = packet->voice_size + packet->payload_size + 2;
	}
	else
	{
		memcpy(buffer, packet->payload, (size_t)packet->payload_size);
		*size = packet->payload_size;
	}
}

int network_link_halo2_split_packet(int32_t size, unsigned char const *buffer, struct network_halo2_link_packet *packet)
{
	if (packet->endpoint_index != _network_halo2_link_endpoint_out_of_band)
	{
		if (size < 2)
			return 0;
		packet->payload_size = buffer[0] | (buffer[1] << 8);
		packet->voice_size = size - packet->payload_size - 2;
		if (packet->payload_size < 0 || packet->payload_size > (int32_t)sizeof(packet->payload) ||
			packet->voice_size < 0 || packet->voice_size > (int32_t)sizeof(packet->voice))
			return 0;
		memcpy(packet->payload, buffer + 2, (size_t)packet->payload_size);
		memcpy(packet->voice, buffer + packet->payload_size + 2, (size_t)packet->voice_size);
		return 1;
	}
	if (size < 0 || size > (int32_t)sizeof(packet->payload))
		return 0;
	packet->payload_size = size;
	memcpy(packet->payload, buffer, (size_t)size);
	return 1;
}

/* K network_link_send_to (@retail 0x93730): to the endpoint's own port on
the other machine; a host found unreachable marks its route */
static void link_send_to(struct network_halo2_link *link, int32_t endpoint_index, struct network_halo2_address const *address,
	int32_t size, unsigned char const *buffer)
{
	static uint16_t const ports[NETWORK_HALO2_LINK_ENDPOINT_COUNT] = { NETWORK_HALO2_CONNECTION_PORT,
		NETWORK_HALO2_LOOPBACK_FIRST_PORT, NETWORK_HALO2_LOOPBACK_SECOND_PORT, NETWORK_HALO2_MESSAGE_GATEWAY_PORT };
	struct network_halo2_address send_address = *address;

	if (endpoint_index < 0 || endpoint_index >= NETWORK_HALO2_LINK_ENDPOINT_COUNT)
		return;
	send_address.port = ports[endpoint_index];
	if (link->endpoints[endpoint_index].socket != NONE)
	{
		int16_t written = network_transport_halo2_endpoint_send_to(&link->endpoints[endpoint_index], buffer, (int16_t)size, &send_address);

		if (written != size && written == _network_halo2_transport_result_host_unreachable)
		{
			int32_t route_index = network_link_halo2_find_route(link, endpoint_index, address);

			if (route_index != NONE)
				link->routes[route_index].host_unreachable = 1;
		}
	}
}

static int32_t link_packet_size(struct network_halo2_link_packet const *packet);

/* K network_link_send_packet (@retail 0x932f0): nothing empty, nothing
over the packet limit */
int32_t network_link_halo2_send_packet(struct network_halo2_link *link, struct network_halo2_link_packet const *packet)
{
	unsigned char buffer[NETWORK_HALO2_PACKET_BUFFER_BYTES];
	int32_t size;

	network_link_halo2_flatten_packet(packet, &size, buffer);
	if (size <= NETWORK_HALO2_MAXIMUM_PACKET_BYTES && size > 0)
		link_send_to(link, packet->endpoint_index, &packet->address, size, buffer);
	return link_packet_size(packet);
}

/* K network_link_packet_size (@retail 0x936c0) */
static int32_t link_packet_size(struct network_halo2_link_packet const *packet)
{
	int32_t payload_size = packet->payload_size;
	int32_t overhead = packet->endpoint_index != _network_halo2_link_endpoint_out_of_band ? 45 : 44;

	if (payload_size % 8 > 0)
		payload_size += 8 - payload_size % 8;
	return overhead + packet->voice_size + payload_size;
}

void network_link_halo2_send_out_of_band(struct network_halo2_link *link, struct bitstream_halo2 const *stream,
	struct network_halo2_address const *address, int32_t *size_out)
{
	static struct network_halo2_link_packet packet;
	int32_t result = 0;

	memset(&packet, 0, sizeof(packet));
	packet.endpoint_index = _network_halo2_link_endpoint_out_of_band;
	packet.address = *address;
	packet.payload_size = stream->size_in_bytes;
	if (stream->size_in_bytes <= (int32_t)sizeof(packet.payload))
	{
		memcpy(packet.payload, stream->data, (size_t)stream->size_in_bytes);
		result = network_link_halo2_send_packet(link, &packet);
	}
	if (size_out)
		*size_out = result;
}

/* K network_link_receive_packet (@retail 0x933f0): a gateway packet to the
gateway; a connection's to the connection its route names (none: dropped;
voice is not carried yet) */
static void link_receive_packet(struct network_halo2_link *link, struct network_halo2_link_packet const *packet)
{
	struct bitstream_halo2 stream;

	stream.byte_alignment = 1;
	bitstream_halo2_set_buffer(&stream, packet->payload, packet->payload_size);
	if (packet->endpoint_index == _network_halo2_link_endpoint_out_of_band)
	{
		if (link->out_of_band_consumer)
			network_message_gateway_halo2_read_packet(link->out_of_band_consumer, &packet->address, &stream);
	}
	else
	{
		int32_t route_index = network_link_halo2_find_route(link, packet->endpoint_index, &packet->address);

		if (route_index != NONE && link->routes[route_index].connection_index != NONE)
		{
			struct network_halo2_link_connection *connection = network_halo2_link_connection_get(link->routes[route_index].connection_index);

			if (packet->payload_size > 0)
				network_halo2_link_connection_read_packet(connection, &stream, link_packet_size(packet), 0);
			if (packet->voice_size > 0)
				network_halo2_link_connection_reset_timer(connection, _network_halo2_connection_timer_voice_received);
		}
	}
}

/* every packet waiting, the endpoints asked in turn from the first again
after each (K: a whole pass without one ends it) */
void network_link_halo2_receive(struct network_halo2_link *link)
{
	static struct network_halo2_link_packet packet;
	unsigned char buffer[NETWORK_HALO2_PACKET_BUFFER_BYTES];
	int received;

	network_transport_halo2_update(); /* (K transport_update @retail 0x8d7e0 polls the link first: por2's probe port) */
	do
	{
		struct network_halo2_address address;
		int32_t endpoint_index = NONE, size = 0, i;

		received = 0;
		for (i = 0; !received && i < NETWORK_HALO2_LINK_ENDPOINT_COUNT; i++)
		{
			int16_t bytes_read;

			if (link->endpoints[i].socket == NONE)
				continue;
			memset(&address, 0, sizeof(address));
			bytes_read = network_transport_halo2_endpoint_receive_from(&link->endpoints[i], buffer, (int16_t)sizeof(buffer), &address);
			if (bytes_read > 0 && network_transport_halo2_address_is_set(&address))
			{
				size = bytes_read;
				endpoint_index = i;
				received = 1;
			}
		}
		if (received)
		{
			memset(&packet, 0, sizeof(packet));
			packet.endpoint_index = endpoint_index;
			packet.address = address;
			if (network_link_halo2_split_packet(size, buffer, &packet))
				link_receive_packet(link, &packet);
		}
	} while (received);
}

/* ---------- the gateway */

void network_message_gateway_halo2_initialize(struct network_halo2_message_gateway *gateway, struct network_halo2_link *link,
	struct network_halo2_message_table const *codec_table, network_halo2_message_dispatch dispatch, void *dispatch_context)
{
	memset(gateway, 0, sizeof(*gateway));
	gateway->link = link;
	gateway->codec_table = codec_table;
	gateway->dispatch = dispatch;
	gateway->dispatch_context = dispatch_context;
	link->out_of_band_consumer = gateway;
}

/* two addresses the same: the same length above zero and the same bytes
(not the port: the endpoint picks it) */
static int gateway_address_match(struct network_halo2_address const *first, struct network_halo2_address const *second)
{
	int16_t length = first->address_length < second->address_length ? first->address_length : second->address_length;

	return first->address_length > 0 && first->address_length == second->address_length &&
		memcmp(first, second, (size_t)length) == 0;
}

void network_message_gateway_halo2_send_pending(struct network_halo2_message_gateway *gateway)
{
	if (gateway->outgoing_packet_pending)
	{
		bitstream_halo2_write_bit(&gateway->outgoing_packet, 0);
		bitstream_halo2_finish_writing(&gateway->outgoing_packet);
		network_link_halo2_send_out_of_band(gateway->link, &gateway->outgoing_packet, &gateway->outgoing_packet_address, NULL);
		gateway->outgoing_packet_pending = 0;
		gateway->packets_sent++;
	}
}

/* the message added to the address's packet if it fits with the final 0
bit; a change of address sends the old packet first, and a message that
doesn't fit after others sends them and tries a fresh packet */
int network_message_gateway_halo2_queue(struct network_halo2_message_gateway *gateway, struct network_halo2_address const *address,
	int32_t type, void const *message)
{
	if (gateway->outgoing_packet_pending && !gateway_address_match(&gateway->outgoing_packet_address, address))
		network_message_gateway_halo2_send_pending(gateway);
	for (;;)
	{
		struct bitstream_halo2 *stream = &gateway->outgoing_packet;
		int fresh_packet = 0;

		if (!gateway->outgoing_packet_pending)
		{
			bitstream_halo2_set_buffer(stream, gateway->outgoing_packet_storage, NETWORK_HALO2_MAXIMUM_PACKET_BYTES);
			bitstream_halo2_begin_writing(stream, 1);
			gateway->outgoing_packet_address = *address;
			gateway->outgoing_packet_pending = 1;
			fresh_packet = 1;
		}
		bitstream_halo2_save_position(stream);
		bitstream_halo2_write_bit(stream, 1);
		network_messages_halo2_encode(gateway->codec_table, stream, type, message);
		if (stream->bit_position + 1 <= stream->size_in_bytes * 8)
		{
			stream->checkpoint_count--;
			return 1;
		}
		bitstream_halo2_pop_saved_position(stream, 1);
		if (fresh_packet)
			return 0;
		network_message_gateway_halo2_send_pending(gateway);
	}
}

/* each message handed on as it decodes; a packet that starts 'debg', or a
message that doesn't decode, ends it (the messages before are passed on) */
int network_message_gateway_halo2_read_packet(struct network_halo2_message_gateway *gateway,
	struct network_halo2_address const *address, struct bitstream_halo2 *stream)
{
	/* (K's is on the stack: 64 KB, the largest a header's size can say) */
	static uint64_t decoded_message[(1 << 16) / sizeof(uint64_t)];
	int result = 1;

	bitstream_halo2_begin_reading(stream);
	if (bitstream_halo2_has_failed(stream))
	{
		gateway->packets_refused++;
		return 0;
	}
	while (bitstream_halo2_read_flag(stream))
	{
		int32_t type = NONE;

		result = network_messages_halo2_decode(gateway->codec_table, stream, &type, decoded_message, (int32_t)sizeof(decoded_message));
		if (!result)
			break;
		if (gateway->dispatch)
			gateway->dispatch(gateway->dispatch_context, address, type, decoded_message);
	}
	if (result)
	{
		stream->mode = _bitstream_halo2_mode_read;
		gateway->packets_received++;
	}
	else
		gateway->packets_refused++;
	return result;
}

#endif
