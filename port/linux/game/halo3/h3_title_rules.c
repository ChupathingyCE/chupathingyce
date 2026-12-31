/*
H3_TITLE_RULES.C

Halo 3's rules for the code the titles share (titles/title_rules.h): what a
Halo 2 file used to ask h3_level_direct_loaded() for and then call Halo 3's
code itself. h3_level.c sets this table while a direct Halo 3 level is
loaded.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"
#include "items/weapons.h"
#include "items/weapon_definitions.h"
#include "units/units.h"
#include "units/unit_definitions.h"
#include "halo2_hooks.h"
#include "game/game.h"
#include "tag_files/tag_groups.h"

#include <stdlib.h>

#include "h3_campaign.h"
#include "h3_damage_response.h"
#include "h3_gameplay.h"
#include "h3_medals.h"
#include "h3_results.h"
#include "h3_spec_melee.h"
#include "h3_title_rules.h"

/* (h2_territories.c) the territory's taker captured it: territories_captures */
static void h3tr_territory_taken(long player_index)
{
	h3_results_add(player_index, _h3_results_territories_captures, 1);
}

/* (h2_burst.c) the heat an overheated weapon loses a tick: its overheated
heat loss a second where it has one (the plasma rifle's 0.35 against its 0.85:
2.6 seconds from overheated to usable where the plain loss made it 1.1), else
the engine's own. Halo 3's weapon_update (tu/objectslibxbox/weapons.cpp,
@0xfe428, the heat part; Aaron Summers' Halo 3 decomp, f0728e3). The made
value is the kit's (h2_weapons.c's table of made weapons) */
static float h3tr_overheated_heat_loss(long weapon_index, float heat_loss)
{
	real h2_weapon_overheated_heat_loss(long definition_index);
	real overheated = h2_weapon_overheated_heat_loss(weapon_get(weapon_index)->definition_index);

	return overheated > 0.0f ? overheated / TICKS_PER_SECOND : heat_loss;
}

/* (items/weapons.c) Halo 3's held heat: weapon_update (weapons.cpp @0xfe428, :791-812) loses no heat and begins no
overheat while the heat is at the overheated threshold, the weapon's reload interrupt mode is 7 and a barrel that heats
is firing - here the updates after its last fire that h3_weapons.c gives the made weapon (the laser's beam). The
weapon's f198 (Aaron's alias "jitter") that also holds it is this engine's overcharged, which weapons.c already asks */
static unsigned char h3tr_heat_held(long weapon_index)
{
	struct weapon_datum *weapon = weapon_get(weapon_index);
	struct weapon_definition *definition = weapon_definition_get(weapon->definition_index);
	real hold = 0.0f;
	short t;

	for (t = 0; t < definition->weapon.triggers.count && t < 2; t++)
		hold = MAX(hold, TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, t, struct weapon_trigger_definition)->port_heat_hold);
	return hold > 0.0f && weapon->weapon.heat >= definition->weapon.heat_overheated_threshold &&
		(real)((long)game_time_get() - weapon->weapon.game_time_last_fired) < hold;
}

/* (h2_burst.c, a shot's projectiles) the one marker a Halo 3 trigger's shot fires from, NONE every one - as
weapon_barrel_create_projectiles (tu/objectslibxbox/weapons.cpp @0x34eba0, :4940-4977; Aaron Summers' Halo 3 decomp at
f0728e3) takes them: a barrel that does not fire from every marker (its flag 3) fires from one, the first; one that
does, and is flagged 12, fires from one a shot in turn - the one its shot count gives, the count of the barrel's shots
with this one (a byte: 0 the first marker of the next 256), so its first shot is the second marker. A barrel's flags
are on its trigger (h3_weapons.c); a vehicle's gun, which may be the stand-in's shared, takes its turn from its
vehicle's unit flag (h2_vehicles.c, from its barrel's flag 12 - each Halo 3 vehicle gun so flagged fires from every
marker). HALO_H3_GUN_MARKERS_OLD=1: a vehicle's flagged gun only, as before */
#define H3TR_SHOT_COUNT_SHIFT 8
#define H3TR_SHOT_COUNT_MASK 0xFFUL

static short h3tr_gun_marker(long weapon_index, short trigger_index, long owner_object_index, short marker_count)
{
	struct weapon_datum *weapon = weapon_get(weapon_index);
	struct weapon_definition *definition = weapon_definition_get(weapon->definition_index);
	struct weapon_trigger_definition const *trigger_definition;
	struct weapon_trigger *trigger;
	struct unit_datum *owner;
	boolean every_marker = TRUE, in_turn = FALSE, old = getenv("HALO_H3_GUN_MARKERS_OLD") && atoi(getenv("HALO_H3_GUN_MARKERS_OLD"));
	unsigned long count;

	if (marker_count < 2 || trigger_index < 0 || trigger_index >= definition->weapon.triggers.count || trigger_index >= 2)
		return NONE;
	{
		char const *off = getenv("HALO_H2_STAGGER_FIRE");

		if (off && !atoi(off))
			return NONE;
	}
	trigger_definition = TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, trigger_index, struct weapon_trigger_definition);
	if ((trigger_definition->port_barrel_flags & PORT_BARREL_FLAGS_MADE) && !old)
	{
		every_marker = TEST_FLAG(trigger_definition->port_barrel_flags, 3);
		in_turn = TEST_FLAG(trigger_definition->port_barrel_flags, 12);
	}
	else if (trigger_index == 0 && owner_object_index != NONE && (owner = unit_try_and_get(owner_object_index)) != NULL)
		in_turn = TEST_FLAG(unit_definition_get(owner->definition_index)->unit.flags, H2_UNIT_GUN_STAGGERED_BIT);
	if (getenv("HALO_H3_GUN_MARKER_LOG") && atoi(getenv("HALO_H3_GUN_MARKER_LOG")))
		platform_log("h3 guns: %s trigger %d at %ld: %d markers, %s", tag_get_name(weapon->definition_index), (int)trigger_index,
			(long)game_time_get(), (int)marker_count, !every_marker ? "the first alone" : !in_turn ? "every one" : "one in turn");
	if (!every_marker)
		return 0;
	if (!in_turn)
		return NONE;
	trigger = &weapon->weapon.triggers[trigger_index];
	count = (((trigger->flags >> H3TR_SHOT_COUNT_SHIFT) & H3TR_SHOT_COUNT_MASK) + 1) & H3TR_SHOT_COUNT_MASK;
	trigger->flags = (trigger->flags & ~(H3TR_SHOT_COUNT_MASK << H3TR_SHOT_COUNT_SHIFT)) | (count << H3TR_SHOT_COUNT_SHIFT);
	return (short)(count % (unsigned long)marker_count);
}

struct title_rules const h3_title_rules =
{
	.name = "halo3",

	/* damage */
	.damage_screen_flash = h3_damage_response_hit,
	.damage_screen_flash_update = h3_damage_response_update,
	.object_cannot_die = h3_campaign_object_pinned,
	.damage_body_damaged = h3_gameplay_body_damaged,

	/* game modes */
	.mode_round_ended = h3_results_round_ended,
	.mode_bomb_planted = h3_medals_bomb_planted,
	.mode_territory_taken = h3tr_territory_taken,

	/* weapons */
	.weapon_overheated_heat_loss = h3tr_overheated_heat_loss,
	.weapon_heat_held = h3tr_heat_held,
	.gun_marker = h3tr_gun_marker,

	/* melee (h3_spec_melee.c) */
	.melee_lunges = h3_spec_melee_lunges,
	.melee_striker_measure = h3_spec_melee_striker_measure,
	.melee_reachable = h3_spec_melee_reachable,
	.melee_target_better = h3_spec_melee_target_better,
	.lunge_turn = h3_spec_melee_lunge_turn,
	.lunge_start = h3_spec_melee_lunge_start,
	.lunge_update = h3_spec_melee_lunge_step,
	.melee_blow_target = h3_spec_melee_blow_target,

	/* the energy sword and the gravity hammer (h3_spec_melee.c) */
	.sword_lunges = TRUE,
	.sword_lunge_range = h3_spec_sword_lunge_range,
	.sword_plain_strike = h3_spec_sword_plain_strike,
	.sword_swing_alone = h3_spec_sword_swing_alone,
	.sword_dash_ticks = h3_spec_sword_dash_ticks,
	.sword_blow_blast = h3_spec_sword_blow_blast,
};
