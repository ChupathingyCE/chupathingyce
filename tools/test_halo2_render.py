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
Skipped without the folder. Nothing is written to the map files."""
import os
import re
import struct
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
