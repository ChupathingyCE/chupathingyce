/*
RENDER_MODEL_HALO2.C

Halo 2's render models drawn without an object, and the sky, which is one
(halo2_render.h): a model's default pose, its node matrices for the vertex
programs, and the parts of each region's first look at the second finest
detail level, with their materials' transparent passes.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/render_device.cpp (render_model_draw_with_nodes @retail
0x4c690, vertex_constants_set_current_nodes),
K/src/rendering/render_lights_shadows_sky.cpp (sky_model_render @retail
0x3ede0, sky_model_build_nodes @retail 0x3ea60, sky_transform_matrices),
K/src/objects/render_model_nodes_and_permutations.cpp
(render_model_get_default_orientations @retail 0x16d940,
render_model_build_node_matrices @retail 0x16d9c0),
K/src/rendering/render_model_matrices.cpp
(render_model_build_vertex_matrices), K/src/rendering/render_model_matrix_set.cpp
(node_matrices_build), K/src/rendering/object_render_cache.cpp
(render_model_get_shown_sections @retail 0x3e420),
K/src/maps/structure_cluster_portals.cpp (cluster_get_sky).

The sky is the camera's cluster's (K cluster_get_sky, with the cluster
the camera's visibility query found). Ours, for now: a model's blends are
left out (the sky's sections have none).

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
#include "../definitions/scenario_definitions_halo2.h"
#include "../mcc/halo2_mcc.h"
#include "halo2_render.h"
#include "rasterizer/rasterizer_halo2.h"
#include "objects/object_nodes_halo2.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <string.h>

/* ---------- constants */

#define RENDER_MODEL_TAG_HALO2 0x6D6F6465UL /* 'mode' */
#define SKY_TAG_HALO2 0x736B7920UL /* 'sky ' */

enum
{
	/* K k_scenario_first_sky_is_default_flag */
	SCENARIO_HALO2_FIRST_SKY_IS_DEFAULT_FLAG = 1 << 1,
	/* (ours) MCC's section node map, see render_model_halo2_section_node_map */
	RENDER_MODEL_HALO2_MCC_NODE_MAP_OFFSET = 0x68,
};

/* ---------- private code */

/* a node matrix as the vertex programs read it: three rows of x, y, z and
the position (K s_node_matrix) */
struct node_matrix_halo2
{
	real rows[3][4];
};

static void render_model_halo2_matrix_from_kirk(
	real const *kirk,
	real_matrix4x3 *matrix)
{
	/* K transform4x3f and real_matrix4x3: scale, forward, left, up, position */
	memcpy(matrix, kirk, sizeof(*matrix));
}

/* K matrix4x3_from_rigid_transform (@retail 0x1421f0; its rotation
matrix3x3_from_quaternion's, @retail 0x141e10): a node's pose as a matrix,
its quaternion's axes in Kirk's order (forward.j = xy + wz). Halo 1's
matrix4x3_from_orientation gives the transpose of this: its forward.j is
xy - wz */
static void render_model_halo2_matrix_from_orientation(
	real_matrix4x3 *out,
	real const rotation[4],
	real const translation[3])
{
	real norm_squared = rotation[0] * rotation[0] + rotation[1] * rotation[1] + rotation[2] * rotation[2] +
		rotation[3] * rotation[3];
	/* (K k_quaternion_norm_squared_epsilon: a shorter one is the identity) */
	real scale = norm_squared > 0.0001f ? 2.0f / norm_squared : 0.0f;
	real xs = rotation[0] * scale, ys = rotation[1] * scale, zs = rotation[2] * scale;
	real wx = rotation[3] * xs, wy = rotation[3] * ys, wz = rotation[3] * zs;
	real xx = rotation[0] * xs, xy = rotation[0] * ys, xz = rotation[0] * zs;
	real yy = rotation[1] * ys, yz = rotation[1] * zs, zz = rotation[2] * zs;

	out->scale = 1.0f;
	out->forward.i = 1.0f - (yy + zz);
	out->left.i = xy - wz;
	out->up.i = xz + wy;
	out->forward.j = xy + wz;
	out->left.j = 1.0f - (xx + zz);
	out->up.j = yz - wx;
	out->forward.k = xz - wy;
	out->left.k = yz + wx;
	out->up.k = 1.0f - (xx + yy);
	out->position.x = translation[0];
	out->position.y = translation[1];
	out->position.z = translation[2];
}

/* K render_model_get_default_orientations and render_model_build_node_matrices:
the default pose, each node placed by its parent from the root at the
origin, forward and up the world's */
static long render_model_halo2_default_pose(
	struct render_model_tag_halo2 const *model,
	real_matrix4x3 *matrices)
{
	static real_vector3d const forward = { { 1.0f, 0.0f, 0.0f } };
	static real_vector3d const up = { { 0.0f, 0.0f, 1.0f } };
	static real_point3d const origin = { { 0.0f, 0.0f, 0.0f } };
	long queue[RENDER_MODEL_HALO2_MAXIMUM_NODES];
	long read_index = 0;
	long write_index = 1;
	real_matrix4x3 root;
	long count = model->nodes.count;

	if (count <= 0 || count > RENDER_MODEL_HALO2_MAXIMUM_NODES)
		return 0;
	matrix4x3_from_point_and_vectors(&root, &origin, &forward, &up);
	queue[0] = 0;
	while (read_index != write_index)
	{
		long node_index = queue[read_index++];
		struct render_model_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&model->nodes, node_index,
			struct render_model_node_halo2);
		real_matrix4x3 local;

		if (!node)
			break;
		render_model_halo2_matrix_from_orientation(&local, node->default_rotation, node->default_translation);
		matrix4x3_multiply(node_index == 0 || node->parent_node_index < 0 || node->parent_node_index >= count ?
			&root : &matrices[node->parent_node_index], &local, &matrices[node_index]);
		if (node->next_sibling_node_index != NONE && write_index < RENDER_MODEL_HALO2_MAXIMUM_NODES)
			queue[write_index++] = node->next_sibling_node_index;
		if (node->first_child_node_index != NONE && write_index < RENDER_MODEL_HALO2_MAXIMUM_NODES)
			queue[write_index++] = node->first_child_node_index;
	}
	return count;
}

/* K render_model_build_vertex_matrices: each node's matrix times its
inverse default pose, as rows, the scale in the axes */
static void render_model_halo2_vertex_matrices(
	struct render_model_tag_halo2 const *model,
	real_matrix4x3 const *nodes,
	long count,
	struct node_matrix_halo2 *out)
{
	long index;

	for (index = 0; index < count; index++)
	{
		struct render_model_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&model->nodes, index,
			struct render_model_node_halo2);
		real_matrix4x3 inverse;
		real_matrix4x3 matrix;

		if (!node)
			break;
		render_model_halo2_matrix_from_kirk(node->inverse, &inverse);
		matrix4x3_multiply(&nodes[index], &inverse, &matrix);
		out[index].rows[0][0] = matrix.forward.i * matrix.scale;
		out[index].rows[0][1] = matrix.left.i * matrix.scale;
		out[index].rows[0][2] = matrix.up.i * matrix.scale;
		out[index].rows[0][3] = matrix.position.x;
		out[index].rows[1][0] = matrix.forward.j * matrix.scale;
		out[index].rows[1][1] = matrix.left.j * matrix.scale;
		out[index].rows[1][2] = matrix.up.j * matrix.scale;
		out[index].rows[1][3] = matrix.position.y;
		out[index].rows[2][0] = matrix.forward.k * matrix.scale;
		out[index].rows[2][1] = matrix.left.k * matrix.scale;
		out[index].rows[2][2] = matrix.up.k * matrix.scale;
		out[index].rows[2][3] = matrix.position.z;
	}
}

/* K vertex_constants_set_current_nodes and node_matrices_build's ranges: a
section's own node, else its node map's matrices in order, else the
model's first nodes */
/* a section's node map (K s_render_model_section_geometry's nodes): at
0x64 on the Xbox; MCC's section record is 4 bytes longer there (0x78
against 0x70), its map's fixup targets 0x68 (read off the sections' fixup
entries, ours) */
static void render_model_halo2_section_node_map(
	struct render_model_section_geometry_halo2 const *geometry,
	long *count,
	XPTR(unsigned char) *address)
{
	if (halo2_mcc_loaded())
	{
		struct fixup_pointer_halo2 const *map = (struct fixup_pointer_halo2 const *)((unsigned char const *)geometry +
			RENDER_MODEL_HALO2_MCC_NODE_MAP_OFFSET);

		*count = map->count;
		*address = map->pointer;
		return;
	}
	*count = geometry->node_count;
	*address = geometry->nodes;
}

static void render_model_halo2_section_nodes(
	struct render_model_tag_halo2 const *model,
	struct model_section_record_halo2 const *section,
	struct render_model_section_geometry_halo2 const *geometry,
	struct node_matrix_halo2 const *matrices,
	long matrix_count)
{
	struct node_matrix_halo2 mapped[RENDER_MODEL_HALO2_DEFAULT_SECTION_NODES];
	long count;
	long index;
	long map_count;
	XPTR(unsigned char) map_address;

	if (section->node_index != NONE)
	{
		if (section->node_index >= 0 && section->node_index < matrix_count)
			D3DDevice_SetVertexShaderConstant(VERTEX_CONSTANT_HALO2_NODES, &matrices[section->node_index], 3);
		return;
	}
	render_model_halo2_section_node_map(geometry, &map_count, &map_address);
	if (map_count > 0 && map_address)
	{
		unsigned char const *map = xbox_pointer(map_address);

		count = map_count < (long)section->info.own_node_count ? map_count : section->info.own_node_count;
		if (count > RENDER_MODEL_HALO2_DEFAULT_SECTION_NODES)
			count = RENDER_MODEL_HALO2_DEFAULT_SECTION_NODES;
		for (index = 0; index < count; index++)
			mapped[index] = matrices[map[index] < matrix_count ? map[index] : 0];
		if (count > 0)
			D3DDevice_SetVertexShaderConstant(VERTEX_CONSTANT_HALO2_NODES, mapped, (DWORD)(count * 3));
		return;
	}
	count = section->info.node_count ? section->info.node_count :
		(model->nodes.count < RENDER_MODEL_HALO2_DEFAULT_SECTION_NODES ? model->nodes.count : RENDER_MODEL_HALO2_DEFAULT_SECTION_NODES);
	if (count > matrix_count)
		count = matrix_count;
	if (count > 0)
		D3DDevice_SetVertexShaderConstant(VERTEX_CONSTANT_HALO2_NODES, matrices, (DWORD)(count * 3));
}

/* K render_queue.cpp: a model's visible entries are strips (MCC's too:
drawn as lists, the sky loses most of its triangles; debug
HALO_H2_ENGINE_MCC_LISTS=1) */
static D3DPRIMITIVETYPE render_model_halo2_primitive(
	void)
{
	char const *debug = getenv("HALO_H2_ENGINE_MCC_LISTS");

	return halo2_mcc_loaded() && debug && *debug == '1' ? D3DPT_TRIANGLELIST : D3DPT_TRIANGLESTRIP;
}

/* a part's vertex program: the pass's own (the Xbox's NV2A microcode), or
on an MCC map ours (shaders_halo2_set_vertex_shader_mcc), where a section
with its node follows it as an instance does, and the others' vertices
take their nodes' rows (set by render_model_halo2_section_nodes). FALSE:
not drawn */
static boolean render_model_halo2_vertex_shader(
	long shader_tag_index,
	long mode,
	long pass_index,
	long variant_index,
	struct shader_pass_variant_halo2 const *variant,
	struct model_section_record_halo2 const *section,
	struct geometry_part_range_halo2 const *part,
	struct render_model_section_geometry_halo2 const *geometry)
{
	if (halo2_mcc_loaded())
	{
		/* a section with its own node follows it; a rigid section's
		vertices otherwise carry their node (MCC's layout 2) */
		long kind = section->node_index != NONE ? _vertex_kind_halo2_follows_one_node : (long)section->info.vertex_kind;

		return variant && shaders_halo2_set_vertex_shader_mcc(shader_tag_index, mode, pass_index, variant_index, kind | 0x10 /* compressed */,
			&geometry->geometry, NULL, 0, NULL, 0);
	}
	return variant && variant->vertex_shader_tag != NONE &&
		shaders_halo2_set_vertex_shader(variant->vertex_shader_tag, &section->info, part->type, &geometry->geometry);
}

/* ---------- public code */

/* K render_model_draw_with_nodes (@retail 0x4c690): a model without an
object, each region's first look at detail level 4, only the parts
without a lightmap, with their materials' transparent passes (the first
detail group, the first variant), both sides, as strips */
long render_model_halo2_draw_with_nodes(
	long render_model_index,
	real_matrix4x3 const *nodes,
	long node_count)
{
	struct render_model_tag_halo2 const *model = tag_get(RENDER_MODEL_TAG_HALO2, render_model_index);
	static struct node_matrix_halo2 matrices[RENDER_MODEL_HALO2_MAXIMUM_NODES];
	real const *bounds;
	long region_index;
	long parts_drawn = 0;

	if (!model || node_count <= 0)
		return 0;
	render_model_halo2_vertex_matrices(model, nodes, node_count, matrices);
	bounds = model->vertex_bounds.count > 0 ? xbox_pointer(model->vertex_bounds.address) : NULL;
	for (region_index = 0; region_index < model->regions.count; region_index++)
	{
		struct render_model_region_halo2 const *region = TAG_BLOCK_HALO2_GET(&model->regions, region_index,
			struct render_model_region_halo2);
		struct render_model_permutation_halo2 const *permutation;
		struct model_section_record_halo2 *section;
		struct render_model_section_geometry_halo2 const *geometry;
		struct geometry_part_range_halo2 const *parts;
		unsigned short const *indices;
		long section_index;
		long part_index;

		/* K render_model_get_shown_sections: the first look */
		if (!region || region->permutations.count <= 0 ||
			!(permutation = TAG_BLOCK_HALO2_GET(&region->permutations, 0, struct render_model_permutation_halo2)))
		{
			continue;
		}
		section_index = (unsigned char)permutation->section_indices[RENDER_MODEL_HALO2_WITHOUT_OBJECT_DETAIL_LEVEL];
		if (section_index == RENDER_MODEL_HALO2_NO_SECTION ||
			!(section = TAG_BLOCK_HALO2_GET(&model->sections, section_index, struct model_section_record_halo2)) ||
			section->info.vertex_count <= 0 || section->info.triangle_count <= 0 || section->info.part_count <= 0 ||
			!geometry_cache_halo2_block_acquire(&section->block) || !section->geometry)
		{
			continue;
		}
		geometry = xbox_pointer(section->geometry);
		if (!geometry->geometry.parts || !geometry->geometry.indices)
			continue;
		render_model_halo2_section_nodes(model, section, geometry, matrices, node_count);
		if (shaders_halo2_debug() & 512)
		{
			static long logged_sections = 0;

			if (logged_sections++ < 4)
			{
				shaders_halo2_refused("model %08lx section %ld: kind %u, compression %x, node %d, %ld mapped, %u nodes, %u own, %ld parts, "
					"%ld indices", (unsigned long)render_model_index, section_index, section->info.vertex_kind,
					section->info.compression_flags, section->node_index, halo2_mcc_loaded() ? ((struct fixup_pointer_halo2 const *)
					((unsigned char const *)geometry + RENDER_MODEL_HALO2_MCC_NODE_MAP_OFFSET))->count : geometry->node_count, section->info.node_count,
					section->info.own_node_count, (long)geometry->geometry.part_count, (long)geometry->geometry.index_count);
				if (geometry->geometry.streams)
				{
					struct geometry_stream_halo2 const *streams = xbox_pointer(geometry->geometry.streams);
					long stream;

					for (stream = 0; stream < geometry->geometry.stream_count && stream < 4; stream++)
						shaders_halo2_refused("stream %ld: layout %u, stride %u, %u vertices", stream, streams[stream].format,
							streams[stream].stride, streams[stream].vertex_count);
				}
				shaders_halo2_refused("node matrix 0: %.2f %.2f %.2f %.2f / %.2f %.2f %.2f %.2f / %.2f %.2f %.2f %.2f",
					matrices[0].rows[0][0], matrices[0].rows[0][1], matrices[0].rows[0][2], matrices[0].rows[0][3],
					matrices[0].rows[1][0], matrices[0].rows[1][1], matrices[0].rows[1][2], matrices[0].rows[1][3],
					matrices[0].rows[2][0], matrices[0].rows[2][1], matrices[0].rows[2][2], matrices[0].rows[2][3]);
			}
		}
		parts = xbox_pointer(geometry->geometry.parts);
		indices = xbox_pointer(geometry->geometry.indices);
		for (part_index = 0; part_index < geometry->geometry.part_count; part_index++)
		{
			struct geometry_part_range_halo2 const *part = &parts[part_index];
			struct material_shader_reference_halo2 const *material;
			long pass_count;
			long pass_index;

			/* (K: only a part without a lightmap has a first variant to draw) */
			if (part->material_index == NONE || part->type != _geometry_part_halo2_without_lightmap ||
				!part->count || (unsigned long)part->first + part->count > (unsigned long)geometry->geometry.index_count ||
				!(material = TAG_BLOCK_HALO2_GET(&model->materials, part->material_index, struct material_shader_reference_halo2)) ||
				material->shader_tag_index == NONE)
			{
				continue;
			}
			pass_count = shaders_halo2_stage_pass_count(material->shader_tag_index, 0, _render_mode_halo2_transparent);
			for (pass_index = 0; pass_index < pass_count; pass_index++)
			{
				struct shader_pass_variant_halo2 const *variant = shaders_halo2_pass_variant(material->shader_tag_index, 0,
					_render_mode_halo2_transparent, pass_index, 0, NULL);

				if (!render_model_halo2_vertex_shader(material->shader_tag_index, _render_mode_halo2_transparent, pass_index, 0, variant,
					section, part, geometry))
				{
					continue;
				}
				rasterizer_halo2_compression_set(bounds, bounds ? section->info.compression_flags : 0);
				if ((shaders_halo2_debug() & 2) || !shaders_halo2_pass_apply(material->shader_tag_index, 0, _render_mode_halo2_transparent, pass_index, 0,
					&variant))
				{
					D3DPIXELSHADERDEF program;

					/* (the flat debug program in its place (as the structure's), or nothing) */
					if (!(shaders_halo2_debug() & 2))
						continue;
					shaders_halo2_flat_program(&program, 0xFF40A0FFUL);
					D3DDevice_SetPixelShaderProgram(&program);
				}
				D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
				D3DDevice_DrawIndexedVertices(render_model_halo2_primitive(), part->count, indices + part->first);
				parts_drawn++;
			}
		}
	}
	shaders_halo2_reset();
	rasterizer_halo2_compression_set(NULL, 0);
	return parts_drawn;
}

/* K object_compute_node_matrices without an animation (object_nodes.cpp):
the model's default pose placed by the object's matrix */
long render_model_halo2_placed_nodes(
	long render_model_index,
	real_matrix4x3 const *world,
	real_matrix4x3 *nodes)
{
	struct render_model_tag_halo2 const *model = tag_get(RENDER_MODEL_TAG_HALO2, render_model_index);
	static real_matrix4x3 pose[RENDER_MODEL_HALO2_MAXIMUM_NODES];
	long count;
	long index;

	if (!model || (count = render_model_halo2_default_pose(model, pose)) <= 0)
		return 0;
	for (index = 0; index < count; index++)
		matrix4x3_multiply(world, &pose[index], &nodes[index]);
	return count;
}

/* K object_nodes_complete_for_rendering (object_transforms.cpp @retail
0xbd610) then the object's node matrices (K object_get_node_matrices), as
the view queue's model entry reads them: the pose the provider built
(source/objects/object_nodes_halo2.h), its deferred nodes completed first.
An object without them (NULL), or whose count isn't its model's, keeps
the model's default pose placed by its matrix */
long render_model_halo2_object_nodes(
	long object_index,
	long render_model_index,
	real_matrix4x3 const *world,
	real_matrix4x3 *nodes)
{
	struct render_model_tag_halo2 const *model = tag_get(RENDER_MODEL_TAG_HALO2, render_model_index);
	real_matrix4x3 const *posed;
	long count = 0;

	if (!model)
		return 0;
	object_halo2_nodes_complete_for_rendering(object_index);
	posed = object_halo2_node_matrices_get(object_index, &count);
	if (posed && count > 0 && count == model->nodes.count && count <= RENDER_MODEL_HALO2_MAXIMUM_NODES)
	{
		memcpy(nodes, posed, (size_t)count * sizeof(*nodes));
		return count;
	}
	return render_model_halo2_placed_nodes(render_model_index, world, nodes);
}

/* K the view queue's model entries (render_queue.cpp, t_record_fill for a
visible entry with a model tag): a model's shown sections at a detail
level, each part's passes for the mode with the entry's variant, drawn as
strips; depth draws the first pass's program with no color (ours, as the
structure's depth pass). The sections shown: K render_model_get_shown_sections
(object_render_cache.cpp @retail 0x3e420), each region's permutation from
the object's (clamped to the region's; NONE draws nothing there), or the
first without them. (Ours: the object's current permutations, where K reads
its drawing cache's copy of them) */
long render_model_halo2_draw_parts(
	long render_model_index,
	real_matrix4x3 const *nodes,
	long node_count,
	long detail_level,
	boolean depth,
	long mode,
	long variant_index,
	signed char const *permutations,
	long permutation_count)
{
	struct render_model_tag_halo2 const *model = tag_get(RENDER_MODEL_TAG_HALO2, render_model_index);
	static struct node_matrix_halo2 matrices[RENDER_MODEL_HALO2_MAXIMUM_NODES];
	real const *bounds;
	long region_index;
	long parts_drawn = 0;

	if (!model || node_count <= 0 || detail_level < 0 || detail_level >= RENDER_MODEL_HALO2_LEVEL_COUNT)
		return 0;
	render_model_halo2_vertex_matrices(model, nodes, node_count, matrices);
	bounds = model->vertex_bounds.count > 0 ? xbox_pointer(model->vertex_bounds.address) : NULL;
	for (region_index = 0; region_index < model->regions.count; region_index++)
	{
		struct render_model_region_halo2 const *region = TAG_BLOCK_HALO2_GET(&model->regions, region_index,
			struct render_model_region_halo2);
		struct render_model_permutation_halo2 const *permutation;
		struct model_section_record_halo2 *section;
		struct render_model_section_geometry_halo2 const *geometry;
		struct geometry_part_range_halo2 const *parts;
		unsigned short const *indices;
		long section_index;
		long part_index;

		long permutation_index = permutations ? (region_index < permutation_count ? permutations[region_index] : NONE) : 0;

		if (permutation_index != NONE && region && region->permutations.count > 0)
		{
			if (permutation_index < 0)
				permutation_index = 0;
			else if (permutation_index > region->permutations.count - 1)
				permutation_index = region->permutations.count - 1;
		}
		if (permutation_index == NONE || !region || region->permutations.count <= 0 ||
			!(permutation = TAG_BLOCK_HALO2_GET(&region->permutations, permutation_index, struct render_model_permutation_halo2)))
		{
			continue;
		}
		section_index = (unsigned char)permutation->section_indices[detail_level];
		if (section_index == RENDER_MODEL_HALO2_NO_SECTION ||
			!(section = TAG_BLOCK_HALO2_GET(&model->sections, section_index, struct model_section_record_halo2)) ||
			section->info.vertex_count <= 0 || section->info.triangle_count <= 0 || section->info.part_count <= 0 ||
			!geometry_cache_halo2_block_acquire(&section->block) || !section->geometry)
		{
			continue;
		}
		geometry = xbox_pointer(section->geometry);
		if (!geometry->geometry.parts || !geometry->geometry.indices)
			continue;
		render_model_halo2_section_nodes(model, section, geometry, matrices, node_count);
		parts = xbox_pointer(geometry->geometry.parts);
		indices = xbox_pointer(geometry->geometry.indices);
		for (part_index = 0; part_index < geometry->geometry.part_count; part_index++)
		{
			struct geometry_part_range_halo2 const *part = &parts[part_index];
			struct material_shader_reference_halo2 const *material;
			long pass_count;
			long pass_index;

			if (part->material_index == NONE || part->type == _geometry_part_halo2_not_drawn ||
				part->type == _geometry_part_halo2_not_drawn_without_lightmap || !part->count ||
				(unsigned long)part->first + part->count > (unsigned long)geometry->geometry.index_count ||
				!(material = TAG_BLOCK_HALO2_GET(&model->materials, part->material_index, struct material_shader_reference_halo2)) ||
				material->shader_tag_index == NONE)
			{
				continue;
			}
			pass_count = shaders_halo2_stage_pass_count(material->shader_tag_index, 0, mode);
			if (depth && pass_count > 1)
				pass_count = 1;
			for (pass_index = 0; pass_index < pass_count; pass_index++)
			{
				struct shader_pass_variant_halo2 const *variant = shaders_halo2_pass_variant(material->shader_tag_index, 0,
					mode, pass_index, variant_index, NULL);

				if (!render_model_halo2_vertex_shader(material->shader_tag_index, mode, pass_index, variant_index, variant, section, part,
					geometry))
				{
					if (shaders_halo2_debug() & 4096)
						shaders_halo2_refused("model %08lx mode %ld part %ld type %u shader %08lx: no variant %ld program (%s)",
							(unsigned long)render_model_index, mode, part_index, part->type, (unsigned long)material->shader_tag_index,
							variant_index, variant ? "vertex shader" : "variant");
					continue;
				}
				rasterizer_halo2_compression_set(bounds, bounds ? section->info.compression_flags : 0);
				if (depth)
				{
					D3DPIXELSHADERDEF program;

					shaders_halo2_flat_program(&program, 0);
					D3DDevice_SetPixelShaderProgram(&program);
				}
				else if (!shaders_halo2_pass_apply(material->shader_tag_index, 0, mode, pass_index, variant_index, &variant))
				{
					if (shaders_halo2_debug() & 4096)
						shaders_halo2_refused("model %08lx mode %ld part %ld: pass %ld not applied", (unsigned long)render_model_index,
							mode, part_index, pass_index);
					continue;
				}
				if (shaders_halo2_debug() & 4096)
					shaders_halo2_refused("model %08lx mode %ld level %ld section %ld part %ld type %u: pass %ld of %ld drawn, %u indices",
						(unsigned long)render_model_index, mode, detail_level, section_index, part_index, part->type, pass_index,
						pass_count, part->count);
				/* K render_queue.cpp: a model's visible entries are strips */
				D3DDevice_DrawIndexedVertices(render_model_halo2_primitive(), part->count, indices + part->first);
				parts_drawn++;
			}
		}
	}
	rasterizer_halo2_compression_set(NULL, 0);
	return parts_drawn;
}

/* K cluster_get_sky (structure_cluster_portals.cpp @retail 0x14b360): the
camera's cluster's sky, else the scenario's first with its flag; none
without a cluster */
static struct sky_halo2 const *sky_halo2_current(
	void)
{
	struct scenario_halo2 const *scenario = scenario_halo2_get();
	struct structure_bsp_render_halo2 const *bsp = cache_files_halo2_structure_bsp_data();
	struct level_cluster_halo2 const *cluster;
	struct tag_reference_halo2 const *reference;
	long cluster_index = visibility_halo2_camera_result()->camera_cluster;
	long sky_index;

	if (!scenario || scenario->skies.count <= 0 || !bsp || cluster_index == NONE ||
		!(cluster = TAG_BLOCK_HALO2_GET(&bsp->clusters, cluster_index, struct level_cluster_halo2)))
	{
		return NULL;
	}
	sky_index = cluster->sky_index;
	if (sky_index == NONE && (scenario->flags & SCENARIO_HALO2_FIRST_SKY_IS_DEFAULT_FLAG))
		sky_index = 0;
	if (sky_index < 0 || sky_index >= scenario->skies.count ||
		!(reference = TAG_BLOCK_HALO2_GET(&scenario->skies, sky_index, struct tag_reference_halo2)) || reference->index == NONE)
	{
		return NULL;
	}
	return tag_get(SKY_TAG_HALO2, reference->index);
}

/* K cluster_get_sky (@retail 0x14b360), its answers: whether the camera's
sky has a model, and its clear color with K k_sky_has_clear_color_flag */
boolean sky_halo2_view_sky(
	real *clear_color,
	boolean *has_clear_color)
{
	struct sky_halo2 const *sky = sky_halo2_current();

	*has_clear_color = FALSE;
	if (!sky || sky->render_model_index == NONE)
		return FALSE;
	if (sky->flags & 0x20)
	{
		memcpy(clear_color, sky->clear_color, 3 * sizeof(real));
		*has_clear_color = TRUE;
	}
	return TRUE;
}

/* (ours, for K's depth clip clamp) the sky drawn from the camera at a
smaller size, all of it nearer than the far plane: the same picture, since
a size about the eye doesn't change what the eye sees. K clamps the depths
past the far plane instead; ours are all at the far end of the depth range
(rasterizer_halo2_depth_range_set) */
static void sky_halo2_fit_in_view(
	struct render_model_tag_halo2 const *model,
	real_matrix4x3 *matrices,
	long count,
	real const *camera_position,
	real far_distance)
{
	real const *bounds = model->vertex_bounds.count > 0 ? xbox_pointer(model->vertex_bounds.address) : NULL;
	real farthest = 0.0f;
	real factor;
	long index;

	if (!bounds || count <= 0)
		return;
	/* the farthest corner of the model's bounds, as each node's vertex
	matrix places it */
	for (index = 0; index < count; index++)
	{
		struct render_model_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&model->nodes, index, struct render_model_node_halo2);
		real_matrix4x3 inverse;
		real_matrix4x3 vertex_matrix;
		long corner;

		if (!node)
			break;
		render_model_halo2_matrix_from_kirk(node->inverse, &inverse);
		matrix4x3_multiply(&matrices[index], &inverse, &vertex_matrix);

		for (corner = 0; corner < 8; corner++)
		{
			real_point3d point;
			real_point3d placed;
			real distance;

			point.x = bounds[(corner & 1) ? 1 : 0];
			point.y = bounds[(corner & 2) ? 3 : 2];
			point.z = bounds[(corner & 4) ? 5 : 4];
			matrix4x3_transform_point(&vertex_matrix, &point, &placed);
			distance = (real)sqrt((placed.x - camera_position[0]) * (placed.x - camera_position[0]) +
				(placed.y - camera_position[1]) * (placed.y - camera_position[1]) +
				(placed.z - camera_position[2]) * (placed.z - camera_position[2]));
			if (distance > farthest)
				farthest = distance;
		}
	}
	if (farthest <= far_distance * 0.9f)
		return;
	factor = far_distance * 0.9f / farthest;
	for (index = 0; index < count; index++)
	{
		matrices[index].scale *= factor;
		matrices[index].position.x = camera_position[0] + (matrices[index].position.x - camera_position[0]) * factor;
		matrices[index].position.y = camera_position[1] + (matrices[index].position.y - camera_position[1]) * factor;
		matrices[index].position.z = camera_position[2] + (matrices[index].position.z - camera_position[2]) * factor;
	}
}

/* K sky_model_build_nodes, sky_transform_matrices and sky_model_render: the
sky model's default pose, turned by the sky's yaw, scaled, and moved with
a part of the camera's movement, drawn behind the structure */
long sky_halo2_draw(
	real const *camera_position,
	real far_distance)
{
	static real_matrix4x3 pose[RENDER_MODEL_HALO2_MAXIMUM_NODES];
	static real_matrix4x3 placed[RENDER_MODEL_HALO2_MAXIMUM_NODES];
	static boolean logged = FALSE;
	struct sky_halo2 const *sky = sky_halo2_current();
	struct render_model_tag_halo2 const *model;
	real_matrix4x3 transform;
	long count;
	long index;
	long drawn;

	if (!sky || sky->render_model_index == NONE || !(model = tag_get(RENDER_MODEL_TAG_HALO2, sky->render_model_index)))
		return 0;
	count = render_model_halo2_default_pose(model, pose);
	/* K sky_transform_matrices: forward from the yaw, left from forward and
	up, the sky's scale, the camera's place times its share */
	memset(&transform, 0, sizeof(transform));
	transform.scale = sky->scale;
	transform.forward.i = (real)cos(sky->yaw);
	transform.forward.j = (real)sin(sky->yaw);
	transform.forward.k = 0.0f;
	transform.up.k = 1.0f;
	transform.left.i = transform.forward.k * transform.up.j - transform.forward.j * transform.up.k;
	transform.left.j = transform.forward.i * transform.up.k - transform.forward.k * transform.up.i;
	transform.left.k = transform.forward.j * transform.up.i - transform.forward.i * transform.up.j;
	transform.position.x = sky->camera_position_scale * camera_position[0];
	transform.position.y = sky->camera_position_scale * camera_position[1];
	transform.position.z = sky->camera_position_scale * camera_position[2];
	for (index = 0; index < count; index++)
		matrix4x3_multiply(&transform, &pose[index], &placed[index]);
	sky_halo2_fit_in_view(model, placed, count, camera_position, far_distance);
	if ((shaders_halo2_debug() & 512) && !logged)
	{
		logged = TRUE;
		real const *bounds = model->vertex_bounds.count > 0 ? xbox_pointer(model->vertex_bounds.address) : NULL;

		shaders_halo2_refused("sky: model %08lx, %ld nodes, %ld regions, %ld sections, scale %.3f, camera share %.3f, yaw %.3f, "
			"node 0 at %.2f %.2f %.2f scale %.3f", (unsigned long)sky->render_model_index, model->nodes.count,
			model->regions.count, model->sections.count, sky->scale, sky->camera_position_scale, sky->yaw,
			placed[0].position.x, placed[0].position.y, placed[0].position.z, placed[0].scale);
		if (bounds)
			shaders_halo2_refused("sky: bounds x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f u %.3f..%.3f v %.3f..%.3f", bounds[0], bounds[1], bounds[2], bounds[3],
				bounds[4], bounds[5], bounds[6], bounds[7], bounds[8], bounds[9]);
	}
	rasterizer_halo2_depth_range_set(1.0f, 1.0f);
	drawn = render_model_halo2_draw_with_nodes(sky->render_model_index, placed, count);
	rasterizer_halo2_depth_range_set(0.0f, 1.0f);
	return drawn;
}

#endif
