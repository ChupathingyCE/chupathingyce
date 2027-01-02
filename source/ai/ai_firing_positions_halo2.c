/*
AI_FIRING_POSITIONS_HALO2.C

Halo 2's firing positions (ai_halo2.h): the places the scenario's zones
give a squad to fight from, which actor has claimed which (K's owners'
hash table in the game state), the four each actor remembers, and the
ranged attack's search for one: the candidates from the squad's order or
starting zone, the rules that score them, the ranking, the view from each
to the target in rank order, and the winner claimed and set as the
actor's movement goal.
What is ours until Kirk's pieces come (docs/halo2-engine.md "The AI"): the
clusters' visibility isn't tested before a trace, the
traces have no objects or fog (collision_bsp_halo2.h), and the rules that
need the sector traces (cover edges), the clumps' firing lines, the
dynamic firing points, flight and the cover pose wait with their systems.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/ai/fighting_places/firing_position_ownership.cpp,
firing_position_search.cpp, firing_position_selection.cpp,
firing_position_scoring.cpp, actor_firing_position_request.cpp,
actor_firing_position_selection.cpp, actor_firing_position_update.cpp;
K/src/ai/behaviors/actor_behavior_combat.cpp
(actor_lookup_engagement_limits); K/src/ai/ai_visibility_probes.cpp
(ai_rate_line_of_sight); K/src/base/fixed_hash_table.cpp and
K/src/base/array_sort.cpp (c_array_sorter::sort_4byte); each function
cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "cache/cache_files_halo2.h"
#include "cseries/xbox_address.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_markers_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "units/units_halo2.h"
#include "units/biped_definitions.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/string_ids_halo2.h"

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K ai.cpp: the owners' table */
	AI_FIRING_POSITIONS_HALO2_OWNER_BUCKETS = 0x400,
	AI_FIRING_POSITIONS_HALO2_OWNER_NODES = AI_HALO2_MAXIMUM_ACTORS,
	/* K actor_firing_position_request.h */
	AI_FIRING_POSITIONS_HALO2_MAXIMUM_CANDIDATES = 0x200,
	/* K actor_behavior_hold_position.h, K e_prop_threat_level, K actor_datum.h
	k_alert_hazard, K k_last_path_exclusion_mask (actor_movement.cpp) */
	AI_FIRING_POSITIONS_HALO2_HOLD_SWARM_MODE = 1,
	AI_FIRING_POSITIONS_HALO2_HOLD_DEFAULT_MODE = 3,
	AI_FIRING_POSITIONS_HALO2_HOLD_ALERT_FLAGS = 2,
	AI_FIRING_POSITIONS_HALO2_HOLD_QUIET_FLAGS = 0xFF,
	AI_FIRING_POSITIONS_HALO2_THREAT_SEARCH_COMPLETE = 2,
	AI_FIRING_POSITIONS_HALO2_ALERT_HAZARD = 2,
	AI_FIRING_POSITIONS_HALO2_LAST_PATH_EXCLUSION_MASK = 32,
	AI_FIRING_POSITIONS_HALO2_STEER_FORWARD_FLIGHT = 4, /* K e_actor_steering_mode */
	/* K k_isolated_search_minimum_nodes (firing_position_selection.cpp) */
	AI_FIRING_POSITIONS_HALO2_ISOLATED_SEARCH_MINIMUM_NODES = 8,
	/* K e_firing_position_search_type */
	_firing_position_halo2_search_combat = 0,
	_firing_position_halo2_search_retreat,
	_firing_position_halo2_search_cover,
	_firing_position_halo2_search_inspection,
	_firing_position_halo2_search_squad_area,
	_firing_position_halo2_search_target_or_leader,
	_firing_position_halo2_search_avoid_hazard,
	_firing_position_halo2_search_reposition,
	_firing_position_halo2_search_after_search,
	/* K firing_position_ownership.h: a position's flags */
	AI_FIRING_POSITIONS_HALO2_PERCH_BIT = 5,
	AI_FIRING_POSITIONS_HALO2_STANDING_BIT = 6,
	AI_FIRING_POSITIONS_HALO2_PERCH_FLAG = 1 << AI_FIRING_POSITIONS_HALO2_PERCH_BIT,
	AI_FIRING_POSITIONS_HALO2_STANDING_FLAG = 1 << AI_FIRING_POSITIONS_HALO2_STANDING_BIT,
	AI_FIRING_POSITIONS_HALO2_CLUSTER_LOOKUP_FLAG = 8,
	AI_FIRING_POSITIONS_HALO2_COVER_FLAG = 0x10,
	/* K actor_datum.h: a dynamic set's bit in block_or_type */
	AI_FIRING_POSITIONS_HALO2_DYNAMIC_FLAG = 0x8000,
	/* K squad_management.h: the order areas' types */
	_firing_positions_halo2_area_default = 0,
	_firing_positions_halo2_area_search = 1,
	_firing_positions_halo2_area_preferred = 2,
	AI_FIRING_POSITIONS_HALO2_AREA_DEFAULT_FLAG = 1 << _firing_positions_halo2_area_default,
	AI_FIRING_POSITIONS_HALO2_AREA_SEARCH_FLAG = 1 << _firing_positions_halo2_area_search,
	AI_FIRING_POSITIONS_HALO2_AREA_PREFERRED_FLAG = 1 << _firing_positions_halo2_area_preferred,
	/* K firing_position_search.cpp k_all_area_types_mask */
	AI_FIRING_POSITIONS_HALO2_ALL_AREA_TYPES = 15,
	/* K squad_management.cpp, firing_position_search.cpp: an area's flags */
	AI_FIRING_POSITIONS_HALO2_AREA_VEHICLE_FLAG = 1,
	AI_FIRING_POSITIONS_HALO2_AREA_PERCH_BIT = 1,
	/* K scenario_squads.h: the order's flags */
	AI_FIRING_POSITIONS_HALO2_ORDER_TARGET_PLAYER_FLAG = 0x10,
	AI_FIRING_POSITIONS_HALO2_ORDER_USE_SQUAD_AREAS_FLAG = 0x20,
	/* K actor_firing_position_selection.cpp */
	AI_FIRING_POSITIONS_HALO2_COMBAT_PREFERRED_FLAGS = 2,
	AI_FIRING_POSITIONS_HALO2_ALLOW_PERCHES_FLAG = 1,
	/* K actor_firing_position_update.cpp */
	AI_FIRING_POSITIONS_HALO2_REPOSITION_NEAR_GOAL_FLAG = 2,
	AI_FIRING_POSITIONS_HALO2_REPOSITION_IN_FLIGHT_FLAG = 4,
	/* K ai_visibility_probes.h */
	_ai_halo2_sight_clear = 0,
	_ai_halo2_sight_partial,
	_ai_halo2_sight_blocked_near_source,
	_ai_halo2_sight_blocked_near_target,
	_ai_halo2_sight_blocked,
	_ai_halo2_sight_probe_center = 0,
	_ai_halo2_sight_probe_offset_source,
	_ai_halo2_sight_probe_offset_target,
	/* K aim_origin_modes.h */
	_ai_halo2_aim_origin_current = 0,
	_ai_halo2_aim_origin_standing,
	_ai_halo2_aim_origin_crouching,
	_ai_halo2_aim_origin_weapon_offset,
	/* K detection levels (props.h) */
	_ai_halo2_detection_faint = 1,
	_ai_halo2_detection_clear = 2,
	/* K character_tag_accessors: the weapon's crouch-at-rest flag */
	AI_FIRING_POSITIONS_HALO2_WEAPON_CROUCH_AT_REST_FLAG = 4,
	/* K character_tag_accessors.h: the movement flags */
	AI_FIRING_POSITIONS_HALO2_MOVEMENT_PERCH_BIT = 4,
	AI_FIRING_POSITIONS_HALO2_MOVEMENT_FLIGHT_FLAG = 0x20,
	/* K k_sort_selection_cutoff and k_sort_stack_size (array_sort.cpp) */
	AI_FIRING_POSITIONS_HALO2_SORT_CUTOFF = 8,
	AI_FIRING_POSITIONS_HALO2_SORT_STACK_SIZE = 30,
	/* K e_weapon_range (actor_styles.h) */
	_ai_halo2_weapon_range_first_override = 1,
	_ai_halo2_weapon_range_second_override = 2,
	/* K _style_weapon_range_block */
	AI_FIRING_POSITIONS_HALO2_STYLE_WEAPON_RANGE_BLOCK = 9,
};

/* K k_area_approach_bonus (firing_position_scoring.cpp) */
#define AI_FIRING_POSITIONS_HALO2_AREA_APPROACH_BONUS 8.0f
/* K k_hold_position_radius_scale (actor_behavior_hold_position.cpp) */
#define AI_FIRING_POSITIONS_HALO2_HOLD_RADIUS_SCALE 2.0f
/* K k_target_path_distance_limit (firing_position_selection.cpp) and
k_real_epsilon */
#define AI_FIRING_POSITIONS_HALO2_TARGET_PATH_DISTANCE_LIMIT 20.0f
#define AI_FIRING_POSITIONS_HALO2_REAL_EPSILON 0.0001f
/* K firing_position_search.cpp */
#define AI_FIRING_POSITIONS_HALO2_CLAIM_TAKEOVER_MINIMUM_DISTANCE 1.0f
#define AI_FIRING_POSITIONS_HALO2_CLAIM_TAKEOVER_DISTANCE_RATIO 2.0f
#define AI_FIRING_POSITIONS_HALO2_DRIVER_TRAVEL_SCORE_RANGE 80.0f
#define AI_FIRING_POSITIONS_HALO2_FLYING_TRAVEL_SCORE_RANGE 30.0f
#define AI_FIRING_POSITIONS_HALO2_GROUND_TRAVEL_SCORE_RANGE 15.0f
#define AI_FIRING_POSITIONS_HALO2_MINIMUM_AIM_OFFSET_SQUARED 0.0001f
/* K firing_position_scoring.cpp */
#define AI_FIRING_POSITIONS_HALO2_EXCLUSION_SPHERE_BONUS 10.0f
#define AI_FIRING_POSITIONS_HALO2_PREFERRED_USAGE_BONUS 4.0f
#define AI_FIRING_POSITIONS_HALO2_PREFERRED_ON_FOOT_AREA_BONUS 4.0f
#define AI_FIRING_POSITIONS_HALO2_PREFERRED_POSITION_BONUS 10.0f
#define AI_FIRING_POSITIONS_HALO2_WEAPON_FULL_RANGE_FRACTION 0.8f
#define AI_FIRING_POSITIONS_HALO2_WEAPON_RANGE_BONUS 10.0f
#define AI_FIRING_POSITIONS_HALO2_PREFERRED_RANGE_MARGIN 2.0f
#define AI_FIRING_POSITIONS_HALO2_PREFERRED_RANGE_BONUS 10.0f
#define AI_FIRING_POSITIONS_HALO2_MATCHING_BINDING_BONUS 20.0f
#define AI_FIRING_POSITIONS_HALO2_SQUAD_APPROACH_MAXIMUM_WEIGHT 12.0f
#define AI_FIRING_POSITIONS_HALO2_SQUAD_APPROACH_MINIMUM_WEIGHT 4.0f
#define AI_FIRING_POSITIONS_HALO2_SQUAD_APPROACH_RANGE_SCALE 1.5f
#define AI_FIRING_POSITIONS_HALO2_COMBAT_CLEAR_VIEW_BONUS 15.0f
#define AI_FIRING_POSITIONS_HALO2_COMBAT_PARTIAL_VIEW_BONUS 5.0f
#define AI_FIRING_POSITIONS_HALO2_OPTIONAL_CLEAR_VIEW_BONUS 6.0f
#define AI_FIRING_POSITIONS_HALO2_OPTIONAL_PARTIAL_VIEW_BONUS 2.5f
#define AI_FIRING_POSITIONS_HALO2_FLIGHT_ACCESS_BONUS 15.0f
#define AI_FIRING_POSITIONS_HALO2_CENTER_COVER_AIM_DROP 0.1f
/* K k_usable_cover_bonus, k_cover_peek_setback and k_cover_peek_side_offset
(firing_position_scoring.cpp), K e_cover_side */
#define AI_FIRING_POSITIONS_HALO2_USABLE_COVER_BONUS 4.0f
#define AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SETBACK 0.15f
#define AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SIDE_OFFSET 0.25f
#define AI_FIRING_POSITIONS_HALO2_COVER_SIDE_RIGHT 1
#define AI_FIRING_POSITIONS_HALO2_COVER_SIDE_LEFT 2
/* K ai_visibility_probes.cpp */
#define AI_FIRING_POSITIONS_HALO2_SOURCE_PROBE_SPACING 0.25f
#define AI_FIRING_POSITIONS_HALO2_TARGET_PROBE_SPACING 0.1f
#define AI_FIRING_POSITIONS_HALO2_SIGHT_SHORT_LINE 1.0f
#define AI_FIRING_POSITIONS_HALO2_SIGHT_NEAR_SOURCE 1.0f
#define AI_FIRING_POSITIONS_HALO2_SIGHT_NEAR_TARGET 4.0f
/* K actor_firing_position_selection.cpp, actor_firing_position_update.cpp */
#define AI_FIRING_POSITIONS_HALO2_POSITION_CHANGE_SECONDS 5.0f
#define AI_FIRING_POSITIONS_HALO2_REPOSITION_PATH_LENGTH 1.0f
#define AI_FIRING_POSITIONS_HALO2_MINIMUM_RANGE_TOLERANCE 0.66f

/* ---------- structures */

/* K hash_node and hash_table (fixed_hash_table_layout.h), in the game
state: their pointers are Xbox addresses. (Ours: the hash and compare
callbacks aren't stored; the owners' table always uses K
firing_position_hash_owner_key and firing_position_is_same_key) */
struct ai_halo2_hash_node
{
	unsigned long key;
	unsigned long hash;
	XPTR(struct ai_halo2_hash_node) next;
	long data;
};
HALO2_CHECK_SIZE(struct ai_halo2_hash_node, 0x10);

struct ai_halo2_hash_table
{
	char name[0x20];
	unsigned long bucket_count;
	long maximum_count;
	long data_size;
	unsigned long hash_proc;
	unsigned long compare_proc;
	unsigned long allocator;
	XPTR(struct ai_halo2_hash_node) free_list;
	XPTR(struct ai_halo2_hash_node) buckets[AI_FIRING_POSITIONS_HALO2_OWNER_BUCKETS];
};
HALO2_CHECK_OFFSET(struct ai_halo2_hash_table, buckets, 0x3C);

/* K s_firing_position_candidate_view and s_firing_position_candidate: one
candidate (ours: on the host, so the definition is a host pointer) */
struct ai_firing_position_candidate_halo2
{
	struct firing_position_halo2 *definition;
	struct ai_reference_halo2 reference;
	short visibility_rating;
	real_point3d position;
	real approach_length;
	real_vector3d initial_travel_direction;
	real target_path_distance;
	real path_clearance;
	real target_distance_squared;
	real_vector3d target_path_direction;
	real_vector3d direct_target_direction;
	boolean is_valid;
	boolean is_flagged;
	real score_before_finalization;
	real score;
	boolean is_perch;
	boolean skips_landing;
	boolean has_on_foot_bonus;
	boolean is_in_search_area;
	short cover_side;
	real_point3d cover_point;
	real_vector3d cover_normal;
};

/* K s_firing_position_request and its view s_firing_position_search_context:
the rules and working data of one search (ours: on the host, the fields
the search uses here; the firing lines and exclusion spheres are counts
that stay zero without the clumps) */
struct ai_firing_position_request_halo2
{
	short type;
	boolean allows_flagged_positions;
	boolean allows_random_fallback;
	real travel_score_range;
	real maximum_distance;
	boolean has_explicit_point;
	boolean checks_hazard_clearance;
	boolean needs_target_path;
	boolean needs_target_path_direction;
	boolean needs_direct_target_direction;
	boolean uses_flight_paths;
	boolean requires_perch;
	boolean can_fly_without_landing;
	boolean allows_perches;
	boolean checks_perch_flight;
	boolean prefers_forward_positions;
	long sphere_count;
	short line_count;
	short firing_line_count;
	short clearance_line_count;
	boolean has_weapon_aim_offset;
	real_vector3d aim_offset;
	real_point3d flight_origin;
	boolean has_point;
	real target_distance;
	real_point3d point;
	real_point3d target_aim_origin;
	real_point3d visibility_point;
	boolean allows_blocked_views;
	long target_root_index;
	long target_sector_index;
	struct path_node_position_halo2 target_path_point;
	short target_cluster_index;
	long prop_ref_index;
	boolean has_preferred_direction;
	real_vector3d preferred_direction;
	real character_minimum_range;
	boolean can_stop;
	real remaining_score_bonus;
	boolean restricts_to_area;
	short required_zone_index;
	short required_area_index;
	boolean has_preferred_position;
	struct ai_reference_halo2 preferred_reference;
	boolean uses_flag_bonus;
	short preferred_flags;
	boolean restricts_default_areas;
	short area_type_mask;
};

/* ---------- globals */

static struct ai_firing_position_candidate_halo2 ai_firing_positions_halo2_candidates[
	AI_FIRING_POSITIONS_HALO2_MAXIMUM_CANDIDATES];
/* K g_firing_position_candidate_table */
static struct ai_firing_position_candidate_halo2 *ai_firing_positions_halo2_ranked;
static long ai_firing_positions_halo2_searches;

/* ---------- private code: vectors */

static real ai_firing_positions_halo2_dot(real_vector3d const *a, real_vector3d const *b)
{
	return a->i * b->i + a->j * b->j + a->k * b->k;
}

static void ai_firing_positions_halo2_between(real_point3d const *from, real_point3d const *to, real_vector3d *out)
{
	out->i = to->x - from->x;
	out->j = to->y - from->y;
	out->k = to->z - from->z;
}

static real ai_firing_positions_halo2_normalize(real_vector3d *vector)
{
	real length = (real)sqrt(ai_firing_positions_halo2_dot(vector, vector));

	if (length > 0.0001f)
	{
		vector->i /= length;
		vector->j /= length;
		vector->k /= length;
	}
	else
		length = 0.0f;
	return length;
}

static real ai_firing_positions_halo2_distance(real_point3d const *a, real_point3d const *b)
{
	real_vector3d delta;

	ai_firing_positions_halo2_between(a, b, &delta);
	return (real)sqrt(ai_firing_positions_halo2_dot(&delta, &delta));
}

static boolean ai_firing_positions_halo2_reference_equal(struct ai_reference_halo2 a, struct ai_reference_halo2 b)
{
	return a.entry_index == b.entry_index && a.block_or_type == b.block_or_type;
}

static struct ai_reference_halo2 ai_firing_positions_halo2_none(void)
{
	struct ai_reference_halo2 none;

	none.entry_index = NONE;
	none.block_or_type = NONE;
	return none;
}

/* the reference's four bytes as the table's key */
static unsigned long ai_firing_positions_halo2_key(struct ai_reference_halo2 reference)
{
	return (unsigned long)(unsigned short)reference.entry_index |
		((unsigned long)(unsigned short)reference.block_or_type << 16);
}

static real ai_firing_positions_halo2_random_between(real lower, real upper)
{
	return lower + (upper - lower) * (real)main_halo2_random(main_halo2_deterministic_seed()) * (1.0f / 65535.0f);
}

/* ---------- private code: the owners' table */

static struct ai_halo2_hash_table *ai_firing_positions_halo2_owners(void)
{
	return (struct ai_halo2_hash_table *)main_halo2_storage.ai_firing_position_owners;
}

static struct ai_halo2_hash_node *ai_firing_positions_halo2_node(unsigned long address)
{
	return (struct ai_halo2_hash_node *)xbox_pointer(address);
}

/* K firing_position_hash_owner_key (firing_position_scoring.cpp @retail
0x25dd20) */
static unsigned long ai_firing_positions_halo2_hash(unsigned long key)
{
	return (key & 0xFF) << 2;
}

/* K hash_table_insert_copy (@retail 0x13e270) */
static boolean ai_firing_positions_halo2_table_insert(unsigned long key, long data)
{
	struct ai_halo2_hash_table *table = ai_firing_positions_halo2_owners();
	struct ai_halo2_hash_node *node;
	unsigned long hash, bucket;

	if (!table || !table->free_list)
		return FALSE;
	hash = ai_firing_positions_halo2_hash(key);
	bucket = hash % table->bucket_count;
	node = ai_firing_positions_halo2_node(table->free_list);
	table->free_list = node->next;
	node->hash = hash;
	node->key = key;
	node->data = data;
	node->next = table->buckets[bucket];
	table->buckets[bucket] = xbox_address(node);
	return TRUE;
}

/* K hash_table_lookup_node (@retail 0x13e2d0) */
static struct ai_halo2_hash_node *ai_firing_positions_halo2_table_lookup(unsigned long key)
{
	struct ai_halo2_hash_table *table = ai_firing_positions_halo2_owners();
	unsigned long hash = ai_firing_positions_halo2_hash(key);
	struct ai_halo2_hash_node *node;

	if (!table || !table->bucket_count)
		return NULL;
	for (node = ai_firing_positions_halo2_node(table->buckets[hash % table->bucket_count]); node;
		node = ai_firing_positions_halo2_node(node->next))
	{
		if (hash == node->hash && key == node->key)
			return node;
	}
	return NULL;
}

/* K hash_table_remove (@retail 0x13e320): the first node with the key,
its stored hash not tested */
static boolean ai_firing_positions_halo2_table_remove(unsigned long key)
{
	struct ai_halo2_hash_table *table = ai_firing_positions_halo2_owners();
	unsigned long bucket;
	struct ai_halo2_hash_node *node, *previous = NULL;

	if (!table || !table->bucket_count)
		return FALSE;
	bucket = ai_firing_positions_halo2_hash(key) % table->bucket_count;
	for (node = ai_firing_positions_halo2_node(table->buckets[bucket]); node;
		node = ai_firing_positions_halo2_node(node->next))
	{
		if (key == node->key)
		{
			if (!previous)
				table->buckets[bucket] = node->next;
			else
				previous->next = node->next;
			node->next = table->free_list;
			table->free_list = xbox_address(node);
			return TRUE;
		}
		previous = node;
	}
	return FALSE;
}

/* K firing_position_lookup_claimant (@retail 0x262a30) */
static long ai_firing_positions_halo2_claimant(struct ai_reference_halo2 reference)
{
	struct ai_halo2_hash_node *node = ai_firing_positions_halo2_table_lookup(ai_firing_positions_halo2_key(reference));

	return node ? node->data : NONE;
}

/* ---------- private code: the scenario's zones */

static struct firing_zone_halo2 *ai_firing_positions_halo2_zone(long zone_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();

	if (!scenario || zone_index < 0)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&scenario->zones, (unsigned short)zone_index, struct firing_zone_halo2);
}

static struct firing_area_halo2 *ai_firing_positions_halo2_area(long zone_index, long area_index)
{
	struct firing_zone_halo2 *zone = ai_firing_positions_halo2_zone(zone_index);

	return zone && area_index >= 0 ? TAG_BLOCK_HALO2_GET(&zone->areas, area_index, struct firing_area_halo2) : NULL;
}

/* K firing_position_is_in_area (@retail 0x262640) */
static boolean ai_firing_positions_halo2_in_area(short zone_index, short area_index, struct ai_reference_halo2 reference)
{
	struct firing_area_halo2 *area;

	if ((reference.block_or_type & AI_FIRING_POSITIONS_HALO2_DYNAMIC_FLAG) || zone_index == NONE ||
		area_index == NONE || zone_index != reference.block_or_type)
		return FALSE;
	area = ai_firing_positions_halo2_area(zone_index, area_index);
	return area && reference.entry_index >= area->first && reference.entry_index < area->first + area->count;
}

/* K firing_position_is_in_history (@retail 0x262890) */
static boolean ai_firing_positions_halo2_in_history(long actor_index, struct ai_reference_halo2 reference)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	short i;

	if (!actor || ai_firing_positions_halo2_reference_equal(reference, ai_firing_positions_halo2_none()))
		return FALSE;
	for (i = 0; i < AI_HALO2_FIRING_POSITION_HISTORY_COUNT; i++)
	{
		struct ai_reference_halo2 entry;

		memcpy(&entry, actor->firing_position_history[i], sizeof(entry));
		if (ai_firing_positions_halo2_reference_equal(reference, entry))
			return TRUE;
	}
	return FALSE;
}


/* ---------- private code: the squad's areas (K squad_begin_area_search and
squad_find_next_area, squad_management.cpp @retail 0x204ec0, 0x205010) */

struct ai_firing_positions_halo2_area_search
{
	short squad_index;
	short current;
	short next;
	short zone_index;
	short flags;
	boolean uses_vehicle_areas;
	boolean ignores_vehicle_filter;
	struct scenario_order_halo2 *order;
};

static struct tag_block_halo2 *ai_firing_positions_halo2_order_areas(
	struct scenario_order_halo2 *order,
	struct squad_halo2 const *squad)
{
	return squad->uses_alternate_areas ? &order->alternate_areas : &order->areas;
}

static void ai_firing_positions_halo2_begin_area_search(
	struct ai_firing_positions_halo2_area_search *iterator,
	short squad_index,
	short flags,
	short mode)
{
	struct squad_halo2 *squad;
	struct scenario_order_halo2 *order;

	for (;;)
	{
		if (squad_index == NONE || !(squad = squad_halo2_get((unsigned short)squad_index)))
		{
			iterator->next = NONE;
			return;
		}
		order = ai_squads_halo2_order(squad);
		if (!order || !(order->flags & AI_FIRING_POSITIONS_HALO2_ORDER_USE_SQUAD_AREAS_FLAG) ||
			order->area_squad_index == NONE)
			break;
		squad_index = order->area_squad_index;
	}
	iterator->order = order;
	iterator->current = NONE;
	iterator->next = 0;
	iterator->squad_index = squad_index;
	if (order)
	{
		iterator->zone_index = NONE;
		if ((flags & AI_FIRING_POSITIONS_HALO2_AREA_PREFERRED_FLAG) && !(flags & AI_FIRING_POSITIONS_HALO2_AREA_DEFAULT_FLAG))
		{
			struct tag_block_halo2 *list = ai_firing_positions_halo2_order_areas(order, squad);
			boolean found = FALSE;
			long index;

			for (index = 0; index < list->count; index++)
			{
				struct order_area_selection_halo2 *selection = TAG_BLOCK_HALO2_GET(list, index,
					struct order_area_selection_halo2);

				if (selection && selection->type == _firing_positions_halo2_area_preferred)
				{
					found = TRUE;
					break;
				}
			}
			if (!found)
				flags |= AI_FIRING_POSITIONS_HALO2_AREA_DEFAULT_FLAG;
		}
	}
	else
	{
		struct squad_definition_halo2 *definition = ai_squads_halo2_definition(squad_index);
		struct firing_zone_halo2 *zone;

		iterator->zone_index = definition ? definition->starting_zone : NONE;
		zone = ai_firing_positions_halo2_zone(iterator->zone_index);
		iterator->next = iterator->zone_index != NONE && zone && zone->areas.count > 0 ? 0 : NONE;
	}
	iterator->flags = flags;
	iterator->uses_vehicle_areas = FALSE;
	iterator->ignores_vehicle_filter = FALSE;
	if (mode == 2)
		iterator->ignores_vehicle_filter = TRUE;
	else if (mode == 1)
		iterator->uses_vehicle_areas = TRUE;
}

static boolean ai_firing_positions_halo2_area_passes(
	struct ai_firing_positions_halo2_area_search const *iterator,
	struct firing_area_halo2 const *area)
{
	return iterator->ignores_vehicle_filter ||
		(boolean)((area->flags & AI_FIRING_POSITIONS_HALO2_AREA_VEHICLE_FLAG) != 0) == iterator->uses_vehicle_areas;
}

static short ai_firing_positions_halo2_next_area(
	struct ai_firing_positions_halo2_area_search *iterator)
{
	short result = NONE;
	struct squad_halo2 *squad;

	if (iterator->next != NONE && (squad = squad_halo2_get((unsigned short)iterator->squad_index)) != NULL)
	{
		if (squad->target_object_index != NONE)
		{
			if (squad->target_area_count >= 0)
			{
				while (iterator->next != NONE)
				{
					short zone_index = squad->target_areas[iterator->next].entry_index;
					short area_index = squad->target_areas[iterator->next].block_or_type;
					struct firing_area_halo2 *area = ai_firing_positions_halo2_area(zone_index, area_index);

					iterator->next++;
					if (iterator->next >= squad->target_area_count)
						iterator->next = NONE;
					if (area && ai_firing_positions_halo2_area_passes(iterator, area))
					{
						iterator->zone_index = zone_index;
						result = area_index;
						break;
					}
				}
			}
		}
		else if (iterator->order)
		{
			struct tag_block_halo2 *list = ai_firing_positions_halo2_order_areas(iterator->order, squad);

			if (list->count > 0)
			{
				while (iterator->next != NONE)
				{
					struct order_area_selection_halo2 *selection = TAG_BLOCK_HALO2_GET(list, iterator->next,
						struct order_area_selection_halo2);

					iterator->next++;
					if (iterator->next >= list->count)
						iterator->next = NONE;
					if (selection && (iterator->flags & (1 << selection->type)))
					{
						struct firing_area_halo2 *area = ai_firing_positions_halo2_area(selection->zone_index,
							selection->entry_index);

						if (area && ai_firing_positions_halo2_area_passes(iterator, area))
						{
							iterator->zone_index = selection->zone_index;
							result = selection->entry_index;
							break;
						}
					}
				}
			}
		}
		else
		{
			while (iterator->next != NONE)
			{
				struct firing_zone_halo2 *zone = ai_firing_positions_halo2_zone(iterator->zone_index);
				short area_index = iterator->next;
				struct firing_area_halo2 *area;

				if (!zone || area_index < 0 || area_index >= zone->areas.count)
				{
					iterator->next = NONE;
					result = NONE;
					break;
				}
				area = ai_firing_positions_halo2_area(iterator->zone_index, area_index);
				iterator->next++;
				if (iterator->next >= zone->areas.count)
					iterator->next = NONE;
				if (area && ai_firing_positions_halo2_area_passes(iterator, area))
				{
					result = area_index;
					break;
				}
			}
		}
	}
	iterator->current = result;
	return result;
}

/* ---------- private code: the aim origin and the view */

/* K unit_predict_aim_origin (unit_object_type.cpp @retail 0xcb500) through
K biped_eye_point (bipeds.cpp) for a living biped on foot: origin raised to
the standing or crouching eyes, scaled, or origin plus the weapon's
offsets. Other units move their head to origin. (Ours, as
unit_halo2_eye_position: the camera's pitch offset and the eyes' wall
trace come with the camera) */
static void ai_firing_positions_halo2_predict_aim_origin(
	long unit_index,
	short mode,
	real_point3d const *origin,
	real_vector3d const *forward,
	real_vector3d const *offsets,
	real_point3d *point)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct object_halo2_header const *header = object_halo2_header_get(unit_index);
	struct object_marker_halo2 marker;
	real_point3d reference;

	if (unit && header && header->type == _object_halo2_biped && unit->object.parent_index == NONE &&
		!((unit->object.vitality_flags >> _object_halo2_body_depleted_bit) & 1))
	{
		struct biped_definition_halo2 const *definition = tag_get(BIPED_DEFINITION_HALO2_GROUP_TAG,
			unit->object.definition_index);
		real crouch;

		if (mode == _ai_halo2_aim_origin_current)
			object_halo2_world_position(unit_index, point);
		else
			*point = *origin;
		if (mode == _ai_halo2_aim_origin_weapon_offset)
		{
			real_vector3d side;

			side.i = -forward->j;
			side.j = forward->i;
			side.k = 0.0f;
			point->x += forward->i * offsets->i + side.i * offsets->j;
			point->y += forward->j * offsets->i + side.j * offsets->j;
			point->z += forward->k * offsets->i + offsets->k;
			return;
		}
		crouch = mode == _ai_halo2_aim_origin_standing ? 0.0f : mode == _ai_halo2_aim_origin_crouching ? 1.0f :
			unit->crouch;
		if (definition)
			point->z += ((1.0f - crouch) * definition->biped.standing_camera_height +
				definition->biped.crouching_camera_height * crouch) * unit->object.scale;
		return;
	}
	if (!unit)
	{
		*point = *origin;
		return;
	}
	object_halo2_world_position(unit_index, &reference);
	object_halo2_find_markers(unit_index, string_id_halo2_resolve(_halo2_marker_head), &marker, 1);
	*point = marker.matrix.position;
	point->x += origin->x - reference.x;
	point->y += origin->y - reference.y;
	point->z += origin->z - reference.z;
}

/* K collision_trace_line or collision_trace_between_points with K's AI
sight flags (collision_flags.h k_collision_ai_sight_mask: ours reads the
fog, objects and vehicles in it as not given) */
static boolean ai_firing_positions_halo2_trace(
	unsigned long flags,
	real_point3d const *from,
	real_point3d const *to,
	long ignore_object_index,
	real *fraction)
{
	struct collision_halo2_result result;
	real_vector3d vector;

	ai_firing_positions_halo2_between(from, to, &vector);
	memset(&result, 0, sizeof(result));
	ai_halo2_statistics()->sight_traces++;
	if (!collision_halo2_trace_line(flags, from, &vector, ignore_object_index, &result))
		return FALSE;
	if (fraction)
		*fraction = result.t;
	return TRUE;
}

/* K ai_rate_line_of_sight (ai_visibility_probes.cpp @retail 0x1c8df0).
(Ours: the clusters' visibility isn't tested before the traces. The
traces meet scenery and machines; the blocking object isn't reported yet) */
static short ai_firing_positions_halo2_rate_line_of_sight(
	real_point3d const *source,
	real_point3d const *target,
	long ignore_object_index,
	short probe_mode,
	boolean ignores_breakable_surfaces,
	boolean accepts_any_hit)
{
	unsigned long flags = COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK | COLLISION_HALO2_SCENERY_FLAG |
		COLLISION_HALO2_MACHINE_FLAG | COLLISION_HALO2_WITH_OBJECTS_FLAG | COLLISION_HALO2_FOG_PLANES_FLAG |
		COLLISION_HALO2_LEAVING_SOLID_FLAG;
	boolean is_center_clear;
	real hit_fraction = 0.0f;
	real distance;

	if (accepts_any_hit)
		flags |= COLLISION_HALO2_ANY_HIT_FLAG;
	if (ignores_breakable_surfaces)
		flags |= COLLISION_HALO2_SKIP_BREAKABLE_FLAG;
	is_center_clear = !ai_firing_positions_halo2_trace(flags, source, target, ignore_object_index, &hit_fraction);
	if (probe_mode != _ai_halo2_sight_probe_center)
	{
		real_vector3d side;
		boolean probes_disagree = FALSE;

		side.i = source->y - target->y;
		side.j = target->x - source->x;
		side.k = 0.0f;
		if (ai_firing_positions_halo2_normalize(&side) == 0.0f)
		{
			side.i = 1.0f;
			side.j = 0.0f;
		}
		flags |= COLLISION_HALO2_ANY_HIT_FLAG;
		if (probe_mode == _ai_halo2_sight_probe_offset_source)
		{
			real_point3d left = *source, right = *source;
			real fraction = 0.0f;

			left.x += side.i * AI_FIRING_POSITIONS_HALO2_SOURCE_PROBE_SPACING;
			left.y += side.j * AI_FIRING_POSITIONS_HALO2_SOURCE_PROBE_SPACING;
			right.x -= side.i * AI_FIRING_POSITIONS_HALO2_SOURCE_PROBE_SPACING;
			right.y -= side.j * AI_FIRING_POSITIONS_HALO2_SOURCE_PROBE_SPACING;
			if (is_center_clear)
			{
				probes_disagree = ai_firing_positions_halo2_trace(flags, &left, target, ignore_object_index, &fraction) ||
					ai_firing_positions_halo2_trace(flags, &right, target, ignore_object_index, &fraction);
				if (probes_disagree)
					hit_fraction = fraction;
			}
			else
				probes_disagree = !ai_firing_positions_halo2_trace(flags, &left, target, ignore_object_index, NULL) ||
					!ai_firing_positions_halo2_trace(flags, &right, target, ignore_object_index, NULL);
		}
		else if (is_center_clear)
		{
			real_point3d left = *target, right = *target, lower = *target;
			real fraction = 0.0f;

			left.x += side.i * AI_FIRING_POSITIONS_HALO2_TARGET_PROBE_SPACING;
			left.y += side.j * AI_FIRING_POSITIONS_HALO2_TARGET_PROBE_SPACING;
			right.x -= side.i * AI_FIRING_POSITIONS_HALO2_TARGET_PROBE_SPACING;
			right.y -= side.j * AI_FIRING_POSITIONS_HALO2_TARGET_PROBE_SPACING;
			lower.z -= AI_FIRING_POSITIONS_HALO2_TARGET_PROBE_SPACING;
			probes_disagree = ai_firing_positions_halo2_trace(flags, &left, source, ignore_object_index, &fraction) ||
				ai_firing_positions_halo2_trace(flags, &right, source, ignore_object_index, &fraction) ||
				ai_firing_positions_halo2_trace(flags, &lower, source, ignore_object_index, &fraction);
			if (probes_disagree)
				hit_fraction = fraction;
		}
		if (probes_disagree)
			return _ai_halo2_sight_partial;
	}
	if (is_center_clear)
		return _ai_halo2_sight_clear;
	distance = ai_firing_positions_halo2_distance(source, target);
	if (distance < AI_FIRING_POSITIONS_HALO2_SIGHT_SHORT_LINE)
		return _ai_halo2_sight_blocked;
	if (distance * hit_fraction < AI_FIRING_POSITIONS_HALO2_SIGHT_NEAR_SOURCE)
		return _ai_halo2_sight_blocked_near_source;
	if (!accepts_any_hit && (1.0f - hit_fraction) * distance < AI_FIRING_POSITIONS_HALO2_SIGHT_NEAR_TARGET)
		return _ai_halo2_sight_blocked_near_target;
	return _ai_halo2_sight_blocked;
}

/* K firing_position_classify_visibility (firing_position_scoring.cpp
@retail 0x25f7b0), the searches other than the lost target's: the view
from the candidate's predicted aim origin to the target */
static void ai_firing_positions_halo2_classify_visibility(
	long actor_index,
	struct ai_firing_position_request_halo2 *request,
	struct ai_firing_position_candidate_halo2 *candidate)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_weapon_halo2 *weapon = ai_actors_halo2_weapon_settings(actor);
	short probe_mode = _ai_halo2_sight_probe_center;
	short aim_mode;
	real_vector3d target_direction;
	real_vector3d const *facing = NULL;
	real_vector3d const *offsets = NULL;
	real_point3d aim_origin;

	if (request->type == _firing_position_halo2_search_target_or_leader)
	{
		/* the lost target's search comes with its behavior */
		candidate->visibility_rating = _ai_halo2_sight_blocked;
		return;
	}
	if (request->type == _firing_position_halo2_search_retreat || request->type == _firing_position_halo2_search_cover)
		aim_mode = _ai_halo2_aim_origin_crouching;
	else if (request->has_weapon_aim_offset)
	{
		aim_mode = _ai_halo2_aim_origin_weapon_offset;
		offsets = &request->aim_offset;
		ai_firing_positions_halo2_between(&candidate->position, &request->target_aim_origin, &target_direction);
		target_direction.k = 0.0f;
		facing = ai_firing_positions_halo2_normalize(&target_direction) > 0.0f ? &target_direction : &actor->forward;
	}
	else
		aim_mode = _ai_halo2_aim_origin_standing;
	if (weapon && (weapon->flags & AI_FIRING_POSITIONS_HALO2_WEAPON_CROUCH_AT_REST_FLAG))
		aim_mode = _ai_halo2_aim_origin_crouching;
	ai_firing_positions_halo2_predict_aim_origin(actor->unit_index, aim_mode, &candidate->position, facing, offsets,
		&aim_origin);
	if (aim_mode == _ai_halo2_aim_origin_crouching && candidate->cover_side == 3)
		aim_origin.z -= AI_FIRING_POSITIONS_HALO2_CENTER_COVER_AIM_DROP;
	switch (request->type)
	{
	case _firing_position_halo2_search_retreat:
	case _firing_position_halo2_search_inspection:
		probe_mode = _ai_halo2_sight_probe_offset_source;
		break;
	case _firing_position_halo2_search_cover:
		if (!(candidate->definition->flags & AI_FIRING_POSITIONS_HALO2_COVER_FLAG))
			probe_mode = _ai_halo2_sight_probe_offset_source;
		break;
	}
	candidate->visibility_rating = ai_firing_positions_halo2_rate_line_of_sight(&aim_origin, &request->visibility_point,
		request->target_root_index, probe_mode, TRUE, request->type != _firing_position_halo2_search_cover &&
		request->type != _firing_position_halo2_search_retreat);
}

/* ---------- private code: the candidates */

/* K firing_position_candidate_initialize (@retail 0x2624d0) */
static boolean ai_firing_positions_halo2_candidate_initialize(
	struct ai_reference_halo2 reference,
	struct ai_firing_position_candidate_halo2 *candidate)
{
	struct firing_position_halo2 *definition = ai_firing_positions_halo2_resolve(reference);

	if (!definition)
		return FALSE;
	memset(candidate, 0, sizeof(*candidate));
	candidate->definition = definition;
	candidate->reference = reference;
	candidate->visibility_rating = _ai_halo2_sight_clear;
	candidate->approach_length = FLT_MAX;
	candidate->target_path_distance = FLT_MAX;
	candidate->path_clearance = FLT_MAX;
	candidate->is_valid = TRUE;
	ai_path_halo2_world_position((struct path_node_position_halo2 const *)definition, &candidate->position);
	return TRUE;
}

/* K firing_position_is_eligible (@retail 0x2623a0) */
static boolean ai_firing_positions_halo2_is_eligible(
	struct ai_firing_position_request_halo2 const *filter,
	long actor_index,
	struct actor_halo2 *actor,
	struct ai_reference_halo2 reference)
{
	struct firing_position_halo2 *definition;
	boolean result;
	long claimant_index;

	if (!filter)
		return TRUE;
	definition = ai_firing_positions_halo2_resolve(reference);
	if (definition && (filter->uses_flight_paths || filter->can_fly_without_landing ||
		(definition->sector_index != NONE &&
		((short)definition->flags & (AI_FIRING_POSITIONS_HALO2_PERCH_FLAG | AI_FIRING_POSITIONS_HALO2_STANDING_FLAG)))))
	{
		boolean is_perch = ((short)definition->flags & AI_FIRING_POSITIONS_HALO2_PERCH_FLAG) != 0;

		result = filter->requires_perch ? is_perch : filter->allows_perches ? TRUE : !is_perch;
	}
	else
		result = FALSE;
	if (!result)
		return FALSE;
	claimant_index = ai_firing_positions_halo2_claimant(reference);
	if (claimant_index != actor_index && claimant_index != NONE)
	{
		struct actor_halo2 *claimant = actor_halo2_get(claimant_index);
		real_point3d point;
		real distance;

		if (!claimant || claimant->team != actor->team)
			return FALSE;
		ai_path_halo2_world_position((struct path_node_position_halo2 const *)definition, &point);
		distance = ai_firing_positions_halo2_distance(&claimant->position, &point);
		if (distance < AI_FIRING_POSITIONS_HALO2_CLAIM_TAKEOVER_MINIMUM_DISTANCE ||
			ai_firing_positions_halo2_distance(&actor->position, &point) * AI_FIRING_POSITIONS_HALO2_CLAIM_TAKEOVER_DISTANCE_RATIO >
			distance)
			return FALSE;
	}
	return TRUE;
}

/* K firing_position_add_area_candidates (@retail 0x262180). (Flight
points wait with flight) */
static short ai_firing_positions_halo2_add_area_candidates(
	long actor_index,
	long zone_index,
	long area_index,
	struct ai_firing_position_candidate_halo2 *entries,
	short *count,
	long maximum_count,
	struct ai_firing_position_request_halo2 *request,
	short area_type)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	boolean in_vehicle = actor->vehicle_index != NONE;
	struct firing_zone_halo2 *zone;
	struct firing_area_halo2 *area;
	boolean is_perch_area, searchable = TRUE;
	short index;

	if (zone_index == NONE || area_index == NONE)
		return *count;
	if (request && request->restricts_to_area &&
		(zone_index != request->required_zone_index || area_index != request->required_area_index))
		return *count;
	zone = ai_firing_positions_halo2_zone(zone_index & 0xFFFF);
	if (!zone || zone->structure_index != cache_files_halo2_loaded_structure_index())
		return *count;
	area = ai_firing_positions_halo2_area(zone_index & 0xFFFF, area_index);
	if (!area || in_vehicle != ((area->flags & AI_FIRING_POSITIONS_HALO2_AREA_VEHICLE_FLAG) != 0))
		return *count;
	is_perch_area = (boolean)((area->flags >> AI_FIRING_POSITIONS_HALO2_AREA_PERCH_BIT) & 1);
	if (request)
		searchable = in_vehicle ? !is_perch_area : request->requires_perch ? is_perch_area :
			!request->allows_perches ? !is_perch_area : TRUE;
	if (!searchable)
		return *count;
	for (index = area->first; *count < maximum_count && index < area->first + area->count; index++)
	{
		struct ai_reference_halo2 reference;
		struct ai_firing_position_candidate_halo2 *entry = &entries[*count];

		reference.entry_index = index;
		reference.block_or_type = (short)zone_index;
		if (!ai_firing_positions_halo2_is_eligible(request, actor_index, actor, reference) ||
			!ai_firing_positions_halo2_candidate_initialize(reference, entry))
			continue;
		if (area_type == _firing_positions_halo2_area_preferred)
			entry->has_on_foot_bonus = TRUE;
		else if (area_type == _firing_positions_halo2_area_search)
			entry->is_in_search_area = TRUE;
		entry->is_perch = (boolean)(((unsigned long)(signed char)entry->definition->flags >> AI_FIRING_POSITIONS_HALO2_PERCH_BIT) & 1);
		entry->skips_landing = !(boolean)(((unsigned long)(signed char)entry->definition->flags >>
			AI_FIRING_POSITIONS_HALO2_STANDING_BIT) & 1);
		++*count;
	}
	return *count;
}

/* K firing_position_collect_squad_candidates (@retail 0x261ec0) */
static boolean ai_firing_positions_halo2_collect_squad_candidates(
	long actor_index,
	long squad_index,
	struct ai_firing_position_candidate_halo2 *entries,
	short *count,
	long maximum_count,
	struct ai_firing_position_request_halo2 *request)
{
	struct squad_halo2 *squad = squad_halo2_get(squad_index);
	struct scenario_order_halo2 *order;
	boolean result = FALSE;

	if (!squad)
		return FALSE;
	if (squad->target_object_index != NONE)
	{
		if (squad->target_area_count >= 0)
		{
			short index;

			result = TRUE;
			for (index = 0; index < squad->target_area_count; index++)
				ai_firing_positions_halo2_add_area_candidates(actor_index, squad->target_areas[index].entry_index,
					squad->target_areas[index].block_or_type, entries, count, maximum_count, request,
					_firing_positions_halo2_area_default);
		}
	}
	else if ((order = ai_squads_halo2_order(squad)) != NULL)
	{
		if ((order->flags & AI_FIRING_POSITIONS_HALO2_ORDER_USE_SQUAD_AREAS_FLAG) && order->area_squad_index != NONE)
			result = ai_firing_positions_halo2_collect_squad_candidates(actor_index, order->area_squad_index, entries,
				count, maximum_count, request);
		else
		{
			struct actor_halo2 *actor = actor_halo2_get(actor_index);
			struct tag_block_halo2 *list = ai_firing_positions_halo2_order_areas(order, squad);
			short area_type_mask = AI_FIRING_POSITIONS_HALO2_AREA_PREFERRED_FLAG;
			long index;

			result = TRUE;
			if (actor->uses_search_areas)
				area_type_mask |= AI_FIRING_POSITIONS_HALO2_AREA_SEARCH_FLAG;
			if (!request || !request->restricts_default_areas)
				area_type_mask |= AI_FIRING_POSITIONS_HALO2_AREA_DEFAULT_FLAG;
			if (!(area_type_mask & AI_FIRING_POSITIONS_HALO2_AREA_DEFAULT_FLAG))
			{
				boolean found = FALSE;

				for (index = 0; index < list->count; index++)
				{
					struct order_area_selection_halo2 *selection = TAG_BLOCK_HALO2_GET(list, index,
						struct order_area_selection_halo2);

					if (selection && (unsigned short)selection->type == _firing_positions_halo2_area_preferred)
					{
						found = TRUE;
						break;
					}
				}
				if (!found)
					area_type_mask |= AI_FIRING_POSITIONS_HALO2_AREA_DEFAULT_FLAG;
			}
			if (request)
				request->area_type_mask = area_type_mask;
			for (index = 0; index < list->count; index++)
			{
				struct order_area_selection_halo2 *selection = TAG_BLOCK_HALO2_GET(list, index,
					struct order_area_selection_halo2);

				if (selection && (area_type_mask & (1 << (unsigned short)selection->type)))
					ai_firing_positions_halo2_add_area_candidates(actor_index, selection->zone_index,
						selection->entry_index, entries, count, maximum_count, request, selection->type);
			}
		}
	}
	else
	{
		struct squad_definition_halo2 *definition = ai_squads_halo2_definition(squad_index);
		short zone_index = definition ? definition->starting_zone : NONE;
		struct firing_zone_halo2 *zone = ai_firing_positions_halo2_zone(zone_index);

		if (zone_index != NONE && zone)
		{
			short index;

			for (index = 0; index < zone->areas.count; index++)
				ai_firing_positions_halo2_add_area_candidates(actor_index, zone_index, index, entries, count,
					maximum_count, request, _firing_positions_halo2_area_default);
		}
	}
	return result;
}

/* K firing_position_collect_candidates (@retail 0x261d20). (The dynamic
firing points wait with their system) */
static short ai_firing_positions_halo2_collect_candidates(
	long actor_index,
	struct ai_firing_position_candidate_halo2 *entries,
	long maximum_count,
	struct ai_firing_position_request_halo2 *request)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	short count = 0;

	if (actor->squad_index != NONE)
		ai_firing_positions_halo2_collect_squad_candidates(actor_index, actor->squad_index, entries, &count,
			maximum_count, request);
	return count;
}

/* K firing_position_search_prepare (@retail 0x261510), the searches with
a target or an explicit point. (The hazard, forward flight, flight
settings for flyers and the clumps' firing lines come with their systems:
no firing lines without clumps) */
static void ai_firing_positions_halo2_search_prepare(
	long actor_index,
	struct ai_firing_position_request_halo2 *request)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_weapon_halo2 *weapon;
	struct character_movement_halo2 *movement;

	if (actor->steering_mode > 0)
		request->travel_score_range = AI_FIRING_POSITIONS_HALO2_DRIVER_TRAVEL_SCORE_RANGE;
	else if (actor->flying)
		request->travel_score_range = AI_FIRING_POSITIONS_HALO2_FLYING_TRAVEL_SCORE_RANGE;
	else
		request->travel_score_range = AI_FIRING_POSITIONS_HALO2_GROUND_TRAVEL_SCORE_RANGE;
	if (request->maximum_distance == 0.0f)
		request->maximum_distance = request->travel_score_range;
	object_halo2_world_position(actor->vehicle_index != NONE ? actor->vehicle_index : actor->unit_index,
		&request->flight_origin);
	request->needs_target_path = request->type == _firing_position_halo2_search_target_or_leader ||
		request->type == _firing_position_halo2_search_after_search ||
		request->type == _firing_position_halo2_search_inspection;
	request->has_point = FALSE;
	if (request->type != _firing_position_halo2_search_squad_area && !request->has_explicit_point)
	{
		long prop_ref_index = request->type == _firing_position_halo2_search_retreat ? actor->threat_prop_ref_index :
			actor->current_target_prop_ref_index;
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
		struct ai_observation_halo2 *state = reference ? ai_actors_halo2_observe(prop_ref_index) : NULL;

		if (reference && state)
		{
			struct object_halo2 *object = object_halo2_get(reference->object_index);
			struct object_halo2_header const *header = object_halo2_header_get(reference->object_index);
			struct character_vitality_halo2 *vitality;
			long root;

			ai_path_halo2_prop_update_location(prop_ref_index);
			request->has_point = TRUE;
			request->point = state->position;
			request->target_path_point = state->path_position;
			request->target_sector_index = state->sector_index;
			request->target_cluster_index = state->location.cluster_index;
			request->target_distance = reference->distance;
			request->prop_ref_index = prop_ref_index;
			request->target_aim_origin = state->sight_point;
			root = header && header->type == _object_halo2_biped && object && object->parent_index != NONE ?
				object->parent_index : reference->object_index;
			/* K object_get_root */
			while (root != NONE && object_halo2_get(root) && object_halo2_get(root)->parent_index != NONE)
				root = object_halo2_get(root)->parent_index;
			request->target_root_index = root;
			/* the cover search's last sighting comes with the trackings */
			request->visibility_point = state->torso_marker_point;
			vitality = character_halo2_block(actor->character_index,
				offsetof(struct character_definition_halo2, vitality_settings), sizeof(struct character_vitality_halo2), 0);
			request->character_minimum_range = vitality ? vitality->unit_hazard_radius : 0.0f;
			/* a remembered target's search direction comes with the trackings */
			request->allows_blocked_views = request->type == _firing_position_halo2_search_squad_area ||
				request->type == _firing_position_halo2_search_avoid_hazard;
		}
	}
	if (request->has_point && (request->type == _firing_position_halo2_search_combat ||
		request->type == _firing_position_halo2_search_inspection || request->type == _firing_position_halo2_search_cover ||
		request->type == _firing_position_halo2_search_avoid_hazard))
		request->needs_direct_target_direction = TRUE;
	weapon = ai_actors_halo2_weapon_settings(actor);
	request->has_weapon_aim_offset = FALSE;
	if (weapon && ai_firing_positions_halo2_dot(&weapon->weapon_aim_offset, &weapon->weapon_aim_offset) >
		AI_FIRING_POSITIONS_HALO2_MINIMUM_AIM_OFFSET_SQUARED)
	{
		request->has_weapon_aim_offset = TRUE;
		request->aim_offset = weapon->weapon_aim_offset;
	}
	request->uses_flight_paths |= actor->flying != 0;
	movement = character_halo2_block(actor->character_index, offsetof(struct character_definition_halo2, movement_settings),
		sizeof(struct character_movement_halo2), 0);
	if (movement)
	{
		if (movement->flags & AI_FIRING_POSITIONS_HALO2_MOVEMENT_FLIGHT_FLAG)
		{
			request->allows_perches &= (boolean)((movement->flags >> AI_FIRING_POSITIONS_HALO2_MOVEMENT_PERCH_BIT) & 1);
			if (request->allows_perches)
				request->checks_perch_flight = TRUE;
			request->can_fly_without_landing = TRUE;
		}
		else
			request->allows_perches = FALSE;
	}
	else
	{
		request->allows_perches = FALSE;
		request->can_fly_without_landing = FALSE;
		request->checks_perch_flight = FALSE;
	}
	request->line_count = 0;
	request->firing_line_count = 0;
	request->clearance_line_count = 0;
}

/* ---------- private code: the scoring rules (firing_position_scoring.cpp) */

/* K firing_position_apply_common_scores (@retail 0x25dd50). (The hazard's
and the forward bearing's rules come with the hazards and forward flight)
*/
static void ai_firing_positions_halo2_apply_common_scores(
	long actor_index,
	struct ai_firing_position_request_halo2 *request,
	short count,
	struct ai_firing_position_candidate_halo2 *positions)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	short i;

	for (i = 0; i < count; i++)
	{
		struct ai_firing_position_candidate_halo2 *position = &positions[i];

		if (!position->is_valid)
			continue;
		if (ai_firing_positions_halo2_in_history(actor_index, position->reference))
		{
			position->is_flagged = TRUE;
			if (!request->allows_flagged_positions)
			{
				position->is_valid = FALSE;
				continue;
			}
		}
		if (request->sphere_count > 0)
			position->score += AI_FIRING_POSITIONS_HALO2_EXCLUSION_SPHERE_BONUS;
	}
	for (i = 0; i < count; i++)
	{
		struct ai_firing_position_candidate_halo2 *position = &positions[i];

		if (!position->is_valid)
			continue;
		if (request->uses_flag_bonus &&
			(request->preferred_flags & (short)position->definition->flags) == (short)position->definition->flags)
			position->score += AI_FIRING_POSITIONS_HALO2_PREFERRED_USAGE_BONUS;
		if (position->has_on_foot_bonus && actor->vehicle_index == NONE)
			position->score += AI_FIRING_POSITIONS_HALO2_PREFERRED_ON_FOOT_AREA_BONUS;
	}
	if (request->has_preferred_position)
	{
		for (i = 0; i < count; i++)
		{
			if (positions[i].is_valid &&
				ai_firing_positions_halo2_reference_equal(positions[i].reference, request->preferred_reference))
				positions[i].score += AI_FIRING_POSITIONS_HALO2_PREFERRED_POSITION_BONUS;
		}
	}
}

/* K firing_position_score_weapon_range (@retail 0x25eea0). (A driver's
riders' weapons come with the vehicles; no clearance lines without the
clumps) */
static void ai_firing_positions_halo2_score_weapon_range(
	long actor_index,
	struct ai_firing_position_request_halo2 *request,
	short count,
	struct ai_firing_position_candidate_halo2 *positions)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_weapon_halo2 *weapon = ai_actors_halo2_weapon_settings(actor);
	real maximum_range, minimum_range;
	short i;

	if (!weapon)
		return;
	ai_firing_positions_halo2_engagement_limits(actor_index, &minimum_range, &maximum_range);
	for (i = 0; i < count; i++)
	{
		struct ai_firing_position_candidate_halo2 *position = &positions[i];
		real distance;

		if (!position->is_valid || !request->has_point)
			continue;
		distance = (real)sqrt(position->target_distance_squared);
		if (weapon->maximum_firing_range > 0.0f)
		{
			real full_bonus_range = weapon->maximum_firing_range * AI_FIRING_POSITIONS_HALO2_WEAPON_FULL_RANGE_FRACTION;

			position->score += full_bonus_range > distance ? AI_FIRING_POSITIONS_HALO2_WEAPON_RANGE_BONUS :
				AI_FIRING_POSITIONS_HALO2_WEAPON_RANGE_BONUS * (full_bonus_range / distance);
		}
		if (maximum_range > 0.0f && maximum_range > distance)
		{
			real minimum = minimum_range > request->character_minimum_range ? minimum_range :
				request->character_minimum_range;
			real margin = maximum_range - distance;
			real bonus = 0.0f;

			if (minimum > 0.0f && margin > distance - minimum)
				margin = distance - minimum;
			if (margin > AI_FIRING_POSITIONS_HALO2_PREFERRED_RANGE_MARGIN)
				bonus = AI_FIRING_POSITIONS_HALO2_PREFERRED_RANGE_BONUS;
			else if (margin > 0.0f)
				bonus = AI_FIRING_POSITIONS_HALO2_PREFERRED_RANGE_BONUS * (margin / AI_FIRING_POSITIONS_HALO2_PREFERRED_RANGE_MARGIN);
			position->score += bonus;
		}
		if (position->definition->binding_index == request->target_path_point.binding_index)
			position->score += AI_FIRING_POSITIONS_HALO2_MATCHING_BINDING_BONUS;
	}
}

/* K firing_position_score_squad_spacing (@retail 0x25f290). (The leader
of an order that targets a player and the clumps' firing lines come with
their systems) */
static void ai_firing_positions_halo2_score_squad_spacing(
	long actor_index,
	struct ai_firing_position_request_halo2 *request,
	short count,
	struct ai_firing_position_candidate_halo2 *positions)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	real weight = AI_FIRING_POSITIONS_HALO2_SQUAD_APPROACH_MAXIMUM_WEIGHT;
	short i;

	if (request->prefers_forward_positions)
		return;
	if (request->has_point)
	{
		struct character_weapon_halo2 *weapon = ai_actors_halo2_weapon_settings(actor);

		if (weapon)
		{
			if (!(request->target_distance > weapon->maximum_firing_range * AI_FIRING_POSITIONS_HALO2_SQUAD_APPROACH_RANGE_SCALE))
			{
				if (request->target_distance > weapon->maximum_firing_range)
					weight = (1.0f - (request->target_distance - weapon->maximum_firing_range) *
						weapon->maximum_firing_range * 2.0f) * weight;
			}
			else
				weight = AI_FIRING_POSITIONS_HALO2_SQUAD_APPROACH_MINIMUM_WEIGHT;
			if (!(weight > AI_FIRING_POSITIONS_HALO2_SQUAD_APPROACH_MINIMUM_WEIGHT))
				weight = AI_FIRING_POSITIONS_HALO2_SQUAD_APPROACH_MINIMUM_WEIGHT;
		}
	}
	if (weight > 0.0f)
	{
		for (i = 0; i < count; i++)
		{
			if (positions[i].is_valid && request->travel_score_range > positions[i].approach_length)
			{
				real fraction = positions[i].approach_length / request->travel_score_range;

				positions[i].score += (1.0f - fraction > 0.0f ? 1.0f - fraction : 0.0f) * weight;
			}
		}
	}
}

/* K firing_position_weight_alignment (@retail 0x25eb00) */
static void ai_firing_positions_halo2_weight_alignment(
	long actor_index,
	struct ai_firing_position_request_halo2 *request,
	short count,
	struct ai_firing_position_candidate_halo2 *positions)
{
	short i;

	(void)actor_index;
	if (!request->has_point || !request->needs_target_path_direction || !request->has_preferred_direction)
		return;
	for (i = 0; i < count; i++)
	{
		if (positions[i].is_valid)
			positions[i].score *= (real)fabs((double)request->preferred_direction.i * positions[i].target_path_direction.i +
				(double)request->preferred_direction.j * positions[i].target_path_direction.j +
				(double)request->preferred_direction.k * positions[i].target_path_direction.k);
	}
}

/* K firing_position_score_area_proximity (firing_position_scoring.cpp
@retail 0x25ec90): a squad-area search scores a short approach, up to 8
points, falling to zero at travel_score_range; an area restriction flags
dynamic positions and fixed ones outside the area */
static void ai_firing_positions_halo2_score_area_proximity(
	struct ai_firing_position_request_halo2 *request,
	short count,
	struct ai_firing_position_candidate_halo2 *positions)
{
	short i;

	if (request->travel_score_range > 0.0f)
	{
		for (i = 0; i < count; i++)
		{
			if (positions[i].is_valid)
			{
				real bonus = (1.0f - positions[i].approach_length / request->travel_score_range) *
					AI_FIRING_POSITIONS_HALO2_AREA_APPROACH_BONUS;

				if (0.0f > bonus)
					bonus = 0.0f;
				positions[i].score += bonus;
			}
		}
	}
	if (request->restricts_to_area)
	{
		for (i = 0; i < count; i++)
		{
			struct ai_firing_position_candidate_halo2 *position = &positions[i];

			if (position->is_valid && ((position->reference.block_or_type & AI_FIRING_POSITIONS_HALO2_DYNAMIC_FLAG) ||
				position->reference.block_or_type != request->required_zone_index ||
				position->definition->area_index != request->required_area_index))
			{
				position->is_flagged = TRUE;
				if (!request->allows_flagged_positions)
					position->is_valid = FALSE;
			}
		}
	}
}

/* K firing_position_score_cover_edges (firing_position_scoring.cpp
@retail 0x25e430): a scenario position marked for cover whose short trace
toward the target ends on a cover edge's corner earns 4 and keeps the
corner; in combat and inspection a right or left corner moves the
position to its peek point. (The dynamic markers' sides come with the
dynamic firing points) */
static void ai_firing_positions_halo2_score_cover_edges(
	long actor_index,
	struct ai_firing_position_request_halo2 *request,
	short count,
	struct ai_firing_position_candidate_halo2 *positions)
{
	short i;

	(void)actor_index;
	if (!request->needs_direct_target_direction)
		return;
	for (i = 0; i < count; i++)
	{
		struct ai_firing_position_candidate_halo2 *position = &positions[i];
		real_vector3d direction;
		real_point3d point;
		real_vector3d normal;
		short side;

		if (!position->is_valid || !(position->definition->flags & AI_FIRING_POSITIONS_HALO2_COVER_FLAG))
			continue;
		if (position->reference.block_or_type & AI_FIRING_POSITIONS_HALO2_DYNAMIC_FLAG)
			continue;
		ai_halo2_statistics()->cover_edge_checks++;
		direction.i = position->direct_target_direction.i * -1.0f;
		direction.j = position->direct_target_direction.j * -1.0f;
		direction.k = position->direct_target_direction.k * -1.0f;
		if (!ai_path_halo2_find_cover_corner(position->definition->sector_index, position->definition->binding_index,
				&position->definition->position, &direction, &point, &normal, &side) || !side)
			continue;
		position->cover_side = side;
		position->cover_point = point;
		position->cover_normal = normal;
		position->score += AI_FIRING_POSITIONS_HALO2_USABLE_COVER_BONUS;
		if (request->has_point &&
			(request->type == _firing_position_halo2_search_combat || request->type == _firing_position_halo2_search_inspection) &&
			(side == AI_FIRING_POSITIONS_HALO2_COVER_SIDE_RIGHT || side == AI_FIRING_POSITIONS_HALO2_COVER_SIDE_LEFT))
		{
			struct path_node_position_halo2 peek;
			real_vector3d perpendicular;

			perpendicular.i = 0.0f - normal.j;
			perpendicular.j = normal.i;
			perpendicular.k = 0.0f;
			peek.point.x = point.x - normal.i * AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SETBACK;
			peek.point.y = point.y - normal.j * AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SETBACK;
			peek.point.z = point.z - normal.k * AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SETBACK;
			if (side == AI_FIRING_POSITIONS_HALO2_COVER_SIDE_RIGHT)
			{
				peek.point.x -= perpendicular.i * AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SIDE_OFFSET;
				peek.point.y -= perpendicular.j * AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SIDE_OFFSET;
				peek.point.z -= perpendicular.k * AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SIDE_OFFSET;
			}
			else
			{
				peek.point.x += perpendicular.i * AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SIDE_OFFSET;
				peek.point.y += perpendicular.j * AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SIDE_OFFSET;
				peek.point.z += perpendicular.k * AI_FIRING_POSITIONS_HALO2_COVER_PEEK_SIDE_OFFSET;
			}
			peek.binding_index = position->definition->binding_index;
			ai_path_halo2_world_position(&peek, &position->position);
		}
		ai_halo2_statistics()->cover_edges_found++;
	}
}

/* K firing_position_score_candidates (@retail 0x260060) over the first
table: the combat search's rules, the squad area's and the cover edges.
(The other searches' rules come with their behaviors) */
static void ai_firing_positions_halo2_score_candidates(
	long actor_index,
	short count,
	struct ai_firing_position_request_halo2 *request,
	struct ai_firing_position_candidate_halo2 *positions)
{
	ai_firing_positions_halo2_apply_common_scores(actor_index, request, count, positions);
	if (request->type == _firing_position_halo2_search_combat)
		ai_firing_positions_halo2_score_weapon_range(actor_index, request, count, positions);
	if (request->type == _firing_position_halo2_search_combat || request->type == _firing_position_halo2_search_cover ||
		request->type == _firing_position_halo2_search_inspection || request->type == _firing_position_halo2_search_avoid_hazard)
		ai_firing_positions_halo2_score_squad_spacing(actor_index, request, count, positions);
	if (request->type == _firing_position_halo2_search_combat)
		ai_firing_positions_halo2_weight_alignment(actor_index, request, count, positions);
	if (request->type == _firing_position_halo2_search_squad_area)
		ai_firing_positions_halo2_score_area_proximity(request, count, positions);
	if (request->type == _firing_position_halo2_search_combat || request->type == _firing_position_halo2_search_cover ||
		request->type == _firing_position_halo2_search_inspection)
		ai_firing_positions_halo2_score_cover_edges(actor_index, request, count, positions);
}

/* K firing_position_score_combat_visibility (@retail 0x25ff90) */
static boolean ai_firing_positions_halo2_score_combat_visibility(
	struct ai_firing_position_request_halo2 *request,
	struct ai_firing_position_candidate_halo2 *position)
{
	if (request->has_point)
	{
		if (!position)
			request->remaining_score_bonus += request->allows_blocked_views ? AI_FIRING_POSITIONS_HALO2_OPTIONAL_CLEAR_VIEW_BONUS :
				AI_FIRING_POSITIONS_HALO2_COMBAT_CLEAR_VIEW_BONUS;
		else
		{
			real bonus = 0.0f;

			switch (position->visibility_rating)
			{
			case _ai_halo2_sight_partial:
				bonus = request->allows_blocked_views ? AI_FIRING_POSITIONS_HALO2_OPTIONAL_PARTIAL_VIEW_BONUS :
					AI_FIRING_POSITIONS_HALO2_COMBAT_PARTIAL_VIEW_BONUS;
				break;
			case _ai_halo2_sight_clear:
				bonus = request->allows_blocked_views ? AI_FIRING_POSITIONS_HALO2_OPTIONAL_CLEAR_VIEW_BONUS :
					AI_FIRING_POSITIONS_HALO2_COMBAT_CLEAR_VIEW_BONUS;
				break;
			default:
				if (!request->allows_blocked_views)
				{
					position->is_flagged = TRUE;
					if (!request->allows_flagged_positions)
						position->is_valid = FALSE;
				}
				break;
			}
			position->score += bonus;
		}
	}
	return position ? position->is_valid : TRUE;
}

/* K firing_position_score_access (@retail 0x25fb60). (Flight access
waits with flight: a position that needs it is flagged) */
static boolean ai_firing_positions_halo2_score_access(
	struct ai_firing_position_request_halo2 *request,
	struct ai_firing_position_candidate_halo2 *position)
{
	if (request->uses_flight_paths || (request->checks_perch_flight && (!position || position->is_perch)) ||
		(request->can_fly_without_landing && (!position || position->skips_landing)))
	{
		if (!position)
			request->remaining_score_bonus += AI_FIRING_POSITIONS_HALO2_FLIGHT_ACCESS_BONUS;
		else if (position->is_valid)
		{
			position->is_flagged = TRUE;
			if (!request->allows_flagged_positions)
				position->is_valid = FALSE;
		}
	}
	return position ? position->is_valid : TRUE;
}

/* K firing_position_finalize_candidate (@retail 0x2600a0) over the second
table, the combat search's rules; without a candidate, whether the search
may stop early (the rules add their largest bonus) */
static boolean ai_firing_positions_halo2_finalize_candidate(
	struct ai_firing_position_request_halo2 *request,
	struct ai_firing_position_candidate_halo2 *position)
{
	boolean result = TRUE;

	if (request->type == _firing_position_halo2_search_combat || request->type == _firing_position_halo2_search_avoid_hazard)
		result = ai_firing_positions_halo2_score_combat_visibility(request, position);
	if (result)
		result = ai_firing_positions_halo2_score_access(request, position);
	return result;
}

/* K firing_position_is_ranked_lower (@retail 0x2600e0) */
static boolean ai_firing_positions_halo2_is_ranked_lower(long first_index, long second_index)
{
	struct ai_firing_position_candidate_halo2 *first = &ai_firing_positions_halo2_ranked[first_index];
	struct ai_firing_position_candidate_halo2 *second = &ai_firing_positions_halo2_ranked[second_index];

	if (first->is_valid != second->is_valid)
		return !first->is_valid;
	if (first->is_flagged != second->is_flagged)
		return first->is_flagged;
	if (first->score > second->score)
		return FALSE;
	return second->score > first->score;
}

/* K c_array_sorter::shortsort_4byte (array_sort.cpp @retail 0x13e0e0) */
static void ai_firing_positions_halo2_shortsort(long *lo, long *hi)
{
	while (hi > lo)
	{
		long *max = lo, *element, swap;

		for (element = lo + 1; element <= hi; element++)
		{
			if (ai_firing_positions_halo2_is_ranked_lower(*element, *max))
				max = element;
		}
		swap = *max;
		*max = *hi;
		*hi = swap;
		hi--;
	}
}

/* K c_array_sorter::sort_4byte (array_sort.cpp @retail 0x13de30) */
static void ai_firing_positions_halo2_sort(long *elements, unsigned long count)
{
	long *lo_stack[AI_FIRING_POSITIONS_HALO2_SORT_STACK_SIZE];
	long *hi_stack[AI_FIRING_POSITIONS_HALO2_SORT_STACK_SIZE];
	long stack_index = 0;
	long *lo, *hi;

	if (count < 2)
		return;
	lo = elements;
	hi = elements + (count - 1);
	for (;;)
	{
		unsigned long size = (unsigned long)(hi - lo) + 1;

		if (size <= AI_FIRING_POSITIONS_HALO2_SORT_CUTOFF)
			ai_firing_positions_halo2_shortsort(lo, hi);
		else
		{
			long *middle = lo + (size / 2);
			long swap = *middle, *lo_scan, *hi_scan;

			*middle = *lo;
			*lo = swap;
			lo_scan = lo;
			hi_scan = hi + 1;
			for (;;)
			{
				do
					lo_scan++;
				while (lo_scan <= hi && !ai_firing_positions_halo2_is_ranked_lower(*lo_scan, *lo));
				do
					hi_scan--;
				while (hi_scan > lo && !ai_firing_positions_halo2_is_ranked_lower(*lo, *hi_scan));
				if (hi_scan < lo_scan)
					break;
				swap = *lo_scan;
				*lo_scan = *hi_scan;
				*hi_scan = swap;
			}
			swap = *lo;
			*lo = *hi_scan;
			*hi_scan = swap;
			if (hi_scan - 1 - lo >= hi - lo_scan)
			{
				if (lo + 1 < hi_scan)
				{
					lo_stack[stack_index] = lo;
					hi_stack[stack_index] = hi_scan - 1;
					stack_index++;
				}
				if (lo_scan < hi)
				{
					lo = lo_scan;
					continue;
				}
			}
			else
			{
				if (lo_scan < hi)
				{
					lo_stack[stack_index] = lo_scan;
					hi_stack[stack_index] = hi;
					stack_index++;
				}
				if (lo + 1 < hi_scan)
				{
					hi = hi_scan - 1;
					continue;
				}
			}
		}
		stack_index--;
		if (stack_index < 0)
			break;
		lo = lo_stack[stack_index];
		hi = hi_stack[stack_index];
	}
}

/* ---------- private code: the selection */

/* K firing_position_evaluate_fallback (@retail 0x260160) */
static boolean ai_firing_positions_halo2_evaluate_fallback(
	long actor_index,
	struct ai_firing_position_request_halo2 *request,
	struct ai_firing_position_candidate_halo2 *position)
{
	long sector_count = ai_path_halo2_sector_count();

	position->score = 0.0f;
	position->score_before_finalization = 0.0f;
	position->is_valid = TRUE;
	position->is_flagged = FALSE;
	if (!request->uses_flight_paths && (sector_count <= 0 || position->definition->sector_index < 0 ||
		position->definition->sector_index >= sector_count))
	{
		position->is_valid = FALSE;
		position->is_flagged = TRUE;
	}
	if (position->is_valid)
	{
		ai_firing_positions_halo2_score_candidates(actor_index, 1, request, position);
		if (position->is_valid)
		{
			if (request->has_point)
				ai_firing_positions_halo2_classify_visibility(actor_index, request, position);
			position->score_before_finalization = position->score;
			position->is_valid = ai_firing_positions_halo2_finalize_candidate(request, position);
		}
	}
	return position->is_valid;
}

/* K firing_position_measure_target_offset (firing_position_search.cpp) */
static void ai_firing_positions_halo2_measure_target_offset(struct ai_firing_position_candidate_halo2 *entry,
	struct ai_firing_position_request_halo2 const *request)
{
	real_vector3d delta;

	ai_firing_positions_halo2_between(&request->point, &entry->position, &delta);
	if (ai_firing_positions_halo2_dot(&delta, &delta) < AI_FIRING_POSITIONS_HALO2_TARGET_PATH_DISTANCE_LIMIT *
		AI_FIRING_POSITIONS_HALO2_TARGET_PATH_DISTANCE_LIMIT)
	{
		entry->target_path_distance = ai_firing_positions_halo2_normalize(&delta);
		if (request->needs_target_path_direction)
			entry->target_path_direction = delta;
	}
}

/* K point_to_segment_distance_squared (quaternion_and_segment_math.cpp
@retail 0x11e000) */
static real ai_firing_positions_halo2_point_to_segment_distance_squared(real_point3d const *point,
	real_point3d const *segment_start, real_vector3d const *displacement)
{
	real length_squared = ai_firing_positions_halo2_dot(displacement, displacement);
	real_vector3d start_to_point;

	if (length_squared > AI_FIRING_POSITIONS_HALO2_REAL_EPSILON)
	{
		real fraction;
		real_vector3d offset;

		ai_firing_positions_halo2_between(segment_start, point, &start_to_point);
		fraction = ai_firing_positions_halo2_dot(&start_to_point, displacement) / length_squared;
		fraction = -(fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction));
		offset.i = start_to_point.i + displacement->i * fraction;
		offset.j = start_to_point.j + displacement->j * fraction;
		offset.k = start_to_point.k + displacement->k * fraction;
		return ai_firing_positions_halo2_dot(&offset, &offset);
	}
	ai_firing_positions_halo2_between(point, segment_start, &start_to_point);
	return ai_firing_positions_halo2_dot(&start_to_point, &start_to_point);
}

/* K firing_position_select_best_candidate (firing_position_selection.cpp
@retail 0x260670). (Ours until they come: the target repeller, which only
inspection, cover and retreat ask for, and the hazards' repeller) */
static struct ai_reference_halo2 ai_firing_positions_halo2_select_best_candidate(
	long actor_index,
	struct ai_firing_position_request_halo2 *request,
	struct ai_firing_position_candidate_halo2 *entries,
	short count,
	struct ai_firing_position_candidate_halo2 *reported_entry,
	long *reported_owner,
	struct ai_path_halo2_search *scratch,
	boolean *has_reusable_path_data)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_globals_halo2 *globals = (struct ai_globals_halo2 *)main_halo2_storage.ai_globals;
	struct ai_reference_halo2 result = ai_firing_positions_halo2_none();
	boolean has_candidate_in_range = FALSE, has_route_at_or_beyond_limit = FALSE;
	short best_index = NONE;
	real best_score = 0.0f;
	short index;

	*has_reusable_path_data = FALSE;
	if (globals)
		globals->searched_firing_positions = TRUE;
	ai_firing_positions_halo2_searches++;
	if (count == 0)
	{
		ai_firing_positions_halo2_clear_history(actor_index);
		return result;
	}
	if (request->has_point && request->needs_target_path)
	{
		if (request->uses_flight_paths)
		{
			for (index = 0; index < count; index++)
				ai_firing_positions_halo2_measure_target_offset(&entries[index], request);
		}
		else if (request->target_sector_index != NONE)
		{
			struct ai_path_halo2_source source;
			struct ai_path_halo2_settings settings;
			struct character_movement_halo2 *movement = character_halo2_block(actor->character_index,
				offsetof(struct character_definition_halo2, movement_settings), sizeof(struct character_movement_halo2), 0);
			struct ai_path_halo2_search *target_path = ai_path_halo2_scratch_get();

			ai_path_halo2_source_initialize(&source, movement ? movement->radius : 0.0f, actor->can_cross_broken_surfaces[0],
				NONE, 0.0f);
			ai_path_halo2_source_assign_origin(&source, &request->target_path_point, request->target_sector_index);
			source.distance_limit_valid = TRUE;
			source.distance_limit = AI_FIRING_POSITIONS_HALO2_TARGET_PATH_DISTANCE_LIMIT;
			ai_path_halo2_build_settings(actor_index, &settings);
			if (target_path)
			{
				ai_path_halo2_search_initialize(target_path, NULL, &settings, &source);
				ai_path_halo2_search_run(target_path);
				for (index = 0; index < count; index++)
				{
					struct ai_firing_position_candidate_halo2 *entry = &entries[index];

					if ((entry->is_perch && request->checks_perch_flight) || (entry->skips_landing && request->can_fly_without_landing))
						ai_firing_positions_halo2_measure_target_offset(entry, request);
					else
						ai_path_halo2_estimate_distance(target_path, entry->definition->sector_index,
							(struct path_node_position_halo2 const *)entry->definition, &entry->target_path_distance, NULL,
							request->needs_target_path_direction ? &entry->target_path_direction : NULL);
				}
				ai_path_halo2_scratch_release(target_path);
			}
		}
	}
	else if (request->needs_target_path_direction)
	{
		for (index = 0; index < count; index++)
		{
			ai_firing_positions_halo2_between(&request->point, &entries[index].position, &entries[index].target_path_direction);
			ai_firing_positions_halo2_normalize(&entries[index].target_path_direction);
		}
	}
	if (request->needs_direct_target_direction)
	{
		for (index = 0; index < count; index++)
		{
			ai_firing_positions_halo2_between(&request->point, &entries[index].position, &entries[index].direct_target_direction);
			ai_firing_positions_halo2_normalize(&entries[index].direct_target_direction);
		}
	}
	if (!request->uses_flight_paths && scratch)
	{
		struct ai_path_halo2_source source;
		struct ai_path_halo2_settings settings;

		ai_path_halo2_initialize_actor_source(actor_index, &source);
		source.distance_limit_valid = TRUE;
		source.distance_limit = request->maximum_distance;
		ai_path_halo2_build_settings(actor_index, &settings);
		ai_path_halo2_search_initialize(scratch, NULL, &settings, &source);
		if (ai_path_halo2_search_run(scratch))
			*has_reusable_path_data = TRUE;
	}
	for (index = 0; index < count; index++)
	{
		struct ai_firing_position_candidate_halo2 *entry = &entries[index];
		real_vector3d delta;

		if (request->has_point)
		{
			real_vector3d offset;

			ai_firing_positions_halo2_between(&request->point, &entry->position, &offset);
			entry->target_distance_squared = ai_firing_positions_halo2_dot(&offset, &offset);
		}
		ai_firing_positions_halo2_between(&actor->position, &entry->position, &delta);
		if (ai_firing_positions_halo2_dot(&delta, &delta) < request->maximum_distance * request->maximum_distance)
		{
			if (!request->uses_flight_paths && !(entry->is_perch && request->checks_perch_flight) &&
				!(entry->skips_landing && request->can_fly_without_landing))
			{
				if (scratch)
					ai_path_halo2_estimate_distance(scratch, entry->definition->sector_index,
						(struct path_node_position_halo2 const *)entry->definition, &entry->approach_length, &entry->path_clearance,
						request->checks_hazard_clearance ? &entry->initial_travel_direction : NULL);
			}
			else
			{
				entry->path_clearance = (real)sqrt(ai_firing_positions_halo2_point_to_segment_distance_squared(&request->point,
					&actor->position, &delta));
				entry->approach_length = ai_firing_positions_halo2_normalize(&delta);
				if (request->checks_hazard_clearance)
					entry->initial_travel_direction = delta;
			}
		}
		if (request->maximum_distance > entry->approach_length)
			has_candidate_in_range = TRUE;
		else
		{
			entry->is_valid = FALSE;
			if (FLT_MAX > entry->approach_length)
				has_route_at_or_beyond_limit = TRUE;
		}
	}
	if (!has_candidate_in_range && !has_route_at_or_beyond_limit && !request->uses_flight_paths && !actor->is_airborne &&
		(actor->path_location_sector_index == NONE || (*has_reusable_path_data && count > 0 &&
			ai_path_halo2_search_node_count(scratch) < AI_FIRING_POSITIONS_HALO2_ISOLATED_SEARCH_MINIMUM_NODES)))
		actor->isolated_search_count++;
	else
		actor->isolated_search_count = 0;
	if (request->allows_random_fallback && !has_candidate_in_range)
	{
		best_index = (short)((main_halo2_random(main_halo2_deterministic_seed()) * (unsigned long)count) >> 16);
		*has_reusable_path_data = FALSE;
		ai_firing_positions_halo2_clear_history(actor_index);
		if (!ai_firing_positions_halo2_evaluate_fallback(actor_index, request, &entries[best_index]))
			best_index = NONE;
	}
	else
	{
		static long order[AI_FIRING_POSITIONS_HALO2_MAXIMUM_CANDIDATES];
		short rank;

		ai_firing_positions_halo2_score_candidates(actor_index, count, request, entries);
		for (index = 0; index < count; index++)
			order[index] = index;
		ai_firing_positions_halo2_ranked = entries;
		ai_firing_positions_halo2_sort(order, (unsigned long)count);
		request->remaining_score_bonus = 0.0f;
		request->can_stop = ai_firing_positions_halo2_finalize_candidate(request, NULL);
		for (rank = 0; rank < count; rank++)
		{
			struct ai_firing_position_candidate_halo2 *entry = &entries[order[rank]];

			if (!entry->is_valid)
				break;
			if (request->can_stop && best_score >= entry->score + request->remaining_score_bonus)
				break;
			if (request->has_point)
				ai_firing_positions_halo2_classify_visibility(actor_index, request, entry);
			entry->score_before_finalization = entry->score;
			if (ai_firing_positions_halo2_finalize_candidate(request, entry) && entry->score > best_score)
			{
				best_index = (short)order[rank];
				best_score = entry->score;
			}
		}
	}
	if (best_index == NONE)
		return result;
	if (reported_entry)
		*reported_entry = entries[best_index];
	result = entries[best_index].reference;
	if (reported_owner)
	{
		long owner = ai_firing_positions_halo2_claimant(result);

		*reported_owner = owner != actor_index ? owner : NONE;
	}
	if (actor->uses_search_areas && !actor->searching_flag && !entries[best_index].is_in_search_area)
		actor->uses_search_areas = FALSE;
	return result;
}

/* K actor_find_firing_position (actor_firing_position_request.cpp
@retail 0x2605d0) */
static struct ai_reference_halo2 ai_firing_positions_halo2_find(
	long actor_index,
	struct ai_firing_position_request_halo2 *request,
	struct ai_firing_position_candidate_halo2 *reported_entry,
	long *reported_owner,
	struct ai_path_halo2_search *scratch,
	boolean *path_found)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	short count;

	if (actor->is_swarm)
		return ai_firing_positions_halo2_none();
	ai_firing_positions_halo2_search_prepare(actor_index, request);
	if (actor->searching_flag)
		actor->uses_search_areas = TRUE;
	count = ai_firing_positions_halo2_collect_candidates(actor_index, ai_firing_positions_halo2_candidates,
		AI_FIRING_POSITIONS_HALO2_MAXIMUM_CANDIDATES, request);
	return ai_firing_positions_halo2_select_best_candidate(actor_index, request, ai_firing_positions_halo2_candidates,
		count, reported_entry, reported_owner, scratch, path_found);
}

/* K firing_position_search_with_fallback (firing_position_search.cpp
@retail 0x261280) */
static struct ai_reference_halo2 ai_firing_positions_halo2_search_with_fallback(
	struct ai_firing_position_request_halo2 *request,
	long actor_index,
	struct ai_firing_position_candidate_halo2 *entry,
	long *other_claimant_index_out,
	struct ai_path_halo2_search *scratch,
	boolean *has_valid_search_path_out)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 none = ai_firing_positions_halo2_none();
	struct ai_reference_halo2 reference;
	boolean has_claim = !ai_firing_positions_halo2_reference_equal(actor->claimed_firing_position, none);

	request->allows_random_fallback = !(has_claim && actor->can_reuse_firing_position);
	reference = ai_firing_positions_halo2_find(actor_index, request, entry, other_claimant_index_out, scratch,
		has_valid_search_path_out);
	if (ai_firing_positions_halo2_reference_equal(reference, none) && has_claim && actor->can_reuse_firing_position)
	{
		reference = actor->claimed_firing_position;
		if (entry && ai_firing_positions_halo2_candidate_initialize(reference, entry))
		{
			if (request->has_point)
			{
				real_vector3d delta;

				ai_firing_positions_halo2_between(&request->point, &entry->position, &delta);
				entry->target_distance_squared = delta.k * delta.k + delta.i * delta.i + delta.j * delta.j;
			}
			if (!ai_firing_positions_halo2_evaluate_fallback(actor_index, request, entry))
				reference = none;
		}
		*other_claimant_index_out = NONE;
		*has_valid_search_path_out = FALSE;
	}
	return reference;
}

/* K actor_adopt_firing_position (firing_position_ownership.cpp @retail
0x2626b0) */
static struct ai_reference_halo2 ai_firing_positions_halo2_adopt(
	long actor_index,
	struct ai_reference_halo2 reference,
	long other_actor_index,
	struct ai_path_halo2_search *scratch,
	boolean has_reusable_path_data,
	boolean set_movement_goal)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 none = ai_firing_positions_halo2_none();

	if (ai_firing_positions_halo2_reference_equal(reference, none))
	{
		ai_movement_halo2_hold_position(actor_index);
		ai_firing_positions_halo2_claim(actor_index, none);
		return actor->claimed_firing_position;
	}
	if (!ai_firing_positions_halo2_reference_equal(actor->claimed_firing_position, none) &&
		!ai_firing_positions_halo2_reference_equal(actor->claimed_firing_position, reference))
		ai_firing_positions_halo2_remember(actor_index, actor->claimed_firing_position, TRUE);
	if (other_actor_index != NONE && actor_halo2_get(other_actor_index))
	{
		ai_movement_halo2_hold_position(other_actor_index);
		ai_firing_positions_halo2_claim(other_actor_index, none);
	}
	if (!ai_firing_positions_halo2_reference_equal(actor->claimed_firing_position, reference))
	{
		ai_firing_positions_halo2_claim(actor_index, reference);
		actor->can_reuse_firing_position = !has_reusable_path_data;
		actor->has_evaded = FALSE;
	}
	if (set_movement_goal)
	{
		struct firing_position_halo2 *definition = ai_firing_positions_halo2_resolve(reference);

		if (definition)
		{
			boolean started;

			if (definition->flags & AI_FIRING_POSITIONS_HALO2_PERCH_FLAG)
				started = ai_movement_halo2_set_firing_position_goal(actor_index, _actor_halo2_goal_perch, reference,
					has_reusable_path_data ? scratch : NULL, FALSE);
			else if (!(definition->flags & AI_FIRING_POSITIONS_HALO2_STANDING_FLAG))
				started = ai_movement_halo2_set_firing_position_goal(actor_index, _actor_halo2_goal_direct_firing_position,
					reference, has_reusable_path_data ? scratch : NULL, TRUE);
			else
				started = ai_movement_halo2_set_firing_position_goal(actor_index, _actor_halo2_goal_firing_position,
					reference, has_reusable_path_data ? scratch : NULL, FALSE);
			if (started)
				return actor->claimed_firing_position;
		}
		ai_firing_positions_halo2_claim(actor_index, none);
	}
	return actor->claimed_firing_position;
}

/* K firing_position_is_suitable (firing_position_search.cpp @retail
0x2613d0): the position, alone as a candidate, survives the filters and
the selection */
static boolean ai_firing_positions_halo2_is_suitable(
	long actor_index,
	struct ai_reference_halo2 reference,
	struct ai_firing_position_request_halo2 *request)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct firing_position_halo2 *definition = ai_firing_positions_halo2_resolve(reference);
	struct ai_firing_position_candidate_halo2 entry, output;
	struct ai_path_halo2_search *scratch;
	struct ai_reference_halo2 selected;
	long reported_owner = NONE;
	boolean has_reusable_path_data = FALSE;
	boolean result = FALSE;

	if (!definition)
		return FALSE;
	ai_firing_positions_halo2_search_prepare(actor_index, request);
	if (!ai_firing_positions_halo2_is_eligible(request, actor_index, actor, reference) ||
		!ai_firing_positions_halo2_candidate_initialize(reference, &entry))
		return FALSE;
	/* the dynamic sets' cover sides come with the dynamic firing points */
	if (!(reference.block_or_type & AI_FIRING_POSITIONS_HALO2_DYNAMIC_FLAG))
	{
		unsigned long flags = (unsigned long)(long)(short)definition->flags;

		entry.has_on_foot_bonus = TRUE;
		entry.is_perch = (boolean)((flags >> AI_FIRING_POSITIONS_HALO2_PERCH_BIT) & 1);
		entry.skips_landing = (boolean)(~(flags >> AI_FIRING_POSITIONS_HALO2_STANDING_BIT) & 1);
	}
	scratch = ai_path_halo2_scratch_get();
	selected = ai_firing_positions_halo2_select_best_candidate(actor_index, request, &entry, 1, &output, &reported_owner,
		scratch, &has_reusable_path_data);
	if (ai_firing_positions_halo2_reference_equal(selected, reference))
		result = TRUE;
	ai_path_halo2_scratch_release(scratch);
	return result;
}

/* the request K actor_find_and_enter_cover and actor_behavior_cover_move
make. (Ours until it comes: the target repeller, weight 10 and radius 3,
see select_best_candidate) */
static void ai_firing_positions_halo2_cover_request(
	struct ai_firing_position_request_halo2 *request)
{
	memset(request, 0, sizeof(*request));
	request->type = _firing_position_halo2_search_cover;
	request->allows_random_fallback = TRUE;
	request->allows_perches = TRUE;
	request->target_root_index = NONE;
	request->target_sector_index = NONE;
	request->prop_ref_index = NONE;
	request->target_path_point.binding_index = NONE;
}

/* K actor_move_to_cover_position (actor_behavior_take_cover.cpp @retail
0x1ac9e0): a position with a cover side asks for the pose's goal (K
actor_set_cover_pose_goal @retail 0x1f4a20); without a usable pose the
actor claims the position itself and faces back along its last step.
(Ours until the units' cover poses come: no pose is available, so the
position itself is claimed, as K does when the pose can't be had) */
static boolean ai_firing_positions_halo2_move_to_cover(
	long actor_index,
	struct ai_reference_halo2 reference,
	struct ai_firing_position_candidate_halo2 const *candidate,
	struct ai_path_halo2_search *scratch,
	boolean has_reusable_path_data,
	long other_claimant_index,
	struct actor_cover_state_halo2 *state)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 adopted;

	(void)candidate;
	state->has_facing = FALSE;
	adopted = ai_firing_positions_halo2_adopt(actor_index, reference, other_claimant_index, scratch, has_reusable_path_data,
		TRUE);
	state->needs_position = FALSE;
	if (ai_firing_positions_halo2_reference_equal(adopted, ai_firing_positions_halo2_none()))
	{
		actor_halo2_get(actor_index)->can_update_path = FALSE;
		return FALSE;
	}
	state->has_pose = FALSE;
	ai_halo2_statistics()->cover_positions_claimed++;
	if (actor->path_count > 0)
	{
		struct path_node_position_halo2 const *path_end, *previous_point;

		ai_path_halo2_update_actor_location(actor_index);
		path_end = &actor->path[actor->path_count - 1].point;
		previous_point = actor->path_count > 1 ? &actor->path[actor->path_count - 2].point : &actor->path_location_point;
		ai_path_halo2_points_vector(path_end, previous_point, &state->facing);
		state->facing.k = 0.0f;
		state->has_facing = ai_firing_positions_halo2_normalize(&state->facing) > 0.0f;
	}
	return TRUE;
}

/* ---------- public code */

boolean ai_firing_positions_halo2_find_cover(
	long actor_index,
	struct actor_cover_state_halo2 *state)
{
	/* K actor_find_and_enter_cover (actor_behavior_take_cover.cpp @retail
	0x1acb50). (Ours until they come: the objects' cover markers, K
	actor_collect_object_cover_positions with the dynamic firing points,
	and the units' poses) */
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_firing_position_request_halo2 request;
	struct ai_firing_position_candidate_halo2 candidate;
	struct ai_path_halo2_search *scratch;
	struct ai_reference_halo2 reference;
	long other_claimant_index = NONE;
	boolean has_reusable_path_data = FALSE;
	boolean result;

	ai_halo2_statistics()->cover_searches++;
	state->is_in_cover = FALSE;
	state->has_pose = FALSE;
	if (!ai_firing_positions_halo2_reference_equal(actor->claimed_firing_position, ai_firing_positions_halo2_none()))
		ai_firing_positions_halo2_remember(actor_index, actor->claimed_firing_position, FALSE);
	ai_firing_positions_halo2_cover_request(&request);
	memset(&candidate, 0, sizeof(candidate));
	scratch = ai_path_halo2_scratch_get();
	reference = ai_firing_positions_halo2_find(actor_index, &request, &candidate, &other_claimant_index, scratch,
		&has_reusable_path_data);
	if (ai_firing_positions_halo2_reference_equal(reference, ai_firing_positions_halo2_none()))
	{
		result = FALSE;
		actor_halo2_get(actor_index)->can_update_path = FALSE;
	}
	else
		result = ai_firing_positions_halo2_move_to_cover(actor_index, reference, &candidate, scratch, has_reusable_path_data,
			other_claimant_index, state);
	ai_path_halo2_scratch_release(scratch);
	return result;
}

boolean ai_firing_positions_halo2_claimed_cover_is_suitable(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_firing_position_request_halo2 request;

	ai_firing_positions_halo2_cover_request(&request);
	return ai_firing_positions_halo2_is_suitable(actor_index, actor->claimed_firing_position, &request);
}

void ai_firing_positions_halo2_initialize(
	void)
{
	struct ai_halo2_hash_table *table = ai_firing_positions_halo2_owners();
	unsigned char *node_bytes;
	long i;

	if (!table)
		return;
	/* K fixed_hash_table_allocate's header (ours: written with the reset,
	the block is zeroed with the map) */
	memset(table, 0, offsetof(struct ai_halo2_hash_table, buckets));
	strncpy(table->name, "actor firing-position owners", sizeof(table->name) - 1);
	table->bucket_count = AI_FIRING_POSITIONS_HALO2_OWNER_BUCKETS;
	table->maximum_count = AI_FIRING_POSITIONS_HALO2_OWNER_NODES;
	table->data_size = sizeof(long);
	/* K hash_table_initialize */
	memset(table->buckets, 0, sizeof(table->buckets) + AI_FIRING_POSITIONS_HALO2_OWNER_NODES * sizeof(struct ai_halo2_hash_node));
	node_bytes = (unsigned char *)(table->buckets + AI_FIRING_POSITIONS_HALO2_OWNER_BUCKETS);
	table->free_list = 0;
	for (i = table->maximum_count; i > 0; i--)
	{
		struct ai_halo2_hash_node *node = (struct ai_halo2_hash_node *)node_bytes;

		node->next = table->free_list;
		table->free_list = xbox_address(node);
		node_bytes += sizeof(struct ai_halo2_hash_node);
	}
	ai_firing_positions_halo2_searches = 0;
}

struct firing_position_halo2 *ai_firing_positions_halo2_resolve(
	struct ai_reference_halo2 reference)
{
	struct firing_zone_halo2 *zone;

	if (ai_firing_positions_halo2_reference_equal(reference, ai_firing_positions_halo2_none()))
		return NULL;
	/* the dynamic sets come with the dynamic firing points */
	if (reference.block_or_type & AI_FIRING_POSITIONS_HALO2_DYNAMIC_FLAG)
		return NULL;
	zone = ai_firing_positions_halo2_zone((unsigned short)reference.block_or_type);
	if (!zone || reference.entry_index < 0 || reference.entry_index >= zone->positions.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&zone->positions, reference.entry_index, struct firing_position_halo2);
}

void ai_firing_positions_halo2_claim(
	long actor_index,
	struct ai_reference_halo2 reference)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 none = ai_firing_positions_halo2_none();

	if (!actor)
		return;
	if (!ai_firing_positions_halo2_reference_equal(actor->claimed_firing_position, none))
		ai_firing_positions_halo2_table_remove(ai_firing_positions_halo2_key(actor->claimed_firing_position));
	if (!ai_firing_positions_halo2_reference_equal(reference, none))
	{
		struct ai_halo2_hash_node *node = ai_firing_positions_halo2_table_lookup(ai_firing_positions_halo2_key(reference));

		if (node && node->data != NONE)
		{
			struct actor_halo2 *previous = actor_halo2_get(node->data);

			if (previous)
				previous->claimed_firing_position = none;
			node->data = actor_index;
		}
		else
			ai_firing_positions_halo2_table_insert(ai_firing_positions_halo2_key(reference), actor_index);
		ai_halo2_statistics()->firing_positions_claimed++;
	}
	actor->claimed_firing_position = reference;
}

void ai_firing_positions_halo2_remember(
	long actor_index,
	struct ai_reference_halo2 reference,
	boolean is_marked)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	boolean not_found = TRUE;
	long i;

	if (!actor || ai_firing_positions_halo2_reference_equal(reference, ai_firing_positions_halo2_none()))
		return;
	for (i = 0; i < AI_HALO2_FIRING_POSITION_HISTORY_COUNT; i++)
	{
		struct ai_reference_halo2 entry;

		memcpy(&entry, actor->firing_position_history[i], sizeof(entry));
		if (ai_firing_positions_halo2_reference_equal(reference, entry))
		{
			not_found = FALSE;
			if (!is_marked)
				actor->firing_position_history[i][4] = (unsigned char)is_marked;
		}
	}
	if (not_found)
	{
		actor->position_history_index = (short)((actor->position_history_index + 1) % AI_HALO2_FIRING_POSITION_HISTORY_COUNT);
		actor->firing_position_history[actor->position_history_index][4] = (unsigned char)is_marked;
		memcpy(actor->firing_position_history[actor->position_history_index], &reference, sizeof(reference));
	}
}

boolean ai_firing_positions_halo2_squad_has(
	long actor_index,
	struct ai_reference_halo2 reference,
	boolean exclude_default_areas)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_firing_positions_halo2_area_search iterator;
	short area_types;

	if (!actor || actor->squad_index == NONE)
		return FALSE;
	area_types = AI_FIRING_POSITIONS_HALO2_AREA_PREFERRED_FLAG;
	if (!exclude_default_areas)
		area_types |= AI_FIRING_POSITIONS_HALO2_AREA_DEFAULT_FLAG;
	if (actor->uses_search_areas)
		area_types |= AI_FIRING_POSITIONS_HALO2_AREA_SEARCH_FLAG;
	ai_firing_positions_halo2_begin_area_search(&iterator, (short)actor->squad_index, area_types,
		actor->vehicle_index != NONE);
	while (ai_firing_positions_halo2_next_area(&iterator) != NONE)
	{
		if (ai_firing_positions_halo2_in_area(iterator.zone_index, iterator.current, reference))
			return TRUE;
	}
	return FALSE;
}

boolean ai_firing_positions_halo2_squad_has_nearby(
	long actor_index,
	struct path_node_position_halo2 const *point,
	long sector_index,
	real radius,
	real path_distance)
{
	/* K squad_has_nearby_firing_position (firing_position_search.cpp
	@retail 0x2601f0), on the ground. (The flyers' straight-line access
	test comes with flight) */
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_firing_positions_halo2_area_search iterator;
	struct ai_path_halo2_search *buffer = NULL;
	boolean result = FALSE;

	if (!actor || actor->squad_index == NONE || actor->flying || sector_index < 0 ||
		sector_index >= ai_path_halo2_sector_count())
		return FALSE;
	/* with a path limit, one search out of the point */
	if (path_distance > 0.0f && (buffer = ai_path_halo2_scratch_get()) != NULL)
	{
		struct ai_path_halo2_source source;
		struct ai_path_halo2_settings settings;
		struct character_movement_halo2 *movement = character_halo2_block(actor->character_index,
			offsetof(struct character_definition_halo2, movement_settings), sizeof(struct character_movement_halo2), 0);

		ai_path_halo2_source_initialize(&source, movement ? movement->radius : 0.0f, TRUE, NONE, 0.0f);
		ai_path_halo2_source_assign_origin(&source, point, sector_index);
		source.distance_limit_valid = TRUE;
		source.distance_limit = path_distance;
		ai_path_halo2_build_settings(actor_index, &settings);
		ai_path_halo2_search_initialize(buffer, NULL, &settings, &source);
		ai_path_halo2_search_run(buffer);
	}
	ai_firing_positions_halo2_begin_area_search(&iterator, (short)actor->squad_index, AI_FIRING_POSITIONS_HALO2_ALL_AREA_TYPES,
		actor->vehicle_index != NONE);
	while (!result && ai_firing_positions_halo2_next_area(&iterator) != NONE)
	{
		struct firing_area_halo2 *area = ai_firing_positions_halo2_area(iterator.zone_index, iterator.current);
		short index;

		if (!area)
			continue;
		for (index = area->first; index < area->first + area->count; index++)
		{
			struct ai_reference_halo2 reference;
			struct firing_position_halo2 *candidate;
			struct path_node_position_halo2 const *candidate_point;
			real distance_squared;

			reference.entry_index = index;
			reference.block_or_type = iterator.zone_index;
			candidate = ai_firing_positions_halo2_resolve(reference);
			if (!candidate)
				continue;
			candidate_point = (struct path_node_position_halo2 const *)candidate;
			if (point->binding_index == candidate_point->binding_index)
			{
				real_vector3d delta;

				delta.i = candidate_point->point.x - point->point.x;
				delta.j = candidate_point->point.y - point->point.y;
				delta.k = candidate_point->point.z - point->point.z;
				distance_squared = (delta.j * delta.j + delta.k * delta.k) + delta.i * delta.i;
			}
			else
			{
				real_point3d start, end;

				ai_path_halo2_world_position(point, &start);
				ai_path_halo2_world_position(candidate_point, &end);
				distance_squared = (end.y - start.y) * (end.y - start.y) + (end.z - start.z) * (end.z - start.z) +
					(end.x - start.x) * (end.x - start.x);
			}
			/* only positions strictly inside the radius */
			if (distance_squared < radius * radius)
			{
				if (path_distance > 0.0f)
				{
					real distance = 0.0f;

					if (buffer && ai_path_halo2_estimate_distance(buffer, candidate->sector_index, candidate_point,
						&distance, NULL, NULL) && path_distance > distance)
					{
						result = TRUE;
						break;
					}
				}
				else
				{
					result = TRUE;
					break;
				}
			}
		}
	}
	if (buffer)
		ai_path_halo2_scratch_release(buffer);
	return result;
}

boolean ai_firing_positions_halo2_engagement_limits(
	long actor_index,
	real *minimum_range,
	real *maximum_range)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_weapon_halo2 *entry = actor ? ai_actors_halo2_weapon_settings(actor) : NULL;
	struct ai_style_halo2 *style;

	if (!entry)
		return FALSE;
	style = ai_squads_halo2_actor_style(actor_index);
	*maximum_range = entry->default_maximum_range;
	*minimum_range = entry->default_minimum_range;
	if (style)
	{
		short range_index = style->block_indices[AI_FIRING_POSITIONS_HALO2_STYLE_WEAPON_RANGE_BLOCK] <= 0 ?
			style->default_index : style->block_indices[AI_FIRING_POSITIONS_HALO2_STYLE_WEAPON_RANGE_BLOCK] - 1;

		switch (range_index)
		{
		case _ai_halo2_weapon_range_first_override:
			*maximum_range = entry->first_override_maximum_range;
			*minimum_range = entry->first_override_minimum_range;
			break;
		case _ai_halo2_weapon_range_second_override:
			*maximum_range = entry->second_override_maximum_range;
			*minimum_range = entry->second_override_minimum_range;
			break;
		}
	}
	return TRUE;
}

boolean ai_firing_positions_halo2_choose(
	long actor_index,
	struct actor_firing_position_state_halo2 *state)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_prop_reference_halo2 *prop = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	struct ai_observation_halo2 *target_state = prop ? ai_actors_halo2_observe(actor->current_target_prop_ref_index) : NULL;
	struct ai_reference_halo2 previous_position = actor->claimed_firing_position;
	struct ai_reference_halo2 none = ai_firing_positions_halo2_none();
	unsigned long const *crouch_settings = ai_squads_halo2_crouch_settings(actor_index);
	struct ai_firing_position_request_halo2 search;
	struct ai_firing_position_candidate_halo2 candidate;
	struct ai_reference_halo2 chosen_position;
	long previous_owner = NONE;
	boolean path_found = FALSE;
	boolean result = TRUE;
	struct ai_path_halo2_search *scratch;

	if (!prop || !target_state)
		return TRUE;
	scratch = ai_path_halo2_scratch_get();
	state->needs_new_position = FALSE;
	state->has_cover_goal = FALSE;
	state->was_pose_requested = FALSE;
	state->cover_pose_type = 0;
	state->is_inside_minimum_range = FALSE;
	/* the objects' cover markers come with the dynamic firing points */
	memset(&search, 0, sizeof(search));
	memset(&candidate, 0, sizeof(candidate));
	search.type = _firing_position_halo2_search_combat;
	search.preferred_flags = AI_FIRING_POSITIONS_HALO2_COMBAT_PREFERRED_FLAGS;
	search.uses_flag_bonus = TRUE;
	search.allows_perches = crouch_settings && (*crouch_settings & AI_FIRING_POSITIONS_HALO2_ALLOW_PERCHES_FLAG);
	search.target_root_index = NONE;
	search.target_sector_index = NONE;
	search.prop_ref_index = NONE;
	search.target_path_point.binding_index = NONE;
	chosen_position = ai_firing_positions_halo2_search_with_fallback(&search, actor_index, &candidate, &previous_owner,
		scratch, &path_found);
	if (ai_firing_positions_halo2_reference_equal(chosen_position, none))
	{
		if (!actor->reached_firing_position_flag)
		{
			state->position_change_ticks = 0;
			state->has_failed_search = TRUE;
		}
		else
		{
			actor->can_update_path = FALSE;
			result = FALSE;
		}
	}
	else
	{
		struct firing_position_halo2 *position_definition = ai_firing_positions_halo2_resolve(chosen_position);

		/* the cover pose comes with cover */
		chosen_position = ai_firing_positions_halo2_adopt(actor_index, chosen_position, previous_owner, scratch, path_found,
			TRUE);
		if (!ai_firing_positions_halo2_reference_equal(chosen_position, previous_position))
			state->position_change_ticks = (short)lrintf(ai_firing_positions_halo2_random_between(
				AI_FIRING_POSITIONS_HALO2_POSITION_CHANGE_SECONDS, AI_FIRING_POSITIONS_HALO2_POSITION_CHANGE_SECONDS) *
				(real)main_halo2_game_time()->ticks_per_second);
		if (!ai_firing_positions_halo2_reference_equal(chosen_position, none))
		{
			real minimum_range, maximum_range;
			real_point3d point;

			state->movement_goal_reset_ticks = 0;
			actor->can_pass_through = TRUE;
			ai_path_halo2_world_position((struct path_node_position_halo2 const *)position_definition, &point);
			if (ai_firing_positions_halo2_engagement_limits(actor_index, &minimum_range, &maximum_range) &&
				minimum_range > ai_firing_positions_halo2_distance(&point, &target_state->position))
				state->is_inside_minimum_range = TRUE;
		}
		/* K prop_mark_unreachable (the weapon's reach against the target)
		comes with the target's scoring, which is all that reads it */
	}
	ai_path_halo2_scratch_release(scratch);
	return result;
}

boolean ai_firing_positions_halo2_ranged_attack_move(
	long actor_index,
	struct actor_firing_position_state_halo2 *attack_state)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_prop_reference_halo2 *prop;
	unsigned long const *crouch_settings;
	boolean should_reposition = FALSE;

	if (!actor || !actor->can_update_path || actor->is_passenger)
		return TRUE;
	prop = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	if (!prop)
		return TRUE;
	crouch_settings = ai_squads_halo2_crouch_settings(actor_index);
	if (crouch_settings && ((*crouch_settings & AI_FIRING_POSITIONS_HALO2_REPOSITION_NEAR_GOAL_FLAG) ||
		(actor->flying && (*crouch_settings & AI_FIRING_POSITIONS_HALO2_REPOSITION_IN_FLIGHT_FLAG) &&
		actor->goal_type != _actor_halo2_goal_firing_position)) &&
		(!ai_movement_halo2_is_following_path(actor_index) ||
		AI_FIRING_POSITIONS_HALO2_REPOSITION_PATH_LENGTH > ai_movement_halo2_remaining_path_length(actor_index)))
	{
		should_reposition = TRUE;
		if (!ai_firing_positions_halo2_reference_equal(actor->claimed_firing_position, ai_firing_positions_halo2_none()))
			ai_firing_positions_halo2_remember(actor_index, actor->claimed_firing_position, FALSE);
	}
	if (attack_state->needs_new_position)
		should_reposition = TRUE;
	else if (!should_reposition)
	{
		struct character_general_halo2 *general_settings;

		if (actor->flying && (general_settings = character_halo2_general_settings(actor->character_index)) != NULL &&
			!(general_settings->flags & (1UL << _character_halo2_flying_bit)) && !ai_movement_halo2_is_following_path(actor_index))
			should_reposition = TRUE;
		else
		{
			real maximum_range, minimum_range;

			if (ai_firing_positions_halo2_engagement_limits(actor_index, &minimum_range, &maximum_range))
			{
				struct ai_observation_halo2 *target_state = ai_actors_halo2_observe(actor->current_target_prop_ref_index);
				real destination_distance = 0.0f;
				boolean has_destination = FALSE;

				minimum_range *= AI_FIRING_POSITIONS_HALO2_MINIMUM_RANGE_TOLERANCE;
				if (ai_movement_halo2_is_following_path(actor_index) && target_state)
				{
					real_point3d destination;

					ai_path_halo2_world_position(&actor->destination, &destination);
					destination_distance = ai_firing_positions_halo2_distance(&destination, &target_state->position);
					has_destination = TRUE;
				}
				if (prop->distance > maximum_range)
				{
					if (!has_destination || !(maximum_range > destination_distance) || !(destination_distance > minimum_range))
						should_reposition = TRUE;
				}
				else if (!attack_state->is_inside_minimum_range && minimum_range > prop->distance)
				{
					if (has_destination)
					{
						if (!(maximum_range > destination_distance) || !(destination_distance > minimum_range))
							should_reposition = TRUE;
					}
					else
					{
						/* without a tracking (ours: none yet), K searches again */
						should_reposition = TRUE;
					}
				}
			}
			/* (ours until the firing line's checks come: K
			actor_has_obstructed_fire) then K's bindings test: search again
			if the actor and the target stand on different bindings */
			if (!should_reposition)
			{
				struct ai_observation_halo2 *updated_state;

				ai_path_halo2_update_actor_location(actor_index);
				ai_path_halo2_prop_update_location(actor->current_target_prop_ref_index);
				updated_state = ai_actors_halo2_observe(actor->current_target_prop_ref_index);
				should_reposition = updated_state && actor->path_location_point.binding_index !=
					updated_state->path_position.binding_index;
			}
		}
	}
	if (!actor->reached_firing_position_flag && prop->visual_detection_level < _ai_halo2_detection_clear)
		ai_movement_halo2_reset_goal(actor_index);
	if (should_reposition)
		return ai_firing_positions_halo2_choose(actor_index, attack_state);
	/* the destination's line of fire and the crouch at rest come with K
	actor_rate_line_of_fire */
	return TRUE;
}

boolean ai_firing_positions_halo2_hold_position_move(
	long actor_index,
	struct actor_hold_position_state_halo2 *state)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 none = ai_firing_positions_halo2_none();
	boolean restrict_default_areas;

	if (!actor)
		return TRUE;
	if (actor->is_swarm)
	{
		state->position_mode = AI_FIRING_POSITIONS_HALO2_HOLD_SWARM_MODE;
		return TRUE;
	}
	if (actor->is_passenger)
		return TRUE;
	/* does the squad still offer the post? Once the search for a threat
	is over, skip the default areas if the orders have preferred ones */
	restrict_default_areas = actor->threat_level <= AI_FIRING_POSITIONS_HALO2_THREAT_SEARCH_COMPLETE;
	if (!state->needs_new_position && state->position_mode == AI_FIRING_POSITIONS_HALO2_HOLD_DEFAULT_MODE)
	{
		if (!ai_firing_positions_halo2_reference_equal(actor->claimed_firing_position, none))
			state->needs_new_position = !ai_firing_positions_halo2_squad_has(actor_index, actor->claimed_firing_position,
				restrict_default_areas);
		else
			state->needs_new_position = TRUE;
	}
	/* a forward flyer without a path always needs another post; a strayed
	actor does: K compares the squared distance with twice the unsquared
	arrival radius */
	if (actor->steering_mode == AI_FIRING_POSITIONS_HALO2_STEER_FORWARD_FLIGHT &&
		!ai_movement_halo2_is_following_path(actor_index))
		state->needs_new_position = TRUE;
	else if (!state->needs_new_position && !ai_movement_halo2_is_following_path(actor_index) &&
		state->position_mode == AI_FIRING_POSITIONS_HALO2_HOLD_DEFAULT_MODE &&
		!ai_firing_positions_halo2_reference_equal(actor->claimed_firing_position, none))
	{
		struct firing_position_halo2 *target = ai_firing_positions_halo2_resolve(actor->claimed_firing_position);

		if (target)
		{
			real_point3d point;
			real distance;

			ai_path_halo2_world_position((struct path_node_position_halo2 const *)target, &point);
			distance = ai_firing_positions_halo2_distance(&point, &actor->position);
			if (distance * distance > AI_FIRING_POSITIONS_HALO2_HOLD_RADIUS_SCALE * ai_movement_halo2_arrival_radius(actor_index))
				state->needs_new_position = TRUE;
		}
	}
	if (actor->can_update_path && (state->needs_new_position || !actor->reached_firing_position_flag))
	{
		struct ai_firing_position_request_halo2 request;
		struct ai_reference_halo2 selected;
		struct ai_path_halo2_search *scratch;
		long displaced_actor_index = NONE;
		boolean has_valid_search_path = FALSE;

		if (!state->has_custom_settings)
			state->preferred_position_flags = actor->alert_state >= AI_FIRING_POSITIONS_HALO2_ALERT_HAZARD ?
				AI_FIRING_POSITIONS_HALO2_HOLD_ALERT_FLAGS : AI_FIRING_POSITIONS_HALO2_HOLD_QUIET_FLAGS;
		memset(&request, 0, sizeof(request));
		request.type = _firing_position_halo2_search_squad_area;
		request.allows_random_fallback = TRUE;
		request.preferred_flags = state->preferred_position_flags;
		request.uses_flag_bonus = TRUE;
		request.restricts_default_areas = restrict_default_areas;
		request.allows_perches = TRUE;
		/* (a squad-area search has no point: K's memset leaves the target's fields unread) */
		scratch = ai_path_halo2_scratch_get();
		/* keep the saved position only if it is allowed and not in the recent history */
		if (state->needs_new_position)
		{
			selected = ai_firing_positions_halo2_find(actor_index, &request, NULL, &displaced_actor_index, scratch,
				&has_valid_search_path);
			if (!has_valid_search_path)
			{
				if (!ai_firing_positions_halo2_reference_equal(state->reference, none) &&
					ai_firing_positions_halo2_squad_has(actor_index, state->reference, restrict_default_areas) &&
					!ai_firing_positions_halo2_in_history(actor_index, state->reference))
					selected = state->reference;
				else
					state->reference = selected;
			}
		}
		else
			selected = actor->claimed_firing_position;
		/* forget the saved position if the move to it fails and the path's
		exclusion mask is at its last value */
		if (!ai_firing_positions_halo2_reference_equal(ai_firing_positions_halo2_adopt(actor_index, selected,
			displaced_actor_index, scratch, has_valid_search_path, TRUE), none))
			state->needs_new_position = FALSE;
		else if (actor->path_exclusion_mask >= AI_FIRING_POSITIONS_HALO2_LAST_PATH_EXCLUSION_MASK &&
			ai_firing_positions_halo2_reference_equal(selected, state->reference))
			state->reference = none;
		ai_path_halo2_scratch_release(scratch);
	}
	return TRUE;
}

void ai_firing_positions_halo2_clear_history(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 none = ai_firing_positions_halo2_none();
	short i;

	if (!actor)
		return;
	actor->position_history_index = AI_HALO2_FIRING_POSITION_HISTORY_COUNT - 1;
	for (i = 0; i < AI_HALO2_FIRING_POSITION_HISTORY_COUNT; i++)
		memcpy(actor->firing_position_history[i], &none, sizeof(none));
}

void ai_firing_positions_halo2_actor_predict_aim_origin(
	long object_index,
	short mode,
	real_point3d const *reference,
	real_point3d *position)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2 const *object = object_halo2_get(object_index);

	if (header && (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK))
		ai_firing_positions_halo2_predict_aim_origin(object_index, mode, reference, NULL, NULL, position);
	else if (object)
		*position = object->bounds_center;
}

long ai_firing_positions_halo2_search_count(
	void)
{
	return ai_firing_positions_halo2_searches;
}

#endif
