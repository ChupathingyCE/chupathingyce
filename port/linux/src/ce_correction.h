/*
CE_CORRECTION.H

Our player's position as a Custom Edition 1.0.10 server has it, against
what our game predicted (ce_correction.c). The server sends, unreliably,
a local player update (delta 35: a 5-bit sequence number, the last of our
updates it took, and where our biped is after it), or in a vehicle a local
player vehicle update (36: the vehicle and its whole motion). Our game
moves our player at once from its own input (prediction) and records
where each of our updates left it; when the server's word comes, the
difference is the correction:
  - none when it is tiny;
  - smoothed over a few ticks when it is small;
  - a snap when it is large, or when there is nothing to compare with.
Later predictions move by the same difference. A correction moves only
the player's position (and a vehicle's motion): never the facing, and
never what our client sends (the server moves the player from our wishes
alone), so it can't look like a warp or an aimbot's turn to a server's
checks (SAPP's antiwarp, aimbot_ban).

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef CE_CORRECTION_H
#define CE_CORRECTION_H

#include "ce_deltas.h"

enum
{
	CE_CORRECTION_UPDATE_IDS = 64,
	/* the ticks a small correction is spread over */
	CE_CORRECTION_SMOOTH_TICKS = 4,

	/* what a server's update did */
	/* not used: older than one already taken, not a local player update,
	or a position that is not a number or out of the world */
	CE_CORRECTION_IGNORED = 0,
	/* our prediction was right (within CE_CORRECTION_TINY_DISTANCE) */
	CE_CORRECTION_NONE,
	/* off by a little: smoothed (ce_correction_step) */
	CE_CORRECTION_SMOOTH,
	/* off by more than CE_CORRECTION_SNAP_DISTANCE, or nothing to compare: the
	server's position taken at once */
	CE_CORRECTION_SNAP,
};

/* world units: below this our prediction stands; above the snap distance
the server's position is taken at once */
#define CE_CORRECTION_TINY_DISTANCE 0.01f
#define CE_CORRECTION_SNAP_DISTANCE 1.5f
/* a position further out on any axis is not used (nor a prediction) */
#define CE_CORRECTION_WORLD 5000.0f

/* a vehicle's motion, as the game's numbers */
struct ce_correction_motion
{
	int vehicle;
	float position[3];
	float velocity[3];
	float angular_velocity[3];
	float forward[3];
	float up[3];
};

struct ce_correction
{
	/* where each of our updates left our player (by update number) */
	float predicted[CE_CORRECTION_UPDATE_IDS][3];
	unsigned char have[CE_CORRECTION_UPDATE_IDS];
	/* the newest update recorded */
	int newest;
	/* the last sequence number taken (-1: none yet) */
	int sequence;
	/* what is left of a smoothed correction, and its ticks */
	float pending[3];
	int pending_ticks;
	/* the server's last word on our position, and our vehicle's motion */
	float server_position[3];
	struct ce_correction_motion vehicle;
	int have_vehicle;
	/* counts: corrections smoothed, snaps, updates ignored */
	int smoothed;
	int snaps;
	int ignored;
};

void ce_correction_reset(struct ce_correction *correction);
/* where our update update_id (6 bits) left our player, as predicted */
void ce_correction_predicted(struct ce_correction *correction, int update_id, const float position[3]);
/* a local player update (35) or local player vehicle update (36), read
(ce_reader.c), against our player's position now (position: changed by
a snap; a smoothed correction comes through ce_correction_step): one of
CE_CORRECTION_*; taken: the last of our updates the server took (for
ce_input_taken), or -1 */
int ce_correction_update(struct ce_correction *correction, const struct ce_delta *delta, float position[3],
	int *taken);
/* each tick: the part of a smoothed correction to add to the player's
position now (zero when none) */
void ce_correction_step(struct ce_correction *correction, float offset[3]);

#endif
