/*
H3_WEAPON_CAMERA.C

A player on a Halo 3 level carrying a turret taken off its mount - the
missile pod, the flamethrower - is seen in third person, from behind, while
it is in hand, as Halo 3 shows it: Halo 3's maps hold no first-person model
or animations for these weapons, only their world models. The weapons are
the ones made for the level with no first-person model (h3_weapons.c); the
answer is the same for drawing and for aiming (director.c), as the MCC
weapon camera's is.

HALO_H3_TURRET_CAMERA=0: first person, as before (no weapon drawn).
*/

#include "cseries.h"
#include "halo2_mode.h"
#include "items/weapons.h"
#include "items/weapon_definitions.h"
#include "objects/objects.h"
#include "scenario/scenario.h"
#include "tag_files/tag_groups.h"
#include "units/units.h"

#include <stdlib.h>
#include <string.h>

boolean h3_weapon_camera_following(long unit_index)
{
	static int setting = -1;
	struct unit_datum *unit;
	struct weapon_datum *weapon;
	struct weapon_definition *definition;
	char const *scenario;
	short slot;
	long weapon_index;

	if (setting < 0)
		setting = !(getenv("HALO_H3_TURRET_CAMERA") && !atoi(getenv("HALO_H3_TURRET_CAMERA")));
	if (!setting || unit_index == NONE || !halo3_mode_active())
		return FALSE;
	/* (a Halo 3 level's scenario: h3\...) */
	scenario = global_scenario_index != NONE ? tag_get_name(global_scenario_index) : NULL;
	if (!scenario || strncmp(scenario, "h3\\", 3))
		return FALSE;
	unit = unit_try_and_get(unit_index);
	if (!unit || unit->object.parent_object_index != NONE || TEST_FLAG(unit->object.damage_flags, _object_dead_bit))
		return FALSE;
	slot = unit->unit.current_weapon_index;
	if (slot < 0 || slot >= MAXIMUM_WEAPONS_PER_UNIT || (weapon_index = unit->unit.weapon_object_indices[slot]) == NONE ||
		!(weapon = weapon_try_and_get(weapon_index)))
	{
		return FALSE;
	}
	definition = weapon_definition_get(weapon->definition_index);
	return definition->weapon.interface_definition.first_person_model.index == NONE;
}
