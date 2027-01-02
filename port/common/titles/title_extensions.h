/*
TITLE_EXTENSIONS.H

(ours) The title table (docs: the H2 engine design, section 1): the games
the one engine runs, each an extension picked once a run at start-up. An
extension with its own loop runs it after shell_initialize, in place of
Halo 1's main_loop, so every title has the shell, Delta, the Guide's host,
input, config.toml and the platform. One without (Halo 1, and Project
Ark's modes, which build their levels for Halo 1's engine) plays in Halo
1's main_loop as before.

The rows, in the order they are asked:
- Halo 2 native (Kirk's game code: source/main/main_halo2.c): the
  "halo2_native" pick (game.pack_menus: the launcher's row, --mode,
  HALO_PACK_MENUS). A testing choice beside Project Ark's Halo 2 mode.
- Project Ark (Halo 2, Halo 3, Halo 3: ODST on Halo 1's engine):
  halo2_mode_game().
- Halo 1: everything else.

The headless lab run (HALO_H2_ENGINE) stays before shell_initialize, as the
tests start it.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef TITLE_EXTENSIONS_H
#define TITLE_EXTENSIONS_H

/* the native Halo 2 pick's id (game.pack_menus) */
#define TITLE_EXTENSIONS_HALO2_NATIVE_ID "halo2_native"

struct title_extension
{
	/* its title (titles.h) and the pick's id */
	int title;
	const char *key;
	const char *name;
	/* whether it is this run's */
	int (*active)(void);
	/* its own loop after shell_initialize (NULL: Halo 1's main_loop) */
	int (*run)(void);
};

/* this run's row (Halo 1's when no other is active) */
const struct title_extension *title_extensions_current(void);
/* the current row's own loop run: 1 if it ran (the program then ends), 0
for Halo 1's main_loop to run */
int title_extensions_run(void);
/* whether this run plays the native Halo 2 title (read each time: the
launcher may pick it after the start) */
int title_extensions_halo2_native(void);

#endif
