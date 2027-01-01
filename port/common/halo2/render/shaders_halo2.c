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
#include "halo2_render.h"
#include <xdk_d3d8.h>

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
} shaders_halo2_globals;

/* ---------- private code */

/* (ours) HALO_H2_ENGINE_DEBUG's bits, for finding what a pass breaks: 1
leaves out its render states, 2 its pixel program, 4 logs the first
passes' states */
static long shaders_halo2_debug(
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
static void shaders_halo2_refused(
	char const *format,
	...)
{
	static long said;
	char line[256];
	va_list arguments;

	if (said >= 40)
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
	return TAG_BLOCK_HALO2_GET(&definition->variants, variant_index, struct shader_pass_variant_halo2);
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

/* K geometry_part_set_vertex_shader (@retail 0x1caa0) with
vertex_streams_set_for_geometry (@retail 0x1c8c0): the section's program for
the part's type, and its streams. FALSE if a stream or program is missing,
or the streams don't supply every input the program reads */
boolean shaders_halo2_set_vertex_shader(
	long vertex_shader_tag,
	struct geometry_part_summary_halo2 const *info,
	unsigned short part_type,
	struct draw_geometry_halo2 const *geometry)
{
	struct geometry_stream_halo2 const *streams;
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
	if (stream_count <= 0 || stream_count > VERTEX_STREAMS_HALO2_MAXIMUM || !geometry->streams)
	{
		shaders_halo2_refused("%ld streams at %08lx", stream_count, (unsigned long)geometry->streams);
		return FALSE;
	}
	streams = xbox_pointer(geometry->streams);
	for (index = 0; index < stream_count; index++)
	{
		unsigned char const *layout;
		long element;

		formats[index] = streams[index].format;
		if (streams[index].format >= VERTEX_LAYOUT_HALO2_COUNT || !streams[index].buffer)
		{
			shaders_halo2_refused("stream %ld: layout %d, buffer %08lx", index, (int)streams[index].format,
				(unsigned long)streams[index].buffer);
			return FALSE;
		}
		layout = vertex_layouts_halo2[streams[index].format];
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
		struct fixup_trailer_halo2 const *trailer = xbox_pointer(streams[index].buffer);
		D3DVertexBuffer *header = &shaders_halo2_globals.streams[index];

		header->Common = trailer->common;
		header->Data = trailer->physical_address + (unsigned long)streams[index].offset;
		header->Lock = 0;
		D3DDevice_SetStreamSource((UINT)index, header, streams[index].stride);
	}
	if (mask)
		shaders_halo2_refused("vrtx %08lx entry %ld reads inputs %08lx no stream has", (unsigned long)vertex_shader_tag,
			program_index, mask);
	return mask == 0;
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

/* K shader_state_build_combiners (@retail 0x1ba00): a pixel program from
its parts' blocks of stages, each part's block picked by its switch (ours:
the first block until the inputs are read, K shader_inputs_refresh); a
block's last stage can be the final combiner. part_first_stages gets each
part's first stage */
static void shaders_halo2_build_combiners(
	struct shader_pass_contents_halo2 const *contents,
	struct shader_pass_variant_halo2 const *variant,
	D3DPIXELSHADERDEF *program,
	unsigned char *part_first_stages)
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
		if (!part || !(block = TAG_BLOCK_HALO2_GET(&contents->combiner_blocks, SHADER_RANGE_HALO2_FIRST(part->block_range),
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
struct shader_texture_slot_halo2
{
	long bitmap_tag;
	long frame;
};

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
boolean shaders_halo2_pass_apply(
	long shader_tag_index,
	long group,
	long stage,
	long pass_index,
	long variant_index,
	struct shader_pass_variant_halo2 const **variant_out)
{
	struct material_shader_halo2 const *shader = tag_get(SHADER_TAG_HALO2, shader_tag_index);
	struct material_shader_data_halo2 const *data;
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
	long parts;
	long index;

	*variant_out = NULL;
	if (!shader || !(data = tag_block_halo2_element((struct tag_block_halo2 const *)&shader->data_count, 0,
		(long)sizeof(struct material_shader_data_halo2))) ||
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
		!(variant = TAG_BLOCK_HALO2_GET(&contents->variants, variant_index, struct shader_pass_variant_halo2)))
	{
		return FALSE;
	}
	*variant_out = variant;
	fixed = TAG_BLOCK_HALO2_GET(&tables->variants, SHADER_RANGE_HALO2_FIRST(pass->variant_range) + variant_index,
		struct shader_fixed_value_ranges_halo2);

	/* the render states */
	for (index = 0; !(shaders_halo2_debug() & 1) && index < (long)SHADER_RANGE_HALO2_COUNT(variant->render_state_range); index++)
	{
		struct shader_render_state_halo2 const *state = TAG_BLOCK_HALO2_GET(&contents->render_states,
			SHADER_RANGE_HALO2_FIRST(variant->render_state_range) + index, struct shader_render_state_halo2);

		if (state)
		{
			if (shaders_halo2_debug() & 4)
				shaders_halo2_refused("pass %08lx variant %ld: state %d = %08lx", (unsigned long)pass->pass_tag, variant_index,
					(int)state->state, (unsigned long)state->value);
			D3DDevice_SetRenderStateNotInline((D3DRENDERSTATETYPE)state->state, state->value);
		}
	}

	memcpy(&program, variant->pixel_program, sizeof(program));
	parts = SHADER_RANGE_HALO2_COUNT(variant->combiner_part_range);
	if (parts)
		shaders_halo2_build_combiners(contents, variant, &program, part_first_stages);
	memset(constants, 0, sizeof(constants));
	for (index = 0; index < 8; index++)
	{
		slots[index].bitmap_tag = NONE;
		slots[index].frame = 0;
	}
	if (fixed)
	{
		/* K shader_state_load_bitmaps */
		for (index = 0; index < (long)SHADER_RANGE_HALO2_COUNT(fixed->texture_range); index++)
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
				/* (a program from parts: the part's own switch value, 0
				until the inputs are read, and its stages from its start) */
				struct shader_combiner_part_halo2 const *part = TAG_BLOCK_HALO2_GET(&contents->combiner_parts,
					SHADER_RANGE_HALO2_FIRST(variant->combiner_part_range) + (target->destination & 7),
					struct shader_combiner_part_halo2);

				if (!part || (part->switch_index != NONE && ((target->destination >> 3) & 7) != 0))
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
	for (index = 0; index < 16; index++)
	{
		if (constants_changed & (1UL << index))
			D3DDevice_SetVertexShaderConstant(VERTEX_CONSTANT_HALO2_SHADER_PASS + (int)index, constants[index], 1);
	}
	if (shaders_halo2_debug() & 2)
		shaders_halo2_flat_program(&program, 0xFFC08040UL);
	D3DDevice_SetPixelShaderProgram(&program);

	/* K shader_load_textures with shader_state_bind_textures */
	for (index = 0; index < 4; index++)
		D3DDevice_SetTexture((DWORD)index, NULL);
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
			else if (binding && (shaders_halo2_debug() & 8))
				shaders_halo2_refused("shader %08lx pass %08lx: stage %d engine texture %d", (unsigned long)shader_tag_index,
					(unsigned long)pass->pass_tag, (int)binding->stage, (int)binding->engine_texture);
			continue;
		}
		texture = bitmaps_halo2_texture(slots[binding->texture].bitmap_tag, slots[binding->texture].frame);
		if (shaders_halo2_debug() & 8)
			shaders_halo2_refused("shader %08lx pass %08lx: stage %d slot %d bitmap %08lx #%ld: %s (engine %d flags %d)",
				(unsigned long)shader_tag_index, (unsigned long)pass->pass_tag, (int)binding->stage, (int)binding->texture,
				(unsigned long)slots[binding->texture].bitmap_tag, slots[binding->texture].frame, texture ? "texture" : "none",
				(int)binding->engine_texture, (int)binding->flags);
		D3DDevice_SetTexture((DWORD)binding->stage, texture);
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
		D3DDevice_SetTextureStageState((DWORD)binding->stage, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
	}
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

void shaders_halo2_dispose(
	void)
{
	memset(&shaders_halo2_globals, 0, sizeof(shaders_halo2_globals));
}

#endif
