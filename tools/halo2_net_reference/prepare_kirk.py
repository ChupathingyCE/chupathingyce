#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""A copy of Kirk's headers and network codecs that a host compiler takes,
for tools/test_halo2_net.py's byte-for-byte check: `long` spelled `int` (the
Xbox's 32 bits), the layout checks and the x87 rounding replaced, and the
player-properties codecs cut from network_session_codecs.cpp (the rest of
that file reaches XNet and Live). Kirk's own code is not changed otherwise.

Usage: prepare_kirk.py KIRK OUT    (prints the include folders, one a line)
"""

import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LONG = re.compile(r"\blong\b")
SOURCES = [
    "src/base/bitstream_reading_and_writing.cpp",
    "src/network/message_type_and_size.cpp",
    "src/network/network_messages_connection.cpp",
    "src/network/join_and_election_messages.cpp",
    "src/network/network_messages_membership.cpp",
    "src/network/simulation_message_codecs.cpp",
    "src/players/player_configuration_checks.cpp",
]
# network_session_codecs.cpp: the properties' bit counts, player_properties_decode (@retail 0x7ca70),
# player_appearance_encode (@retail 0x7ee10) and player_properties_encode (@retail 0x7c5a0)
CODECS = "src/network/network_session_codecs.cpp"
CODEC_MARKS = [
    ("// The bits that a player's properties and the description of a match take.", "byte player_properties_decode("),
    ("// @retail 0x7ee10", "void player_appearance_encode("),
    ("// @retail 0x7c5a0", "void player_properties_encode("),
]


def rewrite(text):
    return LONG.sub("int", text)


def function_end(lines, start):
    depth, seen = 0, False
    for i in range(start, len(lines)):
        depth += lines[i].count("{") - lines[i].count("}")
        seen = seen or "{" in lines[i]
        if seen and depth == 0:
            return i
    raise SystemExit("prepare_kirk: no end of function at line %d" % (start + 1))


def main():
    kirk, out = Path(sys.argv[1]), Path(sys.argv[2])
    if out.exists():
        shutil.rmtree(out)
    for header in (kirk / "include").rglob("*.h"):
        if "physics_library" in header.parts:
            continue
        target = out / "include" / header.relative_to(kirk / "include")
        target.parent.mkdir(parents=True, exist_ok=True)
        text = rewrite(header.read_text(errors="replace"))
        target.write_text(text.replace("__asm { int 3 }", "__builtin_trap();"))
    (out / "include/base/layout_checks.h").write_text((HERE / "shim/layout_checks.h").read_text())
    (out / "include/base/math/x87_round.h").write_text(
        "#ifndef X87_ROUND_H\n#define X87_ROUND_H\n#include <math.h>\n#include \"base_definitions.h\"\n"
        "static inline int real_to_long(real value) { return (int)lrintf(value); }\n#endif\n")
    (out / "src").mkdir(parents=True)
    for source in SOURCES:
        (out / "src" / Path(source).name).write_text(rewrite((kirk / source).read_text(errors="replace")))
    lines = rewrite((kirk / CODECS).read_text(errors="replace")).split("\n")
    pieces = []
    for mark, function in CODEC_MARKS:
        start = next(i for i, line in enumerate(lines) if line.startswith(mark))
        body = next(i for i in range(start, len(lines)) if lines[i].startswith(function))
        pieces.append("\n".join(lines[start:function_end(lines, body) + 1]))
    (out / "src/kirk_player_codecs.cpp").write_text(
        "".join('#include "%s"\n' % name for name in (
            "base_definitions.h", "bitstream.h", "bitstream_reading_and_writing.h", "bitstream_vectors.h",
            "network_session_records.h", "network_session_codecs.h", "network_session_messages.h",
            "player_team_colors.h", "player_configuration_checks.h", "online_clan_name_cache.h"))
        + "extern byte g_network_empty_identifier[12];\n" + "\n".join(pieces) + "\n")
    print("\n".join(sorted({str(p.parent) for p in (out / "include").rglob("*.h")})))


if __name__ == "__main__":
    main()
