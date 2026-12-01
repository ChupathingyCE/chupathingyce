"""Check the draw-stream hash (debug.draw_hash, #1553):

- its arithmetic (port/linux/src/draw_hash.h), by its own tests
  (port/linux/tests/draw_hash_test.c): equal inputs hash the same, a changed
  byte, float or part does not, NaNs are one value, the set ignores order
  and the stream does not, and the constants and inputs read from an Xbox
  vertex program;
- that draw_hash.h reads an instruction's fields where nv2a_vsh.c, which
  turns the programs into shaders, reads them;
- that the renderer hashes every draw, clear and present it is given
  (d3d8_gl.c), only with the setting on, and that the settings exist;
- tools/draw_hash.py's reading of the game's lines and its verdicts.

Needs only a C compiler. Usage: test_draw_hash.py [--cc clang]
"""

import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))

import draw_hash  # noqa: E402

SOURCE = ROOT / "port/linux/src"


def compiler(preferred=None):
    for name in ([preferred] if preferred else []) + ["clang", "cc", "gcc"]:
        path = shutil.which(name)
        if path:
            return path
    return None


def run_unit(cc):
    with tempfile.TemporaryDirectory() as directory:
        program = Path(directory) / "draw_hash_test"
        subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2", "-I", str(SOURCE),
                        str(ROOT / "port/linux/tests/draw_hash_test.c"), "-o", str(program)], check=True)
        result = subprocess.run([str(program)], capture_output=True, text=True)
        return result.returncode, result.stdout


def check_fields():
    """draw_hash.h's fields of an instruction are nv2a_vsh.c's"""
    failures = []
    ours = (SOURCE / "draw_hash.h").read_text()
    theirs = (SOURCE / "nv2a_vsh.c").read_text()
    fields = {
        "constant index": ("1, 13, 8", "field(instruction, 1, 13, 8)"),
        "input index": ("1, 9, 4", "field(instruction, 1, 9, 4)"),
        "mac": ("1, 21, 4", "field(instruction, 1, 21, 4)"),
        "ilu": ("1, 25, 3", "field(instruction, 1, 25, 3)"),
        "A's source": ("2, 26, 2", "field(instruction, 2, 26, 2)"),
        "B's source": ("2, 11, 2", "field(instruction, 2, 11, 2)"),
        "C's source": ("3, 28, 2", "field(instruction, 3, 28, 2)"),
        "relative": ("3, 1, 1", "field(instruction, 3, 1, 1)"),
        "last": ("3, 0, 1", "field(instructions + count++ * 4, 3, 0, 1)"),
    }
    for name, (mine, nv2a) in fields.items():
        if f"draw_hash_field(instruction, {mine})" not in ours:
            failures.append(f"draw_hash.h reads no {name} at {mine}")
        if nv2a not in theirs:
            failures.append(f"nv2a_vsh.c reads its {name} elsewhere than {mine}")
    # (the operations' numbers: mov 1, add 3, mad 4, arl 13; the sources'
    # temporary 1, input 2, constant 3)
    enums = re.sub(r"\s+", " ", theirs)
    if "_mac_nop, _mac_mov, _mac_mul, _mac_add, _mac_mad," not in enums or "_mac_sge, _mac_arl," not in enums:
        failures.append("nv2a_vsh.c's MAC operations are numbered otherwise")
    if "_mux_unknown, _mux_temporary, _mux_input, _mux_constant," not in enums:
        failures.append("nv2a_vsh.c's operand sources are numbered otherwise")
    return failures


def check_renderer():
    """every way a draw reaches the renderer is hashed, behind the switch"""
    failures = []
    gl = (SOURCE / "d3d8_gl.c").read_text()
    for entry, call in (("void WINAPI D3DDevice_DrawVertices(", "draw_hash_draw(0,"),
                        ("void WINAPI D3DDevice_DrawIndexedVertices(", "draw_hash_draw(1,"),
                        ("void WINAPI D3DDevice_End(void)", "draw_hash_draw(2,"),
                        ("void WINAPI D3DDevice_Clear(", "draw_hash_clear("),
                        ("void WINAPI D3DDevice_Present(", "draw_hash_present(")):
        start = gl.find(entry)
        body = gl[start:gl.find("\n}\n", start)] if start >= 0 else ""
        if call not in body:
            failures.append(f"{entry.split('(')[0]} does not call {call}")
        elif f"if (draw_hash_enabled())\n\t\t{call}" not in body and f"if (draw_hash_enabled())\n\t\t{call}" \
                not in body.replace("\t\t\t", "\t\t"):
            failures.append(f"{entry.split('(')[0]} calls {call} without debug.draw_hash")
    # (the draws reach bgfx, Vulkan and the consoles' renderers from these
    # entry points: no other draws)
    for name in ("D3DDevice_DrawVerticesUP", "D3DDevice_DrawIndexedVerticesUP"):
        if f"WINAPI {name}(" in gl:
            failures.append(f"{name} draws without the hash")
    config = (SOURCE / "port_config.c").read_text()
    for name, variable in (("debug.draw_hash", "HALO_DRAW_HASH"), ("debug.draw_hash_trace", "HALO_DRAW_HASH_TRACE"),
                           ("debug.fixed_step", "HALO_FIXED_STEP")):
        if f'{{ "{name}", ' not in config or f'"{variable}"' not in config:
            failures.append(f"no setting {name} ({variable})")
    readme = (ROOT / "port/linux/README.md").read_text()
    for name in ("debug.draw_hash", "debug.fixed_step"):
        if f"`{name}`" not in readme:
            failures.append(f"port/linux/README.md has no {name}")
    return failures


def line(frame, tick, draws, stream, draw_set, picture):
    return (f"chupathingyce: draw hash: frame {frame} tick {tick} draws {draws} clears 1 stream {stream:016x} "
            f"set {draw_set:016x} picture {picture if picture == '-' else format(picture, '016x')}\n")


def check_tool():
    failures = []
    text = "noise\n" + line(1, -1, 0, 1, 0, "-") + "".join(line(n, 300, 5, 0xab, 0xcd, 0xef) for n in range(2, 9))
    frames = draw_hash.parse(text)
    if len(frames) != 8 or frames[0]["picture"] is not None or frames[1]["stream"] != f"{0xab:016x}":
        failures.append(f"parse: {frames[:2]}")
    held = draw_hash.settled(frames, 6)
    if not held or held["frame"] != 8:
        failures.append(f"settled: {held}")
    if draw_hash.settled(frames[:5], 6) is not None:
        failures.append("settled: five frames held as six")
    base = dict(frames[-1])
    moved = dict(base, stream="1" * 16)
    other = dict(moved, set="2" * 16)
    unseen = dict(other, picture="3" * 16)
    for second, expected in ((base, "same"), (moved, "same draws"), (other, "same picture"), (unseen, "different"),
                             (None, "no hash")):
        got = draw_hash.verdict(base, second)
        if got != expected:
            failures.append(f"verdict: {got}, not {expected}")
    # (no pictures, from a renderer that cannot read them back: the draws decide)
    blind = dict(base, picture=None)
    if draw_hash.verdict(blind, dict(blind, stream="1" * 16)) != "same draws" or \
            draw_hash.verdict(blind, dict(blind, set="1" * 16)) != "different":
        failures.append("verdict without pictures")
    # (--repeat: the ticks two runs of A differ on are left out)
    kept = draw_hash.without({"same": [1, 2, 3], "different": [4, 5]}, {2, 4, 5})
    if kept != {"same": [1, 3]}:
        failures.append(f"without: {kept}")
    if draw_hash.ranges([1, 2, 3, 7, 9, 10]) != "1-3 7 9-10":
        failures.append(f"ranges: {draw_hash.ranges([1, 2, 3, 7, 9, 10])}")
    return failures


def test_draw_hash():
    failures = check_fields() + check_renderer() + check_tool()
    cc = compiler()
    if cc:
        code, output = run_unit(cc)
        if code:
            failures.append(output)
    assert not failures, "\n".join(failures)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc")
    arguments = parser.parse_args()
    failures = check_fields() + check_renderer() + check_tool()
    cc = compiler(arguments.cc)
    if not cc:
        failures.append("no C compiler")
    else:
        code, output = run_unit(cc)
        print(output, end="")
        if code:
            failures.append("draw_hash_test failed")
    for failure in failures:
        print(f"FAIL {failure}")
    print("ok" if not failures else f"{len(failures)} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
