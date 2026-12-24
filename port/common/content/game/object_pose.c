/*
OBJECT_POSE.C

Poses (object_pose.h): a mutator's [[pose]] scales and moves one node of the
objects of a group, or of one tag of it, as their node orientations are made
(object_type_preprocess_node_orientations). Big head is a pose of the biped
group's "head" node.

A pose is held per object definition, not per object: every object of a tag
is posed the same way, so the node is looked up once as the pose is added and
the hook is a table lookup on the object's definition index.

Two things follow from a node being bigger or moved, and both must be the
same on every machine of a game:

- the node matrices a still object keeps between ticks (HALO_NODE_MATRIX_MEMO)
  were worked out before the pose, so they are forgotten when a pose is added
  or cleared. The memo's own comment says the matrices are a function of its
  inputs and the map's tags alone: a pose is a change to the tags as far as it
  is concerned, so forgetting is the honest answer and is cheaper than
  widening its 12-word key (the plan's risk 5);
- the radius an object is hit and culled by must grow with the pose, or a big
  head would be shot through and would vanish at the edge of the screen.
*/

#include "cseries.h"
#include "cseries/errors.h"
#include "models/model_definitions.h"
#include "objects/object_definitions.h"
#include "objects/objects.h"
#include "tag_files/tag_groups.h"

#include "../../../linux/game/object_pose.h"

#include <stdio.h>
#include <string.h>

#ifdef HALO_PORT_MUTATORS

/* ---------- prototypes/OBJECTS.C */

void object_node_matrices_forget(void);

/* ---------- constants */

enum
{
	/* the most nodes posed in one game, over every mutator */
	MAXIMUM_POSED_NODES = 32,
};

/* the object groups a pose may name, and the group each stands for. "object"
is every object group */
static struct
{
	char const *name;
	unsigned long group_tag;
} const object_pose_groups[] =
{
	{ "biped", 'bipd' },
	{ "vehicle", 'vehi' },
	{ "weapon", 'weap' },
	{ "equipment", 'eqip' },
	{ "scenery", 'scen' },
	{ "object", 'obje' },
};

/* ---------- structures */

struct object_pose_node
{
	/* what the mutator named: the group, one tag of it or none, and the
	node. The node is looked up per object definition as it is met, since
	there is no walking the tag index from here */
	unsigned long group_tag;
	char tag_name[256];
	char node_name[32];
	real scale;
	real_vector3d offset;
};

/* a pose's node in one object definition, worked out once */
struct object_pose_resolved
{
	long definition_index;
	short pose;
	short node_index;
};

/* ---------- globals */

static struct
{
	struct object_pose_node nodes[MAXIMUM_POSED_NODES];
	long count;
	/* the nodes worked out per definition, as the objects are met */
	struct object_pose_resolved resolved[MAXIMUM_POSED_NODES * 8];
	long resolved_count;
} object_pose;

/* ---------- private code */

/* the model of an object definition, else NULL */
static struct model *object_pose_model(long definition_index)
{
	struct object_definition *definition;
	long model_index;

	if (definition_index == NONE)
		return NULL;
	definition = object_definition_get(definition_index);
	if (!definition)
		return NULL;
	model_index = definition->object.model.index;
	if (model_index == NONE)
		return NULL;
	return (struct model *)tag_get('mode', model_index);
}

/* a node of an object's model, by name */
static short object_pose_node_find(long definition_index, char const *node_name)
{
	struct model *model = object_pose_model(definition_index);
	long index;

	if (!model)
		return NONE;
	for (index = 0; index < model->nodes.count; index++)
	{
		struct model_node const *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, index, struct model_node);

		if (node && !csstrcasecmp(node->name, node_name))
			return (short)index;
	}
	return NONE;
}

/* the node a pose names in an object definition, worked out once and kept:
NONE where the definition is not of the pose's group or tag, or its model has
no such node */
static short object_pose_resolve(long pose, long definition_index)
{
	struct object_pose_node const *posed = &object_pose.nodes[pose];
	char const *name;
	short node_index;
	long index;

	for (index = 0; index < object_pose.resolved_count; index++)
		if (object_pose.resolved[index].definition_index == definition_index &&
			object_pose.resolved[index].pose == (short)pose)
			return object_pose.resolved[index].node_index;
	node_index = NONE;
	/* the tag it names, where it names one */
	name = tag_get_name(definition_index);
	if (!posed->tag_name[0] || (name && !csstrcasecmp(name, posed->tag_name)))
		node_index = object_pose_node_find(definition_index, posed->node_name);
	if (object_pose.resolved_count < (long)NUMBEROF(object_pose.resolved))
	{
		struct object_pose_resolved *kept = &object_pose.resolved[object_pose.resolved_count++];

		kept->definition_index = definition_index;
		kept->pose = (short)pose;
		kept->node_index = node_index;
	}
	return node_index;
}

/* ---------- public code */

long object_pose_group_tag(char const *name)
{
	long index;

	for (index = 0; index < (long)NUMBEROF(object_pose_groups); index++)
		if (!strcmp(object_pose_groups[index].name, name))
			return (long)object_pose_groups[index].group_tag;
	return NONE;
}

void object_pose_clear(void)
{
	if (object_pose.count)
		object_node_matrices_forget();
	object_pose.count = 0;
	object_pose.resolved_count = 0;
}

boolean object_pose_any(void)
{
	return object_pose.count != 0;
}

boolean object_pose_add(long group_tag, char const *tag_name, char const *node_name, real scale,
	real_vector3d const *offset, char *reason, unsigned long size)
{
	struct object_pose_node *posed;

	if (scale < OBJECT_POSE_MINIMUM_SCALE || scale > OBJECT_POSE_MAXIMUM_SCALE)
	{
		if (reason && size)
			snprintf(reason, (size_t)size, "a pose's scale is outside the %g to %g this build takes",
				(double)OBJECT_POSE_MINIMUM_SCALE, (double)OBJECT_POSE_MAXIMUM_SCALE);
		return FALSE;
	}
	if (offset && (offset->i < -OBJECT_POSE_MAXIMUM_OFFSET || offset->i > OBJECT_POSE_MAXIMUM_OFFSET ||
		offset->j < -OBJECT_POSE_MAXIMUM_OFFSET || offset->j > OBJECT_POSE_MAXIMUM_OFFSET ||
		offset->k < -OBJECT_POSE_MAXIMUM_OFFSET || offset->k > OBJECT_POSE_MAXIMUM_OFFSET))
	{
		if (reason && size)
			snprintf(reason, (size_t)size, "a pose moves a node further than the %g world units this build takes",
				(double)OBJECT_POSE_MAXIMUM_OFFSET);
		return FALSE;
	}
	if (strlen(node_name) >= sizeof(posed->node_name) || strlen(tag_name) >= sizeof(posed->tag_name))
	{
		if (reason && size)
			snprintf(reason, (size_t)size, "a pose names a tag or a node by more than a pose may hold");
		return FALSE;
	}
	if (object_pose.count == MAXIMUM_POSED_NODES)
	{
		if (reason && size)
			snprintf(reason, (size_t)size, "more of the objects' nodes are posed than a game may");
		return FALSE;
	}
	posed = &object_pose.nodes[object_pose.count++];
	posed->group_tag = (unsigned long)group_tag;
	csstrncpy(posed->tag_name, tag_name, sizeof(posed->tag_name) - 1);
	posed->tag_name[sizeof(posed->tag_name) - 1] = 0;
	csstrncpy(posed->node_name, node_name, sizeof(posed->node_name) - 1);
	posed->node_name[sizeof(posed->node_name) - 1] = 0;
	posed->scale = scale;
	if (offset)
		posed->offset = *offset;
	else
		posed->offset.i = posed->offset.j = posed->offset.k = 0.f;
	/* the nodes worked out before are worked out again, and the matrices
	kept from before the pose are not this game's */
	object_pose.resolved_count = 0;
	object_node_matrices_forget();
	(void)reason;
	(void)size;
	return TRUE;
}

void object_pose_node_orientations(long object_index, struct real_orientation *node_orientations)
{
	struct object_datum *object;
	long definition_index;
	long index;

	if (!object_pose.count || !node_orientations)
		return;
	object = object_get(object_index);
	if (!object)
		return;
	definition_index = object->definition_index;
	for (index = 0; index < object_pose.count; index++)
	{
		struct object_pose_node const *posed = &object_pose.nodes[index];
		short node_index = object_pose_resolve(index, definition_index);
		struct real_orientation *orientation;

		if (node_index == NONE)
			continue;
		orientation = &node_orientations[node_index];
		orientation->scale *= posed->scale;
		/* the offset is a vector (i, j, k), the translation a point (x, y, z) */
		orientation->translation.x += posed->offset.i;
		orientation->translation.y += posed->offset.j;
		orientation->translation.z += posed->offset.k;
	}
}

real object_pose_radius(long object_index, real radius)
{
	struct object_datum *object;
	long definition_index;
	long index;
	real most = 1.f;

	if (!object_pose.count)
		return radius;
	object = object_get(object_index);
	if (!object)
		return radius;
	definition_index = object->definition_index;
	for (index = 0; index < object_pose.count; index++)
	{
		struct object_pose_node const *posed = &object_pose.nodes[index];

		if (object_pose_resolve(index, definition_index) == NONE)
			continue;
		if (posed->scale > most)
			most = posed->scale;
	}
	if (most == 1.f)
		return radius;
	/* the node's own offset may put it further out than its scale alone */
	return radius * most + OBJECT_POSE_MAXIMUM_OFFSET;
}

#endif
