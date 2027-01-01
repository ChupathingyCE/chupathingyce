/*
LINK_CONNECTION_HALO2.H

Halo 2's connections (K s_link_connection): one to each other machine,
carrying packets that several clients share: the acknowledgement stream
(it numbers the packets and learns which arrived), the message stream (the
messages, in fragments, sent again when lost, in order), the connection's
own client (one bit: do both ends expect every client in this packet) and,
later, a simulation view's client. A handshake opens a connection: the
first end asks (connect-request through the gateway, again every half
second), the other accepts with its sequence number (connect-establish,
on the connection's message stream), and the connection is established
once a packet of it is acknowledged. The link routes each packet that
comes in to its connection by the address it came from.

The owner (K c_connection_owner, the session observer) decides when a
packet goes and how large it may be; without one a connection sends
whenever a client has data, as Kirk's does.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/network/
link_connection.cpp, link_entries.cpp, link_endpoints_and_routes.cpp (the
routes, the connection packets), session_message_dispatch.cpp (the
handshake's answers), src/network/simulation/simulation_entity_table.cpp
(the connection's own client).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef LINK_CONNECTION_HALO2_H
#define LINK_CONNECTION_HALO2_H

#include "network_link_halo2.h"
#include "network_streams_halo2.h"

enum
{
	NETWORK_HALO2_MAXIMUM_LINK_CONNECTIONS = 15, /* K k_maximum_link_connections */
	NETWORK_HALO2_CONNECTION_HANDLER_CAPACITY = 3,
	NETWORK_HALO2_CONNECTION_CALLBACK_HANDLER_CAPACITY = 4,
};

/* K e_connection_client_flags */
enum
{
	_network_halo2_connection_client_packets_flag = 0x1,
	_network_halo2_connection_client_unused_flag = 0x2,
	_network_halo2_connection_client_delivered_flag = 0x4,
	_network_halo2_connection_client_retired_flag = 0x8,
	_network_halo2_connection_client_can_close_flag = 0x10,
	_network_halo2_connection_client_priority_flag = 0x20,
};

/* K e_link_connection_flags */
enum
{
	_network_halo2_link_connection_near_end_flag = 0x1,
	_network_halo2_link_connection_far_end_flag = 0x2,
	_network_halo2_link_connection_unacknowledged_flag = 0x4,
	_network_halo2_link_connection_acknowledgement_stream_flag = 0x8,
	_network_halo2_link_connection_message_stream_flag = 0x10,
	_network_halo2_link_connection_own_client_flag = 0x20,
	_network_halo2_link_connection_loopback_first_flag = 0x40,
	_network_halo2_link_connection_loopback_second_flag = 0x80,
	_network_halo2_link_connection_loopback_flags = 0xC0,

	/* K k_observer_connection_flags (session_channel_observer.cpp) */
	NETWORK_HALO2_OBSERVER_CONNECTION_FLAGS = 0x8 | 0x10 | 0x20,
};

/* K e_link_connection_state */
enum
{
	_network_halo2_link_connection_state_free,
	_network_halo2_link_connection_state_initialized,
	_network_halo2_link_connection_state_closed,
	_network_halo2_link_connection_state_connecting,
	_network_halo2_link_connection_state_establishing,
	_network_halo2_link_connection_state_established,
};

/* K e_link_connection_close_reason */
enum
{
	_network_halo2_close_reason_none,
	_network_halo2_close_reason_link_closed,
	_network_halo2_close_reason_no_route,
	_network_halo2_close_reason_disposed,
	_network_halo2_close_reason_connect_timeout,
	_network_halo2_close_reason_refused,
	_network_halo2_close_reason_replaced,
	_network_halo2_close_reason_establish_timeout,
	_network_halo2_close_reason_host_unreachable = 9,
	_network_halo2_close_reason_closed_by_peer,
	/* 11, 12: the streams' (network_streams_halo2.h) */
	_network_halo2_close_reason_address_lost = 13,
	_network_halo2_close_reason_channel_unused,
	_network_halo2_close_reason_attempt_failed,
	_network_halo2_close_reason_peer_silent,
	_network_halo2_close_reason_session_request, /* (NETWORK_HALO2_CLOSE_REASON_COUNT: network_messages_halo2.h) */
};

/* K e_link_connection_timer */
enum
{
	_network_halo2_connection_timer_packet_sent,
	_network_halo2_connection_timer_reliable_sent,
	_network_halo2_connection_timer_voice_sent,
	_network_halo2_connection_timer_packet_received,
	_network_halo2_connection_timer_acknowledged,
	_network_halo2_connection_timer_voice_received,
	NETWORK_HALO2_CONNECTION_TIMER_COUNT
};

/* K e_connect_refusal_reason (session_message_dispatch.cpp) */
enum
{
	_network_halo2_connect_refusal_close_0,
	_network_halo2_connect_refusal_invalid_request,
	_network_halo2_connect_refusal_close_2,
	_network_halo2_connect_refusal_unknown_machine,
	_network_halo2_connect_refusal_address_not_ready,
	_network_halo2_connect_refusal_close_5,
	_network_halo2_connect_refusal_close_6,
	_network_halo2_connect_refusal_keep_open_7,
};

/* K c_connection_owner: the observer's side of a connection (sizes in bytes) */
struct network_halo2_connection_owner
{
	void (*packet_sent)(void *owner, int32_t connection_index, int32_t size, int client_deferred_data);
	void (*packet_arrived)(void *owner, int32_t connection_index, int32_t size);
	void (*packet_acknowledged)(void *owner, int32_t connection_index, int32_t size, int32_t delay);
	void (*packet_retired)(void *owner, int32_t connection_index, int delivered, int late);
	int (*build_packet)(void *owner, int32_t connection_index, int ordinary, int priority, int reliable, int *send_reliable,
		int *pad, int32_t *capacity, int32_t *voice_size, int32_t voice_capacity, void *voice_data);
	void *context;
};

/* K s_connection_handler */
struct network_halo2_connection_handler
{
	uint32_t client_flags;
	void *client;
	struct network_halo2_connection_client_methods const *methods;
};

/* K s_connection_callback: a simulation view's close callback and clients */
struct network_halo2_connection_callback
{
	unsigned char initialized;
	void *context;
	void (*function)(void *context);
	int32_t handler_count;
	struct network_halo2_connection_handler handlers[NETWORK_HALO2_CONNECTION_CALLBACK_HANDLER_CAPACITY];
	unsigned char active;
	unsigned char is_established;
};

/* K s_connection_timer (ours: the frame clock's vertical blanks not kept) */
struct network_halo2_connection_timer
{
	int32_t time;
};

/* K s_link_connection */
struct network_halo2_link_connection
{
	struct network_halo2_link *packet_link;
	struct network_halo2_message_gateway *out_of_band_gateway;
	struct network_halo2_connection_config const *config;
	int32_t acknowledgement_stream_index;
	int32_t message_stream_index;
	unsigned char sent_to_all_clients; /* K own_client's view of the connection */
	unsigned char read_by_all_clients;
	int32_t handler_count;
	struct network_halo2_connection_handler handlers[NETWORK_HALO2_CONNECTION_HANDLER_CAPACITY];
	struct network_halo2_connection_callback *callback;
	struct network_halo2_connection_owner const *owner;
	int32_t id;
	uint32_t flags;
	int32_t local_sequence;
	int32_t remote_sequence;
	int32_t state;
	int32_t close_reason;
	struct network_halo2_address previous_address;
	struct network_halo2_address address;
	unsigned char initiator;
	int32_t handshake_time;
	int32_t handshake_next_time;
	int32_t handshake_count;
	int32_t establish_time;
	struct network_halo2_connection_timer timers[NETWORK_HALO2_CONNECTION_TIMER_COUNT];
};

/* a complete message from a connection, for the session (K
c_session_message_dispatcher::dispatch_connection_message, the parts past
the handshake) */
typedef void (*network_halo2_connection_dispatch)(void *context, int32_t connection_index, int32_t type, int32_t size,
	void const *message);

/* (ours) the pools (K network_memory_initialize's: 15 connections and 15
of each stream) and what the connections use: the link, the gateway, the
message table, where complete messages go */
int network_halo2_connections_initialize(struct network_halo2_link *link, struct network_halo2_message_gateway *gateway,
	struct network_halo2_message_table const *table, network_halo2_connection_dispatch dispatch, void *dispatch_context);
void network_halo2_connections_dispose(void);

struct network_halo2_link_connection *network_halo2_link_connection_get(int32_t index);
struct network_halo2_acknowledgement_stream *network_halo2_acknowledgement_stream_get(int32_t index);
struct network_halo2_message_stream *network_halo2_message_stream_get(int32_t index);

/* K link_connection_allocate (@retail 0x82060), link_connection_flags_valid
(@retail 0x880b0), link_connection_close (@retail 0x88650),
link_connection_dispose (@retail 0x886e0), link_connection_connect
(@retail 0x88220), link_connection_establish (@retail 0x88360),
link_connection_update (@retail 0x883c0), link_connection_read_packet
(@retail 0x88750) */
int32_t network_halo2_link_connection_allocate(uint32_t flags);
int network_halo2_link_connection_flags_valid(uint32_t flags);
void network_halo2_link_connection_close(struct network_halo2_link_connection *connection, int32_t reason);
void network_halo2_link_connection_dispose(struct network_halo2_link_connection *connection);
void network_halo2_link_connection_connect(struct network_halo2_address const *address, struct network_halo2_link_connection *connection,
	int initiator);
void network_halo2_link_connection_establish(struct network_halo2_link_connection *connection, int32_t remote_sequence);
void network_halo2_link_connection_update(struct network_halo2_link_connection *connection);
int network_halo2_link_connection_read_packet(struct network_halo2_link_connection *connection, struct bitstream_halo2 *stream,
	int32_t packet_size, int out_of_band);
void network_halo2_link_connection_reset_timers(struct network_halo2_link_connection *connection);
void network_halo2_link_connection_reset_timer(struct network_halo2_link_connection *connection, int32_t index);

/* K link_connection_get_reliable_bytes (@retail 0x88fd0), _pending
(@retail 0x89000), _window (@retail 0x89030), link_connection_send_capacity
(@retail 0x89070) */
int32_t network_halo2_link_connection_get_reliable_bytes(struct network_halo2_link_connection *connection);
int32_t network_halo2_link_connection_get_reliable_pending(struct network_halo2_link_connection *connection);
int32_t network_halo2_link_connection_get_reliable_window(struct network_halo2_link_connection *connection);
int32_t network_halo2_link_connection_send_capacity(struct network_halo2_link_connection *connection);

/* a message on the connection's message stream (K message_stream_queue_message
on the connection's stream) */
void network_halo2_link_connection_queue_message(struct network_halo2_link_connection *connection, int32_t type, int32_t size,
	void const *message);

/* K network_message_handle_connect_refuse (@retail 0x94ae0), _establish
(@retail 0x94b40), _closed (@retail 0x94bb0) */
void network_halo2_connection_handle_refuse(int32_t connection_index, struct network_halo2_connection_refusal const *message);
void network_halo2_connection_handle_establish(int32_t connection_index, struct network_halo2_connection_established const *message);
void network_halo2_connection_handle_closed(int32_t connection_index, struct network_halo2_connect_closed const *message);

/* K c_session_message_dispatcher::dispatch_message_from_address, the
handshake's answers that come through the gateway: true when the type was
one of them */
int network_halo2_connection_dispatch_out_of_band(struct network_halo2_link *link, struct network_halo2_address const *address,
	int32_t type, void const *message);

/* K network_link_add_route (@retail 0x92d10), network_link_remove_route
(@retail 0x92e00), network_link_find_route (@retail 0x92e50),
network_link_find_connection (@retail 0x92ef0), network_link_close_connections
(@retail 0x92f10), network_link_update_connections (@retail 0x93090),
network_link_send_connection_packet (@retail 0x931a0) */
int network_link_halo2_add_route(struct network_halo2_link *link, int32_t connection_index, int32_t local_sequence,
	struct network_halo2_address const *address);
int network_link_halo2_remove_route(struct network_halo2_link *link, int32_t connection_index);
int32_t network_link_halo2_find_route(struct network_halo2_link *link, int32_t endpoint_index, struct network_halo2_address const *address);
int32_t network_link_halo2_find_connection(struct network_halo2_link *link, int32_t endpoint_index,
	struct network_halo2_address const *address);
void network_link_halo2_close_connections(struct network_halo2_link *link);
void network_link_halo2_update_connections(struct network_halo2_link *link);
void network_link_halo2_send_connection_packet(struct network_halo2_link *link, int32_t connection_index,
	struct bitstream_halo2 const *stream, int32_t voice_size, void const *voice, int32_t *size_out);

#endif
