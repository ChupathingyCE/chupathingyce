/*
H3_VARIANTS.H

Halo 3's built-in game variants, read from a level's own game engine
settings (h3_variants.c).
*/

#ifndef __H3_VARIANTS_H
#define __H3_VARIANTS_H

#include "cseries.h"

struct h3_cache;

/* ---------- constants */

enum
{
	/* the settings' variant lists, in the file's order */
	_h3_variant_slayer = 0,
	_h3_variant_oddball,
	_h3_variant_ctf,
	_h3_variant_assault,
	_h3_variant_infection,
	_h3_variant_king,
	_h3_variant_territories,
	_h3_variant_juggernaut,
	_h3_variant_vip,
	NUMBER_OF_H3_VARIANT_TYPES,

	H3_VARIANT_NAME_SIZE = 40,

	/* a CTF variant's game */
	_h3_ctf_multi_flag = 0,
	_h3_ctf_single_flag,
	_h3_ctf_neutral_flag,

	/* a trait set's vehicle use */
	_h3_trait_vehicles_unchanged = 0,
	_h3_trait_vehicles_none,
	_h3_trait_vehicles_passenger,
	_h3_trait_vehicles_full,
};

/* ---------- structures */

/* a built-in variant: what every game type's variant has, the score that
wins (a round), and a few of its type's own settings */
struct h3_variant_settings
{
	/* its name in the file, without "variant_name_" */
	char name[H3_VARIANT_NAME_SIZE];
	short type;
	boolean teams;
	/* minutes (0: none), the rounds, the rounds won that end the game early (0: none) */
	short round_minutes;
	short rounds;
	short early_victory_rounds;
	/* 0: nothing, 1: the players, 2: everything */
	short round_reset;
	/* 0: no limit */
	short lives;
	short team_lives;
	/* seconds */
	short respawn_seconds;
	short suicide_seconds;
	short betrayal_seconds;
	short respawn_growth_seconds;
	boolean friendly_fire;
	boolean grenades_on_map;
	boolean indestructible_vehicles;
	/* every player's trait set, and the weapon and vehicle sets ("": none) */
	char player_traits[H3_VARIANT_NAME_SIZE];
	char weapon_set[H3_VARIANT_NAME_SIZE];
	char vehicle_set[H3_VARIANT_NAME_SIZE];
	/* NONE: the type has none */
	short score_to_win;
	/* Slayer */
	short kill_points;
	short suicide_points;
	short betrayal_points;
	/* CTF: _h3_ctf_*, seconds (NONE: off) */
	short ctf_game;
	short ctf_touch_return_seconds;
	short ctf_flag_reset_seconds;
	/* King of the Hill: seconds a hill stays (0: it does not move) */
	short king_hill_seconds;
};

/* a trait set: what it changes for a player. A percent or count of NONE is
"unchanged" */
struct h3_variant_traits
{
	char name[H3_VARIANT_NAME_SIZE];
	/* percents; H3_TRAIT_INVULNERABLE: no damage taken */
	short damage_resistance;
	/* 0: no shields, 100: normal, 200..400: overshields */
	short shield_percent;
	short shield_recharge_percent;
	/* dealt; H3_TRAIT_FATALITY: every hit kills */
	short damage_percent;
	short speed_percent;
	short gravity_percent;
	/* NONE: unchanged, else whether */
	short headshot_immunity;
	short recharging_grenades;
	short weapon_pick_up;
	short infinite_ammo;
	/* the multiplayer globals' weapon names ("": unchanged, "none": none) */
	char primary_weapon[H3_VARIANT_NAME_SIZE];
	char secondary_weapon[H3_VARIANT_NAME_SIZE];
	/* NONE: unchanged, 1: the map's, 0: none */
	short grenades;
	/* _h3_trait_vehicles_* */
	short vehicles;
	/* NONE: unchanged, 0: none, 1: allies, 2: everyone */
	short waypoint;
};

enum
{
	H3_TRAIT_INVULNERABLE = 30000,
	H3_TRAIT_FATALITY = 30000,
};

/* ---------- prototypes/H3_VARIANTS.C */

/* (h3_level.c, a level being made) the level's game engine settings read;
none without them */
void h3_variants_level_read(
	struct h3_cache *cache);

/* whether the level loaded has them */
boolean h3_variants_loaded(void);

/* a built-in variant of a type by its name in the file (NULL: none) */
struct h3_variant_settings const *h3_variants_find(
	short type,
	char const *name);

/* a trait set by its name (NULL: none) */
struct h3_variant_traits const *h3_variants_traits(
	char const *name);

/* the weapon tag's path of a multiplayer globals' weapon name (NULL: none) */
char const *h3_variants_weapon_path(
	char const *name);

/* whether a weapon set takes every weapon it names off the map and names
them all */
boolean h3_variants_weapon_set_empties(
	char const *name);

#endif /* __H3_VARIANTS_H */
