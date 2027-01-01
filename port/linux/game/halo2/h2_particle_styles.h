/*
H2_PARTICLE_STYLES.H

(port) Halo 2's particles' looks over their lives, which this engine's
particle tags have no fields for: their size, alpha and colour sampled at
H2_PARTICLE_STYLE_SAMPLES points of their lives, kept in the particle tag's
reserved bytes (a 'h2fx' mark at 0x6C - no Halo CE tag has one, so every CE
particle draws exactly as before). Written by the Halo 2 level builder
(h2_effects.c), read by the renderer (render_particles.c) for each particle
it draws. Only drawing: nothing the game state, the network or a save
sees.

The quality tier (HALO_H2_EFFECTS: "full", "capped", "off"; full on every
platform, the Vita too - capped is a measurement's only): capped draws a Halo 2 particle no bigger than
H2_PARTICLE_STYLE_CAPPED_SCREEN of the screen's height across (the
overdraw of a big smoke cloud close up) and the level builder caps each
emitter's count and its sprite sheets' size (h2_effects.c).
*/

#ifndef __H2_PARTICLE_STYLES_H
#define __H2_PARTICLE_STYLES_H
#pragma once

/* ---------- constants */

enum
{
	H2_PARTICLE_STYLE_SAMPLES = 8,

	H2_PARTICLE_STYLE_SCALE = 1 << 0,     /* its size over its life */
	H2_PARTICLE_STYLE_ALPHA = 1 << 1,     /* its alpha over its life */
	H2_PARTICLE_STYLE_COLOR = 1 << 2,     /* its colour over its life */
	H2_PARTICLE_STYLE_MOTION = 1 << 3,    /* Halo 2's particle physics: gravity and drag (not the point physics') */
	H2_PARTICLE_STYLE_TINT = 1 << 4,      /* Halo 2's additive tint: "white stays white" - its colour drawn toward white by the weight */
	H2_PARTICLE_STYLE_VERTICAL = 1 << 5,  /* its bitmap authored vertically: drawn along its direction by its height (an oriented one) */
	H2_PARTICLE_STYLE_GROWS = 1 << 6,     /* its size grows from little over its life (a muzzle flash): drawn by its size, alpha and colour over its life whatever its blend */

	H2_PARTICLE_STYLE_LAYERS = 1 << 7,    /* (a Halo 3 particle brighter than white) drawn several times over itself */
	H2_PARTICLE_STYLE_BEAM = 1 << 8,      /* a piece of a beam: drawn in the level's depth in first person too, so it ends at what it hits */

	H2_PARTICLE_STYLE_TIER_FULL = 0,
	H2_PARTICLE_STYLE_TIER_CAPPED,

	/* an effect's particles entry made from a Halo 2 emitter (h2_effects.c)
	carries the emitter's emission shape at its unused06a and this mark at
	its unused078[0]: effects.c places the particle by the shape */
	H2_EFFECT_SHAPE_MARK = ('h' << 24) | ('2' << 16) | ('s' << 8) | 'h',
	H2_EFFECT_ACCELERATION_MARK = ('h' << 24) | ('2' << 16) | ('a' << 8) | 'c',   /* (an event's unused018: h2_effects.c, effects.c) */
	H3_EFFECT_SCREEN_MARK = ('h' << 24) | ('3' << 16) | ('s' << 8) | 'e',   /* (and with a Halo 3 screen effect: its first and count) */
	H2_EMISSION_SHAPE_SPRAYER = 0,
	H2_EMISSION_SHAPE_DISC = 1,
	H2_EMISSION_SHAPE_GLOBE = 2,
	H2_EMISSION_SHAPE_IMPLODE = 3,
	H2_EMISSION_SHAPE_TUBE = 4,
	H2_EMISSION_SHAPE_HALO = 5,
	H2_EMISSION_SHAPE_IMPACT_CONTOUR = 6,
	H2_EMISSION_SHAPE_IMPACT_AREA = 7,
	H2_EMISSION_SHAPE_DEBRIS = 8,
	H2_EMISSION_SHAPE_LINE = 9,
	H2_EMISSION_SHAPE_CUSTOM_POINTS = 10,
};

/* (capped: the largest a Halo 2 particle is drawn, a fraction of the
screen's height) */
#define H2_PARTICLE_STYLE_CAPPED_SCREEN 0.6f

/* ---------- structures */

struct h2_particle_style
{
	unsigned long flags;
	float scale[H2_PARTICLE_STYLE_SAMPLES];     /* of its radius, 0..1 */
	float alpha[H2_PARTICLE_STYLE_SAMPLES];     /* 0..1 */
	float color[H2_PARTICLE_STYLE_SAMPLES][3];  /* 0..1, times its tint */
	float gravity;                              /* (motion) of the world's: 1 falls, -0.3 rises */
	float drag;                                 /* (motion) its velocity's loss a second; (a beam's piece, which has none) how far along the beam its middle is */
	float tint_white;                           /* (tint) how far its colour goes toward white, 0..1 */
	float sort_bias;                            /* Halo 2's particle system's sort bias (-10..10: negative nearer), world units */
	unsigned char stretch_side;                 /* (Halo 3's) its sprite stretched over its life: 1 along its u, 2 along its v, 0 not */
	float stretch[H2_PARTICLE_STYLE_SAMPLES];   /* (stretch_side) how many times, 1 as it is */
	float edge_fade[2];                         /* (Halo 3's) seen edge on, degrees: nothing of it to the second, whole the first past that; 0 and 0 never faded */
	float motion_blur;                          /* (Halo 3's) drawn out along its direction by its flight in a frame times this (its motion blur
	                                               translation scale); 0 not */
	unsigned char acceleration;                 /* (Halo 3's, motion) its self acceleration: h3_particle_acceleration_add's number; 0 none */
};

/* a Halo 3 particle's self acceleration (its emitter's property: world units a second squared): a vector between
two ends by a function of the particle. The function's value is kept sampled over its input (0..1) at its range
input's 0 and 1 (its value is linear in its range input); what each input is, is one of H3_PARTICLE_INPUT_*.
The level builder (h3_effects.inc) adds each to the level's table and writes its number in the particle's style;
particles.c's motion hook (h2_particle_style_motion) asks for a particle's by its age and its own random numbers.
Only the level's own table: cleared with each level made */
enum
{
	H3_PARTICLE_ACCELERATION_SAMPLES = 32,
	H3_PARTICLE_ACCELERATIONS = 255,

	H3_PARTICLE_INPUT_AGE = 0,      /* the particle's age over its life, 0..1 */
	H3_PARTICLE_INPUT_RANDOM,       /* a random number of the particle's own, 0..1, the same all its life */
	H3_PARTICLE_INPUT_HELD,         /* not known as it flies: held at a half */
};

struct h3_particle_acceleration
{
	float from[3], to[3];
	unsigned char input, range;             /* (H3_PARTICLE_INPUT_*) */
	unsigned char input_number, range_number;   /* (the function's input numbers: two randoms of one number are one) */
	unsigned char local;                    /* its particle system's coordinates are its effect's own, not the world's */
	float low[H3_PARTICLE_ACCELERATION_SAMPLES], high[H3_PARTICLE_ACCELERATION_SAMPLES];
};

void h3_particle_accelerations_clear(void);
/* its number in the table (one like it already there: that one's); 0 when the table is full */
unsigned char h3_particle_acceleration_add(struct h3_particle_acceleration const *acceleration);
/* the acceleration of a particle of that number at age (0..1 of its life), seed its own number (the same all its
life): the first end turned toward the second by the function's value times the angle between them - past the second
for a value over 1 -, its length from the first's to the second's by the value. *local (not NULL): whether it is
in its effect's own coordinates. FALSE none of that number */
int h3_particle_acceleration(unsigned char number, float age, unsigned long seed, float acceleration[3], int *local);
/* (h2_particle_draw.c) the same for the particle whose translational velocity this is, added to it for dt seconds */
void h3_particle_accelerate(unsigned char number, float velocity[3], float dt);
/* (h2_particle_draw.c; a test's, HALO_H3_FX_ACCEL_LOG=2) the log's line for a particle with none */
void h3_particle_motion_log(float const velocity[3], float dt);

/* a Halo 2 particle's attached particle system (its prt3's "attached
particle systems": the rocket's fallout sparks' flint, debris' smoke
trails), made a particle tag of its own by h2_effects.c and kept in the
parent's tag: particles.c emits it from each live particle at rate a tick,
flying from the particle along its velocity within cone at velocity[0..1]
world units a second, radius[0..1] across */
struct h2_particle_child
{
	long definition_index;      /* the child's particle tag, NONE */
	float rate;                 /* children a tick (fractions accumulate) */
	float velocity[2];
	float cone;                 /* radians, the half angle */
	float radius[2];
};

/* a particle's attached systems past its first (Halo 2 makes them all:
particle_emitter_spawn_at_point, kirklandsig/halo2-decompiled 3768648
src/effects/particle_spawning.cpp:93-117, @0x247fd0): kept in the level's table by
the parent's tag, at most H2_PARTICLE_CHILDREN_EACH a parent with its first */
enum
{
	H2_PARTICLE_CHILDREN_EACH = 6,
	H2_PARTICLE_MORE_CHILDREN = 64,
};

/* a Halo 2 effect event's acceleration (its 0x28 block's, 0x14 each): the
push the effect's object takes at its location each update the event is on
(effects.c's effect_h2_acceleration). The level's table holds them, each
event's in a row; the event's unused018 has H2_EFFECT_ACCELERATION_MARK,
its first and its count */
struct h2_effect_acceleration
{
	short location;             /* this engine's effect's location */
	short h2_event;             /* (the Halo 2 event's index, a log's) */
	float acceleration;         /* times the object's acceleration scale: a velocity change, world units a second */
	float inner_cone, outer_cone;   /* as the tag has them */
};

enum
{
	H2_EFFECT_ACCELERATIONS = 512,
};

/* ---------- prototypes */

/* the level's table of more children emptied (a make's start); one added
(FALSE: full, or the parent has its most); a parent's, in order: how many */
void h2_particle_more_children_clear(void);
int h2_particle_more_children_add(long parent_definition_index, struct h2_particle_child const *child);
int h2_particle_more_children(long parent_definition_index, struct h2_particle_child *children, int maximum);
/* the level's accelerations (its make's: h2_effects.c) */
void h2_effect_accelerations_set(struct h2_effect_acceleration const *entries, long count);
/* an event's n-th acceleration (data: its unused018) - FALSE past its last,
or no Halo 2 event's */
int h2_effect_acceleration_entry(void const *data, int n, short *location, float *acceleration, float *inner_cone, float *outer_cone,
	short *h2_event);

/* the child written into a parent's tag (after its style); read back:
whether it has one, and its values */
void h2_particle_style_child_write(void *definition, struct h2_particle_child const *child);
int h2_particle_style_child(void const *definition, struct h2_particle_child *child);
/* a child was ever written into a definition (a made Halo
2 level's): until then no definition has one - particles.c asks this before
its per-particle child test (a lookup, a definition and this call each) */
extern int h2_particle_children_written;
/* a style (its mark) was ever written into a definition:
until then none has one - particles.c asks this before its per-particle
motion call */
extern int h2_particle_styles_written;

/* a Halo 2 particle model's mesh (its tag's reserved34 points at it, the
level builder's h2_effects.c): drawn for the particle in place of its
sprite (render_sprite.c's build_sprite_mesh). After the header: its models
(index start and count, a short each: a particle draws one), its vertices
(x, y, z, u, v: floats; u and v of its sprite's bounds), its indices
(shorts, a triangle list) */
struct h2_particle_mesh
{
	unsigned short model_count;
	unsigned short vertex_count;
	unsigned short index_count;
	unsigned short pad;
};

/* the particle tag's mesh, NULL none (a sprite) */
struct h2_particle_mesh const *h2_particle_style_mesh(void const *definition);

/* the style packed into a particle tag's reserved bytes (definition: a
struct particle_definition, 0x164 bytes) */
void h2_particle_style_write(void *definition, struct h2_particle_style const *style);
/* (render_particles.c, a Halo 3 level's particle about to be drawn) its motion blur: the next h2_particle_style_stretch
draws it out along its direction by its flight in a frame (velocity world units a second) against its drawn length (its
radius, times drawn over unscaled: what the minimum pixel size made of it) */
void h3_particle_motion_set(void const *definition, float const velocity[3], float radius, float drawn, float unscaled);

/* whether the particle tag has a style; then its scale, fade and colour
for a particle at age_fraction (0..1) of its life: scale and fade
multiplied, colour (in, the particle's) multiplied. pixels: its drawn
diameter in pixels (the cap's), screen_height the view's */
int h2_particle_style_apply(void const *definition, float age_fraction, float *scale, float *fade,
	float color_rgb[3], float pixels, float screen_height);

/* whether a Halo 2 particle's sprite is authored vertically: an oriented
one (parallel or perpendicular to its direction) is turned a quarter, its
height along the direction (render_particles.c) */
int h2_particle_style_vertical(void const *definition);

/* whether it is a piece of a beam (render_particles.c), and how far along
the beam its middle is (along NULL: not asked) */
int h2_particle_style_beam(void const *definition, float *along);

/* whether a Halo 2 particle grows from little over its life (h2_particle_life_style draws it by its life whatever its
blend) */
int h2_particle_style_grows(void const *definition);

/* a particle's sprite's stretch at its age, along its u and its v: 1 and 1 for any but a Halo 3 one with an aspect ratio */
void h2_particle_style_stretch(void const *definition, float age, float lifespan, float stretch[3]);

/* the angles a particle fades between as it is seen edge on (its style's edge_fade), degrees: gone at from, whole at to;
FALSE for one that does not */
int h2_particle_style_edge(void const *definition, float *from, float *to);

/* how many times over itself a particle's sprite is drawn (a Halo 3 flash's light past white, in a frame that holds it):
written into its tag after its style, 1 for any other */
void h2_particle_style_layers_write(void *definition, long layers, int soft, int both_sides);
long h2_particle_style_layers(void const *definition);

/* whether a particle's mesh is drawn from both its sides (Halo 3's bubble shield's hexagons, seen from within as well) */
int h2_particle_style_both_sides(void const *definition);

/* how far towards the eye, a share of the way from at to eye, a soft particle (Halo 3's depth fade) is drawn, as much
smaller: by its radius, so that a wall or floor it touches does not cut it straight across - but never past a surface
between it and the eye. 0 for any other */
float h2_particle_style_nearer(void const *definition, float radius, float const *at, float const *eye);
/* (h2_particle_draw.c) that share of the way from at to eye, or less: short of the first surface of the level or its
still objects on it */
float h2_particle_nearer_unblocked(float share, float const *at, float const *eye);

/* a Halo 2 particle's sort bias (its particle system's: render_particles.c
draws its group as if that much farther from the camera, a negative one
nearer - an explosion's fire over its own smoke); 0 none or not Halo 2's */
float h2_particle_style_sort_bias(void const *definition);

/* (particles.c, a free particle's physics) a Halo 2 particle's own
movement: its velocity (world units a second) changed for dt seconds;
FALSE for a particle without (this engine's point physics alone). velocity
is a particle datum's translational velocity, every caller's: a Halo 3
particle's self acceleration is found from the particle it belongs to */
int h2_particle_style_motion(void const *definition, float velocity[3], float dt);

/* ---------- Halo 2's particle physics (pmov): its motion rules

kirklandsig/halo2-decompiled 3768648, src/effects/particle_motion_rules.cpp: the
emitter's particle physics tag lists rules that particle_apply_motion_rules
(0x2ba3a0) runs over its particles each update, in the tag's order:
- gravity and drag (0x2b8e10, :473): the world's gravity times a scale, then
  the velocity and the spin each lose their drag's share a second (at most
  all of it);
- collisions (0x2b9060, :552): a hit with the level takes friction's share
  of the velocity along the surface and of the spin, and gives back bounce's
  share of the velocity toward it; a floor (normal z over 0.8) lets a slow
  particle rest;
- flocking (0x2b9b10, :365) and wind (0x2ba100, :236): no multiplayer level
  or early campaign level uses them (left out: the rule does nothing here).
A rule's properties are positional (gravity scale, drag, spin drag;
friction, bounce), each a function of the particle's inputs as its other
properties are (src/effects/particle_properties.cpp:39). The level builder
(h2_effects.c) adds each emitter's set to the level's table and binds its
particle tag to it; particles.c's hooks run it (h2_particle_draw.c).
HALO_H2_PARTICLE_MOTION=old: gravity and drag alone, as before */
enum
{
	H2_PARTICLE_MOTION_SAMPLES = 8,         /* a varying property's samples over its input */
	H2_PARTICLE_MOTION_RULES = 4,           /* a set's most */
	H2_PARTICLE_MOTION_PROPERTIES = 3,      /* a kept rule's most (gravity and drag's) */
	H2_PARTICLE_MOTION_SETS = 160,
	H2_PARTICLE_MOTION_VARYING = 320,       /* the level's varying properties' samples */
	H2_PARTICLE_MOTION_TAGS = 4096,         /* particle tags bound, from the first */

	H2_PARTICLE_RULE_GRAVITY_AND_DRAG = 0,
	H2_PARTICLE_RULE_COLLISIONS = 1,
	H2_PARTICLE_RULE_FLOCKING = 2,
	H2_PARTICLE_RULE_WIND = 3,

	/* (the tag's collision flags, particle_motion_rules.cpp:196) */
	H2_PARTICLE_HITS_TEST = 1 << 0,
	H2_PARTICLE_HITS_STRUCTURE = 1 << 1,
	H2_PARTICLE_HITS_FOG_PLANES = 1 << 2,
	H2_PARTICLE_HITS_SCENERY = 1 << 3,

	/* (a property's input, e_particle_input: particle_properties.h) */
	H2_PARTICLE_INPUT_AGE = 0,
	H2_PARTICLE_INPUT_RANDOM_0 = 2,
	H2_PARTICLE_INPUT_RANDOM_1 = 3,
	H2_PARTICLE_INPUT_EFFECT_A = 9,
	H2_PARTICLE_INPUT_EFFECT_B = 10,
	H2_PARTICLE_INPUT_RANDOM_2 = 14,
	H2_PARTICLE_INPUT_RANDOM_3 = 15,
	H2_PARTICLE_INPUT_NONE = 255,           /* (a modifier's: none) */

	H2_PARTICLE_MODIFIER_ADD = 1,
	H2_PARTICLE_MODIFIER_MULTIPLY = 2,
};

/* a rule's property: its value a constant, or sampled over its input at its range input's 0 and 1 (varying: the
table's samples' number plus one, 0 a constant); then added to or multiplied by its modifier's input */
struct h2_particle_property
{
	unsigned char input, range, modifier, modifier_input;
	unsigned char same;                     /* (the rule's constant mask's bit: the same for every particle) */
	unsigned short varying;
	float value;
};

struct h2_particle_rule
{
	unsigned char kind, count;
	struct h2_particle_property properties[H2_PARTICLE_MOTION_PROPERTIES];
};

struct h2_particle_motion
{
	unsigned long collision_mode;           /* H2_PARTICLE_HITS_* */
	unsigned char count;
	struct h2_particle_rule rules[H2_PARTICLE_MOTION_RULES];
};

/* whether h2_effects.c wrote the particle tag (its style's mark) */
int h2_particle_marked(void const *definition);
/* the level's table, cleared as a level's effects are made */
void h2_particle_motions_clear(void);
/* a varying property's samples added: its number plus one (struct h2_particle_property's varying), 0 the table full */
unsigned short h2_particle_motion_samples_add(float const low[H2_PARTICLE_MOTION_SAMPLES], float const high[H2_PARTICLE_MOTION_SAMPLES]);
/* a set's number in the table (one like it there: that one's), 0 the table full */
unsigned short h2_particle_motion_add(struct h2_particle_motion const *motion);
/* a particle tag (its index) moved by a set; the set of one, 0 none */
void h2_particle_motion_bind(long tag_index, unsigned short number);
unsigned short h2_particle_motion_of(long tag_index);
/* the set's gravity and drag for dt seconds on a particle at age (0..1 of its life), seed its own number: its velocity
(world units a second) and its spin (spin NULL: none) */
void h2_particle_motion_apply(unsigned short number, float age, unsigned long seed, float velocity[3], float *spin, float dt);
/* whether the set has a collision rule; then its friction and bounce (its constant properties alone - the others none,
as Halo 2's) and its collision flags */
int h2_particle_motion_collision(unsigned short number, float age, unsigned long seed, float *friction, float *bounce,
	unsigned long *collision_mode);
/* HALO_H2_PARTICLE_MOTION=old: the motion before the rules (gravity and drag alone, this engine's point physics') */
int h2_particle_motion_old(void);

/* the quality tier (HALO_H2_EFFECTS; the platform's) */
short h2_particle_style_tier(void);

/* (HALO_H2_EFFECTS_SIZE, tests) Halo 2's sizes times this, 1 */
float h2_particle_style_size_scale(void);

#endif /* __H2_PARTICLE_STYLES_H */
