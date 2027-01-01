/*
ROUND_TRIP.C

Every registered Halo 2 message type, encoded from random records, decoded
and encoded again: the second encoding must be the first, bit for bit (a
decoded record is canonical), and every shorter stream must be refused.
Run by tools/test_halo2_net.py.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "bitstream_halo2.h"
#include "network_messages_halo2.h"
#include "simulation_update_halo2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t local_clock(void) { return 12345; }
static int32_t session_clock(struct network_halo2_session_id const *id) { (void)id; return 777; }

static uint64_t rng = 0x2545F4914F6CDD1DULL;
static uint32_t next(void)
{
	rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
	return (uint32_t)(rng >> 16);
}

enum { CAPACITY = 0x10000 };
static unsigned char record[CAPACITY], decoded[CAPACITY], first[CAPACITY], second[CAPACITY];

static int32_t object_count(void) { return 2048; }
static int player_identifier(int32_t slot, int16_t *identifier)
{
	*identifier = (int16_t)(0x8000 + slot * 3);
	return 1;
}

static int encode(struct network_halo2_message_table const *table, int type, void *message, unsigned char *bytes)
{
	struct bitstream_halo2 stream;
	int32_t size = table->types[type].maximum_size;

	memset(bytes, 0, CAPACITY);
	bitstream_halo2_set_buffer(&stream, bytes, CAPACITY);
	bitstream_halo2_begin_writing(&stream, 1);
	/* (a variable-size message: its header and its payload, a payload of under 300 bytes) */
	if (table->types[type].flags)
	{
		struct simulation_halo2_synchronous_gamestate *piece = (void *)message;

		piece->size = (int32_t)((uint32_t)piece->size % 300);
		size = SIMULATION_HALO2_GAMESTATE_HEADER_SIZE + piece->size;
	}
	network_messages_halo2_encode_sized(table, &stream, type, size, message);
	return bitstream_halo2_has_failed(&stream) ? -1 : stream.bit_position;
}

/* the message decoded whole: its decoder took it and the stream held every bit it read (some of Kirk's
decoders, like the Xbox's, leave that last check to the packet's reader) */
static int decode(struct network_halo2_message_table const *table, unsigned char const *bytes, int size, int type)
{
	struct bitstream_halo2 stream;
	int32_t read_type = -1;

	bitstream_halo2_set_buffer(&stream, bytes, size);
	stream.mode = _bitstream_halo2_mode_reading;
	memset(decoded, 0, sizeof(decoded));
	return network_messages_halo2_decode(table, &stream, &read_type, decoded, CAPACITY) && read_type == type &&
		!bitstream_halo2_has_failed(&stream);
}

int main(int argc, char **argv)
{
	int iterations = argc > 1 ? atoi(argv[1]) : 200;
	static struct network_halo2_message_table table;
	struct network_halo2_message_clocks clocks = { local_clock, session_clock };
	int type, types = 0, failures = 0;

	network_messages_halo2_register(&table);
	network_messages_halo2_set_clocks(&clocks);
	{
		struct simulation_halo2_game game = { object_count, player_identifier };

		simulation_halo2_set_game(&game);
	}
	for (type = 0; type < NETWORK_HALO2_MESSAGE_TYPE_COUNT; type++)
	{
		struct network_halo2_message_type const *entry = &table.types[type];
		int i, trips = 0, refusals = 0, failed = failures;

		if (!entry->initialized)
			continue;
		types++;
		for (i = 0; i < iterations && failures == failed; i++)
		{
			int bits, again, j, bytes, cut;

			/* a random record, and the record the decoder makes of its bytes: that one is canonical */
			for (j = 0; j < entry->maximum_size; j++)
				record[j] = (unsigned char)(i % 2 ? next() : next() & 1);
			bits = encode(&table, type, record, first);
			if (bits < 0)
			{
				printf("FAIL %s: encoding %d overflowed\n", entry->name, i);
				failures++;
				break;
			}
			bytes = (bits + 7) / 8;
			if (!decode(&table, first, bytes, type))
				continue; /* (a record the decoder refuses: its fields were out of range) */
			memcpy(record, decoded, entry->maximum_size);
			/* (twice: a time request carries the sender's clock, not the record's time) */
			bits = encode(&table, type, record, first);
			if (!decode(&table, first, (bits + 7) / 8, type))
				continue;
			memcpy(record, decoded, entry->maximum_size);
			bits = encode(&table, type, record, first);
			bytes = (bits + 7) / 8;
			if (!decode(&table, first, bytes, type) || memcmp(record, decoded, entry->maximum_size))
			{
				printf("FAIL %s: round trip %d lost the record\n", entry->name, i);
				failures++;
				break;
			}
			again = encode(&table, type, decoded, second);
			if (again != bits || memcmp(first, second, CAPACITY))
			{
				printf("FAIL %s: round trip %d encoded differently\n", entry->name, i);
				failures++;
				break;
			}
			trips++;
			/* every stream short of the whole message is refused */
			for (cut = 0; cut < bytes; cut += 1 + bytes / 16)
			{
				unsigned char cut_copy[CAPACITY];

				/* (the bits past the cut read as nothing: the stream stops there) */
				memcpy(cut_copy, first, cut);
				if (decode(&table, cut_copy, cut, type))
				{
					printf("FAIL %s: round trip %d decoded from %d of %d bytes\n", entry->name, i, cut, bytes);
					failures++;
					break;
				}
				refusals++;
			}
		}
		printf("type %2d %-20s %d round trips, %d short streams refused\n", type, entry->name, trips, refusals);
		if (!trips)
		{
			printf("FAIL %s: no record came back\n", entry->name);
			failures++;
		}
	}
	printf("%d types, %d failures\n", types, failures);
	return failures ? 1 : 0;
}
