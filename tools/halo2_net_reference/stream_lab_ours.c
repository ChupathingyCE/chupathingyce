/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
/* stream_lab.h with our streams (network_streams_halo2.c) */
#include "stream_lab.h"
#include "network_streams_halo2.h"
#include <string.h>

#ifndef NONE
#define NONE -1
#endif

unsigned long system_milliseconds(void) { return 0; }

static struct network_halo2_message_table table;
static struct network_halo2_acknowledgement_stream acknowledgement[2];
static struct network_halo2_message_stream message[2];
static uint32_t clock_value;

static uint32_t lab_clock(void) { return clock_value; }

#define ACK network_halo2_acknowledgement_stream_methods
#define MSG network_halo2_message_stream_methods

void lab_initialize(void)
{
	int side;

	network_messages_halo2_register(&table);
	network_halo2_clock_set_source(lab_clock);
	for (side = 0; side < 2; side++)
	{
		network_halo2_acknowledgement_stream_construct(&acknowledgement[side]);
		network_halo2_message_stream_construct(&message[side]);
	}
}

void lab_clock_set(uint32_t now)
{
	clock_value = now;
	network_halo2_clock_fix(1);
}

int lab_message_size(int type)
{
	return table.types[type].maximum_size;
}

void lab_side_reset(int side)
{
	network_halo2_acknowledgement_stream_reset(&acknowledgement[side]);
	acknowledgement[side].active = 1;
	network_halo2_message_stream_reset(&message[side]);
	message[side].active = 1;
	message[side].codec_table = &table;
}

void lab_side_has_data(int side, int *priority, int *ordinary, int *reliable)
{
	int client_reliable = 0;

	*priority = ACK.has_data(&acknowledgement[side], &client_reliable);
	*reliable = client_reliable;
	client_reliable = 0;
	*ordinary = MSG.has_data(&message[side], &client_reliable);
	*reliable |= client_reliable;
}

int lab_side_send(int side, int reliable, unsigned char *buffer, int capacity)
{
	struct bitstream_halo2 stream;
	int32_t sequence = NONE, reserved[2], reserved_bits = 0, bits, size;

	if (reliable)
	{
		sequence = network_halo2_acknowledgement_stream_allocate_sequence(&acknowledgement[side], network_halo2_clock_now());
		if (sequence == NONE)
			return 0;
	}
	bitstream_halo2_set_buffer(&stream, buffer, capacity);
	bitstream_halo2_begin_writing(&stream, 8);
	bits = capacity * 8;
	reserved[0] = ACK.reserve_bits(&acknowledgement[side], bits, bits - reserved_bits);
	reserved_bits += reserved[0];
	reserved[1] = MSG.reserve_bits(&message[side], bits, bits - reserved_bits);
	reserved_bits += reserved[1];
	reserved_bits++;
	if (reserved_bits > bits)
		return 0;
	reserved_bits -= reserved[0];
	ACK.write_packet(&acknowledgement[side], sequence, &stream, reserved[0], reserved_bits);
	if (stream.size_in_bytes * 8 - stream.bit_position < reserved_bits)
		return 0;
	reserved_bits -= reserved[1];
	MSG.write_packet(&message[side], sequence, &stream, reserved[1], reserved_bits);
	if (stream.size_in_bytes * 8 - stream.bit_position < reserved_bits)
		return 0;
	bitstream_halo2_write_bit(&stream, 0);
	size = (stream.bit_position + 7) / 8;
	if (size % 8)
		size += 8 - size % 8;
	if (sequence != NONE)
		network_halo2_acknowledgement_stream_set_packet_size(&acknowledgement[side], sequence, size + 45);
	return size;
}

static void events(int side, lab_event_function event)
{
	int32_t retired_event, retired_sequence, kind, sequence, size, elapsed;

	while (network_halo2_acknowledgement_stream_retire_oldest(&acknowledgement[side], 0, &retired_event, &retired_sequence))
		;
	for (kind = network_halo2_acknowledgement_stream_get_next_event(&acknowledgement[side], &sequence, &size, &elapsed);
		kind != 0; kind = network_halo2_acknowledgement_stream_get_next_event(&acknowledgement[side], &sequence, &size, &elapsed))
	{
		if (event)
			event(side, kind, sequence, size, elapsed);
		if (kind == _network_halo2_packet_event_delivered || kind == _network_halo2_packet_event_early_turn ||
			kind == _network_halo2_packet_event_lost)
			MSG.packet_retired(&message[side], sequence, kind != _network_halo2_packet_event_lost);
	}
}

void lab_side_events(int side, lab_event_function event)
{
	events(side, event);
}

int lab_side_receive(int side, unsigned char *buffer, int size, lab_message_function on_message)
{
	static unsigned char decoded[0x10000];
	struct bitstream_halo2 stream;
	int32_t sequence = NONE, status;

	bitstream_halo2_set_buffer(&stream, buffer, size);
	stream.byte_alignment = 1;
	bitstream_halo2_begin_reading(&stream);
	status = ACK.read_packet(&acknowledgement[side], &sequence, &stream);
	if (status == _network_halo2_packet_read_done)
		status = MSG.read_packet(&message[side], &sequence, &stream);
	if (status == _network_halo2_packet_read_done && bitstream_halo2_read_flag(&stream))
		status = _network_halo2_packet_read_malformed; /* (the lab never pads) */
	if (bitstream_halo2_has_failed(&stream))
		status = _network_halo2_packet_read_malformed;
	if (status != _network_halo2_packet_read_done && status != _network_halo2_packet_read_discard_rest)
		return 0;
	events(side, NULL);
	network_halo2_acknowledgement_stream_mark_received(&acknowledgement[side], sequence);
	{
		int32_t type, message_size;

		while (network_halo2_message_stream_read_message(&message[side], &type, &message_size, decoded))
			on_message(side, type, message_size, decoded);
	}
	return 1;
}

void lab_side_queue(int side, int type, int size, void const *record)
{
	network_halo2_message_stream_queue_message(&message[side], type, size, record);
}

void lab_side_state(int side, int32_t *values, int count)
{
	struct network_halo2_acknowledgement_stream const *a = &acknowledgement[side];
	struct network_halo2_message_stream const *m = &message[side];
	int32_t all[16];

	all[0] = a->send_window.newest;
	all[1] = a->send_window.last_retired;
	all[2] = a->last_processed_sequence;
	all[3] = a->highest_acknowledged_sequence;
	all[4] = a->receive_window.newest;
	all[5] = a->receive_window.last_retired;
	all[6] = a->round_trip_average;
	all[7] = a->round_trip_minimum;
	all[8] = a->timeout;
	all[9] = a->backoff;
	all[10] = a->outstanding_bytes;
	all[11] = m->outgoing_window.newest;
	all[12] = m->outgoing_window.last_retired;
	all[13] = m->incoming_window.newest;
	all[14] = m->incoming_window.last_retired;
	all[15] = a->has_error * 2 + m->has_error;
	memcpy(values, all, sizeof(int32_t) * (size_t)(count < 16 ? count : 16));
}
