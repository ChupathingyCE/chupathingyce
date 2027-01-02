/*
AI_VEHICLE_EVENTS_HALO2.C

Halo 2's AI notices of a rider leaving a vehicle (ai_halo2.h): the player's
seat held for a while, and an actor's memory of its ride.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/ai/ai_vehicle_events.cpp
(ai_player_vehicle_exited, ai_actor_vehicle_exited); each function cites
its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "units/units_halo2.h"
#include "units/vehicles_halo2.h"

#include <math.h>

/* ---------- constants */

/* K ai_vehicle_events.cpp */
#define AI_VEHICLE_EVENTS_HALO2_SEAT_RESERVATION_SECONDS 10.0f
#define AI_VEHICLE_EVENTS_HALO2_EXITING_PLAYER_ATTENTION_SECONDS 2.0f
#define AI_VEHICLE_EVENTS_HALO2_VEHICLE_MEMORY_SECONDS 15
/* K k_actor_crouch_request_flag: the crouch button of the actor's requests */
#define AI_VEHICLE_EVENTS_HALO2_CROUCH_REQUEST_FLAG 0x1UL

/* ---------- private code */

static boolean ai_vehicle_events_halo2_active(
	void)
{
	struct ai_globals_halo2 const *globals = (struct ai_globals_halo2 const *)main_halo2_storage.ai_globals;

	return globals && globals->active;
}

/* ---------- public code */

/* K ai_player_vehicle_exited (ai_vehicle_events.cpp @retail 0x1bbcc0): the
seat the player left held for ten seconds; each actor still riding starts
with two seconds of attention on the player (K ai_player_get over the
campaign's AI players) */
void ai_halo2_player_vehicle_exited(
	long player_index,
	long vehicle_index,
	long seat_index)
{
	struct ai_player_halo2 *players = (struct ai_player_halo2 *)main_halo2_storage.ai_players;
	struct main_halo2_game_time const *time = main_halo2_game_time();
	struct ai_player_halo2 *ai_player = NULL;
	long slot, player_slot = NONE;

	if (!ai_vehicle_events_halo2_active() || !players || !time)
		return;
	for (slot = 0; slot < AI_HALO2_PLAYER_COUNT; slot++)
	{
		if (players[slot].player_index == player_index)
		{
			player_slot = slot;
			ai_player = &players[slot];
			break;
		}
	}
	if (ai_player)
	{
		struct unit_halo2_rider_iterator iterator;

		ai_player->reserved_vehicle_index = vehicle_index;
		ai_player->reserved_seat_index = (short)seat_index;
		ai_player->seat_reservation_ticks = (short)lrintf((real)time->ticks_per_second * AI_VEHICLE_EVENTS_HALO2_SEAT_RESERVATION_SECONDS);
		unit_halo2_rider_iterator_begin(&iterator, vehicle_index);
		while (unit_halo2_rider_iterator_next(&iterator))
		{
			struct unit_halo2 const *rider = unit_halo2_get(iterator.child_index);
			struct actor_halo2 *actor = rider && rider->actor_index != NONE ? actor_halo2_get(rider->actor_index) : NULL;

			if (actor)
			{
				actor->attention_player_slot = (short)player_slot;
				actor->player_attention_ticks = (short)lrintf((real)time->ticks_per_second *
					AI_VEHICLE_EVENTS_HALO2_EXITING_PLAYER_ATTENTION_SECONDS);
				actor->player_attention_loss_ticks = 0;
			}
		}
	}
}

/* K ai_actor_vehicle_exited (ai_vehicle_events.cpp @retail 0x1bba70), the
actor's memory of the ride: the seat and vehicle for fifteen seconds,
whether it was overturned, and the crouch dropped. (K's choice of squad
on the way out, back to the one it came from or a search for another,
comes with the AI's vehicle squads: an actor that isn't waiting for one
forgets its return squad, as in K) */
void ai_halo2_actor_vehicle_exited(
	long actor_index,
	long vehicle_index,
	long seat_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();

	if (!ai_vehicle_events_halo2_active() || !actor || !time)
		return;
	if (!actor->is_awaiting_squad)
		actor->return_squad_index = NONE;
	actor->last_seat_index = (short)seat_index;
	actor->last_vehicle_index = vehicle_index;
	actor->vehicle_memory_ticks = (short)(time->ticks_per_second * AI_VEHICLE_EVENTS_HALO2_VEHICLE_MEMORY_SECONDS);
	actor->was_vehicle_overturned = (unsigned char)vehicle_halo2_is_overturned(vehicle_index);
	actor->is_crouching = FALSE;
	actor->unit_action_requests &= ~AI_VEHICLE_EVENTS_HALO2_CROUCH_REQUEST_FLAG;
}

#endif
