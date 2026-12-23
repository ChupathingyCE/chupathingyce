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

static void test_number_edit_reads(void)
{
	unsigned char bytes[256];
	long size = edit_make(bytes, _mutator_tag_edit_number, "weapon", "weapons\\pistol\\pistol",
		"zoom_level_count", "", 3.f, NULL, 0);
	int kind = -1;
	const char *group = NULL, *tag = NULL, *path = NULL, *text = NULL;
	float number = 0.f;
	long elements = -1;
	char reason[160];

	check(mutators_tag_edit_read(bytes, size, &kind, &group, &tag, &path, &text, &number, &elements),
		"a value's edit is read");
	check(kind == _mutator_tag_edit_number, "its kind is a value's");
	check(group && !strcmp(group, "weapon"), "its group is read");
	check(tag && !strcmp(tag, "weapons\\pistol\\pistol"), "its tag is read");
	check(path && !strcmp(path, "zoom_level_count"), "its field is read");
	check(text && !text[0], "its text is empty");
	check(number == 3.f, "its number is read");
	check(elements == 0, "it copies no elements");
	check(mutators_tag_edit_check(bytes, size, reason, sizeof(reason)), "this build makes it");
}

static void test_text_and_copy_edits_are_made(void)
{
	unsigned char bytes[256];
	short elements[2] = { 1, 2 };
	long size;
	char reason[160];

	size = edit_make(bytes, _mutator_tag_edit_text, "weapon", "weapons\\pistol\\pistol", "triggers.0.firing_effect",
		"weapons\\pistol\\effects\\fire", 0.f, NULL, 0);
	check(mutators_tag_edit_check(bytes, size, reason, sizeof(reason)), "a name's edit is made");
	size = edit_make(bytes, _mutator_tag_edit_copy, "weapon_hud_interface", "weapons\\assault rifle\\assault rifle",
		"crosshairs", "weapons\\pistol\\pistol", 0.f, elements, 2);
	check(mutators_tag_edit_check(bytes, size, reason, sizeof(reason)), "a block's copy is made");
}

/* the kinds the later phases add: refused now, and the line says which */
static void test_unplayed_kinds_are_refused(void)
{
	unsigned char bytes[256];
	long size = edit_make(bytes, _mutator_tag_edit_pose, "biped", "", "head", "", 2.5f, NULL, 0);
	char reason[160];

	check(!mutators_tag_edit_check(bytes, size, reason, sizeof(reason)), "a pose is refused");
	check(strstr(reason, "pose") != NULL, "the line says it is a pose");
	check(strstr(reason, "yet") != NULL, "the line says it is not played yet");
	size = edit_make(bytes, _mutator_tag_edit_death, "biped", "", "", "vanish", 0.f, NULL, 0);
	check(!mutators_tag_edit_check(bytes, size, reason, sizeof(reason)), "a death is refused");
	size = edit_make(bytes, _mutator_tag_edit_explosion, "decal", "effects\\decal", "", "", 0.f, NULL, 0);
	check(!mutators_tag_edit_check(bytes, size, reason, sizeof(reason)), "an explosion's decal is refused");
}

/* bytes that are not an edit: never read past, always refused */
static void test_malformed_edits_are_refused(void)
{
	unsigned char bytes[256];
	long size = edit_make(bytes, _mutator_tag_edit_number, "weapon", "tag", "field", "", 1.f, NULL, 0);
	char reason[160];
	long cut;

	check(!mutators_tag_edit_check(NULL, size, reason, sizeof(reason)), "no bytes are refused");
	check(!mutators_tag_edit_check(bytes, 0, reason, sizeof(reason)), "no size is refused");
	check(!mutators_tag_edit_check(bytes, 7, reason, sizeof(reason)), "fewer bytes than a header are refused");
	/* every cut of a good edit: a string not ended inside the bytes */
	for (cut = 8; cut < size; cut++)
		check(!mutators_tag_edit_check(bytes, cut, reason, sizeof(reason)),
			"an edit cut short is refused");
	/* a copy that says more elements than its bytes hold */
	bytes[1] = 4;
	check(!mutators_tag_edit_check(bytes, size, reason, sizeof(reason)),
		"an edit whose elements are not there is refused");
	bytes[1] = 0;
	/* a kind past the last */
	bytes[0] = (unsigned char)NUMBER_OF_MUTATOR_TAG_EDIT_KINDS;
	check(!mutators_tag_edit_check(bytes, size, reason, sizeof(reason)), "a kind past the last is refused");
	bytes[0] = 0xFF;
	check(!mutators_tag_edit_check(bytes, size, reason, sizeof(reason)), "a kind of 255 is refused");
	bytes[0] = _mutator_tag_edit_number;
	/* an edit that names no group */
	size = edit_make(bytes, _mutator_tag_edit_number, "", "tag", "field", "", 1.f, NULL, 0);
	check(!mutators_tag_edit_check(bytes, size, reason, sizeof(reason)), "an edit with no group is refused");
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
	test_unplayed_kinds_are_refused();
	test_malformed_edits_are_refused();
	test_every_key_is_refused();
	if (failures)
	{
		printf("%d checks failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
