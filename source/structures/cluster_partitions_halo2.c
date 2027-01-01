/*
CLUSTER_PARTITIONS_HALO2.C

Halo 2's cluster partitions (cluster_partitions_halo2.h). Each function
cites its original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled,
commit 3768648, GPL-3.0-or-later).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/data_halo2.h"
#include "saved games/game_state_halo2.h"
#include "structures/cluster_partitions_halo2.h"

#include <stdio.h>
#include <string.h>

/* ---------- constants */

/* (K's CHECK_SIZE) */
typedef char cluster_partition_halo2_reference_size_check[
	sizeof(struct cluster_partition_halo2_reference) == CLUSTER_PARTITION_HALO2_REFERENCE_SIZE ? 1 : -1];

enum
{
	CLUSTER_PARTITION_HALO2_LABEL_SIZE = 256,
	/* K k_aligned_reference_size, k_reference_alignment_bits: only links
	of 32 bytes are aligned to 32 */
	REFERENCE_LIST_HALO2_ALIGNED_SIZE = 32,
	REFERENCE_LIST_HALO2_ALIGNMENT_BITS = 5,
};

/* ---------- public code */

/* K reference_list_create_pool (@retail 0x296270) */
struct data_halo2_array *reference_list_halo2_new(
	char const *name,
	long payload_size,
	long maximum_count)
{
	char label[CLUSTER_PARTITION_HALO2_LABEL_SIZE];
	long size = payload_size + CLUSTER_PARTITION_HALO2_REFERENCE_SIZE;

	snprintf(label, sizeof(label), "%s reference", name);
	return data_halo2_new(label, maximum_count, size,
		size == REFERENCE_LIST_HALO2_ALIGNED_SIZE ? REFERENCE_LIST_HALO2_ALIGNMENT_BITS : 0);
}

/* K cluster_partition_initialize (@retail 0x1cabc0), its pools named as
K cluster_reference_pool_create names them */
void cluster_partition_halo2_new(
	struct cluster_partition_halo2 *partition,
	char const *name,
	long payload_size)
{
	char label[CLUSTER_PARTITION_HALO2_LABEL_SIZE];

	partition->cluster_first_data_references = game_state_halo2_reserve_block(NULL, NULL,
		CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS * 4);
	snprintf(label, sizeof(label), "cluster %s", name);
	partition->data_references = reference_list_halo2_new(label, payload_size, CLUSTER_PARTITION_HALO2_MAXIMUM_REFERENCES);
	snprintf(label, sizeof(label), "%s cluster", name);
	partition->cluster_references = reference_list_halo2_new(label, 0, CLUSTER_PARTITION_HALO2_MAXIMUM_REFERENCES);
}

#endif
