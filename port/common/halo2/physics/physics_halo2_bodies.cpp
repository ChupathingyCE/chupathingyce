/*
PHYSICS_HALO2_BODIES.CPP

Bodies from a physics model's parts, with the layer, filter group, mass
and motion the game gives them, and what the game does to them after.

From Bungie's game side of Halo 2's physics as kirklandsig decompiled it
(kirklandsig/halo2-decompiled 3768648): K/src/physics/physics_model_body_assembly.cpp,
physlib_component_body_creation.cpp, physlib_rigid_body_factory.cpp and
physlib_components.cpp, cited per function.

SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-FileCopyrightText: Halo 2's game code as decompiled by kirklandsig (halo2-decompiled)
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <stdlib.h>
#include <string.h>

#include "physics_halo2_internal.h"

/* (K physics_model_body_assembly.h: levels 0 and 1 low, 5 and up high) */
#define MOST_LOW_LEVEL 1
#define LEAST_HIGH_LEVEL 5

/* Fixed vehicles use the vehicle layer and other fixed bodies the fixed
one. Only moving crates read the group's highest body level. A moving
vehicle or machine whose first body has the no-level flag passes through
the level; a keyframed machine has its own layer
(physlib_component_select_collision_layer @retail 0x1d69d0). The first
body's override bit then takes the override layer
(physlib_component_create_rigid_body @retail 0x1d70d0). Creatures take the
creature layer (K physlib_world_creation.cpp's note on physics flag 6). */
extern "C" int halo2_physics_select_layer(int object_type, int motion, int level, unsigned int body_flags, int depleted)
{
	int layer;

	if (motion == HALO2_MOTION_FIXED)
		layer = object_type == HALO2_OBJECT_VEHICLE ? HALO2_LAYER_VEHICLE : HALO2_LAYER_FIXED;
	else
	{
		switch (object_type)
		{
		case HALO2_OBJECT_CRATE:
			if (level <= MOST_LOW_LEVEL)
				layer = HALO2_LAYER_CRATE_LOW_LEVEL;
			else
				layer = level >= LEAST_HIGH_LEVEL ? HALO2_LAYER_CRATE_HIGH_LEVEL : HALO2_LAYER_CRATE_MID_LEVEL;
			break;
		case HALO2_OBJECT_VEHICLE:
			layer = (body_flags & HALO2_RIGID_BODY_NO_LEVEL_COLLISION) ? HALO2_LAYER_VEHICLE_NO_LEVEL : HALO2_LAYER_VEHICLE;
			break;
		case HALO2_OBJECT_BIPED:
			layer = depleted ? HALO2_LAYER_BIPED_DEPLETED : HALO2_LAYER_BIPED;
			break;
		case HALO2_OBJECT_MACHINE:
			if (motion == HALO2_MOTION_KEYFRAMED)
				layer = HALO2_LAYER_MACHINE_KEYFRAMED;
			else
				layer = (body_flags & HALO2_RIGID_BODY_NO_LEVEL_COLLISION) ? HALO2_LAYER_MACHINE_NO_LEVEL : HALO2_LAYER_MACHINE;
			break;
		case HALO2_OBJECT_CREATURE:
			layer = HALO2_LAYER_CREATURE;
			break;
		default:
			layer = HALO2_LAYER_DEFAULT;
			break;
		}
	}
	if (body_flags & HALO2_RIGID_BODY_OVERRIDE_LAYER)
		layer = HALO2_LAYER_OVERRIDE;
	return layer;
}

extern "C" void halo2_physics_body_desc_init(struct halo2_physics_body_desc *desc)
{
	memset(desc, 0, sizeof(*desc));
	desc->rotation[3] = 1.f;
	desc->motion = HALO2_MOTION_MOVING;
	desc->layer = HALO2_LAYER_DEFAULT;
	desc->object_index = -1;
}

static int motion_of(int motion)
{
	if (motion == HALO2_MOTION_FIXED)
		return RUKUS_STATIC;
	if (motion == HALO2_MOTION_KEYFRAMED)
		return RUKUS_KEYFRAMED;
	return RUKUS_DYNAMIC;
}

/* the parts in metres, one shape (a compound when more than one) */
static rukus_shape *model_shape(struct halo2_physics_body_desc const *desc)
{
	if (!desc->parts || desc->part_count <= 0)
		return nullptr;
	struct rukus_model_shape *parts = (struct rukus_model_shape *)calloc((size_t)desc->part_count, sizeof(*parts));
	float **points = (float **)calloc((size_t)desc->part_count, sizeof(*points));
	rukus_shape *shape = nullptr;

	if (parts && points)
	{
		int made = 0;
		for (int k = 0; k < desc->part_count; k++)
		{
			struct halo2_physics_part const *in = &desc->parts[k];
			struct rukus_model_shape *out = &parts[made];
			out->type = in->type == HALO2_PART_SPHERE ? RUKUS_MODEL_SPHERE
				: in->type == HALO2_PART_PILL ? RUKUS_MODEL_PILL
				: in->type == HALO2_PART_BOX ? RUKUS_MODEL_BOX : RUKUS_MODEL_HULL;
			out->radius = in->radius * halo2_physics.metres;
			halo2_to_metres(in->a, out->a, 3);
			halo2_to_metres(in->b, out->b, 3);
			halo2_to_metres(in->half, out->half, 3);
			halo2_to_metres(in->position, out->position, 3);
			memcpy(out->rotation, in->rotation, sizeof(out->rotation));
			if (out->rotation[0] == 0.f && out->rotation[1] == 0.f && out->rotation[2] == 0.f && out->rotation[3] == 0.f)
				out->rotation[3] = 1.f;
			else
				rukus_quat_normalize(in->rotation, out->rotation);
			if (in->type == HALO2_PART_HULL)
			{
				if (!in->points || in->point_count < 4)
					continue;
				points[k] = (float *)malloc((size_t)in->point_count * 3 * sizeof(float));
				if (!points[k])
					continue;
				halo2_to_metres(in->points, points[k], 3 * in->point_count);
				out->points = points[k];
				out->point_count = in->point_count;
			}
			out->material.friction = in->friction;
			out->material.restitution = in->restitution;
			out->key = in->key;
			made++;
		}
		float center[3];
		if (desc->has_center_of_mass)
			halo2_to_metres(desc->center_of_mass, center, 3);
		shape = made > 0 ? rukus_shape_model(parts, made, desc->has_center_of_mass ? center : nullptr) : nullptr;
	}
	if (points)
		for (int k = 0; k < desc->part_count; k++)
			free(points[k]);
	free(points);
	free(parts);
	return shape;
}

/* A body from its parts, in the world at its pose: friction 1 and
restitution 0 on the body, each part's own material in its contacts, the
model's mass, inertia, centre of mass and drag, and the object's filter
group (physlib_component_create_rigid_body @retail 0x1d70d0, as
physlib_component_body_creation.cpp calls it). */
extern "C" int halo2_physics_body_create(struct halo2_physics_body_desc const *desc)
{
	if (!halo2_physics.world || !desc)
		return -1;
	rukus_shape *shape = model_shape(desc);
	if (!shape)
		return -1;

	struct rukus_body_desc body;
	rukus_body_desc_init(&body);
	body.shape = shape;
	halo2_to_metres(desc->position, body.position, 3);
	memcpy(body.rotation, desc->rotation, sizeof(body.rotation));
	body.motion = motion_of(desc->motion);
	body.layer = desc->layer;
	/* (in the world awake: the game asks for sleep itself,
	physlib_entity_insertion.cpp) */
	body.flags = RUKUS_BODY_SHAPE_MATERIALS | RUKUS_BODY_KEEP_CONTACTS |
		(body.motion == RUKUS_DYNAMIC ? RUKUS_BODY_START_ACTIVE : 0);
	body.friction = 1.f;
	body.restitution = 0.f;
	body.linear_damping = desc->linear_drag;
	body.angular_damping = desc->angular_drag;
	/* (the game adds its own gravity) */
	body.gravity_factor = 0.f;
	body.user = desc->user;
	body.system_group = halo2_physics_object_group(desc->object_index, desc->fallen);
	body.sleep_scale = desc->sleep_scale;
	bool inertia_given = false;
	for (int k = 0; k < 9; k++)
		inertia_given = inertia_given || desc->inertia[k] != 0.f;
	if (desc->mass > 0.f)
	{
		body.mass = desc->mass;
		body.mass_mode = inertia_given ? RUKUS_MASS_AND_INERTIA_GIVEN : RUKUS_MASS_GIVEN;
		float square = halo2_physics.metres * halo2_physics.metres;
		for (int k = 0; k < 9; k++)
			body.inertia[k] = desc->inertia[k] * square;
	}
	int id = rukus_body_create(halo2_physics.world, &body);
	if (id < 0)
	{
		rukus_shape_release(shape);
		return -1;
	}
	struct halo2_body_note *note = halo2_physics_note(id);
	if (!note)
	{
		rukus_shape_release(shape);
		rukus_body_destroy(halo2_physics.world, id);
		return -1;
	}
	note->used = 1;
	note->moving = body.motion == RUKUS_DYNAMIC;
	note->no_gravity = desc->no_gravity != 0;
	note->phantom = 0;
	/* (the body holds the shape too; this reference is the seam's, for
	halo2_physics_body_overlaps, and is let go with the body) */
	note->shape = shape;
	return id;
}

extern "C" void halo2_physics_body_destroy(int body)
{
	struct halo2_body_note *note = halo2_physics_note_get(body);
	if (!note)
		return;
	rukus_body_destroy(halo2_physics.world, body);
	if (note->shape)
		rukus_shape_release(note->shape);
	memset(note, 0, sizeof(*note));
}

extern "C" void halo2_physics_body_get(int body, float position[3], float rotation[4])
{
	float at[3];
	if (!halo2_physics_note_get(body))
		return;
	rukus_body_get_transform(halo2_physics.world, body, at, rotation);
	halo2_to_units(at, position, 3);
}

extern "C" void halo2_physics_body_set(int body, float const position[3], float const rotation[4], int wake)
{
	float at[3];
	if (!halo2_physics_note_get(body))
		return;
	halo2_to_metres(position, at, 3);
	rukus_body_set_transform(halo2_physics.world, body, at, rotation, wake);
}

extern "C" void halo2_physics_body_velocity(int body, float linear[3], float angular[3])
{
	float l[3], a[3];
	if (!halo2_physics_note_get(body))
		return;
	rukus_body_get_velocity(halo2_physics.world, body, l, a);
	if (linear)
		halo2_to_units(l, linear, 3);
	if (angular)
		memcpy(angular, a, sizeof(a));
}

extern "C" void halo2_physics_body_set_velocity(int body, float const linear[3], float const angular[3])
{
	float l[3], a[3];
	if (!halo2_physics_note_get(body))
		return;
	rukus_body_get_velocity(halo2_physics.world, body, l, a);
	if (linear)
		halo2_to_metres(linear, l, 3);
	if (angular)
		memcpy(a, angular, sizeof(a));
	rukus_body_set_velocity(halo2_physics.world, body, l, a);
}

extern "C" void halo2_physics_body_point_velocity(int body, float const point[3], float velocity[3])
{
	float at[3], v[3];
	if (!halo2_physics_note_get(body))
		return;
	halo2_to_metres(point, at, 3);
	rukus_body_point_velocity(halo2_physics.world, body, at, v);
	halo2_to_units(v, velocity, 3);
}

/* the game's push: a change of velocity at a point, whatever the mass
(physlib_object_apply_impulse, K game_physlib_world.h) */
extern "C" void halo2_physics_body_push(int body, float const velocity_change[3], float const point[3])
{
	float change[3], at[3];
	if (!halo2_physics_note_get(body))
		return;
	halo2_to_metres(velocity_change, change, 3);
	if (point)
		halo2_to_metres(point, at, 3);
	rukus_body_add_velocity_at(halo2_physics.world, body, change, point ? at : nullptr);
}

extern "C" void halo2_physics_body_keyframe(int body, float const position[3], float const rotation[4], float seconds)
{
	float at[3];
	if (!halo2_physics_note_get(body))
		return;
	halo2_to_metres(position, at, 3);
	rukus_body_move_kinematic(halo2_physics.world, body, at, rotation, seconds, 0.f, 0.f);
}

extern "C" void halo2_physics_body_set_layer(int body, int layer)
{
	if (halo2_physics_note_get(body))
		rukus_body_set_layer(halo2_physics.world, body, layer);
}

extern "C" int halo2_physics_body_layer(int body)
{
	return halo2_physics_note_get(body) ? rukus_body_layer(halo2_physics.world, body) : -1;
}

extern "C" int halo2_physics_body_active(int body)
{
	return halo2_physics_note_get(body) ? rukus_body_active(halo2_physics.world, body) : 0;
}

extern "C" void halo2_physics_body_wake(int body)
{
	if (halo2_physics_note_get(body))
		rukus_body_activate(halo2_physics.world, body);
}

/* a body put to sleep as it enters the world at rest (the game's choice:
physlib_component_add_to_world passes the object's physics_at_rest bit to
physlib_world_add_entity, physlib_component_insertion.cpp) */
extern "C" void halo2_physics_body_sleep(int body)
{
	if (halo2_physics_note_get(body))
		rukus_body_deactivate(halo2_physics.world, body);
}

extern "C" float halo2_physics_body_mass(int body)
{
	return halo2_physics_note_get(body) ? rukus_body_mass(halo2_physics.world, body) : 0.f;
}

extern "C" unsigned int halo2_physics_body_user(int body)
{
	return halo2_physics_note_get(body) ? rukus_body_user(halo2_physics.world, body) : 0xffffffffu;
}

extern "C" int halo2_physics_body_group(int body)
{
	return halo2_physics_note_get(body) ? rukus_body_group(halo2_physics.world, body) : -1;
}

extern "C" int halo2_physics_group_bodies(int group, int *bodies, int most)
{
	return halo2_physics.world ? rukus_world_group_bodies(halo2_physics.world, group, bodies, most) : 0;
}
