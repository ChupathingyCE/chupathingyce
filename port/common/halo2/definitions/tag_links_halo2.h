/*
TAG_LINKS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the two
links a Halo 2 tag holds, and the layout checks every record here makes.

Kirk's notice (K/include/maps/tag_links.h):
	The two links that a tag, a named block of game data stored in the map,
	can hold. s_tag_reference refers to another tag. s_tag_array leads to a
	variable number of elements. Both links take eight bytes.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/include/maps/tag_links.h
(s_tag_reference, s_tag_array), K/include/base/layout_checks.h and
K/include/base/math/real_math_types.h (real_bounds). Halo 2's links are
eight bytes: no name pointer in a reference and no definition pointer in a
block, unlike Halo 1's (tag_files/tag_groups.h). A block's address is an
XPTR (a 32-bit Xbox address, cseries/xbox_address.h), read with
tag_block_halo2_element (definitions_halo2.h).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __TAG_LINKS_HALO2_H
#define __TAG_LINKS_HALO2_H
#pragma once

#include <stddef.h>

/* ---------- layout checks */

/* Map files and game code rely on the Xbox's record sizes and field offsets:
a failed check stops compilation at the record (K/include/base/layout_checks.h).
Each check declares its own array type, so checks in several headers never
clash */
#define HALO2_CHECK_JOIN2(a, b) a##b
#define HALO2_CHECK_JOIN(a, b) HALO2_CHECK_JOIN2(a, b)
#define HALO2_CHECK_LAYOUT(condition) \
	typedef char HALO2_CHECK_JOIN(halo2_layout_check_, __COUNTER__)[(condition) ? 1 : -1]
#define HALO2_CHECK_SIZE(type, size) HALO2_CHECK_LAYOUT(sizeof(type) == (size))
#define HALO2_CHECK_OFFSET(type, field, offset) HALO2_CHECK_LAYOUT(offsetof(type, field) == (offset))

/* ---------- constants */

/* the low word of a tag index selects its slot in the map */
#define HALO2_TAG_INDEX_MASK 0xFFFF

/* ---------- structures */

/* a reference names a tag by group and index (K s_tag_reference) */
struct tag_reference_halo2
{
	unsigned long group_tag; /* its four-character code */
	long index; /* NONE for an empty reference */
};
HALO2_CHECK_SIZE(struct tag_reference_halo2, 0x8);
HALO2_CHECK_OFFSET(struct tag_reference_halo2, index, 0x4);

/* In a loaded map the block points to its first element. The enclosing tag
determines the element type (K s_tag_array) */
struct tag_block_halo2
{
	long count;
	XPTR(void) address;
};
HALO2_CHECK_SIZE(struct tag_block_halo2, 0x8);

/* the lower and upper ends of a range (K real_bounds) */
struct real_bounds_halo2
{
	real lower;
	real upper;
};
HALO2_CHECK_SIZE(struct real_bounds_halo2, 0x8);

#endif
