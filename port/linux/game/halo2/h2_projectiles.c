/* Not yet confirmed against the original game: the rules 2-4 below were
taken from Halo 2 decompilations; their citations are gone and each rule
is kept as it is until it is derived again from what can be observed -
the real game (MCC, or the H2EK's tag test run as a program) against
this port on the retail maps.
  1. the lock-on's times and its trigger's states: CONFIRMED and moved to
        h2_burst.c (the trigger) and h2_aim.c (the target), from
        kirklandsig/halo2-decompiled 4efae55: weapon_update @0xfdfb0's
        lock states, weapon_trigger_begin_lock_on @0x103c40 (half a
        second, k_weapon_lock_seconds 0.5), weapon_trigger_lock_target
        @0x103bd0 (a second), weapon_get_recent_target @0x106280 (a
        second), unit_get_lock_on_target @0x1061c0; the same code in
        the retail XBE and TU1-TU3, the 0.5 the same float in each.
  2. damage scaled by the distance flown when "damage scales based on
        distance" (the shotgun: full at the muzzle, its lower bound at 8
        units). Observe: shotgun shots on a Marine at 2, 5 and 8 units in
        the H2EK tag test (debug_damage).
        RE-DERIVED (Kirk's Halo 2 decompilation, the impact, with the
        projectile tag's layout): 1 - flown / the air damage range's upper
        bound, linear from the muzzle (h2_projectile_distance_scale).
  PRJ-3 a guided projectile's angular velocity a random one between its
        bounds for each projectile. Observe: needler rounds' curves at one
        target in MCC: their spread of turning.
  4. the super-combine at the tag's count of stuck projectiles, the
        parent then taking the attached super detonation damage. Observe:
        needles counted into an Elite until it supercombines in MCC.
        Confirmed in the retail Xbox game: the parent's
        damage - needles stuck in a Spartan went off together, shield 47.5
        to 0, body to -260 then -308. */

/*
H2_PROJECTILES.C

port: Halo 2's projectile rules on a Halo 2 level, and the rocket
launcher's lock for the HUD (h2_projectiles.h says what and where; the
lock itself is h2_burst.c's). HALO_H2_LOCK_LOG logs the lock-on's states
and the shots it fires.
*/

#include "cseries.h"
#include "game/aim_assist.h"
#include "game/game_engine.h"
#include "game/game.h"
#include "game/players.h"
#include "items/projectile_definitions.h"
#include "items/projectiles.h"
#include "items/weapon_definitions.h"
#include "items/weapons.h"
#include "objects/object_definitions.h"
#include "objects/objects.h"
#include "tag_files/tag_groups.h"
#include "units/units.h"
#include "game/game_globals.h"

#include "h2_projectiles.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- public code */

struct h2_projectile_port const *h2_projectile_port(struct projectile_definition const *definition)
{
	unsigned long const *words = (unsigned long const *)definition->object.unused2 + H2_OBJECT_PORT_WORD;

	return words[0] == H2_PROJECTILE_PORT_TAG ? (struct h2_projectile_port const *)words : NULL;
}

enum
{
	/* (the projectile's own flags: its speed is another's than a player's,
	h2_projectile_owner_speed; projectiles.c uses bits 0 to 7) */
	H2_PROJECTILE_DIFFICULTY_SPEED_BIT = 16,
};

/* (projectiles.c, a projectile's move, before this engine's own slowing: speeds in world units an update,
time_remaining the update's share left) Halo 2's speed over the distance flown: its initial speed until its
acceleration range's lower end, then straight to its final speed at the upper end, and the final speed after - the
rocket 8 to 20 over its first 20 units, the Brute Shot's shell 20 to 10 between 4 and 15, the Wraith's mortar 20 to
15 (Kirk's halo2-decompiled: the projectile update sets the speed from the odometer this way each update, the
acceleration range, not the air damage range, being the distance). This engine instead slowed a projectile over
its air damage range and set one slower than its final speed straight to the final speed, so the rocket flew at 20
from its first update and the Brute Shot's shell never slowed. TRUE: the speed is set here (the engine's slowing
skipped). HALO_H2_PROJECTILE_RAMP=0: as before */
boolean h2_projectile_speed(long projectile_index, real time_remaining, real_vector3d *new_velocity, real_vector3d *average_velocity,
	real *average_speed)
{
	static int answer = -1;
	struct projectile_datum *projectile;
	struct projectile_definition const *definition;
	struct h2_projectile_port const *port;
	real now, next, length, lower, upper;

	if (answer < 0)
		answer = getenv("HALO_H2_PROJECTILE_RAMP") && !atoi(getenv("HALO_H2_PROJECTILE_RAMP")) ? 0 : 1;
	if (!answer || !(projectile = (struct projectile_datum *)object_try_and_get(projectile_index)))
		return FALSE;
	definition = (struct projectile_definition const *)tag_get('proj', object_get(projectile_index)->definition_index);
	/* (another's than a player's "faster when owned by player" shot: its
	slower speed kept, not brought back to the tag's - h2_projectile_owner_speed) */
	if (TEST_FLAG(projectile->projectile.flags, H2_PROJECTILE_DIFFICULTY_SPEED_BIT) && (length = magnitude3d(new_velocity)) > 1e-6f)
	{
		*average_velocity = *new_velocity;
		*average_speed = length;
		return TRUE;
	}
	if (!definition || !(port = h2_projectile_port(definition)) || !TEST_FLAG(port->flags, _h2_projectile_accelerates_bit))
		return FALSE;
	/* (HALO_H2_LOCK_LOG=1: an accelerating projectile's - the rocket's - place and target each update, to compare
	machines' rockets) */
	if (HALO_ENV_ONCE("HALO_H2_LOCK_LOG"))
	{
		long target = projectile->projectile.target_object_index;
		struct object_datum *object = target != NONE ? object_try_and_get(target) : NULL;

		platform_log("h2 lock: rocket %08lx tick %ld at %.3f %.3f %.3f target %s %08lx", (unsigned long)projectile_index, (long)game_time_get(),
			projectile->object.position.x, projectile->object.position.y, projectile->object.position.z,
			object ? tag_get_name(object->definition_index) : "none", (unsigned long)target);
	}
	length = magnitude3d(new_velocity);
	if (length < 1e-6f)
		return FALSE;
	lower = port->acceleration_range[0];
	upper = port->acceleration_range[1];
	{
		real odometer = projectile->projectile.odometer;
		real t;

		t = upper > lower ? (odometer - lower) / (upper - lower) : (odometer >= lower ? 1.0f : 0.0f);
		t = PIN(t, 0.0f, 1.0f);
		now = definition->projectile.initial_velocity + (definition->projectile.final_velocity - definition->projectile.initial_velocity) * t;
		odometer += now * time_remaining;
		t = upper > lower ? (odometer - lower) / (upper - lower) : (odometer >= lower ? 1.0f : 0.0f);
		t = PIN(t, 0.0f, 1.0f);
		next = definition->projectile.initial_velocity + (definition->projectile.final_velocity - definition->projectile.initial_velocity) * t;
	}
	if (next < 1e-6f)
		return FALSE;
	/* (HALO_H2_PROJECTILE_RAMP_LOG=1: each update's distance and speed, world units a second) */
	if (getenv("HALO_H2_PROJECTILE_RAMP_LOG"))
		platform_log("h2 projectile %lx %ld: flown %.2f, speed %.2f -> %.2f (was %.2f)", (unsigned long)projectile_index, (long)game_time_get(),
			projectile->projectile.odometer, now * 30.0f, next * 30.0f, length * 30.0f);
	scale_vector3d(new_velocity, next / length, new_velocity);
	*average_velocity = *new_velocity;
	scale_vector3d(average_velocity, 0.5f * (now + next) / next, average_velocity);
	*average_speed = 0.5f * (now + next);
	return TRUE;
}

/* (projectiles.c, a projectile made, its speed just given) a "faster when
owned by player" projectile not a player's - an Elite's or a Grunt's plasma
bolt - flies at the difficulty's speed instead of a player's 1.5 times: its
scale is the difficulty's row 10 (Kirk's Halo 2 decompilation, the
projectile's creation: 1.5 with an owning player, the difficulty table's
value without). Its speed is kept so after (h2_projectile_speed).
HALO_H2_PROJECTILE_OWNER_SPEED_OLD=1: every shot a player's */
void h2_projectile_owner_speed(long projectile_index, real initial_velocity)
{
	struct projectile_datum *projectile = projectile_get(projectile_index);
	struct projectile_definition const *definition = projectile_definition_get(projectile->definition_index);
	struct h2_projectile_port const *port = h2_projectile_port(definition);
	long owner = projectile->object.owner_object_index;
	real scale;

	if (!port || !TEST_FLAG(port->flags, _h2_projectile_difficulty_scaled_bit) || HALO_ENV_ONCE("HALO_H2_PROJECTILE_OWNER_SPEED_OLD"))
		return;
	if (owner != NONE && TEST_FLAG(_object_mask_unit, object_header_get(owner)->type) && unit_get(owner)->unit.player_index != NONE)
		return;
	scale = game_difficulty_get_value(_game_difficulty_value_rate_of_fire) / 1.5f;
	if (scale <= 0.0f || fabsf(scale - 1.0f) < 1e-4f)
		return;
	projectile->object.translational_velocity.i += projectile->object.forward.i * initial_velocity * (scale - 1.0f);
	projectile->object.translational_velocity.j += projectile->object.forward.j * initial_velocity * (scale - 1.0f);
	projectile->object.translational_velocity.k += projectile->object.forward.k * initial_velocity * (scale - 1.0f);
	SET_FLAG(projectile->projectile.flags, H2_PROJECTILE_DIFFICULTY_SPEED_BIT, TRUE);
}

real h2_projectile_guided_angular_velocity(struct h2_projectile_port const *port, long projectile_index)
{
	/* (rule 3: a random one between the bounds for each
	projectile - here from its identifier, the same on every machine) */
	unsigned long hash = (unsigned long)DATUM_INDEX_TO_IDENTIFIER(projectile_index) * 2654435761UL;
	real fraction = (real)((hash >> 16) & 0xFFFF) / 65535.0f;

	return port->guided_angular_velocity[0] + fraction * (port->guided_angular_velocity[1] - port->guided_angular_velocity[0]);
}

short h2_trigger_tracking(struct weapon_trigger_definition const *trigger)
{
	return trigger->port_tracking_tag == H2_TRACKING_PORT_TAG ? trigger->port_tracking_type : _h2_tracking_none;
}

boolean h2_lock_on_hud(long weapon_index, boolean *lockable, boolean *locking, boolean *locked, real *fraction, long *target_index,
	real_point3d *target_point)
{
	boolean h2_burst_lock_status(long weapon_index, boolean *available, boolean *locking, boolean *locked, real *fraction,
		long *target_index, short *target_marker);
	boolean h2_aim_target_point(long object_index, short marker_index, real_point3d *point);
	struct weapon_datum *weapon = weapon_index != NONE ? (struct weapon_datum *)object_try_and_get_and_verify_type(weapon_index, _object_mask_weapon) : NULL;
	short marker = NONE;

	*lockable = *locking = *locked = FALSE;
	*fraction = 0.0f;
	*target_index = NONE;
	if (!weapon || !h2_burst_lock_status(weapon_index, lockable, locking, locked, fraction, target_index, &marker))
		return FALSE;
	/* (the marker the HUD's lock follows: the target's model target - its
	bounding sphere's center where that is not found) */
	if (*target_index != NONE && !h2_aim_target_point(*target_index, marker, target_point))
		*target_point = object_get(*target_index)->object.bounding_sphere_center;
	return TRUE;
}

/* (projectiles.c, a supercombine: the stuck projectiles' super detonation
going off in their parent) the parent takes the projectile's attached super
detonation damage - Halo 2's needler supercombine kills where this engine's
super detonation effect alone took 25 shield points of a Spartan's 70.
Observed in the retail Xbox game: the needles
past the count stuck in a Spartan went off together, its shield 47.5 to 0
and its body to -260 in one tick (rule 4, confirmed: the parent's damage) */
#include "objects/damage.h"
short h2_projectile_super_combine_count(long definition_index, short fallback);
void h2_projectile_super_combined(long projectile_index, long parent_index)
{
	struct projectile_datum *projectile = projectile_get(projectile_index);
	struct h2_projectile_port const *port = h2_projectile_port(projectile_definition_get(projectile->definition_index));
	struct damage_data damage;

	/* (HALO_H2_SUPER_COMBINE_LOG=1: a line each super-combine, with how many of its kind were stuck) */
	if (getenv("HALO_H2_SUPER_COMBINE_LOG") && atoi(getenv("HALO_H2_SUPER_COMBINE_LOG")) && parent_index != NONE && object_try_and_get(parent_index))
	{
		long child_index, stuck = 0;

		for (child_index = object_get(parent_index)->object.first_child_object_index; child_index != NONE;
			child_index = object_get(child_index)->object.next_object_index)
		{
			if (object_get(child_index)->definition_index == projectile->definition_index)
				stuck++;
		}
		platform_log("h2 projectiles %ld: super-combine in %s with %ld stuck (more than %d)", (long)game_time_get(),
			tag_get_name(object_get(parent_index)->definition_index), stuck,
			(int)h2_projectile_super_combine_count(projectile->definition_index, 6));
#if !defined(HALO_RELEASE) && !defined(HALO_VITA)
		/* (a test's: HALO_H2_SUPER_COMBINE_SHOT=NAME, a screenshot of the first one) */
		{
			void h2_range_inject(char const *command, long delay);
			static boolean shot;
			char command[80];

			if (!shot && getenv("HALO_H2_SUPER_COMBINE_SHOT") && *getenv("HALO_H2_SUPER_COMBINE_SHOT"))
			{
				shot = TRUE;
				snprintf(command, sizeof(command), "@shot %s", getenv("HALO_H2_SUPER_COMBINE_SHOT"));
				h2_range_inject(command, 1);
			}
		}
#endif
	}
	if (!port || port->attached_super_detonation_damage == NONE || parent_index == NONE || !object_try_and_get(parent_index))
		return;
	damage_data_new(&damage, port->attached_super_detonation_damage);
	SET_FLAG(damage.flags, _damage_from_weapon_bit, TRUE);
	object_get_orientation(projectile_index, &damage.direction, NULL);
	object_get_origin(projectile_index, &damage.origin);
	damage.epicenter = damage.origin;
	damage.owner_object_index = projectile->object.owner_object_index;
	damage.owner_player_index = projectile->object.owner_player_index;
	damage.owner_team_index = projectile->object.owner_team_index;
	object_cause_damage(&damage, parent_index, NONE, NONE, NONE, NULL);
}

/* (projectiles.c, a stuck projectile going off) how many projectiles of its
kind stuck in one biped a super-combine takes more than: on a Halo 2 level
the projectile tag's own count (the needler's 7, so the eighth needle
combines), this engine's fixed one (fallback, 6) else. Behavior checked
against Kirk's Halo 2 decompilation (the projectile's detonation: the count
against the tag's, the blast moved to the combined projectiles' average
place, the sum divided by the tag's count). HALO_H2_SUPER_COMBINE_OLD=1:
the fixed count and the parent's origin */
boolean h2_rules_level(void);
short h2_projectile_super_combine_count(long definition_index, short fallback)
{
	struct h2_projectile_port const *port;
	static int old = -1;

	if (old < 0)
		old = getenv("HALO_H2_SUPER_COMBINE_OLD") && atoi(getenv("HALO_H2_SUPER_COMBINE_OLD"));
	if (old || !h2_rules_level() || definition_index == NONE)
		return fallback;
	port = h2_projectile_port(projectile_definition_get(definition_index));
	if (!port || !TEST_FLAG(port->flags, _h2_projectile_super_combines_bit) || port->super_detonation_count <= 0)
		return fallback;
	return port->super_detonation_count;
}

/* (projectiles.c's grenade hook) a frag grenade: arming from its throw
and its timer from its first bounce off any surface; in
later tests the retail game went off 39 ticks after the release
whenever it landed early (arming decides)
and 15 ticks after the first bounce when that came late - ours
the same release-to-detonation. The hook sets the
counting-down bit itself at the first collision, which is why the
after-first-bounce case's fall-through into the at-rest case in
projectile_update no longer matters for it. HALO_H2_GRENADE_ARM_FROM_BOUNCE=1
(exactly "1", test builds only) brings back the old rule:
arming restarted at the first floor bounce, the timer only at rest. */
boolean h2_grenade_arm_from_bounce_old(void)
{
#if defined(HALO_RELEASE) || defined(HALO_VITA)
	return FALSE;
#else
	static int value = -1;

	if (value < 0)
	{
		char const *e = getenv("HALO_H2_GRENADE_ARM_FROM_BOUNCE");

		value = e && !strcmp(e, "1");
	}
	return value != 0;
#endif
}

/* (projectiles.c, a projectile's impact damage) a projectile whose tag
says "damage scales based on distance" (the shotgun's pellet, bit 4 of its
flags) does its damage times 1 - (distance flown / its air damage range's
upper bound), held to 0..1: full at the muzzle, none at the range's end
(the shotgun's 8 units). The distance flown is the odometer plus the
current move's way to the impact. The rule is Kirk's Halo 2
decompilation's (the projectile's impact: the per-projectile distance it
divides by is read from the projectile tag's word at 0x16C, the air
damage range's upper bound, where this rule was marked PRJ-2 "to re-derive"
above). Every other projectile: its scale. HALO_H2_DISTANCE_SCALE_OLD=1:
full damage to the range's end, as before. */
real h2_projectile_distance_scale(long projectile_index, real_point3d const *point, real scale)
{
	struct projectile_datum *projectile = (struct projectile_datum *)object_try_and_get(projectile_index);
	struct h2_projectile_port const *port;
	real flown;

	if (!projectile || !(port = h2_projectile_port(projectile_definition_get(projectile->definition_index))) ||
		!TEST_FLAG(port->flags, _h2_projectile_damage_scales_with_distance_bit) || port->damage_range <= 0.0f ||
		HALO_ENV_ONCE("HALO_H2_DISTANCE_SCALE_OLD"))
	{
		return scale;
	}
	flown = projectile->projectile.odometer + distance3d(&projectile->object.position, point);
	if (HALO_ENV_ONCE("HALO_H2_DISTANCE_SCALE_LOG"))
		platform_log("h2 distance scale: projectile %08lx flown %.3f of %.2f: x%.3f", (unsigned long)projectile_index, flown,
			port->damage_range, PIN(scale * (1.0f - flown / port->damage_range), 0.0f, 1.0f));
	return PIN(scale * (1.0f - flown / port->damage_range), 0.0f, 1.0f);
}
