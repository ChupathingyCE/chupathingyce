"""Halo 2's maps in the Xbox window (source/cache/cache_files_halo2.c;
docs/halo2-engine.md).

The window reader and the native tag core it must agree with
(port/linux/game/halo2/h2_tags.c, on port/common/native/game) are compiled
as the 64-bit builds compile them (tools/lp64_rewrite.py), with small
stand-ins for the game's headers and for the platform's window
(xbox_memory.c): a 4 GB range reserved, Xbox address X at its base + X,
XPhysicalAlloc placing a block where asked.

With HALO_H2_XBOX_MAPS (the Xbox's Halo 2 maps, version 8), each of the
twelve maps the Xbox shipped with is loaded into the window and:
- its tag memory lies at 0x80061000, as on the Xbox;
- every tag agrees with the native core's: group, index, name, and its
  data byte for byte, at the address its instance gives; a wrong salt or
  group gives none; the group tests (a weapon is an item, not a vehicle);
- the iterator gives every weapon and every object the core counts;
- tag_loaded finds the globals by name;
- each structure loads at its own address, its tag byte for byte the
  core's, and its collision BSP's blocks read through the pointers as they
  are in the window (nothing rewritten) agree with the core's.
Skipped without the folder: no map is fetched from anywhere. Nothing is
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
MAPS = ["ascension", "beavercreek", "burial_mounds", "coagulation", "colossus", "cyclotron", "foundation", "headlong",
        "lockout", "midship", "waterworks", "zanzibar"]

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
/* (the platform's window, as xbox_address.h has it in the 64-bit builds) */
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
#include <sys/mman.h>
#include <unistd.h>

unsigned long long test_window_base;
static unsigned long block_size[16];
static void *block_at[16];

/* the window: 4 GB reserved; a placed block mapped read-write where asked */
void *XPhysicalAlloc(unsigned long size, unsigned long physical_address, unsigned long alignment, unsigned long protect)
{
	void *at = (void *)(test_window_base + 0x80000000ULL + physical_address);
	/* (host pages may be larger than the Xbox's 4 KB: the whole host pages
	the block covers, as xbox_memory.c) */
	unsigned long long page = (unsigned long long)getpagesize();
	unsigned long long first = (unsigned long long)at & ~(page - 1);
	unsigned long long end = ((unsigned long long)at + size + page - 1) & ~(page - 1);
	int k;

	(void)alignment; (void)protect;
	if (mmap((void *)first, end - first, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) !=
		(void *)first)
	{
		return NULL;
	}
	for (k = 0; k < 16 && block_at[k]; k++)
		;
	if (k < 16)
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
			unsigned long long page = (unsigned long long)getpagesize();
			unsigned long long first = (unsigned long long)address & ~(page - 1);

			mmap((void *)first, ((unsigned long long)address + block_size[k] - first + page - 1) & ~(page - 1), PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
			block_at[k] = NULL;
		}
	}
}
/* (the MCC reader's window pages: an Xbox map takes none) */
void *halo2_mcc_memory_reserve(unsigned int address, unsigned int size) { (void)address; (void)size; return NULL; }
void halo2_mcc_memory_release(void *allocation, unsigned int size) { (void)allocation; (void)size; }
void XPhysicalProtect(void *address, unsigned int size, unsigned int protect) { (void)address; (void)size; (void)protect; }
/* (what the native core calls of the game) */
void platform_log(char const *format, ...) { (void)format; }
unsigned long long vita_host_time_us(void) { return 0; }
void h2_build_heap_pressure_add(void (*release)(void)) { (void)release; }
void h2_build_heap_pressure_remove(void (*release)(void)) { (void)release; }

static int failures;
#define CHECK(what, ok) do { if (!(ok)) { failures++; if (failures < 30) printf("FAIL %s (tag %ld)\n", what, (long)i); } } while (0)

int main(int argc, char **argv)
{
	char path[1024], why[160];
	struct h2_tags *tags;
	struct native_tags *table;
	long i = 0, with_data = 0, equal = 0, weapons = 0, objects = 0, iterated_weapons = 0, iterated_objects = 0;
	long structures_loaded = 0, collision_elements = 0, at;
	void *reserved;

	if (argc != 3)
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
	CHECK("active", halo2_engine_active());
	CHECK("tag memory at 0x80061000",
		xbox_address(cache_files_halo2_tag_get('scnr', cache_files_halo2_scenario_index())) >= 0x80061000UL);
	CHECK("its count", cache_files_halo2_tag_count() == table->count);
	CHECK("its scenario", cache_files_halo2_scenario_index() == (long)native_tag_datum(table, h2_tags_scenario(tags)));
	for (i = 0; i < table->count; i++)
	{
		struct cache_file_halo2_tag_instance const *instance = cache_files_halo2_tag_instance(i);
		void const *view = h2_tag_get(tags, i);
		unsigned long group = native_tag_group(table, i);
		long datum = (long)native_tag_datum(table, i);
		void *data;

		CHECK("an instance", instance != NULL);
		if (!instance)
			continue;
		if (!group)
			continue;
		CHECK("its group", instance->group_tag == group && cache_files_halo2_tag_group(datum) == group);
		CHECK("its index", instance->tag_index == datum);
		CHECK("its name", !strcmp(cache_files_halo2_tag_name(datum), native_tag_name(table, i)));
		CHECK("a wrong salt", !cache_files_halo2_tag_get(group, datum ^ 0x10000L));
		CHECK("another group", !cache_files_halo2_tag_get('zzzz', datum));
		weapons += native_tag_is_group(table, i, 'weap');
		objects += native_tag_is_group(table, i, 'obje');
		/* (a structure's and its lightmap's data are its loaded block's: below) */
		if (group == 'sbsp' || group == 'ltmp')
			continue;
		data = cache_files_halo2_tag_get(group, datum);
		if (!view)
		{
			CHECK("no data", !data);
			continue;
		}
		with_data++;
		CHECK("its data", data != NULL && data == xbox_pointer(instance->address));
		if (data && !memcmp(data, view, h2_tag_size(tags, i)))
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
			if (native_tag_group(table, k) == 'sbsp' && h2_tag_get(tags, k))
				structure_tag = k;
		}
		if (structure_tag == NONE)
			continue;
		view = h2_tag_get(tags, structure_tag);
		bsp = cache_files_halo2_tag_get('sbsp', (long)native_tag_datum(table, structure_tag));
		CHECK("its tag in the window", bsp != NULL && !memcmp(bsp, view, 0x23C));
		if (!bsp)
			continue;
		structures_loaded++;
		/* the collision BSP (sbsp +0x14, 0x40 each) and its eight blocks, read
		through the window's pointers as they are */
		{
			long n;
			unsigned int first;
			unsigned char const *collision;
			unsigned char const *native_collision = h2_tag_block(tags, (unsigned char const *)view + 0x14, 0x40, &count);

			memcpy(&n, bsp + 0x14, 4);
			memcpy(&first, bsp + 0x18, 4);
			collision = xbox_pointer(first);
			CHECK("its collision BSP", n == count && n > 0 && collision);
			for (k = 0; n > 0 && collision && k < 8; k++)
			{
				long native_n = 0, m;
				unsigned int elements;
				void const *native_elements = h2_tag_block(tags, native_collision + 8 * k, sizes[k], &native_n);

				memcpy(&m, collision + 8 * k, 4);
				memcpy(&elements, collision + 8 * k + 4, 4);
				CHECK("its collision block", m == native_n &&
					(!m || !memcmp(xbox_pointer(elements), native_elements, (size_t)m * sizes[k])));
				collision_elements += m;
			}
		}
	}
	cache_files_halo2_unload_structure_bsp();
	cache_files_halo2_dispose_map();
	physical_memory_halo2_end_nested_heap();
	CHECK("disposed", !cache_files_halo2_loaded() && halo2_engine_active());
	physical_memory_halo2_release();
	CHECK("released", !halo2_engine_active());
	printf("window tags %ld with_data %ld equal %ld weapons %ld objects %ld structures %ld collision %ld failures %d\n",
		(long)table->count, with_data, equal, iterated_weapons, iterated_objects, structures_loaded, collision_elements,
		failures);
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
    directory = tmp_path_factory.mktemp("halo2_engine_tags")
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
                    "-I", str(copy / "port/common/native/game"), "-I", str(ZLIB),
                    "-o", str(out), *(str(s) for s in sources), "-lpthread"], check=True)
    return out


@pytest.mark.parametrize("name", MAPS)
def test_map_in_the_window(binary, name):
    maps = os.environ.get("HALO_H2_XBOX_MAPS")
    if not maps:
        pytest.skip("HALO_H2_XBOX_MAPS is not set (a folder of Halo 2 Xbox maps)")
    maps = str(Path(maps)) + "/"
    if not os.path.exists(maps + name + ".map"):
        pytest.skip(f"no {name}.map")
    result = subprocess.run([str(binary), maps, name], capture_output=True, text=True, timeout=600)
    assert result.returncode == 0, result.stdout + result.stderr
    line = [text for text in result.stdout.splitlines() if text.startswith("window tags ")][0]
    words = line.split()
    values = dict(zip(words[1::2], words[2::2]))
    assert int(values["with_data"]) > 100
    assert values["equal"] == values["with_data"]
    assert int(values["weapons"]) > 0 and int(values["structures"]) > 0 and int(values["collision"]) > 0
    assert values["failures"] == "0"
