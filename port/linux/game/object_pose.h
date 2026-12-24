/*
OBJECT_POSE.H

Poses (object_pose.c): nodes of the objects of a group, or of one tag of it,
scaled and moved as their node orientations are made, from a mutator's
[[pose]] (docs/mutators.md). Big head is one of these.
*/

#ifndef OBJECT_POSE_H
#define OBJECT_POSE_H

#include "cseries.h"
#include "math/real_math.h"

/* ---------- constants */

/* the most an offset moves a node, in world units, and the least and most a
pose scales one. A mutator's offset comes in thousandths of a world unit
(mutator_tags.c) */
#define OBJECT_POSE_MAXIMUM_OFFSET 1.f
#define OBJECT_POSE_MINIMUM_SCALE 0.25f
#define OBJECT_POSE_MAXIMUM_SCALE 4.f

/* ---------- prototypes/OBJECT_POSE.C */

/* the object group a pose names ("biped", "vehicle", "weapon", "object"),
else NONE */
long object_pose_group_tag(char const *name);
/* (mutator_tags.c) none posed: a new game's poses are made again, and a new
map's tags are other tags */
void object_pose_clear(void);
/* (mutator_tags.c) the node named posed in each object of the group, or of
the tag of it named: its scale multiplied, its offset added in its parent's
frame. FALSE (said into reason) where no tag of the map has that node */
boolean object_pose_add(long group_tag, char const *tag_name, char const *node_name, real scale,
	real_vector3d const *offset, char *reason, unsigned long size);
/* whether any pose is made, so that the hooks cost nothing while none is */
boolean object_pose_any(void);

/* (object_type_preprocess_node_orientations) an object's nodes posed */
void object_pose_node_orientations(long object_index, struct real_orientation *node_orientations);
/* (object_compute_node_matrices, object_get_render_bounding_sphere) a radius
made to hold the object's nodes as posed, so that a big head is neither shot
through nor culled while it is on screen */
real object_pose_radius(long object_index, real radius);

#endif
