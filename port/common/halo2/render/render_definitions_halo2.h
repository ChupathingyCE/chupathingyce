/*
RENDER_DEFINITIONS_HALO2.H

The records Halo 2's renderer reads (port/common/halo2/render/README.md), as
the Xbox lays them out: a structure's clusters and materials, the geometry
cache's blocks and the sections they link, shaders, their templates and
passes, and vertex shaders. They are read in place in the window, tag data
through tag_get and geometry through the geometry cache's memory, with
XPTR fields for the Xbox's pointers (cseries/xbox_address.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors), with his comments and
layout checks:
K/include/maps/structure_geometry.h (the summary, sections, clusters),
K/include/main/globals.h (s_structure_bsp_tag),
K/include/rendering/geometry_cache.h (s_geometry_block_info),
K/include/rendering/geometry_fixups.h (the fixups),
K/include/rendering/render_geometry.h (s_draw_geometry, streams, subparts),
K/include/rendering/geometry_materials.h (materials, shaders, templates, parts),
K/include/rendering/shader_pass_records.h (pass tables, passes, variants,
vertex shaders),
K/include/rendering/vertex_inputs.h (layouts, element formats, input types),
K/include/rendering/render_modes.h (the render modes),
K/include/rendering/render_visibility_lists.h (the lightmap kinds).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __RENDER_DEFINITIONS_HALO2_H
#define __RENDER_DEFINITIONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "../definitions/tag_links_halo2.h"

/* ---------- constants */

enum
{
	/* K vertex_inputs.h: layouts and their elements */
	VERTEX_LAYOUT_HALO2_COUNT = 63,
	VERTEX_LAYOUT_HALO2_BYTES = 21,
	VERTEX_LAYOUT_HALO2_ELEMENT_LIMIT = 10,
	VERTEX_LAYOUT_HALO2_SKIPS_BYTES = -2,
	VERTEX_INPUT_TYPE_HALO2_COUNT = 21,

	/* K render_geometry.h */
	VERTEX_BUFFER_HALO2_ONE_REFERENCE = 1,
	VERTEX_BUFFER_HALO2_PHYSICAL_ADDRESS_MASK = 0x0FFFFFFF,

	/* K geometry_fixups.cpp */
	FIXUP_HALO2_BLOCK_HEADER_SIZE = 8,
	FIXUP_HALO2_INLINE_TARGET_INDEX = 0xFFFF,
};

/* K e_vertex_element_format */
enum vertex_element_format_halo2
{
	_vertex_element_halo2_real_1 = 0,
	_vertex_element_halo2_real_2,
	_vertex_element_halo2_real_3,
	_vertex_element_halo2_real_4,
	_vertex_element_halo2_byte_1,
	_vertex_element_halo2_byte_2,
	_vertex_element_halo2_byte_3,
	_vertex_element_halo2_byte_4,
	_vertex_element_halo2_short_1,
	_vertex_element_halo2_short_2,
	_vertex_element_halo2_short_3,
	_vertex_element_halo2_short_4,
	_vertex_element_halo2_fraction_1,
	_vertex_element_halo2_fraction_2,
	_vertex_element_halo2_fraction_3,
	_vertex_element_halo2_fraction_4,
	_vertex_element_halo2_packed_vector,
	_vertex_element_halo2_color,
	NUMBER_OF_VERTEX_ELEMENT_HALO2_FORMATS
};

/* K e_vertex_input_type (the ones the code names) */
enum vertex_input_type_halo2
{
	_vertex_input_type_halo2_position = 0,
	_vertex_input_type_halo2_texture_coordinates = 3,
	_vertex_input_type_halo2_normal = 4,
	_vertex_input_type_halo2_tangent = 5,
	_vertex_input_type_halo2_binormal = 6,
	_vertex_input_type_halo2_lightmap_coordinates = 9,
	_vertex_input_type_halo2_color = 14,
};

/* K e_fixup_entry type */
enum fixup_entry_type_halo2
{
	_fixup_entry_halo2_array = 0,
	_fixup_entry_halo2_data = 1,
	_fixup_entry_halo2_vertex_stream = 2,
};

/* K e_geometry_part_type */
enum geometry_part_type_halo2
{
	_geometry_part_halo2_not_drawn = 0,
	_geometry_part_halo2_lightmapped_first = 1,
	_geometry_part_halo2_lightmapped_second = 2,
	_geometry_part_halo2_lightmapped_third = 3,
	_geometry_part_halo2_without_lightmap = 4,
	_geometry_part_halo2_not_drawn_without_lightmap = 5,
};
/* K s_geometry_part_range::low_flags: the part's indices are a list */
#define GEOMETRY_PART_HALO2_IS_LIST_FLAG 8

/* K vertex_shader_get_variant's modes (s_geometry_part_summary::vertex_kind) */
enum vertex_kind_halo2
{
	_vertex_kind_halo2_rigid = 0,
	_vertex_kind_halo2_follows_one_node = 1,
	_vertex_kind_halo2_skinned = 2,
	_vertex_kind_halo2_skinned_by_section = 3,
};

/* K e_render_mode (the stages of drawing; the numbers name passes, not their order) */
enum render_mode_halo2
{
	_render_mode_halo2_none = 0,
	_render_mode_halo2_offscreen = 1,
	_render_mode_halo2_after_lights = 2,
	_render_mode_halo2_lightmap = 3,
	_render_mode_halo2_light_transfer = 5,
	_render_mode_halo2_water = 6,
	_render_mode_halo2_last_before_lights = 7,
	_render_mode_halo2_transparent = 15,
	_render_mode_halo2_fog = 16,
	NUMBER_OF_RENDER_MODES_HALO2 = 25
};

/* K e_lightmap_kind: the lightmap stage's variant */
enum lightmap_kind_halo2
{
	_lightmap_kind_halo2_bitmap = 0,
	_lightmap_kind_halo2_vertex_colors = 1,
	_lightmap_kind_halo2_object = 2,
	_lightmap_kind_halo2_none = 3,
};

/* K shader_pass_records.h: a packed range, the first in the low nine bits
and the count in the top seven */
#define SHADER_RANGE_HALO2_FIRST(range) ((range) & 0x1FF)
#define SHADER_RANGE_HALO2_COUNT(range) ((range) >> 9)

/* K e_engine_texture (the ones the structure's lightmap pass binds) */
enum engine_texture_halo2
{
	_engine_texture_halo2_none = 0,
	_engine_texture_halo2_globals_0c = 1,
	_engine_texture_halo2_offscreen = 2,
	_engine_texture_halo2_offscreen_with_size = 3,
	_engine_texture_halo2_lightmap = 11,
	/* K: the render globals' depth_lookup_bitmap, its first and second bitmaps */
	_engine_texture_halo2_depth_lookup_first = 14,
	_engine_texture_halo2_depth_lookup_second = 15,
	NUMBER_OF_ENGINE_TEXTURES_HALO2 = 28,
};
#define SHADER_BINDING_HALO2_NO_TEXTURE 0xFF

/* ---------- structures: the geometry cache (K geometry_cache.h, geometry_fixups.h) */

/* K s_geometry_block_info: a block's place in a map file and its cache slot */
struct geometry_block_info_halo2
{
	unsigned long block_offset; /* the map in the top two bits, the byte offset below */
	long block_size;
	long section_data_size;
	long resource_data_size;
	long resource_count;
	XPTR(struct fixup_entry_halo2) resources;
	long owner_tag_index;
	short owner_tag_section_offset; /* from this record to the section's s_fixup_pointer */
	unsigned char runtime_linked;
	unsigned char flags;
	long cache_block_index; /* NONE until pages are reserved */
};
HALO2_CHECK_SIZE(struct geometry_block_info_halo2, 0x24);
HALO2_CHECK_OFFSET(struct geometry_block_info_halo2, resources, 0x14);
HALO2_CHECK_OFFSET(struct geometry_block_info_halo2, owner_tag_section_offset, 0x1C);
HALO2_CHECK_OFFSET(struct geometry_block_info_halo2, runtime_linked, 0x1E);
HALO2_CHECK_OFFSET(struct geometry_block_info_halo2, cache_block_index, 0x20);

/* K s_fixup_entry */
struct fixup_entry_halo2
{
	unsigned char type; /* fixup_entry_type_halo2 */
	unsigned char unknown1;
	unsigned short unknown2;
	unsigned short target_offset; /* bytes from the start of the section */
	unsigned short element_size_or_target_index;
	long resource_size;
	long offset; /* from the resource data, or NONE */
};
HALO2_CHECK_SIZE(struct fixup_entry_halo2, 0x10);

/* K s_fixup_pointer */
struct fixup_pointer_halo2
{
	long count;
	XPTR(void) pointer;
};
HALO2_CHECK_SIZE(struct fixup_pointer_halo2, 0x8);

/* K s_fixup_trailer: a vertex buffer's resource header (D3DResource) */
struct fixup_trailer_halo2
{
	unsigned long common;
	unsigned long physical_address;
	unsigned long resource_lock;
};
HALO2_CHECK_SIZE(struct fixup_trailer_halo2, 0xC);

/* K s_stream_description / s_fixup_stream / s_geometry_stream: a vertex stream
with its resource header after it */
struct geometry_stream_halo2
{
	unsigned char format; /* K e_vertex_layout */
	unsigned char stride;
	unsigned short vertex_count;
	long data_offset;
	long offset;
	XPTR(unsigned char) data;
	XPTR(struct fixup_trailer_halo2) buffer;
	struct fixup_trailer_halo2 inline_trailer;
};
HALO2_CHECK_SIZE(struct geometry_stream_halo2, 0x20);
HALO2_CHECK_OFFSET(struct geometry_stream_halo2, data, 0xC);
HALO2_CHECK_OFFSET(struct geometry_stream_halo2, buffer, 0x10);
HALO2_CHECK_OFFSET(struct geometry_stream_halo2, inline_trailer, 0x14);

/* K s_draw_subpart */
struct draw_subpart_halo2
{
	unsigned short first;
	unsigned short count;
	unsigned short bound_index;
	unsigned short unknown06;
};
HALO2_CHECK_SIZE(struct draw_subpart_halo2, 0x8);

/* K s_geometry_part_range */
struct geometry_part_range_halo2
{
	unsigned short type; /* geometry_part_type_halo2 */
	unsigned char low_flags;
	unsigned char unknown03;
	short material_index;
	unsigned short first;
	unsigned short count;
	short first_subpart;
	short subpart_count;
	unsigned char unknown0e[2];
	real point3d_position[3];
	unsigned char unknown1c[0x2C - 0x1C];
	real detail_size_scale;
	unsigned char unknown30[0x48 - 0x30];
};
HALO2_CHECK_SIZE(struct geometry_part_range_halo2, 0x48);
HALO2_CHECK_OFFSET(struct geometry_part_range_halo2, material_index, 0x4);
HALO2_CHECK_OFFSET(struct geometry_part_range_halo2, first, 0x6);
HALO2_CHECK_OFFSET(struct geometry_part_range_halo2, count, 0x8);
HALO2_CHECK_OFFSET(struct geometry_part_range_halo2, detail_size_scale, 0x2C);

/* K s_draw_geometry: a section's mesh as the geometry cache links it */
struct draw_geometry_halo2
{
	long part_count;
	XPTR(struct geometry_part_range_halo2) parts;
	long subpart_count;
	XPTR(struct draw_subpart_halo2) subparts;
	long bound_count;
	XPTR(void) bounds;
	unsigned char unknown18[8];
	long index_count;
	XPTR(unsigned short) indices;
	unsigned char unknown28[4];
	XPTR(unsigned char) visibility_tree;
	long tree_index_count;
	XPTR(unsigned short) tree_indices;
	long stream_count;
	XPTR(struct geometry_stream_halo2) streams;
};
HALO2_CHECK_SIZE(struct draw_geometry_halo2, 0x40);
HALO2_CHECK_OFFSET(struct draw_geometry_halo2, index_count, 0x20);
HALO2_CHECK_OFFSET(struct draw_geometry_halo2, indices, 0x24);
HALO2_CHECK_OFFSET(struct draw_geometry_halo2, stream_count, 0x38);
HALO2_CHECK_OFFSET(struct draw_geometry_halo2, streams, 0x3C);

/* K s_render_model_section_geometry */
struct render_model_section_geometry_halo2
{
	struct draw_geometry_halo2 geometry;
	unsigned char unknown40[0x64 - 0x40];
	long node_count;
	XPTR(unsigned char) nodes;
};
HALO2_CHECK_OFFSET(struct render_model_section_geometry_halo2, node_count, 0x64);

/* ---------- structures: level and model sections (K structure_geometry.h) */

/* K s_geometry_part_summary */
struct geometry_part_summary_halo2
{
	unsigned short vertex_count;
	unsigned short triangle_count;
	unsigned short part_count;
	unsigned char unknown06[0xA];
	signed char lightmapped_program;
	signed char no_lightmap_program;
	unsigned char unknown12[2];
	unsigned short vertex_kind; /* vertex_kind_halo2 */
	unsigned short compression_flags;
	unsigned char unknown18[8];
	unsigned char node_count;
	unsigned char own_node_count;
	unsigned char unknown22[2];
	unsigned short subpart_count;
	unsigned char unknown26[2];
};
HALO2_CHECK_SIZE(struct geometry_part_summary_halo2, 0x28);
HALO2_CHECK_OFFSET(struct geometry_part_summary_halo2, lightmapped_program, 0x10);
HALO2_CHECK_OFFSET(struct geometry_part_summary_halo2, vertex_kind, 0x14);
HALO2_CHECK_OFFSET(struct geometry_part_summary_halo2, compression_flags, 0x16);
HALO2_CHECK_OFFSET(struct geometry_part_summary_halo2, node_count, 0x20);
HALO2_CHECK_OFFSET(struct geometry_part_summary_halo2, subpart_count, 0x24);

/* K s_structure_section: clusters and instance definitions begin with it */
struct structure_section_halo2
{
	struct geometry_part_summary_halo2 info;
	struct geometry_block_info_halo2 block;
	long geometry_count; /* (the s_fixup_pointer the block's root fills: 1 once linked) */
	XPTR(struct draw_geometry_halo2) geometry;
};
HALO2_CHECK_SIZE(struct structure_section_halo2, 0x54);
HALO2_CHECK_OFFSET(struct structure_section_halo2, block, 0x28);
HALO2_CHECK_OFFSET(struct structure_section_halo2, geometry, 0x50);

/* K s_structure_instance_definition (structure_geometry.h: its section
first; the collision bsp at 0x70, the leaves at 0xB8) */
struct structure_instance_definition_halo2
{
	struct structure_section_halo2 section;
	unsigned char unknown54[0xC8 - 0x54];
};
HALO2_CHECK_SIZE(struct structure_instance_definition_halo2, 0xC8);

/* K s_structure_geometry_instance */
struct structure_instance_halo2
{
	real_matrix4x3 transform;
	short definition_index;
	unsigned char unknown36[6];
	real_point3d center;
	real radius;
	unsigned char unknown4c[0x56 - 0x4C];
	short uses_vertex_lightmap; /* nonzero: baked vertex colors */
};
HALO2_CHECK_SIZE(struct structure_instance_halo2, 0x58);
HALO2_CHECK_OFFSET(struct structure_instance_halo2, definition_index, 0x34);
HALO2_CHECK_OFFSET(struct structure_instance_halo2, center, 0x3C);
HALO2_CHECK_OFFSET(struct structure_instance_halo2, uses_vertex_lightmap, 0x56);

/* K s_lightmap_vertex_run, s_lightmap_vertex_resource,
s_lightmap_vertex_streams (lightmap_object_lookup.h) */
enum
{
	LIGHTMAP_HALO2_HAS_VERTEX_DIRECTIONS_FLAG = 1,
	LIGHTMAP_HALO2_HAS_VERTEX_COLORS_FLAG = 2,
	VERTEX_LAYOUT_HALO2_COLOR = 46, /* K _vertex_layout_color */
};

struct lightmap_vertex_run_halo2
{
	unsigned short unknown00;
	unsigned short resource_index;
	unsigned char unknown04[4];
	XPTR(unsigned short) first_vertices;
};
HALO2_CHECK_SIZE(struct lightmap_vertex_run_halo2, 0xC);

struct lightmap_vertex_streams_halo2
{
	long count;
	XPTR(struct geometry_stream_halo2) streams; /* 0 the directions, 1 the colors */
};

struct lightmap_vertex_resource_halo2
{
	unsigned char flags;
	unsigned char unknown01[0xC - 1];
	struct geometry_block_info_halo2 block;
	unsigned char unknown30[4];
	XPTR(struct lightmap_vertex_streams_halo2) runtime;
};
HALO2_CHECK_SIZE(struct lightmap_vertex_resource_halo2, 0x38);

/* K s_level_cluster (the fields the renderer reads so far) */
struct level_cluster_halo2
{
	struct structure_section_halo2 section;
	real bounds[3][2];
	signed char fog_sky_index;
	unsigned char unknown6d;
	signed char sky_index;
	signed char fog_entry_index;
	signed char fog_reference;
	signed char fog_plane_index;
	short sound_index;
	short environment_index;
	short weather_index;
	short sound_path_index;
	short environment_path_index;
	short first_decal;
	unsigned short decal_count;
	unsigned long flags;
	struct tag_block_halo2 expected_resources;
	struct tag_block_halo2 portal_indices;
	unsigned char unknown94[0x98 - 0x94];
	struct tag_block_halo2 instance_indices;
	unsigned char unknowna0[0xA8 - 0xA0];
	long instance_tree_code_size;
	long instance_tree_code;
};
HALO2_CHECK_SIZE(struct level_cluster_halo2, 0xB0);
HALO2_CHECK_OFFSET(struct level_cluster_halo2, fog_sky_index, 0x6C);
HALO2_CHECK_OFFSET(struct level_cluster_halo2, flags, 0x80);
HALO2_CHECK_OFFSET(struct level_cluster_halo2, instance_indices, 0x98);

/* K s_model_section_record */
struct model_section_record_halo2
{
	unsigned char unknown00[4];
	struct geometry_part_summary_halo2 info;
	short node_index;
	unsigned char unknown2e[2];
	long geometry_count;
	XPTR(struct draw_geometry_halo2) geometry;
	struct geometry_block_info_halo2 block;
};
HALO2_CHECK_SIZE(struct model_section_record_halo2, 0x5C);
HALO2_CHECK_OFFSET(struct model_section_record_halo2, node_index, 0x2C);
HALO2_CHECK_OFFSET(struct model_section_record_halo2, geometry, 0x34);
HALO2_CHECK_OFFSET(struct model_section_record_halo2, block, 0x38);

/* K s_material_shader_reference: a level's or a model's material */
struct material_shader_reference_halo2
{
	unsigned char unknown00[0xC];
	long shader_tag_index;
	unsigned char unknown10[0x1C - 0x10];
	unsigned char breakable_surface_bit;
	unsigned char unknown1d[3];
};
HALO2_CHECK_SIZE(struct material_shader_reference_halo2, 0x20);
HALO2_CHECK_OFFSET(struct material_shader_reference_halo2, shader_tag_index, 0xC);

/* K s_structure_portal (structure_geometry.h): an opening between two
clusters, its vertices around it */
struct structure_portal_halo2
{
	short back_cluster_index;
	short front_cluster_index;
	long plane_index; /* in the collision BSP's planes */
	real center[3];
	real radius;
	long flags;
	struct tag_block_halo2 vertices; /* 3 reals each */
};
HALO2_CHECK_SIZE(struct structure_portal_halo2, 0x24);
HALO2_CHECK_OFFSET(struct structure_portal_halo2, flags, 0x18);

/* K s_structure_bsp_tag (the renderer's fields so far) */
struct structure_bsp_render_halo2
{
	unsigned char unknown00[0x14];
	struct tag_block_halo2 collision_bsp; /* one collision_bsp_halo2 (K bsp) */
	unsigned char unknown1c[0x5C - 0x1C];
	struct tag_block_halo2 portals; /* structure_portal_halo2 */
	struct tag_block_halo2 fog_planes; /* bsp_fog_plane_halo2 */
	unsigned char unknown6c[0x9C - 0x6C];
	struct tag_block_halo2 clusters; /* level_cluster_halo2 */
	struct tag_block_halo2 materials; /* material_shader_reference_halo2 */
	struct tag_block_halo2 sky_clusters;
	struct tag_block_halo2 scroll_axes;
	unsigned char unknownbc[0x138 - 0xBC];
	struct tag_block_halo2 instance_definitions;
	struct tag_block_halo2 instances;
	unsigned char unknown148[0x158 - 0x148];
	struct tag_block_halo2 transparent_planes; /* transparent_plane_halo2 */
};
HALO2_CHECK_OFFSET(struct structure_bsp_render_halo2, collision_bsp, 0x14);
HALO2_CHECK_OFFSET(struct structure_bsp_render_halo2, transparent_planes, 0x158);
HALO2_CHECK_OFFSET(struct structure_bsp_render_halo2, portals, 0x5C);
HALO2_CHECK_OFFSET(struct structure_bsp_render_halo2, fog_planes, 0x64);
HALO2_CHECK_OFFSET(struct structure_bsp_render_halo2, clusters, 0x9C);
HALO2_CHECK_OFFSET(struct structure_bsp_render_halo2, materials, 0xA4);
HALO2_CHECK_OFFSET(struct structure_bsp_render_halo2, instance_definitions, 0x138);

/* K s_transparent_plane (render_device.cpp): a part's sort plane, of a
cluster's section or an instance's definition (in its own space) */
enum
{
	TRANSPARENT_PLANE_HALO2_IS_INSTANCE_FLAG = 1,
	TRANSPARENT_PLANE_HALO2_PART_SHIFT = 1,
};
struct transparent_plane_halo2
{
	short index;
	unsigned short instance_and_part; /* bit 0: is_instance; bits 1 to 15: the part */
	real_plane3d sort_plane;
};
HALO2_CHECK_SIZE(struct transparent_plane_halo2, 0x14);

/* ---------- structures: shaders (K geometry_materials.h, shader_pass_records.h) */

/* K s_material_bitmap */
struct material_bitmap_halo2
{
	long bitmap_tag_index;
	long bitmap_index; /* (its low short) */
	unsigned long detail_bias_bits;
};
HALO2_CHECK_SIZE(struct material_bitmap_halo2, 0xC);

/* K s_material_shader_data */
struct material_shader_data_halo2
{
	long template_index;
	struct tag_block_halo2 bitmaps; /* material_bitmap_halo2 */
	struct tag_block_halo2 colors;
	struct tag_block_halo2 vertex_values;
	struct tag_block_halo2 animation_groups;
	struct tag_block_halo2 animation_stages;
	struct tag_block_halo2 animation_passes;
	struct tag_block_halo2 animation_variants;
	struct tag_block_halo2 animated_parameters;
	struct tag_block_halo2 curves;
	struct tag_block_halo2 curve_ranges;
	struct tag_block_halo2 animated_targets;
	struct tag_block_halo2 bitmap_index_table; /* shorts */
};
HALO2_CHECK_SIZE(struct material_shader_data_halo2, 0x64);
HALO2_CHECK_OFFSET(struct material_shader_data_halo2, bitmap_index_table, 0x5C);

/* K geometry_materials.h: a material's two lowest flags, its place in the
transparent queue (K render_sort_type_from_flags) */
enum
{
	MATERIAL_SHADER_HALO2_IS_COMPOUND_FLAG = 1,
	MATERIAL_SHADER_HALO2_SECOND_SORT_FLAG = 2,
};

/* K s_material_shader: a shader tag (shad) */
struct material_shader_halo2
{
	unsigned char unknown00[4];
	long template_index;
	unsigned char unknown08[0x16 - 8];
	unsigned short flags; /* MATERIAL_SHADER_HALO2_*_FLAG */
	unsigned char unknown18[0x20 - 0x18];
	long data_count; /* (the block of its one s_material_shader_data) */
	XPTR(struct material_shader_data_halo2) data;
	unsigned char unknown28[0x3C - 0x28];
	unsigned short detail_level;
	unsigned short secondary_color_mode;
	unsigned short shader_switch_5;
	unsigned char unknown42[2];
	real primary_light_scale;
	real ambient_light_boost;
};
HALO2_CHECK_SIZE(struct material_shader_halo2, 0x4C);
HALO2_CHECK_OFFSET(struct material_shader_halo2, data, 0x24);

/* K s_material_shader_template: a template tag (stem) */
struct material_shader_template_halo2
{
	unsigned char unknown00[0xE];
	unsigned char flags;
	unsigned char unknown0f[0x44 - 0xF];
	long first_shader;
	short first_mode;
	unsigned char unknown4a[6];
	long second_shader;
	short second_mode;
	unsigned char unknown56[2];
	long tables_count;
	XPTR(struct shader_pass_tables_halo2) tables;
};
HALO2_CHECK_SIZE(struct material_shader_template_halo2, 0x60);
HALO2_CHECK_OFFSET(struct material_shader_template_halo2, tables, 0x5C);

#pragma pack(push, 2)
/* K s_shader_stage_group: one level of detail */
struct shader_stage_group_halo2
{
	unsigned short stage_range;
	unsigned long stage_mask;
	real detail_threshold;
};
/* K s_shader_pass_entry */
struct shader_pass_entry_halo2
{
	unsigned char unknown00[4];
	long pass_tag;
	unsigned short variant_range;
};
/* K s_shader_pass_variant: a pass's program (its pixel program is a
D3DPIXELSHADERDEF from byte 6) */
struct shader_pass_variant_halo2
{
	unsigned short texture_range;
	unsigned short render_state_range;
	unsigned short sampler_state_range;
	unsigned char pixel_program[0xDE - 6];
	unsigned long texture_modes;
	unsigned long dot_mapping;
	unsigned long input_texture;
	unsigned char pixel_constant_mappings[12];
	unsigned short combiner_part_range;
	unsigned char unknownf8[8];
	long vertex_shader_tag;
	unsigned long vector_mask[2];
	unsigned long scalar_mask[2];
	unsigned long switch_mask;
	unsigned long flags;
	unsigned short closing_render_state_range;
	unsigned short input_render_state_range;
	unsigned short input_sampler_state_range;
	unsigned short input_pixel_color_range;
	unsigned short input_vertex_value_range;
	unsigned char unknown126[0x132 - 0x126];
};
#pragma pack(pop)
HALO2_CHECK_SIZE(struct shader_stage_group_halo2, 0xA);
HALO2_CHECK_SIZE(struct shader_pass_entry_halo2, 0xA);
HALO2_CHECK_SIZE(struct shader_pass_variant_halo2, 0x132);
HALO2_CHECK_OFFSET(struct shader_pass_variant_halo2, texture_modes, 0xDE);
HALO2_CHECK_OFFSET(struct shader_pass_variant_halo2, combiner_part_range, 0xF6);
HALO2_CHECK_OFFSET(struct shader_pass_variant_halo2, vertex_shader_tag, 0x100);
HALO2_CHECK_OFFSET(struct shader_pass_variant_halo2, flags, 0x118);

/* K s_shader_pass_tables: the template's detail groups, stages, passes */
struct shader_pass_tables_halo2
{
	struct tag_block_halo2 groups; /* shader_stage_group_halo2 */
	struct tag_block_halo2 stage_ranges; /* words */
	struct tag_block_halo2 passes; /* shader_pass_entry_halo2 */
	struct tag_block_halo2 variants; /* K s_shader_fixed_value_ranges, 6 bytes */
	struct tag_block_halo2 fixed_value_targets; /* 4 bytes */
};
HALO2_CHECK_SIZE(struct shader_pass_tables_halo2, 0x28);

/* K s_shader_texture_binding */
struct shader_texture_binding_halo2
{
	unsigned char texture; /* a material slot, or SHADER_BINDING_HALO2_NO_TEXTURE */
	unsigned char engine_texture; /* engine_texture_halo2 */
	unsigned char stage;
	unsigned char flags;
};
HALO2_CHECK_SIZE(struct shader_texture_binding_halo2, 0x4);

#pragma pack(push, 1)
/* K s_shader_render_state */
struct shader_render_state_halo2
{
	unsigned char state;
	unsigned long value;
};
#pragma pack(pop)
HALO2_CHECK_SIZE(struct shader_render_state_halo2, 0x5);

/* K s_shader_sampler_states */
struct shader_sampler_states_halo2
{
	unsigned char filters;
	unsigned char mip_filters;
	unsigned char color_flags;
	unsigned char mip_limits;
	unsigned char address_u;
	unsigned char address_v;
	unsigned char address_w;
	unsigned char unknown07;
	unsigned long border_color;
	unsigned long key_color;
	unsigned long color_sign;
	unsigned long lod_bias;
};
HALO2_CHECK_SIZE(struct shader_sampler_states_halo2, 0x18);

/* K s_shader_combiner_stage */
struct shader_combiner_stage_halo2
{
	unsigned long color_inputs;
	unsigned long color_outputs;
	unsigned long alpha_inputs;
	unsigned long alpha_outputs;
	unsigned long constant0;
	unsigned long constant1;
	unsigned char unknown18[8];
};
HALO2_CHECK_SIZE(struct shader_combiner_stage_halo2, 0x20);

/* K s_shader_pass_contents: a pass tag's definition */
struct shader_pass_contents_halo2
{
	struct tag_block_halo2 variants; /* shader_pass_variant_halo2 */
	struct tag_block_halo2 texture_bindings;
	struct tag_block_halo2 render_states;
	struct tag_block_halo2 sampler_states;
	struct tag_block_halo2 combiner_parts;
	struct tag_block_halo2 combiner_blocks;
	struct tag_block_halo2 combiner_stages;
	struct tag_block_halo2 input_targets;
};
HALO2_CHECK_SIZE(struct shader_pass_contents_halo2, 0x40);

/* K s_shader_pass_tag: a pass tag (spas) */
struct shader_pass_tag_halo2
{
	unsigned char unknown00[0x1C];
	long definition_count;
	XPTR(struct shader_pass_contents_halo2) definition;
};
HALO2_CHECK_OFFSET(struct shader_pass_tag_halo2, definition, 0x20);

/* K s_vertex_shader_entry: one program of a vertex shader tag */
struct vertex_shader_entry_halo2
{
	long unknown00;
	long input_count;
	XPTR(unsigned short) inputs; /* vertex_input_type_halo2, in register order */
	long byte_count; /* 16 per instruction */
	XPTR(unsigned long) program;
	unsigned char unknown14[8];
};
HALO2_CHECK_SIZE(struct vertex_shader_entry_halo2, 0x1C);

/* K s_vertex_shader_tag: a vertex shader tag (vrtx) */
struct vertex_shader_tag_halo2
{
	long unknown00;
	long entry_count;
	XPTR(struct vertex_shader_entry_halo2) entries;
};
HALO2_CHECK_SIZE(struct vertex_shader_tag_halo2, 0xC);


/* K s_shader_fixed_value_ranges (shader_pass_records.h): a pass variant's
fixed bitmaps, colors and vertex values, as ranges of the template's
fixed_value_targets */
struct shader_fixed_value_ranges_halo2
{
	unsigned short texture_range;
	unsigned short pixel_color_range;
	unsigned short vertex_value_range;
};
HALO2_CHECK_SIZE(struct shader_fixed_value_ranges_halo2, 6);

/* K s_shader_value_target: where a fixed value goes (destination: a
material texture slot in its low byte, a vertex value's place, or a pixel
constant's stage), the channels it fills and its source */
struct shader_value_target_halo2
{
	unsigned short destination;
	unsigned char channels;
	unsigned char source;
};
HALO2_CHECK_SIZE(struct shader_value_target_halo2, 4);

enum
{
	/* K shader_pass_records.h: a vertex value's destination */
	SHADER_VERTEX_VALUE_HALO2_INDEX_MASK = 15,
	SHADER_VERTEX_VALUE_HALO2_CONSTANT_BIT = 4,
	SHADER_VERTEX_VALUE_HALO2_COMPONENT_SHIFT = 5,
	SHADER_VERTEX_VALUE_HALO2_COMPONENT_MASK = 31,
	/* a pixel constant's */
	SHADER_PIXEL_CONSTANT_HALO2_STAGE_SHIFT = 6,
	SHADER_PIXEL_CONSTANT_HALO2_STAGE_INDEX_MASK = 15,
	SHADER_PIXEL_CONSTANT_HALO2_STAGE_MASK = 0x3C0,
	SHADER_PIXEL_CONSTANT_HALO2_FINAL_STAGE = 0x200,
	SHADER_PIXEL_CONSTANT_HALO2_SECOND_FLAG = 0x400,
	/* K vertex_inputs.h: the pass's vertex constants, the four stages'
	texture transforms first */
	VERTEX_CONSTANT_HALO2_SHADER_PASS = -78,
};

/* K e_shader_value_component (shader_pass_records.h) */
enum
{
	_shader_value_halo2_x,
	_shader_value_halo2_y,
	_shader_value_halo2_z,
	_shader_value_halo2_w,
	_shader_value_halo2_color,
	_shader_value_halo2_scale_uv_in_xy,
	_shader_value_halo2_scale_uv_in_zw,
	_shader_value_halo2_offset_uv_in_xy,
	_shader_value_halo2_offset_uv_in_zw,
	_shader_value_halo2_scale_uvw,
	_shader_value_halo2_offset_uvw,
	_shader_value_halo2_scale_and_offset_uv,
	_shader_value_halo2_row_u,
	_shader_value_halo2_row_v,
	_shader_value_halo2_volume_row_u,
	_shader_value_halo2_volume_row_v,
	_shader_value_halo2_volume_row_w,
	_shader_value_halo2_scale_u_in_x,
	_shader_value_halo2_scale_u_in_y,
	_shader_value_halo2_scale_u_in_z,
	_shader_value_halo2_scale_u_in_w,
};

/* K s_bitmap_element (bitmap_sequences.h): one bitmap of a bitmap tag, its
pixels in the map at up to three sizes, and the header the cache builds */
struct bitmap_element_halo2
{
	tag signature;
	short width;
	short height;
	char depth;
	unsigned char more_flags;
	short type;
	short format;
	unsigned short flags;
	short registration_point[2];
	short mipmap_count;
	unsigned char level_bias;
	unsigned char cache_format;
	unsigned char unknown18[4];
	long data_locations[3];
	long block_indices[3];
	long level_sizes[3];
	unsigned long level_addresses[4];
	XPTR(void) texture;
	XPTR(void) base_address;
	real minimum_scale;
	long hardware_common;
	unsigned long hardware_data;
	long hardware_lock;
	unsigned long hardware_format;
	unsigned long hardware_size;
	long last_valid_frame;
};
HALO2_CHECK_SIZE(struct bitmap_element_halo2, 0x74);
HALO2_CHECK_OFFSET(struct bitmap_element_halo2, data_locations, 0x1C);
HALO2_CHECK_OFFSET(struct bitmap_element_halo2, level_sizes, 0x34);
HALO2_CHECK_OFFSET(struct bitmap_element_halo2, texture, 0x50);
HALO2_CHECK_OFFSET(struct bitmap_element_halo2, last_valid_frame, 0x70);

/* (ours, from MCC's map files) an MCC map's bitmap element: the Xbox's
fields to 0x1C, then 0x1C bytes more (0x1C the owner tag's datum), then the
Xbox's data locations, block indices and level sizes; data_locations[0] is
the pixels' entry in textures.dat and level_sizes[0] its stored bytes. The
entry inflates to every level the tag names (render/README.md) */
struct bitmap_element_mcc_halo2
{
	tag signature;
	short width;
	short height;
	char depth;
	unsigned char more_flags;
	short type;
	short format;
	unsigned short flags;
	short registration_point[2];
	short mipmap_count;
	unsigned char level_bias;
	unsigned char cache_format;
	unsigned char unknown18[4];
	long owner_tag;
	unsigned char unknown20[0x38 - 0x20];
	long data_locations[3];
	long block_indices[3];
	long level_sizes[3];
	unsigned char unknown5c[0xA8 - 0x5C];
};
HALO2_CHECK_SIZE(struct bitmap_element_mcc_halo2, 0xA8);
HALO2_CHECK_OFFSET(struct bitmap_element_mcc_halo2, data_locations, 0x38);
HALO2_CHECK_OFFSET(struct bitmap_element_mcc_halo2, block_indices, 0x44);
HALO2_CHECK_OFFSET(struct bitmap_element_mcc_halo2, level_sizes, 0x50);

/* K s_bitmap_tag: a bitmap tag (bitm) */
struct bitmap_tag_halo2
{
	short kind;
	unsigned char unknown02[0x38 - 2];
	short sprite_border;
	unsigned char unknown3a[2];
	struct tag_block_halo2 sequences;
	struct tag_block_halo2 bitmaps; /* bitmap_element_halo2 */
};
HALO2_CHECK_SIZE(struct bitmap_tag_halo2, 0x4C);
HALO2_CHECK_OFFSET(struct bitmap_tag_halo2, bitmaps, 0x44);

enum
{
	/* K bitmap_sequences.h: a bitmap's flags */
	BITMAP_HALO2_LINEAR_FLAG = 0x10,
	BITMAP_HALO2_HAS_OWN_COLOR_FORMAT_FLAG = 0x20,
	BITMAP_HALO2_IS_CACHED_FLAG = 0x200,
	/* K e_bitmap_type */
	_bitmap_type_halo2_2d = 0,
	_bitmap_type_halo2_volume = 1,
	_bitmap_type_halo2_cube_map = 2,
	/* K e_bitmap_format, those with names here */
	_bitmap_format_halo2_color_8 = 10,
	_bitmap_format_halo2_alpha_8_color_8 = 11,
	_bitmap_format_halo2_dxt1 = 14,
	_bitmap_format_halo2_dxt5 = 16,
	NUMBER_OF_BITMAP_FORMATS_HALO2 = 24,
};


/* K s_lightmap_bitmap_entry (lightmap_object_lookup.h): a cluster's or
instance's lightmap page and palette */
struct lightmap_bitmap_entry_halo2
{
	short bitmap_index;
	short palette_index;
};
HALO2_CHECK_SIZE(struct lightmap_bitmap_entry_halo2, 4);

/* K s_level_lightmap, the parts read so far */
struct level_lightmap_halo2
{
	unsigned char unknown00[4];
	long checksum;
	long palette_count;
	unsigned long palettes; /* the address of palettes of 256 colors each */
	unsigned char unknown10[0xC];
	long bitmap_tag_index;
	unsigned char unknown20[0xC];
	XPTR(struct lightmap_bitmap_entry_halo2) cluster_bitmaps;
	unsigned char unknown30[0x40 - 0x30];
	long resource_count;
	XPTR(void) resources; /* K s_lightmap_vertex_resource, 0x38 bytes each */
	unsigned char unknown48[4];
	XPTR(struct lightmap_bitmap_entry_halo2) instance_bitmaps;
	unsigned char unknown50[4];
	XPTR(void) instance_runs; /* K s_lightmap_vertex_run, 0xC bytes each */
	long object_count;
	XPTR(void) objects;
	unsigned char unknown60[4];
	XPTR(void) object_runs;
};
HALO2_CHECK_OFFSET(struct level_lightmap_halo2, bitmap_tag_index, 0x1C);
HALO2_CHECK_OFFSET(struct level_lightmap_halo2, cluster_bitmaps, 0x2C);
HALO2_CHECK_OFFSET(struct level_lightmap_halo2, resources, 0x44);
HALO2_CHECK_OFFSET(struct level_lightmap_halo2, instance_bitmaps, 0x4C);
HALO2_CHECK_OFFSET(struct level_lightmap_halo2, instance_runs, 0x54);
HALO2_CHECK_SIZE(struct level_lightmap_halo2, 0x68);

/* K s_lightmap_tag_view (globals.h): a structure's lightmap tag (ltmp) */
struct lightmap_tag_halo2
{
	unsigned char unknown00[0x80];
	long count;
	XPTR(struct level_lightmap_halo2) lighting;
};
HALO2_CHECK_OFFSET(struct lightmap_tag_halo2, lighting, 0x84);

enum
{
	/* K lightmap_object_lookup.h k_lightmap_palette_entries, texture_creation.cpp */
	LIGHTMAP_HALO2_PALETTE_SIZE = 256 * 4,
	LIGHTMAP_HALO2_PALETTE_LIMIT = 32,
	LIGHTMAP_HALO2_PALETTE_STAGE = 3,
};


/* K s_shader_combiner_part: a part of a pixel program built from parts,
its blocks picked by a switch (NONE: the first) */
struct shader_combiner_part_halo2
{
	short switch_index;
	unsigned short block_range;
};
HALO2_CHECK_SIZE(struct shader_combiner_part_halo2, 4);

/* K s_shader_combiner_block */
struct shader_combiner_block_halo2
{
	unsigned char unknown00[2];
	unsigned char flags; /* 1: its last stage is the final combiner */
	unsigned char unknown03;
	unsigned short stage_range;
};
HALO2_CHECK_SIZE(struct shader_combiner_block_halo2, 6);


/* K e_shader_external_scalar (render_lights_shadows_sky.cpp), the ones
read so far */
enum
{
	_shader_scalar_halo2_plane_amount = 3,
	_shader_scalar_halo2_layers_fraction = 4,
	_shader_scalar_halo2_first_layer_amount = 10,
	_shader_scalar_halo2_one = 12,
	_shader_scalar_halo2_first_layer_share = 18,
	_shader_scalar_halo2_plane_amount_at_viewer = 19,
	_shader_scalar_halo2_plane_amount_left = 20,
	_shader_scalar_halo2_primary_light_scale = 21,
	_shader_scalar_halo2_second_one = 22,
	_shader_scalar_halo2_object_brightness = 23,
	_shader_scalar_halo2_first_layer_amount_again = 24,
	_shader_scalar_halo2_layers_fraction_again = 25,
	_shader_scalar_halo2_plane_share_of_layers = 26,
	_shader_scalar_halo2_first_layer_share_again = 27,
	_shader_scalar_halo2_second_layer_amount = 28,
	_shader_scalar_halo2_first_layer_priority = 29,
	_shader_scalar_halo2_second_layer_uncovered = 30,
	_shader_scalar_halo2_first_layer_covering = 31,
	_shader_scalar_halo2_third_layer_amount = 32,
	_shader_scalar_halo2_plane_amount_again = 33,
	_shader_scalar_halo2_plane_viewer_depth = 34,
	_shader_scalar_halo2_plane_amount_left_again = 35,
	_shader_scalar_halo2_plane_amount_at_viewer_again = 36,
	_shader_scalar_halo2_fog_sheet_offset = 39,
	_shader_scalar_halo2_hud_opacity = 40,
};

/* K e_shader_external_vector (shader_external_vector.cpp), the ones read
so far */
enum
{
	_shader_vector_halo2_camera_forward = 0,
	_shader_vector_halo2_tint_0 = 3,
	_shader_vector_halo2_tint_1 = 4,
	_shader_vector_halo2_primary_direction = 14,
	_shader_vector_halo2_primary_color = 15,
	_shader_vector_halo2_secondary_direction = 16,
	_shader_vector_halo2_secondary_color = 17,
	_shader_vector_halo2_first_layer_color = 18,
	_shader_vector_halo2_plane_color = 19,
	_shader_vector_halo2_tint_2 = 21,
	_shader_vector_halo2_tint_3 = 22,
	_shader_vector_halo2_scaled_primary_color = 23,
	_shader_vector_halo2_boosted_ambient_color = 24,
	_shader_vector_halo2_fog_first_layer = 25,
	_shader_vector_halo2_fog_first_layer_scaled = 26,
	_shader_vector_halo2_fog_second_layer = 27,
	_shader_vector_halo2_fog_second_layer_scaled = 28,
	_shader_vector_halo2_fog_third_layer = 29,
	_shader_vector_halo2_fog_third_layer_scaled = 30,
	_shader_vector_halo2_fog_plane = 31,
	_shader_vector_halo2_fog_plane_scaled = 32,
	_shader_vector_halo2_half_scaled_primary_color = 35,
	_shader_vector_halo2_fog_sheet_direction = 41,
};

/* K s_lighting_record (object_drawing_state.h): an object's light */
struct shader_lighting_halo2
{
	real ambient_color[3];
	real shadow_direction[3];
	real direction_length;
	real shadow_intensity;
	real primary_color[3];
	real primary_direction[3];
	real secondary_color[3];
	real secondary_direction[3];
};

/* K e_shader_value_wave */
enum
{
	_shader_wave_halo2_none = 0,
	_shader_wave_halo2_inverted,
	_shader_wave_halo2_cosine,
	_shader_wave_halo2_inverted_cosine,
	_shader_wave_halo2_sine,
	_shader_wave_halo2_inverted_sine,
};

#define SHADER_PIXEL_CONSTANT_HALO2_SIGNED_FLAG 0x800


/* ---------- structures: render models and skies (K render_model_tag.h,
render_lights_shadows_sky.h) */

enum
{
	RENDER_MODEL_HALO2_LEVEL_COUNT = 6,
	/* K k_model_without_object_detail_level: the second finest */
	RENDER_MODEL_HALO2_WITHOUT_OBJECT_DETAIL_LEVEL = 4,
	RENDER_MODEL_HALO2_NO_SECTION = 0xFF,
	/* K k_maximum_model_nodes, k_model_region_limit */
	RENDER_MODEL_HALO2_MAXIMUM_NODES = 255,
	RENDER_MODEL_HALO2_MAXIMUM_REGIONS = 16,
	/* K k_default_section_node_limit */
	RENDER_MODEL_HALO2_DEFAULT_SECTION_NODES = 40,
	/* K vertex_inputs.h _vertex_constant_nodes: three rows a node */
	VERTEX_CONSTANT_HALO2_NODES = -46,
};

/* K s_render_model_node: a node in the model's default pose */
struct render_model_node_halo2
{
	long name;
	short parent_node_index;
	short first_child_node_index;
	short next_sibling_node_index;
	short unknown0a;
	real default_translation[3];
	real default_rotation[4]; /* i, j, k, w */
	real inverse[13]; /* K transform4x3f: scale, forward, left, up, position */
	unsigned char unknown5c[4];
};
HALO2_CHECK_SIZE(struct render_model_node_halo2, 0x60);
HALO2_CHECK_OFFSET(struct render_model_node_halo2, default_rotation, 0x18);
HALO2_CHECK_OFFSET(struct render_model_node_halo2, inverse, 0x28);

/* K s_render_model_permutation_sections: a look, its section at each
detail level (0 the farthest) */
struct render_model_permutation_halo2
{
	long name;
	short section_indices[RENDER_MODEL_HALO2_LEVEL_COUNT];
};
HALO2_CHECK_SIZE(struct render_model_permutation_halo2, 0x10);

/* K s_render_model_region_sections */
struct render_model_region_halo2
{
	unsigned char unknown00[8];
	struct tag_block_halo2 permutations; /* render_model_permutation_halo2 */
};
HALO2_CHECK_SIZE(struct render_model_region_halo2, 0x10);

/* K s_render_model_tag_view: a render model tag ('mode') */
struct render_model_tag_halo2
{
	unsigned char unknown00[4];
	unsigned char flags;
	unsigned char unknown05[3];
	long checksum;
	unsigned char unknown0c[8];
	struct tag_block_halo2 vertex_bounds; /* reals: x, y, z, u, v, a low and a high each */
	struct tag_block_halo2 regions; /* render_model_region_halo2 */
	struct tag_block_halo2 sections; /* model_section_record_halo2 */
	unsigned char unknown2c[0x48 - 0x2C];
	struct tag_block_halo2 nodes; /* render_model_node_halo2 */
	unsigned char unknown50[0x60 - 0x50];
	struct tag_block_halo2 materials; /* material_shader_reference_halo2 */
	unsigned char unknown68[0x84 - 0x68];
};
HALO2_CHECK_SIZE(struct render_model_tag_halo2, 0x84);
HALO2_CHECK_OFFSET(struct render_model_tag_halo2, vertex_bounds, 0x14);
HALO2_CHECK_OFFSET(struct render_model_tag_halo2, regions, 0x1C);
HALO2_CHECK_OFFSET(struct render_model_tag_halo2, sections, 0x24);
HALO2_CHECK_OFFSET(struct render_model_tag_halo2, nodes, 0x48);
HALO2_CHECK_OFFSET(struct render_model_tag_halo2, materials, 0x60);

/* K s_sky_model_view: a sky tag ('sky ') */
struct sky_halo2
{
	unsigned char unknown00[4];
	long render_model_index;
	unsigned char unknown08[8];
	unsigned char flags;
	unsigned char unknown11[3];
	real scale;
	real camera_position_scale; /* how much of the camera's movement the sky follows */
	unsigned char unknown1c[0x34 - 0x1C];
	/* K s_sky_tag (scenario_skies.h): the fog and the screen's gamma */
	real ambient_color[3];
	unsigned char unknown40[4];
	real fog_blend_distance; /* capped at 10; nonpositive: the default */
	struct tag_block_halo2 first_distance_layer; /* sky_fog_base_layer_halo2, the first used */
	struct tag_block_halo2 second_distance_layer;
	struct tag_block_halo2 color_layer;
	struct tag_block_halo2 fog_sheets; /* fog_sheet_settings_halo2 */
	real gamma_weight; /* nonpositive: no gamma or bloom */
	real brightness_threshold;
	real bloom_strength;
	real gamma; /* 0 counts as 1 */
	struct tag_block_halo2 lights; /* sky_light_halo2 */
	real yaw; /* radians about the vertical (K heading) */
	unsigned char unknown84[0xA0 - 0x84];
	real clear_color[3];
};
HALO2_CHECK_SIZE(struct sky_halo2, 0xAC);
HALO2_CHECK_OFFSET(struct sky_halo2, scale, 0x14);
HALO2_CHECK_OFFSET(struct sky_halo2, ambient_color, 0x34);
HALO2_CHECK_OFFSET(struct sky_halo2, fog_blend_distance, 0x44);
HALO2_CHECK_OFFSET(struct sky_halo2, first_distance_layer, 0x48);
HALO2_CHECK_OFFSET(struct sky_halo2, fog_sheets, 0x60);
HALO2_CHECK_OFFSET(struct sky_halo2, gamma_weight, 0x68);
HALO2_CHECK_OFFSET(struct sky_halo2, lights, 0x78);
HALO2_CHECK_OFFSET(struct sky_halo2, yaw, 0x80);
HALO2_CHECK_OFFSET(struct sky_halo2, clear_color, 0xA0);

/* ---------- structures: fog (K fog_records.h, fog_state.h, scenario_skies.h,
cluster_sky_fog.cpp, structure_geometry.h) */

/* K s_fog_sheet_settings */
struct fog_sheet_settings_halo2
{
	real color[3];
	real secondary_color[3];
	real minimum_amount;
	real maximum_amount;
	real start_distance;
	real end_distance;
	unsigned char unknown28[0x4C - 0x28];
	long tag_index;
};
HALO2_CHECK_SIZE(struct fog_sheet_settings_halo2, 0x50);

/* K s_fog_entry_ramp_link */
struct fog_ramp_link_halo2
{
	unsigned char unknown00[0xC];
	short fog_entry_index;
	short interpolator_index;
};
HALO2_CHECK_SIZE(struct fog_ramp_link_halo2, 0x10);

/* K s_fog_entry: a scenario's fog (scenario+0x340), named by clusters */
struct fog_entry_halo2
{
	unsigned char unknown00[4];
	real first_layer_color[3];
	real blend_distance;
	unsigned char unknown14[4];
	real first_layer_amount;
	real first_layer_start;
	real first_layer_end;
	real second_layer_color[3];
	unsigned char unknown30[4];
	real second_layer_amount;
	real second_layer_start;
	real second_layer_end;
	unsigned char unknown40[4];
	real plane_blend_color[3];
	real plane_blend_amount;
	real plane_blend_weight;
	real plane_blend_offset;
	unsigned char unknown5c[0x88 - 0x5C];
	struct fog_sheet_settings_halo2 sheets;
	struct tag_block_halo2 ramp_links; /* fog_ramp_link_halo2 */
	real gamma_weight;
	real brightness_threshold;
	real bloom_strength;
	real gamma;
	unsigned short flags;
	unsigned char unknownf2[2];
};
HALO2_CHECK_SIZE(struct fog_entry_halo2, 0xF4);
HALO2_CHECK_OFFSET(struct fog_entry_halo2, first_layer_amount, 0x18);
HALO2_CHECK_OFFSET(struct fog_entry_halo2, second_layer_color, 0x24);
HALO2_CHECK_OFFSET(struct fog_entry_halo2, plane_blend_color, 0x44);
HALO2_CHECK_OFFSET(struct fog_entry_halo2, plane_blend_offset, 0x58);
HALO2_CHECK_OFFSET(struct fog_entry_halo2, sheets, 0x88);
HALO2_CHECK_OFFSET(struct fog_entry_halo2, ramp_links, 0xD8);
HALO2_CHECK_OFFSET(struct fog_entry_halo2, gamma_weight, 0xE0);
HALO2_CHECK_OFFSET(struct fog_entry_halo2, flags, 0xF0);

/* K s_planar_fog_entry (scenario+0x348) */
struct planar_fog_entry_halo2
{
	unsigned char unknown00[8];
	long tag_index;
	short material_type;
	unsigned char unknown0e[2];
};
HALO2_CHECK_SIZE(struct planar_fog_entry_halo2, 0x10);

/* K s_plane_fog_sheets */
struct plane_fog_sheets_halo2
{
	real color[3];
	real secondary_color[3];
	real minimum_amount;
	real maximum_amount;
	real start_distance;
	real end_distance;
	real depth_threshold;
	unsigned char unknown2c[4];
	long tag_index;
};
HALO2_CHECK_SIZE(struct plane_fog_sheets_halo2, 0x34);

/* K s_plane_fog_definition: a plane fog tag */
struct plane_fog_definition_halo2
{
	unsigned short flags;
	unsigned char unknown02[0xC - 2];
	real amount;
	real full_distance;
	real full_depth;
	real fade_start_distance;
	real fade_end_distance;
	real height_offset_scale;
	real color[3];
	struct tag_block_halo2 sheets; /* plane_fog_sheets_halo2 */
};
HALO2_CHECK_OFFSET(struct plane_fog_definition_halo2, amount, 0xC);
HALO2_CHECK_OFFSET(struct plane_fog_definition_halo2, color, 0x24);
HALO2_CHECK_OFFSET(struct plane_fog_definition_halo2, sheets, 0x30);

/* K s_bsp_fog_plane (structure+0x64) */
struct bsp_fog_plane_halo2
{
	short planar_fog_index;
	short material_type;
	real plane[4];
	unsigned char unknown14[4];
};
HALO2_CHECK_SIZE(struct bsp_fog_plane_halo2, 0x18);

/* K s_fog_direction_sample (cluster_sky_fog.cpp) */
struct sky_fog_direction_sample_halo2
{
	real color[3];
	real intensity;
	real start_distance;
	real end_distance;
	real angle_start;
	real angle_end;
	real weights[3];
};
HALO2_CHECK_SIZE(struct sky_fog_direction_sample_halo2, 0x2C);

/* K s_fog_base_layer */
struct sky_fog_base_layer_halo2
{
	real color[3];
	real intensity;
	real start_distance;
	real end_distance;
};
HALO2_CHECK_SIZE(struct sky_fog_base_layer_halo2, 0x18);

/* K s_sky_light */
struct sky_light_halo2
{
	real direction[3];
	real heading;
	real elevation;
	unsigned char unknown14[4];
	long lens_flare_index;
	struct tag_block_halo2 samples[2]; /* sky_fog_direction_sample_halo2: toward, opposite */
	struct tag_block_halo2 powers;
};
HALO2_CHECK_SIZE(struct sky_light_halo2, 0x34);
HALO2_CHECK_OFFSET(struct sky_light_halo2, samples, 0x1C);

/* K e_fog_mode */
enum fog_mode_halo2
{
	_fog_mode_halo2_none = 0,
	_fog_mode_halo2_layers = 1,
	_fog_mode_halo2_flat = 2,
	_fog_mode_halo2_plane = 3,
	_fog_mode_halo2_plane_as_first_layer = 4,
	_fog_mode_halo2_plane_as_second_layer = 5,
};

/* K s_fog_state (fog_state.h): a view's fog */
struct fog_state_halo2
{
	long fog_mode;
	real background_color[3];
	unsigned char is_sky_visible;
	unsigned char covers_sky;
	unsigned char unknown12[2];
	real far_clip_distance;
	unsigned char has_far_clip;
	unsigned char unknown19[3];
	real first_layer_color[3];
	real first_layer_amount;
	real first_layer_start;
	real first_layer_end;
	real second_layer_color[3];
	real second_layer_amount;
	real second_layer_start;
	real second_layer_end;
	real third_layer_color[3];
	real third_layer_amount;
	real flat_color[3];
	real flat_amount;
	long sheets_tag_index;
	real sheet_color[3];
	real secondary_sheet_color[3];
	real minimum_sheet_amount;
	real maximum_sheet_amount;
	real sheet_start_distance;
	real sheet_end_distance;
	unsigned char draws_sheets_early;
	unsigned char unknown99[3];
	long plane_tag_index;
	real plane_color[3];
	real plane_amount;
	real plane_full_distance;
	real plane_full_depth;
	real fade_start_distance;
	real fade_end_distance;
	unsigned char uses_fallback_fade;
	unsigned char unknownc1[3];
	real height_offset_scale;
	real plane_blend_color[3];
	real plane_blend_amount;
	real plane_blend_offset;
	real plane_blend_weight;
	real gamma_weight;
	real brightness_threshold;
	real bloom_strength;
	real target_gamma;
	unsigned long flags;
	real plane[4];
	unsigned char has_plane;
	unsigned char unknown105[3];
	real plane_distance;
	real plane_viewer_depth;
	real plane_start_distance;
	unsigned char draws_layers_with_plane;
	unsigned char unknown115[3];
	real layers_fraction;
	real first_layer_priority;
};
HALO2_CHECK_SIZE(struct fog_state_halo2, 0x120);
HALO2_CHECK_OFFSET(struct fog_state_halo2, sheets_tag_index, 0x6C);
HALO2_CHECK_OFFSET(struct fog_state_halo2, plane_color, 0xA0);
HALO2_CHECK_OFFSET(struct fog_state_halo2, gamma_weight, 0xE0);
HALO2_CHECK_OFFSET(struct fog_state_halo2, plane_viewer_depth, 0x10C);
HALO2_CHECK_OFFSET(struct fog_state_halo2, layers_fraction, 0x118);

#endif

#endif
