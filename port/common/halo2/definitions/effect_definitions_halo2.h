/*
EFFECT_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
effect tags. An effect ('effe') is a timed list of events at named markers;
an event's parts play sounds and make lights, decals, objects and damage,
and its particle systems feed a sprite particle ('prt3') or a particle
model ('PRTM') from emitters whose particles the motion rules ('pmov')
move. The weather ('weat') ties wind, falling particles and fog banks
together; a structure's palette names it for its clusters.

Kirk's notice (K/include/effects/effects.h):
	An effect plays a sequence of events at named markers. Events can push
	an object, create parts such as lights and decals, draw beams and start
	particle systems that outlive the event. A marker gives a position and
	orientation. An effect turns each marker it finds into a location. A tag
	holds the settings for one kind of effect.
Kirk's notice (K/include/rendering/weather_particles.h):
	The weather tag supplies wind, particles and drifting fog. Each player
	sees a separate slice of the particles and tracks the fog layers from
	their own camera.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/effects/effects.h (the effect, its events, parts, accelerations
and particle-system definitions), K/include/effects/particle_records.h
(the emitter definition), K/include/effects/particle_properties.h (a
property), K/include/effects/particle_tag_views.h (the sprite and model
particles, the prefix the game reads), K/src/effects/
particle_motion_rules.cpp (the motion rules),
K/include/rendering/weather_particles.h (the weather, its particle volumes
and fog banks), K/include/maps/structure_geometry.h and
K/include/main/globals.h (a structure's weather palette and exclusions),
K/src/rendering/view_projection_and_weather.cpp (s_sphere_plane_volume).
Kirk's count and pointer pairs are blocks here; his bit fields are bit
numbers.

Ours, found on the Xbox and MCC maps (tools/test_halo2_effects.py checks
every tag of these groups on both): an effect's root ends at 0x30; a
particle system definition is 0x38 and an emitter 0xB8 on both; a weather's
particle volume names its bitmap with a whole tag reference at +0 (Kirk's
unknown00 is its group).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __EFFECT_DEFINITIONS_HALO2_H
#define __EFFECT_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define EFFECT_HALO2_GROUP_TAG 0x65666665UL            /* 'effe' */
#define PARTICLE_HALO2_GROUP_TAG 0x70727433UL          /* 'prt3' */
#define PARTICLE_MODEL_HALO2_GROUP_TAG 0x5052544DUL    /* 'PRTM' */
#define PARTICLE_PHYSICS_HALO2_GROUP_TAG 0x706D6F76UL  /* 'pmov' */
#define WEATHER_HALO2_GROUP_TAG 0x77656174UL           /* 'weat' */
#define DECAL_HALO2_GROUP_TAG 0x64656361UL             /* 'deca' */
#define CONTRAIL_HALO2_GROUP_TAG 0x636F6E74UL          /* 'cont' */
#define LIGHT_HALO2_GROUP_TAG 0x6C696768UL             /* 'ligh' */
#define LENS_FLARE_HALO2_GROUP_TAG 0x6C656E73UL        /* 'lens' */
#define LIGHT_VOLUME_HALO2_GROUP_TAG 0x4D475332UL      /* 'MGS2' */
#define MATERIAL_EFFECTS_HALO2_GROUP_TAG 0x666F6F74UL  /* 'foot' */
#define DAMAGE_EFFECT_HALO2_GROUP_TAG 0x6A707421UL     /* 'jpt!' */
#define BITMAP_HALO2_GROUP_TAG 0x6269746DUL            /* 'bitm' */

enum
{
	/* K effects.h */
	EFFECT_HALO2_LOCATION_LIMIT = 32, /* marker names in a tag */
	EFFECT_HALO2_PARTICLE_SYSTEM_SLOT_LIMIT = 16,
	EFFECT_HALO2_MARKERS_PER_LOCATION_LIMIT = 16,
	/* K weather_particles.h */
	WEATHER_HALO2_LAYER_COUNT = 3,
	/* K structure's k_weather_palette_limit (render_lights_shadows_sky.cpp) */
	WEATHER_HALO2_PALETTE_LIMIT = 16,
	/* K view_projection_and_weather.cpp _weather_particle_line */
	_weather_particle_halo2_line = 2,
};

/* K e_effect_placement: the water test of a part or a system */
enum
{
	_effect_placement_halo2_anywhere = 0,
	_effect_placement_halo2_above_water,
	_effect_placement_halo2_under_water,
	_effect_placement_halo2_nowhere,
};

/* K e_effect_biped_mode */
enum
{
	_effect_biped_mode_halo2_any = 0,
	_effect_biped_mode_halo2_not_dead,
	_effect_biped_mode_halo2_only_dead,
};

/* K e_effect_location_mode */
enum
{
	_effect_location_halo2_third_person = 0,
	_effect_location_halo2_first_person,
	_effect_location_halo2_third_person_only,
	_effect_location_halo2_any,
};

/* K s_effect_definition's flags */
enum
{
	_effect_definition_halo2_ends_when_inactive_bit = 0,
	_effect_definition_halo2_advances_on_creation_bit,
	_effect_definition_halo2_is_deterministic_bit,
	_effect_definition_halo2_takes_light_color_first_bit,
	_effect_definition_halo2_takes_light_color_second_bit,
	_effect_definition_halo2_has_liquid_parts_bit,
};

/* K s_effect_part's flags */
enum
{
	_effect_part_halo2_faces_down_bit = 0,
	_effect_part_halo2_seeks_free_space_bit,
	_effect_part_halo2_is_detached_bit,
	_effect_part_halo2_always_places_decal_bit = 4,
};

/* K effects.h _effect_scales_*: what scale_a (a_scales) and scale_b
(b_scales) multiply in a part */
enum
{
	_effect_scales_halo2_velocity_lower_bit = 0,
	_effect_scales_halo2_velocity_range_bit,
	_effect_scales_halo2_cone_angle_bit,
	_effect_scales_halo2_spin_lower_bit,
	_effect_scales_halo2_spin_range_bit,
	_effect_scales_halo2_part_bit,
};

/* K s_effect_particle_system_definition's flags */
enum
{
	_effect_particle_system_halo2_stops_on_first_expiry_bit = 0,
	_effect_particle_system_halo2_persists_offscreen_bit,
	_effect_particle_system_halo2_recycles_particles_bit,
	_effect_particle_system_halo2_is_disabled_bit,
	_effect_particle_system_halo2_inherits_velocity_bit,
	_effect_particle_system_halo2_is_hidden_bit,
	_effect_particle_system_halo2_draws_when_zoomed_bit,
	_effect_particle_system_halo2_spreads_births_bit,
	_effect_particle_system_halo2_recycles_while_visible_bit,
	_effect_particle_system_halo2_ignores_cluster_visibility_bit,
};

/* K particle_records.h: the coordinate system (_particle_world_space; any
other moves the particles with their emitter) and the emitter's shapes */
enum
{
	_particle_halo2_world_space = 0,

	_particle_emitter_shape_halo2_point = 0,
	_particle_emitter_shape_halo2_ring_outward,
	_particle_emitter_shape_halo2_sphere_outward,
	_particle_emitter_shape_halo2_sphere_inward,
	_particle_emitter_shape_halo2_ring_cone,
	_particle_emitter_shape_halo2_sphere_cone,
	_particle_emitter_shape_halo2_area_edge,
	_particle_emitter_shape_halo2_area,
	_particle_emitter_shape_halo2_disc,
	_particle_emitter_shape_halo2_line,

	/* K shared_flags */
	_particle_emitter_halo2_alpha_is_shared_bit = 0,
	_particle_emitter_halo2_color_is_shared_bit,
	_particle_emitter_halo2_scale_is_shared_bit,
};

/* K e_particle_input: the inputs of a property, and the bits of the
masks */
enum
{
	_particle_input_halo2_age = 0,
	_particle_input_halo2_system_age_at_birth,
	_particle_input_halo2_random_0,
	_particle_input_halo2_random_1,
	_particle_input_halo2_system_age,
	_particle_input_halo2_system_random_0,
	_particle_input_halo2_system_random_1,
	_particle_input_halo2_distance_fade,
	_particle_input_halo2_game_time,
	_particle_input_halo2_effect_scale_a,
	_particle_input_halo2_effect_scale_b,
	_particle_input_halo2_rotation,
	_particle_input_halo2_rotation_along_view,
	_particle_input_halo2_rotation_across_view,
	_particle_input_halo2_random_2,
	_particle_input_halo2_random_3,
	_particle_input_halo2_location_random,
	PARTICLE_INPUT_HALO2_COUNT,

	/* K particle_properties.h's masks */
	PARTICLE_INPUTS_HALO2_OF_PARTICLE = 0xF80F,
	PARTICLE_INPUTS_HALO2_SHARED = 0x107F0,
	PARTICLE_INPUTS_HALO2_ALL = 0x1FFFF,
	PARTICLE_INPUTS_HALO2_OF_SYSTEM = 0x670,
	PARTICLE_INPUTS_HALO2_OF_LOCATION = 0x13080,

	/* K e_particle_modifier */
	_particle_modifier_halo2_none = 0,
	_particle_modifier_halo2_add,
	_particle_modifier_halo2_multiply,
};

/* K particle_tag_views.h: the sprite particle's flags the game reads (the
low ones) and s_interface_definition's (both tags) */
enum
{
	_particle_halo2_flips_horizontally_bit = 1,
	_particle_halo2_flips_vertically_bit = 2,
	_particle_halo2_stops_at_last_frame_bit = 3,
	_particle_halo2_random_sequence_bit = 4,
	_particle_halo2_without_frame_blend_bit = 5,
	_particle_halo2_uses_light_color_bit = 7,
	_particle_halo2_uses_surface_color_bit = 8,
	_particle_halo2_dies_at_rest_bit = 9,
	_particle_halo2_dies_on_surface_bit = 10,
	_particle_halo2_dies_on_fog_plane_bit = 11,
	_particle_halo2_quarter_turn_bit = 13,
	_particle_halo2_uses_first_material_variant_bit = 14,
	_particle_halo2_fixed_quad_bit = 16,
};

/* K e_particle_motion_rule */
enum
{
	_particle_motion_rule_halo2_gravity_and_drag = 0,
	_particle_motion_rule_halo2_collisions,
	_particle_motion_rule_halo2_flocking,
	_particle_motion_rule_halo2_wind,
};

/* ---------- structures: effects (K effects.h) */

/* K s_effect_part: a sound, light, decal, object or damage at a marker */
struct effect_part_halo2
{
	short create_in; /* K e_effect_placement */
	short create_in_mode; /* K e_effect_biped_mode */
	short location; /* the marker name's index, NONE skips the part */
	unsigned short flags; /* _effect_part_halo2_*_bit */
	unsigned long base_group_tag;
	struct tag_reference_halo2 type; /* its group and tag */
	struct real_bounds_halo2 velocity; /* launch speeds, a decal's trace lengths */
	real velocity_cone_angle; /* radians */
	struct real_bounds_halo2 angular_velocity;
	struct real_bounds_halo2 radius;
	unsigned long a_scales; /* _effect_scales_halo2_*_bit */
	unsigned long b_scales;
};
HALO2_CHECK_SIZE(struct effect_part_halo2, 0x38);
HALO2_CHECK_OFFSET(struct effect_part_halo2, type, 0xC);
HALO2_CHECK_OFFSET(struct effect_part_halo2, velocity, 0x14);
HALO2_CHECK_OFFSET(struct effect_part_halo2, a_scales, 0x30);

/* K s_effect_acceleration: a push on the effect's object at a marker */
struct effect_acceleration_halo2
{
	short create_in;
	short create_in_mode;
	short location;
	unsigned char unknown06[2];
	real acceleration;
	real inner_cone_angle;
	real outer_cone_angle;
};
HALO2_CHECK_SIZE(struct effect_acceleration_halo2, 0x14);

/* K s_particle_property: a curve (the function's bytes) of one input,
with a second to blend two ranges and a third to modify it */
struct particle_property_halo2
{
	short input_index; /* all three select K e_particle_input */
	short range_index;
	unsigned short modifier; /* _particle_modifier_halo2_* */
	short modifier_index; /* negative: no modifier */
	long function_size; /* the function's data (the render area's tag_function_data_halo2) */
	XPTR(unsigned char) function_address;
};
HALO2_CHECK_SIZE(struct particle_property_halo2, 0x10);
HALO2_CHECK_OFFSET(struct particle_property_halo2, function_size, 0x8);

/* K s_particle_emitter_definition */
struct particle_emitter_definition_halo2
{
	unsigned long motion_rules_group_tag;
	long motion_rules_index; /* pmov, or NONE */
	struct particle_property_halo2 rate; /* particles per 1/30 second */
	struct particle_property_halo2 lifetime; /* seconds */
	struct particle_property_halo2 speed;
	struct particle_property_halo2 rotation_rate; /* degrees per second */
	struct particle_property_halo2 scale;
	struct particle_property_halo2 color;
	struct particle_property_halo2 alpha;
	long shape; /* _particle_emitter_shape_halo2_* */
	struct particle_property_halo2 radius;
	struct particle_property_halo2 angle; /* degrees */
	real offset[3]; /* from the system's place */
	real yaw_offset; /* radians */
	real pitch_offset;
	unsigned long shared_flags; /* _particle_emitter_halo2_*_is_shared_bit */
	unsigned long input_mask; /* the inputs scale, color and alpha need */
};
HALO2_CHECK_SIZE(struct particle_emitter_definition_halo2, 0xB8);
HALO2_CHECK_OFFSET(struct particle_emitter_definition_halo2, rate, 0x8);
HALO2_CHECK_OFFSET(struct particle_emitter_definition_halo2, lifetime, 0x18);
HALO2_CHECK_OFFSET(struct particle_emitter_definition_halo2, scale, 0x48);
HALO2_CHECK_OFFSET(struct particle_emitter_definition_halo2, shape, 0x78);
HALO2_CHECK_OFFSET(struct particle_emitter_definition_halo2, radius, 0x7C);
HALO2_CHECK_OFFSET(struct particle_emitter_definition_halo2, offset, 0x9C);
HALO2_CHECK_OFFSET(struct particle_emitter_definition_halo2, yaw_offset, 0xA8);
HALO2_CHECK_OFFSET(struct particle_emitter_definition_halo2, shared_flags, 0xB0);
HALO2_CHECK_OFFSET(struct particle_emitter_definition_halo2, input_mask, 0xB4);

/* K s_effect_particle_system_definition: a system an effect event, a
particle or a breakable surface owns */
struct effect_particle_system_definition_halo2
{
	unsigned long particle_group_tag;
	long particle_tag_index; /* prt3 or PRTM */
	long location_index; /* the marker name's index, NONE: not made on an effect */
	short coordinate_system; /* _particle_halo2_world_space, else the emitter's */
	short placement; /* K e_effect_placement */
	short create_in_mode; /* K e_effect_biped_mode */
	unsigned short location_mode; /* K e_effect_location_mode */
	short sort_depth_bias; /* a unit sorts as 0.05 world units farther */
	unsigned short flags; /* _effect_particle_system_halo2_*_bit */
	real near_distance;
	real near_fade_range;
	real near_fade_scale;
	real far_distance;
	real far_fade_range;
	real far_fade_scale;
	struct tag_block_halo2 emitters; /* particle_emitter_definition_halo2 */
};
HALO2_CHECK_SIZE(struct effect_particle_system_definition_halo2, 0x38);
HALO2_CHECK_OFFSET(struct effect_particle_system_definition_halo2, location_index, 0x8);
HALO2_CHECK_OFFSET(struct effect_particle_system_definition_halo2, coordinate_system, 0xC);
HALO2_CHECK_OFFSET(struct effect_particle_system_definition_halo2, sort_depth_bias, 0x14);
HALO2_CHECK_OFFSET(struct effect_particle_system_definition_halo2, near_distance, 0x18);
HALO2_CHECK_OFFSET(struct effect_particle_system_definition_halo2, emitters, 0x30);

/* K s_effect_event: one step, its delay and duration drawn in seconds */
struct effect_event_halo2
{
	unsigned char unknown00[4];
	real skip_chance; /* of skipping it when advancing from the one before */
	struct real_bounds_halo2 delay;
	struct real_bounds_halo2 duration;
	struct tag_block_halo2 parts; /* effect_part_halo2 */
	struct tag_block_halo2 beams; /* K s_effect_beam */
	struct tag_block_halo2 accelerations; /* effect_acceleration_halo2 */
	struct tag_block_halo2 particle_systems; /* effect_particle_system_definition_halo2 */
};
HALO2_CHECK_SIZE(struct effect_event_halo2, 0x38);
HALO2_CHECK_OFFSET(struct effect_event_halo2, parts, 0x18);
HALO2_CHECK_OFFSET(struct effect_event_halo2, particle_systems, 0x30);

/* K s_effect_definition: the effect tag */
struct effect_definition_halo2
{
	unsigned long flags; /* _effect_definition_halo2_*_bit */
	short restart_event_index; /* sustained effects loop here (NONE: event 0) */
	short location_flags_low;
	real danger_radius; /* world units, 0: no checkpoint test */
	struct tag_block_halo2 locations; /* string ids, the marker names */
	struct tag_block_halo2 events; /* effect_event_halo2 */
	unsigned long looping_sound_group_tag;
	long looping_sound_tag_index; /* NONE: silence */
	short looping_sound_location; /* a marker name's index */
	short location_flags_high;
	real distance_lower; /* the nearest camera's test (either 0: none) */
	real distance_upper;
};
HALO2_CHECK_SIZE(struct effect_definition_halo2, 0x30);
HALO2_CHECK_OFFSET(struct effect_definition_halo2, locations, 0xC);
HALO2_CHECK_OFFSET(struct effect_definition_halo2, events, 0x14);
HALO2_CHECK_OFFSET(struct effect_definition_halo2, looping_sound_tag_index, 0x20);
HALO2_CHECK_OFFSET(struct effect_definition_halo2, distance_lower, 0x28);

/* ---------- structures: particles (K particle_tag_views.h) */

/* K s_particle_tag_view: the sprite particle (prt3), the prefix the game
reads */
struct particle_definition_halo2
{
	unsigned long flags; /* _particle_halo2_*_bit */
	unsigned short shader_variant;
	unsigned char unknown06[2];
	short first_sequence;
	short sequence_count; /* random picks treat below 1 as 1 */
	unsigned char unknown0c[0x1C - 0xC];
	struct particle_property_halo2 color;
	struct particle_property_halo2 alpha;
	struct particle_property_halo2 size;
	struct particle_property_halo2 angle; /* turns */
	struct particle_property_halo2 frame; /* 0..1 over the sequence */
	struct tag_reference_halo2 impact_effect; /* effe, snd! or foot (found); NONE: none */
	struct tag_reference_halo2 death_effect; /* the same */
	struct tag_block_halo2 marker_names; /* string ids */
	struct tag_block_halo2 particle_systems; /* effect_particle_system_definition_halo2, a child per particle */
	struct tag_block_halo2 shaders; /* the first's template and bitmap (K s_material_shader_data) */
	unsigned char unknown94[4];
	unsigned long input_mask;
	real quad[4]; /* with _particle_halo2_fixed_quad_bit */
	real texture_bounds[4];
};
HALO2_CHECK_SIZE(struct particle_definition_halo2, 0xBC);
HALO2_CHECK_OFFSET(struct particle_definition_halo2, first_sequence, 0x8);
HALO2_CHECK_OFFSET(struct particle_definition_halo2, color, 0x1C);
HALO2_CHECK_OFFSET(struct particle_definition_halo2, size, 0x3C);
HALO2_CHECK_OFFSET(struct particle_definition_halo2, impact_effect, 0x6C);
HALO2_CHECK_OFFSET(struct particle_definition_halo2, marker_names, 0x7C);
HALO2_CHECK_OFFSET(struct particle_definition_halo2, shaders, 0x8C);
HALO2_CHECK_OFFSET(struct particle_definition_halo2, input_mask, 0x98);
HALO2_CHECK_OFFSET(struct particle_definition_halo2, quad, 0x9C);
HALO2_CHECK_OFFSET(struct particle_definition_halo2, texture_bounds, 0xAC);

/* K s_particle_model_definition: the particle model (PRTM), the prefix the
game reads */
struct particle_model_definition_halo2
{
	unsigned long flags;
	long orientation; /* K e_particle_model_orientation */
	unsigned char unknown08[0x18 - 0x8];
	struct tag_reference_halo2 render_shader;
	struct particle_property_halo2 scale_x;
	struct particle_property_halo2 scale_y;
	struct particle_property_halo2 scale_z;
	struct particle_property_halo2 angle;
	struct tag_reference_halo2 impact_effect;
	struct tag_reference_halo2 death_effect;
	struct tag_block_halo2 marker_names;
	struct tag_block_halo2 particle_systems;
	struct tag_block_halo2 spans; /* K s_particle_mesh_span, 8 each */
	unsigned char unknown88[0x94 - 0x88];
	XPTR(unsigned short) indices;
	unsigned char unknown98[4];
	XPTR(void) vertex_stream;
	unsigned char geometry[0x24]; /* the render area's geometry_block_info_halo2 */
	unsigned char unknownc4[0xD8 - 0xC4];
	unsigned long input_mask;
};
HALO2_CHECK_SIZE(struct particle_model_definition_halo2, 0xDC);
HALO2_CHECK_OFFSET(struct particle_model_definition_halo2, scale_x, 0x20);
HALO2_CHECK_OFFSET(struct particle_model_definition_halo2, particle_systems, 0x78);
HALO2_CHECK_OFFSET(struct particle_model_definition_halo2, spans, 0x80);
HALO2_CHECK_OFFSET(struct particle_model_definition_halo2, geometry, 0xA0);
HALO2_CHECK_OFFSET(struct particle_model_definition_halo2, input_mask, 0xD8);

/* K s_particle_motion_parameter */
struct particle_motion_parameter_halo2
{
	long unused;
	struct particle_property_halo2 property;
};
HALO2_CHECK_SIZE(struct particle_motion_parameter_halo2, 0x14);

/* K s_particle_motion_rule: one rule; bit i of constant_mask says property
i is the same for every particle */
struct particle_motion_rule_halo2
{
	unsigned short kind; /* _particle_motion_rule_halo2_* */
	unsigned char unknown02[2];
	struct tag_block_halo2 properties; /* particle_motion_parameter_halo2 (K reads the pointer only, a kind's fixed count) */
	unsigned long constant_mask;
	unsigned long input_mask;
};
HALO2_CHECK_SIZE(struct particle_motion_rule_halo2, 0x14);
HALO2_CHECK_OFFSET(struct particle_motion_rule_halo2, properties, 0x4);

/* K s_particle_motion_rules: the motion rules tag (pmov) */
enum
{
	_particles_halo2_test_collision_bit = 0,
	_particles_halo2_hit_structure_bit,
	_particles_halo2_hit_fog_planes_bit,
	_particles_halo2_hit_scenery_bit,
	_particles_halo2_hit_vehicles_bit,
	_particles_halo2_hit_bipeds_bit,
};
struct particle_motion_rules_halo2
{
	unsigned char unknown00[8];
	unsigned long collision_mode; /* _particles_halo2_*_bit */
	struct tag_block_halo2 rules; /* particle_motion_rule_halo2 */
};
HALO2_CHECK_SIZE(struct particle_motion_rules_halo2, 0x14);

/* ---------- structures: the weather (K weather_particles.h) */

/* K s_weather_layer_motion: a view's drift of its three fog layers */
struct weather_layer_motion_halo2
{
	real fades[WEATHER_HALO2_LAYER_COUNT];
	unsigned char unknown0c[0xC];
	real depths[WEATHER_HALO2_LAYER_COUNT];
	real camera[3];
	real offsets[WEATHER_HALO2_LAYER_COUNT][2];
	real texture_scales[WEATHER_HALO2_LAYER_COUNT];
	real phase;
	unsigned char unknown58[4];
	real gain;
	real weather_fade;
	real jitter[WEATHER_HALO2_LAYER_COUNT][3];
	real maximum_speeds[WEATHER_HALO2_LAYER_COUNT];
};
HALO2_CHECK_SIZE(struct weather_layer_motion_halo2, 0x94);
HALO2_CHECK_OFFSET(struct weather_layer_motion_halo2, offsets, 0x30);
HALO2_CHECK_OFFSET(struct weather_layer_motion_halo2, gain, 0x5C);
HALO2_CHECK_OFFSET(struct weather_layer_motion_halo2, jitter, 0x64);
HALO2_CHECK_OFFSET(struct weather_layer_motion_halo2, maximum_speeds, 0x88);

/* K s_weather_layer_view */
struct weather_layer_view_halo2
{
	real positions[WEATHER_HALO2_LAYER_COUNT][3];
	struct weather_layer_motion_halo2 motion;
};
HALO2_CHECK_SIZE(struct weather_layer_view_halo2, 0xB8);

/* K s_weather_layers: a fog bank; its views are the game's, in the tag */
struct weather_layers_halo2
{
	struct tag_reference_halo2 textures[WEATHER_HALO2_LAYER_COUNT];
	real initial_depth_fractions[WEATHER_HALO2_LAYER_COUNT];
	real velocities[WEATHER_HALO2_LAYER_COUNT][3];
	real texture_scales[WEATHER_HALO2_LAYER_COUNT];
	unsigned char unknown54[0x24];
	real nearest;
	real farthest;
	real ramp_start;
	real ramp_end;
	real strengths[WEATHER_HALO2_LAYER_COUNT];
	unsigned long flags; /* K: cycle 0, reset_depth_fractions 1, scale_by_view_radius 2 */
	real final_color[3];
	unsigned char unknowna4[0x18];
	real inertias[WEATHER_HALO2_LAYER_COUNT];
	struct weather_layer_view_halo2 views[4];
};
HALO2_CHECK_SIZE(struct weather_layers_halo2, 0x3A8);
HALO2_CHECK_OFFSET(struct weather_layers_halo2, ramp_start, 0x80);
HALO2_CHECK_OFFSET(struct weather_layers_halo2, final_color, 0x98);
HALO2_CHECK_OFFSET(struct weather_layers_halo2, views, 0xC8);

/* K s_weather_particle_vertex and s_weather_particle_motion: a particle in
its volume's block (the geometry cache's) */
struct weather_particle_vertex_halo2
{
	real position[3];
	real size;
	unsigned long color;
};
HALO2_CHECK_SIZE(struct weather_particle_vertex_halo2, 0x14);
struct weather_particle_motion_halo2
{
	real velocity[3];
	real jitter_x;
	real jitter_y;
	real jitter_z;
	real wind_divisor;
	real age; /* -1 unused; drawn above 0 */
};
HALO2_CHECK_SIZE(struct weather_particle_motion_halo2, 0x20);

/* K s_weather_particle_block */
struct weather_particle_block_halo2
{
	long count;
	XPTR(struct weather_particle_vertex_halo2) vertices;
	long unknown08;
	XPTR(struct weather_particle_motion_halo2) particles;
};
HALO2_CHECK_SIZE(struct weather_particle_block_halo2, 0x10);

/* K s_weather_particle_volume: points or lines in a box before the camera */
struct weather_particle_volume_halo2
{
	struct tag_reference_halo2 bitmap; /* (K unknown00 its group, bitmap_index) */
	real width;
	real height;
	real depth;
	real exclusion; /* a radius around the camera */
	real maximum_speed;
	real minimum_wind_divisor;
	real maximum_wind_divisor;
	real minimum_size;
	real maximum_size;
	unsigned char unknown2c[4];
	real initial_velocity[3];
	unsigned char unknown3c[4];
	unsigned char geometry[0x24]; /* the render area's geometry_block_info_halo2 */
	struct tag_block_halo2 blocks; /* weather_particle_block_halo2 (the geometry's) */
	short type; /* _weather_particle_halo2_line: lines, else point sprites */
	unsigned char unknown6e[2];
	real first_alpha;
	real second_alpha;
	real trail_length;
	real line_width;
	real elapsed; /* the game's: seconds run, once a view */
	unsigned char unknown84[2];
	unsigned char initialized; /* the game's */
	unsigned char unknown87;
	real unknown88; /* the game's: 1 once initialized, unread */
};
HALO2_CHECK_SIZE(struct weather_particle_volume_halo2, 0x8C);
HALO2_CHECK_OFFSET(struct weather_particle_volume_halo2, width, 0x8);
HALO2_CHECK_OFFSET(struct weather_particle_volume_halo2, maximum_speed, 0x18);
HALO2_CHECK_OFFSET(struct weather_particle_volume_halo2, initial_velocity, 0x30);
HALO2_CHECK_OFFSET(struct weather_particle_volume_halo2, geometry, 0x40);
HALO2_CHECK_OFFSET(struct weather_particle_volume_halo2, blocks, 0x64);
HALO2_CHECK_OFFSET(struct weather_particle_volume_halo2, type, 0x6C);
HALO2_CHECK_OFFSET(struct weather_particle_volume_halo2, elapsed, 0x80);
HALO2_CHECK_OFFSET(struct weather_particle_volume_halo2, initialized, 0x86);

/* K s_weather_wind */
struct weather_wind_halo2
{
	unsigned long unknown00;
	real direction[3];
	real speed_change_rate;
	real speed_minimum;
	real speed_maximum;
	real speed_fraction; /* the game's */
	real velocity[3]; /* the game's: the wind now */
	real base_direction[3];
	real direction_change_rate;
	real magnitude_change_rate;
	unsigned long unknown40;
	real magnitude;
	real direction_scale;
	real first_fraction; /* the game's */
	real second_fraction;
	real magnitude_fraction;
	real first_axis[3];
	real second_axis[3];
	real perturbation[3]; /* the game's: the gust now */
	real jitter_change_rate;
	real jitter_force[3];
	real gravity;
	unsigned char unknown90[8];
	real jitter_step; /* the game's */
};
HALO2_CHECK_SIZE(struct weather_wind_halo2, 0x9C);
HALO2_CHECK_OFFSET(struct weather_wind_halo2, velocity, 0x20);
HALO2_CHECK_OFFSET(struct weather_wind_halo2, magnitude, 0x44);
HALO2_CHECK_OFFSET(struct weather_wind_halo2, first_axis, 0x58);
HALO2_CHECK_OFFSET(struct weather_wind_halo2, perturbation, 0x70);
HALO2_CHECK_OFFSET(struct weather_wind_halo2, jitter_force, 0x80);
HALO2_CHECK_OFFSET(struct weather_wind_halo2, gravity, 0x8C);
HALO2_CHECK_OFFSET(struct weather_wind_halo2, jitter_step, 0x98);

/* K s_weather_definition: the weather tag (weat) */
struct weather_definition_halo2
{
	struct tag_block_halo2 particle_volumes; /* weather_particle_volume_halo2 */
	struct tag_block_halo2 fog_banks; /* weather_layers_halo2 */
	struct weather_wind_halo2 wind;
	real fade_distance; /* the portal distance at which near points fade out */
};
HALO2_CHECK_SIZE(struct weather_definition_halo2, 0xB0);
HALO2_CHECK_OFFSET(struct weather_definition_halo2, wind, 0x10);
HALO2_CHECK_OFFSET(struct weather_definition_halo2, fade_distance, 0xAC);

/* K s_weather_palette_entry: a structure's weather, what falls and the
wind */
struct weather_palette_entry_halo2
{
	unsigned char unknown00[0x20];
	struct tag_reference_halo2 weather; /* weat, or NONE */
	unsigned char unknown28[0x4C - 0x28];
	struct tag_reference_halo2 wind;
	real wind_direction[3];
	real wind_scale;
	unsigned char unknown64[0x88 - 0x64];
};
HALO2_CHECK_SIZE(struct weather_palette_entry_halo2, 0x88);
HALO2_CHECK_OFFSET(struct weather_palette_entry_halo2, weather, 0x20);
HALO2_CHECK_OFFSET(struct weather_palette_entry_halo2, wind, 0x4C);

/* K s_sphere_plane_volume: a dry place (the sphere behind all its planes) */
struct sphere_plane_volume_halo2
{
	real center[3];
	real radius;
	struct tag_block_halo2 planes; /* real_plane3d */
};
HALO2_CHECK_SIZE(struct sphere_plane_volume_halo2, 0x18);

/* K s_structure_bsp_tag's weather fields (globals.h: 0x84..0x94); a
cluster's weather_index is the render area's level_cluster_halo2's */
struct structure_bsp_weather_halo2
{
	struct tag_block_halo2 weathers; /* weather_palette_entry_halo2 */
	struct tag_block_halo2 weather_exclusions; /* sphere_plane_volume_halo2 */
};
HALO2_CHECK_SIZE(struct structure_bsp_weather_halo2, 0x10);
enum
{
	/* the fields' place in K s_structure_bsp_tag */
	STRUCTURE_BSP_HALO2_WEATHER_OFFSET = 0x84,
};

#endif
