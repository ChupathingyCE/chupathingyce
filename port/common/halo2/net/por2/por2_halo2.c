/*
POR2_HALO2.C

Kirk's "por2" wire (por2_halo2.h): the header, the title address, secure
addresses, connections, probes, hellos and closes, over the platform's
sockets.

From Kirk's PC port of Halo 2 (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later, by Kirk): K/port/online/online_host.h,
online_sockets.cpp, online_machines.cpp, online_probes.cpp, online_native.h
and docs/how_it_works.md. Written anew in C: the bytes on the wire, the
rules a receiver keeps and the timings are his; the code and its tables
are ours, and smaller (one card, no base chosen by itself, no worse-link
settings). Each part cites where it comes from.

SPDX-FileCopyrightText: 2026 kirklandsig (halo2-decompiled), the por2 protocol
SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "por2_halo2.h"
#include "../network_transport_halo2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the platform's sockets (port/linux/src/posix.h), as network_transport_halo2.c uses them */
int posix_socket_last_error(void);
int posix_socket(int family, int type, int protocol);
int posix_socket_close(int socket);
int posix_socket_bind(int socket, const void *address, int address_length);
int posix_socket_sendto(int socket, const void *buffer, int length, int flags, const void *address, int address_length);
int posix_socket_recvfrom(int socket, void *buffer, int length, int flags, void *address, int *address_length);
int posix_socket_set_nonblocking(int socket, int nonblocking);
int posix_socket_setsockopt(int socket, int level, int name, const void *value, int length);
void platform_log(char const *format, ...);
unsigned long system_milliseconds(void);
void posix_random_bytes(void *buffer, unsigned long size);

enum
{
	SOCKET_FAMILY_INET = 2,
	SOCKET_TYPE_DATAGRAM = 2,
	SOCKET_PROTOCOL_UDP = 17,
	WINSOCK_SOL_SOCKET = 0xFFFF,
	WINSOCK_SO_BROADCAST = 0x0020,
	WINSOCK_WOULD_BLOCK = 10035,
	WINSOCK_CONNECTION_RESET = 10054,
	WINSOCK_HOST_UNREACHABLE = 10065,
	SOCKET_ADDRESS_LENGTH = 16,

	/* K online_host.h struct port_net_frame: the offsets of its fields */
	FRAME_MAGIC = 0,
	FRAME_KIND = 4,
	FRAME_AGAIN = 5,
	FRAME_SEQUENCE = 6,  /* low byte first, 1 to 65535 then 1; only in a frame with a key */
	FRAME_NUMBER = 8,    /* the number of a datagram sent more than one way */
	FRAME_FOR_WHOM = 12, /* the mark of the machine it is for; 0 for everybody */
	FRAME_SENDER = 16,   /* the sender's title address, 0x24 bytes */
	FRAME_KEY_ID = 52,   /* the key id of a secure datagram, probe, reply or close */
	MAGIC_ANY = 3,       /* K PORT_NET_MAGIC_ANY: the bytes every header version has had */

	/* K online_machines.cpp, online_native.h: the title address's fields */
	ADDRESS_HOST = 0,      /* ina */
	ADDRESS_BASE = 8,      /* wPortOnline: the port base, high byte first */
	ADDRESS_NAME = 0xA,    /* abEnet: the machine's name */
	ADDRESS_OTHERS = 0x10, /* abOnline: up to four other cards' addresses (none here) */
	ADDRESS_RUN = 0x20,    /* K port_run_place: the mark of this run, in a header without a key */
	ADDRESS_COPY_SIZE = 8, /* the base and the name: what tells one copy from every other */
	NAME_SIZE = 6,
	OTHERS_COUNT = 4,

	/* K online_probes.cpp: a probe's and a reply's body */
	PROBE_TARGET = 4,
	PROBE_INDEX = 5,
	PROBE_DATA_FLAG = 6,
	PROBE_SIZE = 8,
	REPLY_RATE = 8,
	REPLY_LENGTH = 12,
	REPLY_SIZE = 14,
	CONNECTION_TARGET = 0xFF, /* K port_connection_target: a probe that opens a connection */
	HELLO_ASKS = 0,
	HELLO_ANSWERS = 1,

	/* the tables (K online_machines.cpp: 8 keys, 40 peers, as the game asks) */
	KEY_COUNT = 8,
	ASSOCIATION_COUNT = 40,
	NEIGHBOR_COUNT = 32,
	BROADCAST_COUNT = 8,
	LINK_BASE_COUNT = 16,
	SEEN_COUNT = 256,
	MAXIMUM_DATAGRAM = 0x1000,
};

/* K online_machines.cpp, online_probes.cpp: the timings, in milliseconds */
#define CONNECTION_TIMEOUT 130000U /* port_connection_timeout: an open channel that went quiet */
#define FIRST_ANSWER 10000U        /* port_first_answer: a connection's first answer */
#define CONNECTION_RETRY 250U      /* port_connection_retry */
#define CONNECTION_KEEPALIVE 30000U /* port_connection_keepalive */
#define WAY_FRESH 3000U            /* port_way_fresh: send to where the peer was last heard */
#define ASSOCIATION_PARTING 2000U  /* port_association_parting: a released peer's address kept */
#define MARK_TIME 3000U            /* port_mark_time: the send order remembered */
#define NEIGHBOR_TIME 600000U      /* port_neighbor_time: a copy heard gets broadcasts */
#define HELLO_TIME 5000U           /* port_hello_time */

#define LOOPBACK_ADDRESS 0x7F000001U
#define BROADCAST_ADDRESS 0xFFFFFFFFU

static unsigned char const frame_magic[4] = { 'p', 'o', 'r', '2' };

struct send_mark
{
	unsigned number;
	uint32_t time;
};

struct key
{
	int uses;
	unsigned char kid[POR2_HALO2_KEY_ID_SIZE];
};

/* K online_machines.cpp port_association: a peer, its secure address and
the key last used with it */
struct association
{
	uint32_t secure; /* 0x00xxxxxx, host byte order; 0: a free place */
	unsigned char address[POR2_HALO2_ADDRESS_SIZE];
	unsigned char kid[POR2_HALO2_KEY_ID_SIZE];
	uint32_t keys; /* the key places it was used under */
	int status;
	int asked;
	int heard;
	uint32_t source; /* where its last secure datagram came from */
	uint32_t heard_time, used_time, contact_time, probe_time;
	uint32_t probe_id;
	struct send_mark last_message, last_close;
};

struct parting
{
	uint32_t secure;
	uint32_t time;
	unsigned char address[POR2_HALO2_ADDRESS_SIZE];
	unsigned char kid[POR2_HALO2_KEY_ID_SIZE];
};

/* K port_neighbor: a copy heard (a plain datagram or a hello) and where from */
struct neighbor
{
	int used;
	unsigned char address[POR2_HALO2_ADDRESS_SIZE];
	uint32_t source;
	uint32_t time;
	uint32_t run, last_run;
};

static struct
{
	int active;
	uint32_t host;
	unsigned base;
	unsigned char name[NAME_SIZE];
	uint32_t run;
	unsigned sequence;
	uint32_t broadcasts[BROADCAST_COUNT];
	int broadcast_count;
	unsigned link_bases[LINK_BASE_COUNT];
	int link_base_count;
	int probe_socket, hold_socket;
	struct key keys[KEY_COUNT];
	struct association associations[ASSOCIATION_COUNT];
	struct parting partings[ASSOCIATION_COUNT];
	struct neighbor neighbors[NEIGHBOR_COUNT];
	uint32_t last_secure;
	uint32_t hello_sent;
	int hello_done;
	struct { uint32_t sender, number; int socket; } seen[SEEN_COUNT];
	int seen_next;
	uint32_t other_versions[4];
	FILE *trace;
	long sent, taken, dropped, connections, probes_answered, hellos_heard;
} por2;

/* ---------- bytes and the clock */

static void write_le16(unsigned char *bytes, unsigned value)
{
	bytes[0] = (unsigned char)value;
	bytes[1] = (unsigned char)(value >> 8);
}

static unsigned read_le16(unsigned char const *bytes)
{
	return bytes[0] | ((unsigned)bytes[1] << 8);
}

static void write_le32(unsigned char *bytes, uint32_t value)
{
	bytes[0] = (unsigned char)value;
	bytes[1] = (unsigned char)(value >> 8);
	bytes[2] = (unsigned char)(value >> 16);
	bytes[3] = (unsigned char)(value >> 24);
}

static uint32_t read_le32(unsigned char const *bytes)
{
	return bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static void write_be32(unsigned char *bytes, uint32_t value)
{
	bytes[0] = (unsigned char)(value >> 24);
	bytes[1] = (unsigned char)(value >> 16);
	bytes[2] = (unsigned char)(value >> 8);
	bytes[3] = (unsigned char)value;
}

static uint32_t read_be32(unsigned char const *bytes)
{
	return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) | bytes[3];
}

static uint32_t now_ms(void)
{
	return (uint32_t)system_milliseconds();
}

/* K port_net_random: the host's random source (posix_random_bytes, which every desktop has) */
static void random_bytes(void *buffer, size_t count)
{
	posix_random_bytes(buffer, (unsigned long)count);
}

uint32_t por2_halo2_random_word(void)
{
	uint32_t word;

	random_bytes(&word, sizeof(word));
	return word;
}

/* ---------- the title address */

/* K port_own_address (online_machines.cpp): ina, inaOnline 0, the base,
the name, no other cards */
void por2_halo2_title_address(unsigned char address[POR2_HALO2_ADDRESS_SIZE])
{
	memset(address, 0, POR2_HALO2_ADDRESS_SIZE);
	if (!por2.active)
		return;
	write_be32(address + ADDRESS_HOST, por2.host);
	address[ADDRESS_BASE] = (unsigned char)(por2.base >> 8);
	address[ADDRESS_BASE + 1] = (unsigned char)por2.base;
	memcpy(address + ADDRESS_NAME, por2.name, NAME_SIZE);
}

static unsigned address_base(unsigned char const *address)
{
	return ((unsigned)address[ADDRESS_BASE] << 8) | address[ADDRESS_BASE + 1];
}

/* K port_mark_of: FNV-1a over the base and the name; never 0 */
static uint32_t mark_of(unsigned char const *address)
{
	uint32_t mark = 2166136261U;
	int i;

	for (i = 0; i < ADDRESS_COPY_SIZE; i++)
		mark = (mark ^ address[ADDRESS_BASE + i]) * 16777619U;
	return mark ? mark : 1;
}

/* K port_same_machine */
static int same_machine(unsigned char const *a, unsigned char const *b)
{
	return !memcmp(a + ADDRESS_BASE, b + ADDRESS_BASE, ADDRESS_COPY_SIZE);
}

/* K port_can_name_machine: below the group addresses, never 0.x.y.z */
static int is_machine(unsigned char const *address)
{
	return address[0] != 0 && address[0] < 224;
}

static int is_own(unsigned char const *address)
{
	unsigned char own[POR2_HALO2_ADDRESS_SIZE];

	por2_halo2_title_address(own);
	return same_machine(own, address);
}

int por2_halo2_is_secure(uint32_t address)
{
	return address != 0 && (address >> 24) == 0;
}

/* ---------- the trace (ours) */

static void trace_frame(char const *what, int local_port, uint32_t ip, int port, unsigned char const *bytes, int size)
{
	int i;

	if (!por2.trace)
		return;
	fprintf(por2.trace, "%s %d %u.%u.%u.%u:%d ", what, local_port, (unsigned)(ip >> 24), (unsigned)(ip >> 16) & 0xFF,
		(unsigned)(ip >> 8) & 0xFF, (unsigned)ip & 0xFF, port);
	for (i = 0; i < size; i++)
		fprintf(por2.trace, "%02x", bytes[i]);
	fputc('\n', por2.trace);
}

/* ---------- sockets */

static void socket_address(uint32_t ip, int port, unsigned char out[SOCKET_ADDRESS_LENGTH])
{
	memset(out, 0, SOCKET_ADDRESS_LENGTH);
	out[0] = SOCKET_FAMILY_INET;
	out[2] = (unsigned char)(port >> 8);
	out[3] = (unsigned char)port;
	write_be32(out + 4, ip);
}

static int open_socket(uint16_t game_port, int broadcast)
{
	unsigned char address[SOCKET_ADDRESS_LENGTH];
	int s = posix_socket(SOCKET_FAMILY_INET, SOCKET_TYPE_DATAGRAM, SOCKET_PROTOCOL_UDP);
	int32_t on = 1;

	if (s < 0)
		return -1;
	socket_address(por2.host, por2_halo2_host_port(game_port), address);
	if (posix_socket_bind(s, address, SOCKET_ADDRESS_LENGTH) != 0 || posix_socket_set_nonblocking(s, 1) != 0)
	{
		platform_log("halo2 por2: no bind at port %d (error %d)", por2_halo2_host_port(game_port), posix_socket_last_error());
		posix_socket_close(s);
		return -1;
	}
	if (broadcast)
		posix_socket_setsockopt(s, WINSOCK_SOL_SOCKET, WINSOCK_SO_BROADCAST, &on, (int)sizeof(on));
	return s;
}

/* one frame and its body, to one host address and port; the local port for the trace */
static int send_frame(int s, unsigned char const *frame, void const *body, int length, uint32_t ip, int port, int *error)
{
	static unsigned char datagram[POR2_HALO2_FRAME_SIZE + MAXIMUM_DATAGRAM];
	unsigned char address[SOCKET_ADDRESS_LENGTH];
	int sent;

	if (length < 0 || length > MAXIMUM_DATAGRAM || port <= 0 || port > 65535)
	{
		*error = WINSOCK_HOST_UNREACHABLE;
		return -1;
	}
	memcpy(datagram, frame, POR2_HALO2_FRAME_SIZE);
	if (length)
		memcpy(datagram + POR2_HALO2_FRAME_SIZE, body, (size_t)length);
	socket_address(ip, port, address);
	sent = posix_socket_sendto(s, datagram, POR2_HALO2_FRAME_SIZE + length, 0, address, SOCKET_ADDRESS_LENGTH);
	if (sent < 0)
	{
		*error = posix_socket_last_error();
		return -1;
	}
	por2.sent++;
	trace_frame("send", 0, ip, port, datagram, POR2_HALO2_FRAME_SIZE + length);
	return sent < POR2_HALO2_FRAME_SIZE ? 0 : sent - POR2_HALO2_FRAME_SIZE;
}

/* ---------- headers */

/* K port_frame_start (online_sockets.cpp): the magic, the kind, the mark of
the machine it is for, the sender's title address; only a secure header
names other cards (none here); a header with a key has the next send
order, one without a key the mark of this run */
static void frame_start(unsigned char *frame, int kind, unsigned char const *kid, unsigned char const *for_whom)
{
	memset(frame, 0, POR2_HALO2_FRAME_SIZE);
	memcpy(frame + FRAME_MAGIC, frame_magic, sizeof(frame_magic));
	frame[FRAME_KIND] = (unsigned char)kind;
	if (for_whom)
		write_le32(frame + FRAME_FOR_WHOM, mark_of(for_whom));
	por2_halo2_title_address(frame + FRAME_SENDER);
	if (kid)
	{
		memcpy(frame + FRAME_KEY_ID, kid, POR2_HALO2_KEY_ID_SIZE);
		por2.sequence = por2.sequence % 65535 + 1;
		write_le16(frame + FRAME_SEQUENCE, por2.sequence);
	}
	else
		write_le32(frame + FRAME_SENDER + ADDRESS_RUN, por2.run);
}

/* K port_frame_ours: all four bytes; another header version is named once
for each of the first four addresses it comes from */
static int frame_ours(unsigned char const *frame, uint32_t from)
{
	int i;

	if (!memcmp(frame, frame_magic, sizeof(frame_magic)))
		return 1;
	if (!memcmp(frame, frame_magic, MAGIC_ANY))
	{
		for (i = 0; i < 4; i++)
		{
			if (por2.other_versions[i] == from)
				break;
			if (!por2.other_versions[i])
			{
				por2.other_versions[i] = from;
				platform_log("halo2 por2: %u.%u.%u.%u speaks another version of the header (\"%c%c%c%c\"); its datagrams are dropped",
					(unsigned)(from >> 24), (unsigned)(from >> 16) & 0xFF, (unsigned)(from >> 8) & 0xFF, (unsigned)from & 0xFF,
					frame[0], frame[1], frame[2], frame[3] >= 32 && frame[3] < 127 ? frame[3] : '?');
				break;
			}
		}
	}
	return 0;
}

/* K port_frame_for_another */
static int frame_for_another(unsigned char const *frame)
{
	unsigned char own[POR2_HALO2_ADDRESS_SIZE];
	uint32_t mark = read_le32(frame + FRAME_FOR_WHOM);

	por2_halo2_title_address(own);
	return mark && mark != mark_of(own);
}

/* K port_came_before: only a datagram sent more than one way can come twice */
static int came_before(int s, unsigned char const *frame)
{
	uint32_t sender, number;
	int i;

	if (!frame[FRAME_AGAIN])
		return 0;
	sender = mark_of(frame + FRAME_SENDER);
	number = read_le32(frame + FRAME_NUMBER);
	for (i = 0; i < SEEN_COUNT; i++)
		if (por2.seen[i].sender == sender && por2.seen[i].number == number && por2.seen[i].socket == s)
			return 1;
	por2.seen[por2.seen_next].sender = sender;
	por2.seen[por2.seen_next].number = number;
	por2.seen[por2.seen_next].socket = s;
	por2.seen_next = (por2.seen_next + 1) % SEEN_COUNT;
	return 0;
}

/* K port_sent_before, port_mark_newest: the send order, the shorter way round */
static int sent_before(struct send_mark const *mark, unsigned char const *frame)
{
	unsigned number = read_le16(frame + FRAME_SEQUENCE);
	unsigned ahead = (number + 65535 - mark->number) % 65535;

	return number && mark->number && ahead > 32767 && now_ms() - mark->time < MARK_TIME;
}

static void mark_newest(struct send_mark *mark, unsigned char const *frame)
{
	unsigned number = read_le16(frame + FRAME_SEQUENCE);

	if (!number || sent_before(mark, frame))
		return;
	mark->number = number;
	mark->time = now_ms();
}

/* ---------- keys */

static struct key *find_key(unsigned char const *kid)
{
	int i;

	for (i = 0; i < KEY_COUNT; i++)
		if (por2.keys[i].uses && !memcmp(por2.keys[i].kid, kid, POR2_HALO2_KEY_ID_SIZE))
			return &por2.keys[i];
	return NULL;
}

static int key_in_use(void)
{
	int i;

	for (i = 0; i < KEY_COUNT; i++)
		if (por2.keys[i].uses)
			return 1;
	return 0;
}

/* K XNetRegisterKey: counted, as many as the game asked for (8) */
int por2_halo2_register_key(unsigned char const kid[POR2_HALO2_KEY_ID_SIZE])
{
	struct key *entry = find_key(kid);
	int i;

	if (!por2.active)
		return 1;
	if (entry)
	{
		entry->uses++;
		return 0;
	}
	for (i = 0; i < KEY_COUNT; i++)
	{
		if (!por2.keys[i].uses)
		{
			por2.keys[i].uses = 1;
			memcpy(por2.keys[i].kid, kid, POR2_HALO2_KEY_ID_SIZE);
			return 0;
		}
	}
	return 1;
}

/* K port_forget_key: each peer used under the key goes on under another
key it was used under, or parts, its address kept a little for the last sends */
static void forget_key(struct key const *key)
{
	uint32_t bit = 1U << (key - por2.keys);
	int i, j;

	for (i = 0; i < ASSOCIATION_COUNT; i++)
	{
		struct association *entry = &por2.associations[i];

		if (!entry->secure || !(entry->keys & bit))
			continue;
		entry->keys &= ~bit;
		if (entry->keys)
		{
			for (j = 0; j < KEY_COUNT; j++)
				if ((entry->keys & (1U << j)) && por2.keys[j].uses)
					memcpy(entry->kid, por2.keys[j].kid, POR2_HALO2_KEY_ID_SIZE);
			continue;
		}
		por2.partings[i].secure = entry->secure;
		por2.partings[i].time = now_ms();
		memcpy(por2.partings[i].address, entry->address, POR2_HALO2_ADDRESS_SIZE);
		memcpy(por2.partings[i].kid, entry->kid, POR2_HALO2_KEY_ID_SIZE);
		memset(entry, 0, sizeof(*entry));
	}
}

int por2_halo2_unregister_key(unsigned char const kid[POR2_HALO2_KEY_ID_SIZE])
{
	struct key *entry = por2.active ? find_key(kid) : NULL;

	if (!entry)
		return 1;
	if (--entry->uses == 0)
	{
		forget_key(entry);
		memset(entry, 0, sizeof(*entry));
	}
	return 0;
}

/* ---------- peers */

static struct association *find_secure(uint32_t secure)
{
	int i;

	if (!por2_halo2_is_secure(secure))
		return NULL;
	for (i = 0; i < ASSOCIATION_COUNT; i++)
		if (por2.associations[i].secure == secure)
			return &por2.associations[i];
	return NULL;
}

static struct parting const *find_parting(uint32_t secure)
{
	int i;

	if (!por2_halo2_is_secure(secure))
		return NULL;
	for (i = 0; i < ASSOCIATION_COUNT; i++)
		if (por2.partings[i].secure == secure && now_ms() - por2.partings[i].time < ASSOCIATION_PARTING)
			return &por2.partings[i];
	return NULL;
}

static struct association *find_peer(unsigned char const *address)
{
	int i;

	for (i = 0; i < ASSOCIATION_COUNT; i++)
		if (por2.associations[i].secure && !memcmp(por2.associations[i].address, address, POR2_HALO2_ADDRESS_SIZE))
			return &por2.associations[i];
	return NULL;
}

/* K port_associate: the peer's place, made if there is none, with a new
secure address 0.x.y.z (a counter that skips 0 and those in use); a full
table gives up the longest unused peer the game never asked for */
static struct association *associate(unsigned char const *address, struct key const *key)
{
	uint32_t now = now_ms(), bit = 1U << (key - por2.keys);
	struct association *entry = find_peer(address);
	int i;

	if (entry)
	{
		memcpy(entry->kid, key->kid, POR2_HALO2_KEY_ID_SIZE);
		entry->keys |= bit;
		entry->used_time = now;
		return entry;
	}
	for (i = 0; i < ASSOCIATION_COUNT && !entry; i++)
		if (!por2.associations[i].secure)
			entry = &por2.associations[i];
	for (i = 0; i < ASSOCIATION_COUNT && !entry; i++)
	{
		struct association *other = &por2.associations[i];

		if (!other->asked && (!entry || now - other->used_time > now - entry->used_time))
			entry = other;
	}
	if (!entry)
		return NULL;
	memset(entry, 0, sizeof(*entry));
	do
		por2.last_secure = (por2.last_secure + 1) & 0xFFFFFF;
	while (!por2.last_secure || find_secure(por2.last_secure));
	entry->secure = por2.last_secure;
	memcpy(entry->address, address, POR2_HALO2_ADDRESS_SIZE);
	memcpy(entry->kid, key->kid, POR2_HALO2_KEY_ID_SIZE);
	entry->keys = bit;
	entry->used_time = now;
	return entry;
}

/* K port_ways, for one card: where the peer was last heard while that is
fresh, else the host address its title address names (this computer's own
address is another copy here when the base differs) */
static uint32_t way_to(unsigned char const *address)
{
	struct association const *entry = find_peer(address);

	if (entry && entry->heard && now_ms() - entry->heard_time < WAY_FRESH)
		return entry->source;
	return read_be32(address + ADDRESS_HOST);
}

static void lose_connection(struct association *entry)
{
	entry->status = _por2_halo2_status_lost;
	entry->probe_id = 0;
}

static void connected_to(struct association *entry)
{
	if (entry->status != _por2_halo2_status_connected)
		por2.connections++;
	entry->status = _por2_halo2_status_connected;
	entry->contact_time = entry->used_time;
	entry->probe_id = 0;
}

/* K port_sent_to: a send to an idle peer starts its channel */
static void sent_to(struct association *entry)
{
	uint32_t now = now_ms();

	entry->used_time = now;
	if (entry->status == _por2_halo2_status_idle)
	{
		entry->status = _por2_halo2_status_pending;
		entry->contact_time = entry->probe_time = now;
	}
}

/* K port_note_run: a machine heard with a run mark new to all its places
was started again: an open channel to its last run is lost */
static void note_run(struct neighbor *place, int is_new, unsigned char const *sender)
{
	uint32_t run = read_le32(sender + ADDRESS_RUN);
	int had_another = !is_new, i;

	if (!is_new && (run == place->run || run == place->last_run))
		return;
	place->last_run = is_new ? run : place->run;
	place->run = run;
	for (i = 0; i < NEIGHBOR_COUNT; i++)
	{
		struct neighbor const *other = &por2.neighbors[i];

		if (other == place || !other->used || !same_machine(other->address, sender))
			continue;
		if (other->run == run || other->last_run == run)
			return;
		had_another = 1;
	}
	for (i = 0; i < ASSOCIATION_COUNT && had_another; i++)
	{
		struct association *entry = &por2.associations[i];

		if (!entry->secure || !same_machine(entry->address, sender))
			continue;
		entry->last_message.number = entry->last_close.number = 0;
		if (entry->status == _por2_halo2_status_connected)
			lose_connection(entry);
	}
}

/* K port_heard: a copy heard from a host address (not this machine) */
static void heard(unsigned char const *sender, uint32_t from)
{
	struct neighbor *entry = NULL;
	uint32_t now = now_ms();
	int i, is_new;

	if (!is_machine(sender) || is_own(sender))
		return;
	for (i = 0; i < NEIGHBOR_COUNT && !entry; i++)
		if (por2.neighbors[i].used && same_machine(por2.neighbors[i].address, sender) && por2.neighbors[i].source == from)
			entry = &por2.neighbors[i];
	is_new = !entry;
	if (is_new)
	{
		entry = &por2.neighbors[0];
		for (i = 0; i < NEIGHBOR_COUNT; i++)
			if (entry->used && (!por2.neighbors[i].used || now - por2.neighbors[i].time > now - entry->time))
				entry = &por2.neighbors[i];
		memset(entry, 0, sizeof(*entry));
		entry->used = 1;
		memcpy(entry->address, sender, POR2_HALO2_ADDRESS_SIZE);
		entry->source = from;
		platform_log("halo2 por2: heard a copy at %u.%u.%u.%u, port base %u", (unsigned)(from >> 24), (unsigned)(from >> 16) & 0xFF,
			(unsigned)(from >> 8) & 0xFF, (unsigned)from & 0xFF, address_base(sender));
	}
	entry->time = now;
	note_run(entry, is_new, sender);
}

/* ---------- everybody (broadcasts) */

struct way
{
	uint32_t ip;
	unsigned base;
};

static int add_way(struct way *ways, int count, int room, uint32_t ip, unsigned base)
{
	int i;

	if (ip == por2.host && base == por2.base)
		return count; /* (ours: this copy doesn't hear its own broadcasts; Kirk's does, and his game passes over them) */
	for (i = 0; i < count; i++)
		if (ways[i].ip == ip && ways[i].base == base)
			return count;
	if (count < room)
	{
		ways[count].ip = ip;
		ways[count].base = base;
		count++;
	}
	return count;
}

/* K port_everybody, port_net_broadcast: each broadcast address at this
copy's base and the link bases (K adds the default base only for a base the
port chose itself, which ours never does), and each copy heard in
the last ten minutes where it was heard, at its own base */
static int everybody(struct way *ways, int room)
{
	uint32_t now = now_ms();
	int count = 0, i, j;

	for (i = 0; i < por2.broadcast_count; i++)
	{
		count = add_way(ways, count, room, por2.broadcasts[i], por2.base);
		for (j = 0; j < por2.link_base_count; j++)
			count = add_way(ways, count, room, por2.broadcasts[i], por2.link_bases[j]);
	}
	for (i = 0; i < NEIGHBOR_COUNT; i++)
		if (por2.neighbors[i].used && now - por2.neighbors[i].time < NEIGHBOR_TIME)
			count = add_way(ways, count, room, por2.neighbors[i].source, address_base(por2.neighbors[i].address));
	return count;
}

static int send_everybody(int s, unsigned char *frame, void const *body, int length, uint16_t game_port, int *error)
{
	struct way ways[BROADCAST_COUNT * (LINK_BASE_COUNT + 2) + NEIGHBOR_COUNT];
	int count = everybody(ways, (int)(sizeof(ways) / sizeof(ways[0]))), i, sent = -1;

	/* K port_send_ways: more than one way, so each copy has the same random number */
	frame[FRAME_AGAIN] = count > 1;
	if (count > 1)
	{
		uint32_t number;

		random_bytes(&number, sizeof(number));
		write_le32(frame + FRAME_NUMBER, number | 1);
	}
	for (i = 0; i < count; i++)
	{
		int result = send_frame(s, frame, body, length, ways[i].ip, (int)(game_port + ways[i].base), error);

		if (result >= 0)
			sent = result;
	}
	if (!count)
		return length; /* (nobody to hear it: lost, as any datagram may be) */
	return sent;
}

/* ---------- the probe port: probes, replies, hellos, closes */

/* K port_send_control: to the peer's probe port, under its key */
static void send_control(unsigned char const *address, unsigned char const *kid, int kind, unsigned char const *body, int size)
{
	unsigned char frame[POR2_HALO2_FRAME_SIZE];
	int error;

	if (por2.probe_socket < 0)
		return;
	frame_start(frame, kind, kid, address);
	send_frame(por2.probe_socket, frame, body, size, way_to(address), (int)(POR2_HALO2_PROBE_PORT + address_base(address)), &error);
}

/* K port_probe_connection: a probe for no data, target 0xff, the same id across retries */
static void probe_connection(struct association *entry)
{
	unsigned char body[PROBE_SIZE];

	entry->probe_time = now_ms();
	while (!entry->probe_id)
		random_bytes(&entry->probe_id, sizeof(entry->probe_id));
	memset(body, 0, sizeof(body));
	write_le32(body, entry->probe_id);
	body[PROBE_TARGET] = CONNECTION_TARGET;
	send_control(entry->address, entry->kid, POR2_HALO2_FRAME_QOS_PROBE, body, (int)sizeof(body));
}

/* K port_send_close: one zero byte */
static void send_close(unsigned char const *address, unsigned char const *kid)
{
	unsigned char const closed = 0;

	send_control(address, kid, POR2_HALO2_FRAME_CLOSE, &closed, 1);
}

/* K port_qos_answer: a machine answers a probe under a key it listens
under. The game listens under each session key it sets (K
network_session_set_key @retail 0x5fb00, flag 1) with no data and no rate,
so every registered key is listened under here: the reply echoes the
probe's first six bytes, says "no data", rate 0, size 0 */
static void answer_probe(unsigned char const *probe, unsigned char const *body, uint32_t from, int from_port)
{
	unsigned char reply[REPLY_SIZE], frame[POR2_HALO2_FRAME_SIZE];
	int error;

	if (!find_key(probe + FRAME_KEY_ID))
		return;
	memset(reply, 0, sizeof(reply));
	memcpy(reply, body, 6);
	frame_start(frame, POR2_HALO2_FRAME_QOS_REPLY, probe + FRAME_KEY_ID, probe + FRAME_SENDER);
	send_frame(por2.probe_socket, frame, reply, (int)sizeof(reply), from, from_port, &error);
	por2.probes_answered++;
}

/* K port_connection_message: a connection's reply (probe_id) or a close,
from a peer whose main address, base and name, and key, are the frame's */
static void connection_message(unsigned char const *frame, uint32_t from, uint32_t probe_id)
{
	int i;

	if (!read_le32(frame + FRAME_FOR_WHOM))
		return;
	for (i = 0; i < ASSOCIATION_COUNT; i++)
	{
		struct association *entry = &por2.associations[i];

		if (!entry->secure || memcmp(entry->address, frame + FRAME_SENDER, ADDRESS_OTHERS) ||
			memcmp(entry->kid, frame + FRAME_KEY_ID, POR2_HALO2_KEY_ID_SIZE))
			continue;
		if (frame[FRAME_KIND] == POR2_HALO2_FRAME_CLOSE)
		{
			int older_pending = entry->status == _por2_halo2_status_pending && !read_le16(frame + FRAME_SEQUENCE);

			if (from != read_be32(entry->address + ADDRESS_HOST) && !(entry->heard && entry->source == from))
				continue;
			mark_newest(&entry->last_close, frame);
			if (!sent_before(&entry->last_message, frame) && (entry->status == _por2_halo2_status_connected || older_pending))
			{
				lose_connection(entry);
				platform_log("halo2 por2: peer 0.%u.%u.%u closed its channel", (unsigned)(entry->secure >> 16) & 0xFF,
					(unsigned)(entry->secure >> 8) & 0xFF, (unsigned)entry->secure & 0xFF);
			}
			continue;
		}
		if (probe_id && probe_id == entry->probe_id && !sent_before(&entry->last_close, frame))
		{
			if (entry->status == _por2_halo2_status_pending)
				mark_newest(&entry->last_message, frame);
			entry->used_time = now_ms();
			connected_to(entry);
		}
	}
}

/* K port_hello, port_hello_heard: "a copy is here", at the network's start
and every five seconds while this copy has a session key */
static void send_hello(void)
{
	unsigned char frame[POR2_HALO2_FRAME_SIZE];
	unsigned char const asks = HELLO_ASKS;
	uint32_t now = now_ms();
	int error;

	if (por2.hello_done && (!key_in_use() || now - por2.hello_sent < HELLO_TIME))
		return;
	frame_start(frame, POR2_HALO2_FRAME_HELLO, NULL, NULL);
	send_everybody(por2.probe_socket, frame, &asks, 1, POR2_HALO2_PROBE_PORT, &error);
	por2.hello_sent = now;
	por2.hello_done = 1;
}

static void hello_heard(unsigned char const *frame, unsigned char const *body, int size, uint32_t from, int from_port)
{
	unsigned char answer[POR2_HALO2_FRAME_SIZE];
	unsigned char const answers = HELLO_ANSWERS;
	int error;

	heard(frame + FRAME_SENDER, from);
	por2.hellos_heard++;
	if (size < 1 || body[0] != HELLO_ASKS || !is_machine(frame + FRAME_SENDER) || is_own(frame + FRAME_SENDER))
		return;
	frame_start(answer, POR2_HALO2_FRAME_HELLO, NULL, frame + FRAME_SENDER);
	send_frame(por2.probe_socket, answer, &answers, 1, from, from_port, &error);
}

/* K port_update_connections: time limits, retries, keepalives */
static void update_connections(void)
{
	uint32_t now = now_ms();
	int i;

	for (i = 0; i < ASSOCIATION_COUNT; i++)
	{
		struct association *entry = &por2.associations[i];

		if (!entry->secure || !entry->asked)
			continue;
		if ((entry->status == _por2_halo2_status_pending || entry->status == _por2_halo2_status_connected) &&
			now - entry->contact_time >= (entry->status == _por2_halo2_status_pending ? FIRST_ANSWER : CONNECTION_TIMEOUT))
			lose_connection(entry);
		if (entry->status == _por2_halo2_status_pending && now - entry->probe_time >= CONNECTION_RETRY)
			probe_connection(entry);
		else if (entry->status == _por2_halo2_status_connected && now - entry->contact_time >= CONNECTION_KEEPALIVE &&
			now - entry->probe_time >= CONNECTION_KEEPALIVE)
			probe_connection(entry);
	}
}

/* K port_probes_run: what came to the probe port, at most 1024 reads a poll */
void por2_halo2_update(void)
{
	static unsigned char datagram[POR2_HALO2_FRAME_SIZE + MAXIMUM_DATAGRAM];
	int reads;

	if (!por2.active || por2.probe_socket < 0)
		return;
	for (reads = 0; reads < 1024; reads++)
	{
		unsigned char address[SOCKET_ADDRESS_LENGTH];
		int length = SOCKET_ADDRESS_LENGTH, read, size, from_port;
		unsigned char const *body = datagram + POR2_HALO2_FRAME_SIZE;
		uint32_t from;

		read = posix_socket_recvfrom(por2.probe_socket, datagram, (int)sizeof(datagram), 0, address, &length);
		if (read < 0)
		{
			if (posix_socket_last_error() == WINSOCK_CONNECTION_RESET)
				continue;
			break;
		}
		if (read < POR2_HALO2_FRAME_SIZE || length != SOCKET_ADDRESS_LENGTH)
			continue;
		from = read_be32(address + 4);
		from_port = (address[2] << 8) | address[3];
		size = read - POR2_HALO2_FRAME_SIZE;
		trace_frame("recv", POR2_HALO2_PROBE_PORT, from, from_port, datagram, read);
		if (!frame_ours(datagram, from) || frame_for_another(datagram) || came_before(por2.probe_socket, datagram))
		{
			por2.dropped++;
			continue;
		}
		switch (datagram[FRAME_KIND])
		{
		case POR2_HALO2_FRAME_HELLO:
			hello_heard(datagram, body, size, from, from_port);
			break;
		case POR2_HALO2_FRAME_QOS_PROBE:
			if (size >= PROBE_SIZE)
				answer_probe(datagram, body, from, from_port);
			break;
		case POR2_HALO2_FRAME_CLOSE:
			if (size == 1 && body[0] == 0)
				connection_message(datagram, from, 0);
			break;
		case POR2_HALO2_FRAME_QOS_REPLY:
			/* (ours: the observer makes no round-trip lookups yet, so only a connection's reply counts) */
			if (size >= REPLY_SIZE && body[PROBE_TARGET] == CONNECTION_TARGET && !body[PROBE_INDEX])
				connection_message(datagram, from, read_le32(body));
			break;
		default:
			por2.dropped++;
			break;
		}
	}
	update_connections();
	send_hello();
	if (por2.trace)
		fflush(por2.trace);
}

/* ---------- the game's sockets */

int por2_halo2_send(int socket, void const *buffer, int length, struct network_halo2_address const *to, int *error)
{
	unsigned char frame[POR2_HALO2_FRAME_SIZE];
	uint32_t ip = to->address.ipv4_address;

	*error = 0;
	if (to->address_length != NETWORK_HALO2_IPV4_ADDRESS_LENGTH)
	{
		*error = WINSOCK_HOST_UNREACHABLE;
		return -1;
	}
	if (por2_halo2_is_secure(ip))
	{
		/* K port_send_to_peer: under the peer's key to its game port plus its base; a
		released peer's address still serves a little while (the last message after the key goes) */
		struct association *entry = find_secure(ip);
		struct parting const *parting = entry ? NULL : find_parting(ip);
		unsigned char const *address;
		int sent;

		if (!entry && !parting)
		{
			*error = WINSOCK_HOST_UNREACHABLE;
			return -1;
		}
		if (entry)
			sent_to(entry);
		address = entry ? entry->address : parting->address;
		frame_start(frame, POR2_HALO2_FRAME_SECURE, entry ? entry->kid : parting->kid, address);
		sent = send_frame(socket, frame, buffer, length, way_to(address), (int)(to->port + address_base(address)), error);
		/* (K: no route to a known peer counts as sent; its channel's own limits decide) */
		return sent < 0 && *error == WINSOCK_HOST_UNREACHABLE ? length : sent;
	}
	frame_start(frame, POR2_HALO2_FRAME_PLAIN, NULL, NULL);
	if (ip == BROADCAST_ADDRESS)
		return send_everybody(socket, frame, buffer, length, to->port, error);
	/* K sendto: another host address, 127.0.0.1 among them, at this copy's base */
	return send_frame(socket, frame, buffer, length, ip, (int)(to->port + por2.base), error);
}

/* K port_judge_datagram: whether a datagram is the game's, and its sender
as the game is to see it; 1 to pass it on */
static int judge(int s, unsigned char const *frame, int size, uint32_t came, int came_port, struct network_halo2_address *shown)
{
	unsigned char const *sender = frame + FRAME_SENDER;
	struct key const *key;
	struct association *entry;

	if (!frame_ours(frame, came) || size == 0 || frame_for_another(frame))
		return 0;
	memset(shown, 0, sizeof(*shown));
	shown->address_length = NETWORK_HALO2_IPV4_ADDRESS_LENGTH;
	shown->port = (uint16_t)((came_port - (int)address_base(sender)) & 0xFFFF);
	if (frame[FRAME_KIND] == POR2_HALO2_FRAME_PLAIN)
	{
		if (is_own(sender))
			return 0;
		heard(sender, came);
		shown->address.ipv4_address = came;
		return !came_before(s, frame);
	}
	if (frame[FRAME_KIND] != POR2_HALO2_FRAME_SECURE)
		return 0;
	key = find_key(frame + FRAME_KEY_ID);
	if (!key || !is_machine(sender) || is_own(sender))
		return 0;
	/* K port_source_fits, for one card: once a peer is heard, its datagrams come
	from where it was heard or from the host address it names */
	entry = find_peer(sender);
	if (entry && entry->heard && now_ms() - entry->heard_time < 2000 && came != entry->source && came != read_be32(sender + ADDRESS_HOST))
		return 0;
	if (came_before(s, frame))
		return 0;
	entry = associate(sender, key);
	if (!entry)
		return 0;
	shown->address.ipv4_address = entry->secure;
	if (sent_before(&entry->last_close, frame))
		return 1; /* the game gets it, but the channel stays closed */
	mark_newest(&entry->last_message, frame);
	entry->heard = 1;
	entry->source = came;
	entry->heard_time = entry->used_time;
	connected_to(entry);
	return 1;
}

int por2_halo2_receive(int socket, void *buffer, int length, struct network_halo2_address *from, int *error)
{
	static unsigned char datagram[POR2_HALO2_FRAME_SIZE + MAXIMUM_DATAGRAM];

	*error = 0;
	for (;;)
	{
		unsigned char address[SOCKET_ADDRESS_LENGTH];
		int address_length = SOCKET_ADDRESS_LENGTH, read, size, room;
		uint32_t came;
		int came_port;

		room = length < MAXIMUM_DATAGRAM ? length : MAXIMUM_DATAGRAM;
		read = posix_socket_recvfrom(socket, datagram, POR2_HALO2_FRAME_SIZE + room, 0, address, &address_length);
		if (read < 0)
		{
			*error = posix_socket_last_error();
			if (*error == WINSOCK_CONNECTION_RESET)
				continue;
			return -1;
		}
		if (address_length != SOCKET_ADDRESS_LENGTH || read < POR2_HALO2_FRAME_SIZE)
		{
			por2.dropped++;
			continue;
		}
		came = read_be32(address + 4);
		came_port = (address[2] << 8) | address[3];
		size = read - POR2_HALO2_FRAME_SIZE;
		trace_frame("recv", 0, came, came_port, datagram, read);
		if (!judge(socket, datagram, size, came, came_port, from))
		{
			por2.dropped++;
			continue;
		}
		memcpy(buffer, datagram + POR2_HALO2_FRAME_SIZE, (size_t)size);
		por2.taken++;
		return size;
	}
}

/* ---------- XNet's calls */

int por2_halo2_address_to_secure(unsigned char const address[POR2_HALO2_ADDRESS_SIZE],
	unsigned char const kid[POR2_HALO2_KEY_ID_SIZE], uint32_t *secure)
{
	struct key const *key = por2.active && kid ? find_key(kid) : NULL;
	unsigned char own[POR2_HALO2_ADDRESS_SIZE];
	struct association *entry;

	*secure = 0;
	if (!key)
		return 1;
	por2_halo2_title_address(own);
	if (!memcmp(own, address, POR2_HALO2_ADDRESS_SIZE))
	{
		*secure = LOOPBACK_ADDRESS;
		return 0;
	}
	if (!is_machine(address))
		return 1;
	entry = associate(address, key);
	if (!entry)
		return 1;
	entry->asked = 1;
	*secure = entry->secure;
	return 0;
}

int por2_halo2_secure_to_address(uint32_t secure, unsigned char address[POR2_HALO2_ADDRESS_SIZE],
	unsigned char kid[POR2_HALO2_KEY_ID_SIZE])
{
	struct association const *entry = por2.active ? find_secure(secure) : NULL;

	if (address)
	{
		if (entry)
			memcpy(address, entry->address, POR2_HALO2_ADDRESS_SIZE);
		else
			memset(address, 0, POR2_HALO2_ADDRESS_SIZE);
	}
	if (kid)
	{
		if (entry)
			memcpy(kid, entry->kid, POR2_HALO2_KEY_ID_SIZE);
		else
			memset(kid, 0, POR2_HALO2_KEY_ID_SIZE);
	}
	return entry ? 0 : 1;
}

/* K XNetConnect: pending until the other copy answers the probe (or sends a secure datagram) */
int por2_halo2_connect(uint32_t secure)
{
	struct association *entry = por2.active ? find_secure(secure) : NULL;

	if (!entry)
		return secure == LOOPBACK_ADDRESS ? 0 : 1;
	entry->asked = 1;
	entry->used_time = now_ms();
	if (entry->status == _por2_halo2_status_idle || entry->status == _por2_halo2_status_lost)
	{
		entry->status = _por2_halo2_status_pending;
		entry->contact_time = entry->used_time;
	}
	if (entry->status == _por2_halo2_status_pending && !entry->probe_id)
		probe_connection(entry);
	return 0;
}

/* K XNetGetConnectStatus: loopback is connected, an unknown address idle */
int32_t por2_halo2_connect_status(uint32_t secure)
{
	struct association *entry = por2.active ? find_secure(secure) : NULL;
	uint32_t now = now_ms();

	if (!entry)
		return secure == LOOPBACK_ADDRESS ? _por2_halo2_status_connected : _por2_halo2_status_idle;
	if ((entry->status == _por2_halo2_status_pending || entry->status == _por2_halo2_status_connected) &&
		now - entry->contact_time >= (entry->status == _por2_halo2_status_pending ? FIRST_ANSWER : CONNECTION_TIMEOUT))
		lose_connection(entry);
	return entry->status;
}

/* K XNetUnregisterInAddr: a close to a pending or connected peer; the
address stays, idle, for the game's other uses of it */
int por2_halo2_unregister_secure(uint32_t secure)
{
	struct association *entry = por2.active ? find_secure(secure) : NULL;

	if (!entry)
	{
		struct parting const *parting = por2.active ? find_parting(secure) : NULL;

		if (parting)
			send_close(parting->address, parting->kid);
		return 1;
	}
	if (entry->status == _por2_halo2_status_pending || entry->status == _por2_halo2_status_connected)
		send_close(entry->address, entry->kid);
	entry->asked = 0;
	entry->status = _por2_halo2_status_idle;
	entry->probe_id = 0;
	return 0;
}

/* ---------- start and stop */

static uint32_t parse_ipv4(char const *text, int *valid)
{
	unsigned a, b, c, d;
	char end;

	*valid = sscanf(text, "%u.%u.%u.%u%c", &a, &b, &c, &d, &end) == 4 && a < 256 && b < 256 && c < 256 && d < 256;
	return *valid ? (a << 24) | (b << 16) | (c << 8) | d : 0;
}

int por2_halo2_active(void)
{
	return por2.active;
}

uint32_t por2_halo2_host_address(void)
{
	return por2.active ? por2.host : 0;
}

int por2_halo2_host_port(uint16_t game_port)
{
	return (int)game_port + (int)por2.base;
}

int por2_halo2_start(void)
{
	char const *wire = getenv("HALO_H2_NET_WIRE");
	char const *address = getenv("HALO_H2_POR2_ADDRESS");
	char const *base = getenv("HALO_H2_POR2_PORT_BASE");
	char const *broadcast = getenv("HALO_H2_POR2_BROADCAST");
	char const *links = getenv("HALO_H2_POR2_LINK_BASES");
	char const *name = getenv("HALO_H2_POR2_NAME");
	char const *trace = getenv("HALO_H2_POR2_TRACE");
	char const *part;
	int valid;

	memset(&por2, 0, sizeof(por2));
	por2.probe_socket = por2.hold_socket = -1;
	if (!wire || strcmp(wire, "por2"))
		return 0;
	por2.host = address && *address ? parse_ipv4(address, &valid) : LOOPBACK_ADDRESS;
	if (address && *address && (!valid || (por2.host >> 24) == 0 || (por2.host >> 24) >= 224))
	{
		platform_log("halo2 por2: HALO_H2_POR2_ADDRESS %s is no machine's address", address);
		return 0;
	}
	por2.base = base && *base ? (unsigned)atoi(base) : POR2_HALO2_PORT_BASE_DEFAULT;
	if (por2.base > 65535 - 1006)
	{
		platform_log("halo2 por2: HALO_H2_POR2_PORT_BASE %s is past the last port", base);
		return 0;
	}
	for (part = broadcast && *broadcast ? broadcast : "255.255.255.255"; part && por2.broadcast_count < BROADCAST_COUNT;
		part = strchr(part, ',') ? strchr(part, ',') + 1 : NULL)
	{
		char one[24];
		size_t size = strcspn(part, ",");
		uint32_t ip;

		if (size >= sizeof(one))
			continue;
		memcpy(one, part, size);
		one[size] = 0;
		ip = parse_ipv4(one, &valid);
		if (valid)
			por2.broadcasts[por2.broadcast_count++] = ip;
	}
	for (part = links && *links ? links : NULL; part && por2.link_base_count < LINK_BASE_COUNT;
		part = strchr(part, ',') ? strchr(part, ',') + 1 : NULL)
	{
		int value = atoi(part);

		if (value >= 0 && value <= 65535 - 1006)
			por2.link_bases[por2.link_base_count++] = (unsigned)value;
	}
	if (name && strlen(name) == 2 * NAME_SIZE)
	{
		int i;

		for (i = 0; i < NAME_SIZE; i++)
		{
			unsigned value;

			sscanf(name + 2 * i, "%2x", &value);
			por2.name[i] = (unsigned char)value;
		}
	}
	else
	{
		/* (ours: a random name for each run, a locally administered unicast address's shape;
		K makes it from the cards' hardware addresses and the base) */
		random_bytes(por2.name, NAME_SIZE);
		por2.name[0] = (unsigned char)((por2.name[0] & 0xFE) | 0x02);
	}
	random_bytes(&por2.run, sizeof(por2.run));
	por2.run |= 1; /* K port_run_of_program: never 0, which an older copy sends */
	por2.active = 1;
	if (trace && *trace)
	{
		/* (a host path: the host's fopen, not the game's d:\ files') */
#pragma push_macro("fopen")
#undef fopen
		por2.trace = fopen(trace, "w");
#pragma pop_macro("fopen")
	}
	por2.probe_socket = open_socket(POR2_HALO2_PROBE_PORT, 1);
	por2.hold_socket = open_socket(POR2_HALO2_HOLD_PORT, 0);
	if (por2.probe_socket < 0 || por2.hold_socket < 0)
	{
		por2_halo2_stop();
		return 0;
	}
	platform_log("halo2 por2: Kirk's PC wire (por2), %u.%u.%u.%u, port base %u (ports %u to %u), name %02x%02x%02x%02x%02x%02x",
		(unsigned)(por2.host >> 24), (unsigned)(por2.host >> 16) & 0xFF, (unsigned)(por2.host >> 8) & 0xFF, (unsigned)por2.host & 0xFF,
		por2.base, por2.base + 1000, por2.base + 1006, por2.name[0], por2.name[1], por2.name[2], por2.name[3], por2.name[4], por2.name[5]);
	return 1;
}

void por2_halo2_log_totals(void)
{
	if (!por2.active)
		return;
	platform_log("halo2 por2: %ld frames sent, %ld taken, %ld dropped, %ld connections, %ld probes answered, %ld hellos heard",
		por2.sent, por2.taken, por2.dropped, por2.connections, por2.probes_answered, por2.hellos_heard);
}

void por2_halo2_stop(void)
{
	int i;

	if (por2.active)
	{
		/* (ours: closes to the peers still open, as the game's own unregistering would send them) */
		for (i = 0; i < ASSOCIATION_COUNT; i++)
		{
			struct association const *entry = &por2.associations[i];

			if (entry->secure && (entry->status == _por2_halo2_status_pending || entry->status == _por2_halo2_status_connected))
				send_close(entry->address, entry->kid);
		}
	}
	if (por2.probe_socket >= 0)
		posix_socket_close(por2.probe_socket);
	if (por2.hold_socket >= 0)
		posix_socket_close(por2.hold_socket);
	if (por2.trace)
		fclose(por2.trace);
	memset(&por2, 0, sizeof(por2));
	por2.probe_socket = por2.hold_socket = -1;
}

#endif
