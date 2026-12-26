/*
PORT_MUTATORS.H

The mutators (port_mutators.c): the stock mutators (in the data root's
stock_mutators folder) and those in its mutators folder, each a mutator.toml
naming the values of tags it sets (port/linux/game/mutator_tags.c), the
effects the game has built in (port/linux/game/mutators.c) and their
parameters' values, and which of them are on (game.mutators).

A mutator is not a mod (port_mods.h): a mod lays Halo Editing Kit tags over
one machine's sounds and changes no rule, while a mutator changes the rules
of a game and so must be the same on every machine of a network game. They
are kept apart in code, folders, settings and menus.

port/linux/game/mutators.c declares the checks for itself: keep them the
same.
*/

#ifndef PORT_MUTATORS_H
#define PORT_MUTATORS_H

/* a key's length, ended (mutators.h's MUTATOR_KEY_LENGTH) */
#define PORT_MUTATOR_KEY_LENGTH 32

/* what is wrong with a mutator (port_mutators_status): the Mods menu's
values for a mod (port_mods.h) */
enum
{
	_port_mutator_fine = 0,
	/* it cannot be played: a key or value this build does not have, a later
	format, or another mutator's id */
	_port_mutator_unplayable = 3,
};

/* finds the mutators again, and which are on (game.mutators): how many */
long port_mutators_scan(void);
/* how many scans there have been (port_mods_scans's) */
unsigned long port_mutators_scans(void);
/* the keys and values of the mutators on that can be played, in their order
(those found first first): how many, at most `maximum` */
long port_mutators_keys(char keys[][PORT_MUTATOR_KEY_LENGTH], double *values, long maximum);
/* the tag edits of the mutators on that can be played, in their order: their
bytes (port/linux/game/mutator_tags.c's) into edits, at most `maximum`; how
many */
long port_mutators_tag_edits(unsigned char *edits, long maximum);
/* the mutators' format this build plays (MUTATORS_FORMAT) */
int port_mutators_format(void);

/* ---------- the Mods menu's */

long port_mutators_count(void);
const char *port_mutators_name(long index);
/* its mutator.toml's description (else empty) */
const char *port_mutators_description(long index);
int port_mutators_on(long index);
/* the options ([[option]]) of the mutators on, in their order, each a percent
the host sets (MUTATOR SETTINGS): its name, value, least, most and step; and
one set (game.mutator_options) */
long port_mutators_option_count(void);
int port_mutators_option(long index, char *name, unsigned long size, long *value, long *minimum, long *maximum,
	long *step);
int port_mutators_option_set(long index, long value);
/* what is wrong with a mutator, and a line saying so into text (else empty) */
int port_mutators_status(long index, char *text, unsigned long size);
/* what its mutator.toml says of a mutator, a line each (its version,
authors, folder and effects), then its description; 0 if there is none */
int port_mutators_details(long index, char *text, unsigned long size);
void port_mutators_turn(long index, int on);
/* keeps the mutators on in game.mutators; 0 if it cannot be written */
int port_mutators_save(void);
/* the mutators on as game.mutators has them */
void port_mutators_revert(void);

#endif
