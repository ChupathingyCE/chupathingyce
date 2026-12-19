/*
TITLES.H

Which game a copy plays: its title. One Delta profile plays every title the
engine runs; each title keeps its own lists and games. Halo: Combat Evolved
is title 1, whatever its content (the Xbox maps, CE+ Xbox, the packs,
Custom Edition, HaloMD, Halo PC, MCC's Halo 1 maps, SPV3). The others are
the modes that play another game on the same engine: Project Ark's Halo 2
and Halo 3, Stubbs the Zombie and the Shadowrun prototype.

A copy's title is title_current() (titles.c): the mode it plays, once a
run. Anything that does not say a title is Halo 1: every build from before
titles, every old record.

Every title but Halo 1 hosts on the same legacy game protocol, so a host of
another title advertises its network version with bit 15 set (the closed
bit, TITLES_CLOSED_VERSION, the same as game_list_rules.h's): every Halo
build, ours and OpenCE's, already takes such a game as never joinable. A
copy of the same title tells its own title's games apart by what they
already say (titles_listed_title: the Shadowrun game type's engine number,
or its Delta capability) and shows them.

Header only, no game dependency: tools/test_titles.py compiles it alone.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef TITLES_H
#define TITLES_H

#include <stdio.h>

/* the titles: numbers kept forever, never reused (docs/delta/registry.json, titles) */
enum
{
	TITLE_UNKNOWN = 0,
	TITLE_HALO1 = 1,
	TITLE_HALO2 = 2,
	TITLE_HALO3 = 3,
	TITLE_STUBBS = 4,
	TITLE_SHADOWRUN = 5,
	NUMBER_OF_TITLES
};

/* the closed bit of an advertised network version (game_list_rules.h's
GAME_LIST_CLOSED_VERSION) */
#define TITLES_CLOSED_VERSION 0x8000u

/* what a listed game already says of the Shadowrun prototype: its game
type's engine number (game_engine_shadowrun) and its Delta capability bit
(_delta_capability_shadowrun); titles.c checks both against the game's */
#define TITLES_SHADOWRUN_ENGINE 8
#define TITLES_SHADOWRUN_CAPABILITY_BIT 31

/* a title's key (the site's and the registry's), the name players read,
and a short tag for list rows */
struct title_row
{
	const char *key;
	const char *name;
	const char *tag;
};

/* a title's row (an unknown or out of range one is Halo 1's) */
static inline const struct title_row *titles_row(int title)
{
	static const struct title_row rows[NUMBER_OF_TITLES] =
	{
		{ "unknown", "Halo", "" },
		{ "halo1", "Halo", "" },
		{ "halo2", "Project Ark (Halo 2)", "ARK" },
		{ "halo3", "Project Ark (Halo 3)", "H3" },
		{ "stubbs", "Stubbs the Zombie", "STUB" },
		{ "shadowrun", "Shadowrun", "SR" },
	};

	return &rows[title > TITLE_UNKNOWN && title < NUMBER_OF_TITLES ? title : TITLE_HALO1];
}

/* a title as it is kept: an unknown or out of range one is Halo 1 */
static inline int titles_known(int title)
{
	return title > TITLE_UNKNOWN && title < NUMBER_OF_TITLES ? title : TITLE_HALO1;
}

static inline const char *titles_key(int title)
{
	return titles_row(title)->key;
}

static inline const char *titles_name(int title)
{
	return titles_row(title)->name;
}

static inline const char *titles_tag(int title)
{
	return titles_row(title)->tag;
}

/* the title of a key; 0 for one that is not a title's */
static inline int titles_from_key(const char *key)
{
	int title, index;

	if (!key)
		return TITLE_UNKNOWN;
	for (title = TITLE_HALO1; title < NUMBER_OF_TITLES; title++)
	{
		const char *own = titles_row(title)->key;

		for (index = 0; own[index] && key[index] == own[index]; index++)
			;
		if (!own[index] && !key[index])
			return title;
	}
	return TITLE_UNKNOWN;
}

/* the network version a host of title advertises: Halo 1's as it is, any
other's closed */
static inline unsigned int titles_advertised_version(unsigned int version, int title)
{
	return titles_known(title) == TITLE_HALO1 ? version : (version | TITLES_CLOSED_VERSION) & 0xFFFFu;
}

/* the title of a listed game, by what it already says: its engine number
(an advertisement's, a list's or a broker listing's) and its host's Delta
capabilities (0: not said). Halo 1 unless it is the Shadowrun prototype's.
A list that says the title (the site's text list field 29) is read by
titles_from_key first: Project Ark and Stubbs games say theirs no other way */
static inline int titles_listed_title(int engine, unsigned long capabilities)
{
	if (engine == TITLES_SHADOWRUN_ENGINE || (capabilities >> TITLES_SHADOWRUN_CAPABILITY_BIT & 1ul))
		return TITLE_SHADOWRUN;
	return TITLE_HALO1;
}

/* a listed game's network version as a copy of own title reads it: another
title's game is closed whatever it says, and its own title's has the closed
bit its host set for the other titles taken off (a Halo 1 game's closed bit,
a GOAT H1 host's, stays) */
static inline unsigned int titles_version_for(unsigned int version, int game_title, int own_title)
{
	game_title = titles_known(game_title);
	own_title = titles_known(own_title);
	if (game_title != own_title)
		return version | TITLES_CLOSED_VERSION;
	if (own_title != TITLE_HALO1)
		return version & ~TITLES_CLOSED_VERSION;
	return version;
}

/* what a copy is doing, for presence (the site's titles.py ACTIVITIES):
the name players read, or 0 for one it is not */
static inline const char *titles_activity_name(const char *activity)
{
	static const char *const activities[][2] =
	{
		{ "menus", "Menus" },
		{ "campaign", "Campaign" },
		{ "multiplayer", "Multiplayer" },
		{ "splitscreen", "Split screen" },
	};
	unsigned int index;
	int letter;

	for (index = 0; activity && index < sizeof(activities) / sizeof(activities[0]); index++)
	{
		const char *key = activities[index][0];

		for (letter = 0; key[letter] && activity[letter] == key[letter]; letter++)
			;
		if (!key[letter] && !activity[letter])
			return activities[index][1];
	}
	return 0;
}

/* a friend's status line with their title ("Game \xc2\xb7 activity", the
dot U+00B7): name the site's name for the title (empty: titles_name), key
its key, activity the site's word, detail the friend's game line (empty:
none). 0, and nothing written, for a friend in Halo 1 with nothing to add:
the line stays as it was before titles */
static inline int titles_status_line(char *text, int size, const char *key, const char *name, const char *activity,
	const char *detail)
{
	int title = titles_from_key(key);
	const char *part = detail && detail[0] ? detail : titles_activity_name(activity);
	int written;

	if (size <= 0)
		return 0;
	text[0] = 0;
	if (titles_known(title) == TITLE_HALO1 && !(activity && titles_activity_name(activity) && !(detail && detail[0])))
		return 0;
	if (!name || !name[0])
		name = titles_name(title);
	written = part ? snprintf(text, (size_t)size, "%s \xc2\xb7 %s", name, part) : snprintf(text, (size_t)size, "%s", name);
	if (written < 0)
		text[0] = 0;
	return written >= 0;
}

/* titles.c's: this copy's title, and the network version it advertises as
a host by it */
int title_current(void);
unsigned int title_advertised_version(unsigned int version);

#endif
