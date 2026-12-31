/* Stencil shadows (HALO2_PORT_STENCIL_SHADOWS=1): shadows with sharp edges at any size of the picture, on the level and on
   characters alike.

   The console draws an object, as its light sees it, into a map of 128 x 128 pixels, blurs the map and lays it on the
   level. Here the same triangles make a volume instead: the space that the object keeps the light from. The method is
   the well-known one of shadow volumes, counted where the depth test fails (ideas from id Software's released source of
   Doom 3, GPL-3.0; the code here is the port's own):

   - port_stencil_shadow_draw keeps the casters' triangles. The vertex program has already bent them to the object's pose,
     and the light's rows in its constants lead from their places in the map back to the world.
   - port_stencil_shadow_count makes the volume and draws it into the stencil. Its near end is the triangles that face the
     light, its far end the same moved away from the light, and its sides hang from the edges where the lit part ends. An
     edge that two of the triangles go along in opposite ways is inside. Every other gets a side, as often as it is left
     over. So the volume is closed whatever the model is like: with holes, loose sheets or parts that only touch.
     The triangles that face the light make it, and it begins a little behind them. A character has few triangles and is
     shaded as if it were round, so the outline that they show the light is bent into a curve (port_shadow_curve): the
     shadow of a helmet on a face has no steps then.
     Behind each pixel of the picture the faces turned one way add one and those turned the other way take one away. What
     lies outside comes back to where it was.
   - The volumes of all objects stay in the stencil until the first draw that is not an object's shadow. Then
     port_shadow_darken makes everything in them darker, once, however many there are. Shadows of different strength come
     strongest first, and a bit of the stencil marks what is dark. The game's own laying of its map on the level is left
     out.
   - A shadow that begins on the object itself would show the triangles of the model along its edge. So the lit side grows
     dark before it, by the angle at which the light meets it (port_shadow_soften).

   A light with a shadow map of its own (port_shadow_light_draw) is kept out of its volume, and nothing else is darkened.
   A light that shines all round has no map, and on the console no shadow. It gets one from the objects whose own shadows
   were drawn before, which are kept in the world's places for that (port_shadow_round), and from the level itself, whose
   collision mesh the game hands over once for each part of a level (port_shadow_level_cast). Sunlight and the light of fixed
   lamps are baked into the level with their shadows, so nothing of that is done twice. */

#include <fenv.h>
#include <math.h>
#include <pthread.h>
#ifdef __APPLE__
#include <sys/mman.h>
#endif
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "graphics_core.h"
#include "graphics_vertex.h"
#include "graphics_target.h"
#include "graphics_target_internal.h"
#include "graphics_vulkan.h"
#include "graphics_plan.h"
#include "graphics_stencil_shadows.h"

int port_stencil_shadow_ready(int32_t const *mode, uint32_t const *view_flags);
void port_stencil_shadow_marked(int on);
int port_stencil_shadow_clears(void);
void port_stencil_shadow_count(void);
void port_stencil_shadow_end(void);
void port_stencil_shadow_objects_end(void);
void port_stencil_shadow_room(float left);
void port_stencil_shadow_watch(int32_t const *mode, uint32_t const *view_flags);
void port_stencil_shadow_objects(void);
void port_stencil_shadow_object(int32_t object, float strength, int seen, int kind);
void port_stencil_shadow_round(float const at[3], float radius, int32_t carrier, int32_t carriers_top, int in_the_open);
void port_stencil_shadow_round_without(int32_t object);
int port_stencil_shadow_level(int32_t key);
void port_stencil_shadow_level_surface(float const (*points)[3], int count, float const normal[3], int both_sides);
void port_stencil_shadow_level_end(void);

/* the game's: e_render_mode and the flags of its view (render_modes.h, render_view_storage.h) */
enum { PORT_MODE_CASTERS = 10, PORT_MODE_RECEIVERS = 11, PORT_MODE_LIGHT_COLOR = 12, PORT_MODE_LIGHT_SECOND_COLOR = 13,
	PORT_VIEW_ALL_ROUND = 1 << 0, PORT_VIEW_CASTS_SHADOW = 1 << 2, PORT_VIEW_OBJECT_SHADOW = 1 << 4,
	PORT_VIEW_FULL_MAP = 1 << 5 };
/* the rows of the vertex constants, from the first of all (vertex_inputs.h, render_pass_states.h) */
enum { PORT_ROW_PROJECTION = 0, PORT_ROW_WINDOW = 8, PORT_ROW_LIGHT = 31, PORT_ROW_LIGHT_DEPTH = 35, PORT_ROW_MAP_SIZE = 42,
	PORT_ROW_FADE = 45 };
/* How far a shadow reaches past the object, in the world's units (ten feet): enough for something twenty feet high with the
   light thirty degrees over the ground. The game's own is gone after a third of a unit */
#define PORT_SHADOW_LENGTH 4.0f
#define PORT_HANDS_LENGTH 1.0f            /* the gun's on the hands */
/* What a shadow leaves of the colors, of 255 */
#define PORT_SHADOW_LEFT 8
/* ...and on a character, whose face and armor are to be seen all the same */
#define PORT_SHADOW_LEFT_OWN 52
/* An object's shadow is as strong as stencil_shadow_objects.cpp says. Shadows of one step are darkened together */
enum { PORT_SHADOW_STEPS = 16, PORT_SHADOW_IS_DARK = 0x80, PORT_SHADOW_IS_OWN = 0x40,
	PORT_SHADOW_COUNT_BITS = 0x3f };
/* A light's shadow reaches a little past the end of its light. Its near end lies this far behind the lit surfaces, in the
   world's units (a third of an inch), or they would lie in their own shadow. Further behind, a helmet's shadow would begin
   in the middle of a face, and with steps. The second is for the level's thin sheets */
#define PORT_LIGHT_END 1.25f
#define PORT_LIGHT_BEHIND 0.003f
#define PORT_SHEET_BEHIND 0.012f
/* An edge of the outline is bent when the normals at its ends have more than this for the cosine between them, as on
   something round and not on a box, and when it is longer than the second. It is bent into this many pieces */
#define PORT_CURVE_ROUND 0.5f
#define PORT_CURVE_LEAST 0.003f
enum { PORT_CURVE_PIECES = 6 };

/* values of the device's states that nothing else here has a name for */
enum { PORT_CULL_CLOCKWISE = 0x900, PORT_CULL_ANTICLOCKWISE = 0x901, PORT_STENCIL_ZERO = 0,
	PORT_COMPARE_LESS = 0x201, PORT_BLEND_SOURCE_COLOR = 0x300, PORT_STENCIL_UP = 0x8507, PORT_STENCIL_DOWN = 0x8508 };

/* Where a caster turns away from the light its own shadow begins, along the edges of its triangles. Before it the lit side
   grows dark by the angle to the light (its cosine): from none at the first to the whole shadow at the second */
#define PORT_SOFT_NONE 0.36f
#define PORT_SOFT_FULL 0.06f

struct port_shadow_corner
{
	float key[3];                 /* its place in the map and its distance, as the program gave them */
	float at[3];                  /* in the world */
	float normal[3];              /* of all triangles around it, as large as they are */
	float spread;                 /* how large they are together: near the normal's length where they lie almost flat */
	float behind;                 /* how far behind it the volume begins, in the world's units */
	uint32_t number;              /* its place among the volume's corners plus one: 0 for one of dark triangles alone */
	uint32_t sheer;               /* of a cut-out texture, which has holes (port_shadow_texture_holes) */
	uint32_t next;
};
struct port_shadow_edge
{
	uint32_t from, to;            /* from is the lower number */
	int times;                    /* along it less against it */
	uint32_t next;
};
enum { PORT_SPLIT_SLOTS = 1 << 11, PORT_SHADOW_SLOTS = 1 << 14, PORT_SHADOW_SPARE = 16384, PORT_GROUND_SIDE = 4, PORT_ROWS_KEPT = 12 };

struct port_shadow_work
{
	struct port_shadow_corner *corners;
	struct port_shadow_edge *edges;
	uint32_t *triangles;          /* three corners each, all turned the same way to the light */
	unsigned corner_count, corner_room, edge_count, edge_room, triangle_count, triangle_room;
	unsigned level_corners;       /* the corners from this one on are the level's */
	uint32_t corner_slots[PORT_SHADOW_SLOTS], edge_slots[PORT_SHADOW_SLOTS];     /* number plus one */
	int lost;                     /* no memory: the soft shadow then */
	float light[3], rows[3][3], inverse[3][3], far_end, base;
	struct port_vertex_out *vertices;
	unsigned *order;
	unsigned char *marks;         /* each vertex's: the sides of the window it lies past, PORT_PAST_... */
	unsigned vertex_count, vertex_room, order_count, order_room, mark_room;
	unsigned *cut[2];             /* by the side they show: what is left of the triangles that reach too far (port_shadow_cut) */
	unsigned cut_count[2], cut_room[2];
	uint32_t *dark_triangles;     /* those that face away from the light */
	unsigned dark_count, dark_room;
	uint32_t *kept_triangles;     /* all of them, for the round lights (kept) */
	unsigned kept_count, kept_room;
	uint32_t *flat_triangles;     /* the object's own that face the light, while `triangles` are cut along the turn (port_shadow_smooth) */
	unsigned flat_count, flat_room;
	float *turn;                  /* each corner's cosine to the light */
	struct port_shadow_split { uint32_t low, high, corner, next; } *splits;
	unsigned turn_room, split_count, split_room;
	uint32_t split_slots[PORT_SPLIT_SLOTS];
	struct port_vertex_out *soft; /* its triangles that turn away from the light (port_shadow_soften) */
	unsigned *soft_order;
	unsigned soft_count, soft_room, soft_order_count, soft_order_room, lit_count;
	unsigned *skin;               /* all triangles of a character, by the corners in `soft` (port_shadow_own_mark) */
	unsigned skin_count, skin_room;
	float unit;                   /* a unit of the world in key[2] */
	int step;                     /* how strong the shadow of the object at hand is */
	int unseen;                   /* the object at hand is not in the picture: the body of the player who looks out of it */
	int scenery;                  /* the object at hand is a piece of scenery: its leaves cast nothing */
	int keeps_dark_side;          /* the sides of the object at hand that face away are dark enough (stencil_shadows.h) */
	unsigned own_vertices;        /* the vertices of the volume at hand without those that cuts have made */
	int outside;                  /* the eye is outside the volume at hand (port_shadow_eye_outside) */
	int close_up;                 /* the eye is in the character at hand (port_shadow_eye_within) */
	int in_cutscene;              /* a cutscene plays */
	float own_left;               /* what the shade leaves of its light (0: PORT_SHADOW_LEFT_OWN) */
	int body;                     /* a character in weak light: its object, for port_shadow_covered_look; else -1 */
	int vehicle;                  /* the object at hand is a vehicle */
	int flies;
	int in_hands;                 /* the gun and the hands in first person */
	int taking_sheer;             /* the triangles being kept are of a cut-out texture */
	int cut_out;                  /* the part that casts has a shape in its texture alone (port_stencil_shadow_part) */
	int whole;                    /* the light at hand has a map of its own (port_shadow_light) */
	/* How far the level lets the shadow of the object at hand go (stencil_shadows.h) */
	struct { int known; float middle[3], forward[3], right[3], up[3], reach, depths[PORT_GROUND_SIDE * PORT_GROUND_SIDE];
		int even; float across[3], across_at, past; } ground;     /* even: it ends on the plane across . (point - light) = across_at */
	/* what the volume needs of the device, as it was when its object was drawn */
	float constants[PORT_ROWS_KEPT][4];
	D3DVIEWPORT8 window;
	float guard;
	float part_low[2], part_high[2];     /* the part of the window that it touches */
	unsigned counts[2];           /* the corners in the two lists of port_shadow_sides */
	fenv_t rounding;
	int made, done;               /* the volume is there; the work on it is over (port_shadow_works) */
};

/* The volume at hand. Each thread has its own (port_shadow_works) */
static struct port_shadow_work port_shadow_first;
static _Thread_local struct port_shadow_work *port_shadow_at = &port_shadow_first;
#define shadow (*port_shadow_at)

/* what the game's drawing keeps from one volume to the next */
static struct
{
	int counted, drawing;
	int light_state;              /* what is done of a light's shadow: PORT_LIGHT_... */
	struct D3DSurface *light_target, *light_depth, *wait_target;
	int waiting_step;             /* how strong the shadows are that wait */
	struct { float low[2], high[2]; } step_part, all_part, light_part;     /* the parts of the window that those volumes touch, and the light's at hand */
	int waiting;                  /* volumes of objects are in the stencil or on their way, and what lies in them is not dark yet */
	struct port_vertex_out *soft; /* the triangles that turn away from the light, of all objects until port_shadow_darken */
	unsigned *soft_order;
	unsigned soft_count, soft_room, soft_order_count, soft_order_room;
	struct port_vertex_out *own;  /* the triangles that no shadow darkens (port_shadow_own_mark) */
	unsigned *own_order;
	unsigned *skin;               /* the surfaces of characters, by the corners in `soft`, which are not marked yet */
	unsigned skin_count, skin_room;
	unsigned own_count, own_room, own_order_count, own_order_room;
	struct { float low[2], high[2]; } own_part;
} passing;

/* The objects of this picture that cast shadows, for the lights that shine all round */
enum { PORT_KEPT_OBJECTS = 128, PORT_KEPT_BOTH_SIDES = 1u << 31 };
static struct
{
	float (*corners)[6];          /* in the world, and their normals */
	uint32_t *triangles;          /* three corners each, turned so that the normal leads out. The first may have the mark of a
	                                 triangle that is seen from both sides */
	unsigned corner_room, triangle_room;
	struct { int32_t object; int unseen; unsigned corner_count, triangle_count; float middle[3], radius; } objects[PORT_KEPT_OBJECTS];
	unsigned object_count;        /* (each has its corners and triangles from the end of the one before) */
	int32_t object;               /* the one at hand */
} kept;
/* The light at hand that shines all round, and the objects it hangs on, which cast no shadow from it: the first, and the
   topmost if it is the body of the player who looks out of it */
enum { PORT_ROUND_WITHOUT = 48 };
struct port_round_light { float at[3], radius; int32_t carriers[2]; int in_the_open; unsigned without_count; int32_t without[PORT_ROUND_WITHOUT]; };
static struct port_round_light port_shadow_round_light;
static _Thread_local struct port_round_light const *port_round_at = &port_shadow_round_light;     /* the one whose volume is made */
/* A part of an object this near to such a light, in the world's units, is taken for its lamp and casts no shadow. A light
   that reaches less far than the second has none at all */
#define PORT_ROUND_LAMP 0.15f
#define PORT_ROUND_LEAST 0.3f

/* The level's surfaces, in the world, for the same lights. They are sorted along a curve that keeps neighbours together, and
   every PORT_LEVEL_LEAF of them have a box. The boxes make a tree: number n holds 2 n and 2 n + 1 */
enum { PORT_LEVEL_LEAF = 8, PORT_LEVEL_POINTS = 8, PORT_LEVEL_SLOTS = 1 << 16, PORT_LEVEL_MOST = 6000 };
struct port_level_surface
{
	uint32_t corner[PORT_LEVEL_POINTS];  /* turned so that the normal leads into the open */
	float normal[3], distance;
	uint32_t order;
	unsigned char count, both_sides, sun;    /* sun: its open side lies under the sky */
};
static struct
{
	struct port_level_surface *surfaces;
	float (*corners)[3];
	uint32_t *next, *named;              /* a corner's next in its slot; its number in the volume at hand */
	uint32_t *slots;
	struct { float low[3], high[3]; } *boxes;
	unsigned count, room, corner_count, corner_room, next_room, named_room, leaves, box_room;
	int32_t key;                         /* the part of the level that these are */
	int whole;
} port_level;
/* The far end of the level's part of a volume, as many times as far as the near one: a large surface close to the light needs
   it, for the shadow must still be there at the edge of the light. (A light reaches a few units) */
#define PORT_LEVEL_FAR 200.0f
/* The near end lies this far before the back of a wall, inside it, or a line of light would run along every corner behind it */
#define PORT_LEVEL_BEFORE 0.02f

enum { PORT_LIGHT_NONE, PORT_LIGHT_TAKING, PORT_LIGHT_COUNTED, PORT_LIGHT_LEFT };      /* LEFT: its map is drawn, as ever */

static int32_t const *port_shadow_mode;
static uint32_t const *port_shadow_view;

/* The level is drawn once more for the shadow of its sun (port_sun_darken) */
static int port_sunless_on;
static int port_shadow_marked;      /* the game draws a cutscene's own shadow of a marked part */

void port_stencil_shadow_marked(int on)
{
	port_shadow_marked = on;
}

static int port_stencil_shadows_on(void)
{
	static int on = -1;
	if (on < 0)
	{
		char const *v = getenv("HALO2_PORT_STENCIL_SHADOWS");
		on = v && atoi(v) != 0;
	}
	return on && port_vulkan_on();
}

/* Memory for the volumes. On a Mac the program's own heap is small, as the game wants it below 4 GB, and each thread has
   volumes of its own: they come straight from the system there, where there is no end of it */
#ifdef __APPLE__
static void *port_shadow_memory(void *old, size_t had, size_t size)
{
	void *const made = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
	if (made == MAP_FAILED)
		return NULL;
	if (old)
	{
		memcpy(made, old, had);
		munmap(old, had);
	}
	return made;
}
#else
static void *port_shadow_memory(void *old, size_t had, size_t size)
{
	void *const made = realloc(old, size);
	if (made && !old)
		memset(made, 0, size);
	(void)had;
	return made;
}
#endif

static int port_shadow_room(void **list, unsigned *room, unsigned count, size_t each)
{
	unsigned more = *room ? *room : 4096;
	void *made;
	if (count <= *room)
		return 1;
	while (more < count)
		more *= 2;
	if (!(made = port_shadow_memory(*list, *room * each, more * each)))
	{
		shadow.lost = 1;
		return 0;
	}
	*list = made;
	*room = more;
	return 1;
}

static void port_shadow_empty(void)
{
	shadow.corner_count = shadow.edge_count = shadow.triangle_count = shadow.dark_count = shadow.lit_count = shadow.kept_count = 0;
	shadow.flat_count = 0;
	memset(shadow.corner_slots, 0, sizeof(shadow.corner_slots));
	memset(shadow.edge_slots, 0, sizeof(shadow.edge_slots));
	shadow.level_corners = UINT32_MAX;
	shadow.lost = 0;
}

static float port_shadow_dot(float const a[3], float const b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* The light of the casters to come: its place, and the way from the map back to the world. The vertex program gives a
   point p at -size * (row 2 . (p - light)) / w and -size * (row 3 . (p - light)) / w, where w is its distance on the
   fade's row, from the light on. 0 where the rows lead nowhere */
static int port_shadow_light(int whole)
{
	float const (*c)[4] = (float const (*)[4])port_graphics.vertex_constants;
	float (*const m)[3] = shadow.rows, (*const n)[3] = shadow.inverse, over;
	int i, k;
	shadow.whole = whole;
	memcpy(shadow.light, c[PORT_ROW_LIGHT], sizeof(shadow.light));
	memcpy(m[0], c[PORT_ROW_LIGHT + 2], sizeof(m[0]));
	memcpy(m[1], c[PORT_ROW_LIGHT + 3], sizeof(m[1]));
	for (i = 0; i < 3; i++)
		m[2][i] = whole ? -c[PORT_ROW_LIGHT_DEPTH][i] : c[PORT_ROW_FADE][i];
	for (i = 0; i < 3; i++)
		for (k = 0; k < 3; k++)
			n[k][i] = m[(i + 1) % 3][(k + 1) % 3] * m[(i + 2) % 3][(k + 2) % 3] -
				m[(i + 1) % 3][(k + 2) % 3] * m[(i + 2) % 3][(k + 1) % 3];
	over = m[0][0] * n[0][0] + m[0][1] * n[1][0] + m[0][2] * n[2][0];
	if (!isfinite(over) || over == 0.0f || !(c[PORT_ROW_MAP_SIZE][0] > 0.0f) || !(c[PORT_ROW_MAP_SIZE][1] > 0.0f))
		return 0;
	for (i = 0; i < 3; i++)
		for (k = 0; k < 3; k++)
			n[k][i] /= over;
	shadow.unit = sqrtf(port_shadow_dot(m[2], m[2]));
	if (whole)
	{
		/* w is 1 where the light ends. (A parallel light has no place that its shadows go out from) */
		shadow.base = 0.0f;
		shadow.far_end = PORT_LIGHT_END;
		return c[PORT_ROW_LIGHT][3] == 1.0f;
	}
	/* w at the light is 0, and 1 on the fade's row is this far on */
	shadow.base = port_shadow_dot(m[2], shadow.light) + c[PORT_ROW_FADE][3];
	shadow.far_end = (shadow.in_hands ? PORT_HANDS_LENGTH : PORT_SHADOW_LENGTH) * sqrtf(port_shadow_dot(m[2], m[2])) - shadow.base;
	return shadow.far_end > 0.0f;
}

static uint32_t port_shadow_corner_of(struct port_vertex_out const *v)
{
	float const (*c)[4] = (float const (*)[4])port_graphics.vertex_constants;
	float const key[3] = { v->x, v->y, v->w };
	uint32_t bits[3], slot, i;
	struct port_shadow_corner *corner;
	float along[3];
	memcpy(bits, key, sizeof(bits));
	slot = ((bits[0] * 0x9e3779b1u) ^ (bits[1] * 0x85ebca77u) ^ (bits[2] * 0xc2b2ae3du)) >> 18;
	for (i = shadow.corner_slots[slot]; i; i = shadow.corners[i - 1].next)
		if (!memcmp(shadow.corners[i - 1].key, key, sizeof(key)))
			return i - 1;
	if (!port_shadow_room((void **)&shadow.corners, &shadow.corner_room, shadow.corner_count + 1, sizeof(*corner)))
		return 0;
	corner = &shadow.corners[shadow.corner_count];
	memcpy(corner->key, key, sizeof(key));
	along[0] = -v->x * v->w / c[PORT_ROW_MAP_SIZE][0];
	along[1] = -v->y * v->w / c[PORT_ROW_MAP_SIZE][1];
	along[2] = v->w;
	for (i = 0; i < 3; i++)
		corner->at[i] = shadow.light[i] + port_shadow_dot(shadow.inverse[i], along);
	memset(corner->normal, 0, sizeof(corner->normal));
	corner->spread = 0.0f;
	corner->behind = PORT_LIGHT_BEHIND;
	corner->number = corner->sheer = 0;
	corner->next = shadow.corner_slots[slot];
	return (shadow.corner_slots[slot] = ++shadow.corner_count) - 1;
}

/* The same for the draw's vertex number AT: a draw names a vertex about six times, and its place is looked for once */
static struct { uint32_t draw, corner; } *port_shadow_named;
static unsigned port_shadow_named_room;
static uint32_t port_shadow_draw_number;
static uint32_t port_shadow_corner_named(struct port_vertex_out const *vertices, unsigned at)
{
	unsigned const before = port_shadow_named_room;
	if (at >= before)
	{
		if (!port_shadow_room((void **)&port_shadow_named, &port_shadow_named_room, at + 1, sizeof(*port_shadow_named)))
			return 0;
		memset(port_shadow_named + before, 0, (port_shadow_named_room - before) * sizeof(*port_shadow_named));
	}
	if (port_shadow_named[at].draw != port_shadow_draw_number)
	{
		port_shadow_named[at].corner = port_shadow_corner_of(&vertices[at]);
		port_shadow_named[at].draw = port_shadow_draw_number;
	}
	if (shadow.taking_sheer)
		shadow.corners[port_shadow_named[at].corner].sheer = 1;
	return port_shadow_named[at].corner;
}

static void port_shadow_edge_add(uint32_t from, uint32_t to)
{
	int const way = from < to ? 1 : -1;
	uint32_t const low = from < to ? from : to, high = from < to ? to : from;
	uint32_t const slot = ((low * 0x9e3779b1u) ^ (high * 0x85ebca77u)) >> 18;
	uint32_t i;
	struct port_shadow_edge *edge;
	for (i = shadow.edge_slots[slot]; i; i = shadow.edges[i - 1].next)
		if (shadow.edges[i - 1].from == low && shadow.edges[i - 1].to == high)
		{
			shadow.edges[i - 1].times += way;
			return;
		}
	if (!port_shadow_room((void **)&shadow.edges, &shadow.edge_room, shadow.edge_count + 1, sizeof(*edge)))
		return;
	edge = &shadow.edges[shadow.edge_count];
	edge->from = low;
	edge->to = high;
	edge->times = way;
	edge->next = shadow.edge_slots[slot];
	shadow.edge_slots[slot] = ++shadow.edge_count;
}

/* A triangle's part in the normals of its corners: towards the light if it is LIT, else away from it. And the triangle
   kept for the round lights */
static void port_shadow_normal(uint32_t const corner[3], int lit, int both_sides)
{
	float const *const a = shadow.corners[corner[0]].at, *const b = shadow.corners[corner[1]].at,
		*const c = shadow.corners[corner[2]].at;
	float normal[3], to_light = 0.0f;
	int i, k;
	for (i = 0; i < 3; i++)
	{
		int const j = (i + 1) % 3, l = (i + 2) % 3;
		normal[i] = (b[j] - a[j]) * (c[l] - a[l]) - (b[l] - a[l]) * (c[j] - a[j]);
		to_light += normal[i] * (shadow.light[i] - a[i]);
	}
	for (k = 0; k < 3; k++)
		shadow.corners[corner[k]].spread += sqrtf(port_shadow_dot(normal, normal));
	for (k = 0; k < 3; k++)
		for (i = 0; i < 3; i++)
			shadow.corners[corner[k]].normal[i] += (to_light > 0.0f) == lit ? normal[i] : -normal[i];
	if (!shadow.whole && port_shadow_room((void **)&shadow.kept_triangles, &shadow.kept_room, 3 * (shadow.kept_count + 1),
		sizeof(*shadow.kept_triangles)))
	{
		uint32_t *const triangle = &shadow.kept_triangles[3 * shadow.kept_count++];
		int const turned = (to_light > 0.0f) != lit;
		triangle[0] = corner[0] | (both_sides ? PORT_KEPT_BOTH_SIDES : 0);
		triangle[1] = corner[turned ? 2 : 1];
		triangle[2] = corner[turned ? 1 : 2];
	}
}

/* A triangle that faces the light: a part of the volume's near end, and its edges */
static void port_shadow_lit(uint32_t const corner[3])
{
	uint32_t *triangle;
	int k;
	if (!port_shadow_room((void **)&shadow.triangles, &shadow.triangle_room, 3 * (shadow.triangle_count + 1),
			sizeof(*triangle)))
		return;
	triangle = &shadow.triangles[3 * shadow.triangle_count++];
	for (k = 0; k < 3; k++)
	{
		if (!shadow.corners[corner[k]].number)
			shadow.corners[corner[k]].number = ++shadow.lit_count;
		triangle[k] = corner[k];
		port_shadow_edge_add(corner[k], corner[(k + 1) % 3]);
	}
}

/* A triangle of a caster, if the game would have drawn it into the map: the cull mode leaves out those that face away.
   Those that are drawn from both sides are turned to face the light */
static void port_shadow_triangle(struct port_vertex_out const *vertices, unsigned first, unsigned second, unsigned third)
{
	struct port_vertex_out const *const a = &vertices[first], *const b = &vertices[second], *const c = &vertices[third];
	DWORD const cull = D3D__RenderState[D3DRS_CULLMODE];
	float const area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
	uint32_t corner[3];
	int lit;
	if (!(area != 0.0f) || !isfinite(area) || !(a->w > 0.0f && b->w > 0.0f && c->w > 0.0f))
		return;
	lit = !((cull == PORT_CULL_CLOCKWISE && area > 0.0f) || (cull == PORT_CULL_ANTICLOCKWISE && area < 0.0f));
	corner[0] = port_shadow_corner_named(vertices, first);
	corner[1] = port_shadow_corner_named(vertices, area > 0.0f ? second : third);
	corner[2] = port_shadow_corner_named(vertices, area > 0.0f ? third : second);
	if (shadow.lost)
		return;
	port_shadow_normal(corner, lit, cull != PORT_CULL_CLOCKWISE && cull != PORT_CULL_ANTICLOCKWISE);
	if (!lit)
	{
		if (port_shadow_room((void **)&shadow.dark_triangles, &shadow.dark_room, 3 * (shadow.dark_count + 1),
			sizeof(*shadow.dark_triangles)))
			memcpy(&shadow.dark_triangles[3 * shadow.dark_count++], corner, sizeof(corner));
		return;
	}
	port_shadow_lit(corner);
}

/* The outline bent: beside each of its edges the piece between it and the curve through its ends that leaves both at a
   right angle to the normal. Only where the curve lies outside the outline: a piece inside it would have to take a part of
   the volume away, and does not begin where that does */
static float port_shadow_facing(float const a[3], float const b[3], float const c[3], float const to[3])
{
	float facing = 0.0f;
	int k;
	for (k = 0; k < 3; k++)
	{
		int const j = (k + 1) % 3, l = (k + 2) % 3;
		facing += ((b[j] - a[j]) * (c[l] - a[l]) - (b[l] - a[l]) * (c[j] - a[j])) * (to[k] - a[k]);
	}
	return facing;
}

/* Where a round surface turns from the light, the edges of its triangles run in a zigzag, and so would its shadow's outline.
   The outline goes through the triangles instead, along the line on which the normal between their corners stands at this
   cosine to the light. A corner counts as round when its triangles lie together: the length of their normals' sum by the
   sum of their lengths. The triangles at the others, a box's, are taken whole. A cut on an edge is one corner for the
   triangles on both sides of it, so the volume stays closed */
#define PORT_TURN_AT 0.05f
#define PORT_TURN_ROUND 0.75f
#define PORT_TURN_SHARP 2.0f              /* (no cosine: the corner is not round) */
/* Near that line the light only grazes the surface, and its flat triangles would shade one another in splinters: there the
   volume begins further behind it, by this much more on the line and by nothing from the second cosine on */
#define PORT_TURN_BEHIND 0.035f
#define PORT_TURN_CLEAR 0.7f
static float port_shadow_turn_behind(float turn)
{
	float const part = turn < PORT_TURN_AT ? 1.0f : turn > PORT_TURN_CLEAR ? 0.0f :
		(PORT_TURN_CLEAR - turn) / (PORT_TURN_CLEAR - PORT_TURN_AT);
	return PORT_LIGHT_BEHIND + PORT_TURN_BEHIND * part * part;
}
static uint32_t port_shadow_split_of(uint32_t a, uint32_t b)
{
	uint32_t const low = a < b ? a : b, high = a < b ? b : a;
	uint32_t const slot = ((low * 0x9e3779b1u) ^ (high * 0x85ebca77u)) >> 21;
	struct port_shadow_split *split;
	struct port_shadow_corner *made;
	float part, way[3];
	uint32_t i;
	int k;
	for (i = shadow.split_slots[slot]; i; i = shadow.splits[i - 1].next)
		if (shadow.splits[i - 1].low == low && shadow.splits[i - 1].high == high)
			return shadow.splits[i - 1].corner;
	if (!port_shadow_room((void **)&shadow.splits, &shadow.split_room, shadow.split_count + 1, sizeof(*split)) ||
		!port_shadow_room((void **)&shadow.corners, &shadow.corner_room, shadow.corner_count + 1, sizeof(*made)))
		return low;
	made = &shadow.corners[shadow.corner_count];
	*made = shadow.corners[low];
	part = (shadow.turn[low] - PORT_TURN_AT) / (shadow.turn[low] - shadow.turn[high]);
	for (k = 0; k < 3; k++)
	{
		float const *const n = shadow.corners[low].normal, *const m = shadow.corners[high].normal;
		float const long_n = sqrtf(port_shadow_dot(n, n)), long_m = sqrtf(port_shadow_dot(m, m));
		made->at[k] += part * (shadow.corners[high].at[k] - made->at[k]);
		made->normal[k] = (1.0f - part) * n[k] / long_n + part * m[k] / long_m;
		way[k] = made->at[k] - shadow.light[k];
	}
	made->key[2] = port_shadow_dot(shadow.rows[2], way);
	made->number = 0;
	made->behind = port_shadow_turn_behind(PORT_TURN_AT);
	split = &shadow.splits[shadow.split_count];
	split->low = low;
	split->high = high;
	split->corner = shadow.corner_count++;
	split->next = shadow.split_slots[slot];
	shadow.split_slots[slot] = ++shadow.split_count;
	return split->corner;
}

static void port_shadow_smooth(void)
{
	unsigned const corners = shadow.corner_count, lit = shadow.triangle_count, room = shadow.flat_room;
	uint32_t *const list = shadow.flat_triangles;
	unsigned i, k;
	if (!lit || !port_shadow_room((void **)&shadow.turn, &shadow.turn_room, corners, sizeof(*shadow.turn)))
		return;
	for (i = 0; i < corners; i++)
	{
		struct port_shadow_corner *const corner = &shadow.corners[i];
		float const length = sqrtf(port_shadow_dot(corner->normal, corner->normal));
		float way[3];
		for (k = 0; k < 3; k++)
			way[k] = shadow.light[k] - corner->at[k];
		shadow.turn[i] = length > 0.0f && length > PORT_TURN_ROUND * corner->spread ?
			port_shadow_dot(corner->normal, way) / (length * sqrtf(port_shadow_dot(way, way))) : PORT_TURN_SHARP;
		corner->behind = port_shadow_turn_behind(shadow.turn[i]);
		corner->number = 0;
	}
	shadow.flat_triangles = shadow.triangles;
	shadow.flat_room = shadow.triangle_room;
	shadow.flat_count = lit;
	shadow.triangles = list;
	shadow.triangle_room = room;
	shadow.triangle_count = shadow.edge_count = shadow.lit_count = shadow.split_count = 0;
	memset(shadow.edge_slots, 0, sizeof(shadow.edge_slots));
	memset(shadow.split_slots, 0, sizeof(shadow.split_slots));
	for (i = 0; i < lit + shadow.dark_count && !shadow.lost; i++)
	{
		uint32_t const *const t = i < lit ? &shadow.flat_triangles[3 * i] : &shadow.dark_triangles[3 * (i - lit)];
		/* (a dark one's corners were turned to the light too. As a part of the surface they go the other way) */
		uint32_t const corner[3] = { t[0], t[i < lit ? 1 : 2], t[i < lit ? 2 : 1] };
		float const turn[3] = { shadow.turn[corner[0]], shadow.turn[corner[1]], shadow.turn[corner[2]] };
		int const round = turn[0] != PORT_TURN_SHARP && turn[1] != PORT_TURN_SHARP && turn[2] != PORT_TURN_SHARP;
		uint32_t shape[6];
		unsigned count = 0;
		if (!round && i >= lit)
			continue;
		for (k = 0; k < 3; k++)
		{
			unsigned const next = (k + 1) % 3;
			if (!round || turn[k] > PORT_TURN_AT)
				shape[count++] = corner[k];
			if (turn[k] != PORT_TURN_SHARP && turn[next] != PORT_TURN_SHARP &&
				(turn[k] > PORT_TURN_AT) != (turn[next] > PORT_TURN_AT))
				shape[count++] = port_shadow_split_of(corner[k], corner[next]);
		}
		for (k = 1; k + 1 < count; k++)
		{
			uint32_t const part[3] = { shape[0], shape[k], shape[k + 1] };
			port_shadow_lit(part);
		}
	}
}

/* The object's own triangles again, for what is about its surface and not its volume */
static void port_shadow_flat_again(void)
{
	uint32_t *const list = shadow.triangles;
	unsigned const room = shadow.triangle_room;
	if (!shadow.flat_count)
		return;
	shadow.triangles = shadow.flat_triangles;
	shadow.triangle_room = shadow.flat_room;
	shadow.triangle_count = shadow.flat_count;
	shadow.flat_triangles = list;
	shadow.flat_room = room;
	shadow.flat_count = 0;
}

/* In how many pieces a bend is made, so that they stay nearer to it than this part of the window's height: about a fifth of a
   pixel of a picture with 1440 lines. A bend that leaves its edge by AWAY in the middle lies within AWAY / n^2 of n pieces.
   What counts is how near the eye is to the place where its shadow can fall, which is anywhere on its way on from the light */
#define PORT_CURVE_FINE (1.0f / 8000.0f)
static int port_shadow_eye(float eye[3]);
static unsigned port_shadow_bend_pieces(float const at[3], float away_squared, float const eye[3], float scale)
{
	float to_eye[3], way[3], on, squared;
	unsigned n = 1;
	int k;
	for (k = 0; k < 3; k++)
	{
		to_eye[k] = eye[k] - at[k];
		way[k] = at[k] - shadow.light[k];
	}
	on = port_shadow_dot(to_eye, way);
	squared = port_shadow_dot(to_eye, to_eye);
	if (on > 0.0f)
		squared -= on * on / port_shadow_dot(way, way);
	/* AWAY * scale / distance > n^2, all squared */
	while (n < PORT_CURVE_PIECES && away_squared * scale * scale > (float)(n * n * n * n) * squared)
		n++;
	return n;
}

static void port_shadow_curve(int round)
{
	float eye[3];
	/* how many times the finest step a length of 1 is, seen from a distance of 1. (Without an eye all have the most) */
	float const (*c)[4] = (float const (*)[4])shadow.constants;
	int const seen = port_shadow_eye(eye);
	float const scale = !seen ? 0.0f : sqrtf(port_shadow_dot(c[PORT_ROW_PROJECTION + 1], c[PORT_ROW_PROJECTION + 1]) /
		port_shadow_dot(c[PORT_ROW_PROJECTION + 3], c[PORT_ROW_PROJECTION + 3])) * fabsf(c[PORT_ROW_WINDOW + 1][1]) /
		(PORT_CURVE_FINE * (float)shadow.window.Height);
	unsigned const edges = shadow.edge_count;
	uint32_t const *first;
	unsigned i, k, n;
	int turned;
	if (!shadow.triangle_count)
		return;
	/* (all triangles are turned the same way to the light. Which way it is depends on the map) */
	first = shadow.flat_count ? shadow.flat_triangles : shadow.triangles;
	turned = port_shadow_facing(shadow.corners[first[0]].at, shadow.corners[first[1]].at,
		shadow.corners[first[2]].at, shadow.light) < 0.0f;
	for (i = 0; i < edges && !shadow.lost; i++)
	{
		int const times = shadow.edges[i].times;
		uint32_t const from = times > 0 ? shadow.edges[i].from : shadow.edges[i].to,
			to = times > 0 ? shadow.edges[i].to : shadow.edges[i].from;
		struct port_shadow_corner a, b;
		float along[3], leave[3], arrive[3], middle[3], length, long_a, long_b, part_a, part_b;
		uint32_t last = from;
		unsigned pieces = PORT_CURVE_PIECES;
		if (!times || from >= shadow.level_corners || to >= shadow.level_corners)
			continue;
		a = shadow.corners[from];
		b = shadow.corners[to];
		for (k = 0; k < 3; k++)
			along[k] = b.at[k] - a.at[k];
		length = port_shadow_dot(along, along);
		long_a = port_shadow_dot(a.normal, a.normal);
		long_b = port_shadow_dot(b.normal, b.normal);
		if (!(length > PORT_CURVE_LEAST * PORT_CURVE_LEAST) || !(long_a > 0.0f) || !(long_b > 0.0f) ||
			port_shadow_dot(a.normal, b.normal) < PORT_CURVE_ROUND * sqrtf(long_a * long_b))
			continue;
		part_a = port_shadow_dot(along, a.normal) / long_a;
		part_b = port_shadow_dot(along, b.normal) / long_b;
		for (k = 0; k < 3; k++)
		{
			leave[k] = along[k] - part_a * a.normal[k];
			arrive[k] = along[k] - part_b * b.normal[k];
			middle[k] = a.at[k] + 0.5f * along[k] + 0.125f * (leave[k] - arrive[k]);
		}
		if (!(port_shadow_facing(b.at, a.at, middle, shadow.light) * (turned ? -1.0f : 1.0f) > 0.0f))
			continue;
		if (seen)
		{
			float const bend[3] = { 0.125f * (leave[0] - arrive[0]), 0.125f * (leave[1] - arrive[1]), 0.125f * (leave[2] - arrive[2]) };
			pieces = port_shadow_bend_pieces(middle, port_shadow_dot(bend, bend), eye, scale);
		}
		for (n = 1; n < pieces; n++)
		{
			float const t = (float)n / (float)pieces, u = 1.0f - t;
			struct port_shadow_corner *made;
			float way[3];
			uint32_t piece[3];
			int j;
			if (!port_shadow_room((void **)&shadow.corners, &shadow.corner_room, shadow.corner_count + 1, sizeof(*made)))
				return;
			made = &shadow.corners[shadow.corner_count];
			*made = a;
			made->number = 0;
			for (k = 0; k < 3; k++)
			{
				made->at[k] = a.at[k] + t * t * (3.0f - 2.0f * t) * along[k] + t * u * u * leave[k] - t * t * u * arrive[k];
				way[k] = made->at[k] - shadow.light[k];
			}
			made->key[2] = round ? sqrtf(port_shadow_dot(way, way)) * shadow.unit : port_shadow_dot(shadow.rows[2], way);
			piece[0] = to;
			piece[1] = last;
			piece[2] = last = shadow.corner_count++;
			if (!(made->key[2] > 0.0f))
				return;
			for (j = 0; j < abs(times); j++)
				port_shadow_lit(piece);
		}
	}
}

static void port_shadow_rows_keep(void);
static int port_shadow_volume(void);
static void port_shadow_volume_draw(unsigned bits);
static void port_shadow_light_count(void);
static void port_shadow_light_draw_count(void);
static struct port_lamp_ahead *port_lamp_ahead_of(void);
static void port_shadow_window_keep(void);
static void port_shadow_sides(void);

static void port_shadow_take(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order,
	unsigned count)
{
	unsigned i;
	port_shadow_draw_number++;
#define PORT_AT(n) (order ? order[n] : (n))
	if (primitive == D3DPT_TRIANGLELIST)
		for (i = 0; i + 2 < count; i += 3)
			port_shadow_triangle(vertices, PORT_AT(i), PORT_AT(i + 1), PORT_AT(i + 2));
	else if (primitive == D3DPT_TRIANGLESTRIP)
		for (i = 0; i + 2 < count; i++)
			port_shadow_triangle(vertices, PORT_AT(i), PORT_AT(i + 1 + (i & 1)), PORT_AT(i + 2 - (i & 1)));
	else if (primitive == D3DPT_TRIANGLEFAN)
		for (i = 1; i + 1 < count; i++)
			port_shadow_triangle(vertices, PORT_AT(0), PORT_AT(i), PORT_AT(i + 1));
#undef PORT_AT
}

/* Whether the texture that a caster is drawn with has holes: texels with no alpha at all, which the stage's alpha kill
   leaves out. A quarter of the size shows them as well as the whole. Kept for each texture, and looked at again now and
   then, as a level's textures come and go in the same memory */
static int port_shadow_texture_holes(void)
{
	static struct { DWORD physical, format, size; int holes; unsigned left; } kept[1024], *k;
	static struct port_sampler s;
	static float *texels;
	static size_t room;
	DWORD level = 0, i, width, height;
	if (D3D__TextureState[0][D3DTSS_ALPHAKILL] != 4 || !port_graphics.textures[0])
		return 0;
	port_sampler_setup(0, &s, 0);
	if (!s.on || s.volume || s.cube)
		return 0;
	k = &kept[(((s.physical >> 7) ^ s.format) * 2654435761u) >> 22];
	if (k->left && k->physical == s.physical && k->format == s.format && k->size == s.size)
	{
		k->left--;
		return k->holes;
	}
	while (level < 2 && level + 1 < s.levels)
		level++;
	width = s.width >> level ? s.width >> level : 1;
	height = s.height >> level ? s.height >> level : 1;
	if ((size_t)width * height > room)
	{
		float *const more = realloc(texels, (size_t)width * height * 4 * sizeof(*texels));
		if (!more)
			return 0;
		texels = more;
		room = (size_t)width * height;
	}
	port_sampler_decode(&s, level, 0, texels);
	k->physical = s.physical;
	k->format = s.format;
	k->size = s.size;
	k->left = 4000;
	k->holes = 0;
	for (i = 0; i < width * height && !k->holes; i++)
		k->holes = texels[4 * i + 3] < 0.5f / 255.0f;
	return k->holes;
}

/* A draw while a light with a shadow map is drawn. Its casters are kept and not drawn, so that the map says lit
   everywhere. Before the first draw that the light falls on, the volume is counted, and then the light's colors are drawn
   outside it alone */
static int port_shadow_light_draw(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order,
	unsigned count)
{
	if (*port_shadow_mode == PORT_MODE_CASTERS)
	{
		if (passing.light_state == PORT_LIGHT_NONE)
		{
			port_shadow_empty();
			passing.light_state = port_shadow_light(1) ? PORT_LIGHT_TAKING : PORT_LIGHT_LEFT;
		}
		if (passing.light_state == PORT_LIGHT_LEFT)
			return PORT_STENCIL_SHADOW_NONE;
		/* (a texture with holes has them in the map alone, whose dots are coarse: it casts no shadow) */
		if (passing.light_state == PORT_LIGHT_TAKING && !shadow.cut_out && !port_shadow_texture_holes())
			port_shadow_take(primitive, vertices, order, count);
		return PORT_STENCIL_SHADOW_TAKEN;
	}
	if (*port_shadow_mode < PORT_MODE_RECEIVERS || *port_shadow_mode > PORT_MODE_LIGHT_SECOND_COLOR)
		return PORT_STENCIL_SHADOW_NONE;
	if (passing.light_state == PORT_LIGHT_TAKING)
	{
		port_shadow_curve(0);
		port_shadow_rows_keep();
		if (!shadow.triangle_count || shadow.lost || !port_shadow_volume())
			passing.light_state = PORT_LIGHT_LEFT;
		else
		{
			port_shadow_light_count();
			passing.light_state = PORT_LIGHT_COUNTED;
			passing.light_target = port_graphics.render_target;
			passing.light_depth = port_graphics.depth_target;
		}
		port_shadow_empty();
	}
	return passing.light_state == PORT_LIGHT_COUNTED && *port_shadow_mode != PORT_MODE_RECEIVERS &&
		port_graphics.render_target == passing.light_target ? PORT_STENCIL_SHADOW_LIT : PORT_STENCIL_SHADOW_NONE;
}

/* The object at hand is whole: its corners kept too. Without room for them it is left out */
static unsigned port_lamps_ahead_count;
static void port_shadow_keep(void)
{
	unsigned i, k, corners = 0, triangles = 0;
	float low[3] = { INFINITY, INFINITY, INFINITY }, high[3] = { -INFINITY, -INFINITY, -INFINITY };
	if (port_lamps_ahead_count)
		port_stencil_shadow_fills_wait();
	for (i = 0; i < kept.object_count; i++)
	{
		corners += kept.objects[i].corner_count;
		triangles += kept.objects[i].triangle_count;
	}
	if (kept.object_count == PORT_KEPT_OBJECTS || shadow.lost ||
		!port_shadow_room((void **)&kept.corners, &kept.corner_room, corners + shadow.corner_count, sizeof(*kept.corners)) ||
		!port_shadow_room((void **)&kept.triangles, &kept.triangle_room, 3 * (triangles + shadow.kept_count), sizeof(*kept.triangles)))
		return;
	memcpy(kept.triangles + 3 * triangles, shadow.kept_triangles, 3 * shadow.kept_count * sizeof(*kept.triangles));
	for (i = 0; i < shadow.corner_count; i++)
	{
		memcpy(kept.corners[corners + i], shadow.corners[i].at, sizeof(shadow.corners[i].at));
		memcpy(kept.corners[corners + i] + 3, shadow.corners[i].normal, sizeof(shadow.corners[i].normal));
		for (k = 0; k < 3; k++)
		{
			low[k] = fminf(low[k], shadow.corners[i].at[k]);
			high[k] = fmaxf(high[k], shadow.corners[i].at[k]);
		}
	}
	for (k = 0; k < 3; k++)
	{
		kept.objects[i = kept.object_count].middle[k] = 0.5f * (low[k] + high[k]);
		low[k] = 0.5f * (high[k] - low[k]);
	}
	kept.objects[i].radius = sqrtf(port_shadow_dot(low, low));
	kept.objects[i].object = kept.object;
	kept.objects[i].unseen = shadow.unseen;
	kept.objects[i].corner_count = shadow.corner_count;
	kept.objects[i].triangle_count = shadow.kept_count;
	kept.object_count++;
}

static uint32_t port_level_order(float const at[3])
{
	uint32_t order = 0;
	int bit, k;
	/* (a level lies within a thousand units of the middle) */
	for (bit = 9; bit >= 0; bit--)
		for (k = 0; k < 3; k++)
		{
			float const part = (at[k] + 1024.0f) * 0.5f;
			order = order << 1 | (((part < 0.0f ? 0u : part > 1023.0f ? 1023u : (uint32_t)part) >> bit) & 1u);
		}
	return order;
}

static uint32_t port_level_corner(float const at[3])
{
	uint32_t bits[3], slot, i;
	memcpy(bits, at, sizeof(bits));
	slot = ((bits[0] * 0x9e3779b1u) ^ (bits[1] * 0x85ebca77u) ^ (bits[2] * 0xc2b2ae3du)) >> 16;
	for (i = port_level.slots[slot]; i; i = port_level.next[i - 1])
		if (!memcmp(port_level.corners[i - 1], at, sizeof(bits)))
			return i - 1;
	if (!port_shadow_room((void **)&port_level.corners, &port_level.corner_room, port_level.corner_count + 1,
			sizeof(*port_level.corners)) ||
		!port_shadow_room((void **)&port_level.next, &port_level.next_room, port_level.corner_count + 1, sizeof(uint32_t)))
		return UINT32_MAX;
	memcpy(port_level.corners[port_level.corner_count], at, sizeof(bits));
	port_level.next[port_level.corner_count] = port_level.slots[slot];
	return (port_level.slots[slot] = ++port_level.corner_count) - 1;
}

/* Whether the surfaces of this part of the level are still to come: then all of them, and the end */
static void port_dark_forget(void);
static void port_sift_forget(void);
int port_stencil_shadow_level(int32_t key)
{
	static int on = -1;
	if (on < 0)
	{
		char const *v = getenv("HALO2_PORT_STENCIL_LEVEL");
		on = !v || atoi(v) != 0;
	}
	if (!on || !port_stencil_shadows_on() || (port_level.whole && port_level.key == key))
		return 0;
	port_dark_forget();
	port_sift_forget();
	if (!port_level.slots && !(port_level.slots = malloc(PORT_LEVEL_SLOTS * sizeof(*port_level.slots))))
		return 0;
	memset(port_level.slots, 0, PORT_LEVEL_SLOTS * sizeof(*port_level.slots));
	port_level.count = port_level.corner_count = port_level.leaves = 0;
	port_level.whole = 0;
	port_level.key = key;
	return 1;
}

/* A flat surface with its corners in order round it, and the way into the open */
void port_stencil_shadow_level_surface(float const (*points)[3], int count, float const normal[3], int both_sides)
{
	struct port_level_surface *surface;
	float round[3] = { 0.0f, 0.0f, 0.0f }, middle[3] = { 0.0f, 0.0f, 0.0f };
	int i, k;
	if (count < 3 || count > PORT_LEVEL_POINTS ||
		!port_shadow_room((void **)&port_level.surfaces, &port_level.room, port_level.count + 1, sizeof(*surface)))
		return;
	surface = &port_level.surfaces[port_level.count];
	for (i = 0; i < count; i++)
	{
		float const *const a = points[i], *const b = points[(i + 1) % count];
		for (k = 0; k < 3; k++)
		{
			round[k] += (a[(k + 1) % 3] - points[0][(k + 1) % 3]) * (b[(k + 2) % 3] - points[0][(k + 2) % 3]) -
				(a[(k + 2) % 3] - points[0][(k + 2) % 3]) * (b[(k + 1) % 3] - points[0][(k + 1) % 3]);
			middle[k] += a[k] / (float)count;
		}
	}
	for (i = 0; i < count; i++)
		if ((surface->corner[i] = port_level_corner(points[port_shadow_dot(round, normal) > 0.0f ? i : count - 1 - i])) == UINT32_MAX)
			return;
	memcpy(surface->normal, normal, sizeof(surface->normal));
	surface->distance = port_shadow_dot(normal, middle);
	surface->order = port_level_order(middle);
	surface->count = (unsigned char)count;
	surface->both_sides = (both_sides & 1) != 0;
	surface->sun = (both_sides & 2) != 0;
	port_level.count++;
}

static int port_level_before(void const *a, void const *b)
{
	uint32_t const x = ((struct port_level_surface const *)a)->order, y = ((struct port_level_surface const *)b)->order;
	return x < y ? -1 : x > y;
}

void port_stencil_shadow_level_end(void)
{
	unsigned n, i, k, leaves = 1;
	port_level.whole = 1;
	if (!port_level.count)
		return;
	qsort(port_level.surfaces, port_level.count, sizeof(*port_level.surfaces), port_level_before);
	while (leaves * PORT_LEVEL_LEAF < port_level.count)
		leaves *= 2;
	if (!port_shadow_room((void **)&port_level.boxes, &port_level.box_room, 2 * leaves, sizeof(*port_level.boxes)) ||
		!port_shadow_room((void **)&port_level.named, &port_level.named_room, port_level.corner_count, sizeof(uint32_t)))
	{
		port_level.count = 0;
		return;
	}
	for (n = 0; n < 2 * leaves; n++)
		for (k = 0; k < 3; k++)
		{
			port_level.boxes[n].low[k] = INFINITY;
			port_level.boxes[n].high[k] = -INFINITY;
		}
	for (n = 0; n < port_level.count; n++)
		for (i = 0; i < port_level.surfaces[n].count; i++)
			for (k = 0; k < 3; k++)
			{
				float const at = port_level.corners[port_level.surfaces[n].corner[i]][k];
				float *const low = &port_level.boxes[leaves + n / PORT_LEVEL_LEAF].low[k],
					*const high = &port_level.boxes[leaves + n / PORT_LEVEL_LEAF].high[k];
				*low = fminf(*low, at);
				*high = fmaxf(*high, at);
			}
	for (n = leaves - 1; n >= 1; n--)
		for (k = 0; k < 3; k++)
		{
			port_level.boxes[n].low[k] = fminf(port_level.boxes[2 * n].low[k], port_level.boxes[2 * n + 1].low[k]);
			port_level.boxes[n].high[k] = fmaxf(port_level.boxes[2 * n].high[k], port_level.boxes[2 * n + 1].high[k]);
		}
	port_level.leaves = leaves;
	memset(port_level.named, 0xff, port_level.corner_count * sizeof(uint32_t));
	fprintf(stderr, "stencil shadows: %u surfaces of the level, %u corners\n", port_level.count, port_level.corner_count);
}

/* How far the light is from the nearest point of a surface */
static float port_level_away(struct port_level_surface const *surface, float const light[3])
{
	float const height = port_shadow_dot(surface->normal, light) - surface->distance;
	float nearest = INFINITY;
	int i, k, inside = 1;
	for (i = 0; i < surface->count; i++)
	{
		float const *const a = port_level.corners[surface->corner[i]],
			*const b = port_level.corners[surface->corner[(i + 1) % surface->count]];
		float along[3], to[3], part, length, side = 0.0f;
		for (k = 0; k < 3; k++)
		{
			along[k] = b[k] - a[k];
			to[k] = light[k] - a[k];
		}
		for (k = 0; k < 3; k++)
			side += surface->normal[k] * (along[(k + 1) % 3] * to[(k + 2) % 3] - along[(k + 2) % 3] * to[(k + 1) % 3]);
		inside &= side >= 0.0f;
		length = port_shadow_dot(along, along);
		part = length > 0.0f ? port_shadow_dot(along, to) / length : 0.0f;
		part = part < 0.0f ? 0.0f : part > 1.0f ? 1.0f : part;
		for (k = 0; k < 3; k++)
			to[k] -= part * along[k];
		nearest = fminf(nearest, sqrtf(port_shadow_dot(to, to)));
	}
	return inside ? fabsf(height) : nearest;
}

/* The beam or the box that a lamp of the level sits in is narrow and close to it. Its shadow would lie beside each lamp as a
   black band along the ceiling. (A wall is wide: the light would shine through it) */
#define PORT_LAMP_HOUSING 0.7f
#define PORT_LAMP_HOUSING_WIDE 1.0f
static int port_level_houses(struct port_level_surface const *surface, float away)
{
	float longest = 0.0f, area[3] = { 0.0f, 0.0f, 0.0f };
	int i, k;
	if (!(port_shadow_round_light.in_the_open & 4) || away >= PORT_LAMP_HOUSING)
		return 0;
	for (i = 0; i < surface->count; i++)
	{
		float const *const a = port_level.corners[surface->corner[i]],
			*const b = port_level.corners[surface->corner[(i + 1) % surface->count]];
		float along[3];
		for (k = 0; k < 3; k++)
		{
			along[k] = b[k] - a[k];
			area[k] += 0.5f * (a[(k + 1) % 3] * b[(k + 2) % 3] - a[(k + 2) % 3] * b[(k + 1) % 3]);
		}
		longest = fmaxf(longest, sqrtf(port_shadow_dot(along, along)));
	}
	return sqrtf(port_shadow_dot(area, area)) < PORT_LAMP_HOUSING_WIDE * longest;
}

/* A wall that lies wholly in the shadow of others adds nothing to it: whatever it would darken, they darken. What is left out
   is most of a building's inside, and the graphics chip has as many layers less to count. The walls are told by the marks,
   and each is tried at places no further than this from one another; one that has light at any of them stays */
#define PORT_SIFT_APART 0.6f
#define PORT_SUN_REACH 80.0f    /* how far a shadow goes: a tall house in a low sun */
#define PORT_SIFT_NEAR 0.03f       /* a wall this near in front counts for nothing: it may be the same one */
enum { PORT_SIFT_MOST = 12 };
static struct { unsigned *list, list_room, count; } port_sift;
/* It takes a while, up to seconds for the sun of a large level. So threads do it, and until it is known all the walls cast,
   which looks the same. The level stays as it is meanwhile: port_sift_forget waits for them before it goes */
enum { PORT_SIFT_JOBS = 96, PORT_SIFT_THREADS = 6, PORT_SIFT_AT_ONCE = 8 };
enum { PORT_SIFT_FREE, PORT_SIFT_GIVEN, PORT_SIFT_DONE };
static struct port_sift_job
{
	float light[3], radius;       /* or the way of the sun, with a radius of 0 */
	int kind, state;
	unsigned *list, list_room, count, next, left;
	unsigned char *marks, *hidden;          /* by the level's surfaces, by the list */
	unsigned marks_room, hidden_room;
} port_sift_jobs[PORT_SIFT_JOBS];
static struct { pthread_mutex_t lock; pthread_cond_t more; int threads, busy, stop; } port_sifters =
	{ PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0, 0, 0 };

/* whether a marked wall stands between the place and what is WAY from it */
static int port_sift_blocked(unsigned char const *marks, float const from[3], float const way[3])
{
	unsigned stack[64], depth = 0, i, k;
	float const least = PORT_SIFT_NEAR / sqrtf(port_shadow_dot(way, way));
	stack[depth++] = 1;
	while (depth)
	{
		unsigned const n = stack[--depth];
		float enter = least, leave = 1.0f;
		for (k = 0; k < 3; k++)
		{
			float const low = port_level.boxes[n].low[k] - 0.001f - from[k], high = port_level.boxes[n].high[k] + 0.001f - from[k];
			if (fabsf(way[k]) < 1e-6f)
			{
				if (low > 0.0f || high < 0.0f)
					leave = -1.0f;
				continue;
			}
			enter = fmaxf(enter, fminf(low / way[k], high / way[k]));
			leave = fminf(leave, fmaxf(low / way[k], high / way[k]));
		}
		if (!(enter <= leave))
			continue;
		if (n < port_level.leaves)
		{
			stack[depth++] = 2 * n;
			stack[depth++] = 2 * n + 1;
			continue;
		}
		for (i = (n - port_level.leaves) * PORT_LEVEL_LEAF; i < port_level.count && i < (n - port_level.leaves + 1) * PORT_LEVEL_LEAF; i++)
		{
			struct port_level_surface const *const surface = &port_level.surfaces[i];
			float const along = port_shadow_dot(surface->normal, way);
			float const t = fabsf(along) > 1e-6f ? (surface->distance - port_shadow_dot(surface->normal, from)) / along : -1.0f;
			float at[3];
			int inside = 1;
			if (!marks[i] || !(t > least && t < 1.0f))
				continue;
			for (k = 0; k < 3; k++)
				at[k] = from[k] + t * way[k];
			for (k = 0; k < surface->count && inside; k++)
			{
				float const *const a = port_level.corners[surface->corner[k]],
					*const b = port_level.corners[surface->corner[(k + 1) % surface->count]];
				float side = 0.0f;
				unsigned j;
				for (j = 0; j < 3; j++)
					side += surface->normal[j] * ((b[(j + 1) % 3] - a[(j + 1) % 3]) * (at[(j + 2) % 3] - a[(j + 2) % 3]) -
						(b[(j + 2) % 3] - a[(j + 2) % 3]) * (at[(j + 1) % 3] - a[(j + 1) % 3]));
				inside = side >= 0.0f;
			}
			if (inside)
				return 1;
		}
	}
	return 0;
}

/* LIGHT is a place, or with TRAVEL the sun is that way */
static int port_sift_hidden(unsigned char const *marks, struct port_level_surface const *surface, float const *light,
	float const *travel)
{
	float middle[3] = { 0.0f, 0.0f, 0.0f };
	unsigned i, j, k, n, m;
	for (i = 0; i < surface->count; i++)
		for (k = 0; k < 3; k++)
			middle[k] += port_level.corners[surface->corner[i]][k] / (float)surface->count;
	for (i = 1; i + 1 < surface->count; i++)
	{
		float const *const c[3] = { port_level.corners[surface->corner[0]], port_level.corners[surface->corner[i]],
			port_level.corners[surface->corner[i + 1]] };
		float longest = 0.0f;
		unsigned steps;
		for (j = 0; j < 3; j++)
		{
			float along[3];
			for (k = 0; k < 3; k++)
				along[k] = c[j][k] - c[(j + 1) % 3][k];
			longest = fmaxf(longest, port_shadow_dot(along, along));
		}
		longest = sqrtf(longest) / PORT_SIFT_APART;
		if (longest > PORT_SIFT_MOST)
			return 0;                 /* (too large to be sure of) */
		steps = (unsigned)longest + 1;
		for (n = 0; n <= steps; n++)
			for (m = 0; n + m <= steps; m++)
			{
				float from[3], way[3];
				for (k = 0; k < 3; k++)
				{
					from[k] = ((float)n * c[0][k] + (float)m * c[1][k] + (float)(steps - n - m) * c[2][k]) / (float)steps;
					from[k] += 0.02f * (middle[k] - from[k]);
					way[k] = travel ? -0.5f * PORT_SUN_REACH * travel[k] : light[k] - from[k];
				}
				if (!port_sift_blocked(marks, from, way))
					return 0;
			}
	}
	return 1;
}

static void *port_sift_thread(void *unused)
{
	(void)unused;
	pthread_mutex_lock(&port_sifters.lock);
	for (;;)
	{
		struct port_sift_job *job = NULL;
		unsigned i, first, past;
		/* (the sun before the lamps: a whole level waits for it) */
		for (i = 0; i < PORT_SIFT_JOBS && !port_sifters.stop; i++)
			if (port_sift_jobs[i].state == PORT_SIFT_GIVEN && port_sift_jobs[i].next < port_sift_jobs[i].count &&
				(!job || (job->radius > 0.0f && !(port_sift_jobs[i].radius > 0.0f))))
				job = &port_sift_jobs[i];
		if (!job)
		{
			pthread_cond_wait(&port_sifters.more, &port_sifters.lock);
			continue;
		}
		first = job->next;
		past = job->next = first + PORT_SIFT_AT_ONCE < job->count ? first + PORT_SIFT_AT_ONCE : job->count;
		port_sifters.busy++;
		pthread_mutex_unlock(&port_sifters.lock);
#ifdef __APPLE__
		pthread_set_qos_class_self_np(job->radius > 0.0f ? QOS_CLASS_UTILITY : QOS_CLASS_USER_INITIATED, 0);
#endif
		for (i = first; i < past; i++)
			job->hidden[i] = (unsigned char)port_sift_hidden(job->marks, &port_level.surfaces[job->list[i]], job->light,
				job->radius > 0.0f ? NULL : job->light);
		pthread_mutex_lock(&port_sifters.lock);
		job->left -= past - first;
		if (!job->left)
			__atomic_store_n(&job->state, PORT_SIFT_DONE, __ATOMIC_RELEASE);
		if (!--port_sifters.busy && port_sifters.stop)
			pthread_cond_broadcast(&port_sifters.more);
	}
	return NULL;
}

/* The level goes, and all that was asked about it */
static void port_sift_forget(void)
{
	unsigned i;
	pthread_mutex_lock(&port_sifters.lock);
	port_sifters.stop = 1;
	while (port_sifters.busy)
		pthread_cond_wait(&port_sifters.more, &port_sifters.lock);
	for (i = 0; i < PORT_SIFT_JOBS; i++)
		port_sift_jobs[i].state = PORT_SIFT_FREE;
	port_sifters.stop = 0;
	pthread_mutex_unlock(&port_sifters.lock);
}

/* What was asked about this light, or a free place to ask in, or NULL */
static struct port_sift_job *port_sift_job_of(float const light[3], float radius, int kind)
{
	struct port_sift_job *space = NULL;
	unsigned i;
	for (i = 0; i < PORT_SIFT_JOBS; i++)
	{
		struct port_sift_job *const job = &port_sift_jobs[i];
		if (__atomic_load_n(&job->state, __ATOMIC_ACQUIRE) == PORT_SIFT_FREE)
			space = space ? space : job;
		else if (job->radius == radius && job->kind == kind && !memcmp(job->light, light, sizeof(job->light)))
			return job;
	}
	/* (what a lamp asked about that has not been in the picture since then gives way) */
	for (i = 0; i < PORT_SIFT_JOBS && !space; i++)
		if (port_sift_jobs[i].radius > 0.0f && port_sift_jobs[i].state == PORT_SIFT_DONE)
			(space = &port_sift_jobs[i])->state = PORT_SIFT_FREE;
	return space;
}

/* The list at hand is asked about; 1 if there is nothing to find out */
static int port_sift_give(struct port_sift_job *job, float const light[3], float radius, int kind)
{
	unsigned i;
	if (!port_sift.count)
		return 1;
	if (!port_shadow_room((void **)&job->list, &job->list_room, port_sift.count, sizeof(*job->list)) ||
		!port_shadow_room((void **)&job->hidden, &job->hidden_room, port_sift.count, 1) ||
		!port_shadow_room((void **)&job->marks, &job->marks_room, port_level.count, 1))
		return 0;
	while (port_sifters.threads < PORT_SIFT_THREADS)
	{
		pthread_t thread;
		if (pthread_create(&thread, NULL, port_sift_thread, NULL))
			break;
		pthread_detach(thread);
		port_sifters.threads++;
	}
	if (!port_sifters.threads)
		return 0;
	memset(job->marks, 0, port_level.count);
	memcpy(job->list, port_sift.list, port_sift.count * sizeof(*job->list));
	for (i = 0; i < port_sift.count; i++)
		job->marks[job->list[i]] = 1;
	memcpy(job->light, light, sizeof(job->light));
	job->radius = radius;
	job->kind = kind;
	job->next = 0;
	job->count = job->left = port_sift.count;
	pthread_mutex_lock(&port_sifters.lock);
	job->state = PORT_SIFT_GIVEN;
	pthread_cond_broadcast(&port_sifters.more);
	pthread_mutex_unlock(&port_sifters.lock);
	return 0;
}

/* Those of the list that are hidden leave it, and the place is free again. The list is the same that was asked about */
static void port_sift_take(struct port_sift_job *job)
{
	unsigned i, left = 0;
	if (job->count == port_sift.count)
	{
		for (i = 0; i < job->count; i++)
			if (!job->hidden[i])
				port_sift.list[left++] = port_sift.list[i];
		port_sift.count = left;
	}
	__atomic_store_n(&job->state, PORT_SIFT_FREE, __ATOMIC_RELEASE);
}

/* The level's part of a round light's volume. What casts it are the surfaces that face away from the light, the backs of
   walls and pillars: those that face it are lit, and the mesh lies a little beside what is seen of them. Sheets that stand
   for both sides cast from either */
static void port_shadow_level_cast(float radius, struct port_sift_job *job, int *sifted)
{
	unsigned stack[64], depth = 0, cast = 0, i, k;
	unsigned const first = shadow.corner_count;
	if (!port_level.whole || !port_level.count || !port_level.leaves)
		return;
	shadow.level_corners = first;
	port_sift.count = 0;
	stack[depth++] = 1;
	while (depth)
	{
		unsigned const n = stack[--depth];
		float away = 0.0f;
		for (k = 0; k < 3; k++)
		{
			float const out = fmaxf(fmaxf(port_level.boxes[n].low[k] - shadow.light[k], shadow.light[k] - port_level.boxes[n].high[k]), 0.0f);
			away += out * out;
		}
		if (!(away < radius * radius))
			continue;
		if (n < port_level.leaves)
		{
			stack[depth++] = 2 * n;
			stack[depth++] = 2 * n + 1;
			continue;
		}
		for (i = (n - port_level.leaves) * PORT_LEVEL_LEAF; i < port_level.count && i < (n - port_level.leaves + 1) * PORT_LEVEL_LEAF; i++)
		{
			struct port_level_surface const *const surface = &port_level.surfaces[i];
			float const height = port_shadow_dot(surface->normal, shadow.light) - surface->distance;
			if ((height >= 0.0f && !surface->both_sides) || fabsf(height) >= radius || cast >= PORT_LEVEL_MOST)
				continue;
			away = port_level_away(surface, shadow.light);
			if (away >= radius || away < PORT_ROUND_LAMP || port_level_houses(surface, away) ||
				!port_shadow_room((void **)&port_sift.list, &port_sift.list_room, port_sift.count + 1, sizeof(*port_sift.list)))
				continue;
			port_sift.list[port_sift.count++] = i;
			cast += surface->count - 2;
		}
	}
	if (job && job->state == PORT_SIFT_DONE)
	{
		port_sift_take(job);
		*sifted = 1;
	}
	else if (job && job->state == PORT_SIFT_FREE)
		*sifted = port_sift_give(job, shadow.light, radius, port_shadow_round_light.in_the_open & 5);
	{
		unsigned n;
		for (n = 0; n < port_sift.count; n++)
		{
			struct port_level_surface const *const surface = &port_level.surfaces[port_sift.list[n]];
			float const height = port_shadow_dot(surface->normal, shadow.light) - surface->distance;
			uint32_t corner[PORT_LEVEL_POINTS];
			for (k = 0; k < surface->count; k++)
			{
				uint32_t const name = surface->corner[k];
				if (port_level.named[name] == UINT32_MAX)
				{
					struct port_shadow_corner *made;
					float way[3];
					int j;
					if (!port_shadow_room((void **)&shadow.corners, &shadow.corner_room, shadow.corner_count + 1, sizeof(*shadow.corners)))
						break;
					made = &shadow.corners[shadow.corner_count];
					memcpy(made->at, port_level.corners[name], sizeof(made->at));
					for (j = 0; j < 3; j++)
						way[j] = made->at[j] - shadow.light[j];
					made->key[0] = (float)name;
					made->key[2] = sqrtf(port_shadow_dot(way, way)) / radius;
					made->number = made->sheer = 0;
					made->behind = surface->both_sides ? PORT_SHEET_BEHIND : -PORT_LEVEL_BEFORE;
					made->next = name;            /* (to forget its number by) */
					port_level.named[name] = shadow.corner_count++;
				}
				corner[k] = port_level.named[name];
			}
			if (k < surface->count)
				break;
			/* turned to face the light, as the near end of every volume is */
			for (k = 1; k + 1 < surface->count; k++)
			{
				uint32_t const face[3] = { corner[0], corner[height < 0.0f ? k + 1 : k], corner[height < 0.0f ? k : k + 1] };
				port_shadow_lit(face);
			}
		}
	}
	for (i = first; i < shadow.corner_count; i++)
		port_level.named[shadow.corners[i].next] = UINT32_MAX;
}

static void port_shadow_vertex(float const at[3], struct port_vertex_out *out);
/* A lamp of the level stays where it is, and so do the walls around it: their part of its volume is worked out once and kept,
   as places of the world. The one that was not asked for the longest gives way */
enum { PORT_LAMP_WALLS = 96 };
static struct port_lamp_walls
{
	float light[3], radius;
	int32_t level;
	int kind, sifted;
	unsigned long asked;
	float (*at)[3];               /* each corner's near end, then its far one */
	unsigned *order;
	unsigned at_count, at_room, order_count, order_room;
} port_lamp_walls[PORT_LAMP_WALLS];
static unsigned long port_lamp_asked;

static struct port_lamp_walls const *port_shadow_lamp_walls(float radius)
{
	struct port_lamp_walls *walls = port_lamp_walls;
	int const kind = port_shadow_round_light.in_the_open & 5;
	unsigned i, k, sides = 0;
	unsigned *order;
	unsigned long const asked = ++port_lamp_asked;
	struct port_sift_job *job = NULL;
	for (i = 0; i < PORT_LAMP_WALLS; i++)
	{
		struct port_lamp_walls *const w = &port_lamp_walls[i];
		if (w->asked && w->level == port_level.key && w->kind == kind && w->radius == radius &&
			!memcmp(w->light, shadow.light, sizeof(w->light)))
		{
			w->asked = asked;
			if (w->sifted || !(job = port_sift_job_of(shadow.light, radius, kind)) || job->state == PORT_SIFT_GIVEN)
				return w;
			walls = w;
			break;
		}
		if (w->asked < walls->asked)
			walls = w;
	}
	walls->asked = 0;
	walls->at_count = walls->order_count = 0;
	walls->sifted = 0;
	port_shadow_level_cast(radius, job ? job : port_sift_job_of(shadow.light, radius, kind), &walls->sifted);
	for (i = 0; i < shadow.edge_count; i++)
		sides += (unsigned)abs(shadow.edges[i].times);
	if (shadow.lost || !port_shadow_room((void **)&walls->at, &walls->at_room, 2 * shadow.lit_count + 1, sizeof(*walls->at)) ||
		!port_shadow_room((void **)&walls->order, &walls->order_room, 6 * (shadow.triangle_count + sides) + 1, sizeof(*walls->order)))
		return NULL;
	for (i = 0; i < shadow.corner_count; i++)
	{
		struct port_shadow_corner const *const corner = &shadow.corners[i];
		float const nearer = 1.0f + corner->behind * shadow.unit / corner->key[2];
		if (!corner->number)
			continue;
		for (k = 0; k < 3; k++)
		{
			walls->at[2 * corner->number - 2][k] = shadow.light[k] + (corner->at[k] - shadow.light[k]) * nearer;
			walls->at[2 * corner->number - 1][k] = shadow.light[k] + (corner->at[k] - shadow.light[k]) *
				(PORT_LEVEL_FAR > nearer ? PORT_LEVEL_FAR : nearer);
		}
	}
	order = walls->order;
	for (i = 0; i < shadow.triangle_count; i++)
	{
		uint32_t const *const t = &shadow.triangles[3 * i];
		unsigned const n0 = 2 * shadow.corners[t[0]].number - 2, n1 = 2 * shadow.corners[t[1]].number - 2,
			n2 = 2 * shadow.corners[t[2]].number - 2;
		unsigned const both[6] = { n0, n1, n2, n0 + 1, n2 + 1, n1 + 1 };
		memcpy(order, both, sizeof(both));
		order += 6;
	}
	for (i = 0; i < shadow.edge_count; i++)
	{
		struct port_shadow_edge const *const e = &shadow.edges[i];
		unsigned const from = 2 * shadow.corners[e->times > 0 ? e->from : e->to].number - 2,
			to = 2 * shadow.corners[e->times > 0 ? e->to : e->from].number - 2;
		unsigned const side[6] = { from, from + 1, to, to, from + 1, to + 1 };
		for (k = 0; k < (unsigned)abs(e->times); k++, order += 6)
			memcpy(order, side, sizeof(side));
	}
	walls->at_count = 2 * shadow.lit_count;
	walls->order_count = (unsigned)(order - walls->order);
	memcpy(walls->light, shadow.light, sizeof(walls->light));
	walls->radius = radius;
	walls->level = port_level.key;
	walls->kind = kind;
	walls->asked = asked;
	return walls;
}

/* The volume of the objects is there, or none is: that of the walls goes in with it */
static int port_shadow_walls_join(struct port_lamp_walls const *walls, int made)
{
	unsigned const first = made ? shadow.own_vertices : 0, orders = made ? shadow.order_count : 0;
	unsigned i;
	if (!walls || !walls->order_count)
		return made;
	if (!port_shadow_room((void **)&shadow.vertices, &shadow.vertex_room, first + walls->at_count, sizeof(*shadow.vertices)) ||
		!port_shadow_room((void **)&shadow.order, &shadow.order_room, 3 * (orders + walls->order_count), sizeof(*shadow.order)) ||
		!port_shadow_room((void **)&shadow.marks, &shadow.mark_room, first + walls->at_count, sizeof(*shadow.marks)))
		return made;
	for (i = 0; i < walls->at_count; i++)
		port_shadow_vertex(walls->at[i], &shadow.vertices[first + i]);
	for (i = 0; i < walls->order_count; i++)
		shadow.order[orders + i] = walls->order[i] + first;
	shadow.vertex_count = shadow.own_vertices = first + walls->at_count;
	shadow.order_count = orders + walls->order_count;
	/* (the eye may be anywhere in it) */
	shadow.outside = 0;
	shadow.close_up = 0;
	return 1;
}

/* Whether the shadow of a ball at the round light at hand can be in the picture: from the ball to where the light ends it
   is a row of balls that grow. Outside one side of the picture at both ends is outside it all the way. (That such shadows
   are left out is from id Software's Doom 3, idInteraction::CullInteractionByViewFrustum; the test is our own) */
static int port_shadow_round_in_picture(float const (*c)[4], float const middle[3], float radius)
{
	float const *const across = c[PORT_ROW_PROJECTION], *const down = c[PORT_ROW_PROJECTION + 1], *const deep = c[PORT_ROW_PROJECTION + 3];
	float way[3], away, grow;
	unsigned k, n;
	for (k = 0; k < 3; k++)
		way[k] = middle[k] - port_round_at->at[k];
	away = sqrtf(port_shadow_dot(way, way));
	if (away <= radius)
		return 1;
	grow = fmaxf(1.0f, port_round_at->radius / (away - radius));
	for (n = 0; n < 5; n++)
	{
		float const *const row = n < 2 ? across : down;
		float const side = n == 4 ? 0.0f : n & 1 ? -1.0f : 1.0f;
		float plane[4], length, first, last;
		for (k = 0; k < 4; k++)
			plane[k] = 1.02f * deep[k] + side * row[k];
		length = sqrtf(port_shadow_dot(plane, plane));
		first = port_shadow_dot(plane, middle) + plane[3] + length * radius;
		last = port_shadow_dot(plane, port_round_at->at) + plane[3] + grow * (port_shadow_dot(plane, way) + length * radius);
		if (first < 0.0f && last < 0.0f)
			return 0;
	}
	return 1;
}

/* An object that the game leaves out of the light at hand (port_stencil_shadow_round_without) */
static int port_shadow_round_without(int32_t object)
{
	unsigned i;
	for (i = 0; i < port_round_at->without_count; i++)
		if (port_round_at->without[i] == object)
			return 1;
	return 0;
}

/* The volume of all the kept objects and the surfaces of the level that the round light at hand reaches; 0 where there is
   none */
static int port_shadow_round(struct port_lamp_walls const *walls)
{
	float const radius = port_round_at->radius;
	uint32_t const *triangle = kept.triangles;
	float (*at)[6] = kept.corners;
	unsigned n, i, k, base = 0;
	port_shadow_empty();
	memcpy(shadow.light, port_round_at->at, sizeof(shadow.light));
	shadow.far_end = 2.0f;                         /* (its corners lie on a ball, whose flat sides cut into it) */
	shadow.unit = 1.0f / radius;
	for (n = 0; n < kept.object_count; n++)
	{
		unsigned const corners = kept.objects[n].corner_count, triangles = kept.objects[n].triangle_count;
		float way[3];
		for (k = 0; k < 3; k++)
			way[k] = kept.objects[n].middle[k] - shadow.light[k];
		if (kept.objects[n].object != port_round_at->carriers[0] &&
			(kept.objects[n].object != port_round_at->carriers[1] || !kept.objects[n].unseen) &&
			!port_shadow_round_without(kept.objects[n].object) &&
			port_shadow_round_in_picture((float const (*)[4])(port_round_at == &port_shadow_round_light ?
				port_graphics.vertex_constants : shadow.constants), kept.objects[n].middle, kept.objects[n].radius) &&
			sqrtf(port_shadow_dot(way, way)) < radius + kept.objects[n].radius)
		{
			if (!port_shadow_room((void **)&shadow.corners, &shadow.corner_room, base + corners, sizeof(*shadow.corners)))
				break;
			for (i = 0; i < corners; i++)
			{
				struct port_shadow_corner *const corner = &shadow.corners[base + i];
				memcpy(corner->at, at[i], sizeof(corner->at));
				for (k = 0; k < 3; k++)
					way[k] = at[i][k] - shadow.light[k];
				corner->key[2] = sqrtf(port_shadow_dot(way, way)) / radius;     /* 1 where the light ends */
				corner->number = 0;
				corner->behind = PORT_LIGHT_BEHIND;
				memcpy(corner->normal, at[i] + 3, sizeof(corner->normal));
			}
			for (i = 0; i < triangles; i++)
			{
				uint32_t corner[3] = { base + (triangle[3 * i] & ~PORT_KEPT_BOTH_SIDES), base + triangle[3 * i + 1],
					base + triangle[3 * i + 2] };
				struct port_shadow_corner const *const a = &shadow.corners[corner[0]], *const b = &shadow.corners[corner[1]],
					*const c = &shadow.corners[corner[2]];
				float const nearest = fminf(a->key[2], fminf(b->key[2], c->key[2]));
				float to_light = 0.0f;
				for (k = 0; k < 3; k++)
				{
					unsigned const j = (k + 1) % 3, l = (k + 2) % 3;
					to_light += ((b->at[j] - a->at[j]) * (c->at[l] - a->at[l]) - (b->at[l] - a->at[l]) * (c->at[j] - a->at[j])) *
						(shadow.light[k] - a->at[k]);
				}
				if (nearest >= 1.0f || nearest * radius < PORT_ROUND_LAMP ||
					!(to_light > 0.0f || (to_light < 0.0f && (triangle[3 * i] & PORT_KEPT_BOTH_SIDES))))
					continue;
				if (to_light < 0.0f)
				{
					uint32_t const second = corner[1];
					corner[1] = corner[2];
					corner[2] = second;
				}
				port_shadow_lit(corner);
			}
			base += corners;
			shadow.corner_count = base;
		}
		at += corners;
		triangle += 3 * triangles;
	}
	port_shadow_curve(1);
	if ((port_round_at->in_the_open & 5) == 1)
		port_shadow_level_cast(radius, NULL, NULL);
	if (port_round_at == &port_shadow_round_light)
		port_shadow_rows_keep();
	i = shadow.triangle_count && !shadow.lost && port_shadow_volume();
	if ((port_round_at->in_the_open & 5) == 5)
		i = port_shadow_walls_join(walls, (int)i);
	port_shadow_empty();
	return i;
}

/* The walls of the light at hand, if it is a lamp of the level */
static struct port_lamp_walls const *port_shadow_round_walls(void)
{
	struct port_lamp_walls const *walls;
	if ((port_shadow_round_light.in_the_open & 5) != 5)
		return NULL;
	port_shadow_empty();
	memcpy(shadow.light, port_shadow_round_light.at, sizeof(shadow.light));
	shadow.unit = 1.0f / port_shadow_round_light.radius;
	walls = port_shadow_lamp_walls(port_shadow_round_light.radius);
	port_shadow_empty();
	return walls;
}

/* The lamps of the level burn from one picture to the next. So those of the last are taken for those of this, and as soon as
   the objects are known the threads make their volumes, ahead of the drawing. One that was not foreseen is made when it comes */
enum { PORT_LAMPS_AHEAD = 32 };
static struct port_lamp_ahead
{
	struct port_round_light light;
	struct port_lamp_walls const *walls;
	struct port_shadow_work *work;
	int made, done;
} port_lamps_ahead[PORT_LAMPS_AHEAD];
static struct port_round_light port_lamps_seen[PORT_LAMPS_AHEAD];
static struct port_round_light port_lamps_next[PORT_LAMPS_AHEAD];
static unsigned port_lamps_ahead_count, port_lamps_seen_count, port_lamps_seen_next;
static int port_lamps_given;

/* A draw of a round light's: its color falls outside the volume alone */
enum { PORT_WORKS = 256, PORT_WORK_THREADS = 8, PORT_WORK_LOOKS = 20000, PORT_FILLS = 1024, PORT_FILL_MOST = 3000 };
/* The volumes' triangles on their way to the graphics chip (port_stencil_shadow_fill): a ring like the list */
static struct
{
	struct port_shadow_fill ring[PORT_FILLS];
	unsigned given, taken, through;
	int open;                     /* the vertices at hand stay as they are until the wait */
} port_shadow_fills;

static int port_shadow_round_draw(void)
{
	if (*port_shadow_mode < PORT_MODE_RECEIVERS || *port_shadow_mode > PORT_MODE_LIGHT_SECOND_COLOR)
		return PORT_STENCIL_SHADOW_NONE;
	if (passing.light_state == PORT_LIGHT_NONE)
	{
		struct port_shadow_work *const before = port_shadow_at;
		struct port_lamp_ahead *const ahead = port_lamp_ahead_of();
		if (ahead)
			port_shadow_at = ahead->work;
		passing.light_state = (ahead ? ahead->made : port_shadow_round(port_shadow_round_walls())) ? PORT_LIGHT_COUNTED : PORT_LIGHT_LEFT;
		if (passing.light_state == PORT_LIGHT_COUNTED)
		{
			if (!ahead)
			{
				port_shadow_window_keep();
				port_shadow_sides();
			}
			/* (what was made ahead stays as it is until the next picture's: the threads copy it) */
			port_shadow_fills.open = ahead != NULL;
			port_shadow_light_draw_count();
			port_shadow_fills.open = 0;
			passing.light_target = port_graphics.render_target;
			passing.light_depth = port_graphics.depth_target;
		}
		port_shadow_at = before;
	}
	return passing.light_state == PORT_LIGHT_COUNTED && *port_shadow_mode != PORT_MODE_RECEIVERS &&
		port_graphics.render_target == passing.light_target ? PORT_STENCIL_SHADOW_LIT : PORT_STENCIL_SHADOW_NONE;
}

static unsigned port_shadow_works_waiting;

/* A vehicle and those who are in it are drawn as one, their parts in turn. They share no corner, so each has a volume of its
   own and a thread that makes it: together they are the largest there is, and the picture would wait for it. The vehicle
   itself, or whatever comes first, is the volume at hand; these are the others */
enum { PORT_SHADOW_PIECES = 12 };
static struct
{
	struct { uint32_t name; struct port_shadow_work *work; } list[PORT_SHADOW_PIECES];
	unsigned count;
	uint32_t name, first;         /* of the part to be drawn, and of the volume at hand */
} port_shadow_pieces;
static struct port_shadow_work *port_shadow_work_new(void);

/* the volume of the part to be drawn */
static struct port_shadow_work *port_shadow_piece(void)
{
	struct port_shadow_work *const whole = port_shadow_at;
	struct port_shadow_work *made;
	unsigned i;
	if (!shadow.vehicle || !port_shadow_pieces.name)
		return whole;
	if (!port_shadow_pieces.first)
		port_shadow_pieces.first = port_shadow_pieces.name;
	if (port_shadow_pieces.first == port_shadow_pieces.name)
		return whole;
	for (i = 0; i < port_shadow_pieces.count; i++)
		if (port_shadow_pieces.list[i].name == port_shadow_pieces.name)
			return port_shadow_pieces.list[i].work;
	if (i == PORT_SHADOW_PIECES || !(made = port_shadow_work_new()))
		return whole;
	port_shadow_pieces.list[i].name = port_shadow_pieces.name;
	port_shadow_pieces.list[i].work = made;
	port_shadow_pieces.count++;
	port_shadow_at = made;
	port_shadow_empty();
	shadow.step = whole->step;
	shadow.unseen = whole->unseen;
	shadow.scenery = whole->scenery;
	shadow.keeps_dark_side = whole->keeps_dark_side;
	shadow.in_cutscene = whole->in_cutscene;
	shadow.own_left = whole->own_left;
	shadow.body = -1;
	shadow.vehicle = whole->vehicle;
	shadow.flies = whole->flies;
	shadow.in_hands = whole->in_hands;
	shadow.ground = whole->ground;
	port_shadow_at = whole;
	return made;
}

static void port_shadow_part_take(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order,
	unsigned count)
{
	int const holes = port_shadow_texture_holes();
	/* (a tree's needles are on cards whose texture the game binds for no shadow: each would be a slab) */
	if (shadow.scenery && (holes || shadow.cut_out))
		return;
	shadow.taking_sheer = holes;
	port_shadow_take(primitive, vertices, order, count);
	shadow.taking_sheer = 0;
}

static int port_sunless_draw(void);

/* A lamp of the level is drawn as every light is: each piece of the level in its reach once more. Most of them get nothing of
   it, for they lie beyond its reach, or turned away, or behind a wall. Neither the lamp nor the piece moves, so a thread
   finds that out once for each two, from the triangles of the first draw. From then on only the triangles that get some of
   its light are drawn, and a piece without any is passed over before its vertices are read. Until it is known the whole
   piece is drawn */
enum { PORT_DARK_SLOTS = 1 << 16, PORT_DARK_LOOKS = 8, PORT_DARK_JOBS = 256, PORT_DARK_NEW = 48, PORT_DARK_MOST = 96 };
enum { PORT_DARK_UNKNOWN, PORT_DARK_ASKED, PORT_DARK_LIT, PORT_DARK_NONE };
#define PORT_DARK_APART 0.45f       /* a piece is tried at places no further than this from one another */
#define PORT_DARK_NEAR 0.08f
#define PORT_DARK_REACH 0.9f        /* of the lamp's: from there on its light is too faint to be seen */
#define PORT_DARK_AWAY -0.2f        /* the cosine from which a triangle is turned away: its pixels have normals of their own */
static struct port_dark_job
{
	uint64_t key;
	float light[3], radius, (*at)[3];     /* three corners for each triangle, turned so that the normal leads out */
	unsigned count, room;
	int turned, state;                    /* turned: it is known which way they face. state: 0 free, 1 given, 2 done */
	uint16_t *names;                      /* the triangles by the piece's own corners, then those that are lit */
	unsigned lit;
} port_dark_jobs[PORT_DARK_JOBS];
static struct
{
	struct port_dark_slot { uint64_t key; int state; unsigned count; uint16_t *names; } *slots;
	pthread_mutex_t lock;
	pthread_cond_t more;
	uint64_t want;                /* the piece at hand is to be asked for */
	uint16_t const *indices;      /* its own */
	uint32_t piece;               /* the game's name of the piece at hand, 0 for what moves */
	int32_t level;
	int stop, busy, thread, given;
} port_dark = { NULL, PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0, NULL, 0, 0, 0, 0, 0, 0 };

/* A light that hung on nothing any more was let go (light_is_forgotten): told a few times, to find out where they come from */
void __cdecl port_stencil_shadow_light_forgotten(int32_t tag, int32_t slot, int32_t gone)
{
	static int told;
	if (told++ < 20)
		fprintf(stderr, "stencil shadows: a light that nobody held was let go: tag %d, slot %d, its object %s\n", (int)tag, (int)slot,
			gone ? "gone" : "there");
}

void __cdecl port_stencil_shadow_piece(uint32_t piece)
{
	port_dark.piece = piece;
}

static struct port_dark_slot *port_dark_state(uint64_t key)
{
	unsigned const first = (unsigned)(key >> 40);
	unsigned i;
	if (!port_dark.slots && !(port_dark.slots = calloc(PORT_DARK_SLOTS, sizeof(*port_dark.slots))))
		return NULL;
	for (i = 0; i < PORT_DARK_LOOKS; i++)
	{
		unsigned const at = (first + i) % PORT_DARK_SLOTS;
		if (port_dark.slots[at].key == key)
			return &port_dark.slots[at];
		if (!port_dark.slots[at].key)
			break;
	}
	i = (first + (i < PORT_DARK_LOOKS ? i : (unsigned)(key >> 8) % PORT_DARK_LOOKS)) % PORT_DARK_SLOTS;
	free(port_dark.slots[i].names);
	memset(&port_dark.slots[i], 0, sizeof(port_dark.slots[i]));
	port_dark.slots[i].key = key;
	return &port_dark.slots[i];
}

/* What casts the lamp's shadow (port_shadow_level_cast), without anything close to the lamp */
static int port_dark_blocked(float const from[3], float const light[3], float radius)
{
	unsigned stack[64], depth = 0, i, k;
	float way[3], least;
	for (k = 0; k < 3; k++)
		way[k] = light[k] - from[k];
	least = PORT_DARK_NEAR / sqrtf(port_shadow_dot(way, way));
	stack[depth++] = 1;
	while (depth)
	{
		unsigned const n = stack[--depth];
		float enter = least, leave = 1.0f;
		for (k = 0; k < 3; k++)
		{
			float const low = port_level.boxes[n].low[k] - 0.001f - from[k], high = port_level.boxes[n].high[k] + 0.001f - from[k];
			if (fabsf(way[k]) < 1e-6f)
			{
				if (low > 0.0f || high < 0.0f)
					leave = -1.0f;
				continue;
			}
			enter = fmaxf(enter, fminf(low / way[k], high / way[k]));
			leave = fminf(leave, fmaxf(low / way[k], high / way[k]));
		}
		if (!(enter <= leave))
			continue;
		if (n < port_level.leaves)
		{
			stack[depth++] = 2 * n;
			stack[depth++] = 2 * n + 1;
			continue;
		}
		for (i = (n - port_level.leaves) * PORT_LEVEL_LEAF; i < port_level.count && i < (n - port_level.leaves + 1) * PORT_LEVEL_LEAF; i++)
		{
			struct port_level_surface const *const surface = &port_level.surfaces[i];
			float const along = port_shadow_dot(surface->normal, way);
			float const height = port_shadow_dot(surface->normal, light) - surface->distance;
			float const t = fabsf(along) > 1e-6f ? (surface->distance - port_shadow_dot(surface->normal, from)) / along : -1.0f;
			float at[3];
			int inside = 1;
			if (!(t > least && t < 1.0f) || (height >= 0.0f && !surface->both_sides) || fabsf(height) >= radius)
				continue;
			for (k = 0; k < 3; k++)
				at[k] = from[k] + t * way[k];
			for (k = 0; k < surface->count && inside; k++)
			{
				float const *const a = port_level.corners[surface->corner[k]],
					*const b = port_level.corners[surface->corner[(k + 1) % surface->count]];
				float side = 0.0f;
				unsigned j;
				for (j = 0; j < 3; j++)
					side += surface->normal[j] * ((b[(j + 1) % 3] - a[(j + 1) % 3]) * (at[(j + 2) % 3] - a[(j + 2) % 3]) -
						(b[(j + 2) % 3] - a[(j + 2) % 3]) * (at[(j + 1) % 3] - a[(j + 1) % 3]));
				inside = side >= 0.0f;
			}
			if (inside && port_level_away(surface, light) >= PORT_LAMP_HOUSING)
				return 1;
		}
	}
	return 0;
}

static int port_dark_triangle(struct port_dark_job const *job, float const (*c)[3])
{
	float normal[3], longest = 0.0f, length;
	unsigned j, k, n, m, steps;
	int away = job->turned;
	for (j = 0; j < 3; j++)
	{
		unsigned const a = (j + 1) % 3, b = (j + 2) % 3;
		float along = 0.0f;
		normal[j] = (c[1][a] - c[0][a]) * (c[2][b] - c[0][b]) - (c[1][b] - c[0][b]) * (c[2][a] - c[0][a]);
		for (k = 0; k < 3; k++)
			along += (c[j][k] - c[a][k]) * (c[j][k] - c[a][k]);
		longest = fmaxf(longest, along);
	}
	length = sqrtf(port_shadow_dot(normal, normal));
	if (!(length > 1e-9f))
		return 1;
	for (j = 0; j < 3 && away; j++)
	{
		float const way[3] = { job->light[0] - c[j][0], job->light[1] - c[j][1], job->light[2] - c[j][2] };
		away = port_shadow_dot(normal, way) < PORT_DARK_AWAY * length * sqrtf(port_shadow_dot(way, way));
	}
	if (away)
		return 1;
	longest = sqrtf(longest) / PORT_DARK_APART;
	if (!(longest < PORT_DARK_MOST))
		return 0;
	steps = (unsigned)longest + 1;
	for (n = 0; n <= steps; n++)
		for (m = 0; n + m <= steps; m++)
		{
			float at[3], way[3];
			for (k = 0; k < 3; k++)
			{
				at[k] = ((float)n * c[0][k] + (float)m * c[1][k] + (float)(steps - n - m) * c[2][k]) / (float)steps;
				way[k] = job->light[k] - at[k];
			}
			if (port_shadow_dot(way, way) < job->radius * job->radius && !port_dark_blocked(at, job->light, job->radius))
				return 0;
		}
	return 1;
}

static void *port_dark_thread(void *unused)
{
	(void)unused;
#ifdef __APPLE__
	pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#endif
	pthread_mutex_lock(&port_dark.lock);
	for (;;)
	{
		struct port_dark_job *job = NULL;
		unsigned i, lit = 0;
		for (i = 0; i < PORT_DARK_JOBS && !job; i++)
			if (port_dark_jobs[i].state == 1)
				job = &port_dark_jobs[i];
		if (!job || port_dark.stop)
		{
			port_dark.busy = 0;
			pthread_cond_broadcast(&port_dark.more);
			pthread_cond_wait(&port_dark.more, &port_dark.lock);
			continue;
		}
		port_dark.busy = 1;
		pthread_mutex_unlock(&port_dark.lock);
		for (i = 0; i < job->count && !__atomic_load_n(&port_dark.stop, __ATOMIC_ACQUIRE); i++)
			if (!port_dark_triangle(job, (float const (*)[3])&job->at[3 * i]))
				memmove(&job->names[3 * lit++], &job->names[3 * i], 3 * sizeof(*job->names));
		pthread_mutex_lock(&port_dark.lock);
		job->lit = lit;
		job->state = 2;
	}
	return NULL;
}

/* The level goes: nothing of it is looked at any more, and all that was found out is forgotten */
static void port_dark_forget(void)
{
	unsigned i;
	if (port_dark.thread)
	{
		pthread_mutex_lock(&port_dark.lock);
		__atomic_store_n(&port_dark.stop, 1, __ATOMIC_RELEASE);
		while (port_dark.busy)
			pthread_cond_wait(&port_dark.more, &port_dark.lock);
		for (i = 0; i < PORT_DARK_JOBS; i++)
		{
			free(port_dark_jobs[i].names);
			port_dark_jobs[i].names = NULL;
			port_dark_jobs[i].state = 0;
		}
		port_dark.stop = 0;
		pthread_mutex_unlock(&port_dark.lock);
	}
	for (i = 0; port_dark.slots && i < PORT_DARK_SLOTS; i++)
		free(port_dark.slots[i].names);
	if (port_dark.slots)
		memset(port_dark.slots, 0, PORT_DARK_SLOTS * sizeof(*port_dark.slots));
	port_dark.want = 0;
}

/* once a picture: what the thread has found out */
static void port_dark_take(void)
{
	unsigned i;
	port_dark.given = 0;
	if (!port_dark.thread || pthread_mutex_trylock(&port_dark.lock))
		return;
	for (i = 0; i < PORT_DARK_JOBS; i++)
		if (port_dark_jobs[i].state == 2)
		{
			struct port_dark_job *const job = &port_dark_jobs[i];
			struct port_dark_slot *const slot = port_dark_state(job->key);
			if (slot)
			{
				free(slot->names);
				slot->names = NULL;
				slot->count = 3 * job->lit;
				slot->state = job->lit ? PORT_DARK_LIT : PORT_DARK_NONE;
				if (job->lit)
				{
					slot->names = realloc(job->names, slot->count * sizeof(*slot->names));
					job->names = slot->names ? NULL : job->names;
				}
			}
			free(job->names);
			job->names = NULL;
			job->state = 0;
		}
	pthread_mutex_unlock(&port_dark.lock);
}

static uint64_t port_dark_mix(uint64_t key, void const *from, size_t size)
{
	unsigned char const *bytes = from;
	while (size--)
		key = (key ^ *bytes++) * 0x100000001b3u;
	return key ^ key >> 29;
}

/* A draw from the vertex streams, which may be of a piece of the level by the lamp at hand: 0 if it gets nothing of it,
   else 1, with the triangles that do in place of all where they are known */
int port_stencil_shadow_some(D3DPRIMITIVETYPE *primitive, unsigned *some, uint16_t const **names)
{
	uint16_t const *const indices = *names;
	unsigned const count = *some;
	uint64_t key = 0xcbf29ce484222325u;
	unsigned i;
	struct port_dark_slot *slot;
	port_dark.want = 0;
	if (!(port_shadow_round_light.radius > 0.0f) || (port_shadow_round_light.in_the_open & 5) != 5 || !port_dark.piece || !indices ||
		!port_shadow_mode || *port_shadow_mode != PORT_MODE_LIGHT_COLOR || !port_level.whole || !port_level.leaves ||
		(*primitive != D3DPT_TRIANGLELIST && *primitive != D3DPT_TRIANGLESTRIP))
		return 1;
	key = port_dark_mix(key, port_shadow_round_light.at, sizeof(port_shadow_round_light.at));
	key = port_dark_mix(key, &port_shadow_round_light.radius, sizeof(float));
	key = port_dark_mix(key, &port_dark.piece, sizeof(port_dark.piece));
	key = port_dark_mix(key, &count, sizeof(count));
	key = port_dark_mix(key, port_graphics.streams[0], sizeof(port_graphics.streams[0]));
	for (i = 0; i < 12; i++)
		key = port_dark_mix(key, &indices[(size_t)i * (count - 1) / 11], sizeof(*indices));
	key += !key;
	if (!(slot = port_dark_state(key)))
		return 1;
	if (slot->state == PORT_DARK_NONE)
		return 0;
	if (slot->state == PORT_DARK_LIT && slot->names)
	{
		*primitive = D3DPT_TRIANGLELIST;
		*some = slot->count;
		*names = slot->names;
	}
	if (slot->state == PORT_DARK_UNKNOWN && port_dark.given < PORT_DARK_NEW)
	{
		port_dark.want = key;
		port_dark.indices = indices;
	}
	return 1;
}

/* The draw at hand is one that is not known yet: its triangles, back in the world, for the thread */
static void port_dark_give(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order, unsigned count)
{
	float const (*c)[4] = (float const (*)[4])port_graphics.vertex_constants;
	float const *const r[3] = { c[PORT_ROW_PROJECTION], c[PORT_ROW_PROJECTION + 1], c[PORT_ROW_PROJECTION + 3] };
	float back[3][3], eye[3] = { 0.0f, 0.0f, 0.0f }, over = 0.0f;
	DWORD const cull = D3D__RenderState[D3DRS_CULLMODE];
	struct port_dark_job *job = NULL;
	unsigned i, k, n;
	int side = 0;
	struct port_dark_slot *slot;
	uint64_t const key = port_dark.want;
	port_dark.want = 0;
	if (primitive != D3DPT_TRIANGLELIST && primitive != D3DPT_TRIANGLESTRIP)
		return;
	if (!port_dark.thread)
	{
		pthread_t thread;
		if (pthread_create(&thread, NULL, port_dark_thread, NULL))
			return;
		pthread_detach(thread);
		port_dark.thread = 1;
	}
	for (i = 0; i < PORT_DARK_JOBS && !job; i++)
		if (!__atomic_load_n(&port_dark_jobs[i].state, __ATOMIC_ACQUIRE))
			job = &port_dark_jobs[i];
	if (!job || !port_shadow_room((void **)&job->at, &job->room, 3 * count, sizeof(*job->at)))
		return;
	free(job->names);
	if (!(job->names = malloc(3 * count * sizeof(*job->names))))
		return;
	for (n = 0; n < 3; n++)
	{
		float const *const p = r[(n + 1) % 3], *const q = r[(n + 2) % 3];
		float const cross[3] = { p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0] };
		memcpy(back[n], cross, sizeof(cross));
		if (!n)
			over = port_shadow_dot(r[0], cross);
	}
	if (!(fabsf(over) > 0.0f))
		return;
	for (n = 0; n < 3; n++)
		for (k = 0; k < 3; k++)
		{
			back[n][k] /= over;
			eye[k] -= r[n][3] * back[n][k];
		}
	job->count = 0;
	for (i = 0; i + 2 < count; i += primitive == D3DPT_TRIANGLELIST ? 3 : 1)
	{
		unsigned const odd = primitive == D3DPT_TRIANGLESTRIP ? i & 1 : 0;
		unsigned const name[3] = { i, i + 1 + odd, i + 2 - odd };
		struct port_vertex_out const *v[3];
		float (*const at)[3] = &job->at[3 * job->count];
		float area;
		for (n = 0; n < 3; n++)
		{
			float from[3];
			v[n] = &vertices[order ? order[name[n]] : name[n]];
			job->names[3 * job->count + n] = port_dark.indices[name[n]];
			if (!(fabsf(v[n]->w) >= 0.05f) || !isfinite(v[n]->x) || !isfinite(v[n]->y))
				return;           /* (too close to the eye to tell its place: another time) */
			from[0] = (v[n]->x - c[PORT_ROW_WINDOW][3]) * v[n]->w / c[PORT_ROW_WINDOW][0] - r[0][3];
			from[1] = (v[n]->y - c[PORT_ROW_WINDOW + 1][3]) * v[n]->w / c[PORT_ROW_WINDOW + 1][1] - r[1][3];
			from[2] = v[n]->w - r[2][3];
			for (k = 0; k < 3; k++)
				at[n][k] = from[0] * back[0][k] + from[1] * back[1][k] + from[2] * back[2][k];
		}
		area = (v[1]->x - v[0]->x) * (v[2]->y - v[0]->y) - (v[1]->y - v[0]->y) * (v[2]->x - v[0]->x);
		/* (one that is plainly to be seen or plainly not tells which way all of them are turned) */
		if (!side && fabsf(area) > 4.0f && v[0]->w > 0.0f && v[1]->w > 0.0f && v[2]->w > 0.0f &&
			(cull == PORT_CULL_CLOCKWISE || cull == PORT_CULL_ANTICLOCKWISE))
		{
			int const front = !((cull == PORT_CULL_CLOCKWISE && area > 0.0f) || (cull == PORT_CULL_ANTICLOCKWISE && area < 0.0f));
			float out = 0.0f;
			for (k = 0; k < 3; k++)
			{
				unsigned const a = (k + 1) % 3, b = (k + 2) % 3;
				out += ((at[1][a] - at[0][a]) * (at[2][b] - at[0][b]) - (at[1][b] - at[0][b]) * (at[2][a] - at[0][a])) * (eye[k] - at[0][k]);
			}
			side = (out > 0.0f) == front ? 1 : -1;
		}
		job->count++;
	}
	for (i = 0; side < 0 && i < job->count; i++)
		for (k = 0; k < 3; k++)
		{
			float const other = job->at[3 * i + 1][k];
			job->at[3 * i + 1][k] = job->at[3 * i + 2][k];
			job->at[3 * i + 2][k] = other;
		}
	job->turned = side != 0;
	job->key = key;
	memcpy(job->light, port_shadow_round_light.at, sizeof(job->light));
	job->radius = PORT_DARK_REACH * port_shadow_round_light.radius;
	if ((slot = port_dark_state(key)))
		slot->state = PORT_DARK_ASKED;
	port_dark.given++;
	pthread_mutex_lock(&port_dark.lock);
	job->state = 1;
	pthread_cond_broadcast(&port_dark.more);
	pthread_mutex_unlock(&port_dark.lock);
}

int port_stencil_shadow_draw(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order,
	unsigned count)
{
	if (passing.drawing || !port_shadow_mode || port_shadow_marked)
		return PORT_STENCIL_SHADOW_NONE;
	if (port_sunless_on)
		return port_sunless_draw();
	if ((passing.waiting || port_shadow_works_waiting) && !(*port_shadow_view & PORT_VIEW_OBJECT_SHADOW))
		port_stencil_shadow_objects_end();
	if ((*port_shadow_view & (PORT_VIEW_CASTS_SHADOW | PORT_VIEW_OBJECT_SHADOW | PORT_VIEW_FULL_MAP)) ==
		(PORT_VIEW_CASTS_SHADOW | PORT_VIEW_FULL_MAP))
		return port_shadow_light_draw(primitive, vertices, order, count);
	if (port_shadow_round_light.radius > 0.0f && (*port_shadow_view & (PORT_VIEW_ALL_ROUND | PORT_VIEW_OBJECT_SHADOW)) ==
		PORT_VIEW_ALL_ROUND)
	{
		if (port_dark.want)
			port_dark_give(primitive, vertices, order, count);
		return port_shadow_round_draw();
	}
	if (!(*port_shadow_view & PORT_VIEW_OBJECT_SHADOW) || (*port_shadow_view & PORT_VIEW_FULL_MAP))
		return PORT_STENCIL_SHADOW_NONE;
	if (*port_shadow_mode == PORT_MODE_RECEIVERS)
	{
		return passing.counted ? PORT_STENCIL_SHADOW_TAKEN : PORT_STENCIL_SHADOW_NONE;
	}
	if (*port_shadow_mode != PORT_MODE_CASTERS)
		return PORT_STENCIL_SHADOW_NONE;
	/* (nothing of an object goes to the map, which is never cleared: port_stencil_shadow_clears) */
	{
		struct port_shadow_work *const whole = port_shadow_at;
		int const cut_out = shadow.cut_out;
		port_shadow_at = port_shadow_piece();
		shadow.cut_out = cut_out;
		if (!shadow.lost && (shadow.triangle_count || port_shadow_light(0)))
			port_shadow_part_take(primitive, vertices, order, count);
		port_shadow_at = whole;
	}
	return PORT_STENCIL_SHADOW_TAKEN;
}

void port_stencil_shadow_part(long cut_out, uint32_t object)
{
	port_shadow_pieces.name = object;
	shadow.cut_out = cut_out != 0;
}

int port_stencil_shadow_light_place(float at[3])
{
	float const (*c)[4] = (float const (*)[4])port_graphics.vertex_constants;
	shadow.ground.known = 0;
	memcpy(at, c[PORT_ROW_LIGHT], 3 * sizeof(*at));
	return isfinite(at[0]) && isfinite(at[1]) && isfinite(at[2]);
}

/* One plane that a shadow may end on, laid through what was found of the level and moved past the deepest of it. A far end
   that went up and down with the places rose out of rough ground between two of them, and the shadow lay there in pieces.
   With a clear step in the ground (a balcony, a cliff) a character's far end keeps to the places, or it would show on the
   floor below too. Under a vehicle nobody walks, and it ends as deep as the deepest */
#define PORT_GROUND_STEP 0.6f
#define PORT_GROUND_PAST 0.15f
#define PORT_GROUND_NONE 3.99f                   /* nothing found: k_shadow_ground_furthest in stencil_shadow_objects.cpp */
static int port_shadow_ground_even(void)
{
	enum { places = PORT_GROUND_SIDE * PORT_GROUND_SIDE };
	float at[places][3], rest[places], sum[3] = { 0.0f, 0.0f, 0.0f }, to_middle[3], on_middle, slope[2] = { 0.0f, 0.0f };
	float xx = 0.0f, xy = 0.0f, yy = 0.0f, xz = 0.0f, yz = 0.0f, over, deepest = -INFINITY;
	int i, k, n = 0, step;
	for (k = 0; k < 3; k++)
		to_middle[k] = shadow.ground.middle[k] - shadow.light[k];
	on_middle = port_shadow_dot(to_middle, shadow.ground.forward);
	if (!(on_middle > 0.001f))
		return 0;
	for (i = 0; i < places; i++)
	{
		float const depth = shadow.ground.depths[i], wider = 1.0f + depth / on_middle;
		if (depth >= PORT_GROUND_NONE)
			continue;
		at[n][0] = shadow.ground.reach * (2.0f * (i % PORT_GROUND_SIDE) / (PORT_GROUND_SIDE - 1) - 1.0f) * wider;
		at[n][1] = shadow.ground.reach * (2.0f * (i / PORT_GROUND_SIDE) / (PORT_GROUND_SIDE - 1) - 1.0f) * wider;
		at[n][2] = depth;
		for (k = 0; k < 3; k++)
			sum[k] += at[n][k];
		n++;
	}
	if (n < 3 || (n < places && !shadow.vehicle))
		return 0;
	for (k = 0; k < 3; k++)
		sum[k] /= n;
	for (i = 0; i < n; i++)
	{
		float const x = at[i][0] - sum[0], y = at[i][1] - sum[1], z = at[i][2] - sum[2];
		xx += x * x, xy += x * y, yy += y * y, xz += x * z, yz += y * z;
	}
	over = xx * yy - xy * xy;
	if (over > 1.0e-4f * (xx * yy + 1.0e-6f))
	{
		slope[0] = (xz * yy - yz * xy) / over;
		slope[1] = (yz * xx - xz * xy) / over;
		/* (no steeper to the light than about 65 degrees) */
		over = sqrtf(slope[0] * slope[0] + slope[1] * slope[1]);
		if (over > 2.1f)
			slope[0] *= 2.1f / over, slope[1] *= 2.1f / over;
	}
	for (i = 0; i < n; i++)
	{
		float const r = at[i][2] - slope[0] * at[i][0] - slope[1] * at[i][1];
		for (k = i; k > 0 && rest[k - 1] > r; k--)
			rest[k] = rest[k - 1];
		rest[k] = r;
	}
	for (i = 1, step = 0; i < n; i++)
		step |= rest[i] - rest[i - 1] > PORT_GROUND_STEP;
	if (step)
	{
		if (!shadow.vehicle)
			return 0;
		slope[0] = slope[1] = 0.0f;
		for (i = 0; i < n; i++)
			deepest = fmaxf(deepest, at[i][2]);
	}
	else
		deepest = rest[n - 1];
	for (k = 0; k < 3; k++)
		shadow.ground.across[k] = shadow.ground.forward[k] - slope[0] * shadow.ground.right[k] - slope[1] * shadow.ground.up[k];
	shadow.ground.across_at = deepest + shadow.ground.past + port_shadow_dot(shadow.ground.across, to_middle);
	return 1;
}

void port_stencil_shadow_ground(float const middle[3], float const forward[3], float const right[3], float const up[3],
	float reach, float const depths[PORT_GROUND_SIDE * PORT_GROUND_SIDE], float thin)
{
	/* (through a thin floor the shadow showed from below: the depths have 0.02 past it already) */
	shadow.ground.past = fminf(PORT_GROUND_PAST, fmaxf(0.6f * thin - 0.02f, 0.02f));
	shadow.ground.known = reach > 0.0f;
	memcpy(shadow.ground.middle, middle, sizeof(shadow.ground.middle));
	memcpy(shadow.ground.forward, forward, sizeof(shadow.ground.forward));
	memcpy(shadow.ground.right, right, sizeof(shadow.ground.right));
	memcpy(shadow.ground.up, up, sizeof(shadow.ground.up));
	memcpy(shadow.ground.depths, depths, sizeof(shadow.ground.depths));
	shadow.ground.reach = reach;
	shadow.ground.even = shadow.ground.known ? -1 : 0;       /* (its light is not known yet) */
}

/* How many times as far from the light as the corner its far end is. With the level known, it is a little past the deepest
   of the four places around the corner */
#define PORT_GROUND_EVEN 0.02f
#define PORT_GROUND_LEDGE 0.5f
#define PORT_FLYER_REACH 60.0f
static float port_shadow_further(struct port_shadow_corner const *corner)
{
	if (shadow.flies && !shadow.whole)
		return 1.0f + PORT_FLYER_REACH * shadow.unit / corner->key[2];
	float const most = shadow.far_end > corner->key[2] ? shadow.far_end / corner->key[2] : 1.0f;
	float to_middle[3], to_corner[3], across[3], on_middle, on_corner, place[2], deepest = 0.0f, least = INFINITY;
	float const *four;
	int k, x, y;
	if (!shadow.ground.known || shadow.whole)
		return most;
	if (shadow.ground.even < 0)
		shadow.ground.even = port_shadow_ground_even();
	for (k = 0; k < 3; k++)
	{
		to_middle[k] = shadow.ground.middle[k] - shadow.light[k];
		to_corner[k] = corner->at[k] - shadow.light[k];
	}
	if (shadow.ground.even)
	{
		float const on = port_shadow_dot(shadow.ground.across, to_corner);
		float const further = on > 0.15f * sqrtf(port_shadow_dot(shadow.ground.across, shadow.ground.across) *
			port_shadow_dot(to_corner, to_corner)) ? shadow.ground.across_at / on : most;
		return further < 1.0f ? 1.0f : further < most ? further : most;
	}
	on_middle = port_shadow_dot(to_middle, shadow.ground.forward);
	on_corner = port_shadow_dot(to_corner, shadow.ground.forward);
	if (!(on_middle > 0.001f) || !(on_corner > 0.001f))
		return most;
	for (k = 0; k < 3; k++)
		across[k] = to_corner[k] * on_middle / on_corner - to_middle[k];
	place[0] = port_shadow_dot(across, shadow.ground.right);
	place[1] = port_shadow_dot(across, shadow.ground.up);
	for (k = 0; k < 2; k++)
	{
		place[k] = (place[k] / shadow.ground.reach + 1.0f) * 0.5f * (PORT_GROUND_SIDE - 1);
		place[k] = place[k] > 0.0f ? place[k] < PORT_GROUND_SIDE - 1.001f ? place[k] : PORT_GROUND_SIDE - 1.001f : 0.0f;
	}
	for (y = (int)place[1]; y <= (int)place[1] + 1; y++)
		for (x = (int)place[0]; x <= (int)place[0] + 1; x++)
		{
			deepest = fmaxf(deepest, shadow.ground.depths[y * PORT_GROUND_SIDE + x]);
			least = fminf(least, shadow.ground.depths[y * PORT_GROUND_SIDE + x]);
		}
	/* On an even floor the depth between the four is known. The deepest of them would lead the shadow through a balcony's
	   floor and out below. At a ledge one of the four is past it, and the nearest is taken */
	four = &shadow.ground.depths[(int)place[1] * PORT_GROUND_SIDE + (int)place[0]];
	if (fabsf(four[0] + four[PORT_GROUND_SIDE + 1] - four[1] - four[PORT_GROUND_SIDE]) < PORT_GROUND_EVEN)
		deepest = four[0] + (place[0] - (int)place[0]) * (four[1] - four[0]) +
			(place[1] - (int)place[1]) * (four[PORT_GROUND_SIDE] - four[0]);
	else if (deepest - least > PORT_GROUND_LEDGE)
		deepest = shadow.ground.depths[(int)(place[1] + 0.5f) * PORT_GROUND_SIDE + (int)(place[0] + 0.5f)];
	deepest = (on_middle + deepest) / on_corner;
	return deepest < 1.0f ? 1.0f : deepest < most ? deepest : most;
}

/* The rows and the window that the volume at hand is seen with, from the device. (The window may still be the small map's
   when the rows are the object's) */
static void port_shadow_rows_keep(void)
{
	memcpy(shadow.constants, port_graphics.vertex_constants, sizeof(shadow.constants));
}

static void port_shadow_window_keep(void)
{
	shadow.window = port_graphics.viewport;
	shadow.guard = port_guard;
}

/* a point of the world in the picture, as the game's vertex programs place it */
static void port_shadow_vertex(float const at[3], struct port_vertex_out *out)
{
	float const (*c)[4] = (float const (*)[4])shadow.constants;
	float place[4];
	int i;
	for (i = 0; i < 4; i++)
		place[i] = port_shadow_dot(c[PORT_ROW_PROJECTION + i], at) + c[PORT_ROW_PROJECTION + i][3];
	/* (a point beside the eye has no place in the window. A nearest one stands for it until the cut at the near plane, which
	   goes back to the products x * w and y * w) */
	if (fabsf(place[3]) < 1.0f)
		place[3] = place[3] < 0.0f ? -1.0f : 1.0f;
	memset(out, 0, sizeof(*out));
	out->x = place[0] * c[PORT_ROW_WINDOW][0] / place[3] + c[PORT_ROW_WINDOW][3];
	out->y = place[1] * c[PORT_ROW_WINDOW + 1][1] / place[3] + c[PORT_ROW_WINDOW + 1][3];
	out->z = place[2] * c[PORT_ROW_WINDOW + 2][2] / place[3];
	out->w = place[3];
	out->fog = out->point_size = 1.0f;
}

/* The sides of the window that a vertex lies more than a pixel past, told in a way that holds behind the eye too: a
   triangle with all its corners past one of them touches no pixel */
enum { PORT_PAST_LEFT = 1, PORT_PAST_RIGHT = 2, PORT_PAST_TOP = 4, PORT_PAST_BOTTOM = 8, PORT_PAST_EYE = 16,
	PORT_PAST_ALL = 31, PORT_PAST_GUARD = 32 };     /* (the last: it lies where the graphics chip would cut a triangle) */
/* where a volume is cut before the eye, in the game's own measure of w: nothing is drawn as near as this */
#define PORT_CUT_NEAR 1.0f
static unsigned char port_shadow_mark(struct port_vertex_out const *v)
{
	D3DVIEWPORT8 const *const window = &shadow.window;
	float const left = (float)window->X - 1.0f, right = (float)window->X + (float)window->Width + 1.0f;
	float const top = (float)window->Y - 1.0f, bottom = (float)window->Y + (float)window->Height + 1.0f;
	int const guard = !(v->w >= PORT_CUT_NEAR && fabsf(v->x) <= shadow.guard && fabsf(v->y) <= shadow.guard) ? PORT_PAST_GUARD : 0;
	if (fabsf(v->w) <= 1.0f)              /* (held off the eye: its place is not its own) */
		return (unsigned char)guard;
	return (unsigned char)(guard | ((v->x - left) * v->w < 0.0f ? PORT_PAST_LEFT : 0) |
		((v->x - right) * v->w > 0.0f ? PORT_PAST_RIGHT : 0) | ((v->y - top) * v->w < 0.0f ? PORT_PAST_TOP : 0) |
		((v->y - bottom) * v->w > 0.0f ? PORT_PAST_BOTTOM : 0) | (v->w < 0.0f ? PORT_PAST_EYE : 0));
}

/* The eye is where x, y and w are all 0 */
static int port_shadow_eye(float eye[3])
{
	float const (*c)[4] = (float const (*)[4])shadow.constants;
	float const *const r[3] = { c[PORT_ROW_PROJECTION], c[PORT_ROW_PROJECTION + 1], c[PORT_ROW_PROJECTION + 3] };
	float over = 0.0f;
	unsigned k, n;
	eye[0] = eye[1] = eye[2] = 0.0f;
	for (n = 0; n < 3; n++)
	{
		float const *const p = r[(n + 1) % 3], *const q = r[(n + 2) % 3];
		float const cross[3] = { p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0] };
		if (!n)
			over = port_shadow_dot(r[0], cross);
		for (k = 0; k < 3; k++)
			eye[k] -= r[n][3] * cross[k];
	}
	if (!(fabsf(over) > 0.0f))
		return 0;
	for (k = 0; k < 3; k++)
		eye[k] /= over;
	return 1;
}

/* Whether the eye is well outside the volume. Then what lies in front of the picture's surfaces can be counted in place of
   what lies behind them, which is most of a volume: it goes on into the ground. The casters are in a ball, and the volume in
   the balls that it grows into on its way from the light, up to FAR times as far. The ball S times as far holds the eye if
   |eye - s middle| < s radius + margin, all from the light on: a quadratic in S that must stay above 0 */
#define PORT_EYE_MARGIN 0.25f
static int port_shadow_eye_outside(void)
{
	float low[3] = { INFINITY, INFINITY, INFINITY }, high[3] = { -INFINITY, -INFINITY, -INFINITY };
	float eye[3], middle[3], radius, far = 1.0f, a, b, d, s;
	unsigned i, k, n;
	if (shadow.level_corners != UINT32_MAX)
		return 0;
	if (!port_shadow_eye(eye))
		return 0;
	for (i = 0; i < shadow.corner_count; i++)
	{
		struct port_shadow_corner const *const corner = &shadow.corners[i];
		if (!corner->number)
			continue;
		far = fmaxf(far, port_shadow_further(corner));
		for (k = 0; k < 3; k++)
		{
			low[k] = fminf(low[k], corner->at[k]);
			high[k] = fmaxf(high[k], corner->at[k]);
		}
	}
	for (k = 0; k < 3; k++)
	{
		eye[k] -= shadow.light[k];
		middle[k] = 0.5f * (low[k] + high[k]) - shadow.light[k];
		low[k] = 0.5f * (high[k] - low[k]);
	}
	radius = sqrtf(port_shadow_dot(low, low));
	a = port_shadow_dot(middle, middle) - radius * radius;
	b = -2.0f * (port_shadow_dot(eye, middle) + radius * PORT_EYE_MARGIN);
	d = port_shadow_dot(eye, eye) - PORT_EYE_MARGIN * PORT_EYE_MARGIN;
	if (!isfinite(a) || !isfinite(b) || !isfinite(d) || !isfinite(far))
		return 0;
	s = a > 0.0f ? -b / (2.0f * a) : 1.0f;
	s = s < 1.0f ? 1.0f : s > far ? far : s;
	return a * s * s + b * s + d > 0.0f && a + b + d > 0.0f && a * far * far + b * far + d > 0.0f;
}

/* In a cutscene's close-up the eye can be in a character's own round. Lit from behind, the shadow then lies over the lens
   and all that is near it, a black box. The console's shadows go on the ground alone */
#define PORT_CLOSE_UP_LARGEST 0.6f     /* a character, not what one rides in */
/* Is the eye inside a craft: are there walls on nearly all sides of it? A cutscene lights those within as if the hull let the
   light through, and with the hull's shadow on them they were black */
#define PORT_ENCLOSED_WAYS 14
#define PORT_ENCLOSED_LEAST 11             /* (a craft may be open at the back) */
static int port_shadow_eye_enclosed(float const eye[3])
{
	int way, hits = 0;
	for (way = 0; way < PORT_ENCLOSED_WAYS && hits + PORT_ENCLOSED_WAYS - way >= PORT_ENCLOSED_LEAST; way++)
	{
		/* (a little off the axes, or they would go along edges) */
		float const d[3] = {
			way < 6 ? (way / 2 == 0 ? (way & 1 ? -1.0f : 1.0f) : 0.03f) : (way & 1 ? -0.57f : 0.58f),
			way < 6 ? (way / 2 == 1 ? (way & 1 ? -1.0f : 1.0f) : 0.05f) : (way & 2 ? -0.59f : 0.57f),
			way < 6 ? (way / 2 == 2 ? (way & 1 ? -1.0f : 1.0f) : 0.04f) : ((way - 6) & 4 ? -0.58f : 0.56f) };
		unsigned i;
		for (i = 0; i < shadow.triangle_count + shadow.dark_count; i++)
		{
			uint32_t const *const t = i < shadow.triangle_count ? &shadow.triangles[3 * i] :
				&shadow.dark_triangles[3 * (i - shadow.triangle_count)];
			float const *const a = shadow.corners[t[0]].at, *const b = shadow.corners[t[1]].at, *const c = shadow.corners[t[2]].at;
			float const u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
			float const s[3] = { eye[0] - a[0], eye[1] - a[1], eye[2] - a[2] };
			float const p[3] = { d[1] * v[2] - d[2] * v[1], d[2] * v[0] - d[0] * v[2], d[0] * v[1] - d[1] * v[0] };
			float const q[3] = { s[1] * u[2] - s[2] * u[1], s[2] * u[0] - s[0] * u[2], s[0] * u[1] - s[1] * u[0] };
			float const whole = port_shadow_dot(u, p);
			if (whole != 0.0f)
			{
				float const x = port_shadow_dot(s, p) / whole, y = port_shadow_dot(d, q) / whole;
				if (x >= 0.0f && y >= 0.0f && x + y <= 1.0f && port_shadow_dot(v, q) / whole > 0.0f)
				{
					hits++;
					break;
				}
			}
		}
	}
	return hits >= PORT_ENCLOSED_LEAST;
}

/* Whether the camera of the last picture was inside a craft of a cutscene, and of this one. With the little that is left on a
   body's own shaded side, a marine sitting in a Pelican was black */
static int port_eye_in_craft, port_eye_in_craft_next;
#define PORT_SHADOW_LEFT_IN_CRAFT 178     /* (of 255, as in Cairo's cutscenes) */

static int port_shadow_eye_within(void)
{
	float low[3] = { INFINITY, INFINITY, INFINITY }, high[3] = { -INFINITY, -INFINITY, -INFINITY };
	float eye[3], to[3], half[3], radius_squared;
	unsigned i, k;
	/* (the player's own body is not in the picture, and its shadow stays) */
	/* (in play a crowding ally would lose the shadow and get it back a step later) */
	if (!shadow.in_cutscene || shadow.unseen || shadow.level_corners != UINT32_MAX || !port_shadow_eye(eye))
		return 0;
	for (i = 0; i < shadow.corner_count; i++)
		if (shadow.corners[i].number)
			for (k = 0; k < 3; k++)
			{
				low[k] = fminf(low[k], shadow.corners[i].at[k]);
				high[k] = fmaxf(high[k], shadow.corners[i].at[k]);
			}
	for (k = 0; k < 3; k++)
	{
		half[k] = 0.5f * (high[k] - low[k]);
		to[k] = eye[k] - 0.5f * (high[k] + low[k]);
	}
	radius_squared = port_shadow_dot(half, half);
	if (radius_squared > 1.0f && fabsf(to[0]) < half[0] && fabsf(to[1]) < half[1] && fabsf(to[2]) < half[2])
	{
		int const enclosed = port_shadow_eye_enclosed(eye);
		if (enclosed && shadow.vehicle)
			port_eye_in_craft_next = 1;
		return enclosed;
	}
	return !shadow.keeps_dark_side && radius_squared <= PORT_CLOSE_UP_LARGEST * PORT_CLOSE_UP_LARGEST &&
		port_shadow_dot(to, to) < radius_squared;
}

/* The volume of the triangles kept. Their corner number n is vertex 2 n - 2, and the same at the far end 2 n - 1 */
static int port_shadow_volume(void)
{
	unsigned i, k, sides = 0;
	unsigned *order;
	for (i = 0; i < shadow.edge_count; i++)
		sides += (unsigned)abs(shadow.edges[i].times);
	shadow.vertex_count = shadow.own_vertices = 2 * shadow.lit_count;
	shadow.order_count = 6 * (shadow.triangle_count + sides);
	if (!port_shadow_room((void **)&shadow.vertices, &shadow.vertex_room, shadow.vertex_count,
			sizeof(*shadow.vertices)) ||
		!port_shadow_room((void **)&shadow.order, &shadow.order_room, 3 * shadow.order_count, sizeof(*shadow.order)) ||
		!port_shadow_room((void **)&shadow.marks, &shadow.mark_room, shadow.vertex_count, sizeof(*shadow.marks)))
		return 0;
	for (i = 0; i < shadow.corner_count; i++)
	{
		struct port_shadow_corner const *const corner = &shadow.corners[i];
		float const further = i >= shadow.level_corners ? PORT_LEVEL_FAR : port_shadow_further(corner);
		float const nearer = 1.0f + corner->behind * shadow.unit / corner->key[2];
		unsigned const at = corner->number ? 2 * (corner->number - 1) : 0;
		float near_end[3], end[3];
		if (!corner->number)
			continue;
		for (k = 0; k < 3; k++)
		{
			near_end[k] = shadow.light[k] + (corner->at[k] - shadow.light[k]) * nearer;
			end[k] = shadow.light[k] + (corner->at[k] - shadow.light[k]) * (further > nearer ? further : nearer);
		}
		port_shadow_vertex(near_end, &shadow.vertices[at]);
		port_shadow_vertex(end, &shadow.vertices[at + 1]);
	}
	order = shadow.order;
	for (i = 0; i < shadow.triangle_count; i++)
	{
		uint32_t const *const t = &shadow.triangles[3 * i];
		unsigned const n0 = 2 * shadow.corners[t[0]].number - 2, n1 = 2 * shadow.corners[t[1]].number - 2,
			n2 = 2 * shadow.corners[t[2]].number - 2;
		unsigned const both[6] = { n0, n1, n2, n0 + 1, n2 + 1, n1 + 1 };
		memcpy(order, both, sizeof(both));
		order += 6;
	}
	for (i = 0; i < shadow.edge_count; i++)
	{
		struct port_shadow_edge const *const e = &shadow.edges[i];
		unsigned const from = 2 * shadow.corners[e->times > 0 ? e->from : e->to].number - 2,
			to = 2 * shadow.corners[e->times > 0 ? e->to : e->from].number - 2;
		unsigned const side[6] = { from, from + 1, to, to, from + 1, to + 1 };
		for (k = 0; k < (unsigned)abs(e->times); k++, order += 6)
			memcpy(order, side, sizeof(side));
	}
	shadow.outside = port_shadow_eye_outside();
	shadow.close_up = port_shadow_eye_within();
	return 1;
}

/* what a shadow of this step leaves of the colors */
static float port_shadow_left_on(float left, int step)
{
	return 1.0f - (1.0f - (left > 0.0f ? left : PORT_SHADOW_LEFT_OWN / 255.0f)) * (float)step / PORT_SHADOW_STEPS;
}

/* The bodies of a picture, by how large they are in it, and what their shade leaves: a volume does not know on whom it falls */
static struct { float weight, sum; } port_shadow_bodies;
static float port_shadow_left_own(int step)
{
	return port_shadow_left_on(port_shadow_bodies.weight > 0.0f ? port_shadow_bodies.sum / port_shadow_bodies.weight : 0.0f, step);
}

static float port_shadow_left(int step)
{
	return 1.0f - (1.0f - PORT_SHADOW_LEFT / 255.0f) * (float)step / PORT_SHADOW_STEPS;
}

/* The object's triangles that turn away from the light, kept with what is left of the colors at each corner. Those that
   face away are among them: the volume begins a little behind the lit side and leaves a strip of them out. They are
   drawn once the volumes of all objects are in the stencil. A little nearer to the eye than the object, or it would hide
   them here and there: moved along the line to the eye, so that they stay where they are in the window */
#define PORT_SOFT_NEARER 0.002f
/* Whether the eye sees the back of a triangle that faces away from the light: the lining of a jacket, say. The game does not
   draw it, and moved nearer it would come through the cloth */
static int port_shadow_back_seen(uint32_t const triangle[3], float const eye[3])
{
	float const *const a = shadow.corners[triangle[0]].at, *const b = shadow.corners[triangle[1]].at,
		*const c = shadow.corners[triangle[2]].at;
	return port_shadow_facing(a, b, c, shadow.light) * port_shadow_facing(a, b, c, eye) > 0.0f;
}
static void port_shadow_soften(void)
{
	float eye[3];
	int const eye_known = port_shadow_eye(eye);
	unsigned i, k, first = shadow.soft_count;
	if (shadow.unseen || !port_shadow_room((void **)&shadow.soft, &shadow.soft_room, first + shadow.corner_count,
			sizeof(*shadow.soft)) ||
		!port_shadow_room((void **)&shadow.soft_order, &shadow.soft_order_room, shadow.soft_order_count +
			3 * (shadow.triangle_count + shadow.dark_count), sizeof(*shadow.soft_order)))
		return;
	if (shadow.keeps_dark_side)
	{
		/* (these are marked in the stencil and not drawn) */
		for (i = 0; i < shadow.corner_count; i++)
		{
			port_shadow_vertex(shadow.corners[i].at, &shadow.soft[first + i]);
			shadow.soft[first + i].w *= 1.0f - PORT_SOFT_NEARER;
		}
		shadow.soft_count += shadow.corner_count;
		for (i = 0; i < shadow.dark_count; i++)
			for (k = 0; k < 3 && !(eye_known && port_shadow_back_seen(&shadow.dark_triangles[3 * i], eye)); k++)
				shadow.soft_order[shadow.soft_order_count++] = first + shadow.dark_triangles[3 * i + k];
		return;
	}
	for (i = 0; i < shadow.corner_count; i++)
	{
		struct port_shadow_corner const *const corner = &shadow.corners[i];
		struct port_vertex_out *const out = &shadow.soft[first + i];
		float way[3], long_normal, long_way, part;
		for (k = 0; k < 3; k++)
			way[k] = shadow.light[k] - corner->at[k];
		long_normal = sqrtf(port_shadow_dot(corner->normal, corner->normal));
		long_way = sqrtf(port_shadow_dot(way, way));
		part = long_normal > 0.0f && long_way > 0.0f ? port_shadow_dot(corner->normal, way) / (long_normal * long_way) : 0.0f;
		part = (PORT_SOFT_NONE - part) / (PORT_SOFT_NONE - PORT_SOFT_FULL);
		part = part < 0.0f ? 0.0f : part > 1.0f ? 1.0f : part * part * (3.0f - 2.0f * part);
		port_shadow_vertex(corner->at, out);
		out->w *= 1.0f - PORT_SOFT_NEARER;
		out->point_size = corner->sheer ? 2.0f : 1.0f;     /* (read by port_shadow_floating; triangles have no size) */
		part = 1.0f - part * (1.0f - port_shadow_left_on(shadow.own_left, shadow.step));
		out->color[0] = out->color[1] = out->color[2] = part;
		out->color[3] = 1.0f;
	}
	shadow.soft_count += shadow.corner_count;
	if (port_shadow_room((void **)&shadow.skin, &shadow.skin_room, shadow.skin_count + 3 * (shadow.triangle_count + shadow.dark_count),
			sizeof(*shadow.skin)))
		for (i = 0; i < shadow.triangle_count + shadow.dark_count; i++)
		{
			uint32_t const *const t = i < shadow.triangle_count ? &shadow.triangles[3 * i] :
				&shadow.dark_triangles[3 * (i - shadow.triangle_count)];
			for (k = 0; k < 3 && !(i >= shadow.triangle_count && eye_known && port_shadow_back_seen(t, eye)); k++)
				shadow.skin[shadow.skin_count++] = first + t[k];
		}
	for (i = 0; i < shadow.triangle_count + shadow.dark_count; i++)
	{
		uint32_t const *const t = i < shadow.triangle_count ? &shadow.triangles[3 * i] :
			&shadow.dark_triangles[3 * (i - shadow.triangle_count)];
		unsigned const at[3] = { first + t[0], first + t[1], first + t[2] };
		if (i >= shadow.triangle_count && eye_known && port_shadow_back_seen(t, eye))
			continue;
		if (shadow.soft[at[0]].color[0] + shadow.soft[at[1]].color[0] + shadow.soft[at[2]].color[0] > 2.98f)
			continue;
		memcpy(shadow.soft_order + shadow.soft_order_count, at, sizeof(at));
		shadow.soft_order_count += 3;
	}
}

/* the states this file sets, and the game's meanwhile */
static struct { D3DRENDERSTATETYPE state; DWORD kept; } port_shadow_states[] = {
	{ D3DRS_STENCILENABLE, 0 }, { D3DRS_STENCILFUNC, 0 }, { D3DRS_STENCILREF, 0 }, { D3DRS_STENCILMASK, 0 },
	{ D3DRS_STENCILWRITEMASK, 0 }, { D3DRS_STENCILFAIL, 0 }, { D3DRS_STENCILZFAIL, 0 }, { D3DRS_STENCILPASS, 0 },
	{ D3DRS_COLORWRITEENABLE, 0 }, { D3DRS_ZENABLE, 0 }, { D3DRS_ZWRITEENABLE, 0 }, { D3DRS_ZFUNC, 0 }, { D3DRS_ZBIAS, 0 },
	{ D3DRS_CULLMODE, 0 }, { D3DRS_ALPHATESTENABLE, 0 }, { D3DRS_ALPHABLENDENABLE, 0 }, { D3DRS_STIPPLEENABLE, 0 },
	{ D3DRS_SOLIDOFFSETENABLE, 0 }, { D3DRS_DEPTHCLIPCONTROL, 0 }, { D3DRS_TWOSIDEDLIGHTING, 0 },
	{ D3DRS_ALPHAFUNC, 0 }, { D3DRS_ALPHAREF, 0 }, { D3DRS_SRCBLEND, 0 }, { D3DRS_DESTBLEND, 0 }, { D3DRS_BLENDOP, 0 }, { D3DRS_BLENDCOLOR, 0 }, { D3DRS_FOGENABLE, 0 } };

static void port_shadow_states_keep(int keep)
{
	size_t i;
	for (i = 0; i < sizeof(port_shadow_states) / sizeof(port_shadow_states[0]); i++)
		if (keep)
			port_shadow_states[i].kept = D3D__RenderState[port_shadow_states[i].state];
		else
			D3D__RenderState[port_shadow_states[i].state] = port_shadow_states[i].kept;
}

/* The draws of the shadows read no texture. Those that the game's last draw left bound are taken away for them: where it
   is the picture itself, the device would copy the picture for each of our draws and break off its render pass */
static void port_shadow_textures_away(int away)
{
	static unsigned char kept[sizeof(port_graphics.textures)];
	if (away)
	{
		memcpy(kept, port_graphics.textures, sizeof(kept));
		memset(port_graphics.textures, 0, sizeof(kept));
	}
	else
		memcpy(port_graphics.textures, kept, sizeof(kept));
}

/* A triangle of the volume cut at the eye and at the guard lines, and what is left of it put into the list of its SIDE. Left to
   the graphics chip, the cuts of two triangles that share an edge end a hair apart, and light comes through between them.
   Here the new corner on an edge is always reckoned from the same one of its two ends, so both have the same */
struct port_cut_corner { float x, y, w; };          /* (x and y times w) */
static float port_cut_side(struct port_cut_corner const *c, int line)
{
	return line == 0 ? c->w - PORT_CUT_NEAR : line == 1 ? shadow.guard * c->w - c->x : line == 2 ? shadow.guard * c->w + c->x :
		line == 3 ? shadow.guard * c->w - c->y : shadow.guard * c->w + c->y;
}

static int port_cut_first(struct port_cut_corner const *a, struct port_cut_corner const *b)
{
	return a->x != b->x ? a->x < b->x : a->y != b->y ? a->y < b->y : a->w < b->w;
}

static void port_shadow_cut(unsigned const corner[3], int side)
{
	struct port_cut_corner lists[2][9], *in = lists[0], *out = lists[1], *other;
	unsigned first, i;
	int line, k, count = 3, made;
	for (k = 0; k < 3; k++)
	{
		struct port_vertex_out const *const v = &shadow.vertices[corner[k]];
		in[k].x = v->x * v->w;
		in[k].y = v->y * v->w;
		in[k].w = v->w;
	}
	for (line = 0; line < 5 && count >= 3; line++)
	{
		for (k = made = 0; k < count; k++)
		{
			struct port_cut_corner const *a = &in[k], *b = &in[(k + 1) % count], *swap;
			float from = port_cut_side(a, line), to = port_cut_side(b, line), part;
			if (from >= 0.0f)
				out[made++] = *a;
			if ((from >= 0.0f) == (to >= 0.0f))
				continue;
			if (port_cut_first(b, a))
			{
				swap = a, a = b, b = swap;
				part = from, from = to, to = part;
			}
			part = from / (from - to);
			out[made].x = a->x + part * (b->x - a->x);
			out[made].y = a->y + part * (b->y - a->y);
			out[made++].w = a->w + part * (b->w - a->w);
		}
		other = in, in = out, out = other;
		count = made;
	}
	if (count < 3 || !port_shadow_room((void **)&shadow.vertices, &shadow.vertex_room, shadow.vertex_count + count,
			sizeof(*shadow.vertices)) ||
		!port_shadow_room((void **)&shadow.cut[side], &shadow.cut_room[side], shadow.cut_count[side] + 3 * (count - 2),
			sizeof(*shadow.cut[side])))
		return;
	first = shadow.vertex_count;
	for (k = 0; k < count; k++)
	{
		struct port_vertex_out *const v = &shadow.vertices[shadow.vertex_count++];
		memset(v, 0, sizeof(*v));
		v->w = in[k].w > PORT_CUT_NEAR ? in[k].w : PORT_CUT_NEAR;
		v->x = in[k].x / v->w;
		v->y = in[k].y / v->w;
		v->fog = v->point_size = 1.0f;
	}
	for (i = 1; i + 1 < (unsigned)count; i++)
	{
		unsigned *const o = &shadow.cut[side][shadow.cut_count[side]];
		o[0] = first;
		o[1] = first + i;
		o[2] = first + i + 1;
		shadow.cut_count[side] += 3;
	}
}

/* The volume's triangles by the side they show, those that turn clockwise in the window second: each is drawn once, not
   twice with half of them left out. A corner behind the eye turns the window's area round. The two lists follow the
   order they are made from */
static void port_shadow_sides(void)
{
	unsigned *const counts = shadow.counts;
	unsigned *const lists[2] = { shadow.order + shadow.order_count, shadow.order + 2 * shadow.order_count };
	unsigned i, side;
	counts[0] = counts[1] = 0;
	shadow.cut_count[0] = shadow.cut_count[1] = 0;
	shadow.vertex_count = shadow.own_vertices;
	for (i = 0; i < shadow.vertex_count; i++)
		shadow.marks[i] = port_shadow_mark(&shadow.vertices[i]);
	for (i = 0; i < shadow.order_count; i += 3)
	{
		unsigned const *const o = &shadow.order[i];
		struct port_vertex_out const *const a = &shadow.vertices[o[0]], *const b = &shadow.vertices[o[1]],
			*const c = &shadow.vertices[o[2]];
		float const area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
		int const turned = (a->w < 0.0f) ^ (b->w < 0.0f) ^ (c->w < 0.0f);
		if (shadow.marks[o[0]] & shadow.marks[o[1]] & shadow.marks[o[2]] & PORT_PAST_ALL)
			continue;
		side = turned ? area < 0.0f : area > 0.0f;
		if ((shadow.marks[o[0]] | shadow.marks[o[1]] | shadow.marks[o[2]]) & PORT_PAST_GUARD)
		{
			port_shadow_cut(o, (int)side);
			continue;
		}
		memcpy(lists[side] + counts[side], o, 3 * sizeof(*o));
		counts[side] += 3;
	}
}


/* The volume drawn into these bits of the stencil: up where it is entered and down where it is left */
static void port_shadow_volume_draw(unsigned bits)
{
	int turn;
	unsigned const *const counts = shadow.counts;
	int const program = port_graphics.has_pixel_shader_program;
	port_shadow_states_keep(1);
	port_shadow_textures_away(1);
	D3D__RenderState[D3DRS_STENCILENABLE] = TRUE;
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
	D3D__RenderState[D3DRS_STENCILREF] = 0;
	D3D__RenderState[D3DRS_STENCILMASK] = 255;
	D3D__RenderState[D3DRS_STENCILWRITEMASK] = bits;
	D3D__RenderState[D3DRS_STENCILFAIL] = D3D__RenderState[D3DRS_STENCILPASS] = D3D__RenderState[D3DRS_STENCILZFAIL] =
		D3DSTENCILOP_KEEP;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
	D3D__RenderState[D3DRS_ZENABLE] = D3DZB_USEW;
	D3D__RenderState[D3DRS_ZWRITEENABLE] = FALSE;
	D3D__RenderState[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
	D3D__RenderState[D3DRS_ZBIAS] = 0;
	D3D__RenderState[D3DRS_ALPHATESTENABLE] = D3D__RenderState[D3DRS_ALPHABLENDENABLE] = FALSE;
	D3D__RenderState[D3DRS_STIPPLEENABLE] = D3D__RenderState[D3DRS_SOLIDOFFSETENABLE] = FALSE;
	D3D__RenderState[D3DRS_TWOSIDEDLIGHTING] = FALSE;
	D3D__RenderState[D3DRS_DEPTHCLIPCONTROL] = 0x10;        /* (held at the far plane, not left out) */
	port_graphics.has_pixel_shader_program = 0;
	passing.drawing = port_target_beside = port_target_uncut = 1;
	for (turn = 0; turn < 2; turn++)
	{
		D3D__RenderState[D3DRS_CULLMODE] = turn ? PORT_CULL_ANTICLOCKWISE : PORT_CULL_CLOCKWISE;
		D3D__RenderState[shadow.outside ? D3DRS_STENCILPASS : D3DRS_STENCILZFAIL] = turn != shadow.outside ?
			PORT_STENCIL_DOWN : PORT_STENCIL_UP;
		if (counts[turn])
			port_target_draw(D3DPT_TRIANGLELIST, shadow.vertices, shadow.vertex_count, shadow.vertex_room,
				shadow.order + (turn + 1) * shadow.order_count, counts[turn]);
		if (shadow.cut_count[turn])
			port_target_draw(D3DPT_TRIANGLELIST, shadow.vertices, shadow.vertex_count, shadow.vertex_room, shadow.cut[turn],
				shadow.cut_count[turn]);
	}
	passing.drawing = port_target_beside = port_target_uncut = 0;
	port_graphics.has_pixel_shader_program = program;
	port_shadow_textures_away(0);
	port_shadow_states_keep(0);
}

/* A part of the window grows by the volume at hand. A corner at the eye or behind it makes it the whole window */
static void port_shadow_part_of(struct port_vertex_out const *vertices, unsigned count, float low[2], float high[2])
{
	unsigned i;
	for (i = 0; i < count; i++)
	{
		struct port_vertex_out const *const v = &vertices[i];
		if (!(v->w > 1.0f))
		{
			low[0] = low[1] = -16.0f;
			high[0] = high[1] = 2048.0f;
			return;
		}
		low[0] = fminf(low[0], v->x - 2.0f);
		low[1] = fminf(low[1], v->y - 2.0f);
		high[0] = fmaxf(high[0], v->x + 2.0f);
		high[1] = fmaxf(high[1], v->y + 2.0f);
	}
}

static void port_shadow_part_add(float low[2], float high[2])
{
	port_shadow_part_of(shadow.vertices, shadow.vertex_count, low, high);
}

static void port_shadow_part_empty(float low[2], float high[2])
{
	low[0] = low[1] = 2048.0f;
	high[0] = high[1] = -16.0f;
}

/* a part of the window */
static void port_shadow_window_draw(float const low[2], float const high[2])
{
	static struct port_vertex_out at[4];
	static unsigned const order[6] = { 0, 1, 2, 2, 1, 3 };
	int i;
	if (!(low[0] < 2048.0f && low[1] < 2048.0f && high[0] > -16.0f && high[1] > -16.0f))
		return;
	memset(at, 0, sizeof(at));
	for (i = 0; i < 4; i++)
	{
		at[i].x = i & 1 ? fminf(high[0], 2048.0f) : fmaxf(low[0], -16.0f);
		at[i].y = i & 2 ? fminf(high[1], 2048.0f) : fmaxf(low[1], -16.0f);
		at[i].w = at[i].fog = at[i].point_size = 1.0f;
	}
	port_target_draw(D3DPT_TRIANGLELIST, at, 4, 4, order, 6);
}

/* The states that darken by a color, begun and ended */
static void port_shadow_dark_states(int on)
{
	static int program;
	if (!on)
	{
		passing.drawing = port_target_beside = 0;
		port_graphics.has_pixel_shader_program = program;
		port_shadow_textures_away(0);
		port_shadow_states_keep(0);
		return;
	}
	program = port_graphics.has_pixel_shader_program;
	port_shadow_states_keep(1);
	port_shadow_textures_away(1);
	D3D__RenderState[D3DRS_STENCILENABLE] = TRUE;
	D3D__RenderState[D3DRS_STENCILREF] = PORT_SHADOW_IS_DARK;
	D3D__RenderState[D3DRS_STENCILMASK] = D3D__RenderState[D3DRS_STENCILWRITEMASK] = 255;
	D3D__RenderState[D3DRS_STENCILFAIL] = D3D__RenderState[D3DRS_STENCILZFAIL] = D3DSTENCILOP_KEEP;
	D3D__RenderState[D3DRS_ZENABLE] = D3D__RenderState[D3DRS_ZWRITEENABLE] = FALSE;
	D3D__RenderState[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
	D3D__RenderState[D3DRS_ZBIAS] = 0;
	D3D__RenderState[D3DRS_CULLMODE] = 0;
	D3D__RenderState[D3DRS_ALPHATESTENABLE] = D3D__RenderState[D3DRS_STIPPLEENABLE] = FALSE;
	D3D__RenderState[D3DRS_SOLIDOFFSETENABLE] = D3D__RenderState[D3DRS_TWOSIDEDLIGHTING] = FALSE;
	D3D__RenderState[D3DRS_FOGENABLE] = FALSE;
	D3D__RenderState[D3DRS_DEPTHCLIPCONTROL] = 0x10;
	D3D__RenderState[D3DRS_ALPHABLENDENABLE] = TRUE;
	D3D__RenderState[D3DRS_SRCBLEND] = 0;
	D3D__RenderState[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
	port_graphics.has_pixel_shader_program = 0;
	passing.drawing = port_target_beside = 1;
}

/* What looks down has no light from above, and so no shadow of it. But a volume goes on a little past the floor that it falls
   on, and further where the floor ends in the middle of it: whoever stood below saw the shadows of what is on the floor
   above. So the count is taken away from the ceilings near the casters, once all volumes of a step are in the stencil */
#define PORT_CEILING_DOWN -0.5f
#define PORT_CEILING_REACH 6.0f            /* under a caster, along its light */
#define PORT_CEILING_NEARER 0.004f
static struct
{
	struct port_vertex_out *at;
	unsigned *order, *asked, count, room, order_count, order_room, asked_room, asked_count, look;
	int freed;                    /* those of the step at hand have it done */
} port_shadow_ceilings;

static void port_shadow_ceilings_free(void)
{
	if (!port_shadow_ceilings.order_count || port_shadow_ceilings.freed)
		return;
	port_shadow_ceilings.freed = 1;
	port_shadow_dark_states(1);
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
	D3D__RenderState[D3DRS_STENCILPASS] = PORT_STENCIL_ZERO;
	D3D__RenderState[D3DRS_STENCILWRITEMASK] = PORT_SHADOW_COUNT_BITS;
	D3D__RenderState[D3DRS_ALPHABLENDENABLE] = FALSE;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
	D3D__RenderState[D3DRS_ZENABLE] = D3DZB_USEW;
	port_target_draw(D3DPT_TRIANGLELIST, port_shadow_ceilings.at, port_shadow_ceilings.count, port_shadow_ceilings.room,
		port_shadow_ceilings.order, port_shadow_ceilings.order_count);
	port_shadow_dark_states(0);
}

/* The volumes that wait are all of one step: what lies in any of them is darkened, be it the level or a character, and is
   marked in the stencil. What a stronger shadow has darkened already is left as it is */
static void port_shadow_step_end(void)
{
	port_shadow_ceilings_free();
	port_shadow_ceilings.freed = 0;
	port_shadow_dark_states(1);
	/* what is dark already: only its mark stays */
	D3D__RenderState[D3DRS_STENCILFUNC] = PORT_COMPARE_LESS;
	D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_REPLACE;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
	port_shadow_window_draw(passing.step_part.low, passing.step_part.high);
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0x010101;
	D3D__RenderState[D3DRS_DESTBLEND] = D3DBLEND_CONSTANTCOLOR;
	/* characters: where the mark of one and a count are (less: IS_OWN < IS_OWN and a count), they are darkened less */
	D3D__RenderState[D3DRS_STENCILFUNC] = PORT_COMPARE_LESS;
	D3D__RenderState[D3DRS_STENCILREF] = PORT_SHADOW_IS_DARK | PORT_SHADOW_IS_OWN;
	D3D__RenderState[D3DRS_STENCILMASK] = PORT_SHADOW_IS_OWN | PORT_SHADOW_COUNT_BITS;
	D3D__RenderState[D3DRS_BLENDCOLOR] = (DWORD)(255.0f * port_shadow_left_own(passing.waiting_step) + 0.5f) * 0x010101u;
	port_shadow_window_draw(passing.step_part.low, passing.step_part.high);
	/* all else */
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_NOTEQUAL;
	D3D__RenderState[D3DRS_STENCILREF] = PORT_SHADOW_IS_DARK;
	D3D__RenderState[D3DRS_STENCILMASK] = PORT_SHADOW_COUNT_BITS;
	D3D__RenderState[D3DRS_BLENDCOLOR] = (DWORD)(255.0f * port_shadow_left(passing.waiting_step) + 0.5f) * 0x010101u;
	port_shadow_window_draw(passing.step_part.low, passing.step_part.high);
	port_shadow_dark_states(0);
	port_shadow_part_empty(passing.step_part.low, passing.step_part.high);
}

#define PORT_SOFT_FURTHER 0.008f
/* The shaded triangles of cut-out textures drawn again a little farther off. Where they still are in front of the picture,
   they float before it (the holes of the texture), and nothing is painted there */
static void port_shadow_floating(struct port_vertex_out const *at, unsigned const *order, unsigned count)
{
	static struct port_vertex_out *made;
	static unsigned *made_order, room, order_room;
	float const further = (1.0f + PORT_SOFT_FURTHER) / (1.0f - PORT_SOFT_NEARER);
	unsigned i, k, n = 0;
	if (!port_shadow_room((void **)&made, &room, 2 * count + PORT_SHADOW_SPARE, sizeof(*made)) ||
		!port_shadow_room((void **)&made_order, &order_room, count, sizeof(*made_order)))
		return;
	for (i = 0; i + 2 < count; i += 3)
		if (at[order[i]].point_size > 1.5f && at[order[i + 1]].point_size > 1.5f && at[order[i + 2]].point_size > 1.5f)
			for (k = 0; k < 3; k++, n++)
			{
				made[n] = at[order[i + k]];
				made[n].w *= further;
				made_order[n] = n;
			}
	if (n)
		port_target_draw(D3DPT_TRIANGLELIST, made, n, room, made_order, n);
}

/* The sides that keep their own shade are marked as dark before the first volume is darkened, so nothing is taken from them */
static void port_shadow_own_mark(void)
{
	int skin;
	/* first the sides that keep their own shade, as dark already; then the characters, to be darkened less */
	for (skin = 0; skin < 2; skin++)
	{
		unsigned const count = skin ? passing.skin_count : passing.own_order_count;
		if (!count)
			continue;
		port_shadow_part_of(skin ? passing.soft : passing.own, skin ? passing.soft_count : passing.own_count,
			passing.own_part.low, passing.own_part.high);
		port_shadow_dark_states(1);
		D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
		D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_REPLACE;
		D3D__RenderState[D3DRS_STENCILREF] = D3D__RenderState[D3DRS_STENCILWRITEMASK] = skin ? PORT_SHADOW_IS_OWN : PORT_SHADOW_IS_DARK;
		D3D__RenderState[D3DRS_ALPHABLENDENABLE] = FALSE;
		D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
		D3D__RenderState[D3DRS_ZENABLE] = D3DZB_USEW;
		if (skin)
			port_target_draw(D3DPT_TRIANGLELIST, passing.soft, passing.soft_count, passing.soft_room, passing.skin, count);
		else
			port_target_draw(D3DPT_TRIANGLELIST, passing.own, passing.own_count, passing.own_room, passing.own_order, count);
		port_shadow_dark_states(0);
	}
	passing.own_count = passing.own_order_count = passing.skin_count = 0;
}

/* triangles joined to a longer list of them */
static void port_shadow_join(struct port_vertex_out **at, unsigned *count, unsigned *room, unsigned **order,
	unsigned *order_count, unsigned *order_room)
{
	unsigned i;
	if (!port_shadow_room((void **)at, room, 2 * (*count + shadow.soft_count) + PORT_SHADOW_SPARE, sizeof(**at)) ||
		!port_shadow_room((void **)order, order_room, *order_count + shadow.soft_order_count, sizeof(**order)))
		return;
	memcpy(*at + *count, shadow.soft, shadow.soft_count * sizeof(*shadow.soft));
	for (i = 0; i < shadow.soft_order_count; i++)
		(*order)[*order_count + i] = shadow.soft_order[i] + *count;
	*count += shadow.soft_count;
	*order_count += shadow.soft_order_count;
}

/* All the objects' shadows are made: the last step's darkened, then the lit sides that turn away from the light, where no
   shadow lies, and the stencil goes back to 0 */
static void port_shadow_darken(void)
{
	int i;
	passing.waiting = 0;
	port_shadow_step_end();
	port_shadow_dark_states(1);
	if (passing.soft_order_count)
	{
		/* (what floats is marked as dark already, which the paint below leaves) */
		D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
		D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_REPLACE;
		D3D__RenderState[D3DRS_STENCILWRITEMASK] = PORT_SHADOW_IS_DARK;
		D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
		D3D__RenderState[D3DRS_ZENABLE] = D3DZB_USEW;
		port_shadow_part_of(passing.soft, passing.soft_count, passing.all_part.low, passing.all_part.high);
		port_shadow_floating(passing.soft, passing.soft_order, passing.soft_order_count);
		D3D__RenderState[D3DRS_STENCILWRITEMASK] = 255;
		D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_EQUAL;
		D3D__RenderState[D3DRS_STENCILREF] = 0;
		D3D__RenderState[D3DRS_STENCILMASK] = PORT_SHADOW_IS_DARK | PORT_SHADOW_COUNT_BITS;
		D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
		D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0x010101;
		D3D__RenderState[D3DRS_ZENABLE] = D3DZB_USEW;
		D3D__RenderState[D3DRS_DESTBLEND] = PORT_BLEND_SOURCE_COLOR;
		port_target_draw(D3DPT_TRIANGLELIST, passing.soft, passing.soft_count, passing.soft_room, passing.soft_order,
			passing.soft_order_count);
		D3D__RenderState[D3DRS_ZENABLE] = FALSE;
	}
	passing.soft_count = passing.soft_order_count = 0;
	port_shadow_bodies.weight = port_shadow_bodies.sum = 0.0f;
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
	D3D__RenderState[D3DRS_STENCILPASS] = PORT_STENCIL_ZERO;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
	for (i = 0; i < 2; i++)
	{
		passing.all_part.low[i] = fminf(passing.all_part.low[i], passing.own_part.low[i]);
		passing.all_part.high[i] = fmaxf(passing.all_part.high[i], passing.own_part.high[i]);
	}
	port_shadow_window_draw(passing.all_part.low, passing.all_part.high);
	port_shadow_part_empty(passing.all_part.low, passing.all_part.high);
	port_shadow_part_empty(passing.own_part.low, passing.own_part.high);
	port_shadow_dark_states(0);
}

/* The volumes of objects are made by threads of their own, one to a volume, while the game goes on to the next object. The
   game's thread draws them in their order when all objects are through (port_shadow_works_draw), and helps with those that
   nobody has begun. HALO2_PORT_SHADOW_THREADS says how many threads; with 0 it makes each itself */
static struct
{
	pthread_mutex_t lock;
	pthread_cond_t more;
	struct port_shadow_work *list[PORT_WORKS], *spare[PORT_WORKS + PORT_SHADOW_PIECES + 1];
	unsigned given, taken;        /* those of the list that are ready to be made, and those that somebody has begun */
	unsigned spare_count;
	int sleepers, threads;        /* threads: -1 before the first */
} port_shadow_works = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, { 0 }, { 0 }, 0, 0, 0, 0, -1 };

static void port_shadow_work_make(struct port_shadow_work *work)
{
	struct port_shadow_work *const before = port_shadow_at;
	unsigned corners, triangles;
	port_shadow_at = work;
	corners = shadow.corner_count;
	triangles = shadow.triangle_count;
	port_shadow_smooth();
	port_shadow_curve(0);
	shadow.made = shadow.triangle_count && !shadow.lost && port_shadow_volume();
	if (shadow.made)
	{
		port_shadow_sides();
		port_shadow_part_empty(shadow.part_low, shadow.part_high);
		port_shadow_part_add(shadow.part_low, shadow.part_high);
		/* (what follows is about the object, not its volume) */
		port_shadow_flat_again();
		shadow.corner_count = corners;
		shadow.triangle_count = triangles;
		port_shadow_soften();
	}
	port_shadow_at = before;
	__atomic_store_n(&work->done, 1, __ATOMIC_RELEASE);
}

static int port_shadow_fill_one(void)
{
	unsigned at = __atomic_load_n(&port_shadow_fills.taken, __ATOMIC_ACQUIRE);
	while ((int)(__atomic_load_n(&port_shadow_fills.given, __ATOMIC_ACQUIRE) - at) > 0)
	{
		struct port_shadow_fill const fill = port_shadow_fills.ring[at % PORT_FILLS];
		if (__atomic_compare_exchange_n(&port_shadow_fills.taken, &at, at + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
		{
			fill.run(&fill);
			__atomic_add_fetch(&port_shadow_fills.through, 1, __ATOMIC_ACQ_REL);
			return 1;
		}
	}
	return 0;
}

void port_stencil_shadow_fills_wait(void)
{
	while (port_shadow_fill_one())
		;
	while (__atomic_load_n(&port_shadow_fills.through, __ATOMIC_ACQUIRE) != port_shadow_fills.given)
		sched_yield();
}

/* the next that nobody has begun, or NULL */
static struct port_shadow_work *port_shadow_work_take(void)
{
	unsigned at = __atomic_load_n(&port_shadow_works.taken, __ATOMIC_ACQUIRE);
	while ((int)(__atomic_load_n(&port_shadow_works.given, __ATOMIC_ACQUIRE) - at) > 0)
	{
		struct port_shadow_work *const work = __atomic_load_n(&port_shadow_works.list[at % PORT_WORKS], __ATOMIC_ACQUIRE);
		if (__atomic_compare_exchange_n(&port_shadow_works.taken, &at, at + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
			return work;
	}
	return NULL;
}

static void *port_shadow_work_thread(void *unused)
{
	(void)unused;
#ifdef __APPLE__
	pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
	for (;;)
	{
		struct port_shadow_work *work = NULL;
		int look;
		for (look = 0; look < PORT_WORK_LOOKS && !(work = port_shadow_work_take()); look++)
			if (port_shadow_fill_one())
				look = 0;
		if (!work)
		{
			pthread_mutex_lock(&port_shadow_works.lock);
			__atomic_add_fetch(&port_shadow_works.sleepers, 1, __ATOMIC_SEQ_CST);
			while (!(work = port_shadow_work_take()) && __atomic_load_n(&port_shadow_fills.taken, __ATOMIC_SEQ_CST) ==
				__atomic_load_n(&port_shadow_fills.given, __ATOMIC_SEQ_CST))
				pthread_cond_wait(&port_shadow_works.more, &port_shadow_works.lock);
			__atomic_sub_fetch(&port_shadow_works.sleepers, 1, __ATOMIC_SEQ_CST);
			pthread_mutex_unlock(&port_shadow_works.lock);
		}
		if (!work)
			continue;
		fesetenv(&work->rounding);
		port_shadow_work_make(work);
	}
	return NULL;
}

static int port_shadow_work_threads(void)
{
	if (port_shadow_works.threads < 0)
	{
		char const *const v = getenv("HALO2_PORT_SHADOW_THREADS");
		long wanted = v && *v ? atol(v) : port_raster_processors() * 3 / 4;
		port_shadow_works.threads = 0;
		wanted = wanted > PORT_WORK_THREADS ? PORT_WORK_THREADS : wanted;
		while (port_shadow_works.threads < wanted)
		{
			pthread_t thread;
			if (pthread_create(&thread, NULL, port_shadow_work_thread, NULL))
				break;
			pthread_detach(thread);
			port_shadow_works.threads++;
		}
	}
	return port_shadow_works.threads;
}

static void port_shadow_work_wake(void)
{
	if (__atomic_load_n(&port_shadow_works.sleepers, __ATOMIC_SEQ_CST))
	{
		pthread_mutex_lock(&port_shadow_works.lock);
		pthread_cond_signal(&port_shadow_works.more);
		pthread_mutex_unlock(&port_shadow_works.lock);
	}
}

int port_stencil_shadow_fill(struct port_shadow_fill const *fill, size_t corner_floats)
{
	unsigned done = 0;
	if (!port_shadow_fills.open || !port_shadow_work_threads())
		return 0;
	while (done < fill->count)
	{
		struct port_shadow_fill *part;
		unsigned const some = fill->count - done < PORT_FILL_MOST ? fill->count - done : PORT_FILL_MOST;
		if (port_shadow_fills.given - __atomic_load_n(&port_shadow_fills.through, __ATOMIC_ACQUIRE) >= PORT_FILLS - PORT_WORK_THREADS)
			port_stencil_shadow_fills_wait();
		part = &port_shadow_fills.ring[port_shadow_fills.given % PORT_FILLS];
		*part = *fill;
		part->places = fill->places + done;
		part->corners = fill->corners + (size_t)done * 3 * corner_floats;
		part->count = some;
		done += some;
		__atomic_add_fetch(&port_shadow_fills.given, 1, __ATOMIC_SEQ_CST);
		port_shadow_work_wake();
	}
	return 1;
}

/* how many of the list wait to be drawn. (All of them are of one view: they are drawn before the next begins) */
static unsigned port_shadow_works_waiting;
static void port_shadow_works_draw(void);

static struct port_shadow_work *port_shadow_work_new(void)
{
	if (port_shadow_fills.through != port_shadow_fills.given)
		port_stencil_shadow_fills_wait();
	return port_shadow_works.spare_count ? port_shadow_works.spare[--port_shadow_works.spare_count] :
		port_shadow_memory(NULL, 0, sizeof(struct port_shadow_work));
}

/* The volume at hand is handed over, and another place taken for the next. (NEXT: that place, or NULL for one to be found) */
static void port_shadow_work_give(struct port_shadow_work *next)
{
	struct port_shadow_work *const work = port_shadow_at;
	work->done = work->made = 0;
	work->soft_count = work->soft_order_count = work->skin_count = 0;
	fegetenv(&work->rounding);
	if (!next && !(next = port_shadow_work_new()))
	{
		work->lost = 1;       /* (no shadow then) */
		return;
	}
	__atomic_store_n(&port_shadow_works.list[port_shadow_works.given % PORT_WORKS], work, __ATOMIC_RELEASE);
	port_shadow_works_waiting++;
	port_shadow_at = next;
	if (!port_shadow_work_threads())
	{
		port_shadow_works.taken = ++port_shadow_works.given;
		port_shadow_work_make(work);
	}
	else
	{
		__atomic_add_fetch(&port_shadow_works.given, 1, __ATOMIC_SEQ_CST);
		port_shadow_work_wake();
	}
}

/* the pieces are left as they are, and their places free for others */
static void port_shadow_pieces_leave(void)
{
	while (port_shadow_pieces.count)
		port_shadow_works.spare[port_shadow_works.spare_count++] = port_shadow_pieces.list[--port_shadow_pieces.count].work;
}

int port_stencil_shadow_ready(int32_t const *mode, uint32_t const *view_flags)
{
	int ready;
	if (!port_stencil_shadows_on())
		return 0;
	port_shadow_mode = mode;
	port_shadow_view = view_flags;
	ready = shadow.triangle_count && !shadow.lost;
	if (ready)
	{
		port_shadow_rows_keep();
		port_shadow_keep();
	}
	else
		port_shadow_empty();
	{
		struct port_shadow_work *const whole = port_shadow_at;
		unsigned i;
		for (i = 0; i < port_shadow_pieces.count; i++)
		{
			port_shadow_at = port_shadow_pieces.list[i].work;
			if (shadow.triangle_count && !shadow.lost)
			{
				port_shadow_rows_keep();
				port_shadow_keep();
				ready = 1;
			}
		}
		port_shadow_at = whole;
		if (!ready)
			port_shadow_pieces_leave();
	}
	/* (without a volume the object has no shadow: what would take it from the map is left out) */
	passing.counted = 1;
	return ready ? 1 : -1;
}

/* Whether a clear is that of the map for an object's shadow, which has no use here. To begin with the map and to come back
   for each object would make the graphics chip put the whole picture away and fetch it again */
int port_stencil_shadow_clears(void)
{
	return port_stencil_shadows_on() && port_shadow_mode && !passing.drawing && *port_shadow_mode == PORT_MODE_CASTERS &&
		(*port_shadow_view & (PORT_VIEW_OBJECT_SHADOW | PORT_VIEW_FULL_MAP)) == PORT_VIEW_OBJECT_SHADOW;
}

static int port_sun_step(void);
static void port_sun_cast(void);
static void port_sun_prepare(void);

/* Who stands in the shadow of something large: asked of the triangles that cast, for a wreck may have no other shape. One
   who does is all in the dark, and in weak light would be black (stencil_shadow_left_on_body). The answer is for the next
   picture, and goes from one to the other in some steps */
#define PORT_COVERED 64
#define PORT_COVERED_STEP 0.1f
#define PORT_COVERS_LEAST 1.0f             /* half of its longest side */
static struct { int32_t object; unsigned looked; float part; } port_shadow_covereds[PORT_COVERED];
static unsigned port_shadow_covered_looks;
static float port_shadow_covered(int32_t object)
{
	unsigned const at = (unsigned)object % PORT_COVERED;
	return port_shadow_covereds[at].object == object && port_shadow_covered_looks - port_shadow_covereds[at].looked < 3 ?
		port_shadow_covereds[at].part : 0.0f;
}
/* the shadow at hand falls on the place */
static int port_shadow_falls_on(float const place[3], float const to[3])
{
	unsigned i;
	for (i = 0; i < shadow.triangle_count; i++)
	{
		uint32_t const *const t = &shadow.triangles[3 * i];
		float const *const a = shadow.corners[t[0]].at, *const b = shadow.corners[t[1]].at, *const c = shadow.corners[t[2]].at;
		float const u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
		float const s[3] = { place[0] - a[0], place[1] - a[1], place[2] - a[2] };
		float const p[3] = { to[1] * v[2] - to[2] * v[1], to[2] * v[0] - to[0] * v[2], to[0] * v[1] - to[1] * v[0] };
		float const whole = port_shadow_dot(u, p), x = whole != 0.0f ? port_shadow_dot(s, p) / whole : -1.0f;
		if (x >= 0.0f && x <= 1.0f)
		{
			float const q[3] = { s[1] * u[2] - s[2] * u[1], s[2] * u[0] - s[0] * u[2], s[0] * u[1] - s[1] * u[0] };
			float const y = port_shadow_dot(to, q) / whole;
			if (y >= 0.0f && x + y <= 1.0f && port_shadow_dot(v, q) / whole > 0.0f)
				return 1;
		}
	}
	return 0;
}
static void port_shadow_covered_look(unsigned first, unsigned end)
{
	struct port_shadow_work *const before = port_shadow_at, *large[16];
	unsigned n, k, i, count = 0, bodies = 0;
	for (n = first; n != end; n++)
	{
		port_shadow_at = port_shadow_works.list[n % PORT_WORKS];
		bodies += shadow.made && shadow.body >= 0;
	}
	/* (this is run for other lights as well, without the bodies) */
	port_shadow_covered_looks += bodies > 0;
	for (n = first; bodies && n != end && count < 16; n++)
	{
		float low[3] = { INFINITY, INFINITY, INFINITY }, high[3] = { -INFINITY, -INFINITY, -INFINITY };
		port_shadow_at = port_shadow_works.list[n % PORT_WORKS];
		if (!shadow.made || shadow.close_up || shadow.body >= 0 || shadow.level_corners != UINT32_MAX)
			continue;
		for (i = 0; i < shadow.corner_count; i++)
			for (k = 0; k < 3; k++)
			{
				low[k] = fminf(low[k], shadow.corners[i].at[k]);
				high[k] = fmaxf(high[k], shadow.corners[i].at[k]);
			}
		if (0.5f * fmaxf(high[0] - low[0], fmaxf(high[1] - low[1], high[2] - low[2])) >= PORT_COVERS_LEAST)
			large[count++] = port_shadow_at;
	}
	for (n = first; bodies && n != end; n++)
	{
		float middle[3] = { 0.0f, 0.0f, 0.0f }, to[3], now = 0.0f;
		int32_t body;
		unsigned at;
		port_shadow_at = port_shadow_works.list[n % PORT_WORKS];
		if (!shadow.made || (body = shadow.body) < 0 || !shadow.corner_count)
			continue;
		for (i = 0; i < shadow.corner_count; i++)
			for (k = 0; k < 3; k++)
				middle[k] += shadow.corners[i].at[k] / (float)shadow.corner_count;
		for (i = 0; i < count && now == 0.0f; i++)
		{
			port_shadow_at = large[i];
			/* (each has a light of its own: it is the way of the large one's shadow that counts) */
			for (k = 0; k < 3; k++)
				to[k] = shadow.light[k] - middle[k];
			now = port_shadow_falls_on(middle, to) ? 1.0f : 0.0f;
		}
		at = (unsigned)body % PORT_COVERED;
		if (port_shadow_covereds[at].object != body || port_shadow_covered_looks - port_shadow_covereds[at].looked > 2)
			port_shadow_covereds[at].part = now;
		else
			port_shadow_covereds[at].part += fminf(fmaxf(now - port_shadow_covereds[at].part, -PORT_COVERED_STEP), PORT_COVERED_STEP);
		port_shadow_covereds[at].object = body;
		port_shadow_covereds[at].looked = port_shadow_covered_looks;
	}
	port_shadow_at = before;
}

/* the ceilings that the eye sees under the casters of these works */
static void port_shadow_ceilings_find(unsigned first, unsigned end)
{
	struct port_shadow_work *const before = port_shadow_at;
	float eye[3];
	unsigned n, i, k;
	port_shadow_ceilings.count = port_shadow_ceilings.order_count = 0;
	port_shadow_ceilings.freed = 0;
	if (first == end || !port_level.whole || !port_level.count || !port_level.leaves)
		return;
	if (port_shadow_ceilings.asked_count != port_level.count)
	{
		if (!port_shadow_room((void **)&port_shadow_ceilings.asked, &port_shadow_ceilings.asked_room, port_level.count, sizeof(unsigned)))
			return;
		memset(port_shadow_ceilings.asked, 0, port_level.count * sizeof(unsigned));
		port_shadow_ceilings.asked_count = port_level.count;
		port_shadow_ceilings.look = 0;
	}
	port_shadow_ceilings.look++;
	for (n = first; n != end; n++)
	{
		float low[3] = { INFINITY, INFINITY, INFINITY }, high[3] = { -INFINITY, -INFINITY, -INFINITY }, way[3], length;
		unsigned stack[64], depth = 0;
		port_shadow_at = port_shadow_works.list[n % PORT_WORKS];
		if (!shadow.made || !shadow.step || shadow.in_hands || shadow.level_corners != UINT32_MAX || !port_shadow_eye(eye))
			continue;
		for (i = 0; i < shadow.corner_count; i++)
			for (k = 0; k < 3; k++)
			{
				low[k] = fminf(low[k], shadow.corners[i].at[k]);
				high[k] = fmaxf(high[k], shadow.corners[i].at[k]);
			}
		for (k = 0; k < 3; k++)
			way[k] = 0.5f * (low[k] + high[k]) - shadow.light[k];
		length = sqrtf(port_shadow_dot(way, way));
		/* (a light from below may well throw a shadow at the ceiling) */
		if (!(length > 0.0f) || !(way[2] < -0.1f * length))
			continue;
		for (k = 0; k < 3; k++)
		{
			float const on = way[k] / length * PORT_CEILING_REACH;
			low[k] += fminf(on, 0.0f);
			high[k] += fmaxf(on, 0.0f);
		}
		stack[depth++] = 1;
		while (depth)
		{
			unsigned const box = stack[--depth];
			for (k = 0; k < 3 && port_level.boxes[box].low[k] <= high[k] && port_level.boxes[box].high[k] >= low[k]; k++)
				;
			if (k < 3)
				continue;
			if (box < port_level.leaves)
			{
				if (depth + 2 <= 64)
				{
					stack[depth++] = 2 * box;
					stack[depth++] = 2 * box + 1;
				}
				continue;
			}
			for (i = (box - port_level.leaves) * PORT_LEVEL_LEAF; i < port_level.count && i < (box - port_level.leaves + 1) * PORT_LEVEL_LEAF; i++)
			{
				struct port_level_surface const *const surface = &port_level.surfaces[i];
				unsigned const from = port_shadow_ceilings.count;
				if (surface->normal[2] > PORT_CEILING_DOWN || port_shadow_ceilings.asked[i] == port_shadow_ceilings.look)
					continue;
				port_shadow_ceilings.asked[i] = port_shadow_ceilings.look;
				if (port_shadow_dot(surface->normal, eye) - surface->distance <= 0.0f ||
					!port_shadow_room((void **)&port_shadow_ceilings.at, &port_shadow_ceilings.room, 2 * (from + surface->count) + PORT_SHADOW_SPARE,
						sizeof(*port_shadow_ceilings.at)) ||
					!port_shadow_room((void **)&port_shadow_ceilings.order, &port_shadow_ceilings.order_room,
						port_shadow_ceilings.order_count + 3 * surface->count, sizeof(unsigned)))
					continue;
				for (k = 0; k < surface->count; k++)
				{
					port_shadow_vertex(port_level.corners[surface->corner[k]], &port_shadow_ceilings.at[from + k]);
					port_shadow_ceilings.at[from + k].w *= 1.0f - PORT_CEILING_NEARER;
				}
				port_shadow_ceilings.count += surface->count;
				for (k = 1; k + 1 < surface->count; k++)
				{
					port_shadow_ceilings.order[port_shadow_ceilings.order_count++] = from;
					port_shadow_ceilings.order[port_shadow_ceilings.order_count++] = from + k;
					port_shadow_ceilings.order[port_shadow_ceilings.order_count++] = from + k + 1;
				}
			}
		}
	}
	port_shadow_at = before;
}

/* The volumes that wait, one after another */
static void port_shadow_works_draw(void)
{
	struct port_shadow_work *const at_hand = port_shadow_at, *work;
	unsigned n, i;
	/* (the volume at hand may have a scenery's or a light's state of its own already: it is left as it is) */
	port_sun_prepare();
	while ((work = port_shadow_works_waiting ? port_shadow_work_take() : NULL))
		port_shadow_work_make(work);
	if (!passing.waiting)
		port_shadow_part_empty(passing.own_part.low, passing.own_part.high);
	for (n = port_shadow_works.given - port_shadow_works_waiting; n != port_shadow_works.given; n++)
	{
		int look = 0;
		work = port_shadow_works.list[n % PORT_WORKS];
		while (!__atomic_load_n(&work->done, __ATOMIC_ACQUIRE))
			if (++look > PORT_WORK_LOOKS)
				sched_yield();
		port_shadow_at = work;
		if (shadow.made && shadow.keeps_dark_side && shadow.soft_order_count)
			port_shadow_join(&passing.own, &passing.own_count, &passing.own_room, &passing.own_order, &passing.own_order_count,
				&passing.own_order_room);
		if (shadow.made && !shadow.keeps_dark_side && shadow.skin_count &&
			port_shadow_room((void **)&passing.skin, &passing.skin_room, passing.skin_count + shadow.skin_count, sizeof(*passing.skin)))
		{
			unsigned const first = passing.soft_count;
			port_shadow_join(&passing.soft, &passing.soft_count, &passing.soft_room, &passing.soft_order, &passing.soft_order_count,
				&passing.soft_order_room);
			if (passing.soft_count != first)
				for (i = 0; i < shadow.skin_count; i++)
					passing.skin[passing.skin_count++] = shadow.skin[i] + first;
		}
	}
	port_shadow_covered_look(port_shadow_works.given - port_shadow_works_waiting, port_shadow_works.given);
	port_shadow_ceilings_find(port_shadow_works.given - port_shadow_works_waiting, port_shadow_works.given);
	port_shadow_own_mark();
	/* The strongest first, the level's sun shadows in their place among them: what is darkened stays as it is, so a faint
	   shadow that came before a dark one would leave a pale patch in it */
	{
		unsigned const end = port_shadow_works.given, first = end - port_shadow_works_waiting;
		int const sun = port_sun_step();
		int step;
		for (step = PORT_SHADOW_STEPS; step > 0; step--)
		{
			for (n = first; n != end; n++)
			{
				port_shadow_at = work = port_shadow_works.list[n % PORT_WORKS];
				if (shadow.made && shadow.step == step)
				{
					if (passing.waiting && passing.waiting_step != shadow.step)
						port_shadow_step_end();
					if (!passing.waiting)
					{
						port_shadow_part_empty(passing.step_part.low, passing.step_part.high);
						port_shadow_part_empty(passing.all_part.low, passing.all_part.high);
					}
					passing.waiting_step = shadow.step;
					port_shadow_fills.open = 1;
					if (!shadow.close_up)
						port_shadow_volume_draw(PORT_SHADOW_COUNT_BITS);
					port_shadow_fills.open = 0;
					for (i = 0; i < 2; i++)
					{
						passing.step_part.low[i] = fminf(passing.step_part.low[i], shadow.part_low[i]);
						passing.step_part.high[i] = fmaxf(passing.step_part.high[i], shadow.part_high[i]);
						passing.all_part.low[i] = fminf(passing.all_part.low[i], shadow.part_low[i]);
						passing.all_part.high[i] = fmaxf(passing.all_part.high[i], shadow.part_high[i]);
					}
					passing.waiting = 1;
					passing.wait_target = port_graphics.render_target;
				}
			}
			if (step == sun)
			{
				/* (the sun's own goes by what is painted there, and may lie on a ceiling) */
				if (passing.waiting)
					port_shadow_ceilings_free();
				port_sun_cast();
				port_shadow_ceilings.freed = passing.waiting;
			}
		}
		for (n = first; n != end; n++)
			port_shadow_works.spare[port_shadow_works.spare_count++] = port_shadow_works.list[n % PORT_WORKS];
		port_shadow_works_waiting = 0;
	}
	port_shadow_at = at_hand;
}

void port_stencil_shadow_count(void)
{
	/* (where the list is full, what it holds is drawn first) */
	if (port_shadow_works_waiting + PORT_SHADOW_PIECES + 1 >= PORT_WORKS)
		port_shadow_works_draw();
	if (shadow.triangle_count && !shadow.lost)
	{
		port_shadow_window_keep();
		port_shadow_work_give(NULL);
	}
	{
		struct port_shadow_work *const next = port_shadow_at;
		unsigned i;
		for (i = 0; i < port_shadow_pieces.count; i++)
		{
			port_shadow_at = port_shadow_pieces.list[i].work;
			if (shadow.triangle_count && !shadow.lost)
			{
				port_shadow_window_keep();
				port_shadow_work_give(next);
			}
			else
				port_shadow_works.spare[port_shadow_works.spare_count++] = port_shadow_at;
		}
		port_shadow_pieces.count = 0;
		port_shadow_at = next;
	}
	port_shadow_empty();
	shadow.ground.known = shadow.whole = 0;
	passing.counted = 1;
}

/* All the shadows of a view's objects are given */
/* The level's shadows from the sun. Its light comes from one side everywhere, so which surfaces cast, and where their volume
   lies, stays the same: made once for a part of the level, in pieces of neighbouring surfaces, and only placed in the picture
   anew. Those cast that face away from the sun and have the open sky over their open side */
enum { PORT_SUN_PIECE = 256 };
/* Where the volume begins. Behind the surface when the level has painted that side dark already; a little before it when
   the surface faces away from the sun in the sky but is painted lit, which has to be shaded too */
#define PORT_SUN_BEHIND (port_stencil_sun_painted() ? 0.02f : -0.02f)
#define PORT_SUN_STRENGTH 0.0f
struct port_sun_piece { unsigned vertex, vertices, order, orders; float low[3], high[3]; };
static struct
{
	float (*at)[3];
	unsigned *order;
	struct port_sun_piece *pieces;
	unsigned at_count, at_room, order_count, order_room, count, room;
	int32_t key;
	float travel[3], asked_travel[3];
	int made, asked;
	struct port_sift_job const *job;        /* that finds out which of its walls are hidden */
	float part;                   /* how much of the sun there is around the eye: how strong they are */
} port_sun;

/* HALO2_PORT_STENCIL_SUN_SIDE=painted: shadows go the way of the level's painted light, not away from the sun in the sky */
int __cdecl port_stencil_sun_painted(void)
{
	static int painted = -1;
	if (painted < 0)
	{
		char const *const v = getenv("HALO2_PORT_STENCIL_SUN_SIDE");
		painted = v && !strcmp(v, "painted");
	}
	return painted;
}

void port_stencil_shadow_sun(float const travel[3], float part)
{
	port_sun.part = part;
	memcpy(port_sun.asked_travel, travel, sizeof(port_sun.asked_travel));
	port_sun.asked = 1;
}

static void port_sun_make(void)
{
	unsigned first, i, k, cast;
	struct port_sift_job *job;
	memcpy(port_sun.travel, port_sun.asked_travel, sizeof(port_sun.travel));
	port_sun.key = port_level.key;
	port_sun.made = 1;
	port_sun.at_count = port_sun.order_count = port_sun.count = 0;
	port_sift.count = 0;
	for (i = 0; i < port_level.count; i++)
	{
		float const facing = port_shadow_dot(port_level.surfaces[i].normal, port_sun.travel);
		if (port_level.surfaces[i].sun && (facing > 0.02f || (port_level.surfaces[i].both_sides && facing < -0.02f)) &&
			port_shadow_room((void **)&port_sift.list, &port_sift.list_room, port_sift.count + 1, sizeof(*port_sift.list)))
			port_sift.list[port_sift.count++] = i;
	}
	cast = port_sift.count;
	port_sun.job = NULL;
	if (port_level.leaves && (job = port_sift_job_of(port_sun.travel, 0.0f, 0)) != NULL)
	{
		if (job->state == PORT_SIFT_DONE)
			port_sift_take(job);
		else
		{
			if (job->state == PORT_SIFT_FREE)
				port_sift_give(job, port_sun.travel, 0.0f, 0);
			port_sun.job = job->state == PORT_SIFT_FREE ? NULL : job;
		}
	}
	fprintf(stderr, "stencil shadows: %u of %u surfaces cast the sun's shadow\n", port_sift.count, cast);
	for (first = 0; first < port_sift.count; first += PORT_SUN_PIECE)
	{
		struct port_sun_piece *piece;
		unsigned sides = 0, orders;
		unsigned *order;
		port_shadow_empty();
		for (i = first; i < port_sift.count && i < first + PORT_SUN_PIECE; i++)
		{
			struct port_level_surface const *const surface = &port_level.surfaces[port_sift.list[i]];
			float const facing = port_shadow_dot(surface->normal, port_sun.travel);
			uint32_t corner[PORT_LEVEL_POINTS];
			if (!surface->sun || !(facing > 0.02f || (surface->both_sides && facing < -0.02f)))
				continue;
			for (k = 0; k < surface->count; k++)
			{
				uint32_t const name = surface->corner[k];
				if (port_level.named[name] == UINT32_MAX)
				{
					struct port_shadow_corner *made;
					if (!port_shadow_room((void **)&shadow.corners, &shadow.corner_room, shadow.corner_count + 1, sizeof(*shadow.corners)))
						break;
					made = &shadow.corners[shadow.corner_count];
					memset(made, 0, sizeof(*made));
					memcpy(made->at, port_level.corners[name], sizeof(made->at));
					made->next = name;            /* (to forget its number by) */
					port_level.named[name] = shadow.corner_count++;
				}
				corner[k] = port_level.named[name];
			}
			if (k < surface->count)
				break;
			/* turned to face the sun, as the near end of every volume is */
			for (k = 1; k + 1 < surface->count; k++)
			{
				uint32_t const face[3] = { corner[0], corner[facing > 0.0f ? k + 1 : k], corner[facing > 0.0f ? k : k + 1] };
				port_shadow_lit(face);
			}
		}
		for (i = 0; i < shadow.corner_count; i++)
			port_level.named[shadow.corners[i].next] = UINT32_MAX;
		if (!shadow.triangle_count || shadow.lost)
			continue;
		for (i = 0; i < shadow.edge_count; i++)
			sides += (unsigned)abs(shadow.edges[i].times);
		orders = 6 * (shadow.triangle_count + sides);
		if (!port_shadow_room((void **)&port_sun.pieces, &port_sun.room, port_sun.count + 1, sizeof(*port_sun.pieces)) ||
			!port_shadow_room((void **)&port_sun.at, &port_sun.at_room, port_sun.at_count + 2 * shadow.lit_count, sizeof(*port_sun.at)) ||
			!port_shadow_room((void **)&port_sun.order, &port_sun.order_room, port_sun.order_count + orders, sizeof(*port_sun.order)))
			break;
		piece = &port_sun.pieces[port_sun.count++];
		piece->vertex = port_sun.at_count;
		piece->vertices = 2 * shadow.lit_count;
		piece->order = port_sun.order_count;
		piece->orders = orders;
		for (k = 0; k < 3; k++)
		{
			piece->low[k] = INFINITY;
			piece->high[k] = -INFINITY;
		}
		for (i = 0; i < shadow.corner_count; i++)
		{
			struct port_shadow_corner const *const corner = &shadow.corners[i];
			unsigned const at = piece->vertex + 2 * corner->number - 2;
			if (!corner->number)
				continue;
			for (k = 0; k < 3; k++)
			{
				port_sun.at[at][k] = corner->at[k] + PORT_SUN_BEHIND * port_sun.travel[k];
				port_sun.at[at + 1][k] = corner->at[k] + PORT_SUN_REACH * port_sun.travel[k];
				piece->low[k] = fminf(piece->low[k], fminf(port_sun.at[at][k], port_sun.at[at + 1][k]));
				piece->high[k] = fmaxf(piece->high[k], fmaxf(port_sun.at[at][k], port_sun.at[at + 1][k]));
			}
		}
		order = port_sun.order + piece->order;
		for (i = 0; i < shadow.triangle_count; i++)
		{
			uint32_t const *const t = &shadow.triangles[3 * i];
			unsigned const n0 = 2 * shadow.corners[t[0]].number - 2, n1 = 2 * shadow.corners[t[1]].number - 2,
				n2 = 2 * shadow.corners[t[2]].number - 2;
			unsigned const both[6] = { n0, n1, n2, n0 + 1, n2 + 1, n1 + 1 };
			memcpy(order, both, sizeof(both));
			order += 6;
		}
		for (i = 0; i < shadow.edge_count; i++)
		{
			struct port_shadow_edge const *const e = &shadow.edges[i];
			unsigned const from = 2 * shadow.corners[e->times > 0 ? e->from : e->to].number - 2,
				to = 2 * shadow.corners[e->times > 0 ? e->to : e->from].number - 2;
			unsigned const side[6] = { from, from + 1, to, to, from + 1, to + 1 };
			for (k = 0; k < (unsigned)abs(e->times); k++, order += 6)
				memcpy(order, side, sizeof(side));
		}
		port_sun.at_count += piece->vertices;
		port_sun.order_count += orders;
	}
	port_shadow_empty();
	fprintf(stderr, "stencil shadows: the level's sun shadows, %u pieces, %u corners, %u triangles\n", port_sun.count,
		port_sun.at_count / 2, port_sun.order_count / 3);
}

/* The step of the level's sun shadows; 0 while they are not asked for */
static int port_sun_step(void)
{
	static float strength = -1.0f;
	if (!port_sun.asked)
		return 0;
	if (strength < 0.0f)
	{
		char const *const v = getenv("HALO2_PORT_STENCIL_SUN");        /* 0 is none, 1 as dark as an object's */
		strength = v ? fminf(fmaxf((float)atof(v), 0.0f), 1.0f) : PORT_SUN_STRENGTH;
	}
	return (int)(strength * port_sun.part * PORT_SHADOW_STEPS + 0.5f);
}

/* The pieces that the view can see the shadow of, into the count of the stencil */
enum { PORT_SUN_WORKS = 1024 };
static struct { struct port_shadow_work *list[PORT_SUN_WORKS]; unsigned count, room; int ready; } port_sun_works;
static void port_sun_prepare_in(struct port_shadow_work *first);
/* They are worked out while the volumes of the objects are still being made */
static void port_sun_prepare(void)
{
	static struct port_shadow_work first;
	struct port_shadow_work *const before = port_shadow_at;
	if (!port_sun.asked || port_sun_works.ready)
		return;
	port_sun_works.count = 0;
	port_sun_works.ready = 1;
	if (!port_sun_step() || !port_level.whole || !port_level.count)
		return;
	if (port_shadow_fills.through != port_shadow_fills.given)
		port_stencil_shadow_fills_wait();
	port_shadow_at = &first;
	port_sun_prepare_in(&first);
	port_shadow_at = before;
}

/* One piece of the sun's in the picture. A thread does it among the triangles for the graphics chip (port_shadow_fills) */
static void port_sun_piece_run(struct port_shadow_fill const *fill)
{
	struct port_shadow_work *const before = port_shadow_at, *const work = (struct port_shadow_work *)(void *)fill->corners;
	struct port_sun_piece const *const piece = (struct port_sun_piece const *)(void const *)fill->places;
	unsigned i;
	fenv_t rounding;
	fegetenv(&rounding);
	fesetenv(&work->rounding);
	port_shadow_at = work;
	for (i = 0; i < piece->vertices; i++)
		port_shadow_vertex(port_sun.at[piece->vertex + i], &shadow.vertices[i]);
	memcpy(shadow.order, port_sun.order + piece->order, piece->orders * sizeof(*shadow.order));
	port_shadow_sides();
	port_shadow_at = before;
	fesetenv(&rounding);
}

static void port_sun_piece_give(struct port_shadow_work *work, struct port_sun_piece const *piece)
{
	struct port_shadow_fill fill = { port_sun_piece_run };
	fegetenv(&work->rounding);
	fill.corners = (float *)(void *)work;
	fill.places = (unsigned const (*)[3])(void const *)piece;
	if (!port_shadow_work_threads())
	{
		port_sun_piece_run(&fill);
		return;
	}
	if (port_shadow_fills.given - __atomic_load_n(&port_shadow_fills.through, __ATOMIC_ACQUIRE) >= PORT_FILLS - PORT_WORK_THREADS)
		port_stencil_shadow_fills_wait();
	port_shadow_fills.ring[port_shadow_fills.given % PORT_FILLS] = fill;
	__atomic_add_fetch(&port_shadow_fills.given, 1, __ATOMIC_SEQ_CST);
	port_shadow_work_wake();
}

static void port_sun_prepare_in(struct port_shadow_work *first)
{
	float eye[3];
	unsigned n, i, k;
	int seen;
	if (!port_sun.made || port_sun.key != port_level.key || memcmp(port_sun.travel, port_sun.asked_travel, sizeof(port_sun.travel)) ||
		(port_sun.job && __atomic_load_n(&port_sun.job->state, __ATOMIC_ACQUIRE) != PORT_SIFT_GIVEN))
		port_sun_make();
	port_shadow_window_keep();
	port_shadow_rows_keep();
	seen = port_shadow_eye(eye);
	for (n = 0; n < port_sun.count; n++)
	{
		struct port_sun_piece const *const piece = &port_sun.pieces[n];
		unsigned past = PORT_PAST_ALL;
		int inside = !seen;
		for (i = 0; i < 8; i++)
		{
			float const at[3] = { i & 1 ? piece->high[0] : piece->low[0], i & 2 ? piece->high[1] : piece->low[1],
				i & 4 ? piece->high[2] : piece->low[2] };
			struct port_vertex_out v;
			port_shadow_vertex(at, &v);
			past &= port_shadow_mark(&v);
		}
		if (past & PORT_PAST_ALL)
			continue;
		if (port_sun_works.count == PORT_SUN_WORKS || (port_sun_works.count == port_sun_works.room &&
			!(port_sun_works.list[port_sun_works.room] = port_shadow_memory(NULL, 0, sizeof(**port_sun_works.list)))))
			break;
		port_sun_works.room += port_sun_works.count == port_sun_works.room;
		port_shadow_at = port_sun_works.list[port_sun_works.count];
		shadow.window = first->window;
		shadow.guard = first->guard;
		memcpy(shadow.constants, first->constants, sizeof(shadow.constants));
		shadow.lost = 0;
		if (!port_shadow_room((void **)&shadow.vertices, &shadow.vertex_room, piece->vertices, sizeof(*shadow.vertices)) ||
			!port_shadow_room((void **)&shadow.order, &shadow.order_room, 3 * piece->orders, sizeof(*shadow.order)) ||
			!port_shadow_room((void **)&shadow.marks, &shadow.mark_room, piece->vertices, sizeof(*shadow.marks)))
			break;
		shadow.vertex_count = shadow.own_vertices = piece->vertices;
		shadow.order_count = piece->orders;
		if (!inside)
			for (inside = 1, k = 0; k < 3; k++)
				inside &= eye[k] > piece->low[k] - PORT_EYE_MARGIN && eye[k] < piece->high[k] + PORT_EYE_MARGIN;
		shadow.outside = !inside;
		shadow.close_up = 0;
		port_sun_piece_give(port_shadow_at, piece);
		port_sun_works.count++;
		port_shadow_at = first;
	}
}

/* The level's shadow from its sun takes away the light that the level's maker painted, no more: a floor under a roof is dark
   already, and lies in the volume of the roof too. So the level's surfaces are drawn once more, each with its painted light
   for a texture, and are darkened by what that has above the shade. Then the shade is the same everywhere, whether painted or
   ours, and no edge shows where one goes over into the other. An object has one light for the whole of it */
enum { PORT_SUNLESS_MAP = 3, PORT_SUNLESS_LEAST = 6 };
#define PORT_SUNLESS_SHADE 0.14f          /* the painted light in the shade, and in the sun */
#define PORT_SUNLESS_SUN 0.36f
struct port_wall_lamps port_wall_lamps = { 0, -1, 0, NULL, { { 0.0f } } };
int __cdecl port_wall_lamps_can(void)
{
	return port_wall_lamps.can;
}

void __cdecl port_wall_lamps_give(int stage, int count, float const *lamps)
{
	port_wall_lamps.stage = count > 0 ? stage : -1;
	port_wall_lamps.count = count > 30 ? 30 : count;
	if (port_wall_lamps.stage < 0)
		return;
	port_wall_lamps.texture = port_graphics.textures[stage];
	memcpy(port_wall_lamps.lamps, lamps, (size_t)port_wall_lamps.count * sizeof(port_wall_lamps.lamps[0]));
}

static struct { int stage; float light; } sunless;
static void (*port_sunless_level)(void);

void __cdecl port_stencil_sunless_level(void (*draw)(void))
{
	port_sunless_level = draw;
}

/* The surfaces drawn next have their painted light in the texture of STAGE, or one light if that is negative */
void __cdecl port_stencil_sunless_light(int stage, float light)
{
	sunless.stage = stage;
	sunless.light = light;
}

static int port_sunless_draw(void)
{
	return sunless.stage < 0 && sunless.light < 0.0f ? PORT_STENCIL_SHADOW_TAKEN : PORT_STENCIL_SHADOW_SUNLESS;
}

static DWORD port_sunless_part(float value)
{
	return (DWORD)(255.0f * fminf(fmaxf(value, 0.0f), 1.0f) + 0.5f);
}

static float port_sunless_number(char const *name, float value)
{
	char const *const v = getenv(name);
	return v ? (float)atof(v) : value;
}

void port_stencil_shadow_sunless(int on)
{
	static D3DPIXELSHADERDEF kept;
	static int program;
	static float shade = -1.0f, sun;
	D3DPIXELSHADERDEF *const p = &port_graphics.pixel_shader_program;
	float each, less;
	DWORD weights;
	if (!on)
	{
		*p = kept;
		port_graphics.has_pixel_shader_program = program;
		port_shadow_states_keep(0);
		return;
	}
	if (shade < 0.0f)
	{
		shade = port_sunless_number("HALO2_PORT_STENCIL_SHADE", PORT_SUNLESS_SHADE);
		sun = port_sunless_number("HALO2_PORT_STENCIL_SUNLIT", PORT_SUNLESS_SUN);
	}
	kept = *p;
	program = port_graphics.has_pixel_shader_program;
	port_shadow_states_keep(1);
	/* R0 = 4 (light - shade) / (4 (sun - shade)), then times the strength */
	each = 0.25f / (sun - shade);
	less = shade * each;
	weights = 0xff000000u | port_sunless_part(0.3f * each) << 16 | port_sunless_part(0.59f * each) << 8 | port_sunless_part(0.11f * each);
	memset(p, 0, sizeof(*p));
	p->PSCombinerCount = 0x11003;
	p->PSFinalCombinerInputsABCD = 0x0c;       /* R0, and its alpha */
	p->PSFinalCombinerInputsEFG = 0x1c00;
	if (sunless.stage >= 0)
	{
		p->PSTextureModes = kept.PSTextureModes & (31u << (5 * sunless.stage));
		p->PSRGBInputs[0] = (DWORD)(8 + sunless.stage) << 24 | 0x010000u;
		p->PSRGBOutputs[0] = 0x20c0;
		p->PSConstant0[0] = weights;
	}
	else
	{
		p->PSRGBInputs[0] = 0x20010000u;
		p->PSRGBOutputs[0] = 0xc0;
		p->PSConstant0[0] = port_sunless_part(sunless.light * each) * 0x010101u;
	}
	p->PSRGBInputs[1] = 0x0c20e220u;
	p->PSRGBOutputs[1] = 0x20c00;
	p->PSConstant1[1] = port_sunless_part(less) * 0x010101u;
	p->PSRGBInputs[2] = 0x0c010000u;
	p->PSRGBOutputs[2] = 0xc0;
	p->PSAlphaInputs[2] = 0x0c010000u;
	p->PSAlphaOutputs[2] = 0xc0;
	p->PSConstant0[2] = port_sunless_part(1.0f - (sunless.stage < 0 ? port_shadow_left_own(passing.waiting_step) :
		port_shadow_left(passing.waiting_step))) * 0x010101u | 0xff000000u;
	port_graphics.has_pixel_shader_program = 1;
	D3D__RenderState[D3DRS_STENCILENABLE] = TRUE;
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_NOTEQUAL;
	D3D__RenderState[D3DRS_STENCILREF] = PORT_SHADOW_IS_DARK;
	D3D__RenderState[D3DRS_STENCILMASK] = PORT_SHADOW_COUNT_BITS;
	D3D__RenderState[D3DRS_STENCILWRITEMASK] = 255;
	D3D__RenderState[D3DRS_STENCILFAIL] = D3D__RenderState[D3DRS_STENCILZFAIL] = D3DSTENCILOP_KEEP;
	D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_REPLACE;
	D3D__RenderState[D3DRS_ZENABLE] = D3DZB_USEW;
	D3D__RenderState[D3DRS_ZWRITEENABLE] = FALSE;
	D3D__RenderState[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
	D3D__RenderState[D3DRS_STIPPLEENABLE] = D3D__RenderState[D3DRS_FOGENABLE] = FALSE;
	D3D__RenderState[D3DRS_ALPHATESTENABLE] = TRUE;
	D3D__RenderState[D3DRS_ALPHAFUNC] = D3DCMP_GREATER;
	D3D__RenderState[D3DRS_ALPHAREF] = PORT_SUNLESS_LEAST;
	D3D__RenderState[D3DRS_ALPHABLENDENABLE] = TRUE;
	D3D__RenderState[D3DRS_SRCBLEND] = 0;
	D3D__RenderState[D3DRS_DESTBLEND] = PORT_BLEND_SOURCE_COLOR + 1;
	D3D__RenderState[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0x010101;
}

/* What lies in the volumes of the level, which are in the stencil, is darkened */
static void port_sun_darken(void)
{
	static float const low[2] = { -16.0f, -16.0f }, high[2] = { 2048.0f, 2048.0f };
	port_shadow_dark_states(1);
	/* what is dark already: only its mark stays */
	D3D__RenderState[D3DRS_STENCILFUNC] = PORT_COMPARE_LESS;
	D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_REPLACE;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
	port_shadow_window_draw(low, high);
	port_shadow_dark_states(0);
	port_sunless_on = 1;
	port_sunless_level();
	port_sunless_on = 0;
	port_shadow_dark_states(1);
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
	D3D__RenderState[D3DRS_STENCILPASS] = PORT_STENCIL_ZERO;
	D3D__RenderState[D3DRS_STENCILWRITEMASK] = PORT_SHADOW_COUNT_BITS;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
	port_shadow_window_draw(low, high);
	port_shadow_dark_states(0);
}

static void port_sun_cast(void)
{
	struct port_shadow_work *const before = port_shadow_at;
	int const step = port_sun_step();
	unsigned n;
	port_sun_prepare();
	port_sun.asked = port_sun_works.ready = 0;
	if (!port_sun_works.count)
		return;
	if (passing.waiting && (passing.waiting_step != step || port_sunless_level))
		port_shadow_step_end();
	if (!passing.waiting)
	{
		port_shadow_part_empty(passing.step_part.low, passing.step_part.high);
		port_shadow_part_empty(passing.all_part.low, passing.all_part.high);
	}
	if (port_shadow_fills.through != port_shadow_fills.given)
		port_stencil_shadow_fills_wait();
	port_shadow_fills.open = 1;
	for (n = 0; n < port_sun_works.count; n++)
	{
		port_shadow_at = port_sun_works.list[n];
		port_shadow_volume_draw(PORT_SHADOW_COUNT_BITS);
	}
	port_shadow_fills.open = 0;
	port_shadow_at = before;
	if (port_sunless_level)
	{
		passing.waiting_step = step;
		passing.waiting = 1;
		passing.wait_target = port_graphics.render_target;
		passing.all_part.low[0] = passing.all_part.low[1] = -16.0f;
		passing.all_part.high[0] = passing.all_part.high[1] = 2048.0f;
		port_sun_darken();
		return;
	}
	passing.step_part.low[0] = passing.step_part.low[1] = passing.all_part.low[0] = passing.all_part.low[1] = -16.0f;
	passing.step_part.high[0] = passing.step_part.high[1] = passing.all_part.high[0] = passing.all_part.high[1] = 2048.0f;
	passing.waiting_step = step;
	passing.waiting = 1;
	passing.wait_target = port_graphics.render_target;
}

static void port_lamp_ahead_run(struct port_shadow_fill const *fill)
{
	struct port_lamp_ahead *const lamp = (struct port_lamp_ahead *)(void *)fill->corners;
	struct port_shadow_work *const before = port_shadow_at;
	struct port_round_light const *const light = port_round_at;
	fenv_t rounding;
	fegetenv(&rounding);
	fesetenv(&lamp->work->rounding);
	port_shadow_at = lamp->work;
	port_round_at = &lamp->light;
	lamp->made = port_shadow_round(lamp->walls);
	if (lamp->made)
		port_shadow_sides();
	port_round_at = light;
	port_shadow_at = before;
	fesetenv(&rounding);
	__atomic_store_n(&lamp->done, 1, __ATOMIC_RELEASE);
}

/* The objects of the view are all kept: the lamps' volumes begin */
static void port_lamps_give(void)
{
	unsigned i, n;
	if (port_lamps_given || !port_shadow_work_threads())
		return;
	port_lamps_given = 1;
	for (i = 0; i < port_lamps_seen_count; i++)
	{
		struct port_lamp_ahead *const lamp = &port_lamps_ahead[port_lamps_ahead_count];
		struct port_lamp_walls *walls = NULL;
		struct port_shadow_fill fill = { port_lamp_ahead_run };
		/* (one whose walls are not worked out for good is left for the drawing, which does that) */
		for (n = 0; n < PORT_LAMP_WALLS && !walls; n++)
			if (port_lamp_walls[n].asked && port_lamp_walls[n].sifted && port_lamp_walls[n].level == port_level.key &&
				port_lamp_walls[n].kind == (port_lamps_seen[i].in_the_open & 5) && port_lamp_walls[n].radius == port_lamps_seen[i].radius &&
				!memcmp(port_lamp_walls[n].light, port_lamps_seen[i].at, sizeof(port_lamp_walls[n].light)))
				walls = &port_lamp_walls[n];
		if (!walls || (!lamp->work && !(lamp->work = port_shadow_memory(NULL, 0, sizeof(*lamp->work)))))
			continue;
		walls->asked = ++port_lamp_asked;
		lamp->light = port_lamps_seen[i];
		lamp->walls = walls;
		lamp->made = lamp->done = 0;
		lamp->work->lost = 0;
		lamp->work->window = port_graphics.viewport;
		lamp->work->guard = port_guard;
		memcpy(lamp->work->constants, port_graphics.vertex_constants, sizeof(lamp->work->constants));
		fegetenv(&lamp->work->rounding);
		fill.corners = (float *)(void *)lamp;
		if (port_shadow_fills.given - __atomic_load_n(&port_shadow_fills.through, __ATOMIC_ACQUIRE) >= PORT_FILLS - PORT_WORK_THREADS)
			port_stencil_shadow_fills_wait();
		port_shadow_fills.ring[port_shadow_fills.given % PORT_FILLS] = fill;
		port_lamps_ahead_count++;
		__atomic_add_fetch(&port_shadow_fills.given, 1, __ATOMIC_SEQ_CST);
		port_shadow_work_wake();
	}
}

/* The volume of the lamp at hand if it was foreseen, and everything it was made with is as it is now */
static struct port_lamp_ahead *port_lamp_ahead_of(void)
{
	unsigned i;
	if (!(port_shadow_round_light.in_the_open & 4))
		return NULL;
	if (port_lamps_seen_next < PORT_LAMPS_AHEAD)
		port_lamps_next[port_lamps_seen_next++] = port_shadow_round_light;
	for (i = 0; i < port_lamps_ahead_count; i++)
	{
		struct port_lamp_ahead *const lamp = &port_lamps_ahead[i];
		if (memcmp(lamp->light.at, port_shadow_round_light.at, sizeof(lamp->light.at)) || lamp->light.radius != port_shadow_round_light.radius ||
			memcmp(lamp->light.carriers, port_shadow_round_light.carriers, sizeof(lamp->light.carriers)) ||
			((lamp->light.in_the_open ^ port_shadow_round_light.in_the_open) & 5) ||
			memcmp(&lamp->work->window, &port_graphics.viewport, sizeof(lamp->work->window)) || lamp->work->guard != port_guard ||
			memcmp(lamp->work->constants[PORT_ROW_PROJECTION], port_graphics.vertex_constants[PORT_ROW_PROJECTION], 4 * sizeof(lamp->work->constants[0])))
			continue;
		while (!__atomic_load_n(&lamp->done, __ATOMIC_ACQUIRE))
			if (!port_shadow_fill_one())
				sched_yield();
		return lamp;
	}
	return NULL;
}

static float port_room_left = 1.0f;
void port_stencil_shadow_room(float left)
{
	port_room_left = left;
}

/* A room darker than the level has it painted. The lights that are added after this keep all their strength, and what their
   shadows leave dark is dark */
static void port_room_darken(void)
{
	static float const low[2] = { -16.0f, -16.0f }, high[2] = { 2048.0f, 2048.0f };
	port_shadow_dark_states(1);
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
	D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0x010101;
	D3D__RenderState[D3DRS_DESTBLEND] = D3DBLEND_CONSTANTCOLOR;
	D3D__RenderState[D3DRS_BLENDCOLOR] = (DWORD)(255.0f * port_room_left + 0.5f) * 0x010101u;
	port_shadow_window_draw(low, high);
	port_shadow_dark_states(0);
	port_room_left = 1.0f;
}

void port_stencil_shadow_objects_end(void)
{
	port_shadow_works_draw();
	if (port_sun.asked)
		port_sun_cast();
	if (passing.waiting)
		port_shadow_darken();
	if (port_room_left < 1.0f)
		port_room_darken();
	port_lamps_give();
}

/* The volume of the light at hand into the stencil */
static void port_shadow_light_count(void)
{
	port_shadow_window_keep();
	port_shadow_sides();
	port_shadow_light_draw_count();
}

static void port_shadow_light_draw_count(void)
{
	port_shadow_volume_draw(255);
	port_shadow_part_empty(passing.light_part.low, passing.light_part.high);
	port_shadow_part_add(passing.light_part.low, passing.light_part.high);
}

/* The posts of the level (stencil_shadows.h). Their surfaces that face away from the light cast, as the level's do for the
   round lights. The shadow begins a little behind them, or their own dark side would lie in it */
#define PORT_POST_BEHIND 0.03f
#define PORT_POST_LONGEST 9.0f
enum { PORT_POST_POINTS = 8 };
struct port_post_surface { uint32_t corner[PORT_POST_POINTS]; float normal[3], distance; unsigned count; };
static struct
{
	struct { unsigned corner, corners, surface, surfaces; } *posts;
	float (*corners)[3];
	struct port_post_surface *surfaces;
	unsigned count, room, corner_count, corner_room, surface_count, surface_room;
} port_posts;

void port_stencil_shadow_posts(void)
{
	port_posts.count = port_posts.corner_count = port_posts.surface_count = 0;
}

void port_stencil_shadow_post(void)
{
	if (!port_shadow_room((void **)&port_posts.posts, &port_posts.room, port_posts.count + 1, sizeof(*port_posts.posts)))
		return;
	port_posts.posts[port_posts.count].corner = port_posts.corner_count;
	port_posts.posts[port_posts.count].surface = port_posts.surface_count;
	port_posts.posts[port_posts.count].corners = port_posts.posts[port_posts.count].surfaces = 0;
	port_posts.count++;
}

void port_stencil_shadow_post_surface(float const (*points)[3], int count, float const normal[3])
{
	struct port_post_surface *surface;
	unsigned const post = port_posts.count - 1;
	float round[3] = { 0.0f, 0.0f, 0.0f };
	int i, k;
	if (!port_posts.count || count < 3 || count > PORT_POST_POINTS ||
		!port_shadow_room((void **)&port_posts.surfaces, &port_posts.surface_room, port_posts.surface_count + 1, sizeof(*surface)) ||
		!port_shadow_room((void **)&port_posts.corners, &port_posts.corner_room, port_posts.corner_count + (unsigned)count,
			sizeof(*port_posts.corners)))
		return;
	for (i = 0; i < count; i++)
		for (k = 0; k < 3; k++)
		{
			float const *const a = points[i], *const b = points[(i + 1) % count], *const o = points[0];
			int const j = (k + 1) % 3, l = (k + 2) % 3;
			round[k] += (a[j] - o[j]) * (b[l] - o[l]) - (a[l] - o[l]) * (b[j] - o[j]);
		}
	surface = &port_posts.surfaces[port_posts.surface_count++];
	port_posts.posts[post].surfaces++;
	memcpy(surface->normal, normal, sizeof(surface->normal));
	surface->distance = port_shadow_dot(normal, points[0]);
	surface->count = (unsigned)count;
	for (i = 0; i < count; i++)
	{
		float const *const at = points[port_shadow_dot(round, normal) > 0.0f ? i : count - 1 - i];
		unsigned n = port_posts.posts[post].corner;
		while (n < port_posts.corner_count && memcmp(port_posts.corners[n], at, sizeof(*port_posts.corners)))
			n++;
		if (n == port_posts.corner_count)
		{
			memcpy(port_posts.corners[port_posts.corner_count++], at, sizeof(*port_posts.corners));
			port_posts.posts[post].corners++;
		}
		surface->corner[i] = n - port_posts.posts[post].corner;
	}
}

/* the volume of one of them into the stencil. The ground has been told; the light is a place far away */
int port_stencil_shadow_post_cast(int post, float const light[3], float strength)
{
	float way[3], far;
	unsigned i, k;
	int ready;
	if (post < 0 || (unsigned)post >= port_posts.count || !port_posts.posts[post].corners)
		return 0;
	port_shadow_empty();
	shadow.whole = 0;
	memcpy(shadow.light, light, sizeof(shadow.light));
	for (k = 0; k < 3; k++)
		way[k] = shadow.ground.middle[k] - light[k];
	far = sqrtf(port_shadow_dot(way, way));
	if (!(far > 1.0f) || !port_shadow_room((void **)&shadow.corners, &shadow.corner_room, port_posts.posts[post].corners,
			sizeof(*shadow.corners)))
		return 0;
	shadow.unit = 1.0f / far;
	shadow.far_end = 1.0f + PORT_POST_LONGEST / far;
	for (i = 0; i < port_posts.posts[post].corners; i++)
	{
		struct port_shadow_corner *const corner = &shadow.corners[i];
		memset(corner, 0, sizeof(*corner));
		memcpy(corner->at, port_posts.corners[port_posts.posts[post].corner + i], sizeof(corner->at));
		corner->key[2] = 1.0f;
		corner->behind = PORT_POST_BEHIND;
	}
	shadow.corner_count = port_posts.posts[post].corners;
	for (i = 0; i < port_posts.posts[post].surfaces; i++)
	{
		struct port_post_surface const *const surface = &port_posts.surfaces[port_posts.posts[post].surface + i];
		if (port_shadow_dot(surface->normal, light) - surface->distance >= 0.0f)
			continue;
		for (k = 1; k + 1 < surface->count; k++)
		{
			uint32_t const face[3] = { surface->corner[0], surface->corner[k + 1], surface->corner[k] };
			port_shadow_lit(face);
		}
	}
	port_stencil_shadow_object(-1, strength, 1, 1);
	ready = shadow.step && shadow.triangle_count && !shadow.lost;
	if (ready)
	{
		port_shadow_rows_keep();
		port_stencil_shadow_count();
	}
	else
		port_shadow_empty();
	passing.counted = 0;
	shadow.ground.known = 0;
	return ready;
}

/* A light is done: the stencil back to 0 */
void port_stencil_shadow_light_end(void)
{
	if (passing.light_state == PORT_LIGHT_COUNTED)
	{
		struct D3DSurface *const target = port_graphics.render_target, *const depth = port_graphics.depth_target;
		port_graphics.render_target = passing.light_target;
		port_graphics.depth_target = passing.light_depth;
		/* (nothing of the game reads what it marks there itself. To draw the volume back would take as long as the volume) */
		port_shadow_dark_states(1);
		D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
		D3D__RenderState[D3DRS_STENCILPASS] = PORT_STENCIL_ZERO;
		D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
		port_shadow_window_draw(passing.light_part.low, passing.light_part.high);
		port_shadow_dark_states(0);
		port_graphics.render_target = target;
		port_graphics.depth_target = depth;
	}
	passing.light_state = PORT_LIGHT_NONE;
	port_shadow_round_light.radius = 0.0f;
}

/* The shadows of a view's objects begin, and the next of them */
void port_stencil_shadow_objects(void)
{
	port_dark_take();
	if (port_shadow_fills.through != port_shadow_fills.given)
		port_stencil_shadow_fills_wait();
	memcpy(port_lamps_seen, port_lamps_next, sizeof(port_lamps_seen));
	port_lamps_seen_count = port_lamps_seen_next;
	port_eye_in_craft = port_eye_in_craft_next;
	port_eye_in_craft_next = 0;
	port_lamps_seen_next = port_lamps_ahead_count = 0;
	port_lamps_given = 0;
	kept.object_count = 0;
}

void port_stencil_shadow_object(int32_t object, float strength, int seen, int kind)
{
	float const part = strength;
	kept.object = object;
	port_shadow_pieces.name = port_shadow_pieces.first = 0;
	shadow.unseen = !seen;
	shadow.scenery = (kind & 1) != 0;
	shadow.keeps_dark_side = (kind & 2) != 0;
	shadow.in_cutscene = (kind & 4) != 0;
	shadow.own_left = (float)(kind >> 8 & 255) / 255.0f;
	if (port_eye_in_craft && shadow.in_cutscene && !(kind & (1 | 8)) && (kind >> 8 & 255) < PORT_SHADOW_LEFT_IN_CRAFT)
		shadow.own_left = PORT_SHADOW_LEFT_IN_CRAFT / 255.0f;
	shadow.body = -1;
	{
		float const in_shadow = (float)(kind >> 24 & 127) / 127.0f, covered = port_shadow_covered(object & 0xffff);
		if (in_shadow > shadow.own_left)
		{
			float const open = shadow.own_left > 0.0f ? shadow.own_left : PORT_SHADOW_LEFT_OWN / 255.0f;
			shadow.body = object & 0xffff;
			shadow.own_left = in_shadow > open ? open + covered * (in_shadow - open) : open;
		}
	}
	if (seen && strength > 0.0f && kind >> 16)
	{
		float const weight = (float)(kind >> 16 & 255);
		port_shadow_bodies.weight += weight;
		port_shadow_bodies.sum += weight * (shadow.own_left > 0.0f ? shadow.own_left : PORT_SHADOW_LEFT_OWN / 255.0f);
	}
	shadow.vehicle = (kind & 8) != 0;
	shadow.flies = (kind & 16) != 0;
	shadow.in_hands = (kind & 32) != 0;
	shadow.step = part >= 1.0f ? PORT_SHADOW_STEPS : part > 0.0f ? (int)(part * PORT_SHADOW_STEPS + 0.5f) : 0;
}

/* The next light shines all round. The objects it hangs on are -1 for none. One that is inside a wall gets no shadow from
   the level, which would leave nothing of it */
void port_stencil_shadow_round(float const at[3], float radius, int32_t carrier, int32_t carriers_top, int in_the_open)
{
	if (!port_stencil_shadows_on() || !(radius >= PORT_ROUND_LEAST) || !(kept.object_count || port_level.count))
		return;
	memcpy(port_shadow_round_light.at, at, sizeof(port_shadow_round_light.at));
	port_shadow_round_light.radius = radius;
	port_shadow_round_light.carriers[0] = carrier;
	port_shadow_round_light.carriers[1] = carriers_top;
	port_shadow_round_light.in_the_open = in_the_open;
	port_shadow_round_light.without_count = 0;
}

/* ...and this object has no light of it and casts none of its shadows: other lights give it more */
void port_stencil_shadow_round_without(int32_t object)
{
	if (port_shadow_round_light.radius > 0.0f && port_shadow_round_light.without_count < PORT_ROUND_WITHOUT)
		port_shadow_round_light.without[port_shadow_round_light.without_count++] = object;
}

/* the game's state that tells its draws apart */
void port_stencil_shadow_watch(int32_t const *mode, uint32_t const *view_flags)
{
	if (port_stencil_shadows_on())
	{
		port_shadow_mode = mode;
		port_shadow_view = view_flags;
	}
}

void port_stencil_shadow_end(void)
{
	shadow.ground.known = 0;
	passing.counted = 0;
}

void port_stencil_shadow_test(int on)
{
	port_shadow_states_keep(on);
	if (!on)
		return;
	D3D__RenderState[D3DRS_STENCILENABLE] = TRUE;
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_EQUAL;
	D3D__RenderState[D3DRS_STENCILREF] = 0;
	D3D__RenderState[D3DRS_STENCILMASK] = 255;
	D3D__RenderState[D3DRS_STENCILWRITEMASK] = 0;
	D3D__RenderState[D3DRS_STENCILFAIL] = D3D__RenderState[D3DRS_STENCILZFAIL] = D3D__RenderState[D3DRS_STENCILPASS] =
		D3DSTENCILOP_KEEP;
}

/* The light of a white lamp of the level (the strips of doors and the like are too small) is painted on it as well, and would lie on in its shadow. So what the lamp would add there
   is taken from the picture: the same draw once more, where the stencil is not 0. 1 if there is anything to be taken */
#define PORT_SECOND_PART 0.16f
#define PORT_SECOND_NOW (PORT_SECOND_PART * (float)(port_shadow_round_light.in_the_open >> 4 & 15) / 15.0f)
int port_stencil_shadow_second(int on)
{
	if (!on)
	{
		port_shadow_states_keep(0);
		return 0;
	}
	if (!(port_shadow_round_light.in_the_open & 2) || !(PORT_SECOND_NOW > 0.0f) || !D3D__RenderState[D3DRS_ALPHABLENDENABLE] ||
		D3D__RenderState[D3DRS_SRCBLEND] != D3DBLEND_ONE || (D3D__RenderState[D3DRS_DESTBLEND] != D3DBLEND_ONE &&
		D3D__RenderState[D3DRS_DESTBLEND] != D3DBLEND_CONSTANTCOLOR) || !(D3D__RenderState[D3DRS_COLORWRITEENABLE] & 0x010101))
		return 0;
	port_stencil_shadow_test(1);
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_NOTEQUAL;
	D3D__RenderState[D3DRS_SRCBLEND] = D3DBLEND_CONSTANTCOLOR;
	D3D__RenderState[D3DRS_BLENDCOLOR] = (DWORD)(255.0f * PORT_SECOND_NOW) * 0x010101u;
	D3D__RenderState[D3DRS_DESTBLEND] = D3DBLEND_ONE;
	D3D__RenderState[D3DRS_BLENDOP] = 0x800b;      /* the picture less the draw */
	return 1;
}

int port_stencil_shadow_all_lights(void)
{
	return port_stencil_shadows_on();
}
