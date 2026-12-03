/*
RENDER_DEVICE_D3D8.C

The transitional backend's state (render_device_d3d8.h): one frame memory
ring and one layout table for every moved file, and the replay of a draw
from frame memory, one copy for them all.
*/

#include "cseries.h"
#include "rasterizer/render_device_d3d8.h"

struct rd_d3d8_state rd_d3d8;

void rd_d3d8_unsupported(const char *call)
{
	error(2, "render_device_d3d8.h: %s has no Direct3D 8 form yet", call);
}

/* The layouts ran out: every moved file's are made once, and
tools/test_render_device_calltrace.py checks that they fit between them,
so this is a new layout no one counted. Said once, and a halt where asserts
are built; without them, the draws with no layout are dropped */
static void rd_d3d8_no_layout(void)
{
	static int said;

	if (!said)
	{
		said = 1;
		error(2, "### ERROR render_device_d3d8: no layout: the backend's %d layouts of %d elements in all ran out",
			RD_D3D8_LAYOUTS, RD_D3D8_LAYOUT_ELEMENTS);
	}
	vassert(FALSE, "render_device_d3d8: no layout (RD_D3D8_LAYOUTS, RD_D3D8_LAYOUT_ELEMENTS)");
}

/* ---------- frame memory and layouts */

void *rd_d3d8_frame_alloc(uint32_t bytes, uint32_t *offset)
{
	if (bytes > RD_D3D8_FRAME_BYTES)
		return NULL;
	if (rd_d3d8.frame_used + bytes > RD_D3D8_FRAME_BYTES)
		rd_d3d8.frame_used = 0;
	*offset = rd_d3d8.frame_used;
	rd_d3d8.frame_used += (bytes + 15) & ~15u;
	return rd_d3d8.frame + *offset;
}

rd_layout rd_d3d8_layout_make(const struct rd_vertex_element *elements, uint32_t count)
{
	rd_layout layout = { 0 };

	if (rd_d3d8.layout_count >= RD_D3D8_LAYOUTS || count > RD_VERTEX_REGISTERS ||
		count > RD_D3D8_LAYOUT_ELEMENTS - rd_d3d8.element_count)
	{
		rd_d3d8_no_layout();
		return layout;
	}
	memcpy(rd_d3d8.elements + rd_d3d8.element_count, elements, count * sizeof(*elements));
	rd_d3d8.layout_first[rd_d3d8.layout_count] = (uint8_t)rd_d3d8.element_count;
	rd_d3d8.layout_counts[rd_d3d8.layout_count] = (uint8_t)count;
	rd_d3d8.element_count += count;
	layout.id = ++rd_d3d8.layout_count;
	return layout;
}

/* ---------- draws */

/* one element of a vertex as SetVertexData */
static void rd_d3d8_vertex_element(const struct rd_vertex_element *element, const unsigned char *vertex)
{
	float values[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	short shorts[2];
	DWORD color;

	switch (element->format)
	{
	case _rd_vertex_color:
		memcpy(&color, vertex + element->offset, sizeof(color));
		IDirect3DDevice8_SetVertexDataColor(global_d3d_device, element->reg, color);
		return;
	case _rd_vertex_float2:
		memcpy(values, vertex + element->offset, 2 * sizeof(float));
		IDirect3DDevice8_SetVertexData2f(global_d3d_device, element->reg, values[0], values[1]);
		return;
	case _rd_vertex_short2:
		memcpy(shorts, vertex + element->offset, sizeof(shorts));
		IDirect3DDevice8_SetVertexData2s(global_d3d_device, element->reg, shorts[0], shorts[1]);
		return;
	case _rd_vertex_float1:
	case _rd_vertex_float3:
	case _rd_vertex_float4:
		memcpy(values, vertex + element->offset, element->format * sizeof(float));
		IDirect3DDevice8_SetVertexData4f(global_d3d_device, element->reg, values[0], values[1], values[2], values[3]);
		return;
	default:
		rd_d3d8_unsupported("rd_draw (a vertex format)");
	}
}

/* the bytes of an element's value (the formats rd_d3d8_vertex_element takes) */
static uint32_t rd_d3d8_vertex_bytes(uint32_t format)
{
	return format == _rd_vertex_color || format == _rd_vertex_short2 ? 4 : format * (uint32_t)sizeof(float);
}

/* whether a vertex gives an element anew: always, but a held one (1.6)
only at the first vertex and where the byte after its value is nonzero */
static int rd_d3d8_vertex_gives(const struct rd_vertex_element *element, const unsigned char *vertex,
	int first)
{
	return first || !(element->flags & _rd_vertex_element_held_bit) ||
		vertex[element->offset + rd_d3d8_vertex_bytes(element->format)] != 0;
}

/* rd_draw's replay */
void rd_d3d8_replay(uint32_t primitive, uint32_t first_vertex, uint32_t vertex_count)
{
	const struct rd_vertex_element *elements;
	uint32_t count, vertex, index;

	if (rd_d3d8.stream.buffer.id != RD_FRAME_MEMORY)
	{
		rd_d3d8_unsupported("rd_draw (but from frame memory)");
		return;
	}
	if (!rd_d3d8.layout || rd_d3d8.layout > rd_d3d8.layout_count)
	{
		rd_d3d8_no_layout();
		return;
	}
	if (rd_d3d8.stream.offset > RD_D3D8_FRAME_BYTES || rd_d3d8.stream.stride * (first_vertex + vertex_count) >
		RD_D3D8_FRAME_BYTES - rd_d3d8.stream.offset)
	{
		rd_d3d8_unsupported("rd_draw (a stream past the frame memory)");
		return;
	}
	elements = rd_d3d8.elements + rd_d3d8.layout_first[rd_d3d8.layout - 1];
	count = rd_d3d8.layout_counts[rd_d3d8.layout - 1];
	IDirect3DDevice8_Begin(global_d3d_device, (D3DPRIMITIVETYPE)primitive);
	for (vertex = first_vertex; vertex < first_vertex + vertex_count; vertex++)
	{
		const unsigned char *data = rd_d3d8.frame + rd_d3d8.stream.offset + vertex * rd_d3d8.stream.stride;

		for (index = 0; index < count; index++)
		{
			if (elements[index].reg != 0 && rd_d3d8_vertex_gives(&elements[index], data, vertex == first_vertex))
				rd_d3d8_vertex_element(&elements[index], data);
		}
		for (index = 0; index < count; index++)
		{
			if (elements[index].reg == 0 && rd_d3d8_vertex_gives(&elements[index], data, vertex == first_vertex))
				rd_d3d8_vertex_element(&elements[index], data);
		}
	}
	IDirect3DDevice8_End(global_d3d_device);
}
