/*
H3_HOST_MIGRATION.C

(Halo 3 mode) Host migration for a game a player hosts: when the host's
machine leaves or is lost, one of the other machines becomes the host and
the game goes on - the same map, players, scores, clock and objects.
network.host_migration, off by default. A dedicated server's game is never
moved, nor a split screen game, nor a Halo 1 or Halo 2 game.

The game is a star: each client talks to the host alone, and only the host
knows the other machines' addresses. So while the game runs, a host with
the setting on sends its clients a roster (_distributed_message_h3_host_
migration, reliably, when the machines change and every few seconds): the
game's key, and each machine's index, its address as the host has it, and
its place in the order the machines would take the game over in. A client
with the setting on offers itself for that order (the same kind, to the
host).

When a client's connection to the host fails in a running game
(main.c: h3_host_migration_host_lost), it goes down the last roster's
order. The first machine in it becomes the host; every other machine
connects to it. A machine that cannot be reached, or does not answer in
H3HM_ANSWER_WAIT, is passed over for the next. With nobody left, the game
is left as before ("connection lost").

The new host loads nothing and is sent nothing: every client runs the whole
game and has the host's objects at the host's own indices, the players'
statistics, the game type's state and the clock. It makes a server that is
in the game at once, with every machine of the game at its old index
waiting for its connection (network_server_manager.c:
network_game_server_port_adopt_game), turns its own role
(game_connection(), network_distributed_take_over), and joins its own
server as any host's client does. The other machines keep their games
running and only move their connections (network_client_manager.c:
network_game_client_port_move_to_host), each saying which machine it is
(the rejoin message below). The new host then tells every machine all of
the game again, as a machine that joins a game in progress gets it: each
client lets go of what the old host told it (network_distributed_host_
changed) and says its ready again, which the new host - every machine new
to it - answers with every object, the inventories, the statistics, the
game type's state and Halo 3's own (appearance, equipment). What a client
already has at the same index is kept. (A wire layout with checkpoint
epochs: the new host's is the old host's plus one, its boundary sent at
each ready.)

The old host's machine, and any machine that has not come within
H3HM_REJOIN_WAIT, leaves the game as a machine that timed out does: its
players quit, their units die, what they carried drops.

Not yet: internet games (a tunnel belongs to one host and one joiner:
p2p.c), bots (they leave with the host that ran them), the lobby and the
scores (left as before).

HALO_H3_HOST_MIGRATION_LOG=1: every roster sent and heard, in the log.
*/

#include "cseries.h"
#include "math/real_math.h"
#include "networking/network_game_globals.h"
#include "networking/network_game_manager.h"
#include "networking/network_client_manager.h"
#include "networking/network_connection.h"
#include "bungie_net/network/transport_address_constants.h"
#include "main/main.h"
#include "game/game_engine.h"
#include "interface/player_ui.h"
#include "game/game.h"
#include "objects/objects.h"

#include "network_distributed.h"
#include "halo2_mode.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

enum
{
	H3HM_VERSION = 1,
	H3HM_ENTRY_SIZE = 16,
	/* (the machines a roster names: every machine of a 16 player game, each on its own) */
	H3HM_MACHINES = 24,
	/* (how many of them are in the order) */
	H3HM_CANDIDATES = 4,
	/* (the roster every this many ticks, and at once when it changes) */
	H3HM_ROSTER_TICKS = 150,
	/* (a client: how long the machine it moved to may take to answer, in milliseconds) */
	H3HM_ANSWER_WAIT = 6000,
	/* (the new host: how long a machine of the game may take to come, in milliseconds) */
	H3HM_REJOIN_WAIT = 15000,
	/* (a round trip's step in the order, in milliseconds: machines within one step are alike) */
	H3HM_ROUND_TRIP_STEP = 30,

	/* an entry's kind (its first byte) */
	H3HM_ENTRY_GAME = 1,
	H3HM_ENTRY_MACHINE = 2,
	H3HM_ENTRY_OFFER = 3,

	/* the rejoin message's size: the header's eight bytes, then "H3HM", the version, the machine, two of 0,
	the key's eight */
	H3HM_REJOIN_SIZE = 24,

	H3HM_NOT_IN_ORDER = 0xFF,
	/* (a client: a connection to the machine that should be the host is tried again this often, in
	milliseconds, until H3HM_ANSWER_WAIT: that machine may find the host gone a moment later than this one) */
	H3HM_CONNECT_INTERVAL = 250,
	/* (the main menu's "failed to join" error: a game left for the host's build, not for a host lost) */
	H3HM_ERROR_FAILED_TO_JOIN = 7,
};

enum
{
	_h3hm_idle,
	/* a client: moved to another machine, waiting for it to answer as the host */
	_h3hm_moving,
	/* the new host: waiting for the game's machines to come */
	_h3hm_gathering,
};

struct h3hm_machine
{
	unsigned char machine_index;
	/* its place in the order (0 first), or H3HM_NOT_IN_ORDER */
	unsigned char order;
	/* host byte order */
	unsigned long address;
	unsigned short port;
};

struct h3hm_message
{
	struct distributed_message_header header;
	unsigned char entries[1 + H3HM_MACHINES][H3HM_ENTRY_SIZE];
};

void platform_log(char const *format, ...);
unsigned long system_milliseconds(void);
int config_boolean(char const *name);
boolean halo3_mode_active(void);
boolean h3_level_direct_loaded(void);
boolean dedicated_server_active(void);
boolean game_in_progress(void);
long game_time_get(void);
void guide_toast(char const *title, char const *line);
void transport_get_nonce(void *nonce, long size);
short distributed_client_machines(long *machine_indices, short maximum);
long distributed_host_silent_milliseconds(void);
void display_error_when_main_menu_loaded(short error_code);
short ui_widget_port_take_main_menu_error(void);
void h3_net_took_over(void);

/* (network_server_manager.c, network_client_manager.c, player_queues_new.c, network_distributed.c) */
struct network_game_server_client_machine;
boolean network_game_server_port_adopt_game(struct network_game const *game, long update_number);
boolean network_game_server_port_adopt_connection(struct network_game_server_client_machine *connected, long machine_index);
unsigned long network_game_server_port_machine_address(long machine_index);
boolean network_game_server_port_machine_is_virtual(long machine_index);
void network_game_server_port_remove_virtual_machine(long machine_index);
word network_game_server_local_port(void);
boolean network_game_client_port_move_to_host(unsigned long address, word port);
boolean network_game_client_port_in_game(void);
long update_server_port_take_over(void);
long network_distributed_machine_round_trip(long machine_index);
boolean network_distributed_machine_is_ready(long machine_index);
void network_distributed_take_over(void);
void network_distributed_host_changed(void);
boolean network_distributed_client_send_reliably(void *message, word size);

extern unsigned long halo_map_generation;

static struct
{
	short state;
	/* the game's key: made by its first host, kept by every host after it */
	unsigned char key[8];
	boolean key_known;
	unsigned long key_generation;

	/* the host: the machines that offered to take the game over, what the last roster said, and when it went */
	boolean offered[HALO_PORT_MAXIMUM_NETWORK_MACHINES];
	unsigned char sent[1 + H3HM_MACHINES][H3HM_ENTRY_SIZE];
	short sent_count;
	long sent_time;

	/* a client: the host's last roster (of the map loaded when it came) */
	struct h3hm_machine machines[H3HM_MACHINES];
	short machine_count;
	short host_machine_index;
	boolean roster_known;
	unsigned long roster_generation;
	unsigned long offer_time;

	/* a migration under way: the places in the order tried, since when the current one is waited for,
	the machine tried, and whether its roster has come (it is the host) */
	unsigned long tried;
	unsigned long since;
	boolean answered;
	short target_machine_index;
	unsigned long target_address;
	unsigned short target_port;
	/* (a connection to the machine tried was made, and when one was last tried) */
	boolean connected;
	unsigned long tried_at;

	/* the new host: the machines still to come, the old host's machine, and when they are given up on */
	boolean expected[HALO_PORT_MAXIMUM_NETWORK_MACHINES];
	short old_host_machine_index;
	unsigned long gather_since;
} h3hm;

static boolean h3hm_log(void)
{
	static int on = -1;

	if (on < 0)
		on = getenv("HALO_H3_HOST_MIGRATION_LOG") != NULL && atoi(getenv("HALO_H3_HOST_MIGRATION_LOG")) != 0;
	return on != 0;
}

/* a Halo 3 level's game in Halo 3 mode with the setting on, this copy not a dedicated server */
static boolean h3hm_on(void)
{
	return halo3_mode_active() && h3_level_direct_loaded() && !dedicated_server_active() &&
		config_boolean("network.host_migration");
}

unsigned short h3_host_migration_entry_size(void)
{
	return H3HM_ENTRY_SIZE;
}

static void h3hm_say(char const *line)
{
	platform_log("h3 host migration: %s", line);
	guide_toast("HALO 3", line);
}

/* the name of a machine's first player in the game as this machine has it */
static void h3hm_machine_name(struct network_game *game, long machine_index, char *name, size_t size)
{
	long index;
	size_t c;

	snprintf(name, size, "Another player");
	for (index = 0; game && index < (long)NUMBEROF(game->players); index++)
	{
		struct network_player *player = &game->players[index];

		if (!network_player_is_valid(player) || player->machine_index != machine_index || !player->name[0])
			continue;
		for (c = 0; c + 1 < size && c < NUMBEROF(player->name) && player->name[c]; c++)
			name[c] = player->name[c] < 0x80 ? (char)player->name[c] : '?';
		name[c] = 0;
		return;
	}
}

/* (the log) every five seconds, what a migration has to keep: the clock, the players' units and the map's objects */
static void h3hm_log_state(void)
{
	static long said = NONE;
	struct object_iterator iterator;
	long tick = game_time_get(), limit = game_variant_options_get()->time_limit;
	int bipeds = 0, vehicles = 0, weapons = 0, equipment = 0;

	if (!h3hm_log() || !halo3_mode_active() || !h3_level_direct_loaded() || tick % 150 || tick == said)
		return;
	said = tick;
	object_iterator_new(&iterator, _object_mask_biped | _object_mask_vehicle | _object_mask_weapon | _object_mask_equipment, 0);
	while (object_iterator_next(&iterator))
	{
		switch (object_get(iterator.index)->object.type)
		{
		case _object_type_biped: bipeds++; break;
		case _object_type_vehicle: vehicles++; break;
		case _object_type_weapon: weapons++; break;
		default: equipment++; break;
		}
	}
	platform_log("h3 host migration: tick %ld: state: %s, time limit %ld min, %ld ticks left, game %s; "
		"%d bipeds, %d vehicles, %d weapons, %d equipment", tick,
		game_connection() == _game_connection_network_server ? "host" : "client", limit,
		limit > 0 ? limit * 60L * TICKS_PER_SECOND - tick : -1L, game_engine_running() ? "running" : "over",
		bipeds, vehicles, weapons, equipment);
}

/* ---------- the host: the roster */

static void h3hm_key_make(void)
{
	if (h3hm.key_known && h3hm.key_generation == halo_map_generation)
		return;
	transport_get_nonce(h3hm.key, sizeof(h3hm.key));
	h3hm.key_known = TRUE;
	h3hm.key_generation = halo_map_generation;
}

static void h3hm_entry_machine(unsigned char *entry, long machine_index, unsigned char order, unsigned long address,
	unsigned short port)
{
	memset(entry, 0, H3HM_ENTRY_SIZE);
	entry[0] = H3HM_ENTRY_MACHINE;
	entry[1] = (unsigned char)machine_index;
	entry[2] = order;
	entry[4] = (unsigned char)(address >> 24);
	entry[5] = (unsigned char)(address >> 16);
	entry[6] = (unsigned char)(address >> 8);
	entry[7] = (unsigned char)address;
	entry[8] = (unsigned char)(port & 0xFF);
	entry[9] = (unsigned char)(port >> 8);
}

/* the machines that still have to come, or the old host's still in the game: no roster yet */
static boolean h3hm_gathering(void)
{
	return h3hm.state == _h3hm_gathering;
}

static void h3hm_gather_tick(void);

/* (network_distributed.c, the host's tick) */
void h3_host_migration_host_tick(void)
{
	struct h3hm_message message;
	long machine_indices[HALO_PORT_MAXIMUM_NETWORK_MACHINES];
	long order_machines[H3HM_CANDIDATES], order_trips[H3HM_CANDIDATES];
	short machine_count, count = 0, order_count = 0, index, place;
	struct network_game_client *client = global_network_game_client_get();

	h3hm_log_state();
	if (!h3hm_on() || !global_network_game_server_get() || !client || network_game_is_splitscreen_local())
		return;
	/* (the roster goes on meanwhile: a machine that came knows by it that this one is the host) */
	if (h3hm_gathering())
		h3hm_gather_tick();
	h3hm_key_make();
	/* (an offer is its machine's: gone with its connection) */
	for (index = 0; index < HALO_PORT_MAXIMUM_NETWORK_MACHINES; index++)
	{
		if (h3hm.offered[index] && !network_game_server_port_machine_address(index))
			h3hm.offered[index] = FALSE;
	}
	machine_count = distributed_client_machines(machine_indices, HALO_PORT_MAXIMUM_NETWORK_MACHINES);
	/* (the order: the machines that offered and have the game, by their round trip in steps, then by index;
	distributed_client_machines lists them by index) */
	for (index = 0; index < machine_count; index++)
	{
		long machine_index = machine_indices[index];
		long trip;

		if (machine_index < 0 || machine_index >= HALO_PORT_MAXIMUM_NETWORK_MACHINES ||
			!network_game_server_port_machine_address(machine_index))
		{
			continue;
		}
		if (!h3hm.offered[machine_index] || !network_distributed_machine_is_ready(machine_index))
			continue;
		trip = network_distributed_machine_round_trip(machine_index);
		trip = trip == NONE ? 0x7FFF : trip / H3HM_ROUND_TRIP_STEP;
		for (place = order_count; place > 0 && order_trips[place - 1] > trip; place--)
		{
			if (place < H3HM_CANDIDATES)
			{
				order_machines[place] = order_machines[place - 1];
				order_trips[place] = order_trips[place - 1];
			}
		}
		if (place < H3HM_CANDIDATES)
		{
			order_machines[place] = machine_index;
			order_trips[place] = trip;
			if (order_count < H3HM_CANDIDATES)
				order_count++;
		}
	}
	memset(message.entries, 0, sizeof(message.entries));
	message.entries[0][0] = H3HM_ENTRY_GAME;
	message.entries[0][1] = H3HM_VERSION;
	message.entries[0][2] = (unsigned char)order_count;
	message.entries[0][3] = (unsigned char)network_game_client_get_machine_index(client);
	memcpy(&message.entries[0][4], h3hm.key, sizeof(h3hm.key));
	count = 1;
	for (index = 0; index < machine_count && count < 1 + H3HM_MACHINES; index++)
	{
		long machine_index = machine_indices[index];
		unsigned long address = machine_index >= 0 && machine_index < HALO_PORT_MAXIMUM_NETWORK_MACHINES ?
			network_game_server_port_machine_address(machine_index) : 0;
		unsigned char order = H3HM_NOT_IN_ORDER;

		if (!address)
			continue;
		for (place = 0; place < order_count; place++)
		{
			if (order_machines[place] == machine_index)
				order = (unsigned char)place;
		}
		/* (a machine that takes the game over listens where every host does) */
		h3hm_entry_machine(message.entries[count++], machine_index, order, address, network_game_server_local_port());
	}
	/* (the same as the last, and not yet time for it again: nothing) */
	if (count == h3hm.sent_count && !memcmp(message.entries, h3hm.sent, (size_t)count * H3HM_ENTRY_SIZE) &&
		game_time_get() >= h3hm.sent_time && game_time_get() - h3hm.sent_time < H3HM_ROSTER_TICKS)
	{
		return;
	}
	memcpy(h3hm.sent, message.entries, sizeof(h3hm.sent));
	h3hm.sent_count = count;
	h3hm.sent_time = game_time_get();
	/* (a game of this machine alone has nobody to tell) */
	if (count < 2)
		return;
	if (h3hm_log())
	{
		platform_log("h3 host migration: tick %ld: roster sent: %d machine(s), %d in the order (first: machine %ld)",
			(long)game_time_get(), (int)count - 1, (int)order_count, order_count ? order_machines[0] : -1L);
	}
	distributed_send(&message, _distributed_message_h3_host_migration, count,
		(word)(sizeof(message.header) + (size_t)count * H3HM_ENTRY_SIZE), _distributed_to_clients_reliably);
}

/* ---------- a client: the roster heard, its offer */

static struct h3hm_machine const *h3hm_in_order(short place)
{
	short index;

	for (index = 0; index < h3hm.machine_count; index++)
	{
		if (h3hm.machines[index].order == place)
			return &h3hm.machines[index];
	}
	return NULL;
}

static boolean h3hm_roster_usable(void)
{
	return h3hm.roster_known && h3hm.roster_generation == halo_map_generation && h3hm.key_known &&
		h3hm_in_order(0) != NULL;
}

/* (network_distributed.c) a message of the kind: the host's roster, on a client; a client's offer, on the host */
void h3_host_migration_handle(void const *entries, short count, long machine_index)
{
	unsigned char const *bytes = (unsigned char const *)entries;
	struct network_game_client *client = global_network_game_client_get();
	short index, own_order = H3HM_NOT_IN_ORDER;
	long own_machine_index;

	if (count < 1 || !halo3_mode_active() || !h3_level_direct_loaded())
		return;
	if (machine_index != NONE)
	{
		/* (the host: a client offers to take the game over) */
		if (bytes[0] != H3HM_ENTRY_OFFER || bytes[1] != H3HM_VERSION || !global_network_game_server_get() ||
			machine_index < 0 || machine_index >= HALO_PORT_MAXIMUM_NETWORK_MACHINES || !h3hm_on())
		{
			return;
		}
		if (!h3hm.offered[machine_index])
			platform_log("h3 host migration: machine %ld offers to take the game over", machine_index);
		h3hm.offered[machine_index] = TRUE;
		return;
	}
	if (!network_game_distributed_client() || !client || bytes[0] != H3HM_ENTRY_GAME || bytes[1] != H3HM_VERSION)
		return;
	own_machine_index = network_game_client_get_machine_index(client);
	memcpy(h3hm.key, &bytes[4], sizeof(h3hm.key));
	h3hm.key_known = TRUE;
	h3hm.key_generation = halo_map_generation;
	h3hm.host_machine_index = bytes[3];
	/* (the roster of the machine this one moved to: it is the host) */
	if (h3hm.state == _h3hm_moving && h3hm.connected && h3hm.host_machine_index == h3hm.target_machine_index)
		h3hm.answered = TRUE;
	h3hm.machine_count = 0;
	for (index = 1; index < count && h3hm.machine_count < H3HM_MACHINES; index++)
	{
		unsigned char const *entry = bytes + (size_t)index * H3HM_ENTRY_SIZE;
		struct h3hm_machine *machine;

		if (entry[0] != H3HM_ENTRY_MACHINE)
			continue;
		machine = &h3hm.machines[h3hm.machine_count++];
		machine->machine_index = entry[1];
		machine->order = entry[2];
		machine->address = (unsigned long)entry[4] << 24 | (unsigned long)entry[5] << 16 | (unsigned long)entry[6] << 8 |
			(unsigned long)entry[7];
		machine->port = (unsigned short)(entry[8] | entry[9] << 8);
		if (machine->machine_index == own_machine_index)
			own_order = machine->order;
	}
	h3hm.roster_known = TRUE;
	h3hm.roster_generation = halo_map_generation;
	if (h3hm_log())
	{
		struct h3hm_machine const *first = h3hm_in_order(0);

		platform_log("h3 host migration: tick %ld: roster heard: %d machine(s), host machine %d, first in the order: machine %d",
			(long)game_time_get(), (int)h3hm.machine_count, (int)h3hm.host_machine_index, first ? (int)first->machine_index : -1);
	}
	/* (this machine would take the game over, and the host does not have it in the order: its offer, no more
	than once in two seconds - a machine past the order's length stays out of it) */
	if (h3hm_on() && own_order == H3HM_NOT_IN_ORDER && system_milliseconds() - h3hm.offer_time > 2000)
	{
		struct h3hm_message offer;

		h3hm.offer_time = system_milliseconds() | 1;
		memset(offer.entries, 0, sizeof(offer.entries));
		offer.entries[0][0] = H3HM_ENTRY_OFFER;
		offer.entries[0][1] = H3HM_VERSION;
		distributed_send(&offer, _distributed_message_h3_host_migration, 1,
			(word)(sizeof(offer.header) + H3HM_ENTRY_SIZE), _distributed_to_host_reliably);
	}
}

/* ---------- the move */

/* this machine's client tells the host it has just connected to which machine of the game it is */
static boolean h3hm_send_rejoin(long machine_index)
{
	union
	{
		struct distributed_message_header header;
		unsigned char bytes[H3HM_REJOIN_SIZE];
	} message;

	memset(&message, 0, sizeof(message));
	message.header.type = _distributed_message_h3_host_migration;
	message.header.count = 0;
	message.header.game_time = game_time_get();
	build_message_header(&message.header.header, H3HM_REJOIN_SIZE, 2, 0);
	memcpy(&message.bytes[8], "H3HM", 4);
	message.bytes[12] = H3HM_VERSION;
	message.bytes[13] = (unsigned char)machine_index;
	memcpy(&message.bytes[16], h3hm.key, sizeof(h3hm.key));
	return network_distributed_client_send_reliably(&message, H3HM_REJOIN_SIZE);
}

/* this machine becomes the host of the game it is in */
static boolean h3hm_take_over(void)
{
	struct network_game_client *client = global_network_game_client_get();
	struct network_game *game = network_game_client_get_game(client);
	long own_machine_index = network_game_client_get_machine_index(client);
	long update_number;
	long index;

	network_game_accept_remote_connections(TRUE);
	if (!create_global_network_game_server())
	{
		platform_log("h3 host migration: this machine cannot host the game (its port is taken?)");
		network_game_accept_remote_connections(FALSE);
		return FALSE;
	}
	update_number = update_server_port_take_over();
	if (update_number == NONE || !network_game_server_port_adopt_game(game, update_number))
	{
		platform_log("h3 host migration: this machine's server did not take the game");
		dispose_global_network_game_server();
		network_game_accept_remote_connections(FALSE);
		return FALSE;
	}
	game_connection_set(_game_connection_network_server);
	/* (and what a machine that hosts has set from its lobby: the map and the game type its server goes back to
	the lobby with when this game is over - network_game_server_reset_to_pregame takes them from the playlist's
	stage, empty on a machine that only ever joined) */
	main_set_multiplayer_map_name(game->map.name);
	player_ui_set_game_variant(&game->variant);
	player_ui_set_game_variant_options(&game->variant_options);
	game_engine_playlist_initialize();
	network_distributed_take_over();
	h3_net_took_over();
	memset(h3hm.expected, 0, sizeof(h3hm.expected));
	for (index = 0; index < HALO_PORT_MAXIMUM_NETWORK_MACHINES; index++)
		h3hm.expected[index] = network_game_server_port_machine_is_virtual(index);
	h3hm.old_host_machine_index = h3hm.host_machine_index;
	h3hm.gather_since = system_milliseconds();
	h3hm.state = _h3hm_gathering;
	memset(h3hm.offered, 0, sizeof(h3hm.offered));
	h3hm.sent_count = 0;
	h3hm.roster_known = FALSE;
	/* (its own client, as a host's joins its own server: over this machine's loopback) */
	if (!network_game_client_port_move_to_host(IPV4_LOOPBACK_ADDRESS, network_game_server_local_port()) ||
		!h3hm_send_rejoin(own_machine_index))
	{
		platform_log("h3 host migration: this machine's client did not reach its own server");
		return FALSE;
	}
	platform_log("h3 host migration: tick %ld: this machine (machine %ld) is the host now; update #%ld",
		(long)game_time_get(), own_machine_index, update_number);
	h3hm_say("You are now the host.");
	return TRUE;
}

/* (a client, moving) a connection to the machine that should be the host, and this machine's rejoin over it */
static void h3hm_connect(void)
{
	struct network_game_client *client = global_network_game_client_get();

	h3hm.tried_at = system_milliseconds();
	if (!client || !network_game_client_port_move_to_host(h3hm.target_address, h3hm.target_port) ||
		!h3hm_send_rejoin(network_game_client_get_machine_index(client)))
	{
		return;
	}
	h3hm.connected = TRUE;
	network_distributed_host_changed();
	platform_log("h3 host migration: tick %ld: connected to machine %d after %lu ms", (long)game_time_get(),
		(int)h3hm.target_machine_index, system_milliseconds() - h3hm.since);
}

/* down the order from the first place not tried: TRUE once this machine is the host, or has connected to the
machine that should be */
static boolean h3hm_next(void)
{
	struct network_game_client *client = global_network_game_client_get();
	long own_machine_index = client ? network_game_client_get_machine_index(client) : NONE;
	short place;

	for (place = 0; place < H3HM_CANDIDATES; place++)
	{
		struct h3hm_machine const *machine = h3hm_in_order(place);

		if (!machine)
			break;
		if (h3hm.tried & (1UL << place))
			continue;
		h3hm.tried |= 1UL << place;
		h3hm.target_machine_index = machine->machine_index;
		if (machine->machine_index == own_machine_index)
		{
			if (h3hm_take_over())
				return TRUE;
			/* (half way: a server made and the role turned, but no connection to it: the game cannot go on here) */
			if (global_network_game_server_get())
				return FALSE;
			continue;
		}
		platform_log("h3 host migration: tick %ld: moving to machine %d (place %d in the order)", (long)game_time_get(),
			(int)machine->machine_index, (int)place);
		h3hm.target_address = machine->address;
		h3hm.target_port = machine->port;
		h3hm.since = system_milliseconds();
		h3hm.state = _h3hm_moving;
		h3hm.connected = FALSE;
		h3hm.answered = FALSE;
		h3hm_connect();
		return TRUE;
	}
	return FALSE;
}

/* (main.c: a client's frame failed in a network game - its host is gone) TRUE: the game goes on, this machine
its host or on its way to the machine that is; FALSE: the game is left, as it always was */
boolean h3_host_migration_host_lost(void)
{
	struct network_game_client *client = global_network_game_client_get();
	short error;

	if (!h3hm_on() || !client || global_network_game_server_get() || !game_in_progress() ||
		!network_game_client_port_in_game() || (h3hm.state == _h3hm_idle && !h3hm_roster_usable()))
	{
		return FALSE;
	}
	/* (the error the failed frame queued for the main menu: forgotten if the game goes on) */
	error = ui_widget_port_take_main_menu_error();
	if (error == H3HM_ERROR_FAILED_TO_JOIN)
	{
		display_error_when_main_menu_loaded(error);
		return FALSE;
	}
	if (h3hm.state == _h3hm_moving && !h3hm.connected && system_milliseconds() - h3hm.since < H3HM_ANSWER_WAIT)
	{
		/* (not listening yet: again in a moment) */
		if (system_milliseconds() - h3hm.tried_at >= H3HM_CONNECT_INTERVAL)
			h3hm_connect();
		return TRUE;
	}
	if (h3hm.state == _h3hm_idle)
	{
		h3hm.tried = 0;
		h3hm_say("Host left. Finding a new host...");
	}
	else if (h3hm.state == _h3hm_moving)
	{
		platform_log("h3 host migration: machine %d %s", (int)h3hm.target_machine_index,
			h3hm.connected ? "closed the connection" : "could not be reached");
	}
	if (!h3hm_next())
	{
		platform_log("h3 host migration: nobody in the order could take the game over: the game is left");
		h3hm.state = _h3hm_idle;
		if (error != NONE)
			display_error_when_main_menu_loaded(error);
		return FALSE;
	}
	return TRUE;
}

/* (network_distributed.c, a client's tick) the machine this one moved to: the host once its roster came;
passed over when it has not answered in time */
void h3_host_migration_client_tick(void)
{
	char name[32], line[96];

	h3hm_log_state();
	if (h3hm.state != _h3hm_moving)
		return;
	if (h3hm.answered)
	{
		struct network_game_client *client = global_network_game_client_get();

		h3hm_machine_name(client ? network_game_client_get_game(client) : NULL, h3hm.target_machine_index, name, sizeof(name));
		snprintf(line, sizeof(line), "%s is now the host.", name);
		platform_log("h3 host migration: tick %ld: machine %d answered as the host after %lu ms", (long)game_time_get(),
			(int)h3hm.target_machine_index, system_milliseconds() - h3hm.since);
		h3hm_say(line);
		h3hm.state = _h3hm_idle;
		h3hm.tried = 0;
		return;
	}
	if (!h3hm.connected || system_milliseconds() - h3hm.since < H3HM_ANSWER_WAIT)
		return;
	platform_log("h3 host migration: machine %d did not answer as the host in %d s", (int)h3hm.target_machine_index,
		(int)(H3HM_ANSWER_WAIT / 1000));
	if (!h3hm_next())
	{
		platform_log("h3 host migration: nobody in the order could take the game over: the game is left");
		h3hm.state = _h3hm_idle;
		display_error_when_main_menu_loaded(6);
		network_game_abort();
	}
}

/* ---------- the new host: the game's machines come */

/* (network_server_message_handler.c: a message of the distributed netcode's from a connection that has not
joined) the rejoin of a machine of the game this machine took over: its connection takes that machine's place.
FALSE: a rejoin this host refuses (the connection is dropped); TRUE otherwise (any other message, left as it
always was: unread) */
boolean h3_host_migration_rejoin_message(struct network_game_server_client_machine *machine, void const *message, long size)
{
	unsigned char const *bytes = (unsigned char const *)message;
	long machine_index;

	if (size != H3HM_REJOIN_SIZE || bytes[2] != _distributed_message_h3_host_migration || memcmp(&bytes[8], "H3HM", 4) ||
		!halo3_mode_active() || !h3_level_direct_loaded())
	{
		return TRUE;
	}
	machine_index = bytes[13];
	if (!h3hm_on() || h3hm.state != _h3hm_gathering || bytes[12] != H3HM_VERSION || !h3hm.key_known ||
		memcmp(&bytes[16], h3hm.key, sizeof(h3hm.key)) || machine_index >= HALO_PORT_MAXIMUM_NETWORK_MACHINES ||
		!h3hm.expected[machine_index] || !network_game_server_port_adopt_connection(machine, machine_index))
	{
		platform_log("h3 host migration: a rejoin as machine %ld refused", machine_index);
		return FALSE;
	}
	h3hm.expected[machine_index] = FALSE;
	platform_log("h3 host migration: tick %ld: machine %ld is back, %lu ms after this machine took the game over",
		(long)game_time_get(), machine_index, system_milliseconds() - h3hm.gather_since);
	return TRUE;
}

/* (the new host's tick) once every machine but the old host's has come, or the wait is over: the old host's
machine and those that did not come leave the game */
static void h3hm_gather_tick(void)
{
	boolean waiting = FALSE;
	long index;

	for (index = 0; index < HALO_PORT_MAXIMUM_NETWORK_MACHINES; index++)
	{
		if (h3hm.expected[index] && index != h3hm.old_host_machine_index)
			waiting = TRUE;
	}
	if (waiting && system_milliseconds() - h3hm.gather_since < H3HM_REJOIN_WAIT)
		return;
	for (index = 0; index < HALO_PORT_MAXIMUM_NETWORK_MACHINES; index++)
	{
		if (!h3hm.expected[index])
			continue;
		h3hm.expected[index] = FALSE;
		if (!network_game_server_port_machine_is_virtual(index))
			continue;
		platform_log("h3 host migration: tick %ld: machine %ld leaves the game (%s)", (long)game_time_get(), index,
			index == h3hm.old_host_machine_index ? "the old host" : "it did not come to the new host");
		network_game_server_port_remove_virtual_machine(index);
	}
	platform_log("h3 host migration: tick %ld: the game goes on with this machine as its host (%lu ms)",
		(long)game_time_get(), system_milliseconds() - h3hm.gather_since);
	h3hm.state = _h3hm_idle;
	h3hm.tried = 0;
}
