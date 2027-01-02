/*
ANIMATION_GRAPH_HALO2.C

Halo 2's animation graphs (animation_graph_halo2.h). Each function cites
its original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later). Kirk's lookups also ask the animation cache
for the resources the found weapon types will need (urgent and predicted
reads, K graph_resources_request): ours reads a clip's resource when its
bytes are wanted (animation_cache_halo2.c), so those requests are left out.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

/* ---------- headers */

#include "cseries.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "main/main_halo2.h"
#include "animations/animation_graph_halo2.h"
#include "animations/animation_codecs_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K animation_graph_lookups.cpp:1474 */
	ANIMATION_HALO2_ANY_WEAPON_TYPE_FLAG = 1,
	ANIMATION_HALO2_ANY_WEAPON_CLASS_FLAG = 2,
	ANIMATION_HALO2_ANY_MODE_FLAG = 4,
	ANIMATION_HALO2_WEAPON_LOOKUP_STEP_COUNT = 8
};

/* ---------- private code */

static struct animation_in_graph_halo2 animation_in_graph_halo2_none(
	void)
{
	struct animation_in_graph_halo2 none;

	none.graph_index = NONE;
	none.index = NONE;
	return none;
}

/* K _random's real (damage_halo2.c's scale): 0 to 1 from the seed; K
animation_graph_choose_variant (animation_graph_lookups.cpp): a state
without a fixed seed (the first-person weapons', first_person_halo2.c)
draws from the machine's own seed */
static real animation_halo2_random_real(
	boolean use_deterministic_seed)
{
	return (real)main_halo2_random(use_deterministic_seed ? main_halo2_deterministic_seed() : main_halo2_local_seed()) *
		(1.0f / 65535.0f);
}

/* the movement record's size for the clip's movement format, 0 none */
static long animation_halo2_movement_record_size(
	long frame_info_type)
{
	switch (frame_info_type)
	{
	case _animation_halo2_movement_xy:
		return ANIMATION_HALO2_MOVEMENT_XY_SIZE;
	case _animation_halo2_movement_xy_turn:
		return ANIMATION_HALO2_MOVEMENT_XY_TURN_SIZE;
	case _animation_halo2_movement_xyz_turn:
		return ANIMATION_HALO2_MOVEMENT_XYZ_TURN_SIZE;
	}
	return 0;
}

/* K movement_get's place: the movement follows both pose blocks and both
sets of node flags */
static byte const *animation_halo2_movement_record(
	struct animation_data_halo2 const *clip,
	long frame)
{
	struct animation_data_sizes_halo2 const *sizes = clip->sizes;
	long size = animation_halo2_movement_record_size(clip->frame_info_type);

	if (!size || !clip->data || !sizes || frame < 0 || frame >= clip->frame_count)
		return NULL;
	return clip->data + sizes->static_data_size + sizes->animated_node_flags_size + (short)frame * size +
		sizes->animated_data_size + sizes->static_node_flags_size;
}

/* ---------- public code */

struct animation_graph_halo2 *animation_graph_halo2_get(
	long graph_tag_index)
{
	if (graph_tag_index == NONE)
		return NULL;
	return (struct animation_graph_halo2 *)tag_get(ANIMATION_GRAPH_HALO2_GROUP_TAG, graph_tag_index);
}

/* K graph_inherited_get (animation_graph_lookups.h) */
struct animation_graph_halo2 *animation_graph_halo2_inherited(
	struct animation_graph_halo2 *graph,
	long graph_index)
{
	struct animation_graph_inheritance_halo2 *inheritance;

	if (!graph || graph_index < 0)
		return NULL;
	inheritance = TAG_BLOCK_HALO2_GET(&graph->inheritance, graph_index, struct animation_graph_inheritance_halo2);
	return inheritance ? animation_graph_halo2_get(inheritance->graph_tag_index) : NULL;
}

/* K graph_animation_get (animation_graph_lookups.h) */
struct animation_halo2 *animation_graph_halo2_animation(
	struct animation_graph_halo2 *graph,
	long index)
{
	if (!graph || index == NONE)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&graph->animations, index, struct animation_halo2);
}

/* K animation_graph_resolve_clip (@retail 0x1dd880) */
void animation_graph_halo2_resolve_clip(
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id,
	struct animation_graph_halo2 **clip_graph,
	struct animation_halo2 **animation)
{
	*clip_graph = animation_id.graph_index == NONE ? graph : animation_graph_halo2_inherited(graph, animation_id.graph_index);
	*animation = animation_id.index == NONE ? NULL : animation_graph_halo2_animation(*clip_graph, animation_id.index);
}

/* K s_graph_weapon_type::find_transition (@retail 0x1db070): the first exact
match; all four keys must match, NONE too */
static struct animation_in_graph_halo2 animation_weapon_type_halo2_find_transition(
	struct animation_weapon_type_halo2 *entry,
	long source_set,
	signed char source_key_0,
	signed char source_key_1,
	long destination_mode,
	long destination_set,
	signed char destination_key_0,
	signed char destination_key_1,
	signed char event_kind)
{
	long group_index;

	for (group_index = 0; group_index < entry->transition_groups.count; group_index++)
	{
		struct animation_transition_group_halo2 *group = TAG_BLOCK_HALO2_GET(&entry->transition_groups, group_index,
			struct animation_transition_group_halo2);
		long i;

		if (!group || group->name != source_set || group->source_key_0 != source_key_0 || group->source_key_1 != source_key_1)
			continue;
		for (i = 0; i < group->transitions.count; i++)
		{
			struct animation_transition_halo2 *transition = TAG_BLOCK_HALO2_GET(&group->transitions, i,
				struct animation_transition_halo2);

			if (transition && transition->destination_mode == destination_mode && transition->destination_set == destination_set &&
				transition->destination_key_0 == destination_key_0 && transition->destination_key_1 == destination_key_1 &&
				transition->event_kind == event_kind)
			{
				return transition->animation;
			}
		}
	}
	return animation_in_graph_halo2_none();
}

/* K s_graph_tag::transition_find (@retail 0x1dc8c0): the source's mode and
weapon fall back as the iterator does. (Kirk's requests the clip's variants
and the destination's resources on a match: ours reads a clip when its
bytes are wanted) */
struct animation_in_graph_halo2 animation_graph_halo2_transition_find(
	struct animation_graph_halo2 *graph,
	long mode,
	long weapon_class,
	long weapon_type,
	long source_set,
	signed char source_key_0,
	signed char source_key_1,
	long destination_mode,
	long destination_set,
	signed char destination_key_0,
	signed char destination_key_1,
	signed char event_kind)
{
	struct animation_in_graph_halo2 result = animation_in_graph_halo2_none();

	if (graph && weapon_class != NONE)
	{
		struct animation_weapon_type_iterator_halo2 iterator;
		long iterator_mode = NONE, iterator_weapon_class = NONE, iterator_weapon_type = NONE;
		struct animation_weapon_type_halo2 *entry;

		animation_weapon_type_iterator_halo2_new(&iterator, graph, mode, weapon_class, weapon_type);
		entry = animation_weapon_type_iterator_halo2_next(&iterator, &iterator_mode, &iterator_weapon_class,
			&iterator_weapon_type);
		while (entry)
		{
			result = animation_weapon_type_halo2_find_transition(entry, source_set, source_key_0, source_key_1,
				destination_mode, destination_set, destination_key_0, destination_key_1, event_kind);
			if (result.index != NONE)
				break;
			entry = animation_weapon_type_iterator_halo2_next(&iterator, &iterator_mode, &iterator_weapon_class,
				&iterator_weapon_type);
		}
	}
	return result;
}

/* K animation_graph_get_initial_transform (@retail 0x1dd8f0): the root's
stored first frame (its rotation unpacked and normalized: exactly, where
the Xbox estimates); the identity and FALSE without one */
boolean animation_graph_halo2_initial_transform(
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id,
	struct animation_orientation_halo2 *out)
{
	struct animation_graph_halo2 *clip_graph;
	struct animation_halo2 *animation;
	struct animation_first_frame_halo2 *first_frame;

	memset(out, 0, sizeof(*out));
	out->rotation.w = 1.0f;
	out->scale = 1.0f;
	animation_graph_halo2_resolve_clip(graph, animation_id, &clip_graph, &animation);
	if (!animation || animation->first_frame_index == NONE || !clip_graph ||
		!(first_frame = TAG_BLOCK_HALO2_GET(&clip_graph->first_frames, animation->first_frame_index,
			struct animation_first_frame_halo2)))
	{
		return FALSE;
	}
	{
		real q[4], n;
		long i;

		for (i = 0; i < 4; i++)
			q[i] = (real)first_frame->rotation[i];
		n = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
		n = n > 0.0f ? (real)(1.0 / sqrt(n)) : 0.0f;
		out->rotation.i = q[0] * n;
		out->rotation.j = q[1] * n;
		out->rotation.k = q[2] * n;
		out->rotation.w = q[3] * n;
	}
	out->position = first_frame->position;
	out->scale = first_frame->scale;
	return TRUE;
}

/* K animation_graph_get_aiming_screen (@retail 0x1daf30). (Kirk's requests
the clip's variants first: ours reads a clip when its bytes are wanted) */
struct animation_blend_screen_halo2 const *animation_graph_halo2_get_aiming_screen(
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id)
{
	struct animation_graph_halo2 *clip_graph;
	struct animation_halo2 *animation;

	if (!graph || animation_id.index == NONE)
		return NULL;
	animation_graph_halo2_resolve_clip(graph, animation_id, &clip_graph, &animation);
	if (!clip_graph || !animation || animation->blend_screen == NONE)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&clip_graph->blend_screens, animation->blend_screen, struct animation_blend_screen_halo2);
}

/* K sorted_array_find_by_key (sorted_array.cpp @retail 0x1dd560) */
void *animation_halo2_sorted_find(
	struct tag_block_halo2 const *block,
	long key,
	long element_size)
{
	byte *elements;
	long lower = 0, upper;
	boolean last = FALSE;

	if (!block || block->count <= 0 || !tag_block_halo2_valid(block, element_size))
		return NULL;
	elements = (byte *)tag_block_halo2_element(block, 0, element_size);
	upper = block->count - 1;
	while (!last && lower <= upper)
	{
		long middle = (lower + upper) >> 1;
		long element_key;

		last = lower == upper;
		memcpy(&element_key, elements + middle * element_size, sizeof(element_key));
		if (element_key == key)
			return elements + middle * element_size;
		if (element_key > key)
			upper = middle - 1;
		else
			lower = middle + 1;
	}
	return NULL;
}

void animation_weapon_type_iterator_halo2_new(
	struct animation_weapon_type_iterator_halo2 *iterator,
	struct animation_graph_halo2 *graph,
	long mode,
	long weapon_class,
	long weapon_type)
{
	iterator->graph = graph;
	iterator->mode = mode;
	iterator->weapon_class = weapon_class;
	iterator->weapon_type = weapon_type;
	iterator->step = 0; /* K _weapon_lookup_exact */
	iterator->mode_entry = NULL;
	iterator->class_entry = NULL;
}

/* K graph_weapon_type_iterate (@retail 0x2963f0): each level skips its
fallback if the name asked for was "any" already */
struct animation_weapon_type_halo2 *animation_weapon_type_iterator_halo2_next(
	struct animation_weapon_type_iterator_halo2 *iterator,
	long *found_mode,
	long *found_weapon_class,
	long *found_weapon_type)
{
	long const any = string_id_halo2_resolve(_halo2_string_id_any);
	struct animation_weapon_type_halo2 *result = NULL;

	while (!result && iterator->step < ANIMATION_HALO2_WEAPON_LOOKUP_STEP_COUNT && iterator->graph)
	{
		boolean skip_mode = FALSE;

		/* a new mode forgets the class found */
		if (!iterator->mode_entry)
		{
			if (iterator->step & ANIMATION_HALO2_ANY_MODE_FLAG)
			{
				if (iterator->mode == any)
					skip_mode = TRUE;
				else
					*found_mode = any;
			}
			else
			{
				*found_mode = iterator->mode;
			}
			if (!skip_mode)
			{
				iterator->mode_entry = (struct animation_graph_mode_halo2 *)animation_halo2_sorted_find(
					&iterator->graph->modes, *found_mode, (long)sizeof(struct animation_graph_mode_halo2));
				iterator->class_entry = NULL;
			}
		}
		if (iterator->mode_entry)
		{
			boolean skip_class = FALSE;

			if (!iterator->class_entry)
			{
				if (iterator->step & ANIMATION_HALO2_ANY_WEAPON_CLASS_FLAG)
				{
					if (iterator->weapon_class == any)
						skip_class = TRUE;
					else
						*found_weapon_class = any;
				}
				else
				{
					*found_weapon_class = iterator->weapon_class;
				}
				if (!skip_class)
				{
					iterator->class_entry = (struct animation_graph_mode_halo2 *)animation_halo2_sorted_find(
						&iterator->mode_entry->children, *found_weapon_class, (long)sizeof(struct animation_graph_mode_halo2));
				}
			}
			if (iterator->class_entry)
			{
				boolean skip_type = FALSE;

				if (iterator->step & ANIMATION_HALO2_ANY_WEAPON_TYPE_FLAG)
				{
					if (iterator->weapon_type == any)
						skip_type = TRUE;
					else
						*found_weapon_type = any;
				}
				else
				{
					*found_weapon_type = iterator->weapon_type;
				}
				if (!skip_type)
				{
					result = (struct animation_weapon_type_halo2 *)animation_halo2_sorted_find(
						&iterator->class_entry->children, *found_weapon_type, (long)sizeof(struct animation_weapon_type_halo2));
				}
				/* when the type's bit rolls over the class found expires;
				when both low bits do, the mode too */
				iterator->step++;
				if (!(iterator->step & ANIMATION_HALO2_ANY_WEAPON_TYPE_FLAG))
				{
					iterator->class_entry = NULL;
					if (!(iterator->step & ANIMATION_HALO2_ANY_WEAPON_CLASS_FLAG))
						iterator->mode_entry = NULL;
				}
			}
			else
			{
				/* a missing class: its exact and "any" types skipped */
				iterator->step = (iterator->step + ANIMATION_HALO2_ANY_WEAPON_CLASS_FLAG) & ~(unsigned long)ANIMATION_HALO2_ANY_WEAPON_TYPE_FLAG;
				if (!(iterator->step & ANIMATION_HALO2_ANY_WEAPON_CLASS_FLAG))
					iterator->mode_entry = NULL;
			}
		}
		else
		{
			/* a missing mode rules out every class and type below it */
			iterator->step = (iterator->step + ANIMATION_HALO2_ANY_MODE_FLAG) &
				~(unsigned long)(ANIMATION_HALO2_ANY_WEAPON_TYPE_FLAG | ANIMATION_HALO2_ANY_WEAPON_CLASS_FLAG);
			iterator->class_entry = NULL;
		}
	}
	return result;
}

/* K s_graph_tag::animation_get (@retail 0x1db170) and overlay_get: the
weapon types in their fallback order, each's sorted clips by the set */
static struct animation_in_graph_halo2 animation_graph_halo2_named_get(
	struct animation_graph_halo2 *graph,
	boolean overlay,
	long mode,
	long weapon_class,
	long weapon_type,
	long set,
	long *found_mode,
	long *found_weapon_class,
	long *found_weapon_type)
{
	struct animation_in_graph_halo2 result = animation_in_graph_halo2_none();

	if (graph && weapon_class != NONE)
	{
		struct animation_weapon_type_iterator_halo2 iterator;
		long iterator_mode = NONE, iterator_weapon_class = NONE, iterator_weapon_type = NONE;
		struct animation_weapon_type_halo2 *entry;

		animation_weapon_type_iterator_halo2_new(&iterator, graph, mode, weapon_class, weapon_type);
		entry = animation_weapon_type_iterator_halo2_next(&iterator, &iterator_mode, &iterator_weapon_class,
			&iterator_weapon_type);
		while (entry)
		{
			struct animation_named_halo2 *named = (struct animation_named_halo2 *)animation_halo2_sorted_find(
				overlay ? &entry->overlays : &entry->named_animations, set, (long)sizeof(struct animation_named_halo2));

			result = named ? named->animation : animation_in_graph_halo2_none();
			if (result.index != NONE)
				break;
			entry = animation_weapon_type_iterator_halo2_next(&iterator, &iterator_mode, &iterator_weapon_class,
				&iterator_weapon_type);
		}
		/* the last names tried, even with no clip found */
		if (found_mode)
			*found_mode = iterator_mode;
		if (found_weapon_class)
			*found_weapon_class = iterator_weapon_class;
		if (found_weapon_type)
			*found_weapon_type = iterator_weapon_type;
	}
	return result;
}

struct animation_in_graph_halo2 animation_graph_halo2_animation_get(
	struct animation_graph_halo2 *graph,
	long mode,
	long weapon_class,
	long weapon_type,
	long set,
	long *found_mode,
	long *found_weapon_class,
	long *found_weapon_type)
{
	return animation_graph_halo2_named_get(graph, FALSE, mode, weapon_class, weapon_type, set, found_mode,
		found_weapon_class, found_weapon_type);
}

struct animation_in_graph_halo2 animation_graph_halo2_overlay_get(
	struct animation_graph_halo2 *graph,
	long mode,
	long weapon_class,
	long weapon_type,
	long set,
	long *found_mode,
	long *found_weapon_class,
	long *found_weapon_type)
{
	return animation_graph_halo2_named_get(graph, TRUE, mode, weapon_class, weapon_type, set, found_mode,
		found_weapon_class, found_weapon_type);
}

/* K s_graph_tag::animation_find (@retail 0x1dc790): the clip at the item
and animation indices of a set (a hit reaction's side and variant), the
weapon types in their fallback order; an index past the set's items or
their clips is an empty id here (K requires both in range) */
struct animation_in_graph_halo2 animation_graph_halo2_animation_find(
	struct animation_graph_halo2 *graph,
	long mode,
	long weapon_class,
	long weapon_type,
	long set,
	long item_index,
	long animation_index,
	long *found_mode,
	long *found_weapon_class,
	long *found_weapon_type)
{
	struct animation_in_graph_halo2 result = animation_in_graph_halo2_none();

	if (graph && weapon_class != NONE)
	{
		struct animation_weapon_type_iterator_halo2 iterator;
		long iterator_mode = NONE, iterator_weapon_class = NONE, iterator_weapon_type = NONE;
		struct animation_weapon_type_halo2 *entry;

		animation_weapon_type_iterator_halo2_new(&iterator, graph, mode, weapon_class, weapon_type);
		entry = animation_weapon_type_iterator_halo2_next(&iterator, &iterator_mode, &iterator_weapon_class,
			&iterator_weapon_type);
		while (entry)
		{
			struct animation_set_halo2 *set_entry = (struct animation_set_halo2 *)animation_halo2_sorted_find(
				&entry->sets, set, (long)sizeof(struct animation_set_halo2));
			struct animation_set_item_halo2 *item = set_entry ?
				TAG_BLOCK_HALO2_GET(&set_entry->items, item_index, struct animation_set_item_halo2) : NULL;
			struct animation_in_graph_halo2 *clip = item ?
				TAG_BLOCK_HALO2_GET(&item->animations, animation_index, struct animation_in_graph_halo2) : NULL;

			result = clip ? *clip : animation_in_graph_halo2_none();
			if (result.index != NONE)
				break;
			entry = animation_weapon_type_iterator_halo2_next(&iterator, &iterator_mode, &iterator_weapon_class,
				&iterator_weapon_type);
		}
		if (found_mode)
			*found_mode = iterator_mode;
		if (found_weapon_class)
			*found_weapon_class = iterator_weapon_class;
		if (found_weapon_type)
			*found_weapon_type = iterator_weapon_type;
	}
	return result;
}

/* K s_graph_tag::animation_by_name (@retail 0x1dd0b0): the first clip of
the name, the graph's own, then each inherited graph's; a missing graph
ends the search */
struct animation_in_graph_halo2 animation_graph_halo2_animation_by_name(
	struct animation_graph_halo2 *graph,
	long name)
{
	struct animation_in_graph_halo2 result = animation_in_graph_halo2_none();
	struct animation_graph_halo2 *search = graph;
	long graph_index = NONE;

	while (search)
	{
		long i;

		for (i = 0; i < search->animations.count; i++)
		{
			struct animation_halo2 *animation = animation_graph_halo2_animation(search, i);

			if (animation && animation->name == name)
			{
				result.graph_index = (short)graph_index;
				result.index = (short)i;
				return result;
			}
		}
		graph_index++;
		if (!graph || graph_index >= graph->inheritance.count)
			break;
		search = animation_graph_halo2_inherited(graph, graph_index);
	}
	return result;
}

/* K animation_graph_get_variant_root (animation_graph_lookups.cpp:320) */
struct animation_in_graph_halo2 animation_graph_halo2_variant_root(
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id)
{
	struct animation_graph_halo2 *clip_graph;
	struct animation_halo2 *animation;

	animation_graph_halo2_resolve_clip(graph, animation_id, &clip_graph, &animation);
	if (animation && (animation->first_variant_index != NONE || animation->next_variant_index != NONE) &&
		animation->first_variant_index != NONE)
	{
		animation_id.index = animation->first_variant_index;
	}
	return animation_id;
}

/* K animation_graph_choose_variant (@retail 0x1dd630): the first variant
wins with a weight of at least 1; otherwise the first whose weight reaches
one draw from 0 to 1, or the last */
struct animation_in_graph_halo2 animation_graph_halo2_choose_variant(
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id,
	boolean use_deterministic_seed)
{
	struct animation_graph_halo2 *clip_graph;
	struct animation_halo2 *animation;

	animation_graph_halo2_resolve_clip(graph, animation_id, &clip_graph, &animation);
	if (animation && (animation->first_variant_index != NONE || animation->next_variant_index != NONE))
	{
		animation_id = animation_graph_halo2_variant_root(graph, animation_id);
		animation = animation_graph_halo2_animation(clip_graph, animation_id.index);
		if (animation && 1.0f > animation->weight)
		{
			real threshold = animation_halo2_random_real(use_deterministic_seed);

			while (animation && animation->next_variant_index != NONE)
			{
				struct animation_halo2 *next;

				if (animation->weight >= threshold)
					break;
				next = animation_graph_halo2_animation(clip_graph, animation->next_variant_index);
				if (!next)
					break;
				animation_id.index = animation->next_variant_index;
				animation = next;
			}
		}
	}
	return animation_id;
}

/* K animation_graph_get_clip_bytes (@retail 0x1dd7c0) */
byte *animation_graph_halo2_clip_bytes(
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id)
{
	struct animation_graph_halo2 *clip_graph;
	struct animation_halo2 *animation;

	animation_graph_halo2_resolve_clip(graph, animation_id, &clip_graph, &animation);
	if (!animation)
		return NULL;
	if (animation->internal_flags & ANIMATION_HALO2_IN_RESOURCE_FLAG)
	{
		struct animation_resource_halo2 *resource =
			TAG_BLOCK_HALO2_GET(&clip_graph->resources, animation->resource_index, struct animation_resource_halo2);
		byte *block = resource ? (byte *)animation_cache_halo2_get_resource(resource) : NULL;

		/* (ours) the clip's data must lie in its resource */
		if (!block || animation->resource_offset < 0 ||
			animation->resource_offset + animation_data_halo2_size(&animation->sizes) > resource->size)
		{
			return NULL;
		}
		return block + animation->resource_offset;
	}
	/* (ours) the clip's data must be in the map's tags */
	if (animation->data_size < animation_data_halo2_size(&animation->sizes))
		return NULL;
	{
		struct tag_block_halo2 data;

		data.count = animation->data_size;
		data.address = animation->data;
		return (byte *)tag_block_halo2_element(&data, 0, 1);
	}
}

/* K animation_graph_get_codec_input (@retail 0x1ddb40) */
boolean animation_graph_halo2_codec_input(
	struct animation_data_halo2 *out,
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id)
{
	struct animation_graph_halo2 *clip_graph;
	struct animation_halo2 *animation;
	byte *bytes;

	if (animation_id.index == NONE)
		return FALSE;
	animation_graph_halo2_resolve_clip(graph, animation_id, &clip_graph, &animation);
	if (!animation || !(bytes = animation_graph_halo2_clip_bytes(graph, animation_id)))
		return FALSE;
	out->data = bytes;
	out->sizes = &animation->sizes;
	out->node_count = animation->node_count;
	out->frame_info_type = (byte)animation->frame_info_type;
	out->frame_count = animation->frame_count;
	return TRUE;
}

/* K s_animation_motion_data::movement_get (animation_frame_motion.cpp
@retail 0x20aa70) */
void animation_data_halo2_movement_get(
	struct animation_data_halo2 const *clip,
	long frame,
	real_vector3d *movement,
	real *turn)
{
	byte const *record = animation_halo2_movement_record(clip, frame);

	movement->i = movement->j = movement->k = 0.0f;
	*turn = 0.0f;
	if (!record)
		return;
	switch (clip->frame_info_type)
	{
	case _animation_halo2_movement_xy:
		memcpy(&movement->i, record, 2 * sizeof(real));
		break;
	case _animation_halo2_movement_xy_turn:
		memcpy(&movement->i, record, 2 * sizeof(real));
		memcpy(turn, record + 2 * sizeof(real), sizeof(real));
		break;
	case _animation_halo2_movement_xyz_turn:
		memcpy(&movement->i, record, 3 * sizeof(real));
		memcpy(turn, record + 3 * sizeof(real), sizeof(real));
		break;
	}
}

/* K animation_compute_average_movement (@retail 0x20ab60): the movement
over the frames less one, the turn over them all; a single frame's as it
is */
void animation_data_halo2_average_movement(
	struct animation_data_halo2 const *clip,
	real_vector3d *movement,
	real *turn)
{
	long frame;

	movement->i = movement->j = movement->k = 0.0f;
	*turn = 0.0f;
	if (!animation_halo2_movement_record_size(clip->frame_info_type))
		return;
	for (frame = 0; frame < clip->frame_count; frame++)
	{
		real_vector3d step;
		real step_turn;

		animation_data_halo2_movement_get(clip, frame, &step, &step_turn);
		movement->i += step.i;
		movement->j += step.j;
		movement->k += step.k;
		*turn += step_turn;
	}
	if (clip->frame_count - 1 > 0)
	{
		movement->i /= (real)clip->frame_count - 1.0f;
		movement->j /= (real)clip->frame_count - 1.0f;
		movement->k /= (real)clip->frame_count - 1.0f;
		*turn /= (real)clip->frame_count;
	}
}

long animation_data_halo2_size(
	struct animation_data_sizes_halo2 const *sizes)
{
	return (long)sizes->static_data_size + sizes->animated_data_size + sizes->static_node_flags_size +
		sizes->animated_node_flags_size + sizes->movement_data_size + sizes->position_data_size;
}

/* ---------- the marker pairs (K animation_graph_lookups.cpp) */

enum
{
	/* K's pair search steps */
	_animation_pair_halo2_exact = 0,
	_animation_pair_halo2_mode_any_mode = 1,
	ANIMATION_PAIR_HALO2_MODE_STEP_COUNT = 2,
	_animation_pair_halo2_weapon_any_class = 1,
	_animation_pair_halo2_weapon_any_mode = 2,
	_animation_pair_halo2_weapon_any_mode_and_class = 3,
	ANIMATION_PAIR_HALO2_WEAPON_STEP_COUNT = 4,
};

/* K animation_graph_mode_pairs: a pair of an entry's list (NULL past it) */
static boolean animation_graph_halo2_pair_take(
	struct animation_graph_mode_halo2 const *entry,
	long index,
	struct animation_pair_iterator_halo2 *iterator)
{
	long const *pair = (long const *)tag_block_halo2_element(&entry->pairs, index, 8);

	if (!pair)
		return FALSE;
	iterator->marker_name = pair[0];
	iterator->target_marker_name = pair[1];
	iterator->index = (short)index;
	return TRUE;
}

void animation_pair_iterator_halo2_reset(
	struct animation_pair_iterator_halo2 *iterator)
{
	iterator->marker_name = NONE;
	iterator->target_marker_name = NONE;
	iterator->index = NONE;
	iterator->step = _animation_pair_halo2_exact;
	iterator->mode = NONE;
	iterator->weapon_class = NONE;
}

/* A missing mode starts the fallback at zero; an exhausted list carries the
next index into the fallback, skipping its earlier pairs (as K's) */
boolean animation_graph_halo2_next_mode_pair(
	struct animation_graph_halo2 *graph,
	struct animation_pair_iterator_halo2 *iterator)
{
	long index = iterator->index + 1;

	if (!graph)
		return FALSE;
	for (;;)
	{
		struct animation_graph_mode_halo2 *entry = NULL;

		while (iterator->step < ANIMATION_PAIR_HALO2_MODE_STEP_COUNT && !entry)
		{
			short step = iterator->step;

			entry = animation_halo2_sorted_find(&graph->modes, step == _animation_pair_halo2_exact ? iterator->mode :
				string_id_halo2_resolve(_halo2_string_id_any), sizeof(struct animation_graph_mode_halo2));
			if (!entry)
			{
				iterator->step = step + 1;
				index = 0;
			}
		}
		if (!entry)
			return FALSE;
		if (index >= entry->pairs.count)
		{
			iterator->step++;
			continue;
		}
		return animation_graph_halo2_pair_take(entry, index, iterator);
	}
}

boolean animation_graph_halo2_next_weapon_pair(
	struct animation_graph_halo2 *graph,
	struct animation_pair_iterator_halo2 *iterator)
{
	long index = iterator->index + 1;
	long any = string_id_halo2_resolve(_halo2_string_id_any);

	if (!graph)
		return FALSE;
	for (;;)
	{
		struct animation_graph_mode_halo2 *entry = NULL;

		while (iterator->step < ANIMATION_PAIR_HALO2_WEAPON_STEP_COUNT && !entry)
		{
			short step = iterator->step;
			boolean any_mode = step == _animation_pair_halo2_weapon_any_mode || step == _animation_pair_halo2_weapon_any_mode_and_class;
			boolean any_class = step == _animation_pair_halo2_weapon_any_class || step == _animation_pair_halo2_weapon_any_mode_and_class;
			struct animation_graph_mode_halo2 *mode_entry = animation_halo2_sorted_find(&graph->modes,
				any_mode ? any : iterator->mode, sizeof(struct animation_graph_mode_halo2));

			if (mode_entry)
			{
				entry = animation_halo2_sorted_find(&mode_entry->children, any_class ? any : iterator->weapon_class,
					sizeof(struct animation_graph_mode_halo2));
			}
			/* a missing list restarts the search at the first pair */
			if (!entry)
			{
				iterator->step = step + 1;
				index = 0;
			}
		}
		if (!entry)
			return FALSE;
		if (index < entry->pairs.count)
			return animation_graph_halo2_pair_take(entry, index, iterator);
		/* past the last pair: the same index in the next list */
		iterator->step++;
	}
}

#endif
