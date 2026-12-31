/*
H3_SPEC_MELEE.C

port: Halo 3's melee, ported from Aaron Summers' Halo 3 decomp (f0728e3:
bipeds.cpp, character_physics_mode_melee.cpp, units.cpp), each rule cited
where it is:
- whom a strike goes at: the reach test, its striker and the choice
  between two targets;
- the lunge's turn toward him and its dash up to him;
- the blow landing on the one the strike went at;
- the assassination test (damage.c);
- the energy sword's and the gravity hammer's own rules in h2_sword.c's
  sword runtime: the lunge's reach, the hammer's melee-button strike and
  its blast, the blow's timing.
h2_spec_play.c keeps the lunge's runtime (each striker's slot, Halo 2's
lunge) and h2_sword.c the sword's: they ask the level's title's rules
(titles/title_rules.h), Halo 3's table in h3_title_rules.c, which points
here. HALO_H3_MELEE_LUNGE=0: no lunge, a strike from where he stands;
HALO_H3_HAMMER_MELEE=0: every hammer strike a swing; HALO_H3_HAMMER_BLAST=0:
the hammer's swing without its blast.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#include "ai/actors.h"
#include "game/game.h"
#include "game/game_allegiance.h"
#include "game/players.h"
#include "items/weapons.h"
#include "items/weapon_definitions.h"
#include "math/real_math.h"
#include "objects/damage.h"
#include "objects/objects.h"
#include "tag_files/tag_groups.h"
#include "units/bipeds.h"
#include "units/biped_definitions.h"
#include "units/unit_definitions.h"
#include "units/units.h"

#include "h3_level.h"
#include "h3_spec_melee.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* (h2_spec_play.c: the lunge's runtime) */
boolean h2_spec_play_logging(void);
boolean h2_spec_melee_title_lunges(void);
boolean h2_spec_melee_lunge_switch(void);
void h2_spec_melee_lunge_run(void);
long h2_spec_melee_lunge_target(long unit_index, long maximum_ticks);
void h2_spec_melee_measure(long unit_index, long other_index, real *gap, real *yaw, real *pitch);

enum
{
	/* (h2_spec_play.c's lunge slots, one a player) */
	H3_MELEE_SLOTS = 16,
};

/* ---------- whom a strike goes at */

/* (title_rules.h melee_lunges) a Halo 3 level's strike: whom it goes at and the way to him are that game's own
(below); the way itself is the ease a Halo 2 strike takes (h2_spec_play.c), whose rule Halo 3's melee physics shares -
0.375 of the gap between the bodies an update. HALO_H3_MELEE_LUNGE=0: none, a strike from where he stands, as before */
boolean h3_spec_melee_lunges(void)
{
	char const *setting = HALO_ENV_ONCE("HALO_H3_MELEE_LUNGE");

	return !(setting && !atoi(setting));
}

/* the striker a Halo 3 reach test is about, as h2_spec_play.c's spec_melee_measure_along last measured him
(h3_spec_melee_striker_measure): his weapon the energy blade, him in the air (not on the ground), the target's pitch
from his feet to the target's across his ground */
static struct { boolean blade, airborne; real ground_pitch; } h3_melee_striker;

/* (a weapon the energy blade: Halo 3's weapon_is_energy_blade, bipeds.cpp, its reload interrupt mode 6 - which the make
does not carry -: the level's energy blade by its tag's name) */
static boolean h3_melee_energy_blade(long unit_index)
{
	struct unit_datum *unit = unit_try_and_get(unit_index);
	long weapon_index;
	char const *name;

	if (!unit || unit->unit.current_weapon_index < 0 || unit->unit.current_weapon_index >= MAXIMUM_WEAPONS_PER_UNIT ||
		(weapon_index = unit->unit.weapon_object_indices[unit->unit.current_weapon_index]) == NONE || !object_try_and_get(weapon_index))
	{
		return FALSE;
	}
	name = tag_get_name(object_get(weapon_index)->definition_index);
	return name && strstr(name, "energy_blade") != NULL;
}

/* (title_rules.h melee_reachable) whether a Halo 3 strike goes at a target, that game's own rule beside Halo 2's
(h2_spec_play.c, h2_spec_melee_reachable): GAP, YAW and PITCH as that one's. Halo 3's biped_is_melee_target_in_range
(tu/objectslibxbox/bipeds.cpp:690, Aaron Summers' Halo 3 decomp at f0728e3): a strike reaches 1.05 wu across the gap between the bodies (1.6 with the energy
blade, as biped_calculate_better_melee_target passes it), within 30 degrees up or down of the aim; across, the angle
allowed falls from 50 degrees at contact to 20 at 1.05 wu. On the ground the target may be no more than 30 degrees
below his feet across his ground. A strike already in its lunge keeps a wider test while it turns to the target
(biped_update_melee_turning passes its last argument TRUE; TURNING here): 60 degrees across at any gap, 80 up or down.
The sword's and the hammer's lunges are h2_sword.c's */
boolean h3_spec_melee_reachable(real gap, real yaw, real pitch, boolean turning)
{
	real t, limit, far, near, up;

	if (gap < 0.0f)
		gap = 0.0f;
	if (gap >= (h3_melee_striker.blade ? 1.6f : 1.05f))
		return FALSE;
	if (!h3_melee_striker.airborne && !(h3_melee_striker.ground_pitch > -0.52359879f))
		return FALSE;
	far = turning ? 1.04719758f : 0.87266463f;
	near = turning ? 1.04719758f : 0.34906584f;
	up = turning ? 1.39626336f : 0.52359879f;
	t = gap * 0.952381f;
	limit = (1.0f - t) * far + t * near;
	return yaw >= -limit && yaw <= limit && pitch >= -up && pitch <= up;
}

/* (title_rules.h melee_striker_measure; h2_spec_play.c's spec_melee_measure_along, a reach test's measure) the striker's
side of the reach test - Halo 3's biped_calculate_melee_target_parameters, bipeds.cpp:1684: in the air or not, and the
target's pitch from his feet to the target's, the bottoms of their capsules (the target's at X, Y, Z), across his
ground */
void h3_spec_melee_striker_measure(long biped_index, real x, real y, real z)
{
	struct unit_datum const *unit = unit_get(biped_index);
	real_point3d from;
	real from_height = 0.0f, from_radius = 0.0f, d;
	real_vector3d feet;

	h3_melee_striker.blade = h3_melee_energy_blade(biped_index);
	h3_melee_striker.airborne = unit->object.type != _object_type_biped ||
		TEST_FLAG(((struct biped_datum const *)unit)->biped.flags, _biped_airborne_bit);
	h3_melee_striker.ground_pitch = 0.0f;
	if (!h3_melee_striker.airborne)
	{
		struct biped_datum const *biped = (struct biped_datum const *)unit;

		biped_get_physics_pill(biped_index, &from, &from_height, &from_radius);
		feet.i = x - from.x, feet.j = y - from.y;
		feet.k = z - (from.z - from_radius);
		if ((d = normalize3d(&feet)) > 0.0f)
			h3_melee_striker.ground_pitch = asinf(PIN(dot_product3d(&feet, &biped->biped.ground_plane.n), -1.0f, 1.0f));
	}
}

/* (title_rules.h melee_target_better) of two targets in reach, Halo 3's choice: both nearer than 0.525 wu, the one
nearer the aim across; else the nearer (Halo 2's rule with 0.6) */
boolean h3_spec_melee_target_better(real gap, real yaw, real best_gap, real best_yaw)
{
	if (gap < 0.525f && best_gap < 0.525f)
		return fabsf(yaw) < fabsf(best_yaw);
	return gap < best_gap;
}

/* ---------- the lunge's turn */

/* (title_rules.h lunge_turn; h2_spec_play.c's spec_lunge_turn) a lunge's aim turn this update, YAW across to the
target now, YAW_START from the aim the lunge began with. Halo 3: biped_update_melee_turning, bipeds.cpp:2866 - the aim
turns across at most 9.42 rad/s, 18 degrees an update, as Halo 2's does, and no farther than 50 degrees from the aim the lunge began with. (An earlier rule turned it
twice as fast; 18.85 rad/s is the lunge's own limit on how fast its target may swing about the striker,
character_physics_mode_melee.cpp's g_melee_maximum_angular_speed, not a turn rate.) Retail turns the pitch too, from
15 degrees down to 25 up of the starting aim: not here, the yaw only, as before */
real h3_spec_melee_lunge_turn(real yaw_start, real yaw)
{
	real moved = yaw_start - yaw, turn;

	turn = PIN(yaw, -0.87266463f - moved, 0.87266463f - moved);
	turn = PIN(turn, -9.424778f / TICKS_PER_SECOND, 9.424778f / TICKS_PER_SECOND);
	return turn;
}

/* (the dash's state, a striker's in each lunge slot: c_character_physics_mode_melee_datum's) */
static struct h3_melee_dash
{
	boolean fast, lead, initialized, decelerating, finished;
	long count, elapsed, duration, remaining;
	real rate, distance, initial_speed, minimum_speed, deceleration;
	real_point3d target;
	real_vector3d direction, target_velocity, initial_velocity;
} h3_melee_dash[H3_MELEE_SLOTS];

/* ---------- the dash

Halo 3's melee physics (tu/blamlibxbox/character_physics_mode_melee.cpp, Aaron Summers' Halo 3 decomp at f0728e3), its
update_internal (0x2f50e0) with predict_impact (0x2f4d98), predict_ticks (0x2f5008), compute_rate (0x2f4910) and
clamp_velocity (0x2f4ac8), on this engine's biped: each update the striker's way to where the target will be - his
feet to the target's, short by the target's radius (less 0.1 wu ahead of a player) and 0.1, led by the target's motion
for the updates the dash needs (at most 3, at most 0.5 wu) -, at a rate of 0.375 of that distance an update, 12 wu/s at
most; the speed climbs a third of the rate an update for the first three updates, cruises, and then brakes to the
larger of 1.5 times the target's speed along the way (3.5 wu/s at most) and his own toward it, in a third of what is
left an update. The dash lasts the updates it predicts plus 2 (30 at most) and 6 more at most; it gives up past
5 wu or when the target swings about him faster than 18.85 rad/s (g_melee_maximum_angular_speed). As it ends his speed
is held to his speed when it began (at most 1.5 wu/s, biped_start_melee_dash) + 0.8 wu/s, 1.2 wu/s across that and
0.3 up. Kept as this engine's: the dash stops where the two bodies touch (Halo 3's character proxies stop each other;
this engine's bipeds do not), and the ground's braking is added back (an update of this engine's ground physics runs
under it). Not ported: the count of updates to the blow the motor request gives (compute_rate's second term, 0 here) */
static real h3_melee_dash_rate(real value, long count, boolean fast)
{
	real threshold = fast ? 0.15f : 0.1f, step = 0.0f, scaled = value * 0.375f, maximum = 12.0f / TICKS_PER_SECOND;

	if (count > 1 && value > threshold)
		step = (value - threshold) * 2.0f / (real)(count - 1);
	step = MAX(scaled, step);
	if (MAX(step, 0.001f) >= maximum)
		return maximum;
	return step <= 0.001f ? 0.001f : step;
}

static real h3_melee_dash_ticks(struct h3_melee_dash const *dash, real value)
{
	real rate = h3_melee_dash_rate(value, dash->count, dash->fast), adjustment = MAX((rate * 2.0f + rate * 3.0f) * 0.5f, 0.0f);

	if (rate >= 0.001f)
		return MAX((value - (adjustment + rate * 2.0f)) / rate + 6.0f, 0.0001f);
	return 6.0f;
}

/* (predict_impact) where to go: *impact, the way there (unit), how far, and the updates it takes */
static void h3_melee_dash_predict(struct h3_melee_dash const *dash, real_point3d const *from, real_point3d const *target, real target_radius,
	real_vector3d const *target_velocity, real_vector3d const *forward, real_point3d *impact, real_vector3d *direction, real *distance,
	real *ticks)
{
	real_vector3d offset, predicted;
	real length, lead, rate, capped, squared;

	vector_from_points3d(from, target, &offset);
	length = magnitude3d(&offset);
	if (length > 0.0001f)
	{
		real shortened;

		lead = MAX(target_radius - (dash->lead && !dash->fast ? 0.1f : 0.0f), 0.0f);
		shortened = MAX(length - (lead + (dash->fast ? 0.15f : 0.1f)), 0.0001f);
		scale_vector3d(&offset, shortened / length, &offset);
		length = shortened;
	}
	else
		length = 0.0001f;
	rate = h3_melee_dash_ticks(dash, length);
	capped = MIN(rate, 3.0f);
	/* (the target's motion over those updates, world units a second) */
	scale_vector3d(target_velocity, capped / TICKS_PER_SECOND, &predicted);
	squared = dot_product3d(&predicted, &predicted);
	if (squared > 0.25f)
		scale_vector3d(&predicted, 0.5f / sqrtf(squared), &predicted);
	add_vectors3d(&predicted, &offset, direction);
	*distance = MAX(magnitude3d(direction), 0.0001f);
	*ticks = h3_melee_dash_ticks(dash, *distance);
	impact->x = from->x + direction->i, impact->y = from->y + direction->j, impact->z = from->z + direction->k;
	if (normalize3d(direction) == 0.0f)
		*direction = *forward;
}

/* (clamp_velocity) VELOCITY (world units a second) held near the dash's starting velocity as it ends */
static void h3_melee_dash_clamp(struct h3_melee_dash const *dash, real_vector3d *velocity)
{
	real speed = magnitude3d(velocity), top = magnitude3d(&dash->initial_velocity) + 0.8f, across;
	real_vector3d offset, previous;

	if (speed > top)
		scale_vector3d(velocity, top / speed, velocity);
	previous = *velocity;
	vector_from_points3d((real_point3d const *)velocity, (real_point3d const *)&dash->initial_velocity, &offset);
	across = normalize3d(&offset);
	if (across > 1.2f)
	{
		real excess = across - 1.2f, back = -dot_product3d(&previous, &offset);

		if (back <= excess)
			excess = back;
		if (excess > 0.0f)
			point_from_line3d((real_point3d const *)&previous, &offset, excess, (real_point3d *)velocity);
	}
	if (velocity->k - dash->initial_velocity.k > 0.3f)
		velocity->k = dash->initial_velocity.k + 0.3f;
}

/* a biped's feet for the dash: the bottom of its capsule (biped_get_melee_target_physics_pill less its radius) */
static void h3_melee_dash_feet(long object_index, real_point3d *feet, real *radius)
{
	real height = 0.0f;

	*radius = 0.0f;
	if (object_get_type(object_index) == _object_type_biped)
	{
		biped_get_physics_pill(object_index, feet, &height, radius);
		feet->z -= *radius;
	}
	else
		*feet = object_get(object_index)->object.position;
}

/* (title_rules.h lunge_start; h2_spec_play.c's spec_lunge_start) the dash of the striker in lunge SLOT starts at
TARGET_INDEX */
void h3_spec_melee_lunge_start(long slot, long unit_index, long target_index)
{
	struct unit_datum const *unit = unit_get(unit_index);
	struct h3_melee_dash *dash;
	struct unit_datum const *target = unit_try_and_get(target_index);
	real_vector3d velocity;

	if (slot < 0 || slot >= H3_MELEE_SLOTS)
		return;
	dash = &h3_melee_dash[slot];
	memset(dash, 0, sizeof(*dash));
	scale_vector3d(&unit->object.translational_velocity, TICKS_PER_SECOND, &velocity);
	limit3d(&velocity, 1.5f);
	dash->initial_velocity = velocity;
	dash->lead = target && target->unit.player_index != NONE;
}

/* (title_rules.h lunge_update; h2_spec_play.c's spec_lunge_ease) one update of the dash of the striker in lunge SLOT
at TARGET_INDEX, the bodies touching CONTACT apart: the striker's velocity for it; FALSE when it is over */
boolean h3_spec_melee_lunge_step(long slot, long unit_index, long target_index, real contact)
{
	struct unit_datum *unit = unit_get(unit_index);
	struct object_datum const *target = object_get(target_index);
	struct h3_melee_dash *dash;
	real_point3d from, to, impact;
	real_vector3d target_velocity, direction, displacement, out;
	real from_radius, to_radius, distance, ticks, tick = 1.0f / TICKS_PER_SECOND;
	boolean finished = FALSE;

	if (slot < 0 || slot >= H3_MELEE_SLOTS)
		return FALSE;
	dash = &h3_melee_dash[slot];
	h3_melee_dash_feet(unit_index, &from, &from_radius);
	h3_melee_dash_feet(target_index, &to, &to_radius);
	scale_vector3d(&target->object.translational_velocity, TICKS_PER_SECOND, &target_velocity);
	h3_melee_dash_predict(dash, &from, &to, to_radius, &target_velocity, &unit->unit.aiming_vector, &impact, &direction, &distance, &ticks);
	/* (his own velocity now, world units a second) */
	scale_vector3d(&unit->object.translational_velocity, TICKS_PER_SECOND, &out);
	if (!dash->initialized)
	{
		dash->initial_speed = dot_product3d(&target_velocity, &direction);
		dash->target = impact;
		dash->direction = direction;
		dash->target_velocity = target_velocity;
		dash->distance = distance;
		dash->duration = MIN(30, (long)((dash->fast ? 6.0f : 2.0f) + ticks + 0.5f));
		dash->rate = h3_melee_dash_rate(distance, dash->count, dash->fast);
		out.i = out.j = out.k = 0.0f;
		dash->initialized = TRUE;
	}
	else
	{
		real cosine = PIN(dot_product3d(&dash->direction, &direction), -1.0f, 1.0f), angular = acosf(cosine) * TICKS_PER_SECOND;

		if (distance < 5.0f && angular < 18.849556f)
		{
			real along = MAX(dot_product3d(&out, &dash->direction), 0.0f);

			point_from_line3d((real_point3d const *)&out, &dash->direction, -along, (real_point3d *)&out);
			point_from_line3d((real_point3d const *)&out, &direction, along, (real_point3d *)&out);
			dash->target = impact;
			dash->direction = direction;
			dash->target_velocity = target_velocity;
			dash->distance = distance;
			if (!dash->decelerating)
			{
				dash->rate = MAX(dash->rate, h3_melee_dash_rate(distance, dash->count, dash->fast));
				dash->duration = MAX(dash->duration, MIN(30, (long)((dash->fast ? 6.0f : 2.0f) + distance + 0.5f)));
			}
		}
		else
			dash->initialized = FALSE;
	}
	if (dash->initialized)
	{
		real rate = dash->rate, acceleration = rate / 3.0f, stopping = MAX(rate * 2.0f * 0.0f + rate * 3.0f * 0.5f, 0.0f);
		real speed, relative_speed, relative_distance = 0.0f, current_stopping, next, next_stopping;

		scale_vector3d(&out, tick, &displacement);
		speed = dot_product3d(&displacement, &dash->direction);
		relative_speed = -dot_product3d(&dash->target_velocity, &dash->direction) * tick;
		current_stopping = MAX((speed * 2.0f + speed * 3.0f) * 0.5f, 0.0f);
		next = speed + acceleration;
		next_stopping = MAX((next * 3.0f + (next + speed)) * 0.5f, 0.0f);
		if (relative_speed > 0.0f || dash->lead || dash->fast)
			relative_distance = relative_speed * 1.5f;
		if (rate < 0.001f)
		{
			dash->remaining = 0;
			dash->decelerating = dash->finished = TRUE;
		}
		else if (!dash->decelerating && dash->distance > current_stopping + relative_distance && (real)(dash->duration - dash->elapsed) > 3.0f)
		{
			if (dash->elapsed < 3 && dash->distance > next_stopping + relative_distance)
			{
				real increase = rate - speed <= acceleration ? rate - speed : acceleration;
				real to_cruise;

				point_from_line3d((real_point3d const *)&displacement, &dash->direction, increase, (real_point3d *)&displacement);
				to_cruise = (3.0f - (real)dash->elapsed) * ((increase + speed + rate) * 0.5f) + stopping;
				dash->remaining = (long)((real)(long)(floorf((dash->distance - to_cruise) / rate) + 0.5f) + (3.0f - (real)dash->elapsed) + 2.0f);
			}
			else
				dash->remaining = (long)((real)(long)(floorf((dash->distance - stopping) / rate) + 0.5f) + 2.0f);
		}
		else
		{
			real_vector3d way = displacement;
			real length = normalize3d(&way);

			if (!dash->decelerating)
			{
				real minimum = PIN(dash->initial_speed * 1.5f, 0.0f, 3.5f) * tick, relative_minimum = MAX(relative_speed * -1.5f, 0.0f);

				dash->decelerating = TRUE;
				dash->minimum_speed = minimum <= relative_minimum ? minimum : relative_minimum;
				dash->deceleration = (length - dash->minimum_speed) / 3.0f;
				if (dash->deceleration <= 0.0001f)
					dash->finished = TRUE;
			}
			if (dash->finished || length < dash->minimum_speed)
			{
				dash->remaining = 0;
				dash->finished = TRUE;
			}
			else if (length - dash->deceleration < dash->minimum_speed)
			{
				dash->remaining = 0;
				dash->finished = TRUE;
				point_from_line3d((real_point3d const *)&displacement, &way, -(length - dash->minimum_speed), (real_point3d *)&displacement);
			}
			else
			{
				point_from_line3d((real_point3d const *)&displacement, &way, -dash->deceleration, (real_point3d *)&displacement);
				dash->remaining = (long)(floorf(length / dash->deceleration - 0.5f) + 0.5f);
			}
		}
		scale_vector3d(&displacement, TICKS_PER_SECOND, &out);
	}
	dash->elapsed++;
	if (dash->distance > 5.0f || !dash->initialized || dash->finished || dash->remaining <= 0 || dash->elapsed >= dash->duration + 6)
		finished = TRUE;
	/* (this engine's: no further than where the bodies touch) */
	{
		real dx = to.x - from.x, dy = to.y - from.y, gap = sqrtf(dx * dx + dy * dy) - contact;
		real across = sqrtf(out.i * out.i + out.j * out.j) * tick;

		if (gap <= 0.002f)
			finished = TRUE, out.i = out.j = 0.0f;
		else if (across > gap)
			scale_vector3d(&out, gap / across, &out);
	}
	if (finished)
		h3_melee_dash_clamp(dash, &out);
	unit->object.translational_velocity.i = out.i * tick;
	unit->object.translational_velocity.j = out.j * tick;
	if (!finished)
	{
		real_vector3d level = out;

		level.k = 0.0f;
		if (normalize3d(&level) > 0.0f)
		{
			/* (+ the ground's braking this update: 0.32 wu/s an update, the player's ramp with the stick let go) */
			unit->object.translational_velocity.i += level.i * 0.32f / TICKS_PER_SECOND;
			unit->object.translational_velocity.j += level.j * 0.32f / TICKS_PER_SECOND;
		}
	}
	SET_FLAG(unit->object.flags, _object_at_rest_bit, FALSE);
	if (h2_spec_play_logging())
		platform_log("h3 dash %ld: update %ld of %ld: %.3f wu to go, rate %.3f wu an update, speed %.2f wu/s across the ground%s", (long)game_time_get(),
			dash->elapsed, dash->duration, dash->distance, dash->rate, sqrtf(out.i * out.i + out.j * out.j), finished ? ": over" : "");
	return !finished;
}

/* ---------- the lunge's update and its blow */

/* (h3_spec_rules.c, each tick of a Halo 3 level, before the objects move) its strikes' ways to their targets
(h2_spec_play.c's lunge runtime) */
void h3_spec_melee_lunge_update(void)
{
	if (h2_spec_melee_title_lunges() && h2_spec_melee_lunge_switch())
		h2_spec_melee_lunge_run();
}

/* (title_rules.h melee_blow_target; h2_sword.c, a player's blow on a Halo 3 level that met no object) Halo 3 strikes
the one the strike went at, not what a ray from the head meets: the target of this strike's lunge, while he lives and
is still in the strike's reach from the striker's aim. NONE: none */
long h3_spec_melee_blow_target(long unit_index)
{
	long target;
	real gap, yaw, pitch;

	if (!h2_spec_melee_title_lunges() || (target = h2_spec_melee_lunge_target(unit_index, 15)) == NONE)
		return NONE;
	h2_spec_melee_measure(unit_index, target, &gap, &yaw, &pitch);
	return h3_spec_melee_reachable(gap, yaw, pitch, FALSE) ? target : NONE;
}

/* ---------- the assassination test */

/* (damage.c, a damage effect lethal to the unsuspecting - an assassination - on a Halo 3 level) whether the unit is
killed outright by damage from POINT: Halo 3's unit_can_be_assassinated (tu/objectslibxbox/units.cpp:4071, 0x327440, Aaron
Summers' Halo 3 decomp at f0728e3) and its gate in object_cause_damage (tu/objectslibxbox/damage.cpp:3966-3979). A biped
only, not one whose definition says never; not seated (damage_unit_seat_allows_assassination wants the seat's flag bit
20, which the make does not carry); taken when the point is within k_unit_assassination_angle (75 degrees,
1.30899692 rad) of straight behind the body's facing, across the ground (facing . body-to-point < -cos 75); and never
by a teammate. Halo CE's test (unit_unsuspecting) took any hit from the back half (90 degrees each way). Not ported:
retail's other way in for an AI, an actor in behavior mode 1 or under 0.2 s from its first danger (units.cpp
units_actor_is_unsuspecting), which this engine's actors do not keep; an asleep one (the CE action) stands in for it */
boolean h3_spec_unit_can_be_assassinated(long unit_index, real_point3d const *point, short owner_team_index)
{
	struct unit_datum *unit = unit_try_and_get(unit_index);
	real_vector2d to_point, facing;
	real length;

	if (!unit || unit->object.type != _object_type_biped || unit->object.parent_object_index != NONE ||
		TEST_FLAG(unit_definition_get(unit->definition_index)->unit.flags, _unit_never_unsuspecting_bit))
	{
		return FALSE;
	}
	if (owner_team_index != NONE && unit->object.owner_team_index != NONE && !game_team_is_enemy(owner_team_index, unit->object.owner_team_index))
		return FALSE;
	if (unit->unit.actor_index != NONE && actor_get(unit->unit.actor_index)->state.action == _actor_action_sleep)
		return TRUE;
	to_point.i = point->x - unit->object.bounding_sphere_center.x;
	to_point.j = point->y - unit->object.bounding_sphere_center.y;
	length = sqrtf(to_point.i * to_point.i + to_point.j * to_point.j);
	if (length == 0.0f)
		return FALSE;
	to_point.i /= length, to_point.j /= length;
	facing.i = unit->object.forward.i, facing.j = unit->object.forward.j;
	length = sqrtf(facing.i * facing.i + facing.j * facing.j);
	if (length == 0.0f)
		return FALSE;
	facing.i /= length, facing.j /= length;
	length = facing.i * to_point.i + facing.j * to_point.j;
	if (h2_spec_play_logging())
		platform_log("h3 assassination %ld: %lx struck from %.0f degrees off his facing: %s", (long)game_time_get(), (unsigned long)unit_index,
			acosf(PIN(length, -1.0f, 1.0f)) * 57.29578f, length < -cosf(1.30899692f) ? "from behind, an assassination" : "not from behind");
	return length < -cosf(1.30899692f);
}


/* ---------- the energy sword and the gravity hammer (h2_sword.c's sword runtime)

Halo 3's lunging weapons run h2_sword.c's swing, lunge and dash; these are the rules where Halo 3's go another way */

/* a weapon with an area damage of its own: the gravity hammer */
static boolean h3_sword_is_hammer(struct weapon_definition const *definition)
{
	return definition->weapon.port_melee_area_damage != NONE && definition->weapon.port_melee_area_damage != 0;
}

/* (title_rules.h sword_lunge_range) the original's sword lunges at a Spartan 2.6 units away and not at 2.7, its hammer
at 1.8 and not at 1.9, between the two bodies' origins - 0.12 past the weapons' own 2.5 and 1.75 */
real h3_spec_sword_lunge_range(real range)
{
	return range + (range > 0.0f ? 0.12f : 0.0f);
}

/* (title_rules.h sword_plain_strike) the gravity hammer struck with the melee button: Halo 3 gives the fire button's
swing the weapon's lunge damage and its explosion, and the melee button's strike the weapon's first melee damage
alone - 80 points, a Spartan's shield and 10 more, where the swing kills. HALO_H3_HAMMER_MELEE=0: every strike a swing,
as before */
boolean h3_spec_sword_plain_strike(long definition_index, boolean by_trigger)
{
	struct weapon_definition const *definition = weapon_definition_get(definition_index);

	return !by_trigger && h3_sword_is_hammer(definition) &&
		!(HALO_ENV_ONCE("HALO_H3_HAMMER_MELEE") && !atoi(HALO_ENV_ONCE("HALO_H3_HAMMER_MELEE")));
}

/* (a gravity hammer swung at no one in its lunge's reach) how many updates sooner its blow comes */
#define HAMMER_PLAIN_SWING_SOONER 2

/* (title_rules.h sword_swing_alone) the gravity hammer swung at no one: the original's swing bursts 4 updates after the
trigger; this engine's swing strikes 6 after it, so its blow comes two updates sooner. The swing is as long as before */
void h3_spec_sword_swing_alone(long definition_index, char *ticks, char *attack_tick)
{
	if (h3_sword_is_hammer(weapon_definition_get(definition_index)) && *attack_tick + HAMMER_PLAIN_SWING_SOONER < *ticks)
		*attack_tick = (char)(*attack_tick + HAMMER_PLAIN_SWING_SOONER);
}

/* (title_rules.h sword_dash_ticks) the blow lands when the original's does. Its sword strikes 7 updates after the
trigger out to 1.5 units and an update later for each half unit past that (8 at 2, 9 at 2.5, 10 at 2.6); its hammer 8
updates after it out to 1.6 units and 9 at 1.7 and 1.8. This engine's swing strikes 7 and 6 updates after the
trigger */
long h3_spec_sword_dash_ticks(long definition_index, real distance)
{
	if (h3_sword_is_hammer(weapon_definition_get(definition_index)))
		return distance > 1.65f ? 3 : 2;
	return distance > 1.55f ? (long)ceilf((distance - 1.55f) / 0.5f) : 0;
}

/* (title_rules.h sword_blow_blast) the gravity hammer: every swing of it bursts. The original makes the hammer's
explosion half a world unit in front of the one who swings it, a little to the right and a third of a unit above the
feet, whether the swing met anything or not: a Spartan 2 units away loses 37 points to a swing that never touched him,
one at 1.9 units 44. A body the swing does meet takes the blast (80, its most) and then the hammer's own hit, which
kills a Spartan the blast has stripped. The one who swings takes nothing from the blast.
HALO_H3_HAMMER_BLAST=0: the swing's own hit alone, as before */
#define HAMMER_BLAST_FORWARD 0.5f
#define HAMMER_BLAST_RIGHT 0.15f
#define HAMMER_BLAST_UP 0.33f
void h3_spec_sword_blow_blast(long unit_index, long damage_effect_index, boolean log)
{
	static int off = -1;
	struct unit_datum *unit = unit_get(unit_index);
	struct damage_data damage;
	real_vector3d forward = unit->unit.aiming_vector;
	real_point3d point = unit->object.position;
	boolean guarded;

	if (off < 0)
		off = getenv("HALO_H3_HAMMER_BLAST") && !atoi(getenv("HALO_H3_HAMMER_BLAST"));
	if (off || damage_effect_index == NONE || damage_effect_index == 0)
		return;
	forward.k = 0.0f;
	if (normalize3d(&forward) < 0.001f)
	{
		forward = unit->object.forward;
		forward.k = 0.0f;
		normalize3d(&forward);
	}
	point.x += forward.i * HAMMER_BLAST_FORWARD + forward.j * HAMMER_BLAST_RIGHT;
	point.y += forward.j * HAMMER_BLAST_FORWARD - forward.i * HAMMER_BLAST_RIGHT;
	point.z += HAMMER_BLAST_UP;
	damage_data_new(&damage, damage_effect_index);
	damage.location = unit->object.location;
	damage.owner_object_index = unit_index;
	damage.owner_team_index = unit->object.owner_team_index;
	damage.owner_player_index = unit->unit.player_index;
	damage.origin = point;
	damage.epicenter = point;
	damage.direction = forward;
	guarded = TEST_FLAG(unit->object.damage_flags, _object_cannot_take_damage_bit);
	SET_FLAG(unit->object.damage_flags, _object_cannot_take_damage_bit, TRUE);
	area_of_effect_cause_damage(&damage, NONE);
	unit = unit_get(unit_index);
	SET_FLAG(unit->object.damage_flags, _object_cannot_take_damage_bit, guarded);
	if (log)
		platform_log("h3 hammer %ld: the swing's blast at %.3f %.3f %.3f", (long)game_time_get(), point.x, point.y, point.z);
}
