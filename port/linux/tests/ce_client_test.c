/*
CE_CLIENT_TEST.C

Tests our client's side of Custom Edition 1.0.10's connection
(port/linux/src/ce_client.c) against our dedicated server's side of the
same wire (server/platform/ce_transport.c), in one process on a made-up
clock, with packets lost on the way: the handshake, the server's first
message, a join taken, payloads both ways in order, a refusal, "hold up",
and the ways a connection ends. Also the known values from our captures
of Custom Edition 1.0.10's server. Run by tools/test_ce_client.py.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "../src/ce_client.h"
#include "../../../server/platform/ce_messages.h"
#include "../../../server/platform/ce_transport.h"

#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) \
	do \
	{ \
		if (!(condition)) \
		{ \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

/* ---------- the made-up network: a queue each way, a share lost */

enum
{
	QUEUE = 512,
	TICK = 33,
};

struct queued
{
	int length;
	unsigned char data[CE_PACKET_SIZE + 32];
};

struct queue
{
	struct queued packets[QUEUE];
	int count;
};

static struct queue to_server, to_client;
static unsigned int now;
static unsigned int loss_random = 1;
/* out of 100 */
static int loss;
static struct sockaddr_in client_address;
static struct ce_client client;

/* what the client was given */
static unsigned char payloads[256][CE_PACKET_SIZE];
static int payload_lengths[256];
static int payload_reliable[256];
static int payload_count;

static void push(struct queue *queue, const unsigned char *packet, int length)
{
	if (loss && (int)(ce_random(&loss_random) % 100) < loss)
		return;
	if (queue->count == QUEUE || length <= 0 || length > (int)sizeof(queue->packets[0].data))
		return;
	memcpy(queue->packets[queue->count].data, packet, (size_t)length);
	queue->packets[queue->count].length = length;
	queue->count++;
}

static void server_send(void *context, const void *address, const unsigned char *packet, int length)
{
	(void)context;
	(void)address;
	push(&to_client, packet, length);
}

static void client_send(void *context, const unsigned char *packet, int length)
{
	(void)context;
	push(&to_server, packet, length);
}

static void client_payload(void *context, const unsigned char *payload, int length, int reliable)
{
	(void)context;
	if (payload_count < 256 && length <= CE_PACKET_SIZE)
	{
		memcpy(payloads[payload_count], payload, (size_t)length);
		payload_lengths[payload_count] = length;
		payload_reliable[payload_count] = reliable;
		payload_count++;
	}
}

static void notice(const char *format, const char *a)
{
	if (getenv("CE_CLIENT_TEST_VERBOSE"))
	{
		fprintf(stderr, format, a);
		fputc('\n', stderr);
	}
}

/* one tick: every packet on its way delivered, the clock on, both sides'
resends and timeouts */
static void tick(void)
{
	static struct queue taken;
	int index;

	taken = to_server;
	to_server.count = 0;
	for (index = 0; index < taken.count; index++)
		ce_transport_packet(taken.packets[index].data, taken.packets[index].length, &client_address, now);
	taken = to_client;
	to_client.count = 0;
	for (index = 0; index < taken.count; index++)
		ce_client_packet(&client, taken.packets[index].data, taken.packets[index].length, now);
	now += TICK;
	ce_transport_update(now);
	ce_client_tick(&client, now);
}

static void reset(int loss_percent, int accept)
{
	struct ce_event event;

	ce_transport_stop();
	ce_transport_start(server_send, NULL, notice);
	ce_transport_set_game("test", "bloodgulch", 16);
	ce_transport_set_accept(accept);
	ce_transport_set_hold_up(0, NULL, 0);
	while (ce_transport_next_event(&event))
		;
	memset(&to_server, 0, sizeof(to_server));
	memset(&to_client, 0, sizeof(to_client));
	memset(&client_address, 0, sizeof(client_address));
	client_address.sin_family = AF_INET;
	client_address.sin_addr.s_addr = htonl(0x7f000001);
	client_address.sin_port = htons(2303);
	loss = loss_percent;
	payload_count = 0;
	now += 100000;
}

/* the messages of a payload (the last one's bytes into out): the count */
static unsigned char last_message[CE_PACKET_SIZE];
static int last_message_length;

static void visit(void *context, const unsigned char *message, int length)
{
	(void)context;
	memcpy(last_message, message, (size_t)length);
	last_message_length = length;
}

static int last_type(int index)
{
	last_message_length = 0;
	if (ce_payload_messages(payloads[index], payload_lengths[index], visit, NULL) < 1 || last_message_length < 2)
		return -1;
	return last_message[last_message_length - 1];
}

static int wait_for(int (*done)(void), int ticks)
{
	while (ticks-- > 0)
	{
		if (done())
			return 1;
		tick();
	}
	return done();
}

static int connected(void)
{
	return client.state == CE_CLIENT_CONNECTED;
}

static int has_payload(void)
{
	return payload_count > 0;
}

static int is_closed(void)
{
	return client.state == CE_CLIENT_CLOSED;
}

static int all_acknowledged(void)
{
	return ce_client_unacknowledged(&client) == 0;
}

/* a join request as the 1.0.10 client sends it (its CD key field made up) */
static int join_request(unsigned char *out)
{
	static const char name[] = "Tester";
	int index;

	memset(out, 0, 146);
	out[0] = 1;
	memcpy(out + 1, "message in a bot", 16);
	memcpy(out + 35, "0123456789abcdef0123456789abcdef", 32);
	memset(out + 67, '7', 40);
	out[108] = 1;
	for (index = 0; name[index]; index++)
		out[109 + index * 2 + 1] = (unsigned char)name[index];
	memset(out + 133, 0xff, 4);
	out[139] = 0xff;
	out[140] = 0xff;
	out[141] = 0x12;
	out[142] = 0x34;
	out[143] = 0x56;
	out[144] = 0x78;
	out[145] = 14;
	return 146;
}

static int join_payload(unsigned char *out, int size)
{
	unsigned char message[300];
	struct ce_payload payload;
	int length = join_request(message);

	ce_payload_begin(&payload, out, size);
	ce_payload_put_message(&payload, message, length);
	memset(message, 0, sizeof(message));
	message[0] = 1;
	memcpy(message + 1, "bloodgulch", 10);
	message[257] = 21;
	ce_payload_put_message(&payload, message, 258);
	return ce_payload_end(&payload);
}

static int next_event(int type, struct ce_event *event)
{
	int ticks;

	for (ticks = 0; ticks < 600; ticks++)
	{
		while (ce_transport_next_event(event))
		{
			if (event->type == type)
				return 1;
		}
		tick();
	}
	return 0;
}

/* ---------- the tests */

static void test_capture_values(void)
{
	/* (made-up values, sealed and answered by tools/test_ce_joins.py's own
	cipher and challenge answer, which match our captures of Custom
	Edition 1.0.10: an agreed secret, a new client challenge's payload,
	and a challenge with its answer) */
	static const char sealed_hex[] = "01273bd7dd297a9d87114f4e45555290bfe984b12e5e795a1593590e29171a8a68972eeb";
	static const char plain_hex[] = "20c01e1010775726479757070000000000000000000020174627173656064000";
	static const unsigned char challenge[] = "mIRoSM|n1'n|]gj#6ij3P](1hqu&js-=";
	static const unsigned char answer[] = "!}i#sRva0uB$T!L#1tMRXSQ#'ycR}qd,";
	unsigned char sealed[64], plain[64], out[64], expected[CE_CHALLENGE_SIZE];
	unsigned int key[4], random = 5;
	int index, length;

	for (index = 0; index < 36; index++)
		sscanf(sealed_hex + index * 2, "%2hhx", &sealed[index]);
	for (index = 0; index < 32; index++)
		sscanf(plain_hex + index * 2, "%2hhx", &plain[index]);
	ce_key_from_secret(0x5a17, key);
	length = ce_open(key, sealed, 36, out, sizeof(out));
	CHECK(length == 32 && !memcmp(out, plain, 32));
	CHECK(ce_seal(key, plain, 32, out, sizeof(out)) == 36 && !memcmp(out, sealed, 36));
	CHECK(ce_challenge_valid(challenge));
	ce_challenge_answer(challenge, expected, &random);
	CHECK(ce_response_matches(expected, answer));
}

static void test_handshake_matches_capture_layout(void)
{
	unsigned char *first = to_server.packets[0].data;

	reset(0, 1);
	ce_client_start(&client, client_send, client_payload, NULL, 11, now);
	/* (the 1.0.10 client's first packet: 39 bytes, sequence 0, next 0, a
	valid challenge) */
	CHECK(to_server.count == 1 && to_server.packets[0].length == 39);
	CHECK(first[0] == 0xfe && first[1] == 0xfe && first[2] == 1 && !first[3] && !first[4] && !first[5] && !first[6]);
	CHECK(ce_challenge_valid(first + 7));
	tick();
	/* (the server's answer taken: ours is 59 bytes, sequence 1, next 1, the
	version last) */
	CHECK(client.state == CE_CLIENT_RESPONDING);
	CHECK(to_server.count == 1 && to_server.packets[0].length == 59);
	CHECK(first[2] == 3 && first[4] == 1 && first[6] == 1);
	CHECK(ce_read_u32_le(first + 55) == CE_CLIENT_VERSION);
	CHECK(wait_for(connected, 10));
	CHECK(client.out_sequence == 2 && client.in_sequence >= 2);
	ce_client_close(&client);
}

static void test_join_taken(int loss_percent)
{
	unsigned char payload[CE_PACKET_SIZE];
	struct ce_event event;
	int length, index, sent, received, previous;

	reset(loss_percent, 1);
	ce_client_start(&client, client_send, client_payload, NULL, 1234u + (unsigned int)loss_percent, now);
	CHECK(wait_for(connected, 400));
	/* (the server's first message: the challenge and the map's name) */
	CHECK(wait_for(has_payload, 400));
	CHECK(payload_count >= 1 && payload_reliable[0] && last_type(0) == CE_MESSAGE_NEW_CLIENT_CHALLENGE);
	CHECK(last_message_length > 18 && !strcmp((const char *)last_message + 18, "bloodgulch"));
	length = join_payload(payload, sizeof(payload));
	CHECK(length > 0 && ce_client_send(&client, payload, length, 1, now));
	CHECK(next_event(CE_EVENT_JOIN, &event) && !strcmp(event.name, "Tester"));
	/* (taken: a reliable first payload, a begin game) */
	{
		static const unsigned char begin[] = { 1, 0, 0, 0, 0, CE_MESSAGE_BEGIN_GAME };

		length = ce_payload_from_message(begin, sizeof(begin), payload, sizeof(payload));
		CHECK(ce_transport_accept(event.peer, payload, length));
	}
	{
		static const unsigned char loaded[] = { 1, CE_MESSAGE_CLIENT_LOADED };

		CHECK(ce_client_send_message(&client, loaded, sizeof(loaded), now));
	}
	CHECK(next_event(CE_EVENT_LOADED, &event));
	/* (reliable payloads from the server, each a counted message, all
	there once and in order however many are lost) */
	payload_count = 0;
	for (sent = 0, index = 0; sent < 40 && index < 3000; index++)
	{
		unsigned char message[6] = { 1, 0, 0, 0, (unsigned char)sent, CE_MESSAGE_POSTGAME_KEEP_ALIVE };

		length = ce_payload_from_message(message, sizeof(message), payload, sizeof(payload));
		if (ce_transport_send(event.peer, payload, length, 1))
			sent++;
		else
			tick();
	}
	for (index = 0; index < 600 && client.state == CE_CLIENT_CONNECTED; index++)
	{
		int reliable = 0, which;

		for (which = 0; which < payload_count; which++)
			reliable += payload_reliable[which] && last_type(which) == CE_MESSAGE_POSTGAME_KEEP_ALIVE;
		if (reliable >= 40)
			break;
		tick();
	}
	received = 0;
	previous = -1;
	for (index = 0; index < payload_count; index++)
	{
		if (payload_reliable[index] && last_type(index) == CE_MESSAGE_POSTGAME_KEEP_ALIVE)
		{
			CHECK(last_message[4] == previous + 1);
			previous = last_message[4];
			received++;
		}
	}
	CHECK(received == 40);
	/* (unreliable ones: the server's keep-alives, every 3 seconds) */
	{
		int unreliable = 0;

		/* (ours too, unreliable, as a joined client sends its keep-alive:
		a bare acknowledgement doesn't tell the server we're there) */
		static const unsigned char keep_alive[2] = { 2, 0 };

		payload_count = 0;
		for (index = 0; index < 400; index++)
		{
			if (index % 90 == 0)
				ce_client_send(&client, keep_alive, sizeof(keep_alive), 0, now);
			tick();
		}
		for (index = 0; index < payload_count; index++)
			unreliable += !payload_reliable[index];
		CHECK(unreliable > 0);
	}

	/* (reliable payloads to the server: every one acknowledged) */
	for (sent = 0, index = 0; sent < 60 && index < 3000; index++)
	{
		static const unsigned char keep[] = { 1, 0, 0, 0, 0, CE_MESSAGE_POSTGAME_KEEP_ALIVE };

		if (ce_client_send_message(&client, keep, sizeof(keep), now))
			sent++;
		else
			tick();
	}
	CHECK(wait_for(all_acknowledged, 1200));
	CHECK(client.state == CE_CLIENT_CONNECTED);

	/* (closed: the server told, the player gone) */
	loss = 0;
	ce_client_close(&client);
	CHECK(client.state == CE_CLIENT_CLOSED && client.closed_reason == CE_CLIENT_CLOSED_HERE);
	CHECK(next_event(CE_EVENT_LEFT, &event));
}

static void test_join_refused(void)
{
	unsigned char payload[CE_PACKET_SIZE];
	int length, index, refused = 0;

	reset(10, 0);
	ce_client_start(&client, client_send, client_payload, NULL, 77, now);
	CHECK(wait_for(has_payload, 400));
	length = join_payload(payload, sizeof(payload));
	CHECK(ce_client_send(&client, payload, length, 1, now));
	CHECK(wait_for(is_closed, 1200));
	/* (the server's one "closed" can be lost too: then the silence ends it) */
	CHECK(client.closed_reason == CE_CLIENT_CLOSED_BY_SERVER || client.closed_reason == CE_CLIENT_LOST);
	for (index = 0; index < payload_count; index++)
		refused += last_type(index) == CE_MESSAGE_MACHINE_REJECTED;
	CHECK(refused == 1);
}

static void test_hold_up(void)
{
	int index, held = 0;

	reset(0, 1);
	ce_transport_set_hold_up(1, NULL, 0);
	ce_client_start(&client, client_send, client_payload, NULL, 99, now);
	CHECK(wait_for(is_closed, 400));
	CHECK(client.closed_reason == CE_CLIENT_CLOSED_BY_SERVER);
	for (index = 0; index < payload_count; index++)
		held += last_type(index) == 7;
	CHECK(held == 1);
}

static void test_no_answer(void)
{
	int sent = 0;

	reset(0, 1);
	ce_client_start(&client, client_send, client_payload, NULL, 5, now);
	while (client.state != CE_CLIENT_CLOSED && sent < 100)
	{
		sent += to_server.count;
		to_server.count = 0;
		now += TICK;
		ce_client_tick(&client, now);
	}
	/* (once a second, gently, then given up) */
	CHECK(client.closed_reason == CE_CLIENT_NO_ANSWER);
	CHECK(sent >= 9 && sent <= 11);
}

static void test_wrong_answer(void)
{
	unsigned char reply[71];

	reset(0, 1);
	ce_client_start(&client, client_send, client_payload, NULL, 6, now);
	to_server.count = 0;
	memset(reply, 'A', sizeof(reply));
	reply[0] = 0xfe;
	reply[1] = 0xfe;
	reply[2] = 2;
	ce_client_packet(&client, reply, sizeof(reply), now);
	CHECK(client.state == CE_CLIENT_CLOSED && client.closed_reason == CE_CLIENT_WRONG_ANSWER);
	CHECK(to_server.count == 1 && to_server.packets[0].length == 3 && to_server.packets[0].data[2] == 0x68);
}

static void test_lost_and_odd_packets(void)
{
	unsigned char packet[CE_PACKET_SIZE + 16], payload[64];
	int length = 0, sealed = 0, index;

	reset(0, 1);
	ce_client_start(&client, client_send, client_payload, NULL, 8, now);
	CHECK(wait_for(has_payload, 100));
	payload_count = 0;
	/* (a marked unreliable payload: one whose sealed bytes start FE FE,
	found by trying counts, comes as FE FE FE FE ...) */
	for (index = 0; index < 0x1000000; index++)
	{
		unsigned char counted[6] = { 1, (unsigned char)(index >> 16), (unsigned char)(index >> 8), (unsigned char)index, 0,
			CE_MESSAGE_POSTGAME_KEEP_ALIVE };

		length = ce_payload_from_message(counted, sizeof(counted), payload, sizeof(payload));
		sealed = ce_seal(client.key, payload, length, packet + 2, CE_PACKET_SIZE);
		if (packet[2] == 0xfe && packet[3] == 0xfe)
			break;
	}
	packet[0] = 0xfe;
	packet[1] = 0xfe;
	ce_client_packet(&client, packet, sealed + 2, now);
	CHECK(payload_count == 1 && !payload_reliable[0] && last_type(0) == CE_MESSAGE_POSTGAME_KEEP_ALIVE);
	/* (and odd ones dropped without harm) */
	for (index = 0; index < 64; index++)
	{
		memset(packet, index, sizeof(packet));
		packet[0] = 0xfe;
		packet[1] = 0xfe;
		packet[2] = (unsigned char)(index & 1 ? 0 : index);
		ce_client_packet(&client, packet, index, now);
		ce_client_packet(&client, packet + 1, index, now);
	}
	ce_client_packet(&client, packet, (int)sizeof(packet), now);
	CHECK(payload_count == 1 && client.state == CE_CLIENT_CONNECTED);
	/* (then nothing at all: lost) */
	for (index = 0; index < 2000 && client.state == CE_CLIENT_CONNECTED; index++)
	{
		now += TICK;
		ce_client_tick(&client, now);
	}
	CHECK(client.state == CE_CLIENT_CLOSED && client.closed_reason == CE_CLIENT_LOST);
	/* (closed: nothing more taken or sent) */
	CHECK(!ce_client_send(&client, payload, length, 1, now));
}

static void test_resends_spread(void)
{
	unsigned char payload[16];
	int index, ticks, total = 0, most = 0;

	reset(0, 1);
	ce_client_start(&client, client_send, client_payload, NULL, 7, now);
	CHECK(wait_for(connected, 20));
	memset(payload, 0, sizeof(payload));
	payload[0] = sizeof(payload);
	/* (the reliable slots filled while the server is silent: the next send
	fails) */
	for (index = 0; index < CE_CLIENT_OUTGOING; index++)
		CHECK(ce_client_send(&client, payload, sizeof(payload), 1, now));
	CHECK(!ce_client_send(&client, payload, sizeof(payload), 1, now));
	to_server.count = 0;
	/* (a stall of 2 s, then ticks again: every overdue one is sent again,
	a few a tick, never all at once) */
	now += 2000;
	for (ticks = 0; ticks < 12; ticks++)
	{
		to_server.count = 0;
		ce_client_tick(&client, now);
		if (to_server.count > most)
			most = to_server.count;
		total += to_server.count;
		now += TICK;
	}
	CHECK(most == CE_CLIENT_RESENDS_PER_TICK && total == CE_CLIENT_OUTGOING);
	ce_client_close(&client);
}

int main(void)
{
	test_capture_values();
	test_handshake_matches_capture_layout();
	test_join_taken(0);
	test_join_taken(20);
	test_join_taken(30);
	test_join_refused();
	test_hold_up();
	test_no_answer();
	test_wrong_answer();
	test_lost_and_odd_packets();
	test_resends_spread();
	ce_transport_stop();
	if (failures)
	{
		fprintf(stderr, "%d failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
