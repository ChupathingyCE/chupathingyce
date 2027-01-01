#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""A copy of Kirk's headers and network codecs that a host compiler takes,
for tools/test_halo2_net.py's byte-for-byte check: `long` spelled `int` (the
Xbox's 32 bits), the layout checks and the x87 rounding replaced, the
description decoder's buffers zeroed (ZEROED), the pieces of the files whose
rest reaches XNet, Live or the game's tables cut out (PIECES), and the
streams (STREAM_SOURCES) in a folder of their own. Kirk's own code is not
changed otherwise.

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
    "src/network/simulation/simulation_update_encoding.cpp",
    "src/network/network_messages_parameters.cpp",
    "src/network/network_session_description.cpp",
    "src/game_rules/game_variant_validation.cpp",
    "src/base/utf8_string.cpp",
]
# the streams, for stream_lab (their own folder: the codec check links
# without them)
STREAM_SOURCES = [
    "src/network/network_streams.cpp",
    "src/network/sequence_window.cpp",
    "src/base/crc.cpp",
]
# the pieces cut from files whose rest reaches the platform, Live or the
# game's tables: (file, output, includes, [(first line, a function whose end
# ends the piece)])
PIECES = [
    # the properties' bit counts, player_properties_decode (@retail 0x7ca70),
    # player_appearance_encode (@retail 0x7ee10), player_properties_encode (@retail 0x7c5a0)
    ("src/network/network_session_codecs.cpp", "kirk_player_codecs.cpp",
     ["base_definitions.h", "bitstream.h", "bitstream_reading_and_writing.h", "bitstream_vectors.h",
      "network_session_records.h", "network_session_codecs.h", "network_session_messages.h",
      "player_team_colors.h", "player_configuration_checks.h", "online_clan_name_cache.h"],
     [("// The bits that a player's properties and the description of a match take.", "byte player_properties_decode("),
      ("// @retail 0x7ee10", "void player_appearance_encode("),
      ("// @retail 0x7c5a0", "void player_properties_encode(")]),
    # the game variant's bits, game_variant_encode (@retail 0x7cc50), game_variant_decode (@retail 0x7d520),
    # matchmaking_session_is_valid (@retail 0x7da60), _decode (@retail 0x7df00), _encode (@retail 0x7db10)
    ("src/network/network_session_codecs.cpp", "kirk_session_codecs.cpp",
     ["base_definitions.h", "bitstream.h", "bitstream_reading_and_writing.h", "bitstream_vectors.h",
      "network_session_records.h", "network_session_codecs.h", "network_session_messages.h",
      "network_session_description.h", "game_variant_validation.h", "saved_game_variant_types.h",
      "matchmaking_hopper.h"],
     [("// The bits that a player's properties and the description of a match take.", None),
      ("// How many bits the rules of a game take.", "void __stdcall game_variant_encode("),
      ("/* Reads a number written by STREAM_WRITE_RANGE", "bool game_variant_decode("),
      ("// Returns true if the flag for local addresses", "bool matchmaking_session_decode("),
      ("// Writes the host's description of its match", "void matchmaking_session_encode(")]),
    # the summary's limits, session_summary_valid (@retail 0x63340), _encode (@retail 0x63690), _decode (@retail 0x63980)
    ("src/network/network_session_membership.cpp", "kirk_session_summary.cpp",
     ["base_definitions.h", "bitstream.h", "network_session_records.h", "network_session_summary.h",
      "network_session_messages.h", "network_message_types.h", "port_differences.h"],
     [("/* The highest player level and rating that the summary can store", None),
      ("// Returns true if the party and player counts", "bool session_summary_valid("),
      ("// Writes the matchmaking summary to the stream", "byte session_summary_decode(")]),
    # the results' bits and counters, game_results_counters_decode (@retail 0x197590), _encode (@retail 0x197480),
    # game_results_update_encode (@retail 0x197680), _decode (@retail 0x197d80)
    ("src/game_rules/game_results_record_and_updates.cpp", "kirk_game_results.cpp",
     ["base_definitions.h", "globals.h", "bitstream.h", "game_results_snapshot.h", "game_results_record_and_updates.h",
      "network_message_types.h", "value_limits.h"],
     [("#include <time.h>", None),
      ("#define k_result_score_sign_extension", None),
      ("// Reads changed counters and returns true", "bool game_results_counters_decode("),
      ("// Writes each counter's change bit", "void game_results_counters_encode("),
      ("// Writes a game results update to the bit stream", "byte game_results_update_decode(")]),
    # the UTF-8 conversions: utf8_string_to_utf16_string (@retail 0x140440), utf8_encode_character (@retail 0x1405a0)
    ("src/base/unicode_strings.cpp", "kirk_unicode_strings.cpp",
     ["base_definitions.h", "unicode_strings.h"],
     [("enum", None),
      ("// The byte patterns of UTF-8.", None),
      ("// Decodes UTF-8 into the game's Unicode string", "void utf8_string_to_utf16_string("),
      ("/* Writes a character as UTF-8", "int utf8_encode_character(")]),
    # network_message_types_register_game_results (@retail 0xb2cc0)
    ("src/network/network_startup_steps.cpp", "kirk_register_game_results.cpp",
     ["base_definitions.h", "network_message_types.h", "simulation_message_codecs.h"],
     [("/* Registers the game results message.", "void network_message_types_register_game_results(")]),
    # an action's defaults (@retail 0x14d040) and checks (@retail 0x14d0a0), with their limits
    ("src/players/player_lifecycle.cpp", "kirk_player_actions.cpp",
     ["base_definitions.h", "player_action.h", "player_lifecycle.h", "player_interaction.h", "unit_object_type.h",
      "real_math_types.h", "player_control_gamepad_input.h"],
     [("/* Limits of an action and the flags in s_player_action::flags.", None),
      ("// Clears the interaction kind, seat or weapon flags, and object index together.", "bool player_action_input_has_valid_values(")]),
    # a flag written (@retail 0x194830), which the acknowledgement stream calls
    ("src/base/bitstream_vectors.cpp", "kirk_write_flag.cpp",
     ["base_definitions.h", "bitstream.h", "bitstream_vectors.h"],
     [("// @retail 0x194830", "void bitstream_write_flag(")]),
    # the machine list (@retail 0x87c00, 0x87c80)
    ("src/network/simulation/simulation_position_encoding.cpp", "kirk_machine_list.cpp",
     ["base_definitions.h", "bitstream.h", "simulation_position_encoding.h", "simulation_world_and_updates.h",
      "network_session_messages.h"],
     [("// Writes the game's machine mask followed by the addresses of the machines it selects.", "bool simulation_read_machines(")]),
]
# the x87's rounding, in place of the inline assembly (to nearest, as the Xbox runs it)
X87_ROUND = ("\t__asm { fld value }\n\t__asm { fistp result }\n", "\tresult = (int)lrintf(value);\n")
# the description decoder's buffers zeroed: a read past the stream's end leaves them as they were, and the
# Xbox's (and Kirk's) are the stack's leftovers (ours are zeros)
ZEROED = ("src/network/network_session_description.cpp",
          [("char name[k_description_name_bytes];", "char name[k_description_name_bytes] = {0};"),
           ("char name_buffer[k_description_name_bytes];", "char name_buffer[k_description_name_bytes] = {0};"),
           ("s_session_player_identifier identifier;", "s_session_player_identifier identifier = {};")])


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
    for source in SOURCES:
        path = out / "src" / Path(source).name
        text = path.read_text()
        if X87_ROUND[0] in text:
            path.write_text(text.replace(X87_ROUND[0], X87_ROUND[1]))
    path = out / "src" / Path(ZEROED[0]).name
    text = path.read_text()
    for before, after in ZEROED[1]:
        assert before in text, before
        text = text.replace(before, after)
    path.write_text(text)
    (out / "streams").mkdir(parents=True)
    for source in STREAM_SOURCES:
        (out / "streams" / Path(source).name).write_text(rewrite((kirk / source).read_text(errors="replace")))
    for source, name, headers, marks in PIECES:
        lines = rewrite((kirk / source).read_text(errors="replace")).split("\n")
        pieces = []
        for mark, function in marks:
            start = next(i for i, line in enumerate(lines) if line.startswith(mark))
            if function is None:
                end = next(i for i in range(start, len(lines)) if lines[i].startswith("};"))
            else:
                body = next(i for i in range(start, len(lines)) if lines[i].startswith(function))
                end = function_end(lines, body)
            pieces.append("\n".join(lines[start:end + 1]))
        (out / "src" / name).write_text(
            "".join('#include "%s"\n' % header for header in headers)
            + "extern byte g_network_empty_identifier[12];\n" + "\n".join(pieces) + "\n")
    print("\n".join(sorted({str(p.parent) for p in (out / "include").rglob("*.h")})))


if __name__ == "__main__":
    main()
