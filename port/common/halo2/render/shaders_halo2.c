/*
SHADERS_HALO2.C

Halo 2's shaders (halo2_render.h): a material's pass for a stage of
drawing (its template's tables, the pass tag, the variant), the vertex
program of a section's vertex kind with the streams its inputs ask for, and
the pass's pixel program, textures and states, set through our Direct3D 8
device (port/linux/src/d3d8_gl.c over bgfx).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/render_device.cpp: material_pass_select (@retail 0x4b2d0),
vertex_shader_get_program (@retail 0x1c560 area), vertex_shader_get_variant,
vertex_shader_get_input_mask (@retail 0x1cb70), vertex_shader_build_inputs,
vertex_streams_set_for_geometry (@retail 0x1c8c0),
geometry_part_set_vertex_shader (@retail 0x1caa0), the layout table
g_vertex_stream_descriptor_table (vertex_layouts_halo2.inc);
K/src/rendering/render_lights_shadows_sky.cpp: vertex_element_get_device_type
(@retail 0x35790), vertex_element_get_size (@retail 0x35850);
K/src/rendering/render_queue.cpp: material_stage_choose_variant (@retail 0x15d70).

Ours: the Xbox loads a program into the device's slots and names its inputs
directly (D3DDevice_LoadVertexShaderProgram, SetVertexShaderInputDirect);
our device takes a declaration and the program (D3DDevice_CreateVertexShader),
so each program and stream layout pair is made once and kept.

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
#include "../definitions/globals_definitions_halo2.h"
#include "halo2_render.h"
#include "../mcc/halo2_mcc.h"
#include "shader_animations_halo2.h"
#include "rasterizer/rasterizer_halo2.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

#define SHADER_TAG_HALO2 0x73686164UL /* 'shad' */
#define TEMPLATE_TAG_HALO2 0x7374656DUL /* 'stem' */
#define PASS_TAG_HALO2 0x73706173UL /* 'spas' */
#define VERTEX_SHADER_TAG_HALO2 0x76727478UL /* 'vrtx' */

enum
{
	VERTEX_SHADER_CACHE_HALO2_SIZE = 256,
	VERTEX_STREAMS_HALO2_MAXIMUM = 8, /* K k_maximum_vertex_streams */
	VERTEX_LAYOUT_HALO2_PACKED_NORMAL = 48, /* K _vertex_layout_packed_normal */
	VERTEX_DECLARATION_HALO2_MAXIMUM = 64,
	VERTEX_PROGRAM_HALO2_MAXIMUM_INSTRUCTIONS = 136, /* K k_vertex_instruction_limit */
	/* the stream token and the data token of a declaration (DirectX 8's) */
	D3DVSD_TOKEN_STREAM_HALO2 = 1,
	D3DVSD_TOKEN_STREAMDATA_HALO2 = 2,
};

/* ---------- globals */

static unsigned char const vertex_layouts_halo2[VERTEX_LAYOUT_HALO2_COUNT][VERTEX_LAYOUT_HALO2_BYTES] =
{
#include "vertex_layouts_halo2.inc"
};

struct vertex_shader_cache_entry_halo2
{
	long tag_index;
	long entry_index;
	unsigned char formats[VERTEX_STREAMS_HALO2_MAXIMUM];
	long stream_count;
	DWORD handle;
};

static struct
{
	struct vertex_shader_cache_entry_halo2 entries[VERTEX_SHADER_CACHE_HALO2_SIZE];
	long count;
	long programs_made;
	long failures;
	/* the current draw's streams' headers (the Xbox names each stream's
	buffer and its offset; our SetStreamSource takes a header whose data is
	the first vertex) */
	D3DVertexBuffer streams[VERTEX_STREAMS_HALO2_MAXIMUM];
	/* what each engine texture binds this frame */
	struct D3DBaseTexture *engine_textures[NUMBER_OF_ENGINE_TEXTURES_HALO2];
	D3DPalette *lightmap_palette;
	/* K g_default_palette: the normals' palette, on every stage */
	D3DPalette *default_palette;
	boolean default_palette_failed;
	/* K s_shader_pass_state's pass_definition and variant: the pass whose
	closing render states undo its own when another takes over */
	struct shader_pass_contents_halo2 const *current_contents;
	struct shader_pass_variant_halo2 const *current_variant;
} shaders_halo2_globals;

/* (debug) HALO_H2_ENGINE_DEBUG_PASS="<pass tag in hex>" keeps the pass logs
(debug 4, 8 and 64) to that one pass */
static boolean shaders_halo2_debug_pass(
	unsigned long pass_tag)
{
	static long focus = -2;

	if (focus == -2)
	{
		char const *text = getenv("HALO_H2_ENGINE_DEBUG_PASS");

		focus = text && *text ? (long)strtoul(text, NULL, 16) : NONE;
	}
	return focus == NONE || (unsigned long)focus == pass_tag;
}

/* a pass's material bitmap slots (K shader_state_load_bitmaps) */
struct shader_texture_slot_halo2
{
	long bitmap_tag;
	long frame;
};

static boolean shaders_halo2_first_sight(unsigned long key);
static struct shader_pass_variant_halo2 const *shaders_halo2_pass_lookup(long shader_tag_index, long group, long stage,
	long pass_index, long variant_index, struct shader_pass_contents_halo2 const **contents, long *pass_tag_index,
	struct shader_texture_slot_halo2 *slots);
static void shaders_halo2_input_vector(struct material_shader_halo2 const *shader, long key, float *out);
struct shader_inputs_halo2;
static void shaders_halo2_input_components(struct shader_inputs_halo2 const *inputs, float *out, long key, long component,
	long wave);

/* ---------- (ours) MCC's maps: what the Xbox engine has no data for

An MCC map's passes keep Kirk's tables, bindings, fixed values and render
states, but in place of the Xbox's NV2A vertex microcode and combiner
program they hold Direct3D 11 bytecode, which is MCC's own shader code and
is never read here (render/README.md). So on an MCC map the two programs
of a pass are ours, made from what the pass itself says:
- the vertex program (NV2A microcode written here, for our device to
  translate as it does the Xbox's): the position through Kirk's view
  constants (c[-96..-93], then the screen conversion with c[-86] and
  c[-85], as the Xbox's programs end), a vertex that follows one node (an
  instance) placed by the node's rows first (VERTEX_CONSTANT_HALO2_NODES,
  K visible_entry_set_transform); a stage that samples a material
  bitmap gets the texture coordinate times the pass's vertex value slot of
  its stage (stage 0's from the vertex, the others' from stage 0's, the way
  the Xbox's lightmap_perpixel_tex lays them out), a stage that samples the
  lightmap gets the lightmap coordinate, one that samples the offscreen
  target (Kirk's texture accumulation: the offscreen stage's passes draw
  the material's bitmaps there) its pixel, projected; with a bump stage,
  the light's incident direction in the vertex's frame, into oD1;
- the pixel program, by what the bindings sample (no table per template
  needed so far): the albedo (the offscreen target's texel, else the first
  material bitmap's times each further one's times two, alpha the first's;
  a slot the material leaves empty skipped), times the lightmap's texel
  times two; in a lightmap pass stage 2's material bitmap is the bump map
  and gives the diffuse bump, lightmap * (1 + N.L - L.z). The stage layout
  and that sum are read off the Xbox lightmap passes' combiners (the Xbox
  map's data); the program is ours. No environment, self-illumination or
  specular term yet;
- a fog-mode pass (its stages over engine textures 14 and 15, the depth
  lookup): the Xbox's fog_planar program, the coordinates from the fog's
  rows and the combiners read as math (shaders_mcc_halo2_fog_planar_program),
  its stage constants from MCC's pass inputs (shaders_mcc_halo2_fog_constants);
- the streams as MCC stores them: its own layout numbers (below), read off
  the strides and the same sections' Xbox streams;
- the render states: Direct3D 9's numbers and values, set as our device's;
- the samplers: MCC's bytes (the address modes at 3..5).
Nothing of this is read from an Xbox map. */

enum
{
	SHADER_MCC_HALO2_VARIANT_SIZE = 0x184,
	SHADER_MCC_HALO2_SOURCE_NONE = 0,
	SHADER_MCC_HALO2_SOURCE_TEXCOORD,
	SHADER_MCC_HALO2_SOURCE_LIGHTMAP,
	SHADER_MCC_HALO2_SOURCE_SCREEN,
	SHADER_MCC_HALO2_SOURCE_BUMP,
	/* (a lightmap stage of an object's dynamic-light variant: nothing
	sampled, the light from the lighting record, see below) */
	SHADER_MCC_HALO2_SOURCE_DYNAMIC,
	/* (a lightmap stage of an instance's vertex-color variant: the baked
	color from the instance's color stream, see below) */
	SHADER_MCC_HALO2_SOURCE_VERTEX_COLOR,
	/* (a fog-mode pass's stage over engine texture 14, the depth lookup's
	first bitmap: the two layers' depths, rows -84 and -80) */
	SHADER_MCC_HALO2_SOURCE_FOG_LAYERS,
	/* (over engine texture 15, the second: the fog plane's distance and
	depth, rows -82 and -83) */
	SHADER_MCC_HALO2_SOURCE_FOG_PLANE,
	/* (a lightmap pass's environment cube map, with the bump map and the
	lightmap: the reflection vector, shaders_mcc_halo2_template_programs) */
	SHADER_MCC_HALO2_SOURCE_ENVIRONMENT,
	/* (an object's change-color pass, lit by the lighting record: the
	change-color map on stage 3, in the lightmap's place, with the light's
	directions as SHADER_MCC_HALO2_SOURCE_DYNAMIC gives them;
	shaders_mcc_halo2_change_color_program) */
	SHADER_MCC_HALO2_SOURCE_CHANGE_COLOR,
	/* the registers our program reads its streams in */
	SHADER_MCC_HALO2_REGISTER_POSITION = 0,
	SHADER_MCC_HALO2_REGISTER_TEXCOORD = 1,
	SHADER_MCC_HALO2_REGISTER_LIGHTMAP = 2,
	SHADER_MCC_HALO2_REGISTER_NORMAL = 3,
	SHADER_MCC_HALO2_REGISTER_BINORMAL = 4,
	SHADER_MCC_HALO2_REGISTER_TANGENT = 5,
	SHADER_MCC_HALO2_REGISTER_INCIDENT = 6,
	SHADER_MCC_HALO2_REGISTER_COLOR = 7,
	/* (a model's vertex: its nodes, four bytes of the section's node
	map, and their weights, four bytes, both read as fractions of 255) */
	SHADER_MCC_HALO2_REGISTER_NODES = 8,
	SHADER_MCC_HALO2_REGISTER_WEIGHTS = 9,
	SHADER_MCC_HALO2_TAG = -2,
	SHADER_MCC_HALO2_COMPRESSED = 0x10,
	/* (a transparent-mode pass: each stage's coordinate by its own two
	rows, as the Xbox's transparent_generic programs place them) */
	SHADER_MCC_HALO2_TRANSPARENT = 0x20,
	/* (a lightmap pass with the Xbox's specular: the eye and the light in
	the vertex's frame into oD0 and oD1, as the environment's block gives
	them, without its cube coordinate) */
	SHADER_MCC_HALO2_EYE = 0x40,
	/* K the render globals' vertex shader slot 12 (screen_filter) */
	SHADER_MCC_HALO2_SCREEN_FILTER_SLOT = 12,
	/* K the render globals' vertex shader slot 21 (the weather's fog
	banks, K weather_layer_draw), and its offsets' rows (K
	_vertex_constant_weather_offsets) */
	SHADER_MCC_HALO2_WEATHER_LAYER_SLOT = 21,
	SHADER_MCC_HALO2_WEATHER_OFFSETS = -75,
	/* K the render globals' vertex shader slot 22 (K
	_global_vertex_shader_weather_particles, weather_particles_render) */
	SHADER_MCC_HALO2_WEATHER_PARTICLE_SLOT = 22,
	/* (ours) the rows our dynamic-light program reads: the primary and
	secondary directions toward the light (rows no pass or view writes:
	the view's are -96..-85, the fog's -84..-79, the pass's -78..-63, the
	nodes' from -46) */
	SHADER_MCC_HALO2_CONSTANT_LIGHT = -62,
	/* (ours) the row our skinning reads: x = 765, a node byte read as a
	fraction of 255 made into its first row's offset (three rows a node,
	K's node rows from VERTEX_CONSTANT_HALO2_NODES); y = 1 */
	SHADER_MCC_HALO2_CONSTANT_SKIN = -60,
	/* the NV2A's longest program */
	SHADER_MCC_HALO2_INSTRUCTION_LIMIT = 136,
};

/* a variant of the pass's block: MCC's are 0x184 bytes, the Xbox's to
0x134 then Direct3D 11 bytecode references */
static struct shader_pass_variant_halo2 const *shaders_halo2_variant(
	struct shader_pass_contents_halo2 const *contents,
	long variant_index)
{
	if (halo2_mcc_loaded())
	{
		struct shader_pass_variant_halo2 const *variant = tag_block_halo2_element(&contents->variants, variant_index,
			SHADER_MCC_HALO2_VARIANT_SIZE);

		/* (ours) MCC's dynamic-light variant (an object's, 2) and
		vertex-color variant (an instance's, 1) have no texture bindings:
		their stages live in MCC's bytecode. So they draw with the bitmap
		variant's bindings and values, the lightmap stage lit by our
		program instead: from the lighting record
		(SHADER_MCC_HALO2_SOURCE_DYNAMIC), or the instance's baked colors
		(SHADER_MCC_HALO2_SOURCE_VERTEX_COLOR) */
		if (variant && (variant_index == _lightmap_kind_halo2_object || variant_index == _lightmap_kind_halo2_vertex_colors) &&
			!SHADER_RANGE_HALO2_COUNT(variant->texture_range))
			variant = tag_block_halo2_element(&contents->variants, _lightmap_kind_halo2_bitmap, SHADER_MCC_HALO2_VARIANT_SIZE);
		return variant;
	}
	return TAG_BLOCK_HALO2_GET(&contents->variants, variant_index, struct shader_pass_variant_halo2);
}

/* MCC's stream layouts: (register, device type) per element, a register of
-1 bytes skipped (the type the count), ending 0 0 */
static boolean shaders_mcc_halo2_layout(
	long layout,
	signed char const **elements)
{
	static signed char const position[] = { SHADER_MCC_HALO2_REGISTER_POSITION, 0x32, 0, 0 };
	static signed char const position_node[] = { SHADER_MCC_HALO2_REGISTER_POSITION, 0x32, SHADER_MCC_HALO2_REGISTER_NODES, 0x44,
		0, 0 };
	static signed char const position_nodes[] = { SHADER_MCC_HALO2_REGISTER_POSITION, 0x32, SHADER_MCC_HALO2_REGISTER_NODES, 0x44,
		SHADER_MCC_HALO2_REGISTER_WEIGHTS, 0x44, 0, 0 };
	static signed char const texcoord[] = { SHADER_MCC_HALO2_REGISTER_TEXCOORD, 0x22, 0, 0 };
	static signed char const frame[] = { SHADER_MCC_HALO2_REGISTER_NORMAL, 0x32, SHADER_MCC_HALO2_REGISTER_BINORMAL, 0x32,
		SHADER_MCC_HALO2_REGISTER_TANGENT, 0x32, 0, 0 };
	static signed char const lightmap[] = { SHADER_MCC_HALO2_REGISTER_LIGHTMAP, 0x22, 0, 0 };
	static signed char const incident[] = { SHADER_MCC_HALO2_REGISTER_INCIDENT, 0x32, 0, 0 };
	static signed char const color[] = { SHADER_MCC_HALO2_REGISTER_COLOR, 0x40, 0, 0 };

	switch (layout)
	{
	case 1: *elements = position; return TRUE; /* real3 position */
	case 2: *elements = position_node; return TRUE; /* real3 position, then 4 bytes (a rigid section's node, the first) */
	/* real3 position, four node bytes, four weight bytes (a skinned
	section's, read off the streams: stride 20, the weights' bytes summing
	to about 255, as 80 80 or ff) */
	case 4: case 6: *elements = position_nodes; return TRUE;
	/* (the same 20 bytes, the marines' bodies: 01b's atrium marines, a node
	byte and a weight of ff each vertex read) */
	case 8: *elements = position_nodes; return TRUE;
	case 23: *elements = texcoord; return TRUE; /* real2 texcoord */
	case 25: *elements = frame; return TRUE; /* real3 normal, binormal, tangent */
	case 29: *elements = lightmap; return TRUE; /* real2 lightmap texcoord */
	case 46: *elements = color; return TRUE; /* D3DCOLOR (K _vertex_layout_color: an instance's baked color) */
	case 47: *elements = incident; return TRUE; /* real3 incident direction (an instance's: its baked direction) */
	default: return FALSE;
	}
}

/* one NV2A instruction (the fields as nv2a_vsh.c reads them) */
struct shader_mcc_halo2_operand
{
	unsigned char mux; /* 1 temporary, 2 input, 3 constant */
	unsigned char index;
	unsigned char swizzle; /* two bits a component, x first */
	unsigned char negate;
};

#define MCC_XYZW 0x1B
#define MCC_WWWW 0xFF
#define MCC_XYYY 0x15
#define MCC_ZWWW 0xBF

static void shaders_mcc_halo2_instruction(
	DWORD *out,
	unsigned long mac,
	unsigned long ilu,
	struct shader_mcc_halo2_operand a,
	struct shader_mcc_halo2_operand b,
	struct shader_mcc_halo2_operand c,
	long input,
	long constant,
	unsigned long mac_mask,
	unsigned long temporary,
	unsigned long ilu_mask,
	unsigned long output_mask,
	unsigned long output_address,
	boolean last)
{
	out[0] = 0;
	out[1] = (ilu << 25) | (mac << 21) | ((unsigned long)((constant + 96) & 0xFF) << 13) | ((unsigned long)input << 9) |
		((unsigned long)(a.negate & 1) << 8) | a.swizzle;
	out[2] = ((unsigned long)a.index << 28) | ((unsigned long)a.mux << 26) | ((unsigned long)(b.negate & 1) << 25) |
		((unsigned long)b.swizzle << 17) | ((unsigned long)b.index << 13) | ((unsigned long)b.mux << 11) |
		((unsigned long)(c.negate & 1) << 10) | ((unsigned long)c.swizzle << 2) | ((unsigned long)c.index >> 2);
	out[3] = ((unsigned long)(c.index & 3) << 30) | ((unsigned long)c.mux << 28) | (mac_mask << 24) | (temporary << 20) |
		(ilu_mask << 16) | (output_mask << 12) | (output_mask ? 1UL << 11 : 0) | (output_address << 3) | (last ? 1 : 0);
}

/* the pass's stages: what each samples (SHADER_MCC_HALO2_SOURCE_*) */
static void shaders_mcc_halo2_sources(
	struct shader_pass_contents_halo2 const *contents,
	struct shader_pass_variant_halo2 const *variant,
	long variant_index,
	long mode,
	unsigned char sources[4])
{
	long index;

	memset(sources, SHADER_MCC_HALO2_SOURCE_NONE, 4);
	for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(variant->texture_range); index++)
	{
		struct shader_texture_binding_halo2 const *binding = TAG_BLOCK_HALO2_GET(&contents->texture_bindings,
			SHADER_RANGE_HALO2_FIRST(variant->texture_range) + index, struct shader_texture_binding_halo2);

		if (binding && (shaders_halo2_debug() & 8) && shaders_halo2_first_sight(0x4D000000UL ^ (unsigned long)(size_t)binding))
			shaders_halo2_refused("mcc: binding %ld of %d: stage %d texture %d engine %d flags %d", index,
				(int)SHADER_RANGE_HALO2_COUNT(variant->texture_range), (int)binding->stage, (int)binding->texture,
				(int)binding->engine_texture, (int)binding->flags);
		if (!binding || binding->stage >= 4)
			continue;
		if (binding->texture != SHADER_BINDING_HALO2_NO_TEXTURE && (signed char)binding->texture >= 0 && binding->texture < 8)
			sources[binding->stage] = SHADER_MCC_HALO2_SOURCE_TEXCOORD;
		else if (binding->engine_texture == _engine_texture_halo2_lightmap)
			sources[binding->stage] = SHADER_MCC_HALO2_SOURCE_LIGHTMAP;
		else if (binding->engine_texture == _engine_texture_halo2_offscreen ||
			binding->engine_texture == _engine_texture_halo2_offscreen_with_size)
			sources[binding->stage] = SHADER_MCC_HALO2_SOURCE_SCREEN;
		else if (mode == _render_mode_halo2_fog && binding->engine_texture == _engine_texture_halo2_depth_lookup_first)
			sources[binding->stage] = SHADER_MCC_HALO2_SOURCE_FOG_LAYERS;
		else if (mode == _render_mode_halo2_fog && binding->engine_texture == _engine_texture_halo2_depth_lookup_second)
			sources[binding->stage] = SHADER_MCC_HALO2_SOURCE_FOG_PLANE;
	}
	/* (ours) a lightmap pass lays its stages out as the Xbox's
	lightmap_perpixel passes do: the material's bump map on stage 2, the
	albedo on 0 and 1 (the offscreen target, or the material's own bitmaps
	where the template has no offscreen stage: tex_bump), the lightmap on 3.
	So stage 2's material bitmap is the bump; with the offscreen target the
	other material stages (an environment cube map, not drawn yet) are left
	out */
	if (memchr(sources, SHADER_MCC_HALO2_SOURCE_LIGHTMAP, 4))
	{
		boolean screen = memchr(sources, SHADER_MCC_HALO2_SOURCE_SCREEN, 4) != NULL;

		for (index = 0; index < 4; index++)
		{
			if (sources[index] != SHADER_MCC_HALO2_SOURCE_TEXCOORD)
				continue;
			if (index == 2)
				sources[index] = SHADER_MCC_HALO2_SOURCE_BUMP;
			else if (screen || index == 3)
				sources[index] = SHADER_MCC_HALO2_SOURCE_NONE;
		}
	}
	else if (memchr(sources, SHADER_MCC_HALO2_SOURCE_SCREEN, 4))
	{
		for (index = 0; index < 4; index++)
		{
			if (sources[index] == SHADER_MCC_HALO2_SOURCE_TEXCOORD)
				sources[index] = SHADER_MCC_HALO2_SOURCE_NONE;
		}
	}	/* (ours) the dynamic-light variant: the lightmap stage is lit by the
	lighting record (shaders_halo2_variant) */
	if (variant_index == _lightmap_kind_halo2_object || variant_index == _lightmap_kind_halo2_vertex_colors)
	{
		for (index = 0; index < 4; index++)
		{
			if (sources[index] == SHADER_MCC_HALO2_SOURCE_LIGHTMAP)
				sources[index] = variant_index == _lightmap_kind_halo2_object ? SHADER_MCC_HALO2_SOURCE_DYNAMIC :
					SHADER_MCC_HALO2_SOURCE_VERTEX_COLOR;
		}
	}
}

/* (ours, debug) HALO_H2_ENGINE_MCC_SKIN=0: a model's vertices placed by
the section's first node alone, as before MCC's node bytes were read */
static boolean shaders_mcc_halo2_skin_enabled(
	void)
{
	static long value = -1;

	if (value < 0)
	{
		char const *text = getenv("HALO_H2_ENGINE_MCC_SKIN");

		value = text && *text == '0' ? 0 : 1;
	}
	return value != 0;
}

/* our vertex program for these stages and streams, made once */
static DWORD shaders_mcc_halo2_handle(
	unsigned char const sources[4],
	unsigned char const *formats,
	long stream_count,
	long vertex_kind)
{
	static struct shader_mcc_halo2_operand const v0 = { 2, 0, MCC_XYZW }, r12 = { 1, 12, MCC_XYZW }, r12w = { 1, 12, MCC_WWWW };
	static struct shader_mcc_halo2_operand const r1w = { 1, 1, MCC_WWWW }, r2 = { 1, 2, MCC_XYZW }, none = { 0, 0, 0 };
	static struct shader_mcc_halo2_operand const r3 = { 1, 3, MCC_XYZW }, r0 = { 1, 0, MCC_XYZW }, r9 = { 1, 9, MCC_XYZW };
	static struct shader_mcc_halo2_operand const r8 = { 1, 8, MCC_XYZW };
	struct shader_mcc_halo2_operand constant_xy = { 3, 0, MCC_XYYY }, constant_zw = { 3, 0, MCC_ZWWW };
	struct shader_mcc_halo2_operand constant = { 3, 0, MCC_XYZW }, input = { 2, 0, MCC_XYZW };
	struct shader_mcc_halo2_operand world;
	long key = sources[0] | (sources[1] << 4) | (sources[2] << 8) | (sources[3] << 12) | (vertex_kind << 16);
	/* (a model's section: SHADER_MCC_HALO2_COMPRESSED in the kind, its
	position and coordinates out of the compression rows; the level's
	programs keep their position's instructions exactly, so the depth pass
	and the equal-depth passes after it meet) */
	boolean compressed = (vertex_kind & SHADER_MCC_HALO2_COMPRESSED) != 0;
	boolean transparent = (vertex_kind & SHADER_MCC_HALO2_TRANSPARENT) != 0;
	boolean eye = (vertex_kind & SHADER_MCC_HALO2_EYE) != 0;
	boolean dynamic = memchr(sources, SHADER_MCC_HALO2_SOURCE_DYNAMIC, 4) != NULL;
	boolean sources_done[4] = { FALSE, FALSE, FALSE, FALSE };
	DWORD declaration[VERTEX_DECLARATION_HALO2_MAXIMUM];
	DWORD function[1 + 4 * (SHADER_MCC_HALO2_INSTRUCTION_LIMIT + 64)];
	/* (ours) a model's vertex placed by its own nodes: the node byte(s) of
	MCC's layout 2 (rigid: one node) or 4, 6 and 8 (skinned: four, weighted) */
	long node_weights = 0;
	DWORD *at = function + 1;
	struct vertex_shader_cache_entry_halo2 *cached;
	DWORD handle = 0;
	long count = 0;
	long index;
	long stream;

	for (index = 0; index < shaders_halo2_globals.count; index++)
	{
		cached = &shaders_halo2_globals.entries[index];
		if (cached->tag_index == SHADER_MCC_HALO2_TAG && cached->entry_index == key && cached->stream_count == stream_count &&
			!memcmp(cached->formats, formats, (size_t)stream_count))
		{
			return cached->handle;
		}
	}
	/* the declaration: each stream's elements in our registers */
	for (stream = 0; stream < stream_count; stream++)
	{
		signed char const *elements;

		if (!shaders_mcc_halo2_layout(formats[stream], &elements))
			return 0;
		declaration[count++] = (D3DVSD_TOKEN_STREAM_HALO2 << D3DVSD_TOKENTYPESHIFT) | (DWORD)stream;
		for (; elements[1]; elements += 2)
		{
			long skip = elements[1];

			if (elements[0] >= 0)
			{
				declaration[count++] = (D3DVSD_TOKEN_STREAMDATA_HALO2 << D3DVSD_TOKENTYPESHIFT) |
					((DWORD)(unsigned char)elements[1] << D3DVSD_DATATYPESHIFT) | (DWORD)elements[0];
				continue;
			}
			while (skip > 0)
			{
				long part = skip > 15 ? 15 : skip;

				declaration[count++] = (D3DVSD_TOKEN_STREAMDATA_HALO2 << D3DVSD_TOKENTYPESHIFT) | D3DVSD_DATALOADTYPEMASK |
					0x08000000UL | ((DWORD)part << D3DVSD_SKIPCOUNTSHIFT);
				skip -= part;
			}
		}
	}
	declaration[count++] = D3DVSD_END();
	/* the position out of its compression (K vertex_compression_set_constants'
	rows, RASTERIZER_HALO2_CONSTANT_COMPRESSION: identity where the section
	has none): r9.xyz = v0 * c[74] + c[75], r9.w = v0.w (one constant an
	instruction) */
	if (compressed)
	{
		shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, v0, constant, none, SHADER_MCC_HALO2_REGISTER_POSITION,
			RASTERIZER_HALO2_CONSTANT_COMPRESSION, 0xE, 9, 0, 0, 0, FALSE);
		at += 4;
		shaders_mcc_halo2_instruction(at, 3 /* add */, 0, r9, none, constant, 0, RASTERIZER_HALO2_CONSTANT_COMPRESSION + 1, 0xE, 9, 0,
			0, 0, FALSE);
		at += 4;
	}
	/* a vertex that follows one node (an instance, a section with its
	node): r0.xyz = the node's rows (K VERTEX_CONSTANT_HALO2_NODES, three)
	dph the position */
	vertex_kind &= ~(long)(SHADER_MCC_HALO2_COMPRESSED | SHADER_MCC_HALO2_TRANSPARENT | SHADER_MCC_HALO2_EYE);
	if (compressed && vertex_kind != _vertex_kind_halo2_follows_one_node && shaders_mcc_halo2_skin_enabled())
	{
		for (stream = 0; stream < stream_count; stream++)
		{
			if (formats[stream] == 2)
				node_weights = 1;
			else if (formats[stream] == 4 || formats[stream] == 6 || formats[stream] == 8)
				node_weights = 4;
		}
	}
	/* (as before) a model's rigid section without node bytes follows the
	rows set (the level's rigid parts stay in the world's space) */
	if (compressed && vertex_kind == _vertex_kind_halo2_rigid && !node_weights)
		vertex_kind = _vertex_kind_halo2_follows_one_node;
	if (node_weights)
	{
		/* (ours) each weighted node: r10.x = its byte * 765, a0.x = that
		(its first row's offset), r11.xyz = its rows (relative to a0)
		dph the position, r0.xyz = the sum of r11 * its weight (one
		node: r0 itself). Then a0.x back to the first node, whose rows
		turn the vertex's axes below */
		static unsigned char const broadcast[4] = { 0x00, 0x55, 0xAA, 0xFF };
		struct shader_mcc_halo2_operand node = { 2, 0, 0 }, weight = { 2, 0, 0 };
		struct shader_mcc_halo2_operand const r10x = { 1, 10, 0x00 }, r11 = { 1, 11, MCC_XYZW };
		struct shader_mcc_halo2_operand const skin = { 3, 0, 0x00 };
		long k;

		for (k = 0; k < node_weights; k++)
		{
			node.swizzle = broadcast[k];
			shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, node, skin, none, SHADER_MCC_HALO2_REGISTER_NODES,
				SHADER_MCC_HALO2_CONSTANT_SKIN, 0x8, 10, 0, 0, 0, FALSE);
			at += 4;
			shaders_mcc_halo2_instruction(at, 13 /* arl */, 0, r10x, none, none, 0, 0, 0, 7, 0, 0, 0, FALSE);
			at += 4;
			for (index = 0; index < 3; index++)
			{
				shaders_mcc_halo2_instruction(at, 6 /* dph */, 0, compressed ? r9 : v0, constant, none, SHADER_MCC_HALO2_REGISTER_POSITION,
					VERTEX_CONSTANT_HALO2_NODES + index, 8 >> index, node_weights == 1 ? 0 : 11, 0, 0, 0, FALSE);
				at[3] |= 2; /* the constant relative to a0 */
				at += 4;
			}
			if (node_weights == 1)
				continue;
			weight.swizzle = broadcast[k];
			if (k == 0)
				shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, r11, weight, none, SHADER_MCC_HALO2_REGISTER_WEIGHTS, 0, 0xE, 0, 0, 0,
					0, FALSE);
			else
				shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r11, weight, r0, SHADER_MCC_HALO2_REGISTER_WEIGHTS, 0, 0xE, 0, 0, 0, 0,
					FALSE);
			at += 4;
		}
		if (node_weights > 1)
		{
			/* the weights' bytes sum to 254..256, not 255: r0 / their sum
			(r10.y = v9 . (1,1,1,1), r10.w = 1 / r10.y), else a vertex
			tens of units from the world's origin is off by a few
			tenths */
			struct shader_mcc_halo2_operand const ones = { 3, 0, 0x55 }, r10y = { 1, 10, 0x55 }, r10w = { 1, 10, MCC_WWWW };

			weight.swizzle = MCC_XYZW;
			shaders_mcc_halo2_instruction(at, 7 /* dp4 */, 0, weight, ones, none, SHADER_MCC_HALO2_REGISTER_WEIGHTS,
				SHADER_MCC_HALO2_CONSTANT_SKIN, 0x4, 10, 0, 0, 0, FALSE);
			at += 4;
			shaders_mcc_halo2_instruction(at, 0, 2 /* rcp */, none, none, r10y, 0, 0, 0, 10, 0x1, 0, 0, FALSE);
			at += 4;
			shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, r0, r10w, none, 0, 0, 0xE, 0, 0, 0, 0, FALSE);
			at += 4;
			node.swizzle = broadcast[0];
			shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, node, skin, none, SHADER_MCC_HALO2_REGISTER_NODES,
				SHADER_MCC_HALO2_CONSTANT_SKIN, 0x8, 10, 0, 0, 0, FALSE);
			at += 4;
			shaders_mcc_halo2_instruction(at, 13 /* arl */, 0, r10x, none, none, 0, 0, 0, 7, 0, 0, 0, FALSE);
			at += 4;
		}
	}
	else if (vertex_kind == _vertex_kind_halo2_follows_one_node)
	{
		for (index = 0; index < 3; index++)
		{
			shaders_mcc_halo2_instruction(at, 6 /* dph */, 0, compressed ? r9 : v0, constant, none, SHADER_MCC_HALO2_REGISTER_POSITION,
				VERTEX_CONSTANT_HALO2_NODES + index, 8 >> index,
				0, 0, 0, 0, FALSE);
			at += 4;
		}
	}
	/* the position: dph with the view's rows (K RASTERIZER_HALO2_CONSTANT_VIEW) */
	world = vertex_kind == _vertex_kind_halo2_follows_one_node || node_weights ? r0 : compressed ? r9 : v0;
	for (index = 0; index < 4; index++)
	{
		constant.index = 0;
		shaders_mcc_halo2_instruction(at, 6 /* dph */, 0, world, constant,
			none, SHADER_MCC_HALO2_REGISTER_POSITION, -96 + index, 0, 7, 0, 8 >> index, 0, FALSE);
		at += 4;
	}
	/* stage 0's coordinate (r2) from the vertex and the pass's slot 0. A
	model's coordinates come out of their compression first (MCC keeps
	them as the Xbox's packed values, -1..1, in floats): r8.xy = v1 *
	c[76].xy + c[76].zw */
	input.index = 0;
	if (compressed)
	{
		shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, input, constant_xy, constant_zw, SHADER_MCC_HALO2_REGISTER_TEXCOORD,
			RASTERIZER_HALO2_CONSTANT_COMPRESSION + 2, 0xC, 8, 0, 0, 0, FALSE);
		at += 4;
		shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r8, constant_xy, constant_zw, 0, -78, 0xC, 2, 0, 0, 0, FALSE);
	}
	else
		shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, input, constant_xy, constant_zw, SHADER_MCC_HALO2_REGISTER_TEXCOORD,
			-78, 0xC, 2, 0, 0, 0, FALSE);
	at += 4;
	/* a transparent pass: oTn = (r8 dph c[-78 + 2n], r8 dph c[-77 + 2n])
	(the Xbox's transparent_generic programs; r8.zw stay 0) */
	if (transparent)
	{
		if (!compressed)
		{
			shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, input, none, none, SHADER_MCC_HALO2_REGISTER_TEXCOORD, 0, 0xC, 8, 0, 0, 0,
				FALSE);
			at += 4;
		}
		for (index = 0; index < 4; index++)
		{
			long row;

			if (sources[index] != SHADER_MCC_HALO2_SOURCE_TEXCOORD)
				continue;
			for (row = 0; row < 2; row++)
			{
				shaders_mcc_halo2_instruction(at, 6 /* dph */, 0, r8, constant, none, 0, -78 + 2 * index + row, 0, 7, 0, 8 >> row,
					9 + index, FALSE);
				at += 4;
			}
			sources_done[index] = TRUE;
		}
	}
	for (index = 0; index < 4; index++)
	{
		if (sources_done[index])
			continue;
		if (sources[index] == SHADER_MCC_HALO2_SOURCE_TEXCOORD || sources[index] == SHADER_MCC_HALO2_SOURCE_BUMP ||
			sources[index] == SHADER_MCC_HALO2_SOURCE_CHANGE_COLOR)
		{
			if (index == 0)
				shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, r2, none, none, 0, 0, 0, 7, 0, 0xC, 9, FALSE);
			else
				shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r2, constant_xy, constant_zw, 0, -78 + index, 0, 7, 0, 0xC,
					9 + index, FALSE);
			at += 4;
		}
		else if (sources[index] == SHADER_MCC_HALO2_SOURCE_SCREEN)
		{
			/* the pixel, projected: (clip.xy * c[-86] + c[-85] * clip.w, clip.w) */
			shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, r12, constant, none, 0, -86, 0xE, 3, 0, 0, 0, FALSE);
			at += 4;
			shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r12w, constant, r3, 0, -85, 0xC, 3, 0, 0, 0, FALSE);
			at += 4;
			shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, r12, none, none, 0, 0, 0x1, 3, 0, 0, 0, FALSE);
			at += 4;
			shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, r3, none, none, 0, 0, 0, 7, 0, 0xF, 9 + index, FALSE);
			at += 4;
		}
		else if (sources[index] == SHADER_MCC_HALO2_SOURCE_VERTEX_COLOR)
		{
			/* (the instance's baked color into oD0; none: black) */
			boolean has_color = FALSE;

			for (stream = 0; stream < stream_count; stream++)
				has_color |= formats[stream] == 46;
			if (has_color)
				shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, input, none, none, SHADER_MCC_HALO2_REGISTER_COLOR, 0, 0, 7, 0,
					0xF, 3, FALSE);
			else
				shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, constant, none, none, 0, -91, 0, 7, 0, 0xF, 3, FALSE);
			at += 4;
		}
		else if (sources[index] == SHADER_MCC_HALO2_SOURCE_LIGHTMAP)
		{
			shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, input, none, none, SHADER_MCC_HALO2_REGISTER_LIGHTMAP, 0, 0, 7, 0,
				0xC, 9 + index, FALSE);
			at += 4;
		}
		else if (sources[index] == SHADER_MCC_HALO2_SOURCE_FOG_LAYERS || sources[index] == SHADER_MCC_HALO2_SOURCE_FOG_PLANE)
		{
			/* (ours, the Xbox's fog_planar program's coordinates, read off
			the Xbox map's program) the world position dph two of the
			fog's rows (K fog_set_shader_constants, from -84): the depth
			lookup's first bitmap at (the first layer's depth -84, the
			second layer's -80), its second at (the plane's distance -82,
			its depth -83) */
			long rows[2];

			rows[0] = sources[index] == SHADER_MCC_HALO2_SOURCE_FOG_LAYERS ? RASTERIZER_HALO2_CONSTANT_FOG : RASTERIZER_HALO2_CONSTANT_FOG + 2;
			rows[1] = sources[index] == SHADER_MCC_HALO2_SOURCE_FOG_LAYERS ? RASTERIZER_HALO2_CONSTANT_FOG + 4 : RASTERIZER_HALO2_CONSTANT_FOG + 1;
			shaders_mcc_halo2_instruction(at, 6 /* dph */, 0, world, constant, none, SHADER_MCC_HALO2_REGISTER_POSITION, rows[0], 0, 7, 0,
				0x8, 9 + index, FALSE);
			at += 4;
			shaders_mcc_halo2_instruction(at, 6 /* dph */, 0, world, constant, none, SHADER_MCC_HALO2_REGISTER_POSITION, rows[1], 0, 7, 0,
				0x4, 9 + index, FALSE);
			at += 4;
		}
	}
	/* a bump stage: the light's incident direction (MCC's stream, in the
	vertex's frame) in the frame's axes (tangent, binormal, normal), packed
	into oD1 as x * 0.5 + 0.5 (c[-91].w, Kirk's 0.5) for the pixel program.
	Its length is the light's directionality, so nothing is normalized:
	N.L - L.z by the pixel program is the Xbox's directionality *
	(N.L - L.z) for a unit L. Without the stream, (0.5, 0.5, 0.5): no bump */
	if (memchr(sources, SHADER_MCC_HALO2_SOURCE_BUMP, 4) && !memchr(sources, SHADER_MCC_HALO2_SOURCE_DYNAMIC, 4) &&
		!memchr(sources, SHADER_MCC_HALO2_SOURCE_ENVIRONMENT, 4) && !memchr(sources, SHADER_MCC_HALO2_SOURCE_CHANGE_COLOR, 4) && !eye)
	{
		struct shader_mcc_halo2_operand incident = { 2, 0, MCC_XYZW }, axis = { 2, 0, MCC_XYZW };
		struct shader_mcc_halo2_operand const r5 = { 1, 5, MCC_XYZW };
		struct shader_mcc_halo2_operand half = { 3, 0, MCC_WWWW };
		static unsigned char const axes[3] = { SHADER_MCC_HALO2_REGISTER_TANGENT, SHADER_MCC_HALO2_REGISTER_BINORMAL,
			SHADER_MCC_HALO2_REGISTER_NORMAL };
		boolean has_incident = FALSE;

		for (stream = 0; stream < stream_count; stream++)
			has_incident |= formats[stream] == 47;
		if (has_incident)
		{
			for (index = 0; index < 3; index++)
			{
				/* r5.x/y/z = dp3(v6, axis): the ilu-free mac reads one input
				register, so the axis goes through r5 first */
				shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, axis, none, none, axes[index], 0, 0xF, 6, 0, 0, 0, FALSE);
				at += 4;
				{
					struct shader_mcc_halo2_operand const r6 = { 1, 6, MCC_XYZW };

					shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, incident, r6, none, SHADER_MCC_HALO2_REGISTER_INCIDENT, 0,
						8 >> index, 5, 0, 0, 0, FALSE);
				}
				at += 4;
			}
			shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r5, half, half, 0, -91, 0, 7, 0, 0xE, 4, FALSE);
		}
		else
			shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, half, none, none, 0, -91, 0, 7, 0, 0xE, 4, FALSE);
		at += 4;
	}
	/* (ours) the environment, as the Xbox's lightmap_perpixel_env program
	does it (read off the Xbox map's program as math; written here as our
	NV2A instructions): with L the incident stream (the vertex's frame),
	E = the camera's place (c[-89]) - the position, N, B, T the vertex's
	axes in the world (a vertex that follows one node turned by its rows):
	- oD1.w = |L| (the light's directionality), oD1.xyz = (L/|L|) in the
	  frame's axes (tangent, binormal, normal) * 0.5 + 0.5;
	- oD0.xyz = the camera's backward axis (c[-90]) in the same axes * 0.5 +
	  0.5 (the Xbox's eye vector, one for the view);
	- the cube stage's coordinate, the reflection: 2 (N.E) N - E (c[-90].w
	  is Kirk's 2).
	With SHADER_MCC_HALO2_EYE (a specular pass, no cube) the same oD0 and
	oD1, without the coordinate */
	{
		long environment = NONE;

		for (index = 0; index < 4; index++)
			if (sources[index] == SHADER_MCC_HALO2_SOURCE_ENVIRONMENT)
				environment = index;
		if (environment != NONE || eye)
		{
			static unsigned char const axes[3] = { SHADER_MCC_HALO2_REGISTER_TANGENT, SHADER_MCC_HALO2_REGISTER_BINORMAL,
				SHADER_MCC_HALO2_REGISTER_NORMAL };
			/* the world axes: r10 T, r6 B, r5 N */
			static unsigned char const world_axes[3] = { 10, 6, 5 };
			struct shader_mcc_halo2_operand const r4 = { 1, 4, MCC_XYZW }, r4w = { 1, 4, MCC_WWWW };
			struct shader_mcc_halo2_operand const r5 = { 1, 5, MCC_XYZW }, r7 = { 1, 7, MCC_XYZW }, r7w = { 1, 7, MCC_WWWW };
			struct shader_mcc_halo2_operand const r11 = { 1, 11, MCC_XYZW }, r11_negated = { 1, 11, MCC_XYZW, 1 };
			struct shader_mcc_halo2_operand world_negated = world;
			struct shader_mcc_halo2_operand axis = { 2, 0, MCC_XYZW }, incident = { 2, 0, MCC_XYZW };
			struct shader_mcc_halo2_operand half = { 3, 0, MCC_WWWW }, two = { 3, 0, MCC_WWWW };
			long row;

			world_negated.negate = 1;
			/* r4.w = L.L; r7.w = 1/|L|; r4.xyz = L/|L|; oD1.w = L.L/|L|
			(not with the dynamic light: an object has no incident stream) */
			if (!dynamic)
			{
				shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, incident, incident, none, SHADER_MCC_HALO2_REGISTER_INCIDENT, 0, 0x1,
					4, 0, 0, 0, FALSE);
				at += 4;
				shaders_mcc_halo2_instruction(at, 0, 4 /* rsq */, none, none, r4w, 0, 0, 0, 7, 0x1, 0, 0, FALSE);
				at += 4;
				shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, incident, r7w, none, SHADER_MCC_HALO2_REGISTER_INCIDENT, 0, 0xE, 4, 0,
					0, 0, FALSE);
				at += 4;
				shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, r4w, r7w, none, 0, 0, 0, 7, 0, 0x1, 4, FALSE);
				at += 4;
			}
			/* the axes in the world */
			for (index = 0; index < 3; index++)
			{
				axis.index = 0;
				if (vertex_kind == _vertex_kind_halo2_follows_one_node || node_weights)
				{
					for (row = 0; row < 3; row++)
					{
						shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, axis, constant, none, axes[index], VERTEX_CONSTANT_HALO2_NODES + row,
							8 >> row, world_axes[index], 0, 0, 0, FALSE);
						if (node_weights)
							at[3] |= 2; /* the first node's rows */
						at += 4;
					}
				}
				else
				{
					shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, axis, none, none, axes[index], 0, 0xE, world_axes[index], 0, 0, 0,
						FALSE);
					at += 4;
				}
			}
			/* r11 = E = c[-89] - the position */
			shaders_mcc_halo2_instruction(at, 3 /* add */, 0, constant, none, world_negated, world.mux == 2 ? SHADER_MCC_HALO2_REGISTER_POSITION : 0,
				-89, 0xE, 11, 0, 0, 0, FALSE);
			at += 4;
			/* r7.w = N.E; r7.xyz = N * N.E; oT = r7 * 2 - E */
			if (environment != NONE)
			{
				shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, r5, r11, none, 0, 0, 0x1, 7, 0, 0, 0, FALSE);
				at += 4;
				shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, r5, r7w, none, 0, 0, 0xE, 7, 0, 0, 0, FALSE);
				at += 4;
				shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r7, two, r11_negated, 0, -90, 0, 7, 0, 0xE, 9 + environment, FALSE);
				at += 4;
			}
			if (dynamic)
			{
				/* (the dynamic light, as the Xbox's lightmap_dynamic_env:
				oD0.xyz = normalize(E.T, E.B, E.N) * 0.5 + 0.5, the eye per
				vertex; the lights' directions come below) */
				static struct shader_mcc_halo2_operand const r4x = { 1, 4, 0x00 };

				for (index = 0; index < 3; index++)
				{
					struct shader_mcc_halo2_operand world_axis = { 1, world_axes[index], MCC_XYZW };

					shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, r11, world_axis, none, 0, 0, 8 >> index, 7, 0, 0, 0, FALSE);
					at += 4;
				}
				shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, r7, r7, none, 0, 0, 0x1, 4, 0, 0, 0, FALSE);
				at += 4;
				shaders_mcc_halo2_instruction(at, 0, 4 /* rsq */, none, none, r4w, 0, 0, 0, 4, 0x8, 0, 0, FALSE);
				at += 4;
				shaders_mcc_halo2_instruction(at, 2 /* mul */, 0, r7, r4x, none, 0, 0, 0xE, 7, 0, 0, 0, FALSE);
				at += 4;
				shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r7, half, half, 0, -91, 0, 7, 0, 0xE, 3, FALSE);
				at += 4;
			}
			else
			{
				/* oD0.xyz = (c[-90].T, c[-90].B, c[-90].N) * 0.5 + 0.5 */
				for (index = 0; index < 3; index++)
				{
					struct shader_mcc_halo2_operand world_axis = { 1, world_axes[index], MCC_XYZW };

					shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, world_axis, constant, none, 0, -90, 8 >> index, 7, 0, 0, 0,
						FALSE);
					at += 4;
				}
				shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r7, half, half, 0, -91, 0, 7, 0, 0xE, 3, FALSE);
				at += 4;
				/* oD1.xyz = (L.T, L.B, L.N) * 0.5 + 0.5, in the vertex's own axes */
				for (index = 0; index < 3; index++)
				{
					shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, r4, axis, none, axes[index], 0, 8 >> index, 7, 0, 0, 0, FALSE);
					at += 4;
				}
				shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r7, half, half, 0, -91, 0, 7, 0, 0xE, 4, FALSE);
				at += 4;
			}
		}
	}
	/* (ours) the dynamic light: the directions toward the primary and
	secondary lights (SHADER_MCC_HALO2_CONSTANT_LIGHT, world space) in the
	vertex's frame (tangent, binormal, normal; a vertex that follows one
	node turned by its rows first), packed into oD0 and oD1 as x * 0.5 +
	0.5 for the pixel program */
	if (memchr(sources, SHADER_MCC_HALO2_SOURCE_DYNAMIC, 4) || memchr(sources, SHADER_MCC_HALO2_SOURCE_CHANGE_COLOR, 4))
	{
		static struct shader_mcc_halo2_operand const r4 = { 1, 4, MCC_XYZW }, r7 = { 1, 7, MCC_XYZW };
		static struct shader_mcc_halo2_operand const r10 = { 1, 10, MCC_XYZW };
		static unsigned char const axes[3] = { SHADER_MCC_HALO2_REGISTER_TANGENT, SHADER_MCC_HALO2_REGISTER_BINORMAL,
			SHADER_MCC_HALO2_REGISTER_NORMAL };
		struct shader_mcc_halo2_operand axis = { 2, 0, MCC_XYZW };
		struct shader_mcc_halo2_operand half = { 3, 0, MCC_WWWW };
		long row;

		for (index = 0; index < 3; index++)
		{
			/* r4 = the axis in the world */
			if (vertex_kind == _vertex_kind_halo2_follows_one_node || node_weights)
			{
				for (row = 0; row < 3; row++)
				{
					shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, axis, constant, none, axes[index], VERTEX_CONSTANT_HALO2_NODES + row,
						8 >> row, 4, 0, 0, 0, FALSE);
					if (node_weights)
						at[3] |= 2; /* the first node's rows */
					at += 4;
				}
			}
			else
			{
				shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, axis, none, none, axes[index], 0, 0xE, 4, 0, 0, 0, FALSE);
				at += 4;
			}
			/* r7's and r10's component: the axis . each light's direction */
			shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, r4, constant, none, 0, SHADER_MCC_HALO2_CONSTANT_LIGHT, 8 >> index, 7, 0,
				0, 0, FALSE);
			at += 4;
			shaders_mcc_halo2_instruction(at, 5 /* dp3 */, 0, r4, constant, none, 0, SHADER_MCC_HALO2_CONSTANT_LIGHT + 1, 8 >> index, 10,
				0, 0, 0, FALSE);
			at += 4;
		}
		/* (with the environment, as the Xbox's lightmap_dynamic_env: the
		primary light's direction unpacked into the dynamic stage's
		coordinate, for the render globals' cube that normalizes it, the
		eye in oD0 above) */
		if (memchr(sources, SHADER_MCC_HALO2_SOURCE_ENVIRONMENT, 4) && memchr(sources, SHADER_MCC_HALO2_SOURCE_DYNAMIC, 4))
			shaders_mcc_halo2_instruction(at, 1 /* mov */, 0, r7, none, none, 0, 0, 0, 7, 0, 0xE,
				9 + (long)((unsigned char const *)memchr(sources, SHADER_MCC_HALO2_SOURCE_DYNAMIC, 4) - sources), FALSE);
		else
			shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r7, half, half, 0, -91, 0, 7, 0, 0xE, 3, FALSE);
		at += 4;
		shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r10, half, half, 0, -91, 0, 7, 0, 0xE, 4, FALSE);
		at += 4;
	}
	/* the screen conversion the Xbox's programs end with: oPos.xyz =
	r12 * c[-86], r1.w = rcc(r12.w); oPos.xyz = r12 * r1.w + c[-85] */
	shaders_mcc_halo2_instruction(at, 2 /* mul */, 3 /* rcc */, r12, constant, r12w, 0, -86, 0, 1, 1, 0xE, 0, FALSE);
	at += 4;
	shaders_mcc_halo2_instruction(at, 4 /* mad */, 0, r12, r1w, constant, 0, -85, 0, 7, 0, 0xE, 0, TRUE);
	at += 4;
	if ((at - function - 1) / 4 > SHADER_MCC_HALO2_INSTRUCTION_LIMIT)
		return 0;
	function[0] = ((DWORD)((at - function - 1) / 4) << 16) | 0x2078;
	if (D3DDevice_CreateVertexShader(declaration, function, &handle, 0) < 0 || !handle)
	{
		shaders_halo2_globals.failures++;
		return 0;
	}
	shaders_halo2_globals.programs_made++;
	if (shaders_halo2_globals.count < VERTEX_SHADER_CACHE_HALO2_SIZE)
	{
		cached = &shaders_halo2_globals.entries[shaders_halo2_globals.count++];
		cached->tag_index = SHADER_MCC_HALO2_TAG;
		cached->entry_index = key;
		cached->stream_count = stream_count;
		memcpy(cached->formats, formats, (size_t)stream_count);
		cached->handle = handle;
	}
	return handle;
}

/* (ours) the sky templates' programs, read off the Xbox passes of these
templates (the Xbox maps' combiners; the programs are ours): MCC's sky
passes sample their layers as the Xbox's do, but the layers combine
by the template, not by the stage count:
- sky_one_alpha_env: the sky's bitmap (the last stage) premultiplied by
  its alpha, alpha its alpha (K's environment term over its stage 0 cube,
  t0 * t1 + t2 times the vertex's fresnel, is left out: these skies bind
  the default black cube and additive bitmaps there);
- sky_two_alpha_clouds, sky_one_add_two_plus_two: the layers' product,
  color and alpha, without the doubling;
- sky_one_add_illum_detail: the layers' product, the color times the
  first layer's alpha too (the Xbox's vertex color, 1 here) */
enum
{
	SHADER_MCC_HALO2_RULE_STAGES = 0, /* by the stage count (above) */
	SHADER_MCC_HALO2_RULE_SKY_ALPHA_ENV,
	SHADER_MCC_HALO2_RULE_SKY_PRODUCT,
	SHADER_MCC_HALO2_RULE_SKY_ILLUM,
};

static long shaders_mcc_halo2_rule(
	long shader_tag_index)
{
	static struct
	{
		char const *template_name;
		long rule;
	} const rules[] =
	{
		{ "\\sky_one_alpha_env", SHADER_MCC_HALO2_RULE_SKY_ALPHA_ENV },
		{ "\\sky_two_alpha_clouds", SHADER_MCC_HALO2_RULE_SKY_PRODUCT },
		{ "\\sky_one_add_two_plus_two", SHADER_MCC_HALO2_RULE_SKY_PRODUCT },
		{ "\\sky_one_add_illum_detail", SHADER_MCC_HALO2_RULE_SKY_ILLUM },
	};
	char const *name = shaders_halo2_template_name(shader_tag_index);
	size_t length = strlen(name);
	long index;

	for (index = 0; index < (long)(sizeof(rules) / sizeof(rules[0])); index++)
	{
		size_t suffix = strlen(rules[index].template_name);

		if (length >= suffix && !strcmp(name + length - suffix, rules[index].template_name))
			return rules[index].rule;
	}
	return SHADER_MCC_HALO2_RULE_STAGES;
}

/* (ours) the fog mode's program, fog_planar: written from the Xbox map's
fog_planar pass (its combiners, read as math; MCC's pass is Direct3D 11
bytecode, never read) and Kirk's fog constants (fog_halo2.c). The layers'
lookup t (engine texture 14) and the plane's u (15), then, with the stage
constants the pass's inputs fill (shaders_mcc_halo2_fog_constants):
- stage 0: r0 = c0 * t, r1 = c1 * t.a; r0.a = c0.a * t.a, r1.a = c1.a * t.b;
- stage 1: r0 = r0 * (1 - r0.a) + r1 * (1 - r1.a); r0.a = c0.a * t.b,
  r1.a = c1.a * t.a;
- stage 2: v0 = (1 - r0.a) * (1 - r1.a); v0.a = u.a * c0.a + u.b * c1.a;
- stage 3: r1 = c0 * v0.a, v0 = v0 * (1 - v0.a); r0.a = (1 - c0.a) * v0.a,
  r1.a = c0.a * (1 - v0.b);
- the final combiner: r0 * (1 - r0.a) + r1 * (1 - r1.a), alpha 1 - v0.b
  (the sum clamped).
Its stages read t on the layers' stage and u on the plane's (the Xbox pass
binds them to 0 and 1); FALSE without both */
enum
{
	MCC_PS_ZERO = 0x0,
	MCC_PS_C0 = 0x1,
	MCC_PS_C1 = 0x2,
	MCC_PS_V0 = 0x4,
	MCC_PS_R0 = 0xC,
	MCC_PS_R1 = 0xD,
	MCC_PS_EF = 0xF,
	/* (in an input: the register's alpha; without it an alpha input reads blue) */
	MCC_PS_ALPHA = 0x10,
	/* (in an input: 1 - x) */
	MCC_PS_INVERT = 0x20,
};

#define MCC_PS_INPUTS(a, b, c, d) (((unsigned long)(a) << 24) | ((unsigned long)(b) << 16) | ((unsigned long)(c) << 8) | (unsigned long)(d))
#define MCC_PS_OUTPUTS(ab, cd, sum) (((unsigned long)(sum) << 8) | ((unsigned long)(ab) << 4) | (unsigned long)(cd))

static boolean shaders_mcc_halo2_fog_planar_program(
	unsigned char const sources[4],
	D3DPIXELSHADERDEF *program)
{
	long layers = NONE;
	long plane = NONE;
	unsigned long t, u;
	long index;

	for (index = 0; index < 4; index++)
	{
		if (sources[index] == SHADER_MCC_HALO2_SOURCE_FOG_LAYERS)
			layers = index;
		else if (sources[index] == SHADER_MCC_HALO2_SOURCE_FOG_PLANE)
			plane = index;
	}
	if (layers == NONE || plane == NONE)
		return FALSE;
	t = 8 + (unsigned long)layers;
	u = 8 + (unsigned long)plane;
	program->PSTextureModes = (1UL << (5 * layers)) | (1UL << (5 * plane)); /* project2d */
	program->PSRGBInputs[0] = MCC_PS_INPUTS(MCC_PS_C0, t, MCC_PS_C1, t | MCC_PS_ALPHA);
	program->PSRGBOutputs[0] = MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_R1, 0);
	program->PSAlphaInputs[0] = MCC_PS_INPUTS(MCC_PS_C0 | MCC_PS_ALPHA, t | MCC_PS_ALPHA, MCC_PS_C1 | MCC_PS_ALPHA, t);
	program->PSAlphaOutputs[0] = MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_R1, 0);
	program->PSRGBInputs[1] = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_R0 | MCC_PS_ALPHA | MCC_PS_INVERT, MCC_PS_R1,
		MCC_PS_R1 | MCC_PS_ALPHA | MCC_PS_INVERT);
	program->PSRGBOutputs[1] = MCC_PS_OUTPUTS(0, 0, MCC_PS_R0);
	program->PSAlphaInputs[1] = MCC_PS_INPUTS(MCC_PS_C0 | MCC_PS_ALPHA, t, MCC_PS_C1 | MCC_PS_ALPHA, t | MCC_PS_ALPHA);
	program->PSAlphaOutputs[1] = MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_R1, 0);
	program->PSRGBInputs[2] = MCC_PS_INPUTS(MCC_PS_R0 | MCC_PS_ALPHA | MCC_PS_INVERT, MCC_PS_R1 | MCC_PS_ALPHA | MCC_PS_INVERT,
		MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSRGBOutputs[2] = MCC_PS_OUTPUTS(MCC_PS_V0, 0, 0);
	program->PSAlphaInputs[2] = MCC_PS_INPUTS(u | MCC_PS_ALPHA, MCC_PS_C0 | MCC_PS_ALPHA, u, MCC_PS_C1 | MCC_PS_ALPHA);
	program->PSAlphaOutputs[2] = MCC_PS_OUTPUTS(0, 0, MCC_PS_V0);
	program->PSRGBInputs[3] = MCC_PS_INPUTS(MCC_PS_C0, MCC_PS_V0 | MCC_PS_ALPHA, MCC_PS_V0, MCC_PS_V0 | MCC_PS_ALPHA | MCC_PS_INVERT);
	program->PSRGBOutputs[3] = MCC_PS_OUTPUTS(MCC_PS_R1, MCC_PS_V0, 0);
	program->PSAlphaInputs[3] = MCC_PS_INPUTS(MCC_PS_C0 | MCC_PS_ALPHA | MCC_PS_INVERT, MCC_PS_V0 | MCC_PS_ALPHA, MCC_PS_C0 | MCC_PS_ALPHA,
		MCC_PS_V0 | MCC_PS_INVERT);
	program->PSAlphaOutputs[3] = MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_R1, 0);
	program->PSCombinerCount = 4 | 0x100 | 0x1000 | 0x10000;
	program->PSFinalCombinerInputsABCD = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_R0 | MCC_PS_ALPHA | MCC_PS_INVERT, MCC_PS_ZERO, MCC_PS_EF);
	/* (E, F, G, then the clamped sum) */
	program->PSFinalCombinerInputsEFG = MCC_PS_INPUTS(MCC_PS_R1, MCC_PS_R1 | MCC_PS_ALPHA | MCC_PS_INVERT, MCC_PS_V0 | MCC_PS_INVERT, 0x80);
	return TRUE;
}

/* (ours) the fog_planar program's stage constants from MCC's pass: its
pixel inputs are the Xbox pass's (the same keys, in the same order), but
each target names MCC's constant, not a combiner's. Read against the Xbox
map's pass: MCC's constant n (the target's low four bits, from 1) is stage
(n - 1) / 2's first constant when n is odd, its second when even, and the
target's high four bits say what it fills: 6 the alpha (a scalar), 8 the
color (a vector) */
static void shaders_mcc_halo2_fog_constants(
	struct shader_pass_contents_halo2 const *contents,
	struct shader_pass_variant_halo2 const *variant,
	struct shader_inputs_halo2 const *inputs,
	D3DPIXELSHADERDEF *program)
{
	long index;

	for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(variant->input_pixel_color_range); index++)
	{
		struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&contents->input_targets,
			SHADER_RANGE_HALO2_FIRST(variant->input_pixel_color_range) + index, struct shader_value_target_halo2);
		float values[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		long constant;
		long kind;
		long pixel_stage;
		unsigned long value, mask;
		unsigned long *out;
		long j;

		if (!target)
			continue;
		constant = (target->destination & 0xF) - 1;
		kind = (target->destination >> 4) & 0xF;
		pixel_stage = constant / 2;
		if (constant < 0 || pixel_stage >= 4 || (kind != 6 && kind != 8))
		{
			if (shaders_halo2_first_sight(0x46000000UL ^ (unsigned long)target->destination))
				shaders_halo2_refused("mcc: fog constant target %04x (not read)", (unsigned int)target->destination);
			continue;
		}
		shaders_halo2_input_components(inputs, values, target->source, kind == 6 ? _shader_value_halo2_w : _shader_value_halo2_color,
			_shader_wave_halo2_none);
		for (j = 0; j < 4; j++)
			values[j] = values[j] < 0.0f ? 0.0f : values[j] > 1.0f ? 1.0f : values[j];
		/* (K pack_color4f, as the Xbox's inputs) */
		value = ((unsigned long)lrintf(values[3] * 255.0f) << 24) | ((unsigned long)lrintf(values[0] * 255.0f) << 16) |
			((unsigned long)lrintf(values[1] * 255.0f) << 8) | (unsigned long)lrintf(values[2] * 255.0f);
		mask = kind == 6 ? 0xFF000000UL : 0x00FFFFFFUL;
		out = constant & 1 ? &program->PSConstant1[pixel_stage] : &program->PSConstant0[pixel_stage];
		*out = (*out & ~mask) | (value & mask);
	}
}

/* (ours) MCC's passes that the Xbox draws with a template's own combiner:
the environment term of the lightmap passes and the self-illumination of
the last mode before the lights (K _render_mode_last_before_lights). MCC's
passes are Direct3D 11 bytecode (never read), so each program here is the
Xbox pass's combiner for that template (as the Xbox map builds it from the
template's parts), read as math and built from named registers, with the
Xbox part's own constants; the shader's values come from MCC's pass, its
fixed value and input targets matched one by one with the Xbox pass's
(the same values in the same order; MCC names its constants, where the
Xbox names a stage's). Each builder says its math */
#define MCC_PS_T(n) (8 + (n))
#define MCC_PS_V1 0x5
#define MCC_PS_EXPAND 0x40
#define MCC_PS_HALF_BIAS 0x80
#define MCC_PS_SIGNED 0xC0
#define MCC_PS_SIGNED_NEGATE 0xE0
#define MCC_PS_AB_DOT 0x2000
#define MCC_PS_CD_DOT 0x1000
#define MCC_PS_TIMES_TWO 0x10000
#define MCC_PS_FINAL_STAGE 8

enum
{
	/* a target's channels (K's: red, green, blue, alpha, the color) */
	MCC_CHANNEL_RED = 0,
	MCC_CHANNEL_GREEN = 1,
	MCC_CHANNEL_BLUE = 2,
	MCC_CHANNEL_ALPHA = 3,
	MCC_CHANNEL_COLOR = 4,
	/* MCC's kinds (a target's high four bits) */
	MCC_KIND_X = 0,
	MCC_KIND_Z = 2,
	MCC_KIND_BLUE = 4, /* (dashlight_generic's one-channel target) */
	MCC_KIND_ALPHA = 6,
	MCC_KIND_COLOR = 8,
};

struct shader_mcc_halo2_template_constant
{
	unsigned char mcc_constant; /* the target's low four bits */
	unsigned char mcc_kind;     /* its high four bits */
	unsigned char stage;        /* MCC_PS_FINAL_STAGE: the final combiner's */
	unsigned char second;       /* the stage's C1 */
	unsigned char channel;
};

#define SHADER_MCC_HALO2_ANIMATED_MAXIMUM 16

struct shader_mcc_halo2_animated
{
	long count;
	unsigned short destinations[SHADER_MCC_HALO2_ANIMATED_MAXIMUM];
	unsigned long values[SHADER_MCC_HALO2_ANIMATED_MAXIMUM];
};

struct shader_mcc_halo2_template_program
{
	char const *template_name;
	long mode;
	boolean (*build)(unsigned char const sources[4], D3DPIXELSHADERDEF *program);
	long constant_count;
	struct shader_mcc_halo2_template_constant constants[14];
	/* (a program with a part the shader's switch picks: after build) */
	void (*switched)(long const switches[8], D3DPIXELSHADERDEF *program);
	boolean eye; /* the vertex program's SHADER_MCC_HALO2_EYE */
};

/* tex_bump_env_combined's lightmap pass (the Xbox's lightmap_perpixel_env
program, pass e1bd0048; Ascension's panels_vertical_outdoor), t0 the
albedo, t1 the environment cube, t2 the bump map, t3 the lightmap, v0 the
eye and v1 the light's direction (its directionality in the alpha) from
the vertex program; N = expand(t2), L = expand(v1), E = expand(v0):
- stage 0: r0 = N.L, t2 = N.E; r0.a = L.z, t1.a = expand(v1.a) * t0.a;
- stage 1: r1 = L.E; v1.a = v1.a * N.L - v1.a * L.z (the bump's term);
- stage 2: v0 = N.E * C0 + (1 - N.E) * C1 (perpendicular and parallel
  colors); r1.a = 2 (N.L N.E - L.E / 2) (the reflected light . E);
- stage 3: r0 = lightmap + lightmap * v1.a (the diffuse bump);
  r0.a = N.E * C0.a + (1 - N.E) * C1.a (the environment's brightness);
- stage 4: r1 = r0 . C1.a (C1.a the part's 0.75), v0 = v0 * t1 (the
  environment's color); v1.a = r1.a^2, t1.a = C0.a * t1.a;
- stage 5: r0 = 2 r0 t0, t3 = 2 C0 t3 (the specular color); r1.a = v1.a^2;
- stage 6: v1 = 0, r1.a = 0 (the specular off), or the part the
  shader's switch 5 picks (shaders_mcc_halo2_specular_switched);
- stage 7: v1 = 2 r1.a v1; v0.a = 2 r1.b t0.a (the environment's mask,
  by the light);
- the final combiner: v0 * (v0.a r0.a) + v1 + r0, clamped; alpha 0.
FALSE unless the stages are the template's (albedo, cube, bump, lightmap).
The same words are the Xbox's lightmap_env pass (e1ba0045, tex_bump_env and
tex_bump_env_illum's: Lockout's grav_pad), t0 the offscreen target there */
static boolean shaders_mcc_halo2_environment_combined_program(
	unsigned char const sources[4],
	D3DPIXELSHADERDEF *program)
{
	if ((sources[0] != SHADER_MCC_HALO2_SOURCE_TEXCOORD && sources[0] != SHADER_MCC_HALO2_SOURCE_SCREEN) ||
		sources[1] != SHADER_MCC_HALO2_SOURCE_ENVIRONMENT || sources[2] != SHADER_MCC_HALO2_SOURCE_BUMP ||
		sources[3] != SHADER_MCC_HALO2_SOURCE_LIGHTMAP)
	{
		return FALSE;
	}
	/* project2d, cube map, project2d, project2d */
	program->PSTextureModes = 1UL | (3UL << 5) | (1UL << 10) | (1UL << 15);
	program->PSRGBInputs[0] = MCC_PS_INPUTS(MCC_PS_EXPAND | MCC_PS_T(2), MCC_PS_EXPAND | MCC_PS_V1, MCC_PS_EXPAND | MCC_PS_T(2),
		MCC_PS_EXPAND | MCC_PS_V0);
	program->PSRGBOutputs[0] = MCC_PS_AB_DOT | MCC_PS_CD_DOT | MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_T(2), 0);
	program->PSAlphaInputs[0] = MCC_PS_INPUTS(MCC_PS_EXPAND | MCC_PS_V1, MCC_PS_INVERT | MCC_PS_ZERO,
		MCC_PS_EXPAND | MCC_PS_ALPHA | MCC_PS_V1, MCC_PS_ALPHA | MCC_PS_T(0));
	program->PSAlphaOutputs[0] = MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_T(1), 0);
	program->PSRGBInputs[1] = MCC_PS_INPUTS(MCC_PS_EXPAND | MCC_PS_V1, MCC_PS_EXPAND | MCC_PS_V0, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSRGBOutputs[1] = MCC_PS_AB_DOT | MCC_PS_OUTPUTS(MCC_PS_R1, 0, 0);
	program->PSAlphaInputs[1] = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_V1, MCC_PS_SIGNED | MCC_PS_R0,
		MCC_PS_SIGNED_NEGATE | MCC_PS_ALPHA | MCC_PS_V1, MCC_PS_SIGNED | MCC_PS_ALPHA | MCC_PS_R0);
	program->PSAlphaOutputs[1] = MCC_PS_OUTPUTS(0, 0, MCC_PS_V1);
	program->PSRGBInputs[2] = MCC_PS_INPUTS(MCC_PS_T(2), MCC_PS_C0, MCC_PS_INVERT | MCC_PS_T(2), MCC_PS_C1);
	program->PSRGBOutputs[2] = MCC_PS_OUTPUTS(0, 0, MCC_PS_V0);
	program->PSAlphaInputs[2] = MCC_PS_INPUTS(MCC_PS_SIGNED | MCC_PS_R0, MCC_PS_SIGNED | MCC_PS_T(2), MCC_PS_HALF_BIAS | MCC_PS_ZERO,
		MCC_PS_SIGNED | MCC_PS_R1);
	program->PSAlphaOutputs[2] = MCC_PS_TIMES_TWO | MCC_PS_OUTPUTS(0, 0, MCC_PS_R1);
	program->PSRGBInputs[3] = MCC_PS_INPUTS(MCC_PS_T(3), MCC_PS_INVERT | MCC_PS_ZERO, MCC_PS_T(3), MCC_PS_SIGNED | MCC_PS_ALPHA | MCC_PS_V1);
	program->PSRGBOutputs[3] = MCC_PS_OUTPUTS(0, 0, MCC_PS_R0);
	program->PSAlphaInputs[3] = MCC_PS_INPUTS(MCC_PS_T(2), MCC_PS_ALPHA | MCC_PS_C0, MCC_PS_INVERT | MCC_PS_T(2), MCC_PS_ALPHA | MCC_PS_C1);
	program->PSAlphaOutputs[3] = MCC_PS_OUTPUTS(0, 0, MCC_PS_R0);
	program->PSRGBInputs[4] = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_ALPHA | MCC_PS_C1, MCC_PS_V0, MCC_PS_T(1));
	program->PSRGBOutputs[4] = MCC_PS_AB_DOT | MCC_PS_OUTPUTS(MCC_PS_R1, MCC_PS_V0, 0);
	program->PSAlphaInputs[4] = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_R1, MCC_PS_ALPHA | MCC_PS_R1, MCC_PS_ALPHA | MCC_PS_C0,
		MCC_PS_ALPHA | MCC_PS_T(1));
	program->PSAlphaOutputs[4] = MCC_PS_OUTPUTS(MCC_PS_V1, MCC_PS_T(1), 0);
	program->PSConstant1[4] = 0xC0000000UL; /* (the part's) */
	program->PSRGBInputs[5] = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_T(0), MCC_PS_C0, MCC_PS_T(3));
	program->PSRGBOutputs[5] = MCC_PS_TIMES_TWO | MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_T(3), 0);
	program->PSAlphaInputs[5] = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_V1, MCC_PS_ALPHA | MCC_PS_V1, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSAlphaOutputs[5] = MCC_PS_OUTPUTS(MCC_PS_R1, 0, 0);
	program->PSRGBInputs[6] = MCC_PS_INPUTS(MCC_PS_SIGNED | MCC_PS_ZERO, MCC_PS_INVERT | MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSRGBOutputs[6] = MCC_PS_OUTPUTS(MCC_PS_V1, 0, 0);
	program->PSAlphaInputs[6] = MCC_PS_INPUTS(MCC_PS_SIGNED | MCC_PS_ZERO, MCC_PS_INVERT | MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSAlphaOutputs[6] = MCC_PS_OUTPUTS(MCC_PS_R1, 0, 0);
	program->PSRGBInputs[7] = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_R1, MCC_PS_V1, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSRGBOutputs[7] = MCC_PS_TIMES_TWO | MCC_PS_OUTPUTS(MCC_PS_V1, 0, 0);
	program->PSAlphaInputs[7] = MCC_PS_INPUTS(MCC_PS_R1, MCC_PS_ALPHA | MCC_PS_T(0), MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSAlphaOutputs[7] = MCC_PS_TIMES_TWO | MCC_PS_OUTPUTS(MCC_PS_V0, 0, 0);
	program->PSCombinerCount = 8 | 0x100 | 0x1000 | 0x10000;
	/* A v0, B the EF product, C 0, D v1 + r0; E v0.a, F r0.a, G 0 (the sum clamped) */
	program->PSFinalCombinerInputsABCD = MCC_PS_INPUTS(MCC_PS_V0, MCC_PS_EF, MCC_PS_ZERO, 0x0E);
	program->PSFinalCombinerInputsEFG = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_V0, MCC_PS_ALPHA | MCC_PS_R0, MCC_PS_ZERO, 0x80);
	return TRUE;
}

/* tex_bump_illum and tex_bump_env_illum's self-illumination (the Xbox's
stencil_emissive pass e3db0266; Lockout's trim_lights, grav_pad), t0 the
self-illumination map:
- stage 0: r0 = t0 * C0 (the color);
- stage 1: r1 = r0 . r0;
- the final combiner: r0, alpha r1.b */
static boolean shaders_mcc_halo2_illum_program(
	unsigned char const sources[4],
	D3DPIXELSHADERDEF *program)
{
	if (sources[0] != SHADER_MCC_HALO2_SOURCE_TEXCOORD)
		return FALSE;
	program->PSTextureModes = 1UL;
	program->PSRGBInputs[0] = MCC_PS_INPUTS(MCC_PS_T(0), MCC_PS_C0, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSRGBOutputs[0] = MCC_PS_OUTPUTS(MCC_PS_R0, 0, 0);
	program->PSRGBInputs[1] = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_R0, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSRGBOutputs[1] = MCC_PS_AB_DOT | MCC_PS_OUTPUTS(MCC_PS_R1, 0, 0);
	program->PSCombinerCount = 2 | 0x100 | 0x1000 | 0x10000;
	program->PSFinalCombinerInputsABCD = MCC_PS_INPUTS(MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_R0);
	program->PSFinalCombinerInputsEFG = MCC_PS_INPUTS(MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_R1, 0x80);
	return TRUE;
}

/* tex_bump_illum_3_channel's (the Xbox's pass e6a80533; Ascension's
light_05_white), t0 the map, its red, green and blue each a channel of
light:
- stage 0: r0 = C0 . t0, r1 = C1 . t0 (the red and green channels, C0 and
  C1 the masks); r0.a = t0.b;
- stage 1: r0 = r0 * C0 + r1 * C1 (the first two channels' colors);
- the final combiner: t0.b * (C0 * C0.a) + r0 (the third's color, the
  final combiner's C0), clamped; alpha 1 */
static boolean shaders_mcc_halo2_illum_3_channel_program(
	unsigned char const sources[4],
	D3DPIXELSHADERDEF *program)
{
	if (sources[0] != SHADER_MCC_HALO2_SOURCE_TEXCOORD)
		return FALSE;
	program->PSTextureModes = 1UL;
	program->PSRGBInputs[0] = MCC_PS_INPUTS(MCC_PS_C0, MCC_PS_T(0), MCC_PS_C1, MCC_PS_T(0));
	program->PSRGBOutputs[0] = MCC_PS_AB_DOT | MCC_PS_CD_DOT | MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_R1, 0);
	program->PSAlphaInputs[0] = MCC_PS_INPUTS(MCC_PS_T(0), MCC_PS_INVERT | MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSAlphaOutputs[0] = MCC_PS_OUTPUTS(MCC_PS_R0, 0, 0);
	program->PSRGBInputs[1] = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_C0, MCC_PS_R1, MCC_PS_C1);
	program->PSRGBOutputs[1] = MCC_PS_OUTPUTS(0, 0, MCC_PS_R0);
	program->PSCombinerCount = 2 | 0x100 | 0x1000 | 0x10000;
	program->PSFinalCombinerInputsABCD = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_R0, MCC_PS_EF, MCC_PS_ZERO, MCC_PS_R0);
	program->PSFinalCombinerInputsEFG = MCC_PS_INPUTS(MCC_PS_C0, MCC_PS_ALPHA | MCC_PS_C0, MCC_PS_INVERT | MCC_PS_ZERO, 0x80);
	return TRUE;
}

/* tex_bump_env_illum_3_channel_occlusion_combined's (the Xbox's pass
f2fa1175; Ascension's panel_window), t0 the three channels' map, t1 the
occlusion map (its red, green and blue each a lerp):
- stages 0 to 2: v0 = t0.r * A + t0.g * B + t0.b * C0.a * C (the colors),
  as the 3-channel program;
- stage 3: r0 = t1.r, r1 = t1.g (the part's masks); r0.a = t1.b;
- stages 4 to 6: r0 = lerp(C1, C0, t1.r), r1 = lerp(C1, C0, t1.g),
  v1 = lerp(C1, C0, t1.b) (C1 the part's white);
- stage 7: r0 = r0 * r1, v0 = v0 * v1;
- the final combiner: v0 * r0; alpha 1 */
static boolean shaders_mcc_halo2_illum_3_channel_occlusion_program(
	unsigned char const sources[4],
	D3DPIXELSHADERDEF *program)
{
	long stage;

	if (sources[0] != SHADER_MCC_HALO2_SOURCE_TEXCOORD || sources[1] != SHADER_MCC_HALO2_SOURCE_TEXCOORD)
		return FALSE;
	program->PSTextureModes = 1UL | (1UL << 5);
	program->PSRGBInputs[0] = MCC_PS_INPUTS(MCC_PS_C0, MCC_PS_T(0), MCC_PS_C1, MCC_PS_T(0));
	program->PSRGBOutputs[0] = MCC_PS_AB_DOT | MCC_PS_CD_DOT | MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_R1, 0);
	program->PSAlphaInputs[0] = MCC_PS_INPUTS(MCC_PS_T(0), MCC_PS_INVERT | MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSAlphaOutputs[0] = MCC_PS_OUTPUTS(MCC_PS_R0, 0, 0);
	program->PSRGBInputs[1] = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_C0, MCC_PS_R1, MCC_PS_C1);
	program->PSRGBOutputs[1] = MCC_PS_OUTPUTS(0, 0, MCC_PS_R0);
	program->PSAlphaInputs[1] = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_R0, MCC_PS_ALPHA | MCC_PS_C0, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSAlphaOutputs[1] = MCC_PS_OUTPUTS(MCC_PS_R0, 0, 0);
	program->PSRGBInputs[2] = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_R0, MCC_PS_C0, MCC_PS_R0, MCC_PS_INVERT | MCC_PS_ZERO);
	program->PSRGBOutputs[2] = MCC_PS_OUTPUTS(0, 0, MCC_PS_V0);
	program->PSRGBInputs[3] = MCC_PS_INPUTS(MCC_PS_C0, MCC_PS_T(1), MCC_PS_C1, MCC_PS_T(1));
	program->PSRGBOutputs[3] = MCC_PS_AB_DOT | MCC_PS_CD_DOT | MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_R1, 0);
	program->PSAlphaInputs[3] = MCC_PS_INPUTS(MCC_PS_T(1), MCC_PS_INVERT | MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSAlphaOutputs[3] = MCC_PS_OUTPUTS(MCC_PS_R0, 0, 0);
	program->PSConstant0[3] = 0x00FF0000UL; /* (the part's masks) */
	program->PSConstant1[3] = 0x0000FF00UL;
	program->PSRGBInputs[4] = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_C0, MCC_PS_INVERT | MCC_PS_R0, MCC_PS_C1);
	program->PSRGBOutputs[4] = MCC_PS_OUTPUTS(0, 0, MCC_PS_R0);
	program->PSRGBInputs[5] = MCC_PS_INPUTS(MCC_PS_R1, MCC_PS_C0, MCC_PS_INVERT | MCC_PS_R1, MCC_PS_C1);
	program->PSRGBOutputs[5] = MCC_PS_OUTPUTS(0, 0, MCC_PS_R1);
	program->PSRGBInputs[6] = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_R0, MCC_PS_C0, MCC_PS_INVERT | MCC_PS_ALPHA | MCC_PS_R0, MCC_PS_C1);
	program->PSRGBOutputs[6] = MCC_PS_OUTPUTS(0, 0, MCC_PS_V1);
	for (stage = 4; stage <= 6; stage++)
		program->PSConstant1[stage] = 0x00FFFFFFUL; /* (the part's white) */
	program->PSRGBInputs[7] = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_R1, MCC_PS_V0, MCC_PS_V1);
	program->PSRGBOutputs[7] = MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_V0, 0);
	program->PSCombinerCount = 8 | 0x100 | 0x1000 | 0x10000;
	program->PSFinalCombinerInputsABCD = MCC_PS_INPUTS(MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_EF);
	program->PSFinalCombinerInputsEFG = MCC_PS_INPUTS(MCC_PS_V0, MCC_PS_R0, MCC_PS_INVERT | MCC_PS_ZERO, 0x80);
	return TRUE;
}


/* ---------- (ours) the HUD widgets' programs on an MCC map

The HUD widgets' passes (hud_halo2.c: group 0, stage 1, the interface
bitmap on stage 0) hold no program on an MCC map. Each program here is the
Xbox pass's own, its combiner words read off the Xbox maps' passes (Lockout,
00a_introduction) word for word (test_halo2_render.py compares them), and
the table under it puts MCC's constants where the Xbox's targets go. The
interface bitmaps pack masks in their channels (green the fill, blue the
meter's ramp), so a widget drawn without its program shows its bitmap's
green. */

#define SHADER_MCC_HALO2_HUD_MODE 1 /* the widgets' stage (hud_halo2.c) */

struct shader_mcc_halo2_words
{
	unsigned long texture_modes;
	unsigned long combiner_count;
	unsigned long rgb_inputs[8];
	unsigned long rgb_outputs[8];
	unsigned long alpha_inputs[8];
	unsigned long alpha_outputs[8];
	unsigned long constants0[8];
	unsigned long constants1[8];
	unsigned long final_abcd;
	unsigned long final_efg;
};

static void shaders_mcc_halo2_words_program(
	struct shader_mcc_halo2_words const *words,
	D3DPIXELSHADERDEF *program)
{
	long stage;

	program->PSTextureModes = words->texture_modes;
	program->PSCombinerCount = words->combiner_count;
	for (stage = 0; stage < 8; stage++)
	{
		program->PSRGBInputs[stage] = words->rgb_inputs[stage];
		program->PSRGBOutputs[stage] = words->rgb_outputs[stage];
		program->PSAlphaInputs[stage] = words->alpha_inputs[stage];
		program->PSAlphaOutputs[stage] = words->alpha_outputs[stage];
		program->PSConstant0[stage] = words->constants0[stage];
		program->PSConstant1[stage] = words->constants1[stage];
	}
	program->PSFinalCombinerInputsABCD = words->final_abcd;
	program->PSFinalCombinerInputsEFG = words->final_efg;
}

/* widget_simple_flash (pass e2a2012d) and widget_simple_custom (f2d91154),
one stage, t0 the bitmap:
- simple_flash: r0 = C0 (1 - C0.a) + C1 C0.a (the color and the flash's,
  by the flash's amount); t0.a = t0.a C1.a (the opacity, input 40);
- simple_custom: r0 = C0 (input 36); t0.a = t0.a C0.a (input 40);
- the final combiner: r0, alpha t0.a */
static struct shader_mcc_halo2_words const shaders_mcc_halo2_widget_simple_flash_words =
{
	1, 0x00011101UL,
	{ 0x01310211UL }, { 0x00000C00UL }, { 0x18120000UL }, { 0x00000080UL }, { 0 }, { 0 },
	0x0000000CUL, 0x00001880UL,
};

static struct shader_mcc_halo2_words const shaders_mcc_halo2_widget_simple_custom_words =
{
	1, 0x00011101UL,
	{ 0x01200000UL }, { 0x000000C0UL }, { 0x18110000UL }, { 0x00000080UL }, { 0 }, { 0 },
	0x0000000CUL, 0x00001880UL,
};

/* widget_gradient_flash (pass e29c0127), t0 the bitmap:
- stage 0: t1 = t0.g (C0 the green mask), t1.a = t0.b, t2.a = C0.a (the
  flash's amount);
- stages 1 and 2: t2 = lerp(C1, C0, t1), t3 = lerp(C1, C0, t1) (the
  gradient's two ends, then the flash's);
- stage 3: t2 = lerp(t2, t3, t2.a) (by the flash);
- stage 4: r1 = lerp(C0, C1, t2.a); t0.a = t0.a C0.a (the opacity);
- the final combiner: lerp(t2, r1, t1.a), alpha t0.a */
static struct shader_mcc_halo2_words const shaders_mcc_halo2_widget_gradient_flash_words =
{
	1, 0x00011105UL,
	{ 0x08010000UL, 0x01090229UL, 0x01090229UL, 0x0B1A0A3AUL, 0x021A013AUL },
	{ 0x00002090UL, 0x00000A00UL, 0x00000B00UL, 0x00000A00UL, 0x00000D00UL },
	{ 0x08201120UL, 0, 0, 0, 0x18110000UL },
	{ 0x0000009AUL, 0, 0, 0, 0x00000080UL },
	{ 0x0000FF00UL }, { 0 },
	0x190D0A00UL, 0x00001880UL,
};

/* widget_legacy_meter (pass e2970122) and widget_meter_custom (f2d51150),
the same words, t0 the bitmap (its green the widget, its blue the meter's
ramp):
- stage 0: t2 = t0.g (C0 the green mask); r1.a = t0.b;
- stage 1: r0.a = C0.a - (t0.b - 1/2) (the meter's fill against the ramp);
- stage 2: r0 = lerp(C0, C1, r0... ) = C1 r1.a + C0 (1 - r1.a) (the empty and
  full colors by the ramp);
- stage 3: t1 = r0.a's high bit ? C0 : r0, t1.a = C0.a or C1.a (past the
  fill: the flash color);
- stage 4: t0.a = t0.a + t1.a t2.b; stage 5: t0.a = t0.a C0.a (the
  opacity);
- the final combiner: t1, alpha t0.a */
static struct shader_mcc_halo2_words const shaders_mcc_halo2_widget_legacy_meter_words =
{
	1, 0x00011106UL,
	{ 0x01080000UL, 0, 0x021D013DUL, 0x01200C20UL, 0, 0 },
	{ 0x000020A0UL, 0, 0x00000C00UL, 0x00004900UL, 0, 0 },
	{ 0x08200000UL, 0x1120A820UL, 0, 0x11201220UL, 0x1820190AUL, 0x18110000UL },
	{ 0x000000D0UL, 0x00000C00UL, 0, 0x00004900UL, 0x00000800UL, 0x00000080UL },
	{ 0x0000FF00UL }, { 0, 0, 0, 0xFFFFFFFFUL },
	0x00000009UL, 0x00001880UL,
};

/* shield_test (pass e9d2084d), t0 the bitmap:
- stage 0: r0 = 4 (C0.a - t0) (C0.a the shield's level), r0.a = 8 t0.b;
- stage 1: r0 = lerp(C0, C1, r0.a); r0.a = 1 - 2 r0.b;
- stage 2: r0 = r0 + r0.a C1; r0.a = t0.b + 1/2 - C1.a;
- stage 3: r0 = r0.a's high bit ? C0 : r0, r0.a = C0.a or C1.a;
- stage 4: r0 = r0 C0.a, r0.a = (1 - r0.a) C0.a (the opacity);
- stage 5: r0.a = 1 - r0.a;
- the final combiner: r0 t0.a, alpha r0.a */
static struct shader_mcc_halo2_words const shaders_mcc_halo2_shield_test_words =
{
	1, 0x00011106UL,
	{ 0x1120E820UL, 0x3C011C02UL, 0x0C201C02UL, 0x0C200120UL, 0x0C110000UL, 0 },
	{ 0x00020C00UL, 0x00000C00UL, 0x00000C00UL, 0x00004C00UL, 0x000000C0UL, 0 },
	{ 0x12081208UL, 0x6C200000UL, 0x0820B220UL, 0x12201120UL, 0x3C110000UL, 0x3C200000UL },
	{ 0x00020C00UL, 0x000000C0UL, 0x00000C00UL, 0x00004C00UL, 0x000000C0UL, 0x000000C0UL },
	{ 0, 0, 0, 0xFF000000UL }, { 0xFF000000UL },
	0x0C180000UL, 0x00001C80UL,
};

/* dashlight_generic (pass e7fc0677), t0 the bitmap (its channels three
masks):
- stage 0: t1 = t0.r, t2 = t0.g (C0 and C1 the masks); r0.a = C0.a t0.a;
- stage 1: t3 = t0 . C0 (C0 the blue mask, a color's blue), t1 = t1 C1;
- stage 2: t1 = t1 + C0 t2;
- stage 3: r0 = lerp(t1, C0, t3);
- the final combiner: r0, alpha r0.a */
static struct shader_mcc_halo2_words const shaders_mcc_halo2_dashlight_generic_words =
{
	1, 0x00011104UL,
	{ 0x08010802UL, 0x08010902UL, 0x0920010AUL, 0x2B090B01UL },
	{ 0x0000309AUL, 0x000020B9UL, 0x00000900UL, 0x00000C00UL },
	{ 0x11180000UL }, { 0x000000C0UL },
	{ 0x00FF0000UL }, { 0x0000FF00UL },
	0x0000000CUL, 0x00001C80UL,
};

static boolean shaders_mcc_halo2_widget_simple_flash_program(unsigned char const sources[4], D3DPIXELSHADERDEF *program)
{
	(void)sources;
	shaders_mcc_halo2_words_program(&shaders_mcc_halo2_widget_simple_flash_words, program);
	return TRUE;
}

static boolean shaders_mcc_halo2_widget_simple_custom_program(unsigned char const sources[4], D3DPIXELSHADERDEF *program)
{
	(void)sources;
	shaders_mcc_halo2_words_program(&shaders_mcc_halo2_widget_simple_custom_words, program);
	return TRUE;
}

static boolean shaders_mcc_halo2_widget_gradient_flash_program(unsigned char const sources[4], D3DPIXELSHADERDEF *program)
{
	(void)sources;
	shaders_mcc_halo2_words_program(&shaders_mcc_halo2_widget_gradient_flash_words, program);
	return TRUE;
}

static boolean shaders_mcc_halo2_widget_legacy_meter_program(unsigned char const sources[4], D3DPIXELSHADERDEF *program)
{
	(void)sources;
	shaders_mcc_halo2_words_program(&shaders_mcc_halo2_widget_legacy_meter_words, program);
	return TRUE;
}

/* (ours) MCC's shield_test pass blends the destination by the inverse of
the source's alpha (Direct3D 9's INVSRCALPHA, where the Xbox's pass takes
SRCALPHA; the other widgets' passes blend alike on both), and MCC's bitmap
is its own (past the meter's shape its blue is high, where the Xbox's
bitmap's is not): so stage 5 gives out the darkening itself, t0.a times
stage 4's r0.a, in place of the Xbox's 1 - r0.a. Inside the shape (t0.a 1)
the destination is darkened as the Xbox's is, past it (t0.a 0) it is left */
static boolean shaders_mcc_halo2_shield_test_program(unsigned char const sources[4], D3DPIXELSHADERDEF *program)
{
	(void)sources;
	shaders_mcc_halo2_words_program(&shaders_mcc_halo2_shield_test_words, program);
	program->PSAlphaInputs[5] = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_T(0), MCC_PS_ALPHA | MCC_PS_R0, MCC_PS_ZERO, MCC_PS_ZERO);
	return TRUE;
}

static boolean shaders_mcc_halo2_dashlight_generic_program(unsigned char const sources[4], D3DPIXELSHADERDEF *program)
{
	(void)sources;
	shaders_mcc_halo2_words_program(&shaders_mcc_halo2_dashlight_generic_words, program);
	return TRUE;
}

/* lightmap_tex_detail's bitmap variant (the Xbox's pass e1b60041, the
lightmap pass of tex_bump, tex_bump_illum and the other templates that
share it; Ascension's floors and metal), t0 the albedo, t1 the detail, t2
the bump map, t3 the lightmap, v0 the eye and v1 the light (its
directionality in the alpha) from the vertex program (SHADER_MCC_HALO2_EYE).
The Xbox pass builds it from three parts; their words, read off the Xbox
map's pass:
- stages 0 and 1 as tex_bump_env_combined's (N.L, N.E, L.E; the bump's
  term into v1.a); t1.a = expand(v1.a) t0.a (the specular's mask);
- stage 2: t0 = 2 t0 t1 (the detail); r1.a = 2 (N.L N.E - L.E / 2) (the
  reflected light . E);
- stage 3: r0 = lightmap + lightmap v1.a (the diffuse bump); t1.a = t1.a
  t0.a;
- stage 4: r1 = r0 . C1.a (the light's brightness, C1.a the part's 0.75);
  v1.a = r1.a^2, t1.a = C0.a t1.a (C0.a the specular's strength, input 21);
- stage 5: r0 = 2 r0 t0, t3 = 2 C0 t3 (C0 the specular color); r1.a =
  v1.a^2;
- stage 6, the part the shader's switch 5 picks (the specular's
  exponent): none (v1 = 0), r1.a^2, v1.a, or 2 r1.a^2 - 1; v1 = 2 t3 t1.a
  (the specular color by the lightmap and the mask);
- stage 7: v1 = 2 r1.a v1; v0.a = 2 r1.b t0.a;
- the final combiner: r0 + v1, alpha v0.a */
static struct shader_mcc_halo2_words const shaders_mcc_halo2_tex_detail_words =
{
	1UL | (1UL << 5) | (1UL << 10) | (1UL << 15), 0x00011108UL,
	{ 0x4A454A44UL, 0x45440000UL, 0x08090000UL, 0x0B200BD5UL, 0x0C120000UL, 0x0C08010BUL, 0x0B190000UL, 0x1D050000UL },
	{ 0x000030CAUL, 0x000020D0UL, 0x00010080UL, 0x00000C00UL, 0x000020D0UL, 0x000100CBUL, 0x00010050UL, 0x00010050UL },
	{ 0x45205518UL, 0x15CCF5DCUL, 0xCCCA80CDUL, 0x19180000UL, 0x1D1D1119UL, 0x15150000UL, 0x1D1D0000UL, 0x0D180000UL },
	{ 0x000000C9UL, 0x00000500UL, 0x00010D00UL, 0x00000090UL, 0x00000059UL, 0x000000D0UL, 0x000000D0UL, 0x00010040UL },
	{ 0 }, { 0, 0, 0, 0, 0xC0000000UL },
	0x0C200005UL, 0x00001480UL,
};

static boolean shaders_mcc_halo2_tex_detail_program(unsigned char const sources[4], D3DPIXELSHADERDEF *program)
{
	if (sources[0] != SHADER_MCC_HALO2_SOURCE_TEXCOORD || sources[1] != SHADER_MCC_HALO2_SOURCE_TEXCOORD ||
		sources[2] != SHADER_MCC_HALO2_SOURCE_BUMP || sources[3] != SHADER_MCC_HALO2_SOURCE_LIGHTMAP)
	{
		return FALSE;
	}
	shaders_mcc_halo2_words_program(&shaders_mcc_halo2_tex_detail_words, program);
	return TRUE;
}

/* the specular's part, the Xbox passes' four blocks by the shader's switch
5 (the same in lightmap_tex_detail, lightmap_env and lightmap_perpixel_env) */
static void shaders_mcc_halo2_specular_switched(
	long const switches[8],
	D3DPIXELSHADERDEF *program)
{
	static unsigned long const blocks[4][4] =
	{
		{ 0xC0200000UL, 0x00000050UL, 0xC0200000UL, 0x000000D0UL },
		{ 0x0B190000UL, 0x00010050UL, 0x1D1D0000UL, 0x000000D0UL },
		{ 0x0B190000UL, 0x00010050UL, 0x15200000UL, 0x000000D0UL },
		{ 0x0B190000UL, 0x00010050UL, 0x1D1D8020UL, 0x00010D00UL },
	};
	long block = switches[5] >= 0 && switches[5] < 4 ? switches[5] : 0;

	program->PSRGBInputs[6] = blocks[block][0];
	program->PSRGBOutputs[6] = blocks[block][1];
	program->PSAlphaInputs[6] = blocks[block][2];
	program->PSAlphaOutputs[6] = blocks[block][3];
}

/* (ours) programs by the pass, where several templates share it: the
pass tag's name, the mode, the bitmap variant */
static struct shader_mcc_halo2_template_program const shaders_mcc_halo2_pass_programs[] =
{
	/* the specular's strength (input 21, MCC's 1 alpha) to stage 4's C0
	alpha, its color (MCC's 3) to stage 5's C0 */
	{ "\\lightmap_tex_detail", _render_mode_halo2_lightmap, shaders_mcc_halo2_tex_detail_program, 2,
		{ { 1, MCC_KIND_ALPHA, 4, 0, MCC_CHANNEL_ALPHA }, { 3, MCC_KIND_COLOR, 5, 0, MCC_CHANNEL_COLOR } },
		shaders_mcc_halo2_specular_switched, TRUE },
	/* tex_bump_env_combined's table (the same targets) */
	{ "\\lightmap_env", _render_mode_halo2_lightmap, shaders_mcc_halo2_environment_combined_program, 6,
		{ { 1, MCC_KIND_COLOR, 2, 0, MCC_CHANNEL_COLOR }, { 2, MCC_KIND_COLOR, 2, 1, MCC_CHANNEL_COLOR },
		{ 3, MCC_KIND_ALPHA, 3, 0, MCC_CHANNEL_ALPHA }, { 4, MCC_KIND_ALPHA, 3, 1, MCC_CHANNEL_ALPHA },
		{ 7, MCC_KIND_COLOR, 5, 0, MCC_CHANNEL_COLOR }, { 5, MCC_KIND_ALPHA, 4, 0, MCC_CHANNEL_ALPHA } },
		shaders_mcc_halo2_specular_switched, FALSE },
};

/* (ours) an object's environment on an MCC map (K's lightmap mode, the
object's variant, 2; Lockout's power_modules, generic_grey): the Xbox's
lightmap_env pass, variant 2 (lightmap_dynamic_env, pass e1ba0045), its
three parts' words as they are, 8 stages. t0 the albedo (the Xbox's
offscreen target; ours the material's bitmap, as the bitmap variant),
t1 the environment cube at the reflection, t2 the bump map, t3 the render
globals' bitmap0c (K _engine_texture_globals_0c, a cube) at the primary
light's direction; v0 the eye and v1 the secondary light's direction, in
the vertex's frame (our vertex program, as the Xbox's lightmap_dynamic_env
gives them). N = expand(t2), E = expand(v0), L = expand(t3):
- stage 0: r0 = N.E, r1 = L.E;
- stage 1: t2 = N.L, t3 = N.L2 (L2 = expand(v1)); r0.a = N.E;
- stage 2: r0 = N.L C0 + N.L2 C1 (inputs 15 and 17, the two lights'
  colors); r1.a = 2 (N.L N.E - L.E / 2), the reflected eye . L;
- stage 3: v1 = N.E C0 + (1 - N.E) C1 (fixed colors 5 and 6, the
  specular's); v0.a = r1.a^2;
- stage 4: r1 = C1.a (input 23's alpha), v1 = v1 C0 (input 23, the scaled
  primary color); r1.a = v0.a^2;
- stage 5: v0 = (N.E C0 + (1 - N.E) C1) / 2 (fixed colors 1 and 2, the
  environment's perpendicular and parallel); its alpha the part the
  shader's switch 4 picks (the specular's power);
- stage 6: r0 = 2 (r0 t0 + C0 t0) (C0 input 24, the boosted ambient);
  r1.a = r1.a t0.a, v0.a = 2 r1.b t0.a;
- stage 7: v0 = v0 t1, v1 = 2 r1.a v1; r0.a = N.E C0.a + (1 - N.E) C1.a
  (fixed colors 3 and 4, the environment's brightness);
- the final combiner: v0 v0.a r0.a + v1 + r0, clamped; alpha 0.
FALSE unless the stages are these. Off unless HALO_H2_ENGINE_MCC_DYNAMIC_ENV=1:
not yet seen in a frame (S7s: built and bound for Lockout's distant
power_module parts, level 3, generic_grey, but no pixel changes at the
cameras tried, even with a flat red program; the nearer levels use
power_modual, tex_bump_illum_detail_honor_guard) */
static struct shader_mcc_halo2_words const shaders_mcc_halo2_dynamic_environment_words =
{
	1UL | (3UL << 5) | (1UL << 10) | (3UL << 15), 0x00011108UL,
	{ 0x4A444B44UL, 0x4A4B4A45UL, 0x0A010B02UL, 0x1C013C02UL, 0x12200501UL, 0x1C013C02UL, 0x0C080108UL, 0x0409051DUL },
	{ 0x000030CDUL, 0x000030ABUL, 0x00000C00UL, 0x00000500UL, 0x000000D5UL, 0x00030400UL, 0x00010C00UL, 0x00010045UL },
	{ 0x11200000UL, 0x0C200000UL, 0xCACC80CDUL, 0x1D1D0000UL, 0x14140000UL, 0xC0200000UL, 0x1D180D18UL, 0x1C113C12UL },
	{ 0x000000B0UL, 0x000000C0UL, 0x00010D00UL, 0x00000040UL, 0x000000D0UL, 0x000000D0UL, 0x000100D4UL, 0x00000C00UL },
	{ 0xC0000000UL, 0, 0, 0, 0, 0xC0000000UL, 0xC0000000UL, 0 }, { 0 },
	0x0F1C000EUL, 0x04140080UL,
};

static boolean shaders_mcc_halo2_dynamic_environment_program(
	unsigned char const sources[4],
	D3DPIXELSHADERDEF *program)
{
	if (sources[0] != SHADER_MCC_HALO2_SOURCE_TEXCOORD || sources[1] != SHADER_MCC_HALO2_SOURCE_ENVIRONMENT ||
		sources[2] != SHADER_MCC_HALO2_SOURCE_BUMP || sources[3] != SHADER_MCC_HALO2_SOURCE_DYNAMIC)
	{
		return FALSE;
	}
	shaders_mcc_halo2_words_program(&shaders_mcc_halo2_dynamic_environment_words, program);
	return TRUE;
}

/* stage 5's alpha, the Xbox pass's four blocks by the shader's switch 4
(the rgb is the same in all four) */
static void shaders_mcc_halo2_dynamic_environment_switched(
	long const switches[8],
	D3DPIXELSHADERDEF *program)
{
	static unsigned long const blocks[4][2] =
	{
		{ 0xC0200000UL, 0x000000D0UL },
		{ 0x1D1D0000UL, 0x000000D0UL },
		{ 0x14200000UL, 0x000000D0UL },
		{ 0x1D1DFB20UL, 0x00020D00UL },
	};
	long block = switches[4] >= 0 && switches[4] < 4 ? switches[4] : 0;

	program->PSAlphaInputs[5] = blocks[block][0];
	program->PSAlphaOutputs[5] = blocks[block][1];
}

/* (ours) the inputs MCC's object variant has no targets for (its pass
computes them in its bytecode): K's inputs 15 and 17 to stage 2's C0 and
C1, 23 to stage 4's C0 (color) and C1 (alpha), 24 to stage 6's C0, packed
as K shader_load_input_pixel_colors does (pack_color4f, clamped) */
static void shaders_mcc_halo2_dynamic_environment_inputs(
	struct material_shader_halo2 const *shader,
	D3DPIXELSHADERDEF *program)
{
	static struct { long key; long stage; boolean second; unsigned long mask; } const targets[5] =
	{
		{ _shader_vector_halo2_primary_color, 2, FALSE, 0x00FFFFFFUL },
		{ _shader_vector_halo2_secondary_color, 2, TRUE, 0x00FFFFFFUL },
		{ _shader_vector_halo2_scaled_primary_color, 4, FALSE, 0x00FFFFFFUL },
		{ _shader_vector_halo2_scaled_primary_color, 4, TRUE, 0xFF000000UL },
		{ _shader_vector_halo2_boosted_ambient_color, 6, FALSE, 0x00FFFFFFUL },
	};
	long index;

	for (index = 0; index < 5; index++)
	{
		float values[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		unsigned long value = 0;
		unsigned long *out = targets[index].second ? &program->PSConstant1[targets[index].stage] :
			&program->PSConstant0[targets[index].stage];
		long j;

		shaders_halo2_input_vector(shader, targets[index].key, values);
		for (j = 0; j < 4; j++)
			values[j] = values[j] < 0.0f ? 0.0f : values[j] > 1.0f ? 1.0f : values[j];
		if (targets[index].mask == 0xFF000000UL)
			value = (unsigned long)lrintf(values[3] * 255.0f) << 24;
		else
			value = ((unsigned long)lrintf(values[0] * 255.0f) << 16) | ((unsigned long)lrintf(values[1] * 255.0f) << 8) |
				(unsigned long)lrintf(values[2] * 255.0f);
		*out = (*out & ~targets[index].mask) | value;
	}
}

/* MCC's constants of tex_bump_env_combined's object variant (its fixed
colors are the Xbox's less the first, the Xbox's colors 5 and 6 to MCC's
4 and 5, 1 and 2 to 7 and 8, 3 and 4's alphas to 10 and 11) */
static struct shader_mcc_halo2_template_program const shaders_mcc_halo2_dynamic_environment =
{
	"\\tex_bump_env_combined", _render_mode_halo2_lightmap, shaders_mcc_halo2_dynamic_environment_program, 6,
	{ { 4, MCC_KIND_COLOR, 3, 0, MCC_CHANNEL_COLOR }, { 5, MCC_KIND_COLOR, 3, 1, MCC_CHANNEL_COLOR },
	{ 7, MCC_KIND_COLOR, 5, 0, MCC_CHANNEL_COLOR }, { 8, MCC_KIND_COLOR, 5, 1, MCC_CHANNEL_COLOR },
	{ 10, MCC_KIND_ALPHA, 7, 0, MCC_CHANNEL_ALPHA }, { 11, MCC_KIND_ALPHA, 7, 1, MCC_CHANNEL_ALPHA } },
	shaders_mcc_halo2_dynamic_environment_switched, FALSE,
};

/* the object variant's program for a template with our environment
program, or NULL */
static struct shader_mcc_halo2_template_program const *shaders_mcc_halo2_dynamic_environment_for(
	struct shader_mcc_halo2_template_program const *template_program,
	long mode,
	long variant_index)
{
	char const *value = getenv("HALO_H2_ENGINE_MCC_DYNAMIC_ENV");

	if (!value || value[0] != '1' || mode != _render_mode_halo2_lightmap || variant_index != _lightmap_kind_halo2_object ||
		!template_program || strcmp(template_program->template_name, shaders_mcc_halo2_dynamic_environment.template_name))
	{
		return NULL;
	}
	return &shaders_mcc_halo2_dynamic_environment;
}

/* the HUD's tables: an MCC constant is a stage's C0 or C1 (its color and
its alpha), read off the same shader's targets on both map sets */
#define MCC_HUD_COLOR(constant, stage, second) { constant, MCC_KIND_COLOR, stage, second, MCC_CHANNEL_COLOR }
#define MCC_HUD_ALPHA(constant, stage, second) { constant, MCC_KIND_ALPHA, stage, second, MCC_CHANNEL_ALPHA }

static struct shader_mcc_halo2_template_program const shaders_mcc_halo2_template_programs[] =
{
	/* the Xbox's fixed colors 1 and 2 (perpendicular and parallel) to stage
	2's C0 and C1, 3 and 4 (the environment's brightness) to stage 3's
	alphas, 5 (the specular color) to stage 5's C0, the input 21 to stage
	4's C0 alpha; MCC's constants 1, 2, 3, 4, 7 and 5 */
	{ "\\tex_bump_env_combined", _render_mode_halo2_lightmap, shaders_mcc_halo2_environment_combined_program, 6,
		{ { 1, MCC_KIND_COLOR, 2, 0, MCC_CHANNEL_COLOR }, { 2, MCC_KIND_COLOR, 2, 1, MCC_CHANNEL_COLOR },
		{ 3, MCC_KIND_ALPHA, 3, 0, MCC_CHANNEL_ALPHA }, { 4, MCC_KIND_ALPHA, 3, 1, MCC_CHANNEL_ALPHA },
		{ 7, MCC_KIND_COLOR, 5, 0, MCC_CHANNEL_COLOR }, { 5, MCC_KIND_ALPHA, 4, 0, MCC_CHANNEL_ALPHA } },
		shaders_mcc_halo2_specular_switched, FALSE },
	/* the color to stage 0's C0; MCC's constant 1 */
	{ "\\tex_bump_illum", _render_mode_halo2_last_before_lights, shaders_mcc_halo2_illum_program, 1,
		{ { 1, MCC_KIND_COLOR, 0, 0, MCC_CHANNEL_COLOR } } },
	{ "\\tex_bump_env_illum", _render_mode_halo2_last_before_lights, shaders_mcc_halo2_illum_program, 1,
		{ { 1, MCC_KIND_COLOR, 0, 0, MCC_CHANNEL_COLOR } } },
	/* the masks to stage 0's C0 red and C1 green, the first two colors to
	stage 1's C0 and C1, the third to the final combiner's C0 with its
	strength (MCC's alpha of 3) in that alpha; MCC's constants 1, 2, 3, 4, 5 */
	{ "\\tex_bump_illum_3_channel", _render_mode_halo2_last_before_lights, shaders_mcc_halo2_illum_3_channel_program, 6,
		{ { 1, MCC_KIND_X, 0, 0, MCC_CHANNEL_RED }, { 2, MCC_KIND_Z, 0, 1, MCC_CHANNEL_GREEN },
		{ 3, MCC_KIND_COLOR, 1, 0, MCC_CHANNEL_COLOR }, { 4, MCC_KIND_COLOR, 1, 1, MCC_CHANNEL_COLOR },
		{ 3, MCC_KIND_ALPHA, MCC_PS_FINAL_STAGE, 0, MCC_CHANNEL_ALPHA }, { 5, MCC_KIND_COLOR, MCC_PS_FINAL_STAGE, 0, MCC_CHANNEL_COLOR } } },
	/* as the 3-channel one, the third color to stage 2's C0 and its
	strength to stage 1's C0 alpha, then the occlusion's three colors to
	stages 4, 5 and 6's C0; MCC's constants 1 to 5, 8, 10 and 11 */
	{ "\\tex_bump_env_illum_3_channel_occlusion_combined", _render_mode_halo2_last_before_lights,
		shaders_mcc_halo2_illum_3_channel_occlusion_program, 9,
		{ { 1, MCC_KIND_X, 0, 0, MCC_CHANNEL_RED }, { 2, MCC_KIND_Z, 0, 1, MCC_CHANNEL_GREEN },
		{ 3, MCC_KIND_COLOR, 1, 0, MCC_CHANNEL_COLOR }, { 3, MCC_KIND_ALPHA, 1, 0, MCC_CHANNEL_ALPHA },
		{ 4, MCC_KIND_COLOR, 1, 1, MCC_CHANNEL_COLOR }, { 5, MCC_KIND_COLOR, 2, 0, MCC_CHANNEL_COLOR },
		{ 8, MCC_KIND_COLOR, 4, 0, MCC_CHANNEL_COLOR }, { 10, MCC_KIND_COLOR, 5, 0, MCC_CHANNEL_COLOR },
		{ 11, MCC_KIND_COLOR, 6, 0, MCC_CHANNEL_COLOR } } },
	/* the HUD: widget_simple_flash's color and flash amount (MCC's 1) to
	stage 0's C0, the flash color and opacity (2) to its C1 */
	{ "\\widget_simple_flash", SHADER_MCC_HALO2_HUD_MODE, shaders_mcc_halo2_widget_simple_flash_program, 4,
		{ MCC_HUD_COLOR(1, 0, 0), MCC_HUD_ALPHA(1, 0, 0), MCC_HUD_COLOR(2, 0, 1), MCC_HUD_ALPHA(2, 0, 1) } },
	/* the color (input 36) and opacity (40), MCC's 1, to stage 0's C0 */
	{ "\\widget_simple_custom", SHADER_MCC_HALO2_HUD_MODE, shaders_mcc_halo2_widget_simple_custom_program, 2,
		{ MCC_HUD_COLOR(1, 0, 0), MCC_HUD_ALPHA(1, 0, 0) } },
	/* the flash's amount (MCC's 1 alpha) to stage 0's C0 alpha, the
	gradients' ends (2 to 5) to stages 1 and 2, the flash's colors and the
	opacity (6, 7) to stage 4 */
	{ "\\widget_gradient_flash", SHADER_MCC_HALO2_HUD_MODE, shaders_mcc_halo2_widget_gradient_flash_program, 8,
		{ MCC_HUD_ALPHA(1, 0, 0), MCC_HUD_COLOR(2, 1, 0), MCC_HUD_COLOR(3, 1, 1), MCC_HUD_COLOR(4, 2, 0),
		MCC_HUD_COLOR(5, 2, 1), MCC_HUD_COLOR(6, 4, 0), MCC_HUD_ALPHA(6, 4, 0), MCC_HUD_COLOR(7, 4, 1) } },
	/* the fill (MCC's 2 alpha) to stage 1's C0 alpha, the empty and full
	colors (4, 5) to stage 2, the flash color (6) to stage 3's C0, the
	opacity (8 alpha) to stage 5's C0 alpha; (ours) MCC's ammo_meter
	template, which has no Xbox pass, has the legacy meter's targets
	exactly, so it draws with the legacy meter's program */
	{ "\\widget_legacy_meter", SHADER_MCC_HALO2_HUD_MODE, shaders_mcc_halo2_widget_legacy_meter_program, 5,
		{ MCC_HUD_ALPHA(2, 1, 0), MCC_HUD_COLOR(4, 2, 0), MCC_HUD_COLOR(5, 2, 1), MCC_HUD_COLOR(6, 3, 0),
		MCC_HUD_ALPHA(8, 5, 0) } },
	{ "\\widget_meter_custom", SHADER_MCC_HALO2_HUD_MODE, shaders_mcc_halo2_widget_legacy_meter_program, 5,
		{ MCC_HUD_ALPHA(2, 1, 0), MCC_HUD_COLOR(4, 2, 0), MCC_HUD_COLOR(5, 2, 1), MCC_HUD_COLOR(6, 3, 0),
		MCC_HUD_ALPHA(8, 5, 0) } },
	{ "\\ammo_meter", SHADER_MCC_HALO2_HUD_MODE, shaders_mcc_halo2_widget_legacy_meter_program, 5,
		{ MCC_HUD_ALPHA(2, 1, 0), MCC_HUD_COLOR(4, 2, 0), MCC_HUD_COLOR(5, 2, 1), MCC_HUD_COLOR(6, 3, 0),
		MCC_HUD_ALPHA(8, 5, 0) } },
	/* the level and its color (MCC's 1) to stages 0 to 2's C0, the two
	colors (2, 3) to stage 0 and 1's C1, the recharge color and its
	alpha (4) to stage 2's C1, the flash color (5) to stage 3's C0, its
	alpha (6) to stage 3's C1 alpha, the opacity (7 alpha) to stage 4's C0
	alpha */
	{ "\\shield_test", SHADER_MCC_HALO2_HUD_MODE, shaders_mcc_halo2_shield_test_program, 13,
		{ MCC_HUD_COLOR(1, 0, 0), MCC_HUD_ALPHA(1, 0, 0), MCC_HUD_COLOR(1, 1, 0), MCC_HUD_ALPHA(1, 1, 0),
		MCC_HUD_COLOR(1, 2, 0), MCC_HUD_ALPHA(1, 2, 0), MCC_HUD_COLOR(2, 0, 1), MCC_HUD_COLOR(3, 1, 1),
		MCC_HUD_COLOR(4, 2, 1), MCC_HUD_ALPHA(4, 2, 1), MCC_HUD_COLOR(5, 3, 0), MCC_HUD_ALPHA(6, 3, 1),
		MCC_HUD_ALPHA(7, 4, 0) } },
	/* the dashlight's alpha (MCC's 1) to stage 0's C0 alpha, its blue mask
	(3's blue) to stage 1's C0, the colors (4, 5, 6) to stage 1's C1 and
	stages 2 and 3's C0 */
	{ "\\dashlight_generic", SHADER_MCC_HALO2_HUD_MODE, shaders_mcc_halo2_dashlight_generic_program, 5,
		{ MCC_HUD_ALPHA(1, 0, 0), { 3, MCC_KIND_BLUE, 1, 0, MCC_CHANNEL_BLUE }, MCC_HUD_COLOR(4, 1, 1),
		MCC_HUD_COLOR(5, 2, 0), MCC_HUD_COLOR(6, 3, 0) } },
};

/* (debug, ours: HALO_H2_ENGINE_MCC_ENVIRONMENT=0, HALO_H2_ENGINE_MCC_ILLUM=0
and HALO_H2_ENGINE_MCC_HUD=0 leave these programs out, to compare) */
static boolean shaders_mcc_halo2_template_programs_enabled(
	long mode)
{
	char const *value = getenv(mode == _render_mode_halo2_lightmap ? "HALO_H2_ENGINE_MCC_ENVIRONMENT" :
		mode == SHADER_MCC_HALO2_HUD_MODE ? "HALO_H2_ENGINE_MCC_HUD" : "HALO_H2_ENGINE_MCC_ILLUM");

	return !value || value[0] != '0';
}

/* the template's program for the mode, or NULL */
static struct shader_mcc_halo2_template_program const *shaders_mcc_halo2_template_program(
	long shader_tag_index,
	long mode)
{
	char const *name = shaders_halo2_template_name(shader_tag_index);
	size_t length = strlen(name);
	long index;

	if (!shaders_mcc_halo2_template_programs_enabled(mode))
		return NULL;
	for (index = 0; index < (long)(sizeof(shaders_mcc_halo2_template_programs) / sizeof(shaders_mcc_halo2_template_programs[0]));
		index++)
	{
		char const *suffix = shaders_mcc_halo2_template_programs[index].template_name;
		size_t suffix_length = strlen(suffix);

		if (shaders_mcc_halo2_template_programs[index].mode == mode && length >= suffix_length &&
			!strcmp(name + length - suffix_length, suffix))
		{
			return &shaders_mcc_halo2_template_programs[index];
		}
	}
	return NULL;
}

/* (ours) the animated pixel colors of an MCC map's pass, by MCC's
destinations (shader_animations_halo2_apply's hook) */
static void shaders_mcc_halo2_animated_record(
	void *context,
	unsigned short destination,
	unsigned char channels,
	unsigned long value)
{
	struct shader_mcc_halo2_animated *animated = context;

	(void)channels;
	if (animated->count < SHADER_MCC_HALO2_ANIMATED_MAXIMUM)
	{
		animated->destinations[animated->count] = destination;
		animated->values[animated->count] = value;
		animated->count++;
	}
}

/* the pass's program, where its tag has one (the bitmap variant), or NULL
(debug: HALO_H2_ENGINE_MCC_SPECULAR=0 leaves these out) */
static struct shader_mcc_halo2_template_program const *shaders_mcc_halo2_pass_program(
	long shader_tag_index,
	long mode,
	long pass_index,
	long variant_index)
{
	char const *value = getenv("HALO_H2_ENGINE_MCC_SPECULAR");
	long pass_tag_index = NONE;
	char const *name;
	size_t length;
	long index;

	if ((value && value[0] == '0') || variant_index != _lightmap_kind_halo2_bitmap ||
		!shaders_halo2_pass_lookup(shader_tag_index, 0, mode, pass_index, variant_index, NULL, &pass_tag_index, NULL) ||
		pass_tag_index == NONE)
	{
		return NULL;
	}
	name = cache_files_halo2_tag_name(pass_tag_index);
	length = strlen(name);
	for (index = 0; index < (long)(sizeof(shaders_mcc_halo2_pass_programs) / sizeof(shaders_mcc_halo2_pass_programs[0])); index++)
	{
		char const *suffix = shaders_mcc_halo2_pass_programs[index].template_name;
		size_t suffix_length = strlen(suffix);

		if (shaders_mcc_halo2_pass_programs[index].mode == mode && length >= suffix_length &&
			!strcmp(name + length - suffix_length, suffix))
		{
			return &shaders_mcc_halo2_pass_programs[index];
		}
	}
	return NULL;
}

/* the program's constants from MCC's pass: each fixed value, input and
animated target's MCC constant, by the template's table */
static void shaders_mcc_halo2_template_constants(
	struct shader_mcc_halo2_template_program const *template_program,
	struct shader_pass_tables_halo2 const *tables,
	struct shader_fixed_value_ranges_halo2 const *fixed,
	struct material_shader_data_halo2 const *data,
	struct shader_pass_contents_halo2 const *contents,
	struct shader_pass_variant_halo2 const *variant,
	struct shader_inputs_halo2 const *inputs,
	struct shader_mcc_halo2_animated const *animated,
	D3DPIXELSHADERDEF *program)
{
	static unsigned long const masks[5] = { 0x00FF0000UL, 0x0000FF00UL, 0x000000FFUL, 0xFF000000UL, 0x00FFFFFFUL };
	long pass;

	/* the fixed colors, the inputs, then the animated colors (K
	shader_pass_apply's order: the animations can replace the others) */
	for (pass = 0; pass < 3; pass++)
	{
		long count = pass == 0 ? (fixed ? (long)SHADER_RANGE_HALO2_COUNT(fixed->pixel_color_range) : 0) :
			pass == 1 ? (long)SHADER_RANGE_HALO2_COUNT(variant->input_pixel_color_range) : (animated ? animated->count : 0);
		long index;

		for (index = 0; index < count; index++)
		{
			struct shader_value_target_halo2 const *target = pass == 0 ?
				TAG_BLOCK_HALO2_GET(&tables->fixed_value_targets, SHADER_RANGE_HALO2_FIRST(fixed->pixel_color_range) + index,
					struct shader_value_target_halo2) : pass == 1 ?
				TAG_BLOCK_HALO2_GET(&contents->input_targets, SHADER_RANGE_HALO2_FIRST(variant->input_pixel_color_range) + index,
					struct shader_value_target_halo2) : NULL;
			unsigned short destination = target ? target->destination : animated->destinations[index];
			unsigned long value = 0;
			boolean have_value = FALSE;
			long j, k;

			if (!target && pass != 2)
				continue;
			for (j = 0; j < template_program->constant_count; j++)
			{
				struct shader_mcc_halo2_template_constant const *entry = &template_program->constants[j];
				unsigned long *out;

				if (entry->mcc_constant != (destination & 0xF) || entry->mcc_kind != ((destination >> 4) & 0xF))
					continue;
				if (pass == 2)
				{
					/* (a one-channel target takes the curve's value, the
					alpha the recorder keeps it in, as the Xbox's does) */
					value = animated->values[index];
					if (entry->channel < MCC_CHANNEL_ALPHA)
						value = (value >> 24) * 0x01010101UL;
				}
				else if (!have_value && pass == 0)
				{
					unsigned long const *color = TAG_BLOCK_HALO2_GET(&data->colors, target->source, unsigned long);

					if (!color)
						break;
					value = *color;
				}
				else if (!have_value)
				{
					float values[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

					shaders_halo2_input_components(inputs, values, target->source, entry->channel == MCC_CHANNEL_ALPHA ?
						_shader_value_halo2_w : _shader_value_halo2_color, _shader_wave_halo2_none);
					for (k = 0; k < 4; k++)
						values[k] = values[k] < 0.0f ? 0.0f : values[k] > 1.0f ? 1.0f : values[k];
					/* (K pack_color4f, as the Xbox's inputs) */
					value = ((unsigned long)lrintf(values[3] * 255.0f) << 24) | ((unsigned long)lrintf(values[0] * 255.0f) << 16) |
						((unsigned long)lrintf(values[1] * 255.0f) << 8) | (unsigned long)lrintf(values[2] * 255.0f);
				}
				have_value = TRUE;
				if (entry->stage == MCC_PS_FINAL_STAGE)
					out = entry->second ? &program->PSFinalCombinerConstant1 : &program->PSFinalCombinerConstant0;
				else
					out = entry->second ? &program->PSConstant1[entry->stage] : &program->PSConstant0[entry->stage];
				*out = (*out & ~masks[entry->channel]) | (value & masks[entry->channel]);
			}
			if (!have_value && shaders_halo2_first_sight(0x45000000UL ^ (unsigned long)destination ^ ((unsigned long)pass << 16)))
				shaders_halo2_refused("mcc: %s: %s target %04x (not read)", template_program->template_name,
					pass == 2 ? "animated" : "constant", (unsigned int)destination);
		}
	}
}

/* (ours) MCC's change-color passes on an object (K's lightmap mode, the
object's variant, 2): lightmap_tex_one_change_color,
lightmap_tex_two_change_color and lightmap_tex_four_change_color. MCC
draws an object's change colors in this one pass; its object variant has
no texture bindings (they are in MCC's bytecode), and the one-color pass
has none in any variant. The Xbox draws them in two: the texture mode's
default_texture_two/four_change_color (the albedo and the change colors
into the offscreen target) and the lightmap mode's old_lightmap_tangentspace
over it, or for the one-color pass its own lightmap_tex_one_change_color
(everything in one). So each program here is those Xbox passes' combiners,
read as math from the Xbox maps (Lockout, 00a), folded into one pass of
eight stages:
- the light: K's dynamic variant, ambient * N.z + primary * max(N.Lp, 0) +
  secondary * max(N.Ls, 0), N the bump's normal, Lp and Ls from oD0 and oD1
  (our vertex program's, as the dynamic light's), the colors the lighting
  record's;
- the albedo: the one-color pass's base * lerp(1, the change color, the
  mask); the two- and four-color passes' base * detail * 2 (clamped, as the
  offscreen target keeps it), times lerp(1, change color i, the map's
  channel i) for each of two (red, green) or four (red, green, blue, alpha);
- the pixel: 2 * albedo * light, clamped. For the two- and four-color
  passes the change colors multiply after that clamp (eight stages leave no
  room before it): the same unless 2 * albedo * light passes 1.
Not drawn yet: the Xbox's specular term (the one-color pass's own, and
old_lightmap_tangentspace's dynamic variant: (R.L)^8 by the shader's two
fixed colors, lerped by N.E, times the gloss in the base's alpha).
The stages: t0 the base, t1 the detail (the one-color pass: the mask),
t2 the bump, t3 the change-color map (the one-color pass: nothing, the
dynamic light). The pass's own slots, by the Xbox pass's bindings: the
one-color pass's 1, 2, 0 on stages 0, 1, 2; the two- and four-color
passes' MCC bindings, with slot 3 (MCC's stage 4) on stage 3. Each
change color is the pass's input (MCC's constants 3 to 6, the Xbox's
inputs 3, 4, 21, 22; the one-color pass: K's input 3, the Xbox pass's
target, MCC's pass has none). HALO_H2_ENGINE_MCC_CHANGE_COLOR=0 (debug)
leaves these out */
static long shaders_mcc_halo2_change_color_kind(
	long shader_tag_index,
	long mode,
	long pass_index,
	long variant_index)
{
	static long enabled = -1;
	static char const *const names[3] = { "\\lightmap_tex_one_change_color", "\\lightmap_tex_two_change_color",
		"\\lightmap_tex_four_change_color" };
	static long const kinds[3] = { 1, 2, 4 };
	long pass_tag_index = NONE;
	char const *name;
	size_t length;
	long index;

	if (enabled < 0)
	{
		char const *text = getenv("HALO_H2_ENGINE_MCC_CHANGE_COLOR");

		enabled = text && *text == '0' ? 0 : 1;
	}
	if (!enabled || !halo2_mcc_loaded() || mode != _render_mode_halo2_lightmap || variant_index != _lightmap_kind_halo2_object ||
		!shaders_halo2_pass_lookup(shader_tag_index, 0, mode, pass_index, variant_index, NULL, &pass_tag_index, NULL) ||
		pass_tag_index == NONE)
	{
		return 0;
	}
	name = cache_files_halo2_tag_name(pass_tag_index);
	length = strlen(name);
	for (index = 0; index < 3; index++)
	{
		size_t suffix = strlen(names[index]);

		if (length >= suffix && !strcmp(name + length - suffix, names[index]))
			return kinds[index];
	}
	return 0;
}

/* the stages' sources for the kind (see above); 0 where the pass isn't the
kind's (the two- and four-color passes: their bindings' base, detail, bump
and the dynamic light) */
static long shaders_mcc_halo2_change_color_sources(
	long kind,
	unsigned char sources[4])
{
	if (kind == 1)
	{
		sources[0] = sources[1] = SHADER_MCC_HALO2_SOURCE_TEXCOORD;
		sources[2] = SHADER_MCC_HALO2_SOURCE_BUMP;
		sources[3] = SHADER_MCC_HALO2_SOURCE_DYNAMIC;
		return kind;
	}
	if (kind && sources[0] == SHADER_MCC_HALO2_SOURCE_TEXCOORD && sources[1] == SHADER_MCC_HALO2_SOURCE_TEXCOORD &&
		sources[2] == SHADER_MCC_HALO2_SOURCE_BUMP && sources[3] == SHADER_MCC_HALO2_SOURCE_DYNAMIC)
	{
		sources[3] = SHADER_MCC_HALO2_SOURCE_CHANGE_COLOR;
		return kind;
	}
	return 0;
}

/* the light's first two stages: r1 = N.Lp, v0 = N.Ls; then r1 = max(r1, 0) *
primary + max(v0, 0) * secondary; with r0.a = N.z (the ambient's) and, where
asked, v1.a = N.z instead and r0.a = t3.b */
static void shaders_mcc_halo2_change_color_light(
	D3DPIXELSHADERDEF *program,
	unsigned long const light_colors[3],
	boolean four)
{
	program->PSRGBInputs[0] = MCC_PS_INPUTS(MCC_PS_EXPAND | MCC_PS_T(2), MCC_PS_EXPAND | MCC_PS_V0, MCC_PS_EXPAND | MCC_PS_T(2),
		MCC_PS_EXPAND | MCC_PS_V1);
	program->PSRGBOutputs[0] = MCC_PS_AB_DOT | MCC_PS_CD_DOT | MCC_PS_OUTPUTS(MCC_PS_R1, MCC_PS_V0, 0);
	if (four)
	{
		program->PSAlphaInputs[0] = MCC_PS_INPUTS(MCC_PS_T(3), MCC_PS_INVERT | MCC_PS_ZERO, MCC_PS_EXPAND | MCC_PS_T(2),
			MCC_PS_INVERT | MCC_PS_ZERO);
		program->PSAlphaOutputs[0] = MCC_PS_OUTPUTS(MCC_PS_R0, MCC_PS_V1, 0);
	}
	else
	{
		program->PSAlphaInputs[0] = MCC_PS_INPUTS(MCC_PS_EXPAND | MCC_PS_T(2), MCC_PS_INVERT | MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_ZERO);
		program->PSAlphaOutputs[0] = MCC_PS_OUTPUTS(MCC_PS_R0, 0, 0);
	}
	program->PSRGBInputs[1] = MCC_PS_INPUTS(MCC_PS_R1, MCC_PS_C0, MCC_PS_V0, MCC_PS_C1);
	program->PSRGBOutputs[1] = MCC_PS_OUTPUTS(0, 0, MCC_PS_R1);
	program->PSConstant0[1] = light_colors[1];
	program->PSConstant1[1] = light_colors[2];
}

/* the program for the kind (see above), its light and the one-color
pass's change color set; FALSE unless the sources are the kind's */
static boolean shaders_mcc_halo2_change_color_program(
	long kind,
	unsigned char const sources[4],
	unsigned long const light_colors[3],
	unsigned long change_color,
	D3DPIXELSHADERDEF *program)
{
	memset(program, 0, sizeof(*program));
	if (sources[0] != SHADER_MCC_HALO2_SOURCE_TEXCOORD || sources[1] != SHADER_MCC_HALO2_SOURCE_TEXCOORD ||
		sources[2] != SHADER_MCC_HALO2_SOURCE_BUMP)
	{
		return FALSE;
	}
	if (kind == 1)
	{
		if (sources[3] != SHADER_MCC_HALO2_SOURCE_DYNAMIC)
			return FALSE;
		program->PSTextureModes = 1UL | (1UL << 5) | (1UL << 10);
		shaders_mcc_halo2_change_color_light(program, light_colors, FALSE);
		/* stage 2: t1 = (1 - t1) + t1 * C0 (the change color: K's input 3) */
		program->PSConstant0[2] = change_color;
		program->PSRGBInputs[2] = MCC_PS_INPUTS(MCC_PS_INVERT | MCC_PS_T(1), MCC_PS_INVERT | MCC_PS_ZERO, MCC_PS_T(1), MCC_PS_C0);
		program->PSRGBOutputs[2] = MCC_PS_OUTPUTS(0, 0, MCC_PS_T(1));
		/* stage 3: t0 = t0 * t1 (the albedo); t2 = N.z * C1 (the ambient) */
		program->PSRGBInputs[3] = MCC_PS_INPUTS(MCC_PS_T(0), MCC_PS_T(1), MCC_PS_ALPHA | MCC_PS_R0, MCC_PS_C1);
		program->PSRGBOutputs[3] = MCC_PS_OUTPUTS(MCC_PS_T(0), MCC_PS_T(2), 0);
		program->PSConstant1[3] = light_colors[0];
		/* stage 4: r0 = 2 (r1 t0 + t2 t0) */
		program->PSRGBInputs[4] = MCC_PS_INPUTS(MCC_PS_R1, MCC_PS_T(0), MCC_PS_T(2), MCC_PS_T(0));
		program->PSRGBOutputs[4] = MCC_PS_TIMES_TWO | MCC_PS_OUTPUTS(0, 0, MCC_PS_R0);
		program->PSCombinerCount = 5 | 0x100 | 0x1000 | 0x10000;
		program->PSFinalCombinerInputsABCD = MCC_PS_INPUTS(MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_R0);
		program->PSFinalCombinerInputsEFG = MCC_PS_INPUTS(MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_INVERT | MCC_PS_ZERO, 0x80);
		return TRUE;
	}
	if (sources[3] != SHADER_MCC_HALO2_SOURCE_CHANGE_COLOR)
		return FALSE;
	program->PSTextureModes = 1UL | (1UL << 5) | (1UL << 10) | (1UL << 15);
	shaders_mcc_halo2_change_color_light(program, light_colors, kind == 4);
	/* stage 2: v0 = t3.r, v1 = t3.g (C0 and C1 the masks) */
	program->PSRGBInputs[2] = MCC_PS_INPUTS(MCC_PS_C0, MCC_PS_T(3), MCC_PS_C1, MCC_PS_T(3));
	program->PSRGBOutputs[2] = MCC_PS_AB_DOT | MCC_PS_CD_DOT | MCC_PS_OUTPUTS(MCC_PS_V0, MCC_PS_V1, 0);
	program->PSConstant0[2] = 0x00FF0000UL;
	program->PSConstant1[2] = 0x0000FF00UL;
	/* stage 3: v0 = t3.r (1 - C0), v1 = t3.g (1 - C1) (C0, C1 the first two
	change colors) */
	program->PSRGBInputs[3] = MCC_PS_INPUTS(MCC_PS_V0, MCC_PS_INVERT | MCC_PS_C0, MCC_PS_V1, MCC_PS_INVERT | MCC_PS_C1);
	program->PSRGBOutputs[3] = MCC_PS_OUTPUTS(MCC_PS_V0, MCC_PS_V1, 0);
	if (kind == 2)
	{
		/* stage 4: v0 = (1 - v0)(1 - v1) (the two lerps' product); t2 = N.z * C1 */
		program->PSRGBInputs[4] = MCC_PS_INPUTS(MCC_PS_INVERT | MCC_PS_V0, MCC_PS_INVERT | MCC_PS_V1, MCC_PS_ALPHA | MCC_PS_R0,
			MCC_PS_C1);
		program->PSRGBOutputs[4] = MCC_PS_OUTPUTS(MCC_PS_V0, MCC_PS_T(2), 0);
		program->PSConstant1[4] = light_colors[0];
		/* stage 5: t3 = 2 t0 t1 (the albedo, clamped) */
		program->PSRGBInputs[5] = MCC_PS_INPUTS(MCC_PS_T(0), MCC_PS_T(1), MCC_PS_ZERO, MCC_PS_ZERO);
		program->PSRGBOutputs[5] = MCC_PS_TIMES_TWO | MCC_PS_OUTPUTS(MCC_PS_T(3), 0, 0);
		/* stage 6: r0 = 2 (r1 t3 + t2 t3) */
		program->PSRGBInputs[6] = MCC_PS_INPUTS(MCC_PS_R1, MCC_PS_T(3), MCC_PS_T(2), MCC_PS_T(3));
		program->PSRGBOutputs[6] = MCC_PS_TIMES_TWO | MCC_PS_OUTPUTS(0, 0, MCC_PS_R0);
		program->PSCombinerCount = 7 | 0x100 | 0x1000 | 0x10000;
		/* the final combiner: r0 * v0 */
		program->PSFinalCombinerInputsABCD = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_V0, MCC_PS_ZERO, MCC_PS_ZERO);
		program->PSFinalCombinerInputsEFG = MCC_PS_INPUTS(MCC_PS_ZERO, MCC_PS_ZERO, MCC_PS_INVERT | MCC_PS_ZERO, 0x80);
		return TRUE;
	}
	/* stage 4: t2 = t3.b (1 - C0), t3 = t3.a (1 - C1) (the other two) */
	program->PSRGBInputs[4] = MCC_PS_INPUTS(MCC_PS_ALPHA | MCC_PS_R0, MCC_PS_INVERT | MCC_PS_C0, MCC_PS_ALPHA | MCC_PS_T(3),
		MCC_PS_INVERT | MCC_PS_C1);
	program->PSRGBOutputs[4] = MCC_PS_OUTPUTS(MCC_PS_T(2), MCC_PS_T(3), 0);
	/* stage 5: v0 = (1 - v0)(1 - v1), t2 = (1 - t2)(1 - t3) (the lerps) */
	program->PSRGBInputs[5] = MCC_PS_INPUTS(MCC_PS_INVERT | MCC_PS_V0, MCC_PS_INVERT | MCC_PS_V1, MCC_PS_INVERT | MCC_PS_T(2),
		MCC_PS_INVERT | MCC_PS_T(3));
	program->PSRGBOutputs[5] = MCC_PS_OUTPUTS(MCC_PS_V0, MCC_PS_T(2), 0);
	/* stage 6: t3 = 2 t0 t1 (the albedo, clamped); t1 = 2 N.z * C1 (C1 half
	the ambient) */
	program->PSRGBInputs[6] = MCC_PS_INPUTS(MCC_PS_T(0), MCC_PS_T(1), MCC_PS_ALPHA | MCC_PS_V1, MCC_PS_C1);
	program->PSRGBOutputs[6] = MCC_PS_TIMES_TWO | MCC_PS_OUTPUTS(MCC_PS_T(3), MCC_PS_T(1), 0);
	program->PSConstant1[6] = 0xFF000000UL | ((light_colors[0] >> 1) & 0x007F7F7FUL);
	/* stage 7: r0 = 2 (r1 t3 + t1 t3) */
	program->PSRGBInputs[7] = MCC_PS_INPUTS(MCC_PS_R1, MCC_PS_T(3), MCC_PS_T(1), MCC_PS_T(3));
	program->PSRGBOutputs[7] = MCC_PS_TIMES_TWO | MCC_PS_OUTPUTS(0, 0, MCC_PS_R0);
	program->PSCombinerCount = 8 | 0x100 | 0x1000 | 0x10000;
	/* the final combiner: r0 * (v0 * t2) */
	program->PSFinalCombinerInputsABCD = MCC_PS_INPUTS(MCC_PS_R0, MCC_PS_EF, MCC_PS_ZERO, MCC_PS_ZERO);
	program->PSFinalCombinerInputsEFG = MCC_PS_INPUTS(MCC_PS_V0, MCC_PS_T(2), MCC_PS_INVERT | MCC_PS_ZERO, 0x80);
	return TRUE;
}

/* the two- and four-color passes' change colors: MCC's constants 3 to 6
to stage 3's C0 and C1, then stage 4's (the four-color pass's) */
static struct shader_mcc_halo2_template_program const shaders_mcc_halo2_change_color_constants =
{
	"\\lightmap_tex_two_or_four_change_color", _render_mode_halo2_lightmap, NULL, 4,
	{ { 3, MCC_KIND_COLOR, 3, 0, MCC_CHANNEL_COLOR }, { 4, MCC_KIND_COLOR, 3, 1, MCC_CHANNEL_COLOR },
	{ 5, MCC_KIND_COLOR, 4, 0, MCC_CHANNEL_COLOR }, { 6, MCC_KIND_COLOR, 4, 1, MCC_CHANNEL_COLOR } }
};

/* our pixel program for the stages (see above); FALSE: the pass samples
nothing we make a program for (the fog mode's is
shaders_mcc_halo2_fog_planar_program's).
- the albedo into r0, by how many material (or offscreen target) stages
  the pass has, as the Xbox's passes of these templates combine them: one,
  its texel; two, t0 * t1 * 2 (alpha t0's * t1's); three, a detail blend,
  lerp(t1, t2, t0.a) * t0 * 2; four, t0 * t1 * 2 with t2's * t3's alpha
  (an alpha test's mask);
- with the lightmap: r0 = albedo * lightmap * 2, and with a bump stage the
  Xbox lightmap passes' diffuse bump, lightmap * (1 + N.L - L.z), N the
  bump map's normal and L the incident direction from oD1 (see the vertex
  program). No specular, environment or self-illumination term yet */
static boolean shaders_mcc_halo2_pixel_program(
	unsigned char const sources[4],
	long rule,
	unsigned long const light_colors[3],
	D3DPIXELSHADERDEF *program)
{
	long first = NONE;
	long lightmap = NONE;
	long dynamic = NONE;
	long vertex_color = NONE;
	long bump = NONE;
	long stages = 0;
	long index;

	long materials[4];
	long material_count = 0;

	memset(program, 0, sizeof(*program));
	if (memchr(sources, SHADER_MCC_HALO2_SOURCE_FOG_LAYERS, 4) || memchr(sources, SHADER_MCC_HALO2_SOURCE_FOG_PLANE, 4))
		return shaders_mcc_halo2_fog_planar_program(sources, program);
	for (index = 0; index < 4; index++)
	{
		if (sources[index] == SHADER_MCC_HALO2_SOURCE_NONE)
			continue;
		if (sources[index] == SHADER_MCC_HALO2_SOURCE_DYNAMIC)
		{
			dynamic = index;
			continue;
		}
		if (sources[index] == SHADER_MCC_HALO2_SOURCE_VERTEX_COLOR)
		{
			vertex_color = index;
			continue;
		}
		program->PSTextureModes |= 1UL << (5 * index); /* project2d */
		if (sources[index] == SHADER_MCC_HALO2_SOURCE_LIGHTMAP)
			lightmap = index;
		else if (sources[index] == SHADER_MCC_HALO2_SOURCE_BUMP)
			bump = index;
		else
			materials[material_count++] = index;
	}
	if (rule != SHADER_MCC_HALO2_RULE_STAGES && material_count)
	{
		/* (a sky template's layers, see shaders_mcc_halo2_rule) */
		unsigned long last = 8 + (unsigned long)materials[material_count - 1];
		unsigned long t0 = 8 + (unsigned long)materials[0];

		if (rule == SHADER_MCC_HALO2_RULE_SKY_ALPHA_ENV)
		{
			/* r0 = t.rgb * t.a, alpha t.a; the other stages not sampled */
			program->PSTextureModes = 1UL << (5 * materials[material_count - 1]);
			program->PSRGBInputs[stages] = (last << 24) | ((0x10 | last) << 16);
			program->PSAlphaInputs[stages] = ((0x10 | last) << 24) | (0x30UL << 16);
			program->PSRGBOutputs[stages] = 0xC0;
			program->PSAlphaOutputs[stages] = 0xC0;
			stages++;
		}
		else
		{
			/* r0 = t0 (times 1), then r0 *= each further layer */
			program->PSRGBInputs[stages] = (t0 << 24) | (0x20UL << 16);
			program->PSAlphaInputs[stages] = ((0x10 | t0) << 24) | (0x30UL << 16);
			program->PSRGBOutputs[stages] = 0xC0;
			program->PSAlphaOutputs[stages] = 0xC0;
			stages++;
			for (index = 1; index < material_count; index++)
			{
				unsigned long t = 8 + (unsigned long)materials[index];

				program->PSRGBInputs[stages] = (0x0CUL << 24) | (t << 16);
				program->PSAlphaInputs[stages] = (0x1CUL << 24) | ((0x10 | t) << 16);
				program->PSRGBOutputs[stages] = 0xC0;
				program->PSAlphaOutputs[stages] = 0xC0;
				stages++;
			}
			if (rule == SHADER_MCC_HALO2_RULE_SKY_ILLUM)
			{
				program->PSRGBInputs[stages] = (0x0CUL << 24) | ((0x10 | t0) << 16);
				program->PSRGBOutputs[stages] = 0xC0;
				stages++;
			}
		}
		material_count = 0;
	}
	if (material_count)
	{
		unsigned long t0 = 8 + (unsigned long)materials[0];

		first = materials[0];
		if (material_count == 1)
		{
			/* r0 = t0, its alpha too */
			program->PSRGBInputs[stages] = (t0 << 24) | (0x20UL << 16);
			program->PSAlphaInputs[stages] = ((0x10 | t0) << 24) | (0x30UL << 16);
			program->PSRGBOutputs[stages] = 0xC0;
			program->PSAlphaOutputs[stages] = 0xC0;
			stages++;
		}
		else if (material_count == 3)
		{
			/* a detail blend: r0 = lerp(t1, t2, t0.a), then r0 * t0 * 2 */
			unsigned long t1 = 8 + (unsigned long)materials[1], t2 = 8 + (unsigned long)materials[2];

			program->PSRGBInputs[stages] = ((0x30 | t0) << 24) | (t1 << 16) | ((0x10 | t0) << 8) | t2;
			program->PSAlphaInputs[stages] = ((0x30 | t0) << 24) | ((0x10 | t1) << 16) | ((0x10 | t0) << 8) | (0x10 | t2);
			program->PSRGBOutputs[stages] = 0xC00;
			program->PSAlphaOutputs[stages] = 0xC00;
			stages++;
			program->PSRGBInputs[stages] = (0x0CUL << 24) | (t0 << 16);
			program->PSRGBOutputs[stages] = 0xC0 | (0x10UL << 12);
			stages++;
		}
		else
		{
			/* r0 = t0 * t1 * 2; alpha t0's * t1's, or with four, t2's *
			t3's (an alpha test's mask) */
			unsigned long t1 = 8 + (unsigned long)materials[1];

			program->PSRGBInputs[stages] = (t0 << 24) | (t1 << 16);
			program->PSRGBOutputs[stages] = 0xC0 | (0x10UL << 12);
			program->PSAlphaInputs[stages] = material_count >= 4 ?
				(((0x10UL | (8 + (unsigned long)materials[2])) << 24) | ((0x10UL | (8 + (unsigned long)materials[3])) << 16)) :
				(((0x10UL | t0) << 24) | ((0x10UL | t1) << 16));
			program->PSAlphaOutputs[stages] = 0xC0;
			stages++;
		}
	}
	if (dynamic != NONE)
	{
		/* (ours) the dynamic light: ambient + primary color * max(N.Lp, 0) +
		secondary color * max(N.Ls, 0), N the bump map's normal (else the
		frame's normal, c0 = (0.5, 0.5, 1)), Lp and Ls from oD0 and oD1;
		the colors are the lighting record's (light_colors: boosted
		ambient, primary, secondary), each stage's own constants */
		unsigned long normal = bump != NONE ? 8 + (unsigned long)bump : 0x01;

		if (bump == NONE)
			program->PSConstant0[stages] = 0xFF8080FFUL;
		/* r1 = expand(N) . expand(v0); v0 = expand(N) . expand(v1) */
		program->PSRGBInputs[stages] = ((0x40 | normal) << 24) | (0x44UL << 16) | ((0x40 | normal) << 8) | 0x45UL;
		program->PSRGBOutputs[stages] = (0x3UL << 12) | 0xD4;
		stages++;
		/* r1 = max(r1, 0) * primary + max(v0, 0) * secondary */
		program->PSConstant0[stages] = light_colors[1];
		program->PSConstant1[stages] = light_colors[2];
		program->PSRGBInputs[stages] = (0x0DUL << 24) | (0x01UL << 16) | (0x04UL << 8) | 0x02UL;
		program->PSRGBOutputs[stages] = 0xD00;
		stages++;
		/* r1 = r1 + ambient */
		program->PSConstant0[stages] = light_colors[0];
		program->PSRGBInputs[stages] = (0x0DUL << 24) | (0x20UL << 16) | (0x01UL << 8) | 0x20UL;
		program->PSRGBOutputs[stages] = 0xD00;
		stages++;
		if (first == NONE)
		{
			program->PSRGBInputs[stages] = (0x0DUL << 24) | (0x20UL << 16);
			program->PSAlphaInputs[stages] = (0x20UL << 24) | (0x30UL << 16);
			program->PSAlphaOutputs[stages] = 0xC0;
		}
		else
			program->PSRGBInputs[stages] = (0x0CUL << 24) | (0x0DUL << 16);
		/* (times two, as the Xbox's dynamic passes) */
		program->PSRGBOutputs[stages] = 0xC0 | (0x10UL << 12);
		stages++;
	}
	if (lightmap != NONE || vertex_color != NONE)
	{
		/* (the lightmap's texel, or an instance's baked color in v0) */
		unsigned long light = lightmap != NONE ? 8 + (unsigned long)lightmap : 0x04;

		if (bump != NONE)
		{
			unsigned long normal = 8 + (unsigned long)bump;

			/* r1 = expand(N) . expand(v1); r1.a = expand(v1.b) */
			program->PSRGBInputs[stages] = ((0x40 | normal) << 24) | (0x45UL << 16);
			program->PSRGBOutputs[stages] = (0x2UL << 12) | 0xD0;
			program->PSAlphaInputs[stages] = (0x45UL << 24) | (0x20UL << 16);
			program->PSAlphaOutputs[stages] = 0xD0;
			stages++;
			/* r1 = r1 - r1.a */
			program->PSRGBInputs[stages] = (0xCDUL << 24) | (0x20UL << 16) | (0xFDUL << 8) | 0x20UL;
			program->PSRGBOutputs[stages] = 0xD00;
			stages++;
			/* r1 = lightmap + lightmap * r1 */
			program->PSRGBInputs[stages] = (light << 24) | (0x20UL << 16) | (light << 8) | 0xCDUL;
			program->PSRGBOutputs[stages] = 0xD00;
			stages++;
			light = 0x0D;
		}
		if (first == NONE)
		{
			/* r0 = the light alone (alpha 1) */
			program->PSRGBInputs[stages] = (light << 24) | (0x20UL << 16);
			program->PSAlphaInputs[stages] = (0x20UL << 24) | (0x30UL << 16);
			program->PSAlphaOutputs[stages] = 0xC0;
		}
		else
			program->PSRGBInputs[stages] = (0x0CUL << 24) | (light << 16);
		/* (times two, as the Xbox passes' last diffuse stage) */
		program->PSRGBOutputs[stages] = 0xC0 | (0x10UL << 12);
		stages++;
	}
	if (!stages)
		return FALSE;
	program->PSCombinerCount = (unsigned long)stages | 0x100 | 0x1000 | 0x10000;
	/* the final combiner: A 0, C r0 (so r0), alpha r0's */
	program->PSFinalCombinerInputsABCD = 0x0CUL << 8;
	program->PSFinalCombinerInputsEFG = 0x1C80;
	/* (debug) HALO_H2_ENGINE_MCC_SHOW=<stage>: that stage's texel alone */
	if (getenv("HALO_H2_ENGINE_MCC_SHOW") && sources[atol(getenv("HALO_H2_ENGINE_MCC_SHOW")) & 3])
		program->PSFinalCombinerInputsABCD = (8UL + (unsigned long)(atol(getenv("HALO_H2_ENGINE_MCC_SHOW")) & 3)) << 8;
	return TRUE;
}

/* Direct3D 9's render state numbers and values, as our device's; FALSE:
one our device has no use for here (depth bias, slope-scaled bias) */
static boolean shaders_mcc_halo2_render_state(
	unsigned long state,
	unsigned long value,
	D3DRENDERSTATETYPE *device_state,
	DWORD *device_value)
{
	static unsigned long const blends[] = { 0, 0, 1, 0x300, 0x301, 0x302, 0x303, 0x304, 0x305, 0x306, 0x307, 0x308 };
	static unsigned long const operations[] = { 0x8006, 0x8006, 0x800A, 0x800B, 0x8007, 0x8008 };

	*device_value = value;
	switch (state)
	{
	case 7: *device_state = D3DRS_ZENABLE; return TRUE;
	case 14: *device_state = D3DRS_ZWRITEENABLE; return TRUE;
	case 15: *device_state = D3DRS_ALPHATESTENABLE; return TRUE;
	case 27: *device_state = D3DRS_ALPHABLENDENABLE; return TRUE;
	case 24: *device_state = D3DRS_ALPHAREF; return TRUE;
	case 19: case 20:
		*device_state = state == 19 ? D3DRS_SRCBLEND : D3DRS_DESTBLEND;
		*device_value = value < sizeof(blends) / sizeof(blends[0]) ? blends[value] : 1;
		return TRUE;
	case 23: case 25:
		*device_state = state == 23 ? D3DRS_ZFUNC : D3DRS_ALPHAFUNC;
		*device_value = value >= 1 && value <= 8 ? 0x200 + value - 1 : 0x207;
		return TRUE;
	case 22:
		*device_state = D3DRS_CULLMODE;
		*device_value = value == 2 ? 0x900 : value == 3 ? 0x901 : 0;
		return TRUE;
	case 171:
		*device_state = D3DRS_BLENDOP;
		*device_value = value < sizeof(operations) / sizeof(operations[0]) ? operations[value] : 0x8006;
		return TRUE;
	case 168:
		*device_state = D3DRS_COLORWRITEENABLE;
		*device_value = ((value & 1) ? D3DCOLORWRITEENABLE_RED : 0) | ((value & 2) ? D3DCOLORWRITEENABLE_GREEN : 0) |
			((value & 4) ? D3DCOLORWRITEENABLE_BLUE : 0) | ((value & 8) ? D3DCOLORWRITEENABLE_ALPHA : 0);
		return TRUE;
	default:
		return FALSE;
	}
}

/* K shader_state_apply_render_states (@retail 0x18900) */
static void shaders_halo2_apply_render_states(
	struct shader_pass_contents_halo2 const *contents,
	unsigned short range,
	unsigned long pass_tag,
	long variant_index)
{
	long index;

	for (index = 0; !(shaders_halo2_debug() & 1) && index < (long)SHADER_RANGE_HALO2_COUNT(range); index++)
	{
		struct shader_render_state_halo2 const *state = TAG_BLOCK_HALO2_GET(&contents->render_states,
			SHADER_RANGE_HALO2_FIRST(range) + index, struct shader_render_state_halo2);

		if (state)
		{
			D3DRENDERSTATETYPE device_state = (D3DRENDERSTATETYPE)state->state;
			DWORD device_value = state->value;

			if ((shaders_halo2_debug() & 4) && shaders_halo2_debug_pass(pass_tag))
				shaders_halo2_refused("pass %08lx variant %ld: state %d = %08lx", pass_tag, variant_index, (int)state->state,
					(unsigned long)state->value);
			/* (MCC's: Direct3D 9's, ours to translate) */
			if (halo2_mcc_loaded() && !shaders_mcc_halo2_render_state(state->state, state->value, &device_state, &device_value))
				continue;
			D3DDevice_SetRenderStateNotInline(device_state, device_value);
		}
	}
}

static unsigned long const shaders_halo2_normal_palette[256] =
{
#include "normal_palette_halo2.inc"
};

/* ---------- private code */

/* (ours) HALO_H2_ENGINE_DEBUG's bits, for finding what a pass breaks: 1
leaves out its render states, 2 its pixel program, 4 logs the first
passes' states, 8 their textures, 16 their inputs, 32 shows one texture
stage alone (HALO_H2_ENGINE_DEBUG_STAGE), 64 logs each built program, 128
the lightmap palettes, 256 what the page caches freed, 512 the sky and
the models drawn without an object, 2048 the sky alone (no structure) */
long shaders_halo2_debug(
	void)
{
	static long value = -1;

	if (value < 0)
	{
		char const *text = getenv("HALO_H2_ENGINE_DEBUG");

		value = text && *text ? strtol(text, NULL, 0) : 0;
	}
	return value;
}

/* (ours) the first few draws refused, and why, in the log */
void shaders_halo2_refused(
	char const *format,
	...)
{
	static long said;
	char line[512];
	va_list arguments;

	if (said >= (shaders_halo2_debug() & 16 ? 400 : 40))
		return;
	said++;
	va_start(arguments, format);
	vsnprintf(line, sizeof(line), format, arguments);
	va_end(arguments);
	platform_log("halo2 render: %s", line);
}

/* K vertex_element_get_device_type (@retail 0x35790) */
static long vertex_element_halo2_device_type(
	long format)
{
	static unsigned char const types[NUMBER_OF_VERTEX_ELEMENT_HALO2_FORMATS] =
	{
		0x12, 0x22, 0x32, 0x42, 0x14, 0x24, 0x34, 0x44, 0x15, 0x25, 0x35, 0x45, 0x11, 0x21, 0x31, 0x41, 0x16, 0x40
	};

	return format >= 0 && format < NUMBER_OF_VERTEX_ELEMENT_HALO2_FORMATS ? types[format] : NONE;
}

/* K vertex_element_get_size (@retail 0x35850) */
static long vertex_element_halo2_size(
	long format)
{
	static unsigned char const sizes[NUMBER_OF_VERTEX_ELEMENT_HALO2_FORMATS] =
	{
		4, 8, 12, 16, 1, 2, 3, 4, 2, 4, 6, 8, 2, 4, 6, 8, 4, 4
	};

	return format >= 0 && format < NUMBER_OF_VERTEX_ELEMENT_HALO2_FORMATS ? sizes[format] : 0;
}

static struct vertex_shader_entry_halo2 const *vertex_shader_halo2_entry(
	long tag_index,
	long entry_index)
{
	struct vertex_shader_tag_halo2 const *definition = tag_get(VERTEX_SHADER_TAG_HALO2, tag_index);

	if (!definition || entry_index < 0 || entry_index >= definition->entry_count ||
		!tag_block_halo2_valid((struct tag_block_halo2 const *)&definition->entry_count,
			(long)sizeof(struct vertex_shader_entry_halo2)))
	{
		return NULL;
	}
	return (struct vertex_shader_entry_halo2 const *)xbox_pointer(definition->entries) + entry_index;
}

/* K vertex_shader_build_inputs (and the declaration our device reads): each
stream's elements in order, in the register the program lists the element's
input type at, or skipped */
static long vertex_shader_halo2_declaration(
	struct vertex_shader_entry_halo2 const *entry,
	unsigned char const *formats,
	long stream_count,
	DWORD *declaration)
{
	long mapping[VERTEX_INPUT_TYPE_HALO2_COUNT];
	unsigned short const *inputs = entry->inputs ? xbox_pointer(entry->inputs) : NULL;
	long count = 0;
	long index;
	long stream;

	for (index = 0; index < VERTEX_INPUT_TYPE_HALO2_COUNT; index++)
		mapping[index] = NONE;
	for (index = 0; inputs && index < entry->input_count && index < 16; index++)
	{
		if (inputs[index] < VERTEX_INPUT_TYPE_HALO2_COUNT)
			mapping[inputs[index]] = index;
	}
	for (stream = 0; stream < stream_count; stream++)
	{
		unsigned char const *layout = vertex_layouts_halo2[formats[stream] % VERTEX_LAYOUT_HALO2_COUNT];
		long element;

		declaration[count++] = (D3DVSD_TOKEN_STREAM_HALO2 << D3DVSD_TOKENTYPESHIFT) | (DWORD)stream;
		for (element = 0; element < VERTEX_LAYOUT_HALO2_ELEMENT_LIMIT && count < VERTEX_DECLARATION_HALO2_MAXIMUM - 4; element++)
		{
			signed char type = (signed char)layout[1 + element * 2];
			unsigned char format = layout[2 + element * 2];
			long skip = 0;

			if (type >= 0)
			{
				long target = type < VERTEX_INPUT_TYPE_HALO2_COUNT ? mapping[type] : NONE;

				if (target != NONE && vertex_element_halo2_device_type(format) != NONE)
				{
					declaration[count++] = (D3DVSD_TOKEN_STREAMDATA_HALO2 << D3DVSD_TOKENTYPESHIFT) |
						((DWORD)vertex_element_halo2_device_type(format) << D3DVSD_DATATYPESHIFT) | (DWORD)target;
					continue;
				}
				skip = vertex_element_halo2_size(format);
			}
			else if (type == VERTEX_LAYOUT_HALO2_SKIPS_BYTES)
			{
				skip = format;
			}
			else
			{
				break;
			}
			/* (a skip of bytes: bit 27 with the data-load bit, up to 15 a token) */
			while (skip > 0)
			{
				long part = skip > 15 ? 15 : skip;

				declaration[count++] = (D3DVSD_TOKEN_STREAMDATA_HALO2 << D3DVSD_TOKENTYPESHIFT) | D3DVSD_DATALOADTYPEMASK |
					0x08000000UL | ((DWORD)part << D3DVSD_SKIPCOUNTSHIFT);
				skip -= part;
			}
		}
	}
	declaration[count++] = D3DVSD_END();
	return count;
}

/* the device's handle of a program with these streams' layouts, made once */
static DWORD vertex_shader_halo2_handle(
	long tag_index,
	long entry_index,
	unsigned char const *formats,
	long stream_count)
{
	struct vertex_shader_entry_halo2 const *entry;
	struct vertex_shader_cache_entry_halo2 *cached;
	DWORD declaration[VERTEX_DECLARATION_HALO2_MAXIMUM];
	DWORD function[1 + 4 * VERTEX_PROGRAM_HALO2_MAXIMUM_INSTRUCTIONS];
	unsigned long const *program;
	long instructions;
	long index;
	DWORD handle = 0;

	for (index = 0; index < shaders_halo2_globals.count; index++)
	{
		cached = &shaders_halo2_globals.entries[index];
		if (cached->tag_index == tag_index && cached->entry_index == entry_index && cached->stream_count == stream_count &&
			!memcmp(cached->formats, formats, (size_t)stream_count))
		{
			return cached->handle;
		}
	}
	entry = vertex_shader_halo2_entry(tag_index, entry_index);
	if (!entry || !entry->program)
		return 0;
	/* K vertex_shader_get_program: 16 bytes an instruction. Our device takes
	the Xbox's program header (the count in its high half) in front */
	program = xbox_pointer(entry->program);
	instructions = entry->byte_count >> 4;
	/* (ours, debug) HALO_H2_ENGINE_DUMP_VS=<part of a vrtx's name>: each
	entry's program words when its program is made */
	if (getenv("HALO_H2_ENGINE_DUMP_VS") && strstr(cache_files_halo2_tag_name(tag_index), getenv("HALO_H2_ENGINE_DUMP_VS")))
	{
		long word;

		platform_log("halo2 render: dump: vs %s entry %ld: %ld bytes, %d inputs", cache_files_halo2_tag_name(tag_index), entry_index,
			(long)entry->byte_count, (int)entry->input_count);
		for (word = 0; word + 3 < (long)(entry->byte_count >> 2); word += 4)
			platform_log("halo2 render: dump:   %08lx %08lx %08lx %08lx", program[word], program[word + 1], program[word + 2],
				program[word + 3]);
		if (entry->byte_count & 15)
			platform_log("halo2 render: dump:   tail %08lx", program[(entry->byte_count >> 2) - 1]);
	}
	if (instructions <= 0 || instructions > VERTEX_PROGRAM_HALO2_MAXIMUM_INSTRUCTIONS)
		return 0;
	if ((long)(program[0] >> 16) == instructions && (entry->byte_count & 15) == 4)
	{
		memcpy(function, program, (size_t)(1 + 4 * instructions) * sizeof(DWORD));
	}
	else
	{
		function[0] = ((DWORD)instructions << 16) | 0x2078;
		memcpy(function + 1, program, (size_t)(4 * instructions) * sizeof(DWORD));
	}
	vertex_shader_halo2_declaration(entry, formats, stream_count, declaration);
	if (D3DDevice_CreateVertexShader(declaration, function, &handle, 0) < 0 || !handle)
	{
		shaders_halo2_globals.failures++;
		return 0;
	}
	shaders_halo2_globals.programs_made++;
	if (shaders_halo2_globals.count < VERTEX_SHADER_CACHE_HALO2_SIZE)
	{
		cached = &shaders_halo2_globals.entries[shaders_halo2_globals.count++];
		cached->tag_index = tag_index;
		cached->entry_index = entry_index;
		cached->stream_count = stream_count;
		memcpy(cached->formats, formats, (size_t)stream_count);
		cached->handle = handle;
	}
	return handle;
}

/* ---------- public code */

/* K vertex_shader_get_variant: the entry of a vertex shader tag for a
section's vertex kind (kind 3: the section's program + 2, if the tag has it) */
long shaders_halo2_vertex_shader_variant(
	long vertex_kind,
	long variant_index,
	long tag_index)
{
	struct vertex_shader_tag_halo2 const *definition;

	switch (vertex_kind)
	{
	case _vertex_kind_halo2_follows_one_node:
		return 1;
	case _vertex_kind_halo2_skinned:
		return 2;
	case _vertex_kind_halo2_skinned_by_section:
		definition = tag_get(VERTEX_SHADER_TAG_HALO2, tag_index);
		if (definition && variant_index + 2 < definition->entry_count)
			return variant_index + 2;
		return 0;
	default:
		return 0;
	}
}

/* (ours, debug) a shader's template's name */
char const *shaders_halo2_template_name(
	long shader_tag_index)
{
	struct material_shader_halo2 const *shader = shader_tag_index != NONE ? tag_get(SHADER_TAG_HALO2, shader_tag_index) : NULL;
	struct material_shader_data_halo2 const *data;

	if (!shader || !shader->data || !(data = tag_block_halo2_element((struct tag_block_halo2 const *)&shader->data_count, 0,
		(long)sizeof(struct material_shader_data_halo2))))
	{
		return "-";
	}
	return cache_files_halo2_tag_name(data->template_index);
}

/* K material_pass_select's lookup (@retail 0x4b2d0): a shader's template,
its tables, the detail group's range for the stage, the pass, its tag's
definition and the variant. NULL where any of them is missing */
struct shader_pass_variant_halo2 const *shaders_halo2_pass_variant(
	long shader_tag_index,
	long group,
	long stage,
	long pass_index,
	long variant_index,
	struct shader_pass_contents_halo2 const **contents)
{
	return shaders_halo2_pass_lookup(shader_tag_index, group, stage, pass_index, variant_index, contents, NULL, NULL);
}

/* K shader_state_load_bitmaps: the variant's fixed bitmap targets, each
material bitmap into its slot (NONE where the material has none) */
static void shaders_halo2_load_slots(
	struct material_shader_data_halo2 const *data,
	struct shader_pass_tables_halo2 const *tables,
	struct shader_fixed_value_ranges_halo2 const *fixed,
	struct shader_texture_slot_halo2 slots[8])
{
	long index;

	for (index = 0; index < 8; index++)
	{
		slots[index].bitmap_tag = NONE;
		slots[index].frame = 0;
	}
	for (index = 0; fixed && index < (long)SHADER_RANGE_HALO2_COUNT(fixed->texture_range); index++)
	{
		struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&tables->fixed_value_targets,
			SHADER_RANGE_HALO2_FIRST(fixed->texture_range) + index, struct shader_value_target_halo2);
		struct material_bitmap_halo2 const *bitmap;

		if (!target || (target->destination & 0xFF) >= 8)
			continue;
		bitmap = TAG_BLOCK_HALO2_GET(&data->bitmaps, target->source, struct material_bitmap_halo2);
		if (bitmap && bitmap->bitmap_tag_index != NONE)
		{
			slots[target->destination & 0xFF].bitmap_tag = bitmap->bitmap_tag_index;
			slots[target->destination & 0xFF].frame = bitmap->bitmap_index & 0xFFFF;
		}
	}
}

/* (the same, with the pass's tag and its material bitmap slots) */
static struct shader_pass_variant_halo2 const *shaders_halo2_pass_lookup(
	long shader_tag_index,
	long group,
	long stage,
	long pass_index,
	long variant_index,
	struct shader_pass_contents_halo2 const **contents,
	long *pass_tag_index,
	struct shader_texture_slot_halo2 *slots)
{
	struct material_shader_halo2 const *shader = tag_get(SHADER_TAG_HALO2, shader_tag_index);
	struct material_shader_data_halo2 const *data;
	struct material_shader_template_halo2 const *template_definition;
	struct shader_pass_tables_halo2 const *tables;
	struct shader_stage_group_halo2 const *stage_group;
	unsigned short const *range;
	struct shader_pass_entry_halo2 const *pass;
	struct shader_pass_tag_halo2 const *pass_tag;
	struct shader_pass_contents_halo2 const *definition;

	if (contents)
		*contents = NULL;
	if (!shader || !shader->data || !(data = tag_block_halo2_element((struct tag_block_halo2 const *)&shader->data_count, 0,
		(long)sizeof(struct material_shader_data_halo2))))
	{
		return NULL;
	}
	if (!(template_definition = tag_get(TEMPLATE_TAG_HALO2, data->template_index)) ||
		!(tables = tag_block_halo2_element((struct tag_block_halo2 const *)&template_definition->tables_count, 0,
			(long)sizeof(struct shader_pass_tables_halo2))) ||
		!(stage_group = TAG_BLOCK_HALO2_GET(&tables->groups, group, struct shader_stage_group_halo2)) ||
		!(range = TAG_BLOCK_HALO2_GET(&tables->stage_ranges, SHADER_RANGE_HALO2_FIRST(stage_group->stage_range) + stage,
			unsigned short)) ||
		pass_index >= (long)SHADER_RANGE_HALO2_COUNT(*range) ||
		!(pass = TAG_BLOCK_HALO2_GET(&tables->passes, SHADER_RANGE_HALO2_FIRST(*range) + pass_index,
			struct shader_pass_entry_halo2)) ||
		!(pass_tag = tag_get(PASS_TAG_HALO2, pass->pass_tag)) ||
		!(definition = tag_block_halo2_element((struct tag_block_halo2 const *)&pass_tag->definition_count, 0,
			(long)sizeof(struct shader_pass_contents_halo2))))
	{
		return NULL;
	}
	if (contents)
		*contents = definition;
	if (pass_tag_index)
		*pass_tag_index = pass->pass_tag;
	if (slots)
		shaders_halo2_load_slots(data, tables, TAG_BLOCK_HALO2_GET(&tables->variants,
			SHADER_RANGE_HALO2_FIRST(pass->variant_range) + variant_index, struct shader_fixed_value_ranges_halo2), slots);
	return shaders_halo2_variant(definition, variant_index);
}

/* K the count of passes a shader's detail group has at a stage (0: it
draws nothing there) */
long shaders_halo2_stage_pass_count(
	long shader_tag_index,
	long group,
	long stage)
{
	struct material_shader_halo2 const *shader = tag_get(SHADER_TAG_HALO2, shader_tag_index);
	struct material_shader_data_halo2 const *data;
	struct material_shader_template_halo2 const *template_definition;
	struct shader_pass_tables_halo2 const *tables;
	struct shader_stage_group_halo2 const *stage_group;
	unsigned short const *range;

	if (!shader || !(data = tag_block_halo2_element((struct tag_block_halo2 const *)&shader->data_count, 0,
		(long)sizeof(struct material_shader_data_halo2))) ||
		!(template_definition = tag_get(TEMPLATE_TAG_HALO2, data->template_index)) ||
		!(tables = tag_block_halo2_element((struct tag_block_halo2 const *)&template_definition->tables_count, 0,
			(long)sizeof(struct shader_pass_tables_halo2))) ||
		!(stage_group = TAG_BLOCK_HALO2_GET(&tables->groups, group, struct shader_stage_group_halo2)) ||
		!(range = TAG_BLOCK_HALO2_GET(&tables->stage_ranges, SHADER_RANGE_HALO2_FIRST(stage_group->stage_range) + stage,
			unsigned short)))
	{
		return 0;
	}
	return (long)SHADER_RANGE_HALO2_COUNT(*range);
}

/* K pass_tables_get_stage_mask (render_queue.cpp): the stages a shader's
detail group draws in (bit n: stage n; 0 without one) */
unsigned long shaders_halo2_stage_mask(
	long shader_tag_index,
	long group)
{
	struct material_shader_halo2 const *shader = tag_get(SHADER_TAG_HALO2, shader_tag_index);
	struct material_shader_data_halo2 const *data;
	struct material_shader_template_halo2 const *template_definition;
	struct shader_pass_tables_halo2 const *tables;
	struct shader_stage_group_halo2 const *stage_group;

	if (!shader || !(data = tag_block_halo2_element((struct tag_block_halo2 const *)&shader->data_count, 0,
		(long)sizeof(struct material_shader_data_halo2))) ||
		!(template_definition = tag_get(TEMPLATE_TAG_HALO2, data->template_index)) ||
		!(tables = tag_block_halo2_element((struct tag_block_halo2 const *)&template_definition->tables_count, 0,
			(long)sizeof(struct shader_pass_tables_halo2))) ||
		!(stage_group = TAG_BLOCK_HALO2_GET(&tables->groups, group, struct shader_stage_group_halo2)))
	{
		return 0;
	}
	return stage_group->stage_mask;
}

/* K render_sort_type_from_flags (render_sort_type.cpp @retail 0x40e10):
a material's type in the transparent queue, from its two lowest flags (0
with both, 1 the compound one only, 2 the second only, 3 neither; lower
types draw first) */
long shaders_halo2_sort_type(
	long shader_tag_index)
{
	struct material_shader_halo2 const *shader = tag_get(SHADER_TAG_HALO2, shader_tag_index);
	boolean is_compound = shader && (shader->flags & MATERIAL_SHADER_HALO2_IS_COMPOUND_FLAG) != 0;
	boolean has_second_sort_flag = shader && (shader->flags & MATERIAL_SHADER_HALO2_SECOND_SORT_FLAG) != 0;
	long result = 3;

	if (is_compound)
		result = has_second_sort_flag ? 0 : 1;
	else if (has_second_sort_flag)
		result = 2;
	return result;
}

/* K geometry_part_set_vertex_shader (@retail 0x1caa0) with
vertex_streams_set_for_geometry (@retail 0x1c8c0): the section's program for
the part's type, and its streams, then the baked light's colors and
directions where given (their first vertex at their offsets; the
directions always as packed normals). FALSE if a stream or program is
missing, or the streams don't supply every input the program reads */
boolean shaders_halo2_set_vertex_shader_lit(
	long vertex_shader_tag,
	struct geometry_part_summary_halo2 const *info,
	unsigned short part_type,
	struct draw_geometry_halo2 const *geometry,
	struct geometry_stream_halo2 const *colors,
	long colors_offset,
	struct geometry_stream_halo2 const *directions,
	long directions_offset)
{
	struct geometry_stream_halo2 const *streams;
	struct geometry_stream_halo2 const *list[VERTEX_STREAMS_HALO2_MAXIMUM];
	long offsets[VERTEX_STREAMS_HALO2_MAXIMUM];
	struct vertex_shader_entry_halo2 const *entry;
	unsigned char formats[VERTEX_STREAMS_HALO2_MAXIMUM];
	unsigned short const *inputs;
	boolean lightmapped;
	unsigned long mask = 0;
	long program_index;
	long index;
	long stream_count;
	DWORD handle;

	switch (part_type)
	{
	case _geometry_part_halo2_without_lightmap:
	case _geometry_part_halo2_not_drawn_without_lightmap:
		lightmapped = FALSE;
		break;
	default:
		lightmapped = TRUE;
		break;
	}
	program_index = shaders_halo2_vertex_shader_variant(info->vertex_kind,
		lightmapped ? info->lightmapped_program : info->no_lightmap_program, vertex_shader_tag);
	if (!(entry = vertex_shader_halo2_entry(vertex_shader_tag, program_index)))
	{
		struct vertex_shader_tag_halo2 const *definition = tag_get(VERTEX_SHADER_TAG_HALO2, vertex_shader_tag);

		shaders_halo2_refused("no entry %ld of vrtx %08lx (%ld entries, at %08lx; kind %d, programs %d %d)", program_index,
			(unsigned long)vertex_shader_tag, definition ? (long)definition->entry_count : -1L,
			definition ? (unsigned long)definition->entries : 0UL, (int)info->vertex_kind, (int)info->lightmapped_program,
			(int)info->no_lightmap_program);
		return FALSE;
	}
	/* K vertex_shader_get_input_mask (@retail 0x1cb70) */
	inputs = entry->inputs ? xbox_pointer(entry->inputs) : NULL;
	for (index = 0; inputs && index < entry->input_count; index++)
		mask |= 1UL << (inputs[index] & 31);
	stream_count = geometry->stream_count;
	if (stream_count <= 0 || stream_count > VERTEX_STREAMS_HALO2_MAXIMUM - 2 || !geometry->streams)
	{
		shaders_halo2_refused("%ld streams at %08lx", stream_count, (unsigned long)geometry->streams);
		return FALSE;
	}
	streams = xbox_pointer(geometry->streams);
	for (index = 0; index < stream_count; index++)
	{
		list[index] = &streams[index];
		offsets[index] = streams[index].offset;
		formats[index] = streams[index].format;
	}
	if (colors)
	{
		list[stream_count] = colors;
		offsets[stream_count] = colors_offset;
		formats[stream_count] = colors->format;
		stream_count++;
	}
	if (directions)
	{
		list[stream_count] = directions;
		offsets[stream_count] = directions_offset;
		formats[stream_count] = VERTEX_LAYOUT_HALO2_PACKED_NORMAL;
		stream_count++;
	}
	for (index = 0; index < stream_count; index++)
	{
		unsigned char const *layout;
		long element;

		if (formats[index] >= VERTEX_LAYOUT_HALO2_COUNT || !list[index]->buffer)
		{
			shaders_halo2_refused("stream %ld: layout %d, buffer %08lx", index, (int)formats[index],
				(unsigned long)list[index]->buffer);
			return FALSE;
		}
		layout = vertex_layouts_halo2[formats[index]];
		for (element = 0; element < VERTEX_LAYOUT_HALO2_ELEMENT_LIMIT; element++)
		{
			signed char type = (signed char)layout[1 + element * 2];

			if (type == -1)
				break;
			if (type >= 0)
				mask &= ~(1UL << type);
		}
	}
	if (!(handle = vertex_shader_halo2_handle(vertex_shader_tag, program_index, formats, stream_count)))
	{
		shaders_halo2_refused("no program for entry %ld of vrtx %08lx (%ld bytes at %08lx)", program_index,
			(unsigned long)vertex_shader_tag, (long)entry->byte_count, (unsigned long)entry->program);
		return FALSE;
	}
	D3DDevice_SetVertexShader(handle);
	for (index = 0; index < stream_count; index++)
	{
		struct fixup_trailer_halo2 const *trailer = xbox_pointer(list[index]->buffer);
		D3DVertexBuffer *header = &shaders_halo2_globals.streams[index];

		header->Common = trailer->common;
		header->Data = trailer->physical_address + (unsigned long)offsets[index];
		header->Lock = 0;
		D3DDevice_SetStreamSource((UINT)index, header, list[index]->stride);
	}
	if (mask)
		shaders_halo2_refused("vrtx %08lx entry %ld reads inputs %08lx no stream has", (unsigned long)vertex_shader_tag,
			program_index, mask);
	return mask == 0;
}

/* (a slot the material leaves empty: nothing to sample; (ours) a slot
holding a cube map is the environment's, never an albedo:
tex_bump_env_combined's stage 1, drawn where the template has our
environment program (shaders_mcc_halo2_template_programs), a lightmap pass
of the bitmap variant with the bump map). The vertex program reads the
same, so its environment block runs where the pixel program's does */
static void shaders_mcc_halo2_slot_sources(
	struct shader_pass_contents_halo2 const *contents,
	struct shader_pass_variant_halo2 const *variant,
	long variant_index,
	long stage,
	struct shader_texture_slot_halo2 const slots[8],
	boolean template_program,
	unsigned char sources[4])
{
	/* (with the offscreen target the material's other stages are left out,
	shaders_mcc_halo2_sources: but its cube map is lightmap_env's) */
	boolean screen = memchr(sources, SHADER_MCC_HALO2_SOURCE_SCREEN, 4) != NULL;
	long index;

	for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(variant->texture_range); index++)
	{
		struct shader_texture_binding_halo2 const *binding = TAG_BLOCK_HALO2_GET(&contents->texture_bindings,
			SHADER_RANGE_HALO2_FIRST(variant->texture_range) + index, struct shader_texture_binding_halo2);

		if (binding && binding->stage < 4 && (sources[binding->stage] == SHADER_MCC_HALO2_SOURCE_TEXCOORD ||
			(screen && sources[binding->stage] == SHADER_MCC_HALO2_SOURCE_NONE && binding->stage != 2)) &&
			binding->texture < 8 && (slots[binding->texture].bitmap_tag == NONE ||
			bitmaps_halo2_is_cube_map(slots[binding->texture].bitmap_tag, slots[binding->texture].frame)))
		{
			/* (and an object's, the dynamic variant, where the template's
			environment program has its object program:
			shaders_mcc_halo2_dynamic_environment) */
			boolean object = variant_index == _lightmap_kind_halo2_object && memchr(sources, SHADER_MCC_HALO2_SOURCE_DYNAMIC, 4) &&
				getenv("HALO_H2_ENGINE_MCC_DYNAMIC_ENV") && getenv("HALO_H2_ENGINE_MCC_DYNAMIC_ENV")[0] == '1';

			sources[binding->stage] = slots[binding->texture].bitmap_tag != NONE && template_program &&
				stage == _render_mode_halo2_lightmap && memchr(sources, SHADER_MCC_HALO2_SOURCE_BUMP, 4) &&
				((variant_index == _lightmap_kind_halo2_bitmap && memchr(sources, SHADER_MCC_HALO2_SOURCE_LIGHTMAP, 4)) || object) ?
				SHADER_MCC_HALO2_SOURCE_ENVIRONMENT : SHADER_MCC_HALO2_SOURCE_NONE;
		}
	}
}

/* (ours) an MCC map's pass: our vertex program for its stages (see
"MCC's maps" above) and the geometry's streams as MCC stores them. FALSE if
the pass, a stream or its layout is missing */
boolean shaders_halo2_set_vertex_shader_mcc(
	long shader_tag_index,
	long stage,
	long pass_index,
	long variant_index,
	long vertex_kind,
	struct draw_geometry_halo2 const *geometry,
	struct geometry_stream_halo2 const *colors,
	long colors_offset,
	struct geometry_stream_halo2 const *directions,
	long directions_offset)
{
	struct shader_pass_contents_halo2 const *contents;
	struct geometry_stream_halo2 const *list[VERTEX_STREAMS_HALO2_MAXIMUM];
	long offsets[VERTEX_STREAMS_HALO2_MAXIMUM];
	struct shader_texture_slot_halo2 slots[8];
	struct shader_pass_variant_halo2 const *variant = shaders_halo2_pass_lookup(shader_tag_index, 0, stage, pass_index,
		variant_index, &contents, NULL, slots);
	struct geometry_stream_halo2 const *streams;
	unsigned char formats[VERTEX_STREAMS_HALO2_MAXIMUM];
	unsigned char sources[4];
	long stream_count = geometry->stream_count;
	long index;
	DWORD handle;

	if (!variant || !contents || stream_count <= 0 || stream_count > VERTEX_STREAMS_HALO2_MAXIMUM - 2 || !geometry->streams)
		return FALSE;
	streams = xbox_pointer(geometry->streams);
	for (index = 0; index < stream_count; index++)
	{
		if (!streams[index].buffer)
			return FALSE;
		list[index] = &streams[index];
		offsets[index] = streams[index].offset;
		formats[index] = streams[index].format;
	}
	/* an instance's baked light (K visible_part_draw_record's extra
	streams): its colors, and its directions as the incident direction
	where the section has none of its own */
	if (colors && colors->buffer)
	{
		list[stream_count] = colors;
		offsets[stream_count] = colors_offset;
		formats[stream_count++] = colors->format;
	}
	if (directions && directions->buffer && !memchr(formats, 47, (size_t)stream_count))
	{
		list[stream_count] = directions;
		offsets[stream_count] = directions_offset;
		formats[stream_count++] = directions->format;
	}
	shaders_mcc_halo2_sources(contents, variant, variant_index, stage, sources);
	shaders_mcc_halo2_change_color_sources(shaders_mcc_halo2_change_color_kind(shader_tag_index, stage, pass_index, variant_index),
		sources);
	shaders_mcc_halo2_slot_sources(contents, variant, variant_index, stage, slots,
		shaders_mcc_halo2_template_program(shader_tag_index, stage) ||
		shaders_mcc_halo2_pass_program(shader_tag_index, stage, pass_index, variant_index), sources);
	/* (debug) HALO_H2_ENGINE_DEBUG 32768: each geometry's streams, once */
	if ((shaders_halo2_debug() & 32768) && shaders_halo2_first_sight(0x47000000UL ^ (unsigned long)(size_t)geometry))
	{
		for (index = 0; index < stream_count; index++)
		{
			real const *p = xbox_pointer(streams[index].data + (unsigned long)streams[index].offset);
			unsigned char const *b = (unsigned char const *)p;
			char hex[3 * 3 * 32 + 1];
			long at, used = 0;

			/* the first three vertices' bytes (up to 32 each) */
			for (at = 0; at < 3 * streams[index].stride && at < 3 * 32 && at < (long)sizeof(hex) / 3; at++)
				used += snprintf(hex + used, sizeof(hex) - (size_t)used, "%s%02x", at % streams[index].stride ? "" : " ", b[at]);
			hex[used] = 0;
			shaders_halo2_refused("mcc geometry %p: parts %ld indices %ld stream %ld layout %d stride %d vertices %d offset %ld: %g %g %g %g:%s",
				(void const *)geometry, geometry->part_count, geometry->index_count, index, (int)streams[index].format,
				(int)streams[index].stride, (int)streams[index].vertex_count, (long)streams[index].offset, p[0], p[1], p[2], p[3], hex);
		}
	}
	if (stage == _render_mode_halo2_transparent)
		vertex_kind |= SHADER_MCC_HALO2_TRANSPARENT;
	/* (a pass program with the Xbox's specular: the eye and the light, where
	the light's incident direction is there to give them) */
	if (memchr(formats, 47, (size_t)stream_count))
	{
		struct shader_mcc_halo2_template_program const *pass_program = shaders_mcc_halo2_pass_program(shader_tag_index, stage,
			pass_index, variant_index);

		if (pass_program && pass_program->eye)
			vertex_kind |= SHADER_MCC_HALO2_EYE;
	}
	if (!(handle = shaders_mcc_halo2_handle(sources, formats, stream_count, vertex_kind)))
	{
		shaders_halo2_refused("mcc: no program for layouts %d %d %d %d %d", (int)formats[0], stream_count > 1 ? (int)formats[1] : -1,
			stream_count > 2 ? (int)formats[2] : -1, stream_count > 3 ? (int)formats[3] : -1, stream_count > 4 ? (int)formats[4] : -1);
		return FALSE;
	}
	D3DDevice_SetVertexShader(handle);
	if ((vertex_kind & SHADER_MCC_HALO2_COMPRESSED) && shaders_mcc_halo2_skin_enabled() &&
		(memchr(formats, 2, (size_t)stream_count) || memchr(formats, 4, (size_t)stream_count) || memchr(formats, 6, (size_t)stream_count) ||
		memchr(formats, 8, (size_t)stream_count)))
	{
		static float const skin[4] = { 765.0f, 1.0f, 0.0f, 0.0f };

		D3DDevice_SetVertexShaderConstant(SHADER_MCC_HALO2_CONSTANT_SKIN, skin, 1);
	}
	if (memchr(sources, SHADER_MCC_HALO2_SOURCE_DYNAMIC, 4) || memchr(sources, SHADER_MCC_HALO2_SOURCE_CHANGE_COLOR, 4))
	{
		/* (ours) the dynamic light's directions toward the lights: K's
		primary and secondary vectors (the record keeps them that way) */
		float directions[2][4] = { { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } };

		shaders_halo2_input_vector(tag_get(SHADER_TAG_HALO2, shader_tag_index), _shader_vector_halo2_primary_direction, directions[0]);
		shaders_halo2_input_vector(tag_get(SHADER_TAG_HALO2, shader_tag_index), _shader_vector_halo2_secondary_direction, directions[1]);
		D3DDevice_SetVertexShaderConstant(SHADER_MCC_HALO2_CONSTANT_LIGHT, directions, 2);
	}
	for (index = 0; index < stream_count; index++)
	{
		struct fixup_trailer_halo2 const *trailer = xbox_pointer(list[index]->buffer);
		D3DVertexBuffer *header = &shaders_halo2_globals.streams[index];

		header->Common = trailer->common;
		header->Data = trailer->physical_address + (unsigned long)offsets[index];
		header->Lock = 0;
		D3DDevice_SetStreamSource((UINT)index, header, list[index]->stride);
	}
	return TRUE;
}

boolean shaders_halo2_set_vertex_shader(
	long vertex_shader_tag,
	struct geometry_part_summary_halo2 const *info,
	unsigned short part_type,
	struct draw_geometry_halo2 const *geometry)
{
	return shaders_halo2_set_vertex_shader_lit(vertex_shader_tag, info, part_type, geometry, NULL, 0, NULL, 0);
}

/* (ours) the pixel program as the variant holds it whole: its words from
byte 6 of the variant are the Xbox's D3DPIXELSHADERDEF (K
shader_pass_records.h). Copied out: the variant is 2-byte aligned. FALSE if
the program is built from parts (K shader_pass_apply; not yet) */
boolean shaders_halo2_pixel_program(
	struct shader_pass_variant_halo2 const *variant,
	D3DPIXELSHADERDEF *program)
{
	if (SHADER_RANGE_HALO2_COUNT(variant->combiner_part_range))
		return FALSE;
	memcpy(program, variant->pixel_program, sizeof(*program));
	return TRUE;
}

/* (debug) TRUE the first time a key is seen */
static boolean shaders_halo2_first_sight(
	unsigned long key)
{
	static unsigned long seen[512];
	static long count;
	long index;

	for (index = 0; index < count; index++)
	{
		if (seen[index] == key)
			return FALSE;
	}
	if (count < 512)
		seen[count++] = key;
	return TRUE;
}

/* K s_shader_pass_state's inputs: what the variant reads */
struct shader_inputs_halo2
{
	float scalars[64];
	float vectors[64][3];
	long switches[8];
};

/* K g_frame_storage's copy of the view's fog (s_fog_state), for the fog
inputs */
static struct fog_state_halo2 shaders_halo2_fog;

/* K shader_input_get_scalar (@retail 0x336f0), without the light's
(shadow opacity), an object's biped transparency and the screen effects'
weights yet (ours: 0) */
static float shaders_halo2_input_scalar(
	struct material_shader_halo2 const *shader,
	long key)
{
	struct fog_state_halo2 const *fog = &shaders_halo2_fog;

	switch (key)
	{
	case _shader_scalar_halo2_first_layer_amount:
	case _shader_scalar_halo2_first_layer_amount_again:
		return fog->first_layer_amount;
	case _shader_scalar_halo2_plane_amount:
	case _shader_scalar_halo2_plane_amount_again:
		return fog->plane_amount;
	case _shader_scalar_halo2_layers_fraction:
	case _shader_scalar_halo2_layers_fraction_again:
		return fog->layers_fraction;
	case _shader_scalar_halo2_first_layer_share:
	case _shader_scalar_halo2_first_layer_share_again:
		return fog->layers_fraction * fog->first_layer_amount;
	case _shader_scalar_halo2_plane_amount_at_viewer:
	case _shader_scalar_halo2_plane_amount_at_viewer_again:
		return fog->plane_viewer_depth * fog->plane_amount;
	case _shader_scalar_halo2_plane_amount_left:
	case _shader_scalar_halo2_plane_amount_left_again:
		return (1.0f - fog->plane_viewer_depth) * fog->plane_amount;
	case _shader_scalar_halo2_plane_share_of_layers:
		return (1.0f - fog->layers_fraction) * fog->plane_amount;
	case _shader_scalar_halo2_second_layer_amount:
		return fog->second_layer_amount;
	case _shader_scalar_halo2_first_layer_priority:
		return fog->first_layer_priority;
	case _shader_scalar_halo2_second_layer_uncovered:
		return (1.0f - fog->first_layer_priority) * fog->second_layer_amount;
	case _shader_scalar_halo2_first_layer_covering:
		return fog->first_layer_priority * fog->first_layer_amount;
	case _shader_scalar_halo2_third_layer_amount:
		return fog->third_layer_amount;
	case _shader_scalar_halo2_plane_viewer_depth:
		return fog->plane_viewer_depth;
	case _shader_scalar_halo2_fog_sheet_offset:
		/* the sheets' start in units of their depth, negative */
		if (fog->sheets_tag_index != NONE && fog->sheet_end_distance > fog->sheet_start_distance)
			return 0.0f - (1.0f / (fog->sheet_end_distance - fog->sheet_start_distance)) * fog->sheet_start_distance;
		return 0.0f;
	case _shader_scalar_halo2_one:
	case _shader_scalar_halo2_second_one:
	/* K: 1 without g_shader_input_context (no object) */
	case _shader_scalar_halo2_object_brightness:
	/* K: the local user's, 1 without one */
	case _shader_scalar_halo2_hud_opacity:
		return 1.0f;
	case _shader_scalar_halo2_primary_light_scale:
		/* K shader_pass_set (@retail 0x1bbf0): the material's */
		return shader->primary_light_scale;
	default:
		/* the zeros, and for now the light's (shadow opacity), a biped's
		transparency and the screen effects */
		return 0.0f;
	}
}

/* K shader_external_index_get (@retail 0x34060), without a light yet: the
light's switches (0-3, 6, 7) are 0 */
static long shaders_halo2_input_switch(
	struct material_shader_halo2 const *shader,
	long switch_index)
{
	switch (switch_index)
	{
	case 4: return shader->secondary_color_mode;
	case 5: return shader->shader_switch_5;
	default: return 0;
	}
}

/* K g_shader_input_context's lighting (s_lighting_record) and the frame's
camera, for the vectors; NULL lighting: no context (K: the object's vectors
are black) */
static struct
{
	struct shader_lighting_halo2 lighting;
	boolean has_lighting;
	real camera_forward[3];
	unsigned long tints[4];
	long tint_count;
	struct shader_input_context_halo2 input_context;
	boolean has_input_context;
} shaders_halo2_context;

static real shaders_halo2_pin_unit(
	real value)
{
	return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

/* K shader_external_vector_get (shader_external_vector.cpp @retail 0x33980),
without the projected light and the HUD's inputs */
static void shaders_halo2_input_vector(
	struct material_shader_halo2 const *shader,
	long key,
	float *out)
{
	static real const black[3] = { 0.0f, 0.0f, 0.0f };
	struct shader_lighting_halo2 const *lighting = shaders_halo2_context.has_lighting ? &shaders_halo2_context.lighting : NULL;
	real const *vector = NULL;
	real scale = 1.0f;
	boolean pinned = FALSE;

	switch (key)
	{
	case _shader_vector_halo2_camera_forward:
		vector = shaders_halo2_context.camera_forward;
		break;
	case _shader_vector_halo2_tint_0:
	case _shader_vector_halo2_tint_1:
	case _shader_vector_halo2_tint_2:
	case _shader_vector_halo2_tint_3:
	{
		long index = key == _shader_vector_halo2_tint_0 ? 0 : key == _shader_vector_halo2_tint_1 ? 1 :
			key == _shader_vector_halo2_tint_2 ? 2 : 3;

		/* missing tints are white */
		if (index < shaders_halo2_context.tint_count)
		{
			unsigned long tint = shaders_halo2_context.tints[index];

			out[0] = (float)((tint >> 16) & 0xFF) / 255.0f;
			out[1] = (float)((tint >> 8) & 0xFF) / 255.0f;
			out[2] = (float)(tint & 0xFF) / 255.0f;
		}
		else
		{
			out[0] = out[1] = out[2] = 1.0f;
		}
		return;
	}
	case _shader_vector_halo2_primary_direction:
		vector = lighting ? lighting->primary_direction : black;
		break;
	case _shader_vector_halo2_primary_color:
		vector = lighting ? lighting->primary_color : black;
		break;
	case _shader_vector_halo2_secondary_direction:
		vector = lighting ? lighting->secondary_direction : black;
		break;
	case _shader_vector_halo2_secondary_color:
		vector = lighting ? lighting->secondary_color : black;
		break;
	case _shader_vector_halo2_scaled_primary_color:
		vector = lighting ? lighting->primary_color : black;
		scale = shader->primary_light_scale;
		pinned = TRUE;
		break;
	case _shader_vector_halo2_half_scaled_primary_color:
		vector = lighting ? lighting->primary_color : black;
		scale = shader->primary_light_scale * 0.5f;
		pinned = TRUE;
		break;
	case _shader_vector_halo2_boosted_ambient_color:
		vector = lighting ? lighting->ambient_color : black;
		scale = shader->ambient_light_boost + 1.0f;
		pinned = TRUE;
		break;
	/* K: the two repeat the unscaled fog colors below */
	case _shader_vector_halo2_first_layer_color:
	case _shader_vector_halo2_fog_first_layer:
		vector = shaders_halo2_fog.first_layer_color;
		break;
	case _shader_vector_halo2_plane_color:
	case _shader_vector_halo2_fog_plane:
		vector = shaders_halo2_fog.plane_color;
		break;
	case _shader_vector_halo2_fog_second_layer:
		vector = shaders_halo2_fog.second_layer_color;
		break;
	case _shader_vector_halo2_fog_third_layer:
		vector = shaders_halo2_fog.third_layer_color;
		break;
	/* each fog color weighted by its amount */
	case _shader_vector_halo2_fog_first_layer_scaled:
		vector = shaders_halo2_fog.first_layer_color;
		scale = shaders_halo2_fog.first_layer_amount;
		break;
	case _shader_vector_halo2_fog_second_layer_scaled:
		vector = shaders_halo2_fog.second_layer_color;
		scale = shaders_halo2_fog.second_layer_amount;
		break;
	case _shader_vector_halo2_fog_third_layer_scaled:
		vector = shaders_halo2_fog.third_layer_color;
		scale = shaders_halo2_fog.third_layer_amount;
		break;
	case _shader_vector_halo2_fog_plane_scaled:
		vector = shaders_halo2_fog.plane_color;
		scale = shaders_halo2_fog.plane_amount;
		break;
	case _shader_vector_halo2_fog_sheet_direction:
		/* K: the reversed view direction over the sheets' depth range */
		if (shaders_halo2_fog.sheets_tag_index != NONE &&
			shaders_halo2_fog.sheet_end_distance > shaders_halo2_fog.sheet_start_distance)
		{
			vector = shaders_halo2_context.camera_forward;
			scale = -1.0f / (shaders_halo2_fog.sheet_end_distance - shaders_halo2_fog.sheet_start_distance);
		}
		else
		{
			vector = black;
		}
		break;
	/* K: the HUD widgets' colors (g_interface_draw_inputs), black without
	a context */
	case 33: vector = shaders_halo2_context.has_input_context ? shaders_halo2_context.input_context.marker_color : black; break;
	case 34: vector = shaders_halo2_context.has_input_context ? shaders_halo2_context.input_context.secondary_marker_color : black; break;
	case 36: vector = shaders_halo2_context.has_input_context ? shaders_halo2_context.input_context.primary_bitmap_color : black; break;
	case 37: vector = shaders_halo2_context.has_input_context ? shaders_halo2_context.input_context.secondary_bitmap_color : black; break;
	case 38: vector = shaders_halo2_context.has_input_context ? shaders_halo2_context.input_context.tertiary_bitmap_color : black; break;
	case 39: vector = shaders_halo2_context.has_input_context ? shaders_halo2_context.input_context.hud_vector_39 : black; break;
	default:
		/* the projected light's: black for now */
		vector = black;
		break;
	}
	out[0] = pinned ? shaders_halo2_pin_unit(vector[0] * scale) : vector[0] * scale;
	out[1] = pinned ? shaders_halo2_pin_unit(vector[1] * scale) : vector[1] * scale;
	out[2] = pinned ? shaders_halo2_pin_unit(vector[2] * scale) : vector[2] * scale;
}

/* K shader_inputs_set_context (@retail 0x1bd50): the context the next
passes read their tints and named values from (NULL: none, the tints
white) */
void shaders_halo2_input_context_set(
	struct shader_input_context_halo2 const *context)
{
	long index;

	shaders_halo2_context.has_input_context = context != NULL;
	if (context)
		shaders_halo2_context.input_context = *context;
	shaders_halo2_context.tint_count = context ? context->tint_count : 0;
	for (index = 0; index < 4; index++)
		shaders_halo2_context.tints[index] = context ? context->tints[index] : 0xFFFFFFFFUL;
	shader_animations_halo2_context_set(context);
}

void shaders_halo2_lighting_set(
	struct shader_lighting_halo2 const *lighting)
{
	shaders_halo2_context.has_lighting = lighting != NULL;
	if (lighting)
		shaders_halo2_context.lighting = *lighting;
}

void shaders_halo2_fog_set(
	struct fog_state_halo2 const *fog)
{
	shaders_halo2_fog = *fog;
}

void shaders_halo2_camera_forward_set(
	real const *forward)
{
	memcpy(shaders_halo2_context.camera_forward, forward, sizeof(shaders_halo2_context.camera_forward));
}

real const *shaders_halo2_camera_forward_get(
	void)
{
	return shaders_halo2_context.camera_forward;
}

/* K render_context_initialize (fullscreen_passes.cpp @retail 0x2c3b0): the
default lighting, a primary light from above */
void shaders_halo2_lighting_default(
	struct shader_lighting_halo2 *lighting)
{
	/* K k_default_light_elevation_radians */
	double const elevation = -1.2566370964050293;
	long i;

	memset(lighting, 0, sizeof(*lighting));
	for (i = 0; i < 3; i++)
	{
		lighting->ambient_color[i] = 0.09f; /* K k_default_ambient_intensity */
		lighting->primary_color[i] = 0.12f; /* K k_default_primary_intensity */
		lighting->secondary_color[i] = 0.09f; /* K k_default_secondary_intensity */
	}
	lighting->direction_length = 0.4f;
	lighting->shadow_intensity = 0.4f;
	lighting->primary_direction[0] = (real)(cos(0.0) * cos(elevation));
	lighting->primary_direction[1] = (real)(sin(0.0) * cos(elevation));
	lighting->primary_direction[2] = (real)sin(elevation);
	for (i = 0; i < 3; i++)
	{
		lighting->secondary_direction[i] = 0.0f - lighting->primary_direction[i];
		lighting->shadow_direction[i] = lighting->primary_direction[i];
	}
}

/* K shader_inputs_refresh (@retail 0x1ae70): the inputs the variant reads
(ours: all of them at each pass) */
static void shaders_halo2_inputs_refresh(
	struct shader_inputs_halo2 *inputs,
	struct material_shader_halo2 const *shader,
	struct shader_pass_variant_halo2 const *variant)
{
	long index;

	memset(inputs, 0, sizeof(*inputs));
	for (index = 0; index < 64; index++)
	{
		if ((variant->scalar_mask[index >> 5] >> (index & 31)) & 1)
			inputs->scalars[index] = shaders_halo2_input_scalar(shader, index);
		if ((variant->vector_mask[index >> 5] >> (index & 31)) & 1)
			shaders_halo2_input_vector(shader, index, inputs->vectors[index]);
	}
	for (index = 0; index < 8; index++)
	{
		if ((variant->switch_mask >> index) & 1)
			inputs->switches[index] = shaders_halo2_input_switch(shader, index);
	}
}

/* K shader_input_get_components (@retail 0x1b2c0), without texture sizes
yet (a size of 1 by 1, as K gives for stage 0) */
static void shaders_halo2_input_components(
	struct shader_inputs_halo2 const *inputs,
	float *out,
	long key,
	long component,
	long wave)
{
	if (key < 0 || key >= 64)
		return;
	if (component < _shader_value_halo2_color)
	{
		float value = inputs->scalars[key];
		float const turn = 6.2831855f;

		switch (wave)
		{
		case _shader_wave_halo2_inverted: value = 1.0f - value; break;
		case _shader_wave_halo2_cosine: value = ((float)cos(value * turn) + 1.0f) * 0.5f; break;
		case _shader_wave_halo2_inverted_cosine: value = 0.5f - (float)cos(value * turn) * 0.5f; break;
		case _shader_wave_halo2_sine: value = ((float)sin(value * turn) + 1.0f) * 0.5f; break;
		case _shader_wave_halo2_inverted_sine: value = 0.5f - (float)sin(value * turn) * 0.5f; break;
		default: break;
		}
		if (wave != _shader_wave_halo2_none && wave != _shader_wave_halo2_inverted)
			value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
		out[component] = value;
	}
	else if (component == _shader_value_halo2_color)
	{
		out[0] = inputs->vectors[key][0];
		out[1] = inputs->vectors[key][1];
		out[2] = inputs->vectors[key][2];
	}
	else
	{
		switch (component)
		{
		case _shader_value_halo2_scale_u_in_x: out[0] = 1.0f; break;
		case _shader_value_halo2_scale_u_in_y: out[1] = 1.0f; break;
		case _shader_value_halo2_scale_u_in_z: out[2] = 1.0f; break;
		case _shader_value_halo2_scale_u_in_w: out[3] = 1.0f; break;
		case _shader_value_halo2_scale_uv_in_xy: out[0] = out[1] = 1.0f; break;
		case _shader_value_halo2_scale_uv_in_zw: out[2] = out[3] = 1.0f; break;
		case _shader_value_halo2_offset_uv_in_xy: out[0] = out[1] = 0.0f; break;
		case _shader_value_halo2_offset_uv_in_zw: out[2] = out[3] = 0.0f; break;
		case _shader_value_halo2_scale_and_offset_uv: out[0] = out[1] = 1.0f; out[2] = out[3] = 0.0f; break;
		case _shader_value_halo2_row_u: out[0] = 1.0f; out[1] = out[2] = out[3] = 0.0f; break;
		case _shader_value_halo2_row_v: out[1] = 1.0f; out[0] = out[2] = out[3] = 0.0f; break;
		case _shader_value_halo2_scale_uvw: out[0] = out[1] = out[2] = 1.0f; break;
		case _shader_value_halo2_offset_uvw: out[0] = out[1] = out[2] = 0.0f; break;
		case _shader_value_halo2_volume_row_u: out[0] = 1.0f; out[1] = out[2] = out[3] = 0.0f; break;
		case _shader_value_halo2_volume_row_v: out[1] = 1.0f; out[0] = out[2] = out[3] = 0.0f; break;
		default: out[0] = out[1] = out[2] = out[3] = 0.0f; break;
		}
	}
}

/* K: a pixel constant of a program from parts applies when its part has
no switch or the switch picked its block (SHADER_PIXEL_CONSTANT_SWITCH) */
static boolean shaders_halo2_part_selected(
	struct shader_pass_contents_halo2 const *contents,
	struct shader_pass_variant_halo2 const *variant,
	unsigned short destination,
	struct shader_inputs_halo2 const *inputs)
{
	struct shader_combiner_part_halo2 const *part = TAG_BLOCK_HALO2_GET(&contents->combiner_parts,
		SHADER_RANGE_HALO2_FIRST(variant->combiner_part_range) + (destination & 7), struct shader_combiner_part_halo2);

	if (!part)
		return FALSE;
	return part->switch_index == NONE || part->switch_index < 0 || part->switch_index >= 8 ||
		((destination >> 3) & 7) == inputs->switches[part->switch_index];
}

/* K shader_state_build_combiners (@retail 0x1ba00): a pixel program from
its parts' blocks of stages, each part's block picked by its switch (the
first block without one); a block's last stage can be the final combiner. part_first_stages gets each
part's first stage */
static void shaders_halo2_build_combiners(
	struct shader_pass_contents_halo2 const *contents,
	struct shader_pass_variant_halo2 const *variant,
	D3DPIXELSHADERDEF *program,
	unsigned char *part_first_stages,
	struct shader_inputs_halo2 const *inputs)
{
	unsigned long program_stage = 0;
	boolean has_final_stage = FALSE;
	long index;

	program->PSTextureModes = variant->texture_modes;
	program->PSInputTexture = variant->input_texture;
	program->PSDotMapping = variant->dot_mapping;
	for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(variant->combiner_part_range) && index < 8; index++)
	{
		struct shader_combiner_part_halo2 const *part = TAG_BLOCK_HALO2_GET(&contents->combiner_parts,
			SHADER_RANGE_HALO2_FIRST(variant->combiner_part_range) + index, struct shader_combiner_part_halo2);
		struct shader_combiner_block_halo2 const *block;
		long stage_index;

		part_first_stages[index] = (unsigned char)program_stage;
		if (!part || !(block = TAG_BLOCK_HALO2_GET(&contents->combiner_blocks, SHADER_RANGE_HALO2_FIRST(part->block_range) +
			(part->switch_index >= 0 && part->switch_index < 8 ? inputs->switches[part->switch_index] : 0),
			struct shader_combiner_block_halo2)))
		{
			continue;
		}
		for (stage_index = 0; stage_index < (long)SHADER_RANGE_HALO2_COUNT(block->stage_range); stage_index++)
		{
			struct shader_combiner_stage_halo2 const *stage = TAG_BLOCK_HALO2_GET(&contents->combiner_stages,
				SHADER_RANGE_HALO2_FIRST(block->stage_range) + stage_index, struct shader_combiner_stage_halo2);

			if (!stage)
				break;
			if ((block->flags & 1) && stage_index + 1 == (long)SHADER_RANGE_HALO2_COUNT(block->stage_range))
			{
				program->PSFinalCombinerInputsABCD = stage->color_inputs;
				program->PSFinalCombinerInputsEFG = stage->alpha_inputs;
				program->PSFinalCombinerConstant0 = stage->constant0;
				program->PSFinalCombinerConstant1 = stage->constant1;
				has_final_stage = TRUE;
				break;
			}
			if (program_stage >= 8)
				break;
			program->PSRGBInputs[program_stage] = stage->color_inputs;
			program->PSRGBOutputs[program_stage] = stage->color_outputs;
			program->PSAlphaInputs[program_stage] = stage->alpha_inputs;
			program->PSAlphaOutputs[program_stage] = stage->alpha_outputs;
			program->PSConstant0[program_stage] = stage->constant0;
			program->PSConstant1[program_stage] = stage->constant1;
			program_stage++;
		}
	}
	if (!has_final_stage)
	{
		/* temporary 0's color, opaque (K PS_COMBINERINPUTS(0, 0, 0, r0),
		(0, 0, one, 0)) */
		program->PSFinalCombinerInputsABCD = 12;
		program->PSFinalCombinerInputsEFG = 0x20 << 8;
	}
	/* K k_combiner_constants_per_stage | k_combiner_choose_by_high_bit */
	program->PSCombinerCount = (program_stage < 1 ? 1 : program_stage) | 0x1000 | 0x10000 | 0x100;
}

/* K: a material's vertex value, four numbers */
typedef float shader_vertex_value_halo2[4];

/* K s_shader_pass_state's material texture slots (the fixed bitmaps) */
/* K shader_pass_apply (@retail 0x16b90), the fixed parts: the variant's
render states (K shader_state_apply_render_states @retail 0x18900), the
material's fixed bitmaps into its texture slots (K
shader_state_load_bitmaps @retail 0x16f60), its fixed vertex values (K
shader_load_fixed_vertex_values @retail 0x17000) and pixel colors (K
shader_load_fixed_pixel_colors), the pixel program, then the textures on
their stages (K shader_load_textures @retail 0x18a90 with
shader_state_bind_textures @retail 0x1b0a0). Not yet: the inputs (K
shader_inputs_refresh), animations, the lightmap and other engine
textures, the sampler states (linear filtering, wrapping, here). FALSE if
the pass can't be drawn this way (a program built from parts) */
static boolean shaders_halo2_pass_apply_data(
	long shader_tag_index,
	struct material_shader_halo2 const *shader,
	struct material_shader_data_halo2 const *data,
	long group,
	long stage,
	long pass_index,
	long variant_index,
	struct shader_pass_variant_halo2 const **variant_out)
{
	struct material_shader_template_halo2 const *template_definition;
	struct shader_pass_tables_halo2 const *tables;
	struct shader_stage_group_halo2 const *stage_group;
	unsigned short const *range;
	struct shader_pass_entry_halo2 const *pass;
	struct shader_pass_tag_halo2 const *pass_tag;
	struct shader_pass_contents_halo2 const *contents;
	struct shader_pass_variant_halo2 const *variant;
	struct shader_fixed_value_ranges_halo2 const *fixed;
	struct shader_texture_slot_halo2 slots[8];
	D3DPIXELSHADERDEF program;
	float constants[16][4];
	unsigned long constants_changed = 0;
	unsigned char part_first_stages[8];
	struct shader_inputs_halo2 inputs;
	unsigned long sampled;
	struct shader_mcc_halo2_animated animated;
	long change_color = 0;
	boolean dynamic_environment = FALSE;
	long parts;
	long index;

	*variant_out = NULL;
	animated.count = 0;
	if (!shader || !data ||
		!(template_definition = tag_get(TEMPLATE_TAG_HALO2, data->template_index)) ||
		!(tables = tag_block_halo2_element((struct tag_block_halo2 const *)&template_definition->tables_count, 0,
			(long)sizeof(struct shader_pass_tables_halo2))) ||
		!(stage_group = TAG_BLOCK_HALO2_GET(&tables->groups, group, struct shader_stage_group_halo2)) ||
		!(range = TAG_BLOCK_HALO2_GET(&tables->stage_ranges, SHADER_RANGE_HALO2_FIRST(stage_group->stage_range) + stage,
			unsigned short)) ||
		pass_index >= (long)SHADER_RANGE_HALO2_COUNT(*range) ||
		!(pass = TAG_BLOCK_HALO2_GET(&tables->passes, SHADER_RANGE_HALO2_FIRST(*range) + pass_index,
			struct shader_pass_entry_halo2)) ||
		!(pass_tag = tag_get(PASS_TAG_HALO2, pass->pass_tag)) ||
		!(contents = tag_block_halo2_element((struct tag_block_halo2 const *)&pass_tag->definition_count, 0,
			(long)sizeof(struct shader_pass_contents_halo2))) ||
		!(variant = shaders_halo2_variant(contents, variant_index)))
	{
		return FALSE;
	}
	*variant_out = variant;
	shaders_halo2_inputs_refresh(&inputs, shader, variant);
	if (shaders_halo2_debug() & 16)
	{
		long t;
		shaders_halo2_refused("pass %08lx variant %ld: scalars %08lx %08lx vectors %08lx %08lx switches %08lx parts %d"
			" inputs rs %04x ss %04x pc %04x vv %04x", (unsigned long)pass->pass_tag, variant_index,
			variant->scalar_mask[0], variant->scalar_mask[1], variant->vector_mask[0], variant->vector_mask[1],
			variant->switch_mask, (int)SHADER_RANGE_HALO2_COUNT(variant->combiner_part_range),
			variant->input_render_state_range, variant->input_sampler_state_range, variant->input_pixel_color_range,
			variant->input_vertex_value_range);
		for (t = 0; t < (long)SHADER_RANGE_HALO2_COUNT(variant->input_pixel_color_range); t++)
		{
			struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&contents->input_targets,
				SHADER_RANGE_HALO2_FIRST(variant->input_pixel_color_range) + t, struct shader_value_target_halo2);
			if (target)
				shaders_halo2_refused("  pc dest %04x ch %02x src %d", target->destination, target->channels, target->source);
		}
		for (t = 0; t < (long)SHADER_RANGE_HALO2_COUNT(variant->input_vertex_value_range); t++)
		{
			struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&contents->input_targets,
				SHADER_RANGE_HALO2_FIRST(variant->input_vertex_value_range) + t, struct shader_value_target_halo2);
			if (target)
				shaders_halo2_refused("  vv dest %04x ch %02x src %d", target->destination, target->channels, target->source);
		}
	}
	fixed = TAG_BLOCK_HALO2_GET(&tables->variants, SHADER_RANGE_HALO2_FIRST(pass->variant_range) + variant_index,
		struct shader_fixed_value_ranges_halo2);

	/* the render states: K shader_pass_apply's change of variant, the old
	one's closing states first (ours: the new one's each time) */
	if (shaders_halo2_globals.current_variant && shaders_halo2_globals.current_variant != variant)
	{
		shaders_halo2_apply_render_states(shaders_halo2_globals.current_contents,
			shaders_halo2_globals.current_variant->closing_render_state_range, 0, NONE);
	}
	shaders_halo2_globals.current_contents = contents;
	shaders_halo2_globals.current_variant = variant;
	shaders_halo2_apply_render_states(contents, variant->render_state_range, (unsigned long)pass->pass_tag, variant_index);

	memcpy(&program, variant->pixel_program, sizeof(program));
	parts = SHADER_RANGE_HALO2_COUNT(variant->combiner_part_range);
	if (parts)
		shaders_halo2_build_combiners(contents, variant, &program, part_first_stages, &inputs);
	memset(constants, 0, sizeof(constants));
	shaders_halo2_load_slots(data, tables, fixed, slots);
	if (fixed)
	{
		/* K shader_load_fixed_vertex_values: the constants (attributes: K
		D3DDevice_SetVertexData4f, the same way) */
		for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(fixed->vertex_value_range); index++)
		{
			struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&tables->fixed_value_targets,
				SHADER_RANGE_HALO2_FIRST(fixed->vertex_value_range) + index, struct shader_value_target_halo2);
			float const *source;
			float *out;
			long slot;
			long component;

			if (!target || !(source = TAG_BLOCK_HALO2_GET(&data->vertex_values, target->source, shader_vertex_value_halo2)))
				continue;
			slot = target->destination & SHADER_VERTEX_VALUE_HALO2_INDEX_MASK;
			component = (target->destination >> SHADER_VERTEX_VALUE_HALO2_COMPONENT_SHIFT) & SHADER_VERTEX_VALUE_HALO2_COMPONENT_MASK;
			out = constants[slot];
			switch (component)
			{
			case _shader_value_halo2_x: case _shader_value_halo2_scale_u_in_x: out[0] = source[0]; break;
			case _shader_value_halo2_y: case _shader_value_halo2_scale_u_in_y: out[1] = source[1]; break;
			case _shader_value_halo2_z: case _shader_value_halo2_scale_u_in_z: out[2] = source[2]; break;
			case _shader_value_halo2_w: case _shader_value_halo2_scale_u_in_w: out[3] = source[3]; break;
			case _shader_value_halo2_color: case _shader_value_halo2_scale_uvw: case _shader_value_halo2_offset_uvw:
				out[0] = source[0]; out[1] = source[1]; out[2] = source[2]; break;
			case _shader_value_halo2_scale_uv_in_xy: case _shader_value_halo2_offset_uv_in_xy:
				out[0] = source[0]; out[1] = source[1]; break;
			case _shader_value_halo2_scale_uv_in_zw: case _shader_value_halo2_offset_uv_in_zw:
				out[2] = source[2]; out[3] = source[3]; break;
			case _shader_value_halo2_row_u: case _shader_value_halo2_row_v:
				out[0] = source[0]; out[1] = source[1]; out[3] = source[3]; break;
			default:
				out[0] = source[0]; out[1] = source[1]; out[2] = source[2]; out[3] = source[3]; break;
			}
			if ((target->destination >> SHADER_VERTEX_VALUE_HALO2_CONSTANT_BIT) & 1)
				constants_changed |= 1UL << slot;
			else
				D3DDevice_SetVertexData4f((INT)slot, out[0], out[1], out[2], out[3]);
		}
		/* K shader_load_fixed_pixel_colors (a whole program) */
		for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(fixed->pixel_color_range); index++)
		{
			static unsigned long const masks[8] =
			{
				0x00FF0000UL, 0x0000FF00UL, 0x000000FFUL, 0xFF000000UL, 0x00FFFFFFUL, 0x00FF0000UL, 0x0000FF00UL, 0x000000FFUL
			};
			struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&tables->fixed_value_targets,
				SHADER_RANGE_HALO2_FIRST(fixed->pixel_color_range) + index, struct shader_value_target_halo2);
			unsigned long const *value;
			unsigned long mask;
			unsigned long *out;

			if (!target || !(value = TAG_BLOCK_HALO2_GET(&data->colors, target->source, unsigned long)))
				continue;
			mask = masks[target->channels & 7];
			if (parts)
			{
				/* (a program from parts: only the blocks the parts'
				switches picked, and its stages from the part's start) */
				if (!shaders_halo2_part_selected(contents, variant, target->destination, &inputs))
					continue;
			}
			if ((target->destination & SHADER_PIXEL_CONSTANT_HALO2_STAGE_MASK) != SHADER_PIXEL_CONSTANT_HALO2_FINAL_STAGE)
			{
				long pixel_stage = (target->destination >> SHADER_PIXEL_CONSTANT_HALO2_STAGE_SHIFT) &
					SHADER_PIXEL_CONSTANT_HALO2_STAGE_INDEX_MASK;

				if (parts)
					pixel_stage += part_first_stages[target->destination & 7];

				if (pixel_stage >= 8)
					continue;
				out = (target->destination & SHADER_PIXEL_CONSTANT_HALO2_SECOND_FLAG) ?
					&program.PSConstant1[pixel_stage] : &program.PSConstant0[pixel_stage];
			}
			else
			{
				out = (target->destination & SHADER_PIXEL_CONSTANT_HALO2_SECOND_FLAG) ?
					&program.PSFinalCombinerConstant1 : &program.PSFinalCombinerConstant0;
			}
			*out = (*out & ~mask) | (*value & mask);
		}
	}
	/* K shader_load_input_vertex_values (@retail 0x19be0) and
	shader_load_input_pixel_colors (@retail 0x19ca0) */
	for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(variant->input_vertex_value_range); index++)
	{
		struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&contents->input_targets,
			SHADER_RANGE_HALO2_FIRST(variant->input_vertex_value_range) + index, struct shader_value_target_halo2);
		long slot;
		float *out;

		if (!target)
			continue;
		slot = target->destination & SHADER_VERTEX_VALUE_HALO2_INDEX_MASK;
		out = constants[slot];
		shaders_halo2_input_components(&inputs, out, target->source,
			(target->destination >> SHADER_VERTEX_VALUE_HALO2_COMPONENT_SHIFT) & SHADER_VERTEX_VALUE_HALO2_COMPONENT_MASK,
			_shader_wave_halo2_none);
		if ((target->destination >> SHADER_VERTEX_VALUE_HALO2_CONSTANT_BIT) & 1)
			constants_changed |= 1UL << slot;
		else
			D3DDevice_SetVertexData4f((INT)slot, out[0], out[1], out[2], out[3]);
	}
	for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(variant->input_pixel_color_range); index++)
	{
		static unsigned long const masks[8] =
		{
			0x00FF0000UL, 0x0000FF00UL, 0x000000FFUL, 0xFF000000UL, 0x00FFFFFFUL, 0x00FF0000UL, 0x0000FF00UL, 0x000000FFUL
		};
		struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&contents->input_targets,
			SHADER_RANGE_HALO2_FIRST(variant->input_pixel_color_range) + index, struct shader_value_target_halo2);
		float values[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		unsigned long value;
		unsigned long *out;
		long j;

		if (!target || (parts && !shaders_halo2_part_selected(contents, variant, target->destination, &inputs)))
			continue;
		shaders_halo2_input_components(&inputs, values, target->source, target->channels & 7, (target->channels >> 3) & 7);
		for (j = 0; j < 4; j++)
		{
			if (target->destination & SHADER_PIXEL_CONSTANT_HALO2_SIGNED_FLAG)
				values[j] = (values[j] + 1.0f) * 0.5f;
			values[j] = values[j] < 0.0f ? 0.0f : values[j] > 1.0f ? 1.0f : values[j];
		}
		/* K pack_color4f (@retail 0x131e50): rounded, alpha on top; the
		numbers are red, green, blue, alpha (K shader_input_get_components) */
		value = ((unsigned long)lrintf(values[3] * 255.0f) << 24) | ((unsigned long)lrintf(values[0] * 255.0f) << 16) |
			((unsigned long)lrintf(values[1] * 255.0f) << 8) | (unsigned long)lrintf(values[2] * 255.0f);
		if ((target->destination & SHADER_PIXEL_CONSTANT_HALO2_STAGE_MASK) != SHADER_PIXEL_CONSTANT_HALO2_FINAL_STAGE)
		{
			long pixel_stage = (target->destination >> SHADER_PIXEL_CONSTANT_HALO2_STAGE_SHIFT) &
				SHADER_PIXEL_CONSTANT_HALO2_STAGE_INDEX_MASK;

			if (parts)
				pixel_stage += part_first_stages[target->destination & 7];
			if (pixel_stage >= 8)
				continue;
			out = (target->destination & SHADER_PIXEL_CONSTANT_HALO2_SECOND_FLAG) ?
				&program.PSConstant1[pixel_stage] : &program.PSConstant0[pixel_stage];
		}
		else
		{
			out = (target->destination & SHADER_PIXEL_CONSTANT_HALO2_SECOND_FLAG) ?
				&program.PSFinalCombinerConstant1 : &program.PSFinalCombinerConstant0;
		}
		*out = (*out & ~masks[target->channels & 7]) | (value & masks[target->channels & 7]);
	}
	/* K shader_pass_apply: the animated values after the inputs' (they can
	replace them; shader_animations_halo2.c) */
	{
		struct shader_animation_pass_halo2 animation;

		memset(&animation, 0, sizeof(animation));
		/* (ours) on an MCC map the targets are MCC's constants: kept for
		the template's table (shaders_mcc_halo2_template_constants) */
		if (halo2_mcc_loaded())
		{
			animation.pixel_color = shaders_mcc_halo2_animated_record;
			animation.pixel_color_context = &animated;
		}
		animation.contents = contents;
		animation.variant = variant;
		animation.switches = inputs.switches;
		animation.part_first_stages = parts ? part_first_stages : NULL;
		animation.program = &program;
		animation.constants = constants;
		animation.constants_changed = &constants_changed;
		shader_animations_halo2_apply(data, group, stage, pass_index, variant_index, &animation);
	}
	if (SHADER_RANGE_HALO2_COUNT(variant->input_render_state_range) || SHADER_RANGE_HALO2_COUNT(variant->input_sampler_state_range))
		shaders_halo2_refused("pass %08lx variant %ld: input render or sampler states (not yet)", (unsigned long)pass->pass_tag,
			variant_index);
	for (index = 0; index < 16; index++)
	{
		if (constants_changed & (1UL << index))
			D3DDevice_SetVertexShaderConstant(VERTEX_CONSTANT_HALO2_SHADER_PASS + (int)index, constants[index], 1);
	}
	if (halo2_mcc_loaded())
	{
		unsigned char sources[4];
		struct shader_mcc_halo2_template_program const *template_program = shaders_mcc_halo2_template_program(shader_tag_index,
			stage);

		if (!template_program)
			template_program = shaders_mcc_halo2_pass_program(shader_tag_index, stage, pass_index, variant_index);
		/* (an object's environment: its own program, see above) */
		if (shaders_mcc_halo2_dynamic_environment_for(template_program, stage, variant_index))
			template_program = shaders_mcc_halo2_dynamic_environment_for(template_program, stage, variant_index);

		shaders_mcc_halo2_sources(contents, variant, variant_index, stage, sources);
		change_color = shaders_mcc_halo2_change_color_sources(shaders_mcc_halo2_change_color_kind(shader_tag_index, stage,
			pass_index, variant_index), sources);
		shaders_mcc_halo2_slot_sources(contents, variant, variant_index, stage, slots, template_program != NULL, sources);
		/* (debug) HALO_H2_ENGINE_DEBUG_SHADER=<part of a shader's name>: its passes' bindings and sources */
		if (getenv("HALO_H2_ENGINE_DEBUG_SHADER") && strstr(cache_files_halo2_tag_name(shader_tag_index),
			getenv("HALO_H2_ENGINE_DEBUG_SHADER")) && shaders_halo2_first_sight(0x4F000000UL ^ (unsigned long)pass->pass_tag ^
			((unsigned long)variant_index << 20) ^ ((unsigned long)stage << 16)))
		{
			char text[160];
			long used = 0;

			for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(variant->texture_range) && used < 140; index++)
			{
				struct shader_texture_binding_halo2 const *binding = TAG_BLOCK_HALO2_GET(&contents->texture_bindings,
					SHADER_RANGE_HALO2_FIRST(variant->texture_range) + index, struct shader_texture_binding_halo2);

				if (binding)
					used += snprintf(text + used, sizeof(text) - (size_t)used, " s%d:%s%d", (int)binding->stage,
						binding->texture < 8 ? "slot" : "engine", binding->texture < 8 ? (int)binding->texture : (int)binding->engine_texture);
			}
			text[used] = 0;
			shaders_halo2_refused("shader %s mode %ld pass %ld %08lx variant %ld:%s; sources %d %d %d %d; template %s",
				cache_files_halo2_tag_name(shader_tag_index), stage, pass_index, (unsigned long)pass->pass_tag, variant_index, text,
				sources[0], sources[1], sources[2], sources[3], shaders_halo2_template_name(shader_tag_index));
		}
		if ((shaders_halo2_debug() & 8) && shaders_halo2_first_sight(0x4E000000UL ^ (unsigned long)pass->pass_tag))
			shaders_halo2_refused("mcc: pass %08lx stage %ld sources %d %d %d %d", (unsigned long)pass->pass_tag, stage,
				sources[0], sources[1], sources[2], sources[3]);
		{
			/* (the dynamic light's colors: K's boosted ambient, primary and
			secondary vectors, packed) */
			static long const keys[3] = { _shader_vector_halo2_boosted_ambient_color, _shader_vector_halo2_primary_color,
				_shader_vector_halo2_secondary_color };
			unsigned long light_colors[3];

			for (index = 0; index < 3; index++)
			{
				float color[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
				long j;

				shaders_halo2_input_vector(shader, keys[index], color);
				light_colors[index] = 0xFF000000UL;
				for (j = 0; j < 3; j++)
					light_colors[index] |= (unsigned long)lrintf(shaders_halo2_pin_unit(color[j]) * 255.0f) << (16 - 8 * j);
			}
			/* (a template with a program of its own for the mode, else ours
			by what the stages sample) */
			unsigned long tint = 0xFF000000UL;
			float color[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

			/* (the one-color pass's change color, K's input 3, which MCC's
			pass has no target for, so its variant's mask leaves it out) */
			shaders_halo2_input_vector(shader, _shader_vector_halo2_tint_0, color);
			for (index = 0; index < 3; index++)
				tint |= (unsigned long)lrintf(shaders_halo2_pin_unit(color[index]) * 255.0f) << (16 - 8 * index);
			memset(&program, 0, sizeof(program));
			if (change_color && shaders_mcc_halo2_change_color_program(change_color, sources, light_colors, tint, &program))
			{
				if (change_color != 1)
					shaders_mcc_halo2_template_constants(&shaders_mcc_halo2_change_color_constants, tables, fixed, data, contents, variant,
						&inputs, &animated, &program);
			}
			else if (template_program && template_program->build(sources, &program))
			{
				if (template_program->switched)
					template_program->switched(inputs.switches, &program);
				shaders_mcc_halo2_template_constants(template_program, tables, fixed, data, contents, variant, &inputs, &animated,
					&program);
				if (template_program == &shaders_mcc_halo2_dynamic_environment)
				{
					shaders_mcc_halo2_dynamic_environment_inputs(shader, &program);
					dynamic_environment = TRUE;
				}
			}
			else if (!shaders_mcc_halo2_pixel_program(sources, stage == _render_mode_halo2_transparent ?
				shaders_mcc_halo2_rule(shader_tag_index) : SHADER_MCC_HALO2_RULE_STAGES, light_colors, &program))
				return FALSE;
			if (memchr(sources, SHADER_MCC_HALO2_SOURCE_FOG_LAYERS, 4))
				shaders_mcc_halo2_fog_constants(contents, variant, &inputs, &program);
		}
	}
	if (shaders_halo2_debug() & 2)
		shaders_halo2_flat_program(&program, 0xFFC08040UL);
	if ((shaders_halo2_debug() & 32) && variant_index == 0)
	{
		/* (debug) one stage's texture alone: HALO_H2_ENGINE_DEBUG_STAGE */
		char const *stage_text = getenv("HALO_H2_ENGINE_DEBUG_STAGE");
		long debug_stage = stage_text ? atol(stage_text) : 3;

		shaders_halo2_flat_program(&program, 0);
		program.PSTextureModes = variant->texture_modes;
		program.PSInputTexture = variant->input_texture;
		program.PSDotMapping = variant->dot_mapping;
		program.PSFinalCombinerInputsABCD = (unsigned long)(8 + debug_stage);
		program.PSFinalCombinerInputsEFG = 0x20 << 8;
	}
	if (getenv("HALO_H2_ENGINE_DEBUG_CUT") && variant_index == 0 && (program.PSCombinerCount & 0xF) > 1)
	{
		/* (debug) the program cut after a stage, showing r0 */
		unsigned long cut = (unsigned long)atol(getenv("HALO_H2_ENGINE_DEBUG_CUT"));

		if (cut >= 1 && cut < (program.PSCombinerCount & 0xF))
			program.PSCombinerCount = (program.PSCombinerCount & ~0xFUL) | cut;
		program.PSFinalCombinerInputsABCD = 12;
		program.PSFinalCombinerInputsEFG = 0x20 << 8;
	}
	if ((((shaders_halo2_debug() & 64) && shaders_halo2_debug_pass((unsigned long)pass->pass_tag)) ||
		(getenv("HALO_H2_ENGINE_DEBUG_SHADER") && strstr(cache_files_halo2_tag_name(shader_tag_index), getenv("HALO_H2_ENGINE_DEBUG_SHADER")))) &&
		shaders_halo2_first_sight(pass->pass_tag ^ (variant_index << 24)))
	{
		long t;
		shaders_halo2_refused("%s %s %s mode %ld pass %08lx variant %ld: modes %08lx count %08lx final %08lx %08lx c %08lx %08lx",
			cache_files_halo2_tag_name(shader_tag_index), shaders_halo2_template_name(shader_tag_index),
			variant->vertex_shader_tag != NONE ? cache_files_halo2_tag_name(variant->vertex_shader_tag) : "-", stage,
			(unsigned long)pass->pass_tag, variant_index, program.PSTextureModes, program.PSCombinerCount,
			program.PSFinalCombinerInputsABCD, program.PSFinalCombinerInputsEFG, program.PSFinalCombinerConstant0,
			program.PSFinalCombinerConstant1);
		for (t = 0; t < (long)(program.PSCombinerCount & 0xF); t++)
			shaders_halo2_refused("  stage %ld rgb %08lx>%08lx a %08lx>%08lx c0 %08lx c1 %08lx", t, program.PSRGBInputs[t],
				program.PSRGBOutputs[t], program.PSAlphaInputs[t], program.PSAlphaOutputs[t], program.PSConstant0[t],
				program.PSConstant1[t]);
	}
	D3DDevice_SetPixelShaderProgram(&program);

	/* K render_device_initialize (@retail 0x12560) and
	lightmap_palettes_load (@retail 0x15b70): the default palette, the
	normals' (K g_bitmap_normal_palette_table), on the four stages, a paletted
	bump map's; the lightmap's replaces it on its stage */
	if (!shaders_halo2_globals.default_palette && !shaders_halo2_globals.default_palette_failed)
	{
		D3DCOLOR *colors = NULL;

		if (D3DDevice_CreatePalette(D3DPALETTE_256, &shaders_halo2_globals.default_palette) != S_OK ||
			!shaders_halo2_globals.default_palette)
		{
			shaders_halo2_globals.default_palette = NULL;
			shaders_halo2_globals.default_palette_failed = TRUE;
		}
		else
		{
			D3DPalette_Lock(shaders_halo2_globals.default_palette, &colors, 0);
			if (colors)
				memcpy(colors, shaders_halo2_normal_palette, sizeof(shaders_halo2_normal_palette));
		}
	}
	/* K shader_state_apply_samplers (@retail 0x189a0): the variant's
	sampler states, a stage each from stage 0; two settings share a byte,
	four bits each (K k_sampler_field_bits) */
	sampled = 0;
	for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(variant->sampler_state_range) && index < 4; index++)
	{
		struct shader_sampler_states_halo2 const *sampler = TAG_BLOCK_HALO2_GET(&contents->sampler_states,
			SHADER_RANGE_HALO2_FIRST(variant->sampler_state_range) + index, struct shader_sampler_states_halo2);
		DWORD stage = (DWORD)index;

		if (!sampler)
			continue;
		if (halo2_mcc_loaded())
		{
			/* (MCC's bytes: its address modes at 3..5, Direct3D 9's numbers,
			the same as our device's; trilinear filtering) */
			unsigned char const *bytes = (unsigned char const *)sampler;

			D3DDevice_SetTextureStageState(stage, D3DTSS_ADDRESSU, bytes[3] ? bytes[3] : D3DTADDRESS_WRAP);
			D3DDevice_SetTextureStageState(stage, D3DTSS_ADDRESSV, bytes[4] ? bytes[4] : D3DTADDRESS_WRAP);
			D3DDevice_SetTextureStageState(stage, D3DTSS_ADDRESSW, bytes[5] ? bytes[5] : D3DTADDRESS_WRAP);
			D3DDevice_SetTextureStageState(stage, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
			D3DDevice_SetTextureStageState(stage, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
			D3DDevice_SetTextureStageState(stage, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
			sampled |= 1UL << index;
			continue;
		}
		D3DDevice_SetTextureStageState(stage, D3DTSS_ADDRESSU, sampler->address_u);
		D3DDevice_SetTextureStageState(stage, D3DTSS_ADDRESSV, sampler->address_v);
		D3DDevice_SetTextureStageState(stage, D3DTSS_ADDRESSW, sampler->address_w);
		D3DDevice_SetTextureStageState(stage, D3DTSS_MAGFILTER, sampler->mip_filters & 15);
		D3DDevice_SetTextureStageState(stage, D3DTSS_MINFILTER, sampler->filters >> 4);
		D3DDevice_SetTextureStageState(stage, D3DTSS_MIPFILTER, sampler->mip_filters >> 4);
		D3DDevice_SetTextureStageState(stage, D3DTSS_MIPMAPLODBIAS, sampler->lod_bias);
		D3DDevice_SetTextureStageState(stage, D3DTSS_MAXMIPLEVEL, sampler->mip_limits >> 4);
		D3DDevice_SetTextureStageState(stage, D3DTSS_MAXANISOTROPY, sampler->mip_limits & 15);
		D3DDevice_SetTextureStageState(stage, D3DTSS_COLORKEYOP, sampler->color_flags >> 4);
		D3DDevice_SetTextureStageState(stage, D3DTSS_COLORSIGN, sampler->color_sign);
		D3DDevice_SetTextureStageState(stage, D3DTSS_ALPHAKILL, sampler->color_flags & 15);
		D3DDevice_SetTextureStageState(stage, D3DTSS_BORDERCOLOR, sampler->border_color);
		D3DDevice_SetTextureStageState(stage, D3DTSS_COLORKEYCOLOR, sampler->key_color);
		sampled |= 1UL << index;
	}
	/* K shader_load_textures with shader_state_bind_textures */
	for (index = 0; index < 4; index++)
	{
		D3DDevice_SetTexture((DWORD)index, NULL);
		if (shaders_halo2_globals.default_palette)
			D3DDevice_SetPalette((DWORD)index, shaders_halo2_globals.default_palette);
	}
	for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(variant->texture_range); index++)
	{
		struct shader_texture_binding_halo2 const *binding = TAG_BLOCK_HALO2_GET(&contents->texture_bindings,
			SHADER_RANGE_HALO2_FIRST(variant->texture_range) + index, struct shader_texture_binding_halo2);
		struct D3DBaseTexture *texture;

		if (!binding || binding->stage >= 4 || binding->texture == SHADER_BINDING_HALO2_NO_TEXTURE ||
			(signed char)binding->texture < 0 || binding->texture >= 8)
		{
			/* K texture_stage_set_engine_source (the ones bound so far) */
			if (binding && binding->stage < 4 && binding->engine_texture < NUMBER_OF_ENGINE_TEXTURES_HALO2 &&
				shaders_halo2_globals.engine_textures[binding->engine_texture])
			{
				boolean target = binding->engine_texture == _engine_texture_halo2_offscreen ||
					binding->engine_texture == _engine_texture_halo2_offscreen_with_size;

				D3DDevice_SetTexture((DWORD)binding->stage, shaders_halo2_globals.engine_textures[binding->engine_texture]);
				if ((sampled >> binding->stage) & 1)
				{
					if (binding->engine_texture == _engine_texture_halo2_lightmap && shaders_halo2_globals.lightmap_palette)
						D3DDevice_SetPalette((DWORD)binding->stage, shaders_halo2_globals.lightmap_palette);
					continue;
				}
				/* K lightmap_palette_select: the lightmap's palette (on stage 3,
				where the lightmap passes bind it) */
				if (binding->engine_texture == _engine_texture_halo2_lightmap && shaders_halo2_globals.lightmap_palette)
					D3DDevice_SetPalette((DWORD)binding->stage, shaders_halo2_globals.lightmap_palette);
				D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_MINFILTER, target ? D3DTEXF_POINT : D3DTEXF_LINEAR);
				D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_MAGFILTER, target ? D3DTEXF_POINT : D3DTEXF_LINEAR);
				D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_MIPFILTER, target ? D3DTEXF_NONE : D3DTEXF_LINEAR);
				D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_ADDRESSU, target ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
				D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_ADDRESSV, target ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
				D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_ADDRESSW, D3DTADDRESS_WRAP);
			}
			if (binding && (shaders_halo2_debug() & 8) && shaders_halo2_debug_pass((unsigned long)pass->pass_tag) && shaders_halo2_first_sight(pass->pass_tag ^ ((unsigned long)variant_index << 24) ^
				((unsigned long)binding->stage << 28) ^ 0x800000UL))
				shaders_halo2_refused("pass %08lx variant %ld: stage %d engine texture %d%s", (unsigned long)pass->pass_tag,
					variant_index, (int)binding->stage, (int)binding->engine_texture,
					binding->engine_texture < NUMBER_OF_ENGINE_TEXTURES_HALO2 &&
					shaders_halo2_globals.engine_textures[binding->engine_texture] ? "" : " (none)");
			continue;
		}
		texture = bitmaps_halo2_texture(slots[binding->texture].bitmap_tag, slots[binding->texture].frame);
		if ((shaders_halo2_debug() & 8) && shaders_halo2_debug_pass((unsigned long)pass->pass_tag) &&
			shaders_halo2_first_sight(pass->pass_tag ^ ((unsigned long)variant_index << 24) ^ ((unsigned long)binding->stage << 28)))
			shaders_halo2_refused("shader %08lx pass %08lx: stage %d slot %d bitmap %08lx #%ld: %s (engine %d flags %d) %s %s",
				(unsigned long)shader_tag_index, (unsigned long)pass->pass_tag, (int)binding->stage, (int)binding->texture,
				(unsigned long)slots[binding->texture].bitmap_tag, slots[binding->texture].frame, texture ? "texture" : "none",
				(int)binding->engine_texture, (int)binding->flags, cache_files_halo2_tag_name(shader_tag_index),
				cache_files_halo2_tag_name(slots[binding->texture].bitmap_tag));
		D3DDevice_SetTexture((DWORD)binding->stage, texture);
		/* (ours, where the pass sets no sampler states) */
		if ((sampled >> binding->stage) & 1)
			continue;
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
	}
	if (dynamic_environment)
	{
		/* (ours) an object's environment (shaders_mcc_halo2_dynamic_environment):
		stage 3 the render globals' bitmap0c at the light's direction, as the
		Xbox's variant binds it (K _engine_texture_globals_0c), in the
		bitmap variant's lightmap's place */
		D3DDevice_SetTexture(3, shaders_halo2_globals.engine_textures[_engine_texture_halo2_globals_0c]);
		D3DDevice_SetTextureStageState(3, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState(3, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState(3, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState(3, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
		D3DDevice_SetTextureStageState(3, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
		D3DDevice_SetTextureStageState(3, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
	}
	if (change_color)
	{
		/* (ours) the change-color pass's slots its MCC variant doesn't bind
		(shaders_mcc_halo2_change_color_program): the one-color pass's
		slots 1, 2 and 0 on stages 0 to 2, the others' slot 3 on stage 3 */
		static unsigned char const one[3][2] = { { 0, 1 }, { 1, 2 }, { 2, 0 } };
		static unsigned char const more[1][2] = { { 3, 3 } };
		unsigned char const (*list)[2] = change_color == 1 ? one : more;
		long count = change_color == 1 ? 3 : 1;

		for (index = 0; index < count; index++)
		{
			DWORD texture_stage = list[index][0];

			D3DDevice_SetTexture(texture_stage, bitmaps_halo2_texture(slots[list[index][1]].bitmap_tag, slots[list[index][1]].frame));
			D3DDevice_SetTextureStageState(texture_stage, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
			D3DDevice_SetTextureStageState(texture_stage, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
			D3DDevice_SetTextureStageState(texture_stage, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
			D3DDevice_SetTextureStageState(texture_stage, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
			D3DDevice_SetTextureStageState(texture_stage, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
		}
	}
	return TRUE;
}

/* (ours, debug) HALO_H2_ENGINE_DUMP_TEMPLATE=<part of a template's name>:
once, for the first shader of each such template, each mode's passes and
variants: the bindings, the fixed and input pixel color targets, and the
pass's own program (the Xbox's combiner, with its parts built; an MCC
map's variants hold no program) */
/* (debug, ours) an animated pixel color's target, as the dump lists them */
static void shaders_halo2_dump_animated_color(
	void *context,
	unsigned short destination,
	unsigned char channels,
	unsigned long value)
{
	(void)context;
	platform_log("halo2 render: dump:    animated color -> %04x ch %02x (now %08lx)", (unsigned int)destination,
		(unsigned int)channels, value);
}

static void shaders_halo2_dump_templates(
	void)
{
	static boolean dumped;
	char const *want = getenv("HALO_H2_ENGINE_DUMP_TEMPLATE");
	long seen_templates[64];
	long seen_count = 0;
	long at = 0;
	long tag_index;

	if (dumped || !want || !*want)
		return;
	dumped = TRUE;
	while ((tag_index = cache_files_halo2_tag_iterator_next(&at, SHADER_TAG_HALO2)) != NONE)
	{
		struct material_shader_halo2 const *shader = tag_get(SHADER_TAG_HALO2, tag_index);
		struct material_shader_data_halo2 const *data = shader ? tag_block_halo2_element(
			(struct tag_block_halo2 const *)&shader->data_count, 0, (long)sizeof(struct material_shader_data_halo2)) : NULL;
		struct material_shader_template_halo2 const *template_definition;
		struct shader_pass_tables_halo2 const *tables;
		struct shader_stage_group_halo2 const *stage_group;
		long stage, index;

		if (getenv("HALO_H2_ENGINE_DUMP_LIST") && strstr(cache_files_halo2_tag_name(tag_index), getenv("HALO_H2_ENGINE_DUMP_LIST")))
			platform_log("halo2 render: dump: list %s %p %s", cache_files_halo2_tag_name(tag_index), (void const *)data,
				data ? shaders_halo2_template_name(tag_index) : "-");
		if (!data || !strstr(shaders_halo2_template_name(tag_index), want))
			continue;
		for (index = 0; index < seen_count && seen_templates[index] != data->template_index; index++)
			;
		if (index < seen_count || seen_count >= 64)
			continue;
		seen_templates[seen_count++] = data->template_index;
		if (!(template_definition = tag_get(TEMPLATE_TAG_HALO2, data->template_index)) ||
			!(tables = tag_block_halo2_element((struct tag_block_halo2 const *)&template_definition->tables_count, 0,
				(long)sizeof(struct shader_pass_tables_halo2))) ||
			!(stage_group = TAG_BLOCK_HALO2_GET(&tables->groups, 0, struct shader_stage_group_halo2)))
		{
			continue;
		}
		platform_log("halo2 render: dump: %s (%s): stage mask %08lx, %ld colors", cache_files_halo2_tag_name(tag_index),
			shaders_halo2_template_name(tag_index), (unsigned long)stage_group->stage_mask, (long)data->colors.count);
		for (index = 0; index < (long)data->colors.count; index++)
		{
			unsigned long const *color = TAG_BLOCK_HALO2_GET(&data->colors, index, unsigned long);

			if (color)
				platform_log("halo2 render: dump:   color %ld = %08lx", index, *color);
		}
		for (index = 0; index < (long)data->bitmaps.count; index++)
		{
			struct material_bitmap_halo2 const *bitmap = TAG_BLOCK_HALO2_GET(&data->bitmaps, index, struct material_bitmap_halo2);

			if (bitmap)
				platform_log("halo2 render: dump:   bitmap %ld = %s #%ld", index, bitmap->bitmap_tag_index != NONE ?
					cache_files_halo2_tag_name(bitmap->bitmap_tag_index) : "-", (long)(bitmap->bitmap_index & 0xFFFF));
		}
		for (stage = 0; stage < 21; stage++)
		{
			unsigned short const *range = TAG_BLOCK_HALO2_GET(&tables->stage_ranges,
				SHADER_RANGE_HALO2_FIRST(stage_group->stage_range) + stage, unsigned short);
			long pass_index;

			for (pass_index = 0; range && pass_index < (long)SHADER_RANGE_HALO2_COUNT(*range); pass_index++)
			{
				struct shader_pass_entry_halo2 const *pass = TAG_BLOCK_HALO2_GET(&tables->passes,
					SHADER_RANGE_HALO2_FIRST(*range) + pass_index, struct shader_pass_entry_halo2);
				struct shader_pass_tag_halo2 const *pass_tag = pass ? tag_get(PASS_TAG_HALO2, pass->pass_tag) : NULL;
				struct shader_pass_contents_halo2 const *contents = pass_tag ? tag_block_halo2_element(
					(struct tag_block_halo2 const *)&pass_tag->definition_count, 0,
					(long)sizeof(struct shader_pass_contents_halo2)) : NULL;
				long variant_index;

				if (!contents)
					continue;
				platform_log("halo2 render: dump:  mode %ld pass %ld %08lx %s, %ld variants", stage, pass_index,
					(unsigned long)pass->pass_tag, cache_files_halo2_tag_name(pass->pass_tag), (long)contents->variants.count);
				for (variant_index = 0; variant_index < (long)contents->variants.count && variant_index < 3; variant_index++)
				{
					struct shader_pass_variant_halo2 const *variant = halo2_mcc_loaded() ?
						tag_block_halo2_element(&contents->variants, variant_index, SHADER_MCC_HALO2_VARIANT_SIZE) :
						TAG_BLOCK_HALO2_GET(&contents->variants, variant_index, struct shader_pass_variant_halo2);
					struct shader_fixed_value_ranges_halo2 const *fixed = TAG_BLOCK_HALO2_GET(&tables->variants,
						SHADER_RANGE_HALO2_FIRST(pass->variant_range) + variant_index, struct shader_fixed_value_ranges_halo2);
					char text[200];
					long used = 0, t;

					if (!variant)
						continue;
					for (t = 0; t < (long)SHADER_RANGE_HALO2_COUNT(variant->texture_range) && used < 180; t++)
					{
						struct shader_texture_binding_halo2 const *binding = TAG_BLOCK_HALO2_GET(&contents->texture_bindings,
							SHADER_RANGE_HALO2_FIRST(variant->texture_range) + t, struct shader_texture_binding_halo2);

						if (binding)
							used += snprintf(text + used, sizeof(text) - (size_t)used, " s%d:%s%d", (int)binding->stage,
								binding->texture < 8 ? "slot" : "engine", binding->texture < 8 ? (int)binding->texture :
								(int)binding->engine_texture);
					}
					text[used] = 0;
					platform_log("halo2 render: dump:   variant %ld vs %s:%s", variant_index, variant->vertex_shader_tag != NONE ?
						cache_files_halo2_tag_name(variant->vertex_shader_tag) : "-", text);
					for (t = 0; fixed && t < (long)SHADER_RANGE_HALO2_COUNT(fixed->texture_range); t++)
					{
						struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&tables->fixed_value_targets,
							SHADER_RANGE_HALO2_FIRST(fixed->texture_range) + t, struct shader_value_target_halo2);

						if (target)
							platform_log("halo2 render: dump:    fixed bitmap %d -> slot %04x", target->source, target->destination);
					}
					for (t = 0; fixed && t < (long)SHADER_RANGE_HALO2_COUNT(fixed->vertex_value_range); t++)
					{
						struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&tables->fixed_value_targets,
							SHADER_RANGE_HALO2_FIRST(fixed->vertex_value_range) + t, struct shader_value_target_halo2);
						float const *value = target ? TAG_BLOCK_HALO2_GET(&data->vertex_values, target->source, shader_vertex_value_halo2) : NULL;

						if (target)
							platform_log("halo2 render: dump:    fixed vertex value %d -> %04x ch %02x (%g %g %g %g)", target->source,
								target->destination, target->channels, value ? value[0] : 0.0f, value ? value[1] : 0.0f,
								value ? value[2] : 0.0f, value ? value[3] : 0.0f);
					}
					for (t = 0; fixed && t < (long)SHADER_RANGE_HALO2_COUNT(fixed->pixel_color_range); t++)
					{
						struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&tables->fixed_value_targets,
							SHADER_RANGE_HALO2_FIRST(fixed->pixel_color_range) + t, struct shader_value_target_halo2);

						if (target)
							platform_log("halo2 render: dump:    fixed color %d -> %04x ch %02x", target->source, target->destination,
								target->channels);
					}
					for (t = 0; t < (long)SHADER_RANGE_HALO2_COUNT(variant->input_pixel_color_range); t++)
					{
						struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&contents->input_targets,
							SHADER_RANGE_HALO2_FIRST(variant->input_pixel_color_range) + t, struct shader_value_target_halo2);

						if (target)
							platform_log("halo2 render: dump:    input %d -> %04x ch %02x", target->source, target->destination,
								target->channels);
					}
					{
						struct shader_animation_pass_halo2 animation;
						D3DPIXELSHADERDEF scratch;
						float constants[16][4];
						unsigned long changed = 0;

						memset(&animation, 0, sizeof(animation));
						memset(&scratch, 0, sizeof(scratch));
						animation.contents = contents;
						animation.variant = variant;
						animation.program = &scratch;
						animation.constants = constants;
						animation.constants_changed = &changed;
						animation.pixel_color = shaders_halo2_dump_animated_color;
						animation.pixel_colors_only = TRUE;
						shader_animations_halo2_apply(data, 0, stage, pass_index, variant_index, &animation);
					}
					if (halo2_mcc_loaded())
					{
						/* (an MCC map: our template program for the mode, if
						there is one, without its constants) */
						struct shader_mcc_halo2_template_program const *template_program =
							shaders_mcc_halo2_template_program(tag_index, stage);
						unsigned char sources[4];
						D3DPIXELSHADERDEF program;

						memset(&program, 0, sizeof(program));
						shaders_mcc_halo2_sources(contents, variant, variant_index, stage, sources);
						if (template_program && template_program->build(sources, &program))
						{
							platform_log("halo2 render: dump:    ours: modes %08lx count %08lx final %08lx %08lx",
								program.PSTextureModes, program.PSCombinerCount, program.PSFinalCombinerInputsABCD,
								program.PSFinalCombinerInputsEFG);
							for (t = 0; t < (long)(program.PSCombinerCount & 0xF) && t < 8; t++)
								platform_log("halo2 render: dump:    stage %ld rgb %08lx>%08lx a %08lx>%08lx c0 %08lx c1 %08lx", t,
									program.PSRGBInputs[t], program.PSRGBOutputs[t], program.PSAlphaInputs[t], program.PSAlphaOutputs[t],
									program.PSConstant0[t], program.PSConstant1[t]);
						}
					}
					else
					{
						D3DPIXELSHADERDEF program;
						unsigned char part_first_stages[8];
						struct shader_inputs_halo2 inputs;

						memcpy(&program, variant->pixel_program, sizeof(program));
						shaders_halo2_inputs_refresh(&inputs, shader, variant);
						if (SHADER_RANGE_HALO2_COUNT(variant->combiner_part_range))
						{
							shaders_halo2_build_combiners(contents, variant, &program, part_first_stages, &inputs);
							{
								long q;

								/* each part's switch and its blocks' stages */
								for (q = 0; q < (long)SHADER_RANGE_HALO2_COUNT(variant->combiner_part_range); q++)
								{
									struct shader_combiner_part_halo2 const *part = TAG_BLOCK_HALO2_GET(&contents->combiner_parts,
										SHADER_RANGE_HALO2_FIRST(variant->combiner_part_range) + q, struct shader_combiner_part_halo2);
									long block_index, stage_index;

									if (!part)
										continue;
									platform_log("halo2 render: dump:    part %ld switch %d (now %ld), %d blocks", q, (int)part->switch_index,
										part->switch_index >= 0 && part->switch_index < 8 ? inputs.switches[part->switch_index] : -1L,
										(int)SHADER_RANGE_HALO2_COUNT(part->block_range));
									for (block_index = 0; block_index < (long)SHADER_RANGE_HALO2_COUNT(part->block_range); block_index++)
									{
										struct shader_combiner_block_halo2 const *block = TAG_BLOCK_HALO2_GET(&contents->combiner_blocks,
											SHADER_RANGE_HALO2_FIRST(part->block_range) + block_index, struct shader_combiner_block_halo2);

										for (stage_index = 0; block && stage_index < (long)SHADER_RANGE_HALO2_COUNT(block->stage_range);
											stage_index++)
										{
											struct shader_combiner_stage_halo2 const *combiner = TAG_BLOCK_HALO2_GET(&contents->combiner_stages,
												SHADER_RANGE_HALO2_FIRST(block->stage_range) + stage_index, struct shader_combiner_stage_halo2);

											if (combiner)
												platform_log("halo2 render: dump:     block %ld stage %ld%s rgb %08lx>%08lx a %08lx>%08lx c0 %08lx c1 %08lx",
													block_index, stage_index, (block->flags & 1) &&
													stage_index + 1 == (long)SHADER_RANGE_HALO2_COUNT(block->stage_range) ? " (final)" : "",
													(unsigned long)combiner->color_inputs, (unsigned long)combiner->color_outputs,
													(unsigned long)combiner->alpha_inputs, (unsigned long)combiner->alpha_outputs,
													(unsigned long)combiner->constant0, (unsigned long)combiner->constant1);
										}
									}
								}
							}
							platform_log("halo2 render: dump:    parts %d, first stages %d %d %d %d %d %d %d %d",
								(int)SHADER_RANGE_HALO2_COUNT(variant->combiner_part_range), part_first_stages[0],
								part_first_stages[1], part_first_stages[2], part_first_stages[3], part_first_stages[4],
								part_first_stages[5], part_first_stages[6], part_first_stages[7]);
						}
						platform_log("halo2 render: dump:    modes %08lx count %08lx final %08lx %08lx c %08lx %08lx",
							program.PSTextureModes, program.PSCombinerCount, program.PSFinalCombinerInputsABCD,
							program.PSFinalCombinerInputsEFG, program.PSFinalCombinerConstant0, program.PSFinalCombinerConstant1);
						for (t = 0; t < (long)(program.PSCombinerCount & 0xF) && t < 8; t++)
							platform_log("halo2 render: dump:    stage %ld rgb %08lx>%08lx a %08lx>%08lx c0 %08lx c1 %08lx", t,
								program.PSRGBInputs[t], program.PSRGBOutputs[t], program.PSAlphaInputs[t], program.PSAlphaOutputs[t],
								program.PSConstant0[t], program.PSConstant1[t]);
					}
				}
			}
		}
	}
}

boolean shaders_halo2_pass_apply(
	long shader_tag_index,
	long group,
	long stage,
	long pass_index,
	long variant_index,
	struct shader_pass_variant_halo2 const **variant_out)
{
	struct material_shader_halo2 const *shader = tag_get(SHADER_TAG_HALO2, shader_tag_index);
	struct material_shader_data_halo2 const *data = shader ? tag_block_halo2_element(
		(struct tag_block_halo2 const *)&shader->data_count, 0, (long)sizeof(struct material_shader_data_halo2)) : NULL;

	shaders_halo2_dump_templates();
	*variant_out = NULL;
	return data && shaders_halo2_pass_apply_data(shader_tag_index, shader, data, group, stage, pass_index, variant_index,
		variant_out);
}

/* K shader_pass_set (@retail 0x1bbf0) for a tag other than a shader (a
particle's, whose shader data is in its own tag): the four lighting settings
a shader tag gives are 0, and the pass is the data's */
boolean shaders_halo2_pass_apply_material(
	long tag_index,
	struct material_shader_data_halo2 const *data,
	long group,
	long stage,
	long pass_index,
	long variant_index,
	struct shader_pass_variant_halo2 const **variant_out)
{
	static struct material_shader_halo2 const no_settings;

	*variant_out = NULL;
	return data && shaders_halo2_pass_apply_data(tag_index, &no_settings, data, group, stage, pass_index, variant_index,
		variant_out);
}

/* K material_pass_select's lookup over a material's data: the variant of
the pass, NULL where any of it is missing (and the stage mask of the first
detail group through stage_mask) */
struct shader_pass_variant_halo2 const *shaders_halo2_material_pass_variant(
	struct material_shader_data_halo2 const *data,
	long stage,
	long pass_index,
	long variant_index,
	unsigned long *stage_mask)
{
	struct material_shader_template_halo2 const *template_definition;
	struct shader_pass_tables_halo2 const *tables;
	struct shader_stage_group_halo2 const *stage_group;
	unsigned short const *range;
	struct shader_pass_entry_halo2 const *pass;
	struct shader_pass_tag_halo2 const *pass_tag;
	struct shader_pass_contents_halo2 const *definition;

	if (stage_mask)
		*stage_mask = 0;
	if (!data || !(template_definition = tag_get(TEMPLATE_TAG_HALO2, data->template_index)) ||
		!(tables = tag_block_halo2_element((struct tag_block_halo2 const *)&template_definition->tables_count, 0,
			(long)sizeof(struct shader_pass_tables_halo2))) ||
		!(stage_group = TAG_BLOCK_HALO2_GET(&tables->groups, 0, struct shader_stage_group_halo2)))
	{
		return NULL;
	}
	if (stage_mask)
		*stage_mask = stage_group->stage_mask;
	if (!(range = TAG_BLOCK_HALO2_GET(&tables->stage_ranges, SHADER_RANGE_HALO2_FIRST(stage_group->stage_range) + stage,
			unsigned short)) ||
		pass_index >= (long)SHADER_RANGE_HALO2_COUNT(*range) ||
		!(pass = TAG_BLOCK_HALO2_GET(&tables->passes, SHADER_RANGE_HALO2_FIRST(*range) + pass_index,
			struct shader_pass_entry_halo2)) ||
		!(pass_tag = tag_get(PASS_TAG_HALO2, pass->pass_tag)) ||
		!(definition = tag_block_halo2_element((struct tag_block_halo2 const *)&pass_tag->definition_count, 0,
			(long)sizeof(struct shader_pass_contents_halo2))))
	{
		return NULL;
	}
	return shaders_halo2_variant(definition, variant_index);
}

/* K particle_sprite_bind_shader_pass's vertex shader (vertex_shader_load
@retail 0x1c590 with vertex_format_select_immediate @retail 0x1ccb0): the
tag's entry made the program for immediate vertices (no streams); FALSE
without an entry that has a complete instruction */
boolean shaders_halo2_vertex_shader_immediate(
	long vertex_shader_tag,
	long entry_index)
{
	unsigned char formats[1] = { 0 };
	struct vertex_shader_entry_halo2 const *entry;
	DWORD handle;

	if (vertex_shader_tag == NONE || !(entry = vertex_shader_halo2_entry(vertex_shader_tag, entry_index)) ||
		(entry->byte_count >> 4) <= 0)
	{
		return FALSE;
	}
	if (!(handle = vertex_shader_halo2_handle(vertex_shader_tag, entry_index, formats, 0)))
	{
		shaders_halo2_refused("no program for vrtx %08lx entry %ld (immediate)", (unsigned long)vertex_shader_tag, entry_index);
		return FALSE;
	}
	D3DDevice_SetVertexShader(handle);
	return TRUE;
}

/* (ours) a flat pixel program: the final combiner gives the constant color,
for draws that have no pass yet */
void shaders_halo2_flat_program(
	D3DPIXELSHADERDEF *program,
	unsigned long argb)
{
	memset(program, 0, sizeof(*program));
	/* one general stage doing nothing (r0 = 0), the final combiner's D the
	constant 0 and its G (alpha) the same */
	program->PSCombinerCount = PS_COMBINERCOUNT(1, 0);
	program->PSFinalCombinerInputsABCD = PS_REGISTER_C0;
	program->PSFinalCombinerInputsEFG = (PS_REGISTER_C0 | 0x10) << 8; /* G: alpha of c0 */
	program->PSFinalCombinerConstant0 = argb;
}

/* (ours) what the cache made, for the logs */
void shaders_halo2_statistics(
	long *programs,
	long *failures)
{
	*programs = shaders_halo2_globals.programs_made;
	*failures = shaders_halo2_globals.failures;
}

void shaders_halo2_engine_texture_set(
	long engine_texture,
	struct D3DBaseTexture *texture)
{
	if (engine_texture >= 0 && engine_texture < NUMBER_OF_ENGINE_TEXTURES_HALO2)
		shaders_halo2_globals.engine_textures[engine_texture] = texture;
}

void shaders_halo2_lightmap_set(
	struct D3DBaseTexture *texture,
	D3DPalette *palette)
{
	shaders_halo2_globals.engine_textures[_engine_texture_halo2_lightmap] = texture;
	shaders_halo2_globals.lightmap_palette = palette;
}

/* K vertex_shader_select_global_variant (render_device.cpp @retail 0x1cbe0)
and vertex_shader_load (@retail 0x1c590): one of the render globals'
vertex shaders (render_globals_definition.h: vertex_shader_count at +0x58,
the block of tag references at +0x5c), in the variant for mode, made the
program for immediate vertices (no streams: SetVertexData's registers are
its inputs). The tag index through tag_out; FALSE without one */
/* (ours) the screen quads' vertex program on an MCC map, where the render
globals' is MCC's bytecode: the Xbox's screen program (its 4 instructions,
read off the Xbox map: oPos = v0, oT0 = oT1 = v3, oD0 = v9, the quad's
immediate attributes), into function (a header word and 4 instructions) */
long shaders_mcc_halo2_screen_quad_program(
	void *function_out)
{
	DWORD *function = function_out;
	static unsigned char const inputs[4] = { 0, 3, 3, 9 };
	static unsigned char const outputs[4] = { 0, 9, 10, 3 };
	struct shader_mcc_halo2_operand input = { 2, 0, MCC_XYZW }, none = { 0, 0, 0 };
	long index;

	for (index = 0; index < 4; index++)
		shaders_mcc_halo2_instruction(function + 1 + 4 * index, 1 /* mov */, 0, input, none, none, inputs[index], 0, 0, 7, 0, 0xF,
			outputs[index], index == 3);
	function[0] = (4UL << 16) | 0x2078;
	return 4;
}

boolean shaders_halo2_global_vertex_shader_select(
	long slot,
	long mode,
	long variant_index,
	long *tag_out)
{
	struct globals_halo2 const *globals = globals_halo2_get();
	unsigned char const *settings;
	long count;
	unsigned long references;
	long tag_index;
	long entry;
	DWORD handle;
	unsigned char formats[1] = { 0 };

	if (tag_out)
		*tag_out = NONE;
	/* (ours) on an MCC map the render globals' vertex shaders are MCC's
	bytecode: the screen filter's program is ours, what the Xbox's is
	(its 7 instructions, read off the Xbox map: oPos = v0, oT0..oT3 =
	v1..v4, oD0 = v5, oD1 = v6, the screen quad's immediate attributes) */
	if (halo2_mcc_loaded() && slot == SHADER_MCC_HALO2_SCREEN_FILTER_SLOT)
	{
		static DWORD mcc_handle = 0;

		if (!mcc_handle)
		{
			static unsigned char const outputs[7] = { 0, 9, 10, 11, 12, 3, 4 };
			struct shader_mcc_halo2_operand input = { 2, 0, MCC_XYZW }, none = { 0, 0, 0 };
			DWORD declaration[1] = { D3DVSD_END() };
			DWORD function[1 + 4 * 7];
			long index;

			for (index = 0; index < 7; index++)
				shaders_mcc_halo2_instruction(function + 1 + 4 * index, 1 /* mov */, 0, input, none, none, index, 0, 0, 7, 0, 0xF,
					outputs[index], index == 6);
			function[0] = (7UL << 16) | 0x2078;
			if (D3DDevice_CreateVertexShader(declaration, function, &mcc_handle, 0) < 0)
				mcc_handle = 0;
		}
		if (!mcc_handle)
			return FALSE;
		D3DDevice_SetVertexShader(mcc_handle);
		return TRUE;
	}
	/* (ours) the weather's fog banks' program on an MCC map, what the
	Xbox's is (its 5 instructions, read off the Xbox map, the same words):
	oPos = v0, oT0 = v1 (the scene's depth), oT1..oT3.xy = v2..v4 plus
	the three layers' offsets */
	if (halo2_mcc_loaded() && slot == SHADER_MCC_HALO2_WEATHER_LAYER_SLOT)
	{
		static DWORD mcc_handle = 0;

		if (!mcc_handle)
		{
			static unsigned char const outputs[5] = { 0, 9, 10, 11, 12 };
			struct shader_mcc_halo2_operand input = { 2, 0, MCC_XYZW }, constant = { 3, 0, MCC_XYZW };
			DWORD declaration[1] = { D3DVSD_END() };
			DWORD function[1 + 4 * 5];
			long index;

			for (index = 0; index < 5; index++)
			{
				boolean moved = index < 2;

				shaders_mcc_halo2_instruction(function + 1 + 4 * index, moved ? 1 /* mov */ : 3 /* add */, 0, input, input,
					moved ? input : constant, index, moved ? -96 : SHADER_MCC_HALO2_WEATHER_OFFSETS + index - 2, 0, 7, 0,
					moved ? 0xF : 0xC, outputs[index], index == 4);
			}
			function[0] = (5UL << 16) | 0x2078;
			if (D3DDevice_CreateVertexShader(declaration, function, &mcc_handle, 0) < 0)
				mcc_handle = 0;
		}
		if (!mcc_handle)
			return FALSE;
		D3DDevice_SetVertexShader(mcc_handle);
		return TRUE;
	}
	/* (ours) the weather particles' program on an MCC map: the Xbox's
	weather_particle (its 9 instructions, the words read off the Xbox map,
	copied as they are):
	1-4: dph oPos.x/y/z/w, v0, c[-96..-93] (the view's rows), w also to r10.x;
	5:   mul oPos.xyz, r12 (oPos read back), c[-86] (the viewport's scale);
	6:   mov oD0, v1 (the color); rcp r1.x, r10.x (1 / w);
	7:   rcc r11.w, r12.w;
	8:   mul oPts.x, r1.x, v0.w (K's size times 2^24 - 1, over w);
	9:   mad oPos.xyz, r12, r11.w, c[-85] (the viewport's offset), the end */
	if (halo2_mcc_loaded() && slot == SHADER_MCC_HALO2_WEATHER_PARTICLE_SLOT)
	{
		static DWORD const function[1 + 4 * 9] =
		{
			0x00092078UL,
			0x00000000UL, 0x00C0001BUL, 0x08361800UL, 0x20B08800UL,
			0x00000000UL, 0x00C0201BUL, 0x08363800UL, 0x20B04800UL,
			0x00000000UL, 0x00C0401BUL, 0x08365800UL, 0x20B02800UL,
			0x00000000UL, 0x00C0601BUL, 0x08367800UL, 0x28A01800UL,
			0x00000000UL, 0x0041401AUL, 0xC4355800UL, 0x2090E800UL,
			0x00000000UL, 0x0420021BUL, 0x18001002UL, 0x90A8F818UL,
			0x00000000UL, 0x06000000UL, 0x080013FFUL, 0x10B10000UL,
			0x00000000UL, 0x00400000UL, 0x15FE1000UL, 0x20A08830UL,
			0x00000000UL, 0x0081601AUL, 0xC5FF686AUL, 0xF0B0E801UL,
		};
		static DWORD mcc_handle = 0;

		if (!mcc_handle)
		{
			DWORD declaration[1] = { D3DVSD_END() };

			if (D3DDevice_CreateVertexShader(declaration, function, &mcc_handle, 0) < 0)
				mcc_handle = 0;
		}
		/* (debug) the same dump as the Xbox map's, to compare the words */
		if (getenv("HALO_H2_ENGINE_DUMP_GLOBAL_VS") && atol(getenv("HALO_H2_ENGINE_DUMP_GLOBAL_VS")) == slot &&
			shaders_halo2_first_sight(0x56530000UL ^ (unsigned long)slot))
		{
			long word;

			platform_log("halo2 render: dump: global vs slot %ld (ours, MCC) entry 0: %ld bytes", slot, (long)sizeof(function));
			for (word = 0; word + 3 < (long)(sizeof(function) / sizeof(function[0])); word += 4)
				platform_log("halo2 render: dump:   %08lx %08lx %08lx %08lx", (unsigned long)function[word],
					(unsigned long)function[word + 1], (unsigned long)function[word + 2], (unsigned long)function[word + 3]);
			platform_log("halo2 render: dump:   tail %08lx", (unsigned long)function[sizeof(function) / sizeof(function[0]) - 1]);
		}
		if (!mcc_handle)
			return FALSE;
		D3DDevice_SetVertexShader(mcc_handle);
		return TRUE;
	}
	if (!globals || globals->render_settings.count <= 0 ||
		!(settings = tag_block_halo2_element(&globals->render_settings, 0, 0xD4)))
	{
		return FALSE;
	}
	memcpy(&count, settings + 0x58, sizeof(count));
	memcpy(&references, settings + 0x5C, sizeof(references));
	if (slot < 0 || slot >= count || !references)
		return FALSE;
	memcpy(&tag_index, (unsigned char const *)xbox_pointer(references) + slot * 8 + 4, sizeof(tag_index));
	if (tag_index == NONE)
		return FALSE;
	entry = shaders_halo2_vertex_shader_variant(mode, variant_index, tag_index);
	/* (ours, debug) HALO_H2_ENGINE_DUMP_GLOBAL_VS=slot logs that slot's
	program words once, to compare our MCC copies with the Xbox's */
	if (getenv("HALO_H2_ENGINE_DUMP_GLOBAL_VS") && atol(getenv("HALO_H2_ENGINE_DUMP_GLOBAL_VS")) == slot &&
		shaders_halo2_first_sight(0x56530000UL ^ (unsigned long)slot))
	{
		struct vertex_shader_entry_halo2 const *dumped = vertex_shader_halo2_entry(tag_index, entry);
		unsigned long const *words = dumped && dumped->program ? xbox_pointer(dumped->program) : NULL;
		long word;

		platform_log("halo2 render: dump: global vs slot %ld (%s) entry %ld: %ld bytes", slot,
			cache_files_halo2_tag_name(tag_index), entry, dumped ? (long)dumped->byte_count : -1L);
		for (word = 0; words && word + 3 < (long)(dumped->byte_count >> 2); word += 4)
			platform_log("halo2 render: dump:   %08lx %08lx %08lx %08lx", words[word], words[word + 1], words[word + 2],
				words[word + 3]);
		if (words && (dumped->byte_count & 15))
			platform_log("halo2 render: dump:   tail %08lx", words[(dumped->byte_count >> 2) - 1]);
	}
	if (!(handle = vertex_shader_halo2_handle(tag_index, entry, formats, 0)))
	{
		shaders_halo2_refused("no program for the render globals' vertex shader %ld (vrtx %08lx entry %ld)", slot,
			(unsigned long)tag_index, entry);
		return FALSE;
	}
	D3DDevice_SetVertexShader(handle);
	if (tag_out)
		*tag_out = tag_index;
	return TRUE;
}

/* K shader_state_reset (@retail 0x16b10): the current pass's closing
render states, and no pass current */
void shaders_halo2_reset(
	void)
{
	if (shaders_halo2_globals.current_variant)
	{
		shaders_halo2_apply_render_states(shaders_halo2_globals.current_contents,
			shaders_halo2_globals.current_variant->closing_render_state_range, 0, NONE);
	}
	shaders_halo2_globals.current_contents = NULL;
	shaders_halo2_globals.current_variant = NULL;
}

void shaders_halo2_dispose(
	void)
{
	if (shaders_halo2_globals.default_palette)
		D3DResource_Release((D3DResource *)shaders_halo2_globals.default_palette);
	memset(&shaders_halo2_globals, 0, sizeof(shaders_halo2_globals));
}

#endif
