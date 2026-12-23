/*
MUTATOR_TAGS.H

A mutator's tag edits (mutator_tags.c): the values a mutator sets in the tags
of the map a game plays, after the map has loaded and been checked, before
any of its objects is made.
*/

#ifndef MUTATOR_TAGS_H
#define MUTATOR_TAGS_H

#include "cseries.h"

/* ---------- prototypes/MUTATOR_TAGS.C */

/* (scenario_tags_load) a map's tags loading: the last game's edits are not in
these tags, so they are forgotten rather than undone into memory that is no
longer the map's. Hooked once before the three load paths (MCC, Custom
Edition and Xbox) branch */
void mutator_tags_loaded(void);
/* (scenario_tags_unload) the map's tags going: the same */
void mutator_tags_unloaded(void);
/* the edits made undone, in reverse order */
void mutator_tags_undo(void);
/* the last edits undone, then these made: an edit of a tag, element or tag
named that the map has not is passed over (and logged). FALSE, and none
made, when the bytes are not edits or one is not one this build makes */
boolean mutator_tags_play(byte const *edits, long size);
/* how many edits the last play made, and how many it passed over */
long mutator_tags_made(void);
long mutator_tags_passed_over(void);
/* (game.c's new game) the mutators this game plays, their edits made in the
map's tags: none in a network game or on the main menu's map */
void mutators_new_game(void);

#endif
