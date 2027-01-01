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

static boolean structure_render_halo2_flat(
	void)
{
	char const *value = getenv("HALO_H2_ENGINE_LOOK");

	/* (the passes' look, HALO_H2_ENGINE_LOOK=passes, needs the offscreen
	stage's target first: the default stays flat until then) */
	return !value || strcmp(value, "passes") != 0;
}

/* ---------- public code */

/* the structure's parts, in one of two passes: depth only (every part's
depth, for the lightmap stage's passes, which test for an equal depth and
write none: on the Xbox the offscreen stage lays it, K
render_lights_shadows_sky.cpp's order of modes; ours until that stage is
drawn), or the lightmap stage's passes */
static void structure_render_halo2_parts(
	struct structure_bsp_render_halo2 const *bsp,
	boolean depth_only,
	boolean flat,
	struct structure_render_halo2_statistics *statistics)
{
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
		if (!depth_only)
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
			struct shader_pass_variant_halo2 const *variant = NULL;
			D3DPIXELSHADERDEF program;
			long shader_tag_index = NONE;

			if (!depth_only)
				statistics->parts++;
			if (part->type == _geometry_part_halo2_not_drawn || part->type == _geometry_part_halo2_not_drawn_without_lightmap ||
				!part->count || (unsigned long)part->first + part->count > (unsigned long)geometry->index_count)
			{
				continue;
			}
			material = TAG_BLOCK_HALO2_GET(&bsp->materials, part->material_index, struct material_shader_reference_halo2);
			if (material)
				shader_tag_index = material->shader_tag_index;
			/* K material_stage_choose_variant (@retail 0x15d70): the lightmap
			stage's variant is the lightmap's kind; a part with no lightmap
			draws with _lightmap_kind_none */
			if (shader_tag_index != NONE)
			{
				variant = shaders_halo2_pass_variant(shader_tag_index, 0, _render_mode_halo2_lightmap, 0,
					part->type == _geometry_part_halo2_without_lightmap || !flat ? _lightmap_kind_halo2_none :
					_lightmap_kind_halo2_bitmap, NULL);
				if (!variant)
				{
					variant = shaders_halo2_pass_variant(shader_tag_index, 0, _render_mode_halo2_lightmap, 0,
						_lightmap_kind_halo2_none, NULL);
				}
			}
			if (!variant || variant->vertex_shader_tag == NONE)
			{
				if (!depth_only)
					statistics->passes_missing++;
				continue;
			}
			if (!shaders_halo2_set_vertex_shader(variant->vertex_shader_tag, &cluster->section.info, part->type, geometry))
				continue;
			if (depth_only)
			{
				shaders_halo2_flat_program(&program, 0);
				D3DDevice_SetPixelShaderProgram(&program);
				D3DDevice_DrawIndexedVertices(D3DPT_TRIANGLELIST, part->count, indices + part->first);
				continue;
			}
			statistics->passes_found++;
			/* the textured look: the pass's own program and bitmaps, without
			the lightmap for now (its variant for no lightmap) */
			if (flat || !shaders_halo2_pass_apply(shader_tag_index, 0, _render_mode_halo2_lightmap, 0,
				_lightmap_kind_halo2_none, &variant))
			{
				shaders_halo2_flat_program(&program, structure_render_halo2_flat_color(part->material_index));
				D3DDevice_SetPixelShaderProgram(&program);
			}
			else
			{
				statistics->passes_textured++;
			}
			/* K render_queue.cpp: a level's parts are lists (only a model's
			visible entries have strips) */
			D3DDevice_DrawIndexedVertices(D3DPT_TRIANGLELIST, part->count, indices + part->first);
			statistics->parts_drawn++;
			statistics->triangles += part->count / 3;
		}
	}
}

void structure_render_halo2_draw(
	struct structure_render_halo2_statistics *statistics)
{
	struct structure_bsp_render_halo2 const *bsp = cache_files_halo2_structure_bsp_data();
	boolean flat = structure_render_halo2_flat();

	memset(statistics, 0, sizeof(*statistics));
	if (!bsp)
		return;
	statistics->clusters = bsp->clusters.count;
	if (!flat)
	{
		D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, 0);
		D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
		D3DDevice_SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
		structure_render_halo2_parts(bsp, TRUE, flat, statistics);
		D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
	}
	structure_render_halo2_parts(bsp, FALSE, flat, statistics);
}

#endif
