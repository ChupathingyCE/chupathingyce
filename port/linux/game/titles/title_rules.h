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
	/* whether a vehicle's guns marked staggered take their markers in turn
	(the make's unit flag) */
	unsigned char guns_stagger;
};

/* the loaded level's title's rules: never NULL */
struct title_rules const *title_rules(void);
/* (h3_level.c, as a level loads or goes) the level's title's rules; NULL:
the base */
void title_rules_set(struct title_rules const *rules);

#endif
