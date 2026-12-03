#!/usr/bin/env python3
"""render_device.h's contract (docs/renderer/DESIGN.md): its layouts and
values the same on every target a backend is built for, and every call a
backend must define, in both of the ways one can.

tools/tests/render_device/contract.c is compiled (syntax, layouts and values
only: nothing is linked or run) for:

- 64-bit little-endian targets (Linux x86_64, macOS arm64);
- 32-bit x86 as Windows has it, and as the original Xbox's build compiles
  (gnu89, Microsoft extensions and compatibility with its 2003 compiler);
- 32-bit big-endian PowerPC (the Xbox 360's and the Wii U's byte order: the
  layouts' sizes and alignment there; byte order itself only a run shows);

each two ways: with a backend header (RD_BACKEND_HEADER), as a console
port's, every call static inline (tools/tests/render_device/stub_backend.h);
and with the calls as ordinary functions. Either way the stub's definitions
compile against the header's declarations. GCC builds it too where there is
one (the host's, devkitPPC's), with -Wunused-function an error in the
backend header's way: an undefined call, or a later minor version's call
declared for a backend that doesn't implement it, fails. The test also checks that the
contract uses every call the header declares, and that the stub defines
them all.

A change to a layout, a value or a call fails here until the contract, its
stub and the version (RD_INTERFACE_MAJOR, RD_INTERFACE_MINOR) change with
it. Needs clang: without it the test fails, rather than passing unseen.

    python3 tools/test_render_device.py
    python3 -m pytest -q tools/test_render_device.py
"""
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADER = ROOT / "source" / "rasterizer" / "render_device.h"
TESTS = ROOT / "tools" / "tests" / "render_device"
TARGETS = {
    "linux x86_64": ["--target=x86_64-unknown-linux-gnu", "-std=gnu11"],
    "macos arm64": ["--target=aarch64-apple-macos", "-std=gnu11"],
    "windows x86": ["--target=i686-pc-windows-msvc", "-std=gnu11"],
    "original xbox": ["--target=i386-pc-windows-msvc", "-std=gnu89", "-march=pentium3", "-fms-extensions",
                      "-fms-compatibility", "-fms-compatibility-version=13.10"],
    "powerpc (big-endian)": ["--target=powerpc-unknown-eabi", "-std=gnu89"],
}
# (a backend header's mode with every warning a console build may make an
# error: a call declared and left undefined, or an unused declaration of a
# later minor version, fails it)
MODES = {
    "backend header": ['-DRD_BACKEND_HEADER="stub_backend.h"', "-DRD_BACKEND_MINOR=0"],
    "functions": ["-DRD_STUB_FUNCTIONS", "-Wno-unused-function"],
}


def compile_contract(flags, compiler="clang"):
    command = [compiler, *flags, "-ffreestanding", "-fsyntax-only", "-Wall", "-Wextra", "-Werror",
               "-Wno-missing-field-initializers", f"-I{ROOT / 'source'}", f"-I{TESTS}", str(TESTS / "contract.c")]
    return subprocess.run(command, capture_output=True, text=True)


def gcc_compilers():
    """GCC (which warns of a static function declared and never defined, as
    clang doesn't): the host's real one, and devkitPPC's where it is"""
    found = []
    for name in ("gcc", "/opt/devkitpro/devkitPPC/bin/powerpc-eabi-gcc"):
        path = shutil.which(name)
        if path:
            version = subprocess.run([path, "--version"], capture_output=True, text=True).stdout
            if "Free Software Foundation" in version:
                found.append(path)
    return found


def declared_calls():
    return re.findall(r"^RD_API [^;(]*?\b(rd_[a-z_]+)\(", HEADER.read_text(), re.M)


def failures():
    found = []
    calls = declared_calls()
    contract = (TESTS / "contract.c").read_text().split("every call */", 1)[-1]
    stub = (TESTS / "stub_backend.h").read_text()
    for call in calls:
        if not re.search(rf"\b{call}\(", contract):
            found.append(f"contract.c does not use {call}")
        if not re.search(rf"^RD_API [^\n]*\b{call}\(", stub, re.M):
            found.append(f"stub_backend.h does not define {call}")
    for target, target_flags in TARGETS.items():
        for mode, flags in MODES.items():
            result = compile_contract([*target_flags, *flags])
            if result.returncode:
                found.append(f"{target}, {mode}:\n{result.stderr.strip()}")
    for compiler in gcc_compilers():
        for mode, flags in MODES.items():
            result = compile_contract(["-std=gnu89", *flags], compiler)
            if result.returncode:
                found.append(f"{compiler}, {mode}:\n{result.stderr.strip()}")
    return found, len(calls)


def test_render_device_contract():
    assert shutil.which("clang"), "clang is needed for render_device.h's contract"
    problems, _ = failures()
    assert not problems, "\n\n".join(problems)


if __name__ == "__main__":
    if not shutil.which("clang"):
        sys.exit("clang is needed for render_device.h's contract")
    problems, calls = failures()
    for problem in problems:
        print(problem, end="\n\n")
    builds = (len(TARGETS) + len(gcc_compilers())) * len(MODES)
    print(f"render_device.h: {calls} calls; {'problems above' if problems else f'{builds} builds keep the contract'}")
    sys.exit(1 if problems else 0)
