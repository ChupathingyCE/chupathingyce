/*
CLUSTER_PARTITION_INSERTION_HALO2.H

Halo 2's links from an object or a light to the clusters it touches
(cluster_partition_insertion_halo2.c).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/objects/cluster_partition_insertion.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __CLUSTER_PARTITION_INSERTION_HALO2_H
#define __CLUSTER_PARTITION_INSERTION_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "structures/cluster_partitions_halo2.h"

/* K cluster_partition_add (cluster_partition_insertion.cpp @retail
0x1cac60): the item linked to its clusters both ways, up to 256. A mask
names the clusters; without one the sphere floods from the location's
cluster through the portals (a radius of 0 or less: that cluster only; no
cluster: no links). overflow says some didn't fit */
void cluster_partition_halo2_add(unsigned long const *cluster_mask, struct cluster_partition_halo2 *partition,
	long data_index, long *first_cluster_reference, real_point3d const *point, real radius, short location_cluster_index,
	long payload_size, void const *payload, boolean *overflow);
#endif

#endif
