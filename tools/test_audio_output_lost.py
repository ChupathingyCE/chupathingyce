"""The game's sound output lost or found while it runs
(port/linux/src/dsound_sdl.c: audio_device_watch, about once a second on
the game's thread). Before, a game started with no output stayed silent
until it was restarted, and one playing on audio.device's own output
stayed silent when that output was unplugged.

Now a stream is opened once the system lists an output; audio.device's
output gone means the system's default plays (the setting untouched); and
the sound goes back when that output is listed again.

The functions are taken from the mixer's source and run against a stand-in
for SDL's list of outputs."""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
MIXER = (ROOT / "port" / "linux" / "src" / "dsound_sdl.c").read_text(encoding="utf-8")


def function(source, name):
    match = re.search(r"^(?:static )?[a-zA-Z][^;\n]*\b" + name + r"\((?:[^;{]*?)\)\s*\n\{", source, re.M | re.S)
    assert match, name
    return source[match.start():source.index("\n}\n", match.end()) + 3]


HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int BOOL;
#define TRUE 1
#define FALSE 0
typedef unsigned int SDL_AudioDeviceID;
typedef struct { int format, channels, freq; } SDL_AudioSpec;
typedef struct SDL_AudioStream { SDL_AudioDeviceID device; } SDL_AudioStream;
#define SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK 0xFFFFFFFFu
/* the system's outputs: an ID and a name each */
static struct { SDL_AudioDeviceID id; char const *name; } outputs[4];
static int output_count, opens, closes, silent_clocks, logs;
static char setting[64];
static SDL_AudioDeviceID *SDL_GetAudioPlaybackDevices(int *count)
{
	SDL_AudioDeviceID *list = malloc(sizeof(*list) * 4);
	int index;

	for (index = 0; index < output_count; index++)
		list[index] = outputs[index].id;
	*count = output_count;
	return list;
}
static char const *SDL_GetAudioDeviceName(SDL_AudioDeviceID device)
{
	int index;

	for (index = 0; index < output_count; index++)
	{
		if (outputs[index].id == device)
			return outputs[index].name;
	}
	return NULL;
}
static void SDL_free(void *memory) { free(memory); }
static void audio_callback(void) {}
static SDL_AudioStream *SDL_OpenAudioDeviceStream(SDL_AudioDeviceID device, SDL_AudioSpec const *spec, void (*callback)(void), void *data)
{
	static SDL_AudioStream stream;

	(void)spec; (void)callback; (void)data;
	/* (the default opens when there is any output; one by ID when listed) */
	if (!output_count || (device != SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK && !SDL_GetAudioDeviceName(device)))
		return NULL;
	opens++;
	stream.device = device;
	return &stream;
}
static void SDL_ResumeAudioStreamDevice(SDL_AudioStream *stream) { (void)stream; }
static void SDL_DestroyAudioStream(SDL_AudioStream *stream) { (void)stream; closes++; }
static char const *SDL_GetError(void) { return "none"; }
static char const *config_string(char const *name) { (void)name; return setting; }
static void platform_log(char const *format, ...) { (void)format; logs++; }
static void audio_silent_clock_start(void) { silent_clocks++; }
static SDL_AudioStream *audio_stream;
static SDL_AudioSpec audio_spec;
static BOOL audio_console_output;
static char audio_device_name[256];
static SDL_AudioDeviceID audio_device = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
@FUNCTIONS@
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void)
{
	/* before the sound is started (no format yet): nothing */
	output_count = 1;
	outputs[0].id = 7; outputs[0].name = "Speakers";
	audio_device_watch();
	CHECK(!audio_stream && !opens);
	audio_spec.freq = 48000;

	/* started with no output at all: silent, and nothing tried each second */
	output_count = 0;
	audio_device_watch();
	audio_device_watch();
	CHECK(!audio_stream && !opens);
	/* an output appears: it plays */
	output_count = 1;
	audio_device_watch();
	CHECK(audio_stream && opens == 1 && audio_device == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
	/* and nothing more is done while it does */
	audio_device_watch();
	CHECK(opens == 1 && closes == 0);

	/* audio.device names a headset, which is there: opened on it */
	audio_stream = NULL;
	opens = closes = 0;
	strcpy(setting, "Headset");
	output_count = 2;
	outputs[1].id = 9; outputs[1].name = "Headset";
	CHECK(audio_stream_open() && audio_device == 9);
	audio_device_watch();
	CHECK(opens == 1 && closes == 0);
	/* the headset unplugged: the default plays, the setting as it was */
	output_count = 1;
	audio_device_watch();
	CHECK(closes == 1 && opens == 2 && audio_stream && audio_device == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
	CHECK(!strcmp(setting, "Headset") && !strcmp(audio_device_name, "Headset"));
	audio_device_watch();
	CHECK(closes == 1 && opens == 2);
	/* plugged in again (a new ID): back on it */
	output_count = 2;
	outputs[1].id = 12;
	audio_device_watch();
	CHECK(closes == 2 && opens == 3 && audio_stream && audio_device == 12);
	audio_device_watch();
	CHECK(closes == 2 && opens == 3);

	/* the headset gone and no other output: silent, the clock keeps the
	voices going; an output later plays again */
	output_count = 0;
	audio_device_watch();
	CHECK(!audio_stream && silent_clocks == 1);
	output_count = 1;
	audio_device_watch();
	CHECK(audio_stream && audio_device == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);

	/* the console's own output: never touched */
	audio_stream = NULL;
	audio_console_output = TRUE;
	opens = 0;
	audio_device_watch();
	CHECK(!audio_stream && !opens);
	printf("ok\n");
	return 0;
}
"""


def test_the_output_lost_and_found(tmp_path):
    cc = shutil.which("clang") or shutil.which("cc") or shutil.which("gcc")
    if not cc:
        pytest.skip("no C compiler")
    functions = "".join(function(MIXER, name) + "\n" for name in (
        "audio_device_is_named", "audio_device_listed", "audio_device_named", "audio_stream_open", "audio_device_watch"))
    source = tmp_path / "output.c"
    source.write_text(HARNESS.replace("@FUNCTIONS@", functions))
    binary = tmp_path / "output"
    subprocess.run([cc, "-std=c99", "-Wall", "-Werror", "-o", str(binary), str(source)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    assert result.returncode == 0 and result.stdout.strip() == "ok", result.stdout


def test_it_is_looked_for_on_the_games_thread_once_a_second():
    work = function(MIXER, "DirectSoundDoWork")
    assert "audio_started && now - watched_at >= 1000" in work
    assert "audio_device_watch();" in work
    # (the silent clock mixes only while there is no stream)
    assert "if (!audio_stream)" in function(MIXER, "silent_clock_thread")
