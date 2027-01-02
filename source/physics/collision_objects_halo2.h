/*
COLLISION_OBJECTS_HALO2.H

Halo 2's collision against objects (kind 1, beside Halo 1's collisions.c):
the bits an object's cluster record keeps for the filters, the filters
themselves, and a line traced through an object's collision model and its
children.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/physics/collision_queries.cpp, collision_model_segment_trace.cpp,
physlib_bsp_surface_keys.cpp (the collision model walk),
collision_object_containment.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __COLLISION_OBJECTS_HALO2_H
#define __COLLISION_OBJECTS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

struct collision_halo2_result;

/* ---------- prototypes/COLLISION_OBJECTS_HALO2.C */

/* K collision_object_flags (@retail 0x16b430): the exclusion bits a
cluster's record keeps for an object, so a query can turn it away before
its bounds */
unsigned short collision_halo2_object_flags(long object_index);
/* K collision_flags_to_object_flags (@retail 0x16b500): the record bits
that turn an entry away from this query */
unsigned short collision_halo2_flags_to_object_flags(unsigned long flags);
/* K collision_object_test (@retail 0x168a10): the object passes the
query's filters (not ignored, not hidden or going, its type asked for,
the skip and require flags) */
boolean collision_halo2_object_test(long object_index, unsigned long flags, long ignore_object_index,
	long other_ignored_object_index);
/* K collision_trace_object_chain (@retail 0x169510): a nearer hit in the
object, its following siblings or their children replaces the result's.
skip_object_filters_and_bounds skips the filters and the sphere test at
this level only */
boolean collision_halo2_trace_object_chain(long object_index, boolean skip_object_filters_and_bounds,
	unsigned long flags, unsigned long test_flags, real_point3d const *point, real_vector3d const *vector,
	long ignore_object_index, long other_ignored_object_index, struct collision_halo2_result *result);
/* K collision_point_inside_objects (@retail 0x168e20): the point is in the
collision model of the object, a following sibling or a child */
boolean collision_halo2_point_inside_objects(long object_index, boolean skip_object_filters_and_bounds,
	unsigned long flags, real_point3d const *point, long ignore_object_index, long other_ignored_object_index);

/* K collision_reference_get_data's object case (collision_queries.cpp
@retail 0x168ce0) over K collision_model_object_resolve_bsp_key
(physlib_bsp_surface_keys.cpp @retail 0x1efd80): the model BSP a hit's key
names, NULL without the models */
struct collision_bsp_halo2;
struct collision_bsp_halo2 const *collision_halo2_object_hit_bsp(long object_index, unsigned long bsp_key);

#endif

#endif
