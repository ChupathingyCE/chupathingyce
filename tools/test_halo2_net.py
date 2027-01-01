"""Halo 2's network layer alone (port/common/halo2/net).

The layer's units are compiled with small harnesses and no other game code.

- Round trips (tools/halo2_net_reference/round_trip.c): every registered
  message type is encoded from random records, decoded and encoded again;
  the second encoding must be the first bit for bit, and every stream cut
  short of the whole message must be refused.
- Kirk's bytes (tools/halo2_net_reference/kirk_reference.cpp): when Kirk's
  decomp is found (kirk/ beside the game tree, or HALO_H2_KIRK), his own
  bitstream and message codecs (commit 3768648) are compiled beside ours
  from a copy with `long` spelled `int` (prepare_kirk.py). The same records
  must encode to the same bytes, the same bytes (written or random) must
  decode to the same records with the same verdict, and random runs of raw
  stream writes and reads must agree bit for bit. Without Kirk's tree that
  half is skipped."""
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
NET = ROOT / "port/common/halo2/net"
REFERENCE = Path(__file__).resolve().parent / "halo2_net_reference"
UNITS = [NET / "bitstream_halo2.c", NET / "network_messages_halo2.c"]
ITERATIONS = "300"


def kirk_tree():
    named = os.environ.get("HALO_H2_KIRK")
    candidates = [Path(named)] if named else []
    candidates += [ROOT.parent / "kirk", ROOT / "kirk"]
    for candidate in candidates:
        if (candidate / "src/network/network_messages_connection.cpp").is_file():
            return candidate
    return None


def compiler(name):
    found = shutil.which(name)
    if not found:
        pytest.skip("no %s" % name)
    return found


def run(command, **kwargs):
    result = subprocess.run(command, capture_output=True, text=True, timeout=600, **kwargs)
    assert result.returncode == 0, "%s\n%s%s" % (" ".join(map(str, command[:3])), result.stdout[-4000:], result.stderr[-4000:])
    return result.stdout


@pytest.fixture(scope="module")
def work():
    with tempfile.TemporaryDirectory(prefix="halo2-net-") as folder:
        yield Path(folder)


def test_units_compile_alone_and_warning_free(work):
    cc = compiler("cc")
    for unit in UNITS:
        run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic", "-DHALO_HALO2", "-c", str(unit),
             "-o", str(work / (unit.stem + ".o"))])


def test_every_message_type_round_trips(work):
    cc = compiler("cc")
    binary = work / "round_trip"
    run([cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-DHALO_HALO2", "-I", str(NET),
         str(REFERENCE / "round_trip.c"), *map(str, UNITS), "-o", str(binary)])
    output = run([str(binary), ITERATIONS])
    assert "35 types, 0 failures" in output, output
    for line in output.splitlines():
        if line.startswith("type "):
            assert " 0 round trips" not in line, line


def test_encoding_is_kirks_byte_for_byte(work):
    kirk = kirk_tree()
    if kirk is None:
        pytest.skip("Kirk's decomp not found (kirk/ beside the game tree, or HALO_H2_KIRK)")
    cc, cxx = compiler("cc"), compiler("c++")
    copy = work / "kirk"
    folders = run(["python3", str(REFERENCE / "prepare_kirk.py"), str(kirk), str(copy)]).split()
    includes = ["-I" + str(REFERENCE / "shim")] + ["-I" + folder for folder in folders]
    flags = ["-std=c++17", "-O1", "-w", "-fshort-wchar", "-fsigned-char", "-fms-extensions",
             "-include", str(REFERENCE / "shim/prefix.h")]
    objects = []
    sources = sorted((copy / "src").glob("*.cpp")) + [REFERENCE / "stubs.cpp"]
    for source in sources:
        if source.name == "network_session_codecs.cpp":
            continue  # (only its player codecs, cut into kirk_player_codecs.cpp)
        objects.append(work / (source.stem + ".o"))
        run([cxx, *flags, *includes, "-c", str(source), "-o", str(objects[-1])])
    objects.append(work / "kirk_reference.o")
    run([cxx, *flags, *includes, "-I", str(NET), "-c", str(REFERENCE / "kirk_reference.cpp"), "-o", str(objects[-1])])
    for unit in UNITS:
        objects.append(work / ("ours_" + unit.stem + ".o"))
        run([cc, "-std=c11", "-O1", "-DHALO_HALO2", "-c", str(unit), "-o", str(objects[-1])])
    binary = work / "kirk_reference"
    run([cxx, *map(str, objects), "-o", str(binary)])
    output = run([str(binary), ITERATIONS])
    assert "35 types, 0 failures" in output, output
    assert "raw stream: 3000 rounds" in output, output
