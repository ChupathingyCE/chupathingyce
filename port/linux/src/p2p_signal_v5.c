/*
P2P_SIGNAL_V5.C

Join signaling's version 5 (p2p_signal_v5.h; the spec's signal-v5.md). In
versions 3 and 4 a JOIN and an ACCEPT carry each machine's addresses sealed
only with the invite's key, which every holder of the invite has. In
version 5 the joiner's first JOIN (HELLO) carries no addresses; the host's
ACCEPT boxes its addresses with a key only the joiner can work out (from
their X25519 secret, the invite's token and both nonces), and the joiner's
addresses travel boxed the same way in its PROOF. Another holder of the
invite watching the brokers reads keys and nonces, never an address.

Only SHA-256, HMAC-SHA256 and ChaCha20-Poly1305 (p2p_crypto.c), which every
version of the signaling already uses: no state, and nothing of Delta's.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "platform.h"
#include "p2p_signal_v5.h"

#include <string.h>

static const char salt_label[] = "delta signal v5 salt";
static const char transcript_label[] = "delta signal v5 transcript";
static const char keys_label[] = "delta signal v5 keys";

void p2p_v5_keys(const unsigned char *base, const unsigned char *token, const unsigned char *joiner_public,
	const unsigned char *host_public, const unsigned char *nonce, const unsigned char *host_nonce,
	struct p2p_v5_keys *keys)
{
	unsigned char salt[P2P_SHA256_SIZE];
	unsigned char prk[P2P_SHA256_SIZE];
	unsigned char transcript[sizeof(transcript_label) - 1 + 2 * P2P_KEY_SIZE + 2 * P2P_V5_NONCE_SIZE];
	unsigned char block[P2P_SHA256_SIZE + sizeof(keys_label) - 1 + P2P_SHA256_SIZE + 1];
	unsigned char *out[3];
	int size = 0;
	int index;

	/* HKDF-Extract (RFC 5869), its salt the invite's */
	p2p_hmac_sha256(token, P2P_TOKEN_SIZE, salt_label, (int)sizeof(salt_label) - 1, salt);
	p2p_hmac_sha256(salt, P2P_SHA256_SIZE, base, P2P_SHA256_SIZE, prk);
	memcpy(transcript, transcript_label, sizeof(transcript_label) - 1);
	size = (int)sizeof(transcript_label) - 1;
	memcpy(transcript + size, joiner_public, P2P_KEY_SIZE);
	size += P2P_KEY_SIZE;
	memcpy(transcript + size, host_public, P2P_KEY_SIZE);
	size += P2P_KEY_SIZE;
	memcpy(transcript + size, nonce, P2P_V5_NONCE_SIZE);
	size += P2P_V5_NONCE_SIZE;
	memcpy(transcript + size, host_nonce, P2P_V5_NONCE_SIZE);
	size += P2P_V5_NONCE_SIZE;
	/* HKDF-Expand: T(n) = HMAC(PRK, T(n - 1) | info | n), info the label and
	the transcript's hash */
	out[0] = keys->accept;
	out[1] = keys->proof;
	out[2] = keys->session;
	for (index = 0; index < 3; index++)
	{
		int at = 0;

		if (index)
		{
			memcpy(block, out[index - 1], P2P_SHA256_SIZE);
			at = P2P_SHA256_SIZE;
		}
		memcpy(block + at, keys_label, sizeof(keys_label) - 1);
		at += (int)sizeof(keys_label) - 1;
		p2p_sha256(transcript, size, block + at);
		at += P2P_SHA256_SIZE;
		block[at++] = (unsigned char)(index + 1);
		p2p_hmac_sha256(prk, P2P_SHA256_SIZE, block, at, out[index]);
	}
	memset(prk, 0, sizeof(prk));
}

void p2p_v5_put_hello(unsigned char *message, const unsigned char *joiner_public, const unsigned char *nonce)
{
	message[0] = 'J';
	message[1] = P2P_V5_VERSION;
	message[2] = 0;
	memcpy(message + 3, joiner_public, P2P_KEY_SIZE);
	memcpy(message + 3 + P2P_KEY_SIZE, nonce, P2P_V5_NONCE_SIZE);
}

int p2p_v5_get_hello(const unsigned char *message, int size, const unsigned char **joiner_public,
	const unsigned char **nonce)
{
	if (size != P2P_V5_HELLO_SIZE || message[0] != 'J' || message[1] != P2P_V5_VERSION || message[2] != 0)
		return 0;
	*joiner_public = message + 3;
	*nonce = message + 3 + P2P_KEY_SIZE;
	return 1;
}

int p2p_v5_put_boxed(unsigned char *message, int accept, const unsigned char *public_key,
	const unsigned char *nonce, const unsigned char *host_nonce, const unsigned char *key,
	const unsigned char *box_nonce, const struct p2p_candidate *candidates, int count)
{
	unsigned char plaintext[P2P_V5_BOX_PLAINTEXT_SIZE];
	int index;

	message[0] = accept ? 'A' : 'J';
	message[1] = P2P_V5_VERSION;
	/* (an ACCEPT's reserved byte; a PROOF's kind) */
	message[2] = accept ? 0 : 1;
	memcpy(message + 3, public_key, P2P_KEY_SIZE);
	memcpy(message + 3 + P2P_KEY_SIZE, nonce, P2P_V5_NONCE_SIZE);
	memcpy(message + 3 + P2P_KEY_SIZE + P2P_V5_NONCE_SIZE, host_nonce, P2P_V5_NONCE_SIZE);
	memcpy(message + P2P_V5_HEADER_SIZE, box_nonce, P2P_V5_BOX_NONCE_SIZE);
	if (count < 0)
		count = 0;
	if (count > P2P_V5_MAXIMUM_CANDIDATES)
		count = P2P_V5_MAXIMUM_CANDIDATES;
	/* (always four entries: the box's size says nothing of how many) */
	memset(plaintext, 0, sizeof(plaintext));
	plaintext[0] = (unsigned char)count;
	for (index = 0; index < count; index++)
	{
		unsigned int address = (unsigned int)candidates[index].address;

		memcpy(plaintext + 1 + index * 6, &address, 4);
		memcpy(plaintext + 1 + index * 6 + 4, &candidates[index].port, 2);
	}
	p2p_aead_seal(key, box_nonce, message, P2P_V5_HEADER_SIZE, plaintext, P2P_V5_BOX_PLAINTEXT_SIZE,
		message + P2P_V5_HEADER_SIZE + P2P_V5_BOX_NONCE_SIZE);
	memset(plaintext, 0, sizeof(plaintext));
	return P2P_V5_BOXED_SIZE;
}

int p2p_v5_get_boxed(const unsigned char *message, int size, int accept, const unsigned char **public_key,
	const unsigned char **nonce, const unsigned char **host_nonce)
{
	if (size != P2P_V5_BOXED_SIZE || message[0] != (accept ? 'A' : 'J') || message[1] != P2P_V5_VERSION ||
		message[2] != (accept ? 0 : 1))
	{
		return 0;
	}
	*public_key = message + 3;
	*nonce = message + 3 + P2P_KEY_SIZE;
	*host_nonce = message + 3 + P2P_KEY_SIZE + P2P_V5_NONCE_SIZE;
	return 1;
}

int p2p_v5_open_boxed(const unsigned char *message, const unsigned char *key, struct p2p_candidate *candidates,
	int *count)
{
	unsigned char plaintext[P2P_V5_BOX_PLAINTEXT_SIZE];
	int index;

	if (p2p_aead_open(key, message + P2P_V5_HEADER_SIZE, message, P2P_V5_HEADER_SIZE,
		message + P2P_V5_HEADER_SIZE + P2P_V5_BOX_NONCE_SIZE, P2P_V5_BOX_PLAINTEXT_SIZE + P2P_TAG_SIZE,
		plaintext) != P2P_V5_BOX_PLAINTEXT_SIZE || plaintext[0] > P2P_V5_MAXIMUM_CANDIDATES)
	{
		return 0;
	}
	*count = plaintext[0];
	for (index = 0; index < *count; index++)
	{
		unsigned int address;

		memcpy(&address, plaintext + 1 + index * 6, 4);
		candidates[index].address = address;
		memcpy(&candidates[index].port, plaintext + 1 + index * 6 + 4, 2);
	}
	memset(plaintext, 0, sizeof(plaintext));
	return 1;
}
