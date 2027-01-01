/*
HALO2_MCC_LAYOUTS.C

The groups MCC lays out differently from the Xbox, read field by field into
Xbox-shaped copies (halo2_mcc.h, README.md). Halo 2's game code reads the
Xbox's structs (Kirk's decomp); MCC's files keep the Xbox's 32-bit layout
for every group but these, whose structs grew (a 64-bit havok header where
the Xbox's is 16 bytes, a tag reference added in front, fields on the end).

The tables are our native tag core's (port/linux/game/halo2/
h2_xbox_tags.inc: phmo, lsnd, char), read the other way: each span is
{ MCC offset, Xbox offset, bytes }, each block { MCC offset, Xbox offset,
its elements' table }. A copy is the Xbox's struct, zero where MCC has no
field for it; its spans copied from MCC's struct; each block a table names
made again in the Xbox's layout after the root, its pointer the copy's. A
block no table names has elements laid out alike, so its count and pointer
are copied with the span that holds them and it is read in MCC's own data
in the window, as it is.

The tables were found by comparing the same tags of the Xbox's and MCC's
maps (h2_xbox_tags.c says how); nothing of either program is in them.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "halo2_mcc.h"

#include <string.h>

/* ---------- the tables (h2_xbox_tags.inc's shapes) */

struct h2x_span
{
	unsigned short mcc, xb, bytes;
};

struct h2x_struct;

struct h2x_block
{
	unsigned short mcc, xb;
	struct h2x_struct const *element;
};

struct h2x_struct
{
	unsigned short mcc_size, xb_size;
	struct h2x_span const *spans;
	short span_count;
	struct h2x_block const *blocks;
	short block_count;
};

struct h2x_group
{
	unsigned long group_tag;
	struct h2x_struct const *root;
};

#define H2X_COUNT(a) ((short)(sizeof(a) / sizeof((a)[0])))
#define H2X_STRUCT(mcc_size, xb_size, spans, blocks) { mcc_size, xb_size, spans, H2X_COUNT(spans), blocks, H2X_COUNT(blocks) }
#define H2X_STRUCT_SPANS(mcc_size, xb_size, spans) { mcc_size, xb_size, spans, H2X_COUNT(spans), NULL, 0 }

#include "../../../linux/game/halo2/h2_xbox_tags.inc"
#include "halo2_mcc_layouts.inc"

/* ---------- constants */

enum
{
	HALO2_MCC_LAYOUT_MAXIMUM_ELEMENTS = 0x10000,
	HALO2_MCC_LAYOUT_MAXIMUM_DEPTH = 8,
	HALO2_MCC_LAYOUT_ALIGNMENT = 4,
};

/* ---------- private code */

static unsigned long le32(
	void const *p)
{
	unsigned char const *b = (unsigned char const *)p;

	return (unsigned long)b[0] | ((unsigned long)b[1] << 8) | ((unsigned long)b[2] << 16) | ((unsigned long)b[3] << 24);
}

static void le32_set(
	void *p,
	unsigned long value)
{
	unsigned char *b = (unsigned char *)p;

	b[0] = (unsigned char)value;
	b[1] = (unsigned char)(value >> 8);
	b[2] = (unsigned char)(value >> 16);
	b[3] = (unsigned char)(value >> 24);
}

static struct h2x_struct const *layout_root(
	unsigned long group_tag)
{
	short g;

	for (g = 0; g < H2X_COUNT(h2x_groups); g++)
	{
		if (h2x_groups[g].group_tag == group_tag)
			return h2x_groups[g].root;
	}
	for (g = 0; g < H2X_COUNT(halo2_mcc_groups); g++)
	{
		if (halo2_mcc_groups[g].group_tag == group_tag)
			return halo2_mcc_groups[g].root;
	}
	return NULL;
}

static unsigned long layout_align(
	unsigned long bytes)
{
	return (bytes + HALO2_MCC_LAYOUT_ALIGNMENT - 1) & ~(unsigned long)(HALO2_MCC_LAYOUT_ALIGNMENT - 1);
}

/* a named block's elements in MCC's data (NULL: none, or not all in the
window's tags) and their count */
static unsigned char const *layout_block_elements(
	struct h2x_block const *block,
	unsigned char const *mcc,
	long *count)
{
	long n = (long)(int)le32(mcc + block->mcc);
	unsigned long pointer = le32(mcc + block->mcc + 4);

	*count = 0;
	if (n <= 0 || n > HALO2_MCC_LAYOUT_MAXIMUM_ELEMENTS || !pointer ||
		!halo2_mcc_contains(pointer, (unsigned long long)n * block->element->mcc_size))
	{
		return NULL;
	}
	*count = n;
	return xbox_pointer(pointer);
}

/* the bytes a struct's copy takes with its named blocks' (0: can't) */
static unsigned long layout_size(
	struct h2x_struct const *table,
	unsigned char const *mcc,
	long depth)
{
	unsigned long total = layout_align(table->xb_size);
	short k;

	if (depth > HALO2_MCC_LAYOUT_MAXIMUM_DEPTH)
		return 0;
	for (k = 0; k < table->block_count; k++)
	{
		struct h2x_block const *block = &table->blocks[k];
		long count, e;
		unsigned char const *elements;

		if ((unsigned long)block->mcc + 8 > table->mcc_size || (unsigned long)block->xb + 8 > table->xb_size)
			return 0;
		elements = layout_block_elements(block, mcc, &count);
		for (e = 0; elements && e < count; e++)
		{
			unsigned long bytes = layout_size(block->element, elements + (unsigned long)e * block->element->mcc_size, depth + 1);

			if (!bytes)
				return 0;
			/* (an element's own blocks after all the elements: sized here,
			placed by layout_copy in the same order) */
			total += bytes;
		}
	}
	return total;
}

/* a struct's copy at xbox (zeroed), its named blocks' elements from *next
on; the bytes used after it in *next */
static boolean layout_copy(
	struct h2x_struct const *table,
	unsigned char const *mcc,
	unsigned char *xbox_bytes,
	unsigned char **next,
	long depth)
{
	short k;

	if (depth > HALO2_MCC_LAYOUT_MAXIMUM_DEPTH)
		return FALSE;
	for (k = 0; k < table->span_count; k++)
	{
		struct h2x_span const *span = &table->spans[k];

		if ((unsigned long)span->mcc + span->bytes > table->mcc_size || (unsigned long)span->xb + span->bytes > table->xb_size)
			return FALSE;
		memcpy(xbox_bytes + span->xb, mcc + span->mcc, span->bytes);
	}
	for (k = 0; k < table->block_count; k++)
	{
		struct h2x_block const *block = &table->blocks[k];
		unsigned long element_size = layout_align(block->element->xb_size);
		long count, e;
		unsigned char const *elements = layout_block_elements(block, mcc, &count);
		unsigned char *copies = *next;

		le32_set(xbox_bytes + block->xb, (unsigned long)count);
		le32_set(xbox_bytes + block->xb + 4, count ? xbox_address(copies) : 0);
		if (!count)
			continue;
		/* (the elements side by side, the Xbox's size apart; then each one's
		own blocks) */
		*next += (unsigned long)count * element_size;
		for (e = 0; e < count; e++)
		{
			if (!layout_copy(block->element, elements + (unsigned long)e * block->element->mcc_size,
				copies + (unsigned long)e * element_size, next, depth + 1))
			{
				return FALSE;
			}
		}
	}
	return TRUE;
}

/* ---------- public code */

boolean halo2_mcc_layout_differs(
	unsigned long group_tag)
{
	return layout_root(group_tag) != NULL;
}

char const *halo2_mcc_layout_pending(
	unsigned long group_tag,
	char const **slice)
{
	short g;

	for (g = 0; g < H2X_COUNT(halo2_mcc_pending_groups); g++)
	{
		if (halo2_mcc_pending_groups[g].group_tag == group_tag)
		{
			if (slice)
				*slice = halo2_mcc_pending_groups[g].slice;
			return halo2_mcc_pending_groups[g].what;
		}
	}
	return NULL;
}

unsigned long halo2_mcc_layout_size(
	unsigned long group_tag,
	unsigned long mcc_address)
{
	struct h2x_struct const *table = layout_root(group_tag);

	if (!table || !halo2_mcc_contains(mcc_address, table->mcc_size))
		return 0;
	return layout_size(table, xbox_pointer(mcc_address), 0);
}

boolean halo2_mcc_layout_copy(
	unsigned long group_tag,
	unsigned long mcc_address,
	unsigned long xbox_address)
{
	struct h2x_struct const *table = layout_root(group_tag);
	unsigned char *xbox_bytes = xbox_pointer(xbox_address);
	unsigned char *next;
	unsigned long size = halo2_mcc_layout_size(group_tag, mcc_address);

	if (!table || !size || !xbox_bytes)
		return FALSE;
	memset(xbox_bytes, 0, size);
	next = xbox_bytes + layout_align(table->xb_size);
	return layout_copy(table, xbox_pointer(mcc_address), xbox_bytes, &next, 0) && next <= xbox_bytes + size;
}

#endif
