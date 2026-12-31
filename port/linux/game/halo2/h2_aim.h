/*
H2_AIM.H

port: Halo 2's aim assist on a Halo 2 level (h2_aim.c).
*/

#ifndef __H2_AIM_H
#define __H2_AIM_H
#pragma once

enum
{
	/* (a kind's model targets kept: a vehicle's lockable one can come after its
	first eight - the Warthog's -; a biped's first eight, as before) */
	H2_AIM_MAXIMUM_TARGETS = 16,
	H2_AIM_MAXIMUM_BIPED_TARGETS = 8,
	/* (a model target's flags: bit 0 a lock-on weapon can lock it - Halo 2's
	"locked by human tracking", Kirk's k_marker_allows_lock) */
	H2_AIM_TARGET_LOCKABLE = 1
};

/* one of a model's targets (Halo 2's hlmt "targets", 0x1C each) */
struct h2_aim_target
{
	char marker[32];            /* its marker's name, this engine's spelling (spaces) */
	real size;                  /* the sphere's radius round it (a capsule's between two of the name) */
	real cone;                  /* radians: seen only from within this of the marker's forward (0: from anywhere) */
	real relevance;             /* the magnetism's scale */
	unsigned long flags;
	real lock_distance;
};

/* h2_biped.c, as a biped is made, and h2_vehicles.c, as a level loads: its model's targets, by the made tag's name
(a vehicle's are candidates of a lock-on weapon's search only) */
void h2_aim_targets_note(char const *tag_name, int count, struct h2_aim_target const *targets);

/* h2_sword.c: the unit's aim target at full autoaim strength with this weapon, Halo 2's (NONE: none) */
long h2_aim_full_target(long unit_index, long weapon_index);
/* (h2_burst.c) the target a player's lock-on weapon can lock now - Halo 2's
unit_get_lock_on_target on the unit's aim target; tracking: the weapon's
trigger is locking, locked or lost (only lockable targets, within their
lock-on distance). TRUE: its object and its model target */
boolean h2_aim_lock_target(long unit_index, long weapon_index, boolean tracking, long *object_index, short *marker_index);

#endif
