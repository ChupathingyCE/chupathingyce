/*
NETWORK_HALO2.H

Halo 2's network layer (README.md): the only header the rest of the engine
includes from here: the bit stream, the messages, the transport, the
link, the connections and their streams, the session and the synchronous
game's updates.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef NETWORK_HALO2_H
#define NETWORK_HALO2_H

#include "bitstream_halo2.h"
#include "network_messages_halo2.h"
#include "network_transport_halo2.h"
#include "network_link_halo2.h"
#include "network_streams_halo2.h"
#include "link_connection_halo2.h"
#include "simulation_update_halo2.h"

/* ---------- the session (network_session_halo2.c) */

/* from HALO_H2_NET (host, or join:<address>), HALO_H2_NET_NAME and the
lab's HALO_H2_NET_LAB, HALO_H2_NET_LAB_BASE; 0 when there is no session */
int network_halo2_start_from_environment(void);
int network_halo2_active(void);
/* once a frame: packets in, the session's sends, packets out */
void network_halo2_update(void);
/* the connections' packets and the gateway's out now */
void network_halo2_flush(void);
/* a peer leaves, a host disbands; the link closed */
void network_halo2_stop(void);
int network_halo2_session_members(void);
int network_halo2_session_players(void);

/* ---------- the synchronous game */

/* before each tick: the host waits for HALO_H2_NET_PLAYERS machines (the
first tick) and sends the tick to them; a peer waits for the host's tick
and checks it against its own (the tick, the game time, the seed). The
tick run (its actions) in applied; false: no tick (the session is gone, or
nothing came in time) */
int network_halo2_begin_tick(int32_t tick, int32_t game_time, uint32_t random_seed, struct simulation_halo2_block *applied);
/* a peer runs its ticks on the host's (no pacing of its own) */
int network_halo2_synchronous_client(void);

#endif
