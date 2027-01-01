/*
rukus.h: Rukus's C interface.

Rukus is a physics module built on Jolt Physics (Jorrit Rouwe and
contributors, MIT; Jolt/ in this repository). This header is the only part
a game sees: worlds, shapes, bodies, ragdoll rigs and their joints, and the
queries the games ask. Nothing here names a Jolt type.

Rules for every function and structure here:
- Only ints, unsigned ints, floats and pointers cross it (and size_t in
  the memory hooks): no double, no 64-bit integer, no long, no structure
  passed or returned by value. A
  caller built with another ABI's rules for those (an old console's, a
  32-bit game's) can still call it.
- Units are the caller's (Rukus was tuned in metres, kilograms and
  seconds). Rotations are quaternions x y z w. Matrices are 3x3, row major.
- Worlds are stepped on the caller's thread; one thread at a time per
  world.
- A body or a rig is an int, >= 0; -1 means none. Numbers are per world and
  not reused within a world's life.

SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: MIT
*/

#ifndef RUKUS_H
#define RUKUS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RUKUS_VERSION_MAJOR 0
#define RUKUS_VERSION_MINOR 3

typedef struct rukus_world rukus_world;
typedef struct rukus_shape rukus_shape;

/* ---------- the library */

/* the memory and log hooks, set once by rukus_init (any hook NULL: the C
heap's, or no log). reallocate gets the block's old size. log gets one
line, without a newline. */
struct rukus_hooks
{
	void *(*allocate)(size_t size);
	void *(*reallocate)(void *block, size_t old_size, size_t new_size);
	void (*free)(void *block);
	void *(*aligned_allocate)(size_t size, size_t alignment);
	void (*aligned_free)(void *block);
	void (*log)(const char *line);
};

/* the library ready (its hooks set, its types registered); only the first
call does anything; 1 done */
int rukus_init(struct rukus_hooks const *hooks);
int rukus_initialized(void);

/* ---------- math helpers: the engine's own math, so a caller's rotation is
bit for bit what the engine would have made itself */
void rukus_quat_normalize(float const in[4], float out[4]);
/* the shortest turn taking direction from to direction to (both unit) */
void rukus_quat_from_to(float const from[3], float const to[3], float out[4]);
/* a turn of angle radians about axis (unit) */
void rukus_quat_rotation(float const axis[3], float angle, float out[4]);

/* ---------- shapes

A shape's rotation (rukus_shape_transformed, a compound's parts) is used as
given and must be unit length (rukus_quat_normalize); a body's and a rig
part's are normalized by Rukus.

A shape is counted: each rukus_shape_* that makes one hands back one
reference, released with rukus_shape_release. A shape put into another
shape, or into a body, is held by it, so the caller may release its own
reference at once. NULL: none made (the reason logged). */

/* a friction and restitution of a shape's own, which a world's contact
callback sees (rukus_contact.material) */
struct rukus_material
{
	float friction, restitution;
};

/* (material: NULL none) */
rukus_shape *rukus_shape_sphere(float radius, struct rukus_material const *material);
/* a box of half extents half, its edges rounded inside by convex_radius */
rukus_shape *rukus_shape_box(float const half[3], float convex_radius, struct rukus_material const *material);
/* a capsule along Y: half_height the half length of its middle segment */
rukus_shape *rukus_shape_capsule(float half_height, float radius, struct rukus_material const *material);
/* a capsule (a pill) about the segment a..b, as a shape to place at
position, turned by rotation (the capsule's Y along a..b); a sphere at the
middle when a and b are under 1e-4 apart */
rukus_shape *rukus_shape_capsule_between(float const a[3], float const b[3], float radius,
	struct rukus_material const *material, float position[3], float rotation[4]);
/* a cylinder along Y */
rukus_shape *rukus_shape_cylinder(float half_height, float radius, float convex_radius);
/* the convex hull of point_count points (x y z each; 4 or more for a
solid: too few, or all in a plane, and none is made) */
rukus_shape *rukus_shape_hull(float const *points, int point_count, float convex_radius,
	struct rukus_material const *material);
/* several spheres as one (a dead biped's): centres x y z each, a radius
each */
rukus_shape *rukus_shape_spheres(float const *centres, float const *radii, int count,
	struct rukus_material const *material);

/* ---------- a physics model's shapes

A body's shape as a game's physics model gives it: parts of four kinds,
each with its own material and key, in the body's frame. What each reads:
- RUKUS_MODEL_SPHERE: a, its centre; radius.
- RUKUS_MODEL_PILL: a and b, the ends of its middle segment; radius (ends
  closer than 1e-4: a sphere).
- RUKUS_MODEL_BOX: a rounded box: half, the half extents of its core;
  radius, the rounding around it (the solid reaches half + radius); placed
  at position, turned by rotation.
- RUKUS_MODEL_HULL: points (point_count of them, x y z each, 4 or more),
  the outside of a convex solid; radius its rounding, taken inside it (0:
  0.02 m).
Parts of no size, or a hull of too few points, are left out. */
enum
{
	RUKUS_MODEL_SPHERE = 0,
	RUKUS_MODEL_PILL,
	RUKUS_MODEL_BOX,
	RUKUS_MODEL_HULL,
};

struct rukus_model_shape
{
	int type;
	float radius;
	float a[3], b[3];
	float half[3], position[3], rotation[4];
	float const *points;
	int point_count;
	struct rukus_material material;
	/* (rukus_shape_set_key) */
	unsigned int key;
};

/* the parts as one shape (one part: itself, moved and turned if need be;
more: a compound), its centre of mass moved to center_of_mass (NULL: the
shape's own); NULL none made (no part left) */
rukus_shape *rukus_shape_model(struct rukus_model_shape const *parts, int count, float const center_of_mass[3]);

/* shape moved to position and turned by rotation in the new shape's frame */
rukus_shape *rukus_shape_transformed(rukus_shape *shape, float const position[3], float const rotation[4]);

struct rukus_compound_part
{
	rukus_shape *shape;
	float position[3], rotation[4];
};
/* the parts, fixed together */
rukus_shape *rukus_shape_compound(struct rukus_compound_part const *parts, int count);

/* a static triangle mesh: vertices x y z, triangles three vertex indices
each, counter-clockwise seen from the front (an index out of range reads as
0). A mesh of more than piece_triangles triangles (> 0) is made in spatial
pieces of at most that many, each split at the median of its triangles'
centres along its longest side, under one compound: a mesh's build holds
some 250 bytes a triangle at once, and pieces keep that small. stop, when
given, is asked before each piece: nonzero stops the build (NULL made). A
piece all of degenerate triangles is left out. */
struct rukus_mesh_options
{
	int piece_triangles;
	int (*stop)(void *context);
	void *context;
	/* (NULL none) each triangle's key, the game's number for its surface,
	which a contact on it reports (rukus_body_info.surface) */
	unsigned int const *surface;
};
rukus_shape *rukus_shape_mesh(float const *vertices, int vertex_count, int const *triangles, int triangle_count,
	struct rukus_mesh_options const *options);
/* (the number of pieces the last rukus_shape_mesh made: 1 when it made one) */
int rukus_shape_mesh_last_pieces(void);

/* shape with its centre of mass moved by offset (the shape where it was) */
rukus_shape *rukus_shape_offset_center_of_mass(rukus_shape *shape, float const offset[3]);
void rukus_shape_center_of_mass(rukus_shape const *shape, float center[3]);
/* the shape's inertia (about its centre of mass) at mass, from its volume */
void rukus_shape_inertia(rukus_shape const *shape, float mass, float inertia[9]);
void rukus_shape_release(rukus_shape *shape);
/* a shape's key: the game's number for it (a physics model's part, say),
which a contact on it reports (rukus_body_info.surface). It is the leaf
shape's: given a moved, turned or offset shape, the one inside takes it.
Set it before the shape is put in a body; every body holding the shape
sees it. (0 until set) */
void rukus_shape_set_key(rukus_shape *shape, unsigned int key);
unsigned int rukus_shape_key(rukus_shape const *shape);

/* ---------- worlds

A world's bodies sit in object layers (0..RUKUS_LAYERS-1). Two bodies can
meet only when each layer's collides mask has the other's bit. A layer's
broad value groups it for the broad phase: 0 for what never moves, 1 for
the rest.

Past their layers, two bodies of the same nonzero system group
(rukus_body_desc.system_group) never meet: an object's own bodies, or all
of a title's dead bodies. And a world's allow callback, when it has one, is
asked of each pair of parts about to touch: 0 and they do not (a surface
switched off, a volume's rule). */
enum
{
	RUKUS_LAYERS = 32,
};

struct rukus_contact;
struct rukus_profile;

/* called during rukus_world_step for each touching pair's contact, new
(added 1) or kept from the last step (added 0): it may change the pair's
combined friction and restitution, which come in as the engine's defaults
(friction the square root of the product, restitution the larger). */
typedef void (*rukus_contact_callback)(void *context, struct rukus_contact const *contact, float *friction,
	float *restitution);

struct rukus_body_info
{
	int layer;
	int motion;
	unsigned int user;
	float friction, restitution;
	/* the material of the shape part touching, from the shape's own
	(rukus_shape_* material); has_material 0: the shape has none there */
	int has_material;
	struct rukus_material material;
	/* the body's number; the key of the surface touched: a mesh triangle's
	(rukus_mesh_options.surface) or the shape part's (rukus_shape_set_key) */
	int body;
	unsigned int surface;
};

struct rukus_contact
{
	int added;
	struct rukus_body_info a, b;
	/* the first contact point, on a, and the normal from a toward b (the
	world); reversed_normal the normal from b toward a, as the engine
	negates it */
	float point[3], normal[3], reversed_normal[3];
	/* the speed a's and b's points at point close along normal (> 0 toward
	each other) */
	float closing_speed;
	/* how far the two are inside each other along normal at their deepest
	point (> 0 overlapping, < 0 a gap still open) */
	float depth;
};

struct rukus_world_desc
{
	int max_bodies;
	/* (0: 4096 and 1024) */
	int max_body_pairs, max_contact_constraints;
	float gravity[3];
	unsigned int collides[RUKUS_LAYERS];
	unsigned char broad[RUKUS_LAYERS];
	/* the solver's iterations (0: the engine's 10 and 2) */
	int velocity_steps, position_steps;
	/* a body asleep when its points move under sleep_velocity for sleep_time
	(0: the engine's 0.03 m/s and 0.5 s) */
	float sleep_velocity, sleep_time;
	/* the step's fixed temporary memory, bytes (0: 1 MB); past it a step's
	extra blocks come from the hooks */
	unsigned int temporary_bytes;
	rukus_contact_callback contact;
	void *contact_context;
	/* (NULL: all allowed) each pair of parts about to touch, each step they
	do: nonzero to let them (a's and b's friction and restitution are the
	bodies', has_material 0) */
	int (*allow)(void *context, struct rukus_body_info const *a, struct rukus_body_info const *b);
	void *allow_context;
	/* (NULL none) the title's rules, applied by the world */
	struct rukus_profile const *profile;
};

/* a desc of the defaults: nothing collides */
void rukus_world_desc_init(struct rukus_world_desc *desc);

/* ---------- title profiles

A profile is one title's way of using the engine: its layers and who
meets whom, the caps on speed and spin, how two sides' friction and
restitution combine, when a contact between two very unequal masses is
evened out, the solver's iterations and the stillness that lets a body
sleep. A world made from one (rukus_world_desc_from_profile) applies its
rules itself: before each step the caps on its awake moving bodies; in
each contact the combination, the vehicle rule and the mass ratio, before
the world's contact callback (which may still change them). Lengths are
metres, as everywhere in Rukus; metres_per_unit says how the title's world
units convert. Every value a title's tags hold is still the game's to pass.

A value of 0 turns its rule off. What a title's page marks "to measure"
is the engine's own until measured. */
enum
{
	RUKUS_TITLE_HALO2 = 2,
	RUKUS_TITLE_HALO3 = 3,
	RUKUS_TITLE_ODST = 4,
	RUKUS_TITLE_REACH = 5,
};

/* Halo 2's layers (Docs/BEHAVIOR-H2.md 1.2), and one for phantoms */
enum
{
	RUKUS_H2_DEFAULT = 0,
	RUKUS_H2_LEVEL = 1,
	RUKUS_H2_LEVEL_ONLY = 2,
	RUKUS_H2_CRATE_MEDIUM = 3,
	RUKUS_H2_CRATE_SMALL = 4,
	RUKUS_H2_CRATE_HUGE = 5,
	RUKUS_H2_MACHINE = 6,
	RUKUS_H2_MACHINE_NO_LEVEL = 7,
	RUKUS_H2_MACHINE_ANIMATED = 8,
	/* a living biped, and a ragdoll's parts */
	RUKUS_H2_BIPED = 9,
	RUKUS_H2_DEAD = 10,
	RUKUS_H2_DEAD_AT_REST = 11,
	RUKUS_H2_VEHICLE = 12,
	RUKUS_H2_VEHICLE_NO_LEVEL = 14,
	RUKUS_H2_CREATURE = 15,
	RUKUS_H2_PHANTOM = 16,
};

/* Halo 3's groups (Docs/halo3-game-physics.md 4.1), and one for phantoms */
enum
{
	RUKUS_H3_DEFAULT = 0,
	RUKUS_H3_LEVEL = 1,
	RUKUS_H3_RELAXED_BIPED = 2,
	RUKUS_H3_CRATE_MEDIUM = 3,
	RUKUS_H3_CRATE_SMALL = 4,
	RUKUS_H3_CRATE_LARGE = 5,
	RUKUS_H3_WEAPON = 6,
	RUKUS_H3_EQUIPMENT = 7,
	RUKUS_H3_DEPLOYABLE = 8,
	RUKUS_H3_MACHINE = 9,
	RUKUS_H3_MACHINE_FLAGGED = 10,
	RUKUS_H3_BIPED = 11,
	RUKUS_H3_DEAD = 12,
	RUKUS_H3_JUST_DEAD = 13,
	RUKUS_H3_RAGDOLL = 14,
	RUKUS_H3_VEHICLE = 15,
	RUKUS_H3_VEHICLE_FLAGGED = 16,
	RUKUS_H3_DEBRIS_LARGE = 17,
	RUKUS_H3_DEBRIS_SMALL = 18,
	RUKUS_H3_PROXY = 19,
	RUKUS_H3_GROUP_20 = 20,
	RUKUS_H3_CHARACTER = 21,
	RUKUS_H3_PROJECTILE_VOLUME = 22,
	RUKUS_H3_GROUP_23 = 23,
	RUKUS_H3_SCENERY_DYNAMIC = 24,
	RUKUS_H3_PHANTOM = 25,
};

struct rukus_profile
{
	int title;
	float metres_per_unit;
	/* the gravity the game adds to its bodies itself, m/s^2 (the world's
	own is 0); a tick, seconds */
	float gravity, tick;
	/* m/s and radians a second */
	float top_speed, top_spin;
	/* the game's margin, m */
	float tolerance;
	/* two moving bodies' masses further apart than this: the heavier taken
	as this many times the lighter in their contact */
	float mass_ratio;
	/* a body of biped_layer against one of vehicle_layers moving faster
	than this at the contact, m/s: no friction and full bounce */
	float vehicle_throw_speed;
	int biped_layer;
	unsigned int vehicle_layers;
	/* the layer a title's phantoms sit in, and the level's */
	int phantom_layer, level_layer;
	/* each side's friction and restitution (the shape's material where it
	has one, else its body's) combined as the square root of their
	product: 1 */
	int combine_square_root;
	int velocity_steps, position_steps;
	float sleep_velocity, sleep_time;
	unsigned int collides[RUKUS_LAYERS];
	unsigned char broad[RUKUS_LAYERS];
};

/* the title's profile: 1, in profile; 0 no profile yet (profile left) */
int rukus_profile_get(int title, struct rukus_profile *profile);
/* desc made for the profile (desc_init first): its layers, iterations,
sleep, no gravity, and the profile's rules (copied at rukus_world_create) */
void rukus_world_desc_from_profile(struct rukus_world_desc *desc, struct rukus_profile const *profile);
rukus_world *rukus_world_create(struct rukus_world_desc const *desc);
void rukus_world_destroy(rukus_world *world);
/* dt seconds on, in collision_steps steps (at least 1) */
void rukus_world_step(rukus_world *world, float dt, int collision_steps);
/* after the static bodies and the first others are in */
void rukus_world_optimize(rukus_world *world);
/* a layer's collides mask changed (give the other layers' bits to match);
pairs touching that no longer may come apart in the next step */
void rukus_world_set_collides(rukus_world *world, int layer, unsigned int collides);
int rukus_world_body_count(rukus_world const *world);
int rukus_world_max_bodies(rukus_world const *world);
int rukus_world_active_bodies(rukus_world const *world);
/* a ray from origin along direction (its length the ray's) against every
body but the phantoms: the fraction of it to the first hit, -1 none */
float rukus_world_ray(rukus_world *world, float const origin[3], float const direction[3]);

/* ---------- queries

What a query meets: bodies in the layers of layers (0: all), but not
ignore_body, nor one of ignore_system_group (0: none), nor a phantom
unless phantoms is set. Convex bodies are solid (a ray starting inside
hits at 0); a mesh's triangles are hit from either side. */
struct rukus_query_filter
{
	unsigned int layers;
	int ignore_body;
	unsigned int ignore_system_group;
	int phantoms;
};

/* a filter that meets every body but the phantoms */
void rukus_query_filter_init(struct rukus_query_filter *filter);

/* the first thing a ray or a moving shape met: the fraction of its path,
the point, the normal (out of what was hit), the body, its user value, and
the surface key there */
struct rukus_hit
{
	float fraction;
	float point[3], normal[3];
	int body;
	unsigned int user, surface;
};

/* (filter NULL: rukus_query_filter_init's) 1 a hit, in hit; 0 none */
int rukus_world_ray_hit(rukus_world *world, float const origin[3], float const direction[3],
	struct rukus_query_filter const *filter, struct rukus_hit *hit);
/* shape, placed at position and turned by rotation, moved along direction
(its length the path's): 1 the first hit, in hit (the point on what was
hit); 0 none. A shape already touching at the start hits at 0. */
int rukus_world_cast(rukus_world *world, rukus_shape const *shape, float const position[3], float const rotation[4],
	float const direction[3], struct rukus_query_filter const *filter, struct rukus_hit *hit);
/* the bodies shape overlaps, placed so ("can I stand up here"), into
bodies, at most most, each once: how many */
int rukus_world_overlap(rukus_world *world, rukus_shape const *shape, float const position[3], float const rotation[4],
	struct rukus_query_filter const *filter, int *bodies, int most);
/* the bodies whose bounds touch the box low..high into bodies, at most most:
how many; wake nonzero: each moving one woken (the level changed there) */
int rukus_world_bodies_in_box(rukus_world *world, float const low[3], float const high[3],
	struct rukus_query_filter const *filter, int *bodies, int most, int wake);
/* the closest points of two bodies no further apart than most: their
distance (< 0: overlapping that deep), the points on each; a body missing
or further apart: a value over most, the points not set */
float rukus_body_closest(rukus_world *world, int body_a, int body_b, float most, float point_a[3], float point_b[3]);

/* ---------- bodies */
enum
{
	RUKUS_STATIC = 0,
	/* moved by the game (an animation): it pushes, nothing pushes it */
	RUKUS_KINEMATIC,
	RUKUS_DYNAMIC,
	RUKUS_KEYFRAMED = RUKUS_KINEMATIC,
};

enum
{
	/* the mass and inertia from the shape (its volume at 1000 kg/m^3) */
	RUKUS_MASS_FROM_SHAPE = 0,
	/* mass given, the inertia the shape's at that mass */
	RUKUS_MASS_GIVEN,
	/* mass and inertia given */
	RUKUS_MASS_AND_INERTIA_GIVEN,
};

enum
{
	/* continuous collision: a fast body does not pass through a thin wall */
	RUKUS_BODY_LINEAR_CAST = 1 << 0,
	RUKUS_BODY_NEVER_SLEEP = 1 << 1,
	/* no ghost contacts on a mesh's inner edges */
	RUKUS_BODY_EDGE_REMOVAL = 1 << 2,
	/* (a kinematic body) meets only dynamic bodies */
	RUKUS_BODY_KINEMATIC_MEETS_DYNAMIC_ONLY = 1 << 3,
	RUKUS_BODY_START_ACTIVE = 1 << 4,
	/* made but not in the world (rukus_body_set_enabled) */
	RUKUS_BODY_START_DISABLED = 1 << 5,
	/* the contact callback is given this body's shape materials
	(rukus_body_info.material) */
	RUKUS_BODY_SHAPE_MATERIALS = 1 << 6,
	/* the body's contacts kept after each step (rukus_body_contacts), and
	its pairs' beginnings and ends told (rukus_listener) */
	RUKUS_BODY_KEEP_CONTACTS = 1 << 7,
	/* (a moving body) it never turns: a living biped's pill */
	RUKUS_BODY_NO_TURNING = 1 << 8,
};

struct rukus_body_desc
{
	rukus_shape *shape;
	float position[3], rotation[4];
	int motion;
	int layer;
	int flags;
	float friction, restitution;
	float linear_damping, angular_damping;
	float gravity_factor;
	/* (0: the engine's 500 m/s, and a quarter turn a step) */
	float max_linear_velocity, max_angular_velocity;
	int mass_mode;
	float mass;
	float inertia[9];
	/* the solver's iterations for this body (0: the world's) */
	int velocity_steps, position_steps;
	unsigned int user;
	/* (0 none) never meets a body of the same system group */
	unsigned int system_group;
	/* (0: 1) the stillness the body must keep to sleep, times the world's
	sleep_velocity: under 1 harder to let sleep, over 1 easier */
	float sleep_scale;
};

/* a desc of the engine's defaults (friction 0.2, damping 0.05, gravity 1,
mass from the shape, identity rotation) */
void rukus_body_desc_init(struct rukus_body_desc *desc);
int rukus_body_create(rukus_world *world, struct rukus_body_desc const *desc);
void rukus_body_destroy(rukus_world *world, int body);
/* in the world or out of it (not stepped, not met, kept) */
void rukus_body_set_enabled(rukus_world *world, int body, int enabled);
int rukus_body_enabled(rukus_world const *world, int body);
void rukus_body_get_transform(rukus_world *world, int body, float position[3], float rotation[4]);
void rukus_body_set_transform(rukus_world *world, int body, float const position[3], float const rotation[4],
	int activate);
/* a kinematic body moved to position and rotation over dt. When it is
already within settle_distance and settle_rotation (the squared length of
the quaternions' difference) of there, it is not moved and its velocity
stops, so it may sleep (0 and 0: always moved). */
void rukus_body_move_kinematic(rukus_world *world, int body, float const position[3], float const rotation[4],
	float dt, float settle_distance, float settle_rotation);
/* (either may be NULL: that one not read, or not changed) */
void rukus_body_get_velocity(rukus_world *world, int body, float linear[3], float angular[3]);
void rukus_body_set_velocity(rukus_world *world, int body, float const linear[3], float const angular[3]);
/* the velocity of the body's point at point (the world's) */
void rukus_body_point_velocity(rukus_world *world, int body, float const point[3], float velocity[3]);
/* a moving body's velocity changed by change at point (NULL: the centre of
mass), whatever its mass: the push the game gives (it turns the body too,
by its inertia), woken */
void rukus_body_add_velocity_at(rukus_world *world, int body, float const change[3], float const point[3]);
/* a force (N) at point (NULL: the centre of mass) for the next step only,
woken */
void rukus_body_add_force(rukus_world *world, int body, float const force[3], float const point[3]);
/* the velocity changed by linear, the body woken */
void rukus_body_add_velocity(rukus_world *world, int body, float const linear[3]);
/* an impulse (mass x velocity) at point (NULL: the centre of mass) */
void rukus_body_add_impulse(rukus_world *world, int body, float const impulse[3], float const point[3]);
/* an angular impulse (kg m^2 / s) */
void rukus_body_add_angular_impulse(rukus_world *world, int body, float const impulse[3]);
/* the body moved to another layer, or system group (0 none) */
void rukus_body_set_layer(rukus_world *world, int body, int layer);
int rukus_body_layer(rukus_world *world, int body);
void rukus_body_set_system_group(rukus_world *world, int body, unsigned int system_group);
/* a dynamic body's mass; 0 any other */
float rukus_body_mass(rukus_world *world, int body);
/* RUKUS_STATIC, RUKUS_KEYFRAMED or RUKUS_DYNAMIC; -1 no body */
int rukus_body_motion(rukus_world *world, int body);
/* the centre of mass, the world's */
void rukus_body_center_of_mass(rukus_world *world, int body, float center[3]);
/* a moving body's inverse inertia in the world's frame (3x3, row major);
zeros any other */
void rukus_body_inverse_inertia(rukus_world *world, int body, float inverse[9]);
/* the world's box around the body */
void rukus_body_bounds(rukus_world *world, int body, float low[3], float high[3]);
unsigned int rukus_body_user(rukus_world *world, int body);
void rukus_body_set_user(rukus_world *world, int body, unsigned int user);
void rukus_body_activate(rukus_world *world, int body);
void rukus_body_deactivate(rukus_world *world, int body);
int rukus_body_active(rukus_world *world, int body);

/* ---------- sleep

A moving body sleeps when its points have moved slower than the world's
sleep_velocity (times its sleep_scale) for sleep_time, and wakes when
something touches it, pushes it or moves it. The game may say no: */
/* 0: the body never sleeps until allowed again (woken if asleep: no) */
void rukus_body_set_sleep_allowed(rukus_world *world, int body, int allowed);
void rukus_body_set_sleep_scale(rukus_world *world, int body, float scale);

/* Groups: after each step, the awake moving bodies that touch each other
(or are joined, or are one rig) are in one group. A body asleep, fixed or
keyframed is in none. A group is numbered 0..rukus_world_group_count-1,
until the next step. */
/* the body's group, -1 none */
int rukus_body_group(rukus_world *world, int body);
int rukus_world_group_count(rukus_world *world);
/* the group's bodies into bodies, at most most: how many it has */
int rukus_world_group_bodies(rukus_world *world, int group, int *bodies, int most);
/* a body pulled toward position and rotation: its velocity and spin turned
weight of the way (0..1) toward those that bring it there in dt, woken */
void rukus_body_drive(rukus_world *world, int body, float const position[3], float const rotation[4], float dt,
	float weight);

/* ---------- contacts after the step

A body made with RUKUS_BODY_KEEP_CONTACTS keeps the contacts of its last
step, one for each pair of touching parts, until the next step. A body
asleep, or not in the world, has none. */
struct rukus_body_contact
{
	/* the other body (-1 none: never so today) and its user value */
	int other;
	unsigned int other_user;
	/* the keys of the surfaces touched: this body's and the other's
	(rukus_body_info.surface) */
	unsigned int surface, other_surface;
	/* 1: the pair of parts began touching in this step */
	int added;
	/* a point of the contact, on this body, and the normal out of the other
	body toward this one */
	float point[3], normal[3];
	/* as rukus_contact's: > 0 overlapping; > 0 closing */
	float depth, closing_speed;
	/* what the pair's friction and restitution were, after the callback */
	float friction, restitution;
};

/* the body's contacts of the last step into contacts, at most most: the
number it had (more than most: the rest left out) */
int rukus_body_contacts(rukus_world *world, int body, struct rukus_body_contact *contacts, int most);

/* ---------- phantoms

A phantom is a volume that pushes nothing and knows what is inside it: a
gravity lift, a man cannon, a holding volume. It is a body (its number one
of the world's bodies: moved with rukus_body_set_transform or
rukus_body_move_kinematic, gone with rukus_body_destroy) that never sleeps
and meets the layers its layer's mask has (those layers' masks must have
its bit too), asleep or awake; never the level's fixed bodies, nor another
phantom. How it pushes what is inside it is the game's to do, on their
velocities. */
struct rukus_phantom_desc
{
	/* the volume: shape, or (shape NULL) the box low..high, placed at
	position and turned by rotation */
	rukus_shape *shape;
	float low[3], high[3];
	float position[3], rotation[4];
	int layer;
	unsigned int user;
	/* (0 none) never sees a body of the same system group */
	unsigned int system_group;
};

/* a desc of a box phantom at the origin, turned by nothing */
void rukus_phantom_desc_init(struct rukus_phantom_desc *desc);
/* the phantom's body, -1 none */
int rukus_phantom_create(rukus_world *world, struct rukus_phantom_desc const *desc);
int rukus_body_is_phantom(rukus_world const *world, int body);
/* the bodies inside the phantom after the last step into bodies, at most
most, in the order they came in: how many there are */
int rukus_phantom_overlaps(rukus_world *world, int phantom, int *bodies, int most);

/* ---------- listeners

Told after each step (rukus_world_step), on the caller's thread, in the
order things happened; a listener may change the world. NULL: not told.
- contact_added: two bodies began touching (their first pair of parts), at
  least one of them with RUKUS_BODY_KEEP_CONTACTS; the contact as the
  callback saw it (its closing speed the speed of the hit).
- contact_removed: the same two stopped touching (their last pair of parts
  apart, or one of them destroyed or taken out of the world).
- body_removed: a body destroyed (rukus_body_destroy, a rig's with the
  rig), told at once, not after the step.
- activation: a moving body woke (awake 1) or went to sleep (0); one woken
  or put to sleep between steps is told after the next step.
- phantom_enter, phantom_leave: a body came into a phantom (its first part
  touching), or left it (its last apart, or destroyed, or taken out of the
  world: told at once then). */
struct rukus_listener
{
	void *context;
	void (*contact_added)(void *context, struct rukus_contact const *contact);
	void (*contact_removed)(void *context, int body_a, int body_b);
	void (*body_removed)(void *context, int body, unsigned int user);
	void (*activation)(void *context, int body, unsigned int user, int awake);
	void (*phantom_enter)(void *context, int phantom, int body);
	void (*phantom_leave)(void *context, int phantom, int body);
};

/* (NULL: none) the listener copied */
void rukus_world_set_listener(rukus_world *world, struct rukus_listener const *listener);

/* ---------- ragdoll rigs

A rig is a tree of dynamic bodies, parents first, each joined to its parent
at its own origin. The joint's frames are given in each body's frame:
- RUKUS_JOINT_HINGE: turns about axis (parent_axes[0..2] on the parent,
  axes[0..2] on this body) between limits[0] and limits[1] radians (the
  range must hold 0), turning measured from parent_axes[3..5] toward
  axes[3..5];
- RUKUS_JOINT_SWING_TWIST: limits[0..5] the low and high of the twist about
  forward, a swing about left and a swing about up (a pyramid), radians,
  each frame given by its forward (parent_axes[0..2], axes[0..2]) and left
  (parent_axes[3..5], axes[3..5]).
joint_friction: the joint's friction, N m. */
enum
{
	RUKUS_JOINT_NONE = 0,
	RUKUS_JOINT_HINGE,
	RUKUS_JOINT_SWING_TWIST,
	/* (rukus_joint_create only) */
	RUKUS_JOINT_BALL,
	RUKUS_JOINT_SPRING,
	RUKUS_JOINT_SLIDER,
	RUKUS_JOINT_LIMITED_HINGE,
	RUKUS_JOINT_RAGDOLL,
	/* (the names the games' tags use) */
	RUKUS_JOINT_STIFF_SPRING = RUKUS_JOINT_SPRING,
	RUKUS_JOINT_PRISMATIC = RUKUS_JOINT_SLIDER,
};

struct rukus_rig_part
{
	int parent;
	int joint;
	rukus_shape *shape;
	float position[3], rotation[4], velocity[3], angular_velocity[3];
	/* (> 0: given, the inertia the shape's at it; else from the shape) */
	float mass;
	float friction, restitution, linear_damping, angular_damping;
	float max_linear_velocity;
	int layer;
	int flags;
	float parent_axes[6], axes[6];
	float limits[6], joint_friction;
};

struct rukus_rig_desc
{
	struct rukus_rig_part const *parts;
	int count;
	/* the parts' and joints' solver iterations (0: the world's) */
	int velocity_steps, position_steps;
	/* parts this many joints apart or fewer never meet (0: only those joined,
	and those overlapping at the start, as always) */
	int no_collision_joints;
	/* (0 none) the parts never meet a body of the same system group */
	unsigned int system_group;
};

int rukus_rig_create(rukus_world *world, struct rukus_rig_desc const *desc);
void rukus_rig_destroy(rukus_world *world, int rig);
int rukus_rig_part_count(rukus_world const *world, int rig);
/* the part's body (a body number the rukus_body_* functions take; it goes
with the rig) */
int rukus_rig_body(rukus_world const *world, int rig, int part);
int rukus_rig_active(rukus_world *world, int rig);
void rukus_rig_set_active(rukus_world *world, int rig, int active);

/* ---------- joints

A joint holds two bodies together, or one body to the world (body_b -1),
outside a rig: a hinged lamp, a crane's arm, a door on a rail. Each side of
it is given in its own body's frame (the world's for the world): pivot, the
point held; axis, the joint's main direction; normal, a second direction
square to axis, which a turn is measured from. A side given off the other's
place is pulled to it as the world steps.
- RUKUS_JOINT_HINGE: turns about axis; limited: between limits[0] and
  limits[1] radians (the range must hold 0), b's turn from a's. friction
  N m.
- RUKUS_JOINT_SWING_TWIST: axis the forward, normal the left; limits[0..5]
  the low and high of the twist about forward, a swing about left and a swing
  about up (a pyramid), radians, always held. friction N m.
- RUKUS_JOINT_BALL: the pivots held together, any turn.
- RUKUS_JOINT_SPRING: the pivots kept limits[0] to limits[1] apart (the same
  twice: a rod). frequency > 0: held softly, a spring of that many turns a
  second and that damping ratio; 0: stiff.
- RUKUS_JOINT_SLIDER (PRISMATIC): slides along axis without turning;
  limited: between limits[0] and limits[1] along it from where the pivots
  meet, b's place from a's (the range must hold 0). friction N.
- RUKUS_JOINT_LIMITED_HINGE: a hinge always limited, between limits[0] and
  limits[1] radians.
- RUKUS_JOINT_RAGDOLL: a ragdoll's joint from its tag's angles, radians:
  the twist about forward between limits[0] and limits[1]; a cone of
  limits[2] that the forward may swing in; a plane range of limits[3] to
  limits[4] for the swing about up. Held as a swing-twist pyramid: about
  left within the cone, about up within the plane range and the cone.
  friction N m.
The two bodies do not meet each other while joined, unless collide is set.
A joint is an int, >= 0; -1 none made. It goes with either of its bodies
(rukus_body_destroy); a rig's part may be joined, and its joint goes with
the rig. */
struct rukus_joint_desc
{
	int kind;
	int body_a, body_b;
	float pivot_a[3], axis_a[3], normal_a[3];
	float pivot_b[3], axis_b[3], normal_b[3];
	int limited;
	float limits[6];
	float friction;
	float frequency, damping;
	int collide;
	/* the solver's iterations for this joint (0: the world's) */
	int velocity_steps, position_steps;
	/* (body_b -1) the world's side pinned where a's is as it is made:
	pivot_b, axis_b and normal_b not read */
	int pin;
};

/* a desc of a ball joint to the world at the origin: axes X, normals Y */
void rukus_joint_desc_init(struct rukus_joint_desc *desc);
int rukus_joint_create(rukus_world *world, struct rukus_joint_desc const *desc);
void rukus_joint_destroy(rukus_world *world, int joint);
/* held or let go (kept, to hold again) */
void rukus_joint_set_enabled(rukus_world *world, int joint, int enabled);
int rukus_joint_enabled(rukus_world const *world, int joint);
/* a hinge's turn (radians) or a slider's place along its axis, b's side
from a's (a body hung from the world as a: the world's from the body's);
0 any other */
float rukus_joint_position(rukus_world const *world, int joint);
int rukus_joint_kind(rukus_world const *world, int joint);
/* the joint's two bodies (b -1: the world) */
void rukus_joint_bodies(rukus_world const *world, int joint, int *body_a, int *body_b);
/* where its pivots are now, the world's, on a and on b */
void rukus_joint_pivots(rukus_world *world, int joint, float pivot_a[3], float pivot_b[3]);
/* its angle limits and its friction as made, times limit_scale and
friction_scale (1 and 1: as made): a ragdoll that starts loose and
stiffens. Angles are held within half a turn each way; a spring's lengths
and a slider's range are not scaled. */
void rukus_joint_scale(rukus_world *world, int joint, float limit_scale, float friction_scale);

#ifdef __cplusplus
}
#endif

#endif /* RUKUS_H */
