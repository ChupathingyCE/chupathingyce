/* Provenance (birchwood-h2 round 10): see h2_tag_window.c. */

/*
H2_TAG_WINDOW.H

port: the tag window (Halo 2 mode's 32-bit build with libh2d, HALO_H2_DECOMP):
an MCC Halo 2 map's tag data, and its shared map's tags, at their own 32-bit
addresses in this process, read only, for the decompilation's code
(h2d_api.h), which reads tags through the raw 32-bit pointers in them. MCC's
maps as they are: no relocation, no conversion, nothing written to disk.

Every index entry is checked (its address and size inside the map's tag data,
its index its handle's); a map whose tags cannot be placed at their own
addresses (below the lowest address this system maps - the globals of
00a_introduction, 01a_tutorial and mainmenu -, above the executable's, or on
memory already in use) is refused, and why given, the window left closed.
*/

#ifndef __H2_TAG_WINDOW_H
#define __H2_TAG_WINDOW_H

#if defined(HALO_H2_DECOMP)

struct h2_cache;

struct h2_tag_window_stats
{
	long tags;                  /* the index's tags */
	long placed;                /* those in the window */
	long absent;                /* listed with no data here (a shared map not open) */
	unsigned long bytes;        /* the window's bytes mapped */
	unsigned long lowest, highest;
	unsigned long milliseconds;
};

/* the map's tags in the window (another map's, if one was open, closed
first) and given to libh2d (h2d_attach); FALSE and why if not */
boolean h2_tag_window_open(
	struct h2_cache *cache,
	struct h2_tag_window_stats *stats,
	char *why,
	long why_size);
void h2_tag_window_close(void);
boolean h2_tag_window_is_open(void);

/* the window's address of a tag's data (NONE tag or none there: 0) */
unsigned long h2_tag_window_tag_address(
	long tag_index);

#endif

#endif
