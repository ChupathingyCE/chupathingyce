/*
PARTICLE_RENDER_HALO2.C

The particles drawn (kind 2): each view queues the particle systems it can
see, a transparent item per location (K particle_systems_queue_for_view,
particle_system_queue_tree), and the transparent queue draws each item's
particles as sprites: the prt3's shader pass, the sprite vertex shader
with its constants at register 52, and one quad of four corners per
particle through the device's immediate vertices (K
particle_render_sprite_pass, particle_sprite_bind_shader_pass,
particle_on_sprite_draw, effect_sprite_draw_quad). The simulation is
source/effects/particles_halo2.c; this file only reads its records (and
marks a location seen, as Kirk's queue does).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/effects/particle_simulation_and_rendering.cpp (particle_systems_queue_for_view
@retail 0x174220, particle_system_queue_tree @retail 0x174420,
particle_on_transparent_draw @retail 0x173c90,
particle_system_draw_with_cluster_fog @retail 0x174f80),
K/src/effects/particle_render_passes.cpp (particle_render_sprite_pass
@retail 0x2243c0), K/src/effects/particle_sprite.cpp (particle_on_sprite_draw
@retail 0x224550), K/src/effects/effect_sprite_drawing.cpp
(effect_sprite_upload_shader_constants @retail 0x23e460,
particle_sprite_bind_shader_pass @retail 0x23ea80,
effect_sprite_set_attribute_slots @retail 0x23ecd0, effect_sprite_draw_quad
@retail 0x23ed30), K/src/effects/particle_shader_inputs.cpp
(particle_system_get_shader_input @retail 0x173c30).

Ours (not Kirk's yet, and said so): a location's cluster in the view is
the whole test (K also tests its sphere against the clusters' view
volumes, which our portal search doesn't build yet); no first-person view
(K's first-person pass and camera-relative systems); no system in the sky
(K cluster_is_in_current_sky); particle models (PRTM) and the material
queue's stages other than the transparent one are counted, not drawn; on
MCC maps the sprite's vertex program is MCC's bytecode, so nothing is drawn
there yet.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include "halo2_render.h"
#include "shader_animations_halo2.h"
#include "rasterizer/rasterizer_halo2.h"
#include "cache/cache_files_halo2.h"
#include "effects/effects_halo2.h"
#include "effects/particles_halo2.h"
#include "../definitions/string_ids_halo2.h"
#include "../mcc/halo2_mcc.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K k_transparent_type_usual (render_queue.h) */
	PARTICLE_RENDER_HALO2_TRANSPARENT_TYPE = 3,
	/* K _vertex_shader_variant_quad (shader_pass_records.h) */
	PARTICLE_RENDER_HALO2_QUAD_VARIANT = 7,
	/* K effect_sprite_drawing.cpp */
	PARTICLE_RENDER_HALO2_SPRITE_REGISTER = 52,
	PARTICLE_RENDER_HALO2_SPRITE_ROWS = 22,
	PARTICLE_RENDER_HALO2_ANGLE_COUNT = 16,
	/* K _vertex_constant_shape_transform (vertex_inputs.h) */
	PARTICLE_RENDER_HALO2_SHAPE_TRANSFORM = 78,
	/* K effect_sprite_set_attribute_slots */
	PARTICLE_RENDER_HALO2_DIRECTION_SLOT = 1,
	PARTICLE_RENDER_HALO2_BLEND_SLOT = 2,
	PARTICLE_RENDER_HALO2_PRIMARY_UV_SLOT = 3,
	PARTICLE_RENDER_HALO2_POSITION_SLOT = 4,
	PARTICLE_RENDER_HALO2_SIZE_ANGLE_SLOT = 5,
	PARTICLE_RENDER_HALO2_QUAD_BOUNDS_SLOT = 6,
	PARTICLE_RENDER_HALO2_SECONDARY_UV_SLOT = 7,
	PARTICLE_RENDER_HALO2_COLOR_SLOT = 8,
	/* K _bitmap_kind_sprites (bitmap_sequences.h) */
	PARTICLE_RENDER_HALO2_BITMAP_KIND_SPRITES = 3,
	/* K k_particle_color_mask (particle_tag_views.h) */
	PARTICLE_RENDER_HALO2_COLOR_MASK = 0x180,
};

#define PARTICLE_RENDER_HALO2_BITMAP_GROUP_TAG 0x6269746DUL /* 'bitm' */
#define PARTICLE_RENDER_HALO2_SORT_DEPTH_UNIT 0.05f /* K k_particle_sort_depth_unit */
#define PARTICLE_RENDER_HALO2_RADIANS_PER_TURN 6.2831855f
#define PARTICLE_RENDER_HALO2_HALF_PI 1.5707964f
#define PARTICLE_RENDER_HALO2_ONE_OVER_TWO_PI 0.15915494f
#define PARTICLE_RENDER_HALO2_ONE_OVER_GREATEST_SHORT 3.051851e-05f

/* ---------- structures */

/* K s_bitmap_sprite (bitmap_sequences.h) */
struct bitmap_sprite_halo2
{
	short bitmap_index;
	unsigned char unknown02[6];
	real bounds[4]; /* x0, x1, y0, y1 */
	real pivot[2];
};
HALO2_CHECK_SIZE(struct bitmap_sprite_halo2, 0x20);

/* K s_bitmap_sequence */
struct bitmap_sequence_halo2
{
	unsigned char unknown00[0x20];
	short first_bitmap;
	short bitmap_count;
	unsigned char unknown24[0x10];
	struct tag_block_halo2 sprites; /* bitmap_sprite_halo2 */
};
HALO2_CHECK_SIZE(struct bitmap_sequence_halo2, 0x3C);

/* K s_particle_render_request, by index (the queue's payload) */
struct particle_render_request_halo2
{
	long system_index;
	long location_index;
};

/* K s_draw_sprite_context */
struct particle_sprite_context_halo2
{
	struct particle_definition_halo2 const *definition;
	struct bitmap_tag_halo2 const *bitmap;
	struct bitmap_sequence_halo2 const *sequence;
	real aspect_ratio;
};

/* ---------- globals */

static struct
{
	boolean has_view;
	real position[3];
	real forward[3];
	real up[3];
	real left[3];
	struct fog_state_halo2 fog;
	struct particle_render_halo2_statistics counts;
	boolean logged_model;
	boolean logged_material;
	boolean logged_mcc;
} particle_render_halo2_globals;

/* ---------- private code */

/* K particle_system_get_shader_input (@retail 0x173c30): a shader's named
input of the system drawn (its age and two random numbers), 0 for others */
static real particle_render_halo2_shader_input(
	long system_index,
	long name)
{
	struct particle_system_halo2 const *system = particle_system_halo2_get(system_index);

	if (!system)
		return 0.0f;
	switch (string_id_halo2_to_kirk(name))
	{
	case _halo2_shader_input_system_age:
		return system->normalized_age;
	case _halo2_shader_input_system_random_0:
		return system->random[0];
	case _halo2_shader_input_system_random_1:
		return system->random[1];
	default:
		return 0.0f;
	}
}

/* K effect_sprite_upload_shader_constants (@retail 0x23e460): the angle
table (an angle every 24 degrees with the difference to the next), the
view's rotation (K g_frame_storage.rotation: the camera's forward, left and
up as columns) and two rows of constants */
static void particle_render_halo2_upload_sprite_constants(
	void)
{
	real constants[PARTICLE_RENDER_HALO2_SPRITE_ROWS][4];
	long index;

	memset(constants, 0, sizeof(constants));
	constants[0][0] = 53.0f;
	constants[0][1] = 15.0f;
	constants[0][2] = 0.0f;
	constants[0][3] = PARTICLE_RENDER_HALO2_ONE_OVER_TWO_PI;
	for (index = 0; index < PARTICLE_RENDER_HALO2_ANGLE_COUNT; index++)
	{
		/* (K's table: 0, 0.41887903, ... 5.8643064, then a whole turn) */
		float angle = index == PARTICLE_RENDER_HALO2_ANGLE_COUNT - 1 ? PARTICLE_RENDER_HALO2_RADIANS_PER_TURN :
			(float)index * 0.41887903f;

		constants[1 + index][0] = (real)sin(angle);
		constants[1 + index][1] = (real)cos(angle);
	}
	for (index = 1; index < 1 + PARTICLE_RENDER_HALO2_ANGLE_COUNT; index++)
	{
		long next = index == PARTICLE_RENDER_HALO2_ANGLE_COUNT ? 1 : index + 1;

		constants[index][2] = constants[next][0] - constants[index][0];
		constants[index][3] = constants[next][1] - constants[index][1];
	}
	for (index = 0; index < 3; index++)
	{
		constants[17 + index][0] = particle_render_halo2_globals.forward[index];
		constants[17 + index][1] = particle_render_halo2_globals.left[index];
		constants[17 + index][2] = particle_render_halo2_globals.up[index];
		constants[17 + index][3] = 0.0f;
	}
	constants[20][0] = 1.0f;
	constants[20][1] = 0.0f;
	constants[20][2] = 0.99f;
	constants[20][3] = 42.0f;
	constants[21][0] = 2.0f;
	constants[21][1] = PARTICLE_RENDER_HALO2_ONE_OVER_GREATEST_SHORT;
	constants[21][2] = 1.0f;
	constants[21][3] = 42.0f;
	D3DDevice_SetVertexShaderConstant(PARTICLE_RENDER_HALO2_SPRITE_REGISTER, constants, PARTICLE_RENDER_HALO2_SPRITE_ROWS);
}

/* K particle_sprite_bind_shader_pass (@retail 0x23ea80) with the identity
placement: the pass, then the first variant's vertex shader at the quad
entry for the particle's variant; FALSE without one */
static boolean particle_render_halo2_bind_sprite_pass(
	long tag_index,
	struct material_shader_data_halo2 const *data,
	long shader_variant,
	long stage,
	long pass)
{
	static real const identity[12] =
	{
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
	};
	struct shader_pass_variant_halo2 const *first_variant = shaders_halo2_material_pass_variant(data, stage, pass, 0, NULL);
	struct shader_pass_variant_halo2 const *applied;

	if (!first_variant)
		return FALSE;
	/* (K turns the stipple off here: our device has no stipple) */
	D3DDevice_SetVertexShaderConstant(PARTICLE_RENDER_HALO2_SHAPE_TRANSFORM, identity, 3);
	if (!shaders_halo2_pass_apply_material(tag_index, data, 0, stage, pass, 0, &applied))
		return FALSE;
	if (!shaders_halo2_vertex_shader_immediate(first_variant->vertex_shader_tag,
		shader_variant + PARTICLE_RENDER_HALO2_QUAD_VARIANT))
	{
		return FALSE;
	}
	particle_render_halo2_upload_sprite_constants();
	return TRUE;
}

/* K effect_sprite_draw_quad (@retail 0x23ed30): the sprite's attributes in
their slots, then its four corners (K pushes them as shorts 0..1 in the
effect sprite layout's position, a QUADLIST) */
static void particle_render_halo2_draw_quad(
	real_point3d const *position,
	real_vector3d const *direction,
	real size,
	real angle,
	unsigned long color,
	real frame_blend,
	real const *primary,
	real const *secondary,
	real const *quad)
{
	static real const corners[4][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
	long corner;

	D3DDevice_SetVertexData4f(PARTICLE_RENDER_HALO2_DIRECTION_SLOT, direction->i, direction->j, direction->k, 1.0f);
	D3DDevice_SetVertexData2f(PARTICLE_RENDER_HALO2_BLEND_SLOT, frame_blend, 0.0f);
	D3DDevice_SetVertexData4f(PARTICLE_RENDER_HALO2_POSITION_SLOT, position->x, position->y, position->z, 1.0f);
	D3DDevice_SetVertexData2f(PARTICLE_RENDER_HALO2_SIZE_ANGLE_SLOT, size, angle);
	/* (the word's bytes in order, as the Xbox's four-byte inline write) */
	D3DDevice_SetVertexData4ub(PARTICLE_RENDER_HALO2_COLOR_SLOT, (BYTE)(color & 0xFF), (BYTE)((color >> 8) & 0xFF),
		(BYTE)((color >> 16) & 0xFF), (BYTE)(color >> 24));
	D3DDevice_SetVertexData4f(PARTICLE_RENDER_HALO2_PRIMARY_UV_SLOT, primary[0], primary[1], primary[2], primary[3]);
	D3DDevice_SetVertexData4f(PARTICLE_RENDER_HALO2_QUAD_BOUNDS_SLOT, quad[0], quad[1], quad[2], quad[3]);
	D3DDevice_SetVertexData4f(PARTICLE_RENDER_HALO2_SECONDARY_UV_SLOT, secondary[0], secondary[1], secondary[2], secondary[3]);
	D3DDevice_Begin(D3DPT_QUADLIST);
	for (corner = 0; corner < 4; corner++)
		D3DDevice_SetVertexData4f(D3DVSDE_VERTEX, corners[corner][0], corners[corner][1], 0.0f, 0.0f);
	D3DDevice_End();
	particle_render_halo2_globals.counts.sprites++;
}

/* K sprite_flip */
static long particle_render_halo2_flip(
	struct particle_definition_halo2 const *definition,
	struct particle_halo2 const *particle)
{
	long flip = ((definition->flags >> _particle_halo2_flips_horizontally_bit) & 1) && (particle->random_seeds[0] & 1) ? 1 : 0;

	if (((definition->flags >> _particle_halo2_flips_vertically_bit) & 1) && (particle->random_seeds[1] & 1))
		flip |= 2;
	else
		flip &= ~2;
	return flip;
}

/* K particle_sprite_encode_uv: a corner and two side lengths (a flipped
side from its far end, negative) */
static void particle_render_halo2_encode_uv(
	real const *bounds,
	long flip,
	real *out)
{
	real height = (flip & 2) ? bounds[2] - bounds[3] : bounds[3] - bounds[2];
	real width = (flip & 1) ? bounds[0] - bounds[1] : bounds[1] - bounds[0];
	real y = (flip & 2) ? bounds[3] : bounds[2];
	real x = (flip & 1) ? bounds[1] : bounds[0];

	out[0] = x;
	out[1] = y;
	out[2] = width;
	out[3] = height;
}

static real particle_render_halo2_lerp(
	real a,
	real b,
	real t)
{
	return (1.0f - t) * a + b * t;
}

/* K particle_on_sprite_draw (particle_sprite.cpp @retail 0x224550): the
particle's color, size, angle and frame, and its quad */
static void particle_render_halo2_on_sprite_draw(
	struct particle_halo2 *particle,
	struct particle_input_cache_halo2 *inputs,
	real_point3d const *position,
	real_vector3d const *velocity,
	real scale,
	real const *color,
	void *context_pointer)
{
	struct particle_sprite_context_halo2 *context = context_pointer;
	struct particle_definition_halo2 const *definition = context->definition;
	real blend = 0.0f;
	real angle, tint[4], rgb[3];
	unsigned long packed;
	real current_uv[4], next_uv[4], quad[4];
	long channel;

	particle_input_cache_halo2_ensure(inputs, definition->input_mask & PARTICLE_INPUTS_HALO2_OF_PARTICLE);
	angle = particle_property_halo2_scalar(&definition->angle, inputs->values) * PARTICLE_RENDER_HALO2_RADIANS_PER_TURN;
	/* tint: alpha first, as K's color4f */
	particle_property_halo2_color(&definition->color, inputs->values, rgb);
	tint[0] = particle_property_halo2_scalar(&definition->alpha, inputs->values) * color[0];
	tint[1] = rgb[0];
	tint[2] = rgb[1];
	tint[3] = rgb[2];
	if (definition->flags & PARTICLE_RENDER_HALO2_COLOR_MASK)
	{
		/* K: doubled, so a middle grey changes almost nothing */
		tint[1] = (real)((particle->color >> 16) & 0xFF) / 255.0f * tint[1] * 2.0f;
		tint[2] = (real)((particle->color >> 8) & 0xFF) / 255.0f * tint[2] * 2.0f;
		tint[3] = (real)(particle->color & 0xFF) / 255.0f * tint[3] * 2.0f;
	}
	tint[1] = color[1] * tint[1];
	tint[2] = color[2] * tint[2];
	tint[3] = color[3] * tint[3];
	for (channel = 0; channel < 4; channel++)
		tint[channel] = tint[channel] < 0.0f ? 0.0f : tint[channel] > 1.0f ? 1.0f : tint[channel];
	/* K pack_color4f: alpha on top */
	packed = ((unsigned long)lrintf(tint[0] * 255.0f) << 24) | ((unsigned long)lrintf(tint[1] * 255.0f) << 16) |
		((unsigned long)lrintf(tint[2] * 255.0f) << 8) | (unsigned long)lrintf(tint[3] * 255.0f);
	if ((definition->flags >> _particle_halo2_fixed_quad_bit) & 1)
	{
		particle_render_halo2_encode_uv(definition->texture_bounds, particle_render_halo2_flip(definition, particle), current_uv);
		memcpy(next_uv, current_uv, sizeof(next_uv));
		memcpy(quad, definition->quad, sizeof(quad));
	}
	else
	{
		real current[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
		real next[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
		real pivot[2] = { 0.5f, 0.5f };
		real current_inverse_width, current_inverse_height, next_inverse_width, next_inverse_height;
		real aspect_x = 1.0f, aspect_y = 1.0f;
		real inverse_width, inverse_height, width, x, y, x0, y0, x1, y1;
		long flip;

		if (context->bitmap && context->bitmap->kind == PARTICLE_RENDER_HALO2_BITMAP_KIND_SPRITES)
		{
			if ((definition->flags >> _particle_halo2_random_sequence_bit) & 1)
			{
				long count = definition->sequence_count < 1 ? 1 : definition->sequence_count;
				long index = particle->random_seeds[1] % count + definition->first_sequence;

				if (index > context->bitmap->sequences.count - 1)
					index = context->bitmap->sequences.count - 1;
				if (index < 0)
					index = 0;
				context->sequence = TAG_BLOCK_HALO2_GET(&context->bitmap->sequences, index, struct bitmap_sequence_halo2);
			}
			if (context->sequence && context->sequence->sprites.count > 0)
			{
				long sprite_count = context->sequence->sprites.count;
				long intervals = ((definition->flags >> _particle_halo2_stops_at_last_frame_bit) & 1) ? sprite_count - 1 :
					sprite_count;
				real frame = particle_property_halo2_scalar(&definition->frame, inputs->values) * (real)intervals;
				long index = (long)floorf(frame);
				struct bitmap_sprite_halo2 const *current_sprite = TAG_BLOCK_HALO2_GET(&context->sequence->sprites,
					((index % sprite_count) + sprite_count) % sprite_count, struct bitmap_sprite_halo2);
				struct bitmap_sprite_halo2 const *next_sprite = TAG_BLOCK_HALO2_GET(&context->sequence->sprites,
					(((index + 1) % sprite_count) + sprite_count) % sprite_count, struct bitmap_sprite_halo2);

				if (current_sprite && next_sprite)
				{
					if (!((definition->flags >> _particle_halo2_without_frame_blend_bit) & 1))
						blend = frame - (real)index;
					memcpy(current, current_sprite->bounds, sizeof(current));
					memcpy(next, next_sprite->bounds, sizeof(next));
					pivot[0] = particle_render_halo2_lerp(current_sprite->pivot[0], next_sprite->pivot[0], blend);
					pivot[1] = particle_render_halo2_lerp(current_sprite->pivot[1], next_sprite->pivot[1], blend);
				}
			}
		}
		/* K: the current frame's longer side 1; only the next frame's
		shorter axis blends */
		current_inverse_width = 1.0f / (current[1] - current[0]);
		current_inverse_height = 1.0f / (current[3] - current[2]);
		next_inverse_width = 1.0f / (next[1] - next[0]);
		next_inverse_height = 1.0f / (next[3] - next[2]);
		flip = particle_render_halo2_flip(definition, particle);
		if (current[1] - current[0] > current[3] - current[2])
			aspect_y = (current[3] - current[2]) * current_inverse_width;
		else
			aspect_x = (current[1] - current[0]) * current_inverse_height;
		if (next[1] - next[0] > next[3] - next[2])
			aspect_y = particle_render_halo2_lerp(aspect_y, (next[3] - next[2]) * next_inverse_width, blend);
		else
			aspect_x = particle_render_halo2_lerp(aspect_x, (next[1] - next[0]) * next_inverse_height, blend);
		/* K: the pivot in quad coordinates (-1..1 across the frame), the quad
		placed so the pivot is at the particle */
		inverse_width = particle_render_halo2_lerp(current_inverse_width, next_inverse_width, blend);
		inverse_height = particle_render_halo2_lerp(current_inverse_height, next_inverse_height, blend);
		width = context->aspect_ratio * aspect_x;
		particle_render_halo2_encode_uv(current, flip, current_uv);
		particle_render_halo2_encode_uv(next, flip, next_uv);
		x = inverse_width * pivot[0] * 2.0f - 1.0f;
		y = inverse_height * pivot[1] * 2.0f - 1.0f;
		x0 = (-1.0f - x) * width;
		y0 = (-1.0f - y) * aspect_y;
		x1 = (1.0f - x) * width;
		y1 = (1.0f - y) * aspect_y;
		quad[0] = x0;
		quad[1] = y0;
		quad[2] = x1 - x0;
		quad[3] = y1 - y0;
	}
	if ((definition->flags >> _particle_halo2_quarter_turn_bit) & 1)
		angle += PARTICLE_RENDER_HALO2_HALF_PI;
	particle_render_halo2_draw_quad(position, velocity,
		particle_property_halo2_scalar(&definition->size, inputs->values) * scale, angle, packed, blend, current_uv, next_uv,
		quad);
}

/* K particle_render_sprite_pass (particle_render_passes.cpp @retail
0x2243c0): a location's particles as sprites in a pass of the prt3's
shader */
static void particle_render_halo2_sprite_pass(
	long tag_index,
	long system_index,
	struct particle_system_halo2 *system,
	struct particle_location_halo2 *location,
	long stage,
	long pass)
{
	struct particle_definition_halo2 const *definition = cache_files_halo2_tag_get(PARTICLE_HALO2_GROUP_TAG, tag_index);
	struct material_shader_data_halo2 const *first_shader;
	struct shader_input_context_halo2 input_context;
	struct particle_sprite_context_halo2 context;
	struct particle_input_cache_halo2 inputs;
	short const *bitmap_table;

	if (!definition || definition->shaders.count <= 0 ||
		!(first_shader = TAG_BLOCK_HALO2_GET(&definition->shaders, 0, struct material_shader_data_halo2)))
	{
		return;
	}
	/* K render_context_initialize, the system's inputs by name */
	memset(&input_context, 0, sizeof(input_context));
	input_context.object_index = system_index;
	input_context.read_function_value = particle_render_halo2_shader_input;
	input_context.tints[0] = input_context.tints[1] = input_context.tints[2] = input_context.tints[3] = 0xFFFFFFFFUL;
	shaders_halo2_input_context_set(&input_context);
	if (!particle_render_halo2_bind_sprite_pass(tag_index, first_shader, (long)definition->shader_variant, stage, pass))
	{
		particle_render_halo2_globals.counts.passes_missing++;
		shaders_halo2_input_context_set(NULL);
		return;
	}
	context.definition = definition;
	context.aspect_ratio = 1.0f;
	context.bitmap = NULL;
	context.sequence = NULL;
	/* K: the first entry of the shader's index table picks the bitmap; its
	first image gives the aspect ratio */
	bitmap_table = TAG_BLOCK_HALO2_GET(&first_shader->bitmap_index_table, 0, short);
	if (bitmap_table && *bitmap_table != NONE)
	{
		struct material_bitmap_halo2 const *slot = TAG_BLOCK_HALO2_GET(&first_shader->bitmaps, *bitmap_table,
			struct material_bitmap_halo2);

		if (slot && slot->bitmap_tag_index != NONE)
		{
			struct bitmap_element_halo2 const *first_bitmap;

			context.bitmap = cache_files_halo2_tag_get(PARTICLE_RENDER_HALO2_BITMAP_GROUP_TAG, slot->bitmap_tag_index);
			if (context.bitmap && context.bitmap->sequences.count > 0)
			{
				context.sequence = TAG_BLOCK_HALO2_GET(&context.bitmap->sequences,
					definition->first_sequence % context.bitmap->sequences.count, struct bitmap_sequence_halo2);
			}
			if (!context.bitmap || context.bitmap->bitmaps.count <= 0 || !(first_bitmap = bitmaps_halo2_element(context.bitmap, 0)))
			{
				shaders_halo2_input_context_set(NULL);
				return;
			}
			if (first_bitmap->width != first_bitmap->height)
				context.aspect_ratio = (real)first_bitmap->width / (real)first_bitmap->height;
		}
	}
	particle_input_cache_halo2_clear(&inputs);
	inputs.system = system;
	inputs.location = location;
	particle_input_cache_halo2_ensure(&inputs, definition->input_mask & PARTICLE_INPUTS_HALO2_SHARED);
	particle_location_halo2_visit_particles(&inputs, system, location, particle_render_halo2_on_sprite_draw, &context);
	particle_render_halo2_globals.counts.locations_drawn++;
	shaders_halo2_input_context_set(NULL);
}

/* K particle_system_draw_with_cluster_fog (@retail 0x174f80) with K
c_particle_interface::render: planar fog off for this draw where the
system's cluster lacks the view's fog */
static void particle_render_halo2_draw_with_cluster_fog(
	long system_index,
	long location_index,
	long stage,
	long pass)
{
	struct particle_system_halo2 *system = particle_system_halo2_get(system_index);
	struct particle_location_halo2 *location = particle_location_halo2_get(location_index);
	struct effect_particle_system_definition_halo2 *definition;
	boolean has_fog;

	if (!system || !location || !(definition = particle_system_halo2_find_definition(system)))
		return;
	has_fog = fog_halo2_cluster_has_fog(system->location.cluster_index, particle_render_halo2_globals.fog.plane_tag_index);
	if (!has_fog)
		fog_halo2_set_vertex_constants(&particle_render_halo2_globals.fog, FALSE);
	if (cache_files_halo2_tag_is_group(definition->particle_tag_index, PARTICLE_HALO2_GROUP_TAG))
	{
		particle_render_halo2_sprite_pass(definition->particle_tag_index, system_index, system, location, stage, pass);
	}
	else
	{
		/* (K particle_render_model_pass: not yet) */
		particle_render_halo2_globals.counts.models_skipped++;
		if (!particle_render_halo2_globals.logged_model)
		{
			particle_render_halo2_globals.logged_model = TRUE;
			shaders_halo2_refused("particles: a particle model (%s) isn't drawn yet",
				cache_files_halo2_tag_name(definition->particle_tag_index));
		}
	}
	if (!has_fog)
		fog_halo2_set_vertex_constants(&particle_render_halo2_globals.fog, TRUE);
}

/* K particle_on_transparent_draw (@retail 0x173c90) */
static void particle_render_halo2_on_transparent_draw(
	void const *payload)
{
	struct particle_render_request_halo2 request;

	memcpy(&request, payload, sizeof(request));
	particle_render_halo2_draw_with_cluster_fog(request.system_index, request.location_index, _render_mode_halo2_transparent, 0);
}

/* the prt3's or PRTM's shader data (K particle_get_tag_interface's
shader_reference) */
static struct material_shader_data_halo2 const *particle_render_halo2_material(
	long tag_index)
{
	if (cache_files_halo2_tag_is_group(tag_index, PARTICLE_HALO2_GROUP_TAG))
	{
		struct particle_definition_halo2 const *particle = cache_files_halo2_tag_get(PARTICLE_HALO2_GROUP_TAG, tag_index);

		return particle ? TAG_BLOCK_HALO2_GET(&particle->shaders, 0, struct material_shader_data_halo2) : NULL;
	}
	if (cache_files_halo2_tag_is_group(tag_index, PARTICLE_MODEL_HALO2_GROUP_TAG))
	{
		struct particle_model_definition_halo2 const *model = cache_files_halo2_tag_get(PARTICLE_MODEL_HALO2_GROUP_TAG, tag_index);
		struct material_shader_halo2 const *shader = model && model->render_shader.index != NONE ?
			cache_files_halo2_tag_get(0x73686164UL /* shad */, model->render_shader.index) : NULL;

		return shader && shader->data ? tag_block_halo2_element((struct tag_block_halo2 const *)&shader->data_count, 0,
			(long)sizeof(struct material_shader_data_halo2)) : NULL;
	}
	return NULL;
}

/* K particle_system_queue_tree (@retail 0x174420) for the world pass (not
first person, not camera relative, not forced): each location the view
sees queued at its place, biased along the view */
static void particle_render_halo2_queue_tree(
	long system_index)
{
	struct particle_system_halo2 *system = particle_system_halo2_get(system_index);
	struct effect_particle_system_definition_halo2 *definition;
	struct visibility_halo2_result const *visible = visibility_halo2_camera_result();
	long child_index;

	if (!system)
		return;
	definition = particle_system_halo2_find_definition(system);
	if (definition && particle_render_halo2_material(definition->particle_tag_index) &&
		!((definition->flags >> _effect_particle_system_halo2_is_hidden_bit) & 1))
	{
		unsigned long stage_mask;
		real bias = (real)definition->sort_depth_bias * PARTICLE_RENDER_HALO2_SORT_DEPTH_UNIT;
		long location_index = system->first_location_index;

		shaders_halo2_material_pass_variant(particle_render_halo2_material(definition->particle_tag_index), 0, 0, 0,
			&stage_mask);
		while (location_index != NONE)
		{
			struct particle_location_halo2 *location = particle_location_halo2_get(location_index);
			boolean draw = TRUE;
			real_point3d position;

			if (!location)
				break;
			if (location->for_first_person)
			{
				/* K: seen, so the simulation keeps its particles */
				location->last_visible_frame = particles_halo2_frame_number();
				location_index = location->next_index;
				continue;
			}
			{
				long cluster = system->location.cluster_index;
				boolean in_sky = (system->flags >> _particle_system_halo2_is_in_sky_bit) & 1;
				boolean cluster_in_view = cluster >= 0 && cluster < 512 && visible &&
					((visible->cluster_bits[cluster >> 5] >> (cluster & 31)) & 1);

				if (((definition->flags >> _effect_particle_system_halo2_ignores_cluster_visibility_bit) & 1) ||
					cluster_in_view || in_sky)
				{
					/* (ours: K's sphere test against the clusters' view volumes
					isn't made; a location in a seen cluster passes) */
					if (!in_sky)
					{
						real dx = location->position.x - particle_render_halo2_globals.position[0];
						real dy = location->position.y - particle_render_halo2_globals.position[1];
						real dz = location->position.z - particle_render_halo2_globals.position[2];

						draw = particle_system_halo2_distance_fade(definition, (real)sqrt(dz * dz + dy * dy + dx * dx)) > 0.0f;
					}
					location->last_visible_frame = particles_halo2_frame_number();
				}
				position = location->position;
			}
			if (draw)
			{
				position.x += particle_render_halo2_globals.forward[0] * bias;
				position.y += particle_render_halo2_globals.forward[1] * bias;
				position.z += particle_render_halo2_globals.forward[2] * bias;
				if (stage_mask & (1UL << _render_mode_halo2_transparent))
				{
					struct particle_render_request_halo2 request;

					request.system_index = system_index;
					request.location_index = location_index;
					if (transparent_queue_halo2_add(PARTICLE_RENDER_HALO2_TRANSPARENT_TYPE, &position, 0.0f, NULL,
						particle_render_halo2_on_transparent_draw, &request, (long)sizeof(request)))
					{
						particle_render_halo2_globals.counts.locations_queued++;
					}
				}
				if (stage_mask & ~(1UL << _render_mode_halo2_transparent))
				{
					/* (K render_queue_add_material: the other stages, not yet) */
					particle_render_halo2_globals.counts.material_skipped++;
					if (!particle_render_halo2_globals.logged_material)
					{
						particle_render_halo2_globals.logged_material = TRUE;
						shaders_halo2_refused("particles: %s draws in stages %08lx, only the transparent one is drawn yet",
							cache_files_halo2_tag_name(definition->particle_tag_index), stage_mask);
					}
				}
			}
			location_index = location->next_index;
		}
	}
	for (child_index = system->first_child_index; child_index != NONE;)
	{
		struct particle_system_halo2 *child = particle_system_halo2_get(child_index);

		if (!child)
			break;
		particle_render_halo2_queue_tree(child_index);
		child_index = child->next_index;
	}
}

/* ---------- public code */

void particle_render_halo2_view_begin(
	struct rasterizer_halo2_camera const *view,
	struct fog_state_halo2 const *fog)
{
	real const *forward = view->forward;
	real const *up = view->up;

	particle_render_halo2_globals.has_view = TRUE;
	memcpy(particle_render_halo2_globals.position, view->position, sizeof(particle_render_halo2_globals.position));
	memcpy(particle_render_halo2_globals.forward, forward, sizeof(particle_render_halo2_globals.forward));
	memcpy(particle_render_halo2_globals.up, up, sizeof(particle_render_halo2_globals.up));
	/* K: left = up x forward */
	particle_render_halo2_globals.left[0] = up[1] * forward[2] - up[2] * forward[1];
	particle_render_halo2_globals.left[1] = up[2] * forward[0] - up[0] * forward[2];
	particle_render_halo2_globals.left[2] = up[0] * forward[1] - up[1] * forward[0];
	particle_render_halo2_globals.fog = *fog;
	/* K g_render_frame_number a frame on, and the camera that fades the
	particles (particles_halo2.c) */
	particles_halo2_frame_advance();
	particles_halo2_view_set(view->position, view->forward, view->up, 1.0f);
}

/* K particle_systems_queue_for_view (@retail 0x174220), the world pass:
the roots whose cluster the view sees, with their children */
long particle_render_halo2_queue_for_view(
	void)
{
	struct visibility_halo2_result const *visible = visibility_halo2_camera_result();
	long before = particle_render_halo2_globals.counts.locations_queued;
	long index;

	if (!particle_render_halo2_globals.has_view)
		return 0;
	if (halo2_mcc_loaded())
	{
		/* (the sprite's vertex program is MCC's bytecode: no program of ours
		yet. Every sprite goes through one vrtx, particle, at the quad
		entries 7 and 8 (K particle_sprite_bind_shader_pass); the Xbox's are
		51 and 63 instructions. With this skip lifted, every location fails
		there, as a pass missing) */
		if (!particle_render_halo2_globals.logged_mcc)
		{
			particle_render_halo2_globals.logged_mcc = TRUE;
			shaders_halo2_refused("particles: not drawn on MCC maps yet (the sprite vertex program is MCC's)");
		}
		return 0;
	}
	for (index = particle_systems_halo2_next_index(NONE); index != NONE; index = particle_systems_halo2_next_index(index))
	{
		struct particle_system_halo2 *system = particle_system_halo2_get(index);
		struct effect_particle_system_definition_halo2 *definition;
		long cluster;

		if (!system || !(definition = particle_system_halo2_find_definition(system)))
			continue;
		cluster = system->location.cluster_index;
		if (cluster != NONE && system->parent_particle_index == NONE && system->first_location_index != NONE &&
			(((definition->flags >> _effect_particle_system_halo2_ignores_cluster_visibility_bit) & 1) ||
				(visible && cluster >= 0 && cluster < 512 && ((visible->cluster_bits[cluster >> 5] >> (cluster & 31)) & 1))))
		{
			particle_render_halo2_queue_tree(index);
		}
	}
	return particle_render_halo2_globals.counts.locations_queued - before;
}

struct particle_render_halo2_statistics const *particle_render_halo2_statistics(
	void)
{
	return &particle_render_halo2_globals.counts;
}

void particle_render_halo2_dispose(
	void)
{
	memset(&particle_render_halo2_globals, 0, sizeof(particle_render_halo2_globals));
}

#endif
