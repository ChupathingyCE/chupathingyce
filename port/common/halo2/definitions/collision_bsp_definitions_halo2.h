/*
COLLISION_BSP_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
collision BSP geometry of a structure ('sbsp' +0x14) and of instance
definitions: the 3D tree, its planes, leaves, the 2D trees, surfaces, edges
and vertices.

Kirk's notice (K/include/maps/structure_geometry.h s_bsp3d):
	A collision BSP, which tells where a point lies and what a line hits.
	The level has one and so does each instance definition.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/maps/structure_geometry.h (s_bsp3d, s_bsp3d_node, s_bsp3d_plane,
s_collision_bsp_surface_view), K/include/physics/collision_shape_construction.h
(s_collision_bsp_geometry: the edges and vertices blocks),
K/include/physics/collision_bsp_queries.h (s_bsp_collision_surface,
s_collision_bsp_edge, s_collision_bsp_vertex),
K/include/physics/collision_bsp2d.h (s_collision_bsp2d_node) and
K/include/main/globals.h (s_structure_bsp_tag: the collision BSP's pointer at
+0x18). Kirk leaves the leaves and the 2D references unnamed
(leaf_and_projection_data); their element sizes here (4 bytes each) are those
our native tag core reads (port/linux/game/halo2/h2_tags.c), checked against
every shipped map by tools/test_halo2_definitions.py.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __COLLISION_BSP_DEFINITIONS_HALO2_H
#define __COLLISION_BSP_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define STRUCTURE_BSP_HALO2_GROUP_TAG 0x73627370UL /* 'sbsp' */

enum
{
	/* the structure's collision BSP block (K s_structure_bsp_tag +0x14: its count, then bsp at +0x18) */
	STRUCTURE_BSP_HALO2_COLLISION_BSP_OFFSET = 0x14,
	/* bytes of a node's two children, 24 bits each (K k_bsp3d_child_storage_size) */
	COLLISION_BSP3D_NODE_CHILD_STORAGE_HALO2 = 6,
	COLLISION_BSP2D_CHILD_COUNT_HALO2 = 2
};

/* a child of a 2D node with this bit set is a surface index, or NONE (K k_bsp2d_leaf_flag) */
#define COLLISION_BSP2D_LEAF_FLAG_HALO2 0x8000
#define COLLISION_BSP2D_INDEX_MASK_HALO2 0x7FFF

/* ---------- structures */

/* One division of space in a BSP. A plane splits the space of the node in two.
The node stores two signed 24-bit children, back then front. A child can name
another node, a leaf or the space outside the level (all bits set)
(K s_bsp3d_node) */
struct collision_bsp3d_node_halo2
{
	short plane;
	byte children[COLLISION_BSP3D_NODE_CHILD_STORAGE_HALO2];
};
HALO2_CHECK_SIZE(struct collision_bsp3d_node_halo2, 0x8);

/* a plane a node splits space with. Points with normal dot position equal to
distance count as in front of it (K s_bsp3d_plane) */
struct collision_bsp_plane_halo2
{
	real_plane3d plane;
};
HALO2_CHECK_SIZE(struct collision_bsp_plane_halo2, 0x10);

/* a leaf of the 3D tree (unnamed in Kirk: four bytes, as our native core reads them) */
struct collision_bsp_leaf_halo2
{
	byte unknown00[4];
};
HALO2_CHECK_SIZE(struct collision_bsp_leaf_halo2, 0x4);

/* a leaf's reference to a plane and its 2D tree (unnamed in Kirk: four bytes,
as our native core reads them) */
struct collision_bsp2d_reference_halo2
{
	byte unknown00[4];
};
HALO2_CHECK_SIZE(struct collision_bsp2d_reference_halo2, 0x4);

/* a node splits the plane by a line. A child with COLLISION_BSP2D_LEAF_FLAG_HALO2
set is a surface index, or NONE (K s_collision_bsp2d_node) */
struct collision_bsp2d_node_halo2
{
	real_vector2d normal;
	real distance;
	short children[COLLISION_BSP2D_CHILD_COUNT_HALO2];
};
HALO2_CHECK_SIZE(struct collision_bsp2d_node_halo2, 0x10);

/* A surface of the collision BSP with its plane, its boundary and its
material. The high bit of plane_index reverses the plane; surface walks read
both indices unsigned (K s_bsp_collision_surface,
s_collision_bsp_surface_view) */
struct collision_bsp_surface_halo2
{
	word plane_index;
	word first_edge_index;
	byte flags; /* K collision_flags.h, from k_surface_two_sided_flag on */
	byte breakable_index;
	short material_index;
};
HALO2_CHECK_OFFSET(struct collision_bsp_surface_halo2, flags, 0x4);
HALO2_CHECK_SIZE(struct collision_bsp_surface_halo2, 0x8);

/* An edge between two surfaces. Seen from the first it runs from endpoints[0]
to endpoints[1], and from reverse_surface_index the other way;
next_edge_indices has the edge that follows it on each of the two
(K s_collision_bsp_edge) */
struct collision_bsp_edge_halo2
{
	word endpoints[2];
	word next_edge_indices[2];
	short forward_surface_index;
	short reverse_surface_index;
};
HALO2_CHECK_OFFSET(struct collision_bsp_edge_halo2, forward_surface_index, 0x8);
HALO2_CHECK_SIZE(struct collision_bsp_edge_halo2, 0xC);

/* a vertex and the first edge of its fan (K s_collision_bsp_vertex) */
struct collision_bsp_vertex_halo2
{
	real_point3d position;
	word first_edge_index;
	word pad_0e;
};
HALO2_CHECK_SIZE(struct collision_bsp_vertex_halo2, 0x10);

/* a collision BSP (K s_bsp3d, s_collision_bsp_geometry: the same layout) */
struct collision_bsp_halo2
{
	struct tag_block_halo2 bsp3d_nodes; /* collision_bsp3d_node_halo2 */
	struct tag_block_halo2 planes; /* collision_bsp_plane_halo2 */
	struct tag_block_halo2 leaves; /* collision_bsp_leaf_halo2 */
	struct tag_block_halo2 bsp2d_references; /* collision_bsp2d_reference_halo2 */
	struct tag_block_halo2 bsp2d_nodes; /* collision_bsp2d_node_halo2 */
	struct tag_block_halo2 surfaces; /* collision_bsp_surface_halo2 */
	struct tag_block_halo2 edges; /* collision_bsp_edge_halo2 */
	struct tag_block_halo2 vertices; /* collision_bsp_vertex_halo2 */
};
HALO2_CHECK_OFFSET(struct collision_bsp_halo2, planes.address, 0xC);
HALO2_CHECK_OFFSET(struct collision_bsp_halo2, leaves.count, 0x10);
HALO2_CHECK_OFFSET(struct collision_bsp_halo2, surfaces.count, 0x28);
HALO2_CHECK_OFFSET(struct collision_bsp_halo2, surfaces.address, 0x2C);
HALO2_CHECK_OFFSET(struct collision_bsp_halo2, edges, 0x30);
HALO2_CHECK_OFFSET(struct collision_bsp_halo2, vertices, 0x38);
HALO2_CHECK_SIZE(struct collision_bsp_halo2, 0x40);

#endif
