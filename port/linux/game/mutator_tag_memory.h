/*
MUTATOR_TAG_MEMORY.H

Room for the tags a mutator adds (mutator_tag_memory.c): the elements a block
copy makes, and later an add-on's tags and the stock tags brought in for a
Custom Edition map.

Why this exists (the plan's risk 1): in the LP64 builds a tag's pointer
fields are XPTR, 32-bit Xbox addresses, which xbox_pointer turns into host
pointers against xbox_address_space_base. Memory from malloc is outside that
window, so a host pointer written into a tag's block, data or reference
address cannot be expressed as an Xbox address at all: xbox_address would
abort on it. GulchCE gets an add-on's tags from malloc and writes host
pointers, which works only because it has no 64-bit build.

So anything a mutator adds to the tags must live inside the Xbox window. The
free end of the tag cache is inside it by construction: the map's tags are
loaded at its base and a map rarely fills the region.
*/

#ifndef MUTATOR_TAG_MEMORY_H
#define MUTATOR_TAG_MEMORY_H

#include "cseries.h"

/* the room a mutator may add tags in: from `base` (the first byte past the
map's tags) for `size` bytes (to the end of the tag cache region). Both must
be inside the Xbox window. Any room given out before is forgotten */
void mutator_tag_memory_open(void *base, unsigned long size);
/* no room at all: a build or a map with none (a console sharing its tag
cache), so that every allocation fails rather than writing somewhere wrong */
void mutator_tag_memory_close(void);
/* `size` bytes aligned to `alignment` (a power of two), inside the Xbox
window: NULL where there is not that much room left. The bytes are zeroed, as
a tag's are */
void *mutator_tag_memory_allocate(unsigned long size, unsigned long alignment);
/* every allocation forgotten (the map's tags going, or a new game's edits) */
void mutator_tag_memory_reset(void);

unsigned long mutator_tag_memory_used(void);
unsigned long mutator_tag_memory_free(void);
/* whether a pointer is room this gave out: what the tests check, and what
says whether a block's address belongs to a mutator or to the map */
boolean mutator_tag_memory_holds(void const *pointer);

#endif
