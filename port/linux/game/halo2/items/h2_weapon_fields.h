/*
H2_WEAPON_FIELDS.H

port: the fields of a Halo 2 weapon (port/linux/game/h2_weapons.c reads
them from the player's own MCC maps) that this engine's weapon tags have
no place for and items/weapons.c uses: the barrel's error and damage
scale when dual wielded, and the recoil (the view's angle change a shot).
Only a Halo 2 level's made weapons have them (NULL: none, as every
Halo CE level's).
*/

#ifndef __H2_WEAPON_FIELDS_H
#define __H2_WEAPON_FIELDS_H

/* Halo 2's trigger and barrel timing values (h2_burst.c runs them): the
weapon's first trigger (weap @2C8, 0x40 each) and its first two barrels
(@2D0, 0xEC each), as kirklandsig/halo2-decompiled's
include/weapon_definition.h lays them out */
struct h2_trigger_timing
{
	unsigned char flags;        /* @0 (bit 0: a press blocks the hold) */
	short behavior;             /* @6: automatic, once a pull, press and hold, charge, zoom select, lock-on */
	short barrel, primary;      /* @8, @A: the barrel a press fires, the one a hold (or the zoom, or a charge) fires */
	float hold_time;            /* @10: seconds of pull before a hold */
	float hold_threshold;       /* @14: the pull a hold rises past, of a full pull */
	short hold_action, press_action;  /* @18, @1A: fire, charge, track, fire reversed */
	float charge_time;          /* @1C: seconds to a full charge */
	float charged_time;         /* @20: seconds held charged before its expired action */
	short expired_action;       /* @24: none, detonate, fire */
	float release_time;         /* @2C */
	short count;                /* (the weapon's triggers, weap @2C8's count) */
};

struct h2_barrel_timing
{
	unsigned long flags;        /* @0: 2 partial shots, 9 waits for the other's burst, 10 for its recovery, 11 keeps a request */
	float shots_per_second[2];  /* @4, @8: at firing level 0 and 1 */
	short burst[2];             /* @1C, @1E: the shots a burst at least and at most (0: no limit) */
	float recovery;             /* @20: seconds after a burst */
	float late_fraction;        /* @24: the part of it a request may be made in */
	short magazine;             /* @28 (NONE: a battery) */
	short rounds_per_shot;      /* @2A */
	short rounds_minimum;       /* @2C */
	float heat_per_shot;        /* @A4 */
	float level_rise, level_decay;  /* @D4, @D8: the firing level's a second */
};

struct h2_weapon_fields
{
	long definition_index;
	/* dual wielded (both hands' weapons): the error a tick it rises and falls
	(Halo 2's barrel @48 and @4C), its minimum (@58) and angles at error 0 and 1
	(@5C, @60), the damage scale (@64) */
	float dual_error_rise, dual_error_fall;
	float dual_error_minimum, dual_error_lower, dual_error_upper;
	float dual_damage_scale;
	/* recoil (@B0..@C0): the view's pitch a shot, radians, at its least and
	most as the recoil fraction goes 0 to 1 (a tick it rises while firing and
	falls after), the curve (Halo 2's function: 0 linear, 1 early, 2 very
	early, 3 late, 4 very late, 5 cosine) */
	float recoil_lower, recoil_upper;
	float recoil_rise, recoil_fall;
	short recoil_function;
	/* heat lost a second while overheated (weap @168; 0: the weapon's
	heat loss, as this engine's) - the plasma rifle's and the Sentinel
	Beam's 0.35 against their 0.85 */
	float overheated_heat_loss;
	/* Halo 2's weapon flags (weap @12C: 27 "uses the old dual fire error
	code", dual wielding all or nothing - units/dual_wield.h) */
	unsigned long h2_flags;
	/* Halo 2's reload style (weap @292): 1 a reload in stages, which a
	press interrupts (the shotgun's) */
	short reload_style;
	/* its trigger and barrels' timing (h2_burst.c); barrel_count 0: not read */
	short barrel_count;
	struct h2_trigger_timing trigger;
	struct h2_barrel_timing barrels[2];
};

/* (port/linux/game/h2_weapons.c) a weapon tag's fields; NULL if it has none
or no Halo 2 level is being played */
struct h2_weapon_fields const *h2_weapon_fields_get(long definition_index);

/* (cache_files.c, as a map's tags load) the loaded Halo 2 level's weapons'
fields read from its MCC map (port/linux/game/h2_weapons.c); without it
(HALO_H2_WEAPON_FIELDS_READER=0) only a level made in this session has them */
void h2_weapon_fields_map_loaded(char const *map_name);

#endif
