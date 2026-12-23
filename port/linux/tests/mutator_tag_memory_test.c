/*
MUTATOR_TAG_MEMORY_TEST.C

The room a mutator adds tags in (port/linux/game/mutator_tag_memory.c), which
must all lie inside the region it was given: in the game that region is the
free end of the tag cache, inside the Xbox window, so that every address in it
can be named by an Xbox address (the plan's risk 1).

What is checked: that nothing is ever given out past the end, that a huge size
cannot wrap past it, that alignment is honoured, that the bytes come zeroed
(a field left as whatever the tag cache held would differ between machines),
and that a reset gives the room back.

Run by tools/test_mutators.py, which stands in for the few cseries types.
*/

#include "../game/mutator_tag_memory.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void check(int condition, const char *what)
{
	if (!condition)
	{
		printf("not ok: %s\n", what);
		failures++;
	}
}

/* a region standing in for the free end of the tag cache */
static byte region[4096];

static void test_allocations_stay_inside(void)
{
	void *first, *second;

	mutator_tag_memory_open(region, sizeof(region));
	check(mutator_tag_memory_free() == sizeof(region), "all of it is free to begin with");
	first = mutator_tag_memory_allocate(100, 4);
	check(first != NULL, "room is given out");
	check((byte *)first >= region && (byte *)first + 100 <= region + sizeof(region),
		"it lies inside the region");
	check(mutator_tag_memory_holds(first), "it is known as its own");
	check(!mutator_tag_memory_holds(region + sizeof(region) - 1), "the far end is not given out yet");
	second = mutator_tag_memory_allocate(100, 4);
	check(second != NULL && second != first, "more room is given out, and not the same");
	check((byte *)second >= (byte *)first + 100, "the second does not overlap the first");
	check(mutator_tag_memory_used() >= 200, "both are counted");
}

static void test_alignment(void)
{
	unsigned long alignment;

	for (alignment = 1; alignment <= 64; alignment *= 2)
	{
		void *address;

		mutator_tag_memory_open(region, sizeof(region));
		/* one odd byte first, so the next must be padded */
		check(mutator_tag_memory_allocate(1, 1) != NULL, "a byte is given out");
		address = mutator_tag_memory_allocate(8, alignment);
		check(address != NULL, "aligned room is given out");
		check(((byte *)address - region) % (long)alignment == 0, "it is aligned against the base");
	}
	/* an alignment that is not a power of two, or larger than a tag needs */
	mutator_tag_memory_open(region, sizeof(region));
	check(mutator_tag_memory_allocate(8, 3) == NULL, "an alignment that is not a power of two is refused");
	check(mutator_tag_memory_allocate(8, 128) == NULL, "an alignment larger than a tag's is refused");
}

static void test_the_end_is_never_passed(void)
{
	mutator_tag_memory_open(region, sizeof(region));
	check(mutator_tag_memory_allocate(sizeof(region) + 1, 1) == NULL, "more than the region is refused");
	check(mutator_tag_memory_allocate(sizeof(region), 1) != NULL, "the whole region is given out");
	check(mutator_tag_memory_free() == 0, "none is left");
	check(mutator_tag_memory_allocate(1, 1) == NULL, "nothing more is given out");
	/* a size that would wrap if it were added to the used bytes */
	mutator_tag_memory_open(region, sizeof(region));
	check(mutator_tag_memory_allocate((unsigned long)-1, 1) == NULL, "a size that would wrap is refused");
	check(mutator_tag_memory_allocate((unsigned long)-8, 8) == NULL, "an aligned size that would wrap is refused");
	check(mutator_tag_memory_used() == 0, "none of those counted");
}

static void test_bytes_come_zeroed(void)
{
	byte *address;
	unsigned long index;

	memset(region, 0xCD, sizeof(region));
	mutator_tag_memory_open(region, sizeof(region));
	address = (byte *)mutator_tag_memory_allocate(64, 4);
	check(address != NULL, "room is given out");
	for (index = 0; index < 64; index++)
		if (address[index])
		{
			check(0, "every byte comes zeroed");
			break;
		}
}

static void test_reset_and_close(void)
{
	mutator_tag_memory_open(region, sizeof(region));
	check(mutator_tag_memory_allocate(128, 4) != NULL, "room is given out");
	mutator_tag_memory_reset();
	check(mutator_tag_memory_used() == 0, "a reset gives it back");
	check(mutator_tag_memory_free() == sizeof(region), "all of it is free again");
	/* no room at all: a console that shares its tag cache */
	mutator_tag_memory_close();
	check(mutator_tag_memory_allocate(1, 1) == NULL, "with no region, nothing is given out");
	check(mutator_tag_memory_free() == 0, "and none is free");
	check(!mutator_tag_memory_holds(region), "and it holds nothing");
	mutator_tag_memory_open(NULL, 4096);
	check(mutator_tag_memory_allocate(1, 1) == NULL, "a region of NULL gives nothing out");
}

int main(void)
{
	test_allocations_stay_inside();
	test_alignment();
	test_the_end_is_never_passed();
	test_bytes_come_zeroed();
	test_reset_and_close();
	if (failures)
	{
		printf("%d checks failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
