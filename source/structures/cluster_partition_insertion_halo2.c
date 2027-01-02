/*
CLUSTER_PARTITION_INSERTION_HALO2.C

Halo 2's links from an object or a light to the clusters it touches
(cluster_partitions_halo2.h), apart from the partitions' lists because it
walks the level's portals (structure_cluster_portals_halo2.c), as Kirk's
files split them.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/objects/cluster_partition_insertion.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "memory/data_halo2.h"
#include "structures/cluster_partition_insertion_halo2.h"
#include "structures/cluster_partitions_halo2.h"
#include "structures/structure_cluster_portals_halo2.h"

#include <string.h>

/* ---------- constants */

enum
{
	/* K k_maximum_clusters_per_item */
	CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS_PER_ITEM = 0x100,
};

/* ---------- public code */

/* K cluster_partition_add (cluster_partition_insertion.cpp @retail
0x1cac60). The mask lookup returns the number written and reports the
total apart; the sphere's flood returns the total, the ones that didn't
fit included. Each direction's link is its own allocation, so one can
succeed without the other; only the cluster's link to the item carries the
payload */
void cluster_partition_halo2_add(
	unsigned long const *cluster_mask,
	struct cluster_partition_halo2 *partition,
	long data_index,
	long *first_cluster_reference,
	real_point3d const *point,
	real radius,
	short location_cluster_index,
	long payload_size,
	void const *payload,
	boolean *overflow)
{
	short clusters[CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS_PER_ITEM];
	short total_clusters;
	short count;
	long i;

	if (cluster_mask)
	{
		count = structure_halo2_clusters_from_bit_vector(cluster_mask, &total_clusters,
			CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS_PER_ITEM, clusters);
	}
	else
	{
		count = 0;
		if (location_cluster_index != NONE)
		{
			if (radius > 0.0f)
			{
				structure_halo2_cluster_marks.current_cluster_stamp++;
				structure_halo2_cluster_marks.is_cluster_walk_active = TRUE;
				count = structure_halo2_flood_from_sphere(location_cluster_index, point, radius,
					CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS_PER_ITEM, clusters);
				structure_halo2_cluster_marks.is_cluster_walk_active = FALSE;
			}
			else
			{
				count = 1;
				clusters[0] = location_cluster_index;
			}
		}
		total_clusters = count;
		if (count > CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS_PER_ITEM)
			count = CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS_PER_ITEM;
	}
	*overflow = total_clusters > count;
	for (i = 0; i < count; i++)
	{
		short cluster = clusters[i];
		long cluster_reference_index = data_halo2_datum_new(partition->cluster_references);
		long *first_data_reference = &partition->cluster_first_data_references[cluster];
		long data_reference_index;

		if (cluster_reference_index != NONE)
		{
			struct cluster_partition_halo2_reference *reference =
				cluster_partition_halo2_datum(partition->cluster_references, cluster_reference_index);

			/* the item's list reads it as the cluster; K stores it as a long */
			reference->data_index = cluster;
			reference->next_reference_index = *first_cluster_reference;
			*first_cluster_reference = cluster_reference_index;
		}
		data_reference_index = data_halo2_datum_new(partition->data_references);
		if (data_reference_index != NONE)
		{
			struct cluster_partition_halo2_reference *reference =
				cluster_partition_halo2_datum(partition->data_references, data_reference_index);

			reference->data_index = data_index;
			reference->next_reference_index = *first_data_reference;
			*first_data_reference = data_reference_index;
			if (payload)
				memcpy(reference + 1, payload, payload_size);
		}
	}
}

#endif
