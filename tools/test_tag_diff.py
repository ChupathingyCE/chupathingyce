# SPDX-FileCopyrightText: 2026 The Chupathingy contributors
# SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/tag_diff.py's comparison rules, on made-up layouts and bytes (no map files): fields paired by name,
a big-endian value and its little-endian copy the same, derived fields kept out of the value changes, and
the gameplay / presentation split."""
import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tag_diff  # noqa: E402

XBOX = """<plugin baseSize="0x18">
  <float32 name="Damage" offset="0x0" />
  <int16 name="Count" offset="0x4" />
  <tagblock name="Barrels" offset="0x8" elementSize="0x4"><float32 name="Error Angle" offset="0x0" /></tagblock>
  <stringid name="Label" offset="0x10" />
</plugin>"""

MCC = """<plugin baseSize="0x20">
  <float32 name="Damage" offset="0x0" />
  <uint64 name="Runtime Pointer" offset="0x4" />
  <int16 name="Count" offset="0xC" />
  <tagblock name="Barrels" offset="0x10" elementSize="0x4"><float32 name="Error Angle" offset="0x0" /></tagblock>
  <stringid name="Label" offset="0x18" />
</plugin>"""


def fields(text):
    return tag_diff.parse_fields(ET.fromstring(text), 'h2')


def test_fields_pair_by_name_across_layouts():
    pairs, x_only, m_only = tag_diff.pair_fields(fields(XBOX), fields(MCC))
    names = [(a.name, a.offset, b.offset) for a, b in pairs]
    assert ('Damage', 0, 0) in names
    assert ('Count', 4, 0xC) in names
    assert ('Barrels', 8, 0x10) in names
    assert ('Label', 0x10, 0x18) in names
    assert not x_only
    assert [f.name for f in m_only] == ['Runtime Pointer']


def test_byte_order_alone_is_no_change():
    words = struct.pack('>4f', 1.0, 0.5, -2.0, 1000.0)
    assert tag_diff.Comparer.swapped(words, struct.pack('<4f', 1.0, 0.5, -2.0, 1000.0))
    # a function's data: its first word bytes as they are, then floats
    header = bytes([8, 0x34, 0, 0])
    assert tag_diff.Comparer.swapped(header + struct.pack('>f', 1.0), header + struct.pack('<f', 1.0))
    assert not tag_diff.Comparer.swapped(struct.pack('>f', 1.0), struct.pack('<f', 1.5))


def test_derived_fields_are_layout():
    for path in ('Bitmaps[]/LOD1 Offset', 'Barrels[]/Acceleration Rate', 'String Data Cache Offset',
                 'Bitmaps[]/Pixels Offset', 'Phantom Shapes[]/Shape Index 0'):
        assert tag_diff.derived(path), path
    for path in ('Barrels[]/Error Angle', 'Arming Time', 'Damage Lower Bound', 'Barrels[]/Acceleration Time'):
        assert not tag_diff.derived(path), path


def test_gameplay_and_presentation():
    assert tag_diff.domain('weap', 'Barrels[]/Error Angle') == 'gameplay'
    assert tag_diff.domain('jpt!', 'Damage Lower Bound') == 'gameplay'
    assert tag_diff.domain('weap', 'Zoom-In Sound') == 'presentation'
    assert tag_diff.domain('snd!', 'Flags') == 'presentation'
    assert tag_diff.domain('hlmt', 'Disappear Distance') == 'presentation'
    assert tag_diff.domain('scnr', 'Weapons[]/Placement Flags') == 'gameplay'
