/*
H2D_ORACLE.C

port: the decompilation's oracle (milestone 1 of bringing Halo 2's own
decompiled code into Halo 2 mode; h2d_api.h). Test builds only, off unless
asked: HALO_H2_DECOMP_ORACLE=<file.tsv> makes the game, as its main loop
first runs in Halo 2 mode, open every Halo 2 map in the player's MCC folder
(HALO_H2_DECOMP_ORACLE_MAPS, else Halo 2 mode's own), put each in the tag
window (h2_tag_window.c) and call, for every tag of the groups below, this
port's own reading of a rule and the decompilation's function for it, on the
same tags and arguments, then exit (HALO_H2_DECOMP_ORACLE_STAY=1: play on).

	proj    projectiles.cpp 0xfd4c0 (the material response) against
	        h2_weapons.c's h2w_responses_read, for every global material
	jpt!    damage.cpp 0xd5bc0 (the damage table) against h2_damage.c's
	        h2d_table, for the damage effect's groups and every armor pair
	weap    weapons.cpp 0x103e60 / 0x103f60 (the barrel's recovery) against
	        the barrel and recovery time h2_weapons.c gives items/weapons.c
	char    character_tag_accessors.cpp against h2_ai.c's character reads
	        (its blocks, its weapons' and firing patterns' entries for every
	        weapon of the map, its grenades, its perception)

Each row: map, group, tag, function, key, this port's value, the
decompilation's, and "same" or a class of difference; a tag whose every key
agrees is one "same" row with the count. A tag of a shared map is compared
once (the first map naming it).

	jmad    the animation codecs' channel decoders (0x28c470..0x28d840,
	        0x2c4d60..) against h2_animation.c's codec_decode, every channel
	        sample (a node at a frame) of every animation of the graphs named
	        by HALO_H2_DECOMP_ORACLE_JMAD (default the Master Chief's; "all")
*/

/* (plain stdio: the table goes to a host file) */
#define HALO_LINUX_PLATFORM_LAYER 1

#include "cseries.h"

#if defined(HALO_H2_DECOMP) && !defined(HALO_RELEASE)

#include "h2_cache.h"
#include "h2_tag_window.h"
#include "h2d_api.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* (the game's units open files by Xbox path, port/linux/include/stdio.h: this
unit's are the host's) */
#undef fopen
#undef malloc
#undef free
#undef calloc
#undef realloc
#include "h2_heap.h" /* (64-bit: the C heap in the Xbox address space) */

void platform_log(char const *format, ...);
unsigned long system_milliseconds(void);
int halo2_files_folder(char *path, unsigned long size);
char const *h2_maps_directory_of(char const *name);

/* this port's readers (the oracle entries of h2_weapons.c, h2_damage.c, h2_ai.c) */
short h2_weapons_oracle_response(struct h2_cache *cache, unsigned long address, short material);
boolean h2_weapons_oracle_barrel(struct h2_cache *cache, unsigned long address, short *barrel_index, float *recovery,
	float *soft_fraction);
float h2_damage_oracle_table(struct h2_cache *cache, unsigned long const groups[2], unsigned long const armor[2]);
unsigned long h2_ai_oracle_character(struct h2_cache *cache, long tag, unsigned long field, unsigned long element_size,
	long weapon, unsigned long *pattern, unsigned long *fallback);

/* ---------- constants */

enum
{
	MAXIMUM_MAPS = 64,
	MAXIMUM_SEEN = 32768,
	MAXIMUM_ARMORS = 256,
	H2O_GLOBALS_MATERIALS = 0x150,
	H2O_GLOBAL_MATERIAL_SIZE = 0xB4,
};

/* ---------- globals */

static struct
{
	FILE *out;
	char map[64];
	/* the counts: rows compared, the same, different, trapped */
	long compared, same, differ, trapped;
	long by_function[16][3];
	/* shared tags compared already (their address and group) */
	unsigned long seen[MAXIMUM_SEEN];
	long seen_count;
	/* a tag's keys all the same so far, and how many */
	long tag_keys;
	boolean tag_differs;
} h2o;

static char const *const h2o_functions[] =
{
	"0xfd4c0 material response", "0xd5bc0 damage table", "0x103e60+0x103f60 barrel recovery",
	"0x1e4990.. character block", "0x1e4b50.. character variant block", "0x1e5280 character weapon",
	"0x1e5300 character firing pattern", "0x1e53e0 character grenade", "0x1e51a0 character perception entry",
	"0x1e53e0 squad grenades (census)", "0x28c470..0x28d840 animation channel decoders",
};
enum
{
	_f_response, _f_damage, _f_barrel, _f_block, _f_variant, _f_weapon, _f_pattern, _f_grenade, _f_situation, _f_census,
	_f_animation,
	NUMBER_OF_ORACLE_FUNCTIONS
};

/* ---------- private code */

static unsigned long read32(struct h2_cache *cache, unsigned long address)
{
	return h2_cache_read32(cache, address);
}

/* a tag index's salted handle (what tag data holds, and the decompilation's
tag index): NONE none */
static long handle_of(struct h2_cache *cache, long index)
{
	struct h2_cache_tag t;

	return index != NONE && h2_cache_tag_get(cache, index, &t) ? (long)t.handle : NONE;
}

static void group_text(unsigned long group, char text[5])
{
	text[0] = (char)(group >> 24), text[1] = (char)(group >> 16), text[2] = (char)(group >> 8), text[3] = (char)group;
	text[4] = 0;
}

/* a row: differ is the class of a difference ("" for the same) */
static void row(short function, struct h2_cache *cache, long tag, char const *key, char const *ark, char const *decomp,
	char const *differ, int trapped)
{
	struct h2_cache_tag t;
	char group[5] = "?";

	h2o.compared++;
	h2o.tag_keys++;
	if (trapped)
	{
		h2o.trapped++;
		h2o.by_function[function][2]++;
	}
	else if (differ && differ[0])
	{
		h2o.differ++;
		h2o.by_function[function][1]++;
	}
	else
	{
		h2o.same++;
		h2o.by_function[function][0]++;
		return;
	}
	h2o.tag_differs = TRUE;
	if (h2_cache_tag_get(cache, tag, &t))
		group_text(t.group_tag, group);
	fprintf(h2o.out, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n", h2o.map, group, h2_cache_tag_name(cache, tag), h2o_functions[function],
		key, ark, decomp, trapped ? "decomp-trap" : differ);
}

static void tag_begin(void)
{
	h2o.tag_keys = 0;
	h2o.tag_differs = FALSE;
}

static void tag_end(struct h2_cache *cache, long tag, short function)
{
	struct h2_cache_tag t;
	char group[5] = "?", keys[32];

	if (h2o.tag_differs || !h2o.tag_keys)
		return;
	if (h2_cache_tag_get(cache, tag, &t))
		group_text(t.group_tag, group);
	snprintf(keys, sizeof(keys), "%ld keys", h2o.tag_keys);
	fprintf(h2o.out, "%s\t%s\t%s\t%s\t%s\t\t\tsame\n", h2o.map, group, h2_cache_tag_name(cache, tag), h2o_functions[function], keys);
}

/* whether a tag (of a shared map) was compared already; marked if not */
static boolean seen(struct h2_cache *cache, struct h2_cache_tag const *t)
{
	long i;

	if (h2_cache_address_source(cache, t->address) == 0)
		return FALSE;
	for (i = 0; i < h2o.seen_count; i++)
	{
		if (h2o.seen[i] == t->address)
			return TRUE;
	}
	if (h2o.seen_count < MAXIMUM_SEEN)
		h2o.seen[h2o.seen_count++] = t->address;
	return FALSE;
}

static unsigned long globals_address(struct h2_cache *cache)
{
	long matg = h2_cache_tag_find(cache, 'matg', "globals\\globals");
	struct h2_cache_tag t;

	return matg != NONE && h2_cache_tag_get(cache, matg, &t) ? t.address : 0;
}

/* proj: every global material's response */
static void oracle_projectile(struct h2_cache *cache, long tag, struct h2_cache_tag const *t)
{
	unsigned long globals = globals_address(cache), materials;
	long material_count = 0, m;

	if (!globals || !h2_cache_block(cache, globals + H2O_GLOBALS_MATERIALS, H2O_GLOBAL_MATERIAL_SIZE, &material_count, &materials))
		return;
	tag_begin();
	for (m = 0; m < material_count; m++)
	{
		short ark = h2_weapons_oracle_response(cache, t->address, (short)m);
		long decomp = NONE;
		int result = h2d_projectile_material_response(handle_of(cache, tag), (short)m, &decomp);
		char key[48], a[32], d[32];
		long count = (long)read32(cache, t->address + 0x19C);
		char const *differ = "";

		snprintf(key, sizeof(key), "material %ld", m);
		snprintf(a, sizeof(a), "%d", (int)ark);
		snprintf(d, sizeof(d), "%ld", result == H2D_OK || result == H2D_NONE ? decomp : (long)result);
		if (result != H2D_TRAPPED && (long)ark != decomp)
			differ = count > 16 && (decomp >= 16 || ark == -1) ? "ark-keeps-16-responses" : "response";
		row(_f_response, cache, tag, key, a, d, differ, result == H2D_TRAPPED);
	}
	tag_end(cache, tag, _f_response);
}

/* jpt!: its damage groups against every armor pair of the globals' materials */
static void oracle_damage(struct h2_cache *cache, long tag, struct h2_cache_tag const *t)
{
	static unsigned long armors[MAXIMUM_ARMORS][2];
	unsigned long globals = globals_address(cache), materials, groups[2];
	long material_count = 0, armor_count = 0, m, a;

	if (!globals || !h2_cache_block(cache, globals + H2O_GLOBALS_MATERIALS, H2O_GLOBAL_MATERIAL_SIZE, &material_count, &materials))
		return;
	for (m = 0; m < material_count && armor_count < MAXIMUM_ARMORS; m++)
	{
		unsigned long pair[2];

		pair[0] = read32(cache, materials + H2O_GLOBAL_MATERIAL_SIZE * m + 0x10);
		pair[1] = read32(cache, materials + H2O_GLOBAL_MATERIAL_SIZE * m + 0x14);
		for (a = 0; a < armor_count && (armors[a][0] != pair[0] || armors[a][1] != pair[1]); a++)
			;
		if (a == armor_count)
			armors[armor_count][0] = pair[0], armors[armor_count][1] = pair[1], armor_count++;
	}
	groups[0] = read32(cache, t->address + 0x50);
	groups[1] = read32(cache, t->address + 0x54);
	tag_begin();
	for (a = 0; a < armor_count; a++)
	{
		float ark = h2_damage_oracle_table(cache, groups, armors[a]), decomp = 1.0f;
		int result = h2d_damage_table_multiplier(groups[0], groups[1], armors[a][0], armors[a][1], &decomp);
		char key[96], sa[32], sd[32], g0[48] = "", g1[48] = "", a0[48] = "", a1[48] = "";

		h2_cache_string(cache, groups[0], g0, sizeof(g0));
		h2_cache_string(cache, groups[1], g1, sizeof(g1));
		h2_cache_string(cache, armors[a][0], a0, sizeof(a0));
		h2_cache_string(cache, armors[a][1], a1, sizeof(a1));
		snprintf(key, sizeof(key), "%s/%s on %s/%s", g0, g1, a0, a1);
		snprintf(sa, sizeof(sa), "%.6g", ark);
		snprintf(sd, sizeof(sd), "%.6g", decomp);
		row(_f_damage, cache, tag, key, sa, sd, result != H2D_TRAPPED && ark != decomp ? "multiplier" : "", result == H2D_TRAPPED);
	}
	tag_end(cache, tag, _f_damage);
}

/* weap: the barrel this port reads, its recovery in ticks at 30 a second */
static void oracle_barrel(struct h2_cache *cache, long tag, struct h2_cache_tag const *t)
{
	short barrel = NONE, hard = 0, soft = 0;
	float recovery = 0.0f, soft_fraction = 0.0f, accumulator = 0.0f;
	int result;
	char key[48], a[96], d[96];
	char const *differ = "";
	long ark_ticks;

	if (!h2_weapons_oracle_barrel(cache, t->address, &barrel, &recovery, &soft_fraction))
		return;
	tag_begin();
	result = h2d_barrel_recovery(handle_of(cache, tag), barrel, 30, &accumulator, &hard, &soft);
	/* (items/weapons.c: an actor's trigger ready again once its idle ticks + 1 reach recovery x 30) */
	ark_ticks = recovery > 0.0f ? (long)ceilf(recovery * 30.0f - 1.0f - 0.0001f) : 0;
	if (ark_ticks < 0)
		ark_ticks = 0;
	snprintf(key, sizeof(key), "barrel %d", (int)barrel);
	snprintf(a, sizeof(a), "recovery %.4g s = %.3g ticks, ready after %ld", recovery, recovery * 30.0f, ark_ticks);
	snprintf(d, sizeof(d), "hard %d + soft %d ticks (soft fraction %.3g)%s", (int)hard, (int)soft, soft_fraction,
		result == H2D_BAD_ARGUMENT ? " barrel past 2" : "");
	if (result == H2D_OK && (long)hard + soft != (recovery > 0.0f ? (long)floorf(recovery * 30.0f) : 0))
		differ = "recovery-ticks";
	else if (result == H2D_OK && soft > 0)
		differ = "soft-recovery";
	row(_f_barrel, cache, tag, key, a, d, result == H2D_BAD_ARGUMENT ? "barrel-index" : differ, result == H2D_TRAPPED);
	tag_end(cache, tag, _f_barrel);
}

static void address_text(unsigned long address, char *text, size_t size)
{
	if (address)
		snprintf(text, size, "%08lX", address);
	else
		snprintf(text, size, "none");
}

/* char: its blocks, weapons, firing patterns, grenades, perception */
static void oracle_character(struct h2_cache *cache, long tag, long const *weapons, long weapon_count)
{
	static struct
	{
		short which;
		unsigned long field, size;
		char const *name;
	} const blocks[] =
	{
		{ H2D_CHARACTER_GENERAL, 0x34, 0x0C, "general" },
		{ H2D_CHARACTER_VITALITY, 0x3C, 0x70, "vitality" },
		{ H2D_CHARACTER_LOOK, 0x54, 0x50, "look" },
		{ H2D_CHARACTER_MOVEMENT, 0x5C, 0x24, "movement" },
	};
	static struct
	{
		short which;
		unsigned long field, size;
		char const *name;
	} const variant_blocks[] =
	{
		{ 2, 0x74, 0x10, "engage" }, { 3, 0x7C, 0x40, "charge" }, { 4, 0x84, 0x14, "evasion" },
		{ 5, 0x8C, 0x40, "cover" }, { 6, 0x94, 0x4C, "retreat" }, { 7, 0x9C, 0x14, "search" }, { 8, 0xA4, 0x24, "pre-search" },
	};
	short b;
	long w;
	char a[32], d[32], key[300];
	unsigned long ark, decomp;
	int result;

	tag_begin();
	for (b = 0; b < (short)NUMBEROF(blocks); b++)
	{
		ark = h2_ai_oracle_character(cache, tag, blocks[b].field, blocks[b].size, NONE, NULL, NULL);
		result = h2d_character_block(handle_of(cache, tag), blocks[b].which, &decomp);
		address_text(ark, a, sizeof(a)), address_text(decomp, d, sizeof(d));
		row(_f_block, cache, tag, blocks[b].name, a, d, ark != decomp ? "block" : "", result == H2D_TRAPPED);
	}
	for (b = 0; b < (short)NUMBEROF(variant_blocks); b++)
	{
		ark = h2_ai_oracle_character(cache, tag, variant_blocks[b].field, variant_blocks[b].size, NONE, NULL, NULL);
		result = h2d_character_variant_block(handle_of(cache, tag), variant_blocks[b].which, &decomp);
		address_text(ark, a, sizeof(a)), address_text(decomp, d, sizeof(d));
		row(_f_variant, cache, tag, variant_blocks[b].name, a, d, ark != decomp ? "block" : "", result == H2D_TRAPPED);
	}
	/* perception (0x4C): which entry - this port's h2_ai_perception's choice
	(transcribed: the second with a target, the third at combat status 4 or
	more, the fourth at 1 or less, each if there are that many) against
	0x1e51a0's, for an actor in a vehicle or not, with a target or not */
	ark = h2_ai_oracle_character(cache, tag, 0x4C, 0x34, NONE, NULL, NULL);
	{
		static struct { int vehicle, target; short status; char const *name; } const situations[] =
		{
			{ 0, 0, 2, "on foot, no target, status 2" }, { 0, 1, 5, "on foot, a target, status 5" },
			{ 1, 1, 5, "in a vehicle, a target, status 5" }, { 1, 0, 2, "in a vehicle, no target, status 2" },
			{ 0, 0, 4, "on foot, no target, status 4" }, { 0, 0, 1, "on foot, no target, status 1" },
		};
		long count = 0, k;
		unsigned long elements = ark;

		/* (the count of the block ark's element starts: the chain's char whose perception block, count at
		0x4C and elements at 0x50, it is) */
		for (k = 0; ark && k < h2_cache_tag_count(cache) && !count; k++)
		{
			struct h2_cache_tag c;

			if (h2_cache_tag_get(cache, k, &c) && c.group_tag == 'char' && c.address &&
				h2_cache_read32(cache, c.address + 0x50) == ark)
			{
				count = (long)h2_cache_read32(cache, c.address + 0x4C);
			}
		}
		for (b = 0; b < (short)NUMBEROF(situations); b++)
		{
			short ours = 0, theirs = NONE;

			if (count > 1 && situations[b].target)
				ours = 1;
			else if (count > 2 && situations[b].status >= 4)
				ours = 2;
			else if (count > 3 && situations[b].status <= 1)
				ours = 3;
			result = h2d_character_situation(handle_of(cache, tag), situations[b].vehicle, situations[b].status, &decomp);
			if (decomp && elements && decomp >= elements)
				theirs = (short)((decomp - elements) / 0x34);
			snprintf(a, sizeof(a), "entry %d of %ld", (int)ours, count);
			snprintf(d, sizeof(d), "entry %d", (int)theirs);
			row(_f_situation, cache, tag, situations[b].name, a, d, ours != theirs ? "perception-entry" : "", result == H2D_TRAPPED);
		}
	}
	/* grenades (0xDC): this port's first element; the decompilation's by type */
	ark = h2_ai_oracle_character(cache, tag, 0xDC, 0x3C, NONE, NULL, NULL);
	for (b = 0; b < 2; b++)
	{
		result = h2d_character_grenade(handle_of(cache, tag), b, &decomp);
		snprintf(key, sizeof(key), "grenade type %d", (int)b);
		address_text(ark, a, sizeof(a)), address_text(decomp, d, sizeof(d));
		row(_f_grenade, cache, tag, key, a, d, ark != decomp ? "grenade-entry" : "", result == H2D_TRAPPED);
	}
	/* the map's weapons */
	for (w = 0; w < weapon_count; w++)
	{
		unsigned long pattern = 0, fallback = 0, decomp_pattern = 0;
		int result_pattern;

		ark = h2_ai_oracle_character(cache, tag, 0, 0, weapons[w], &pattern, &fallback);
		result = h2d_character_weapon(handle_of(cache, tag), handle_of(cache, weapons[w]), &decomp);
		snprintf(key, sizeof(key), "%s", h2_cache_tag_name(cache, weapons[w]));
		address_text(ark, a, sizeof(a)), address_text(decomp, d, sizeof(d));
		row(_f_weapon, cache, tag, key, a, d, ark != decomp ? "weapon-entry" : "", result == H2D_TRAPPED);
		result_pattern = h2d_character_firing_pattern(handle_of(cache, tag), handle_of(cache, weapons[w]), &decomp_pattern);
		address_text(pattern ? pattern : fallback, a, sizeof(a)), address_text(decomp_pattern, d, sizeof(d));
		if (!pattern && fallback && pattern != decomp_pattern)
			strcat(a, " (another weapon's)");
		row(_f_pattern, cache, tag, key, a, d,
			pattern == decomp_pattern ? (!pattern && fallback ? (ark ? "ark-fallback-pattern-weapon-entry" : "ark-fallback-pattern") : "") :
			!pattern && decomp_pattern ? "decomp-entry-without-patterns" : "pattern-entry",
			result_pattern == H2D_TRAPPED);
	}
	tag_end(cache, tag, _f_block);
}

/* the scenario's squads and starting locations (h2_ai.c's layout: squads at
0x160, 0x74 each - character 0x36, grenade type 0x40, starting locations
0x48, 0x64 each - character 0x20, grenade type 0x2C; the character palette
at 0x178, 8 each): which (character, grenade type) pairs the level places,
and for each whether this port's grenade entry (its chain's first) is the one
0x1e53e0 keys by that type (raw types: 0 none, 1 human, 2 covenant, the
squad's enum; a starting location's 0 takes the squad's) */
static void oracle_grenade_census(struct h2_cache *cache)
{
	long scenario = h2_cache_scenario_tag(cache), squad_count = 0, palette_count = 0, s, l;
	unsigned long squads, palette;
	struct h2_cache_tag t;

	if (scenario == NONE || !h2_cache_tag_get(cache, scenario, &t) ||
		!h2_cache_block(cache, t.address + 0x160, 0x74, &squad_count, &squads) ||
		!h2_cache_block(cache, t.address + 0x178, 8, &palette_count, &palette))
	{
		return;
	}
	for (s = 0; s < squad_count; s++)
	{
		unsigned long squad = squads + 0x74 * s, locations;
		short squad_character = (short)h2_cache_read32(cache, squad + 0x36), squad_type = (short)h2_cache_read32(cache, squad + 0x40);
		long location_count = 0;

		if (!h2_cache_block(cache, squad + 0x48, 0x64, &location_count, &locations))
			location_count = 0;
		for (l = 0; l < (location_count ? location_count : 1); l++)
		{
			short character = squad_character, type = squad_type;
			long tag;
			unsigned long ark, decomp = 0;
			char key[160], a[48], d[48];
			int result;

			if (location_count)
			{
				short c = (short)h2_cache_read32(cache, locations + 0x64 * l + 0x20);
				short g = (short)h2_cache_read32(cache, locations + 0x64 * l + 0x2C);

				if (c >= 0)
					character = c;
				if (g > 0)
					type = g;
			}
			if (character < 0 || character >= palette_count || (tag = h2_cache_reference(cache, palette + 8 * character)) == NONE)
				continue;
			/* (M2, settled: the squad's and a starting location's grenade type
			is the H2EK's enum - 0 NONE, 1 Human grenade, 2 Covenant Plasma
			(the kit's scenario definition) - and 0x1e0850, the actor's placement
			(matched), gives the unit the location's type - 1, else the squad's
			- 1; NONE gives no grenades, the unit's current grenade stays NONE
			(0xc4410, matched) and 0x1e5380 keys no entry: no throws. M1 read 0
			as the unit's bipd type, which no Halo 2 code does) */
			ark = h2_ai_oracle_character(cache, tag, 0xDC, 0x3C, NONE, NULL, NULL);
			{
				short keyed = type > 0 ? (short)(type - 1) : NONE;

				result = keyed != NONE ? h2d_character_grenade(handle_of(cache, tag), keyed, &decomp) : H2D_NONE;
				snprintf(key, sizeof(key), "squad %ld location %ld grenade type %d", s, l, (int)keyed);
			}
			snprintf(a, sizeof(a), "%s type %d", ark ? "entry" : "none", ark ? (int)(short)h2_cache_read32(cache, ark + 4) : -1);
			snprintf(d, sizeof(d), "%s", type <= 0 ? "no grenades" : decomp ? "entry" : "none");
			{
				char const *differ = "";

				if (type > 0 && ark != decomp)
					differ = "squad-grenade-entry";
				else if (type <= 0 && ark)
					differ = "squad-without-grenades";
				row(_f_census, cache, tag, key, a, d, differ, result == H2D_TRAPPED);
			}
		}
	}
}

/* jmad (M2): every animation's codec blocks, this port's decoder against the
decompilation's channel decoders (h2_animation.c's h2_animation_oracle), one
key a channel sample of a node at a frame; the tag's row gives its counts */
void h2_animation_oracle(struct h2_cache *cache, long tag, long out[6], float *worst, char *first, long first_size);
static void oracle_animation(struct h2_cache *cache, long tag)
{
	long counts[6];
	float worst;
	char first[320], key[160], a[64];
	struct h2_cache_tag t;
	char group[5] = "?";

	h2_animation_oracle(cache, tag, counts, &worst, first, sizeof(first));
	if (!counts[0])
		return;
	h2o.compared += counts[2];
	h2o.differ += counts[3];
	h2o.same += counts[2] - counts[3];
	h2o.by_function[_f_animation][0] += counts[2] - counts[3];
	h2o.by_function[_f_animation][1] += counts[3];
	if (h2_cache_tag_get(cache, tag, &t))
		group_text(t.group_tag, group);
	snprintf(key, sizeof(key), "%ld animations, %ld blocks, %ld samples (%ld blocks not read here, %ld channels without a decoder)",
		counts[0], counts[1], counts[2], counts[4], counts[5]);
	snprintf(a, sizeof(a), "largest difference %.6f", (double)worst);
	fprintf(h2o.out, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n", h2o.map, group, h2_cache_tag_name(cache, tag), h2o_functions[_f_animation],
		key, a, counts[3] ? first : "", counts[3] ? "channel-sample" : counts[4] ? "same (port cannot read some)" : "same");
	if (counts[4] && !counts[3])
		fprintf(h2o.out, "%s\t%s\t%s\t%s\t%s\t\t\tnote\n", h2o.map, group, h2_cache_tag_name(cache, tag), h2o_functions[_f_animation], first);
}

static void oracle_map(char const *directory, char const *name)
{
	char why[256];
	struct h2_cache *cache;
	struct h2_tag_window_stats stats;
	long count, i, weapon_count = 0;
	static long weapons[2048];
	unsigned long started = system_milliseconds();

	snprintf(h2o.map, sizeof(h2o.map), "%s", name);
	/* (opened as Halo 2 mode opens a level: by its folder's game path) */
	(void)directory;
	if (!(cache = h2_cache_open_own(h2_maps_directory_of(name), name, why, sizeof(why))))
	{
		fprintf(h2o.out, "%s\t\t\twindow\t\t\t\trefused: cannot open: %s\n", name, why);
		return;
	}
	if (!h2_tag_window_open(cache, &stats, why, sizeof(why)))
	{
		fprintf(h2o.out, "%s\t\t\twindow\t\t\t\trefused: %s\n", name, why);
		h2_cache_close(cache);
		return;
	}
	fprintf(h2o.out, "%s\t\t\twindow\t%ld of %ld index entries placed, %ld listed without data\t\t%lu KB %08lX-%08lX\topen (%lu ms)\n",
		name, stats.placed, stats.tags, stats.absent, stats.bytes >> 10, stats.lowest, stats.highest, stats.milliseconds);
	count = h2_cache_tag_count(cache);
	for (i = 0; i < count && weapon_count < (long)NUMBEROF(weapons); i++)
	{
		struct h2_cache_tag t;

		if (h2_cache_tag_get(cache, i, &t) && t.group_tag == 'weap' && t.address && h2_tag_window_tag_address(i))
			weapons[weapon_count++] = i;
	}
	for (i = 0; i < count; i++)
	{
		struct h2_cache_tag t;

		if (!h2_cache_tag_get(cache, i, &t) || !t.address || !h2_tag_window_tag_address(i))
			continue;
		if (t.group_tag != 'proj' && t.group_tag != 'jpt!' && t.group_tag != 'weap' && t.group_tag != 'char' &&
			t.group_tag != 'jmad')
			continue;
		/* (jmad: those whose name has HALO_H2_DECOMP_ORACLE_JMAD in it - default
		the Master Chief's graph -, "all" every one) */
		if (t.group_tag == 'jmad')
		{
			char const *want = getenv("HALO_H2_DECOMP_ORACLE_JMAD");

			if (!want || !want[0])
				want = "objects\\characters\\masterchief\\masterchief";
			if (strcmp(want, "all") && !strstr(h2_cache_tag_name(cache, i), want))
				continue;
		}
		if (seen(cache, &t))
			continue;
		switch (t.group_tag)
		{
		case 'proj': oracle_projectile(cache, i, &t); break;
		case 'jpt!': oracle_damage(cache, i, &t); break;
		case 'weap': oracle_barrel(cache, i, &t); break;
		case 'char': oracle_character(cache, i, weapons, weapon_count); break;
		case 'jmad': oracle_animation(cache, i); break;
		}
	}
	oracle_grenade_census(cache);
	h2_tag_window_close();
	h2_cache_close(cache);
	platform_log("h2d oracle: %s: done in %lu ms (%ld compared so far, %ld differ, %ld trapped)", name,
		system_milliseconds() - started, h2o.compared, h2o.differ, h2o.trapped);
}

static int map_name_compare(void const *a, void const *b)
{
	return strcmp((char const *)a, (char const *)b);
}

/* ---------- public code */

void h2d_oracle_update(
	void)
{
	static boolean done;
	static char names[MAXIMUM_MAPS][64];
	char const *path = getenv("HALO_H2_DECOMP_ORACLE"), *maps = getenv("HALO_H2_DECOMP_ORACLE_MAPS"),
		*only = getenv("HALO_H2_DECOMP_ORACLE_ONLY");
	char directory[1024];
	DIR *folder;
	struct dirent *entry;
	long name_count = 0, i;
	short f;
	unsigned long started;

	if (done)
		return;
	done = TRUE;
	if (!path || !path[0])
		return;
	if (maps && maps[0])
		snprintf(directory, sizeof(directory), "%s", maps);
	else if (!halo2_files_folder(directory, sizeof(directory)))
	{
		platform_log("h2d oracle: no Halo 2 maps folder");
		return;
	}
	if (directory[0] && directory[strlen(directory) - 1] != '/')
		strncat(directory, "/", sizeof(directory) - strlen(directory) - 1);
	if (!(h2o.out = fopen(path, "w")))
	{
		platform_log("h2d oracle: %s cannot be written", path);
		return;
	}
	if ((folder = opendir(directory)) != NULL)
	{
		while ((entry = readdir(folder)) != NULL && name_count < MAXIMUM_MAPS)
		{
			size_t length = strlen(entry->d_name);

			if (length > 4 && length < sizeof(names[0]) && !strcasecmp(entry->d_name + length - 4, ".map"))
			{
				snprintf(names[name_count], sizeof(names[0]), "%.*s", (int)(length - 4), entry->d_name);
				if (!only || !only[0] || strstr(only, names[name_count]))
					name_count++;
			}
		}
		closedir(folder);
	}
	qsort(names, (size_t)name_count, sizeof(names[0]), map_name_compare);
	started = system_milliseconds();
	fprintf(h2o.out, "map\tgroup\ttag\tfunction\tkey\tark\tdecomp\tresult\n");
	platform_log("h2d oracle: %ld maps in %s", name_count, directory);
	for (i = 0; i < name_count; i++)
		oracle_map(directory, names[i]);
	for (f = 0; f < NUMBER_OF_ORACLE_FUNCTIONS; f++)
	{
		fprintf(h2o.out, "#summary\t\t\t%s\t\t%ld same\t%ld differ\t%ld trapped\n", h2o_functions[f], h2o.by_function[f][0],
			h2o.by_function[f][1], h2o.by_function[f][2]);
	}
	fclose(h2o.out);
	platform_log("h2d oracle: %ld maps, %ld compared: %ld same, %ld differ, %ld trapped, in %lu ms; %s", name_count, h2o.compared,
		h2o.same, h2o.differ, h2o.trapped, system_milliseconds() - started, path);
	if (!getenv("HALO_H2_DECOMP_ORACLE_STAY"))
		exit(0);
}

#else

void h2d_oracle_update(
	void)
{
}

#endif
