/*
STRUCTURE_CLUSTER_PORTALS_HALO2.H

Halo 2's cluster walks over the loaded level section: the clusters a
sphere reaches through the portals from a starting one, the clusters named
in a bit vector, and the marks that keep a walk from visiting a cluster or
an instance twice.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/maps/structure_cluster_portals.cpp,
K/include/maps/cluster_marks_storage.h,
K/src/base/math/polygon2d_geometry.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __STRUCTURE_CLUSTER_PORTALS_HALO2_H
#define __STRUCTURE_CLUSTER_PORTALS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

/* ---------- constants */

enum
{
	/* K k_maximum_clusters */
	STRUCTURE_HALO2_MAXIMUM_CLUSTERS = 512,
	/* K k_structure_instance_limit */
	STRUCTURE_HALO2_INSTANCE_LIMIT = 1024,
};

/* ---------- structures */

/* K s_cluster_marks_storage (0x1810 bytes; host memory in K too) */
struct structure_halo2_cluster_marks
{
	unsigned char unknown_0;
	boolean is_cluster_walk_active;
	unsigned char unknown_2[2];
	long current_cluster_stamp;
	long cluster_visit_stamps[STRUCTURE_HALO2_MAXIMUM_CLUSTERS];
	boolean is_instance_walk_active;
	unsigned char unknown_809[3];
	long current_instance_stamp;
	long instance_visit_stamps[STRUCTURE_HALO2_INSTANCE_LIMIT];
};

/* ---------- globals */

/* K g_cluster_marks_storage */
extern struct structure_halo2_cluster_marks structure_halo2_cluster_marks;

/* ---------- prototypes/STRUCTURE_CLUSTER_PORTALS_HALO2.C */

/* K structure_clusters_from_bit_vector (@retail 0x14a550): the marked
clusters, up to maximum_count written; count gets them all */
short structure_halo2_clusters_from_bit_vector(unsigned long const *bits, short *count, short maximum_count, short *clusters);
/* K structure_flood_from_sphere (@retail 0x14a5b0): the clusters the
sphere reaches from cluster_index through the portals, that one included;
returns all it reached (more than maximum_count can be). The caller raises
current_cluster_stamp and sets is_cluster_walk_active around it */
short structure_halo2_flood_from_sphere(short cluster_index, real_point3d const *point, real radius, short maximum_count,
	short *clusters);
/* the loaded section's cluster count (K g_loaded_level_section->cluster_count), 0 without one */
long structure_halo2_cluster_count(void);

#endif

#endif
