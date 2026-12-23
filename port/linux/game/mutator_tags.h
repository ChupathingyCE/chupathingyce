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

/* (scenario_tags_load) a map's tags loaded: none of them edited, so the next
play makes its edits afresh rather than undoing another map's */
void mutator_tags_loaded(void);
/* the edits made undone, in reverse order */
void mutator_tags_undo(void);
/* the last edits undone, then these made: an edit of a tag, element or tag
named that the map has not is passed over (and logged). FALSE, and none
made, when the bytes are not edits or one is not one this build makes */
boolean mutator_tags_play(byte const *edits, long size);
/* how many edits the last play made, and how many it passed over */
long mutator_tags_made(void);
long mutator_tags_passed_over(void);

#endif
