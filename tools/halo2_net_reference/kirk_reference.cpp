/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
/* Kirk's encoders beside ours: every ported message type encoded from the
same bytes by both, then decoded by both, and random streams decoded by both. */
#include "base_definitions.h"
#include "bitstream.h"
#include "bitstream_reading_and_writing.h"
#include "network_message_types.h"
#include "message_type_and_size.h"
#include "data_array.h"
#include "globals.h"
#include "player_datum.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

extern "C" {
#include "bitstream_halo2.h"
#include "network_messages_halo2.h"
#include "simulation_update_halo2.h"
}

byte g_network_empty_identifier[12];
#include <xtl.h>
DWORD GetTickCount(void) { return 12345; }
int network_session_time_since_start(const s_session_id *) { return 777; }
char *csprintf_256(char *buffer, const char *, ...) { return buffer; }

static uint32_t our_local(void) { return 12345; }
static int32_t our_session(struct network_halo2_session_id const *) { return 777; }

static uint64_t rng = 0x9E3779B97F4A7C15ULL;
static uint32_t next(void)
{
	rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
	return (uint32_t)(rng >> 16);
}

enum { CAPACITY = 0x10000, RECORD = 0x10000 };
alignas(8) static unsigned char record[RECORD], kirk_bytes[CAPACITY], our_bytes[CAPACITY];
alignas(8) static unsigned char kirk_record[RECORD], our_record[RECORD];

static void put16(int offset, int value) { int16_t v = (int16_t)value; memcpy(record + offset, &v, 2); }
static void put32(int offset, int value) { memcpy(record + offset, &value, 4); }

static void put8(int offset, int value) { record[offset] = (unsigned char)value; }
#define BOOL01(offset) put8((offset), record[(offset)] & 1)

/* the counts the encoders loop on, in range (both get the same bytes) */
static void sanitize(int type)
{
	/* (Kirk's bool fields hold 0 or 1: any other byte is undefined in C++) */
	int i;
	switch (type)
	{
	case _network_halo2_message_ping:
		BOOL01(8);
		break;
	case _network_halo2_message_test:
		BOOL01(0);
		break;
	case _network_halo2_message_host_decline:
		BOOL01(8); BOOL01(9); BOOL01(10);
		break;
	case _network_halo2_message_election_refuse:
		BOOL01(0xC);
		break;
	case _network_halo2_message_join_request:
		put32(0xC, (int)(next() % 17));
		put32(0xC + 0x154, (int)(next() % 4));
		BOOL01(0xC + 0x14C);
		break;
	case _network_halo2_message_election:
		put32(8 + 0x54, (int)(next() % 17));
		break;
	case _network_halo2_message_membership_update:
		put16(0x10, (int)(next() % 33));
		put16(0x12, (int)(next() % 33));
		if (next() % 2)
			put32(0xC, -1);
		for (i = 0; i < 32; i++)
		{
			int change = 0x14 + i * 0x104, properties = change + 0x2C;
			BOOL01(properties + 0); BOOL01(properties + 0x62); BOOL01(properties + 0x6C);
			BOOL01(properties + 0x8C); BOOL01(properties + 0xD0);
		}
		break;
	case _network_halo2_message_time_synchronize:
		put16(0x18, (int)(next() % 2));
		break;
	case _network_halo2_message_synchronous_update:
		/* (the roster's changes: a count the encoders loop on) */
		put32(0xE38, (int)(next() % 4));
		BOOL01(0xDD0); BOOL01(0x403C);
		for (i = 0; i < 4; i++)
			BOOL01(0xE3C + i * 0xC8 + 0x24);
		break;
	case _network_halo2_message_synchronous_actions:
		BOOL01(8);
		break;
	case _network_halo2_message_synchronous_gamestate:
		put32(4, (int)(next() % 300));
		break;
	case _network_halo2_message_view_establishment:
		if (next() % 2)
			put32(4, -1);
		break;
	}
}

static int failures;

static int32_t object_count(void) { return 2048; }
static int player_identifier(int32_t slot, int16_t *identifier)
{
	*identifier = (int16_t)(0x8000 + slot * 3);
	return 1;
}

int main(int argc, char **argv)
{
	int iterations = argc > 1 ? atoi(argv[1]) : 200;
	static c_network_message_type_table kirk;
	static struct network_halo2_message_table ours;
	struct network_halo2_message_clocks clocks = { our_local, our_session };
	int type, types = 0;

	memset(&kirk, 0, sizeof(kirk));
	network_message_types_register_discovery(&kirk);
	network_message_types_register_connection(&kirk);
	network_message_types_register_join_and_host(&kirk);
	network_message_types_register_session_membership(&kirk);
	network_message_types_register_view_establishment(&kirk);
	network_message_types_register_test(&kirk);
	network_message_types_register_synchronous(&kirk);
	/* the tables the action decoder reads: 2048 objects, and players whose identifiers are 0x8000 and up */
	{
		static s_record_pool objects, players;
		static byte player_data[16 * sizeof(s_player_datum)];
		struct simulation_halo2_game game = { object_count, player_identifier };

		objects.maximum_count = 2048;
		players.maximum_count = 16;
		players.size = sizeof(s_player_datum);
		players.data = player_data;
		for (int slot = 0; slot < 16; slot++)
			((s_player_datum *)(player_data + slot * sizeof(s_player_datum)))->identifier = (short)(0x8000 + slot * 3);
		g_object_headers = &objects;
		g_player_records = &players;
		simulation_halo2_set_game(&game);
	}
	network_messages_halo2_register(&ours);
	network_messages_halo2_set_clocks(&clocks);

	for (type = 0; type < NETWORK_HALO2_MESSAGE_TYPE_COUNT; type++)
	{
		struct network_halo2_message_type const *mine = &ours.types[type];
		s_message_type const *theirs = &kirk.m_types[type];
		int i, encoded = 0, accepted = 0, decoded_random = 0, accepted_random = 0;

		if (!mine->initialized)
			continue;
		types++;
		/* (the broadcast reply carries the session description: not ported, not compared) */
		if (!theirs->initialized || theirs->maximum_size != mine->maximum_size || theirs->minimum_size != mine->minimum_size ||
			strcmp(theirs->name, mine->name))
		{
			printf("FAIL %s: size %ld/%ld against Kirk's %s %ld/%ld\n", mine->name, (long)mine->minimum_size, (long)mine->maximum_size,
				theirs->initialized ? theirs->name : "(none)", (long)theirs->minimum_size, (long)theirs->maximum_size);
			failures++;
			continue;
		}
		for (i = 0; i < iterations; i++)
		{
			s_bitstream k;
			struct bitstream_halo2 o;
			int size = mine->maximum_size, j;
			int kirk_type = 0, kirk_size = 0;
			int32_t our_type = 0;
			bool kirk_ok;
			int our_ok;

			for (j = 0; j < size; j++)
				record[j] = (unsigned char)next();
			/* (some runs with small values, so the branches on NONE and zero are taken) */
			if (i % 3 == 0)
				for (j = 0; j < size; j++)
					record[j] = (next() % 4 == 0) ? 0xFF : (next() % 2 ? 0 : record[j] & 3);
			sanitize(type);
			/* (a variable-size message's size: its header and what follows) */
			if (mine->flags)
			{
				int32_t payload;

				memcpy(&payload, record + 4, 4);
				size = SIMULATION_HALO2_GAMESTATE_HEADER_SIZE + payload;
			}

			/* encode: Kirk's header and body, ours */
			memset(&k, 0, sizeof(k));
			stream_set_buffer(&k, kirk_bytes, CAPACITY);
			k.byte_alignment = 1;
			k.mode = _bitstream_mode_writing;
			memset(kirk_bytes, 0, CAPACITY);
			network_message_write_header(&k, type, size);
			theirs->encode(&k, size, record);
			memset(&o, 0, sizeof(o));
			bitstream_halo2_set_buffer(&o, our_bytes, CAPACITY);
			bitstream_halo2_begin_writing(&o, 1);
			network_messages_halo2_encode_sized(&ours, &o, type, size, record);
			if (k.bit_position != o.bit_position || memcmp(kirk_bytes, our_bytes, CAPACITY))
			{
				printf("FAIL %s: encoding %d differs (%ld bits against Kirk's %ld)\n", mine->name, i, (long)o.bit_position, (long)k.bit_position);
				failures++;
				break;
			}
			encoded++;

			/* decode what was written, both ways */
			{
				int bytes = (o.bit_position + 7) / 8;

				stream_set_buffer(&k, kirk_bytes, bytes);
				k.mode = _bitstream_mode_reading;
				memset(kirk_record, 0, RECORD);
				kirk_ok = network_message_read_header(&k, &kirk_type, &kirk, &kirk_size) &&
					theirs->decode(&k, kirk_size, kirk_record);
				bitstream_halo2_set_buffer(&o, our_bytes, bytes);
				o.mode = _bitstream_halo2_mode_reading;
				memset(our_record, 0, RECORD);
				our_ok = network_messages_halo2_decode(&ours, &o, &our_type, our_record, RECORD);
				if ((kirk_ok != 0) != (our_ok != 0) || memcmp(kirk_record, our_record, size) || k.bit_position != o.bit_position)
				{
					printf("FAIL %s: decoding %d differs (ours %d, Kirk's %d)\n", mine->name, i, our_ok, (int)kirk_ok);
					failures++;
					break;
				}
				accepted += our_ok != 0;
			}

			/* decode random bits after a good header, both ways */
			{
				int bytes = 3 + (int)(next() % 400);

				for (j = 0; j < bytes; j++)
					kirk_bytes[j] = our_bytes[j] = (unsigned char)next();
				memset(&k, 0, sizeof(k));
				stream_set_buffer(&k, kirk_bytes, bytes);
				k.mode = _bitstream_mode_writing;
				/* (the header: this type and its size, over the random bits' first 24) */
				kirk_bytes[0] = our_bytes[0] = (unsigned char)type;
				kirk_bytes[1] = our_bytes[1] = (unsigned char)size;
				kirk_bytes[2] = our_bytes[2] = (unsigned char)(size >> 8);
				stream_set_buffer(&k, kirk_bytes, bytes);
				k.mode = _bitstream_mode_reading;
				memset(kirk_record, 0, RECORD);
				kirk_ok = network_message_read_header(&k, &kirk_type, &kirk, &kirk_size) &&
					theirs->decode(&k, kirk_size, kirk_record);
				bitstream_halo2_set_buffer(&o, our_bytes, bytes);
				o.mode = _bitstream_halo2_mode_reading;
				memset(our_record, 0, RECORD);
				our_ok = network_messages_halo2_decode(&ours, &o, &our_type, our_record, RECORD);
				if ((kirk_ok != 0) != (our_ok != 0) || memcmp(kirk_record, our_record, size) || k.bit_position != o.bit_position)
				{
					printf("FAIL %s: random decoding %d differs (ours %d, Kirk's %d)\n", mine->name, i, our_ok, (int)kirk_ok);
					failures++;
					break;
				}
				decoded_random++;
				accepted_random += our_ok != 0;
			}
		}
		printf("type %2d %-20s size 0x%04x: %d encoded (%d decoded back), %d random decoded (%d accepted), Kirk's bytes\n", type, mine->name,
			(unsigned)mine->maximum_size, encoded, accepted, decoded_random, accepted_random);
	}

	/* the raw stream: random writes of numbers, bits and buffers at every alignment, then the reads */
	{
		int round, before = failures;

		for (round = 0; round < iterations * 10; round++)
		{
			s_bitstream k;
			struct bitstream_halo2 o;
			int capacity = 1 + (int)(next() % 64), step;
			alignas(8) unsigned char source[64];

			memset(kirk_bytes, 0, CAPACITY);
			memset(our_bytes, 0, CAPACITY);
			memset(&k, 0, sizeof(k));
			stream_set_buffer(&k, kirk_bytes, capacity);
			k.mode = _bitstream_mode_writing;
			bitstream_halo2_set_buffer(&o, our_bytes, capacity);
			bitstream_halo2_begin_writing(&o, 1);
			for (step = 0; step < 12; step++)
			{
				int what = (int)(next() % 3), j;
				uint32_t value = next() | (next() << 16);
				int bits = 1 + (int)(next() % 32);

				for (j = 0; j < 64; j++)
					source[j] = (unsigned char)next();
				if (what == 0)
				{
					bitstream_write_number(&k, value & (bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1)), bits);
					bitstream_halo2_write_number(&o, value & (bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1)), bits);
				}
				else if (what == 1)
				{
					stream_write_bit(&k, value & 1);
					bitstream_halo2_write_bit(&o, value & 1);
				}
				else
				{
					bits = 1 + (int)(next() % 200);
					bitstream_write_buffer(&k, source, bits);
					bitstream_halo2_write_buffer(&o, source, bits);
				}
			}
			/* (Kirk's words may run past a buffer that isn't a whole number of words: only the capacity is compared) */
			if (k.bit_position != o.bit_position || memcmp(kirk_bytes, our_bytes, capacity))
			{
				printf("FAIL raw stream round %d: the writes differ\n", round);
				failures++;
				break;
			}
			stream_set_buffer(&k, kirk_bytes, capacity);
			bitstream_halo2_set_buffer(&o, our_bytes, capacity);
			for (step = 0; step < 12; step++)
			{
				int what = (int)(next() % 3);
				int bits = 1 + (int)(next() % 32);

				if (what == 0)
				{
					uint32_t kv = bitstream_read_number(&k, bits), ov = bitstream_halo2_read_number(&o, bits);
					if (kv != ov)
					{
						printf("  read_number(%d) at %ld of %d bytes: %08x against Kirk's %08x\n", bits, (long)o.bit_position - bits, capacity, ov, kv);
						failures++;
					}
				}
				else if (what == 1)
				{
					if ((bitstream_read_flag(&k) != 0) != (bitstream_halo2_read_flag(&o) != 0))
						failures++;
				}
				else
				{
					alignas(8) unsigned char a[72], b[72];

					memset(a, 0x5A, sizeof(a));
					memset(b, 0x5A, sizeof(b));
					bits = 1 + (int)(next() % 200);
					bitstream_read_buffer(&k, a, bits);
					bitstream_halo2_read_buffer(&o, b, bits);
					if (memcmp(a, b, (bits + 7) / 8 + 4 <= 72 ? (bits + 7) / 8 + 4 : 72))
					{
						printf("  read_buffer(%d) at %ld of %d bytes differs\n", bits, (long)o.bit_position - bits, capacity);
						failures++;
					}
				}
				if (k.bit_position != o.bit_position || (bitstream_has_failed(&k) != 0) != (bitstream_halo2_has_failed(&o) != 0))
				{
					printf("  position %ld/%ld failed %d/%d\n", (long)o.bit_position, (long)k.bit_position, bitstream_halo2_has_failed(&o), (int)bitstream_has_failed(&k));
					failures++;
				}
			}
			if (failures != before)
			{
				printf("FAIL raw stream round %d: the reads differ\n", round);
				break;
			}
		}
		printf("raw stream: %d rounds of writes and reads, Kirk's bytes\n", round);
	}
	printf("%d types, %d failures\n", types, failures);
	return failures ? 1 : 0;
}
