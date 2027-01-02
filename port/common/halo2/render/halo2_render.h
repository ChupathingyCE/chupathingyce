/*
HALO2_RENDER.H

Halo 2's renderer pieces that Halo 1 has none of (port/common/halo2/render/
README.md): the geometry cache, the shaders, the bitmaps and the structure's
draw. The one header the rest of the engine includes for them. The frame,
the views and the device are kind 1, beside Halo 1's
(source/render/render_halo2.c, source/rasterizer/rasterizer_halo2.c).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors); each unit names the
Kirk files and functions it comes from.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __HALO2_RENDER_H
#define __HALO2_RENDER_H
#pragma once

#ifdef HALO_HALO2

#include "render_definitions_halo2.h"

struct _D3DPixelShaderDef;
struct D3DBaseTexture;
struct D3DPalette;

/* ---------- prototypes/GEOMETRY_CACHE_HALO2.C */

/* the cache's memory from the map's stage (at the map's start) */
boolean geometry_cache_halo2_initialize_for_new_map(void);
void geometry_cache_halo2_dispose_from_old_map(void);
/* TRUE once the block is read and linked: its section's pointers set */
boolean geometry_cache_halo2_block_acquire(struct geometry_block_info_halo2 *block);
/* the cache's clock a frame on (K physical_memory_new_frame) */
void geometry_cache_halo2_new_frame(void);
void geometry_cache_halo2_statistics(long *reads, long *bytes_used, long *resets);

/* ---------- prototypes/RENDER_MODEL_HALO2.C */

/* K render_model_draw_with_nodes: a model without an object from its node
matrices (the parts drawn) */
long render_model_halo2_draw_with_nodes(long render_model_index, real_matrix4x3 const *nodes, long node_count);
/* K object_compute_node_matrices without an animation: the default pose
placed by world (the node count; 0 without a model) */
long render_model_halo2_placed_nodes(long render_model_index, real_matrix4x3 const *world, real_matrix4x3 *nodes);
/* an object's posed node matrices (the provider), else the default pose placed */
long render_model_halo2_object_nodes(long object_index, long render_model_index, real_matrix4x3 const *world,
	real_matrix4x3 *nodes);
/* K the view queue's model entries: the parts of a model's shown sections
at a detail level drawn with their passes for mode and variant (depth: no
color, the first pass's program); each region's section by permutations
(the object's current looks, NONE hiding a region; NULL: each region's
first, K render_model_get_shown_sections); the parts drawn */
long render_model_halo2_draw_parts(long render_model_index, real_matrix4x3 const *nodes, long node_count,
	long detail_level, boolean depth, long mode, long variant_index, signed char const *permutations,
	long permutation_count);
/* K sky_model_render: the view's sky model behind the structure (the
parts drawn) */
long sky_halo2_draw(real const *camera_position, real far_distance);
/* K cluster_get_sky: TRUE if the camera's sky has a model; its clear color
if it gives one */
boolean sky_halo2_view_sky(real *clear_color, boolean *has_clear_color);

/* ---------- prototypes/BITMAPS_HALO2.C */

boolean bitmaps_halo2_initialize_for_new_map(void);
void bitmaps_halo2_dispose_from_old_map(void);
/* a bitmap of a bitmap tag as the device's texture (NULL: not yet) */
struct D3DBaseTexture *bitmaps_halo2_texture(long bitmap_tag_index, long bitmap_index);
/* a bitmap tag's element at index, the Xbox's or MCC's (their fields to 0x1C alike) */
struct bitmap_element_halo2 *bitmaps_halo2_element(struct bitmap_tag_halo2 const *definition, long index);
/* whether a bitmap tag's element at index (its frame, as
bitmaps_halo2_texture takes it) is a cube map */
boolean bitmaps_halo2_is_cube_map(long bitmap_tag_index, long bitmap_index);
/* the texture cache's clock a frame on (K physical_memory_new_frame) */
void bitmaps_halo2_new_frame(void);
/* K bitmap_sample_color at full size: a r g b, or a palette index for the
palette format (FALSE: the pixels can't be read) */
boolean bitmaps_halo2_sample_color(long bitmap_tag_index, long bitmap_index, real u, real v, unsigned long *pixel,
	short *format);
void bitmaps_halo2_statistics(long *reads, long *bytes_used, long *failures);
/* (HALO_H2_ENGINE_BITMAP_CHECK) every bitmap read, a line each into the host file at path */
void bitmaps_halo2_check(char const *path, long *checked, long *read, long *failed);

/* ---------- prototypes/SHADERS_HALO2.C */

long shaders_halo2_vertex_shader_variant(long vertex_kind, long variant_index, long tag_index);
/* a shader's pass: the variant of the pass_index-th pass of its detail
group's stage (NULL: none), and the pass tag's definition */
struct shader_pass_variant_halo2 const *shaders_halo2_pass_variant(long shader_tag_index, long group, long stage,
	long pass_index, long variant_index, struct shader_pass_contents_halo2 const **contents);
long shaders_halo2_stage_pass_count(long shader_tag_index, long group, long stage);
/* K pass_tables_get_stage_mask: the stages a detail group draws in */
unsigned long shaders_halo2_stage_mask(long shader_tag_index, long group);
/* K render_sort_type_from_flags: the material's type in the transparent
queue (lower types draw first) */
long shaders_halo2_sort_type(long shader_tag_index);
/* the part's vertex program and streams (FALSE: it can't be drawn) */
/* (ours) an MCC map's pass: our vertex program and MCC's streams */
/* (ours, debug) a shader's template's name ("-": none) */
char const *shaders_halo2_template_name(long shader_tag_index);
boolean shaders_halo2_set_vertex_shader_mcc(long shader_tag_index, long stage, long pass_index, long variant_index,
	long vertex_kind, struct draw_geometry_halo2 const *geometry, struct geometry_stream_halo2 const *colors, long colors_offset,
	struct geometry_stream_halo2 const *directions, long directions_offset);
boolean shaders_halo2_set_vertex_shader(long vertex_shader_tag, struct geometry_part_summary_halo2 const *info,
	unsigned short part_type, struct draw_geometry_halo2 const *geometry);
boolean shaders_halo2_set_vertex_shader_lit(long vertex_shader_tag, struct geometry_part_summary_halo2 const *info,
	unsigned short part_type, struct draw_geometry_halo2 const *geometry, struct geometry_stream_halo2 const *colors,
	long colors_offset, struct geometry_stream_halo2 const *directions, long directions_offset);
boolean shaders_halo2_pixel_program(struct shader_pass_variant_halo2 const *variant, struct _D3DPixelShaderDef *program);
boolean shaders_halo2_pass_apply(long shader_tag_index, long group, long stage, long pass_index, long variant_index,
	struct shader_pass_variant_halo2 const **variant);
/* what an engine texture binds this frame (K texture_stage_set_engine_source) */
void shaders_halo2_engine_texture_set(long engine_texture, struct D3DBaseTexture *texture);
/* (ours) HALO_H2_ENGINE_DEBUG's bits, and a capped log line for them */
long shaders_halo2_debug(void);
void shaders_halo2_refused(char const *format, ...);
/* the lightmap page and its palette the next parts draw with */
void shaders_halo2_lightmap_set(struct D3DBaseTexture *texture, struct D3DPalette *palette);
void shaders_halo2_flat_program(struct _D3DPixelShaderDef *program, unsigned long argb);
/* K g_shader_input_context's lighting for the next passes (NULL: none) and
the frame camera's forward, for the passes' vectors */
void shaders_halo2_lighting_set(struct shader_lighting_halo2 const *lighting);
void shaders_halo2_lighting_default(struct shader_lighting_halo2 *lighting);
void shaders_halo2_camera_forward_set(real const *forward);
/* K g_frame_storage's fog record, for the passes' fog inputs */
void shaders_halo2_fog_set(struct fog_state_halo2 const *fog);
real const *shaders_halo2_camera_forward_get(void);
void shaders_halo2_statistics(long *programs, long *failures);
/* K vertex_shader_select_global_variant: one of the render globals' vertex
shaders (e_global_vertex_shader) for immediate vertices; its tag index */
boolean shaders_halo2_global_vertex_shader_select(long slot, long mode, long variant_index, long *tag_out);
/* (ours) the screen quads' vertex program on an MCC map, into function (17
DWORDs: a header word and 4 NV2A instructions); its instruction count */
long shaders_mcc_halo2_screen_quad_program(void *function);
/* K shader_state_reset: the current pass's closing render states, and no
pass current */
void shaders_halo2_reset(void);
void shaders_halo2_dispose(void);
/* K shader_pass_set for a tag whose shader data is its own (a particle's):
the pass of the data's template, the four lighting settings 0 */
struct material_shader_data_halo2;
boolean shaders_halo2_pass_apply_material(long tag_index, struct material_shader_data_halo2 const *data, long group,
	long stage, long pass_index, long variant_index, struct shader_pass_variant_halo2 const **variant);
/* the variant of a material data's pass at the first detail group (NULL:
none), and that group's stage mask */
struct shader_pass_variant_halo2 const *shaders_halo2_material_pass_variant(struct material_shader_data_halo2 const *data,
	long stage, long pass_index, long variant_index, unsigned long *stage_mask);
/* a vertex shader tag's entry as the program for immediate vertices (FALSE:
none with an instruction) */
boolean shaders_halo2_vertex_shader_immediate(long vertex_shader_tag, long entry_index);

/* ---------- prototypes/VISIBILITY_HALO2.C */

struct rasterizer_halo2_camera;

enum
{
	VISIBILITY_HALO2_VISIBLE_CLUSTER_LIMIT = 128, /* K k_visible_cluster_limit */
};

/* what the camera's query found (K s_visibility_query's found clusters) */
struct visibility_halo2_result
{
	short camera_cluster; /* NONE: none found yet */
	boolean camera_outside; /* this frame's camera outside the level (its last cluster kept) */
	boolean complete; /* FALSE: the search ran out of room */
	short cluster_count;
	short clusters[VISIBILITY_HALO2_VISIBLE_CLUSTER_LIMIT]; /* in the order found */
	unsigned long cluster_bits[512 / 32];
	long windows;
};

/* K visibility_query_run for the camera's view: its cluster and the
clusters it sees through the portals */
struct visibility_halo2_result const *visibility_halo2_camera_run(struct rasterizer_halo2_camera const *view);
struct visibility_halo2_result const *visibility_halo2_camera_result(void);
void visibility_halo2_dispose(void);

/* ---------- prototypes/STRUCTURE_RENDER_HALO2.C */

struct structure_render_halo2_statistics
{
	long clusters;
	long clusters_linked;
	long parts;
	long parts_drawn;
	long triangles;
	long passes_found;
	long passes_missing;
	long passes_textured;
	long objects; /* in the found clusters */
	long objects_drawn;
	long object_parts;
	long instances; /* drawn, of the found clusters */
	long instances_vertex_lit;
	long parts_queued; /* in the transparent queue */
};

/* the loaded structure's clusters drawn (the view's constants set), and in
each mode the objects after them */
void structure_render_halo2_draw(real const *camera_position, struct structure_render_halo2_statistics *statistics);
/* a later mode's passes (fog, transparent): the structure's, then the
objects' */
void structure_render_halo2_draw_mode(real const *camera_position, long mode,
	struct structure_render_halo2_statistics *statistics);

/* ---------- prototypes/TRANSPARENT_QUEUE_HALO2.C */

/* K t_transparent_draw_callback: draws an item from its payload */
typedef void (*transparent_queue_halo2_callback)(void const *payload);
enum
{
	/* K s_transparent_draw_item::payload */
	TRANSPARENT_QUEUE_HALO2_PAYLOAD_SIZE = 0x40,
};
/* the frame's queue emptied, for a camera (K g_frame_storage.camera) */
void transparent_queue_halo2_begin(real const *camera_position, real const *camera_forward);
/* K transparent_queue_new_item with render_queue_add_visible_part's item:
an item of a type at position (the camera depth less the bias), with its
sort plane if it has one. FALSE: the queue is full */
boolean transparent_queue_halo2_add(long type, real_point3d const *position, real sort_depth_bias,
	real_plane3d const *sort_plane, transparent_queue_halo2_callback callback, void const *payload, long size);
/* K transparent_queue_draw: the items sorted and drawn, then emptied (the
items drawn) */
long transparent_queue_halo2_draw(void);
/* the items the frame has queued, and those the full queue dropped */
void transparent_queue_halo2_statistics(long *count, long *dropped);

/* ---------- prototypes/FOG_HALO2.C */

/* K fog_state_compute_for_view: the view's fog from the clusters near the
camera, the plane fog and the sky (has_sky: the camera's sky has a model) */
void fog_halo2_compute_for_view(long cluster_index, struct fog_state_halo2 *fog, real const *position,
	real const *view_direction, boolean has_sky, boolean enabled);
/* K g_fog_gamma_weight and g_fog_gamma, the last view's */
void fog_halo2_gamma_get(real *weight, real *gamma);
/* K fog_set_shader_constants: the fog's vertex shader rows and the
device's fog color, for the view's camera */
void fog_halo2_set_shader_constants(struct fog_state_halo2 const *settings, real const *position, real const *direction);
/* K pack_color3f: x8r8g8b8 */
unsigned long fog_halo2_pack_color3f(real const *color);
void fog_halo2_dispose(void);
/* K fog_layers_draw's choice: the screen pass the view's fog asks for */
enum
{
	_fog_screen_pass_halo2_none = 0,
	_fog_screen_pass_halo2_layers,
	_fog_screen_pass_halo2_flat,
};
long fog_halo2_screen_pass(struct fog_state_halo2 const *fog);
/* K cluster_contains_fog */
boolean fog_halo2_cluster_has_fog(long cluster_index, long fog_tag_index);
/* K fog_set_vertex_constants: the fog's fourth row, the plane off unless
enabled */
void fog_halo2_set_vertex_constants(struct fog_state_halo2 const *settings, boolean enabled);

/* ---------- prototypes/FULLSCREEN_PASSES_HALO2.C */

struct rasterizer_halo2_camera;

/* K e_render_target (render_targets.h): the ones the screen passes use */
enum
{
	_render_target_halo2_frame_buffer = 0,
	_render_target_halo2_depth_as_color = 3,
	_render_target_halo2_quarter_size_first = 7,
	_render_target_halo2_quarter_size_second = 8,
};
/* K _blend_mode_off (render_state_set_blend_mode); NONE keeps the blend */
enum
{
	_fullscreen_blend_halo2_off = 0,
};
/* K t_screen_quad_vertex: TRUE if it gives the attribute (0 the position,
1-4 the textures' coordinates, 5 the plain ones) of a corner t (0..1 across
bounds: left, right, top, bottom) */
typedef boolean (*screen_quad_vertex_halo2)(long attribute, real const *bounds, real const *t, real *out, void const *context);

/* the view the screen quads cover (its rectangle and clip distances) */
void fullscreen_halo2_view_set(struct rasterizer_halo2_camera const *view);
/* K surface_select_with_viewport */
void fullscreen_halo2_target_select(long target, boolean use_depth);
/* K texture_stage_bind_render_target */
void fullscreen_halo2_bind_target(long stage, long target);
/* K screen_quad_draw */
void fullscreen_halo2_screen_quad_draw(boolean (*begin)(void const *context), real const *bounds,
	screen_quad_vertex_halo2 vertex, void const *context);
/* K screen_quad_draw_textures */
void fullscreen_halo2_draw_textures(long target, long blend, unsigned long color_write, boolean use_depth,
	boolean depth_write, real depth, real distortion, real scale, long count, boolean full_surface);
/* K render_filter_bloom */
void fullscreen_halo2_filter_bloom(real passes, real brightness_threshold, real strength, real falloff,
	real brightness_weight, boolean blend, boolean discard_destination);
/* K screen_effects_draw's bloom: drawn if strength > 0 */
void fullscreen_halo2_bloom_draw(real strength, real threshold);
/* K fog_layers_draw: the view's fog's screen pass (before the fog mode);
the screen quads it drew */
long fullscreen_halo2_fog_layers_draw(struct fog_state_halo2 const *fog);
/* K weather_layer_draw's values (render_device.cpp @retail 0x37a60): a fog
bank's three bitmaps (tag indices), their coordinates' extents across the
view and drift, their strengths, the final color and the fade's range */
struct fullscreen_halo2_weather_layer
{
	boolean use_texture_alpha; /* the layers' cover from their alpha (TRUE) or color */
	long bitmaps[3];
	real extents[3];
	real offsets[3][2];
	real strengths[3];
	real final_color[3];
	real ramp_start;
	real ramp_end;
};
/* K weather_layer_draw: the bank over the view, faded in by the scene's
depth (K depth_ramp_set_pixel_shader's _depth_ramp_weather); FALSE where
the ramp can't be drawn or the depth can't be read */
boolean fullscreen_halo2_weather_layer_draw(struct fullscreen_halo2_weather_layer const *layer);
/* the screen quads drawn so far (for the logs) */
long fullscreen_halo2_draw_count(void);
void fullscreen_halo2_dispose(void);

/* ---------- prototypes/PARTICLE_RENDER_HALO2.C */
struct particle_render_halo2_statistics
{
	long locations_queued;
	long locations_drawn;
	long sprites;
	long passes_missing;
	long models_skipped;
	long material_skipped;
};
/* the view the particles are queued for, and its fog (K g_render_frame_number
a frame on) */
void particle_render_halo2_view_begin(struct rasterizer_halo2_camera const *view, struct fog_state_halo2 const *fog);
/* K particle_systems_queue_for_view: the seen locations into the
transparent queue (the count queued) */
long particle_render_halo2_queue_for_view(void);
struct particle_render_halo2_statistics const *particle_render_halo2_statistics(void);
void particle_render_halo2_dispose(void);
/* ---------- prototypes/WEATHER_HALO2.C */

struct weather_halo2_statistics
{
	long weathers; /* seen this view */
	long volumes_drawn;
	long volumes_missing; /* their block not read, or no program */
	long particles;
	long fog_banks_drawn;
	long fog_banks_skipped; /* no range the ramp can draw, or no depth as a texture */
};

/* K weather_update_and_render: the weathers of the clusters the view sees,
moved on and drawn (time: the frame's, in seconds) */
void weather_halo2_update_and_render(struct rasterizer_halo2_camera const *view,
	struct visibility_halo2_result const *visibility, real time);
struct weather_halo2_statistics const *weather_halo2_statistics(void);
void weather_halo2_dispose(void);

/* ---------- prototypes/OBJECT_LIGHTING_HALO2.C */

/* K object_lighting_for_drawing: the light the object is drawn with,
sampled from the level below it */
void object_lighting_halo2_for_drawing(long object_index, struct shader_lighting_halo2 *record);
void object_lighting_halo2_dispose(void);
void object_lighting_halo2_statistics(long *taken, long *failed);

/* ---------- prototypes/OBJECT_RENDER_HALO2.C */

/* the view's objects in one mode (depth: ours, no color) */
void object_render_halo2_draw(real const *camera_position, long mode, boolean depth,
	struct structure_render_halo2_statistics *statistics);
/* K first_person_render_models_update: the view's unit and its
first-person models, for a local user's view (NONE: none) */
void object_render_halo2_first_person_update(long user_index, struct rasterizer_halo2_camera const *camera);
long object_render_halo2_first_person_model_count(void);
/* K first_person_geometry_draw: those models in a mode (depth: ours, no
color); the parts drawn */
long object_render_halo2_first_person_draw(long mode, boolean depth);

#endif

#endif
