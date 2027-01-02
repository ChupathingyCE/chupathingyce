/*
NETWORK_SESSION_HALO2.C

Halo 2's System Link session for the game (network_halo2.h): the link,
the gateway, the observer and Kirk's session (network_session_game_halo2.h)
set up from the environment and run once a frame; this machine's players
in the session; and the synchronous game on the session's channels.

The session is Kirk's c_network_game_session: the joining machine's
System Link search finds the host's session (broadcast-search, answered
by broadcast-reply with the session's description), its channel (the
observer's) finds the host's address, the join goes out of band
(join-request) until the host admits the machine, and the host's roster
and settings (membership-update, parameters-update) make it a member; it
reports its machine (peer-properties) and asks for a place for its player
(player-add). Leaving is leave-session, answered by leave-acknowledge; a
host that goes hands the session to a peer first, and the peers of a lost
host elect one; the new host goes on with the game. The game starts and
ends through the session's modes (the session's manager, below). The
observer keeps a channel to each other
member, tries again on the Xbox's schedule, and paces each connection's
packets. The host puts the game's roster in the settings before the start
and every machine plays that roster.

What is ours until the rest comes over: the host assigns each player the
properties it asks for (the Xbox's game session manager sets teams); a
new host goes on with the ticks it has, sending the others the ones they
lack, where the Xbox's world restarts and sends a saved game.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "network_halo2.h"
#include "network_session_game_halo2.h"
#include "network_lobby_halo2.h"
#include "por2/por2_halo2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

void platform_log(char const *format, ...);
unsigned long system_milliseconds(void);
void Sleep(unsigned long milliseconds);

#ifndef NONE
#define NONE -1
#endif

enum
{
	SESSION_MAXIMUM_MEMBERS = NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION,
	SESSION_LEAVE_MILLISECONDS = 30000, /* K's handoff can take 25 seconds */
	SESSION_END_MILLISECONDS = 3000, /* (ours) the host's wait for the post-game acknowledgements */
	SESSION_LOCAL_RETRY_MILLISECONDS = 1000, /* K network_session_interface_add_user's retry */
	SESSION_OWNER_INDEX = 0, /* K the party session's owner slot */
};

enum
{
	_session_role_none,
	_session_role_host,
	_session_role_peer,
	/* (ours) HALO_H2_NET=menu: the network up (K g_network_subsystems_running) and no party yet; the menus host,
	browse and join (network_lobby_halo2.h), and a party left brings the machine back here */
	_session_role_idle,
};

static char const *const connection_state_names[] =
{
	"free", "initialized", "closed", "connecting", "establishing", "established",
};

/* (the host's) a machine in the synchronous game, by its machine address:
the member indices move as machines leave */
struct session_machine
{
	unsigned char valid;
	unsigned char in_game; /* sent the synchronous join */
	struct network_halo2_machine_address machine;
	int32_t acknowledged; /* the last tick it applied */
	/* its players' last actions (K s_simulation_world_player's action for a remote synchronous player) */
	struct simulation_halo2_player_action actions[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE];
	uint32_t action_mask;
	int32_t action_time[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE];
	int32_t action_sequence;
	/* (a new host's) asked where its game stands, not answered yet */
	unsigned char resuming;
	int32_t resume_time;
};

static struct
{
	int role;
	struct network_halo2_message_table table;
	struct network_halo2_link link;
	struct network_halo2_message_gateway gateway;
	struct network_halo2_observer observer;
	struct network_halo2_game_session game;
	struct network_halo2_member_identity local_identity;
	struct network_halo2_member_identity host_identity;
	struct network_halo2_xuid local_player;
	uint16_t local_name[NETWORK_HALO2_PLAYER_NAME_LENGTH];
	/* K the player slot's team (s_player_slot_view::team, 0 after player_slot_reset, NONE for no team) */
	int32_t local_team;
	char outcome[32];
	int32_t local_requests_time;
	int32_t local_requests_version;
	unsigned char joined;
	unsigned char searching; /* (a peer) for the host's session, before the join */
	unsigned char browsing; /* (the menus) the squad browser's search (K session_search_menu_open) */
	unsigned char menu; /* (ours) HALO_H2_NET=menu: the menus host and join */
	struct network_halo2_address search_address;
	unsigned char host_channel_logged;
	unsigned char debug;
	int32_t debug_time;
	/* (the log's) the roster last logged */
	int32_t logged_members, logged_players, logged_version;
	struct network_halo2_member_identity logged_identities[SESSION_MAXIMUM_MEMBERS];
	int32_t joins, leaves;
	/* (the synchronous game) */
	int32_t players_to_start; /* the host's: members before the first tick (HALO_H2_NET_PLAYERS) */
	unsigned char game_started;
	int32_t next_update; /* the peer's: the tick it takes next */
	int32_t queue_first, queue_count;
	int32_t action_sequence;
	int32_t updates_sent, updates_applied, updates_dropped;
	struct session_machine machines[SESSION_MAXIMUM_MEMBERS];
	int32_t game_time; /* (the game time at the last tick begun: K g_game_time_globals->game_time) */
	int32_t remote_actions_stored;
	/* (the host's) the machines in the game its updates last gave */
	uint32_t machine_list_mask;
	unsigned char machine_list_sent;
	struct network_halo2_machine_address machine_list[SESSION_MAXIMUM_MEMBERS];
	/* (the log's) the session's state and host last logged */
	int32_t logged_state;
	struct network_halo2_member_identity logged_host;
	unsigned char handed_off; /* (a host) it gave the session to another machine */
	unsigned char took_over; /* (a peer) the session made it the host, mid-game */
	int32_t next_tick; /* (a host that took over) the game's next tick */
} session;

/* the session's manager (below) */
enum
{
	_manager_state_none, /* K _session_manager_state_none */
	_manager_state_pre_game,
	_manager_state_start_game,
	_manager_state_in_game,
	_manager_state_post_game,
	MANAGER_STATE_COUNT,
};

enum
{
	MANAGER_COUNTDOWN_LEAST_SECONDS = 3, /* K k_countdown_least_seconds (session_lobby.h) */
	MANAGER_MILLISECONDS_PER_SECOND = 1000, /* K k_milliseconds_per_second */
};

static char const *const manager_state_names[MANAGER_STATE_COUNT] =
{
	"none", "pre-game", "start-game", "in-game", "post-game",
};

static char const *const session_mode_names[] =
{
	"none", "lobby", "start-game", "start-game (alternate)", "in-game", "post-game",
};

static struct
{
	int32_t state;
	unsigned char change_pending;
	int32_t requested_state;
	/* pre-game (K c_session_state_pre_game) */
	int32_t last_countdown_seconds;
	int32_t countdown_tick_time;
	/* start-game (K c_session_state_start_game) */
	unsigned char has_attempted_handoff;
	/* in-game (K c_session_state_in_game): the game it launched */
	int32_t game_id_low, game_id_high;
	unsigned char launched;
	/* (the log's) */
	int32_t logged_mode, logged_countdown, logged_acks;
} manager;

/* the peer's queue of the host's ticks, oldest first (K s_simulation_block) */
enum { SESSION_TICK_QUEUE = 256 };
static struct simulation_halo2_block tick_queue[SESSION_TICK_QUEUE];
/* (ours) the ticks this machine ran last, by tick number: a machine that takes over as host sends the others the
ones they missed */
static struct simulation_halo2_block tick_history[SESSION_TICK_QUEUE];
static unsigned char tick_history_valid[SESSION_TICK_QUEUE];

static void tick_history_store(struct simulation_halo2_block const *block)
{
	tick_history[(uint32_t)block->tick_sequence % SESSION_TICK_QUEUE] = *block;
	tick_history_valid[(uint32_t)block->tick_sequence % SESSION_TICK_QUEUE] = 1;
}

static struct simulation_halo2_block const *tick_history_find(int32_t tick)
{
	uint32_t slot = (uint32_t)tick % SESSION_TICK_QUEUE;

	return tick >= 0 && tick_history_valid[slot] && tick_history[slot].tick_sequence == tick ? &tick_history[slot] : NULL;
}

/* ---------- helpers */

static void word_string_from(uint16_t *words, int32_t count, char const *text)
{
	int32_t i;

	for (i = 0; i < count - 1 && text[i]; i++)
		words[i] = (unsigned char)text[i];
	for (; i < count; i++)
		words[i] = 0;
}

static void word_string_to(char *text, int32_t size, uint16_t const *words, int32_t count)
{
	int32_t i;

	for (i = 0; i < size - 1 && i < count && words[i]; i++)
		text[i] = words[i] < 0x80 ? (char)words[i] : '?';
	text[i] = 0;
}

static char const *address_text(struct network_halo2_address const *address)
{
	static char text[24];

	return network_transport_halo2_address_text(address, text);
}

/* a member's address as the log gives it: its machine's gateway */
static char const *identity_text(struct network_halo2_member_identity const *identity)
{
	struct network_halo2_address address;

	network_halo2_security_find_address(NONE, 0, NETWORK_HALO2_MESSAGE_GATEWAY_PORT, identity, &address);
	return address_text(&address);
}

static struct network_halo2_session_membership const *membership(void)
{
	return &session.game.membership;
}

static int session_live(void)
{
	return network_halo2_session_is_live(&session.game);
}

static int member_count(void)
{
	return session_live() ? membership()->member_count : 0;
}

static int player_count(void)
{
	return session_live() ? membership()->player_count : 0;
}

static struct network_halo2_machine_address member_machine(int32_t member_index)
{
	struct network_halo2_machine_address machine;

	memcpy(machine.bytes, membership()->members[member_index].identity.bytes + NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET,
		sizeof(machine.bytes));
	return machine;
}

/* the roster when it changes: the machines that came and went, then the players */
static void log_membership(void)
{
	struct network_halo2_session_membership const *roster = membership();
	int members = member_count(), players = player_count(), i, j;
	char const *why = "update";

	if (members == session.logged_members && players == session.logged_players && (!members || roster->version == session.logged_version))
		return;
	if (session_live())
	{
		for (i = 0; i < roster->member_count; i++)
		{
			for (j = 0; j < session.logged_members; j++)
				if (!memcmp(&roster->members[i].identity, &session.logged_identities[j], sizeof(roster->members[i].identity)))
					break;
			if (j == session.logged_members && session.logged_members > 0 && i != session.game.local_member_index)
			{
				platform_log("halo2 net: %s joins as machine %d%s", identity_text(&roster->members[i].identity), i,
					network_transport_halo2_uses_por2() && !network_halo2_machine_has_delta_extras(i) ? " (Kirk's PC wire: no Delta extras)" : "");
				session.joins++;
				why = "join";
			}
		}
		for (j = 0; j < session.logged_members; j++)
		{
			for (i = 0; i < roster->member_count; i++)
				if (!memcmp(&roster->members[i].identity, &session.logged_identities[j], sizeof(roster->members[i].identity)))
					break;
			if (i == roster->member_count)
			{
				platform_log("halo2 net: machine %d (%s) leaves", j, identity_text(&session.logged_identities[j]));
				session.leaves++;
				why = "leave";
			}
		}
		if (session.logged_members == 0)
			why = network_halo2_session_is_host(&session.game) ? "host" : "join";
	}
	session.logged_members = members;
	session.logged_players = players;
	session.logged_version = roster->version;
	memset(session.logged_identities, 0, sizeof(session.logged_identities));
	for (i = 0; i < members; i++)
		session.logged_identities[i] = roster->members[i].identity;
	platform_log("halo2 net: membership (%s): %d member%s, %d player%s, version %ld, session %08lx%08lx", why, members,
		members == 1 ? "" : "s", players, players == 1 ? "" : "s", (long)roster->version,
		(unsigned long)(uint32_t)session.game.session_id.high, (unsigned long)(uint32_t)session.game.session_id.low);
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION && session_live(); i++)
	{
		char name[NETWORK_HALO2_PLAYER_NAME_LENGTH + 1];

		if (!(roster->player_mask & (1U << i)))
			continue;
		word_string_to(name, (int32_t)sizeof(name), roster->players[i].assigned_properties.name, NETWORK_HALO2_PLAYER_NAME_LENGTH);
		platform_log("halo2 net:   player %d \"%s\" on machine %d", i, name, (int)roster->players[i].member_index);
	}
}

/* a message on a member's channel, once it is established */
static int member_send(int32_t member_index, int32_t type, void const *message)
{
	if (member_index == NONE || !network_halo2_session_member_channel_established(&session.game, member_index))
		return 0;
	network_halo2_session_send_to_member_channel(&session.game, member_index, type, message);
	return 1;
}

/* the synchronous game's record of a machine (ours), made when asked */
static struct session_machine *machine_record(struct network_halo2_machine_address const *machine, int create)
{
	int32_t i, free_index = NONE;

	for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
	{
		if (session.machines[i].valid && !memcmp(&session.machines[i].machine, machine, sizeof(*machine)))
			return &session.machines[i];
		if (!session.machines[i].valid && free_index == NONE)
			free_index = i;
	}
	if (!create || free_index == NONE)
		return NULL;
	memset(&session.machines[free_index], 0, sizeof(session.machines[free_index]));
	session.machines[free_index].valid = 1;
	session.machines[free_index].machine = *machine;
	session.machines[free_index].acknowledged = NONE;
	return &session.machines[free_index];
}

/* (the host's) the machines gone from the roster out of the game */
static void host_forget_machines(void)
{
	int32_t i, j;

	for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
	{
		if (!session.machines[i].valid || !session.machines[i].in_game)
			continue;
		for (j = 0; j < member_count(); j++)
		{
			struct network_halo2_machine_address machine = member_machine(j);

			if (!memcmp(&machine, &session.machines[i].machine, sizeof(machine)))
				break;
		}
		if (j == member_count())
			session.machines[i].in_game = 0;
	}
}

/* ---------- this machine in the session */

/* the player's properties this machine asks for (K s_player_properties,
K player_slot_get_session_record @retail 0x18fd94): its name, the slot's
team (0 from K player_slot_reset, player_slot_state.cpp, or the lobby's team
choice), the rest the Xbox's defaults */
static void local_properties(struct network_halo2_player_properties *properties)
{
	memset(properties, 0, sizeof(*properties));
	memcpy(properties->name, session.local_name, sizeof(properties->name));
	properties->team = (int8_t)session.local_team;
	properties->hopper_index = NONE;
	properties->hopper_level = NONE;
	properties->adjusted_level = NONE;
	properties->hopper_rating = NONE;
}

/* the machine's properties it reports (K s_session_member_properties):
its name, the map ready (it loaded before the session) */
static void local_member_properties(struct network_halo2_member_properties *properties)
{
	char name[NETWORK_HALO2_MACHINE_NAME_LENGTH];

	memset(properties, 0, sizeof(*properties));
	if (session.role == _session_role_host)
		snprintf(name, sizeof(name), "host");
	else
		snprintf(name, sizeof(name), "lab %d", network_transport_halo2_lab_index());
	word_string_from(properties->machine_name, NETWORK_HALO2_MACHINE_NAME_LENGTH, name);
	/* K session_lobby_set_names (@retail 0x199bef): the leader's name for the session the browser lists (ours: the
	player's name) */
	memcpy(properties->session_name, session.local_name,
		sizeof(properties->session_name) < sizeof(session.local_name) ? sizeof(properties->session_name) : sizeof(session.local_name));
	properties->session_name[NETWORK_HALO2_SESSION_NAME_LENGTH - 1] = 0;
	properties->map_load_status = _network_halo2_map_load_status_ready;
	properties->map_load_percent = 100;
	/* (no latency measured: zero, as the roster's decoder takes 0 to 2000 only) */
}

/* K player_name_choose_random (@retail 0x7f5b0), the game's (main_halo2.c sets it); NULL: no names list */
static int (*random_name_proc)(uint16_t *name, int32_t capacity);

void network_halo2_lobby_set_random_name_proc(int (*proc)(uint16_t *name, int32_t capacity))
{
	random_name_proc = proc;
}

static int name_equal(uint16_t const *left, uint16_t const *right)
{
	int32_t i;

	for (i = 0; i < NETWORK_HALO2_PLAYER_NAME_LENGTH; i++)
	{
		if (left[i] != right[i])
			return 0;
		if (!left[i])
			return 1;
	}
	return 1;
}

/* K player_name_choose_unique (player_team_colors.cpp @retail 0x7f660): a name unlike every one in names, the one
asked for first if it isn't empty, then random ones, at most K k_player_name_attempt_limit tries; false (the last
try in name, or empty) if none was unique or the random list was needed and missing */
static int player_name_choose_unique(uint16_t *name, uint16_t const *requested, int32_t count, uint16_t const *const *names)
{
	enum { k_player_name_attempt_limit = 100 };
	int32_t attempt, i;
	int result = 0;

	memset(name, 0, NETWORK_HALO2_PLAYER_NAME_LENGTH * sizeof(uint16_t));
	for (attempt = 0; attempt < k_player_name_attempt_limit; attempt++)
	{
		if (attempt == 0 && requested && requested[0])
		{
			memcpy(name, requested, (NETWORK_HALO2_PLAYER_NAME_LENGTH - 1) * sizeof(uint16_t));
			name[NETWORK_HALO2_PLAYER_NAME_LENGTH - 1] = 0;
		}
		else if (!random_name_proc || !random_name_proc(name, NETWORK_HALO2_PLAYER_NAME_LENGTH))
			break;
		result = 1;
		for (i = 0; i < count; i++)
		{
			if (name_equal(names[i], name))
			{
				result = 0;
				break;
			}
		}
		if (result)
			break;
	}
	return result;
}

/* K network_session_interface_update_player_properties (session_local_users.cpp @retail 0x65cb0), the host's: each
player's assigned properties from what it asked for, where a player asking for a name before it has one gets a
name no other player has (the names looked at as they are assigned), and an assigned name stays. A party's team:
a request for NONE keeps it; with the variant's teams the team asked for, from 0 to 7; without them each player
is a team of its own, its player index. (Ours: every other field as the player asked for it, where K starts from
defaults; no cache of the variant and roster versions, so it runs every update) */
static void host_update_player_properties(struct network_halo2_game_session *game)
{
	struct network_halo2_session_membership const *roster = &game->membership;
	uint16_t const *assigned_names[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t name_count = 0, i;

	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		if (roster->player_mask & (1U << i))
			assigned_names[name_count++] = roster->players[i].assigned_properties.name;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		struct network_halo2_session_player const *player = &roster->players[i];
		struct network_halo2_player_properties properties;

		if (!(roster->player_mask & (1U << i)) || player->controller_index == NONE)
			continue;
		properties = player->requested_properties;
		if (properties.team != NONE)
		{
			if (game->parameters.multiplayer_rules.rule_flags & SESSION_VARIANT_TEAMS_FLAG)
			{
				if (properties.team < 0)
					properties.team = 0;
				else if (properties.team > NETWORK_HALO2_DESCRIPTION_MAXIMUM_TEAMS - 1)
					properties.team = NETWORK_HALO2_DESCRIPTION_MAXIMUM_TEAMS - 1;
			}
			else
				properties.team = (int8_t)i;
		}
		if (player->requested_properties.name[0] && !player->assigned_properties.name[0])
			player_name_choose_unique(properties.name, player->requested_properties.name, name_count, assigned_names);
		else
			memcpy(properties.name, player->assigned_properties.name, sizeof(properties.name));
		if (memcmp(&player->assigned_properties, &properties, sizeof(properties)))
		{
			if (!name_equal(properties.name, player->requested_properties.name))
			{
				char text[NETWORK_HALO2_PLAYER_NAME_LENGTH];

				word_string_to(text, (int32_t)sizeof(text), properties.name, NETWORK_HALO2_PLAYER_NAME_LENGTH);
				platform_log("halo2 net: player %ld's name is taken: %s instead", (long)i, text);
			}
			network_halo2_session_host_set_player_properties(game, i, &properties);
		}
	}
}

/* K network_session_interface_update's local parts (network_session_interface.cpp): this machine's
properties and its player asked for until the roster has them, every second; the host assigns the
players' properties (host_update_player_properties) */
static void session_local_requests(void)
{
	struct network_halo2_game_session *game = &session.game;
	struct network_halo2_session_membership const *roster = &game->membership;
	struct network_halo2_player_properties properties;
	int32_t local = game->local_member_index, now = network_halo2_clock_now(), i;

	if (!session_live() || network_halo2_session_has_begun_leaving(game) || local == NONE)
		return;
	if (network_halo2_session_is_host(game))
	{
		if (!roster->members[local].properties_valid)
		{
			struct network_halo2_member_properties member;

			local_member_properties(&member);
			network_halo2_session_set_local_properties(game, &member);
		}
		if (roster->members[local].player_indices[0] == NONE)
		{
			local_properties(&properties);
			network_halo2_session_player_add(game, 0, &session.local_player, 0, &properties, 0);
		}
		host_update_player_properties(game);
		return;
	}
	if (session.local_requests_time && now - session.local_requests_time < SESSION_LOCAL_RETRY_MILLISECONDS &&
		session.local_requests_version == roster->version)
		return;
	session.local_requests_time = now;
	session.local_requests_version = roster->version;
	if (!roster->members[local].properties_valid)
	{
		struct network_halo2_member_properties member;

		local_member_properties(&member);
		network_halo2_session_set_local_properties(game, &member);
	}
	i = roster->members[local].player_indices[0];
	local_properties(&properties);
	if (i == NONE || roster->players[i].controller_index == NONE)
		network_halo2_session_player_add(game, 0, &session.local_player, 0, &properties, 0);
}

/* ---------- the messages */

static void synchronous_dispatch(int32_t connection_index, int32_t type, void const *message);

/* K c_session_message_dispatcher::dispatch_message_from_address (@retail
0x938e0): the handshake's answers to the connections, a ping answered,
the rest to the session */
static void dispatch(void *context, struct network_halo2_address const *address, int32_t type, void const *message)
{
	(void)context;
	if (network_halo2_connection_dispatch_out_of_band(&session.link, address, type, message))
		return;
	if (type == _network_halo2_message_ping)
	{
		/* K network_message_reply_to_ping (@retail 0x93f60) */
		struct network_halo2_echo_request const *ping = message;
		struct network_halo2_echo_reply pong;

		memset(&pong, 0, sizeof(pong));
		pong.identifier = ping->identifier;
		pong.timestamp = ping->timestamp;
		pong.state = NETWORK_HALO2_PONG_STATE;
		network_message_gateway_halo2_queue(&session.gateway, address, _network_halo2_message_pong, &pong);
		return;
	}
	network_halo2_session_dispatch_from_address(&session.game, address, type, message);
}

/* K c_session_message_dispatcher::dispatch_connection_message (@retail
0x93aa0): the session's messages to it, the simulation's to the game */
static void dispatch_connection(void *context, int32_t connection_index, int32_t type, int32_t size, void const *message)
{
	(void)context;
	(void)size;
	if (network_halo2_session_dispatch_connection(&session.game, connection_index, type, message))
		return;
	if (network_halo2_link_connection_get(connection_index)->state == _network_halo2_link_connection_state_established)
		synchronous_dispatch(connection_index, type, message);
}

/* ---------- the interface */

static int parse_address(char const *text, struct network_halo2_address *address)
{
	unsigned a, b, c, d;

	memset(address, 0, sizeof(*address));
	if (sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || a > 255 || b > 255 || c > 255 || d > 255)
		return 0;
	address->address.ipv4_address = (a << 24) | (b << 16) | (c << 8) | d;
	address->port = NETWORK_HALO2_MESSAGE_GATEWAY_PORT;
	address->address_length = NETWORK_HALO2_IPV4_ADDRESS_LENGTH;
	return 1;
}

/* a machine's identity (K s_session_member_identity, an XNADDR): its
address, then its machine bytes at 0xA (ours: 00 50 f2 and the address's
last three bytes; a joining machine learns the host's from the host's
broadcast reply, as the Xbox's does) */
static void make_identity(struct network_halo2_member_identity *identity, uint32_t address)
{
	unsigned char *bytes = identity->bytes;

	memset(identity, 0, sizeof(*identity));
	if (network_transport_halo2_uses_por2())
	{
		/* (Kirk's PC wire: the title address his port gives, K port_own_address; por2/por2_halo2.h) */
		por2_halo2_title_address(bytes);
		return;
	}
	bytes[0] = (unsigned char)(address >> 24);
	bytes[1] = (unsigned char)(address >> 16);
	bytes[2] = (unsigned char)(address >> 8);
	bytes[3] = (unsigned char)address;
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 0] = 0x00;
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 1] = 0x50;
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 2] = 0xF2;
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 3] = (unsigned char)(address >> 16);
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 4] = (unsigned char)(address >> 8);
	bytes[NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET + 5] = (unsigned char)address;
}

char const *network_halo2_wire_name(void)
{
	if (network_transport_halo2_uses_por2())
		return "por2";
	return network_transport_halo2_lab_index() ? "lab" : "plain";
}

/* (ours) Delta's extras, machine by machine (network_halo2.h): a session on
Kirk's PC wire gets none, as Halo 1's Legacy machines get none
(delta_peer_game_machine_lacks); elsewhere none yet either, until Halo 2's
machines tell each other they speak Delta (S15) */
int network_halo2_machine_has_delta_extras(int32_t member_index)
{
	(void)member_index;
	if (network_transport_halo2_uses_por2())
		return 0; /* (Kirk's PC wire: never) */
	return 0; /* (no Delta between Halo 2's machines yet: S15 answers here) */
}

/* the message codecs' clocks: the session's time, from its clock offset
(K network_session_time_since_start, @retail 0x758c0) */
static uint32_t clock_local_milliseconds(void)
{
	return (uint32_t)network_halo2_clock_now();
}

static int32_t clock_session_milliseconds(struct network_halo2_session_id const *session_id)
{
	(void)session_id;
	return network_halo2_session_time_since_start(&session.game);
}

static struct network_halo2_message_clocks const session_clocks = { clock_local_milliseconds, clock_session_milliseconds };

/* K network_session_manager_host_system_link (@retail 0x591f0), the
session's part: this machine hosts a new System Link party */
static void session_host_new(void)
{
	struct network_halo2_session_id id;
	unsigned long now = system_milliseconds() ^ ((unsigned long)time(NULL) * 2246822519UL);

	/* (por2: every copy on one computer has the same address, so the ids take a random word as well) */
	if (network_transport_halo2_uses_por2())
		now ^= por2_halo2_random_word();

	/* (K network_session_create_key: XNet's random key id; ours from the clock and the address) */
	id.low = (int32_t)(now * 2654435761UL ^ network_transport_halo2_local_address());
	id.high = (int32_t)0x48320000 | (network_transport_halo2_local_address() & 0xFFFF);
	session.role = _session_role_host;
	network_halo2_session_host(&session.game, _network_halo2_session_type_system_link, &session.local_identity, &id);
	platform_log("halo2 net: hosting session %08lx%08lx", (unsigned long)(uint32_t)id.high, (unsigned long)(uint32_t)id.low);
	session_local_requests();
	log_membership();
	strcpy(session.outcome, "hosting");
}

/* K network_session_manager_join_description, the session's part: the
join of the session a search found (its description names the host's
identity, whose first four bytes are its address) */
static int session_join_found(struct network_halo2_session_description const *description)
{
	struct network_halo2_session_id id;

	memcpy(&id, description->session_id, sizeof(id));
	memcpy(session.host_identity.bytes, description->host_address, sizeof(session.host_identity.bytes));
	session.role = _session_role_peer;
	if (!network_halo2_session_join(&session.game, _network_halo2_session_type_system_link, &id, &session.host_identity,
		&session.local_identity, 1, &session.local_player))
		return 0;
	strcpy(session.outcome, "joining");
	return 1;
}

int network_halo2_start_from_environment(void)
{
	char const *mode = getenv("HALO_H2_NET");
	char const *name = getenv("HALO_H2_NET_NAME");
	/* (the clock since the start and the time of day: two runs' ids and identities differ) */
	unsigned long now = system_milliseconds() ^ ((unsigned long)time(NULL) * 2246822519UL);
	char default_name[NETWORK_HALO2_PLAYER_NAME_LENGTH];
	struct network_halo2_address host_address;

	memset(&session, 0, sizeof(session));
	memset(tick_history_valid, 0, sizeof(tick_history_valid));
	memset(&manager, 0, sizeof(manager));
	manager.state = _manager_state_none;
	manager.logged_mode = NONE;
	manager.logged_countdown = NONE;
	if (!mode || !*mode)
		return 0;
	if (!strcmp(mode, "host"))
		session.role = _session_role_host;
	else if (!strncmp(mode, "join:", 5) && parse_address(mode + 5, &host_address))
		session.role = _session_role_peer;
	else if (!strcmp(mode, "menu"))
	{
		session.role = _session_role_idle;
		session.menu = 1;
	}
	else
	{
		platform_log("halo2 net: HALO_H2_NET=%s: host, join:<address> or menu", mode);
		return 0;
	}
	if (!network_transport_halo2_start())
		return 0;
	if (network_transport_halo2_uses_por2())
	{
		now ^= por2_halo2_random_word(); /* (the player's and the search's ids: see session_host_new) */
		platform_log("halo2 net: on Kirk's PC wire its machines play as Legacy machines play Halo 1: the game whole, "
			"no Delta extras (no verified names, nameplates or badges)");
	}
	network_messages_halo2_register(&session.table);
	network_messages_halo2_set_clocks(&session_clocks);
	network_link_halo2_initialize(&session.link);
	if (!session.link.open)
	{
		platform_log("halo2 net: FAILED: the link's endpoints did not open");
		network_transport_halo2_stop();
		session.role = _session_role_none;
		return 0;
	}
	network_message_gateway_halo2_initialize(&session.gateway, &session.link, &session.table, dispatch, NULL);
	network_halo2_connections_initialize(&session.link, &session.gateway, &session.table, dispatch_connection, NULL);
	network_halo2_observer_initialize(&session.observer, &session.gateway);
	network_halo2_session_initialize(&session.game, SESSION_OWNER_INDEX, &session.observer, &session.gateway);
	make_identity(&session.local_identity, network_transport_halo2_local_address());
	network_halo2_security_remember(&session.local_identity);
	session.local_player.words[0] = (uint32_t)(now * 2654435761UL) ^ network_transport_halo2_local_address();
	session.local_player.words[1] = 0x00090000 | (network_transport_halo2_local_address() & 0xFFFF);
	session.local_player.words[2] = 0;
	snprintf(default_name, sizeof(default_name), "Lab %d", network_transport_halo2_lab_index());
	word_string_from(session.local_name, NETWORK_HALO2_PLAYER_NAME_LENGTH, name && *name ? name : default_name);
	strcpy(session.outcome, "none");
	session.debug = getenv("HALO_H2_NET_DEBUG") && *getenv("HALO_H2_NET_DEBUG");
	/* (ours, a lab aid: HALO_H2_NET_TEAM, the local player's requested team) */
	if (getenv("HALO_H2_NET_TEAM") && *getenv("HALO_H2_NET_TEAM"))
		session.local_team = (int32_t)atol(getenv("HALO_H2_NET_TEAM"));
	if (session.role == _session_role_host)
		session_host_new();
	else if (session.role == _session_role_idle)
	{
		platform_log("halo2 net: the network is up, no party yet (the menus host and join)");
		strcpy(session.outcome, "in the menus");
	}
	else
	{
		struct network_halo2_session_id search_id;

		/* the System Link search first, for the session at that address (K system_link_search_start; the id
		ours from the clock and the address, as the host's) */
		search_id.low = (int32_t)(now * 2246822519UL ^ network_transport_halo2_local_address());
		search_id.high = (int32_t)0x53000000 | (network_transport_halo2_local_address() & 0xFFFF);
		session.search_address = host_address;
		session.searching = 1;
		network_halo2_system_link_search_start(&search_id);
		platform_log("halo2 net: joining %s", address_text(&host_address));
		strcpy(session.outcome, "searching");
	}
	return 1;
}

/* a peer's search: the session the host at the address answered with (its
description names the host's identity, whose first four bytes are its
address) joined once it is found */
static void session_search_update(void)
{
	struct network_halo2_search_result const *results;
	int32_t i;

	network_halo2_system_link_search_update(&session.gateway);
	results = network_halo2_system_link_search_results();
	for (i = 0; results && i < NETWORK_HALO2_SEARCH_RESULT_COUNT; i++)
	{
		struct network_halo2_session_description const *description = &results[i].description;
		struct network_halo2_session_id id;
		uint32_t ip;
		struct network_halo2_session_description found; /* (the stop clears the results) */

		ip = (uint32_t)description->host_address[0] << 24 | (uint32_t)description->host_address[1] << 16 |
			(uint32_t)description->host_address[2] << 8 | description->host_address[3];
		if (!results[i].used || ip != session.search_address.address.ipv4_address)
			continue;
		memcpy(&id, description->session_id, sizeof(id));
		platform_log("halo2 net: found session %08lx%08lx at %s, %d players", (unsigned long)(uint32_t)id.high,
			(unsigned long)(uint32_t)id.low, address_text(&session.search_address), (int)description->player_count);
		found = *description;
		session.searching = 0;
		network_halo2_system_link_search_stop();
		if (!session_join_found(&found))
			platform_log("halo2 net: FAILED: no channel to %s", address_text(&session.search_address));
		return;
	}
}

/* the session's state and its host in the log, when they change */
static void log_session_state(void)
{
	struct network_halo2_game_session const *game = &session.game;

	if (game->state != session.logged_state)
	{
		platform_log("halo2 net: session %s -> %s", network_halo2_session_state_names[session.logged_state],
			network_halo2_session_state_names[game->state]);
		if (NETWORK_HALO2_SESSION_STATE_IS_HOSTING(session.logged_state) &&
			(game->state == _network_halo2_session_state_established || game->state == _network_halo2_session_state_leaving))
			session.handed_off = 1;
		session.logged_state = game->state;
	}
	if (session_live() && game->host_member_index != NONE &&
		memcmp(&membership()->members[game->host_member_index].identity, &session.logged_host, sizeof(session.logged_host)))
	{
		session.logged_host = membership()->members[game->host_member_index].identity;
		platform_log("halo2 net: the host is machine %ld (%s)%s", (long)game->host_member_index, identity_text(&session.logged_host),
			game->host_member_index == game->local_member_index ? ", this machine" : "");
	}
}

/* (ours: K's synchronous world rebuilds itself as the authority, K
simulation_world_become_authority @retail 0x6aee0, and sends the others a
saved game) a peer the session made its host takes the game over once it
has run every tick the old host sent: it asks each other machine of the
game where it stands (synchronous-join with its next tick), sends each the
ticks it lacks, and goes on from there */
static void session_take_over_game(void)
{
	struct network_halo2_game_session *game = &session.game;
	struct simulation_halo2_synchronous_join join;
	int32_t i, j;

	if (session.role != _session_role_peer || !session.game_started || session.queue_count || !network_halo2_session_is_host(game) ||
		game->state == _network_halo2_session_state_host_transition || network_halo2_session_has_begun_leaving(game) ||
		game->parameters.mode != _network_halo2_session_mode_in_game)
		return;
	session.role = _session_role_host;
	session.took_over = 1;
	session.next_tick = session.next_update;
	session.machine_list_sent = 0;
	memset(session.machines, 0, sizeof(session.machines));
	strcpy(session.outcome, "hosting");
	platform_log("halo2 net: this machine takes the game over at tick %ld", (long)session.next_update);
	join.starting_update_number = session.next_update;
	for (i = 0; i < member_count(); i++)
	{
		struct network_halo2_machine_address machine = member_machine(i);
		struct session_machine *record;

		if (i == game->local_member_index)
			continue;
		for (j = 0; j < SESSION_MAXIMUM_MEMBERS; j++)
			if (((session.machine_list_mask >> j) & 1) && !memcmp(&session.machine_list[j], &machine, sizeof(machine)))
				break;
		if (j == SESSION_MAXIMUM_MEMBERS)
			continue;
		record = machine_record(&machine, 1);
		if (record && member_send(i, _network_halo2_message_synchronous_join, &join))
		{
			record->resuming = 1;
			record->resume_time = network_halo2_clock_now();
			record->acknowledged = NONE;
		}
	}
}

/* ---------- the session's manager: the lobby, the start, the game and after it

K s_session_owner and its states (session_state_machine.cpp,
session_states.cpp) for a System Link party, which has no match session:
each machine follows the session's mode, which its host sets (lobby,
start-game, in-game, post-game), and each peer acknowledges every change
(mode-acknowledge). In the lobby the leader counts down and the host
starts the game when the count reaches zero with every machine's map
ready; in start-game the host builds the game's roster, then sets in-game;
in-game launches the game on each machine; post-game follows the game's
end until the host sets the lobby again. */


static char const *session_mode_name(int32_t mode)
{
	return mode >= 0 && mode < (int32_t)(sizeof(session_mode_names) / sizeof(session_mode_names[0])) ? session_mode_names[mode] : "other";
}

/* K session_owner_request_state (@retail 0x6df60): the change comes in the
manager's next step and replaces one still pending */
static void manager_request_state(int32_t state)
{
	manager.change_pending = 1;
	manager.requested_state = state;
}

/* K network_session_local_is_leader (@retail 0x58d50) */
static int manager_local_is_leader(void)
{
	return session_live() && session.game.local_member_index == session.game.membership.leader_index;
}

/* K c_session_state::leave_ended_sessions (@retail 0x6dfa0) for the party
alone (System Link has no match): a disconnected party is left, and every
state but none asks for none once the party closes or begins to leave */
static int manager_leave_ended_sessions(void)
{
	struct network_halo2_game_session *party = &session.game;

	if (party->state == _network_halo2_session_state_disconnected)
		network_halo2_session_leave(party, 0);
	if (manager.state != _manager_state_none && /* K exits_on_party_loss */
		(party->state == _network_halo2_session_state_none || network_halo2_session_has_begun_leaving(party)))
		manager_request_state(_manager_state_none);
	return 0;
}

/* K network_session_members_ready (@retail 0x6e0f0): every member's map
past _map_load_status_copying */
static int manager_members_ready(void)
{
	int32_t i;

	for (i = 0; i < member_count(); i++)
		if (session.game.membership.members[i].properties.map_load_status <= _network_halo2_map_load_status_copying)
			return 0;
	return 1;
}

/* K c_session_state_pre_game::tick_start_countdown (@retail 0x6e360): the
leader takes at most a second off the countdown each second */
static void manager_tick_start_countdown(void)
{
	int32_t countdown = network_halo2_session_countdown(&session.game);

	if (countdown != manager.last_countdown_seconds)
	{
		manager.countdown_tick_time = network_halo2_clock_now();
		manager.last_countdown_seconds = countdown;
	}
	if (countdown >= 0 && network_halo2_clock_now() - manager.countdown_tick_time >= MANAGER_MILLISECONDS_PER_SECOND && countdown > 0)
	{
		manager.countdown_tick_time = network_halo2_clock_now();
		manager.last_countdown_seconds = --countdown;
		network_halo2_session_request_countdown_change(&session.game, 1, countdown, _network_halo2_countdown_delay_none, NULL);
	}
}

/* K c_session_state_pre_game::start_when_countdown_ends (@retail 0x6e410):
at zero the host sets start-game if every map is ready, else holds the
count at a second (a delay by machines). (The party's own game only: no
matchmaking on System Link) */
static void manager_start_when_countdown_ends(void)
{
	struct network_halo2_game_session *party = &session.game;

	if (network_halo2_session_countdown(party) != 0)
		return;
	if (manager_members_ready())
		network_halo2_session_set_mode(party, _network_halo2_session_mode_start_game);
	else
		network_halo2_session_request_countdown_change(party, 1, 1, _network_halo2_countdown_delay_by_machines, NULL);
}

/* K network_session_host_settle_hosting (@retail 0x6e6b0): true when the
host can start. (Ours: no bandwidth estimates, K's
g_transport_and_bandwidth_globals.is_estimation_enabled off, so the host
skips its one search for a better host) */
static int manager_host_settle_hosting(void)
{
	if (!network_halo2_session_is_host(&session.game))
	{
		manager.has_attempted_handoff = 0;
		return 0;
	}
	return 1;
}

/* K c_session_state::session_state_launch_game (@retail 0x6ec10) with
network_session_start_game (@retail 0x6ec80): the game from the session's
roster (a machine and a player at least). Ours: the map loads after this
(main_halo2.c), so the launch starts the synchronous game on the roster: the host
tells each machine its first tick (synchronous-join), a peer waits for it.
A failed launch sends the host to the lobby and a peer out of the session */
static void host_start_members(int32_t tick);

static void manager_launch_game(void)
{
	struct network_halo2_game_session *party = &session.game;
	struct network_halo2_parameters_snapshot const *parameters = &party->parameters;
	int32_t i, players = 0;

	for (i = 0; session_live() && parameters->has_game_roster && i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		struct network_halo2_parameters_update_player player;

		memcpy(&player, parameters->game_players[i], sizeof(player));
		players += player.is_present && !player.has_left;
	}
	if (!session_live() || !parameters->has_game_roster || !parameters->game_machines.machine_mask || !players)
	{
		platform_log("halo2 net: the game could not start: no roster");
		if (network_halo2_session_is_host(party))
			network_halo2_session_set_mode(party, _network_halo2_session_mode_lobby);
		else
			network_halo2_session_leave(party, 0);
		return;
	}
	manager.launched = 1;
	manager.game_id_low = parameters->game_id_low;
	manager.game_id_high = parameters->game_id_high;
	platform_log("halo2 net: game %08lx%08lx launched with %ld players", (unsigned long)(uint32_t)manager.game_id_high,
		(unsigned long)(uint32_t)manager.game_id_low, (long)players);
	if (network_halo2_session_is_host(party) && !session.game_started)
	{
		session.game_started = 1;
		platform_log("halo2 net: the game starts at tick 0 with %d machines", member_count());
		host_start_members(0);
	}
}

/* each state's enter (K c_session_state::enter @retail 0x6e1b0 leaves a
match, which System Link has none of) */
static void manager_enter(int32_t state)
{
	switch (state)
	{
	case _manager_state_pre_game: /* K c_session_state_pre_game::enter (@retail 0x6e310) */
		manager.last_countdown_seconds = NONE;
		manager.countdown_tick_time = 0;
		break;
	case _manager_state_start_game: /* K c_session_state_start_game::enter (@retail 0x6e5d0) */
		network_halo2_session_host_prepare_game(&session.game);
		manager.has_attempted_handoff = 0;
		break;
	case _manager_state_in_game: /* K c_session_state_in_game::enter (@retail 0x6eb90) */
		manager_launch_game();
		break;
	default:
		break;
	}
}

/* each state's update: true asks for another step now */
static int manager_state_update(void)
{
	struct network_halo2_game_session *party = &session.game;
	int32_t mode = party->parameters.mode;
	int result;

	switch (manager.state)
	{
	case _manager_state_none: /* K c_session_state_none::update (@retail 0x6e130) */
		if (party->state != _network_halo2_session_state_none && !network_halo2_session_has_begun_leaving(party))
			manager_request_state(_manager_state_pre_game);
		return 0;
	case _manager_state_pre_game: /* K c_session_state_pre_game::update (@retail 0x6e1e0) */
		result = manager_leave_ended_sessions();
		if (result || manager.change_pending)
			return result;
		switch (mode)
		{
		case _network_halo2_session_mode_none:
			if (party->state != _network_halo2_session_state_joining)
				manager_request_state(_manager_state_none);
			break;
		case _network_halo2_session_mode_post_game:
			manager_request_state(_manager_state_post_game);
			break;
		case _network_halo2_session_mode_start_game:
		case _network_halo2_session_mode_start_game_alternate:
		case _network_halo2_session_mode_in_game:
		{
			/* even a late machine waits for its own map */
			int32_t status = party->membership.members[party->local_member_index].properties.map_load_status;

			if (session_live() && (status == _network_halo2_map_load_status_ready || status == _network_halo2_map_load_status_in_game))
				manager_request_state(_manager_state_start_game);
			break;
		}
		case _network_halo2_session_mode_lobby:
			/* the leader and the host can be different machines */
			if (manager_local_is_leader())
				manager_tick_start_countdown();
			if (network_halo2_session_is_host(party))
				manager_start_when_countdown_ends();
			break;
		default:
			/* (the party's joins and matchmaking: not on System Link) */
			break;
		}
		return result;
	case _manager_state_start_game: /* K c_session_state_start_game::update (@retail 0x6e500) */
		result = manager_leave_ended_sessions();
		if (result || manager.change_pending || !session_live())
			return result;
		if (mode == _network_halo2_session_mode_in_game)
			manager_request_state(_manager_state_in_game);
		else if (mode == _network_halo2_session_mode_start_game)
		{
			if (network_halo2_session_is_host(party) && network_halo2_session_build_game_roster(party) && manager_host_settle_hosting())
			{
				network_halo2_session_stop_countdown(party);
				network_halo2_session_set_mode(party, _network_halo2_session_mode_in_game);
				result = 1;
			}
		}
		else
			manager_request_state(_manager_state_pre_game);
		return result;
	case _manager_state_in_game: /* K c_session_state_in_game::update (@retail 0x6ea20) */
		result = manager_leave_ended_sessions();
		if (result || manager.change_pending || !session_live())
			return result;
		/* (the host's finish, K game_finish_countdown_done: network_halo2_game_over; no other map to
		follow to) */
		if (mode == _network_halo2_session_mode_post_game)
			manager_request_state(_manager_state_post_game);
		else if (mode != _network_halo2_session_mode_in_game)
			manager_request_state(_manager_state_pre_game);
		return result;
	case _manager_state_post_game: /* K c_session_state_post_game::update (@retail 0x6f050) */
		result = manager_leave_ended_sessions();
		if (!result && !manager.change_pending && mode != _network_halo2_session_mode_post_game)
		{
			manager_request_state(_manager_state_pre_game);
			result = 1;
		}
		return result;
	default:
		return 0;
	}
}

/* K session_owner_update (@retail 0x6dec0): the changes asked for, each
state's leave and enter, then the current state until it asks for no
more. (K c_session_state_in_game::leave halts the game it launched: ours
goes on to its tick count) */
static void manager_update(void)
{
	struct network_halo2_game_session const *party = &session.game;
	int32_t steps;

	for (steps = 0; steps < 16; steps++)
	{
		if (manager.change_pending)
		{
			int32_t next = manager.requested_state;

			manager.change_pending = 0;
			if (next != manager.state)
			{
				platform_log("halo2 net: session manager %s -> %s", manager_state_names[manager.state], manager_state_names[next]);
				manager.state = next;
				manager_enter(next);
			}
		}
		else if (!manager_state_update() && !manager.change_pending)
			break;
	}
	/* (the log's) the session's mode, the countdown and the acknowledgements */
	if (session_live() && party->parameters.mode != manager.logged_mode)
	{
		platform_log("halo2 net: session mode %s", session_mode_name(party->parameters.mode));
		manager.logged_mode = party->parameters.mode;
	}
	if (session_live() && network_halo2_session_countdown(party) != manager.logged_countdown)
	{
		manager.logged_countdown = network_halo2_session_countdown(party);
		if (manager.logged_countdown != NONE)
			platform_log("halo2 net: the game starts in %ld", (long)manager.logged_countdown);
	}
	if (party->mode_acks_completed != manager.logged_acks)
	{
		platform_log("halo2 net: every machine acknowledged mode %s", session_mode_name(party->parameters.mode));
		manager.logged_acks = party->mode_acks_completed;
	}
}

int network_halo2_active(void)
{
	return session.role != _session_role_none;
}

/* K network_update_services (network_frame.cpp), the parts here: the link
read, the session's state, the observer's channels, the packets out */
void network_halo2_flush(void);

void network_halo2_update(void)
{
	struct network_halo2_game_session *game = &session.game;
	int32_t state_before;

	if (session.role == _session_role_none)
		return;
	network_halo2_clock_fix(1);
	state_before = game->state;
	network_link_halo2_receive(&session.link);
	if (session.searching)
		session_search_update();
	else if (session.browsing)
		network_halo2_system_link_search_update(&session.gateway);
	network_halo2_session_run_state(game);
	session_local_requests();
	manager_update();
	network_halo2_observer_update(&session.observer);
	log_session_state();
	session_take_over_game();
	if (session.role == _session_role_peer)
	{
		if (!session.host_channel_logged && session_live() &&
			network_halo2_session_member_channel_established(game, game->host_member_index))
		{
			struct network_halo2_link_connection const *connection = network_halo2_link_connection_get(
				session.observer.channels[game->member_states[game->host_member_index].channel_index].connection_index);

			platform_log("halo2 net: channel to %s open", address_text(&connection->address));
			session.host_channel_logged = 1;
		}
		if (!session.joined && game->state == _network_halo2_session_state_established)
		{
			session.joined = 1;
			strcpy(session.outcome, "joined");
			platform_log("halo2 net: joined session %08lx%08lx as machine %ld", (unsigned long)(uint32_t)game->session_id.high,
				(unsigned long)(uint32_t)game->session_id.low, (long)game->local_member_index);
		}
		if (state_before != _network_halo2_session_state_none && game->state == _network_halo2_session_state_none)
		{
			if (state_before == _network_halo2_session_state_leaving)
			{
				platform_log("halo2 net: left the session");
				strcpy(session.outcome, "left");
			}
			else
			{
				platform_log("halo2 net: the session closed (%s)", network_halo2_session_state_names[state_before]);
				strcpy(session.outcome, session.joined ? "closed" : "refused");
			}
		}
	}
	else if (session.role == _session_role_host)
		host_forget_machines();
	/* (ours) the menus' party gone (left, refused, disbanded or handed over): back to the menus with the network up */
	if (session.menu && (session.role == _session_role_host || session.role == _session_role_peer) &&
		game->state == _network_halo2_session_state_none && !session.searching && !manager.launched)
	{
		platform_log("halo2 net: no party: back in the menus (%s)", session.outcome);
		session.role = _session_role_idle;
		session.joined = 0;
		session.host_channel_logged = 0;
		session.handed_off = 0;
		session.local_requests_time = 0;
		memset(session.machines, 0, sizeof(session.machines));
		memset(&manager, 0, sizeof(manager));
		manager.state = _manager_state_none;
		manager.logged_mode = NONE;
		manager.logged_countdown = NONE;
	}
	if (session.debug && network_halo2_clock_now() - session.debug_time >= 50)
	{
		int32_t i;

		/* (HALO_H2_NET_DEBUG: the session's and the channels' states twice a second) */
		session.debug_time = network_halo2_clock_now();
		platform_log("halo2 net: [debug] session %s, %ld members, membership %ld, parameters %ld", network_halo2_session_state_names[game->state],
			(long)game->membership.member_count, (long)game->membership.version, (long)game->parameters.version);
		for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT; i++)
		{
			struct network_halo2_observer_channel const *channel = &session.observer.channels[i];

			if (!channel->state)
				continue;
			platform_log("halo2 net: [debug] channel %ld: state %ld, flags %02x, owners %02x, attempts %d, connection %ld (%s, reason %ld, sequences %ld %ld/%ld)", (long)i,
				(long)channel->state, channel->flags, channel->owner_mask, channel->attempts, (long)channel->connection_index,
				channel->connection_index != NONE ?
					connection_state_names[network_halo2_link_connection_get(channel->connection_index)->state] : "none",
				channel->connection_index != NONE ? (long)network_halo2_link_connection_get(channel->connection_index)->close_reason : -1L,
				(long)channel->local_sequence,
				channel->connection_index != NONE ? (long)network_halo2_link_connection_get(channel->connection_index)->local_sequence : -1L,
				channel->connection_index != NONE ? (long)network_halo2_link_connection_get(channel->connection_index)->remote_sequence : -1L);
		}
	}
	log_membership();
	network_halo2_flush();
	network_halo2_clock_fix(0);
}

/* K network_send_frame_updates (@retail 0x8dfc0), the sends: each
connection's packet, then the gateway's */
void network_halo2_flush(void)
{
	network_link_halo2_update_connections(&session.link);
	network_message_gateway_halo2_send_pending(&session.gateway);
}

/* each channel's state, then the connections closed (an established one
tells its other end, K link_connection_close) and the gateway's last sends */
static void network_halo2_stop_channels(void)
{
	int32_t i;

	network_halo2_clock_fix(1);
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_LINK_CONNECTIONS; i++)
	{
		struct network_halo2_link_connection *connection = network_halo2_link_connection_get(i);
		struct network_halo2_acknowledgement_stream const *stream;

		if (connection->state == _network_halo2_link_connection_state_free || connection->acknowledgement_stream_index == NONE)
			continue;
		stream = network_halo2_acknowledgement_stream_get(connection->acknowledgement_stream_index);
		platform_log("halo2 net: channel %ld to %s: %s, round trip %ld ms (shortest %ld)", (long)i,
			address_text(&connection->address), connection_state_names[connection->state],
			(long)stream->round_trip_average, (long)stream->round_trip_minimum);
	}
	network_link_halo2_close_connections(&session.link);
	network_message_gateway_halo2_send_pending(&session.gateway);
	network_halo2_observer_dispose(&session.observer);
	network_halo2_clock_fix(0);
}

/* (the lab's) HALO_H2_NET_GAME_END=leave: this machine's last tick is its
own leaving, and the game goes on; otherwise the last tick ends the game */
static int game_end_leaves(void)
{
	char const *text = getenv("HALO_H2_NET_GAME_END");

	return text && !strcmp(text, "leave");
}

/* this machine leaves (K c_network_game_session::leave): a peer waits for
the host's answer a while; a host disbands; then the link closes */
void network_halo2_stop(void)
{
	struct network_halo2_game_session *game = &session.game;
	int32_t i;

	if (session.role == _session_role_none)
		return;
	if (game->state != _network_halo2_session_state_none && network_halo2_session_is_host(game) &&
		game->parameters.mode == _network_halo2_session_mode_in_game && !game_end_leaves())
	{
		unsigned long start = system_milliseconds();

		/* the game's end (K c_session_state_in_game::update: the host sets post-game once
		game_finish_countdown_done; ours, the last tick) and the peers' acknowledgements, a while */
		network_halo2_session_set_mode(game, _network_halo2_session_mode_post_game);
		while (game->is_awaiting_mode_acks && network_halo2_session_is_host(game) && system_milliseconds() - start < SESSION_END_MILLISECONDS)
		{
			network_halo2_update();
			Sleep(10);
		}
		network_halo2_update();
	}
	if (game->state != _network_halo2_session_state_none)
	{
		unsigned long start = system_milliseconds();

		network_halo2_session_leave(game, 0);
		/* (a host with peers hands the session over first) */
		while (game->state != _network_halo2_session_state_none && system_milliseconds() - start < SESSION_LEAVE_MILLISECONDS)
		{
			network_halo2_update();
			Sleep(10);
		}
		if (session.role == _session_role_host)
			strcpy(session.outcome, session.handed_off ? "handed off" : "disbanded");
		if (game->state != _network_halo2_session_state_none)
		{
			platform_log("halo2 net: the host did not answer the leave");
			network_halo2_session_close(game);
		}
	}
	network_halo2_stop_channels();
	if (session.updates_sent || session.updates_applied)
	{
		long acknowledged = NONE;

		for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
			if (session.machines[i].valid && session.machines[i].acknowledged > acknowledged)
				acknowledged = session.machines[i].acknowledged;
		platform_log("halo2 net: ticks: %ld sent, %ld applied, %ld dropped, the peers' last acknowledged %ld; %ld remote actions",
			(long)session.updates_sent, (long)session.updates_applied, (long)session.updates_dropped,
			session.role == _session_role_host ? acknowledged : (long)NONE, (long)session.remote_actions_stored);
	}
	platform_log("halo2 net: %s, %d member%s, %d player%s; %ld joined, %ld left; packets %ld sent, %ld read, %ld refused",
		session.outcome, member_count(), member_count() == 1 ? "" : "s", player_count(), player_count() == 1 ? "" : "s",
		(long)session.joins, (long)session.leaves, (long)session.gateway.packets_sent, (long)session.gateway.packets_received,
		(long)session.gateway.packets_refused);
	if (network_transport_halo2_lab_dropped())
		platform_log("halo2 net: the lab lost %ld packets", (long)network_transport_halo2_lab_dropped());
	network_halo2_connections_dispose();
	network_link_halo2_close(&session.link);
	network_transport_halo2_stop();
	session.role = _session_role_none;
}

int network_halo2_session_members(void)
{
	return member_count();
}

int network_halo2_session_players(void)
{
	return player_count();
}

/* ---------- the synchronous game (K simulation_world_and_updates.cpp, the
synchronous parts): the host sends each tick it runs; a client runs a tick
only when the host's has come, so both run the same ticks. What is ours for
now: the game starts when HALO_H2_NET_PLAYERS machines are in the session,
at tick 0 on the freshly loaded map, so the host sends no saved game
(synchronous-gamestate); a machine that comes later waits in the session
(the saved game that would bring it to the host's tick is not sent yet) */

enum
{
	SESSION_START_MILLISECONDS = 60000,
	SESSION_TICK_WAIT_MILLISECONDS = 60000, /* past the observer's loss of a host: 10 seconds of silence, then four tries to reconnect */
	SESSION_HOST_CHANGE_MILLISECONDS = 90000, /* past K's 45-second election */
	SESSION_RESUME_MILLISECONDS = 5000,
};

/* K k_control_expiry_seconds (network_tuning_defaults.cpp) */
#define SESSION_CONTROL_EXPIRY_SECONDS 2.0f

/* K c_session_message_dispatcher's simulation handlers: a client's actions
to the host, the host's join and ticks to a client */
static void synchronous_dispatch(int32_t connection_index, int32_t type, void const *message)
{
	struct network_halo2_game_session *game = &session.game;

	switch (type)
	{
	case _network_halo2_message_synchronous_actions:
	{
		/* K c_simulation_view::handle_player_update (@retail 0x85f50) and
		simulation_world_store_remote_actions (@retail 0x6a7f0): a client's actions, kept for the host's next
		tick, and the last tick it applied. Neither sequence goes back */
		struct simulation_halo2_synchronous_actions const *actions = message;
		int32_t member_index = network_halo2_session_find_member_by_connection(game, connection_index), user;
		struct network_halo2_machine_address machine;
		struct session_machine *record;

		if (!network_halo2_session_is_host(game) || member_index == NONE || member_index == game->local_member_index)
			break;
		machine = member_machine(member_index);
		record = machine_record(&machine, 0);
		if (record && record->resuming)
		{
			/* (ours) a machine's answer to a new host: the ticks it lacks, then it is in the game */
			int32_t have = actions->acknowledged_update, tick, sent = 0;

			record->resuming = 0;
			if (have > session.next_tick - 1)
			{
				platform_log("halo2 net: machine %ld has ticks to %ld, past this machine's %ld: it leaves the game", (long)member_index,
					(long)have, (long)session.next_tick - 1);
				break;
			}
			for (tick = have + 1; tick < session.next_tick; tick++)
			{
				struct simulation_halo2_block const *block = tick_history_find(tick);

				if (!block || !member_send(member_index, _network_halo2_message_synchronous_update, block))
					break;
				sent++;
			}
			if (tick < session.next_tick)
			{
				platform_log("halo2 net: machine %ld lacks tick %ld, which this machine no longer has: it leaves the game", (long)member_index,
					(long)tick);
				break;
			}
			record->in_game = 1;
			record->acknowledged = have;
			record->action_sequence = actions->action_sequence;
			platform_log("halo2 net: machine %ld goes on from tick %ld (%ld sent again)", (long)member_index, (long)have + 1, (long)sent);
			break;
		}
		if (!record || !record->in_game || actions->is_out_of_sync)
			break;
		if (actions->action_sequence < record->action_sequence || actions->acknowledged_update < record->acknowledged)
			break;
		record->action_sequence = actions->action_sequence;
		record->acknowledged = actions->acknowledged_update;
		for (user = 0; user < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE; user++)
		{
			if ((actions->user_mask >> user) & 1)
			{
				record->actions[user] = actions->actions[user];
				record->action_mask |= 1U << user;
				record->action_time[user] = session.game_time;
				session.remote_actions_stored++;
			}
		}
		break;
	}
	case _network_halo2_message_synchronous_join:
	{
		struct simulation_halo2_synchronous_join const *join = message;

		if (!network_halo2_session_connection_is_host(game, connection_index) || !session_live())
			break;
		if (!session.game_started)
		{
			session.game_started = 1;
			session.next_update = join->starting_update_number;
			platform_log("halo2 net: the game starts at tick %ld", (long)join->starting_update_number);
		}
		else
		{
			/* (ours) a new host goes on with the game: this machine tells it the last tick it has */
			struct simulation_halo2_synchronous_actions reply;

			memset(&reply, 0, sizeof(reply));
			reply.action_sequence = session.action_sequence++;
			reply.acknowledged_update = session.next_update + session.queue_count - 1;
			member_send(game->host_member_index, _network_halo2_message_synchronous_actions, &reply);
			platform_log("halo2 net: the new host goes on at tick %ld; this machine has the ticks to %ld", (long)join->starting_update_number,
				(long)reply.acknowledged_update);
		}
		break;
	}
	case _network_halo2_message_synchronous_update:
	{
		/* K the synchronous client's queue: the ticks in order (a lost one stalls the game until the channels,
		which resend, carry the updates) */
		struct simulation_halo2_block const *block = message;

		if (!network_halo2_session_connection_is_host(game, connection_index))
			break;
		if (!session.game_started || block->tick_sequence != session.next_update + session.queue_count ||
			session.queue_count >= SESSION_TICK_QUEUE)
		{
			session.updates_dropped++;
			break;
		}
		tick_queue[(session.queue_first + session.queue_count) % SESSION_TICK_QUEUE] = *block;
		session.queue_count++;
		break;
	}
	default:
		break;
	}
}

/* the machines told the game's first tick (at the start only: a machine
that comes late waits in the session) */
static void host_start_members(int32_t tick)
{
	struct simulation_halo2_synchronous_join join;
	int32_t i;

	join.starting_update_number = tick;
	for (i = 0; i < member_count(); i++)
	{
		struct network_halo2_machine_address machine;
		struct session_machine *record;

		if (i == session.game.local_member_index)
			continue;
		machine = member_machine(i);
		record = machine_record(&machine, 1);
		if (record && !record->in_game && member_send(i, _network_halo2_message_synchronous_join, &join))
		{
			record->in_game = 1;
			record->acknowledged = NONE;
			record->action_mask = 0;
			record->action_sequence = 0;
		}
	}
}

/* the machines the game can start with: this one, and each whose map is
ready (K network_session_members_ready, @retail 0x6e0f0: past
_map_load_status_copying, from its peer properties). (Ours, for the
lockstep start: also a player in the roster, an open channel, and the
roster and the settings as they stand; K doesn't ask that the player's
assigned properties be the ones it asked for, since the host may give it
another name) */
static int ready_member_count(void)
{
	struct network_halo2_game_session const *game = &session.game;
	int32_t i, count = 0;

	for (i = 0; i < member_count(); i++)
	{
		struct network_halo2_session_member const *member = &game->membership.members[i];
		struct network_halo2_session_member_state const *state = &game->member_states[i];
		int32_t player_index = member->player_indices[0];

		if (player_index == NONE || game->membership.players[player_index].controller_index == NONE)
			continue;
		count += i == game->local_member_index ||
			(member->properties_valid && member->properties.map_load_status > _network_halo2_map_load_status_copying &&
				network_halo2_session_member_channel_established(game, i) && state->last_membership_version == game->membership.version &&
				state->last_parameters_version == game->parameters.version);
	}
	return count;
}


/* ---------- the lobby, as the menus ask it (network_lobby_halo2.h)

K session_lobby.cpp and the lobby's screen code (network_session_screens.cpp)
over the network interface of session_local_users.cpp, for a System Link
party's custom game: no matchmaking, no campaign. (Ours: the machine's one
player stands for K's session interface user 0; K's signed-in controllers
and player slots are not here yet) */

/* the local user K's network_session_interface_request_countdown_change
(@retail 0x64900) needs: valid once the machine's player is in the roster */
static int lobby_local_user_valid(void)
{
	return session_live() && session.game.local_member_index != NONE &&
		membership()->members[session.game.local_member_index].player_indices[0] != NONE;
}

/* K network_session_interface_request_countdown_change (@retail 0x64900):
a live party and a valid local user; a player's delay names the player */
static int lobby_request_countdown_change(int start, int32_t countdown, int32_t delay_mode)
{
	struct network_halo2_session_member const *member;
	uint32_t identity[3];

	if (!lobby_local_user_valid())
		return 0;
	member = &membership()->members[session.game.local_member_index];
	memcpy(identity, &membership()->players[member->player_indices[0]].identity, sizeof(identity));
	return network_halo2_session_request_countdown_change(&session.game, start, countdown, delay_mode, identity) != 0;
}

/* K network_session_interface_get_members_status (@retail 0x652a0): any
failure gives failed; any copy, copying; else ready if one reports it,
else in-game; none without a live session */
static int32_t lobby_members_map_status(void)
{
	int32_t status = _network_halo2_map_load_status_none;
	int32_t i;

	if (!session_live())
		return status;
	status = _network_halo2_map_load_status_in_game;
	for (i = 0; i < member_count(); i++)
	{
		int32_t member_status = membership()->members[i].properties.map_load_status;

		if (member_status == _network_halo2_map_load_status_failed)
			return _network_halo2_map_load_status_failed;
		if (member_status == _network_halo2_map_load_status_ready && status == _network_halo2_map_load_status_in_game)
			status = member_status;
		else if (member_status == _network_halo2_map_load_status_copying)
			status = member_status;
	}
	return status;
}

int32_t network_halo2_lobby_menu_state(void)
{
	if (session.role == _session_role_none) /* K g_network_subsystems_running */
		return _network_halo2_session_menu_none;
	switch (manager.state)
	{
	case _manager_state_pre_game:
	case _manager_state_start_game:
		return _network_halo2_session_menu_lobby;
	case _manager_state_in_game:
		return _network_halo2_session_menu_playing;
	case _manager_state_post_game:
		return _network_halo2_session_menu_results;
	}
	/* (ours: the manager has no joining state; a search or a join on its way is K's joining) */
	if (session.searching || session.game.state == _network_halo2_session_state_joining)
		return _network_halo2_session_menu_joining;
	return _network_halo2_session_menu_none;
}

int network_halo2_lobby_is_leader(void)
{
	return session.role != _session_role_none && manager_local_is_leader();
}

int network_halo2_lobby_local_is_lobby_leader(void)
{
	return manager_local_is_leader() && session.game.parameters.mode == _network_halo2_session_mode_lobby;
}

int32_t network_halo2_lobby_status(void)
{
	int32_t state = network_halo2_lobby_menu_state();
	int32_t result = _network_halo2_lobby_status_ready;

	if (state == _network_halo2_session_menu_none || !session_live())
		return _network_halo2_lobby_status_no_party;
	if (state != _network_halo2_session_menu_lobby)
		return _network_halo2_lobby_status_not_in_lobby;
	/* the slowest machine's map, and a failure here told from one elsewhere */
	switch (lobby_members_map_status())
	{
	case _network_halo2_map_load_status_failed:
		if (session.game.local_member_index != NONE &&
			membership()->members[session.game.local_member_index].properties.map_load_status == _network_halo2_map_load_status_failed)
			return _network_halo2_lobby_status_map_failed_here;
		result = _network_halo2_lobby_status_map_failed_elsewhere;
		break;
	case _network_halo2_map_load_status_copying:
		result = _network_halo2_lobby_status_loading_map;
		break;
	}
	/* (ours: K's team count against the map's limit for a team game waits for the variant's team rules and the
	map list; Slayer, the default, has no teams) */
	if (result == _network_halo2_lobby_status_ready || result == _network_halo2_lobby_status_loading_map)
	{
		if (network_halo2_session_countdown(&session.game) >= 0)
			result = _network_halo2_lobby_status_counting_down;
		else if (network_halo2_lobby_is_leader())
			result = _network_halo2_lobby_status_ready;
		else if (result == _network_halo2_lobby_status_ready)
			result = _network_halo2_lobby_status_waiting_for_leader;
	}
	return result;
}

int32_t network_halo2_lobby_countdown_seconds(void)
{
	int32_t result = 0;

	if (network_halo2_lobby_status() == _network_halo2_lobby_status_counting_down)
	{
		result = network_halo2_session_countdown(&session.game);
		if (result <= 0)
			result = 0;
	}
	return result;
}

int network_halo2_lobby_is_counting_down_starting_or_playing(void)
{
	int32_t state = session.role != _session_role_none ? manager.state : _manager_state_none;

	return network_halo2_lobby_status() == _network_halo2_lobby_status_counting_down ||
		state == _manager_state_in_game || state == _manager_state_start_game;
}

int network_halo2_lobby_advance_countdown(int32_t countdown, int32_t minimum)
{
	int32_t status = network_halo2_lobby_status();

	if (!lobby_local_user_valid())
		return 0;
	if (status == _network_halo2_lobby_status_ready)
		return network_halo2_lobby_is_leader() &&
			lobby_request_countdown_change(1, countdown, _network_halo2_countdown_delay_none);
	if (status == _network_halo2_lobby_status_counting_down)
	{
		int32_t seconds = network_halo2_lobby_countdown_seconds();

		return seconds > minimum &&
			lobby_request_countdown_change(1, seconds - NETWORK_HALO2_COUNTDOWN_STEP_SECONDS, _network_halo2_countdown_delay_none);
	}
	return 0;
}

int network_halo2_lobby_interrupt_countdown(int32_t seconds)
{
	if (!lobby_local_user_valid() || network_halo2_session_countdown(&session.game) == NONE)
		return 0;
	if (network_halo2_lobby_is_leader())
		return lobby_request_countdown_change(0, seconds, _network_halo2_countdown_delay_none);
	if (network_halo2_lobby_status() != _network_halo2_lobby_status_counting_down)
		return 0;
	return lobby_request_countdown_change(1, seconds, _network_halo2_countdown_delay_by_player);
}

int network_halo2_lobby_start_countdown(void)
{
	/* (K counts the party's machines here and drops the count) */
	return network_halo2_lobby_advance_countdown(NETWORK_HALO2_COUNTDOWN_RESTART_SECONDS, NETWORK_HALO2_COUNTDOWN_LEAST_SECONDS);
}

/* ---------- the way to the lobby (network_lobby_halo2.h): the browser's
search, hosting, joining, leaving and the party's players. (Ours: the
menus reach these with HALO_H2_NET=menu; K's search list keeps K's
k_maximum_found_sessions results, ours the search's 16) */

_Static_assert(NETWORK_HALO2_LOBBY_NAME_LENGTH == NETWORK_HALO2_PLAYER_NAME_LENGTH, "the browser's names");
_Static_assert(NETWORK_HALO2_LOBBY_PLAYER_LIMIT == NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION, "the browser's players");

int network_halo2_lobby_network_available(void)
{
	return session.role != _session_role_none;
}

void network_halo2_lobby_search_open(void)
{
	struct network_halo2_session_id search_id;
	unsigned long now = system_milliseconds() ^ ((unsigned long)time(NULL) * 2246822519UL);

	if (session.role == _session_role_none || session.browsing || session.searching)
		return;
	/* (the search's id ours from the clock and the address, as the join's search) */
	search_id.low = (int32_t)(now * 2246822519UL ^ network_transport_halo2_local_address());
	search_id.high = (int32_t)0x53000000 | (network_transport_halo2_local_address() & 0xFFFF);
	network_halo2_system_link_search_start(&search_id);
	session.browsing = 1;
	platform_log("halo2 net: the browser's search is on");
}

void network_halo2_lobby_search_close(void)
{
	if (!session.browsing)
		return;
	session.browsing = 0;
	network_halo2_system_link_search_stop();
	platform_log("halo2 net: the browser's search is off");
}

int32_t network_halo2_lobby_search_next(int32_t index)
{
	struct network_halo2_search_result const *results = session.browsing ? network_halo2_system_link_search_results() : NULL;
	int32_t i;

	for (i = index != NONE ? index + 1 : 0; results && i < NETWORK_HALO2_SEARCH_RESULT_COUNT; i++)
		if (results[i].used)
			return i;
	return NONE;
}

static struct network_halo2_session_description const *lobby_search_description(int32_t index)
{
	struct network_halo2_search_result const *results = session.browsing ? network_halo2_system_link_search_results() : NULL;

	if (!results || index < 0 || index >= NETWORK_HALO2_SEARCH_RESULT_COUNT || !results[index].used ||
		results[index].description.player_count < 0 ||
		results[index].description.player_count > NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION)
		return NULL;
	return &results[index].description;
}

int network_halo2_lobby_search_get(int32_t index, struct network_halo2_lobby_squad *squad)
{
	struct network_halo2_session_description const *description = lobby_search_description(index);
	int32_t i;

	memset(squad, 0, sizeof(*squad));
	if (!description)
		return 0;
	memcpy(squad->name, description->name, sizeof(squad->name));
	squad->name[NETWORK_HALO2_LOBBY_NAME_LENGTH - 1] = 0;
	squad->state = description->state;
	squad->privacy = description->privacy;
	squad->engine_type = description->engine_type;
	squad->map_id = description->map_id;
	squad->player_count = description->player_count;
	squad->teams = description->teams;
	for (i = 0; i < description->player_count; i++)
	{
		memcpy(squad->player_names[i], description->player_names[i], sizeof(squad->player_names[i]));
		squad->player_names[i][NETWORK_HALO2_LOBBY_NAME_LENGTH - 1] = 0;
		squad->player_teams[i] = description->player_teams[i];
	}
	/* K network_squad_browser_rebuild_items (@retail 0x252ed8): this machine's own reply */
	squad->own = !memcmp(description->host_address, session.local_identity.bytes, sizeof(session.local_identity.bytes));
	return 1;
}

int network_halo2_lobby_search_join(int32_t index)
{
	struct network_halo2_session_description const *description = lobby_search_description(index);
	struct network_halo2_session_description found;

	if (!description || session.role != _session_role_idle)
		return 0;
	found = *description;
	/* (ours) the browser's search stops with the join (K's browser discards its results while joining) */
	network_halo2_lobby_search_close();
	if (!session_join_found(&found))
	{
		platform_log("halo2 net: FAILED: no channel to the session the browser chose");
		session.role = _session_role_idle;
		return 0;
	}
	platform_log("halo2 net: joining the session the browser chose, %d players", (int)found.player_count);
	return 1;
}

int network_halo2_lobby_host_new_game(void)
{
	if (session.role != _session_role_idle)
		return 0;
	network_halo2_lobby_search_close();
	session_host_new();
	return 1;
}

void network_halo2_lobby_leave(void)
{
	if ((session.role == _session_role_host || session.role == _session_role_peer) &&
		session.game.state != _network_halo2_session_state_none && !network_halo2_session_has_begun_leaving(&session.game))
	{
		platform_log("halo2 net: leaving the party from the lobby");
		strcpy(session.outcome, session.role == _session_role_host ? "disbanded" : "left");
		network_halo2_session_leave(&session.game, 0);
	}
}

int32_t network_halo2_lobby_machine_count(void)
{
	return member_count();
}

int network_halo2_lobby_get_leader_name(uint16_t *name)
{
	struct network_halo2_session_membership const *party;
	int32_t player_index;

	if (!session_live())
		return 0;
	party = membership();
	if (party->leader_index < 0 || party->leader_index >= party->member_count)
		return 0;
	player_index = party->members[party->leader_index].player_indices[0];
	if (player_index == NONE || !(party->player_mask & (1U << player_index)))
		return 0;
	memcpy(name, party->players[player_index].assigned_properties.name, NETWORK_HALO2_LOBBY_NAME_LENGTH * sizeof(uint16_t));
	name[NETWORK_HALO2_LOBBY_NAME_LENGTH - 1] = 0;
	return 1;
}

int network_halo2_lobby_get_variant_name(uint16_t *name)
{
	int32_t i;

	if (!session_live())
		return 0;
	for (i = 0; i < NETWORK_HALO2_LOBBY_NAME_LENGTH - 1 && i < NETWORK_HALO2_VARIANT_NAME_CAPACITY; i++)
		name[i] = session.game.parameters.multiplayer_rules.name[i];
	name[i] = 0;
	return 1;
}

int network_halo2_lobby_get_map(int32_t *campaign_id, int32_t *map_id, char *path)
{
	struct network_halo2_parameters_snapshot const *parameters = &session.game.parameters;

	/* K c_network_game_session::get_map_selection: a map id and a path */
	if (!session_live() || parameters->map_id == NONE || !parameters->scenario_path[0])
		return 0;
	if (campaign_id)
		*campaign_id = parameters->campaign_id;
	if (map_id)
		*map_id = parameters->map_id;
	if (path)
	{
		memcpy(path, parameters->scenario_path, NETWORK_HALO2_LOBBY_SCENARIO_PATH_LENGTH);
		path[NETWORK_HALO2_LOBBY_SCENARIO_PATH_LENGTH - 1] = 0;
	}
	return 1;
}

/* K network_session_parameters_set_map_selection (@retail 0x5b790), the host's part */
int network_halo2_lobby_set_map(int32_t campaign_id, int32_t map_id, char const *path)
{
	struct network_halo2_parameters_snapshot *parameters = &session.game.parameters;

	if (!network_halo2_lobby_local_is_lobby_leader() || !path)
		return 0;
	if (!network_halo2_session_is_host(&session.game))
		return 0; /* (ours: a leader that isn't the host would send a parameters-request) */
	parameters->campaign_id = campaign_id;
	parameters->map_id = map_id;
	strncpy(parameters->scenario_path, path, sizeof(parameters->scenario_path));
	parameters->scenario_path[sizeof(parameters->scenario_path) - 1] = 0;
	parameters->version++;
	platform_log("halo2 net: the party's map is %ld (%s)", (long)map_id, parameters->scenario_path);
	/* K: then the countdown's stop */
	return network_halo2_session_request_countdown_change(&session.game, 0, 0, _network_halo2_countdown_delay_none, NULL) != 0;
}

/* K c_session_lobby_screen::set_team_choice_open's close: the slot's team
kept (K player_slot_get_session_record: NONE, or clamped to 0..16) and the
player's record sent (K player_slot_send_session_record @retail 0x18fe9e) */
int network_halo2_lobby_set_local_team(int32_t team)
{
	struct network_halo2_player_properties properties;

	if (team != NONE)
		team = team < 0 ? 0 : team > NETWORK_HALO2_LOBBY_HIGHEST_REQUESTED_TEAM ? NETWORK_HALO2_LOBBY_HIGHEST_REQUESTED_TEAM : team;
	session.local_team = team;
	if (!session_live())
		return 0;
	local_properties(&properties);
	platform_log("halo2 net: this machine's player asks for team %ld", (long)team);
	return network_halo2_session_player_set_properties(&session.game, 0, &properties, 0, 0);
}

int32_t network_halo2_lobby_local_team(void)
{
	return session.local_team;
}

int network_halo2_lobby_get_variant(void *variant)
{
	if (!session_live())
		return 0;
	memcpy(variant, &session.game.parameters.multiplayer_rules, NETWORK_HALO2_LOBBY_VARIANT_SIZE);
	return 1;
}

/* K network_session_parameters_set_game_variant (@retail 0x5b9d0) and
_set_simulation_kind (@retail 0x5b8e0), the host's parts. (Ours: the
simulation stays synchronous, where K's game_variant_get_simulation_kind
gives the seven game types the distributed one; the game here runs only
the synchronous simulation) */
/* (ours, a lab aid) the variant the headless leader sets before its
countdown (network_halo2.h) */
static struct
{
	int pending;
	unsigned char variant[NETWORK_HALO2_LOBBY_VARIANT_SIZE];
} lab_variant;

void network_halo2_set_lab_variant(void const *variant)
{
	lab_variant.pending = variant != NULL;
	if (variant)
		memcpy(lab_variant.variant, variant, sizeof(lab_variant.variant));
}

int network_halo2_lobby_set_variant(void const *variant)
{
	struct network_halo2_parameters_snapshot *parameters = &session.game.parameters;
	struct network_halo2_game_variant rules;

	memset(&rules, 0, sizeof(rules));
	if (variant)
		memcpy(&rules, variant, sizeof(rules));
	if (rules.engine_type == _network_halo2_match_engine_inactive)
		memset(&rules, 0, sizeof(rules));
	if (!network_halo2_lobby_local_is_lobby_leader() || !network_halo2_session_is_host(&session.game))
		return 0;
	parameters->multiplayer_rules = rules;
	parameters->simulation_kind = _network_halo2_session_simulation_synchronous;
	parameters->version++;
	platform_log("halo2 net: the party's game type is %ld, teams %s", (long)rules.engine_type,
		rules.rule_flags & 1 ? "on" : "off");
	return network_halo2_session_request_countdown_change(&session.game, 0, 0, _network_halo2_countdown_delay_none, NULL) != 0;
}

void network_halo2_lobby_set_local_name(uint16_t const *name)
{
	int32_t i;

	for (i = 0; name && name[i] && i < NETWORK_HALO2_PLAYER_NAME_LENGTH - 1; i++)
		session.local_name[i] = name[i];
	for (; i < NETWORK_HALO2_PLAYER_NAME_LENGTH; i++)
		session.local_name[i] = 0;
}

/* the party's players by the roster's slots, in order */
static int32_t lobby_player_slot(int32_t index)
{
	int32_t i, count = 0;

	if (!session_live())
		return NONE;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		if (!(membership()->player_mask & (1U << i)))
			continue;
		if (count++ == index)
			return i;
	}
	return NONE;
}

int32_t network_halo2_lobby_player_count(void)
{
	return session_live() ? player_count() : 0;
}

int network_halo2_lobby_get_player(int32_t index, uint16_t *name, int32_t *team, int *is_local)
{
	int32_t slot = lobby_player_slot(index);
	struct network_halo2_session_player const *player;

	if (slot == NONE)
		return 0;
	player = &membership()->players[slot];
	if (name)
	{
		memcpy(name, player->assigned_properties.name, sizeof(player->assigned_properties.name));
		name[NETWORK_HALO2_LOBBY_NAME_LENGTH - 1] = 0;
	}
	if (team)
		*team = player->assigned_properties.team;
	if (is_local)
		*is_local = player->member_index == session.game.local_member_index;
	return 1;
}

/* the game's roster from the host's, in the session's parameters (K
network_session_build_game_roster, @retail 0x6e720, which the host runs
before the start: network_session_game_halo2.c): the machines in the
host's order and the players with their assigned properties; false if no
roster came. (The session keeps no controller of its own: a player's
controller is its slot on its machine) */
static int build_game_roster(struct network_halo2_game_roster *roster)
{
	struct network_halo2_parameters_snapshot const *parameters = &session.game.parameters;
	int32_t i;

	memset(roster, 0, sizeof(*roster));
	if (!session_live() || !parameters->has_game_roster)
		return 0;
	roster->machine_mask = parameters->game_machines.machine_mask;
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION && i < SIMULATION_HALO2_MACHINE_LIMIT; i++)
		roster->machines[i] = parameters->game_machines.machines[i];
	memcpy(roster->local_machine.bytes, session.local_identity.bytes + NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET,
		sizeof(roster->local_machine.bytes));
	for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
	{
		struct network_halo2_parameters_update_player player;
		struct network_halo2_game_player *entry = &roster->players[i];

		memcpy(&player, parameters->game_players[i], sizeof(player));
		if (!player.is_present || player.has_left)
			continue;
		entry->active = 1;
		entry->machine = player.address;
		entry->machine_user_index = player.local_user_index;
		entry->controller = player.local_user_index;
		memcpy(&entry->id, player.user_identity, sizeof(entry->id));
		entry->properties = player.player_properties;
	}
	/* K network_session_start_game (@retail 0x6ec80): the game starts with the session's seed */
	roster->initial_random_state = parameters->initial_random_state;
	roster->game_id_low = parameters->game_id_low;
	roster->game_id_high = parameters->game_id_high;
	roster->campaign_id = parameters->campaign_id;
	roster->map_id = parameters->map_id;
	memcpy(roster->scenario_path, parameters->scenario_path, sizeof(roster->scenario_path));
	roster->scenario_path[sizeof(roster->scenario_path) - 1] = 0;
	roster->multiplayer_rules = parameters->multiplayer_rules;
	/* the game's machine order for the ticks: the roster's */
	session.machine_list_mask = roster->machine_mask;
	memcpy(session.machine_list, roster->machines, sizeof(session.machine_list));
	return 1;
}

int network_halo2_wait_for_game(struct network_halo2_game_roster *roster)
{
	return network_halo2_wait_for_game_in_lobby(roster, NULL, NULL);
}

int network_halo2_wait_for_game_in_lobby(struct network_halo2_game_roster *roster, void (*frame)(void *context), void *context)
{
	unsigned long start, wait = SESSION_START_MILLISECONDS;
	char const *wait_text = getenv("HALO_H2_NET_WAIT");

	if (wait_text && *wait_text && atol(wait_text) > 0)
		wait = (unsigned long)atol(wait_text);
again:
	start = system_milliseconds();
	/* (ours, HALO_H2_NET=menu) the menus until they host or join a party */
	if (session.role == _session_role_idle)
	{
		if (!frame)
			return 0;
		while (session.role == _session_role_idle && system_milliseconds() - start < wait)
		{
			network_halo2_update();
			frame(context);
		}
		if (session.role == _session_role_idle)
		{
			platform_log("halo2 net: FAILED: no party hosted or joined from the menus");
			return 0;
		}
		start = system_milliseconds();
	}
	if (session.role == _session_role_host)
	{
		char const *players = getenv("HALO_H2_NET_PLAYERS");
		char const *countdown_text = getenv("HALO_H2_NET_COUNTDOWN");
		int32_t countdown;

		session.players_to_start = players && *players ? atoi(players) : 1;
		countdown = countdown_text && *countdown_text && atol(countdown_text) >= 0 ? (int32_t)atol(countdown_text) :
			MANAGER_COUNTDOWN_LEAST_SECONDS;
		/* with the lobby's screen (frame), a player's start there asks for the countdown (K
		c_session_lobby_screen::handle_lobby_choice, screens_halo2.c). (Ours, the lab's leader, only for headless runs
		without the screen: the countdown once HALO_H2_NET_PLAYERS machines are ready, as the leader's start would
		ask it) */
		while (!manager.launched && session.game.state != _network_halo2_session_state_none && system_milliseconds() - start < wait)
		{
			/* (ours, the lab's leader: its variant, once, before the countdown) */
			if (!frame && lab_variant.pending && session.game.parameters.mode == _network_halo2_session_mode_lobby &&
				manager_local_is_leader() && network_halo2_lobby_set_variant(lab_variant.variant))
				lab_variant.pending = 0;
			if (!frame && session.game.parameters.mode == _network_halo2_session_mode_lobby && manager_local_is_leader() &&
				network_halo2_session_countdown(&session.game) == NONE && ready_member_count() >= session.players_to_start)
				network_halo2_session_request_countdown_change(&session.game, 1, countdown, _network_halo2_countdown_delay_none, NULL);
			network_halo2_update();
			if (frame)
				frame(context);
			else
				Sleep(5);
		}
		if (!manager.launched && session.role == _session_role_idle)
			goto again; /* (the menus' party left) */
		if (!manager.launched)
		{
			if (ready_member_count() < session.players_to_start)
				platform_log("halo2 net: FAILED: %d of %ld machines came", ready_member_count(), (long)session.players_to_start);
			else
				platform_log("halo2 net: FAILED: the game did not start (%s)", manager_state_names[manager.state]);
			return 0;
		}
		network_halo2_observer_update(&session.observer);
		network_halo2_flush();
	}
	else if (session.role == _session_role_peer)
	{
		/* the game launched through the modes, and its first tick from the host (which can come first) */
		while (!(session.game_started && manager.launched) && (session.searching || session.game.state != _network_halo2_session_state_none) &&
			system_milliseconds() - start < wait)
		{
			network_halo2_update();
			if (frame)
				frame(context);
			else
				Sleep(5);
		}
		if (!(session.game_started && manager.launched) && session.role == _session_role_idle)
			goto again; /* (the menus' party left) */
		if (!(session.game_started && manager.launched))
		{
			platform_log("halo2 net: FAILED: the game did not start (%s)",
				session.searching ? "no session found" : network_halo2_session_state_names[session.game.state]);
			return 0;
		}
	}
	else
		return 0;
	if (!build_game_roster(roster))
	{
		platform_log("halo2 net: FAILED: no game roster from the host");
		return 0;
	}
	{
		int32_t i;

		for (i = 0; i < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION; i++)
		{
			char name[NETWORK_HALO2_PLAYER_NAME_LENGTH];
			struct network_halo2_game_player const *entry = &roster->players[i];

			if (!entry->active)
				continue;
			word_string_to(name, sizeof(name), entry->properties.name, NETWORK_HALO2_PLAYER_NAME_LENGTH);
			platform_log("halo2 net: game player %d: %s, machine %02x%02x%02x%02x%02x%02x, user %d%s", i, name,
				entry->machine.bytes[0], entry->machine.bytes[1], entry->machine.bytes[2], entry->machine.bytes[3],
				entry->machine.bytes[4], entry->machine.bytes[5], (int)entry->machine_user_index,
				memcmp(&entry->machine, &roster->local_machine, sizeof(entry->machine)) ? "" : " (this machine)");
		}
	}
	return 1;
}

/* K simulation_controller_get_action (@retail 0x84990) for a remote
player of a synchronous game: the action its machine sent last, while it
is valid and less than K k_control_expiry_seconds old */
int network_halo2_remote_action(struct network_halo2_machine_address const *machine, int32_t user_index, int32_t game_time,
	float seconds_per_tick, struct simulation_halo2_player_action *action)
{
	struct session_machine const *record;

	if (session.role != _session_role_host || user_index < 0 || user_index >= NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE)
		return 0;
	record = machine_record(machine, 0);
	if (!record || !record->in_game || !((record->action_mask >> user_index) & 1) ||
		(float)(game_time - record->action_time[user_index]) * seconds_per_tick >= SESSION_CONTROL_EXPIRY_SECONDS ||
		!simulation_halo2_player_action_is_valid(&record->actions[user_index]))
		return 0;
	*action = record->actions[user_index];
	return 1;
}

/* (the host's) the machines in the game: this one and each told the tick,
each in its place in the game's machine order */
static uint32_t host_machines_in_game(void)
{
	struct network_halo2_machine_address local;
	uint32_t mask = 0;
	int32_t i;

	memcpy(local.bytes, session.local_identity.bytes + NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET, sizeof(local.bytes));
	for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
	{
		struct session_machine const *record;

		if (!((session.machine_list_mask >> i) & 1))
			continue;
		record = machine_record(&session.machine_list[i], 0);
		if ((record && record->in_game) || !memcmp(&session.machine_list[i], &local, sizeof(local)))
			mask |= 1U << i;
	}
	return mask;
}

int network_halo2_begin_tick(int32_t tick, int32_t game_time, uint32_t random_seed, uint32_t player_mask,
	struct simulation_halo2_player_action const *actions, uint32_t local_user_mask,
	struct simulation_halo2_player_action const *local_actions, struct simulation_halo2_block *applied)
{
	unsigned long start = system_milliseconds();

	session.game_time = game_time;
	if (session.role == _session_role_host)
	{
		static struct simulation_halo2_block block;
		static uint32_t machines_sent;
		uint32_t machines;
		int32_t i;

		if (!session.game_started)
		{
			struct network_halo2_game_roster roster;

			if (!network_halo2_wait_for_game(&roster))
				return 0;
		}
		if (session.took_over)
		{
			/* (a new host) the machines' answers first, a while */
			unsigned long wait_start = system_milliseconds();
			int waiting = 1;

			while (waiting && system_milliseconds() - wait_start < SESSION_RESUME_MILLISECONDS)
			{
				waiting = 0;
				for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
					waiting |= session.machines[i].valid && session.machines[i].resuming;
				if (waiting)
				{
					network_halo2_update();
					Sleep(1);
				}
			}
			for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
			{
				if (session.machines[i].valid && session.machines[i].resuming)
				{
					session.machines[i].resuming = 0;
					platform_log("halo2 net: a machine did not answer the new host: it leaves the game");
				}
			}
		}
		/* K the host's tick: its sequence, the players' actions (K simulation_world_collect_controls,
		@retail 0x69110, by the caller), the machines when they change (K simulation_take_machine_change,
		@retail 0x68350), the game time at its start, the seed */
		memset(&block, 0, sizeof(block));
		block.tick_sequence = tick;
		block.player_mask = player_mask;
		for (i = 0; i < SIMULATION_HALO2_PLAYER_LIMIT; i++)
			if ((player_mask >> i) & 1)
				block.actions[i] = actions[i];
		machines = host_machines_in_game();
		if (!session.machine_list_sent || machines != machines_sent)
		{
			block.has_machine_changes = 1;
			block.machine_list.mask = machines;
			for (i = 0; i < SESSION_MAXIMUM_MEMBERS; i++)
				if ((machines >> i) & 1)
					block.machine_list.machines[i] = session.machine_list[i];
			machines_sent = machines;
			session.machine_list_sent = 1;
		}
		block.game_time = game_time;
		block.random_seed = random_seed;
		tick_history_store(&block);
		for (i = 0; i < member_count(); i++)
		{
			struct network_halo2_machine_address machine = member_machine(i);
			struct session_machine const *record = machine_record(&machine, 0);

			if (i != session.game.local_member_index && record && record->in_game)
				member_send(i, _network_halo2_message_synchronous_update, &block);
		}
		session.updates_sent++;
		network_halo2_clock_fix(1);
		network_halo2_observer_update(&session.observer);
		network_halo2_flush();
		network_halo2_clock_fix(0);
		if (applied)
			*applied = block;
		return 1;
	}
	if (session.role != _session_role_peer)
		return 1;
	/* the peer: the host's tick, in order (longer while the session changes its host; a peer made the host
	runs the tick again, as the host) */
	{
		unsigned long limit = session.game_started ? SESSION_TICK_WAIT_MILLISECONDS : SESSION_START_MILLISECONDS;

		while (session.queue_count == 0 && session.game.state != _network_halo2_session_state_none && system_milliseconds() - start < limit)
		{
			network_halo2_update();
			if (session.role == _session_role_host)
				return NETWORK_HALO2_TICK_AS_HOST;
			if (session.game.state == _network_halo2_session_state_election || session.game.state == _network_halo2_session_state_host_handoff ||
				session.game.state == _network_halo2_session_state_host_transition)
				limit = SESSION_HOST_CHANGE_MILLISECONDS;
			if (session.queue_count == 0 && manager.state == _manager_state_post_game)
				break;
			if (session.queue_count == 0)
				Sleep(1);
		}
	}
	if (session.queue_count == 0 && manager.state == _manager_state_post_game)
	{
		/* the host ended the game (post-game), after its last tick */
		platform_log("halo2 net: the game ended after tick %ld", (long)session.next_update - 1);
		return 0;
	}
	if (session.queue_count == 0)
	{
		platform_log("halo2 net: no tick from the host after tick %ld (%s)", (long)session.next_update - 1,
			network_halo2_session_state_names[session.game.state]);
		return 0;
	}
	{
		struct simulation_halo2_block const *block = &tick_queue[session.queue_first];

		/* K: a synchronous client checks the tick's number, game time and seed before it applies it */
		if (block->tick_sequence != tick || block->game_time != game_time || block->random_seed != random_seed)
			platform_log("halo2 net: OUT OF SYNC at tick %ld: the host's tick %ld, game time %ld, seed %08lx; ours %ld, %08lx",
				(long)tick, (long)block->tick_sequence, (long)block->game_time, (unsigned long)block->random_seed, (long)game_time,
				(unsigned long)random_seed);
		if (applied)
			*applied = *block;
		tick_history_store(block);
		session.queue_first = (session.queue_first + 1) % SESSION_TICK_QUEUE;
		session.queue_count--;
		session.next_update++;
		session.updates_applied++;
	}
	/* K c_simulation_view::send_player_update (@retail 0x85fc0): this machine's players' actions and the last
	tick it applied */
	{
		struct simulation_halo2_synchronous_actions message;
		int32_t user;

		memset(&message, 0, sizeof(message));
		message.action_sequence = session.action_sequence++;
		message.acknowledged_update = session.next_update - 1;
		message.user_mask = local_user_mask;
		for (user = 0; user < NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE; user++)
			if ((local_user_mask >> user) & 1)
				message.actions[user] = local_actions[user];
		member_send(session.game.host_member_index, _network_halo2_message_synchronous_actions, &message);
		network_halo2_clock_fix(1);
		network_halo2_observer_update(&session.observer);
		network_halo2_flush();
		network_halo2_clock_fix(0);
	}
	return 1;
}

int network_halo2_synchronous_client(void)
{
	return session.role == _session_role_peer;
}

#endif
