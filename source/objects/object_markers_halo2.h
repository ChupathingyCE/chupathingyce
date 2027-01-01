/*
OBJECT_MARKERS_HALO2.H

Halo 2's object markers (kind 2): a named place on an object's model, in
the world (K object_find_markers). Seats, wheels and hover points are found
this way.

Temporary (labeled): the object's node matrices come with the animations
(S5f). Until they do, a marker is placed by its render model's default pose
(as the renderer draws objects today, render_model_halo2.c) and the
object's world matrix.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/include/rendering/render_model_tag.h
(s_render_model_marker, s_render_model_marker_group, s_render_model_tag_view),
K/src/objects/object_markers.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __OBJECT_MARKERS_HALO2_H
#define __OBJECT_MARKERS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

/* ---------- structures */

/* K s_object_marker, the parts read here */
struct object_marker_halo2
{
	short node_index;
	real_matrix4x3 matrix;           /* in the world */
	real_matrix4x3 node_matrix;      /* relative to its node */
};

/* ---------- prototypes/OBJECT_MARKERS_HALO2.C */

/* K object_find_markers: up to count markers of the name into markers,
the number found. A name the model lacks gives one marker at the first
node (Kirk's fallback), and so does a name of zero */
long object_halo2_find_markers(long object_index, long name, struct object_marker_halo2 *markers, long count);

/* the object's world matrix (K object_compute_world_transform, the
object's own axes: forward, left = up x forward, up) */
void object_halo2_world_matrix(long object_index, real_matrix4x3 *matrix);

#endif

#endif
