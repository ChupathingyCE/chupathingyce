"""Halo 2 animations stored with codec 2 are decoded (#4827).

Codec 2 is Halo 2's _uncompressed_animated_data_codec (Kirk's
kirklandsig/halo2-decompiled 3768648, src/animation/animation_node_sampling.cpp:30 and
its codec table's entry at :44-47). Its decoders
(src/animation/animation_uncompressed_decoders.cpp:12-37, retail 0x2c4d60, 0x2c4da0
and 0x2c4de0) read, for channel c and frame f of the block's header
(include/animation_channel_decoders.h:33-46):

    rotation     the 4 floats at 0x20 + rotation_stride (0x14) x c + 16 f
    translation  the 3 floats at translation_offset (0x0C)
                 + translation_stride (0x18) x c + 12 f
    scale        the float at scale_offset (0x10) + scale_stride (0x1C) x c + 4 f

as they are: no normalizing, and the same decoders for a whole frame and
between frames. Both of our decoders (port/common/ark/titles/h2_animation.c
codec_decode_port, and port/linux/game/halo2/h2_objanim.c codec_decode for
the devices) are compiled here from the source and run on blocks.

No shipped Halo 2 map stores an animation with codec 2 (the Xbox maps and
their downloadable maps, all of MCC's, and MCC Workshop mods were read for
this). Codec 8 (_blend_screen_codec) has the same layout, and its
whole-frame decoders read the same places (Kirk's
src/animation/animation_channel_decoders.cpp:142-163, 0x28c710 and 0x28c750, and
uncompressed_scale_sample itself), so the map test takes a real codec 8
block, marks it codec 2 in memory and checks the decode against the stored
floats and a few values written down from Kirk's reading. It needs Lockout
(~/halo-maps, or HALO_MAP_ROOT) and skips without it.

    python3 -m pytest tools/test_h2_codec_uncompressed.py
"""
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
ANIMATION = ROOT / "port" / "common" / "ark" / "titles" / "h2_animation.c"
OBJANIM = ROOT / "port" / "linux" / "game" / "halo2" / "h2_objanim.c"
sys.path.insert(0, str(Path(__file__).resolve().parent))

MAP_ROOT = Path(os.environ.get("HALO_MAP_ROOT", Path.home() / "halo-maps"))
LOCKOUTS = [MAP_ROOT / "maps_halo2_xbox" / "lockout.map", MAP_ROOT / "maps_halo2_mcc" / "lockout.map"]

MAXIMUM_NODES = 96


def function(source, name):
    match = re.search(r"^H2_ALIGN static [a-z][^;\n(]*\b" + name + r"\((?:[^;{]*?)\)\s*\n\{", source, re.M | re.S)
    assert match, name
    return source[match.start():source.index("\n}\n", match.end()) + 3]


def structure(source, name):
    start = source.index("struct " + name + "\n{")
    return source[start:source.index("\n};\n", start) + 4]


PRELUDE = r"""
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define H2_ALIGN
#define TRUE 1
#define FALSE 0
#define NONE (-1)
typedef int boolean;
enum { H2_ANIMATION_MAXIMUM_NODES = 96 };
struct h2_animation_pose { float rotation[4]; float translation[3]; float scale; };
"""

# (each harness: argv block file, flags file, flag size, graph nodes, frames;
# prints "ok" or "refused", then each frame's nodes: set bits, rotation,
# translation, scale)
ANIMATION_MAIN = r"""
int main(int argc, char **argv)
{
	static unsigned char block[1 << 20], flags[64];
	static struct h2_animation_pose poses[512 * H2_ANIMATION_MAXIMUM_NODES];
	static unsigned char sets[H2_ANIMATION_MAXIMUM_NODES + 1];
	short map[H2_ANIMATION_MAXIMUM_NODES];
	struct decoded out;
	FILE *f;
	unsigned long size, flag_size = strtoul(argv[3], NULL, 10);
	long nodes = atol(argv[4]), frames = atol(argv[5]), i, n;

	f = fopen(argv[1], "rb");
	size = (unsigned long)fread(block, 1, sizeof(block), f);
	fclose(f);
	f = fopen(argv[2], "rb");
	fread(flags, 1, sizeof(flags), f);
	fclose(f);
	for (i = 0; i < H2_ANIMATION_MAXIMUM_NODES; i++)
		map[i] = (short)i;
	memset(&out, 0, sizeof(out));
	out.poses = poses;
	out.sets = sets;
	out.node_count = (short)nodes;
	out.frame_count = (short)frames;
	if (!codec_decode_port(&out, block, size, flags, flag_size, nodes, map, NULL))
	{
		printf("refused\n");
		return 0;
	}
	printf("ok\n");
	for (i = 0; i < frames; i++)
		for (n = 0; n < nodes; n++)
		{
			struct h2_animation_pose const *p = &poses[i * nodes + n];

			printf("%ld %ld %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", i, n, sets[n], p->rotation[0], p->rotation[1], p->rotation[2],
				p->rotation[3], p->translation[0], p->translation[1], p->translation[2], p->scale);
		}
	return 0;
}
"""

OBJANIM_MAIN = r"""
int main(int argc, char **argv)
{
	static unsigned char block[1 << 20], flags[64];
	static struct pose poses[512 * 64];
	static unsigned char sets[65];
	short map[64], codec = -1;
	FILE *f;
	unsigned long size;
	int flag_size = atoi(argv[3]);
	long nodes = atol(argv[4]), frames = atol(argv[5]), i, n;

	f = fopen(argv[1], "rb");
	size = (unsigned long)fread(block, 1, sizeof(block), f);
	fclose(f);
	f = fopen(argv[2], "rb");
	fread(flags, 1, sizeof(flags), f);
	fclose(f);
	for (i = 0; i < 64; i++)
		map[i] = (short)i;
	if (!codec_decode(poses, sets, (short)frames, (short)nodes, block, size, flags, flag_size, nodes, map, &codec))
	{
		printf("refused\n");
		return 0;
	}
	printf("ok\n");
	for (i = 0; i < frames; i++)
		for (n = 0; n < nodes; n++)
		{
			struct pose const *p = &poses[i * nodes + n];

			printf("%ld %ld %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", i, n, sets[n], p->rotation[0], p->rotation[1], p->rotation[2],
				p->rotation[3], p->translation[0], p->translation[1], p->translation[2], p->scale);
		}
	return 0;
}
"""


def animation_harness():
    s = ANIMATION.read_text(encoding="utf-8")
    parts = [PRELUDE, structure(s, "decoded")]
    for name in ("read32", "read16", "readf", "quaternion_normalize", "quaternion_lerp", "flag_nodes",
                 "uncompressed_tracks_fit", "codec_decode_port"):
        parts.append(function(s, name))
    return "\n".join(parts) + ANIMATION_MAIN


def objanim_harness():
    s = OBJANIM.read_text(encoding="utf-8")
    parts = [PRELUDE, structure(s, "pose")]
    for name in ("read32", "read16", "readf", "h2q_normalize", "h2q_lerp", "flag_nodes", "uncompressed_tracks_fit",
                 "codec_decode"):
        parts.append(function(s, name))
    return "\n".join(parts) + OBJANIM_MAIN


@pytest.fixture(scope="module")
def decoders(tmp_path_factory):
    compiler = shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")
    if not compiler:
        pytest.skip("no C compiler")
    folder = tmp_path_factory.mktemp("codec2")
    built = {}
    for name, source in (("animation", animation_harness()), ("objanim", objanim_harness())):
        (folder / f"{name}.c").write_text(source, encoding="utf-8")
        subprocess.run([compiler, "-std=c99", "-Wall", "-Wno-unused-function", "-Wno-unused-result", "-o", str(folder / name),
                        str(folder / f"{name}.c"), "-lm"], check=True, capture_output=True, text=True)
        built[name] = folder / name
    return folder, built


def run(decoders, which, block, flags, flag_size, nodes, frames):
    folder, built = decoders
    (folder / "block").write_bytes(block)
    (folder / "flags").write_bytes(flags)
    text = subprocess.run([str(built[which]), str(folder / "block"), str(folder / "flags"), str(flag_size), str(nodes),
                           str(frames)], check=True, capture_output=True, text=True).stdout.split("\n")
    if text[0] != "ok":
        return None
    poses = {}
    for line in text[1:]:
        if line:
            v = line.split()
            poses[(int(v[0]), int(v[1]))] = (int(v[2]), [float(x) for x in v[3:7]], [float(x) for x in v[7:10]], float(v[10]))
    return poses


def kirk_read(block, frame, rotation=None, translation=None, scale=None):
    """Kirk's three decoders on a codec 2 header: the stored floats of a channel at a frame"""
    toff, soff, rs, ts, ss = struct.unpack_from("<5I", block, 12)
    if rotation is not None:
        return list(struct.unpack_from("<4f", block, 0x20 + rs * rotation + 16 * frame))
    if translation is not None:
        return list(struct.unpack_from("<3f", block, toff + ts * translation + 12 * frame))
    return struct.unpack_from("<f", block, soff + ss * scale + 4 * frame)[0]


def made_block(frames, rotations, translations, scales, pad=(0, 0, 0)):
    """a codec 2 block: each channel's track padded (pad bytes) past its frames,
    to show the strides are the header's"""
    rs, ts, ss = 16 * frames + pad[0], 12 * frames + pad[1], 4 * frames + pad[2]
    toff = 0x20 + rs * len(rotations)
    soff = toff + ts * len(translations)
    head = struct.pack("<4B8x5I", 2, len(rotations), len(translations), len(scales), toff, soff, rs, ts, ss)
    body = bytearray(soff + ss * len(scales) - 0x20)
    for c, track in enumerate(rotations):
        for f, q in enumerate(track):
            struct.pack_into("<4f", body, rs * c + 16 * f, *q)
    for c, track in enumerate(translations):
        for f, t in enumerate(track):
            struct.pack_into("<3f", body, toff - 0x20 + ts * c + 12 * f, *t)
    for c, track in enumerate(scales):
        for f, v in enumerate(track):
            struct.pack_into("<f", body, soff - 0x20 + ss * c + 4 * f, v)
    return head + bytes(body)


def flag_sets(size, rotated, translated, scaled):
    out = bytearray(3 * size)
    for k, nodes in enumerate((rotated, translated, scaled)):
        for n in nodes:
            out[k * size + n // 8] |= 1 << (n % 8)
    return bytes(out)


# ---------- the source: both decoders read codec 2


def test_both_decoders_take_codec_2():
    for path, name in ((ANIMATION, "codec_decode_port"), (OBJANIM, "codec_decode")):
        body = function(path.read_text(encoding="utf-8"), name)
        assert "if (codec == 2)" in body, path.name
        # (the header's strides, not frames x size)
        for at in ("read32(d + 20)", "read32(d + 24)", "read32(d + 28)"):
            assert at in body, (path.name, at)


# ---------- a made block


@pytest.mark.parametrize("which", ["animation", "objanim"])
def test_a_made_block_reads_by_its_strides(decoders, which):
    frames = 3
    # (a quaternion not of length one stays as it is: Halo 2 does not normalize them)
    rotations = [[(0.1 * f, 0.2, 0.3, 0.5 + f) for f in range(frames)], [(0.0, 0.0, 0.6 * f, 0.8) for f in range(frames)]]
    translations = [[(1.0 + f, -2.0, 3.5 * f) for f in range(frames)]]
    scales = [[1.0 + 0.25 * f for f in range(frames)], [2.0 - f for f in range(frames)]]
    block = made_block(frames, rotations, translations, scales, pad=(16, 4, 8))
    flags = flag_sets(4, [1, 5], [5], [0, 7])
    poses = run(decoders, which, block, flags, 4, 8, frames)
    assert poses is not None
    for f in range(frames):
        for c, node in enumerate((1, 5)):
            assert poses[(f, node)][1] == pytest.approx(rotations[c][f], abs=1e-7)
        assert poses[(f, 5)][2] == pytest.approx(translations[0][f], abs=1e-7)
        assert poses[(f, 0)][3] == pytest.approx(scales[0][f])
        assert poses[(f, 7)][3] == pytest.approx(scales[1][f])
    assert poses[(0, 1)][0] == 1 and poses[(0, 5)][0] == 3 and poses[(0, 0)][0] == 4 and poses[(0, 7)][0] == 4
    assert poses[(0, 2)][0] == 0


@pytest.mark.parametrize("which", ["animation", "objanim"])
def test_a_block_too_short_for_its_tracks_is_refused(decoders, which):
    frames = 4
    block = made_block(frames, [[(0, 0, 0, 1)] * frames], [[(1, 2, 3)] * frames], [])
    flags = flag_sets(4, [0], [0], [])
    assert run(decoders, which, block, flags, 4, 4, frames) is not None
    assert run(decoders, which, block[:-1], flags, 4, 4, frames) is None
    # (a stride past the block)
    bad = bytearray(block)
    struct.pack_into("<I", bad, 0x14, 1 << 30)
    assert run(decoders, which, bytes(bad), flag_sets(4, [0, 1], [0], []), 4, 4, frames) is None


# ---------- a real block (Lockout's Master Chief first-person battle rifle aim)


def lockout_block():
    from h2_damage_table import Cache

    path = next((p for p in LOCKOUTS if p.exists()), None)
    if not path:
        pytest.skip("no Lockout (Halo 2 Xbox or MCC) in the maps folder")
    cache = Cache(str(path))
    graph = cache.find("jmad", "objects\\characters\\masterchief\\fp\\weapons\\rifle\\fp_battle_rifle\\fp_battle_rifle")
    nodes, _ = cache.block(graph.address + 0x0C)
    count, animations = cache.block(graph.address + 0x2C)
    size = 0x60 if cache.kind == "mcc" else 0x6C
    entry = next(animations + size * i for i in range(count)
                 if cache.string(cache.r32(animations + size * i)) == "first_person:pitch_and_turn")
    frames = cache.r16(entry + 0x14)

    def byte(address):
        c, o = cache.at(address, 1)
        return c.data[o]

    if cache.kind == "mcc":
        whole, address = cache.r32(entry + 0x28), cache.r32(entry + 0x2C)
        static_flags, animated_flags = byte(entry + 0x30), byte(entry + 0x31)
        static, animated = cache.r16(entry + 0x36) & 0xFFFF, cache.r32(entry + 0x3C)
        c, o = cache.at(address, whole)
        data = c.data[o:o + whole]
    else:
        at = entry + 0x0C
        static_flags, animated_flags = byte(at + 0x30), byte(at + 0x31)
        movement = cache.r16(at + 0x32) & 0xFFFF
        static, animated = cache.r16(at + 0x36) & 0xFFFF, cache.r32(at + 0x3C)
        whole = static + animated + static_flags + animated_flags + movement
        groups_count, groups = cache.block(graph.address + 0xAC)
        group = groups + 0x14 * cache.r32(entry + 0x24)
        reference = cache.r32(group + 8)
        names = {0: path.name, 1: "mainmenu.map", 2: "shared.map", 3: "single_player_shared.map"}
        raw = (path.parent / names[reference >> 30]).read_bytes()
        start = (reference & 0x3FFFFFFF) + cache.r32(entry + 0x28)
        data = raw[start:start + whole]
    block = data[static:static + animated]
    flags = data[static + animated + static_flags:static + animated + static_flags + animated_flags]
    return block, flags, animated_flags // 3, nodes, frames


# (Kirk's reading of the block - the floats at his decoders' offsets -
# written down: frame, channel, value; the same on the Xbox's Lockout and MCC's)
KNOWN_ROTATIONS = [
    (0, 0, (0.01844322495162487, 0.0028406023047864437, -0.01971002295613289, -0.9996315836906433)),
    (8, 3, (7.323858426389052e-07, 2.5179639351335936e-07, 1.3534375966628431e-06, -1.0)),
]


@pytest.mark.parametrize("which", ["animation", "objanim"])
def test_a_real_block_marked_codec_2(decoders, which):
    block, flags, flag_size, nodes, frames = lockout_block()
    assert block[0] == 8 and frames == 9
    assert struct.unpack_from("<5I", block, 12) == (1472, 1904, 144, 108, 36)
    if which == "objanim" and nodes > 64:
        pytest.skip("more nodes than the devices' decoder takes")
    as_2 = bytes([2]) + block[1:]
    poses = run(decoders, which, as_2, flags, flag_size, nodes, frames)
    assert poses is not None
    rotated = [n for n in range(nodes) if flags[n // 8] & (1 << (n % 8))]
    translated = [n for n in range(nodes) if flags[flag_size + n // 8] & (1 << (n % 8))]
    assert (len(rotated), len(translated)) == (block[1], block[2]) == (10, 4)
    for f in range(frames):
        for c, n in enumerate(rotated):
            assert poses[(f, n)][1] == pytest.approx(kirk_read(as_2, f, rotation=c), abs=1e-7)
        for c, n in enumerate(translated):
            assert poses[(f, n)][2] == pytest.approx(kirk_read(as_2, f, translation=c), abs=1e-7)
    for f, c, q in KNOWN_ROTATIONS:
        assert poses[(f, rotated[c])][1] == pytest.approx(q, abs=1e-7)
    # (codec 8's whole frames are the same floats, normalized by this decoder)
    as_8 = run(decoders, which, block, flags, flag_size, nodes, frames)
    for f in range(frames):
        for n in rotated:
            assert as_8[(f, n)][1] == pytest.approx(poses[(f, n)][1], abs=1e-5)
        for n in translated:
            assert as_8[(f, n)][2] == pytest.approx(poses[(f, n)][2], abs=1e-7)
