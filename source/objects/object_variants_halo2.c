/*
OBJECT_VARIANTS_HALO2.C

Halo 2's model variants on objects (object_variants_halo2.h).

A new object takes its variant (the placement's name, else its
definition's default), then each region of its model draws a look from
what the variant offers (the deterministic seed steps for each entry with
alternatives, and for each draw between two or more looks), and near the
end of its creation the variant's children are made and attached at their
markers.

Not here yet, each with its system:
- the effects started at the regions' markers (K object_update_effect_locations);
- the physics on a look's change (K physlib_object_on_permutation_change):
  at creation the object has no physics component yet, so K's does nothing
  there either;
- render still draws each region's first permutation (it doesn't read the
  object's looks yet), and the markers count the first permutation only.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/objects/object_regions.cpp, K/src/objects/model_name_lookup.cpp,
K/src/objects/render_model_nodes_and_permutations.cpp,
K/src/objects/object_attachment.cpp, K/src/objects/object_transforms.cpp,
K/include/objects/model_tag.h, K/include/objects/object_region_choices.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "objects/object_variants_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "memory/data_halo2.h"
#include "cache/cache_files_halo2.h"
#include "main/main_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K render_model_nodes_and_permutations.cpp */
	MODEL_HALO2_PERMUTATION_CHOICE_LIMIT = 32,
	MODEL_HALO2_PERMUTATION_NOT_RANDOM = 1,
	/* K object_regions.h: the current and saved permutations, then the choices */
	OBJECT_HALO2_REGION_PERMUTATION_ARRAYS = 2,
	OBJECT_HALO2_REGION_PERMUTATION_BYTES = OBJECT_HALO2_REGION_PERMUTATION_ARRAYS + 8,
	/* K object_drawing_state.h */
	OBJECT_HALO2_DEFAULT_DAMAGE_STATE = 0,
	OBJECT_HALO2_STATE_FLAGS_CLEAR = 0,
};

#define MODEL_HALO2_RANDOM_FRACTION_SCALE (1.0f / 65535.0f) /* K k_random_fraction_scale */

/* ---------- structures */

/* K s_region_permutation_choice (object_region_choices.h): the byte layout,
as the choices follow the two byte arrays unaligned */
struct object_halo2_region_choice
{
	signed char variant_permutation_index; /* NONE outside the variant */
	unsigned char damage_state;
	unsigned char state_flags;
	unsigned char unknown03;
	unsigned char effect_index[4];         /* NONE: no damage effect */
};
typedef char object_halo2_region_choice_size_check[sizeof(struct object_halo2_region_choice) == 8 ? 1 : -1];

/* K s_permutation_choice (render_model_nodes_and_permutations.cpp) */
struct model_halo2_permutation_choice
{
	long permutation_index;
	long variant_permutation_index;
	long damage_state;
	long state_flags;
	long effect_tag_index;
	long effect_marker_name;
	real weight;
};

/* ---------- private code */

static struct model_definition_halo2 const *model_halo2_get(
	long model_index)
{
	return model_index == NONE ? NULL : tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, model_index);
}

/* K random_next_real (real_math_types.h): the deterministic seed stepped,
0 to 1 */
static real model_halo2_random_real(
	void)
{
	return (real)main_halo2_random(main_halo2_deterministic_seed()) * MODEL_HALO2_RANDOM_FRACTION_SCALE;
}

/* K object_get_region_arrays (object_regions.cpp @retail 0xba690) */
static long object_halo2_region_arrays(
	struct object_halo2 *object,
	signed char **current,
	signed char **saved,
	struct object_halo2_region_choice **choices)
{
	unsigned char *regions = (unsigned char *)object + object->region_permutations.offset;
	long count = (unsigned short)object->region_permutations.size / OBJECT_HALO2_REGION_PERMUTATION_BYTES;

	*current = (signed char *)regions;
	*saved = (signed char *)regions + count;
	*choices = (struct object_halo2_region_choice *)(regions + OBJECT_HALO2_REGION_PERMUTATION_ARRAYS * count);
	return count;
}

static void object_halo2_region_choice_clear(
	struct object_halo2_region_choice *choice)
{
	choice->variant_permutation_index = NONE;
	choice->damage_state = OBJECT_HALO2_DEFAULT_DAMAGE_STATE;
	choice->state_flags = OBJECT_HALO2_STATE_FLAGS_CLEAR;
	memset(choice->effect_index, 0xFF, sizeof(choice->effect_index));
}

/* K permutation_choice_pick_weighted (@retail 0x16dce0): one of the
choices by weight (a draw only between two or more); NONE without any */
static long model_halo2_pick_weighted(
	long count,
	struct model_halo2_permutation_choice const *choices)
{
	real total_weight = 0.0f, random, sum = 0.0f;
	long i;

	if (count == 0)
		return NONE;
	if (count == 1)
		return 0;
	for (i = 0; i < count; i++)
		total_weight = choices[i].weight + total_weight;
	random = model_halo2_random_real() * total_weight;
	for (i = 0; i < count; i++)
	{
		sum = choices[i].weight + sum;
		if (sum >= random || i == count - 1)
			return i;
	}
	return NONE;
}

/* K model_variant_region_get_choices (@retail 0x16dad0): the looks a
variant's region offers, one per entry (or only the entry
variant_permutation_index). random, for a new object, draws the entry's own
look or one of its alternatives; otherwise the look for the damage state
and flags, then again without the flags if no entry has one. The final
draw takes the entry's weight even for an alternative */
static void model_halo2_variant_region_get_choices(
	struct model_variant_region_halo2 const *region,
	long variant_permutation_index,
	long damage_state,
	long state_flags,
	boolean random,
	long maximum_count,
	long *count,
	struct model_halo2_permutation_choice *choices)
{
	long passes = 1;

	do
	{
		long i;

		passes--;
		for (i = 0; i < region->permutations.count; i++)
		{
			struct model_variant_permutation_halo2 const *permutation;
			long choice_damage_state = damage_state;
			long choice_state_flags = (unsigned char)state_flags;
			long choice_permutation_index;
			long effect_marker_name = 0;
			long effect_tag_index = NONE;

			if (variant_permutation_index != NONE && variant_permutation_index != i)
				continue;
			permutation = TAG_BLOCK_HALO2_GET(&region->permutations, i, struct model_variant_permutation_halo2);
			if (!permutation)
				continue;
			/* each alternative a slice of the unit interval, the entry's
			own look the rest */
			if (random && permutation->alternatives.count > 0)
			{
				real random_value = model_halo2_random_real();
				real sum = 0.0f;
				long j;

				choice_permutation_index = permutation->permutation_index;
				for (j = 0; j < permutation->alternatives.count; j++)
				{
					struct model_variant_alternative_halo2 const *alternative = TAG_BLOCK_HALO2_GET(
						&permutation->alternatives, j, struct model_variant_alternative_halo2);
					real next_sum = alternative->weight + sum;

					if (next_sum > random_value)
					{
						choice_permutation_index = alternative->permutation_index;
						effect_tag_index = alternative->effect_tag_index;
						effect_marker_name = alternative->effect_marker_name;
						choice_damage_state = alternative->damage_state;
						choice_state_flags = alternative->state_flags;
						break;
					}
					sum = next_sum;
				}
			}
			else if (damage_state == OBJECT_HALO2_DEFAULT_DAMAGE_STATE && state_flags == OBJECT_HALO2_STATE_FLAGS_CLEAR)
			{
				choice_permutation_index = permutation->permutation_index;
			}
			else
			{
				/* both fields on this pass; the next can drop the flags */
				long j;

				for (j = 0; j < permutation->alternatives.count; j++)
				{
					struct model_variant_alternative_halo2 const *alternative = TAG_BLOCK_HALO2_GET(
						&permutation->alternatives, j, struct model_variant_alternative_halo2);

					if (alternative->damage_state == damage_state && alternative->state_flags == state_flags)
						break;
				}
				if (j == permutation->alternatives.count)
					continue;
				{
					struct model_variant_alternative_halo2 const *alternative = TAG_BLOCK_HALO2_GET(
						&permutation->alternatives, j, struct model_variant_alternative_halo2);

					choice_permutation_index = alternative->permutation_index;
					effect_tag_index = alternative->effect_tag_index;
					effect_marker_name = alternative->effect_marker_name;
				}
			}
			if (*count < maximum_count)
			{
				choices[*count].permutation_index = choice_permutation_index;
				choices[*count].variant_permutation_index = i;
				choices[*count].damage_state = choice_damage_state;
				choices[*count].state_flags = choice_state_flags;
				choices[*count].effect_tag_index = effect_tag_index;
				choices[*count].effect_marker_name = effect_marker_name;
				choices[*count].weight = permutation->weight;
				(*count)++;
			}
		}
		if (*count == 0 && state_flags)
		{
			passes++;
			state_flags = OBJECT_HALO2_STATE_FLAGS_CLEAR;
		}
	}
	while (passes);
}

/* K render_model_choose_permutations (@retail 0x16d280): each region's
look for a new object, by weight from what the variant offers, else from
the model's permutations that allow the random draw (equal weights), else
the first; the regions in hidden_region_mask show nothing */
static void model_halo2_choose_permutations(
	long model_index,
	long variant_index,
	signed char *permutation_indices,
	struct object_halo2_region_choice *region_choices,
	unsigned long hidden_region_mask)
{
	struct model_definition_halo2 const *model = model_halo2_get(model_index);
	struct model_variant_halo2 const *variant = NULL;
	long region_index;

	if (!model)
		return;
	for (region_index = 0; region_index < model->regions.count; region_index++)
	{
		permutation_indices[region_index] = NONE;
		object_halo2_region_choice_clear(&region_choices[region_index]);
	}
	if (variant_index != NONE)
		variant = TAG_BLOCK_HALO2_GET(&model->variants, variant_index, struct model_variant_halo2);
	for (region_index = 0; region_index < model->regions.count; region_index++)
	{
		struct model_region_halo2 const *region = TAG_BLOCK_HALO2_GET(&model->regions, region_index, struct model_region_halo2);
		struct model_halo2_permutation_choice choices[MODEL_HALO2_PERMUTATION_CHOICE_LIMIT];
		long count = 0, choice_index;

		/* the variant's choices first */
		if (variant && region_index < MODEL_HALO2_REGION_LIMIT && variant->region_indices[region_index] != NONE)
		{
			struct model_variant_region_halo2 const *variant_region = TAG_BLOCK_HALO2_GET(&variant->regions,
				variant->region_indices[region_index], struct model_variant_region_halo2);

			if (variant_region)
			{
				model_halo2_variant_region_get_choices(variant_region, NONE, OBJECT_HALO2_DEFAULT_DAMAGE_STATE,
					OBJECT_HALO2_STATE_FLAGS_CLEAR, TRUE, MODEL_HALO2_PERMUTATION_CHOICE_LIMIT, &count, choices);
			}
		}
		/* without them, every permutation that allows the draw, weighted
		the same (K keeps the first 32, as here) */
		if (count == 0 && region)
		{
			long permutation_index;

			for (permutation_index = 0; permutation_index < region->permutations.count; permutation_index++)
			{
				struct model_permutation_halo2 const *permutation = TAG_BLOCK_HALO2_GET(&region->permutations,
					permutation_index, struct model_permutation_halo2);

				if (permutation && !(permutation->flags & MODEL_HALO2_PERMUTATION_NOT_RANDOM) &&
					count < MODEL_HALO2_PERMUTATION_CHOICE_LIMIT)
				{
					choices[count].permutation_index = permutation_index;
					choices[count].variant_permutation_index = NONE;
					choices[count].damage_state = OBJECT_HALO2_DEFAULT_DAMAGE_STATE;
					choices[count].state_flags = OBJECT_HALO2_STATE_FLAGS_CLEAR;
					choices[count].effect_tag_index = NONE;
					choices[count].effect_marker_name = 0;
					choices[count].weight = 1.0f;
					count++;
				}
			}
			if (count == 0 && region->permutations.count > 0)
			{
				choices[0].permutation_index = 0;
				choices[0].variant_permutation_index = NONE;
				choices[0].damage_state = OBJECT_HALO2_DEFAULT_DAMAGE_STATE;
				choices[0].state_flags = OBJECT_HALO2_STATE_FLAGS_CLEAR;
				choices[0].effect_tag_index = NONE;
				choices[0].effect_marker_name = 0;
				choices[0].weight = 1.0f;
				count = 1;
			}
		}
		/* a hidden region keeps NONE (and draws nothing) */
		if (hidden_region_mask & (1UL << region_index))
			continue;
		choice_index = model_halo2_pick_weighted(count, choices);
		if (choice_index != NONE)
		{
			permutation_indices[region_index] = (signed char)choices[choice_index].permutation_index;
			region_choices[region_index].variant_permutation_index = (signed char)choices[choice_index].variant_permutation_index;
			region_choices[region_index].state_flags = (unsigned char)choices[choice_index].state_flags;
			region_choices[region_index].damage_state = (unsigned char)choices[choice_index].damage_state;
		}
	}
}

/* ---------- public code */

long model_halo2_find_variant(
	long model_index,
	long name)
{
	struct model_definition_halo2 const *model = model_halo2_get(model_index);
	long i;

	if (!model)
		return NONE;
	if (name == 0)
		return model->variants.count > 0 ? 0 : NONE;
	for (i = 0; i < model->variants.count; i++)
	{
		struct model_variant_halo2 const *variant = TAG_BLOCK_HALO2_GET(&model->variants, i, struct model_variant_halo2);

		if (variant && variant->name == name)
			return i;
	}
	return NONE;
}

void object_halo2_set_variant(
	long object_index,
	long name)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);

	if (!name)
		name = definition->default_model_variant;
	object->variant_index = (signed char)model_halo2_find_variant(definition->model.index, name);
}

void object_halo2_choose_permutations(
	long object_index,
	unsigned long hidden_region_mask)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
	signed char *current, *saved;
	struct object_halo2_region_choice *choices;
	long count = object_halo2_region_arrays(object, &current, &saved, &choices);

	if (definition->model.index != NONE)
	{
		model_halo2_choose_permutations(definition->model.index, object->variant_index, current, choices,
			hidden_region_mask);
	}
	else
	{
		long i;

		for (i = 0; i < count; i++)
		{
			current[i] = 0;
			choices[i].variant_permutation_index = NONE;
			choices[i].damage_state = OBJECT_HALO2_DEFAULT_DAMAGE_STATE;
			choices[i].state_flags = OBJECT_HALO2_STATE_FLAGS_CLEAR;
		}
	}
	memcpy(saved, current, (size_t)count);
	/* (K object_update_effect_locations and physlib_object_on_permutation_change
	follow: no region effects yet, and no physics component at creation) */
}

signed char const *object_halo2_region_permutations(
	long object_index,
	long *count)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	signed char *current, *saved;
	struct object_halo2_region_choice *choices;

	*count = 0;
	if (!object)
		return NULL;
	*count = object_halo2_region_arrays(object, &current, &saved, &choices);
	return current;
}

/* The children are made with the parent as the creator and its owner
(K object_placement_set_defaults @retail 0xb7930 with the parent, and the
parent's owner fields), at the parent's place in the world, then moved onto
the parent's marker and linked to its node. Even a failed link marks the
child as the variant's. (Our placement has one team for both K's: the
creator unit's, which K gives a new unit, and the owner's; here the child
takes the parent's owner team, as NONE as the unit's team on the maps'
vehicles. K's creator copy of the carried-by-platform flag comes with the
platforms) */
void object_halo2_create_variant_objects(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition;
	struct model_definition_halo2 const *model;
	struct model_variant_halo2 const *variant;
	long i;

	if (!object || object->variant_index == NONE)
		return;
	definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
	model = model_halo2_get(definition->model.index);
	variant = model ? TAG_BLOCK_HALO2_GET(&model->variants, object->variant_index, struct model_variant_halo2) : NULL;
	if (!variant)
		return;
	for (i = 0; i < variant->children.count; i++)
	{
		struct model_variant_child_halo2 const *attachment = TAG_BLOCK_HALO2_GET(&variant->children, i,
			struct model_variant_child_halo2);
		struct object_halo2_placement creation;
		long child;

		if (!attachment || attachment->child_tag_index == NONE)
			continue;
		object = object_halo2_get(object_index);
		object_halo2_placement_set_defaults(&creation, attachment->child_tag_index);
		creation.owner_object_index = object->owner_object_index;
		creation.owner_player_index = object->credited_player_index;
		creation.owner_team = object->owner_team;
		object_halo2_world_position(object_index, &creation.position);
		child = object_halo2_new(&creation);
		if (child != NONE)
		{
			object_halo2_attach_by_markers(object_index, attachment->parent_marker_name, child,
				attachment->child_marker_name);
			object_halo2_get(child)->object_flags |= 1UL << _object_halo2_variant_child_bit;
		}
	}
}

/* for the headless log: each object with a variant, its variant and its
regions' looks; each variant child, the parent's node it hangs from (that
node's matrix) and its place and axes on it */
void object_variants_halo2_describe(
	char const *when,
	void (*print)(char const *format, ...))
{
	long index;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2 const *object = object_halo2_get(index);
		signed char const *permutations;
		char looks[3 * MODEL_HALO2_REGION_LIMIT + 1];
		long count, i, used = 0;

		if (!object || object->variant_index == NONE)
			continue;
		permutations = object_halo2_region_permutations(index, &count);
		looks[0] = 0;
		for (i = 0; i < count && i < MODEL_HALO2_REGION_LIMIT; i++)
			used += snprintf(looks + used, sizeof(looks) - (size_t)used, "%s%d", i ? "," : "", permutations[i]);
		print("halo2 engine: %s: variant: object %08lx %s variant %d looks %s",
			when, (unsigned long)index, cache_files_halo2_tag_name(object->definition_index), object->variant_index, looks);
		if (((object->object_flags >> _object_halo2_variant_child_bit) & 1) && object->parent_index != NONE)
		{
			real_matrix4x3 const *matrices;
			real_matrix4x3 const *node = NULL;
			long node_count = 0;

			matrices = object_halo2_node_matrices_get(object->parent_index, &node_count);
			if (matrices && object->attached_node_index >= 0 && object->attached_node_index < node_count)
				node = &matrices[object->attached_node_index];
			print("halo2 engine: %s: variant child: %08lx of %08lx node %d at %a %a %a forward %a %a %a up %a %a %a "
				"node matrix %a %a %a %a %a %a %a %a %a %a %a %a %a",
				when, (unsigned long)index, (unsigned long)object->parent_index, object->attached_node_index,
				object->position.x, object->position.y, object->position.z,
				object->forward.i, object->forward.j, object->forward.k, object->up.i, object->up.j, object->up.k,
				node ? node->scale : 0.0f,
				node ? node->n[0][0] : 0.0f, node ? node->n[0][1] : 0.0f, node ? node->n[0][2] : 0.0f,
				node ? node->n[1][0] : 0.0f, node ? node->n[1][1] : 0.0f, node ? node->n[1][2] : 0.0f,
				node ? node->n[2][0] : 0.0f, node ? node->n[2][1] : 0.0f, node ? node->n[2][2] : 0.0f,
				node ? node->n[3][0] : 0.0f, node ? node->n[3][1] : 0.0f, node ? node->n[3][2] : 0.0f);
		}
	}
}

#endif
