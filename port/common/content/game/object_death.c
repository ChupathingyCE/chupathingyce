/*
OBJECT_DEATH.C

What a unit of a group does as it dies, from a mutator's [death]
(docs/mutators.md): an effect played at it, and its body no longer drawn, as
if it were taken away (a paintball game's player teleported out). It comes as
a tag edit of its own kind (mutator_tags.c), so that a game's is played on
every machine; each machine kills the units the host says died (unit_died),
so each plays the effect and hides the body itself.

The body is only hidden: it is still there for what follows a death (the dead
player's camera, the weapons dropped by it, the garbage collection that takes
it away later), as the stock game has it. A body taken away does not also go
limp: unit_died asks before it hands the body to ragdolls.c.

Ported from GulchCE's object_death.c, whose engine calls this tree has with
the same signatures.
*/

#include "cseries.h"
#include "cseries/errors.h"
#include "cache/cache_files.h"
#include "effects/effects.h"
#include "objects/objects.h"
#include "tag_files/tag_groups.h"

#include "../../../linux/game/object_death.h"

#include <stdio.h>

#ifdef HALO_PORT_MUTATORS

/* ---------- constants */

enum
{
	/* the unit definitions a death is made for (a map has a few) */
	MAXIMUM_DEATH_DEFINITIONS = 64,
};

/* ---------- structures */

struct object_death_definition
{
	long definition_index;
	long effect_index;
	boolean vanish;
};

/* ---------- globals */

static struct
{
	struct object_death_definition deaths[MAXIMUM_DEATH_DEFINITIONS];
	short count;
} object_death;

/* ---------- public code */

void object_death_clear(void)
{
	object_death.count = 0;
}

boolean object_death_add(long group_tag, long effect_index, boolean vanish, char *reason, unsigned long size)
{
	struct tag_iterator iterator;
	long definition_index;
	short found = 0;

	tag_iterator_new(&iterator, group_tag);
	while ((definition_index = tag_iterator_next(&iterator)) != NONE)
	{
		struct object_death_definition *death = NULL;
		short index;

		for (index = 0; index < object_death.count; index++)
			if (object_death.deaths[index].definition_index == definition_index)
				death = &object_death.deaths[index];
		if (!death)
		{
			if (object_death.count == MAXIMUM_DEATH_DEFINITIONS)
			{
				if (reason && size)
					snprintf(reason, (size_t)size, "more than %d kinds of unit die so", MAXIMUM_DEATH_DEFINITIONS);
				return FALSE;
			}
			death = &object_death.deaths[object_death.count++];
			death->definition_index = definition_index;
		}
		death->effect_index = effect_index;
		death->vanish = vanish;
		found++;
	}
	if (!found)
	{
		if (reason && size)
			snprintf(reason, (size_t)size, "the map has no unit of the group");
		return FALSE;
	}
	return TRUE;
}

boolean object_death_found(long unit_index)
{
	struct object_datum *unit;
	short index;

	if (!object_death.count)
		return FALSE;
	unit = object_get(unit_index);
	if (!unit)
		return FALSE;
	for (index = 0; index < object_death.count; index++)
	{
		struct object_death_definition const *death = &object_death.deaths[index];

		if (death->definition_index != unit->definition_index)
			continue;
		if (death->effect_index != NONE)
			effect_new_from_object(death->effect_index, NONE, unit_index, NONE, 1.f, 1.f, NULL, NULL);
		if (death->vanish)
			object_set_visibility(unit_index, FALSE);
		return death->vanish;
	}
	return FALSE;
}

#endif
