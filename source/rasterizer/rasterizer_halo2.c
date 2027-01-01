/*
RASTERIZER_HALO2.C

Halo 2's device and view constants (rasterizer_halo2.h). Each function cites
its original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later).

The device is the engine's: the shell makes it once at start
(rasterizer_preinitialize, rasterizer_xbox.c) through our Direct3D 8 layer,
as K render_device_create_basic does on the Xbox, and Halo 2 draws through
the same one.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "rasterizer/rasterizer_halo2.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <string.h>

extern D3DDevice *global_d3d_device;
long halo_screen_width(void);

/* ---------- constants */

enum
{
	/* the Xbox's lines (K k_screen_height); the width is the screen's shape's
	(halo_screen_width: 640 on a 4:3 display) */
	RASTERIZER_HALO2_SCREEN_HEIGHT = 480,
};

/* K depth_of_field_layers.h k_maximum_depth, render_device.cpp
k_viewport_pixel_bias and k_camera_position_row_w */
#define RASTERIZER_HALO2_MAXIMUM_DEPTH 16777215.0f
#define RASTERIZER_HALO2_VIEWPORT_PIXEL_BIAS 0.03125f
#define RASTERIZER_HALO2_CAMERA_POSITION_ROW_W 767.8125f

/* ---------- globals */

static struct
{
	boolean initialized;
	boolean device_ours;
	/* K _render_target_offscreen: the screen's size, linear as the Xbox's
	targets are */
	D3DTexture *offscreen_texture;
	D3DSurface *offscreen_surface;
	D3DSurface *saved_target;
	D3DSurface *saved_depth;
	/* K g_frame_buffer_depth_surface: the back buffer's depth, kept (the
	device's current one is another target's while that is drawn) */
	D3DSurface *frame_buffer_depth;
} rasterizer_halo2_globals;

/* ---------- private code */

static void rasterizer_halo2_cross(
	real const *a,
	real const *b,
	real *result)
{
	result[0] = a[1] * b[2] - a[2] * b[1];
	result[1] = a[2] * b[0] - a[0] * b[2];
	result[2] = a[0] * b[1] - a[1] * b[0];
}

/* K normalize_projection_axis: an axis shorter than 0.0001 stays */
static void rasterizer_halo2_normalize(
	real *axis)
{
	real length = (real)sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);

	if (fabs(length) >= 0.0001f)
	{
		axis[0] /= length;
		axis[1] /= length;
		axis[2] /= length;
	}
}

/* ---------- public code */

/* K render_device_create_basic (@retail 0x12490 area): the device at the
Xbox's settings, the back buffer the screen's size (ours: its width the
display's shape, halo_screen_width, as Halo 1's). The shell's device is
made and let go at start (rasterizer_preinitialize, as K
render_device_preinitialize), so the native run makes its own */
boolean rasterizer_halo2_initialize(
	void)
{
	if (!global_d3d_device)
	{
		D3DPRESENT_PARAMETERS parameters;
		long width, height;

		rasterizer_halo2_screen_size(&width, &height);
		memset(&parameters, 0, sizeof(parameters));
		parameters.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
		parameters.Windowed = FALSE;
		parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
		parameters.EnableAutoDepthStencil = TRUE;
		parameters.AutoDepthStencilFormat = D3DFMT_D24S8;
		parameters.BackBufferFormat = D3DFMT_A8R8G8B8;
		parameters.BackBufferWidth = (UINT)width;
		parameters.BackBufferHeight = (UINT)height;
		parameters.FullScreen_PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
		Direct3D_CreateDevice(0, D3DDEVTYPE_HAL, NULL, D3DCREATE_HARDWARE_VERTEXPROCESSING, &parameters, &global_d3d_device);
		if (!global_d3d_device)
			return FALSE;
		rasterizer_halo2_globals.device_ours = TRUE;
	}
	/* K render_device_initialize (render_device.cpp): fog on, the vertex
	programs' fog the factor */
	D3DDevice_SetRenderState(D3DRS_FOGENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
	if (!rasterizer_halo2_globals.frame_buffer_depth)
		D3DDevice_GetDepthStencilSurface(&rasterizer_halo2_globals.frame_buffer_depth);
	/* (ours) K's node matrices fill c[-46] up, over the rows our device
	keeps its screen conversion in: the programs read the viewport's own
	(xdk_d3d8.h) */
	D3DDevice_PortScreenRowsFromViewport(TRUE);
	rasterizer_halo2_globals.initialized = TRUE;
	return TRUE;
}

void rasterizer_halo2_dispose(
	void)
{
	if (rasterizer_halo2_globals.offscreen_surface)
		D3DResource_Release((D3DResource *)rasterizer_halo2_globals.offscreen_surface);
	if (rasterizer_halo2_globals.offscreen_texture)
		D3DResource_Release((D3DResource *)rasterizer_halo2_globals.offscreen_texture);
	rasterizer_halo2_globals.offscreen_surface = NULL;
	rasterizer_halo2_globals.offscreen_texture = NULL;
	if (rasterizer_halo2_globals.frame_buffer_depth)
		D3DResource_Release((D3DResource *)rasterizer_halo2_globals.frame_buffer_depth);
	rasterizer_halo2_globals.frame_buffer_depth = NULL;
	if (rasterizer_halo2_globals.device_ours && global_d3d_device)
	{
		IDirect3DDevice8_Release(global_d3d_device);
		global_d3d_device = NULL;
	}
	rasterizer_halo2_globals.device_ours = FALSE;
	D3DDevice_PortScreenRowsFromViewport(FALSE);
	rasterizer_halo2_globals.initialized = FALSE;
}

void rasterizer_halo2_screen_size(
	long *width,
	long *height)
{
	*width = halo_screen_width();
	*height = RASTERIZER_HALO2_SCREEN_HEIGHT;
}

void rasterizer_halo2_frame_begin(
	unsigned long clear_color)
{
	D3DDevice_SetRenderState(D3DRS_ZENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	D3DDevice_Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, clear_color, 1.0f, 0);
}

void rasterizer_halo2_frame_end(
	void)
{
	D3DDevice_Present(NULL, NULL, NULL, NULL);
}

void platform_log(char const *format, ...);

/* K frame_apply_parameters' ramp (render_device.cpp @retail 0x12a50): each
shade raised to gamma, the same on the three channels, for
D3DDevice_SetGammaRamp. Not applied yet: our device has no gamma ramp
(the game starts at 1 and sets none until the gamma changes, so a frame
at gamma 1 is the Xbox's); logged once */
void rasterizer_halo2_gamma_set(
	real gamma)
{
	static boolean said;
	unsigned char ramp[256];
	long i;

	for (i = 0; i < 256; i++)
		ramp[i] = (unsigned char)(long)(pow(i * (1.0f / 255.0f), gamma) * 255.0f);
	if (!said && gamma != 1.0f)
	{
		said = TRUE;
		platform_log("halo2 engine: gamma %.3f (ramp 64 -> %d, 128 -> %d): not applied, the device has no gamma ramp yet",
			gamma, (int)ramp[64], (int)ramp[128]);
	}
}

/* the view's viewport, for a change of its depth range */
static D3DVIEWPORT8 rasterizer_halo2_view_viewport;
/* K s_view_projection_matrices::screen_scale_y: pixels per world unit one
unit ahead */
static real rasterizer_halo2_view_screen_scale_y;

/* K view_compute_projection_matrices (@retail 0x2fd90): the camera's frame
(right, up, backward) and the projection matrix, a point a row on the left;
K render_projection_set_constants (@retail 0x12d50): the world to clip
space in four rows, scaled to the depth buffer; K render_view_set_constants
(@retail 0x12fa0): the camera's axes and position, then the view to pixels.
The projection terms (K render_camera_get_projection_terms) are the view's
field of view across its width, its pixels square */
void rasterizer_halo2_view_begin(
	struct rasterizer_halo2_camera const *camera)
{
	D3DVIEWPORT8 viewport;
	real right[3], up[3], backward[3];
	real axes[4][3];
	real matrix[16];
	real constants[48];
	real width = (real)(camera->right - camera->left);
	real height = (real)(camera->bottom - camera->top);
	real left = (real)camera->left;
	real top = (real)camera->top;
	/* K camera_observer_motion.cpp: the vertical angle from the camera's
	field of view across the standard 4:3 screen (K k_standard_aspect);
	K render_camera_get_projection_terms: the width's scale from the
	view's own shape. (Not yet: K view_camera_from_placement's 0.785
	factor, which the Ark's view doesn't show; PROGRESS-S7.md) */
	real vertical_tangent = (real)tan(camera->horizontal_field_of_view * 0.5f) * (3.0f / 4.0f);
	real scale_y = 1.0f / vertical_tangent;
	real scale_x = scale_y * height / width;
	real depth_scale;
	real scale;
	long i, j;

	viewport.X = (DWORD)camera->left;
	viewport.Y = (DWORD)camera->top;
	viewport.Width = (DWORD)width;
	viewport.Height = (DWORD)height;
	viewport.MinZ = 0.0f;
	viewport.MaxZ = 1.0f;
	D3DDevice_SetViewport(&viewport);
	rasterizer_halo2_view_viewport = viewport;
	rasterizer_halo2_view_screen_scale_y = height * scale_y * 0.5f;

	rasterizer_halo2_cross(camera->forward, camera->up, right);
	rasterizer_halo2_cross(right, camera->forward, up);
	backward[0] = -camera->forward[0];
	backward[1] = -camera->forward[1];
	backward[2] = -camera->forward[2];
	rasterizer_halo2_normalize(right);
	rasterizer_halo2_normalize(up);
	rasterizer_halo2_normalize(backward);
	/* the world to the camera: each world axis, then the origin, in the
	camera's frame (K matrix4x3_invert of the camera's) */
	for (j = 0; j < 3; j++)
	{
		axes[j][0] = right[j];
		axes[j][1] = up[j];
		axes[j][2] = backward[j];
	}
	axes[3][0] = -(right[0] * camera->position[0] + right[1] * camera->position[1] + right[2] * camera->position[2]);
	axes[3][1] = -(up[0] * camera->position[0] + up[1] * camera->position[1] + up[2] * camera->position[2]);
	axes[3][2] = -(backward[0] * camera->position[0] + backward[1] * camera->position[1] + backward[2] * camera->position[2]);

	/* K: the near plane straight ahead (near_distance > 0) */
	depth_scale = camera->far_distance / (camera->far_distance - camera->near_distance);
	memset(matrix, 0, sizeof(matrix));
	matrix[0] = scale_x;
	matrix[5] = scale_y;
	matrix[10] = -depth_scale;
	matrix[11] = -1.0f;
	matrix[14] = -depth_scale * camera->near_distance;

	/* K render_projection_set_constants */
	scale = RASTERIZER_HALO2_MAXIMUM_DEPTH / camera->far_distance;
	for (i = 0; i < 4; i++)
	{
		for (j = 0; j < 4; j++)
		{
			constants[i * 4 + j] = (axes[j][0] * matrix[0 * 4 + i] + axes[j][1] * matrix[1 * 4 + i] +
				axes[j][2] * matrix[2 * 4 + i]) * scale;
		}
		constants[i * 4 + 3] += matrix[3 * 4 + i] * scale;
	}
	/* K render_view_set_constants: rows 4 to 6 the camera's axes, 7 its place */
	constants[16] = right[0];
	constants[17] = right[1];
	constants[18] = right[2];
	constants[19] = 1.0f;
	constants[20] = up[0];
	constants[21] = up[1];
	constants[22] = up[2];
	constants[23] = 0.5f;
	constants[24] = backward[0];
	constants[25] = backward[1];
	constants[26] = backward[2];
	constants[27] = 2.0f;
	constants[28] = camera->position[0];
	constants[29] = camera->position[1];
	constants[30] = camera->position[2];
	constants[31] = RASTERIZER_HALO2_CAMERA_POSITION_ROW_W;
	/* rows 8 to 11: from the view to pixels (scale 1: no split-screen
	shrink) */
	constants[32] = width * 0.5f;
	constants[33] = 0.0f;
	constants[34] = 0.0f;
	constants[35] = (width + 1.0f) * 0.5f + left + RASTERIZER_HALO2_VIEWPORT_PIXEL_BIAS;
	constants[36] = 0.0f;
	constants[37] = height * -0.5f;
	constants[38] = 0.0f;
	constants[39] = (height + 1.0f) * 0.5f + top + RASTERIZER_HALO2_VIEWPORT_PIXEL_BIAS;
	constants[40] = width * 0.5f;
	constants[41] = height * -0.5f;
	constants[42] = RASTERIZER_HALO2_MAXIMUM_DEPTH;
	constants[43] = 0.0f;
	constants[44] = width * 0.5f + left + 0.5f;
	constants[45] = height * 0.5f + top + 0.5f;
	constants[46] = 0.0f;
	constants[47] = 0.0f;
	D3DDevice_SetVertexShaderConstant(RASTERIZER_HALO2_CONSTANT_VIEW, constants, 12);
	rasterizer_halo2_compression_set(NULL, 0);
}

/* K vertex_compression_set_constants (@retail 0x1cdd0): the scale and
center of packed positions, then of packed texture coordinates; identity
without */
void rasterizer_halo2_compression_set(
	real const *bounds,
	long flags)
{
	real constants[12] = { 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f };

	if (bounds && (flags & 1))
	{
		constants[0] = (bounds[1] - bounds[0]) * 0.5f;
		constants[1] = (bounds[3] - bounds[2]) * 0.5f;
		constants[2] = (bounds[5] - bounds[4]) * 0.5f;
		constants[4] = (bounds[1] + bounds[0]) * 0.5f;
		constants[5] = (bounds[2] + bounds[3]) * 0.5f;
		constants[6] = (bounds[4] + bounds[5]) * 0.5f;
	}
	if (bounds && (flags & 2))
	{
		constants[8] = (bounds[7] - bounds[6]) * 0.5f;
		constants[9] = (bounds[9] - bounds[8]) * 0.5f;
		constants[10] = (bounds[6] + bounds[7]) * 0.5f;
		constants[11] = (bounds[8] + bounds[9]) * 0.5f;
	}
	D3DDevice_SetVertexShaderConstant(RASTERIZER_HALO2_CONSTANT_COMPRESSION, constants, 3);
}

/* K the offscreen mode's target (g_render_mode_pass_table: cleared to
black, the main depth kept; render_target_create_permanent at the
screen's size): made on first use */
boolean rasterizer_halo2_offscreen_begin(
	void)
{
	if (!rasterizer_halo2_globals.offscreen_texture)
	{
		long width, height;

		rasterizer_halo2_screen_size(&width, &height);
		if (D3DDevice_CreateTexture((UINT)width, (UINT)height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_LIN_A8R8G8B8, D3DPOOL_DEFAULT,
			&rasterizer_halo2_globals.offscreen_texture) < 0 || !rasterizer_halo2_globals.offscreen_texture ||
			D3DTexture_GetSurfaceLevel(rasterizer_halo2_globals.offscreen_texture, 0,
				&rasterizer_halo2_globals.offscreen_surface) < 0 || !rasterizer_halo2_globals.offscreen_surface)
		{
			return FALSE;
		}
	}
	D3DDevice_GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &rasterizer_halo2_globals.saved_target);
	rasterizer_halo2_globals.saved_depth = rasterizer_halo2_globals.frame_buffer_depth;
	D3DDevice_SetRenderTarget(rasterizer_halo2_globals.offscreen_surface, rasterizer_halo2_globals.saved_depth);
	D3DDevice_Clear(0, NULL, D3DCLEAR_TARGET, 0, 1.0f, 0);
	return TRUE;
}

void rasterizer_halo2_offscreen_end(
	void)
{
	D3DDevice_SetRenderTarget(rasterizer_halo2_globals.saved_target, rasterizer_halo2_globals.saved_depth);
	if (rasterizer_halo2_globals.saved_target)
		D3DResource_Release((D3DResource *)rasterizer_halo2_globals.saved_target);
	rasterizer_halo2_globals.saved_target = NULL;
	rasterizer_halo2_globals.saved_depth = NULL;
}

struct D3DBaseTexture *rasterizer_halo2_offscreen_texture(
	void)
{
	return (struct D3DBaseTexture *)rasterizer_halo2_globals.offscreen_texture;
}

/* (ours) the view's depth range: K's depth clip clamp
(D3DRS_DEPTHCLIPCONTROL, k_depth_clip_control_clamp), which our device
doesn't have, for a draw that writes no depth and lies behind the rest:
all its depths at the range's one end */
void rasterizer_halo2_depth_range_set(
	real minimum,
	real maximum)
{
	D3DVIEWPORT8 viewport = rasterizer_halo2_view_viewport;

	viewport.MinZ = minimum;
	viewport.MaxZ = maximum;
	D3DDevice_SetViewport(&viewport);
}

/* K g_frame_buffer_depth_surface: the back buffer's depth (not AddRef'd) */
struct D3DSurface *rasterizer_halo2_frame_buffer_depth(
	void)
{
	return rasterizer_halo2_globals.frame_buffer_depth;
}

real rasterizer_halo2_screen_scale_y(
	void)
{
	return rasterizer_halo2_view_screen_scale_y;
}

#endif
