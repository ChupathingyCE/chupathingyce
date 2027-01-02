/*
ITEMS_HALO2.H

Halo 2's items (kind 1, beside items.c): the part weapons, equipment and
garbage share after the common object, and what a unit's inventory does
with one (its owner, stowed or in a hand). Halo 1's items.c is untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/weapons/items.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __ITEMS_HALO2_H
#define __ITEMS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "objects/objects_halo2.h"

/* ---------- constants */

enum
{
	ITEM_HALO2_SIZE = 0x16C,

	/* K s_item_data's flags */
	_item_halo2_carried_bit = 0,
	_item_halo2_stowed_bit = 1,
	_item_halo2_was_picked_up_bit = 2,
	_item_halo2_held_by_player_bit = 3,
	_item_halo2_spinning_bit = 4,
	_item_halo2_rests_on_structure_bit = 5,
	_item_halo2_rests_on_object_bit = 6,
	_item_halo2_ignores_impulses_bit = 7,
};

/* ---------- structures */

/* K s_item_data (items.cpp): what every item keeps after the common
object. A stowed item still belongs to its carrier */
struct item_halo2_data
{
	unsigned short flags;            /* _item_halo2_*_bit */
	short detonation_ticks;
	/* K s_item_surface: what a resting item lies on in the level (the
	instance NONE for the structure itself) */
	short rest_bsp_index;
	short rest_instance_index;
	short rest_surface_index;
	unsigned char rest_surface_flags;
	unsigned char rest_breakable_index;
	unsigned char unknown138[2];
	unsigned char slow_impact_count;
	unsigned char support_node_index;
	long support_object_index;
	real_point3d support_point;
	long ignore_object_index;        /* the unit a dropped item passes through */
	long cleanup_start_time;
	long unit_index;                 /* the carrier, or NONE */
	real_vector3d spin_axis;
	real spin_sine;
	real spin_cosine;
};

/* K s_item */
struct item_halo2
{
	struct object_halo2 object;
	struct item_halo2_data item;
};

/* ---------- prototypes/ITEMS_HALO2.C */

/* the item of an object of an item type, or NULL */
struct item_halo2 *item_halo2_get(long object_index);

/* K item_create (@retail 0x10b2c0), the item's part of an item type's
creation */
boolean item_halo2_create(long item_index);
/* K item_set_owner_unit (@retail 0x10ca80): carried by the unit, or
dropped (NONE) */
void item_halo2_set_owner_unit(long item_index, long unit_index);
/* K item_get_position_or_carrier_head (items.cpp @retail 0x10da60): a
loose item's place, or its carrier's head */
void item_halo2_get_position_or_carrier_head(long item_index, real_point3d *position);
/* K item_put_in_inventory (@retail 0x10cd50) and item_take_out_of_inventory
(@retail 0x10cdf0) */
void item_halo2_put_in_inventory(long item_index);
void item_halo2_take_out_of_inventory(long item_index);
/* K item_attach_to_unit_marker (@retail 0x10cec0): out of the inventory and
attached with its marker on the unit's */
void item_halo2_attach_to_unit_marker(long item_index, long unit_index, long parent_marker_name, long marker_name);
/* K item_update_held_by_player (@retail 0x10ccc0) */
void item_halo2_update_held_by_player(long item_index);
/* K item_stand_upright (@retail 0x10b360): a loose item whose tag says
upright stood up */
void item_halo2_stand_upright(long item_index);
/* K item_wake_from_rest (@retail 0x10c850) */
void item_halo2_wake_from_rest(long item_index);
/* K item_apply_impulse (@retail 0x10cf80): velocity and a random spin
added to a loose item; can_start_countdown lets an item that detonates on
impulse start its countdown outside multiplayer */
void item_halo2_apply_impulse(real_vector3d const *impulse, long item_index, boolean can_start_countdown);
/* K item_start_detonation (@retail 0x10d4e0) */
void item_halo2_start_detonation(long item_index);
/* K item_advance_tick (@retail 0x10b4d0), the item type's update: TRUE to
stay awake */
boolean item_halo2_advance_tick(long item_index);

#endif

#endif
