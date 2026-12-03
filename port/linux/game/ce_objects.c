/*
CE_OBJECTS.C

A Custom Edition 1.0.10 server's objects and players in our game
(ce_objects.h).

The server numbers its objects on the wire (1 to 511): each one it makes
(vehicle, biped, projectile, equipment, weapon, and the map's netgame items
by their place) is made here as the host's object of our own netcode's
client (network_objects_foreign_new), so the game itself deletes none of
them, and the map's own objects of those kinds go. Its updates move them
where it has them, its deletions delete them. Its players are ours by
their roster slot: a player's spawn gives that player the biped, its
weapons and its seat. The other players' actions drive their units as our
own netcode's relayed actions do (player_queues_new.c), and their places
put their units right.

Everything here comes from the server, so it is anyone's: a number past
the table, an object of the wrong kind, a definition that isn't a tag of
the right group, a place that isn't a number: refused, nothing changed.

Not yet (later steps): our own player's input and the server's corrections
of it, scores, kills and deaths, pickups' action results, reloads.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "../include/halo_port_features.h"

#include "cseries.h"
#include "ce_objects.h"

#if defined(HALO_GAME_BROWSER) && defined(HALO_CUSTOM_EDITION)

#include "game/game.h"
#include "game/players.h"
#include "game/player_queues_new.h"
#include "objects/objects.h"
#include "units/units.h"
#include "units/biped_definitions.h"
#include "units/vehicle_definitions.h"
#include "items/items.h"
#include "items/weapons.h"
#include "items/weapon_definitions.h"
#include "items/equipment_definitions.h"
#include "items/projectile_definitions.h"
#include "scenario/scenario.h"
#include "scenario/scenario_definitions.h"
#include "network_distributed.h"
#include "../src/ce_correction.h"
#include "../src/ce_deltas.h"
#include "../src/ce_input.h"

#include <math.h>
#include <stdio.h>

/* (elsewhere in the port) */
boolean tag_index_is_group(long tag_index, long group_tag);
void network_player_attach_unit(long player_index, long unit_index);
void network_player_detach_unit(long player_index);
void update_client_handle_relayed_action(short player_index, long update_number, struct player_action const *action,
	unsigned short const *control_flags, short count);

enum
{
	/* the server's object numbers: 9 bits, 0 none */
	CE_OBJECTS = 512,
	/* its player numbers: 5 bits */
	CE_PLAYERS = 32,
	/* a weapon index of 3 bits, a grenade's of 2: all set is none */
	CE_NO_WEAPON = 7,
	CE_NO_GRENADE = 3,
};

/* a place this far from the last (world units) is taken at once, nearer
is glided to */
#define CE_BLEND_DISTANCE 2.0f
/* the largest a place may be (the wire's own range) */
#define CE_WORLD_BOUND 5000.0f

enum
{
	DELTA_OBJECT_DELETION = 0,
	DELTA_PROJECTILE_UPDATE = 1,
	DELTA_EQUIPMENT_UPDATE = 2,
	DELTA_WEAPON_UPDATE = 3,
	DELTA_BIPED_UPDATE = 4,
	DELTA_VEHICLE_UPDATE = 5,
	DELTA_PLAYER_CREATE = 7,
	DELTA_PLAYER_SPAWN = 8,
	DELTA_PLAYER_EXIT_VEHICLE = 9,
	DELTA_UNIT_DROP_CURRENT_WEAPON = 27,
	DELTA_VEHICLE_NEW = 28,
	DELTA_BIPED_NEW = 29,
	DELTA_PROJECTILE_NEW = 30,
	DELTA_EQUIPMENT_NEW = 31,
	DELTA_WEAPON_NEW = 32,
	DELTA_REMOTE_PLAYER_ACTION = 37,
	DELTA_SUPER_REMOTE_PLAYERS_ACTION = 38,
	DELTA_REMOTE_PLAYER_POSITION = 39,
	DELTA_REMOTE_PLAYER_VEHICLE = 40,
	DELTA_REMOTE_PLAYER_TOTAL_BIPED = 41,
	DELTA_REMOTE_PLAYER_TOTAL_VEHICLE = 42,
	DELTA_NETGAME_EQUIPMENT_NEW = 47,
};

static struct
{
	boolean up;
	/* our player's roster slot */
	int our_slot;
	/* each number's object, NONE for none */
	long object[CE_OBJECTS];
	/* each server player number's roster slot (player_create), NONE: its
	own number */
	int slot[CE_PLAYERS];
	/* each player's last action (a partial update keeps the rest), and
	the updates relayed */
	struct player_action action[CE_PLAYERS];
	long action_number[CE_PLAYERS];
	/* statistics, for the log */
	long made, refused, deleted;
} ce_objects;

void platform_log(char const *format, ...);

/* a refusal: counted, and the first few in the log (why) */
static void refuse(const struct ce_delta *delta, char const *why)
{
	ce_objects.refused++;
	if (ce_objects.refused <= 16)
		platform_log("ce objects: delta %d refused: %s", delta->type, why);
}

/* ---------- reading */

static boolean word_of(const struct ce_delta *delta, int field, unsigned int *out)
{
	int count;
	const unsigned int *value = ce_delta_value(delta, field, &count);

	if (!value || count != 1)
		return FALSE;
	*out = *value;
	return TRUE;
}

static boolean place_valid(real_point3d const *point)
{
	return fabsf(point->x) <= CE_WORLD_BOUND && fabsf(point->y) <= CE_WORLD_BOUND &&
		fabsf(point->z) <= CE_WORLD_BOUND;
}

/* a field's point (raw reals; a partial one's components not sent kept
from point) */
static boolean point_of(const struct ce_delta *delta, int field, real_point3d *point)
{
	float values[3];

	values[0] = point->x;
	values[1] = point->y;
	values[2] = point->z;
	if (ce_delta_reals(delta, field, values) != 3)
		return FALSE;
	point->x = values[0];
	point->y = values[1];
	point->z = values[2];
	return place_valid(point);
}

/* a field's position (whole, or an offset from point) */
static boolean position_of(const struct ce_delta *delta, int field, real_point3d *point)
{
	float values[3];

	values[0] = point->x;
	values[1] = point->y;
	values[2] = point->z;
	if (!ce_delta_position(delta, field, values))
		return FALSE;
	point->x = values[0];
	point->y = values[1];
	point->z = values[2];
	return place_valid(point);
}

static boolean velocity_of(const struct ce_delta *delta, int field, real_vector3d *vector)
{
	float values[3];

	if (!ce_delta_velocity(delta, field, values))
		return FALSE;
	vector->i = values[0];
	vector->j = values[1];
	vector->k = values[2];
	return TRUE;
}

static boolean direction_of(const struct ce_delta *delta, int field, real_vector3d *vector)
{
	float values[3];

	if (!ce_delta_direction(delta, field, values))
		return FALSE;
	vector->i = values[0];
	vector->j = values[1];
	vector->k = values[2];
	return TRUE;
}

/* forward and up as a pair the game takes (else the defaults) */
static void axes_make(real_vector3d *forward, real_vector3d *up)
{
	real dot = forward->i * up->i + forward->j * up->j + forward->k * up->k;
	real length;

	up->i -= forward->i * dot;
	up->j -= forward->j * dot;
	up->k -= forward->k * dot;
	length = (real)sqrt(up->i * up->i + up->j * up->j + up->k * up->k);
	if (!(length > 0.001f) || !(fabsf(forward->i) + fabsf(forward->j) + fabsf(forward->k) > 0.001f))
	{
		forward->i = 1.0f;
		forward->j = 0.0f;
		forward->k = 0.0f;
		up->i = 0.0f;
		up->j = 0.0f;
		up->k = 1.0f;
		return;
	}
	up->i /= length;
	up->j /= length;
	up->k /= length;
}

/* whether the server's player number is ours (by its roster slot) */
static boolean ours(int number)
{
	int slot;

	if (number < 0 || number >= CE_PLAYERS)
		return FALSE;
	slot = ce_objects.slot[number] != NONE ? ce_objects.slot[number] : number;
	return slot == ce_objects.our_slot;
}

/* ---------- objects */

/* the object a number names, of the kinds in mask (NONE: none) */
static long object_of(unsigned int number, unsigned long mask)
{
	long object_index;

	if (number == 0 || number >= CE_OBJECTS)
		return NONE;
	object_index = ce_objects.object[number];
	if (object_index == NONE || !object_try_and_get_and_verify_type(object_index, mask))
		return NONE;
	return object_index;
}

static long object_field(const struct ce_delta *delta, int field, unsigned long mask)
{
	unsigned int number;

	return word_of(delta, field, &number) ? object_of(number, mask) : NONE;
}

static void forget(unsigned int number)
{
	if (number == 0 || number >= CE_OBJECTS || ce_objects.object[number] == NONE)
		return;
	network_objects_foreign_delete(ce_objects.object[number]);
	ce_objects.object[number] = NONE;
	ce_objects.deleted++;
}

/* our player for the server's player number */
long ce_objects_player(int number)
{
	struct data_iterator iterator;
	int slot;

	if (!ce_objects.up || number < 0 || number >= CE_PLAYERS || !player_data)
		return NONE;
	slot = ce_objects.slot[number] != NONE ? ce_objects.slot[number] : number;
	data_iterator_new(&iterator, player_data);
	while (data_iterator_next(&iterator))
	{
		if (DATUM_INDEX_TO_ABSOLUTE_INDEX(iterator.datum_index) == slot)
			return iterator.datum_index;
	}
	return NONE;
}

long ce_objects_object(int number)
{
	return number > 0 && number < CE_OBJECTS && ce_objects.up ? ce_objects.object[number] : NONE;
}

/* the fields every new object starts with: definition, number, owner team
and player; the definition must be a tag of group */
static boolean placement_start(const struct ce_delta *delta, long group, struct object_placement_data *placement,
	unsigned int *number)
{
	unsigned int definition, team, player;

	if (!word_of(delta, 0, &definition) || !word_of(delta, 1, number) || *number == 0 || *number >= CE_OBJECTS ||
		!tag_index_is_group((long)definition, group))
	{
		return FALSE;
	}
	object_placement_data_new(placement, (long)definition, NONE);
	if (word_of(delta, 2, &team) && team < 0xffff && team < 16)
		placement->owner_team_index = (short)team;
	if (word_of(delta, 3, &player))
		placement->owner_player_index = ce_objects_player((int)player);
	return TRUE;
}

/* made at its number (whatever had it gone): the object, or NONE */
static long make(unsigned int number, struct object_placement_data *placement)
{
	long object_index;

	forget(number);
	axes_make(&placement->forward, &placement->up);
	object_index = network_objects_foreign_new(placement);
	if (object_index == NONE)
	{
		ce_objects.refused++;
		if (ce_objects.refused <= 16)
			platform_log("ce objects: object %u couldn't be made", number);
		return NONE;
	}
	ce_objects.object[number] = object_index;
	ce_objects.made++;
	return object_index;
}

static void weapon_rounds(long weapon_index, int magazine, unsigned int total, unsigned int loaded, boolean have_loaded)
{
	struct weapon_datum *weapon = (struct weapon_datum *)object_try_and_get_and_verify_type(weapon_index,
		_object_mask_weapon);
	struct weapon_definition *definition;
	struct weapon_magazine_definition *magazine_definition;
	struct weapon_magazine *state;
	short total_maximum;

	if (!weapon)
		return;
	definition = weapon_definition_get(weapon->definition_index);
	if (magazine >= definition->weapon.magazines.count || magazine >= 2)
		return;
	magazine_definition = TAG_BLOCK_GET_ELEMENT(&definition->weapon.magazines, magazine,
		struct weapon_magazine_definition);
	total_maximum = MAX(magazine_definition->rounds_total_maximum, magazine_definition->rounds_total_initial);
	state = &weapon->weapon.magazines[magazine];
	state->rounds_total = (short)MIN((long)total, (long)total_maximum);
	if (have_loaded)
		state->rounds_loaded = (short)MIN((long)loaded, (long)magazine_definition->rounds_loaded_maximum);
}

static void weapon_age(long weapon_index, unsigned int age)
{
	struct weapon_datum *weapon = (struct weapon_datum *)object_try_and_get_and_verify_type(weapon_index,
		_object_mask_weapon);

	if (weapon)
		weapon->weapon.age = (real)(age & 63) / 63.0f;
}

/* a unit's grenades (two counts of 3 bits) and vitality (body 3 bits of 1,
shield 6 of 3) */
static void unit_state(long unit_index, const struct ce_delta *delta, int grenades_field, int body_field,
	int shield_field)
{
	struct unit_datum *unit = (struct unit_datum *)object_try_and_get_and_verify_type(unit_index, _object_mask_unit);
	unsigned int value;

	if (!unit)
		return;
	if (word_of(delta, grenades_field, &value))
	{
		unit->unit.grenade_counts[0] = (char)(value & 7);
		unit->unit.grenade_counts[1] = (char)(value >> 3 & 7);
	}
	if (word_of(delta, body_field, &value))
		unit->object.body_vitality = (real)(value & 7) / 7.0f;
	if (word_of(delta, shield_field, &value))
		unit->object.shield_vitality = (real)(value & 63) / 21.0f;
}

static void object_new_delta(const struct ce_delta *delta)
{
	struct object_placement_data placement;
	unsigned int number, value;
	long object_index;
	real_point3d position = { 0.0f, 0.0f, 0.0f };

	switch (delta->type)
	{
	case DELTA_VEHICLE_NEW:
		if (!placement_start(delta, VEHICLE_DEFINITION_TAG, &placement, &number) || !point_of(delta, 10, &position))
			break;
		placement.position = position;
		direction_of(delta, 11, &placement.forward);
		direction_of(delta, 12, &placement.up);
		velocity_of(delta, 13, &placement.translational_velocity);
		velocity_of(delta, 14, &placement.angular_velocity);
		make(number, &placement);
		return;
	case DELTA_BIPED_NEW:
	{
		int count, index;
		const unsigned int *colors;

		if (!placement_start(delta, BIPED_DEFINITION_TAG, &placement, &number) || !point_of(delta, 11, &position))
			break;
		placement.position = position;
		direction_of(delta, 5, &placement.forward);
		direction_of(delta, 6, &placement.up);
		velocity_of(delta, 12, &placement.translational_velocity);
		colors = ce_delta_value(delta, 7, &count);
		if (colors && count == 12)
		{
			for (index = 0; index < 12; index++)
			{
				float color;

				csmemcpy(&color, &colors[index], sizeof(color));
				if (!(color >= 0.0f && color <= 1.0f))
					color = 1.0f;
				((real *)placement.change_colors)[index] = color;
			}
		}
		object_index = make(number, &placement);
		if (object_index != NONE)
			unit_state(object_index, delta, 13, 14, 15);
		return;
	}
	case DELTA_PROJECTILE_NEW:
		if (!placement_start(delta, PROJECTILE_DEFINITION_TAG, &placement, &number) || !position_of(delta, 9, &position))
			break;
		placement.position = position;
		direction_of(delta, 5, &placement.forward);
		direction_of(delta, 6, &placement.up);
		velocity_of(delta, 7, &placement.angular_velocity);
		velocity_of(delta, 10, &placement.translational_velocity);
		make(number, &placement);
		return;
	case DELTA_EQUIPMENT_NEW:
		if (!placement_start(delta, EQUIPMENT_DEFINITION_TAG, &placement, &number) || !point_of(delta, 9, &position))
			break;
		placement.position = position;
		direction_of(delta, 6, &placement.forward);
		direction_of(delta, 7, &placement.up);
		velocity_of(delta, 10, &placement.translational_velocity);
		velocity_of(delta, 11, &placement.angular_velocity);
		make(number, &placement);
		return;
	case DELTA_WEAPON_NEW:
	{
		unsigned int total[2] = { 0, 0 }, loaded[2] = { 0, 0 };
		int magazine;

		if (!placement_start(delta, WEAPON_DEFINITION_TAG, &placement, &number))
			break;
		/* (a held weapon has no place of its own: its holder's, given at
		the spawn) */
		point_of(delta, 9, &position);
		placement.position = position;
		direction_of(delta, 6, &placement.forward);
		direction_of(delta, 7, &placement.up);
		velocity_of(delta, 10, &placement.translational_velocity);
		object_index = make(number, &placement);
		if (object_index == NONE)
			return;
		for (magazine = 0; magazine < 2; magazine++)
		{
			boolean have_loaded = word_of(delta, 14 + magazine, &loaded[magazine]);

			if (word_of(delta, 11 + magazine, &total[magazine]))
				weapon_rounds(object_index, magazine, total[magazine], loaded[magazine], have_loaded);
		}
		if (word_of(delta, 13, &value))
			weapon_age(object_index, value);
		return;
	}
	case DELTA_NETGAME_EQUIPMENT_NEW:
	{
		struct scenario *scenario = global_scenario_get();
		struct scenario_netgame_equipment *equipment;
		unsigned int definition, item;

		if (!word_of(delta, 0, &number) || number == 0 || number >= CE_OBJECTS || !word_of(delta, 1, &definition) ||
			!word_of(delta, 2, &item) || !scenario || (long)item >= scenario->netgame_equipment.count ||
			(!tag_index_is_group((long)definition, WEAPON_DEFINITION_TAG) &&
				!tag_index_is_group((long)definition, EQUIPMENT_DEFINITION_TAG)))
		{
			break;
		}
		equipment = TAG_BLOCK_GET_ELEMENT(&scenario->netgame_equipment, item, struct scenario_netgame_equipment);
		object_placement_data_new(&placement, (long)definition, NONE);
		placement.position = equipment->position;
		vector3d_from_angle(&placement.forward, equipment->facing);
		object_index = make(number, &placement);
		if (object_index != NONE)
		{
			object_set_garbage(object_index, FALSE);
			if (TEST_FLAG(equipment->flags, 0) /* (created at rest: game_engine.c) */)
				SET_FLAG(object_get(object_index)->object.flags, _object_at_rest_bit, TRUE);
		}
		return;
	}
	}
	refuse(delta, "a new object's number, definition or place");
}

/* an object moved: to its place (a partial update's: what it had kept),
turned and going as the server says */
static void move(long object_index, real_point3d const *position, real_vector3d const *forward,
	real_vector3d const *up, real_vector3d const *velocity, real_vector3d const *angular_velocity)
{
	struct object_datum *object = object_get(object_index);
	real_vector3d valid_forward = forward ? *forward : object->object.forward;
	real_vector3d valid_up = up ? *up : object->object.up;

	/* (one carried goes with its carrier, and one in a unit's inventory
is out of the world: the server's updates of its weapons say where the
unit is) */
	if (object->object.parent_object_index != NONE ||
		!TEST_FLAG(object->object.flags, _object_connected_to_map_bit))
	{
		return;
	}
	axes_make(&valid_forward, &valid_up);
	network_objects_reconcile(object_index, position, &valid_forward, &valid_up, velocity, angular_velocity,
		CE_BLEND_DISTANCE);
}

static void object_update_delta(const struct ce_delta *delta)
{
	real_point3d position;
	real_vector3d velocity, angular_velocity, forward, up;
	boolean have_velocity, have_angular, have_place;
	long object_index;
	unsigned int value;

	switch (delta->type)
	{
	case DELTA_PROJECTILE_UPDATE:
		object_index = object_field(delta, 0, _object_mask_projectile);
		if (object_index == NONE)
			break;
		position = object_get(object_index)->object.position;
		have_place = position_of(delta, 4, &position);
		have_velocity = velocity_of(delta, 5, &velocity);
		if (have_place)
			move(object_index, &position, NULL, NULL, have_velocity ? &velocity : NULL, NULL);
		return;
	case DELTA_EQUIPMENT_UPDATE:
	case DELTA_WEAPON_UPDATE:
		object_index = object_field(delta, 0, delta->type == DELTA_WEAPON_UPDATE ? _object_mask_weapon :
			_object_mask_equipment);
		if (object_index == NONE)
			break;
		position = object_get(object_index)->object.position;
		have_place = point_of(delta, 4, &position);
		have_velocity = velocity_of(delta, 5, &velocity);
		have_angular = delta->type == DELTA_EQUIPMENT_UPDATE && velocity_of(delta, 6, &angular_velocity);
		if (have_place)
			move(object_index, &position, NULL, NULL, have_velocity ? &velocity : NULL,
				have_angular ? &angular_velocity : NULL);
		if (delta->type == DELTA_WEAPON_UPDATE)
		{
			struct weapon_datum *weapon = weapon_get(object_index);

			if (word_of(delta, 6, &value))
				weapon_rounds(object_index, 0, value, (unsigned int)weapon->weapon.magazines[0].rounds_loaded, FALSE);
			if (word_of(delta, 7, &value))
				weapon_rounds(object_index, 1, value, (unsigned int)weapon->weapon.magazines[1].rounds_loaded, FALSE);
			if (word_of(delta, 8, &value))
				weapon_age(object_index, value);
		}
		return;
	case DELTA_BIPED_UPDATE:
		object_index = object_field(delta, 0, _object_mask_biped);
		if (object_index == NONE)
			break;
		unit_state(object_index, delta, 5, 6, 7);
		return;
	case DELTA_VEHICLE_UPDATE:
	{
		struct object_datum *object;

		object_index = object_field(delta, 2, _object_mask_vehicle);
		if (object_index == NONE)
			break;
		object = object_get(object_index);
		position = object->object.position;
		forward = object->object.forward;
		up = object->object.up;
		have_place = position_of(delta, 6, &position);
		have_velocity = velocity_of(delta, 7, &velocity);
		have_angular = velocity_of(delta, 8, &angular_velocity);
		direction_of(delta, 9, &forward);
		direction_of(delta, 10, &up);
		if (have_place)
			move(object_index, &position, &forward, &up, have_velocity ? &velocity : NULL,
				have_angular ? &angular_velocity : NULL);
		if (word_of(delta, 5, &value))
			SET_FLAG(object->object.flags, _object_at_rest_bit, value ? TRUE : FALSE);
		return;
	}
	}
	refuse(delta, "an update of an object we don't have");
}

/* ---------- players */

static void player_spawn_delta(const struct ce_delta *delta)
{
	unsigned int number, value;
	long player_index, unit_index, vehicle_index;
	struct player_datum *player;
	short slot;

	if (!word_of(delta, 0, &number))
		return;
	player_index = ce_objects_player((int)number);
	unit_index = object_field(delta, 1, _object_mask_unit);
	if (player_index == NONE || unit_index == NONE)
	{
		platform_log("ce objects: spawn of player %u refused: %s", number,
			player_index == NONE ? "no such player here" : "no such unit");
		refuse(delta, "a spawn");
		return;
	}
	platform_log("ce objects: player %u spawned%s", number, ours((int)number) ? " (ours)" : "");
	player = player_get(player_index);
	if (player->unit_index != NONE && player->unit_index != unit_index)
		network_player_detach_unit(player_index);
	if (player->unit_index != unit_index)
		network_player_attach_unit(player_index, unit_index);
	for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT && slot < 4; slot++)
	{
		long weapon_index = object_field(delta, 5 + slot, _object_mask_weapon);

		if (weapon_index != NONE)
			network_objects_foreign_set_weapon(unit_index, slot, weapon_index);
	}
	if (word_of(delta, 9, &value) && value < MAXIMUM_WEAPONS_PER_UNIT &&
		unit_get(unit_index)->unit.weapon_object_indices[value] != NONE)
	{
		unit_get(unit_index)->unit.desired_weapon_index = (short)value;
	}
	vehicle_index = object_field(delta, 3, _object_mask_unit);
	if (vehicle_index != NONE && word_of(delta, 4, &value) && value < 0xffff)
		network_objects_set_seat(unit_index, vehicle_index, (short)value);
}

/* the unit's weapon slot holding weapon_index (NONE: none) */
static short weapon_slot(long unit_index, long weapon_index)
{
	struct unit_datum *unit = unit_get(unit_index);
	short slot;

	for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
	{
		if (unit->unit.weapon_object_indices[slot] == weapon_index)
			return slot;
	}
	return NONE;
}

/* control flags of 10 bits (CE_INPUT_SENT_FLAGS), back to the unit's 15 */
static unsigned long control_flags_from(unsigned int bits)
{
	unsigned long flags = 0;
	int flag, sent = 0;

	for (flag = 0; flag < 16; flag++)
	{
		if (!(CE_INPUT_SENT_FLAGS >> flag & 1))
			continue;
		if (bits >> sent & 1)
			flags |= 1ul << flag;
		sent++;
	}
	return flags;
}

/* a throttle of 4 bits (2 a component, left/right first: the low bit -1,
the high +1) */
static void throttle_from(unsigned int bits, real_vector2d *throttle)
{
	float values[2] = { 0.0f, 0.0f };
	float length;
	int component;

	for (component = 1; component >= 0; component--)
	{
		if (bits & 1)
			values[component] = -1.0f;
		if (bits & 2)
			values[component] = 1.0f;
		bits >>= 2;
	}
	length = (float)sqrt(values[0] * values[0] + values[1] * values[1]);
	if (length > 0.0001f)
	{
		values[0] /= length;
		values[1] /= length;
	}
	throttle->i = values[0];
	throttle->j = values[1];
}

/* a remote player's action: the fields from first on (ticks, flags,
facing, throttle, trigger, weapon, grenade), on the last it had */
static void remote_action(long player_index, int number, const struct ce_delta *delta, int first)
{
	struct player_action *action = &ce_objects.action[number];
	unsigned short control_flags;
	real_vector3d facing;
	unsigned int value;

	if (word_of(delta, first + 1, &value))
		action->control_flags = control_flags_from(value);
	if (direction_of(delta, first + 2, &facing))
	{
		real yaw = (real)atan2(facing.j, facing.i);

		if (yaw < 0.0f)
			yaw += (real)(2.0 * 3.14159265358979323846);
		action->desired_facing.yaw = yaw;
		action->desired_facing.pitch = (real)asin(PIN(facing.k, -1.0f, 1.0f));
	}
	if (word_of(delta, first + 3, &value))
		throttle_from(value, &action->throttle);
	if (word_of(delta, first + 4, &value))
		action->primary_trigger = value ? 1.0f : 0.0f;
	if (word_of(delta, first + 5, &value))
		action->desired_weapon_index = value == CE_NO_WEAPON ? NONE : (short)value;
	if (word_of(delta, first + 6, &value))
		action->desired_grenade_index = value == CE_NO_GRENADE ? NONE : (short)value;
	action->desired_zoom_level = NONE;
	/* (ours is our own input's) */
	if (ours(number))
		return;
	control_flags = (unsigned short)action->control_flags;
	ce_objects.action_number[number]++;
	update_client_handle_relayed_action((short)DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index),
		ce_objects.action_number[number], action, &control_flags, 1);
}

/* a remote player's place: its unit's (field position), or its vehicle's
(fields vehicle, position, velocity, angular velocity, forward, up) */
static void remote_place(long player_index, int number, const struct ce_delta *delta, int vehicle_field,
	int position_field)
{
	struct player_datum *player = player_get(player_index);
	long object_index = player->unit_index;
	real_point3d position;
	real_vector3d velocity, angular_velocity, forward, up;
	boolean have_velocity = FALSE, have_angular = FALSE;

	/* (ours: its corrections are the next step's) */
	if (ours(number) || object_index == NONE || !object_try_and_get(object_index))
		return;
	if (vehicle_field != NONE)
	{
		object_index = object_field(delta, vehicle_field, _object_mask_vehicle);
		if (object_index == NONE)
			return;
		have_velocity = velocity_of(delta, position_field + 1, &velocity);
		have_angular = velocity_of(delta, position_field + 2, &angular_velocity);
	}
	else if (object_get(object_index)->object.parent_object_index != NONE)
		return;
	position = object_get(object_index)->object.position;
	forward = object_get(object_index)->object.forward;
	up = object_get(object_index)->object.up;
	if (vehicle_field != NONE)
	{
		direction_of(delta, position_field + 3, &forward);
		direction_of(delta, position_field + 4, &up);
	}
	if (!position_of(delta, position_field, &position))
		return;
	move(object_index, &position, &forward, &up, have_velocity ? &velocity : NULL,
		have_angular ? &angular_velocity : NULL);
}

static void remote_player_delta(const struct ce_delta *delta)
{
	unsigned int number;
	long player_index;

	if (!word_of(delta, 0, &number) || number >= CE_PLAYERS)
		return;
	player_index = ce_objects_player((int)number);
	if (player_index == NONE)
		return;
	switch (delta->type)
	{
	case DELTA_REMOTE_PLAYER_ACTION:
	case DELTA_SUPER_REMOTE_PLAYERS_ACTION:
		remote_action(player_index, (int)number, delta, 3);
		break;
	case DELTA_REMOTE_PLAYER_POSITION:
		remote_place(player_index, (int)number, delta, NONE, 3);
		break;
	case DELTA_REMOTE_PLAYER_VEHICLE:
		remote_place(player_index, (int)number, delta, 3, 4);
		break;
	case DELTA_REMOTE_PLAYER_TOTAL_BIPED:
		remote_action(player_index, (int)number, delta, 4);
		remote_place(player_index, (int)number, delta, NONE, 11);
		break;
	case DELTA_REMOTE_PLAYER_TOTAL_VEHICLE:
		remote_action(player_index, (int)number, delta, 4);
		remote_place(player_index, (int)number, delta, 11, 12);
		break;
	}
}

/* ---------- public code */

void ce_objects_begin(int our_player)
{
	int index;

	csmemset(&ce_objects, 0, sizeof(ce_objects));
	ce_objects.up = TRUE;
	ce_objects.our_slot = our_player;
	for (index = 0; index < CE_OBJECTS; index++)
		ce_objects.object[index] = NONE;
	for (index = 0; index < CE_PLAYERS; index++)
	{
		ce_objects.slot[index] = NONE;
		ce_objects.action[index].desired_weapon_index = NONE;
		ce_objects.action[index].desired_grenade_index = NONE;
		ce_objects.action[index].desired_zoom_level = NONE;
	}
}

void ce_objects_end(void)
{
	if (ce_objects.up)
	{
		platform_log("ce objects: %ld made, %ld deleted, %ld refused", ce_objects.made, ce_objects.deleted,
			ce_objects.refused);
	}
	/* (the objects themselves go with the map) */
	ce_objects.up = FALSE;
}

boolean ce_objects_delta(const struct ce_delta *delta)
{
	unsigned int number, value;
	long unit_index;

	if (!ce_objects.up)
		return FALSE;
	switch (delta->type)
	{
	case DELTA_OBJECT_DELETION:
		if (word_of(delta, 0, &number))
			forget(number);
		return TRUE;
	case DELTA_PROJECTILE_UPDATE:
	case DELTA_EQUIPMENT_UPDATE:
	case DELTA_WEAPON_UPDATE:
	case DELTA_BIPED_UPDATE:
	case DELTA_VEHICLE_UPDATE:
		object_update_delta(delta);
		return TRUE;
	case DELTA_VEHICLE_NEW:
	case DELTA_BIPED_NEW:
	case DELTA_PROJECTILE_NEW:
	case DELTA_EQUIPMENT_NEW:
	case DELTA_WEAPON_NEW:
	case DELTA_NETGAME_EQUIPMENT_NEW:
		object_new_delta(delta);
		return TRUE;
	case DELTA_PLAYER_CREATE:
		/* (a roster slot's player number) */
		if (word_of(delta, 0, &value) && word_of(delta, 2, &number) && number < CE_PLAYERS && value < CE_PLAYERS)
		{
			ce_objects.slot[number] = (int)value;
			platform_log("ce objects: player %u is the roster's %u", number, value);
		}
		return TRUE;
	case DELTA_PLAYER_SPAWN:
		player_spawn_delta(delta);
		return TRUE;
	case DELTA_PLAYER_EXIT_VEHICLE:
		unit_index = object_field(delta, 0, _object_mask_unit);
		if (unit_index != NONE && object_get(unit_index)->object.parent_object_index != NONE)
			network_objects_set_seat(unit_index, NONE, NONE);
		return TRUE;
	case DELTA_UNIT_DROP_CURRENT_WEAPON:
	{
		long weapon_index;
		short slot;

		unit_index = object_field(delta, 0, _object_mask_unit);
		weapon_index = object_field(delta, 1, _object_mask_weapon);
		if (unit_index != NONE && weapon_index != NONE && (slot = weapon_slot(unit_index, weapon_index)) != NONE)
			network_objects_foreign_set_weapon(unit_index, slot, NONE);
		return TRUE;
	}
	case DELTA_REMOTE_PLAYER_ACTION:
	case DELTA_SUPER_REMOTE_PLAYERS_ACTION:
	case DELTA_REMOTE_PLAYER_POSITION:
	case DELTA_REMOTE_PLAYER_VEHICLE:
	case DELTA_REMOTE_PLAYER_TOTAL_BIPED:
	case DELTA_REMOTE_PLAYER_TOTAL_VEHICLE:
		remote_player_delta(delta);
		return TRUE;
	}
	return FALSE;
}

boolean ce_objects_correct_vehicle(long unit_index, struct ce_correction_motion const *motion)
{
	struct unit_datum *unit;
	long vehicle_index;
	real_point3d position;
	real_vector3d velocity, angular_velocity, forward, up;

	if (!ce_objects.up || motion->vehicle <= 0 || motion->vehicle >= CE_OBJECTS ||
		!object_try_and_get_and_verify_type(unit_index, _object_mask_unit))
	{
		return FALSE;
	}
	unit = unit_get(unit_index);
	vehicle_index = object_of((unsigned int)motion->vehicle, _object_mask_vehicle);
	/* (that vehicle, and we drive it: retail corrects only its driver) */
	if (vehicle_index == NONE || unit->object.parent_object_index != vehicle_index ||
		unit_get(vehicle_index)->unit.driver_object_index != unit_index)
	{
		return FALSE;
	}
	position.x = motion->position[0];
	position.y = motion->position[1];
	position.z = motion->position[2];
	velocity.i = motion->velocity[0];
	velocity.j = motion->velocity[1];
	velocity.k = motion->velocity[2];
	angular_velocity.i = motion->angular_velocity[0];
	angular_velocity.j = motion->angular_velocity[1];
	angular_velocity.k = motion->angular_velocity[2];
	forward.i = motion->forward[0];
	forward.j = motion->forward[1];
	forward.k = motion->forward[2];
	up.i = motion->up[0];
	up.j = motion->up[1];
	up.k = motion->up[2];
	/* (a direction the server hasn't sent yet: the vehicle's own) */
	if (forward.i * forward.i + forward.j * forward.j + forward.k * forward.k < 0.25f)
		forward = object_get(vehicle_index)->object.forward;
	if (up.i * up.i + up.j * up.j + up.k * up.k < 0.25f)
		up = object_get(vehicle_index)->object.up;
	if (!place_valid(&position))
		return FALSE;
	move(vehicle_index, &position, &forward, &up, &velocity, &angular_velocity);
	return TRUE;
}

void ce_objects_summary(char *out, int size)
{
	snprintf(out, (size_t)size, "objects %ld made, %ld deleted, %ld refused", ce_objects.made, ce_objects.deleted,
		ce_objects.refused);
}

void ce_objects_update(void)
{
	if (!ce_objects.up || !game_in_progress())
		return;
	network_objects_foreign_tick();
}

#else

void ce_objects_begin(int our_player)
{
	(void)our_player;
}

void ce_objects_end(void)
{
}

boolean ce_objects_delta(const struct ce_delta *delta)
{
	(void)delta;
	return FALSE;
}

void ce_objects_summary(char *out, int size)
{
	if (size > 0)
		out[0] = 0;
}

void ce_objects_update(void)
{
}

long ce_objects_object(int number)
{
	(void)number;
	return NONE;
}

long ce_objects_player(int number)
{
	(void)number;
	return NONE;
}

boolean ce_objects_correct_vehicle(long unit_index, struct ce_correction_motion const *motion)
{
	(void)unit_index;
	(void)motion;
	return FALSE;
}

#endif
