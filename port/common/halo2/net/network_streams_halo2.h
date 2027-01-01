/*
NETWORK_STREAMS_HALO2.H

Halo 2's two streams that share a connection's packets: the
acknowledgement stream numbers the packets, learns which ones arrived and
times the round trip; the message stream cuts messages into fragments of
up to 32 bytes, sends a lost packet's fragments again and puts the
messages back together in order. Both keep windows of sequence numbers in
ring buffers (K s_sequence_window). The connection (link_connection_halo2.h)
calls them through the client interface here, Kirk's c_connection_client
in C: a table of the seven methods beside each client.

Also here: the network clock (K network_clock_now, fixed for the length
of an update so every connection sees the same time) and the tuning that
the streams and the connections read (K s_network_configuration, those
fields, with the Xbox's defaults).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/network/
network_streams.cpp, sequence_window.cpp, network_memory_initialize.cpp
(the streams' windows), network_tuning_defaults.cpp (the defaults),
session_channel_observer.cpp (the clock), src/base/crc.cpp.

These are the machine's own records and never go on the wire; what goes
on the wire is what write_packet writes. What is ours: the fragments'
bytes are kept in their slots in place of the network heap's blocks (so a
fragment never fails for want of memory).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef NETWORK_STREAMS_HALO2_H
#define NETWORK_STREAMS_HALO2_H

#include "bitstream_halo2.h"
#include "network_messages_halo2.h"

enum
{
	NETWORK_HALO2_STREAM_WINDOW_SIZE = 512, /* K k_stream_window_size: fragments in each direction */
	NETWORK_HALO2_STREAM_FRAGMENT_SIZE_SHIFT = 5,
	NETWORK_HALO2_STREAM_FRAGMENT_SIZE = 1 << NETWORK_HALO2_STREAM_FRAGMENT_SIZE_SHIFT,
	NETWORK_HALO2_STREAM_FRAGMENT_BITS = NETWORK_HALO2_STREAM_FRAGMENT_SIZE * 8,
	NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE = 128, /* K k_sent_packet_window_size */
};

/* K e_outgoing_fragment_flags */
enum
{
	_network_halo2_outgoing_fragment_delivered_flag = 0x1,
	_network_halo2_outgoing_fragment_sent_flag = 0x2,
	_network_halo2_outgoing_fragment_queued_flag = 0x4,
	_network_halo2_outgoing_fragment_last_flag = 0x8,
};

/* K e_incoming_fragment_flags */
enum
{
	_network_halo2_incoming_fragment_received_flag = 0x1,
	_network_halo2_incoming_fragment_last_flag = 0x2,
};

/* K e_sent_packet_flags */
enum
{
	_network_halo2_sent_packet_acknowledged_flag = 0x1,
	_network_halo2_sent_packet_reported_early_flag = 0x2,
	_network_halo2_sent_packet_delivered_flag = 0x4,
	_network_halo2_sent_packet_lost_flag = 0x8,
	_network_halo2_sent_packet_processed_flag = 0x10,
};

/* K e_packet_event */
enum
{
	_network_halo2_packet_event_none,
	_network_halo2_packet_event_delivered,
	_network_halo2_packet_event_early_turn,
	_network_halo2_packet_event_lost,
	_network_halo2_packet_event_delivered_early,
	_network_halo2_packet_event_found_after_loss,
	_network_halo2_packet_event_forgotten,
};

/* K e_packet_read_result */
enum
{
	_network_halo2_packet_read_done,
	_network_halo2_packet_read_discard_rest,
	_network_halo2_packet_read_rejected,
	_network_halo2_packet_read_malformed,
};

/* K e_link_connection_close_reason, the two the streams give */
enum
{
	_network_halo2_close_reason_acknowledgement_error = 11,
	_network_halo2_close_reason_message_error = 12,
};

/* K s_sequence_window */
struct network_halo2_sequence_window
{
	unsigned char valid;
	int32_t capacity;
	int32_t newest;
	int32_t last_retired;
	int32_t size;
	int32_t head;
	int32_t count;
};

/* K s_outgoing_fragment (ours: the bytes in the slot) */
struct network_halo2_outgoing_fragment
{
	unsigned char flags;
	unsigned char size;
	uint16_t bit_count;
	int32_t packet_sequence;
	unsigned char data[NETWORK_HALO2_STREAM_FRAGMENT_SIZE];
};

/* K s_incoming_fragment (ours: the bytes in the slot) */
struct network_halo2_incoming_fragment
{
	unsigned char flags;
	unsigned char size;
	uint16_t bit_count;
	unsigned char data[NETWORK_HALO2_STREAM_FRAGMENT_SIZE];
};

/* K s_sent_packet */
struct network_halo2_sent_packet
{
	int32_t time;
	int32_t size;
	int32_t elapsed_time;
	uint16_t distance;
	uint16_t flags;
};

/* K c_connection_client's methods, in its order (the first, which the
connection never calls, left out) */
struct network_halo2_connection_client_methods
{
	int (*should_close)(void *client, int32_t *reason);
	int (*has_data)(void *client, int *reliable);
	int32_t (*reserve_bits)(void *client, int32_t capacity, int32_t available);
	int (*write_packet)(void *client, int32_t sequence, struct bitstream_halo2 *stream, int32_t bits, int32_t remaining);
	int32_t (*read_packet)(void *client, int32_t *sequence, struct bitstream_halo2 *stream);
	void (*packet_delivered)(void *client, int32_t sequence);
	void (*packet_retired)(void *client, int32_t sequence, int delivered);
};

/* K c_network_message_stream */
struct network_halo2_message_stream
{
	unsigned char active;
	unsigned char has_error;
	int32_t owner;
	struct network_halo2_message_table const *codec_table;
	struct network_halo2_sequence_window outgoing_window;
	struct network_halo2_outgoing_fragment outgoing_fragments[NETWORK_HALO2_STREAM_WINDOW_SIZE];
	struct network_halo2_sequence_window incoming_window;
	struct network_halo2_incoming_fragment incoming_fragments[NETWORK_HALO2_STREAM_WINDOW_SIZE];
	int32_t outgoing_bytes;
	int32_t incoming_bytes;
};

/* K c_network_acknowledgement_stream */
struct network_halo2_acknowledgement_stream
{
	unsigned char active;
	unsigned char has_error;
	int32_t owner;
	struct network_halo2_sequence_window receive_window;
	struct network_halo2_sequence_window send_window;
	int32_t last_processed_sequence;
	int32_t outstanding_bytes;
	uint16_t receipts[NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE];
	struct network_halo2_sent_packet sent_packets[NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE];
	int32_t highest_acknowledged_sequence;
	int32_t last_ack_sent;
	int32_t peer_window_base;
	unsigned char peer_has_processed_all_sends;
	unsigned char is_send_window_clear;
	int32_t last_acknowledgement_time;
	int32_t last_round_trip;
	int32_t last_round_trip_sequence;
	int32_t round_trip_minimum;
	int32_t round_trip_average;
	int32_t round_trip_deviation;
	int32_t timeout;
	int32_t backoff;
};

/* K s_connection_config */
struct network_halo2_connection_config
{
	int32_t retry_interval;
	int32_t retry_count;
	int32_t connect_timeout;
	int32_t establish_timeout;
};

/* K s_network_configuration, the fields the streams and the connections
read (network_tuning_defaults.cpp's values) */
struct network_halo2_stream_configuration
{
	struct network_halo2_connection_config connection;
	int32_t sequence_clock_rate;
	int32_t stale_ack_tolerance;
	int32_t loss_sequence_gap;
	int32_t extra_message_retention_time;
	int32_t rtt_average_shift;
	int32_t rtt_deviation_shift;
	int32_t rtt_deviation_multiplier;
	int32_t minimum_timeout_margin_time;
	int32_t minimum_retransmission_time;
	int32_t initial_minimum_reply_time;
	int32_t initial_average_reply_time;
	int32_t initial_reply_deviation_time;
	int32_t initial_retransmission_time;
	int32_t backoff_increase_time;
	int32_t maximum_backoff_time;
	int32_t backoff_decrease_time;
	float late_message_rtt_multiplier;
	int32_t late_message_padding_time;
};

extern struct network_halo2_stream_configuration network_halo2_stream_configuration;
extern struct network_halo2_connection_client_methods const network_halo2_message_stream_methods;
extern struct network_halo2_connection_client_methods const network_halo2_acknowledgement_stream_methods;

/* the network clock (K network_clock_now, @retail 0x75870; network_clock_elapsed,
@retail 0x75890): while fixed, every reader gets the same time (K
g_network_time_is_fixed, set for the length of an update) */
int32_t network_halo2_clock_now(void);
int32_t network_halo2_clock_elapsed(int32_t start_time);
void network_halo2_clock_fix(int fixed);
/* (ours) the clock the network reads (the platform's milliseconds by
default; the reference harness gives its own) */
void network_halo2_clock_set_source(uint32_t (*source)(void));

/* K network_memory_initialize's stream constructors: empty, inactive windows */
void network_halo2_message_stream_construct(struct network_halo2_message_stream *stream);
void network_halo2_acknowledgement_stream_construct(struct network_halo2_acknowledgement_stream *stream);

/* K sequence_window_advance_to (@retail 0x1a4840) */
void network_halo2_sequence_window_advance_to(struct network_halo2_sequence_window *window, int32_t sequence);

/* K message_stream_reset (@retail 0x94bf0), message_stream_queue_message
(@retail 0x95580), message_stream_read_message (@retail 0x95840) */
void network_halo2_message_stream_reset(struct network_halo2_message_stream *stream);
void network_halo2_message_stream_queue_message(struct network_halo2_message_stream *stream, int32_t message_type,
	int32_t message_size, void const *message_data);
int network_halo2_message_stream_read_message(struct network_halo2_message_stream *stream, int32_t *message_type,
	int32_t *message_size, void *message_data);

/* K acknowledgement_stream_reset (@retail 0x95cf0), _set_packet_size
(@retail 0x96810), _retire_oldest (@retail 0x96ce0), and the methods the
connection calls directly */
void network_halo2_acknowledgement_stream_reset(struct network_halo2_acknowledgement_stream *stream);
void network_halo2_acknowledgement_stream_set_packet_size(struct network_halo2_acknowledgement_stream *stream, int32_t sequence,
	int32_t size);
int network_halo2_acknowledgement_stream_retire_oldest(struct network_halo2_acknowledgement_stream *stream, int force,
	int32_t *event_type, int32_t *sequence);
int32_t network_halo2_acknowledgement_stream_allocate_sequence(struct network_halo2_acknowledgement_stream *stream,
	int32_t send_time);
int32_t network_halo2_acknowledgement_stream_get_next_event(struct network_halo2_acknowledgement_stream *stream,
	int32_t *sequence, int32_t *size, int32_t *elapsed_time);
void network_halo2_acknowledgement_stream_mark_received(struct network_halo2_acknowledgement_stream *stream, int32_t sequence);

/* K crc32_add_bytes (@retail 0x163ba0): from -1, not inverted at the end */
void network_halo2_crc32_add_bytes(uint32_t *crc, void const *buffer, int32_t size);

#endif
