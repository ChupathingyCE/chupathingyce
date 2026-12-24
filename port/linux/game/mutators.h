/*
MUTATORS.H

The mutators a game plays (mutators.c): their tag edits, the same on every
machine of a network game. The mutators' files are
port/linux/src/port_mutators.c's.
*/

#ifndef MUTATORS_H
#define MUTATORS_H

/* ---------- constants */

/* a key, ended (port_mutators.h's PORT_MUTATOR_KEY_LENGTH) */
#define MUTATOR_KEY_LENGTH 32
/* the most keys a game plays */
#define MAXIMUM_MUTATOR_KEYS 32
/* the most bytes of tag edits a game plays, all its mutators'
(mutator_tags.c says what the bytes are) */
#define MAXIMUM_MUTATOR_TAG_EDIT_BYTES 32768

/* a tag edit's kind of value */
enum
{
	_mutator_tag_edit_number,
	/* a tag's name, an enum's, or flags' separated by commas */
	_mutator_tag_edit_text,
	/* elements of a block copied from another tag's */
	_mutator_tag_edit_copy,
	/* a node of objects scaled and moved (object_pose.c) */
	_mutator_tag_edit_pose,
	/* what a unit of a group does as it dies (object_death.c) */
	_mutator_tag_edit_death,
	/* the decal every explosion leaves (explosion_decals.c) */
	_mutator_tag_edit_explosion,
	NUMBER_OF_MUTATOR_TAG_EDIT_KINDS
};

/* ---------- prototypes/MUTATORS.C */

/* (port_mutators.c) whether a mutator.toml's effect's key and value are this
build's: none is, the game having no effects built in; why not into reason */
int mutators_key_check(const char *key, double value, char *reason, unsigned long size);
/* (port_mutators.c) whether one edit's bytes are an edit this build makes:
that they are an edit at all, and of a kind this build plays. Whether its
group is one the game edits, its field one it sets and its value in range is
mutator_tags.c's to say, which comes with the map-load hooks */
int mutators_tag_edit_check(const unsigned char *edit, long size, char *reason, unsigned long reason_size);
/* the fields of one edit's bytes, read: 0 where they are not an edit */
int mutators_tag_edit_read(const unsigned char *edit, long size, int *kind, const char **group,
	const char **tag, const char **path, const char **text, float *number, long *element_count);
/* the rest of one edit: whether a copy's elements are appended, and where its
elements are (element_count little-endian shorts, from mutators_tag_edit_read),
and the edit's whole size, so that a reader can step to the next. 0 where the
bytes are not an edit. Kept apart so a caller never works these out from the
strings' lengths itself */
int mutators_tag_edit_parts(const unsigned char *edit, long size, int *append, const unsigned char **elements,
	long *edit_size);

#endif
