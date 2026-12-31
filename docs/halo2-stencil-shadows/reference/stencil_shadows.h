/* Stencil shadows (HALO2_PORT_STENCIL_SHADOWS): what stencil_shadows.cpp, on the game's side, asks of
   graphics_stencil_shadows.c. */

#ifndef PORT_STENCIL_SHADOWS_H
#define PORT_STENCIL_SHADOWS_H

/* The casters are drawn. 1 where their volume is to stand for the soft shadow, -1 where they have none and no shadow
   either, 0 without the stencil shadows. The first call tells where the game keeps
   the mode it draws in and the flags of its view, which every draw is asked by later */
extern "C" int __cdecl port_stencil_shadow_ready(long const *mode, dword const *view_flags);
/* Where the game keeps those two, for the shadows of lights */
extern "C" void __cdecl port_stencil_shadow_watch(long const *mode, dword const *view_flags);
/* The volume into the stencil of the main target, where it stays; the end of the object's shadow */
extern "C" void __cdecl port_stencil_shadow_count(void);
extern "C" void __cdecl port_stencil_shadow_end(void);
/* The shadows of a view's objects begin, and the next of them, with the strength of its light and 0 where the object is
   not in the picture but only its shadow. They are kept for the lights that shine all round */
extern "C" void __cdecl port_stencil_shadow_objects(void);
extern "C" void __cdecl port_stencil_shadow_object(long object, float strength, int seen, int kind);
/* its kind: the leaves of scenery cast nothing. What is no character has hard edges: its sides away from the light are dark
   by the game's own shading, and its own shadow does not darken them once more */
enum { k_stencil_object_is_scenery = 1, k_stencil_object_keeps_dark_side = 2, k_stencil_object_in_cutscene = 4, k_stencil_object_is_vehicle = 8, k_stencil_object_flies = 16, k_stencil_object_in_hands = 32 };
/* Where the light at hand is, once its constants are set. Then how far the shadow of its object goes before the level stops
   it: the middle of the object, the two ways across the light, how far the K_SHADOW_GROUND_SIDE squared places reach to
   each side, and at each how far past the middle the level is, along the light */
enum { k_shadow_ground_side = 4, k_shadow_ground_places = k_shadow_ground_side * k_shadow_ground_side };
extern "C" int __cdecl port_stencil_shadow_light_place(float *at);
/* The part that casts next is cut out of its triangles by its texture: needles, leaves, a grate */
extern "C" void __cdecl port_stencil_shadow_part(long cut_out, unsigned int object);
/* The piece of the level that is drawn next, by any name that stays the same; 0 for what is no part of it or moves */
extern "C" void __cdecl port_stencil_shadow_piece(unsigned int piece);
extern "C" void __cdecl port_stencil_shadow_ground(float const *middle, float const *forward, float const *right,
	float const *up, float reach, float const *depths, float thin);
/* The next light shines all round. The object it hangs on casts no shadow from it, nor does the topmost one that carries it
   if it is the body that the player looks out of (NONE: there is none). in_the_open is 0 for a light inside a wall */
extern "C" void __cdecl port_stencil_shadow_round(float const *at, float radius, long carrier, long carriers_top, int in_the_open);
/* ...and an object that this light leaves out */
extern "C" void __cdecl port_stencil_shadow_round_without(long object);
/* 1 where the surfaces of this part of the level are not there yet. Then each of them follows, with its corners in order
   round it and the way into the open, and the end */
extern "C" int __cdecl port_stencil_shadow_level(long key);
extern "C" void __cdecl port_stencil_shadow_level_surface(void const *points, int count, float const *normal, int both_sides);
extern "C" void __cdecl port_stencil_shadow_level_end(void);
/* The posts of a part of the level: lamps, poles, signs. They are given once, each with its surfaces after it, and cast by
   their number: the light, the way it goes, and the ground as above */
/* The picture so far, before the lights that move, times LEFT: once, as the shadows of the objects end */
extern "C" void __cdecl port_stencil_shadow_room(float left);
extern "C" void __cdecl port_stencil_shadow_objects_end(void);
extern "C" void __cdecl port_stencil_shadow_posts(void);
extern "C" void __cdecl port_stencil_shadow_post(void);
extern "C" void __cdecl port_stencil_shadow_post_surface(void const *points, int count, float const *normal);
extern "C" int __cdecl port_stencil_shadow_post_cast(int post, float const *light, float strength);
/* 1 around the shadows that a cutscene asks for of a marked part, a face say (light_render_marked_object_shadows): they
   are the game's own, in the map */
extern "C" void __cdecl port_stencil_shadow_marked(int on);
/* 1 where every light but a sphere is to cast shadows */
extern "C" int __cdecl port_stencil_shadow_all_lights(void);

/* the level's own lamps (stencil_shadows.cpp), which burn by level_lamps_gather */
enum { k_level_lamps = 1536, k_level_lamp_views = 4 };
struct s_level_lamp
{
	point3f place;
	vector3f normal;
	real colour[3], area, most;      /* most: no larger than this, 0 for any size */
	long shader, cluster;
	real burns[k_level_lamp_views];  /* how much of it, 0 to 1 */
	byte open[k_level_lamp_views];   /* which places in its light the eye had a line to, when each was last looked at */
};
extern s_level_lamp g_level_lamps[k_level_lamps];
extern long g_level_lamp_count, g_level_lamps_fixed;   /* after the fixed ones come the doors', which go by objects */
real level_panel_light(long tag_index, real colour[3]);
long level_lamp_tag();
bool level_lamp_lights(long light_index, long object_index);    /* the lamp is one of the few that give the object most */
extern long g_stencil_casters[48], g_stencil_caster_count;     /* the objects that cast in this view */

#endif
