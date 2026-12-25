/*
GAME_MODES.H

The game modes layer (docs/modes.md): a rule set laid over a game engine, as
the gametype's further options say (the 16 bytes past the PC options,
network_rules.h: a mode byte, Hardcore, and each mode's own). The modes are
OpenCE's game types, played by their version 35 rules so that a game means
one thing on every machine: SWAT (no shields, a headshot kills) and Hardcore
(no motion sensor, no aim assist, a kill restores the killer) and
Headhunter (King of the Hill whose dead drop skulls to bring to a hill:
port/linux/game/headhunter.c) in this build; Gun Game and Infection to come.

The options reach the game as the network game's variant does
(network_game_manager.c: the host's own, a client's from its host's record)
and are read here by everything that plays by them: the variant's overrides
at the game's start, the damage and kill rules, the HUD and the aim. With
no mode and no Hardcore, nothing here changes the game.
*/

#ifndef __HALO_GAME_MODES_H
#define __HALO_GAME_MODES_H

#ifdef HALO_GAME_BROWSER

struct game_variant;
struct game_variant_options;

/* the further options' size (network_rules.h's NETWORK_RULES_EXTENDED_OPTIONS_SIZE) */
#define GAME_MODE_OPTIONS_SIZE 16

/* the game's further options: set as its variant is (NULL: the defaults,
a game without them), sanitized; and what they are now */
void game_mode_options_set(byte const *options);
byte const *game_mode_options_get(void);
/* the further options of a game type that has none of its own */
void game_mode_options_default(byte *options);

/* the mode the game plays now (NETWORK_RULES_MODE_*: SWAT on the Slayer
engine, Headhunter on the King engine; none on any other, or with no
options), and whether Hardcore is on
(any engine but Bomb) */
long game_mode_active(void);
boolean game_mode_hardcore(void);
/* the game's starting grenades of a kind (_unit_grenade_human_fragmentation
or _covenant_plasma): its further options' byte, 0 for the game's own count,
else one more than the count (game_engine.h's _starting_grenades_game) */
byte game_mode_starting_grenades(long grenade_type);
/* the modes a game of the variant and options needs of every machine
(NETWORK_RULES_MODES_* bits; network_rules_modes_needed) */
unsigned long game_mode_needed(struct game_variant const *variant, byte const *options);
/* the kind byte of a listing (version 37) for the variant and options */
long game_mode_kind(struct game_variant const *variant, byte const *options);

/* the variant's forced settings at the game's start, on every machine
(SWAT: no shields), on the game's own copy of its variant */
void game_mode_variant_overrides(struct game_variant *variant);

/* SWAT (the host): whether a shot of the damage category on a player's
head kills, as if the damage could cause headshots */
boolean game_mode_swat_headshot(short damage_category);
/* Hardcore (every machine): no motion sensor, and no aim assist (neither
autoaim nor magnetism) for any input device */
boolean game_mode_hides_motion_sensor(void);
boolean game_mode_no_aim_assist(void);
/* Hardcore (the host): a player's kill of another restores the killer
(game_engine_player_killed) */
void game_mode_player_killed(long killing_player_index, long dead_player_index, boolean friendly_fire);

/* ---------- the layer's shared rules (docs/modes.md, "The layer")

What the modes and the Bomb game types have in common is asked here, and
the game's engine code calls only these: a mode's game on its map, its
tick, what a player starts with and is given by the host, what a unit may
pick up, the damage of a kill, and how teams change. With no mode and no
Bomb game type each one does nothing and answers as the plain game does. */

/* the game on its map (the scenario is loaded): the mode's own state, and
what the map makes of its rules, on the engine's copy of the variant */
void game_mode_new_map(struct game_variant *variant);
/* the game's tick, after its engine's: the host's upkeep of a mode's
players (their given weapons) */
void game_mode_update(void);
/* loadouts: a custom loadout was given to the unit (a melee-only Bomb
game's sword goes on top), and a player's unit is spawned and equipped (a
mode's own weapons in place of it all); the host's */
void game_mode_loadout_given(long unit_index);
void game_mode_player_spawned(long player_index);
/* host-given weapons: the unit's weapons gone and one of the definition in
its hands (the host's; FALSE when it could not be made or held), and
whether the layer is giving one now (its own gifts pass its pickup rules) */
boolean game_mode_give_weapon(long unit_index, long definition_index);
boolean game_mode_giving_weapon(void);
/* pickups, on every machine (the host decides; a client applies them to
its own player so it predicts nothing its host refuses): whether the unit
may take the weapon, by the mode's rule */
boolean game_mode_allow_pick_up(long unit_index, long weapon_index);
/* the damage category of the kill being counted (objects/damage.c, around
game_statistics_record_kill; NONE when none is), for the kill rules of
game_mode_player_killed */
void game_mode_kill_damage(short category);
/* team change (port/linux/game/team_change.c): whether a player's change
waits for their next respawn or the next round, so a round plays out (the
Bomb game types), and whether players may ask for one at all */
boolean game_mode_team_change_waits(void);
boolean game_mode_team_change_allowed(void);

/* Gun Game, as the game has it now (the automated network test logs it,
port/linux/game/network_test.c): the weapon list's length on this map (0
when the game is no Gun Game), and the weapon definition of a player's
level (NONE with no list) */
long game_mode_gun_game_levels(void);
long game_mode_gun_game_weapon(long player_index);

/* the built-in game types of the layer (SWAT, Hardcore, HC CTF, HC Oddball,
HC King, Headhunter, Team Hunter, Gun Game: the names game_engine_get_variant_by_name
knows, "swat", "hardcore", "hc_ctf", "hc_oddball", "hc_king",
"headhunter", "team_headhunter", "gun_game"), in their order after the
Bomb game types: each one's PC options (the variant's defaults, and SWAT's
loadout) and further options */
#define NUMBER_OF_GAME_MODE_BUILTINS 8
struct game_mode_builtin
{
	char const *name;
	wchar_t const *title;
	struct game_variant *(*build)(struct game_variant *variant);
	/* (the mode and hardcore of its further options) */
	byte mode;
	byte hardcore;
};
struct game_mode_builtin const *game_mode_builtin(long index);
/* the built-in of a name (its index), or NONE */
long game_mode_builtin_named(char const *name);
/* a built-in's PC options and further options */
void game_mode_builtin_options(long index, struct game_variant const *variant, struct game_variant_options *options,
	byte *modes);
/* the further options a built-in's name gives (the defaults for a name
that is none of the layer's) */
void game_mode_options_of_builtin(char const *name, byte *modes);

#endif

#endif
