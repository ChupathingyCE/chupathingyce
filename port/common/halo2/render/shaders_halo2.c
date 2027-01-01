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
} shaders_halo2_globals;

/* ---------- private code */

/* (ours) the first few draws refused, and why, in the log */
static void shaders_halo2_refused(
	char const *format,
	...)
{
	static long said;
	char line[256];
	va_list arguments;

	if (said >= 8)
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

void shaders_halo2_dispose(
	void)
{
	memset(&shaders_halo2_globals, 0, sizeof(shaders_halo2_globals));
}

#endif
