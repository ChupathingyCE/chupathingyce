/*
UNIT_DAMAGE_HALO2.C

What a Halo 2 unit does when damage reaches it (unit_damage_halo2.h).
damage_halo2_apply_to_object reports each object's share of a hit; a
unit picks its reaction (a soft or hard flinch, or a death) and plays it
from the blow's side, remembers the attacker for the kill's credit (the
score reads the four damage sources, game_engine_halo2.c) and on a fatal
hit dies: its player and its actor let go of it and its hands drop their
weapons, after the death clip's primary event if it has one.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/characters/unit_object_type.cpp; each function cites its original.
What isn't here yet, each where Kirk has it: the lethal region's grenade,
the camera's feedback, the lingering damage report, camouflage,
dialogue, the AI's reports and impulses,
the actor's death fire, the stun, the biped's death
(K biped_on_death: the ragdoll and the flashlight), the garbage timer, the
riders' exit, the holstered weapons, equipment and grenades, and the
interrupted actions.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "units/unit_damage_halo2.h"
#include "units/units_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "game/players_halo2.h"
#include "game/game_engine_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "ai/ai_halo2.h"
#include "units/unit_animation_halo2.h"
#include "units/bipeds_halo2.h"
#include "animations/animation_state_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>

/* ---------- constants */

enum
{
	/* K e_damage_category (damage.h) */
	_unit_damage_halo2_category_driver_credit = 9,
};

#define UNIT_DAMAGE_HALO2_ENEMY_KILL_GAP_SECONDS 4.0f /* K k_enemy_kill_gap_seconds */

enum
{
	/* K's bits of the unit tag's flags (unit_object_type.cpp,
	unit_animation_control.h) and of the unit's state_flags (unit_record.h) */
	_unit_damage_halo2_destroy_on_death_bit = 1,
	_unit_damage_halo2_limit_flinch_bit = 7,
	_unit_damage_halo2_fixed_hit_facing_bit = 9,
	_unit_damage_halo2_aggressive_state_bit = 5,
	_unit_damage_halo2_ignore_reaction_state_bit = 19,
	/* K's hit rules of the damage effect (unit_object_type.cpp) */
	_unit_damage_halo2_hit_override_soft_limit_bit = 2,
	_unit_damage_halo2_hit_suppress_reaction_bit = 4,
	UNIT_DAMAGE_HALO2_HIT_FORCE_REACTION = 0x4000,
	/* K k_minimum_weapon_drop_ticks, k_multiplayer_side_override_variant */
	UNIT_DAMAGE_HALO2_MINIMUM_WEAPON_DROP_TICKS = 1,
	UNIT_DAMAGE_HALO2_MULTIPLAYER_SIDE_OVERRIDE_VARIANT = 2,
};

#define UNIT_DAMAGE_HALO2_STRONG_DEATH_IMPULSE 10.0f /* K k_strong_death_impulse */
#define UNIT_DAMAGE_HALO2_BLEND_SECONDS 0.1335f /* K k_damage_blend_seconds */
#define UNIT_DAMAGE_HALO2_EIGHTH_TURN 0.7853982f /* K k_unit_eighth_turn */
#define UNIT_DAMAGE_HALO2_HIT_SIDE_LIMIT 2.159845f /* K k_unit_hit_side_limit: 123.75 degrees */
#define UNIT_DAMAGE_HALO2_EARLIEST_DROP_FRACTION 0.25f /* K k_earliest_drop_fraction */
#define UNIT_DAMAGE_HALO2_LATEST_DROP_FRACTION 0.75f /* K k_latest_drop_fraction */

/* ---------- private code */

/* K unit_get_flinch_severity (@retail 0xc96b0): an actor's character
thresholds first (a hard flinch for either), else the unit tag's, a hard
flinch for body damage only */
static long unit_damage_halo2_flinch_severity(
	long unit_index,
	struct unit_definition_halo2 const *definition,
	real shield_damage,
	real body_damage)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);

	if (unit->actor_index != NONE)
	{
		struct actor_halo2 const *actor = actor_halo2_get(unit->actor_index);
		struct character_vitality_halo2 const *limits = actor ? character_halo2_block(actor->character_index,
			offsetof(struct character_definition_halo2, vitality_settings), sizeof(struct character_vitality_halo2), 0) : NULL;

		if (limits)
		{
			if (shield_damage > limits->hard_shield_flinch_threshold || body_damage > limits->hard_body_flinch_threshold)
				return _unit_animation_halo2_reaction_hard;
			if (shield_damage > limits->soft_shield_flinch_threshold || body_damage > limits->soft_body_flinch_threshold)
				return _unit_animation_halo2_reaction_soft;
			return _unit_animation_halo2_reaction_none;
		}
	}
	if (body_damage > definition->unit.hard_ping_threshold)
		return _unit_animation_halo2_reaction_hard;
	if (body_damage > definition->unit.soft_ping_threshold || shield_damage > definition->unit.soft_ping_threshold)
		return _unit_animation_halo2_reaction_soft;
	return _unit_animation_halo2_reaction_none;
}

/* K unit_choose_damage_reaction (@retail 0xc9770): a death for a fatal
blow (strong, airborne, over the hard death threshold, or grounded), else
a flinch by severity; aggressive units and players get a soft one at most.
(The campaign's no-hard-reactions modifier comes with the campaign) */
static long unit_damage_halo2_choose_reaction(
	long unit_index,
	struct unit_definition_halo2 const *definition,
	boolean fatal,
	boolean strong,
	boolean airborne_death,
	boolean limit_to_soft,
	boolean force_hard,
	real shield_damage,
	real body_damage)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long result = _unit_animation_halo2_reaction_none;

	if (fatal)
	{
		if (strong)
			result = _unit_animation_halo2_death_strong;
		else if (airborne_death)
			result = _unit_animation_halo2_death_airborne;
		else if (definition->unit.hard_death_threshold > 0.0f &&
			unit->object.recent_body_damage + body_damage > definition->unit.hard_death_threshold)
		{
			result = _unit_animation_halo2_death_over_threshold;
		}
		else
			result = _unit_animation_halo2_death_grounded;
	}
	else if (!((unit->object.vitality_flags >> _damage_halo2_body_depleted_bit) & 1))
	{
		long severity = unit_damage_halo2_flinch_severity(unit_index, definition, shield_damage, body_damage);

		if (force_hard)
			result = _unit_animation_halo2_reaction_hard;
		else if (limit_to_soft && severity > _unit_animation_halo2_reaction_soft)
			result = _unit_animation_halo2_reaction_soft;
		else
			result = severity;
		if (((unit->state_flags >> _unit_damage_halo2_aggressive_state_bit) & 1) || unit->controlling_player != NONE)
		{
			if (result > _unit_animation_halo2_reaction_soft)
				result = _unit_animation_halo2_reaction_soft;
		}
	}
	return result;
}

/* K weapon_cannot_be_put_away (weapons.cpp @retail 0x101240) */
static boolean unit_damage_halo2_weapon_cannot_be_put_away(
	long weapon_index)
{
	struct object_halo2 const *weapon = object_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon ?
		tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->definition_index) : NULL;

	return definition && ((definition->flags >> _weapon_definition_halo2_cannot_be_stowed_bit) & 1);
}

/* K planar_normalize (vector2f_normalize.h): the length, 0 and unchanged
below 0.0001 */
static real unit_damage_halo2_normalize2d(
	real *x,
	real *y)
{
	real length = (real)sqrt(*x * *x + *y * *y);

	if (fabsf(length) < 0.0001f)
		return 0.0f;
	*x *= 1.0f / length;
	*y *= 1.0f / length;
	return length;
}

/* K vector2f_signed_angle_between (vector_angle_and_perpendicular.cpp
@retail 0x11cc90): negative clockwise */
static real unit_damage_halo2_signed_angle(
	real from_x,
	real from_y,
	real to_x,
	real to_y)
{
	real dot = from_x * to_x + from_y * to_y;
	real angle = (real)acos(dot < -1.0f ? -1.0f : (dot > 1.0f ? 1.0f : dot));

	if (from_x * to_y - from_y * to_x < 0.0f)
		angle = 0.0f - angle;
	return angle;
}

/* ---------- public code */

void unit_damage_halo2_set_reaction_to_damage(
	long unit_index,
	struct unit_damage_halo2_report *report)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct object_halo2_header const *header = object_halo2_header_get(unit_index);
	struct unit_definition_halo2 const *definition;
	boolean is_biped, fatal, strong, airborne_death = FALSE, limit_to_soft = FALSE, force_hard = FALSE;

	report->reaction_type = _unit_animation_halo2_reaction_none;
	if (!unit || !header || !(definition = tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG, unit->object.definition_index)))
		return;
	is_biped = header->type == _object_halo2_biped;
	fatal = report->body_depleted;
	strong = fatal && report->impulse >= UNIT_DAMAGE_HALO2_STRONG_DEATH_IMPULSE;
	/* an airborne death needs its animation (K unit_animation_has_action) */
	if (fatal && is_biped && biped_halo2_is_airborne(unit_index))
	{
		struct animation_state_halo2 *state = animation_state_halo2_get(unit_index);

		long const current = string_id_halo2_resolve(_halo2_string_id_current);

		airborne_death = state && animation_state_halo2_animation_get(state,
			string_id_halo2_resolve(_halo2_animation_death_airborne), current, current).index != NONE;
	}
	/* (a shield drain's stun of a biped, K biped_start_stun, comes with the stun) */
	if (report->no_reaction || ((report->effect_flags >> _unit_damage_halo2_hit_suppress_reaction_bit) & 1) ||
		((unit->state_flags >> _unit_damage_halo2_ignore_reaction_state_bit) & 1))
	{
		return;
	}
	/* flying bipeds and vehicles take a soft flinch at most */
	if ((is_biped && biped_halo2_get(unit_index)->physics_mode == _biped_halo2_physics_flying) ||
		header->type == _object_halo2_vehicle)
	{
		limit_to_soft = TRUE;
	}
	else if (report->force_reaction)
	{
		force_hard = TRUE;
	}
	else
	{
		if (unit->controlling_player != NONE)
			limit_to_soft = TRUE;
		if (((definition->unit.flags >> _unit_damage_halo2_limit_flinch_bit) & 1) &&
			!((report->effect_flags >> _unit_damage_halo2_hit_override_soft_limit_bit) & 1))
		{
			limit_to_soft = TRUE;
		}
		if ((unit->state_flags >> _unit_damage_halo2_aggressive_state_bit) & 1)
			limit_to_soft = TRUE;
		if (unit->death_delay_ticks > 0)
			limit_to_soft = TRUE;
	}
	if (report->effect_flags & UNIT_DAMAGE_HALO2_HIT_FORCE_REACTION)
		force_hard = TRUE;
	report->reaction_type = unit_damage_halo2_choose_reaction(unit_index, definition, fatal, strong, airborne_death,
		limit_to_soft, force_hard, unit->object.recent_shield_damage + report->shield_damage,
		unit->object.recent_body_damage + report->body_damage);
}

/* K unit_play_damage_reaction (@retail 0xc98a0): the blow's side from its
direction against the unit's facing (behind within 45 degrees, in front
past 123.75, else by the angle's sign), the hit reaction played; an
indexed clip blends in over 0.1335 s and marks the hit's blend. A death's
weapons wait for the clip's first primary event, or a random time in its
middle half (the deterministic seed), at least a tick; a failed death
freezes the pose, and a unit that is destroyed on death would be. (K's
turn to the blow needs the actions' pose of NONE, which a unit without a
pose never has; a destroy on death comes with the damage's destruction) */
boolean unit_damage_halo2_play_damage_reaction(
	long unit_index,
	long reaction_type,
	short variant,
	real_vector3d const *direction)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct main_halo2_current_game const *game = main_halo2_current_game();
	struct main_halo2_game_time const *time = main_halo2_game_time();
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	real angle = 0.0f, magnitude;
	boolean played_indexed_animation = FALSE, accepted;
	short side;

	if (!unit || !control)
		return FALSE;
	if (direction)
	{
		real toward_x = direction->i, toward_y = direction->j;
		real facing_x = unit->object.forward.i, facing_y = unit->object.forward.j;

		if (unit_damage_halo2_normalize2d(&toward_x, &toward_y) > 0.0f &&
			unit_damage_halo2_normalize2d(&facing_x, &facing_y) > 0.0f)
		{
			angle = unit_damage_halo2_signed_angle(toward_x, toward_y, facing_x, facing_y);
		}
	}
	magnitude = fabsf(angle);
	if (UNIT_DAMAGE_HALO2_EIGHTH_TURN > magnitude)
		side = _animation_halo2_hit_back;
	else if (magnitude > UNIT_DAMAGE_HALO2_HIT_SIDE_LIMIT)
		side = _animation_halo2_hit_front;
	else
		side = angle > 0.0f ? _animation_halo2_hit_positive_angle : _animation_halo2_hit_negative_angle;
	/* in multiplayer, variant 2 of a death over the threshold asks for one side */
	if (game && game->options.game_mode == _main_halo2_game_mode_multiplayer &&
		variant == UNIT_DAMAGE_HALO2_MULTIPLAYER_SIDE_OVERRIDE_VARIANT)
	{
		if (reaction_type == _unit_animation_halo2_death_over_threshold)
			side = _animation_halo2_hit_positive_angle;
	}
	else if (variant == NONE)
	{
		variant = 0;
	}
	accepted = unit_animation_halo2_play_hit_reaction(unit_index, reaction_type, side, variant, &played_indexed_animation,
		&side, &variant);
	if (!accepted && reaction_type < _unit_animation_halo2_death_grounded)
		return FALSE;
	unit = unit_halo2_get(unit_index);
	control = unit_animation_halo2_control(unit_index);
	if (played_indexed_animation)
	{
		object_halo2_blend_node_orientations(unit_index, UNIT_DAMAGE_HALO2_BLEND_SECONDS);
		control->flags |= UNIT_ANIMATION_HALO2_PLAYING_IMPULSE_FLAG;
	}
	if (reaction_type >= _unit_animation_halo2_death_grounded)
	{
		long primary = unit->primary_weapon_slot != NONE ? unit->weapon_object_indices[unit->primary_weapon_slot] : NONE;
		long offhand = unit->secondary_weapon_slot != NONE ? unit->weapon_object_indices[unit->secondary_weapon_slot] : NONE;

		if (played_indexed_animation && reaction_type != _unit_animation_halo2_death_strong &&
			(primary == NONE || !unit_damage_halo2_weapon_cannot_be_put_away(primary)) &&
			(offhand == NONE || !unit_damage_halo2_weapon_cannot_be_put_away(offhand)))
		{
			real event_time = unit_animation_halo2_get_event_time(unit_index);
			long ticks;

			if (!(event_time >= 0.0f))
			{
				real duration, fraction;

				unit_animation_halo2_get_elapsed_time(unit_index, &duration);
				fraction = (real)main_halo2_random(main_halo2_deterministic_seed()) * (1.0f / 65535.0f);
				event_time = duration * UNIT_DAMAGE_HALO2_EARLIEST_DROP_FRACTION +
					(duration * UNIT_DAMAGE_HALO2_LATEST_DROP_FRACTION - duration * UNIT_DAMAGE_HALO2_EARLIEST_DROP_FRACTION) * fraction;
			}
			ticks = (long)floorf((time ? (real)time->ticks_per_second : 30.0f) * event_time + 0.5f);
			unit->weapon_drop_ticks = (signed char)(ticks > UNIT_DAMAGE_HALO2_MINIMUM_WEAPON_DROP_TICKS ? ticks :
				UNIT_DAMAGE_HALO2_MINIMUM_WEAPON_DROP_TICKS);
		}
		else
		{
			unit->weapon_drop_ticks = 0;
		}
		if (side == _animation_halo2_hit_back)
			control->flags |= UNIT_ANIMATION_HALO2_HIT_FROM_BEHIND_FLAG;
		else
			control->flags &= (unsigned short)~UNIT_ANIMATION_HALO2_HIT_FROM_BEHIND_FLAG;
		if (!accepted)
		{
			struct animation_state_halo2 *state = animation_state_halo2_get(unit_index);

			if (state)
				state->flags |= ANIMATION_STATE_HALO2_IS_FROZEN_FLAG;
			control->flags |= UNIT_ANIMATION_HALO2_HOLDS_DEATH_POSE_FLAG;
		}
	}
	return FALSE;
}


/* K unit_remember_attacker (@retail 0xca700): the hit added to each slot of
the same player or object, else a free slot or the oldest that isn't the
largest; a hostile fatal hit counts a kill for the responsible unit (its
driver for driver credit, else its gunner). (The AI's reset of the count
comes with the AI: multiplayer runs none) */
void unit_damage_halo2_remember_attacker(
	long unit_index,
	real amount,
	short damage_category,
	boolean was_fatal,
	long attacker_player_index,
	short attacker_team,
	long attacker_object_index,
	unsigned char damage_code)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	struct unit_halo2 *responsible = NULL;
	struct player_halo2 const *player;
	long now = time ? time->game_time : 0;
	boolean found = FALSE;
	long i, last;

	if (!unit)
		return;
	for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
	{
		struct unit_halo2_damage_source *source = &unit->damage_sources[i];

		if ((attacker_player_index != NONE && source->player_index == attacker_player_index) ||
			(attacker_object_index != NONE && source->object_index == attacker_object_index))
		{
			source->amount += amount;
			source->time = now;
			unit->damage_codes[i] = damage_code;
			found = TRUE;
		}
	}
	if (!found)
	{
		short slot = NONE;

		for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
		{
			if (unit->damage_sources[i].time == NONE)
			{
				slot = (short)i;
				break;
			}
		}
		if (slot == NONE)
		{
			short largest = 0;

			for (i = 1; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
				if (unit->damage_sources[i].amount > unit->damage_sources[largest].amount)
					largest = (short)i;
			for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
			{
				if (i != largest && (slot == NONE ||
					(unsigned long)unit->damage_sources[i].time < (unsigned long)unit->damage_sources[slot].time))
				{
					slot = (short)i;
				}
			}
		}
		unit->damage_sources[slot].object_index = attacker_object_index;
		unit->damage_sources[slot].player_index = attacker_player_index;
		unit->damage_sources[slot].amount = amount;
		unit->damage_sources[slot].time = now;
		unit->damage_codes[slot] = damage_code;
	}
	if (!was_fatal || attacker_team == NONE || !game_allegiances_halo2_team_hostile(unit->team, attacker_team))
		return;
	player = attacker_player_index != NONE ? player_halo2_get(attacker_player_index) : NULL;
	if (player && player->unit_index != NONE)
		responsible = unit_halo2_get(player->unit_index);
	if (!responsible)
	{
		responsible = attacker_object_index != NONE ? unit_halo2_get(attacker_object_index) : NULL;
		if (!responsible)
			return;
	}
	if (damage_category == _unit_damage_halo2_category_driver_credit)
	{
		if (responsible->driver_index != NONE && unit_halo2_get(responsible->driver_index))
			responsible = unit_halo2_get(responsible->driver_index);
	}
	else if (responsible->gunner_index != NONE && unit_halo2_get(responsible->gunner_index))
		responsible = unit_halo2_get(responsible->gunner_index);
	if ((responsible->object.vitality_flags >> _damage_halo2_body_depleted_bit) & 1)
		return;
	last = responsible->last_enemy_kill_time;
	if (last == NONE || (real)(now - last) * (time ? time->seconds_per_tick : 1.0f / 30.0f) > UNIT_DAMAGE_HALO2_ENEMY_KILL_GAP_SECONDS)
		responsible->recent_enemy_kill_count = 0;
	responsible->recent_enemy_kill_count++;
	responsible->last_enemy_kill_time = now;
}

/* K k_real_epsilon */
#define REAL_EPSILON_HALO2_DAMAGE 0.0001f

/* K unit_on_damaged (@retail 0xca0b0), the parts that exist: the hit's
reaction played, a hit between players reported (K
game_engine_player_take_hit: the victim's marker shows the hit), the
attacker remembered, then a fatal hit's death. (ours) Our report has no
nonhostile flag yet: FALSE */
void unit_damage_halo2_on_damaged(
	long unit_index,
	struct unit_damage_halo2_report const *report)
{
	real total = report->shield_damage + report->body_damage;

	if (!unit_halo2_get(unit_index))
		return;
	if (report->reaction_type > _unit_animation_halo2_reaction_none)
		unit_damage_halo2_play_damage_reaction(unit_index, report->reaction_type, report->reaction_animation_index,
			&report->direction);
	/* K: a hit between players, before the credit */
	{
		long victim_player_index = unit_halo2_get(unit_index)->controlling_player;

		if (report->owner.player_index != NONE && victim_player_index != NONE && total > REAL_EPSILON_HALO2_DAMAGE)
			game_engine_halo2_player_take_hit(report->owner.player_index, victim_player_index, FALSE);
	}
	if (report->owner.player_index != NONE || report->owner.object_index != NONE)
	{
		unit_damage_halo2_remember_attacker(unit_index, total, report->damage_category, report->body_depleted,
			report->owner.player_index, report->owner.team, report->owner.object_index, report->damage_kind);
	}
	if (report->body_depleted)
		unit_damage_halo2_on_death(unit_index);
}

/* K unit_on_death (@retail 0xcaa60), the parts that exist: the player lets
go of the unit (kept as its previous unit), the actor releases it, the
death's time, the controls cleared, the hands' weapons dropped (offhand
first) unless the unit waits for its drop ticks */
void unit_damage_halo2_on_death(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long player_index;

	if (!unit)
		return;
	player_index = unit->controlling_player;
	if (player_index != NONE && player_halo2_get(player_index))
	{
		struct player_halo2 *player = player_halo2_get(player_index);

		player->previous_unit_index = player->unit_index;
		player_halo2_set_unit(player_index, NONE);
	}
	/* the actor lets go of its unit (K actor_remove_and_adjust_drops; its
	death fire comes with the actors' alert state) */
	unit = unit_halo2_get(unit_index);
	if (unit->actor_index != NONE)
	{
		struct actor_halo2 const *actor = actor_halo2_get(unit->actor_index);

		if (actor)
			unit->last_squad_index = (short)actor->squad_index;
		actor_halo2_release(unit->actor_index);
		unit = unit_halo2_get(unit_index);
		unit->actor_index = NONE;
	}
	unit->death_time = time ? time->game_time : 0;
	unit->state_flags &= ~(1UL << _unit_halo2_controlled_bit);
	unit->input_buttons = 0;
	if (!unit->weapon_drop_ticks)
	{
		unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_offhand);
		unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_primary);
	}
}

#endif
