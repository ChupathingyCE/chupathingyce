/*
MATERIAL_EFFECTS_HALO2.C

Halo 2's material effects (material_effects_halo2.h): a 'foot' tag lists,
for each event (a footstep, a hit, a shot that detonates), the sounds and
effects of each global material; a material with no entry takes its
parent's. The projectiles and the particles play them where they hit.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/effects/material_impact_response.cpp.

Ours, where the engine has no piece yet: the camera of the distance test
(K camera_observer_is_near_point) is the particles' (particles_halo2.c's
notice).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "effects/effects_halo2.h"
#include "effects/material_effects_halo2.h"
#include "effects/particles_halo2.h"
#include "main/main_halo2.h"
#include "cache/cache_files_halo2.h"
#include "sound/sound_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K e_material_response_kind */
	_material_response_halo2_sound = 0,
	_material_response_halo2_effect = 1,
	/* K _material_effect_entry_adds_material_tag */
	MATERIAL_EFFECT_HALO2_ENTRY_ADDS_MATERIAL_TAG = 1,
	/* K s_global_material (0xb4): the parent, the variants and the tag */
	MATERIAL_HALO2_GLOBAL_SIZE = 0xB4,
	MATERIAL_HALO2_PARENT_OFFSET = 8,
	MATERIAL_HALO2_SOUND_VARIANTS_OFFSET = 0x38,
	MATERIAL_HALO2_EFFECT_VARIANTS_OFFSET = 0x70,
	MATERIAL_HALO2_EFFECTS_TAG_OFFSET = 0xAC,
	MATERIAL_HALO2_VARIANT_COUNT = 7,
	/* K _material_sound_variant_continuous, _material_effect_variant_* */
	MATERIAL_HALO2_SOUND_VARIANT_CONTINUOUS = 3,
	MATERIAL_HALO2_EFFECT_VARIANT_ROLLING = 3,
	MATERIAL_HALO2_EFFECT_VARIANT_SLIDING = 4,
};

/* K the events' distance limits, in world units */
#define MATERIAL_HALO2_DEFAULT_RADIUS 10.0f
#define MATERIAL_HALO2_MEDIUM_IMPACT_RADIUS 20.0f
#define MATERIAL_HALO2_LARGE_IMPACT_RADIUS 40.0f
#define MATERIAL_HALO2_CONTINUOUS_RADIUS 15.0f
#define MATERIAL_HALO2_DETONATION_RADIUS 50.0f
#define MATERIAL_HALO2_PROJECTILE_RADIUS 20.0f
/* K k_material_effect_surface_offset */
#define MATERIAL_HALO2_SURFACE_OFFSET 0.01f

/* ---------- structures */

/* K s_material_effect_entry */
struct material_effect_entry_halo2
{
	struct tag_reference_halo2 primary;
	struct tag_reference_halo2 secondary;
	unsigned char unknown10[4];
	short material_index;
	unsigned char type;
	unsigned char unknown17;
};
typedef char material_effect_entry_halo2_size[sizeof(struct material_effect_entry_halo2) == 0x18 ? 1 : -1];

/* K s_material_effect_event: the sounds, then the effects */
struct material_effect_event_halo2
{
	unsigned char unknown00[8];
	struct tag_block_halo2 sounds;
	struct tag_block_halo2 effects;
};
typedef char material_effect_event_halo2_size[sizeof(struct material_effect_event_halo2) == 0x18 ? 1 : -1];

/* K s_material_effects_definition */
struct material_effects_definition_halo2
{
	struct tag_block_halo2 events;
};

/* ---------- globals */

static struct material_effects_halo2_statistics material_effects_halo2_counts;

/* ---------- private code */

/* K global_material_at (the inline of global_material_get_by_index) */
static unsigned char const *material_halo2_get(
	short index)
{
	struct globals_halo2 *globals = globals_halo2_get();

	if (!globals || index == NONE || index < 0 || index >= globals->materials.count)
		return NULL;
	return tag_block_halo2_element(&globals->materials, index, MATERIAL_HALO2_GLOBAL_SIZE);
}

static short material_halo2_parent(
	unsigned char const *material)
{
	return *(short const *)(material + MATERIAL_HALO2_PARENT_OFFSET);
}

static long material_halo2_variant(
	unsigned char const *material,
	long offset,
	long variant)
{
	if (!material || variant < 0 || variant >= MATERIAL_HALO2_VARIANT_COUNT)
		return NONE;
	return ((struct tag_reference_halo2 const *)(material + offset))[variant].index;
}

static struct material_effects_definition_halo2 *material_effects_halo2_definition(
	long tag_index)
{
	if (tag_index == NONE || !cache_files_halo2_tag_is_group(tag_index, MATERIAL_EFFECTS_HALO2_GROUP_TAG))
		return NULL;
	return cache_files_halo2_tag_get(MATERIAL_EFFECTS_HALO2_GROUP_TAG, tag_index);
}

static struct tag_block_halo2 const *material_effect_event_halo2_entries(
	struct material_effect_event_halo2 const *event,
	long response_kind)
{
	return response_kind == _material_response_halo2_sound ? &event->sounds : &event->effects;
}

/* K material_effects_find_inherited_entry @retail 0x187fe0 */
static struct material_effect_entry_halo2 *material_effects_halo2_find_inherited_entry(
	long response_kind,
	struct material_effect_event_halo2 const *event,
	short hit_material_index)
{
	struct tag_block_halo2 const *entries = material_effect_event_halo2_entries(event, response_kind);
	struct material_effect_entry_halo2 *result = NULL;
	short material_index = hit_material_index;
	unsigned char const *material;

	while ((material = material_halo2_get(material_index)) != NULL)
	{
		long i;

		for (i = 0; i < entries->count; i++)
		{
			struct material_effect_entry_halo2 *entry = TAG_BLOCK_HALO2_GET(entries, i, struct material_effect_entry_halo2);

			if (entry && entry->material_index == material_index)
			{
				result = entry;
				break;
			}
		}
		material_index = material_halo2_parent(material);
		if (result)
			break;
	}
	return result;
}

/* K material_effects_resolve_event @retail 0x188090: the first event with
entries of the kind, through the less specific ones */
static long material_effects_halo2_resolve_event(
	struct material_effects_definition_halo2 const *definition,
	long event_index,
	long response_kind)
{
	while (event_index != NONE)
	{
		if (event_index < definition->events.count)
		{
			struct material_effect_event_halo2 const *event =
				TAG_BLOCK_HALO2_GET(&definition->events, event_index, struct material_effect_event_halo2);

			if (event && material_effect_event_halo2_entries(event, response_kind)->count > 0)
				return event_index;
		}
		switch (event_index)
		{
		case _material_effect_halo2_projectile_remove:
		case _material_effect_halo2_penetrate:
			event_index = _material_effect_halo2_detonate;
			break;
		case _material_effect_halo2_reflect:
			event_index = _material_effect_halo2_projectile_remove;
			break;
		case _material_effect_halo2_alternate_bounce:
			event_index = _material_effect_halo2_reflect;
			break;
		case _material_effect_halo2_sliding:
			event_index = _material_effect_halo2_rolling;
			break;
		default:
			event_index = NONE;
			break;
		}
	}
	return NONE;
}

/* K material_effects_find_tag_entry @retail 0x188130 */
static struct material_effect_entry_halo2 *material_effects_halo2_find_tag_entry(
	long tag_index,
	long event_index,
	long response_kind,
	short hit_material_index)
{
	struct material_effects_definition_halo2 *definition = material_effects_halo2_definition(tag_index);
	long resolved;

	if (!definition)
		return NULL;
	resolved = material_effects_halo2_resolve_event(definition, event_index, response_kind);
	if (resolved == NONE)
		return NULL;
	return material_effects_halo2_find_inherited_entry(response_kind,
		TAG_BLOCK_HALO2_GET(&definition->events, resolved, struct material_effect_event_halo2), hit_material_index);
}

/* K material_effects_find_source_response @retail 0x1882d0 */
static struct material_effect_entry_halo2 *material_effects_halo2_find_source_response(
	long response_kind,
	short source_material_index,
	long event_index,
	short hit_material_index)
{
	struct material_effect_entry_halo2 *result = NULL;
	short material_index = source_material_index;
	unsigned char const *material;

	while ((material = material_halo2_get(material_index)) != NULL)
	{
		long tag_index = ((struct tag_reference_halo2 const *)(material + MATERIAL_HALO2_EFFECTS_TAG_OFFSET))->index;

		if (tag_index != NONE)
			result = material_effects_halo2_find_tag_entry(tag_index, event_index, response_kind, hit_material_index);
		material_index = material_halo2_parent(material);
		if (result)
			break;
	}
	return result;
}

/* K material_effects_get_distance_limit @retail 0x188370 */
static real material_effects_halo2_distance_limit(
	long event_index)
{
	switch (event_index)
	{
	case _material_effect_halo2_impact_size_0 + 1:
		return MATERIAL_HALO2_MEDIUM_IMPACT_RADIUS;
	case _material_effect_halo2_impact_size_0 + 2:
		return MATERIAL_HALO2_LARGE_IMPACT_RADIUS;
	case _material_effect_halo2_sliding:
	case _material_effect_halo2_rolling:
		return MATERIAL_HALO2_CONTINUOUS_RADIUS;
	case _material_effect_halo2_detonate:
		return MATERIAL_HALO2_DETONATION_RADIUS;
	case _material_effect_halo2_projectile_remove:
	case _material_effect_halo2_penetrate:
	case _material_effect_halo2_attach:
	case _material_effect_halo2_reflect:
	case _material_effect_halo2_alternate_bounce:
		return MATERIAL_HALO2_PROJECTILE_RADIUS;
	}
	return MATERIAL_HALO2_DEFAULT_RADIUS;
}

/* ---------- public code */

boolean material_effects_halo2_material_exists(
	short material_index)
{
	return material_halo2_get(material_index) != NULL;
}

void material_effects_halo2_select_tags(
	long tag_index,
	boolean ignore_distance,
	real_point3d const *point,
	short source_material_index,
	short hit_material_index,
	long event_index,
	long variant,
	long *sounds,
	long *effects)
{
	unsigned char const *hit_material = material_halo2_get(hit_material_index);
	long sound_event_index = event_index == _material_effect_halo2_sliding ? _material_effect_halo2_rolling : event_index;
	long found_sounds[MATERIAL_EFFECTS_HALO2_SLOT_COUNT] = { NONE, NONE, NONE };
	long found_effects[MATERIAL_EFFECTS_HALO2_SLOT_COUNT] = { NONE, NONE, NONE };

	material_effects_halo2_counts.selections++;
	if (ignore_distance || particles_halo2_camera_is_near_point(point, material_effects_halo2_distance_limit(event_index)))
	{
		struct material_effect_entry_halo2 *sound_entry = NULL;
		struct material_effect_entry_halo2 *effect_entry = NULL;

		if (tag_index != NONE)
		{
			sound_entry = material_effects_halo2_find_tag_entry(tag_index, sound_event_index, _material_response_halo2_sound,
				hit_material_index);
			effect_entry = material_effects_halo2_find_tag_entry(tag_index, event_index, _material_response_halo2_effect,
				hit_material_index);
		}
		if (!sound_entry)
			sound_entry = material_effects_halo2_find_source_response(_material_response_halo2_sound, source_material_index,
				sound_event_index, hit_material_index);
		if (!effect_entry)
			effect_entry = material_effects_halo2_find_source_response(_material_response_halo2_effect, source_material_index,
				event_index, hit_material_index);
		if (sound_entry)
		{
			if (sound_entry->type == MATERIAL_EFFECT_HALO2_ENTRY_ADDS_MATERIAL_TAG && variant != NONE)
			{
				found_sounds[_material_effect_halo2_slot_hit_material] = material_halo2_variant(hit_material,
					MATERIAL_HALO2_SOUND_VARIANTS_OFFSET, event_index >= _material_effect_halo2_sliding &&
					event_index <= _material_effect_halo2_rolling ? MATERIAL_HALO2_SOUND_VARIANT_CONTINUOUS : variant);
			}
			found_sounds[_material_effect_halo2_slot_primary] = sound_entry->primary.index;
			found_sounds[_material_effect_halo2_slot_secondary] = sound_entry->secondary.index;
		}
		if (effect_entry)
		{
			if (effect_entry->type == MATERIAL_EFFECT_HALO2_ENTRY_ADDS_MATERIAL_TAG && variant != NONE)
			{
				long slot = variant;

				if (event_index == _material_effect_halo2_sliding)
					slot = MATERIAL_HALO2_EFFECT_VARIANT_SLIDING;
				else if (event_index == _material_effect_halo2_rolling)
					slot = MATERIAL_HALO2_EFFECT_VARIANT_ROLLING;
				found_effects[_material_effect_halo2_slot_hit_material] = material_halo2_variant(hit_material,
					MATERIAL_HALO2_EFFECT_VARIANTS_OFFSET, slot);
			}
			found_effects[_material_effect_halo2_slot_primary] = effect_entry->primary.index;
			found_effects[_material_effect_halo2_slot_secondary] = effect_entry->secondary.index;
		}
	}
	if (sounds)
		memcpy(sounds, found_sounds, sizeof(found_sounds));
	if (effects)
		memcpy(effects, found_effects, sizeof(found_effects));
}

void material_effects_halo2_play(
	long tag_index,
	long object_index,
	long event_index,
	long variant,
	short hit_material_index,
	real_point3d const *point,
	real_vector3d const *surface_normal,
	real_vector3d const *impact_direction,
	real sound_scale)
{
	long sounds[MATERIAL_EFFECTS_HALO2_SLOT_COUNT];
	long effects[MATERIAL_EFFECTS_HALO2_SLOT_COUNT];
	real_point3d effect_point;
	long slot;

	effect_point.x = surface_normal->i * MATERIAL_HALO2_SURFACE_OFFSET + point->x;
	effect_point.y = surface_normal->j * MATERIAL_HALO2_SURFACE_OFFSET + point->y;
	effect_point.z = surface_normal->k * MATERIAL_HALO2_SURFACE_OFFSET + point->z;
	material_effects_halo2_select_tags(tag_index, FALSE, point, NONE, hit_material_index, event_index, variant, sounds,
		effects);
	for (slot = 0; slot < MATERIAL_EFFECTS_HALO2_SLOT_COUNT; slot++)
	{
		if (effects[slot] != NONE)
		{
			/* K _impact_effect_non_deterministic: never a deterministic tag */
			material_effects_halo2_trace("material", tag_index, hit_material_index, event_index, effects[slot], &effect_point);
			effects_halo2_new_from_impact(&effect_point, impact_direction, surface_normal, effects[slot], 1.0f, 1.0f, NULL,
				FALSE);
			material_effects_halo2_counts.effects_started++;
		}
	}
	for (slot = 0; slot < MATERIAL_EFFECTS_HALO2_SLOT_COUNT; slot++)
	{
		if (sounds[slot] != NONE)
		{
			/* K sound_play_relative_to_camera: facing out of the surface */
			sound_halo2_play_at_position(sounds[slot], object_index, &effect_point, surface_normal, sound_scale);
			material_effects_halo2_counts.sounds_started++;
		}
	}
}

struct material_effects_halo2_statistics const *material_effects_halo2_statistics(
	void)
{
	return &material_effects_halo2_counts;
}

void material_effects_halo2_trace(
	char const *source,
	long tag_index,
	short material_index,
	long event_index,
	long effect_tag_index,
	real_point3d const *point)
{
	static int trace_on = -1;
	struct main_halo2_game_time const *time;

	if (trace_on < 0)
		trace_on = getenv("HALO_H2_ENGINE_EFFECT_TRACE") != NULL;
	if (!trace_on)
		return;
	time = main_halo2_game_time();
	platform_log("material effect tick %ld %s %s material %d event %ld effect %s at %.4f %.4f %.4f",
		time ? (long)time->game_time : 0L, source, tag_index != NONE ? cache_files_halo2_tag_name(tag_index) : "-",
		(int)material_index, event_index, cache_files_halo2_tag_name(effect_tag_index), point->x, point->y, point->z);
}

#endif
