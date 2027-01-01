/*
FOG_HALO2.C

A view's fog (halo2_render.h): the fogs of the clusters near the camera
blended (the scenario's fog entries, or the clusters' skies along the view),
the plane fog found and blended by the viewer's depth, the layers checked,
the mode chosen, and the background and far clip picked. The fog also gives
the screen's gamma and bloom settings.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
- K/src/rendering/fog_view_state.cpp: fog_state_compute_for_view (@retail 0x12e5e0);
- K/src/rendering/fog_cluster_blending.cpp: fog_state_blend_clusters (@retail 0x12efb0),
  fog_accumulate_sheet_settings (@retail 0x1317a0);
- K/src/rendering/scenario_fog_clusters.cpp: scenario_fog_clusters_find (@retail 0x12e960);
- K/src/rendering/fog_ramp_blending.cpp: fog_clusters_apply_ramps (@retail 0x12eb00);
- K/src/rendering/cluster_sky_fog.cpp: cluster_choose_fog_sky (@retail 0x130f60),
  sky_get_fog_for_direction (@retail 0x131030);
- K/src/rendering/fog_plane_lookup.cpp: fog_state_find_plane (@retail 0x12fea0),
  scenario_get_planar_fog_entry (@retail 0x1318a0);
- K/src/rendering/fog_state.cpp: fog_state_validate_sheets (@retail 0x130bb0),
  fog_state_choose_mode (@retail 0x130de0), fog_state_validate_layers (@retail 0x1301c0),
  fog_state_blend_by_plane_depth (@retail 0x1305d0);
- K/src/maps/structure_cluster_portals.cpp: structure_portal_distance_to_point (@retail 0x14b240);
- K/src/maps/resource_requests.cpp: cluster_contains_fog (@retail 0x16e210).

Not yet: the scenario's interpolators (no script state yet), so a ramp's
amount is 0 and the base fog stays (logged once when a fog has ramps).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "tag_files/tag_groups.h"
#include "cache/cache_files_halo2.h"
#include "../definitions/definitions_halo2.h"
#include "halo2_render.h"
#include "rasterizer/rasterizer_halo2.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K k_fog_cluster_limit, k_maximum_clusters */
	FOG_HALO2_CLUSTER_LIMIT = 512,
	/* K k_ramped_fog_entry_limit, k_fog_ramp_link_limit */
	FOG_HALO2_RAMPED_ENTRY_LIMIT = 24,
	FOG_HALO2_RAMP_LINK_LIMIT = 2,
	/* K fog_records.h flags */
	FOG_HALO2_WITHOUT_FIRST_LAYER_FLAG = 1,
	FOG_HALO2_WITHOUT_SECOND_LAYER_FLAG = 2,
	FOG_HALO2_WITHOUT_PLANE_FOG_FLAG = 4,
	FOG_HALO2_PLANE_IS_IGNORED_FLAG = 0x10,
	FOG_HALO2_PLANE_ONLY_FROM_INSIDE_FLAG = 0x20,
	/* K structure_location.h */
	FOG_HALO2_REFERENCE_PLANE_FLAG = 0x80,
	FOG_HALO2_REFERENCE_INDEX_MASK = 0x7F,
	/* K cluster_sky_fog.cpp */
	FOG_HALO2_STRUCTURE_HAS_SKY_FLAG = 1,
	FOG_HALO2_SKY_DISALLOW_DEFAULT_FLAG = 0x10,
};

#define FOG_HALO2_BLEND_DISTANCE_LIMIT 10.0f /* K k_fog_blend_distance_limit */
#define FOG_HALO2_CLUSTER_MAXIMUM_DISTANCE 10.0f /* K k_fog_cluster_maximum_distance */
#define FOG_HALO2_NEARLY_ZERO 0.0001f
#define FOG_HALO2_NEARLY_ONE 0.9999f
#define FOG_HALO2_FADE_START_FRACTION 0.125f
#define FOG_HALO2_FALLBACK_FADE_START 1023.0f
#define FOG_HALO2_FALLBACK_FADE_END 1024.0f
#define FOG_HALO2_PI 3.1415927410125732422f

/* ---------- definitions */

/* K s_fog_cluster_distance */
struct fog_cluster_distance_halo2
{
	long cluster_index;
	real distance;
	long ramped_entry_index;
};

/* K s_fog_accumulator */
struct fog_accumulator_halo2
{
	real color[3];
	real intensity;
	real start_distance;
	real end_distance;
	real weight;
	real remaining;
};

/* K s_fog_sheet_accumulator */
struct fog_sheet_accumulator_halo2
{
	real color[3];
	real secondary_color[3];
	real minimum_amount;
	real maximum_amount;
	real start_distance;
	real end_distance;
	real weight;
	real remaining;
};

/* K s_screen_gamma_accumulator */
struct screen_gamma_accumulator_halo2
{
	real weighted_gamma_weight;
	real weighted_brightness_threshold;
	real weighted_bloom_strength;
	real weighted_gamma;
	real total_weight;
	real remaining_weight;
};

/* ---------- globals */

/* K g_fog_default_blend_distance */
static real const fog_halo2_default_blend_distance = 1.0f;

/* K g_fog_gamma_weight, g_fog_gamma (render_device.cpp) */
static real fog_halo2_gamma_weight;
static real fog_halo2_gamma;

/* ---------- private code */

static real fog_halo2_pin(
	real value,
	real minimum,
	real maximum)
{
	return value < minimum ? minimum : (value > maximum ? maximum : value);
}

static void *fog_halo2_tag(
	long tag_index)
{
	if (tag_index == NONE)
		return NULL;
	return cache_files_halo2_tag_get(cache_files_halo2_tag_group(tag_index), tag_index);
}

static struct structure_bsp_render_halo2 const *fog_halo2_structure(
	void)
{
	return cache_files_halo2_structure_bsp_data();
}

static struct level_cluster_halo2 const *fog_halo2_cluster(
	long cluster_index)
{
	struct structure_bsp_render_halo2 const *bsp = fog_halo2_structure();

	return bsp ? TAG_BLOCK_HALO2_GET(&bsp->clusters, cluster_index, struct level_cluster_halo2) : NULL;
}

/* K entry_at_index */
static struct fog_entry_halo2 const *fog_halo2_entry_at_index(
	long index)
{
	struct scenario_halo2 const *scenario = scenario_halo2_get();

	if (!scenario || index < 0 || index >= scenario->fog_entries.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&scenario->fog_entries, index, struct fog_entry_halo2);
}

/* K scenario_get_planar_fog_entry (fog_plane_lookup.cpp @retail 0x1318a0) */
static struct planar_fog_entry_halo2 const *fog_halo2_planar_fog_entry(
	long index)
{
	struct scenario_halo2 const *scenario = scenario_halo2_get();

	if (!scenario || index < 0 || index >= scenario->planar_fogs.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&scenario->planar_fogs, index, struct planar_fog_entry_halo2);
}

/* K structure_portal_distance_to_point (structure_cluster_portals.cpp
@retail 0x14b240): the distance to the portal taken as a disk */
static real fog_halo2_portal_distance(
	struct structure_bsp_render_halo2 const *bsp,
	struct structure_portal_halo2 const *portal,
	real const *point)
{
	struct collision_bsp_halo2 const *collision = TAG_BLOCK_HALO2_GET(&bsp->collision_bsp, 0, struct collision_bsp_halo2);
	struct collision_bsp_plane_halo2 const *plane =
		collision ? TAG_BLOCK_HALO2_GET(&collision->planes, portal->plane_index, struct collision_bsp_plane_halo2) : NULL;
	real offset[3];
	real projection[3];
	real signed_distance, height, offset_squared;

	if (!plane)
		return FOG_HALO2_CLUSTER_MAXIMUM_DISTANCE;
	offset[0] = point[0] - portal->center[0];
	offset[1] = point[1] - portal->center[1];
	offset[2] = point[2] - portal->center[2];
	signed_distance = plane->plane.n.i * offset[0] + plane->plane.n.j * offset[1] + plane->plane.n.k * offset[2];
	projection[0] = plane->plane.n.i * signed_distance;
	projection[1] = plane->plane.n.j * signed_distance;
	projection[2] = plane->plane.n.k * signed_distance;
	offset[0] -= projection[0];
	offset[1] -= projection[1];
	offset[2] -= projection[2];
	height = projection[1] * plane->plane.n.j;
	height += projection[2] * plane->plane.n.k;
	height += projection[0] * plane->plane.n.i;
	offset_squared = offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2];
	if (portal->radius * portal->radius >= offset_squared)
		return (real)fabs(height);
	return (real)sqrt((sqrt(offset_squared) - portal->radius) * (sqrt(offset_squared) - portal->radius) + height * height);
}

/* K scenario_fog_clusters_find (scenario_fog_clusters.cpp @retail 0x12e960):
the clusters near a point through portals under 10 units away, in the order
found, each with its nearest portal's distance */
static long fog_halo2_clusters_find(
	long cluster_index,
	real const *point,
	struct fog_cluster_distance_halo2 *clusters)
{
	struct structure_bsp_render_halo2 const *bsp = fog_halo2_structure();
	unsigned long visited[FOG_HALO2_CLUSTER_LIMIT / 32];
	short result_indices[FOG_HALO2_CLUSTER_LIMIT];
	long current_index = 0;
	long count = 1;

	memset(visited, 0, sizeof(visited));
	clusters[0].cluster_index = cluster_index;
	clusters[0].distance = 0.0f;
	clusters[0].ramped_entry_index = NONE;
	result_indices[cluster_index] = 0;
	visited[cluster_index >> 5] |= 1UL << (cluster_index & 31);
	do
	{
		struct fog_cluster_distance_halo2 *entry = &clusters[current_index];
		struct level_cluster_halo2 const *cluster = fog_halo2_cluster(entry->cluster_index);
		long portal_index;

		current_index++;
		if (!cluster)
			continue;
		for (portal_index = 0; portal_index < cluster->portal_indices.count; portal_index++)
		{
			short const *portal_slot = TAG_BLOCK_HALO2_GET(&cluster->portal_indices, portal_index, short);
			struct structure_portal_halo2 const *portal =
				portal_slot ? TAG_BLOCK_HALO2_GET(&bsp->portals, *portal_slot, struct structure_portal_halo2) : NULL;
			long other_cluster_index;
			real distance;

			if (!portal)
				continue;
			other_cluster_index = portal->back_cluster_index;
			if (other_cluster_index == entry->cluster_index)
				other_cluster_index = portal->front_cluster_index;
			if (other_cluster_index == NONE || other_cluster_index < 0 || other_cluster_index >= FOG_HALO2_CLUSTER_LIMIT)
				continue;
			distance = fog_halo2_portal_distance(bsp, portal, point);
			if (visited[other_cluster_index >> 5] & (1UL << (other_cluster_index & 31)))
			{
				struct fog_cluster_distance_halo2 *existing = &clusters[result_indices[other_cluster_index]];

				if (distance > existing->distance)
					distance = existing->distance;
				existing->distance = distance;
			}
			else if (FOG_HALO2_CLUSTER_MAXIMUM_DISTANCE > distance && count < FOG_HALO2_CLUSTER_LIMIT)
			{
				result_indices[other_cluster_index] = (short)count;
				clusters[count].cluster_index = other_cluster_index;
				clusters[count].distance = distance;
				clusters[count].ramped_entry_index = NONE;
				count++;
				visited[other_cluster_index >> 5] |= 1UL << (other_cluster_index & 31);
			}
		}
	}
	while (current_index < count);
	return count;
}

/* K fog_clusters_apply_ramps (fog_ramp_blending.cpp @retail 0x12eb00). Ours:
no interpolator state yet, so each ramp's amount is 0 and no cluster gets a
blended copy (K then writes none either) */
static long fog_halo2_clusters_apply_ramps(
	long count,
	struct fog_cluster_distance_halo2 *clusters,
	struct fog_entry_halo2 *output)
{
	static boolean logged;
	long index;

	(void)output;
	for (index = 0; index < count; index++)
	{
		struct level_cluster_halo2 const *cluster = fog_halo2_cluster(clusters[index].cluster_index);
		struct fog_entry_halo2 const *entry =
			cluster && cluster->fog_entry_index != NONE ? fog_halo2_entry_at_index(cluster->fog_entry_index) : NULL;

		if (entry && entry->ramp_links.count > 0 && !logged)
		{
			logged = TRUE;
			platform_log("halo2 engine: fog entry %d has %d ramps (no interpolators yet: kept as it is)",
				(int)cluster->fog_entry_index, (int)entry->ramp_links.count);
		}
	}
	return 0;
}

/* K fog_accumulator_add_values */
static void fog_halo2_accumulator_add_values(
	struct fog_accumulator_halo2 *sum,
	real const *layer_color,
	real layer_intensity,
	real start_distance,
	real end_distance,
	real blend_weight)
{
	blend_weight = fog_halo2_pin(blend_weight, 0.0f, 1.0f);
	sum->color[0] += layer_color[0] * blend_weight;
	sum->color[1] += layer_color[1] * blend_weight;
	sum->color[2] += layer_color[2] * blend_weight;
	sum->intensity += layer_intensity * blend_weight;
	sum->start_distance += start_distance * blend_weight;
	sum->end_distance += end_distance * blend_weight;
	sum->weight += blend_weight;
	sum->remaining *= 1.0f - blend_weight;
}

/* K fog_accumulator_add_average */
static void fog_halo2_accumulator_add_average(
	struct fog_accumulator_halo2 *sum,
	struct fog_accumulator_halo2 const *source,
	real blend_weight)
{
	blend_weight = fog_halo2_pin(blend_weight, 0.0f, 1.0f);
	if (source->weight > 0.0f)
	{
		real scale = blend_weight / source->weight;

		sum->color[0] += source->color[0] * scale;
		sum->color[1] += source->color[1] * scale;
		sum->color[2] += source->color[2] * scale;
		sum->intensity += source->intensity * scale;
		sum->start_distance += source->start_distance * scale;
		sum->end_distance += source->end_distance * scale;
	}
	sum->weight += blend_weight;
	sum->remaining *= 1.0f - blend_weight;
}

/* K screen_gamma_accumulator_add */
static void fog_halo2_gamma_add(
	struct screen_gamma_accumulator_halo2 *sum,
	real gamma_weight,
	real brightness_threshold,
	real bloom_strength,
	real gamma,
	real blend_weight)
{
	blend_weight = fog_halo2_pin(blend_weight, 0.0f, 1.0f);
	sum->weighted_gamma += (gamma == 0.0f ? 1.0f : gamma) * blend_weight;
	sum->weighted_gamma_weight += gamma_weight * blend_weight;
	sum->weighted_brightness_threshold += brightness_threshold * blend_weight;
	sum->weighted_bloom_strength += bloom_strength * blend_weight;
	sum->total_weight += blend_weight;
	sum->remaining_weight *= 1.0f - blend_weight;
}

/* K fog_accumulate_sheet_settings (fog_cluster_blending.cpp @retail 0x1317a0) */
static void fog_halo2_accumulate_sheet_settings(
	struct fog_sheet_settings_halo2 const *sheets,
	real blend_weight,
	struct fog_sheet_accumulator_halo2 *accumulator)
{
	blend_weight = fog_halo2_pin(blend_weight, 0.0f, 1.0f);
	accumulator->color[0] += sheets->color[0] * blend_weight;
	accumulator->color[1] += sheets->color[1] * blend_weight;
	accumulator->color[2] += sheets->color[2] * blend_weight;
	accumulator->secondary_color[0] += sheets->secondary_color[0] * blend_weight;
	accumulator->secondary_color[1] += sheets->secondary_color[1] * blend_weight;
	accumulator->secondary_color[2] += sheets->secondary_color[2] * blend_weight;
	accumulator->minimum_amount += sheets->minimum_amount * blend_weight;
	accumulator->maximum_amount += sheets->maximum_amount * blend_weight;
	accumulator->start_distance += sheets->start_distance * blend_weight;
	accumulator->end_distance += sheets->end_distance * blend_weight;
	accumulator->weight += blend_weight;
	accumulator->remaining *= 1.0f - blend_weight;
}

/* K cluster_choose_fog_sky (cluster_sky_fog.cpp @retail 0x130f60) */
static long fog_halo2_cluster_choose_sky(
	struct level_cluster_halo2 const *cluster,
	long *sky_index)
{
	struct scenario_halo2 const *scenario = scenario_halo2_get();
	struct tag_reference_halo2 const *entry;
	struct cache_file_halo2_structure_reference const *structure;
	short structure_index = cache_files_halo2_loaded_structure_index();

	*sky_index = NONE;
	if (!scenario)
		return NONE;
	if (cluster->fog_sky_index != NONE)
	{
		if (cluster->fog_sky_index >= 0 && cluster->fog_sky_index < scenario->skies.count)
		{
			entry = TAG_BLOCK_HALO2_GET(&scenario->skies, cluster->fog_sky_index, struct tag_reference_halo2);
			*sky_index = cluster->fog_sky_index;
			return entry ? entry->index : NONE;
		}
	}
	else if (cluster->sky_index != NONE && cluster->sky_index >= 0 && cluster->sky_index < scenario->skies.count)
	{
		entry = TAG_BLOCK_HALO2_GET(&scenario->skies, cluster->sky_index, struct tag_reference_halo2);
		if (entry && entry->index != NONE)
		{
			struct sky_halo2 const *sky = fog_halo2_tag(entry->index);

			if (sky && !(sky->flags & FOG_HALO2_SKY_DISALLOW_DEFAULT_FLAG))
			{
				*sky_index = cluster->sky_index;
				return entry->index;
			}
		}
	}
	structure = structure_index >= 0 ?
		TAG_BLOCK_HALO2_GET(&scenario->structure_references, structure_index, struct cache_file_halo2_structure_reference) : NULL;
	if (structure && (structure->flags & FOG_HALO2_STRUCTURE_HAS_SKY_FLAG))
	{
		short index = structure->sky_index;

		if (index != NONE && index >= 0 && index < scenario->skies.count)
		{
			entry = TAG_BLOCK_HALO2_GET(&scenario->skies, index, struct tag_reference_halo2);
			if (entry && entry->index != NONE)
			{
				*sky_index = index;
				return entry->index;
			}
		}
	}
	return NONE;
}

/* K fog_direction_from_angles */
static void fog_halo2_direction_from_angles(
	real *out,
	real heading,
	real elevation)
{
	real pitch_cosine = (real)cos(elevation);

	out[0] = (real)cos(heading) * pitch_cosine;
	out[1] = (real)sin(heading) * pitch_cosine;
	out[2] = (real)sin(elevation);
}

/* K vector3f_angle_between: the angle between two directions (their
lengths divided out) */
static real fog_halo2_angle_between(
	real const *a,
	real const *b)
{
	real a_length = (real)sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
	real b_length = (real)sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
	real cosine;

	if (a_length <= 0.0f || b_length <= 0.0f)
		return 0.0f;
	cosine = (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / (a_length * b_length);
	return (real)acos(fog_halo2_pin(cosine, -1.0f, 1.0f));
}

/* K fog_accumulate */
static void fog_halo2_accumulate(
	struct fog_accumulator_halo2 *out,
	real const *color,
	real intensity,
	real start_distance,
	real end_distance,
	real weight)
{
	fog_halo2_accumulator_add_values(out, color, intensity, start_distance, end_distance, weight);
}

/* K sky_get_fog_for_direction (cluster_sky_fog.cpp @retail 0x131030): the
sky's three fogs as they look along the view */
static void fog_halo2_sky_for_direction(
	long tag_index,
	real const *view_direction,
	struct fog_accumulator_halo2 *first,
	struct fog_accumulator_halo2 *second,
	struct fog_accumulator_halo2 *third)
{
	struct sky_halo2 const *sky = fog_halo2_tag(tag_index);
	struct sky_fog_base_layer_halo2 const *layer;
	real remaining, third_remaining;
	long i;

	memset(first, 0, sizeof(*first));
	first->remaining = 1.0f;
	memset(second, 0, sizeof(*second));
	second->remaining = 1.0f;
	memset(third, 0, sizeof(*third));
	third->remaining = 1.0f;
	if (!sky)
		return;
	for (i = 0; i < sky->lights.count; i++)
	{
		struct sky_light_halo2 const *source = TAG_BLOCK_HALO2_GET(&sky->lights, i, struct sky_light_halo2);
		real direction[3];
		real opposite[3];
		long side;

		if (!source)
			break;
		memcpy(direction, source->direction, sizeof(direction));
		if (direction[0] == 0.0f && direction[1] == 0.0f && direction[2] == 0.0f)
		{
			fog_halo2_direction_from_angles(direction, source->heading, source->elevation);
			fog_halo2_direction_from_angles(opposite, source->heading + FOG_HALO2_PI, 0.0f);
		}
		else
		{
			real length;

			opposite[0] = -direction[0];
			opposite[1] = -direction[1];
			opposite[2] = 0.0f;
			length = (real)sqrt(opposite[0] * opposite[0] + opposite[1] * opposite[1]);
			if (length > 0.0f)
			{
				opposite[0] /= length;
				opposite[1] /= length;
			}
		}
		if (!(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2] > 0.0f))
			continue;
		for (side = 0; side < 2; side++)
		{
			struct sky_fog_direction_sample_halo2 const *sample = source->samples[side].count > 0 ?
				TAG_BLOCK_HALO2_GET(&source->samples[side], 0, struct sky_fog_direction_sample_halo2) : NULL;
			real angle = fog_halo2_angle_between(side == 0 ? direction : opposite, view_direction);

			if (sample && sample->angle_end > sample->angle_start)
			{
				real weight = fog_halo2_pin((angle - sample->angle_end) / (sample->angle_start - sample->angle_end), 0.0f, 1.0f);

				fog_halo2_accumulate(first, sample->color, sample->intensity, sample->start_distance, sample->end_distance,
					sample->weights[0] * weight);
				fog_halo2_accumulate(second, sample->color, sample->intensity, sample->start_distance, sample->end_distance,
					sample->weights[1] * weight);
				fog_halo2_accumulate(third, sample->color, sample->intensity, sample->start_distance, sample->end_distance,
					sample->weights[2] * weight);
			}
		}
	}
	remaining = first->remaining * second->remaining;
	third_remaining = third->remaining;
	if (sky->first_distance_layer.count > 0 &&
		(layer = TAG_BLOCK_HALO2_GET(&sky->first_distance_layer, 0, struct sky_fog_base_layer_halo2)) != NULL)
	{
		fog_halo2_accumulate(first, layer->color, layer->intensity, layer->start_distance, layer->end_distance, remaining);
	}
	else
	{
		first->weight += remaining;
	}
	if (sky->second_distance_layer.count > 0 &&
		(layer = TAG_BLOCK_HALO2_GET(&sky->second_distance_layer, 0, struct sky_fog_base_layer_halo2)) != NULL)
	{
		fog_halo2_accumulate(second, layer->color, layer->intensity, layer->start_distance, layer->end_distance, remaining);
	}
	else
	{
		second->weight += remaining;
	}
	if (sky->color_layer.count > 0 &&
		(layer = TAG_BLOCK_HALO2_GET(&sky->color_layer, 0, struct sky_fog_base_layer_halo2)) != NULL)
	{
		fog_halo2_accumulate(third, layer->color, layer->intensity, 0.0f, 1.0f, third_remaining);
	}
	else
	{
		third->weight += third_remaining;
	}
}

static real fog_halo2_blend_distance(
	real distance)
{
	if (distance > 0.0f)
		return distance < FOG_HALO2_BLEND_DISTANCE_LIMIT ? distance : FOG_HALO2_BLEND_DISTANCE_LIMIT;
	return fog_halo2_default_blend_distance;
}

static void fog_halo2_average(
	struct fog_accumulator_halo2 const *sum,
	real *color,
	real *amount,
	real *start,
	real *end)
{
	real inverse_weight = 1.0f / sum->weight;

	color[0] = sum->color[0] * inverse_weight;
	color[1] = sum->color[1] * inverse_weight;
	color[2] = sum->color[2] * inverse_weight;
	*amount = sum->intensity * inverse_weight;
	if (start)
		*start = sum->start_distance * inverse_weight;
	if (end)
		*end = sum->end_distance * inverse_weight;
}

/* K fog_state_blend_clusters (fog_cluster_blending.cpp @retail 0x12efb0) */
static void fog_halo2_blend_clusters(
	long view_cluster_index,
	real const *view_position,
	real const *view_direction,
	struct fog_state_halo2 *result)
{
	static struct fog_cluster_distance_halo2 clusters[FOG_HALO2_CLUSTER_LIMIT];
	struct fog_entry_halo2 ramped_entries[FOG_HALO2_RAMPED_ENTRY_LIMIT];
	struct fog_accumulator_halo2 first_sum, second_sum, plane_sum, third_sum;
	struct screen_gamma_accumulator_halo2 gamma_sum;
	struct fog_sheet_accumulator_halo2 sheets_sum;
	long chosen_sheets_tag = NONE;
	real chosen_sheets_weight = 0.0f;
	long cluster_count = fog_halo2_clusters_find(view_cluster_index, view_position, clusters);
	long nearby;

	fog_halo2_clusters_apply_ramps(cluster_count, clusters, ramped_entries);
	memset(&first_sum, 0, sizeof(first_sum));
	memset(&second_sum, 0, sizeof(second_sum));
	memset(&plane_sum, 0, sizeof(plane_sum));
	memset(&third_sum, 0, sizeof(third_sum));
	memset(&sheets_sum, 0, sizeof(sheets_sum));
	memset(&gamma_sum, 0, sizeof(gamma_sum));
	first_sum.remaining = second_sum.remaining = plane_sum.remaining = third_sum.remaining = 1.0f;
	sheets_sum.remaining = 1.0f;
	gamma_sum.remaining_weight = 1.0f;

	for (nearby = 0; nearby < cluster_count; nearby++)
	{
		struct fog_cluster_distance_halo2 const *cluster = &clusters[nearby];
		struct level_cluster_halo2 const *level_cluster = fog_halo2_cluster(cluster->cluster_index);
		long sky_index = NONE;
		long sky_tag_index;
		boolean has_sheets = FALSE;
		boolean no_fog = FALSE;

		if (!level_cluster)
			continue;
		sky_tag_index = fog_halo2_cluster_choose_sky(level_cluster, &sky_index);
		if (level_cluster->fog_entry_index != NONE)
		{
			struct fog_entry_halo2 const *fog_entry = cluster->ramped_entry_index != NONE ?
				&ramped_entries[cluster->ramped_entry_index] : fog_halo2_entry_at_index(level_cluster->fog_entry_index);

			if (fog_entry)
			{
				real fog_weight =
					fog_halo2_pin(1.0f - cluster->distance / fog_halo2_blend_distance(fog_entry->blend_distance), 0.0f, 1.0f);

				if (cluster->cluster_index == view_cluster_index)
					result->flags = fog_entry->flags;
				if (fog_weight > 0.0f)
				{
					fog_halo2_accumulator_add_values(&first_sum, fog_entry->first_layer_color, fog_entry->first_layer_amount,
						fog_entry->first_layer_start, fog_entry->first_layer_end, fog_weight);
					fog_halo2_accumulator_add_values(&second_sum, fog_entry->second_layer_color, fog_entry->second_layer_amount,
						fog_entry->second_layer_start, fog_entry->second_layer_end, fog_weight);
					fog_halo2_accumulator_add_values(&plane_sum, fog_entry->plane_blend_color, fog_entry->plane_blend_amount,
						fog_entry->plane_blend_offset, fog_entry->plane_blend_weight, fog_weight);
					if (fog_entry->sheets.maximum_amount > 0.0f && fog_entry->sheets.tag_index != NONE)
					{
						fog_halo2_accumulate_sheet_settings(&fog_entry->sheets, fog_weight, &sheets_sum);
						if (cluster->cluster_index == view_cluster_index || fog_weight > chosen_sheets_weight)
						{
							chosen_sheets_tag = fog_entry->sheets.tag_index;
							chosen_sheets_weight = fog_weight;
						}
						has_sheets = TRUE;
					}
					if (fog_entry->gamma_weight > 0.0f)
					{
						fog_halo2_gamma_add(&gamma_sum, fog_entry->gamma_weight, fog_entry->brightness_threshold,
							fog_entry->bloom_strength, fog_entry->gamma, fog_weight);
					}
				}
			}
			else
			{
				no_fog = TRUE;
			}
		}
		else if (sky_tag_index != NONE)
		{
			struct sky_halo2 const *sky = fog_halo2_tag(sky_tag_index);
			real sky_weight = sky ?
				fog_halo2_pin(1.0f - cluster->distance / fog_halo2_blend_distance(sky->fog_blend_distance), 0.0f, 1.0f) : 0.0f;

			if (sky_weight > 0.0f)
			{
				struct fog_accumulator_halo2 sky_first, sky_second, sky_third;
				struct fog_sheet_settings_halo2 const *sky_sheets;

				fog_halo2_sky_for_direction(sky_tag_index, view_direction, &sky_first, &sky_second, &sky_third);
				fog_halo2_accumulator_add_average(&first_sum, &sky_first, sky_weight);
				fog_halo2_accumulator_add_average(&second_sum, &sky_second, sky_weight);
				fog_halo2_accumulator_add_average(&third_sum, &sky_third, sky_weight);
				plane_sum.weight += sky_weight;
				if (sky->fog_sheets.count > 0 &&
					(sky_sheets = TAG_BLOCK_HALO2_GET(&sky->fog_sheets, 0, struct fog_sheet_settings_halo2)) != NULL &&
					sky_sheets->tag_index != NONE && sky_sheets->maximum_amount > 0.0f)
				{
					fog_halo2_accumulate_sheet_settings(sky_sheets, sky_weight, &sheets_sum);
					if (cluster->cluster_index == view_cluster_index || sky_weight > chosen_sheets_weight)
					{
						chosen_sheets_tag = sky_sheets->tag_index;
						chosen_sheets_weight = sky_weight;
					}
					has_sheets = TRUE;
				}
				if (sky->gamma_weight > 0.0f)
				{
					fog_halo2_gamma_add(&gamma_sum, sky->gamma_weight, sky->brightness_threshold, sky->bloom_strength,
						sky->gamma, sky_weight);
				}
			}
		}
		else
		{
			no_fog = TRUE;
		}
		if (no_fog)
		{
			/* clear clusters add weight without fog (twice for sheets, as K) */
			real clear_weight = 1.0f - cluster->distance / fog_halo2_default_blend_distance;

			if (clear_weight < 0.0f)
				clear_weight = 0.0f;
			first_sum.weight += clear_weight;
			second_sum.weight += clear_weight;
			plane_sum.weight += clear_weight;
			third_sum.weight += clear_weight;
			sheets_sum.weight += clear_weight;
		}
		if (!has_sheets)
		{
			real no_sheets_weight = 1.0f - cluster->distance / fog_halo2_default_blend_distance;

			if (no_sheets_weight < 0.0f)
				no_sheets_weight = 0.0f;
			sheets_sum.weight += no_sheets_weight;
		}
	}
	if (first_sum.weight > 0.0f && first_sum.intensity > 0.0f)
	{
		fog_halo2_average(&first_sum, result->first_layer_color, &result->first_layer_amount, &result->first_layer_start,
			&result->first_layer_end);
	}
	if (second_sum.weight > 0.0f && second_sum.intensity > 0.0f)
	{
		fog_halo2_average(&second_sum, result->second_layer_color, &result->second_layer_amount, &result->second_layer_start,
			&result->second_layer_end);
	}
	if (plane_sum.weight > 0.0f && plane_sum.intensity > 0.0f)
	{
		fog_halo2_average(&plane_sum, result->plane_blend_color, &result->plane_blend_amount, &result->plane_blend_offset,
			&result->plane_blend_weight);
	}
	if (third_sum.weight > 0.0f && third_sum.intensity > 0.0f)
		fog_halo2_average(&third_sum, result->third_layer_color, &result->third_layer_amount, NULL, NULL);
	if (chosen_sheets_tag != NONE && sheets_sum.weight > 0.0f && sheets_sum.maximum_amount > 0.0f)
	{
		real scale = 1.0f / sheets_sum.weight;
		long i;

		result->sheets_tag_index = chosen_sheets_tag;
		for (i = 0; i < 3; i++)
		{
			result->sheet_color[i] = sheets_sum.color[i] * scale;
			result->secondary_sheet_color[i] = sheets_sum.secondary_color[i] * scale;
		}
		result->minimum_sheet_amount = sheets_sum.minimum_amount * scale;
		result->maximum_sheet_amount = sheets_sum.maximum_amount * scale;
		result->sheet_start_distance = sheets_sum.start_distance * scale;
		result->sheet_end_distance = sheets_sum.end_distance * scale;
	}
	if (gamma_sum.total_weight > 0.0f)
	{
		real scale = 1.0f / gamma_sum.total_weight;

		result->gamma_weight =
			fog_halo2_pin((1.0f - gamma_sum.remaining_weight) * gamma_sum.weighted_gamma_weight * scale, 0.0f, 1.0f);
		result->brightness_threshold = fog_halo2_pin(gamma_sum.weighted_brightness_threshold * scale, 0.0f, 1.0f);
		result->bloom_strength = fog_halo2_pin(gamma_sum.weighted_bloom_strength * scale, 0.0f, 1.0f);
		result->target_gamma = gamma_sum.weighted_gamma * scale;
	}
}

/* K fog_state_find_plane (fog_plane_lookup.cpp @retail 0x12fea0): the plane
fog around the viewer; TRUE for a fog filling the whole cluster */
static boolean fog_halo2_find_plane(
	struct fog_state_halo2 *fog,
	long cluster_index,
	real const *point,
	real const *view_direction)
{
	struct structure_bsp_render_halo2 const *bsp = fog_halo2_structure();
	struct level_cluster_halo2 const *cluster = fog_halo2_cluster(cluster_index);
	boolean fills_cluster = FALSE;
	long fog_tag_index = NONE;
	boolean found = FALSE;
	real blend;

	memcpy(fog->plane, view_direction, 3 * sizeof(real));
	fog->plane[3] = fog->plane[2] * point[2] + fog->plane[1] * point[1] + point[0] * fog->plane[0];
	if (cluster && cluster->fog_plane_index != NONE)
	{
		struct bsp_fog_plane_halo2 const *bsp_plane =
			TAG_BLOCK_HALO2_GET(&bsp->fog_planes, (unsigned char)cluster->fog_plane_index, struct bsp_fog_plane_halo2);
		struct planar_fog_entry_halo2 const *planar_fog = bsp_plane ? fog_halo2_planar_fog_entry(bsp_plane->planar_fog_index) : NULL;

		if (planar_fog)
		{
			fog_tag_index = planar_fog->tag_index;
			memcpy(fog->plane, bsp_plane->plane, sizeof(fog->plane));
			fog->has_plane = TRUE;
			found = TRUE;
		}
	}
	else if (cluster && cluster->fog_reference != NONE && !((unsigned char)cluster->fog_reference & FOG_HALO2_REFERENCE_PLANE_FLAG))
	{
		struct planar_fog_entry_halo2 const *planar_fog =
			fog_halo2_planar_fog_entry(cluster->fog_reference & FOG_HALO2_REFERENCE_INDEX_MASK);

		if (planar_fog)
		{
			fog_tag_index = planar_fog->tag_index;
			fills_cluster = TRUE;
			found = TRUE;
		}
	}
	if (found && fog_tag_index != NONE)
	{
		struct plane_fog_definition_halo2 const *definition = fog_halo2_tag(fog_tag_index);
		boolean viewer_inside = fills_cluster;

		fog->uses_fallback_fade = TRUE;
		if (fog->has_plane)
		{
			real signed_distance = fog->plane[2] * point[2];

			signed_distance += fog->plane[1] * point[1];
			signed_distance += point[0] * fog->plane[0];
			signed_distance -= fog->plane[3];
			if (signed_distance < 0.0f)
				viewer_inside = TRUE;
		}
		if (definition && !(definition->flags & FOG_HALO2_PLANE_IS_IGNORED_FLAG) &&
			!((definition->flags & FOG_HALO2_PLANE_ONLY_FROM_INSIDE_FLAG) && !viewer_inside))
		{
			fog->plane_tag_index = fog_tag_index;
			memcpy(fog->plane_color, definition->color, sizeof(fog->plane_color));
			fog->plane_full_distance = definition->full_distance;
			fog->plane_full_depth = definition->full_depth;
			fog->plane_amount = definition->amount;
			fog->fade_start_distance = definition->fade_start_distance;
			fog->fade_end_distance = definition->fade_end_distance;
			fog->height_offset_scale = fog_halo2_pin(definition->height_offset_scale, -1.0f, 1.0f);
			if (!fog->has_plane)
			{
				memcpy(fog->plane, view_direction, 3 * sizeof(real));
				fog->plane[3] = fog->plane_full_distance > fog->plane_full_depth ? fog->plane_full_distance : fog->plane_full_depth;
				fog->has_plane = TRUE;
			}
			if (definition->fade_end_distance > definition->fade_start_distance)
				fog->uses_fallback_fade = FALSE;
		}
	}
	blend = fog->plane_blend_weight;
	if (blend > 0.0f)
	{
		long i;

		for (i = 0; i < 3; i++)
			fog->plane_color[i] += (fog->plane_blend_color[i] - fog->plane_color[i]) * blend;
		fog->plane_amount += (fog->plane_blend_amount - fog->plane_amount) * blend;
		fog->has_plane = TRUE;
	}
	return fills_cluster;
}

/* K cluster_contains_fog (resource_requests.cpp @retail 0x16e210), without
the all-clusters override (K's debug flag, off) */
static boolean fog_halo2_cluster_contains_fog(
	long cluster_index,
	long fog_tag_index)
{
	struct structure_bsp_render_halo2 const *bsp = fog_halo2_structure();
	struct level_cluster_halo2 const *cluster;
	long reference, palette_index;
	struct planar_fog_entry_halo2 const *planar_fog;

	if (!scenario_halo2_get() || !bsp || cluster_index == NONE || !(cluster = fog_halo2_cluster(cluster_index)))
		return FALSE;
	reference = (unsigned char)cluster->fog_reference;
	if ((signed char)reference == NONE)
		return FALSE;
	if (fog_tag_index == NONE)
		return TRUE;
	if (reference & FOG_HALO2_REFERENCE_PLANE_FLAG)
	{
		struct bsp_fog_plane_halo2 const *plane =
			TAG_BLOCK_HALO2_GET(&bsp->fog_planes, reference & FOG_HALO2_REFERENCE_INDEX_MASK, struct bsp_fog_plane_halo2);

		palette_index = plane ? plane->planar_fog_index : NONE;
	}
	else
	{
		palette_index = reference & FOG_HALO2_REFERENCE_INDEX_MASK;
	}
	planar_fog = palette_index != NONE ? fog_halo2_planar_fog_entry(palette_index) : NULL;
	return planar_fog && planar_fog->tag_index == fog_tag_index;
}

/* K FOG_LAYER_VALIDATE */
static void fog_halo2_layer_validate(
	real *color,
	real *amount,
	real *start,
	real *end)
{
	if (*amount > FOG_HALO2_NEARLY_ZERO)
	{
		real minimum_end_distance;

		color[0] = fog_halo2_pin(color[0], 0.0f, 1.0f);
		color[1] = fog_halo2_pin(color[1], 0.0f, 1.0f);
		color[2] = fog_halo2_pin(color[2], 0.0f, 1.0f);
		minimum_end_distance = *start + FOG_HALO2_NEARLY_ZERO;
		*end = minimum_end_distance > *end ? minimum_end_distance : *end;
		if (*amount > FOG_HALO2_NEARLY_ONE)
			*amount = 1.0f;
	}
	else
	{
		*amount = 0.0f;
	}
	if (*amount == 0.0f)
	{
		color[0] = color[1] = color[2] = 0.0f;
		*start = 0.0f;
		*end = 0.0f;
	}
}

/* K fog_state_validate_layers (fog_state.cpp @retail 0x1301c0) */
static void fog_halo2_validate_layers(
	struct fog_state_halo2 *fog)
{
	if (fog->flags & FOG_HALO2_WITHOUT_FIRST_LAYER_FLAG)
		fog->first_layer_amount = 0.0f;
	if (fog->flags & FOG_HALO2_WITHOUT_SECOND_LAYER_FLAG)
		fog->second_layer_amount = 0.0f;
	if (fog->flags & FOG_HALO2_WITHOUT_PLANE_FOG_FLAG)
		fog->plane_amount = 0.0f;
	fog_halo2_layer_validate(fog->first_layer_color, &fog->first_layer_amount, &fog->first_layer_start, &fog->first_layer_end);
	fog_halo2_layer_validate(fog->second_layer_color, &fog->second_layer_amount, &fog->second_layer_start,
		&fog->second_layer_end);
	if (fog->plane_amount > FOG_HALO2_NEARLY_ZERO)
	{
		fog->plane_color[0] = fog_halo2_pin(fog->plane_color[0], 0.0f, 1.0f);
		fog->plane_color[1] = fog_halo2_pin(fog->plane_color[1], 0.0f, 1.0f);
		fog->plane_color[2] = fog_halo2_pin(fog->plane_color[2], 0.0f, 1.0f);
		fog->plane_full_distance = FOG_HALO2_NEARLY_ZERO > fog->plane_full_distance ? FOG_HALO2_NEARLY_ZERO : fog->plane_full_distance;
		fog->plane_full_depth = FOG_HALO2_NEARLY_ZERO > fog->plane_full_depth ? FOG_HALO2_NEARLY_ZERO : fog->plane_full_depth;
		if (!fog->uses_fallback_fade)
		{
			fog->fade_end_distance = FOG_HALO2_NEARLY_ZERO > fog->fade_end_distance ? FOG_HALO2_NEARLY_ZERO : fog->fade_end_distance;
			fog->fade_start_distance = fog->fade_end_distance * FOG_HALO2_FADE_START_FRACTION;
		}
		if (fog->plane_amount > FOG_HALO2_NEARLY_ONE)
			fog->plane_amount = 1.0f;
	}
	else
	{
		fog->plane_amount = 0.0f;
	}
	if (fog->plane_amount == 0.0f)
	{
		fog->plane_color[0] = fog->plane_color[1] = fog->plane_color[2] = 0.0f;
		fog->plane_full_distance = 0.0f;
		fog->plane_full_depth = 0.0f;
		fog->fade_start_distance = 0.0f;
		fog->fade_end_distance = 0.0f;
	}
	if (fog->third_layer_amount > FOG_HALO2_NEARLY_ZERO)
	{
		fog->third_layer_color[0] = fog_halo2_pin(fog->third_layer_color[0], 0.0f, 1.0f);
		fog->third_layer_color[1] = fog_halo2_pin(fog->third_layer_color[1], 0.0f, 1.0f);
		fog->third_layer_color[2] = fog_halo2_pin(fog->third_layer_color[2], 0.0f, 1.0f);
		if (fog->third_layer_amount > FOG_HALO2_NEARLY_ONE)
			fog->third_layer_amount = 1.0f;
	}
	else
	{
		fog->third_layer_amount = 0.0f;
	}
	if (fog->third_layer_amount == 0.0f)
		fog->third_layer_color[0] = fog->third_layer_color[1] = fog->third_layer_color[2] = 0.0f;
}

/* K fog_pin_unit */
static real fog_halo2_pin_unit(
	real value)
{
	value = fog_halo2_pin(value, 0.0f, 1.0f);
	if (value < FOG_HALO2_NEARLY_ZERO)
		value = 0.0f;
	else if (value > FOG_HALO2_NEARLY_ONE)
		value = 1.0f;
	return value;
}

/* K fog_state_blend_by_plane_depth (fog_state.cpp @retail 0x1305d0) */
static void fog_halo2_blend_by_plane_depth(
	real const *point,
	long cluster_index,
	struct fog_state_halo2 *fog,
	boolean fills_cluster)
{
	real plane_opacity;

	if (fog->plane_amount > 0.0f)
	{
		real minimum_fade_end;

		if (fills_cluster)
		{
			fog->plane_distance = 0.0f - fog->plane_full_depth;
			fog->plane_viewer_depth = 1.0f;
		}
		else
		{
			fog->plane_distance = point[0] * fog->plane[0] + fog->plane[1] * point[1] + fog->plane[2] * point[2] - fog->plane[3];
			fog->plane_viewer_depth = fog_halo2_pin_unit(0.0f - fog->plane_distance / fog->plane_full_depth);
			fog->plane_start_distance = 0.0f - (fog->height_offset_scale / fog->plane_full_distance) *
				(0.0f > fog->plane_distance ? 0.0f : fog->plane_distance);
			if (0.0f > fog->plane_distance && !fog_halo2_cluster_contains_fog(cluster_index, fog->plane_tag_index))
			{
				fog->plane_distance = 0.0f;
				fog->plane_viewer_depth = 0.0f;
				fog->plane_start_distance = 0.0f;
			}
		}
		if (fog->plane_tag_index != NONE)
		{
			struct plane_fog_definition_halo2 const *tag = fog_halo2_tag(fog->plane_tag_index);
			struct plane_fog_sheets_halo2 const *definition = tag && tag->sheets.count > 0 ?
				TAG_BLOCK_HALO2_GET(&tag->sheets, 0, struct plane_fog_sheets_halo2) : NULL;

			if (definition)
			{
				real threshold = fog_halo2_pin(definition->depth_threshold, 0.0f, FOG_HALO2_NEARLY_ONE);
				real blend = fog_halo2_pin((fog->plane_viewer_depth - threshold) / (1.0f - threshold), 0.0f, 1.0f);

				if (blend > 0.0f)
				{
					long i;

					for (i = 0; i < 3; i++)
					{
						fog->sheet_color[i] += (definition->color[i] - fog->sheet_color[i]) * blend;
						fog->secondary_sheet_color[i] += (definition->secondary_color[i] - fog->secondary_sheet_color[i]) * blend;
					}
					fog->minimum_sheet_amount += (definition->minimum_amount - fog->minimum_sheet_amount) * blend;
					fog->maximum_sheet_amount += (definition->maximum_amount - fog->maximum_sheet_amount) * blend;
					fog->sheet_start_distance += (definition->start_distance - fog->sheet_start_distance) * blend;
					fog->sheet_end_distance += (definition->end_distance - fog->sheet_end_distance) * blend;
					if (fog->sheets_tag_index == NONE)
						fog->sheets_tag_index = definition->tag_index;
				}
			}
		}
		fog->plane_start_distance += fog->plane_blend_weight * fog->plane_blend_offset;
		if (fog->uses_fallback_fade)
		{
			fog->fade_end_distance = FOG_HALO2_FALLBACK_FADE_END;
			fog->fade_start_distance = FOG_HALO2_FALLBACK_FADE_START;
		}
		fog->fade_start_distance = fog->fade_start_distance > 0.0f ? fog->fade_start_distance : 0.0f;
		minimum_fade_end = fog->fade_start_distance + FOG_HALO2_NEARLY_ZERO;
		fog->fade_end_distance = fog->fade_end_distance > minimum_fade_end ? fog->fade_end_distance : minimum_fade_end;
		if (fog->first_layer_amount > 0.0f || fog->second_layer_amount > 0.0f)
		{
			fog->layers_fraction = fog_halo2_pin_unit((fog->plane_distance - fog->fade_start_distance) /
				(fog->fade_end_distance - fog->fade_start_distance));
		}
		else
		{
			fog->layers_fraction = 0.0f;
		}
	}
	else
	{
		fog->layers_fraction = 1.0f;
	}
	plane_opacity = fog_halo2_pin(fog->plane_viewer_depth * fog->plane_amount, 0.0f, 1.0f);
	if (fog->plane_viewer_depth > 0.0f)
	{
		real third_layer_weight = fog_halo2_pin(fog->third_layer_amount, 0.0f, 1.0f);
		real plane_transmission = 1.0f - plane_opacity;
		long i;

		third_layer_weight = fog_halo2_pin(plane_transmission, 0.0f, 1.0f) * third_layer_weight;
		for (i = 0; i < 3; i++)
		{
			fog->flat_color[i] =
				fog_halo2_pin(fog->plane_color[i] * plane_opacity + fog->third_layer_color[i] * third_layer_weight, 0.0f, 1.0f);
		}
		fog->flat_amount = fog_halo2_pin_unit(1.0f - fog_halo2_pin(plane_transmission, 0.0f, 1.0f) *
			fog_halo2_pin(1.0f - fog->third_layer_amount, 0.0f, 1.0f));
	}
	else
	{
		real third_layer_weight = fog_halo2_pin(fog->third_layer_amount, 0.0f, 1.0f);
		long i;

		for (i = 0; i < 3; i++)
			fog->flat_color[i] = fog_halo2_pin(fog->third_layer_color[i] * third_layer_weight, 0.0f, 1.0f);
		fog->flat_amount = fog_halo2_pin_unit(fog->third_layer_amount);
	}
}

/* K fog_state_validate_sheets (fog_state.cpp @retail 0x130bb0) */
static void fog_halo2_validate_sheets(
	struct fog_state_halo2 *fog)
{
	if (fog->sheets_tag_index != NONE && fog->maximum_sheet_amount > FOG_HALO2_NEARLY_ZERO &&
		fog->sheet_end_distance > FOG_HALO2_NEARLY_ZERO)
	{
		real nearest_end_distance;
		long i;

		for (i = 0; i < 3; i++)
		{
			fog->sheet_color[i] = fog_halo2_pin(fog->sheet_color[i], 0.0f, 1.0f);
			fog->secondary_sheet_color[i] = fog_halo2_pin(fog->secondary_sheet_color[i], 0.0f, 1.0f);
		}
		fog->minimum_sheet_amount = fog_halo2_pin(fog->minimum_sheet_amount, 0.0f, 1.0f);
		fog->maximum_sheet_amount = fog_halo2_pin(fog->maximum_sheet_amount, fog->minimum_sheet_amount, 1.0f);
		nearest_end_distance = fog->sheet_start_distance + FOG_HALO2_NEARLY_ZERO;
		fog->sheet_end_distance = nearest_end_distance > fog->sheet_end_distance ? nearest_end_distance : fog->sheet_end_distance;
		if (fog->maximum_sheet_amount > FOG_HALO2_NEARLY_ONE)
			fog->maximum_sheet_amount = 1.0f;
	}
	else
	{
		fog->maximum_sheet_amount = 0.0f;
	}
	if (fog->maximum_sheet_amount == 0.0f)
	{
		memset(fog->sheet_color, 0, sizeof(fog->sheet_color));
		memset(fog->secondary_sheet_color, 0, sizeof(fog->secondary_sheet_color));
		fog->minimum_sheet_amount = 0.0f;
		fog->maximum_sheet_amount = 0.0f;
		fog->sheet_start_distance = 0.0f;
		fog->sheet_end_distance = 0.0f;
	}
}

static void fog_halo2_move_plane_to_layer(
	struct fog_state_halo2 *fog,
	real *color,
	real *amount,
	real *start,
	real *end)
{
	memcpy(color, fog->plane_color, 3 * sizeof(real));
	*amount = fog->plane_amount;
	*start = fog->plane_start_distance;
	*end = fog->plane_full_distance;
}

/* K fog_state_choose_mode (fog_state.cpp @retail 0x130de0) */
static long fog_halo2_choose_mode(
	struct fog_state_halo2 *fog)
{
	long result;

	if (fog->plane_amount > 0.0f)
		result = _fog_mode_halo2_plane;
	else if (fog->first_layer_amount > 0.0f || fog->second_layer_amount > 0.0f)
		result = _fog_mode_halo2_layers;
	else if (fog->third_layer_amount > 0.0f)
		result = _fog_mode_halo2_flat;
	else
		result = _fog_mode_halo2_none;
	if (result == _fog_mode_halo2_plane && fog->plane_viewer_depth == 1.0f && fog->layers_fraction == 0.0f)
	{
		if (fog->first_layer_amount == 0.0f)
		{
			result = _fog_mode_halo2_plane_as_first_layer;
			fog_halo2_move_plane_to_layer(fog, fog->first_layer_color, &fog->first_layer_amount, &fog->first_layer_start,
				&fog->first_layer_end);
		}
		else if (fog->second_layer_amount == 0.0f)
		{
			result = _fog_mode_halo2_plane_as_second_layer;
			fog_halo2_move_plane_to_layer(fog, fog->second_layer_color, &fog->second_layer_amount, &fog->second_layer_start,
				&fog->second_layer_end);
		}
		else if (fog->plane_amount == 1.0f)
		{
			real opaque_distance = fog->plane_full_distance > fog->plane_full_depth ? fog->plane_full_distance : fog->plane_full_depth;

			if (fog->first_layer_start >= opaque_distance)
			{
				result = _fog_mode_halo2_plane_as_first_layer;
				fog_halo2_move_plane_to_layer(fog, fog->first_layer_color, &fog->first_layer_amount, &fog->first_layer_start,
					&fog->first_layer_end);
			}
			else if (fog->second_layer_start >= opaque_distance)
			{
				result = _fog_mode_halo2_plane_as_second_layer;
				fog_halo2_move_plane_to_layer(fog, fog->second_layer_color, &fog->second_layer_amount, &fog->second_layer_start,
					&fog->second_layer_end);
			}
		}
		if (result != _fog_mode_halo2_plane)
		{
			fog->plane_amount = 0.0f;
			fog->plane_viewer_depth = 0.0f;
			fog->layers_fraction = 1.0f;
		}
	}
	return result;
}

/* K s_fog_tag_flags: bit 0 of a plane tag, bit 1 of a sheet tag */
static unsigned char fog_halo2_tag_flags(
	long tag_index)
{
	unsigned char const *bytes = fog_halo2_tag(tag_index);

	return bytes ? bytes[0] : 0;
}

/* ---------- public code */

/* K fog_state_compute_for_view (fog_view_state.cpp @retail 0x12e5e0) */
void fog_halo2_compute_for_view(
	long cluster_index,
	struct fog_state_halo2 *fog,
	real const *position,
	real const *view_direction,
	boolean has_sky,
	boolean enabled)
{
	memset(fog, 0, sizeof(*fog));
	fog->sheets_tag_index = NONE;
	fog->plane_tag_index = NONE;
	fog->is_sky_visible = (unsigned char)has_sky;
	if (fog_halo2_structure() && scenario_halo2_get() && cluster_index != NONE && enabled &&
		cluster_index >= 0 && cluster_index < FOG_HALO2_CLUSTER_LIMIT)
	{
		boolean fills_cluster;
		long mode;

		fog_halo2_blend_clusters(cluster_index, position, view_direction, fog);
		fills_cluster = fog_halo2_find_plane(fog, cluster_index, position, view_direction);
		fog_halo2_validate_layers(fog);
		fog_halo2_blend_by_plane_depth(position, cluster_index, fog, fills_cluster);
		fog_halo2_validate_sheets(fog);
		mode = fog_halo2_choose_mode(fog);
		fog->fog_mode = mode;
		if (has_sky)
		{
			if (fog->flat_amount < 1.0f)
			{
				fog->is_sky_visible = TRUE;
				fog->covers_sky = fog->flat_amount > 0.0f;
			}
			else
			{
				fog->is_sky_visible = FALSE;
				memcpy(fog->background_color, fog->flat_color, sizeof(fog->background_color));
				fog->third_layer_amount = 1.0f;
			}
		}
		else if (fog->plane_amount == 0.0f)
		{
			if (fog->first_layer_amount == 1.0f && (fog->second_layer_amount == 0.0f || fog->first_layer_priority == 1.0f))
			{
				memcpy(fog->background_color, fog->first_layer_color, sizeof(fog->background_color));
				fog->far_clip_distance = fog->first_layer_end;
				fog->has_far_clip = TRUE;
			}
			else if (fog->second_layer_amount == 1.0f && (fog->first_layer_amount == 0.0f || fog->first_layer_priority == 0.0f))
			{
				memcpy(fog->background_color, fog->second_layer_color, sizeof(fog->background_color));
				fog->far_clip_distance = fog->second_layer_end;
				fog->has_far_clip = TRUE;
			}
			else if (fog->first_layer_amount == 1.0f || fog->second_layer_amount == 1.0f)
			{
				real second_cover = (1.0f - fog->first_layer_priority) * fog->second_layer_amount;
				real first_cover = fog->first_layer_priority * fog->first_layer_amount;
				real first_share = (1.0f - second_cover) * fog->first_layer_amount;
				real second_share = (1.0f - first_cover) * fog->second_layer_amount;
				long i;

				for (i = 0; i < 3; i++)
				{
					fog->background_color[i] = fog_halo2_pin(first_share * fog->first_layer_color[i] +
						fog->second_layer_color[i] * second_share, 0.0f, 1.0f);
				}
				fog->far_clip_distance = fog->first_layer_end > fog->second_layer_end ? fog->first_layer_end : fog->second_layer_end;
				fog->has_far_clip = TRUE;
			}
		}
		if (mode == _fog_mode_halo2_plane && fog->plane_tag_index != NONE && fog->plane_viewer_depth == 0.0f &&
			fog->layers_fraction == 0.0f && (fog_halo2_tag_flags(fog->plane_tag_index) & 1))
		{
			fog->draws_layers_with_plane = TRUE;
		}
		if (fog->sheets_tag_index != NONE)
			fog->draws_sheets_early = (fog_halo2_tag_flags(fog->sheets_tag_index) & 2) != 0;
		fog_halo2_gamma_weight = fog->gamma_weight;
		fog_halo2_gamma = fog->target_gamma;
	}
	if (shaders_halo2_debug() & 16384)
	{
		platform_log("halo2 engine: fog screen pass %d (0 none, 1 layers, 2 flat)", (int)fog_halo2_screen_pass(fog));
		platform_log("halo2 engine: fog cluster %d mode %d sky %d/%d layers %.3f (%.3f %.3f %.3f) %.2f..%.2f / %.3f "
			"(%.3f %.3f %.3f) %.2f..%.2f third %.3f flat %.3f plane %.3f depth %.3f fraction %.3f gamma %.3f->%.3f "
			"bloom %.3f threshold %.3f sheets %08lx",
			(int)cluster_index, (int)fog->fog_mode, (int)has_sky, (int)fog->is_sky_visible, fog->first_layer_amount,
			fog->first_layer_color[0], fog->first_layer_color[1], fog->first_layer_color[2], fog->first_layer_start,
			fog->first_layer_end, fog->second_layer_amount, fog->second_layer_color[0], fog->second_layer_color[1],
			fog->second_layer_color[2], fog->second_layer_start, fog->second_layer_end, fog->third_layer_amount,
			fog->flat_amount, fog->plane_amount, fog->plane_viewer_depth, fog->layers_fraction, fog->gamma_weight,
			fog->target_gamma, fog->bloom_strength, fog->brightness_threshold, (unsigned long)fog->sheets_tag_index);
		platform_log("halo2 engine: fog plane %08lx (%.3f %.3f %.3f %.3f) color (%.3f %.3f %.3f) full %.2f depth %.2f "
			"start %.2f distance %.2f fade %.2f..%.2f fallback %d with layers %d blend %.3f/%.3f clip %d %.1f background "
			"(%.3f %.3f %.3f) flags %lx",
			(unsigned long)fog->plane_tag_index, fog->plane[0], fog->plane[1], fog->plane[2], fog->plane[3], fog->plane_color[0],
			fog->plane_color[1], fog->plane_color[2], fog->plane_full_distance, fog->plane_full_depth, fog->plane_start_distance,
			fog->plane_distance, fog->fade_start_distance, fog->fade_end_distance, (int)fog->uses_fallback_fade,
			(int)fog->draws_layers_with_plane, fog->plane_blend_amount, fog->plane_blend_weight, (int)fog->has_far_clip,
			fog->far_clip_distance, fog->background_color[0], fog->background_color[1], fog->background_color[2],
			(unsigned long)fog->flags);
	}
}

/* K pack_color3f (color_packing.cpp @retail): each channel times 255,
rounded, as x8r8g8b8 with the top byte 0 */
unsigned long fog_halo2_pack_color3f(
	real const *color)
{
	unsigned long pixel = 0;
	long i;

	for (i = 0; i < 3; i++)
		pixel |= ((unsigned long)(long)lrintf(color[i] * 255.0f) & 0xFF) << (16 - 8 * i);
	return pixel;
}

/* K fog_set_shader_constants (fullscreen_passes.cpp @retail 0x25a10): the
fog's ranges, amounts and plane in six vertex shader rows from
k_fog_first_register (-84), and the device's fog color the first layer's.
Not yet: layered_fog_update (the sheets' drift) */
void fog_halo2_set_shader_constants(
	struct fog_state_halo2 const *settings,
	real const *position,
	real const *direction)
{
	real constants[RASTERIZER_HALO2_FOG_REGISTER_COUNT * 4];
	real dot = position[0] * direction[0] + position[1] * direction[1] + position[2] * direction[2];
	real first_span = settings->first_layer_end - settings->first_layer_start;
	real first_scale = 1.0f / (FOG_HALO2_NEARLY_ZERO > first_span ? FOG_HALO2_NEARLY_ZERO : first_span);
	real second_span = settings->second_layer_end - settings->second_layer_start;
	real second_scale = 1.0f / (FOG_HALO2_NEARLY_ZERO > second_span ? FOG_HALO2_NEARLY_ZERO : second_span);
	real distance_scale = 1.0f /
		(FOG_HALO2_NEARLY_ZERO > settings->plane_full_distance ? FOG_HALO2_NEARLY_ZERO : settings->plane_full_distance);
	real depth_scale = 1.0f / (FOG_HALO2_NEARLY_ZERO > settings->plane_full_depth ? FOG_HALO2_NEARLY_ZERO : settings->plane_full_depth);
	real fade;

	/* (K k_real_epsilon is 0.0001, the same as k_fog_nearly_zero) */
	constants[0] = direction[0] * first_scale;
	constants[1] = direction[1] * first_scale;
	constants[2] = direction[2] * first_scale;
	constants[3] = 0.0f - (settings->first_layer_start + dot) * first_scale;
	constants[4] = 0.0f - settings->plane[0] * depth_scale;
	constants[5] = 0.0f - settings->plane[1] * depth_scale;
	constants[6] = 0.0f - settings->plane[2] * depth_scale;
	constants[7] = settings->plane[3] * depth_scale;
	constants[8] = direction[0] * distance_scale;
	constants[9] = direction[1] * distance_scale;
	constants[10] = direction[2] * distance_scale;
	constants[11] = 0.0f - (settings->plane_start_distance + dot) * distance_scale;
	fade = 0.0f - settings->plane_distance * depth_scale;
	constants[12] = fade < 0.0f ? 0.0f : (fade > 1.0f ? 1.0f : fade);
	constants[13] = 0.0f;
	constants[14] = settings->first_layer_amount;
	constants[15] = settings->plane_amount;
	constants[16] = direction[0] * second_scale;
	constants[17] = direction[1] * second_scale;
	constants[18] = direction[2] * second_scale;
	constants[19] = 0.0f - (dot + settings->second_layer_start) * second_scale;
	constants[20] = settings->second_layer_amount;
	constants[21] = 0.0f;
	constants[22] = 0.0f;
	constants[23] = 0.0f;
	D3DDevice_SetVertexShaderConstant(RASTERIZER_HALO2_CONSTANT_FOG, constants, RASTERIZER_HALO2_FOG_REGISTER_COUNT);
	D3DDevice_SetRenderState(D3DRS_FOGCOLOR, fog_halo2_pack_color3f(settings->first_layer_color));
}

/* K cluster_contains_fog (@retail 0x16e210) for the other passes (the
particles' planar fog by their system's cluster) */
boolean fog_halo2_cluster_has_fog(
	long cluster_index,
	long fog_tag_index)
{
	return fog_halo2_cluster_contains_fog(cluster_index, fog_tag_index);
}

/* K fog_set_vertex_constants (render_device.cpp @retail 0x25ca0): the
fog's fourth row (K _vertex_constant_fog, -81), its plane amount 0 unless
enabled */
void fog_halo2_set_vertex_constants(
	struct fog_state_halo2 const *settings,
	boolean enabled)
{
	real constants[4];
	real value = 0.0f - settings->plane_distance *
		(1.0f / (FOG_HALO2_NEARLY_ZERO > settings->plane_full_depth ? FOG_HALO2_NEARLY_ZERO : settings->plane_full_depth));

	constants[0] = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
	constants[1] = 0.0f;
	constants[2] = settings->first_layer_amount;
	constants[3] = enabled ? settings->plane_amount : 0.0f;
	D3DDevice_SetVertexShaderConstant(RASTERIZER_HALO2_CONSTANT_FOG + 3, constants, 1);
}

/* K fog_layers_draw's choice (fullscreen_passes.cpp @retail 0x25d50): the
screen pass a view's fog asks for (drawn by fullscreen_passes_halo2.c's
fullscreen_halo2_fog_layers_draw); the flat pass (fog_flat_begin) only
with a flat amount */
long fog_halo2_screen_pass(
	struct fog_state_halo2 const *fog)
{
	if (fog->fog_mode == _fog_mode_halo2_layers || fog->fog_mode == _fog_mode_halo2_plane_as_first_layer ||
		fog->fog_mode == _fog_mode_halo2_plane_as_second_layer || fog->draws_layers_with_plane)
	{
		return _fog_screen_pass_halo2_layers;
	}
	if ((fog->fog_mode == _fog_mode_halo2_flat || fog->fog_mode == _fog_mode_halo2_plane) && fog->flat_amount > 0.0f)
		return _fog_screen_pass_halo2_flat;
	return _fog_screen_pass_halo2_none;
}

/* K g_fog_gamma_weight and g_fog_gamma: the last view's */
void fog_halo2_gamma_get(
	real *weight,
	real *gamma)
{
	*weight = fog_halo2_gamma_weight;
	*gamma = fog_halo2_gamma;
}

void fog_halo2_dispose(
	void)
{
	fog_halo2_gamma_weight = 0.0f;
	fog_halo2_gamma = 0.0f;
}

#endif
