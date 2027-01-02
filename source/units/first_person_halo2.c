/*
FIRST_PERSON_HALO2.C

Halo 2's first-person arms and weapons (first_person_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/cameras/first_person_users.cpp,
first_person_user_unit.cpp, unit_cameras.cpp;
K/src/animation/animation_graph_lookups.cpp, animation_state.cpp;
K/src/base/math/vector_angle_and_perpendicular.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "cseries.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "units/first_person_halo2.h"
#include "units/units_halo2.h"
#include "game/players_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "animations/animation_state_halo2.h"
#include "animations/animation_graph_halo2.h"
#include "animations/animation_codecs_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/render/render_definitions_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

#define FIRST_PERSON_HALO2_RENDER_MODEL_GROUP_TAG 0x6D6F6465UL /* 'mode' */
/* K s_first_person_weapon_definition::first_person_offset, past the
shared weapon tag (sizeof(s_weapon_definition)) */
#define FIRST_PERSON_HALO2_WEAPON_OFFSET 0x308
/* K s_first_person_representation (0xbc): the arms and body models */
#define FIRST_PERSON_HALO2_REPRESENTATION_SIZE 0xBC
#define FIRST_PERSON_HALO2_REPRESENTATION_ARMS_OFFSET 0x4
#define FIRST_PERSON_HALO2_REPRESENTATION_BODY_OFFSET 0xC
/* K s_render_model_tag_view::body_visibility_threshold and
node_compatibility_key (render_model_tag.h) */
#define FIRST_PERSON_HALO2_MODEL_BODY_THRESHOLD_OFFSET 0xAC

enum
{
	/* K e_first_person_representation (first_person_users.h) */
	_first_person_halo2_campaign_standard_hud = 0,
	_first_person_halo2_campaign_alternate_hud = 1,
	_first_person_halo2_multiplayer_standard_hud = 2,
	_first_person_halo2_multiplayer_alternate_hud = 3,
	/* K first_person_storage.h's weapon flags */
	_first_person_halo2_weapon_active_bit = 0,
	_first_person_halo2_weapon_has_node_map_bit,
	_first_person_halo2_weapon_has_arms_node_map_bit,
	/* K k_weapon_animation_flags: 0x80 | tries the default set */
	FIRST_PERSON_HALO2_WEAPON_ANIMATION_FLAGS = 0x80 | ANIMATION_SET_HALO2_TRIES_DEFAULT_SET_FLAG,
	/* K k_offhand_arm_node */
	FIRST_PERSON_HALO2_OFFHAND_ARM_NODE = 0x20,
	/* K k_first_person_arms_model_count */
	FIRST_PERSON_HALO2_ARMS_MODEL_COUNT = 1,
};

/* K g_camera_default_fov (globals.cpp): 70 degrees */
#define FIRST_PERSON_HALO2_DEFAULT_FIELD_OF_VIEW 1.2217305f
/* K g_first_person_camera_minimum_fov, g_camera_first_person_fov_limit */
#define FIRST_PERSON_HALO2_MINIMUM_FIELD_OF_VIEW 0.017453292f
#define FIRST_PERSON_HALO2_MAXIMUM_FIELD_OF_VIEW 1.9198621f

/* ---------- structures */

/* K s_first_person_weapon (without the overlays, sounds and the saved
pose: not yet) */
struct first_person_halo2_weapon
{
	unsigned long flags;
	long weapon_index;
	struct animation_state_halo2 animation;
	long weapon_node_count;
	long arms_node_count;
	long weapon_node_map[FIRST_PERSON_HALO2_NODE_LIMIT];
	long arms_node_map[FIRST_PERSON_HALO2_NODE_LIMIT];
	long orientation_count;
	long node_count;
	real_matrix4x3 nodes[FIRST_PERSON_HALO2_NODE_LIMIT];
};

/* K s_first_person_user */
struct first_person_halo2_user
{
	long unit_index;
	long representation_index;
	struct first_person_halo2_weapon weapons[FIRST_PERSON_HALO2_WEAPON_LIMIT];
	long adjustment_node_index;
	boolean has_adjustment;
	real_matrix4x3 adjustment;
};

static struct
{
	boolean enabled;
	boolean reset;
	struct first_person_halo2_user users[FIRST_PERSON_HALO2_USER_LIMIT];
	struct animation_orientation_halo2 orientations[FIRST_PERSON_HALO2_NODE_LIMIT];
} first_person_halo2_globals;

/* ---------- private code */

#define FIRST_PERSON_HALO2_TEST(flags, bit) ((((flags) >> (bit)) & 1) != 0)
#define FIRST_PERSON_HALO2_SET(flags, bit, value) ((value) ? ((flags) |= 1UL << (bit)) : ((flags) &= ~(1UL << (bit))))

static boolean first_person_halo2_multiplayer(
	void)
{
	struct main_halo2_current_game *game = main_halo2_current_game();

	return game && game->options.game_mode == _main_halo2_game_mode_multiplayer;
}

/* K first_person_representation_for_game (@retail 0x16896f) */
static long first_person_halo2_representation_for_game(
	long representation_index)
{
	if (first_person_halo2_multiplayer())
	{
		if (representation_index == _first_person_halo2_campaign_standard_hud)
			representation_index = _first_person_halo2_multiplayer_standard_hud;
		if (representation_index == _first_person_halo2_campaign_alternate_hud)
			representation_index = _first_person_halo2_multiplayer_alternate_hud;
	}
	return representation_index;
}

/* K first_person_representation_to_weapon_animation_index (@retail 0x16898b) */
static long first_person_halo2_weapon_animation_index(
	long representation_index)
{
	if (first_person_halo2_multiplayer())
	{
		if (representation_index == _first_person_halo2_multiplayer_standard_hud)
			representation_index = _first_person_halo2_campaign_standard_hud;
		if (representation_index == _first_person_halo2_multiplayer_alternate_hud)
			representation_index = _first_person_halo2_campaign_alternate_hud;
	}
	return representation_index;
}

/* the globals' representation's arms (or body) render model, NONE */
static long first_person_halo2_representation_model(
	long representation_index,
	long offset)
{
	struct globals_halo2 *globals = globals_halo2_get();
	unsigned char const *representation;

	if (!globals || representation_index < 0 || representation_index >= globals->player_representations.count)
		return NONE;
	representation = tag_block_halo2_element(&globals->player_representations, representation_index,
		FIRST_PERSON_HALO2_REPRESENTATION_SIZE);
	return representation ? *(long const *)(representation + offset) : NONE;
}

/* the weapon's model and graph for a representation (K
s_weapon_player_animation), NULL without */
static struct weapon_player_animation_halo2 const *first_person_halo2_player_animation(
	long weapon_index,
	long representation_index)
{
	struct object_halo2 const *object = object_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition =
		object ? tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, object->definition_index) : NULL;
	long index = first_person_halo2_weapon_animation_index(representation_index);

	if (!definition || index < 0 || index >= definition->player_animations.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&definition->player_animations, index, struct weapon_player_animation_halo2);
}

static real_point3d const *first_person_halo2_weapon_offset(
	long weapon_index)
{
	struct object_halo2 const *object = object_halo2_get(weapon_index);
	unsigned char const *definition = object ? tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, object->definition_index) : NULL;

	return definition ? (real_point3d const *)(definition + FIRST_PERSON_HALO2_WEAPON_OFFSET) : NULL;
}

/* K unit_inventory_weapon_index (unit_weapon_queries.cpp): the weapon in
the unit's slot, NONE */
static long first_person_halo2_unit_slot_weapon(
	long unit_index,
	long equipped_slot_index)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long slot;

	if (!unit)
		return NONE;
	slot = equipped_slot_index == 0 ? unit->primary_weapon_slot : unit->secondary_weapon_slot;
	if (slot < 0 || slot >= UNIT_HALO2_WEAPON_SLOT_COUNT)
		return NONE;
	return unit->weapon_object_indices[slot];
}

/* K unit_is_dual_wielding (unit_dual_wielding.cpp): both hands hold a slot */
static boolean first_person_halo2_dual_wielding(
	long unit_index)
{
	struct unit_halo2 const *unit = unit_index != NONE ? unit_halo2_get(unit_index) : NULL;

	return unit && unit->primary_weapon_slot != NONE && unit->secondary_weapon_slot != NONE;
}

/* K first_person_weapon_class_name (@retail 0x166561) */
static long first_person_halo2_weapon_class(
	struct first_person_halo2_user const *user)
{
	return first_person_halo2_dual_wielding(user->unit_index) ? string_id_halo2_resolve(_halo2_animation_dual_weapon_class) :
		string_id_halo2_resolve(_halo2_string_id_any);
}

/* K animation_graph_map_model_nodes (@retail 0x1dd4c0): each model node's
graph node of the same name; TRUE if all have one */
static boolean first_person_halo2_node_map_build(
	long graph_tag_index,
	long render_model_index,
	long *node_count,
	long *node_map)
{
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(graph_tag_index);
	struct render_model_tag_halo2 const *model = render_model_index != NONE ?
		tag_get(FIRST_PERSON_HALO2_RENDER_MODEL_GROUP_TAG, render_model_index) : NULL;
	boolean result = TRUE;
	long model_node_index;

	*node_count = 0;
	if (!graph || !model)
		return FALSE;
	*node_count = model->nodes.count;
	for (model_node_index = 0; model_node_index < model->nodes.count; model_node_index++)
	{
		struct render_model_node_halo2 const *node =
			TAG_BLOCK_HALO2_GET(&model->nodes, model_node_index, struct render_model_node_halo2);
		long node_index = NONE;
		long graph_node_index;

		for (graph_node_index = 0; node && graph_node_index < graph->nodes.count; graph_node_index++)
		{
			struct animation_graph_node_halo2 const *graph_node =
				TAG_BLOCK_HALO2_GET(&graph->nodes, graph_node_index, struct animation_graph_node_halo2);

			if (graph_node && graph_node->name == node->name)
			{
				node_index = graph_node_index;
				break;
			}
		}
		/* (ours: past K's 64 slots a node stays unmapped) */
		if (model_node_index < FIRST_PERSON_HALO2_NODE_LIMIT)
			node_map[model_node_index] = node_index;
		if (node_index == NONE)
			result = FALSE;
	}
	return result;
}

/* K s_animation_state::node_find (@retail 0x1cbde0) */
static long first_person_halo2_node_find(
	long graph_tag_index,
	long name)
{
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(graph_tag_index);
	long i;

	for (i = 0; graph && i < graph->nodes.count; i++)
	{
		struct animation_graph_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&graph->nodes, i, struct animation_graph_node_halo2);

		if (node && node->name == name)
			return i;
	}
	return NONE;
}

/* K first_person_weapon_set_active (@retail 0x168311) */
static void first_person_halo2_weapon_set_active(
	struct first_person_halo2_weapon *weapon,
	boolean active)
{
	FIRST_PERSON_HALO2_SET(weapon->flags, _first_person_halo2_weapon_active_bit, active);
}

/* K first_person_weapon_set_animation (@retail 0x166992), for the idle
(the blends and their sounds: not yet) */
static void first_person_halo2_weapon_set_animation(
	struct first_person_halo2_user *user,
	struct first_person_halo2_weapon *weapon,
	long animation_name)
{
	if (user->unit_index == NONE || weapon->weapon_index == NONE)
		return;
	animation_state_halo2_animation_set(&weapon->animation, string_id_halo2_resolve(_halo2_string_id_current),
		first_person_halo2_weapon_class(user), string_id_halo2_resolve(_halo2_string_id_default), animation_name,
		FIRST_PERSON_HALO2_WEAPON_ANIMATION_FLAGS, ANIMATION_CHANNEL_HALO2_USUAL_FLAGS);
}

/* K first_person_weapon_rebuild (@retail 0x167e86): the slot's weapon,
graph and node maps again from the unit's hand */
static void first_person_halo2_weapon_rebuild(
	struct first_person_halo2_user *user,
	long equipped_slot_index)
{
	struct first_person_halo2_weapon *weapon = &user->weapons[equipped_slot_index];
	boolean active = FIRST_PERSON_HALO2_TEST(weapon->flags, _first_person_halo2_weapon_active_bit);
	long arms_render_model_index = first_person_halo2_representation_model(user->representation_index,
		FIRST_PERSON_HALO2_REPRESENTATION_ARMS_OFFSET);
	long weapon_index;
	struct weapon_player_animation_halo2 const *player_animation;

	first_person_halo2_weapon_set_active(weapon, FALSE);
	weapon->weapon_index = NONE;
	matrix4x3_identity(&user->adjustment);
	user->has_adjustment = FALSE;
	weapon->node_count = 0;
	FIRST_PERSON_HALO2_SET(weapon->flags, _first_person_halo2_weapon_has_node_map_bit, FALSE);
	FIRST_PERSON_HALO2_SET(weapon->flags, _first_person_halo2_weapon_has_arms_node_map_bit, FALSE);
	if (user->unit_index == NONE || first_person_halo2_representation_model(user->representation_index, 0) == NONE &&
		arms_render_model_index == NONE)
	{
		return;
	}
	weapon_index = first_person_halo2_unit_slot_weapon(user->unit_index, equipped_slot_index);
	player_animation = weapon_index != NONE ? first_person_halo2_player_animation(weapon_index, user->representation_index) : NULL;
	if (!player_animation || player_animation->render_model_index == NONE || player_animation->animation_graph_index == NONE)
		return;
	animation_state_halo2_reset(&weapon->animation);
	if (!animation_state_halo2_initialize(&weapon->animation, player_animation->animation_graph_index, NONE, FALSE))
		return;
	if (equipped_slot_index == 0)
	{
		/* K _first_person_adjustment_node (0xe0000e0, a graph node's name) */
		user->adjustment_node_index = first_person_halo2_node_find(player_animation->animation_graph_index,
			string_id_halo2_resolve(0xE0000E0));
	}
	/* keep only the offhand's arm nodes for the second weapon */
	if (arms_render_model_index != NONE && first_person_halo2_node_map_build(player_animation->animation_graph_index,
		arms_render_model_index, &weapon->arms_node_count, weapon->arms_node_map))
	{
		FIRST_PERSON_HALO2_SET(weapon->flags, _first_person_halo2_weapon_has_arms_node_map_bit, TRUE);
		if (equipped_slot_index != 0)
		{
			struct animation_graph_halo2 *graph = animation_graph_halo2_get(player_animation->animation_graph_index);
			long node_index;

			for (node_index = 0; node_index < weapon->arms_node_count && node_index < FIRST_PERSON_HALO2_NODE_LIMIT; node_index++)
			{
				struct animation_graph_node_halo2 const *node = weapon->arms_node_map[node_index] == NONE ? NULL :
					TAG_BLOCK_HALO2_GET(&graph->nodes, weapon->arms_node_map[node_index], struct animation_graph_node_halo2);

				if (node && !(node->flags & FIRST_PERSON_HALO2_OFFHAND_ARM_NODE))
					weapon->arms_node_map[node_index] = NONE;
			}
		}
	}
	if (first_person_halo2_node_map_build(player_animation->animation_graph_index, player_animation->render_model_index,
		&weapon->weapon_node_count, weapon->weapon_node_map))
	{
		FIRST_PERSON_HALO2_SET(weapon->flags, _first_person_halo2_weapon_has_node_map_bit, TRUE);
	}
	/* attach the weapon and start its idle */
	if (FIRST_PERSON_HALO2_TEST(weapon->flags, _first_person_halo2_weapon_has_node_map_bit) &&
		FIRST_PERSON_HALO2_TEST(weapon->flags, _first_person_halo2_weapon_has_arms_node_map_bit))
	{
		weapon->weapon_index = weapon_index;
		first_person_halo2_weapon_set_animation(user, weapon, string_id_halo2_resolve(_halo2_animation_idle));
		if (active)
			first_person_halo2_weapon_set_active(weapon, TRUE);
	}
}

/* K first_person_user_set_unit (first_person_user_unit.cpp @retail 0x1682bf) */
static void first_person_halo2_user_set_unit(
	struct first_person_halo2_user *user,
	long unit_index,
	long representation_index)
{
	long equipped_slot_index;

	if (user->unit_index == unit_index)
		return;
	for (equipped_slot_index = 0; equipped_slot_index < FIRST_PERSON_HALO2_WEAPON_LIMIT; equipped_slot_index++)
		first_person_halo2_weapon_set_active(&user->weapons[equipped_slot_index], FALSE);
	user->unit_index = unit_index;
	user->representation_index = representation_index;
	for (equipped_slot_index = 0; equipped_slot_index < FIRST_PERSON_HALO2_WEAPON_LIMIT; equipped_slot_index++)
		first_person_halo2_weapon_rebuild(user, equipped_slot_index);
}

/* K first_person_orientations_set_default: the mapped nodes' default pose */
static void first_person_halo2_orientations_set_default(
	long render_model_index,
	long const *node_map,
	struct animation_orientation_halo2 *orientations,
	long orientation_count)
{
	struct render_model_tag_halo2 const *model = tag_get(FIRST_PERSON_HALO2_RENDER_MODEL_GROUP_TAG, render_model_index);
	long node_index;

	for (node_index = 0; model && node_index < model->nodes.count && node_index < FIRST_PERSON_HALO2_NODE_LIMIT; node_index++)
	{
		struct render_model_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&model->nodes, node_index, struct render_model_node_halo2);
		long graph_node_index = node_map[node_index];

		if (node && graph_node_index != NONE && graph_node_index < orientation_count)
		{
			orientations[graph_node_index].rotation.i = node->default_rotation[0];
			orientations[graph_node_index].rotation.j = node->default_rotation[1];
			orientations[graph_node_index].rotation.k = node->default_rotation[2];
			orientations[graph_node_index].rotation.w = node->default_rotation[3];
			orientations[graph_node_index].position.x = node->default_translation[0];
			orientations[graph_node_index].position.y = node->default_translation[1];
			orientations[graph_node_index].position.z = node->default_translation[2];
			orientations[graph_node_index].scale = 1.0f;
		}
	}
}

/* K animation_graph_build_node_matrices (@retail 0x1dd1c0): the graph's
node matrices below root, breadth first over siblings and children */
static void first_person_halo2_build_node_matrices(
	struct animation_graph_halo2 *graph,
	real_matrix4x3 *matrices,
	struct animation_orientation_halo2 const *orientations,
	real_matrix4x3 const *root,
	long node_count)
{
	long node_indices[FIRST_PERSON_HALO2_NODE_LIMIT * 2];
	long queued_count = 1;
	long next_node = 0;

	if (node_count <= 0)
		return;
	node_indices[0] = 0;
	do
	{
		long node_index = node_indices[next_node++];
		struct animation_graph_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&graph->nodes, node_index, struct animation_graph_node_halo2);
		real_matrix4x3 local;
		real rotation[4];

		if (!node || node_index >= node_count)
			continue;
		rotation[0] = orientations[node_index].rotation.i;
		rotation[1] = orientations[node_index].rotation.j;
		rotation[2] = orientations[node_index].rotation.k;
		rotation[3] = orientations[node_index].rotation.w;
		object_halo2_matrix_from_orientation(&local, rotation, &orientations[node_index].position, orientations[node_index].scale);
		matrix4x3_multiply(node_index == 0 || node->parent_index < 0 ? root : &matrices[node->parent_index], &local,
			&matrices[node_index]);
		if (node->next_sibling_index != NONE && queued_count < NUMBEROF(node_indices))
			node_indices[queued_count++] = node->next_sibling_index;
		if (node->first_child_index != NONE && queued_count < NUMBEROF(node_indices))
			node_indices[queued_count++] = node->first_child_index;
	}
	while (next_node != queued_count);
}

/* K first_person_weapon_compute_nodes (@retail 0x16760c): the slot's
view-relative node matrices from its graph's pose (the base clip over the
models' default pose; the overlays: not yet) */
static void first_person_halo2_weapon_compute_nodes(
	struct first_person_halo2_user *user,
	long equipped_slot_index)
{
	struct first_person_halo2_weapon *weapon = &user->weapons[equipped_slot_index];
	struct weapon_player_animation_halo2 const *player_animation;
	struct animation_graph_halo2 *graph;
	real_point3d const *offset;
	real_matrix4x3 root;
	long arms_render_model_index;
	long node_index;

	if (weapon->weapon_index == NONE)
		return;
	player_animation = first_person_halo2_player_animation(weapon->weapon_index, user->representation_index);
	arms_render_model_index = first_person_halo2_representation_model(user->representation_index,
		FIRST_PERSON_HALO2_REPRESENTATION_ARMS_OFFSET);
	graph = animation_graph_halo2_get(weapon->animation.graph_tag_index);
	offset = first_person_halo2_weapon_offset(weapon->weapon_index);
	if (!player_animation || !graph || !offset)
		return;
	weapon->orientation_count = graph->nodes.count;
	if (weapon->orientation_count > FIRST_PERSON_HALO2_NODE_LIMIT)
		weapon->orientation_count = FIRST_PERSON_HALO2_NODE_LIMIT;
	for (node_index = 0; node_index < weapon->orientation_count; node_index++)
	{
		memset(&first_person_halo2_globals.orientations[node_index], 0, sizeof(first_person_halo2_globals.orientations[0]));
		first_person_halo2_globals.orientations[node_index].rotation.w = 1.0f;
		first_person_halo2_globals.orientations[node_index].scale = 1.0f;
	}
	first_person_halo2_orientations_set_default(player_animation->render_model_index, weapon->weapon_node_map,
		first_person_halo2_globals.orientations, weapon->orientation_count);
	if (arms_render_model_index != NONE)
		first_person_halo2_orientations_set_default(arms_render_model_index, weapon->arms_node_map,
			first_person_halo2_globals.orientations, weapon->orientation_count);
	if (animation_channel_halo2_valid(&weapon->animation.channels[0]))
		animation_state_halo2_sample(&weapon->animation, 1.0f, NULL, weapon->orientation_count,
			first_person_halo2_globals.orientations);
	/* the root pose relative to the weapon's first-person offset */
	matrix4x3_identity(&root);
	root.position = *offset;
	weapon->node_count = weapon->orientation_count;
	first_person_halo2_build_node_matrices(graph, weapon->nodes, first_person_halo2_globals.orientations, &root,
		weapon->orientation_count);
	/* only the primary weapon can shift the whole view */
	if (equipped_slot_index == 0)
	{
		user->has_adjustment = user->adjustment_node_index != NONE && user->adjustment_node_index < weapon->node_count;
		if (user->has_adjustment)
		{
			user->adjustment = weapon->nodes[user->adjustment_node_index];
			user->adjustment.position.x -= offset->x;
			user->adjustment.position.y -= offset->y;
			user->adjustment.position.z -= offset->z;
		}
	}
}

/* K first_person_user_animate_weapons (@retail 0x166d75), the base clip:
a slot is active with a first-person view (ours: while enabled) and an
animation; the clip advances, an idle or a shot that ends starts the idle
again (K first_person_weapon_animation_finished @retail 0x16674e), and an
active slot builds its pose */
static void first_person_halo2_user_animate_weapons(
	struct first_person_halo2_user *user)
{
	long equipped_slot_index;

	for (equipped_slot_index = 0; equipped_slot_index < FIRST_PERSON_HALO2_WEAPON_LIMIT; equipped_slot_index++)
	{
		struct first_person_halo2_weapon *weapon = &user->weapons[equipped_slot_index];

		first_person_halo2_weapon_set_active(weapon, user->unit_index != NONE && weapon->weapon_index != NONE &&
			animation_channel_halo2_valid(&weapon->animation.channels[0]));
		if (weapon->weapon_index == NONE)
			continue;
		if (animation_state_halo2_update(&weapon->animation, 0, NULL, NULL))
		{
			unsigned long status = weapon->animation.channels[0].status_flags;

			if ((status & ANIMATION_CHANNEL_HALO2_IS_ENDING_FLAG) || (status & ANIMATION_CHANNEL_HALO2_HAS_ENDED_FLAG))
			{
				long set = string_id_halo2_to_kirk(weapon->animation.current.set);

				if (set == _halo2_animation_idle || set == _halo2_animation_draw || set == _halo2_animation_fire_0 ||
					set == _halo2_animation_fire_1 || set == _halo2_animation_melee)
				{
					first_person_halo2_weapon_set_animation(user, weapon, string_id_halo2_resolve(_halo2_animation_idle));
				}
			}
		}
		animation_state_halo2_blend_counters_update(&weapon->animation);
		if (FIRST_PERSON_HALO2_TEST(weapon->flags, _first_person_halo2_weapon_active_bit))
			first_person_halo2_weapon_compute_nodes(user, equipped_slot_index);
	}
}

/* K first_person_model_build (@retail 0x165e9f) with
first_person_nodes_remap (@retail 0x168395): the graph's nodes in the
model's order, placed by base */
static void first_person_halo2_model_build(
	long render_model_index,
	long node_count,
	real_matrix4x3 const *nodes,
	long object_index,
	long render_flags,
	real_matrix4x3 const *base,
	long const *node_map,
	struct first_person_halo2_model *model)
{
	long node_index;

	model->object_index = object_index;
	model->render_model_index = render_model_index;
	model->render_flags = render_flags;
	if (node_map)
	{
		struct render_model_tag_halo2 const *render_model = tag_get(FIRST_PERSON_HALO2_RENDER_MODEL_GROUP_TAG, render_model_index);
		long count = render_model ? render_model->nodes.count : 0;

		if (count > FIRST_PERSON_HALO2_NODE_LIMIT)
			count = FIRST_PERSON_HALO2_NODE_LIMIT;
		for (node_index = 0; node_index < count; node_index++)
		{
			long graph_node_index = node_map[node_index];

			if (graph_node_index == NONE)
				continue;
			if (base)
				matrix4x3_multiply(base, &nodes[graph_node_index], &model->nodes[node_index]);
			else
				model->nodes[node_index] = nodes[graph_node_index];
		}
	}
	else
	{
		if ((unsigned long)node_count > FIRST_PERSON_HALO2_NODE_LIMIT)
			node_count = FIRST_PERSON_HALO2_NODE_LIMIT;
		for (node_index = 0; node_index < node_count; node_index++)
		{
			if (base)
				matrix4x3_multiply(base, &nodes[node_index], &model->nodes[node_index]);
			else
				model->nodes[node_index] = nodes[node_index];
		}
	}
}

/* K vector3f_get_up_for_forward (vector_angle_and_perpendicular.cpp
@retail 0x11d090): the perpendicular nearest world up */
static void first_person_halo2_up_for_forward(
	real const forward[3],
	real up[3])
{
	real right[3];
	real length;

	right[0] = forward[1];
	right[1] = 0.0f - forward[0];
	right[2] = 0.0f;
	length = (real)sqrt(right[1] * right[1] + right[0] * right[0] + right[2] * right[2]);
	if (!(0.0001f > fabs(length)))
	{
		right[0] *= 1.0f / length;
		right[1] *= 1.0f / length;
		right[2] *= 1.0f / length;
	}
	else
	{
		right[0] = 1.0f;
		right[1] = 0.0f;
		right[2] = 0.0f;
	}
	up[2] = right[0] * forward[1] - forward[0] * right[1];
	up[1] = forward[0] * right[2] - forward[2] * right[0];
	up[0] = forward[2] * right[1] - right[2] * forward[1];
}

/* ---------- public code */

void first_person_halo2_enable(
	boolean enabled)
{
	first_person_halo2_globals.enabled = enabled;
}

boolean first_person_halo2_enabled(
	void)
{
	return first_person_halo2_globals.enabled;
}

void first_person_halo2_reset_all(
	void)
{
	long user_index, equipped_slot_index;

	memset(first_person_halo2_globals.users, 0, sizeof(first_person_halo2_globals.users));
	for (user_index = 0; user_index < FIRST_PERSON_HALO2_USER_LIMIT; user_index++)
	{
		struct first_person_halo2_user *user = &first_person_halo2_globals.users[user_index];

		user->unit_index = NONE;
		user->representation_index = NONE;
		user->adjustment_node_index = NONE;
		matrix4x3_identity(&user->adjustment);
		for (equipped_slot_index = 0; equipped_slot_index < FIRST_PERSON_HALO2_WEAPON_LIMIT; equipped_slot_index++)
		{
			user->weapons[equipped_slot_index].weapon_index = NONE;
			animation_state_halo2_reset(&user->weapons[equipped_slot_index].animation);
		}
	}
	first_person_halo2_globals.reset = TRUE;
}

void first_person_halo2_weapon_state(
	long weapon_index,
	long state)
{
	long user_index, equipped_slot_index;
	long animation_name;

	if (!first_person_halo2_globals.enabled || weapon_index == NONE)
		return;
	/* K first_person_weapon_state_animation (@retail 0x1665c2) */
	switch (state)
	{
	case _first_person_halo2_state_idle: animation_name = _halo2_animation_idle; break;
	case _first_person_halo2_state_fire_0: animation_name = _halo2_animation_fire_0; break;
	case _first_person_halo2_state_fire_1: animation_name = _halo2_animation_fire_1; break;
	default: return;
	}
	/* K first_person_find_user_of_weapon: the user whose slot holds it */
	for (user_index = 0; user_index < FIRST_PERSON_HALO2_USER_LIMIT; user_index++)
	{
		struct first_person_halo2_user *user = &first_person_halo2_globals.users[user_index];

		for (equipped_slot_index = 0; equipped_slot_index < FIRST_PERSON_HALO2_WEAPON_LIMIT; equipped_slot_index++)
		{
			if (user->weapons[equipped_slot_index].weapon_index == weapon_index)
			{
				first_person_halo2_weapon_set_animation(user, &user->weapons[equipped_slot_index],
					string_id_halo2_resolve(animation_name));
				return;
			}
		}
	}
}

long first_person_halo2_user_unit(
	long user_index)
{
	struct players_halo2_globals *players = players_halo2_globals();
	struct player_halo2 const *player;

	if (!players || user_index < 0 || user_index >= PLAYERS_HALO2_LOCAL_LIMIT || players->players_by_user[user_index] == NONE)
		return NONE;
	player = player_halo2_get(players->players_by_user[user_index]);
	return player ? player->unit_index : NONE;
}

void first_person_halo2_tick_all(
	void)
{
	struct players_halo2_globals *players = players_halo2_globals();
	long user_index;

	if (!first_person_halo2_globals.enabled || !players)
		return;
	if (!first_person_halo2_globals.reset)
		first_person_halo2_reset_all();
	for (user_index = 0; user_index < FIRST_PERSON_HALO2_USER_LIMIT && user_index < PLAYERS_HALO2_LOCAL_LIMIT; user_index++)
	{
		long player_index = players->players_by_user[user_index];
		struct first_person_halo2_user *user = &first_person_halo2_globals.users[user_index];
		struct player_halo2 const *player = player_index != NONE ? player_halo2_get(player_index) : NULL;
		long equipped_slot_index;
		long representation_index;

		if (!player)
			continue;
		representation_index = first_person_halo2_representation_for_game(player->settings.appearance.model);
		if (user->unit_index != player->unit_index || user->representation_index != representation_index)
			first_person_halo2_user_set_unit(user, player->unit_index, representation_index);
		if (user->unit_index == NONE)
			continue;
		for (equipped_slot_index = 0; equipped_slot_index < FIRST_PERSON_HALO2_WEAPON_LIMIT; equipped_slot_index++)
		{
			if (user->weapons[equipped_slot_index].weapon_index !=
				first_person_halo2_unit_slot_weapon(user->unit_index, equipped_slot_index))
			{
				first_person_halo2_weapon_rebuild(user, equipped_slot_index);
			}
		}
		first_person_halo2_user_animate_weapons(user);
	}
}

boolean first_person_halo2_view(
	long user_index,
	real position[3],
	real forward[3],
	real up[3],
	real *field_of_view)
{
	struct player_control_halo2_globals *control = player_control_halo2_globals();
	long unit_index = first_person_halo2_user_unit(user_index);
	struct unit_halo2 const *unit = unit_index != NONE ? unit_halo2_get(unit_index) : NULL;
	struct unit_definition_halo2 const *definition;
	real_point3d eye;
	real horizontal;
	real yaw, pitch;

	if (!unit || !control)
		return FALSE;
	yaw = control->entries[user_index].facing_yaw;
	pitch = control->entries[user_index].facing_pitch;
	horizontal = (real)cos(pitch);
	forward[0] = horizontal * (real)cos(yaw);
	forward[1] = horizontal * (real)sin(yaw);
	forward[2] = (real)sin(pitch);
	first_person_halo2_up_for_forward(forward, up);
	unit_halo2_eye_position(unit_index, &eye);
	position[0] = eye.x;
	position[1] = eye.y;
	position[2] = eye.z;
	/* K player_control_zoomed_view_angle (player_control_view.cpp): the
	unit's camera_view_angle (the zoom: not yet), clamped */
	definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, unit->object.definition_index);
	*field_of_view = definition ? definition->unit.camera_view_angle : FIRST_PERSON_HALO2_DEFAULT_FIELD_OF_VIEW;
	if (*field_of_view < FIRST_PERSON_HALO2_MINIMUM_FIELD_OF_VIEW)
		*field_of_view = FIRST_PERSON_HALO2_MINIMUM_FIELD_OF_VIEW;
	if (*field_of_view > FIRST_PERSON_HALO2_MAXIMUM_FIELD_OF_VIEW)
		*field_of_view = FIRST_PERSON_HALO2_MAXIMUM_FIELD_OF_VIEW;
	return TRUE;
}

long first_person_halo2_get_models(
	long user_index,
	long unit_index,
	real const position[3],
	real const forward[3],
	real const up[3],
	long maximum_count,
	struct first_person_halo2_model *models)
{
	struct first_person_halo2_user *user;
	long arms_render_model_index, equipped_slot_index, count = 0;
	boolean active = FALSE, armed = FALSE;
	real_matrix4x3 base;
	real_point3d point;
	real_vector3d forward_vector, up_vector;

	if (!first_person_halo2_globals.enabled || user_index < 0 || user_index >= FIRST_PERSON_HALO2_USER_LIMIT)
		return 0;
	user = &first_person_halo2_globals.users[user_index];
	for (equipped_slot_index = 0; equipped_slot_index < FIRST_PERSON_HALO2_WEAPON_LIMIT; equipped_slot_index++)
	{
		active |= FIRST_PERSON_HALO2_TEST(user->weapons[equipped_slot_index].flags, _first_person_halo2_weapon_active_bit);
		armed |= user->weapons[equipped_slot_index].weapon_index != NONE;
	}
	if (!active || !armed || user->unit_index != unit_index || unit_index == NONE)
		return 0;
	arms_render_model_index = first_person_halo2_representation_model(user->representation_index,
		FIRST_PERSON_HALO2_REPRESENTATION_ARMS_OFFSET);
	/* the camera with the weapon's adjustment undone */
	point.x = position[0];
	point.y = position[1];
	point.z = position[2];
	forward_vector.i = forward[0];
	forward_vector.j = forward[1];
	forward_vector.k = forward[2];
	up_vector.i = up[0];
	up_vector.j = up[1];
	up_vector.k = up[2];
	matrix4x3_from_point_and_vectors(&base, &point, &forward_vector, &up_vector);
	if (user->has_adjustment)
	{
		real_matrix4x3 adjustment;

		matrix4x3_inverse(&user->adjustment, &adjustment);
		matrix4x3_multiply(&base, &adjustment, &base);
	}
	/* both weapons share one arms slot, counted even if it can't be built
	(ours: then its model is NONE, for the renderer to pass over) */
	count = FIRST_PERSON_HALO2_ARMS_MODEL_COUNT;
	models[0].render_model_index = NONE;
	for (equipped_slot_index = 0; equipped_slot_index < FIRST_PERSON_HALO2_WEAPON_LIMIT; equipped_slot_index++)
	{
		struct first_person_halo2_weapon *weapon = &user->weapons[equipped_slot_index];

		if (FIRST_PERSON_HALO2_TEST(weapon->flags, _first_person_halo2_weapon_active_bit) && weapon->weapon_index != NONE &&
			maximum_count > FIRST_PERSON_HALO2_ARMS_MODEL_COUNT &&
			FIRST_PERSON_HALO2_TEST(weapon->flags, _first_person_halo2_weapon_has_arms_node_map_bit) &&
			arms_render_model_index != NONE)
		{
			first_person_halo2_model_build(arms_render_model_index, weapon->node_count, weapon->nodes, unit_index,
				FIRST_PERSON_HALO2_FOREGROUND_FLAGS, &base, weapon->arms_node_map, &models[0]);
		}
	}
	for (equipped_slot_index = 0; equipped_slot_index < FIRST_PERSON_HALO2_WEAPON_LIMIT; equipped_slot_index++)
	{
		struct first_person_halo2_weapon *weapon = &user->weapons[equipped_slot_index];
		struct weapon_player_animation_halo2 const *player_animation;

		if (!FIRST_PERSON_HALO2_TEST(weapon->flags, _first_person_halo2_weapon_active_bit) || weapon->weapon_index == NONE)
			continue;
		player_animation = first_person_halo2_player_animation(weapon->weapon_index, user->representation_index);
		if (count < maximum_count && FIRST_PERSON_HALO2_TEST(weapon->flags, _first_person_halo2_weapon_has_node_map_bit) &&
			player_animation && player_animation->render_model_index != NONE)
		{
			first_person_halo2_model_build(player_animation->render_model_index, NONE, weapon->nodes, weapon->weapon_index,
				FIRST_PERSON_HALO2_FOREGROUND_FLAGS, &base, weapon->weapon_node_map, &models[count]);
			count++;
		}
	}
	/* (the body, shown as the camera tilts down: not yet) */
	return count;
}

#endif
