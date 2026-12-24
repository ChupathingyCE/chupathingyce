/*
EXPLOSION_DECALS.H

The decal every explosion leaves (explosion_decals.c), from a mutator's
[explosion] (docs/mutators.md).
*/

#ifndef EXPLOSION_DECALS_H
#define EXPLOSION_DECALS_H

#include "cseries.h"
#include "math/real_math.h"

/* ---------- prototypes/EXPLOSION_DECALS.C */

/* (mutator_tags.c) no explosion leaves one: a new game's is made again */
void explosion_decal_clear(void);
/* (mutator_tags.c) every explosion leaves the decal, drawn at its radius
scaled to the blast's: decal_radius is the decal's own, its larger bound */
void explosion_decal_add(long decal_index, real decal_radius);
/* (effect_generate_part, a damage part) an explosion of the damage effect at
point, facing forward (out of what it hit): the decal left there, and on the
ground below one that does not face up */
void explosion_decal_found(long damage_definition_index, real_point3d const *point, real_vector3d const *forward);

#endif
