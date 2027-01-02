/*
PHYSICS_HALO2_WORLD.CPP

The seam's world: one per loaded structure BSP, the game's collision
filter, the level as one fixed body, contacts and their materials, the
step with the game's gravity, and the events after it.

From Bungie's game side of Halo 2's physics as kirklandsig decompiled it
(kirklandsig/halo2-decompiled 3768648): K/src/physics/physlib_world_creation.cpp,
physlib_bsp_lifecycle.cpp, physlib_bsp_rigid_body.cpp,
physlib_bsp_surface_shapes.cpp, physlib_bsp_surface_keys.cpp,
physlib_world_step.cpp, physlib_components.cpp and physlib_material_pair.cpp,
cited per function. The library side (K/src/physics_library/) is never
read: Rukus answers for it.

C in a .cpp: built with Rukus's callers (the manifest's halo2-jolt set,
the host's ABI), as README.md says.

SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-FileCopyrightText: Halo 2's game code as decompiled by kirklandsig (halo2-decompiled)
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "physics_halo2_internal.h"

struct halo2_physics_state halo2_physics = { nullptr };

/* ---------- the collision filter */

/* The pairs of layers that pass through each other, in the order
physlib_world_create (@retail 0x1c2d40) disables them after it lets all 32
layers meet. Each works both ways. */
static const unsigned char filter_apart[][2] = {
	{ HALO2_LAYER_CRATE_LOW_LEVEL, HALO2_LAYER_CREATURE },
	{ HALO2_LAYER_CRATE_LOW_LEVEL, HALO2_LAYER_BIPED },
	{ HALO2_LAYER_CRATE_LOW_LEVEL, HALO2_LAYER_VEHICLE },
	{ HALO2_LAYER_CRATE_LOW_LEVEL, HALO2_LAYER_UNASSIGNED },
	{ HALO2_LAYER_CRATE_LOW_LEVEL, HALO2_LAYER_VEHICLE_NO_LEVEL },
	{ HALO2_LAYER_CREATURE, HALO2_LAYER_CREATURE },
	{ HALO2_LAYER_CREATURE, HALO2_LAYER_BIPED },
	{ HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_BIPED_FALLEN },
	{ HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_BIPED_DEPLETED },
	{ HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_BIPED },
	{ HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_CREATURE },
	{ HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_VEHICLE },
	{ HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_UNASSIGNED },
	{ HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_CRATE_LOW_LEVEL },
	{ HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_CRATE_MID_LEVEL },
	{ HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_VEHICLE_NO_LEVEL },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_BIPED_FALLEN },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_BIPED_DEPLETED },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_BIPED },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_CREATURE },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_VEHICLE },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_UNASSIGNED },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_CRATE_LOW_LEVEL },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_CRATE_MID_LEVEL },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_CRATE_HIGH_LEVEL },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_VEHICLE_NO_LEVEL },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_MACHINE_KEYFRAMED },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_MACHINE },
	{ HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_MACHINE_NO_LEVEL },
	{ HALO2_LAYER_VEHICLE_NO_LEVEL, HALO2_LAYER_FIXED },
	{ HALO2_LAYER_MACHINE_KEYFRAMED, HALO2_LAYER_MACHINE_KEYFRAMED },
	{ HALO2_LAYER_MACHINE_KEYFRAMED, HALO2_LAYER_FIXED },
	{ HALO2_LAYER_MACHINE_NO_LEVEL, HALO2_LAYER_FIXED },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_BIPED_DEPLETED },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_BIPED_FALLEN },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_BIPED },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_VEHICLE },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_UNASSIGNED },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_CRATE_MID_LEVEL },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_CRATE_HIGH_LEVEL },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_CRATE_LOW_LEVEL },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_CREATURE },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_MACHINE_KEYFRAMED },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_MACHINE },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_MACHINE_NO_LEVEL },
	{ HALO2_LAYER_OVERRIDE, HALO2_LAYER_VEHICLE_NO_LEVEL },
	{ HALO2_LAYER_UNASSIGNED, HALO2_LAYER_BIPED },
	/* (ours, not the game's: phantoms are the library's volumes, which
	never meet the level's fixed body or each other) */
	{ HALO2_LAYER_PHANTOM, HALO2_LAYER_PHANTOM },
	{ HALO2_LAYER_PHANTOM, HALO2_LAYER_FIXED },
};

static void filter_make(unsigned int collides[RUKUS_LAYERS])
{
	for (int layer = 0; layer < RUKUS_LAYERS; layer++)
		collides[layer] = 0xffffffffu;
	for (size_t k = 0; k < sizeof(filter_apart) / sizeof(filter_apart[0]); k++)
	{
		int a = filter_apart[k][0], b = filter_apart[k][1];
		collides[a] &= ~(1u << b);
		collides[b] &= ~(1u << a);
	}
}

extern "C" unsigned int halo2_physics_layer_collides(int layer)
{
	unsigned int collides[RUKUS_LAYERS];

	if (layer < 0 || layer >= RUKUS_LAYERS)
		return 0;
	filter_make(collides);
	return collides[layer];
}

/* ---------- body notes */

struct halo2_body_note *halo2_physics_note(int body)
{
	if (body < 0)
		return nullptr;
	if (body >= halo2_physics.note_room)
	{
		int room = halo2_physics.note_room ? halo2_physics.note_room : 256;
		while (room <= body)
			room *= 2;
		struct halo2_body_note *grown = (struct halo2_body_note *)realloc(halo2_physics.notes, (size_t)room * sizeof(*grown));
		if (!grown)
			return nullptr;
		memset(grown + halo2_physics.note_room, 0, (size_t)(room - halo2_physics.note_room) * sizeof(*grown));
		halo2_physics.notes = grown;
		halo2_physics.note_room = room;
	}
	if (body >= halo2_physics.note_count)
		halo2_physics.note_count = body + 1;
	return &halo2_physics.notes[body];
}

struct halo2_body_note *halo2_physics_note_get(int body)
{
	if (body < 0 || body >= halo2_physics.note_count || !halo2_physics.notes[body].used)
		return nullptr;
	return &halo2_physics.notes[body];
}

/* Bodies in the same filter group never meet: an object's is its slot + 1,
and a fallen biped's bodies share 0x802 (physlib_component_create_rigid_body
@retail 0x1d70d0). */
unsigned int halo2_physics_object_group(int object_index, int fallen)
{
	if (fallen)
		return HALO2_FALLEN_GROUP;
	if (object_index < 0)
		return 0;
	return ((unsigned int)object_index & 0xffffu) + 1u;
}

/* ---------- contacts */

static bool is_level(struct rukus_body_info const *side)
{
	return side->body == halo2_physics.level_body && halo2_physics.level_body >= 0;
}

static void side_values(struct rukus_body_info const *side, float *friction, float *restitution)
{
	if (is_level(side))
	{
		*friction = 1.f;
		*restitution = 0.f;
		if (halo2_physics.events.surface_material)
			halo2_physics.events.surface_material(halo2_physics.events.context, side->surface, friction, restitution);
		return;
	}
	if (side->has_material)
	{
		*friction = side->material.friction;
		*restitution = side->material.restitution;
		return;
	}
	*friction = side->friction;
	*restitution = side->restitution;
}

/* A contact with the level takes the surface's own material; the profile
has combined the rest (each side's part material, else its body's, as the
square root of their product, and the vehicle rule):
physlib_combine_contact_materials @retail 0x277ec0. */
static void contact(void *, struct rukus_contact const *c, float *friction, float *restitution)
{
	if (!is_level(&c->a) && !is_level(&c->b))
		return;
	float fa, ra, fb, rb;
	side_values(&c->a, &fa, &ra);
	side_values(&c->b, &fb, &rb);
	*friction = sqrtf(fa * fb);
	*restitution = sqrtf(ra * rb);
}

/* A level surface that is gone (a broken pane) is not touched
(physlib_bsp_filter_surface_keys @retail 0x1eece0). */
static int allow(void *, struct rukus_body_info const *a, struct rukus_body_info const *b)
{
	if (!halo2_physics.events.surface_active)
		return 1;
	if (is_level(a))
		return halo2_physics.events.surface_active(halo2_physics.events.context, a->surface);
	if (is_level(b))
		return halo2_physics.events.surface_active(halo2_physics.events.context, b->surface);
	return 1;
}

/* ---------- the listener, in the game's units */

static void on_contact_added(void *, struct rukus_contact const *c)
{
	struct halo2_physics_events const *e = &halo2_physics.events;
	if (!e->contact_added)
		return;
	float point[3];
	halo2_to_units(c->point, point, 3);
	e->contact_added(e->context, c->a.body, c->b.body, c->a.surface, c->b.surface, point, c->normal,
		c->closing_speed * halo2_physics.units);
}

static void on_contact_removed(void *, int a, int b)
{
	if (halo2_physics.events.contact_removed)
		halo2_physics.events.contact_removed(halo2_physics.events.context, a, b);
}

static void on_body_removed(void *, int body, unsigned int user)
{
	if (halo2_physics.events.body_removed)
		halo2_physics.events.body_removed(halo2_physics.events.context, body, user);
}

static void on_activation(void *, int body, unsigned int user, int awake)
{
	if (halo2_physics.events.activation)
		halo2_physics.events.activation(halo2_physics.events.context, body, user, awake);
}

static void on_phantom_enter(void *, int phantom, int body)
{
	if (halo2_physics.events.phantom_enter)
		halo2_physics.events.phantom_enter(halo2_physics.events.context, phantom, body);
}

static void on_phantom_leave(void *, int phantom, int body)
{
	if (halo2_physics.events.phantom_leave)
		halo2_physics.events.phantom_leave(halo2_physics.events.context, phantom, body);
}

/* ---------- the level */

/* Each structure surface is a polygon: its edges walked once from the
first, each giving the vertex on the surface's side
(c_vertex_shape::c_vertex_shape @retail 0x1edd00). A polygon of n sides is
n - 2 triangles, a fan, turned to face along the surface's plane. The last
surface is left out when it carries the excluded flag
(c_physlib_level_surface_collection::next_key @retail 0x1ef6d0). */
static int level_body_make(struct halo2_physics_level const *level)
{
	if (!level || level->surface_count <= 0 || level->vertex_count <= 0 || !level->surfaces || !level->edges ||
		!level->vertices)
		return -1;
	int count = level->surface_count;
	if (level->surfaces[count - 1].flags & HALO2_SURFACE_EXCLUDED_FLAG)
		count--;

	float *vertices = (float *)malloc((size_t)level->vertex_count * 3 * sizeof(float));
	int room = 0, triangles = 0;
	int *corners = nullptr;
	unsigned int *keys = nullptr;
	if (!vertices)
		return -1;
	for (int v = 0; v < level->vertex_count; v++)
		halo2_to_metres(level->vertices[v].position, &vertices[3 * v], 3);

	for (int s = 0; s < count; s++)
	{
		struct halo2_collision_surface const *surface = &level->surfaces[s];
		int polygon[64], sides = 0;
		int edge = surface->first_edge_index, first = edge;

		do
		{
			if (edge < 0 || edge >= level->edge_count || sides == 64)
			{
				sides = 0;
				break;
			}
			struct halo2_collision_edge const *e = &level->edges[edge];
			int side = e->surfaces[1] == s;
			int vertex = e->vertices[side];
			if (vertex >= level->vertex_count)
			{
				sides = 0;
				break;
			}
			polygon[sides++] = vertex;
			edge = e->next[side];
		} while (edge != first);
		if (sides < 3)
			continue;

		/* (the plane's normal, the high bit of its index reversing it) */
		float normal[3] = { 0.f, 0.f, 0.f };
		int plane = surface->plane_index & 0x7fff;
		if (level->planes && plane < level->plane_count)
		{
			float sign = (surface->plane_index & 0x8000) ? -1.f : 1.f;
			normal[0] = sign * level->planes[plane].i;
			normal[1] = sign * level->planes[plane].j;
			normal[2] = sign * level->planes[plane].k;
		}
		if (triangles + sides - 2 > room)
		{
			int grown_room = room ? room * 2 : 4096;
			while (grown_room < triangles + sides - 2)
				grown_room *= 2;
			int *grown_corners = (int *)realloc(corners, (size_t)grown_room * 3 * sizeof(int));
			if (grown_corners)
				corners = grown_corners;
			unsigned int *grown_keys = (unsigned int *)realloc(keys, (size_t)grown_room * sizeof(unsigned int));
			if (grown_keys)
				keys = grown_keys;
			if (!grown_corners || !grown_keys)
			{
				free(vertices);
				free(corners);
				free(keys);
				return -1;
			}
			room = grown_room;
		}
		for (int k = 1; k + 1 < sides; k++)
		{
			int a = polygon[0], b = polygon[k], c = polygon[k + 1];
			float const *pa = &vertices[3 * a], *pb = &vertices[3 * b], *pc = &vertices[3 * c];
			float u[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] };
			float w[3] = { pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2] };
			float n[3] = { u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0] };
			if (n[0] * normal[0] + n[1] * normal[1] + n[2] * normal[2] < 0.f)
			{
				int swap = b;
				b = c;
				c = swap;
			}
			corners[3 * triangles] = a;
			corners[3 * triangles + 1] = b;
			corners[3 * triangles + 2] = c;
			keys[triangles] = HALO2_LEVEL_KEY_STRUCTURE_SURFACE | ((unsigned int)s & HALO2_LEVEL_KEY_INDEX_MASK);
			triangles++;
		}
	}

	int body = -1;
	if (triangles > 0)
	{
		struct rukus_mesh_options options;
		memset(&options, 0, sizeof(options));
		options.piece_triangles = 4096;
		options.surface = keys;
		rukus_shape *shape = rukus_shape_mesh(vertices, level->vertex_count, corners, triangles, &options);
		if (shape)
		{
			/* The level's fixed body: layer 1, no object
			(physlib_bsp_create_fixed_body @retail 0x1c3b70). */
			struct rukus_body_desc desc;
			rukus_body_desc_init(&desc);
			desc.shape = shape;
			desc.motion = RUKUS_STATIC;
			desc.layer = HALO2_LAYER_FIXED;
			desc.friction = 1.f;
			desc.restitution = 0.f;
			desc.user = 0xffffffffu;
			body = rukus_body_create(halo2_physics.world, &desc);
			rukus_shape_release(shape);
			if (body >= 0)
			{
				struct halo2_body_note *note = halo2_physics_note(body);
				if (note)
					note->used = 1;
			}
		}
	}
	halo2_physics.level_triangles = body >= 0 ? triangles : 0;
	free(vertices);
	free(corners);
	free(keys);
	return body;
}

/* ---------- the world */

extern "C" void halo2_physics_world_desc_init(struct halo2_physics_world_desc *desc)
{
	memset(desc, 0, sizeof(*desc));
	desc->max_bodies = 1024;
}

/* physlib_start_structure_simulation @retail 0x1c2690 and physlib_world_create
@retail 0x1c2d40: a world with no gravity of its own, the game's filter,
its contact rules, then the level's fixed body. Halo 2's own iterations and
margins are the library's business: Rukus's Halo 2 profile has the
numbers it runs at. */
extern "C" int halo2_physics_world_create(struct halo2_physics_world_desc const *desc,
	struct halo2_physics_level const *level)
{
	halo2_physics_world_dispose();
	if (!rukus_initialized())
		rukus_init(nullptr);
	if (!rukus_profile_get(RUKUS_TITLE_HALO2, &halo2_physics.profile))
		return 0;
	halo2_physics.metres = halo2_physics.profile.metres_per_unit;
	halo2_physics.units = 1.f / halo2_physics.metres;
	halo2_physics.gravity = desc->gravity;
	halo2_physics.events = desc->events;
	halo2_physics.level_body = -1;
	halo2_physics.level_triangles = 0;

	struct rukus_world_desc world;
	rukus_world_desc_init(&world);
	rukus_world_desc_from_profile(&world, &halo2_physics.profile);
	world.max_bodies = desc->max_bodies > 0 ? desc->max_bodies : 1024;
	/* (the game's filter over the profile's table: the game's code says who
	meets whom) */
	filter_make(world.collides);
	world.contact = contact;
	world.allow = allow;
	halo2_physics.world = rukus_world_create(&world);
	if (!halo2_physics.world)
		return 0;

	struct rukus_listener listener;
	memset(&listener, 0, sizeof(listener));
	listener.contact_added = on_contact_added;
	listener.contact_removed = on_contact_removed;
	listener.body_removed = on_body_removed;
	listener.activation = on_activation;
	listener.phantom_enter = on_phantom_enter;
	listener.phantom_leave = on_phantom_leave;
	rukus_world_set_listener(halo2_physics.world, &listener);

	if (level)
	{
		halo2_physics.level_body = level_body_make(level);
		if (halo2_physics.level_body < 0)
		{
			halo2_physics_world_dispose();
			return 0;
		}
		rukus_world_optimize(halo2_physics.world);
	}
	return 1;
}

/* physlib_stop_structure_simulation @retail 0x1c27a0 */
extern "C" void halo2_physics_world_dispose(void)
{
	if (halo2_physics.world)
		rukus_world_destroy(halo2_physics.world);
	for (int body = 0; body < halo2_physics.note_count; body++)
	{
		if (halo2_physics.notes[body].shape)
			rukus_shape_release(halo2_physics.notes[body].shape);
	}
	free(halo2_physics.notes);
	struct rukus_profile profile = halo2_physics.profile;
	memset(&halo2_physics, 0, sizeof(halo2_physics));
	halo2_physics.profile = profile;
	halo2_physics.level_body = -1;
}

extern "C" int halo2_physics_world_exists(void)
{
	return halo2_physics.world != nullptr;
}

extern "C" int halo2_physics_level_body(void)
{
	return halo2_physics.world ? halo2_physics.level_body : -1;
}

extern "C" int halo2_physics_level_triangles(void)
{
	return halo2_physics.level_triangles;
}

/* ---------- the step */

/* (K physlib_components.cpp: 100 world units a second, 50 radians) */
#define HALO2_MOST_SPEED 100.f
#define HALO2_MOST_SPIN 50.f

static void cap(float v[3], float most)
{
	float length_squared = v[2] * v[2] + v[1] * v[1] + v[0] * v[0];
	if (length_squared > most * most)
	{
		float scale = most / sqrtf(length_squared);
		v[0] *= scale;
		v[1] *= scale;
		v[2] *= scale;
	}
}

/* Each awake moving body's speed and spin capped, then the game's gravity
added (physlib_component_step_velocities @retail 0x1ced00), then the
library's step (physlib_world_step @retail 0x1c3d30), whose events the
listener tells. */
extern "C" void halo2_physics_world_step(float seconds)
{
	if (!halo2_physics.world || seconds <= 0.f)
		return;
	float most_speed = HALO2_MOST_SPEED * halo2_physics.metres;
	float fall = seconds * halo2_physics.gravity * halo2_physics.metres;
	for (int body = 0; body < halo2_physics.note_count; body++)
	{
		struct halo2_body_note const *note = &halo2_physics.notes[body];
		if (!note->used || !note->moving || note->phantom || !rukus_body_active(halo2_physics.world, body))
			continue;
		float linear[3], angular[3];
		rukus_body_get_velocity(halo2_physics.world, body, linear, angular);
		cap(linear, most_speed);
		cap(angular, HALO2_MOST_SPIN);
		if (!note->no_gravity)
			linear[2] -= fall;
		rukus_body_set_velocity(halo2_physics.world, body, linear, angular);
	}
	rukus_world_step(halo2_physics.world, seconds, 1);
}

static unsigned int hash_words(unsigned int hash, float const *values, int n)
{
	for (int k = 0; k < n; k++)
	{
		unsigned int word;
		memcpy(&word, &values[k], 4);
		for (int b = 0; b < 4; b++)
			hash = (hash ^ ((word >> (8 * b)) & 0xffu)) * 16777619u;
	}
	return hash;
}

extern "C" unsigned int halo2_physics_state_hash(void)
{
	unsigned int hash = 2166136261u;
	if (!halo2_physics.world)
		return hash;
	for (int body = 0; body < halo2_physics.note_count; body++)
	{
		struct halo2_body_note const *note = &halo2_physics.notes[body];
		if (!note->used || !note->moving)
			continue;
		float place[7], velocity[6];
		rukus_body_get_transform(halo2_physics.world, body, place, place + 3);
		rukus_body_get_velocity(halo2_physics.world, body, velocity, velocity + 3);
		hash = hash_words(hash, place, 7);
		hash = hash_words(hash, velocity, 6);
	}
	return hash;
}
