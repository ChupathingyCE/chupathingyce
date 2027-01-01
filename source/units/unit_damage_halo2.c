/*
UNIT_DAMAGE_HALO2.C

What a Halo 2 unit does when damage reaches it (unit_damage_halo2.h).
damage_halo2_apply_to_object reports each object's share of a hit; a
unit remembers the attacker for the kill's credit (the score reads the
four damage sources, game_engine_halo2.c) and on a fatal hit dies: its
player lets go of it and its hands drop their weapons.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/characters/unit_object_type.cpp; each function cites its original.
What isn't here yet, each where Kirk has it: the lethal region's grenade,
the camera's feedback, the lingering damage report, camouflage, reactions
and dialogue, the AI's reports and impulses, the stun, the biped's death
(K biped_on_death: the ragdoll and the flashlight), the garbage timer, the
riders' exit, the holstered weapons, equipment and grenades, and the
interrupted actions.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "units/unit_damage_halo2.h"
#include "units/units_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "game/players_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"

/* ---------- constants */

enum
{
	/* K e_damage_category (damage.h) */
	_unit_damage_halo2_category_driver_credit = 9,
};

#define UNIT_DAMAGE_HALO2_ENEMY_KILL_GAP_SECONDS 4.0f /* K k_enemy_kill_gap_seconds */

/* ---------- public code */

/* K unit_remember_attacker (@retail 0xca700): the hit added to each slot of
the same player or object, else a free slot or the oldest that isn't the
largest; a hostile fatal hit counts a kill for the responsible unit (its
driver for driver credit, else its gunner). (The AI's reset of the count
comes with the AI: multiplayer runs none) */
void unit_damage_halo2_remember_attacker(
	long unit_index,
	real amount,
	short damage_category,
	boolean was_fatal,
	long attacker_player_index,
	short attacker_team,
	long attacker_object_index,
	unsigned char damage_code)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	struct unit_halo2 *responsible = NULL;
	struct player_halo2 const *player;
	long now = time ? time->game_time : 0;
	boolean found = FALSE;
	long i, last;

	if (!unit)
		return;
	for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
	{
		struct unit_halo2_damage_source *source = &unit->damage_sources[i];

		if ((attacker_player_index != NONE && source->player_index == attacker_player_index) ||
			(attacker_object_index != NONE && source->object_index == attacker_object_index))
		{
			source->amount += amount;
			source->time = now;
			unit->damage_codes[i] = damage_code;
			found = TRUE;
		}
	}
	if (!found)
	{
		short slot = NONE;

		for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
		{
			if (unit->damage_sources[i].time == NONE)
			{
				slot = (short)i;
				break;
			}
		}
		if (slot == NONE)
		{
			short largest = 0;

			for (i = 1; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
				if (unit->damage_sources[i].amount > unit->damage_sources[largest].amount)
					largest = (short)i;
			for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
			{
				if (i != largest && (slot == NONE ||
					(unsigned long)unit->damage_sources[i].time < (unsigned long)unit->damage_sources[slot].time))
				{
					slot = (short)i;
				}
			}
		}
		unit->damage_sources[slot].object_index = attacker_object_index;
		unit->damage_sources[slot].player_index = attacker_player_index;
		unit->damage_sources[slot].amount = amount;
		unit->damage_sources[slot].time = now;
		unit->damage_codes[slot] = damage_code;
	}
	if (!was_fatal || attacker_team == NONE || !game_allegiances_halo2_team_hostile(unit->team, attacker_team))
		return;
	player = attacker_player_index != NONE ? player_halo2_get(attacker_player_index) : NULL;
	if (player && player->unit_index != NONE)
		responsible = unit_halo2_get(player->unit_index);
	if (!responsible)
	{
		responsible = attacker_object_index != NONE ? unit_halo2_get(attacker_object_index) : NULL;
		if (!responsible)
			return;
	}
	if (damage_category == _unit_damage_halo2_category_driver_credit)
	{
		if (responsible->driver_index != NONE && unit_halo2_get(responsible->driver_index))
			responsible = unit_halo2_get(responsible->driver_index);
	}
	else if (responsible->gunner_index != NONE && unit_halo2_get(responsible->gunner_index))
		responsible = unit_halo2_get(responsible->gunner_index);
	if ((responsible->object.vitality_flags >> _damage_halo2_body_depleted_bit) & 1)
		return;
	last = responsible->last_enemy_kill_time;
	if (last == NONE || (real)(now - last) * (time ? time->seconds_per_tick : 1.0f / 30.0f) > UNIT_DAMAGE_HALO2_ENEMY_KILL_GAP_SECONDS)
		responsible->recent_enemy_kill_count = 0;
	responsible->recent_enemy_kill_count++;
	responsible->last_enemy_kill_time = now;
}

/* K unit_on_damaged (@retail 0xca0b0), the parts that exist: the attacker
remembered, then a fatal hit's death. (K game_engine_player_take_hit, the
players' damage matrix, comes with the game results) */
void unit_damage_halo2_on_damaged(
	long unit_index,
	struct unit_damage_halo2_report const *report)
{
	real total = report->shield_damage + report->body_damage;

	if (!unit_halo2_get(unit_index))
		return;
	if (report->owner.player_index != NONE || report->owner.object_index != NONE)
	{
		unit_damage_halo2_remember_attacker(unit_index, total, report->damage_category, report->body_depleted,
			report->owner.player_index, report->owner.team, report->owner.object_index, report->damage_kind);
	}
	if (report->body_depleted)
		unit_damage_halo2_on_death(unit_index);
}

/* K unit_on_death (@retail 0xcaa60), the parts that exist: the player lets
go of the unit (kept as its previous unit), the death's time, the controls
cleared, the hands' weapons dropped (offhand first) unless the unit waits
for its drop ticks */
void unit_damage_halo2_on_death(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long player_index;

	if (!unit)
		return;
	player_index = unit->controlling_player;
	if (player_index != NONE && player_halo2_get(player_index))
	{
		struct player_halo2 *player = player_halo2_get(player_index);

		player->previous_unit_index = player->unit_index;
		player_halo2_set_unit(player_index, NONE);
	}
	unit = unit_halo2_get(unit_index);
	unit->death_time = time ? time->game_time : 0;
	unit->state_flags &= ~(1UL << _unit_halo2_controlled_bit);
	unit->input_buttons = 0;
	if (!unit->weapon_drop_ticks)
	{
		unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_offhand);
		unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_primary);
	}
}

#endif
