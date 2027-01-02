/*
PLAYER_SPAWN_INFLUENCES_HALO2.C

Halo 2's spawn influences (player_spawn_influences_halo2.h). Players,
death markers, spawn zones and the game type add influences that give
their weight to the spawn points near them; player_choose_spawn_location
(game_engine_items_halo2.c) scores each starting location with them.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/players/player_spawn_influences.cpp; each function cites its
original. (The vehicles' and projectiles' influences, K
spawn_influences_collect_moving_objects @retail 0x23b500, come with a walk
of the objects by type; no game type here adds influences of its own yet)

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/player_spawn_influences_halo2.h"
#include "game/game_engine_halo2.h"
#include "game/players_halo2.h"
#include "objects/objects_halo2.h"
#include "units/bipeds_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K e_spawn_zone_mode_bit */
	_spawn_zone_halo2_slayer_bit = 0,
	_spawn_zone_halo2_oddball_bit = 1,
	_spawn_zone_halo2_hill_bit = 2,
	_spawn_zone_halo2_flag_or_assault_bit = 3,
	_spawn_zone_halo2_juggernaut_bit = 6,
	_spawn_zone_halo2_territories_bit = 7,

	/* K s_spawn_defaults, in the multiplayer globals' runtime block (0x538) */
	SPAWN_DEFAULTS_HALO2_SIZE = 0x538,
	SPAWN_DEFAULTS_HALO2_UPPER_HEIGHT_OFFSET = 0x150,
	SPAWN_DEFAULTS_HALO2_LOWER_HEIGHT_OFFSET = 0x154,
	SPAWN_DEFAULTS_HALO2_TYPES_OFFSET = 0x180,
	SPAWN_DEFAULTS_HALO2_TYPE_SIZE = 0x1C,
	SPAWN_DEFAULTS_HALO2_CONSTANTS_OFFSET = 0x530,
	SPAWN_MOTION_SETTINGS_HALO2_SIZE = 0x28,

	/* K s_spawn_influence_settings (the scenario's, 0x60) */
	SPAWN_SETTINGS_HALO2_SIZE = 0x60,
	SPAWN_SETTINGS_HALO2_TYPES_OFFSET = 0x48,
	SPAWN_SETTINGS_HALO2_RESPAWN_ZONES_OFFSET = 0x50,
	SPAWN_SETTINGS_HALO2_INITIAL_ZONES_OFFSET = 0x58,
	SPAWN_OVERRIDE_HALO2_SIZE = 0x10,
	SPAWN_ZONE_HALO2_SIZE = 0x30,

	MULTIPLAYER_GLOBALS_HALO2_GROUP_TAG = 0x6D756C67, /* 'mulg' */
};

#define SPAWN_INFLUENCES_HALO2_SHAPE_LIFT 0.0701f          /* K k_spawn_shape_lift */
#define SPAWN_INFLUENCES_HALO2_RANDOM_FRACTION_SCALE (1.0f / 65535.0f)
#define SPAWN_INFLUENCES_HALO2_RANDOM_MULTIPLIER 0x19660DUL
#define SPAWN_INFLUENCES_HALO2_RANDOM_INCREMENT 0x3C6EF35FUL

/* ---------- structures */

/* K s_spawn_influence_type */
struct spawn_influence_halo2_type
{
	real inner_radius;
	real outer_radius;
	real weight;
};

/* K s_spawn_zone */
struct spawn_zone_halo2
{
	unsigned long unknown00;
	unsigned long teams;
	unsigned long modes;
	unsigned long objective_conditions;
	real_point3d position;
	real lower_height;
	real upper_height;
	real inner_radius;
	real outer_radius;
	real weight;
};
typedef char spawn_zone_halo2_size_check[sizeof(struct spawn_zone_halo2) == SPAWN_ZONE_HALO2_SIZE ? 1 : -1];

/* K s_spawn_influence_override */
struct spawn_override_halo2
{
	short type;
	short unknown02;
	struct spawn_influence_halo2_type values;
};
typedef char spawn_override_halo2_size_check[sizeof(struct spawn_override_halo2) == SPAWN_OVERRIDE_HALO2_SIZE ? 1 : -1];

/* ---------- globals */

/* K g_spawn_influence_definitions (s_spawn_influence_globals) */
static struct
{
	real upper_height;
	real lower_height;
	struct spawn_influence_halo2_type types[SPAWN_INFLUENCE_HALO2_TYPE_COUNT];
} spawn_influences_halo2;

/* ---------- private code */

/* the multiplayer globals' runtime block (K s_spawn_defaults), or NULL */
static unsigned char const *spawn_influences_halo2_defaults(
	void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	unsigned char const *multiplayer;

	if (!globals || globals->multiplayer_globals_tag_index == NONE)
		return NULL;
	multiplayer = tag_get(MULTIPLAYER_GLOBALS_HALO2_GROUP_TAG, globals->multiplayer_globals_tag_index);
	return multiplayer ? tag_block_halo2_element((struct tag_block_halo2 const *)(multiplayer + 0x8), 0, SPAWN_DEFAULTS_HALO2_SIZE) : NULL;
}

/* the scenario's spawn settings (K s_scenario_spawn_settings_view), or NULL */
static unsigned char const *spawn_influences_halo2_settings(
	void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();

	if (!scenario || scenario->spawn_settings.count <= 0)
		return NULL;
	return tag_block_halo2_element(&scenario->spawn_settings, 0, SPAWN_SETTINGS_HALO2_SIZE);
}

static real spawn_influences_halo2_read_real(
	unsigned char const *base,
	long offset)
{
	real value;

	memcpy(&value, base + offset, sizeof(value));
	return value;
}

/* K spawn_influence_add */
static void spawn_influence_halo2_add(
	struct spawn_influence_halo2_list *list,
	real_point3d const *point,
	real inner_radius,
	real outer_radius,
	real upper_height,
	real lower_height,
	real weight)
{
	struct spawn_influence_halo2 *influence;

	if (list->count >= SPAWN_INFLUENCES_HALO2_LIMIT)
		return;
	influence = &list->influences[list->count++];
	influence->point = *point;
	influence->inner_radius = inner_radius;
	influence->outer_radius = outer_radius;
	influence->upper_height = upper_height;
	influence->lower_height = lower_height;
	influence->weight = weight;
}

/* K spawn_influence_add_by_type (@retail 0x23ba10) */
void spawn_influence_halo2_add_by_type(
	long type,
	real_point3d const *point,
	struct spawn_influence_halo2_list *list)
{
	struct spawn_influence_halo2_type const *definition = &spawn_influences_halo2.types[type];

	spawn_influence_halo2_add(list, point, definition->inner_radius, definition->outer_radius,
		spawn_influences_halo2.upper_height, spawn_influences_halo2.lower_height, definition->weight);
}

/* K spawn_influences_get_weight (@retail 0x23b060) */
static real spawn_influences_halo2_get_weight(
	struct spawn_influence_halo2_list const *list,
	real_point3d const *point)
{
	real total = 0.0f;
	long i;

	if (!game_engine_halo2_is_active())
		return 0.0f;
	for (i = 0; i < list->count; i++)
	{
		struct spawn_influence_halo2 const *influence = &list->influences[i];
		real dx = point->x - influence->point.x;
		real dy = point->y - influence->point.y;
		real dz = point->z - influence->point.z;
		real distance_squared = dx * dx + dy * dy;
		real weight = 0.0f;

		if (influence->outer_radius * influence->outer_radius > distance_squared && influence->upper_height >= dz &&
			dz >= -influence->lower_height)
		{
			if (influence->inner_radius * influence->inner_radius > distance_squared || influence->inner_radius >= influence->outer_radius)
				weight = influence->weight;
			else
				weight = (real)((1.0f - ((real)sqrt(distance_squared) - influence->inner_radius) /
					(influence->outer_radius - influence->inner_radius)) * influence->weight);
		}
		total += weight;
	}
	return total;
}

/* K spawn_zone_get_height_limits (@retail 0x23b3f0): a zero height falls
back to the scenario's, then the globals' */
static void spawn_zone_halo2_get_height_limits(
	struct spawn_zone_halo2 const *zone,
	real *upper_height,
	real *lower_height)
{
	unsigned char const *settings = spawn_influences_halo2_settings();
	unsigned char const *defaults = spawn_influences_halo2_defaults();
	real settings_lower = settings ? spawn_influences_halo2_read_real(settings, 0x0) : 0.0f;
	real settings_upper = settings ? spawn_influences_halo2_read_real(settings, 0x4) : 0.0f;
	real defaults_lower = defaults ? spawn_influences_halo2_read_real(defaults, SPAWN_DEFAULTS_HALO2_LOWER_HEIGHT_OFFSET) : 0.0f;
	real defaults_upper = defaults ? spawn_influences_halo2_read_real(defaults, SPAWN_DEFAULTS_HALO2_UPPER_HEIGHT_OFFSET) : 0.0f;

	if (zone->lower_height != 0.0f)
		*lower_height = (real)fabs(zone->lower_height);
	else
		*lower_height = (real)fabs(settings && settings_lower != 0.0f ? settings_lower : defaults_lower);
	if (zone->upper_height != 0.0f)
		*upper_height = (real)fabs(zone->upper_height);
	else
		*upper_height = (real)fabs(settings && settings_upper != 0.0f ? settings_upper : defaults_upper);
}

/* K spawn_influences_collect_zones (@retail 0x23b170): the zones for the
player's team, the game type and its objective conditions (K
meets_objective_conditions), the first spawn's list or the respawns' */
static void spawn_influences_halo2_collect_zones(
	long player_index,
	struct spawn_influence_halo2_list *list)
{
	unsigned char const *settings = spawn_influences_halo2_settings();
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct game_engine_halo2_globals const *globals = game_engine_halo2_globals();
	struct tag_block_halo2 const *block;
	long i;

	if (!settings || !player || !globals)
		return;
	block = (struct tag_block_halo2 const *)(settings + (((player->flags >> _player_halo2_initial_spawn_bit) & 1) ?
		SPAWN_SETTINGS_HALO2_INITIAL_ZONES_OFFSET : SPAWN_SETTINGS_HALO2_RESPAWN_ZONES_OFFSET));
	for (i = 0; i < block->count; i++)
	{
		struct spawn_zone_halo2 const *zone = tag_block_halo2_element(block, i, SPAWN_ZONE_HALO2_SIZE);
		short team = (short)player->settings.team_index;
		real upper_height, lower_height;

		if (!zone)
			continue;
		if (game_engine_halo2_is_team_game() && team != NONE)
		{
			boolean accepted = FALSE;
			long j;

			for (j = 0; j < GAME_ENGINE_HALO2_TEAM_DESIGNATOR_COUNT; j++)
			{
				if ((globals->assigned_bases & (1 << j)) && (zone->teams & (1UL << j)) && globals->team_designators[j] == team)
					accepted = TRUE;
			}
			if (!accepted)
				continue;
		}
		if (zone->modes)
		{
			long bit;

			switch (globals->engine_index)
			{
			case GAME_ENGINE_HALO2_TYPE_SLAYER:
				bit = _spawn_zone_halo2_slayer_bit;
				break;
			case GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG:
			case GAME_ENGINE_HALO2_TYPE_ASSAULT:
				bit = _spawn_zone_halo2_flag_or_assault_bit;
				break;
			case GAME_ENGINE_HALO2_TYPE_ODDBALL:
				bit = _spawn_zone_halo2_oddball_bit;
				break;
			case GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL:
				bit = _spawn_zone_halo2_hill_bit;
				break;
			case GAME_ENGINE_HALO2_TYPE_JUGGERNAUT:
				bit = _spawn_zone_halo2_juggernaut_bit;
				break;
			case GAME_ENGINE_HALO2_TYPE_TERRITORIES:
				bit = _spawn_zone_halo2_territories_bit;
				break;
			default:
				continue;
			}
			if (!((zone->modes >> bit) & 1))
				continue;
		}
		/* K: Capture the Flag and Assault can also ask for the flag or bomb home or away */
		if (!game_engine_halo2_meets_objective_conditions(player_index, zone->objective_conditions))
			continue;
		spawn_zone_halo2_get_height_limits(zone, &upper_height, &lower_height);
		spawn_influence_halo2_add(list, &zone->position, zone->inner_radius, zone->outer_radius, upper_height, lower_height,
			zone->weight);
	}
}

/* K spawn_influences_collect_players (@retail 0x23b8e0): the other living
players as teammates or enemies; the death markers of the players without
a unit, but an opponent's in a team game */
static void spawn_influences_halo2_collect_players(
	long player_index,
	struct spawn_influence_halo2_list *list)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct game_engine_halo2_globals const *globals = game_engine_halo2_globals();
	long index;

	for (index = players_halo2_next_index(NONE); index != NONE; index = players_halo2_next_index(index))
	{
		struct player_halo2 const *other = player_halo2_get(index);

		if ((other->flags >> _player_halo2_has_left_bit) & 1)
			continue;
		if (other->unit_index != NONE && index != player_index)
		{
			struct object_halo2 const *unit = object_halo2_get(other->unit_index);

			if (unit && !((unit->vitality_flags >> 2) & 1))
			{
				/* (the unit's bounds_center, K object_update_bounding_sphere's, as
				players_halo2.c works it out until the objects keep it) */
				real_point3d center;

				player_halo2_object_bounds_center(other->unit_index, &center);
				spawn_influence_halo2_add_by_type(other->settings.team_index == player->settings.team_index ?
					_spawn_influence_halo2_teammate : _spawn_influence_halo2_enemy, &center, list);
			}
		}
		else if (!game_engine_halo2_is_active() || !game_engine_halo2_is_team_game() ||
			!game_engine_halo2_is_opposing_team((short)player->settings.team_index, (short)other->settings.team_index))
		{
			struct game_engine_halo2_player_state const *state = &globals->players[index & 0xFFFF];

			if (state->has_death_marker && state->death_marker_duration_ticks)
				spawn_influence_halo2_add_by_type(_spawn_influence_halo2_death_marker, &state->death_position, list);
		}
	}
}

/* ---------- public code */

void spawn_influences_halo2_clear(
	void)
{
	memset(&spawn_influences_halo2, 0, sizeof(spawn_influences_halo2));
}

void spawn_influences_halo2_initialize(
	void)
{
	unsigned char const *defaults = spawn_influences_halo2_defaults();
	unsigned char const *settings = spawn_influences_halo2_settings();
	long i;

	if (!defaults)
		return;
	spawn_influences_halo2.lower_height = spawn_influences_halo2_read_real(defaults, SPAWN_DEFAULTS_HALO2_LOWER_HEIGHT_OFFSET);
	spawn_influences_halo2.upper_height = spawn_influences_halo2_read_real(defaults, SPAWN_DEFAULTS_HALO2_UPPER_HEIGHT_OFFSET);
	for (i = 0; i < SPAWN_INFLUENCE_HALO2_TYPE_COUNT; i++)
		memcpy(&spawn_influences_halo2.types[i],
			defaults + SPAWN_DEFAULTS_HALO2_TYPES_OFFSET + i * SPAWN_DEFAULTS_HALO2_TYPE_SIZE, sizeof(spawn_influences_halo2.types[i]));
	if (settings)
	{
		struct tag_block_halo2 const *overrides = (struct tag_block_halo2 const *)(settings + SPAWN_SETTINGS_HALO2_TYPES_OFFSET);
		real lower = spawn_influences_halo2_read_real(settings, 0x0);
		real upper = spawn_influences_halo2_read_real(settings, 0x4);

		if (lower != 0.0f)
			spawn_influences_halo2.lower_height = lower;
		if (upper != 0.0f)
			spawn_influences_halo2.upper_height = upper;
		for (i = 0; i < overrides->count; i++)
		{
			struct spawn_override_halo2 const *entry = tag_block_halo2_element(overrides, i, SPAWN_OVERRIDE_HALO2_SIZE);

			if (entry && entry->type >= 0 && entry->type < SPAWN_INFLUENCE_HALO2_TYPE_COUNT)
				spawn_influences_halo2.types[entry->type] = entry->values;
		}
	}
}

void spawn_influences_halo2_collect(
	long player_index,
	struct spawn_influence_halo2_list *list)
{
	list->count = 0;
	if (!game_engine_halo2_is_active())
		return;
	spawn_influences_halo2_collect_zones(player_index, list);
	spawn_influences_halo2_collect_players(player_index, list);
	game_engine_halo2_add_spawn_influences(player_index, list);
}

real spawn_point_halo2_score(
	real_point3d const *point,
	struct spawn_influence_halo2_list *list,
	unsigned long *seed)
{
	real weight = spawn_influences_halo2_get_weight(list, point);

	if (game_engine_halo2_is_active())
	{
		unsigned char const *defaults = spawn_influences_halo2_defaults();
		struct tag_block_halo2 const *constants_block =
			defaults ? (struct tag_block_halo2 const *)(defaults + SPAWN_DEFAULTS_HALO2_CONSTANTS_OFFSET) : NULL;
		real const *constants = constants_block ? tag_block_halo2_element(constants_block, 0, SPAWN_MOTION_SETTINGS_HALO2_SIZE) : NULL;
		real random_weight = constants ? constants[0] : 0.0f;
		unsigned long random;

		/* K _random on the caller's seed */
		*seed = (*seed * SPAWN_INFLUENCES_HALO2_RANDOM_MULTIPLIER + SPAWN_INFLUENCES_HALO2_RANDOM_INCREMENT) & 0xFFFFFFFFUL;
		random = *seed >> 16;
		weight += random_weight * ((real)random * SPAWN_INFLUENCES_HALO2_RANDOM_FRACTION_SCALE);
	}
	return weight;
}

boolean spawn_point_halo2_has_room(
	long tag_index,
	real_point3d const *position)
{
	float a[3], b[3], radius;

	if (tag_index == NONE)
		return TRUE;
	/* (a biped without pills tests its first sphere in K; every player
	biped in the maps has a pill) */
	if (!biped_halo2_definition_pill(tag_index, 0, a, b, &radius))
		return TRUE;
	a[0] += position->x;
	a[1] += position->y;
	a[2] += position->z + SPAWN_INFLUENCES_HALO2_SHAPE_LIFT;
	b[0] += position->x;
	b[1] += position->y;
	b[2] += position->z + SPAWN_INFLUENCES_HALO2_SHAPE_LIFT;
	return halo2_physics_pill_overlaps(a, b, radius, HALO2_LAYER_BIPED, -1, NULL, 0) == 0;
}

void spawn_influences_halo2_describe(
	void (*print)(char const *format, ...))
{
	unsigned char const *defaults = spawn_influences_halo2_defaults();
	unsigned char const *settings = spawn_influences_halo2_settings();
	struct tag_block_halo2 const *constants_block =
		defaults ? (struct tag_block_halo2 const *)(defaults + SPAWN_DEFAULTS_HALO2_CONSTANTS_OFFSET) : NULL;
	real const *constants = constants_block ? tag_block_halo2_element(constants_block, 0, SPAWN_MOTION_SETTINGS_HALO2_SIZE) : NULL;

	print("halo2 game engine: spawn influences: heights %.3f up %.3f down, random weight %.3f, enemy %.3f to %.3f weight %.3f, "
		"teammate %.3f to %.3f weight %.3f, death marker %.3f to %.3f weight %.3f; the scenario's %ld overrides, %ld initial "
		"zones, %ld respawn zones", spawn_influences_halo2.upper_height, spawn_influences_halo2.lower_height,
		constants ? constants[0] : 0.0f,
		spawn_influences_halo2.types[_spawn_influence_halo2_enemy].inner_radius,
		spawn_influences_halo2.types[_spawn_influence_halo2_enemy].outer_radius,
		spawn_influences_halo2.types[_spawn_influence_halo2_enemy].weight,
		spawn_influences_halo2.types[_spawn_influence_halo2_teammate].inner_radius,
		spawn_influences_halo2.types[_spawn_influence_halo2_teammate].outer_radius,
		spawn_influences_halo2.types[_spawn_influence_halo2_teammate].weight,
		spawn_influences_halo2.types[_spawn_influence_halo2_death_marker].inner_radius,
		spawn_influences_halo2.types[_spawn_influence_halo2_death_marker].outer_radius,
		spawn_influences_halo2.types[_spawn_influence_halo2_death_marker].weight,
		settings ? (long)((struct tag_block_halo2 const *)(settings + SPAWN_SETTINGS_HALO2_TYPES_OFFSET))->count : 0L,
		settings ? (long)((struct tag_block_halo2 const *)(settings + SPAWN_SETTINGS_HALO2_INITIAL_ZONES_OFFSET))->count : 0L,
		settings ? (long)((struct tag_block_halo2 const *)(settings + SPAWN_SETTINGS_HALO2_RESPAWN_ZONES_OFFSET))->count : 0L);
}

#endif
