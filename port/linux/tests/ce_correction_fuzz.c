/*
CE_CORRECTION_FUZZ.C

libFuzzer's entry for our player's corrections (port/linux/src/
ce_correction.c): the input's payloads (a byte of length, then the
payload) read by ce_reader.c, each local player update (35, 36) taken
against a few predictions; our player's position must stay a number,
whatever the server sends. Built by tools/test_host_fuzz.py (target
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
static float position[3];

static void delta(void *context, const struct ce_delta *read)
{
	float offset[3];
	int taken, axis;

	(void)context;
	if (read->type != 35 && read->type != 36)
		return;
	ce_correction_update(&correction, read, position, &taken);
	if (taken < -1 || taken >= CE_CORRECTION_UPDATE_IDS)
		__builtin_trap();
	ce_correction_step(&correction, offset);
	for (axis = 0; axis < 3; axis++)
	{
		position[axis] += offset[axis];
		if (!isfinite(position[axis]))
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
	memset(position, 0, sizeof(position));
	for (id = 0; id < 8; id++)
		ce_correction_predicted(&correction, id, position);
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
