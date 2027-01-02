/*
MAIN_HALO2_SHELL.H

(ours) Halo 2's native engine in the real program, after shell_initialize
(main_halo2_shell.c): the title table's run for the native Halo 2 title.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __MAIN_HALO2_SHELL_H
#define __MAIN_HALO2_SHELL_H
#pragma once

#ifdef HALO_HALO2

/* a local game in the window until it is closed (or the lab's frame
count): TRUE once it has run, whether the map played or not (the reason
in debug.txt), so the program ends after it rather than playing Halo 1 */
boolean main_halo2_shell_run(void);

#endif

#endif
