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
	/* K k_record_pool_index_mask */
	CLUSTER_PARTITION_HALO2_INDEX_MASK = 0xFFFF,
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

/* K cluster_partition_datum */
struct cluster_partition_halo2_reference *cluster_partition_halo2_datum(
	struct data_halo2_array *pool,
	long reference_index)
{
	return (struct cluster_partition_halo2_reference *)((unsigned char *)xbox_pointer(pool->data) +
		(reference_index & CLUSTER_PARTITION_HALO2_INDEX_MASK) * pool->size);
}

/* K reference_list_update_payload (reference_lists.cpp @retail 0x2962e0) */
void reference_list_halo2_update_payload(
	struct data_halo2_array *pool,
	long *head,
	long key,
	long payload_size,
	void const *payload)
{
	long index = *head;

	while (index != NONE)
	{
		struct cluster_partition_halo2_reference *entry = cluster_partition_halo2_datum(pool, index);

		if (entry->data_index == key)
		{
			memcpy(entry + 1, payload, payload_size);
			break;
		}
		index = entry->next_reference_index;
	}
}

/* K reference_list_unlink_first_match (@retail 0x296330) */
void reference_list_halo2_unlink_first_match(
	struct data_halo2_array *pool,
	long *head,
	long key)
{
	while (*head != NONE)
	{
		struct cluster_partition_halo2_reference *entry = cluster_partition_halo2_datum(pool, *head);

		if (entry->data_index == key)
		{
			long next = entry->next_reference_index;

			data_halo2_datum_delete(pool, *head);
			*head = next;
			break;
		}
		head = &entry->next_reference_index;
	}
}

/* K reference_list_has_key (@retail 0x296370) */
boolean reference_list_halo2_has_key(
	long const *head,
	struct data_halo2_array *pool,
	long key)
{
	long index = *head;

	while (index != NONE)
	{
		struct cluster_partition_halo2_reference *entry = cluster_partition_halo2_datum(pool, index);

		if (entry->data_index == key)
			return TRUE;
		index = entry->next_reference_index;
	}
	return FALSE;
}

/* K reference_list_free (@retail 0x2963b0) */
void reference_list_halo2_free(
	struct data_halo2_array *pool,
	long index)
{
	while (index != NONE)
	{
		struct cluster_partition_halo2_reference *entry = cluster_partition_halo2_datum(pool, index);
		long next = entry->next_reference_index;

		data_halo2_datum_delete(pool, index);
		index = next;
	}
}

/* K cluster_partition_remove (cluster_reference_lists.cpp @retail
0x1cae40). A cluster that lists the item when the item doesn't list the
cluster keeps its link, as in K */
void cluster_partition_halo2_remove(
	struct cluster_partition_halo2 *partition,
	long data_index,
	long *first_cluster_reference)
{
	long reference_index = *first_cluster_reference;

	while (reference_index != NONE)
	{
		struct cluster_partition_halo2_reference *reference =
			cluster_partition_halo2_datum(partition->cluster_references, reference_index);
		short cluster_index = (short)reference->data_index;
		long next_reference_index = reference->next_reference_index;
		long *link;

		data_halo2_datum_delete(partition->cluster_references, reference_index);
		link = &partition->cluster_first_data_references[cluster_index];
		while (*link != NONE)
		{
			struct cluster_partition_halo2_reference *data_reference =
				cluster_partition_halo2_datum(partition->data_references, *link);

			if (data_reference->data_index == data_index)
			{
				long next_data_reference_index = data_reference->next_reference_index;

				data_halo2_datum_delete(partition->data_references, *link);
				*link = next_data_reference_index;
				break;
			}
			link = &data_reference->next_reference_index;
		}
		reference_index = next_reference_index;
	}
	*first_cluster_reference = NONE;
}

/* K cluster_partition_update_payload (@retail 0x1cadf0) */
void cluster_partition_halo2_update_payload(
	struct cluster_partition_halo2 *partition,
	long reference_index,
	long data_index,
	long payload_size,
	void const *payload)
{
	while (reference_index != NONE)
	{
		struct cluster_partition_halo2_reference *reference =
			cluster_partition_halo2_datum(partition->cluster_references, reference_index);

		reference_list_halo2_update_payload(partition->data_references,
			&partition->cluster_first_data_references[(short)reference->data_index], data_index, payload_size, payload);
		reference_index = reference->next_reference_index;
	}
}

#endif
