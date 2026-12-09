"""The host tells apart the machines of one address by their datagrams'
port (#2503), and moves a lone machine's datagrams to another port only
once that port proves its own (#2521).

A host in game takes each datagram (a client's game update, the distributed
netcode's data) as the machine's it came from, and that machine as heard.
It found the machine by the address alone, so with two machines of one
address (a second game on the host's own computer: the join rule drops a
remote machine that shares a remote machine's address) one's datagrams kept
the other heard: a frozen machine never reached the 15 second timeout. And
the only machine of an address took a datagram from any port, so a forged
source, or another device behind the same carrier-grade NAT, kept it heard
and moved the host's answers to its own port. Checked here, with the lookup,
the port note and the port move taken from
source/networking/network_server_manager.c and compiled with stand-ins:

- the host's own machine and a second game on its address: each datagram
  is its own machine's, and once the second game freezes, it goes unheard
  and times out 15 seconds on while the host's own datagrams keep coming;
- with the host's own game's port not known, a port not yet noted is no
  machine's (it could be either's), so the two are never swapped;
- the only machine of an address: its datagrams at its port; game updates
  from another port, in sequence, while it still plays, are never its (it
  is not kept heard by them, and its answers don't move); once frozen, they
  don't keep it heard either, and it times out;
- a router that gives it another port: its datagrams move there once the
  old port has gone quiet for a second and five updates in sequence came,
  and it is never timed out; a second move waits ten seconds;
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
#define NONE -1
#define NULL_MACHINE ((struct network_game_server_client_machine *)0)
#define MAXIMUM_NETWORK_MACHINE_COUNT 16
#define NETWORK_SERVER_MANAGER_FILE "network_server_manager.c"
#define CLIENT_UPDATE_SEQUENCE_NUMBER_MASK 0x7FFFFFFFUL
#define match_assert(file, line, x) do { if (!(x)) { printf("assert %d\n", line); } } while (0)
#define csmemset memset
#define network_event(...) (moves_logged++)
#define TIMEOUT 15000UL
static int moves_logged;
static unsigned long the_time;
static unsigned long system_milliseconds(void) { return the_time; }
struct network_connection { word datagram_port; };
struct network_game_client { struct network_connection connection; };
struct network_game_server_client_machine
{
	struct network_connection *connection;
	unsigned long last_received_update_sequence_number;
	unsigned long last_heard_time;
	short machine_index;
	boolean joined, virtual, local;
};
struct network_game_server
{
	struct network_game_server_client_machine client_machines[MAXIMUM_NETWORK_MACHINE_COUNT];
	long next_update_number;
};
static unsigned long network_game_server_client_machine_addresses[MAXIMUM_NETWORK_MACHINE_COUNT];
@STATE@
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
	server.client_machines[i].machine_index = (short)i;
	server.client_machines[i].joined = TRUE;
	server.client_machines[i].local = local;
	network_game_server_client_machine_addresses[i] = address;
	network_game_server_forget_datagram_port(i);
}
static word port_of(long i) { return network_game_server_client_machine_datagram_ports[i]; }
/* the distributed netcode's data, as the handler takes it: the lookup
alone, the machine heard and its port noted */
static struct network_game_server_client_machine *datagram(unsigned long address, word port, unsigned long now)
{
	struct network_game_server_client_machine *machine;

	the_time = now;
	machine = network_game_server_get_client_machine_at_datagram_source(&server, address, port);
	if (machine)
	{
		machine->last_heard_time = now;
		network_game_server_note_datagram_port(&server, machine, port);
	}
	return machine;
}
/* a game update, as the handler takes it: the lookup, else the port move,
then heard, noted, and its number kept */
static struct network_game_server_client_machine *update(unsigned long address, word port, unsigned long now,
	unsigned long number)
{
	struct network_game_server_client_machine *machine;

	the_time = now;
	machine = network_game_server_get_client_machine_at_datagram_source(&server, address, port);
	if (!machine)
		machine = network_game_server_move_datagram_port(&server, address, port, number);
	if (machine)
	{
		machine->last_heard_time = now;
		network_game_server_note_datagram_port(&server, machine, port);
		if (number >= machine->last_received_update_sequence_number)
			machine->last_received_update_sequence_number = number;
	}
	return machine;
}
/* the host's count of ticks at a time (30 a second), and a client's update
number then: the host's latest it has, once a second */
static long ticks_at(unsigned long now) { return (long)(now * 30 / 1000) + 1000; }
static unsigned long echo_at(unsigned long now) { return (unsigned long)(ticks_at(now) / 30 * 30) + 1; }
int main(void)
{
	unsigned long address = 0x7F000001UL, now;
	unsigned long lone = 0x0A000002UL;
	struct network_game_server_client_machine *host = &server.client_machines[0];
	struct network_game_server_client_machine *second = &server.client_machines[1];
	struct network_game_server_client_machine *machine = &server.client_machines[2];
	unsigned long dropped_at = 0, moved_at = 0;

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
	/* (and never moved to: the address has two machines) */
	server.next_update_number = 100;
	CHECK(network_game_server_move_datagram_port(&server, address, 40000, 50) == NULL_MACHINE);

	/* the host's game's port not known: a port not yet noted could be
	either's, so it is neither's, whichever comes first (the host's own
	isn't taken for the other, which it would keep heard) */
	host_client.connection.datagram_port = 0;
	join(0, address, TRUE);
	join(1, address, FALSE);
	CHECK(datagram(address, 5151, 0) == NULL_MACHINE);
	CHECK(datagram(address, 50123, 0) == NULL_MACHINE);
	CHECK(port_of(0) == 0 && port_of(1) == 0);
	host_client.connection.datagram_port = 5151;

	/* the only machine of an address: its first datagram's port, from any */
	server.next_update_number = ticks_at(0);
	join(2, lone, FALSE);
	CHECK(update(lone, 61000, 0, echo_at(0)) == machine);
	CHECK(port_of(2) == 61000);
	/* (and another address's datagrams are none of its) */
	CHECK(datagram(0x0A000003UL, 5151, 0) == NULL_MACHINE);

	/* while it plays, game updates in sequence from another port of its
	address (a forged source, another device behind the same carrier-grade
	NAT) for 30 seconds: never its, its answers stay where they went */
	moves_logged = 0;
	for (now = 100; now <= 30000; now += 100)
	{
		server.next_update_number = ticks_at(now);
		CHECK(update(lone, 61000, now, echo_at(now)) == machine);
		CHECK(update(lone, 40404, now + 50, echo_at(now)) == NULL_MACHINE);
		CHECK(datagram(lone, 40404, now + 50) == NULL_MACHINE);
	}
	CHECK(port_of(2) == 61000);
	CHECK(moves_logged == 0);

	/* it freezes: the other port's updates, in sequence or not, don't keep
	it heard (none in sequence ever comes from it: it's not there) */
	dropped_at = 0;
	for (now = 30100; now <= 60000 && !dropped_at; now += 100)
	{
		server.next_update_number = ticks_at(now);
		/* (numbers past the host's own count, or before the machine's last) */
		CHECK(update(lone, 40404, now, 0x7FFFFFF0UL) == NULL_MACHINE);
		CHECK(update(lone, 40405, now, 5) == NULL_MACHINE);
		CHECK(datagram(lone, 40404, now) == NULL_MACHINE);
		if (now - machine->last_heard_time > TIMEOUT)
			dropped_at = now;
	}
	CHECK(machine->last_heard_time == 30000);
	CHECK(dropped_at > 45000 && dropped_at <= 45100);
	CHECK(port_of(2) == 61000);

	/* a router gives it another port at 5 seconds: its datagrams move there
	a second after the old port's last, and it's never timed out */
	server.next_update_number = ticks_at(0);
	join(2, lone, FALSE);
	CHECK(update(lone, 61000, 0, echo_at(0)) == machine);
	moves_logged = 0;
	for (now = 100; now <= 30000; now += 100)
	{
		/* (its update number stays at the last it had while the host's
		answers go to the old port, as a client's does) */
		unsigned long number = now <= 5000 ? echo_at(now) : echo_at(5000);
		word port = now <= 5000 ? 61000 : 62000;
		struct network_game_server_client_machine *taken;

		server.next_update_number = ticks_at(now);
		taken = update(lone, port, now, number);
		if (port == 62000 && !moved_at && taken)
			moved_at = now;
		CHECK(taken == machine || (port == 62000 && !moved_at));
		/* (the new port's data only once moved) */
		CHECK(datagram(lone, port, now) == (taken ? machine : NULL_MACHINE));
		CHECK(now - machine->last_heard_time <= TIMEOUT);
	}
	CHECK(moved_at == 6000);
	CHECK(port_of(2) == 62000);
	CHECK(moves_logged == 1);

	/* another move: not for ten seconds after the last */
	moved_at = 0;
	for (now = 30100; now <= 60000 && !moved_at; now += 100)
	{
		server.next_update_number = ticks_at(now);
		if (update(lone, 63000, now, echo_at(30000)))
			moved_at = now;
	}
	/* (the last move was at 6000: a second's quiet from 30000 is enough) */
	CHECK(moved_at == 31000);
	join(2, lone, FALSE);
	server.next_update_number = ticks_at(0);
	CHECK(update(lone, 61000, 0, echo_at(0)) == machine);
	moved_at = 0;
	for (now = 1500; now <= 30000 && !moved_at; now += 100)
	{
		server.next_update_number = ticks_at(now);
		if (update(lone, now < 3000 ? 62000 : 63000, now, echo_at(0)) && now >= 3000)
			moved_at = now;
	}
	/* (moved to 62000 at 1900, its fifth update; to 63000 ten seconds on) */
	CHECK(moved_at == 11900);
	CHECK(port_of(2) == 63000);

	/* a move being proven isn't undone by a stray out of sequence, and
	updates going back don't count */
	join(2, lone, FALSE);
	server.next_update_number = ticks_at(0);
	CHECK(update(lone, 61000, 0, echo_at(0)) == machine);
	server.next_update_number = ticks_at(3000);
	CHECK(update(lone, 62000, 2000, echo_at(0) + 30) == NULL_MACHINE);
	CHECK(update(lone, 62000, 2100, echo_at(0) + 30) == NULL_MACHINE);
	CHECK(update(lone, 40404, 2150, 0x7FFFFFF0UL) == NULL_MACHINE);
	CHECK(update(lone, 62000, 2200, echo_at(0)) == NULL_MACHINE);
	CHECK(update(lone, 62000, 2300, echo_at(0) + 30) == NULL_MACHINE);
	CHECK(update(lone, 62000, 2400, echo_at(0) + 30) == NULL_MACHINE);
	CHECK(update(lone, 62000, 2500, echo_at(0) + 60) == machine);
	CHECK(port_of(2) == 62000);

	/* no port: the machine that isn't the host's own, as before */
	join(0, address, TRUE);
	join(1, address, FALSE);
	CHECK(network_game_server_get_client_machine_at_datagram_source(&server, address, 0) == second);
	CHECK(network_game_server_get_client_machine_at_address(&server, address) == second);
	CHECK(network_game_server_get_client_machine_at_address(&server, lone) == machine);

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


def state():
    """the port note and the port move's state, as the manager has them"""
    start = MANAGER.index("static word network_game_server_client_machine_datagram_ports[")
    end = MANAGER.index("network_game_server_datagram_port_moves[MAXIMUM_NETWORK_MACHINE_COUNT];")
    return MANAGER[start:MANAGER.index("\n", end) + 1]


def test_machines_of_one_address_told_apart(tmp_path):
    functions = "\n".join(function(MANAGER, name) for name in (
        "network_game_server_forget_datagram_port",
        "network_game_server_get_client_machine_at_address",
        "network_game_server_get_client_machine_at_datagram_source",
        "network_game_server_move_datagram_port",
        "network_game_server_note_datagram_port"))
    compile_and_run(tmp_path, "datagram_source",
                    PROGRAM.replace("@STATE@", state()).replace("@FUNCTIONS@", functions))


def test_datagrams_looked_up_with_their_port():
    """the game update and the distributed netcode's data both pass the
    datagram's port to the lookup"""
    handler = function(HANDLER, "network_game_server_handle_datagram")
    assert "network_game_server_get_client_machine_at_address(" not in handler
    assert handler.count("network_game_server_get_client_machine_at_datagram_source(") == 2
    assert len(re.findall(r"get_client_machine_at_datagram_source\(\s*server,\s*source_address->address\.long_words\[0\],"
                          r"\s*source_address->port\)", handler)) == 2


def test_game_update_may_move_the_port():
    """a game update no machine's port matches goes to the port move, with its
    update number; the distributed netcode's data never does"""
    handler = function(HANDLER, "network_game_server_handle_datagram")
    assert handler.count("network_game_server_move_datagram_port(") == 1
    assert re.search(r"move_datagram_port\(\s*server,\s*source_address->address\.long_words\[0\],"
                     r"\s*source_address->port,\s*game_update\.update_number\)", handler)
    data = handler[handler.index("case _message_type_data:"):]
    data = data[:data.index("break;")]
    assert "move_datagram_port" not in data


def test_host_game_port_kept_from_bind():
    """the host's own game's datagram port: the computer's word for it, else
    the port its endpoint was bound to"""
    connection = (ROOT / "source" / "networking" / "network_connection.c").read_text(encoding="utf-8")
    getter = function(connection, "network_connection_get_datagram_port")
    assert "bound_datagram_port" in getter
    assert connection.count("&connection->bound_datagram_port") == 2
