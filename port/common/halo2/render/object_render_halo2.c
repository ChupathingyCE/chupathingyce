/*
OBJECT_RENDER_HALO2.C

Halo 2's objects drawn (halo2_render.h): each object in a cluster the
camera's query found, its model at the detail level its distance chooses,
in the view's modes after the structure's parts.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/visibility_query.cpp (visibility_gather_objects_and_lights
@retail 0x132220: the objects of the found clusters),
K/src/rendering/render_lights_shadows_sky.cpp (object_choose_detail_level
@retail 0x4c450),
K/include/rendering/object_render_setup.h (object_render_batch_setup: the
detail level up to 4 for one view),
K/src/rendering/render_visibility_lists.cpp (visible_geometry_get_lightmap_kind
@retail 0x2d000: an object's parts in the lightmap stage take the object
kind when the level's lightmap matches its structure),
K/src/rendering/render_queue.cpp (material_stage_choose_variant @retail 0x15d70),
K/src/rendering/fullscreen_passes.cpp (render_context_initialize @retail
0x2c3b0: the default lighting record),
K/src/rendering/object_lighting_cache.cpp (object_lighting_for_drawing
@retail 0x3db00: each object's light, object_lighting_halo2.c).

Not yet Kirk's:
- scenery's baked vertex colors (the lightmap's object entries) aren't
  read;
- the pose: the provider's node matrices (object_nodes_halo2.h), the
  model's default pose placed by the object where it has none;
- the permutations: the object's current ones (K reads its drawing
  cache's copy, made per view);
- an object is found by its own cluster (K walks the cluster partitions
  and tests its sphere against the view volumes);
- the previous frame's detail level (K keeps it in the drawing cache).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "tag_files/tag_groups.h"
#include "cache/cache_files_halo2.h"
#include "../definitions/definitions_halo2.h"
#include "halo2_render.h"
#include "shader_animations_halo2.h"
#include "objects/objects_halo2.h"
#include "memory/data_halo2.h"
#include "objects/object_variants_halo2.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K s_model_tag_view::distance_settings (model_tag.h) */
	OBJECT_RENDER_HALO2_MODEL_DISTANCES_OFFSET = 0x28,
	/* K g_render_object_detail_level_limit for one view */
	OBJECT_RENDER_HALO2_DETAIL_LEVEL_LIMIT = 4,
	/* K s_structure_bsp_tag::checksum */
	OBJECT_RENDER_HALO2_STRUCTURE_CHECKSUM_OFFSET = 0x8,
};

#define OBJECT_RENDER_HALO2_MAXIMUM_DETAIL_FRACTION 0.9999f /* K k_maximum_detail_fraction */

/* ---------- structures */

/* K s_model_distance_settings */
struct object_render_halo2_distances
{
	real end_distance;
	real start_distance;
	unsigned char unknown08[4];
	real detail_distances[RENDER_MODEL_HALO2_LEVEL_COUNT];
	unsigned short shadow_level;
};

/* ---------- private code */

/* K object_choose_detail_level (@retail 0x4c450), without the cached
level of the last frame */
static long object_render_halo2_detail_level(
	real distance,
	struct object_render_halo2_distances const *settings)
{
	static real const defaults[RENDER_MODEL_HALO2_LEVEL_COUNT] = { 10.0f, 8.0f, 6.0f, 4.0f, 2.0f, 0.0f };
	real const *thresholds = defaults;
	real const *distances = settings ? settings->detail_distances : NULL;
	long level;

	if (settings && distances[0] > 0.0f && distances[0] >= distances[1] && distances[1] >= distances[2] &&
		distances[2] >= distances[3] && distances[3] >= distances[4] && distances[5] == 0.0f)
	{
		thresholds = distances;
	}
	for (level = 0; level < RENDER_MODEL_HALO2_LEVEL_COUNT; level++)
	{
		if (distance > thresholds[level] || thresholds[level] == 0.0f)
			break;
	}
	return level < RENDER_MODEL_HALO2_LEVEL_COUNT ? level : RENDER_MODEL_HALO2_LEVEL_COUNT - 1;
}

/* K visible_geometry_get_lightmap_kind for an object's entry without a
lightmap entry: the object kind if the level's lightmap matches its
structure, else none */
static long object_render_halo2_lightmap_kind(
	void)
{
	struct lightmap_tag_halo2 const *lightmap_tag = cache_files_halo2_structure_lightmap_data();
	unsigned char const *structure = cache_files_halo2_structure_bsp_data();
	struct level_lightmap_halo2 const *lighting;

	if (!lightmap_tag || lightmap_tag->count <= 0 || !lightmap_tag->lighting || !structure)
		return _lightmap_kind_halo2_none;
	lighting = xbox_pointer(lightmap_tag->lighting);
	return lighting->bitmap_tag_index != NONE &&
		lighting->checksum == *(long const *)(structure + OBJECT_RENDER_HALO2_STRUCTURE_CHECKSUM_OFFSET) ?
		_lightmap_kind_halo2_object : _lightmap_kind_halo2_none;
}

/* (ours) HALO_H2_ENGINE_OBJECT_LIGHT=0 draws every object with the
default record */
static boolean object_render_halo2_own_light(
	void)
{
	static long value = -1;

	if (value < 0)
	{
		char const *text = getenv("HALO_H2_ENGINE_OBJECT_LIGHT");

		value = text && *text == '0' ? 0 : 1;
	}
	return value != 0;
}

/* K object_render_state_update_colors (object_render_cache.cpp @retail
0x3dd10) and object_get_tint_color (object_regions.cpp @retail 0xbad50):
the shader inputs of an object's drawing state, its current change colors
as tints (up to 4, each K pack_color3f's RGB bytes). K updates them each
frame where the definition shows change colors, and always (force) when
the object is made and when object_change_color_store (@retail 0xbacc0)
sets a color; ours reads the current colors every frame, which is the
same while colors change only by those calls. The rest of the inputs are
left empty */
static void object_render_halo2_input_context(
	long object_index,
	struct object_halo2 const *object,
	struct object_definition_halo2 const *definition,
	struct shader_input_context_halo2 *context)
{
	memset(context, 0, sizeof(*context));
	context->object_index = object_index;
	(void)definition;
	if (object->change_colors.offset != NONE && object->change_colors.size > 0)
	{
		real const *colors = (real const *)((unsigned char const *)object + object->change_colors.offset);
		/* K k_object_tint_array_count: the base colors, then as many current */
		long count = (long)(object->change_colors.size / (3 * sizeof(real))) / 2;
		long index;

		for (index = 0; index < count && index < 4; index++)
		{
			real const *color = colors + (count + index) * 3;

			context->tints[index] = ((unsigned long)(lrintf(color[0] * 255.0f) & 0xFF) << 16) |
				((unsigned long)(lrintf(color[1] * 255.0f) & 0xFF) << 8) | (unsigned long)(lrintf(color[2] * 255.0f) & 0xFF);
			context->tint_count++;
		}
	}
}

/* (ours, debug) HALO_H2_ENGINE_OBJECT_TRACE=<host file>: a line per object
per frame in the lightmap mode: why it drew or didn't (the cluster's bit,
the model, the nodes, the parts at its level) and its first node's place */
FILE *platform_host_fopen(char const *path, char const *mode); /* port: a host path, not the Xbox's */
static FILE *object_render_halo2_trace_file(
	void)
{
	static long opened = 0;
	static FILE *file = NULL;

	if (!opened)
	{
		char const *path = getenv("HALO_H2_ENGINE_OBJECT_TRACE");

		opened = 1;
		if (path && *path)
			file = platform_host_fopen(path, "w");
	}
	return file;
}

static void object_render_halo2_trace(
	long object_index,
	struct object_halo2_header const *header,
	struct object_halo2 const *object,
	char const *state,
	long node_count,
	long level,
	long drawn,
	real distance,
	real_matrix4x3 const *root)
{
	static long frame = -1;
	static long last_index = 0x7FFFFFFF;
	FILE *file = object_render_halo2_trace_file();

	if (!file)
		return;
	/* a new frame when the iterator starts over */
	if ((object_index & 0xFFFF) <= last_index)
		frame++;
	last_index = object_index & 0xFFFF;
	fprintf(file, "%ld object %08lx type %d cluster %d at %.3f %.3f %.3f %s nodes %ld level %ld distance %.3f parts %ld root %.3f %.3f %.3f %s\n",
		frame, (unsigned long)object_index, header->type, header->cluster_index, object ? object->position.x : 0.0f,
		object ? object->position.y : 0.0f, object ? object->position.z : 0.0f, state, node_count, level, distance, drawn,
		root ? root->position.x : 0.0f, root ? root->position.y : 0.0f, root ? root->position.z : 0.0f,
		object ? tag_get_name(object->definition_index) : "-");
	fflush(file);
}

/* the unit whose first-person models the view draws (K
g_first_person_render_models.object_index); ours: NONE, no first-person
view is drawn yet */
static long object_render_halo2_first_person_unit(
	void)
{
	return NONE;
}

/* K visibility_submit_object (visible_object_submit.cpp @retail 0x133790)
and submit_object_with_children (@retail 0x133ab0): only a root object is
gathered from the clusters; its attachments (a seated rider, a held
weapon) are drawn with it. The root of an object, or NONE if a parent
along the way draws its first-person models (K: those batches skip their
attachments) or is missing */
static long object_render_halo2_root(
	long object_index,
	struct object_halo2_header const **root_header)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2 const *object = header && header->object ? xbox_pointer(header->object) : NULL;
	long root = object_index;

	*root_header = NULL;
	while (object && object->parent_index != NONE)
	{
		root = object->parent_index;
		/* (ours: no first-person models are drawn yet, so no view's unit
		is K's g_first_person_render_models.object_index) */
		if (root == object_render_halo2_first_person_unit())
			return NONE;
		header = object_halo2_header_get(root);
		object = header && header->object ? xbox_pointer(header->object) : NULL;
	}
	if (!object)
		return NONE;
	*root_header = header;
	return root;
}

/* K visibility_gather_objects_and_lights: a root object in a found
cluster (ours: by its own cluster; an attachment by its root's) */
static boolean object_render_halo2_visible(
	struct object_halo2_header const *header)
{
	struct visibility_halo2_result const *visibility = visibility_halo2_camera_result();
	long cluster = header ? header->cluster_index : NONE;

	return cluster >= 0 && cluster < 512 && ((visibility->cluster_bits[cluster >> 5] >> (cluster & 31)) & 1);
}

/* ---------- public code */

/* the view's objects in one mode: their parts drawn with the mode's
passes (depth: the structure's depth pass of ours) */
void object_render_halo2_draw(
	real const *camera_position,
	long mode,
	boolean depth,
	struct structure_render_halo2_statistics *statistics)
{
	static real_matrix4x3 nodes[RENDER_MODEL_HALO2_MAXIMUM_NODES];
	struct data_halo2_iterator iterator;
	struct object_halo2_header *header;
	struct shader_lighting_halo2 lighting;
	struct shader_input_context_halo2 input_context;
	boolean counted = mode == _render_mode_halo2_lightmap && !depth;
	long variant_index = mode == _render_mode_halo2_lightmap ? object_render_halo2_lightmap_kind() : 0;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	data_halo2_iterator_new(&iterator, objects_halo2_globals.headers);
	while ((header = data_halo2_iterator_next(&iterator)) != NULL)
	{
		struct object_halo2 const *object = header->object ? xbox_pointer(header->object) : NULL;
		struct object_definition_halo2 const *definition;
		struct model_definition_halo2 const *model;
		real_matrix4x3 world;
		real_vector3d offset;
		long node_count;
		long level;
		long drawn;
		real distance;
		signed char const *permutations;
		long permutation_count;

		struct object_halo2_header const *root_header = NULL;
		struct object_halo2 const *root;

		if (object && object_render_halo2_root(iterator.datum_index, &root_header) == NONE)
			root_header = NULL;
		root = root_header ? xbox_pointer(root_header->object) : NULL;
		if (!object || !object_render_halo2_visible(root_header) ||
			!(definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index)) ||
			definition->model.index == NONE ||
			!(model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index)) || model->render_model_index == NONE)
		{
			if (counted)
				object_render_halo2_trace(iterator.datum_index, header, object,
					!object ? "no-object" : !object_render_halo2_visible(root_header) ? "cluster-hidden" : "no-model", 0, 0, 0, 0.0f, NULL);
			continue;
		}
		matrix4x3_from_point_and_vectors(&world, &object->position, &object->forward, &object->up);
		if (object->scale > 0.0f)
			world.scale = object->scale;
		if ((node_count = render_model_halo2_object_nodes(iterator.datum_index, model->render_model_index, &world, nodes)) <= 0)
		{
			if (counted)
				object_render_halo2_trace(iterator.datum_index, header, object, "no-nodes", node_count, 0, 0, 0.0f, NULL);
			continue;
		}
		/* K object_render_batch_setup: the distance scaled by the view's
		field of view ratio (1 for the default view), up to level 4; K
		submit_object_with_children: an attachment's is its root's (a child
		copies its parent's request). (Ours: the object's place; K takes
		its bounds' center, which the objects don't set yet) */
		offset.i = root->position.x - camera_position[0];
		offset.j = root->position.y - camera_position[1];
		offset.k = root->position.z - camera_position[2];
		distance = (real)sqrt(offset.i * offset.i + offset.j * offset.j + offset.k * offset.k);
		level = object_render_halo2_detail_level(distance,
			(struct object_render_halo2_distances const *)((unsigned char const *)model + OBJECT_RENDER_HALO2_MODEL_DISTANCES_OFFSET));
		if (level > OBJECT_RENDER_HALO2_DETAIL_LEVEL_LIMIT)
			level = OBJECT_RENDER_HALO2_DETAIL_LEVEL_LIMIT;
		/* K render_visibility_lists.cpp: the batch's shader inputs take K
		object_lighting_for_drawing's record (HALO_H2_ENGINE_OBJECT_LIGHT=0:
		K render_context_initialize's default, to compare) */
		if (object_render_halo2_own_light())
			object_lighting_halo2_for_drawing(iterator.datum_index, &lighting);
		else
			shaders_halo2_lighting_default(&lighting);
		shaders_halo2_lighting_set(&lighting);
		object_render_halo2_input_context(iterator.datum_index, object, definition, &input_context);
		shaders_halo2_input_context_set(&input_context);
		permutations = object_halo2_region_permutations(iterator.datum_index, &permutation_count);
		drawn = render_model_halo2_draw_parts(model->render_model_index, nodes, node_count, level, depth, mode, variant_index,
			permutations, permutation_count);
		if (counted)
		{
			object_render_halo2_trace(iterator.datum_index, header, object, "drawn", node_count, level, drawn, distance, &nodes[0]);
			statistics->objects++;
			if (drawn > 0)
				statistics->objects_drawn++;
			statistics->object_parts += drawn;
		}
	}
	shaders_halo2_reset();
	shaders_halo2_lighting_set(NULL);
	shaders_halo2_input_context_set(NULL);
}

#endif
