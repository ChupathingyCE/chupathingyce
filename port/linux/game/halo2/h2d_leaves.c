/*
H2D_LEAVES.C

port: Halo 2 mode's rules that call the decompilation's own leaf functions
(libh2d, h2d_api.h) in place of this port's copies of them, where the
decompilation's oracle (h2d_oracle.c) found the copy wrong and the real game
settled it (the M1 proof, kept with the lane's notes). Each is opt-in while it
is proved: HALO_H2_DECOMP_LEAVES=1. Built only with libh2d (HALO_H2_DECOMP).

As a Halo 2 level loads (halo2_mode.c) its MCC map goes into the tag window
(h2_tag_window.c), which stays open while it is played (00a_introduction's,
01a_tutorial's and mainmenu's globals, below the lowest address this system
maps, relocated alone: M2); a map the window refuses plays with this port's
own rules.

The rules:
- h2_ai.c h2_ai_perception: which of a character's perception entries an actor
  sees with (character_tag_accessors.cpp 0x1e51a0). The H2EK names the entries
  infantry, vehicle, infantry fight, infantry idle; 0x1e51a0 takes the second
  when the actor's +0x26C is set, which ai.cpp 0x1c89b0 compares with a
  player's vehicle: the actor's vehicle. This port took it when the actor had
  a target.
- h2_animation.c codec_decode (M2): every Halo 2 graph's animation channels
  as the decompilation's channel decoders (0x28c470..0x28d840, 0x2c4d60..)
  decode them, over this port's decode. The oracle compared all 115.8 million
  channel samples of every graph of the 43 MCC maps: they differ in 201, where
  this port blended two rotation keys along the shorter arc and Halo 2's
  decoders do not (three cinematic graphs' spinning parts). Read as the graphs
  are made, before the window opens: the decoders need no tags.
*/

#define HALO_LINUX_PLATFORM_LAYER 1

#include "cseries.h"

#if defined(HALO_H2_DECOMP)

#include "h2_cache.h"
#include "h2_tag_window.h"
#include "h2d_api.h"
#include "h2d_leaves.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#undef malloc
#undef free
#include "h2_heap.h" /* (64-bit: the C heap in the Xbox address space) */

void platform_log(char const *format, ...);
char const *h2_maps_directory_of(char const *name);
boolean h2_level_is_halo2_map(char const *directory, char const *name);

enum
{
	H2DL_MAXIMUM_CHARACTERS = 256,
	H2DL_PERCEPTION_SIZE = 0x34,
};

static struct
{
	boolean on;
	/* the level's characters: their handles and names' last parts */
	long character_count;
	struct
	{
		long handle;
		char name[64];
	} characters[H2DL_MAXIMUM_CHARACTERS];
	/* counts: the rule's answers that differ from this port's own */
	long perception_calls, perception_differ;
} h2dl;

static char const *last_part(char const *name)
{
	char const *slash = strrchr(name, '\\');

	return slash ? slash + 1 : name;
}

boolean h2d_leaves_active(
	void)
{
	return h2dl.on && h2_tag_window_is_open();
}

void h2d_leaves_level_unloaded(
	void)
{
	if (h2dl.perception_calls)
	{
		platform_log("h2d leaves: perception: %ld entries chosen by 0x1e51a0, %ld of them not this port's own choice",
			h2dl.perception_calls, h2dl.perception_differ);
	}
	/* (M2: the animation channel decoders, h2_animation.c - the level's
	graphs, made as it loaded) */
	{
		void h2_animation_decomp_report(unsigned long *samples, unsigned long *changed);
		unsigned long samples = 0, changed = 0;

		h2_animation_decomp_report(&samples, &changed);
		if (samples)
			platform_log("h2d leaves: animations: %lu channel samples decoded by 0x28c470..0x28d840 so far, %lu of them not this port's own",
				samples, changed);
	}
	h2dl.on = FALSE;
	h2dl.character_count = 0;
	h2dl.perception_calls = h2dl.perception_differ = 0;
	h2_tag_window_close();
}

void h2d_leaves_map_loaded(
	char const *map_name)
{
	char const *switch_value = getenv("HALO_H2_DECOMP_LEAVES");
	char const *directory;
	struct h2_cache *cache;
	char why[256];
	long count, i;

	h2d_leaves_level_unloaded();
	if (!switch_value || strcmp(switch_value, "1") || !map_name || !map_name[0])
		return;
	directory = h2_maps_directory_of(map_name);
	if (!directory || !h2_level_is_halo2_map(directory, map_name))
		return;
	if (!(cache = h2_cache_open(directory, map_name, why, sizeof(why))))
	{
		platform_log("h2d leaves: %s cannot be read (%s): this port's own rules", map_name, why);
		return;
	}
	if (h2_tag_window_open(cache, NULL, why, sizeof(why)))
	{
		count = h2_cache_tag_count(cache);
		for (i = 0; i < count && h2dl.character_count < H2DL_MAXIMUM_CHARACTERS; i++)
		{
			struct h2_cache_tag t;

			if (h2_cache_tag_get(cache, i, &t) && t.group_tag == 'char' && h2_tag_window_tag_address(i))
			{
				h2dl.characters[h2dl.character_count].handle = (long)t.handle;
				snprintf(h2dl.characters[h2dl.character_count].name, sizeof(h2dl.characters[0].name), "%s",
					last_part(h2_cache_tag_name(cache, i)));
				h2dl.character_count++;
			}
		}
		h2dl.on = TRUE;
		platform_log("h2d leaves: %s: the decompilation's rules on (%ld characters)", map_name, h2dl.character_count);
	}
	else
	{
		platform_log("h2d leaves: %s: no tag window (%s): this port's own rules", map_name, why);
	}
	h2_cache_close(cache);
}

long h2d_leaves_character(
	char const *actor_tag_name)
{
	char const *name = actor_tag_name ? last_part(actor_tag_name) : "";
	long i;

	for (i = 0; name[0] && i < h2dl.character_count; i++)
	{
		if (!strcasecmp(h2dl.characters[i].name, name))
			return h2dl.characters[i].handle;
	}
	return NONE;
}

short h2d_leaves_perception_entry(
	long character,
	boolean in_vehicle,
	short combat_status,
	short count,
	short ours)
{
	unsigned long entry = 0, first = 0;
	short index;

	if (!h2d_leaves_active() || character == NONE ||
		h2d_character_situation(character, in_vehicle, combat_status, &entry) != H2D_OK ||
		h2d_character_situation(character, FALSE, 2, &first) != H2D_OK || entry < first ||
		(entry - first) % H2DL_PERCEPTION_SIZE)
	{
		return ours;
	}
	index = (short)((entry - first) / H2DL_PERCEPTION_SIZE);
	if (index >= count)
		return ours;
	h2dl.perception_calls++;
	if (index != ours)
		h2dl.perception_differ++;
	return index;
}

#endif
