/*
CE_CORRECTION.C

Our player's position against a Custom Edition 1.0.10 server's word on
it (ce_correction.h).

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "ce_correction.h"

#include <math.h>
#include <string.h>

enum
{
	LOCAL_PLAYER_UPDATE = 35,
	LOCAL_VEHICLE_UPDATE = 36,
	/* the sequence number's range (5 bits): a newer one is up to half
	of it ahead */
	SEQUENCES = 32,
};

void ce_correction_reset(struct ce_correction *correction)
{
	memset(correction, 0, sizeof(*correction));
	correction->sequence = -1;
	correction->newest = -1;
}

/* a place in the world: each axis a number within -5000 to 5000 world
units (all a whole position on the wire can say) */
static int in_world(const float vector[3])
{
	int axis;

	for (axis = 0; axis < 3; axis++)
	{
		if (!isfinite(vector[axis]) || vector[axis] > CE_CORRECTION_WORLD || vector[axis] < -CE_CORRECTION_WORLD)
			return 0;
	}
	return 1;
}

void ce_correction_predicted(struct ce_correction *correction, int update_id, const float position[3])
{
	int id = update_id & (CE_CORRECTION_UPDATE_IDS - 1);

	if (!in_world(position))
		return;
	memcpy(correction->predicted[id], position, sizeof(correction->predicted[id]));
	correction->have[id] = 1;
	correction->newest = id;
	/* (the number half the range back is from long ago: forgotten) */
	correction->have[(id + CE_CORRECTION_UPDATE_IDS / 2) % CE_CORRECTION_UPDATE_IDS] = 0;
}

static int number(const struct ce_delta *delta, int index, unsigned int *value)
{
	int count;
	const unsigned int *numbers = ce_delta_value(delta, index, &count);

	if (!numbers || count != 1)
		return 0;
	*value = numbers[0];
	return 1;
}


/* the vehicle's motion from a local player vehicle update: 1, or 0 */
static int vehicle_motion(struct ce_correction *correction, const struct ce_delta *delta,
	struct ce_correction_motion *motion)
{
	unsigned int vehicle;

	*motion = correction->vehicle;
	if (!number(delta, 2, &vehicle))
		return 0;
	/* (a new vehicle: its last motion is not this one's) */
	if (!correction->have_vehicle || motion->vehicle != (int)vehicle)
	{
		memset(motion, 0, sizeof(*motion));
		motion->vehicle = (int)vehicle;
		if (delta->field[3].form == CE_FORM_OFFSET)
			return 0;
	}
	/* (each part sent; one not sent keeps the last) */
	if (delta->field[3].form != CE_FORM_NOT_SENT && !ce_delta_position(delta, 3, motion->position))
		return 0;
	if (delta->field[4].form != CE_FORM_NOT_SENT && !ce_delta_velocity(delta, 4, motion->velocity))
		return 0;
	if (delta->field[5].form != CE_FORM_NOT_SENT && !ce_delta_velocity(delta, 5, motion->angular_velocity))
		return 0;
	if (delta->field[6].form != CE_FORM_NOT_SENT && !ce_delta_direction(delta, 6, motion->forward))
		return 0;
	if (delta->field[7].form != CE_FORM_NOT_SENT && !ce_delta_direction(delta, 7, motion->up))
		return 0;
	return in_world(motion->position);
}

int ce_correction_update(struct ce_correction *correction, const struct ce_delta *delta, float position[3],
	int *taken)
{
	struct ce_correction_motion motion;
	unsigned int sequence, update_id;
	float server[3], error[3], distance;
	int id, axis, step;

	if (taken)
		*taken = -1;
	if (!correction || !delta || !position ||
		(delta->type != LOCAL_PLAYER_UPDATE && delta->type != LOCAL_VEHICLE_UPDATE) ||
		!number(delta, 0, &sequence) || !number(delta, 1, &update_id))
	{
		if (correction)
			correction->ignored++;
		return CE_CORRECTION_IGNORED;
	}
	/* (sent unreliably: one older than the last taken comes too late) */
	if (correction->sequence >= 0)
	{
		int ahead = ((int)sequence - correction->sequence + SEQUENCES) % SEQUENCES;

		if (!ahead || ahead >= SEQUENCES / 2)
		{
			correction->ignored++;
			return CE_CORRECTION_IGNORED;
		}
	}
	id = (int)update_id & (CE_CORRECTION_UPDATE_IDS - 1);
	/* (the server's position: what it sent, any part not sent as we had it) */
	memcpy(server, correction->have[id] ? correction->predicted[id] : position, sizeof(server));
	if (delta->type == LOCAL_PLAYER_UPDATE)
	{
		if (delta->field[2].form != CE_FORM_NOT_SENT && (ce_delta_reals(delta, 2, server) != 3 || !in_world(server)))
		{
			correction->ignored++;
			return CE_CORRECTION_IGNORED;
		}
	}
	else
	{
		if (!vehicle_motion(correction, delta, &motion))
		{
			correction->ignored++;
			return CE_CORRECTION_IGNORED;
		}
		correction->vehicle = motion;
		correction->have_vehicle = 1;
		memcpy(server, motion.position, sizeof(server));
	}
	correction->sequence = (int)sequence;
	if (taken)
		*taken = id;
	memcpy(correction->server_position, server, sizeof(server));
	if (!correction->have[id])
	{
		/* (nothing to compare with: the server's position, at once) */
		memcpy(position, server, sizeof(server));
		memset(correction->pending, 0, sizeof(correction->pending));
		correction->pending_ticks = 0;
		correction->snaps++;
		return CE_CORRECTION_SNAP;
	}
	for (axis = 0; axis < 3; axis++)
		error[axis] = server[axis] - correction->predicted[id][axis];
	distance = sqrtf(error[0] * error[0] + error[1] * error[1] + error[2] * error[2]);
	if (distance < CE_CORRECTION_TINY_DISTANCE)
		return CE_CORRECTION_NONE;
	/* (this update's prediction and every later one move by the error) */
	memcpy(correction->predicted[id], server, sizeof(server));
	for (step = 1; step < CE_CORRECTION_UPDATE_IDS / 2; step++)
	{
		int later = (id + step) % CE_CORRECTION_UPDATE_IDS;

		if (!correction->have[later])
			break;
		for (axis = 0; axis < 3; axis++)
			correction->predicted[later][axis] += error[axis];
		if (later == correction->newest)
			break;
	}
	if (distance > CE_CORRECTION_SNAP_DISTANCE)
	{
		for (axis = 0; axis < 3; axis++)
			position[axis] += error[axis] + correction->pending[axis];
		memset(correction->pending, 0, sizeof(correction->pending));
		correction->pending_ticks = 0;
		correction->snaps++;
		return CE_CORRECTION_SNAP;
	}
	for (axis = 0; axis < 3; axis++)
		correction->pending[axis] += error[axis];
	correction->pending_ticks = CE_CORRECTION_SMOOTH_TICKS;
	correction->smoothed++;
	return CE_CORRECTION_SMOOTH;
}

void ce_correction_step(struct ce_correction *correction, float offset[3])
{
	int axis;

	for (axis = 0; axis < 3; axis++)
	{
		offset[axis] = 0.0f;
		if (correction->pending_ticks > 0)
		{
			offset[axis] = correction->pending[axis] / (float)correction->pending_ticks;
			correction->pending[axis] -= offset[axis];
		}
	}
	if (correction->pending_ticks > 0)
		correction->pending_ticks--;
}
