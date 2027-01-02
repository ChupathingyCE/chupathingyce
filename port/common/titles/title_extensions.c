/*
TITLE_EXTENSIONS.C

(ours) The title table (title_extensions.h).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <ctype.h>
#include <stddef.h>

#include "title_extensions.h"
#include "titles.h"

const char *config_string(const char *name); /* port_config.c */
void platform_log(char const *format, ...);
#ifdef HALO_HALO2
int halo2_mode_game(void); /* port/linux/game/halo2_mode.c */
unsigned char main_halo2_shell_run(void); /* source/main/main_halo2_shell.c */
#endif
#if !defined(HALO_SERVER)
void platform_quit_game(const char *why); /* sdl_platform.c */
#endif

/* ---------- private code */

#ifdef HALO_HALO2
static int title_extensions_halo2_native_run(void)
{
	return main_halo2_shell_run() != 0;
}

static int title_extensions_ark_active(void)
{
	return halo2_mode_game() != 0;
}
#endif

/* (a pick's id, its case aside) */
static int title_extensions_same(const char *a, const char *b)
{
	for (; *a && *b; a++, b++)
	{
		if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
			return 0;
	}
	return !*a && !*b;
}

static int title_extensions_halo1_active(void)
{
	return 1;
}

static const struct title_extension title_extensions[] =
{
#ifdef HALO_HALO2
	{ TITLE_HALO2, TITLE_EXTENSIONS_HALO2_NATIVE_ID, "Halo 2 (native)", title_extensions_halo2_native,
		title_extensions_halo2_native_run },
	/* (its title is halo2_mode_game's: title_current) */
	{ TITLE_UNKNOWN, "ark", "Project Ark", title_extensions_ark_active, NULL },
#endif
	{ TITLE_HALO1, "halo1", "Halo", title_extensions_halo1_active, NULL },
};

/* ---------- public code */

int title_extensions_halo2_native(void)
{
#ifdef HALO_HALO2
	const char *pick = config_string("game.pack_menus");

	return pick && title_extensions_same(pick, TITLE_EXTENSIONS_HALO2_NATIVE_ID);
#else
	return 0;
#endif
}

const struct title_extension *title_extensions_current(void)
{
	size_t index;

	for (index = 0; index + 1 < sizeof(title_extensions) / sizeof(*title_extensions); index++)
	{
		if (title_extensions[index].active())
			return &title_extensions[index];
	}
	return &title_extensions[index];
}

int title_extensions_run(void)
{
	const struct title_extension *extension = title_extensions_current();

	if (!extension->run)
		return 0;
	platform_log("titles: %s runs its own loop under the shell", extension->name);
	if (!extension->run())
		return 0;
#if !defined(HALO_SERVER)
	/* the end, as Halo 1's quits end. (Not Halo 1's shell_dispose: no
	quit of Halo 1's reaches it either, and it halts on its own, with no
	other title run, freeing the sound cache's block array: measured 01-02.
	The title switch gives Halo 1's ranges back empty, which only it would
	notice) */
	platform_quit_game("titles: the title's loop ended");
#endif
	return 1;
}
