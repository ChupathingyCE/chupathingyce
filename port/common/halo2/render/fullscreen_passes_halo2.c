/*
FULLSCREEN_PASSES_HALO2.C

Halo 2's screen passes (halo2_render.h): the render targets read as
textures, the screen quad (a rectangle in pixels with up to four textures,
drawn as immediate vertices with the render globals' screen_filter vertex
shader), and what is drawn with it: the fog's screen pass (the flat fog, the
first layer's depth ramp over the depth buffer read as color) and the
filters, the blur and the bloom.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/fullscreen_passes.cpp: screen_quad_draw (@retail 0x34420),
screen_quad_set_target_states, screen_quad_draw_textures (@retail 0x34a90),
screen_quad_default_vertex (@retail 0x254c0), render_target_copy
(@retail 0x351a0), fog_layers_draw (@retail 0x25d50), fog_flat_begin
(@retail 0x26520), fog_layers_begin (@retail 0x25e50),
depth_ramp_set_pixel_shader (@retail 0x3a5c0), fog_layers_vertex
(@retail 0x26710);
K/src/rendering/render_lights_shadows_sky.cpp:
screen_quad_get_vertex_position (@retail 0x2ba30 area),
screen_quad_get_vertex_attribute (@retail 0x34100);
K/src/rendering/render_device.cpp: surface_select_with_viewport
(@retail 0x14bc0), texture_stage_bind_render_target (@retail 0x14f60),
texture_stage_set_sampling_mode, screen_effects_draw (@retail 0x13870);
K/src/rendering/render_targets.cpp: render_targets_initialize
(@retail 0x1d770), render_target_get_size;
K/src/rendering/render_filters_and_visibility.cpp: configure_filter_textures,
blur_shader_set (@retail 0x20f30), render_filter_blur (@retail 0x211a0),
render_filter_bloom (@retail 0x214f0);
K/include/rendering/pixel_shader_words.h, screen_quad_parameters.h,
render_targets.h.

Ours: the targets are our device's (the back buffer, and textures made as
render targets); the quarter-size targets are a quarter of our screen's
width (halo_screen_width: 213 on a 16:9 display, Kirk's 160 on 4:3).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "halo2_render.h"
#include "rasterizer/rasterizer_halo2.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

/* K pixel_shader_words.h */
enum
{
	_combiner_zero = 0,
	_combiner_constant0 = 1,
	_combiner_constant1 = 2,
	_combiner_vertex_color = 4,
	_combiner_second_vertex_color = 5,
	_combiner_texture0 = 8,
	_combiner_texture1 = 9,
	_combiner_texture2 = 10,
	_combiner_texture3 = 11,
	_combiner_temporary0 = 12,
	_combiner_temporary1 = 13,
	_combiner_product_ef = 15,

	k_combiner_alpha = 0x10,
	k_combiner_inverted = 0x20,
	k_combiner_expanded = 0x40,
	k_combiner_signed = 0xC0,

	_combiner_one = _combiner_zero | k_combiner_inverted,
	_combiner_minus_one = _combiner_zero | k_combiner_expanded,

	k_combiner_result_doubled = 0x10000,
	k_combiner_result_quadrupled = 0x20000,
	k_combiner_result_halved = 0x30000,

	k_combiner_constants_per_stage = 0x1000 | 0x10000,
	k_combiner_choose_by_high_bit = 0x100,
	k_combiner_dot_product = 0x2000,
	k_combiner_second_dot_product = 0x1000,
	k_combiner_choose_product = 0x4000,
	k_combiner_subtract_half = 0x80,
	k_combiner_red_mask = 0xFF0000,
	k_combiner_green_mask = 0xFF00,
	k_combiner_alpha_shift = 24,

	k_texture_modes_first_only = 1,
	k_texture_modes_all_four = 1 | (1 << 5) | (1 << 10) | (1 << 15),
};
#define COMBINER_SUM_TO(destination) ((unsigned long)(destination) << 8)
#define COMBINER_PRODUCT_TO(destination) ((unsigned long)(destination) << 4)
#define COMBINER_SECOND_PRODUCT_TO(destination) ((unsigned long)(destination))

/* K fullscreen_passes.cpp: a depth ramp maps a span of the scene's depths
(in the W-buffer's units, the far plane's 1) to a fade from 0 to 1 */
#define FULLSCREEN_HALO2_DEPTH_RAMP_UNITS 65536.0f
#define FULLSCREEN_HALO2_DEPTH_RAMP_SLOPE_SCALE 256.0f
#define FULLSCREEN_HALO2_DEPTH_RAMP_FOG_SLOPE_LIMIT 64.0f
#define FULLSCREEN_HALO2_DEPTH_RAMP_WEATHER_SLOPE_LIMIT 128.0f
/* K e_depth_ramp_mode: the two drawn here */
enum
{
	_depth_ramp_halo2_layered_fog,
	_depth_ramp_halo2_weather,
};
enum
{
	FULLSCREEN_HALO2_DEPTH_RAMP_FRACTION_BITS = 8,
	FULLSCREEN_HALO2_DEPTH_RAMP_FRACTION_MASK = 0xFF,
	FULLSCREEN_HALO2_DEPTH_RAMP_BYTE_MAXIMUM = 255,
	/* K k_depth_ramp_one_alpha_step, k_depth_ramp_fraction_inputs,
	k_depth_ramp_whole_inputs: the borrow between the two parts */
	FULLSCREEN_HALO2_DEPTH_RAMP_ONE_ALPHA_STEP = 0x1000000,
};
#define FULLSCREEN_HALO2_DEPTH_RAMP_FRACTION_INPUTS 0xCC202D20UL
#define FULLSCREEN_HALO2_DEPTH_RAMP_WHOLE_INPUTS 0xDD202DF1UL

enum
{
	/* K k_screen_quad_max_attribute, k_screen_quad_corner_count */
	SCREEN_QUAD_HALO2_MAXIMUM_ATTRIBUTE = 15,
	SCREEN_QUAD_HALO2_CORNERS = 4,
	SCREEN_QUAD_HALO2_TEXTURES = 4, /* K k_screen_quad_texture_count */
	/* K e_screen_quad_attribute */
	_screen_quad_halo2_position = 0,
	_screen_quad_halo2_first_texture = 1,
	_screen_quad_halo2_fourth_texture = 4,
	_screen_quad_halo2_plain_coordinates = 5,
	/* K k_color_write_all */
	FULLSCREEN_HALO2_COLOR_WRITE_ALL = 0x01010101,
	/* K _global_vertex_shader_screen_filter, _weather_layer */
	FULLSCREEN_HALO2_SCREEN_FILTER = 12,
	FULLSCREEN_HALO2_WEATHER_LAYER = 21,
	/* K _vertex_constant_weather_offsets (vertex_inputs.h) */
	FULLSCREEN_HALO2_WEATHER_OFFSETS = -75,
	/* K k_color_write_rgb */
	FULLSCREEN_HALO2_COLOR_WRITE_RGB = 0x00010101,
	/* K k_blend_factor_inverse_target_color (render_state_cache.h) */
	FULLSCREEN_HALO2_INVERSE_TARGET_COLOR = 0x307,
};

/* K k_maximum_depth */
#define FULLSCREEN_HALO2_MAXIMUM_DEPTH 16777215.0f
/* K render_device.cpp k_bloom_blur_passes, k_bloom_blur_falloff;
render_filters_and_visibility.cpp k_default_blur_alpha_boost */
#define FULLSCREEN_HALO2_BLOOM_BLUR_PASSES 3.992f
#define FULLSCREEN_HALO2_BLOOM_BLUR_FALLOFF 0.25f
#define FULLSCREEN_HALO2_DEFAULT_BLUR_ALPHA_BOOST 0.4f

#define FULLSCREEN_HALO2_PIN(x, low, high) ((x) < (low) ? (low) : (x) > (high) ? (high) : (x))

/* K s_screen_quad_parameters */
struct screen_quad_parameters_halo2
{
	real depth;
	real distortion;
	real offsets[SCREEN_QUAD_HALO2_TEXTURES][2];
	real scales[SCREEN_QUAD_HALO2_TEXTURES][2];
	real weights[SCREEN_QUAD_HALO2_TEXTURES];
	real low;
	real high;
	real scale;
	long count;
};

/* ---------- globals */

static struct
{
	/* K g_render_targets' quarter-size pair (render_targets_initialize:
	160 by 120, linear) */
	D3DTexture *quarter_textures[2];
	D3DSurface *quarter_surfaces[2];
	long quarter_width, quarter_height;
	boolean quarter_failed;
	/* K g_frame_buffer_textures: a texture header over the back buffer's
	memory, as Halo 1's render_primary (rasterizer_set_target_as_texture) */
	D3DTexture frame_buffer_texture;
	/* K g_render_targets[_render_target_depth_as_color]: a header over the
	frame buffer's depth, read as color (D3DCOMMON_PORT_DEPTH_AS_COLOR) */
	D3DTexture depth_texture;
	/* K g_texture_stage_dimensions: each stage's render target's size */
	long stage_widths[4];
	long stage_heights[4];
	/* K g_render_view_storage.camera's rectangle and g_render_clip_distances */
	struct rasterizer_halo2_camera view;
	boolean view_set;
	boolean vertex_shader_failed;
	boolean layers_logged;
	boolean depth_logged;
	long draws;
} fullscreen_halo2_globals;

/* ---------- private code */

/* K pack_color4f (color_packing.cpp): alpha, red, green, blue, each rounded */
static unsigned long fullscreen_halo2_pack_color4f(
	real alpha,
	real red,
	real green,
	real blue)
{
	return (((unsigned long)lrintf(alpha * 255.0f) & 0xFF) << 24) | (((unsigned long)lrintf(red * 255.0f) & 0xFF) << 16) |
		(((unsigned long)lrintf(green * 255.0f) & 0xFF) << 8) | ((unsigned long)lrintf(blue * 255.0f) & 0xFF);
}

static boolean fullscreen_halo2_quarter_targets(
	void)
{
	long index;

	if (fullscreen_halo2_globals.quarter_textures[1])
		return TRUE;
	if (fullscreen_halo2_globals.quarter_failed)
		return FALSE;
	{
		long width, height;

		rasterizer_halo2_screen_size(&width, &height);
		fullscreen_halo2_globals.quarter_width = width / 4;
		fullscreen_halo2_globals.quarter_height = height / 4;
	}
	for (index = 0; index < 2; index++)
	{
		if (D3DDevice_CreateTexture((UINT)fullscreen_halo2_globals.quarter_width, (UINT)fullscreen_halo2_globals.quarter_height,
			1, D3DUSAGE_RENDERTARGET, D3DFMT_LIN_A8R8G8B8, D3DPOOL_DEFAULT, &fullscreen_halo2_globals.quarter_textures[index]) < 0 ||
			!fullscreen_halo2_globals.quarter_textures[index] ||
			D3DTexture_GetSurfaceLevel(fullscreen_halo2_globals.quarter_textures[index], 0,
				&fullscreen_halo2_globals.quarter_surfaces[index]) < 0 || !fullscreen_halo2_globals.quarter_surfaces[index])
		{
			fullscreen_halo2_globals.quarter_failed = TRUE;
			platform_log("halo2 engine: the quarter-size targets can't be made; no bloom");
			return FALSE;
		}
	}
	return TRUE;
}

/* K render_target_get_size */
static boolean fullscreen_halo2_target_size(
	long target,
	long *width,
	long *height)
{
	switch (target)
	{
	case _render_target_halo2_frame_buffer:
	case _render_target_halo2_depth_as_color:
		rasterizer_halo2_screen_size(width, height);
		return TRUE;
	case _render_target_halo2_quarter_size_first:
	case _render_target_halo2_quarter_size_second:
		if (fullscreen_halo2_quarter_targets())
		{
			*width = fullscreen_halo2_globals.quarter_width;
			*height = fullscreen_halo2_globals.quarter_height;
			return TRUE;
		}
		break;
	}
	*width = 0;
	*height = 0;
	return FALSE;
}

/* (ours) the stages' sampler states the screen passes change, kept and put
back after them: the passes of the next frame's structure set only their
addressing (shaders_halo2_pass_apply), not yet K's whole sampler state */
static D3DTEXTURESTAGESTATETYPE const fullscreen_halo2_kept_states[] =
{
	D3DTSS_ADDRESSU, D3DTSS_ADDRESSV, D3DTSS_ADDRESSW, D3DTSS_MAGFILTER, D3DTSS_MINFILTER, D3DTSS_MIPFILTER, D3DTSS_ALPHAKILL,
};
#define FULLSCREEN_HALO2_KEPT_STATES ((long)(sizeof(fullscreen_halo2_kept_states) / sizeof(fullscreen_halo2_kept_states[0])))

static void fullscreen_halo2_states_keep(
	DWORD kept[4][FULLSCREEN_HALO2_KEPT_STATES])
{
	long stage, i;

	for (stage = 0; stage < 4; stage++)
	{
		for (i = 0; i < FULLSCREEN_HALO2_KEPT_STATES; i++)
			kept[stage][i] = D3D__TextureState[stage][fullscreen_halo2_kept_states[i]];
	}
}

static void fullscreen_halo2_states_restore(
	DWORD const kept[4][FULLSCREEN_HALO2_KEPT_STATES])
{
	long stage, i;

	for (stage = 0; stage < 4; stage++)
	{
		for (i = 0; i < FULLSCREEN_HALO2_KEPT_STATES; i++)
			D3DDevice_SetTextureStageState((DWORD)stage, fullscreen_halo2_kept_states[i], kept[stage][i]);
		D3DDevice_SetTexture((DWORD)stage, NULL);
	}
}

/* K surface_select_with_viewport (render_device.cpp @retail 0x14bc0): the
target to draw into, the frame buffer's depth with it if asked, and its
viewport (the view's rectangle on the frame buffer, the whole surface on
the others) */
void fullscreen_halo2_target_select(
	long target,
	boolean use_depth)
{
	D3DSurface *surface = NULL;
	D3DSurface *depth = NULL;
	D3DSurface *back_buffer = NULL;
	D3DVIEWPORT8 viewport;

	if (use_depth)
		depth = rasterizer_halo2_frame_buffer_depth();
	switch (target)
	{
	case _render_target_halo2_frame_buffer:
		D3DDevice_GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back_buffer);
		surface = back_buffer;
		break;
	case _render_target_halo2_quarter_size_first:
	case _render_target_halo2_quarter_size_second:
		if (fullscreen_halo2_quarter_targets())
			surface = fullscreen_halo2_globals.quarter_surfaces[target - _render_target_halo2_quarter_size_first];
		/* (K gives these the frame buffer's depth, which is another size
		here: none) */
		depth = NULL;
		break;
	}
	if (surface)
		D3DDevice_SetRenderTarget(surface, depth);
	if (target == _render_target_halo2_frame_buffer && fullscreen_halo2_globals.view_set)
	{
		viewport.X = (DWORD)fullscreen_halo2_globals.view.left;
		viewport.Y = (DWORD)fullscreen_halo2_globals.view.top;
		viewport.Width = (DWORD)(fullscreen_halo2_globals.view.right - fullscreen_halo2_globals.view.left);
		viewport.Height = (DWORD)(fullscreen_halo2_globals.view.bottom - fullscreen_halo2_globals.view.top);
	}
	else
	{
		long width, height;

		fullscreen_halo2_target_size(target, &width, &height);
		viewport.X = 0;
		viewport.Y = 0;
		viewport.Width = (DWORD)width;
		viewport.Height = (DWORD)height;
	}
	viewport.MinZ = 0.0f;
	viewport.MaxZ = 1.0f;
	D3DDevice_SetViewport(&viewport);
	if (back_buffer)
		D3DResource_Release((D3DResource *)back_buffer);
}

/* K texture_stage_bind_render_target (render_device.cpp @retail 0x14f60):
a target as a stage's texture, and its size for the quad's coordinates */
void fullscreen_halo2_bind_target(
	long stage,
	long target)
{
	struct D3DBaseTexture *texture = NULL;

	fullscreen_halo2_target_size(target, &fullscreen_halo2_globals.stage_widths[stage],
		&fullscreen_halo2_globals.stage_heights[stage]);
	switch (target)
	{
	case _render_target_halo2_frame_buffer:
		{
			D3DSurface *back_buffer = NULL;

			D3DDevice_GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back_buffer);
			if (back_buffer)
			{
				/* (Halo 1's RASTERIZER_TARGET_RENDER_PRIMARY_COMMON and
				_FORMAT: linear A8R8G8B8, one level, the back buffer's size) */
				fullscreen_halo2_globals.frame_buffer_texture.Common = 0x00040001UL;
				fullscreen_halo2_globals.frame_buffer_texture.Data = back_buffer->Data;
				fullscreen_halo2_globals.frame_buffer_texture.Lock = 0;
				fullscreen_halo2_globals.frame_buffer_texture.Format = 0x00011229UL;
				fullscreen_halo2_globals.frame_buffer_texture.Size = back_buffer->Size;
				D3DResource_Release((D3DResource *)back_buffer);
				texture = (struct D3DBaseTexture *)&fullscreen_halo2_globals.frame_buffer_texture;
			}
		}
		break;
	case _render_target_halo2_quarter_size_first:
	case _render_target_halo2_quarter_size_second:
		if (fullscreen_halo2_quarter_targets())
			texture = (struct D3DBaseTexture *)fullscreen_halo2_globals.quarter_textures[target - _render_target_halo2_quarter_size_first];
		break;
	case _render_target_halo2_depth_as_color:
		{
			D3DSurface *depth = rasterizer_halo2_frame_buffer_depth();

			if (depth)
			{
				/* (ours: the device reads it as the Xbox's W-buffer bytes,
				xdk_d3d8.h's D3DCOMMON_PORT_DEPTH_AS_COLOR, once
				D3DDevice_PortDepthAsColorBegin said it can) */
				fullscreen_halo2_globals.depth_texture.Common = 0x00040001UL | D3DCOMMON_PORT_DEPTH_AS_COLOR;
				fullscreen_halo2_globals.depth_texture.Data = depth->Data;
				fullscreen_halo2_globals.depth_texture.Lock = 0;
				fullscreen_halo2_globals.depth_texture.Format = 0x00011229UL;
				fullscreen_halo2_globals.depth_texture.Size = depth->Size;
				texture = (struct D3DBaseTexture *)&fullscreen_halo2_globals.depth_texture;
			}
		}
		break;
	}
	D3DDevice_SetTexture((DWORD)stage, (D3DBaseTexture *)texture);
}

/* K texture_stage_set_sampling_mode's clamps: linear or point, no mips */
static void fullscreen_halo2_sampler_clamp(
	long stage,
	DWORD filter)
{
	D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
	D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
	D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
	D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_MAGFILTER, filter);
	D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_MINFILTER, filter);
	D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_MIPFILTER, D3DTEXF_NONE);
}

/* K configure_filter_textures: one target on all four stages, clamped and
smoothed */
static void fullscreen_halo2_filter_textures(
	long source)
{
	long stage;

	for (stage = 0; stage < 4; stage++)
	{
		fullscreen_halo2_bind_target(stage, source);
		fullscreen_halo2_sampler_clamp(stage, D3DTEXF_LINEAR);
	}
}

/* K screen_quad_get_vertex_position (render_lights_shadows_sky.cpp): the
rectangle's point in pixels, its depth buffer value and its linear depth
(W) for a distance, both at most k_maximum_depth */
static void fullscreen_halo2_vertex_position(
	real const *rectangle,
	real const *fractions,
	real *out,
	real distance)
{
	real near_distance = fullscreen_halo2_globals.view.near_distance;
	real far_distance = fullscreen_halo2_globals.view.far_distance;
	real scale = far_distance / (far_distance - near_distance);
	real z = (scale * distance - near_distance * scale) / distance * FULLSCREEN_HALO2_MAXIMUM_DEPTH;
	real w = distance / far_distance * FULLSCREEN_HALO2_MAXIMUM_DEPTH;

	out[0] = (rectangle[1] - rectangle[0]) * fractions[0] + rectangle[0];
	out[1] = (rectangle[3] - rectangle[2]) * fractions[1] + rectangle[2];
	out[2] = FULLSCREEN_HALO2_PIN(z, 0.0f, FULLSCREEN_HALO2_MAXIMUM_DEPTH);
	out[3] = FULLSCREEN_HALO2_PIN(w, 0.0f, FULLSCREEN_HALO2_MAXIMUM_DEPTH);
}

/* K screen_quad_get_vertex_attribute (render_lights_shadows_sky.cpp
@retail 0x34100): the position, or a texture's coordinates (shifted by
half the distortion toward its corner, scaled into the texture and moved
to its window), or the plain coordinates */
static boolean fullscreen_halo2_vertex_attribute(
	long attribute,
	real const *rectangle,
	real const *coordinates,
	real *out,
	void const *context)
{
	struct screen_quad_parameters_halo2 const *parameters = context;
	long index = attribute - _screen_quad_halo2_first_texture;
	real center_x = (rectangle[0] + rectangle[1]) * 0.5f;
	real center_y = (rectangle[2] + rectangle[3]) * 0.5f;

	switch (attribute)
	{
	case _screen_quad_halo2_position:
		fullscreen_halo2_vertex_position(rectangle, coordinates, out, parameters->depth);
		out[0] *= parameters->scale;
		out[1] *= parameters->scale;
		return TRUE;
	case _screen_quad_halo2_first_texture:
	case _screen_quad_halo2_first_texture + 1:
	case _screen_quad_halo2_first_texture + 2:
	case _screen_quad_halo2_fourth_texture:
		if (index >= parameters->count)
			return FALSE;
		out[0] = (rectangle[1] - rectangle[0]) * coordinates[0] + rectangle[0];
		out[1] = (rectangle[3] - rectangle[2]) * coordinates[1] + rectangle[2];
		out[2] = 0.0f;
		out[3] = 1.0f;
		{
			real x_sign = index & 1 ? 0.5f : -0.5f;
			real y_sign = index & ~1 ? 0.5f : -0.5f;

			if (parameters->weights[index] != 0.0f)
			{
				real weight = parameters->weights[index];

				if (parameters->low != parameters->high)
				{
					real x = coordinates[0] * 2.0f - 1.0f;
					real y = coordinates[1] * 2.0f - 1.0f;
					real radius = (real)sqrt(FULLSCREEN_HALO2_PIN(y * y + x * x, 0.0f, 1.0f));
					real fraction = FULLSCREEN_HALO2_PIN((radius - parameters->low) / (parameters->high - parameters->low), 0.0f, 1.0f);

					weight *= fraction;
				}
				out[0] = ((parameters->distortion * x_sign + weight * center_x) + (1.0f - weight) * out[0]) *
					parameters->scales[index][0];
				out[1] = ((1.0f - weight) * out[1] + parameters->distortion * y_sign + weight * center_y) *
					parameters->scales[index][1];
			}
			else
			{
				out[0] = (parameters->distortion * x_sign + out[0]) * parameters->scales[index][0];
				out[1] = (parameters->distortion * y_sign + out[1]) * parameters->scales[index][1];
			}
		}
		out[0] += parameters->offsets[index][0];
		out[1] += parameters->offsets[index][1];
		return TRUE;
	case _screen_quad_halo2_plain_coordinates:
		out[0] = coordinates[0];
		out[1] = coordinates[1];
		return TRUE;
	default:
		return FALSE;
	}
}

/* K screen_quad_default_vertex (fullscreen_passes.cpp @retail 0x254c0) */
static boolean fullscreen_halo2_default_vertex(
	long attribute,
	real const *bounds,
	real const *t,
	real *out,
	void const *context)
{
	(void)context;
	switch (attribute)
	{
	case _screen_quad_halo2_position:
		fullscreen_halo2_vertex_position(bounds, t, out, 1.0f);
		return TRUE;
	case _screen_quad_halo2_first_texture:
		out[0] = (bounds[1] - bounds[0]) * t[0] + bounds[0];
		out[1] = (bounds[3] - bounds[2]) * t[1] + bounds[2];
		out[2] = 0.0f;
		out[3] = 1.0f;
		return TRUE;
	default:
		return FALSE;
	}
}

/* ---------- public code */

/* K g_render_view_storage.camera and g_render_clip_distances: the view the
quads cover */
void fullscreen_halo2_view_set(
	struct rasterizer_halo2_camera const *view)
{
	fullscreen_halo2_globals.view = *view;
	fullscreen_halo2_globals.view_set = TRUE;
}

/* K screen_quad_draw (fullscreen_passes.cpp @retail 0x34420): a rectangle
(the view's with NULL bounds) as a fan of four corners, each attribute
from vertex (the default's with NULL), the position last since it ends the
vertex. begin FALSE draws nothing. Ours: the current pass's closing
states undone first (K shader_state_reset) */
void fullscreen_halo2_screen_quad_draw(
	boolean (*begin)(void const *context),
	real const *bounds,
	screen_quad_vertex_halo2 vertex,
	void const *context)
{
	static real const corners[SCREEN_QUAD_HALO2_CORNERS * 2] = { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f };
	real default_bounds[4];
	long corner;
	long stage;

	shaders_halo2_reset();
	if (!bounds)
	{
		default_bounds[0] = (real)fullscreen_halo2_globals.view.left;
		default_bounds[1] = (real)fullscreen_halo2_globals.view.right;
		default_bounds[2] = (real)fullscreen_halo2_globals.view.top;
		default_bounds[3] = (real)fullscreen_halo2_globals.view.bottom;
		bounds = default_bounds;
	}
	if (!vertex)
		vertex = fullscreen_halo2_default_vertex;
	if (begin && !begin(context))
		return;
	for (stage = 0; stage < 4; stage++)
		D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_ALPHAKILL, 0);
	D3DDevice_Begin(D3DPT_TRIANGLEFAN);
	for (corner = 0; corner < SCREEN_QUAD_HALO2_CORNERS; corner++)
	{
		long attribute;

		for (attribute = SCREEN_QUAD_HALO2_MAXIMUM_ATTRIBUTE; attribute >= 0; attribute--)
		{
			real out[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

			if (vertex(attribute, bounds, corners + corner * 2, out, context))
				D3DDevice_SetVertexData4f(!attribute ? D3DVSDE_VERTEX : (INT)attribute, out[0], out[1], out[2], out[3]);
		}
	}
	D3DDevice_End();
	fullscreen_halo2_globals.draws++;
}

/* K screen_quad_set_target_states (fullscreen_passes.cpp): the target
(NONE keeps it), the blend (NONE keeps it, off for 0), the color mask, the
depth test in W if asked (nearer pixels for a negative depth), no depth
bias, alpha test, culling or stencil, and the screen_filter vertex shader */
static boolean fullscreen_halo2_target_states(
	long target,
	long blend,
	unsigned long color_write,
	boolean use_depth,
	boolean depth_write,
	real depth)
{
	if (target != NONE)
		fullscreen_halo2_target_select(target, use_depth);
	if (blend == _fullscreen_blend_halo2_off)
		D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, color_write);
	/* (ours: our depth buffer is a Z buffer; D3DZB_USEW's W test is the
	same comparison here) */
	D3DDevice_SetRenderState(D3DRS_ZENABLE, use_depth ? TRUE : FALSE);
	D3DDevice_SetRenderState(D3DRS_ZBIAS, 0);
	D3DDevice_SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	D3DDevice_SetRenderState(D3DRS_STENCILENABLE, FALSE);
	if (use_depth)
	{
		D3DDevice_SetRenderState(D3DRS_ZFUNC, depth < 0.0f ? D3DCMP_GREATER : D3DCMP_LESSEQUAL);
		D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, depth_write);
	}
	else
	{
		D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
	}
	if (!shaders_halo2_global_vertex_shader_select(FULLSCREEN_HALO2_SCREEN_FILTER, 0, 0, NULL))
	{
		if (!fullscreen_halo2_globals.vertex_shader_failed)
			platform_log("halo2 engine: the render globals' screen_filter vertex shader can't be made; no screen passes");
		fullscreen_halo2_globals.vertex_shader_failed = TRUE;
		return FALSE;
	}
	return TRUE;
}

/* K screen_quad_draw_textures (fullscreen_passes.cpp @retail 0x34a90): a
rectangle (the whole target, or the view's) with count textures, the
target's pixels mapped into each texture (the stages' targets' sizes), the
samples distortion pixels apart */
void fullscreen_halo2_draw_textures(
	long target,
	long blend,
	unsigned long color_write,
	boolean use_depth,
	boolean depth_write,
	real depth,
	real distortion,
	real scale,
	long count,
	boolean full_surface)
{
	struct screen_quad_parameters_halo2 parameters;
	long width = 0, height = 0;
	real bounds[4];
	long i;

	fullscreen_halo2_target_size(target != NONE ? target : _render_target_halo2_frame_buffer, &width, &height);
	if (width <= 0 || height <= 0)
		return;
	if (full_surface)
	{
		bounds[0] = 0.0f;
		bounds[2] = 0.0f;
		bounds[1] = (real)width;
		bounds[3] = (real)height;
	}
	else
	{
		bounds[0] = (real)fullscreen_halo2_globals.view.left;
		bounds[2] = (real)fullscreen_halo2_globals.view.top;
		bounds[1] = (real)fullscreen_halo2_globals.view.right;
		bounds[3] = (real)fullscreen_halo2_globals.view.bottom;
	}
	memset(&parameters, 0, sizeof(parameters));
	parameters.depth = depth >= 0.0f ? depth : -depth;
	parameters.distortion = distortion;
	for (i = 0; i < count && i < SCREEN_QUAD_HALO2_TEXTURES; i++)
	{
		parameters.scales[i][0] = (real)fullscreen_halo2_globals.stage_widths[i] / (real)width;
		parameters.scales[i][1] = (real)fullscreen_halo2_globals.stage_heights[i] / (real)height;
	}
	parameters.scale = scale;
	parameters.count = count;
	if (fullscreen_halo2_target_states(target, blend, color_write, use_depth, depth_write, depth))
		fullscreen_halo2_screen_quad_draw(NULL, bounds, fullscreen_halo2_vertex_attribute, &parameters);
}

/* K blur_shader_set (render_filters_and_visibility.cpp @retail 0x20f30):
four samples averaged a pixel; brightness_weight favors the brighter, and
the mean alpha is raised by 1 + alpha_boost */
static void fullscreen_halo2_blur_shader_set(
	real brightness_weight,
	real alpha_boost)
{
	D3DPIXELSHADERDEF program;
	unsigned long stage_count = 3;
	unsigned long outputs;
	unsigned long unscaled_output = COMBINER_SUM_TO(_combiner_temporary0);
	unsigned long alpha_inputs;
	unsigned long alpha_outputs;

	memset(&program, 0, sizeof(program));
	program.PSTextureModes = k_texture_modes_all_four;
	brightness_weight = FULLSCREEN_HALO2_PIN(brightness_weight, 0.0f, 1.0f);
	alpha_boost = FULLSCREEN_HALO2_PIN(alpha_boost, 0.0f, 1.0f);
	if (alpha_boost > 0.0f)
	{
		real factor = FULLSCREEN_HALO2_PIN((alpha_boost + 1.0f) * 0.5f, 0.0f, 1.0f);

		program.PSConstant1[2] = (unsigned long)lrintf(factor * 255.0f) << 24;
		alpha_inputs = PS_COMBINERINPUTS(_combiner_temporary0 | k_combiner_alpha, _combiner_constant1 | k_combiner_alpha,
			_combiner_temporary1 | k_combiner_alpha, _combiner_constant1 | k_combiner_alpha);
		alpha_outputs = unscaled_output;
	}
	else
	{
		alpha_inputs = PS_COMBINERINPUTS(_combiner_temporary0 | k_combiner_alpha, _combiner_one,
			_combiner_temporary1 | k_combiner_alpha, _combiner_one);
		alpha_outputs = COMBINER_SUM_TO(_combiner_temporary0) | k_combiner_result_halved;
	}
	/* K blur_shader_set_alpha_stages */
	outputs = COMBINER_SUM_TO(_combiner_temporary0) | k_combiner_result_halved;
	program.PSAlphaInputs[0] = PS_COMBINERINPUTS(_combiner_texture0 | k_combiner_alpha, _combiner_one,
		_combiner_texture1 | k_combiner_alpha, _combiner_one);
	program.PSAlphaOutputs[0] = outputs;
	program.PSAlphaInputs[1] = PS_COMBINERINPUTS(_combiner_texture2 | k_combiner_alpha, _combiner_one,
		_combiner_texture3 | k_combiner_alpha, _combiner_one);
	program.PSAlphaOutputs[1] = COMBINER_SUM_TO(_combiner_temporary1) | k_combiner_result_halved;
	program.PSAlphaInputs[2] = alpha_inputs;
	program.PSAlphaOutputs[2] = alpha_outputs;
	program.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS(0, 0, _combiner_temporary0 | k_combiner_alpha, 0);
	if (brightness_weight > 0.0f)
	{
		unsigned long pixel = fullscreen_halo2_pack_color4f(0.0f, brightness_weight, brightness_weight, brightness_weight);

		program.PSConstant0[1] = pixel;
		program.PSConstant0[4] = pixel;
		program.PSConstant0[7] = pixel;
		program.PSRGBInputs[0] = PS_COMBINERINPUTS(_combiner_texture0, _combiner_one, _combiner_texture1, _combiner_minus_one);
		program.PSRGBOutputs[0] = COMBINER_SUM_TO(_combiner_temporary0) | k_combiner_result_quadrupled;
		program.PSRGBInputs[1] = PS_COMBINERINPUTS(_combiner_temporary0 | k_combiner_signed, _combiner_constant0, _combiner_one, _combiner_one);
		program.PSRGBOutputs[1] = outputs;
		program.PSRGBInputs[2] = PS_COMBINERINPUTS(_combiner_temporary0, _combiner_texture0,
			_combiner_temporary0 | k_combiner_inverted, _combiner_texture1);
		program.PSRGBOutputs[2] = unscaled_output;
		program.PSRGBInputs[3] = PS_COMBINERINPUTS(_combiner_texture2, _combiner_one, _combiner_texture3, _combiner_minus_one);
		program.PSRGBOutputs[3] = COMBINER_SUM_TO(_combiner_temporary1) | k_combiner_result_quadrupled;
		program.PSRGBInputs[4] = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_signed, _combiner_constant0, _combiner_one, _combiner_one);
		program.PSRGBOutputs[4] = COMBINER_SUM_TO(_combiner_temporary1) | k_combiner_result_halved;
		program.PSRGBInputs[5] = PS_COMBINERINPUTS(_combiner_temporary1, _combiner_texture2,
			_combiner_temporary1 | k_combiner_inverted, _combiner_texture3);
		program.PSRGBOutputs[5] = COMBINER_SUM_TO(_combiner_temporary1);
		program.PSRGBInputs[6] = PS_COMBINERINPUTS(_combiner_temporary0, _combiner_one, _combiner_temporary1, _combiner_minus_one);
		program.PSRGBOutputs[6] = COMBINER_SUM_TO(_combiner_vertex_color) | k_combiner_result_quadrupled;
		program.PSRGBInputs[7] = PS_COMBINERINPUTS(_combiner_vertex_color | k_combiner_signed, _combiner_constant0, _combiner_one, _combiner_one);
		program.PSRGBOutputs[7] = COMBINER_SUM_TO(_combiner_vertex_color) | k_combiner_result_halved;
		program.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(_combiner_vertex_color, _combiner_temporary0, _combiner_temporary1, 0);
		stage_count = 8;
	}
	else
	{
		program.PSRGBInputs[0] = PS_COMBINERINPUTS(_combiner_texture0, _combiner_one, _combiner_texture1, _combiner_one);
		program.PSRGBOutputs[0] = outputs;
		program.PSRGBInputs[1] = PS_COMBINERINPUTS(_combiner_texture2, _combiner_one, _combiner_texture3, _combiner_one);
		program.PSRGBOutputs[1] = COMBINER_SUM_TO(_combiner_temporary1) | k_combiner_result_halved;
		program.PSRGBInputs[2] = PS_COMBINERINPUTS(_combiner_temporary0, _combiner_one, _combiner_temporary1, _combiner_one);
		program.PSRGBOutputs[2] = outputs;
		program.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(0, 0, 0, _combiner_temporary0);
	}
	program.PSCombinerCount = stage_count | k_combiner_constants_per_stage;
	D3DDevice_SetPixelShaderProgram(&program);
}

/* K render_filter_blur (render_filters_and_visibility.cpp @retail 0x211a0):
passes of four samples from the corners of a square distortion pixels wide
(growing by 1 + falloff a pass, a fractional last pass narrower), drawn
between target and alternate (NONE: the source); the target with the
result */
static long fullscreen_halo2_filter_blur(
	long source,
	real passes,
	real distortion,
	real falloff,
	long target,
	long alternate,
	boolean configure,
	boolean full_surface,
	real brightness_weight,
	real alpha_boost)
{
	real pass = 0.0f;

	if (alternate == NONE)
		alternate = source;
	if (configure)
		fullscreen_halo2_blur_shader_set(brightness_weight, alpha_boost);
	if (passes > 0.0f)
	{
		real growth = (1.0f - falloff) + falloff * 2.0f;

		do
		{
			real fraction = FULLSCREEN_HALO2_PIN(passes - pass, 0.0f, 1.0f);

			if (fraction > 0.0f)
			{
				fullscreen_halo2_filter_textures(source);
				fullscreen_halo2_draw_textures(target, _fullscreen_blend_halo2_off, FULLSCREEN_HALO2_COLOR_WRITE_ALL, FALSE,
					FALSE, 1.0f, fraction * distortion, 1.0f, 4, full_surface);
				source = target;
				target = alternate;
				alternate = source;
			}
			distortion *= growth;
			pass += 1.0f;
		} while (pass < passes);
	}
	return source;
}

/* K render_filter_bloom (render_filters_and_visibility.cpp @retail
0x214f0): the view shrunk to a quarter keeping four times the color above
the threshold, blurred, and added to the view scaled by strength (blend:
weaker where the view is already bright). Ours: no cutscene overrides yet
(K g_bloom_overrides, only while a cutscene plays), and the bloom mask is
never started (K g_bloom_mask_pass_started is only ever cleared) */
void fullscreen_halo2_filter_bloom(
	real passes,
	real brightness_threshold,
	real strength,
	real falloff,
	real brightness_weight,
	boolean blend,
	boolean discard_destination)
{
	real composite_alpha = 1.0f;
	real blur_alpha_boost = FULLSCREEN_HALO2_DEFAULT_BLUR_ALPHA_BOOST;
	boolean mask_started = FALSE;
	D3DPIXELSHADERDEF program;
	long filtered;
	DWORD kept[4][FULLSCREEN_HALO2_KEPT_STATES];

	passes = passes > 0.0f ? passes : 0.0f;
	brightness_threshold = FULLSCREEN_HALO2_PIN(brightness_threshold, 0.0f, 1.0f);
	strength = FULLSCREEN_HALO2_PIN(strength, 0.0f, 1.0f);
	falloff = FULLSCREEN_HALO2_PIN(falloff, 0.0f, 1.0f);
	brightness_weight = FULLSCREEN_HALO2_PIN(brightness_weight, 0.0f, 1.0f);
	composite_alpha = FULLSCREEN_HALO2_PIN(composite_alpha, 0.0f, 1.0f);
	blur_alpha_boost = FULLSCREEN_HALO2_PIN(blur_alpha_boost, 0.0f, 1.0f);
	if (!(strength > 0.0f || composite_alpha > 0.0f) || !fullscreen_halo2_quarter_targets())
		return;
	fullscreen_halo2_states_keep(kept);
	/* the shrink to a quarter: four times the excess color, about a
	quarter of the mask */
	fullscreen_halo2_filter_textures(_render_target_halo2_frame_buffer);
	memset(&program, 0, sizeof(program));
	program.PSTextureModes = k_texture_modes_all_four;
	program.PSCombinerCount = 4 | k_combiner_constants_per_stage;
	program.PSAlphaInputs[0] = PS_COMBINERINPUTS(_combiner_texture0 | k_combiner_alpha, _combiner_one,
		_combiner_texture1 | k_combiner_alpha, _combiner_one);
	program.PSAlphaOutputs[0] = COMBINER_SUM_TO(_combiner_temporary0) | k_combiner_result_halved;
	program.PSAlphaInputs[1] = PS_COMBINERINPUTS(_combiner_texture2 | k_combiner_alpha, _combiner_one,
		_combiner_texture3 | k_combiner_alpha, _combiner_one);
	program.PSAlphaOutputs[1] = COMBINER_SUM_TO(_combiner_temporary1) | k_combiner_result_halved;
	program.PSAlphaInputs[2] = PS_COMBINERINPUTS(_combiner_temporary0 | k_combiner_alpha, _combiner_one,
		_combiner_temporary1 | k_combiner_alpha, _combiner_one);
	program.PSAlphaOutputs[2] = COMBINER_SUM_TO(_combiner_temporary0) | k_combiner_result_halved;
	program.PSRGBInputs[0] = PS_COMBINERINPUTS(_combiner_texture0, _combiner_one, _combiner_texture1, _combiner_one);
	program.PSRGBOutputs[0] = COMBINER_SUM_TO(_combiner_temporary0) | k_combiner_result_halved;
	program.PSRGBInputs[1] = PS_COMBINERINPUTS(_combiner_texture2, _combiner_one, _combiner_texture3, _combiner_one);
	program.PSRGBOutputs[1] = COMBINER_SUM_TO(_combiner_temporary1) | k_combiner_result_halved;
	program.PSRGBInputs[2] = PS_COMBINERINPUTS(_combiner_temporary0, _combiner_one, _combiner_temporary1, _combiner_one);
	program.PSRGBOutputs[2] = COMBINER_SUM_TO(_combiner_temporary0) | k_combiner_result_halved;
	/* the fourth stage: the mask by an eighth, doubled; the color less the
	threshold, quadrupled */
	program.PSConstant0[3] = fullscreen_halo2_pack_color4f(0.125f, brightness_threshold, brightness_threshold, brightness_threshold);
	program.PSRGBInputs[3] = PS_COMBINERINPUTS(_combiner_temporary0, _combiner_one, _combiner_constant0, _combiner_minus_one);
	program.PSRGBOutputs[3] = COMBINER_SUM_TO(_combiner_temporary1) | k_combiner_result_quadrupled;
	program.PSAlphaInputs[3] = PS_COMBINERINPUTS(_combiner_temporary0 | k_combiner_alpha,
		_combiner_constant0 | k_combiner_alpha, 0, 0);
	program.PSAlphaOutputs[3] = COMBINER_SUM_TO(_combiner_temporary1) | k_combiner_result_doubled;
	/* the final stage: A * B + D with B the product E * F (zero: the
	alpha of the final constant 0), so D, the color above the threshold;
	G the reduced mask once the mask pass started, else zero */
	program.PSFinalCombinerConstant0 = 0;
	program.PSFinalCombinerInputsABCD = ((mask_started ? (unsigned long)(_combiner_temporary0 | k_combiner_alpha) : 0) << 24) |
		PS_COMBINERINPUTS(0, _combiner_product_ef, 0, _combiner_temporary1);
	program.PSFinalCombinerInputsEFG = ((mask_started ? (unsigned long)(_combiner_temporary1 | k_combiner_alpha) : 0) |
		PS_COMBINERINPUTS(0, _combiner_temporary0, _combiner_constant0 | k_combiner_alpha, 0)) << 8;
	D3DDevice_SetPixelShaderProgram(&program);
	fullscreen_halo2_draw_textures(_render_target_halo2_quarter_size_first, _fullscreen_blend_halo2_off,
		FULLSCREEN_HALO2_COLOR_WRITE_ALL, FALSE, FALSE, 1.0f, 0.5f, 1.0f, 4, FALSE);
	/* the blur passes across the small picture */
	filtered = fullscreen_halo2_filter_blur(_render_target_halo2_quarter_size_first, passes, 1.0f, falloff,
		_render_target_halo2_quarter_size_second, NONE, TRUE, FALSE, brightness_weight, blur_alpha_boost);
	/* the glow added to the view: twice the glow times strength (plus twice
	the mask times composite_alpha once it was drawn), blend scaling it by
	one minus the view's color; the view kept unless discarded */
	fullscreen_halo2_bind_target(0, filtered);
	fullscreen_halo2_sampler_clamp(0, D3DTEXF_LINEAR);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_SRCBLEND, blend ? FULLSCREEN_HALO2_INVERSE_TARGET_COLOR : D3DBLEND_ONE);
	D3DDevice_SetRenderState(D3DRS_DESTBLEND, discard_destination ? D3DBLEND_ZERO : D3DBLEND_ONE);
	D3DDevice_SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	memset(&program, 0, sizeof(program));
	program.PSTextureModes = k_texture_modes_first_only;
	program.PSCombinerCount = 1 | k_combiner_constants_per_stage;
	program.PSConstant0[0] = fullscreen_halo2_pack_color4f(composite_alpha, strength, strength, strength);
	program.PSRGBOutputs[0] = COMBINER_SUM_TO(_combiner_temporary0) | k_combiner_result_doubled;
	program.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(0, 0, 0, _combiner_temporary0);
	program.PSRGBInputs[0] = (mask_started ? (unsigned long)(_combiner_constant0 | k_combiner_alpha) : 0) |
		PS_COMBINERINPUTS(_combiner_texture0, _combiner_constant0, _combiner_texture0 | k_combiner_alpha, 0);
	D3DDevice_SetPixelShaderProgram(&program);
	fullscreen_halo2_draw_textures(_render_target_halo2_frame_buffer, NONE, FULLSCREEN_HALO2_COLOR_WRITE_ALL, FALSE,
		FALSE, 1.0f, 0.0f, 1.0f, 1, FALSE);
	/* back to the main target with its depth */
	fullscreen_halo2_target_select(_render_target_halo2_frame_buffer, TRUE);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
	fullscreen_halo2_states_restore((DWORD const (*)[FULLSCREEN_HALO2_KEPT_STATES])kept);
}

/* K screen_effects_draw's bloom (render_device.cpp @retail 0x13870): the
passes and falloff it gives render_filter_bloom, no brightness weight,
blended, the view kept (a frame with lens flares) */
void fullscreen_halo2_bloom_draw(
	real strength,
	real threshold)
{
	if (strength > 0.0f)
	{
		fullscreen_halo2_filter_bloom(FULLSCREEN_HALO2_BLOOM_BLUR_PASSES, threshold, strength,
			FULLSCREEN_HALO2_BLOOM_BLUR_FALLOFF, 0.0f, TRUE, FALSE);
	}
}

/* ---------- the fog's screen pass */

/* K fog_layers_begin's and fog_flat_begin's blend (fullscreen_passes.cpp):
the source by D3DRS_BLENDCOLOR's color (k_pixel32_rgb_mask: its color one,
its alpha zero), the destination by one minus the source's alpha */
#define FULLSCREEN_HALO2_RGB_MASK 0x00FFFFFFUL

/* the render states the fog's screen pass changes, kept and put back after
it (ours: the later modes' passes set only their own, and K leaves them to
its state cache) */
static D3DRENDERSTATETYPE const fullscreen_halo2_fog_kept_states[] =
{
	D3DRS_COLORWRITEENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP, D3DRS_BLENDCOLOR,
	D3DRS_ALPHATESTENABLE, D3DRS_CULLMODE, D3DRS_STENCILENABLE, D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ZFUNC, D3DRS_ZBIAS,
};
#define FULLSCREEN_HALO2_FOG_KEPT_STATES \
	((long)(sizeof(fullscreen_halo2_fog_kept_states) / sizeof(fullscreen_halo2_fog_kept_states[0])))

/* K g_fullscreen_pass_depth: the distance the fog's rectangle lies at. K's
g_render_far_depth (k_maximum_depth, past any far plane) puts it at the
depth buffer's farthest */
static real fullscreen_halo2_fog_pass_depth;

/* K fog_layers_vertex (fullscreen_passes.cpp @retail 0x26710): a corner's
position at the pass's depth, the second and third textures' coordinates
the two layers' depth ramps, the first and fourth the screen's pixels */
static boolean fullscreen_halo2_fog_layers_vertex(
	long attribute,
	real const *bounds,
	real const *t,
	real *out,
	void const *context)
{
	struct fog_state_halo2 const *fog = context;
	real far_distance = fullscreen_halo2_globals.view.far_distance;

	if (fullscreen_halo2_fog_pass_depth <= 0.0f)
		fullscreen_halo2_fog_pass_depth = FULLSCREEN_HALO2_MAXIMUM_DEPTH;
	switch (attribute)
	{
	case _screen_quad_halo2_position:
		/* (ours: at or past the far plane the rectangle is put nearer and
		its depth made the farthest by the viewport, fullscreen_halo2_
		fog_depth_apply: our device has no D3DRS_DEPTHCLIPCONTROL clamp and
		would clip it) */
		fullscreen_halo2_vertex_position(bounds, t, out,
			fullscreen_halo2_fog_pass_depth < far_distance ? fullscreen_halo2_fog_pass_depth : 1.0f);
		return TRUE;
	case _screen_quad_halo2_first_texture + 1:
	case _screen_quad_halo2_first_texture + 2:
		{
			boolean first = attribute == _screen_quad_halo2_first_texture + 1;
			real start = first ? fog->first_layer_start : fog->second_layer_start;
			real span = (first ? fog->first_layer_end : fog->second_layer_end) - start;
			/* (K k_real_epsilon) */
			real scale = 1.0f / (0.0001f > span ? 0.0001f : span);

			out[0] = far_distance * scale;
			out[1] = 0.0f;
			out[2] = 0.0f - start * scale;
			out[3] = 0.0f;
			return TRUE;
		}
	case _screen_quad_halo2_first_texture:
	case _screen_quad_halo2_fourth_texture:
		out[0] = (bounds[1] - bounds[0]) * t[0] + bounds[0];
		out[1] = (bounds[3] - bounds[2]) * t[1] + bounds[2];
		out[2] = 0.0f;
		out[3] = 1.0f;
		return TRUE;
	default:
		return FALSE;
	}
}

/* (ours) the viewport's depth range for the fog's rectangle: 1 to 1 where
it lies at or past the far plane (K's far depth, where the Xbox clamps it),
as the sky is drawn (render_model_halo2.c); else the whole range. The view
on the frame buffer */
static void fullscreen_halo2_fog_depth_apply(
	void)
{
	D3DVIEWPORT8 viewport;

	viewport.X = (DWORD)fullscreen_halo2_globals.view.left;
	viewport.Y = (DWORD)fullscreen_halo2_globals.view.top;
	viewport.Width = (DWORD)(fullscreen_halo2_globals.view.right - fullscreen_halo2_globals.view.left);
	viewport.Height = (DWORD)(fullscreen_halo2_globals.view.bottom - fullscreen_halo2_globals.view.top);
	viewport.MinZ = fullscreen_halo2_fog_pass_depth < fullscreen_halo2_globals.view.far_distance ? 0.0f : 1.0f;
	viewport.MaxZ = 1.0f;
	D3DDevice_SetViewport(&viewport);
}

/* K fog_flat_begin (fullscreen_passes.cpp @retail 0x26520): the flat fog
(the fog's third layer, with no distance range; the plane's color already
in it inside plane fog) as one color over the view, drawn only if it has
an amount. The rectangle lies at the far depth, so the depth test leaves
everything nearer alone */
static boolean fullscreen_halo2_fog_flat_begin(
	void const *context)
{
	struct fog_state_halo2 const *fog = context;
	D3DPIXELSHADERDEF program;

	fullscreen_halo2_fog_pass_depth = FULLSCREEN_HALO2_MAXIMUM_DEPTH;
	if (!(fog->flat_amount > 0.0f))
		return FALSE;
	fullscreen_halo2_target_select(_render_target_halo2_frame_buffer, TRUE);
	fullscreen_halo2_fog_depth_apply();
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, FULLSCREEN_HALO2_COLOR_WRITE_ALL);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_SRCBLEND, D3DBLEND_CONSTANTCOLOR);
	D3DDevice_SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	D3DDevice_SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	D3DDevice_SetRenderState(D3DRS_BLENDCOLOR, FULLSCREEN_HALO2_RGB_MASK);
	D3DDevice_SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	D3DDevice_SetRenderState(D3DRS_STENCILENABLE, FALSE);
	/* (ours: our depth buffer is a Z buffer; K's D3DZB_USEW test is the
	same comparison) */
	D3DDevice_SetRenderState(D3DRS_ZENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	D3DDevice_SetRenderState(D3DRS_ZBIAS, 0);
	memset(&program, 0, sizeof(program));
	program.PSCombinerCount = 1 | k_combiner_constants_per_stage;
	program.PSFinalCombinerConstant0 = fullscreen_halo2_pack_color4f(fog->flat_amount, fog->flat_color[0], fog->flat_color[1],
		fog->flat_color[2]);
	program.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(_combiner_constant0, _combiner_one, 0, 0);
	program.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS(0, 0, _combiner_constant0 | k_combiner_alpha, 0);
	D3DDevice_SetPixelShaderProgram(&program);
	if (!shaders_halo2_global_vertex_shader_select(FULLSCREEN_HALO2_SCREEN_FILTER, 0, 0, NULL))
	{
		if (!fullscreen_halo2_globals.vertex_shader_failed)
			platform_log("halo2 engine: the render globals' screen_filter vertex shader can't be made; no screen passes");
		fullscreen_halo2_globals.vertex_shader_failed = TRUE;
		return FALSE;
	}
	return TRUE;
}

/* K pack_alpha (color_packing.cpp): the alpha byte alone */
static unsigned long fullscreen_halo2_pack_alpha(
	real alpha)
{
	return ((unsigned long)lrintf(alpha * 255.0f) & 0xFF) << 24;
}

/* K FILTER_QUANTIZED_BYTE: rounded down, 0 to 255 */
static long fullscreen_halo2_quantized_byte(
	real value)
{
	long result = (long)floor((double)value);

	return result < 0 ? 0 : result > FULLSCREEN_HALO2_DEPTH_RAMP_BYTE_MAXIMUM ? FULLSCREEN_HALO2_DEPTH_RAMP_BYTE_MAXIMUM : result;
}

/* K filter_output_shift and filter_output_first_shift: a stage's output to
temporary 1, doubled or quadrupled for one part of the slope */
static unsigned long fullscreen_halo2_ramp_shift(
	long exponent,
	long threshold)
{
	return (exponent > threshold + 1 ? k_combiner_result_quadrupled : exponent > threshold ? k_combiner_result_doubled : 0) |
		COMBINER_SUM_TO(_combiner_temporary1);
}

static unsigned long fullscreen_halo2_ramp_first_shift(
	long exponent)
{
	return (exponent > 0 ? k_combiner_result_doubled : 0) | COMBINER_SUM_TO(_combiner_temporary1);
}

/* ours: the depth buffer as a color texture for this pass, if the device
can give it now (the first frames can't: D3DDevice_PortDepthAsColorBegin) */
static boolean fullscreen_halo2_depth_as_color_begin(
	struct fog_state_halo2 const *fog)
{
	/* (the sky writes stencil 255 where it draws: K render_view_passes'
	_stencil_mode_write_255) */
	if (D3DDevice_PortDepthAsColorBegin(fullscreen_halo2_globals.view.near_distance, fullscreen_halo2_globals.view.far_distance,
		fog->is_sky_visible != 0))
	{
		return TRUE;
	}
	if (!fullscreen_halo2_globals.depth_logged)
	{
		fullscreen_halo2_globals.depth_logged = TRUE;
		platform_log("halo2 engine: the depth buffer can't be read as a color texture yet; no fog layers this frame");
	}
	return FALSE;
}

/* K depth_ramp_set_pixel_shader (fullscreen_passes.cpp @retail 0x3a5c0),
its layered fog (_depth_ramp_layered_fog, not centered, shifted or clipped):
the pixel shader that fades the first layer in from low to high (world
distances) by the scene's depth, read from the depth buffer as color, the
flat fog mixed in by the stencil (the sky's pixels). The scene's depth, two
bytes of the W-buffer, less the start's in two parts with a borrow, times
the slope in doublings. FALSE for a range it can't draw (empty, reversed
or too steep); ours: *unreadable TRUE where the device can't read the
depth yet. *depth_out: the start, at least the near plane (where the depth
test is then off) */
static boolean fullscreen_halo2_depth_ramp(
	long mode,
	void const *configuration,
	real low,
	real high,
	real *depth_out,
	boolean *unreadable)
{
	struct fog_state_halo2 const *fog = mode == _depth_ramp_halo2_layered_fog ? configuration : NULL;
	struct fullscreen_halo2_weather_layer const *weather = mode == _depth_ramp_halo2_weather ? configuration : NULL;
	/* (the weather's: clipped to the slope limit, its states its caller's) */
	boolean skip_state = weather != NULL;
	real offset = 0.0f;
	real inverse_distance = 1.0f / fullscreen_halo2_globals.view.far_distance;
	real inverse_span, slope, gain;
	long fixed, whole, fraction, exponent, upper, lower;
	unsigned long fraction_input = _combiner_vertex_color;
	unsigned long whole_input = _combiner_texture0 | k_combiner_alpha;
	D3DPIXELSHADERDEF program;

	low *= inverse_distance;
	high *= inverse_distance;
	/* (layered fog: no magnified range near the camera) */
	low = (real)(long)floor(low * FULLSCREEN_HALO2_DEPTH_RAMP_UNITS) * (1.0f / FULLSCREEN_HALO2_DEPTH_RAMP_UNITS);
	high = (real)(long)floor(high * FULLSCREEN_HALO2_DEPTH_RAMP_UNITS) * (1.0f / FULLSCREEN_HALO2_DEPTH_RAMP_UNITS);
	if (!(high > low))
		return FALSE;
	inverse_span = 1.0f / (high - low);
	if (weather)
	{
		/* (too steep: clipped to the limit, the start kept) */
		if (inverse_span > FULLSCREEN_HALO2_DEPTH_RAMP_WEATHER_SLOPE_LIMIT)
			inverse_span = FULLSCREEN_HALO2_DEPTH_RAMP_WEATHER_SLOPE_LIMIT;
		/* (a start before the camera: neither shifted nor an offset) */
		if (low < 0.0f)
			return FALSE;
	}
	/* (too steep, and neither centered, shifted nor clipped) */
	else if (inverse_span > FULLSCREEN_HALO2_DEPTH_RAMP_FOG_SLOPE_LIMIT)
		return FALSE;
	slope = inverse_span;
	/* layered fog keeps the fade already reached at zero depth */
	if (low < 0.0f)
	{
		real unclamped_offset = 0.0f - slope * low;

		offset = unclamped_offset < 0.0f ? 0.0f : unclamped_offset > 1.0f ? 1.0f : unclamped_offset;
		low = 0.0f;
	}
	if (!skip_state)
	{
	if (!fullscreen_halo2_depth_as_color_begin(fog))
	{
		*unreadable = TRUE;
		return FALSE;
	}
	/* the depth buffer on stage 0, and the common states */
	fullscreen_halo2_target_select(_render_target_halo2_frame_buffer, TRUE);
	fullscreen_halo2_bind_target(0, _render_target_halo2_depth_as_color);
	fullscreen_halo2_sampler_clamp(0, D3DTEXF_POINT);
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, FULLSCREEN_HALO2_COLOR_WRITE_ALL);
	D3DDevice_SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	D3DDevice_SetRenderState(D3DRS_STENCILENABLE, FALSE);
	/* (K also sets D3DRS_DEPTHCLIPCONTROL's clamp: our device has none) */
	if (!shaders_halo2_global_vertex_shader_select(FULLSCREEN_HALO2_SCREEN_FILTER, 0, 0, NULL))
	{
		if (!fullscreen_halo2_globals.vertex_shader_failed)
			platform_log("halo2 engine: the render globals' screen_filter vertex shader can't be made; no screen passes");
		fullscreen_halo2_globals.vertex_shader_failed = TRUE;
		return FALSE;
	}
	}
	/* stages 0 to 3: the scene's depth unpacked, the start subtracted */
	fixed = (long)floor(low * FULLSCREEN_HALO2_DEPTH_RAMP_UNITS);
	whole = fixed >> FULLSCREEN_HALO2_DEPTH_RAMP_FRACTION_BITS;
	fraction = fixed & FULLSCREEN_HALO2_DEPTH_RAMP_FRACTION_MASK;
	if (whole > FULLSCREEN_HALO2_DEPTH_RAMP_BYTE_MAXIMUM)
		fraction = whole = FULLSCREEN_HALO2_DEPTH_RAMP_BYTE_MAXIMUM;
	memset(&program, 0, sizeof(program));
	program.PSTextureModes = k_texture_modes_first_only;
	program.PSCombinerCount = 8 | k_combiner_constants_per_stage | k_combiner_choose_by_high_bit;
	program.PSConstant0[0] = k_combiner_red_mask;
	program.PSConstant1[0] = k_combiner_green_mask;
	program.PSRGBInputs[0] = PS_COMBINERINPUTS(_combiner_texture0, _combiner_constant0, _combiner_texture0, _combiner_constant1);
	program.PSRGBOutputs[0] = COMBINER_PRODUCT_TO(_combiner_vertex_color) | COMBINER_SECOND_PRODUCT_TO(_combiner_second_vertex_color) |
		k_combiner_dot_product | k_combiner_second_dot_product;
	program.PSConstant0[1] = (unsigned long)fraction << k_combiner_alpha_shift;
	program.PSRGBInputs[1] = PS_COMBINERINPUTS(fraction_input, _combiner_one, _combiner_constant0 | k_combiner_alpha, _combiner_minus_one);
	program.PSRGBOutputs[1] = COMBINER_SUM_TO(_combiner_temporary0);
	program.PSAlphaInputs[1] = PS_COMBINERINPUTS(fraction_input, _combiner_one,
		_combiner_constant0 | k_combiner_alpha | k_combiner_subtract_half, _combiner_minus_one);
	program.PSAlphaOutputs[1] = COMBINER_SUM_TO(_combiner_temporary0);
	program.PSConstant0[2] = (unsigned long)whole << k_combiner_alpha_shift;
	program.PSRGBInputs[2] = PS_COMBINERINPUTS(0, 0, _combiner_one, _combiner_one);
	program.PSRGBOutputs[2] = COMBINER_SUM_TO(_combiner_temporary1) | k_combiner_choose_product;
	program.PSAlphaInputs[2] = PS_COMBINERINPUTS(whole_input, _combiner_one, _combiner_constant0 | k_combiner_alpha, _combiner_minus_one);
	program.PSAlphaOutputs[2] = COMBINER_SUM_TO(_combiner_temporary1);
	program.PSConstant0[3] = FULLSCREEN_HALO2_DEPTH_RAMP_ONE_ALPHA_STEP;
	program.PSRGBInputs[3] = FULLSCREEN_HALO2_DEPTH_RAMP_FRACTION_INPUTS;
	program.PSRGBOutputs[3] = COMBINER_SUM_TO(_combiner_temporary0);
	program.PSAlphaInputs[3] = FULLSCREEN_HALO2_DEPTH_RAMP_WHOLE_INPUTS;
	program.PSAlphaOutputs[3] = COMBINER_SUM_TO(_combiner_temporary1);
	/* the slope's doublings */
	exponent = 0;
	while (slope > (real)(1L << exponent))
		exponent++;
	/* the layered fog: stage 0 keeps the stencil (blue) as the flat fog's
	weight; stages 4 to 6 finish the fade, 6 scaling the layer's color and
	opacity by what the flat fog leaves; 7 adds the two opacities, the final
	stage their colors */
	if (fog)
	{
		real amount = FULLSCREEN_HALO2_PIN(fog->first_layer_amount, 0.0f, 1.0f);

		D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
		D3DDevice_SetRenderState(D3DRS_SRCBLEND, D3DBLEND_CONSTANTCOLOR);
		D3DDevice_SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
		D3DDevice_SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
		D3DDevice_SetRenderState(D3DRS_BLENDCOLOR, FULLSCREEN_HALO2_RGB_MASK);
		/* (ours: our depth buffer is a Z buffer; K's D3DZB_USEW test is the
		same comparison) */
		D3DDevice_SetRenderState(D3DRS_ZENABLE, TRUE);
		D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
		D3DDevice_SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
		D3DDevice_SetRenderState(D3DRS_ZBIAS, 0);
		program.PSAlphaInputs[0] = PS_COMBINERINPUTS(_combiner_texture0, _combiner_one, 0, 0);
		program.PSAlphaOutputs[0] = COMBINER_PRODUCT_TO(_combiner_vertex_color);
		program.PSAlphaInputs[4] = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_alpha, _combiner_one,
			_combiner_temporary1 | k_combiner_alpha, 0) | (exponent > 3 ? (unsigned long)_combiner_one : 0);
		program.PSAlphaOutputs[4] = fullscreen_halo2_ramp_shift(exponent, 1);
		gain = 1.0f / (exponent > 5 ? 4.0f : exponent > 4 ? 2.0f : 1.0f);
		gain /= exponent > 0 ? 2.0f : 1.0f;
		gain /= slope / (real)(1L << exponent);
		program.PSConstant1[5] = fullscreen_halo2_pack_alpha(FULLSCREEN_HALO2_PIN(gain * offset, 0.0f, 1.0f));
		program.PSAlphaInputs[5] = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_alpha, _combiner_one,
			_combiner_constant1 | k_combiner_alpha, _combiner_one);
		program.PSAlphaOutputs[5] = fullscreen_halo2_ramp_shift(exponent, 4);
		program.PSConstant0[6] = fullscreen_halo2_pack_color4f(amount,
			FULLSCREEN_HALO2_PIN(fog->first_layer_color[0] * fog->first_layer_amount, 0.0f, 1.0f),
			FULLSCREEN_HALO2_PIN(fog->first_layer_color[1] * fog->first_layer_amount, 0.0f, 1.0f),
			FULLSCREEN_HALO2_PIN(fog->first_layer_color[2] * fog->first_layer_amount, 0.0f, 1.0f));
		upper = fullscreen_halo2_quantized_byte(slope * FULLSCREEN_HALO2_DEPTH_RAMP_SLOPE_SCALE / (real)(1L << exponent));
		lower = fullscreen_halo2_quantized_byte(slope * 0.5f);
		program.PSConstant1[6] = ((unsigned long)upper << k_combiner_alpha_shift) | (unsigned long)lower;
		program.PSRGBInputs[6] = PS_COMBINERINPUTS(_combiner_constant0, _combiner_vertex_color | k_combiner_alpha | k_combiner_inverted,
			_combiner_constant0 | k_combiner_alpha, _combiner_vertex_color | k_combiner_alpha | k_combiner_inverted);
		program.PSRGBOutputs[6] = COMBINER_PRODUCT_TO(_combiner_vertex_color) | COMBINER_SECOND_PRODUCT_TO(_combiner_second_vertex_color);
		program.PSAlphaInputs[6] = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_alpha, _combiner_constant1 | k_combiner_alpha,
			_combiner_temporary0, _combiner_constant1);
		program.PSAlphaOutputs[6] = fullscreen_halo2_ramp_first_shift(exponent);
		program.PSConstant0[7] = fullscreen_halo2_pack_color4f(FULLSCREEN_HALO2_PIN(fog->flat_amount, 0.0f, 1.0f),
			FULLSCREEN_HALO2_PIN(fog->flat_color[0], 0.0f, 1.0f), FULLSCREEN_HALO2_PIN(fog->flat_color[1], 0.0f, 1.0f),
			FULLSCREEN_HALO2_PIN(fog->flat_color[2], 0.0f, 1.0f));
		program.PSAlphaInputs[7] = PS_COMBINERINPUTS(_combiner_constant0 | k_combiner_alpha, _combiner_vertex_color | k_combiner_alpha,
			_combiner_temporary1 | k_combiner_alpha, _combiner_second_vertex_color);
		program.PSAlphaOutputs[7] = COMBINER_SUM_TO(_combiner_temporary0);
		program.PSFinalCombinerConstant0 = program.PSConstant0[7];
		program.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(_combiner_constant0, _combiner_vertex_color | k_combiner_alpha,
			0, _combiner_product_ef);
		program.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_alpha, _combiner_vertex_color,
			_combiner_temporary0 | k_combiner_alpha, 0);
	}
	/* the weather (its blending its caller's): stages 4 and 5 each layer's
	cover from its texture's alpha (or color) by its strength in green, the
	uncovered parts multiplied; 6 and 7 the fade times the whole cover; the
	final stage the cover as opacity, the final color scaled by it */
	else
	{
		unsigned long first = weather->use_texture_alpha ? (_combiner_texture1 | k_combiner_alpha) : _combiner_texture1;
		unsigned long second = weather->use_texture_alpha ? (_combiner_texture2 | k_combiner_alpha) : _combiner_texture2;
		unsigned long third = weather->use_texture_alpha ? (_combiner_texture3 | k_combiner_alpha) : _combiner_texture3;
		real green[3];
		long i;

		for (i = 0; i < 3; i++)
		{
			green[0] = 0.0f;
			green[1] = weather->strengths[i];
			green[2] = 0.0f;
			if (i == 0)
				program.PSConstant0[4] = fog_halo2_pack_color3f(green);
			else if (i == 1)
				program.PSConstant1[4] = fog_halo2_pack_color3f(green);
			else
				program.PSConstant0[5] = fog_halo2_pack_color3f(green);
		}
		program.PSTextureModes = k_texture_modes_all_four;
		program.PSRGBInputs[4] = PS_COMBINERINPUTS(first, _combiner_constant0, second, _combiner_constant1);
		program.PSRGBOutputs[4] = COMBINER_PRODUCT_TO(_combiner_vertex_color) | COMBINER_SECOND_PRODUCT_TO(_combiner_second_vertex_color) |
			k_combiner_dot_product | k_combiner_second_dot_product;
		program.PSAlphaInputs[4] = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_alpha, _combiner_one,
			_combiner_temporary1 | k_combiner_alpha, 0) | (exponent > 3 ? (unsigned long)_combiner_one : 0);
		program.PSAlphaOutputs[4] = fullscreen_halo2_ramp_shift(exponent, 1);
		program.PSRGBInputs[5] = PS_COMBINERINPUTS(_combiner_vertex_color | k_combiner_inverted,
			_combiner_second_vertex_color | k_combiner_inverted, third, _combiner_constant0);
		program.PSRGBOutputs[5] = COMBINER_PRODUCT_TO(_combiner_vertex_color) | COMBINER_SECOND_PRODUCT_TO(_combiner_second_vertex_color) |
			k_combiner_second_dot_product;
		program.PSAlphaInputs[5] = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_alpha, _combiner_one,
			_combiner_temporary1 | k_combiner_alpha, 0) | (exponent > 6 ? (unsigned long)_combiner_one : 0);
		program.PSAlphaOutputs[5] = fullscreen_halo2_ramp_shift(exponent, 4);
		{
			long upper = fullscreen_halo2_quantized_byte(slope * FULLSCREEN_HALO2_DEPTH_RAMP_SLOPE_SCALE / (real)(1L << exponent));
			long lower = fullscreen_halo2_quantized_byte(slope * 0.5f);

			program.PSConstant1[6] = ((unsigned long)upper << k_combiner_alpha_shift) | (unsigned long)lower;
		}
		program.PSRGBInputs[6] = PS_COMBINERINPUTS(_combiner_vertex_color, _combiner_second_vertex_color | k_combiner_inverted, 0, 0);
		program.PSRGBOutputs[6] = COMBINER_PRODUCT_TO(_combiner_temporary1);
		program.PSAlphaInputs[6] = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_alpha, _combiner_constant1 | k_combiner_alpha,
			_combiner_temporary0, _combiner_constant1);
		program.PSAlphaOutputs[6] = fullscreen_halo2_ramp_first_shift(exponent);
		program.PSAlphaInputs[7] = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_alpha, _combiner_temporary1 | k_combiner_inverted,
			0, 0);
		program.PSAlphaOutputs[7] = COMBINER_PRODUCT_TO(_combiner_temporary1);
		program.PSFinalCombinerConstant0 = fog_halo2_pack_color3f(weather->final_color);
		program.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(_combiner_temporary1 | k_combiner_alpha, _combiner_constant0, 0, 0);
		program.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS(0, 0, _combiner_temporary1 | k_combiner_alpha, 0);
	}
	D3DDevice_SetPixelShaderProgram(&program);
	/* the start, at least the near plane (the depth test off there) */
	{
		real depth = fullscreen_halo2_globals.view.far_distance * low;

		if (fullscreen_halo2_globals.view.near_distance >= depth)
		{
			if (!skip_state)
				D3DDevice_SetRenderState(D3DRS_ZENABLE, FALSE);
			depth = fullscreen_halo2_globals.view.near_distance;
		}
		*depth_out = depth;
	}
	return TRUE;
}

/* K fog_layers_begin (fullscreen_passes.cpp @retail 0x25e50): the fog by
depth. With no second layer, the one layer's depth ramp; else (or where the
ramp can't be drawn) K's lookup through the render globals' depth bitmap,
not drawn yet */
static boolean fullscreen_halo2_fog_layers_begin(
	void const *context)
{
	struct fog_state_halo2 const *fog = context;
	boolean unreadable = FALSE;

	if (fog->second_layer_amount == 0.0f)
	{
		if (fullscreen_halo2_depth_ramp(_depth_ramp_halo2_layered_fog, fog, fog->first_layer_start, fog->first_layer_end,
			&fullscreen_halo2_fog_pass_depth, &unreadable))
		{
			fullscreen_halo2_fog_depth_apply();
			return TRUE;
		}
	}
	fullscreen_halo2_fog_pass_depth = FULLSCREEN_HALO2_MAXIMUM_DEPTH;
	if (!unreadable && !fullscreen_halo2_globals.layers_logged)
	{
		fullscreen_halo2_globals.layers_logged = TRUE;
		platform_log("halo2 engine: the fog's layers through the depth lookup bitmap (two layers, or a ramp too steep) "
			"aren't drawn yet");
	}
	return FALSE;
}

/* K fog_layers_draw (fullscreen_passes.cpp @retail 0x25d50): the screen
pass the view's fog asks for, before the fog mode: the layers by depth when
its mode or the plane asks for them, else the flat fog's one color in the
flat and plane modes. Not in the transparent pass (K
g_transparent_objects_rendering: not drawn yet). The pass's screen quads */
long fullscreen_halo2_fog_layers_draw(
	struct fog_state_halo2 const *fog)
{
	long before = fullscreen_halo2_globals.draws;
	DWORD kept[4][FULLSCREEN_HALO2_KEPT_STATES];
	DWORD kept_render[FULLSCREEN_HALO2_FOG_KEPT_STATES];
	long pass = fog_halo2_screen_pass(fog);
	long i;

	if (pass == _fog_screen_pass_halo2_none)
		return 0;
	fullscreen_halo2_states_keep(kept);
	for (i = 0; i < FULLSCREEN_HALO2_FOG_KEPT_STATES; i++)
		kept_render[i] = D3D__RenderState[fullscreen_halo2_fog_kept_states[i]];
	if (pass == _fog_screen_pass_halo2_flat)
		fullscreen_halo2_screen_quad_draw(fullscreen_halo2_fog_flat_begin, NULL, fullscreen_halo2_fog_layers_vertex, fog);
	else
		fullscreen_halo2_screen_quad_draw(fullscreen_halo2_fog_layers_begin, NULL, fullscreen_halo2_fog_layers_vertex, fog);
	/* (K resets D3DRS_DEPTHCLIPCONTROL here: our device has none; the
frame buffer's whole depth range back) */
	fullscreen_halo2_target_select(_render_target_halo2_frame_buffer, TRUE);
	for (i = 0; i < FULLSCREEN_HALO2_FOG_KEPT_STATES; i++)
		D3DDevice_SetRenderState(fullscreen_halo2_fog_kept_states[i], kept_render[i]);
	fullscreen_halo2_states_restore((DWORD const (*)[FULLSCREEN_HALO2_KEPT_STATES])kept);
	return fullscreen_halo2_globals.draws - before;
}

/* K weather_layer_draw (render_device.cpp @retail 0x37a60): a weather's
fog bank over the view, a strip of two triangles at the depth the bank
shows from, stage 0 the scene's depth and 1 to 3 the bank's textures, each
moved by its drift (vertex rows -75 to -73) and spanning its extent, the
depth ramp fading it in. Ours: our depth buffer is a Z buffer (K's
D3DZB_USEW test is the same comparison); the states it sets are put back
after (as fullscreen_halo2_fog_layers_draw's) */
boolean fullscreen_halo2_weather_layer_draw(
	struct fullscreen_halo2_weather_layer const *layer)
{
	static real const corners[4][2] = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, 1.0f } };
	DWORD kept[4][FULLSCREEN_HALO2_KEPT_STATES];
	DWORD kept_render[FULLSCREEN_HALO2_FOG_KEPT_STATES];
	D3DVIEWPORT8 viewport;
	real positions[4][2];
	real near_distance = fullscreen_halo2_globals.view.near_distance;
	real far_distance = fullscreen_halo2_globals.view.far_distance;
	real depth;
	real ratio;
	real x, y, z, w;
	long view_span_x = fullscreen_halo2_globals.view.right - fullscreen_halo2_globals.view.left;
	long view_span_y = fullscreen_halo2_globals.view.bottom - fullscreen_halo2_globals.view.top;
	boolean unreadable = FALSE;
	long i, stage;

	if (!fullscreen_halo2_globals.view_set)
		return FALSE;
	fullscreen_halo2_states_keep(kept);
	for (i = 0; i < FULLSCREEN_HALO2_FOG_KEPT_STATES; i++)
		kept_render[i] = D3D__RenderState[fullscreen_halo2_fog_kept_states[i]];
	/* the rows of the layers' drift */
	for (i = 0; i < 3; i++)
	{
		real constants[4];

		constants[0] = layer->offsets[i][0];
		constants[1] = layer->offsets[i][1];
		constants[2] = 0.0f;
		constants[3] = 0.0f;
		D3DDevice_SetVertexShaderConstant(FULLSCREEN_HALO2_WEATHER_OFFSETS + i, constants, 1);
	}
	if (!fullscreen_halo2_depth_ramp(_depth_ramp_halo2_weather, layer, layer->ramp_start, layer->ramp_end, &depth, &unreadable))
	{
		fullscreen_halo2_states_restore((DWORD const (*)[FULLSCREEN_HALO2_KEPT_STATES])kept);
		return FALSE;
	}
	/* (ours: the depth buffer as a color texture, if the device can give it) */
	if (!D3DDevice_PortDepthAsColorBegin(near_distance, far_distance, FALSE))
	{
		fullscreen_halo2_states_restore((DWORD const (*)[FULLSCREEN_HALO2_KEPT_STATES])kept);
		return FALSE;
	}
	ratio = far_distance / (far_distance - near_distance);
	z = ((ratio * depth - ratio * near_distance) / depth) * FULLSCREEN_HALO2_MAXIMUM_DEPTH;
	z = FULLSCREEN_HALO2_PIN(z, 0.0f, FULLSCREEN_HALO2_MAXIMUM_DEPTH);
	w = (depth / far_distance) * FULLSCREEN_HALO2_MAXIMUM_DEPTH;
	w = FULLSCREEN_HALO2_PIN(w, 0.0f, FULLSCREEN_HALO2_MAXIMUM_DEPTH);
	x = (real)fullscreen_halo2_globals.view.left;
	y = (real)fullscreen_halo2_globals.view.top;
	shaders_halo2_reset();
	/* the whole view, at the depth the bank shows from */
	positions[0][0] = x - 0.5f;
	positions[0][1] = y - 0.5f;
	positions[1][0] = (real)view_span_x + x - 0.5f;
	positions[1][1] = y - 0.5f;
	positions[2][0] = x - 0.5f;
	positions[2][1] = (real)view_span_y + y - 0.5f;
	positions[3][0] = (real)view_span_x + x - 0.5f;
	positions[3][1] = (real)view_span_y + y - 0.5f;
	fullscreen_halo2_target_select(_render_target_halo2_frame_buffer, TRUE);
	viewport.X = (DWORD)fullscreen_halo2_globals.view.left;
	viewport.Y = (DWORD)fullscreen_halo2_globals.view.top;
	viewport.Width = (DWORD)view_span_x;
	viewport.Height = (DWORD)view_span_y;
	viewport.MinZ = 0.0f;
	viewport.MaxZ = 1.0f;
	D3DDevice_SetViewport(&viewport);
	/* stage 0 the scene's depth, the others the three textures */
	fullscreen_halo2_bind_target(0, _render_target_halo2_depth_as_color);
	fullscreen_halo2_sampler_clamp(0, D3DTEXF_POINT);
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, FULLSCREEN_HALO2_COLOR_WRITE_RGB);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
	D3DDevice_SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	D3DDevice_SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	D3DDevice_SetRenderState(D3DRS_BLENDCOLOR, FULLSCREEN_HALO2_RGB_MASK);
	D3DDevice_SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
	D3DDevice_SetRenderState(D3DRS_ALPHAREF, 0);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	D3DDevice_SetRenderState(D3DRS_STENCILENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_ZENABLE, depth > near_distance ? TRUE : FALSE);
	D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	D3DDevice_SetRenderState(D3DRS_ZBIAS, 0);
	for (stage = 1; stage <= 3; stage++)
	{
		D3DDevice_SetTexture((DWORD)stage, bitmaps_halo2_texture(layer->bitmaps[stage - 1], 0));
		D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
		D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
		D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState((DWORD)stage, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
	}
	if (!shaders_halo2_global_vertex_shader_select(FULLSCREEN_HALO2_WEATHER_LAYER, 0, 0, NULL))
	{
		fullscreen_halo2_target_select(_render_target_halo2_frame_buffer, TRUE);
		for (i = 0; i < FULLSCREEN_HALO2_FOG_KEPT_STATES; i++)
			D3DDevice_SetRenderState(fullscreen_halo2_fog_kept_states[i], kept_render[i]);
		fullscreen_halo2_states_restore((DWORD const (*)[FULLSCREEN_HALO2_KEPT_STATES])kept);
		return FALSE;
	}
	/* attributes 1 to 4: the position again and the three stages' coordinates */
	D3DDevice_Begin(D3DPT_QUADSTRIP);
	for (i = 0; i < 4; i++)
	{
		D3DDevice_SetVertexData2f(1, positions[i][0], positions[i][1]);
		D3DDevice_SetVertexData2f(2, layer->extents[0] * corners[i][0], layer->extents[0] * corners[i][1]);
		D3DDevice_SetVertexData2f(3, layer->extents[1] * corners[i][0], layer->extents[1] * corners[i][1]);
		D3DDevice_SetVertexData2f(4, layer->extents[2] * corners[i][0], layer->extents[2] * corners[i][1]);
		D3DDevice_SetVertexData4f(D3DVSDE_VERTEX, positions[i][0], positions[i][1], z, w);
	}
	D3DDevice_End();
	fullscreen_halo2_globals.draws++;
	shaders_halo2_reset();
	fullscreen_halo2_target_select(_render_target_halo2_frame_buffer, TRUE);
	for (i = 0; i < FULLSCREEN_HALO2_FOG_KEPT_STATES; i++)
		D3DDevice_SetRenderState(fullscreen_halo2_fog_kept_states[i], kept_render[i]);
	fullscreen_halo2_states_restore((DWORD const (*)[FULLSCREEN_HALO2_KEPT_STATES])kept);
	return TRUE;
}

long fullscreen_halo2_draw_count(
	void)
{
	return fullscreen_halo2_globals.draws;
}

void fullscreen_halo2_dispose(
	void)
{
	long index;

	for (index = 0; index < 2; index++)
	{
		if (fullscreen_halo2_globals.quarter_surfaces[index])
			D3DResource_Release((D3DResource *)fullscreen_halo2_globals.quarter_surfaces[index]);
		if (fullscreen_halo2_globals.quarter_textures[index])
			D3DResource_Release((D3DResource *)fullscreen_halo2_globals.quarter_textures[index]);
	}
	memset(&fullscreen_halo2_globals, 0, sizeof(fullscreen_halo2_globals));
}

#endif
