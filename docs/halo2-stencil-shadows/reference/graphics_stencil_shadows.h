/* Stencil shadows (HALO2_PORT_STENCIL_SHADOWS): what a draw asks of graphics_stencil_shadows.c. */

#ifndef GRAPHICS_STENCIL_SHADOWS_H
#define GRAPHICS_STENCIL_SHADOWS_H

struct port_vertex_out;

enum
{
	PORT_STENCIL_SHADOW_NONE,     /* a draw like any other */
	PORT_STENCIL_SHADOW_TAKEN,    /* not to be drawn: a caster, whose triangles are kept, or the map laid on the level */
	PORT_STENCIL_SHADOW_LIT,      /* a light's color: to be drawn outside the volume alone */
	PORT_STENCIL_SHADOW_SUNLESS   /* a surface in the shadow of the level: to be darkened by the sunlight painted on it */
};
/* order names the corners' vertices, one after another; NULL where they are the vertices as they come */
int port_stencil_shadow_draw(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order,
	unsigned count);
/* The stencil test of a light's color set (1), and the game's states put back (0) */
void port_stencil_shadow_test(int on);
/* The states and the pixel program of such a surface set (1), and the game's put back (0) */
void port_stencil_shadow_sunless(int on);
/* The white lamps of the level that light the surface at hand in the draw of its painted light (stencil_shadow_objects.cpp):
   the texture stage that reads that light, -1 for none; the texture there; and each lamp's place, one over its reach
   squared, its colour and one more */
struct port_wall_lamps
{
	int can, stage, count;       /* can: the shaders are those that do it */
	struct D3DBaseTexture *texture;
	float lamps[30][8];
};
extern struct port_wall_lamps port_wall_lamps;
int port_stencil_shadow_second(int on);
/* what of a piece of the level is drawn for the lamp at hand, 0 for nothing */
int port_stencil_shadow_some(D3DPRIMITIVETYPE *primitive, unsigned *count, uint16_t const **indices);
/* A light's last draw is made */
void port_stencil_shadow_light_end(void);

/* 1 where every light but a sphere is to cast shadows (stencil_shadows.cpp) */
int port_stencil_shadow_all_lights(void);
/* Triangles of a volume to be written for the graphics chip, by the threads that make the volumes: straight into the memory
   that the chip reads. RUN does COUNT of them. 0 where the caller has to do it itself. All of them are through after
   port_stencil_shadow_fills_wait, which comes before the chip is told to begin */
struct port_shadow_fill
{
	void (*run)(struct port_shadow_fill const *fill);
	struct port_vertex_out const *vertices;
	unsigned const (*places)[3];
	unsigned count;
	float *corners;
	int depth;
};
int port_stencil_shadow_fill(struct port_shadow_fill const *fill, size_t corner_floats);
void port_stencil_shadow_fills_wait(void);
/* whether a clear is one of the object shadow map, which stencil shadows leave alone */
int port_stencil_shadow_clears(void);

#endif
