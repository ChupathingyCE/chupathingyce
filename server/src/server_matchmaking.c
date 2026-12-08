/*
SERVER_MATCHMAKING.C

A dedicated server in matchmaking mode (server_matchmaking.h; docs/delta/
control.md, Matchmaking; docs/delta/peer.md, Match tickets).

- **Idle.** The server hosts its playlist's first game as usual, but on no
  list and with the countdown held, so nobody plays there. Its status tells
  the site it is free, and which playlists it plays.
- **Reserved.** The site's poll answer names a match: the server checks it
  can play the map and game type (else it refuses it, and the site tries
  another server), plays them next (dedicated_server_play), and makes a
  fresh invite, which only the match's players are given.
- **Waiting.** A machine that joins must show a good ticket for this match
  (Delta Peer's MATCH_TICKET, checked by server_link_check_ticket) within
  TICKET_WAIT, or it is dropped. Its players go on the ticket's team. Once
  every reserved machine is in, or after START_WAIT with at least the
  match's minimum, the countdown runs; fewer than that, and the match ends
  unplayed, so its players go back to the queue.
- **Playing, done.** A player who leaves is marked as having quit. As the
  game ends the server keeps the result (each player's account, team,
  score, kills, deaths, quit) in its status until the site takes it
  (match_done); back in the lobby, everyone is dropped and the invite
  changes. The site cancels a match that has not started (match_cancel).

The site is told within a second or two of each change (the status is sent
again at once). No address of anyone is kept or told: machines are known
here by their index, players by the account their ticket names.
*/

#ifdef HALO_GAME_BROWSER

#include "cseries.h"
#include "cseries/cseries_windows.h"
#include "cseries/errors.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "game/players.h"
#include "memory/data.h"
#include "networking/network_game_globals.h"
#include "networking/network_game_manager.h"
#include "networking/network_game_protocol.h"
#include "networking/network_server_manager.h"
#include "dedicated.h"
#include "server_matchmaking.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef HALO_SERVER

#include "server_link.h"

/* (network_server_manager_internal.h's) */
word network_game_server_get_state(struct network_game_server *server, short *state_data);
struct network_game *network_game_server_get_game(struct network_game_server *server);
boolean network_game_server_lobby_is_open(struct network_game_server *server);
boolean network_game_server_game_is_loading(struct network_game_server *server);
/* (internet play's, port/linux/src/p2p.c) */
int p2p_hosting_invite(char *text, int size);
void p2p_new_invite(void);
/* (Delta Peer's, port/linux/src/delta_peer_game.c) */
void delta_peer_game_set_match_host(int on);
int delta_peer_game_machine_match_ticket(int machine_index, unsigned char *ticket, unsigned int *serial);
/* (port/linux/game/chat.h) */
int chat_host_notice(int machine_index, char const *text);
void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* a machine with no good ticket this long after it joined is dropped */
	TICKET_WAIT_MILLISECONDS = 20000,
	/* the match starts with whoever is in (at least its minimum) this long
	after its invite was made, else it ends unplayed */
	START_WAIT_MILLISECONDS = 45000,
	/* a reservation whose lobby isn't up this long after it was taken is
	refused */
	HOST_WAIT_MILLISECONDS = 30000,
	/* a result the site never takes is let go after this long */
	DONE_WAIT_MILLISECONDS = 300000,
	/* a drop that could not be done yet (the machine still joining) tried
	again this much later */
	DROP_RETRY_MILLISECONDS = 1000,
	MAXIMUM_MACHINES = HALO_PORT_MAXIMUM_NETWORK_MACHINES,
	MAXIMUM_SLOTS = SERVER_LINK_MATCH_PLAYERS,
	PLAYLISTS_SIZE = 256,
	RESULT_SIZE = 8192,
};

enum
{
	_state_idle = 0,
	_state_reserved,
	_state_waiting,
	_state_playing,
	_state_done,
};

static char const *const state_names[] = { "idle", "reserved", "waiting", "playing", "done" };

#define MATCHMAKING_NOTICE "This game is for matchmaking."

/* (network_server_manager.c's server states, as dedicated.c has them) */
enum
{
	SERVER_STATE_PREGAME = 0,
	SERVER_STATE_INGAME = 1,
	SERVER_STATE_POSTGAME = 2,
};

/* ---------- globals */

static struct
{
	boolean initialized;
	boolean active;
	char playlists[PLAYLISTS_SIZE];
	int state;
	unsigned long state_time;
	/* the match taken (state past idle) */
	struct server_link_match match;
	char invite[128];
	/* the last match refused, and why; the last one finished, waiting for
	the site to take its result */
	char refused_id[SERVER_LINK_MATCH_ID_SIZE];
	char refused_reason[96];
	char done_id[SERVER_LINK_MATCH_ID_SIZE];
	char result[RESULT_SIZE];
	boolean changed;
	boolean started;
	unsigned long start_time;
	/* each machine index of the game */
	struct
	{
		boolean present;
		unsigned long seen_time;
		boolean admitted;
		unsigned int serial;
		int slot;
		int team;
		int players;
		unsigned char account[16];
		boolean told;
		unsigned long drop_time;
	} machines[MAXIMUM_MACHINES];
	/* each reserved slot: whether its machine came, and whether it left the
	game while it was played */
	struct
	{
		boolean arrived;
		boolean quit;
	} slots[MAXIMUM_SLOTS];
} matchmaking;

/* ---------- private code */

static void initialize(
	void)
{
	char const *playlists = getenv("HALO_DEDICATED_MATCHMAKING");

	matchmaking.initialized = TRUE;
	if (!playlists || !playlists[0] || !getenv("HALO_DEDICATED") || !getenv("HALO_DEDICATED")[0])
		return;
	snprintf(matchmaking.playlists, sizeof(matchmaking.playlists), "%s", playlists);
	matchmaking.active = TRUE;
	matchmaking.state = _state_idle;
	matchmaking.changed = TRUE;
	platform_log("matchmaking: this server plays the site's matches (%s); it is on no list", playlists);
}

static void set_state(
	int state)
{
	if (matchmaking.state != state)
		error(_error_silent, "matchmaking: %s -> %s", state_names[matchmaking.state], state_names[state]);
	matchmaking.state = state;
	matchmaking.state_time = system_milliseconds();
	matchmaking.changed = TRUE;
}

/* whether a playlist is one the server plays (its list, comma separated) */
static boolean plays(
	char const *playlist)
{
	char const *at = matchmaking.playlists;
	size_t length = strlen(playlist);

	while (*at)
	{
		size_t word = strcspn(at, ", ");

		if (word == length && !strncmp(at, playlist, length))
			return TRUE;
		at += word;
		at += strspn(at, ", ");
	}
	return FALSE;
}

static void hex(
	unsigned char const *bytes,
	long count,
	char *text)
{
	static char const digits[] = "0123456789abcdef";
	long index;

	for (index = 0; index < count; index++)
	{
		text[2 * index] = digits[bytes[index] >> 4];
		text[2 * index + 1] = digits[bytes[index] & 15];
	}
	text[2 * count] = 0;
}

static void forget_machines(
	void)
{
	csmemset(matchmaking.machines, 0, sizeof(matchmaking.machines));
	csmemset(matchmaking.slots, 0, sizeof(matchmaking.slots));
}

/* every machine in the game dropped (the match over or cancelled), and a
fresh invite, so the last one lets no one in */
static void clear_game(
	void)
{
	struct network_game_server *server = global_network_game_server_get();
	struct network_game *game = server ? network_game_server_get_game(server) : NULL;
	long index;

	if (game)
	{
		for (index = 0; index < HALO_PORT_MAXIMUM_NETWORK_PLAYERS; index++)
		{
			struct network_player *player = &game->players[index];

			if (network_player_is_valid(player))
				(void)network_game_server_drop_machine(player->machine_index, _rejection_code_game_is_closed);
		}
	}
	forget_machines();
	p2p_new_invite();
	matchmaking.invite[0] = 0;
	matchmaking.started = FALSE;
	server_link_use_match(NULL);
	dedicated_server_hold_countdown(TRUE);
}

static void go_idle(
	void)
{
	clear_game();
	csmemset(&matchmaking.match, 0, sizeof(matchmaking.match));
	set_state(_state_idle);
}

static void refuse(
	struct server_link_match const *match,
	char const *reason)
{
	snprintf(matchmaking.refused_id, sizeof(matchmaking.refused_id), "%s", match->id);
	snprintf(matchmaking.refused_reason, sizeof(matchmaking.refused_reason), "%s", reason);
	matchmaking.changed = TRUE;
	error(_error_silent, "matchmaking: refused a match (%s on %s): %s", match->game_type, match->map, reason);
}

/* a reservation the site gave */
static void take_match(
	struct server_link_match const *match)
{
	char reason[160];
	unsigned long now = (unsigned long)time(NULL);

	/* (the site sends it with each answer until the status shows it) */
	if (!strcmp(match->id, matchmaking.match.id) || !strcmp(match->id, matchmaking.refused_id) ||
		!strcmp(match->id, matchmaking.done_id))
	{
		return;
	}
	if (matchmaking.state != _state_idle)
	{
		refuse(match, "busy");
		return;
	}
	if (match->expires && match->expires <= now)
	{
		refuse(match, "expired");
		return;
	}
	if (!plays(match->playlist))
	{
		refuse(match, "not one of this server's playlists");
		return;
	}
	if (!dedicated_server_can_play(match->map, match->game_type, reason, sizeof(reason)))
	{
		refuse(match, reason);
		return;
	}
	matchmaking.match = *match;
	server_link_use_match(match->id);
	forget_machines();
	dedicated_server_hold_countdown(TRUE);
	dedicated_server_play(match->map, match->game_type);
	p2p_new_invite();
	matchmaking.invite[0] = 0;
	matchmaking.started = FALSE;
	set_state(_state_reserved);
	error(_error_silent, "matchmaking: took a match: %s on %s, %ld machines, at least %d players", match->game_type,
		match->map, (long)match->player_count, match->minimum_players);
}

/* a machine dropped, told why once (FALSE: not yet, it is still joining) */
static boolean drop(
	long machine_index,
	char const *why)
{
	unsigned long now = system_milliseconds();

	if (matchmaking.machines[machine_index].drop_time &&
		now - matchmaking.machines[machine_index].drop_time < DROP_RETRY_MILLISECONDS)
	{
		return FALSE;
	}
	matchmaking.machines[machine_index].drop_time = now;
	if (!matchmaking.machines[machine_index].told)
	{
		matchmaking.machines[machine_index].told = TRUE;
		(void)chat_host_notice((int)machine_index, MATCHMAKING_NOTICE);
		error(_error_silent, "matchmaking: dropping machine #%ld: %s", machine_index, why);
	}
	return network_game_server_drop_machine(machine_index, _rejection_code_game_is_closed);
}

/* how many of the game's players each machine has, into counts */
static void machine_players(
	struct network_game *game,
	short *counts)
{
	long index;

	csmemset(counts, 0, sizeof(short) * MAXIMUM_MACHINES);
	if (!game)
		return;
	for (index = 0; index < HALO_PORT_MAXIMUM_NETWORK_PLAYERS; index++)
	{
		struct network_player *player = &game->players[index];

		if (network_player_is_valid(player) && player->machine_index >= 0 && player->machine_index < MAXIMUM_MACHINES)
			counts[player->machine_index]++;
	}
}

/* each machine of the game let in by its ticket, or dropped */
static void admit(
	struct network_game *game)
{
	short counts[MAXIMUM_MACHINES];
	unsigned long now = system_milliseconds();
	long machine;
	boolean open = matchmaking.state == _state_waiting || matchmaking.state == _state_playing;

	machine_players(game, counts);
	for (machine = 0; machine < MAXIMUM_MACHINES; machine++)
	{
		unsigned char ticket[SERVER_LINK_TICKET_SIZE];
		unsigned int serial = 0;

		if (!counts[machine])
		{
			if (matchmaking.machines[machine].present)
			{
				/* (it left: in a game under way, its player quit) */
				if (matchmaking.machines[machine].admitted && matchmaking.state == _state_playing)
				{
					matchmaking.slots[matchmaking.machines[machine].slot].quit = TRUE;
					matchmaking.changed = TRUE;
				}
				csmemset(&matchmaking.machines[machine], 0, sizeof(matchmaking.machines[machine]));
			}
			continue;
		}
		if (!matchmaking.machines[machine].present)
		{
			matchmaking.machines[machine].present = TRUE;
			matchmaking.machines[machine].seen_time = now;
		}
		if (matchmaking.machines[machine].admitted)
		{
			if (counts[machine] > matchmaking.machines[machine].players)
				drop(machine, "more players than its ticket");
			continue;
		}
		if (!open)
		{
			drop(machine, "no match is being played here");
			continue;
		}
		if (delta_peer_game_machine_match_ticket((int)machine, ticket, &serial) &&
			serial != matchmaking.machines[machine].serial)
		{
			unsigned char account[16];
			int slot = 0, team = -1, players = 0;
			char const *why = "";
			long other;

			matchmaking.machines[machine].serial = serial;
			if (server_link_check_ticket(ticket, (unsigned int)time(NULL), account, &slot, &team, &players, &why))
			{
				drop(machine, why);
				continue;
			}
			if (counts[machine] > players)
			{
				drop(machine, "more players than its ticket");
				continue;
			}
			/* (a slot is one machine's at a time: the same account may come
			back into it once its machine has left) */
			for (other = 0; other < MAXIMUM_MACHINES; other++)
			{
				if (other != machine && matchmaking.machines[other].admitted && matchmaking.machines[other].slot == slot)
					break;
			}
			if (other < MAXIMUM_MACHINES)
			{
				drop(machine, "its slot is taken");
				continue;
			}
			matchmaking.machines[machine].admitted = TRUE;
			matchmaking.machines[machine].slot = slot;
			matchmaking.machines[machine].team = team;
			matchmaking.machines[machine].players = players;
			csmemcpy(matchmaking.machines[machine].account, account, sizeof(account));
			matchmaking.slots[slot].arrived = TRUE;
			matchmaking.slots[slot].quit = FALSE;
			matchmaking.changed = TRUE;
			error(_error_silent, "matchmaking: machine #%ld took slot %d (%s, %d player%s)", machine, slot,
				team < 0 ? "no team" : team == 0 ? "red" : "blue", players, players == 1 ? "" : "s");
			continue;
		}
		if (now - matchmaking.machines[machine].seen_time >= TICKET_WAIT_MILLISECONDS)
			drop(machine, "no ticket");
	}
}

/* the reserved slots whose machines came, and their players */
static void arrivals(
	long *slots,
	long *players)
{
	long machine;

	*slots = 0;
	*players = 0;
	for (machine = 0; machine < MAXIMUM_MACHINES; machine++)
	{
		if (matchmaking.machines[machine].admitted)
		{
			(*slots)++;
			*players += matchmaking.machines[machine].players;
		}
	}
}

static void put(
	char *text,
	long size,
	long *length,
	char const *format,
	...)
{
	va_list arguments;
	int written;

	if (*length >= size - 1)
		return;
	va_start(arguments, format);
	written = vsnprintf(text + *length, (size_t)(size - *length), format, arguments);
	va_end(arguments);
	if (written > 0)
		*length += written;
	if (*length > size - 1)
		*length = size - 1;
}

/* the reserved player whose slot a player's machine took: its index in the
match's players, NONE for none */
static long reserved_index(
	long machine_index)
{
	long index;

	if (machine_index < 0 || machine_index >= MAXIMUM_MACHINES || !matchmaking.machines[machine_index].admitted)
		return NONE;
	for (index = 0; index < matchmaking.match.player_count; index++)
	{
		if (matchmaking.match.players[index].slot == matchmaking.machines[machine_index].slot)
			return index;
	}
	return NONE;
}

/* the match's result kept for the site: completed (the game was played to
its end), else why not */
static void keep_result(
	boolean completed,
	char const *reason)
{
	long length = 0;
	long index;
	boolean first = TRUE;
	boolean listed[MAXIMUM_SLOTS];
	boolean teams = matchmaking.match.teams ? TRUE : FALSE;

	csmemset(listed, 0, sizeof(listed));
	put(matchmaking.result, RESULT_SIZE, &length, "{\"id\": \"%s\", \"completed\": %s", matchmaking.match.id,
		completed ? "true" : "false");
	if (reason)
		put(matchmaking.result, RESULT_SIZE, &length, ", \"reason\": \"%s\"", reason);
	put(matchmaking.result, RESULT_SIZE, &length, ", \"seconds\": %lu",
		matchmaking.started ? (system_milliseconds() - matchmaking.start_time) / 1000 : 0UL);
	if (completed && teams && game_engine)
	{
		put(matchmaking.result, RESULT_SIZE, &length, ", \"team_scores\": [%ld, %ld]", game_engine_get_team_score(0),
			game_engine_get_team_score(1));
	}
	else
		put(matchmaking.result, RESULT_SIZE, &length, ", \"team_scores\": null");
	put(matchmaking.result, RESULT_SIZE, &length, ", \"players\": [");
	/* (the game's players, by the slot their machine took) */
	if (completed && player_data)
	{
		struct data_iterator iterator;
		struct player_datum *player;

		data_iterator_new(&iterator, player_data);
		while ((player = (struct player_datum *)data_iterator_next(&iterator)) != NULL)
		{
			long reserved = NONE;
			long machine;
			char account[33];
			long score = 0;

			/* (a player who quit: their machine's slot, from the slot's
			account) */
			machine = player->network_player_data.machine_index;
			reserved = reserved_index(machine);
			if (reserved == NONE)
			{
				long slot;

				for (slot = 0; slot < matchmaking.match.player_count && reserved == NONE; slot++)
				{
					if (matchmaking.slots[matchmaking.match.players[slot].slot].quit &&
						!listed[matchmaking.match.players[slot].slot])
					{
						reserved = slot;
					}
				}
			}
			if (reserved == NONE || listed[matchmaking.match.players[reserved].slot])
				continue;
			listed[matchmaking.match.players[reserved].slot] = TRUE;
			hex(matchmaking.match.players[reserved].account, 16, account);
			if (game_engine && game_engine->get_player_score)
				score = game_engine->get_player_score(iterator.datum_index, _get_score_individual);
			put(matchmaking.result, RESULT_SIZE, &length, "%s{\"account\": \"%s\", \"slot\": %d, \"team\": ",
				first ? "" : ", ", account, matchmaking.match.players[reserved].slot);
			if (teams)
				put(matchmaking.result, RESULT_SIZE, &length, "%d", (int)player->team_index);
			else
				put(matchmaking.result, RESULT_SIZE, &length, "null");
			put(matchmaking.result, RESULT_SIZE, &length, ", \"score\": %ld, \"kills\": %d, \"deaths\": %d, "
				"\"quit\": %s}", score, (int)player->statistics.kills[0], (int)player->statistics.deaths,
				player->quit_out_of_game || matchmaking.slots[matchmaking.match.players[reserved].slot].quit ?
				"true" : "false");
			first = FALSE;
		}
	}
	/* (the reserved players the game has no player of: never came, or quit
	before anything was counted) */
	for (index = 0; index < matchmaking.match.player_count; index++)
	{
		int slot = matchmaking.match.players[index].slot;
		char account[33];

		if (listed[slot])
			continue;
		hex(matchmaking.match.players[index].account, 16, account);
		put(matchmaking.result, RESULT_SIZE, &length, "%s{\"account\": \"%s\", \"slot\": %d, \"team\": ",
			first ? "" : ", ", account, slot);
		if (matchmaking.match.players[index].team >= 0)
			put(matchmaking.result, RESULT_SIZE, &length, "%d", matchmaking.match.players[index].team);
		else
			put(matchmaking.result, RESULT_SIZE, &length, "null");
		put(matchmaking.result, RESULT_SIZE, &length, ", \"arrived\": %s, \"quit\": %s}",
			matchmaking.slots[slot].arrived ? "true" : "false", matchmaking.slots[slot].quit ? "true" : "false");
		first = FALSE;
	}
	put(matchmaking.result, RESULT_SIZE, &length, "]}");
	snprintf(matchmaking.done_id, sizeof(matchmaking.done_id), "%s", matchmaking.match.id);
	error(_error_silent, "matchmaking: the match %s (%s)", completed ? "was played" : "ended unplayed",
		reason ? reason : "its game ended");
	set_state(_state_done);
}

/* ---------- public code */

boolean server_matchmaking_active(
	void)
{
	if (!matchmaking.initialized)
		initialize();
	return matchmaking.active;
}

char const *server_matchmaking_playlists(
	void)
{
	return server_matchmaking_active() ? matchmaking.playlists : "";
}

void server_matchmaking_update(
	void)
{
	static struct server_link_match heard;
	struct network_game_server *server;
	struct network_game *game;
	char cancel[SERVER_LINK_MATCH_ID_SIZE];
	char done[SERVER_LINK_MATCH_ID_SIZE];
	unsigned long now = system_milliseconds();
	word state = SERVER_STATE_PREGAME;
	int news;

	if (!server_matchmaking_active())
		return;
	delta_peer_game_set_match_host(1);
	server = global_network_game_server_get();
	game = server ? network_game_server_get_game(server) : NULL;
	if (server)
		state = network_game_server_get_state(server, NULL);
	/* the site's word */
	news = server_link_take_match(&heard, cancel, done);
	if (news & SERVER_LINK_MATCH_DONE && !strcmp(done, matchmaking.done_id))
	{
		matchmaking.done_id[0] = 0;
		matchmaking.result[0] = 0;
		matchmaking.changed = TRUE;
		if (matchmaking.state == _state_done)
			go_idle();
	}
	if (news & SERVER_LINK_MATCH_CANCEL && matchmaking.state != _state_idle && !strcmp(cancel, matchmaking.match.id))
	{
		if (matchmaking.state == _state_playing || matchmaking.state == _state_done)
			error(_error_silent, "matchmaking: the site cancelled the match, but its game is under way: played on");
		else
		{
			error(_error_silent, "matchmaking: the site cancelled the match");
			go_idle();
		}
	}
	if (news & SERVER_LINK_MATCH_NEW)
		take_match(&heard);
	switch (matchmaking.state)
	{
	case _state_reserved:
		/* (its lobby up on the match's map, with the new invite: the site
		gives the invite to the match's players) */
		if (server && state == SERVER_STATE_PREGAME && network_game_server_lobby_is_open(server) &&
			p2p_hosting_invite(matchmaking.invite, (int)sizeof(matchmaking.invite)))
		{
			struct dedicated_status status;

			dedicated_server_get_status(&status);
			if (status.chosen)
			{
				set_state(_state_waiting);
				break;
			}
		}
		if (now - matchmaking.state_time >= HOST_WAIT_MILLISECONDS)
		{
			refuse(&matchmaking.match, "its game could not be hosted");
			go_idle();
		}
		break;
	case _state_waiting:
	{
		long slots, players;

		admit(game);
		arrivals(&slots, &players);
		if (!matchmaking.started && (slots >= matchmaking.match.player_count ||
			(now - matchmaking.state_time >= START_WAIT_MILLISECONDS && players >= matchmaking.match.minimum_players)))
		{
			error(_error_silent, "matchmaking: starting with %ld of %ld machines (%ld players)", slots,
				(long)matchmaking.match.player_count, players);
			matchmaking.started = TRUE;
			matchmaking.start_time = now;
			dedicated_server_hold_countdown(FALSE);
			dedicated_server_start_soon();
		}
		else if (!matchmaking.started && now - matchmaking.state_time >= START_WAIT_MILLISECONDS)
		{
			keep_result(FALSE, "no_players");
			clear_game();
			break;
		}
		if (state == SERVER_STATE_INGAME)
			set_state(_state_playing);
		break;
	}
	case _state_playing:
		admit(game);
		if (state == SERVER_STATE_POSTGAME)
			keep_result(TRUE, NULL);
		else if (state == SERVER_STATE_PREGAME && !network_game_server_game_is_loading(server))
		{
			/* (back in the lobby without a carnage report: the game ended
			early, as when everyone left) */
			keep_result(TRUE, "ended");
		}
		break;
	case _state_done:
		/* (back in the lobby: everyone out, a new invite; the result stays
		until the site takes it) */
		if (state == SERVER_STATE_PREGAME && (matchmaking.invite[0] || matchmaking.started))
			clear_game();
		if (now - matchmaking.state_time >= DONE_WAIT_MILLISECONDS)
		{
			error(_error_silent, "matchmaking: the site never took the result; letting it go");
			matchmaking.done_id[0] = 0;
			matchmaking.result[0] = 0;
			go_idle();
		}
		break;
	default:
		admit(game);
		break;
	}
}

boolean server_matchmaking_pregame(
	struct network_game *game)
{
	boolean changed = FALSE;
	long index;

	if (!server_matchmaking_active() || !game || !game->variant.universal_variant.teams)
		return FALSE;
	for (index = 0; index < HALO_PORT_MAXIMUM_NETWORK_PLAYERS; index++)
	{
		struct network_player *player = &game->players[index];
		long machine;

		if (!network_player_is_valid(player))
			continue;
		machine = player->machine_index;
		if (machine < 0 || machine >= MAXIMUM_MACHINES || !matchmaking.machines[machine].admitted ||
			matchmaking.machines[machine].team < 0 || player->team_index == matchmaking.machines[machine].team)
		{
			continue;
		}
		player->team_index = (char)matchmaking.machines[machine].team;
		changed = TRUE;
	}
	return changed;
}

long server_matchmaking_status_json(
	char *text,
	long size)
{
	long length = 0;
	char const *at;
	boolean first = TRUE;
	long machine;

	if (!server_matchmaking_active())
		return 0;
	put(text, size, &length, "\"match\": {\"state\": \"%s\", \"playlists\": [", state_names[matchmaking.state]);
	for (at = matchmaking.playlists; *at;)
	{
		size_t word = strcspn(at, ", ");

		if (word && word < 64)
		{
			put(text, size, &length, "%s\"%.*s\"", first ? "" : ", ", (int)word, at);
			first = FALSE;
		}
		at += word;
		at += strspn(at, ", ");
	}
	put(text, size, &length, "]");
	if (matchmaking.state != _state_idle)
		put(text, size, &length, ", \"id\": \"%s\"", matchmaking.match.id);
	if ((matchmaking.state == _state_waiting || matchmaking.state == _state_playing) && matchmaking.invite[0])
		put(text, size, &length, ", \"invite\": \"%s\"", matchmaking.invite);
	if (matchmaking.state == _state_waiting || matchmaking.state == _state_playing)
	{
		put(text, size, &length, ", \"arrived\": [");
		first = TRUE;
		for (machine = 0; machine < MAXIMUM_MACHINES; machine++)
		{
			char account[33];

			if (!matchmaking.machines[machine].admitted)
				continue;
			hex(matchmaking.machines[machine].account, 16, account);
			put(text, size, &length, "%s\"%s\"", first ? "" : ", ", account);
			first = FALSE;
		}
		put(text, size, &length, "]");
	}
	if (matchmaking.refused_id[0])
	{
		put(text, size, &length, ", \"refused\": {\"id\": \"%s\", \"reason\": \"", matchmaking.refused_id);
		for (at = matchmaking.refused_reason; *at; at++)
		{
			if (*at >= 0x20 && *at < 0x7F && *at != '"' && *at != '\\')
				put(text, size, &length, "%c", *at);
		}
		put(text, size, &length, "\"}");
	}
	if (matchmaking.result[0])
		put(text, size, &length, ", \"result\": %s", matchmaking.result);
	put(text, size, &length, "}");
	return length < size - 1 ? length : 0;
}

boolean server_matchmaking_status_changed(
	void)
{
	boolean changed = matchmaking.changed;

	matchmaking.changed = FALSE;
	return changed;
}

#else

/* (the game's own dedicated mode, outside the server program: no site, so
no matchmaking) */

boolean server_matchmaking_active(
	void)
{
	return FALSE;
}

char const *server_matchmaking_playlists(
	void)
{
	return "";
}

void server_matchmaking_update(
	void)
{
}

boolean server_matchmaking_pregame(
	struct network_game *game)
{
	(void)game;
	return FALSE;
}

long server_matchmaking_status_json(
	char *text,
	long size)
{
	(void)text;
	(void)size;
	return 0;
}

boolean server_matchmaking_status_changed(
	void)
{
	return FALSE;
}

#endif

#endif
