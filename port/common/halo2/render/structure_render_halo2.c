/*
STRUCTURE_RENDER_HALO2.C

Halo 2's structure drawn (halo2_render.h): each cluster of the loaded
structure read through the geometry cache, and each of its parts drawn with
its material's pass for the stage.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/render_queue.cpp (the part's draw in the queue's lightmap
stage: material_stage_choose_variant @retail 0x15d70,
geometry_part_set_vertex_shader, a level's parts drawn as lists),
K/src/rendering/render_device.cpp (material_pass_select @retail 0x4b2d0).

The clusters drawn are those the camera's query found
(visibility_halo2.c, K visibility_gather_clusters_and_instances
@retail 0x134390: a found cluster with geometry). HALO_H2_ENGINE_VISIBILITY=0
draws every cluster, to compare.

The found clusters' instances are drawn after them, each placed by its
transform (K visibility_submit_instances, visible_entry_set_transform
@retail 0x4d830), with its lightmap page (K visible_part_draw_record
@retail 0x4d0b0). HALO_H2_ENGINE_INSTANCES=0 draws none, to compare.

In the transparent mode, a part whose material draws in the transparent
stage goes in the transparent queue instead (transparent_queue_halo2.c; K
render_queue_add_visible_part @retail 0x41040 and visible_part_get_sort_info
@retail 0x45ce0: its part's position or its instance's center, the level's
sort plane for the part if it has one, K transparent_plane_find @retail
0x1e280), and a material with other stages also draws there, in the
regular order, as K's does. HALO_H2_ENGINE_TRANSPARENT_QUEUE=0 draws them
all in the mode, in the regular order, to compare.

Not yet Kirk's: the parts' and instances' tests against the view volumes,
the instances' fade (drawn whole until fully faded), the queue's sort by shader,
the passes after the lightmap stage, the detail group chosen by size (the
first, the finest, always).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "cache/cache_files_halo2.h"
#include "../definitions/definitions_halo2.h"
#include "halo2_render.h"
#include "../mcc/halo2_mcc.h"
#include "rasterizer/rasterizer_halo2.h"
#include "../definitions/globals_definitions_halo2.h"
#include <xdk_d3d8.h>

#include <stdlib.h>
#include <string.h>

enum
{
	/* (ours) the instances a frame tracks, by index */
	STRUCTURE_RENDER_HALO2_INSTANCE_LIMIT = 4096,
};

/* ---------- private code */

/* (ours) a color for a material, for the flat look */
static unsigned long structure_render_halo2_flat_color(
	long material_index)
{
	unsigned long hash = (unsigned long)(material_index + 1) * 2654435761UL;
	unsigned long red = 96 + ((hash >> 8) & 0x7F);
	unsigned long green = 96 + ((hash >> 16) & 0x7F);
	unsigned long blue = 96 + ((hash >> 24) & 0x7F);

	return 0xFF000000UL | (red << 16) | (green << 8) | blue;
}

/* K render_map_begin's render globals (the globals' render_settings):
their bitmap0c, which _engine_texture_globals_0c binds */
/* a bitmap of a render globals' reference (K s_render_globals_definition:
spherical_light_bitmap 0x0, bitmap0c 0x8, depth_lookup_bitmap 0x10, each
reference's tag index 4 bytes in) */
static struct D3DBaseTexture *structure_render_halo2_globals_reference_bitmap(
	long reference_offset,
	long bitmap_index)
{
	struct globals_halo2 const *globals = globals_halo2_get();
	unsigned char const *settings;

	if (!globals || globals->render_settings.count <= 0 ||
		!(settings = tag_block_halo2_element(&globals->render_settings, 0, 0x18)))
	{
		return NULL;
	}
	return bitmaps_halo2_texture(*(long const *)(settings + reference_offset + 4), bitmap_index);
}

static struct D3DBaseTexture *structure_render_halo2_globals_bitmap(
	void)
{
	return structure_render_halo2_globals_reference_bitmap(0x8, 0);
}

static boolean structure_render_halo2_lightmaps_on(
	void)
{
	char const *value = getenv("HALO_H2_ENGINE_LIGHTMAPS");

	return !value || *value != '0';
}

/* (ours) HALO_H2_ENGINE_VISIBILITY=0: every cluster drawn */
static boolean structure_render_halo2_visibility_on(
	void)
{
	char const *value = getenv("HALO_H2_ENGINE_VISIBILITY");

	return !value || *value != '0';
}

/* K visibility_gather_clusters_and_instances: the found clusters with
geometry go in the cluster list (a cluster's instances come with them) */
static boolean structure_render_halo2_cluster_visible(
	long cluster_index,
	struct level_cluster_halo2 const *cluster)
{
	struct visibility_halo2_result const *visibility = visibility_halo2_camera_result();

	if (!structure_render_halo2_visibility_on())
		return TRUE;
	return cluster->section.info.subpart_count > 0 && cluster_index < 512 &&
		((visibility->cluster_bits[cluster_index >> 5] >> (cluster_index & 31)) & 1);
}

/* (ours) HALO_H2_ENGINE_OBJECTS=0: no objects, to compare */
static boolean structure_render_halo2_objects_on(
	void)
{
	char const *value = getenv("HALO_H2_ENGINE_OBJECTS");

	return !value || *value != '0';
}

static boolean structure_render_halo2_flat(
	void)
{
	char const *value = getenv("HALO_H2_ENGINE_LOOK");

	return value && !strcmp(value, "flat");
}

/* ---------- private code */

/* K material_stage_choose_variant (@retail 0x15d70) with the queue's
lightmap override (K render_queue.cpp): the lightmap stage's variant is the
entry's lightmap kind for a part with a lightmap, none for a part without
one; other stages' is 0 */
static long structure_render_halo2_variant(
	long mode,
	struct geometry_part_range_halo2 const *part,
	long lightmap_kind)
{
	if (mode != _render_mode_halo2_lightmap)
		return 0;
	return part->type >= _geometry_part_halo2_lightmapped_first &&
		part->type <= _geometry_part_halo2_lightmapped_third ? lightmap_kind : _lightmap_kind_halo2_none;
}

/* K lightmap_palettes_load (@retail 0x15b70): the loaded structure's
lightmap palettes as device palettes over the tag's colors */
static struct
{
	D3DPalette palettes[LIGHTMAP_HALO2_PALETTE_LIMIT];
	long palette_count;
	struct level_lightmap_halo2 const *lighting;
} structure_render_halo2_globals;

static void structure_render_halo2_lightmap_palettes_load(
	void)
{
	struct lightmap_tag_halo2 const *lightmap_tag = cache_files_halo2_structure_lightmap_data();
	long index;

	memset(&structure_render_halo2_globals, 0, sizeof(structure_render_halo2_globals));
	if (!lightmap_tag || lightmap_tag->count <= 0 || !lightmap_tag->lighting)
		return;
	structure_render_halo2_globals.lighting = xbox_pointer(lightmap_tag->lighting);
	for (index = 0; index < structure_render_halo2_globals.lighting->palette_count &&
		index < LIGHTMAP_HALO2_PALETTE_LIMIT; index++)
	{
		D3DPalette *palette = &structure_render_halo2_globals.palettes[index];

		/* K XGSetPaletteHeader(D3DPALETTE_256, ...): the colors where the
		tag has them (K k_palette_device_address_mask) */
		palette->Common = D3DCOMMON_TYPE_PALETTE | 1;
		palette->Data = (structure_render_halo2_globals.lighting->palettes + (unsigned long)index * LIGHTMAP_HALO2_PALETTE_SIZE) &
			0x7FFFFFFFUL;
		palette->Lock = 0;
	}
	structure_render_halo2_globals.palette_count = index;
	/* a new structure: its objects' light is sampled again */
	object_lighting_halo2_dispose();
	if (shaders_halo2_debug() & 128)
	{
		for (index = 0; index < structure_render_halo2_globals.palette_count && index < 4; index++)
		{
			unsigned long const *colors = xbox_pointer(structure_render_halo2_globals.lighting->palettes +
				(unsigned long)index * LIGHTMAP_HALO2_PALETTE_SIZE);
			shaders_halo2_refused("palette %ld: %08lx %08lx %08lx %08lx ... %08lx %08lx", index, colors[0], colors[1], colors[2],
				colors[3], colors[128], colors[255]);
		}
	}
}

/* K render_queue.cpp's cluster lightmap: the cluster's page and palette
(K s_level_lightmap::cluster_bitmaps); FALSE without one */
static boolean structure_render_halo2_cluster_lightmap(
	long cluster_index)
{
	struct level_lightmap_halo2 const *lighting = structure_render_halo2_globals.lighting;
	struct lightmap_bitmap_entry_halo2 const *entry;
	struct D3DBaseTexture *texture;

	shaders_halo2_lightmap_set(NULL, NULL);
	if (!lighting || lighting->bitmap_tag_index == NONE || !lighting->cluster_bitmaps)
		return FALSE;
	entry = (struct lightmap_bitmap_entry_halo2 const *)xbox_pointer(lighting->cluster_bitmaps) + cluster_index;
	if (entry->bitmap_index == NONE || entry->palette_index < 0 ||
		entry->palette_index >= structure_render_halo2_globals.palette_count ||
		!(texture = bitmaps_halo2_texture(lighting->bitmap_tag_index, entry->bitmap_index)))
	{
		return FALSE;
	}
	shaders_halo2_lightmap_set(texture, &structure_render_halo2_globals.palettes[entry->palette_index]);
	return TRUE;
}

/* the baked vertex light of an instance (K visible_part_draw_record's
streams): its colors (K lightmap_get_vertex_color_stream @retail 0x4dc60,
stream 1, four bytes a vertex in _vertex_layout_color, three otherwise)
and directions (K lightmap_get_vertex_direction_stream, stream 0, four
bytes a vertex), each from the instance's first vertex */
struct structure_render_halo2_vertex_light
{
	struct geometry_stream_halo2 const *colors;
	long colors_offset;
	struct geometry_stream_halo2 const *directions;
	long directions_offset;
};

/* K visible_part_draw_record's lightmap for an instance (@retail 0x4d0b0
with K visible_geometry_get_lightmap_kind @retail 0x2d000): the
instance's vertex lighting block read, then its page and palette (K
s_level_lightmap::instance_bitmaps) and its vertex light. The lightmap
kind: bitmap, vertex colors, or none (the block not read) */
static long structure_render_halo2_instance_lightmap(
	long instance_index,
	struct structure_instance_halo2 const *instance,
	struct structure_render_halo2_vertex_light *light)
{
	struct level_lightmap_halo2 const *lighting = structure_render_halo2_globals.lighting;
	struct lightmap_vertex_run_halo2 const *run;
	struct lightmap_vertex_resource_halo2 *resource;
	struct lightmap_bitmap_entry_halo2 const *entry;
	struct D3DBaseTexture *texture = NULL;
	long first_vertex;

	memset(light, 0, sizeof(*light));
	shaders_halo2_lightmap_set(NULL, NULL);
	if (!lighting || lighting->bitmap_tag_index == NONE || !lighting->instance_runs || !lighting->resources ||
		!lighting->instance_bitmaps)
	{
		return _lightmap_kind_halo2_none;
	}
	run = (struct lightmap_vertex_run_halo2 const *)xbox_pointer(lighting->instance_runs) + instance_index;
	if (run->resource_index >= (unsigned short)lighting->resource_count)
		return _lightmap_kind_halo2_none;
	resource = (struct lightmap_vertex_resource_halo2 *)xbox_pointer(lighting->resources) + run->resource_index;
	if (!geometry_cache_halo2_block_acquire(&resource->block))
		return _lightmap_kind_halo2_none;
	if (resource->runtime && run->first_vertices)
	{
		struct lightmap_vertex_streams_halo2 const *streams = xbox_pointer(resource->runtime);

		first_vertex = *(unsigned short const *)xbox_pointer(run->first_vertices);
		if (streams->count >= 2 && streams->streams)
		{
			struct geometry_stream_halo2 const *list = xbox_pointer(streams->streams);

			if (resource->flags & LIGHTMAP_HALO2_HAS_VERTEX_COLORS_FLAG)
			{
				light->colors = &list[1];
				light->colors_offset = first_vertex * (list[1].format == VERTEX_LAYOUT_HALO2_COLOR ? 4 : 3);
			}
			if (resource->flags & LIGHTMAP_HALO2_HAS_VERTEX_DIRECTIONS_FLAG)
			{
				light->directions = &list[0];
				light->directions_offset = first_vertex * 4;
			}
			/* (MCC's: the colors four bytes a vertex as the Xbox's
			_vertex_layout_color, the directions real3, 12) */
			if (halo2_mcc_loaded())
			{
				light->colors_offset = first_vertex * list[1].stride;
				light->directions_offset = first_vertex * list[0].stride;
			}
		}
	}
	entry = (struct lightmap_bitmap_entry_halo2 const *)xbox_pointer(lighting->instance_bitmaps) + instance_index;
	/* K lightmap_palette_select: the palette where the entry names one */
	if (entry->bitmap_index != NONE && entry->palette_index >= 0 &&
		entry->palette_index < structure_render_halo2_globals.palette_count)
	{
		texture = bitmaps_halo2_texture(lighting->bitmap_tag_index, entry->bitmap_index);
		shaders_halo2_lightmap_set(texture, &structure_render_halo2_globals.palettes[entry->palette_index]);
	}
	return instance->uses_vertex_lightmap ? _lightmap_kind_halo2_vertex_colors : _lightmap_kind_halo2_bitmap;
}

/* the structure's parts in a mode: depth only (ours: every part's depth,
for the passes that test for an equal depth and write none, until the
stages before them lay it as on the Xbox), one flat color a material, or
the material's passes for the mode (K draw_render_mode, the view queue's
structure parts) */
enum
{
	_structure_draw_halo2_depth,
	_structure_draw_halo2_flat,
	_structure_draw_halo2_passes,
};

/* K's visible entry of a section: a cluster, or an instance */
struct structure_render_halo2_entry
{
	long cluster_index;
	struct structure_instance_halo2 const *instance;
};

/* what a part in the transparent queue draws from (K
s_transparent_material_item: the material and the part's handle) */
struct structure_render_halo2_queued_part
{
	struct geometry_part_summary_halo2 const *info;
	struct draw_geometry_halo2 const *geometry;
	struct structure_instance_halo2 const *instance;
	long part_index;
	long shader_tag_index;
};

static boolean structure_render_halo2_transparent_queue_on(
	void)
{
	char const *value = getenv("HALO_H2_ENGINE_TRANSPARENT_QUEUE");

	return !value || *value != '0';
}

/* K visible_part_draw_record (@retail 0x4d0b0) for one part: its
material's passes in a mode. TRUE if a pass drew */
static boolean structure_render_halo2_part_passes(
	long draw,
	long mode,
	struct geometry_part_summary_halo2 const *info,
	struct draw_geometry_halo2 const *geometry,
	struct geometry_part_range_halo2 const *part,
	long shader_tag_index,
	long lightmap_kind,
	struct structure_render_halo2_vertex_light const *light,
	boolean counted,
	struct structure_render_halo2_statistics *statistics)
{
	static struct structure_render_halo2_vertex_light const no_light;
	unsigned short const *indices = xbox_pointer(geometry->indices);
	long variant_index = structure_render_halo2_variant(mode, part, lightmap_kind);
	long pass_count;
	long pass_index;
	boolean drawn = FALSE;

	pass_count = shader_tag_index != NONE ? shaders_halo2_stage_pass_count(shader_tag_index, 0, mode) : 0;
	if (draw != _structure_draw_halo2_passes && pass_count > 1)
		pass_count = 1;
	for (pass_index = 0; pass_index < pass_count; pass_index++)
	{
		struct shader_pass_variant_halo2 const *variant = shaders_halo2_pass_variant(shader_tag_index, 0, mode,
			pass_index, variant_index, NULL);
		D3DPIXELSHADERDEF program;

		if (halo2_mcc_loaded())
		{
			/* (MCC's: our programs, shaders_halo2.c; they read the
			compression rows, which a model drawn before may have left set:
			the level's are identity) */
			rasterizer_halo2_compression_set(NULL, 0);
			if (!shaders_halo2_set_vertex_shader_mcc(shader_tag_index, mode, pass_index, variant_index,
				(long)info->vertex_kind, geometry, (light ? light : &no_light)->colors, (light ? light : &no_light)->colors_offset,
				(light ? light : &no_light)->directions, (light ? light : &no_light)->directions_offset))
				continue;
		}
		else if (!variant || variant->vertex_shader_tag == NONE ||
			!shaders_halo2_set_vertex_shader_lit(variant->vertex_shader_tag, info, part->type, geometry,
				(light ? light : &no_light)->colors, (light ? light : &no_light)->colors_offset,
				(light ? light : &no_light)->directions, (light ? light : &no_light)->directions_offset))
		{
			continue;
		}
		if (draw == _structure_draw_halo2_passes &&
			shaders_halo2_pass_apply(shader_tag_index, 0, mode, pass_index, variant_index, &variant))
		{
			if (counted)
				statistics->passes_textured++;
		}
		else
		{
			if (draw == _structure_draw_halo2_passes)
				continue;
			shaders_halo2_flat_program(&program, draw == _structure_draw_halo2_depth ? 0 :
				structure_render_halo2_flat_color(part->material_index));
			D3DDevice_SetPixelShaderProgram(&program);
		}
		/* K render_queue.cpp: a level's parts are lists (only a model's
		visible entries have strips) */
		D3DDevice_DrawIndexedVertices(D3DPT_TRIANGLELIST, part->count, indices + part->first);
		drawn = TRUE;
	}
	return drawn;
}

static void structure_render_halo2_instance_transform(struct structure_instance_halo2 const *instance);

/* K transparent_plane_find (render_device.cpp @retail 0x1e280): a
part's sort plane, of a cluster's section or an instance's definition
(K keeps them in a hash table; the level's block, searched, gives the same
plane) */
static struct transparent_plane_halo2 const *structure_render_halo2_transparent_plane(
	struct structure_bsp_render_halo2 const *bsp,
	long index,
	boolean is_instance,
	long part_index)
{
	struct transparent_plane_halo2 const *planes;
	unsigned short key = (unsigned short)((is_instance ? TRANSPARENT_PLANE_HALO2_IS_INSTANCE_FLAG : 0) |
		(((unsigned long)part_index & 0x7FFF) << TRANSPARENT_PLANE_HALO2_PART_SHIFT));
	long plane_index;

	if (bsp->transparent_planes.count <= 0 || !bsp->transparent_planes.address)
		return NULL;
	planes = xbox_pointer(bsp->transparent_planes.address);
	for (plane_index = 0; plane_index < bsp->transparent_planes.count; plane_index++)
	{
		if (planes[plane_index].index == (short)index && planes[plane_index].instance_and_part == key)
			return &planes[plane_index];
	}
	return NULL;
}

/* K visible_part_draw_transparent (render_queue.cpp @retail 0x41020): a
queued part's transparent passes, its instance placed first (K
visible_entry_set_transform) */
static void structure_render_halo2_queued_part_draw(
	void const *payload)
{
	struct structure_render_halo2_queued_part const *queued = payload;
	struct geometry_part_range_halo2 const *parts = xbox_pointer(queued->geometry->parts);

	if (queued->instance)
		structure_render_halo2_instance_transform(queued->instance);
	structure_render_halo2_part_passes(_structure_draw_halo2_passes, _render_mode_halo2_transparent, queued->info,
		queued->geometry, &parts[queued->part_index], queued->shader_tag_index, _lightmap_kind_halo2_none, NULL, FALSE, NULL);
}

/* K render_queue_add_visible_part's transparent item (@retail 0x41040)
with visible_part_get_sort_info (@retail 0x45ce0): a cluster's part at its
position, an instance's at its center, with the part's sort plane (an
instance's turned and moved by its transform). FALSE: the queue is full */
static boolean structure_render_halo2_part_queue(
	struct structure_bsp_render_halo2 const *bsp,
	struct structure_render_halo2_entry const *entry,
	struct geometry_part_summary_halo2 const *info,
	struct draw_geometry_halo2 const *geometry,
	long part_index,
	long shader_tag_index)
{
	struct geometry_part_range_halo2 const *part = (struct geometry_part_range_halo2 const *)xbox_pointer(geometry->parts) + part_index;
	struct structure_render_halo2_queued_part queued;
	struct transparent_plane_halo2 const *found;
	real_plane3d plane;
	real_point3d position;

	if (entry->instance)
	{
		real_matrix4x3 const *transform = &entry->instance->transform;

		found = structure_render_halo2_transparent_plane(bsp, entry->instance->definition_index, TRUE, part_index);
		position = entry->instance->center;
		if (found)
		{
			real_vector3d const *normal = &found->sort_plane.n;

			/* (K matrix_transform_vector: turned, without the scale) */
			plane.n.i = transform->forward.i * normal->i + transform->left.i * normal->j + transform->up.i * normal->k;
			plane.n.j = transform->forward.j * normal->i + transform->left.j * normal->j + transform->up.j * normal->k;
			plane.n.k = transform->forward.k * normal->i + transform->left.k * normal->j + transform->up.k * normal->k;
			plane.d = found->sort_plane.d * transform->scale + transform->position.z * plane.n.k +
				transform->position.y * plane.n.j + transform->position.x * plane.n.i;
		}
	}
	else
	{
		found = structure_render_halo2_transparent_plane(bsp, entry->cluster_index, FALSE, part_index);
		position.x = part->point3d_position[0];
		position.y = part->point3d_position[1];
		position.z = part->point3d_position[2];
		if (found)
			plane = found->sort_plane;
	}
	queued.info = info;
	queued.geometry = geometry;
	queued.instance = entry->instance;
	queued.part_index = part_index;
	queued.shader_tag_index = shader_tag_index;
	return transparent_queue_halo2_add(shaders_halo2_sort_type(shader_tag_index), &position, 0.0f, found ? &plane : NULL,
		structure_render_halo2_queued_part_draw, &queued, (long)sizeof(queued));
}

/* K the view queue's parts of a cluster's or an instance's section (K
render_queue_add_visible_part, then visible_part_draw_record @retail
0x4d0b0): each part with its material's passes; in the transparent mode a
part whose material draws in the transparent stage is queued */
static void structure_render_halo2_section_parts(
	struct structure_bsp_render_halo2 const *bsp,
	long draw,
	long mode,
	struct structure_render_halo2_entry const *entry,
	struct geometry_part_summary_halo2 const *info,
	struct draw_geometry_halo2 const *geometry,
	long lightmap_kind,
	struct structure_render_halo2_vertex_light const *light,
	boolean counted,
	struct structure_render_halo2_statistics *statistics)
{
	struct geometry_part_range_halo2 const *parts;
	boolean queues = draw == _structure_draw_halo2_passes && mode == _render_mode_halo2_transparent &&
		structure_render_halo2_transparent_queue_on();
	long part_index;

	if (!geometry->parts || !geometry->indices)
		return;
	parts = xbox_pointer(geometry->parts);
	for (part_index = 0; part_index < geometry->part_count; part_index++)
	{
		struct geometry_part_range_halo2 const *part = &parts[part_index];
		struct material_shader_reference_halo2 const *material;
		long shader_tag_index = NONE;
		boolean drawn;

		if (counted)
			statistics->parts++;
		if (part->type == _geometry_part_halo2_not_drawn || part->type == _geometry_part_halo2_not_drawn_without_lightmap ||
			!part->count || (unsigned long)part->first + part->count > (unsigned long)geometry->index_count)
		{
			continue;
		}
		material = TAG_BLOCK_HALO2_GET(&bsp->materials, part->material_index, struct material_shader_reference_halo2);
		if (material)
			shader_tag_index = material->shader_tag_index;
		if (queues && shader_tag_index != NONE)
		{
			/* K render_queue_add_visible_part: the regular queue takes a
			part with a stage besides the transparent one, the transparent
			queue one with the transparent stage */
			unsigned long stage_mask = shaders_halo2_stage_mask(shader_tag_index, 0);
			unsigned long transparent_flag = 1UL << _render_mode_halo2_transparent;

			if (stage_mask & transparent_flag)
			{
				if (structure_render_halo2_part_queue(bsp, entry, info, geometry, part_index, shader_tag_index) && counted)
					statistics->parts_queued++;
			}
			if (!(stage_mask & ~transparent_flag))
				continue;
		}
		drawn = structure_render_halo2_part_passes(draw, mode, info, geometry, part, shader_tag_index, lightmap_kind, light,
			counted, statistics);
		if (!counted)
			continue;
		if (!drawn)
		{
			if ((shaders_halo2_debug() & 32768) && mode == _render_mode_halo2_lightmap)
				shaders_halo2_refused("not drawn: part %ld type %d material %d shader %s template %s", part_index, (int)part->type,
					(int)part->material_index, shader_tag_index != NONE ? cache_files_halo2_tag_name(shader_tag_index) : "-",
					shaders_halo2_template_name(shader_tag_index));
			statistics->passes_missing++;
			continue;
		}
		statistics->passes_found++;
		statistics->parts_drawn++;
		statistics->triangles += part->count / 3;
	}
}

/* K visible_entry_set_transform (@retail 0x4d830): an instance's
transform as the node rows (its axes without the scale, as K uploads
them) */
static void structure_render_halo2_instance_transform(
	struct structure_instance_halo2 const *instance)
{
	real_matrix4x3 const *matrix = &instance->transform;
	float constants[12];

	constants[0] = matrix->forward.i;
	constants[1] = matrix->left.i;
	constants[2] = matrix->up.i;
	constants[3] = matrix->position.x;
	constants[4] = matrix->forward.j;
	constants[5] = matrix->left.j;
	constants[6] = matrix->up.j;
	constants[7] = matrix->position.y;
	constants[8] = matrix->forward.k;
	constants[9] = matrix->left.k;
	constants[10] = matrix->up.k;
	constants[11] = matrix->position.z;
	D3DDevice_SetVertexShaderConstant(VERTEX_CONSTANT_HALO2_NODES, constants, 3);
}

/* K visibility_submit_instances (@retail visibility_query.cpp): an
instance's size on screen; it fades out from 32 to 25 pixels across, a
small one counting as 1.75 times as large. FALSE: fully faded (ours: no
fade between, an instance is drawn whole or not at all) */
static boolean structure_render_halo2_instance_shown(
	struct structure_instance_halo2 const *instance,
	real const *camera_position)
{
	real dx = instance->center.x - camera_position[0];
	real dy = instance->center.y - camera_position[1];
	real dz = instance->center.z - camera_position[2];
	real const *forward = shaders_halo2_camera_forward_get();
	real depth;
	real screen_size;

	depth = dx * forward[0] + dy * forward[1] + dz * forward[2];
	if (depth < 0.0001f)
		return TRUE; /* (K: the view depth is at least the near plane) */
	screen_size = (instance->radius / depth) * rasterizer_halo2_screen_scale_y() * 2.0f;
	if (instance->radius < 0.13f)
		screen_size *= 1.75f;
	return (screen_size - 25.0f) * (1.0f / 7.0f) > 0.0f;
}

static boolean structure_render_halo2_instances_on(
	void)
{
	char const *value = getenv("HALO_H2_ENGINE_INSTANCES");

	return !value || *value != '0';
}

/* K visibility_gather_clusters_and_instances (@retail 0x134390) and
visibility_submit_instances: the found clusters' instances, each once
(K also tests each against the view volumes; not yet) */
static void structure_render_halo2_instances(
	struct structure_bsp_render_halo2 const *bsp,
	long draw,
	long mode,
	real const *camera_position,
	boolean counted,
	struct structure_render_halo2_statistics *statistics)
{
	static unsigned long seen[STRUCTURE_RENDER_HALO2_INSTANCE_LIMIT / 32];
	long cluster_index;

	if (!structure_render_halo2_instances_on() || !bsp->instances.address || !bsp->instance_definitions.address)
		return;
	memset(seen, 0, sizeof(seen));
	for (cluster_index = 0; cluster_index < bsp->clusters.count; cluster_index++)
	{
		struct level_cluster_halo2 *cluster = TAG_BLOCK_HALO2_GET(&bsp->clusters, cluster_index, struct level_cluster_halo2);
		short const *instance_indices;
		long reference;

		if (!cluster || !structure_render_halo2_cluster_visible(cluster_index, cluster) ||
			cluster->instance_indices.count <= 0 || !cluster->instance_indices.address)
		{
			continue;
		}
		instance_indices = xbox_pointer(cluster->instance_indices.address);
		for (reference = 0; reference < cluster->instance_indices.count; reference++)
		{
			long instance_index = instance_indices[reference];
			struct structure_instance_halo2 const *instance;
			struct structure_instance_definition_halo2 *definition;
			struct structure_render_halo2_vertex_light light;
			struct structure_render_halo2_entry entry;
			long lightmap_kind = _lightmap_kind_halo2_none;

			if (instance_index < 0 || instance_index >= bsp->instances.count || instance_index >= STRUCTURE_RENDER_HALO2_INSTANCE_LIMIT ||
				((seen[instance_index >> 5] >> (instance_index & 31)) & 1))
			{
				continue;
			}
			seen[instance_index >> 5] |= 1UL << (instance_index & 31);
			instance = (struct structure_instance_halo2 const *)xbox_pointer(bsp->instances.address) + instance_index;
			if (instance->definition_index < 0 || instance->definition_index >= bsp->instance_definitions.count)
				continue;
			definition = (struct structure_instance_definition_halo2 *)xbox_pointer(bsp->instance_definitions.address) +
				instance->definition_index;
			if (!structure_render_halo2_instance_shown(instance, camera_position) ||
				!geometry_cache_halo2_block_acquire(&definition->section.block) || !definition->section.geometry)
			{
				continue;
			}
			if (counted)
			{
				statistics->instances++;
				if (instance->uses_vertex_lightmap)
					statistics->instances_vertex_lit++;
			}
			memset(&light, 0, sizeof(light));
			if (draw == _structure_draw_halo2_passes && mode == _render_mode_halo2_lightmap && structure_render_halo2_lightmaps_on())
				lightmap_kind = structure_render_halo2_instance_lightmap(instance_index, instance, &light);
			structure_render_halo2_instance_transform(instance);
			entry.cluster_index = cluster_index;
			entry.instance = instance;
			structure_render_halo2_section_parts(bsp, draw, mode, &entry, &definition->section.info,
				xbox_pointer(definition->section.geometry), lightmap_kind, &light, counted, statistics);
		}
	}
}

static void structure_render_halo2_parts(
	struct structure_bsp_render_halo2 const *bsp,
	long draw,
	long mode,
	real const *camera_position,
	struct structure_render_halo2_statistics *statistics)
{
	boolean counted = mode != _render_mode_halo2_offscreen && draw != _structure_draw_halo2_depth;
	long cluster_index;

	for (cluster_index = 0; cluster_index < bsp->clusters.count; cluster_index++)
	{
		struct level_cluster_halo2 *cluster = TAG_BLOCK_HALO2_GET(&bsp->clusters, cluster_index, struct level_cluster_halo2);
		struct structure_render_halo2_entry entry;
		boolean lightmapped;

		if (!cluster || !structure_render_halo2_cluster_visible(cluster_index, cluster) ||
			!geometry_cache_halo2_block_acquire(&cluster->section.block) || !cluster->section.geometry)
		{
			continue;
		}
		if (counted)
			statistics->clusters_linked++;
		/* (HALO_H2_ENGINE_LIGHTMAPS=0 draws without them, to compare) */
		lightmapped = draw == _structure_draw_halo2_passes && mode == _render_mode_halo2_lightmap &&
			structure_render_halo2_lightmaps_on() && structure_render_halo2_cluster_lightmap(cluster_index);
		entry.cluster_index = cluster_index;
		entry.instance = NULL;
		structure_render_halo2_section_parts(bsp, draw, mode, &entry, &cluster->section.info, xbox_pointer(cluster->section.geometry),
			lightmapped ? _lightmap_kind_halo2_bitmap : _lightmap_kind_halo2_none, NULL, counted, statistics);
	}
	structure_render_halo2_instances(bsp, draw, mode, camera_position, counted, statistics);
}

/* ---------- public code */

/* K render_view_passes' order of modes (render_lights_shadows_sky.cpp):
the offscreen mode into its target, then the lightmap mode reading it. So
far these two, after a depth pass of ours */
void structure_render_halo2_draw(
	real const *camera_position,
	struct structure_render_halo2_statistics *statistics)
{
	struct structure_bsp_render_halo2 const *bsp = cache_files_halo2_structure_bsp_data();
	boolean flat = structure_render_halo2_flat();

	memset(statistics, 0, sizeof(*statistics));
	if (!bsp)
		return;
	statistics->clusters = bsp->clusters.count;
	if (flat)
	{
		structure_render_halo2_parts(bsp, _structure_draw_halo2_flat, _render_mode_halo2_lightmap, camera_position, statistics);
		return;
	}
	if (!structure_render_halo2_globals.lighting)
		structure_render_halo2_lightmap_palettes_load();
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, 0);
	D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	structure_render_halo2_parts(bsp, _structure_draw_halo2_depth, _render_mode_halo2_lightmap, camera_position, statistics);
	if (structure_render_halo2_objects_on())
		object_render_halo2_draw(camera_position, _render_mode_halo2_lightmap, TRUE, statistics);
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
	if (rasterizer_halo2_offscreen_begin())
	{
		structure_render_halo2_parts(bsp, _structure_draw_halo2_passes, _render_mode_halo2_offscreen, camera_position, statistics);
		shaders_halo2_reset();
		if (structure_render_halo2_objects_on())
			object_render_halo2_draw(camera_position, _render_mode_halo2_offscreen, FALSE, statistics);
		rasterizer_halo2_offscreen_end();
		shaders_halo2_engine_texture_set(_engine_texture_halo2_offscreen, rasterizer_halo2_offscreen_texture());
		shaders_halo2_engine_texture_set(_engine_texture_halo2_offscreen_with_size, rasterizer_halo2_offscreen_texture());
	}
	shaders_halo2_engine_texture_set(_engine_texture_halo2_globals_0c, structure_render_halo2_globals_bitmap());
	/* K texture_stage_bind_engine_texture (render_device.cpp, _engine_texture_depth_lookup_first and
	_second): the render globals' depth_lookup_bitmap's first two bitmaps, for the fog mode's passes */
	shaders_halo2_engine_texture_set(_engine_texture_halo2_depth_lookup_first, structure_render_halo2_globals_reference_bitmap(0x10, 0));
	shaders_halo2_engine_texture_set(_engine_texture_halo2_depth_lookup_second, structure_render_halo2_globals_reference_bitmap(0x10, 1));
	structure_render_halo2_parts(bsp, _structure_draw_halo2_passes, _render_mode_halo2_lightmap, camera_position, statistics);
	/* K shader_state_reset: the last pass's closing states */
	shaders_halo2_reset();
	if (structure_render_halo2_objects_on())
		object_render_halo2_draw(camera_position, _render_mode_halo2_lightmap, FALSE, statistics);
}

/* K render_mode_draw_configured for a later mode of render_view_passes
(the fog mode after the sky, the transparent mode): the structure's parts
with the mode's passes, then the objects' */
void structure_render_halo2_draw_mode(
	real const *camera_position,
	long mode,
	struct structure_render_halo2_statistics *statistics)
{
	struct structure_bsp_render_halo2 const *bsp = cache_files_halo2_structure_bsp_data();

	memset(statistics, 0, sizeof(*statistics));
	if (!bsp || structure_render_halo2_flat())
		return;
	structure_render_halo2_parts(bsp, _structure_draw_halo2_passes, mode, camera_position, statistics);
	shaders_halo2_reset();
	if (structure_render_halo2_objects_on())
		object_render_halo2_draw(camera_position, mode, FALSE, statistics);
	shaders_halo2_reset();
}

#endif
