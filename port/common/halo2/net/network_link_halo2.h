/*
NETWORK_LINK_HALO2.H

Halo 2's packet link and message gateway: the link's four endpoints (the
connections' port 1000, the gateway's 1001 that can broadcast, the two
loopback ports 1005 and 1006), its packets' form on the wire (a
connection packet: the payload's 16-bit length, the payload, then voice;
a gateway packet: the payload alone), and the gateway, which gathers the
messages for one address into one packet (a 1 bit before each message, a
0 bit after the last) and takes a packet that arrives apart again.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/network/
link_endpoints_and_routes.cpp, out_of_band_packets.cpp. The routes and
the connection packets are with the connections (link_connection_halo2.h).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef NETWORK_LINK_HALO2_H
#define NETWORK_LINK_HALO2_H

#include "bitstream_halo2.h"
#include "network_messages_halo2.h"
#include "network_transport_halo2.h"

/* K e_link_endpoint */
enum
{
	_network_halo2_link_endpoint_connection,
	_network_halo2_link_endpoint_loopback_first,
	_network_halo2_link_endpoint_loopback_second,
	_network_halo2_link_endpoint_out_of_band,
	NETWORK_HALO2_LINK_ENDPOINT_COUNT
};

enum
{
	NETWORK_HALO2_MAXIMUM_PACKET_BYTES = 1304, /* K k_maximum_packet_bytes */
	NETWORK_HALO2_PACKET_BUFFER_BYTES = 0x1000,
	NETWORK_HALO2_PACKET_PAYLOAD_BYTES = 0x600,
	NETWORK_HALO2_PACKET_VOICE_BYTES = 0x200,
};

/* K s_link_packet */
struct network_halo2_link_packet
{
	int32_t endpoint_index;
	unsigned char unused_flag;
	unsigned char unused_bytes[3];
	struct network_halo2_address address;
	int32_t payload_size;
	unsigned char payload[NETWORK_HALO2_PACKET_PAYLOAD_BYTES];
	int32_t voice_size;
	unsigned char voice[NETWORK_HALO2_PACKET_VOICE_BYTES];
};

/* a decoded message handed on (K c_session_message_dispatch::dispatch_message_from_address) */
typedef void (*network_halo2_message_dispatch)(void *context, struct network_halo2_address const *address,
	int32_t type, void const *message);

/* K s_network_message_gateway */
struct network_halo2_message_gateway
{
	struct network_halo2_link *link;
	struct network_halo2_message_table const *codec_table;
	network_halo2_message_dispatch dispatch;
	void *dispatch_context;
	unsigned char outgoing_packet_pending;
	struct network_halo2_address outgoing_packet_address;
	struct bitstream_halo2 outgoing_packet;
	unsigned char outgoing_packet_storage[NETWORK_HALO2_MAXIMUM_PACKET_BYTES];
	/* (ours) counts for the log */
	int32_t packets_sent;
	int32_t packets_received;
	int32_t packets_refused;
};

enum { NETWORK_HALO2_LINK_ROUTE_CAPACITY = 16 }; /* K k_link_route_capacity */

/* K s_link_route: the packets from one address to their connection */
struct network_halo2_link_route
{
	int32_t connection_index;
	int32_t local_sequence;
	unsigned char host_unreachable;
	struct network_halo2_address address;
};

/* K c_packet_link: the endpoints, the routes, the next handshake's number,
and the gateway as its out-of-band consumer */
struct network_halo2_link
{
	unsigned char initialized;
	unsigned char open;
	int32_t sequence;
	int32_t route_count;
	struct network_halo2_link_route routes[NETWORK_HALO2_LINK_ROUTE_CAPACITY];
	struct network_halo2_endpoint endpoints[NETWORK_HALO2_LINK_ENDPOINT_COUNT];
	struct network_halo2_message_gateway *out_of_band_consumer;
};

/* K network_link_initialize (@retail 0x92a90), network_link_open (@retail 0x92bf0), network_link_close (@retail 0x92c70) */
int network_link_halo2_initialize(struct network_halo2_link *link);
int network_link_halo2_open(struct network_halo2_link *link);
void network_link_halo2_close(struct network_halo2_link *link);
/* K c_packet_link::flatten_link_packet (@retail 0x93590), split_link_packet (@retail 0x93610) */
void network_link_halo2_flatten_packet(struct network_halo2_link_packet const *packet, int32_t *size, unsigned char *buffer);
int network_link_halo2_split_packet(int32_t size, unsigned char const *buffer, struct network_halo2_link_packet *packet);
/* K network_link_send_packet (@retail 0x932f0): the packet's estimated
size on the wire (K network_link_packet_size, @retail 0x936c0) */
int32_t network_link_halo2_send_packet(struct network_halo2_link *link, struct network_halo2_link_packet const *packet);
/* K network_link_send_out_of_band (@retail 0x93100) */
void network_link_halo2_send_out_of_band(struct network_halo2_link *link, struct bitstream_halo2 const *stream,
	struct network_halo2_address const *address, int32_t *size_out);
/* K network_link_receive (@retail 0x92f80) */
void network_link_halo2_receive(struct network_halo2_link *link);

void network_message_gateway_halo2_initialize(struct network_halo2_message_gateway *gateway, struct network_halo2_link *link,
	struct network_halo2_message_table const *codec_table, network_halo2_message_dispatch dispatch, void *dispatch_context);
/* K network_message_out_of_band_queue (@retail 0x7b140) */
int network_message_gateway_halo2_queue(struct network_halo2_message_gateway *gateway, struct network_halo2_address const *address,
	int32_t type, void const *message);
/* K network_message_gateway_send_pending_messages (@retail 0x7b330) */
void network_message_gateway_halo2_send_pending(struct network_halo2_message_gateway *gateway);
/* K s_network_message_gateway::read_packet (@retail 0x7afd0) */
int network_message_gateway_halo2_read_packet(struct network_halo2_message_gateway *gateway,
	struct network_halo2_address const *address, struct bitstream_halo2 *stream);

#endif
