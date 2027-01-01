/*
H2_BURST.C

port: a Halo 2 weapon's trigger and barrels on a Halo 2 level (items/
weapons.c's HALO2 hooks), run as Halo 2's weapon update runs them:
kirklandsig/halo2-decompiled 3768648, src/weapons/weapons.cpp weapon_tick
@0xfdfb0 (weapon_tick), weapon_barrel_can_fire @0x102540,
weapon_barrel_take_shot @0x102fb0, weapon_barrel_begin_recovery @0x103e60,
weapon_barrel_begin_late_recovery @0x103f60, weapon_barrel_reset @0x103dd0,
weapon_trigger_read_pull @0x1027b0, weapon_trigger_can_charge @0x103a90,
weapon_trigger_begin_charging @0x103ce0, weapon_trigger_set_charged
@0x102d60, weapon_trigger_fire_charged_shot @0x102e10; src/weapons/weapon_holder.cpp
weapon_barrel_shot_is_due @0x102100. The same code is in the title
updates: those functions are the retail XBE's in TU1, TU2 and TU3 but for
their addresses, and TU3's weapon_tick differs only in the kick and
spread a shot adds (moved into a function of its own, which reads the
barrel blend again after the shot), not in the timing.

Each tick, before the triggers are read (h2_barrel_update, from trigger
0's turn in weapons.c's trigger loop), the weapon's first trigger turns
its pull into requests - automatic, once a pull, zoom select, press and
hold with its analog pull (the plasma pistol's press fires, its hold
charges), charge, lock-on (below) - and then each
barrel moves through idle, firing, recovering and late recovery, a shot
taken where Halo 2 takes one. weapons.c then fires the trigger whose
barrel took it: the trigger's barrel is this engine's first trigger, the
other (the plasma pistol's charged bolt) its second. The trigger and
barrel state is kept beside the weapon, in h2_timing (one slot an object,
in the game state's unused tail so a checkpoint and a saved game keep it;
reset when the slot's weapon changes or the game's time goes back).

Kept on top, measured in the retail game: a grenade pressed with only the
burst's last round to come cuts it (h2_burst_holds_grenade), a burst
weapon's emptied magazine waits 13 ticks for its reload
(h2_burst_reload_waits), a burst ends when its weapon is dropped or its
reload starts, and a staggered gun fires its markers in turn
(h2_burst_stagger_marker). The heat lost while overheated
(h2_weapon_heat_loss) is Halo 2's and Halo 3's. Not taken: dual wielding's
wait for the other hand and a shot past one a tick.

The lock-on trigger (the rocket launcher's) runs Halo 2's states 5 to 7
(weapon_tick's lock cases; weapon_trigger_begin_lock_on @0x103c40,
weapon_trigger_lock_target @0x103bd0, weapon_trigger_lose_target
@0x103b70, weapon_get_recent_target @0x106280; the same code in the
retail XBE and TU1-TU3 but for their addresses, the half second's 0.5
the same float in each): the weapon keeps a stored target, refreshed each
tick from its player's aim (weapon_set_control_input @0x100430,
h2_aim_lock_target) until it locks. A pull with a target stored in the
last second starts locking: 15 ticks (half a second), then locked for
30 (a second), renewed every tick the aim's lockable target is still the
stored one; a player's lock runs out to "lost". Let go: locking or with
no target, the trigger's barrel, unguided; locked, the locked barrel,
whose round follows the stored target (h2_burst_shot_target); lost,
nothing. An AI's pull fires the locked barrel at once. The two barrels of
a weapon with this one trigger wait for each other's recovery
(weapon_barrel_can_fire). The stored target is in the slot, so the
saved game state keeps it; every machine of a network game finds it
from the game's own state (the unit's camera and zoom), as it runs the
weapon. A
reload in stages (the shotgun's) a press interrupts, as Halo 2's; any other
reload refuses the press (this engine's magazine rules stay).
HALO_H2_BARREL_OFF=1: no Halo 2 trigger and barrel (this engine's own
rules, without the old bit-packed approximation).
*/

#include "cseries.h"
#include "items/items.h"
#include "items/weapons.h"
#include "items/weapon_definitions.h"
#include "tag_files/tag_groups.h"

#include "items/weapon_datum_flags.h"
#include "objects/objects.h"
#include "units/units.h"
#include "units/unit_definitions.h"
#include "game/game.h"
#include "game/cheats.h"
#include "items/h2_weapon_fields.h"
#include "h2_level_fast.h"
#include "render_epoch.h" /* HALO_ENV_ONCE */
#include "title_rules.h"
#include "game_state_tail.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define H2_ALIGN __attribute__((force_align_arg_pointer))


enum
{
	/* (the retail game: a battle rifle emptied by its last
	round starts its reload 13 ticks after that round, its rounds full 57
	later - one trace: last round 9565, full 9635; another: last round 9799,
	full 9869; 70 = 13 + 57, the reload's own 57 measured alone in
	three reload traces) */
	H2_BURST_RELOAD_WAIT_TICKS = 13,
	/* (a staggered gun's marker last fired) */
	H2_STAGGER_TURN_SHIFT = 8,
	H2_STAGGER_TURN_MASK = 0xFF,
};

/* Halo 2's trigger behaviours, actions and states, and its barrel states (Kirk's include/weapon_definition.h, weapons.h) */
enum
{
	_h2t_automatic, _h2t_once_per_pull, _h2t_press_and_hold, _h2t_charge, _h2t_zoom_select, _h2t_lock_on,
	_h2t_action_fire = 0, _h2t_action_charge, _h2t_action_track, _h2t_action_fire_reversed,
	_h2t_expired_fire = 2,
	_h2t_idle = 0, _h2t_charging, _h2t_charged, _h2t_waiting_for_target, _h2t_timed_release, _h2t_locking_on, _h2t_locked_on,
	_h2t_lost_target,
	_h2b_idle = 0, _h2b_firing, _h2b_recovering, _h2b_late_recovery,
	H2B_TIMER_LIMIT = 127,
	H2B_HOLD_TICK_LIMIT = 255,
	H2B_PULL_REVERSAL = 20,
	H2B_FULL_PULL = 250,
	H2B_PRESS_BLOCKS_HOLD = 1,
	H2B_PARTIAL_SHOTS_BIT = 2,
	H2B_WAITS_FOR_BURST_END_BIT = 9,
	H2B_WAITS_FOR_RECOVERY_END_BIT = 10,
	H2B_KEEPS_FIRE_REQUEST_BIT = 11,
	/* (Kirk's s_weapon_barrel_definition: the projectile follows the aim's
	target, or the weapon's stored target - the rocket launcher's locked
	barrel's) */
	H2B_TRACKS_AIM_TARGET_BIT = 0,
	H2B_TRACKS_STORED_TARGET_BIT = 13,
	H2_RELOAD_INTERRUPTIBLE = 1,
};

struct h2_barrel_state
{
	char state;
	char timer;                 /* ticks since its last shot, at most 127 */
	short ticks;                /* its recovery's ticks left */
	short count;                /* its burst's shots */
	boolean requested, dry_fired;
	boolean shot, active;       /* (this tick: a shot taken, firing) */
	real level, accumulator, shots_due;
};

struct h2_timing
{
	long weapon_index;          /* (NONE: none) */
	long tick;                  /* the tick it last ran */
	char trigger_state;
	short trigger_timer;
	boolean rearmed, detected_press, detected_hold;
	boolean grenade_held;       /* (h2_burst_holds_grenade) */
	unsigned char pull, previous_pull, baseline;
	signed char direction, hold_ticks;
	struct h2_barrel_state barrels[2];
	/* a lock-on weapon's stored target (Halo 2's weapon datum's
	target_object_index, target_marker_index, last_target_time): its object
	(NONE none), its model target, the tick it was last the holder's */
	long target_index;
	long target_time;
	short target_marker;
};

/* the slots ride in the CPU game state's unused tail, just past its head
(game_state_tail.h), so a checkpoint, a revert, a core save and load and a
saved game keep every weapon's trigger and barrels as Halo 2's game state
keeps them (its weapon datum's triggers and barrels). No game_state_malloc:
the allocation checksum and older saved games stay as they were. Written
only on a Halo 2 level, so a Halo 1 level's tail is untouched. A tail
without the mark (an older saved game, another map's, a first level) starts
every slot afresh; where the tail has no room, this file's own slots,
forgotten at a load, as before */
struct h2_timing_table
{
	unsigned long magic;
	unsigned long slot_bytes;
	unsigned long cache_file_checksum;
	unsigned long slot_count;
	struct h2_timing slots[MAXIMUM_OBJECTS_PER_MAP];
};

#define H2_TIMING_MAGIC 0x68326274UL /* 'h2bt' */

void *game_state_port_cpu_region(unsigned long *used, unsigned long *capacity);
void *mcc_checkpoint_script_storage(void *image, unsigned long used, unsigned long capacity, unsigned long bytes);
unsigned long cache_files_get_checksum(void);
void platform_log(const char *format, ...);

static struct h2_timing_table *h2_timing_own;

static struct h2_timing_table *h2_timing_place(void)
{
	static int placed;
	static struct h2_timing_table *at;

	if (!placed)
	{
		unsigned long used = 0, capacity = 0, offset;
		unsigned char *image = game_state_port_cpu_region(&used, &capacity);
		unsigned char *end;

		placed = 1;
		offset = GAME_STATE_TAIL_HEAD(used) + GAME_STATE_TAIL_HEAD_BYTES;
		/* (below what MCC's checkpoint footer and script threads keep at the
		tail's end: neither is live on a Halo 2 level, but they keep their room) */
		end = image ? (unsigned char *)mcc_checkpoint_script_storage(image, used, capacity, 0) : NULL;
		if (image && used <= capacity && offset <= capacity && end && end >= image + offset &&
			sizeof(struct h2_timing_table) <= (unsigned long)(end - (image + offset)))
		{
			at = (struct h2_timing_table *)(image + offset);
		}
		platform_log("h2 burst: the weapons' triggers and barrels (%lu bytes) %s", (unsigned long)sizeof(struct h2_timing_table),
			at ? "in the saved game state's tail" : "in this file's own copy, forgotten at each load");
	}
	if (at)
		return at;
	if (!h2_timing_own)
		h2_timing_own = calloc(1, sizeof(*h2_timing_own));
	return h2_timing_own;
}

/* the slots, every one afresh where the table is not this map's */
static struct h2_timing *h2_timing_table(void)
{
	struct h2_timing_table *table = h2_timing_place();
	unsigned long checksum = cache_files_get_checksum();

	if (!table)
		return NULL;
	if (table->magic != H2_TIMING_MAGIC || table->slot_bytes != sizeof(struct h2_timing) ||
		table->slot_count != MAXIMUM_OBJECTS_PER_MAP || table->cache_file_checksum != checksum)
	{
		long i;

		memset(table, 0, sizeof(*table));
		for (i = 0; i < MAXIMUM_OBJECTS_PER_MAP; i++)
			table->slots[i].weapon_index = NONE;
		table->magic = H2_TIMING_MAGIC;
		table->slot_bytes = sizeof(struct h2_timing);
		table->slot_count = MAXIMUM_OBJECTS_PER_MAP;
		table->cache_file_checksum = checksum;
	}
	return table->slots;
}

/* a weapon whose trigger and barrels run as Halo 2's: its fields, NULL for
any other (a Halo 1 or Halo 3 level's, one without the values, a weapon
that is not Halo 2's) */
static struct h2_weapon_fields const *h2_timing_fields(long weapon_index)
{
	struct h2_weapon_fields const *fields;

	if (!h2_player_physics_level_fast() || HALO_ENV_ONCE("HALO_H2_BARREL_OFF"))
		return NULL;
	fields = h2_weapon_fields_get(weapon_get(weapon_index)->definition_index);
	if (!fields || fields->barrel_count < 1 || fields->trigger.behavior < _h2t_automatic || fields->trigger.behavior > _h2t_lock_on)
		return NULL;
	return fields;
}

/* the weapon's slot, as it was last tick, or new */
static struct h2_timing *h2_timing_get(long weapon_index)
{
	long slot = DATUM_INDEX_TO_ABSOLUTE_INDEX(weapon_index);
	struct h2_timing *timing, *slots = h2_timing_table();
	long now = game_time_get();

	if (!slots || slot < 0 || slot >= MAXIMUM_OBJECTS_PER_MAP)
		return NULL;
	timing = &slots[slot];
	if (timing->weapon_index != weapon_index || now < timing->tick)
	{
		memset(timing, 0, sizeof(*timing));
		timing->weapon_index = weapon_index;
		timing->rearmed = TRUE;
		timing->tick = now - 1;
		timing->target_index = NONE;
		timing->target_marker = NONE;
	}
	return timing;
}

/* this tick's slot (NULL: not run this tick) */
static struct h2_timing *h2_timing_now(long weapon_index)
{
	long slot = DATUM_INDEX_TO_ABSOLUTE_INDEX(weapon_index);
	struct h2_timing *slots = h2_timing_table();

	if (!slots || slot < 0 || slot >= MAXIMUM_OBJECTS_PER_MAP || slots[slot].weapon_index != weapon_index ||
		slots[slot].tick != game_time_get())
	{
		return NULL;
	}
	return &slots[slot];
}

/* this engine's trigger a barrel fires: the trigger's barrel the first,
its other (the plasma pistol's charged bolt) the second where the weapon
has two */
static short h2_barrel_trigger(long weapon_index, struct h2_weapon_fields const *fields, short barrel_index)
{
	struct weapon_definition *definition = weapon_definition_get(weapon_get(weapon_index)->definition_index);

	if (barrel_index != fields->trigger.barrel && barrel_index == fields->trigger.primary && definition->weapon.triggers.count > 1)
		return 1;
	return 0;
}

/* the magazine a barrel shoots from, this engine's (its trigger's); NULL a battery */
static struct weapon_magazine *h2_barrel_magazine(long weapon_index, struct h2_weapon_fields const *fields, short barrel_index)
{
	struct weapon_datum *weapon = weapon_get(weapon_index);
	struct weapon_definition *definition = weapon_definition_get(weapon->definition_index);
	short trigger_index = h2_barrel_trigger(weapon_index, fields, barrel_index);
	struct weapon_trigger_definition *trigger;

	if (fields->barrels[barrel_index].magazine < 0 || trigger_index >= definition->weapon.triggers.count)
		return NULL;
	trigger = TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, trigger_index, struct weapon_trigger_definition);
	if (trigger->magazine_index < 0 || trigger->magazine_index > 1 || trigger->magazine_index >= definition->weapon.magazines.count)
		return NULL;
	return &weapon->weapon.magazines[trigger->magazine_index];
}

/* the weapon's battery spent, where it stops the weapon: Halo 2's "stops
when depleted" (weap @12C bit 11, this engine's "cannot fire at maximum
age"), its battery this engine's age; infinite ammunition never spends it
(weapon_barrel_can_fire @0x102540, weapon_barrel_take_shot @0x102fb0) */
static boolean h2_battery_depleted(long weapon_index, struct h2_weapon_fields const *fields)
{
	return TEST_FLAG(fields->h2_flags, _weapon_cannot_fire_at_maximum_age_bit) && weapon_get(weapon_index)->weapon.age >= 1.0f;
}

/* (h2_barrel_can_fire) a reload in stages interrupted by a press: this
engine's magazine idle, its stage's round not loaded (Halo 2's magazine
waits to chamber; this engine's shotgun needs no chambering), the weapon's
reload state let go so the shot's own state and animation play */
static void h2_reload_interrupt(long weapon_index, struct weapon_magazine *magazine)
{
	struct weapon_datum *weapon = weapon_get(weapon_index);

	magazine->state = _magazine_idle;
	magazine->state_timer = 0;
	if (weapon->weapon.state == _weapon_state_primary_reload || weapon->weapon.state == _weapon_state_secondary_reload)
		weapon->weapon.state = _weapon_state_idle;
}

/* weapon_barrel_reset @0x103dd0 */
static void h2_barrel_reset(struct h2_weapon_fields const *fields, struct h2_timing *timing, short i)
{
	struct h2_barrel_state *barrel = &timing->barrels[i];

	barrel->timer = 0;
	barrel->count = 0;
	barrel->state = _h2b_idle;
	if (!TEST_FLAG(fields->barrels[i].flags, H2B_KEEPS_FIRE_REQUEST_BIT))
		barrel->requested = FALSE;
}

/* weapon_barrel_begin_recovery @0x103e60 (single precision, as the XBE's) */
static void h2_barrel_begin_recovery(struct h2_weapon_fields const *fields, struct h2_timing *timing, short i)
{
	struct h2_barrel_state *barrel = &timing->barrels[i];
	real total = (real)TICKS_PER_SECOND * fields->barrels[i].recovery;
	real partial = (1.0f - fields->barrels[i].late_fraction) * total;
	long ticks = (long)floor((double)partial);

	barrel->accumulator += (real)((double)total - floor((double)total));
	if (barrel->accumulator >= 1.0f)
	{
		real whole = (real)floor((double)barrel->accumulator);

		barrel->accumulator = (real)((double)barrel->accumulator - (double)whole);
		ticks += (long)whole;
	}
	barrel->ticks = (short)ticks;
	barrel->state = _h2b_recovering;
}

/* weapon_barrel_begin_late_recovery @0x103f60 (the x87's precision, as the XBE's) */
static void h2_barrel_begin_late_recovery(struct h2_weapon_fields const *fields, struct h2_timing *timing, short i)
{
	struct h2_barrel_state *barrel = &timing->barrels[i];
	double recovery = (double)fields->barrels[i].recovery;
	long total = (long)floor((double)TICKS_PER_SECOND * recovery);
	long skipped = (long)floor((1.0 - (double)fields->barrels[i].late_fraction) * (double)TICKS_PER_SECOND * recovery);

	barrel->state = _h2b_late_recovery;
	barrel->ticks = (short)(total - skipped);
	if (!barrel->ticks)
		h2_barrel_reset(fields, timing, i);
}

/* weapon_barrel_can_fire @0x102540: a reload under way refuses, but for a
weapon whose reload goes in stages (Halo 2's reload style 1, the shotgun's),
which the press interrupts - the stage's round not loaded, the barrel
fires on that tick - where a round is loaded to fire */
static boolean h2_barrel_can_fire(long weapon_index, struct h2_weapon_fields const *fields, struct h2_timing *timing, short i)
{
	struct weapon_datum *weapon = weapon_get(weapon_index);
	struct weapon_magazine *magazine;
	struct h2_barrel_state *barrel;

	if (i < 0 || i >= fields->barrel_count)
		return FALSE;
	barrel = &timing->barrels[i];
	/* (a spent battery's barrel, dry fired once, waits for the trigger to be let go) */
	if (h2_battery_depleted(weapon_index, fields) && barrel->dry_fired && !cheat.infinite_ammo)
		return FALSE;
	if (barrel->state == _h2b_recovering || TEST_FLAG(weapon->weapon.flags, _weapon_overheated_bit))
		return FALSE;
	/* (a lock-on trigger, the weapon's only one, over two barrels - the
	rocket launcher's unguided and locked barrels -: each waits for the
	other's recovery) */
	if (fields->trigger.count == 1 && fields->barrel_count == 2 && fields->trigger.behavior == _h2t_lock_on &&
		timing->barrels[i == 0].state == _h2b_recovering)
	{
		return FALSE;
	}
	magazine = h2_barrel_magazine(weapon_index, fields, i);
	if (magazine)
	{
		if (magazine->rounds_loaded < fields->barrels[i].rounds_per_shot && !TEST_FLAG(fields->barrels[i].flags, H2B_PARTIAL_SHOTS_BIT) &&
			barrel->dry_fired)
		{
			return FALSE;
		}
		if (magazine->rounds_loaded < fields->barrels[i].rounds_minimum && barrel->dry_fired)
			return FALSE;
		if (magazine->state != _magazine_idle)
		{
			if (fields->reload_style != H2_RELOAD_INTERRUPTIBLE || magazine->state != _magazine_reloading ||
				(magazine->rounds_loaded < fields->barrels[i].rounds_per_shot && !TEST_FLAG(fields->barrels[i].flags, H2B_PARTIAL_SHOTS_BIT)))
			{
				return FALSE;
			}
			h2_reload_interrupt(weapon_index, magazine);
		}
	}
	return TRUE;
}

/* weapon_trigger_can_charge @0x103a90 (its primary barrel idle; the battery: its age not full) */
static boolean h2_trigger_can_charge(long weapon_index, struct h2_weapon_fields const *fields, struct h2_timing *timing)
{
	short primary = fields->trigger.primary;

	if (primary >= 0 && primary < fields->barrel_count && timing->barrels[primary].state != _h2b_idle)
		return FALSE;
	return weapon_get(weapon_index)->weapon.age < 1.0f;
}

static void h2_barrel_request(struct h2_weapon_fields const *fields, struct h2_timing *timing, short i)
{
	if (i >= 0 && i < fields->barrel_count)
		timing->barrels[i].requested = TRUE;
}

/* weapon_barrel_clear_dry_fire @0x102f70 */
static void h2_barrel_clear_dry_fire(struct h2_weapon_fields const *fields, struct h2_timing *timing, short i)
{
	if (i >= 0 && i < fields->barrel_count && timing->barrels[i].state != _h2b_firing)
		timing->barrels[i].dry_fired = FALSE;
}

enum
{
	/* (h2_barrel_update's charge events, weapons.c makes their effects) */
	H2_CHARGE_BEGAN = 1,
	H2_CHARGE_FULL = 2,
	H2_CHARGE_ENDED = 4,
};

static int h2_trigger_begin_charging(struct h2_weapon_fields const *fields, struct h2_timing *timing)
{
	timing->trigger_state = _h2t_charging;
	timing->trigger_timer = (short)lroundf((real)TICKS_PER_SECOND * fields->trigger.charge_time);
	return H2_CHARGE_BEGAN;
}

/* weapon_trigger_fire_charged_shot @0x102e10 */
static int h2_trigger_fire_charged_shot(struct h2_weapon_fields const *fields, struct h2_timing *timing)
{
	if (fields->trigger.release_time > 0.0f)
	{
		timing->trigger_state = _h2t_timed_release;
		timing->trigger_timer = (short)lroundf((real)TICKS_PER_SECOND * fields->trigger.release_time);
		return H2_CHARGE_ENDED;
	}
	h2_barrel_request(fields, timing, fields->trigger.primary);
	timing->trigger_state = _h2t_idle;
	timing->trigger_timer = 0;
	timing->detected_press = timing->detected_hold = FALSE;
	return H2_CHARGE_ENDED;
}

/* weapon_tick's hold test (inlined in weapon_trigger_read_pull) */
static void h2_trigger_hold(struct h2_timing *timing, long ticks, long threshold, boolean *pressed, boolean *held)
{
	long delta = (long)timing->pull - (long)timing->baseline;

	timing->hold_ticks = (signed char)MIN((long)timing->hold_ticks + 1, (long)H2B_HOLD_TICK_LIMIT);
	if (timing->hold_ticks >= ticks)
	{
		if (delta < threshold && timing->pull < H2B_FULL_PULL)
			*pressed = TRUE;
		else
			*held = TRUE;
	}
}

/* weapon_trigger_read_pull @0x1027b0 */
static void h2_trigger_read_pull(struct h2_weapon_fields const *fields, struct h2_timing *timing, boolean *pressed, boolean *held, boolean *released)
{
	long ticks = lroundf((real)TICKS_PER_SECOND * fields->trigger.hold_time);
	long threshold = (unsigned char)(long)(fields->trigger.hold_threshold * 255.0f);

	*pressed = *held = *released = FALSE;
	if (timing->pull < timing->previous_pull)
	{
		if (timing->direction == 1)
		{
			if ((long)timing->previous_pull - (long)timing->baseline > H2B_PULL_REVERSAL)
				*pressed = TRUE;
			timing->direction = -1;
			timing->baseline = timing->previous_pull;
			timing->hold_ticks = 0;
		}
	}
	else if (timing->pull == timing->previous_pull)
	{
		if (timing->direction == 1)
			h2_trigger_hold(timing, ticks, threshold, pressed, held);
	}
	else if (timing->direction == -1)
	{
		if ((long)timing->baseline - (long)timing->previous_pull > H2B_PULL_REVERSAL)
			*released = TRUE;
		timing->baseline = timing->previous_pull;
		timing->direction = 1;
		timing->hold_ticks = 0;
	}
	else if (!timing->direction)
	{
		timing->baseline = 0;
		timing->direction = 1;
		timing->hold_ticks = 0;
	}
	else
		h2_trigger_hold(timing, ticks, threshold, pressed, held);
	if (!timing->pull && !*pressed && !*held)
		*released = TRUE;
	else if (!*released)
	{
		if (*pressed && (timing->detected_press || timing->detected_hold))
			*pressed = FALSE;
		if (*held && (timing->detected_hold || ((fields->trigger.flags & H2B_PRESS_BLOCKS_HOLD) && timing->detected_press)))
			*held = FALSE;
	}
	timing->previous_pull = timing->pull;
	timing->pull = 0;
}

/* a press's or a hold's action (weapon_tick's press-and-hold case): fire the
barrel (a press the trigger's, a hold its other; reversed the other way), or charge */
static int h2_trigger_action(long weapon_index, struct h2_weapon_fields const *fields, struct h2_timing *timing, short action, boolean press)
{
	short fire = press ? fields->trigger.barrel : fields->trigger.primary;
	short reversed = press ? fields->trigger.primary : fields->trigger.barrel;

	switch (action)
	{
	case _h2t_action_fire:
		if (h2_barrel_can_fire(weapon_index, fields, timing, fire))
			h2_barrel_request(fields, timing, fire);
		break;
	case _h2t_action_fire_reversed:
		if (h2_barrel_can_fire(weapon_index, fields, timing, reversed))
			h2_barrel_request(fields, timing, reversed);
		break;
	case _h2t_action_charge:
		if (h2_trigger_can_charge(weapon_index, fields, timing))
			return h2_trigger_begin_charging(fields, timing);
		break;
	}
	return 0;
}

/* ---------- the lock-on (kirklandsig/halo2-decompiled 3768648, src/weapons/weapons.cpp) */

static boolean h2_lock_log(void)
{
	static int log = -1;

	if (log < 0)
		log = getenv("HALO_H2_LOCK_LOG") != NULL;
	return log != 0;
}

/* the trigger's lock state (weapon_trigger_begin_lock_on @0x103c40,
weapon_trigger_lock_target @0x103bd0, weapon_trigger_lose_target
@0x103b70, weapon_clear_trigger) */
static void h2_lock_state(long weapon_index, struct h2_timing *timing, char state, short timer, char const *why)
{
	if (h2_lock_log() && timing->trigger_state != state)
		platform_log("h2 lock: weapon %08lx tick %ld: %d -> %d (%s), target %08lx marker %d", (unsigned long)weapon_index, (long)game_time_get(),
			(int)timing->trigger_state, (int)state, why, (unsigned long)timing->target_index, (int)timing->target_marker);
	timing->trigger_state = state;
	timing->trigger_timer = timer;
}

/* weapon_trigger_begin_lock_on: half a second to lock (k_weapon_lock_seconds 0.5,
the retail XBE's and TU1-TU3's float at the multiply), rounded as real_to_long */
static void h2_lock_begin(long weapon_index, struct h2_timing *timing, char const *why)
{
	h2_lock_state(weapon_index, timing, _h2t_locking_on, (short)lroundf((real)TICKS_PER_SECOND * 0.5f), why);
}

/* weapon_get_recent_target @0x106280: the stored target if it still exists
and was the holder's less than a second ago */
static boolean h2_lock_recent(struct h2_timing const *timing)
{
	return timing->target_index != NONE && timing->tick - timing->target_time < TICKS_PER_SECOND && object_try_and_get(timing->target_index);
}

/* unit_get_lock_on_target @0x1061c0 for the weapon's holder (h2_aim.c): its
aim's lockable target, tracking while the trigger locks, holds or lost one */
static boolean h2_lock_find(long weapon_index, struct h2_timing const *timing, long *target, short *marker)
{
	boolean h2_aim_lock_target(long unit_index, long weapon_index, boolean tracking, long *object_index, short *marker_index);
	char state = timing->trigger_state;

	return h2_aim_lock_target(weapon_get(weapon_index)->object.parent_object_index, weapon_index,
		state == _h2t_waiting_for_target || state == _h2t_locking_on || state == _h2t_locked_on || state == _h2t_lost_target, target, marker);
}

/* weapon_tick's trigger loop, the first trigger: its pull made requests
(player: the weapon's holder is a player's) */
static int h2_trigger_update(long weapon_index, struct h2_weapon_fields const *fields, struct h2_timing *timing, boolean down, boolean blocked,
	boolean player)
{
	struct h2_trigger_timing const *trigger = &fields->trigger;
	short barrel = trigger->barrel;
	int events = 0;

	if (blocked)
	{
		down = FALSE;
		timing->hold_ticks = 0;
	}
	if (timing->trigger_timer > 0)
		timing->trigger_timer--;
	switch (timing->trigger_state)
	{
	case _h2t_idle:
		switch (trigger->behavior)
		{
		case _h2t_automatic:
			if (down && h2_barrel_can_fire(weapon_index, fields, timing, barrel))
				h2_barrel_request(fields, timing, barrel);
			if (!down)
				h2_barrel_clear_dry_fire(fields, timing, barrel);
			break;
		case _h2t_zoom_select:
		{
			/* (a fresh pull's barrel the zoom's: zoomed, the trigger's other) */
			long holder = weapon_get(weapon_index)->object.parent_object_index;
			struct unit_datum *unit = holder != NONE ? unit_try_and_get(holder) : NULL;

			if (unit && unit->unit.current_zoom_level != NONE && trigger->primary != NONE)
				barrel = trigger->primary;
		}
		/* fall through */
		case _h2t_once_per_pull:
			if (down)
			{
				if (timing->rearmed && h2_barrel_can_fire(weapon_index, fields, timing, barrel))
				{
					h2_barrel_request(fields, timing, barrel);
					timing->rearmed = FALSE;
				}
			}
			else
			{
				timing->rearmed = TRUE;
				h2_barrel_clear_dry_fire(fields, timing, trigger->barrel);
				if (trigger->behavior != _h2t_once_per_pull)
					h2_barrel_clear_dry_fire(fields, timing, trigger->primary);
			}
			break;
		/* (lock-on: a player's pull with a recent target starts the lock,
		without one fires the trigger's barrel, unguided; an AI's fires the
		locked barrel at once) */
		case _h2t_lock_on:
			if (down)
			{
				if (timing->rearmed && h2_barrel_can_fire(weapon_index, fields, timing, 0))
				{
					if (player)
					{
						if (h2_lock_recent(timing))
							h2_lock_begin(weapon_index, timing, "pulled on a target");
						else if (h2_barrel_can_fire(weapon_index, fields, timing, trigger->barrel))
						{
							h2_barrel_request(fields, timing, trigger->barrel);
							timing->rearmed = FALSE;
						}
					}
					else if (h2_barrel_can_fire(weapon_index, fields, timing, trigger->primary))
					{
						h2_barrel_request(fields, timing, trigger->primary);
						timing->rearmed = FALSE;
					}
				}
			}
			else
			{
				timing->rearmed = TRUE;
				h2_barrel_clear_dry_fire(fields, timing, trigger->barrel);
				h2_barrel_clear_dry_fire(fields, timing, trigger->primary);
			}
			break;
		case _h2t_press_and_hold:
			if (blocked)
			{
				timing->previous_pull = timing->pull = 0;
				timing->direction = 0;
			}
			else if (timing->pull > 0 || timing->previous_pull > 0)
			{
				boolean press, hold, release;

				h2_trigger_read_pull(fields, timing, &press, &hold, &release);
				if (press)
				{
					timing->detected_press = TRUE;
					events |= h2_trigger_action(weapon_index, fields, timing, trigger->press_action, TRUE);
				}
				if (hold)
				{
					timing->detected_hold = TRUE;
					events |= h2_trigger_action(weapon_index, fields, timing, trigger->hold_action, FALSE);
				}
				if (release)
				{
					timing->detected_press = timing->detected_hold = FALSE;
					h2_barrel_clear_dry_fire(fields, timing, trigger->barrel);
					h2_barrel_clear_dry_fire(fields, timing, trigger->primary);
				}
			}
			else
			{
				timing->detected_press = timing->detected_hold = FALSE;
				h2_barrel_clear_dry_fire(fields, timing, trigger->barrel);
				h2_barrel_clear_dry_fire(fields, timing, trigger->primary);
			}
			break;
		case _h2t_charge:
			if (down && h2_trigger_can_charge(weapon_index, fields, timing))
				events |= h2_trigger_begin_charging(fields, timing);
			else
				h2_barrel_clear_dry_fire(fields, timing, barrel);
			break;
		}
		break;
	/* (let go early: the trigger's barrel, uncharged) */
	case _h2t_charging:
		if (timing->trigger_timer)
		{
			if (!down)
			{
				h2_barrel_request(fields, timing, barrel);
				timing->trigger_state = _h2t_idle;
				timing->trigger_timer = 0;
				events |= H2_CHARGE_ENDED;
			}
		}
		else
		{
			timing->trigger_state = _h2t_charged;
			timing->trigger_timer = (short)lroundf((real)TICKS_PER_SECOND * trigger->charged_time);
			events |= H2_CHARGE_FULL;
		}
		break;
	case _h2t_charged:
		if (!down && !blocked)
			events |= h2_trigger_fire_charged_shot(fields, timing);
		if (!timing->trigger_timer && trigger->expired_action == _h2t_expired_fire)
			events |= h2_trigger_fire_charged_shot(fields, timing);
		break;
	/* (let go while waiting: the trigger's barrel, without a lock; let go
	after the target was lost: nothing. Held: a recent target starts the
	lock) */
	case _h2t_waiting_for_target:
	case _h2t_lost_target:
		if (!down && !blocked)
		{
			if (timing->trigger_state != _h2t_lost_target && h2_barrel_can_fire(weapon_index, fields, timing, trigger->barrel))
			{
				h2_barrel_request(fields, timing, trigger->barrel);
				timing->rearmed = FALSE;
			}
			h2_lock_state(weapon_index, timing, _h2t_idle, 0, timing->trigger_state == _h2t_lost_target ?
				"let go after the target was lost: nothing fired" : "let go waiting: unguided");
		}
		else if (h2_lock_recent(timing))
			h2_lock_begin(weapon_index, timing, "a target again");
		break;
	/* (let go while locking: the trigger's barrel, unguided. Held: the lock
	made when its half second is up - on the stored target, which may have
	changed meanwhile -, lost without a recent target) */
	case _h2t_locking_on:
		if (!down && !blocked)
		{
			if (h2_barrel_can_fire(weapon_index, fields, timing, trigger->barrel))
			{
				h2_barrel_request(fields, timing, trigger->barrel);
				timing->rearmed = FALSE;
			}
			h2_lock_state(weapon_index, timing, _h2t_idle, 0, "let go while locking: unguided");
		}
		else if (!h2_lock_recent(timing))
			h2_lock_state(weapon_index, timing, _h2t_lost_target, 0, "target lost while locking");
		else if (!timing->trigger_timer)
			h2_lock_state(weapon_index, timing, _h2t_locked_on, (short)TICKS_PER_SECOND, "locked");
		break;
	/* (let go: the locked barrel, at the stored target. Held: the lock kept
	a second, renewed while the holder's lock-on target is the stored one;
	a player's lost when the second is up) */
	case _h2t_locked_on:
		if (!down && !blocked)
		{
			if (h2_barrel_can_fire(weapon_index, fields, timing, trigger->primary))
				h2_barrel_request(fields, timing, trigger->primary);
			h2_lock_state(weapon_index, timing, _h2t_idle, 0, "let go locked: guided");
		}
		else
		{
			long target;
			short marker;

			if (h2_lock_find(weapon_index, timing, &target, &marker) && target == timing->target_index)
				timing->trigger_timer = (short)TICKS_PER_SECOND;
			if (!timing->trigger_timer && player)
				h2_lock_state(weapon_index, timing, _h2t_lost_target, 0, "lock lost");
		}
		break;
	}
	return events;
}

/* weapon_barrel_shot_is_due @0x102100 */
static boolean h2_barrel_shot_is_due(struct h2_weapon_fields const *fields, struct h2_timing *timing, short i, boolean *can_end, boolean *must_end)
{
	struct h2_barrel_timing const *tag = &fields->barrels[i];
	struct h2_barrel_state *barrel = &timing->barrels[i];
	real shots_per_second = (tag->shots_per_second[1] - tag->shots_per_second[0]) * barrel->level + tag->shots_per_second[0];
	real ticks_per_shot = shots_per_second > 0.0001f ? (real)TICKS_PER_SECOND / shots_per_second : 0.0f;
	boolean due = FALSE;

	if (!barrel->count || (real)barrel->timer + 1.0f >= ticks_per_shot)
		due = TRUE;
	if (tag->burst[0] && barrel->count < tag->burst[0])
		*can_end = *must_end = FALSE;
	else if (tag->burst[1] && barrel->count >= tag->burst[1])
	{
		*can_end = FALSE;
		*must_end = TRUE;
		due = FALSE;
	}
	else
	{
		*can_end = TRUE;
		*must_end = FALSE;
	}
	if (barrel->dry_fired)
	{
		due = FALSE;
		*must_end = TRUE;
	}
	else if (due && 1.0f > ticks_per_shot && ticks_per_shot > 0.0001f)
		barrel->shots_due += 1.0f / ticks_per_shot;
	return due;
}

/* weapon_barrel_take_shot @0x102fb0, its timing: a round paid for, or a
dry fire (no round, this engine's trigger not fired; a spent battery's
fires this engine's trigger once, for its empty effect - it fires nothing at
its maximum age). One shot a tick: the ones due past it are not taken */
static void h2_barrel_take_shot(long weapon_index, struct h2_weapon_fields const *fields, struct h2_timing *timing, short i)
{
	struct h2_barrel_state *barrel = &timing->barrels[i];
	struct weapon_magazine *magazine = h2_barrel_magazine(weapon_index, fields, i);
	boolean depleted = h2_battery_depleted(weapon_index, fields);
	boolean fired = TRUE;

	if (magazine)
	{
		fired = magazine->rounds_loaded >= fields->barrels[i].rounds_per_shot || TEST_FLAG(fields->barrels[i].flags, H2B_PARTIAL_SHOTS_BIT);
		fired = fired && magazine->rounds_loaded >= fields->barrels[i].rounds_minimum && (!depleted || cheat.infinite_ammo);
	}
	else
		fired = !depleted;
	if (fired)
	{
		barrel->count++;
		barrel->shot = TRUE;
	}
	else
	{
		barrel->dry_fired = TRUE;
		if (depleted)
			barrel->shot = TRUE;
	}
	barrel->timer = 0;
}

/* weapon_tick's barrel loop: each barrel through its states, its shot taken */
static void h2_barrels_update(long weapon_index, struct h2_weapon_fields const *fields, struct h2_timing *timing, boolean blocked)
{
	struct weapon_datum *weapon = weapon_get(weapon_index);
	short i;

	for (i = 0; i < fields->barrel_count; i++)
	{
		struct h2_barrel_timing const *tag = &fields->barrels[i];
		struct h2_barrel_state *barrel = &timing->barrels[i];
		struct weapon_magazine *magazine = h2_barrel_magazine(weapon_index, fields, i);
		/* (measured: a burst ends once its weapon is dropped or its reload begins) */
		boolean ends = blocked || weapon->object.parent_object_index == NONE || (magazine && magazine->state != _magazine_idle);

		barrel->shot = barrel->active = FALSE;
		if (barrel->ticks > 0)
			barrel->ticks--;
		switch (barrel->state)
		{
		case _h2b_idle:
			if (blocked)
				barrel->requested = FALSE;
			else if (barrel->requested)
			{
				boolean wait = FALSE;

				if (fields->barrel_count > 1)
				{
					struct h2_barrel_state const *other = &timing->barrels[i == 0];

					if (other->state == _h2b_firing && TEST_FLAG(tag->flags, H2B_WAITS_FOR_BURST_END_BIT))
						wait = TRUE;
					if (other->state == _h2b_late_recovery && TEST_FLAG(tag->flags, H2B_WAITS_FOR_RECOVERY_END_BIT))
						wait = TRUE;
				}
				if (!wait)
					barrel->state = _h2b_firing;
			}
			/* (an empty magazine's reload: this engine's, weapons.c's idle trigger) */
			if (barrel->state != _h2b_firing)
				break;
		/* (an idle barrel asked shoots on the same tick) */
		/* fall through */
		case _h2b_firing:
		{
			boolean can_end = FALSE, must_end = FALSE;

			if (ends)
				h2_barrel_begin_recovery(fields, timing, i);
			else if (h2_barrel_shot_is_due(fields, timing, i, &can_end, &must_end))
			{
				if (can_end && !barrel->requested)
					h2_barrel_begin_recovery(fields, timing, i);
				else
				{
					barrel->requested = FALSE;
					barrel->active = TRUE;
					h2_barrel_take_shot(weapon_index, fields, timing, i);
				}
			}
			else if (must_end || (can_end && !barrel->requested))
				h2_barrel_begin_recovery(fields, timing, i);
			else
			{
				barrel->active = TRUE;
				barrel->timer = (char)MIN((long)barrel->timer + 1, (long)H2B_TIMER_LIMIT);
			}
			break;
		}
		case _h2b_recovering:
			if (!barrel->ticks)
				h2_barrel_begin_late_recovery(fields, timing, i);
			break;
		case _h2b_late_recovery:
			if (!barrel->ticks)
				h2_barrel_reset(fields, timing, i);
			break;
		}
		if (barrel->active)
		{
			barrel->level += tag->level_rise * (1.0f / TICKS_PER_SECOND);
			if (barrel->level > 1.0f)
				barrel->level = 1.0f;
		}
		else if (barrel->level > 0.0f)
		{
			barrel->level -= tag->level_decay * (1.0f / TICKS_PER_SECOND);
			if (barrel->level < 0.0f)
				barrel->level = 0.0f;
		}
	}
}

/* (weapons.c, every tick, each trigger as it is read - its toggles and
analog pull made -, before its state) trigger 0's turn runs Halo 2's
trigger and barrels for the tick; the charge events for weapons.c to make
(its charging effect, the charged state), 0: none. A trigger is blocked,
as Halo 2's (input_commands' block, its state timer, overheated), when
its weapon is being readied or put away or is overheated; a busy unit's
(a melee, a throw) trigger is let go but its burst goes on, as measured */
H2_ALIGN int h2_barrel_update(long weapon_index, short trigger_index, boolean down)
{
	struct h2_weapon_fields const *fields;
	struct h2_timing *timing;
	struct weapon_datum *weapon;
	boolean blocked, player;
	real pull;
	int events;

	if (trigger_index != 0 || !(fields = h2_timing_fields(weapon_index)) || !(timing = h2_timing_get(weapon_index)))
		return 0;
	weapon = weapon_get(weapon_index);
	timing->tick = game_time_get();
	blocked = weapon->weapon.state_timer > 0 || TEST_FLAG(weapon->weapon.flags, _weapon_overheated_bit);
	/* (the pull: the holder's analog trigger, a full pull for a held trigger
	without one - a key, an AI -, none let go; weapon_set_control_input @0x100430) */
	pull = weapon->weapon.primary_trigger > 0.0f ? weapon->weapon.primary_trigger : (down ? 1.0f : 0.0f);
	if (!down && TEST_FLAG(weapon->weapon.control_flags, _weapon_control_user_busy_bit))
		pull = 0.0f;
	timing->pull = (unsigned char)(long)(MIN(MAX(pull, 0.0f), 1.0f) * 255.0f);
	/* (a lock-on weapon's stored target, as Halo 2's weapon_set_control_input @0x100430 refreshes it before the
	weapon's update: a player's first trigger, until it locks) */
	{
		long holder = weapon->object.parent_object_index;
		struct unit_datum *unit = holder != NONE ? unit_try_and_get(holder) : NULL;

		player = unit && unit->unit.player_index != NONE;
		if (timing->target_index != NONE && !object_try_and_get(timing->target_index))
			timing->target_index = NONE;
		if (fields->trigger.behavior == _h2t_lock_on && timing->trigger_state != _h2t_locked_on && player)
		{
			long target;
			short marker;

			if (h2_lock_find(weapon_index, timing, &target, &marker))
			{
				timing->target_index = target;
				timing->target_marker = marker;
				timing->target_time = timing->tick;
			}
		}
	}
	events = h2_trigger_update(weapon_index, fields, timing, down, blocked, player);
	h2_barrels_update(weapon_index, fields, timing, blocked);
	return events;
}

/* the barrel of this engine's trigger, NONE none */
static short h2_trigger_barrel(long weapon_index, struct h2_weapon_fields const *fields, short trigger_index)
{
	short i;

	for (i = 0; i < fields->barrel_count; i++)
	{
		if ((i == fields->trigger.barrel || i == fields->trigger.primary) && h2_barrel_trigger(weapon_index, fields, i) == trigger_index)
			return i;
	}
	return NONE;
}

/* whether this engine's trigger fires this tick: its barrel took a shot
(h2_barrel_update); -1 not a weapon run as Halo 2's */
static int h2_barrel_fires(long weapon_index, short trigger_index)
{
	struct h2_weapon_fields const *fields;
	struct h2_timing *timing;
	short i;

	if (trigger_index < 0 || trigger_index > 1 || !(fields = h2_timing_fields(weapon_index)))
		return -1;
	timing = h2_timing_now(weapon_index);
	if (!timing)
		return 0;
	for (i = 0; i < fields->barrel_count; i++)
	{
		if (timing->barrels[i].shot && h2_barrel_trigger(weapon_index, fields, i) == trigger_index)
			return 1;
	}
	return 0;
}

/* (weapons.c's idle trigger: weapon_trigger_begin_firing forced - no
charge or overload of this engine's -) whether the weapon is run as Halo 2's */
H2_ALIGN boolean h2_barrel_owns(long weapon_index)
{
	return h2_timing_fields(weapon_index) != NULL;
}

/* (h2_recoil.c) whether this engine's trigger's barrel is firing this tick, Halo 2's "active": a shot taken or
its burst's next one waited for; -1 not a weapon run as Halo 2's */
H2_ALIGN int h2_barrel_active(long weapon_index, short trigger_index)
{
	struct h2_weapon_fields const *fields;
	struct h2_timing *timing;
	short i;

	if (trigger_index < 0 || trigger_index > 1 || !(fields = h2_timing_fields(weapon_index)))
		return -1;
	timing = h2_timing_now(weapon_index);
	if (!timing)
		return 0;
	for (i = 0; i < fields->barrel_count; i++)
	{
		if (timing->barrels[i].active && h2_barrel_trigger(weapon_index, fields, i) == trigger_index)
			return 1;
	}
	return 0;
}

/* (weapon_trigger_can_fire_again) -1: the engine's own test; else whether
the trigger fires this tick (h2_barrel_fires) */
H2_ALIGN int h2_burst_can_fire(long weapon_index, short trigger_index, real required_ticks, boolean latched, boolean released)
{
	(void)required_ticks;
	(void)latched;
	(void)released;
	return h2_barrel_fires(weapon_index, trigger_index);
}

/* (the idle trigger, every tick, before the trigger is read) whether the
trigger fires with or without its pull: its barrel took a shot this tick
(a burst's rounds, a kept request, a charged bolt let go) */
H2_ALIGN boolean h2_burst_continues(long weapon_index, short trigger_index)
{
	return h2_barrel_fires(weapon_index, trigger_index) > 0;
}

/* (weapons.c, a shot's projectiles) the target a Halo 2 lock-on weapon's
round follows, Halo 2's weapon_barrel_create_projectiles @0x104150
(kirklandsig/halo2-decompiled 3768648, src/weapons/weapons.cpp): a player's round
from a barrel that "tracks the aim target" the aim's (aim_target, this
engine's player_aim_projectile's), from one that "tracks the stored
target" - the rocket launcher's locked barrel - the weapon's stored target,
from any other none (the aim assist only bends it); an AI's from a barrel
tracking the stored target only a vehicle or a seated biped it aims at.
Any other weapon (and a Halo 1 level's): aim_target, as before */
H2_ALIGN long h2_burst_shot_target(long weapon_index, short trigger_index, boolean player, long aim_target)
{
	struct h2_weapon_fields const *fields;
	struct h2_timing *timing;
	short i, fired = NONE;
	unsigned long flags;

	if (!(fields = h2_timing_fields(weapon_index)) || fields->trigger.behavior != _h2t_lock_on || !(timing = h2_timing_now(weapon_index)))
		return aim_target;
	for (i = 0; i < fields->barrel_count && fired == NONE; i++)
	{
		if (timing->barrels[i].shot && h2_barrel_trigger(weapon_index, fields, i) == trigger_index)
			fired = i;
	}
	if (fired == NONE)
		return aim_target;
	flags = fields->barrels[fired].flags;
	if (player)
	{
		long target = NONE;

		if (TEST_FLAG(flags, H2B_TRACKS_AIM_TARGET_BIT) && aim_target != NONE)
			target = aim_target;
		else if (TEST_FLAG(flags, H2B_TRACKS_STORED_TARGET_BIT) && timing->target_index != NONE && object_try_and_get(timing->target_index))
			target = timing->target_index;
		if (h2_lock_log())
			platform_log("h2 lock: weapon %08lx tick %ld: barrel %d fired, %s %08lx", (unsigned long)weapon_index, (long)game_time_get(),
				(int)fired, target != NONE ? "guided at" : "unguided", (unsigned long)target);
		return target;
	}
	if (TEST_FLAG(flags, H2B_TRACKS_STORED_TARGET_BIT) && aim_target != NONE)
	{
		struct object_datum *object = object_try_and_get(aim_target);

		if (!object || !(object->object.type == _object_type_vehicle ||
			(object->object.type == _object_type_biped && ((struct unit_datum *)object)->unit.parent_seat_index != NONE)))
		{
			return NONE;
		}
	}
	return aim_target;
}

/* (h2_projectiles.c, the HUD) a Halo 2 lock-on weapon's lock as Halo 2's
weapon status has it (weapon_get_status, src/weapons/weapons.cpp): with rounds
loaded, its trigger idle with a recent target available, locking (its
fraction done) or locked, and the target. FALSE: not such a weapon */
H2_ALIGN boolean h2_burst_lock_status(long weapon_index, boolean *available, boolean *locking, boolean *locked, real *fraction,
	long *target_index, short *target_marker)
{
	struct h2_weapon_fields const *fields;
	struct h2_timing const *timing;
	struct h2_timing *slots;
	long slot = DATUM_INDEX_TO_ABSOLUTE_INDEX(weapon_index);

	*available = *locking = *locked = FALSE;
	*fraction = 0.0f;
	*target_index = NONE;
	*target_marker = NONE;
	if (!(fields = h2_timing_fields(weapon_index)) || fields->trigger.behavior != _h2t_lock_on)
		return FALSE;
	if (!(slots = h2_timing_table()) || slot < 0 || slot >= MAXIMUM_OBJECTS_PER_MAP || slots[slot].weapon_index != weapon_index)
		return TRUE;
	timing = &slots[slot];
	if (weapon_get(weapon_index)->weapon.magazines[0].rounds_loaded <= 0 || timing->target_index == NONE ||
		!object_try_and_get(timing->target_index))
	{
		return TRUE;
	}
	switch (timing->trigger_state)
	{
	case _h2t_idle:
		*available = h2_lock_recent(timing);
		break;
	case _h2t_locking_on:
		*locking = TRUE;
		*fraction = 1.0f - (real)timing->trigger_timer / (real)lroundf((real)TICKS_PER_SECOND * 0.5f);
		break;
	case _h2t_locked_on:
		*locked = TRUE;
		break;
	}
	if (*available || *locking || *locked)
	{
		*target_index = timing->target_index;
		*target_marker = timing->target_marker;
	}
	return TRUE;
}

/* (h2_burst_holds_grenade) the burst's rounds still to come, its barrel's */
static long h2_burst_left(long weapon_index, short *barrel_index)
{
	struct h2_weapon_fields const *fields = h2_timing_fields(weapon_index);
	long slot = DATUM_INDEX_TO_ABSOLUTE_INDEX(weapon_index);
	struct h2_barrel_state const *barrel;
	struct h2_timing *slots;
	short i;

	if (!fields || !(slots = h2_timing_table()) || slot < 0 || slot >= MAXIMUM_OBJECTS_PER_MAP || slots[slot].weapon_index != weapon_index)
		return 0;
	i = h2_trigger_barrel(weapon_index, fields, 0);
	if (i == NONE || fields->barrels[i].burst[1] <= 1)
		return 0;
	barrel = &slots[slot].barrels[i];
	*barrel_index = i;
	return barrel->state == _h2b_firing && barrel->count < fields->barrels[i].burst[1] ? fields->barrels[i].burst[1] - barrel->count : 0;
}

/* (weapons.c, the idle trigger: an empty magazine's reload) whether the
reload waits: a burst weapon's emptied magazine starts it 13 ticks after
the last round (H2_BURST_RELOAD_WAIT_TICKS), the trigger held or not. A
weapon without a burst reloads the next tick, as before */
H2_ALIGN boolean h2_burst_reload_waits(long weapon_index, short trigger_index)
{
	struct weapon_datum *weapon = weapon_get(weapon_index);
	struct weapon_definition *definition = weapon_definition_get(weapon->definition_index);
	struct weapon_trigger_definition *trigger;

	if (!h2_player_physics_level_fast() || trigger_index < 0 || trigger_index > 1 || trigger_index >= definition->weapon.triggers.count)
		return FALSE;
	trigger = TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, trigger_index, struct weapon_trigger_definition);
	if (trigger->port_burst_tag != WEAPON_TRIGGER_BURST_TAG || trigger->burst_shots <= 1)
		return FALSE;
	return (real)weapon->weapon.triggers[trigger_index].idle_ticks + 1.0f < (real)H2_BURST_RELOAD_WAIT_TICKS;
}

/* (units.c, the unit's grenade throw, every tick) whether the throw press
is held back: a press first seen while the unit's burst weapon has rounds
of a burst still to fire is lost - it throws nothing, even held past the
burst, until it is let go and pressed again. Measured in the retail game
(presses logged beside the traces, every tick
+-1 and a row every other tick; each press reaches the game a fixed 4-6
ticks after its label, the fire press's label-to-first-round time):
- fire and grenade 30 ms apart (one frame: the same tick) -
  the throw wins, no round fires (frags 1 -> 0 at 10158, magazine 33);
- grenade 150 ms after fire: fire 25852, grenade 25854, first round 25856 (4 after
  its press): the grenade reached the game at ~25858, the second round's
  tick - all three rounds fire (25856/58/60), the throw is lost (frags 2
  to the trace's end);
- grenade 250 ms after fire: fire 26051, grenade 26057, first round 26057 (6 after
  its press): the grenade reached it at ~26063, after the burst's last
  round (26061) - thrown at once (frags 2 -> 1 at 26063, 6 after its
  label like the round).
A press with the pull (no round fired yet) is not held back: the throw
begins and the trigger cannot fire (the engine's busy unit), as retail's
first case. Not observed: a press inside the burst still held when it
ends (retail's 120 ms press was let go about then).
Eleven more retail presses (Zanzibar split screen,
the map's BR, input latency 3-5 ticks):
in 7 of them the throw cut the burst - rounds 1 and 2 fired, round 3 never did,
the grenade in the hand 3 ticks after round 2 (one after round 3 was due);
in 3 the press was lost and the burst completed; one control after the
burst threw 3 ticks after round 3. With that latency the earlier 250 ms press
landed after the burst: it was the control's case, not one inside it. So
here: a press first seen while the burst's last round is still to come
cuts the burst (its barrel's recovery begins, that round not fired) and
the throw goes on; one first seen earlier in the burst is lost as before.
Where retail's boundary between the two lies is not settled (the press's
arrival tick is +-2 at that latency). HALO_H2_BURST_GRENADE_R4=1: the
older rule (every press inside a burst lost) */
H2_ALIGN boolean h2_burst_holds_grenade(long unit_index, boolean pressed)
{
	long weapon_index = unit_inventory_get_weapon(unit_index, unit_get(unit_index)->unit.current_weapon_index);
	struct h2_weapon_fields const *fields;
	struct h2_timing *timing;
	short barrel_index = NONE;
	long left;

	if (weapon_index == NONE || !(fields = h2_timing_fields(weapon_index)) || !(timing = h2_timing_get(weapon_index)))
		return FALSE;
	if (!pressed)
	{
		timing->grenade_held = FALSE;
		return FALSE;
	}
	if (timing->grenade_held)
		return TRUE;
	left = h2_burst_left(weapon_index, &barrel_index);
	/* a press first seen with only the burst's last round to come
	cuts the burst: that round is not fired and the throw goes on */
	if (left == 1 && !HALO_ENV_ONCE("HALO_H2_BURST_GRENADE_R4"))
	{
		h2_barrel_begin_recovery(fields, timing, barrel_index);
		return FALSE;
	}
	if (left)
		timing->grenade_held = TRUE;
	return timing->grenade_held;
}

/* (weapons.c, the heat lost this tick) Halo 2's weapon loses its heat at its
overheated rate while overheated (weap @168, where it has one: the plasma
rifle's and the Sentinel Beam's 0.35 a second against their 0.85), its
heat loss a second otherwise (Kirk's Halo 2 decompilation, the weapon
update). Another title's weapon loses it by that title's rule
(title_rules.h: Halo 3's, h3_title_rules.c).
HALO_H2_OVERHEAT_LOSS_OLD=1: always the heat loss a second */
H2_ALIGN real h2_weapon_heat_loss(long weapon_index, real heat_loss)
{
	struct title_rules const *rules = title_rules();
	struct weapon_datum *weapon;
	struct h2_weapon_fields const *fields;

	if (!(h2_player_physics_level_fast() || rules->weapon_overheated_heat_loss) || HALO_ENV_ONCE("HALO_H2_OVERHEAT_LOSS_OLD"))
		return heat_loss;
	weapon = weapon_get(weapon_index);
	if (!TEST_FLAG(weapon->weapon.flags, _weapon_overheated_bit))
		return heat_loss;
	/* (the level's title's own rule) */
	if (rules->weapon_overheated_heat_loss)
		return rules->weapon_overheated_heat_loss(weapon_index, heat_loss);
	fields = h2_weapon_fields_get(weapon->definition_index);
	return fields && fields->overheated_heat_loss > 0.0f ? fields->overheated_heat_loss / TICKS_PER_SECOND : heat_loss;
}

/* (weapons.c, a shot's projectiles) the one marker of marker_count a
staggered gun fires this shot, the next in turn - its vehicle's unit flag,
h2_vehicles.c, set from its barrel's flag 12 -; NONE: every marker, as
before (a Halo 1 level, a gun that does not stagger, one marker;
HALO_H2_STAGGER_FIRE=0: as before). Another title's guns take their
markers by that title's rule (title_rules.h: Halo 3's, h3_title_rules.c) */
H2_ALIGN short h2_burst_stagger_marker(long weapon_index, short trigger_index, long owner_object_index, short marker_count)
{
	boolean h2_rules_level(void);
	struct weapon_datum *weapon;
	struct unit_datum *owner;
	struct weapon_trigger *trigger;
	unsigned long turn;

	if (title_rules()->gun_marker)
		return title_rules()->gun_marker(weapon_index, trigger_index, owner_object_index, marker_count);
	if (marker_count < 2 || trigger_index != 0 || owner_object_index == NONE || !h2_rules_level())
		return NONE;
	{
		char const *off = HALO_ENV_ONCE("HALO_H2_STAGGER_FIRE");

		if (off && !atoi(off))
			return NONE;
	}
	owner = unit_try_and_get(owner_object_index);
	if (!owner || !TEST_FLAG(unit_definition_get(owner->definition_index)->unit.flags, H2_UNIT_GUN_STAGGERED_BIT))
		return NONE;
	weapon = weapon_get(weapon_index);
	trigger = &weapon->weapon.triggers[trigger_index];
	turn = (((trigger->flags >> H2_STAGGER_TURN_SHIFT) & H2_STAGGER_TURN_MASK) + 1) % (unsigned long)marker_count;
	trigger->flags = (trigger->flags & ~((unsigned long)H2_STAGGER_TURN_MASK << H2_STAGGER_TURN_SHIFT)) | (turn << H2_STAGGER_TURN_SHIFT);
	return (short)turn;
}
