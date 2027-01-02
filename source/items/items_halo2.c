/*
ITEMS_HALO2.C

Halo 2's items (items_halo2.h): an item's creation and the inventory's
part of it, owner, stowing and the hand.

What the Xbox's items do that isn't here yet: motion (a loose item
falling, bouncing and coming to rest: K item_update_motion @retail
0x10b850), spin, detonation countdowns, impulses, the lights and cluster
records of hidden items, and the network entities. A loose item stays
where it was placed.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/weapons/items.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "items/items_halo2.h"
#include "items/weapons_halo2.h"
#include "game/game_engine_halo2.h"
#include "units/units_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_markers_halo2.h"
#include "../../port/common/halo2/definitions/string_ids_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <stddef.h>

/* ---------- constants */

typedef char item_halo2_size_check[sizeof(struct item_halo2) == ITEM_HALO2_SIZE ? 1 : -1];
typedef char item_halo2_support_check[offsetof(struct item_halo2, item.support_object_index) == 0x13C ? 1 : -1];
typedef char item_halo2_unit_check[offsetof(struct item_halo2, item.unit_index) == 0x154 ? 1 : -1];

enum
{
	/* K items.cpp k_object_item_creation_flag */
	ITEM_HALO2_CREATION_OBJECT_FLAG = 0x1000,
};

/* K items.cpp */
#define ITEM_HALO2_MINIMUM_SCALE 0.5f
#define ITEM_HALO2_MAXIMUM_SCALE 3.0f

/* ---------- private code */

/* K item_update_scale (@retail 0x10dad0): a loose item takes its tag's
scale (multiplayer's in a multiplayer game), clamped; a carried one 1.
(K object_change_scale's nodes come with the animations) */
static void item_halo2_update_scale(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct main_halo2_current_game const *game = main_halo2_current_game();
	real scale = 1.0f;

	if (!((item->item.flags >> _item_halo2_carried_bit) & 1))
	{
		struct item_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, item->object.definition_index);
		real tag_scale = definition ? (game && game->options.game_mode == _main_halo2_game_mode_multiplayer ?
			definition->scale_multiplayer : definition->scale) : 0.0f;

		if (tag_scale > 0.0f)
		{
			scale = tag_scale < ITEM_HALO2_MINIMUM_SCALE ? ITEM_HALO2_MINIMUM_SCALE :
				(tag_scale > ITEM_HALO2_MAXIMUM_SCALE ? ITEM_HALO2_MAXIMUM_SCALE : tag_scale);
		}
	}
	item->object.scale = scale;
}

static void item_halo2_set_flag(
	struct item_halo2 *item,
	long bit,
	boolean value)
{
	if (value)
		item->item.flags |= (unsigned short)(1U << bit);
	else
		item->item.flags &= (unsigned short)~(1U << bit);
}

/* ---------- public code */

struct item_halo2 *item_halo2_get(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || !(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_ITEM_MASK))
		return NULL;
	return (struct item_halo2 *)object_halo2_get(object_index);
}

/* K item_create (@retail 0x10b2c0) */
boolean item_halo2_create(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();

	if (!item)
		return FALSE;
	item->object.object_flags |= ITEM_HALO2_CREATION_OBJECT_FLAG;
	item->item.spin_sine = 0.0f;
	item->item.spin_cosine = 1.0f;
	item->item.ignore_object_index = NONE;
	item->item.unit_index = NONE;
	item->item.spin_axis.i = 0.0f;
	item->item.spin_axis.j = 0.0f;
	item->item.spin_axis.k = 1.0f;
	item->item.cleanup_start_time = time ? time->game_time : 0;
	item_halo2_update_scale(item_index);
	return TRUE;
}

/* (ours) the weapon is a multiplayer objective (K s_weapon is_objective) */
static boolean item_halo2_is_objective(
	long item_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(item_index);

	return weapon && ((weapon->status_flags >> _weapon_halo2_objective_bit) & 1);
}

/* K item_update_held_by_player (@retail 0x10ccc0): an objective's holder
too (K game_engine_update_objective_holder) */
void item_halo2_update_held_by_player(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	boolean held = FALSE;

	if (!item)
		return;
	if ((item->item.flags >> _item_halo2_carried_bit) & 1)
	{
		struct unit_halo2 const *unit = unit_halo2_get(item->item.unit_index);

		held = unit && unit->controlling_player != NONE;
	}
	item_halo2_set_flag(item, _item_halo2_held_by_player_bit, held);
	if (item_halo2_is_objective(item_index))
		game_engine_halo2_update_objective_holder(item_index);
}

/* K item_get_position_or_carrier_head (items.cpp @retail 0x10da60): a
loose item's place in the world, or a carried one's carrier's head marker
(K object_find_markers' fallback: the carrier's first node) */
void item_halo2_get_position_or_carrier_head(
	long item_index,
	real_point3d *position)
{
	struct item_halo2 const *item = item_halo2_get(item_index);

	if (item && ((item->item.flags >> _item_halo2_carried_bit) & 1))
	{
		struct object_marker_halo2 marker;

		object_halo2_find_markers(item->item.unit_index, string_id_halo2_resolve(_halo2_marker_head), &marker, 1);
		*position = marker.matrix.position;
	}
	else
		object_halo2_world_position(item_index, position);
}

/* K item_set_owner_unit (@retail 0x10ca80): a new owner carries the item,
shown, out of any rest; a drop starts the loose item's lifetime. (The
node orientations, lights, garbage timers, animations and simulation
entities come with their systems) */
void item_halo2_set_owner_unit(
	long item_index,
	long unit_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();

	if (!item)
		return;
	if (unit_index != NONE)
	{
		item_halo2_set_flag(item, _item_halo2_carried_bit, TRUE);
		item_halo2_set_flag(item, _item_halo2_was_picked_up_bit, TRUE);
		item->item.unit_index = unit_index;
		item->object.object_flags &= ~(1UL << _object_halo2_hidden_bit);
		item_halo2_set_flag(item, _item_halo2_stowed_bit, FALSE);
		item_halo2_set_flag(item, _item_halo2_rests_on_structure_bit, FALSE);
		item_halo2_set_flag(item, _item_halo2_rests_on_object_bit, FALSE);
		item_halo2_set_flag(item, _item_halo2_ignores_impulses_bit, FALSE);
		item->object.leaf_index = NONE;
		item->object.cluster_index = NONE;
		item_halo2_update_scale(item_index);
		/* K: an objective's pickup goes to the game engine */
		if (item_halo2_is_objective(item_index))
			game_engine_halo2_on_objective_picked_up(item_index, unit_index);
	}
	else
	{
		long old_owner = item->item.unit_index;

		item->item.cleanup_start_time = time ? time->game_time : 0;
		/* K k_item_drop_mask: no longer carried or held by a player */
		item->item.flags &= (unsigned short)~((1U << _item_halo2_carried_bit) | (1U << _item_halo2_held_by_player_bit));
		item->item.unit_index = NONE;
		item_halo2_update_scale(item_index);
		/* K: an objective's drop, with a game engine */
		if (item_halo2_is_objective(item_index) && game_engine_halo2_is_active())
			game_engine_halo2_on_objective_dropped(item_index, old_owner);
	}
	item_halo2_update_held_by_player(item_index);
}

/* K item_put_in_inventory (@retail 0x10cd50): detached, stowed, hidden, out
of the world; active again from the header's cluster so a stowed weapon
still gets its updates while awake */
void item_halo2_put_in_inventory(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);

	if (!item)
		return;
	if (item->object.parent_index != NONE)
		object_halo2_detach(item_index);
	item = item_halo2_get(item_index);
	item_halo2_set_flag(item, _item_halo2_stowed_bit, TRUE);
	item->object.object_flags |= 1UL << _object_halo2_hidden_bit;
	object_halo2_make_inactive(item_index);
	if ((item->object.object_flags >> _object_halo2_in_clusters_bit) & 1)
		object_halo2_remove_from_clusters(item_index);
	item->object.object_flags |= 1UL << _object_halo2_removed_from_world_bit;
	object_halo2_make_active(item_index);
}

/* K item_take_out_of_inventory (@retail 0x10cdf0): shown and back in the
world. (The preloads and lights come with them) */
void item_halo2_take_out_of_inventory(
	long item_index)
{
	struct item_halo2 *item = item_halo2_get(item_index);

	if (!item)
		return;
	item_halo2_set_flag(item, _item_halo2_stowed_bit, FALSE);
	item->object.object_flags &= ~(1UL << _object_halo2_removed_from_world_bit);
	item->object.object_flags &= ~(1UL << _object_halo2_hidden_bit);
}

/* K item_attach_to_unit_marker (items.cpp @retail 0x10cec0): out of the
inventory and attached with its marker (its origin for none) on the unit's
(K object_attach_by_markers); hidden if the unit's tag hides attached
items. (The lights' relink and the cluster record come with them) */
void item_halo2_attach_to_unit_marker(
	long item_index,
	long unit_index,
	long parent_marker_name,
	long marker_name)
{
	struct object_halo2 const *unit = object_halo2_get(unit_index);
	struct unit_definition_halo2 const *definition = unit ? tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, unit->definition_index) : NULL;

	item_halo2_take_out_of_inventory(item_index);
	object_halo2_attach_by_markers(unit_index, parent_marker_name, item_index, marker_name);
	if (definition && ((definition->unit.flags >> _unit_definition_halo2_hides_attached_items_bit) & 1))
		object_halo2_get(item_index)->object_flags |= 1UL << _object_halo2_hidden_bit;
}

#endif
