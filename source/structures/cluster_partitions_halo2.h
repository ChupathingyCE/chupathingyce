/*
CLUSTER_PARTITIONS_HALO2.H

Halo 2's cluster partitions: for each cluster of the level the items in it
(objects, lights), and for each item the clusters it touches, as two pools
of links in the game state. Halo 1's (cluster_partitions.c) are the same
lineage with Halo 1's data arrays, and stay as they are.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/objects/cluster_reference_lists.cpp,
K/src/base/reference_lists.cpp, K/include/objects/cluster_reference_lists.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __CLUSTER_PARTITIONS_HALO2_H
#define __CLUSTER_PARTITIONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	/* K k_maximum_clusters (globals.h) */
	CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS = 512,
	/* K k_cluster_partition_maximum_references */
	CLUSTER_PARTITION_HALO2_MAXIMUM_REFERENCES = 0x800,
	/* K s_data_reference */
	CLUSTER_PARTITION_HALO2_REFERENCE_SIZE = 0xC,
};

/* ---------- structures */

/* K s_data_reference: one link; in a cluster's list the item's index (and
the partition's payload after it), in an item's list the cluster's */
struct cluster_partition_halo2_reference
{
	short identifier;
	unsigned char unknown02[2];
	long data_index;
	long next_reference_index;   /* NONE ends the list */
};

/* K s_cluster_partition: not in the game state (its pieces are) */
struct cluster_partition_halo2
{
	long *cluster_first_data_references;
	struct data_halo2_array *data_references;
	struct data_halo2_array *cluster_references;
};

/* ---------- prototypes/CLUSTER_PARTITIONS_HALO2.C */

/* K reference_list_create_pool (@retail 0x296270): links with size bytes
of payload each */
struct data_halo2_array *reference_list_halo2_new(char const *name, long payload_size, long maximum_count);
/* K cluster_partition_initialize (@retail 0x1cabc0): the heads of the 512
clusters' lists, then each direction's links */
void cluster_partition_halo2_new(struct cluster_partition_halo2 *partition, char const *name, long payload_size);

#endif

#endif
