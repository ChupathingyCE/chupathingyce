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

Not yet Kirk's: which clusters are drawn (every cluster here; K
visibility_query_run walks the portals from the camera's), the queue's
sort by shader, the passes after the lightmap stage.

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
#include "rasterizer/rasterizer_halo2.h"
#include "../definitions/globals_definitions_halo2.h"
#include <xdk_d3d8.h>

#include <stdlib.h>
#include <string.h>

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
static struct D3DBaseTexture *structure_render_halo2_globals_bitmap(
	void)
{
	struct globals_halo2 const *globals = globals_halo2_get();
	unsigned char const *settings;

	if (!globals || globals->render_settings.count <= 0 ||
		!(settings = tag_block_halo2_element(&globals->render_settings, 0, 0x10)))
	{
		return NULL;
	}
	return bitmaps_halo2_texture(*(long const *)(settings + 0xC), 0);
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
part's lightmap kind, none for a part without one (and, until the
lightmaps are bound, for every part); other stages' is 0 */
static long structure_render_halo2_variant(
	long mode,
	struct geometry_part_range_halo2 const *part)
{
	(void)part;
	return mode == _render_mode_halo2_lightmap ? _lightmap_kind_halo2_none : 0;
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

static void structure_render_halo2_parts(
	struct structure_bsp_render_halo2 const *bsp,
	long draw,
	long mode,
	struct structure_render_halo2_statistics *statistics)
{
	boolean counted = mode == _render_mode_halo2_lightmap && draw != _structure_draw_halo2_depth;
	long cluster_index;

	for (cluster_index = 0; cluster_index < bsp->clusters.count; cluster_index++)
	{
		struct level_cluster_halo2 *cluster = TAG_BLOCK_HALO2_GET(&bsp->clusters, cluster_index, struct level_cluster_halo2);
		struct draw_geometry_halo2 const *geometry;
		struct geometry_part_range_halo2 const *parts;
		unsigned short const *indices;
		long part_index;

		if (!cluster || !geometry_cache_halo2_block_acquire(&cluster->section.block) || !cluster->section.geometry)
			continue;
		if (counted)
			statistics->clusters_linked++;
		geometry = xbox_pointer(cluster->section.geometry);
		if (!geometry->parts || !geometry->indices)
			continue;
		parts = xbox_pointer(geometry->parts);
		indices = xbox_pointer(geometry->indices);
		for (part_index = 0; part_index < geometry->part_count; part_index++)
		{
			struct geometry_part_range_halo2 const *part = &parts[part_index];
			struct material_shader_reference_halo2 const *material;
			long shader_tag_index = NONE;
			long variant_index = structure_render_halo2_variant(mode, part);
			long pass_count;
			long pass_index;
			boolean drawn = FALSE;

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
			pass_count = shader_tag_index != NONE ? shaders_halo2_stage_pass_count(shader_tag_index, 0, mode) : 0;
			if (draw != _structure_draw_halo2_passes && pass_count > 1)
				pass_count = 1;
			for (pass_index = 0; pass_index < pass_count; pass_index++)
			{
				struct shader_pass_variant_halo2 const *variant = shaders_halo2_pass_variant(shader_tag_index, 0, mode,
					pass_index, variant_index, NULL);
				D3DPIXELSHADERDEF program;

				if (!variant || variant->vertex_shader_tag == NONE ||
					!shaders_halo2_set_vertex_shader(variant->vertex_shader_tag, &cluster->section.info, part->type, geometry))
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
				/* K render_queue.cpp: a level's parts are lists (only a
				model's visible entries have strips) */
				D3DDevice_DrawIndexedVertices(D3DPT_TRIANGLELIST, part->count, indices + part->first);
				drawn = TRUE;
			}
			if (!counted)
				continue;
			if (!drawn)
			{
				statistics->passes_missing++;
				continue;
			}
			statistics->passes_found++;
			statistics->parts_drawn++;
			statistics->triangles += part->count / 3;
		}
	}
}

/* ---------- public code */

/* K render_view_passes' order of modes (render_lights_shadows_sky.cpp):
the offscreen mode into its target, then the lightmap mode reading it. So
far these two, after a depth pass of ours */
void structure_render_halo2_draw(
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
		structure_render_halo2_parts(bsp, _structure_draw_halo2_flat, _render_mode_halo2_lightmap, statistics);
		return;
	}
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, 0);
	D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	structure_render_halo2_parts(bsp, _structure_draw_halo2_depth, _render_mode_halo2_lightmap, statistics);
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
	if (rasterizer_halo2_offscreen_begin())
	{
		structure_render_halo2_parts(bsp, _structure_draw_halo2_passes, _render_mode_halo2_offscreen, statistics);
		rasterizer_halo2_offscreen_end();
		shaders_halo2_engine_texture_set(_engine_texture_halo2_offscreen, rasterizer_halo2_offscreen_texture());
		shaders_halo2_engine_texture_set(_engine_texture_halo2_offscreen_with_size, rasterizer_halo2_offscreen_texture());
	}
	shaders_halo2_engine_texture_set(_engine_texture_halo2_globals_0c, structure_render_halo2_globals_bitmap());
	structure_render_halo2_parts(bsp, _structure_draw_halo2_passes, _render_mode_halo2_lightmap, statistics);
}

#endif
