/* Not yet confirmed against the original game: the rules 1-4 used here are
listed, with how each could be observed, at the top of h2_projectiles.c. */

/*
H2_PROJECTILES.H

port: Halo 2's projectile rules and the rocket launcher's lock-on on a
Halo 2 level (h2_projectiles.c). The level builder (h2_weapons.c,
h2_vehicles.c) marks what it makes from Halo 2's tags: a projectile's
object definition carries struct h2_projectile_port in its unused words, a
vehicle's struct h2_lock_port, a weapon trigger its port_tracking_tag
(items/weapon_definitions.h). Nothing else carries them: a Halo CE map's
projectiles, vehicles and weapons behave as they always did.

Projectiles (items/projectiles.c): no speed falloff (Halo 2's air damage range is
a distance, not a deceleration); a speed that follows its acceleration
range (the rocket: 8 to 20 world units a second over its first 20); damage
scaled by the distance flown when "damage scales based on distance" (the
shotgun: full at the muzzle, its lower bound at 8 world units - rule 2); a
guided angular velocity picked between its bounds for each projectile
(rule 3); the super-combine at the tag's count of stuck projectiles, the
parent then taking the attached super detonation damage (rule 4).

Lock-on (trigger behavior 5, the rocket launcher's): Halo 2's trigger in
h2_burst.c - a pull with a recent target starts locking (0.5 s) instead of
firing; held, the lock is made and kept a second at a time while the
target stays the holder's; let go locked, the locked barrel fires at it,
while locking the trigger's barrel fires unguided; a lost target ends the
lock and its release fires nothing - and its target in h2_aim.c (the aim
target's model target that allows a lock, at the full autoaim score).
*/

#ifndef __H2_PROJECTILES_H
#define __H2_PROJECTILES_H

#include "cseries.h"

/* ---------- constants */

enum
{
	H2_PROJECTILE_PORT_TAG = 'h2pj',
	H2_LOCK_PORT_TAG = 'h2lk',
	H2_TRACKING_PORT_TAG = 'h2tr',
	/* (the words of an object definition's unused2 the port data starts at) */
	H2_OBJECT_PORT_WORD = 2,
};

enum
{
	_h2_projectile_damage_scales_with_distance_bit = 0,
	_h2_projectile_accelerates_bit,
	_h2_projectile_super_combines_bit,
	/* (Halo 2's "travels instantaneously", its flag 5: the battle rifle's,
	magnum's, sniper rifle's, carbine's, beam rifle's rounds - moved one
	tick's way the moment they are fired, weapons.c) */
	_h2_projectile_travels_instantaneously_bit,
	/* (Halo 2's "faster when owned by player", its flag 10: the plasma
	pistol's, plasma rifle's and Brute plasma rifle's bolts - the tag's
	speed is a player's, 1.5 times Halo 2's; another's shot is slowed to
	the difficulty's, h2_projectile_owner_speed) */
	_h2_projectile_difficulty_scaled_bit,
};

enum
{
	_h2_tracking_none = 0,
	_h2_tracking_human,
	_h2_tracking_plasma,
};

enum
{
	_h2_lock_human_bit = 0,
	_h2_lock_plasma_bit,
};

/* ---------- structures */

/* a projectile's (in its object definition's unused2, from
H2_OBJECT_PORT_WORD) */
struct h2_projectile_port
{
	unsigned long tag;          /* H2_PROJECTILE_PORT_TAG */
	unsigned long flags;
	real guided_angular_velocity[2];   /* radians a second, lower and upper */
	real acceleration_range[2];        /* world units flown */
	real damage_range;          /* (scales with distance) no damage scale left at this distance */
	short super_detonation_count;
	short pad;
	long attached_super_detonation_damage;   /* its jpt! (NONE: none) */
};

/* a vehicle's (the same words) */
struct h2_lock_port
{
	unsigned long tag;          /* H2_LOCK_PORT_TAG */
	unsigned long flags;        /* _h2_lock_... */
	real distance;              /* its lock-on distance */
	real size;                  /* its target's size */
};

/* ---------- prototypes (the game) */

struct projectile_definition;
struct weapon_trigger_definition;

/* a projectile definition's Halo 2 data (NULL: none, a Halo CE one) */
struct h2_projectile_port const *h2_projectile_port(struct projectile_definition const *definition);
void h2_projectile_owner_speed(long projectile_index, real initial_velocity);
/* its guided angular velocity for one projectile */
real h2_projectile_guided_angular_velocity(struct h2_projectile_port const *port, long projectile_index);

/* (weapons.c) a trigger's Halo 2 tracking (_h2_tracking_...) */
short h2_trigger_tracking(struct weapon_trigger_definition const *trigger);
/* (h2_hud.c) a weapon's lock (h2_burst.c's): TRUE if it is a Halo 2 lock-on
weapon; its state (lockable: a recent target with the trigger idle,
locking - fraction done -, locked), the target and the point the HUD's
lock follows (the target's model target) */
union real_point3d;
boolean h2_lock_on_hud(long weapon_index, boolean *lockable, boolean *locking, boolean *locked, real *fraction, long *target_index,
	union real_point3d *target_point);

#endif
