/*
MUTATOR_TAG_MEMORY.C

Room for the tags a mutator adds (mutator_tag_memory.h), taken from the free
end of the tag cache so that every byte of it is inside the Xbox window and
can be named by an Xbox address (the plan's risk 1).

A bump allocator, and nothing more: a mutator's tags are made once as a game
starts and let go all at once when the map's tags go, so there is nothing to
free one at a time. Keeping it a bump also means a mutator can never fragment
the tag cache, and that the room it has taken is one subtraction.

Alignment is the caller's: a tag block's elements are aligned as their
structure is, which the schema knows and this does not.
*/

#include "cseries.h"
#include "cseries/errors.h"

#include "../../../linux/game/mutator_tag_memory.h"

#include <string.h>

#ifdef HALO_PORT_MUTATORS

/* ---------- globals */

static struct
{
	byte *base;
	unsigned long size;
	unsigned long used;
} mutator_tag_memory;

/* ---------- public code */

void mutator_tag_memory_open(void *base, unsigned long size)
{
	mutator_tag_memory.base = (byte *)base;
	mutator_tag_memory.size = base ? size : 0;
	mutator_tag_memory.used = 0;
}

void mutator_tag_memory_close(void)
{
	mutator_tag_memory.base = NULL;
	mutator_tag_memory.size = 0;
	mutator_tag_memory.used = 0;
}

void mutator_tag_memory_reset(void)
{
	mutator_tag_memory.used = 0;
}

void *mutator_tag_memory_allocate(unsigned long size, unsigned long alignment)
{
	unsigned long at;
	unsigned long padding;
	byte *address;

	if (!mutator_tag_memory.base || !size)
		return NULL;
	if (!alignment)
		alignment = 1;
	/* a power of two, and no larger than a tag's own alignment needs */
	if ((alignment & (alignment - 1)) || alignment > 64)
		return NULL;
	at = mutator_tag_memory.used;
	/* aligned against the base, which is where the tags are: the base is
	itself aligned by the tag cache */
	padding = (alignment - (at & (alignment - 1))) & (alignment - 1);
	if (padding > mutator_tag_memory.size - at)
		return NULL;
	at += padding;
	/* written so that a huge size cannot wrap past the end */
	if (size > mutator_tag_memory.size - at)
		return NULL;
	address = mutator_tag_memory.base + at;
	mutator_tag_memory.used = at + size;
	/* a tag's bytes are zeroed, and a block's new elements must be: a field
	left as whatever the tag cache held would differ between machines */
	memset(address, 0, (size_t)size);
	return address;
}

unsigned long mutator_tag_memory_used(void)
{
	return mutator_tag_memory.used;
}

unsigned long mutator_tag_memory_free(void)
{
	return mutator_tag_memory.base ? mutator_tag_memory.size - mutator_tag_memory.used : 0;
}

boolean mutator_tag_memory_holds(void const *pointer)
{
	byte const *address = (byte const *)pointer;

	return mutator_tag_memory.base && address >= mutator_tag_memory.base &&
		address < mutator_tag_memory.base + mutator_tag_memory.used;
}

#endif
