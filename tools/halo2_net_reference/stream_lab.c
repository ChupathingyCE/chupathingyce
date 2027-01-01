/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
/* The scenario (stream_lab.h): two machines queue messages at random
(small ones, and saved-game pieces of many fragments), send whenever a
stream has data, with packets of random capacity, over a wire that loses
some packets and delays the rest by random times (so they also come out
of order). It prints every packet's bytes, every event and every message
that comes out, so Kirk's and our transcripts can be compared line for line.

Usage: stream_lab ROUNDS LOSS_PERCENT */
#include "stream_lab.h"
#include "network_messages_halo2.h"
#include "simulation_update_halo2.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t rng = 0x2545F4914F6CDD1DULL;
static uint32_t next(void)
{
	rng ^= rng << 13;
	rng ^= rng >> 7;
	rng ^= rng << 17;
	return (uint32_t)(rng >> 16);
}

enum { WIRE = 256, PACKET = 0x600 };

struct in_flight
{
	int used, to;
	uint32_t due;
	int size;
	unsigned char bytes[PACKET];
};

static struct in_flight wire[WIRE];
static long messages_out[2], packets_sent[2], packets_lost, packets_refused;

static uint32_t checksum(void const *data, int size)
{
	unsigned char const *bytes = data;
	uint32_t hash = 2166136261U;
	int i;

	for (i = 0; i < size; i++)
		hash = (hash ^ bytes[i]) * 16777619U;
	return hash;
}

static void on_message(int side, int type, int size, void const *message)
{
	messages_out[side]++;
	printf("  message to %d: type %d, %d bytes, %08x\n", side, type, size, checksum(message, size));
}

static void on_event(int side, int event, int sequence, int size, int elapsed)
{
	printf("  event %d: %d, packet %d, %d bytes, %d ms\n", side, event, sequence, size, elapsed);
}

static void queue_random(int side)
{
	static unsigned char record[0x10000];
	static int const types[] = { _network_halo2_message_connect_request, _network_halo2_message_connect_establish,
		_network_halo2_message_connect_closed, _network_halo2_message_leave_session, _network_halo2_message_synchronous_gamestate,
		_network_halo2_message_synchronous_gamestate };
	int type = types[next() % (sizeof(types) / sizeof(types[0]))], size = lab_message_size(type), i;

	for (i = 0; i < size; i++)
		record[i] = (unsigned char)next();
	if (type == _network_halo2_message_connect_closed)
	{
		int32_t reason = (int32_t)(next() % 18); /* (a reason out of range: the decoder refuses it, and the stream fails) */

		memcpy(record + 8, &reason, 4);
	}
	if (type == _network_halo2_message_synchronous_gamestate)
	{
		int32_t payload = (int32_t)(next() % 300);

		memcpy(record + 4, &payload, 4);
		size = SIMULATION_HALO2_GAMESTATE_HEADER_SIZE + payload;
	}
	printf("  queue %d: type %d, %d bytes, %08x\n", side, type, size, checksum(record, size));
	lab_side_queue(side, type, size, record);
}

static void print_state(int side)
{
	int32_t values[16];
	int i;

	lab_side_state(side, values, 16);
	printf("state %d:", side);
	for (i = 0; i < 16; i++)
		printf(" %ld", (long)values[i]);
	printf("\n");
}

int main(int argc, char **argv)
{
	int rounds = argc > 1 ? atoi(argv[1]) : 2000, loss = argc > 2 ? atoi(argv[2]) : 10, round, side, i;
	uint32_t now = 0x7FFF0000U + (next() % 100000); /* (the clock wraps as the rounds run) */
	static unsigned char buffer[PACKET];

	lab_initialize();
	lab_clock_set(now);
	lab_side_reset(0);
	lab_side_reset(1);
	for (round = 0; round < rounds; round++)
	{
		now += 1 + next() % 30;
		lab_clock_set(now);
		printf("round %d\n", round);
		for (i = 0; i < WIRE; i++)
		{
			if (wire[i].used && (int32_t)(now - wire[i].due) >= 0)
			{
				int accepted = lab_side_receive(wire[i].to, wire[i].bytes, wire[i].size, on_message);

				printf("  in %d: %d bytes, %s\n", wire[i].to, wire[i].size, accepted ? "accepted" : "refused");
				packets_refused += !accepted;
				wire[i].used = 0;
			}
		}
		for (side = 0; side < 2; side++)
		{
			int priority, ordinary, reliable;

			if (next() % 6 == 0 && round < rounds - 400)
				queue_random(side);
			lab_side_has_data(side, &priority, &ordinary, &reliable);
			if (priority || ordinary)
			{
				static int const capacities[] = { 1296, 1296, 1296, 200, 64 };
				int capacity = capacities[next() % 5], size = lab_side_send(side, reliable, buffer, capacity);

				printf("  out %d: %s%s%s, capacity %d: %d bytes, %08x\n", side, priority ? "priority " : "", ordinary ? "ordinary " : "",
					reliable ? "reliable" : "unnumbered", capacity, size, checksum(buffer, size));
				if (size > 0)
				{
					packets_sent[side]++;
					if ((int)(next() % 100) < loss)
						packets_lost++;
					else
					{
						for (i = 0; i < WIRE && wire[i].used; i++)
							;
						if (i < WIRE)
						{
							wire[i].used = 1;
							wire[i].to = !side;
							wire[i].due = now + 5 + next() % 60;
							wire[i].size = size;
							memcpy(wire[i].bytes, buffer, (size_t)size);
						}
					}
				}
			}
			lab_side_events(side, on_event);
		}
	}
	print_state(0);
	print_state(1);
	printf("packets %ld and %ld sent, %ld lost, %ld refused; messages %ld and %ld out\n", packets_sent[0], packets_sent[1], packets_lost,
		packets_refused, messages_out[0], messages_out[1]);
	return 0;
}
