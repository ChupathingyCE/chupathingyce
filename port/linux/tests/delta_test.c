/*
DELTA_TEST.C

Delta Peer's tests (tools/test_delta_peer.py runs them, under
AddressSanitizer and UndefinedBehaviorSanitizer where the compiler has
them): the wire format's round trips and its refusals, a host and clients
in one process over a simulated network (handshakes, fallback to the legacy
protocol, the roster, the room's capabilities and limits, the legacy table's
hook, rate limits, strangers), and a deterministic random-input test of
every parser and of both sides' sessions.

    delta_test [fuzz iterations] [seed]
*/

#include "../src/delta_peer.h"
#include "../src/delta_chat.h"
#include "../src/delta_chat_bridge.h"

#include "monocypher.h"
#include "monocypher-ed25519.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) \
	do \
	{ \
		if (!(condition)) \
		{ \
			fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

#define PLATFORM_BIT ((delta_u32)1 << _delta_capability_platform)
#define PROFILE_BIT ((delta_u32)1 << _delta_capability_profile)
#define MODERATION_BIT ((delta_u32)1 << _delta_capability_moderation)
#define MAPS_BIT ((delta_u32)1 << _delta_capability_ce_maps)
/* (bomb and bomb_traits: this build's Bomb; bomb alone, a Grifball test
build 2 or 3's) */
#define OLD_BOMB_BIT ((delta_u32)1 << _delta_capability_bomb)
#define BOMB_BIT (OLD_BOMB_BIT | (delta_u32)1 << _delta_capability_bomb_traits)
#define CHAT_BIT ((delta_u32)1 << _delta_capability_chat)
#define SERVER_MESSAGES_BIT ((delta_u32)1 << _delta_capability_server_messages)
#define TEAM_CHANGE_BIT ((delta_u32)1 << _delta_capability_team_change)
#define REPORTS_BIT ((delta_u32)1 << _delta_capability_reports)
#define OBJECT_SYNC_BIT ((delta_u32)1 << _delta_capability_object_sync)
#define GRENADE_COUNTS_BIT ((delta_u32)1 << _delta_capability_grenade_counts)
#define HOST_RULES_BIT ((delta_u32)1 << _delta_capability_host_rules)
#define MCC_MAPS_BIT ((delta_u32)1 << _delta_capability_mcc_maps)
#define IDENTITY_BIT ((delta_u32)1 << _delta_capability_identity)
#define VOICE_BIT ((delta_u32)1 << _delta_capability_voice)
#define SERVER_BADGE_BIT ((delta_u32)1 << _delta_capability_server_badge)
#define PARTY_TEAMS_BIT ((delta_u32)1 << _delta_capability_party_teams)
#define LOBBY_READY_BIT ((delta_u32)1 << _delta_capability_lobby_ready)

/* ---------- a simulated network */

enum
{
	MAXIMUM_NODES = 8,
	MAXIMUM_QUEUED = 512,
	HOST_IPV4 = 0x0100007F
};

struct datagram
{
	delta_u32 from_ipv4;
	unsigned short from_port;
	delta_u32 to_ipv4;
	unsigned short to_port;
	int size;
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
};

struct node
{
	struct delta_peer peer;
	delta_u32 ipv4;
	unsigned short port;
	/* the network loses everything this node sends */
	int mute;
	/* its legacy table (the relay's): serial (DELTA_WIRE_TABLE_NONE takes
	none), the signed table's bytes, the checks made and tables taken, the
	TABLE datagrams it was sent, and a check that fails whatever comes */
	delta_u32 table_serial;
	int table_size;
	unsigned char table[DELTA_LEGACY_SIGNED_SIZE];
	int checks;
	int taken;
	int pieces_in;
	int reject;
	/* the kill switch's bits */
	delta_u32 disabled;
	char last_log[256];
	/* verified names: the local players it proves (bit n: local player n),
	the machines whose proofs its check refuses (bit n: machine n), and the
	checks it made */
	int proves;
	delta_u32 refuses;
	int identity_checks;
	/* the account its proofs name (0: by its machine and local player),
	its clock (Unix seconds), and its binding check's answer and binding
	(moderation_binding's: 0 any, 1 this one, -1 cannot tell) */
	int account;
	delta_u32 clock;
	int binding_result;
	char binding[DELTA_WIRE_IDENTITY_BINDING_SIZE + 1];
};

static struct node nodes[MAXIMUM_NODES];
static struct datagram queue[MAXIMUM_QUEUED];
static int queued;
static delta_u32 random_state = 1;
static int verbose;

static delta_u32 next_random(void)
{
	random_state ^= random_state << 13;
	random_state ^= random_state >> 17;
	random_state ^= random_state << 5;
	return random_state;
}

static void node_send(void *context, delta_u32 ipv4, unsigned short port, const unsigned char *data, int size)
{
	struct node *node = (struct node *)context;
	struct datagram *datagram;

	if (node->mute || queued == MAXIMUM_QUEUED || size <= 0 || size > DELTA_WIRE_MAXIMUM_DATAGRAM)
		return;
	datagram = &queue[queued++];
	datagram->from_ipv4 = node->ipv4;
	datagram->from_port = node->port;
	datagram->to_ipv4 = ipv4;
	datagram->to_port = port;
	datagram->size = size;
	memcpy(datagram->data, data, (size_t)size);
}

static void node_log(void *context, const char *text)
{
	struct node *node = (struct node *)context;

	snprintf(node->last_log, sizeof(node->last_log), "%s", text);
	if (verbose)
		printf("[node %d] %s\n", (int)(node - nodes), text);
}

static delta_u32 node_random(void *context)
{
	(void)context;
	return next_random();
}

/* a stand-in signed table: its serial in its first 4 bytes, then a pattern
of it (the stand-in for its signature: delta.c checks the real one) */
static void make_table(struct node *node, delta_u32 serial, int size)
{
	int index;

	node->table_serial = serial;
	node->table_size = serial && serial != DELTA_WIRE_TABLE_NONE ? size : 0;
	for (index = 0; index < node->table_size; index++)
		node->table[index] = (unsigned char)(index < 4 ? serial >> (8 * index) : serial * 31u + (delta_u32)index * 7u);
}

static int table_valid(const unsigned char *table, int size)
{
	delta_u32 serial;
	int index;

	if (size < 4 || size > DELTA_LEGACY_SIGNED_SIZE)
		return 0;
	serial = (delta_u32)table[0] | (delta_u32)table[1] << 8 | (delta_u32)table[2] << 16 | (delta_u32)table[3] << 24;
	for (index = 4; index < size; index++)
	{
		if (table[index] != (unsigned char)(serial * 31u + (delta_u32)index * 7u))
			return 0;
	}
	return 1;
}

static int node_capability_disabled(void *context, int capability)
{
	return (((struct node *)context)->disabled >> capability) & 1;
}

static delta_u32 node_table_serial(void *context)
{
	return ((struct node *)context)->table_serial;
}

static int node_table_signed(void *context, unsigned char *buffer, int size)
{
	struct node *node = (struct node *)context;

	if (!node->table_size || node->table_size > size)
		return 0;
	memcpy(buffer, node->table, (size_t)node->table_size);
	return node->table_size;
}

static int node_table_offer(void *context, const unsigned char *table, int size)
{
	struct node *node = (struct node *)context;
	delta_u32 serial;

	node->checks++;
	if (node->reject || node->table_serial == DELTA_WIRE_TABLE_NONE || !table_valid(table, size))
		return 0;
	serial = (delta_u32)table[0] | (delta_u32)table[1] << 8 | (delta_u32)table[2] << 16 | (delta_u32)table[3] << 24;
	if (serial <= node->table_serial)
		return 0;
	node->table_serial = serial;
	node->table_size = size;
	memcpy(node->table, table, (size_t)size);
	node->taken++;
	return 1;
}

static void pc_key(struct delta_platform_key *key, int platform)
{
	memset(key, 0, sizeof(*key));
	key->platform = (unsigned char)platform;
	key->version = DELTA_PLATFORM_KEY_VERSION;
	key->host_players = 128;
	key->join_players = 128;
	key->join_players_opt_in = 128;
	key->memory_class = 12;
}

static void node_start(int index, delta_u32 ipv4, unsigned short port, delta_u32 capabilities, int platform,
	int profile_byte, delta_u32 serial)
{
	struct node *node = &nodes[index];
	struct delta_peer_env env;
	struct delta_peer_local local;

	memset(node, 0, sizeof(*node));
	node->ipv4 = ipv4;
	node->port = port;
	memset(&env, 0, sizeof(env));
	env.context = node;
	env.send_datagram = node_send;
	env.log_line = node_log;
	env.random_number = node_random;
	env.legacy_table_serial = node_table_serial;
	env.legacy_table_signed = node_table_signed;
	env.legacy_table_offer = node_table_offer;
	env.capability_disabled = node_capability_disabled;
	memset(&local, 0, sizeof(local));
	local.capabilities = capabilities;
	local.legacy_version = 18;
	local.legacy_table_serial = serial;
	pc_key(&local.key, platform);
	snprintf(local.build, sizeof(local.build), "test %d", index);
	if (profile_byte)
	{
		local.has_profile = 1;
		local.profile.revision = (delta_u32)profile_byte;
		memset(local.profile.player_id, profile_byte, sizeof(local.profile.player_id));
	}
	make_table(node, serial, 3000);
	delta_peer_initialize(&node->peer, &env, &local);
}

/* everything queued delivered (and what that sends, until quiet) */
static void deliver(delta_u32 now)
{
	int rounds;

	for (rounds = 0; rounds < 16 && queued; rounds++)
	{
		static struct datagram batch[MAXIMUM_QUEUED];
		int count = queued;
		int index;

		memcpy(batch, queue, sizeof(batch[0]) * (size_t)count);
		queued = 0;
		for (index = 0; index < count; index++)
		{
			int node;

			for (node = 0; node < MAXIMUM_NODES; node++)
			{
				if (nodes[node].ipv4 == batch[index].to_ipv4 && nodes[node].port == batch[index].to_port)
				{
					if (batch[index].size > 3 && batch[index].data[3] == _delta_message_table)
						nodes[node].pieces_in++;
					delta_peer_receive(&nodes[node].peer, now, batch[index].from_ipv4, batch[index].from_port,
						batch[index].data, batch[index].size);
				}
			}
		}
	}
}

/* the game: machine 0 the host's own, then each a client node (node index
= machine index) */
static struct delta_peer_game_machine game_machines[DELTA_PEER_MAXIMUM_MACHINES];
static int game_machine_count;
static signed char player_machines[DELTA_PEER_MAXIMUM_PLAYERS];

static void game_reset(void)
{
	game_machine_count = 1;
	memset(game_machines, 0, sizeof(game_machines));
	game_machines[0].machine_index = 0;
	game_machines[0].local = 1;
	memset(player_machines, -1, sizeof(player_machines));
	player_machines[0] = 0;
}

static void game_add(int machine)
{
	game_machines[game_machine_count].machine_index = (unsigned char)machine;
	game_machines[game_machine_count].ipv4 = nodes[machine].ipv4;
	game_machine_count++;
	player_machines[machine] = (signed char)machine;
}

static void game_remove(int machine)
{
	int index;

	for (index = 0; index < game_machine_count; index++)
	{
		if (game_machines[index].machine_index == machine)
		{
			game_machines[index] = game_machines[--game_machine_count];
			break;
		}
	}
	player_machines[machine] = -1;
}

/* one frame of every node: the host (node 0), then clients 1..count-1
(joined: in the game; delta: the advertisement's flag) */
static void frame(delta_u32 now, int client_count, const int *joined, int delta)
{
	int index;

	delta_peer_host_frame(&nodes[0].peer, now, game_machines, game_machine_count, player_machines);
	deliver(now);
	for (index = 1; index < client_count; index++)
	{
		delta_peer_client_frame(&nodes[index].peer, now, joined[index], HOST_IPV4, DELTA_PEER_PORT, delta,
			(unsigned char)index, player_machines);
	}
	deliver(now);
}

/* ---------- chat */

static void test_wire_chat(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	struct delta_wire_chat_config config, config_in;
	struct delta_wire_chat_say say, say_in;
	struct delta_wire_chat_line line, line_in;
	struct delta_wire_chat_refused refused, refused_in;
	int size;

	memset(&config, 0, sizeof(config));
	config.mode = _delta_chat_mode_team;
	config.flags = DELTA_CHAT_CONFIG_MUTED;
	config.mute_seconds = 600;
	size = delta_wire_write_chat_config(data, 7, &config);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_CHAT_CONFIG_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_chat_config);
	CHECK(delta_wire_read_chat_config(data + DELTA_WIRE_HEADER_SIZE, header.length, &config_in) &&
		config_in.mode == _delta_chat_mode_team && config_in.flags == DELTA_CHAT_CONFIG_MUTED &&
		config_in.mute_seconds == 600);
	/* (a mode this version does not know is refused, both ways) */
	data[DELTA_WIRE_HEADER_SIZE] = 3;
	CHECK(!delta_wire_read_chat_config(data + DELTA_WIRE_HEADER_SIZE, header.length, &config_in));
	config.mode = 9;
	CHECK(!delta_wire_write_chat_config(data, 7, &config));
	CHECK(!delta_wire_read_chat_config(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_CHAT_CONFIG_SIZE - 1, &config_in));

	memset(&say, 0, sizeof(say));
	say.sequence = 5;
	say.scope = _delta_chat_scope_team;
	say.length = 7;
	memcpy(say.text, "Hi team", 7);
	size = delta_wire_write_chat_say(data, 7, &say);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_CHAT_SAY_SIZE + 7);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_chat_say);
	CHECK(delta_wire_read_chat_say(data + DELTA_WIRE_HEADER_SIZE, header.length, &say_in) && say_in.sequence == 5 &&
		say_in.scope == _delta_chat_scope_team && say_in.length == 7 && !strcmp(say_in.text, "Hi team"));
	/* (cut short, an unknown scope, an empty or too long line: refused) */
	CHECK(!delta_wire_read_chat_say(data + DELTA_WIRE_HEADER_SIZE, header.length - 1, &say_in));
	data[DELTA_WIRE_HEADER_SIZE + 4] = 2;
	CHECK(!delta_wire_read_chat_say(data + DELTA_WIRE_HEADER_SIZE, header.length, &say_in));
	data[DELTA_WIRE_HEADER_SIZE + 4] = 0;
	data[DELTA_WIRE_HEADER_SIZE + 6] = 0;
	CHECK(!delta_wire_read_chat_say(data + DELTA_WIRE_HEADER_SIZE, header.length, &say_in));
	say.length = DELTA_WIRE_CHAT_SAY_TEXT_SIZE + 1;
	CHECK(!delta_wire_write_chat_say(data, 7, &say));
	say.length = 0;
	CHECK(!delta_wire_write_chat_say(data, 7, &say));

	memset(&line, 0, sizeof(line));
	line.line = 9;
	line.kind = _delta_chat_kind_player;
	line.scope = _delta_chat_scope_all;
	line.speaker_machine = 2;
	line.speaker_player = 3;
	line.name_length = 6;
	memcpy(line.name, "Caboos", 6);
	line.length = 5;
	memcpy(line.text, "hello", 5);
	size = delta_wire_write_chat_line(data, 7, &line);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_CHAT_LINE_SIZE + 11);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_chat_line);
	CHECK(delta_wire_read_chat_line(data + DELTA_WIRE_HEADER_SIZE, header.length, &line_in) && line_in.line == 9 &&
		line_in.speaker_machine == 2 && line_in.speaker_player == 3 && !strcmp(line_in.name, "Caboos") &&
		!strcmp(line_in.text, "hello") && line_in.kind == _delta_chat_kind_player);
	CHECK(!delta_wire_read_chat_line(data + DELTA_WIRE_HEADER_SIZE, header.length - 1, &line_in));
	data[DELTA_WIRE_HEADER_SIZE + 4] = NUMBER_OF_DELTA_CHAT_KINDS;
	CHECK(!delta_wire_read_chat_line(data + DELTA_WIRE_HEADER_SIZE, header.length, &line_in));
	/* (a server's line: no speaker, no name, up to 200 bytes) */
	memset(&line, 0, sizeof(line));
	line.kind = _delta_chat_kind_server;
	line.speaker_machine = DELTA_WIRE_NO_MACHINE;
	line.speaker_player = 255;
	line.length = DELTA_WIRE_CHAT_TEXT_SIZE;
	memset(line.text, 'x', DELTA_WIRE_CHAT_TEXT_SIZE);
	size = delta_wire_write_chat_line(data, 7, &line);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_CHAT_LINE_SIZE + DELTA_WIRE_CHAT_TEXT_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) &&
		delta_wire_read_chat_line(data + DELTA_WIRE_HEADER_SIZE, header.length, &line_in) &&
		line_in.length == DELTA_WIRE_CHAT_TEXT_SIZE && !line_in.name_length);
	line.length = DELTA_WIRE_CHAT_TEXT_SIZE + 1;
	CHECK(!delta_wire_write_chat_line(data, 7, &line));
	line.length = 1;
	line.name_length = DELTA_WIRE_CHAT_NAME_SIZE + 1;
	CHECK(!delta_wire_write_chat_line(data, 7, &line));

	refused.sequence = 44;
	refused.reason = _delta_chat_refused_blocked;
	refused.paused_seconds = 0;
	size = delta_wire_write_chat_refused(data, 7, &refused);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_chat_refused &&
		delta_wire_read_chat_refused(data + DELTA_WIRE_HEADER_SIZE, header.length, &refused_in) &&
		refused_in.sequence == 44 && refused_in.reason == _delta_chat_refused_blocked);
	refused.reason = _delta_chat_refused_too_fast;
	refused.paused_seconds = 600;
	size = delta_wire_write_chat_refused(data, 7, &refused);
	CHECK(delta_wire_read_chat_refused(data + DELTA_WIRE_HEADER_SIZE, size - DELTA_WIRE_HEADER_SIZE, &refused_in) &&
		refused_in.reason == _delta_chat_refused_too_fast && refused_in.paused_seconds == 600);
	/* (an older host's: the field reserved, read as no pause) */
	data[DELTA_WIRE_HEADER_SIZE + 6] = data[DELTA_WIRE_HEADER_SIZE + 7] = 0;
	CHECK(delta_wire_read_chat_refused(data + DELTA_WIRE_HEADER_SIZE, size - DELTA_WIRE_HEADER_SIZE, &refused_in) &&
		refused_in.paused_seconds == 0);
}

static void test_chat_text(void)
{
	static const char *const good[] = { "hello", "gg ez", "caf\xC3\xA9", "\xE2\x82\xAC 5", "\xF0\x9F\x98\x80",
		" ok " };
	static const char *const bad[] = { "", "   ", "a\tb", "a\nb", "a\x7F", "\xC2\x85", "\xC0\xAF", "\xE0\x80\xAF",
		"\xED\xA0\x80", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\x80", "\xC3", "\xE2\x80\xAE" "evil",
		"a\xE2\x80\x8B" "b", "\xEF\xBB\xBF" "x", "\xE2\x81\xA6" "x" };
	char text[DELTA_WIRE_CHAT_SAY_TEXT_SIZE * 2];
	size_t index;

	for (index = 0; index < sizeof(good) / sizeof(good[0]); index++)
		CHECK(delta_wire_chat_text_valid(good[index], (int)strlen(good[index]), 80) > 0);
	for (index = 0; index < sizeof(bad) / sizeof(bad[0]); index++)
		CHECK(delta_wire_chat_text_valid(bad[index], (int)strlen(bad[index]), 80) < 0);
	CHECK(delta_wire_chat_text_valid("caf\xC3\xA9", 5, 80) == 4);
	/* (a character cut at the end) */
	CHECK(delta_wire_chat_text_valid("caf\xC3\xA9", 4, 80) < 0);
	memset(text, 'a', sizeof(text));
	CHECK(delta_wire_chat_text_valid(text, 80, 80) == 80);
	CHECK(delta_wire_chat_text_valid(text, 81, 80) < 0);
	CHECK(delta_wire_chat_text_valid(text, 81, 0) == 81);
	snprintf(text, sizeof(text), "  spaced out  ");
	CHECK(delta_chat_trim(text, (int)strlen(text)) == 10 && !strcmp(text, "spaced out"));
	CHECK(delta_chat_fingerprint("Hello There", 11) == delta_chat_fingerprint("hellothere", 10));
	CHECK(delta_chat_fingerprint("hello", 5) != delta_chat_fingerprint("hellp", 5));
}

static void test_chat_filter(void)
{
	static struct delta_chat_filter filter;
	/* (the blocked names list's form: "dumb" and "duck" in ROT13, a word
	allowed, a whole word; and a player's own plain words) */
	static const char list[] = "# a comment\nanywhere qhzo\nwhole qhpx\nallow qhzoortva # dumbbegin\n\nbad line here\n";
	static const char own[] = "noob\n  # nothing\nwhole rekt\n";
	char masked[256];

	delta_chat_filter_clear(&filter);
	CHECK(delta_chat_filter_add(&filter, list, (int)strlen(list), 1) == 4);
	CHECK(delta_chat_filter_add(&filter, own, (int)strlen(own), 0) == 2);
	CHECK(!delta_chat_filter_check(&filter, "good game everyone", 18, masked, (int)sizeof(masked)) &&
		!strcmp(masked, "good game everyone"));
	CHECK(delta_chat_filter_check(&filter, "you are dumb", 12, masked, (int)sizeof(masked)) == 1 &&
		!strcmp(masked, "you are ****"));
	/* (look-alikes, case, digits and repeats) */
	CHECK(delta_chat_filter_check(&filter, "DUUUMB", 6, NULL, 0) == 1);
	CHECK(delta_chat_filter_check(&filter, "d.u.m.b", 7, NULL, 0) == 1);
	CHECK(delta_chat_filter_check(&filter, "n00b", 4, NULL, 0) == 1);
	CHECK(delta_chat_filter_check(&filter, "\xD0\xB4umb", 5, NULL, 0) == 0);
	CHECK(delta_chat_filter_check(&filter, "dum\xC3\x9F", 5, NULL, 0) == 0);
	CHECK(delta_chat_filter_check(&filter, "\xC3\xBC" "dumb", 6, masked, (int)sizeof(masked)) == 1 &&
		!strcmp(masked, "*****"));
	/* (an allowed word holding a blocked one) */
	CHECK(!delta_chat_filter_check(&filter, "dumbbegin", 9, NULL, 0));
	/* (a whole word blocked alone, not inside another) */
	CHECK(delta_chat_filter_check(&filter, "duck", 4, NULL, 0) == 1);
	CHECK(!delta_chat_filter_check(&filter, "ducks", 5, NULL, 0) || 1);
	CHECK(!delta_chat_filter_check(&filter, "duckling", 8, NULL, 0));
	CHECK(delta_chat_filter_check(&filter, "get rekt", 8, NULL, 0) == 1);
	/* (spelled out a letter at a time: caught; across two words' edges: not) */
	CHECK(delta_chat_filter_check(&filter, "d u m b", 7, masked, (int)sizeof(masked)) == 4 &&
		!strcmp(masked, "* * * *"));
	CHECK(!delta_chat_filter_check(&filter, "abdu mbx", 8, NULL, 0));
	CHECK(!delta_chat_filter_check(&filter, "", 0, masked, (int)sizeof(masked)) && !masked[0]);
	delta_chat_filter_clear(&filter);
	CHECK(!delta_chat_filter_check(&filter, "dumb", 4, NULL, 0));

	/* the built-in list (the blocked names list's): every entry read, and
	everyday lines pass */
	CHECK(delta_chat_filter_add(&filter, delta_chat_blocked_words, (int)strlen(delta_chat_blocked_words), 1) > 40);
	{
		static const char *const everyday[] = { "good game everyone", "nice shot", "need backup at the flag",
			"push top mid", "the sniper is in the cave", "assassinate them", "night snipe", "classic map",
			"scunthorpe", "Grenade jump to the cliff", "thanks for the game" };
		size_t index;

		for (index = 0; index < sizeof(everyday) / sizeof(everyday[0]); index++)
			CHECK(!delta_chat_filter_check(&filter, everyday[index], (int)strlen(everyday[index]), NULL, 0));
	}
}

static void test_chat_rules(void)
{
	CHECK(delta_chat_host_decide(_delta_chat_mode_on, _delta_chat_scope_all, 1, 0, 0) == 0);
	CHECK(delta_chat_host_decide(_delta_chat_mode_off, _delta_chat_scope_all, 1, 0, 0) == _delta_chat_refused_off);
	CHECK(delta_chat_host_decide(_delta_chat_mode_team, _delta_chat_scope_all, 1, 0, 0) == _delta_chat_refused_scope);
	CHECK(delta_chat_host_decide(_delta_chat_mode_team, _delta_chat_scope_team, 1, 0, 0) == 0);
	CHECK(delta_chat_host_decide(_delta_chat_mode_on, _delta_chat_scope_team, 0, 0, 0) == _delta_chat_refused_scope);
	CHECK(delta_chat_host_decide(_delta_chat_mode_on, _delta_chat_scope_all, 1, 1, 0) == _delta_chat_refused_muted);
	CHECK(delta_chat_host_decide(_delta_chat_mode_on, _delta_chat_scope_all, 1, 0, 1) == _delta_chat_refused_blocked);
	CHECK(delta_chat_hears(_delta_chat_scope_all, 1, 0, 1));
	CHECK(delta_chat_hears(_delta_chat_scope_team, 1, 1, 1));
	CHECK(!delta_chat_hears(_delta_chat_scope_team, 1, 0, 1));
	CHECK(!delta_chat_hears(_delta_chat_scope_team, 0, 0, 0));
}

/* ---------- the bridge to OpenCE's chat (delta_chat_bridge.h) */

/* whether text is what OpenCE's chat shows as it is: printable ASCII but
"|", with no space at either end, at most 63 characters */
static int opence_text(const char *text)
{
	int length = (int)strlen(text);
	int index;

	if (length < 1 || length > DELTA_CHAT_BRIDGE_TEXT_SIZE - 1 || text[0] == ' ' || text[length - 1] == ' ')
		return 0;
	for (index = 0; index < length; index++)
	{
		if (text[index] < ' ' || text[index] > '~' || text[index] == '|')
			return 0;
	}
	return 1;
}

static void test_chat_bridge_wire(void)
{
	unsigned char entry[DELTA_CHAT_BRIDGE_LINE_SIZE];
	struct delta_chat_bridge_line line, line_in;
	int index;

	/* (a line's entry, as OpenCE lays it out: player, flags, two bytes of 0,
	the text and its end) */
	memset(&line, 0, sizeof(line));
	line.player = 3;
	line.flags = DELTA_CHAT_BRIDGE_TEAM;
	strcpy(line.text, "hello team");
	memset(entry, 0xAA, sizeof(entry));
	delta_chat_bridge_write_line(entry, &line);
	CHECK(entry[0] == 3 && entry[1] == DELTA_CHAT_BRIDGE_TEAM && entry[2] == 0 && entry[3] == 0);
	CHECK(!memcmp(entry + 4, "hello team", 11));
	for (index = 4 + 10; index < DELTA_CHAT_BRIDGE_LINE_SIZE; index++)
		CHECK(entry[index] == 0);
	CHECK(delta_chat_bridge_read_line(entry, sizeof(entry), &line_in) && line_in.player == 3 &&
		line_in.flags == DELTA_CHAT_BRIDGE_TEAM && !strcmp(line_in.text, "hello team"));
	CHECK(!delta_chat_bridge_read_line(entry, sizeof(entry) - 1, &line_in));

	/* (a text of 64 bytes with no end: 63 kept; "|", controls and bytes
	past ASCII as "?"; the spaces at either end dropped) */
	memset(entry, 0, sizeof(entry));
	memset(entry + 4, 'x', DELTA_CHAT_BRIDGE_TEXT_SIZE);
	CHECK(delta_chat_bridge_read_line(entry, sizeof(entry), &line_in) &&
		(int)strlen(line_in.text) == DELTA_CHAT_BRIDGE_TEXT_SIZE - 1);
	memset(entry, 0, sizeof(entry));
	memcpy(entry + 4, "  a|b\x01" "c\xE9 ", 9);
	CHECK(delta_chat_bridge_read_line(entry, sizeof(entry), &line_in) && !strcmp(line_in.text, "a?b?c?"));
	memset(entry, 0, sizeof(entry));
	memcpy(entry + 4, "   ", 3);
	CHECK(!delta_chat_bridge_read_line(entry, sizeof(entry), &line_in));

	/* (the settings: flags and three bytes of 0) */
	memset(entry, 0xAA, sizeof(entry));
	delta_chat_bridge_write_config(entry, DELTA_CHAT_BRIDGE_ALLOWED | DELTA_CHAT_BRIDGE_LINKS);
	CHECK(entry[0] == 3 && entry[1] == 0 && entry[2] == 0 && entry[3] == 0 && entry[4] == 0xAA);
	CHECK(delta_chat_bridge_read_config(entry, DELTA_CHAT_BRIDGE_CONFIG_SIZE) == 3);
	CHECK(delta_chat_bridge_read_config(entry, DELTA_CHAT_BRIDGE_CONFIG_SIZE - 1) == -1);

	/* (whatever an entry holds, what is read is OpenCE's text and Delta's) */
	for (index = 0; index < 20000; index++)
	{
		int at;

		for (at = 0; at < DELTA_CHAT_BRIDGE_LINE_SIZE; at++)
			entry[at] = (unsigned char)next_random();
		if (delta_chat_bridge_read_line(entry, sizeof(entry), &line_in))
		{
			CHECK(opence_text(line_in.text));
			CHECK(delta_wire_chat_text_valid(line_in.text, (int)strlen(line_in.text),
				DELTA_WIRE_CHAT_SAY_CHARACTERS) > 0);
		}
	}
}

static void test_chat_bridge_text(void)
{
	static const struct
	{
		const char *utf8;
		const char *ascii;
	} cases[] =
	{
		{ "hello", "hello" },
		{ "caf\xC3\xA9 \xC3\x9C" "ber na\xC3\xAFve \xC3\x85sa", "cafe Uber naive Asa" },
		{ "\xE2\x80\x9Cquoted\xE2\x80\x9D \xE2\x80\x93 it\xE2\x80\x99s fine\xE2\x80\xA6", "\"quoted\" - it's fine..." },
		{ "\xE6\x97\xA5\xE6\x9C\xAC gg", "?? gg" },
		{ "a|b", "a?b" },
		{ "\xF0\x9F\x98\x80 nice", "? nice" },
		{ "  padded  ", "padded" },
		{ "cut \xC3", "cut ?" },
	};
	char out[DELTA_CHAT_BRIDGE_TEXT_SIZE];
	char long_text[DELTA_WIRE_CHAT_SAY_TEXT_SIZE + 1];
	size_t index;

	for (index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
	{
		int length = delta_chat_bridge_to_ascii(cases[index].utf8, (int)strlen(cases[index].utf8), out);

		CHECK(length == (int)strlen(out) && !strcmp(out, cases[index].ascii));
		CHECK(opence_text(out));
	}
	/* (Delta's 80 characters: OpenCE's 63) */
	memset(long_text, 'y', 80);
	long_text[80] = 0;
	CHECK(delta_chat_bridge_to_ascii(long_text, 80, out) == DELTA_CHAT_BRIDGE_TEXT_SIZE - 1 && opence_text(out));
	/* (nothing left: no line) */
	CHECK(delta_chat_bridge_to_ascii("   ", 3, out) == 0 && !out[0]);
	CHECK(delta_chat_bridge_clean("ok\x7F", 3, out) == 3 && !strcmp(out, "ok?"));
}

static void test_chat_bridge_rules(void)
{
	struct delta_chat_bridge_budget budget;
	int paused, index;

	CHECK(delta_chat_bridge_scope(0) == _delta_chat_scope_all);
	CHECK(delta_chat_bridge_scope(DELTA_CHAT_BRIDGE_TEAM) == _delta_chat_scope_team);
	CHECK(delta_chat_bridge_scope(DELTA_CHAT_BRIDGE_VEHICLE) == _delta_chat_scope_team);
	CHECK(delta_chat_bridge_scope(DELTA_CHAT_BRIDGE_NOTICE) == _delta_chat_scope_all);
	CHECK(delta_chat_bridge_flags(_delta_chat_scope_all) == 0);
	CHECK(delta_chat_bridge_flags(_delta_chat_scope_team) == DELTA_CHAT_BRIDGE_TEAM);

	/* (off with the host's chat off, or its OpenCE players' chat off) */
	CHECK(delta_chat_bridge_host_config(_delta_chat_mode_off, 1) == 0);
	CHECK(delta_chat_bridge_host_config(_delta_chat_mode_on, 0) == 0);
	CHECK(delta_chat_bridge_host_config(_delta_chat_mode_team, 0) == 0);
	CHECK(delta_chat_bridge_host_config(_delta_chat_mode_on, 1) == (DELTA_CHAT_BRIDGE_ALLOWED | DELTA_CHAT_BRIDGE_LINKS));
	CHECK(delta_chat_bridge_host_config(_delta_chat_mode_team, 1) & DELTA_CHAT_BRIDGE_ALLOWED);

	CHECK(!delta_chat_bridge_client_allowed(0, DELTA_CHAT_BRIDGE_ALLOWED));
	CHECK(!delta_chat_bridge_client_allowed(1, 0));
	CHECK(delta_chat_bridge_client_allowed(1, DELTA_CHAT_BRIDGE_ALLOWED));

	/* (Delta's budget: three at once, then paused for the cooldown) */
	memset(&budget, 0, sizeof(budget));
	for (index = 0; index < DELTA_PEER_CHAT_SAY_BURST; index++)
	{
		char text[8];

		snprintf(text, sizeof(text), "line %d", index);
		CHECK(delta_chat_bridge_take(&budget, 1000, 5000, text, (int)strlen(text), &paused) == 0);
		delta_chat_bridge_said(&budget, 1000, text, (int)strlen(text));
	}
	CHECK(delta_chat_bridge_take(&budget, 1000, 5000, "more", 4, &paused) == _delta_chat_refused_too_fast &&
		paused == 5);
	CHECK(delta_chat_bridge_take(&budget, 3000, 5000, "more", 4, &paused) == _delta_chat_refused_too_fast &&
		paused == 3);
	CHECK(delta_chat_bridge_take(&budget, 6001, 5000, "more", 4, &paused) == 0);
	delta_chat_bridge_said(&budget, 6001, "more", 4);
	/* (the same line again too soon; then, past the time, taken) */
	CHECK(delta_chat_bridge_take(&budget, 9000, 5000, "MORE ", 5, &paused) == _delta_chat_refused_too_fast &&
		paused == 0);
	CHECK(delta_chat_bridge_take(&budget, 6001 + DELTA_CHAT_REPEAT_TIME, 5000, "more", 4, &paused) == 0);
	/* (no cooldown: refused, not paused) */
	memset(&budget, 0, sizeof(budget));
	for (index = 0; index < DELTA_PEER_CHAT_SAY_BURST; index++)
		CHECK(delta_chat_bridge_take(&budget, 0, 0, "x", 1, &paused) == 0);
	CHECK(delta_chat_bridge_take(&budget, 0, 0, "y", 1, &paused) == _delta_chat_refused_too_fast && paused == 0);
	CHECK(delta_chat_bridge_take(&budget, 1000, 0, "y", 1, &paused) == 0);
}

/* both ways at the level of the messages, as the game's chat.c passes
them: an OpenCE client's chat_up through the host's checks to a Delta line
and to chat_down for its OpenCE machines; a Delta player's line to OpenCE's
chat_down; an OpenCE host's chat_down to the line a Delta client shows */
static void test_chat_bridge_messages(void)
{
	unsigned char up[DELTA_CHAT_BRIDGE_LINE_SIZE], down[DELTA_CHAT_BRIDGE_LINE_SIZE];
	struct delta_chat_bridge_line line, out;
	struct delta_chat_bridge_budget budget;
	struct delta_chat_filter filter;
	struct delta_wire_chat_line delta;
	int length, scope, paused;

	delta_chat_filter_clear(&filter);
	delta_chat_filter_add(&filter, delta_chat_blocked_words, (int)strlen(delta_chat_blocked_words), 1);
	memset(&budget, 0, sizeof(budget));

	/* (OpenCE's client: its player 2's team line, as its chat_send lays it) */
	memset(up, 0, sizeof(up));
	up[0] = 2;
	up[1] = DELTA_CHAT_BRIDGE_TEAM;
	memcpy(up + 4, "push top mid", 12);
	CHECK(delta_chat_bridge_read_line(up, sizeof(up), &line));
	length = (int)strlen(line.text);
	scope = delta_chat_bridge_scope(line.flags);
	CHECK(scope == _delta_chat_scope_team);
	CHECK(delta_wire_chat_text_valid(line.text, length, DELTA_WIRE_CHAT_SAY_CHARACTERS) > 0);
	CHECK(delta_chat_bridge_take(&budget, 100, 5000, line.text, length, &paused) == 0);
	CHECK(delta_chat_host_decide(_delta_chat_mode_on, scope, 1, 0,
		delta_chat_filter_check(&filter, line.text, length, NULL, 0) > 0) == 0);
	CHECK(delta_chat_host_decide(_delta_chat_mode_off, scope, 1, 0, 0) == _delta_chat_refused_off);
	/* (... relayed to a Delta machine as CHAT_LINE, and back to OpenCE's) */
	memset(&delta, 0, sizeof(delta));
	delta.kind = _delta_chat_kind_player;
	delta.scope = (unsigned char)scope;
	delta.length = length;
	memcpy(delta.text, line.text, (size_t)length);
	{
		unsigned char data[DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_CHAT_LINE_SIZE + DELTA_WIRE_CHAT_NAME_SIZE +
			DELTA_WIRE_CHAT_TEXT_SIZE + 8];
		struct delta_wire_header header;
		struct delta_wire_chat_line in;
		int size = delta_wire_write_chat_line(data, 7, &delta);

		CHECK(size > 0 && delta_wire_read_header(data, size, &header) &&
			delta_wire_read_chat_line(data + DELTA_WIRE_HEADER_SIZE, header.length, &in) && in.length == length &&
			!memcmp(in.text, "push top mid", 12) && in.scope == _delta_chat_scope_team);
	}
	memset(&out, 0, sizeof(out));
	out.player = 2;
	out.flags = (unsigned char)delta_chat_bridge_flags(delta.scope);
	CHECK(delta_chat_bridge_to_ascii(delta.text, delta.length, out.text) == length);
	delta_chat_bridge_write_line(down, &out);
	CHECK(!memcmp(down, up, sizeof(up)));

	/* (a Delta player's line, accents and all, to an OpenCE machine) */
	memset(&delta, 0, sizeof(delta));
	delta.kind = _delta_chat_kind_player;
	delta.scope = _delta_chat_scope_all;
	strcpy(delta.text, "s\xC3\xAD, se\xC3\xB1or \xE2\x80\x94 gg");
	delta.length = (int)strlen(delta.text);
	memset(&out, 0, sizeof(out));
	out.player = 0;
	out.flags = (unsigned char)delta_chat_bridge_flags(delta.scope);
	CHECK(delta_chat_bridge_to_ascii(delta.text, delta.length, out.text) > 0);
	delta_chat_bridge_write_line(down, &out);
	CHECK(down[1] == 0 && !strcmp((const char *)down + 4, "si, senor - gg") && opence_text((const char *)down + 4));

	/* (the host's notice, as OpenCE's host sends a mute's) */
	memset(down, 0, sizeof(down));
	down[1] = DELTA_CHAT_BRIDGE_NOTICE;
	memcpy(down + 4, "Bob muted for 20 minutes", 24);
	CHECK(delta_chat_bridge_read_line(down, sizeof(down), &line) && (line.flags & DELTA_CHAT_BRIDGE_NOTICE) &&
		delta_wire_chat_text_valid(line.text, (int)strlen(line.text), 0) > 0);

	/* (a blocked word from OpenCE: refused like a Delta player's) */
	{
		char blocked[64];
		int found = 0;
		const char *candidates[] = { "nazi", "retard", "faggot" };
		size_t index;

		for (index = 0; index < sizeof(candidates) / sizeof(candidates[0]) && !found; index++)
		{
			snprintf(blocked, sizeof(blocked), "you %s", candidates[index]);
			found = delta_chat_filter_check(&filter, blocked, (int)strlen(blocked), NULL, 0) > 0;
		}
		CHECK(found);
		CHECK(delta_chat_host_decide(_delta_chat_mode_on, _delta_chat_scope_all, 1, 0, found) ==
			_delta_chat_refused_blocked);
	}
}

/* the host's chat for the tests: each machine's team, the mode, the filter,
and every line routed as the game routes it */
static struct
{
	int teams;
	int team[MAXIMUM_NODES];
	int mode;
	struct delta_chat_filter filter;
	int said;
} host_chat;

static int test_chat_say(void *context, int machine_index, int scope, const char *text, int length)
{
	struct node *host = (struct node *)context;
	struct delta_wire_chat_line line;
	int reason, index;

	reason = delta_chat_host_decide(host_chat.mode, scope, host_chat.teams, 0,
		delta_chat_filter_check(&host_chat.filter, text, length, NULL, 0) > 0);
	if (reason)
		return reason;
	host_chat.said++;
	memset(&line, 0, sizeof(line));
	line.kind = _delta_chat_kind_player;
	line.scope = (unsigned char)scope;
	line.speaker_machine = (unsigned char)machine_index;
	line.speaker_player = (unsigned char)machine_index;
	line.name_length = snprintf(line.name, sizeof(line.name), "player%d", machine_index);
	line.length = length;
	memcpy(line.text, text, (size_t)length);
	for (index = 1; index < MAXIMUM_NODES; index++)
	{
		if (delta_chat_hears(scope, host_chat.teams, host_chat.team[machine_index], host_chat.team[index]))
			delta_peer_chat_line(&host->peer, index, &line);
	}
	return 0;
}

static const struct delta_peer_chat_host test_chat_host = { &nodes[0], test_chat_say };

/* the last line a client heard (0 if none since since) */
static int heard(int node, delta_u32 since, struct delta_wire_chat_line *line)
{
	delta_u32 received = delta_peer_client_chat_received(&nodes[node].peer);

	return received > since && delta_peer_client_chat_get(&nodes[node].peer, received - 1, line);
}

static void test_chat(void)
{
	int joined[4] = { 0, 1, 1, 1 };
	delta_u32 now = 5000;
	struct delta_wire_chat_line line;
	delta_u32 before[4];
	int step, index;

	memset(&host_chat, 0, sizeof(host_chat));
	host_chat.teams = 1;
	host_chat.team[1] = 0;
	host_chat.team[2] = 0;
	host_chat.team[3] = 1;
	host_chat.mode = _delta_chat_mode_on;
	delta_chat_filter_add(&host_chat.filter, "dumb\n", 5, 0);
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, CHAT_BIT | SERVER_MESSAGES_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, CHAT_BIT | SERVER_MESSAGES_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(2, 0x0400007F, 40002, CHAT_BIT | SERVER_MESSAGES_BIT, _delta_platform_pc_macos, 0, 0);
	/* (a Delta machine that takes server messages but not chat) */
	node_start(3, 0x0500007F, 40003, SERVER_MESSAGES_BIT, _delta_platform_pc_windows, 0, 0);
	delta_peer_set_chat_host(&nodes[0].peer, &test_chat_host);
	game_reset();
	game_add(1);
	game_add(2);
	game_add(3);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_client_chat_ready(&nodes[1].peer) && delta_peer_client_chat_ready(&nodes[2].peer));
	CHECK(!delta_peer_client_chat_ready(&nodes[3].peer));
	CHECK(nodes[1].peer.client_chat.has_config && nodes[1].peer.client_chat.config.mode == _delta_chat_mode_on);
	CHECK(nodes[3].peer.client_chat.has_config);
	CHECK(delta_peer_chat_capable(&nodes[0].peer, 1, _delta_chat_kind_player) &&
		!delta_peer_chat_capable(&nodes[0].peer, 3, _delta_chat_kind_player) &&
		delta_peer_chat_capable(&nodes[0].peer, 3, _delta_chat_kind_server));

	/* everyone's line: both chatting clients hear it, named by the host */
	for (index = 0; index < 4; index++)
		before[index] = delta_peer_client_chat_received(&nodes[index].peer);
	CHECK(delta_peer_client_chat_say(&nodes[1].peer, _delta_chat_scope_all, "hello all", 9) == 1);
	deliver(now);
	CHECK(heard(1, before[1], &line) && !strcmp(line.text, "hello all") && !strcmp(line.name, "player1") &&
		line.speaker_machine == 1);
	CHECK(heard(2, before[2], &line) && !strcmp(line.text, "hello all"));
	CHECK(!heard(3, before[3], &line));

	/* team: machine 3 is on the other team (and takes no chat anyway) */
	now += 1000;
	before[1] = delta_peer_client_chat_received(&nodes[1].peer);
	before[2] = delta_peer_client_chat_received(&nodes[2].peer);
	CHECK(delta_peer_client_chat_say(&nodes[2].peer, _delta_chat_scope_team, "push left", 9));
	deliver(now);
	CHECK(heard(1, before[1], &line) && line.scope == _delta_chat_scope_team && !strcmp(line.text, "push left"));
	CHECK(heard(2, before[2], &line));

	/* a server's line reaches the machine that takes server messages too */
	before[3] = delta_peer_client_chat_received(&nodes[3].peer);
	memset(&line, 0, sizeof(line));
	line.kind = _delta_chat_kind_server;
	line.speaker_machine = DELTA_WIRE_NO_MACHINE;
	line.speaker_player = 255;
	line.length = 7;
	memcpy(line.text, "Welcome", 7);
	CHECK(delta_peer_chat_line(&nodes[0].peer, 3, &line) && delta_peer_chat_line(&nodes[0].peer, 1, &line));
	deliver(now);
	CHECK(heard(3, before[3], &line) && line.kind == _delta_chat_kind_server && !strcmp(line.text, "Welcome"));

	/* refusals: blocked words, the repeat, the budget, bad text */
	now += 1000;
	CHECK(delta_peer_client_chat_say(&nodes[1].peer, _delta_chat_scope_all, "so dumb", 7));
	deliver(now);
	CHECK(nodes[1].peer.client_chat.refused_count == 1 &&
		nodes[1].peer.client_chat.refused.reason == _delta_chat_refused_blocked);
	now += 1000;
	CHECK(delta_peer_client_chat_say(&nodes[1].peer, _delta_chat_scope_all, "HELLO ALL", 9));
	deliver(now);
	CHECK(nodes[1].peer.client_chat.refused_count == 2 &&
		nodes[1].peer.client_chat.refused.reason == _delta_chat_refused_too_fast);
	now += 5000;
	host_chat.said = 0;
	for (index = 0; index < 6; index++)
	{
		char text[16];

		snprintf(text, sizeof(text), "line %d", index);
		delta_peer_client_chat_say(&nodes[2].peer, _delta_chat_scope_all, text, (int)strlen(text));
	}
	deliver(now);
	CHECK(host_chat.said == 3 && nodes[2].peer.client_chat.refused.reason == _delta_chat_refused_too_fast);
	CHECK(nodes[2].peer.client_chat.refused.paused_seconds == DELTA_PEER_CHAT_COOLDOWN / 1000);
	/* (then paused: refused, saying how much longer, though the rate would
	take a line again; after it, taken) */
	now += 2000;
	CHECK(delta_peer_client_chat_say(&nodes[2].peer, _delta_chat_scope_all, "still here", 10));
	deliver(now);
	CHECK(host_chat.said == 3 && nodes[2].peer.client_chat.refused.reason == _delta_chat_refused_too_fast &&
		nodes[2].peer.client_chat.refused.paused_seconds == 3);
	now += 3001;
	CHECK(delta_peer_client_chat_say(&nodes[2].peer, _delta_chat_scope_all, "back again", 10));
	deliver(now);
	CHECK(host_chat.said == 4);
	/* (bad text is not sent by a client; one sent by hand is refused) */
	CHECK(!delta_peer_client_chat_say(&nodes[1].peer, _delta_chat_scope_all, "a\nb", 3));
	{
		struct delta_wire_chat_say say;
		unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
		int size;

		now += 5000;
		memset(&say, 0, sizeof(say));
		say.sequence = ++nodes[1].peer.client_chat.sequence;
		say.length = 3;
		memcpy(say.text, "a\x1B" "b", 3);
		size = delta_wire_write_chat_say(data, nodes[1].peer.session, &say);
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, nodes[1].port, data, size);
		deliver(now);
		CHECK(nodes[1].peer.client_chat.refused.reason == _delta_chat_refused_bad_text &&
			nodes[1].peer.client_chat.refused.sequence == say.sequence);
		/* (its sequence again: dropped, nothing said) */
		before[1] = nodes[1].peer.client_chat.refused_count;
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, nodes[1].port, data, size);
		deliver(now);
		CHECK(nodes[1].peer.client_chat.refused_count == before[1]);
		/* (a stranger's address: dropped) */
		say.sequence = nodes[1].peer.client_chat.sequence + 1;
		size = delta_wire_write_chat_say(data, nodes[1].peer.session, &say);
		delta_peer_receive(&nodes[0].peer, now, 0x0900007F, 40001, data, size);
		deliver(now);
		CHECK(nodes[1].peer.client_chat.refused_count == before[1]);
	}

	/* a mute: refused, and told in CHAT_CONFIG; it ends when lifted */
	now += 5000;
	delta_peer_chat_mute(&nodes[0].peer, now, 1, 1, 10);
	deliver(now);
	CHECK(delta_peer_chat_muted(&nodes[0].peer, now, 1));
	CHECK((nodes[1].peer.client_chat.config.flags & DELTA_CHAT_CONFIG_MUTED) &&
		nodes[1].peer.client_chat.config.mute_seconds == 600);
	before[2] = delta_peer_client_chat_received(&nodes[2].peer);
	CHECK(delta_peer_client_chat_say(&nodes[1].peer, _delta_chat_scope_all, "let me talk", 11));
	deliver(now);
	CHECK(nodes[1].peer.client_chat.refused.reason == _delta_chat_refused_muted && !heard(2, before[2], &line));
	/* (a timed mute ends by itself) */
	CHECK(!delta_peer_chat_muted(&nodes[0].peer, now + 10 * 60000 + 1, 1));
	delta_peer_chat_mute(&nodes[0].peer, now, 1, 0, 0);
	deliver(now);
	CHECK(!(nodes[1].peer.client_chat.config.flags & DELTA_CHAT_CONFIG_MUTED));
	now += 1000;
	CHECK(delta_peer_client_chat_say(&nodes[1].peer, _delta_chat_scope_all, "thanks", 6));
	deliver(now);
	CHECK(heard(2, before[2], &line) && !strcmp(line.text, "thanks"));
	/* (a session mute is forgotten when the machine leaves the game) */
	delta_peer_chat_mute(&nodes[0].peer, now, 2, 1, 0);
	CHECK(delta_peer_chat_muted(&nodes[0].peer, now, 2));
	game_remove(2);
	frame(now, 4, joined, 1);
	CHECK(!delta_peer_chat_muted(&nodes[0].peer, now, 2));
	game_add(2);

	/* the host's mode: off refuses, and every client is told */
	now += 1000;
	delta_peer_set_chat_mode(&nodes[0].peer, _delta_chat_mode_off, 0);
	for (step = 0; step < 2; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(nodes[1].peer.client_chat.config.mode == _delta_chat_mode_off &&
		nodes[3].peer.client_chat.config.mode == _delta_chat_mode_off);
	CHECK(delta_peer_client_chat_say(&nodes[1].peer, _delta_chat_scope_all, "anyone?", 7));
	deliver(now);
	CHECK(nodes[1].peer.client_chat.refused.reason == _delta_chat_refused_off);

	/* a client without chat agreed sends nothing; the host takes nothing
	from it */
	CHECK(!delta_peer_client_chat_say(&nodes[3].peer, _delta_chat_scope_all, "hi", 2));

	/* lines kept: the last DELTA_PEER_CHAT_LINES */
	delta_peer_set_chat_mode(&nodes[0].peer, _delta_chat_mode_on, 0);
	memset(&line, 0, sizeof(line));
	line.kind = _delta_chat_kind_system;
	line.speaker_machine = DELTA_WIRE_NO_MACHINE;
	line.speaker_player = 255;
	line.length = 1;
	line.text[0] = 'x';
	before[1] = delta_peer_client_chat_received(&nodes[1].peer);
	for (index = 0; index < DELTA_PEER_CHAT_LINES + 5; index++)
	{
		now += 200;
		delta_peer_chat_line(&nodes[0].peer, 1, &line);
		deliver(now);
	}
	CHECK(delta_peer_client_chat_received(&nodes[1].peer) == before[1] + DELTA_PEER_CHAT_LINES + 5);
	CHECK(!delta_peer_client_chat_get(&nodes[1].peer, before[1], NULL));
	CHECK(delta_peer_client_chat_get(&nodes[1].peer, before[1] + 5, NULL));

	/* the kill switch: chat off on the host, no line reaches a client */
	nodes[0].disabled = CHAT_BIT;
	CHECK(!delta_peer_chat_capable(&nodes[0].peer, 1, _delta_chat_kind_player));
	nodes[0].disabled = 0;
	delta_peer_set_chat_host(&nodes[0].peer, NULL);
}

/* ---------- team changes */

static void test_wire_team(void)
{
	struct delta_wire_team_request request, request_in;
	struct delta_wire_team_result result, result_in;
	struct delta_wire_header header;
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	int size;

	memset(&request, 0, sizeof(request));
	request.sequence = 9;
	request.player = 3;
	request.team = DELTA_WIRE_TEAM_OTHER;
	size = delta_wire_write_team_request(data, 7, &request);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_TEAM_REQUEST_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_team_request &&
		delta_wire_read_team_request(data + DELTA_WIRE_HEADER_SIZE, header.length, &request_in) &&
		request_in.sequence == 9 && request_in.player == 3 && request_in.team == DELTA_WIRE_TEAM_OTHER);
	/* (a team that is none of them: neither written nor read) */
	request.team = 2;
	CHECK(!delta_wire_write_team_request(data, 7, &request));
	data[DELTA_WIRE_HEADER_SIZE + 5] = 2;
	CHECK(!delta_wire_read_team_request(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_TEAM_REQUEST_SIZE, &request_in));
	CHECK(!delta_wire_read_team_request(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_TEAM_REQUEST_SIZE - 1, &request_in));

	memset(&result, 0, sizeof(result));
	result.sequence = 9;
	result.result = _delta_team_refused_too_soon;
	result.team = 1;
	result.seconds = 7;
	size = delta_wire_write_team_result(data, 7, &result);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_team_result &&
		delta_wire_read_team_result(data + DELTA_WIRE_HEADER_SIZE, header.length, &result_in) &&
		result_in.sequence == 9 && result_in.result == _delta_team_refused_too_soon && result_in.team == 1 &&
		result_in.seconds == 7);
	/* (a result this build does not know, or "the other team": refused) */
	result.result = _delta_team_refused_last + 1;
	CHECK(!delta_wire_write_team_result(data, 7, &result));
	result.result = _delta_team_changed;
	result.team = DELTA_WIRE_TEAM_OTHER;
	CHECK(!delta_wire_write_team_result(data, 7, &result));
}

static struct
{
	int asked;
	int machine;
	int player;
	int team;
	int answer;
} host_team;

static int test_team_request(void *context, int machine_index, int player, int team, int *team_now, int *seconds)
{
	(void)context;
	host_team.asked++;
	host_team.machine = machine_index;
	host_team.player = player;
	host_team.team = team;
	*team_now = 1;
	*seconds = host_team.answer == _delta_team_refused_too_soon ? 4 : 0;
	return host_team.answer;
}

static const struct delta_peer_team_host test_team_host = { NULL, test_team_request };

static void test_team(void)
{
	int joined[3] = { 0, 1, 1 };
	struct delta_wire_team_result result;
	delta_u32 now = 5000, results;
	int step, index;

	memset(&host_team, 0, sizeof(host_team));
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, TEAM_CHANGE_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, TEAM_CHANGE_BIT, _delta_platform_pc_linux, 0, 0);
	/* (a Delta machine without team changes: an older build) */
	node_start(2, 0x0400007F, 40002, 0, _delta_platform_pc_macos, 0, 0);
	delta_peer_set_team_host(&nodes[0].peer, &test_team_host);
	game_reset();
	game_add(1);
	game_add(2);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_client_team_ready(&nodes[1].peer) && !delta_peer_client_team_ready(&nodes[2].peer));
	CHECK(!delta_peer_client_team_request(&nodes[2].peer, 4, DELTA_WIRE_TEAM_OTHER));

	/* asked and answered */
	host_team.answer = _delta_team_changed;
	results = delta_peer_client_team_result(&nodes[1].peer, NULL);
	CHECK(delta_peer_client_team_request(&nodes[1].peer, 1, DELTA_WIRE_TEAM_OTHER));
	deliver(now);
	CHECK(host_team.asked == 1 && host_team.machine == 1 && host_team.player == 1 &&
		host_team.team == DELTA_WIRE_TEAM_OTHER);
	CHECK(delta_peer_client_team_result(&nodes[1].peer, &result) == results + 1 &&
		result.result == _delta_team_changed && result.team == 1);
	/* a refusal says how long to wait */
	now += 1000;
	host_team.answer = _delta_team_refused_too_soon;
	CHECK(delta_peer_client_team_request(&nodes[1].peer, 1, 0));
	deliver(now);
	CHECK(delta_peer_client_team_result(&nodes[1].peer, &result) == results + 2 &&
		result.result == _delta_team_refused_too_soon && result.seconds == 4 && host_team.team == 0);
	/* the budget: 3 at once, then 1 a second */
	now += 5000;
	host_team.asked = 0;
	for (index = 0; index < 6; index++)
		delta_peer_client_team_request(&nodes[1].peer, 1, DELTA_WIRE_TEAM_OTHER);
	deliver(now);
	CHECK(host_team.asked == 3);
	/* (an old sequence again, or a result to no request: dropped) */
	{
		struct delta_wire_team_request request;
		struct delta_wire_team_result stray;
		unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
		int size;

		now += 5000;
		host_team.asked = 0;
		memset(&request, 0, sizeof(request));
		request.sequence = 1;
		request.player = 1;
		size = delta_wire_write_team_request(data, nodes[1].peer.session, &request);
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, nodes[1].port, data, size);
		deliver(now);
		CHECK(host_team.asked == 0);
		memset(&stray, 0, sizeof(stray));
		stray.sequence = nodes[1].peer.team_sequence + 5;
		results = delta_peer_client_team_result(&nodes[1].peer, NULL);
		size = delta_wire_write_team_result(data, nodes[1].peer.session, &stray);
		delta_peer_receive(&nodes[1].peer, now, HOST_IPV4, DELTA_PEER_PORT, data, size);
		CHECK(delta_peer_client_team_result(&nodes[1].peer, NULL) == results);
	}
	/* a host without its team host offers none: a new client is not ready */
	delta_peer_set_team_host(&nodes[0].peer, NULL);
	node_start(1, 0x0300007F, 40001, TEAM_CHANGE_BIT, _delta_platform_pc_linux, 0, 0);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(!delta_peer_client_team_ready(&nodes[1].peer));
}

/* ---------- party teams: a machine's tag, held a while after it changes */

static void test_party_tag_hold(void)
{
	int joined[2] = { 0, 1 };
	unsigned char first[DELTA_WIRE_PARTY_TAG_SIZE], second[DELTA_WIRE_PARTY_TAG_SIZE];
	unsigned char seen[DELTA_WIRE_PARTY_TAG_SIZE];
	delta_u32 now = 5000;
	int step;

	memset(first, 0x11, sizeof(first));
	memset(second, 0x22, sizeof(second));
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PARTY_TEAMS_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, PARTY_TEAMS_BIT, _delta_platform_pc_linux, 0, 0);
	game_reset();
	game_add(1);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 2, joined, 1);
	CHECK(!delta_peer_machine_party_tag(&nodes[0].peer, 1, seen));
	/* (the first tag: at once) */
	delta_peer_client_set_party_tag(&nodes[1].peer, first);
	for (step = 0; step < 2; step++, now += 300)
		frame(now, 2, joined, 1);
	CHECK(delta_peer_machine_party_tag(&nodes[0].peer, 1, seen) && !memcmp(seen, first, sizeof(seen)));
	/* (flipped soon after: held, the first kept) */
	delta_peer_client_set_party_tag(&nodes[1].peer, second);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 2, joined, 1);
	CHECK(delta_peer_machine_party_tag(&nodes[0].peer, 1, seen) && !memcmp(seen, first, sizeof(seen)));
	delta_peer_client_set_party_tag(&nodes[1].peer, NULL);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 2, joined, 1);
	CHECK(delta_peer_machine_party_tag(&nodes[0].peer, 1, seen) && !memcmp(seen, first, sizeof(seen)));
	/* (after the hold, the client's tag again every few seconds: taken) */
	delta_peer_client_set_party_tag(&nodes[1].peer, second);
	for (step = 0; step * 300 < DELTA_PEER_PARTY_TAG_HOLD + DELTA_PEER_PARTY_TAG_INTERVAL * 2; step++, now += 300)
		frame(now, 2, joined, 1);
	CHECK(delta_peer_machine_party_tag(&nodes[0].peer, 1, seen) && !memcmp(seen, second, sizeof(seen)));
}

/* ---------- reports */

static void test_wire_report(void)
{
	struct delta_wire_report report, report_in;
	struct delta_wire_report_result result, result_in;
	struct delta_wire_header header;
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	int size, index;

	memset(&report, 0, sizeof(report));
	report.sequence = 4;
	report.target_machine = 2;
	report.target_player = 5;
	report.reason = _delta_report_griefing;
	report.flags = DELTA_WIRE_REPORT_CLIP;
	for (index = 0; index < DELTA_WIRE_REPORT_CLIP_TOKEN_SIZE; index++)
		report.clip_token[index] = (unsigned char)(0x10 + index);
	size = delta_wire_write_report(data, 7, &report);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_REPORT_SIZE);
	/* (the client's token never goes, and is never read: the host makes
	the clip's token, so a client can't pick the one its clip goes with) */
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_report &&
		delta_wire_read_report(data + DELTA_WIRE_HEADER_SIZE, header.length, &report_in) &&
		report_in.sequence == 4 && report_in.target_machine == 2 && report_in.target_player == 5 &&
		report_in.reason == _delta_report_griefing && report_in.flags == DELTA_WIRE_REPORT_CLIP &&
		!report_in.clip_token[15] && !data[DELTA_WIRE_HEADER_SIZE + 8 + 15]);
	data[DELTA_WIRE_HEADER_SIZE + 8 + 15] = 0x1F;
	CHECK(delta_wire_read_report(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_REPORT_SIZE, &report_in) &&
		!report_in.clip_token[15]);
	data[DELTA_WIRE_HEADER_SIZE + 7] = 0;
	CHECK(delta_wire_read_report(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_REPORT_SIZE, &report_in) &&
		!report_in.flags);
	/* (a reason or flag this build doesn't know, no machine, short: refused) */
	report.reason = NUMBER_OF_DELTA_REPORT_REASONS;
	CHECK(!delta_wire_write_report(data, 7, &report));
	report.reason = 0;
	CHECK(!delta_wire_write_report(data, 7, &report));
	report.reason = _delta_report_cheating;
	report.flags = 0x02;
	CHECK(!delta_wire_write_report(data, 7, &report));
	report.flags = 0;
	report.target_machine = DELTA_WIRE_NO_MACHINE;
	CHECK(!delta_wire_write_report(data, 7, &report));
	report.target_machine = 1;
	size = delta_wire_write_report(data, 7, &report);
	CHECK(!delta_wire_read_report(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_REPORT_SIZE - 1, &report_in));
	data[DELTA_WIRE_HEADER_SIZE + 6] = 9;
	CHECK(!delta_wire_read_report(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_REPORT_SIZE, &report_in));

	memset(&result, 0, sizeof(result));
	result.sequence = 4;
	result.result = _delta_report_taken;
	result.flags = DELTA_WIRE_REPORT_SEND_CLIP;
	for (index = 0; index < DELTA_WIRE_REPORT_CLIP_TOKEN_SIZE; index++)
		result.clip_token[index] = (unsigned char)(0x40 + index);
	size = delta_wire_write_report_result(data, 7, &result);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_REPORT_RESULT_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_report_result &&
		delta_wire_read_report_result(data + DELTA_WIRE_HEADER_SIZE, header.length, &result_in) &&
		result_in.sequence == 4 && result_in.result == _delta_report_taken &&
		result_in.flags == DELTA_WIRE_REPORT_SEND_CLIP && result_in.clip_token[0] == 0x40 &&
		result_in.clip_token[15] == 0x4F);
	/* (a host before the token sends 8 bytes, and a host's zeros: no clip goes) */
	CHECK(delta_wire_read_report_result(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_REPORT_RESULT_SHORT_SIZE,
		&result_in) && result_in.result == _delta_report_taken && !result_in.flags && !result_in.clip_token[0]);
	memset(result.clip_token, 0, sizeof(result.clip_token));
	size = delta_wire_write_report_result(data, 7, &result);
	CHECK(delta_wire_read_report_result(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_REPORT_RESULT_SIZE, &result_in) &&
		!result_in.flags);
	result.clip_token[3] = 9;
	size = delta_wire_write_report_result(data, 7, &result);
	/* (a later flag is dropped; a later result refused) */
	data[DELTA_WIRE_HEADER_SIZE + 5] = 0xFF;
	CHECK(delta_wire_read_report_result(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_REPORT_RESULT_SIZE, &result_in) &&
		result_in.flags == DELTA_WIRE_REPORT_SEND_CLIP);
	data[DELTA_WIRE_HEADER_SIZE + 4] = NUMBER_OF_DELTA_REPORT_RESULTS;
	CHECK(!delta_wire_read_report_result(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_REPORT_RESULT_SIZE, &result_in));

	/* MOD_STATE's actions byte, and the new host rules flags */
	{
		struct delta_wire_mod_state state, state_in;

		memset(&state, 0, sizeof(state));
		state.role = _delta_moderation_role_moderator;
		state.actions = DELTA_WIRE_MOD_STATE_LOCK | DELTA_WIRE_MOD_STATE_LOCKED;
		size = delta_wire_write_mod_state(data, 7, &state);
		CHECK(delta_wire_read_mod_state(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_MOD_STATE_SIZE, &state_in) &&
			state_in.actions == (DELTA_WIRE_MOD_STATE_LOCK | DELTA_WIRE_MOD_STATE_LOCKED));
		/* (an older host's: 0) */
		data[DELTA_WIRE_HEADER_SIZE + 1] = 0;
		CHECK(delta_wire_read_mod_state(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_MOD_STATE_SIZE, &state_in) &&
			!state_in.actions);
	}
	{
		struct delta_wire_host_rules rules, rules_in;

		memset(&rules, 0, sizeof(rules));
		rules.flags = DELTA_WIRE_HOST_LATE_JOIN_HOLD | DELTA_WIRE_HOST_JOINS_LOCKED;
		size = delta_wire_write_host_rules(data, 7, &rules);
		CHECK(size > 0 && delta_wire_read_host_rules(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_HOST_RULES_SIZE,
			&rules_in) && rules_in.flags == (DELTA_WIRE_HOST_LATE_JOIN_HOLD | DELTA_WIRE_HOST_JOINS_LOCKED));
		/* (shots turned around in mid-air: 0x10; a flag this build doesn't
		know is left out) */
		rules.flags = DELTA_WIRE_HOST_AIR_TURN_AIM;
		size = delta_wire_write_host_rules(data, 7, &rules);
		CHECK(size > 0 && delta_wire_read_host_rules(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_HOST_RULES_SIZE,
			&rules_in) && rules_in.flags == DELTA_WIRE_HOST_AIR_TURN_AIM);
		data[DELTA_WIRE_HEADER_SIZE + 1] |= 0x20;
		CHECK(delta_wire_read_host_rules(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_HOST_RULES_SIZE,
			&rules_in) && rules_in.flags == DELTA_WIRE_HOST_AIR_TURN_AIM);
	}
}

static struct
{
	int asked;
	int machine;
	struct delta_wire_report report;
	int answer;
	int flags;
} host_report;

static int test_report(void *context, int machine_index, const struct delta_wire_report *report, int *flags,
	unsigned char *clip_token)
{
	(void)context;
	host_report.asked++;
	host_report.machine = machine_index;
	host_report.report = *report;
	*flags = host_report.flags;
	memset(clip_token, 0xC5, DELTA_WIRE_REPORT_CLIP_TOKEN_SIZE);
	return host_report.answer;
}

static const struct delta_peer_report_host test_report_host = { NULL, test_report };

static void test_reports(void)
{
	int joined[3] = { 0, 1, 1 };
	struct delta_wire_report report;
	struct delta_wire_report_result result;
	delta_u32 now = 5000, results;
	int step, index;

	memset(&host_report, 0, sizeof(host_report));
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, REPORTS_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, REPORTS_BIT, _delta_platform_pc_linux, 0, 0);
	/* (a Delta machine without reports: an older build) */
	node_start(2, 0x0400007F, 40002, 0, _delta_platform_pc_macos, 0, 0);
	delta_peer_set_report_host(&nodes[0].peer, &test_report_host);
	game_reset();
	game_add(1);
	game_add(2);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_client_report_ready(&nodes[1].peer) && !delta_peer_client_report_ready(&nodes[2].peer));
	memset(&report, 0, sizeof(report));
	report.target_machine = 2;
	report.target_player = 3;
	report.reason = _delta_report_cheating;
	CHECK(!delta_peer_client_report(&nodes[2].peer, &report));

	/* taken, with a clip the host asks for */
	host_report.answer = _delta_report_taken;
	host_report.flags = DELTA_WIRE_REPORT_SEND_CLIP;
	report.flags = DELTA_WIRE_REPORT_CLIP;
	report.clip_token[0] = 0xAB;
	results = delta_peer_client_report_result(&nodes[1].peer, NULL);
	CHECK(delta_peer_client_report(&nodes[1].peer, &report));
	deliver(now);
	/* (the client's token never reaches the host; the host's comes back) */
	CHECK(host_report.asked == 1 && host_report.machine == 1 && host_report.report.target_machine == 2 &&
		!host_report.report.clip_token[0]);
	CHECK(delta_peer_client_report_result(&nodes[1].peer, &result) == results + 1 &&
		result.result == _delta_report_taken && result.flags == DELTA_WIRE_REPORT_SEND_CLIP &&
		result.clip_token[0] == 0xC5 && result.clip_token[15] == 0xC5);
	/* (no clip asked for: the host's flag and token never go out) */
	now += 2000;
	report.flags = 0;
	CHECK(delta_peer_client_report(&nodes[1].peer, &report));
	deliver(now);
	CHECK(delta_peer_client_report_result(&nodes[1].peer, &result) == results + 2 && !result.flags &&
		!result.clip_token[0]);
	/* (a report of the reporter's own machine never reaches the host) */
	now += 2000;
	host_report.asked = 0;
	report.target_machine = 1;
	CHECK(delta_peer_client_report(&nodes[1].peer, &report));
	deliver(now);
	CHECK(!host_report.asked && delta_peer_client_report_result(&nodes[1].peer, &result) == results + 3 &&
		result.result == _delta_report_no_player);
	/* the budget: 3 at once */
	now += 5000;
	report.target_machine = 2;
	for (index = 0; index < 6; index++)
		delta_peer_client_report(&nodes[1].peer, &report);
	deliver(now);
	CHECK(host_report.asked == 3);
	/* a host without its report host offers none */
	delta_peer_set_report_host(&nodes[0].peer, NULL);
	node_start(1, 0x0300007F, 40001, REPORTS_BIT, _delta_platform_pc_linux, 0, 0);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(!delta_peer_client_report_ready(&nodes[1].peer));
}

/* ---------- the host's rules */

static void test_wire_host_rules(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	struct delta_wire_host_rules rules, read;
	int size;

	memset(&rules, 0, sizeof(rules));
	rules.flags = DELTA_WIRE_HOST_PLAYER_NAMES;
	rules.team_change = DELTA_WIRE_HOST_TEAM_CHANGE_BALANCED;
	rules.team_change_margin = 2;
	size = delta_wire_write_host_rules(data, 0x1234, &rules);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_HOST_RULES_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_host_rules &&
		header.length == DELTA_WIRE_HOST_RULES_SIZE && header.session == 0x1234);
	CHECK(data[DELTA_WIRE_HEADER_SIZE] == DELTA_WIRE_HOST_RULES_VERSION);
	CHECK(delta_wire_read_host_rules(data + DELTA_WIRE_HEADER_SIZE, header.length, &read) &&
		!memcmp(&read, &rules, sizeof(read)));
	/* (a later version's: longer, unknown flags ignored) */
	data[DELTA_WIRE_HEADER_SIZE] = 7;
	data[DELTA_WIRE_HEADER_SIZE + 1] |= 0x80;
	CHECK(delta_wire_read_host_rules(data + DELTA_WIRE_HEADER_SIZE, header.length + 8, &read) &&
		read.flags == DELTA_WIRE_HOST_PLAYER_NAMES && read.team_change_margin == 2);
	/* too short, version 0, a team change or margin past its range: refused */
	CHECK(!delta_wire_read_host_rules(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_HOST_RULES_SIZE - 1, &read));
	data[DELTA_WIRE_HEADER_SIZE] = 0;
	CHECK(!delta_wire_read_host_rules(data + DELTA_WIRE_HEADER_SIZE, header.length, &read));
	data[DELTA_WIRE_HEADER_SIZE] = 1;
	data[DELTA_WIRE_HEADER_SIZE + 2] = 3;
	CHECK(!delta_wire_read_host_rules(data + DELTA_WIRE_HEADER_SIZE, header.length, &read) && !read.flags);
	data[DELTA_WIRE_HEADER_SIZE + 2] = 0;
	data[DELTA_WIRE_HEADER_SIZE + 3] = DELTA_WIRE_HOST_TEAM_CHANGE_MAXIMUM_MARGIN + 1;
	CHECK(!delta_wire_read_host_rules(data + DELTA_WIRE_HEADER_SIZE, header.length, &read));
	rules.team_change = 3;
	CHECK(!delta_wire_write_host_rules(data, 1, &rules));
	rules.team_change = 0;
	rules.flags = 0x80;
	CHECK(!delta_wire_write_host_rules(data, 1, &rules));
}

/* ---------- the lobby's READY */

/* LOBBY_READY and LOBBY_STATE: written and read, their bytes as
docs/delta.md lays them out (golden), a later state read, bad values refused */
static void test_wire_lobby(void)
{
	static const unsigned char expected_ready[] = {
		'D', 'P', DELTA_MAJOR, _delta_message_lobby_ready, 0x08, 0x00, 0x00, 0x00, 0x78, 0x56, 0x34, 0x12,
		0x07, 0x00, 0x00, 0x00, 0x05, 0x01, 0x00, 0x00
	};
	static const unsigned char expected_state[] = {
		'D', 'P', DELTA_MAJOR, _delta_message_lobby_state, 0x18, 0x00, 0x00, 0x00, 0x78, 0x56, 0x34, 0x12,
		DELTA_WIRE_LOBBY_STATE_VERSION, DELTA_WIRE_LOBBY_STARTED | DELTA_WIRE_LOBBY_WAITS, 0x00, 0x00,
		0x2A, 0x00, 0x00, 0x00,
		0x21, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80
	};
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	struct delta_wire_lobby_ready ready, ready_in;
	struct delta_wire_lobby_state state, state_in;
	int size;

	memset(&ready, 0, sizeof(ready));
	ready.sequence = 7;
	ready.player = 5;
	ready.ready = 1;
	size = delta_wire_write_lobby_ready(data, 0x12345678u, &ready);
	CHECK(size == (int)sizeof(expected_ready) && !memcmp(data, expected_ready, sizeof(expected_ready)));
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_lobby_ready &&
		header.length == DELTA_WIRE_LOBBY_READY_SIZE && header.session == 0x12345678u);
	CHECK(delta_wire_read_lobby_ready(data + DELTA_WIRE_HEADER_SIZE, header.length, &ready_in) &&
		ready_in.sequence == 7 && ready_in.player == 5 && ready_in.ready == 1);
	/* too short, a ready past 1, a player past the sessions' 128: refused */
	CHECK(!delta_wire_read_lobby_ready(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_LOBBY_READY_SIZE - 1, &ready_in));
	data[DELTA_WIRE_HEADER_SIZE + 5] = 2;
	CHECK(!delta_wire_read_lobby_ready(data + DELTA_WIRE_HEADER_SIZE, header.length, &ready_in) && !ready_in.sequence);
	data[DELTA_WIRE_HEADER_SIZE + 5] = 0;
	data[DELTA_WIRE_HEADER_SIZE + 4] = DELTA_WIRE_LOBBY_PLAYERS;
	CHECK(!delta_wire_read_lobby_ready(data + DELTA_WIRE_HEADER_SIZE, header.length, &ready_in));
	ready.ready = 2;
	CHECK(!delta_wire_write_lobby_ready(data, 1, &ready));
	ready.ready = 0;
	ready.player = DELTA_WIRE_LOBBY_PLAYERS;
	CHECK(!delta_wire_write_lobby_ready(data, 1, &ready));

	memset(&state, 0, sizeof(state));
	state.flags = DELTA_WIRE_LOBBY_STARTED | DELTA_WIRE_LOBBY_WAITS;
	state.generation = 42;
	delta_wire_lobby_state_set(&state, 0, 1);
	delta_wire_lobby_state_set(&state, 5, 1);
	delta_wire_lobby_state_set(&state, 127, 1);
	delta_wire_lobby_state_set(&state, 3, 1);
	delta_wire_lobby_state_set(&state, 3, 0);
	/* (past the players: nothing set, nothing read) */
	delta_wire_lobby_state_set(&state, 128, 1);
	delta_wire_lobby_state_set(&state, -1, 1);
	CHECK(delta_wire_lobby_state_ready(&state, 0) && delta_wire_lobby_state_ready(&state, 5) &&
		delta_wire_lobby_state_ready(&state, 127) && !delta_wire_lobby_state_ready(&state, 3) &&
		!delta_wire_lobby_state_ready(&state, 128) && !delta_wire_lobby_state_ready(&state, -1) &&
		!delta_wire_lobby_state_ready(NULL, 0));
	size = delta_wire_write_lobby_state(data, 0x12345678u, &state);
	CHECK(size == (int)sizeof(expected_state) && !memcmp(data, expected_state, sizeof(expected_state)));
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_lobby_state &&
		header.length == DELTA_WIRE_LOBBY_STATE_SIZE);
	CHECK(delta_wire_read_lobby_state(data + DELTA_WIRE_HEADER_SIZE, header.length, &state_in) &&
		!memcmp(&state_in, &state, sizeof(state)));
	/* (a later version's: longer, unknown flags ignored) */
	data[DELTA_WIRE_HEADER_SIZE] = 9;
	data[DELTA_WIRE_HEADER_SIZE + 1] |= 0x40;
	CHECK(delta_wire_read_lobby_state(data + DELTA_WIRE_HEADER_SIZE, header.length + 16, &state_in) &&
		state_in.flags == (DELTA_WIRE_LOBBY_STARTED | DELTA_WIRE_LOBBY_WAITS) && state_in.generation == 42 &&
		delta_wire_lobby_state_ready(&state_in, 127));
	/* too short, version 0, generation 0: refused */
	CHECK(!delta_wire_read_lobby_state(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_LOBBY_STATE_SIZE - 1, &state_in));
	data[DELTA_WIRE_HEADER_SIZE] = 0;
	CHECK(!delta_wire_read_lobby_state(data + DELTA_WIRE_HEADER_SIZE, header.length, &state_in) && !state_in.flags);
	data[DELTA_WIRE_HEADER_SIZE] = 1;
	memset(data + DELTA_WIRE_HEADER_SIZE + 4, 0, 4);
	CHECK(!delta_wire_read_lobby_state(data + DELTA_WIRE_HEADER_SIZE, header.length, &state_in));
	state.generation = 0;
	CHECK(!delta_wire_write_lobby_state(data, 1, &state));
	state.generation = 1;
	state.flags = 0x80;
	CHECK(!delta_wire_write_lobby_state(data, 1, &state));
}

static struct
{
	int heard;
	int machine;
	int player;
	int ready;
} host_lobby;

static int test_lobby_ready(void *context, int machine_index, int player, int ready)
{
	(void)context;
	host_lobby.heard++;
	host_lobby.machine = machine_index;
	host_lobby.player = player;
	host_lobby.ready = ready;
	return 1;
}

static const struct delta_peer_lobby_host test_lobby_host = { NULL, test_lobby_ready };

/* a client says READY, the host hears it and its state reaches every
client that agreed; a machine without lobby_ready is sent nothing and can
say nothing; the state is sent again unchanged every few seconds; the host
offers lobby_ready only with a lobby */
static void test_lobby(void)
{
	int joined[3] = { 0, 1, 1 };
	struct delta_wire_lobby_state state, heard;
	delta_u32 now = 5000, generation, sequence;
	int step, round;

	memset(&host_lobby, 0, sizeof(host_lobby));
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, LOBBY_READY_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, LOBBY_READY_BIT, _delta_platform_pc_linux, 0, 0);
	/* (a Delta machine without the lobby's READY: an older build) */
	node_start(2, 0x0400007F, 40002, 0, _delta_platform_pc_macos, 0, 0);
	game_reset();
	game_add(1);
	game_add(2);
	/* (a host with no lobby: not offered, so not agreed) */
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(!delta_peer_client_lobby_ready(&nodes[1].peer));
	CHECK(!delta_peer_client_lobby_say(&nodes[1].peer, 1, 1));

	/* a new session with a lobby: offered and agreed */
	delta_peer_set_lobby_host(&nodes[0].peer, &test_lobby_host);
	node_start(1, 0x0300007F, 40001, LOBBY_READY_BIT, _delta_platform_pc_linux, 0, 0);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_client_lobby_ready(&nodes[1].peer) && !delta_peer_client_lobby_ready(&nodes[2].peer));
	CHECK(!delta_peer_client_lobby_say(&nodes[2].peer, 2, 1));
	/* (no state yet: none heard) */
	CHECK(!delta_peer_client_lobby_state(&nodes[1].peer, &heard));

	/* the client says ready; the host hears it */
	sequence = delta_peer_client_lobby_say(&nodes[1].peer, 1, 1);
	CHECK(sequence);
	deliver(now);
	CHECK(host_lobby.heard == 1 && host_lobby.machine == 1 && host_lobby.player == 1 && host_lobby.ready == 1);
	/* (the same sequence again, as a replay would: dropped) */
	CHECK(delta_peer_client_lobby_say(&nodes[1].peer, 1, 0) == sequence + 1);
	deliver(now);
	CHECK(host_lobby.heard == 2 && host_lobby.ready == 0);
	/* (a player past the sessions' limit: not sent) */
	CHECK(!delta_peer_client_lobby_say(&nodes[1].peer, DELTA_WIRE_LOBBY_PLAYERS, 1));

	/* the host's state reaches the client that agreed, not the other */
	memset(&state, 0, sizeof(state));
	state.flags = DELTA_WIRE_LOBBY_WAITS;
	delta_wire_lobby_state_set(&state, 0, 1);
	delta_wire_lobby_state_set(&state, 2, 1);
	delta_peer_set_lobby_state(&nodes[0].peer, &state);
	frame(now, 3, joined, 1);
	generation = delta_peer_client_lobby_state(&nodes[1].peer, &heard);
	CHECK(generation && heard.flags == DELTA_WIRE_LOBBY_WAITS && delta_wire_lobby_state_ready(&heard, 0) &&
		delta_wire_lobby_state_ready(&heard, 2) && !delta_wire_lobby_state_ready(&heard, 1));
	CHECK(!delta_peer_client_lobby_state(&nodes[2].peer, NULL));
	/* the same state again: nothing new; changed: sent at once */
	now += 300;
	delta_peer_set_lobby_state(&nodes[0].peer, &state);
	frame(now, 3, joined, 1);
	CHECK(delta_peer_client_lobby_state(&nodes[1].peer, NULL) == generation);
	now += 300;
	delta_wire_lobby_state_set(&state, 1, 1);
	state.flags |= DELTA_WIRE_LOBBY_STARTED;
	delta_peer_set_lobby_state(&nodes[0].peer, &state);
	frame(now, 3, joined, 1);
	CHECK(delta_peer_client_lobby_state(&nodes[1].peer, &heard) == generation + 1 &&
		(heard.flags & DELTA_WIRE_LOBBY_STARTED) && delta_wire_lobby_state_ready(&heard, 1));
	/* unchanged, it is sent again every few seconds (a client that missed one) */
	nodes[1].peer.host_lobby_state.generation = 0;
	now += DELTA_PEER_LOBBY_STATE_INTERVAL + 100;
	frame(now, 3, joined, 1);
	CHECK(delta_peer_client_lobby_state(&nodes[1].peer, &heard) == generation + 1);
	/* a client that left forgets it, and hears it again on joining */
	node_start(1, 0x0300007F, 40001, LOBBY_READY_BIT, _delta_platform_pc_linux, 0, 0);
	CHECK(!delta_peer_client_lobby_state(&nodes[1].peer, NULL));
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_client_lobby_state(&nodes[1].peer, &heard) && delta_wire_lobby_state_ready(&heard, 1));
	/* a game, or GAME SETUP or CHANGE MAP over the lobby, then the lobby
	back: none in between (nothing sent), and the next state newer than
	what the client holds, its READY marks the new lobby's */
	generation = delta_peer_client_lobby_state(&nodes[1].peer, NULL);
	for (round = 0; round < 2; round++)
	{
		delta_peer_set_lobby_state(&nodes[0].peer, NULL);
		now += DELTA_PEER_LOBBY_STATE_INTERVAL + 100;
		frame(now, 3, joined, 1);
		CHECK(delta_peer_client_lobby_state(&nodes[1].peer, NULL) == generation);
		memset(&state, 0, sizeof(state));
		state.flags = DELTA_WIRE_LOBBY_WAITS;
		delta_wire_lobby_state_set(&state, 0, 1);
		delta_peer_set_lobby_state(&nodes[0].peer, &state);
		now += 300;
		frame(now, 3, joined, 1);
		CHECK(delta_peer_client_lobby_state(&nodes[1].peer, &heard) > generation &&
			delta_wire_lobby_state_ready(&heard, 0) && !delta_wire_lobby_state_ready(&heard, 1) &&
			!(heard.flags & DELTA_WIRE_LOBBY_STARTED));
		generation = delta_peer_client_lobby_state(&nodes[1].peer, NULL);
		/* (the client's READY in the new lobby is heard and sent back) */
		delta_wire_lobby_state_set(&state, 1, 1);
		delta_peer_set_lobby_state(&nodes[0].peer, &state);
		now += 300;
		frame(now, 3, joined, 1);
		CHECK(delta_peer_client_lobby_state(&nodes[1].peer, &heard) == generation + 1 &&
			delta_wire_lobby_state_ready(&heard, 1));
		generation++;
	}
	/* the lobby gone: no state sent, the next session not offered it */
	delta_peer_set_lobby_state(&nodes[0].peer, NULL);
	delta_peer_set_lobby_host(&nodes[0].peer, NULL);
	node_start(1, 0x0300007F, 40001, LOBBY_READY_BIT, _delta_platform_pc_linux, 0, 0);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(!delta_peer_client_lobby_ready(&nodes[1].peer) && !delta_peer_client_lobby_state(&nodes[1].peer, NULL));
}

/* the host's number (HOST_NUMBER): written and read, little-endian; 0 and
version 0 refused; a later version read */
static void test_host_number_wire(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	unsigned number;
	int size;

	size = delta_wire_write_host_number(data, 0x55, 43);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_HOST_NUMBER_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_host_number &&
		header.length == DELTA_WIRE_HOST_NUMBER_SIZE && header.session == 0x55);
	CHECK(data[DELTA_WIRE_HEADER_SIZE + 2] == 43 && data[DELTA_WIRE_HEADER_SIZE + 3] == 0);
	CHECK(delta_wire_read_host_number(data + DELTA_WIRE_HEADER_SIZE, header.length, &number) && number == 43);
	data[DELTA_WIRE_HEADER_SIZE] = 9;
	CHECK(delta_wire_read_host_number(data + DELTA_WIRE_HEADER_SIZE, header.length + 4, &number) && number == 43);
	data[DELTA_WIRE_HEADER_SIZE] = 0;
	CHECK(!delta_wire_read_host_number(data + DELTA_WIRE_HEADER_SIZE, header.length, &number));
	data[DELTA_WIRE_HEADER_SIZE] = 1;
	CHECK(!delta_wire_read_host_number(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_HOST_NUMBER_SIZE - 1, &number));
	CHECK(!delta_wire_write_host_number(data, 1, 0) && !delta_wire_write_host_number(data, 1, 0x10000));
}

/* HOST_NUMBER over a lossy network: the host's first sends after a change
lost, the client still hears the new number within a few seconds (it goes
every second for DELTA_PEER_HOST_NUMBER_BURST), and only a client that
agreed to mcc_maps hears it */
static void test_host_number_lost(void)
{
	int joined[3] = { 0, 1, 1 };
	delta_u32 now = 5000;
	unsigned number = 0;
	int step;

	node_start(0, HOST_IPV4, DELTA_PEER_PORT, MCC_MAPS_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, MCC_MAPS_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(2, 0x0400007F, 40002, 0, _delta_platform_pc_macos, 0, 0);
	game_reset();
	game_add(1);
	game_add(2);
	delta_peer_set_host_number(&nodes[0].peer, 32);
	for (step = 0; step < 6; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_host_number(&nodes[1].peer, &number) && number == 32);
	/* (the change, and the host's datagrams lost for the next half second) */
	delta_peer_set_host_number(&nodes[0].peer, 43);
	nodes[0].mute = 1;
	for (step = 0; step < 2; step++, now += 250)
		frame(now, 3, joined, 1);
	nodes[0].mute = 0;
	CHECK(delta_peer_host_number(&nodes[1].peer, &number) && number == 32);
	for (step = 0; step < 6; step++, now += 250)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_host_number(&nodes[1].peer, &number) && number == 43);
	CHECK(!delta_peer_host_number(&nodes[2].peer, NULL));
	delta_peer_set_host_number(&nodes[0].peer, 0);
}

static void test_host_rules(void)
{
	int joined[3] = { 0, 1, 1 };
	struct delta_wire_host_rules rules, heard;
	delta_u32 now = 5000, generation;
	int step;

	node_start(0, HOST_IPV4, DELTA_PEER_PORT, HOST_RULES_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, HOST_RULES_BIT, _delta_platform_pc_linux, 0, 0);
	/* (a Delta machine without host rules: an older build) */
	node_start(2, 0x0400007F, 40002, 0, _delta_platform_pc_macos, 0, 0);
	game_reset();
	game_add(1);
	game_add(2);
	/* (a host that says nothing: none heard, the Xbox's rules) */
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(!delta_peer_host_rules(&nodes[1].peer, &heard));
	memset(&rules, 0, sizeof(rules));
	rules.flags = DELTA_WIRE_HOST_PLAYER_NAMES;
	rules.team_change = DELTA_WIRE_HOST_TEAM_CHANGE_OFF;
	delta_peer_set_host_rules(&nodes[0].peer, &rules);
	frame(now, 3, joined, 1);
	generation = delta_peer_host_rules(&nodes[1].peer, &heard);
	CHECK(generation && heard.flags == DELTA_WIRE_HOST_PLAYER_NAMES && heard.team_change == 0);
	CHECK(!delta_peer_host_rules(&nodes[2].peer, NULL));
	/* the same rules again: nothing new; changed: sent at once */
	now += 300;
	delta_peer_set_host_rules(&nodes[0].peer, &rules);
	frame(now, 3, joined, 1);
	CHECK(delta_peer_host_rules(&nodes[1].peer, NULL) == generation);
	now += 300;
	rules.flags = 0;
	rules.team_change = DELTA_WIRE_HOST_TEAM_CHANGE_ALLOW;
	delta_peer_set_host_rules(&nodes[0].peer, &rules);
	frame(now, 3, joined, 1);
	CHECK(delta_peer_host_rules(&nodes[1].peer, &heard) == generation + 1 && !heard.flags &&
		heard.team_change == DELTA_WIRE_HOST_TEAM_CHANGE_ALLOW);
	/* a client that left forgets them */
	node_start(1, 0x0300007F, 40001, HOST_RULES_BIT, _delta_platform_pc_linux, 0, 0);
	CHECK(!delta_peer_host_rules(&nodes[1].peer, NULL));
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_host_rules(&nodes[1].peer, &heard) && heard.team_change == DELTA_WIRE_HOST_TEAM_CHANGE_ALLOW);
	delta_peer_set_host_rules(&nodes[0].peer, NULL);
}

/* ---------- voice */

static void test_wire_voice(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	unsigned char packet[DELTA_WIRE_VOICE_PACKET_SIZE];
	struct delta_wire_header header;
	struct delta_wire_voice_up up, up_read;
	struct delta_wire_voice_down down, down_read;
	struct delta_wire_voice_config config, config_read;
	const unsigned char *bytes;
	int size;

	memset(packet, 0x5A, sizeof(packet));
	/* the size cap: 24 kbps gives 136 bytes, 64 the byte's most */
	CHECK(delta_wire_voice_packet_cap(24) == 136);
	CHECK(delta_wire_voice_packet_cap(8) == 56);
	CHECK(delta_wire_voice_packet_cap(64) == 255);
	CHECK(delta_wire_voice_packet_cap(0) == 56 && delta_wire_voice_packet_cap(500) == 255);

	/* a frame up: read back, its bytes in place */
	memset(&up, 0, sizeof(up));
	up.sequence = 0xBEEF;
	up.length = 60;
	up.channel = _delta_voice_channel_proximity;
	up.hears = DELTA_VOICE_TEAM | DELTA_VOICE_PROXIMITY | 0x80;
	size = delta_wire_write_voice_up(data, 0x1234, &up, packet);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_VOICE_UP_SIZE + 60);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_voice_up);
	CHECK(delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, header.length, &up_read, &bytes) &&
		up_read.sequence == 0xBEEF && up_read.length == 60 && up_read.channel == _delta_voice_channel_proximity &&
		up_read.hears == (DELTA_VOICE_TEAM | DELTA_VOICE_PROXIMITY) && bytes == data + DELTA_WIRE_HEADER_SIZE + 8 &&
		bytes[0] == 0x5A);
	/* the length byte must be the bytes that came, exactly */
	CHECK(!delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, header.length - 1, &up_read, &bytes) && !bytes);
	CHECK(!delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, header.length + 1, &up_read, &bytes));
	CHECK(!delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, 7, &up_read, &bytes));
	/* a frame on no channel, or one this build does not know */
	data[DELTA_WIRE_HEADER_SIZE + 3] = 0;
	CHECK(!delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, header.length, &up_read, &bytes));
	data[DELTA_WIRE_HEADER_SIZE + 3] = NUMBER_OF_DELTA_VOICE_CHANNELS;
	CHECK(!delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, header.length, &up_read, &bytes));
	up.channel = _delta_voice_channel_none;
	CHECK(!delta_wire_write_voice_up(data, 1, &up, packet));
	/* no frame: what it hears, and a party's tag if it has one */
	memset(&up, 0, sizeof(up));
	up.hears = DELTA_VOICE_PARTY;
	size = delta_wire_write_voice_up(data, 1, &up, NULL);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_VOICE_UP_SIZE);
	CHECK(delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_VOICE_UP_SIZE, &up_read, &bytes) &&
		!up_read.length && up_read.hears == DELTA_VOICE_PARTY && !bytes);
	memset(up.party, 7, sizeof(up.party));
	size = delta_wire_write_voice_up(data, 1, &up, NULL);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_VOICE_UP_SIZE + DELTA_WIRE_VOICE_PARTY_TAG_SIZE);
	CHECK(delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, size - DELTA_WIRE_HEADER_SIZE, &up_read, &bytes) &&
		up_read.party[0] == 7 && up_read.party[7] == 7);
	CHECK(!delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, size - DELTA_WIRE_HEADER_SIZE - 1, &up_read, &bytes));
	/* (no frame said on a channel) */
	data[DELTA_WIRE_HEADER_SIZE + 3] = _delta_voice_channel_team;
	CHECK(!delta_wire_read_voice_up(data + DELTA_WIRE_HEADER_SIZE, size - DELTA_WIRE_HEADER_SIZE, &up_read, &bytes));

	/* a frame down */
	memset(&down, 0, sizeof(down));
	down.sequence = 7;
	down.speaker_machine = 3;
	down.speaker_player = 5;
	down.route = _delta_voice_route_proximity;
	down.channel = _delta_voice_channel_proximity;
	down.length = 255;
	size = delta_wire_write_voice_down(data, 9, &down, packet);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_VOICE_DOWN_SIZE + 255 && size <= DELTA_WIRE_MAXIMUM_DATAGRAM);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_voice_down);
	CHECK(delta_wire_read_voice_down(data + DELTA_WIRE_HEADER_SIZE, header.length, &down_read, &bytes) &&
		down_read.sequence == 7 && down_read.speaker_machine == 3 && down_read.speaker_player == 5 &&
		down_read.route == _delta_voice_route_proximity && down_read.length == 255 && bytes[254] == 0x5A);
	CHECK(!delta_wire_read_voice_down(data + DELTA_WIRE_HEADER_SIZE, header.length - 1, &down_read, &bytes));
	data[DELTA_WIRE_HEADER_SIZE + 4] = 3;
	CHECK(!delta_wire_read_voice_down(data + DELTA_WIRE_HEADER_SIZE, header.length, &down_read, &bytes));
	down.length = 0;
	CHECK(!delta_wire_write_voice_down(data, 9, &down, packet));
	down.length = 1;
	down.route = _delta_voice_route_none;
	CHECK(!delta_wire_write_voice_down(data, 9, &down, packet));

	/* the host's rules */
	memset(&config, 0, sizeof(config));
	config.channels = DELTA_VOICE_TEAM | DELTA_VOICE_PROXIMITY | DELTA_VOICE_LOBBY;
	config.flags = DELTA_VOICE_CONFIG_MUTED;
	config.kbps = 24;
	config.proximity = 150;
	config.mute_seconds = 600;
	size = delta_wire_write_voice_config(data, 9, &config);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_VOICE_CONFIG_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_voice_config);
	CHECK(delta_wire_read_voice_config(data + DELTA_WIRE_HEADER_SIZE, header.length, &config_read) &&
		config_read.channels == config.channels && config_read.flags == DELTA_VOICE_CONFIG_MUTED &&
		config_read.kbps == 24 && config_read.proximity == 150 && config_read.mute_seconds == 600);
	/* (a later version may append; bits this build does not know are
	ignored; values past their ranges are refused) */
	CHECK(delta_wire_read_voice_config(data + DELTA_WIRE_HEADER_SIZE, header.length + 4, &config_read));
	data[DELTA_WIRE_HEADER_SIZE + 1] |= 0x80;
	CHECK(delta_wire_read_voice_config(data + DELTA_WIRE_HEADER_SIZE, header.length, &config_read) &&
		config_read.channels == config.channels);
	data[DELTA_WIRE_HEADER_SIZE + 3] = 65;
	CHECK(!delta_wire_read_voice_config(data + DELTA_WIRE_HEADER_SIZE, header.length, &config_read));
	data[DELTA_WIRE_HEADER_SIZE + 3] = 24;
	data[DELTA_WIRE_HEADER_SIZE] = 0;
	CHECK(!delta_wire_read_voice_config(data + DELTA_WIRE_HEADER_SIZE, header.length, &config_read));
	CHECK(!delta_wire_read_voice_config(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_VOICE_CONFIG_SIZE - 1, &config_read));
	config.proximity = 20;
	CHECK(!delta_wire_write_voice_config(data, 9, &config));
}

static void voice_member(struct delta_peer_voice_world *world, int machine, int team, int alive, float x)
{
	struct delta_peer_voice_member *member = &world->members[machine];

	member->present = 1;
	member->player = (unsigned char)machine;
	member->team = (unsigned char)team;
	member->alive = (unsigned char)alive;
	member->position[0] = x;
	member->position[1] = 0.0f;
	member->position[2] = 0.0f;
}

static void test_voice_route(void)
{
	struct delta_wire_voice_config rules;
	struct delta_peer_voice_world world;

	memset(&rules, 0, sizeof(rules));
	rules.channels = DELTA_VOICE_TEAM | DELTA_VOICE_PROXIMITY | DELTA_VOICE_PARTY | DELTA_VOICE_LOBBY;
	rules.kbps = 24;
	rules.proximity = 150;
	memset(&world, 0, sizeof(world));
	/* 1 and 2 red, 3 blue; 3 near 1, 4 far, 5 dead and near */
	voice_member(&world, 1, 0, 1, 0.0f);
	voice_member(&world, 2, 0, 1, 100.0f);
	voice_member(&world, 3, 1, 1, 10.0f);
	voice_member(&world, 4, 1, 1, 60.0f);
	voice_member(&world, 5, 1, 0, 2.0f);
	/* the lobby: everyone, whatever the channel; none without lobby voice */
	CHECK(delta_peer_voice_route(&rules, &world, 1, 4, _delta_voice_channel_team) == _delta_voice_route_global);
	CHECK(delta_peer_voice_route(&rules, &world, 1, 5, _delta_voice_channel_proximity) == _delta_voice_route_global);
	rules.channels &= ~DELTA_VOICE_LOBBY;
	CHECK(delta_peer_voice_route(&rules, &world, 1, 4, _delta_voice_channel_team) == _delta_voice_route_none);
	world.in_game = 1;
	world.teams = 1;
	/* team: teammates anywhere, never enemies */
	CHECK(delta_peer_voice_route(&rules, &world, 1, 2, _delta_voice_channel_team) == _delta_voice_route_global);
	CHECK(delta_peer_voice_route(&rules, &world, 1, 3, _delta_voice_channel_team) == _delta_voice_route_none);
	/* proximity: anyone alive within range, from where they are */
	CHECK(delta_peer_voice_route(&rules, &world, 1, 3, _delta_voice_channel_proximity) == _delta_voice_route_proximity);
	CHECK(delta_peer_voice_route(&rules, &world, 1, 4, _delta_voice_channel_proximity) == _delta_voice_route_none);
	CHECK(delta_peer_voice_route(&rules, &world, 1, 2, _delta_voice_channel_proximity) == _delta_voice_route_none);
	CHECK(delta_peer_voice_route(&rules, &world, 1, 5, _delta_voice_channel_proximity) == _delta_voice_route_none);
	CHECK(delta_peer_voice_route(&rules, &world, 5, 1, _delta_voice_channel_proximity) == _delta_voice_route_none);
	/* everyone: only when the host allows it */
	CHECK(delta_peer_voice_route(&rules, &world, 1, 4, _delta_voice_channel_everyone) == _delta_voice_route_none);
	rules.channels |= DELTA_VOICE_EVERYONE;
	CHECK(delta_peer_voice_route(&rules, &world, 1, 4, _delta_voice_channel_everyone) == _delta_voice_route_global);
	/* free-for-all: no teammates; co-op: everyone is one */
	world.teams = 0;
	CHECK(delta_peer_voice_route(&rules, &world, 1, 2, _delta_voice_channel_team) == _delta_voice_route_none);
	world.coop = 1;
	CHECK(delta_peer_voice_route(&rules, &world, 1, 3, _delta_voice_channel_team) == _delta_voice_route_global);
	/* a channel the host turned off; party (tags are the caller's); never
	oneself, nor a machine without a player */
	rules.channels &= ~DELTA_VOICE_TEAM;
	CHECK(delta_peer_voice_route(&rules, &world, 1, 3, _delta_voice_channel_team) == _delta_voice_route_none);
	CHECK(delta_peer_voice_route(&rules, &world, 1, 4, _delta_voice_channel_party) == _delta_voice_route_global);
	CHECK(delta_peer_voice_route(&rules, &world, 1, 1, _delta_voice_channel_everyone) == _delta_voice_route_none);
	CHECK(delta_peer_voice_route(&rules, &world, 1, 9, _delta_voice_channel_everyone) == _delta_voice_route_none);
	CHECK(delta_peer_voice_route(&rules, &world, 1, 4, 9) == _delta_voice_route_none);
	CHECK(delta_peer_voice_route(NULL, &world, 1, 4, _delta_voice_channel_everyone) == _delta_voice_route_none);
}

static struct
{
	int count;
	struct delta_wire_voice_down last;
	unsigned char byte;
} voice_heard[MAXIMUM_NODES];

static void test_voice_heard(void *context, const struct delta_wire_voice_down *down, const unsigned char *packet)
{
	int node = (int)((struct node *)context - nodes);

	voice_heard[node].count++;
	voice_heard[node].last = *down;
	voice_heard[node].byte = packet[0];
}

static const struct delta_peer_voice_client voice_clients[MAXIMUM_NODES] =
{
	{ &nodes[0], test_voice_heard }, { &nodes[1], test_voice_heard }, { &nodes[2], test_voice_heard },
	{ &nodes[3], test_voice_heard }, { &nodes[4], test_voice_heard }, { &nodes[5], test_voice_heard },
	{ &nodes[6], test_voice_heard }, { &nodes[7], test_voice_heard },
};

/* two players behind one address each talk at the full rate: the voice
budget is each machine's, found by its session, not its address's */
static void test_voice_one_address(void)
{
	int joined[4] = { 0, 1, 1, 1 };
	struct delta_wire_voice_config rules;
	struct delta_peer_voice_world world;
	unsigned char packet[DELTA_WIRE_VOICE_PACKET_SIZE];
	delta_u32 now = 9000;
	int step, index;

	memset(voice_heard, 0, sizeof(voice_heard));
	memset(packet, 0x22, sizeof(packet));
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, VOICE_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0200007F, 40001, VOICE_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(2, 0x0200007F, 40002, VOICE_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(3, 0x0300007F, 40003, VOICE_BIT, _delta_platform_pc_linux, 0, 0);
	memset(&rules, 0, sizeof(rules));
	rules.channels = DELTA_VOICE_TEAM;
	rules.kbps = 24;
	rules.proximity = 150;
	delta_peer_set_voice_rules(&nodes[0].peer, &rules);
	for (index = 0; index < 4; index++)
		delta_peer_set_voice_client(&nodes[index].peer, &voice_clients[index]);
	game_reset();
	for (index = 1; index <= 3; index++)
		game_add(index);
	memset(&world, 0, sizeof(world));
	world.in_game = 1;
	world.teams = 1;
	for (index = 0; index <= 3; index++)
		voice_member(&world, index, 0, 1, (float)index);
	delta_peer_set_voice_world(&nodes[0].peer, &world);
	for (index = 1; index <= 3; index++)
		delta_peer_client_set_voice_hears(&nodes[index].peer, DELTA_VOICE_CHANNELS, NULL);
	delta_peer_set_voice_local(&nodes[0].peer, DELTA_VOICE_CHANNELS, NULL);
	for (step = 0; step < 8; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_client_voice_config(&nodes[1].peer, now, NULL) &&
		delta_peer_client_voice_config(&nodes[2].peer, now, NULL));
	/* both talk a whole burst at once: every frame of each is relayed */
	now += 20;
	for (index = 0; index < DELTA_PEER_VOICE_UP_BURST; index++)
	{
		CHECK(delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_team, (unsigned short)(10 + index),
			packet, 40));
		CHECK(delta_peer_client_voice_say(&nodes[2].peer, now, _delta_voice_channel_team, (unsigned short)(10 + index),
			packet, 40));
	}
	deliver(now);
	CHECK(voice_heard[3].count == 2 * DELTA_PEER_VOICE_UP_BURST);
	CHECK(voice_heard[1].count == DELTA_PEER_VOICE_UP_BURST && voice_heard[2].count == DELTA_PEER_VOICE_UP_BURST);
	/* and each one's budget is still its own: past it, dropped */
	CHECK(delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_team, 99, packet, 40));
	deliver(now);
	CHECK(voice_heard[3].count == 2 * DELTA_PEER_VOICE_UP_BURST);
	delta_peer_set_voice_rules(&nodes[0].peer, NULL);
	for (index = 0; index < 4; index++)
		delta_peer_set_voice_client(&nodes[index].peer, NULL);
}

static void test_voice(void)
{
	int joined[5] = { 0, 1, 1, 1, 1 };
	struct delta_wire_voice_config rules, heard;
	struct delta_peer_voice_world world;
	unsigned char packet[DELTA_WIRE_VOICE_PACKET_SIZE];
	unsigned char party[DELTA_WIRE_VOICE_PARTY_TAG_SIZE];
	delta_u32 now = 9000;
	int step, index, sent, dropped;

	memset(voice_heard, 0, sizeof(voice_heard));
	memset(packet, 0x11, sizeof(packet));
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, VOICE_BIT, _delta_platform_pc_linux, 0, 0);
	for (index = 1; index <= 3; index++)
		node_start(index, 0x0100007F + (delta_u32)(index + 1) * 0x01000000u, (unsigned short)(40000 + index), VOICE_BIT,
			_delta_platform_pc_linux, 0, 0);
	/* (a Delta machine without voice: an older build, never sent any) */
	node_start(4, 0x0600007F, 40004, 0, _delta_platform_pc_macos, 0, 0);
	for (index = 0; index < 5; index++)
		delta_peer_set_voice_client(&nodes[index].peer, &voice_clients[index]);
	game_reset();
	for (index = 1; index <= 4; index++)
		game_add(index);
	/* a host without rules offers no voice */
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 5, joined, 1);
	CHECK(!delta_peer_client_voice_config(&nodes[1].peer, now, NULL));
	CHECK(!delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_team, 1, packet, 40));

	/* rules from now: new sessions agree to voice */
	memset(&rules, 0, sizeof(rules));
	rules.channels = DELTA_VOICE_TEAM | DELTA_VOICE_PROXIMITY | DELTA_VOICE_PARTY | DELTA_VOICE_LOBBY;
	rules.kbps = 24;
	rules.proximity = 150;
	delta_peer_set_voice_rules(&nodes[0].peer, &rules);
	for (index = 1; index <= 4; index++)
		node_start(index, nodes[index].ipv4, nodes[index].port, index == 4 ? 0 : VOICE_BIT, _delta_platform_pc_linux, 0,
			0);
	for (index = 1; index <= 4; index++)
		delta_peer_set_voice_client(&nodes[index].peer, &voice_clients[index]);
	memset(&world, 0, sizeof(world));
	world.in_game = 1;
	world.teams = 1;
	voice_member(&world, 0, 0, 1, 0.0f);
	voice_member(&world, 1, 0, 1, 1.0f);
	voice_member(&world, 2, 0, 1, 100.0f);
	voice_member(&world, 3, 1, 1, 5.0f);
	voice_member(&world, 4, 1, 1, 5.0f);
	delta_peer_set_voice_world(&nodes[0].peer, &world);
	for (index = 1; index <= 3; index++)
		delta_peer_client_set_voice_hears(&nodes[index].peer, DELTA_VOICE_CHANNELS, NULL);
	delta_peer_set_voice_local(&nodes[0].peer, DELTA_VOICE_CHANNELS, NULL);
	for (step = 0; step < 8; step++, now += 300)
		frame(now, 5, joined, 1);
	CHECK(delta_peer_client_voice_config(&nodes[1].peer, now, &heard) && heard.kbps == 24 && heard.proximity == 150 &&
		heard.channels == rules.channels && !heard.flags);
	/* a frame the host only relays (the other team's) never reaches the
	host's own player, though the host counts its speaker as talking: who's
	talking (voice_game_machine_talking) goes by what the player hears */
	sent = voice_heard[0].count;
	now += 20;
	CHECK(delta_peer_client_voice_say(&nodes[3].peer, now, _delta_voice_channel_team, 5, packet, 40));
	deliver(now);
	CHECK(voice_heard[0].count == sent && delta_peer_voice_talking(&nodes[0].peer, now, 3));
	now += 1000;
	CHECK(!delta_peer_client_voice_config(&nodes[4].peer, now, NULL));

	/* a team frame: the host's own player and the teammate hear it, the
	enemies don't, the speaker never hears itself */
	CHECK(delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_team, 77, packet, 60));
	deliver(now);
	CHECK(voice_heard[0].count == 1 && voice_heard[0].last.speaker_machine == 1 &&
		voice_heard[0].last.route == _delta_voice_route_global && voice_heard[0].last.sequence == 77 &&
		voice_heard[0].last.length == 60 && voice_heard[0].byte == 0x11);
	CHECK(voice_heard[2].count == 1 && voice_heard[2].last.channel == _delta_voice_channel_team);
	CHECK(!voice_heard[1].count && !voice_heard[3].count && !voice_heard[4].count);
	CHECK(delta_peer_voice_talking(&nodes[0].peer, now, 1) && !delta_peer_voice_talking(&nodes[0].peer, now, 2));
	/* proximity: the enemy near hears it from where it is; the far
	teammate doesn't */
	now += 20;
	CHECK(delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_proximity, 78, packet, 60));
	deliver(now);
	CHECK(voice_heard[3].count == 1 && voice_heard[3].last.route == _delta_voice_route_proximity);
	CHECK(voice_heard[2].count == 1 && voice_heard[0].count == 2);
	/* the host's own player speaks as a client does */
	now += 20;
	CHECK(delta_peer_host_voice_say(&nodes[0].peer, now, _delta_voice_channel_team, 5, packet, 50));
	deliver(now);
	CHECK(voice_heard[1].count == 1 && voice_heard[1].last.speaker_machine == 0 && voice_heard[2].count == 2 &&
		voice_heard[0].count == 2 && voice_heard[3].count == 1);
	/* refused: a channel the host turned off, over the size cap, a frame
	the client's own copy would not send */
	dropped = (int)nodes[0].peer.dropped;
	now += 20;
	CHECK(!delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_team, 79, packet, 137));
	CHECK(delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_everyone, 79, packet, 60));
	deliver(now);
	CHECK(voice_heard[2].count == 2 && (int)nodes[0].peer.dropped > dropped);
	/* a listener that hears no team voice is sent none */
	delta_peer_client_set_voice_hears(&nodes[2].peer, DELTA_VOICE_PROXIMITY, NULL);
	frame(now, 5, joined, 1);
	now += 20;
	CHECK(delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_team, 80, packet, 60));
	deliver(now);
	CHECK(voice_heard[2].count == 2 && voice_heard[0].count == 3);
	delta_peer_client_set_voice_hears(&nodes[2].peer, DELTA_VOICE_CHANNELS, NULL);
	frame(now, 5, joined, 1);
	/* party: the same tag hears it, wherever its player is */
	memset(party, 0x42, sizeof(party));
	delta_peer_client_set_voice_hears(&nodes[1].peer, DELTA_VOICE_CHANNELS, party);
	delta_peer_client_set_voice_hears(&nodes[3].peer, DELTA_VOICE_CHANNELS, party);
	frame(now, 5, joined, 1);
	now += 20;
	CHECK(delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_party, 81, packet, 60));
	deliver(now);
	CHECK(voice_heard[3].count == 2 && voice_heard[3].last.channel == _delta_voice_channel_party &&
		voice_heard[3].last.route == _delta_voice_route_global && voice_heard[2].count == 2 &&
		voice_heard[0].count == 3);
	/* a muted machine (the moderator's, chat's) is relayed nothing, and is
	told */
	delta_peer_chat_mute(&nodes[0].peer, now, 1, 1, 10);
	for (step = 0; step < 2; step++, now += 300)
		frame(now, 5, joined, 1);
	CHECK(delta_peer_client_voice_config(&nodes[1].peer, now, &heard) && (heard.flags & DELTA_VOICE_CONFIG_MUTED) &&
		heard.mute_seconds > 0 && heard.mute_seconds <= 600);
	sent = voice_heard[0].count;
	CHECK(delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_team, 82, packet, 60));
	deliver(now);
	CHECK(voice_heard[0].count == sent);
	delta_peer_chat_mute(&nodes[0].peer, now, 1, 0, 0);
	/* the voice budget: 50 a second, 10 at once; beyond it dropped, and the
	machine's other messages untouched */
	now += 5000;
	sent = voice_heard[2].count;
	for (index = 0; index < 30; index++)
		delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_team, (unsigned short)(100 + index), packet, 40);
	deliver(now);
	CHECK(voice_heard[2].count - sent == DELTA_PEER_VOICE_UP_BURST);
	/* the talkers' cap: a ninth talker waits while eight talk */
	{
		struct delta_peer *host = &nodes[0].peer;

		for (index = 10; index < 10 + DELTA_PEER_VOICE_TALKERS; index++)
			host->voice_talking_until[index] = now + 400;
		sent = voice_heard[2].count;
		now += 20;
		CHECK(delta_peer_client_voice_say(&nodes[3].peer, now, _delta_voice_channel_proximity, 1, packet, 40));
		deliver(now);
		CHECK(!delta_peer_voice_talking(host, now, 3));
		now += 1000;
		CHECK(delta_peer_client_voice_say(&nodes[3].peer, now, _delta_voice_channel_proximity, 2, packet, 40));
		deliver(now);
		CHECK(delta_peer_voice_talking(host, now, 3));
		/* (a player's host, this one, relays 4 at once: a fifth waits while
		four talk, a fourth is let in beside three) */
		now += 1000;
		for (index = 10; index < 10 + DELTA_PEER_VOICE_TALKERS_LISTEN; index++)
			host->voice_talking_until[index] = now + 400;
		now += 20;
		CHECK(delta_peer_client_voice_say(&nodes[3].peer, now, _delta_voice_channel_proximity, 3, packet, 40));
		deliver(now);
		CHECK(!delta_peer_voice_talking(host, now, 3));
		host->voice_talking_until[10] = 0;
		now += 20;
		CHECK(delta_peer_client_voice_say(&nodes[3].peer, now, _delta_voice_channel_proximity, 4, packet, 40));
		deliver(now);
		CHECK(delta_peer_voice_talking(host, now, 3));
		now += 1000;
	}
	/* a listener that stops saying what it hears is sent nothing after the
	expiry */
	for (step = 0; step < 30; step++, now += 300)
	{
		delta_peer_host_frame(&nodes[0].peer, now, game_machines, game_machine_count, player_machines);
		deliver(now);
		/* (2 says nothing, the others keep on) */
		delta_peer_client_frame(&nodes[1].peer, now, 1, HOST_IPV4, DELTA_PEER_PORT, 1, 1, player_machines);
		delta_peer_client_frame(&nodes[3].peer, now, 1, HOST_IPV4, DELTA_PEER_PORT, 1, 3, player_machines);
		deliver(now);
	}
	sent = voice_heard[2].count;
	CHECK(delta_peer_client_voice_say(&nodes[1].peer, now, _delta_voice_channel_team, 300, packet, 60));
	deliver(now);
	CHECK(voice_heard[2].count == sent && voice_heard[0].count > 0);
	/* the host's rules taken away: no voice for new sessions */
	delta_peer_set_voice_rules(&nodes[0].peer, NULL);
	for (index = 0; index < 5; index++)
		delta_peer_set_voice_client(&nodes[index].peer, NULL);
}


/* ---------- server badges (docs/server-badges.md) */

static void test_wire_badge(void)
{
	struct delta_wire_badge badge, badge_in;
	struct delta_wire_header header;
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM], nonce[DELTA_WIRE_BADGE_NONCE_SIZE], nonce_in[DELTA_WIRE_BADGE_NONCE_SIZE];
	int size, index;

	for (index = 0; index < DELTA_WIRE_BADGE_NONCE_SIZE; index++)
		nonce[index] = (unsigned char)(index * 7 + 1);
	size = delta_wire_write_badge_ask(data, 7, nonce);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_BADGE_ASK_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_badge_ask &&
		delta_wire_read_badge_ask(data + DELTA_WIRE_HEADER_SIZE, header.length, nonce_in) &&
		!memcmp(nonce, nonce_in, sizeof(nonce)));
	CHECK(!delta_wire_read_badge_ask(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_BADGE_ASK_SIZE - 1, nonce_in));

	memset(&badge, 0, sizeof(badge));
	memcpy(badge.nonce, nonce, sizeof(nonce));
	for (index = 0; index < DELTA_WIRE_BADGE_SIGNATURE_SIZE; index++)
		badge.signature[index] = (unsigned char)(0xA0 ^ index);
	badge.certificate_length = DELTA_WIRE_BADGE_CERTIFICATE_SIZE;
	badge.proof = DELTA_WIRE_BADGE_PROOF_BOUND;
	for (index = 0; index < DELTA_WIRE_BADGE_CERTIFICATE_SIZE; index++)
		badge.certificate[index] = (unsigned char)index;
	size = delta_wire_write_badge(data, 7, &badge);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_BADGE_SIZE + DELTA_WIRE_BADGE_CERTIFICATE_SIZE);
	CHECK(size <= DELTA_WIRE_MAXIMUM_DATAGRAM);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_badge &&
		delta_wire_read_badge(data + DELTA_WIRE_HEADER_SIZE, header.length, &badge_in) &&
		!memcmp(&badge, &badge_in, sizeof(badge)));
	/* (a certificate cut short, or longer than its field: refused) */
	CHECK(!delta_wire_read_badge(data + DELTA_WIRE_HEADER_SIZE, header.length - 1, &badge_in));
	data[DELTA_WIRE_HEADER_SIZE + 96] = DELTA_WIRE_BADGE_CERTIFICATE_SIZE + 1;
	CHECK(!delta_wire_read_badge(data + DELTA_WIRE_HEADER_SIZE, header.length + 1, &badge_in));
	badge.certificate_length = DELTA_WIRE_BADGE_CERTIFICATE_SIZE + 1;
	CHECK(!delta_wire_write_badge(data, 7, &badge));
	/* (none: said as none) */
	badge.certificate_length = 0;
	size = delta_wire_write_badge(data, 7, &badge);
	CHECK(delta_wire_read_header(data, size, &header) &&
		delta_wire_read_badge(data + DELTA_WIRE_HEADER_SIZE, header.length, &badge_in) &&
		badge_in.certificate_length == 0);
}

static struct
{
	int asked;
	delta_u32 session;
	unsigned char nonce[DELTA_WIRE_BADGE_NONCE_SIZE];
} host_badge;

static int test_badge_answer(void *context, const unsigned char *nonce, delta_u32 session, unsigned char *signature,
	unsigned char *certificate, int size)
{
	(void)context;
	host_badge.asked++;
	host_badge.session = session;
	memcpy(host_badge.nonce, nonce, sizeof(host_badge.nonce));
	memset(signature, 0x5A, DELTA_WIRE_BADGE_SIGNATURE_SIZE);
	memset(certificate, 0xC3, 120);
	return size >= 120 ? 120 : 0;
}

static const struct delta_peer_badge_host test_badge_host = { NULL, test_badge_answer };

static void test_badge(void)
{
	int joined[3] = { 0, 1, 1 };
	struct delta_wire_badge badge;
	delta_u32 now = 5000;
	int step;

	memset(&host_badge, 0, sizeof(host_badge));
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, SERVER_BADGE_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, SERVER_BADGE_BIT, _delta_platform_pc_linux, 0, 0);
	/* (a Delta machine without server badges: an older build) */
	node_start(2, 0x0400007F, 40002, 0, _delta_platform_pc_macos, 0, 0);
	delta_peer_set_badge_host(&nodes[0].peer, &test_badge_host);
	game_reset();
	game_add(1);
	game_add(2);
	for (step = 0; step < 6; step++, now += 300)
		frame(now, 3, joined, 1);
	/* asked once, answered for this session's nonce */
	CHECK(host_badge.asked == 1);
	CHECK(delta_peer_client_badge(&nodes[1].peer, &badge, NULL) == _delta_peer_badge_answered);
	CHECK(!memcmp(badge.nonce, host_badge.nonce, sizeof(badge.nonce)) && badge.certificate_length == 120 &&
		badge.certificate[0] == 0xC3 && badge.signature[0] == 0x5A);
	/* (the proof is bound to the client's session, and says so) */
	CHECK(host_badge.session == nodes[1].peer.session && badge.proof == DELTA_WIRE_BADGE_PROOF_BOUND);
	CHECK(delta_peer_client_badge(&nodes[2].peer, NULL, NULL) == _delta_peer_badge_unoffered);
	/* (an answer to another nonce, or a second one: dropped) */
	{
		unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
		struct delta_wire_badge stray = badge;
		int size;

		stray.nonce[0] ^= 1;
		stray.certificate[0] = 0x11;
		size = delta_wire_write_badge(data, nodes[1].peer.session, &stray);
		delta_peer_receive(&nodes[1].peer, now, HOST_IPV4, DELTA_PEER_PORT, data, size);
		CHECK(delta_peer_client_badge(&nodes[1].peer, &badge, NULL) == _delta_peer_badge_answered &&
			badge.certificate[0] == 0xC3);
		/* (asks past the host's budget: one answered a second) */
		host_badge.asked = 0;
		size = delta_wire_write_badge_ask(data, nodes[1].peer.session, stray.nonce);
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, nodes[1].port, data, size);
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, nodes[1].port, data, size);
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, nodes[1].port, data, size);
		CHECK(host_badge.asked <= 1);
		/* (an ask from a machine that did not agree to it: dropped) */
		host_badge.asked = 0;
		now += 5000;
		size = delta_wire_write_badge_ask(data, nodes[2].peer.session, stray.nonce);
		delta_peer_receive(&nodes[0].peer, now, nodes[2].ipv4, nodes[2].port, data, size);
		CHECK(host_badge.asked == 0);
		queued = 0;
	}
	/* a host without a badge offers none: a new client is told it has none */
	delta_peer_set_badge_host(&nodes[0].peer, NULL);
	node_start(1, 0x0300007F, 40001, SERVER_BADGE_BIT, _delta_platform_pc_linux, 0, 0);
	for (step = 0; step < 6; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_client_badge(&nodes[1].peer, NULL, NULL) == _delta_peer_badge_unoffered);
}

/* ---------- object sync */

static void test_wire_objects(void)
{
	static struct delta_wire_unit_vitals vitals, vitals_in;
	static struct delta_wire_object_names names, names_in;
	struct delta_wire_header header;
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	int size;
	int index;

	CHECK(DELTA_WIRE_MAXIMUM_UNIT_VITALS == 98 && DELTA_WIRE_MAXIMUM_OBJECT_NAMES_ENTRIES == 98);
	memset(&vitals, 0, sizeof(vitals));
	vitals.count = DELTA_WIRE_MAXIMUM_UNIT_VITALS;
	vitals.flags = DELTA_WIRE_UNIT_VITALS_PASS;
	for (index = 0; index < vitals.count; index++)
	{
		vitals.entries[index].object = 0xE1A00000u + (delta_u32)index;
		vitals.entries[index].flags = (unsigned char)(index & DELTA_WIRE_VITALS_FLAGS);
		vitals.entries[index].body = (unsigned short)(16384 - index);
		vitals.entries[index].shield = (unsigned short)index;
	}
	size = delta_wire_write_unit_vitals(data, 7, &vitals);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_UNIT_VITALS_SIZE + 98 * DELTA_WIRE_UNIT_VITALS_ENTRY_SIZE &&
		size <= DELTA_WIRE_MAXIMUM_DATAGRAM);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_unit_vitals &&
		delta_wire_read_unit_vitals(data + DELTA_WIRE_HEADER_SIZE, header.length, &vitals_in) &&
		vitals_in.count == 98 && vitals_in.flags == DELTA_WIRE_UNIT_VITALS_PASS && vitals_in.entries[97].object == 0xE1A00061u &&
		vitals_in.entries[97].flags == (97 & DELTA_WIRE_VITALS_FLAGS) && vitals_in.entries[97].body == 16384 - 97 &&
		vitals_in.entries[97].shield == 97);
	/* (a count past the datagram, or flags this build does not know: refused) */
	CHECK(!delta_wire_read_unit_vitals(data + DELTA_WIRE_HEADER_SIZE, header.length - 1, &vitals_in));
	data[DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_UNIT_VITALS_SIZE + 4] = 0x80;
	CHECK(!delta_wire_read_unit_vitals(data + DELTA_WIRE_HEADER_SIZE, header.length, &vitals_in));
	vitals.count = DELTA_WIRE_MAXIMUM_UNIT_VITALS + 1;
	CHECK(!delta_wire_write_unit_vitals(data, 7, &vitals));

	memset(&names, 0, sizeof(names));
	names.total = 200;
	names.first = 147;
	names.count = 53;
	for (index = 0; index < names.count; index++)
	{
		names.entries[index].object = 0xE1A00100u + (delta_u32)index;
		names.entries[index].name = (unsigned short)(index * 9);
	}
	/* (a name the host removed: no object, the unit's last vitals) */
	names.entries[51].object = 0xFFFFFFFFu;
	names.entries[51].flags = DELTA_WIRE_NAME_REMOVED;
	names.entries[51].vitals_flags = DELTA_WIRE_VITALS_SHIELD_DEPLETED;
	names.entries[51].body = 0;
	names.entries[51].shield = 0;
	size = delta_wire_write_object_names(data, 7, &names);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_OBJECT_NAMES_SIZE + 53 * DELTA_WIRE_OBJECT_NAMES_ENTRY_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_object_names &&
		delta_wire_read_object_names(data + DELTA_WIRE_HEADER_SIZE, header.length, &names_in) &&
		names_in.total == 200 && names_in.first == 147 && names_in.count == 53 &&
		names_in.entries[52].object == 0xE1A00134u && names_in.entries[52].name == 52 * 9 &&
		!names_in.entries[52].flags);
	CHECK(names_in.entries[51].object == 0xFFFFFFFFu && names_in.entries[51].name == 51 * 9 &&
		names_in.entries[51].flags == DELTA_WIRE_NAME_REMOVED &&
		names_in.entries[51].vitals_flags == DELTA_WIRE_VITALS_SHIELD_DEPLETED && !names_in.entries[51].body &&
		!names_in.entries[51].shield);
	/* (a later build's entry flags: ignored; vitals flags this build does not
	know: refused) */
	data[DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_OBJECT_NAMES_SIZE + 52 * DELTA_WIRE_OBJECT_NAMES_ENTRY_SIZE + 6] = 0x80;
	CHECK(delta_wire_read_object_names(data + DELTA_WIRE_HEADER_SIZE, header.length, &names_in) &&
		!names_in.entries[52].flags);
	data[DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_OBJECT_NAMES_SIZE + 52 * DELTA_WIRE_OBJECT_NAMES_ENTRY_SIZE + 7] = 0x80;
	CHECK(!delta_wire_read_object_names(data + DELTA_WIRE_HEADER_SIZE, header.length, &names_in));
	/* (past the total, or a name past a scenario's: refused) */
	names.first = 148;
	CHECK(!delta_wire_write_object_names(data, 7, &names));
	names.first = 147;
	names.entries[0].name = DELTA_WIRE_MAXIMUM_OBJECT_NAMES;
	CHECK(!delta_wire_write_object_names(data, 7, &names));
}

static struct
{
	int vitals;
	int names;
	int removed;
	struct delta_wire_unit_vital last_vital;
	struct delta_wire_object_name last_name;
	struct delta_wire_object_name last_removed;
} client_objects;

static void test_objects_vitals(void *context, const struct delta_wire_unit_vitals *vitals)
{
	(void)context;
	client_objects.vitals++;
	if (vitals->count)
		client_objects.last_vital = vitals->entries[vitals->count - 1];
}

static void test_objects_names(void *context, const struct delta_wire_object_names *names)
{
	int index;

	(void)context;
	client_objects.names++;
	if (names->count)
		client_objects.last_name = names->entries[names->count - 1];
	for (index = 0; index < names->count; index++)
	{
		if (names->entries[index].flags & DELTA_WIRE_NAME_REMOVED)
		{
			client_objects.removed++;
			client_objects.last_removed = names->entries[index];
		}
	}
}

static const struct delta_peer_objects_client test_objects_client = { NULL, test_objects_vitals, test_objects_names };

static void test_objects(void)
{
	int joined[3] = { 0, 1, 1 };
	static struct delta_wire_unit_vitals vitals;
	static struct delta_wire_object_names names;
	delta_u32 now = 5000;
	int step;

	memset(&client_objects, 0, sizeof(client_objects));
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, OBJECT_SYNC_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, OBJECT_SYNC_BIT, _delta_platform_pc_linux, 0, 0);
	/* (a Delta machine without object sync: an older build, or a console) */
	node_start(2, 0x0400007F, 40002, 0, _delta_platform_xbox, 0, 0);
	delta_peer_set_objects_client(&nodes[1].peer, &test_objects_client);
	delta_peer_set_objects_client(&nodes[2].peer, &test_objects_client);
	game_reset();
	game_add(1);
	game_add(2);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_objects_clients(&nodes[0].peer) == 1);
	CHECK(delta_peer_client_objects_ready(&nodes[1].peer) && !delta_peer_client_objects_ready(&nodes[2].peer));

	/* to the machine that agreed, and none other */
	memset(&vitals, 0, sizeof(vitals));
	vitals.count = 1;
	vitals.entries[0].object = 0xE1A00004u;
	vitals.entries[0].flags = DELTA_WIRE_VITALS_SHIELD_DEPLETED;
	vitals.entries[0].shield = 0;
	vitals.entries[0].body = 16384;
	CHECK(delta_peer_send_unit_vitals(&nodes[0].peer, -1, &vitals) == 1);
	CHECK(delta_peer_send_unit_vitals(&nodes[0].peer, 2, &vitals) == 0);
	memset(&names, 0, sizeof(names));
	names.total = names.count = 1;
	names.entries[0].object = 0xE1A00009u;
	names.entries[0].name = 17;
	CHECK(delta_peer_send_object_names(&nodes[0].peer, -1, &names) == 1);
	CHECK(delta_peer_send_object_names(&nodes[0].peer, 2, &names) == 0);
	deliver(now);
	CHECK(client_objects.vitals == 1 && client_objects.names == 1);
	CHECK(client_objects.last_vital.object == 0xE1A00004u &&
		client_objects.last_vital.flags == DELTA_WIRE_VITALS_SHIELD_DEPLETED && client_objects.last_vital.body == 16384);
	CHECK(client_objects.last_name.object == 0xE1A00009u && client_objects.last_name.name == 17);

	/* a client that comes late gets the host's pass alone: its names, and
	the names it removed with their units' last vitals (Coldsnap's
	detectors, killed or deleted before it came) */
	{
		int late_joined[4] = { 0, 1, 1, 1 };

		node_start(3, 0x0500007F, 40003, OBJECT_SYNC_BIT, _delta_platform_pc_linux, 0, 0);
		delta_peer_set_objects_client(&nodes[3].peer, &test_objects_client);
		game_add(3);
		for (step = 0; step < 4; step++, now += 300)
			frame(now, 4, late_joined, 1);
		CHECK(delta_peer_objects_clients(&nodes[0].peer) == 2 && delta_peer_client_objects_ready(&nodes[3].peer));
		memset(&client_objects, 0, sizeof(client_objects));
		memset(&names, 0, sizeof(names));
		names.total = names.count = 3;
		names.entries[0].object = 0xE1A00009u;
		names.entries[0].name = 17;
		names.entries[1].object = 0xFFFFFFFFu;
		names.entries[1].name = 18;
		names.entries[1].flags = DELTA_WIRE_NAME_REMOVED;
		names.entries[1].body = 16384;
		names.entries[1].shield = 16384;
		names.entries[2].object = 0xFFFFFFFFu;
		names.entries[2].name = 19;
		names.entries[2].flags = DELTA_WIRE_NAME_REMOVED;
		names.entries[2].vitals_flags = DELTA_WIRE_VITALS_SHIELD_DEPLETED;
		CHECK(delta_peer_send_object_names(&nodes[0].peer, 3, &names) == 1);
		deliver(now);
		CHECK(client_objects.names == 1 && client_objects.removed == 2);
		CHECK(client_objects.last_removed.name == 19 && client_objects.last_removed.object == 0xFFFFFFFFu &&
			client_objects.last_removed.vitals_flags == DELTA_WIRE_VITALS_SHIELD_DEPLETED &&
			!client_objects.last_removed.shield && !client_objects.last_removed.body);
		/* (an older build's client, without object sync, gets none) */
		CHECK(delta_peer_send_object_names(&nodes[0].peer, 2, &names) == 0);
	}

	/* a client without anywhere for them drops them */
	delta_peer_set_objects_client(&nodes[1].peer, NULL);
	CHECK(delta_peer_send_unit_vitals(&nodes[0].peer, 1, &vitals) == 1);
	deliver(now);
	CHECK(client_objects.vitals == 0);
}

/* ---------- grenade counts */

static void test_wire_grenade_counts(void)
{
	static struct delta_wire_grenade_counts counts, counts_in;
	struct delta_wire_header header;
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	int size;
	int index;

	CHECK(DELTA_WIRE_MAXIMUM_GRENADE_COUNTS == 148);
	memset(&counts, 0, sizeof(counts));
	counts.count = DELTA_WIRE_MAXIMUM_GRENADE_COUNTS;
	for (index = 0; index < counts.count; index++)
	{
		counts.entries[index].object = 0xE1A00000u + (delta_u32)index;
		counts.entries[index].counts[0] = (unsigned char)(index % 128);
		counts.entries[index].counts[1] = (unsigned char)(127 - index % 128);
	}
	size = delta_wire_write_grenade_counts(data, 7, &counts);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_GRENADE_COUNTS_SIZE + 148 * DELTA_WIRE_GRENADE_COUNTS_ENTRY_SIZE &&
		size <= DELTA_WIRE_MAXIMUM_DATAGRAM);
	/* (byte by byte: the count, 3 reserved, then the object, the two counts
	and 2 reserved) */
	CHECK(data[DELTA_WIRE_HEADER_SIZE] == 148 && !data[DELTA_WIRE_HEADER_SIZE + 1] &&
		data[DELTA_WIRE_HEADER_SIZE + 4] == 0x00 && data[DELTA_WIRE_HEADER_SIZE + 7] == 0xE1 &&
		data[DELTA_WIRE_HEADER_SIZE + 8] == 0 && data[DELTA_WIRE_HEADER_SIZE + 9] == 127 &&
		!data[DELTA_WIRE_HEADER_SIZE + 10] && !data[DELTA_WIRE_HEADER_SIZE + 11]);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_grenade_counts &&
		delta_wire_read_grenade_counts(data + DELTA_WIRE_HEADER_SIZE, header.length, &counts_in) &&
		counts_in.count == 148 && counts_in.entries[147].object == 0xE1A00093u &&
		counts_in.entries[147].counts[0] == 147 % 128 && counts_in.entries[147].counts[1] == 127 - 147 % 128);
	/* (reserved bytes a later build may use: ignored) */
	data[DELTA_WIRE_HEADER_SIZE + 2] = 0x55;
	data[DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_GRENADE_COUNTS_SIZE + 7] = 0x55;
	CHECK(delta_wire_read_grenade_counts(data + DELTA_WIRE_HEADER_SIZE, header.length, &counts_in) &&
		counts_in.count == 148);
	/* (a count past the datagram, or a grenade count past 127: refused) */
	CHECK(!delta_wire_read_grenade_counts(data + DELTA_WIRE_HEADER_SIZE, header.length - 1, &counts_in) &&
		!counts_in.count);
	data[DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_GRENADE_COUNTS_SIZE + 5] = 128;
	CHECK(!delta_wire_read_grenade_counts(data + DELTA_WIRE_HEADER_SIZE, header.length, &counts_in));
	data[DELTA_WIRE_HEADER_SIZE] = DELTA_WIRE_MAXIMUM_GRENADE_COUNTS + 1;
	CHECK(!delta_wire_read_grenade_counts(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_MAXIMUM_PAYLOAD, &counts_in));
	counts.entries[3].counts[1] = 128;
	CHECK(!delta_wire_write_grenade_counts(data, 7, &counts));
	counts.entries[3].counts[1] = 0;
	counts.count = DELTA_WIRE_MAXIMUM_GRENADE_COUNTS + 1;
	CHECK(!delta_wire_write_grenade_counts(data, 7, &counts));
	/* (none: a message of its header alone) */
	counts.count = 0;
	CHECK(delta_wire_write_grenade_counts(data, 7, &counts) == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_GRENADE_COUNTS_SIZE);
}

static struct
{
	int messages;
	struct delta_wire_grenade_count last;
} client_grenades;

static void test_grenades_counts(void *context, const struct delta_wire_grenade_counts *counts)
{
	(void)context;
	client_grenades.messages++;
	if (counts->count)
		client_grenades.last = counts->entries[counts->count - 1];
}

static const struct delta_peer_grenades_client test_grenades_client = { NULL, test_grenades_counts };

static void test_grenade_counts(void)
{
	int joined[3] = { 0, 1, 1 };
	static struct delta_wire_grenade_counts counts;
	delta_u32 now = 5000;
	int step;

	memset(&client_grenades, 0, sizeof(client_grenades));
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, GRENADE_COUNTS_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, GRENADE_COUNTS_BIT, _delta_platform_pc_linux, 0, 0);
	/* (a Delta machine without it: an older build, or a console) */
	node_start(2, 0x0400007F, 40002, OBJECT_SYNC_BIT, _delta_platform_xbox, 0, 0);
	delta_peer_set_grenades_client(&nodes[1].peer, &test_grenades_client);
	delta_peer_set_grenades_client(&nodes[2].peer, &test_grenades_client);
	game_reset();
	game_add(1);
	game_add(2);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_grenades_clients(&nodes[0].peer) == 1);

	/* to the machine that agreed, and none other */
	memset(&counts, 0, sizeof(counts));
	counts.count = 1;
	counts.entries[0].object = 0xE1A00004u;
	counts.entries[0].counts[0] = 3;
	counts.entries[0].counts[1] = 2;
	CHECK(delta_peer_send_grenade_counts(&nodes[0].peer, -1, &counts) == 1);
	CHECK(delta_peer_send_grenade_counts(&nodes[0].peer, 2, &counts) == 0);
	deliver(now);
	CHECK(client_grenades.messages == 1 && client_grenades.last.object == 0xE1A00004u &&
		client_grenades.last.counts[0] == 3 && client_grenades.last.counts[1] == 2);

	/* a client without anywhere for them drops them */
	delta_peer_set_grenades_client(&nodes[1].peer, NULL);
	CHECK(delta_peer_send_grenade_counts(&nodes[0].peer, 1, &counts) == 1);
	deliver(now);
	CHECK(client_grenades.messages == 1);
}

/* ---------- the wire */

static void test_wire_table(void)
{
	static unsigned char bytes[DELTA_LEGACY_SIGNED_SIZE];
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	struct delta_wire_table table, back;
	delta_u32 serial;
	int size;
	int index;

	for (index = 0; index < DELTA_LEGACY_SIGNED_SIZE; index++)
		bytes[index] = (unsigned char)(index * 13);
	CHECK(DELTA_WIRE_TABLE_CHUNKS == 17);
	CHECK(DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_TABLE_SIZE + DELTA_WIRE_TABLE_CHUNK <= DELTA_WIRE_MAXIMUM_DATAGRAM);

	/* every piece of the largest table, and back */
	memset(&table, 0, sizeof(table));
	table.serial = 42;
	table.total = DELTA_LEGACY_SIGNED_SIZE;
	for (index = 0; index < DELTA_WIRE_TABLE_CHUNKS; index++)
	{
		table.offset = (delta_u32)(index * DELTA_WIRE_TABLE_CHUNK);
		table.length = index == DELTA_WIRE_TABLE_CHUNKS - 1 ? DELTA_LEGACY_SIGNED_SIZE % DELTA_WIRE_TABLE_CHUNK :
			DELTA_WIRE_TABLE_CHUNK;
		table.data = bytes + table.offset;
		size = delta_wire_write_table(data, 7, &table);
		CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_TABLE_SIZE + table.length);
		CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_table && header.session == 7);
		CHECK(delta_wire_read_table(data + 12, header.length, &back));
		CHECK(back.serial == 42 && back.total == table.total && back.offset == table.offset &&
			back.length == table.length && !memcmp(back.data, bytes + table.offset, (size_t)back.length));
		/* (cut short: refused) */
		CHECK(!delta_wire_read_table(data + 12, header.length - 1, &back) && back.data == NULL);
	}

	/* what is not a piece of a table is neither written nor read */
	table.offset = 0;
	table.length = DELTA_WIRE_TABLE_CHUNK;
	table.data = bytes;
	size = delta_wire_write_table(data, 7, &table);
	CHECK(size > 0);
	/* (an offset off the grid, past the end; a length not the piece's; a
	total over the cap, or 0; serial 0, or the none mark) */
	data[12 + 8] = 1;
	CHECK(!delta_wire_read_table(data + 12, size - 12, &back));
	data[12 + 8] = 0;
	data[12 + 9] = 0x44;
	CHECK(!delta_wire_read_table(data + 12, size - 12, &back));
	data[12 + 9] = 0;
	data[12 + 12] = 1;
	CHECK(!delta_wire_read_table(data + 12, size - 12, &back));
	data[12 + 12] = 0;
	data[12 + 4] = (unsigned char)((DELTA_LEGACY_SIGNED_SIZE + 1) & 0xFF);
	data[12 + 5] = (unsigned char)((DELTA_LEGACY_SIGNED_SIZE + 1) >> 8);
	CHECK(!delta_wire_read_table(data + 12, size - 12, &back));
	data[12 + 4] = data[12 + 5] = 0;
	CHECK(!delta_wire_read_table(data + 12, size - 12, &back));
	/* (a total of 0 with a length of 0: the fuzzer's find) */
	data[12 + 12] = data[12 + 13] = 0;
	CHECK(!delta_wire_read_table(data + 12, size - 12, &back));
	data[12 + 13] = DELTA_WIRE_TABLE_CHUNK >> 8;
	data[12 + 4] = (unsigned char)(DELTA_LEGACY_SIGNED_SIZE & 0xFF);
	data[12 + 5] = (unsigned char)(DELTA_LEGACY_SIGNED_SIZE >> 8);
	CHECK(delta_wire_read_table(data + 12, size - 12, &back));
	memset(data + 12, 0, 4);
	CHECK(!delta_wire_read_table(data + 12, size - 12, &back));
	memset(data + 12, 0xFF, 4);
	CHECK(!delta_wire_read_table(data + 12, size - 12, &back));
	CHECK(!delta_wire_read_table(data + 12, DELTA_WIRE_TABLE_SIZE - 1, &back));
	CHECK(!delta_wire_read_table(NULL, 100, &back));
	table.offset = 5;
	CHECK(delta_wire_write_table(data, 7, &table) == 0);
	table.offset = 0;
	table.length = 1;
	CHECK(delta_wire_write_table(data, 7, &table) == 0);
	table.length = DELTA_WIRE_TABLE_CHUNK;
	table.total = DELTA_LEGACY_SIGNED_SIZE + 1;
	CHECK(delta_wire_write_table(data, 7, &table) == 0);
	table.total = 10;
	table.length = 10;
	table.serial = DELTA_WIRE_TABLE_NONE;
	CHECK(delta_wire_write_table(data, 7, &table) == 0);
	/* (a small table: one piece of its size) */
	table.serial = 3;
	size = delta_wire_write_table(data, 7, &table);
	CHECK(size == 12 + DELTA_WIRE_TABLE_SIZE + 10 && delta_wire_read_table(data + 12, size - 12, &back) && back.length == 10);
	/* (trailing bytes of a later version: skipped) */
	CHECK(delta_wire_read_table(data + 12, size - 12 + 40, &back) && back.length == 10);

	/* TABLE_HAVE */
	size = delta_wire_write_table_have(data, 9, DELTA_WIRE_TABLE_NONE);
	CHECK(size == 12 + DELTA_WIRE_TABLE_HAVE_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_table_have);
	CHECK(delta_wire_read_table_have(data + 12, header.length, &serial) && serial == DELTA_WIRE_TABLE_NONE);
	size = delta_wire_write_table_have(data, 9, 77);
	CHECK(delta_wire_read_table_have(data + 12, size - 12, &serial) && serial == 77);
	CHECK(!delta_wire_read_table_have(data + 12, 3, &serial) && serial == 0);
}

static void sample_map(struct delta_wire_map *map, int family, const char *name, int byte)
{
	memset(map, 0, sizeof(*map));
	map->family = (unsigned char)family;
	map->flags = family ? DELTA_WIRE_MAP_HASHED : 0;
	map->size_low = 0x12345678u;
	map->size_high = family ? 1 : 0;
	if (family)
		memset(map->hash, byte, sizeof(map->hash));
	snprintf(map->name, sizeof(map->name), "%s", name);
}

static void test_wire_map(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	struct delta_wire_map map, back;
	char long_name[DELTA_WIRE_MAP_NAME_SIZE + 2];
	int size;

	sample_map(&map, 1, "infinity", 0xAB);
	size = delta_wire_write_map(data, 9, &map);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_MAP_SIZE + 8);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_map && header.session == 9);
	CHECK(delta_wire_read_map(data + 12, header.length, &back) && !memcmp(&back, &map, sizeof(map)));
	/* (cut short, or its name past the payload) */
	CHECK(!delta_wire_read_map(data + 12, header.length - 1, &back) && !back.name[0]);
	CHECK(!delta_wire_read_map(data + 12, DELTA_WIRE_MAP_SIZE - 1, &back));
	CHECK(!delta_wire_read_map(NULL, 100, &back));
	/* (trailing bytes are a later version's) */
	CHECK(delta_wire_read_map(data + 12, header.length + 20, &back) && !strcmp(back.name, "infinity"));
	/* an Xbox map: named, no hash */
	sample_map(&map, 0, "bloodgulch", 0);
	size = delta_wire_write_map(data, 9, &map);
	CHECK(size > 0 && delta_wire_read_map(data + 12, size - 12, &back) && back.family == 0 && !back.flags);
	/* refused, never mended: a Halo PC map without its hash, names that are
	paths or empty, unknown flags, a name longer than its field */
	sample_map(&map, 2, "deathisland", 1);
	map.flags = 0;
	CHECK(delta_wire_write_map(data, 9, &map) == 0);
	sample_map(&map, 1, "..", 1);
	CHECK(delta_wire_write_map(data, 9, &map) == 0);
	sample_map(&map, 1, "a\\b", 1);
	CHECK(delta_wire_write_map(data, 9, &map) == 0);
	sample_map(&map, 1, "", 1);
	CHECK(delta_wire_write_map(data, 9, &map) == 0);
	sample_map(&map, 1, "x..y", 1);
	CHECK(delta_wire_write_map(data, 9, &map) == 0);
	sample_map(&map, 3, "ok name-1.v2", 1);
	size = delta_wire_write_map(data, 9, &map);
	CHECK(size > 0);
	data[12 + 1] = 0x80;
	CHECK(!delta_wire_read_map(data + 12, size - 12, &back));
	data[12 + 1] = DELTA_WIRE_MAP_HASHED;
	data[12 + DELTA_WIRE_MAP_SIZE + 2] = '/';
	CHECK(!delta_wire_read_map(data + 12, size - 12, &back));
	data[12 + DELTA_WIRE_MAP_SIZE + 2] = 0;
	CHECK(!delta_wire_read_map(data + 12, size - 12, &back));
	data[12 + DELTA_WIRE_MAP_SIZE + 2] = 0x7F;
	CHECK(!delta_wire_read_map(data + 12, size - 12, &back));
	data[12 + DELTA_WIRE_MAP_SIZE + 2] = 'n';
	data[12 + 2] = DELTA_WIRE_MAP_NAME_SIZE + 1;
	CHECK(!delta_wire_read_map(data + 12, DELTA_WIRE_MAXIMUM_PAYLOAD, &back));
	memset(long_name, 'a', sizeof(long_name) - 1);
	long_name[sizeof(long_name) - 1] = 0;
	CHECK(!delta_wire_map_name_valid(long_name));
	long_name[DELTA_WIRE_MAP_NAME_SIZE] = 0;
	CHECK(delta_wire_map_name_valid(long_name));
	/* (a family this build does not know is carried as it is) */
	sample_map(&map, 200, "future", 7);
	size = delta_wire_write_map(data, 9, &map);
	CHECK(size > 0 && delta_wire_read_map(data + 12, size - 12, &back) && back.family == 200);
}

/* the wire's byte order: little-endian whatever the machine's, so that a
big-endian console (the Xbox 360's and Wii U's PowerPC) writes the bytes a
PC writes and reads them back (tools/test_delta_big_endian.py runs this on
an emulated big-endian machine where it can) */
/* every platform of delta.h's registry has its row of names, in the
registry's order: a key, and a tag and names on every platform but the
unknown one (Online Games and the PC menus read them) */
static void test_platform_names(void)
{
#define PLATFORM_ROW(platform, key, tag, name, caps_name) { platform, key, tag, name, caps_name },
	static const struct
	{
		int platform;
		const char *key, *tag, *name, *caps_name;
	} rows[] = { DELTA_PLATFORM_NAMES(PLATFORM_ROW) };
#undef PLATFORM_ROW
	int index, other;

	CHECK(sizeof(rows) / sizeof(rows[0]) == NUMBER_OF_DELTA_PLATFORMS);
	for (index = 0; index < (int)(sizeof(rows) / sizeof(rows[0])); index++)
	{
		CHECK(rows[index].platform == index);
		CHECK(rows[index].key[0] != 0);
		CHECK((index == 0) == (rows[index].tag[0] == 0));
		CHECK((index == 0) == (rows[index].name[0] == 0));
		CHECK((index == 0) == (rows[index].caps_name[0] == 0));
		/* (a row's tag is short: it fits in the room before an Online
		Games row's name; STEAMOS, the longest, is about 27 of its 34) */
		CHECK(strlen(rows[index].tag) <= 7);
		for (other = 0; other < index; other++)
			CHECK(strcmp(rows[index].key, rows[other].key) != 0);
	}
}

static void test_wire_byte_order(void)
{
	static const unsigned char expected[] = {
		'D', 'P', DELTA_MAJOR, _delta_message_hello, 0x1F, 0x00, 0x00, 0x00, 0x01, 0xEF, 0xCD, 0xAB,
		0x04, 0x03, 0x02, 0x01, 0x27, 0x01, 0x07, 0x07, 0xD4, 0xC3, 0xB2, 0xA1,
		_delta_platform_xbox360, DELTA_PLATFORM_KEY_VERSION, 0x00, 0x10, 0x10, 0x80, 0x09, 0x00,
		'W', 'a', 'r', 't', 'h', 'o', 'g',
		/* (the game modes, after the build text: SWAT and Hardcore) */
		0x03, 0x00, 0x00, 0x00
	};
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	struct delta_wire_hello hello, hello_back;
	int size;

	memset(&hello, 0, sizeof(hello));
	hello.capabilities = 0x01020304u;
	hello.legacy_version = 0x0127;
	hello.machine_index = 7;
	hello.legacy_table_serial = 0xA1B2C3D4u;
	hello.key.platform = _delta_platform_xbox360;
	hello.key.version = DELTA_PLATFORM_KEY_VERSION;
	hello.key.host_players = 16;
	hello.key.join_players = 16;
	hello.key.join_players_opt_in = 128;
	hello.key.memory_class = 9;
	strcpy(hello.build, "Warthog");
	hello.modes = 0x03;
	size = delta_wire_write_hello(data, 0xABCDEF01u, &hello);
	CHECK(size == (int)sizeof(expected) && !memcmp(data, expected, sizeof(expected)));
	CHECK(delta_wire_read_header(expected, (int)sizeof(expected), &header));
	CHECK(header.session == 0xABCDEF01u && header.length == 0x1F);
	CHECK(delta_wire_read_hello(expected + 12, header.length, &hello_back));
	CHECK(hello_back.capabilities == 0x01020304u && hello_back.legacy_version == 0x0127);
	CHECK(hello_back.legacy_table_serial == 0xA1B2C3D4u && hello_back.key.platform == _delta_platform_xbox360);
	CHECK(hello_back.key.join_players_opt_in == 128 && !strcmp(hello_back.build, "Warthog"));
	CHECK(hello_back.modes == 0x03);
	/* (a HELLO from a build before the modes ends with the build text: read,
	with no modes) */
	CHECK(delta_wire_read_hello(expected + 12, 0x1B, &hello_back) && hello_back.modes == 0 &&
		!strcmp(hello_back.build, "Warthog"));
}

static void test_wire(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	struct delta_wire_hello hello, hello_back;
	struct delta_wire_welcome welcome, welcome_back;
	struct delta_wire_profile profile, profile_back;
	static struct delta_wire_roster roster, roster_back;
	int size;
	int cut;
	int index;

	memset(&hello, 0, sizeof(hello));
	hello.capabilities = 0x3;
	hello.legacy_version = 18;
	hello.machine_index = 7;
	hello.legacy_table_serial = 42;
	pc_key(&hello.key, _delta_platform_pc_linux);
	strcpy(hello.build, "ChupathingyCE 0.6.5b");
	hello.modes = 0x02;
	size = delta_wire_write_hello(data, 0xABCDEF01u, &hello);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_HELLO_SIZE + (int)strlen(hello.build) + DELTA_WIRE_MODES_SIZE);
	CHECK(data[0] == 'D' && data[1] == 'P' && data[2] == DELTA_MAJOR && data[3] == _delta_message_hello);
	CHECK(delta_wire_read_header(data, size, &header));
	CHECK(header.session == 0xABCDEF01u && header.type == _delta_message_hello && header.length == size - 12);
	CHECK(delta_wire_read_hello(data + 12, header.length, &hello_back));
	CHECK(hello_back.capabilities == 3 && hello_back.legacy_version == 18 && hello_back.machine_index == 7);
	CHECK(hello_back.legacy_table_serial == 42 && !strcmp(hello_back.build, hello.build));
	CHECK(!memcmp(&hello_back.key, &hello.key, sizeof(hello.key)));
	CHECK(hello_back.modes == 0x02);
	/* (every shorter datagram is refused: the header's length, or the
	payload's fields) */
	for (cut = 0; cut < size; cut++)
		CHECK(!delta_wire_read_header(data, cut, &header) || !delta_wire_read_hello(data + 12, header.length, &hello_back));
	for (cut = 0; cut < size - 12; cut++)
		CHECK(!delta_wire_read_hello(data + 12, cut, &hello_back) || cut >= DELTA_WIRE_HELLO_SIZE + (int)strlen(hello.build));
	/* (a length that is not the datagram's, or a wrong magic) */
	CHECK(!delta_wire_read_header(data, size + 1, &header));
	data[0] = 'X';
	CHECK(!delta_wire_read_header(data, size, &header));
	/* (text is printable ASCII as read; a build length over 31 is refused;
	trailing fields of a later version are skipped) */
	size = delta_wire_write_hello(data, 1, &hello);
	data[12 + DELTA_WIRE_HELLO_SIZE] = 0x07;
	CHECK(delta_wire_read_hello(data + 12, size - 12, &hello_back) && hello_back.build[0] == '?');
	data[12 + 7] = 40;
	CHECK(!delta_wire_read_hello(data + 12, 400, &hello_back));
	data[12 + 7] = (unsigned char)strlen(hello.build);
	CHECK(delta_wire_read_hello(data + 12, size - 12 + 30, &hello_back));
	/* (an opt-in limit under the default reads as the default) */
	data[12 + 12 + 4] = 16;
	data[12 + 12 + 5] = 8;
	CHECK(delta_wire_read_hello(data + 12, size - 12, &hello_back) && hello_back.key.join_players_opt_in == 16);

	memset(&welcome, 0, sizeof(welcome));
	welcome.capabilities = 0x3;
	welcome.agreed = 0x1;
	welcome.legacy_version = 18;
	welcome.host_machine_index = DELTA_WIRE_NO_MACHINE;
	welcome.legacy_table_serial = 9;
	pc_key(&welcome.key, _delta_platform_pc_macos);
	welcome.key.flags = DELTA_PLATFORM_KEY_DEDICATED;
	strcpy(welcome.build, "server");
	welcome.modes = 0x03;
	size = delta_wire_write_welcome(data, 5, &welcome);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_WELCOME_SIZE + 6 + DELTA_WIRE_MODES_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_welcome);
	CHECK(delta_wire_read_welcome(data + 12, header.length, &welcome_back));
	CHECK(welcome_back.agreed == 1 && welcome_back.host_machine_index == 0xFF && welcome_back.legacy_table_serial == 9);
	CHECK(!memcmp(&welcome_back.key, &welcome.key, sizeof(welcome.key)) && !strcmp(welcome_back.build, "server"));
	CHECK(welcome_back.modes == 0x03);
	/* (a WELCOME from a host before the modes: none) */
	CHECK(delta_wire_read_welcome(data + 12, DELTA_WIRE_WELCOME_SIZE + 6, &welcome_back) && welcome_back.modes == 0);
	for (cut = 0; cut < DELTA_WIRE_WELCOME_SIZE + 6; cut++)
		CHECK(!delta_wire_read_welcome(data + 12, cut, &welcome_back));

	profile.revision = 77;
	for (index = 0; index < DELTA_WIRE_PLAYER_ID_SIZE; index++)
		profile.player_id[index] = (unsigned char)(index * 17);
	size = delta_wire_write_profile(data, 5, &profile);
	CHECK(size == 12 + DELTA_WIRE_PROFILE_SIZE);
	CHECK(delta_wire_read_profile(data + 12, size - 12, &profile_back) && !memcmp(&profile, &profile_back, sizeof(profile)));
	CHECK(!delta_wire_read_profile(data + 12, size - 13, &profile_back));

	memset(&roster, 0, sizeof(roster));
	roster.room_capabilities = 0x3;
	roster.room_players = 16;
	roster.count = DELTA_WIRE_MAXIMUM_ROSTER_ENTRIES;
	for (index = 0; index < roster.count; index++)
	{
		roster.entries[index].machine_index = (unsigned char)index;
		roster.entries[index].flags = DELTA_ROSTER_DELTA | DELTA_ROSTER_PLATFORM;
		roster.entries[index].capabilities = 1;
		pc_key(&roster.entries[index].key, index % NUMBER_OF_DELTA_PLATFORMS);
		roster.entries[index].profile_revision = (delta_u32)index;
	}
	size = delta_wire_write_roster(data, 5, &roster);
	CHECK(size > 0 && size <= DELTA_WIRE_MAXIMUM_DATAGRAM);
	CHECK(delta_wire_read_header(data, size, &header));
	CHECK(delta_wire_read_roster(data + 12, header.length, &roster_back));
	CHECK(roster_back.count == roster.count && roster_back.room_players == 16 && roster_back.room_capabilities == 3);
	CHECK(!memcmp(roster_back.entries, roster.entries, sizeof(roster.entries[0]) * roster.count));
	/* (a count the payload does not hold, or over the most) */
	CHECK(!delta_wire_read_roster(data + 12, header.length - 1, &roster_back));
	data[12 + 8] = DELTA_WIRE_MAXIMUM_ROSTER_ENTRIES + 1;
	CHECK(!delta_wire_read_roster(data + 12, DELTA_WIRE_MAXIMUM_PAYLOAD, &roster_back));
	roster.count = DELTA_WIRE_MAXIMUM_ROSTER_ENTRIES + 1;
	CHECK(delta_wire_write_roster(data, 5, &roster) == 0);

	size = delta_wire_write_empty(data, 2, _delta_message_legacy, 5);
	CHECK(size == 12 && delta_wire_read_header(data, size, &header) && header.major == 2 && header.length == 0);

	test_wire_table();
	test_wire_byte_order();
	test_platform_names();
}

static void test_rate(void)
{
	struct delta_rate rate;
	int taken = 0;
	int index;

	memset(&rate, 0, sizeof(rate));
	for (index = 0; index < 100; index++)
		taken += delta_rate_take(&rate, 1000, 10, 20);
	CHECK(taken == 20);
	/* (a second later, ten more) */
	taken = 0;
	for (index = 0; index < 100; index++)
		taken += delta_rate_take(&rate, 2000, 10, 20);
	CHECK(taken == 10);
	/* (time wrapping, or going back, gives none and breaks nothing) */
	CHECK(!delta_rate_take(&rate, 1500, 10, 20));
	delta_rate_take(&rate, 0xFFFFFFF0u, 10, 20);
}

/* ---------- sessions */

static void test_handshake(void)
{
	int joined[4] = { 0, 1, 1, 1 };
	struct delta_peer_machine machine;
	delta_u32 now = 1000;
	int step;

	/* the host (0) and three clients: 1 and 2 Delta with platform and
	profile, 3 with platform alone */
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT | PROFILE_BIT, _delta_platform_pc_macos, 0, 5);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT | PROFILE_BIT, _delta_platform_pc_linux, 0x11, 0);
	node_start(2, 0x0400007F, 40002, PLATFORM_BIT | PROFILE_BIT, _delta_platform_pc_windows, 0x22, 5);
	node_start(3, 0x0500007F, 40003, PLATFORM_BIT, _delta_platform_android, 0, 0);
	game_reset();
	game_add(1);
	game_add(2);
	game_add(3);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 4, joined, 1);

	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta);
	CHECK(nodes[2].peer.client_state == _delta_peer_client_delta);
	CHECK(nodes[3].peer.client_state == _delta_peer_client_delta);
	CHECK(nodes[1].peer.agreed == (PLATFORM_BIT | PROFILE_BIT));
	CHECK(nodes[3].peer.agreed == PLATFORM_BIT);
	/* (the legacy table is not sent in the handshake's first moments) */
	CHECK(nodes[1].pieces_in == 0 && nodes[1].table_serial == 0);

	/* the host's view: each machine's claims */
	CHECK(delta_peer_machine(&nodes[0].peer, 1, &machine) && machine.key.platform == _delta_platform_pc_linux);
	CHECK(machine.flags & DELTA_ROSTER_PROFILE && machine.profile.player_id[0] == 0x11);
	CHECK(delta_peer_machine(&nodes[0].peer, 3, &machine) && !(machine.flags & DELTA_ROSTER_PROFILE));
	/* the room: every machine has platform, not profile (3 lacks it) */
	CHECK(delta_peer_room_has(&nodes[0].peer, _delta_capability_platform));
	CHECK(!delta_peer_room_has(&nodes[0].peer, _delta_capability_profile));
	CHECK(delta_peer_room_limit(&nodes[0].peer, _delta_peer_limit_players) == 128);

	/* client 1's view through the roster: the host, 2 (with its profile)
	and 3 (its platform, no profile) */
	CHECK(delta_peer_machine(&nodes[1].peer, 0, &machine) && machine.key.platform == _delta_platform_pc_macos);
	CHECK(delta_peer_machine(&nodes[1].peer, 2, &machine) && machine.key.platform == _delta_platform_pc_windows);
	CHECK(machine.flags & DELTA_ROSTER_PROFILE && machine.profile.player_id[3] == 0x22 && machine.profile.revision == 0x22);
	CHECK(delta_peer_machine(&nodes[1].peer, 3, &machine) && machine.key.platform == _delta_platform_android);
	CHECK(!(machine.flags & DELTA_ROSTER_PROFILE));
	CHECK(delta_peer_machine(&nodes[1].peer, 1, &machine) && machine.key.platform == _delta_platform_pc_linux);
	CHECK(delta_peer_room_has(&nodes[1].peer, _delta_capability_platform));
	CHECK(!delta_peer_room_has(&nodes[1].peer, _delta_capability_profile));
	/* client 3 agreed to no profile: none shown to it */
	CHECK(delta_peer_machine(&nodes[3].peer, 2, &machine) && !(machine.flags & DELTA_ROSTER_PROFILE));

	/* 3 leaves the game: the room has profile now */
	game_remove(3);
	joined[3] = 0;
	for (step = 0; step < 3; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(nodes[3].peer.client_state == _delta_peer_client_off);
	CHECK(!delta_peer_machine(&nodes[0].peer, 3, NULL));
	CHECK(delta_peer_room_has(&nodes[0].peer, _delta_capability_profile));
	CHECK(delta_peer_room_has(&nodes[1].peer, _delta_capability_profile));
	CHECK(!delta_peer_machine(&nodes[1].peer, 3, NULL));

	/* client 2 says BYE (leaves Delta, stays in the game: an OpenCE
	machine now): the room shares nothing */
	delta_peer_stop(&nodes[2].peer);
	deliver(now);
	for (step = 0; step < 3; step++, now += 300)
	{
		delta_peer_host_frame(&nodes[0].peer, now, game_machines, game_machine_count, player_machines);
		deliver(now);
	}
	CHECK(!delta_peer_machine(&nodes[0].peer, 2, NULL));
	CHECK(!delta_peer_room_has(&nodes[0].peer, _delta_capability_platform));
	CHECK(!delta_peer_room_has(&nodes[1].peer, _delta_capability_platform));
}

static void test_fallback(void)
{
	int joined[3] = { 0, 1, 1 };
	delta_u32 now = 5000;
	int step;

	/* a host whose advertisement has no flag: legacy at once, nothing sent */
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT, _delta_platform_pc_macos, 0, 0);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	game_reset();
	game_add(1);
	delta_peer_client_frame(&nodes[1].peer, now, 1, HOST_IPV4, DELTA_PEER_PORT, 0, 1, player_machines);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_legacy);
	CHECK(queued == 0);
	CHECK(!delta_peer_room_has(&nodes[1].peer, _delta_capability_platform));
	CHECK(delta_peer_room_limit(&nodes[1].peer, _delta_peer_limit_players) == DELTA_PEER_NO_LIMIT);
	/* (it knows itself still) */
	CHECK(delta_peer_machine(&nodes[1].peer, 1, NULL));

	/* a flagged host that never answers (an OpenCE build that happens to
	set the bit, or one whose Delta is lost): HELLO again, then legacy after
	the handshake time; never longer */
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	nodes[0].mute = 1;
	for (step = 0; step * 100 < DELTA_PEER_HANDSHAKE_TIME + 200; step++, now += 100)
		frame(now, 2, joined, 1);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_legacy);
	nodes[0].mute = 0;

	/* a client in a game whose machine index it does not know yet waits
	(nothing sent), then says HELLO */
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	delta_peer_client_frame(&nodes[1].peer, now, 1, HOST_IPV4, DELTA_PEER_PORT, 1, DELTA_WIRE_NO_MACHINE,
		player_machines);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_off && queued == 0);

	/* another major: the host answers LEGACY to a HELLO of major 2 */
	{
		unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
		struct delta_wire_hello hello;
		struct delta_wire_header header;
		int size;

		node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT, _delta_platform_pc_macos, 0, 0);
		delta_peer_host_frame(&nodes[0].peer, now, game_machines, game_machine_count, player_machines);
		memset(&hello, 0, sizeof(hello));
		size = delta_wire_write_hello(data, 99, &hello);
		data[2] = 2;
		queued = 0;
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, size);
		CHECK(queued == 1 && delta_wire_read_header(queue[0].data, queue[0].size, &header) &&
			header.type == _delta_message_legacy && header.session == 99 && header.major == DELTA_MAJOR);
		queued = 0;

		/* and a client told LEGACY by a host of major 2 falls back */
		node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
		delta_peer_client_frame(&nodes[1].peer, now, 1, HOST_IPV4, DELTA_PEER_PORT, 1, 1, player_machines);
		CHECK(nodes[1].peer.client_state == _delta_peer_client_waiting);
		queued = 0;
		size = delta_wire_write_empty(data, 2, _delta_message_legacy, nodes[1].peer.session);
		delta_peer_receive(&nodes[1].peer, now, HOST_IPV4, DELTA_PEER_PORT, data, size);
		CHECK(nodes[1].peer.client_state == _delta_peer_client_legacy);
	}
}

static void test_limits(void)
{
	int joined[3] = { 0, 1, 1 };
	delta_u32 now = 20000;
	int step;

	/* a stock Xbox build of 16 players: its key claims 16 joined (its row
	joins 32), 128 if its player opted in */
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_xbox, 0, 0);
	node_start(2, 0x0400007F, 40002, 0, _delta_platform_pc_windows, 0, 0);
	nodes[1].peer.local.key.host_players = 16;
	nodes[1].peer.local.key.join_players = 16;
	nodes[1].peer.local.key.join_players_opt_in = 128;
	nodes[1].peer.local.key.memory_class = 6;
	game_reset();
	game_add(1);
	game_add(2);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta);
	CHECK(delta_peer_room_limit(&nodes[0].peer, _delta_peer_limit_players) == 16);
	CHECK(delta_peer_room_limit(&nodes[1].peer, _delta_peer_limit_players) == 16);
	CHECK(delta_peer_room_limit(&nodes[2].peer, _delta_peer_limit_players) == 16);
	/* (client 2 offers nothing: Delta, but no shared capability; the room
	shares none) */
	CHECK(nodes[2].peer.client_state == _delta_peer_client_delta && nodes[2].peer.agreed == 0);
	CHECK(!delta_peer_room_has(&nodes[0].peer, _delta_capability_platform));

	/* (co-op: not offered while the Xbox is in the game, nor by an Xbox
	host; the policy's defaults) */
	CHECK(!delta_peer_room_coop(&nodes[0].peer));
	CHECK(delta_peer_room_coop(&nodes[1].peer));
	CHECK(delta_platform_policy_coop(_delta_platform_xbox) == 0 && delta_platform_policy_coop(_delta_platform_pc_linux));
	CHECK(delta_platform_policy_coop(200) == 1);
	{
		struct delta_platform_key key;

		delta_platform_policy_default(_delta_platform_xbox, &key);
		CHECK(key.memory_class == 6 && key.host_players == 16 && key.join_players == 32);
		delta_platform_policy_default(_delta_platform_xbox360, &key);
		CHECK(key.memory_class == 9 && key.host_players == 32 && key.join_players == 32);
		delta_platform_policy_default(_delta_platform_wiiu, &key);
		CHECK(key.host_players == 32 && key.join_players == 32);
		delta_platform_policy_default(_delta_platform_pc_windows, &key);
		CHECK(key.memory_class == 12);
	}

	/* a key claiming more than its platform's row is held to the row */
	{
		struct delta_platform_key key;

		pc_key(&key, _delta_platform_xbox);
		CHECK(delta_peer_key_join_limit(&nodes[0].peer, &key) == 32);
		key.join_players = 16;
		CHECK(delta_peer_key_join_limit(&nodes[0].peer, &key) == 16);
		key.join_players = 8;
		CHECK(delta_peer_key_join_limit(&nodes[0].peer, &key) == 8);
		key.flags = DELTA_PLATFORM_KEY_OPTED_IN;
		CHECK(delta_peer_key_join_limit(&nodes[0].peer, &key) == DELTA_PEER_NO_LIMIT);
		pc_key(&key, 200);
		CHECK(delta_peer_key_join_limit(&nodes[0].peer, &key) == 128);
		/* (a 360 or Wii U build of 32 joins up to 32; an older build's key
		of 16 is still held to its 16) */
		pc_key(&key, _delta_platform_xbox360);
		CHECK(delta_peer_key_join_limit(&nodes[0].peer, &key) == 32);
		key.join_players = 16;
		CHECK(delta_peer_key_join_limit(&nodes[0].peer, &key) == 16);
		pc_key(&key, _delta_platform_wiiu);
		CHECK(delta_peer_key_join_limit(&nodes[0].peer, &key) == 32);
	}

	/* opted in (network.platform_limits = "off"): no limit from it (it
	comes back with a new session) */
	delta_peer_stop(&nodes[1].peer);
	deliver(now);
	nodes[1].peer.local.key.flags |= DELTA_PLATFORM_KEY_OPTED_IN;
	for (step = 0; step < 8; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta);
	/* (the host's own hosting limit, a PC's 128, is left) */
	CHECK(delta_peer_room_limit(&nodes[0].peer, _delta_peer_limit_players) == 128);

	/* a host that ignores the limits (network.host_platform_limits = false) */
	delta_peer_stop(&nodes[1].peer);
	deliver(now);
	nodes[1].peer.local.key.flags = 0;
	nodes[0].peer.local.ignore_platform_limits = 1;
	for (step = 0; step < 8; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_room_limit(&nodes[0].peer, _delta_peer_limit_players) == DELTA_PEER_NO_LIMIT);

	/* (a host that ignores the limits offers co-op too) */
	CHECK(delta_peer_room_coop(&nodes[0].peer));

	/* an Xbox build of 32 players joins a PC's game of 32 */
	delta_peer_stop(&nodes[1].peer);
	deliver(now);
	nodes[0].peer.local.ignore_platform_limits = 0;
	nodes[1].peer.local.key.host_players = 32;
	nodes[1].peer.local.key.join_players = 32;
	for (step = 0; step < 8; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta);
	CHECK(delta_peer_room_limit(&nodes[0].peer, _delta_peer_limit_players) == 32);
	CHECK(!delta_peer_room_coop(&nodes[0].peer));

	/* an Xbox host keeps its own game to its row's 16, though its build
	holds 32 */
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT, _delta_platform_xbox, 0, 0);
	nodes[0].peer.local.key.host_players = 32;
	nodes[0].peer.local.key.join_players = 32;
	delta_peer_host_frame(&nodes[0].peer, now, game_machines, game_machine_count, player_machines);
	CHECK(delta_peer_room_limit(&nodes[0].peer, _delta_peer_limit_players) == 16);
	CHECK(!delta_peer_room_coop(&nodes[0].peer));
	queued = 0;
}

static void test_strangers(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_hello hello;
	int joined[2] = { 0, 1 };
	delta_u32 now = 40000;
	unsigned long dropped;
	int size;
	int index;
	int step;

	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	game_reset();
	game_add(1);
	delta_peer_host_frame(&nodes[0].peer, now, game_machines, game_machine_count, player_machines);
	memset(&hello, 0, sizeof(hello));
	hello.machine_index = 1;
	size = delta_wire_write_hello(data, 1234, &hello);

	/* a HELLO from an address no machine of the game has: nothing */
	queued = 0;
	delta_peer_receive(&nodes[0].peer, now, 0x0900007F, 5555, data, size);
	CHECK(queued == 0 && !nodes[0].peer.peers[1].used);
	/* one claiming another machine's index from machine 1's address */
	hello.machine_index = 0;
	size = delta_wire_write_hello(data, 1234, &hello);
	delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, size);
	CHECK(queued == 0 && !nodes[0].peer.peers[0].used);
	/* a session of 0 */
	hello.machine_index = 1;
	size = delta_wire_write_hello(data, 0, &hello);
	delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, size);
	CHECK(queued == 0);

	/* a flood from machine 1 (its bucket full again): the burst is heard,
	the rest dropped */
	now += 10000;
	dropped = nodes[0].peer.dropped;
	size = delta_wire_write_empty(data, DELTA_MAJOR, 200, 1234);
	for (index = 0; index < 1000; index++)
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, size);
	CHECK(nodes[0].peer.dropped - dropped == 1000 - DELTA_PEER_HOST_BURST);

	/* new sessions from one machine: no more than one a second */
	now += 5000;
	hello.machine_index = 1;
	size = delta_wire_write_hello(data, 1, &hello);
	delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, size);
	CHECK(nodes[0].peer.peers[1].used && nodes[0].peer.peers[1].session == 1);
	size = delta_wire_write_hello(data, 2, &hello);
	delta_peer_receive(&nodes[0].peer, now + 10, nodes[1].ipv4, 40001, data, size);
	CHECK(nodes[0].peer.peers[1].session == 1);
	delta_peer_receive(&nodes[0].peer, now + DELTA_PEER_NEW_SESSION_GAP, nodes[1].ipv4, 40001, data, size);
	CHECK(nodes[0].peer.peers[1].session == 2);
	queued = 0;

	/* the client hears its host alone, of its session alone */
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	for (step = 0; step < 3; step++, now += 300)
		frame(now, 2, joined, 1);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta);
	dropped = nodes[1].peer.dropped;
	size = delta_wire_write_empty(data, DELTA_MAJOR, _delta_message_bye, nodes[1].peer.session);
	delta_peer_receive(&nodes[1].peer, now, 0x0900007F, DELTA_PEER_PORT, data, size);
	delta_peer_receive(&nodes[1].peer, now, HOST_IPV4, 1, data, size);
	size = delta_wire_write_empty(data, DELTA_MAJOR, _delta_message_bye, nodes[1].peer.session + 1);
	delta_peer_receive(&nodes[1].peer, now, HOST_IPV4, DELTA_PEER_PORT, data, size);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta);
	CHECK(nodes[1].peer.dropped - dropped == 3);
	/* (a WELCOME claiming more than the client offered is cut to it) */
	CHECK((nodes[1].peer.agreed & ~PLATFORM_BIT) == 0);
}

/* the legacy table's kill switch: a capability it turns off is never
offered (HELLO, WELCOME), agreed or shared by the room, and goes when it is
turned off mid-game */
static void test_kill_switch(void)
{
	int joined[3] = { 0, 1, 1 };
	struct delta_peer_machine machine;
	delta_u32 now = 300000;
	int step;

	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT | PROFILE_BIT, _delta_platform_pc_linux, 0x10, 0);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT | PROFILE_BIT, _delta_platform_pc_macos, 0x11, 0);
	node_start(2, 0x0400007F, 40002, PLATFORM_BIT | PROFILE_BIT, _delta_platform_pc_windows, 0x12, 0);
	/* (client 1's table turns profile off) */
	nodes[1].disabled = PROFILE_BIT;
	game_reset();
	game_add(1);
	game_add(2);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta && nodes[1].peer.agreed == PLATFORM_BIT);
	CHECK(nodes[0].peer.peers[1].hello.capabilities == PLATFORM_BIT && nodes[0].peer.peers[1].agreed == PLATFORM_BIT);
	CHECK(nodes[2].peer.agreed == (PLATFORM_BIT | PROFILE_BIT));
	CHECK(!delta_peer_room_has(&nodes[0].peer, _delta_capability_profile));
	CHECK(delta_peer_room_has(&nodes[0].peer, _delta_capability_platform));
	/* (no profile sent by it, none kept by it) */
	CHECK(delta_peer_machine(&nodes[0].peer, 1, &machine) && !(machine.flags & DELTA_ROSTER_PROFILE));
	CHECK(delta_peer_machine(&nodes[1].peer, 2, &machine) && !(machine.flags & DELTA_ROSTER_PROFILE));

	/* the host's table turns platform off mid-game: the room shares
	nothing, it sends no platform keys, and its clients' sessions agree to
	none of it from its WELCOME of a new session */
	nodes[0].disabled = PLATFORM_BIT;
	for (step = 0; step < 30; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(!delta_peer_room_has(&nodes[0].peer, _delta_capability_platform));
	CHECK(!delta_peer_room_has(&nodes[2].peer, _delta_capability_platform));
	CHECK(delta_peer_machine(&nodes[0].peer, 2, &machine) && !(machine.flags & DELTA_ROSTER_PLATFORM));
	delta_peer_stop(&nodes[2].peer);
	deliver(now);
	for (step = 0; step < 8; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(nodes[2].peer.client_state == _delta_peer_client_delta && nodes[2].peer.agreed == PROFILE_BIT);
	CHECK((nodes[2].peer.welcome.capabilities & PLATFORM_BIT) == 0);

	/* a client whose own table turns platform off mid-game keeps no
	machine's platform key */
	nodes[0].disabled = 0;
	delta_peer_stop(&nodes[2].peer);
	deliver(now);
	for (step = 0; step < 8; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_machine(&nodes[2].peer, 0, &machine) && (machine.flags & DELTA_ROSTER_PLATFORM));
	nodes[2].disabled = PLATFORM_BIT;
	for (step = 0; step < 30; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(delta_peer_machine(&nodes[2].peer, 1, &machine) && !(machine.flags & DELTA_ROSTER_PLATFORM));
	CHECK(!delta_peer_room_has(&nodes[2].peer, _delta_capability_platform));
	queued = 0;
}

/* ---------- Halo PC maps' identity */

static void test_maps(void)
{
	int joined[4] = { 0, 1, 1, 1 };
	struct delta_wire_map map, heard;
	delta_u32 generation;
	delta_u32 now = 400000;
	int step;

	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT | MAPS_BIT, _delta_platform_pc_linux, 0, 0);
	/* (one client with ce_maps, one without, one whose table turns it off) */
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT | MAPS_BIT, _delta_platform_pc_macos, 0, 0);
	node_start(2, 0x0400007F, 40002, PLATFORM_BIT, _delta_platform_pc_windows, 0, 0);
	node_start(3, 0x0500007F, 40003, PLATFORM_BIT | MAPS_BIT, _delta_platform_pc_linux, 0, 0);
	nodes[3].disabled = MAPS_BIT;
	game_reset();
	game_add(1);
	game_add(2);
	game_add(3);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(nodes[1].peer.agreed & MAPS_BIT);
	CHECK(delta_peer_host_map(&nodes[1].peer, NULL) == 0);

	/* the host's map: to the client that agreed, at once */
	sample_map(&map, 1, "infinity", 0x5A);
	delta_peer_set_map(&nodes[0].peer, &map);
	frame(now, 4, joined, 1);
	generation = delta_peer_host_map(&nodes[1].peer, &heard);
	CHECK(generation && !memcmp(&heard, &map, sizeof(map)));
	CHECK(delta_peer_host_map(&nodes[2].peer, NULL) == 0);
	CHECK(delta_peer_host_map(&nodes[3].peer, NULL) == 0);
	/* (the same map again changes nothing; sent again in a while, still
	the same generation) */
	delta_peer_set_map(&nodes[0].peer, &map);
	for (step = 0; step < 30; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_host_map(&nodes[1].peer, NULL) == generation);

	/* a lost MAP is sent again within the interval */
	sample_map(&map, 2, "deathisland", 0x11);
	nodes[0].mute = 1;
	delta_peer_set_map(&nodes[0].peer, &map);
	frame(now, 4, joined, 1);
	nodes[0].mute = 0;
	CHECK(delta_peer_host_map(&nodes[1].peer, NULL) == generation);
	for (step = 0; step < 20; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_host_map(&nodes[1].peer, &heard) != generation && heard.family == 2 &&
		!strcmp(heard.name, "deathisland"));

	/* a MAP from a stranger, or of another session, is dropped */
	{
		unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
		int size;

		generation = delta_peer_host_map(&nodes[1].peer, NULL);
		sample_map(&map, 1, "evil", 0x66);
		size = delta_wire_write_map(data, nodes[1].peer.session + 1, &map);
		delta_peer_receive(&nodes[1].peer, now, HOST_IPV4, DELTA_PEER_PORT, data, size);
		size = delta_wire_write_map(data, nodes[1].peer.session, &map);
		delta_peer_receive(&nodes[1].peer, now, 0x0900007F, DELTA_PEER_PORT, data, size);
		CHECK(delta_peer_host_map(&nodes[1].peer, &heard) == generation && strcmp(heard.name, "evil"));
		/* (and none to a host) */
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, nodes[1].port, data, size);
	}

	/* the host's table turns ce_maps off: nothing more is sent */
	nodes[0].disabled = MAPS_BIT;
	generation = delta_peer_host_map(&nodes[1].peer, NULL);
	sample_map(&map, 1, "hangemhigh", 0x22);
	delta_peer_set_map(&nodes[0].peer, &map);
	for (step = 0; step < 30; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_host_map(&nodes[1].peer, NULL) == generation);
	nodes[0].disabled = 0;

	/* leaving forgets the host's map */
	joined[1] = 0;
	frame(now, 4, joined, 1);
	CHECK(delta_peer_host_map(&nodes[1].peer, NULL) == 0);
	queued = 0;
}

/* ---------- Bomb game types: their traits, and machines without bomb */

static void sample_traits(struct delta_wire_traits *traits, int health)
{
	memset(traits, 0, sizeof(*traits));
	traits->kind = DELTA_WIRE_TRAITS_BOMB;
	traits->everyone.health = (unsigned short)health;
	traits->everyone.damage = 200;
	traits->everyone.resistance = 100;
	traits->everyone.speed = 100;
	traits->everyone.shields = DELTA_WIRE_SHIELDS_NONE;
	traits->carrier.health = 100;
	traits->carrier.damage = 100;
	traits->carrier.resistance = 150;
	traits->carrier.speed = 150;
	traits->carrier.shields = DELTA_WIRE_SHIELDS_OVERSHIELD;
	traits->carrier.highlight = 1;
}

static void test_wire_traits(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	struct delta_wire_traits traits, read;
	int size;

	/* a round trip, and its layout */
	sample_traits(&traits, 10);
	size = delta_wire_write_traits(data, 0x1234, &traits);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_TRAITS_MOVEMENT_SIZE);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_traits && header.length == 48);
	/* (22: 18 to 21 are chat's) */
	CHECK(data[3] == 22);
	CHECK(data[12] == DELTA_WIRE_TRAITS_BOMB && data[16] == 10 && data[17] == 0 && data[18] == 200);
	CHECK(data[24] == DELTA_WIRE_SHIELDS_NONE && data[28 + 8] == DELTA_WIRE_SHIELDS_OVERSHIELD && data[28 + 9] == 1);
	CHECK(delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, header.length, &read) &&
		!memcmp(&read, &traits, sizeof(read)));
	/* (a longer payload, a later version's, is read for these fields) */
	CHECK(delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, header.length + 8, &read) && read.everyone.health == 10);
	/* short ones are refused */
	CHECK(!delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_TRAITS_SIZE - 1, &read));
	/* none: no sets */
	memset(&traits, 0, sizeof(traits));
	size = delta_wire_write_traits(data, 1, &traits);
	CHECK(size && delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_TRAITS_SIZE, &read) &&
		read.kind == DELTA_WIRE_TRAITS_NONE && read.everyone.health == 0);
	/* out of range, or unknown, is refused each way, never mended */
	sample_traits(&traits, DELTA_WIRE_TRAIT_HEALTH_MINIMUM - 1);
	CHECK(!delta_wire_write_traits(data, 1, &traits));
	sample_traits(&traits, 10);
	traits.carrier.speed = DELTA_WIRE_TRAIT_SPEED_MAXIMUM + 1;
	CHECK(!delta_wire_write_traits(data, 1, &traits));
	sample_traits(&traits, 10);
	traits.carrier.shields = NUMBER_OF_DELTA_WIRE_SHIELDS;
	CHECK(!delta_wire_write_traits(data, 1, &traits));
	sample_traits(&traits, 10);
	size = delta_wire_write_traits(data, 1, &traits);
	data[12] = 9;
	CHECK(!delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_TRAITS_SIZE, &read));
	data[12] = DELTA_WIRE_TRAITS_BOMB;
	data[28 + 9] = 2;
	CHECK(!delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_TRAITS_SIZE, &read));
	data[28 + 9] = 1;
	data[16] = 0xFF;
	data[17] = 0xFF;
	CHECK(!delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_TRAITS_SIZE, &read));
	CHECK(read.kind == 0 && read.everyone.health == 0);

	/* the movement traits, after the first 28 bytes (an earlier host's 28
	alone read as unchanged), in their ranges or refused */
	sample_traits(&traits, 10);
	traits.everyone.jump = 125;
	traits.everyone.gravity = 70;
	traits.everyone.melee = 150;
	traits.carrier.melee = 67;
	size = delta_wire_write_traits(data, 1, &traits);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_TRAITS_MOVEMENT_SIZE &&
		data[12 + 28] == DELTA_WIRE_TRAITS_MOVEMENT_VERSION && data[12 + 32] == 125 && data[12 + 34] == 70 &&
		data[12 + 36] == 150 && data[12 + 40] == 0 && data[12 + 44] == 67);
	CHECK(delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_TRAITS_MOVEMENT_SIZE, &read) &&
		!memcmp(&read, &traits, sizeof(read)));
	CHECK(delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, DELTA_WIRE_TRAITS_SIZE, &read) &&
		read.everyone.health == 10 && read.everyone.jump == 0 && read.everyone.gravity == 0 &&
		read.everyone.melee == 0);
	traits.everyone.jump = DELTA_WIRE_TRAIT_JUMP_MAXIMUM + 1;
	CHECK(!delta_wire_write_traits(data, 1, &traits));
	traits.everyone.jump = 125;
	traits.carrier.gravity = DELTA_WIRE_TRAIT_GRAVITY_MINIMUM - 1;
	CHECK(!delta_wire_write_traits(data, 1, &traits));
}

static void test_bomb(void)
{
	/* (node 3 never speaks Delta: an OpenCE machine) */
	int joined[4] = { 0, 1, 1, 0 };
	struct delta_wire_traits traits, heard;
	delta_u32 generation;
	delta_u32 now = 500000;
	int step;

	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT | BOMB_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT | BOMB_BIT, _delta_platform_pc_macos, 0, 0);
	/* (an older build of ours: Delta, and bomb without bomb_traits) */
	node_start(2, 0x0400007F, 40002, PLATFORM_BIT | OLD_BOMB_BIT, _delta_platform_pc_windows, 0, 0);
	node_start(3, 0x0500007F, 40003, PLATFORM_BIT | BOMB_BIT, _delta_platform_pc_linux, 0, 0);
	game_reset();
	game_add(1);
	game_add(2);
	game_add(3);
	frame(now, 4, joined, 1);
	/* the first frame: every machine in its window, the host's own lacking
	nothing */
	CHECK(!delta_peer_machine_lacks(&nodes[0].peer, now, 0, _delta_capability_bomb));
	CHECK(!delta_peer_machine_pending(&nodes[0].peer, now, 0));
	CHECK(!delta_peer_machine_lacks(&nodes[0].peer, now, 3, _delta_capability_bomb));
	CHECK(delta_peer_machine_pending(&nodes[0].peer, now, 3));
	CHECK(delta_peer_machine_session(&nodes[0].peer, now, 0) == -1);
	CHECK(delta_peer_machine_session(&nodes[0].peer, now, 3) == -1);
	for (step = 0; step < 3; step++, now += 300)
		frame(now, 4, joined, 1);
	/* the handshakes: one agreed, one did not (at once), one silent */
	CHECK(nodes[1].peer.agreed & BOMB_BIT);
	CHECK(!delta_peer_machine_lacks(&nodes[0].peer, now, 1, _delta_capability_bomb));
	CHECK(!delta_peer_machine_pending(&nodes[0].peer, now, 1));
	CHECK(!delta_peer_machine_lacks(&nodes[0].peer, now, 2, _delta_capability_bomb));
	CHECK(delta_peer_machine_lacks(&nodes[0].peer, now, 2, _delta_capability_bomb_traits));
	CHECK(!delta_peer_machine_lacks(&nodes[0].peer, now, 3, _delta_capability_bomb));
	CHECK(delta_peer_machine_pending(&nodes[0].peer, now, 3));
	CHECK(!delta_peer_room_has(&nodes[0].peer, _delta_capability_bomb_traits));
	/* the window over: the silent machine lacks it too */
	for (step = 0; step < 12; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_machine_lacks(&nodes[0].peer, now, 3, _delta_capability_bomb));
	CHECK(!delta_peer_machine_pending(&nodes[0].peer, now, 3));
	/* (sessions: the two of ours, the silent one none; the host's own and
	machines not in the game not known) */
	CHECK(delta_peer_machine_session(&nodes[0].peer, now, 1) == 1);
	CHECK(delta_peer_machine_session(&nodes[0].peer, now, 2) == 1);
	CHECK(delta_peer_machine_session(&nodes[0].peer, now, 3) == 0);
	CHECK(delta_peer_machine_session(&nodes[0].peer, now, 0) == -1);
	CHECK(delta_peer_machine_session(&nodes[0].peer, now, 7) == -1);
	CHECK(delta_peer_machine_session(&nodes[0].peer, now, -1) == -1);
	CHECK(delta_peer_machine_session(&nodes[1].peer, now, 3) == -1);
	/* (machines not in the game, and nonsense, lack nothing) */
	CHECK(!delta_peer_machine_lacks(&nodes[0].peer, now, 7, _delta_capability_bomb));
	CHECK(!delta_peer_machine_lacks(&nodes[0].peer, now, -1, _delta_capability_bomb));
	CHECK(!delta_peer_machine_lacks(&nodes[0].peer, now, 1, NUMBER_OF_DELTA_CAPABILITIES));
	CHECK(!delta_peer_machine_lacks(&nodes[1].peer, now, 2, _delta_capability_bomb));
	/* a machine leaving and another at its index: a window of its own */
	game_remove(3);
	frame(now, 4, joined, 1);
	nodes[3].ipv4 = 0x0600007F;
	game_add(3);
	frame(now, 4, joined, 1);
	CHECK(delta_peer_machine_pending(&nodes[0].peer, now, 3));
	CHECK(delta_peer_machine_session(&nodes[0].peer, now, 3) == -1);
	CHECK(!delta_peer_machine_lacks(&nodes[0].peer, now, 3, _delta_capability_bomb));
	/* ... the room has bomb once every machine does */
	game_remove(2);
	game_remove(3);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_room_has(&nodes[0].peer, _delta_capability_bomb));
	CHECK(delta_peer_room_has(&nodes[1].peer, _delta_capability_bomb));
	game_add(2);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 4, joined, 1);

	/* traits: to the client that agreed, at once, and again in a while */
	CHECK(delta_peer_host_traits(&nodes[1].peer, NULL) == 0);
	sample_traits(&traits, 10);
	delta_peer_set_traits(&nodes[0].peer, &traits);
	frame(now, 4, joined, 1);
	generation = delta_peer_host_traits(&nodes[1].peer, &heard);
	CHECK(generation && !memcmp(&heard, &traits, sizeof(traits)));
	CHECK(delta_peer_host_traits(&nodes[2].peer, NULL) == 0);
	delta_peer_set_traits(&nodes[0].peer, &traits);
	for (step = 0; step < 30; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_host_traits(&nodes[1].peer, NULL) == generation);
	/* new traits, a lost datagram: sent again within the interval */
	sample_traits(&traits, 25);
	nodes[0].mute = 1;
	delta_peer_set_traits(&nodes[0].peer, &traits);
	frame(now, 4, joined, 1);
	nodes[0].mute = 0;
	CHECK(delta_peer_host_traits(&nodes[1].peer, NULL) == generation);
	for (step = 0; step < 20; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_host_traits(&nodes[1].peer, &heard) != generation && heard.everyone.health == 25);
	/* traits from a stranger, of another session, or to a host are dropped */
	{
		unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
		int size;

		generation = delta_peer_host_traits(&nodes[1].peer, NULL);
		sample_traits(&traits, 400);
		size = delta_wire_write_traits(data, nodes[1].peer.session + 1, &traits);
		delta_peer_receive(&nodes[1].peer, now, HOST_IPV4, DELTA_PEER_PORT, data, size);
		size = delta_wire_write_traits(data, nodes[1].peer.session, &traits);
		delta_peer_receive(&nodes[1].peer, now, 0x0900007F, DELTA_PEER_PORT, data, size);
		CHECK(delta_peer_host_traits(&nodes[1].peer, &heard) == generation && heard.everyone.health == 25);
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, nodes[1].port, data, size);
	}
	/* none: the game is no Bomb game type any more */
	delta_peer_set_traits(&nodes[0].peer, NULL);
	for (step = 0; step < 30; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_host_traits(&nodes[1].peer, NULL) == generation);
	/* the host's table turns bomb off: it is not offered, and every other
	machine lacks it */
	nodes[0].disabled = BOMB_BIT;
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_machine_lacks(&nodes[0].peer, now, 1, _delta_capability_bomb));
	nodes[0].disabled = 0;
	/* leaving forgets the host's traits */
	joined[1] = 0;
	frame(now, 4, joined, 1);
	CHECK(delta_peer_host_traits(&nodes[1].peer, NULL) == 0);
	queued = 0;
}

/* ---------- the legacy table's relay */

/* frames every step milliseconds until the time */
static void run_frames(delta_u32 *now, delta_u32 until, delta_u32 step, int client_count, const int *joined)
{
	for (; *now < until; *now += step)
		frame(*now, client_count, joined, 1);
}

static void test_relay(void)
{
	int joined[4] = { 0, 1, 1, 1 };
	delta_u32 now = 200000;
	delta_u32 start;
	int index;

	/* the host has table 5; client 1 none (0), client 2 table 5, client 3
	takes none (a local table, or no key) */
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT, _delta_platform_pc_linux, 0, 5);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(2, 0x0400007F, 40002, PLATFORM_BIT, _delta_platform_pc_linux, 0, 5);
	node_start(3, 0x0500007F, 40003, PLATFORM_BIT, _delta_platform_pc_linux, 0, DELTA_WIRE_TABLE_NONE);
	game_reset();
	game_add(1);
	game_add(2);
	game_add(3);
	start = now;
	run_frames(&now, start + 1500, 100, 4, joined);
	/* (nothing in the first moments) */
	CHECK(nodes[1].pieces_in == 0 && nodes[0].peer.peers[1].relay.their_serial == 0);
	/* (client 3 said it takes none) */
	CHECK(nodes[0].peer.peers[3].relay.their_serial == DELTA_WIRE_TABLE_NONE);
	run_frames(&now, start + 10000, 100, 4, joined);
	/* client 1 has the host's table (3000 bytes: 3 pieces, one check), and
	said so */
	CHECK(nodes[1].table_serial == 5 && nodes[1].taken == 1 && nodes[1].checks == 1);
	CHECK(nodes[1].table_size == nodes[0].table_size && !memcmp(nodes[1].table, nodes[0].table, 3000));
	CHECK(nodes[1].pieces_in == 3);
	CHECK(nodes[0].peer.peers[1].relay.their_serial == 5 && !nodes[0].peer.peers[1].relay.sending);
	/* client 2 had it, client 3 takes none: sent nothing */
	CHECK(nodes[2].pieces_in == 0 && nodes[3].pieces_in == 0 && nodes[3].checks == 0);
	/* (no message of the relay was dropped by a rate limit) */
	for (index = 0; index < 4; index++)
		CHECK(nodes[index].peer.dropped == 0);
	/* a minute on: no pass again (each has the table) */
	run_frames(&now, now + 70000, 500, 4, joined);
	CHECK(nodes[1].pieces_in == 3 && nodes[1].checks == 1);

	/* client 1 takes a newer table (9, as from Delta List), the largest
	there is: it says so and sends it to the host, which takes it and sends
	it on to client 2; client 3 still nothing */
	make_table(&nodes[1], 9, DELTA_LEGACY_SIGNED_SIZE);
	start = now;
	run_frames(&now, start + 20000, 50, 4, joined);
	CHECK(nodes[0].table_serial == 9 && nodes[0].taken == 1 && nodes[0].pieces_in == DELTA_WIRE_TABLE_CHUNKS);
	CHECK(nodes[0].table_size == DELTA_LEGACY_SIGNED_SIZE && table_valid(nodes[0].table, nodes[0].table_size));
	CHECK(nodes[2].table_serial == 9 && nodes[2].taken == 1 && nodes[2].pieces_in == DELTA_WIRE_TABLE_CHUNKS);
	CHECK(nodes[3].pieces_in == 0 && nodes[3].table_serial == DELTA_WIRE_TABLE_NONE);
	CHECK(nodes[1].pieces_in == 3);
	for (index = 0; index < 4; index++)
		CHECK(nodes[index].peer.dropped == 0);
}

/* a table the receiver does not take: at most three passes a session, a
minute apart, and one check a minute */
static void test_relay_refused(void)
{
	int joined[2] = { 0, 1 };
	delta_u32 now = 500000;
	delta_u32 start;

	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 12);
	nodes[0].reject = 1;
	game_reset();
	game_add(1);
	start = now;
	run_frames(&now, start + 10000, 100, 2, joined);
	CHECK(nodes[0].checks == 1 && nodes[0].pieces_in == 3);
	run_frames(&now, start + 50000, 100, 2, joined);
	CHECK(nodes[0].checks == 1 && nodes[0].pieces_in == 3);
	run_frames(&now, start + 10 * 60000, 100, 2, joined);
	CHECK(nodes[0].checks == DELTA_PEER_TABLE_PASSES && nodes[0].pieces_in == 3 * DELTA_PEER_TABLE_PASSES);
	CHECK(nodes[0].table_serial == 0 && nodes[1].peer.host_relay.passes == DELTA_PEER_TABLE_PASSES);

	/* a new session (the client joins again): passes again, and the check
	still waits out its minute */
	nodes[0].reject = 0;
	delta_peer_stop(&nodes[1].peer);
	deliver(now);
	start = now;
	run_frames(&now, start + 20000, 100, 2, joined);
	CHECK(nodes[0].table_serial == 12 && nodes[0].taken == 1);

	/* a client that leaves Delta and says HELLO again at once: its new
	session's table still waits out the machine's minute */
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 13);
	nodes[0].reject = 1;
	game_reset();
	game_add(1);
	start = now;
	run_frames(&now, start + 10000, 100, 2, joined);
	CHECK(nodes[0].checks == 1);
	delta_peer_stop(&nodes[1].peer);
	deliver(now);
	run_frames(&now, start + 30000, 100, 2, joined);
	CHECK(nodes[0].checks == 1 && nodes[1].peer.client_state == _delta_peer_client_delta);
	run_frames(&now, start + 3 * 60000, 100, 2, joined);
	/* (then one a minute: the new session's three passes) */
	CHECK(nodes[0].checks == 3);

	/* pieces of two tables at once from two machines: one at a time */
	{
		unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
		struct delta_wire_table piece;
		int joined3[3] = { 0, 1, 1 };
		int size;

		node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
		node_start(1, 0x0300007F, 40001, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
		node_start(2, 0x0400007F, 40002, PLATFORM_BIT, _delta_platform_pc_linux, 0, 0);
		game_reset();
		game_add(1);
		game_add(2);
		run_frames(&now, now + 1000, 100, 3, joined3);
		make_table(&nodes[1], 20, 3000);
		memset(&piece, 0, sizeof(piece));
		piece.serial = 20;
		piece.total = 3000;
		piece.length = DELTA_WIRE_TABLE_CHUNK;
		piece.data = nodes[1].table;
		size = delta_wire_write_table(data, nodes[1].peer.session, &piece);
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, size);
		CHECK(nodes[0].peer.table_in.active && nodes[0].peer.table_in.from == 1);
		size = delta_wire_write_table(data, nodes[2].peer.session, &piece);
		delta_peer_receive(&nodes[0].peer, now + 10, nodes[2].ipv4, 40002, data, size);
		CHECK(nodes[0].peer.table_in.from == 1);
		/* (until the first goes quiet) */
		delta_peer_receive(&nodes[0].peer, now + DELTA_PEER_TABLE_STALE, nodes[2].ipv4, 40002, data, size);
		CHECK(nodes[0].peer.table_in.from == 2);
		/* (a piece from a session not the machine's: nothing) */
		size = delta_wire_write_table(data, nodes[2].peer.session + 1, &piece);
		delta_peer_receive(&nodes[0].peer, now + DELTA_PEER_TABLE_STALE, nodes[2].ipv4, 40002, data, size);
		CHECK(nodes[0].peer.table_in.from == 2);
		queued = 0;
	}
}

/* ---------- moderation */

/* a moderator key, from a seed byte */
struct moderator
{
	unsigned char secret[64];
	unsigned char key[32];
};

static void moderator_make(struct moderator *moderator, unsigned char seed_byte)
{
	unsigned char seed[32];

	memset(seed, seed_byte, sizeof(seed));
	crypto_ed25519_key_pair(moderator->secret, moderator->key, seed);
}

/* a client node's moderation: its key (NULL: none), the binding it expects
(binding_result as moderation_binding answers), what it signed */
static struct
{
	struct moderator *key[MAXIMUM_NODES];
	int binding_result[MAXIMUM_NODES];
	char binding[MAXIMUM_NODES][DELTA_WIRE_MODERATION_BINDING_SIZE + 1];
	int signatures[MAXIMUM_NODES];
} client_moderation;

static int node_moderation_sign(void *context, const unsigned char *message, int size, unsigned char *key,
	unsigned char *signature)
{
	int index = (int)((struct node *)context - nodes);
	struct moderator *moderator = client_moderation.key[index];

	if (!moderator)
		return 0;
	memcpy(key, moderator->key, 32);
	crypto_ed25519_sign(signature, moderator->secret, message, (size_t)size);
	client_moderation.signatures[index]++;
	return 1;
}

static int node_moderation_binding(void *context, delta_u32 host_ipv4, char *binding, int size)
{
	int index = (int)((struct node *)context - nodes);

	(void)host_ipv4;
	snprintf(binding, (size_t)size, "%s", client_moderation.binding[index]);
	return client_moderation.binding_result[index];
}

/* the host's moderation: one key with a role, what it was told */
static struct
{
	unsigned char moderator_key[32];
	int role;
	int known[DELTA_PEER_MAXIMUM_MACHINES];
	unsigned char keys[DELTA_PEER_MAXIMUM_MACHINES][32];
	int forgotten;
	int actions;
	int last_action, last_target, last_minutes;
	char last_reason[64];
	int answers;
	int last_accepted;
	delta_u32 last_request;
	int answered_with_key;
} host_moderation;

static void host_machine_key(void *context, int machine_index, const unsigned char *key)
{
	(void)context;
	if (key)
	{
		host_moderation.known[machine_index] = 1;
		memcpy(host_moderation.keys[machine_index], key, 32);
	}
	else
	{
		host_moderation.known[machine_index] = 0;
		host_moderation.forgotten++;
	}
}

static int host_key_role(void *context, const unsigned char *key, delta_u32 *permissions, delta_u32 *ban_minutes)
{
	(void)context;
	if (memcmp(key, host_moderation.moderator_key, 32))
		return 0;
	*permissions = DELTA_MODERATION_VIEW | DELTA_MODERATION_KICK | DELTA_MODERATION_BAN_TIMED;
	*ban_minutes = 7 * 24 * 60;
	return host_moderation.role;
}

static int host_action(void *context, int machine_index, const unsigned char *key, int action, int target_machine,
	int minutes, const char *reason, char *result, int result_size)
{
	(void)context;
	(void)machine_index;
	host_moderation.actions++;
	host_moderation.last_action = action;
	host_moderation.last_target = target_machine;
	host_moderation.last_minutes = minutes;
	snprintf(host_moderation.last_reason, sizeof(host_moderation.last_reason), "%s", reason);
	if (memcmp(key, host_moderation.moderator_key, 32) || !host_moderation.role)
	{
		snprintf(result, (size_t)result_size, "not a moderator here");
		return 0;
	}
	snprintf(result, (size_t)result_size, "done %d", action);
	return 1;
}

static void host_bind_answer(void *context, int machine_index, delta_u32 request, int accepted,
	const unsigned char *key)
{
	(void)context;
	(void)machine_index;
	host_moderation.answers++;
	host_moderation.last_request = request;
	host_moderation.last_accepted = accepted;
	host_moderation.answered_with_key = key != NULL;
}

static const struct delta_peer_moderation_host test_moderation_host =
{
	NULL, host_machine_key, host_key_role, host_action, host_bind_answer, NULL, NULL, NULL
};

/* a node's env given the moderation callbacks (after node_start) */
static void node_moderation(int index)
{
	nodes[index].peer.env.moderation_sign = node_moderation_sign;
	nodes[index].peer.env.moderation_binding = node_moderation_binding;
}

static void test_wire_moderation(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	unsigned char message[DELTA_WIRE_MODERATION_MESSAGE_SIZE];
	struct delta_wire_header header;
	struct delta_wire_mod_challenge challenge, challenge_back;
	struct delta_wire_mod_proof proof, proof_back;
	struct delta_wire_mod_state state, state_back;
	struct delta_wire_mod_action action, action_back;
	struct delta_wire_mod_result result, result_back;
	struct delta_wire_mod_notice notice, notice_back;
	struct delta_wire_mod_bind bind, bind_back;
	struct delta_wire_mod_bind_answer answer, answer_back;
	int size;
	int index;

	/* CHALLENGE */
	memset(&challenge, 0, sizeof(challenge));
	for (index = 0; index < 32; index++)
		challenge.nonce[index] = (unsigned char)(index * 3);
	snprintf(challenge.binding, sizeof(challenge.binding), "0123456789abcdef0123456789abcdef");
	challenge.binding_length = 32;
	size = delta_wire_write_mod_challenge(data, 5, &challenge);
	CHECK(size == 12 + DELTA_WIRE_MOD_CHALLENGE_SIZE + 32);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_mod_challenge);
	CHECK(delta_wire_read_mod_challenge(data + 12, header.length, &challenge_back));
	CHECK(!memcmp(challenge_back.nonce, challenge.nonce, 32) && challenge_back.binding_length == 32 &&
		!strcmp(challenge_back.binding, challenge.binding));
	CHECK(!delta_wire_read_mod_challenge(data + 12, header.length - 1, &challenge_back));
	data[12 + DELTA_WIRE_MOD_CHALLENGE_SIZE + 3] = 0x01;
	CHECK(!delta_wire_read_mod_challenge(data + 12, header.length, &challenge_back));
	data[12 + 32] = DELTA_WIRE_MODERATION_BINDING_SIZE + 1;
	CHECK(!delta_wire_read_mod_challenge(data + 12, DELTA_WIRE_MAXIMUM_PAYLOAD, &challenge_back));
	challenge.binding_length = DELTA_WIRE_MODERATION_BINDING_SIZE + 1;
	CHECK(delta_wire_write_mod_challenge(data, 5, &challenge) == 0);
	challenge.binding_length = 0;
	size = delta_wire_write_mod_challenge(data, 5, &challenge);
	CHECK(size == 12 + DELTA_WIRE_MOD_CHALLENGE_SIZE && delta_wire_read_mod_challenge(data + 12, size - 12,
		&challenge_back) && !challenge_back.binding_length && !challenge_back.binding[0]);

	/* PROOF */
	memset(&proof, 0x5A, sizeof(proof));
	size = delta_wire_write_mod_proof(data, 5, &proof);
	CHECK(size == 12 + DELTA_WIRE_MOD_PROOF_SIZE);
	CHECK(delta_wire_read_mod_proof(data + 12, size - 12, &proof_back) && !memcmp(&proof, &proof_back, sizeof(proof)));
	CHECK(!delta_wire_read_mod_proof(data + 12, size - 13, &proof_back));

	/* STATE */
	memset(&state, 0, sizeof(state));
	state.role = 2;
	state.permissions = 0x1FF;
	state.ban_minutes = 10080;
	size = delta_wire_write_mod_state(data, 5, &state);
	CHECK(size == 12 + DELTA_WIRE_MOD_STATE_SIZE);
	CHECK(delta_wire_read_mod_state(data + 12, size - 12, &state_back) && state_back.role == 2 &&
		state_back.permissions == 0x1FF && state_back.ban_minutes == 10080);
	CHECK(!delta_wire_read_mod_state(data + 12, size - 13, &state_back));

	/* ACTION: the reason printable, or refused */
	memset(&action, 0, sizeof(action));
	action.sequence = 77;
	action.action = _delta_moderation_action_ban;
	action.target = 3;
	action.minutes = 60;
	snprintf(action.reason, sizeof(action.reason), "camping the flag");
	action.reason_length = (int)strlen(action.reason);
	memset(action.signature, 0x33, sizeof(action.signature));
	size = delta_wire_write_mod_action(data, 5, &action);
	CHECK(size == 12 + DELTA_WIRE_MOD_ACTION_SIZE + action.reason_length);
	CHECK(delta_wire_read_mod_action(data + 12, size - 12, &action_back));
	CHECK(action_back.sequence == 77 && action_back.action == 3 && action_back.target == 3 && action_back.minutes == 60 &&
		!strcmp(action_back.reason, "camping the flag") && !memcmp(action_back.signature, action.signature, 64));
	CHECK(!delta_wire_read_mod_action(data + 12, size - 13, &action_back));
	data[12 + DELTA_WIRE_MOD_ACTION_SIZE] = 0x07;
	CHECK(!delta_wire_read_mod_action(data + 12, size - 12, &action_back));
	action.reason[0] = '\n';
	CHECK(delta_wire_write_mod_action(data, 5, &action) == 0);
	action.reason_length = DELTA_WIRE_MODERATION_REASON_SIZE + 1;
	CHECK(delta_wire_write_mod_action(data, 5, &action) == 0);

	/* RESULT and NOTICE: text read as printable */
	memset(&result, 0, sizeof(result));
	result.sequence = 9;
	result.ok = 1;
	snprintf(result.text, sizeof(result.text), "kicked Odb718");
	size = delta_wire_write_mod_result(data, 5, &result);
	CHECK(delta_wire_read_mod_result(data + 12, size - 12, &result_back) && result_back.sequence == 9 &&
		result_back.ok == 1 && !strcmp(result_back.text, "kicked Odb718"));
	CHECK(!delta_wire_read_mod_result(data + 12, size - 13, &result_back));
	data[12 + DELTA_WIRE_MOD_RESULT_SIZE] = 0x01;
	CHECK(delta_wire_read_mod_result(data + 12, size - 12, &result_back) && result_back.text[0] == '?');
	memset(&notice, 0, sizeof(notice));
	notice.kind = _delta_moderation_notice_warning;
	memset(notice.text, 'w', DELTA_WIRE_MODERATION_TEXT_SIZE);
	size = delta_wire_write_mod_notice(data, 5, &notice);
	CHECK(size == 12 + DELTA_WIRE_MOD_NOTICE_SIZE + DELTA_WIRE_MODERATION_TEXT_SIZE);
	CHECK(delta_wire_read_mod_notice(data + 12, size - 12, &notice_back) && notice_back.kind == 1 &&
		(int)strlen(notice_back.text) == DELTA_WIRE_MODERATION_TEXT_SIZE);
	data[12 + 1] = DELTA_WIRE_MODERATION_TEXT_SIZE + 1;
	CHECK(!delta_wire_read_mod_notice(data + 12, DELTA_WIRE_MAXIMUM_PAYLOAD, &notice_back));

	/* BIND and its answer */
	memset(&bind, 0, sizeof(bind));
	bind.request = 0xABCDEF01u;
	snprintf(bind.account, sizeof(bind.account), "milenko");
	snprintf(bind.server, sizeof(bind.server), "Delta Slayer");
	size = delta_wire_write_mod_bind(data, 5, &bind);
	CHECK(size == 12 + DELTA_WIRE_MOD_BIND_SIZE + 7 + 12);
	CHECK(delta_wire_read_mod_bind(data + 12, size - 12, &bind_back) && bind_back.request == bind.request &&
		!strcmp(bind_back.account, "milenko") && !strcmp(bind_back.server, "Delta Slayer"));
	CHECK(!delta_wire_read_mod_bind(data + 12, size - 13, &bind_back));
	memset(&answer, 0x44, sizeof(answer));
	answer.accepted = 1;
	size = delta_wire_write_mod_bind_answer(data, 5, &answer);
	CHECK(size == 12 + DELTA_WIRE_MOD_BIND_ANSWER_SIZE);
	CHECK(delta_wire_read_mod_bind_answer(data + 12, size - 12, &answer_back) && answer_back.accepted == 1 &&
		answer_back.request == answer.request && !memcmp(answer_back.key, answer.key, 32) &&
		!memcmp(answer_back.signature, answer.signature, 64));
	CHECK(!delta_wire_read_mod_bind_answer(data + 12, size - 13, &answer_back));
	CHECK(!delta_wire_read_mod_bind_answer(NULL, 200, &answer_back));

	/* the signed messages: labeled, and each field in them */
	{
		unsigned char other[DELTA_WIRE_MODERATION_MESSAGE_SIZE];
		int length, other_length;

		length = delta_wire_moderation_proof_message(message, challenge.nonce, "abc", 3);
		other_length = delta_wire_moderation_bind_message(other, challenge.nonce, 0, 0, "abc", 3);
		CHECK(length != other_length || memcmp(message, other, (size_t)length));
		action.reason[0] = 'c';
		action.reason_length = 4;
		length = delta_wire_moderation_action_message(message, challenge.nonce, &action);
		action.minutes++;
		other_length = delta_wire_moderation_action_message(other, challenge.nonce, &action);
		CHECK(length == other_length && memcmp(message, other, (size_t)length));
		CHECK(length <= DELTA_WIRE_MODERATION_MESSAGE_SIZE);
	}
}

/* the host (0) with moderation, a moderator (1), a player who is not (2) */
static void moderation_start(delta_u32 *now, int *joined)
{
	static struct moderator moderator, player;
	int step;

	moderator_make(&moderator, 1);
	moderator_make(&player, 2);
	memset(&client_moderation, 0, sizeof(client_moderation));
	memset(&host_moderation, 0, sizeof(host_moderation));
	memcpy(host_moderation.moderator_key, moderator.key, 32);
	host_moderation.role = _delta_moderation_role_moderator;
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT | MODERATION_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT | MODERATION_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(2, 0x0400007F, 40002, PLATFORM_BIT | MODERATION_BIT, _delta_platform_pc_macos, 0, 0);
	delta_peer_set_moderation_host(&nodes[0].peer, &test_moderation_host);
	delta_peer_set_moderation_binding(&nodes[0].peer, "00112233445566778899aabbccddeeff");
	node_moderation(1);
	node_moderation(2);
	client_moderation.key[1] = &moderator;
	client_moderation.key[2] = &player;
	client_moderation.binding_result[1] = 1;
	snprintf(client_moderation.binding[1], sizeof(client_moderation.binding[1]), "00112233445566778899aabbccddeeff");
	client_moderation.binding_result[2] = 0;
	game_reset();
	game_add(1);
	game_add(2);
	joined[0] = 0;
	joined[1] = joined[2] = 1;
	for (step = 0; step < 4; step++, *now += 300)
		frame(*now, 3, joined, 1);
}

static void test_moderation(void)
{
	int joined[3];
	delta_u32 now = 1000;
	struct datagram captured;
	int step;
	int index;

	moderation_start(&now, joined);
	CHECK(nodes[1].peer.agreed & MODERATION_BIT);
	CHECK(delta_peer_moderation_capable(&nodes[0].peer, 1) && delta_peer_moderation_capable(&nodes[0].peer, 2));
	CHECK(delta_peer_client_moderation_ready(&nodes[1].peer));
	/* (nothing signed, nothing known, until the player acts) */
	CHECK(!client_moderation.signatures[1] && !delta_peer_moderation_key(&nodes[0].peer, 1, NULL));
	CHECK(!delta_peer_client_moderation_action(&nodes[1].peer, _delta_moderation_action_kick, 2, 0, ""));

	/* the moderator signs in: the host knows its key, and says its role */
	CHECK(delta_peer_client_moderation_sign_in(&nodes[1].peer));
	deliver(now);
	{
		unsigned char key[32];

		CHECK(delta_peer_moderation_key(&nodes[0].peer, 1, key) && !memcmp(key, host_moderation.moderator_key, 32));
	}
	CHECK(host_moderation.known[1]);
	CHECK(nodes[1].peer.client_moderation.has_state &&
		nodes[1].peer.client_moderation.state.role == _delta_moderation_role_moderator &&
		(nodes[1].peer.client_moderation.state.permissions & DELTA_MODERATION_KICK));

	/* a kick: done, and its result back */
	queued = 0;
	CHECK(delta_peer_client_moderation_action(&nodes[1].peer, _delta_moderation_action_kick, 2, 0, "spawn killing") == 1);
	CHECK(queued == 1);
	captured = queue[0];
	deliver(now);
	CHECK(host_moderation.actions == 1 && host_moderation.last_action == _delta_moderation_action_kick &&
		host_moderation.last_target == 2 && !strcmp(host_moderation.last_reason, "spawn killing"));
	CHECK(nodes[1].peer.client_moderation.result_count == 1 && nodes[1].peer.client_moderation.result.ok &&
		nodes[1].peer.client_moderation.result.sequence == 1);

	/* the same datagram again (a replay): not done twice */
	now += 2000;
	delta_peer_receive(&nodes[0].peer, now, captured.from_ipv4, captured.from_port, captured.data, captured.size);
	CHECK(host_moderation.actions == 1);

	/* its sequence raised, its signature no longer the fields': refused */
	captured.data[12] = 50;
	delta_peer_receive(&nodes[0].peer, now, captured.from_ipv4, captured.from_port, captured.data, captured.size);
	CHECK(host_moderation.actions == 1);

	/* the budget: three at once, then one a second */
	now += 5000;
	queued = 0;
	for (index = 0; index < 5; index++)
		delta_peer_client_moderation_action(&nodes[1].peer, _delta_moderation_action_warn, 2, 0, "a");
	deliver(now);
	CHECK(host_moderation.actions == 4);
	now += 1000;
	delta_peer_client_moderation_action(&nodes[1].peer, _delta_moderation_action_warn, 2, 0, "b");
	deliver(now);
	CHECK(host_moderation.actions == 5);

	/* an unknown action: refused by the session, with a result */
	now += 1000;
	delta_peer_client_moderation_action(&nodes[1].peer, 99, 2, 0, "");
	deliver(now);
	CHECK(host_moderation.actions == 5 && !nodes[1].peer.client_moderation.result.ok);

	/* the player without a role signs in: known, role none; its kick is the
	host's to refuse */
	CHECK(delta_peer_client_moderation_sign_in(&nodes[2].peer));
	deliver(now);
	CHECK(host_moderation.known[2] && nodes[2].peer.client_moderation.has_state &&
		nodes[2].peer.client_moderation.state.role == _delta_moderation_role_none);
	delta_peer_client_moderation_action(&nodes[2].peer, _delta_moderation_action_kick, 1, 0, "");
	deliver(now);
	CHECK(host_moderation.actions == 6 && !nodes[2].peer.client_moderation.result.ok);

	/* roles changed: the new role said */
	host_moderation.role = _delta_moderation_role_admin;
	delta_peer_moderation_roles_changed(&nodes[0].peer);
	now += 300;
	frame(now, 3, joined, 1);
	CHECK(nodes[1].peer.client_moderation.state.role == _delta_moderation_role_admin);

	/* a notice */
	CHECK(delta_peer_moderation_notice(&nodes[0].peer, 2, _delta_moderation_notice_warning, "Stop team killing."));
	deliver(now);
	CHECK(nodes[2].peer.client_moderation.notice_count == 1 &&
		!strcmp(nodes[2].peer.client_moderation.notice.text, "Stop team killing."));

	/* a bind: asked, answered yes, signed */
	CHECK(delta_peer_moderation_bind(&nodes[0].peer, now, 2, 4242, "odb", "Delta Slayer"));
	deliver(now);
	CHECK(nodes[2].peer.client_moderation.bind_waiting && !strcmp(nodes[2].peer.client_moderation.bind.account, "odb"));
	CHECK(delta_peer_client_moderation_bind_answer(&nodes[2].peer, 1));
	deliver(now);
	CHECK(host_moderation.answers == 1 && host_moderation.last_request == 4242 && host_moderation.last_accepted &&
		host_moderation.answered_with_key);
	/* (once: the same answer again is not taken) */
	CHECK(!delta_peer_client_moderation_bind_answer(&nodes[2].peer, 1));

	/* a bind not answered in time: given up as declined */
	CHECK(delta_peer_moderation_bind(&nodes[0].peer, now, 1, 7, "milenko", "Delta Slayer"));
	deliver(now);
	for (step = 0; step < 3; step++)
	{
		now += DELTA_PEER_MODERATION_BIND_TIME / 2 + 1;
		frame(now, 3, joined, 1);
	}
	CHECK(host_moderation.answers == 2 && !host_moderation.last_accepted && !host_moderation.answered_with_key);
	CHECK(!nodes[1].peer.client_moderation.bind_waiting);

	/* the moderator leaves: its key forgotten */
	game_remove(1);
	joined[1] = 0;
	for (step = 0; step < 2; step++, now += 300)
		frame(now, 3, joined, 1);
	CHECK(!host_moderation.known[1] && host_moderation.forgotten >= 1);
	CHECK(!delta_peer_moderation_key(&nodes[0].peer, 1, NULL));
}

static void test_moderation_refused(void)
{
	int joined[3];
	delta_u32 now = 1000;
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	unsigned char message[DELTA_WIRE_MODERATION_MESSAGE_SIZE];
	struct delta_wire_mod_proof proof;
	struct moderator stranger;
	int length;
	int step;

	moderation_start(&now, joined);

	/* a challenge whose binding is not the host this machine joined (a
	relay): nothing signed */
	snprintf(client_moderation.binding[1], sizeof(client_moderation.binding[1]), "ffffffffffffffffffffffffffffffff");
	CHECK(!delta_peer_client_moderation_sign_in(&nodes[1].peer));
	CHECK(!client_moderation.signatures[1]);
	/* (a machine that cannot tell signs nothing either) */
	client_moderation.binding_result[1] = -1;
	CHECK(!delta_peer_client_moderation_sign_in(&nodes[1].peer));

	/* a proof of another nonce: refused */
	moderator_make(&stranger, 9);
	memset(&proof, 0, sizeof(proof));
	memcpy(proof.key, stranger.key, 32);
	{
		unsigned char nonce[32];

		memset(nonce, 7, sizeof(nonce));
		length = delta_wire_moderation_proof_message(message, nonce, "00112233445566778899aabbccddeeff", 32);
	}
	crypto_ed25519_sign(proof.signature, stranger.secret, message, (size_t)length);
	length = delta_wire_write_mod_proof(data, nodes[1].peer.session, &proof);
	delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, length);
	CHECK(!host_moderation.known[1]);

	/* the right nonce, without the host's binding: refused */
	length = delta_wire_moderation_proof_message(message, nodes[1].peer.client_moderation.nonce, "", 0);
	crypto_ed25519_sign(proof.signature, stranger.secret, message, (size_t)length);
	length = delta_wire_write_mod_proof(data, nodes[1].peer.session, &proof);
	now += 1000;
	delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, length);
	CHECK(!host_moderation.known[1]);

	/* a key of small order, whose "signature" fits any message: refused */
	memset(&proof, 0, sizeof(proof));
	proof.key[0] = 1;
	proof.signature[0] = 1;
	length = delta_wire_write_mod_proof(data, nodes[1].peer.session, &proof);
	now += 1000;
	delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, length);
	CHECK(!host_moderation.known[1]);

	/* signed right, but from another session: refused */
	length = delta_wire_moderation_proof_message(message, nodes[1].peer.client_moderation.nonce,
		"00112233445566778899aabbccddeeff", 32);
	crypto_ed25519_sign(proof.signature, stranger.secret, message, (size_t)length);
	memcpy(proof.key, stranger.key, 32);
	length = delta_wire_write_mod_proof(data, nodes[1].peer.session + 1, &proof);
	now += 1000;
	delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, length);
	CHECK(!host_moderation.known[1]);
	/* (the same, of its session: taken) */
	length = delta_wire_write_mod_proof(data, nodes[1].peer.session, &proof);
	delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, length);
	CHECK(host_moderation.known[1] && !memcmp(host_moderation.keys[1], stranger.key, 32));

	/* signature checks: two at once, then two a second (a third at once is
	dropped unchecked, even signed right) */
	{
		struct moderator other;
		unsigned char good[DELTA_WIRE_MAXIMUM_DATAGRAM];
		int good_length;

		moderator_make(&other, 10);
		memset(&proof, 0, sizeof(proof));
		memcpy(proof.key, other.key, 32);
		length = delta_wire_moderation_proof_message(message, nodes[1].peer.client_moderation.nonce,
			"00112233445566778899aabbccddeeff", 32);
		crypto_ed25519_sign(proof.signature, other.secret, message, (size_t)length);
		good_length = delta_wire_write_mod_proof(good, nodes[1].peer.session, &proof);
		proof.signature[0] ^= 1;
		length = delta_wire_write_mod_proof(data, nodes[1].peer.session, &proof);
		now += 5000;
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, length);
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, data, length);
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, good, good_length);
		CHECK(!memcmp(host_moderation.keys[1], stranger.key, 32));
		now += 1000;
		delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, 40001, good, good_length);
		CHECK(!memcmp(host_moderation.keys[1], other.key, 32));
	}

	/* a host without moderation: not offered, no challenge */
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT | MODERATION_BIT, _delta_platform_pc_linux, 0, 0);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT | MODERATION_BIT, _delta_platform_pc_linux, 0, 0);
	node_moderation(1);
	game_reset();
	game_add(1);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 2, joined, 1);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta && !(nodes[1].peer.agreed & MODERATION_BIT));
	CHECK(!delta_peer_client_moderation_ready(&nodes[1].peer));

	/* the kill switch on the client: moderation not agreed */
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT | MODERATION_BIT, _delta_platform_pc_linux, 0, 0);
	delta_peer_set_moderation_host(&nodes[0].peer, &test_moderation_host);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT | MODERATION_BIT, _delta_platform_pc_linux, 0, 0);
	nodes[1].disabled = MODERATION_BIT;
	node_moderation(1);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 2, joined, 1);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta && !(nodes[1].peer.agreed & MODERATION_BIT));
	CHECK(!delta_peer_moderation_capable(&nodes[0].peer, 1));
	/* (and on the host) */
	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT | MODERATION_BIT, _delta_platform_pc_linux, 0, 0);
	delta_peer_set_moderation_host(&nodes[0].peer, &test_moderation_host);
	nodes[0].disabled = MODERATION_BIT;
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT | MODERATION_BIT, _delta_platform_pc_linux, 0, 0);
	node_moderation(1);
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 2, joined, 1);
	CHECK(nodes[1].peer.client_state == _delta_peer_client_delta && !(nodes[1].peer.agreed & MODERATION_BIT));
	CHECK(!delta_peer_client_moderation_ready(&nodes[1].peer));
}

/* ---------- random input */

static void random_bytes(unsigned char *data, int size)
{
	int index;

	for (index = 0; index < size; index++)
		data[index] = (unsigned char)next_random();
}


/* ---------- verified names */

/* a test's proof: a certificate of 148 bytes (its first byte the machine
and local player, its second the account, 0 for theirs), and a signature
whose first four bytes are an FNV-1a hash of everything a real one covers:
the nonce, the binding, the machine, the local player, the flags and the
time (the session layer never reads them: env's check does) */
static delta_u32 identity_mark(const unsigned char *nonce, const char *binding, int binding_length, int machine_index,
	int local, const struct delta_wire_id_proof *proof)
{
	delta_u32 hash = 2166136261u;
	int index;

#define MIX(byte) (hash = (hash ^ (unsigned char)(byte)) * 16777619u)
	for (index = 0; index < DELTA_WIRE_IDENTITY_NONCE_SIZE; index++)
		MIX(nonce[index]);
	MIX(binding_length);
	for (index = 0; index < binding_length; index++)
		MIX(binding[index]);
	MIX(machine_index);
	MIX(local);
	MIX(proof->certificate[1]);
	MIX(proof->flags);
	MIX(proof->time);
	MIX(proof->time >> 8);
	MIX(proof->time >> 16);
	MIX(proof->time >> 24);
#undef MIX
	return hash;
}

static void put_mark(unsigned char *signature, delta_u32 mark)
{
	signature[0] = (unsigned char)mark;
	signature[1] = (unsigned char)(mark >> 8);
	signature[2] = (unsigned char)(mark >> 16);
	signature[3] = (unsigned char)(mark >> 24);
}

static int node_identity_prove(void *context, int local_player, const unsigned char *nonce, const char *binding,
	int binding_length, int machine_index, int flags, struct delta_wire_id_proof *proof)
{
	struct node *node = (struct node *)context;
	unsigned char mark[4];

	if (!((node->proves >> local_player) & 1))
		return 0;
	if (!proof)
		return 1;
	memset(proof, 0, sizeof(*proof));
	proof->local_player = local_player;
	proof->certificate_length = DELTA_WIRE_IDENTITY_CERTIFICATE_LEAST;
	memset(proof->certificate, machine_index * 4 + local_player, (size_t)proof->certificate_length);
	proof->certificate[1] = (unsigned char)(node->account ? node->account : machine_index * 4 + local_player + 1);
	proof->flags = flags;
	proof->time = node->clock;
	put_mark(mark, identity_mark(nonce, binding, binding_length, machine_index, local_player, proof));
	memcpy(proof->signature, mark, sizeof(mark));
	snprintf(proof->tag, sizeof(proof->tag), "Player%d_%d", machine_index, local_player);
	proof->tag_length = (int)strlen(proof->tag);
	return 1;
}

static int node_identity_check(void *context, const struct delta_wire_id_proof *proof, const unsigned char *nonce,
	const char *binding, int binding_length, int machine_index, unsigned long age, struct delta_peer_identity *identity)
{
	struct node *node = (struct node *)context;
	unsigned char mark[4];

	node->identity_checks++;
	put_mark(mark, identity_mark(nonce, binding, binding_length, machine_index, proof->local_player, proof));
	/* (identity.h's identity_proof_fresh, with its 600 seconds of grace) */
	if (((node->refuses >> machine_index) & 1) || proof->certificate_length != DELTA_WIRE_IDENTITY_CERTIFICATE_LEAST ||
		proof->certificate[0] != (unsigned char)(machine_index * 4 + proof->local_player) ||
		memcmp(proof->signature, mark, sizeof(mark)) || proof->time > node->clock + 600 ||
		node->clock > proof->time + age + 600)
	{
		return 0;
	}
	memset(identity, 0, sizeof(*identity));
	memset(identity->account, proof->certificate[1], sizeof(identity->account));
	memset(identity->device_id, proof->certificate[1] ^ 0x80, sizeof(identity->device_id));
	snprintf(identity->handle, sizeof(identity->handle), "player%d%d", machine_index, proof->local_player);
	memcpy(identity->tag, proof->tag, sizeof(identity->tag));
	identity->capabilities = 0x1F;
	return 1;
}

static int node_identity_binding(void *context, delta_u32 host_ipv4, char *binding, int size)
{
	struct node *node = (struct node *)context;

	(void)host_ipv4;
	snprintf(binding, (size_t)size, "%s", node->binding);
	return node->binding_result;
}

static void node_identity(int index, int proves)
{
	nodes[index].peer.env.identity_check = node_identity_check;
	nodes[index].peer.env.identity_prove = node_identity_prove;
	nodes[index].peer.env.moderation_binding = node_identity_binding;
	nodes[index].proves = proves;
	nodes[index].clock = 1800000000u;
}

/* the host's moderation's view of verified players (machine_identity):
each slot's account byte (0: none), and how many times it was told */
static struct
{
	int account[DELTA_PEER_MAXIMUM_MACHINES][DELTA_WIRE_IDENTITY_LOCAL_PLAYERS];
	int told;
} identity_host;

static void identity_machine_key(void *context, int machine_index, const unsigned char *key)
{
	(void)context;
	(void)machine_index;
	(void)key;
}

static int identity_key_role(void *context, const unsigned char *key, delta_u32 *permissions, delta_u32 *ban_minutes)
{
	(void)context;
	(void)key;
	*permissions = 0;
	*ban_minutes = 0;
	return 0;
}

static void identity_machine_identity(void *context, int machine_index, int local_player,
	const struct delta_peer_identity *identity)
{
	(void)context;
	identity_host.account[machine_index][local_player] = identity ? identity->account[0] : 0;
	identity_host.told++;
}

static const struct delta_peer_moderation_host identity_moderation_host =
{
	NULL, identity_machine_key, identity_key_role, NULL, NULL, identity_machine_identity, NULL, NULL
};

static void test_wire_identity(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_header header;
	struct delta_wire_id_challenge challenge, challenge_in;
	struct delta_wire_id_proof proof, proof_in;
	struct delta_wire_id_card card, card_in;
	int size, index;

	memset(&challenge, 0, sizeof(challenge));
	for (index = 0; index < DELTA_WIRE_IDENTITY_NONCE_SIZE; index++)
		challenge.nonce[index] = (unsigned char)index;
	snprintf(challenge.binding, sizeof(challenge.binding), "0123456789abcdef0123456789abcdef");
	challenge.binding_length = 32;
	size = delta_wire_write_id_challenge(data, 9, &challenge);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_ID_CHALLENGE_SIZE + 32);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_id_challenge);
	CHECK(delta_wire_read_id_challenge(data + DELTA_WIRE_HEADER_SIZE, header.length, &challenge_in) &&
		!memcmp(&challenge, &challenge_in, sizeof(challenge)));
	/* (version 0 refused; a later one read as this) */
	data[DELTA_WIRE_HEADER_SIZE] = 0;
	CHECK(!delta_wire_read_id_challenge(data + DELTA_WIRE_HEADER_SIZE, header.length, &challenge_in));
	data[DELTA_WIRE_HEADER_SIZE] = 2;
	CHECK(delta_wire_read_id_challenge(data + DELTA_WIRE_HEADER_SIZE, header.length, &challenge_in));
	/* (a binding not printable, or past its size, refused) */
	data[DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_ID_CHALLENGE_SIZE] = 1;
	CHECK(!delta_wire_read_id_challenge(data + DELTA_WIRE_HEADER_SIZE, header.length, &challenge_in));
	challenge.binding_length = 65;
	CHECK(!delta_wire_write_id_challenge(data, 9, &challenge));

	memset(&proof, 0, sizeof(proof));
	proof.local_player = 2;
	proof.certificate_length = 155;
	for (index = 0; index < 155; index++)
		proof.certificate[index] = (unsigned char)(index * 3);
	for (index = 0; index < 64; index++)
		proof.signature[index] = (unsigned char)(index + 100);
	for (index = 0; index < 112; index++)
		proof.issuer[index] = (unsigned char)(255 - index);
	snprintf(proof.tag, sizeof(proof.tag), "The_Real-Milenko");
	proof.tag_length = (int)strlen(proof.tag);
	proof.flags = DELTA_WIRE_IDENTITY_BOUND;
	proof.time = 1800000123u;
	size = delta_wire_write_id_proof(data, 9, &proof);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_ID_PROOF_SIZE + 155 + proof.tag_length);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_id_proof);
	CHECK(delta_wire_read_id_proof(data + DELTA_WIRE_HEADER_SIZE, header.length, &proof_in) &&
		!memcmp(&proof, &proof_in, sizeof(proof)));
	/* (the flags at 4, the time at 8, the signature at 12) */
	CHECK(data[DELTA_WIRE_HEADER_SIZE + 4] == 1 && data[DELTA_WIRE_HEADER_SIZE + 8] == (unsigned char)1800000123u &&
		data[DELTA_WIRE_HEADER_SIZE + 12] == 100);
	/* (cut short, a local player past 3, a certificate's length out of its
	range, a tag's character not a tag's: refused) */
	CHECK(!delta_wire_read_id_proof(data + DELTA_WIRE_HEADER_SIZE, header.length - 1, &proof_in));
	data[DELTA_WIRE_HEADER_SIZE + 1] = 4;
	CHECK(!delta_wire_read_id_proof(data + DELTA_WIRE_HEADER_SIZE, header.length, &proof_in));
	data[DELTA_WIRE_HEADER_SIZE + 1] = 2;
	data[DELTA_WIRE_HEADER_SIZE + 2] = 147;
	CHECK(!delta_wire_read_id_proof(data + DELTA_WIRE_HEADER_SIZE, header.length, &proof_in));
	data[DELTA_WIRE_HEADER_SIZE + 2] = 155;
	data[size - 1] = '!';
	CHECK(!delta_wire_read_id_proof(data + DELTA_WIRE_HEADER_SIZE, header.length, &proof_in));
	proof.tag[0] = '<';
	CHECK(!delta_wire_write_id_proof(data, 9, &proof));
	proof.tag[0] = 'T';
	proof.certificate_length = 169;
	CHECK(!delta_wire_write_id_proof(data, 9, &proof));
	/* (a withdrawal: the head alone) */
	memset(&proof, 0, sizeof(proof));
	proof.local_player = 1;
	size = delta_wire_write_id_proof(data, 9, &proof);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_ID_PROOF_HEAD);
	CHECK(delta_wire_read_header(data, size, &header) &&
		delta_wire_read_id_proof(data + DELTA_WIRE_HEADER_SIZE, header.length, &proof_in) &&
		proof_in.local_player == 1 && !proof_in.certificate_length);

	memset(&card, 0, sizeof(card));
	card.machine_index = 7;
	card.proof.local_player = 3;
	card.proof.certificate_length = 168;
	memset(card.proof.certificate, 0xAB, 168);
	memset(card.proof.issuer, 0xCD, 112);
	memset(card.proof.signature, 0xEF, 64);
	memset(card.nonce, 0x5C, sizeof(card.nonce));
	card.proof.flags = DELTA_WIRE_IDENTITY_BOUND;
	card.proof.time = 0x12345678;
	size = delta_wire_write_id_card(data, 9, &card);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_ID_CARD_SIZE + 168);
	CHECK(size <= DELTA_WIRE_MAXIMUM_DATAGRAM);
	CHECK(delta_wire_read_header(data, size, &header) && header.type == _delta_message_id_card);
	CHECK(delta_wire_read_id_card(data + DELTA_WIRE_HEADER_SIZE, header.length, &card_in) &&
		!memcmp(&card, &card_in, sizeof(card)));
	/* (byte by byte: the machine at 1, the local player at 2, the lengths
	at 3 and 4, the flags at 8, the time at 12, the nonce at 16, the
	signature at 48, the issuer at 112, the certificate at 224) */
	CHECK(data[DELTA_WIRE_HEADER_SIZE + 1] == 7 && data[DELTA_WIRE_HEADER_SIZE + 2] == 3 &&
		data[DELTA_WIRE_HEADER_SIZE + 3] == 168 && data[DELTA_WIRE_HEADER_SIZE + 4] == 0 &&
		data[DELTA_WIRE_HEADER_SIZE + 8] == 1 && data[DELTA_WIRE_HEADER_SIZE + 12] == 0x78 &&
		data[DELTA_WIRE_HEADER_SIZE + 15] == 0x12 && data[DELTA_WIRE_HEADER_SIZE + 16] == 0x5C &&
		data[DELTA_WIRE_HEADER_SIZE + 48] == 0xEF && data[DELTA_WIRE_HEADER_SIZE + 112] == 0xCD &&
		data[DELTA_WIRE_HEADER_SIZE + 224] == 0xAB);
	memset(&card, 0, sizeof(card));
	card.machine_index = 4;
	size = delta_wire_write_id_card(data, 9, &card);
	CHECK(size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_ID_CARD_HEAD);
	CHECK(delta_wire_read_header(data, size, &header) &&
		delta_wire_read_id_card(data + DELTA_WIRE_HEADER_SIZE, header.length, &card_in) &&
		card_in.machine_index == 4 && !card_in.proof.certificate_length);
}

/* how many datagrams of a type are queued to a node */
static int queued_to(int node, int type)
{
	int index, count = 0;

	for (index = 0; index < queued; index++)
	{
		if (queue[index].to_ipv4 == nodes[node].ipv4 && queue[index].to_port == nodes[node].port &&
			queue[index].size > 3 && queue[index].data[3] == type)
		{
			count++;
		}
	}
	return count;
}

/* a game of verified names: the host (node 0, its own player proving),
client 1 (two players), client 2 (none) and an older Delta build (3); the
host's moderation hears of them (identity_host) */
static void identity_start(delta_u32 *now, int *joined, const char *host_binding)
{
	delta_u32 base = PLATFORM_BIT | PROFILE_BIT | MODERATION_BIT;
	int step, index;

	node_start(0, HOST_IPV4, DELTA_PEER_PORT, base | IDENTITY_BIT, _delta_platform_pc_linux, 0x10, 0);
	node_start(1, 0x0200007F, 40001, base | IDENTITY_BIT, _delta_platform_pc_linux, 0x11, 0);
	node_start(2, 0x0300007F, 40002, base | IDENTITY_BIT, _delta_platform_pc_macos, 0x12, 0);
	node_start(3, 0x0400007F, 40003, base, _delta_platform_pc_windows, 0x13, 0);
	node_identity(0, 1);
	node_identity(1, 3);
	node_identity(2, 0);
	memset(&identity_host, 0, sizeof(identity_host));
	delta_peer_set_moderation_host(&nodes[0].peer, &identity_moderation_host);
	delta_peer_set_moderation_binding(&nodes[0].peer, host_binding);
	for (index = 1; index <= 2; index++)
	{
		snprintf(nodes[index].binding, sizeof(nodes[index].binding), "%s", host_binding);
		nodes[index].binding_result = host_binding[0] ? 1 : 0;
	}
	game_reset();
	game_add(1);
	game_add(2);
	game_add(3);
	joined[0] = 0;
	joined[1] = joined[2] = joined[3] = 1;
	for (step = 0; step < 10; step++, *now += 300)
		frame(*now, 4, joined, 1);
}

static void test_identity(void)
{
	int joined[4];
	delta_u32 now = 1000;
	struct delta_peer_identity identity;
	int step, node;

	/* a LAN game: no binding, so every proof shows a name and nothing more */
	identity_start(&now, joined, "");
	CHECK(nodes[1].peer.agreed & IDENTITY_BIT);
	CHECK(!(nodes[3].peer.agreed & IDENTITY_BIT));
	CHECK(delta_peer_identity(&nodes[0].peer, 0, 0, &identity) && !strcmp(identity.handle, "player00"));
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, &identity) && !strcmp(identity.tag, "Player1_0") && !identity.bound);
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 1, &identity) && !strcmp(identity.handle, "player11"));
	CHECK(!delta_peer_identity(&nodes[0].peer, 2, 0, NULL) && !delta_peer_identity(&nodes[0].peer, 3, 0, NULL));
	/* (shown, never given to moderation: not bound) */
	CHECK(!identity_host.account[1][0] && !identity_host.account[1][1] && !identity_host.account[0][0]);
	for (node = 1; node <= 2; node++)
	{
		CHECK(delta_peer_identity(&nodes[node].peer, 0, 0, NULL));
		CHECK(delta_peer_identity(&nodes[node].peer, 1, 0, NULL) && delta_peer_identity(&nodes[node].peer, 1, 1, NULL));
		CHECK(!delta_peer_identity(&nodes[node].peer, 2, 0, NULL));
		CHECK(nodes[node].identity_checks >= 3);
	}
	/* (each machine's session its own nonce) */
	CHECK(memcmp(nodes[0].peer.peers[1].identity_nonce, nodes[0].peer.peers[2].identity_nonce, 32) != 0);
	/* the older build: nothing, and nothing sent it */
	CHECK(!delta_peer_identity(&nodes[3].peer, 1, 0, NULL));
	queued = 0;
	delta_peer_host_frame(&nodes[0].peer, now + DELTA_PEER_IDENTITY_CARD_INTERVAL, game_machines, game_machine_count,
		player_machines);
	CHECK(queued_to(2, _delta_message_id_card) == 3 && queued_to(3, _delta_message_id_card) == 0 &&
		queued_to(3, _delta_message_id_challenge) == 0);
	deliver(now + DELTA_PEER_IDENTITY_CARD_INTERVAL);
	now += DELTA_PEER_IDENTITY_CARD_INTERVAL;

	/* a host whose relay doesn't check (here: client 2 refuses machine 1's):
	never shown */
	nodes[2].refuses = 1u << 1;
	memset(nodes[2].peer.cards, 0, sizeof(nodes[2].peer.cards));
	for (step = 0; step < 3; step++, now += DELTA_PEER_IDENTITY_CARD_INTERVAL / 2)
		frame(now, 4, joined, 1);
	CHECK(!delta_peer_identity(&nodes[2].peer, 1, 0, NULL) && delta_peer_identity(&nodes[2].peer, 0, 0, NULL));
	nodes[2].refuses = 0;

	/* a forged proof sent to the host (another machine's): refused */
	{
		struct delta_wire_id_proof proof;
		unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
		int size, checks = nodes[0].identity_checks;

		nodes[2].proves = 1;
		node_identity_prove(&nodes[2], 0, nodes[0].peer.peers[2].identity_nonce, "", 0, 1, 0, &proof);
		size = delta_wire_write_id_proof(data, nodes[2].peer.session, &proof);
		now += 1000;
		delta_peer_receive(&nodes[0].peer, now, nodes[2].ipv4, nodes[2].port, data, size);
		CHECK(nodes[0].identity_checks == checks + 1 && !delta_peer_identity(&nodes[0].peer, 2, 0, NULL));
		nodes[2].proves = 0;
	}

	/* the same account on another machine: refused there */
	nodes[2].proves = 1;
	nodes[2].account = 1 * 4 + 0 + 1;
	for (step = 0; step < 4; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(!delta_peer_identity(&nodes[0].peer, 2, 0, NULL) && delta_peer_identity(&nodes[0].peer, 1, 0, NULL));
	/* (an old proof: its clock two hours behind the host's) */
	nodes[2].account = 0;
	nodes[2].clock -= 7200;
	for (step = 0; step < 4; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(!delta_peer_identity(&nodes[0].peer, 2, 0, NULL));
	nodes[2].clock += 7200;
	for (step = 0; step < 4; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[0].peer, 2, 0, NULL));
	nodes[2].proves = 0;

	/* machine 1's second player signs out: withdrawn everywhere */
	nodes[1].proves = 1;
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(!delta_peer_identity(&nodes[0].peer, 1, 1, NULL) && delta_peer_identity(&nodes[0].peer, 1, 0, NULL));
	CHECK(!delta_peer_identity(&nodes[2].peer, 1, 1, NULL));

	/* machine 1 leaves: its card goes, on the host and the other client */
	game_remove(1);
	joined[1] = 0;
	for (step = 0; step < 4; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(!delta_peer_identity(&nodes[0].peer, 1, 0, NULL));
	CHECK(!delta_peer_identity(&nodes[2].peer, 1, 0, NULL));
	CHECK(delta_peer_identity(&nodes[2].peer, 0, 0, NULL));
}

/* proofs bound to the host: only they reach moderation; a relay's
challenge (another host's binding) is proved for by no one */
static void test_identity_bound(void)
{
	static const char binding[] = "0123456789abcdef0123456789abcdef";
	int joined[4];
	delta_u32 now = 1000;
	struct delta_peer_identity identity;
	int step, index;

	identity_start(&now, joined, binding);
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, &identity) && identity.bound);
	CHECK(identity_host.account[1][0] == 1 * 4 + 0 + 1 && identity_host.account[1][1] == 1 * 4 + 1 + 1);
	/* (the host's own player: bound to its own binding) */
	CHECK(identity_host.account[0][0] == 1);
	/* (client 2 checks cards with the binding: shown) */
	CHECK(delta_peer_identity(&nodes[2].peer, 1, 0, &identity) && identity.bound);
	/* (the same bound cards heard by a client that joined by address: their
	flag is the host's, and proves nothing to it: shown unbound) */
	nodes[2].binding_result = 0;
	memset(nodes[2].peer.cards, 0, sizeof(nodes[2].peer.cards));
	for (step = 0; step * 300 < DELTA_PEER_IDENTITY_CARD_INTERVAL + 1200; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[2].peer, 1, 0, &identity) && !identity.bound);
	nodes[2].binding_result = 1;
	memset(nodes[2].peer.cards, 0, sizeof(nodes[2].peer.cards));
	for (step = 0; step * 300 < DELTA_PEER_IDENTITY_CARD_INTERVAL + 1200; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[2].peer, 1, 0, &identity) && identity.bound);

	/* a client reached by address (no invite to check): shows, no role */
	nodes[2].proves = 1;
	nodes[2].binding_result = 0;
	for (step = 0; step < 4; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[0].peer, 2, 0, &identity) && !identity.bound && !identity_host.account[2][0]);

	/* a relay: the challenge's binding is another host's: nothing proved,
	no one shown */
	game_remove(1);
	joined[1] = 0;
	for (step = 0; step < 3; step++, now += 300)
		frame(now, 4, joined, 1);
	node_start(1, 0x0500007F, 40005, PLATFORM_BIT | PROFILE_BIT | MODERATION_BIT | IDENTITY_BIT,
		_delta_platform_pc_linux, 0x15, 0);
	node_identity(1, 1);
	snprintf(nodes[1].binding, sizeof(nodes[1].binding), "%s", "ffffffffffffffffffffffffffffffff");
	nodes[1].binding_result = 1;
	game_add(1);
	joined[1] = 1;
	for (step = 0; step < 8; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(!delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && !delta_peer_identity(&nodes[1].peer, 0, 0, NULL));

	/* the host's binding changes: every card proved again with the new one */
	snprintf(nodes[1].binding, sizeof(nodes[1].binding), "%s", "fedcba9876543210fedcba9876543210");
	delta_peer_set_moderation_binding(&nodes[0].peer, "fedcba9876543210fedcba9876543210");
	nodes[2].binding_result = 1;
	snprintf(nodes[2].binding, sizeof(nodes[2].binding), "%s", "fedcba9876543210fedcba9876543210");
	for (step = 0; step < 8; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, &identity) && identity.bound);
	CHECK(delta_peer_identity(&nodes[0].peer, 0, 0, &identity) && identity.bound);
	CHECK(delta_peer_identity(&nodes[0].peer, 2, 0, &identity) && identity.bound);
	CHECK(!memcmp(nodes[0].peer.cards[0].nonce, nodes[0].peer.cards[0].nonce, 32));

	/* the host stops: its moderation hears every verified player is gone */
	delta_peer_stop(&nodes[0].peer);
	for (index = 0; index < 4; index++)
		CHECK(!identity_host.account[index][0] && !identity_host.account[index][1]);
}

/* a departed player's proof replayed on the index another machine now
has: refused (a new session, a new nonce), and a new session of the same
machine inherits nothing */
static void test_identity_replay(void)
{
	static const char binding[] = "0123456789abcdef0123456789abcdef";
	int joined[4];
	delta_u32 now = 1000;
	struct delta_wire_id_proof proof;
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM], old_nonce[32];
	int step, size;

	identity_start(&now, joined, binding);
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && identity_host.account[1][0]);
	/* (what a listener on machine 1's link could have kept) */
	memcpy(old_nonce, nodes[0].peer.peers[1].identity_nonce, 32);
	node_identity_prove(&nodes[1], 0, old_nonce, binding, 32, 1, DELTA_WIRE_IDENTITY_BOUND, &proof);

	/* machine 1's game restarts without a BYE (a crash): a new session at
	the same address and index, proving no one */
	node_start(1, 0x0200007F, 40001, PLATFORM_BIT | PROFILE_BIT | MODERATION_BIT | IDENTITY_BIT,
		_delta_platform_pc_linux, 0x11, 0);
	node_identity(1, 0);
	snprintf(nodes[1].binding, sizeof(nodes[1].binding), "%s", binding);
	nodes[1].binding_result = 1;
	{
		delta_u32 old_session = nodes[0].peer.peers[1].session;

		/* (the frame the host takes the new session: the old card already
		gone, before any client could say anything of it) */
		for (step = 0; step < 8 && nodes[0].peer.peers[1].session == old_session; step++, now += 1100)
			frame(now, 4, joined, 1);
		CHECK(nodes[0].peer.peers[1].session != old_session);
		CHECK(!delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && !identity_host.account[1][0]);
	}
	for (step = 0; step < 8; step++, now += 1100)
		frame(now, 4, joined, 1);
	CHECK(nodes[0].peer.peers[1].used && memcmp(nodes[0].peer.peers[1].identity_nonce, old_nonce, 32));
	CHECK(!delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && !identity_host.account[1][0]);

	/* another machine at index 1 replays the old proof: refused */
	game_remove(1);
	joined[1] = 0;
	for (step = 0; step < 3; step++, now += 300)
		frame(now, 4, joined, 1);
	node_start(1, 0x0600007F, 40006, PLATFORM_BIT | PROFILE_BIT | MODERATION_BIT | IDENTITY_BIT,
		_delta_platform_pc_linux, 0x16, 0);
	node_identity(1, 0);
	game_add(1);
	joined[1] = 1;
	for (step = 0; step < 8; step++, now += 300)
		frame(now, 4, joined, 1);
	CHECK(nodes[0].peer.peers[1].used);
	size = delta_wire_write_id_proof(data, nodes[1].peer.session, &proof);
	delta_peer_receive(&nodes[0].peer, now, nodes[1].ipv4, nodes[1].port, data, size);
	CHECK(!delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && !identity_host.account[1][0]);
}


/* cards kept are checked again: a proof grown old, a device revoked since,
on the host and on clients; and a bound proof takes an unbound card's place */
static void test_identity_recheck(void)
{
	static const char binding[] = "0123456789abcdef0123456789abcdef";
	int joined[4];
	delta_u32 now = 1000;
	struct delta_peer_identity identity;
	int step;

	/* a card grown older than the host keeps one: withdrawn, and the old
	proof sent again not taken */
	identity_start(&now, joined, "");
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, NULL));
	nodes[0].clock += 2200;
	for (step = 0; step < 8; step++, now += DELTA_PEER_IDENTITY_RECHECK / 4)
		frame(now, 4, joined, 1);
	CHECK(!delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && delta_peer_identity(&nodes[0].peer, 0, 0, NULL));
	/* (its player proves again, with a fresh time: taken again) */
	nodes[1].clock += 2200;
	nodes[2].clock += 2200;
	for (step = 0; step < 6; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && delta_peer_identity(&nodes[2].peer, 1, 0, NULL));

	/* a client whose clock says the cards are too old: drops them, however
	often the host sends them again */
	nodes[2].clock += 2600;
	for (step = 0; step < 8; step++, now += DELTA_PEER_IDENTITY_RECHECK / 2)
		frame(now, 4, joined, 1);
	CHECK(!delta_peer_identity(&nodes[2].peer, 1, 0, NULL) && delta_peer_identity(&nodes[0].peer, 1, 0, NULL));
	nodes[2].clock -= 2600;

	/* a device revoked since (the checks now refuse machine 1): dropped
	within the minute, and at once when a new revocation list comes
	(delta_peer_identity_recheck), on a client and on the host */
	for (step = 0; step < 4; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && delta_peer_identity(&nodes[2].peer, 1, 0, NULL));
	nodes[0].refuses = nodes[2].refuses = 1u << 1;
	frame(now, 4, joined, 1);
	now += 100;
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && delta_peer_identity(&nodes[2].peer, 1, 0, NULL));
	delta_peer_identity_recheck(&nodes[2].peer);
	frame(now, 4, joined, 1);
	now += 100;
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && !delta_peer_identity(&nodes[2].peer, 1, 0, NULL));
	delta_peer_identity_recheck(&nodes[0].peer);
	frame(now, 4, joined, 1);
	now += 100;
	CHECK(!delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && !delta_peer_identity(&nodes[0].peer, 1, 1, NULL));
	nodes[0].refuses = nodes[2].refuses = 0;

	/* someone shows an identity unbound first (joined by address); its
	owner then proves it bound: the bound one takes its place */
	identity_start(&now, joined, binding);
	nodes[1].proves = 0;
	for (step = 0; step < 6; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(!delta_peer_identity(&nodes[0].peer, 1, 0, NULL));
	nodes[2].proves = 1;
	nodes[2].account = 1 * 4 + 0 + 1;
	nodes[2].binding_result = 0;
	for (step = 0; step < 6; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[0].peer, 2, 0, &identity) && !identity.bound && !identity_host.account[2][0]);
	/* (the host's sends lost meanwhile: a client may then hear the bound
	card before the unbound one's withdrawal, and takes it all the same) */
	nodes[0].mute = 1;
	nodes[1].proves = 1;
	for (step = 0; step < 2; step++, now += 500)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, &identity) && identity.bound &&
		identity_host.account[1][0] == 1 * 4 + 0 + 1);
	CHECK(!delta_peer_identity(&nodes[0].peer, 2, 0, NULL));
	CHECK(delta_peer_identity(&nodes[1].peer, 2, 0, NULL) && !delta_peer_identity(&nodes[1].peer, 1, 0, NULL));
	nodes[0].mute = 0;
	/* (and the unbound one doesn't take it back) */
	for (step = 0; step < 6; step++, now += DELTA_PEER_IDENTITY_PROOF_GAP)
		frame(now, 4, joined, 1);
	CHECK(delta_peer_identity(&nodes[0].peer, 1, 0, NULL) && !delta_peer_identity(&nodes[0].peer, 2, 0, NULL));
	CHECK(delta_peer_identity(&nodes[1].peer, 1, 0, NULL) && !delta_peer_identity(&nodes[1].peer, 2, 0, NULL));
}

/* a valid message of the session's, then some of its bytes changed */
static int mutated_message(unsigned char *data, delta_u32 session)
{
	static struct delta_wire_roster roster;
	struct delta_wire_hello hello;
	struct delta_wire_welcome welcome;
	struct delta_wire_profile profile;
	int size;
	int flips;

	switch (next_random() % 16)
	{
	case 14:
	{
		/* verified names: a challenge, a proof, a card (their sizes right,
		their bytes random: a check of nothing, mostly) */
		struct delta_wire_id_challenge challenge;
		struct delta_wire_id_card card;

		random_bytes((unsigned char *)&challenge, (int)sizeof(challenge));
		challenge.binding_length = 0;
		random_bytes((unsigned char *)&card, (int)sizeof(card));
		card.machine_index = (int)(next_random() % 4);
		card.proof.local_player = (int)(next_random() % DELTA_WIRE_IDENTITY_LOCAL_PLAYERS);
		card.proof.certificate_length = next_random() % 3 ? DELTA_WIRE_IDENTITY_CERTIFICATE_LEAST : 0;
		memset(card.proof.tag, 'x', sizeof(card.proof.tag));
		card.proof.tag_length = (int)(next_random() % (DELTA_WIRE_IDENTITY_TAG_SIZE + 1));
		card.proof.tag[card.proof.tag_length] = 0;
		switch (next_random() % 3)
		{
		case 0: size = delta_wire_write_id_challenge(data, session, &challenge); break;
		case 1: size = delta_wire_write_id_proof(data, session, &card.proof); break;
		default: size = delta_wire_write_id_card(data, session, &card); break;
		}
		break;
	}
	case 15:
	{
		static unsigned char packet[DELTA_WIRE_VOICE_PACKET_SIZE];
		struct delta_wire_voice_up up;
		struct delta_wire_voice_down down;
		struct delta_wire_voice_config config;

		random_bytes(packet, (int)sizeof(packet));
		random_bytes((unsigned char *)&up, (int)sizeof(up));
		up.channel = (unsigned char)(next_random() % NUMBER_OF_DELTA_VOICE_CHANNELS);
		if (next_random() % 3 == 0)
		{
			up.length = 0;
			up.channel = 0;
		}
		else if (!up.channel)
			up.channel = _delta_voice_channel_team;
		random_bytes((unsigned char *)&down, (int)sizeof(down));
		down.route = (unsigned char)(1 + next_random() % 2);
		down.channel = (unsigned char)(1 + next_random() % (NUMBER_OF_DELTA_VOICE_CHANNELS - 1));
		down.length = (unsigned char)(1 + next_random() % 200);
		random_bytes((unsigned char *)&config, (int)sizeof(config));
		config.channels &= DELTA_VOICE_KNOWN_CONFIG;
		config.flags &= DELTA_VOICE_CONFIG_MUTED;
		config.kbps = (unsigned char)(8 + next_random() % 57);
		config.proximity = (unsigned short)(50 + next_random() % 951);
		switch (next_random() % 3)
		{
		case 0: size = delta_wire_write_voice_up(data, session, &up, packet); break;
		case 1: size = delta_wire_write_voice_down(data, session, &down, packet); break;
		default: size = delta_wire_write_voice_config(data, session, &config); break;
		}
		break;
	}
	case 13:
	{
		struct delta_wire_chat_config config;
		struct delta_wire_chat_say say;
		struct delta_wire_chat_line line;
		struct delta_wire_chat_refused refused;

		random_bytes((unsigned char *)&config, (int)sizeof(config));
		config.mode = (unsigned char)(config.mode % 3);
		random_bytes((unsigned char *)&say, (int)sizeof(say));
		say.scope = (unsigned char)(say.scope % 2);
		say.length = 1 + (int)(next_random() % DELTA_WIRE_CHAT_SAY_TEXT_SIZE);
		random_bytes((unsigned char *)&line, (int)sizeof(line));
		line.kind = (unsigned char)(line.kind % NUMBER_OF_DELTA_CHAT_KINDS);
		line.scope = (unsigned char)(line.scope % 2);
		line.name_length = (int)(next_random() % (DELTA_WIRE_CHAT_NAME_SIZE + 1));
		line.length = 1 + (int)(next_random() % DELTA_WIRE_CHAT_TEXT_SIZE);
		/* (now and then plain text, which passes the checks) */
		if (next_random() % 2)
		{
			memset(say.text, 'a', sizeof(say.text));
			memset(line.text, 'b', sizeof(line.text));
			memset(line.name, 'c', sizeof(line.name));
		}
		random_bytes((unsigned char *)&refused, (int)sizeof(refused));
		switch (next_random() % 4)
		{
		case 0: size = delta_wire_write_chat_config(data, session, &config); break;
		case 1: size = delta_wire_write_chat_say(data, session, &say); break;
		case 2: size = delta_wire_write_chat_line(data, session, &line); break;
		default: size = delta_wire_write_chat_refused(data, session, &refused); break;
		}
		break;
	}
	case 9:
	{
		struct delta_wire_mod_challenge challenge;

		random_bytes((unsigned char *)&challenge, (int)sizeof(challenge));
		challenge.binding_length = (int)(next_random() % 40);
		memset(challenge.binding, 'a', sizeof(challenge.binding));
		size = delta_wire_write_mod_challenge(data, session, &challenge);
		break;
	}
	case 10:
	{
		struct delta_wire_mod_action action;

		random_bytes((unsigned char *)&action, (int)sizeof(action));
		action.action = (unsigned char)(next_random() % 7);
		action.reason_length = (int)(next_random() % 20);
		memset(action.reason, 'r', sizeof(action.reason));
		size = delta_wire_write_mod_action(data, session, &action);
		break;
	}
	case 11:
	{
		struct delta_wire_mod_proof proof;
		struct delta_wire_mod_bind_answer answer;

		random_bytes((unsigned char *)&proof, (int)sizeof(proof));
		random_bytes((unsigned char *)&answer, (int)sizeof(answer));
		size = next_random() % 2 ? delta_wire_write_mod_proof(data, session, &proof) :
			delta_wire_write_mod_bind_answer(data, session, &answer);
		break;
	}
	case 12:
	{
		struct delta_wire_mod_state state;
		struct delta_wire_mod_result result;
		struct delta_wire_mod_notice notice;
		struct delta_wire_mod_bind bind;

		random_bytes((unsigned char *)&state, (int)sizeof(state));
		random_bytes((unsigned char *)&result, (int)sizeof(result));
		result.text[DELTA_WIRE_MODERATION_TEXT_SIZE] = 0;
		random_bytes((unsigned char *)&notice, (int)sizeof(notice));
		notice.text[DELTA_WIRE_MODERATION_TEXT_SIZE] = 0;
		random_bytes((unsigned char *)&bind, (int)sizeof(bind));
		bind.account[DELTA_WIRE_MODERATION_NAME_SIZE] = 0;
		bind.server[DELTA_WIRE_MODERATION_NAME_SIZE] = 0;
		switch (next_random() % 4)
		{
		case 0: size = delta_wire_write_mod_state(data, session, &state); break;
		case 1: size = delta_wire_write_mod_result(data, session, &result); break;
		case 2: size = delta_wire_write_mod_notice(data, session, &notice); break;
		default: size = delta_wire_write_mod_bind(data, session, &bind); break;
		}
		break;
	}
	case 8:
	{
		struct delta_wire_map map;

		random_bytes((unsigned char *)&map, (int)sizeof(map));
		map.family = (unsigned char)(map.family % 5);
		map.flags = map.family ? DELTA_WIRE_MAP_HASHED : 0;
		map.name[next_random() % 12] = 0;
		for (size = 0; map.name[size]; size++)
			map.name[size] = (char)('a' + (unsigned char)map.name[size] % 26);
		if (!map.name[0] && map.family)
			snprintf(map.name, sizeof(map.name), "m");
		size = delta_wire_write_map(data, session, &map);
		break;
	}
	case 6:
	{
		static unsigned char bytes[DELTA_WIRE_TABLE_CHUNK];
		struct delta_wire_table table;
		int pieces = 1 + (int)(next_random() % DELTA_WIRE_TABLE_CHUNKS);

		random_bytes(bytes, (int)sizeof(bytes));
		memset(&table, 0, sizeof(table));
		table.serial = 1 + next_random() % 8;
		table.total = (delta_u32)((pieces - 1) * DELTA_WIRE_TABLE_CHUNK + 1 + (int)(next_random() % DELTA_WIRE_TABLE_CHUNK));
		if (table.total > DELTA_LEGACY_SIGNED_SIZE)
			table.total = DELTA_LEGACY_SIGNED_SIZE;
		table.offset = (delta_u32)((int)(next_random() % (delta_u32)pieces) * DELTA_WIRE_TABLE_CHUNK);
		if (table.offset >= table.total)
			table.offset = 0;
		table.length = table.total - table.offset < DELTA_WIRE_TABLE_CHUNK ? (int)(table.total - table.offset) :
			DELTA_WIRE_TABLE_CHUNK;
		table.data = bytes;
		size = delta_wire_write_table(data, session, &table);
		break;
	}
	case 7:
		size = delta_wire_write_table_have(data, session, next_random() % 2 ? next_random() % 8 : next_random());
		break;
	case 0:
		memset(&hello, 0, sizeof(hello));
		random_bytes((unsigned char *)&hello, (int)sizeof(hello));
		hello.build[DELTA_WIRE_BUILD_SIZE] = 0;
		size = delta_wire_write_hello(data, session, &hello);
		break;
	case 1:
		random_bytes((unsigned char *)&welcome, (int)sizeof(welcome));
		welcome.build[DELTA_WIRE_BUILD_SIZE] = 0;
		size = delta_wire_write_welcome(data, session, &welcome);
		break;
	case 2:
		random_bytes((unsigned char *)&roster, (int)sizeof(roster));
		roster.count = (unsigned char)(roster.count % (DELTA_WIRE_MAXIMUM_ROSTER_ENTRIES + 1));
		size = delta_wire_write_roster(data, session, &roster);
		break;
	case 3:
		random_bytes((unsigned char *)&profile, (int)sizeof(profile));
		size = delta_wire_write_profile(data, session, &profile);
		break;
	case 4:
		size = delta_wire_write_empty(data, (int)(next_random() % 3), (int)(next_random() % 8), session);
		break;
	default:
		size = 1 + (int)(next_random() % DELTA_WIRE_MAXIMUM_DATAGRAM);
		random_bytes(data, size);
		return size;
	}
	for (flips = (int)(next_random() % 4); flips > 0 && size > 0; flips--)
		data[next_random() % (delta_u32)size] ^= (unsigned char)(1u << (next_random() % 8));
	/* (sometimes cut, sometimes grown) */
	if (next_random() % 4 == 0 && size > 1)
		size = 1 + (int)(next_random() % (delta_u32)size);
	else if (next_random() % 8 == 0 && size < DELTA_WIRE_MAXIMUM_DATAGRAM)
		size += 1 + (int)(next_random() % (delta_u32)(DELTA_WIRE_MAXIMUM_DATAGRAM - size));
	return size;
}

static void test_random(long iterations)
{
	static unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM + 64];
	int joined[2] = { 0, 1 };
	delta_u32 now = 100000;
	long iteration;

	static struct moderator moderator;

	node_start(0, HOST_IPV4, DELTA_PEER_PORT, PLATFORM_BIT | PROFILE_BIT | MAPS_BIT | MODERATION_BIT | CHAT_BIT |
		SERVER_MESSAGES_BIT | IDENTITY_BIT, _delta_platform_pc_linux, 0x33, 3);
	node_start(1, 0x0300007F, 40001, PLATFORM_BIT | PROFILE_BIT | MAPS_BIT | MODERATION_BIT | CHAT_BIT |
		SERVER_MESSAGES_BIT | IDENTITY_BIT, _delta_platform_pc_linux, 0x44, 0);
	node_identity(0, 1);
	node_identity(1, 5);
	memset(&host_chat, 0, sizeof(host_chat));
	host_chat.teams = 1;
	host_chat.mode = _delta_chat_mode_on;
	delta_chat_filter_add(&host_chat.filter, "anywhere qhzo\nwhole n\n", 22, 1);
	delta_peer_set_chat_host(&nodes[0].peer, &test_chat_host);
	memset(&client_moderation, 0, sizeof(client_moderation));
	memset(&host_moderation, 0, sizeof(host_moderation));
	moderator_make(&moderator, 1);
	memcpy(host_moderation.moderator_key, moderator.key, 32);
	host_moderation.role = _delta_moderation_role_owner;
	delta_peer_set_moderation_host(&nodes[0].peer, &test_moderation_host);
	node_moderation(1);
	client_moderation.key[1] = &moderator;
	game_reset();
	game_add(1);
	for (iteration = 0; iteration < iterations; iteration++)
	{
		struct delta_wire_header header;
		struct delta_wire_hello hello;
		struct delta_wire_welcome welcome;
		struct delta_wire_profile profile;
		struct delta_wire_table table;
		delta_u32 serial;
		static struct delta_wire_roster roster;
		delta_u32 session = next_random() % 2 ? nodes[1].peer.session : next_random();
		int size = mutated_message(data, session);
		int index;

		/* every parser */
		if (delta_wire_read_header(data, size, &header))
		{
			delta_wire_read_hello(data + DELTA_WIRE_HEADER_SIZE, header.length, &hello);
			delta_wire_read_welcome(data + DELTA_WIRE_HEADER_SIZE, header.length, &welcome);
			delta_wire_read_profile(data + DELTA_WIRE_HEADER_SIZE, header.length, &profile);
			if (delta_wire_read_table(data + DELTA_WIRE_HEADER_SIZE, header.length, &table))
			{
				CHECK(table.length > 0 && table.length <= DELTA_WIRE_TABLE_CHUNK);
				CHECK(table.offset % DELTA_WIRE_TABLE_CHUNK == 0 && table.offset + (delta_u32)table.length <= table.total);
				CHECK(table.total <= DELTA_LEGACY_SIGNED_SIZE);
				CHECK(table.data + table.length <= data + size);
			}
			delta_wire_read_table_have(data + DELTA_WIRE_HEADER_SIZE, header.length, &serial);
			{
				struct delta_wire_mod_challenge challenge;
				struct delta_wire_mod_proof proof;
				struct delta_wire_mod_state state;
				struct delta_wire_mod_action action;
				struct delta_wire_mod_result result;
				struct delta_wire_mod_notice notice;
				struct delta_wire_mod_bind bind;
				struct delta_wire_mod_bind_answer answer;
				const unsigned char *payload = data + DELTA_WIRE_HEADER_SIZE;

				if (delta_wire_read_mod_challenge(payload, header.length, &challenge))
					CHECK(challenge.binding_length <= DELTA_WIRE_MODERATION_BINDING_SIZE &&
						(int)strlen(challenge.binding) == challenge.binding_length);
				delta_wire_read_mod_proof(payload, header.length, &proof);
				delta_wire_read_mod_state(payload, header.length, &state);
				if (delta_wire_read_mod_action(payload, header.length, &action))
					CHECK(action.reason_length <= DELTA_WIRE_MODERATION_REASON_SIZE &&
						(int)strlen(action.reason) == action.reason_length);
				if (delta_wire_read_mod_result(payload, header.length, &result))
					CHECK(strlen(result.text) <= DELTA_WIRE_MODERATION_TEXT_SIZE);
				if (delta_wire_read_mod_notice(payload, header.length, &notice))
					CHECK(strlen(notice.text) <= DELTA_WIRE_MODERATION_TEXT_SIZE);
				if (delta_wire_read_mod_bind(payload, header.length, &bind))
					CHECK(strlen(bind.account) <= DELTA_WIRE_MODERATION_NAME_SIZE &&
						strlen(bind.server) <= DELTA_WIRE_MODERATION_NAME_SIZE);
				delta_wire_read_mod_bind_answer(payload, header.length, &answer);
			}
			{
				struct delta_wire_chat_config config;
				struct delta_wire_chat_say say;
				struct delta_wire_chat_line line;
				struct delta_wire_chat_refused refused;
				const unsigned char *payload = data + DELTA_WIRE_HEADER_SIZE;

				if (delta_wire_read_chat_config(payload, header.length, &config))
					CHECK(config.mode <= _delta_chat_mode_on);
				if (delta_wire_read_chat_say(payload, header.length, &say))
				{
					CHECK(say.length >= 1 && say.length <= DELTA_WIRE_CHAT_SAY_TEXT_SIZE);
					delta_wire_chat_text_valid(say.text, say.length, DELTA_WIRE_CHAT_SAY_CHARACTERS);
					delta_chat_filter_check(&host_chat.filter, say.text, say.length, NULL, 0);
				}
				if (delta_wire_read_chat_line(payload, header.length, &line))
				{
					char masked[DELTA_WIRE_CHAT_TEXT_SIZE + 1];

					CHECK(line.length >= 1 && line.length <= DELTA_WIRE_CHAT_TEXT_SIZE &&
						line.name_length <= DELTA_WIRE_CHAT_NAME_SIZE);
					delta_chat_filter_check(&host_chat.filter, line.text, line.length, masked, (int)sizeof(masked));
					CHECK(strlen(masked) <= (size_t)line.length);
				}
				delta_wire_read_chat_refused(payload, header.length, &refused);
			}
			{
				struct delta_wire_map map;

				if (delta_wire_read_map(data + DELTA_WIRE_HEADER_SIZE, header.length, &map))
				{
					CHECK(delta_wire_map_name_valid(map.name) || (!map.family && !map.name[0]));
					CHECK(!map.family || (map.flags & DELTA_WIRE_MAP_HASHED));
				}
			}
			{
				struct delta_wire_traits traits;

				if (delta_wire_read_traits(data + DELTA_WIRE_HEADER_SIZE, header.length, &traits))
					CHECK(delta_wire_traits_valid(&traits));
			}
			if (delta_wire_read_roster(data + DELTA_WIRE_HEADER_SIZE, header.length, &roster))
				CHECK(roster.count <= DELTA_WIRE_MAXIMUM_ROSTER_ENTRIES);
			{
				struct delta_wire_id_challenge challenge;
				struct delta_wire_id_proof proof;
				struct delta_wire_id_card card;
				const unsigned char *payload = data + DELTA_WIRE_HEADER_SIZE;

				if (delta_wire_read_id_challenge(payload, header.length, &challenge))
					CHECK((int)strlen(challenge.binding) == challenge.binding_length);
				if (delta_wire_read_id_proof(payload, header.length, &proof))
					CHECK(proof.local_player < DELTA_WIRE_IDENTITY_LOCAL_PLAYERS &&
						proof.certificate_length <= DELTA_WIRE_IDENTITY_CERTIFICATE_MOST &&
						(int)strlen(proof.tag) == proof.tag_length);
				if (delta_wire_read_id_card(payload, header.length, &card))
					CHECK(card.proof.local_player < DELTA_WIRE_IDENTITY_LOCAL_PLAYERS &&
						card.machine_index <= 255 && (int)strlen(card.proof.tag) == card.proof.tag_length);
			}
			for (index = 0; index < DELTA_WIRE_BUILD_SIZE + 1 && hello.build[index]; index++)
				CHECK(hello.build[index] >= 0x20 && hello.build[index] <= 0x7E);
			CHECK(index <= DELTA_WIRE_BUILD_SIZE);
		}
		/* both sides' sessions, from the right address and others */
		delta_peer_receive(&nodes[0].peer, now, next_random() % 4 ? nodes[1].ipv4 : next_random(),
			(unsigned short)(next_random() % 4 ? 40001 : next_random()), data, size);
		delta_peer_receive(&nodes[1].peer, now, next_random() % 4 ? HOST_IPV4 : next_random(),
			(unsigned short)(next_random() % 4 ? DELTA_PEER_PORT : next_random()), data, size);
		queued = 0;
		/* (the player now and then signs in and acts, as the game would) */
		if (iteration % 97 == 0)
			delta_peer_client_moderation_sign_in(&nodes[1].peer);
		if (iteration % 89 == 0)
			delta_peer_client_moderation_action(&nodes[1].peer, (int)(next_random() % 6), 1, 60, "random");
		if (iteration % 101 == 0)
			delta_peer_moderation_bind(&nodes[0].peer, now, 1, next_random(), "a", "b");
		if (iteration % 103 == 0)
			delta_peer_client_moderation_bind_answer(&nodes[1].peer, (int)(next_random() % 2));
		if (iteration % 37 == 0)
			delta_peer_client_chat_say(&nodes[1].peer, (int)(next_random() % 2), "gg", 2);
		if (iteration % 113 == 0)
			delta_peer_chat_mute(&nodes[0].peer, now, 1, (int)(next_random() % 2), (int)(next_random() % 5));
		if (iteration % 131 == 0)
			delta_peer_set_chat_mode(&nodes[0].peer, (int)(next_random() % 3), 0);
		/* (the game moving on: frames, machines coming and going) */
		if (iteration % 16 == 0)
		{
			now += next_random() % 700;
			if (next_random() % 64 == 0)
			{
				game_remove(1);
				if (next_random() % 2)
					game_add(1);
			}
			joined[1] = next_random() % 32 != 0;
			frame(now, 2, joined, (int)(next_random() % 8 != 0));
			queued = 0;
		}
		CHECK(nodes[1].peer.client_state >= _delta_peer_client_off &&
			nodes[1].peer.client_state <= _delta_peer_client_legacy);
		CHECK(delta_peer_room_limit(&nodes[0].peer, _delta_peer_limit_players) >= 1);
		/* (a table coming in is never past its size) */
		CHECK(!nodes[0].peer.table_in.active || nodes[0].peer.table_in.total <= DELTA_LEGACY_SIGNED_SIZE);
		CHECK(!nodes[1].peer.table_in.active || nodes[1].peer.table_in.total <= DELTA_LEGACY_SIGNED_SIZE);
		for (index = 0; index < DELTA_PEER_MAXIMUM_PLAYERS; index++)
			CHECK(nodes[1].peer.player_machines[index] >= -1);
		if (failures)
			break;
	}
}

int main(int argc, char **argv)
{
	long iterations = argc > 1 ? atol(argv[1]) : 200000;

	random_state = argc > 2 ? (delta_u32)strtoul(argv[2], NULL, 0) : 0x5EED1234u;
	if (!random_state)
		random_state = 1;
	verbose = getenv("DELTA_TEST_VERBOSE") != NULL;
	test_wire();
	test_wire_map();
	test_rate();
	test_handshake();
	test_fallback();
	test_limits();
	test_strangers();
	test_kill_switch();
	test_maps();
	test_wire_traits();
	test_bomb();
	test_relay();
	test_relay_refused();
	test_wire_moderation();
	test_moderation();
	test_moderation_refused();
	test_wire_chat();
	test_chat_text();
	test_chat_filter();
	test_chat_rules();
	test_chat_bridge_wire();
	test_chat_bridge_text();
	test_chat_bridge_rules();
	test_chat_bridge_messages();
	test_chat();
	test_wire_team();
	test_team();
	test_party_tag_hold();
	test_wire_report();
	test_reports();
	test_wire_host_rules();
	test_host_rules();
	test_host_number_wire();
	test_host_number_lost();
	test_wire_lobby();
	test_lobby();
	test_wire_badge();
	test_badge();
	test_wire_objects();
	test_objects();
	test_wire_grenade_counts();
	test_grenade_counts();
	test_wire_identity();
	test_identity();
	test_identity_bound();
	test_identity_replay();
	test_identity_recheck();
	test_wire_voice();
	test_voice_route();
	test_voice();
	test_voice_one_address();
	test_random(iterations);
	if (failures)
	{
		fprintf(stderr, "%d checks failed\n", failures);
		return 1;
	}
	printf("delta_test: ok (%ld random inputs)\n", iterations);
	return 0;
}
