/*
MUTATOR_TAGS.C

A mutator's tag edits (docs/mutators.md, "Tag edits"): values that a mutator
sets in the tags of the map a game plays, after the map has loaded and been
checked (tag_validate.c), before any of its objects is made. A mutator is
still only data: it can set no field but those listed here, each checked
against its type and range, so it does no more than a map built with those
values would.

The list below is the whole of what a mutator may touch. It is not taken from
tag_schema*.c: that describes the structural fields a map is validated by
(blocks, references, enums, strings) and names no plain number, so a field
like zoom_level_count is invisible to it. The offsets here come from
offsetof on the real structures, which is safe in the 64-bit builds because
the tag structures keep the Xbox layout (never a literal offset).

An edit names a tag (its group, by a name of this file's, and its name), a
field in it (a path: a field's name, then for a block the element's index or
name, "triggers.0.rounds_between_tracers") and a value: a number, a name (a
tag's, an enum's, flags' separated by commas) or, for a block, elements of
the same block in another tag of the group, copied. A tag, element or tag
named that the map does not have is passed over and logged, on every machine
alike, since every machine of a game plays the same map: the rest are made.

Each edit is undone (its old bytes put back) before the next game's are made,
unless the map's tags have loaded again since (mutator_tags_loaded).

The bytes of an edit are port_mutators.c's; mutators.c's header says what
they are.
*/

#include "cseries.h"
#include "cseries/cseries_windows.h"
#include "cseries/errors.h"
#include "game/game.h"
#include "interface/ui_widget.h"
#include "networking/network_game_globals.h"
#include "items/projectile_definitions.h"
#include "items/weapon_definitions.h"
#include "interface/weapon_hud_interface_definition.h"
#include "interface/hud_definitions.h"
#include "main/console.h"
#include "game/game_globals.h"
#include "objects/damage_effect_definitions.h"
#include "shaders/shader_definitions.h"
#include "scenario/scenario.h"
#include "scenario/scenario_definitions.h"
#include "tag_files/tag_groups.h"
#include "cache/cache_files.h"

#include "../../../linux/game/mutators.h"
#include "../../../linux/game/mutator_tag_memory.h"
#include "../../../linux/game/mutator_tags.h"
#include "../../../linux/game/object_pose.h"
#include "../../../linux/game/object_death.h"
#include "../../../linux/game/explosion_decals.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef HALO_PORT_MUTATORS

/* ---------- constants */

enum
{
	/* the most edits one game undoes, and the bytes one edit puts back (a
	block's elements are undone whole, by their block) */
	MAXIMUM_MUTATOR_TAG_UNDOS = 4096,
	MUTATOR_TAG_UNDO_BYTES = 16,
};

/* a field's kind, and how a mutator's value becomes the tag's */
enum
{
	_mutator_field_short,
	_mutator_field_real,
	/* degrees in a mutator, radians in the tag */
	_mutator_field_angle,
	/* world units a second in a mutator, a tick in the tag */
	_mutator_field_speed,
	/* a real of an array, by its index or one of the field's names, which end
	the path (material_modifiers.dirt) */
	_mutator_field_array,
	/* a short: one of the field's names */
	_mutator_field_enum,
	/* an unsigned long (or a word, by its size): some of the field's names,
	each a bit */
	_mutator_field_flags,
	/* a tag of the field's group, by its name, or none ("") */
	_mutator_field_reference,
	/* a block whose elements' fields are the definition's, by index or by
	the field's names */
	_mutator_field_block,
};

/* ---------- structures */

struct mutator_tag_definition;

struct mutator_tag_field
{
	char const *name;
	short type;
	short size;
	long offset;
	/* the least and most a mutator may set it to */
	float minimum;
	float maximum;
	/* a reference's group */
	unsigned long group_tag;
	/* an enum's or flags' values, or a block's elements' names */
	char const *const *names;
	long name_count;
	/* a block's elements' definition */
	struct mutator_tag_definition const *definition;
};

struct mutator_tag_definition
{
	char const *name;
	struct mutator_tag_field const *fields;
};

struct mutator_tag_group
{
	char const *name;
	unsigned long group_tag;
	struct mutator_tag_definition const *definition;
};

/* an edit's old bytes, put back when the next game's edits are made */
struct mutator_tag_undo
{
	void *address;
	long size;
	byte bytes[MUTATOR_TAG_UNDO_BYTES];
};

/* ---------- the fields a mutator may set */

#define MUTATOR_FIELD(structure, field, type, minimum, maximum) \
	{ #field, (type), (short)sizeof(((structure *)0)->field), (long)offsetof(structure, field), (minimum), \
		(maximum), 0, NULL, 0, NULL }
#define MUTATOR_ENUM_FIELD(structure, field, names) \
	{ #field, _mutator_field_enum, (short)sizeof(((structure *)0)->field), (long)offsetof(structure, field), 0.f, \
		0.f, 0, (names), NUMBEROF(names), NULL }
/* (a flags field's name in a mutator is the tag's without _flags) */
#define MUTATOR_FLAGS_FIELD(name, structure, field, names) \
	{ (name), _mutator_field_flags, (short)sizeof(((structure *)0)->field), (long)offsetof(structure, field), 0.f, \
		0.f, 0, (names), NUMBEROF(names), NULL }
#define MUTATOR_REFERENCE_FIELD(structure, field, group) \
	{ #field, _mutator_field_reference, (short)sizeof(struct tag_reference), (long)offsetof(structure, field), 0.f, \
		0.f, (group), NULL, 0, NULL }
#define MUTATOR_BLOCK_FIELD(structure, field, element, names, definition) \
	{ #field, _mutator_field_block, (short)sizeof(element), (long)offsetof(structure, field), 0.f, 0.f, 0, (names), \
		(names) ? NUMBEROF(names) : 0, &(definition) }
#define MUTATOR_FIELDS_END { NULL, 0, 0, 0, 0.f, 0.f, 0, NULL, 0, NULL }

/* a block's elements, which a copy does not descend into: no field of them is
a mutator's to set one by one */
static struct mutator_tag_field const mutator_no_fields[] = { MUTATOR_FIELDS_END };
static struct mutator_tag_definition const mutator_no_fields_definition = { "elements", mutator_no_fields };

/* a block a mutator may copy elements into, from the same block of another
tag: its elements' size, and the most of them the game holds. The most is the
point, as much as the size: some blocks are read into arrays of a fixed
length, and a copy that made one longer would write past its end */
#define MUTATOR_COPY_BLOCK_FIELD(structure, field, element_size, maximum_count) \
	{ #field, _mutator_field_block, (short)(element_size), (long)offsetof(structure, field), 0.f, \
		(float)(maximum_count), 0, NULL, 0, &mutator_no_fields_definition }

/* an object group's definition is composed (struct weapon_definition is its
object's, its item's and its weapon's one after another), so a weapon's or a
projectile's own fields are named in the mutator without that prefix while
the offset carries it */
#define MUTATOR_SUB_FIELD(structure, sub, field, type, minimum, maximum) \
	{ #field, (type), (short)sizeof(((structure *)0)->sub.field), (long)offsetof(structure, sub.field), (minimum), \
		(maximum), 0, NULL, 0, NULL }
#define MUTATOR_SUB_REFERENCE_FIELD(structure, sub, field, group) \
	{ #field, _mutator_field_reference, (short)sizeof(struct tag_reference), (long)offsetof(structure, sub.field), \
		0.f, 0.f, (group), NULL, 0, NULL }
#define MUTATOR_SUB_ENUM_FIELD(structure, sub, field, names) \
	{ #field, _mutator_field_enum, (short)sizeof(((structure *)0)->sub.field), (long)offsetof(structure, sub.field), \
		0.f, 0.f, 0, (names), NUMBEROF(names), NULL }
/* an array of reals named by its elements, in a structure that is not composed
(a colour's red, green and blue: real_rgb_color is three reals in a row) */
#define MUTATOR_ARRAY_FIELD(structure, field, names, minimum, maximum) \
	{ #field, _mutator_field_array, (short)sizeof(real), (long)offsetof(structure, field), (minimum), (maximum), \
		0, (names), NUMBEROF(names), NULL }
#define MUTATOR_SUB_BLOCK_FIELD(structure, sub, field, element, names, definition) \
	{ #field, _mutator_field_block, (short)sizeof(element), (long)offsetof(structure, sub.field), 0.f, 0.f, 0, \
		(names), (names) ? NUMBEROF(names) : 0, &(definition) }
/* an array of reals in a composed definition, named by its elements */
#define MUTATOR_SUB_ARRAY_FIELD(structure, sub, field, names, minimum, maximum) \
	{ #field, _mutator_field_array, (short)sizeof(((structure *)0)->sub.field[0]), \
		(long)offsetof(structure, sub.field), (minimum), (maximum), 0, (names), NUMBEROF(names), NULL }

/* the material types a projectile's responses and a damage effect's
modifiers are indexed by: game_globals.h's _material_* in their order, with
the prefix taken off. The order is the point: a name is turned into an index,
so a list out of step with the enum does not fail, it writes to the wrong
material. Keep it the enum's exactly (tools/test_mutators.py checks it) */
static char const *const mutator_material_type_names[] =
{
	"dirt", "sand", "stone", "snow", "wood", "hollow_metal", "thin_metal", "thick_metal", "rubber", "glass",
	"force_field", "grunt", "hunter_armor", "hunter_skin", "elite", "jackal", "jackal_energy_shield",
	"engineer", "engineer_force_field", "flood_combat_form", "flood_carrier_form", "cyborg",
	"cyborg_energy_shield", "armored_human", "human", "sentinel", "monitor", "plastic", "water", "leaves",
	"elite_energy_shield", "ice", "hunter_shield",
};

/* projectile_definitions.h's _projectile_material_response_*, in their
order, for the same reason */
static char const *const mutator_material_response_names[] =
{
	"disappear", "detonate", "reflect", "overpenetrate", "attach",
};

/* decal_definitions.h's _decal_definition_*_bit, in their order */
static char const *const mutator_decal_flag_names[] =
{
	"geometry_inherited_by_next_decal_in_chain", "color_interpolate_in_hsv",
	"color_interpolate_along_farthest_hue_path", "no_random_rotation", "water_effect",
	"SAPIEN_ONLY_snap_to_axis", "SAPIEN_ONLY_incremental_counter", "animation_loop", "preserve_aspect",
};

/* decal_definitions.h's _decal_type_*, in their order */
static char const *const mutator_decal_type_names[] =
{
	"scratch", "splatter", "burn", "painted_sign",
};

/* rasterizer_xbox_transparent_geometry.c's _framebuffer_blend_function_*, in
their order (tag_schema_render.c's NUMBER_OF_FRAMEBUFFER_BLEND_FUNCTIONS is 8) */
static char const *const mutator_framebuffer_blend_function_names[] =
{
	"alpha_blend", "multiply", "double_multiply", "add", "subtract", "component_min", "component_max",
	"alpha_multiply_add",
};

/* a colour's parts, as real_rgb_color has them */
static char const *const mutator_rgb_color_names[] =
{
	"red", "green", "blue",
};

/* (hud_weapon.c's enum weapon_crosshair_type) */
static char const *const mutator_crosshair_type_names[] =
{
	"aim", "zoom", "charge", "flash_ammo", "flash_heat", "flash_total_ammo", "flash_total_battery", "reload",
	"fired_with_no_ammo", "threw_with_no_grenade", "flash_ammo_none_for_reload", "flash_secondary_ammo",
	"flash_secondary_total_ammo", "secondary_reload", "fired_secondary_with_no_ammo",
	"flash_secondary_ammo_none_for_reload", "primary_trigger_ready", "secondary_trigger_ready",
	"flash_fired_battery_depleted",
};

static struct mutator_tag_field const mutator_weapon_trigger_fields[] =
{
	MUTATOR_FIELD(struct weapon_trigger_definition, initial_rate_of_fire, _mutator_field_real, 0.f, 300.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, final_rate_of_fire, _mutator_field_real, 0.f, 300.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, rate_of_fire_acceleration_time, _mutator_field_real, 0.f, 60.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, rate_of_fire_deceleration_time, _mutator_field_real, 0.f, 60.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, rounds_between_tracers, _mutator_field_short, 0.f, 32767.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, error_acceleration_time, _mutator_field_real, 0.f, 60.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, error_deceleration_time, _mutator_field_real, 0.f, 60.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, projectile_error_angle_lower_bound, _mutator_field_angle, 0.f,
		180.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, projectile_error_angle_upper_bound, _mutator_field_angle, 0.f,
		180.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, heat_generated_per_round, _mutator_field_real, 0.f, 10.f),
	MUTATOR_FIELD(struct weapon_trigger_definition, age_generated_per_round, _mutator_field_real, 0.f, 10.f),
	MUTATOR_FIELDS_END
};

static struct mutator_tag_definition const mutator_weapon_trigger_definition =
	{ "trigger", mutator_weapon_trigger_fields };

static struct mutator_tag_field const mutator_weapon_fields[] =
{
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, zoom_level_count, _mutator_field_short, 0.f, 32767.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, zoom_magnification_minimum, _mutator_field_real, 0.f, 100.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, zoom_magnification_maximum, _mutator_field_real, 0.f, 100.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, heat_recovery_threshold, _mutator_field_real, 0.f, 1.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, heat_loss_per_second, _mutator_field_real, 0.f, 10.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, age_heat_recovery_penalty, _mutator_field_real, 0.f, 10.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, age_rate_of_fire_penalty, _mutator_field_real, 0.f, 10.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, age_misfire_start, _mutator_field_real, 0.f, 1.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, age_misfire_chance, _mutator_field_real, 0.f, 1.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, active_camo_ding, _mutator_field_real, 0.f, 1.f),
	MUTATOR_SUB_FIELD(struct weapon_definition, weapon, active_camo_regrowth_rate, _mutator_field_real, 0.f, 10.f),
	MUTATOR_SUB_REFERENCE_FIELD(struct weapon_definition, weapon, zoom_in_sound, 'snd!'),
	MUTATOR_SUB_REFERENCE_FIELD(struct weapon_definition, weapon, zoom_out_sound, 'snd!'),
	MUTATOR_SUB_BLOCK_FIELD(struct weapon_definition, weapon, triggers, struct weapon_trigger_definition, NULL,
		mutator_weapon_trigger_definition),
	MUTATOR_FIELDS_END
};

static struct mutator_tag_definition const mutator_weapon_definition = { "weapon", mutator_weapon_fields };

static struct mutator_tag_field const mutator_projectile_material_response_fields[] =
{
	MUTATOR_ENUM_FIELD(struct projectile_material_response_definition, default_response,
		mutator_material_response_names),
	MUTATOR_ENUM_FIELD(struct projectile_material_response_definition, potential_response,
		mutator_material_response_names),
	MUTATOR_FIELD(struct projectile_material_response_definition, potential_skip_fraction, _mutator_field_real, 0.f,
		1.f),
	MUTATOR_FIELD(struct projectile_material_response_definition, potential_angle_lower_bound,
		_mutator_field_angle, 0.f, 180.f),
	MUTATOR_FIELD(struct projectile_material_response_definition, potential_angle_upper_bound,
		_mutator_field_angle, 0.f, 180.f),
	MUTATOR_REFERENCE_FIELD(struct projectile_material_response_definition, potential_effect, 'effe'),
	MUTATOR_REFERENCE_FIELD(struct projectile_material_response_definition, default_effect, 'effe'),
	MUTATOR_FIELDS_END
};

static struct mutator_tag_definition const mutator_projectile_material_response_definition =
	{ "material response", mutator_projectile_material_response_fields };

static struct mutator_tag_field const mutator_projectile_fields[] =
{
	MUTATOR_SUB_FIELD(struct projectile_definition, projectile, maximum_range, _mutator_field_real, 0.f, 10000.f),
	MUTATOR_SUB_FIELD(struct projectile_definition, projectile, initial_velocity, _mutator_field_speed, 0.f, 1000.f),
	MUTATOR_SUB_FIELD(struct projectile_definition, projectile, final_velocity, _mutator_field_speed, 0.f, 1000.f),
	MUTATOR_SUB_FIELD(struct projectile_definition, projectile, air_damage_range_lower_bound, _mutator_field_real,
		0.f, 10000.f),
	MUTATOR_SUB_FIELD(struct projectile_definition, projectile, air_damage_range_upper_bound, _mutator_field_real,
		0.f, 10000.f),
	MUTATOR_SUB_FIELD(struct projectile_definition, projectile, water_damage_range_lower_bound, _mutator_field_real,
		0.f, 10000.f),
	MUTATOR_SUB_FIELD(struct projectile_definition, projectile, water_damage_range_upper_bound, _mutator_field_real,
		0.f, 10000.f),
	MUTATOR_SUB_FIELD(struct projectile_definition, projectile, air_gravity_scale, _mutator_field_real, 0.f, 100.f),
	/* (its model is its object's: a projectile drawn as a plasma grenade) */
	MUTATOR_SUB_REFERENCE_FIELD(struct projectile_definition, object, model, 'mode'),
	MUTATOR_SUB_BLOCK_FIELD(struct projectile_definition, projectile, material_responses,
		struct projectile_material_response_definition, mutator_material_type_names,
		mutator_projectile_material_response_definition),
	MUTATOR_FIELDS_END
};

static struct mutator_tag_definition const mutator_projectile_definition =
	{ "projectile", mutator_projectile_fields };

/* a weapon HUD's crosshairs: hud_weapon.c's struct weapon_hud_crosshairs_element,
which no header declares, is 0x68 bytes, and two static asserts hold it to
that (hud_weapon.c, tag_schema_effects.c). The game reads them into arrays of
19, and a HUD has 1 screen effect (tag_schema_effects.c's maxima) */
enum
{
	MUTATOR_WEAPON_HUD_CROSSHAIRS_ELEMENT_SIZE = 0x68,
	MUTATOR_MAXIMUM_CROSSHAIRS_PER_WEAPON_HUD = 19,
	MUTATOR_MAXIMUM_SCREEN_EFFECTS_PER_WEAPON_HUD = 1,
};

static struct mutator_tag_field const mutator_weapon_hud_interface_fields[] =
{
	MUTATOR_FLAGS_FIELD("valid_crosshair_types", struct weapon_hud_interface_definition,
		valid_crosshair_types_flags, mutator_crosshair_type_names),
	MUTATOR_COPY_BLOCK_FIELD(struct weapon_hud_interface_definition, crosshairs,
		MUTATOR_WEAPON_HUD_CROSSHAIRS_ELEMENT_SIZE, MUTATOR_MAXIMUM_CROSSHAIRS_PER_WEAPON_HUD),
	MUTATOR_COPY_BLOCK_FIELD(struct weapon_hud_interface_definition, screen_effects,
		sizeof(struct hud_screen_effect_definition), MUTATOR_MAXIMUM_SCREEN_EFFECTS_PER_WEAPON_HUD),
	MUTATOR_FIELDS_END
};

static struct mutator_tag_definition const mutator_weapon_hud_interface_definition =
	{ "weapon HUD interface", mutator_weapon_hud_interface_fields };

static struct mutator_tag_field const mutator_damage_effect_fields[] =
{
	MUTATOR_SUB_FIELD(struct damage_effect_definition, damage, damage_minimum, _mutator_field_real, 0.f, 10000.f),
	MUTATOR_SUB_FIELD(struct damage_effect_definition, damage, damage_lower_bound, _mutator_field_real, 0.f,
		10000.f),
	MUTATOR_SUB_FIELD(struct damage_effect_definition, damage, damage_upper_bound, _mutator_field_real, 0.f,
		10000.f),
	MUTATOR_SUB_FIELD(struct damage_effect_definition, damage, active_camouflage_damage, _mutator_field_real, 0.f,
		1.f),
	MUTATOR_SUB_ARRAY_FIELD(struct damage_effect_definition, damage, material_modifiers,
		mutator_material_type_names, 0.f, 100.f),
	MUTATOR_FIELDS_END
};

static struct mutator_tag_definition const mutator_damage_effect_definition =
	{ "damage effect", mutator_damage_effect_fields };

/* a decal: decals.c's struct decal_definition, which no header declares (three
units keep their own copy, each held to its size). This one is held to the
same size and to where its map is, so that a layout out of step with the
engine's does not build at all rather than writing into the wrong place */
struct mutator_decal_shader
{
	/* (every shader's own header first, 0x28 bytes: flags and the rest
	start after it, whence pad2E and unused30's names) */
	struct shader shader;
	word flags;
	short type;
	short framebuffer_blend_function;
	word pad2E;
	long unused30[5];
	struct tag_reference map;
	long unused54[5];
};

struct mutator_decal_definition
{
	word flags;
	short type;
	short layer;
	word pad006;
	struct tag_reference next_decal_in_chain;
	real radius_lower_bound;
	real radius_upper_bound;
	long unused020[3];
	real intensity_lower_bound;
	real intensity_upper_bound;
	real_rgb_color color_lower_bound;
	real_rgb_color color_upper_bound;
	long unused04C[3];
	short animation_loop_frame_index;
	short animation_speed;
	long unused05C[7];
	real lifetime_lower_bound;
	real lifetime_upper_bound;
	real decay_time_lower_bound;
	real decay_time_upper_bound;
	long unused088[3];
	struct mutator_decal_shader shader;
	real runtime_maximum_sprite_extent;
	word runtime_incremental_counter;
	word pad102;
	long unused104[2];
};

/* (tag_schema_render.c's and decals.c's own checks of their copies) */
typedef char mutator_decal_definition_size_check[sizeof(struct mutator_decal_definition) == 0x10C ? 1 : -1];
typedef char mutator_decal_definition_map_check[
	offsetof(struct mutator_decal_definition, shader.map) == 0xD8 ? 1 : -1];
typedef char mutator_decal_definition_map_index_check[
	offsetof(struct mutator_decal_definition, shader.map.index) == 0xE4 ? 1 : -1];

static struct mutator_tag_field const mutator_decal_fields[] =
{
	MUTATOR_FLAGS_FIELD("flags", struct mutator_decal_definition, flags, mutator_decal_flag_names),
	MUTATOR_ENUM_FIELD(struct mutator_decal_definition, type, mutator_decal_type_names),
	/* (a decal's map and blend are its shader's, named here without that) */
	MUTATOR_SUB_REFERENCE_FIELD(struct mutator_decal_definition, shader, map, 'bitm'),
	MUTATOR_SUB_ENUM_FIELD(struct mutator_decal_definition, shader, framebuffer_blend_function,
		mutator_framebuffer_blend_function_names),
	MUTATOR_ARRAY_FIELD(struct mutator_decal_definition, color_lower_bound, mutator_rgb_color_names, 0.f, 1.f),
	MUTATOR_ARRAY_FIELD(struct mutator_decal_definition, color_upper_bound, mutator_rgb_color_names, 0.f, 1.f),
	MUTATOR_FIELDS_END
};

static struct mutator_tag_definition const mutator_decal_definition = { "decal", mutator_decal_fields };

/* the groups a mutator may edit, by the name a mutator.toml gives */
static struct mutator_tag_group const mutator_tag_groups[] =
{
	{ "weapon", 'weap', &mutator_weapon_definition },
	{ "projectile", 'proj', &mutator_projectile_definition },
	{ "weapon_hud_interface", 'wphi', &mutator_weapon_hud_interface_definition },
	{ "damage_effect", 'jpt!', &mutator_damage_effect_definition },
	{ "decal", 'deca', &mutator_decal_definition },
	{ NULL, 0, NULL },
};

/* ---------- globals */

static struct
{
	struct mutator_tag_undo undos[MAXIMUM_MUTATOR_TAG_UNDOS];
	long undo_count;
	long made;
	long passed_over;
	/* whether the map's tags have loaded since the edits were made, so that
	the undos name memory that is no longer the map's */
	boolean tags_loaded_since;
} mutator_tags;

/* ---------- private code */

static struct mutator_tag_group const *mutator_tag_group_find(char const *name)
{
	long index;

	for (index = 0; mutator_tag_groups[index].name; index++)
		if (!strcmp(mutator_tag_groups[index].name, name))
			return &mutator_tag_groups[index];
	return NULL;
}

static struct mutator_tag_field const *mutator_tag_field_find(struct mutator_tag_definition const *definition,
	char const *name, long length)
{
	long index;

	for (index = 0; definition->fields[index].name; index++)
		if (!strncmp(definition->fields[index].name, name, (size_t)length) &&
			!definition->fields[index].name[length])
			return &definition->fields[index];
	return NULL;
}

/* one of a block's elements' names, or its index */
static long mutator_tag_element_find(struct mutator_tag_field const *field, char const *name, long length)
{
	long index;

	if (length > 0 && name[0] >= '0' && name[0] <= '9')
	{
		long value = 0;

		for (index = 0; index < length; index++)
		{
			if (name[index] < '0' || name[index] > '9')
				return NONE;
			value = value * 10 + (name[index] - '0');
		}
		return value;
	}
	for (index = 0; index < field->name_count; index++)
		if (field->names[index] && !strncmp(field->names[index], name, (size_t)length) &&
			!field->names[index][length])
			return index;
	return NONE;
}

/* one of an enum's or flags' names */
static long mutator_tag_name_find(struct mutator_tag_field const *field, char const *name, long length)
{
	long index;

	for (index = 0; index < field->name_count; index++)
		if (field->names[index] && !strncmp(field->names[index], name, (size_t)length) &&
			!field->names[index][length])
			return index;
	return NONE;
}

static void mutator_tags_pass_over(char const *group, char const *tag, char const *path, char const *reason)
{
	mutator_tags.passed_over++;
	error(_error_log, "mutators: the edit of %s %s's %s passed over: %s", group, tag, path, reason);
}

/* an edit's old bytes kept, so that the next game can put them back */
static boolean mutator_tags_undo_keep(void *address, long size)
{
	struct mutator_tag_undo *undo;

	if (mutator_tags.undo_count == MAXIMUM_MUTATOR_TAG_UNDOS || size > MUTATOR_TAG_UNDO_BYTES)
		return FALSE;
	undo = &mutator_tags.undos[mutator_tags.undo_count++];
	undo->address = address;
	undo->size = size;
	csmemcpy(undo->bytes, address, (size_t)size);
	return TRUE;
}

/* the element of a block a path names, walked to from a tag's root: the
structure it is in, and the field in it. With `want_block`, a path that ends
at a block is what is wanted (a copy names the block itself), and the field
returned is that block's */
static boolean mutator_tags_walk(struct mutator_tag_definition const *definition, void *base, char const *path,
	void **element, struct mutator_tag_field const **found, boolean want_block)
{
	while (*path)
	{
		struct mutator_tag_field const *field;
		char const *dot = strchr(path, '.');
		long length = dot ? (long)(dot - path) : (long)strlen(path);

		field = mutator_tag_field_find(definition, path, length);
		if (!field)
			return FALSE;
		/* an array: the next part of the path is one of its elements, by index
		or name, and it ends the path. The base handed back is moved on by the
		element, so that the caller's base + offset is the element's address */
		if (field->type == _mutator_field_array)
		{
			long index;

			if (!dot || want_block)
				return FALSE;
			path = dot + 1;
			if (strchr(path, '.'))
				return FALSE;
			index = mutator_tag_element_find(field, path, (long)strlen(path));
			/* bounded by the names, which are the enum's, not by the array's
			length, which leaves room past them */
			if (index == NONE || index >= field->name_count)
				return FALSE;
			*element = (byte *)base + index * field->size;
			*found = field;
			return TRUE;
		}
		if (field->type != _mutator_field_block)
		{
			/* a field: it must end the path */
			if (dot || want_block)
				return FALSE;
			*element = base;
			*found = field;
			return TRUE;
		}
		/* a block: with want_block it may end the path */
		if (!dot)
		{
			if (!want_block)
				return FALSE;
			*element = base;
			*found = field;
			return TRUE;
		}
		/* else the next part of the path is one of its elements */
		{
			struct tag_block const *block = (struct tag_block const *)((byte *)base + field->offset);
			long index;

			path = dot + 1;
			dot = strchr(path, '.');
			length = dot ? (long)(dot - path) : (long)strlen(path);
			index = mutator_tag_element_find(field, path, length);
			if (index == NONE || index >= block->count)
				return FALSE;
			if (!dot)
				return FALSE;
			/* through tag_block_get_element_with_size, so that the element is
			reached by XBOX_POINTER in the 64-bit builds rather than by a host
			pointer read out of the tag (risk 1) */
			base = (byte *)tag_block_get_element_with_size(block, index, field->size);
			if (!base)
				return FALSE;
			definition = field->definition;
			path = dot + 1;
		}
	}
	return FALSE;
}

/* a number put in a field, in the units the tag keeps it in */
static boolean mutator_tags_number_set(struct mutator_tag_field const *field, void *element, float number)
{
	void *address = (byte *)element + field->offset;

	if (number < field->minimum || number > field->maximum)
		return FALSE;
	switch (field->type)
	{
		case _mutator_field_short:
			if (field->size != sizeof(short) || !mutator_tags_undo_keep(address, field->size))
				return FALSE;
			*(short *)address = (short)number;
			return TRUE;
		case _mutator_field_real:
		case _mutator_field_array:
			if (field->size != sizeof(real) || !mutator_tags_undo_keep(address, field->size))
				return FALSE;
			*(real *)address = (real)number;
			return TRUE;
		case _mutator_field_angle:
			if (field->size != sizeof(real) || !mutator_tags_undo_keep(address, field->size))
				return FALSE;
			/* degrees in a mutator, radians in the tag */
			*(real *)address = (real)(number * 0.0174532925199433);
			return TRUE;
		case _mutator_field_speed:
			if (field->size != sizeof(real) || !mutator_tags_undo_keep(address, field->size))
				return FALSE;
			/* world units a second in a mutator, a tick in the tag */
			*(real *)address = (real)(number / 30.);
			return TRUE;
		default:
			return FALSE;
	}
}

/* a name put in a field: one of an enum's values, some of flags' bits, or a
tag of the field's group.

A reference gets its index alone. GulchCE also writes the name pointer, which
is safe where a tag's pointers are host pointers but not here: in the 64-bit
builds tag_reference's name is an XPTR, a 32-bit Xbox address, and a host
pointer written there is the trap risk 1 describes. The game loads a
reference by its index, and the name is the authored one, so leaving it is
both safe and truthful about what the map says. */
static boolean mutator_tags_name_set(struct mutator_tag_field const *field, void *element, char const *text)
{
	void *address = (byte *)element + field->offset;

	switch (field->type)
	{
		case _mutator_field_enum:
		{
			long value = mutator_tag_name_find(field, text, (long)strlen(text));

			if (value == NONE || field->size != sizeof(short) ||
				!mutator_tags_undo_keep(address, field->size))
				return FALSE;
			*(short *)address = (short)value;
			return TRUE;
		}
		case _mutator_field_flags:
		{
			unsigned long bits = 0;
			char const *one = text;

			while (*one)
			{
				char const *comma = strchr(one, ',');
				long length = comma ? (long)(comma - one) : (long)strlen(one);

				if (length)
				{
					long value = mutator_tag_name_find(field, one, length);

					if (value == NONE || value >= 32)
						return FALSE;
					bits |= 1UL << value;
				}
				one = comma ? comma + 1 : one + length;
			}
			if (!mutator_tags_undo_keep(address, field->size))
				return FALSE;
			if (field->size == sizeof(unsigned long))
				*(unsigned long *)address = bits;
			else if (field->size == sizeof(word))
			{
				if (bits > 0xFFFF)
					return FALSE;
				*(word *)address = (word)bits;
			}
			else
				return FALSE;
			return TRUE;
		}
		case _mutator_field_reference:
		{
			struct tag_reference *reference = (struct tag_reference *)address;
			long index = text[0] ? tag_loaded(field->group_tag, text) : NONE;

			if (text[0] && index == NONE)
				return FALSE;
			if (!mutator_tags_undo_keep(&reference->index, (long)sizeof(reference->index)))
				return FALSE;
			reference->index = index;
			return TRUE;
		}
		default:
			return FALSE;
	}
}

/* a copy: the elements of the block at `path` in the tag the edit's text
names, in place of the block's own or after them.

This is the one edit that makes new tag data rather than changing a value, so
it is the one that needs room inside the Xbox window: the elements are copied
into mutator_tag_memory's and the block's address is set to XBOX_ADDRESS of
them. A host pointer written there would be unreadable to xbox_pointer in the
64-bit builds, which is risk 1. */
static boolean mutator_tags_copy_set(struct mutator_tag_group const *group_entry, char const *path,
	struct mutator_tag_field const *field, void *element, char const *from, int append,
	unsigned char const *elements, long element_count)
{
	struct tag_block *destination = (struct tag_block *)((byte *)element + field->offset);
	struct tag_block const *source;
	void *source_element;
	struct mutator_tag_field const *source_field = NULL;
	long source_tag = from[0] ? tag_loaded(group_entry->group_tag, from) : NONE;
	long kept = append ? destination->count : 0;
	long copied;
	long count;
	byte *room;
	long index;

	if (source_tag == NONE)
		return FALSE;
	/* the same block, by the same path, in the tag it is copied from */
	if (!mutator_tags_walk(group_entry->definition, tag_get(group_entry->group_tag, source_tag), path,
		&source_element, &source_field, TRUE) || source_field != field)
		return FALSE;
	source = (struct tag_block const *)((byte *)source_element + field->offset);
	/* the elements it names, or all of them */
	copied = element_count ? element_count : source->count;
	count = kept + copied;
	/* a block may be copied into only where the most elements it may hold is
	known (maximum): the game keeps some in arrays of a fixed length (a weapon
	HUD's crosshairs in 19, its screen effects in 1), and more than that would
	write past the end of one. A block with none set is not copied at all */
	if (field->maximum < 1.f || count <= 0 || count > (long)field->maximum)
		return FALSE;
	/* every element it names is checked before any room is taken */
	for (index = 0; index < element_count; index++)
	{
		short one = (short)((unsigned short)elements[index * 2] | ((unsigned short)elements[index * 2 + 1] << 8));

		if (one < 0 || one >= source->count)
			return FALSE;
	}
	room = (byte *)mutator_tag_memory_allocate((unsigned long)count * (unsigned long)field->size, 4);
	if (!room)
		return FALSE;
	/* the block's own elements first where they are kept, then the copied */
	for (index = 0; index < kept; index++)
	{
		void const *one = tag_block_get_element_with_size(destination, index, field->size);

		if (!one)
			return FALSE;
		csmemcpy(room + (long)index * field->size, one, (size_t)field->size);
	}
	for (index = 0; index < copied; index++)
	{
		long from_index = element_count ?
			(short)((unsigned short)elements[index * 2] | ((unsigned short)elements[index * 2 + 1] << 8)) : index;
		void const *one = tag_block_get_element_with_size(source, from_index, field->size);

		if (!one)
			return FALSE;
		csmemcpy(room + (long)(kept + index) * field->size, one, (size_t)field->size);
	}
	/* the count and the address together, so that one is never put back
	without the other */
	if (!mutator_tags_undo_keep(destination, (long)sizeof(*destination)))
		return FALSE;
	destination->address = XBOX_ADDRESS(room);
	destination->count = count;
	return TRUE;
}

/* a pose: its group is an object group's name, its tag one tag of it or none
for all of them, its path a node's name, its number the node's scale and its
elements none or its offset, in thousandths of a world unit. It is not an
edit of the tags at all — object_pose.c keeps it and scales the nodes as they
are made — but it comes as one so that it is checked, kept and (in phase 4)
sent as the rest are */
static boolean mutator_tags_pose_set(char const *group, char const *tag, char const *node, real scale,
	unsigned char const *elements, long element_count, char *reason, unsigned long reason_size)
{
	long group_tag = object_pose_group_tag(group);
	real_vector3d offset;

	if (group_tag == NONE)
	{
		if (reason && reason_size)
			snprintf(reason, (size_t)reason_size, "a pose names the objects %s, which this build does not pose",
				group);
		return FALSE;
	}
	if (element_count && element_count != 3)
	{
		if (reason && reason_size)
			snprintf(reason, (size_t)reason_size, "a pose's offset is not three numbers");
		return FALSE;
	}
	if (element_count)
	{
		/* thousandths of a world unit, little-endian and signed */
		short parts[3];
		long index;

		for (index = 0; index < 3; index++)
			parts[index] = (short)((unsigned short)elements[index * 2] |
				((unsigned short)elements[index * 2 + 1] << 8));
		offset.i = (real)parts[0] / 1000.f;
		offset.j = (real)parts[1] / 1000.f;
		offset.k = (real)parts[2] / 1000.f;
	}
	else
		offset.i = offset.j = offset.k = 0.f;
	return object_pose_add(group_tag, tag, node, scale, element_count ? &offset : NULL, reason, reason_size);
}

/* an edit made in one tag: its path walked from `definition` at `base`, where an
element named "all" makes the rest of the path in each element of its block
(material_responses.all.default_effect). How many fields were set. Numbers and
names only: a copy names a block and is made by mutator_tags_copy_set */
static long mutator_tags_make_fields(struct mutator_tag_definition const *definition, void *base,
	char const *path, int kind, float number, char const *text)
{
	char const *dot = strchr(path, '.');
	long length = dot ? (long)(dot - path) : (long)strlen(path);
	struct mutator_tag_field const *field = mutator_tag_field_find(definition, path, length);

	if (!field)
		return 0;
	if (field->type == _mutator_field_block)
	{
		struct tag_block const *block = (struct tag_block const *)((byte *)base + field->offset);
		char const *element = dot ? dot + 1 : NULL;
		char const *rest = element ? strchr(element, '.') : NULL;
		long element_length;
		long index;

		if (!element || !rest)
			return 0;
		element_length = (long)(rest - element);
		if (element_length == 3 && !strncmp(element, "all", 3))
		{
			long made = 0;

			for (index = 0; index < block->count; index++)
			{
				void *one = tag_block_get_element_with_size(block, index, field->size);

				if (one)
					made += mutator_tags_make_fields(field->definition, one, rest + 1, kind, number, text);
			}
			return made;
		}
		index = mutator_tag_element_find(field, element, element_length);
		if (index == NONE || index >= block->count)
			return 0;
		/* through tag_block_get_element_with_size, so that the element is
		reached by XBOX_POINTER in the 64-bit builds (risk 1) */
		base = tag_block_get_element_with_size(block, index, field->size);
		return base ? mutator_tags_make_fields(field->definition, base, rest + 1, kind, number, text) : 0;
	}
	if (field->type == _mutator_field_array)
	{
		long index;

		if (!dot || strchr(dot + 1, '.') || kind != _mutator_tag_edit_number)
			return 0;
		index = mutator_tag_element_find(field, dot + 1, (long)strlen(dot + 1));
		if (index == NONE || index >= field->name_count)
			return 0;
		/* (the element's address is the base moved on by it, plus the offset) */
		return mutator_tags_number_set(field, (byte *)base + index * field->size, number) ? 1 : 0;
	}
	if (dot)
		return 0;
	if (kind == _mutator_tag_edit_number)
		return mutator_tags_number_set(field, base, number) ? 1 : 0;
	return mutator_tags_name_set(field, base, text) ? 1 : 0;
}

/* whether a weapon's trigger fires the projectile (a where of "fired"). The
triggers go through tag_block_get_element_with_size: GulchCE indexed the
block's address as a host pointer, which in the 64-bit builds is an Xbox
address and points nowhere (risk 1) */
static boolean mutator_tags_fired(long projectile_index)
{
	struct tag_iterator iterator;
	long weapon_index;

	tag_iterator_new(&iterator, 'weap');
	while ((weapon_index = tag_iterator_next(&iterator)) != NONE)
	{
		struct weapon_definition const *weapon = (struct weapon_definition const *)tag_get('weap', weapon_index);
		long trigger;

		if (!weapon)
			continue;
		for (trigger = 0; trigger < weapon->weapon.triggers.count; trigger++)
		{
			struct weapon_trigger_definition const *one = (struct weapon_trigger_definition const *)
				tag_block_get_element_with_size(&weapon->weapon.triggers, trigger,
					sizeof(struct weapon_trigger_definition));

			if (one && one->projectile.index == projectile_index)
				return TRUE;
		}
	}
	return FALSE;
}

/* a tag "*?<field>=<names>": the enum field it filters by, and the names; NULL
(and every tag is taken) for "*" or "*?fired" */
static struct mutator_tag_field const *mutator_tags_where_field(struct mutator_tag_definition const *definition,
	char const *tag, char const **names)
{
	char const *equals;

	*names = NULL;
	if (strncmp(tag, "*?", 2) || !strcmp(tag, "*?fired"))
		return NULL;
	equals = strchr(tag + 2, '=');
	if (!equals)
		return NULL;
	*names = equals + 1;
	return mutator_tag_field_find(definition, tag + 2, (long)(equals - (tag + 2)));
}

/* whether an enum value is one of a where's names, separated by commas */
static boolean mutator_tags_where_takes(struct mutator_tag_field const *field, char const *names, short value)
{
	char const *one = names;

	if (value < 0 || value >= field->name_count)
		return FALSE;
	while (*one)
	{
		char const *comma = strchr(one, ',');
		long length = comma ? (long)(comma - one) : (long)strlen(one);

		if (length && mutator_tag_name_find(field, one, length) == value)
			return TRUE;
		one = comma ? comma + 1 : one + length;
	}
	return FALSE;
}

/* ---------- prototypes/PORT_MUTATORS.C (port_mutators.h's) */

long port_mutators_tag_edits(unsigned char *edits, long maximum);
long port_mutators_scan(void);
unsigned long port_mutators_scans(void);
int port_mutators_format(void);

/* ---------- prototypes/DELTA_PEER_GAME.C (port/linux/src/delta_peer.h's) */

#ifdef HALO_GAME_BROWSER
/* (network games carry the host's mutators: docs/delta/peer.md, Mutators) */
#define MUTATORS_NETWORK
void delta_peer_game_set_host_mutators(unsigned char const *bytes, int size, int format);
int delta_peer_game_host_mutators(unsigned char const **bytes, int *size, int *format);
#endif

/* ---------- prototypes/CACHE_FILES.C */

void *cache_files_tag_cache(unsigned long *size);
unsigned long cache_files_tag_data_size(void);
#ifndef HALO_CONSOLE_NO_FORGE
void *cache_files_tag_room(unsigned long *size);
extern unsigned long cache_files_reserved_after_tags;
#endif

/* (an Xbox map's) the tag room's bytes this game's mutators reserved: the
reserved count before they took theirs and after, and where in the room
mutator_tag_memory's base is. Given back when nothing took more since, as
shadowrun_layouts.c gives back its own */
enum
{
	/* a structure BSP's load fills from the tags' own end plus the reserved
	bytes, and the room begins at that end rounded up to 16: the reservation
	covers those 16 too */
	MUTATOR_TAGS_ROOM_SLACK = 16,
};

static struct
{
	boolean reserving;
	unsigned long reserved_from;
	unsigned long reserved_to;
	unsigned long base_in_room;
} mutator_tags_room;

/* ---------- public code */

void mutator_tags_loaded(void)
{
	mutator_tags.undo_count = 0;
	mutator_tags.tags_loaded_since = TRUE;
	/* (a map's tags going let go of every byte reserved past them:
	forge_ai_tags.c) */
	csmemset(&mutator_tags_room, 0, sizeof(mutator_tags_room));
	object_pose_clear();
	object_death_clear();
	explosion_decal_clear();
	/* the mutators found the first time any map's tags load, which is the
	main menu's (ui.map) as the game starts: so the stock mutators are written
	into stock_mutators for a player to find before a game is ever played, as
	the mods are found when a map's tags load (mods.c) */
	if (!port_mutators_scans())
		port_mutators_scan();
}

void mutator_tags_unloaded(void)
{
	mutator_tags.undo_count = 0;
	mutator_tags.tags_loaded_since = TRUE;
	csmemset(&mutator_tags_room, 0, sizeof(mutator_tags_room));
	object_pose_clear();
	object_death_clear();
	explosion_decal_clear();
}

void mutator_tags_undo(void)
{
	long index;

	if (mutator_tags.tags_loaded_since)
	{
		/* the map's tags are not the ones the edits were made in */
		mutator_tags.undo_count = 0;
		return;
	}
	for (index = mutator_tags.undo_count - 1; index >= 0; index--)
		csmemcpy(mutator_tags.undos[index].address, mutator_tags.undos[index].bytes,
			(size_t)mutator_tags.undos[index].size);
	mutator_tags.undo_count = 0;
}

long mutator_tags_made(void)
{
	return mutator_tags.made;
}

long mutator_tags_passed_over(void)
{
	return mutator_tags.passed_over;
}

int mutators_tag_edit_check(byte const *edit, long size, char *reason, unsigned long reason_size)
{
	struct mutator_tag_group const *group_entry;
	struct mutator_tag_field const *field = NULL;
	struct mutator_tag_definition const *definition;
	int kind = 0;
	long elements = 0;
	char const *group = NULL, *tag = NULL, *path = NULL, *text = NULL;
	float number = 0.f;
	char const *part;

	if (reason && reason_size)
		reason[0] = 0;
	if (!mutators_tag_edit_read(edit, size, &kind, &group, &tag, &path, &text, &number, &elements))
	{
		if (reason && reason_size)
			snprintf(reason, (size_t)reason_size, "one of its tag edits is not an edit this build reads");
		return 0;
	}
	if (kind < 0 || kind >= NUMBER_OF_MUTATOR_TAG_EDIT_KINDS)
	{
		if (reason && reason_size)
			snprintf(reason, (size_t)reason_size, "one of its tag edits is of a kind this build does not know");
		return 0;
	}
	/* a death names an object group, an effect or none, and its body; an
	explosion names a decal */
	if (kind == _mutator_tag_edit_death)
	{
		if (object_pose_group_tag(group) == NONE)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "a death names the objects %s, which no unit is", group);
			return 0;
		}
		if (!text || (strcmp(text, "vanish") && strcmp(text, "stays")))
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "a death's body vanishes or stays");
			return 0;
		}
		return 1;
	}
	if (kind == _mutator_tag_edit_explosion)
	{
		if (!tag || !tag[0])
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "an explosion names the decal it leaves");
			return 0;
		}
		return 1;
	}
	/* a pose names an object group and a node, not a field of a tag */
	if (kind == _mutator_tag_edit_pose)
	{
		if (object_pose_group_tag(group) == NONE)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size,
					"a pose names the objects %s, which this build does not pose", group);
			return 0;
		}
		if (number < OBJECT_POSE_MINIMUM_SCALE || number > OBJECT_POSE_MAXIMUM_SCALE)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size,
					"a pose's scale is outside the %g to %g this build takes",
					(double)OBJECT_POSE_MINIMUM_SCALE, (double)OBJECT_POSE_MAXIMUM_SCALE);
			return 0;
		}
		if (elements && elements != 3)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "a pose's offset is not three numbers");
			return 0;
		}
		if (!path || !path[0])
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "a pose names no node");
			return 0;
		}
		return 1;
	}
	group_entry = mutator_tag_group_find(group);
	if (!group_entry)
	{
		if (reason && reason_size)
			snprintf(reason, (size_t)reason_size, "it edits the group %s, which this build does not edit", group);
		return 0;
	}
	/* every tag of the group ("*"), or those a where takes: a where's field
	must be one of the group's enums and its names that enum's, so that a
	mistyped one is refused rather than taking no tag at all; and fired is of
	projectiles alone */
	if (tag && tag[0] == '*' && tag[1])
	{
		char const *names = NULL;
		struct mutator_tag_field const *where;

		if (strncmp(tag, "*?", 2))
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "every tag of a group is \"*\", or \"*?\" and a where");
			return 0;
		}
		if (!strcmp(tag, "*?fired"))
		{
			if (group_entry->group_tag != 'proj')
			{
				if (reason && reason_size)
					snprintf(reason, (size_t)reason_size, "a where of fired is of projectiles");
				return 0;
			}
		}
		else
		{
			char const *one;

			where = mutator_tags_where_field(group_entry->definition, tag, &names);
			if (!where || where->type != _mutator_field_enum || !names || !names[0])
			{
				if (reason && reason_size)
					snprintf(reason, (size_t)reason_size, "a where names one of %s's enums and some of its values",
						group);
				return 0;
			}
			for (one = names; *one;)
			{
				char const *comma = strchr(one, ',');
				long length = comma ? (long)(comma - one) : (long)strlen(one);

				if (!length || mutator_tag_name_find(where, one, length) == NONE)
				{
					if (reason && reason_size)
						snprintf(reason, (size_t)reason_size, "a where takes a value its field does not have");
					return 0;
				}
				one = comma ? comma + 1 : one + length;
			}
		}
	}
	/* the path's fields, without a tag to walk: each part must be a field or
	an element of the one before it */
	definition = group_entry->definition;
	part = path;
	while (*part)
	{
		char const *dot = strchr(part, '.');
		long length = dot ? (long)(dot - part) : (long)strlen(part);

		field = mutator_tag_field_find(definition, part, length);
		if (!field)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it sets %s's %s, which this build does not set",
					group, path);
			return 0;
		}
		/* an array: one of its elements, by index or name, ends the path */
		if (field->type == _mutator_field_array)
		{
			long index;

			if (!dot || strchr(dot + 1, '.'))
			{
				if (reason && reason_size)
					snprintf(reason, (size_t)reason_size, "it sets %s's %s, which names no one element of an array",
						group, path);
				return 0;
			}
			index = mutator_tag_element_find(field, dot + 1, (long)strlen(dot + 1));
			if (index == NONE || index >= field->name_count)
			{
				if (reason && reason_size)
					snprintf(reason, (size_t)reason_size, "it sets an element of %s's %s that this build does not know",
						group, path);
				return 0;
			}
			break;
		}
		if (field->type != _mutator_field_block)
			break;
		if (!dot)
		{
			/* a copy names the block itself; anything else must go on to one
			of its elements' fields */
			if (kind == _mutator_tag_edit_copy)
				break;
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it sets %s's %s, which is a block, not a value",
					group, path);
			return 0;
		}
		part = dot + 1;
		dot = strchr(part, '.');
		if (!dot)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it names an element of %s's %s and no field in it",
					group, path);
			return 0;
		}
		/* an element by index or name, or "all" of them */
		if (!((dot - part) == 3 && !strncmp(part, "all", 3)) &&
			mutator_tag_element_find(field, part, (long)(dot - part)) == NONE)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it names an element of %s's %s that this build does not know",
					group, path);
			return 0;
		}
		definition = field->definition;
		part = dot + 1;
	}
	if (!field)
	{
		if (reason && reason_size)
			snprintf(reason, (size_t)reason_size, "one of its tag edits names no field");
		return 0;
	}
	/* the value against the field's kind */
	if (kind == _mutator_tag_edit_number)
	{
		if (field->type == _mutator_field_enum || field->type == _mutator_field_flags ||
			field->type == _mutator_field_reference)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it sets %s's %s to a number, and it takes a name",
					group, path);
			return 0;
		}
		if (number < field->minimum || number > field->maximum)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it sets %s's %s to %g, outside the %g to %g this build takes",
					group, path, (double)number, (double)field->minimum, (double)field->maximum);
			return 0;
		}
	}
	else if (kind == _mutator_tag_edit_text)
	{
		if (field->type == _mutator_field_enum)
		{
			if (mutator_tag_name_find(field, text, (long)strlen(text)) == NONE)
			{
				if (reason && reason_size)
					snprintf(reason, (size_t)reason_size, "it sets %s's %s to %s, which is not one of its names",
						group, path, text);
				return 0;
			}
		}
		else if (field->type == _mutator_field_flags)
		{
			char const *one = text;

			while (*one)
			{
				char const *comma = strchr(one, ',');
				long length = comma ? (long)(comma - one) : (long)strlen(one);

				if (length && mutator_tag_name_find(field, one, length) == NONE)
				{
					if (reason && reason_size)
						snprintf(reason, (size_t)reason_size,
							"it sets one of %s's %s that is not one of its names", group, path);
					return 0;
				}
				one = comma ? comma + 1 : one + length;
			}
		}
		else if (field->type != _mutator_field_reference)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it sets %s's %s to a name, and it takes a number",
					group, path);
			return 0;
		}
	}
	else if (kind == _mutator_tag_edit_copy)
	{
		if (field->type != _mutator_field_block)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it copies %s's %s, which is not a block", group, path);
			return 0;
		}
		/* only a block whose most elements is known may be copied into */
		if (field->maximum < 1.f)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it copies %s's %s, which this build does not copy",
					group, path);
			return 0;
		}
		if (elements > (long)field->maximum)
		{
			if (reason && reason_size)
				snprintf(reason, (size_t)reason_size, "it copies more of %s's %s than the game holds",
					group, path);
			return 0;
		}
	}
	return 1;
}

boolean mutator_tags_play(byte const *edits, long size)
{
	long at = 0;

	/* every edit checked before any is made, so that a bad one leaves the
	map's tags as they were. Each edit's size comes from
	mutators_tag_edit_parts, which takes a buffer with more edits after this
	one; mutators_tag_edit_read and the check take exactly one edit, so they
	are handed exactly that. (Handing them the rest of the buffer made every
	mutator of more than one edit fail its first read and play nothing) */
	while (at < size)
	{
		long edit_size = 0;

		if (!mutators_tag_edit_parts(edits + at, size - at, NULL, NULL, &edit_size) || edit_size <= 0)
			return FALSE;
		if (!mutators_tag_edit_check(edits + at, edit_size, NULL, 0))
			return FALSE;
		at += edit_size;
	}
	mutator_tags_undo();
	mutator_tags.made = 0;
	mutator_tags.passed_over = 0;
	mutator_tags.tags_loaded_since = FALSE;
	at = 0;
	while (at < size)
	{
		struct mutator_tag_group const *group_entry;
		struct mutator_tag_field const *field = NULL;
		void *element = NULL;
		long tag_index;
		long edit_size = 0;
		int kind = 0;
		int append = 0;
		long element_count = 0;
		unsigned char const *elements = NULL;
		char const *group = NULL, *tag = NULL, *path = NULL, *text = NULL;
		float number = 0.f;

		/* (all checked above, so neither can fail here) */
		mutators_tag_edit_parts(edits + at, size - at, &append, &elements, &edit_size);
		mutators_tag_edit_read(edits + at, edit_size, &kind, &group, &tag, &path, &text, &number, &element_count);
		at += edit_size;
		group_entry = mutator_tag_group_find(group);
		/* a pose is not an edit of a tag: object_pose.c keeps it, and the
		group it names is an object group's, not one of the groups above */
		if (kind == _mutator_tag_edit_pose)
		{
			char why[160];

			why[0] = 0;
			if (!mutator_tags_pose_set(group, tag, path, number, elements, element_count, why, sizeof(why)))
			{
				mutator_tags_pass_over(group, tag, path, why[0] ? why : "the pose could not be made");
				continue;
			}
			mutator_tags.made++;
			continue;
		}
		/* a death: its units' group, its effect (or none), its body */
		if (kind == _mutator_tag_edit_death)
		{
			char why[160];
			long effect_index = tag[0] ? tag_loaded('effe', tag) : NONE;

			why[0] = 0;
			if (tag[0] && effect_index == NONE)
			{
				mutator_tags_pass_over(group, tag, path, "the map has no such effect");
				continue;
			}
			if (!object_death_add(object_pose_group_tag(group), effect_index, !strcmp(text, "vanish"), why,
				sizeof(why)))
			{
				mutator_tags_pass_over(group, tag, path, why[0] ? why : "the death could not be made");
				continue;
			}
			mutator_tags.made++;
			continue;
		}
		/* an explosion's decal, drawn at its own larger radius scaled to each
		blast's */
		if (kind == _mutator_tag_edit_explosion)
		{
			long decal_index = tag_loaded('deca', tag);
			struct mutator_decal_definition const *decal;

			if (decal_index == NONE)
			{
				mutator_tags_pass_over(group, tag, path, "the map has no such decal");
				continue;
			}
			decal = (struct mutator_decal_definition const *)tag_get('deca', decal_index);
			if (!decal)
				continue;
			explosion_decal_add(decal_index, decal->radius_lower_bound > decal->radius_upper_bound ?
				decal->radius_lower_bound : decal->radius_upper_bound);
			mutator_tags.made++;
			continue;
		}
		if (!group_entry)
			continue;
		/* every tag of the group (tag = '*'), or those a where takes: each that
		has what it sets is made, one without it passed by. Numbers and names
		only, which is all a where is for */
		if ((kind == _mutator_tag_edit_number || kind == _mutator_tag_edit_text) && tag[0] == '*')
		{
			char const *names = NULL;
			struct mutator_tag_field const *where = mutator_tags_where_field(group_entry->definition, tag, &names);
			boolean fired = !strcmp(tag, "*?fired");
			struct tag_iterator iterator;
			long tags_made = 0;

			tag_iterator_new(&iterator, group_entry->group_tag);
			while ((tag_index = tag_iterator_next(&iterator)) != NONE)
			{
				void *root = tag_get(group_entry->group_tag, tag_index);

				if (!root)
					continue;
				if (fired && !mutator_tags_fired(tag_index))
					continue;
				if (where && !mutator_tags_where_takes(where, names, *(short const *)((byte const *)root +
					where->offset)))
					continue;
				if (mutator_tags_make_fields(group_entry->definition, root, path, kind, number, text))
					tags_made++;
			}
			if (!tags_made)
			{
				mutator_tags_pass_over(group, tag, path, "no tag of the group in the map has it");
				continue;
			}
			mutator_tags.made++;
			continue;
		}
		tag_index = tag_loaded(group_entry->group_tag, tag);
		if (tag_index == NONE)
		{
			mutator_tags_pass_over(group, tag, path, "the map has no such tag");
			continue;
		}
		/* a number or a name: made by the same walk as every tag's, so an element
		named "all" works in one tag as in every one */
		if (kind == _mutator_tag_edit_number || kind == _mutator_tag_edit_text)
		{
			if (!mutator_tags_make_fields(group_entry->definition, tag_get(group_entry->group_tag, tag_index), path,
				kind, number, text))
			{
				mutator_tags_pass_over(group, tag, path, kind == _mutator_tag_edit_number ?
					"the map's tag has no such field or element, or the value could not be put in it" :
					"the map's tag has no such field or element, or the name is not one of its or a tag the map has");
				continue;
			}
			mutator_tags.made++;
			continue;
		}
		if (!mutator_tags_walk(group_entry->definition, tag_get(group_entry->group_tag, tag_index), path, &element,
			&field, TRUE))
		{
			mutator_tags_pass_over(group, tag, path, "the map's tag has no such block");
			continue;
		}
		if (kind == _mutator_tag_edit_copy)
		{
			if (!mutator_tags_copy_set(group_entry, path, field, element, text, append, elements, element_count))
			{
				mutator_tags_pass_over(group, tag, path,
					"the tag it copies from is not in the map, an element it names is not there, the block "
					"would hold more than the game's, or there was no room past the map's tags");
				continue;
			}
		}
		else
		{
			mutator_tags_pass_over(group, tag, path, "this build does not make it yet");
			continue;
		}
		mutator_tags.made++;
	}
	return TRUE;
}

/* the last game's reserved bytes, given back */
static void mutator_tags_memory_give_back(void)
{
#ifndef HALO_CONSOLE_NO_FORGE
	if (mutator_tags_room.reserved_to && cache_files_reserved_after_tags == mutator_tags_room.reserved_to)
		cache_files_reserved_after_tags = mutator_tags_room.reserved_from;
#endif
	csmemset(&mutator_tags_room, 0, sizeof(mutator_tags_room));
}

/* the room a mutator's added tags come from: past the map's own tags and
short of its structure BSPs, inside the Xbox window, which everything an
Xbox address names must be (risk 1); malloc's memory is not.

An Xbox map's is the tag room cache_files.c keeps (cache_files_tag_room),
past what Forge's AI tags and Shadowrun's layouts reserved there, and what
is used of it is reserved in turn (mutator_tags_memory_keep). A structure
BSP's load fills the tag cache past the reserved bytes with 0xCD and reads
the BSP over them, and a campaign map loads its BSPs as it plays: the copies
made at the free end of the tag cache were written over at the first BSP
switch, and a weapon HUD's copied screen effect, become 0xCD, had a mask
shown only when zoomed whose tag index, 0xCDCDCDCD, crashed the game at the
first zoom (an accurized MA5B on The Pillar of Autumn). A Custom Edition or
MCC map, which has no tag room, takes the free end of its tag cache, short
of any BSP loaded in it */
static void mutator_tags_memory_open(void)
{
	unsigned long cache_size = 0;
	byte *cache = (byte *)cache_files_tag_cache(&cache_size);
	unsigned long used = cache_files_tag_data_size();
	unsigned long end = cache_size;
	struct scenario *scenario;

	mutator_tags_memory_give_back();
#ifndef HALO_CONSOLE_NO_FORGE
	{
		unsigned long room_size = 0;
		byte *room = (byte *)cache_files_tag_room(&room_size);

		if (room && cache)
		{
			/* 64-byte aligned in the tag cache, as below */
			unsigned long room_at = (unsigned long)(room - cache);
			unsigned long at = (room_at + cache_files_reserved_after_tags + 63) & ~63UL;

			if (at + MUTATOR_TAGS_ROOM_SLACK >= room_at + room_size)
			{
				mutator_tag_memory_close();
				return;
			}
			mutator_tags_room.reserving = TRUE;
			mutator_tags_room.reserved_from = cache_files_reserved_after_tags;
			mutator_tags_room.base_in_room = at - room_at;
			mutator_tag_memory_open(cache + at, room_at + room_size - MUTATOR_TAGS_ROOM_SLACK - at);
			return;
		}
	}
#endif
	/* the map's tags end where they end, so the free part begins at the next
	alignment: the allocator aligns against its base, and a base that is not
	aligned would make every alignment it gives out wrong */
	used = (used + 63) & ~63UL;
	if (!cache || !used || used >= cache_size)
	{
		/* no map open, or no room past its tags (a console that shares its
		tag cache: risk 8) */
		mutator_tag_memory_close();
		return;
	}
	/* (and ends at the first BSP loaded past them) */
	scenario = global_scenario_get();
	if (scenario)
	{
		long index;

		for (index = 0; index < scenario->structure_bsp_references.count; index++)
		{
			struct scenario_structure_bsp_reference *reference = TAG_BLOCK_GET_ELEMENT(
				&scenario->structure_bsp_references, index, struct scenario_structure_bsp_reference);
			byte *bsp = (byte *)xbox_pointer(reference->base_address);

			if (bsp >= cache + used && bsp < cache + end)
				end = (unsigned long)(bsp - cache);
		}
	}
	if (used >= end)
	{
		mutator_tag_memory_close();
		return;
	}
	mutator_tag_memory_open(cache + used, end - used);
}

/* (an Xbox map's) what the mutators took of the tag room, reserved, so that
a structure BSP's load leaves it */
static void mutator_tags_memory_keep(void)
{
#ifndef HALO_CONSOLE_NO_FORGE
	unsigned long used = mutator_tag_memory_used();

	if (!mutator_tags_room.reserving || !used)
		return;
	cache_files_reserved_after_tags = mutator_tags_room.base_in_room + used + MUTATOR_TAGS_ROOM_SLACK;
	mutator_tags_room.reserved_to = cache_files_reserved_after_tags;
#endif
}

/* the set this machine's game plays (a network client's: its host's), and
whether a game plays it now (not the main menu's map). A host sends it to
its clients while its game plays (mutators_network_host_frame) */
static struct
{
	byte edits[MAXIMUM_MUTATOR_TAG_EDIT_BYTES];
	long size;
	boolean playing;
	/* (a network client's) why its game is to be left, the host's set
	being none it can play (mutators_network_client_frame): 0 none */
	int leave;
	/* (a host's) the set it said last was not none */
	boolean hosting;
} mutators_game;

enum
{
	_mutators_leave_none = 0,
	/* the host's set had not all come as the game began */
	_mutators_leave_missing,
	/* ... or its edits are not this build's */
	_mutators_leave_unplayable,

	/* (ms) how often a host reads its set again, for its clients */
	MUTATORS_NETWORK_HOST_GAP = 500,
};

/* the edits made, and said so */
static boolean mutators_play(byte const *edits, long size, char const *whose)
{
	boolean played;

	mutator_tags_memory_open();
	played = mutator_tags_play(edits, size);
	mutator_tags_memory_keep();
	if (!played)
		return FALSE;
	error(_error_log, "mutators: %s: %ld of the map's tags set, %ld passed over", whose,
		mutator_tags.made, mutator_tags.passed_over);
	console_printf(FALSE, "mutators: %ld set, %ld passed over", mutator_tags.made, mutator_tags.passed_over);
	return TRUE;
}

/* (game.c's new game, before anything of the map makes an object) the
mutators this game plays, their edits made in the map's tags: this
machine's own, a network client's its host's (docs/delta/peer.md, Mutators).

This lives here, and not in mutators.c, because it is mutators.c that the
tests compile on its own: that unit keeps to the bytes of an edit and needs
nothing of the map. When the scripts come (phase 6) and there is more to a
new game than the tag edits, it moves there with them. */
void mutators_new_game(void)
{
	long size;

	mutator_tags_undo();
	mutator_tags_memory_give_back();
	mutator_tags.made = 0;
	mutator_tags.passed_over = 0;
	/* the last game's poses, deaths and explosion forgotten: this game's are
	made again below. (They were cleared only when a map's tags loaded, so a
	second game on the same map would have posed every head twice) */
	object_pose_clear();
	object_death_clear();
	explosion_decal_clear();
	mutators_game.size = 0;
	mutators_game.playing = FALSE;
	/* (the main menu's map plays none) */
	if (global_scenario_get() && global_scenario_get()->type == _scenario_type_main_menu)
		return;
	/* a client plays the host's, never its own: one playing its own against
	a host's would desync. They come over Delta (MUTATORS); a host that
	sends none (OpenCE's, an older build's) plays none to this machine. A
	host plays its own, as GulchCE's does */
	if (game_connection() == _game_connection_network_client)
	{
#ifdef MUTATORS_NETWORK
		unsigned char const *bytes = NULL;
		int host_size = 0, format = 0;
		int state = delta_peer_game_host_mutators(&bytes, &host_size, &format);

		if (state < 0)
		{
			error(_error_log, "mutators: the host sends none: none played");
			return;
		}
		/* (the host plays them, and its set is not all here: this machine
		would play another game than the host's, so it leaves) */
		if (state == 0)
		{
			error(_error_log, "mutators: the host's had not all come as its game began: leaving the game");
			mutators_game.leave = _mutators_leave_missing;
			return;
		}
		mutators_game.playing = TRUE;
		if (!host_size)
			return;
		csmemcpy(mutators_game.edits, bytes, (size_t)host_size);
		if (!mutators_play(mutators_game.edits, host_size, "the host's"))
		{
			error(_error_log, "mutators: the host's tag edits are not this build's (its mutators' format %d, this "
				"build's %d): leaving the game", format, port_mutators_format());
			mutators_game.playing = FALSE;
			mutators_game.leave = _mutators_leave_unplayable;
			return;
		}
		mutators_game.size = host_size;
#else
		error(_error_log, "mutators: a client plays the host's, and this build takes none: none played");
#endif
		return;
	}
	mutators_game.playing = TRUE;
	/* (port_mutators.c checked each of them with mutators_tag_edit_check) */
	size = port_mutators_tag_edits(mutators_game.edits, (long)sizeof(mutators_game.edits));
	if (!size)
		return;
	if (!mutators_play(mutators_game.edits, size, "this machine's"))
	{
		error(_error_log, "mutators: the tag edits are not this build's: none played");
		return;
	}
	mutators_game.size = size;
}

/* ---------- network games (docs/delta/peer.md, Mutators) */

#ifdef MUTATORS_NETWORK
/* (network_server_manager.c's Delta host frame) the set this host's game
plays, to its clients: while a game plays, the one it plays; between games,
the one the next will play, from the mutators on now, so that a client has
it before that game begins */
void mutators_network_host_frame(void)
{
	static byte next[MAXIMUM_MUTATOR_TAG_EDIT_BYTES];
	static unsigned long read_time;
	static boolean read;
	unsigned long now = system_milliseconds();
	byte const *edits = mutators_game.edits;
	long size = mutators_game.size;

	if (read && now - read_time < MUTATORS_NETWORK_HOST_GAP)
		return;
	read = TRUE;
	read_time = now;
	if (!mutators_game.playing)
	{
		edits = next;
		size = port_mutators_tag_edits(next, (long)sizeof(next));
	}
	mutators_game.hosting = size > 0;
	delta_peer_game_set_host_mutators(edits, (int)size, port_mutators_format());
}

/* (the host's) whether the set it said last is not none: its game is then
played only between machines that play its mutators */
boolean mutators_network_hosting(void)
{
	return mutators_game.hosting;
}

/* (a network client's frame) the game left, with the reason, once the
host's set turned out to be none this machine can play */
void mutators_network_client_frame(void)
{
	char const *message;
	wchar_t text[160];
	long index;

	if (mutators_game.leave == _mutators_leave_none)
		return;
	message = mutators_game.leave == _mutators_leave_missing ?
		"The host's mutators didn't arrive in time. Join again." :
		"The host plays mutators this build can't. Update Chupathingy.";
	mutators_game.leave = _mutators_leave_none;
	for (index = 0; message[index] && index < (long)NUMBEROF(text) - 1; index++)
		text[index] = (wchar_t)(unsigned char)message[index];
	text[index] = 0;
	display_error_text_when_main_menu_loaded(text);
	network_game_abort();
}
#endif

#endif
