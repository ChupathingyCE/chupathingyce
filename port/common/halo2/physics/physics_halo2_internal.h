/*
PHYSICS_HALO2_INTERNAL.H

What the seam's own units share: the one world, the profile, and a note
per body. Not included outside this folder.

SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef PHYSICS_HALO2_INTERNAL_H
#define PHYSICS_HALO2_INTERNAL_H

#include "physics_halo2.h"
#include "rukus.h"

/* the filter group of a fallen biped's bodies (K
physlib_rigid_body_factory.cpp k_fallen_body_filter_group) */
#define HALO2_FALLEN_GROUP 0x802u

struct halo2_body_note
{
	unsigned char used;
	unsigned char moving;
	unsigned char no_gravity;
	unsigned char phantom;
	/* the body's shape, a reference of the seam's own (NULL for the level
	and phantoms): the clear-position query places it elsewhere (ours) */
	rukus_shape *shape;
};

struct halo2_physics_state
{
	rukus_world *world;
	struct rukus_profile profile;
	/* metres per world unit, and its inverse */
	float metres, units;
	float gravity;
	struct halo2_physics_events events;
	int level_body;
	int level_triangles;
	struct halo2_body_note *notes;
	int note_count, note_room;
};

extern struct halo2_physics_state halo2_physics;

/* (world units to metres and back, n values) */
static inline void halo2_to_metres(float const *in, float *out, int n)
{
	for (int k = 0; k < n; k++)
		out[k] = in[k] * halo2_physics.metres;
}

static inline void halo2_to_units(float const *in, float *out, int n)
{
	for (int k = 0; k < n; k++)
		out[k] = in[k] * halo2_physics.units;
}

/* the note of a body made, grown as needed; NULL out of memory */
struct halo2_body_note *halo2_physics_note(int body);
struct halo2_body_note *halo2_physics_note_get(int body);

/* the filter group (Rukus's system group) of an object's bodies: its
index + 1, a fallen biped's 0x802, none for -1 */
unsigned int halo2_physics_object_group(int object_index, int fallen);

#endif
