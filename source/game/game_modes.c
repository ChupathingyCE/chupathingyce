/*
GAME_MODES.C

The game modes layer (game_modes.h, docs/modes.md): what the gametype's
further options make of a game, on every machine alike.

The rules are OpenCE's version 35 rules, written from our own
specification of them (nothing of theirs was read for this), so that our
players join their SWAT and Hardcore games and their players join ours, and
one game means the same on both. SWAT and Hardcore were first made by
OpenCE's contributors; the credit is in docs/modes.md.

Where each rule lives:
- the variant's overrides at the game's start: game_mode_variant_overrides,
  from network_game_manager.c as the game's variant is set;
- SWAT's headshots: objects/damage.c, as damage is dealt (the host alone
  deals damage);
- Hardcore's motion sensor: game_engine.c's HUD gates;
- Hardcore's aim: aim_assist.c (the controller) and
  port/linux/game/network_distributed.c (the mouse, with the host's policy);
- Hardcore's restore: game_engine_player_killed.

The layer's shared rules (game_modes.h, "the layer's shared rules") are
what the modes and the Bomb game types both use: loadouts and host-given
weapons (game_engine_postspawn_player_update, game_engine_update), pickup
rules (game_engine_allow_pick_up), the damage of a kill (objects/damage.c)
and team change (port/linux/game/team_change.c). The Bomb game types keep
their engine, their traits and their Delta capabilities
(game_engine_bomb.c); what they share with the modes is asked through here.
*/

/* ---------- headers */

#include "cseries/cseries.h"
#include "cseries/errors.h"
#include "game_engine.h"
#include "game_engine_playlist.h"
#include "game_engine_slayer.h"
#include "items/weapons.h"
#include "items/weapon_definitions.h"
#include "game.h"
#include "players.h"
#include "objects/objects.h"
#include "units/units.h"
#include "networking/network_game_globals.h"
#include "../../port/linux/game/network_rules.h"

#include "game_modes.h"

#ifdef HALO_GAME_BROWSER

/* ---------- globals */

/* the game's further options, as the network game gave them (the defaults
until it does) */
static byte game_mode_options[GAME_MODE_OPTIONS_SIZE] = { 0 };
static boolean game_mode_options_given = FALSE;

/* the layer's own state of the game on its map */
static struct
{
	/* the damage category of the kill being counted, or NONE */
	short kill_damage_category;
	/* the layer is putting a weapon in a unit's hands */
	boolean giving_weapon;
	/* Gun Game: the game's weapon list (network_rules.h's
	NETWORK_RULES_GUN_*, the host's shuffled in a random game), its length,
	and each weapon's definition on this map */
	byte gun_list[NETWORK_RULES_GUN_GAME_WEAPONS];
	short gun_count;
	long gun_definitions[NETWORK_RULES_GUN_GAME_WEAPONS];
	/* ... and when the host last gave each player a weapon (a game tick),
	by the player's absolute index */
	long gun_given_time[HALO_PORT_MAXIMUM_NETWORK_PLAYERS];
} game_mode_globals = { NONE, FALSE, { 0 }, 0, { 0 }, { 0 } };

/* ---------- private code */

/* (objects/damage.c's _damage_category_melee, as units.c names it too) */
#define _game_mode_damage_category_melee 6

/* (Gun Game's, below) */
static boolean gun_game(void);
static void gun_game_player_killed(long killing_player_index, long dead_player_index, boolean friendly_fire);

static byte const *options_now(void)
{
	if (!game_mode_options_given)
	{
		network_rules_extended_options_default(game_mode_options);
		game_mode_options_given = TRUE;
	}
	return game_mode_options;
}

/* the modes the game plays now, by its engine's own variant */
static unsigned needed_now(void)
{
	struct game_variant const *variant = game_engine_get_variant();

	if (!variant || !variant->game_engine_index)
		return 0;
	return network_rules_modes_needed(options_now(), variant->game_engine_index, variant->universal_variant.teams != 0);
}

/* the host of the game: the game's server, or a game played alone */
static boolean host(void)
{
	return !network_game_distributed_client();
}

/* ---------- public code */

void game_mode_options_set(
	byte const *options)
{
	if (options)
		csmemcpy(game_mode_options, options, GAME_MODE_OPTIONS_SIZE);
	else
		network_rules_extended_options_default(game_mode_options);
	network_rules_extended_options_sanitize(game_mode_options);
	game_mode_options_given = TRUE;
}

byte const *game_mode_options_get(
	void)
{
	return options_now();
}

void game_mode_options_default(
	byte *options)
{
	network_rules_extended_options_default(options);
}

long game_mode_active(
	void)
{
	struct game_variant const *variant = game_engine_get_variant();
	int hardcore;

	/* (Headhunter, King's, needs no mode of the machines: by the options
	themselves) */
	if (variant && variant->game_engine_index == game_engine_king &&
		network_rules_extended_options_engine_mode(options_now(), NETWORK_RULES_ENGINE_KING,
			variant->universal_variant.teams != 0, &hardcore) == NETWORK_RULES_MODE_HEADHUNTER)
	{
		return NETWORK_RULES_MODE_HEADHUNTER;
	}
	return network_rules_modes_mode(needed_now(), &hardcore);
}

boolean game_mode_hardcore(
	void)
{
	return (needed_now() & NETWORK_RULES_MODES_HARDCORE) != 0;
}

byte game_mode_starting_grenades(
	long grenade_type)
{
	switch (grenade_type)
	{
	case _unit_grenade_human_fragmentation:
		return options_now()[NETWORK_RULES_OPTION_FRAG_GRENADES];
	case _unit_grenade_covenant_plasma:
		return options_now()[NETWORK_RULES_OPTION_PLASMA_GRENADES];
	}
	return NETWORK_RULES_STARTING_GRENADES_GAME;
}

unsigned long game_mode_needed(
	struct game_variant const *variant,
	byte const *options)
{
	byte sanitized[GAME_MODE_OPTIONS_SIZE];

	if (!variant || !variant->game_engine_index)
		return 0;
	if (options)
		csmemcpy(sanitized, options, sizeof(sanitized));
	else
		network_rules_extended_options_default(sanitized);
	network_rules_extended_options_sanitize(sanitized);
	return network_rules_modes_needed(sanitized, variant->game_engine_index, variant->universal_variant.teams != 0);
}

long game_mode_kind(
	struct game_variant const *variant,
	byte const *options)
{
	byte sanitized[GAME_MODE_OPTIONS_SIZE];

	if (!variant || !variant->game_engine_index)
		return 0;
	if (options)
		csmemcpy(sanitized, options, sizeof(sanitized));
	else
		network_rules_extended_options_default(sanitized);
	network_rules_extended_options_sanitize(sanitized);
	return network_rules_kind_of(sanitized, variant->game_engine_index, variant->universal_variant.teams != 0);
}

void game_mode_variant_overrides(
	struct game_variant *variant)
{
	unsigned needed;

	if (!variant || !variant->game_engine_index)
		return;
	needed = network_rules_modes_needed(options_now(), variant->game_engine_index,
		variant->universal_variant.teams != 0);
	/* SWAT: no shields, whatever the variant says */
	if (needed & NETWORK_RULES_MODES_SWAT)
		SET_FLAG(variant->universal_variant.flags, _game_variant_no_shields_bit, TRUE);
}

boolean game_mode_swat_headshot(
	short damage_category)
{
	/* (the categories are objects/damage.c's own: it asks whether SWAT
	plays and tests them itself; this says whether SWAT's rule is this
	machine's to apply) */
	(void)damage_category;
	return host() && game_engine_running() && game_mode_active() == NETWORK_RULES_MODE_SWAT;
}

boolean game_mode_hides_motion_sensor(
	void)
{
	return game_mode_hardcore();
}

boolean game_mode_no_aim_assist(
	void)
{
	return game_engine_running() && game_mode_hardcore();
}

void game_mode_player_killed(
	long killing_player_index,
	long dead_player_index,
	boolean friendly_fire)
{
	struct player_datum *killer;
	struct unit_datum *unit;

	if (host() && dead_player_index != NONE && gun_game())
		gun_game_player_killed(killing_player_index, dead_player_index, friendly_fire);
	if (!host() || !game_mode_hardcore() || friendly_fire || killing_player_index == NONE ||
		killing_player_index == dead_player_index || dead_player_index == NONE)
	{
		return;
	}
	killer = player_try_and_get(killing_player_index);
	if (!killer || killer->unit_index == NONE)
		return;
	unit = unit_try_and_get(killer->unit_index);
	if (!unit || TEST_FLAG(unit->object.damage_flags, _object_dead_bit))
		return;
	/* the killer's body to full; shields to full when below it, no longer
	depleted or charging (an overshield past full is kept) */
	unit->object.body_vitality = unit->object.maximum_body_vitality > 0.0f ? 1.0f : unit->object.body_vitality;
	if (unit->object.maximum_shield_vitality > 0.0f && unit->object.shield_vitality < 1.0f)
	{
		unit->object.shield_vitality = 1.0f;
		SET_FLAG(unit->object.damage_flags, _object_shield_depleted_bit, FALSE);
		SET_FLAG(unit->object.damage_flags, _object_shield_charging_bit, FALSE);
	}
}

/* ---------- the layer's shared rules */

/* whether the game is one of the Bomb game types (engine 6), which play no
mode and no Hardcore and keep their own rules behind the layer's */
static boolean bomb_game(void)
{
	struct game_variant const *variant = game_engine_get_variant();

	return variant && variant->game_engine_index == game_engine_bomb;
}

/* ---------- Gun Game

Free for all Slayer where a player's score is their level and the level's
weapon is all they hold: every machine sets the score to win to the list's
length and keeps its own player from picking anything up; the host gives the
weapons, again when one is spent, and takes a level for a melee kill. */

/* (the eight weapons as a custom loadout names them, by NETWORK_RULES_GUN_*) */
static byte const gun_loadout_weapons[NETWORK_RULES_GUN_GAME_WEAPONS] =
{
	_loadout_weapon_rocket_launcher, _loadout_weapon_shotgun, _loadout_weapon_sniper_rifle,
	_loadout_weapon_plasma_rifle, _loadout_weapon_assault_rifle, _loadout_weapon_needler,
	_loadout_weapon_plasma_pistol, _loadout_weapon_pistol
};

static boolean gun_game(void)
{
	return game_mode_active() == NETWORK_RULES_MODE_GUN_GAME;
}

/* (the host's own source, which the simulation's machines do not share) */
static unsigned gun_random(void *context, unsigned count)
{
	(void)context;
	return count > 1 ? (unsigned)local_random_range(0, (short)count) : 0;
}

static void gun_game_new_map(struct game_variant *variant)
{
	byte const *options = options_now();
	unsigned has = 0;
	short index;

	for (index = 0; index < NETWORK_RULES_GUN_GAME_WEAPONS; index++)
	{
		game_mode_globals.gun_definitions[index] = game_engine_loadout_weapon_definition(gun_loadout_weapons[index]);
		if (game_mode_globals.gun_definitions[index] != NONE)
			has |= 1u << index;
	}
	game_mode_globals.gun_count = (short)network_rules_gun_game_list(has, options[NETWORK_RULES_OPTION_WEAPON_ORDER],
		game_mode_globals.gun_list);
	if (options[NETWORK_RULES_OPTION_WEAPON_ORDER] == NETWORK_RULES_WEAPON_ORDER_RANDOM && host())
		network_rules_gun_game_shuffle(game_mode_globals.gun_list, game_mode_globals.gun_count, gun_random, NULL);
	/* (every machine: the score to win is the list's length) */
	if (game_mode_globals.gun_count)
		variant->universal_variant.score_to_win = game_mode_globals.gun_count;
	error(_error_log, "game modes: Gun Game, %d weapons on this map, %s", (int)game_mode_globals.gun_count,
		options[NETWORK_RULES_OPTION_WEAPON_ORDER] == NETWORK_RULES_WEAPON_ORDER_RANDOM ? "in a random order" :
		options[NETWORK_RULES_OPTION_WEAPON_ORDER] == NETWORK_RULES_WEAPON_ORDER_WEAKEST ? "weakest first" :
		"strongest first");
}

/* the weapon definition of a player's level, or NONE */
static long gun_game_player_weapon(long player_index)
{
	int level;

	if (!game_mode_globals.gun_count)
		return NONE;
	level = network_rules_gun_game_level(game_engine_slayer_player_score(player_index), game_mode_globals.gun_count);
	return game_mode_globals.gun_definitions[game_mode_globals.gun_list[level]];
}

/* the host's: a living player holds their level's weapon and nothing else;
another when it is spent; nothing changes while a grenade is being thrown */
static void gun_game_update_player(long player_index)
{
	struct player_datum *player = player_get(player_index);
	long absolute_index = DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index);
	long wanted = gun_game_player_weapon(player_index);
	struct unit_datum *unit;
	long held_index;
	short slot, count = 0;

	if (wanted == NONE || player->unit_index == NONE || !VALID_INDEX(absolute_index, HALO_PORT_MAXIMUM_NETWORK_PLAYERS))
		return;
	unit = unit_try_and_get(player->unit_index);
	if (!unit || TEST_FLAG(unit->object.damage_flags, _object_dead_bit) ||
		unit->unit.grenade_throw_state != _unit_grenade_throw_idle)
	{
		return;
	}
	for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
		count += unit->unit.weapon_object_indices[slot] != NONE;
	held_index = VALID_INDEX(unit->unit.current_weapon_index, MAXIMUM_WEAPONS_PER_UNIT) ?
		unit->unit.weapon_object_indices[unit->unit.current_weapon_index] : NONE;
	/* (one given and not yet in hand: being readied) */
	if (held_index == NONE && count == 1 && VALID_INDEX(unit->unit.desired_weapon_index, MAXIMUM_WEAPONS_PER_UNIT))
		held_index = unit->unit.weapon_object_indices[unit->unit.desired_weapon_index];
	if (held_index != NONE && count == 1)
	{
		struct weapon_datum *weapon = weapon_get(held_index);

		if (weapon->definition_index == wanted)
		{
			struct weapon_definition *definition = weapon_definition_get(weapon->definition_index);
			boolean holds_rounds = definition->weapon.magazines.count > 0;

			if (!network_rules_gun_game_spent(holds_rounds, weapon->weapon.magazines[0].rounds_loaded,
				weapon->weapon.magazines[0].rounds_total, weapon->weapon.age,
				game_time_get() - game_mode_globals.gun_given_time[absolute_index], TICKS_PER_SECOND))
			{
				return;
			}
		}
	}
	if (game_mode_give_weapon(player->unit_index, wanted))
		game_mode_globals.gun_given_time[absolute_index] = game_time_get();
}

/* the host's, after Slayer has counted a kill: a melee kill takes the
victim back a level where the game says so, and no score stays below 0 */
static void gun_game_player_killed(long killing_player_index, long dead_player_index, boolean friendly_fire)
{
	boolean suicide = killing_player_index == NONE || killing_player_index == dead_player_index;
	long score = game_engine_slayer_player_score(dead_player_index);
	long after = network_rules_gun_game_death_score(score,
		game_mode_globals.kill_damage_category == _game_mode_damage_category_melee, friendly_fire, suicide,
		options_now()[NETWORK_RULES_OPTION_MELEE_DEMOTES]);

	game_engine_slayer_adjust_player_score(dead_player_index, after - score);
	if (!suicide && player_try_and_get(killing_player_index))
	{
		score = game_engine_slayer_player_score(killing_player_index);
		if (score < 0)
			game_engine_slayer_adjust_player_score(killing_player_index, -score);
	}
}

long game_mode_gun_game_levels(
	void)
{
	return gun_game() ? game_mode_globals.gun_count : 0;
}

long game_mode_gun_game_weapon(
	long player_index)
{
	return gun_game() && player_index != NONE ? gun_game_player_weapon(player_index) : NONE;
}

void game_mode_new_map(
	struct game_variant *variant)
{
	game_mode_globals.kill_damage_category = NONE;
	game_mode_globals.giving_weapon = FALSE;
	game_mode_globals.gun_count = 0;
	csmemset(game_mode_globals.gun_given_time, 0, sizeof(game_mode_globals.gun_given_time));
	if (variant && variant->game_engine_index == game_engine_slayer &&
		(network_rules_modes_needed(options_now(), variant->game_engine_index, variant->universal_variant.teams != 0) &
			NETWORK_RULES_MODES_GUN_GAME))
	{
		gun_game_new_map(variant);
	}
}

void game_mode_update(
	void)
{
	struct data_iterator iterator;

	if (!host() || !game_engine_running())
		return;
	if (gun_game())
	{
		data_iterator_new(&iterator, player_data);
		while (data_iterator_next(&iterator))
			gun_game_update_player(iterator.datum_index);
	}
}

void game_mode_loadout_given(
	long unit_index)
{
	/* a melee-only Bomb game's sword, if the map has one (the host's) */
	if (bomb_game())
		game_engine_bomb_give_sword(unit_index);
}

void game_mode_player_spawned(
	long player_index)
{
	/* Gun Game: the level's weapon from the first tick, in place of
	whatever the map or the game type starts a player with */
	if (host() && player_index != NONE && gun_game())
		gun_game_update_player(player_index);
}

boolean game_mode_give_weapon(
	long unit_index,
	long definition_index)
{
	struct object_placement_data placement_data;
	long weapon_index;
	boolean given;

	if (!host() || unit_index == NONE || definition_index == NONE)
		return FALSE;
	unit_port_delete_weapons(unit_index);
	object_placement_data_new(&placement_data, definition_index, NONE);
	weapon_index = object_new(&placement_data);
	if (weapon_index == NONE)
		return FALSE;
	game_mode_globals.giving_weapon = TRUE;
	given = unit_add_weapon_to_inventory(unit_index, weapon_index, _unit_add_weapon_replace);
	game_mode_globals.giving_weapon = FALSE;
	if (!given)
		object_delete(weapon_index);
	return given;
}

boolean game_mode_giving_weapon(
	void)
{
	return game_mode_globals.giving_weapon;
}

boolean game_mode_allow_pick_up(
	long unit_index,
	long weapon_index)
{
	/* Gun Game: only a weapon the unit already holds (the test readying
	a held weapon makes too), or one the host is giving it */
	if (gun_game() && !game_mode_globals.giving_weapon)
		return unit_has_weapon(unit_index, weapon_index);
	return TRUE;
}

void game_mode_kill_damage(
	short category)
{
	game_mode_globals.kill_damage_category = category;
}

boolean game_mode_team_change_waits(
	void)
{
	/* (a round-based game type's: Bomb's) */
	return game_engine_bomb_rounds();
}

boolean game_mode_team_change_allowed(
	void)
{
	return TRUE;
}

/* ---------- the built-ins */

static struct game_mode_builtin const game_mode_builtins[NUMBER_OF_GAME_MODE_BUILTINS] =
{
	{ "swat", L"SWAT", build_game_variant_swat, NETWORK_RULES_MODE_SWAT, 0 },
	{ "hardcore", L"Hardcore", build_game_variant_hardcore, NETWORK_RULES_MODE_NONE, 1 },
	{ "hc_ctf", L"HC CTF", build_game_variant_hc_ctf, NETWORK_RULES_MODE_NONE, 1 },
	{ "hc_oddball", L"HC Oddball", build_game_variant_hc_oddball, NETWORK_RULES_MODE_NONE, 1 },
	{ "hc_king", L"HC King", build_game_variant_hc_king, NETWORK_RULES_MODE_NONE, 1 },
	{ "headhunter", L"Headhunter", build_game_variant_headhunter, NETWORK_RULES_MODE_HEADHUNTER, 0 },
	{ "team_headhunter", L"Team Hunter", build_game_variant_team_headhunter, NETWORK_RULES_MODE_HEADHUNTER, 0 },
	{ "gun_game", L"Gun Game", build_game_variant_gun_game, NETWORK_RULES_MODE_GUN_GAME, 0 },
};

struct game_mode_builtin const *game_mode_builtin(
	long index)
{
	if (index < 0 || index >= NUMBER_OF_GAME_MODE_BUILTINS)
		return NULL;
	return &game_mode_builtins[index];
}

long game_mode_builtin_named(
	char const *name)
{
	long index;

	if (!name)
		return NONE;
	for (index = 0; index < NUMBER_OF_GAME_MODE_BUILTINS; index++)
	{
		if (!csstrcmp(name, game_mode_builtins[index].name))
			return index;
	}
	return NONE;
}

void game_mode_builtin_options(
	long index,
	struct game_variant const *variant,
	struct game_variant_options *options,
	byte *modes)
{
	struct game_mode_builtin const *builtin = game_mode_builtin(index);

	game_variant_options_default(variant, options);
	network_rules_extended_options_default(modes);
	if (!builtin)
		return;
	network_rules_mode_options_builtin(builtin->mode, builtin->hardcore, modes);
	/* SWAT: each player starts with a pistol and an assault rifle, and
	the map places no weapons; nobody on the motion tracker */
	if (builtin->mode == NETWORK_RULES_MODE_SWAT)
	{
		options->loadout = _loadout_custom;
		options->primary_weapon = _loadout_weapon_pistol;
		options->secondary_weapon = _loadout_weapon_assault_rifle;
		options->no_map_weapons = TRUE;
		options->radar_players = _radar_players_none;
	}
	/* Gun Game: the host gives every weapon, and the map places none */
	if (builtin->mode == NETWORK_RULES_MODE_GUN_GAME)
		options->no_map_weapons = TRUE;
	/* Headhunter: everyone starts with an assault rifle and a pistol,
	whatever the map gives in King of the Hill, in a 10-minute game */
	if (builtin->mode == NETWORK_RULES_MODE_HEADHUNTER)
	{
		options->loadout = _loadout_custom;
		options->primary_weapon = _loadout_weapon_assault_rifle;
		options->secondary_weapon = _loadout_weapon_pistol;
		options->time_limit = 10;
	}
	/* Hardcore: friendly fire on, nobody on the motion tracker (which is
	not drawn) */
	if (builtin->hardcore)
	{
		options->friendly_fire = _friendly_fire_on;
		options->radar_players = _radar_players_none;
	}
}

void game_mode_options_of_builtin(
	char const *name,
	byte *modes)
{
	long index = game_mode_builtin_named(name);

	network_rules_extended_options_default(modes);
	if (index != NONE)
		network_rules_mode_options_builtin(game_mode_builtins[index].mode, game_mode_builtins[index].hardcore, modes);
}

#endif /* HALO_GAME_BROWSER */
