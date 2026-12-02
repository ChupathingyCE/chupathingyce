#!/usr/bin/env python3
"""The mixer's ADPCM decoded on its own thread (HALO_CONSOLE_DECODE_IN_MIXER,
port/linux/src/dsound_sdl.c) gives the voices the same frames as the
decode when a packet is queued.

It builds dsound_sdl.c's packet path alone twice, without the capability
and with it: stream_process, take_frame, the decoders (the tables' and
content_ima_expand's) and the packet's release. Both play the same random
streams (mono and stereo, ADPCM and PCM, packets of every size from none
to a block's part to 4096 samples, step indexes past 88, packets queued
between the frames taken, flushes) and hash every frame taken, to the bit,
and where each stream ran dry. The two hashes must be the same, and with the capability an ADPCM packet must
be queued undecoded. Needs clang (or cc) and Python 3 alone.

    python3 -m pytest tools/test_audio_adpcm_mixer.py
    python3 tools/test_audio_adpcm_mixer.py          (prints the figures)
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "port/linux/src"
TRIALS = 20000

PRELUDE = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "content_audio.h"
typedef int BOOL;
typedef unsigned long DWORD;
typedef DWORD *LPDWORD;
typedef void *LPVOID;
typedef long HRESULT;
#define TRUE 1
#define FALSE 0
#define S_OK 0
#define E_INVALIDARG (-1)
#define E_OUTOFMEMORY (-2)
#define STDMETHODCALLTYPE
#define XMEDIAPACKET_STATUS_PENDING 1
typedef struct
{
	LPVOID pvBuffer;
	DWORD dwMaxSize;
	LPDWORD pdwCompletedSize;
	LPDWORD pdwStatus;
	void *hCompletionEvent;
	LPVOID pContext;
} XMEDIAPACKET;
typedef const XMEDIAPACKET *LPCXMEDIAPACKET;
typedef struct { void *lpVtbl; } IDirectSoundStream;
#define mixer_lock_take() ((void)0)
#define pthread_mutex_unlock(lock) ((void)0)
'''

STREAM = r'''
struct sdl_stream
{
	IDirectSoundStream object;
	BOOL adpcm;
	unsigned long channels;
	BOOL looping;
	BOOL gains_valid;
	struct voice_packet packets[MAXIMUM_STREAM_PACKETS];
	unsigned long packet_head;
	unsigned long packet_count;
	unsigned long cursor;
};
static void resampler_reset(struct sdl_stream *stream) { (void)stream; }
static struct sdl_stream *stream_from_interface(void *stream) { return (struct sdl_stream *)stream; }
'''

MAIN = r'''
static unsigned long long rng = 88172645463325252ULL;
static unsigned long next_random(unsigned long range)
{
	rng ^= rng << 13;
	rng ^= rng >> 7;
	rng ^= rng << 17;
	return (unsigned long)(rng % range);
}

/* a packet's bytes, kept until it completes as the sound cache keeps them */
static unsigned char *packet_memory[MAXIMUM_STREAM_PACKETS];
static unsigned long deferred, queued;
/* every frame taken and every stream's running dry, hashed (FNV-1a 64) */
static unsigned long long digest = 14695981039346656037ULL;
static void hash(const void *data, size_t size)
{
	const unsigned char *bytes = data;
	size_t index;

	for (index = 0; index < size; index++)
		digest = (digest ^ bytes[index]) * 1099511628211ULL;
}

static void complete_finished(struct sdl_stream *stream, BOOL all)
{
	while (stream->packet_count && (all || stream->packets[stream->packet_head].finished))
	{
		struct voice_packet *entry = &stream->packets[stream->packet_head];

		if (!entry->finished)
			stream->cursor = 0;
		packet_release(entry);
		entry->finished = FALSE;
		free(packet_memory[stream->packet_head]);
		packet_memory[stream->packet_head] = NULL;
		stream->packet_head = (stream->packet_head + 1) % MAXIMUM_STREAM_PACKETS;
		stream->packet_count--;
	}
}

static void queue(struct sdl_stream *stream)
{
	static const unsigned long sizes[] = { 0, 1, 35, 36, 37, 71, 72, 360, 2304, 4096, 9216 };
	unsigned long slot = (stream->packet_head + stream->packet_count) % MAXIMUM_STREAM_PACKETS;
	unsigned long size = next_random(4) ? sizes[next_random(sizeof(sizes) / sizeof(sizes[0]))] : next_random(20000);
	unsigned char *memory = malloc(size ? size : 1);
	unsigned long index;
	XMEDIAPACKET packet;

	if (stream->packet_count == MAXIMUM_STREAM_PACKETS)
	{
		free(memory);
		return;
	}
	for (index = 0; index < size; index++)
		memory[index] = (unsigned char)next_random(256);
	/* (most step indexes in range, as the maps' are; some past 88) */
	if (stream->adpcm && next_random(8))
	{
		unsigned long block_bytes = 36 * stream->channels, block, channel;

		for (block = 0; block < size / block_bytes; block++)
			for (channel = 0; channel < stream->channels; channel++)
				memory[block * block_bytes + channel * 4 + 2] = (unsigned char)next_random(89);
	}
	memset(&packet, 0, sizeof(packet));
	packet.pvBuffer = memory;
	packet.dwMaxSize = size;
	packet_memory[slot] = memory;
	if (stream_process(&stream->object, &packet, NULL) != S_OK)
	{
		free(memory);
		packet_memory[slot] = NULL;
		return;
	}
	queued++;
	if (stream->packets[slot].samples == NULL && stream->packets[slot].frames)
		deferred++;
}

int main(int argc, char **argv)
{
	unsigned long trials = argc > 1 ? strtoul(argv[1], NULL, 10) : 1000, trial;
	unsigned long long taken = 0;

	for (trial = 0; trial < trials; trial++)
	{
		struct sdl_stream stream;
		unsigned long steps = 1 + next_random(12), step;

		memset(&stream, 0, sizeof(stream));
		stream.adpcm = next_random(5) != 0;
		stream.channels = 1 + next_random(2);
		for (step = 0; step < steps; step++)
		{
			unsigned long action = next_random(10);

			if (action < 4)
				queue(&stream);
			else if (action == 4)
			{
				complete_finished(&stream, TRUE);
				stream.cursor = 0;
			}
			else
			{
				unsigned long frames = next_random(next_random(2) ? 64 : 6000), frame;
				float values[2];

				for (frame = 0; frame < frames; frame++)
				{
					if (!take_frame(&stream, values))
					{
						hash(&frame, sizeof(frame));
						break;
					}
					hash(values, sizeof(values));
					taken++;
				}
				complete_finished(&stream, FALSE);
			}
		}
		complete_finished(&stream, TRUE);
	}
	printf("%llu %lu %lu %016llx\n", taken, queued, deferred, digest);
	return 0;
}
'''

PIECES = ["ima_build_tables", "ima_expand_table", "decode_adpcm_blocks", "decode_adpcm", "decode_pcm",
          "packet_sample", "voice_packet_decode", "take_frame", "packet_release", "stream_process"]


def function(source, name):
    match = re.search(r"^static [\w *]+\b" + name + r"\(", source, re.M)
    if not match:
        raise ValueError(f"Function not found: {name}")
    start = source.index("{", match.start())
    depth, end = 1, start + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end] + "\n"


def gated(source, text):
    """text, and whether it stands inside an #ifdef HALO_CONSOLE_DECODE_IN_MIXER of source"""
    at = source.index(text)
    before = source[:at]
    opened = before.rfind("#ifdef HALO_CONSOLE_DECODE_IN_MIXER")
    return opened >= 0 and before.find("#endif", opened) < 0


def program(source):
    text = PRELUDE
    for name in ("XBOX_ADPCM_BLOCK_BYTES", "XBOX_ADPCM_BLOCK_SAMPLES", "MAXIMUM_STREAM_PACKETS"):
        text += re.search(r"^#define " + name + r"\b.*$", source, re.M).group(0) + "\n"
    start = source.index("struct voice_packet\n{")
    text += source[start:source.index("};", start) + 2] + "\n" + STREAM
    # (the tables' tables, inside the capability)
    tables = source.index("static int ima_difference_table")
    text += "#ifdef HALO_CONSOLE_DECODE_IN_MIXER\n"
    text += source[tables:source.index("static void ima_build_tables", tables)]
    text += "#endif\n"
    for name in PIECES:
        body = function(source, name)
        if gated(source, body):
            body = "#ifdef HALO_CONSOLE_DECODE_IN_MIXER\n" + body + "#endif\n"
        text += body
    return text + MAIN


def compiler():
    for name in (os.environ.get("CC"), "clang", "cc", "gcc"):
        if name and shutil.which(name):
            return name
    return None


def build(work):
    cc = compiler()
    if cc is None:
        return None
    source = (SRC / "dsound_sdl.c").read_text()
    path = work / "adpcm_mixer.c"
    path.write_text(program(source))
    exes = []
    for name, flags in (("queued", []), ("mixer", ["-DHALO_CONSOLE_DECODE_IN_MIXER"])):
        exe = work / name
        subprocess.run([cc, "-O1", "-std=gnu11", "-Wall", "-Wno-unused-function", *flags,
                        "-I", str(ROOT / "port/linux/game"), str(path),
                        str(ROOT / "port/linux/game/content_audio.c"), "-o", str(exe)], check=True)
        exes.append(exe)
    return exes


def play(exe, trials):
    out = subprocess.run([str(exe), str(trials)], check=True, capture_output=True, text=True)
    taken, queued, deferred, digest = out.stdout.split()
    return digest, int(taken), int(queued), int(deferred)


def check(work, trials=TRIALS):
    exes = build(work)
    if exes is None:
        return None
    queued_out, taken, queued, deferred_queued = play(exes[0], trials)
    mixer_out, taken_mixer, queued_mixer, deferred = play(exes[1], trials)
    assert deferred_queued == 0, "without the capability a packet was queued undecoded"
    assert deferred > queued // 2, f"with the capability only {deferred} of {queued} packets were left to the mixer"
    assert (taken, queued) == (taken_mixer, queued_mixer)
    assert queued_out == mixer_out, "the frames taken differ"
    return taken, queued, deferred, mixer_out


def test_adpcm_decoded_in_the_mixer_is_the_same(tmp_path):
    import pytest

    if check(tmp_path) is None:
        pytest.skip("no C compiler")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        trials = int(sys.argv[1]) if len(sys.argv) > 1 else TRIALS
        result = check(Path(folder), trials)
        if result is None:
            sys.exit("no C compiler")
        taken, queued, deferred, digest = result
        print(f"{trials} streams, {queued} packets ({deferred} decoded by the mixer), "
              f"{taken} frames taken: the same to the bit ({digest})")
