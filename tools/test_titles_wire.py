"""Titles on the Delta wire (port/linux/src/delta_wire.c): internal and
additive (docs/delta/registry.json, titles, wire).

- a Halo 1 HELLO and WELCOME are byte for byte what they were before titles
  (no title byte, no second capability word, no title tail);
- another title's HELLO says it in the byte after the local players and
  adds the second capability word; its WELCOME adds the title tail;
- each reads back, and a reader of the old sizes (a build before titles)
  takes the first fields as they were;
- a Halo 1 title written as 1 goes on the wire as 0 (not said).

Needs a C compiler; no game assets.
"""

import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent

PROGRAM = r"""
#include "delta_wire.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, text) do { if (!(condition)) { printf("FAIL: %s\n", text); failures++; } } while (0)

int main(void)
{
	unsigned char data[DELTA_WIRE_MAXIMUM_DATAGRAM];
	struct delta_wire_hello hello, read_hello;
	struct delta_wire_welcome welcome, read_welcome;
	struct delta_wire_header header;
	int size, halo_size;

	memset(&hello, 0, sizeof(hello));
	hello.capabilities = 0x0FFFFFFFu;
	hello.legacy_version = 44;
	hello.machine_index = 1;
	strcpy(hello.build, "ChupathingyCE 0.9.3");
	hello.modes = 3;
	hello.local_players = 2;
	hello.title = 1;
	halo_size = delta_wire_write_hello(data, 7, &hello);
	CHECK(halo_size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_HELLO_SIZE + 19 + DELTA_WIRE_MODES_SIZE +
		DELTA_WIRE_LOCAL_PLAYERS_SIZE, "a Halo 1 HELLO is its old size");
	CHECK(data[DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_HELLO_SIZE + 19 + DELTA_WIRE_MODES_SIZE + 1] == 0,
		"Halo 1's title goes as 0");
	CHECK(delta_wire_read_header(data, halo_size, &header) && delta_wire_read_hello(data + DELTA_WIRE_HEADER_SIZE,
		header.length, &read_hello), "a Halo 1 HELLO reads");
	CHECK(read_hello.title == 0 && read_hello.capabilities_2 == 0 && read_hello.local_players == 2,
		"a Halo 1 HELLO says no title");

	hello.title = 2;
	hello.capabilities_2 = 1;
	size = delta_wire_write_hello(data, 7, &hello);
	CHECK(size == halo_size + DELTA_WIRE_CAPABILITIES_2_SIZE, "another title's HELLO adds the second word");
	CHECK(delta_wire_read_header(data, size, &header) && delta_wire_read_hello(data + DELTA_WIRE_HEADER_SIZE,
		header.length, &read_hello), "a Halo 2 HELLO reads");
	CHECK(read_hello.title == 2 && read_hello.capabilities_2 == 1 && read_hello.local_players == 2 &&
		read_hello.modes == 3 && read_hello.capabilities == 0x0FFFFFFFu, "a Halo 2 HELLO reads back");
	/* (a reader before titles: the old size alone) */
	CHECK(delta_wire_read_hello(data + DELTA_WIRE_HEADER_SIZE, header.length - DELTA_WIRE_CAPABILITIES_2_SIZE,
		&read_hello) && read_hello.local_players == 2 && read_hello.capabilities_2 == 0, "the old size still reads");

	memset(&welcome, 0, sizeof(welcome));
	welcome.capabilities = 0x0FFFFFFFu;
	welcome.agreed = 0x0FFFFFFFu;
	welcome.legacy_version = 44;
	welcome.host_machine_index = 0;
	strcpy(welcome.build, "ChupathingyCE 0.9.3");
	welcome.modes = 3;
	welcome.title = 1;
	halo_size = delta_wire_write_welcome(data, 7, &welcome);
	CHECK(halo_size == DELTA_WIRE_HEADER_SIZE + DELTA_WIRE_WELCOME_SIZE + 19 + DELTA_WIRE_MODES_SIZE,
		"a Halo 1 WELCOME is its old size");
	welcome.title = 5;
	welcome.capabilities_2 = 1;
	welcome.agreed_2 = 1;
	size = delta_wire_write_welcome(data, 7, &welcome);
	CHECK(size == halo_size + DELTA_WIRE_TITLE_TAIL_SIZE, "another title's WELCOME adds the tail");
	CHECK(delta_wire_read_header(data, size, &header) && delta_wire_read_welcome(data + DELTA_WIRE_HEADER_SIZE,
		header.length, &read_welcome), "a Shadowrun WELCOME reads");
	CHECK(read_welcome.title == 5 && read_welcome.capabilities_2 == 1 && read_welcome.agreed_2 == 1 &&
		read_welcome.modes == 3, "a Shadowrun WELCOME reads back");
	CHECK(delta_wire_read_welcome(data + DELTA_WIRE_HEADER_SIZE, header.length - DELTA_WIRE_TITLE_TAIL_SIZE,
		&read_welcome) && read_welcome.title == 0 && read_welcome.modes == 3, "the old size still reads");
	printf("%s\n", failures ? "FAILED" : "PASS");
	return failures != 0;
}
"""


def test_titles_on_the_wire(tmp_path):
    cc = shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")
    if not cc:
        pytest.skip("no C compiler")
    source = tmp_path / "main.c"
    source.write_text(PROGRAM)
    built = tmp_path / "titles_wire"
    subprocess.run([cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror",
                    "-iquote", str(ROOT / "port" / "linux" / "include"), "-iquote", str(ROOT / "port" / "linux" / "src"),
                    str(source), str(ROOT / "port" / "linux" / "src" / "delta_wire.c"), "-o", str(built)], check=True)
    result = subprocess.run([str(built)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout
    assert result.stdout.strip().endswith("PASS")
