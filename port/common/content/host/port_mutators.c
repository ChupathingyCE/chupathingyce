/*
PORT_MUTATORS.C

The mutators (port_mutators.h): the stock mutators, then the folders of the
data root's mutators folder in their names' alphabetical order, each with a
mutator.toml. The stock mutators are embedded in the game (mutator_files.h,
from port/assets/mutators); each scan writes them into the data root's
stock_mutators folder, in place of what is there, so that they can be read
and copied, and plays them as the game has them (as it does when they cannot
be written).

A mutator is only data: it names the values of tags it sets
(port/linux/game/mutator_tags.c), nodes of objects it poses, an add-on and a
script, and effects the game has built in. The game checks each tag edit
against the fields and groups it can set (mutators_tag_edit_check), and each
effect against those built in, of which it has none (mutators_key_check): a
mutator with one it does not have, a value out of its range, or a format this
build does not play cannot be played, and the Mods menu says why. So this
file reads every kind of mutator.toml the format has, and the game refuses
what it does not yet make: the phases of the port add the making, not the
reading.

mutator.toml (all but tags or effects may be left out):

	name = "Big head"             # what the menu shows (else its folder's name)
	id = "big_head"               # what game.mutators names it by (else its folder's name)
	version = "1.0"
	authors = ["...", "..."]      # or one string
	description = "..."
	format = 2                    # the mutators' format it is made for

	[[tags]]                      # a tag it edits
	group = "weapon"              # its group, by mutator_tags.c's name
	tag = 'weapons\pistol\pistol' # its name
	zoom_level_count = 1          # a field and its value (a number, or text)
	[tags.triggers.0]             # a block's element (by index, or name)
	rounds_between_tracers = 5
	crosshairs = { from = '...', elements = [1, 2], append = true }
	                              # a block's elements, copied from another tag's

	[[pose]]                      # a node of objects it scales and moves
	objects = "biped"             # a group of them, by object_pose.c's name
	tag = '...'                   # one tag of it (else all of them)
	node = "head"                 # a node of their models, or "head", a biped's
	scale = 2.5                   # (else 1)
	offset = [0, 0, -0.1]         # in its parent's frame, world units (else none)

	[[option]]                    # a percent the host sets (MUTATOR SETTINGS)
	id = "damage"
	name = "DAMAGE"
	minimum = 25
	maximum = 400
	step = 25
	default = 100

Each edit is kept as the bytes mutator_tags.c reads (its header says what
they are).

The mutators on are game.mutators's (their ids, separated by commas), which
the Mods menu's MUTATORS list turns on and off. A mutator whose id one found
before it has is played by another (mutator_add): the same mutator again
(its files' SHA-256 the same) is played once; another is played by its id
and its folder's name (big_head@my_big_head), or where its folder has that
one's name or that is taken too, its id and the start of its files' SHA-256
(big_head@3fa2c1). Its files are not changed, and it is played by that id
for as long as its folder and files are. Where two mutators that are on set
one parameter, the one found later sets it.

In a network game the host's are played on every machine: the host sends
its clients the tag edits of the mutators it plays (Delta Peer's MUTATORS,
mutator_tags.c), and they play those in place of their own.
*/

#include "../../../linux/src/platform.h"
#include "../../../linux/src/port_config.h"
#include "../../../linux/src/mutator_files.h"
#include "../../../linux/src/port_mutators.h"
#include "../../../linux/src/posix.h"
#include "tomlc17.h"

#include "../../../linux/game/content_sha256.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HALO_PORT_MUTATORS

/* ---------- constants */

/* the mutators' format this build plays. The phases of the port bump it as
they land, so that a mutator made for a later one is refused with a line
saying so rather than half played (2: tag edits; 3: an add-on and its
placements; 4: a weapon's; 5: a native HS script; 6: poses; 7: decals, "all"
elements, options and [death]).

6 now that poses are played. The formats under it that this build does not
play in full — an add-on's (3 and 4) and a script's (5) — are refused by
their own keys instead, with a line naming what is missing, which says more
than the format number would.

7 now that options, decals, every tag of a group (tag = '*', and a where),
and "all" elements are played. Its deaths and explosions are refused by their
own kinds until object_death.c and explosion_decals.c are in */
#define MUTATORS_FORMAT 7

#define MAXIMUM_MUTATORS 64
#define MAXIMUM_MUTATOR_FOLDER_LENGTH 64
/* an id, ended: its mutator.toml's, an @ and its folder's name */
#define MAXIMUM_MUTATOR_ID_LENGTH (2 * MAXIMUM_MUTATOR_FOLDER_LENGTH)
/* the hex digits of its files' SHA-256 that an id is given */
#define ID_DIGEST_DIGITS 6
/* the most effects and parameters one mutator sets */
#define MAXIMUM_KEYS_PER_MUTATOR 16
/* the largest mutator.toml read (a mutator is a few lines) */
#define MAXIMUM_MUTATOR_FILE_SIZE 65536
#define MAXIMUM_PATH_LENGTH 1024
#define MAXIMUM_REFUSAL_LENGTH 160
/* the most bytes of tag edits a game plays, and one mutator has
(mutators.h's MAXIMUM_MUTATOR_TAG_EDIT_BYTES) */
#define MAXIMUM_TAG_EDIT_BYTES 32768
/* a tag edit's group's, tag's, path's and text's most bytes, ended, and its
copy's most elements (mutator_tags.c's) */
#define TAG_EDIT_GROUP_LENGTH 32
#define TAG_EDIT_NAME_LENGTH 256
#define TAG_EDIT_PATH_LENGTH 64
#define TAG_EDIT_TEXT_LENGTH 256
#define MAXIMUM_TAG_EDIT_ELEMENTS 64
/* the most options one mutator has, the bytes of an option's id and name,
and the most of its tag edits' numbers they scale */
#define MAXIMUM_OPTIONS_PER_MUTATOR 4
#define OPTION_ID_LENGTH 32
#define OPTION_NAME_LENGTH 32
#define MAXIMUM_SCALED_EDITS_PER_MUTATOR 128

/* a tag edit's kind (mutators.h's) */
enum
{
	_tag_edit_number,
	_tag_edit_text,
	_tag_edit_copy,
	_tag_edit_pose,
	_tag_edit_death,
	_tag_edit_explosion,
};

/* ---------- structures */

/* an option ([[option]]): a percent the host sets in MUTATOR SETTINGS, which
scales the numbers of its mutator's tag edits that name it */
struct port_mutator_option
{
	char id[OPTION_ID_LENGTH];
	char name[OPTION_NAME_LENGTH];
	long minimum;
	long maximum;
	long step;
	long fallback;
};

/* a tag edit's number scaled by an option: where its number is in the
mutator's tag edits' bytes, the option, and the number at 100% */
struct port_mutator_scaled_edit
{
	long offset;
	short option;
	double number;
};

struct port_mutator
{
	char folder[MAXIMUM_MUTATOR_FOLDER_LENGTH];
	/* what game.mutators names it by, and its mutator.toml's id (else its
	folder's name), which differ where another mutator has that */
	char id[MAXIMUM_MUTATOR_ID_LENGTH];
	char given_id[MAXIMUM_MUTATOR_FOLDER_LENGTH];
	/* the mutator found before it with its given_id, whose id it was not
	played by, else empty */
	char taken_by[MAXIMUM_MUTATOR_FOLDER_LENGTH + 32];
	char name[128];
	char version[32];
	char authors[128];
	char description[256];
	/* whether it is a stock mutator (mutator_files.h's) */
	int stock;
	int on;
	/* why it cannot be played, or empty */
	char refusal[MAXIMUM_REFUSAL_LENGTH];
	long key_count;
	char keys[MAXIMUM_KEYS_PER_MUTATOR][PORT_MUTATOR_KEY_LENGTH];
	double values[MAXIMUM_KEYS_PER_MUTATOR];
	/* its tag edits' bytes (allocated), how many bytes and edits, and how
	many tags they are of */
	unsigned char *tag_edits;
	long tag_edit_size;
	long tag_edit_count;
	long tag_count;
	/* of its edits, how many are poses */
	long pose_count;
	/* its options, and its tag edits' numbers they scale */
	long option_count;
	struct port_mutator_option options[MAXIMUM_OPTIONS_PER_MUTATOR];
	long scaled_edit_count;
	struct port_mutator_scaled_edit scaled_edits[MAXIMUM_SCALED_EDITS_PER_MUTATOR];
	/* its mutator.toml's SHA-256, made once */
	unsigned char toml_digest[CONTENT_SHA256_SIZE];
	int toml_digest_made;
};

/* ---------- globals */

/* what the stock_mutators folder's README.txt says */
static const char stock_mutators_readme[] =
	"The stock mutators, as this build of the game has them.\n"
	"\n"
	"The game writes these folders again each time it starts, in place of what\n"
	"is here, and plays them as it has them: a change made here is lost, and a\n"
	"folder added here is not read. To make a mutator of your own, copy one of\n"
	"these folders into the mutators folder beside this one, and change it. It\n"
	"is played by an id of its own: the id in its mutator.toml, else, while a\n"
	"stock mutator has that, the id and its folder's name (big_head@my_head).\n";

static struct
{
	struct port_mutator mutators[MAXIMUM_MUTATORS];
	long count;
	unsigned long scans;
	/* whether the stock mutators' writing failing has been logged */
	int stock_unwritten_logged;
} port_mutators;

/* ---------- prototypes/POSIX_FILES.C */

int posix_make_directory(const char *path);

/* ---------- prototypes/MUTATORS.C (port/linux/game/mutators.h's) */

int mutators_key_check(const char *key, double value, char *reason, unsigned long size);
int mutators_tag_edit_check(const unsigned char *edit, long size, char *reason, unsigned long reason_size);

/* ---------- private code */

static char lower(char character)
{
	return character >= 'A' && character <= 'Z' ? (char)(character - 'A' + 'a') : character;
}

static int names_compare(const char *first, const char *second)
{
	for (; *first && *second; first++, second++)
	{
		char one = lower(*first), two = lower(*second);

		if (one != two)
			return one < two ? -1 : 1;
	}
	return *first ? 1 : (*second ? -1 : 0);
}

/* text into destination, ended, with its lines' ends made spaces where more
than one line is not wanted */
static void text_copy(char *destination, size_t size, const char *source, int lines)
{
	char *text;

	if (!size)
		return;
	if (!source)
	{
		destination[0] = 0;
		return;
	}
	strncpy(destination, source, size - 1);
	destination[size - 1] = 0;
	if (lines)
		return;
	for (text = destination; *text; text++)
		if (*text == '\n' || *text == '\r' || *text == '\t')
			*text = ' ';
}

/* whether an id is one game.mutators can name: lowercase letters, digits and
underscores, so that a comma or a space never splits one */
static int id_valid(const char *id)
{
	if (!id[0])
		return 0;
	for (; *id; id++)
		if (!((*id >= 'a' && *id <= 'z') || (*id >= '0' && *id <= '9') || *id == '_'))
			return 0;
	return 1;
}

/* the first reason a mutator cannot be played, kept and logged */
static void refuse(struct port_mutator *mutator, const char *path, const char *reason)
{
	if (!mutator->refusal[0])
	{
		text_copy(mutator->refusal, sizeof(mutator->refusal), reason, 0);
		platform_log("mutators: %s: %s", path, reason);
	}
}

static void key_add(struct port_mutator *mutator, const char *path, const char *key, double value)
{
	char reason[MAXIMUM_REFUSAL_LENGTH];

	if (mutator->key_count == MAXIMUM_KEYS_PER_MUTATOR)
	{
		refuse(mutator, path, "it sets more effects' parameters than a mutator may");
		return;
	}
	if (!mutators_key_check(key, value, reason, sizeof(reason)))
	{
		refuse(mutator, path, reason);
		return;
	}
	text_copy(mutator->keys[mutator->key_count], PORT_MUTATOR_KEY_LENGTH, key, 0);
	mutator->values[mutator->key_count] = value;
	mutator->key_count++;
}

/* a real, little-endian, as mutator_tags.c reads it */
static void edit_number_write(unsigned char *bytes, double number)
{
	float value = (float)number;
	const unsigned char *source = (const unsigned char *)&value;
	const unsigned short order = 1;

	if (*(const unsigned char *)&order)
		memcpy(bytes, source, 4);
	else
	{
		int index;

		for (index = 0; index < 4; index++)
			bytes[index] = source[3 - index];
	}
}

/* an edit's bytes, as mutator_tags.c reads them: its kind, its copy's
elements and whether they are appended, its number, then its group, tag,
path and text each ended by a 0, then its copy's elements. It returns where
the edit starts in the mutator's bytes (-1 if it was refused), which is what
edit_check_last checks from; the number is MUTATOR_EDIT_NUMBER_OFFSET past
that, for an option that scales it.

(It once returned the number's offset, 4 bytes in, and the check took that as
the edit's start: every edit was read 4 bytes late, its group found in the
middle of its own name, "on" for "weapon" and "d" for "biped", and every
mutator was refused. The first run of the code showed it) */
#define MUTATOR_EDIT_NUMBER_OFFSET 4
static long edit_write(struct port_mutator *mutator, const char *path, int kind, const char *group,
	const char *tag, const char *field, const char *text, double number, const short *elements,
	long element_count, int append)
{
	unsigned char header[8];
	long size = (long)sizeof(header) + (long)strlen(group) + 1 + (long)strlen(tag) + 1 +
		(long)strlen(field) + 1 + (long)strlen(text) + 1 + element_count * 2;
	long start = mutator->tag_edit_size;
	long at = start;
	long index;
	unsigned char *grown;

	if (element_count < 0 || element_count > MAXIMUM_TAG_EDIT_ELEMENTS)
	{
		refuse(mutator, path, "it copies more of a block's elements than a mutator may");
		return -1;
	}
	if (mutator->tag_edit_size + size > MAXIMUM_TAG_EDIT_BYTES)
	{
		refuse(mutator, path, "it edits more of the tags than a mutator may");
		return -1;
	}
	grown = realloc(mutator->tag_edits, (size_t)(mutator->tag_edit_size + size));
	if (!grown)
	{
		refuse(mutator, path, "there is no room for its tag edits");
		return -1;
	}
	mutator->tag_edits = grown;
	memset(header, 0, sizeof(header));
	header[0] = (unsigned char)kind;
	header[1] = (unsigned char)element_count;
	header[2] = (unsigned char)(append ? 1 : 0);
	edit_number_write(header + 4, number);
	memcpy(mutator->tag_edits + at, header, sizeof(header));
	at += (long)sizeof(header);
	memcpy(mutator->tag_edits + at, group, strlen(group) + 1);
	at += (long)strlen(group) + 1;
	memcpy(mutator->tag_edits + at, tag, strlen(tag) + 1);
	at += (long)strlen(tag) + 1;
	memcpy(mutator->tag_edits + at, field, strlen(field) + 1);
	at += (long)strlen(field) + 1;
	memcpy(mutator->tag_edits + at, text, strlen(text) + 1);
	at += (long)strlen(text) + 1;
	for (index = 0; index < element_count; index++)
	{
		mutator->tag_edits[at++] = (unsigned char)(elements[index] & 0xFF);
		mutator->tag_edits[at++] = (unsigned char)((elements[index] >> 8) & 0xFF);
	}
	mutator->tag_edit_size += size;
	mutator->tag_edit_count++;
	return start;
}

/* whether the game makes the edit just written, and if not, why not */
static int edit_check_last(struct port_mutator *mutator, const char *path, long at)
{
	char reason[MAXIMUM_REFUSAL_LENGTH];

	if (at < 0)
		return 0;
	if (!mutators_tag_edit_check(mutator->tag_edits + at, mutator->tag_edit_size - at, reason, sizeof(reason)))
	{
		refuse(mutator, path, reason);
		return 0;
	}
	return 1;
}

/* a number a field is set to, from a TOML value */
static int edit_number_read(toml_datum_t value, double *number, int required, struct port_mutator *mutator,
	const char *path)
{
	if (value.type == TOML_INT64)
		*number = (double)value.u.int64;
	else if (value.type == TOML_FP64)
		*number = value.u.fp64;
	else if (value.type != TOML_UNKNOWN || required)
	{
		refuse(mutator, path, "a value of its is not a number");
		return 0;
	}
	else
		return 0;
	return 1;
}

/* the option a tag edit's number names (scale = { option = "damage" }), so
that the host's percent scales it. `edit_at` is where the edit starts, as
edit_write returns it; the number is MUTATOR_EDIT_NUMBER_OFFSET past that.
(Nothing calls this yet: options are format 7's, which this build does not
play. It takes the edit's start so that whoever wires it up cannot repeat
the offset mix-up above) */
static void scaled_edit_add(struct port_mutator *mutator, const char *path, long edit_at, double number,
	toml_datum_t option)
{
	long index;
	int found = 0;
	long number_at = edit_at < 0 ? -1 : edit_at + MUTATOR_EDIT_NUMBER_OFFSET;

	if (number_at < 0 || option.type != TOML_STRING)
		return;
	for (index = 0; index < mutator->option_count; index++)
		if (!strcmp(mutator->options[index].id, option.u.s))
		{
			found = 1;
			break;
		}
	if (!found)
	{
		refuse(mutator, path, "a tag edit of its is scaled by an option it does not have");
		return;
	}
	if (mutator->scaled_edit_count == MAXIMUM_SCALED_EDITS_PER_MUTATOR)
	{
		refuse(mutator, path, "more of its tag edits are scaled by an option than a mutator may");
		return;
	}
	mutator->scaled_edits[mutator->scaled_edit_count].offset = number_at;
	mutator->scaled_edits[mutator->scaled_edit_count].option = (short)index;
	mutator->scaled_edits[mutator->scaled_edit_count].number = number;
	mutator->scaled_edit_count++;
}

/* a block's elements copied from another tag's
(crosshairs = { from = '...', elements = [1, 2], append = true }) */
static void copy_read(struct port_mutator *mutator, const char *path, const char *group, const char *tag,
	const char *field, toml_datum_t copy)
{
	const char *from = "";
	short elements[MAXIMUM_TAG_EDIT_ELEMENTS];
	long element_count = 0;
	int append = 0;
	long index;

	for (index = 0; index < copy.u.tab.size; index++)
	{
		const char *key = copy.u.tab.key[index];
		toml_datum_t value = copy.u.tab.value[index];

		if (!strcmp(key, "from") && value.type == TOML_STRING)
			from = value.u.s;
		else if (!strcmp(key, "append") && value.type == TOML_BOOLEAN)
			append = value.u.boolean;
		else if (!strcmp(key, "elements") && value.type == TOML_ARRAY)
		{
			long element;

			for (element = 0; element < value.u.arr.size; element++)
			{
				toml_datum_t one = value.u.arr.elem[element];

				if (one.type != TOML_INT64 || one.u.int64 < 0 || one.u.int64 > 0x7FFF ||
					element_count == MAXIMUM_TAG_EDIT_ELEMENTS)
				{
					refuse(mutator, path, "an element it copies is not an index");
					return;
				}
				elements[element_count++] = (short)one.u.int64;
			}
		}
		else
		{
			refuse(mutator, path, "a block it copies has a key this build does not know");
			return;
		}
	}
	if (!from[0])
	{
		refuse(mutator, path, "a block it copies does not say which tag it is from");
		return;
	}
	edit_check_last(mutator, path,
		edit_write(mutator, path, _tag_edit_copy, group, tag, field, from, 0., elements, element_count, append));
}

/* a number an option scales ({ value = 45, option = "speed" }): written at the
option's default, checked at its least and most too, so that no percent the
host may pick puts the field out of its range, and kept so that the host's
percent scales it (port_mutators_tag_edits) */
static void option_read(struct port_mutator *mutator, const char *path, const char *group, const char *tag,
	const char *field, toml_datum_t table)
{
	char reason[MAXIMUM_REFUSAL_LENGTH];
	char check[MAXIMUM_REFUSAL_LENGTH - 24];
	toml_datum_t option = toml_seek(table, "option");
	const struct port_mutator_option *found = NULL;
	double number = 0.;
	long edit_at;
	long index;

	for (index = 0; index < table.u.tab.size; index++)
		if (strcmp(table.u.tab.key[index], "value") && strcmp(table.u.tab.key[index], "option"))
		{
			refuse(mutator, path, "a number an option scales has a value and an option, and nothing else");
			return;
		}
	if (!edit_number_read(toml_seek(table, "value"), &number, 1, mutator, path))
		return;
	for (index = 0; option.type == TOML_STRING && index < mutator->option_count; index++)
		if (!strcmp(mutator->options[index].id, option.u.s))
			found = &mutator->options[index];
	if (!found)
	{
		refuse(mutator, path, "a number of its is scaled by an option it does not have ([[option]])");
		return;
	}
	if (mutator->scaled_edit_count == MAXIMUM_SCALED_EDITS_PER_MUTATOR)
	{
		refuse(mutator, path, "more of its numbers are scaled by options than a mutator may");
		return;
	}
	edit_at = edit_write(mutator, path, _tag_edit_number, group, tag, field, "",
		number * (double)found->fallback / 100., NULL, 0, 0);
	if (edit_at < 0)
		return;
	/* at the option's least and most, then back to its default */
	for (index = 0; index < 2; index++)
	{
		long percent = index ? found->maximum : found->minimum;

		edit_number_write(mutator->tag_edits + edit_at + MUTATOR_EDIT_NUMBER_OFFSET, number * (double)percent / 100.);
		if (!mutators_tag_edit_check(mutator->tag_edits + edit_at, mutator->tag_edit_size - edit_at, check,
			sizeof(check)))
		{
			snprintf(reason, sizeof(reason), "at %ld%%, %s", percent, check);
			refuse(mutator, path, reason);
			return;
		}
	}
	edit_number_write(mutator->tag_edits + edit_at + MUTATOR_EDIT_NUMBER_OFFSET,
		number * (double)found->fallback / 100.);
	scaled_edit_add(mutator, path, edit_at, number, option);
}

/* the fields of one [[tags]] table, or of one of its blocks' elements
([tags.triggers.0]), by the path mutator_tags.c reads */
static void fields_read(struct port_mutator *mutator, const char *path, const char *group, const char *tag,
	const char *prefix, toml_datum_t table)
{
	long index;

	for (index = 0; index < table.u.tab.size; index++)
	{
		const char *key = table.u.tab.key[index];
		toml_datum_t value = table.u.tab.value[index];
		char field[TAG_EDIT_PATH_LENGTH];

		if (!prefix[0] && (!strcmp(key, "group") || !strcmp(key, "tag") || !strcmp(key, "where")))
			continue;
		if (snprintf(field, sizeof(field), "%s%s", prefix, key) >= (int)sizeof(field))
		{
			refuse(mutator, path, "a field it sets is named by more than a path may hold");
			return;
		}
		if (value.type == TOML_TABLE)
		{
			/* a block's elements copied, a number an option scales, else a
			block's element by index or name ([tags.triggers.0]) or a
			structure's parts (color_lower_bound.red) */
			if (toml_seek(value, "from").type != TOML_UNKNOWN)
				copy_read(mutator, path, group, tag, field, value);
			else if (toml_seek(value, "option").type != TOML_UNKNOWN)
				option_read(mutator, path, group, tag, field, value);
			else
			{
				char deeper[TAG_EDIT_PATH_LENGTH];

				if (snprintf(deeper, sizeof(deeper), "%s.", field) >= (int)sizeof(deeper))
				{
					refuse(mutator, path, "a field it sets is named by more than a path may hold");
					return;
				}
				fields_read(mutator, path, group, tag, deeper, value);
			}
		}
		else if (value.type == TOML_STRING)
			edit_check_last(mutator, path,
				edit_write(mutator, path, _tag_edit_text, group, tag, field, value.u.s, 0., NULL, 0, 0));
		else if (value.type == TOML_ARRAY)
		{
			/* flags' or an enum's names, as text separated by commas */
			char text[TAG_EDIT_TEXT_LENGTH];
			long name;

			text[0] = 0;
			for (name = 0; name < value.u.arr.size; name++)
			{
				if (value.u.arr.elem[name].type != TOML_STRING)
				{
					refuse(mutator, path, "a value of its is a list of more than names");
					return;
				}
				if (name)
					strncat(text, ",", sizeof(text) - strlen(text) - 1);
				strncat(text, value.u.arr.elem[name].u.s, sizeof(text) - strlen(text) - 1);
			}
			edit_check_last(mutator, path,
				edit_write(mutator, path, _tag_edit_text, group, tag, field, text, 0., NULL, 0, 0));
		}
		else if (value.type == TOML_INT64 || value.type == TOML_FP64 || value.type == TOML_BOOLEAN)
		{
			double number = value.type == TOML_BOOLEAN ? (value.u.boolean ? 1. : 0.) : 0.;

			if (value.type != TOML_BOOLEAN && !edit_number_read(value, &number, 1, mutator, path))
				return;
			edit_check_last(mutator, path,
				edit_write(mutator, path, _tag_edit_number, group, tag, field, "", number, NULL, 0, 0));
		}
		else
		{
			refuse(mutator, path, "a value of its is not a number, a name or a block's elements");
			return;
		}
		if (mutator->refusal[0])
			return;
	}
}

static void tags_read(struct port_mutator *mutator, toml_datum_t tags, const char *path)
{
	long index;

	if (tags.type != TOML_ARRAY)
	{
		refuse(mutator, path, "its tags are not a list of tables ([[tags]])");
		return;
	}
	for (index = 0; index < tags.u.arr.size; index++)
	{
		toml_datum_t tag = tags.u.arr.elem[index];
		toml_datum_t group, name;

		if (tag.type != TOML_TABLE)
		{
			refuse(mutator, path, "a tag of its is not a table");
			return;
		}
		group = toml_seek(tag, "group");
		name = toml_seek(tag, "tag");
		if (group.type != TOML_STRING || name.type != TOML_STRING)
		{
			refuse(mutator, path, "a tag of its does not say its group and its name");
			return;
		}
		if (strlen(group.u.s) >= TAG_EDIT_GROUP_LENGTH || strlen(name.u.s) >= TAG_EDIT_NAME_LENGTH)
		{
			refuse(mutator, path, "a tag of its is named by more than a tag edit may hold");
			return;
		}
		/* which of every tag of the group (tag = '*') it edits: those of one
		value of an enum field (where = { type = ["scratch", "burn"] }), or of
		projectiles, those a weapon fires (where = { fired = true }). It goes in
		the tag's name, as mutator_tags.c reads it ("*?type=scratch,burn",
		"*?fired") */
		{
			char tag_name[TAG_EDIT_NAME_LENGTH];
			toml_datum_t where = toml_seek(tag, "where");

			text_copy(tag_name, sizeof(tag_name), name.u.s, 0);
			if (where.type != TOML_UNKNOWN)
			{
				toml_datum_t one;

				if (strcmp(name.u.s, "*") || where.type != TOML_TABLE || where.u.tab.size != 1)
				{
					refuse(mutator, path, "a where is of every tag of a group (tag = '*'), and names one field");
					return;
				}
				one = where.u.tab.value[0];
				if (!strcmp(where.u.tab.key[0], "fired"))
				{
					if (one.type != TOML_BOOLEAN || !one.u.boolean)
					{
						refuse(mutator, path, "a where of fired is true");
						return;
					}
					text_copy(tag_name, sizeof(tag_name), "*?fired", 0);
				}
				else
				{
					long value;

					if (one.type != TOML_ARRAY || !one.u.arr.size)
					{
						refuse(mutator, path, "a where names a field and a list of its values");
						return;
					}
					snprintf(tag_name, sizeof(tag_name), "*?%s=", where.u.tab.key[0]);
					for (value = 0; value < one.u.arr.size; value++)
					{
						if (one.u.arr.elem[value].type != TOML_STRING)
						{
							refuse(mutator, path, "a where's values are names");
							return;
						}
						if (value)
							strncat(tag_name, ",", sizeof(tag_name) - strlen(tag_name) - 1);
						strncat(tag_name, one.u.arr.elem[value].u.s, sizeof(tag_name) - strlen(tag_name) - 1);
					}
				}
			}
			mutator->tag_count++;
			fields_read(mutator, path, group.u.s, tag_name, "", tag);
		}
		if (mutator->refusal[0])
			return;
	}
}

/* [death]: what a unit of a group does as it dies, as an edit of its own
(_tag_edit_death): its group is the objects' ("biped"), its tag the effect
made where it dies (or none), its text what becomes of the body ("vanish",
or "stays") */
static void death_read(struct port_mutator *mutator, toml_datum_t death, const char *path)
{
	toml_datum_t objects, effect, body;
	long index;

	if (death.type != TOML_TABLE)
	{
		refuse(mutator, path, "its death is not a table ([death])");
		return;
	}
	for (index = 0; index < death.u.tab.size; index++)
		if (strcmp(death.u.tab.key[index], "objects") && strcmp(death.u.tab.key[index], "effect") &&
			strcmp(death.u.tab.key[index], "body"))
		{
			refuse(mutator, path, "its death names its objects, an effect and its body, nothing else");
			return;
		}
	objects = toml_seek(death, "objects");
	effect = toml_seek(death, "effect");
	body = toml_seek(death, "body");
	if (objects.type != TOML_STRING || (effect.type != TOML_UNKNOWN && effect.type != TOML_STRING) ||
		(body.type != TOML_UNKNOWN && body.type != TOML_STRING))
	{
		refuse(mutator, path, "its death names its objects, and an effect and its body by name");
		return;
	}
	edit_check_last(mutator, path, edit_write(mutator, path, _tag_edit_death, objects.u.s,
		effect.type == TOML_STRING ? effect.u.s : "", "", body.type == TOML_STRING ? body.u.s : "stays", 0.,
		NULL, 0, 0));
}

/* [explosion]: the decal every explosion leaves, as big as its blast, as an
edit of its own (_tag_edit_explosion): its tag the decal's name */
static void explosion_read(struct port_mutator *mutator, toml_datum_t explosion, const char *path)
{
	toml_datum_t decal;

	if (explosion.type != TOML_TABLE)
	{
		refuse(mutator, path, "its explosion is not a table ([explosion])");
		return;
	}
	decal = toml_seek(explosion, "decal");
	if (decal.type != TOML_STRING || explosion.u.tab.size != 1)
	{
		refuse(mutator, path, "its explosion names a decal, and nothing else");
		return;
	}
	edit_check_last(mutator, path, edit_write(mutator, path, _tag_edit_explosion, "decal", decal.u.s, "", "", 0.,
		NULL, 0, 0));
}

static void options_read(struct port_mutator *mutator, toml_datum_t options, const char *path)
{
	long index;

	if (options.type != TOML_ARRAY)
	{
		refuse(mutator, path, "its options are not a list of tables ([[option]])");
		return;
	}
	for (index = 0; index < options.u.arr.size; index++)
	{
		toml_datum_t table = options.u.arr.elem[index];
		struct port_mutator_option *option;
		toml_datum_t value;

		if (table.type != TOML_TABLE)
		{
			refuse(mutator, path, "an option of its is not a table");
			return;
		}
		if (mutator->option_count == MAXIMUM_OPTIONS_PER_MUTATOR)
		{
			refuse(mutator, path, "it has more options than a mutator may");
			return;
		}
		option = &mutator->options[mutator->option_count];
		option->minimum = 0;
		option->maximum = 400;
		option->step = 25;
		option->fallback = 100;
		value = toml_seek(table, "id");
		if (value.type != TOML_STRING || !id_valid(value.u.s) || strlen(value.u.s) >= OPTION_ID_LENGTH)
		{
			refuse(mutator, path, "an option of its has no id of lowercase letters, digits and underscores");
			return;
		}
		text_copy(option->id, sizeof(option->id), value.u.s, 0);
		value = toml_seek(table, "name");
		text_copy(option->name, sizeof(option->name), value.type == TOML_STRING ? value.u.s : option->id, 0);
		value = toml_seek(table, "minimum");
		if (value.type == TOML_INT64)
			option->minimum = (long)value.u.int64;
		value = toml_seek(table, "maximum");
		if (value.type == TOML_INT64)
			option->maximum = (long)value.u.int64;
		value = toml_seek(table, "step");
		if (value.type == TOML_INT64 && value.u.int64 > 0)
			option->step = (long)value.u.int64;
		value = toml_seek(table, "default");
		if (value.type == TOML_INT64)
			option->fallback = (long)value.u.int64;
		if (option->minimum < 0 || option->maximum > 10000 || option->minimum >= option->maximum ||
			option->fallback < option->minimum || option->fallback > option->maximum)
		{
			refuse(mutator, path, "an option of its has a range this build does not allow");
			return;
		}
		mutator->option_count++;
	}
}

static void poses_read(struct port_mutator *mutator, toml_datum_t poses, const char *path)
{
	long index;

	if (poses.type != TOML_ARRAY)
	{
		refuse(mutator, path, "its poses are not a list of tables ([[pose]])");
		return;
	}
	for (index = 0; index < poses.u.arr.size; index++)
	{
		toml_datum_t pose = poses.u.arr.elem[index];
		toml_datum_t objects, tag, node, value;
		short offset[3];
		long element_count = 0;
		double scale = 1.;

		if (pose.type != TOML_TABLE)
		{
			refuse(mutator, path, "a pose of its is not a table");
			return;
		}
		objects = toml_seek(pose, "objects");
		tag = toml_seek(pose, "tag");
		node = toml_seek(pose, "node");
		if (objects.type != TOML_STRING || node.type != TOML_STRING)
		{
			refuse(mutator, path, "a pose of its does not say its objects and its node");
			return;
		}
		value = toml_seek(pose, "scale");
		if (value.type != TOML_UNKNOWN && !edit_number_read(value, &scale, 1, mutator, path))
			return;
		value = toml_seek(pose, "offset");
		if (value.type != TOML_UNKNOWN)
		{
			long field;

			if (value.type != TOML_ARRAY || value.u.arr.size != 3)
			{
				refuse(mutator, path, "a pose of its has an offset that is not three numbers");
				return;
			}
			for (field = 0; field < 3; field++)
			{
				double number = 0.;

				if (!edit_number_read(value.u.arr.elem[field], &number, 1, mutator, path))
					return;
				if (number < -32. || number > 32.)
				{
					refuse(mutator, path, "a pose of its moves a node further than a mutator may");
					return;
				}
				/* thousandths of a world unit, as mutator_tags.c reads them */
				offset[field] = (short)(number * 1000.);
			}
			element_count = 3;
		}
		if (!edit_check_last(mutator, path,
			edit_write(mutator, path, _tag_edit_pose, objects.u.s, tag.type == TOML_STRING ? tag.u.s : "",
				node.u.s, "", scale, element_count ? offset : NULL, element_count, 0)))
			return;
		mutator->pose_count++;
	}
}

/* one mutator.toml read: what it says of the mutator, and the edits it
makes. A mutator that says nothing it changes is refused, so that an empty
or mistyped file is not played as nothing */
static int mutator_parse(struct port_mutator *mutator, const char *path, char *text, size_t size)
{
	toml_result_t result = toml_parse(text, (int)size);
	toml_datum_t value;

	if (!result.ok)
	{
		char reason[MAXIMUM_REFUSAL_LENGTH];

		snprintf(reason, sizeof(reason), "its mutator.toml cannot be read: %s", result.errmsg);
		refuse(mutator, path, reason);
		toml_free(result);
		return 0;
	}
	content_sha256(text, size, mutator->toml_digest);
	mutator->toml_digest_made = 1;
	value = toml_seek(result.toptab, "name");
	if (value.type == TOML_STRING)
		text_copy(mutator->name, sizeof(mutator->name), value.u.s, 0);
	value = toml_seek(result.toptab, "version");
	if (value.type == TOML_STRING)
		text_copy(mutator->version, sizeof(mutator->version), value.u.s, 0);
	value = toml_seek(result.toptab, "description");
	if (value.type == TOML_STRING)
		text_copy(mutator->description, sizeof(mutator->description), value.u.s, 1);
	value = toml_seek(result.toptab, "authors");
	if (value.type == TOML_STRING)
		text_copy(mutator->authors, sizeof(mutator->authors), value.u.s, 0);
	else if (value.type == TOML_ARRAY)
	{
		long index;

		mutator->authors[0] = 0;
		for (index = 0; index < value.u.arr.size; index++)
			if (value.u.arr.elem[index].type == TOML_STRING)
			{
				if (mutator->authors[0])
					strncat(mutator->authors, ", ", sizeof(mutator->authors) - strlen(mutator->authors) - 1);
				strncat(mutator->authors, value.u.arr.elem[index].u.s,
					sizeof(mutator->authors) - strlen(mutator->authors) - 1);
			}
	}
	value = toml_seek(result.toptab, "id");
	if (value.type == TOML_STRING)
	{
		if (!id_valid(value.u.s) || strlen(value.u.s) >= MAXIMUM_MUTATOR_FOLDER_LENGTH)
			refuse(mutator, path, "its id is not lowercase letters, digits and underscores");
		else
			text_copy(mutator->given_id, sizeof(mutator->given_id), value.u.s, 0);
	}
	/* a format later than this build's: the phases of the port bump
	MUTATORS_FORMAT, so say which it is rather than half play it */
	value = toml_seek(result.toptab, "format");
	if (value.type == TOML_INT64 && value.u.int64 > MUTATORS_FORMAT)
	{
		char reason[MAXIMUM_REFUSAL_LENGTH];

		snprintf(reason, sizeof(reason),
			"it is made for the mutators' format %ld, and this build plays %d",
			(long)value.u.int64, MUTATORS_FORMAT);
		refuse(mutator, path, reason);
	}
	else if (value.type != TOML_UNKNOWN && value.type != TOML_INT64)
		refuse(mutator, path, "its format is not a number");
	/* the options first: a tag edit may name one */
	value = toml_seek(result.toptab, "option");
	if (value.type != TOML_UNKNOWN && !mutator->refusal[0])
		options_read(mutator, value, path);
	value = toml_seek(result.toptab, "tags");
	if (value.type != TOML_UNKNOWN && !mutator->refusal[0])
		tags_read(mutator, value, path);
	value = toml_seek(result.toptab, "pose");
	if (value.type != TOML_UNKNOWN && !mutator->refusal[0])
		poses_read(mutator, value, path);
	value = toml_seek(result.toptab, "death");
	if (value.type != TOML_UNKNOWN && !mutator->refusal[0])
		death_read(mutator, value, path);
	value = toml_seek(result.toptab, "explosion");
	if (value.type != TOML_UNKNOWN && !mutator->refusal[0])
		explosion_read(mutator, value, path);
	/* the add-ons, the placements and the scripts wait for their phases of
	the port: say so plainly rather than play a mutator in part. An add-on's
	weapon names no placement (a weapon is given, not placed), so the addon
	key is what marks one, not place */
	if (!mutator->refusal[0])
	{
		if (toml_seek(result.toptab, "addon").type != TOML_UNKNOWN ||
			toml_seek(result.toptab, "addon_weapon_menu").type != TOML_UNKNOWN ||
			toml_seek(result.toptab, "place").type != TOML_UNKNOWN)
			refuse(mutator, path, "it adds an add-on, which this build does not play yet");
		else if (toml_seek(result.toptab, "script").type != TOML_UNKNOWN)
			refuse(mutator, path, "it runs a script, which this build does not play yet");
	}
	if (!mutator->refusal[0] && !mutator->key_count && !mutator->tag_edit_count)
		refuse(mutator, path, "it changes nothing this build plays");
	toml_free(result);
	return 1;
}

/* whether a mutator of this id has been found already */
static int mutators_id_taken(long count, const char *id)
{
	long index;

	for (index = 0; index < count; index++)
		if (!strcmp(port_mutators.mutators[index].id, id))
			return 1;
	return 0;
}

/* a mutator added to the list, by its given id where no mutator found before
it has that, else by the id and its folder's name, else by the id and the
start of its mutator.toml's SHA-256 */
static int mutator_add(const struct port_mutator *mutator)
{
	struct port_mutator *added;
	long index;

	if (port_mutators.count == MAXIMUM_MUTATORS)
	{
		platform_log("mutators: there are more than the %d a game plays: %s is passed over",
			MAXIMUM_MUTATORS, mutator->folder);
		return 0;
	}
	added = &port_mutators.mutators[port_mutators.count];
	*added = *mutator;
	text_copy(added->id, sizeof(added->id), added->given_id, 0);
	if (mutators_id_taken(port_mutators.count, added->id))
	{
		/* the mutator found first keeps the id; say which took it, so that
		the Mods menu can tell the player */
		for (index = 0; index < port_mutators.count; index++)
			if (!strcmp(port_mutators.mutators[index].id, added->id))
			{
				text_copy(added->taken_by, sizeof(added->taken_by), port_mutators.mutators[index].folder, 0);
				break;
			}
		snprintf(added->id, sizeof(added->id), "%s@%s", added->given_id, added->folder);
		if (mutators_id_taken(port_mutators.count, added->id))
		{
			char digits[ID_DIGEST_DIGITS + 1];
			long digit;

			for (digit = 0; digit < ID_DIGEST_DIGITS; digit++)
			{
				static const char hex[] = "0123456789abcdef";
				int nibble = added->toml_digest[digit / 2];

				digits[digit] = hex[(digit & 1) ? (nibble & 0xF) : ((nibble >> 4) & 0xF)];
			}
			digits[ID_DIGEST_DIGITS] = 0;
			snprintf(added->id, sizeof(added->id), "%s@%s", added->given_id, digits);
		}
	}
	port_mutators.count++;
	return 1;
}

/* whether a setting of ids separated by commas (game.mutators) names one */
static int mutators_setting_names(const char *setting, const char *id)
{
	size_t length = strlen(id);

	while (setting && *setting)
	{
		const char *end;
		size_t item_length;

		while (*setting == ' ' || *setting == ',')
			setting++;
		if (!*setting)
			break;
		end = strchr(setting, ',');
		if (!end)
			end = setting + strlen(setting);
		item_length = (size_t)(end - setting);
		while (item_length && setting[item_length - 1] == ' ')
			item_length--;
		if (item_length == length && !strncmp(setting, id, length))
			return 1;
		setting = end;
	}
	return 0;
}

/* one mutator taken into the list from its mutator.toml's text: read, its id
checked, and added. `path` is only for what the log says. The text is the
caller's to free */
static void mutator_take(const char *folder, const char *path, char *text, size_t size, int stock)
{
	struct port_mutator mutator;

	memset(&mutator, 0, sizeof(mutator));
	mutator.stock = stock;
	text_copy(mutator.folder, sizeof(mutator.folder), folder, 0);
	text_copy(mutator.given_id, sizeof(mutator.given_id), folder, 0);
	text_copy(mutator.name, sizeof(mutator.name), folder, 0);
	if (size > MAXIMUM_MUTATOR_FILE_SIZE)
		refuse(&mutator, path, "its mutator.toml is larger than a mutator's may be");
	else
		mutator_parse(&mutator, path, text, size);
	if (!id_valid(mutator.given_id))
	{
		/* its folder's name is its id where its mutator.toml names none:
		one a setting cannot name is refused rather than renamed */
		refuse(&mutator, path, "its folder is not named in lowercase letters, digits and underscores");
		text_copy(mutator.given_id, sizeof(mutator.given_id), "mutator", 0);
	}
	/* the list takes its tag edits' bytes; they are freed here only where
	there was no room for it */
	if (!mutator_add(&mutator))
		free(mutator.tag_edits);
}

/* the folders of a root, in their names' alphabetical order, each read */
static void mutators_find(const char *root, int stock)
{
	void *directory = posix_directory_open(root);
	char names[MAXIMUM_MUTATORS][MAXIMUM_MUTATOR_FOLDER_LENGTH];
	long name_count = 0;
	char name[256];
	long index;

	if (!directory)
		return;
	while (posix_directory_next(directory, name, sizeof(name)))
	{
		struct posix_file_information information;
		char path[MAXIMUM_PATH_LENGTH];

		if (name[0] == '.' || strlen(name) >= MAXIMUM_MUTATOR_FOLDER_LENGTH)
			continue;
		snprintf(path, sizeof(path), "%s/%s", root, name);
		if (posix_stat(path, &information) != 0 || !(information.flags & _posix_file_is_directory))
			continue;
		if (name_count == MAXIMUM_MUTATORS)
			break;
		text_copy(names[name_count], MAXIMUM_MUTATOR_FOLDER_LENGTH, name, 0);
		name_count++;
	}
	posix_directory_close(directory);
	for (index = 1; index < name_count; index++)
	{
		char held[MAXIMUM_MUTATOR_FOLDER_LENGTH];
		long place = index - 1;

		text_copy(held, sizeof(held), names[index], 0);
		while (place >= 0 && names_compare(names[place], held) > 0)
		{
			text_copy(names[place + 1], MAXIMUM_MUTATOR_FOLDER_LENGTH, names[place], 0);
			place--;
		}
		text_copy(names[place + 1], MAXIMUM_MUTATOR_FOLDER_LENGTH, held, 0);
	}
	for (index = 0; index < name_count; index++)
	{
		char path[MAXIMUM_PATH_LENGTH];
		size_t size = 0;
		char *text;

		snprintf(path, sizeof(path), "%s/%s/mutator.toml", root, names[index]);
		text = config_file_read(path, &size);
		if (!text)
		{
			platform_log("mutators: %s/%s has no mutator.toml: it is not a mutator", root, names[index]);
			continue;
		}
		mutator_take(names[index], path, text, size, stock);
		free(text);
	}
}

/* one file written whole, or not at all: to a .new beside it, then renamed
over it, as port_mods.c writes its load order */
static int stock_file_write(const char *path, const void *bytes, size_t size)
{
	char temporary[MAXIMUM_PATH_LENGTH];
	int written;
#ifdef HALO_ARM64_GUEST
	FILE *file;
#endif

	if (snprintf(temporary, sizeof(temporary), "%s.new", path) >= (int)sizeof(temporary))
		return 0;
#ifdef HALO_ARM64_GUEST
	/* (the guest's own C library: SDL's are the host's) */
	file = fopen(temporary, "wb");
	if (!file)
		return 0;
	written = fwrite(bytes, 1, size, file) == size;
	written = fclose(file) == 0 && written;
	if (written)
		written = rename(temporary, path) == 0;
	if (!written)
		remove(temporary);
#else
	written = SDL_SaveFile(temporary, bytes, size);
	if (written)
		written = SDL_RenamePath(temporary, path);
	if (!written)
		SDL_RemovePath(temporary);
#endif
	return written;
}

/* the folder an embedded stock mutator's file is in ("big_head/mutator.toml":
big_head), else 0 */
static int stock_mutator_folder(const char *path, char *folder, size_t size)
{
	const char *slash = strchr(path, '/');
	size_t length;

	if (!slash || strcmp(slash + 1, "mutator.toml"))
		return 0;
	length = (size_t)(slash - path);
	if (!length || length >= size || length >= MAXIMUM_MUTATOR_FOLDER_LENGTH)
		return 0;
	memcpy(folder, path, length);
	folder[length] = 0;
	return 1;
}

/* the stock mutators written into the data root's stock_mutators folder, in
place of what is there, so that a player can read them and copy one to make
their own. Only a copy: the game plays them from what it has embedded
(stock_mutators_add), so a change made to the folder, or a folder added to it,
is never played. Its failing is said once, and changes nothing else */
static void stock_mutators_write(const char *root)
{
	char path[MAXIMUM_PATH_LENGTH];
	unsigned int index;
	int written = 1;

	posix_make_directory(root);
	snprintf(path, sizeof(path), "%s/README.txt", root);
	written = stock_file_write(path, stock_mutators_readme, sizeof(stock_mutators_readme) - 1) && written;
	for (index = 0; index < mutator_files_embedded_count; index++)
	{
		const struct mutator_file_embedded *file = &mutator_files_embedded[index];
		char folder[MAXIMUM_MUTATOR_FOLDER_LENGTH];

		if (!file->path || !stock_mutator_folder(file->path, folder, sizeof(folder)))
			continue;
		snprintf(path, sizeof(path), "%s/%s", root, folder);
		posix_make_directory(path);
		snprintf(path, sizeof(path), "%s/%s", root, file->path);
		written = stock_file_write(path, file->data, file->size) && written;
	}
	if (!written && !port_mutators.stock_unwritten_logged)
	{
		port_mutators.stock_unwritten_logged = 1;
		platform_log("mutators: the stock mutators could not be written into %s: they are played as the game "
			"has them", root);
	}
}

/* the stock mutators, played from what the game has embedded rather than from
the folder they are written into, so that they are always the build's own */
static void stock_mutators_add(void)
{
	unsigned int index;

	for (index = 0; index < mutator_files_embedded_count; index++)
	{
		const struct mutator_file_embedded *file = &mutator_files_embedded[index];
		char folder[MAXIMUM_MUTATOR_FOLDER_LENGTH];
		char path[MAXIMUM_PATH_LENGTH];
		char *text;

		if (!file->path || !file->data || !stock_mutator_folder(file->path, folder, sizeof(folder)))
			continue;
		/* a copy, ended: the parser takes text, and the embedded words are
		the build's own, not to be written to */
		text = (char *)malloc((size_t)file->size + 1);
		if (!text)
			continue;
		memcpy(text, file->data, (size_t)file->size);
		text[file->size] = 0;
		snprintf(path, sizeof(path), "stock_mutators/%s", file->path);
		mutator_take(folder, path, text, (size_t)file->size, 1);
		free(text);
	}
}

/* ---------- public code */

long port_mutators_scan(void)
{
	char root[MAXIMUM_PATH_LENGTH];
	long index;
	long on = 0;

	for (index = 0; index < port_mutators.count; index++)
		free(port_mutators.mutators[index].tag_edits);
	memset(port_mutators.mutators, 0, sizeof(port_mutators.mutators));
	port_mutators.count = 0;
	/* the stock mutators first, from what the game has embedded, with a copy
	written for the player to read; then the player's own, from the mutators
	folder, in their folders' names' order */
	snprintf(root, sizeof(root), "%s/stock_mutators", platform_data_root());
	stock_mutators_write(root);
	stock_mutators_add();
	snprintf(root, sizeof(root), "%s/mutators", platform_data_root());
	mutators_find(root, 0);
	for (index = 0; index < port_mutators.count; index++)
	{
		struct port_mutator *mutator = &port_mutators.mutators[index];

		mutator->on = mutators_setting_names(config_string("game.mutators"), mutator->id);
		if (mutator->on && !mutator->refusal[0])
			on++;
	}
	port_mutators.scans++;
	/* what was found, once a scan: the log is where a player looks first
	when a mutator does not play */
	{
		long stock = 0, refused = 0;

		for (index = 0; index < port_mutators.count; index++)
		{
			stock += port_mutators.mutators[index].stock != 0;
			refused += port_mutators.mutators[index].refusal[0] != 0;
		}
		platform_log("mutators: %ld found (%ld stock), %ld cannot be played, %ld on (game.mutators: \"%s\")",
			port_mutators.count, stock, refused, on, config_string("game.mutators"));
		for (index = 0; index < port_mutators.count; index++)
			if (port_mutators.mutators[index].on && port_mutators.mutators[index].refusal[0])
				platform_log("mutators: %s is on but cannot be played: %s", port_mutators.mutators[index].id,
					port_mutators.mutators[index].refusal);
	}
	return on;
}

unsigned long port_mutators_scans(void)
{
	return port_mutators.scans;
}

long port_mutators_keys(char keys[][PORT_MUTATOR_KEY_LENGTH], double *values, long maximum)
{
	long count = 0;
	long index;

	if (!port_mutators.scans)
		port_mutators_scan();
	for (index = 0; index < port_mutators.count; index++)
	{
		const struct port_mutator *mutator = &port_mutators.mutators[index];
		long key;

		if (!mutator->on || mutator->refusal[0])
			continue;
		for (key = 0; key < mutator->key_count && count < maximum; key++)
		{
			text_copy(keys[count], PORT_MUTATOR_KEY_LENGTH, mutator->keys[key], 0);
			values[count] = mutator->values[key];
			count++;
		}
	}
	return count;
}

/* an option's percent, as game.mutator_options has it (its id, an equals
sign and the percent, separated by commas), else its default */
static long option_value(const struct port_mutator *mutator, const struct port_mutator_option *option)
{
	const char *setting = config_string("game.mutator_options");
	char wanted[OPTION_ID_LENGTH + MAXIMUM_MUTATOR_ID_LENGTH + 2];

	snprintf(wanted, sizeof(wanted), "%s.%s=", mutator->id, option->id);
	while (setting && *setting)
	{
		while (*setting == ' ' || *setting == ',')
			setting++;
		if (!strncmp(setting, wanted, strlen(wanted)))
		{
			long value = strtol(setting + strlen(wanted), NULL, 10);

			if (value < option->minimum || value > option->maximum)
				return option->fallback;
			return value;
		}
		while (*setting && *setting != ',')
			setting++;
	}
	return option->fallback;
}

int port_mutators_format(void)
{
	return MUTATORS_FORMAT;
}

long port_mutators_tag_edits(unsigned char *edits, long maximum)
{
	long size = 0;
	long index;

	if (!port_mutators.scans)
		port_mutators_scan();
	for (index = 0; index < port_mutators.count; index++)
	{
		const struct port_mutator *mutator = &port_mutators.mutators[index];
		long scaled;

		if (!mutator->on || mutator->refusal[0] || !mutator->tag_edit_size)
			continue;
		if (size + mutator->tag_edit_size > maximum)
		{
			platform_log("mutators: %s edits more of the tags than are left: it is passed over", mutator->id);
			continue;
		}
		memcpy(edits + size, mutator->tag_edits, (size_t)mutator->tag_edit_size);
		/* the host's percents scale the numbers that name them, in the copy,
		so that the mutator's own bytes stay as its file has them */
		for (scaled = 0; scaled < mutator->scaled_edit_count; scaled++)
		{
			const struct port_mutator_scaled_edit *edit = &mutator->scaled_edits[scaled];
			long percent = option_value(mutator, &mutator->options[edit->option]);

			edit_number_write(edits + size + edit->offset, edit->number * (double)percent / 100.);
		}
		size += mutator->tag_edit_size;
	}
	return size;
}

long port_mutators_count(void)
{
	if (!port_mutators.scans)
		port_mutators_scan();
	return port_mutators.count;
}

const char *port_mutators_name(long index)
{
	if (index < 0 || index >= port_mutators.count)
		return NULL;
	return port_mutators.mutators[index].name;
}

const char *port_mutators_description(long index)
{
	if (index < 0 || index >= port_mutators.count)
		return NULL;
	return port_mutators.mutators[index].description;
}

int port_mutators_on(long index)
{
	return index >= 0 && index < port_mutators.count && port_mutators.mutators[index].on;
}

void port_mutators_turn(long index, int on)
{
	if (index >= 0 && index < port_mutators.count)
		port_mutators.mutators[index].on = on;
}

int port_mutators_status(long index, char *text, unsigned long size)
{
	if (text && size)
		text[0] = 0;
	if (index < 0 || index >= port_mutators.count || !port_mutators.mutators[index].refusal[0])
		return _port_mutator_fine;
	if (text)
		text_copy(text, size, port_mutators.mutators[index].refusal, 0);
	return _port_mutator_unplayable;
}

int port_mutators_details(long index, char *text, unsigned long size)
{
	const struct port_mutator *mutator;
	char line[256];

	if (!text || !size)
		return 0;
	text[0] = 0;
	if (index < 0 || index >= port_mutators.count)
		return 0;
	mutator = &port_mutators.mutators[index];
	if (mutator->version[0])
	{
		snprintf(line, sizeof(line), "Version %s\n", mutator->version);
		strncat(text, line, size - strlen(text) - 1);
	}
	if (mutator->authors[0])
	{
		snprintf(line, sizeof(line), "By %s\n", mutator->authors);
		strncat(text, line, size - strlen(text) - 1);
	}
	snprintf(line, sizeof(line), "%s %s\n", mutator->stock ? "Stock mutator" : "Folder", mutator->folder);
	strncat(text, line, size - strlen(text) - 1);
	if (mutator->taken_by[0] && !mutator->refusal[0])
	{
		snprintf(line, sizeof(line), "Played as %s: %s has its id\n", mutator->id, mutator->taken_by);
		strncat(text, line, size - strlen(text) - 1);
	}
	if (mutator->tag_edit_count > mutator->pose_count)
	{
		snprintf(line, sizeof(line), "Sets %ld of %ld tags\n",
			mutator->tag_edit_count - mutator->pose_count, mutator->tag_count);
		strncat(text, line, size - strlen(text) - 1);
	}
	if (mutator->pose_count)
	{
		snprintf(line, sizeof(line), "Poses %ld of the objects' nodes\n", mutator->pose_count);
		strncat(text, line, size - strlen(text) - 1);
	}
	if (mutator->description[0])
	{
		strncat(text, "\n", size - strlen(text) - 1);
		strncat(text, mutator->description, size - strlen(text) - 1);
	}
	return text[0] != 0;
}

long port_mutators_option_count(void)
{
	long count = 0;
	long index;

	if (!port_mutators.scans)
		port_mutators_scan();
	for (index = 0; index < port_mutators.count; index++)
		if (port_mutators.mutators[index].on && !port_mutators.mutators[index].refusal[0])
			count += port_mutators.mutators[index].option_count;
	return count;
}

/* the option an index names, of the mutators on in their order */
static const struct port_mutator_option *option_find(long index, const struct port_mutator **owner)
{
	long mutator_index;

	if (!port_mutators.scans)
		port_mutators_scan();
	for (mutator_index = 0; index >= 0 && mutator_index < port_mutators.count; mutator_index++)
	{
		const struct port_mutator *mutator = &port_mutators.mutators[mutator_index];

		if (!mutator->on || mutator->refusal[0])
			continue;
		if (index < mutator->option_count)
		{
			*owner = mutator;
			return &mutator->options[index];
		}
		index -= mutator->option_count;
	}
	return NULL;
}

int port_mutators_option(long index, char *name, unsigned long size, long *value, long *minimum, long *maximum,
	long *step)
{
	const struct port_mutator *owner = NULL;
	const struct port_mutator_option *option = option_find(index, &owner);

	if (!option)
		return 0;
	if (name && size)
		text_copy(name, size, option->name, 0);
	if (value)
		*value = option_value(owner, option);
	if (minimum)
		*minimum = option->minimum;
	if (maximum)
		*maximum = option->maximum;
	if (step)
		*step = option->step;
	return 1;
}

int port_mutators_option_set(long index, long value)
{
	const struct port_mutator *owner = NULL;
	const struct port_mutator_option *option = option_find(index, &owner);
	char setting[1024];
	char wanted[OPTION_ID_LENGTH + MAXIMUM_MUTATOR_ID_LENGTH + 2];
	const char *old = config_string("game.mutator_options");

	if (!option)
		return 0;
	if (value < option->minimum || value > option->maximum)
		return 0;
	snprintf(wanted, sizeof(wanted), "%s.%s=", owner->id, option->id);
	setting[0] = 0;
	/* the others kept as they are, this one written again at the end */
	while (old && *old)
	{
		const char *end;

		while (*old == ' ' || *old == ',')
			old++;
		if (!*old)
			break;
		end = strchr(old, ',');
		if (!end)
			end = old + strlen(old);
		if (strncmp(old, wanted, strlen(wanted)))
		{
			if (setting[0])
				strncat(setting, ",", sizeof(setting) - strlen(setting) - 1);
			strncat(setting, old, (size_t)(end - old) < sizeof(setting) - strlen(setting) - 1 ?
				(size_t)(end - old) : sizeof(setting) - strlen(setting) - 1);
		}
		old = end;
	}
	if (value != option->fallback)
	{
		char one[OPTION_ID_LENGTH + MAXIMUM_MUTATOR_ID_LENGTH + 16];

		snprintf(one, sizeof(one), "%s%ld", wanted, value);
		if (setting[0])
			strncat(setting, ",", sizeof(setting) - strlen(setting) - 1);
		strncat(setting, one, sizeof(setting) - strlen(setting) - 1);
	}
	return config_set("game.mutator_options", setting);
}

int port_mutators_save(void)
{
	char setting[2048];
	long index;

	setting[0] = 0;
	for (index = 0; index < port_mutators.count; index++)
	{
		const struct port_mutator *mutator = &port_mutators.mutators[index];

		if (!mutator->on || mutator->refusal[0])
			continue;
		if (setting[0])
			strncat(setting, ",", sizeof(setting) - strlen(setting) - 1);
		strncat(setting, mutator->id, sizeof(setting) - strlen(setting) - 1);
	}
	return config_write("game.mutators", setting);
}

void port_mutators_revert(void)
{
	long index;

	for (index = 0; index < port_mutators.count; index++)
		port_mutators.mutators[index].on =
			mutators_setting_names(config_string("game.mutators"), port_mutators.mutators[index].id);
}

#endif

