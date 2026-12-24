/*
MUTATORS.C

The mutators a game plays (mutators.h): the checks that port_mutators.c makes
as it reads a mutator.toml, so that a mutator which this build cannot play is
refused with a line saying why rather than played in part.

Two checks, and they are of different things:

- mutators_key_check is of an effect built into the game. This build has
  none, so every key is refused. GulchCE has none either: effects were always
  meant to be the game's own code, named by a mutator, and no phase of the
  port adds any.
- mutators_tag_edit_check is of one tag edit's bytes. Here it checks that the
  bytes are an edit at all (that its strings are ended inside it, that its
  copy's elements are there) and that its kind is one this build makes. It
  does not yet check that the group is one the game edits, that the field is
  one it sets, or that the value is in the field's range: that needs the
  tags, and comes with mutator_tags.c and the map-load hooks. Until then a
  well-formed edit of a field that does not exist is accepted here and passed
  over, with a line in the log, when the map loads.

The bytes of an edit (port_mutators.c writes them):

	byte kind;              (_mutator_tag_edit_number, _text, _copy, _pose, _death or _explosion)
	byte element_count;     (a copy's elements, or 0 for all of them)
	byte append;            (a copy's: added after the block's own)
	byte unused;
	real number;            (little-endian)
	char group[], tag[], path[], text[];   (each ended by a 0)
	short elements[element_count];         (little-endian)
*/

#include "../../../linux/game/mutators.h"

#include <stdio.h>
#include <string.h>

#ifdef HALO_PORT_MUTATORS

/* ---------- constants */

/* an edit's bytes before its strings: its kind, its copy's elements and
whether they are appended, a byte unused, and its number */
#define MUTATOR_TAG_EDIT_HEADER_SIZE 8

/* ---------- private code */

/* a real, little-endian, as port_mutators.c writes it */
static float edit_number(const unsigned char *bytes)
{
	float value;
	const unsigned short order = 1;

	if (*(const unsigned char *)&order)
		memcpy(&value, bytes, 4);
	else
	{
		unsigned char swapped[4];
		int index;

		for (index = 0; index < 4; index++)
			swapped[index] = bytes[3 - index];
		memcpy(&value, swapped, 4);
	}
	return value;
}

/* ---------- public code */

int mutators_key_check(const char *key, double value, char *reason, unsigned long size)
{
	(void)value;
	if (reason && size)
		snprintf(reason, (size_t)size, "it sets %s, which this build has no effect for", key ? key : "an effect");
	return 0;
}

int mutators_tag_edit_read(const unsigned char *edit, long size, int *kind, const char **group,
	const char **tag, const char **path, const char **text, float *number, long *element_count)
{
	const char *strings[4];
	long at = MUTATOR_TAG_EDIT_HEADER_SIZE;
	long elements;
	int index;

	if (!edit || size < MUTATOR_TAG_EDIT_HEADER_SIZE)
		return 0;
	elements = edit[1];
	/* its four strings, each ended inside the bytes */
	for (index = 0; index < 4; index++)
	{
		long start = at;

		while (at < size && edit[at])
			at++;
		if (at >= size)
			return 0;
		strings[index] = (const char *)(edit + start);
		at++;
	}
	if (size - at != elements * 2)
		return 0;
	if (kind)
		*kind = edit[0];
	if (group)
		*group = strings[0];
	if (tag)
		*tag = strings[1];
	if (path)
		*path = strings[2];
	if (text)
		*text = strings[3];
	if (number)
		*number = edit_number(edit + 4);
	if (element_count)
		*element_count = elements;
	return 1;
}

int mutators_tag_edit_parts(const unsigned char *edit, long size, int *append, const unsigned char **elements,
	long *edit_size)
{
	long at = MUTATOR_TAG_EDIT_HEADER_SIZE;
	long element_count;
	int index;

	if (!edit || size < MUTATOR_TAG_EDIT_HEADER_SIZE)
		return 0;
	element_count = edit[1];
	/* past its four strings, each ended inside the bytes */
	for (index = 0; index < 4; index++)
	{
		while (at < size && edit[at])
			at++;
		if (at >= size)
			return 0;
		at++;
	}
	if (size - at < element_count * 2)
		return 0;
	if (append)
		*append = edit[2] != 0;
	if (elements)
		*elements = edit + at;
	if (edit_size)
		*edit_size = at + element_count * 2;
	return 1;
}

#endif
