/*
GAME_ENGINE_RINGS_HALO2.C

(kind 2) The band around a King of the Hill hill or an Assault bomb site:
the game type queues a ring in the transparent queue with the multiplayer
globals' ring material, and the queue draws its transparent passes as a
strip that scrolls with game time and fades with the camera's distance.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/hill_ring_drawing.cpp (hill_ring_draw @retail 0x19f680),
K/src/rendering/render_queue.cpp (render_queue_add_surface @retail
0x40ea0's transparent item, material_draw_transparent_layers @retail
0x40f60), K/src/effects/object_widgets.cpp
(render_queue_fill_surface_record @retail 0xd4bc0: the surface's variant),
K/src/rendering/render_device.cpp (material_pass_select @retail 0x1d4a0,
vertex_compression_set_constants @retail 0x1c960).

Ours (said so): the ring's color, outline and the camera are taken when
it's queued (K reads them in its pass callback, in the same frame); the
material's first detail group is used for the queue's test as for its
draw (K picks the queue's group by the ring's screen size); the ring's
other stages (K render_queue_add_material) aren't queued (the Xbox maps'
ring material draws only in the transparent stage).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include "game/game_engine_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "main/main_halo2.h"
#include "rasterizer/rasterizer_halo2.h"
#include "cache/cache_files_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/render/render_definitions_halo2.h"
#include "../../port/common/halo2/render/halo2_render.h"
#include "../../port/common/halo2/render/shader_animations_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

/* K hill_ring_drawing.cpp */
#define RINGS_HALO2_RADIUS_INSET 0.0001f
#define RINGS_HALO2_FADE_WIDTH_SCALE 2.0f
#define RINGS_HALO2_TEXTURE_ASPECT 1.2f
#define RINGS_HALO2_FADE_RADIUS_SCALE 1.5f /* K g_hill_ring_fade_radius_scale */
#define RINGS_HALO2_MINIMUM_REPEATS 2
#define RINGS_HALO2_SCROLL_SECONDS 2
#define RINGS_HALO2_COLOR_REGISTER 11 /* K _ring_color_register */
/* K s_map_item_constants::ring_material_index (multiplayer_starting_weapons.h) */
#define RINGS_HALO2_MATERIAL_OFFSET 0xC4
#define RINGS_HALO2_VERTEX_SHADER_GROUP_TAG 0x76727478UL /* 'vrtx' */
/* (ours) the rings a frame holds: a hill, or a site per goal */
#define RINGS_HALO2_FRAME_LIMIT 16

/* ---------- globals */

static struct
{
	struct game_engine_ring_halo2 rings[RINGS_HALO2_FRAME_LIMIT];
	real camera_position[3];
	long count;
	long queued;
	long strips;
	long passes_missing;
} rings_halo2;

/* ---------- private code */

static real rings_halo2_planar_distance(
	real x0,
	real y0,
	real x1,
	real y1)
{
	double x = (double)x0 - (double)x1;
	double y = (double)y0 - (double)y1;

	return (real)sqrt(x * x + y * y);
}

/* K real_to_long (x87 fistp): to the nearest, halves to even */
static long rings_halo2_round(
	real value)
{
	return (long)rint(value);
}

/* the register the pass's vertex program reads texture coordinates from
(K: the first input of the type), NONE for none */
static long rings_halo2_texture_register(
	long vertex_shader_tag)
{
	struct vertex_shader_tag_halo2 const *definition;
	struct vertex_shader_entry_halo2 const *entry;
	unsigned short const *inputs;
	long i;

	if (vertex_shader_tag == NONE)
		return NONE;
	definition = (struct vertex_shader_tag_halo2 const *)cache_files_halo2_tag_get(RINGS_HALO2_VERTEX_SHADER_GROUP_TAG,
		vertex_shader_tag);
	entry = definition ? TAG_BLOCK_HALO2_GET((struct tag_block_halo2 const *)&definition->entry_count, 0,
		struct vertex_shader_entry_halo2 const) : NULL;
	if (!entry || !entry->inputs)
		return NONE;
	inputs = xbox_pointer(entry->inputs);
	for (i = 0; i < entry->input_count; i++)
	{
		if ((short)inputs[i] == _vertex_input_type_halo2_texture_coordinates)
			return i;
	}
	return NONE;
}

/* K hill_ring_draw (hill_ring_drawing.cpp @retail 0x19f680): one pass of
the material, a vertical band around the outline; the camera's distance
from the center sets the fade range, each vertex's its opacity */
static void rings_halo2_draw_pass(
	struct game_engine_ring_halo2 const *ring,
	long material_tag,
	long pass)
{
	static real const identity[12] = { 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f };
	struct shader_pass_variant_halo2 const *variant = NULL;
	real const *camera = rings_halo2.camera_position;
	real inner_radius = ring->radius - RINGS_HALO2_RADIUS_INSET;
	real fade = rings_halo2_planar_distance(ring->center.x, ring->center.y, camera[0], camera[1]) - ring->radius;
	real fade_start_distance, maximum_distance, repetitions, texture_scale, texture_position;
	long rounded, period, step, uv_register, ticks_per_second = game_engine_halo2_ticks_per_second();
	DWORD old_cull = D3DCULL_CCW;

	if (fade < 0.0f)
		fade = 0.0f;
	else if (fade > RINGS_HALO2_FADE_RADIUS_SCALE * ring->radius)
		fade = RINGS_HALO2_FADE_RADIUS_SCALE * ring->radius;
	fade = 1.0f - fade / (RINGS_HALO2_FADE_RADIUS_SCALE * ring->radius);
	if (!(fade > 0.0f))
		return;
	fade_start_distance = fade * ring->radius * RINGS_HALO2_FADE_WIDTH_SCALE;
	maximum_distance = inner_radius + fade_start_distance;
	/* K: no input context; the positions uncompressed
	(vertex_compression_set_constants(0, 0)); the pass (variant 0, K
	render_queue_fill_surface_record's for the transparent stage) and its
	first variant's vertex program, entry 0 (K vertex_shader_load) */
	shaders_halo2_input_context_set(NULL);
	D3DDevice_SetVertexShaderConstant(RASTERIZER_HALO2_CONSTANT_COMPRESSION, identity, 3);
	if (!shaders_halo2_pass_apply(material_tag, 0, _render_mode_halo2_transparent, pass, 0, &variant) || !variant ||
		!shaders_halo2_vertex_shader_immediate(variant->vertex_shader_tag, 0))
	{
		rings_halo2.passes_missing++;
		shaders_halo2_reset();
		return;
	}
	uv_register = rings_halo2_texture_register(variant->vertex_shader_tag);
	D3DDevice_GetRenderState(D3DRS_CULLMODE, &old_cull);
	D3DDevice_Begin(D3DPT_TRIANGLESTRIP);
	/* K: a whole number of repeats closes the texture at the seam; it
	scrolls one repeat every two seconds */
	repetitions = ring->perimeter / (ring->height * RINGS_HALO2_TEXTURE_ASPECT);
	rounded = rings_halo2_round(repetitions);
	texture_scale = (real)(rounded < RINGS_HALO2_MINIMUM_REPEATS ? (long)RINGS_HALO2_MINIMUM_REPEATS : rounded) /
		ring->perimeter;
	period = ticks_per_second * RINGS_HALO2_SCROLL_SECONDS;
	texture_position = period > 0 ? (real)(game_engine_halo2_game_time() % period) / (real)period : 0.0f;
	for (step = 0; step <= ring->count; step++)
	{
		long index = step == ring->count ? 0 : step;
		long previous = index != 0 ? step - 1 : ring->count - 1;
		real_point2d const *vertex = &ring->vertices[index];
		real alpha = (maximum_distance - rings_halo2_planar_distance(vertex->x, vertex->y, camera[0], camera[1])) /
			(maximum_distance - fade_start_distance);
		double edge_x, edge_y;

		alpha = alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;
		D3DDevice_SetVertexData4f(RINGS_HALO2_COLOR_REGISTER, ring->color.red, ring->color.green, ring->color.blue, alpha);
		if (uv_register != NONE)
			D3DDevice_SetVertexData2f((int)uv_register, texture_position, 1.0f);
		D3DDevice_SetVertexData4f(D3DVSDE_VERTEX, vertex->x, vertex->y, ring->center.z, 1.0f);
		if (uv_register != NONE)
			D3DDevice_SetVertexData2f((int)uv_register, texture_position, 0.0f);
		D3DDevice_SetVertexData4f(D3DVSDE_VERTEX, vertex->x, vertex->y, ring->center.z + ring->height, 1.0f);
		/* K: on by the incoming edge's length */
		edge_x = (double)ring->vertices[previous].x - (double)vertex->x;
		edge_y = (double)ring->vertices[previous].y - (double)vertex->y;
		texture_position = texture_position - (real)sqrt(edge_x * edge_x + edge_y * edge_y) * texture_scale;
	}
	D3DDevice_End();
	D3DDevice_SetRenderState(D3DRS_CULLMODE, old_cull);
	shaders_halo2_reset();
	rings_halo2.strips++;
}

/* K material_draw_transparent_layers (render_queue.cpp @retail 0x40f60)
with the ring's pass callback: each transparent pass of the material's
first detail group */
static void rings_halo2_queued_draw(
	void const *payload)
{
	long slot = *(long const *)payload;
	struct game_engine_ring_halo2 const *ring;
	long material_tag, count, pass, strips, missing;

	if (slot < 0 || slot >= rings_halo2.count)
		return;
	ring = &rings_halo2.rings[slot];
	material_tag = ring->material_tag;
	count = shaders_halo2_stage_pass_count(material_tag, 0, _render_mode_halo2_transparent);
	strips = rings_halo2.strips;
	missing = rings_halo2.passes_missing;
	for (pass = 0; pass < count; pass++)
		rings_halo2_draw_pass(ring, material_tag, pass);
	if (main_halo2_debug_marker_log_frame() || (shaders_halo2_debug() & 16384))
	{
		platform_log("halo2 ring: drawn: %ld passes, %ld strips, %ld passes missing, camera %.2f %.2f %.2f",
			count, rings_halo2.strips - strips, rings_halo2.passes_missing - missing, rings_halo2.camera_position[0],
			rings_halo2.camera_position[1], rings_halo2.camera_position[2]);
	}
}

/* ---------- public code */

long game_engine_halo2_ring_material(
	void)
{
	unsigned char const *constants = game_engine_halo2_map_item_constants();
	long material_tag;

	if (!constants)
		return NONE;
	memcpy(&material_tag, constants + RINGS_HALO2_MATERIAL_OFFSET, sizeof(material_tag));
	return material_tag;
}

/* K render_queue_add_surface (render_queue.cpp @retail 0x40ea0), its
transparent item: the ring sorts by its material's type and the depth of
its position */
boolean game_engine_halo2_queue_ring(
	struct game_engine_ring_halo2 const *ring)
{
	struct rasterizer_halo2_camera const *camera = hud_halo2_camera_get();
	long slot;
	boolean queued;

	queued = FALSE;
	/* (ours) headless (the marker log) there's no view: the ring is only logged */
	if (ring->material_tag != NONE && camera && !main_halo2_debug_marker_log_active() &&
		rings_halo2.count < RINGS_HALO2_FRAME_LIMIT &&
		/* K: a material whose chosen group draws in the transparent stage */
		(shaders_halo2_stage_mask(ring->material_tag, 0) & (1UL << _render_mode_halo2_transparent)))
	{
		memcpy(rings_halo2.camera_position, camera->position, sizeof(rings_halo2.camera_position));
		slot = rings_halo2.count++;
		rings_halo2.rings[slot] = *ring;
		queued = transparent_queue_halo2_add(shaders_halo2_sort_type(ring->material_tag), &ring->position, 0.0f, NULL,
			rings_halo2_queued_draw, &slot, (long)sizeof(slot));
		if (queued)
			rings_halo2.queued++;
	}
	if (main_halo2_debug_marker_log_active() || main_halo2_debug_marker_log_frame() || (shaders_halo2_debug() & 16384))
	{
		platform_log("halo2 ring: material %08lx at %.2f %.2f %.2f, radius %.2f, perimeter %.2f, color %.2f %.2f %.2f, %s",
			(unsigned long)ring->material_tag, ring->center.x, ring->center.y, ring->center.z, ring->radius, ring->perimeter,
			ring->color.red, ring->color.green, ring->color.blue, queued ? "queued" : "not queued");
	}
	return queued;
}

void game_engine_halo2_rings_begin_frame(
	void)
{
	rings_halo2.count = 0;
}

void game_engine_halo2_ring_statistics(
	long *queued,
	long *strips,
	long *passes_missing)
{
	if (queued)
		*queued = rings_halo2.queued;
	if (strips)
		*strips = rings_halo2.strips;
	if (passes_missing)
		*passes_missing = rings_halo2.passes_missing;
}

#endif
