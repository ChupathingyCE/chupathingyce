/*
AI_HALO2.C

Halo 2's AI (ai_halo2.h): its records in the game state, its row of the
subsystem table, the tick, the actors' records and the character tag's
lookups. Halo 1's AI (the rest of source/ai) is untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/ai/ai.cpp
(ai_allocate_game_state, ai_reset_map_state, ai_dispose_from_old_map,
ai_globals_initialize_for_new_map, ai_player_add, actor_create),
K/src/ai/ai_tick.cpp (ai_run_tick), K/src/ai/character_tag_accessors.cpp;
each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cache/cache_files_halo2.h"
#include "ai/ai_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "memory/data_halo2.h"
#include "saved games/game_state_halo2.h"
#include "main/main_halo2.h"
#include "tag_files/tag_groups.h"
#include "units/units_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K fixed_hash_table_allocate: 0x3C, 0x400 buckets, 0x100 nodes of 4 + 0xC */
	AI_HALO2_FIRING_POSITION_OWNERS_SIZE = 0x3C + 0x400 * 4 + 0x100 * (4 + 0xC),
	/* K k_ai_trigger_latched_flags_size, k_ai_scene_started_flags_size */
	AI_HALO2_TRIGGER_FLAGS_SIZE = 0x20,
	AI_HALO2_SCENE_FLAGS_SIZE = 0x10,
	AI_HALO2_VOCALIZATION_QUEUE_SIZE = 0x7DC,
	AI_HALO2_ASSAULT_SIZE = 0x24,
/* K character_tag_accessors.cpp: how far up the parents a lookup goes */
	AI_HALO2_CHARACTER_PARENT_LIMIT = 16,
};

/* ---------- globals */

static struct ai_halo2_statistics ai_halo2_counts;

/* ---------- private code */

static struct ai_globals_halo2 *ai_halo2_globals(void)
{
	return (struct ai_globals_halo2 *)main_halo2_storage.ai_globals;
}

static struct ai_player_halo2 *ai_halo2_players(void)
{
	return (struct ai_player_halo2 *)main_halo2_storage.ai_players;
}

/* K ai_players_reset (@retail 0x1c7fe0) */
static void ai_halo2_players_reset(
	void)
{
	struct ai_player_halo2 *players = ai_halo2_players();
	long i;

	for (i = 0; players && i < AI_HALO2_PLAYER_COUNT; i++)
	{
		players[i].player_index = NONE;
		players[i].reserved_vehicle_index = NONE;
		players[i].seat_reservation_ticks = 0;
	}
}

/* K ai_player_add (@retail 0x1c80f0): a campaign player gets the first free
record */
static void ai_halo2_player_add(
	long player_index)
{
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct ai_player_halo2 *players = ai_halo2_players();
	boolean added = FALSE;
	long i;

	if (!game || !players || game->options.game_mode != _main_halo2_game_mode_campaign_level)
		return;
	for (i = 0; i < AI_HALO2_PLAYER_COUNT; i++)
	{
		struct ai_player_halo2 *player = &players[i];

		if (player->player_index == NONE && !added)
		{
			memset(player, 0, sizeof(*player));
			player->player_index = player_index;
			player->reserved_vehicle_index = NONE;
			player->reserved_seat_index = NONE;
			player->seat_reservation_ticks = 0;
			added = TRUE;
		}
	}
}

/* K ai_globals_initialize_for_new_map (@retail 0x1c8010): the AI, grenades
and speech on, the players' records again; the AI stays inactive until the
map's setup ends */
static void ai_halo2_globals_initialize_for_new_map(
	void)
{
	struct ai_globals_halo2 *globals = ai_halo2_globals();
	long player_index = NONE;
	long i;

	memset(globals, 0, sizeof(*globals));
	globals->enabled = TRUE;
	globals->was_enabled = TRUE;
	globals->first_unassigned_actor_index = NONE;
	globals->grenades_enabled = TRUE;
	globals->vocalizations_enabled = TRUE;
	globals->last_spawn_selection = NONE;
	globals->last_player_shot_time = NONE;
	for (i = 0; i < 6; i++)
		globals->unused_index_pairs[i] = NONE;
	ai_halo2_players_reset();
	if (main_halo2_storage.players)
	{
		while ((player_index = data_halo2_next_index(main_halo2_storage.players, player_index)) != NONE)
			ai_halo2_player_add(player_index);
	}
}

/* K ai_pool_reset */
static void ai_halo2_pool_reset(
	struct data_halo2_array *data)
{
	if (!data)
		return;
	data_halo2_make_valid(data);
	data_halo2_delete_all(data);
}

static void ai_halo2_pool_invalidate(
	struct data_halo2_array *data)
{
	if (data)
		data->valid = FALSE;
}

/* ---------- public code */

/* K ai_allocate_game_state (ai.cpp @retail 0x1c7790), in its order: the
AI's globals (cleared) and the Xbox's two AI players (K ai_players_reset
@retail 0x1c7fe0: no player, no vehicle; K's PC port keeps two more outside
the checksum, the Xbox has none), the actors (K actor_storage_initialize
@retail 0x1dfae0) with their path bindings and firing-position owners (a
fixed hash table: its header and links come with the AI), the swarms and
their spawn slots (K swarm.cpp @retail 0x28d930), the props (K
prop_pools_initialize @retail 0x25c170), the squads (K
squad_storage_initialize @retail 0x200930), the trigger flags, clumps,
joint states, dynamic firing points, command scripts (K command_scripts.cpp
@retail 0x257d00), the vocalization queues (K vocalization_queue.cpp
@retail 0x20b930), the scene flags, flocks and assault state */
void ai_halo2_allocate_game_state(
	void)
{
	struct ai_player_halo2 *players;
	long i;

	main_halo2_storage.ai_globals = game_state_halo2_reserve_block("ai globals", NULL, AI_HALO2_GLOBALS_SIZE);
	players = game_state_halo2_reserve_block("ai players", NULL, AI_HALO2_PLAYER_COUNT * AI_HALO2_PLAYER_SIZE);
	main_halo2_storage.ai_players = players;
	if (main_halo2_storage.ai_globals)
		memset(main_halo2_storage.ai_globals, 0, AI_HALO2_GLOBALS_SIZE);
	for (i = 0; players && i < AI_HALO2_PLAYER_COUNT; i++)
	{
		players[i].player_index = NONE;
		players[i].reserved_vehicle_index = NONE;
		players[i].seat_reservation_ticks = 0;
	}
	main_halo2_storage.actors = data_halo2_new("actor", AI_HALO2_MAXIMUM_ACTORS, AI_HALO2_ACTOR_SIZE, 0);
	main_halo2_storage.ai_path_bindings = game_state_halo2_reserve_block(NULL, NULL, 100 * 0x10);
	main_halo2_storage.ai_firing_position_owners = game_state_halo2_reserve_block("actor firing-position owners", NULL,
		AI_HALO2_FIRING_POSITION_OWNERS_SIZE);
	main_halo2_storage.swarms = data_halo2_new("swarm", 32, 0x34, 0);
	main_halo2_storage.swarm_spawn_slots = game_state_halo2_reserve_block(NULL, NULL, 5 * 0x50);
	main_halo2_storage.props = data_halo2_new("prop", AI_HALO2_MAXIMUM_PROPS, AI_HALO2_PROP_SIZE, 0);
	main_halo2_storage.prop_refs = data_halo2_new("prop_ref", AI_HALO2_MAXIMUM_PROP_REFERENCES,
		AI_HALO2_PROP_REFERENCE_SIZE, 0);
	main_halo2_storage.trackings = data_halo2_new("tracking", AI_HALO2_MAXIMUM_TRACKINGS, AI_HALO2_TRACKING_SIZE, 0);
	main_halo2_storage.squads = data_halo2_new("squad", AI_HALO2_MAXIMUM_SQUADS, AI_HALO2_SQUAD_SIZE, 0);
	main_halo2_storage.squad_groups = data_halo2_new("squad group", AI_HALO2_MAXIMUM_SQUAD_GROUPS,
		AI_HALO2_SQUAD_GROUP_SIZE, 0);
	main_halo2_storage.ai_trigger_flags = game_state_halo2_reserve_block("ai 5044cc", NULL, AI_HALO2_TRIGGER_FLAGS_SIZE);
	main_halo2_storage.clumps = data_halo2_new("clump", 20, 0x50, 0);
	main_halo2_storage.joint_states = data_halo2_new("joint state", 20, 0xBC, 0);
	main_halo2_storage.dynamic_firing_points = data_halo2_new("dynamic firing points", 15, 0x484, 0);
	main_halo2_storage.command_scripts = data_halo2_new("command scripts", 0x28, 0xD4, 0);
	main_halo2_storage.joint_command_scripts = data_halo2_new("joint command scripts", 10, 0x8C, 0);
	main_halo2_storage.vocalization_queues = game_state_halo2_reserve_block(NULL, NULL,
		2 * AI_HALO2_VOCALIZATION_QUEUE_SIZE);
	main_halo2_storage.vocalization_records = data_halo2_new("vocalization records", 15, 0x54, 0);
	main_halo2_storage.ai_scene_flags = game_state_halo2_reserve_block("ai 5044d0", NULL, AI_HALO2_SCENE_FLAGS_SIZE);
	main_halo2_storage.flocks = data_halo2_new("flocks", 10, 0x28, 0);
	main_halo2_storage.ai_assault = game_state_halo2_reserve_block("ai 5047f4", NULL, AI_HALO2_ASSAULT_SIZE);
}

/* K ai_reset_map_state (ai.cpp @retail 0x1c79e0): a new map's AI, off in
multiplayer. The firing-position owners' table, the vocalization queues,
the flocks' map storage and the assault come with their systems: their
blocks are cleared */
/* (ours) the structure BSP the path bindings were built for: Kirk builds
them as a BSP starts (K ai_initialize_for_new_structure_bsp,
ai_bsp_initialization.cpp), here on the AI's first tick in it, once its
objects are placed */
static long ai_halo2_bindings_bsp_index = NONE;

void ai_halo2_map_begin(
	void)
{
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct ai_globals_halo2 *globals = ai_halo2_globals();

	memset(&ai_halo2_counts, 0, sizeof(ai_halo2_counts));
	ai_halo2_bindings_bsp_index = NONE;
	if (!game || !globals)
		return;
	if (game->options.game_mode == _main_halo2_game_mode_multiplayer)
	{
		globals->active = FALSE;
		return;
	}
	ai_halo2_globals_initialize_for_new_map();
	ai_halo2_pool_reset(main_halo2_storage.actors);
	if (main_halo2_storage.ai_firing_position_owners)
	{
		memset(main_halo2_storage.ai_firing_position_owners, 0, AI_HALO2_FIRING_POSITION_OWNERS_SIZE);
		ai_firing_positions_halo2_initialize();
	}
	ai_halo2_pool_reset(main_halo2_storage.swarms);
	ai_halo2_pool_reset(main_halo2_storage.props);
	ai_halo2_pool_reset(main_halo2_storage.prop_refs);
	ai_halo2_pool_reset(main_halo2_storage.trackings);
	ai_squads_halo2_load_scenario();
	if (main_halo2_storage.ai_trigger_flags)
		memset(main_halo2_storage.ai_trigger_flags, 0, AI_HALO2_TRIGGER_FLAGS_SIZE);
	ai_halo2_pool_reset(main_halo2_storage.clumps);
	ai_halo2_pool_reset(main_halo2_storage.joint_states);
	ai_halo2_pool_reset(main_halo2_storage.dynamic_firing_points);
	ai_halo2_pool_reset(main_halo2_storage.command_scripts);
	ai_halo2_pool_reset(main_halo2_storage.joint_command_scripts);
	if (main_halo2_storage.vocalization_queues)
		memset(main_halo2_storage.vocalization_queues, 0, 2 * AI_HALO2_VOCALIZATION_QUEUE_SIZE);
	if (main_halo2_storage.ai_scene_flags)
		memset(main_halo2_storage.ai_scene_flags, 0, AI_HALO2_SCENE_FLAGS_SIZE);
	ai_halo2_pool_reset(main_halo2_storage.flocks);
	if (main_halo2_storage.ai_assault)
		memset(main_halo2_storage.ai_assault, 0, AI_HALO2_ASSAULT_SIZE);
	globals->projectile_history_tail = 0;
	globals->projectile_history_head = 0;
	memset(globals->projectile_history_events, 0, sizeof(globals->projectile_history_events));
	globals->active = TRUE;
}

/* K ai_dispose_from_old_map (ai.cpp @retail 0x1c7b20): the pools closed.
(The swarms' creatures and the flocks come with them) */
void ai_halo2_map_end(
	void)
{
	struct ai_globals_halo2 *globals = ai_halo2_globals();

	if (!globals || !globals->active)
		return;
	ai_halo2_pool_invalidate(main_halo2_storage.squads);
	ai_halo2_pool_invalidate(main_halo2_storage.squad_groups);
	ai_halo2_pool_invalidate(main_halo2_storage.clumps);
	ai_halo2_pool_invalidate(main_halo2_storage.joint_states);
	ai_halo2_pool_invalidate(main_halo2_storage.command_scripts);
	ai_halo2_pool_invalidate(main_halo2_storage.joint_command_scripts);
	ai_halo2_pool_invalidate(main_halo2_storage.dynamic_firing_points);
	ai_halo2_pool_invalidate(main_halo2_storage.props);
	ai_halo2_pool_invalidate(main_halo2_storage.prop_refs);
	ai_halo2_pool_invalidate(main_halo2_storage.trackings);
	ai_halo2_pool_invalidate(main_halo2_storage.actors);
	ai_halo2_pool_invalidate(main_halo2_storage.vocalization_records);
	globals->active = FALSE;
	ai_actors_halo2_trace_close();
}

/* K ai_run_tick (ai_tick.cpp @retail 0x1c83c0), the parts that exist: the
squads, the clumps, then the actors. (The players' vehicles, speech and
flocks come with their systems; a distributed client's AI comes with the
network's) */
void ai_halo2_run_tick(
	void)
{
	struct ai_globals_halo2 *globals = ai_halo2_globals();
	struct main_halo2_game_time *time = main_halo2_game_time();

	if (!globals || !globals->active)
		return;
	{
		long bsp_index = cache_files_halo2_loaded_structure_index();

		if (bsp_index != ai_halo2_bindings_bsp_index)
		{
			ai_path_halo2_bind_objects_to_bsp((short)bsp_index);
			ai_path_halo2_rebuild_node_bindings();
			ai_halo2_bindings_bsp_index = bsp_index;
		}
	}
	if (globals->enabled)
	{
		if (globals->vocalization_silence_ticks > 0)
			globals->vocalization_silence_ticks--;
		ai_squads_halo2_update_all();
		ai_clumps_halo2_update_all();
		ai_actors_halo2_update_all();
		globals->was_enabled = TRUE;
	}
	else if (globals->was_enabled)
	{
		ai_actors_halo2_on_ai_disabled();
		globals->was_enabled = FALSE;
	}
	if (time)
		ai_actors_halo2_trace_tick(time->game_time);
}

struct actor_halo2 *actor_halo2_get(
	long actor_index)
{
	if (actor_index == NONE || !main_halo2_storage.actors || !main_halo2_storage.actors->valid)
		return NULL;
	return data_halo2_datum_get(main_halo2_storage.actors, actor_index);
}

struct squad_halo2 *squad_halo2_get(
	long squad_index)
{
	if (squad_index == NONE || !main_halo2_storage.squads || !main_halo2_storage.squads->valid)
		return NULL;
	return data_halo2_datum_get_absolute(main_halo2_storage.squads, squad_index & AI_INDEX_HALO2_VALUE_MASK);
}

struct ai_prop_reference_halo2 *ai_prop_reference_halo2_get(
	long prop_ref_index)
{
	if (prop_ref_index == NONE || !main_halo2_storage.prop_refs || !main_halo2_storage.prop_refs->valid)
		return NULL;
	return data_halo2_datum_get(main_halo2_storage.prop_refs, prop_ref_index);
}

struct ai_prop_halo2 *ai_prop_halo2_get(
	long prop_index)
{
	if (prop_index == NONE || !main_halo2_storage.props || !main_halo2_storage.props->valid)
		return NULL;
	return data_halo2_datum_get(main_halo2_storage.props, prop_index);
}

/* K actor_create (ai.cpp @retail 0x1dfb90): an actor of the character, with
no unit or squad yet, at baseline alertness, its behavior stack at the root.
(The assault's count comes with the assault) */
long actor_halo2_create(
	long character_index)
{
	struct character_general_halo2 *general = character_halo2_general_settings(character_index);
	struct main_halo2_game_time *time = main_halo2_game_time();
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct actor_halo2 *actor;
	long actor_index, i;

	if (character_index == NONE || !general || !main_halo2_storage.actors)
		return NONE;
	actor_index = data_halo2_datum_new(main_halo2_storage.actors);
	actor = actor_halo2_get(actor_index);
	if (!actor)
		return NONE;
	actor->character_index = character_index;
	actor->is_swarm = (general->flags >> _character_halo2_swarm_bit) & 1;
	actor->behavior_class = general->type;
	actor->unit_index = NONE;
	actor->swarm_index = NONE;
	actor->squad_index = NONE;
	actor->return_squad_index = NONE;
	actor->intended_squad_index = NONE;
	actor->reassignment_ticks = NONE;
	actor->needs_reactivation = 1;
	actor->deactivation_time = NONE;
	actor->last_active_cluster_time = NONE;
	actor->next_actor_index = NONE;
	actor->creation_time = time ? time->game_time : 0;
	actor->first_prop_ref_index = NONE;
	for (i = 0; i < (long)NUMBEROF(actor->tracked_prop_ref_indices); i++)
		actor->tracked_prop_ref_indices[i] = NONE;
	actor->bsp_index = game ? game->active_bsp_index : NONE;
	actor->clump_index = NONE;
	actor->highest_threat_prop_ref_index = NONE;
	actor->claimed_firing_position.entry_index = NONE;
	actor->claimed_firing_position.block_or_type = NONE;
	actor->dynamic_firing_points_index = NONE;
	actor->dynamic_firing_set_owner_index = NONE;
	actor->dynamic_firing_set_failed_update_ticks = NONE;
	actor->position_history_index = AI_HALO2_FIRING_POSITION_HISTORY_COUNT - 1;
	for (i = 0; i < AI_HALO2_FIRING_POSITION_HISTORY_COUNT; i++)
		memset(actor->firing_position_history[i], 0xFF, 4);
	actor->activity_mode = _actor_halo2_activity_intermediate;
	actor->alert_state = _actor_halo2_alert_baseline;
	actor->flying = (general->flags >> _character_halo2_flying_bit) & 1;
	memset(actor->slots, 0, sizeof(actor->slots));
	for (i = 0; i < AI_HALO2_SLOT_STACK_DEPTH; i++)
	{
		actor->slots[i].type = NONE;
		actor->slots[i].time = NONE;
	}
	actor->deepest_slot_index = NONE;
	/* K actor_behavior_start_at_level: the root at the top */
	actor->slots[0].type = actor->is_swarm ? NONE : _behavior_halo2_top;
	actor->slots[0].state = _slot_halo2_running;
	actor->slots[0].child_index = NONE;
	actor->slots[0].time = actor->creation_time;
	actor->deepest_slot_index = 0;
	for (i = 0; i < AI_HALO2_CHILD_TIMER_COUNT; i++)
		actor->times[i] = NONE;
	for (i = 0; i < AI_HALO2_SLOT_REQUEST_COUNT; i++)
		actor->behavior_requests[i].type = NONE;
	for (i = 0; i < AI_HALO2_JOINT_INVITATION_COUNT; i++)
		actor->joint_invitations[i].type = NONE;
	actor->first_command_script_index = NONE;
	actor->active_command_script_index = NONE;
	actor->path_location_sector_index = NONE;
	actor->vehicle_index = NONE;
	actor->weapon_holder_index = NONE;
	memset(&actor->felt_threat, 0, offsetof(struct actor_halo2, can_reuse_firing_position) -
		offsetof(struct actor_halo2, felt_threat));
	actor->last_vehicle_charge_time = NONE;
	actor->blocking_object_index = NONE;
	actor->obstacle_action = NONE;
	actor->firing_state = _actor_halo2_firing_initial_delay;
	actor->moved_during_burst_flag = 1;
	actor->perch_expiration_time = NONE;
	actor->burst_start_time = NONE;
	actor->target_prop_ref_index = NONE;
	actor->last_throw_time = NONE;
	actor->grenade_target_prop_ref_index = NONE;
	actor->firing_pattern_blend = 1.0f;
	actor->idle_animation_timer = NONE;
	actor->aiming_direction.i = actor->reference_facing.i = actor->looking_direction.i = 1.0f;
	actor->aiming = 1;
	actor->last_jump_attempt_time = NONE;
	actor->current_target_prop_ref_index = NONE;
	actor->target_marker = NONE;
	actor->lost_contact_ticks = NONE;
	actor->threat_prop_ref_index = NONE;
	actor->sight_blocker_index = NONE;
	actor->last_vehicle_index = NONE;
	actor->last_seat_index = NONE;
	actor->vehicle_memory_ticks = NONE;
	actor->vehicle_exit_delay_ticks = (short)((time ? time->ticks_per_second : 30) * 10);
	actor->seat_reentry_delay_ticks = NONE;
	actor->last_casualty_time = NONE;
	actor->transition_object_index = NONE;
	actor->last_damage_callout_time = NONE;
	actor->watching_player_index = NONE;
	actor->attention_player_slot = NONE;
	return actor_index;
}

/* K actor_release_and_unlink, the parts that exist: out of its squad or
the unassigned list, its unit given back, its props' references freed */
void actor_halo2_release(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	long prop_ref_index;

	if (!actor)
		return;
	ai_movement_halo2_forget_routes(actor_index);
	if (actor->squad_index != NONE)
		ai_squads_halo2_remove_actor(actor_index);
	else
		ai_squads_halo2_remove_unassigned(actor_index);
	if (actor->unit_index != NONE)
	{
		struct unit_halo2 *unit = unit_halo2_get(actor->unit_index);

		if (unit && unit->actor_index == actor_index)
		{
			unit->actor_index = NONE;
			unit_halo2_set_active(actor->unit_index, FALSE);
		}
		actor->unit_index = NONE;
	}
	/* K actor_delete (actor_unit_management.cpp): out of its clump, its
	references and their tracking records freed, and the shared props no
	longer name it */
	if (actor->clump_index != NONE)
		ai_clumps_halo2_detach_member(actor->clump_index, actor_index);
	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
		long next;

		if (!reference)
			break;
		next = reference->next_index;
		ai_props_halo2_on_reference_removed(actor_index, prop_ref_index);
		if (reference->tracking_index != NONE && ai_props_halo2_tracking_get(reference->tracking_index))
			data_halo2_datum_delete(main_halo2_storage.trackings, reference->tracking_index);
		data_halo2_datum_delete(main_halo2_storage.prop_refs, prop_ref_index);
		prop_ref_index = next;
	}
	actor->first_prop_ref_index = NONE;
	if (main_halo2_storage.props && main_halo2_storage.props->valid)
	{
		long prop_index;

		for (prop_index = data_halo2_next_index(main_halo2_storage.props, NONE); prop_index != NONE;
			prop_index = data_halo2_next_index(main_halo2_storage.props, prop_index))
		{
			struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);

			if (prop->actor_index == actor_index)
				prop->actor_index = NONE;
		}
	}
	data_halo2_datum_delete(main_halo2_storage.actors, actor_index);
}

/* K character_tag_accessors.cpp (character_get_block and the getters that
use it): the character's block at block_offset, or its nearest parent's if
it is empty; the element at index, or NULL */
void *character_halo2_block(
	long character_index,
	long block_offset,
	long element_size,
	long index)
{
	long depth;

	for (depth = 0; character_index != NONE && depth < AI_HALO2_CHARACTER_PARENT_LIMIT; depth++)
	{
		struct character_definition_halo2 *character = tag_get(CHARACTER_HALO2_GROUP_TAG, character_index);
		struct tag_block_halo2 const *block;

		if (!character)
			return NULL;
		block = (struct tag_block_halo2 const *)((unsigned char const *)character + block_offset);
		if (block->count > 0)
			return tag_block_halo2_element(block, index, element_size);
		character_index = character->parent_index;
	}
	return NULL;
}

struct character_general_halo2 *character_halo2_general_settings(
	long character_index)
{
	return character_halo2_block(character_index, offsetof(struct character_definition_halo2, general_settings),
		sizeof(struct character_general_halo2), 0);
}

struct ai_halo2_statistics *ai_halo2_statistics(
	void)
{
	return &ai_halo2_counts;
}

void ai_halo2_log_state(
	void (*log_line)(char const *format, ...))
{
	struct ai_globals_halo2 *globals = ai_halo2_globals();
	struct ai_halo2_statistics const *counts = &ai_halo2_counts;
	long squads = main_halo2_storage.squads && main_halo2_storage.squads->valid ? main_halo2_storage.squads->actual_count : 0;
	long actors = main_halo2_storage.actors && main_halo2_storage.actors->valid ? main_halo2_storage.actors->actual_count : 0;
	long props = main_halo2_storage.props && main_halo2_storage.props->valid ? main_halo2_storage.props->actual_count : 0;

	if (!globals)
		return;
	log_line("halo2 ai: %s, %s, %ld squads, %ld actors (%d awake), %ld props", globals->active ? "active" : "inactive",
		globals->enabled ? "enabled" : "disabled", squads, actors, globals->awake_actor_count, props);
	log_line("halo2 ai: %ld squads spawned, %ld actors created (%ld failed), %ld weapons given, %ld sight checks "
		"(%ld traces), %ld noticed, %ld decisions, %ld behavior changes, %ld shots; waiting: %ld vehicles, %ld swarms, "
		"%ld weapons", counts->squads_spawned, counts->actors_created, counts->actors_failed, counts->weapons_given,
		counts->sight_checks, counts->sight_traces, counts->notices, counts->decisions, counts->behavior_changes,
		counts->shots_requested, counts->vehicles_waiting, counts->swarms_waiting, counts->weapons_waiting);
	log_line("halo2 ai: %ld firing-position searches, %ld claims, %ld paths planned (%ld failed), %ld ranged attacks "
		"refused", ai_firing_positions_halo2_search_count(), counts->firing_positions_claimed, counts->paths_planned,
		counts->path_failures, counts->ranged_attack_refusals);
	log_line("halo2 ai: %ld sectors, %ld path bindings, %ld path searches (%ld found, %ld nodes), %ld routes (%ld steps, "
		"%ld incomplete)", ai_path_halo2_sector_count(), ai_path_halo2_binding_count(), counts->path_searches,
		counts->path_searches_found, counts->path_search_nodes, counts->path_routes, counts->path_route_steps,
		counts->path_routes_incomplete);
	log_line("halo2 ai: %ld ranged attacks started, %ld hold positions started, %ld combat children ended",
		counts->ranged_attacks_started, counts->hold_positions_started, counts->combat_children_ended);
	ai_movement_halo2_count_open_routes();
	log_line("halo2 ai: %ld incomplete routes, %ld replanned (%ld reached their last step first), %ld failed; replanned "
		"ways: %ld arrived, %ld new goals, %ld actors gone; before a replan: %ld new goals, %ld actors gone; %ld open",
		counts->path_routes_incomplete, counts->routes_replanned, counts->routes_end_before_replan, counts->path_failures,
		counts->routes_replanned_arrived, counts->routes_replanned_new_goal, counts->routes_replanned_actor_gone,
		counts->routes_pending_new_goal, counts->routes_pending_actor_gone, counts->routes_open);
	log_line("halo2 ai: %ld cover edge checks, %ld cover edges; cover triggers: %ld pressure, %ld outmatched, %ld unreachable, %ld proximity; "
		"%ld cover groups, %ld takes of cover, %ld cover searches, %ld cover positions, %ld reached, %ld left, %ld exposed, "
		"%ld moves refused", counts->cover_edge_checks, counts->cover_edges_found, counts->cover_triggers[0], counts->cover_triggers[1],
		counts->cover_triggers[2], counts->cover_triggers[3], counts->cover_groups_started, counts->takes_cover_started,
		counts->cover_searches, counts->cover_positions_claimed, counts->cover_reached, counts->cover_left,
		counts->cover_exposed, counts->cover_moves_refused);
	log_line("halo2 ai: %ld trackings, %ld remembered, %ld target searches started, %ld track targets started, "
		"%ld searches finished", counts->trackings_allocated, counts->props_remembered, counts->target_searches_started,
		counts->track_targets_started, counts->searches_finished);
	log_line("halo2 ai: clumps: %ld created, %ld released, %ld regroups, %ld updates, %ld merges, %ld props shared, "
		"%ld released, %ld references, %ld first sightings; states entered: %ld idle, %ld postcombat, %ld alert, %ld combat; "
		"%ld tracking selections",
		counts->clumps_created, counts->clumps_released, counts->clump_regroups, counts->clump_updates, counts->clump_merges,
		counts->clump_props_shared, counts->clump_props_released, counts->clump_references_created,
		counts->clump_enemy_sightings, counts->clump_state_changes[0], counts->clump_state_changes[1],
		counts->clump_state_changes[2], counts->clump_state_changes[3], counts->tracking_selections);
	log_line("halo2 ai: grenades: %ld given, %ld trigger draws, %ld plans (%ld friends near, %ld no arc, %ld blocked; %ld traces, "
		"%ld friendly-fire blocks), %ld planned, %ld requested, %ld released", counts->grenades_given, counts->grenade_trigger_rolls,
		counts->grenade_plans, counts->grenade_friends_near, counts->grenade_trajectories_failed, counts->grenade_paths_blocked,
		counts->grenade_path_traces, counts->grenade_friendly_fire_blocks, counts->grenade_throws_planned,
		counts->grenade_throws_requested, counts->grenade_releases);
	if (main_halo2_storage.clumps && main_halo2_storage.clumps->valid)
	{
		long clump_index;

		for (clump_index = data_halo2_next_index(main_halo2_storage.clumps, NONE); clump_index != NONE;
			clump_index = data_halo2_next_index(main_halo2_storage.clumps, clump_index))
		{
			struct ai_clump_halo2 *clump = ai_clump_halo2_get(clump_index);
			long by_type[PROP_HALO2_TYPE_COUNT] = { 0 };
			long prop_index, references = 0;

			for (prop_index = clump->first_prop; prop_index != NONE;)
			{
				struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
				long node_index;

				if (!prop)
					break;
				if (prop->type >= 0 && prop->type < PROP_HALO2_TYPE_COUNT)
					by_type[prop->type]++;
				for (node_index = prop->first_ref_index; node_index != NONE;
					node_index = ai_prop_reference_halo2_get(node_index)->next_for_prop)
					references++;
				prop_index = prop->next_index;
			}
			log_line("halo2 ai: clump %ld team %d members %d state %d active %d props: %ld enemies, %ld allies, "
				"%ld projectiles, %ld vehicles, %ld enemy bodies, %ld ally bodies; %ld references", clump_index & 0xFFFF,
				clump->team, clump->member_count, clump->state, clump->active, by_type[_prop_halo2_enemy],
				by_type[_prop_halo2_ally], by_type[_prop_halo2_projectile], by_type[_prop_halo2_vehicle_without_actor],
				by_type[_prop_halo2_enemy_body], by_type[_prop_halo2_ally_body], references);
		}
	}
	{
		char text[256];
		long length = 0;
		short a, b;

		text[0] = 0;
		for (a = 0; a < GAME_ALLEGIANCES_HALO2_TEAM_COUNT; a++)
		{
			for (b = a + 1; b < GAME_ALLEGIANCES_HALO2_TEAM_COUNT; b++)
			{
				if (game_allegiances_halo2_team_alliance(a, b) && length < (long)sizeof(text) - 16)
					length += snprintf(text + length, sizeof(text) - length, " %d-%d%s", a, b,
						game_allegiances_halo2_team_hostile(a, b) ? " (broken)" : "");
			}
		}
		log_line("halo2 ai: alliances:%s", length ? text : " none");
	}
}

#endif
