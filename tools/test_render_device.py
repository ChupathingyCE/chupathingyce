#!/usr/bin/env python3
"""render_device.h's contract (docs/renderer/DESIGN.md): its layouts the same
on every target a backend is built for, and every call a backend must
define, in both of the ways one can.

tools/tests/render_device/contract.c is compiled (syntax and layouts only,
nothing linked) for a 64-bit little-endian target, the original Xbox's and
Windows' 32-bit x86, and a 32-bit big-endian PowerPC (the Xbox 360's and the
Wii U's byte order):

- with a backend header (RD_BACKEND_HEADER), as a console port's: every call
  static inline (tools/tests/render_device/stub_backend.h);
- with the calls as ordinary functions, whose definitions must match the
  header's declarations.

A change to a layout or a call's form fails here until the contract, its
stub and RD_INTERFACE_VERSION are changed with it. Needs clang (any
version that knows these targets); skipped without it.

    python3 tools/test_render_device.py
    python3 -m pytest -q tools/test_render_device.py
"""
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TESTS = ROOT / "tools" / "tests" / "render_device"
TARGETS = [
    "x86_64-unknown-linux-gnu",
    "aarch64-apple-macos",
    "i686-pc-windows-msvc",
    "powerpc-unknown-eabi",
]
MODES = {
    "backend header": ['-DRD_BACKEND_HEADER="stub_backend.h"'],
    "functions": ["-DRD_STUB_FUNCTIONS"],
}


def compile_contract(target, flags):
    command = ["clang", f"--target={target}", "-std=gnu11", "-ffreestanding", "-fsyntax-only", "-Wall", "-Wextra",
               "-Werror", "-Wno-unused-function", "-Wno-missing-field-initializers", f"-I{ROOT / 'source'}",
               f"-I{TESTS}", *flags, str(TESTS / "contract.c")]
    return subprocess.run(command, capture_output=True, text=True)


def failures():
    found = []
    for target in TARGETS:
        for mode, flags in MODES.items():
            result = compile_contract(target, flags)
            if result.returncode:
                found.append(f"{target}, {mode}:\n{result.stderr.strip()}")
    return found


def test_render_device_contract():
    import pytest
    if not shutil.which("clang"):
        pytest.skip("clang is not installed")
    problems = failures()
    assert not problems, "\n\n".join(problems)


if __name__ == "__main__":
    if not shutil.which("clang"):
        print("skipped: clang is not installed")
        sys.exit(0)
    problems = failures()
    for problem in problems:
        print(problem, end="\n\n")
    print(f"render_device.h: {len(TARGETS) * len(MODES) - len(problems)} of {len(TARGETS) * len(MODES)} builds keep "
          "the contract")
    sys.exit(1 if problems else 0)
