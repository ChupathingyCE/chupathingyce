/*
PHYSICS_MODEL_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
physics model tag ('phmo'): rigid bodies, their shapes, nodes, regions,
links and joints, phantoms and materials. Rukus builds its bodies from these
(the physics seam, S6); nothing here is Havok's.

Kirk's notice (K/include/physics/physics_model_blocks.h):
	The physics model tag maps an object's nodes, its moving parts, to rigid
	bodies, links and joints. Start at s_physics_model_tag, the whole tag.
	The other records here are parts of it. Each body names its collision
	shape by a type, an e_shape_key_type, and an index in the block of that
	type. Shapes also name materials. A material can select the rules for a
	phantom, a volume that tracks overlapping objects and can push them.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors), game code only:
K/include/physics/physics_model_blocks.h (the tag, materials, phantom rules,
links, regions and permutations, the element sizes),
K/include/physics/physics_model_body_assembly.h (s_physics_rigid_body and its
flags), K/include/physics/physlib_components.h (s_physics_model_node,
s_physlib_vector4, s_physlib_rotation, e_physics_joint_kind),
K/include/physics/physics_part_tables.h (the sphere and capsule elements),
K/include/physics/shape_child_list.h (lists and their children),
K/include/physics/tag_shape_tree.h (trees),
K/include/physics/shape_contact_listener.h and
K/src/physics/physics_model_shapes.cpp (phantoms, the hull vertex and plane
sizes), K/src/physics/physics_model_blocks.cpp (the joint sizes) and
K/include/physics/physlib_component_constraints.h (the joint frames, limited
hinge and ragdoll limits). Kirk's physics library (src/physics_library,
include/physics_library) is never read: where a shape's inner layout is only
the library's (the box's half extents, a hull's vertex counts), its bytes stay
unnamed here, at the offsets and sizes the game code gives.

A shape element in the tag is the Xbox's in-memory shape: the game installs
its virtual table over the first word at load. Its fields here are the data
around that word (radius, ends, placement). Count and pointer pairs are
blocks, their address an XPTR.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PHYSICS_MODEL_DEFINITIONS_HALO2_H
#define __PHYSICS_MODEL_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define PHYSICS_MODEL_HALO2_GROUP_TAG 0x70686D6FUL /* 'phmo' */

/* The types that a shape key in the tag can name, each the block in which the
shape lies (K e_shape_key_type) */
enum physics_model_shape_type_halo2
{
	_physics_model_shape_halo2_sphere = 0,
	_physics_model_shape_halo2_pill = 1,
	_physics_model_shape_halo2_box = 2,
	_physics_model_shape_halo2_triangle = 3,
	_physics_model_shape_halo2_polyhedron = 4,
	_physics_model_shape_halo2_multi_sphere = 5,
	_physics_model_shape_halo2_phantom = 6,
	_physics_model_shape_halo2_list = 14,
	_physics_model_shape_halo2_tree = 15
};

/* the kinds of joint a physics model can have; each is its own block (K
e_physics_joint_kind, physics_model_blocks.cpp's constraint types) */
enum physics_model_constraint_type_halo2
{
	_physics_model_constraint_halo2_hinge = 0,
	_physics_model_constraint_halo2_limited_hinge,
	_physics_model_constraint_halo2_ragdoll,
	_physics_model_constraint_halo2_stiff_spring,
	_physics_model_constraint_halo2_ball_and_socket,
	_physics_model_constraint_halo2_prismatic,
	NUMBER_OF_PHYSICS_MODEL_CONSTRAINT_TYPES_HALO2
};

/* the sizes of the elements of the shape and joint blocks (K
physics_model_blocks.h, physics_model_shapes.cpp, physics_model_blocks.cpp) */
enum
{
	PHYSICS_MODEL_SHAPE_HEADER_SIZE_HALO2 = 0x20,
	PHYSICS_MODEL_SPHERE_SIZE_HALO2 = 0x80,
	PHYSICS_MODEL_SPHERE_TRANSFORM_OFFSET_HALO2 = 0x30,
	PHYSICS_MODEL_MULTI_SPHERE_SIZE_HALO2 = 0xB0,
	PHYSICS_MODEL_PILL_SIZE_HALO2 = 0x50,
	PHYSICS_MODEL_BOX_SIZE_HALO2 = 0x90,
	PHYSICS_MODEL_BOX_TRANSFORM_OFFSET_HALO2 = 0x40,
	PHYSICS_MODEL_TRIANGLE_SIZE_HALO2 = 0x60,
	PHYSICS_MODEL_POLYHEDRON_SIZE_HALO2 = 0x100,
	PHYSICS_MODEL_POLYHEDRON_FOUR_VECTORS_SIZE_HALO2 = 0x30,
	PHYSICS_MODEL_POLYHEDRON_PLANE_SIZE_HALO2 = 0x10,
	PHYSICS_MODEL_LIST_SIZE_HALO2 = 0x38,
	PHYSICS_MODEL_LIST_ELEMENT_SIZE_HALO2 = 0x8,
	PHYSICS_MODEL_TREE_SIZE_HALO2 = 0x14,
	PHYSICS_MODEL_PHANTOM_SIZE_HALO2 = 0x20,
	PHYSICS_MODEL_HINGE_SIZE_HALO2 = 0x78,
	PHYSICS_MODEL_LIMITED_HINGE_SIZE_HALO2 = 0x84,
	PHYSICS_MODEL_RAGDOLL_SIZE_HALO2 = 0x94,
	PHYSICS_MODEL_STIFF_SPRING_SIZE_HALO2 = 0x7C,
	PHYSICS_MODEL_BALL_AND_SOCKET_SIZE_HALO2 = 0x78,
	PHYSICS_MODEL_PRISMATIC_SIZE_HALO2 = 0x84,
	/* a list keeps up to this many children inline (K k_inline_shape_children) */
	PHYSICS_MODEL_LIST_INLINE_CHILDREN_HALO2 = 4,
	/* the high bit of a list's capacity means it doesn't own its children */
	PHYSICS_MODEL_LIST_CAPACITY_MASK_HALO2 = 0x7FFFFFFF
};

/* physics_model_rigid_body_halo2.flags (K physics_model_body_assembly.h) */
enum
{
	/* on the first body of a group, forces it onto the override layer, which
	ignores the biped, vehicle, crate, machine and creature layers but still
	hits the fixed layer (K k_rigid_body_override_layer_bit) */
	_physics_model_rigid_body_halo2_override_layer_bit = 1,
	_physics_model_rigid_body_halo2_without_impacts_bit = 2,
	/* lets vehicles and movable machines pass through objects on the fixed
	collision layer, also the level itself (K k_rigid_body_no_level_collision_flag) */
	_physics_model_rigid_body_halo2_no_level_collision_bit = 3,
	/* the body whose motion carries riders (K k_physics_body_carrier_motion_flag) */
	_physics_model_rigid_body_halo2_carrier_motion_bit = 4,
	_physics_model_rigid_body_halo2_has_replacement_bit = 5 /* see replacement */
};

/* physics_model_rigid_body_halo2.phantom_flags */
enum
{
	_physics_model_rigid_body_halo2_has_phantom_bit = 0
};

/* physics_model_rigid_body_halo2.motion_type: how the body moves unless the
object overrides it. Adding 2 gives the physics library's motion kind. Modes 0
through 3 let the body move freely; 4 is keyframed (the body follows
prescribed motion); 5 keeps it fixed */
enum
{
	_physics_model_motion_halo2_keyframed = 4,
	_physics_model_motion_halo2_fixed = 5
};

/* physics_model_link_constraint_halo2.flags */
enum
{
	/* the joint can hold the link's nodes together in one body */
	_physics_model_link_constraint_halo2_holds_body_bit = 0,
	_physics_model_link_constraint_halo2_suppresses_impact_bit = 1 /* the joint makes no impact */
};

/* physics_model_node_halo2.flags: its bodies keep their own motion when the
other bodies follow the animation */
enum
{
	_physics_model_node_halo2_keeps_motion_bit = 0
};

/* a phantom type's flags (K physics_model_blocks.h): the object carries a
biped that enters without a carrier */
#define PHYSICS_MODEL_PHANTOM_TYPE_HALO2_SETS_BIPED_CARRIER_FLAG 0x01000000UL

/* ---------- structures: keys and vectors */

/* names one entry of a physics model: a shape or a joint, by block and index
(K/include/weapons/impacts.h s_physics_model_element_key) */
struct physics_model_key_halo2
{
	short type; /* a physics_model_shape_type_halo2 or physics_model_constraint_type_halo2 */
	short index;
};
HALO2_CHECK_SIZE(struct physics_model_key_halo2, 0x4);

/* sixteen bytes, as the Xbox's vector unit holds them (K s_physlib_vector4) */
struct physics_model_four_vector_halo2
{
	real i, j, k, w;
};
HALO2_CHECK_SIZE(struct physics_model_four_vector_halo2, 0x10);

/* three columns (K s_physlib_rotation) */
struct physics_model_rotation_halo2
{
	struct physics_model_four_vector_halo2 columns[3];
};
HALO2_CHECK_SIZE(struct physics_model_rotation_halo2, 0x30);

/* ---------- structures: bodies, nodes, regions */

/* One rigid body in the physics model tag. Shape construction replaces its key
with a pointer. The active region permutation (the model variant selected for
that part) determines whether the object uses this body
(K s_physics_rigid_body) */
struct physics_model_rigid_body_halo2
{
	short node_index; /* NONE places the body relative to the object itself */
	short region;
	short permutation;
	byte unknown06[0x18 - 0x6];
	word flags; /* _physics_model_rigid_body_halo2_*_bit (the low byte is Kirk's flags) */
	short motion_type; /* K simulation_mode: _physics_model_motion_halo2_* */
	short replacement; /* body index to substitute when phantoms are inactive */
	/* the highest level in a nonfixed crate group selects its layer before any override */
	short level;
	byte unknown20[4];
	real linear_drag;
	real angular_drag;
	byte unknown2c[0x38 - 0x2C];
	struct physics_model_key_halo2 shape; /* replaced by the shape's address at load */
	real mass;
	struct physics_model_four_vector_halo2 center_of_mass; /* in the body frame */
	struct physics_model_rotation_halo2 inertia;
	byte unknown80[0xE];
	byte phantom_flags; /* _physics_model_rigid_body_halo2_has_phantom_bit */
	byte unknown8f;
};
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, region, 0x2);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, permutation, 0x4);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, flags, 0x18);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, motion_type, 0x1A);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, replacement, 0x1C);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, level, 0x1E);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, linear_drag, 0x24);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, angular_drag, 0x28);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, shape, 0x38);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, mass, 0x3C);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, center_of_mass, 0x40);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, inertia, 0x50);
HALO2_CHECK_OFFSET(struct physics_model_rigid_body_halo2, phantom_flags, 0x8E);
HALO2_CHECK_SIZE(struct physics_model_rigid_body_halo2, 0x90);

/* A node is a moving part of a model. Each node stores the indices of its
parent, sibling and child (K s_physics_model_node) */
struct physics_model_node_halo2
{
	long name; /* (a string id; unnamed in Kirk) */
	byte flags; /* _physics_model_node_halo2_*_bit */
	byte unknown05;
	short parent;
	short sibling;
	short child;
};
HALO2_CHECK_OFFSET(struct physics_model_node_halo2, parent, 0x6);
HALO2_CHECK_SIZE(struct physics_model_node_halo2, 0xC);

/* One variant of a region. The active permutation of a region selects a list
of rigid bodies (K s_physics_model_permutation) */
struct physics_model_permutation_halo2
{
	long name; /* (a string id; unnamed in Kirk) */
	struct tag_block_halo2 rigid_bodies; /* shorts: body indices */
};
HALO2_CHECK_OFFSET(struct physics_model_permutation_halo2, rigid_bodies.count, 0x4);
HALO2_CHECK_OFFSET(struct physics_model_permutation_halo2, rigid_bodies.address, 0x8);
HALO2_CHECK_SIZE(struct physics_model_permutation_halo2, 0xC);

/* a part of the model that comes in several variants, its permutations
(K s_physics_model_region) */
struct physics_model_region_halo2
{
	long name; /* (a string id; unnamed in Kirk) */
	struct tag_block_halo2 permutations; /* physics_model_permutation_halo2 */
};
HALO2_CHECK_OFFSET(struct physics_model_region_halo2, permutations.address, 0x8);
HALO2_CHECK_SIZE(struct physics_model_region_halo2, 0xC);

/* ---------- structures: materials and phantom types */

/* A material of the model: global_key if it names a global material, else
fallback_key (K s_physics_model_material) */
struct physics_model_material_halo2
{
	long fallback_key;
	long global_key;
	/* for the material of a phantom, the index of its rules in phantom_types */
	short phantom_type_index;
	byte unknown0a[2];
};
HALO2_CHECK_OFFSET(struct physics_model_material_halo2, phantom_type_index, 0x8);
HALO2_CHECK_SIZE(struct physics_model_material_halo2, 0xC);

/* The rules of a phantom: which of the objects that overlap it count, and how
it pushes them (K s_physlib_phantom_force_definition). Each rigid body has a
numeric level. The phantom tests the other component's highest body level
against its allowed range. Level 0 skips this test. A marker is a named place
on the phantom's object. The point values act along the line from an
overlapping body to the marker, the radial values along the shortest line to
the marker's forward axis and the forward values along that axis. The
alignment and angular values turn the body toward the orientation of the
alignment marker, if one is named, or else the marker. An exponent above
0.001 scales the acceleration by that power of the distance or angle. The
forward values use a fixed distance of 10000 for this. The point and radial
forces can brake the body near target_distance when the velocity step
exceeds 0.001 and no flag skips the stopping test */
struct physics_model_phantom_type_halo2
{
	unsigned long flags;
	char minimum_body_level;
	char maximum_body_level;
	byte unknown06[2];
	long marker_name;
	long alignment_marker_name;
	real unknown10;
	real unknown14;
	real distance_exponent;
	real target_distance;
	real point_acceleration;
	real point_speed_limit;
	real radial_acceleration;
	real radial_speed_limit;
	real forward_acceleration;
	real forward_speed_limit;
	byte unknown38[0x54 - 0x38];
	real angle_exponent;
	real alignment_strength;
	real angular_speed_limit;
	byte unknown60[8];
};
HALO2_CHECK_OFFSET(struct physics_model_phantom_type_halo2, minimum_body_level, 0x4);
HALO2_CHECK_OFFSET(struct physics_model_phantom_type_halo2, marker_name, 0x8);
HALO2_CHECK_OFFSET(struct physics_model_phantom_type_halo2, angle_exponent, 0x54);
HALO2_CHECK_SIZE(struct physics_model_phantom_type_halo2, 0x68);

/* ---------- structures: shapes */

/* The start of a sphere, pill, box, triangle, polyhedron or multi-sphere
element: it names the shape's materials (K s_shape_material_indices). Lists,
trees and phantoms have no header */
struct physics_model_shape_header_halo2
{
	long name; /* (a string id; unnamed in Kirk) */
	short material_index; /* into the model's materials, or NONE for no material key */
	short global_material_index; /* of a global surface material */
	byte unknown08[PHYSICS_MODEL_SHAPE_HEADER_SIZE_HALO2 - 0x8];
};
HALO2_CHECK_OFFSET(struct physics_model_shape_header_halo2, material_index, 0x4);
HALO2_CHECK_OFFSET(struct physics_model_shape_header_halo2, global_material_index, 0x6);
HALO2_CHECK_SIZE(struct physics_model_shape_header_halo2, 0x20);

/* the words every physics object in the tag starts with (K c_physlib_object_base,
as shape_contact_listener.h has it): the Xbox's virtual table (installed at
load), the size and flags and the reference count */
struct physics_model_object_base_halo2
{
	unsigned long virtual_table;
	word size_and_flags;
	word reference_count;
};
HALO2_CHECK_SIZE(struct physics_model_object_base_halo2, 0x8);

/* a shape's start (K c_tag_shape): the object's words and the element it
belongs to (its user value) */
struct physics_model_shape_base_halo2
{
	struct physics_model_object_base_halo2 object;
	unsigned long user_value;
};
HALO2_CHECK_SIZE(struct physics_model_shape_base_halo2, 0xC);

/* places a sphere or box in the body (K c_physics_transform_shape): three
rotation columns, then the translation */
struct physics_model_transform_halo2
{
	struct physics_model_shape_base_halo2 base;
	XPTR(void) child; /* the shape it places */
	struct physics_model_four_vector_halo2 transform[4];
};
HALO2_CHECK_OFFSET(struct physics_model_transform_halo2, child, 0xC);
HALO2_CHECK_OFFSET(struct physics_model_transform_halo2, transform, 0x10);
HALO2_CHECK_SIZE(struct physics_model_transform_halo2, 0x50);

/* a sphere around its own origin and the transform that places it (K
s_physics_transformed_sphere). The biped's and creature's shape blocks hold
these too */
struct physics_model_sphere_halo2
{
	struct physics_model_shape_header_halo2 header;
	struct physics_model_shape_base_halo2 base;
	real radius;
	struct physics_model_transform_halo2 placement;
};
HALO2_CHECK_OFFSET(struct physics_model_sphere_halo2, radius, 0x2C);
HALO2_CHECK_OFFSET(struct physics_model_sphere_halo2, placement, PHYSICS_MODEL_SPHERE_TRANSFORM_OFFSET_HALO2);
HALO2_CHECK_SIZE(struct physics_model_sphere_halo2, PHYSICS_MODEL_SPHERE_SIZE_HALO2);

/* a pill (capsule): a segment with a radius (K s_physics_capsule_element) */
struct physics_model_pill_halo2
{
	struct physics_model_shape_header_halo2 header;
	struct physics_model_shape_base_halo2 base;
	real radius;
	struct physics_model_four_vector_halo2 ends[2];
};
HALO2_CHECK_OFFSET(struct physics_model_pill_halo2, radius, 0x2C);
HALO2_CHECK_OFFSET(struct physics_model_pill_halo2, ends, 0x30);
HALO2_CHECK_SIZE(struct physics_model_pill_halo2, PHYSICS_MODEL_PILL_SIZE_HALO2);

/* a box given by its half extents, centered on its own origin, and the
transform that places it (K physics_model_shapes.cpp c_physics_model_box). The
box's own bytes are the physics library's layout, not named here */
struct physics_model_box_halo2
{
	struct physics_model_shape_header_halo2 header;
	struct physics_model_shape_base_halo2 base;
	byte box[PHYSICS_MODEL_BOX_TRANSFORM_OFFSET_HALO2 - 0x2C];
	struct physics_model_transform_halo2 placement;
};
HALO2_CHECK_OFFSET(struct physics_model_box_halo2, placement, PHYSICS_MODEL_BOX_TRANSFORM_OFFSET_HALO2);
HALO2_CHECK_SIZE(struct physics_model_box_halo2, PHYSICS_MODEL_BOX_SIZE_HALO2);

/* a polyhedron (convex hull): its vertices in blocks of four and its planes
(K physics_model_shapes.cpp c_physics_model_convex_hull). Up to three blocks
lie inline in the element; a larger hull takes its blocks in turn from the
model's polyhedron_four_vectors, and every hull takes its planes in turn from
polyhedron_plane_equations. The counts are in the physics library's layout of
the hull, not named here */
struct physics_model_polyhedron_halo2
{
	struct physics_model_shape_header_halo2 header;
	struct physics_model_shape_base_halo2 base;
	byte hull[PHYSICS_MODEL_POLYHEDRON_SIZE_HALO2 - 0x2C];
};
HALO2_CHECK_SIZE(struct physics_model_polyhedron_halo2, PHYSICS_MODEL_POLYHEDRON_SIZE_HALO2);

/* four of a polyhedron's vertices, packed as the vector unit reads them
(K k_convex_hull_vertex_block_size) */
struct physics_model_polyhedron_four_vectors_halo2
{
	struct physics_model_four_vector_halo2 rows[3];
};
HALO2_CHECK_SIZE(struct physics_model_polyhedron_four_vectors_halo2, PHYSICS_MODEL_POLYHEDRON_FOUR_VECTORS_SIZE_HALO2);

/* one of a polyhedron's planes (K k_convex_hull_plane_size) */
struct physics_model_polyhedron_plane_halo2
{
	real_plane3d plane;
};
HALO2_CHECK_SIZE(struct physics_model_polyhedron_plane_halo2, PHYSICS_MODEL_POLYHEDRON_PLANE_SIZE_HALO2);

/* A list's child: the stored key names a shape by type and index in the
physics model; loading replaces it with the shape's address and clears the
filter (K s_list_child) */
struct physics_model_list_element_halo2
{
	struct physics_model_key_halo2 shape;
	long collision_filter;
};
HALO2_CHECK_SIZE(struct physics_model_list_element_halo2, PHYSICS_MODEL_LIST_ELEMENT_SIZE_HALO2);

/* A list groups child shapes into one collision shape. A list of up to four
children keeps them inline; a larger one takes its children in turn from the
model's list_elements (K c_physics_model_shape_list) */
struct physics_model_list_halo2
{
	/* (a collection's object words, then the list's own user value: K
	s_physlib_list_shape_base) */
	struct physics_model_shape_base_halo2 base;
	XPTR(struct physics_model_list_element_halo2) children; /* set at load */
	long child_count;
	unsigned long child_capacity; /* PHYSICS_MODEL_LIST_CAPACITY_MASK_HALO2; the high bit: not owned */
	struct physics_model_list_element_halo2 inline_children[PHYSICS_MODEL_LIST_INLINE_CHILDREN_HALO2];
};
HALO2_CHECK_OFFSET(struct physics_model_list_halo2, children, 0xC);
HALO2_CHECK_OFFSET(struct physics_model_list_halo2, child_count, 0x10);
HALO2_CHECK_OFFSET(struct physics_model_list_halo2, inline_children, 0x18);
HALO2_CHECK_SIZE(struct physics_model_list_halo2, PHYSICS_MODEL_LIST_SIZE_HALO2);

/* the tree a model keeps to find the children a ray or volume can touch: its
list and its slice of the model's tree code, aligned to 16 bytes
(K c_physics_model_shape_tree) */
struct physics_model_tree_halo2
{
	struct physics_model_shape_base_halo2 base;
	struct physics_model_key_halo2 list; /* replaced by the list's address at load */
	XPTR(byte) code; /* set at load */
};
HALO2_CHECK_OFFSET(struct physics_model_tree_halo2, list, 0xC);
HALO2_CHECK_OFFSET(struct physics_model_tree_halo2, code, 0x10);
HALO2_CHECK_SIZE(struct physics_model_tree_halo2, PHYSICS_MODEL_TREE_SIZE_HALO2);

/* a phantom: the shape that gives its bounds and the listener that is told
of what touches it (K physics_model_shapes.cpp s_phantom_shape_element,
shape_contact_listener.h). The listener's material selects its phantom type */
struct physics_model_phantom_halo2
{
	struct physics_model_shape_base_halo2 base;
	struct physics_model_key_halo2 bounds_shape; /* replaced by the shape's address at load */
	XPTR(void) child;
	struct physics_model_object_base_halo2 listener; /* K c_shape_contact_listener */
	long material_index;
};
HALO2_CHECK_OFFSET(struct physics_model_phantom_halo2, bounds_shape, 0xC);
HALO2_CHECK_OFFSET(struct physics_model_phantom_halo2, child, 0x10);
HALO2_CHECK_OFFSET(struct physics_model_phantom_halo2, listener, 0x14);
HALO2_CHECK_OFFSET(struct physics_model_phantom_halo2, material_index, 0x1C);
HALO2_CHECK_SIZE(struct physics_model_phantom_halo2, PHYSICS_MODEL_PHANTOM_SIZE_HALO2);

/* ---------- structures: links and joints */

/* one joint of a link, named by its kind and by its index in the block of
that kind (K s_physics_link_constraint) */
struct physics_model_link_constraint_halo2
{
	struct physics_model_key_halo2 constraint; /* a physics_model_constraint_type_halo2 and index */
	byte flags; /* _physics_model_link_constraint_halo2_*_bit */
	byte unknown05[3];
	/* replaces the friction of a limited hinge or ragdoll joint unless zero */
	real strength;
};
HALO2_CHECK_OFFSET(struct physics_model_link_constraint_halo2, strength, 0x8);
HALO2_CHECK_SIZE(struct physics_model_link_constraint_halo2, 0xC);

/* A link between two nodes, or between a node and the world, with the joints
that make it up. Without joints it can still hold the bodies of two nodes
together (K s_physics_link) */
struct physics_model_link_halo2
{
	short material_a; /* the material of each side, for the impacts of the link's joints */
	short material_b;
	short nodes[2]; /* NONE for the world */
	struct tag_block_halo2 constraints; /* physics_model_link_constraint_halo2 */
	byte unknown10[8];
};
HALO2_CHECK_OFFSET(struct physics_model_link_halo2, nodes, 0x4);
HALO2_CHECK_OFFSET(struct physics_model_link_halo2, constraints.address, 0xC);
HALO2_CHECK_SIZE(struct physics_model_link_halo2, 0x18);

/* Every joint starts with its two frames, each locating the joint in its
node's coordinates; a world joint has node_b NONE. The link index follows
(K physlib_component_constraints.h s_component_frame_pair) */
struct physics_model_constraint_halo2
{
	long name; /* (a string id; unnamed in Kirk) */
	short node_a;
	short node_b;
	real_matrix4x3 frame_a;
	real_matrix4x3 frame_b;
	long link_index;
	byte unknown74[4];
};
HALO2_CHECK_OFFSET(struct physics_model_constraint_halo2, node_a, 0x4);
HALO2_CHECK_OFFSET(struct physics_model_constraint_halo2, frame_a, 0x8);
HALO2_CHECK_OFFSET(struct physics_model_constraint_halo2, frame_b, 0x3C);
HALO2_CHECK_OFFSET(struct physics_model_constraint_halo2, link_index, 0x70);
HALO2_CHECK_SIZE(struct physics_model_constraint_halo2, 0x78);

/* a hinge: only its frames */
struct physics_model_hinge_halo2
{
	struct physics_model_constraint_halo2 constraint;
};
HALO2_CHECK_SIZE(struct physics_model_hinge_halo2, PHYSICS_MODEL_HINGE_SIZE_HALO2);

/* a limited hinge: angles in degrees, and strength is the friction of the
joint (K s_component_joint_limited_hinge) */
struct physics_model_limited_hinge_halo2
{
	struct physics_model_constraint_halo2 constraint;
	real friction;
	real minimum_angle;
	real maximum_angle;
};
HALO2_CHECK_OFFSET(struct physics_model_limited_hinge_halo2, friction, 0x78);
HALO2_CHECK_SIZE(struct physics_model_limited_hinge_halo2, PHYSICS_MODEL_LIMITED_HINGE_SIZE_HALO2);

/* a ragdoll joint: angles in degrees, and strength is the friction of the
joint (K s_component_joint_ragdoll) */
struct physics_model_ragdoll_halo2
{
	struct physics_model_constraint_halo2 constraint;
	struct real_bounds_halo2 twist;
	struct real_bounds_halo2 cone;
	struct real_bounds_halo2 plane;
	real friction;
};
HALO2_CHECK_OFFSET(struct physics_model_ragdoll_halo2, twist, 0x78);
HALO2_CHECK_OFFSET(struct physics_model_ragdoll_halo2, friction, 0x90);
HALO2_CHECK_SIZE(struct physics_model_ragdoll_halo2, PHYSICS_MODEL_RAGDOLL_SIZE_HALO2);

/* a stiff spring: its one value unnamed in Kirk (the spring length) */
struct physics_model_stiff_spring_halo2
{
	struct physics_model_constraint_halo2 constraint;
	real unknown78;
};
HALO2_CHECK_SIZE(struct physics_model_stiff_spring_halo2, PHYSICS_MODEL_STIFF_SPRING_SIZE_HALO2);

/* a ball and socket: only its frames */
struct physics_model_ball_and_socket_halo2
{
	struct physics_model_constraint_halo2 constraint;
};
HALO2_CHECK_SIZE(struct physics_model_ball_and_socket_halo2, PHYSICS_MODEL_BALL_AND_SOCKET_SIZE_HALO2);

/* a prismatic (slider) joint: its limits unnamed in Kirk */
struct physics_model_prismatic_halo2
{
	struct physics_model_constraint_halo2 constraint;
	byte unknown78[0xC];
};
HALO2_CHECK_SIZE(struct physics_model_prismatic_halo2, PHYSICS_MODEL_PRISMATIC_SIZE_HALO2);

/* ---------- structures: the tag */

/* The physics model tag itself ('phmo'; K s_physics_model_tag). When a body
enters the physics world, the sleep scales adjust how little it must move
before the game stops simulating its motion: each multiplies the limits of its
test (strict, relaxed) against a saved pose */
struct physics_model_halo2
{
	byte unknown00[8];
	real strict_sleep_scale;
	real relaxed_sleep_scale;
	byte unknown10[0x28 - 0x10];
	struct tag_block_halo2 phantom_types; /* physics_model_phantom_type_halo2 */
	struct tag_block_halo2 node_edges; /* physics_model_link_halo2 (K links) */
	struct tag_block_halo2 rigid_bodies; /* physics_model_rigid_body_halo2 */
	struct tag_block_halo2 materials; /* physics_model_material_halo2 */
	struct tag_block_halo2 spheres; /* physics_model_sphere_halo2 */
	struct tag_block_halo2 multi_spheres; /* PHYSICS_MODEL_MULTI_SPHERE_SIZE_HALO2 each */
	struct tag_block_halo2 pills; /* physics_model_pill_halo2 */
	struct tag_block_halo2 boxes; /* physics_model_box_halo2 */
	struct tag_block_halo2 triangles; /* PHYSICS_MODEL_TRIANGLE_SIZE_HALO2 each */
	struct tag_block_halo2 polyhedra; /* physics_model_polyhedron_halo2 */
	struct tag_block_halo2 polyhedron_four_vectors; /* physics_model_polyhedron_four_vectors_halo2 */
	struct tag_block_halo2 polyhedron_plane_equations; /* physics_model_polyhedron_plane_halo2 */
	byte unknown88[8];
	struct tag_block_halo2 lists; /* physics_model_list_halo2 */
	struct tag_block_halo2 list_elements; /* physics_model_list_element_halo2 */
	struct tag_block_halo2 trees; /* physics_model_tree_halo2 (K shape_trees) */
	byte unknowna8[4];
	XPTR(byte) tree_code; /* each tree takes a slice aligned to 16 bytes */
	struct tag_block_halo2 hinges; /* physics_model_hinge_halo2 */
	struct tag_block_halo2 ragdolls; /* physics_model_ragdoll_halo2 */
	struct tag_block_halo2 regions; /* physics_model_region_halo2 */
	struct tag_block_halo2 nodes; /* physics_model_node_halo2 */
	byte unknownd0[0xE8 - 0xD0];
	struct tag_block_halo2 limited_hinges; /* physics_model_limited_hinge_halo2 */
	struct tag_block_halo2 ball_and_socket_joints; /* physics_model_ball_and_socket_halo2 */
	struct tag_block_halo2 stiff_springs; /* physics_model_stiff_spring_halo2 (K springs) */
	struct tag_block_halo2 prismatic_joints; /* physics_model_prismatic_halo2 */
	struct tag_block_halo2 phantoms; /* physics_model_phantom_halo2 (K phantom_shapes) */
};
HALO2_CHECK_OFFSET(struct physics_model_halo2, strict_sleep_scale, 0x8);
HALO2_CHECK_OFFSET(struct physics_model_halo2, relaxed_sleep_scale, 0xC);
HALO2_CHECK_OFFSET(struct physics_model_halo2, phantom_types.address, 0x2C);
HALO2_CHECK_OFFSET(struct physics_model_halo2, node_edges.count, 0x30);
HALO2_CHECK_OFFSET(struct physics_model_halo2, node_edges.address, 0x34);
HALO2_CHECK_OFFSET(struct physics_model_halo2, rigid_bodies.count, 0x38);
HALO2_CHECK_OFFSET(struct physics_model_halo2, rigid_bodies.address, 0x3C);
HALO2_CHECK_OFFSET(struct physics_model_halo2, materials.address, 0x44);
HALO2_CHECK_OFFSET(struct physics_model_halo2, spheres, 0x48);
HALO2_CHECK_OFFSET(struct physics_model_halo2, multi_spheres, 0x50);
HALO2_CHECK_OFFSET(struct physics_model_halo2, pills, 0x58);
HALO2_CHECK_OFFSET(struct physics_model_halo2, boxes, 0x60);
HALO2_CHECK_OFFSET(struct physics_model_halo2, triangles, 0x68);
HALO2_CHECK_OFFSET(struct physics_model_halo2, polyhedra, 0x70);
HALO2_CHECK_OFFSET(struct physics_model_halo2, polyhedron_four_vectors, 0x78);
HALO2_CHECK_OFFSET(struct physics_model_halo2, polyhedron_plane_equations, 0x80);
HALO2_CHECK_OFFSET(struct physics_model_halo2, lists, 0x90);
HALO2_CHECK_OFFSET(struct physics_model_halo2, list_elements, 0x98);
HALO2_CHECK_OFFSET(struct physics_model_halo2, trees, 0xA0);
HALO2_CHECK_OFFSET(struct physics_model_halo2, tree_code, 0xAC);
HALO2_CHECK_OFFSET(struct physics_model_halo2, hinges, 0xB0);
HALO2_CHECK_OFFSET(struct physics_model_halo2, ragdolls, 0xB8);
HALO2_CHECK_OFFSET(struct physics_model_halo2, regions.address, 0xC4);
HALO2_CHECK_OFFSET(struct physics_model_halo2, nodes.count, 0xC8);
HALO2_CHECK_OFFSET(struct physics_model_halo2, nodes.address, 0xCC);
HALO2_CHECK_OFFSET(struct physics_model_halo2, limited_hinges, 0xE8);
HALO2_CHECK_OFFSET(struct physics_model_halo2, ball_and_socket_joints, 0xF0);
HALO2_CHECK_OFFSET(struct physics_model_halo2, stiff_springs, 0xF8);
HALO2_CHECK_OFFSET(struct physics_model_halo2, prismatic_joints, 0x100);
HALO2_CHECK_OFFSET(struct physics_model_halo2, phantoms, 0x108);
HALO2_CHECK_SIZE(struct physics_model_halo2, 0x110);

#endif
