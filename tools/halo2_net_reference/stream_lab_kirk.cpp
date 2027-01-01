/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
/* stream_lab.h with Kirk's streams (network_streams.cpp, sequence_window.cpp,
crc.cpp), the stream storage of his network_memory_initialize.cpp, a heap
of malloc's blocks in place of the network heap, and the clock fixed. */
#include "base_definitions.h"
#include "bitstream.h"
#include "bitstream_reading_and_writing.h"
#include "bitstream_vectors.h"
#include "network_message_types.h"
#include "message_type_and_size.h"
#include "network_configuration_records.h"
#include "network_streams.h"
#include "link_connection.h"
#include "globals.h"
#include "data_array.h"
#include <stdlib.h>
#include <string.h>

extern "C" {
#include "stream_lab.h"
}

byte g_network_empty_identifier[12];
#include <xtl.h>
byte g_network_time_is_fixed;
int g_network_time_fixed_value;
DWORD GetTickCount(void) { return (DWORD)g_network_time_fixed_value; }
int network_session_time_since_start(const s_session_id *) { return 777; }
char *csprintf_256(char *buffer, const char *, ...) { return buffer; }
int network_clock_elapsed(int start_time) { return g_network_time_fixed_value - start_time; }
s_network_configuration g_network_configuration;
s_record_pool *g_player_records_unused;

/* the network heap: malloc's blocks */
class c_lab_allocator : public c_allocator
{
public:
	virtual void release(void *block, int size) { free(block); }
	virtual bool get_info(void *block, void *size_out) { return block != 0; }
	virtual void *allocate(int size, int first_option, int second_option) { return malloc(size); }
	virtual void compact(int size) {}
};
static c_lab_allocator lab_allocator;
static s_allocator_globals lab_heap_globals;
s_network_heap_globals g_network_heap;
void *network_heap_allocate(int size)
{
	void *block = lab_allocator.allocate(size, 0, 0);
	if (block)
		lab_heap_globals.count++;
	return block;
}

/* K network_memory_initialize.cpp's stream storage */
static inline void stream_window_construct(s_sequence_window *window, int capacity)
{
	window->head = 0;
	window->count = 0;
	window->valid = false;
	window->capacity = capacity;
}
class c_acknowledgement_stream_storage : public c_network_acknowledgement_stream
{
public:
	c_acknowledgement_stream_storage()
	{
		m_receive_window.size = k_sent_packet_window_size;
		stream_window_construct(&m_receive_window, k_sent_packet_window_size);
		m_send_window.size = k_sent_packet_window_size;
		stream_window_construct(&m_send_window, k_sent_packet_window_size);
		m_active = false;
		m_owner = 0;
	}
};
class c_message_stream_storage : public c_network_message_stream
{
public:
	c_message_stream_storage()
	{
		m_outgoing_window.size = k_stream_window_size;
		stream_window_construct(&m_outgoing_window, k_stream_window_size);
		m_incoming_window.size = k_stream_window_size;
		stream_window_construct(&m_incoming_window, k_stream_window_size);
		m_active = false;
		m_owner = 0;
		codec_table = 0;
	}
};

static c_network_message_type_table table;
static c_acknowledgement_stream_storage acknowledgement[2];
static c_message_stream_storage message[2];

void lab_initialize(void)
{
	lab_heap_globals.allocator = &lab_allocator;
	g_network_heap.allocator = &lab_heap_globals;
	memset(&table, 0, sizeof(table));
	network_message_types_register_discovery(&table);
	network_message_types_register_connection(&table);
	network_message_types_register_join_and_host(&table);
	network_message_types_register_session_membership(&table);
	network_message_types_register_view_establishment(&table);
	network_message_types_register_test(&table);
	network_message_types_register_synchronous(&table);
	/* K network_tuning_defaults.cpp, the fields the streams read */
	g_network_configuration.sequence_clock_rate = 20;
	g_network_configuration.stale_ack_tolerance = 64;
	g_network_configuration.loss_sequence_gap = 3;
	g_network_configuration.extra_message_retention_time = 5000;
	g_network_configuration.rtt_average_shift = 3;
	g_network_configuration.rtt_deviation_shift = 2;
	g_network_configuration.rtt_deviation_multiplier = 4;
	g_network_configuration.minimum_timeout_margin_time = 80;
	g_network_configuration.minimum_retransmission_time = 150;
	g_network_configuration.initial_minimum_reply_time = 9999;
	g_network_configuration.initial_average_reply_time = 150;
	g_network_configuration.initial_reply_deviation_time = 1000;
	g_network_configuration.initial_retransmission_time = 200;
	g_network_configuration.backoff_increase_time = 100;
	g_network_configuration.maximum_backoff_time = 700;
	g_network_configuration.backoff_decrease_time = 200;
	g_network_configuration.late_message_rtt_multiplier = 3.0f;
	g_network_configuration.late_message_padding_time = 400;
}

void lab_clock_set(uint32_t now)
{
	g_network_time_is_fixed = 1;
	g_network_time_fixed_value = (int)now;
}

int lab_message_size(int type)
{
	return table.m_types[type].maximum_size;
}

void lab_side_reset(int side)
{
	acknowledgement_stream_reset((s_network_stream_header *)&acknowledgement[side]);
	acknowledgement[side].m_active = true;
	message_stream_reset((s_network_stream_header *)&message[side]);
	message[side].m_active = true;
	message[side].codec_table = &table;
}

void lab_side_has_data(int side, int *priority, int *ordinary, int *reliable)
{
	bool client_reliable = false;

	*priority = acknowledgement[side].has_data(&client_reliable);
	*reliable = client_reliable;
	client_reliable = false;
	*ordinary = message[side].has_data(&client_reliable);
	*reliable |= client_reliable;
}

int lab_side_send(int side, int reliable, unsigned char *buffer, int capacity)
{
	s_bitstream stream;
	int sequence = NONE, reserved[2], reserved_bits = 0, bits, size;

	if (reliable)
	{
		sequence = acknowledgement[side].allocate_sequence(g_network_time_fixed_value);
		if (sequence == NONE)
			return 0;
	}
	stream.data = buffer;
	stream.size_in_bytes = capacity;
	stream.byte_alignment = 8;
	stream.mode = _bitstream_mode_writing;
	memset(stream.data, 0, stream.size_in_bytes);
	stream.bit_position = 0;
	stream.checkpoint_count = 0;
	stream.error = false;
	stream.discarded_bit_count = 0;
	stream.rollback_count = 0;
	bits = capacity * 8;
	reserved[0] = acknowledgement[side].reserve_bits(bits, bits - reserved_bits);
	reserved_bits += reserved[0];
	reserved[1] = message[side].reserve_bits(bits, bits - reserved_bits);
	reserved_bits += reserved[1];
	reserved_bits++;
	if (reserved_bits > bits)
		return 0;
	reserved_bits -= reserved[0];
	acknowledgement[side].write_packet(sequence, &stream, reserved[0], reserved_bits);
	if ((stream.size_in_bytes << 3) - stream.bit_position < reserved_bits)
		return 0;
	reserved_bits -= reserved[1];
	message[side].write_packet(sequence, &stream, reserved[1], reserved_bits);
	if ((stream.size_in_bytes << 3) - stream.bit_position < reserved_bits)
		return 0;
	stream_write_bit(&stream, false);
	size = (stream.bit_position + 7) / 8;
	if (size % 8)
		size += 8 - size % 8;
	if (sequence != NONE)
		acknowledgement_stream_set_packet_size(&acknowledgement[side], sequence, size + 45);
	return size;
}

static void events(int side, lab_event_function event)
{
	int retired_event, retired_sequence, kind, sequence, size, elapsed;

	while (acknowledgement_stream_retire_oldest(&acknowledgement[side], false, &retired_event, &retired_sequence))
		;
	for (kind = acknowledgement[side].get_next_event(&sequence, &size, &elapsed); kind != _packet_event_none;
		kind = acknowledgement[side].get_next_event(&sequence, &size, &elapsed))
	{
		if (event)
			event(side, kind, sequence, size, elapsed);
		if (kind == _packet_event_delivered || kind == _packet_event_early_turn || kind == _packet_event_lost)
			message[side].packet_retired(sequence, kind != _packet_event_lost);
	}
}

void lab_side_events(int side, lab_event_function event)
{
	events(side, event);
}

int lab_side_receive(int side, unsigned char *buffer, int size, lab_message_function on_message)
{
	static unsigned char decoded[0x10000];
	s_bitstream stream;
	int sequence = NONE, status;

	stream.byte_alignment = 1;
	stream_set_buffer(&stream, buffer, size);
	stream.mode = _bitstream_mode_reading;
	stream.bit_position = 0;
	stream.checkpoint_count = 0;
	stream.error = false;
	if (bitstream_read_number(&stream, 32) == k_debug_marker)
		stream.error = true;
	else
	{
		stream.bit_position = 0;
		stream.error = false;
	}
	status = acknowledgement[side].read_packet(&sequence, &stream);
	if (status == _packet_read_done)
		status = message[side].read_packet(&sequence, &stream);
	if (status == _packet_read_done && bitstream_read_flag(&stream))
		status = _packet_read_malformed;
	if (stream_overflowed(&stream))
		status = _packet_read_malformed;
	if (status != _packet_read_done && status != _packet_read_discard_rest)
		return 0;
	events(side, NULL);
	acknowledgement[side].mark_received(sequence);
	{
		int type, message_size;

		while (message_stream_read_message((s_network_stream_header *)&message[side], &type, &message_size, decoded))
			on_message(side, type, message_size, decoded);
	}
	return 1;
}

void lab_side_queue(int side, int type, int size, void const *record)
{
	message_stream_queue_message(&message[side], type, size, record);
}

void lab_side_state(int side, int32_t *values, int count)
{
	c_network_acknowledgement_stream const *a = &acknowledgement[side];
	c_network_message_stream const *m = &message[side];
	int32_t all[16];

	all[0] = a->m_send_window.newest;
	all[1] = a->m_send_window.last_retired;
	all[2] = a->m_last_processed_sequence;
	all[3] = a->m_highest_acknowledged_sequence;
	all[4] = a->m_receive_window.newest;
	all[5] = a->m_receive_window.last_retired;
	all[6] = a->m_round_trip_average;
	all[7] = a->m_round_trip_minimum;
	all[8] = a->m_timeout;
	all[9] = a->m_backoff;
	all[10] = a->m_outstanding_bytes;
	all[11] = m->m_outgoing_window.newest;
	all[12] = m->m_outgoing_window.last_retired;
	all[13] = m->m_incoming_window.newest;
	all[14] = m->m_incoming_window.last_retired;
	all[15] = a->has_error * 2 + m->has_error;
	memcpy(values, all, sizeof(int32_t) * (size_t)(count < 16 ? count : 16));
}
