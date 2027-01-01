/*
TITLE_RULES.H

The rules the loaded level's title brings to code the titles share. Halo 2's
code is the mode's base, and Halo 3 borrows much of it: where a shared rule
goes another way on a Halo 3 level, the Halo 2 file asks this table instead
of asking for a Halo 3 level and calling Halo 3's code itself.

The table is picked as a level loads and let go as it goes: a direct Halo 3
level's sets Halo 3's (h3_level.c, h3_title_rules.c), and every other level
has the base one, every entry NULL or FALSE. A NULL entry means the title
has no rule of its own there, so the caller keeps Halo 2's.

Plain C types only, so any unit can include it.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef TITLE_RULES_H
#define TITLE_RULES_H

struct screen_flash_definition;

struct title_rules
{
	char const *name;

	/* ---------- damage (h2_damage.c, h2_ai.c) */

	/* (player_effect_start) a hit on a player: TRUE if the title's own
	response took it, so the stand-in damage effect's flash is not played */
	unsigned char (*damage_screen_flash)(long player_index, long definition_index, float scale, float total_damage);
	/* (player_effect_update, the tick's end) the local player's flash, the
	title's own: it draws it itself */
	void (*damage_screen_flash_update)(short local_player_index);
	/* (damage.c) whether a script keeps the object from dying */
	unsigned char (*object_cannot_die)(long object_index);
	/* (damage.c, through h2_damage_body_damaged) a hit took damage points
	off the object's body: the title's own body rules hear it, and Halo 2's
	do not */
	void (*damage_body_damaged)(long object_index, float damage);

	/* ---------- game modes (h2_assault.c, h2_territories.c) */

	/* an Assault round over that is not the game's last */
	void (*mode_round_ended)(void);
	/* a bomb planted by its carrier */
	void (*mode_bomb_planted)(long player_index);
	/* (the host) a territory taken by the player */
	void (*mode_territory_taken)(long player_index);

	/* ---------- weapons (h2_burst.c) */

	/* (weapons.c) the heat an overheated weapon loses this tick, given the
	engine's own (heat_loss, a tick's) */
	float (*weapon_overheated_heat_loss)(long weapon_index, float heat_loss);
	/* (weapons.c, the heat's update) TRUE: the weapon's heat is held this
	tick - it loses none and does not begin to overheat */
	unsigned char (*weapon_heat_held)(long weapon_index);
	/* (weapons.c, a shot's projectiles, through h2_burst_stagger_marker) the
	one marker of marker_count a trigger's shot fires from; NONE: every one */
	short (*gun_marker)(long weapon_index, short trigger_index, long owner_object_index, short marker_count);

	/* ---------- melee (h2_spec_play.c): a strike's lunge at its target

	All set or all NULL: a title with its own melee has every entry here.
	SLOT is the striker's player slot, the lunge's (h2_spec_play.c) */

	/* whether its strikes lunge at the one they go at (its reach, turn and
	dash below); NULL: the title's melee is Halo 2's */
	unsigned char (*melee_lunges)(void);
	/* (spec_melee_measure_along) the striker the next reach tests are
	about, measured toward a target whose feet are at (X, Y, Z) */
	void (*melee_striker_measure)(long biped_index, float x, float y, float z);
	/* whether a strike reaches a target GAP away across the gap between
	the bodies, YAW and PITCH from the aim (radians); TURNING: the test a
	strike in its lunge keeps as it turns */
	unsigned char (*melee_reachable)(float gap, float yaw, float pitch, unsigned char turning);
	/* of two targets in reach, whether (GAP, YAW) wins over the best so far */
	unsigned char (*melee_target_better)(float gap, float yaw, float best_gap, float best_yaw);
	/* a lunge's aim turn this update, YAW across to the target now and
	YAW_START from the aim the lunge began with */
	float (*lunge_turn)(float yaw_start, float yaw);
	/* the lunge starts at TARGET_INDEX */
	void (*lunge_start)(long slot, long unit_index, long target_index);
	/* one update of the lunge, the bodies touching at CONTACT apart (wu):
	the striker's velocity set; FALSE when it is over */
	unsigned char (*lunge_update)(long slot, long unit_index, long target_index, float contact);
	/* (h2_sword.c) a blow that met no object: the one the strike went at;
	NONE (-1): none */
	long (*melee_blow_target)(long unit_index);

	/* ---------- the sword (h2_sword.c): the title's weapons whose melee
	lunges (Halo 3: the energy sword and the gravity hammer) */

	/* the sword's runtime runs on the title's levels */
	unsigned char sword_lunges;
	/* the reach of a lunge by the weapon's own (wu) */
	float (*sword_lunge_range)(float range);
	/* whether a strike with the weapon is its plain one, no blast and no
	lunge; BY_TRIGGER: the fire button's swing, not the melee button's */
	unsigned char (*sword_plain_strike)(long definition_index, unsigned char by_trigger);
	/* a swing at no one in reach: its blow's tick (*ATTACK_TICK of the
	countdown *TICKS) */
	void (*sword_swing_alone)(long definition_index, char *ticks, char *attack_tick);
	/* a lunge's dash at a target DISTANCE away (wu): the updates the blow
	waits; NULL: Halo 2's ease decides */
	long (*sword_dash_ticks)(long definition_index, float distance);
	/* a swing's blow: the weapon's own blast with its area damage */
	void (*sword_blow_blast)(long unit_index, long damage_effect_index, unsigned char log);
};

/* (items/weapons.c) the level's title's weapon_heat_held; FALSE where it
has none */
unsigned char title_rules_weapon_heat_held(long weapon_index);

/* the loaded level's title's rules: never NULL */
struct title_rules const *title_rules(void);
/* (h3_level.c, as a level loads or goes) the level's title's rules; NULL:
the base */
void title_rules_set(struct title_rules const *rules);

#endif
