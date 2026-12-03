/*
CE_CORRECTION_FUZZ.C

libFuzzer's entry for our player's corrections (port/linux/src/
ce_correction.c): the input's payloads (a byte of length, then the
payload) read by ce_reader.c, each local player update (35, 36) taken
against a few records; the server's position kept must stay a number
in the world, and the replays within the records, whatever it sends. Built by tools/test_host_fuzz.py (target
ce_correction).

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "../src/ce_correction.h"
#include "../src/ce_reader.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

static struct ce_correction correction;

static void delta(void *context, const struct ce_delta *read)
{
	int taken, axis, index, result;

	(void)context;
	if (read->type != 35 && read->type != 36)
		return;
	result = ce_correction_update(&correction, read, &taken);
	if (taken < -1 || taken >= CE_CORRECTION_RECORDS)
		__builtin_trap();
	for (axis = 0; axis < 3; axis++)
	{
		if (!isfinite(correction.position[axis]) || fabsf(correction.position[axis]) > CE_CORRECTION_WORLD)
			__builtin_trap();
	}
	if (result == CE_CORRECTION_REPLAY)
	{
		for (index = 0; index < ce_correction_replays(&correction); index++)
		{
			if (!ce_correction_replay(&correction, index))
				__builtin_trap();
		}
		if (ce_correction_replays(&correction) > CE_CORRECTION_RECORDS)
			__builtin_trap();
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct ce_reader_visitor visitor;
	unsigned char payload[CE_PACKET_SIZE];
	size_t at = 0;
	int id;

	ce_correction_reset(&correction);
	for (id = 0; id < 8; id++)
		ce_correction_sent(&correction, id, 1, NULL, NULL, 0);
	memset(&visitor, 0, sizeof(visitor));
	visitor.delta = delta;
	while (at < size)
	{
		int length = data[at++] % 200 + 2;

		if (length > (int)(size - at))
			length = (int)(size - at);
		if (length < 2)
			break;
		memcpy(payload, data + at, (size_t)length);
		at += (size_t)length;
		/* (its length field set to match) */
		payload[0] = (unsigned char)length;
		payload[1] = (unsigned char)((payload[1] & 0xf8) | ((length >> 8) & 7));
		visitor.compact = payload[1] >> 3 & 1;
		ce_read_server_payload(payload, length, &visitor, NULL);
	}
	return 0;
}
