/*
ARK_NAMES.H

The one place Project Ark's name is spelled for players: the setup screen's
Play list, its tag there, and its messages all use these. Renaming the mode
is a change to these lines alone (no other file spells it).
*/

#ifndef ARK_NAMES_H
#define ARK_NAMES_H

/* the mode's name as players see it */
#define ARK_MODE_DISPLAY_NAME "Project Ark: Stage 1"

/* its short tag in the Play list (four letters at most) */
#define ARK_MODE_DISPLAY_TAG "ARK"

/* whether the mode is offered at all: 0 until it plays (its levels come in
the following steps), so a build never lists a mode with nothing in it.
A local build may set it with -DARK_MODE_PLAYABLE=1 to try the setup
screen's row */
#ifndef ARK_MODE_PLAYABLE
#define ARK_MODE_PLAYABLE 0
/* Halo 3 in the mode, the same way: its name and tag in the Play list, and
whether its row is offered (0 until its levels play; a local build may set
-DARK_HALO3_PLAYABLE=1 to try the row. HALO_PACK_MENUS=halo3 picks it in any
build with the mode, for development: docs/ark-halo3.md) */
#define ARK_HALO3_DISPLAY_NAME "Halo 3 (early look)"
#define ARK_HALO3_DISPLAY_TAG "H3"
#ifndef ARK_HALO3_PLAYABLE
#define ARK_HALO3_PLAYABLE 0
#endif

#endif

/* Halo 3 in the mode, the same way: its name and tag in the Play list, and
whether its row is offered (0 until its levels play; a local build may set
-DARK_HALO3_PLAYABLE=1 to try the row. HALO_PACK_MENUS=halo3 picks it in any
build with the mode, for development: docs/ark-halo3.md) */
#define ARK_HALO3_DISPLAY_NAME "Halo 3 (early look)"
#define ARK_HALO3_DISPLAY_TAG "H3"
#ifndef ARK_HALO3_PLAYABLE
#define ARK_HALO3_PLAYABLE 0
#endif

#endif
