"""Halo 2's animation graphs (source/animations; docs/halo2-engine.md).

The graph reader (animation_graph_halo2.c), the animation cache
(animation_cache_halo2.c) and the 'jmad' records
(port/common/halo2/definitions/animation_definitions_halo2.h) are
compiled as the 64-bit builds compile them (tools/lp64_rewrite.py), with
tools/test_halo2_definitions.py's stand-ins for the game's headers and the
window. A map is loaded into the window through the window reader (MCC's
through its reader, the graphs read into Xbox-shaped copies), and for
every 'jmad' tag the harness prints its node, clip and mode counts, the sum
of its clips' frame counts, how many clips' bytes it reads (in the tag, or
from the map through the animation cache) and how many of those hold all
their parts, and the sum of the clips' average movement (K
animation_compute_average_movement).

A Python reference (tools/tag_diff.py's map readers, nothing of the
engine's) reads the same graphs from the map files and gives the same
numbers: each clip's data from the tag or from its resource's place in the
map or shared.map. It also checks that MCC's sorted blocks (modes, classes,
weapon types, their clips) are sorted by MCC's own string ids, as the
lookups' binary searches need.

Maps: Lockout from HALO_H2_XBOX_MAPS and HALO_H2_MCC_MAPS, and MCC's
01b_spacestation. Skipped without them. Nothing is written to the maps.
"""
import math
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import test_halo2_definitions as definitions  # noqa: E402

XBOX = os.environ.get("HALO_H2_XBOX_MAPS")
MCC = os.environ.get("HALO_H2_MCC_MAPS")

# the definitions' stand-ins, with MCC's tags placed in the window at their
# own addresses (as tools/test_halo2_engine_mcc.py places them)
MCC_RESERVE = r"""void *halo2_mcc_memory_reserve(unsigned int address, unsigned int size)
{
	unsigned long long page = (unsigned long long)getpagesize();
	unsigned long long first = (test_window_base + address) & ~(page - 1);
	unsigned long long end = (test_window_base + address + size + page - 1) & ~(page - 1);

	if ((address & 0xFFFF) || (size & 0xFFFF) || address < 0x10000 || address + (unsigned long long)size > 0x40000000ULL)
		return NULL;
	if (mmap((void *)first, end - first, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != (void *)first)
		return NULL;
	return (void *)(test_window_base + address);
}
void halo2_mcc_memory_release(void *allocation, unsigned int size)
{
	mmap(allocation, size, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
}
"""
PRELUDE = definitions.HARNESS[:definitions.HARNESS.index("int main(")]
PRELUDE = PRELUDE.replace(
    "void *halo2_mcc_memory_reserve(unsigned int address, unsigned int size) { (void)address; (void)size; return NULL; }\n"
    "void halo2_mcc_memory_release(void *allocation, unsigned int size) { (void)allocation; (void)size; }\n", MCC_RESERVE)
assert MCC_RESERVE in PRELUDE
HARNESS = PRELUDE + r"""
#include "main/main_halo2.h"
#include "animations/animation_graph_halo2.h"
#include "animations/animation_codecs_halo2.h"

static unsigned int test_seed = 1;
unsigned int *main_halo2_deterministic_seed(void) { return &test_seed; }
unsigned int *main_halo2_local_seed(void) { return &test_seed; }
unsigned int main_halo2_random(unsigned int *seed) { *seed = *seed * 1664525u + 1013904223u; return *seed >> 16; }

/* the clip at the reference's sample frames (tools/halo2_animation_reference.py
samples), from an identity pose, as frame, interpolate, node count and
eight reals a node */
static void write_poses(FILE *file, struct animation_graph_halo2 *graph, struct animation_halo2 *animation,
	struct animation_data_halo2 *clip, long clip_index)
{
	struct animation_orientation_halo2 pose[ANIMATION_HALO2_NODE_LIMIT];
	long last = animation->frame_count - 1, count = animation->node_count, s, n;
	real frames[5];
	int interpolate[5], samples = 3;

	frames[0] = 0.0f; interpolate[0] = 0;
	frames[1] = (real)(last / 2); interpolate[1] = 0;
	frames[2] = (real)last; interpolate[2] = 0;
	if (last > 0)
	{
		frames[3] = (real)((double)last * 0.37 + 0.01); interpolate[3] = 1;
		frames[4] = (real)(last - 0.5 > 0.0 ? last - 0.5 : 0.0); interpolate[4] = 1;
		samples = 5;
	}
	for (s = 0; s < samples; s++)
	{
		int header[3];

		for (n = 0; n < count; n++)
		{
			memset(&pose[n], 0, sizeof(pose[n]));
			pose[n].rotation.w = 1.0f;
			pose[n].scale = 1.0f;
		}
		animation_halo2_sample_clip_nodes(clip, frames[s], 1.0f, graph, animation, count, NULL, NULL, pose,
			interpolate[s] != 0, FALSE, 0.0f, 0.0f);
		memcpy(&header[0], &frames[s], 4);
		header[1] = (int)(interpolate[s] | (clip_index << 8));
		header[2] = (int)count;
		fwrite(header, 4, 3, file);
		fwrite(pose, sizeof(pose[0]), count, file);
	}
}

int main(int argc, char **argv)
{
	char path[1024];
	long at, tag_index, graphs = 0;
	void *reserved;

	FILE *poses = NULL;

	if (argc != 3 && argc != 4)
		return 2;
	if (argc == 4 && !(poses = fopen(argv[3], "wb")))
		return 4;
	reserved = mmap(NULL, 0x100000000ULL, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
	if (reserved == MAP_FAILED)
		return 3;
	test_window_base = (unsigned long long)reserved;
	snprintf(path, sizeof(path), "%s%s.map", argv[1], argv[2]);
	if (!physical_memory_halo2_reserve() || !physical_memory_halo2_begin_nested_heap())
		return 6;
	if (!cache_files_halo2_load_map(path))
	{
		printf("the window reader can't load it: %s\n", cache_files_halo2_error());
		return 5;
	}
	if (!animation_cache_halo2_initialize_for_new_map(FALSE))
	{
		printf("no animation cache\n");
		return 7;
	}
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, ANIMATION_GRAPH_HALO2_GROUP_TAG)) != NONE;)
	{
		struct animation_graph_halo2 *graph = animation_graph_halo2_get(tag_index);
		long i, frames = 0, read = 0, whole = 0;
		double movement = 0.0;

		if (!graph)
		{
			printf("graph %s missing\n", cache_files_halo2_tag_name(tag_index));
			continue;
		}
		graphs++;
		CHECK("its clips' block", tag_block_halo2_valid(&graph->animations, sizeof(struct animation_halo2)));
		if (poses)
		{
			/* a graph's poses follow NONE and its name */
			char const *name = cache_files_halo2_tag_name(tag_index);
			int length = -1;

			fwrite(&length, 4, 1, poses);
			length = (int)strlen(name);
			fwrite(&length, 4, 1, poses);
			fwrite(name, 1, length, poses);
		}
		for (i = 0; i < graph->animations.count; i++)
		{
			struct animation_halo2 *animation = animation_graph_halo2_animation(graph, i);
			struct animation_in_graph_halo2 id;
			struct animation_data_halo2 clip;

			if (!animation)
				continue;
			/* (each clip read in a tick of its own: the cache keeps a tick's
			blocks, and the map's clips are more than its 4 MB) */
			animation_cache_halo2_update();
			frames += animation->frame_count;
			id.graph_index = NONE;
			id.index = (short)i;
			if (animation_graph_halo2_codec_input(&clip, graph, id))
			{
				real_vector3d average;
				real turn;

				read++;
				whole++;
				animation_data_halo2_average_movement(&clip, &average, &turn);
				movement += fabs(average.i) + fabs(average.j) + fabs(average.k) + fabs(turn);
				if (poses)
					write_poses(poses, graph, animation, &clip, i);
			}
		}
		printf("graph %s nodes %ld clips %ld modes %ld frames %ld read %ld whole %ld movement %.6f\n",
			cache_files_halo2_tag_name(tag_index), (long)graph->nodes.count, (long)graph->animations.count,
			(long)graph->modes.count, frames, read, whole, movement);
	}
	{
		long reads, evictions;

		animation_cache_halo2_statistics(&reads, &evictions);
		printf("cache reads %ld evictions %ld\n", reads, evictions);
	}
	animation_cache_halo2_dispose_from_old_map();
	cache_files_halo2_dispose_map();
	physical_memory_halo2_end_nested_heap();
	physical_memory_halo2_release();
	if (poses)
		fclose(poses);
	printf("animation graphs %ld failures %d\n", graphs, failures);
	return failures ? 1 : 0;
}
"""


@pytest.fixture(scope="module")
def binary(tmp_path_factory):
    cc = shutil.which("clang") or shutil.which("cc")
    if not cc:
        pytest.skip("no C compiler")
    rewrite = definitions.rewrite
    directory = tmp_path_factory.mktemp("halo2_animation")
    copy = directory / "lp64"
    for path in sorted(definitions.DEFINITIONS.iterdir()):
        if path.suffix in (".c", ".h"):
            rewrite(path, copy / path.relative_to(ROOT))
    for path in sorted(definitions.HALO2.iterdir()):
        if path.suffix in (".h", ".inc"):
            rewrite(path, copy / path.relative_to(ROOT))
    for folder in (definitions.NATIVE, definitions.MCC, ROOT / "source/animations"):
        for path in sorted(folder.iterdir()):
            if path.suffix in (".c", ".h", ".inc"):
                rewrite(path, copy / path.relative_to(ROOT))
    for name in ("cache_files_halo2.c", "cache_files_halo2.h", "physical_memory_map_halo2.c", "physical_memory_map_halo2.h",
                 "page_cache_halo2.c", "page_cache_halo2.h"):
        rewrite(definitions.CACHE / name, copy / "source/cache" / name)
    rewrite(ROOT / "source/main/main_halo2.h", copy / "source/main/main_halo2.h")
    (copy / "port/third_party").symlink_to(ROOT / "port/third_party", target_is_directory=True)
    (directory / "cseries.h").write_text(definitions.CSERIES)
    (directory / "cseries_windows.h").write_text(definitions.CSERIES_WINDOWS)
    rewrite(Path("/dev/stdin"), directory / "tag_files/tag_groups.h", definitions.TAG_GROUPS)
    rewrite(Path("/dev/stdin"), directory / "math/real_math.h", definitions.REAL_MATH)
    harness = copy / "harness.c"
    rewrite(Path("/dev/stdin"), harness, HARNESS)
    sources = [harness, copy / "port/common/halo2/definitions/definitions_halo2.c",
               copy / "port/common/halo2/definitions/string_ids_halo2.c",
               copy / "source/cache/cache_files_halo2.c", copy / "source/cache/physical_memory_map_halo2.c",
               copy / "source/cache/page_cache_halo2.c",
               copy / "source/animations/animation_graph_halo2.c", copy / "source/animations/animation_cache_halo2.c",
               copy / "source/animations/animation_codecs_halo2.c",
               copy / "port/common/native/game/native_tags.c", copy / "port/common/native/game/native_pages.c",
               copy / "port/common/halo2/mcc/halo2_mcc_map.c", copy / "port/common/halo2/mcc/halo2_mcc_layouts.c",
               *sorted(definitions.ZLIB.glob("*.c"))]
    out = directory / "harness"
    subprocess.run([cc, "-std=gnu11", "-O1", "-w", "-DZ_PREFIX", "-DHALO_HALO2", "-DHALO_64BIT", "-I", str(directory),
                    "-I", str(copy / "source"), "-I", str(copy / "port/common/halo2/definitions"),
                    "-I", str(copy / "port/common/native/game"), "-I", str(definitions.ZLIB),
                    "-o", str(out), *(str(s) for s in sources), "-lm", "-lpthread"], check=True)
    return out


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def i32(b, o):
    return struct.unpack_from("<i", b, o)[0]


MOVEMENT = {1: 8, 2: 12, 3: 16}


def clip_average(data, sizes, frame_info_type, frame_count):
    """K animation_compute_average_movement, as |i|+|j|+|k|+|turn| (float32 sums)."""
    record = MOVEMENT.get(frame_info_type)
    if not record:
        return 0.0
    static_flags, animated_flags, _, _, static_size, _, animated_size = struct.unpack("<bbhhhii", sizes)
    base = static_size + animated_flags + animated_size + static_flags
    f32 = lambda v: struct.unpack("<f", struct.pack("<f", v))[0]
    total = [0.0, 0.0, 0.0, 0.0]
    for frame in range(frame_count):
        values = struct.unpack_from("<%df" % (record // 4), data, base + frame * record)
        if record == 8:
            values = (values[0], values[1], 0.0, 0.0)
        elif record == 12:
            values = (values[0], values[1], 0.0, values[2])
        total = [f32(a + b) for a, b in zip(total, values)]
    if frame_count - 1 > 0:
        total = [f32(t / (frame_count - 1.0)) for t in total[:3]] + [f32(total[3] / frame_count)]
    return sum(abs(t) for t in total)


def data_size(sizes):
    static_flags, animated_flags, movement, position, static_size, _, animated_size = struct.unpack("<bbhhhii", sizes)
    return static_size + animated_size + static_flags + animated_flags + movement + position


def reference(src, folder, xbox, name):
    """Per graph: nodes, clips, modes, frames, clips read, movement."""
    files = {}

    def resource_bytes(location, size):
        which = location >> 30
        file = [name, "mainmenu", "shared", "single_player_shared"][which]
        if file not in files:
            files[file] = Path(folder, file + ".map").read_bytes()
        offset = location & 0x3FFFFFFF
        return files[file][offset:offset + size]

    out = {}
    root_size, stride = (0xBC, 0x6C) if xbox else (0xAC, 0x60)
    for (group, tag), (s, address) in sorted(src.tags.items()):
        if group != "jmad" or not address:
            continue
        root = s.read(address, root_size)
        count, clips_at = u32(root, 0x2C), u32(root, 0x30)
        frames = read = 0
        movement = 0.0
        for i in range(count):
            e = s.read(clips_at + stride * i, stride)
            frame_info_type, frame_count = e[0x11], struct.unpack_from("<h", e, 0x14)[0]
            frames += frame_count
            sizes = e[0x3C:0x4C] if xbox else e[0x30:0x40]
            need = data_size(sizes)
            if xbox and e[0x16] & 0x10:
                index, offset = i32(e, 0x24), i32(e, 0x28)
                if not 0 <= index < u32(root, 0xAC):
                    continue
                r = s.read(u32(root, 0xB0) + 0x14 * index, 0x14)
                if offset < 0 or offset + need > i32(r, 4):
                    continue
                data = resource_bytes(u32(r, 8), i32(r, 4))[offset:offset + need]
            else:
                size, pointer = (i32(e, 0x34), u32(e, 0x38)) if xbox else (i32(e, 0x28), u32(e, 0x2C))
                if size < need:
                    continue
                data = s.read(pointer, need) if need else b""
            read += 1
            movement += clip_average(data, sizes, frame_info_type, frame_count)
        out[tag] = (u32(root, 0x0C), count, u32(root, 0x34), frames, read, movement)
    return out


def sorted_blocks_bad(src, xbox):
    """Blocks the lookups search must be sorted by their first long (MCC's ids)."""
    bad = []
    root_size = 0xBC if xbox else 0xAC
    for (group, tag), (s, address) in src.tags.items():
        if group != "jmad" or not address:
            continue
        root = s.read(address, root_size)

        def keys(count, at, stride):
            return [i32(s.read(at + stride * i, 4), 0) for i in range(count)]

        def check(where, count, at, stride):
            k = keys(count, at, stride)
            if k != sorted(k):
                bad.append((tag, where))

        check("modes", u32(root, 0x34), u32(root, 0x38), 0x14)
        for m in range(u32(root, 0x34)):
            mode = s.read(u32(root, 0x38) + 0x14 * m, 0x14)
            check("classes", u32(mode, 4), u32(mode, 8), 0x14)
            for c in range(u32(mode, 4)):
                cls = s.read(u32(mode, 8) + 0x14 * c, 0x14)
                check("types", u32(cls, 4), u32(cls, 8), 0x34)
                for t in range(u32(cls, 4)):
                    wt = s.read(u32(cls, 8) + 0x34 * t, 0x34)
                    check("clips", u32(wt, 4), u32(wt, 8), 8)
                    check("overlays", u32(wt, 0xC), u32(wt, 0x10), 8)
    return bad


CASES = [("xbox", "lockout"), ("mcc", "lockout"), ("mcc", "01b_spacestation")]


def test_animation_compiles(binary):
    assert binary.exists()


@pytest.mark.parametrize("kind,name", CASES)
def test_every_graph_reads(binary, kind, name):
    folder = XBOX if kind == "xbox" else MCC
    if not folder:
        pytest.skip(f"HALO_H2_{kind.upper()}_MAPS is not set")
    folder = str(Path(folder)) + "/"
    if not os.path.exists(folder + name + ".map"):
        pytest.skip(f"no {name}.map")
    from tag_diff import H2Mcc, H2Xbox
    src = H2Xbox(folder, name) if kind == "xbox" else H2Mcc(folder, name)
    want = reference(src, folder, kind == "xbox", name)
    result = subprocess.run([str(binary), folder, name], capture_output=True, text=True, timeout=600)
    assert result.returncode == 0, result.stdout[-4000:] + result.stderr[-2000:]
    got = {}
    for line in result.stdout.splitlines():
        if line.startswith("graph ") and " nodes " in line:
            tag, rest = line[6:].rsplit(" nodes ", 1)
            w = ("nodes " + rest).split()
            v = dict(zip(w[0::2], w[1::2]))
            got[tag] = (int(v["nodes"]), int(v["clips"]), int(v["modes"]), int(v["frames"]), int(v["read"]),
                        float(v["movement"]), int(v["whole"]))
    assert "animation graphs" in result.stdout and " failures 0" in result.stdout
    assert want and set(got) == set(want)
    for tag, (nodes, clips, modes, frames, read, movement) in want.items():
        g = got[tag]
        assert g[:5] == (nodes, clips, modes, frames, read), tag
        assert math.isclose(g[5], movement, rel_tol=1e-4, abs_tol=1e-4), tag
        assert read == clips, tag  # every clip's bytes read, all its parts in them
    assert sum(w[1] for w in want.values()) > 1000


@pytest.mark.parametrize("name", ["lockout", "01b_spacestation"])
def test_mcc_sorted_by_its_own_ids(name):
    if not MCC:
        pytest.skip("HALO_H2_MCC_MAPS is not set")
    from tag_diff import H2Mcc
    assert sorted_blocks_bad(H2Mcc(MCC, name), False) == []


def clips(src, folder, xbox, name):
    """Every graph's clips as the map stores them: (graph, index, entry, sizes, data, graph nodes)."""
    files = {}

    def resource_bytes(location, size):
        which = location >> 30
        file = [name, "mainmenu", "shared", "single_player_shared"][which]
        if file not in files:
            files[file] = Path(folder, file + ".map").read_bytes()
        offset = location & 0x3FFFFFFF
        return files[file][offset:offset + size]

    root_size, stride = (0xBC, 0x6C) if xbox else (0xAC, 0x60)
    for (group, tag), (s, address) in sorted(src.tags.items()):
        if group != "jmad" or not address:
            continue
        root = s.read(address, root_size)
        nodes = []
        for n in range(u32(root, 0x0C)):
            node = s.read(u32(root, 0x10) + 0x20 * n, 0x20)
            nodes.append(struct.unpack_from("<3h", node, 4))
        count, clips_at = u32(root, 0x2C), u32(root, 0x30)
        for i in range(count):
            e = s.read(clips_at + stride * i, stride)
            sizes = e[0x3C:0x4C] if xbox else e[0x30:0x40]
            need = data_size(sizes)
            if xbox and e[0x16] & 0x10:
                index, offset = i32(e, 0x24), i32(e, 0x28)
                r = s.read(u32(root, 0xB0) + 0x14 * index, 0x14)
                data = resource_bytes(u32(r, 8), i32(r, 4))[offset:offset + need]
            else:
                pointer = u32(e, 0x38) if xbox else u32(e, 0x2C)
                data = s.read(pointer, need) if need else b""
            at = 0x64 if xbox else 0x58
            parents = []
            for p in range(u32(e, at)):
                raw = s.read(u32(e, at + 4) + 0x1C * p, 0x1C)
                node, flags, a, b, c, d, x, y, z, scale = struct.unpack("<hH4h4f", raw)
                parents.append((node, flags, (a, b, c, d), (x, y, z), scale))
            yield tag, i, e, struct.unpack("<bbhhhii", sizes), data, nodes, parents


def read_poses(path):
    """The harness's poses: {graph: {clip: [(frame, interpolate, [8 reals a node])]}}"""
    out, graph = {}, None
    raw = Path(path).read_bytes()
    at = 0
    while at < len(raw):
        head = struct.unpack_from("<i", raw, at)[0]
        if head == -1:
            length = struct.unpack_from("<i", raw, at + 4)[0]
            graph = raw[at + 8:at + 8 + length].decode()
            out[graph] = {}
            at += 8 + length
            continue
        frame = struct.unpack_from("<f", raw, at)[0]
        flags, count = struct.unpack_from("<ii", raw, at + 4)
        values = struct.unpack_from("<%df" % (8 * count), raw, at + 12)
        out[graph].setdefault(flags >> 8, []).append((frame, bool(flags & 1), values))
        at += 12 + 32 * count
    return out


def close(a, b):
    return abs(a - b) <= 2e-4 + 2e-5 * abs(b)


@pytest.mark.parametrize("kind,name", CASES)
def test_every_clip_decodes(binary, tmp_path, kind, name):
    """Every clip's pose at five frames (whole and between) against the reference's decoders."""
    import halo2_animation_reference as reference_poses
    folder = XBOX if kind == "xbox" else MCC
    if not folder:
        pytest.skip(f"HALO_H2_{kind.upper()}_MAPS is not set")
    folder = str(Path(folder)) + "/"
    if not os.path.exists(folder + name + ".map"):
        pytest.skip(f"no {name}.map")
    from tag_diff import H2Mcc, H2Xbox
    src = H2Xbox(folder, name) if kind == "xbox" else H2Mcc(folder, name)
    out = tmp_path / "poses.bin"
    result = subprocess.run([str(binary), folder, name, str(out)], capture_output=True, text=True, timeout=900)
    assert result.returncode == 0, result.stdout[-4000:] + result.stderr[-2000:]
    got = read_poses(out)
    codecs, compared, past, bad = set(), 0, 0, []
    for tag, i, e, sizes, data, nodes, parents in clips(src, folder, kind == "xbox", name):
        samples = got[tag][i]
        clip_type, clip_nodes, frame_count = e[0x10], e[0x13], struct.unpack_from("<h", e, 0x14)[0]
        if sizes[4]:
            codecs.add(data[0])
        if sizes[6]:
            codecs.add(data[sizes[4]])
        assert len(samples) == len(reference_poses.samples(frame_count)), (tag, i)
        for frame, interpolate, values in samples:
            pose = reference_poses.identity(clip_nodes)
            past += reference_poses.sample_clip(data, sizes, clip_type, clip_nodes, frame_count, frame, interpolate, pose,
                                                nodes, parents)
            for n in range(clip_nodes):
                want = pose[n][0] + pose[n][1] + [pose[n][2]]
                have = values[8 * n:8 * n + 8]
                compared += 8
                if not all(close(h, w) for h, w in zip(have, want)):
                    bad.append((tag, i, frame, interpolate, n, have, want))
    assert not bad, f"{len(bad)} nodes differ, first {bad[:3]}"
    assert past == 0  # no whole frame past a rotation channel's last key (Kirk's decoder reads on there)
    assert compared > 1_000_000
    assert {1, 3, 4, 6, 8} <= codecs  # static, quantized, byte keyframes (both ways), blend screens
