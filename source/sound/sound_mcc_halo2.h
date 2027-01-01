/*
SOUND_MCC_HALO2.H

MCC's Halo 2 sounds read as MCC keeps them (docs/halo2-engine.md, "Sound";
the native-reader rule): a snd! tag of 0x1C bytes whose indices name its
file's sound gestalt (ugh!, 15 blocks), in the window at their own
addresses (port/common/halo2/mcc), and the chunks in sounds_neutral.dat
beside the map. A permutation decodes straight to 16-bit PCM at its own
rate and channels (Opus, WMA or Xbox ADPCM, port/linux/game/halo2/
h2_sound_codec.c) for the mixer's PCM streams: nothing is converted to
another codec.

The layouts are ours, as our Halo 2 mode found them
(port/linux/game/halo2/h2_gestalt.h): Kirk's decomp is the Xbox's and has
no MCC records.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SOUND_MCC_HALO2_H
#define __SOUND_MCC_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	/* the languages' chunk lists; 0 is the neutral one, in
	sounds_neutral.dat, which every effect has */
	SOUND_MCC_HALO2_LANGUAGE_NEUTRAL = 0,
	SOUND_MCC_HALO2_MAXIMUM_CHUNKS = 256,
};

/* ---------- structures */

/* a sound, as the mixer needs it */
struct sound_mcc_halo2_sound
{
	long kind; /* H2_SOUND_CODEC_KIND_... (0: none this port plays) */
	long channels;
	long rate;
	long first_range;
	long range_count;
	long maximum_play_ms;
};

struct sound_mcc_halo2_range
{
	long first_permutation;
	long permutation_count;
};

/* a permutation's PCM, interleaved, frames * channels samples */
struct sound_mcc_halo2_pcm
{
	long channels;
	long rate;
	unsigned long frames;
	/* the frames the tag says (its decoded bytes) */
	unsigned long expected_frames;
	short *samples;
};

/* what sound_mcc_halo2_check found */
enum { SOUND_MCC_HALO2_CHECK_KINDS = 8 };
struct sound_mcc_halo2_check
{
	long sounds, unread, unplayable, permutations, failed, exact;
	long kinds[SOUND_MCC_HALO2_CHECK_KINDS]; /* sounds by H2_SOUND_CODEC_KIND_ */
	long kinds_failed[SOUND_MCC_HALO2_CHECK_KINDS]; /* permutations not decoded, by kind */
	/* the failures by cause: 0 not read, 1 no decode started, 2.. the
	decoder's status + 2 */
	long statuses[SOUND_MCC_HALO2_CHECK_KINDS];
	unsigned long long frames, samples;
	double sum_of_squares;
};

/* ---------- prototypes/SOUND_MCC_HALO2.C */

/* whether the loaded map is MCC's */
boolean sound_mcc_halo2_active(void);

/* the map's dat files: beside the map path (d:\...); NULL closes them */
void sound_mcc_halo2_set_map(char const *map_path);

boolean sound_mcc_halo2_sound(long definition_index, struct sound_mcc_halo2_sound *sound);
boolean sound_mcc_halo2_range(long definition_index, long range_index, struct sound_mcc_halo2_range *range);

/* a permutation (of the range's) decoded; its samples are the caller's to
free (free); FALSE if it can't be read or decoded */
boolean sound_mcc_halo2_permutation_decode(long definition_index, long permutation_index,
	struct sound_mcc_halo2_pcm *pcm);

/* (the headless run's check) every sound tag's every permutation decoded:
the frames it gives against the frames its tag says */
void sound_mcc_halo2_check(struct sound_mcc_halo2_check *check);

#endif

#endif
