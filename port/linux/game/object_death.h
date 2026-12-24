/*
OBJECT_DEATH.H

What a unit of a group does as it dies (object_death.c), from a mutator's
[death] (docs/mutators.md).
*/

#ifndef OBJECT_DEATH_H
#define OBJECT_DEATH_H

#include "cseries.h"

/* ---------- prototypes/OBJECT_DEATH.C */

/* (mutator_tags.c) no unit dies so: a new game's deaths are made again */
void object_death_clear(void);
/* (mutator_tags.c) the units of the group die so: the effect (NONE for none)
played at each as it dies, and its body taken away (vanish) or left. FALSE
(said into reason) where the map has no unit of the group */
boolean object_death_add(long group_tag, long effect_index, boolean vanish, char *reason, unsigned long size);
/* (unit_died) a unit has died: its death played if a mutator has one for it.
Whether its body was taken away, so that it does not also go limp (ragdolls) */
boolean object_death_found(long unit_index);

#endif
