/*
POR2_HALO2.H

Kirk's "por2" wire for Halo 2 System Link between PCs: how a Chupathingy
Halo 2 machine plays with copies of Kirk's PC build.

Kirk's PC build has no XNet. In its place his port puts a 60-byte header
of its own in front of every datagram (the magic "por2", the kind, the
send order, a mark for the machine a datagram is for, the sender's whole
title address, the session's key id), moves every game port up by a port
base (30000 by default, so 31000 to 31006), and answers the game's XNet
calls itself: each peer gets a made-up secure address 0.x.y.z, a session
key must be registered before its datagrams are taken, and a connection
is opened by a probe that the other copy answers on port 1002.

This module speaks that wire, written anew in C from Kirk's code and notes:
kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later, by Kirk
(kirklandsig): K/port/online/online_host.h (the header, the kinds, the port
base), online_sockets.cpp (filling and judging headers, sendto/recvfrom),
online_machines.cpp (the title address, the marks, secure addresses,
connections and closes), online_probes.cpp (probes, replies, hellos) and
docs/how_it_works.md. Only that protocol is taken from his port/ folder
(Milenko's decision, 01-01); nothing of his host-side socket code, voice,
accounts or tests, and nothing of the XDK or XNet's own workings.

It is Halo 2's alone and chosen per run: HALO_H2_NET_WIRE=por2. Without it
Halo 2 keeps its lab transport, and Halo 1's networking, its Legacy wire
and Delta are never touched by anything here.

Settings (the environment, read when the transport starts):
- HALO_H2_NET_WIRE=por2: this run speaks por2;
- HALO_H2_POR2_ADDRESS: this machine's IPv4 address (default 127.0.0.1,
  this computer alone; a LAN game names the LAN address);
- HALO_H2_POR2_PORT_BASE: the port base (default 30000, Kirk's);
- HALO_H2_POR2_BROADCAST: where a broadcast goes, addresses separated by
  commas (default 255.255.255.255; with a 127.x address, this computer);
- HALO_H2_POR2_LINK_BASES: the other copies' port bases that a broadcast
  reaches as well, separated by commas (Kirk's PORT_ONLINE_LINK_BASES);
- HALO_H2_POR2_NAME: the machine's six name bytes as twelve hex digits (for
  tests; by default random for each run);
- HALO_H2_POR2_TRACE: a file that gets every frame sent and taken, in hex.

SPDX-FileCopyrightText: 2026 kirklandsig (halo2-decompiled), the por2 protocol
SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef POR2_HALO2_H
#define POR2_HALO2_H

#include <stdint.h>

struct network_halo2_address;

enum
{
	/* K online_host.h PORT_NET_FRAME_SIZE and the kinds */
	POR2_HALO2_FRAME_SIZE = 60,
	POR2_HALO2_FRAME_PLAIN = 1,
	POR2_HALO2_FRAME_SECURE = 2,
	POR2_HALO2_FRAME_QOS_PROBE = 3,
	POR2_HALO2_FRAME_QOS_REPLY = 4,
	POR2_HALO2_FRAME_HELLO = 5,
	POR2_HALO2_FRAME_CLOSE = 6,

	/* K xtl_net.h: an XNADDR, the game's title address, is 0x24 bytes */
	POR2_HALO2_ADDRESS_SIZE = 0x24,
	POR2_HALO2_KEY_ID_SIZE = 8,

	/* K online_host.h PORT_NET_PORT_BASE_DEFAULT, PORT_NET_PORT_BASE_STEP */
	POR2_HALO2_PORT_BASE_DEFAULT = 30000,
	POR2_HALO2_PORT_BASE_STEP = 100,
	/* K online_probes.cpp port_qos_game_port; 1003 is held while the base is this copy's */
	POR2_HALO2_PROBE_PORT = 1002,
	POR2_HALO2_HOLD_PORT = 1003,
};

/* K XNetGetConnectStatus's answers (docs/how_it_works.md, "Connections") */
enum
{
	_por2_halo2_status_idle,
	_por2_halo2_status_pending,
	_por2_halo2_status_connected,
	_por2_halo2_status_lost,
};

/* the wire chosen for this run, from the environment: 1 for por2. It opens
the probe port; 0 (and the lab or the plain transport) otherwise, or when
its sockets don't open */
int por2_halo2_start(void);
void por2_halo2_stop(void);
int por2_halo2_active(void);

/* this machine's host address (host byte order) and the host port that a
game port has here */
uint32_t por2_halo2_host_address(void);
int por2_halo2_host_port(uint16_t game_port);
/* this machine's title address (K port_own_address): the host address,
0, the base, the name, zeros */
void por2_halo2_title_address(unsigned char address[POR2_HALO2_ADDRESS_SIZE]);

/* The game's sockets. A send to a secure address (0.x.y.z) goes as a
secure frame under the peer's key, a broadcast (255.255.255.255) as a
plain frame to every way por2 broadcasts to, anything else as a plain
frame at the game port plus this copy's base. A read returns the next
datagram for the game: a plain one's sender is its host address, a secure
one's its secure address, the port less the sender's base. Both return a
byte count, or -1 with *error a Winsock error number (10035 would block,
10065 host unreachable). */
int por2_halo2_send(int socket, void const *buffer, int length, struct network_halo2_address const *to, int *error);
int por2_halo2_receive(int socket, void *buffer, int length, struct network_halo2_address *from, int *error);

/* once a frame (K transport_update's poll of the link): the probe port's
hellos, probes, replies and closes; the connections' retries and limits;
this copy's hello */
void por2_halo2_update(void);

/* The game's XNet calls as Kirk's port answers them (K
online_machines.cpp). 0 is success, as XNet's are. */
int por2_halo2_register_key(unsigned char const kid[POR2_HALO2_KEY_ID_SIZE]);
int por2_halo2_unregister_key(unsigned char const kid[POR2_HALO2_KEY_ID_SIZE]);
/* XNetXnAddrToInAddr: a peer's title address under a registered key to its
secure address; this machine's own to 127.0.0.1 (host byte order) */
int por2_halo2_address_to_secure(unsigned char const address[POR2_HALO2_ADDRESS_SIZE],
	unsigned char const kid[POR2_HALO2_KEY_ID_SIZE], uint32_t *secure);
/* XNetInAddrToXnAddr: a secure address back to the title address and key */
int por2_halo2_secure_to_address(uint32_t secure, unsigned char address[POR2_HALO2_ADDRESS_SIZE],
	unsigned char kid[POR2_HALO2_KEY_ID_SIZE]);
/* XNetConnect, XNetGetConnectStatus, XNetUnregisterInAddr */
int por2_halo2_connect(uint32_t secure);
int32_t por2_halo2_connect_status(uint32_t secure);
int por2_halo2_unregister_secure(uint32_t secure);
/* whether an address (host byte order) is one of por2's secure ones */
int por2_halo2_is_secure(uint32_t address);

/* 32 random bits from the host's source, for ids that two copies on one
computer mustn't share (their host addresses are the same) */
uint32_t por2_halo2_random_word(void);

/* for the log at the end: frames sent and taken, dropped, connections made */
void por2_halo2_log_totals(void);

#endif
