"""Halo 2's string id resolver (port/common/halo2/definitions/string_ids_halo2.c).

Kirk's string id constants (K/include/base/string_handles.h @3768648) are
the Xbox's numbers. HALO2_STRING_ID_LIST (string_ids_halo2.h) lists them with their text, and
the resolver gives an MCC map's own number for the same text.

- The list is Kirk's header, every constant in it, with the same values.
- With HALO_H2_XBOX_MAPS: each constant's text is the Xbox Lockout's
  string at that id (and the id's high byte is the text's length).
- With HALO_H2_MCC_MAPS: string_ids_halo2.c is compiled with a stand-in for
  the MCC reader that serves the string table of MCC's Lockout and
  01b_spacestation (read here by tools/tag_diff.py's H2Mcc), and its
  answers for every constant equal this file's own search (the first string
  with that text); a constant the map lacks gives NONE. With no MCC map
  loaded the resolver gives each constant back.

Skipped without the folders (the header check needs Kirk's decomp at
HALO_H2_KIRK, default the h2engine-work checkout). Nothing is written to
the maps.
"""
import os
import re
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
INC = ROOT / "port/common/halo2/definitions/string_ids_halo2.h"
KIRK = Path(os.environ.get("HALO_H2_KIRK", "/Volumes/NVMe/chupathingyce-work/h2engine-work/kirk"))
XBOX = os.environ.get("HALO_H2_XBOX_MAPS")
MCC = os.environ.get("HALO_H2_MCC_MAPS")


def rows():
    out = []
    for m in re.finditer(r'^\tENTRY\((\w+), (0x[0-9a-f]+), "([^"]*)"\) \\$', INC.read_text(), re.M):
        out.append((m.group(1), int(m.group(2), 16), m.group(3)))
    return out


def other_rows():
    """HALO2_STRING_ID_OTHER_LIST: Kirk's constants kept outside string_handles.h"""
    out = []
    for m in re.finditer(r'^\tOTHER\((\w+), (0x[0-9a-f]+), "([^"]*)", "([^"]+)"\)', INC.read_text(), re.M):
        out.append((m.group(1), int(m.group(2), 16), m.group(3), m.group(4)))
    return out


def all_rows():
    return rows() + [(n, v, t) for n, v, t, _ in other_rows()]


def test_other_rows_are_kirks():
    if not KIRK.exists():
        pytest.skip("no Kirk decomp")
    assert other_rows()
    for name, value, _, file in other_rows():
        kirk = re.findall(r'^\s*(?:enum \{ )?' + name + r'\s*=\s*(0x[0-9a-fA-F]+)', (KIRK / file).read_text(), re.M)
        assert [int(v, 16) for v in kirk] == [value], name
    # none of them repeats a number of the main list
    assert not {v for _, v, _ in rows()} & {v for _, v, _, _ in other_rows()}


def test_rows_are_kirks():
    header = KIRK / "include/base/string_handles.h"
    if not header.exists():
        pytest.skip("no Kirk decomp")
    kirk = [(n, int(v, 16)) for n, v in re.findall(r'^\s*(_\w+)\s*=\s*(0x[0-9a-fA-F]+)', header.read_text(), re.M)]
    assert [(n, v) for n, v, _ in rows()] == kirk


def test_text_is_the_xboxs():
    if not XBOX:
        pytest.skip("HALO_H2_XBOX_MAPS not set")
    from tag_diff import H2Xbox
    x = H2Xbox(XBOX, "lockout")
    for name, sid, text in all_rows():
        assert x.string(sid) == text, name
        assert sid >> 24 == len(text), name


HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int boolean;
static char **strings; static unsigned long count; static int loaded;
boolean halo2_mcc_loaded(void) { return loaded; }
unsigned long halo2_mcc_load_number(void) { return (unsigned long)loaded; }
unsigned long halo2_mcc_string_count(void) { return loaded ? count : 0; }
char const *halo2_mcc_string(unsigned long id)
{
	unsigned long i = id & 0xFFFFFF;
	if (!loaded || !id || id == 0xFFFFFFFFUL || i >= count) return "";
	return strings[i];
}
void platform_log(char const *format, ...) { (void)format; }
long string_id_halo2_resolve(long xbox_id);
int main(int argc, char **argv)
{
	FILE *f = fopen(argv[1], "rb"); char line[512]; unsigned long i;
	long ids[1024]; int n = 0;
	for (i = 2; i < (unsigned long)argc; i++) ids[n++] = strtol(argv[i], NULL, 16);
	for (i = 0; i < (unsigned long)n; i++) printf("%lx ", (unsigned long)string_id_halo2_resolve(ids[i]));
	printf("\n");
	fgets(line, sizeof line, f); count = strtoul(line, NULL, 10);
	strings = calloc(count, sizeof(char *));
	for (i = 0; i < count; i++)
	{
		size_t l;
		fgets(line, sizeof line, f); l = strlen(line);
		if (l && line[l - 1] == '\n') line[--l] = 0;
		strings[i] = strdup(line);
	}
	loaded = 1;
	for (i = 0; i < (unsigned long)n; i++) printf("%lx ", (unsigned long)(unsigned long)string_id_halo2_resolve(ids[i]) & 0xFFFFFFFFUL);
	printf("\n");
	return 0;
}
"""


@pytest.fixture(scope="module")
def resolver(tmp_path_factory):
    tmp = tmp_path_factory.mktemp("sid")
    (tmp / "cseries.h").write_text("#define TRUE 1\n#define FALSE 0\n#define NONE -1L\n"
                                   "typedef int boolean;\n#define NUMBEROF(a) (sizeof(a) / sizeof((a)[0]))\n")
    mcc = tmp / "mcc"
    mcc.mkdir()
    (mcc / "halo2_mcc.h").write_text("boolean halo2_mcc_loaded(void);\nunsigned long halo2_mcc_string_count(void);\n"
                                     "char const *halo2_mcc_string(unsigned long string_id);\n"
                                     "unsigned long halo2_mcc_load_number(void);\n")
    defs = tmp / "defs"
    defs.mkdir()
    for name in ("string_ids_halo2.c", "string_ids_halo2.h"):
        (defs / name).write_text((ROOT / "port/common/halo2/definitions" / name).read_text())
    # the .c includes "../mcc/halo2_mcc.h"
    (tmp / "harness.c").write_text(HARNESS)
    exe = tmp / "resolver"
    subprocess.run(["cc", "-std=gnu99", "-Wall", "-Werror", "-Wno-unused-function", "-DHALO_HALO2", "-I", str(tmp),
                    "-o", str(exe), str(tmp / "harness.c"), str(defs / "string_ids_halo2.c")], check=True)
    return tmp, exe


@pytest.mark.parametrize("name", ["lockout", "01b_spacestation"])
def test_mcc_resolves(resolver, name):
    if not MCC:
        pytest.skip("HALO_H2_MCC_MAPS not set")
    from tag_diff import H2Mcc
    tmp, exe = resolver
    m = H2Mcc(MCC, name)
    table = [m.string(i) if i else "" for i in range(m.sid_count)]
    assert all("\n" not in t for t in table)
    (tmp / f"{name}.txt").write_text(f"{len(table)}\n" + "".join(t + "\n" for t in table))
    first = {}
    for i, t in enumerate(table):
        if t:
            first.setdefault(t, i)
    want = []
    for _, sid, text in all_rows():
        i = first.get(text)
        want.append("ffffffff" if i is None else f"{(len(text) << 24) | i:x}")
    out = subprocess.run([str(exe), str(tmp / f"{name}.txt")] + [f"{sid:x}" for _, sid, _ in all_rows()],
                         check=True, capture_output=True, text=True, timeout=60).stdout.split("\n")
    assert out[0].split() == [f"{sid:x}" for _, sid, _ in all_rows()]  # no MCC map: the constants themselves
    assert out[1].split() == want
    # the finding the resolver exists for: walk_front is another number on MCC
    walk = [w for (n, _, _), w in zip(rows(), want) if n == "_animation_move_forward_slow"]
    assert walk and walk[0] != "a000521"
