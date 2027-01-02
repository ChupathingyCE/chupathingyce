"""Halo 2's sound in the native engine (docs/halo2-engine.md, "Sound"):
the sound tag definitions (port/common/halo2/definitions/
sound_definitions_halo2.h), the page cache allocator
(source/cache/page_cache_halo2.c), the sound cache
(source/sound/sound_cache_halo2.c) and the sound tags' reads and decoding
(source/sound/sound_tags_halo2.c).

The harness compiles them with the window reader and the native file layer
alone, as the 64-bit builds compile them (tools/lp64_rewrite.py), with the
stand-ins of tools/test_halo2_definitions.py. With HALO_H2_XBOX_MAPS (the
Xbox's Halo 2 maps, version 8, with mainmenu.map, shared.map and
single_player_shared.map beside them), each of the twelve multiplayer maps
is loaded into the window and:
- the globals' sound element names the sound classes (54 of them), the
  sound mix and the sound globals ('ugh!');
- every block of the sound globals lies in tag memory, and every sound tag's
  pitch ranges, permutations and chunks are in range, each chunk's file
  there and its bytes inside it;
- every looping sound's tracks and details name sounds, and each structure's
  background sounds name looping sounds;
- every packed permutation (Xbox ADPCM) is read through the sound cache
  (3 MB, so it's emptied and filled again many times) and decoded: its
  chunks' sizes add up to its byte count, in whole blocks, and it decodes to
  the frames its byte count says; for at least three in four sounds the
  duration is the longest permutation's, within a millisecond (the rest
  were changed after their durations were set);
- the cache gives every chunk back at the unload (cache index NONE again).
On Lockout a few sounds' levels (RMS of permutation 0) are checked against
a decoder written here in Python from the same bytes, and against known
values.

The game's own run is test_native_run: the built game (HALO_BINARY, or
build/macos or build/linux) plays Lockout headless for four seconds with
HALO_H2_ENGINE_SOUND_WAV, the sound system (source/sound/sound_halo2.c)
over our mixer with SDL's dummy output, recorded by the mixer: the level's
background sound starts both its tracks, chunks go to the device and come
back, and the recording holds the ambience at its level with no gap.
test_native_run_mcc (with HALO_H2_MCC_MAPS) plays MCC's Lockout the same
way. Its sounds are read as MCC keeps them and decoded to PCM
(source/sound/sound_mcc_halo2.c). Before the ticks, every permutation of
every sound is decoded and its frames are checked against its tag's.
With S8_SHOWCASE_WAV (S8_SHOWCASE_MCC_WAV) set, the recording is copied there. Isolated HOME,
save and data folders; the maps are linked, never copied; no network.
Nothing is written to the map files; no map is fetched from anywhere."""
import math
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_halo2_definitions as definitions  # noqa: E402  (S3's harness: its stand-ins and rewrite)

ROOT = Path(__file__).resolve().parent.parent
MAPS = definitions.MAPS
CONTENT = ROOT / "port/common/content/game/content_audio.c"
CONTENT_HEADER = ROOT / "port/linux/game/content_audio.h"
SOUND = ROOT / "source/sound"

# (the window's stand-ins and the check macros: S3's harness up to its own checks)
PREFIX = definitions.HARNESS.split("/* which object type each group is")[0]

HARNESS = PREFIX.replace('#include "definitions_halo2.h"', '#include "definitions_halo2.h"\n'
                         '#include "cache/page_cache_halo2.h"\n#include "sound/sound_cache_halo2.h"\n'
                         '#include "sound/sound_tags_halo2.h"') + r"""
static long sounds, packed, wma, permutations, exact_durations, loops, backgrounds, classes;
static unsigned long long frames_total;
static long file_size[SOUND_HALO2_LOCATION_FILE_COUNT];
static char const *level_names[] = {
	"sound\\weapons\\battle_rifle\\battle_rifle_drop",
	"sound\\ambience\\lockout\\lockout\\front_speakers\\loop",
	"sound\\ambience\\lockout\\lockout\\rear_speakers\\loop",
	"sound\\weapons\\battle_rifle\\fire_burst",
};

static void file_sizes(char const *folder, char const *name)
{
	static char const *const names[SOUND_HALO2_LOCATION_FILE_COUNT] = { NULL, "mainmenu", "shared", "single_player_shared" };
	long k;

	for (k = 0; k < SOUND_HALO2_LOCATION_FILE_COUNT; k++)
	{
		char path[1024];
		FILE *file;

		snprintf(path, sizeof(path), "%s%s.map", folder, k ? names[k] : name);
		file = fopen(path, "rb");
		file_size[k] = -1;
		if (file)
		{
			fseek(file, 0, SEEK_END);
			file_size[k] = ftell(file);
			fclose(file);
		}
	}
}

static void check_sound_globals(void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct globals_sound_halo2 *element;
	struct sound_globals_halo2 *sound = sound_halo2_globals();
	long k;

	current_tag = "the globals' sound element";
	CHECK("the globals", globals != NULL);
	if (!globals)
		return;
	CHECK("one sound element", globals->sound_globals.count == 1);
	element = TAG_BLOCK_HALO2_GET(&globals->sound_globals, 0, struct globals_sound_halo2);
	CHECK("the element", element != NULL);
	if (!element)
		return;
	CHECK("sound classes", element->sound_classes_group_tag == SOUND_CLASSES_HALO2_GROUP_TAG &&
		cache_files_halo2_tag_is_group(element->sound_classes_tag_index, SOUND_CLASSES_HALO2_GROUP_TAG));
	CHECK("sound mix", element->sound_mix.group_tag == 'snmx' && cache_files_halo2_tag_is_group(element->sound_mix.index, 'snmx'));
	CHECK("sound globals", cache_files_halo2_tag_is_group(element->sound_globals_tag_index, SOUND_GLOBALS_HALO2_GROUP_TAG));
	for (k = 0; k < SOUND_HALO2_CLASS_COUNT; k++)
	{
		struct sound_class_halo2 *class = sound_halo2_class(k);

		CHECK("a class", class != NULL);
		if (class)
		{
			classes++;
			CHECK("a class's distances", class->minimum_distance >= 0.0f && class->maximum_distance >= class->minimum_distance);
		}
	}
	CHECK("no 55th class", sound_halo2_class(SOUND_HALO2_CLASS_COUNT) == NULL);
	current_tag = "the sound globals";
	CHECK("the sound globals", sound != NULL);
	if (!sound)
		return;
	BLOCK("playback bounds", &sound->playback_bounds, (long)sizeof(struct sound_playback_bounds_halo2));
	BLOCK("playback parameters", &sound->playback_parameters, (long)sizeof(struct sound_playback_parameters_halo2));
	BLOCK("names", &sound->names, 4);
	BLOCK("pitch bounds", &sound->pitch_bounds, (long)sizeof(struct sound_pitch_bounds_halo2));
	BLOCK("pitch ranges", &sound->pitch_ranges, (long)sizeof(struct sound_pitch_range_halo2));
	BLOCK("permutations", &sound->permutations, (long)sizeof(struct sound_permutation_halo2));
	BLOCK("platform playbacks", &sound->platform_playbacks, (long)sizeof(struct sound_platform_playback_halo2));
	BLOCK("used permutation bits", &sound->used_permutation_bits, 1);
	BLOCK("chunks", &sound->chunks, (long)sizeof(struct sound_chunk_halo2));
	BLOCK("rate limits", &sound->rate_limits, (long)sizeof(struct sound_rate_limit_halo2));
	BLOCK("sound animations", &sound->sound_animations, 1);
	for (k = 0; k < sound->playback_bounds.count; k++)
	{
		struct sound_playback_bounds_halo2 *bounds = TAG_BLOCK_HALO2_GET(&sound->playback_bounds, k, struct sound_playback_bounds_halo2);

		CHECK("playback distances", bounds && bounds->minimum_distance >= 0.0f && bounds->maximum_distance >= 0.0f);
	}
	for (k = 0; k < sound->rate_limits.count; k++)
	{
		struct sound_rate_limit_halo2 *limit = TAG_BLOCK_HALO2_GET(&sound->rate_limits, k, struct sound_rate_limit_halo2);

		CHECK("a rate limit", limit != NULL);
		if (limit)
		{
			BLOCK("its stages", &limit->stages, (long)sizeof(struct sound_rate_limit_stage_halo2));
			BLOCK("its counters", &limit->counters, 4);
		}
	}
	for (k = 0; k < sound->chunks.count; k++)
	{
		struct sound_chunk_halo2 *chunk = TAG_BLOCK_HALO2_GET(&sound->chunks, k, struct sound_chunk_halo2);

		CHECK("a chunk starts uncached", chunk && chunk->cache_index == NONE);
	}
}

static double rms_of(struct sound_halo2_samples const *samples)
{
	return samples->frames ? sqrt(samples->sum_of_squares / ((double)samples->frames * (double)samples->channels)) : 0.0;
}

static void check_sound(long tag_index)
{
	struct sound_definition_halo2 *definition = sound_halo2_definition(tag_index);
	struct sound_globals_halo2 *globals = sound_halo2_globals();
	unsigned long longest = 0;
	long r, p, c;

	current_tag = cache_files_halo2_tag_name(tag_index);
	sounds++;
	CHECK("its record", definition != NULL && tag_size(tag_index) >= (long)sizeof(*definition));
	if (!definition || !globals)
		return;
	CHECK("its class", definition->sound_class_index >= 0 && definition->sound_class_index < SOUND_HALO2_CLASS_COUNT);
	CHECK("its rate", sound_halo2_sample_rate(definition->sample_rate_index) > 0);
	CHECK("its type", definition->type < SOUND_HALO2_CHANNEL_TYPE_COUNT);
	CHECK("its bounds", definition->playback_bounds_index >= 0 && definition->playback_bounds_index < globals->playback_bounds.count);
	CHECK("its parameters", definition->playback_index == NONE ||
		(definition->playback_index >= 0 && definition->playback_index < globals->playback_parameters.count));
	CHECK("its rate limit", definition->rate_limit_index == NONE ||
		(definition->rate_limit_index >= 0 && definition->rate_limit_index < globals->rate_limits.count));
	CHECK("its ranges", definition->pitch_range_count > 0 &&
		definition->pitch_range_base + definition->pitch_range_count <= globals->pitch_ranges.count);
	if (definition->type == _sound_channel_type_halo2_wma)
		wma++;
	else if (definition->format == _sound_format_halo2_packed)
		packed++;
	for (r = 0; r < definition->pitch_range_count; r++)
	{
		struct sound_pitch_range_halo2 *range = sound_halo2_pitch_range(definition, r);

		CHECK("a range", range != NULL);
		if (!range)
			continue;
		CHECK("its bounds", range->bounds_index == NONE || (range->bounds_index >= 0 && range->bounds_index < globals->pitch_bounds.count));
		CHECK("its permutations", range->permutation_count > 0 &&
			range->first_permutation + range->permutation_count <= globals->permutations.count);
		for (p = 0; p < range->permutation_count; p++)
		{
			struct sound_permutation_halo2 *permutation = sound_halo2_permutation(range, p);
			unsigned long bytes = 0;

			CHECK("a permutation", permutation != NULL);
			if (!permutation)
				continue;
			permutations++;
			CHECK("its chunks", permutation->chunk_count > 0 &&
				permutation->first_chunk + permutation->chunk_count <= globals->chunks.count);
			for (c = 0; c < permutation->chunk_count; c++)
			{
				struct sound_chunk_halo2 *chunk = sound_halo2_chunk(permutation, c);
				long file;
				unsigned long offset;

				if (!chunk)
					continue;
				file = (long)(chunk->file_offset >> SOUND_HALO2_LOCATION_FILE_SHIFT);
				offset = chunk->file_offset & SOUND_HALO2_LOCATION_OFFSET_MASK;
				CHECK("its file is there", file_size[file] > 0);
				CHECK("its bytes in its file", file_size[file] > 0 &&
					(unsigned long long)offset + SOUND_CHUNK_HALO2_SIZE(chunk) <= (unsigned long long)file_size[file]);
				bytes += SOUND_CHUNK_HALO2_SIZE(chunk);
			}
			CHECK("its chunks add up", bytes == (unsigned long)permutation->byte_count);
			if (definition->format == _sound_format_halo2_packed && definition->type != _sound_channel_type_halo2_wma)
			{
				struct sound_halo2_samples samples;
				boolean decoded;
				unsigned long expected;

				/* (a frame each: a block used this frame is too new to take over, K
				physical_memory_allocator_reserve's minimum age) */
				sound_cache_halo2_new_frame();
				decoded = sound_halo2_permutation_decode(tag_index, definition, permutation, NULL, NULL, &samples);
				expected = sound_halo2_permutation_frames(definition, permutation);

				CHECK("whole blocks", permutation->byte_count % (SOUND_HALO2_PACKED_BLOCK_BYTES * sound_halo2_channel_count(definition)) == 0);
				CHECK("it decodes", decoded);
				CHECK("its frames", decoded && samples.frames == expected);
				frames_total += samples.frames;
				if (expected > longest)
					longest = expected;
				if (p == 0 && r == 0)
				{
					long k;

					for (k = 0; k < (long)(sizeof(level_names) / sizeof(level_names[0])); k++)
					{
						if (!strcmp(current_tag, level_names[k]))
							printf("level %s frames %lu channels %ld rate %ld rms %.4f peak %ld\n", level_names[k], samples.frames,
								samples.channels, samples.rate, rms_of(&samples), samples.peak);
					}
				}
			}
		}
	}
	if (longest)
	{
		double milliseconds = (double)longest * 1000.0 / (double)sound_halo2_sample_rate(definition->sample_rate_index);

		/* (a tag's duration is its longest permutation's when it was made:
		most still are, to the millisecond; some maps dropped or changed
		permutations after) */
		if (fabs((double)definition->duration - milliseconds) <= 1.0)
			exact_durations++;
	}
}

static void check_reference_to(char const *what, struct tag_reference_halo2 const *reference, unsigned long group)
{
	CHECK(what, reference->index == NONE || (reference->group_tag == group && cache_files_halo2_tag_is_group(reference->index, group)));
}

static void check_looping_sound(long tag_index)
{
	struct looping_sound_halo2 *loop = sound_halo2_looping_sound(tag_index);
	long k;

	current_tag = cache_files_halo2_tag_name(tag_index);
	loops++;
	CHECK("its record", loop != NULL && tag_size(tag_index) >= (long)sizeof(*loop));
	if (!loop)
		return;
	BLOCK("tracks", &loop->tracks, (long)sizeof(struct looping_track_halo2));
	BLOCK("details", &loop->detail_sounds, (long)sizeof(struct looping_detail_halo2));
	for (k = 0; k < loop->tracks.count; k++)
	{
		struct looping_track_halo2 *track = TAG_BLOCK_HALO2_GET(&loop->tracks, k, struct looping_track_halo2);

		if (!track)
			continue;
		check_reference_to("a track's start", &track->start_sound, SOUND_HALO2_GROUP_TAG);
		check_reference_to("a track's loop", &track->loop_sound, SOUND_HALO2_GROUP_TAG);
		check_reference_to("a track's end", &track->end_sound, SOUND_HALO2_GROUP_TAG);
		check_reference_to("a track's alternate loop", &track->alternate_loop_sound, SOUND_HALO2_GROUP_TAG);
		check_reference_to("a track's alternate end", &track->alternate_end_sound, SOUND_HALO2_GROUP_TAG);
		check_reference_to("a track's alternate start", &track->alternate_start_sound, SOUND_HALO2_GROUP_TAG);
		check_reference_to("a track's alternate transition", &track->alternate_transition_sound, SOUND_HALO2_GROUP_TAG);
		CHECK("a track's fades", track->fade_in_duration >= 0.0f && track->fade_out_duration >= 0.0f);
	}
	for (k = 0; k < loop->detail_sounds.count; k++)
	{
		struct looping_detail_halo2 *detail = TAG_BLOCK_HALO2_GET(&loop->detail_sounds, k, struct looping_detail_halo2);

		if (!detail)
			continue;
		check_reference_to("a detail's sound", &detail->sound, SOUND_HALO2_GROUP_TAG);
		CHECK("a detail's period", detail->period_lower >= 0.0f && detail->period_upper >= detail->period_lower);
		CHECK("a detail's yaw", detail->yaw_lower >= -3.2f && detail->yaw_upper <= 3.2f);
	}
}

static void check_backgrounds(void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long s, k;

	for (s = 0; scenario && s < cache_files_halo2_structure_count(); s++)
	{
		struct cache_file_halo2_structure_reference const *reference =
			TAG_BLOCK_HALO2_GET(&scenario->structure_references, s, struct cache_file_halo2_structure_reference);
		unsigned char *structure;
		struct tag_block_halo2 block;

		if (!reference || !cache_files_halo2_load_structure_bsp((short)s))
			continue;
		structure = tag_get(STRUCTURE_BSP_HALO2_GROUP_TAG, reference->bsp_tag_index);
		if (!structure)
			continue;
		current_tag = cache_files_halo2_tag_name(reference->bsp_tag_index);
		memcpy(&block, structure + STRUCTURE_BSP_HALO2_BACKGROUND_SOUNDS_OFFSET, sizeof(block));
		BLOCK("background sounds", &block, (long)sizeof(struct structure_background_sound_halo2));
		for (k = 0; k < block.count; k++)
		{
			struct structure_background_sound_halo2 *background =
				TAG_BLOCK_HALO2_GET(&block, k, struct structure_background_sound_halo2);

			CHECK("a background sound's loop", background && (background->tag == NONE ||
				cache_files_halo2_tag_is_group(background->tag, LOOPING_SOUND_HALO2_GROUP_TAG)));
			if (background && background->tag != NONE)
				printf("background %s\n", cache_files_halo2_tag_name(background->tag));
			backgrounds++;
		}
		memcpy(&block, structure + STRUCTURE_BSP_HALO2_SOUND_ENVIRONMENTS_OFFSET, sizeof(block));
		BLOCK("sound environments", &block, (long)sizeof(struct structure_sound_environment_halo2));
	}
	cache_files_halo2_unload_structure_bsp();
}

int main(int argc, char **argv)
{
	char path[1024];
	long at, tag_index;
	void *reserved;
	struct sound_globals_halo2 *globals;

	if (argc != 3)
		return 2;
	reserved = mmap(NULL, 0x100000000ULL, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
	if (reserved == MAP_FAILED)
		return 3;
	test_window_base = (unsigned long long)reserved;
	snprintf(path, sizeof(path), "%s%s.map", argv[1], argv[2]);
	file_sizes(argv[1], argv[2]);
	/* (K program_run: the range, then program_initialize's stage: the
	sound cache's memory from its top, then the map's stage) */
	if (!physical_memory_halo2_reserve() || !physical_memory_halo2_begin_nested_heap())
		return 6;
	CHECK("no cache: nothing acquired", sound_cache_halo2_chunk_acquire_page(0, NULL, 0) == 0);
	CHECK("the cache", sound_cache_halo2_initialize());
	printf("cache at %08lx\n", sound_cache_halo2_memory_address());
	if (!physical_memory_halo2_begin_nested_heap())
		return 6;
	if (!cache_files_halo2_load_map(path))
	{
		printf("the window reader can't load it: %s\n", cache_files_halo2_error());
		return 5;
	}
	sound_cache_halo2_set_map(path);
	check_sound_globals();
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, SOUND_HALO2_GROUP_TAG)) != NONE;)
		check_sound(tag_index);
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, LOOPING_SOUND_HALO2_GROUP_TAG)) != NONE;)
		check_looping_sound(tag_index);
	check_backgrounds();
	current_tag = "the cache";
	CHECK("it read chunks", sound_cache_halo2_reads() > 0);
	CHECK("no read found no room", sound_cache_halo2_misses() == 0);
	CHECK("nothing locked", sound_cache_halo2_used_pages() <= SOUND_CACHE_HALO2_PAGE_COUNT);
	printf("cache reads %ld entries %ld\n", sound_cache_halo2_reads(), sound_cache_halo2_entry_count());
	sound_cache_halo2_unload_map();
	CHECK("empty after the unload", sound_cache_halo2_entry_count() == 0);
	globals = sound_halo2_globals();
	for (at = 0; globals && at < globals->chunks.count; at++)
	{
		struct sound_chunk_halo2 *chunk = TAG_BLOCK_HALO2_GET(&globals->chunks, at, struct sound_chunk_halo2);

		CHECK("every chunk uncached again", chunk && chunk->cache_index == NONE);
	}
	sound_cache_halo2_dispose();
	cache_files_halo2_dispose_map();
	physical_memory_halo2_end_nested_heap();
	physical_memory_halo2_end_nested_heap();
	physical_memory_halo2_release();
	printf("sound sounds %ld packed %ld wma %ld permutations %ld frames %llu exact %ld loops %ld backgrounds %ld classes %ld "
		"blocks %ld fields %ld failures %d\n", sounds, packed, wma, permutations, frames_total, exact_durations, loops,
		backgrounds, classes, checked_blocks, checked_fields, failures);
	return failures ? 1 : 0;
}
"""


@pytest.fixture(scope="module")
def binary(tmp_path_factory):
    cc = shutil.which("clang") or shutil.which("cc")
    if not cc:
        pytest.skip("no C compiler")
    directory = tmp_path_factory.mktemp("halo2_sound")
    copy = directory / "lp64"
    rewrite = definitions.rewrite
    for path in sorted(definitions.DEFINITIONS.iterdir()):
        if path.suffix in (".c", ".h"):
            rewrite(path, copy / path.relative_to(ROOT))
    for path in sorted(definitions.HALO2.iterdir()):
        if path.suffix in (".h", ".inc"):
            rewrite(path, copy / path.relative_to(ROOT))
    for folder in (definitions.NATIVE, definitions.MCC):
        for path in sorted(folder.iterdir()):
            if path.suffix in (".c", ".h", ".inc"):
                rewrite(path, copy / path.relative_to(ROOT))
    for name in ("cache_files_halo2.c", "cache_files_halo2.h", "physical_memory_map_halo2.c", "physical_memory_map_halo2.h",
                 "page_cache_halo2.c", "page_cache_halo2.h"):
        rewrite(definitions.CACHE / name, copy / "source/cache" / name)
    for name in ("sound_cache_halo2.c", "sound_cache_halo2.h", "sound_tags_halo2.c", "sound_tags_halo2.h"):
        rewrite(SOUND / name, copy / "source/sound" / name)
    rewrite(CONTENT, copy / CONTENT.relative_to(ROOT))
    rewrite(CONTENT_HEADER, copy / CONTENT_HEADER.relative_to(ROOT))
    (copy / "port/third_party").symlink_to(ROOT / "port/third_party", target_is_directory=True)
    (directory / "cseries.h").write_text(definitions.CSERIES)
    (directory / "cseries_windows.h").write_text(definitions.CSERIES_WINDOWS)
    rewrite(Path("/dev/stdin"), directory / "tag_files/tag_groups.h", definitions.TAG_GROUPS)
    rewrite(Path("/dev/stdin"), directory / "math/real_math.h", definitions.REAL_MATH)
    harness = copy / "harness.c"
    rewrite(Path("/dev/stdin"), harness, HARNESS)
    sources = [harness, copy / "port/common/halo2/definitions/definitions_halo2.c",
               copy / "source/cache/cache_files_halo2.c", copy / "source/cache/physical_memory_map_halo2.c",
               copy / "source/cache/page_cache_halo2.c", copy / "source/sound/sound_cache_halo2.c",
               copy / "source/sound/sound_tags_halo2.c", copy / CONTENT.relative_to(ROOT),
               copy / "port/common/native/game/native_tags.c", copy / "port/common/native/game/native_pages.c",
               copy / "port/common/halo2/mcc/halo2_mcc_map.c", copy / "port/common/halo2/mcc/halo2_mcc_layouts.c",
               *sorted(definitions.ZLIB.glob("*.c"))]
    out = directory / "harness"
    subprocess.run([cc, "-std=gnu11", "-O1", "-w", "-DZ_PREFIX", "-DHALO_HALO2", "-DHALO_64BIT", "-I", str(directory),
                    "-I", str(copy / "source"), "-I", str(copy / "port/common/halo2/definitions"),
                    "-I", str(copy / "port/common/native/game"), "-I", str(copy / "port/linux/game"),
                    "-I", str(definitions.ZLIB),
                    "-o", str(out), *(str(s) for s in sources), "-lm", "-lpthread"], check=True)
    return out


def maps_folder():
    maps = os.environ.get("HALO_H2_XBOX_MAPS")
    if not maps:
        pytest.skip("HALO_H2_XBOX_MAPS is not set (a folder of Halo 2 Xbox maps)")
    return str(Path(maps)) + "/"


def run_harness(binary, name):
    maps = maps_folder()
    if not os.path.exists(maps + name + ".map"):
        pytest.skip(f"no {name}.map")
    result = subprocess.run([str(binary), maps, name], capture_output=True, text=True, timeout=900)
    assert result.returncode == 0, result.stdout[-4000:] + result.stderr[-2000:]
    line = [text for text in result.stdout.splitlines() if text.startswith("sound ")][0]
    words = line.split()
    return dict(zip(words[1::2], words[2::2])), result.stdout


def test_sound_compiles(binary):
    """The sound records' Xbox sizes and offsets hold (the checks are in the header)."""
    assert binary.exists()


@pytest.mark.parametrize("name", MAPS)
def test_sound_on_a_map(binary, name):
    values, _ = run_harness(binary, name)
    assert values["failures"] == "0"
    assert int(values["sounds"]) > 500 and int(values["packed"]) > 300
    assert int(values["loops"]) > 0 and int(values["classes"]) == 54
    assert int(values["permutations"]) > 1000
    # (most sounds' durations are their longest permutation's, to the millisecond)
    assert int(values["exact"]) * 4 >= int(values["packed"]) * 3


# ---------- the level: an Xbox ADPCM decoder written here, from the same bytes

STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
         118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
         1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
         6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
         32767]
CHANGES = [-1, -1, -1, -1, 2, 4, 6, 8]
BASE = 0x80061000


def decode_block(block, channels):
    """one Xbox ADPCM block (IMA ADPCM, a 4-byte header a channel, then
    4-byte groups of nibbles, low nibble first, alternating channels)"""
    out = []
    for channel in range(channels):
        value, index = struct.unpack_from("<hB", block, channel * 4)
        index = min(index, 88)
        samples = [value]
        for group in range(8):
            base = 4 * channels + (group * channels + channel) * 4
            for byte in block[base:base + 4]:
                for code in (byte & 15, byte >> 4):
                    if len(samples) == 64:
                        break
                    step = STEPS[index]
                    difference = step >> 3
                    if code & 1:
                        difference += step >> 2
                    if code & 2:
                        difference += step >> 1
                    if code & 4:
                        difference += step
                    value = value - difference if code & 8 else value + difference
                    value = max(-32768, min(32767, value))
                    index = max(0, min(88, index + CHANGES[code & 7]))
                    samples.append(value)
        out.extend(samples)
    return out


class XboxMap:
    """just enough of a v8 map to find a sound's first permutation's bytes"""

    def __init__(self, path):
        self.folder = os.path.dirname(path)
        self.data = Path(path).read_bytes()
        offset, size, trailing, memory = struct.unpack_from("<IIIi", self.data, 0x10)
        tags = bytearray(memory)
        tags[:size] = self.data[offset:offset + size]
        tags[memory - trailing:] = self.data[offset + size:offset + size + trailing]
        self.tags = bytes(tags)
        _, _, instances, _, globals_index, _, count, _ = struct.unpack_from("<IiIiiIiI", self.tags, 0)
        self.instances = [struct.unpack_from("<IiIi", self.tags, instances - BASE + k * 16) for k in range(count)]
        names, names_offset, _, offsets = struct.unpack_from("<iIiI", self.data, 0x2C0)
        starts = struct.unpack_from("<%di" % names, self.data, offsets)
        self.names = [self.data[names_offset + s:self.data.index(b"\0", names_offset + s)].decode("latin1") for s in starts]
        gestalt = [i for i in self.instances if i[0] == 0x75676821][0][2]
        self.blocks = [struct.unpack_from("<iI", self.tags, gestalt - BASE + 8 * k) for k in range(11)]

    def record(self, block, index, size):
        count, address = self.blocks[block]
        assert 0 <= index < count
        return self.tags[address - BASE + index * size:address - BASE + (index + 1) * size]

    def first_permutation(self, name):
        k = self.names.index(name)
        address = self.instances[k][2]
        _, _, rate, kind, form, _, base, _, _, _, _, _, _ = struct.unpack("<HbBBBhhbbbbhi", self.tags[address - BASE:address - BASE + 0x14])
        _, _, _, _, _, first, _ = struct.unpack("<hhbbHhh", self.record(4, base, 12))
        _, _, _, _, _, size, chunk, chunks = struct.unpack("<HHbbHihh", self.record(5, first, 16))
        data = b""
        files = {1: "mainmenu", 2: "shared", 3: "single_player_shared"}
        for c in range(chunk, chunk + chunks):
            location, flags, _ = struct.unpack("<IIi", self.record(8, c, 12))
            file = location >> 30
            where = location & 0x3FFFFFFF
            length = flags & 0x3FFFFFFF
            if file == 0:
                data += self.data[where:where + length]
            else:
                with open(os.path.join(self.folder, files[file] + ".map"), "rb") as f:
                    f.seek(where)
                    data += f.read(length)
        return kind + 1, [22050, 44100, 32000][rate], data


# (Lockout's permutation 0 of each, decoded: frames, RMS and peak of its
# 16-bit samples; the known values this decoder and the engine's both give)
KNOWN_LEVELS = {
    "sound\\weapons\\battle_rifle\\battle_rifle_drop": (65600, 3458.6088, 32768),
    "sound\\weapons\\battle_rifle\\fire_burst": (126400, 4186.8728, 32768),
    "sound\\ambience\\lockout\\lockout\\front_speakers\\loop": (573440, 296.2258, 2403),
    "sound\\ambience\\lockout\\lockout\\rear_speakers\\loop": (573440, 264.2193, 1657),
}


def test_sound_levels_on_lockout(binary):
    values, out = run_harness(binary, "lockout")
    assert values["failures"] == "0"
    found = {}
    for line in out.splitlines():
        match = re.match(r"level (\S+) frames (\d+) channels (\d+) rate (\d+) rms ([\d.]+) peak (\d+)", line)
        if match:
            found[match.group(1)] = (int(match.group(2)), int(match.group(3)), int(match.group(4)), float(match.group(5)),
                                     int(match.group(6)))
    assert len(found) == len(KNOWN_LEVELS), out[-2000:]
    lockout = XboxMap(maps_folder() + "lockout.map")
    for name, (frames, channels, rate, rms, peak) in found.items():
        kind_channels, kind_rate, data = lockout.first_permutation(name)
        assert (channels, rate) == (kind_channels, kind_rate), name
        samples = []
        for at in range(0, len(data), 36 * channels):
            samples.extend(decode_block(data[at:at + 36 * channels], channels))
        assert len(samples) == frames * channels, name
        mine = math.sqrt(sum(s * s for s in samples) / len(samples))
        assert abs(mine - rms) < 0.01, (name, mine, rms)
        assert max(abs(s) for s in samples) == peak, name
        assert name in KNOWN_LEVELS, name
        if name in KNOWN_LEVELS:
            known_frames, known_rms, known_peak = KNOWN_LEVELS[name]
            assert frames == known_frames and abs(rms - known_rms) < 0.01 and peak == known_peak, name


def game_binary():
    if os.environ.get("HALO_BINARY"):
        return Path(os.environ["HALO_BINARY"])
    name = "macos" if sys.platform == "darwin" else "linux"
    return ROOT / "build" / name / "chupathingy"


def read_float_wav(path):
    """(channels, rate, samples) of a float32 WAV, the mixer's recording"""
    data = path.read_bytes()
    offset, channels, rate, samples = 12, 0, 0, None
    while offset + 8 <= len(data):
        chunk, size = data[offset:offset + 4], struct.unpack_from("<I", data, offset + 4)[0]
        if chunk == b"fmt ":
            tag, channels, rate = struct.unpack_from("<HHI", data, offset + 8)
            assert tag == 3, tag
        elif chunk == b"data":
            samples = struct.unpack_from("<%df" % (size // 4), data, offset + 8)
            break
        offset += 8 + size
    return channels, rate, samples


def native_run(tmp_path, maps, folder, map_name, extra=None):
    """the built game headless on a map, with sound, recorded: (log lines, recording)"""
    home, saves, data = tmp_path / "home", tmp_path / "saves", tmp_path / "data"
    for directory in (home, saves, data, data / "s8"):
        directory.mkdir(parents=True, exist_ok=True)
    (data / folder).symlink_to(maps, target_is_directory=True)
    env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
        "HOME": str(home),
        "HALO_SAVE_ROOT": str(saves),
        "HALO_DATA_ROOT": str(data),
        "HALO_CONFIG_PATH": str(saves / "config.toml"),
        "HALO_UPDATE_AUTO": "false",
        "HALO_CRASH_REPORTS": "no",
        "HALO_DISCORD_APPLICATION": "",
        "HALO_NET_ONLINE": "false",
        "HALO_NET_LIST_GAMES": "false",
        "HALO_NET_REPORT_GAMES": "false",
        "HALO_NET_BROWSER": "",
        "HALO_NET_MAPS_URL": "",
        "HALO_NET_ALLOW_UPNP": "false",
        "HALO_DEDICATED_PUBLIC": "false",
        "SDL_VIDEO_DRIVER": "dummy",
        "SDL_AUDIO_DRIVER": "dummy",
        "HALO_H2_ENGINE": "d:\\%s\\%s.map" % (folder, map_name),
        "HALO_H2_ENGINE_TICKS": "150",
        # (a game path, in the data folder, as the mixer's probe takes it)
        "HALO_H2_ENGINE_SOUND_WAV": "d:\\s8\\" + map_name,
        # (the game type's opening announcement, K c_kill_scoring_engine::
        # on_player_ready @0x2bbfa0, plays two seconds in through the event
        # sounds' queue, K game_event_sounds_initialize @0x23f0a0: held
        # back here, where the map's own sound is measured)
        "HALO_H2_ENGINE_ANNOUNCER": "0",
    }
    env.update(extra or {})
    if "LD_LIBRARY_PATH" in os.environ:
        env["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH"]
    result = subprocess.run([str(game_binary())], env=env, capture_output=True, text=True, timeout=600)
    text = "\n".join(line for line in (result.stdout + result.stderr).splitlines() if "halo2" in line or "probe" in line)
    assert result.returncode == 0, text or result.stderr[-2000:]
    return text, data / "s8" / (map_name + "-final.wav")


def levels(recording, step=0.1):
    """the recording's level each step seconds"""
    channels, rate, samples = read_float_wav(recording)
    assert channels == 2 and rate == 48000
    window = int(rate * step)
    frames = len(samples) // channels
    return [math.sqrt(sum(x * x for x in samples[start * channels:(start + window) * channels]) / (window * channels))
            for start in range(0, frames - window + 1, window)]


def check_ambience(text, recording, fades_in=True):
    """Lockout's background sound, the listener's cluster's (the portal
    paths', sound_looping_paths.cpp): both tracks, fed and given back; the
    recording fading in from silence (a multiplayer map's classes from -64
    dB over two seconds, and the new loop's own fade) and then holding it
    with no gap"""
    assert "halo2 sound: background sound\\ambience\\lockout\\lockout\\lockout (cluster " in text, text
    played = re.search(r"sound: (\d+) voices, (\d+) packets played, (\d+) chunks back, cache (\d+) entries, "
                       r"(\d+) pages, (\d+) reads, (\d+) misses", text)
    assert played, text
    voices, packets, back, entries, pages, reads, misses = map(int, played.groups())
    assert voices == 2 and packets >= 4 and back >= 2 and misses == 0, text
    assert entries <= 512 and pages <= 192, text
    ambience = re.search(r"sound: listener cluster (-?\d+) at .*?, (\d+) loops \((\d+) started, (\d+) details\), "
                         r"ambience (\d+) loops, primary (-?\d+), (\d+) switches, gain ([\d.]+)", text)
    assert ambience, text
    cluster, loops, started, details, ambience_loops, primary, switches, gain = ambience.groups()
    assert int(cluster) >= 0 and int(ambience_loops) == 1 and int(primary) >= 0 and int(switches) == 1, text
    assert float(gain) > 0.99, text
    level = levels(recording)
    assert len(level) >= 40, len(level)
    if fades_in:
        assert max(level[:5]) < 0.0005, level[:5]
    # from 2.5 s every tenth of a second holds the ambience (no gap), at
    # the loops' level through the tracks' gains and the mix
    steady = level[25:]
    assert min(steady) > 0.001, steady
    mean = math.sqrt(sum(x * x for x in steady) / len(steady))
    assert 0.002 < mean < 0.02, mean
    return level


def test_native_run(tmp_path):
    maps = Path(maps_folder())
    if not game_binary().is_file():
        pytest.skip("no build")
    text, recording = native_run(tmp_path, maps, "maps_halo2_xbox", "lockout")
    check_ambience(text, recording)
    if os.environ.get("S8_SHOWCASE_WAV"):
        shutil.copyfile(recording, os.environ["S8_SHOWCASE_WAV"])


def test_native_run_mcc(tmp_path):
    """MCC's Lockout: its sounds read as MCC keeps them and decoded straight
    to PCM (source/sound/sound_mcc_halo2.c): every permutation of every
    sound decoded and its frames against the tag's, then the ambience"""
    maps = os.environ.get("HALO_H2_MCC_MAPS")
    if not maps or not (Path(maps) / "lockout.map").is_file():
        pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps, with the sounds_*.dat beside them)")
    if not game_binary().is_file():
        pytest.skip("no build")
    text, recording = native_run(tmp_path, Path(maps), "maps_halo2_mcc", "lockout", {"HALO_H2_ENGINE_SOUND_CHECK": "1"})
    checked = re.search(r"mcc sounds (\d+) \((\d+) unread, (\d+) no codec; opus (\d+), adpcm (\d+), wma (\d+)\), "
                        r"permutations (\d+), decoded (\d+), failed (\d+), exact (\d+)", text)
    assert checked, text
    sounds, unread, no_codec, opus, adpcm, wma, permutations, decoded, failed, exact = map(int, checked.groups())
    # (found on Lockout: 2162 sounds, 20 of a codec not known here, 7646
    # permutations, 2 of them empty; every other decodes, and all but 4 to
    # the frames their tags say)
    assert unread == 0 and sounds > 2000 and opus > 1000 and adpcm > 500, text
    assert no_codec * 50 < sounds, text
    assert failed * 1000 < permutations and exact * 1000 >= decoded * 998, text
    # (the check's decoding takes seconds between the map's start and the
    # first sound frame, which the fades take as time gone by: no fade in)
    check_ambience(text, recording, fades_in=False)
    if os.environ.get("S8_SHOWCASE_MCC_WAV"):
        shutil.copyfile(recording, os.environ["S8_SHOWCASE_MCC_WAV"])


def test_native_impulse(tmp_path):
    """A script's sound played once (hs sound_impulse_start, K
    sound_impulse_slot_play_permutation): Lockout's flag_fail without an
    object at tick 90, over the ambience; its slot taken and given back"""
    maps = Path(maps_folder())
    if not game_binary().is_file():
        pytest.skip("no build")
    text, recording = native_run(tmp_path, maps, "maps_halo2_xbox", "lockout",
                                 {"HALO_H2_ENGINE_SOUND_IMPULSE": "sound\\ui\\flag_fail@90"})
    assert "sound: impulse sound\\ui\\flag_fail at tick 90 (found)" in text, text
    counts = re.search(r"sound: (\d+) starts, (\d+) failed \(.*?(\d+) unheard.*?\), peak (\d+) voices, (\d+) bound, "
                       r"impulses (\d+) played (\d+) failed", text)
    assert counts, text
    starts, failed, unheard, peak, bound, played, impulse_failed = map(int, counts.groups())
    # the weapons placed on Lockout fall onto their spawns and play their
    # impact sounds (K item_update_motion, items.cpp @retail 0x10b850, and
    # item_play_impact_effects @retail 0x10c880), too far off to be heard
    assert starts == 1 and failed == unheard and played == 1 and impulse_failed == 0 and peak == 3, text
    level = levels(recording)
    # (tick 90 is 3 s in; the mixer's latency after it)
    loud = max(level[28:40])
    quiet = sorted(level[25:])[len(level[25:]) // 2]
    assert loud > quiet * 3, (loud, quiet)
    if os.environ.get("S8B_SHOWCASE_WAV"):
        shutil.copyfile(recording, os.environ["S8B_SHOWCASE_WAV"])


def test_native_wma(tmp_path):
    """WMA on the Xbox's maps (sound_wma_halo2.c): every permutation of
    Lockout's WMA sounds (the announcer in eight languages, the menu's
    music) decoded from its ASF file to the frames its header says. The
    tags' durations are K's of the ASF file's bytes taken as samples (K
    sound_definition_permutation_duration), not the play length, as on the
    Xbox. Then the announcer's "Slayer" played once over the ambience"""
    maps = Path(maps_folder())
    if not game_binary().is_file():
        pytest.skip("no build")
    text, recording = native_run(tmp_path, maps, "maps_halo2_xbox", "lockout",
                                 {"HALO_H2_ENGINE_SOUND_CHECK": "1",
                                  "HALO_H2_ENGINE_SOUND_IMPULSE": "sound\\dialog\\multiplayer\\games\\names\\slayer@90"})
    checked = re.search(r"wma sounds (\d+) \((\d+) of another format\), permutations (\d+) \((\d+) unread, (\d+) at another rate\), "
                        r"decoded (\d+), failed (\d+), header exact (\d+), durations by bytes (\d+)", text)
    assert checked, text
    sounds, other_format, permutations, unread, other_rate, decoded, failed, header_exact, by_bytes = map(int, checked.groups())
    # (found on Lockout: 482 sounds, 485 permutations, the 2 menu music
    # sounds of the packed format's byte count)
    assert sounds > 400 and permutations >= sounds and unread == 0 and other_rate == 0, text
    assert failed == 0 and decoded == permutations and header_exact == permutations, text
    assert by_bytes == sounds and other_format <= 4, text
    counts = re.search(r"impulses (\d+) played (\d+) failed", text)
    assert counts and counts.groups() == ("1", "0"), text
    level = levels(recording)
    loud = max(level[30:45])
    quiet = sorted(level[25:])[len(level[25:]) // 2]
    assert loud > quiet * 3, (loud, quiet)


def test_native_menu_music(tmp_path):
    """The main menu's music, a script's loop (hs looping_sound_start):
    its WMA tracks decoded and played on one voice, rising from its
    start"""
    maps = Path(maps_folder())
    if not game_binary().is_file():
        pytest.skip("no build")
    text, recording = native_run(tmp_path, maps, "maps_halo2_xbox", "mainmenu",
                                 {"HALO_H2_ENGINE_SOUND_LOOP": "sound\\ui\\main_menu_music\\main_menu_music@15"})
    assert "sound: loop sound\\ui\\main_menu_music\\main_menu_music at tick 15 (found)" in text, text
    loops = re.search(r"sound: listener cluster .*?, (\d+) loops \((\d+) started", text)
    assert loops and loops.groups() == ("1", "1"), text
    level = levels(recording, 0.5)
    assert level[0] < 0.0005 and min(level[2:9]) > 0.002, level
