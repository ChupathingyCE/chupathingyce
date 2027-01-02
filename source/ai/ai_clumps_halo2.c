/*
AI_CLUMPS_HALO2.C

Halo 2's clumps (ai_halo2.h): nearby actors of one team form a clump and
share a list of props, the clump's records of the objects it knows (units,
projectiles that are hazards, creatures). Each member gets a reference to
each prop as the pool allows; a reference stands in two lists, the actor's
props and the prop's observers. clump_update_all schedules the rest: once a
second the actors are regrouped (clump_regroup_all, which also culls marked
members and frees empty clumps), and on the other tenth-second ticks one
active clump rebuilds its prop list by priority (clump_update_prop_list),
refreshes its props' shared states and sets its alertness from its
members' threat levels. clump_on_object_deleted mends the lists when an
object goes.

What is ours until Kirk's pieces come, each marked in the code: there are
no creatures or swarms (a creature is never a swarm's here), no dialogue,
and K object_is_seen_by_player (the cull's sparing test) comes with the
render visibility.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/ai/ai_clumps.cpp
and K/src/ai/ai_clump_iterators.cpp in their order, with
K/src/ai/ai_team_sides.cpp (ai_team_get_side) and
K/src/ai/ai_object_deletion.cpp (ai_on_object_deleted); each function cites
its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "cache/cache_files_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "game/players_halo2.h"
#include "items/projectiles_halo2.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "units/units_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/collision_bsp_definitions_halo2.h"
#include "../../port/common/halo2/definitions/scenario_definitions_halo2.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K ai_clumps.cpp */
	AI_CLUMPS_HALO2_CANDIDATE_LIMIT = 100,
	AI_CLUMPS_HALO2_REGULAR_PROP_LIMIT = 20,
	AI_CLUMPS_HALO2_EXHAUSTED_PRIORITY = 4,
	AI_CLUMPS_HALO2_OBJECT_HAD_PROP_FLAG = 2,
	/* K unit_record.h state_flags */
	_ai_clumps_halo2_unit_ignored_by_ai_bit = 7,
	_ai_clumps_halo2_unit_target_priority_bonus_bit = 8,
	/* K s_structure_bsp_tag: the clusters' visibility rows (0x54) and
	the clusters (0x9C) */
	AI_CLUMPS_HALO2_STRUCTURE_CLUSTER_VISIBILITY = 0x54,
	AI_CLUMPS_HALO2_STRUCTURE_CLUSTERS = 0x9C,
	AI_CLUMPS_HALO2_CLUSTER_WORD_SHIFT = 5, /* K k_cluster_word_shift */
	AI_CLUMPS_HALO2_CLUSTER_BIT_MASK = 31,
	AI_CLUMPS_HALO2_CLUSTER_MASK_WORDS = 0x200 / 32, /* K k_game_cluster_mask_words */
};

#define AI_CLUMPS_HALO2_UPDATE_SLICE_SECONDS 0.1f
#define AI_CLUMPS_HALO2_CLEANUP_DELAY_SECONDS 10.0f
#define AI_CLUMPS_HALO2_KEEP_DISTANCE_SQUARED 225.0f
#define AI_CLUMPS_HALO2_POSTCOMBAT_SECONDS 30.0f
#define AI_CLUMPS_HALO2_SIGHTING_GAP_SECONDS 5.0f
#define AI_CLUMPS_HALO2_OUTER_RADIUS 6.0 /* K k_clump_outer_radius (ai_clumps.h) */
#define AI_CLUMPS_HALO2_INNER_RADIUS 2.5
#define AI_CLUMPS_HALO2_MEMBER_WEIGHT 10.0
#define AI_CLUMPS_HALO2_LIGHT_LOSS_FRACTION 0.2f
#define AI_CLUMPS_HALO2_HEAVY_LOSS_FRACTION 0.8f
#define AI_CLUMPS_HALO2_DEFAULT_RANGE 50.0f
#define AI_CLUMPS_HALO2_PROP_DISTANCE_LIMIT_SQUARED 2500.0
#define AI_CLUMPS_HALO2_KNOWN_PROP_RANGE_FRACTION 0.6666667f
#define AI_CLUMPS_HALO2_UNNOTICED_PROP_RANGE_FRACTION 0.33333334f
#define AI_CLUMPS_HALO2_PRIORITY_PRUNING_WEIGHT 5.0f
#define AI_CLUMPS_HALO2_INACTIVE_PRUNING_BASE 8.0f
#define AI_CLUMPS_HALO2_INACTIVE_PRUNING_WEIGHT 10.1f
#define AI_CLUMPS_HALO2_INACTIVE_PRUNING_RATE 0.0033333334f
#define AI_CLUMPS_HALO2_ALERTNESS_PRUNING_SCALE 0.33333334f
#define AI_CLUMPS_HALO2_ALERTNESS_PRUNING_WEIGHT 2.0f

/* ---------- structures */

/* K s_iterator (ai_clumps.h): a walk over a clump's actors, its props or
the references of an actor or prop */
struct ai_clumps_halo2_iterator
{
	long index;
	long next;
};

/* K s_prop_candidate_view: an object scored for the clump, prop_index NONE
for a new one */
struct ai_clumps_halo2_candidate
{
	short type;
	short unused02;
	long object_index;
	short priority;
	short unused0a;
	long prop_index;
};

typedef boolean (*ai_clumps_halo2_transition_test)(long clump_index, real const *at_level, real const *at_or_above);
typedef short (*ai_clumps_halo2_state_update)(long clump_index, real const *at_level, real const *at_or_above);

/* K s_clump_state_entry */
struct ai_clumps_halo2_state_entry
{
	long state;
	ai_clumps_halo2_transition_test test;
	ai_clumps_halo2_state_update update;
};

/* ---------- globals */

/* K g_object_search_marks (object_search_marks.h) */
struct object_search_marks_halo2 object_search_marks_halo2;

/* ---------- private prototypes */

static void ai_clumps_halo2_release_group(long clump_index);
static void ai_clumps_halo2_refresh_activity(long clump_index);
static void ai_clumps_halo2_recalculate_center(long clump_index);
static void ai_clumps_halo2_assign_awake_actors(void);
static void ai_clumps_halo2_cull_marked_actors(void);
static void ai_clumps_halo2_remove_invalid_props(long clump_index);
static void ai_clumps_halo2_update_prop_list(long clump_index);
static void ai_clumps_halo2_refresh_prop_states(long clump_index);
static short ai_clumps_halo2_idle_update(long clump_index, real const *at_level, real const *at_or_above);
static short ai_clumps_halo2_postcombat_update(long clump_index, real const *at_level, real const *at_or_above);
static short ai_clumps_halo2_alert_update(long clump_index, real const *at_level, real const *at_or_above);
static boolean ai_clumps_halo2_can_enter_alert(long clump_index, real const *at_level, real const *at_or_above);
static short ai_clumps_halo2_combat_update(long clump_index, real const *at_level, real const *at_or_above);
static boolean ai_clumps_halo2_can_enter_combat(long clump_index, real const *at_level, real const *at_or_above);
static boolean ai_clumps_halo2_prop_is_known(long prop_index);

/* K g_ai_clump_states_table */
static struct ai_clumps_halo2_state_entry const ai_clumps_halo2_states[AI_CLUMP_HALO2_STATE_COUNT] =
{
	{ _ai_clump_halo2_idle, NULL, ai_clumps_halo2_idle_update },
	{ _ai_clump_halo2_postcombat, NULL, ai_clumps_halo2_postcombat_update },
	{ _ai_clump_halo2_alert, ai_clumps_halo2_can_enter_alert, ai_clumps_halo2_alert_update },
	{ _ai_clump_halo2_combat, ai_clumps_halo2_can_enter_combat, ai_clumps_halo2_combat_update },
};

/* ---------- private code: the engine's pieces */

static struct ai_globals_halo2 *ai_clumps_halo2_globals(void)
{
	return (struct ai_globals_halo2 *)main_halo2_storage.ai_globals;
}

static boolean ai_clumps_halo2_ai_active(void)
{
	struct ai_globals_halo2 *globals = ai_clumps_halo2_globals();

	return globals && globals->active && main_halo2_storage.clumps && main_halo2_storage.clumps->valid;
}

static long ai_clumps_halo2_game_time(void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	return time ? time->game_time : 0;
}

static short ai_clumps_halo2_ticks_per_second(void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	return time && time->ticks_per_second > 0 ? time->ticks_per_second : 30;
}

static real ai_clumps_halo2_seconds_per_tick(void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	return time && time->seconds_per_tick > 0.0f ? time->seconds_per_tick : 1.0f / 30.0f;
}

/* K real_to_long */
static long ai_clumps_halo2_real_to_long(real value)
{
	return lrintf(value);
}

static real ai_clumps_halo2_pin(real value, real lower, real upper)
{
	return value < lower ? lower : (value > upper ? upper : value);
}

/* K data_datum_iterator_next over the clumps: the next clump's index after
clump_index, or NONE (AI inactive: none) */
static long ai_clumps_halo2_next(long clump_index)
{
	if (!ai_clumps_halo2_ai_active())
		return NONE;
	return data_halo2_next_index(main_halo2_storage.clumps, clump_index);
}

/* K actor_iterator_advance with active_only */
static long ai_clumps_halo2_next_awake_actor(long actor_index)
{
	struct data_halo2_array *actors = main_halo2_storage.actors;

	if (!ai_clumps_halo2_ai_active() || !actors || !actors->valid)
		return NONE;
	for (actor_index = data_halo2_next_index(actors, actor_index); actor_index != NONE;
		actor_index = data_halo2_next_index(actors, actor_index))
	{
		struct actor_halo2 *actor = actor_halo2_get(actor_index);

		if (actor && actor->is_awake)
			break;
	}
	return actor_index;
}

static struct object_halo2 *ai_clumps_halo2_object_try_get(long object_index)
{
	return object_index != NONE ? object_halo2_get(object_index) : NULL;
}

/* the object's K e_object_kind, or NONE */
static short ai_clumps_halo2_object_type(long object_index)
{
	struct object_halo2_header const *header = object_index != NONE ? object_halo2_header_get(object_index) : NULL;

	return header ? header->type : NONE;
}

static void ai_clumps_halo2_mark(long object_index)
{
	long slot = object_index & 0xFFFF;

	if (slot < AI_HALO2_OBJECT_CAPACITY && object_search_marks_halo2.marks[slot] != object_search_marks_halo2.stamp)
		object_search_marks_halo2.marks[slot] = object_search_marks_halo2.stamp;
}

static boolean ai_clumps_halo2_is_marked(long object_index)
{
	long slot = object_index & 0xFFFF;

	return slot < AI_HALO2_OBJECT_CAPACITY && object_search_marks_halo2.marks[slot] == object_search_marks_halo2.stamp;
}

static void ai_clumps_halo2_begin_marks(void)
{
	++object_search_marks_halo2.stamp;
	object_search_marks_halo2.active = TRUE;
}

/* K g_loaded_level_section: the loaded structure BSP's tag, or NULL */
static unsigned char *ai_clumps_halo2_structure(void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct cache_file_halo2_structure_reference const *reference;
	long bsp_index = cache_files_halo2_loaded_structure_index();

	if (!scenario || bsp_index == NONE)
		return NULL;
	reference = TAG_BLOCK_HALO2_GET(&scenario->structure_references, bsp_index, struct cache_file_halo2_structure_reference);
	return reference ? (unsigned char *)cache_files_halo2_tag_get(STRUCTURE_BSP_HALO2_GROUP_TAG, reference->bsp_tag_index) :
		NULL;
}

/* K k_clump_update_slice_seconds and the regroup's second, in ticks */
static short ai_clumps_halo2_interval(real seconds)
{
	return (short)ai_clumps_halo2_real_to_long((real)ai_clumps_halo2_ticks_per_second() * seconds);
}

/* K ai_player_index_get (ai.cpp @retail 0x1c8150) and ai_player_get
(@retail 0x1c8180) */
static struct ai_player_halo2 *ai_clumps_halo2_ai_player_get(long player_index)
{
	struct ai_player_halo2 *players = (struct ai_player_halo2 *)main_halo2_storage.ai_players;
	long i;

	for (i = 0; players && i < AI_HALO2_PLAYER_COUNT; i++)
	{
		if (players[i].player_index == player_index)
			return &players[i];
	}
	return NULL;
}

/* K team_is_enemy (slot_handler.h), the copy of game_is_team_hostile the
announcements use */
static boolean ai_clumps_halo2_team_is_enemy(short team_a, short team_b)
{
	if (team_a == NONE || team_b == NONE)
		return TRUE;
	return game_allegiances_halo2_team_hostile(team_a, team_b);
}

/* K ai_team_sides.cpp ai_team_get_side (@retail 0x20f040): the player's
side is the player team and its campaign allies, even while a broken
alliance makes them hostile. (Multiplayer asks the game engine: the AI is
off in multiplayer, so every other team is the other side here) */
short ai_halo2_team_get_side(
	short team)
{
	struct main_halo2_current_game *game;
	struct game_allegiance_globals_halo2 *allegiances;
	long bit;

	if (team == AI_HALO2_PLAYER_TEAM)
		return _ai_halo2_side_player;
	if (team == NONE)
		return _ai_halo2_side_other;
	game = main_halo2_current_game();
	if (!game || game->options.game_mode != _main_halo2_game_mode_campaign_level)
		return _ai_halo2_side_other;
	if (team < 0 || team >= GAME_ALLEGIANCES_HALO2_TEAM_COUNT)
		return _ai_halo2_side_other;
	allegiances = game_allegiances_halo2_globals();
	if (!allegiances)
		return _ai_halo2_side_other;
	bit = team * GAME_ALLEGIANCES_HALO2_TEAM_COUNT + AI_HALO2_PLAYER_TEAM;
	return (allegiances->ally_bits[bit >> 5] & (1UL << (bit & 31))) ? _ai_halo2_side_player : _ai_halo2_side_other;
}

/* ---------- private code: the walks */

/* K clump_next_actor: the next member, NULL at the end */
static struct actor_halo2 *ai_clumps_halo2_next_actor(
	struct ai_clumps_halo2_iterator *iterator)
{
	struct actor_halo2 *actor = NULL;
	long index = iterator->next;

	if (index != NONE)
	{
		actor = actor_halo2_get(index);
		if (!actor)
			return NULL;
		iterator->index = index;
		iterator->next = actor->next_clump_actor_index;
	}
	return actor;
}

/* K clump_next_node: the next reference on a prop's observers */
static struct ai_prop_reference_halo2 *ai_clumps_halo2_next_node(
	struct ai_clumps_halo2_iterator *iterator)
{
	struct ai_prop_reference_halo2 *node = NULL;
	long index = iterator->next;

	if (index != NONE)
	{
		node = ai_prop_reference_halo2_get(index);
		if (!node)
			return NULL;
		iterator->index = index;
		iterator->next = node->next_for_prop;
	}
	return node;
}

/* K clump_member_prop_next: the next reference on an actor's list */
static struct ai_prop_reference_halo2 *ai_clumps_halo2_member_prop_next(
	struct ai_clumps_halo2_iterator *iterator)
{
	struct ai_prop_reference_halo2 *node = NULL;
	long index = iterator->next;

	if (index != NONE)
	{
		node = ai_prop_reference_halo2_get(index);
		if (!node)
			return NULL;
		iterator->index = index;
		iterator->next = node->next_index;
	}
	return node;
}

/* K clump_next_prop: the next shared prop */
static struct ai_prop_halo2 *ai_clumps_halo2_next_prop(
	struct ai_clumps_halo2_iterator *iterator)
{
	struct ai_prop_halo2 *prop = NULL;
	long index = iterator->next;

	if (index != NONE)
	{
		prop = ai_prop_halo2_get(index);
		if (!prop)
			return NULL;
		iterator->index = index;
		iterator->next = prop->next_index;
	}
	return prop;
}

/* K clump_actor_iterator_begin (ai_clump_iterators.cpp @retail 0x26bda0) */
static void ai_clumps_halo2_actor_iterator_begin(
	long clump_index,
	struct ai_clumps_halo2_iterator *iterator)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

	iterator->index = NONE;
	iterator->next = clump ? clump->first_actor_index : NONE;
}

/* ---------- public code */

struct ai_clump_halo2 *ai_clump_halo2_get(
	long clump_index)
{
	if (clump_index == NONE || !main_halo2_storage.clumps || !main_halo2_storage.clumps->valid)
		return NULL;
	return data_halo2_datum_get(main_halo2_storage.clumps, clump_index);
}

/* K clump_update_all (ai_clumps.cpp @retail 0x268510): active clumps drop
their props of deleted objects each tick; once a second the actors are
regrouped; on the other tenth-second ticks the first active clump whose
wait matches the previous longest wait updates its props and state */
void ai_clumps_halo2_update_all(
	void)
{
	struct ai_globals_halo2 *globals = ai_clumps_halo2_globals();
	short interval = ai_clumps_halo2_interval(1.0f);
	short slice_interval = ai_clumps_halo2_interval(AI_CLUMPS_HALO2_UPDATE_SLICE_SECONDS);
	long clump_index;
	long time = ai_clumps_halo2_game_time();

	if (!globals)
		return;
	for (clump_index = ai_clumps_halo2_next(NONE); clump_index != NONE; clump_index = ai_clumps_halo2_next(clump_index))
	{
		if (ai_clump_halo2_get(clump_index)->active)
			ai_clumps_halo2_remove_invalid_props(clump_index);
	}
	if (interval > 0 && time % interval == 0)
		ai_clumps_halo2_regroup_all();
	else if (slice_interval > 0 && time % slice_interval == 0)
	{
		short maximum = 0;
		boolean updated = FALSE;

		for (clump_index = ai_clumps_halo2_next(NONE); clump_index != NONE; clump_index = ai_clumps_halo2_next(clump_index))
		{
			struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

			if (clump->active)
			{
				if (clump->update_wait_count == globals->maximum_clump_wait_count && !updated)
				{
					ai_clumps_halo2_update_prop_list(clump_index);
					ai_clumps_halo2_refresh_prop_states(clump_index);
					ai_clumps_halo2_evaluate_alertness(clump_index);
					clump = ai_clump_halo2_get(clump_index);
					clump->update_wait_count = 0;
					updated = TRUE;
					ai_halo2_statistics()->clump_updates++;
				}
				else
				{
					short count = ++clump->update_wait_count;

					if (count > maximum)
						maximum = count;
				}
			}
			else
				clump->update_wait_count = 0;
		}
		globals->maximum_clump_wait_count = maximum;
	}
}

/* K clump_regroup_all (@retail 0x268840): each active clump's activity and
center, every awake actor into the clump that fits it best, then the
marked actors and empty clumps */
void ai_clumps_halo2_regroup_all(
	void)
{
	long clump_index;

	for (clump_index = ai_clumps_halo2_next(NONE); clump_index != NONE; clump_index = ai_clumps_halo2_next(clump_index))
	{
		if (ai_clump_halo2_get(clump_index)->active)
		{
			ai_clumps_halo2_refresh_activity(clump_index);
			ai_clumps_halo2_recalculate_center(clump_index);
		}
	}
	ai_clumps_halo2_assign_awake_actors();
	ai_clumps_halo2_cull_marked_actors();
	ai_halo2_statistics()->clump_regroups++;
}

/* K clump_cull_marked_actors (@retail 0x268c90): after more than 10
seconds without player contact (or none recorded), the members a script
marked for cleanup are removed, unless awake and within 15 units of a
player or possibly seen by one; empty clumps are freed. (Ours: K
object_is_seen_by_player comes with the render visibility, so an awake
member counts as seen and stays; removal is our actor release with the
unit's deletion asked, K actor_remove_and_adjust_drops and
object_free_with_children coming with the drops) */
static void ai_clumps_halo2_cull_marked_actors(
	void)
{
	struct data_halo2_array *players = main_halo2_storage.players;
	long clump_index;
	long time = ai_clumps_halo2_game_time();

	for (clump_index = ai_clumps_halo2_next(NONE); clump_index != NONE; clump_index = ai_clumps_halo2_next(clump_index))
	{
		struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

		if (clump->has_marked_actors && (clump->last_player_contact_time == NONE ||
			clump->last_player_contact_time + ai_clumps_halo2_real_to_long((real)ai_clumps_halo2_ticks_per_second() *
				AI_CLUMPS_HALO2_CLEANUP_DELAY_SECONDS) < time))
		{
			struct ai_clumps_halo2_iterator actors;
			struct actor_halo2 *actor;

			clump->has_marked_actors = FALSE;
			actors.index = NONE;
			actors.next = clump->first_actor_index;
			while ((actor = ai_clumps_halo2_next_actor(&actors)) != NULL)
			{
				boolean remove_actor = TRUE;

				if (!actor->is_cleanup_eligible)
					continue;
				if (actor->is_awake)
				{
					boolean near_or_visible = FALSE;
					long player_index;

					for (player_index = players && players->valid ? data_halo2_next_index(players, NONE) : NONE;
						player_index != NONE; player_index = data_halo2_next_index(players, player_index))
					{
						struct player_halo2 *player = player_halo2_get(player_index);

						if (player && player->unit_index != NONE)
						{
							real_point3d point;
							real x, y, z;

							object_halo2_world_position(player->unit_index, &point);
							x = point.x - actor->position.x;
							y = point.y - actor->position.y;
							z = point.z - actor->position.z;
							if (AI_CLUMPS_HALO2_KEEP_DISTANCE_SQUARED > z * z + y * y + x * x)
							{
								near_or_visible = TRUE;
								break;
							}
						}
					}
					/* (ours: K object_is_seen_by_player) */
					if (!near_or_visible && actor->unit_index != NONE)
						near_or_visible = TRUE;
					remove_actor = !near_or_visible;
				}
				if (remove_actor)
				{
					long unit_index = actor->unit_index;

					actor_halo2_release(actors.index);
					if (unit_index != NONE)
						object_halo2_request_deletion(unit_index);
					clump = ai_clump_halo2_get(clump_index);
				}
				else
					clump->has_marked_actors = TRUE;
			}
		}
		if (!clump->member_count)
			ai_clumps_halo2_release_group(clump_index);
	}
}

/* K clump_find_object_prop (@retail 0x26b230): the clump's prop of this
exact object, or NONE */
long ai_clumps_halo2_find_object_prop(
	long clump_index,
	long object_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	long index = clump ? clump->first_prop : NONE;

	while (index != NONE)
	{
		struct ai_prop_halo2 *prop = ai_prop_halo2_get(index);

		if (!prop)
			break;
		if (prop->object_index == object_index)
			return index;
		index = prop->next_index;
	}
	return NONE;
}

/* K clump_evaluate_alertness (@retail 0x26b290): the fraction of members
at each threat level and at it or higher; the higher states are tried
first, then the current state decides whether to fall back */
void ai_clumps_halo2_evaluate_alertness(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	real at_or_above[_prop_halo2_threat_recent_hit + 1];
	real at_level[_prop_halo2_threat_recent_hit + 1];
	struct ai_clumps_halo2_iterator members;
	struct actor_halo2 *actor;
	long i, state;
	short new_state = NONE;

	if (!clump)
		return;
	for (i = 0; i <= _prop_halo2_threat_recent_hit; i++)
	{
		at_level[i] = 0.0f;
		at_or_above[i] = 0.0f;
	}
	ai_clumps_halo2_actor_iterator_begin(clump_index, &members);
	while ((actor = ai_clumps_halo2_next_actor(&members)) != NULL)
	{
		short threat_level = actor->threat_level;

		if (threat_level < 0 || threat_level > _prop_halo2_threat_recent_hit)
			continue;
		for (i = 0; i <= threat_level; i++)
			at_or_above[i] += 1.0f;
		at_level[threat_level] += 1.0f;
	}
	if (clump->member_count > 0)
	{
		for (i = 0; i <= _prop_halo2_threat_recent_hit; i++)
		{
			at_level[i] /= clump->member_count;
			at_or_above[i] /= clump->member_count;
		}
	}
	for (state = _ai_clump_halo2_combat; state > clump->state; state--)
	{
		ai_clumps_halo2_transition_test test = ai_clumps_halo2_states[state].test;

		if (test && test(clump_index, at_level, at_or_above))
		{
			new_state = (short)state;
			break;
		}
	}
	if (new_state == NONE && clump->state >= 0 && clump->state < AI_CLUMP_HALO2_STATE_COUNT)
		new_state = ai_clumps_halo2_states[clump->state].update(clump_index, at_level, at_or_above);
	if (new_state != NONE && new_state != clump->state)
	{
		clump->state_time = ai_clumps_halo2_game_time();
		clump->state = new_state;
		ai_halo2_statistics()->clump_state_changes[new_state]++;
	}
}

/* K clump_idle_update (@retail 0x26b630): the casualties cleared, idle kept */
static short ai_clumps_halo2_idle_update(
	long clump_index,
	real const *at_level,
	real const *at_or_above)
{
	(void)at_level;
	(void)at_or_above;
	ai_clump_halo2_get(clump_index)->casualty_count = 0;
	return NONE;
}

/* K clump_postcombat_update (@retail 0x26b660): idle after more than 30
seconds, the first enemy forgotten */
static short ai_clumps_halo2_postcombat_update(
	long clump_index,
	real const *at_level,
	real const *at_or_above)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

	(void)at_level;
	(void)at_or_above;
	if ((real)(ai_clumps_halo2_game_time() - clump->state_time) * ai_clumps_halo2_seconds_per_tick() >
		AI_CLUMPS_HALO2_POSTCOMBAT_SECONDS)
	{
		clump->has_seen_enemy = FALSE;
		return _ai_clump_halo2_idle;
	}
	return NONE;
}

/* K clump_alert_update (@retail 0x26b6b0): postcombat once no member is at
the search-complete level or higher */
static short ai_clumps_halo2_alert_update(
	long clump_index,
	real const *at_level,
	real const *at_or_above)
{
	(void)clump_index;
	(void)at_level;
	return at_or_above[_prop_halo2_threat_search_complete] == 0.0f ? _ai_clump_halo2_postcombat : NONE;
}

/* K clump_can_enter_alert (@retail 0x26b6e0) */
static boolean ai_clumps_halo2_can_enter_alert(
	long clump_index,
	real const *at_level,
	real const *at_or_above)
{
	(void)clump_index;
	(void)at_level;
	return at_or_above[_prop_halo2_threat_position_checked] > 0.0f;
}

/* K clump_prop_has_other_observer (@retail 0x26b8a0): another actor
perceives the prop or has just lost it */
static boolean ai_clumps_halo2_prop_has_other_observer(
	long prop_index,
	long actor_index)
{
	struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
	struct ai_clumps_halo2_iterator iterator;
	struct ai_prop_reference_halo2 *node;

	if (!prop)
		return FALSE;
	iterator.index = NONE;
	iterator.next = prop->first_ref_index;
	while ((node = ai_clumps_halo2_next_node(&iterator)) != NULL)
	{
		if (node->state < _prop_halo2_perceived || node->state > _prop_halo2_just_lost || node->actor_index == actor_index)
			continue;
		return TRUE;
	}
	return FALSE;
}

/* K clump_side_has_other_observer (@retail 0x26b900): also the same object
in the other clumps of the side */
static boolean ai_clumps_halo2_side_has_other_observer(
	long prop_index,
	long actor_index,
	long clump_index)
{
	boolean result = ai_clumps_halo2_prop_has_other_observer(prop_index, actor_index);

	if (!result)
	{
		struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
		struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
		short side = ai_halo2_team_get_side(clump->team);
		long other_index;

		for (other_index = ai_clumps_halo2_next(NONE); other_index != NONE; other_index = ai_clumps_halo2_next(other_index))
		{
			struct ai_clump_halo2 *other = ai_clump_halo2_get(other_index);

			if (clump_index != other_index && side == ai_halo2_team_get_side(other->team))
			{
				long other_prop_index = ai_clumps_halo2_find_object_prop(other_index, prop->object_index);

				if (other_prop_index != NONE && ai_clumps_halo2_prop_has_other_observer(other_prop_index, NONE))
				{
					result = TRUE;
					break;
				}
			}
		}
	}
	return result;
}

/* K clump_can_announce_search (@retail 0x26ba60): a clump, a target whose
body isn't depleted and an outcome not announced; the players' allies wait
a second after each player's shot and for no member in contact; the
players' enemies need no other observer on their side */
boolean ai_clumps_halo2_can_announce_search(
	long prop_index,
	long actor_index,
	long clump_index)
{
	struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
	struct object_halo2 *object;
	boolean result = FALSE;

	if (!prop || prop->was_search_outcome_announced)
		return FALSE;
	object = ai_clumps_halo2_object_try_get(prop->object_index);
	if (object && ((object->vitality_flags >> _object_halo2_body_depleted_bit) & 1))
		return FALSE;
	if (clump_index != NONE)
	{
		struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

		if (!ai_clumps_halo2_team_is_enemy(clump->team, AI_HALO2_PLAYER_TEAM))
		{
			struct data_halo2_array *players = main_halo2_storage.players;
			long game_time = ai_clumps_halo2_game_time();
			long player_index;

			result = TRUE;
			for (player_index = players && players->valid ? data_halo2_next_index(players, NONE) : NONE;
				player_index != NONE; player_index = data_halo2_next_index(players, player_index))
			{
				struct ai_player_halo2 *player = ai_clumps_halo2_ai_player_get(player_index);

				if (player && game_time - player->last_shot_time < ai_clumps_halo2_ticks_per_second())
					result = FALSE;
			}
			if (result)
			{
				struct ai_clumps_halo2_iterator actors;
				struct actor_halo2 *actor;

				ai_clumps_halo2_actor_iterator_begin(clump_index, &actors);
				while ((actor = ai_clumps_halo2_next_actor(&actors)) != NULL)
				{
					struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);

					if (node)
					{
						if (node->state < _prop_halo2_perceived || node->state > _prop_halo2_just_lost)
							continue;
						result = FALSE;
						break;
					}
				}
			}
		}
		else
			result = !ai_clumps_halo2_side_has_other_observer(prop_index, actor_index, clump_index);
	}
	(void)actor_index;
	return result;
}

/* K clump_refresh_activity (@retail 0x2687a0): an active clump with no
awake member goes inactive, its last active tick the previous one */
static void ai_clumps_halo2_refresh_activity(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

	if (clump->active)
	{
		struct ai_clumps_halo2_iterator iterator;
		struct actor_halo2 *actor;

		iterator.index = NONE;
		iterator.next = clump->first_actor_index;
		while ((actor = ai_clumps_halo2_next_actor(&iterator)) != NULL)
		{
			if (actor->is_awake)
				break;
		}
		if (!actor)
		{
			clump->active = FALSE;
			clump->active_time = ai_clumps_halo2_game_time() - 1;
		}
		else
			clump->active_time = ai_clumps_halo2_game_time();
	}
}

/* K clump_wake (@retail 0x268810) */
void ai_clumps_halo2_wake(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

	if (!clump)
		return;
	clump->active = TRUE;
	clump->minimum_prop_priority = _prop_halo2_default_priority;
}

/* K clump_recalculate_center (@retail 0x268900): the members counted and
the center at their mean, or the origin */
static void ai_clumps_halo2_recalculate_center(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	struct ai_clumps_halo2_iterator iterator;
	struct actor_halo2 *actor;

	clump->center.x = 0.0f;
	clump->center.y = 0.0f;
	clump->center.z = 0.0f;
	clump->member_count = 0;
	iterator.index = NONE;
	iterator.next = clump->first_actor_index;
	while ((actor = ai_clumps_halo2_next_actor(&iterator)) != NULL)
	{
		clump->center.x = actor->position.x + clump->center.x;
		clump->center.y = actor->position.y + clump->center.y;
		clump->center.z = actor->position.z + clump->center.z;
		clump->member_count++;
	}
	if (clump->member_count > 0)
	{
		real scale = (real)(1.0 / clump->member_count);

		clump->center.x = scale * clump->center.x;
		clump->center.y = scale * clump->center.y;
		clump->center.z = scale * clump->center.z;
	}
}

/* K clump_record_player_contact (@retail 0x268c60) */
void ai_clumps_halo2_record_player_contact(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

	if (clump)
		clump->last_player_contact_time = ai_clumps_halo2_game_time();
}

/* K clump_unlink_actor_reference (@retail 0x26abd0): out of the actor's
list, the actor told */
static void ai_clumps_halo2_unlink_actor_reference(
	long node_index)
{
	struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(node_index);
	struct actor_halo2 *actor = node ? actor_halo2_get(node->actor_index) : NULL;

	if (!actor)
		return;
	if (node->previous_index == NONE)
		actor->first_prop_ref_index = node->next_index;
	else
	{
		struct ai_prop_reference_halo2 *previous = ai_prop_reference_halo2_get(node->previous_index);

		if (previous)
			previous->next_index = node->next_index;
	}
	if (node->next_index != NONE)
	{
		struct ai_prop_reference_halo2 *next = ai_prop_reference_halo2_get(node->next_index);

		if (next)
			next->previous_index = node->previous_index;
	}
	/* K passes the link it replaced: the node's own index */
	ai_props_halo2_on_reference_removed(node->actor_index, node_index);
	node->actor_index = NONE;
	node->previous_index = NONE;
	node->next_index = NONE;
}

/* K clump_unlink_prop_reference (@retail 0x26ac60): out of the prop's
observers only */
static void ai_clumps_halo2_unlink_prop_reference(
	struct ai_prop_reference_halo2 *node)
{
	if (node->previous_for_prop == NONE)
	{
		struct ai_prop_halo2 *prop = ai_prop_halo2_get(node->prop_index);

		if (prop)
			prop->first_ref_index = node->next_for_prop;
	}
	else
	{
		struct ai_prop_reference_halo2 *previous = ai_prop_reference_halo2_get(node->previous_for_prop);

		if (previous)
			previous->next_for_prop = node->next_for_prop;
	}
	if (node->next_for_prop != NONE)
	{
		struct ai_prop_reference_halo2 *next = ai_prop_reference_halo2_get(node->next_for_prop);

		if (next)
			next->previous_for_prop = node->previous_for_prop;
	}
	node->prop_index = NONE;
	node->previous_for_prop = NONE;
	node->next_for_prop = NONE;
}

/* K clump_prune_unnoticed_references (@retail 0x26b1d0): the actor's
references to props it hasn't noticed freed before it joins a clump */
static void ai_clumps_halo2_prune_unnoticed_references(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_clumps_halo2_iterator iterator;
	struct ai_prop_reference_halo2 *node;

	iterator.index = NONE;
	iterator.next = actor->first_prop_ref_index;
	while ((node = ai_clumps_halo2_member_prop_next(&iterator)) != NULL)
	{
		if (node->state <= _prop_halo2_unnoticed)
		{
			ai_clumps_halo2_unlink_actor_reference(iterator.index);
			data_halo2_datum_delete(main_halo2_storage.prop_refs, iterator.index);
		}
	}
}

/* K clump_release_prop (@retail 0x26aaf0): the prop's references unlinked
and freed with their tracking records, then the prop out of the clump and
freed */
static void ai_clumps_halo2_release_prop(
	struct ai_clump_halo2 *clump,
	long prop_index)
{
	struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
	long index = prop ? prop->first_ref_index : NONE;
	long *link;

	while (index != NONE)
	{
		struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(index);
		long next, tracking;

		if (!node)
			break;
		next = node->next_for_prop;
		ai_clumps_halo2_unlink_actor_reference(index);
		ai_clumps_halo2_unlink_prop_reference(node);
		tracking = node->tracking_index;
		if (tracking != NONE && ai_props_halo2_tracking_get(tracking))
			data_halo2_datum_delete(main_halo2_storage.trackings, tracking);
		data_halo2_datum_delete(main_halo2_storage.prop_refs, index);
		index = next;
	}
	link = &clump->first_prop;
	while (*link != NONE)
	{
		struct ai_prop_halo2 *current = ai_prop_halo2_get(*link);

		if (!current)
			break;
		if ((*link & 0xFFFF) == (prop_index & 0xFFFF))
		{
			*link = current->next_index;
			break;
		}
		link = &current->next_index;
	}
	data_halo2_datum_delete(main_halo2_storage.props, prop_index);
	ai_halo2_statistics()->clump_props_released++;
}

/* K clump_prune_low_priority_props (@retail 0x26a480): the props below
the minimum freed, how many */
static short ai_clumps_halo2_prune_low_priority_props(
	long clump_index,
	short minimum)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	struct ai_clumps_halo2_iterator iterator;
	struct ai_prop_halo2 *prop;
	short count = 0;

	iterator.index = NONE;
	iterator.next = clump->first_prop;
	while ((prop = ai_clumps_halo2_next_prop(&iterator)) != NULL)
	{
		if (prop->shared_priority < minimum)
		{
			ai_clumps_halo2_release_prop(clump, iterator.index);
			count++;
		}
	}
	return count;
}

/* K clump_remove_invalid_props (@retail 0x268700): the props whose object
is gone */
static void ai_clumps_halo2_remove_invalid_props(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	struct ai_clumps_halo2_iterator iterator;
	struct ai_prop_halo2 *prop;

	iterator.index = NONE;
	iterator.next = clump->first_prop;
	while ((prop = ai_clumps_halo2_next_prop(&iterator)) != NULL)
	{
		if (!ai_clumps_halo2_object_try_get(prop->object_index))
			ai_clumps_halo2_release_prop(clump, iterator.index);
	}
}

/* K clump_release_group (@retail 0x2691b0): the clump freed with its
props; its actors are left without one */
static void ai_clumps_halo2_release_group(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	struct ai_clumps_halo2_iterator props, actors;

	props.index = NONE;
	props.next = clump->first_prop;
	while (ai_clumps_halo2_next_prop(&props) != NULL)
		ai_clumps_halo2_release_prop(clump, props.index);
	actors.index = NONE;
	actors.next = clump->first_actor_index;
	while (ai_clumps_halo2_next_actor(&actors) != NULL)
		ai_clumps_halo2_detach_member(clump_index, actors.index);
	data_halo2_datum_delete(main_halo2_storage.clumps, clump_index);
	ai_halo2_statistics()->clumps_released++;
}

/* K clump_score_prop_candidate (@retail 0x269e60): the object's priority
for this clump, and the candidate filled unless its type isn't one the
clump keeps. During a collection each object counts once. Force skips the
50-unit cutoff and the distance penalty; an existing prop's own override
timer decides it. (Ours: no creature is a swarm's, so a creature is a
flock's, of no type and priority) */
static short ai_clumps_halo2_score_prop_candidate(
	long object_index,
	struct ai_clump_halo2 const *clump,
	long prop_index,
	struct ai_clumps_halo2_candidate *candidate,
	boolean force)
{
	struct object_halo2 *object = ai_clumps_halo2_object_try_get(object_index);
	short type = _prop_halo2_none, priority = _prop_halo2_no_priority;
	boolean unsupported = FALSE;

	if (object)
	{
		real_point3d point;
		real_vector3d delta;
		real distance_squared;

		if (candidate)
		{
			if (ai_clumps_halo2_is_marked(object_index))
				goto done;
			ai_clumps_halo2_mark(object_index);
		}
		if (prop_index != NONE)
			force = ai_prop_halo2_get(prop_index)->priority_override_end_time > ai_clumps_halo2_game_time();
		object_halo2_world_position(object_index, &point);
		delta.i = point.x - clump->center.x;
		delta.j = point.y - clump->center.y;
		delta.k = point.z - clump->center.z;
		distance_squared = delta.i * delta.i + delta.j * delta.j + delta.k * delta.k;
		if (force || distance_squared < AI_CLUMPS_HALO2_PROP_DISTANCE_LIMIT_SQUARED)
		{
			switch (ai_clumps_halo2_object_type(object_index))
			{
			case _object_halo2_vehicle:
				if (unit_halo2_get(object_index)->actor_index == NONE)
				{
					priority = _prop_halo2_default_priority;
					type = _prop_halo2_vehicle_without_actor;
					break;
				}
				/* fall through: a driven vehicle scores as a biped */
			case _object_halo2_biped:
			{
				struct unit_halo2 *unit = unit_halo2_get(object_index);
				boolean body_depleted = (object->vitality_flags >> _object_halo2_body_depleted_bit) & 1;
				boolean player_controlled = FALSE;
				boolean enemy;
				short team;

				if (unit->actor_index != NONE && actor_halo2_get(unit->actor_index))
					team = actor_halo2_get(unit->actor_index)->team;
				else if (unit->controlling_player != NONE && player_halo2_get(unit->controlling_player))
				{
					team = player_halo2_get(unit->controlling_player)->settings.team_index;
					player_controlled = TRUE;
				}
				else
					team = unit->team;
				enemy = team == clump->team ? FALSE : game_allegiances_halo2_team_hostile(team, clump->team);
				if (body_depleted)
				{
					priority = _prop_halo2_default_priority;
					type = enemy ? _prop_halo2_enemy_body : _prop_halo2_ally_body;
				}
				else if (enemy)
				{
					priority = _prop_halo2_high_priority;
					type = _prop_halo2_enemy;
				}
				else
				{
					type = _prop_halo2_ally;
					if (player_controlled)
						priority = _prop_halo2_high_priority;
				}
				break;
			}
			case _object_halo2_creature:
				/* (ours: K scores a swarm's creature; no creature has a swarm here) */
				break;
			case _object_halo2_projectile:
				if (projectile_halo2_is_ai_hazard(object_index))
				{
					priority = _prop_halo2_high_priority;
					type = _prop_halo2_projectile;
				}
				break;
			default:
				unsupported = TRUE;
				break;
			}
			/* a point per third of the range until noticed, then per two thirds */
			if (!force && priority > _prop_halo2_no_priority)
			{
				real distance = (real)sqrt(distance_squared);

				if (prop_index != NONE && ai_clumps_halo2_prop_is_known(prop_index))
					priority -= (short)(long)(distance / (clump->prop_priority_range * AI_CLUMPS_HALO2_KNOWN_PROP_RANGE_FRACTION));
				else
					priority -= (short)(long)(distance / (clump->prop_priority_range *
						AI_CLUMPS_HALO2_UNNOTICED_PROP_RANGE_FRACTION));
				priority = priority > _prop_halo2_no_priority ? priority : _prop_halo2_no_priority;
			}
		}
	}
done:
	if (candidate && !unsupported)
	{
		candidate->type = type;
		candidate->prop_index = prop_index;
		candidate->object_index = object_index;
		candidate->priority = priority;
	}
	return priority;
}

/* K clump_collect_prop_candidates (@retail 0x269de0): the object and its
following siblings, each with its children, up to 100 candidates */
static void ai_clumps_halo2_collect_prop_candidates(
	long object_index,
	struct ai_clump_halo2 const *clump,
	struct ai_clumps_halo2_candidate *candidates,
	short *count)
{
	while (object_index != NONE)
	{
		struct object_halo2 *object;

		if (*count >= AI_CLUMPS_HALO2_CANDIDATE_LIMIT)
			break;
		object = object_halo2_get(object_index);
		if (!object)
			break;
		if (ai_clumps_halo2_score_prop_candidate(object_index, clump, NONE, &candidates[*count], FALSE) >=
			clump->minimum_prop_priority)
			++*count;
		if (object->first_child_index != NONE)
			ai_clumps_halo2_collect_prop_candidates(object->first_child_index, clump, candidates, count);
		object_index = object->next_sibling_index;
	}
}

/* K clump_prop_is_known (@retail 0x26add0): the clump or a member has
noticed the prop */
static boolean ai_clumps_halo2_prop_is_known(
	long prop_index)
{
	struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
	struct ai_clumps_halo2_iterator iterator;
	struct ai_prop_reference_halo2 *node;

	if (!prop)
		return FALSE;
	if (prop->awareness_state >= _prop_halo2_perceived)
		return TRUE;
	iterator.index = NONE;
	iterator.next = prop->first_ref_index;
	while ((node = ai_clumps_halo2_next_node(&iterator)) != NULL)
	{
		if (node->state >= _prop_halo2_perceived)
			return TRUE;
	}
	return FALSE;
}

/* K clump_combat_update (@retail 0x26b700): postcombat with no member at
search complete or higher, else alert with none recently seen */
static short ai_clumps_halo2_combat_update(
	long clump_index,
	real const *at_level,
	real const *at_or_above)
{
	(void)clump_index;
	(void)at_level;
	if (at_or_above[_prop_halo2_threat_search_complete] == 0.0f)
		return _ai_clump_halo2_postcombat;
	if (at_or_above[_prop_halo2_threat_recently_seen] == 0.0f)
		return _ai_clump_halo2_alert;
	return NONE;
}

/* K clump_can_enter_combat (@retail 0x26b750) */
static boolean ai_clumps_halo2_can_enter_combat(
	long clump_index,
	real const *at_level,
	real const *at_or_above)
{
	(void)clump_index;
	(void)at_level;
	return at_or_above[_prop_halo2_threat_recently_seen] > 0.0f;
}

/* K clump_record_grenade_throw (@retail 0x26b770) */
void ai_clumps_halo2_record_grenade_throw(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

	if (clump)
		clump->last_grenade_throw_time = ai_clumps_halo2_game_time();
}

/* K clump_can_announce_reacquisition (@retail 0x26ba40) */
boolean ai_clumps_halo2_can_announce_reacquisition(
	long clump_index,
	long actor_index,
	long prop_index)
{
	if (clump_index == NONE)
		return TRUE;
	return !ai_clumps_halo2_side_has_other_observer(prop_index, actor_index, clump_index);
}

/* K clump_detach_member (@retail 0x2694d0): the actor out of the clump; it
keeps its references, but they leave the props' lists */
void ai_clumps_halo2_detach_member(
	long clump_index,
	long actor_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	long *link;

	if (!clump)
		return;
	link = &clump->first_actor_index;
	while (*link != NONE)
	{
		long index = *link;
		struct actor_halo2 *actor = actor_halo2_get(index);

		if (!actor)
			break;
		if (index == actor_index)
		{
			struct ai_clumps_halo2_iterator iterator;
			struct ai_prop_reference_halo2 *node;

			*link = actor->next_clump_actor_index;
			actor->clump_index = NONE;
			iterator.index = NONE;
			iterator.next = actor->first_prop_ref_index;
			while ((node = ai_clumps_halo2_member_prop_next(&iterator)) != NULL)
				ai_clumps_halo2_unlink_prop_reference(node);
			clump->member_count--;
			return;
		}
		link = &actor->next_clump_actor_index;
	}
}

/* K clump_prop_initialize (@retail 0x26a310): the clump's prop of an
object, with its type, priority, controller and allegiance; a type shared
at once counts as noticed */
static void ai_clumps_halo2_prop_initialize(
	struct ai_prop_halo2 *prop,
	short type,
	long object_index,
	struct ai_clump_halo2 const *clump,
	short priority)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	unsigned long type_mask = OBJECT_HALO2_TYPE_BIT(ai_clumps_halo2_object_type(object_index));

	prop->type = type;
	prop->object_index = object_index;
	prop->next_index = NONE;
	prop->shared_priority = priority;
	prop->awareness_state = ai_prop_types_halo2[type].awareness_sharing_mode == _prop_halo2_share_immediately;
	prop->priority_override_end_time = NONE;
	prop->first_ref_index = NONE;
	object->ai_flags |= AI_CLUMPS_HALO2_OBJECT_HAD_PROP_FLAG;
	if (type_mask & OBJECT_HALO2_UNIT_MASK)
	{
		struct unit_halo2 *unit = unit_halo2_get(object_index);

		prop->actor_index = unit->actor_index;
		prop->team = unit->team;
		prop->is_hostile = game_allegiances_halo2_team_hostile(clump->team, prop->team);
		prop->has_been_friendly = !prop->is_hostile;
		prop->is_player_controlled = unit->controlling_player != NONE;
		prop->is_swarm = FALSE;
	}
	else
	{
		/* (a creature is a flock's here: K's swarm case comes with the swarms) */
		prop->actor_index = NONE;
		prop->team = NONE;
		prop->is_hostile = FALSE;
		prop->has_been_friendly = FALSE;
		prop->is_player_controlled = FALSE;
		prop->is_swarm = FALSE;
	}
	ai_props_halo2_observation_initialize(&prop->observation);
	prop->current_area.entry_index = NONE;
	prop->current_area.block_or_type = NONE;
	prop->last_attack_callout_time = NONE;
	prop->damage_to_clump = 0.0f;
	prop->damage_from_clump = 0.0f;
	prop->is_body_claimed = FALSE;
	prop->history_count = 0;
	prop->history_index = 0;
	prop->is_allegiance_announcement_pending = FALSE;
	prop->was_enemy_seen = FALSE;
	prop->was_search_start_announced = FALSE;
	prop->was_report_announced = FALSE;
	prop->was_search_outcome_announced = FALSE;
	prop->was_attacker_callout_requested = FALSE;
}

/* K clump_prop_copy_observations (@retail 0x26a7d0): what was observed and
announced; the object, type, priority, team and links stay */
static void ai_clumps_halo2_prop_copy_observations(
	struct ai_prop_halo2 *destination,
	struct ai_prop_halo2 const *source)
{
	destination->awareness_state = source->awareness_state;
	destination->damage_to_clump = source->damage_to_clump;
	destination->damage_from_clump = source->damage_from_clump;
	destination->observation = source->observation;
	destination->history_index = source->history_index;
	destination->history_count = source->history_count;
	destination->current_area = source->current_area;
	memcpy(destination->history, source->history, sizeof(destination->history));
	destination->was_enemy_seen = source->was_enemy_seen;
	destination->was_search_start_announced = source->was_search_start_announced;
	destination->was_report_announced = source->was_report_announced;
	destination->was_search_outcome_announced = source->was_search_outcome_announced;
	destination->was_attacker_callout_requested = source->was_attacker_callout_requested;
	destination->was_gaze_acknowledged = source->was_gaze_acknowledged;
	destination->is_body_claimed = source->is_body_claimed;
	destination->last_attack_callout_time = source->last_attack_callout_time;
}

/* K clump_create_prop_reference (@retail 0x26a8d0): a reference in
neither list yet, or NONE when the pool is full */
static long ai_clumps_halo2_create_prop_reference(
	long prop_index)
{
	struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
	long index = data_halo2_datum_new(main_halo2_storage.prop_refs);

	if (index != NONE)
	{
		struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(index);

		node->notice_progress = 0.0f;
		node->sight_check_priority = _prop_halo2_no_priority;
		node->remembered_checks = 0;
		node->tracking_index = NONE;
		node->recent_event_type = NONE;
		node->event_remaining_ticks = 0;
		node->tracking_priority = 0;
		node->detection_level = _prop_halo2_detection_none;
		node->object_index = prop->object_index;
		node->type = prop->type;
		node->state = prop->awareness_state;
		node->prop_index = NONE;
		node->actor_index = NONE;
		node->distance = 3.402823466e+38F;
		node->visual_detection_level = _prop_halo2_detection_none;
		node->next_index = NONE;
		node->previous_index = NONE;
		node->next_for_prop = NONE;
		node->previous_for_prop = NONE;
		ai_halo2_statistics()->clump_references_created++;
	}
	return index;
}

/* K clump_link_actor_reference (@retail 0x26aa40): at the head of the
actor's list, with the distance to the object */
static void ai_clumps_halo2_link_actor_reference(
	long actor_index,
	long node_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(node_index);
	real_point3d position;
	real_vector3d delta;

	if (actor->first_prop_ref_index != NONE)
		ai_prop_reference_halo2_get(actor->first_prop_ref_index)->previous_index = node_index;
	node->next_index = actor->first_prop_ref_index;
	actor->first_prop_ref_index = node_index;
	node->actor_index = actor_index;
	object_halo2_world_position(node->object_index, &position);
	delta.i = position.x - actor->position.x;
	delta.j = position.y - actor->position.y;
	delta.k = position.z - actor->position.z;
	node->distance = (real)sqrt(delta.j * delta.j + (delta.i * delta.i + delta.k * delta.k));
}

/* K clump_find_prop_including_swarm (@retail 0x26b120): the first prop of
the object (or of its swarm: there are no swarms here) */
static long ai_clumps_halo2_find_prop_including_swarm(
	long clump_index,
	long object_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	struct ai_clumps_halo2_iterator iterator;
	struct ai_prop_halo2 *prop;

	iterator.index = NONE;
	iterator.next = clump ? clump->first_prop : NONE;
	while ((prop = ai_clumps_halo2_next_prop(&iterator)) != NULL)
	{
		if (prop->object_index == object_index)
			return iterator.index;
	}
	return NONE;
}

/* K clump_record_enemy_sighting (@retail 0x26b7a0): whether the prop is an
enemy, the clump's first, and worth a callout; each new enemy restarts the
wait between callouts */
void ai_clumps_halo2_record_enemy_sighting(
	long prop_index,
	long clump_index,
	boolean immediate,
	boolean *is_enemy,
	boolean *first_enemy,
	boolean *should_announce)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
	long time = ai_clumps_halo2_game_time();

	*is_enemy = prop && prop->is_hostile;
	if (clump && prop && prop->is_hostile && !prop->was_enemy_seen)
	{
		*first_enemy = !clump->has_seen_enemy;
		if (prop->is_player_controlled || immediate)
			*should_announce = TRUE;
		else if (clump->last_enemy_sighting_time == NONE ||
			(real)(time - clump->last_enemy_sighting_time) * ai_clumps_halo2_seconds_per_tick() >
				AI_CLUMPS_HALO2_SIGHTING_GAP_SECONDS)
			*should_announce = clump->state < _ai_clump_halo2_combat;
		else
			*should_announce = FALSE;
		clump->last_enemy_sighting_time = time;
		clump->has_seen_enemy = TRUE;
		prop->was_enemy_seen = TRUE;
		ai_halo2_statistics()->clump_enemy_sightings++;
	}
	else
	{
		*should_announce = FALSE;
		*first_enemy = FALSE;
	}
}

/* K clump_score_actor_fit (@retail 0x268bb0): 1 within 6 units of a
nonempty clump's center (the fit truncated before the limit), under 2.5 for
an empty one, else 0 */
static real ai_clumps_halo2_score_actor_fit(
	struct ai_clump_halo2 const *clump,
	struct actor_halo2 const *actor)
{
	real_vector3d delta;
	real distance;
	double fit;

	delta.i = actor->position.x - clump->center.x;
	delta.j = actor->position.y - clump->center.y;
	delta.k = actor->position.z - clump->center.z;
	distance = (real)sqrt(delta.k * delta.k + (delta.j * delta.j + delta.i * delta.i));
	if (distance > AI_CLUMPS_HALO2_OUTER_RADIUS)
		return 0.0f;
	if (distance < AI_CLUMPS_HALO2_INNER_RADIUS)
		return 1.0f;
	fit = (short)(clump->member_count * AI_CLUMPS_HALO2_MEMBER_WEIGHT / distance);
	if (fit > 1.0)
		fit = 1.0;
	return (real)fit;
}

/* K clump_share_object_with_members (@retail 0x26a960): the prop at the
head of the clump's list, a reference to it for each member as the pool
allows */
static void ai_clumps_halo2_share_object_with_members(
	struct ai_clump_halo2 *clump,
	long prop_index)
{
	struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
	struct ai_clumps_halo2_iterator iterator;

	prop->next_index = clump->first_prop;
	clump->first_prop = prop_index;
	iterator.index = NONE;
	iterator.next = clump->first_actor_index;
	while (ai_clumps_halo2_next_actor(&iterator))
	{
		long node_index = ai_clumps_halo2_create_prop_reference(prop_index);

		if (node_index != NONE)
		{
			struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(node_index);
			long previous;

			prop = ai_prop_halo2_get(prop_index);
			previous = prop->first_ref_index;
			if (previous != NONE)
				ai_prop_reference_halo2_get(previous)->previous_for_prop = node_index;
			node->next_for_prop = previous;
			prop->first_ref_index = node_index;
			node->prop_index = prop_index;
			ai_clumps_halo2_link_actor_reference(iterator.index, node_index);
		}
	}
	ai_halo2_statistics()->clump_props_shared++;
}

/* K clump_classify_side_losses (@retail 0x26bc60): casualties against the
members of every clump of the side: under a fifth light, under four fifths
moderate, else heavy (and heavy with no members) */
short ai_clumps_halo2_classify_side_losses(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	real members = 0.0f, casualties = 0.0f;
	short side;
	long other_index;

	if (!clump)
		return _ai_clump_halo2_heavy_losses;
	side = ai_halo2_team_get_side(clump->team);
	for (other_index = ai_clumps_halo2_next(NONE); other_index != NONE; other_index = ai_clumps_halo2_next(other_index))
	{
		struct ai_clump_halo2 *other = ai_clump_halo2_get(other_index);

		if (ai_halo2_team_get_side(other->team) == side)
		{
			members += other->member_count;
			casualties += other->casualty_count;
		}
	}
	if (members * AI_CLUMPS_HALO2_LIGHT_LOSS_FRACTION > casualties)
		return _ai_clump_halo2_light_losses;
	if (members * AI_CLUMPS_HALO2_HEAVY_LOSS_FRACTION > casualties)
		return _ai_clump_halo2_moderate_losses;
	return _ai_clump_halo2_heavy_losses;
}

/* K clump_create (@retail 0x269040): an empty active clump at the center,
the least recently active one freed if the pool is full */
static long ai_clumps_halo2_create(
	real_point3d const *center,
	short team)
{
	long result = data_halo2_datum_new(main_halo2_storage.clumps);

	if (result == NONE)
	{
		long oldest = NONE, oldest_time = LONG_MAX, clump_index;

		for (clump_index = ai_clumps_halo2_next(NONE); clump_index != NONE; clump_index = ai_clumps_halo2_next(clump_index))
		{
			struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

			if (clump->active_time < oldest_time)
			{
				oldest_time = clump->active_time;
				oldest = clump_index;
			}
		}
		if (oldest != NONE)
		{
			ai_clumps_halo2_release_group(oldest);
			result = data_halo2_datum_new(main_halo2_storage.clumps);
		}
	}
	if (result != NONE)
	{
		struct ai_clump_halo2 *clump = ai_clump_halo2_get(result);
		long time = ai_clumps_halo2_game_time();

		clump->center = *center;
		clump->team = team;
		clump->member_count = 0;
		clump->first_actor_index = NONE;
		clump->first_prop = NONE;
		clump->active = TRUE;
		clump->update_wait_count = 0;
		clump->active_time = time;
		clump->state = _ai_clump_halo2_idle;
		clump->state_time = time;
		clump->has_seen_enemy = FALSE;
		clump->last_enemy_sighting_time = NONE;
		clump->last_player_contact_time = NONE;
		clump->has_marked_actors = FALSE;
		clump->prop_priority_range = AI_CLUMPS_HALO2_DEFAULT_RANGE;
		clump->minimum_prop_priority = _prop_halo2_default_priority;
		clump->casualty_count = 0;
		clump->last_provocation_time = NONE;
		ai_halo2_statistics()->clumps_created++;
	}
	return result;
}

/* K clump_prop_allocate (@retail 0x26a4f0): a prop, or NONE below the
clump's minimum or without room. With the pool full, the clump scoring
highest (a low minimum, long inactive or little alert; the caller's own
only for two above its minimum) has its minimum raised and its props below
it pruned, until a slot opens or none scores */
static long ai_clumps_halo2_prop_allocate(
	struct ai_clump_halo2 *clump,
	short priority)
{
	long result = NONE;

	if (priority >= clump->minimum_prop_priority)
	{
		result = data_halo2_datum_new(main_halo2_storage.props);
		if (result == NONE)
		{
			long time = ai_clumps_halo2_game_time();
			short removed = 0;
			long selected;

			do
			{
				real best_score = 0.0f;
				long clump_index;

				selected = NONE;
				for (clump_index = ai_clumps_halo2_next(NONE); clump_index != NONE;
					clump_index = ai_clumps_halo2_next(clump_index))
				{
					struct ai_clump_halo2 *other = ai_clump_halo2_get(clump_index);
					real score;

					if (other->minimum_prop_priority >= AI_CLUMPS_HALO2_EXHAUSTED_PRIORITY ||
						(other == clump && priority <= other->minimum_prop_priority + 1))
						continue;
					score = (real)(_prop_halo2_high_priority - other->minimum_prop_priority) *
						AI_CLUMPS_HALO2_PRIORITY_PRUNING_WEIGHT + (!other->active ?
						(ai_clumps_halo2_pin((real)(time - other->active_time) * ai_clumps_halo2_seconds_per_tick() *
							AI_CLUMPS_HALO2_INACTIVE_PRUNING_RATE, 0.0f, 1.0f) * AI_CLUMPS_HALO2_INACTIVE_PRUNING_WEIGHT +
							AI_CLUMPS_HALO2_INACTIVE_PRUNING_BASE) :
						(ai_clumps_halo2_pin((real)(_ai_clump_halo2_combat - other->state) *
							AI_CLUMPS_HALO2_ALERTNESS_PRUNING_SCALE, 0.0f, 1.0f) * AI_CLUMPS_HALO2_ALERTNESS_PRUNING_WEIGHT));
					if (score > best_score)
					{
						best_score = score;
						selected = clump_index;
					}
				}
				if (selected != NONE)
				{
					struct ai_clump_halo2 *other = ai_clump_halo2_get(selected);

					other->minimum_prop_priority++;
					removed = ai_clumps_halo2_prune_low_priority_props(selected, other->minimum_prop_priority);
				}
			}
			while (selected != NONE && removed <= 0);
			if (removed > 0)
				result = data_halo2_datum_new(main_halo2_storage.props);
		}
	}
	return result;
}

/* K clump_create_prop_from_candidate (@retail 0x26a780): not in the clump's
list yet */
static long ai_clumps_halo2_create_prop_from_candidate(
	struct ai_clump_halo2 *clump,
	struct ai_clumps_halo2_candidate const *candidate)
{
	long result = ai_clumps_halo2_prop_allocate(clump, candidate->priority);

	if (result != NONE)
		ai_clumps_halo2_prop_initialize(ai_prop_halo2_get(result), candidate->type, candidate->object_index, clump,
			candidate->priority);
	return result;
}

/* K clump_prop_clone (@retail 0x26a860): a copy for another clump, the
source saved first since making room may free it */
static long ai_clumps_halo2_prop_clone(
	struct ai_clump_halo2 *clump,
	struct ai_prop_halo2 const *source)
{
	struct ai_prop_halo2 copy = *source;
	long result = ai_clumps_halo2_prop_allocate(clump, source->shared_priority);

	if (result != NONE)
	{
		struct ai_prop_halo2 *prop = ai_prop_halo2_get(result);

		ai_clumps_halo2_prop_initialize(prop, copy.type, copy.object_index, clump, copy.shared_priority);
		ai_clumps_halo2_prop_copy_observations(prop, &copy);
	}
	return result;
}

/* K clump_create_object_prop (@retail 0x26a740): a prop at any distance,
or NONE */
static long ai_clumps_halo2_create_object_prop(
	long object_index,
	struct ai_clump_halo2 *clump)
{
	struct ai_clumps_halo2_candidate candidate;

	memset(&candidate, 0, sizeof(candidate));
	ai_clumps_halo2_begin_marks();
	ai_clumps_halo2_score_prop_candidate(object_index, clump, NONE, &candidate, TRUE);
	object_search_marks_halo2.active = FALSE;
	return ai_clumps_halo2_create_prop_from_candidate(clump, &candidate);
}

/* K clump_merge_knowledge (@retail 0x269580): the source's props the
destination lacks copied over (each as room allows), the wider range, the
later sighting and the higher state kept */
static void ai_clumps_halo2_merge_knowledge(
	long destination_index,
	long source_index)
{
	struct ai_clump_halo2 *destination = ai_clump_halo2_get(destination_index);
	struct ai_clump_halo2 *source = ai_clump_halo2_get(source_index);
	struct ai_clumps_halo2_iterator iterator;
	struct ai_prop_halo2 *prop;
	long indices[AI_HALO2_CLUMP_PROP_LIMIT];
	short count = 0, remaining;

	ai_clumps_halo2_begin_marks();
	iterator.index = NONE;
	iterator.next = destination->first_prop;
	while ((prop = ai_clumps_halo2_next_prop(&iterator)) != NULL)
	{
		if (!ai_clumps_halo2_object_try_get(prop->object_index))
			continue;
		/* (a swarm's creatures would all be marked: no swarms here) */
		ai_clumps_halo2_mark(prop->object_index);
	}
	iterator.index = NONE;
	iterator.next = source->first_prop;
	while (ai_clumps_halo2_next_prop(&iterator) && count < AI_HALO2_CLUMP_PROP_LIMIT)
		indices[count++] = iterator.index;
	for (remaining = 0; remaining < count; remaining++)
	{
		struct ai_prop_halo2 *source_prop = ai_prop_halo2_get(indices[remaining]);

		if (source_prop && ai_clumps_halo2_object_try_get(source_prop->object_index) &&
			!ai_clumps_halo2_is_marked(source_prop->object_index))
		{
			long added;

			ai_clumps_halo2_mark(source_prop->object_index);
			added = ai_clumps_halo2_prop_clone(destination, source_prop);
			if (added != NONE)
				ai_clumps_halo2_share_object_with_members(destination, added);
		}
	}
	object_search_marks_halo2.active = FALSE;
	destination = ai_clump_halo2_get(destination_index);
	source = ai_clump_halo2_get(source_index);
	if (source->prop_priority_range > destination->prop_priority_range)
		destination->prop_priority_range = source->prop_priority_range;
	destination->has_seen_enemy |= source->has_seen_enemy;
	if (source->last_enemy_sighting_time > destination->last_enemy_sighting_time)
		destination->last_enemy_sighting_time = source->last_enemy_sighting_time;
	if (source->state > destination->state)
	{
		destination->state = source->state;
		destination->state_time = source->state_time;
	}
	ai_halo2_statistics()->clump_merges++;
}

/* K clump_ensure_actor_prop_reference (@retail 0x26ace0): the actor's
reference to the object, the prop made and shared (at the given priority)
if the clump lacks it; an existing prop's missing reference isn't made */
long ai_clumps_halo2_ensure_actor_prop_reference(
	long object_index,
	long actor_index,
	short priority)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_clump_halo2 *clump;
	struct ai_clumps_halo2_iterator nodes;
	struct ai_prop_reference_halo2 *node;
	long prop_index;

	if (!actor || actor->clump_index == NONE)
		return NONE;
	clump = ai_clump_halo2_get(actor->clump_index);
	prop_index = ai_clumps_halo2_find_prop_including_swarm(actor->clump_index, object_index);
	if (prop_index == NONE)
	{
		prop_index = ai_clumps_halo2_create_object_prop(object_index, clump);
		if (prop_index == NONE)
			return NONE;
		ai_prop_halo2_get(prop_index)->shared_priority = priority;
		ai_clumps_halo2_share_object_with_members(clump, prop_index);
	}
	nodes.index = NONE;
	nodes.next = ai_prop_halo2_get(prop_index)->first_ref_index;
	while ((node = ai_clumps_halo2_next_node(&nodes)) != NULL)
	{
		if (node->actor_index == actor_index)
			return nodes.index;
	}
	return NONE;
}

/* K clump_assign_awake_actors (@retail 0x2689d0): each awake actor into the
first best-fitting clump of its team (a nonempty one within 6 units, an
empty one under 2.5), or a new clump where it stands; a move first copies
the old clump's missing props */
static void ai_clumps_halo2_assign_awake_actors(
	void)
{
	long actor_index;

	for (actor_index = ai_clumps_halo2_next_awake_actor(NONE); actor_index != NONE;
		actor_index = ai_clumps_halo2_next_awake_actor(actor_index))
	{
		struct actor_halo2 *actor = actor_halo2_get(actor_index);
		long selected = NONE, clump_index;
		real best = 0.0f;

		for (clump_index = ai_clumps_halo2_next(NONE); clump_index != NONE; clump_index = ai_clumps_halo2_next(clump_index))
		{
			struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);

			if (clump->team == actor->team)
			{
				real score = ai_clumps_halo2_score_actor_fit(clump, actor);

				if (score > best)
				{
					best = score;
					selected = clump_index;
				}
			}
		}
		if (selected != NONE)
		{
			if (selected != actor->clump_index)
			{
				if (actor->clump_index != NONE)
				{
					ai_clumps_halo2_merge_knowledge(selected, actor->clump_index);
					ai_clumps_halo2_detach_member(actor->clump_index, actor_index);
				}
				ai_clumps_halo2_enroll_member(selected, actor_index);
			}
		}
		else
		{
			long created = ai_clumps_halo2_create(&actor->position, actor->team);

			if (created != NONE)
			{
				actor = actor_halo2_get(actor_index);
				if (actor->clump_index != NONE)
				{
					ai_clump_halo2_get(created)->center = actor->position;
					ai_clumps_halo2_merge_knowledge(created, actor->clump_index);
					ai_clumps_halo2_detach_member(actor->clump_index, actor_index);
				}
				ai_clumps_halo2_enroll_member(created, actor_index);
			}
		}
	}
}

/* K clump_enroll_member (@retail 0x269250): the actor into the clump (out
of any other first); it keeps its noticed references whose object the
clump has a prop of, drops the rest, and gets references to the other
props as room allows. An awake actor wakes the clump; a cleanup mark marks
it */
void ai_clumps_halo2_enroll_member(
	long clump_index,
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	struct ai_clumps_halo2_iterator nodes, props;
	struct ai_prop_reference_halo2 *node;
	struct ai_prop_halo2 *prop;

	if (!actor || !clump)
		return;
	clump->member_count++;
	ai_clumps_halo2_prune_unnoticed_references(actor_index);
	actor->clump_index = clump_index;
	actor->next_clump_actor_index = clump->first_actor_index;
	clump->first_actor_index = actor_index;
	if (actor->is_awake && !clump->active)
	{
		clump->active = TRUE;
		clump->minimum_prop_priority = _prop_halo2_default_priority;
	}
	if (actor->is_cleanup_eligible)
		clump->has_marked_actors = TRUE;
	ai_clumps_halo2_begin_marks();
	nodes.index = NONE;
	nodes.next = actor->first_prop_ref_index;
	while ((node = ai_clumps_halo2_member_prop_next(&nodes)) != NULL)
	{
		long prop_index;

		ai_clumps_halo2_mark(node->object_index);
		prop_index = ai_clumps_halo2_find_prop_including_swarm(clump_index, node->object_index);
		if (prop_index != NONE)
		{
			long first;

			prop = ai_prop_halo2_get(prop_index);
			first = prop->first_ref_index;
			if (first != NONE)
				ai_prop_reference_halo2_get(first)->previous_for_prop = nodes.index;
			node->next_for_prop = first;
			prop->first_ref_index = nodes.index;
			node->prop_index = prop_index;
		}
		else
		{
			ai_clumps_halo2_unlink_actor_reference(nodes.index);
			if (node->tracking_index != NONE && ai_props_halo2_tracking_get(node->tracking_index))
				data_halo2_datum_delete(main_halo2_storage.trackings, node->tracking_index);
			data_halo2_datum_delete(main_halo2_storage.prop_refs, nodes.index);
		}
	}
	props.index = NONE;
	props.next = clump->first_prop;
	while ((prop = ai_clumps_halo2_next_prop(&props)) != NULL)
	{
		if (!ai_clumps_halo2_is_marked(prop->object_index))
		{
			long index;

			ai_clumps_halo2_mark(prop->object_index);
			index = ai_clumps_halo2_create_prop_reference(props.index);
			if (index != NONE)
			{
				struct ai_prop_halo2 *current = ai_prop_halo2_get(props.index);
				struct ai_prop_reference_halo2 *link = ai_prop_reference_halo2_get(index);
				long first = current->first_ref_index;

				if (first != NONE)
					ai_prop_reference_halo2_get(first)->previous_for_prop = index;
				link->next_for_prop = first;
				current->first_ref_index = index;
				link->prop_index = props.index;
				ai_clumps_halo2_link_actor_reference(actor_index, index);
			}
		}
	}
	object_search_marks_halo2.active = FALSE;
}

/* K clump_on_object_deleted (@retail 0x26ae30): the object's props freed
(a swarm mate would stand in: no swarms here), a deleted vehicle forgotten
by the props' observations and the tracking records; for an object other
than a unit the walk stops after the first prop changed in each clump */
void ai_clumps_halo2_on_object_deleted(
	long object_index)
{
	short type = ai_clumps_halo2_object_type(object_index);
	boolean is_unit = type != NONE && (OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_UNIT_MASK) != 0;
	long clump_index;

	for (clump_index = ai_clumps_halo2_next(NONE); clump_index != NONE; clump_index = ai_clumps_halo2_next(clump_index))
	{
		struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
		struct ai_clumps_halo2_iterator props;
		struct ai_prop_halo2 *prop;
		boolean changed = FALSE;

		props.index = NONE;
		props.next = clump->first_prop;
		while ((prop = ai_clumps_halo2_next_prop(&props)) != NULL)
		{
			if (prop->object_index == object_index)
			{
				changed = TRUE;
				ai_clumps_halo2_release_prop(clump, props.index);
				prop = NULL;
			}
			else if (prop->observation.vehicle_index == object_index)
			{
				prop->observation.vehicle_index = NONE;
				prop->observation.drives_collision_hazard = FALSE;
				prop->observation.is_vehicle_gunner = FALSE;
			}
			if (changed && !is_unit)
				break;
		}
	}
	if (type == _object_halo2_vehicle && main_halo2_storage.trackings && main_halo2_storage.trackings->valid)
	{
		long tracking_index;

		for (tracking_index = data_halo2_next_index(main_halo2_storage.trackings, NONE); tracking_index != NONE;
			tracking_index = data_halo2_next_index(main_halo2_storage.trackings, tracking_index))
		{
			struct ai_prop_tracking_halo2 *tracking = ai_props_halo2_tracking_get(tracking_index);

			if (tracking && tracking->observation.vehicle_index == object_index)
				tracking->observation.vehicle_index = NONE;
		}
	}
}

/* K clump_refresh_prop_states (@retail 0x26a210): a unit's ignored flag
and (for a hostile one) its target bonus copied to its prop; a perceived
prop of a shared observation sampled */
static void ai_clumps_halo2_refresh_prop_states(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	struct ai_clumps_halo2_iterator iterator;
	struct ai_prop_halo2 *prop;

	iterator.index = NONE;
	iterator.next = clump->first_prop;
	while ((prop = ai_clumps_halo2_next_prop(&iterator)) != NULL)
	{
		long object_index = prop->object_index;
		short type = ai_clumps_halo2_object_type(object_index);

		if (type != NONE && (OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_UNIT_MASK))
		{
			struct unit_halo2 *unit = unit_halo2_get(object_index);

			prop->is_ignored = (unit->state_flags >> _ai_clumps_halo2_unit_ignored_by_ai_bit) & 1;
			if (prop->is_hostile)
				prop->observation.has_target_priority_bonus =
					(unit->state_flags >> _ai_clumps_halo2_unit_target_priority_bonus_bit) & 1;
		}
		if (ai_prop_types_halo2[prop->type].observation_mode == _prop_halo2_shared_observation &&
			prop->awareness_state == _prop_halo2_perceived)
			ai_actors_halo2_sample_object(object_index, &prop->observation, NONE);
	}
}

/* K clump_prop_compare_priority (@retail 0x269da0): higher first, an old
prop before a new one of the same priority; every other pair gives 1, as
K's */
static int ai_clumps_halo2_compare_priority(
	void const *first,
	void const *second)
{
	struct ai_clumps_halo2_candidate const *left = first;
	struct ai_clumps_halo2_candidate const *right = second;

	if (left->priority > right->priority)
		return -1;
	if (left->priority >= right->priority && left->prop_index != NONE && right->prop_index == NONE)
		return -1;
	return 1;
}

/* the sort of K's qsort call (ours: an insertion sort with K's comparison,
so the order is the same on every host; the C library's qsort may order
the ties K's comparison leaves open differently) */
static void ai_clumps_halo2_sort_candidates(
	struct ai_clumps_halo2_candidate *candidates,
	short count)
{
	short i;

	for (i = 1; i < count; i++)
	{
		struct ai_clumps_halo2_candidate key = candidates[i];
		short j = i - 1;

		while (j >= 0 && ai_clumps_halo2_compare_priority(&key, &candidates[j]) < 0)
		{
			candidates[j + 1] = candidates[j];
			j--;
		}
		candidates[j + 1] = key;
	}
}

/* K clump_update_prop_list (@retail 0x269870): the props the clump keeps or
adds, by priority: the existing ones rescored (those below the minimum
freed), new ones looked for among the objects in a cluster a member can
see (or in no cluster), the regular places filled first and the rest kept
for high priorities; the props that lost their place freed */
static void ai_clumps_halo2_update_prop_list(
	long clump_index)
{
	struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
	unsigned char *structure = ai_clumps_halo2_structure();
	struct tag_block_halo2 *visibility_block = structure ?
		(struct tag_block_halo2 *)(structure + AI_CLUMPS_HALO2_STRUCTURE_CLUSTER_VISIBILITY) : NULL;
	long cluster_count = structure ? ((struct tag_block_halo2 *)(structure + AI_CLUMPS_HALO2_STRUCTURE_CLUSTERS))->count : 0;
	long row_words = (cluster_count + AI_CLUMPS_HALO2_CLUSTER_BIT_MASK) >> AI_CLUMPS_HALO2_CLUSTER_WORD_SHIFT;
	unsigned long const *visibility = visibility_block && visibility_block->count >= row_words * cluster_count &&
		row_words <= AI_CLUMPS_HALO2_CLUSTER_MASK_WORDS ? TAG_BLOCK_HALO2_GET(visibility_block, 0, unsigned long) : NULL;
	unsigned long clusters[AI_CLUMPS_HALO2_CLUSTER_MASK_WORDS];
	struct ai_clumps_halo2_candidate candidates[AI_CLUMPS_HALO2_CANDIDATE_LIMIT];
	struct ai_clumps_halo2_iterator actors, props;
	struct actor_halo2 *actor;
	struct ai_prop_halo2 *prop;
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	real distance = AI_CLUMPS_HALO2_DEFAULT_RANGE;
	short count = 0, cursor = 0, selected = 0;
	long object_index;

	/* the distance penalty's scale: the longest forward sight, at least 50 */
	actors.index = NONE;
	actors.next = clump->first_actor_index;
	while ((actor = ai_clumps_halo2_next_actor(&actors)) != NULL)
	{
		struct character_perception_halo2 *settings = character_halo2_block(actor->character_index,
			offsetof(struct character_definition_halo2, perception), sizeof(struct character_perception_halo2), 0);

		if (settings && settings->forward_range > distance)
			distance = settings->forward_range;
	}
	clump->prop_priority_range = distance;
	/* the clusters any member can see */
	memset(clusters, 0, sizeof(clusters));
	actors.index = NONE;
	actors.next = clump->first_actor_index;
	while ((actor = ai_clumps_halo2_next_actor(&actors)) != NULL)
	{
		short cluster = actor->object_location.cluster_index;

		if (cluster >= 0 && cluster < cluster_count)
		{
			long word;

			if (visibility)
			{
				for (word = 0; word < row_words; word++)
					clusters[word] |= visibility[row_words * cluster + word];
			}
		}
		else
		{
			actor->object_location.leaf_index = NONE;
			actor->object_location.cluster_index = NONE;
			actor->object_location.bsp_index = (short)cache_files_halo2_loaded_structure_index();
		}
	}
	/* the clump's own units left out */
	ai_clumps_halo2_begin_marks();
	actors.index = NONE;
	actors.next = clump->first_actor_index;
	while ((actor = ai_clumps_halo2_next_actor(&actors)) != NULL)
	{
		/* (a swarm's creatures: no swarms here) */
		if (actor->unit_index != NONE)
			ai_clumps_halo2_mark(actor->unit_index);
	}
	/* the existing props rescored first */
	props.index = NONE;
	props.next = clump->first_prop;
	while ((prop = ai_clumps_halo2_next_prop(&props)) != NULL)
	{
		if (ai_clumps_halo2_score_prop_candidate(prop->object_index, clump, props.index, &candidates[count], FALSE) <
			clump->minimum_prop_priority)
			ai_clumps_halo2_release_prop(clump, props.index);
		else
			++count;
	}
	/* each walk starts at an object in a visible cluster or none (K's
	console reads NONE as visible too) */
	for (object_index = headers && headers->valid ? data_halo2_next_index(headers, NONE) : NONE; object_index != NONE;
		object_index = data_halo2_next_index(headers, object_index))
	{
		struct object_halo2_header const *header = object_halo2_header_get(object_index);
		struct object_halo2 *object;
		short cluster;

		if (!header || !(OBJECT_HALO2_TYPE_BIT(header->type) & (OBJECT_HALO2_UNIT_MASK |
			OBJECT_HALO2_TYPE_BIT(_object_halo2_projectile) | OBJECT_HALO2_TYPE_BIT(_object_halo2_creature))))
			continue;
		object = object_halo2_get(object_index);
		cluster = object->cluster_index;
		if (cluster == NONE || (cluster >= 0 && (cluster >> AI_CLUMPS_HALO2_CLUSTER_WORD_SHIFT) < AI_CLUMPS_HALO2_CLUSTER_MASK_WORDS &&
			(clusters[cluster >> AI_CLUMPS_HALO2_CLUSTER_WORD_SHIFT] & (1UL << (cluster & AI_CLUMPS_HALO2_CLUSTER_BIT_MASK)))))
			ai_clumps_halo2_collect_prop_candidates(object_index, clump, candidates, &count);
	}
	object_search_marks_halo2.active = FALSE;
	/* the regular places first, the rest for high priorities */
	ai_clumps_halo2_sort_candidates(candidates, count);
	while (selected < AI_HALO2_CLUMP_PROP_LIMIT && cursor < count)
	{
		struct ai_clumps_halo2_candidate *candidate = &candidates[cursor];

		if (candidate->priority < _prop_halo2_high_priority && selected >= AI_CLUMPS_HALO2_REGULAR_PROP_LIMIT)
			break;
		if (candidate->prop_index == NONE)
		{
			long index = ai_clumps_halo2_prop_allocate(clump, candidate->priority);

			if (index != NONE)
			{
				ai_clumps_halo2_prop_initialize(ai_prop_halo2_get(index), candidate->type, candidate->object_index, clump,
					candidate->priority);
				ai_clumps_halo2_share_object_with_members(clump, index);
				++selected;
			}
		}
		else
		{
			struct ai_prop_halo2 *existing = ai_prop_halo2_get(candidate->prop_index);

			if (existing)
			{
				existing->shared_priority = candidate->priority;
				/* on a type change, a type shared at once samples the object;
				one shared on notice needs a reference at perceived or more
				(its observation if tracked, else the clump samples) */
				if (existing->type != candidate->type)
				{
					struct ai_observation_halo2 *observation = NULL;
					short sharing_mode = ai_prop_types_halo2[candidate->type].awareness_sharing_mode;
					boolean share = TRUE;

					if (sharing_mode != _prop_halo2_share_immediately)
					{
						share = FALSE;
						if (sharing_mode == _prop_halo2_share_on_notice)
						{
							struct ai_clumps_halo2_iterator nodes;
							struct ai_prop_reference_halo2 *node;

							nodes.index = NONE;
							nodes.next = existing->first_ref_index;
							while ((node = ai_clumps_halo2_next_node(&nodes)) != NULL)
							{
								if (node->state >= _prop_halo2_perceived)
								{
									if (node->tracking_index != NONE)
										observation = ai_props_halo2_tracked_observation(nodes.index);
									share = TRUE;
									break;
								}
							}
						}
					}
					if (share)
					{
						existing->awareness_state = _prop_halo2_perceived;
						if (observation)
							existing->observation = *observation;
						else
							ai_actors_halo2_sample_object(existing->object_index, &existing->observation, NONE);
					}
					existing->type = candidate->type;
				}
				++selected;
			}
		}
		++cursor;
	}
	while (cursor < count)
	{
		long index = candidates[cursor].prop_index;

		if (index != NONE && ai_prop_halo2_get(index))
			ai_clumps_halo2_release_prop(clump, index);
		++cursor;
	}
}

/* K ai_on_object_deleted (ai_object_deletion.cpp @retail 0x1c9f30), the
parts that exist: a unit, creature or object that had a prop gets the
clumps' cleanup, and a deleted unit is forgotten as the tracking records'
vehicle. (K also frees the unit's actor here: ours releases it on the
actors' next update; the dialogue, the simulation's actor slot and the
vehicles' squads come with their systems) */
void ai_halo2_on_object_deleted(
	long object_index)
{
	struct object_halo2 *object = ai_clumps_halo2_object_try_get(object_index);
	short type = ai_clumps_halo2_object_type(object_index);
	unsigned long type_bit;

	if (!ai_clumps_halo2_ai_active() || !object || type == NONE)
		return;
	type_bit = OBJECT_HALO2_TYPE_BIT(type);
	if ((type_bit & (OBJECT_HALO2_UNIT_MASK | OBJECT_HALO2_TYPE_BIT(_object_halo2_creature))) ||
		(object->ai_flags & AI_CLUMPS_HALO2_OBJECT_HAD_PROP_FLAG))
	{
		ai_clumps_halo2_on_object_deleted(object_index);
		if ((type_bit & OBJECT_HALO2_UNIT_MASK) && main_halo2_storage.trackings && main_halo2_storage.trackings->valid)
		{
			long tracking_index;

			for (tracking_index = data_halo2_next_index(main_halo2_storage.trackings, NONE); tracking_index != NONE;
				tracking_index = data_halo2_next_index(main_halo2_storage.trackings, tracking_index))
			{
				struct ai_prop_tracking_halo2 *tracking = ai_props_halo2_tracking_get(tracking_index);

				if (tracking && tracking->observation.vehicle_index == object_index)
				{
					tracking->observation.vehicle_index = NONE;
					tracking->observation.drives_collision_hazard = FALSE;
					tracking->observation.is_vehicle_gunner = FALSE;
				}
			}
		}
	}
}

#endif
