/*
DELTA_MUTATORS_TEST.C

Delta Peer's MUTATORS (docs/delta/peer.md, Mutators), host to client: a
host's set reaches a client whole, in pieces; a new set replaces it; a lost
piece comes again with the next pass; a set of none is said; a machine
without the mutators' room says nothing of them, and is sent none; and the
wire's reader refuses what is not a piece (tools/test_delta_mutators.py builds
and runs it).
*/

#include "../src/delta_peer.h"

#include <stdio.h>
#include <string.h>

enum
{
	HOST_IPV4 = 0x0100007F,
	CLIENT_IPV4 = 0x0300007F,
	CLIENT_PORT = 40001,
	QUEUED_MAXIMUM = 64
};

static struct delta_peer host, client;
static struct delta_peer_mutators host_mutators, client_mutators;
static int failures;

#define CHECK(condition) \
	do \
	{ \
		if (!(condition)) \
		{ \
			printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

struct queue
{
	int count;
	int sizes[QUEUED_MAXIMUM];
	unsigned char datagrams[QUEUED_MAXIMUM][DELTA_WIRE_MAXIMUM_DATAGRAM];
};

static struct queue from_host, from_client;
/* (the host's MUTATORS dropped on the way: the next one's piece offset, -1 none) */
static long drop_offset = -1;

static void keep(void *context, delta_u32 ipv4, unsigned short port, const unsigned char *data, int size)
{
	struct queue *queue = context;

	(void)ipv4;
	(void)port;
	if (queue->count < QUEUED_MAXIMUM && size > 0 && size <= DELTA_WIRE_MAXIMUM_DATAGRAM)
	{
		memcpy(queue->datagrams[queue->count], data, (size_t)size);
		queue->sizes[queue->count++] = size;
	}
}

static int dropped(const unsigned char *data, int size)
{
	struct delta_wire_header header;
	struct delta_wire_mutators piece;

	if (drop_offset < 0 || !delta_wire_read_header(data, size, &header) || header.type != _delta_message_mutators ||
		!delta_wire_read_mutators(data + DELTA_WIRE_HEADER_SIZE, header.length, &piece) ||
		piece.offset != (delta_u32)drop_offset)
	{
		return 0;
	}
	drop_offset = -1;
	return 1;
}

static void deliver(delta_u32 now)
{
	struct queue host_sent, client_sent;
	int round, index;

	for (round = 0; round < 4 && (from_host.count || from_client.count); round++)
	{
		host_sent = from_host;
		client_sent = from_client;
		from_host.count = 0;
		from_client.count = 0;
		for (index = 0; index < client_sent.count; index++)
			delta_peer_receive(&host, now, CLIENT_IPV4, CLIENT_PORT, client_sent.datagrams[index],
				client_sent.sizes[index]);
		for (index = 0; index < host_sent.count; index++)
		{
			if (!dropped(host_sent.datagrams[index], host_sent.sizes[index]))
				delta_peer_receive(&client, now, HOST_IPV4, DELTA_PEER_PORT, host_sent.datagrams[index],
					host_sent.sizes[index]);
		}
	}
	from_host.count = 0;
	from_client.count = 0;
}

static delta_u32 fixed_random(void *context)
{
	(void)context;
	return 0x12345678u;
}

static struct delta_peer_game_machine machines[2];
static signed char players[DELTA_PEER_MAXIMUM_PLAYERS];

/* a frame of both, and what they sent handed over */
static void frame(delta_u32 now)
{
	delta_peer_host_frame(&host, now, machines, 2, players);
	delta_peer_client_frame(&client, now, 1, HOST_IPV4, DELTA_PEER_PORT, 1, 1, players);
	deliver(now);
}

/* the two sessions begun, each with the mutators' room or not */
static void start(int host_room, int client_room)
{
	struct delta_peer_env env;
	struct delta_peer_local local;
	delta_u32 now;

	memset(&from_host, 0, sizeof(from_host));
	memset(&from_client, 0, sizeof(from_client));
	memset(&env, 0, sizeof(env));
	env.send_datagram = keep;
	env.random_number = fixed_random;
	memset(&local, 0, sizeof(local));
	local.capabilities = 1u << _delta_capability_platform;
	local.legacy_version = 44;
	delta_platform_policy_default(_delta_platform_pc_linux, &local.key);
	env.context = &from_host;
	delta_peer_initialize(&host, &env, &local);
	env.context = &from_client;
	delta_peer_initialize(&client, &env, &local);
	delta_peer_set_mutators(&host, host_room ? &host_mutators : NULL);
	delta_peer_set_mutators(&client, client_room ? &client_mutators : NULL);
	memset(machines, 0, sizeof(machines));
	machines[0].machine_index = 0;
	machines[0].local = 1;
	machines[1].machine_index = 1;
	machines[1].ipv4 = CLIENT_IPV4;
	memset(players, -1, sizeof(players));
	players[0] = 0;
	players[1] = 1;
	for (now = 1000; now < 1200; now += 16)
		frame(now);
}

static unsigned char set_a[2 * DELTA_WIRE_MUTATORS_CHUNK + 100];
static unsigned char set_b[DELTA_WIRE_MUTATORS_CHUNK * 4];

/* the client's word on its host's set: its answer, and whether the bytes
are those */
static int client_has(const unsigned char *bytes, int size)
{
	const unsigned char *held = NULL;
	int held_size = -1, format = 0;

	if (delta_peer_client_mutators(&client, &held, &held_size, &format) != 1)
		return 0;
	return held_size == size && format == 7 && (!size || !memcmp(held, bytes, (size_t)size));
}

static void test_a_set_and_another(void)
{
	delta_u32 now = 2000;
	int index;

	start(1, 1);
	CHECK(client.client_state == _delta_peer_client_delta);
	/* (none set: none said, the client not told any yet) */
	CHECK(delta_peer_client_mutators(&client, NULL, NULL, NULL) == 0);
	for (index = 0; index < (int)sizeof(set_a); index++)
		set_a[index] = (unsigned char)(index * 7);
	delta_peer_set_host_mutators(&host, set_a, (int)sizeof(set_a), 7);
	CHECK(!delta_peer_machine_mutators_sent(&host, now, 1));
	frame(now);
	CHECK(client_has(set_a, (int)sizeof(set_a)));
	/* (the machine has it once it went whole, a moment ago) */
	CHECK(!delta_peer_machine_mutators_sent(&host, now, 1));
	CHECK(delta_peer_machine_mutators_sent(&host, now + DELTA_PEER_MUTATORS_SETTLE, 1));
	/* (the same set again is nothing new) */
	delta_peer_set_host_mutators(&host, set_a, (int)sizeof(set_a), 7);
	CHECK(delta_peer_machine_mutators_sent(&host, now + DELTA_PEER_MUTATORS_SETTLE, 1));

	/* another: four pieces, at most DELTA_PEER_MUTATORS_PIECES_A_FRAME a
	frame; the last set is not played while it comes */
	for (index = 0; index < (int)sizeof(set_b); index++)
		set_b[index] = (unsigned char)(255 - index);
	delta_peer_set_host_mutators(&host, set_b, (int)sizeof(set_b), 7);
	now += 1000;
	frame(now);
	CHECK(client_has(set_b, (int)sizeof(set_b)));

	/* none */
	delta_peer_set_host_mutators(&host, NULL, 0, 7);
	now += 1000;
	frame(now);
	CHECK(client_has(NULL, 0));
}

static void test_a_lost_piece(void)
{
	delta_u32 now = 2000;
	int index;

	start(1, 1);
	for (index = 0; index < (int)sizeof(set_a); index++)
		set_a[index] = (unsigned char)(index * 3 + 1);
	drop_offset = DELTA_WIRE_MUTATORS_CHUNK;
	delta_peer_set_host_mutators(&host, set_a, (int)sizeof(set_a), 7);
	frame(now);
	CHECK(drop_offset < 0);
	CHECK(delta_peer_client_mutators(&client, NULL, NULL, NULL) == 0);
	/* (the next pass, DELTA_PEER_MUTATORS_INTERVAL on, brings it) */
	frame(now + DELTA_PEER_MUTATORS_INTERVAL / 2);
	CHECK(delta_peer_client_mutators(&client, NULL, NULL, NULL) == 0);
	frame(now + DELTA_PEER_MUTATORS_INTERVAL);
	CHECK(client_has(set_a, (int)sizeof(set_a)));
}

static void test_without_the_room(void)
{
	start(1, 0);
	delta_peer_set_host_mutators(&host, set_a, (int)sizeof(set_a), 7);
	frame(2000);
	/* (a client without it says nothing of them: never sent any, and has
	what it needs) */
	CHECK(!(host.peers[1].hello.modes & DELTA_WIRE_MODES_MUTATORS));
	CHECK(host.peers[1].used && host.peers[1].mutators_sent_generation == 0);
	CHECK(delta_peer_machine_mutators_sent(&host, 2000, 1));
	CHECK(delta_peer_client_mutators(&client, NULL, NULL, NULL) == -1);

	/* (a host without it says nothing of them: its client plays none) */
	start(0, 1);
	CHECK(client.client_state == _delta_peer_client_delta);
	CHECK(!(client.welcome.modes & DELTA_WIRE_MODES_MUTATORS));
	CHECK(delta_peer_client_mutators(&client, NULL, NULL, NULL) == -1);
}

static void test_the_wire(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	unsigned char bytes[DELTA_WIRE_MUTATORS_CHUNK];
	struct delta_wire_mutators piece, read;
	int size;

	memset(bytes, 0x33, sizeof(bytes));
	memset(&piece, 0, sizeof(piece));
	piece.version = DELTA_WIRE_MUTATORS_VERSION;
	piece.format = 7;
	piece.generation = 9;
	piece.total = DELTA_WIRE_MUTATORS_CHUNK + 10;
	piece.offset = DELTA_WIRE_MUTATORS_CHUNK;
	piece.length = 10;
	piece.bytes = bytes;
	size = delta_wire_write_mutators(data, 1, &piece);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_MUTATORS_SIZE + 10);
	CHECK(delta_wire_read_mutators(data + DELTA_WIRE_HEADER_SIZE, size - DELTA_WIRE_HEADER_SIZE, &read));
	CHECK(read.generation == 9 && read.total == piece.total && read.offset == piece.offset && read.length == 10 &&
		read.format == 7 && !memcmp(read.bytes, bytes, 10));
	/* (short of its piece) */
	CHECK(!delta_wire_read_mutators(data + DELTA_WIRE_HEADER_SIZE, size - DELTA_WIRE_HEADER_SIZE - 1, &read));
	/* (a length not the rest's, an offset not a chunk's, past the most, a
	generation 0, a version 0: none written) */
	piece.length = 9;
	CHECK(!delta_wire_write_mutators(data, 1, &piece));
	piece.length = 10;
	piece.offset = 5;
	CHECK(!delta_wire_write_mutators(data, 1, &piece));
	piece.offset = 0;
	piece.total = DELTA_WIRE_MUTATORS_MOST + 1;
	piece.length = DELTA_WIRE_MUTATORS_CHUNK;
	CHECK(!delta_wire_write_mutators(data, 1, &piece));
	piece.total = 0;
	piece.length = 0;
	piece.generation = 0;
	CHECK(!delta_wire_write_mutators(data, 1, &piece));
	piece.generation = 1;
	piece.version = 0;
	CHECK(!delta_wire_write_mutators(data, 1, &piece));
	/* (a set of none: no piece) */
	piece.version = DELTA_WIRE_MUTATORS_VERSION;
	size = delta_wire_write_mutators(data, 1, &piece);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_MUTATORS_SIZE);
	CHECK(delta_wire_read_mutators(data + DELTA_WIRE_HEADER_SIZE, size - DELTA_WIRE_HEADER_SIZE, &read) &&
		!read.total && !read.length);
	/* (the reader's refusals, by hand: a length past the rest) */
	data[DELTA_WIRE_HEADER_SIZE + 16] = 1;
	CHECK(!delta_wire_read_mutators(data + DELTA_WIRE_HEADER_SIZE, size - DELTA_WIRE_HEADER_SIZE + 1, &read));
}

int main(void)
{
	test_the_wire();
	test_a_set_and_another();
	test_a_lost_piece();
	test_without_the_room();
	if (failures)
	{
		printf("%d failed\n", failures);
		return 1;
	}
	printf("delta mutators: ok\n");
	return 0;
}
