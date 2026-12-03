#!/usr/bin/env python3
"""The call trace, the primary gate for a calling file moved onto
render_device.h through the transitional backend (render_device_d3d8.h;
docs/renderer/DESIGN.md, Migration): the moved file must make exactly the
Direct3D 8 calls it made before.

It builds the file twice: as it was before its move (the copy kept in
tools/tests/render_device/calltrace/base/, or the file at a revision given
with --base) and as it is. Each is linked with the same logging stand-in for
the Direct3D 8 layer (calltrace/d3d8_log.c, with the port header's inline
locks and unlocks logged too: D3D8_CALLTRACE), stand-ins for the game
functions it calls (game_log.c, and its driver's), and its driver
(calltrace/drivers/<file>.c), which runs its paths with fixed inputs and
injected failures. Both are run and their traces compared line for line:
every resource made, lock, copy, unlock, render and texture stage state,
constant and release, in order, the game's lock operation at each, and the
render states at the end.

    python3 tools/test_render_device_calltrace.py [file ...] [--base <revision>] [--build build/macos]
    python3 tools/test_render_device_calltrace.py --self-test

Run for every file, it also sums the layouts each moved file made (and
their elements) against the room the transitional backend has for them,
since every moved file shares one pool.

--self-test proves the gate fails when it should: each of a few one-line
changes to a moved file or to the backend (a state written to the wrong
slot, an unlock dropped, a lock flag changed, a field written wrong, the
lock operation not set, a held color written at every vertex, an incomplete
visibility test read as known, a pair written as four values, a layout's
elements read from another's, a border color dropped, a mirrored map
wrapped, a blend constant written after the operation, a lock flag changed
to a discard and back, a byte value's order, a registration dropped, a
value chosen by its numbers, a ring's usage, a frame's first lock without
its wait, an indexed draw's base, a strip's count) must give a trace
that differs.

It needs a built tree, whose compiler flags it takes (build/macos,
build/linux or build/linux64; the first there is, or --build). The traces
are kept in <build>/calltrace/. As a pytest module it runs both (the Linux
tests in CI, against the 32-bit Linux build).
"""
import argparse
import difflib
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HERE = ROOT / "tools/tests/render_device/calltrace"
BACKEND = "source/rasterizer/render_device_d3d8.h"
# (the backend's one copy of its state and its replay)
BACKEND_SOURCE = "source/rasterizer/render_device_d3d8.c"
# (the C library the stand-ins use, and the exact IEEE functions the game
# takes from it as they are (port/include/halo_math.h), which some targets
# inline and others call (floor on 32-bit x86): never stubbed)
LIBRARY = {"memset", "memcpy", "memmove", "exit", "printf", "vprintf", "fflush", "mmap", "pow",
           "floor", "ceil", "fabs", "sqrt", "fmod", "floorf", "ceilf", "fabsf", "sqrtf", "fmodf",
           "__stack_chk_fail", "__stack_chk_guard", "__stack_chk_fail_local", "trace", "trace_map", "trace_pow",
           "trace_cos", "trace_sin", "trace_note"}

# (a release build's link-time optimization and profiles: the objects here
# are ordinary ones, read by nm)
UNWANTED = ("-flto", "-fprofile-use", "-fprofile-instr-use", "-fprofile-sample-use")

# --self-test: (the driver run, the file changed: the moved file's path or
# the backend, the text replaced, its replacement, what it shows)
MUTATIONS = [
    ("rasterizer_xbox_plasma_energy", BACKEND,
     "rd_d3d8_stage_state(stage, D3DTSS_ADDRESSU, sampler->address[0]);",
     "rd_d3d8_stage_state(stage, D3DTSS_ADDRESSV, sampler->address[0]);", "U addressing written to V's state"),
    ("rasterizer_xbox_hardware_bitmaps", BACKEND,
     "return IDirect3DTexture8_UnlockRect((IDirect3DTexture8 *)xbox_pointer(texture.id), level) >= 0;",
     "return 1;", "a texture's unlock dropped"),
    ("rasterizer_xbox_hardware_bitmaps", BACKEND,
     "result = IDirect3DTexture8_LockRect((IDirect3DTexture8 *)xbox_pointer(texture.id), level, &rectangle, NULL,\n"
     "\t\t\tD3DLOCK_NOOVERWRITE);",
     "result = IDirect3DTexture8_LockRect((IDirect3DTexture8 *)xbox_pointer(texture.id), level, &rectangle, NULL,\n"
     "\t\t\t0);", "a lock flag changed"),
    ("rasterizer_xbox_hardware_geometry", "source/rasterizer/xbox/rasterizer_xbox_hardware_geometry.c",
     "vertex_buffer->offset = 0;", "vertex_buffer->offset = 1;", "a field written wrong"),
    ("rasterizer_xbox_hardware_geometry", "source/rasterizer/xbox/rasterizer_xbox_hardware_geometry.c",
     "success = rd_buffer_unmap(d3d_vertex_buffer, _rd_buffer_vertices) ? TRUE : FALSE;",
     "success = TRUE;", "a buffer's unlock dropped"),
    ("rasterizer_xbox_hardware_geometry", "source/rasterizer/xbox/rasterizer_xbox_hardware_geometry.c",
     "\t\trasterizer_globals.current_lock_operation = _rasterizer_lock_vertexbuffer_new;\n",
     "", "the lock operation not set"),
    ("rasterizer_xbox_debug", "source/rasterizer/xbox/rasterizer_xbox_debug.c",
     "{ 9, 0, _rd_vertex_float4, _rd_vertex_element_held_bit, offsetof(struct debug_vertex, color), 0 },",
     "{ 9, 0, _rd_vertex_float4, 0, offsetof(struct debug_vertex, color), 0 },", "a held color written at every vertex"),
    ("rasterizer_xbox_widgets", "source/rasterizer/xbox/rasterizer_xbox_widgets.c",
     "vertices[index].color_given = index == 0;", "vertices[index].color_given = TRUE;",
     "a sprite's color given at every corner"),
    ("rasterizer_xbox_widgets", BACKEND,
     "\tif (result == D3DERR_TESTINCOMPLETE)\n\t\treturn 0;\n", "", "an incomplete visibility test read as known"),
    ("rasterizer_xbox_widgets", BACKEND,
     "\tif (value[2] == 0.0f && value[3] == 1.0f)", "\tif (0)", "a pair written as four values"),
    ("rasterizer_xbox_motion_sensor", BACKEND_SOURCE,
     "rd_d3d8.layout_first[rd_d3d8.layout_count] = (uint8_t)rd_d3d8.element_count;",
     "rd_d3d8.layout_first[rd_d3d8.layout_count] = 0;", "a layout's elements read from the first layout's"),
    ("rasterizer_xbox_motion_sensor", "source/rasterizer/xbox/rasterizer_xbox_motion_sensor.c",
     "motion_sensor_sampler(_rd_sampler_border_bit, 0, 0x46000000, 0);",
     "motion_sensor_sampler(_rd_sampler_border_bit, 0, 0, 0);", "the sweep's border color dropped"),
    ("rasterizer_xbox_dynavobgeom", "source/rasterizer/xbox/rasterizer_xbox_dynavobgeom.c",
     "parameters->map_wrapped[map_index] == 2 ? _rd_address_mirror :",
     "parameters->map_wrapped[map_index] == 2 ? _rd_address_wrap :", "a mirrored map wrapped"),
    ("rasterizer_xbox_dynavobgeom", "source/rasterizer/xbox/rasterizer_xbox_dynavobgeom.c",
     "\t\trd_set_blend_constant(meter->tint_color);\n\t\trd_set_blend_parts(_rd_blend_operation_bit, 0, 0, 0, _rd_blend_add);",
     "\t\trd_set_blend_parts(_rd_blend_operation_bit, 0, 0, 0, _rd_blend_add);\n\t\trd_set_blend_constant(meter->tint_color);",
     "a meter's blend constant after its operation"),
    ("rasterizer_xbox_decals", "source/rasterizer/xbox/rasterizer_xbox_decals.c",
     "\t\t_rd_map_no_overwrite,\n", "\t\t_rd_map_discard,\n", "a cache block mapped with a discard"),
    ("rasterizer_xbox_decals", BACKEND_SOURCE,
     "IDirect3DDevice8_SetVertexData4ub(global_d3d_device, reg, value[0], value[1], value[2], value[3]);",
     "IDirect3DDevice8_SetVertexData4ub(global_d3d_device, reg, value[0], value[1], value[3], value[2]);",
     "a byte value's last two swapped"),
    ("rasterizer_xbox_decals", BACKEND_SOURCE,
     "\tIDirect3DVertexBuffer8_Register(header, NULL);\n", "", "a buffer where it is left unregistered"),
    ("rasterizer_xbox_detail_objects", "source/rasterizer/xbox/rasterizer_xbox_detail_objects.c",
     "rd_set_vertex_attribute_as(2, _rd_vertex_float4, cell_position);",
     "rd_set_vertex_attribute(2, cell_position);", "a cell's position given as a value chosen by its numbers"),
    ("rasterizer_xbox_detail_objects", "source/rasterizer/xbox/rasterizer_xbox_detail_objects.c",
     "\t\t_rd_map_discard,\n", "\t\t_rd_map_no_overwrite,\n", "a ring's start mapped with no overwrite"),
    ("rasterizer_xbox_detail_objects", BACKEND,
     "result = IDirect3DDevice8_CreateVertexBuffer(global_d3d_device, bytes, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY,\n"
     "\t\t\t\t0, D3DPOOL_DEFAULT, (D3DVertexBuffer **)&made);",
     "result = IDirect3DDevice8_CreateVertexBuffer(global_d3d_device, bytes, D3DUSAGE_WRITEONLY,\n"
     "\t\t\t\t0, D3DPOOL_DEFAULT, (D3DVertexBuffer **)&made);", "a ring made without its dynamic usage"),
    ("rasterizer_xbox_draw_primitives", "source/rasterizer/xbox/rasterizer_xbox_draw_primitives.c",
     "\t\t\t\tgroup->first_lock ? _rd_map_discard : _rd_map_no_overwrite,",
     "\t\t\t\t_rd_map_no_overwrite,", "a frame's first vertex lock without its wait"),
    ("rasterizer_xbox_draw_primitives", BACKEND_SOURCE,
     "IDirect3DDevice8_SetIndices(global_d3d_device, (D3DIndexBuffer *)xbox_pointer(rd_d3d8.indices.id), base_vertex);",
     "IDirect3DDevice8_SetIndices(global_d3d_device, (D3DIndexBuffer *)xbox_pointer(rd_d3d8.indices.id), 0);",
     "an indexed draw's base vertex dropped"),
    ("rasterizer_xbox_draw_primitives", BACKEND_SOURCE,
     "(index_count - D3DPRIMITIVETOVERTEXCOUNT[primitive][1]) / D3DPRIMITIVETOVERTEXCOUNT[primitive][0]",
     "index_count / D3DPRIMITIVETOVERTEXCOUNT[primitive][0]", "a strip's primitives counted as its indices"),
]


def run(command, **options):
    return subprocess.run(command, cwd=ROOT, check=True, text=True, capture_output=True, **options)


def find_build(build=None):
    for candidate in ([build] if build else
                      [os.environ.get("HALO_CALLTRACE_BUILD"), "build/macos", "build/linux", "build/linux64"]):
        if candidate and (ROOT / candidate / "obj/source").is_dir():
            return candidate
    return None


class Tree:
    """a built tree's compiler: its flags for a file, whether its sources are
    rewritten for LP64 first, and how to link"""

    def __init__(self, build):
        self.build = build
        self.flags, self.rewrite = self.flags_for("source/rasterizer/xbox/rasterizer_xbox_hardware_geometry.c")
        self.target = [flag for flag in self.flags if flag.startswith(("--target", "-m32", "-m64", "--sysroot"))]
        # (the game's objects are built without position independence, as
        # its own link is: no PIE)
        self.link = self.target + (["-fuse-ld=lld", "-no-pie", "-lm"] if sys.platform.startswith("linux") else [])

    def flags_for(self, path):
        line = run(["ninja", "-t", "commands", f"{self.build}/obj/{path[:-2]}.o"]).stdout.strip().split("\n")[-1]
        words = shlex.split(line)
        # (past a launcher, ccache, to the compiler)
        while words and Path(words[0]).name in ("ccache", "sccache", "distcc"):
            words = words[1:]
        words = words[1:]
        kept, skip, source = [], 0, None
        for word in words:
            if skip:
                if skip == "-c":
                    source = word
                skip = 0
            elif word in ("-c", "-o", "-MF"):
                skip = word
            elif word != "-MMD" and not word.startswith(UNWANTED):
                kept.append(word)
        return kept + ["-DD3D8_CALLTRACE"], bool(source and "/lp64/" in source)

    def prepare(self, source, output):
        """a source as the build compiles it (rewritten for LP64 where it is)"""
        if self.rewrite:
            run([sys.executable, "tools/lp64_rewrite.py", "--output", str(output), str(source)])
        else:
            output.write_text(Path(source).read_text())
        return output

    def compile(self, source, output, work, include=None):
        prepared = self.prepare(source, work / (output.stem + ".prepared.c"))
        run(["clang", *(["-I", str(include)] if include else []), *self.flags, "-Wno-everything",
             "-c", str(prepared), "-o", str(output)])


def symbols(objects, defined):
    out = run(["nm", *(["-g"] if defined else ["-u"]), *map(str, objects)]).stdout
    names = set()
    for line in out.split("\n"):
        parts = line.split()
        if not parts or line.endswith(":") or (defined and (len(parts) < 3 or parts[1] in ("U", "w", "v"))):
            continue
        name = parts[-1]
        if sys.platform == "darwin" and name.startswith("_"):
            name = name[1:]
        names.add(name)
    return names


def build_and_run(tree, name, version, source, work, common, include=None):
    tree.compile(source, work / f"{version}.o", work, include)
    objects = [work / f"{version}.o", *common]
    # (trace.c's are the C library's)
    game = [path for path in objects if path.name != "trace.o"]
    missing = symbols(game, False) - symbols(objects, True) - LIBRARY
    # (what the file's inline Direct3D 8 calls reach but its paths never
    # run: stubs that log if they do)
    (work / f"{version}-stubs.c").write_text("void trace(char const *format, ...);\n" + "".join(
        f'void {symbol}(void) {{ trace("stub {symbol}\\n"); }}\n' for symbol in sorted(missing)))
    run(["clang", *tree.target, "-w", "-c", str(work / f"{version}-stubs.c"), "-o", str(work / f"{version}-stubs.o")])
    run(["clang", *tree.link[:len(tree.target)], *map(str, objects), str(work / f"{version}-stubs.o"),
         "-o", str(work / version), *tree.link[len(tree.target):]])
    process = run([str(work / version)], timeout=120)
    text = process.stdout
    (work / f"{version}.txt").write_text(text)
    (work / f"{version}.notes").write_text(process.stderr)
    return text


def common_objects(tree, name, work, include=None, backend_source=None):
    common = []
    for part, source in (("d3d8_log", HERE / "d3d8_log.c"), ("game_log", HERE / "game_log.c"),
                         ("render_device_d3d8", backend_source or ROOT / BACKEND_SOURCE),
                         ("driver", HERE / "drivers" / f"{name}.c")):
        tree.compile(source, work / f"{part}.o", work, include)
        common.append(work / f"{part}.o")
    run(["clang", *tree.target, "-w", "-c", str(HERE / "trace.c"), "-o", str(work / "trace.o")])
    common.append(work / "trace.o")
    return common


def base_trace(tree, name, base=None, folder="calltrace"):
    work = ROOT / tree.build / folder / name
    work.mkdir(parents=True, exist_ok=True)
    if base:
        source = work / "base.c"
        source.write_text(run(["git", "show", f"{base}:source/rasterizer/xbox/{name}.c"]).stdout)
    else:
        source = HERE / "base" / f"{name}.c"
    common = common_objects(tree, name, work)
    return build_and_run(tree, name, "base", source, work, common), work, common


def report(name, before, after, what="the traces differ"):
    if before == after:
        return True
    print(f"{name}: {what}:")
    sys.stdout.writelines(list(difflib.unified_diff(before.splitlines(True), after.splitlines(True),
                                                    "before", "after", n=2))[:60])
    return False


def trace(tree, name, base=None):
    before, work, common = base_trace(tree, name, base)
    after = build_and_run(tree, name, "new", ROOT / f"source/rasterizer/xbox/{name}.c", work, common)
    stubs = after.count("\nstub ") + after.startswith("stub ")
    if report(name, before, after) and not stubs:
        print(f"{name}: identical, {before.count(chr(10))} lines ({tree.build}/calltrace/{name}/)")
        return True
    if stubs:
        print(f"{name}: the trace reached {stubs} stub(s): the driver needs a stand-in")
    return False


# the moved files with no driver (moved before the call trace was): the
# layouts and elements each makes, counted by hand
UNTRACED_LAYOUTS = {"source/rasterizer/xbox/rasterizer_xbox_text.c": (1, 3)}


def layout_room(tree, names):
    """every moved file's layouts and their elements, as its driver made
    them (each file makes its own once, and the driver runs all its paths),
    summed against the transitional backend's room for them: all moved files
    share one pool"""
    header = (ROOT / BACKEND).read_text()
    room = {kind: int(re.search(rf"#define {macro} (\d+)", header).group(1))
            for kind, macro in (("layouts", "RD_D3D8_LAYOUTS"), ("elements", "RD_D3D8_LAYOUT_ELEMENTS"))}
    used = {"layouts": 0, "elements": 0}
    moved = run(["git", "grep", "-l", '#include "rasterizer/render_device_d3d8.h"', "--", "source", "port"]).stdout.split()
    uncounted = [path for path in moved if not path.endswith(("render_device_d3d8.c", "render_device_d3d8.h"))
                 and Path(path).stem not in names and path not in UNTRACED_LAYOUTS]
    if uncounted:
        print(f"layouts: moved files with no driver and no count: {uncounted} (give each a driver)")
        return False
    for layouts, elements in UNTRACED_LAYOUTS.values():
        used["layouts"] += layouts
        used["elements"] += elements
    for name in names:
        notes = (ROOT / tree.build / "calltrace" / name / "new.notes").read_text()
        found = re.search(r"layouts (\d+) elements (\d+)", notes)
        used["layouts"] += int(found.group(1))
        used["elements"] += int(found.group(2))
    fits = all(used[kind] <= room[kind] for kind in room)
    print(f"layouts: the moved files make {used['layouts']} of {room['layouts']}, with "
          f"{used['elements']} of {room['elements']} elements{'' if fits else ': PAST THE ROOM'}")
    return fits


def self_test(tree):
    results = []
    bases = {}
    for index, (name, path, old, new, what) in enumerate(MUTATIONS):
        if name not in bases:
            bases[name] = base_trace(tree, name, folder="calltrace-self-test")
        before, work, _ = bases[name]
        text = (ROOT / path).read_text()
        if text.count(old) != 1:
            print(f"self-test {index}: {what}: its text isn't in {path} once (update MUTATIONS)")
            results.append(False)
            continue
        mutant = work / f"mutant{index}"
        mutant.mkdir(exist_ok=True)
        if path == BACKEND:
            # (the backend changed: found first on the include path)
            (mutant / "rasterizer").mkdir(exist_ok=True)
            header = mutant / "rasterizer/render_device_d3d8.h"
            header.write_text(text.replace(old, new))
            if tree.rewrite:
                tree.prepare(header, header)
            common = common_objects(tree, name, mutant, include=mutant)
            after = build_and_run(tree, name, "mutant", ROOT / f"source/rasterizer/xbox/{name}.c", mutant, common,
                                  include=mutant)
        elif path == BACKEND_SOURCE:
            source = mutant / Path(path).name
            source.write_text(text.replace(old, new))
            common = common_objects(tree, name, mutant, backend_source=source)
            after = build_and_run(tree, name, "mutant", ROOT / f"source/rasterizer/xbox/{name}.c", mutant, common)
        else:
            source = mutant / Path(path).name
            source.write_text(text.replace(old, new))
            common = common_objects(tree, name, mutant)
            after = build_and_run(tree, name, "mutant", source, mutant, common)
        caught = before != after
        print(f"self-test {index}: {what} ({name}): {'caught' if caught else 'NOT CAUGHT'}")
        results.append(caught)
    return all(results)


def drivers():
    return sorted(path.stem for path in (HERE / "drivers").glob("*.c"))


def tree_or_fail():
    build = find_build()
    if not build:
        import pytest
        if os.environ.get("CI"):
            pytest.fail("no built tree (build/macos, build/linux or build/linux64)")
        pytest.skip("no built tree")
    return Tree(build)


def test_calltrace():
    tree = tree_or_fail()
    assert all([trace(tree, name) for name in drivers()])
    assert layout_room(tree, drivers())


def test_self_test():
    assert self_test(tree_or_fail())


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("files", nargs="*", help="a file's name without .c (default: every file with a driver)")
    parser.add_argument("--base", help="compare with the file at this revision, not its copy in calltrace/base/")
    parser.add_argument("--build", help="the built tree whose flags are used (default: the first there is)")
    parser.add_argument("--self-test", action="store_true", help="check the gate catches a few one-line changes")
    arguments = parser.parse_args()
    build = find_build(arguments.build)
    if not build:
        sys.exit("no built tree: build/macos, build/linux or build/linux64 (or --build)")
    tree = Tree(build)
    if arguments.self_test:
        sys.exit(0 if self_test(tree) else 1)
    results = [trace(tree, name, arguments.base) for name in (arguments.files or drivers())]
    if not arguments.files:
        results.append(layout_room(tree, drivers()))
    sys.exit(0 if all(results) else 1)


if __name__ == "__main__":
    main()
