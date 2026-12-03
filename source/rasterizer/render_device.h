/*
RENDER_DEVICE.H

The renderer's own interface (docs/renderer/DESIGN.md): what the game's
rasterizer (source/rasterizer/xbox) will draw through in place of the Xbox's
Direct3D 8, one calling file at a time. Each platform has one backend, chosen
when it is built, with no indirection at a call:

- With RD_BACKEND_HEADER defined (a console port's build.py, from its own
  repository), that header is included at the end of this one and defines
  every call below as a static inline function: the original Xbox's onto its
  real Direct3D 8, compiled away to the calls the game makes today.
- Without it, the calls are ordinary functions of the one backend the build
  links (the desktop's and Android's: bgfx).

A backend says which version of this interface it implements:

	_Static_assert(RD_INTERFACE_VERSION == 1, "render_device.h changed: see its history");

so a console repository that moves its copy of the game past a change fails
to build at that line. tools/test_render_device.py checks the layouts below
for a 32-bit big-endian and a 64-bit little-endian target, with a backend
of stubs.

Only plain C types cross this line, of fixed sizes, and no pointers in what
a backend may record and play later (rd_draw_record): handles are 32-bit
numbers, 0 for none. Data is handed over as the game laid it out (formats,
strides, byte order: a map's vertices little-endian as its cache file has
them, the processor's own otherwise); a backend reads it in place or copies
it as it likes.

Nothing calls this yet: the first calling files move onto it in their own
changes, each with the draw hash taken at this line the same before and
after.
*/

#ifndef RENDER_DEVICE_H
#define RENDER_DEVICE_H

#include <stddef.h>
#include <stdint.h>

#define RD_INTERFACE_VERSION 1

/* ---------- handles (0: none) */

typedef struct { uint32_t id; } rd_buffer;
typedef struct { uint32_t id; } rd_texture;
typedef struct { uint32_t id; } rd_target;
typedef struct { uint32_t id; } rd_program;
typedef struct { uint32_t id; } rd_pipeline;
/* a vertex layout: the elements of rd_layout_make, made once */
typedef struct { uint32_t id; } rd_layout;

/* ---------- buffers, by lifetime */

enum
{
	/* made once (a level's structure, a model's parts), uploaded once */
	_rd_buffer_static,
	/* the session's: written again each frame, as a ring (the game's
	dynamic vertex and index buffers); never cached nor watched */
	_rd_buffer_ring,
	NUMBER_OF_RD_BUFFER_KINDS
};

enum
{
	_rd_buffer_vertices,
	_rd_buffer_indices16,
	NUMBER_OF_RD_BUFFER_USES
};

/* a ring's space, written by the caller (data) and drawn from at
(buffer, offset) until the frame two on */
struct rd_ring_space
{
	void *data;
	rd_buffer buffer;
	uint32_t offset;
};

/* ---------- vertex formats (the game's own, as console_renderer.h has them) */

enum
{
	_rd_vertex_none,
	_rd_vertex_float1,
	_rd_vertex_float2,
	_rd_vertex_float3,
	_rd_vertex_float4,
	/* D3DCOLOR: B, G, R, A bytes */
	_rd_vertex_color,
	_rd_vertex_short2,
	_rd_vertex_short4,
	_rd_vertex_short2n,
	_rd_vertex_short4n,
	_rd_vertex_ubyte4n,
	/* the Xbox's 11:11:10 normal */
	_rd_vertex_normpacked3,
	NUMBER_OF_RD_VERTEX_FORMATS
};

#define RD_VERTEX_STREAMS 16
#define RD_VERTEX_REGISTERS 16

struct rd_vertex_element
{
	uint8_t reg, stream, format, little_endian;
	uint16_t offset, stride;
};

/* a stream for a draw: a buffer and where its first vertex is */
struct rd_stream
{
	rd_buffer buffer;
	uint32_t offset;
};

/* ---------- textures and targets */

enum
{
	_rd_texture_2d,
	_rd_texture_cube,
	_rd_texture_volume,
	NUMBER_OF_RD_TEXTURE_KINDS
};

enum
{
	/* 32-bit words, alpha in the top byte, in the processor's order */
	_rd_format_argb8,
	/* blocks as the content has them (content_bitmap_format.h) */
	_rd_format_dxt1,
	_rd_format_dxt3,
	_rd_format_dxt5,
	_rd_format_bc7,
	/* targets: the scene with room above white (display.hdr), and depth */
	_rd_format_rgba16f,
	_rd_format_depth24_stencil8,
	NUMBER_OF_RD_FORMATS
};

/* ---------- state */

/* compare functions, as Direct3D numbers them less one: never, less, equal,
less or equal, greater, not equal, greater or equal, always */
enum
{
	_rd_compare_never,
	_rd_compare_less,
	_rd_compare_equal,
	_rd_compare_less_equal,
	_rd_compare_greater,
	_rd_compare_not_equal,
	_rd_compare_greater_equal,
	_rd_compare_always,
	NUMBER_OF_RD_COMPARES
};

enum
{
	_rd_blend_zero,
	_rd_blend_one,
	_rd_blend_source_color,
	_rd_blend_inverse_source_color,
	_rd_blend_source_alpha,
	_rd_blend_inverse_source_alpha,
	_rd_blend_destination_alpha,
	_rd_blend_inverse_destination_alpha,
	_rd_blend_destination_color,
	_rd_blend_inverse_destination_color,
	_rd_blend_source_alpha_saturate,
	_rd_blend_constant_color,
	_rd_blend_inverse_constant_color,
	_rd_blend_constant_alpha,
	_rd_blend_inverse_constant_alpha,
	NUMBER_OF_RD_BLENDS
};

enum
{
	_rd_blend_add,
	_rd_blend_subtract,
	_rd_blend_reverse_subtract,
	_rd_blend_minimum,
	_rd_blend_maximum,
	NUMBER_OF_RD_BLEND_OPERATIONS
};

enum
{
	_rd_stencil_keep,
	_rd_stencil_zero,
	_rd_stencil_replace,
	_rd_stencil_increment_saturate,
	_rd_stencil_decrement_saturate,
	_rd_stencil_invert,
	_rd_stencil_increment,
	_rd_stencil_decrement,
	NUMBER_OF_RD_STENCIL_OPERATIONS
};

enum
{
	_rd_cull_none,
	_rd_cull_clockwise,
	_rd_cull_counterclockwise,
	NUMBER_OF_RD_CULLS
};

enum
{
	_rd_primitive_points,
	_rd_primitive_lines,
	_rd_primitive_line_strip,
	_rd_primitive_triangles,
	_rd_primitive_triangle_strip,
	_rd_primitive_triangle_fan,
	_rd_primitive_quads,
	NUMBER_OF_RD_PRIMITIVES
};

/* the color channels written: bits 1 red, 2 green, 4 blue, 8 alpha */
#define RD_WRITE_ALL 0xf

/* everything a pipeline is made of (what the setters below set, but for the
stencil reference, the blend constant and the depth bias, which go with
each draw), packed: equal keys are equal bytes, so a backend hashes and
compares them as bytes, and a warm-up list can name them. Build one from
rd_pipeline_key_clear, then set its fields */
struct rd_pipeline_key
{
	rd_program program;
	rd_layout layout;
	uint8_t primitive, cull, color_write, flags;
	/* color, then alpha */
	uint8_t blend_source, blend_destination, blend_operation, pad0;
	uint8_t alpha_source, alpha_destination, alpha_operation, pad1;
	uint8_t depth_compare, stencil_compare, stencil_read_mask, stencil_write_mask;
	/* front, then back: fail, depth fail, pass */
	uint8_t stencil_operations[6], pad2[2];
	/* the target's color and depth formats and samples (1: none) */
	uint8_t color_format, depth_format, samples, pad3;
};

enum
{
	_rd_pipeline_blend_bit = 1 << 0,
	_rd_pipeline_depth_test_bit = 1 << 1,
	_rd_pipeline_depth_write_bit = 1 << 2,
	_rd_pipeline_stencil_bit = 1 << 3,
	_rd_pipeline_two_sided_stencil_bit = 1 << 4,
	_rd_pipeline_wireframe_bit = 1 << 5,
};

static inline void rd_pipeline_key_clear(struct rd_pipeline_key *key)
{
	unsigned char *bytes = (unsigned char *)key;
	size_t index;

	for (index = 0; index < sizeof(*key); index++)
		bytes[index] = 0;
	key->color_write = RD_WRITE_ALL;
	key->samples = 1;
}

/* ---------- draw records

What a backend that builds pipelines (bgfx, and later Xenos, GX2, deko3d)
makes of the state the calls below set, at each draw: the pipeline (from its
key), and what goes with it. A backend that plays its draws later (the
Switch's, from one frame's list) records them so: no pointers, the
constants and indices in the frame's memory (rd_frame_alloc) by offset.
The original Xbox's backend has neither: its setters are the Direct3D 8
calls themselves */

#define RD_SAMPLERS 8

struct rd_sampler
{
	rd_texture texture;
	/* addressing u, v, w: 0 wrap, 1 mirror, 2 clamp, 3 border */
	uint8_t address[3];
	/* filters: 0 point, 1 linear, 2 anisotropic (minify only); mip: 0 none,
	1 point, 2 linear */
	uint8_t magnify, minify, mip, anisotropy, pad;
	uint32_t border;
	float lod_bias;
};

struct rd_draw_record
{
	rd_pipeline pipeline;
	uint32_t constants_offset, constants_count;
	uint32_t indices_offset, index_count;
	uint32_t first_vertex, vertex_count;
	uint32_t stencil_reference, blend_constant;
	float depth_bias, slope_bias;
	struct rd_stream streams[RD_VERTEX_STREAMS];
	struct rd_sampler samplers[RD_SAMPLERS];
	uint8_t stream_count, sampler_count, counted, pad;
};

/* ---------- the calls

State is set as the game sets it today, a part at a time, and holds until
it is set again; a draw draws with all of it. On a backend that builds
pipelines the setters only note what changed, and the draw looks its
pipeline up by key (made ahead of time where it can be: rd_pipeline_prepare).
On the original Xbox each setter is the Direct3D 8 call it stands for */

#ifdef RD_BACKEND_HEADER
#include RD_BACKEND_HEADER
#else

/* the frame: begun before its first pass, ended with the picture shown */
void rd_frame_begin(void);
void rd_frame_end(rd_target picture);

/* memory for this frame's draws, valid until the frame two on (immediate
draws' vertices, generated indices): NULL if the frame's is used up */
void *rd_frame_alloc(uint32_t bytes, uint32_t *offset);

/* resources */
rd_buffer rd_buffer_make(int kind, int use, uint32_t bytes, const void *data);
void rd_buffer_free(rd_buffer buffer);
/* a ring's next bytes for this frame */
int rd_ring_write(rd_buffer ring, uint32_t bytes, struct rd_ring_space *space);
rd_layout rd_layout_make(const struct rd_vertex_element *elements, uint32_t count);
rd_texture rd_texture_make(int kind, int format, uint32_t width, uint32_t height, uint32_t depth, uint32_t levels);
/* a level of a face (0 but for cube maps), packed rows */
void rd_texture_level(rd_texture texture, uint32_t face, uint32_t level, const void *data, uint32_t bytes);
void rd_texture_free(rd_texture texture);
rd_target rd_target_make(int format, uint32_t width, uint32_t height, uint32_t samples);
/* a color target's pixels as a texture, resolved first if they need it */
rd_texture rd_target_texture(rd_target target);
void rd_target_free(rd_target target);

/* a pass: the targets the draws that follow go to, their viewport, and what
of them is cleared first (flags 1 color, 2 depth, 4 stencil) */
void rd_pass_begin(rd_target color, rd_target depth, const uint16_t viewport[4], uint32_t clear_flags,
	uint32_t clear_color, float clear_depth, uint8_t clear_stencil);
void rd_pass_end(void);

/* state */
void rd_set_program(rd_program program);
void rd_set_layout(rd_layout layout);
void rd_set_blend(int enabled, int source, int destination, int operation);
void rd_set_alpha_blend(int source, int destination, int operation);
void rd_set_blend_constant(uint32_t argb);
void rd_set_color_write(uint32_t channels);
void rd_set_depth(int test, int write, int compare);
/* in the depth buffer's units of 2^-24, and per unit of slope */
void rd_set_depth_bias(float constant, float slope);
void rd_set_stencil(int enabled, int compare, uint32_t reference, uint32_t read_mask, uint32_t write_mask,
	int fail, int depth_fail, int pass);
void rd_set_cull(int cull);
void rd_set_sampler(uint32_t stage, const struct rd_sampler *sampler);
/* vectors of four floats from register first */
void rd_set_constants(uint32_t first, const float *vectors, uint32_t count);
void rd_set_streams(const struct rd_stream *streams, uint32_t count);
void rd_set_indices(rd_buffer buffer, uint32_t offset);

/* draws */
void rd_draw(int primitive, uint32_t first_vertex, uint32_t vertex_count);
void rd_draw_indexed(int primitive, uint32_t first_index, uint32_t index_count, uint32_t base_vertex);

/* a pipeline made now, unseen, if this backend makes them (the loading
screen's warm-up); nothing on one that doesn't */
void rd_pipeline_prepare(const struct rd_pipeline_key *key);

/* visibility tests: a test's draws are counted into its slot, read a frame
or more later, never waited for */
void rd_query_begin(uint32_t slot);
void rd_query_end(uint32_t slot);
/* nonzero, with the count of samples, once the slot's last test is known */
int rd_query_result(uint32_t slot, uint32_t *samples);

#endif

#endif
