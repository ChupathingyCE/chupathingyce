/*
OBJECT_VARIANTS_HALO2.H

Halo 2's model variants on objects (kind 2): the variant a new object
takes, the look (permutation) each of its model's regions shows, and the
objects the variant attaches to it (the Warthog's chaingun, the Spectre's
plasma turret).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/objects/object_regions.cpp,
K/src/objects/model_name_lookup.cpp,
K/src/objects/render_model_nodes_and_permutations.cpp,
K/src/objects/object_attachment.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __OBJECT_VARIANTS_HALO2_H
#define __OBJECT_VARIANTS_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- prototypes/OBJECT_VARIANTS_HALO2.C */

/* K model_find_variant (model_name_lookup.cpp @retail 0x16d180): the
model's variant of the name, the first for a name of zero; NONE */
long model_halo2_find_variant(long model_index, long name);
/* K object_set_variant (object_regions.cpp @retail 0xba540): the variant
of the name, or of the definition's default name for zero */
void object_halo2_set_variant(long object_index, long name);
/* K object_choose_permutations (object_regions.cpp @retail 0xba590): each
region's first look, drawn from what the variant offers; the regions in
hidden_region_mask show nothing */
void object_halo2_choose_permutations(long object_index, unsigned long hidden_region_mask);
/* the object's region looks (K object_get_region_arrays @retail 0xba690):
the current permutation of each region, NONE for none; the count */
signed char const *object_halo2_region_permutations(long object_index, long *count);
/* K object_create_variant_objects (object_attachment.cpp @retail 0xbe760):
the variant's children made and attached at their markers */
void object_halo2_create_variant_objects(long object_index);
/* the headless log's variant and variant child lines */
void object_variants_halo2_describe(char const *when, void (*print)(char const *format, ...));

#endif

#endif
