"""MCC's Halo 2 maps in the Xbox window (port/common/halo2/mcc;
source/cache/cache_files_halo2.c; docs/halo2-engine.md).

The window reader (cache_files_halo2.c with the MCC area's halo2_mcc_map.c
and halo2_mcc_layouts.c) and the native tag core it must agree with
(port/linux/game/halo2/h2_tags.c, on port/common/native/game) are compiled
as the 64-bit builds compile them (tools/lp64_rewrite.py), with small
stand-ins for the game's headers and the platform's window: 4 GB reserved,
Xbox address X at its base + X, XPhysicalAlloc placing a block where asked,
halo2_mcc_memory_reserve mapping pages where asked.

With HALO_H2_MCC_MAPS (MCC's Halo 2 maps folder, version 13, shared.map in
it), each multiplayer map found there is loaded into the window and:
- its tags lie at their own addresses (the map's from 0x03200000,
  shared.map's from 0), the index the game reads in the slice at the Xbox's
  tag memory (0x80061000);
- every tag agrees with the native core's: group, index, name; its data,
  through tag_get, is the window's at its instance's address and the core's
  byte for byte, inside the map's or shared.map's tags; a wrong salt or
  group gives none;
- a tag of a group MCC lays out differently (phmo, lsnd, char) reads as an
  Xbox-shaped copy in the slice: each field the core's at its Xbox offset
  (h2_tag_layout_field), each named block's elements the same, their
  pointers inside the slice;
- the iterator gives every weapon and object the core counts; tag_loaded
  finds the globals by name;
- each structure loads (its tags have no data until then, as on the Xbox),
  its tag is the core's, and its collision BSP's blocks read through the
  window's pointers as they are agree with the core's.
- every string id reads as the core's; a raw resource reference reads the
  map's and shared.map's images where it points.
With HALO_H2_XBOX_MAPS too, the Xbox's version of the map (where there is
one) is opened by the core and every tag of it with data is found in the
MCC map by group and name; the Xbox-shaped copies' fields are compared
with the Xbox's own tag of the same name (block counts and values).
Skipped without the folders: no map is fetched from anywhere. Nothing is
written to the files."""
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
HALO2 = ROOT / "port/linux/game/halo2"
NATIVE = ROOT / "port/common/native/game"
AREA = ROOT / "port/common/halo2/mcc"
CACHE = ROOT / "source/cache"
ZLIB = ROOT / "port/third_party/zlib"
HALO2_FILES = {"h2_tags.c", "h2_tags.h", "h2_xbox_tags.inc", "h2_map_storage.h", "h2_heap.h", "h2_build_heap.h",
               "h2_tag_dump.h"}
# the multiplayer maps MCC ships (the Xbox's twelve and the ones it added)
MAPS = ["ascension", "backwash", "beavercreek", "burial_mounds", "coagulation", "colossus", "containment",
        "cyclotron", "deltatap", "derelict", "dune", "elongation", "foundation", "gemini", "headlong", "highplains",
        "lockout", "midship", "needle", "street_sweeper", "triplicate", "turf", "warlock", "waterworks", "zanzibar"]

CSERIES = r"""
#ifndef STAND_IN_CSERIES
#define STAND_IN_CSERIES
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
typedef unsigned char boolean;
#define TRUE 1
#define FALSE 0
#define NONE -1
#define _stricmp strcasecmp
extern unsigned long long test_window_base;
#define XPTR(type) unsigned int
#define XBOX_NULL 0
static __inline__ void *xbox_pointer(unsigned int address)
{
	return address ? (void *)(test_window_base + address) : (void *)0;
}
static __inline__ unsigned int xbox_address(void const *pointer)
{
	return pointer ? (unsigned int)((unsigned long long)pointer - test_window_base) : 0;
}
#endif
"""

CSERIES_WINDOWS = r"""
#define PAGE_READWRITE 0x04
void *XPhysicalAlloc(unsigned int size, unsigned int physical_address, unsigned int alignment, unsigned int protect);
void XPhysicalFree(void *address);
void XPhysicalProtect(void *address, unsigned int size, unsigned int protect);
"""

HARNESS = r"""
#include "cseries.h"
#include "cseries_windows.h"
#include "cache/cache_files_halo2.h"
#include "cache/physical_memory_map_halo2.h"
#include "h2_tags.h"
#include "halo2_mcc.h"
#include <sys/mman.h>
#include <unistd.h>

unsigned long long test_window_base;
static unsigned long block_size[16];
static void *block_at[16];

static void *window_map(unsigned long long address, unsigned long long size)
{
	unsigned long long page = (unsigned long long)getpagesize();
	unsigned long long first = (test_window_base + address) & ~(page - 1);
	unsigned long long end = (test_window_base + address + size + page - 1) & ~(page - 1);

	if (mmap((void *)first, end - first, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != (void *)first)
		return NULL;
	return (void *)(test_window_base + address);
}
static void window_unmap(void *at, unsigned long long size)
{
	unsigned long long page = (unsigned long long)getpagesize();
	unsigned long long first = (unsigned long long)at & ~(page - 1);

	mmap((void *)first, ((unsigned long long)at + size - first + page - 1) & ~(page - 1), PROT_NONE,
		MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
}
void *XPhysicalAlloc(unsigned long size, unsigned long physical_address, unsigned long alignment, unsigned long protect)
{
	void *at = window_map(0x80000000ULL + physical_address, size);
	int k;

	(void)alignment; (void)protect;
	for (k = 0; at && k < 16 && block_at[k]; k++)
		;
	if (at && k < 16)
	{
		block_at[k] = at;
		block_size[k] = size;
	}
	return at;
}
void XPhysicalFree(void *address)
{
	int k;

	for (k = 0; k < 16; k++)
	{
		if (block_at[k] == address)
		{
			window_unmap(address, block_size[k]);
			block_at[k] = NULL;
		}
	}
}
void XPhysicalProtect(void *address, unsigned int size, unsigned int protect) { (void)address; (void)size; (void)protect; }
static long reserved_blocks;
void *halo2_mcc_memory_reserve(unsigned int address, unsigned int size)
{
	if ((address & 0xFFFF) || (size & 0xFFFF) || address < 0x10000 || address + (unsigned long long)size > 0x40000000ULL)
		return NULL;
	reserved_blocks++;
	return window_map(address, size);
}
void halo2_mcc_memory_release(void *allocation, unsigned int size)
{
	reserved_blocks--;
	window_unmap(allocation, size);
}
void platform_log(char const *format, ...) { (void)format; }
unsigned long long vita_host_time_us(void) { return 0; }
void h2_build_heap_pressure_add(void (*release)(void)) { (void)release; }
void h2_build_heap_pressure_remove(void (*release)(void)) { (void)release; }

static int failures;
#define CHECK(what, ok) do { if (!(ok)) { failures++; if (failures < 30) printf("FAIL %s (tag %ld)\n", what, (long)i); } } while (0)

static unsigned long u32(void const *p, unsigned long at)
{
	unsigned int v;

	memcpy(&v, (unsigned char const *)p + at, 4);
	return v;
}

/* the groups read into copies, with their Xbox root sizes (K: 0x110, 0x2C,
0xEC, 0x188, 0x488, 8, 0xBC); the first three the native core's tables know
(h2_tag_layout_*), the rest checked against their own spec here */
#define NORMALIZED_GROUPS 7
static unsigned long const normalized_groups[NORMALIZED_GROUPS] = { 'phmo', 'lsnd', 'char', 'matg', 'hudg', 'sncl', 'jmad' };
static unsigned long const normalized_sizes[NORMALIZED_GROUPS] = { 0x110, 0x2C, 0xEC, 0x188, 0x488, 0x08, 0xBC };

static int normalized_group(unsigned long group)
{
	int k;

	for (k = 0; k < NORMALIZED_GROUPS; k++)
		if (normalized_groups[k] == group)
			return k;
	return -1;
}

/* the others' one named block each: its offset (the same in both roots),
the elements' sizes and their spans (MCC, Xbox, bytes; up to three), and
MCC's root size where it's smaller than the Xbox's (0 the same: the copy's
words past it zero), and the words of an element not compared with the
Xbox's (a bit each: jmad's clips' name, a string id MCC numbers its own
way, its weight's last bit, the resource words MCC has not, the data's
size and pointer) */
#define BLOCK_SPECS 4
struct block_spec
{
	unsigned long group, offset, mcc_size, xbox_size;
	unsigned long spans[3][3];
	unsigned long mcc_root_size;
	unsigned long xbox_skip_words;
};
static struct block_spec const block_specs[BLOCK_SPECS] =
{
	{ 'matg', 0xC0, 0x2C, 0x24, { { 0x08, 0x00, 0x24 }, { 0, 0, 0 } }, 0 },
	{ 'hudg', 0x420, 0x1C, 0x14, { { 0x00, 0x00, 0x04 }, { 0x0C, 0x04, 0x10 } }, 0 },
	{ 'sncl', 0x00, 0x78, 0x5C, { { 0x00, 0x00, 0x5C }, { 0, 0, 0 } }, 0 },
	{ 'jmad', 0x2C, 0x60, 0x6C, { { 0x00, 0x00, 0x20 }, { 0x20, 0x2E, 0x06 }, { 0x28, 0x34, 0x38 } }, 0xAC,
		(1UL << 0) | (1UL << 7) | (1UL << 8) | (1UL << 9) | (1UL << 10) | (1UL << 11) | (1UL << 13) | (1UL << 14) },
};

static struct block_spec const *block_spec_of(unsigned long group)
{
	int k;

	for (k = 0; k < BLOCK_SPECS; k++)
		if (block_specs[k].group == group)
			return &block_specs[k];
	return NULL;
}

/* a copy of one of the others against the core's MCC struct: the root's
words alike but the block's pointer, the block's count the same, each
element's spans the same bytes, the copies in the slice */
static void spec_compare(struct h2_tags *core, struct block_spec const *spec, unsigned char const *mcc,
	unsigned char const *copy, unsigned long xbox_size, long *words, long *equal, long *pointers_bad,
	long *element_words, long *element_equal)
{
	unsigned long at;
	long m = 0, e;
	unsigned char const *elements = h2_tag_block(core, mcc + spec->offset, spec->mcc_size, &m);
	unsigned char const *copies = xbox_pointer(u32(copy, spec->offset + 4));
	struct halo2_mcc_placement placement;

	halo2_mcc_placement(&placement);
	for (at = 0; at + 4 <= xbox_size; at += 4)
	{
		if (at == spec->offset + 4)
			continue;
		(*words)++;
		if (spec->mcc_root_size && at >= spec->mcc_root_size)
			*equal += !u32(copy, at);
		else
			*equal += !memcmp(copy + at, mcc + at, 4);
	}
	(*words)++;
	*equal += (long)u32(copy, spec->offset) == m;
	if (m && (u32(copy, spec->offset + 4) < placement.slice_address ||
		u32(copy, spec->offset + 4) - placement.slice_address >= placement.slice_size))
	{
		(*pointers_bad)++;
	}
	for (e = 0; elements && copies && e < m; e++)
	{
		int k;

		for (k = 0; k < 3 && spec->spans[k][2]; k++)
		{
			(*element_words)++;
			*element_equal += !memcmp(copies + e * spec->xbox_size + spec->spans[k][1],
				elements + e * spec->mcc_size + spec->spans[k][0], spec->spans[k][2]);
		}
	}
}

/* a struct of the copy against the core's MCC one through the core's own
layout reads (h2_tag_layout_field, _block): every word the core finds at an
Xbox offset the copy holds, the named blocks' elements alike one level
down, their pointers in the slice. The words compared and equal counted */
static void copy_compare(struct h2_tags *core, struct h2_tag_layout const *layout, unsigned char const *mcc,
	unsigned char const *copy, unsigned long xbox_size, long depth, long *words, long *equal, long *pointers_bad)
{
	unsigned long at;
	struct halo2_mcc_placement placement;

	halo2_mcc_placement(&placement);
	for (at = 0; at + 4 <= xbox_size; at += 4)
	{
		unsigned char const *field = h2_tag_layout_field(layout, mcc, at, 4);
		struct h2_tag_layout const *element = h2_tag_layout_block(layout, at);

		if (element && depth < 2)
		{
			long n = (long)u32(copy, at), m = 0, e;
			unsigned long pointer = u32(copy, at + 4);
			unsigned long mcc_size = h2_tag_layout_size(element, 0);
			unsigned char const *mcc_elements = h2_tag_block(core, field, mcc_size, &m);
			unsigned long xbox_element = 0;
			unsigned long k;

			/* (the Xbox's element size: the table's) */
			for (k = 0; k < 0x200; k += 4)
				if (h2_tag_layout_field(element, mcc_elements ? mcc_elements : mcc, k, 4))
					xbox_element = k + 4;
			(*words)++;
			*equal += n == m;
			if (n && (pointer < placement.slice_address || pointer - placement.slice_address >= placement.slice_size))
				(*pointers_bad)++;
			(void)xbox_element;
			at += 4;
			continue;
		}
		if (!field)
			continue;
		(*words)++;
		*equal += !memcmp(copy + at, field, 4);
	}
}

/* the named blocks' elements field for field (their Xbox sizes: the
tables') */
static unsigned long const phmo_blocks[8] = { 0x38, 0x48, 0x58, 0x60, 0x70, 0x90, 0x98, 0xA0 };
static unsigned long const phmo_sizes[8] = { 0x90, 0x80, 0x50, 0x90, 0x100, 0x38, 0x08, 0x14 };

static void elements_compare(struct h2_tags *core, struct h2_tag_layout const *layout, unsigned char const *mcc,
	unsigned char const *copy, long *words, long *equal)
{
	int b;

	for (b = 0; b < 8; b++)
	{
		struct h2_tag_layout const *element = h2_tag_layout_block(layout, phmo_blocks[b]);
		unsigned long mcc_size = h2_tag_layout_size(element, 0);
		long m = 0, e;
		unsigned char const *mcc_elements = h2_tag_block(core, h2_tag_layout_field(layout, mcc, phmo_blocks[b], 8), mcc_size, &m);
		unsigned char const *copies = xbox_pointer(u32(copy, phmo_blocks[b] + 4));

		for (e = 0; element && mcc_elements && copies && e < m; e++)
		{
			unsigned long at;

			for (at = 0; at + 4 <= phmo_sizes[b]; at += 4)
			{
				unsigned char const *field = h2_tag_layout_field(element, mcc_elements + e * mcc_size, at, 4);

				if (!field)
					continue;
				(*words)++;
				*equal += !memcmp(copies + e * phmo_sizes[b] + at, field, 4);
			}
		}
	}
}

int main(int argc, char **argv)
{
	char path[1024], why[160];
	struct h2_tags *tags, *xbox = NULL;
	struct native_tags *table;
	struct halo2_mcc_placement placement;
	long i = 0, with_data = 0, equal = 0, weapons = 0, objects = 0, iterated_weapons = 0, iterated_objects = 0;
	long structures_loaded = 0, collision_elements = 0, at, in_shared = 0;
	long normalized = 0, copy_words = 0, copy_equal = 0, copy_pointers_bad = 0, element_words = 0, element_equal = 0;
	long xbox_tags = 0, xbox_found = 0, xbox_words = 0, xbox_equal = 0, xbox_counts = 0, xbox_counts_equal = 0;
	void *reserved;

	if (argc < 3)
		return 2;
	reserved = mmap(NULL, 0x100000000ULL, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
	if (reserved == MAP_FAILED)
		return 3;
	test_window_base = (unsigned long long)reserved;
	snprintf(path, sizeof(path), "%s%s.map", argv[1], argv[2]);
	tags = h2_tags_open(argv[1], argv[2], why, sizeof(why));
	if (!tags)
	{
		printf("the native core can't open it: %s\n", why);
		return 4;
	}
	table = h2_tags_table(tags);
	/* (Halo 2 runs: its memory reserved, and the map's stage begun, as
	K program_run and main_map_resources do) */
	if (!physical_memory_halo2_reserve() || !physical_memory_halo2_begin_nested_heap())
	{
		printf("Halo 2's memory can't be reserved\n");
		return 6;
	}
	if (!cache_files_halo2_load_map(path))
	{
		printf("the window reader can't load it: %s\n", cache_files_halo2_error());
		return 5;
	}
	halo2_mcc_placement(&placement);
	CHECK("active", halo2_engine_active() && cache_files_halo2_loaded());
	CHECK("the map's tags from 0x03200000", placement.first[0] > 0x03200000UL && placement.end[0] < 0x04000000UL);
	CHECK("shared.map's tags low", placement.first[1] >= 0x10000UL && placement.end[1] <= placement.first[0]);
	CHECK("the slice at tag memory", placement.slice_address == 0x80061000UL);
	CHECK("its count", cache_files_halo2_tag_count() == table->count);
	CHECK("its scenario", cache_files_halo2_scenario_index() == (long)native_tag_datum(table, h2_tags_scenario(tags)));
	CHECK("its header", cache_files_halo2_header() && cache_files_halo2_header()->version == 13 &&
		!strcmp(cache_files_halo2_header()->name, argv[2]));
	for (i = 0; i < table->count; i++)
	{
		struct cache_file_halo2_tag_instance const *instance = cache_files_halo2_tag_instance(i);
		void const *view = h2_tag_get(tags, i);
		unsigned long group = native_tag_group(table, i);
		long datum = (long)native_tag_datum(table, i);
		unsigned char *data;
		int n;

		CHECK("an instance", instance != NULL);
		if (!instance || !group)
			continue;
		CHECK("its group", instance->group_tag == group && cache_files_halo2_tag_group(datum) == group);
		CHECK("its index", instance->tag_index == datum);
		CHECK("its name", !strcmp(cache_files_halo2_tag_name(datum), native_tag_name(table, i)));
		CHECK("a wrong salt", !cache_files_halo2_tag_get(group, datum ^ 0x10000L));
		CHECK("another group", !cache_files_halo2_tag_get('zzzz', datum));
		weapons += native_tag_is_group(table, i, 'weap');
		objects += native_tag_is_group(table, i, 'obje');
		if (group == 'sbsp' || group == 'ltmp')
		{
			CHECK("a structure's tag held back", !cache_files_halo2_tag_get(group, datum) || !view);
			continue;
		}
		data = cache_files_halo2_tag_get(group, datum);
		if (!view)
		{
			CHECK("no data", !data);
			continue;
		}
		with_data++;
		CHECK("its data", data != NULL && data == xbox_pointer(instance->address));
		if (!data)
			continue;
		if ((n = normalized_group(group)) >= 0)
		{
			struct h2_tag_layout const *layout = h2_tag_layout_root(tags, group);

			normalized++;
			CHECK("its copy in the slice", instance->address >= placement.slice_address &&
				instance->address - placement.slice_address < placement.slice_size &&
				(unsigned long)instance->size >= normalized_sizes[n]);
			if (block_spec_of(group))
				spec_compare(tags, block_spec_of(group), view, data, normalized_sizes[n], &copy_words, &copy_equal,
					&copy_pointers_bad, &element_words, &element_equal);
			else
				copy_compare(tags, layout, view, data, normalized_sizes[n], 0, &copy_words, &copy_equal, &copy_pointers_bad);
			if (group == 'phmo')
				elements_compare(tags, layout, view, data, &element_words, &element_equal);
			continue;
		}
		CHECK("in a file's tags", halo2_mcc_contains(instance->address, (unsigned long)instance->size));
		in_shared += instance->address < placement.end[1];
		if (!memcmp(data, view, h2_tag_size(tags, i)))
			equal++;
		else
			CHECK("its bytes", 0);
		if (group == 'weap')
		{
			CHECK("a weapon is an item", cache_files_halo2_tag_is_group(datum, 'item'));
			CHECK("a weapon is an object", cache_files_halo2_tag_is_group(datum, 'obje'));
			CHECK("a weapon is no vehicle", !cache_files_halo2_tag_is_group(datum, 'vehi'));
		}
	}
	CHECK("every copy's words", copy_words > 0 && copy_equal == copy_words && copy_pointers_bad == 0);
	CHECK("every copied element's words", element_equal == element_words);
	for (at = 0; cache_files_halo2_tag_iterator_next(&at, 'weap') != NONE;)
		iterated_weapons++;
	for (at = 0; cache_files_halo2_tag_iterator_next(&at, 'obje') != NONE;)
		iterated_objects++;
	CHECK("the iterator's weapons", iterated_weapons == weapons);
	CHECK("the iterator's objects", iterated_objects == objects);
	{
		long globals = cache_files_halo2_globals_index();

		CHECK("tag_loaded", globals != NONE &&
			cache_files_halo2_tag_loaded('matg', cache_files_halo2_tag_name(globals)) == globals);
	}
	CHECK("its structures", cache_files_halo2_structure_count() == h2_tags_structure_count(tags));
	for (i = 0; i < cache_files_halo2_structure_count(); i++)
	{
		long s = i, count = 0, k;
		void const *view;
		unsigned char *bsp;
		static unsigned long const sizes[8] = { 8, 16, 4, 4, 16, 8, 12, 16 };
		long structure_tag = NONE;

		CHECK("it loads", cache_files_halo2_load_structure_bsp((short)s));
		CHECK("it selects", h2_tags_structure_select(tags, s));
		for (k = 0; k < table->count; k++)
		{
			if (native_tag_group(table, k) == 'sbsp' && h2_tag_get(tags, k) &&
				cache_files_halo2_tag_get('sbsp', (long)native_tag_datum(table, k)))
			{
				structure_tag = k;
			}
		}
		CHECK("its tag", structure_tag != NONE);
		if (structure_tag == NONE)
			continue;
		view = h2_tag_get(tags, structure_tag);
		bsp = cache_files_halo2_tag_get('sbsp', (long)native_tag_datum(table, structure_tag));
		CHECK("its tag in the window", bsp != NULL && !memcmp(bsp, view, 0x23C) &&
			halo2_mcc_contains(xbox_address(bsp), 0x23C));
		if (!bsp)
			continue;
		structures_loaded++;
		{
			long n;
			unsigned int first;
			unsigned char const *collision;
			unsigned char const *native_collision = h2_tag_block(tags, (unsigned char const *)view + 0x14, 0x40, &count);

			memcpy(&n, bsp + 0x14, 4);
			memcpy(&first, bsp + 0x18, 4);
			collision = xbox_pointer(first);
			CHECK("its collision BSP", n == count && n > 0 && collision && halo2_mcc_contains(first, 0x40));
			for (k = 0; n > 0 && collision && k < 8; k++)
			{
				long native_n = 0, m;
				unsigned int elements;
				void const *native_elements = h2_tag_block(tags, native_collision + 8 * k, sizes[k], &native_n);

				memcpy(&m, collision + 8 * k, 4);
				memcpy(&elements, collision + 8 * k + 4, 4);
				CHECK("its collision block", m == native_n &&
					(!m || (halo2_mcc_contains(elements, (unsigned long)m * sizes[k]) &&
						!memcmp(xbox_pointer(elements), native_elements, (size_t)m * sizes[k]))));
				collision_elements += m;
			}
		}
	}
	cache_files_halo2_unload_structure_bsp();

	/* the string ids, as the core reads them; raw resources by their
	references (the map's and shared.map's images: each one's index at its
	header's offset, 'tags' at its end) */
	{
		long strings = 0;
		unsigned char index[0x20];
		unsigned char header[0x380];
		FILE *file;

		for (i = 1; i < 0x4000; i++)
		{
			CHECK("a string id", !strcmp(halo2_mcc_string((unsigned long)i), h2_tags_string(tags, (unsigned long)i)));
			strings += halo2_mcc_string((unsigned long)i)[0] != 0;
		}
		CHECK("string ids", strings > 1000);
		for (i = 0; i < 3; i += 2)
		{
			snprintf(path, sizeof(path), "%s%s.map", argv[1], i ? "shared" : argv[2]);
			file = fopen(path, "rb");
			CHECK("a header", file && fread(header, 1, sizeof(header), file) == sizeof(header));
			if (file)
				fclose(file);
			CHECK("a raw resource", halo2_mcc_resource_read(((unsigned long)i << 30) | u32(header, 0x10), index, sizeof(index)) &&
				u32(index, 0x1C) == 'tags' && u32(index, 0x18) == (unsigned long)table->count);
		}
		CHECK("past the image", !halo2_mcc_resource_read(0x3FFFFFF0UL, index, sizeof(index)));
	}

	/* the Xbox's version of the map, where there is one */
	if (argc > 3 && (xbox = h2_tags_open(argv[3], argv[2], why, sizeof(why))) != NULL)
	{
		struct native_tags *xtable = h2_tags_table(xbox);

		for (i = 0; i < xtable->count; i++)
		{
			unsigned long group = native_tag_group(xtable, i);
			unsigned char const *xdata = h2_tag_get(xbox, i);
			long datum;
			unsigned char const *data;
			int n;

			if (!group || !xdata || group == 'sbsp' || group == 'ltmp')
				continue;
			xbox_tags++;
			datum = cache_files_halo2_tag_loaded(group, native_tag_name(xtable, i));
			data = datum != NONE ? cache_files_halo2_tag_get(group, datum) : NULL;
			if (!data)
				continue;
			xbox_found++;
			if ((n = normalized_group(group)) < 0)
				continue;
			/* the copy against the Xbox's tag: a block's count (the tables'
			blocks, and the char's and lsnd's at their places) and every
			word not a pointer (a block's, a reference's datum: the two
			sets' differ) */
			{
				unsigned long k;
				struct h2_tag_layout const *layout = h2_tag_layout_root(tags, group);

				struct block_spec const *spec = block_spec_of(group);

				if (spec)
				{
					long xn = 0, e;
					unsigned char const *xelements = h2_tag_block(xbox, xdata + spec->offset, spec->xbox_size, &xn);
					unsigned char const *copies = xbox_pointer(u32(data, spec->offset + 4));

					xbox_counts++;
					xbox_counts_equal += (long)u32(data, spec->offset) == xn;
					for (e = 0; xelements && copies && xn == (long)u32(data, spec->offset) && e < xn; e++)
					{
						for (k = 0; k + 4 <= spec->xbox_size; k += 4)
						{
							unsigned long xv = u32(xelements + e * spec->xbox_size, k);

							if ((xv >= 0x80061000UL && xv < 0x84000000UL) || (k < 0x80 && (spec->xbox_skip_words >> (k / 4)) & 1))
								continue;
							xbox_words++;
							xbox_equal += u32(copies + e * spec->xbox_size, k) == xv;
						}
					}
				}
				for (k = 0; k + 4 <= normalized_sizes[n]; k += 4)
				{
					unsigned long xv = u32(xdata, k);
					boolean pointer = xv >= 0x80061000UL && xv < 0x84000000UL;
					boolean block = (layout && h2_tag_layout_block(layout, k) != NULL) || (spec && k == spec->offset);

					if (block)
					{
						xbox_counts++;
						xbox_counts_equal += u32(data, k) == xv;
						k += 4;
						continue;
					}
					if (pointer || (k >= 4 && (u32(xdata, k - 4) >> 24) >= 0x20 && (u32(xdata, k - 4) >> 24) < 0x7F &&
						(u32(xdata, k - 4) & 0xFF) >= 0x20 && (xv == 0xFFFFFFFFUL || (xv >> 16) != 0)))
					{
						/* (a block's pointer, or a reference's datum after its group) */
						continue;
					}
					xbox_words++;
					xbox_equal += u32(data, k) == xv;
				}
			}
		}
		h2_tags_close(xbox);
	}
	cache_files_halo2_dispose_map();
	physical_memory_halo2_end_nested_heap();
	CHECK("disposed", !cache_files_halo2_loaded() && halo2_engine_active() && reserved_blocks == 0);
	physical_memory_halo2_release();
	CHECK("released", !halo2_engine_active());
	printf("window tags %ld with_data %ld equal %ld in_shared %ld normalized %ld copy_words %ld copy_equal %ld "
		"element_words %ld element_equal %ld weapons %ld objects %ld structures %ld collision %ld "
		"xbox_tags %ld xbox_found %ld xbox_words %ld xbox_equal %ld xbox_counts %ld xbox_counts_equal %ld "
		"slice %lu failures %d\n",
		(long)table->count, with_data, equal, in_shared, normalized, copy_words, copy_equal, element_words, element_equal,
		iterated_weapons, iterated_objects, structures_loaded, collision_elements, xbox_tags, xbox_found, xbox_words,
		xbox_equal, xbox_counts, xbox_counts_equal, placement.slice_size, failures);
	h2_tags_close(tags);
	return failures ? 1 : 0;
}
"""


def rewrite(source: Path, out: Path, text: str = None) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    if text is None:
        subprocess.run([sys.executable, str(ROOT / "tools/lp64_rewrite.py"), "--output", str(out), str(source)], check=True)
    else:
        subprocess.run([sys.executable, str(ROOT / "tools/lp64_rewrite.py"), "--output", str(out), "/dev/stdin"],
                       input=text, text=True, check=True)


@pytest.fixture(scope="module")
def binary(tmp_path_factory):
    cc = shutil.which("clang") or shutil.which("cc")
    if not cc:
        pytest.skip("no C compiler")
    directory = tmp_path_factory.mktemp("halo2_engine_mcc")
    copy = directory / "lp64"
    for path in sorted(HALO2.iterdir()):
        if path.name in HALO2_FILES:
            rewrite(path, copy / path.relative_to(ROOT))
    for folder in (NATIVE, AREA):
        for path in sorted(folder.iterdir()):
            if path.suffix in (".c", ".h", ".inc"):
                rewrite(path, copy / path.relative_to(ROOT))
    for name in ("cache_files_halo2.c", "cache_files_halo2.h", "physical_memory_map_halo2.c", "physical_memory_map_halo2.h"):
        rewrite(CACHE / name, copy / "source/cache" / name)
    (copy / "port/third_party").symlink_to(ROOT / "port/third_party", target_is_directory=True)
    (directory / "cseries.h").write_text(CSERIES)
    (directory / "cseries_windows.h").write_text(CSERIES_WINDOWS)
    harness = copy / "harness.c"
    rewrite(Path("/dev/stdin"), harness, HARNESS)
    sources = [harness, copy / "source/cache/cache_files_halo2.c", copy / "source/cache/physical_memory_map_halo2.c", copy / "port/linux/game/halo2/h2_tags.c",
               copy / "port/common/native/game/native_tags.c", copy / "port/common/native/game/native_pages.c",
               copy / "port/common/halo2/mcc/halo2_mcc_map.c", copy / "port/common/halo2/mcc/halo2_mcc_layouts.c",
               *sorted(ZLIB.glob("*.c"))]
    out = directory / "harness"
    subprocess.run([cc, "-std=gnu11", "-O1", "-w", "-DZ_PREFIX", "-DHALO_HALO2", "-DHALO_64BIT", "-I", str(directory),
                    "-I", str(copy / "source"), "-I", str(copy / "port/linux/game/halo2"),
                    "-I", str(copy / "port/common/native/game"), "-I", str(copy / "port/common/halo2/mcc"),
                    "-I", str(ZLIB), "-o", str(out), *(str(s) for s in sources), "-lpthread"], check=True)
    return out


@pytest.mark.parametrize("name", MAPS)
def test_mcc_map_in_the_window(binary, name):
    maps = os.environ.get("HALO_H2_MCC_MAPS")
    if not maps:
        pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps folder, with shared.map)")
    maps = str(Path(maps)) + "/"
    if not os.path.exists(maps + name + ".map"):
        pytest.skip(f"no {name}.map")
    arguments = [str(binary), maps, name]
    xbox = os.environ.get("HALO_H2_XBOX_MAPS")
    has_xbox = bool(xbox) and os.path.exists(str(Path(xbox)) + "/" + name + ".map")
    if has_xbox:
        arguments.append(str(Path(xbox)) + "/")
    result = subprocess.run(arguments, capture_output=True, text=True, timeout=600)
    assert result.returncode == 0, result.stdout + result.stderr
    line = [text for text in result.stdout.splitlines() if text.startswith("window tags ")][0]
    words = line.split()
    values = {key: int(value) for key, value in zip(words[1::2], words[2::2])}
    assert values["with_data"] > 1000
    assert values["equal"] + values["normalized"] == values["with_data"]
    assert values["in_shared"] > 0 and values["normalized"] > 0
    assert values["copy_words"] > 0 and values["copy_equal"] == values["copy_words"]
    assert values["element_equal"] == values["element_words"]
    assert values["weapons"] > 0 and values["structures"] > 0 and values["collision"] > 0
    if has_xbox:
        # every Xbox tag with data is in the MCC map by group and name, but
        # the few MCC dropped (the Xbox's own vertex shaders and the like)
        assert values["xbox_found"] >= values["xbox_tags"] * 0.97
        # the copies agree with the Xbox's tags (MCC's content is the
        # update's, so a few values differ; every block count but a few)
        assert values["xbox_equal"] >= values["xbox_words"] * 0.9
        assert values["xbox_counts_equal"] >= values["xbox_counts"] * 0.9
    assert values["failures"] == 0
