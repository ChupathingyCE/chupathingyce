/*
H2D_API.H

port: libh2d, Halo 2's own decompiled code (port/third_party/halo2-decompiled,
the halo2-decompiled project's, GPL-3.0-or-later), called from Halo 2 mode's
units. Only Halo 2 mode's 32-bit Linux build has it (HALO_H2_DECOMP, with
HALO_HALO2); nothing else links it, and console builds never.

Milestone 1: leaf functions only. Each takes tag indexes and plain values and
returns plain values; none sees this engine's world, and the decompilation's
own world (its objects, actors, game time) is a scratch copy the call makes
and drops. Their tags are read through the tag window (h2_tag_window.c): the
player's MCC map's tag data at its own 32-bit addresses, read only, as the
decompilation's code reads tag data (raw pointers in the tags).

Each function is named by its retail address (the decompilation's
"// @retail" marker): its name upstream may change, its address does not.

A function that reaches code libh2d does not have (a trap,
port/third_party/halo2-decompiled/glue/h2d_traps.tsv) logs the retail address
it wanted and returns H2D_TRAPPED, the call undone. Not thread safe: call from
one thread (the game's).

No wchar_t, bool or C++ type crosses this boundary (the decompilation is built
with -fshort-wchar and MSVC layouts, this engine's units are C).
*/

#ifndef __H2D_API_H
#define __H2D_API_H

#if defined(HALO_H2_DECOMP)

enum
{
	H2D_OK = 0,
	H2D_NONE = 1,           /* the function's own "none" (no element, NULL) */
	H2D_TRAPPED = -1,       /* it reached a trap: h2d_last_trap() names it */
	H2D_NOT_ATTACHED = -2,  /* no tag window */
	H2D_BAD_ARGUMENT = -3,  /* an index outside the window's tags or a block */
};

/* a tag instance as the decompilation's table holds it (globals.h
s_tag_instance, 16 bytes): the group, the salted handle, the tag data's
address (in the window: a pointer valid as stored) and its size */
struct h2d_tag_instance
{
	unsigned long group_tag;
	unsigned long handle;
	unsigned long address;
	unsigned long size;
};

/* (h2_tag_window.c) the window's tags given to the decompilation: its tag
table (g_4e3b44), its globals tag's data (matg, g_4e034c) and the scenario's
(g_4e0350); the table must stay valid until h2d_detach */
int h2d_attach(struct h2d_tag_instance const *instances, long count, unsigned long globals_address,
	unsigned long scenario_address);
void h2d_detach(void);

/* (M2) the animation codecs' channel decoders, 0x28c470..0x28d840 and
0x2c4d60..0x2c4de0 (glue/unknown_2c4d60_api.cpp): one channel (0 rotation, 1
translation, 2 scale) of the index-th node its flags name in a codec block
(codec_data: an animation's static or animated data, its first byte the
codec), at a frame (interpolate: between it and next_frame by fraction); out
a rotation's i j k w, a translation's i j k, a scale. H2D_NONE: a codec or
channel with no decoder */
int h2d_animation_channel_sample(unsigned char const *codec_data, int interpolate, long frame, long next_frame,
	float fraction, long index, int channel, float out[4]);

/* the retail address of the last trap reached (0: none) */
unsigned long h2d_last_trap(void);

/* projectiles.cpp 0xfd4c0 projectile_get_material_response: the projectile's
(proj tag) material response for a global material (its index in the globals'
materials): the material's own response, else its parent material's, and up;
*response_index the element of the proj's material responses (+0x19C), or
NONE for the default (zero) response */
int h2d_projectile_material_response(long projectile_tag, short material_index, long *response_index);

/* damage.cpp 0xd5bc0: the damage table's multiplier (globals +0xD0) for a
damage effect's two damage groups (jpt! +0x50/+0x54, string ids) against an
armor pair (a global material's general and specific armor, +0x10/+0x14),
through 0x13ddd0 (binary search) and 0x122cf0 (the string id compare) */
int h2d_damage_table_multiplier(unsigned long group_a, unsigned long group_b, unsigned long armor_a,
	unsigned long armor_b, float *multiplier);

/* weapons.cpp 0x103e60 / 0x103f60 / 0x103dd0: a weapon's (weap tag) barrel
going back to idle after its trigger is let go, at ticks_per_second (Halo 2's
game time, 30): the hard recovery's ticks (state 2, 0x103e60), then the soft
recovery's (state 3, 0x103f60; 0: idle at once, 0x103dd0). accumulator is the
barrel's carried fraction of a tick (in and out) */
int h2d_barrel_recovery(long weapon_tag, short barrel_index, short ticks_per_second, float *accumulator,
	short *hard_ticks, short *soft_ticks);

/* character_tag_accessors.cpp: a character's (char tag) block, the first
non-empty one up its parent chain. which: */
enum
{
	H2D_CHARACTER_GENERAL,          /* 0x1e4990 (+0x34) */
	H2D_CHARACTER_VITALITY,         /* 0x1e4a10 (+0x3C) */
	H2D_CHARACTER_PLACEMENT,        /* 0x1e49d0 (+0x44) */
	H2D_CHARACTER_LOOK,             /* 0x1e5160 (+0x54) */
	H2D_CHARACTER_MOVEMENT,         /* 0x1e4a50 (+0x5C) */
	H2D_CHARACTER_VOCALIZATION,     /* 0x1e4a90 (+0xB4) */
	H2D_CHARACTER_BOARDING,         /* 0x1e4ad0 (+0xBC) */
	H2D_CHARACTER_BOSS,             /* 0x1e4b10 (+0xC4) */
	NUMBER_OF_H2D_CHARACTER_BLOCKS
};
int h2d_character_block(long character_tag, short which, unsigned long *address);

/* the variant-picked blocks (0x1e4b50 ... 0x1e50c0: variant_blocks[which],
0..9) for an actor of the character with no variant: the first element */
int h2d_character_variant_block(long character_tag, short which, unsigned long *address);

/* an actor of the character's (a scratch actor) entry keyed by a tag:
0x1e5280 its weapons' entry for a weapon tag (+0xCC), 0x1e5300 its firing
patterns' (+0xD4), 0x1e5450 its object entries' (+0xE4) for an object
definition; 0x1e53e0 its grenades' (+0xDC) for a grenade type */
int h2d_character_weapon(long character_tag, long weapon_tag, unsigned long *address);
int h2d_character_firing_pattern(long character_tag, long weapon_tag, unsigned long *address);
int h2d_character_object(long character_tag, long definition_tag, unsigned long *address);
int h2d_character_grenade(long character_tag, short grenade_type, unsigned long *address);

/* 0x1e51a0: the actor's perception entry (+0x4C; the H2EK's infantry, vehicle,
infantry fight, infantry idle) for an actor in a vehicle or not (its +0x26C)
at a combat status: the second in a vehicle, the third at status 4 or more,
the fourth at 1 or less, each if the character has it, else the first */
int h2d_character_situation(long character_tag, int in_vehicle, short status, unsigned long *address);

#endif

#endif
