/*
CLUSTER_PARTITIONS_HALO2.H

Halo 2's cluster partitions: for each cluster of the level the items in it
(objects, lights), and for each item the clusters it touches, as two pools
of links in the game state. Halo 1's (cluster_partitions.c) are the same
lineage with Halo 1's data arrays, and stay as they are.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/objects/cluster_reference_lists.cpp,
K/src/objects/cluster_partition_insertion.cpp,
K/src/base/reference_lists.cpp, K/include/objects/cluster_reference_lists.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __CLUSTER_PARTITIONS_HALO2_H
#define __CLUSTER_PARTITIONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

struct data_halo2_array;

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

/* a link of a pool by its index, as K cluster_partition_datum reads it
(the slot only, no salt test) */
struct cluster_partition_halo2_reference *cluster_partition_halo2_datum(struct data_halo2_array *pool, long reference_index);

/* K reference_list_update_payload (@retail 0x2962e0): payload_size bytes
after the first link with the key */
void reference_list_halo2_update_payload(struct data_halo2_array *pool, long *head, long key, long payload_size, void const *payload);
/* K reference_list_unlink_first_match (@retail 0x296330) */
void reference_list_halo2_unlink_first_match(struct data_halo2_array *pool, long *head, long key);
/* K reference_list_has_key (@retail 0x296370) */
boolean reference_list_halo2_has_key(long const *head, struct data_halo2_array *pool, long key);
/* K reference_list_free (@retail 0x2963b0): every link from index on */
void reference_list_halo2_free(struct data_halo2_array *pool, long index);

/* (cluster_partition_halo2_add: cluster_partition_insertion_halo2.h) */
/* K cluster_partition_remove (cluster_reference_lists.cpp @retail
0x1cae40): the item out of every cluster on its list, both directions */
void cluster_partition_halo2_remove(struct cluster_partition_halo2 *partition, long data_index, long *first_cluster_reference);
/* K cluster_partition_update_payload (@retail 0x1cadf0): the item's
payload in each cluster on its list */
void cluster_partition_halo2_update_payload(struct cluster_partition_halo2 *partition, long reference_index, long data_index,
	long payload_size, void const *payload);

#endif

#endif
