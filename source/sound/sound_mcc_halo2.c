/*
SOUND_MCC_HALO2.C

MCC's Halo 2 sounds read as MCC keeps them (sound_mcc_halo2.h).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include "cache/cache_files_halo2.h"
#include "sound/sound_mcc_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/mcc/halo2_mcc.h"
#include "h2_sound_codec.h" /* port: port/linux/game/halo2, our decoders */

#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* (ours: port/linux/game/halo2/h2_gestalt.h) MCC's snd!, its gestalt's
	blocks and their records */
	SOUND_MCC_HALO2_SOUND_BYTES = 0x1C,
	SOUND_MCC_HALO2_GESTALT_BLOCKS = 15,
	SOUND_MCC_HALO2_CODEC_BLOCK = 0, /* 3 bytes: sample rate, encoding, compression */
	SOUND_MCC_HALO2_RANGE_BLOCK = 5, /* 12 bytes */
	SOUND_MCC_HALO2_PERMUTATION_BLOCK = 6, /* 16 bytes */
	SOUND_MCC_HALO2_LANGUAGE_BLOCK = 12, /* 8 bytes: each language's chunk list */
	SOUND_MCC_HALO2_CODEC_BYTES = 3,
	SOUND_MCC_HALO2_RANGE_BYTES = 12,
	SOUND_MCC_HALO2_PERMUTATION_BYTES = 16,
	SOUND_MCC_HALO2_LANGUAGE_RECORD_BYTES = 8,
	SOUND_MCC_HALO2_LANGUAGES = 9,
	SOUND_MCC_HALO2_CHUNK_BYTES = 16,
	SOUND_MCC_HALO2_CHUNK_SIZE_MASK = 0x1FFFFFFF,
	/* a codec's compression */
	_sound_mcc_halo2_compression_xbox_adpcm = 1,
	_sound_mcc_halo2_compression_wma = 4,
	_sound_mcc_halo2_compression_opus = 5,
	SOUND_MCC_HALO2_OPUS_RATE = 48000,
	SOUND_MCC_HALO2_FILES = 2, /* the map's, shared.map's */
	SOUND_MCC_HALO2_PATH_SIZE = 256,
	/* (ours, as our Halo 2 mode found: a permutation's chunks lie in one of
	the dats, not named by the gestalt: the first whose bounds hold them and
	whose bytes decode; MCC's remastered sounds, the tags under
	sound_remastered\, in sounds_remastered.dat alone) */
	SOUND_MCC_HALO2_DATS = 7,
	SOUND_MCC_HALO2_CLASSIC_DATS = 6,
	SOUND_MCC_HALO2_REMASTERED_DAT = 6,
};

static char const *const sound_mcc_halo2_dat_names[SOUND_MCC_HALO2_DATS] =
{
	"sounds_neutral.dat", "sounds_en.dat", "sounds_sp.dat", "sounds_de.dat", "sounds_fr.dat", "sounds_it.dat",
	"sounds_remastered.dat"
};

#define SOUND_MCC_HALO2_GESTALT_GROUP_TAG 0x75676821UL /* 'ugh!' */
#define SOUND_MCC_HALO2_GROUP_TAG 0x736E6421UL /* 'snd!' */

/* ---------- globals */

static struct
{
	char map_path[SOUND_MCC_HALO2_PATH_SIZE];
	FILE *dats[SOUND_MCC_HALO2_DATS];
	unsigned long dat_sizes[SOUND_MCC_HALO2_DATS];
	boolean dats_opened;
	boolean gestalts_found;
	/* each file's gestalt: its window address (0: none) */
	unsigned long gestalts[SOUND_MCC_HALO2_FILES];
	void *work_allocation;
	void *work;
} sound_mcc_halo2_globals;

/* the last decode's status (the check's) */
static long sound_mcc_halo2_last_status = -1;

/* ---------- private code */

static unsigned long sound_mcc_halo2_le32(
	unsigned char const *p)
{
	return (unsigned long)p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24;
}

static short sound_mcc_halo2_le16(
	unsigned char const *p)
{
	return (short)((unsigned)p[0] | (unsigned)p[1] << 8);
}

/* [address, address + size) of a file's tags in the window, or NULL */
static unsigned char const *sound_mcc_halo2_at(
	unsigned long address,
	unsigned long size)
{
	if (!address || !halo2_mcc_contains(address, size))
		return NULL;
	return (unsigned char const *)xbox_pointer(address);
}

/* the file (0 the map, 1 shared.map) whose tags hold the address */
static long sound_mcc_halo2_file(
	unsigned long address)
{
	struct halo2_mcc_placement placement;
	long file;

	halo2_mcc_placement(&placement);
	for (file = 0; file < SOUND_MCC_HALO2_FILES; file++)
	{
		if (address >= placement.first[file] && address < placement.end[file])
			return file;
	}
	return NONE;
}

/* each file's ugh! (a tag uses its own file's gestalt) */
static void sound_mcc_halo2_find_gestalts(
	void)
{
	long absolute_index = 0;
	long tag_index;

	if (sound_mcc_halo2_globals.gestalts_found)
		return;
	sound_mcc_halo2_globals.gestalts_found = TRUE;
	while ((tag_index = cache_files_halo2_tag_iterator_next(&absolute_index, SOUND_MCC_HALO2_GESTALT_GROUP_TAG)) != NONE)
	{
		void *data = cache_files_halo2_tag_get(SOUND_MCC_HALO2_GESTALT_GROUP_TAG, tag_index);
		unsigned long address = data ? xbox_address(data) : 0;
		long file = address ? sound_mcc_halo2_file(address) : NONE;

		if (file != NONE && !sound_mcc_halo2_globals.gestalts[file])
			sound_mcc_halo2_globals.gestalts[file] = address;
	}
}

/* element index of a gestalt block, bytes of it */
static unsigned char const *sound_mcc_halo2_element(
	unsigned long gestalt,
	long block,
	long index,
	unsigned long bytes)
{
	unsigned char const *header = sound_mcc_halo2_at(gestalt, 8 * SOUND_MCC_HALO2_GESTALT_BLOCKS);
	unsigned long count, address;

	if (!header || index < 0)
		return NULL;
	count = sound_mcc_halo2_le32(header + 8 * block);
	address = sound_mcc_halo2_le32(header + 8 * block + 4);
	if ((unsigned long)index >= count)
		return NULL;
	return sound_mcc_halo2_at(address + (unsigned long)index * bytes, bytes);
}

/* a sound tag's root and its file's gestalt */
static unsigned char const *sound_mcc_halo2_tag(
	long definition_index,
	unsigned long *gestalt)
{
	unsigned char *data;
	unsigned long address;
	long file;

	if (!sound_mcc_halo2_active() || definition_index == NONE)
		return NULL;
	data = (unsigned char *)cache_files_halo2_tag_get(SOUND_MCC_HALO2_GROUP_TAG, definition_index);
	address = data ? xbox_address(data) : 0;
	if (!sound_mcc_halo2_at(address, SOUND_MCC_HALO2_SOUND_BYTES))
		return NULL;
	sound_mcc_halo2_find_gestalts();
	file = sound_mcc_halo2_file(address);
	*gestalt = file != NONE ? sound_mcc_halo2_globals.gestalts[file] : 0;
	return *gestalt ? data : NULL;
}

/* the dats beside the map, opened once */
static void sound_mcc_halo2_open_dats(
	void)
{
	char const *slash;
	long dat;

	if (sound_mcc_halo2_globals.dats_opened || !sound_mcc_halo2_globals.map_path[0])
		return;
	sound_mcc_halo2_globals.dats_opened = TRUE;
	slash = strrchr(sound_mcc_halo2_globals.map_path, '\\');
	if (!slash)
		slash = strrchr(sound_mcc_halo2_globals.map_path, '/');
	for (dat = 0; dat < SOUND_MCC_HALO2_DATS; dat++)
	{
		char path[SOUND_MCC_HALO2_PATH_SIZE];
		FILE *file;

		snprintf(path, sizeof(path), "%.*s%s", slash ? (int)(slash + 1 - sound_mcc_halo2_globals.map_path) : 0,
			sound_mcc_halo2_globals.map_path, sound_mcc_halo2_dat_names[dat]);
		file = fopen(path, "rb");
		if (file && !fseek(file, 0, SEEK_END))
		{
			long size = ftell(file);

			sound_mcc_halo2_globals.dat_sizes[dat] = size > 0 ? (unsigned long)size : 0;
		}
		sound_mcc_halo2_globals.dats[dat] = file;
	}
}

/* (ours) a dat's bytes (h2_sound_codec_read_proc; the context is the dat) */
static int sound_mcc_halo2_read(
	void *context,
	uint32_t offset,
	uint32_t size,
	void *buffer)
{
	FILE *file = (FILE *)context;

	if (!file || fseek(file, (long)offset, SEEK_SET))
		return 0;
	return fread(buffer, 1, size, file) == size;
}

struct sound_mcc_halo2_fill
{
	struct sound_mcc_halo2_pcm *pcm;
	unsigned long capacity;
};

static void sound_mcc_halo2_give(
	void *context,
	int left,
	int right)
{
	struct sound_mcc_halo2_fill *fill = (struct sound_mcc_halo2_fill *)context;
	struct sound_mcc_halo2_pcm *pcm = fill->pcm;

	if (pcm->frames >= fill->capacity)
		return;
	pcm->samples[pcm->frames * pcm->channels] = (short)left;
	if (pcm->channels == 2)
		pcm->samples[pcm->frames * 2 + 1] = (short)right;
	pcm->frames++;
}

/* ---------- public code */

boolean sound_mcc_halo2_active(
	void)
{
	return cache_files_halo2_loaded() && halo2_mcc_loaded();
}

void sound_mcc_halo2_set_map(
	char const *map_path)
{
	long dat;

	for (dat = 0; dat < SOUND_MCC_HALO2_DATS; dat++)
	{
		if (sound_mcc_halo2_globals.dats[dat])
			fclose(sound_mcc_halo2_globals.dats[dat]);
		sound_mcc_halo2_globals.dats[dat] = NULL;
		sound_mcc_halo2_globals.dat_sizes[dat] = 0;
	}
	sound_mcc_halo2_globals.dats_opened = FALSE;
	sound_mcc_halo2_globals.gestalts_found = FALSE;
	memset(sound_mcc_halo2_globals.gestalts, 0, sizeof(sound_mcc_halo2_globals.gestalts));
	sound_mcc_halo2_globals.map_path[0] = 0;
	if (map_path)
		snprintf(sound_mcc_halo2_globals.map_path, sizeof(sound_mcc_halo2_globals.map_path), "%s", map_path);
	else if (sound_mcc_halo2_globals.work_allocation)
	{
		free(sound_mcc_halo2_globals.work_allocation);
		sound_mcc_halo2_globals.work_allocation = NULL;
		sound_mcc_halo2_globals.work = NULL;
	}
}

boolean sound_mcc_halo2_sound(
	long definition_index,
	struct sound_mcc_halo2_sound *sound)
{
	unsigned long gestalt;
	unsigned char const *p = sound_mcc_halo2_tag(definition_index, &gestalt);
	unsigned char const *codec;

	memset(sound, 0, sizeof(*sound));
	if (!p)
		return FALSE;
	/* (ours: the codec byte indexes its file's codecs: rate 0 22.05 kHz, 1
	44.1, 2 32, 3 48; encoding 0 mono, 1 stereo) */
	codec = sound_mcc_halo2_element(gestalt, SOUND_MCC_HALO2_CODEC_BLOCK, p[3], SOUND_MCC_HALO2_CODEC_BYTES);
	sound->first_range = sound_mcc_halo2_le16(p + 8);
	sound->range_count = (signed char)p[10];
	sound->maximum_play_ms = (long)sound_mcc_halo2_le32(p + 16);
	if (codec && codec[1] <= 1)
	{
		static long const rates[] = { 22050, 44100, 32000, 48000 };

		sound->channels = codec[1] + 1;
		sound->rate = codec[0] < NUMBEROF(rates) ? rates[codec[0]] : 0;
		if (codec[2] == _sound_mcc_halo2_compression_opus)
		{
			sound->kind = H2_SOUND_CODEC_KIND_OPUS;
			sound->rate = SOUND_MCC_HALO2_OPUS_RATE;
		}
		else if (codec[2] == _sound_mcc_halo2_compression_xbox_adpcm && sound->rate)
			sound->kind = H2_SOUND_CODEC_KIND_XBOX_ADPCM;
		else if (codec[2] == _sound_mcc_halo2_compression_wma)
		{
			/* (MCC's menu music: WMA version 2, stereo 44.1 kHz) */
			sound->kind = H2_SOUND_CODEC_KIND_WMA;
			sound->channels = 2;
			sound->rate = 44100;
		}
	}
	return TRUE;
}

boolean sound_mcc_halo2_range(
	long definition_index,
	long range_index,
	struct sound_mcc_halo2_range *range)
{
	struct sound_mcc_halo2_sound sound;
	unsigned long gestalt;
	unsigned char const *p;

	memset(range, 0, sizeof(*range));
	if (!sound_mcc_halo2_sound(definition_index, &sound) || range_index < 0 || range_index >= sound.range_count ||
		!sound_mcc_halo2_tag(definition_index, &gestalt))
		return FALSE;
	p = sound_mcc_halo2_element(gestalt, SOUND_MCC_HALO2_RANGE_BLOCK, sound.first_range + range_index, SOUND_MCC_HALO2_RANGE_BYTES);
	if (!p)
		return FALSE;
	range->first_permutation = sound_mcc_halo2_le16(p + 8);
	range->permutation_count = sound_mcc_halo2_le16(p + 10);
	return range->permutation_count > 0;
}

boolean sound_mcc_halo2_permutation_decode(
	long definition_index,
	long permutation_index,
	struct sound_mcc_halo2_pcm *pcm)
{
	struct sound_mcc_halo2_sound sound;
	struct h2_sound_codec_chunk chunks[SOUND_MCC_HALO2_MAXIMUM_CHUNKS];
	struct h2_sound_codec_stream stream;
	struct sound_mcc_halo2_fill fill;
	unsigned long gestalt;
	unsigned char const *permutation, *record, *languages;
	unsigned long decoded_bytes, chunk_list;
	long first_chunk, chunk_count, i;
	uint32_t count;
	enum h2_sound_codec_status status;
	boolean remastered;

	memset(pcm, 0, sizeof(*pcm));
	if (!sound_mcc_halo2_sound(definition_index, &sound) || !sound.kind || !sound_mcc_halo2_tag(definition_index, &gestalt))
		return FALSE;
	permutation = sound_mcc_halo2_element(gestalt, SOUND_MCC_HALO2_PERMUTATION_BLOCK, permutation_index,
		SOUND_MCC_HALO2_PERMUTATION_BYTES);
	/* (its per-language records, 9 of 8 bytes: decoded bytes, first chunk,
	chunk count) */
	record = permutation ? sound_mcc_halo2_at(sound_mcc_halo2_le32(permutation + 12) +
		SOUND_MCC_HALO2_LANGUAGE_NEUTRAL * SOUND_MCC_HALO2_LANGUAGE_RECORD_BYTES, SOUND_MCC_HALO2_LANGUAGE_RECORD_BYTES) : NULL;
	languages = sound_mcc_halo2_element(gestalt, SOUND_MCC_HALO2_LANGUAGE_BLOCK, SOUND_MCC_HALO2_LANGUAGE_NEUTRAL,
		SOUND_MCC_HALO2_LANGUAGE_RECORD_BYTES);
	if (!record || !languages)
		return FALSE;
	decoded_bytes = sound_mcc_halo2_le32(record);
	first_chunk = sound_mcc_halo2_le16(record + 4);
	chunk_count = sound_mcc_halo2_le16(record + 6);
	chunk_list = sound_mcc_halo2_le32(languages + 4);
	if (first_chunk < 0 || chunk_count <= 0 || chunk_count > SOUND_MCC_HALO2_MAXIMUM_CHUNKS ||
		(unsigned long)(first_chunk + chunk_count) > sound_mcc_halo2_le32(languages))
		return FALSE;
	for (i = 0; i < chunk_count; i++)
	{
		unsigned char const *chunk = sound_mcc_halo2_at(chunk_list + (unsigned long)(first_chunk + i) * SOUND_MCC_HALO2_CHUNK_BYTES,
			SOUND_MCC_HALO2_CHUNK_BYTES);

		if (!chunk)
			return FALSE;
		chunks[i].offset = (uint32_t)sound_mcc_halo2_le32(chunk);
		chunks[i].bytes = (uint32_t)(sound_mcc_halo2_le32(chunk + 4) & SOUND_MCC_HALO2_CHUNK_SIZE_MASK);
	}
	if (!sound_mcc_halo2_globals.work)
	{
		sound_mcc_halo2_globals.work_allocation = malloc(H2_SOUND_CODEC_WORK_BYTES + 16);
		if (!sound_mcc_halo2_globals.work_allocation)
			return FALSE;
		sound_mcc_halo2_globals.work = (void *)(((__UINTPTR_TYPE__)sound_mcc_halo2_globals.work_allocation + 15) & ~(__UINTPTR_TYPE__)15);
	}
	memset(&stream, 0, sizeof(stream));
	stream.kind = (int)sound.kind;
	stream.channels = (int)sound.channels;
	stream.rate = sound.rate;
	/* (its decoded bytes: 16-bit samples of every channel) */
	stream.frames = (uint32_t)(decoded_bytes / (2 * (unsigned long)sound.channels));
	stream.chunk_count = (uint32_t)chunk_count;
	stream.chunks = chunks;
	pcm->channels = sound.channels;
	pcm->rate = sound.rate;
	pcm->expected_frames = stream.frames;
	if (!stream.frames)
		return FALSE;
	pcm->samples = (short *)malloc((size_t)stream.frames * (size_t)sound.channels * sizeof(short));
	if (!pcm->samples)
		return FALSE;
	fill.pcm = pcm;
	fill.capacity = stream.frames;
	sound_mcc_halo2_open_dats();
	sound_mcc_halo2_last_status = -1;
	status = _h2_sound_codec_read_failed;
	{
		char const *name = cache_files_halo2_tag_name(definition_index);

		remastered = name && !strncmp(name, "sound_remastered\\", 17);
	}
	for (i = remastered ? SOUND_MCC_HALO2_REMASTERED_DAT : 0;
		i < (remastered ? SOUND_MCC_HALO2_DATS : SOUND_MCC_HALO2_CLASSIC_DATS) && status != _h2_sound_codec_ok; i++)
	{
		long k;
		boolean fits = sound_mcc_halo2_globals.dats[i] != NULL;

		for (k = 0; fits && k < chunk_count; k++)
		{
			fits = chunks[k].offset <= sound_mcc_halo2_globals.dat_sizes[i] &&
				chunks[k].bytes <= sound_mcc_halo2_globals.dat_sizes[i] - chunks[k].offset;
		}
		if (!fits)
			continue;
		pcm->frames = 0;
		status = h2_sound_codec_decode_frames(&stream, sound_mcc_halo2_read, sound_mcc_halo2_globals.dats[i],
			sound_mcc_halo2_globals.work, H2_SOUND_CODEC_WORK_BYTES, sound_mcc_halo2_give, &fill, &count);
	}
	sound_mcc_halo2_last_status = (long)status;
	if (status != _h2_sound_codec_ok || !pcm->frames)
	{
		free(pcm->samples);
		memset(pcm, 0, sizeof(*pcm));
		return FALSE;
	}
	return TRUE;
}

void sound_mcc_halo2_check(
	struct sound_mcc_halo2_check *check)
{
	long absolute_index = 0;
	long tag_index;

	memset(check, 0, sizeof(*check));
	while ((tag_index = cache_files_halo2_tag_iterator_next(&absolute_index, SOUND_MCC_HALO2_GROUP_TAG)) != NONE)
	{
		struct sound_mcc_halo2_sound sound;
		long range_index;

		if (!sound_mcc_halo2_sound(tag_index, &sound))
		{
			check->unread++;
			continue;
		}
		check->sounds++;
		if (sound.kind > 0 && sound.kind < SOUND_MCC_HALO2_CHECK_KINDS)
			check->kinds[sound.kind]++;
		if (!sound.kind)
		{
			check->unplayable++;
			continue;
		}
		for (range_index = 0; range_index < sound.range_count; range_index++)
		{
			struct sound_mcc_halo2_range range;
			long k;

			if (!sound_mcc_halo2_range(tag_index, range_index, &range))
				continue;
			for (k = 0; k < range.permutation_count; k++)
			{
				struct sound_mcc_halo2_pcm pcm;
				unsigned long i;

				check->permutations++;
				sound_mcc_halo2_last_status = -2;
				if (!sound_mcc_halo2_permutation_decode(tag_index, range.first_permutation + k, &pcm))
				{
					check->failed++;
					if (sound.kind < SOUND_MCC_HALO2_CHECK_KINDS)
						check->kinds_failed[sound.kind]++;
					if (sound_mcc_halo2_last_status + 2 >= 0 && sound_mcc_halo2_last_status + 2 < SOUND_MCC_HALO2_CHECK_KINDS)
						check->statuses[sound_mcc_halo2_last_status + 2]++;
					continue;
				}
				check->frames += pcm.frames;
				if (pcm.frames == pcm.expected_frames)
					check->exact++;
				for (i = 0; i < pcm.frames * (unsigned long)pcm.channels; i++)
					check->sum_of_squares += (double)pcm.samples[i] * pcm.samples[i];
				check->samples += pcm.frames * (unsigned long)pcm.channels;
				free(pcm.samples);
			}
		}
	}
}

#endif
