/*
GAME_ENGINE_ITEMS_HALO2.C

Halo 2's multiplayer map items and the player's start
(game_engine_items_halo2.h): the scenario's netgame equipment made into
weapons, equipment and vehicles by the game type, their respawn, and a
player's unit placed at a starting location.

The game engine itself (its variants, options, teams and rounds) and the
players' records come with their systems. Until then the caller names the
game type, the options are the map's defaults (its own weapons, every
pickup, the map's vehicles) and the one player has no spawn influences.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/game_rules/game_engine_shared_rules.cpp,
K/src/game_rules/multiplayer_starting_weapons.cpp,
K/src/players/player_lifecycle.cpp, K/src/players/player_spawn_influences.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_engine_items_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_placement_halo2.h"
#include "main/main_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K globals.h k_netgame_placement_count */
	GAME_ENGINE_HALO2_NETGAME_PLACEMENT_COUNT = 100,

	/* K game_engine_shared_rules.cpp */
	_map_equipment_halo2_weapon = 0,
	_map_equipment_halo2_five_way_first,
	_map_equipment_halo2_four_way_second = 7,
	_map_equipment_halo2_powerup,
	_map_equipment_halo2_grenade,
	MAP_ITEM_HALO2_START_AT_REST = 1,
	_respawn_condition_halo2_after_pickup_or_move = 0,
	_respawn_condition_halo2_after_destruction = 1,
	MAP_ITEM_HALO2_ONE_CHECK_REMAINING = 1,
	MAP_ITEM_HALO2_GAME_TYPE_COUNT = 4,
	/* the game types a placement's list can name at once */
	MAP_ITEM_HALO2_ALL_GAME_TYPES = 12,
	MAP_ITEM_HALO2_EXCEPT_FLAG_AND_BOMB = 13,
	MAP_ITEM_HALO2_EXCEPT_FLAG_AND_BOMB_ALTERNATE = 14,

	/* K players: the multiplayer models in the globals' representations */
	PLAYER_HALO2_CAMPAIGN_STANDARD_HUD = 0,
	PLAYER_HALO2_CAMPAIGN_ALTERNATE_HUD = 1,
	PLAYER_HALO2_MULTIPLAYER_STANDARD_HUD = 2,
	PLAYER_HALO2_MULTIPLAYER_ALTERNATE_HUD = 3,
	PLAYER_HALO2_REPRESENTATION_SIZE = 0xBC,
	PLAYER_HALO2_REPRESENTATION_SPAWN_TAG_OFFSET = 0xB4,
};

/* K object_datum.h vitality_flags body_depleted */
#define GAME_ENGINE_HALO2_BODY_DEPLETED_BIT 2
#define GAME_ENGINE_HALO2_DEFAULT_RESPAWN_SECONDS 30.0f
#define GAME_ENGINE_HALO2_ITEM_MOVED_DISTANCE_SQUARED 1.0f
#define GAME_ENGINE_HALO2_SPAWN_SCORE_FLOOR -1000.0f
#define GAME_ENGINE_HALO2_RANDOM_MULTIPLIER 0x19660DUL
#define GAME_ENGINE_HALO2_RANDOM_INCREMENT 0x3C6EF35FUL
#define GAME_ENGINE_HALO2_RANDOM_FRACTION_SCALE (1.0f / 65535.0f)

#define ITEM_COLLECTION_HALO2_GROUP_TAG 0x69746D63UL /* 'itmc' */
#define VEHICLE_COLLECTION_HALO2_GROUP_TAG 0x76656863UL /* 'vehc' */
#define MULTIPLAYER_GLOBALS_HALO2_GROUP_TAG 0x6D756C67UL /* 'mulg' */

/* ---------- structures */

/* K globals.h s_netgame_entry_state */
struct netgame_entry_halo2
{
	long index;
	short respawn_time;
	short abandoned_time;
};

/* K multiplayer_starting_weapons.cpp s_weighted_choice; a collection tag
starts with a block of them, then its spawn time */
struct weighted_choice_halo2
{
	real weight;
	unsigned char unknown04[4];
	long tag_index;
	long model_variant;
};
typedef char weighted_choice_halo2_size_check[sizeof(struct weighted_choice_halo2) == 0x10 ? 1 : -1];

struct item_collection_halo2
{
	struct tag_block_halo2 choices;
	short spawn_time;
};

/* ---------- globals */

/* K s_game_engine_globals netgame_entries (kept here until the engine's
state comes over) */
static struct
{
	short game_type;
	boolean started;
	struct netgame_entry_halo2 entries[GAME_ENGINE_HALO2_NETGAME_PLACEMENT_COUNT];
	long player_unit_index;
	short player_location_index;
	short player_spawn_count;
} game_engine_items_halo2;

/* ---------- private code */

static unsigned long game_engine_items_halo2_random(
	unsigned long *seed)
{
	*seed = *seed * GAME_ENGINE_HALO2_RANDOM_MULTIPLIER + GAME_ENGINE_HALO2_RANDOM_INCREMENT;
	return (*seed & 0xFFFFFFFFUL) >> 16;
}

/* the game's shared seed (K g_random_seeds->deterministic_seed) */
static unsigned long *game_engine_items_halo2_seed(
	void)
{
	static unsigned long none = 0;

	return main_halo2_storage.random ? (unsigned long *)main_halo2_storage.random : &none;
}

static struct scenario_netgame_equipment_halo2 *game_engine_items_halo2_placement(
	long index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();

	return scenario ? TAG_BLOCK_HALO2_GET(&scenario->netgame_equipment, index, struct scenario_netgame_equipment_halo2) : NULL;
}

static long game_engine_items_halo2_placement_count(
	void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long count = scenario ? scenario->netgame_equipment.count : 0;

	return count > GAME_ENGINE_HALO2_NETGAME_PLACEMENT_COUNT ? GAME_ENGINE_HALO2_NETGAME_PLACEMENT_COUNT : count;
}

/* K game_engine_type_list_find (@retail 0x15a090): flag and bomb share
placements. (King of the Hill reports inactive in K; that comes with the
engines) */
static boolean game_engine_items_halo2_type_matches(
	short type,
	short const *types)
{
	long i;

	for (i = 0; i < MAP_ITEM_HALO2_GAME_TYPE_COUNT; i++)
	{
		short entry = types[i];
		boolean flag_or_bomb = type == GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG || type == GAME_ENGINE_HALO2_TYPE_ASSAULT;

		if (entry == type || entry == MAP_ITEM_HALO2_ALL_GAME_TYPES ||
			(flag_or_bomb && (entry == GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG || entry == GAME_ENGINE_HALO2_TYPE_ASSAULT)) ||
			((entry == MAP_ITEM_HALO2_EXCEPT_FLAG_AND_BOMB || entry == MAP_ITEM_HALO2_EXCEPT_FLAG_AND_BOMB_ALTERNATE) && !flag_or_bomb))
		{
			return TRUE;
		}
	}
	return FALSE;
}

/* K weighted_choice_random (multiplayer_starting_weapons.cpp @retail
0x19f1a0), and weighted_vehicle_choice_random, its twin: the draw takes
the total's integer part; a draw on a boundary goes to the earlier */
static long game_engine_items_halo2_weighted_choice(
	unsigned long group_tag,
	long tag_index,
	long *model_variant)
{
	struct item_collection_halo2 const *collection = tag_get(group_tag, tag_index);
	long count, i;
	real total = 0.0f;

	if (!collection)
		return NONE;
	count = collection->choices.count;
	for (i = 0; i < count; i++)
	{
		struct weighted_choice_halo2 const *choice = TAG_BLOCK_HALO2_GET(&collection->choices, i, struct weighted_choice_halo2);

		total = choice->weight + total;
	}
	if (count > 1)
	{
		real draw = (real)(short)((game_engine_items_halo2_random(game_engine_items_halo2_seed()) * (short)(long)total) >> 16);

		for (i = 0; i < count; i++)
		{
			struct weighted_choice_halo2 const *choice = TAG_BLOCK_HALO2_GET(&collection->choices, i, struct weighted_choice_halo2);

			draw -= choice->weight;
			if (draw <= 0.0f)
			{
				if (model_variant)
					*model_variant = choice->model_variant;
				return choice->tag_index;
			}
		}
	}
	else if (count > 0)
	{
		struct weighted_choice_halo2 const *choice = TAG_BLOCK_HALO2_GET(&collection->choices, 0, struct weighted_choice_halo2);

		if (model_variant)
			*model_variant = choice->model_variant;
		return choice->tag_index;
	}
	return NONE;
}

/* K game_engine_get_item_spawn_time (@retail 0x15ac50): its own time, its
collection's, or 30 seconds */
static long game_engine_items_halo2_spawn_time(
	struct scenario_netgame_equipment_halo2 const *placement)
{
	real seconds = GAME_ENGINE_HALO2_DEFAULT_RESPAWN_SECONDS;

	if (placement->spawn_time)
	{
		seconds = (real)placement->spawn_time;
	}
	else if ((placement->group_tag == ITEM_COLLECTION_HALO2_GROUP_TAG || placement->group_tag == VEHICLE_COLLECTION_HALO2_GROUP_TAG) &&
		placement->tag_index != NONE)
	{
		struct item_collection_halo2 const *collection = tag_get(placement->group_tag, placement->tag_index);

		if (collection && collection->spawn_time)
			seconds = (real)collection->spawn_time;
	}
	return (long)seconds;
}

/* K game_engine_create_map_item (@retail 0x15aad0). The options' swaps
(the vehicle choices, the weapon set, the pickups turned off) are the
map's defaults until the variants come over: the collection's draw
stands */
static void game_engine_items_halo2_create(
	long index)
{
	struct scenario_netgame_equipment_halo2 const *placement = game_engine_items_halo2_placement(index);
	struct netgame_entry_halo2 *entry = &game_engine_items_halo2.entries[index];
	struct object_halo2_placement creation;
	long variant = NONE;
	long tag_index = NONE;

	if (!placement)
		return;
	if (placement->tag_index != NONE &&
		(placement->group_tag == ITEM_COLLECTION_HALO2_GROUP_TAG || placement->group_tag == VEHICLE_COLLECTION_HALO2_GROUP_TAG))
	{
		tag_index = game_engine_items_halo2_weighted_choice(placement->group_tag, placement->tag_index, &variant);
	}
	if (tag_index == NONE)
		return;
	object_halo2_placement_set_defaults(&creation, tag_index);
	creation.model_variant_override = variant;
	creation.position = placement->position;
	object_placement_halo2_forward_and_up(&placement->rotation, &creation.forward, &creation.up);
	if (entry->index != NONE)
		object_halo2_get(entry->index)->map_item_index = NONE;
	entry->index = object_halo2_new(&creation);
	entry->respawn_time = 0;
	entry->abandoned_time = 0;
	if (entry->index != NONE)
	{
		object_halo2_get(entry->index)->map_item_index = (signed char)index;
		if (placement->flags & MAP_ITEM_HALO2_START_AT_REST)
			object_halo2_set_physics_at_rest(entry->index, TRUE);
	}
}

/* K player_get_representation (player_lifecycle.cpp): a multiplayer game's
player model is the globals' multiplayer one */
static long game_engine_items_halo2_player_unit_tag(
	long *model_variant)
{
	struct globals_halo2 *globals = globals_halo2_get();
	long index = PLAYER_HALO2_CAMPAIGN_STANDARD_HUD;
	unsigned char const *representation;

	*model_variant = NONE;
	if (!globals || globals->player_representations.count <= 0)
		return NONE;
	if (index == PLAYER_HALO2_CAMPAIGN_STANDARD_HUD)
		index = PLAYER_HALO2_MULTIPLAYER_STANDARD_HUD;
	if (index >= globals->player_representations.count)
		return NONE;
	representation = tag_block_halo2_element(&globals->player_representations, index, PLAYER_HALO2_REPRESENTATION_SIZE);
	if (!representation)
		return NONE;
	*model_variant = *(long const *)(representation + PLAYER_HALO2_REPRESENTATION_SPAWN_TAG_OFFSET + 4);
	return *(long const *)(representation + PLAYER_HALO2_REPRESENTATION_SPAWN_TAG_OFFSET);
}

/* the spawn globals' random weight (K spawn_point_score: the mulg tag's
runtime block, its constants block) */
static real game_engine_items_halo2_spawn_random_weight(
	void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct tag_block_halo2 const *runtime_block;
	unsigned char const *runtime;
	struct tag_block_halo2 const *constants_block;
	real const *constants;
	unsigned char const *multiplayer;

	if (!globals || globals->multiplayer_globals_tag_index == NONE)
		return 0.0f;
	multiplayer = tag_get(MULTIPLAYER_GLOBALS_HALO2_GROUP_TAG, globals->multiplayer_globals_tag_index);
	if (!multiplayer)
		return 0.0f;
	runtime_block = (struct tag_block_halo2 const *)(multiplayer + 0x8);
	runtime = tag_block_halo2_element(runtime_block, 0, 0x538);
	if (!runtime)
		return 0.0f;
	constants_block = (struct tag_block_halo2 const *)(runtime + 0x530);
	constants = tag_block_halo2_element(constants_block, 0, 0x28);
	return constants ? constants[0] : 0.0f;
}

/* K player_choose_spawn_location (@retail 0x14ef00), deterministic: the
best score above -1000. Each point's score is its influences' weight plus a
random share of the spawn globals' random weight (K spawn_point_score
@retail 0x23ba90); one player alone has no influences. (The room test,
K spawn_point_has_room, needs the seam's shape queries) */
static short game_engine_items_halo2_choose_spawn_location(
	void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	real best = GAME_ENGINE_HALO2_SPAWN_SCORE_FLOOR;
	real random_weight = game_engine_items_halo2_spawn_random_weight();
	/* (1 << player slot) ^ the game's id halves, then the spawn count; the
	headless game's id is zero */
	unsigned long seed = (1UL << 0) + (unsigned long)game_engine_items_halo2.player_spawn_count;
	short result = NONE;
	short index;

	if (!scenario)
		return NONE;
	for (index = 0; index < scenario->starting_locations.count; index++)
	{
		real score = random_weight * ((real)game_engine_items_halo2_random(&seed) * GAME_ENGINE_HALO2_RANDOM_FRACTION_SCALE);

		if (score > best)
		{
			result = index;
			best = score;
		}
	}
	if (result != NONE)
		game_engine_items_halo2.player_spawn_count++;
	return result;
}

/* ---------- public code */

/* K game_engine_clear_map_item_entries (@retail 0xace0) and
game_engine_restart_map_items (@retail 0x15ad30): the placements try to
spawn at their next check */
void game_engine_items_halo2_start(
	short game_type)
{
	long i;

	memset(&game_engine_items_halo2, 0, sizeof(game_engine_items_halo2));
	game_engine_items_halo2.game_type = game_type;
	game_engine_items_halo2.started = TRUE;
	game_engine_items_halo2.player_unit_index = NONE;
	game_engine_items_halo2.player_location_index = NONE;
	for (i = 0; i < GAME_ENGINE_HALO2_NETGAME_PLACEMENT_COUNT; i++)
	{
		game_engine_items_halo2.entries[i].index = NONE;
		game_engine_items_halo2.entries[i].respawn_time = MAP_ITEM_HALO2_ONE_CHECK_REMAINING;
	}
}

void game_engine_items_halo2_stop(
	void)
{
	memset(&game_engine_items_halo2, 0, sizeof(game_engine_items_halo2));
	game_engine_items_halo2.player_unit_index = NONE;
}

/* K game_engine_update_map_items (@retail 0x15ae70): each placement checked
once a second, on its own tick; an empty one or one whose object was
taken, moved or destroyed starts its timer, and the timer's end makes a
new one. (Vehicles' abandonment and the respawn rates come with the
vehicles and the variants) */
void game_engine_items_halo2_update(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long ticks_per_second = time && time->ticks_per_second > 0 ? time->ticks_per_second : 30;
	long count = game_engine_items_halo2_placement_count();
	long i;

	if (!game_engine_items_halo2.started || !time)
		return;
	for (i = 0; i < count; i++)
	{
		struct scenario_netgame_equipment_halo2 const *placement = game_engine_items_halo2_placement(i);
		struct netgame_entry_halo2 *entry = &game_engine_items_halo2.entries[i];

		if (!placement || i % ticks_per_second != time->game_time % ticks_per_second)
			continue;
		if (!game_engine_items_halo2_type_matches(game_engine_items_halo2.game_type, placement->game_types))
			continue;
		if (entry->respawn_time == 0)
		{
			boolean schedule = entry->index == NONE;

			if (!schedule)
			{
				struct object_halo2 const *object = object_halo2_get(entry->index);

				switch (placement->respawn_condition)
				{
				case _respawn_condition_halo2_after_destruction:
					schedule = (object->vitality_flags >> GAME_ENGINE_HALO2_BODY_DEPLETED_BIT) & 1;
					break;
				case _respawn_condition_halo2_after_pickup_or_move:
				{
					real dx = object->bounds_center.x - placement->position.x;
					real dy = object->bounds_center.y - placement->position.y;
					real dz = object->bounds_center.z - placement->position.z;

					schedule = object->parent_index != NONE ||
						dx * dx + dy * dy + dz * dz > GAME_ENGINE_HALO2_ITEM_MOVED_DISTANCE_SQUARED;
					break;
				}
				}
			}
			if (schedule)
				entry->respawn_time = (short)game_engine_items_halo2_spawn_time(placement);
		}
		if (entry->respawn_time > 0 && --entry->respawn_time == 0)
			game_engine_items_halo2_create(i);
	}
}

/* K player_spawn_unit (@retail 0x14f2e0), a new unit for the one player:
the globals' multiplayer model at the chosen start, facing its yaw.
(The player's record, colors, emblem, team, starting equipment and the
simulation come with the players) */
long game_engine_items_halo2_spawn_player(
	void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct object_halo2_placement creation;
	struct scenario_starting_location_halo2 const *location;
	long tag_index, variant;
	short location_index;

	if (!game_engine_items_halo2.started)
		return NONE;
	if (!scenario || game_engine_items_halo2.player_unit_index != NONE)
		return game_engine_items_halo2.player_unit_index;
	tag_index = game_engine_items_halo2_player_unit_tag(&variant);
	location_index = game_engine_items_halo2_choose_spawn_location();
	if (location_index == NONE || tag_index == NONE)
		return NONE;
	location = TAG_BLOCK_HALO2_GET(&scenario->starting_locations, location_index, struct scenario_starting_location_halo2);
	object_halo2_placement_set_defaults(&creation, tag_index);
	creation.model_variant_override = variant;
	creation.position = location->position;
	creation.forward.i = (real)cos(location->yaw);
	creation.forward.j = (real)sin(location->yaw);
	creation.forward.k = 0.0f;
	creation.up.i = 0.0f;
	creation.up.j = 0.0f;
	creation.up.k = 1.0f;
	creation.owner_player_index = 0;
	game_engine_items_halo2.player_unit_index = object_halo2_new(&creation);
	game_engine_items_halo2.player_location_index = location_index;
	return game_engine_items_halo2.player_unit_index;
}

void game_engine_items_halo2_statistics(
	long *placements,
	long *matching,
	long *with_objects,
	long by_type[OBJECT_HALO2_TYPE_COUNT],
	short *player_location_index,
	long *player_unit_index)
{
	long count = game_engine_items_halo2_placement_count();
	long i;

	*placements = count;
	*matching = *with_objects = 0;
	memset(by_type, 0, sizeof(long) * OBJECT_HALO2_TYPE_COUNT);
	for (i = 0; i < count; i++)
	{
		struct scenario_netgame_equipment_halo2 const *placement = game_engine_items_halo2_placement(i);
		long index = game_engine_items_halo2.entries[i].index;

		if (placement && game_engine_items_halo2_type_matches(game_engine_items_halo2.game_type, placement->game_types))
			(*matching)++;
		if (game_engine_items_halo2.started && index != NONE)
		{
			struct object_halo2_header const *header = object_halo2_header_get(index);

			(*with_objects)++;
			if (header && header->type < OBJECT_HALO2_TYPE_COUNT)
				by_type[header->type]++;
		}
	}
	*player_location_index = game_engine_items_halo2.started ? game_engine_items_halo2.player_location_index : NONE;
	*player_unit_index = game_engine_items_halo2.started ? game_engine_items_halo2.player_unit_index : NONE;
}

#endif
