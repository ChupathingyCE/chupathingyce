/*
NETWORK_STREAMS_HALO2.C

Halo 2's acknowledgement and message streams (network_streams_halo2.h),
Kirk's network_streams.cpp in C, function for function, with the clock
and the tuning the streams read.

On the wire, each packet a connection sends begins with the
acknowledgement stream's part: a bit for "this packet has a number", the
low 8 bits of the send window's newest number, 7 bits of distance back to
the last packet the sender has settled, then the receipt report (the low 8
bits of the newest packet received, then the gaps before it: 00 none and
a bit that echoes "you have settled all your sends", 01 one gap's 3-bit
place, 10 an 8-bit mask, 110 a 7-bit length and a longer mask, 111 no
report yet). The message stream's part follows in a numbered packet: each
fragment's place (11 the next, 10 a 4-bit step, 01 10 low bits of its
number), a bit for "the last of its message" with 8 bits of length, the
fragment's bits, and 00 at the end.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "network_streams_halo2.h"

#include <stdlib.h>
#include <string.h>

#ifndef NONE
#define NONE -1
#endif

unsigned long system_milliseconds(void);

enum
{
	k_fragment_sequence_bits = 10,
	k_fragment_sequence_count = 1 << k_fragment_sequence_bits,
	k_fragment_sequence_tolerance = 384,
	k_fragment_step_bits = 4,
	k_maximum_fragment_step = 1 << k_fragment_step_bits,
	k_fragment_length_bits = 8,
	k_fragment_end_bits = 2,

	k_packet_sequence_bits = 8,
	k_packet_sequence_count = 1 << k_packet_sequence_bits,
	k_packet_distance_bits = 7,
	k_packet_header_bits = 1 + k_packet_sequence_bits + k_packet_distance_bits,
	k_gap_format_bits = 2,
	k_extended_gap_format_bits = 3,
	k_gap_mask_bits = 8,
	k_gap_place_bits = 3,
	k_long_gap_mask_length_bits = 7,
	k_long_gap_mask_dwords = NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE / 32,
	k_packet_received_flag = 1,

	k_maximum_message_bytes = 0xffff,
	k_message_byte_alignment = 1,
	k_milliseconds_per_second = 1000,
};

#define k_crc_initial 0xFFFFFFFFU

/* K network_tuning_defaults.cpp (the connection's: k_handshake_retry_ms,
connection_retry_count, k_handshake_wait_ms, k_establishment_wait_ms) */
struct network_halo2_stream_configuration network_halo2_stream_configuration =
{
	{ 500, 3, 2000, 6000 },
	20,   /* sequence_clock_rate */
	64,   /* stale_ack_tolerance */
	3,    /* loss_sequence_gap */
	5000, /* extra_message_retention_time */
	3,    /* rtt_average_shift */
	2,    /* rtt_deviation_shift */
	4,    /* rtt_deviation_multiplier */
	80,   /* minimum_timeout_margin_time */
	150,  /* minimum_retransmission_time */
	9999, /* initial_minimum_reply_time */
	150,  /* initial_average_reply_time */
	1000, /* initial_reply_deviation_time */
	200,  /* initial_retransmission_time */
	100,  /* backoff_increase_time */
	700,  /* maximum_backoff_time */
	200,  /* backoff_decrease_time */
	3.0f, /* late_message_rtt_multiplier */
	400,  /* late_message_padding_time */
};

#define CONFIGURATION network_halo2_stream_configuration

/* ---------- the clock */

static int clock_is_fixed;
static int32_t clock_fixed_value;
static uint32_t (*clock_source)(void);

static uint32_t clock_read(void)
{
	return clock_source ? clock_source() : (uint32_t)system_milliseconds();
}

int32_t network_halo2_clock_now(void)
{
	if (clock_is_fixed)
		return clock_fixed_value;
	return (int32_t)clock_read();
}

int32_t network_halo2_clock_elapsed(int32_t start_time)
{
	return (int32_t)((uint32_t)network_halo2_clock_now() - (uint32_t)start_time);
}

/* K network_send_frame_updates (@retail 0x8dfc0): fixed at the start of
an update, free after */
void network_halo2_clock_fix(int fixed)
{
	clock_is_fixed = fixed;
	clock_fixed_value = (int32_t)clock_read();
}

void network_halo2_clock_set_source(uint32_t (*source)(void))
{
	clock_source = source;
}

/* ---------- the checksum (K crc32_add_bytes, @retail 0x163ba0) */

void network_halo2_crc32_add_bytes(uint32_t *crc_reference, void const *buffer, int32_t size)
{
	static uint32_t table[256];
	static int table_built;
	unsigned char const *bytes = buffer;
	uint32_t crc;

	if (!table_built)
	{
		uint32_t i, bit;

		for (i = 0; i < 256; i++)
		{
			uint32_t value = i;

			for (bit = 0; bit < 8; bit++)
				value = value & 1 ? value >> 1 ^ 0xEDB88320U : value >> 1;
			table[i] = value;
		}
		table_built = 1;
	}
	crc = *crc_reference;
	while (size-- > 0)
		crc = (crc >> 8 & 0x00FFFFFF) ^ table[(crc ^ *bytes++) & 0xFF];
	*crc_reference = crc;
}

/* ---------- windows */

static int32_t window_count(struct network_halo2_sequence_window const *window)
{
	return window->newest - window->last_retired;
}

static int32_t window_first(struct network_halo2_sequence_window const *window)
{
	return window->count == 0 ? NONE : window->head;
}

static int32_t window_index(struct network_halo2_sequence_window const *window, int32_t sequence)
{
	int32_t index = NONE;

	if (sequence > window->last_retired && sequence <= window->newest)
		index = (sequence - window->last_retired - 1 + window_first(window)) % window->capacity;
	return index;
}

static void window_reset(struct network_halo2_sequence_window *window, int32_t sequence)
{
	window->newest = sequence;
	window->last_retired = sequence;
	window->head = 0;
	window->count = 0;
}

static void window_initialize(struct network_halo2_sequence_window *window, int32_t sequence)
{
	window_reset(window, sequence);
	window->valid = 1;
}

static void window_extend(struct network_halo2_sequence_window *window, int32_t sequence)
{
	if (sequence > window->newest)
	{
		window->count += sequence - window->newest;
		window->newest = sequence;
	}
}

/* K sequence_window_advance_to (@retail 0x1a4840), also inline in the packet loops */
void network_halo2_sequence_window_advance_to(struct network_halo2_sequence_window *window, int32_t sequence)
{
	int32_t advance = sequence - window->last_retired;

	if (advance > 0)
	{
		if (window->count >= advance)
		{
			window->head = (window->head + advance) % window->size;
			window->count -= advance;
		}
		window->last_retired = sequence;
	}
}

#define window_advance network_halo2_sequence_window_advance_to

/* K stream_window_construct (network_memory_initialize.cpp) */
static void window_construct(struct network_halo2_sequence_window *window, int32_t capacity)
{
	window->size = capacity;
	window->head = 0;
	window->count = 0;
	window->valid = 0;
	window->capacity = capacity;
}

void network_halo2_message_stream_construct(struct network_halo2_message_stream *stream)
{
	memset(stream, 0, sizeof(*stream));
	window_construct(&stream->outgoing_window, NETWORK_HALO2_STREAM_WINDOW_SIZE);
	window_construct(&stream->incoming_window, NETWORK_HALO2_STREAM_WINDOW_SIZE);
}

void network_halo2_acknowledgement_stream_construct(struct network_halo2_acknowledgement_stream *stream)
{
	memset(stream, 0, sizeof(*stream));
	window_construct(&stream->receive_window, NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE);
	window_construct(&stream->send_window, NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE);
}

static struct network_halo2_outgoing_fragment *outgoing_fragment(struct network_halo2_message_stream *stream, int32_t sequence)
{
	int32_t index = window_index(&stream->outgoing_window, sequence);

	return index != NONE ? &stream->outgoing_fragments[index] : NULL;
}

/* K message_stream_get_fragment (@retail 0x95b70) */
static struct network_halo2_incoming_fragment *incoming_fragment(struct network_halo2_message_stream *stream, int32_t sequence)
{
	int32_t index = window_index(&stream->incoming_window, sequence);

	return index != NONE ? &stream->incoming_fragments[index] : NULL;
}

static struct network_halo2_sent_packet *sent_packet(struct network_halo2_acknowledgement_stream *stream, int32_t sequence)
{
	int32_t index = window_index(&stream->send_window, sequence);

	return index != NONE ? &stream->sent_packets[index] : NULL;
}

static uint16_t *receipt(struct network_halo2_acknowledgement_stream *stream, int32_t sequence)
{
	int32_t index = window_index(&stream->receive_window, sequence);

	return index != NONE ? &stream->receipts[index] : NULL;
}

/* ---------- the message stream */

/* K c_network_message_stream::should_close (@retail 0x814c0) */
static int message_should_close(void *client, int32_t *reason)
{
	struct network_halo2_message_stream *stream = client;

	if (stream->active && stream->has_error)
	{
		if (reason)
			*reason = _network_halo2_close_reason_message_error;
		return 1;
	}
	return 0;
}

/* K message_stream_reset (@retail 0x94bf0) */
void network_halo2_message_stream_reset(struct network_halo2_message_stream *stream)
{
	int32_t sequence;

	if (stream->active)
	{
		for (sequence = stream->outgoing_window.last_retired + 1; sequence <= stream->outgoing_window.newest; sequence++)
			stream->outgoing_bytes -= outgoing_fragment(stream, sequence)->size;
		for (sequence = stream->incoming_window.last_retired + 1; sequence <= stream->incoming_window.newest; sequence++)
		{
			struct network_halo2_incoming_fragment *fragment = incoming_fragment(stream, sequence);

			if (fragment->flags & _network_halo2_incoming_fragment_received_flag)
			{
				stream->incoming_bytes -= fragment->size;
				fragment->flags = 0;
			}
		}
	}
	stream->has_error = 0;
	window_reset(&stream->outgoing_window, 0);
	stream->outgoing_window.valid = 1;
	window_reset(&stream->incoming_window, 0);
	stream->incoming_window.valid = 1;
	stream->outgoing_bytes = 0;
	stream->incoming_bytes = 0;
}

/* K c_network_message_stream::has_data (@retail 0x94df0) */
static int message_has_data(void *client, int *reliable)
{
	struct network_halo2_message_stream *stream = client;
	int32_t sequence;

	for (sequence = stream->outgoing_window.last_retired + 1; sequence <= stream->outgoing_window.newest; sequence++)
	{
		if (outgoing_fragment(stream, sequence)->flags & _network_halo2_outgoing_fragment_queued_flag)
		{
			*reliable = 1;
			return 1;
		}
	}
	return 0;
}

/* K c_network_message_stream::reserve_bits (@retail 0x94e80) */
static int32_t message_reserve_bits(void *client, int32_t capacity, int32_t available)
{
	(void)client;
	(void)capacity;
	(void)available;
	return k_fragment_end_bits;
}

/* K message_stream_add_fragment (@retail 0x95bc0) */
static int message_add_fragment(struct network_halo2_message_stream *stream, int32_t sequence, int is_final_fragment,
	uint16_t bit_count, void const *fragment_data, int32_t fragment_size)
{
	struct network_halo2_incoming_fragment *fragment;

	if (sequence <= stream->incoming_window.last_retired)
		return 1;
	while (stream->incoming_window.newest < sequence && window_count(&stream->incoming_window) < stream->incoming_window.capacity)
	{
		int32_t next = stream->incoming_window.newest + 1;

		window_extend(&stream->incoming_window, next);
		fragment = incoming_fragment(stream, next);
		memset(fragment, 0, sizeof(*fragment));
	}
	fragment = incoming_fragment(stream, sequence);
	if (!fragment)
		return 0;
	if (!(fragment->flags & _network_halo2_incoming_fragment_received_flag))
	{
		fragment->flags |= _network_halo2_incoming_fragment_received_flag;
		if (is_final_fragment)
			fragment->flags |= _network_halo2_incoming_fragment_last_flag;
		else
			fragment->flags &= ~_network_halo2_incoming_fragment_last_flag;
		fragment->bit_count = bit_count;
		fragment->size = (unsigned char)fragment_size;
		memcpy(fragment->data, fragment_data, (size_t)fragment_size);
		stream->incoming_bytes += fragment_size;
	}
	return 1;
}

/* K c_network_message_stream::write_packet (@retail 0x94e90) */
static int message_write_packet(void *client, int32_t packet_sequence, struct bitstream_halo2 *stream, int32_t stream_bits,
	int32_t reserved_bits)
{
	struct network_halo2_message_stream *self = client;
	int fragment_deferred = 0;

	(void)stream_bits;
	if (packet_sequence == NONE)
		return 0;
	if (window_count(&self->outgoing_window))
	{
		int32_t previous_sequence = NONE, sequence;

		for (sequence = self->outgoing_window.last_retired + 1; sequence <= self->outgoing_window.newest; sequence++)
		{
			struct network_halo2_outgoing_fragment *fragment = outgoing_fragment(self, sequence);
			int32_t step = sequence - previous_sequence;

			if (!(fragment->flags & _network_halo2_outgoing_fragment_queued_flag))
				continue;
			stream->checkpoints[stream->checkpoint_count] = stream->bit_position;
			stream->checkpoint_count++;
			if (previous_sequence != NONE && step <= k_maximum_fragment_step)
			{
				if (step == 1)
				{
					bitstream_halo2_write_bit(stream, 1);
					bitstream_halo2_write_bit(stream, 1);
				}
				else
				{
					bitstream_halo2_write_bit(stream, 1);
					bitstream_halo2_write_bit(stream, 0);
					bitstream_halo2_write_number_checked(stream, (uint32_t)(step - 1), k_fragment_step_bits);
				}
			}
			else
			{
				bitstream_halo2_write_bit(stream, 0);
				bitstream_halo2_write_bit(stream, 1);
				bitstream_halo2_write_number_checked(stream, (uint32_t)(sequence & (k_fragment_sequence_count - 1)),
					k_fragment_sequence_bits);
			}
			if (fragment->flags & _network_halo2_outgoing_fragment_last_flag)
			{
				bitstream_halo2_write_bit(stream, 1);
				bitstream_halo2_write_number_checked(stream, (uint32_t)(fragment->bit_count - 1), k_fragment_length_bits);
			}
			else
				bitstream_halo2_write_bit(stream, 0);
			bitstream_halo2_write_buffer(stream, fragment->data, fragment->bit_count);
			if (stream->size_in_bytes * 8 - stream->bit_position < reserved_bits + k_fragment_end_bits)
			{
				if (previous_sequence == NONE)
					self->has_error = 1;
				fragment_deferred = 1;
				bitstream_halo2_pop_saved_position(stream, 1);
				break;
			}
			stream->checkpoint_count--;
			fragment->flags = (unsigned char)((fragment->flags & ~_network_halo2_outgoing_fragment_queued_flag) |
				_network_halo2_outgoing_fragment_sent_flag);
			fragment->packet_sequence = packet_sequence;
			previous_sequence = sequence;
		}
	}
	bitstream_halo2_write_bit(stream, 0);
	bitstream_halo2_write_bit(stream, 0);
	return fragment_deferred;
}

/* K c_network_message_stream::read_packet (@retail 0x951c0) */
static int32_t message_read_packet(void *client, int32_t *packet_sequence, struct bitstream_halo2 *stream)
{
	struct network_halo2_message_stream *self = client;
	int32_t fragment_result = _network_halo2_packet_read_done;
	int32_t previous_sequence = NONE;
	int skipping = stream->mode == _bitstream_halo2_mode_skipping;

	if (*packet_sequence == NONE)
		return _network_halo2_packet_read_done;
	for (;;)
	{
		int relative = bitstream_halo2_read_flag(stream);
		int second_bit = bitstream_halo2_read_flag(stream);
		int32_t sequence = NONE, fragment_bits, fragment_size;
		int is_final_fragment;
		unsigned char fragment_data[NETWORK_HALO2_STREAM_FRAGMENT_SIZE];

		if (!relative)
		{
			int32_t low_sequence;

			if (!second_bit)
				break;
			low_sequence = (int32_t)bitstream_halo2_read_number(stream, k_fragment_sequence_bits);
			if (!skipping)
			{
				int32_t delta = low_sequence - (self->incoming_window.newest & (k_fragment_sequence_count - 1));

				if (delta > k_fragment_sequence_count / 2)
					delta -= k_fragment_sequence_count;
				else if (delta <= -(k_fragment_sequence_count / 2))
					delta += k_fragment_sequence_count;
				sequence = delta + self->incoming_window.newest;
				if (sequence - self->incoming_window.newest > k_fragment_sequence_tolerance ||
					self->incoming_window.last_retired - sequence > k_fragment_sequence_tolerance)
				{
					fragment_result = _network_halo2_packet_read_rejected;
					break;
				}
			}
		}
		else if (!second_bit)
		{
			int32_t step_minus_one = (int32_t)bitstream_halo2_read_number(stream, k_fragment_step_bits);

			if (!skipping)
			{
				if (previous_sequence == NONE)
				{
					fragment_result = _network_halo2_packet_read_malformed;
					break;
				}
				sequence = step_minus_one + previous_sequence + 1;
			}
		}
		else if (!skipping)
		{
			if (previous_sequence == NONE)
			{
				fragment_result = _network_halo2_packet_read_malformed;
				break;
			}
			sequence = previous_sequence + 1;
		}
		previous_sequence = sequence;
		is_final_fragment = bitstream_halo2_read_flag(stream);
		if (is_final_fragment)
		{
			fragment_bits = (int32_t)bitstream_halo2_read_number(stream, k_fragment_length_bits) + 1;
			fragment_size = (fragment_bits + 7) / 8;
		}
		else
		{
			fragment_bits = NETWORK_HALO2_STREAM_FRAGMENT_BITS;
			fragment_size = NETWORK_HALO2_STREAM_FRAGMENT_SIZE;
		}
		bitstream_halo2_read_buffer(stream, fragment_data, fragment_bits);
		if (!skipping && !message_add_fragment(self, sequence, is_final_fragment, (uint16_t)fragment_bits, fragment_data, fragment_size))
		{
			fragment_result = _network_halo2_packet_read_rejected;
			break;
		}
	}
	return fragment_result;
}

/* K c_network_message_stream::packet_retired (@retail 0x95410) */
static void message_packet_retired(void *client, int32_t packet_sequence, int delivered)
{
	struct network_halo2_message_stream *self = client;
	int32_t sequence;

	for (sequence = self->outgoing_window.last_retired + 1; sequence <= self->outgoing_window.newest; sequence++)
	{
		struct network_halo2_outgoing_fragment *fragment = outgoing_fragment(self, sequence);

		if (fragment->packet_sequence == packet_sequence)
		{
			fragment->packet_sequence = NONE;
			if (delivered)
				fragment->flags |= _network_halo2_outgoing_fragment_delivered_flag;
			else
				fragment->flags |= _network_halo2_outgoing_fragment_queued_flag;
		}
	}
	while (window_count(&self->outgoing_window))
	{
		struct network_halo2_outgoing_fragment *fragment;

		sequence = self->outgoing_window.last_retired + 1;
		fragment = outgoing_fragment(self, sequence);
		if (!(fragment->flags & _network_halo2_outgoing_fragment_delivered_flag))
			break;
		self->outgoing_bytes -= fragment->size;
		window_advance(&self->outgoing_window, sequence);
	}
}

/* one message as the fragments carry it: the checksum, then the header and
the body (K s_stream_message_payload) */
struct stream_message_payload
{
	uint32_t crc;
	unsigned char encoded_message[k_maximum_message_bytes];
};

static int32_t message_payload_bytes_before(void)
{
	return (int32_t)sizeof(uint32_t);
}

/* K message_stream_queue_message (@retail 0x95580) */
void network_halo2_message_stream_queue_message(struct network_halo2_message_stream *self, int32_t message_type,
	int32_t message_size, void const *message_data)
{
	static struct stream_message_payload payload;
	struct bitstream_halo2 stream;
	unsigned char const *cursor;
	int32_t payload_bits, payload_bytes, fragment_start_bit = 0;
	int queued_last_fragment = 0;

	bitstream_halo2_set_buffer(&stream, payload.encoded_message, (int32_t)sizeof(payload.encoded_message));
	bitstream_halo2_begin_writing(&stream, k_message_byte_alignment);
	network_messages_halo2_encode_sized(self->codec_table, &stream, message_type, message_size, message_data);
	payload_bits = stream.bit_position + 32;
	payload_bytes = (payload_bits + 7) / 8;
	bitstream_halo2_finish_writing(&stream);

	/* the checksum over the whole payload, its own field all ones */
	payload.crc = k_crc_initial;
	network_halo2_crc32_add_bytes(&payload.crc, &payload, payload_bytes);

	cursor = (unsigned char const *)&payload;
	(void)message_payload_bytes_before;
	while (!queued_last_fragment && !message_should_close(self, NULL))
	{
		if (window_count(&self->outgoing_window) < self->outgoing_window.capacity)
		{
			int32_t remaining_bits = payload_bits - fragment_start_bit, fragment_bits, fragment_size, sequence;
			struct network_halo2_outgoing_fragment *fragment;
			int is_last;

			if (remaining_bits <= NETWORK_HALO2_STREAM_FRAGMENT_BITS)
			{
				fragment_bits = remaining_bits;
				is_last = 1;
				fragment_size = (remaining_bits + 7) / 8;
			}
			else
			{
				is_last = 0;
				fragment_bits = NETWORK_HALO2_STREAM_FRAGMENT_BITS;
				fragment_size = NETWORK_HALO2_STREAM_FRAGMENT_SIZE;
			}
			sequence = self->outgoing_window.newest + 1;
			window_extend(&self->outgoing_window, sequence);
			fragment = outgoing_fragment(self, sequence);
			memset(fragment, 0, sizeof(*fragment));
			memcpy(fragment->data, cursor, (size_t)fragment_size);
			fragment->flags = _network_halo2_outgoing_fragment_queued_flag;
			fragment->size = (unsigned char)fragment_size;
			fragment->packet_sequence = NONE;
			if (is_last)
				fragment->flags |= _network_halo2_outgoing_fragment_last_flag;
			fragment->bit_count = (uint16_t)fragment_bits;
			self->outgoing_bytes += fragment_size;
			fragment_start_bit += NETWORK_HALO2_STREAM_FRAGMENT_BITS;
			cursor += NETWORK_HALO2_STREAM_FRAGMENT_SIZE;
			if (is_last)
				queued_last_fragment = 1;
		}
		else
			self->has_error = 1;
	}
}

/* K message_stream_read_message (@retail 0x95840) */
int network_halo2_message_stream_read_message(struct network_halo2_message_stream *self, int32_t *message_type,
	int32_t *message_size, void *message_data)
{
	static struct stream_message_payload payload;
	int result = 0;
	int32_t sequence;

	if (!window_count(&self->incoming_window))
		return 0;
	for (sequence = self->incoming_window.last_retired + 1; sequence <= self->incoming_window.newest; sequence++)
	{
		struct network_halo2_incoming_fragment *fragment = incoming_fragment(self, sequence);

		if (!fragment || !(fragment->flags & _network_halo2_incoming_fragment_received_flag))
			break;
		if (fragment->flags & _network_halo2_incoming_fragment_last_flag)
			result = 1;
	}
	if (result)
	{
		struct bitstream_halo2 stream;
		int32_t payload_bytes = 0;
		uint32_t expected_crc;
		int is_last = 0;

		for (sequence = self->incoming_window.last_retired + 1; !is_last && sequence <= self->incoming_window.newest; sequence++)
		{
			struct network_halo2_incoming_fragment *fragment = incoming_fragment(self, sequence);
			int32_t fragment_size;

			if (fragment->flags & _network_halo2_incoming_fragment_last_flag)
			{
				fragment_size = (fragment->bit_count + 7) / 8;
				is_last = 1;
			}
			else
				fragment_size = NETWORK_HALO2_STREAM_FRAGMENT_SIZE;
			if (payload_bytes + fragment_size <= (int32_t)sizeof(payload))
				memcpy((unsigned char *)&payload + payload_bytes, fragment->data, (size_t)fragment_size);
			payload_bytes += fragment_size;
			fragment->flags = 0;
			self->incoming_bytes -= fragment->size;
			window_advance(&self->incoming_window, sequence);
		}
		expected_crc = payload.crc;
		payload.crc = k_crc_initial;
		if (payload_bytes > (int32_t)sizeof(payload))
			payload_bytes = (int32_t)sizeof(payload); /* (ours: 65 fragments never make more) */
		network_halo2_crc32_add_bytes(&payload.crc, &payload, payload_bytes);
		if (expected_crc == payload.crc)
		{
			int32_t size;

			bitstream_halo2_set_buffer(&stream, payload.encoded_message, payload_bytes - (int32_t)sizeof(payload.crc));
			stream.byte_alignment = k_message_byte_alignment;
			bitstream_halo2_begin_reading(&stream);
			if (network_messages_halo2_read_header(&stream, message_type, self->codec_table, &size))
			{
				struct network_halo2_message_type const *type = &self->codec_table->types[*message_type];

				*message_size = size;
				memset(message_data, 0, (size_t)size);
				if (!type->decode(&stream, size, message_data))
				{
					self->has_error = 1;
					result = 0;
				}
			}
			else
			{
				self->has_error = 1;
				result = 0;
			}
		}
		else
		{
			self->has_error = 1;
			result = 0;
		}
	}
	return result;
}

/* ---------- the acknowledgement stream */

/* K c_network_acknowledgement_stream::should_close (@retail 0x81410) */
static int acknowledgement_should_close(void *client, int32_t *reason)
{
	struct network_halo2_acknowledgement_stream *stream = client;

	if (stream->active && stream->has_error)
	{
		if (reason)
			*reason = _network_halo2_close_reason_acknowledgement_error;
		return 1;
	}
	return 0;
}

/* K acknowledgement_stream_reset (@retail 0x95cf0) */
void network_halo2_acknowledgement_stream_reset(struct network_halo2_acknowledgement_stream *stream)
{
	int32_t sequence = (int32_t)((uint32_t)CONFIGURATION.sequence_clock_rate * (uint32_t)network_halo2_clock_now() /
		k_milliseconds_per_second & (k_packet_sequence_count - 1));

	stream->has_error = 0;
	stream->send_window.newest = sequence;
	stream->send_window.last_retired = sequence;
	stream->send_window.head = 0;
	stream->send_window.count = 0;
	stream->send_window.valid = 1;
	window_reset(&stream->receive_window, 0);
	stream->receive_window.valid = 0;
	stream->last_processed_sequence = sequence;
	stream->outstanding_bytes = 0;
	stream->last_ack_sent = 0;
	stream->peer_window_base = 0;
	stream->last_acknowledgement_time = 0;
	stream->last_round_trip = 0;
	stream->last_round_trip_sequence = 0;
	stream->peer_has_processed_all_sends = 0;
	stream->highest_acknowledged_sequence = sequence - 1;
	stream->is_send_window_clear = 1;
	stream->round_trip_minimum = CONFIGURATION.initial_minimum_reply_time;
	stream->round_trip_average = CONFIGURATION.initial_average_reply_time;
	stream->round_trip_deviation = CONFIGURATION.initial_reply_deviation_time;
	stream->timeout = CONFIGURATION.initial_retransmission_time;
	stream->backoff = 0;
}

/* K c_network_acknowledgement_stream::has_data (@retail 0x95dc0) */
static int acknowledgement_has_data(void *client, int *reliable)
{
	struct network_halo2_acknowledgement_stream *stream = client;
	int result = 0;

	(void)reliable;
	if (stream->receive_window.valid &&
		(stream->last_ack_sent < stream->receive_window.newest || stream->peer_window_base < stream->receive_window.newest))
		result = 1;
	if (!stream->is_send_window_clear)
		result = 1;
	return result;
}

/* K c_network_acknowledgement_stream::advance_receive_window (@retail 0x96c50) */
static void acknowledgement_advance_receive_window(struct network_halo2_acknowledgement_stream *stream)
{
	if (!stream->receive_window.valid)
		return;
	while (window_count(&stream->receive_window))
	{
		int32_t sequence = stream->receive_window.last_retired + 1;

		if (!(*receipt(stream, sequence) & k_packet_received_flag))
			break;
		window_advance(&stream->receive_window, sequence);
	}
}

/* K c_network_acknowledgement_stream::reserve_bits (@retail 0x95df0) */
static int32_t acknowledgement_reserve_bits(void *client, int32_t capacity, int32_t available)
{
	struct network_halo2_acknowledgement_stream *stream = client;

	(void)capacity;
	(void)available;
	acknowledgement_advance_receive_window(stream);
	if (stream->receive_window.valid)
	{
		if (!window_count(&stream->receive_window))
			return k_packet_header_bits + k_gap_format_bits;
		if (window_count(&stream->receive_window) <= k_gap_mask_bits + 1)
			return k_packet_header_bits + k_gap_format_bits + k_gap_mask_bits;
		return window_count(&stream->receive_window) + k_packet_header_bits + (k_extended_gap_format_bits - 1) +
			k_long_gap_mask_length_bits;
	}
	return k_packet_header_bits + k_extended_gap_format_bits;
}

/* K acknowledgement_stream_set_packet_size (@retail 0x96810) */
void network_halo2_acknowledgement_stream_set_packet_size(struct network_halo2_acknowledgement_stream *stream, int32_t sequence,
	int32_t size)
{
	struct network_halo2_sent_packet *packet = sent_packet(stream, sequence);

	packet->size = size;
	stream->outstanding_bytes += size;
}

/* K c_network_acknowledgement_stream::apply_peer_send_window (@retail 0x96710) */
static int32_t acknowledgement_apply_peer_send_window(struct network_halo2_acknowledgement_stream *stream, int32_t *packet_sequence,
	int32_t sequence, int has_sequence, int32_t distance)
{
	int32_t delta, peer_sequence, peer_base;

	if (!stream->receive_window.valid)
		window_initialize(&stream->receive_window, sequence - 1);
	delta = sequence - (stream->receive_window.newest & (k_packet_sequence_count - 1));
	if (delta > k_packet_sequence_count / 2)
		delta -= k_packet_sequence_count;
	else if (delta <= -(k_packet_sequence_count / 2))
		delta += k_packet_sequence_count;
	peer_sequence = stream->receive_window.newest + delta;
	*packet_sequence = has_sequence ? peer_sequence : NONE;
	stream->peer_has_processed_all_sends = distance == 0;
	peer_base = peer_sequence - distance;
	stream->peer_window_base = peer_base > stream->peer_window_base ? peer_base : stream->peer_window_base;
	if (stream->receive_window.newest <= peer_base)
		window_initialize(&stream->receive_window, peer_base);
	else
	{
		while (stream->receive_window.last_retired < peer_base)
			window_advance(&stream->receive_window, stream->receive_window.last_retired + 1);
	}
	if (peer_sequence <= stream->receive_window.last_retired)
	{
		if (peer_sequence != stream->receive_window.last_retired || has_sequence)
			return _network_halo2_packet_read_rejected;
	}
	return _network_halo2_packet_read_done;
}

/* K c_network_acknowledgement_stream::mark_received (@retail 0x96860) */
void network_halo2_acknowledgement_stream_mark_received(struct network_halo2_acknowledgement_stream *stream, int32_t sequence)
{
	uint16_t *slot;

	if (sequence == NONE)
		return;
	while (sequence > stream->receive_window.newest)
	{
		window_extend(&stream->receive_window, stream->receive_window.newest + 1);
		*receipt(stream, stream->receive_window.newest) = 0;
	}
	slot = receipt(stream, sequence);
	if (!(*slot & k_packet_received_flag))
		*slot |= k_packet_received_flag;
}

/* K c_network_acknowledgement_stream::update_round_trip (@retail 0x96d80) */
static void acknowledgement_update_round_trip(struct network_halo2_acknowledgement_stream *stream, int32_t event_type,
	int32_t round_trip_time, int32_t sequence, int32_t now)
{
	if (event_type == _network_halo2_packet_event_delivered || event_type == _network_halo2_packet_event_delivered_early ||
		event_type == _network_halo2_packet_event_found_after_loss)
	{
		int32_t average, error, margin;

		stream->last_acknowledgement_time = now;
		stream->last_round_trip = round_trip_time;
		stream->last_round_trip_sequence = sequence;
		if (sequence > stream->highest_acknowledged_sequence)
			stream->highest_acknowledged_sequence = sequence;
		if (stream->round_trip_minimum > round_trip_time)
			stream->round_trip_minimum = round_trip_time;
		average = stream->round_trip_average;
		error = round_trip_time - average;
		stream->round_trip_average = (error >> CONFIGURATION.rtt_average_shift) + average;
		stream->round_trip_deviation = ((abs(error) - stream->round_trip_deviation) >> CONFIGURATION.rtt_deviation_shift) +
			stream->round_trip_deviation;
		margin = stream->round_trip_deviation * CONFIGURATION.rtt_deviation_multiplier;
		stream->timeout = (margin <= CONFIGURATION.minimum_timeout_margin_time ? CONFIGURATION.minimum_timeout_margin_time : margin) +
			stream->round_trip_average;
		if (stream->timeout <= CONFIGURATION.minimum_retransmission_time)
			stream->timeout = CONFIGURATION.minimum_retransmission_time;
		stream->backoff -= CONFIGURATION.backoff_decrease_time;
		if (stream->backoff <= 0)
			stream->backoff = 0;
	}
	else if (event_type == _network_halo2_packet_event_lost)
	{
		stream->backoff += CONFIGURATION.backoff_increase_time;
		if (stream->backoff > CONFIGURATION.maximum_backoff_time)
			stream->backoff = CONFIGURATION.maximum_backoff_time;
	}
}

/* K c_network_acknowledgement_stream::apply_acknowledgements (@retail 0x96910) */
static int32_t acknowledgement_apply_acknowledgements(struct network_halo2_acknowledgement_stream *stream, int32_t sequence,
	int32_t bit_count, uint32_t const *missing_bits, int peer_confirms_all_sends_processed)
{
	int32_t result = _network_halo2_packet_read_done;
	int32_t later_sends = (stream->send_window.newest & (k_packet_sequence_count - 1)) - sequence;
	int32_t acknowledged, base_at_send;
	struct network_halo2_sent_packet *acknowledged_packet;

	if (later_sends < 0)
		later_sends += k_packet_sequence_count;
	acknowledged = stream->send_window.newest - later_sends;
	acknowledged_packet = sent_packet(stream, acknowledged);
	base_at_send = acknowledged_packet ? acknowledged - acknowledged_packet->distance : stream->last_processed_sequence;
	stream->is_send_window_clear = 0;
	if (acknowledged <= stream->send_window.last_retired)
	{
		if (acknowledged < stream->send_window.last_retired - CONFIGURATION.stale_ack_tolerance)
			result = _network_halo2_packet_read_rejected;
	}
	else
	{
		int32_t first_mask_sequence = acknowledged - 1, current;

		for (current = acknowledged; current > stream->send_window.last_retired; current--)
		{
			int32_t bit = first_mask_sequence - current;
			struct network_halo2_sent_packet *packet = sent_packet(stream, current);
			int delivered;

			if (packet->flags & _network_halo2_sent_packet_acknowledged_flag)
				continue;
			if (current == acknowledged)
				delivered = 1;
			else if (bit < bit_count)
				delivered = (missing_bits[bit >> 5] & (1U << (bit & 31))) == 0;
			else
			{
				delivered = 1;
				if (current <= stream->last_processed_sequence && current <= base_at_send)
					delivered = 0;
			}
			if (delivered)
			{
				int32_t event_type;

				packet->flags |= _network_halo2_sent_packet_acknowledged_flag;
				event_type = packet->flags & _network_halo2_sent_packet_lost_flag ? _network_halo2_packet_event_found_after_loss :
					_network_halo2_packet_event_delivered_early;
				packet->elapsed_time = network_halo2_clock_now() - packet->time;
				acknowledgement_update_round_trip(stream, event_type, packet->elapsed_time, current, network_halo2_clock_now());
			}
		}
	}
	if (acknowledged == stream->send_window.newest && stream->last_processed_sequence == stream->send_window.newest &&
		peer_confirms_all_sends_processed)
		stream->is_send_window_clear = 1;
	return result;
}

/* K c_network_acknowledgement_stream::read_packet (@retail 0x96360) */
static int32_t acknowledgement_read_packet(void *client, int32_t *packet_sequence, struct bitstream_halo2 *stream)
{
	struct network_halo2_acknowledgement_stream *self = client;
	int32_t result = _network_halo2_packet_read_done, peer_sequence, distance, ack_sequence, bit_count;
	int has_sequence, peer_confirms_all_sends_processed = 0, format_low, format_high;
	uint32_t missing_bits[k_long_gap_mask_dwords];

	if (acknowledgement_should_close(self, NULL))
		return _network_halo2_packet_read_rejected;
	has_sequence = bitstream_halo2_read_flag(stream);
	peer_sequence = (int32_t)bitstream_halo2_read_number(stream, k_packet_sequence_bits);
	distance = (int32_t)bitstream_halo2_read_number(stream, k_packet_distance_bits);
	if (stream->mode == _bitstream_halo2_mode_skipping)
		*packet_sequence = has_sequence ? self->send_window.newest : NONE;
	else
	{
		result = acknowledgement_apply_peer_send_window(self, packet_sequence, peer_sequence, has_sequence, distance);
		if (result)
			return result;
	}
	ack_sequence = (int32_t)bitstream_halo2_read_number(stream, k_packet_sequence_bits);
	format_low = bitstream_halo2_read_flag(stream);
	format_high = bitstream_halo2_read_flag(stream);
	memset(missing_bits, 0, sizeof(missing_bits));
	if (!format_low && !format_high)
	{
		bit_count = 0;
		peer_confirms_all_sends_processed = bitstream_halo2_read_flag(stream);
	}
	else if (format_low && !format_high)
	{
		int32_t bit_index;

		bit_count = 0;
		for (bit_index = 0; bit_index < k_gap_mask_bits; bit_index++)
		{
			if (bitstream_halo2_read_flag(stream))
			{
				missing_bits[0] |= 1U << bit_index;
				bit_count = bit_index + 1;
			}
		}
	}
	else if (!format_low && format_high)
	{
		int32_t bit_index = (int32_t)bitstream_halo2_read_number(stream, k_gap_place_bits);

		missing_bits[0] |= 1U << bit_index;
		bit_count = bit_index + 1;
	}
	else
	{
		int32_t bit_index;

		if (bitstream_halo2_read_flag(stream))
			return result;
		bit_count = (int32_t)bitstream_halo2_read_number(stream, k_long_gap_mask_length_bits);
		for (bit_index = 0; bit_index < bit_count; bit_index++)
		{
			if (bitstream_halo2_read_flag(stream))
				missing_bits[bit_index >> 5] |= 1U << (bit_index & 31);
			else
				missing_bits[bit_index >> 5] &= ~(1U << (bit_index & 31));
		}
	}
	if (stream->mode != _bitstream_halo2_mode_skipping)
		return acknowledgement_apply_acknowledgements(self, ack_sequence, bit_count, missing_bits, peer_confirms_all_sends_processed);
	return result;
}

/* K c_network_acknowledgement_stream::process_next_outcome (@retail 0x96b00) */
static int acknowledgement_process_next_outcome(struct network_halo2_acknowledgement_stream *stream, int32_t *event_type,
	int32_t *sequence, int32_t *size, int32_t *elapsed_time)
{
	int32_t next = stream->last_processed_sequence + 1;
	struct network_halo2_sent_packet *packet = sent_packet(stream, next);

	if (!packet)
		return 0;
	if (packet->flags & _network_halo2_sent_packet_acknowledged_flag)
	{
		*event_type = packet->flags & _network_halo2_sent_packet_reported_early_flag ? _network_halo2_packet_event_early_turn :
			_network_halo2_packet_event_delivered;
		*sequence = next;
		*size = packet->size;
		*elapsed_time = packet->elapsed_time;
		packet->flags |= _network_halo2_sent_packet_delivered_flag;
	}
	else
	{
		int32_t elapsed = network_halo2_clock_now() - packet->time;

		if (elapsed >= stream->timeout + stream->backoff ||
			stream->highest_acknowledged_sequence - next >= CONFIGURATION.loss_sequence_gap)
		{
			packet->elapsed_time = elapsed;
			*event_type = _network_halo2_packet_event_lost;
			*sequence = next;
			*size = packet->size;
			*elapsed_time = packet->elapsed_time;
			packet->flags |= _network_halo2_sent_packet_lost_flag;
			stream->backoff += CONFIGURATION.backoff_increase_time;
			if (stream->backoff > CONFIGURATION.maximum_backoff_time)
				stream->backoff = CONFIGURATION.maximum_backoff_time;
		}
	}
	if (packet->flags & (_network_halo2_sent_packet_delivered_flag | _network_halo2_sent_packet_lost_flag))
	{
		packet->flags |= _network_halo2_sent_packet_processed_flag;
		stream->last_processed_sequence = next;
		stream->outstanding_bytes -= packet->size;
		return 1;
	}
	return 0;
}

/* K c_network_acknowledgement_stream::get_next_event (@retail 0x965e0) */
int32_t network_halo2_acknowledgement_stream_get_next_event(struct network_halo2_acknowledgement_stream *stream,
	int32_t *sequence, int32_t *size, int32_t *elapsed_time)
{
	int32_t event_type = _network_halo2_packet_event_none;

	if (!acknowledgement_process_next_outcome(stream, &event_type, sequence, size, elapsed_time) && window_count(&stream->send_window))
	{
		int32_t next;

		for (next = stream->last_processed_sequence + 1; next < stream->send_window.newest; next++)
		{
			struct network_halo2_sent_packet *packet = sent_packet(stream, next);

			if ((packet->flags & _network_halo2_sent_packet_acknowledged_flag) &&
				!(packet->flags & _network_halo2_sent_packet_reported_early_flag))
			{
				*sequence = next;
				*size = packet->size;
				*elapsed_time = packet->elapsed_time;
				packet->flags |= _network_halo2_sent_packet_reported_early_flag;
				return _network_halo2_packet_event_delivered_early;
			}
		}
	}
	return event_type;
}

/* K acknowledgement_stream_retire_oldest (@retail 0x96ce0) */
int network_halo2_acknowledgement_stream_retire_oldest(struct network_halo2_acknowledgement_stream *stream, int force,
	int32_t *event_type, int32_t *sequence)
{
	*event_type = _network_halo2_packet_event_none;
	if (window_count(&stream->send_window))
	{
		int32_t first = stream->send_window.last_retired + 1;

		if (first <= stream->last_processed_sequence)
		{
			struct network_halo2_sent_packet *packet = sent_packet(stream, first);

			if ((packet->flags & _network_halo2_sent_packet_delivered_flag) || force ||
				(packet->flags & _network_halo2_sent_packet_acknowledged_flag) ||
				network_halo2_clock_elapsed(packet->time) >= stream->timeout + CONFIGURATION.extra_message_retention_time)
			{
				*event_type = _network_halo2_packet_event_forgotten;
				*sequence = first;
				network_halo2_sequence_window_advance_to(&stream->send_window, first);
				return 1;
			}
		}
	}
	return 0;
}

/* K c_network_acknowledgement_stream::allocate_sequence (@retail 0x96510) */
int32_t network_halo2_acknowledgement_stream_allocate_sequence(struct network_halo2_acknowledgement_stream *stream,
	int32_t send_time)
{
	int32_t sequence = NONE, newest;

	if (acknowledgement_should_close(stream, NULL))
		return NONE;
	if (window_count(&stream->send_window) >= stream->send_window.capacity)
	{
		int32_t event_type, retired_sequence;

		network_halo2_acknowledgement_stream_retire_oldest(stream, 1, &event_type, &retired_sequence);
	}
	newest = stream->send_window.newest;
	if (stream->highest_acknowledged_sequence - newest + NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE > 0 &&
		newest - stream->send_window.last_retired < stream->send_window.capacity &&
		newest - stream->last_processed_sequence + 1 < NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE)
	{
		struct network_halo2_sent_packet *packet;

		sequence = newest + 1;
		window_extend(&stream->send_window, sequence);
		stream->is_send_window_clear = 0;
		packet = sent_packet(stream, sequence);
		memset(packet, 0, sizeof(*packet));
		packet->distance = (uint16_t)(sequence - stream->last_processed_sequence);
		packet->time = send_time;
		packet->elapsed_time = NONE;
	}
	else
		stream->has_error = 1;
	return sequence;
}

/* K c_network_acknowledgement_stream::write_packet (@retail 0x95e40) */
static int acknowledgement_write_packet(void *client, int32_t packet_sequence, struct bitstream_halo2 *stream, int32_t stream_bits,
	int32_t reserved_bits)
{
	struct network_halo2_acknowledgement_stream *self = client;
	int32_t send_sequence = self->send_window.newest;
	int32_t send_distance = send_sequence - self->last_processed_sequence;

	(void)stream_bits;
	(void)reserved_bits;
	bitstream_halo2_write_bit(stream, packet_sequence != NONE);
	bitstream_halo2_write_number_checked(stream, (uint32_t)(send_sequence & (k_packet_sequence_count - 1)), k_packet_sequence_bits);
	bitstream_halo2_write_number_checked(stream, (uint32_t)send_distance, k_packet_distance_bits);
	if (!send_distance)
		self->is_send_window_clear = 1;
	acknowledgement_advance_receive_window(self);
	if (self->receive_window.valid)
	{
		int32_t ack_cursor = self->receive_window.newest;

		bitstream_halo2_write_number_checked(stream, (uint32_t)(ack_cursor & (k_packet_sequence_count - 1)), k_packet_sequence_bits);
		--ack_cursor;
		self->last_ack_sent = self->receive_window.newest;
		if (!window_count(&self->receive_window))
		{
			bitstream_halo2_write_bit(stream, 0);
			bitstream_halo2_write_bit(stream, 0);
			bitstream_halo2_write_bit(stream, self->peer_has_processed_all_sends);
		}
		else if (window_count(&self->receive_window) <= k_gap_mask_bits + 1)
		{
			int32_t cursor = ack_cursor, first_gap = NONE, gap_offset = 0, mask_bit;
			uint32_t missing_mask = 0;
			int multiple_gaps = 0;

			for (; cursor > self->receive_window.last_retired; cursor--, gap_offset++)
			{
				if (!(*receipt(self, cursor) & k_packet_received_flag))
				{
					missing_mask |= 1U << gap_offset;
					if (first_gap == NONE)
						first_gap = gap_offset;
					else
						multiple_gaps = 1;
				}
			}
			if (multiple_gaps)
			{
				bitstream_halo2_write_bit(stream, 1);
				bitstream_halo2_write_bit(stream, 0);
				for (mask_bit = 0; mask_bit < k_gap_mask_bits; mask_bit++)
					bitstream_halo2_write_bit(stream, (missing_mask & (1UL << mask_bit)) != 0);
			}
			else
			{
				bitstream_halo2_write_bit(stream, 0);
				bitstream_halo2_write_bit(stream, 1);
				bitstream_halo2_write_number_checked(stream, (uint32_t)first_gap, k_gap_place_bits);
			}
		}
		else
		{
			bitstream_halo2_write_bit(stream, 1);
			bitstream_halo2_write_bit(stream, 1);
			bitstream_halo2_write_bit(stream, 0);
			bitstream_halo2_write_number_checked(stream, (uint32_t)(window_count(&self->receive_window) - 1),
				k_long_gap_mask_length_bits);
			for (; ack_cursor > self->receive_window.last_retired; ack_cursor--)
				bitstream_halo2_write_bit(stream, !(*receipt(self, ack_cursor) & k_packet_received_flag));
		}
	}
	else
	{
		bitstream_halo2_write_number_checked(stream, 0, k_packet_sequence_bits);
		bitstream_halo2_write_bit(stream, 1);
		bitstream_halo2_write_bit(stream, 1);
		bitstream_halo2_write_bit(stream, 1);
	}
	return 0;
}

/* K c_network_acknowledgement_stream::packet_retired: a trap, never reached
(the stream finds the outcomes itself) */
static void acknowledgement_packet_retired(void *client, int32_t sequence, int delivered)
{
	(void)client;
	(void)sequence;
	(void)delivered;
	abort();
}

/* K c_network_stream::packet_delivered: a trap, never reached (neither
stream asks for early reports) */
static void stream_packet_delivered(void *client, int32_t sequence)
{
	(void)client;
	(void)sequence;
	abort();
}

struct network_halo2_connection_client_methods const network_halo2_message_stream_methods =
{
	message_should_close,
	message_has_data,
	message_reserve_bits,
	message_write_packet,
	message_read_packet,
	stream_packet_delivered,
	message_packet_retired,
};

struct network_halo2_connection_client_methods const network_halo2_acknowledgement_stream_methods =
{
	acknowledgement_should_close,
	acknowledgement_has_data,
	acknowledgement_reserve_bits,
	acknowledgement_write_packet,
	acknowledgement_read_packet,
	stream_packet_delivered,
	acknowledgement_packet_retired,
};

#endif
