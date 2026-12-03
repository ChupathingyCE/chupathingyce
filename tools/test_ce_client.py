"""Runs the C tests of our client's side of Halo Custom Edition 1.0.10's
connection (port/linux/src/ce_client.c, with the shared wire in
ce_wire.c) against our dedicated server's side of the same wire
(server/platform/ce_transport.c), in one process on a made-up clock with
packets lost on the way (port/linux/tests/ce_client_test.c). Nothing goes
on a network.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
"""
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent

SOURCES = [ROOT / "port" / "linux" / "tests" / "ce_client_test.c", ROOT / "port" / "linux" / "src" / "ce_client.c",
           ROOT / "port" / "linux" / "src" / "ce_wire.c", ROOT / "server" / "platform" / "ce_transport.c",
           ROOT / "server" / "platform" / "ce_messages.c"]


def test_ce_client(tmp_path):
    """Builds the client's side and the server's together, warnings as
    errors (with the address and undefined behavior sanitizers where the
    compiler has them), and runs the tests."""
    if sys.platform == "win32":
        pytest.skip("the server's side is built with POSIX threads and sockets' headers")
    cc = next((path for path in map(shutil.which, ("clang", "cc", "gcc")) if path), None)
    if not cc:
        pytest.skip("no C compiler")
    binary = tmp_path / "ce_client_test"
    flags = ["-std=gnu11", "-Wall", "-Wextra", "-Werror", "-O1", "-g"]
    libraries = ["-lpthread", "-lm"]
    build = subprocess.run([cc, *flags, "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                            *map(str, SOURCES), *libraries, "-o", str(binary)], capture_output=True, text=True)
    if build.returncode != 0:
        build = subprocess.run([cc, *flags, *map(str, SOURCES), *libraries, "-o", str(binary)],
                               capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
    assert result.returncode == 0 and "ok" in result.stdout, result.stdout + result.stderr
