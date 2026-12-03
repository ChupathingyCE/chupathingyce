/*
CE_CORRECTION_TEST.C

Our player's corrections from a Custom Edition server's local player
updates (port/linux/src/ce_correction.c), the updates written by our
dedicated server's writers (server/platform/ce_messages.c) and read by
our client's reader (ce_reader.c).

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "../src/ce_correction.h"
#include "../src/ce_reader.h"
#include "../src/ce_wire.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition) \
	do \
	{ \
		if (!(condition)) \
		{ \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

static struct ce_delta read_delta;
static int deltas;

static void on_delta(void *context, const struct ce_delta *delta)
{
	(void)context;
	read_delta = *delta;
	deltas++;
}

static void read_one(const unsigned char *payload, int length)
{
	struct ce_reader_visitor visitor;

	memset(&visitor, 0, sizeof(visitor));
	visitor.delta = on_delta;
	deltas = 0;
	CHECK(ce_read_server_payload(payload, length, &visitor, NULL) == 1 && deltas == 1);
}

/* the server's local player update, read */
static const struct ce_delta *local(int sequence, int update_id, float x, float y, float z)
{
	unsigned char out[64];
	struct ce_payload writer;
	float position[3];

	position[0] = x;
	position[1] = y;
	position[2] = z;
	ce_payload_begin(&writer, out, sizeof(out));
	ce_payload_put_local_player_update(&writer, sequence, update_id, position);
	read_one(out, ce_payload_end(&writer));
	return &read_delta;
}

static int near(float a, float b)
{
	return fabsf(a - b) < 0.0001f;
}

static void test_player(void)
{
	struct ce_correction correction;
	float position[3] = { 0.0f, 0.0f, 0.0f }, predicted[3], offset[3], total = 0.0f;
	int taken, index, result;

	ce_correction_reset(&correction);
	/* (none predicted yet: the server's position, at once) */
	result = ce_correction_update(&correction, local(1, 63, 10.0f, 20.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_SNAP && taken == 63);
	CHECK(position[0] == 10.0f && position[1] == 20.0f && position[2] == 3.0f);
	/* (our updates 0 to 5, each a unit further along x) */
	for (index = 0; index <= 5; index++)
	{
		predicted[0] = 10.0f + (float)index;
		predicted[1] = 20.0f;
		predicted[2] = 3.0f;
		ce_correction_predicted(&correction, index, predicted);
	}
	position[0] = 15.0f;
	/* (the server agrees with update 3, within a hair: nothing moves) */
	result = ce_correction_update(&correction, local(2, 3, 13.005f, 20.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_NONE && taken == 3 && position[0] == 15.0f);
	/* (update 4 half a unit further: smoothed over 4 ticks; later
	predictions move along) */
	result = ce_correction_update(&correction, local(3, 4, 14.5f, 20.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_SMOOTH && position[0] == 15.0f);
	CHECK(near(correction.predicted[5][0], 15.5f));
	for (index = 0; index < 6; index++)
	{
		ce_correction_step(&correction, offset);
		total += offset[0];
		CHECK(offset[1] == 0.0f && offset[2] == 0.0f);
	}
	CHECK(near(total, 0.5f));
	/* (an update sent before the last one, coming late: not used) */
	result = ce_correction_update(&correction, local(2, 5, 99.0f, 0.0f, 0.0f), position, &taken);
	CHECK(result == CE_CORRECTION_IGNORED && taken == -1 && position[0] == 15.0f);
	/* (update 5 three units off: a snap) */
	result = ce_correction_update(&correction, local(4, 5, 18.5f, 20.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_SNAP && near(position[0], 18.0f));
	/* (sequence numbers go round: 18, 31, then 0) */
	result = ce_correction_update(&correction, local(18, 5, 18.5f, 20.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_NONE);
	result = ce_correction_update(&correction, local(31, 5, 18.5f, 20.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_NONE);
	result = ce_correction_update(&correction, local(0, 5, 18.5f, 20.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_NONE && taken == 5);
	/* (a position that is not a number: not used) */
	result = ce_correction_update(&correction, local(1, 5, NAN, 20.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_IGNORED && near(position[0], 18.0f));
	/* (nor one far out of the world: no overflow into our position) */
	result = ce_correction_update(&correction, local(1, 5, 3.0e38f, 20.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_IGNORED && near(position[0], 18.0f));
	result = ce_correction_update(&correction, local(1, 5, 18.5f, -5001.0f, 3.0f), position, &taken);
	CHECK(result == CE_CORRECTION_IGNORED && near(position[1], 20.0f));
}

static void test_vehicle(void)
{
	struct ce_correction correction;
	struct ce_vehicle_motion motion;
	unsigned char out[128];
	struct ce_payload writer;
	float position[3] = { 0.0f, 0.0f, 0.0f };
	static const float forward[3] = { 1.0f, 0.0f, 0.0f }, up[3] = { 0.0f, 0.0f, 1.0f };
	int taken, result;

	ce_correction_reset(&correction);
	memset(&motion, 0, sizeof(motion));
	motion.position[0] = 30.0f;
	motion.position[1] = -40.0f;
	motion.position[2] = 2.0f;
	motion.velocity[0] = 0.5f;
	ce_direction(forward, motion.forward);
	ce_direction(up, motion.up);
	ce_payload_begin(&writer, out, sizeof(out));
	ce_payload_put_local_vehicle_update(&writer, 7, 12, 40, &motion);
	read_one(out, ce_payload_end(&writer));
	result = ce_correction_update(&correction, &read_delta, position, &taken);
	CHECK(result == CE_CORRECTION_SNAP && taken == 12 && correction.have_vehicle && correction.vehicle.vehicle == 40);
	CHECK(fabsf(position[0] - 30.0f) < 0.001f && fabsf(position[1] + 40.0f) < 0.001f);
	CHECK(fabsf(correction.vehicle.velocity[0] - 0.5f) < 0.0001f && fabsf(correction.vehicle.forward[0] - 1.0f) < 0.0001f);
	/* (not a local update) */
	ce_payload_begin(&writer, out, sizeof(out));
	ce_payload_put_object_delete(&writer, 40);
	read_one(out, ce_payload_end(&writer));
	CHECK(ce_correction_update(&correction, &read_delta, position, &taken) == CE_CORRECTION_IGNORED);
}

int main(void)
{
	test_player();
	test_vehicle();
	if (failures)
	{
		fprintf(stderr, "%d failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
