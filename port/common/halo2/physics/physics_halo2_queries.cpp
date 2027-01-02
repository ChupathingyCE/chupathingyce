/*
PHYSICS_HALO2_QUERIES.CPP

What the game asks the physics world outside a step: a segment's first
hit, whether a pill fits somewhere, waking what lies in a box, and the
closest points of two bodies. And phantoms, the volumes that know what is
inside them.

What each answers is read from where the game calls it (kirklandsig/halo2-decompiled
3768648: K/include/physics/game_physlib_world.h, physlib_contact_queries.h,
the callers in K/src/vehicles/ and K/src/characters/) and
K/src/physics/physlib_phantom_forces.cpp for the phantoms.

SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-FileCopyrightText: Halo 2's game code as decompiled by kirklandsig (halo2-decompiled)
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <float.h>
#include <string.h>

#include "physics_halo2_internal.h"

/* the bodies a query of a body in layer would meet: that layer's mask
(-1: every layer), not those of excluded_object */
static void query_filter(struct rukus_query_filter *filter, int layer, int excluded_object)
{
	rukus_query_filter_init(filter);
	filter->layers = layer >= 0 ? halo2_physics_layer_collides(layer) : 0;
	filter->ignore_system_group = halo2_physics_object_group(excluded_object, 0);
}

extern "C" int halo2_physics_ray(float const from[3], float const to[3], int layer, int excluded_object,
	struct halo2_physics_hit *hit)
{
	if (!halo2_physics.world)
		return 0;
	float origin[3], direction[3];
	float along[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] };
	halo2_to_metres(from, origin, 3);
	halo2_to_metres(along, direction, 3);
	struct rukus_query_filter filter;
	query_filter(&filter, layer, excluded_object);
	struct rukus_hit found;
	if (!rukus_world_ray_hit(halo2_physics.world, origin, direction, &filter, &found))
		return 0;
	if (hit)
	{
		hit->fraction = found.fraction;
		halo2_to_units(found.point, hit->point, 3);
		memcpy(hit->normal, found.normal, sizeof(hit->normal));
		hit->body = found.body;
		hit->user = found.user;
		hit->surface = found.surface;
	}
	return 1;
}

/* physlib_shape_has_contact (K game_physlib_world.h): a shape with its own
filter key, placed so, against every body its layer meets outside the
excluded object. */
extern "C" int halo2_physics_pill_overlaps(float const a[3], float const b[3], float radius, int layer,
	int excluded_object, int *bodies, int most)
{
	if (!halo2_physics.world)
		return 0;
	float ma[3], mb[3], position[3], rotation[4];
	halo2_to_metres(a, ma, 3);
	halo2_to_metres(b, mb, 3);
	rukus_shape *shape = rukus_shape_capsule_between(ma, mb, radius * halo2_physics.metres, nullptr, position, rotation);
	if (!shape)
		return 0;
	struct rukus_query_filter filter;
	query_filter(&filter, layer, excluded_object);
	int scratch[64];
	int count = rukus_world_overlap(halo2_physics.world, shape, position, rotation, &filter,
		bodies ? bodies : scratch, bodies ? most : 64);
	rukus_shape_release(shape);
	return count;
}

/* (ours) the clear-position query's two questions, which the game's
physlib_component_find_clear_position (K physlib_components.cpp @retail
0x1d48f0) asks its library with a shape volume and a bounds volume. What
the seam guarantees:
- halo2_physics_body_overlaps: the body's own shape (every part, as made)
  placed at position and rotation, in place of where the body is, tested
  against every body that layer's mask meets, leaving out
  excluded_object's bodies (the body itself is one of them when it is that
  object's). A count of 0 means the shape fits there. The test is Rukus's
  rukus_world_overlap: touching counts as overlapping (no tolerance), so a
  shape resting exactly on a floor does not fit; a spot a hair above it
  does. The body is not moved and nothing wakes.
- halo2_physics_ray_ignoring: halo2_physics_ray, also passing through one
  body (ignored_body, -1 none), which is how a caller leaves out its own
  body while excluded_object names another object. */
extern "C" int halo2_physics_body_overlaps(int body, float const position[3], float const rotation[4], int layer,
	int excluded_object, int *bodies, int most)
{
	struct halo2_body_note const *note = halo2_physics_note_get(body);
	if (!note || !note->shape)
		return 0;
	float at[3];
	halo2_to_metres(position, at, 3);
	struct rukus_query_filter filter;
	query_filter(&filter, layer, excluded_object);
	int scratch[64];
	return rukus_world_overlap(halo2_physics.world, note->shape, at, rotation, &filter,
		bodies ? bodies : scratch, bodies ? most : 64);
}

extern "C" int halo2_physics_ray_ignoring(float const from[3], float const to[3], int layer, int excluded_object,
	int ignored_body, struct halo2_physics_hit *hit)
{
	if (!halo2_physics.world)
		return 0;
	float origin[3], direction[3];
	float along[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] };
	halo2_to_metres(from, origin, 3);
	halo2_to_metres(along, direction, 3);
	struct rukus_query_filter filter;
	query_filter(&filter, layer, excluded_object);
	filter.ignore_body = halo2_physics_note_get(ignored_body) ? ignored_body : -1;
	struct rukus_hit found;
	if (!rukus_world_ray_hit(halo2_physics.world, origin, direction, &filter, &found))
		return 0;
	if (hit)
	{
		hit->fraction = found.fraction;
		halo2_to_units(found.point, hit->point, 3);
		memcpy(hit->normal, found.normal, sizeof(hit->normal));
		hit->body = found.body;
		hit->user = found.user;
		hit->surface = found.surface;
	}
	return 1;
}

/* physlib_wake_objects_in_bounds (K game_physlib_world.h): what rests on a
surface that breaks falls */
extern "C" int halo2_physics_wake_in_box(float const low[3], float const high[3])
{
	if (!halo2_physics.world)
		return 0;
	float ml[3], mh[3];
	halo2_to_metres(low, ml, 3);
	halo2_to_metres(high, mh, 3);
	struct rukus_query_filter filter;
	rukus_query_filter_init(&filter);
	int bodies[256];
	return rukus_world_bodies_in_box(halo2_physics.world, ml, mh, &filter, bodies, 256, 1);
}

/* physlib_components_find_closest_points (K physlib_contact_queries.h):
FLT_MAX when no pair reports a point */
extern "C" float halo2_physics_closest(int body_a, int body_b, float most, float point_a[3], float point_b[3])
{
	if (!halo2_physics_note_get(body_a) || !halo2_physics_note_get(body_b))
		return FLT_MAX;
	float pa[3], pb[3];
	float distance = rukus_body_closest(halo2_physics.world, body_a, body_b, most * halo2_physics.metres, pa, pb);
	if (distance > most * halo2_physics.metres)
		return FLT_MAX;
	if (point_a)
		halo2_to_units(pa, point_a, 3);
	if (point_b)
		halo2_to_units(pb, point_b, 3);
	return distance * halo2_physics.units;
}

/* ---------- phantoms */

/* A phantom sees what its layer meets (everything that moves: never the
level, nor another phantom). How it pushes what is inside it stays the
game's (physlib_phantom_forces.cpp), on those bodies' velocities. */
extern "C" int halo2_physics_phantom_box(float const low[3], float const high[3], float const position[3],
	float const rotation[4], int object_index, unsigned int user)
{
	if (!halo2_physics.world)
		return -1;
	struct rukus_phantom_desc desc;
	rukus_phantom_desc_init(&desc);
	halo2_to_metres(low, desc.low, 3);
	halo2_to_metres(high, desc.high, 3);
	halo2_to_metres(position, desc.position, 3);
	if (rotation)
		memcpy(desc.rotation, rotation, sizeof(desc.rotation));
	desc.layer = HALO2_LAYER_PHANTOM;
	desc.user = user;
	desc.system_group = halo2_physics_object_group(object_index, 0);
	int id = rukus_phantom_create(halo2_physics.world, &desc);
	if (id < 0)
		return -1;
	struct halo2_body_note *note = halo2_physics_note(id);
	if (!note)
	{
		rukus_body_destroy(halo2_physics.world, id);
		return -1;
	}
	note->used = 1;
	note->moving = 0;
	note->phantom = 1;
	return id;
}

extern "C" int halo2_physics_phantom_overlaps(int phantom, int *bodies, int most)
{
	struct halo2_body_note const *note = halo2_physics_note_get(phantom);
	if (!note || !note->phantom)
		return 0;
	return rukus_phantom_overlaps(halo2_physics.world, phantom, bodies, most);
}
