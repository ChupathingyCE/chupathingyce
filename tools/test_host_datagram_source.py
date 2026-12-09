"""The host tells apart the machines of one address by their datagrams'
port (#2503).

A host in game takes each datagram (a client's game update, the distributed
netcode's data) as the machine's it came from, and that machine as heard.
It found the machine by the address alone, so with two machines of one
address (a second game on the host's own computer; two players behind one
router) one's datagrams kept the other heard: a frozen machine never reached
the 15 second timeout. Checked here, with the lookup and the port note taken
from source/networking/network_server_manager.c and compiled with stand-ins:

- the host's own machine and a second game on its address: each datagram
  is its own machine's, and once the second game freezes, it goes unheard
  and times out 15 seconds on while the host's own datagrams keep coming;
- the only machine of an address is its datagrams' at any port (a router may
  give it another), as before;
- without a port, the machine that isn't the host's own, as before;
- a port of a shared address that no machine's datagrams came from, when each
  machine of it has its own, is no machine's.
"""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
MANAGER = (ROOT / "source" / "networking" / "network_server_manager.c").read_text(encoding="utf-8")
HANDLER = (ROOT / "source" / "networking" / "network_server_message_handler.c").read_text(encoding="utf-8")


def function(source, name):
    match = re.search(r"^(?:static )?[a-z][^;\n]*\b" + name + r"\((?:[^;{]*?)\)\s*\n\{", source, re.M | re.S)
    assert match, name
    return source[match.start():source.index("\n}\n", match.end()) + 3]


PROGRAM = r"""
#include <stdio.h>
#include <string.h>
typedef int boolean;
typedef unsigned short word;
#define TRUE 1
#define FALSE 0
#define NULL_MACHINE ((struct network_game_server_client_machine *)0)
#define MAXIMUM_NETWORK_MACHINE_COUNT 16
#define NETWORK_SERVER_MANAGER_FILE "network_server_manager.c"
#define match_assert(file, line, x) do { if (!(x)) { printf("assert %d\n", line); } } while (0)
#define TIMEOUT 15000UL
struct network_connection { word datagram_port; };
struct network_game_client { struct network_connection connection; };
struct network_game_server_client_machine
{
	struct network_connection *connection;
	boolean joined, virtual, local;
	unsigned long last_heard_time;
};
struct network_game_server { struct network_game_server_client_machine client_machines[MAXIMUM_NETWORK_MACHINE_COUNT]; };
static unsigned long network_game_server_client_machine_addresses[MAXIMUM_NETWORK_MACHINE_COUNT];
static word network_game_server_client_machine_datagram_ports[MAXIMUM_NETWORK_MACHINE_COUNT];
static struct network_game_client host_client;
static struct network_game_client *the_client = &host_client;
static struct network_game_client *global_network_game_client_get(void) { return the_client; }
static struct network_connection *network_game_client_get_connection(struct network_game_client *client) { return &client->connection; }
static word network_connection_get_datagram_port(struct network_connection *connection) { return connection ? connection->datagram_port : 0; }
static boolean network_game_server_client_machine_is_joined_to_game(struct network_game_server *s, struct network_game_server_client_machine *m) { (void)s; return m->joined; }
static boolean network_game_server_client_machine_is_virtual(struct network_game_server_client_machine *m) { return m->virtual; }
static boolean network_game_server_client_machine_is_local(struct network_game_server *s, struct network_game_server_client_machine *m) { (void)s; return m->local; }
struct network_game_server_client_machine *network_game_server_get_client_machine_at_datagram_source(
	struct network_game_server *server, unsigned long ip_address, word port);
@FUNCTIONS@
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static struct network_game_server server;
static struct network_connection connections[MAXIMUM_NETWORK_MACHINE_COUNT];
static void join(long i, unsigned long address, boolean local)
{
	memset(&server.client_machines[i], 0, sizeof(server.client_machines[i]));
	server.client_machines[i].connection = &connections[i];
	server.client_machines[i].joined = TRUE;
	server.client_machines[i].local = local;
	network_game_server_client_machine_addresses[i] = address;
	network_game_server_client_machine_datagram_ports[i] = 0;
}
/* a datagram, as the handler takes it: the machine heard and its port noted */
static struct network_game_server_client_machine *datagram(unsigned long address, word port, unsigned long now)
{
	struct network_game_server_client_machine *machine =
		network_game_server_get_client_machine_at_datagram_source(&server, address, port);

	if (machine)
	{
		machine->last_heard_time = now;
		network_game_server_note_datagram_port(&server, machine, port);
	}
	return machine;
}
int main(void)
{
	unsigned long address = 0x7F000001UL, now;
	struct network_game_server_client_machine *host = &server.client_machines[0];
	struct network_game_server_client_machine *second = &server.client_machines[1];
	unsigned long dropped_at = 0;

	/* the host's own machine (its game's client port 5151) and a second
	game on its address (another port, the client port being taken) */
	host_client.connection.datagram_port = 5151;
	join(0, address, TRUE);
	join(1, address, FALSE);
	/* the host's own datagram first: still the host's own, not the other's */
	CHECK(datagram(address, 5151, 0) == host);
	CHECK(datagram(address, 50123, 0) == second);
	/* ten a second from both for 5 seconds, then the second game freezes */
	for (now = 100; now <= 30000 && !dropped_at; now += 100)
	{
		CHECK(datagram(address, 5151, now) == host);
		if (now <= 5000)
			CHECK(datagram(address, 50123, now) == second);
		if (now - second->last_heard_time > TIMEOUT)
			dropped_at = now;
	}
	/* timed out 15 seconds after its last datagram */
	CHECK(second->last_heard_time == 5000);
	CHECK(dropped_at > 20000 && dropped_at <= 20100);

	/* the second game's datagrams first, before the host's own */
	join(0, address, TRUE);
	join(1, address, FALSE);
	CHECK(datagram(address, 50123, 0) == second);
	CHECK(datagram(address, 5151, 0) == host);
	/* a port of the address neither's datagrams came from: no machine's */
	CHECK(datagram(address, 40000, 0) == NULL_MACHINE);

	/* the host's game's port not known: the host's own takes the port
	left once the other has its own */
	host_client.connection.datagram_port = 0;
	join(0, address, TRUE);
	join(1, address, FALSE);
	CHECK(datagram(address, 50123, 0) == second);
	CHECK(datagram(address, 5151, 0) == host);
	CHECK(datagram(address, 50123, 0) == second);
	host_client.connection.datagram_port = 5151;

	/* the only machine of an address: its datagrams at any port (a router
	that gives it another), as before */
	join(2, 0x0A000002UL, FALSE);
	CHECK(datagram(0x0A000002UL, 5151, 0) == &server.client_machines[2]);
	CHECK(datagram(0x0A000002UL, 61000, 0) == &server.client_machines[2]);
	CHECK(network_game_server_client_machine_datagram_ports[2] == 61000);
	/* (and another address's datagrams are none of its) */
	CHECK(datagram(0x0A000003UL, 5151, 0) == NULL_MACHINE);

	/* no port: the machine that isn't the host's own, as before */
	CHECK(network_game_server_get_client_machine_at_datagram_source(&server, address, 0) == second);
	CHECK(network_game_server_get_client_machine_at_address(&server, address) == second);

	/* a virtual machine (a Custom Edition client) of the address is never a
	datagram's; a machine that hasn't joined either */
	join(3, 0x0A000004UL, FALSE);
	server.client_machines[3].virtual = TRUE;
	CHECK(datagram(0x0A000004UL, 5151, 0) == NULL_MACHINE);
	join(4, 0x0A000005UL, FALSE);
	server.client_machines[4].joined = FALSE;
	CHECK(datagram(0x0A000005UL, 5151, 0) == NULL_MACHINE);

	/* a dedicated server (no client of its own) */
	the_client = NULL;
	join(0, address, FALSE);
	join(1, address, FALSE);
	CHECK(datagram(address, 5151, 0) == &server.client_machines[0]);
	CHECK(datagram(address, 50123, 0) == &server.client_machines[1]);
	CHECK(datagram(address, 5151, 0) == &server.client_machines[0]);
	printf("ok\n");
	return 0;
}
"""


def compile_and_run(tmp_path, name, source):
    cc = shutil.which("clang") or shutil.which("cc") or shutil.which("gcc")
    if not cc:
        pytest.skip("no C compiler")
    path = tmp_path / (name + ".c")
    path.write_text(source)
    binary = tmp_path / name
    subprocess.run([cc, "-std=gnu99", "-Wall", "-Wno-unused-function", "-Wno-unused-variable", str(path),
                    "-o", str(binary)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    assert result.returncode == 0 and "ok" in result.stdout, result.stdout + result.stderr


def test_machines_of_one_address_told_apart(tmp_path):
    functions = "\n".join(function(MANAGER, name) for name in (
        "network_game_server_get_client_machine_at_address",
        "network_game_server_get_client_machine_at_datagram_source",
        "network_game_server_note_datagram_port"))
    compile_and_run(tmp_path, "datagram_source", PROGRAM.replace("@FUNCTIONS@", functions))


def test_datagrams_looked_up_with_their_port():
    """the game update and the distributed netcode's data both pass the
    datagram's port to the lookup"""
    handler = function(HANDLER, "network_game_server_handle_datagram")
    assert "network_game_server_get_client_machine_at_address(" not in handler
    assert handler.count("network_game_server_get_client_machine_at_datagram_source(") == 2
    assert len(re.findall(r"get_client_machine_at_datagram_source\(\s*server,\s*source_address->address\.long_words\[0\],"
                          r"\s*source_address->port\)", handler)) == 2
