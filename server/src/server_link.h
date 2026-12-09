/*
SERVER_LINK.H

Delta Control's link to stats.chupathingy.org (control_link.c; docs/delta/control.md,
Delta Control): optional, off until the server's owner links it (sv_link),
and never at all with HALO_DEDICATED_LINK=false. The server dials out (no
port to open); the site relays commands of the accounts its owner gave a
role, and the server's own checks decide. Plain types: the game's units
call it.
*/

#ifndef SERVER_LINK_H
#define SERVER_LINK_H

/* the link's thread started, if the server is linked (a credential kept in
the data folder) and the link is not turned off. Once, at start */
void server_link_begin(void);

/* sv_link: a code to enter on the site (in text, text_size bytes, with what
to do with it): 1, else 0 and why */
int server_link_start(const char *server_name, const char *version, char *text, int text_size);
/* sv_unlink: the site told, the credential deleted (the site told first,
when it can be; the credential goes either way): 1, else 0 and why */
int server_link_stop(char *text, int text_size);
/* sv_link_status: whether it is linked, to whom, when it last heard from
the site (JSON when json); the pending code only when show_code (for those
with the roles permission: whoever enters it on the site owns the link) */
void server_link_status(int json, int show_code, char *text, int text_size);

/* (the main thread's, each frame) the site's commands waiting, one at a
time: 1 and the command, its id and the handle it came from, else 0; and
its answer, once run */
int server_link_next_command(char *line, int line_size, char *handle, int handle_size, unsigned int *id);
void server_link_finish_command(unsigned int id, int ok, const char *output);
/* whether the server is linked now: 1, else 0 */
int server_link_linked(void);

/* (the main thread's, now and then) the server's state for the site: a JSON
object */
void server_link_set_status(const char *json);

/* the server's badge (docs/server-badges.md): server_badge.cert in the data
folder (read again when it changes), while the server is linked and the
certificate names the link key. Its bytes (at most size) and their count,
else 0. Checked no further here (server_badge.c reads it) */
int server_link_badge_certificate(unsigned char *certificate, int size);
/* the link key's signature (64 bytes) of message, as a badge's proof: 1,
else 0 (not linked) */
int server_link_badge_sign(const unsigned char *message, int size, unsigned char *signature);
/* what the game made of that certificate (server_badge_check), for
sv_link_status and the panel: enum server_link_badge_check, and the
certificate's tier name ("official"), label and expiry (Unix seconds) */
enum server_link_badge_check
{
	_server_link_badge_unchecked = 0,
	_server_link_badge_good,
	/* not signed by a badge key of this build (or it has none) */
	_server_link_badge_not_signed,
	_server_link_badge_unknown_tier,
	_server_link_badge_expired,
	_server_link_badge_not_yet,
	/* not a certificate at all */
	_server_link_badge_malformed
};
void server_link_set_badge_check(int check, const char *tier, const char *label, unsigned int expires);

/* ---------- matchmaking (server_matchmaking.c; docs/delta/control.md,
Matchmaking): plain types, as everything here */

enum
{
	SERVER_LINK_MATCH_PLAYERS = 16,
	SERVER_LINK_MATCH_ID_SIZE = 33,
	SERVER_LINK_MATCH_TEXT_SIZE = 64,
	SERVER_LINK_TICKET_SIZE = 128,
	/* server_link_take_match's news */
	SERVER_LINK_MATCH_NEW = 1,
	SERVER_LINK_MATCH_CANCEL = 2,
	SERVER_LINK_MATCH_DONE = 4,
};

struct server_link_match_player
{
	unsigned char account[16];
	int slot;
	/* 0 red, 1 blue, -1 none */
	int team;
	int players;
	/* a profile's slot: its machine must be that account, verified */
	int profile;
};

struct server_link_match
{
	char id[SERVER_LINK_MATCH_ID_SIZE];
	char playlist[SERVER_LINK_MATCH_TEXT_SIZE];
	char map[SERVER_LINK_MATCH_TEXT_SIZE];
	char game_type[SERVER_LINK_MATCH_TEXT_SIZE];
	int teams;
	int minimum_players;
	/* (Unix seconds by this server's clock: the site's expiry, less how far
	the site's clock is ahead) */
	unsigned int expires;
	int player_count;
	struct server_link_match_player players[SERVER_LINK_MATCH_PLAYERS];
};

/* (the main thread's) what the site said of matchmaking since last asked:
SERVER_LINK_MATCH_* bits; with _NEW, its latest reservation in match; with
_CANCEL and _DONE, the match IDs in cancel and done (SERVER_LINK_MATCH_ID_SIZE
each; "" otherwise). The site sends a reservation again with each answer
until the server's status shows it */
int server_link_take_match(struct server_link_match *match, char *cancel, char *done);
/* the reservation the server took (its ID; "" or NULL: none), whose tickets
server_link_check_ticket checks */
void server_link_use_match(const char *id);
/* a machine's ticket (SERVER_LINK_TICKET_SIZE bytes) checked against that
reservation, this server and now (Unix seconds, this server's: checked by
the site's clock where the reservation said it): 0 and its account (16
bytes), slot, team (-1 none), players and whether the slot is a profile's;
else not 0, and why in words */
int server_link_check_ticket(const unsigned char *ticket, unsigned int now, unsigned char *account, int *slot,
	int *team, int *players, int *profile, const char **why);

/* (control_link_protocol.c's, as control_link_protocol.h has them) matchmaking's admission rules, plain numbers (the server's main thread
uses them, server_matchmaking.c; the tests run them):
- the milliseconds a machine without a ticket gets: playing or waiting's
  own, at most SERVER_LINK_MATCH_FULL_WAIT while the game is full with
  reserved places open, at most SERVER_LINK_MATCH_REFUSED_WAIT for one
  dropped before in the match
- whether ticketless machines push out reserved players (no wait at all):
  the game full, and their players more than the reserved places open
- whether the game is full with reserved places still open
- the milliseconds a profile's ticket waits for its proof
- what to do with a machine holding a profile's ticket: wait, admit, or
  drop (remembered or not)
- whether a reserved player who never came is a no-show */
enum
{
	SERVER_LINK_MATCH_TICKET_WAIT = 10000,
	SERVER_LINK_MATCH_PLAYING_WAIT = 3000,
	SERVER_LINK_MATCH_FULL_WAIT = 3000,
	SERVER_LINK_MATCH_REFUSED_WAIT = 2000,
	SERVER_LINK_MATCH_IDENTITY_WAIT = 30000,
	SERVER_LINK_MATCH_REFUSED_IDENTITY_WAIT = 12000,
	SERVER_LINK_MATCH_PENDING_WAIT = 0,
	SERVER_LINK_MATCH_PENDING_ADMIT,
	SERVER_LINK_MATCH_PENDING_SLOT_TAKEN,
	SERVER_LINK_MATCH_PENDING_OTHER_ACCOUNT,
	SERVER_LINK_MATCH_PENDING_NOT_VERIFIED,
};
long control_link_match_ticket_wait(int playing, int full, int refused);
int control_link_match_crowded(long maximum_players, long players, long unticketed_players, long open_places);
int control_link_match_full(long maximum_players, long players, long open_places);
long control_link_match_identity_wait(int refused);
int control_link_match_pending(int slot_taken, int verified, int same_account, unsigned long waited, int refused);
int control_link_match_no_show(int arrived, int waited_whole, int shut_out);


#endif
