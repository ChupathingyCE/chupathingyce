/*
P2P_SIGNAL_V5.H

Join signaling's version 5 (p2p_signal_v5.c; the spec's signal-v5.md): the
messages and keys alone, with no state, so that any fork's signaling can
take them in. p2p_signal.c sends and reads them.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __HALO_LINUX_P2P_SIGNAL_V5_H
#define __HALO_LINUX_P2P_SIGNAL_V5_H

#include "p2p_internal.h"

enum
{
	P2P_V5_VERSION = 5,
	/* a request's nonces: the joiner's and the host's */
	P2P_V5_NONCE_SIZE = 8,
	/* the box's nonce: random for every message */
	P2P_V5_BOX_NONCE_SIZE = 12,
	/* HELLO: 'J', 5, kind 0, the joiner's key, its nonce */
	P2P_V5_HELLO_SIZE = 3 + 32 + P2P_V5_NONCE_SIZE,
	/* ACCEPT and PROOF: the header ('A' or 'J', 5, 0 or kind 1, a key and
	both nonces), the box's nonce and the box (its 25 bytes, and its tag) */
	P2P_V5_HEADER_SIZE = 3 + 32 + 2 * P2P_V5_NONCE_SIZE,
	P2P_V5_BOX_PLAINTEXT_SIZE = 1 + 4 * 6,
	P2P_V5_BOXED_SIZE = P2P_V5_HEADER_SIZE + P2P_V5_BOX_NONCE_SIZE + P2P_V5_BOX_PLAINTEXT_SIZE + 16,
	/* the most addresses a box holds */
	P2P_V5_MAXIMUM_CANDIDATES = 4,
};

typedef char p2p_v5_key_size_assert[P2P_KEY_SIZE == 32 && P2P_TAG_SIZE == 16 &&
	P2P_V5_MAXIMUM_CANDIDATES == P2P_MAXIMUM_CANDIDATES ? 1 : -1];

/* a request's keys: the ACCEPT's box, the PROOF's, and the session's secret
(which the tunnel's keys come from, as version 3's) */
struct p2p_v5_keys
{
	unsigned char accept[P2P_SHA256_SIZE];
	unsigned char proof[P2P_SHA256_SIZE];
	unsigned char session[P2P_SHA256_SIZE];
};

/* the keys of a request, from the pair base (version 3's: HMAC of the
X25519 secret, "hceu/2" and both public keys), the invite's token, both
public keys and both nonces */
void p2p_v5_keys(const unsigned char *base, const unsigned char *token, const unsigned char *joiner_public,
	const unsigned char *host_public, const unsigned char *nonce, const unsigned char *host_nonce,
	struct p2p_v5_keys *keys);

/* a HELLO (P2P_V5_HELLO_SIZE bytes) */
void p2p_v5_put_hello(unsigned char *message, const unsigned char *joiner_public, const unsigned char *nonce);
/* whether a message is a HELLO (exactly): its key and nonce, pointers into it */
int p2p_v5_get_hello(const unsigned char *message, int size, const unsigned char **joiner_public,
	const unsigned char **nonce);

/* an ACCEPT (accept: the host's key) or a PROOF (the joiner's key), boxed
with key and box_nonce (P2P_V5_BOX_NONCE_SIZE, random); returns
P2P_V5_BOXED_SIZE. At most P2P_V5_MAXIMUM_CANDIDATES addresses are boxed */
int p2p_v5_put_boxed(unsigned char *message, int accept, const unsigned char *public_key,
	const unsigned char *nonce, const unsigned char *host_nonce, const unsigned char *key,
	const unsigned char *box_nonce, const struct p2p_candidate *candidates, int count);
/* whether a message is an ACCEPT (accept) or a PROOF shaped right: its key
and nonces, pointers into it. Nothing is opened yet */
int p2p_v5_get_boxed(const unsigned char *message, int size, int accept, const unsigned char **public_key,
	const unsigned char **nonce, const unsigned char **host_nonce);
/* a boxed message (shaped right: p2p_v5_get_boxed) opened with key: 1 and
its addresses if it opens, else 0 (another key, or altered) */
int p2p_v5_open_boxed(const unsigned char *message, const unsigned char *key, struct p2p_candidate *candidates,
	int *count);

#endif
