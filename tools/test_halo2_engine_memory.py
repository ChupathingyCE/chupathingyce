"""Halo 2's physical memory and game state (source/cache/physical_memory_map_halo2.c,
source/saved games/game_state_halo2.c; docs/halo2-engine.md).

The two units and the checksum they use (source/memory/crc.c) are compiled
as the 64-bit builds compile them (tools/lp64_rewrite.py), with stand-ins for
the game's headers and the platform's window (a 4 GB range reserved, Xbox
address X at its base + X). Needs no maps. It checks:
- the stages start as the Xbox's program does (K physical_memory_reserve_game_range,
  program_run): 0x61000 to 0x3145000, the first stage begun inside the root;
- the game state lands at the Xbox's address, the top of the range less its
  0x3FE000 bytes (0x82D47000), its header and allocator first, and the
  checksum of their sizes is the CRC-32 the Xbox's is (from -1, not inverted);
- a map stage takes its tags from its bottom at 0x80061000, and leaving the
  stage gives it back;
- a checkpoint copied out and back restores the state byte for byte; one
  with another checksum or base address is refused;
- the stages refuse what doesn't fit (no room, a sixth stage);
- (ours) the desktop's extension above the Xbox's limit (MCC's texture
  cache) starts at 0x83145000, leaves the stages' addresses alone, is 128 MB,
  and goes back with the stage that took it;
- a data array (source/memory/data_halo2.c) takes the Xbox's bytes of the
  state, with its header's pointers as Xbox addresses, salts from its name,
  and records found, missed (another salt), deleted and walked as K's;
- a loop allocator (source/memory/loop_allocator_halo2.c) takes its size and
  the Xbox's 0x50 of the state, its 0x40 header first and its blocks from
  the next 16-byte boundary;
- a cluster partition (source/structures/cluster_partitions_halo2.c) takes
  512 list heads and 0x800 links each way, 32-byte links aligned to 32, and
  its pools named as K's."""
import shutil
import subprocess
import sys
import zlib
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
UNITS = ["source/cache/physical_memory_map_halo2.c", "source/cache/physical_memory_map_halo2.h",
         "source/saved games/game_state_halo2.c", "source/saved games/game_state_halo2.h",
         "source/memory/crc.c", "source/memory/crc.h",
         "source/memory/data_halo2.c", "source/memory/data_halo2.h",
         "source/memory/loop_allocator_halo2.c", "source/memory/loop_allocator_halo2.h",
         "source/structures/cluster_partitions_halo2.c", "source/structures/cluster_partitions_halo2.h"]

CSERIES = r"""
#ifndef STAND_IN_CSERIES
#define STAND_IN_CSERIES
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char boolean;
typedef unsigned char byte;
#define TRUE 1
#define FALSE 0
#define NONE -1
#define match_assert(file, line, condition) ((void)0)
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
#include "cache/physical_memory_map_halo2.h"
#include "saved games/game_state_halo2.h"
#include "memory/data_halo2.h"
#include "memory/loop_allocator_halo2.h"
#include "structures/cluster_partitions_halo2.h"
#include <sys/mman.h>
#include <unistd.h>

unsigned long long test_window_base;
static void *taken;
static unsigned long taken_size;

void *XPhysicalAlloc(unsigned int size, unsigned int physical_address, unsigned int alignment, unsigned int protect)
{
	unsigned long long page = (unsigned long long)getpagesize();
	void *at = (void *)(test_window_base + 0x80000000ULL + physical_address);
	unsigned long long first = (unsigned long long)at & ~(page - 1);
	unsigned long long end = ((unsigned long long)at + size + page - 1) & ~(page - 1);

	(void)alignment; (void)protect;
	if (taken || mmap((void *)first, end - first, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) !=
		(void *)first)
	{
		return NULL;
	}
	taken = at;
	taken_size = size;
	return at;
}
void XPhysicalFree(void *address)
{
	if (address == taken)
		taken = NULL;
}
void XPhysicalProtect(void *address, unsigned int size, unsigned int protect) { (void)address; (void)size; (void)protect; }

static int failures;
#define CHECK(what, ok) do { if (!(ok)) { failures++; printf("FAIL %s\n", what); } } while (0)

int main(void)
{
	struct physical_memory_halo2_globals const *stages = physical_memory_halo2_globals();
	static unsigned char saved[GAME_STATE_HALO2_SIZE];
	unsigned char *base, *block, *video, *tags;
	long k;
	void *reserved = mmap(NULL, 0x100000000ULL, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);

	test_window_base = (unsigned long long)reserved;
	CHECK("not yet", !halo2_engine_active());
	CHECK("reserve", physical_memory_halo2_reserve());
	CHECK("active", halo2_engine_active());
	CHECK("root stage", stages->stage_bottoms[0] == 0x61000 && stages->stage_tops[0] == 0x3145000 &&
		stages->base_address == 0x61000 && stages->memory_limit == 0x3145000);
	CHECK("first stage", stages->heap_depth == 1 && stages->stage_bottoms[1] == 0x61000 && stages->stage_tops[1] == 0x3145000);

	CHECK("game state", game_state_halo2_allocate_storage());
	base = game_state_halo2_base();
	printf("game state at %08x\n", xbox_address(base));
	CHECK("its address", xbox_address(base) == 0x82D47000U);
	CHECK("the stage's top", stages->stage_tops[1] == 0x2D47000);
	CHECK("its header first", (void *)game_state_halo2_header() == (void *)base);
	CHECK("header and allocator", game_state_halo2_cpu_used() == 0x1288 + 4);
	CHECK("retail's allocator table", game_state_halo2_allocator_word() == 0x453498 &&
		*(unsigned int *)(base + 0x1288) == 0x453498);
	printf("checksum %08lx\n", (unsigned long)game_state_halo2_checksum());

	block = game_state_halo2_reserve_block("test", "block", 6);
	CHECK("a block after them", block == base + 0x128C && game_state_halo2_cpu_used() == 0x128C + 8);
	video = game_state_halo2_gpu_reserve_block("test", "video", 0x100);
	CHECK("video from the top", video == base + GAME_STATE_HALO2_SIZE - 0x100);
	block = game_state_halo2_malloc_aligned("test", "aligned", 0x40, 8);
	CHECK("aligned", !(xbox_address(block) & 0xFF));
	CHECK("too big", !game_state_halo2_reserve_block("test", "huge", GAME_STATE_HALO2_CPU_SIZE));

	/* a data array: the players' (K players_allocate_state) */
	{
		long before = game_state_halo2_cpu_used();
		struct data_halo2_array *players = data_halo2_new("players", 16, 0x21C, 0);
		struct data_halo2_iterator iterator;
		long first, second, third, count = 0;

		CHECK("array", players != NULL);
		CHECK("its bytes", game_state_halo2_cpu_used() - before == ((0x4C + 16 * 0x21C + 4 + 0 + 3) & ~3));
		CHECK("header", players->signature == 0x64407440UL && players->maximum_count == 16 && players->size == 0x21C &&
			players->data == xbox_address(players) + 0x4C && players->bitmap == players->data + 16 * 0x21C &&
			players->allocator == xbox_address(base) + 0x1288 && !players->valid);
		data_halo2_make_valid(players);
		CHECK("salt from the name", (unsigned short)players->next_salt == 0xEC70);
		first = data_halo2_datum_new(players);
		second = data_halo2_datum_new(players);
		third = data_halo2_datum_new(players);
		CHECK("indices", (unsigned long)first == 0xEC700000UL && (unsigned long)second == 0xEC710001UL &&
			(third & 0xFFFF) == 2 && players->actual_count == 3 && players->high_water_index == 3);
		CHECK("get", data_halo2_datum_get(players, second) == xbox_pointer(players->data + 0x21C));
		CHECK("another salt misses", !data_halo2_datum_get(players, second ^ 0x10000));
		data_halo2_datum_delete(players, second);
		CHECK("deleted", !data_halo2_datum_get(players, second) && players->actual_count == 2 && players->free_search_start == 1);
		data_halo2_datum_delete(players, third);
		CHECK("high water drops past holes", players->high_water_index == 1);
		CHECK("a hole reused", (data_halo2_datum_new(players) & 0xFFFF) == 1);
		CHECK("with a salt", (unsigned long)data_halo2_datum_new_at_index_with_salt(players, 0x12340005) == 0x12340005UL &&
			players->high_water_index == 6);
		CHECK("taken", data_halo2_datum_new_at_index(players, 5) == NONE && data_halo2_datum_new_at_index(players, 16) == NONE);
		data_halo2_iterator_new(&iterator, players);
		while (data_halo2_iterator_next(&iterator))
			count++;
		CHECK("walked", count == 3 && data_halo2_next_index(players, NONE) == first);
	}

	/* a loop allocator: the objects' (K game_state_loop_allocator_new) */
	{
		long before = game_state_halo2_cpu_used();
		struct loop_allocator_halo2 *loop = loop_allocator_halo2_new_in_game_state(0x1000, "objects");

		CHECK("loop", loop != NULL);
		CHECK("loop bytes", game_state_halo2_cpu_used() - before == 0x1000 + 0x50);
		CHECK("loop header", loop->signature == 0x706F6F6CUL && !strcmp(loop->name, "objects") &&
			loop->size == 0x1000 && loop->free == 0x1000 && !loop->first && !loop->last && !loop->source);
		CHECK("loop base", loop->base == ((xbox_address(loop) + 0x40 + 15) & ~15U) &&
			loop->base + 0x1000 <= xbox_address(loop) + 0x1050);
		{
			/* the owners' slots live in the window, as an object header's does */
			unsigned int *slots = game_state_halo2_reserve_block("test", "slots", 3 * 4);
			unsigned char *moved;

			CHECK("allocate", loop_allocator_halo2_allocate(loop, &slots[0], 0x20) &&
				loop_allocator_halo2_allocate(loop, &slots[1], 0x31) && loop_allocator_halo2_allocate(loop, &slots[2], 0x10));
			CHECK("blocks", slots[0] == loop->base + 0x10 && slots[1] == loop->base + 0x40 && slots[2] == loop->base + 0x90 &&
				loop->free == 0x1000 - (0x30 + 0x50 + 0x20));
			memset(xbox_pointer(slots[2]), 0x5A, 0x10);
			loop_allocator_halo2_free(loop, &slots[1]);
			CHECK("freed", loop->free == 0x1000 - 0x50);
			loop_allocator_halo2_compact(loop);
			moved = xbox_pointer(slots[2]);
			CHECK("compacted", slots[2] == loop->base + 0x40 && moved[0] == 0x5A && moved[15] == 0x5A &&
				loop->last == slots[2] - 0x10);
			CHECK("no room", !loop_allocator_halo2_allocate(loop, &slots[1], 0x1000));
			CHECK("grown in place", loop_allocator_halo2_reallocate(loop, &slots[2], 0x100) && slots[2] == loop->base + 0x40);
		}
	}

	/* a cluster partition: the objects' (payload 0x14, links of 32 bytes) */
	{
		long before = game_state_halo2_cpu_used();
		struct cluster_partition_halo2 partition;
		long links = (0x4C + 0x800 * 0x20 + 0x100 + 31 + 3) & ~3;
		long back = (0x4C + 0x800 * 0xC + 0x100 + 0 + 3) & ~3;

		cluster_partition_halo2_new(&partition, "collideable object", 0x14);
		CHECK("partition bytes", game_state_halo2_cpu_used() - before == 0x800 + links + back);
		CHECK("heads first", xbox_address(partition.cluster_first_data_references) + 0x800 ==
			xbox_address(partition.data_references));
		CHECK("links aligned", partition.data_references->size == 0x20 && !(partition.data_references->data & 31) &&
			partition.data_references->alignment_bits == 5 && partition.cluster_references->size == 0xC &&
			partition.cluster_references->alignment_bits == 0);
		CHECK("names", !strcmp(partition.data_references->name, "cluster collideable object refe") &&
			!strcmp(partition.cluster_references->name, "collideable object cluster refe"));
	}

	/* a checkpoint out and back */
	game_state_halo2_header_stamp("scenarios\\multi\\lockout\\lockout", "11081.07.04.30.0934.main", 0x1234);
	for (k = 0; k < 0x1000; k++)
		base[0x2000 + k] = (unsigned char)k;
	game_state_halo2_copy_out(saved);
	memset(base + 0x2000, 0xEE, 0x1000);
	CHECK("copy in", game_state_halo2_copy_in(saved));
	CHECK("restored", !memcmp(base, saved, GAME_STATE_HALO2_SIZE));
	*(unsigned int *)(saved + 0x1288) = 0x12345678;
	CHECK("copy in, another allocator word", game_state_halo2_copy_in(saved));
	CHECK("the word set again", game_state_halo2_allocator_word() == 0x453498);
	*(unsigned int *)(saved + 0x1288) = 0x453498;
	((struct game_state_halo2_header *)saved)->checksum ^= 1;
	CHECK("another checksum refused", !game_state_halo2_copy_in(saved));
	((struct game_state_halo2_header *)saved)->checksum ^= 1;
	((struct game_state_halo2_header *)saved)->base_address += 0x1000;
	CHECK("another base refused", !game_state_halo2_copy_in(saved));

	/* a map's stage: tags from its bottom, given back on leaving it */
	CHECK("map stage", physical_memory_halo2_begin_nested_heap());
	tags = physical_memory_halo2_malloc_low(0x1A00000, PAGE_READWRITE);
	CHECK("tags at 0x80061000", xbox_address(tags) == 0x80061000U);
	CHECK("caches from the top", xbox_address(physical_memory_halo2_malloc_fixed(0x100000, PAGE_READWRITE)) == 0x82C47000U);
	CHECK("no room", !physical_memory_halo2_malloc_fixed(0x10000000, PAGE_READWRITE));
	/* (ours) the desktop's extension: above the Xbox's range, the stages as they were */
	{
		unsigned char *extension = physical_memory_halo2_malloc_extension(0x8000000, PAGE_READWRITE);

		CHECK("extension above the limit", xbox_address(extension) == 0x83145000U);
		CHECK("the stages untouched", stages->stage_tops[2] == 0x2C47000 && stages->memory_limit == 0x3145000 &&
			stages->stage_tops[0] == 0x3145000);
		CHECK("extension full", !physical_memory_halo2_malloc_extension(0x1000, PAGE_READWRITE));
		if (extension)
			memset(extension, 0xA5, 0x8000000);
	}
	physical_memory_halo2_end_nested_heap();
	CHECK("given back", stages->heap_depth == 1 && stages->stage_bottoms[1] == 0x61000 && stages->stage_tops[1] == 0x2D47000);
	CHECK("extension given back", xbox_address(physical_memory_halo2_malloc_extension(0x1000, PAGE_READWRITE)) == 0x83145000U);
	CHECK("stage 2", physical_memory_halo2_begin_nested_heap());
	CHECK("stage 3", physical_memory_halo2_begin_nested_heap());
	CHECK("stage 4", physical_memory_halo2_begin_nested_heap());
	CHECK("no sixth", !physical_memory_halo2_begin_nested_heap());

	game_state_halo2_release_storage();
	physical_memory_halo2_release();
	CHECK("released", !halo2_engine_active() && !game_state_halo2_initialized());
	printf("memory failures %d\n", failures);
	return failures ? 1 : 0;
}
"""


def rewrite(source, out, text=None):
    out.parent.mkdir(parents=True, exist_ok=True)
    command = [sys.executable, str(ROOT / "tools/lp64_rewrite.py"), "--output", str(out), str(source)]
    subprocess.run(command, input=text, text=True, check=True)


@pytest.fixture(scope="module")
def binary(tmp_path_factory):
    cc = shutil.which("clang") or shutil.which("cc")
    if not cc:
        pytest.skip("no C compiler")
    directory = tmp_path_factory.mktemp("halo2_engine_memory")
    copy = directory / "lp64"
    for unit in UNITS:
        rewrite(ROOT / unit, copy / unit)
    (directory / "cseries.h").write_text(CSERIES)
    (directory / "cseries_windows.h").write_text(CSERIES_WINDOWS)
    harness = copy / "harness.c"
    rewrite("/dev/stdin", harness, HARNESS)
    sources = [harness, *(copy / unit for unit in UNITS if unit.endswith(".c"))]
    out = directory / "harness"
    subprocess.run([cc, "-std=gnu11", "-O1", "-w", "-DHALO_HALO2", "-DHALO_64BIT", "-I", str(directory),
                    "-I", str(copy / "source"), "-o", str(out), *(str(s) for s in sources)], check=True)
    return out


def test_memory(binary):
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
    assert result.returncode == 0, result.stdout + result.stderr
    # (the Xbox's checksum of the header's and the allocator's sizes: CRC-32
    # from -1, not inverted, over the two little-endian longs)
    sizes = (0x1288).to_bytes(4, "little") + (4).to_bytes(4, "little")
    expected = ~zlib.crc32(sizes, 0) & 0xFFFFFFFF
    assert f"checksum {expected:08x}" in result.stdout, result.stdout
    assert "game state at 82d47000" in result.stdout
