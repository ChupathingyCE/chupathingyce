#!/usr/bin/env python3
"""The call trace: a calling file moved onto render_device.h through the
transitional backend (render_device_d3d8.h) must make exactly the Direct3D 8
calls it made before (docs/renderer/DESIGN.md, Migration). This builds the
file twice, as it is at a base revision and as it is in the work tree, links
each with the same logging stand-in for the Direct3D 8 layer
(tools/tests/render_device/calltrace/d3d8_log.c), stand-ins for the game
functions it calls (game_log.c, and the file's driver), and its driver
(calltrace/drivers/<file>.c), which runs its paths with fixed inputs; runs
both, and compares their traces line for line: every resource made, lock,
copy, render and texture stage state, constant and release, in order, and
the render states at the end.

    python3 tools/test_render_device_calltrace.py rasterizer_xbox_hardware_geometry [--base origin/main]

It needs a configured and built macOS tree (build/macos: the compiler flags
and the LP64 copies of the headers ninja makes), and compiles both versions
against the work tree's headers. With no file named, every file that has a
driver is traced. The traces are kept in build/calltrace/<file>/.
"""
import argparse
import difflib
import shlex
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HERE = ROOT / "tools/tests/render_device/calltrace"
SOURCES = ROOT / "source/rasterizer/xbox"
# (the C library the stand-ins use, never stubbed)
LIBRARY = {"memset", "memcpy", "memmove", "exit", "printf", "vprintf", "fflush", "mmap", "pow",
           "__stack_chk_fail", "__stack_chk_guard", "trace", "trace_map", "trace_pow"}


def run(command, **options):
    return subprocess.run(command, cwd=ROOT, check=True, text=True, capture_output=True, **options)


def flags_for(object_path):
    """the macOS build's compile flags for an object, less its input and output"""
    line = run(["ninja", "-t", "commands", object_path]).stdout.strip().split("\n")[-1]
    words = shlex.split(line)[1:]
    kept, skip = [], 0
    for word in words:
        if skip:
            skip -= 1
        elif word in ("-c", "-o", "-MF"):
            skip = 1
        elif word != "-MMD":
            kept.append(word)
    return kept


def compile_game(flags, source, output, work):
    rewritten = work / (output.stem + ".lp64.c")
    run([sys.executable, "tools/lp64_rewrite.py", "--output", str(rewritten), str(source)])
    run(["clang", *flags, "-Wno-everything", "-c", str(rewritten), "-o", str(output)])


def symbols(objects, kind):
    out = run(["nm", "-g" if kind == "defined" else "-u", *map(str, objects)]).stdout
    names = set()
    for line in out.split("\n"):
        parts = line.split()
        if not parts or line.endswith(":"):
            continue
        if kind == "defined" and (len(parts) < 3 or parts[1] == "U"):
            continue
        names.add(parts[-1].lstrip("_"))
    return names


def trace(name, base):
    work = ROOT / "build/calltrace" / name
    work.mkdir(parents=True, exist_ok=True)
    path = f"source/rasterizer/xbox/{name}.c"
    flags = flags_for(f"build/macos/obj/{path[:-2]}.o")
    (work / "base.c").write_text(run(["git", "show", f"{base}:{path}"]).stdout)
    common = []
    for part, source in (("d3d8_log", HERE / "d3d8_log.c"), ("game_log", HERE / "game_log.c"),
                         ("driver", HERE / "drivers" / f"{name}.c")):
        compile_game(flags, source, work / f"{part}.o", work)
        common.append(work / f"{part}.o")
    run(["clang", "-w", "-c", str(HERE / "trace.c"), "-o", str(work / "trace.o")])
    common.append(work / "trace.o")
    traces = {}
    for version, source in (("base", work / "base.c"), ("new", ROOT / path)):
        compile_game(flags, source, work / f"{version}.o", work)
        objects = [work / f"{version}.o", *common]
        missing = symbols(objects, "undefined") - symbols(objects, "defined") - LIBRARY
        # (what the file's inline Direct3D 8 calls reach but the paths never
        # run: stubs that log they ran)
        stubs = "void trace(char const *format, ...);\n" + "".join(
            f'void {symbol}(void) {{ trace("stub {symbol}\\n"); }}\n' for symbol in sorted(missing))
        (work / f"{version}-stubs.c").write_text(stubs)
        run(["clang", "-w", "-c", str(work / f"{version}-stubs.c"), "-o", str(work / f"{version}-stubs.o")])
        run(["clang", *map(str, objects), str(work / f"{version}-stubs.o"), "-o", str(work / version)])
        traces[version] = run([str(work / version)], timeout=60).stdout
        (work / f"{version}.txt").write_text(traces[version])
    lines = traces["base"].count("\n")
    if traces["base"] == traces["new"]:
        print(f"{name}: identical, {lines} lines (build/calltrace/{name}/)")
        return True
    print(f"{name}: the traces differ (build/calltrace/{name}/base.txt, new.txt):")
    sys.stdout.writelines(list(difflib.unified_diff(traces["base"].splitlines(True), traces["new"].splitlines(True),
                                                    "base", "new", n=2))[:60])
    return False


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("files", nargs="*", help="a file's name without .c (default: every file with a driver)")
    parser.add_argument("--base", default="origin/main", help="the revision the file is compared with")
    arguments = parser.parse_args()
    names = arguments.files or sorted(path.stem for path in (HERE / "drivers").glob("*.c"))
    results = [trace(name, arguments.base) for name in names]
    sys.exit(0 if all(results) else 1)


if __name__ == "__main__":
    main()
