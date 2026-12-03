/*
CE_READER.H

Our client's reader of what a Custom Edition 1.0.10 server sends in a
payload: its data packets (byte messages, version first, type last) and
its message deltas, read into the same records our dedicated server
writes them from (server/platform/ce_messages.h, the layouts checked
against our captures of Custom Edition's own server).

A delta carries no length, so one this reader doesn't know ends the
payload: what follows it is left unread (unknown_delta says which). It
knows the game settings (33), the server's keep-alive (53) and the
game's end (22) for now; the object stream comes next.

What a server sends is anyone's: every length and count is checked, and a
payload that breaks a rule stops where it breaks.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef CE_READER_H
#define CE_READER_H

#include "../../../server/platform/ce_messages.h"

enum
{
	/* the server's keep-alive: entries, at most */
	CE_KEEP_ALIVE_ENTRIES = 16,
};

/* each kind's callback (any may be NULL) */
struct ce_reader_visitor
{
	void (*message)(void *context, const unsigned char *message, int length);
	void (*game_settings)(void *context, const struct ce_game_settings *settings);
	/* each entry: a roster slot and a number (a player's ping in
	milliseconds) */
	void (*server_keep_alive)(void *context, int count, const int slots[CE_KEEP_ALIVE_ENTRIES],
		const unsigned int values[CE_KEEP_ALIVE_ENTRIES]);
	void (*postgame_mode)(void *context, unsigned int mode);
	/* a delta not read (the rest of the payload is left): its type, and
	whether it sent only some fields */
	void (*unknown_delta)(void *context, int type, int some_fields);
};

/* a server's payload, each thing in it to the visitor: how many were read,
or -1 when its length field is wrong or a message or delta in it breaks a
rule (those before it were read) */
int ce_read_server_payload(const unsigned char *payload, int length, const struct ce_reader_visitor *visitor,
	void *context);

#endif
