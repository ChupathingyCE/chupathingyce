"""Check Delta Peer's MUTATORS (docs/delta/peer.md, Mutators).

port/linux/tests/delta_mutators_test.c, compiled with Delta Peer and run: a
host's set of mutators reaches its client whole, in pieces; a new set replaces
it; a lost piece comes with the next pass; a set of none is said; a machine
without the mutators' room says nothing of them and is sent none; and the
wire's reader refuses what is not a piece.

Usage: pytest tools/test_delta_mutators.py
"""

import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "port/linux/tests/delta_mutators_test.c"
SOURCES = [
    "port/linux/src/delta_peer.c",
    "port/linux/src/delta_wire.c",
    "port/linux/src/delta_chat.c",
    "port/linux/src/delta_chat_words.c",
    "port/linux/src/delta_chat_bridge.c",
    "port/third_party/monocypher/monocypher.c",
    "port/third_party/monocypher/monocypher-ed25519.c",
]


def compiler():
    return shutil.which("clang") or shutil.which("gcc") or shutil.which("cc")


def test_delta_mutators(tmp_path):
    cc = compiler()
    if not cc:
        pytest.skip("no C compiler")
    binary = tmp_path / "delta_mutators_test"
    flags = ["-std=gnu11", "-Wall", "-Wextra", "-O1", "-g",
             "-iquote", str(ROOT / "port/linux/include"), "-I", str(ROOT / "port/third_party/monocypher")]
    sources = [str(TEST_SOURCE), *(str(ROOT / source) for source in SOURCES)]
    command = [cc, *flags, "-fsanitize=undefined", "-fno-sanitize-recover=all", *sources, "-o", str(binary)]
    build = subprocess.run(command, capture_output=True, text=True)
    if build.returncode != 0:
        # (a toolchain without the sanitizer: the checks still hold)
        command = [cc, *flags, *sources, "-o", str(binary)]
        build = subprocess.run(command, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
    assert result.returncode == 0 and "ok" in result.stdout, result.stdout + result.stderr
