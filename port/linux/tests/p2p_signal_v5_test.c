/*
P2P_SIGNAL_V5_TEST.C

Tests of join signaling's version 5 (port/linux/src/p2p_signal_v5.c, and
p2p_signal.c included whole, as p2p_signal_fuzz.c does), with the real
sealing and keys (p2p_crypto.c, Monocypher's X25519) and no network: a
host, a joiner and a watcher that holds the invite, each its own copy of
the signaling's state, trading the MQTT publishes their brokers would carry
through one broker in memory, on a simulated clock
(tools/test_p2p_signal_v5.py builds and runs it).

    p2p_signal_v5_test units       the messages and keys alone: boxes that
                                   open only with their own key, altered or
                                   replayed ones that don't
    p2p_signal_v5_test joins       every pairing of a machine of version 5
                                   and one of 3 and 4 alone (version 5 off),
                                   and what the watcher reads of each
    p2p_signal_v5_test vectors     the spec's test vectors (hexadecimal)

Built with P2P_SIGNAL_NO_V5, "joins" plays the machines of 3 and 4 alone as
they were before version 5. Nothing prints an address: the machines'
addresses are documentation and private ranges, compared in memory only.
0 when every check held, 1 with why.
*/

#include "../src/p2p_signal.c"


#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/random.h>
#endif

/* ---------- the machines */

enum
{
	_machine_host,
	_machine_joiner,
	NUMBER_OF_MACHINES,
	MAXIMUM_QUEUED = 64,
	TICK = 100,
};

struct machine
{
	const char *name;
	unsigned char secret[P2P_KEY_SIZE];
	unsigned char public_key[P2P_KEY_SIZE];
	unsigned char identifier[P2P_IDENTIFIER_SIZE];
	struct p2p_candidate candidates[2];
	/* whether it speaks version 5 (p2p_signal_v5_allowed) */
	int v5;
	/* the sessions p2p_peer_offered was given, and the last one's */
	int offers;
	unsigned char secret_offered[P2P_SHA256_SIZE];
	struct p2p_candidate offered[P2P_MAXIMUM_CANDIDATES];
	int offered_count;
};

static struct machine machines[NUMBER_OF_MACHINES];
static int current = -1;
/* each machine's copy of the signaling (switched in and out) */
static __typeof__(signalling) states[NUMBER_OF_MACHINES];
static unsigned long clock_now = 5000000;
static int failures;

/* the publishes the broker carries, waiting to be heard */
static struct
{
	char topic[TOPIC_SIZE];
	unsigned char payload[MAXIMUM_MESSAGE_SIZE + P2P_SEAL_OVERHEAD];
	int size;
	int from;
} queued[MAXIMUM_QUEUED];
static int queued_count;
/* the broker drops version 5's messages (an attacker in the way) */
static int drop_v5;
static unsigned char invite_token[P2P_TOKEN_SIZE];

/* what the watcher read: messages opened, and of which versions */
static struct
{
	int opened;
	int versions[8];
	int saw_address;
	/* the latest PROOF of version 5, and a JOIN of 3 or 4, as sent */
	unsigned char proof[MAXIMUM_MESSAGE_SIZE + P2P_SEAL_OVERHEAD];
	int proof_size;
	char proof_topic[TOPIC_SIZE];
	unsigned char legacy_join[MAXIMUM_MESSAGE_SIZE];
	int legacy_join_size;
} watcher;

static void fail(const char *format, ...)
{
	va_list arguments;

	va_start(arguments, format);
	printf("FAIL: ");
	vprintf(format, arguments);
	printf("\n");
	va_end(arguments);
	failures++;
}

static void switch_to(int machine)
{
	if (current == machine)
		return;
	if (current >= 0)
		memcpy(&states[current], &signalling, sizeof(signalling));
	current = machine;
	memcpy(&signalling, &states[machine], sizeof(signalling));
}

/* ---------- what p2p.c and the platform give the signaling */

unsigned long p2p_now(void)
{
	return clock_now;
}

int fuzz_open_unused(const unsigned char *key, const unsigned char *sealed, int size, unsigned char *plaintext);

void posix_random_bytes(void *buffer, unsigned long size)
{
	unsigned char *bytes = buffer;

	while (size)
	{
		size_t take = size > 256 ? 256 : size;

		if (getentropy(bytes, take))
			abort();
		bytes += take;
		size -= take;
	}
}

void platform_log(const char *format, ...)
{
	(void)format;
}

int posix_socket_last_error(void)
{
	return WSAEWOULDBLOCK;
}

int posix_socket(int family, int type, int protocol)
{
	(void)family;
	(void)type;
	(void)protocol;
	return -1;
}

int posix_socket_close(int socket)
{
	(void)socket;
	return 0;
}

int posix_socket_connect(int socket, const void *address, int address_length)
{
	(void)socket;
	(void)address;
	(void)address_length;
	return -1;
}

/* a packet to the broker: a PUBLISH (QoS 0, MQTT 3.1.1) is queued for the
others; the rest (SUBSCRIBE, PINGREQ) is taken and dropped */
int posix_socket_send(int socket, const void *buffer, int length, int flags)
{
	const unsigned char *bytes = buffer;
	int remaining = 0, multiplier = 1, at = 1, topic_size;

	(void)socket;
	(void)flags;
	if (length < 2 || (bytes[0] & 0xF0) != 0x30)
		return length;
	while (at < length)
	{
		remaining += (bytes[at] & 127) * multiplier;
		multiplier *= 128;
		if (!(bytes[at++] & 128))
			break;
	}
	if (at + 2 > length || at + remaining != length)
	{
		fail("a publish of the wrong length");
		return length;
	}
	topic_size = bytes[at] << 8 | bytes[at + 1];
	at += 2;
	if (topic_size >= TOPIC_SIZE || at + topic_size > length || queued_count == MAXIMUM_QUEUED)
		return length;
	memcpy(queued[queued_count].topic, bytes + at, (size_t)topic_size);
	queued[queued_count].topic[topic_size] = 0;
	at += topic_size;
	queued[queued_count].size = length - at;
	memcpy(queued[queued_count].payload, bytes + at, (size_t)(length - at));
	queued[queued_count].from = current;
	queued_count++;
	return length;
}

int posix_socket_recv(int socket, void *buffer, int length, int flags)
{
	(void)socket;
	(void)buffer;
	(void)length;
	(void)flags;
	return -1;
}

int posix_socket_set_nonblocking(int socket, int nonblocking)
{
	(void)socket;
	(void)nonblocking;
	return 0;
}

char *config_file_read(const char *path, size_t *size)
{
	(void)path;
	(void)size;
	return NULL;
}

const char *config_string(const char *name)
{
	(void)name;
	return "";
}

void config_folder(char *path, size_t size)
{
	(void)size;
	path[0] = 0;
}

void p2p_hex(const unsigned char *bytes, int size, char *text)
{
	static const char digits[] = "0123456789abcdef";
	int index;

	for (index = 0; index < size; index++)
	{
		text[2 * index] = digits[bytes[index] >> 4];
		text[2 * index + 1] = digits[bytes[index] & 15];
	}
	text[2 * size] = 0;
}

void p2p_key_hash(const unsigned char *public_key, unsigned char *hash)
{
	unsigned char digest[P2P_SHA256_SIZE];

	p2p_sha256(public_key, P2P_KEY_SIZE, digest);
	memcpy(hash, digest, P2P_KEY_HASH_SIZE);
}

void p2p_identifier_from_hash(const unsigned char *hash, unsigned char *identifier)
{
	memcpy(identifier, hash, P2P_IDENTIFIER_SIZE);
	identifier[0] = (unsigned char)((identifier[0] & 0xFC) | 0x02);
}

void p2p_identifier_for(const unsigned char *public_key, unsigned char *identifier)
{
	unsigned char hash[P2P_KEY_HASH_SIZE];

	p2p_key_hash(public_key, hash);
	p2p_identifier_from_hash(hash, identifier);
}

const unsigned char *p2p_identifier(void)
{
	return machines[current].identifier;
}

const unsigned char *p2p_public_key(void)
{
	return machines[current].public_key;
}

int p2p_shared_secret(const unsigned char *public_key, unsigned char *shared)
{
	static const unsigned char zero[P2P_KEY_SIZE];

	p2p_x25519(shared, machines[current].secret, public_key);
	return !p2p_equal(shared, zero, P2P_KEY_SIZE);
}

int p2p_local_candidates(struct p2p_candidate *candidates, int maximum_count, const struct p2p_candidate *peer,
	int peer_count)
{
	int index;

	(void)peer;
	(void)peer_count;

	for (index = 0; index < 2 && index < maximum_count; index++)
		candidates[index] = machines[current].candidates[index];
	return index;
}

int p2p_peer_offered(const unsigned char *identifier, const unsigned char *secret,
	const struct p2p_candidate *candidates, int count, int is_host)
{
	struct machine *machine = &machines[current];

	(void)identifier;
	(void)is_host;
	/* (one session with the other machine: a second is turned away) */
	if (machine->offers && memcmp(machine->secret_offered, secret, P2P_SHA256_SIZE))
		return 0;
	machine->offers++;
	memcpy(machine->secret_offered, secret, P2P_SHA256_SIZE);
	memcpy(machine->offered, candidates, sizeof(*candidates) * (size_t)count);
	machine->offered_count = count;
	return 1;
}

int p2p_peer_turned_away(const unsigned char *identifier, int is_host)
{
	(void)identifier;
	(void)is_host;
	return 0;
}

int p2p_peer_reoffered(const unsigned char *identifier, const unsigned char *secret,
	const struct p2p_candidate *candidates, int count)
{
	(void)identifier;
	(void)candidates;
	(void)count;
	return machines[current].offers && !memcmp(machines[current].secret_offered, secret, P2P_SHA256_SIZE);
}

int p2p_signal_v5_allowed(void)
{
	return machines[current].v5;
}

unsigned long p2p_resolve(const char *host)
{
	(void)host;
	return 0;
}

int p2p_probe_request_heard(const unsigned char *message, int size, unsigned char *answer, unsigned char *reply)
{
	(void)message;
	(void)size;
	(void)answer;
	(void)reply;
	return 0;
}

int p2p_probe_asking_tokens(unsigned char (*tokens)[P2P_TOKEN_SIZE], int maximum)
{
	(void)tokens;
	(void)maximum;
	return 0;
}

void p2p_probe_answer_heard(const unsigned char *token, const unsigned char *message, int size)
{
	(void)token;
	(void)message;
	(void)size;
}

void p2p_lobby_slot_heard(const char *hash_text, const unsigned char *payload, int size, int retained)
{
	(void)hash_text;
	(void)payload;
	(void)size;
	(void)retained;
}

void p2p_lobby_query_heard(void)
{
}

void p2p_lobby_slot_topic(const unsigned char *key_hash, char *topic, int size)
{
	(void)key_hash;
	snprintf(topic, (size_t)size, "lobby");
}

/* ---------- the run */

static unsigned long address_of(int a, int b, int c, int d)
{
	unsigned char bytes[4] = { (unsigned char)a, (unsigned char)b, (unsigned char)c, (unsigned char)d };
	unsigned int address;

	memcpy(&address, bytes, 4);
	return address;
}

static unsigned short port_of(int port)
{
	return network_short((unsigned short)port);
}

static void make_machine(int index, const char *name, int v5)
{
	struct machine *machine = &machines[index];

	memset(machine, 0, sizeof(*machine));
	machine->name = name;
	machine->v5 = v5;
	posix_random_bytes(machine->secret, P2P_KEY_SIZE);
	p2p_x25519(machine->public_key, machine->secret, NULL);
	p2p_identifier_for(machine->public_key, machine->identifier);
	/* (documentation and private ranges: never a real machine's) */
	if (index == _machine_host)
	{
		machine->candidates[0].address = address_of(198, 51, 100, 7);
		machine->candidates[1].address = address_of(10, 1, 2, 3);
		machine->candidates[0].port = machine->candidates[1].port = port_of(5150);
	}
	else
	{
		machine->candidates[0].address = address_of(203, 0, 113, 9);
		machine->candidates[1].address = address_of(192, 168, 77, 5);
		machine->candidates[0].port = machine->candidates[1].port = port_of(6000);
	}
}

/* a fresh copy of the signaling for each machine, its one broker ready */
static void reset(void)
{
	int index;

	memset(&signalling, 0, sizeof(signalling));
	memset(states, 0, sizeof(states));
	current = -1;
	queued_count = 0;
	drop_v5 = 0;
	memset(&watcher, 0, sizeof(watcher));
	for (index = 0; index < NUMBER_OF_MACHINES; index++)
	{
		struct broker *broker = &states[index].brokers[0];

		states[index].started = 1;
		states[index].broker_count = 1;
		snprintf(broker->host, sizeof(broker->host), "broker.example.org");
		broker->socket = 100 + index;
		broker->state = _broker_ready;
		broker->protocol = 4;
		broker->keep_alive = KEEP_ALIVE_SECONDS;
		broker->receive_maximum = 16;
		broker->publish_tokens = PUBLISH_BURST;
		broker->publish_time = clock_now;
		broker->heard_time = clock_now;
		broker->ready_time = clock_now;
		broker->sent_time = clock_now;
		states[index].key_work.left = MAXIMUM_KEY_WORK;
		states[index].unproven_answers.left = MAXIMUM_UNPROVEN_ANSWERS;
		states[index].key_work.time = states[index].unproven_answers.time = clock_now;
	}
	posix_random_bytes(invite_token, sizeof(invite_token));
}

/* whether a message's bytes hold a machine's address (4 bytes) anywhere */
static int holds_address(const unsigned char *bytes, int size)
{
	int machine, candidate, at;

	for (machine = 0; machine < NUMBER_OF_MACHINES; machine++)
	{
		for (candidate = 0; candidate < 2; candidate++)
		{
			unsigned int address = (unsigned int)machines[machine].candidates[candidate].address;

			for (at = 0; at + 4 <= size; at++)
			{
				if (!memcmp(bytes + at, &address, 4))
					return 1;
			}
		}
	}
	return 0;
}

/* the watcher: holds the invite's token (so its seal key), reads every
publish on the broker */
static void watch(const char *topic, const unsigned char *payload, int size)
{
	unsigned char key[P2P_SHA256_SIZE];
	unsigned char message[MAXIMUM_MESSAGE_SIZE];
	int message_size;

	derive(invite_token, "seal", NULL, key);
	message_size = p2p_open(key, payload, size, message);
	if (message_size < 2)
		return;
	watcher.opened++;
	if (message[1] < 8)
		watcher.versions[message[1]]++;
	if (holds_address(message, message_size))
		watcher.saw_address = 1;
	if (message[0] == 'J' && message[1] == MESSAGE_VERSION_SEALED && message_size == P2P_V5_BOXED_SIZE)
	{
		memcpy(watcher.proof, payload, (size_t)size);
		watcher.proof_size = size;
		snprintf(watcher.proof_topic, sizeof(watcher.proof_topic), "%s", topic);
	}
	if (message[0] == 'J' && message[1] != MESSAGE_VERSION_SEALED && !watcher.legacy_join_size)
	{
		memcpy(watcher.legacy_join, message, (size_t)message_size);
		watcher.legacy_join_size = message_size;
	}
}

static void deliver(void)
{
	int index, machine;

	for (index = 0; index < queued_count; index++)
	{
		watch(queued[index].topic, queued[index].payload, queued[index].size);
		if (drop_v5)
		{
			unsigned char key[P2P_SHA256_SIZE];
			unsigned char message[MAXIMUM_MESSAGE_SIZE];

			derive(invite_token, "seal", NULL, key);
			if (p2p_open(key, queued[index].payload, queued[index].size, message) >= 2 &&
				message[1] == MESSAGE_VERSION_SEALED)
			{
				continue;
			}
		}
		for (machine = 0; machine < NUMBER_OF_MACHINES; machine++)
		{
			if (machine == queued[index].from)
				continue;
			switch_to(machine);
			publish_received(&signalling.brokers[0], queued[index].topic, queued[index].payload,
				queued[index].size, 0);
		}
	}
	queued_count = 0;
}

/* the watcher, sending: a HELLO in the key and nonce of the legacy JOIN it
read (it can't prove it, but must not keep that joiner out) */
static void watcher_hello_as_joiner(void)
{
	unsigned char key[P2P_SHA256_SIZE];
	unsigned char hello[P2P_V5_HELLO_SIZE];
	unsigned char host_hash[P2P_KEY_HASH_SIZE];
	unsigned char host[P2P_IDENTIFIER_SIZE];

	if (!watcher.legacy_join_size || queued_count == MAXIMUM_QUEUED)
		return;
	p2p_v5_put_hello(hello, watcher.legacy_join + 2, watcher.legacy_join + 2 + P2P_KEY_SIZE);
	derive(invite_token, "seal", NULL, key);
	p2p_key_hash(machines[_machine_host].public_key, host_hash);
	p2p_identifier_from_hash(host_hash, host);
	make_topic(invite_token, "host", host, queued[queued_count].topic);
	queued[queued_count].size = p2p_seal(key, hello, sizeof(hello), queued[queued_count].payload);
	queued[queued_count].from = -1;
	queued_count++;
}

struct join_case
{
	const char *name;
	int host_v5, joiner_v5;
	/* what the joiner knows of the host (p2p_signal_note_host) */
	int known;
	int drop_v5;
	int watcher_hellos;
	/* what must come of it: joined, and in which version (0 any), whether
	the watcher may read an address, whether a JOIN of 3 or 4 may be sent,
	and the latest it may take, milliseconds */
	int joins;
	int version;
	int leaks;
	int legacy_sent;
	unsigned long within;
};

static void run_join(const struct join_case *test)
{
	unsigned char host_hash[P2P_KEY_HASH_SIZE];
	unsigned long start;
	int joined = 0;
	unsigned long joined_after = 0;

	reset();
	make_machine(_machine_host, "host", test->host_v5);
	make_machine(_machine_joiner, "joiner", test->joiner_v5);
	switch_to(_machine_host);
	p2p_signal_host(invite_token);
	switch_to(_machine_joiner);
	p2p_key_hash(machines[_machine_host].public_key, host_hash);
	if (test->known)
		p2p_signal_note_host(host_hash, test->known);
	drop_v5 = test->drop_v5;
	start = clock_now;
	p2p_signal_join(host_hash, invite_token);
	while (clock_now - start < 30000)
	{
		int machine;

		deliver();
		if (test->watcher_hellos && !(clock_now / TICK % 5))
			watcher_hello_as_joiner();
		clock_now += TICK;
		for (machine = 0; machine < NUMBER_OF_MACHINES; machine++)
		{
			switch_to(machine);
			signalling.brokers[0].heard_time = clock_now;
			p2p_signal_update(NULL, 0, NULL, 0);
		}
		if (!joined && machines[_machine_host].offers && machines[_machine_joiner].offers)
		{
			joined = 1;
			joined_after = clock_now - start;
		}
	}
	switch_to(_machine_joiner);
	if (joined != test->joins)
	{
		fail("%s: %s", test->name, test->joins ? "did not join" : "joined");
		return;
	}
	if (test->leaks != watcher.saw_address)
		fail("%s: the watcher %s an address", test->name, watcher.saw_address ? "read" : "did not read");
	if (!test->legacy_sent && (watcher.versions[MESSAGE_VERSION_ADDRESSES] || watcher.versions[MESSAGE_VERSION_WEBRTC]))
		fail("%s: a message of version 3 or 4 was sent", test->name);
	if (!joined)
		return;
	if (joined_after > test->within)
		fail("%s: joined after %lu ms (at most %lu)", test->name, joined_after, test->within);
	if (test->version && signalling.join_version != test->version)
		fail("%s: joined in version %d, not %d", test->name, signalling.join_version, test->version);
	/* both have the same session, and each the other's addresses */
	if (memcmp(machines[_machine_host].secret_offered, machines[_machine_joiner].secret_offered, P2P_SHA256_SIZE))
		fail("%s: the two sessions' secrets differ", test->name);
	if (machines[_machine_host].offered_count != 2 || machines[_machine_joiner].offered_count != 2 ||
		memcmp(machines[_machine_host].offered, machines[_machine_joiner].candidates, sizeof(machines[0].candidates)) ||
		memcmp(machines[_machine_joiner].offered, machines[_machine_host].candidates, sizeof(machines[0].candidates)))
	{
		fail("%s: the addresses offered are not the other's", test->name);
	}
	printf("%s: joined in version %d after %lu ms\n", test->name, signalling.join_version, joined_after);
}

/* a PROOF sent again after the join (by anyone who saw it) makes no new
session */
static void run_replay(void)
{
	static const struct join_case test = { "v5 host, v5 joiner (replay)", 1, 1, 0, 0, 0, 1, 5, 0, 0, 3000 };
	int host_offers, index;

	run_join(&test);
	if (!watcher.proof_size)
	{
		fail("replay: no PROOF was seen");
		return;
	}
	switch_to(_machine_joiner);
	p2p_signal_stop_joining();
	host_offers = machines[_machine_host].offers;
	/* (the host's request memory: a new session from it would need a new
	p2p_peer_offered; the stub turns away another secret, so count calls) */
	for (index = 0; index < 3; index++)
	{
		clock_now += 70000;
		switch_to(_machine_host);
		publish_received(&signalling.brokers[0], watcher.proof_topic, watcher.proof, watcher.proof_size, 0);
	}
	if (machines[_machine_host].offers != host_offers)
		fail("replay: a PROOF sent again made a session");
}

static int joins(void)
{
#ifndef P2P_SIGNAL_NO_V5
	static const struct join_case cases[] =
	{
		/* name, host 5, joiner 5, known, drop 5, watcher's HELLOs, joins, version, leaks, legacy, within */
		{ "v5 host, v5 joiner, nothing known", 1, 1, 0, 0, 0, 1, 5, 0, 0, 1000 },
		{ "v5 host, v5 joiner, listed", 1, 1, 1, 0, 0, 1, 5, 0, 0, 1000 },
		{ "v5 host, v5 joiner, listed without (stale list)", 1, 1, -1, 0, 0, 1, 0, 1, 1, 1000 },
		{ "v4 host, v5 joiner, nothing known", 0, 1, 0, 0, 0, 1, 0, 1, 1, 5000 },
		{ "v4 host, v5 joiner, listed without", 0, 1, -1, 0, 0, 1, 0, 1, 1, 1000 },
		{ "v5 host, v4 joiner", 1, 0, 0, 0, 0, 1, 0, 1, 1, 1000 },
		{ "v4 host, v4 joiner", 0, 0, 0, 0, 0, 1, 0, 1, 1, 1000 },
		{ "v5 host, v4 joiner, HELLOs in its key", 1, 0, 0, 0, 1, 1, 0, 1, 1, 5000 },
		{ "v5 host, v5 joiner, listed, 5 dropped", 1, 1, 1, 1, 0, 0, 0, 0, 0, 0 },
		{ "v5 host, v5 joiner, nothing known, 5 dropped", 1, 1, 0, 1, 0, 1, 0, 1, 1, 5000 },
	};
#else
	static const struct join_case cases[] =
	{
		{ "v4 host, v4 joiner (built without 5)", 0, 0, 0, 0, 0, 1, 0, 1, 1, 1000 },
		{ "v4 host, v4 joiner, 5 on (built without 5)", 1, 1, 1, 0, 0, 1, 0, 1, 1, 1000 },
	};
#endif
	size_t index;

	for (index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
		run_join(&cases[index]);
#ifndef P2P_SIGNAL_NO_V5
	run_replay();
#endif
	return failures;
}

/* ---------- the messages and keys alone */

#ifndef P2P_SIGNAL_NO_V5
static void hex_line(const char *name, const unsigned char *bytes, int size)
{
	char text[2 * 256 + 1];

	p2p_hex(bytes, size, text);
	printf("%-12s %s\n", name, text);
}

struct fixed
{
	unsigned char joiner_secret[32], host_secret[32], joiner_public[32], host_public[32];
	unsigned char token[16], nonce[8], host_nonce[8], box_nonce[12], base[32];
	struct p2p_candidate candidates[2];
	struct p2p_v5_keys keys;
};

static void make_fixed(struct fixed *fixed)
{
	unsigned char shared[32];
	unsigned char data[6 + 64];
	int index;

	for (index = 0; index < 32; index++)
	{
		fixed->joiner_secret[index] = (unsigned char)(0x10 + index);
		fixed->host_secret[index] = (unsigned char)(0x80 + index);
	}
	for (index = 0; index < 16; index++)
		fixed->token[index] = (unsigned char)(0xA0 + index);
	for (index = 0; index < 8; index++)
	{
		fixed->nonce[index] = (unsigned char)(0x01 + index);
		fixed->host_nonce[index] = (unsigned char)(0xF0 + index);
	}
	for (index = 0; index < 12; index++)
		fixed->box_nonce[index] = (unsigned char)(0x40 + index);
	p2p_x25519(fixed->joiner_public, fixed->joiner_secret, NULL);
	p2p_x25519(fixed->host_public, fixed->host_secret, NULL);
	p2p_x25519(shared, fixed->joiner_secret, fixed->host_public);
	memcpy(data, "hceu/2", 6);
	memcpy(data + 6, fixed->joiner_public, 32);
	memcpy(data + 38, fixed->host_public, 32);
	p2p_hmac_sha256(shared, 32, data, sizeof(data), fixed->base);
	fixed->candidates[0].address = address_of(192, 0, 2, 1);
	fixed->candidates[0].port = port_of(5150);
	fixed->candidates[1].address = address_of(192, 0, 2, 2);
	fixed->candidates[1].port = port_of(2302);
	p2p_v5_keys(fixed->base, fixed->token, fixed->joiner_public, fixed->host_public, fixed->nonce,
		fixed->host_nonce, &fixed->keys);
}

static int vectors(void)
{
	struct fixed fixed;
	unsigned char message[P2P_V5_BOXED_SIZE];

	make_fixed(&fixed);
	hex_line("joiner_sk", fixed.joiner_secret, 32);
	hex_line("joiner_pk", fixed.joiner_public, 32);
	hex_line("host_sk", fixed.host_secret, 32);
	hex_line("host_pk", fixed.host_public, 32);
	hex_line("token", fixed.token, 16);
	hex_line("nonce", fixed.nonce, 8);
	hex_line("host_nonce", fixed.host_nonce, 8);
	hex_line("box_nonce", fixed.box_nonce, 12);
	hex_line("B", fixed.base, 32);
	hex_line("k_accept", fixed.keys.accept, 32);
	hex_line("k_proof", fixed.keys.proof, 32);
	hex_line("session", fixed.keys.session, 32);
	p2p_v5_put_hello(message, fixed.joiner_public, fixed.nonce);
	hex_line("HELLO", message, P2P_V5_HELLO_SIZE);
	p2p_v5_put_boxed(message, 1, fixed.host_public, fixed.nonce, fixed.host_nonce, fixed.keys.accept,
		fixed.box_nonce, fixed.candidates, 2);
	hex_line("ACCEPT", message, P2P_V5_BOXED_SIZE);
	p2p_v5_put_boxed(message, 0, fixed.joiner_public, fixed.nonce, fixed.host_nonce, fixed.keys.proof,
		fixed.box_nonce, fixed.candidates, 1);
	hex_line("PROOF", message, P2P_V5_BOXED_SIZE);
	return 0;
}

static void check(int condition, const char *what)
{
	if (!condition)
		fail("%s", what);
}

static int units(void)
{
	struct fixed fixed;
	struct p2p_v5_keys other;
	struct p2p_candidate candidates[P2P_MAXIMUM_CANDIDATES];
	unsigned char message[P2P_V5_BOXED_SIZE], altered[P2P_V5_BOXED_SIZE];
	unsigned char token[P2P_TOKEN_SIZE];
	const unsigned char *key, *nonce, *host_nonce;
	int count, at, bit;

	make_fixed(&fixed);
	check(P2P_V5_HELLO_SIZE == 43 && P2P_V5_HEADER_SIZE == 51 && P2P_V5_BOXED_SIZE == 104, "the sizes");
	p2p_v5_put_hello(message, fixed.joiner_public, fixed.nonce);
	check(p2p_v5_get_hello(message, P2P_V5_HELLO_SIZE, &key, &nonce) && key == message + 3, "a HELLO reads");
	check(!p2p_v5_get_hello(message, P2P_V5_HELLO_SIZE + 1, &key, &nonce), "a HELLO of another size");
	check(!holds_address(message, P2P_V5_HELLO_SIZE), "a HELLO holds no address");
	message[2] = 1;
	check(!p2p_v5_get_hello(message, P2P_V5_HELLO_SIZE, &key, &nonce), "a HELLO of another kind");

	p2p_v5_put_boxed(message, 1, fixed.host_public, fixed.nonce, fixed.host_nonce, fixed.keys.accept,
		fixed.box_nonce, fixed.candidates, 2);
	check(!holds_address(message, P2P_V5_BOXED_SIZE), "an ACCEPT shows no address");
	check(p2p_v5_get_boxed(message, P2P_V5_BOXED_SIZE, 1, &key, &nonce, &host_nonce), "an ACCEPT reads");
	check(!p2p_v5_get_boxed(message, P2P_V5_BOXED_SIZE, 0, &key, &nonce, &host_nonce), "an ACCEPT is no PROOF");
	check(p2p_v5_open_boxed(message, fixed.keys.accept, candidates, &count) && count == 2 &&
		!memcmp(candidates, fixed.candidates, sizeof(fixed.candidates)), "an ACCEPT opens with its key");
	check(!p2p_v5_open_boxed(message, fixed.keys.proof, candidates, &count), "an ACCEPT with the proof key");
	/* every bit altered, anywhere: never opens */
	for (at = 0; at < P2P_V5_BOXED_SIZE; at++)
	{
		for (bit = 0; bit < 8; bit++)
		{
			memcpy(altered, message, sizeof(message));
			altered[at] ^= (unsigned char)(1 << bit);
			if (p2p_v5_open_boxed(altered, fixed.keys.accept, candidates, &count))
			{
				fail("an ACCEPT altered at byte %d opened", at);
				at = P2P_V5_BOXED_SIZE;
				break;
			}
		}
	}
	/* another invite's token, another request's nonces, the keys swapped:
	never the same keys */
	memcpy(token, fixed.token, sizeof(token));
	token[0] ^= 1;
	p2p_v5_keys(fixed.base, token, fixed.joiner_public, fixed.host_public, fixed.nonce, fixed.host_nonce, &other);
	check(!p2p_v5_open_boxed(message, other.accept, candidates, &count), "another invite's key opens");
	p2p_v5_keys(fixed.base, fixed.token, fixed.joiner_public, fixed.host_public, fixed.host_nonce, fixed.nonce,
		&other);
	check(!p2p_v5_open_boxed(message, other.accept, candidates, &count), "the nonces swapped open");
	p2p_v5_keys(fixed.base, fixed.token, fixed.host_public, fixed.joiner_public, fixed.nonce, fixed.host_nonce,
		&other);
	check(!p2p_v5_open_boxed(message, other.accept, candidates, &count), "the keys swapped open");
	check(memcmp(fixed.keys.accept, fixed.keys.proof, 32) && memcmp(fixed.keys.proof, fixed.keys.session, 32),
		"the three keys differ");

	/* a PROOF: its own key alone; four addresses at most, and a box always
	the same size */
	p2p_v5_put_boxed(message, 0, fixed.joiner_public, fixed.nonce, fixed.host_nonce, fixed.keys.proof,
		fixed.box_nonce, fixed.candidates, 0);
	check(p2p_v5_get_boxed(message, P2P_V5_BOXED_SIZE, 0, &key, &nonce, &host_nonce) &&
		p2p_v5_open_boxed(message, fixed.keys.proof, candidates, &count) && count == 0, "a PROOF of none");
	check(!p2p_v5_open_boxed(message, fixed.keys.accept, candidates, &count), "a PROOF with the accept key");
	/* (a box claiming five: made by hand, rightly sealed, refused) */
	{
		unsigned char plaintext[P2P_V5_BOX_PLAINTEXT_SIZE] = { 5 };

		p2p_aead_seal(fixed.keys.proof, message + P2P_V5_HEADER_SIZE, message, P2P_V5_HEADER_SIZE, plaintext,
			sizeof(plaintext), message + P2P_V5_HEADER_SIZE + P2P_V5_BOX_NONCE_SIZE);
		check(!p2p_v5_open_boxed(message, fixed.keys.proof, candidates, &count), "a box of five addresses");
	}
	if (!failures)
		printf("units: ok\n");
	return failures;
}
#endif

int main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "joins";

	setvbuf(stdout, NULL, _IONBF, 0);
#ifndef P2P_SIGNAL_NO_V5
	if (!strcmp(mode, "vectors"))
		return vectors();
	if (!strcmp(mode, "units"))
		return units() ? 1 : 0;
#endif
	if (!strcmp(mode, "joins"))
	{
		if (joins())
			return 1;
		printf("joins: ok\n");
		return 0;
	}
	printf("usage: p2p_signal_v5_test units|joins|vectors\n");
	return 1;
}
