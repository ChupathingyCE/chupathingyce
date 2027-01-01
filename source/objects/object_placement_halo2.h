/*
OBJECT_PLACEMENT_HALO2.H

Halo 2's scenario object placement (row 57): the map's objects placed
when it starts and when each section of the level loads. From Kirk's
Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/maps/scenario_object_placement.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __OBJECT_PLACEMENT_HALO2_H
#define __OBJECT_PLACEMENT_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "objects/objects_halo2.h"

struct scenario_object_placement_halo2;

/* ---------- prototypes/OBJECT_PLACEMENT_HALO2.C */

/* K object_placement_allocate_globals (@retail 0xd4de0) */
void object_placement_halo2_allocate_globals(void);
/* K object_placement_on_map_load (@retail 0xd4e20) */
void object_placement_halo2_map_begin(void);
/* K object_placement_on_bsp_change (@retail 0xd4e60) */
void object_placement_halo2_before_bsp_change(short structure_index);
/* K object_placement_on_bsp_load (@retail 0xd4e30) */
void object_placement_halo2_bsp_begin(void);
/* K object_placement_spawn_map_objects (@retail 0xd5560): the named,
persistent and unrestricted placements, when the map starts */
void object_placement_halo2_spawn_map_objects(boolean skip_existing);
/* K object_placement_spawn_missing_bsp_objects (@retail 0xd5640) */
void object_placement_halo2_spawn_missing_bsp_objects(void);
/* the live object made from the placement, or NONE */
long object_placement_halo2_find(struct scenario_object_placement_halo2 const *record);
/* placements whose object creation failed since the map began */
/* K angles_get_forward_and_up (@retail 0x11df60): a placement's yaw,
pitch and roll as forward and up */
void object_placement_halo2_forward_and_up(real_vector3d const *rotation, real_vector3d *forward, real_vector3d *up);
long object_placement_halo2_failure_count(void);
/* each type's placement count in the scenario */
void object_placement_halo2_counts(long counts[OBJECT_HALO2_TYPE_COUNT]);

#endif

#endif
