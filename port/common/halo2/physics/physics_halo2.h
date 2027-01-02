/*
PHYSICS_HALO2.H

Halo 2's physics seam: what Bungie's game code asks its physics library
for, answered over Rukus (port/third_party/rukus, MIT). This header is the
only one the rest of the engine includes from this folder (README.md).

What the game asks is read from Kirk's decomp of the game side,
kirklandsig/halo2-decompiled 3768648, K/src/physics/ and the 67 game files
that call the library's physlib_ functions, cited per function. Nothing
here comes from the library itself (K/src/physics_library/ is never read).

Units: Halo 2's world units (1 wu = 3.048 m) and seconds, as the game's
code has them; Rukus works in metres and the seam converts. Masses are kg,
inertia kg wu^2. Rotations are quaternions x y z w.

The same ABI rule as rukus.h: ints, unsigned ints, floats and pointers
cross it; no structure by value. Bodies, phantoms and joints are ints,
>= 0; -1 none.

SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-FileCopyrightText: Halo 2's game code as decompiled by kirklandsig (halo2-decompiled)
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef PHYSICS_HALO2_H
#define PHYSICS_HALO2_H

#ifdef __cplusplus
extern "C" {
#endif

/* ---------- the collision layers (K/include/physics/physics_model_body_assembly.h,
K/src/physics/physlib_world_creation.cpp); the same numbers as Rukus's
RUKUS_H2_*, and one for phantoms */
enum
{
	HALO2_LAYER_DEFAULT = 0,
	HALO2_LAYER_FIXED = 1,
	HALO2_LAYER_OVERRIDE = 2,
	HALO2_LAYER_CRATE_MID_LEVEL = 3,
	HALO2_LAYER_CRATE_LOW_LEVEL = 4,
	HALO2_LAYER_CRATE_HIGH_LEVEL = 5,
	HALO2_LAYER_MACHINE = 6,
	HALO2_LAYER_MACHINE_NO_LEVEL = 7,
	HALO2_LAYER_MACHINE_KEYFRAMED = 8,
	HALO2_LAYER_BIPED = 9,
	HALO2_LAYER_BIPED_FALLEN = 10,
	HALO2_LAYER_BIPED_DEPLETED = 11,
	HALO2_LAYER_VEHICLE = 12,
	HALO2_LAYER_UNASSIGNED = 13,
	HALO2_LAYER_VEHICLE_NO_LEVEL = 14,
	HALO2_LAYER_CREATURE = 15,
	HALO2_LAYER_PHANTOM = 16,
	HALO2_LAYER_COUNT = 17,
};

/* the mask of the layers a layer meets, as the game's filter has it
(physlib_world_create @retail 0x1c2d40): every pair meets but the ones it
lists */
unsigned int halo2_physics_layer_collides(int layer);

/* ---------- the level

A structure BSP's collision geometry as the tag holds it (the layouts of
K/include/physics/collision_bsp_queries.h and structure_geometry.h: the
s_bsp3d block at sbsp +0x14). The reader hands the seam the element
arrays; the seam reads nothing else of the tag. */
struct halo2_collision_plane
{
	float i, j, k, d;
};

struct halo2_collision_surface
{
	unsigned short plane_index; /* the high bit: the plane reversed */
	unsigned short first_edge_index;
	unsigned char flags;
	unsigned char breakable_index;
	short material_index;
};

struct halo2_collision_edge
{
	unsigned short vertices[2];
	unsigned short next[2];
	short surfaces[2];
};

struct halo2_collision_vertex
{
	float position[3];
	unsigned short first_edge_index;
	unsigned short pad;
};

struct halo2_physics_level
{
	int plane_count;
	struct halo2_collision_plane const *planes;
	int surface_count;
	struct halo2_collision_surface const *surfaces;
	int edge_count;
	struct halo2_collision_edge const *edges;
	int vertex_count;
	struct halo2_collision_vertex const *vertices;
};

/* a level surface's key, as the game names the children of the level's
shape (K/include/physics/physlib_bsp_surface_keys.h): the kind in the top
3 bits (1 a structure surface), the index in the low 16 */
#define HALO2_LEVEL_KEY_KIND_SHIFT 29
#define HALO2_LEVEL_KEY_INDEX_MASK 0xffffu
#define HALO2_LEVEL_KEY_STRUCTURE_SURFACE 0x20000000u
#define HALO2_SURFACE_EXCLUDED_FLAG 0x10

/* ---------- events, told after each step on the caller's thread */
struct halo2_physics_events
{
	void *context;
	/* two bodies began touching; speed the closing speed, wu/s; surface_a
	and surface_b the keys touched (a level surface's, a model part's) */
	void (*contact_added)(void *context, int body_a, int body_b, unsigned int surface_a, unsigned int surface_b,
		float const point[3], float const normal[3], float speed);
	void (*contact_removed)(void *context, int body_a, int body_b);
	/* a moving body woke (1) or went to sleep (0): the game's late update */
	void (*activation)(void *context, int body, unsigned int user, int awake);
	void (*phantom_enter)(void *context, int phantom, int body);
	void (*phantom_leave)(void *context, int phantom, int body);
	void (*body_removed)(void *context, int body, unsigned int user);
	/* (NULL: every surface there) the game's answer for a level surface
	key that a body is about to touch: 0 it is gone (a broken pane;
	physlib_surface_key_is_active @retail 0x1ef3e0) */
	int (*surface_active)(void *context, unsigned int key);
	/* (NULL: friction 1, restitution 0) a level surface's friction and
	restitution, from its material in the globals (physlib_get_contact_material
	@retail 0x182b90); the two sides of a contact meet as the square root of
	their product (physlib_combine_contact_materials @retail 0x277ec0) */
	void (*surface_material)(void *context, unsigned int key, float *friction, float *restitution);
};

/* ---------- the world, one per loaded structure BSP
(physlib_start_structure_simulation @retail 0x1c2690) */
struct halo2_physics_world_desc
{
	/* (0: 1024) */
	int max_bodies;
	/* the game's gravity, wu/s^2 (the physics globals'), which the seam
	adds to awake moving bodies before each step, as
	physlib_component_step_velocities does; the library's own is 0 */
	float gravity;
	struct halo2_physics_events events;
};

void halo2_physics_world_desc_init(struct halo2_physics_world_desc *desc);
/* the world made and the level's fixed body in it (level NULL: a world with
no level): 1 done */
int halo2_physics_world_create(struct halo2_physics_world_desc const *desc, struct halo2_physics_level const *level);
void halo2_physics_world_dispose(void);
int halo2_physics_world_exists(void);
/* the level's fixed body, -1 none */
int halo2_physics_level_body(void);
/* the triangles the level's mesh was made of (a polygon of n sides: n-2) */
int halo2_physics_level_triangles(void);

/* one tick of seconds (physlib_world_step @retail 0x1c3d30): the caps and
the gravity on awake moving bodies, then the step, then the events */
void halo2_physics_world_step(float seconds);

/* a hash of every body's place, turn and velocities (the state a replay
must match) */
unsigned int halo2_physics_state_hash(void);

/* ---------- bodies from a physics model

A model's parts in the body's frame, world units: HALO2_PART_SPHERE (a,
radius), _PILL (a and b, the ends of its middle segment; radius), _BOX (a
rounded box: half, the half extents of its core, radius the rounding,
placed at position turned by rotation), _HULL (points, point_count of
them, x y z each). */
enum
{
	HALO2_PART_SPHERE = 0,
	HALO2_PART_PILL,
	HALO2_PART_BOX,
	HALO2_PART_HULL,
};

struct halo2_physics_part
{
	int type;
	float radius;
	float a[3], b[3];
	float half[3], position[3], rotation[4];
	float const *points;
	int point_count;
	float friction, restitution;
	/* the game's key for the part (its material, its place in the model) */
	unsigned int key;
};

/* the motion a physics model's body asks for (K
physlib_component_body_creation.cpp: 2 to 5 moving, 6 keyframed, 7 fixed) */
enum
{
	HALO2_MOTION_MOVING = 2,
	HALO2_MOTION_KEYFRAMED = 6,
	HALO2_MOTION_FIXED = 7,
};

/* the object kinds the layer rule reads (K/include/objects/object_kinds.h) */
enum
{
	HALO2_OBJECT_BIPED = 0,
	HALO2_OBJECT_VEHICLE = 1,
	HALO2_OBJECT_MACHINE = 7,
	HALO2_OBJECT_CRATE = 11,
	HALO2_OBJECT_CREATURE = 12,
};

/* a model body's flags (K physics_model_body_assembly.h) */
#define HALO2_RIGID_BODY_OVERRIDE_LAYER 0x2
#define HALO2_RIGID_BODY_NO_LEVEL_COLLISION 0x8

/* the layer of a body from a physics model
(physlib_component_select_collision_layer @retail 0x1d69d0): level the
highest body level of the group (crates), depleted a biped's body
depleted */
int halo2_physics_select_layer(int object_type, int motion, int level, unsigned int body_flags, int depleted);

struct halo2_physics_body_desc
{
	struct halo2_physics_part const *parts;
	int part_count;
	/* the body's place in the world, and its turn */
	float position[3], rotation[4];
	int motion;
	int layer;
	/* the object's index in its pool: the body never meets its own object's
	other bodies (the filter group, index + 1); fallen: a fallen biped's,
	whose bodies share one group (0x802) */
	int object_index;
	int fallen;
	/* kg; inertia kg wu^2 about the centre of mass, in the body's frame (all
	0: the shape's at mass); center_of_mass in the body's frame
	(has_center_of_mass 0: the shape's) */
	float mass;
	float inertia[9];
	float center_of_mass[3];
	int has_center_of_mass;
	float linear_drag, angular_drag;
	/* the game's value for the body (its component, its object) */
	unsigned int user;
	/* nonzero: the seam's gravity left off (a component's ignores_gravity) */
	int no_gravity;
	/* a physics model's deactivation scale (0: 1) */
	float sleep_scale;
};

void halo2_physics_body_desc_init(struct halo2_physics_body_desc *desc);
/* the body made and in the world (physlib_component_create_rigid_body
@retail 0x1d70d0): friction 1 and restitution 0, the parts' own
materials in each contact; -1 none */
int halo2_physics_body_create(struct halo2_physics_body_desc const *desc);
void halo2_physics_body_destroy(int body);
void halo2_physics_body_get(int body, float position[3], float rotation[4]);
void halo2_physics_body_set(int body, float const position[3], float const rotation[4], int wake);
void halo2_physics_body_velocity(int body, float linear[3], float angular[3]);
void halo2_physics_body_set_velocity(int body, float const linear[3], float const angular[3]);
/* the velocity of the body at point (physlib_component_rigid_body_point_velocity_get) */
void halo2_physics_body_point_velocity(int body, float const point[3], float velocity[3]);
/* a change of velocity at point (NULL: the centre of mass), as
physlib_object_apply_impulse gives it */
void halo2_physics_body_push(int body, float const velocity_change[3], float const point[3]);
/* a keyframed body taken to its pose over seconds */
void halo2_physics_body_keyframe(int body, float const position[3], float const rotation[4], float seconds);
void halo2_physics_body_set_layer(int body, int layer);
int halo2_physics_body_layer(int body);
int halo2_physics_body_active(int body);
void halo2_physics_body_wake(int body);
/* put to sleep: an object that enters the world at rest
(physlib_component_add_to_world, physlib_component_insertion.cpp) */
void halo2_physics_body_sleep(int body);
float halo2_physics_body_mass(int body);
unsigned int halo2_physics_body_user(int body);
/* the bodies that touch each other, awake, after the last step: the
body's group (-1 none) and a group's bodies (physlib_trim_crowded_islands
looks at islands of more than 24 pairs) */
int halo2_physics_body_group(int body);
int halo2_physics_group_bodies(int group, int *bodies, int most);

/* ---------- queries */
struct halo2_physics_hit
{
	float fraction;
	float point[3], normal[3];
	int body;
	unsigned int user, surface;
};

/* the first hit of the segment from to to against the layers layer's mask
meets (-1: every layer), leaving out excluded_object's bodies (-1 none):
1 a hit */
int halo2_physics_ray(float const from[3], float const to[3], int layer, int excluded_object,
	struct halo2_physics_hit *hit);
/* does a pill of radius about a..b (a sphere when a is b) overlap a body
its layer meets, not of excluded_object ("can I stand here":
physlib_shape_has_contact): the count, the bodies into bodies (NULL: not
given) */
int halo2_physics_pill_overlaps(float const a[3], float const b[3], float radius, int layer, int excluded_object,
	int *bodies, int most);
/* (ours) the clear-position query's questions (the guarantees are in
physics_halo2_queries.cpp): how many bodies a layer meets, not of
excluded_object, that body's own shape overlaps when placed at position
and rotation (0: it fits there; touching counts); and the segment's first
hit, as halo2_physics_ray, passing through ignored_body too (-1 none) */
int halo2_physics_body_overlaps(int body, float const position[3], float const rotation[4], int layer,
	int excluded_object, int *bodies, int most);
int halo2_physics_ray_ignoring(float const from[3], float const to[3], int layer, int excluded_object,
	int ignored_body, struct halo2_physics_hit *hit);
/* the moving bodies in the box low..high woken (a surface broke there:
physlib_wake_objects_in_bounds): how many */
int halo2_physics_wake_in_box(float const low[3], float const high[3]);
/* the closest points of two bodies no more than most apart: the distance
(< 0 overlapping), a value over most none (physlib_components_find_closest_points) */
float halo2_physics_closest(int body_a, int body_b, float most, float point_a[3], float point_b[3]);

/* ---------- phantoms: volumes that know what is inside them (a lift, a
man cannon). How a phantom pushes is the game's
(K/src/physics/physlib_phantom_forces.cpp), on the bodies' velocities. */
/* a box low..high (its frame's) placed at position turned by rotation,
seeing the layers that meet HALO2_LAYER_PHANTOM; -1 none */
int halo2_physics_phantom_box(float const low[3], float const high[3], float const position[3],
	float const rotation[4], int object_index, unsigned int user);
/* the bodies inside after the last step: how many */
int halo2_physics_phantom_overlaps(int phantom, int *bodies, int most);

/* ---------- joints: a physics model's six constraint kinds, built as
joint_constraint_create in K/src/physics/physlib_component_constraints.cpp
(physlib_component_build_constraints @retail 0x1d77d0) builds them */
enum
{
	HALO2_JOINT_HINGE = 0,
	HALO2_JOINT_LIMITED_HINGE,
	HALO2_JOINT_RAGDOLL,
	HALO2_JOINT_BALL,
	HALO2_JOINT_STIFF_SPRING,
	HALO2_JOINT_PRISMATIC,
};

struct halo2_physics_joint_desc
{
	int kind;
	/* body_b -1: the world (its side in the world's frame) */
	int body_a, body_b;
	/* each side's frame in its own body's, world units, as the model's
	joint gives it: the pivot (its translation), axis its column 2 (a
	hinge's axle, a ragdoll's plane axis, a slider's axis) and reference
	its column 1 (a hinge's zero, a ragdoll's twist axis, a slider's
	square) */
	float pivot_a[3], axis_a[3], reference_a[3];
	float pivot_b[3], axis_b[3], reference_b[3];
	/* the tag's values as it holds them: degrees (either order), or world
	units. Limited hinge: minimum, maximum. Ragdoll: twist minimum and
	maximum, cone minimum and maximum, plane minimum and maximum. Slider:
	minimum and maximum travel. Spring: the rest length. */
	float values[6];
	/* the tag's strength (a limited hinge's, a ragdoll's, a slider's
	friction), and its override's (0: none) */
	float strength, override_strength;
};

void halo2_physics_joint_desc_init(struct halo2_physics_joint_desc *desc);
int halo2_physics_joint_create(struct halo2_physics_joint_desc const *desc);
void halo2_physics_joint_destroy(int joint);
/* limits and friction scaled (physlib_component_scale_joint_limits) */
void halo2_physics_joint_scale(int joint, float limit_scale, float friction_scale);

#ifdef __cplusplus
}
#endif

#endif
