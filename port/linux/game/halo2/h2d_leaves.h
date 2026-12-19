/*
H2D_LEAVES.H

port: Halo 2 mode's rules that call the decompilation's leaf functions
(h2d_leaves.c says which and why), opt-in: HALO_H2_DECOMP_LEAVES=1. Only
with libh2d (HALO_H2_DECOMP).
*/

#ifndef __H2D_LEAVES_H
#define __H2D_LEAVES_H

#if defined(HALO_H2_DECOMP)

/* (halo2_mode.c, as a Halo 2 level loads) the level's map in the tag window,
if the rules are asked for */
void h2d_leaves_map_loaded(
	char const *map_name);
/* (halo2_mode.c, as it goes) the window closed, what the rules did logged */
void h2d_leaves_level_unloaded(
	void);
/* whether the rules are on for the level being played */
boolean h2d_leaves_active(
	void);

/* the level's character tag (its handle) a made actor tag stands for, by its
name's last part (h2_ai.c names them h2\ai\<character>); NONE: none */
long h2d_leaves_character(
	char const *actor_tag_name);

/* 0x1e51a0: the perception entry (of count, this port's copies) an actor of
the character sees with, in a vehicle or not, at a combat status; ours (this
port's choice) when the rules are off or cannot answer */
short h2d_leaves_perception_entry(
	long character,
	boolean in_vehicle,
	short combat_status,
	short count,
	short ours);

#endif

#endif
