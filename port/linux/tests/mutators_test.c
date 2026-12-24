/*
MUTATORS_TEST.C

The mutators' checks (port/linux/game/mutators.c): that one tag edit's bytes
are read as port/linux/src/port_mutators.c writes them, that bytes which are
not an edit are refused rather than read past, and that a kind this build
does not play yet is refused with a line saying so.

The bytes of an edit (mutators.c's header says the same):

	byte kind, element_count, append, unused;
	real number;            (little-endian)
	char group[], tag[], path[], text[];   (each ended by a 0)
	short elements[element_count];         (little-endian)

Run by tools/test_mutators.py.
*/

#include "../game/mutators.h"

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

/* an edit's bytes made as port_mutators.c makes them */
static long edit_make(unsigned char *bytes, int kind, const char *group, const char *tag, const char *path,
	const char *text, float number, const short *elements, long element_count)
{
	long at = 8;
	long index;

	memset(bytes, 0, 8);
	bytes[0] = (unsigned char)kind;
	bytes[1] = (unsigned char)element_count;
	memcpy(bytes + 4, &number, 4);
	memcpy(bytes + at, group, strlen(group) + 1);
	at += (long)strlen(group) + 1;
	memcpy(bytes + at, tag, strlen(tag) + 1);
	at += (long)strlen(tag) + 1;
	memcpy(bytes + at, path, strlen(path) + 1);
	at += (long)strlen(path) + 1;
	memcpy(bytes + at, text, strlen(text) + 1);
	at += (long)strlen(text) + 1;
	for (index = 0; index < element_count; index++)
	{
		bytes[at++] = (unsigned char)(elements[index] & 0xFF);
		bytes[at++] = (unsigned char)((elements[index] >> 8) & 0xFF);
	}
	return at;
}

/* whether the bytes are read as an edit at all (mutators_tag_edit_check,
which says whether the game makes it, is mutator_tags.c's and needs the
map's tags: it cannot be run on its own) */
static int edit_reads(const unsigned char *bytes, long size)
{
	return mutators_tag_edit_read(bytes, size, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
}

static void test_number_edit_reads(void)
{
	unsigned char bytes[256];
	long size = edit_make(bytes, _mutator_tag_edit_number, "weapon", "weapons\\pistol\\pistol",
		"zoom_level_count", "", 3.f, NULL, 0);
	int kind = -1;
	const char *group = NULL, *tag = NULL, *path = NULL, *text = NULL;
	float number = 0.f;
	long elements = -1;

	check(mutators_tag_edit_read(bytes, size, &kind, &group, &tag, &path, &text, &number, &elements),
		"a value's edit is read");
	check(kind == _mutator_tag_edit_number, "its kind is a value's");
	check(group && !strcmp(group, "weapon"), "its group is read");
	check(tag && !strcmp(tag, "weapons\\pistol\\pistol"), "its tag is read");
	check(path && !strcmp(path, "zoom_level_count"), "its field is read");
	check(text && !text[0], "its text is empty");
	check(number == 3.f, "its number is read");
	check(elements == 0, "it copies no elements");
	check(edit_reads(bytes, size), "it reads as an edit");
}

static void test_text_and_copy_edits_are_made(void)
{
	unsigned char bytes[256];
	short elements[2] = { 1, 2 };
	long size;
	int kind = -1;
	long read_elements = -1;

	size = edit_make(bytes, _mutator_tag_edit_text, "weapon", "weapons\\pistol\\pistol", "triggers.0.firing_effect",
		"weapons\\pistol\\effects\\fire", 0.f, NULL, 0);
	check(edit_reads(bytes, size), "a name's edit reads");
	size = edit_make(bytes, _mutator_tag_edit_copy, "weapon_hud_interface", "weapons\\assault rifle\\assault rifle",
		"crosshairs", "weapons\\pistol\\pistol", 0.f, elements, 2);
	check(mutators_tag_edit_read(bytes, size, &kind, NULL, NULL, NULL, NULL, NULL, &read_elements),
		"a block's copy reads");
	check(kind == _mutator_tag_edit_copy, "its kind is a copy's");
	check(read_elements == 2, "its two elements are read");
}

/* the kinds the later phases add still read: whether the game makes them is
mutator_tags.c's to say */
static void test_unplayed_kinds_still_read(void)
{
	unsigned char bytes[256];
	long size = edit_make(bytes, _mutator_tag_edit_pose, "biped", "", "head", "", 2.5f, NULL, 0);
	int kind = -1;
	float number = 0.f;

	check(mutators_tag_edit_read(bytes, size, &kind, NULL, NULL, NULL, NULL, &number, NULL), "a pose reads");
	check(kind == _mutator_tag_edit_pose, "its kind is a pose's");
	check(number == 2.5f, "its scale is read");
	size = edit_make(bytes, _mutator_tag_edit_death, "biped", "", "", "vanish", 0.f, NULL, 0);
	check(edit_reads(bytes, size), "a death reads");
	size = edit_make(bytes, _mutator_tag_edit_explosion, "decal", "effects\\decal", "", "", 0.f, NULL, 0);
	check(edit_reads(bytes, size), "an explosion's decal reads");
}

/* bytes that are not an edit: never read past, always refused */
static void test_malformed_edits_are_refused(void)
{
	unsigned char bytes[256];
	long size = edit_make(bytes, _mutator_tag_edit_number, "weapon", "tag", "field", "", 1.f, NULL, 0);
	long cut;

	check(!edit_reads(NULL, size), "no bytes are refused");
	check(!edit_reads(bytes, 0), "no size is refused");
	check(!edit_reads(bytes, 7), "fewer bytes than a header are refused");
	/* every cut of a good edit: a string not ended inside the bytes, or the
	copy's elements not all there */
	for (cut = 8; cut < size; cut++)
		check(!edit_reads(bytes, cut), "an edit cut short is refused");
	/* a copy that says more elements than its bytes hold */
	bytes[1] = 4;
	check(!edit_reads(bytes, size), "an edit whose elements are not there is refused");
	bytes[1] = 0;
	check(edit_reads(bytes, size), "the good edit still reads");
}

/* a mutator's edits come as one buffer of many, back to back. The reader
takes exactly one edit, so a caller must step through with
mutators_tag_edit_parts: handing the reader the rest of the buffer made
every mutator of more than one edit fail its first read and play nothing */
static void test_many_edits_are_walked(void)
{
	unsigned char buffer[1024];
	short elements[2] = { 1, 2 };
	long sizes[3];
	long total = 0;
	long at = 0;
	int count = 0;
	int append = -1;
	const unsigned char *element_bytes = NULL;
	long edit_size = 0;

	sizes[0] = edit_make(buffer + total, _mutator_tag_edit_number, "weapon", "a", "zoom_level_count", "",
		1.f, NULL, 0);
	total += sizes[0];
	sizes[1] = edit_make(buffer + total, _mutator_tag_edit_copy, "weapon_hud_interface", "b", "crosshairs",
		"weapons\\pistol\\pistol", 0.f, elements, 2);
	/* (a copy that appends) */
	buffer[total + 2] = 1;
	total += sizes[1];
	sizes[2] = edit_make(buffer + total, _mutator_tag_edit_text, "projectile", "c",
		"material_responses.stone.potential_response", "reflect", 0.f, NULL, 0);
	total += sizes[2];

	/* the reader refuses the whole buffer: it is more than one edit */
	check(!edit_reads(buffer, total), "the reader takes one edit, not a buffer of several");
	while (at < total)
	{
		check(mutators_tag_edit_parts(buffer + at, total - at, &append, &element_bytes, &edit_size),
			"each edit's parts are found with more edits after it");
		if (count < 3)
			check(edit_size == sizes[count], "each edit's size is its own");
		check(edit_reads(buffer + at, edit_size), "each edit reads when handed exactly its size");
		if (count == 1)
		{
			check(append == 1, "the copy's append is read");
			check(element_bytes && element_bytes[0] == 1 && element_bytes[2] == 2,
				"the copy's elements are where they are");
		}
		if (edit_size <= 0)
			break;
		at += edit_size;
		count++;
	}
	check(count == 3, "three edits are walked");
	check(at == total, "the walk ends exactly at the end");
	/* a buffer cut inside its last edit is refused, not read past */
	check(!mutators_tag_edit_parts(buffer + sizes[0] + sizes[1], sizes[2] - 1, NULL, NULL, NULL),
		"an edit cut short is refused");
}

/* the game has no effects built in, so every key is refused and said */
static void test_every_key_is_refused(void)
{
	char reason[160];

	check(!mutators_key_check("anything", 1., reason, sizeof(reason)), "a key is refused");
	check(reason[0] != 0, "the line says why");
	check(!mutators_key_check("gravity.scale", 0.5, reason, sizeof(reason)), "another key is refused");
}

int main(void)
{
	test_number_edit_reads();
	test_text_and_copy_edits_are_made();
	test_unplayed_kinds_still_read();
	test_malformed_edits_are_refused();
	test_many_edits_are_walked();
	test_every_key_is_refused();
	if (failures)
	{
		printf("%d checks failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
