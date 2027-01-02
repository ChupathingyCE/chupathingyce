/*
PHYSICAL_MEMORY_MAP_HALO2.H

Halo 2's physical memory (docs/halo2-engine.md): the physical memory map's
Halo 2 branch. Halo 1 splits its physical memory into fixed regions
(physical_memory_map.c); Halo 2 reserves one range, 0x61000 to 0x3145000
(about 49 MB, Xbox addresses 0x80061000 up), and shares it out in nested
stages: a stage takes from its bottom (a map's tags) and from its top (the
fixed allocations: game state, caches), and leaving a stage gives back both
at once. The addresses come out as the Xbox's, so a saved game state, which
holds pointers into itself, reads in Kirk's builds and ours alike.

Halo 1's map (physical_memory_allocate) and Halo 2's stages share the
window's contiguous memory: one title's are released before the other's are
reserved.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/memory/physical_memory_bounds.h (s_physical_memory_globals),
K/include/memory/physical_memory_stages.h, K/src/memory/physical_memory_stages.cpp,
K/src/main/program_lifecycle.cpp (program_run's first stage) and
K/src/maps/map_tags_and_load_progress.cpp (physical_memory_malloc_low).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PHYSICAL_MEMORY_MAP_HALO2_H
#define __PHYSICAL_MEMORY_MAP_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	PHYSICAL_MEMORY_HALO2_BASE = 0x61000,
	PHYSICAL_MEMORY_HALO2_LIMIT = 0x3145000,
	PHYSICAL_MEMORY_HALO2_STAGE_COUNT = 5,
	PHYSICAL_MEMORY_HALO2_PAGE_SIZE = 0x1000,
};

/* (ours, a desktop limit: "no Xbox limits on desktop") the range reserved
on the desktop grows by this much above the Xbox's limit. The Xbox's range
and its stages are untouched: the stages still start at 0x61000 and
0x3145000, so everything they hand out (tags from the bottom, game state and
the caches from the top) has the Xbox's address, and a saved game state reads
in Kirk's builds and ours alike. The extension sits above 0x3145000 and only
physical_memory_halo2_malloc_extension hands it out: MCC's texture cache,
whose bitmaps are 32-bit where the Xbox's are DXT or P8. 01b's first hall on
MCC asks for more than the 31 MB the stage has left after the map's tags
and the fixed caches (about 740 bitmaps a frame had no room), and about
80 MB in all, so the cache takes 128 MB here: the desktop has the room, and
later halls may ask for more than the first. The consoles keep the Xbox's
range alone (their window is a development kit's 128 MB, and the 64 MB
goal) */
#if defined(HALO_XBOX_CONSOLE) || defined(HALO_CONSOLE) || defined(HALO_CONSOLE_LIMITS) || \
	defined(HALO_WINDOW_TRANSLATED) || defined(HALO_IOS) || defined(HALO_TVOS)
#define PHYSICAL_MEMORY_HALO2_EXTENSION_SIZE 0L
#else
#define PHYSICAL_MEMORY_HALO2_EXTENSION_SIZE 0x8000000L
#endif

/* (set in an address through which the processor reaches physical memory) */
#define PHYSICAL_MEMORY_HALO2_ADDRESS_FLAG 0x80000000UL

/* ---------- structures */

/* K s_physical_memory_globals (g_physical_memory_stages) */
struct physical_memory_halo2_globals
{
	long heap_depth;
	long base_address;
	long memory_limit;
	long stage_bottoms[PHYSICAL_MEMORY_HALO2_STAGE_COUNT];
	long stage_tops[PHYSICAL_MEMORY_HALO2_STAGE_COUNT];
};

/* ---------- prototypes/PHYSICAL_MEMORY_MAP_HALO2.C */

/* whether Halo 2 runs: its memory is reserved. The title gate every shared
system's Halo 2 branch tests (docs/halo2-engine.md) */
boolean halo2_engine_active(void);

/* the range reserved and the first two stages begun, as the Xbox's program
starts (K physical_memory_reserve_game_range, program_run); FALSE if the
window's memory there is taken (Halo 1's map not released) */
boolean physical_memory_halo2_reserve(void);
/* the range given back (K program_run's end) */
void physical_memory_halo2_release(void);
boolean physical_memory_halo2_reserved(void);

struct physical_memory_halo2_globals const *physical_memory_halo2_globals(void);

/* the bytes between the current stage's two fronts */
long physical_memory_halo2_available(void);
/* size bytes, whole pages, from the current stage's bottom or its top; NULL
if the stage has no room */
void *physical_memory_halo2_malloc_low(long size, unsigned long protect);
void *physical_memory_halo2_malloc_fixed(long size, unsigned long protect);
/* a stage begun within the current one, and the current one left (what it
took given back) */
boolean physical_memory_halo2_begin_nested_heap(void);
void physical_memory_halo2_end_nested_heap(void);

/* (ours) size bytes, whole pages, from the desktop's extension above the
Xbox's range (PHYSICAL_MEMORY_HALO2_EXTENSION_SIZE), for the current stage:
given back when that stage is left. NULL where there is no extension or no
room in it */
void *physical_memory_halo2_malloc_extension(long size, unsigned long protect);

#endif

#endif
