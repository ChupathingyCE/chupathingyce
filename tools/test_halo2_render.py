"""Halo 2's native renderer, the parts that need no window
(port/common/halo2/render/README.md).

- The vertex layout table Kirk's device reads (vertex_layouts_halo2.inc,
  K g_vertex_stream_descriptor_table): 63 rows, each a layout number,
  then (input type, format) pairs, 0xfe for bytes skipped, 0xff at the end.
- With HALO_H2_XBOX_MAPS (the Xbox's Halo 2 maps), for each of the twelve
  maps the Xbox shipped with, every bitmap the texture cache loads
  (bitmaps_halo2.c):
  - has a format the device takes (K g_texture_hardware_format_table);
  - has full-size pixels whose location lies inside the map it names
    (the map's own, or shared.map or single_player_shared.map beside it);
  - has power-of-two sides if it has mipmaps, as the swizzled header's
    base-2 sides (K texture_cache_level_build_texture) need;
  - is no smaller than its levels' pixels add up to.
- The camera's visibility (visibility_halo2.c, K visibility_query_run): from
  fixed cameras on Lockout and Ascension, the built game's headless query
  (HALO_H2_ENGINE_VISIBILITY_CAMERAS) finds the same camera cluster and the
  same clusters, in the same order, as an independent Python walk of the
  portals (tools/halo2_visibility_reference.py).
- With HALO_H2_MCC_MAPS (MCC's maps, textures.dat beside them), every
  bitmap of MCC's Lockout and Ascension, read by the built game through its
  texture cache (HALO_H2_ENGINE_BITMAP_CHECK, bitmaps_halo2.c), against
  this file's own reading of the map, shared.map and textures.dat: the
  same elements with the tag's width, height, depth, type, format, flags
  and mipmaps; a device header of that format, size and levels, in MCC's
  layout (rows: D3DCOMMON_PORT_PC_LAYOUT; a linear one's rows its width
  apart: D3DCOMMON_PORT_TIGHT_ROWS); every one read, its pixels exactly the
  textures.dat entry's inflated bytes, which are exactly the tag's levels.
Skipped without the folders. Nothing is written to the map files."""
import os
import re
import struct
import subprocess
import zlib
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
AREA = ROOT / "port/common/halo2/render"
TAG_MEMORY = 0x80061000
NONE = -1
BITMAP = 0x6269746D  # 'bitm'
MAPS = ["ascension", "beavercreek", "burial_mounds", "coagulation", "colossus", "cyclotron", "foundation", "headlong",
        "lockout", "midship", "waterworks", "zanzibar"]
DEPENDENCIES = {1: "mainmenu.map", 2: "shared.map", 3: "single_player_shared.map"}
# K g_texture_hardware_format_table's swizzled row (bitmaps_halo2.c)
SWIZZLED = [0x19, 0x00, 0x01, 0x1A, None, None, 0x05, None, 0x02, 0x04, 0x07, 0x06,
            None, None, 0x0C, 0x0E, 0x0F, 0x0B, 0x0B, None, None, None, 0x28, 0x28]
LINEAR = [0x1F, 0x13, 0x1B, 0x20, None, None, 0x11, None, 0x10, 0x1D, 0x1E, 0x12,
          None, None, None, None, None, None, None, None, None, None, 0x17, 0x17]
BITS = [8, 8, 8, 16, 0, 0, 16, 0, 16, 16, 32, 32, 0, 0, 4, 8, 8, 8, 8, 0, 0, 0, 16, 16]
DXT = (14, 15, 16)
LINEAR_FLAG, CACHED_FLAG = 0x10, 0x200
CUBE, VOLUME = 2, 1


def maps_folder():
    folder = os.environ.get("HALO_H2_XBOX_MAPS")
    return Path(folder).expanduser() if folder else None


class Map:
    """the map's tag memory as the Xbox lays it out at 0x80061000"""

    def __init__(self, path):
        data = path.read_bytes()
        self.size = len(data)
        offset, size, trailing, memory = struct.unpack_from("<4I", data, 0x10)
        self.memory = bytearray(memory)
        self.memory[:size] = data[offset:offset + size]
        self.memory[memory - trailing:] = data[offset + size:offset + size + trailing]
        instances = struct.unpack_from("<I", self.memory, 8)[0]
        count = struct.unpack_from("<i", self.memory, 0x18)[0]
        self.tags = []
        for i in range(count):
            group, index, address, _ = struct.unpack_from("<IiIi", self.memory, instances - TAG_MEMORY + i * 0x10)
            self.tags.append((group, index, address))

    def u(self, fmt, address):
        return struct.unpack_from("<" + fmt, self.memory, address - TAG_MEMORY)[0]


def mipmap_count(width, height, depth, format, linear, maximum):
    """K bitmap_get_mipmap_count: the levels below full size the header
    names (DXT counts 4x4 blocks)"""
    result = 0
    if all(side > 0 and side & (side - 1) == 0 for side in (width, height, depth)) and not linear:
        largest = max(width // 4, height // 4, depth) if format in DXT else max(width, height, depth)
        result = largest.bit_length() - 1
    return min(result, maximum)


def level_bytes(width, height, depth, format, levels, faces):
    """the pixels of a bitmap's levels, each at least a 4x4 block for DXT"""
    total = 0
    for level in range(levels + 1):
        w, h, d = max(width >> level, 1), max(height >> level, 1), max(depth >> level, 1)
        if format in DXT:
            w, h = max(w, 4), max(h, 4)
        total += w * h * d * BITS[format] // 8
    return total * faces


def test_vertex_layout_table():
    text = (AREA / "vertex_layouts_halo2.inc").read_text()
    rows = re.findall(r"\{([^{}]*)\}", text)
    assert len(rows) == 63
    for number, row in enumerate(rows):
        values = [int(value, 0) for value in re.findall(r"0x[0-9a-fA-F]+|\d+", row)]
        assert values[0] == number, f"row {number} names layout {values[0]}"
        pairs = values[1:]
        assert 0xFF in pairs[::2], f"row {number} has no end"
        for kind, format in zip(pairs[::2], pairs[1::2]):
            if kind == 0xFF:
                break
            assert kind == 0xFE or kind < 32, f"row {number}: input type {kind}"
            assert kind == 0xFE or format < 18, f"row {number}: format {format}"


@pytest.mark.parametrize("name", MAPS)
def test_bitmaps_load(name):
    folder = maps_folder()
    if not folder or not (folder / f"{name}.map").exists():
        pytest.skip("no Xbox Halo 2 maps (HALO_H2_XBOX_MAPS)")
    game_map = Map(folder / f"{name}.map")
    sizes = {0: game_map.size}
    for number, file in DEPENDENCIES.items():
        if (folder / file).exists():
            sizes[number] = (folder / file).stat().st_size
    cached = 0
    for group, _, address in game_map.tags:
        if group != BITMAP or not address:
            continue
        count, elements = game_map.u("i", address + 0x44), game_map.u("I", address + 0x48)
        for i in range(count):
            at = elements + i * 0x74
            width, height, depth = game_map.u("h", at + 4), game_map.u("h", at + 6), game_map.u("b", at + 8)
            kind, format, flags = game_map.u("h", at + 0xA), game_map.u("h", at + 0xC), game_map.u("H", at + 0xE)
            mipmaps = game_map.u("h", at + 0x14)
            location, size = game_map.u("i", at + 0x1C), game_map.u("i", at + 0x34)
            if not flags & CACHED_FLAG or location == NONE or size <= 0:
                continue
            cached += 1
            where = f"{name} bitmap tag {address:08x} #{i}"
            table = LINEAR if flags & LINEAR_FLAG else SWIZZLED
            assert 0 <= format < len(table) and table[format] is not None, f"{where}: format {format}"
            source = (location >> 30) & 3
            offset = location & 0x3FFFFFFF
            assert source in sizes, f"{where}: its pixels are in {DEPENDENCIES.get(source)}, not here"
            assert offset + size <= sizes[source], f"{where}: pixels past the end of the file"
            if mipmaps and not flags & LINEAR_FLAG:
                for side in (width, height, depth):
                    assert side > 0 and side & (side - 1) == 0, f"{where}: {width}x{height}x{depth} with mipmaps"
            faces = 6 if kind == CUBE else 1
            assert size >= level_bytes(width, height, max(depth, 1), format,
                                       mipmap_count(width, height, max(depth, 1), format, flags & LINEAR_FLAG, mipmaps),
                                       faces), f"{where}: {size} bytes for {width}x{height}x{depth} format {format}, {mipmaps} mipmaps"
    assert cached > 0, f"{name}: no bitmap the cache loads"


# (map, position, forward, up, horizontal field of view): the Ark-vs-Native
# pairs' cameras (s7 cam1, cam2, cam3) and the same places turned around
CAMERAS = [
    ("lockout", (-8.992137, 1.025707, -9.580014), (0.695921, 0.718118, 0.0), (0.0, 0.0, 1.0), 1.22173),
    ("lockout", (-8.992137, 1.025707, -9.580014), (-0.718118, 0.695921, -0.15), (0.0, 0.0, 1.0), 1.22173),
    ("lockout", (-8.992137, 1.025707, -9.580014), (-0.695921, -0.718118, 0.0), (0.0, 0.0, 1.0), 1.22173),
    ("lockout", (-1.448, 0.0163, -9.6), (1.0, 0.0, 0.0), (0.0, 0.0, 1.0), 1.22173),
    ("ascension", (10.757103, -3.29073, -0.980154), (-0.999991, -0.00433, 0.0), (0.0, 0.0, 1.0), 1.22173),
    ("ascension", (10.757103, -3.29073, -0.980154), (0.999991, 0.00433, 0.0), (0.0, 0.0, 1.0), 1.22173),
]


def engine_binary():
    if os.environ.get("HALO_BINARY"):
        return Path(os.environ["HALO_BINARY"])
    return ROOT / "build" / ("macos" if sys.platform == "darwin" else "linux") / "chupathingy"


@pytest.mark.parametrize("name", sorted({camera[0] for camera in CAMERAS}))
def test_visibility_matches_reference(tmp_path, name):
    folder = maps_folder()
    if not folder or not (folder / f"{name}.map").exists():
        pytest.skip("no Xbox Halo 2 maps (HALO_H2_XBOX_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    sys.path.insert(0, str(ROOT / "tools"))
    import halo2_visibility_reference as reference

    cameras = [camera for camera in CAMERAS if camera[0] == name]
    files = []
    for number, (_, position, forward, up, fov) in enumerate(cameras):
        path = tmp_path / f"camera{number}.txt"
        path.write_text("\n".join(" ".join("%f" % v for v in row) for row in (position, forward, up, (fov,))) + "\n")
        files.append(str(path))
    home, saves, data = tmp_path / "home", tmp_path / "saves", tmp_path / "data"
    for place in (home, saves, data):
        place.mkdir()
    (data / "maps_halo2_xbox").symlink_to(folder, target_is_directory=True)
    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(home), "HALO_SAVE_ROOT": str(saves),
           "HALO_DATA_ROOT": str(data), "HALO_CONFIG_PATH": str(saves / "config.toml"), "HALO_UPDATE_AUTO": "false",
           "HALO_CRASH_REPORTS": "no", "HALO_DISCORD_APPLICATION": "", "HALO_NET_ONLINE": "false",
           "HALO_NET_LIST_GAMES": "false", "HALO_NET_REPORT_GAMES": "false", "HALO_NET_BROWSER": "",
           "HALO_NET_MAPS_URL": "", "HALO_NET_ALLOW_UPNP": "false", "HALO_DEDICATED_PUBLIC": "false",
           "SDL_VIDEO_DRIVER": "dummy", "SDL_AUDIO_DRIVER": "dummy", "HALO_H2_ENGINE": name,
           "HALO_H2_ENGINE_TICKS": "1", "HALO_H2_ENGINE_VISIBILITY_CAMERAS": ";".join(files)}
    result = subprocess.run([str(engine_binary())], env=env, capture_output=True, text=True, timeout=300)
    found = {}
    for line in (result.stdout + result.stderr).splitlines():
        match = re.search(r"visibility (\S+): view (\d+)x(\d+), camera cluster (-?\d+)[^,]*, \d+ clusters \(([\d ]*)\)", line)
        if match:
            found[match.group(1)] = (int(match.group(2)), int(match.group(3)), int(match.group(4)),
                                     [int(v) for v in match.group(5).split()])
    assert len(found) == len(cameras), (result.stdout + result.stderr)[-2000:]
    for path, (_, position, forward, up, fov) in zip(files, cameras):
        width, height, cluster, clusters = found[path]
        expected_cluster, expected, _ = reference.run(folder / f"{name}.map", position, forward, up, fov, width, height)
        assert cluster != -1 and expected_cluster == cluster, path
        assert clusters == expected, path


# ---------- MCC's bitmaps (cache version 13)

MCC_HEADER_SIZE = 0x380
MCC_BITMAP_ELEMENT = 0xA8
PC_LAYOUT, TIGHT_ROWS = 0x40000000, 0x04000000


class MccFile:
    """an MCC map file's image (its chunks inflated) and tag index"""

    def __init__(self, path):
        data = path.read_bytes()
        whole, self.index = struct.unpack_from("<I", data, 8)[0], struct.unpack_from("<I", data, 0x10)[0]
        self.base = struct.unpack_from("<I", data, 0x2D0)[0]
        if len(data) == whole:
            image = data
        else:
            image = bytearray(data[:MCC_HEADER_SIZE])
            table, chunks = struct.unpack_from("<II", data, 0x310)
            for k in range(chunks):
                stored, offset = struct.unpack_from("<iI", data, table + 8 * k)
                bytes_ = min(0x40000, whole - len(image))
                image += data[offset:offset - stored] if stored < 0 else zlib.decompressobj(-15).decompress(
                    data[offset + 2:offset + stored])[:bytes_]
            image = bytes(image)
        self.image = image
        count, entries = struct.unpack_from("<I", image, self.index + 0x18)[0], struct.unpack_from("<I", image, self.index + 8)[0]
        self.instances = [struct.unpack_from("<IIII", image, self.index + entries + 16 * k) for k in range(count)]

    def read(self, address, size):
        at = (address - self.base) % (1 << 32) + self.index
        assert self.index <= at and at + size <= len(self.image)
        return self.image[at:at + size]


def mcc_textures_entry(textures, offset, stored):
    """a textures.dat entry inflated: its chunk count, the chunks' sizes
    (negative: stored as is), then the chunks"""
    textures.seek(offset)
    data = textures.read(stored)
    count = struct.unpack_from("<I", data, 0)[0]
    sizes = struct.unpack_from("<%di" % count, data, 4)
    at, out = 4 + 4 * count, b""
    for size in sizes:
        out += data[at:at - size] if size < 0 else zlib.decompress(data[at:at + size])
        at += abs(size)
    return out


def mcc_bitmaps(folder, name):
    """(absolute index, element, width, height, depth, type, format, flags,
    mipmaps, pixels) of every bitmap of the map, its shared.map's for the
    tags it lists without data"""
    own, shared = MccFile(folder / f"{name}.map"), MccFile(folder / "shared.map")
    out = []
    with open(folder / "textures.dat", "rb") as textures:
        for index, (group, datum, address, size) in enumerate(own.instances):
            if group != BITMAP:
                continue
            file = own
            if not address:
                group2, datum2, address, size = shared.instances[index]
                file = shared
                if datum2 != datum or not address:
                    continue
            tag = file.read(address, 0x4C)
            count, elements = struct.unpack_from("<iI", tag, 0x44)
            for element in range(count):
                e = file.read(elements + element * MCC_BITMAP_ELEMENT, MCC_BITMAP_ELEMENT)
                width, height, depth, _, kind, format, flags = struct.unpack_from("<hhbBhhH", e, 4)
                mipmaps = struct.unpack_from("<h", e, 0x14)[0]
                location, stored = struct.unpack_from("<i", e, 0x38)[0], struct.unpack_from("<i", e, 0x50)[0]
                out.append((index, element, width, height, depth, kind, format, flags, mipmaps,
                            mcc_textures_entry(textures, location, stored)))
    return out


@pytest.mark.parametrize("name", ["lockout", "ascension"])
def test_mcc_bitmaps_read(tmp_path, name):
    folder = os.environ.get("HALO_H2_MCC_MAPS")
    folder = Path(folder).expanduser() if folder else None
    if not folder or not (folder / f"{name}.map").exists() or not (folder / "textures.dat").exists():
        pytest.skip("no MCC Halo 2 maps (HALO_H2_MCC_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    home, saves, data = tmp_path / "home", tmp_path / "saves", tmp_path / "data"
    for place in (home, saves, data):
        place.mkdir()
    (data / "maps_halo2_mcc").symlink_to(folder, target_is_directory=True)
    check = tmp_path / "bitmaps.txt"
    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(home), "HALO_SAVE_ROOT": str(saves),
           "HALO_DATA_ROOT": str(data), "HALO_CONFIG_PATH": str(saves / "config.toml"), "HALO_UPDATE_AUTO": "false",
           "HALO_CRASH_REPORTS": "no", "HALO_DISCORD_APPLICATION": "", "HALO_NET_ONLINE": "false",
           "HALO_NET_LIST_GAMES": "false", "HALO_NET_REPORT_GAMES": "false", "HALO_NET_BROWSER": "",
           "HALO_NET_MAPS_URL": "", "HALO_NET_ALLOW_UPNP": "false", "HALO_DEDICATED_PUBLIC": "false",
           "SDL_VIDEO_DRIVER": "dummy", "SDL_AUDIO_DRIVER": "dummy", "HALO_H2_ENGINE": "d:\\maps_halo2_mcc\\%s.map" % name, "HALO_H2_ENGINE_TICKS": "1",
           "HALO_H2_ENGINE_FRAMES": "1", "HALO_H2_ENGINE_BITMAP_CHECK": str(check)}
    result = subprocess.run([str(engine_binary())], env=env, capture_output=True, text=True, timeout=400)
    assert check.exists(), (result.stdout + result.stderr)[-2000:]
    lines = [line.split() for line in check.read_text().splitlines()]
    expected = mcc_bitmaps(folder, name)
    assert len(lines) == len(expected) and len(expected) > 1000
    for line, (index, element, width, height, depth, kind, format, flags, mipmaps, pixels) in zip(lines, expected):
        where = f"tag {index} bitmap {element}"
        assert [int(v) for v in line[:7]] == [index, element, width, height, depth, kind, format], where
        assert int(line[7], 16) == flags and int(line[8]) == mipmaps, where
        format_word, size_word, common = (int(v, 16) for v in line[9:12])
        linear = bool(flags & LINEAR_FLAG)
        assert (format_word >> 8) & 0xFF == (LINEAR if linear else SWIZZLED)[format], where
        # (a linear one: its width and height in the Size word; a tiled
        # one: its base-2 sides, cube flag and levels in the Format word)
        if linear:
            assert (size_word & 0xFFF) + 1 == width and ((size_word >> 12) & 0xFFF) + 1 == height, where
            assert common & TIGHT_ROWS and not common & PC_LAYOUT, where
        else:
            assert size_word == 0 and common & PC_LAYOUT and not common & TIGHT_ROWS, where
            assert 1 << ((format_word >> 20) & 15) == width and 1 << ((format_word >> 24) & 15) == height, where
            assert bool(format_word & 4) == (kind == CUBE), where
            assert (format_word >> 16) & 15 == mipmap_count(width, height, depth, format, False, mipmaps) + 1, where
        # (every one read, exactly the entry's pixels, which are the tag's levels)
        assert len(pixels) == level_bytes(width, height, depth, format, mipmaps, 6 if kind == CUBE else 1), where
        assert int(line[12]) == len(pixels) and int(line[13], 16) == zlib.crc32(pixels), where


FOG_MODE = re.compile(r"halo2 engine: fog mode: (\d+) of (\d+) parts, (\d+) passes")
DREW_BITMAPS = re.compile(r"(\d+) bitmaps read \((\d+) bytes, (\d+) failed\)")


def mcc_native_run(tmp_path, folder, name, camera, extra):
    home, saves, data = tmp_path / "home", tmp_path / "saves", tmp_path / "data"
    for place in (home, saves, data):
        place.mkdir(parents=True, exist_ok=True)
    link = data / "maps_halo2_mcc"
    if not link.exists():
        link.symlink_to(folder, target_is_directory=True)
    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(home), "HALO_SAVE_ROOT": str(saves),
           "HALO_DATA_ROOT": str(data), "HALO_CONFIG_PATH": str(saves / "config.toml"), "HALO_UPDATE_AUTO": "false",
           "HALO_CRASH_REPORTS": "no", "HALO_DISCORD_APPLICATION": "", "HALO_NET_ONLINE": "false",
           "HALO_NET_LIST_GAMES": "false", "HALO_NET_REPORT_GAMES": "false", "HALO_NET_BROWSER": "",
           "HALO_NET_MAPS_URL": "", "HALO_NET_ALLOW_UPNP": "false", "HALO_DEDICATED_PUBLIC": "false",
           "SDL_VIDEO_DRIVER": "dummy", "SDL_AUDIO_DRIVER": "dummy", "HALO_H2_ENGINE": "d:\\maps_halo2_mcc\\%s.map" % name,
           "HALO_H2_ENGINE_TICKS": "1", "HALO_H2_ENGINE_FRAMES": "2", "HALO_H2_ENGINE_CAMERA": str(camera),
           "HALO_H2_ENGINE_DEBUG": "16384"}
    if camera is None:
        # (the player's own view, with the HUD)
        del env["HALO_H2_ENGINE_CAMERA"]
    env.update(extra)
    result = subprocess.run([str(engine_binary())], env=env, capture_output=True, text=True, timeout=400)
    return result.stdout + result.stderr


def test_mcc_fog_mode_drawn(tmp_path):
    # (ours: MCC's fog-mode passes through our fog_planar program,
    # shaders_mcc_halo2_fog_planar_program; Lockout's cam1 draws the same
    # parts' fog passes as the Xbox map, 67 of 93, and none with
    # HALO_H2_ENGINE_FOG_MODE=0)
    folder = os.environ.get("HALO_H2_MCC_MAPS")
    folder = Path(folder).expanduser() if folder else None
    if not folder or not (folder / "lockout.map").exists():
        pytest.skip("no MCC Halo 2 maps (HALO_H2_MCC_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    camera = tmp_path / "camera.txt"
    camera.write_text("-8.992137 1.025707 -9.580014 0.695921 0.718118 0.0 0.0 0.0 1.0 1.22173\n")
    output = mcc_native_run(tmp_path / "on", folder, "lockout", camera, {})
    frames = [tuple(map(int, groups)) for groups in FOG_MODE.findall(output)]
    assert len(frames) == 2, output[-3000:]
    assert all(frame == (67, 93, 67) for frame in frames), frames
    output = mcc_native_run(tmp_path / "off", folder, "lockout", camera, {"HALO_H2_ENGINE_FOG_MODE": "0"})
    assert not any(int(groups[0]) for groups in FOG_MODE.findall(output))


def test_mcc_texture_cache_room(tmp_path):
    # (ours, a desktop limit: MCC's texture cache is 128 MB above the Xbox's
    # range, physical_memory_map_halo2.h; 01b's first hall reads about 80 MB
    # and none is refused)
    folder = os.environ.get("HALO_H2_MCC_MAPS")
    folder = Path(folder).expanduser() if folder else None
    if not folder or not (folder / "01b_spacestation.map").exists():
        pytest.skip("no MCC Halo 2 maps (HALO_H2_MCC_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    camera = tmp_path / "camera.txt"
    camera.write_text("60.491 -9.179 7.600 0.537 -0.843 0.0 0.0 0.0 1.0 1.22173\n")
    output = mcc_native_run(tmp_path, folder, "01b_spacestation", camera, {})
    found = DREW_BITMAPS.search(output)
    assert found, output[-3000:]
    read, size, failed = map(int, found.groups())
    assert read > 200 and size > 64 * 1024 * 1024 and failed == 0, found.group(0)
    assert "game state at 82d47000" in output


ILLUM_MODE = re.compile(r"halo2 engine: last mode before the lights: (\d+) of (\d+) parts, (\d+) passes")


def test_mcc_illum_mode_drawn(tmp_path):
    # (K render_view_passes draws _render_mode_last_before_lights, the
    # self-illumination, after the lightmap; MCC's passes there go through
    # our programs for each template, shaders_mcc_halo2_template_programs.
    # Ascension's cam3 draws the same parts as the Xbox map, 23 of 101, each
    # constant target read but MCC's three extra ones of the 3-channel
    # template, and none with HALO_H2_ENGINE_ILLUM_MODE=0)
    folder = os.environ.get("HALO_H2_MCC_MAPS")
    folder = Path(folder).expanduser() if folder else None
    if not folder or not (folder / "ascension.map").exists():
        pytest.skip("no MCC Halo 2 maps (HALO_H2_MCC_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    camera = tmp_path / "camera.txt"
    camera.write_text("10.757103 -3.290730 -0.980154 -0.999991 -0.004330 0.0 0.0 0.0 1.0 1.22173\n")
    output = mcc_native_run(tmp_path / "on", folder, "ascension", camera, {})
    frames = [tuple(map(int, groups)) for groups in ILLUM_MODE.findall(output)]
    assert len(frames) == 2, output[-3000:]
    assert all(frame == (23, 101, 23) for frame in frames), frames
    unread = sorted(set(re.findall(r"mcc: (\\\S+): constant target (\w+) \(not read\)", output)))
    assert unread == [("\\tex_bump_illum_3_channel", target) for target in ("0088", "008a", "008b")], unread
    output = mcc_native_run(tmp_path / "off", folder, "ascension", camera, {"HALO_H2_ENGINE_ILLUM_MODE": "0"})
    assert not ILLUM_MODE.findall(output)


def test_mcc_skinned_bipeds_drawn(tmp_path):
    # (MCC's model streams, shaders_mcc_halo2_handle: the skinned layouts,
    # 4, 6 and 8, position, 4 node bytes and 4 weights, and 2, a node per
    # vertex, through our skinning program; the section's node map at MCC's
    # offset, render_model_halo2_section_node_map) 01b's atrium marines and
    # Covenant draw their parts at their level, each model layout with a
    # program (before, "no program for layouts 6 23 25" and "4 23 25"; and
    # "8 23 25", the marines' bodies, seen from the atrium's k2 camera)
    folder = os.environ.get("HALO_H2_MCC_MAPS")
    folder = Path(folder).expanduser() if folder else None
    if not folder or not (folder / "01b_spacestation.map").exists():
        pytest.skip("no MCC Halo 2 maps (HALO_H2_MCC_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    camera = tmp_path / "camera.txt"
    camera.write_text("65.5 -23.0 4.3 -0.7333 -0.6667 -0.1333 -0.0987 -0.0897 0.9911 1.22173\n")
    trace = tmp_path / "objects.txt"
    env = {"HALO_H2_ENGINE_TICKS": "31", "HALO_H2_ENGINE_FRAMES": "", "HALO_H2_ENGINE_LOCAL_SEED": "0x5151",
           "HALO_H2_ENGINE_FRAME_TICKS": "30:skin", "HALO_H2_ENGINE_FRAME_TICKS_FROM": "29",
           "HALO_H2_ENGINE_AI_PLACE": "ally=1-2,atr2_hum_floor_mar,atr2_cov_floor_elt,atr2_cov_floor_grt",
           "HALO_H2_ENGINE_OBJECT_TRACE": str(trace)}
    output = mcc_native_run(tmp_path, folder, "01b_spacestation", camera, env)
    assert "frame tick 30 (skin)" in output, output[-3000:]
    parts = {}
    for line in trace.read_text().splitlines():
        words = line.split()
        if " drawn " in line and words[-1].startswith("objects\\characters\\"):
            character = words[-1].split("\\")[-1]
            parts[character] = max(parts.get(character, 0), int(words[words.index("parts") + 1]))
    assert all(parts.get(character, 0) > 0 for character in ("marine", "elite", "grunt")), parts
    layouts = set(re.findall(r"mcc: no program for layouts ([\d -]+)", output))
    assert not [layout for layout in layouts if layout.split()[0] in ("2", "4", "6", "8")], layouts
    camera.write_text("54.0 -31.5 5.0 0.8016 0.5726 -0.1718 0.1398 0.0998 0.9851 1.22173\n")
    output = mcc_native_run(tmp_path / "k2", folder, "01b_spacestation", camera,
                            {key: value for key, value in env.items() if key != "HALO_H2_ENGINE_OBJECT_TRACE"})
    assert "frame tick 30 (skin)" in output, output[-3000:]
    assert "mcc: no program for layouts 8 " not in output



def test_mcc_change_color_drawn(tmp_path):
    # (ours: MCC's change-color passes on an object,
    # shaders_mcc_halo2_change_color_program) 01b's atrium grunts' arms, the
    # one-color pass, whose MCC variants bind nothing: the Xbox pass's slots
    # and its five stages, the change color (K's input 3) on stage 2; the
    # elite's four-color pass: eight stages, the first two change colors on
    # stage 3. HALO_H2_ENGINE_MCC_CHANGE_COLOR=0 leaves the arms' pass
    # undrawn again (no bindings, nothing to sample)
    folder = os.environ.get("HALO_H2_MCC_MAPS")
    folder = Path(folder).expanduser() if folder else None
    if not folder or not (folder / "01b_spacestation.map").exists():
        pytest.skip("no MCC Halo 2 maps (HALO_H2_MCC_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    camera = tmp_path / "camera.txt"
    camera.write_text("55.5 -29.5 4.0 0.5953 0.7584 -0.2654 0.1639 0.2088 0.9641 0.8\n")
    env = {"HALO_H2_ENGINE_TICKS": "31", "HALO_H2_ENGINE_FRAMES": "", "HALO_H2_ENGINE_LOCAL_SEED": "0x5151",
           "HALO_H2_ENGINE_FRAME_TICKS": "30:tint", "HALO_H2_ENGINE_FRAME_TICKS_FROM": "29",
           "HALO_H2_ENGINE_AI_PLACE": "ally=1-2,atr2_hum_floor_mar,atr2_cov_floor_elt,atr2_cov_floor_grt",
           "HALO_H2_ENGINE_DEBUG_SHADER": "grunt_arms"}
    program = re.compile(r"halo2 render: objects\\characters\\(\w+)\\shaders\\(\w+) \S+ \S+ mode 3 pass \w+ variant 2: "
                         r"modes (\w+) count (\w+)")
    stage = re.compile(r"halo2 render:   stage (\d) rgb (\w+)>(\w+) a \w+>\w+ c0 (\w+) c1 (\w+)")

    def programs(output):
        found = {}
        lines = output.splitlines()
        for at, line in enumerate(lines):
            match = program.search(line)
            if match:
                stages = [stage.search(following) for following in lines[at + 1:at + 9]]
                found[(match.group(1), match.group(2))] = (match.group(4), [m.groups() for m in stages if m])
        return found

    output = mcc_native_run(tmp_path / "on", folder, "01b_spacestation", camera, env)
    assert "frame tick 30 (tint)" in output, output[-3000:]
    count, stages = programs(output)[("grunt", "grunt_arms")]
    assert count == "00011105", stages
    assert stages[2][1:3] == ("29200901", "00000900") and stages[2][3] not in ("00000000", "ff000000"), stages
    elite = tmp_path / "elite.txt"
    elite.write_text("59.0000 -30.0000 4.2000 0.8787 -0.4027 -0.2563 0.2330 -0.1068 0.9666 0.80000\n")
    output = mcc_native_run(tmp_path / "elite", folder, "01b_spacestation", elite,
                            dict(env, HALO_H2_ENGINE_DEBUG_SHADER="elite\\shaders\\head"))
    count, stages = programs(output)[("elite", "head")]
    assert count == "00011108", stages
    assert stages[3][1] == "04210522" and stages[3][3] != "00000000", stages
    output = mcc_native_run(tmp_path / "off", folder, "01b_spacestation", camera,
                            dict(env, HALO_H2_ENGINE_MCC_CHANGE_COLOR="0"))
    assert "frame tick 30 (tint)" in output, output[-3000:]
    assert ("grunt", "grunt_arms") not in programs(output)

HUD_DUMP_HEADER = re.compile(r"halo2 render: dump: \S+ \(shaders\\shader_templates\\hud\\(\w+)\):")
HUD_DUMP_PROGRAM = re.compile(r"halo2 render: dump:    (?:ours: )?modes (\w+) count (\w+) final (\w+) (\w+)")
HUD_DUMP_STAGE = re.compile(r"halo2 render: dump:    stage \d rgb (\w+)>(\w+) a (\w+)>(\w+) c0 (\w+) c1 (\w+)")


def hud_dump_programs(output):
    """Each HUD template's program in a dump (HALO_H2_ENGINE_DUMP_TEMPLATE):
    the Xbox pass's, or on an MCC map ours."""
    found, template, program = {}, None, None
    for line in output.splitlines():
        header = HUD_DUMP_HEADER.search(line)
        if header:
            template, program = header.group(1), None
            continue
        match = HUD_DUMP_PROGRAM.search(line)
        if match and template:
            program = [match.groups()]
            found[template] = program
            continue
        match = HUD_DUMP_STAGE.search(line)
        if match and program is not None:
            program.append(match.groups())
    return found


def test_mcc_hud_programs(tmp_path):
    # (ours: the HUD widgets' programs on an MCC map, shaders_mcc_halo2_
    # template_programs) each is the Xbox pass's, word for word: MCC's
    # ammo_meter template (no Xbox pass) the Xbox's legacy meter, and
    # shield_test's stage 5 alpha ours (MCC's pass blends by the inverse
    # alpha). On MCC's Lockout every HUD bitmap then goes through its
    # shader, none through the stand-in quad (HALO_H2_ENGINE_MCC_HUD=0: all
    # of them, the raw bitmaps, green)
    xbox = os.environ.get("HALO_H2_XBOX_MAPS")
    mcc = os.environ.get("HALO_H2_MCC_MAPS")
    xbox = Path(xbox).expanduser() if xbox else None
    mcc = Path(mcc).expanduser() if mcc else None
    if not xbox or not (xbox / "lockout.map").exists() or not mcc or not (mcc / "lockout.map").exists():
        pytest.skip("no Xbox and MCC Lockout (HALO_H2_XBOX_MAPS, HALO_H2_MCC_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    dump = {"HALO_H2_ENGINE_TICKS": "1", "HALO_H2_ENGINE_FRAMES": "2",
            "HALO_H2_ENGINE_DUMP_TEMPLATE": "templates\\hud\\"}
    theirs = hud_dump_programs(xbox_native_run(tmp_path / "xbox", xbox, "lockout", dump))
    ours = hud_dump_programs(mcc_native_run(tmp_path / "mcc", mcc, "lockout", None, dict(dump, HALO_H2_ENGINE_DEBUG="0")))
    pairs = [(name, name) for name in ("widget_simple_flash", "widget_simple_custom", "widget_gradient_flash",
                                       "widget_legacy_meter", "widget_meter_custom", "dashlight_generic", "shield_test")]
    pairs.append(("ammo_meter", "widget_legacy_meter"))
    for name, xbox_name in pairs:
        assert name in ours and xbox_name in theirs, (name, sorted(ours), sorted(theirs))
        mine, expected = [list(row) for row in ours[name]], [list(row) for row in theirs[xbox_name]]
        if name == "shield_test":
            assert mine[6][2] == "181c0000" and expected[6][2] == "3c200000", (mine, expected)
            mine[6][2] = expected[6][2]
        assert mine == expected, (name, mine, expected)
    frames = {"HALO_H2_ENGINE_TICKS": "91", "HALO_H2_ENGINE_FRAMES": "", "HALO_H2_ENGINE_FRAME_TICKS": "90:h",
              "HALO_H2_ENGINE_FRAME_TICKS_FROM": "85", "HALO_H2_ENGINE_MENU_LOG": "1", "HALO_H2_ENGINE_DEBUG": "0",
              "HALO_H2_ENGINE_LOCAL_SEED": "0x5151"}
    counts = re.compile(r"hud at frame 1: (\d+) widgets drawn, bitmaps (\d+) through their shaders and (\d+) through")
    for run in ("on", "off"):
        # (the HUD's fonts are the Xbox maps' fonts folder, ui_halo2.c)
        (tmp_path / run / "data").mkdir(parents=True)
        (tmp_path / run / "data" / "maps_halo2_xbox").symlink_to(xbox, target_is_directory=True)
    output = mcc_native_run(tmp_path / "on", mcc, "lockout", None, frames)
    match = counts.search(output)
    assert match and int(match.group(2)) > 0 and int(match.group(3)) == 0, output[-3000:]
    output = mcc_native_run(tmp_path / "off", mcc, "lockout", None, dict(frames, HALO_H2_ENGINE_MCC_HUD="0"))
    match = counts.search(output)
    assert match and int(match.group(3)) > 0, output[-3000:]


def test_mcc_specular_programs(tmp_path):
    # (ours: the lightmap passes' specular on an MCC map, shaders_mcc_halo2_
    # pass_programs) Ascension cam3's panel_railing, lightmap_tex_detail's
    # bitmap variant: our program is the Xbox pass's, every stage's words
    # and constants alike, the specular's part by the shader's switch 5; the
    # vertex program gives the eye and light (SHADER_MCC_HALO2_EYE).
    # HALO_H2_ENGINE_MCC_SPECULAR=0: the old program (no specular, 5 stages)
    xbox = os.environ.get("HALO_H2_XBOX_MAPS")
    mcc = os.environ.get("HALO_H2_MCC_MAPS")
    xbox = Path(xbox).expanduser() if xbox else None
    mcc = Path(mcc).expanduser() if mcc else None
    if not xbox or not (xbox / "ascension.map").exists() or not mcc or not (mcc / "ascension.map").exists():
        pytest.skip("no Xbox and MCC Ascension (HALO_H2_XBOX_MAPS, HALO_H2_MCC_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    camera = tmp_path / "camera.txt"
    camera.write_text("10.757103 -3.290730 -0.980154 -0.999991 -0.004330 0.0 0.0 0.0 1.0 1.22173\n")
    env = {"HALO_H2_ENGINE_TICKS": "2", "HALO_H2_ENGINE_FRAMES": "4", "HALO_H2_ENGINE_CAMERA": str(camera),
           "HALO_H2_ENGINE_DEBUG": "0", "HALO_H2_ENGINE_DEBUG_SHADER": "metals\\panel_railing"}
    header = re.compile(r"halo2 render: \S+panel_railing \S+ \S+lightmap_perpixel_tex_detail mode 3 pass \w+ variant 0: "
                        r"modes (\w+) count (\w+) final (\w+) (\w+)")
    stage = re.compile(r"halo2 render:   stage \d (rgb .*)")

    def program(output):
        lines = output.splitlines()
        for at, line in enumerate(lines):
            match = header.search(line)
            if match:
                return match.groups(), [m.group(1) for m in (stage.search(l) for l in lines[at + 1:at + 9]) if m]
        return None

    theirs = program(xbox_native_run(tmp_path / "xbox", xbox, "ascension", env))
    ours = program(mcc_native_run(tmp_path / "mcc", mcc, "ascension", camera, env))
    assert theirs and ours and len(ours[1]) == 8, (theirs, ours)
    assert ours == theirs, (ours, theirs)
    old = program(mcc_native_run(tmp_path / "off", mcc, "ascension", camera, dict(env, HALO_H2_ENGINE_MCC_SPECULAR="0")))
    assert old and old[0][1] != "00011108", old


# the FIRE input of test_halo2_effects.py: turn, then a burst of the SMG
FRAME_TICKS_INPUT = "10 1.5367 -0.6 0 0 0 0;30 1.5367 -0.6 0 0 0x10000 1;20 1.5367 -0.6 0 0 0 0"
FRAME_TICK = re.compile(r"halo2 engine: frame tick (\d+) \(([^)]*)\): camera at .*, (\d+) of (\d+) parts, (\d+) of (\d+) objects drawn")


def xbox_native_run(tmp_path, folder, name, extra):
    home, saves, data = tmp_path / "home", tmp_path / "saves", tmp_path / "data"
    for place in (home, saves, data):
        place.mkdir(parents=True, exist_ok=True)
    link = data / "maps_halo2_xbox"
    if not link.exists():
        link.symlink_to(folder, target_is_directory=True)
    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(home), "HALO_SAVE_ROOT": str(saves),
           "HALO_DATA_ROOT": str(data), "HALO_CONFIG_PATH": str(saves / "config.toml"), "HALO_UPDATE_AUTO": "false",
           "HALO_CRASH_REPORTS": "no", "HALO_DISCORD_APPLICATION": "", "HALO_NET_ONLINE": "false",
           "HALO_NET_LIST_GAMES": "false", "HALO_NET_REPORT_GAMES": "false", "HALO_NET_BROWSER": "",
           "HALO_NET_MAPS_URL": "", "HALO_NET_ALLOW_UPNP": "false", "HALO_DEDICATED_PUBLIC": "false",
           "SDL_VIDEO_DRIVER": "dummy", "SDL_AUDIO_DRIVER": "dummy", "HALO_H2_ENGINE": name,
           "HALO_H2_ENGINE_LOCAL_SEED": "0x5151"}
    env.update(extra)
    result = subprocess.run([str(engine_binary())], env=env, capture_output=True, text=True, timeout=400)
    return result.stdout + result.stderr


def test_frame_ticks_leave_the_game_alone(tmp_path):
    # (ours, debug: HALO_H2_ENGINE_FRAME_TICKS, main_halo2.c) frames drawn
    # while Lockout ticks, through render_halo2_frame, change nothing the
    # game simulates: the same state hash each tick (HALO_H2_ENGINE_STATE_TRACE),
    # the same animation and object-function traces, with the SMG firing
    # through the frames
    folder = maps_folder()
    if not folder or not (folder / "lockout.map").exists():
        pytest.skip("no Xbox Halo 2 maps (HALO_H2_XBOX_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    runs = {}
    for name, extra in (("off", {}), ("on", {"HALO_H2_ENGINE_FRAME_TICKS": "45:burst,70", "HALO_H2_ENGINE_FRAME_TICKS_FROM": "20"})):
        folder_run = tmp_path / name
        traces = {kind: folder_run / ("%s.txt" % kind) for kind in ("state", "animation", "functions")}
        folder_run.mkdir()
        env = {"HALO_H2_ENGINE_TICKS": "80", "HALO_H2_ENGINE_INPUT": FRAME_TICKS_INPUT,
               "HALO_H2_ENGINE_STATE_TRACE": str(traces["state"]), "HALO_H2_ENGINE_ANIMATION_TRACE": str(traces["animation"]),
               "HALO_H2_ENGINE_FUNCTION_TRACE": str(traces["functions"])}
        env.update(extra)
        output = xbox_native_run(folder_run, folder, "lockout", env)
        runs[name] = (output, {kind: path.read_text() for kind, path in traces.items()})
    output = runs["on"][0]
    shots = [(int(m.group(1)), m.group(2), int(m.group(3)), int(m.group(5))) for m in FRAME_TICK.finditer(output)]
    assert [shot[:2] for shot in shots] == [(45, "burst"), (70, "native-tick70")], output[-3000:]
    assert all(parts > 0 and objects > 0 for _, _, parts, objects in shots), shots
    assert "halo2 engine: frame ticks: drew 51 frames" in output, output[-3000:]
    assert "frame tick" not in runs["off"][0]
    state = {name: [line.split(" game state ")[0] for line in run[1]["state"].splitlines()] for name, run in runs.items()}
    assert len(state["on"]) == 80 and state["on"] == state["off"]
    assert runs["on"][1]["animation"] == runs["off"][1]["animation"] and runs["on"][1]["animation"]
    assert runs["on"][1]["functions"] == runs["off"][1]["functions"] and runs["on"][1]["functions"]


FIRST_PERSON = re.compile(r"halo2 engine: frame tick (\d+) \(([^)]*)\): camera at (\S+) (\S+) (\S+) looking .* "
                          r"(\d+) first-person models \((\d+) parts\)")


@pytest.mark.parametrize("name", ["lockout", "coagulation"])
def test_first_person_view(tmp_path, name):
    # (K first_person_users.cpp, first_person_weapons_get_models @retail
    # 0x165f16; unit_cameras.cpp camera_apply_player_look @retail 0x23c110)
    # HALO_H2_ENGINE_FIRST_PERSON=0: the frames look through local user 0's
    # unit, and the view draws its first-person arms and SMG (2 models, each
    # with parts), the unit's own model left out; the SMG's shots start its
    # first-person firing clip. The shared simulation is the same frames'
    # without it: the state hash each tick (its graphs' variants draw from
    # the machine's own seed, as K's do), the animation and object-function
    # traces
    folder = maps_folder()
    if not folder or not (folder / ("%s.map" % name)).exists():
        pytest.skip("no Xbox Halo 2 maps (HALO_H2_XBOX_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    runs = {}
    for run, extra in (("off", {}), ("on", {"HALO_H2_ENGINE_FIRST_PERSON": "0"})):
        folder_run = tmp_path / run
        traces = {kind: folder_run / ("%s.txt" % kind) for kind in ("state", "animation", "functions")}
        folder_run.mkdir()
        env = {"HALO_H2_ENGINE_TICKS": "50", "HALO_H2_ENGINE_INPUT": FRAME_TICKS_INPUT,
               "HALO_H2_ENGINE_FRAME_TICKS": "8:idle,14:burst", "HALO_H2_ENGINE_FRAME_TICKS_FROM": "0",
               "HALO_H2_ENGINE_STATE_TRACE": str(traces["state"]), "HALO_H2_ENGINE_ANIMATION_TRACE": str(traces["animation"]),
               "HALO_H2_ENGINE_FUNCTION_TRACE": str(traces["functions"]), "HALO_H2_ENGINE_DEBUG": "16384"}
        env.update(extra)
        output = xbox_native_run(folder_run, folder, name, env)
        runs[run] = (output, {kind: path.read_text() for kind, path in traces.items()})
    output = runs["on"][0]
    shots = [match.groups() for match in FIRST_PERSON.finditer(output)]
    assert [shot[:2] for shot in shots] == [("8", "idle"), ("14", "burst")], output[-3000:]
    assert all(int(shot[5]) == 2 and int(shot[6]) > 0 for shot in shots), shots
    models = re.findall(r"first-person model \d+: (\S+) of object", output)
    assert models == ["objects\\characters\\masterchief\\fp\\fp", "objects\\weapons\\rifle\\smg\\fp_smg\\fp_smg"], models
    assert all(int(match) == 0 for match in re.findall(r"(\d+) first-person models", runs["off"][0])), runs["off"][0][-2000:]
    state = {run: [line.split(" game state ")[0] for line in value[1]["state"].splitlines()] for run, value in runs.items()}
    assert len(state["on"]) == 50 and state["on"] == state["off"]
    for kind in ("animation", "functions"):
        assert runs["on"][1][kind] == runs["off"][1][kind] and runs["on"][1][kind], kind


def test_frames_same_under_load(tmp_path):
    # (ours) a drawn frame is the same every run, whatever the machine's
    # load: the native engine's frames wait for their shaders rather than
    # leave their draws out while the compiler threads make them
    # (d3d8_bgfx.inl bg_shaders_wait). Before, 3 to 4 of 10 Lockout cam1
    # frames run at once differed (the fog gone, a window's inside, a black
    # frame). It needs a window (the dummy video driver draws nothing), so it
    # runs only with HALO_H2_WINDOW_TESTS=1: four runs at once, the same bytes
    if os.environ.get("HALO_H2_WINDOW_TESTS") != "1":
        pytest.skip("needs a window (HALO_H2_WINDOW_TESTS=1)")
    folder = maps_folder()
    if not folder or not (folder / "lockout.map").exists():
        pytest.skip("no Xbox Halo 2 maps (HALO_H2_XBOX_MAPS)")
    halo1 = Path(os.environ.get("HALO_H1_MAPS", "~/halo-maps/maps")).expanduser()
    if not (halo1 / "ui.map").exists():
        pytest.skip("no Halo 1 Xbox maps (HALO_H1_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    camera = tmp_path / "camera.txt"
    camera.write_text('-8.992137 1.025707 -9.580014\n0.695921 0.718118 0.000000\n-0.000000 0.000000 1.000000\n1.221730\n')
    runs = []
    for number in range(4):
        run = tmp_path / ("run%d" % number)
        home, saves, data, shots = run / "home", run / "saves", run / "data", run / "shots"
        for place in (home, saves, data, shots):
            place.mkdir(parents=True)
        (data / "maps_halo2_xbox").symlink_to(folder, target_is_directory=True)
        # (a windowed start checks Halo 1's Xbox maps too)
        (data / "maps").symlink_to(halo1, target_is_directory=True)
        env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(home), "HALO_SAVE_ROOT": str(saves),
               "HALO_DATA_ROOT": str(data), "HALO_CONFIG_PATH": str(saves / "config.toml"), "HALO_UPDATE_AUTO": "false",
               "HALO_CRASH_REPORTS": "no", "HALO_DISCORD_APPLICATION": "", "HALO_NET_ONLINE": "false",
               "HALO_NET_LIST_GAMES": "false", "HALO_NET_REPORT_GAMES": "false", "HALO_NET_BROWSER": "",
               "HALO_NET_MAPS_URL": "", "HALO_NET_ALLOW_UPNP": "false", "HALO_DEDICATED_PUBLIC": "false",
               "HALO_NO_AUDIO": "1", "HALO_WINDOW_SIZE": "1280x720", "HALO_SCREENSHOT_DIR": str(shots),
               "HALO_LOG_ROOT": str(run / "logs"), "HALO_MAP_REPOSITORIES": "http://127.0.0.1:9",
               "HALO_NET_REPORT_HOSTED": "false", "HALO_NET_REPORT_EVENTS": "false", "HALO_EXIT_AFTER": "600",
               "HALO_H2_ENGINE": "lockout", "HALO_H2_ENGINE_TICKS": "2", "HALO_H2_ENGINE_LOCAL_SEED": "0x5151",
               "HALO_H2_ENGINE_FRAMES": "20", "HALO_H2_ENGINE_SHOT_FRAME": "10", "HALO_H2_ENGINE_CAMERA": str(camera)}
        runs.append((shots, subprocess.Popen([str(engine_binary())], env=env, stdout=subprocess.PIPE,
                                             stderr=subprocess.STDOUT, text=True)))
    frames = []
    for shots, process in runs:
        output = process.communicate(timeout=400)[0]
        assert "draws wait for their shaders" in output, output[-3000:]
        pictures = sorted(shots.glob("*.bmp"))
        assert len(pictures) == 1, output[-3000:]
        frames.append(pictures[0].read_bytes())
    assert all(frame == frames[0] for frame in frames)


def test_mcc_weather_fog_bank_drawn(tmp_path):
    # (ours) MCC Lockout's weather fog bank (K weather_layer_draw) draws
    # through our copy of the Xbox's weather-layer vertex program (render
    # globals slot 21, shaders_halo2_global_vertex_shader_select); before,
    # MCC maps skipped the weather, and the haze over the mountains was gone.
    # Needs a window (the fog bank reads the depth buffer): HALO_H2_WINDOW_TESTS=1
    if os.environ.get("HALO_H2_WINDOW_TESTS") != "1":
        pytest.skip("needs a window (HALO_H2_WINDOW_TESTS=1)")
    mcc = os.environ.get("HALO_H2_MCC_MAPS")
    mcc = Path(mcc).expanduser() if mcc else None
    if not mcc or not (mcc / "lockout.map").exists():
        pytest.skip("no MCC Lockout (HALO_H2_MCC_MAPS)")
    halo1 = Path(os.environ.get("HALO_H1_MAPS", "~/halo-maps/maps")).expanduser()
    if not (halo1 / "ui.map").exists():
        pytest.skip("no Halo 1 Xbox maps (HALO_H1_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    camera = tmp_path / "camera.txt"
    camera.write_text('-8.992137 1.025707 -9.580014\n0.695921 0.718118 0.000000\n-0.000000 0.000000 1.000000\n1.221730\n')
    home, saves, data = tmp_path / "home", tmp_path / "saves", tmp_path / "data"
    for place in (home, saves, data):
        place.mkdir()
    (data / "maps_halo2_mcc").symlink_to(mcc, target_is_directory=True)
    (data / "maps").symlink_to(halo1, target_is_directory=True)
    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(home), "HALO_SAVE_ROOT": str(saves),
           "HALO_DATA_ROOT": str(data), "HALO_CONFIG_PATH": str(saves / "config.toml"), "HALO_UPDATE_AUTO": "false",
           "HALO_CRASH_REPORTS": "no", "HALO_DISCORD_APPLICATION": "", "HALO_NET_ONLINE": "false",
           "HALO_NET_LIST_GAMES": "false", "HALO_NET_REPORT_GAMES": "false", "HALO_NET_BROWSER": "",
           "HALO_NET_MAPS_URL": "", "HALO_NET_ALLOW_UPNP": "false", "HALO_DEDICATED_PUBLIC": "false",
           "HALO_NO_AUDIO": "1", "HALO_WINDOW_SIZE": "1280x720", "HALO_LOG_ROOT": str(tmp_path / "logs"),
           "HALO_MAP_REPOSITORIES": "http://127.0.0.1:9", "HALO_NET_REPORT_HOSTED": "false",
           "HALO_NET_REPORT_EVENTS": "false", "HALO_EXIT_AFTER": "600",
           "HALO_H2_ENGINE": "d:\\maps_halo2_mcc\\lockout.map", "HALO_H2_ENGINE_TICKS": "2",
           "HALO_H2_ENGINE_LOCAL_SEED": "0x5151", "HALO_H2_ENGINE_FRAMES": "20", "HALO_H2_ENGINE_CAMERA": str(camera)}
    result = subprocess.run([str(engine_binary())], env=env, capture_output=True, text=True, timeout=400)
    output = result.stdout + result.stderr
    assert "1 fog banks drawn, 0 not" in output, output[-3000:]


def test_mcc_weather_particles_program(tmp_path):
    # (ours) MCC Lockout's snow (K weather_particles_render @retail 0x391f0)
    # draws through our copy of the Xbox's weather-particle vertex program
    # (render globals slot 22, K _global_vertex_shader_weather_particles):
    # its 9 instructions' words are the Xbox map's, word for word. Before,
    # MCC maps left the particles out. HALO_H2_ENGINE_MCC_WEATHER=0 still does
    xbox = os.environ.get("HALO_H2_XBOX_MAPS")
    mcc = os.environ.get("HALO_H2_MCC_MAPS")
    xbox = Path(xbox).expanduser() if xbox else None
    mcc = Path(mcc).expanduser() if mcc else None
    if not xbox or not (xbox / "lockout.map").exists() or not mcc or not (mcc / "lockout.map").exists():
        pytest.skip("no Xbox and MCC Lockout (HALO_H2_XBOX_MAPS, HALO_H2_MCC_MAPS)")
    if not engine_binary().exists():
        pytest.skip("no built game")
    camera = tmp_path / "camera.txt"
    camera.write_text('-8.992137 1.025707 -9.580014\n0.695921 0.718118 0.000000\n-0.000000 0.000000 1.000000\n1.221730\n')
    env = {"HALO_H2_ENGINE_TICKS": "2", "HALO_H2_ENGINE_FRAMES": "4", "HALO_H2_ENGINE_CAMERA": str(camera),
           "HALO_H2_ENGINE_DEBUG": "0", "HALO_H2_ENGINE_LOCAL_SEED": "0x5151",
           "HALO_H2_ENGINE_WEATHER_SECONDS": "0.0333333", "HALO_H2_ENGINE_DUMP_GLOBAL_VS": "22"}
    words = re.compile(r"halo2 render: dump:   ((?:[0-9a-f]{8} ?){4}|tail [0-9a-f]{8})$")

    def program(output):
        lines = output.splitlines()
        for at, line in enumerate(lines):
            if "dump: global vs slot 22 " in line:
                return line.split(" entry ")[1], [m.group(1) for m in (words.search(l) for l in lines[at + 1:at + 11]) if m]
        return None

    theirs_output = xbox_native_run(tmp_path / "xbox", xbox, "lockout", env)
    ours_output = mcc_native_run(tmp_path / "mcc", mcc, "lockout", camera, env)
    theirs, ours = program(theirs_output), program(ours_output)
    assert theirs and ours and len(ours[1]) == 10 and theirs[0] == "0: 148 bytes", (theirs, ours)
    assert ours == theirs, (ours, theirs)
    assert "(ours, MCC)" in ours_output
    assert "1 volumes drawn (0 not read)" in ours_output, ours_output[-3000:]
    off = mcc_native_run(tmp_path / "off", mcc, "lockout", camera, dict(env, HALO_H2_ENGINE_MCC_WEATHER="0"))
    assert "0 volumes drawn (1 not read)" in off, off[-3000:]
