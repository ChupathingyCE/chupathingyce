/*
INTERFACE_QUADS_HALO2.C

Halo 2's screen quads (halo2_ui.h): the glyph cache (a 256 by 256 A4R4G4B4
texture the characters are copied into as text needs them), the screen
quads' material (K's built-in vertex program and a two-stage combiner
program) and text drawn glyph by glyph through them. They draw through the
same Direct3D 8 device the world does (port/linux/src/d3d8_gl.c, over
bgfx).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/render_device.cpp (g_vertex_shader_builtin_code,
render_device_initialize @retail 0x12560, font_render_cache_initialize
@retail 0x1eff0, text_draw_characters @retail 0x1f070,
text_draw_glyph_quad @retail 0x1f3a0, text_draw_with_shadow
@retail 0x1f490, font_render_cache_add_character @retail 0x1f5c0,
text_draw_string @retail 0x1fa50, interface_quad_set_material
@retail 0x35b90, interface_quad_draw_corners @retail 0x363a0),
K/src/rendering/render_pass_states.cpp (render_state_set_blend_mode
@retail 0x142f0, the blend tables), K/include/rendering/vertex_inputs.h,
K/include/rendering/pixel_shader_words.h.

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
#include "../definitions/definitions_halo2.h"
#include "halo2_ui.h"
#include <xdk_d3d8.h>

#include <string.h>

/* ---------- constants */

enum
{
	/* K vertex_inputs.h */
	VERTEX_ATTRIBUTE_HALO2_POSITION = 0,
	VERTEX_ATTRIBUTE_HALO2_TEXTURE_COORDINATES = 3,
	VERTEX_ATTRIBUTE_HALO2_COLOR = 9,
	VERTEX_CONSTANT_HALO2_SCREEN_TRANSFORM = 81, /* five rows, from pixels to the view */
	VERTEX_CONSTANT_HALO2_INTERFACE_QUAD = 86, /* six rows */
	/* K pixel_shader_words.h */
	COMBINER_HALO2_CONSTANT0 = 1,
	COMBINER_HALO2_CONSTANT1 = 2,
	COMBINER_HALO2_VERTEX_COLOR = 4,
	COMBINER_HALO2_TEXTURE0 = 8,
	COMBINER_HALO2_TEXTURE1 = 9,
	COMBINER_HALO2_TEXTURE2 = 10,
	COMBINER_HALO2_TEMPORARY0 = 12,
	COMBINER_HALO2_ALPHA = 0x10,
	COMBINER_HALO2_CHOOSE_BY_HIGH_BIT = 0x100,
	COMBINER_HALO2_CONSTANTS_PER_STAGE = 0x1000 | 0x10000,
	/* K render_state_cache.h k_color_write_rgb */
	COLOR_WRITE_HALO2_RGB = 0x10101,
	/* K render_device.cpp: room for a character's pixels, and white with no
	alpha around it in the cache (k_character_pixel_limit, k_transparent_white) */
	GLYPH_CACHE_HALO2_PIXEL_LIMIT = 4096,
	GLYPH_CACHE_HALO2_TRANSPARENT_WHITE = 0x0FFF,
	GLYPH_CACHE_HALO2_ENTRY_MASK = GLYPH_CACHE_HALO2_ENTRY_COUNT - 1,
	/* K k_pixel32_alpha_mask */
	PIXEL_HALO2_ALPHA_MASK = (long)0xFF000000
};

/* K: a byte each, A on top */
#define PS_COMBINERINPUTS_HALO2(a, b, c, d) (((DWORD)(a) << 24) | ((DWORD)(b) << 16) | ((DWORD)(c) << 8) | (DWORD)(d))
#define COMBINER_HALO2_PRODUCT_TO(destination) ((DWORD)(destination) << 4)
#define COMBINER_HALO2_SECOND_PRODUCT_TO(destination) ((DWORD)(destination))

/* K g_vertex_shader_builtin_code: the screen quads' program, a header word
(21 instructions) and 21 NV2A instructions */
static DWORD const interface_quads_halo2_vertex_program[85] =
{
	0x00152078, 0x00000000, 0x0056e000, 0x7c2a1000, 0x2ca00000,
	0x00000000, 0x0056e0aa, 0x7c021000, 0x23a00000, 0x00000000,
	0x00570000, 0x8c2a1000, 0x2cb00000, 0x00000000, 0x0096e615,
	0x38aaf856, 0x9ca00000, 0x00000000, 0x0096e601, 0x39fefaae,
	0x93a00000, 0x00000000, 0x00970615, 0x38ab1856, 0xdcb00000,
	0x00000000, 0x00d6201b, 0x08363800, 0x20b08800, 0x00000000,
	0x00d6401b, 0x08365800, 0x20b04800, 0x00000000, 0x00d6601b,
	0x08367800, 0x20b02800, 0x00000000, 0x00d6801b, 0x08369800,
	0x20b01800, 0x00000000, 0x02575215, 0xa42b586e, 0x6ca0f81c,
	0x00000000, 0x065740ab, 0xa5575bff, 0x13a10000, 0x00000000,
	0x00576015, 0xb42b7800, 0x2cb00000, 0x00000000, 0x00770015,
	0xa40012fe, 0x3ca00000, 0x00000000, 0x007720ab, 0xa4001006,
	0x73a00000, 0x00000000, 0x00772015, 0xb40012fe, 0x7cb00000,
	0x00000000, 0x0041401a, 0xc4355800, 0x20b0e800, 0x00000000,
	0x0056a015, 0xa42ab800, 0x2090c848, 0x00000000, 0x0056c0bf,
	0xa42ad800, 0x20a0c850, 0x00000000, 0x0056c015, 0xb57ed800,
	0x20a0c858, 0x00000000, 0x0081601a, 0xc5fe286a, 0xf0b0e801,
};

/* ---------- structures */

/* K s_font_render_entry: a character's place in the cache */
struct glyph_cache_entry_halo2
{
	long file_index; /* NONE for a free slot */
	unsigned long character;
	short x;
	short y;
};

/* K s_interface_quad_vertex */
struct interface_quad_vertex_halo2
{
	real x, y;
	real u, v;
	D3DCOLOR color;
};

/* ---------- globals */

static struct
{
	/* K g_glyph_cache */
	D3DTexture *texture;
	struct glyph_cache_entry_halo2 entries[GLYPH_CACHE_HALO2_ENTRY_COUNT];
	long next; /* K cursor.fields.next */
	long oldest;
	long x; /* K cursor.fields.x */
	long y;
	long line_height;
	boolean active;
	DWORD vertex_shader;
	long width;
	long height;
	long glyphs_cached;
	long quads_drawn;
	/* K render_state_set_blend_mode's mode for the quads that follow */
	long blend_mode;
	/* (ours) a white texture for the untextured fills (K
	interface_rectangle_fill) */
	D3DTexture *white;
} interface_quads_halo2_globals;

/* ---------- private code */

/* K pack_color4f: alpha, red, green, blue to a D3DCOLOR */
static D3DCOLOR interface_quads_halo2_pack(
	real const *argb)
{
	D3DCOLOR color = 0;
	long i;

	for (i = 0; i < 4; i++)
	{
		real value = argb[i] < 0.0f ? 0.0f : argb[i] > 1.0f ? 1.0f : argb[i];

		color = (color << 8) | (D3DCOLOR)(long)(value * 255.0f + 0.5f);
	}
	return color;
}

static long interface_quads_halo2_find(
	long file_index,
	unsigned long character)
{
	long slot;

	for (slot = 0; slot < GLYPH_CACHE_HALO2_ENTRY_COUNT; slot++)
	{
		struct glyph_cache_entry_halo2 const *entry = &interface_quads_halo2_globals.entries[slot];

		if (entry->file_index == file_index && entry->character == character)
			return slot;
	}
	return NONE;
}

static void interface_quads_halo2_clear(
	long slot)
{
	struct glyph_cache_entry_halo2 *entry = &interface_quads_halo2_globals.entries[slot];

	memset(entry, 0, sizeof(*entry));
	entry->file_index = NONE;
}

/* K font_render_cache_add_character (@retail 0x1f5c0): the character into the
cache, line by line; wrapping to the top clears what's left below */
static long interface_quads_halo2_add_character(
	long font,
	unsigned long character)
{
	static unsigned short pixels[GLYPH_CACHE_HALO2_PIXEL_LIMIT];
	long file_index = fonts_halo2_file_index(font);
	long slot = interface_quads_halo2_find(file_index, character);
	struct font_character_header_halo2 header;
	struct font_character_header_halo2 const *source;
	D3DLOCKED_RECT locked;
	long x, y;

	if (slot != NONE || file_index == NONE)
		return slot;
	source = fonts_halo2_character(font, character);
	/* K (the PC's check): missing or excess pixels */
	if (!source)
		return NONE;
	header = *source;
	if (!fonts_halo2_character_pixels(font, character, pixels, GLYPH_CACHE_HALO2_PIXEL_LIMIT))
		return NONE;
	if (header.width + interface_quads_halo2_globals.x > GLYPH_CACHE_HALO2_SIZE)
	{
		interface_quads_halo2_globals.x = 1;
		interface_quads_halo2_globals.y += interface_quads_halo2_globals.line_height;
		interface_quads_halo2_globals.line_height = 0;
	}
	if (header.height + interface_quads_halo2_globals.y > GLYPH_CACHE_HALO2_SIZE)
	{
		interface_quads_halo2_globals.y = 1;
		interface_quads_halo2_globals.x = 1;
		interface_quads_halo2_globals.line_height = 0;
		while (interface_quads_halo2_globals.oldest != interface_quads_halo2_globals.next &&
			interface_quads_halo2_globals.entries[interface_quads_halo2_globals.oldest].y > 0)
		{
			interface_quads_halo2_clear(interface_quads_halo2_globals.oldest);
			interface_quads_halo2_globals.oldest = (interface_quads_halo2_globals.oldest + 1) & GLYPH_CACHE_HALO2_ENTRY_MASK;
		}
	}
	if (header.height + 1 > interface_quads_halo2_globals.line_height)
	{
		long old_end = interface_quads_halo2_globals.y + interface_quads_halo2_globals.line_height;
		long new_end = interface_quads_halo2_globals.y + header.height;

		while (interface_quads_halo2_globals.oldest != interface_quads_halo2_globals.next &&
			interface_quads_halo2_globals.entries[interface_quads_halo2_globals.oldest].y >= old_end &&
			interface_quads_halo2_globals.entries[interface_quads_halo2_globals.oldest].y < new_end)
		{
			interface_quads_halo2_clear(interface_quads_halo2_globals.oldest);
			interface_quads_halo2_globals.oldest = (interface_quads_halo2_globals.oldest + 1) & GLYPH_CACHE_HALO2_ENTRY_MASK;
		}
		interface_quads_halo2_globals.line_height = header.height + 1;
	}
	if (((interface_quads_halo2_globals.next + 1) & GLYPH_CACHE_HALO2_ENTRY_MASK) == interface_quads_halo2_globals.oldest)
	{
		interface_quads_halo2_clear(interface_quads_halo2_globals.oldest);
		interface_quads_halo2_globals.oldest = (interface_quads_halo2_globals.oldest + 1) & GLYPH_CACHE_HALO2_ENTRY_MASK;
	}
	slot = interface_quads_halo2_globals.next;
	interface_quads_halo2_globals.entries[slot].file_index = file_index;
	interface_quads_halo2_globals.entries[slot].character = character;
	interface_quads_halo2_globals.entries[slot].x = (short)interface_quads_halo2_globals.x;
	interface_quads_halo2_globals.entries[slot].y = (short)interface_quads_halo2_globals.y;
	memset(&locked, 0, sizeof(locked));
	D3DTexture_LockRect(interface_quads_halo2_globals.texture, 0, &locked, NULL, 0);
	if (locked.pBits)
	{
		unsigned char *destination = (unsigned char *)locked.pBits;
		long left = interface_quads_halo2_globals.x - 1 < 0 ? 0 : interface_quads_halo2_globals.x - 1;
		long top = interface_quads_halo2_globals.y - 1 < 0 ? 0 : interface_quads_halo2_globals.y - 1;
		long right = interface_quads_halo2_globals.x + header.width + 1;
		long bottom = interface_quads_halo2_globals.y + header.height + 1;

		/* K: the place and its border white without alpha, short of the
		last row and column */
		if (right > GLYPH_CACHE_HALO2_SIZE - 1)
			right = GLYPH_CACHE_HALO2_SIZE - 1;
		if (bottom > GLYPH_CACHE_HALO2_SIZE - 1)
			bottom = GLYPH_CACHE_HALO2_SIZE - 1;
		for (y = top; y < bottom; y++)
		{
			for (x = left; x < right; x++)
				*(unsigned short *)(destination + y * locked.Pitch + x * 2) = GLYPH_CACHE_HALO2_TRANSPARENT_WHITE;
		}
		for (y = 0; y < header.height; y++)
		{
			unsigned short *row = (unsigned short *)(destination + (interface_quads_halo2_globals.y + y) * locked.Pitch +
				interface_quads_halo2_globals.x * 2);

			memcpy(row, pixels + y * header.width, (size_t)header.width * sizeof(unsigned short));
		}
	}
	interface_quads_halo2_globals.x += header.width + 1;
	interface_quads_halo2_globals.next = (interface_quads_halo2_globals.next + 1) & GLYPH_CACHE_HALO2_ENTRY_MASK;
	interface_quads_halo2_globals.glyphs_cached++;
	return slot;
}

/* K interface_quad_draw_corners (@retail 0x363a0): a fan of four corners */
static void interface_quads_halo2_draw_corners(
	struct interface_quad_vertex_halo2 const *vertices)
{
	long i;

	D3DDevice_Begin(D3DPT_TRIANGLEFAN);
	for (i = 0; i < 4; i++)
	{
		D3DDevice_SetVertexDataColor(VERTEX_ATTRIBUTE_HALO2_COLOR, vertices[i].color);
		D3DDevice_SetVertexData2f(VERTEX_ATTRIBUTE_HALO2_TEXTURE_COORDINATES, vertices[i].u, vertices[i].v);
		D3DDevice_SetVertexData2f(VERTEX_ATTRIBUTE_HALO2_POSITION, vertices[i].x, vertices[i].y);
	}
	D3DDevice_End();
	interface_quads_halo2_globals.quads_drawn++;
}

/* the screen transform (K _vertex_constant_screen_transform's five rows,
as K immediate_draw_begin_screen @retail 0x1eb00 sets them): from pixels
to the view, and the texture coordinates' scale; the interface quads' and
the HUD widgets' programs read it */
void interface_quads_halo2_set_screen_transform(
	void)
{
	real transform[20];
	real width = (real)interface_quads_halo2_globals.width;
	real height = (real)interface_quads_halo2_globals.height;
	real inverse_x = 1.0f / width;
	real inverse_y = 1.0f / height;

	memset(transform, 0, sizeof(transform));
	transform[0] = inverse_x * 2.0f;
	transform[3] = -(inverse_x + 1.0f);
	transform[5] = inverse_y * -2.0f;
	transform[7] = inverse_y + 1.0f;
	transform[11] = 0.5f;
	transform[15] = 1.0f;
	transform[16] = 1.0f;
	transform[17] = 1.0f;
	transform[19] = 1.0f;
	D3DDevice_SetVertexShaderConstant(VERTEX_CONSTANT_HALO2_SCREEN_TRANSFORM, transform, 5);
}

/* K interface_quad_set_material (@retail 0x35b90), as text_draw_characters
asks for it: one bitmap (a linear one takes texture coordinates in pixels),
alpha blending, the first stage tinted by tint (red, green, blue, or white) */
static void interface_quads_halo2_set_material(
	struct D3DBaseTexture *texture,
	real const *tint)
{
	static real const white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	D3DPIXELSHADERDEF program;
	real constants[24];
	real colors[3][4];
	long i;

	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, COLOR_WRITE_HALO2_RGB);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ZENABLE, 0);
	D3DDevice_SetRenderState(D3DRS_ZBIAS, 0);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
	/* K render_state_set_blend_mode (@retail 0x142f0): _blend_mode_alpha,
	or _blend_mode_multiply (the source times what is there) */
	if (interface_quads_halo2_globals.blend_mode == _interface_blend_halo2_multiply)
	{
		D3DDevice_SetRenderState(D3DRS_SRCBLEND, D3DBLEND_DESTCOLOR);
		D3DDevice_SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ZERO);
	}
	else
	{
		D3DDevice_SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
		D3DDevice_SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	}
	D3DDevice_SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	interface_quads_halo2_set_screen_transform();
	/* the stages' weights (no flags: 0 and 1 each), the shader scales 1 */
	memset(constants, 0, sizeof(constants));
	constants[5] = 1.0f;
	constants[7] = 1.0f;
	constants[9] = 1.0f;
	constants[16] = 1.0f;
	constants[17] = 1.0f;
	D3DDevice_SetVertexShaderConstant(VERTEX_CONSTANT_HALO2_INTERFACE_QUAD, constants, 6);
	D3DDevice_SetTexture(0, texture);
	for (i = 1; i < 4; i++)
		D3DDevice_SetTexture((DWORD)i, NULL);
	D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
	D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
	D3DDevice_SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
	D3DDevice_SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
	D3DDevice_SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
	D3DDevice_SetTextureStageState(0, D3DTSS_MAXANISOTROPY, 0);
	D3DDevice_SetTextureStageState(0, D3DTSS_MIPMAPLODBIAS, 0);
	D3DDevice_SetTextureStageState(0, D3DTSS_MAXMIPLEVEL, 0);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLORSIGN, 0);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAKILL, 0);
	/* the program: all three textures tinted, the first times the vertex
	color out */
	memset(&program, 0, sizeof(program));
	program.PSTextureModes = 1;
	for (i = 0; i < 3; i++)
		memcpy(colors[i], white, sizeof(white));
	if (tint)
		memcpy(colors[0] + 1, tint, 3 * sizeof(real));
	program.PSConstant0[0] = interface_quads_halo2_pack(colors[0]);
	program.PSConstant1[0] = interface_quads_halo2_pack(colors[1]);
	program.PSConstant0[1] = interface_quads_halo2_pack(colors[2]);
	program.PSRGBOutputs[0] = COMBINER_HALO2_PRODUCT_TO(COMBINER_HALO2_TEXTURE0) | COMBINER_HALO2_SECOND_PRODUCT_TO(COMBINER_HALO2_TEXTURE1);
	program.PSAlphaOutputs[0] = program.PSRGBOutputs[0];
	program.PSRGBInputs[0] = PS_COMBINERINPUTS_HALO2(COMBINER_HALO2_TEXTURE0, COMBINER_HALO2_CONSTANT0, COMBINER_HALO2_TEXTURE1,
		COMBINER_HALO2_CONSTANT1);
	program.PSAlphaInputs[0] = PS_COMBINERINPUTS_HALO2(COMBINER_HALO2_TEXTURE0 | COMBINER_HALO2_ALPHA,
		COMBINER_HALO2_CONSTANT0 | COMBINER_HALO2_ALPHA, COMBINER_HALO2_TEXTURE1 | COMBINER_HALO2_ALPHA,
		COMBINER_HALO2_CONSTANT1 | COMBINER_HALO2_ALPHA);
	program.PSRGBInputs[1] = PS_COMBINERINPUTS_HALO2(COMBINER_HALO2_TEXTURE2, COMBINER_HALO2_CONSTANT0, COMBINER_HALO2_TEXTURE0,
		COMBINER_HALO2_VERTEX_COLOR);
	program.PSRGBOutputs[1] = COMBINER_HALO2_PRODUCT_TO(COMBINER_HALO2_TEXTURE2) | COMBINER_HALO2_SECOND_PRODUCT_TO(COMBINER_HALO2_TEMPORARY0);
	program.PSAlphaInputs[1] = PS_COMBINERINPUTS_HALO2(COMBINER_HALO2_TEXTURE2 | COMBINER_HALO2_ALPHA,
		COMBINER_HALO2_CONSTANT0 | COMBINER_HALO2_ALPHA, COMBINER_HALO2_TEXTURE0 | COMBINER_HALO2_ALPHA,
		COMBINER_HALO2_VERTEX_COLOR | COMBINER_HALO2_ALPHA);
	program.PSAlphaOutputs[1] = program.PSRGBOutputs[1];
	program.PSCombinerCount = 2 | COMBINER_HALO2_CONSTANTS_PER_STAGE | COMBINER_HALO2_CHOOSE_BY_HIGH_BIT;
	program.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS_HALO2(0, 0, 0, COMBINER_HALO2_TEMPORARY0);
	program.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS_HALO2(0, 0, COMBINER_HALO2_TEMPORARY0 | COMBINER_HALO2_ALPHA, 0);
	D3DDevice_SetPixelShaderProgram(&program);
	D3DDevice_SetVertexShader(interface_quads_halo2_globals.vertex_shader);
}

/* K text_draw_glyph_quad (@retail 0x1f3a0) */
static void interface_quads_halo2_glyph_quad(
	struct glyph_cache_entry_halo2 const *glyph,
	real x,
	real y,
	long width,
	long height,
	short u_offset,
	short v_offset,
	real scale,
	D3DCOLOR color)
{
	struct interface_quad_vertex_halo2 vertices[4];
	short u = (short)(glyph->x + u_offset);
	short v = (short)(glyph->y + v_offset);
	long i;

	for (i = 0; i < 4; i++)
		vertices[i].color = color;
	vertices[1].x = vertices[2].x = (real)width * scale + x;
	vertices[0].x = vertices[3].x = x;
	vertices[2].y = vertices[3].y = (real)height * scale + y;
	vertices[0].u = vertices[3].u = (real)u;
	vertices[1].u = vertices[2].u = (real)(u + width);
	vertices[0].v = vertices[1].v = (real)v;
	vertices[0].y = vertices[1].y = y;
	vertices[2].v = vertices[3].v = (real)(v + height);
	interface_quads_halo2_draw_corners(vertices);
}

/* K text_draw_with_shadow (@retail 0x1f490): the shadow first, a pixel of
scale right and down */
static void interface_quads_halo2_draw_glyph(
	void *context,
	long font,
	unsigned long character,
	unsigned long color,
	unsigned long shadow,
	real x,
	real y,
	real source_x,
	real source_y,
	real width,
	real height,
	real scale)
{
	long slot = interface_quads_halo2_add_character(font, character);
	boolean draw_shadow = (shadow & PIXEL_HALO2_ALPHA_MASK) != 0;

	(void)context;
	if (slot == NONE)
		return;
	for (;;)
	{
		interface_quads_halo2_glyph_quad(&interface_quads_halo2_globals.entries[slot], x + (draw_shadow ? scale : 0.0f),
			y + (draw_shadow ? scale : 0.0f), (long)width, (long)height, (short)(long)source_x, (short)(long)source_y, scale,
			(D3DCOLOR)(draw_shadow ? shadow : color));
		if (!draw_shadow)
			break;
		draw_shadow = FALSE;
	}
}

/* ---------- public code */

/* K font_render_cache_initialize (@retail 0x1eff0) and the built-in program
(K render_device_initialize @retail 0x12560, _vertex_layout_screen_quad:
the position, texture coordinates and color set a vertex at a time) */
boolean interface_quads_halo2_initialize(
	void)
{
	DWORD declaration[5];
	long slot;

	interface_quads_halo2_dispose();
	if (D3DDevice_CreateTexture(GLYPH_CACHE_HALO2_SIZE, GLYPH_CACHE_HALO2_SIZE, 1, 0, D3DFMT_LIN_A4R4G4B4, 0,
		&interface_quads_halo2_globals.texture) < 0 || !interface_quads_halo2_globals.texture)
	{
		interface_quads_halo2_globals.texture = NULL;
		return FALSE;
	}
	declaration[0] = (1UL << D3DVSD_TOKENTYPESHIFT) | 0;
	declaration[1] = (2UL << D3DVSD_TOKENTYPESHIFT) | ((DWORD)D3DVSDT_FLOAT2 << D3DVSD_DATATYPESHIFT) | VERTEX_ATTRIBUTE_HALO2_POSITION;
	declaration[2] = (2UL << D3DVSD_TOKENTYPESHIFT) | ((DWORD)D3DVSDT_FLOAT2 << D3DVSD_DATATYPESHIFT) |
		VERTEX_ATTRIBUTE_HALO2_TEXTURE_COORDINATES;
	declaration[3] = (2UL << D3DVSD_TOKENTYPESHIFT) | ((DWORD)D3DVSDT_D3DCOLOR << D3DVSD_DATATYPESHIFT) | VERTEX_ATTRIBUTE_HALO2_COLOR;
	declaration[4] = D3DVSD_END();
	if (D3DDevice_CreateVertexShader(declaration, interface_quads_halo2_vertex_program,
		&interface_quads_halo2_globals.vertex_shader, 0) < 0 || !interface_quads_halo2_globals.vertex_shader)
	{
		interface_quads_halo2_dispose();
		return FALSE;
	}
	if (D3DDevice_CreateTexture(4, 4, 1, 0, D3DFMT_LIN_A4R4G4B4, 0, &interface_quads_halo2_globals.white) >= 0 &&
		interface_quads_halo2_globals.white)
	{
		D3DLOCKED_RECT locked;
		long y, x;

		memset(&locked, 0, sizeof(locked));
		D3DTexture_LockRect(interface_quads_halo2_globals.white, 0, &locked, NULL, 0);
		if (locked.pBits)
		{
			for (y = 0; y < 4; y++)
			{
				for (x = 0; x < 4; x++)
					*(unsigned short *)((unsigned char *)locked.pBits + y * locked.Pitch + x * 2) = 0xFFFF;
			}
		}
		D3DTexture_UnlockRect(interface_quads_halo2_globals.white, 0);
	}
	for (slot = 0; slot < GLYPH_CACHE_HALO2_ENTRY_COUNT; slot++)
		interface_quads_halo2_clear(slot);
	interface_quads_halo2_globals.x = 1;
	interface_quads_halo2_globals.y = 1;
	interface_quads_halo2_globals.active = TRUE;
	return TRUE;
}

void interface_quads_halo2_dispose(
	void)
{
	if (interface_quads_halo2_globals.texture)
		D3DResource_Release((D3DResource *)interface_quads_halo2_globals.texture);
	if (interface_quads_halo2_globals.white)
		D3DResource_Release((D3DResource *)interface_quads_halo2_globals.white);
	if (interface_quads_halo2_globals.vertex_shader)
		D3DDevice_DeleteVertexShader(interface_quads_halo2_globals.vertex_shader);
	memset(&interface_quads_halo2_globals, 0, sizeof(interface_quads_halo2_globals));
}

/* K view_stack_activate_frame of a screen frame: the whole screen */
void interface_quads_halo2_begin(
	long width,
	long height)
{
	D3DVIEWPORT8 viewport;

	interface_quads_halo2_globals.width = width;
	interface_quads_halo2_globals.height = height;
	viewport.X = 0;
	viewport.Y = 0;
	viewport.Width = (DWORD)width;
	viewport.Height = (DWORD)height;
	viewport.MinZ = 0.0f;
	viewport.MaxZ = 1.0f;
	D3DDevice_SetViewport(&viewport);
	/* K view_stack_activate_frame: the stencil mode off */
	D3DDevice_SetRenderState(D3DRS_STENCILENABLE, FALSE);
}

/* K text_draw_string (@retail 0x1fa50) and text_draw_characters
(@retail 0x1f070) */
void interface_quads_halo2_draw_string(
	struct short_rectangle_halo2 const *bounds,
	unsigned short const *string,
	struct short_rectangle_halo2 const *clip,
	short *position,
	long line_gap,
	real scale,
	real const *color)
{
	static unsigned long text[TEXT_HALO2_CHARACTER_CAPACITY];
	struct short_rectangle_halo2 wanted_bounds;
	struct short_rectangle_halo2 wanted_clip;

	if (!interface_quads_halo2_globals.active || interface_quads_halo2_globals.width <= 0)
		return;
	text_halo2_decode(TEXT_HALO2_CHARACTER_CAPACITY, string, text);
	if (!*text)
		return;
	/* (ours: no safe area yet; the screen stands for it) */
	wanted_clip.top = 0;
	wanted_clip.left = 0;
	wanted_clip.bottom = (short)interface_quads_halo2_globals.height;
	wanted_clip.right = (short)interface_quads_halo2_globals.width;
	wanted_bounds = bounds ? *bounds : wanted_clip;
	if (clip)
	{
		wanted_clip.top = clip->top < 0 ? 0 : clip->top;
		wanted_clip.left = clip->left < 0 ? 0 : clip->left;
		wanted_clip.bottom = clip->bottom < wanted_clip.bottom ? clip->bottom : wanted_clip.bottom;
		wanted_clip.right = clip->right < wanted_clip.right ? clip->right : wanted_clip.right;
	}
	interface_quads_halo2_set_material((D3DBaseTexture *)interface_quads_halo2_globals.texture, color);
	text_halo2_layout_lines(interface_quads_halo2_draw_glyph, NULL, &wanted_bounds, position, &wanted_clip, (short)line_gap,
		scale, text);
}

/* K interface_render_textured_widget (@retail 0x22a664), with the quad
material in place of the widget's shader: a bitmap's region across four
corners (top left, top right, bottom right, bottom left), in pixels */
void interface_quads_halo2_draw_bitmap(
	struct D3DBaseTexture *texture,
	real const corners[4][2],
	real const coordinates[4][2],
	unsigned long argb)
{
	struct interface_quad_vertex_halo2 vertices[4];
	long i;

	if (!interface_quads_halo2_globals.active || interface_quads_halo2_globals.width <= 0 || !texture)
		return;
	for (i = 0; i < 4; i++)
	{
		vertices[i].x = corners[i][0];
		vertices[i].y = corners[i][1];
		vertices[i].u = coordinates[i][0];
		vertices[i].v = coordinates[i][1];
		vertices[i].color = (D3DCOLOR)argb;
	}
	interface_quads_halo2_set_material(texture, NULL);
	interface_quads_halo2_draw_corners(vertices);
}

/* K render_state_set_blend_mode for the quads that follow */
void interface_quads_halo2_set_blend_mode(
	long mode)
{
	interface_quads_halo2_globals.blend_mode = mode;
}

/* K interface_rectangle_fill: four corners in pixels, clockwise from the top
left, in one color (ours: the quad material over a white texture) */
void interface_quads_halo2_fill(
	real const corners[4][2],
	unsigned long argb)
{
	static real const coordinates[4][2] = { { 0.0f, 0.0f }, { 4.0f, 0.0f }, { 4.0f, 4.0f }, { 0.0f, 4.0f } };

	if (!interface_quads_halo2_globals.white)
		return;
	interface_quads_halo2_draw_bitmap((struct D3DBaseTexture *)interface_quads_halo2_globals.white, corners, coordinates,
		argb);
}

void interface_quads_halo2_statistics(
	long *glyphs_cached,
	long *quads_drawn)
{
	*glyphs_cached = interface_quads_halo2_globals.glyphs_cached;
	*quads_drawn = interface_quads_halo2_globals.quads_drawn;
}

#endif
