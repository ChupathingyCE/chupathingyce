/*
OBJECT_TYPES_HALO2.H

Halo 2's object types' callbacks and their dispatch (object_types_halo2.c).
From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/objects/object_dispatch.cpp and each type's file.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __OBJECT_TYPES_HALO2_H
#define __OBJECT_TYPES_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "objects/objects_halo2.h"

/* ---------- prototypes/OBJECT_TYPES_HALO2.C */

/* K object_dispatch_create: FALSE when the type refuses the object */
boolean object_halo2_dispatch_create(long object_index, struct object_halo2_placement const *placement);
/* K object_dispatch_place: the type reads its scenario placement */
void object_halo2_dispatch_place(long object_index, void const *placement_record);
/* K object_dispatch_update: TRUE to stay awake */
boolean object_halo2_dispatch_update(long object_index);
/* K object_dispatch_finish_creation (@retail 0x108b80): after the object
joined the world (the variant's children) */
void object_halo2_dispatch_finish_creation(long object_index);
struct animation_orientation_halo2;
/* K object_dispatch_adjust_node_matrices (object_dispatch.cpp @retail 0x109140) */
void object_halo2_dispatch_adjust_node_matrices(long object_index, long node_count, real_matrix4x3 *nodes);
/* K object_dispatch_adjust_node_orientations (object_dispatch.cpp @retail
0x109050): each type of the object's hierarchy, base first, adjusts the
sampled pose of the nodes the mask selects (NULL all) */
/* K object_dispatch_remove_object, before the object is freed */
void object_halo2_dispatch_remove(long object_index);
void object_halo2_dispatch_adjust_node_orientations(long object_index, unsigned long const *node_mask, long node_count,
	struct animation_orientation_halo2 *orientations);
/* what the types set, for the headless log */
void object_types_halo2_statistics(long *scenery_mapped, long *scenery_skipping_obstacle,
	long *sound_scenery_shadowless, long *crates_skipping_damage);
/* K physlib_scenery_map_clear (row 59's map begin) */
void physlib_halo2_scenery_map_clear(void);
/* the scenery's owner of sectors in a BSP as it starts (K
path_bind_objects_to_bsp, pathfinding_object_owners.cpp @retail 0x295e60) */
void scenery_halo2_bind_to_bsp(long object_index, short bsp_index);

#endif

#endif
