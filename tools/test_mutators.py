"""Check the mutators' checks and the mutator.toml files they read.

Two things, neither of which needs a map or the game itself:

- port/linux/tests/mutators_test.c, compiled and run with the sanitizers: one
  tag edit's bytes are read as port/common/content/host/port_mutators.c writes them,
  bytes that are not an edit are refused rather than read past, and a kind
  this build does not play yet is refused with a line saying which.
- the real mutators (../clmb-mutator-repo, where they are beside this
  checkout) are read as TOML and their formats and sections are ones this
  file knows. A mutator using something new makes this fail, so that the port
  is told about it rather than playing it in part.

Usage: python3 tools/test_mutators.py [--repo ../clmb-mutator-repo]
Or: pytest tools/test_mutators.py
"""

import argparse
import os
import shutil
import subprocess
import sys
import tomllib
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "port/linux/tests/mutators_test.c"
GAME_SOURCE = ROOT / "port/common/content/game/mutators.c"
MEMORY_SOURCE = ROOT / "port/common/content/game/mutator_tag_memory.c"
MEMORY_TEST = ROOT / "port/linux/tests/mutator_tag_memory_test.c"
DEFAULT_REPO = ROOT.parent / "clmb-mutator-repo"

# the formats the phases of the port play, and what each adds. A mutator.toml
# of a later format is refused by port_mutators.c with a line saying so: these
# are here so that a new format in the repository is noticed
FORMATS = {
    2: "tag edits",
    3: "an add-on's vehicle and its placements",
    4: "an add-on's weapon",
    5: "a native HS script",
    6: "poses",
    7: "decals, all elements, options and [death]",
}

# the format this build plays (port_mutators.c's MUTATORS_FORMAT)
PLAYED_FORMAT = 6

# the keys that mark a feature this build reads but does not play: a mutator
# with one is refused by that key rather than by its format number
UNPLAYED_KEYS = ("addon", "addon_weapon_menu", "place", "script", "death", "explosion")

# the top-level keys and tables a mutator.toml may have. addon and
# addon_weapon_menu mark an add-on (an add-on's weapon names no placement, so
# place alone does not mark one)
KNOWN_KEYS = {"name", "id", "version", "authors", "description", "format",
              "tags", "pose", "option", "place", "script", "death", "explosion",
              "addon", "addon_weapon_menu"}


def compiler():
    return shutil.which("clang") or shutil.which("gcc") or shutil.which("cc")


def test_edit_bytes(tmp_path):
    """The C checks (port/linux/tests/mutators_test.c)."""
    cc = compiler()
    if not cc:
        pytest.skip("no C compiler")
    binary = tmp_path / "mutators_test"
    flags = ["-std=gnu11", "-Wall", "-Wextra", "-Werror", "-O1", "-g", "-DHALO_PORT_MUTATORS"]
    command = [cc, *flags, "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
               str(TEST_SOURCE), str(GAME_SOURCE), "-o", str(binary)]
    build = subprocess.run(command, capture_output=True, text=True)
    if build.returncode != 0:
        # (a toolchain without the sanitizers: the checks still hold)
        command = [cc, *flags, str(TEST_SOURCE), str(GAME_SOURCE), "-o", str(binary)]
        build = subprocess.run(command, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
    assert result.returncode == 0 and "ok" in result.stdout, result.stdout + result.stderr


def test_tag_memory(tmp_path):
    """The room a mutator adds tags in (port/linux/game/mutator_tag_memory.c).

    A leaf unit: it needs only a few of cseries' types, so the shim below
    stands in for them and the allocator is checked on its own, with the
    sanitizers, without the game.
    """
    cc = compiler()
    if not cc:
        pytest.skip("no C compiler")
    shim = tmp_path / "cseries.h"
    shim.write_text(
        "#ifndef CSERIES_SHIM\n#define CSERIES_SHIM\n"
        "typedef unsigned char byte;\ntypedef int boolean;\n"
        "#define TRUE 1\n#define FALSE 0\n#endif\n")
    errors = tmp_path / "cseries"
    errors.mkdir()
    (errors / "errors.h").write_text("#ifndef ERRORS_SHIM\n#define ERRORS_SHIM\n#endif\n")
    binary = tmp_path / "mutator_tag_memory_test"
    flags = ["-std=gnu11", "-Wall", "-Wextra", "-Werror", "-O1", "-g", "-DHALO_PORT_MUTATORS",
             f"-I{tmp_path}"]
    command = [cc, *flags, "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
               str(MEMORY_TEST), str(MEMORY_SOURCE), "-o", str(binary)]
    build = subprocess.run(command, capture_output=True, text=True)
    if build.returncode != 0:
        command = [cc, *flags, str(MEMORY_TEST), str(MEMORY_SOURCE), "-o", str(binary)]
        build = subprocess.run(command, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
    assert result.returncode == 0 and "ok" in result.stdout, result.stdout + result.stderr


def mutator_folders(repo):
    if not repo.is_dir():
        return []
    return sorted(path for path in repo.iterdir() if (path / "mutator.toml").is_file())


def test_real_mutators_are_read():
    """Every mutator in the repository is TOML this build's reader knows."""
    repo = Path(os.environ.get("MUTATOR_REPO", DEFAULT_REPO))
    folders = mutator_folders(repo)
    if not folders:
        pytest.skip(f"no mutators in {repo}")
    for folder in folders:
        with open(folder / "mutator.toml", "rb") as stream:
            mutator = tomllib.load(stream)
        name = folder.name
        unknown = set(mutator) - KNOWN_KEYS
        assert not unknown, f"{name}: mutator.toml has keys this build does not know: {sorted(unknown)}"
        fmt = mutator.get("format")
        assert fmt in FORMATS, f"{name}: format {fmt!r} is not one of {sorted(FORMATS)}"
        identifier = mutator.get("id", name)
        assert all(character.islower() or character.isdigit() or character == "_"
                   for character in identifier), f"{name}: id {identifier!r} is not an id a setting can name"
        # a mutator this build's format covers must name only what it plays,
        # or name a feature that is refused by its own key
        if fmt <= PLAYED_FORMAT:
            unplayed = [key for key in UNPLAYED_KEYS if key in mutator]
            if not unplayed:
                assert "tags" in mutator or "pose" in mutator, \
                    f"{name}: format {fmt} changes nothing this build plays"


def test_phase_one_corpus():
    """The mutators this build plays, and those it refuses, and why.

    With poses in (phase 2), every mutator in the repository is of a format
    this build reads: what it cannot play it refuses by the feature's own key
    instead, which names what is missing. This records which is which, so that
    a phase landing without its mutators playing is noticed.
    """
    repo = Path(os.environ.get("MUTATOR_REPO", DEFAULT_REPO))
    folders = mutator_folders(repo)
    if not folders:
        pytest.skip(f"no mutators in {repo}")
    played, by_format, by_feature = [], [], []
    for folder in folders:
        with open(folder / "mutator.toml", "rb") as stream:
            mutator = tomllib.load(stream)
        if mutator.get("format", 1) > PLAYED_FORMAT:
            by_format.append(folder.name)
        elif any(key in mutator for key in UNPLAYED_KEYS):
            by_feature.append(folder.name)
        else:
            played.append(folder.name)
    assert played == ["accurized_ma5b", "big_head", "revolved_plasma_rifle"], played
    assert by_format == [], by_format
    assert by_feature == ["dmr", "falcon", "grappling_hook", "third_person"], by_feature


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", default=str(DEFAULT_REPO), help="the mutators to read")
    arguments = parser.parse_args()
    os.environ["MUTATOR_REPO"] = arguments.repo
    return pytest.main([__file__, "-q"])


if __name__ == "__main__":
    sys.exit(main())
