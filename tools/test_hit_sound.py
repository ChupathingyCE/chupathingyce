"""The hit tone where a map has no ting (port/linux/game/hit_sound.c, #2038).

- An Ogg Vorbis file is decoded only as far as the tone's first seconds
  (hit_sound_ogg_mono over ce_vorbis_edges), so a long file, or the start of
  one, gives the tone: built here with content_vorbis.c and run on the test
  streams in tools/tests/vorbis.
- The tone is read as the map loads and after a settings change, never at a
  hit, and goes with its map.
- The ting is the resource sound\\sfx\\impulse\\ting\\ting (the path itself:
  port/linux/tests/hit_sound_test.c, in tools/test_c_units.py).
- With nothing loaded (a debug build started by init.txt's map_name lets go
  of the old map before any map loaded), letting go of the tone, twice or
  more, frees nothing: the engine's free halts on a null pointer (#2056).
"""

import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
GAME = ROOT / "port" / "linux" / "game"
VORBIS = ROOT / "tools" / "tests" / "vorbis"

HARNESS = r"""
#define HIT_SOUND_VORBIS
#include "hit_sound_decode.h"
#include <stdio.h>

int main(int argc, char **argv)
{
    static unsigned char data[1 << 20];
    static short out[HIT_SOUND_MAXIMUM_SOURCE_FRAMES];
    FILE *file = fopen(argv[1], "rb");
    long size = file ? (long)fread(data, 1, sizeof(data), file) : 0;
    long keep = argc > 2 ? atol(argv[2]) : size;
    int rate = 0;
    long frames;

    if (file)
        fclose(file);
    if (keep > size)
        keep = size;
    frames = hit_sound_ogg_mono(data, (unsigned long)keep, out, HIT_SOUND_MAXIMUM_SOURCE_FRAMES, &rate);
    printf("%ld %d\n", frames, rate);
    return 0;
}
"""


def compiler():
    for name in ("clang", "cc", "gcc"):
        if shutil.which(name):
            return shutil.which(name)
    return None


@pytest.fixture(scope="module")
def harness(tmp_path_factory):
    cc = compiler()
    if not cc:
        pytest.skip("no C compiler")
    folder = tmp_path_factory.mktemp("hit_sound")
    (folder / "harness.c").write_text(HARNESS)
    binary = folder / "harness"
    build = subprocess.run([cc, "-O1", "-DHALO_CUSTOM_EDITION", "-DHALO_MCC=0", "-I", str(GAME),
                            "-I", str(ROOT / "port" / "third_party" / "stb"), str(GAME / "content_vorbis.c"),
                            str(GAME / "content_audio.c"), str(folder / "harness.c"), "-o", str(binary), "-lm"],
                           capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    return binary


def decode(harness, name, keep=None):
    arguments = [str(harness), str(VORBIS / name)] + ([str(keep)] if keep is not None else [])
    frames, rate = subprocess.run(arguments, capture_output=True, text=True, check=True).stdout.split()
    return int(frames), int(rate)


@pytest.mark.parametrize("name", ["noise-22k.ogg", "tone-noise-44k.ogg"])
def test_ogg_tone_decoded(harness, name):
    frames, rate = decode(harness, name)
    assert rate in (22050, 44100)
    assert 0 < frames <= rate * 2


def test_ogg_start_of_a_long_file(harness):
    # (what was read of a long file: its start, cut anywhere past its headers)
    whole, rate = decode(harness, "tone-noise-44k.ogg")
    size = (VORBIS / "tone-noise-44k.ogg").stat().st_size
    part, part_rate = decode(harness, "tone-noise-44k.ogg", size * 3 // 4)
    assert part_rate == rate and 0 < part <= whole


def test_not_ogg_is_refused(harness, tmp_path):
    (tmp_path / "x.ogg").write_bytes(b"OggS" + b"\0" * 200)
    frames, rate = subprocess.run([str(harness), str(tmp_path / "x.ogg")], capture_output=True, text=True,
                                  check=True).stdout.split()
    assert (int(frames), int(rate)) == (0, 0)


def body(text, start):
    """a function's body, from its definition (a declaration ends with ";")"""
    at = next(index for index in range(len(text)) if text.startswith(start, index)
              and text[index:text.index("\n", index)].rstrip()[-1:] != ";")
    return text[at:text.index("\n}\n", at)]


def test_ogg_decodes_only_the_start():
    source = (GAME / "hit_sound.c").read_text()
    assert "hit_sound_ogg_mono(" in body(source, "static boolean tone_make(")
    assert "ce_vorbis_decode" not in source
    # (no more of the player's file read than the tone needs; no size refused)
    loader = body(source, "static boolean file_load(")
    assert "size = HIT_SOUND_FILE_READ_BYTES;" in loader
    assert "HIT_SOUND_MAXIMUM_BYTES" not in loader


def test_read_at_map_load_never_at_a_hit():
    source = (GAME / "hit_sound.c").read_text()
    play = body(source, "void hit_sound_play(void)")
    for reader in ("tone_read(", "ting_load(", "file_load(", "config_changes("):
        assert reader not in play, reader
    assert "tone_read();" in body(source, "void hit_sound_map_loaded(")
    assert "tone_forget();" in body(source, "void hit_sound_map_unloaded(")
    sounds = (ROOT / "source" / "game" / "game_engine_multiplayer_sounds.c").read_text()
    assert ("hit_sound_map_loaded(game_engine_multiplayer_sound_exists(_multiplayer_sound_ting));"
            in body(sounds, "void game_engine_intialize_queued_sounds("))
    assert "hit_sound_update();" in body(sounds, "void game_engine_update_multiplayer_sound(")
    engine = (ROOT / "source" / "game" / "game_engine.c").read_text()
    assert "hit_sound_map_unloaded();" in body(engine, "void game_engine_dispose_from_old_map(")


# The tone's life with nothing loaded (#2056): hit_sound.c itself, built on
# stand-ins for the engine whose free halts on a null pointer, as the
# engine's debug_free does (cseries.h maps free to it in every build).
LIFE_STUBS = {
    "cseries.h": r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char boolean;
#define TRUE 1
#define FALSE 0
#define PIN(n, floor, ceiling) ((n) < (floor) ? (floor) : (n) > (ceiling) ? (ceiling) : (n))
extern long life_live;
static inline void *life_malloc(size_t size)
{
    void *pointer = (malloc)(size);
    if (pointer)
        life_live++;
    return pointer;
}
static inline void life_free(void *pointer, int line)
{
    if (!pointer)
    {
        printf("free of a null pointer at hit_sound line %d\n", line);
        exit(3);
    }
    life_live--;
    (free)(pointer);
}
#define malloc(size) life_malloc(size)
#define free(pointer) life_free(pointer, __LINE__)
""",
    "cseries/cseries_windows.h": r"""
typedef FILE *HANDLE;
#define INVALID_HANDLE_VALUE ((HANDLE)NULL)
#define INVALID_FILE_SIZE 0xffffffffUL
#define INVALID_SET_FILE_POINTER 0xffffffffUL
#define GENERIC_READ 1
#define FILE_SHARE_READ 1
#define OPEN_EXISTING 3
#define FILE_BEGIN SEEK_SET
static inline HANDLE CreateFileA(const char *path, int access, int share, void *security, int how, int flags,
    void *template_file)
{
    (void)access; (void)share; (void)security; (void)how; (void)flags; (void)template_file;
    return fopen(path, "rb");
}
static inline unsigned long GetFileSize(HANDLE file, void *high)
{
    long size;
    (void)high;
    if (fseek(file, 0, SEEK_END))
        return INVALID_FILE_SIZE;
    size = ftell(file);
    return size < 0 ? INVALID_FILE_SIZE : (unsigned long)size;
}
static inline unsigned long SetFilePointer(HANDLE file, long offset, void *high, int how)
{
    (void)high;
    return fseek(file, offset, how) ? INVALID_SET_FILE_POINTER : (unsigned long)offset;
}
static inline int ReadFile(HANDLE file, void *buffer, unsigned long size, unsigned long *read, void *overlapped)
{
    (void)overlapped;
    *read = (unsigned long)fread(buffer, 1, size, file);
    return 1;
}
static inline int CloseHandle(HANDLE file)
{
    return file ? fclose(file) == 0 : 0;
}
""",
    "halo_map_families.h": r"""
boolean map_family_resource(char const *name, char *path, long size);
""",
}

LIFE_HARNESS = r"""
#include "cseries.h"
#include "../src/port_config.h"
#include "../src/port_folders.h"

void hit_sound_map_loaded(boolean map_has_ting);
void hit_sound_map_unloaded(void);
void hit_sound_update(void);
void hit_sound_play(void);

long life_live;
static int hit_sounds_on;
static const char *resource_path; /* sounds.map, or none */
static const char *sound_file = "";
static unsigned long changes;
static int submitted;

int config_boolean(const char *name) { return !strcmp(name, "audio.hit_sounds") && hit_sounds_on; }
double config_real(const char *name) { (void)name; return 1.0; }
const char *config_string(const char *name) { return !strcmp(name, "audio.hit_sound_file") ? sound_file : NULL; }
unsigned long config_changes(void) { return changes; }
const char *platform_folder(enum port_folder folder) { (void)folder; return "."; }
void platform_log(const char *format, ...) { (void)format; }
int posix_make_directory(const char *path) { (void)path; return 0; }
int port_folder_file(const char *folder, const char *value, char *path, unsigned long size)
{
    (void)folder;
    snprintf(path, size, "%s", value);
    return 1;
}
boolean map_family_resource(char const *name, char *path, long size)
{
    (void)name;
    if (!resource_path)
        return FALSE;
    snprintf(path, (size_t)size, "%s", resource_path);
    return TRUE;
}
static int voice;
void *dsound_voice_open(void) { return &voice; }
void dsound_voice_close(void *pointer) { (void)pointer; }
int dsound_voice_submit(void *pointer, const short *samples, unsigned long frames)
{
    (void)pointer;
    submitted += samples && frames;
    return 1;
}
unsigned long dsound_voice_queued(void *pointer) { (void)pointer; return 0; }
void dsound_voice_place(void *pointer, int mode, const float *position, float minimum_distance,
    float maximum_distance, float gain)
{
    (void)pointer; (void)mode; (void)position; (void)minimum_distance; (void)maximum_distance; (void)gain;
}

int main(int argc, char **argv)
{
    /* a debug build started by init.txt's map_name: the old map is let go
    before any map loaded, so before any tone was read */
    hit_sound_map_unloaded();
    hit_sound_map_unloaded();
    hit_sound_play();
    /* a map with its own ting: nothing read */
    hit_sound_map_loaded(TRUE);
    hit_sound_map_loaded(TRUE);
    hit_sound_map_unloaded();
    /* a map without one, hit sounds off, then on with nothing to read */
    hit_sound_map_loaded(FALSE);
    hit_sounds_on = 1;
    changes++;
    hit_sound_update();
    hit_sound_play();
    hit_sound_map_unloaded();
    hit_sound_map_unloaded();
    /* a sounds.map that is not one, and a sound file that is missing */
    resource_path = argv[1];
    sound_file = argv[2];
    hit_sound_map_loaded(FALSE);
    changes++;
    hit_sound_update();
    hit_sound_play();
    hit_sound_map_unloaded();
    hit_sound_map_unloaded();
    if (submitted || life_live)
        return printf("a tone from nothing: %d submitted, %ld live\n", submitted, life_live), 4;
    /* a real tone, then let go twice */
    sound_file = argc > 3 ? argv[3] : "";
    hit_sound_map_loaded(FALSE);
    hit_sound_play();
    hit_sound_map_unloaded();
    hit_sound_map_unloaded();
    hit_sound_play();
    printf("%d %ld\n", submitted, life_live);
    return 0;
}
"""


def test_nothing_loaded_lets_go_of_nothing(tmp_path):
    cc = compiler()
    if not cc:
        pytest.skip("no C compiler")
    stubs = tmp_path / "stubs"
    for name, text in LIFE_STUBS.items():
        (stubs / name).parent.mkdir(parents=True, exist_ok=True)
        (stubs / name).write_text(text)
    # (the game's own; not its include folder, whose stdio.h and the like are the engine's)
    shutil.copy(ROOT / "port" / "linux" / "include" / "halo_port_features.h", stubs)
    # (a copy, with the game's "../src/" headers beside it as in the tree)
    game, src = tmp_path / "game", tmp_path / "src"
    game.mkdir()
    src.mkdir()
    shutil.copy(GAME / "hit_sound.c", game)
    for header in ("port_config.h", "port_folders.h"):
        shutil.copy(ROOT / "port" / "linux" / "src" / header, src)
    (game / "life.c").write_text(LIFE_HARNESS)
    binary = tmp_path / "life"
    build = subprocess.run([cc, "-std=gnu11", "-Wall", "-Werror", "-Wno-unused-function", "-O1",
                            "-DHALO_CUSTOM_EDITION", "-DHALO_GAME_BROWSER", "-DHALO_MCC=0",
                            "-I", str(stubs), "-I", str(GAME), "-I", str(ROOT / "port" / "third_party" / "stb"),
                            str(game / "hit_sound.c"), str(game / "life.c"), str(GAME / "content_vorbis.c"),
                            str(GAME / "content_audio.c"), "-o", str(binary), "-lm"],
                           capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    (tmp_path / "sounds.map").write_bytes(b"\x07" * 64)
    run = subprocess.run([str(binary), str(tmp_path / "sounds.map"), str(tmp_path / "missing.wav"),
                          str(VORBIS / "noise-22k.ogg")], capture_output=True, text=True, cwd=tmp_path)
    assert run.returncode == 0, run.stdout + run.stderr
    submitted, live = run.stdout.split()
    assert (int(submitted), int(live)) == (1, 0)
