#ifdef HALO_XBOX_UWP
/*
Xbox One UWP write tracking using explicit user-space write notifications
(HALO_CONSOLE_NO_WRITE_WATCH) with a 2-level L1-resident chunk summary
(256 KB per chunk = 16 KB total) so checking static textures/VBs/IBs skips
unmodified chunks in one L1 load without touching the 1 MB page array.
*/
#include <windows.h>

#define PLATFORM_CONTIGUOUS_BASE 0x80000000UL
#define PLATFORM_CONTIGUOUS_SIZE 0x40000000UL
#define WATCH_PAGE_SIZE 0x1000UL
#define WATCH_PAGE_COUNT (PLATFORM_CONTIGUOUS_SIZE / WATCH_PAGE_SIZE)
#define WATCH_CHUNK_SHIFT 6
#define WATCH_CHUNK_PAGES (1UL << WATCH_CHUNK_SHIFT)
#define WATCH_CHUNK_COUNT (WATCH_PAGE_COUNT >> WATCH_CHUNK_SHIFT)

#include "../../../source/cseries/xbox_address.h"

static LONG page_generation[WATCH_PAGE_COUNT];
static LONG chunk_generation[WATCH_CHUNK_COUNT];
static volatile LONG current_generation = 1;

static BOOL in_window(unsigned long address)
{
	return address >= PLATFORM_CONTIGUOUS_BASE && address - PLATFORM_CONTIGUOUS_BASE < PLATFORM_CONTIGUOUS_SIZE;
}

static unsigned long page_index(unsigned long address)
{
	return (address - PLATFORM_CONTIGUOUS_BASE) / WATCH_PAGE_SIZE;
}

static BOOL clip_to_window(const void *address, unsigned long size, unsigned long *first_out, unsigned long *last_out)
{
	unsigned long long ptr = (unsigned long long)(ULONG_PTR)address;
	unsigned long long begin, end;
	const unsigned long long window_begin = PLATFORM_CONTIGUOUS_BASE;
	const unsigned long long window_end = window_begin + PLATFORM_CONTIGUOUS_SIZE;

	if (!size || ptr < XBOX_ADDRESS_SPACE_BASE)
		return FALSE;
	begin = ptr - XBOX_ADDRESS_SPACE_BASE;
	if (begin >= XBOX_ADDRESS_SPACE_SIZE)
		return FALSE;
	end = begin + size;
	if (end <= window_begin || begin >= window_end)
		return FALSE;
	if (begin < window_begin)
		begin = window_begin;
	if (end > window_end)
		end = window_end;
	*first_out = page_index((unsigned long)begin);
	*last_out = page_index((unsigned long)(end - 1));
	if (*last_out >= WATCH_PAGE_COUNT)
		*last_out = WATCH_PAGE_COUNT - 1;
	return TRUE;
}

void memory_watch_begin_frame(void)
{
}

void memory_watch_initialize(void)
{
}

void memory_watch_protect(unsigned long address, unsigned long size)
{
	(void)address; (void)size;
}

unsigned long memory_watch_serial(void)
{
	return (unsigned long)current_generation;
}

unsigned long memory_watch_generation_since(unsigned long address, unsigned long size, unsigned long known)
{
	unsigned long first, last, first_chunk, last_chunk, chunk, newest = known;

	if (!size || !in_window(address))
		return newest;
	first = page_index(address);
	if (size > PLATFORM_CONTIGUOUS_SIZE - (address - PLATFORM_CONTIGUOUS_BASE))
		size = PLATFORM_CONTIGUOUS_SIZE - (address - PLATFORM_CONTIGUOUS_BASE);
	last = page_index(address + size - 1);
	if (last >= WATCH_PAGE_COUNT)
		last = WATCH_PAGE_COUNT - 1;
	first_chunk = first >> WATCH_CHUNK_SHIFT;
	last_chunk = last >> WATCH_CHUNK_SHIFT;
	for (chunk = first_chunk; chunk <= last_chunk; chunk++)
	{
		unsigned long cgen = (unsigned long)chunk_generation[chunk];
		unsigned long p, p_end;

		if (cgen <= newest)
			continue;
		p = chunk == first_chunk ? first : (chunk << WATCH_CHUNK_SHIFT);
		p_end = chunk == last_chunk ? last : ((chunk << WATCH_CHUNK_SHIFT) + WATCH_CHUNK_PAGES - 1);
		for (; p <= p_end; p++)
		{
			unsigned long g = (unsigned long)page_generation[p];
			if (g > newest)
			{
				newest = g;
				if (newest >= cgen)
					break;
			}
		}
	}
	return newest;
}

unsigned long memory_watch_generation(unsigned long address, unsigned long size)
{
	return memory_watch_generation_since(address, size, 0);
}

void memory_watch_prepare_write(void *address, unsigned long size)
{
	unsigned long first, last, page, first_chunk, last_chunk, chunk;
	LONG gen;

	if (!clip_to_window(address, size, &first, &last))
		return;
	gen = InterlockedIncrement(&current_generation);
	for (page = first; page <= last; page++)
		page_generation[page] = gen;
	first_chunk = first >> WATCH_CHUNK_SHIFT;
	last_chunk = last >> WATCH_CHUNK_SHIFT;
	for (chunk = first_chunk; chunk <= last_chunk; chunk++)
	{
		if (gen > chunk_generation[chunk])
			chunk_generation[chunk] = gen;
	}
}

void memory_watch_forget(void *address, unsigned long size)
{
	memory_watch_prepare_write(address, size);
}
#else
/*
WIN32_MEMORY_WATCH.C

Write tracking for guest memory that the renderer caches: the Windows version
of port/linux/src/memory_watch.c (see there for the design). The pages behind
a cached texture are made read-only; a vectored exception handler catches
the first write, records a new generation for the page and makes it
writable again.

In the 64-bit build (HALO_64BIT) the window is in the Xbox address space
(source/cseries/xbox_address.h): pages are named by Xbox address, as in
the 32-bit build, and host pointers are converted at the edges.
*/

#include <windows.h>

/* the Xbox memory window (port/linux/src/platform.h: the desktop builds');
with HALO_WINDOW_REBASE wherever port/linux/src/xbox_memory.c found room
for it, pages named by host address as there */
#ifdef HALO_WINDOW_REBASE
extern unsigned long platform_contiguous_base;
#define PLATFORM_CONTIGUOUS_BASE platform_contiguous_base
#else
#define PLATFORM_CONTIGUOUS_BASE 0x80000000UL
#endif
#if defined(HALO_64BIT) && !defined(HALO_SERVER)
#define PLATFORM_CONTIGUOUS_SIZE 0x40000000UL
#else
#define PLATFORM_CONTIGUOUS_SIZE 0x20000000UL
#endif

#define WATCH_PAGE_SIZE 0x1000UL
#define WATCH_PAGE_COUNT (PLATFORM_CONTIGUOUS_SIZE / WATCH_PAGE_SIZE)

#ifdef HALO_64BIT
#include "../../../source/cseries/xbox_address.h"

/* the Xbox address of a host pointer, or 0 (outside the window) for one
outside the Xbox address space */
static unsigned long watch_address(const void *pointer)
{
	unsigned long long offset = (unsigned long long)(ULONG_PTR)pointer - XBOX_ADDRESS_SPACE_BASE;

	return offset < XBOX_ADDRESS_SPACE_SIZE ? (unsigned long)offset : 0;
}
#define WATCH_ADDRESS(pointer) watch_address(pointer)
#define WATCH_POINTER(address) xbox_pointer(address)
#else
#define WATCH_ADDRESS(pointer) ((unsigned long)(pointer))
#define WATCH_POINTER(address) ((void *)(address))
#endif

void platform_log(const char *format, ...);

/* (each page: 0 not watched, 1 watched and read-only, 2 made writable by a
watched write. A fault on a page at 2 is a write another thread made as
this one was making the page writable, and is made again; one on a page at
0, freed memory or none of the watch's, is a crash) */
static volatile unsigned char page_protected[WATCH_PAGE_COUNT];
static volatile LONG page_generation[WATCH_PAGE_COUNT];
static volatile LONG current_generation = 1;
static BOOL watch_active = FALSE;

static BOOL in_window(unsigned long address)
{
	return address >= PLATFORM_CONTIGUOUS_BASE && address - PLATFORM_CONTIGUOUS_BASE < PLATFORM_CONTIGUOUS_SIZE;
}

static unsigned long page_index(unsigned long address)
{
	return (address - PLATFORM_CONTIGUOUS_BASE) / WATCH_PAGE_SIZE;
}

static void mark_written(unsigned long page)
{
	DWORD previous;

	page_generation[page] = InterlockedIncrement(&current_generation);
	page_protected[page] = 2;
	VirtualProtect(WATCH_POINTER(PLATFORM_CONTIGUOUS_BASE + page * WATCH_PAGE_SIZE), WATCH_PAGE_SIZE,
		PAGE_READWRITE, &previous);
}

static LONG CALLBACK watch_handler(EXCEPTION_POINTERS *exception)
{
	EXCEPTION_RECORD *record = exception->ExceptionRecord;

	if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2 &&
		record->ExceptionInformation[0] == 1 /* a write */)
	{
		unsigned long address = WATCH_ADDRESS((void *)record->ExceptionInformation[1]);

		if (in_window(address) && page_protected[page_index(address)] == 1)
		{
			mark_written(page_index(address));
			return EXCEPTION_CONTINUE_EXECUTION;
		}
		if (in_window(address) && page_protected[page_index(address)] == 2)
			return EXCEPTION_CONTINUE_EXECUTION;
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

void memory_watch_initialize(void)
{
	if (watch_active)
		return;
	if (AddVectoredExceptionHandler(1, watch_handler))
		watch_active = TRUE;
}

void memory_watch_protect(unsigned long address, unsigned long size)
{
	unsigned long first, last, page;

	if (!watch_active || !size || !in_window(address))
		return;
	first = page_index(address);
	/* (clamped before the sum, which could wrap) */
	if (size > PLATFORM_CONTIGUOUS_SIZE - (address - PLATFORM_CONTIGUOUS_BASE))
		size = PLATFORM_CONTIGUOUS_SIZE - (address - PLATFORM_CONTIGUOUS_BASE);
	last = page_index(address + size - 1);
	for (page = first; page <= last; page++)
	{
		if (page_protected[page] != 1)
		{
			unsigned long begin = page, retry;
			DWORD previous;

			/* A texture spans hundreds of adjacent pages: one protection
			change for the run, not a kernel call (and TLB flush) a page,
			which stuttered the first time a texture or effect was drawn.
			The pages are marked first, so a write meanwhile is caught.
			Pages of separate reservations cannot change together; then
			one page at a time, as before. Based on work by chester
			(GulchCE). */
			while (page <= last && page_protected[page] != 1)
				page_protected[page++] = 1;
			if (!VirtualProtect(WATCH_POINTER(PLATFORM_CONTIGUOUS_BASE + begin * WATCH_PAGE_SIZE),
				(page - begin) * WATCH_PAGE_SIZE, PAGE_READONLY, &previous))
			{
				for (retry = begin; retry < page; retry++)
					VirtualProtect(WATCH_POINTER(PLATFORM_CONTIGUOUS_BASE + retry * WATCH_PAGE_SIZE),
						WATCH_PAGE_SIZE, PAGE_READONLY, &previous);
			}
			page--;
		}
	}
}

unsigned long memory_watch_serial(void)
{
	return (unsigned long)current_generation;
}

unsigned long memory_watch_generation(unsigned long address, unsigned long size)
{
	unsigned long first, last, page, newest = 0;

	if (!size || !in_window(address))
		return 0;
	first = page_index(address);
	last = page_index(address + size - 1);
	if (last >= WATCH_PAGE_COUNT)
		last = WATCH_PAGE_COUNT - 1;
	for (page = first; page <= last; page++)
	{
		if ((unsigned long)page_generation[page] > newest)
			newest = (unsigned long)page_generation[page];
	}
	return newest;
}

void memory_watch_prepare_write(void *address, unsigned long size)
{
	unsigned long start = WATCH_ADDRESS(address);
	unsigned long first, last, page;

	if (!watch_active || !size)
		return;
	if (start + size <= PLATFORM_CONTIGUOUS_BASE || start >= PLATFORM_CONTIGUOUS_BASE + PLATFORM_CONTIGUOUS_SIZE)
		return;
	if (start < PLATFORM_CONTIGUOUS_BASE)
		start = PLATFORM_CONTIGUOUS_BASE;
	first = page_index(start);
	last = page_index(WATCH_ADDRESS(address) + size - 1);
	if (last >= WATCH_PAGE_COUNT)
		last = WATCH_PAGE_COUNT - 1;
	for (page = first; page <= last; page++)
	{
		if (page_protected[page] == 1)
			mark_written(page);
	}
}

void memory_watch_forget(void *address, unsigned long size)
{
	unsigned long start = WATCH_ADDRESS(address);
	unsigned long first, last, page;

	if (!size || !in_window(start))
		return;
	first = page_index(start);
	last = page_index(start + size - 1);
	if (last >= WATCH_PAGE_COUNT)
		last = WATCH_PAGE_COUNT - 1;
	for (page = first; page <= last; page++)
	{
		page_protected[page] = 0;
		page_generation[page] = InterlockedIncrement(&current_generation);
	}
}

#endif
