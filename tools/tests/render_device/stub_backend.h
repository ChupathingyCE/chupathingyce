/*
STUB_BACKEND.H

A backend of stubs for render_device.h (tools/test_render_device.py): every
call, doing nothing. Included at the end of render_device.h as a console's
backend header is (-DRD_BACKEND_HEADER), its calls static inline; or built
as ordinary functions against render_device.h's declarations
(RD_STUB_FUNCTIONS), where a call whose form differs from its declaration
fails to compile.
*/

#ifndef RD_STUB_BACKEND_H
#define RD_STUB_BACKEND_H

_Static_assert(RD_INTERFACE_VERSION == 1, "render_device.h changed: see its history");

#ifdef RD_STUB_FUNCTIONS
#define RD_STUB
#else
#define RD_STUB static inline
#endif

RD_STUB void rd_frame_begin(void) {}
RD_STUB void rd_frame_end(rd_target picture) { (void)picture; }
RD_STUB void *rd_frame_alloc(uint32_t bytes, uint32_t *offset) { (void)bytes; *offset = 0; return NULL; }
RD_STUB rd_buffer rd_buffer_make(int kind, int use, uint32_t bytes, const void *data)
{ rd_buffer none = { 0 }; (void)kind; (void)use; (void)bytes; (void)data; return none; }
RD_STUB void rd_buffer_free(rd_buffer buffer) { (void)buffer; }
RD_STUB int rd_ring_write(rd_buffer ring, uint32_t bytes, struct rd_ring_space *space)
{ (void)ring; (void)bytes; (void)space; return 0; }
RD_STUB rd_layout rd_layout_make(const struct rd_vertex_element *elements, uint32_t count)
{ rd_layout none = { 0 }; (void)elements; (void)count; return none; }
RD_STUB rd_texture rd_texture_make(int kind, int format, uint32_t width, uint32_t height, uint32_t depth, uint32_t levels)
{ rd_texture none = { 0 }; (void)kind; (void)format; (void)width; (void)height; (void)depth; (void)levels; return none; }
RD_STUB void rd_texture_level(rd_texture texture, uint32_t face, uint32_t level, const void *data, uint32_t bytes)
{ (void)texture; (void)face; (void)level; (void)data; (void)bytes; }
RD_STUB void rd_texture_free(rd_texture texture) { (void)texture; }
RD_STUB rd_target rd_target_make(int format, uint32_t width, uint32_t height, uint32_t samples)
{ rd_target none = { 0 }; (void)format; (void)width; (void)height; (void)samples; return none; }
RD_STUB rd_texture rd_target_texture(rd_target target) { rd_texture none = { 0 }; (void)target; return none; }
RD_STUB void rd_target_free(rd_target target) { (void)target; }
RD_STUB void rd_pass_begin(rd_target color, rd_target depth, const uint16_t viewport[4], uint32_t clear_flags,
	uint32_t clear_color, float clear_depth, uint8_t clear_stencil)
{ (void)color; (void)depth; (void)viewport; (void)clear_flags; (void)clear_color; (void)clear_depth; (void)clear_stencil; }
RD_STUB void rd_pass_end(void) {}
RD_STUB void rd_set_program(rd_program program) { (void)program; }
RD_STUB void rd_set_layout(rd_layout layout) { (void)layout; }
RD_STUB void rd_set_blend(int enabled, int source, int destination, int operation)
{ (void)enabled; (void)source; (void)destination; (void)operation; }
RD_STUB void rd_set_alpha_blend(int source, int destination, int operation) { (void)source; (void)destination; (void)operation; }
RD_STUB void rd_set_blend_constant(uint32_t argb) { (void)argb; }
RD_STUB void rd_set_color_write(uint32_t channels) { (void)channels; }
RD_STUB void rd_set_depth(int test, int write, int compare) { (void)test; (void)write; (void)compare; }
RD_STUB void rd_set_depth_bias(float constant, float slope) { (void)constant; (void)slope; }
RD_STUB void rd_set_stencil(int enabled, int compare, uint32_t reference, uint32_t read_mask, uint32_t write_mask,
	int fail, int depth_fail, int pass)
{ (void)enabled; (void)compare; (void)reference; (void)read_mask; (void)write_mask; (void)fail; (void)depth_fail; (void)pass; }
RD_STUB void rd_set_cull(int cull) { (void)cull; }
RD_STUB void rd_set_sampler(uint32_t stage, const struct rd_sampler *sampler) { (void)stage; (void)sampler; }
RD_STUB void rd_set_constants(uint32_t first, const float *vectors, uint32_t count) { (void)first; (void)vectors; (void)count; }
RD_STUB void rd_set_streams(const struct rd_stream *streams, uint32_t count) { (void)streams; (void)count; }
RD_STUB void rd_set_indices(rd_buffer buffer, uint32_t offset) { (void)buffer; (void)offset; }
RD_STUB void rd_draw(int primitive, uint32_t first_vertex, uint32_t vertex_count)
{ (void)primitive; (void)first_vertex; (void)vertex_count; }
RD_STUB void rd_draw_indexed(int primitive, uint32_t first_index, uint32_t index_count, uint32_t base_vertex)
{ (void)primitive; (void)first_index; (void)index_count; (void)base_vertex; }
RD_STUB void rd_pipeline_prepare(const struct rd_pipeline_key *key) { (void)key; }
RD_STUB void rd_query_begin(uint32_t slot) { (void)slot; }
RD_STUB void rd_query_end(uint32_t slot) { (void)slot; }
RD_STUB int rd_query_result(uint32_t slot, uint32_t *samples) { (void)slot; (void)samples; return 0; }

#endif
