/*
PATHFINDING_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
structure BSP's pathfinding data ('sbsp' +0xC4, one element): its sectors,
edges, the 2D trees that find a sector on a surface, vertices, owners
(placed objects and instances with sectors of their own) and links.

Kirk's notice (K/include/ai/movement/pathfinding_surfaces.h):
	Where characters can walk in the loaded part of the level (the
	structure BSP). Its surface is divided into sectors. A path leads from
	one sector to the next across an edge or by a link, such as a jump.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/ai/movement/pathfinding_surfaces.h (s_pathfinding_sector,
s_pathfinding_link, s_pathfinding_edge, s_pathfinding_data),
K/include/ai/movement/path_transitions.h (s_pathfinding_move_link_view),
K/include/ai/movement/pathfinding_object_owners.h
(s_pathfinding_sector_range, s_path_object_node,
s_pathfinding_sector_owner), K/src/ai/movement/pathfinding_surfaces.cpp
(s_tree2d_node) and K/include/main/globals.h (s_structure_bsp_tag: the
block at +0xC4). Kirk's pointers are the tag blocks here (a count, then
the address), so his counts and pointers pair up as blocks.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PATHFINDING_DEFINITIONS_HALO2_H
#define __PATHFINDING_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

enum
{
	/* K s_structure_bsp_tag pathfinding_count, pathfinding */
	STRUCTURE_BSP_HALO2_PATHFINDING_OFFSET = 0xC4,
	/* K k_pathfinding_invalid_index: no sector or edge in a 16-bit index */
	PATHFINDING_HALO2_INVALID_INDEX = 0xFFFF,
};

/* K e_pathfinding_link_type */
enum
{
	_pathfinding_halo2_link_edge = 0,
	_pathfinding_halo2_link_jump = 1,
	_pathfinding_halo2_link_vertical = 2,
	_pathfinding_halo2_link_climb = 5,
	_pathfinding_halo2_link_perch_jump = 6,
	_pathfinding_halo2_link_breakable_surface = 7,
};

/* K's kinds of vertical move (vertical_mode) */
enum
{
	_pathfinding_halo2_vertical_with_endpoints = 0,
	_pathfinding_halo2_vertical_near_entry = 1,
	_pathfinding_halo2_vertical_exit = 2,
	_pathfinding_halo2_vertical_distinct_entry = 3,
};

/* K's sector flags (s_pathfinding_sector::flags) */
#define PATHFINDING_SECTOR_HALO2_WALKABLE_FLAG 0x1
#define PATHFINDING_SECTOR_HALO2_BREAKABLE_FLAG 0x2
#define PATHFINDING_SECTOR_HALO2_OBJECT_FLAG 0x4 /* K k_path_object_sector_flag */
#define PATHFINDING_SECTOR_HALO2_IGNORES_LINKS_FLAG 0x8
#define PATHFINDING_SECTOR_HALO2_UP_POSITIVE_Z_FLAG 0x10
#define PATHFINDING_SECTOR_HALO2_UP_NEGATIVE_Z_FLAG 0x20
#define PATHFINDING_SECTOR_HALO2_UP_POSITIVE_Y_FLAG 0x40
#define PATHFINDING_SECTOR_HALO2_UP_NEGATIVE_Y_FLAG 0x80
#define PATHFINDING_SECTOR_HALO2_UP_POSITIVE_X_FLAG 0x100
#define PATHFINDING_SECTOR_HALO2_UP_NEGATIVE_X_FLAG 0x200
#define PATHFINDING_SECTOR_HALO2_BLOCKS_SAME_KIND_BIT 12
#define PATHFINDING_SECTOR_HALO2_BLOCKS_SAME_KIND_FLAG 0x1000

/* K's edge flags (s_pathfinding_edge::flags) */
#define PATHFINDING_EDGE_HALO2_ENDS_CORNER_WALK_FLAG 0x40
#define PATHFINDING_EDGE_HALO2_REQUIRES_CLEARANCE_BIT 7
#define PATHFINDING_EDGE_HALO2_REQUIRES_CLEARANCE_FLAG 0x80
#define PATHFINDING_EDGE_HALO2_JUMP_TRANSITION_FLAG 0x200

/* a 2D tree child with this bit is a node, without it a sector (K
k_tree2d_node_flag) */
#define PATHFINDING_TREE2D_HALO2_NODE_FLAG 0x80000000UL
#define PATHFINDING_TREE2D_HALO2_INDEX_MASK 0x7FFFFFFFUL

/* ---------- structures */

/* a sector: a patch of the level's surface, walkable if its flag says so;
its boundary is a ring of edges (K s_pathfinding_sector) */
struct pathfinding_sector_halo2
{
	unsigned short flags; /* PATHFINDING_SECTOR_HALO2_*_FLAG */
	short first_link_index; /* the start of its chain of links, or NONE */
	long first_edge;
};
HALO2_CHECK_SIZE(struct pathfinding_sector_halo2, 0x8);

/* a link from its sector to another, or the breakable surface the sector
lies on (K s_pathfinding_link, and s_pathfinding_move_link_view for the
words a jump, a climb or a vertical move keeps after next) */
struct pathfinding_link_halo2
{
	short type; /* _pathfinding_halo2_link_* */
	short next; /* the sector's next link, or NONE */
	union
	{
		struct
		{
			long index; /* an edge link's edge, a breakable link's collision surface */
			/* the edge a portal leads to; a breakable link's structure instance, or NONE */
			long linked_edge_or_instance_index;
		} edge;
		unsigned short vertices[4]; /* a jump: the takeoff pair, then the landing pair */
		struct
		{
			unsigned short destination_sector; /* a climb or a vertical move */
			unsigned short first_vertex;
			unsigned short second_vertex;
			unsigned short vertical_mode; /* a vertical move's; a climb's direction vertex */
		} move;
	} u;
	union
	{
		/* the edges from which a portal is entered, for a walk to the right and to the left */
		long portal_edge_indices[2];
		struct
		{
			unsigned char transition_flags;
			signed char jump_type_mask;
			unsigned short jump_destination_sector;
			short source_binding_index; /* NONE for world space */
			short destination_binding_index;
		} jump;
	} v;
};
HALO2_CHECK_OFFSET(struct pathfinding_link_halo2, u.edge.linked_edge_or_instance_index, 0x8);
HALO2_CHECK_OFFSET(struct pathfinding_link_halo2, u.move.vertical_mode, 0xA);
HALO2_CHECK_OFFSET(struct pathfinding_link_halo2, v.portal_edge_indices, 0xC);
HALO2_CHECK_OFFSET(struct pathfinding_link_halo2, v.jump.jump_destination_sector, 0xE);
HALO2_CHECK_OFFSET(struct pathfinding_link_halo2, v.jump.destination_binding_index, 0x12);
HALO2_CHECK_SIZE(struct pathfinding_link_halo2, 0x14);

/* an edge between two sectors (K s_pathfinding_edge) */
struct pathfinding_edge_halo2
{
	unsigned short vertices[2];
	unsigned short flags; /* PATHFINDING_EDGE_HALO2_*_FLAG */
	short link_index; /* an edge link, or NONE */
	unsigned short next_edges[2]; /* the next boundary edge on each side */
	unsigned short sector_indices[2]; /* PATHFINDING_HALO2_INVALID_INDEX for none */
};
HALO2_CHECK_OFFSET(struct pathfinding_edge_halo2, flags, 0x4);
HALO2_CHECK_OFFSET(struct pathfinding_edge_halo2, link_index, 0x6);
HALO2_CHECK_SIZE(struct pathfinding_edge_halo2, 0x10);

/* a node of a 2D tree: the line i x + j y = d and the children in front of
and behind it (K s_tree2d_node) */
struct pathfinding_tree2d_node_halo2
{
	real i;
	real j;
	real d;
	long front;
	long back;
};
HALO2_CHECK_SIZE(struct pathfinding_tree2d_node_halo2, 0x14);

/* the sectors that move with one node of an owner (K
s_pathfinding_sector_range) */
struct pathfinding_sector_range_halo2
{
	long bsp_key;
	long first_sector;
	long last_sector;
	short node_index;
	short unknown0e;
};
HALO2_CHECK_SIZE(struct pathfinding_sector_range_halo2, 0x10);

/* the level's entry for one node of a placed object (K s_path_object_node) */
struct pathfinding_object_node_halo2
{
	short binding_index;
	unsigned char vertical_axis;
	unsigned char projection_side;
};
HALO2_CHECK_SIZE(struct pathfinding_object_node_halo2, 0x4);

/* an object or a structure instance with sectors of its own (K
s_pathfinding_sector_owner) */
struct pathfinding_sector_owner_halo2
{
	unsigned long flags; /* bit 0: has node bindings */
	long first_sector;
	long last_sector;
	struct tag_block_halo2 ranges; /* pathfinding_sector_range_halo2 */
	struct tag_block_halo2 nodes; /* pathfinding_object_node_halo2 */
};
HALO2_CHECK_OFFSET(struct pathfinding_sector_owner_halo2, ranges.address, 0x10);
HALO2_CHECK_OFFSET(struct pathfinding_sector_owner_halo2, nodes.address, 0x18);
HALO2_CHECK_SIZE(struct pathfinding_sector_owner_halo2, 0x1C);

/* the pathfinding tables of a structure (K s_pathfinding_data, its pairs
of counts and pointers read as blocks) */
struct pathfinding_data_halo2
{
	struct tag_block_halo2 sectors; /* pathfinding_sector_halo2 */
	struct tag_block_halo2 edges; /* pathfinding_edge_halo2 */
	struct tag_block_halo2 surface_roots; /* longs: each surface's 2D tree root */
	struct tag_block_halo2 tree_nodes; /* pathfinding_tree2d_node_halo2 */
	struct tag_block_halo2 unknown20;
	struct tag_block_halo2 vertices; /* real_point3d */
	struct tag_block_halo2 owners; /* pathfinding_sector_owner_halo2 */
	struct tag_block_halo2 links; /* pathfinding_link_halo2 */
	struct tag_block_halo2 instance_owners; /* short pairs: the owner index first, or NONE */
};
HALO2_CHECK_OFFSET(struct pathfinding_data_halo2, surface_roots.count, 0x10);
HALO2_CHECK_OFFSET(struct pathfinding_data_halo2, tree_nodes.address, 0x1C);
HALO2_CHECK_OFFSET(struct pathfinding_data_halo2, vertices.address, 0x2C);
HALO2_CHECK_OFFSET(struct pathfinding_data_halo2, owners.address, 0x34);
HALO2_CHECK_OFFSET(struct pathfinding_data_halo2, links.address, 0x3C);
HALO2_CHECK_OFFSET(struct pathfinding_data_halo2, instance_owners.count, 0x40);
HALO2_CHECK_OFFSET(struct pathfinding_data_halo2, instance_owners.address, 0x44);

#endif
