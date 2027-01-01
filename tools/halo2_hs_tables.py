# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes source/hs/hs_tables_halo2.c: Halo 2's script function table (911
slots) and the engine globals' types (1,053), from Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/scripts/hs_evaluation.cpp (g_hs_functions_table, the order),
hs_game_evaluators.cpp and hs_script_execution.cpp (each signature: its
result, flags, evaluator and parameter types) and hs_script_execution.cpp
(g_hs_external_global_definitions_table, the globals' types).

Only the data is taken: each slot's numbers and the name of Kirk's
evaluator, which the table keeps as a string (the runtime's logs and the
"not yet" counts name it). The runtime (hs_runtime_halo2.c) binds a slot to
our evaluator where one exists and to the counted stub otherwise.

    python3 tools/halo2_hs_tables.py --kirk ../kirk [--check]
"""

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "source" / "hs" / "hs_tables_halo2.c"
FUNCTION_COUNT = 911
GLOBAL_COUNT = 0x41D
COMMIT = "3768648"

SIGNATURE = re.compile(
    r"s_hs_(?:builtin_signature|three_parameter_function)\s+const\s+(g_hs_\w+)\s*=\s*\{(.*?)\};", re.S)
TABLE_ENTRY = re.compile(r"\(s_hs_builtin_signature \*\)&(g_hs_\w+)")
GLOBAL_ENTRY = re.compile(r"/\*\s*(\d+)\s*\*/\s*\{\s*(_hs_type_\w+)\s*,\s*\{[^}]*\}\s*,\s*([^}]+?)\s*\}")


def split_fields(body):
    """a signature's initializer: the fields, the parameter list kept whole"""
    body = " ".join(body.split())
    types = []
    match = re.search(r"\{([^{}]*)\}\s*$", body)
    if match:
        types = [t.strip() for t in match.group(1).split(",") if t.strip()]
        body = body[:match.start()]
    fields = [f.strip() for f in body.split(",") if f.strip()]
    return fields, types


def read_signatures(kirk):
    signatures = {}
    for name in ("hs_game_evaluators.cpp", "hs_script_execution.cpp", "hs_evaluation.cpp"):
        text = (kirk / "src" / "scripts" / name).read_text()
        for match in SIGNATURE.finditer(text):
            fields, types = split_fields(match.group(2))
            return_type, flags, evaluate, _usage, count = fields[:5]
            count = int(count, 0)
            types = [t for t in types if t != "0"][:count] if count else []
            flags = {"0": "0", "k_hs_signature_with_usage": "HS_HALO2_SIGNATURE_WITH_USAGE",
                     "k_hs_yields_to_command_script_flag": "HS_HALO2_YIELDS_TO_COMMAND_SCRIPT"}.get(flags, flags)
            signatures[match.group(1)] = (return_type, flags, evaluate, count, types)
    return signatures


def read_table(kirk):
    text = (kirk / "src" / "scripts" / "hs_evaluation.cpp").read_text()
    start = text.index("g_hs_functions_table[k_hs_builtin_function_count] =")
    end = text.index("};", start)
    return TABLE_ENTRY.findall(text[start:end])


def read_globals(kirk):
    text = (kirk / "src" / "scripts" / "hs_script_execution.cpp").read_text()
    start = text.index("g_hs_external_global_definitions_table[k_hs_engine_global_count] =")
    end = text.index("};", start)
    entries = GLOBAL_ENTRY.findall(text[start:end])
    return [(int(i), t, a.strip()) for i, t, a in entries]


def hs_type(name):
    return name.replace("_hs_type_", "_hs_halo2_type_")


def generate(kirk):
    signatures = read_signatures(kirk)
    table = read_table(kirk)
    if len(table) != FUNCTION_COUNT:
        sys.exit(f"the function table has {len(table)} slots, not {FUNCTION_COUNT}")
    globals_ = read_globals(kirk)
    if [g[0] for g in globals_] != list(range(GLOBAL_COUNT)):
        sys.exit(f"the engine globals are {len(globals_)}, not {GLOBAL_COUNT} in order")
    lines = [
        "/*",
        "HS_TABLES_HALO2.C",
        "",
        "Halo 2's script function table and the engine globals' types, written by",
        "tools/halo2_hs_tables.py (don't edit by hand; run it again). Each function",
        "slot keeps Kirk's numbers: the result, the flags, the parameters, and the",
        "name of his evaluator, which hs_runtime_halo2.c binds to ours or to the",
        "counted \"not yet\" stub.",
        "",
        "From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit " + COMMIT + ",",
        "GPL-3.0-or-later, by kirklandsig and contributors): K/src/scripts/hs_evaluation.cpp",
        "(g_hs_functions_table), hs_game_evaluators.cpp, hs_script_execution.cpp",
        "(the signatures, g_hs_external_global_definitions_table).",
        "",
        "SPDX-FileCopyrightText: 2027 The Chupathingy contributors",
        "SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev",
        "SPDX-License-Identifier: GPL-3.0-or-later",
        "*/",
        "",
        "#include \"cseries/cseries.h\"",
        "",
        "#ifdef HALO_HALO2",
        "",
        "#include \"hs/hs_runtime_halo2.h\"",
        "",
        "/* ---------- globals */",
        "",
        "/* K g_hs_functions_table: every slot, by its number in compiled scripts */",
        "struct hs_halo2_function_definition const hs_halo2_function_definitions[HS_HALO2_FUNCTION_COUNT] =",
        "{",
    ]
    for index, name in enumerate(table):
        if name not in signatures:
            sys.exit(f"slot {index}: {name} has no signature")
        return_type, flags, evaluate, count, types = signatures[name]
        short = name[len("g_hs_"):]
        for suffix in ("_signature", "_builtin"):
            if short.endswith(suffix):
                short = short[:-len(suffix)]
        parameters = ", ".join(hs_type(t) for t in types) if types else "0"
        lines.append(f"\t/* {index:3} */ {{ \"{short}\", \"{evaluate}\", {hs_type(return_type)}, {flags}, {count}, {{ {parameters} }} }},")
    lines += [
        "};",
        "",
        "/* K g_hs_external_global_definitions_table: each engine global's type",
        "(K binds 49 of them to an engine variable; hs_runtime_halo2.c binds the",
        "ones whose system is here) */",
        "short const hs_halo2_external_global_types[HS_HALO2_ENGINE_GLOBAL_COUNT] =",
        "{",
    ]
    row = []
    for index, type_name, _address in globals_:
        row.append(hs_type(type_name))
        if len(row) == 4 or index == GLOBAL_COUNT - 1:
            lines.append(f"\t/* {index - len(row) + 1:4} */ " + ", ".join(row) + ",")
            row = []
    lines += [
        "};",
        "",
        "/* the ones K binds to an engine variable, by number, with the variable's",
        "name in K (for the bindings as their systems come over) */",
        "struct hs_halo2_external_binding const hs_halo2_external_bindings[] =",
        "{",
    ]
    bound = [(i, a) for i, _t, a in globals_ if a not in ("0", "NULL")]
    for index, address in bound:
        lines.append(f"\t{{ {index}, \"{address.lstrip('&')}\" }},")
    lines += [
        "\t{ NONE, NULL },",
        "};",
        "",
        "#endif",
        "",
    ]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--kirk", type=Path, required=True, help="Kirk's tree at " + COMMIT)
    parser.add_argument("--check", action="store_true", help="fail if the file differs")
    arguments = parser.parse_args()
    text = generate(arguments.kirk)
    if arguments.check:
        if OUTPUT.read_text() != text:
            sys.exit(f"{OUTPUT} is out of date")
        return
    OUTPUT.write_text(text)
    print(f"wrote {OUTPUT}")


if __name__ == "__main__":
    main()
