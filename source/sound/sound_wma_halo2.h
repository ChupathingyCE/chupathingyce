/*
SOUND_WMA_HALO2.H

Halo 2's WMA sounds on the Xbox's maps, decoded to PCM for the mixer
(sound_wma_halo2.c).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SOUND_WMA_HALO2_H
#define __SOUND_WMA_HALO2_H

#ifdef HALO_HALO2

#include "sound/sound_mcc_halo2.h"

/* ---------- structures */

/* (the headless run's check) every WMA permutation decoded: its frames
against its ASF header's and its tag's */
struct sound_wma_halo2_check
{
	long sounds, other_format, permutations, unread, other_rate, failed, decoded;
	long header_exact;
	/* the sounds whose tag's duration is K's of their largest permutation's
	byte count (the ASF file's size taken as samples, to a millisecond), and
	the durations against the longest permutations decoded */
	long duration_from_bytes;
	double duration_milliseconds, decoded_milliseconds;
	unsigned long long frames, samples;
	double sum_of_squares;
};

struct sound_definition_halo2;
struct sound_permutation_halo2;

/* ---------- prototypes/SOUND_WMA_HALO2.C */

/* a WMA permutation's channels and rate, from its ASF header */
boolean sound_wma_halo2_format(long definition_index, long range_index, long permutation_index, long *channels, long *rate);
/* the frames the tag says a WMA permutation has (K's: its byte count, the
ASF file's size, not its decoded length) */
unsigned long sound_wma_halo2_tag_frames(struct sound_definition_halo2 const *definition,
	struct sound_permutation_halo2 const *permutation);
/* the permutation decoded (the PCM record MCC's sounds use); its samples
are the caller's to free; FALSE if it can't be read or decoded */
boolean sound_wma_halo2_permutation_decode(long definition_index, long range_index, long permutation_index,
	struct sound_mcc_halo2_pcm *pcm);
void sound_wma_halo2_check(struct sound_wma_halo2_check *check);

#endif

#endif
