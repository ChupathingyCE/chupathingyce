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
import re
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
    """The room a mutator adds tags in (port/common/content/game/mutator_tag_memory.c).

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


TAGS_SOURCE = ROOT / "port/common/content/game/mutator_tags.c"
STOCK = ROOT / "port/assets/mutators"


def c_enum_names(header, prefix):
    """An enum's names in their order, the prefix taken off."""
    text = (ROOT / header).read_text()
    return re.findall(rf"^\s*{re.escape(prefix)}([a-z_]+)\b", text, re.MULTILINE)


def c_string_array(name):
    """A `static char const *const NAME[] = { "...", ... };` of mutator_tags.c."""
    text = TAGS_SOURCE.read_text()
    body = re.search(rf"{re.escape(name)}\[\]\s*=\s*\{{(.*?)\}};", text, re.DOTALL)
    assert body, f"mutator_tags.c has no array {name}"
    return re.findall(r'"([^"]*)"', body.group(1))


def test_material_names_follow_the_enum():
    """A name in a mutator is turned into an index, so a table out of step
    with the engine's enum does not fail: it writes to the wrong material.
    The tables must be the enums exactly, in order."""
    materials = c_enum_names("source/game/game_globals.h", "_material_")
    assert materials[0] == "dirt", materials[:3]
    assert c_string_array("mutator_material_type_names") == materials
    responses = c_enum_names("source/items/projectile_definitions.h", "_projectile_material_response_")
    assert c_string_array("mutator_material_response_names") == responses


def allowlist():
    """The groups and fields a mutator may set, read out of mutator_tags.c:
    {group: definition}, {definition: {field: (kind, sub_definition)}}."""
    text = TAGS_SOURCE.read_text()
    groups = dict(re.findall(r'\{\s*"([a-z_]+)",\s*\'[^\']{4}\',\s*&(mutator_[a-z_]+_definition)\s*\}', text))
    definitions = dict(re.findall(
        r"struct mutator_tag_definition const (mutator_[a-z_]+_definition)\s*=\s*\{\s*\"[^\"]*\",\s*"
        r"(mutator_[a-z_]+)\s*\}", text))
    fields = {}
    for definition, array in definitions.items():
        body = re.search(rf"{array}\[\]\s*=\s*\{{(.*?)MUTATOR_FIELDS_END", text, re.DOTALL)
        names = {}
        if body:
            for macro, arguments in re.findall(r"(MUTATOR_[A-Z_]*FIELD)\((.*?)\),?\n", body.group(1), re.DOTALL):
                parts = [part.strip() for part in arguments.replace("\n", " ").split(",")]
                if macro == "MUTATOR_FLAGS_FIELD":
                    names[parts[0].strip('"')] = ("flags", None)
                elif macro in ("MUTATOR_SUB_FIELD", "MUTATOR_SUB_REFERENCE_FIELD", "MUTATOR_SUB_ENUM_FIELD"):
                    names[parts[2]] = ("value", None)
                elif macro == "MUTATOR_SUB_ARRAY_FIELD":
                    names[parts[2]] = ("array", None)
                elif macro == "MUTATOR_ARRAY_FIELD":
                    names[parts[1]] = ("array", None)
                elif macro == "MUTATOR_SUB_BLOCK_FIELD":
                    names[parts[2]] = ("block", parts[-1])
                elif macro == "MUTATOR_BLOCK_FIELD":
                    names[parts[1]] = ("block", parts[-1])
                elif macro == "MUTATOR_COPY_BLOCK_FIELD":
                    names[parts[1]] = ("copy", None)
                else:
                    names[parts[1]] = ("value", None)
        fields[definition] = names
    return groups, fields


def edit_paths(table, prefix=""):
    """The paths a [[tags]] table edits, and whether each is a copy. A where
    picks the tags and is no field; a number an option scales
    ({ value, option }) is one value, not a table of two."""
    for key, value in table.items():
        if not prefix and key in ("group", "tag", "where"):
            continue
        if isinstance(value, dict) and "from" in value:
            yield prefix + key, True
        elif isinstance(value, dict) and "option" in value:
            yield prefix + key, False
        elif isinstance(value, dict):
            yield from edit_paths(value, f"{prefix}{key}.")
        else:
            yield prefix + key, False


def test_stock_mutators_are_in_the_allowlist():
    """Every field the stock mutators set is one this build may set.

    The stock mutators are the ones that ship (port/assets/mutators), so they
    are walked rather than the repository's. A field missing from the
    allowlist refuses the whole mutator, since a mutator stops at its first
    refusal: so this walks every path of every one, rather than taking its
    groups as a sample. (The [death] and [explosion] are no field of a tag:
    the server test plays them.)"""
    stock = sorted(STOCK.glob("*/mutator.toml"))
    assert stock, f"no stock mutators in {STOCK}"
    groups, fields = allowlist()
    missing = []
    for toml_path in stock:
        name = toml_path.parent.name
        with open(toml_path, "rb") as stream:
            mutator = tomllib.load(stream)
        for entry in mutator.get("tags", []):
            definition = groups.get(entry["group"])
            if not definition:
                missing.append(f"{name}: group {entry['group']}")
                continue
            for path, copy in edit_paths(entry):
                parts, here, ok = path.split("."), definition, True
                index = 0
                while index < len(parts):
                    kind, sub = fields.get(here, {}).get(parts[index], (None, None))
                    if kind is None or (copy and index == len(parts) - 1 and kind != "copy"):
                        ok = False
                        break
                    if kind == "block":
                        index += 2  # the element (or "all"), then a field of it
                        here = sub
                        continue
                    # a value or an array (whose element ends the path) ends it
                    break
                if not ok:
                    missing.append(f"{name}: {entry['group']}.{path}")
    assert not missing, "not in mutator_tags.c's allowlist:\n  " + "\n  ".join(missing)


SERVER = ROOT / "build/server-x64/chupathingyce-server"
DEFAULT_MAPS = ROOT.parent / "maps"


def test_stock_mutators_are_played_by_the_server(tmp_path):
    """The whole file layer, run: the dedicated server, headless, loads the
    main menu's map, which scans the mutators, writes the stock ones into
    stock_mutators, and says what it found. Every stock mutator must be found,
    be playable and be on.

    This is the one test that runs port_mutators.c's own writer against
    mutator_tags.c's own check: mutators_test.c makes its edits itself, which
    is how every edit came to be read 4 bytes late (edit_write returned the
    number's offset, and the check took it for the edit's start) and every
    mutator was refused, unnoticed until the code first ran.
    """
    maps = Path(os.environ.get("MUTATOR_MAPS", DEFAULT_MAPS))
    if not SERVER.is_file():
        pytest.skip(f"no dedicated server at {SERVER} (ninja server)")
    if not (maps / "ui.map").is_file():
        pytest.skip(f"no maps at {maps} (MUTATOR_MAPS)")
    data = tmp_path / "data"
    (data / "playlists").mkdir(parents=True)
    (data / "maps").symlink_to(maps)
    shutil.copy(ROOT / "server/playlists/bloodgulch.txt", data / "playlists")
    stock = ["accurized_ma5b", "big_head", "paintball", "revolved_plasma_rifle"]
    environment = dict(os.environ, HALO_DATA_ROOT=str(data), HALO_SAVE_ROOT=str(tmp_path / "saves"),
                       HALO_DEDICATED="playlists/bloodgulch.txt", HALO_DEDICATED_PUBLIC="false",
                       HALO_DEDICATED_CONSOLE="false", HALO_MUTATORS=",".join(stock))
    try:
        run = subprocess.run([str(SERVER)], env=environment, capture_output=True, text=True, timeout=90)
        output = run.stdout + run.stderr
    except subprocess.TimeoutExpired as expired:
        # (the server hosts until it is stopped: the scan is long done by now)
        output = (expired.stdout or b"").decode(errors="replace") + (expired.stderr or b"").decode(errors="replace")
    found = re.search(r"mutators: (\d+) found \((\d+) stock\), (\d+) cannot be played, (\d+) on", output)
    assert found, "the server said nothing of the mutators:\n" + "\n".join(
        line for line in output.splitlines() if "mutator" in line.lower())
    total, stock_found, refused, on = (int(part) for part in found.groups())
    refusals = [line for line in output.splitlines() if "cannot be played" in line and " is on " in line]
    assert refused == 0, "stock mutators refused:\n" + "\n".join(refusals)
    assert stock_found == len(stock) and on == len(stock), found.group(0)
    # the stock folder, written for the player to read and copy
    written = sorted(path.parent.name for path in (data / "stock_mutators").glob("*/mutator.toml"))
    assert written == stock, written
    assert (data / "stock_mutators" / "README.txt").is_file()
    for name in stock:
        assert (data / "stock_mutators" / name / "mutator.toml").read_bytes() == \
            (ROOT / "port/assets/mutators" / name / "mutator.toml").read_bytes(), name


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", default=str(DEFAULT_REPO), help="the mutators to read")
    arguments = parser.parse_args()
    os.environ["MUTATOR_REPO"] = arguments.repo
    return pytest.main([__file__, "-q"])


if __name__ == "__main__":
    sys.exit(main())
