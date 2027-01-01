/*
NETWORK_HALO2.H

Halo 2's network layer (README.md): the only header the rest of the engine
includes from here. Today that is the bit stream and the messages; the
transport, the link and the session join it as they come over.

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

/* ---------- the session (network_session_halo2.c) */

/* from HALO_H2_NET (host, or join:<address>), HALO_H2_NET_NAME and the
lab's HALO_H2_NET_LAB, HALO_H2_NET_LAB_BASE; 0 when there is no session */
int network_halo2_start_from_environment(void);
int network_halo2_active(void);
/* once a frame: packets in, the session's sends, packets out */
void network_halo2_update(void);
/* a peer leaves, a host disbands; the link closed */
void network_halo2_stop(void);
int network_halo2_session_members(void);
int network_halo2_session_players(void);

#endif
