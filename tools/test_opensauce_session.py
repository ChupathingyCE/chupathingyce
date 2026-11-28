"""Whether an OpenSauce map loads in the network session played now, through
the real wiring: port/linux/game/opensauce_session.c (the session, from the
network game's server or client), port/linux/game/opensauce_maps.c (the
refusal) and port/linux/game/network_rules.c (which hosts are on the LAN),
compiled together through the 64-bit builds' rewrite of long. What stands in
is what the menus and internet play hold: the game's server and client, the
hosted game's p2p_set_hosting_allowed (as System Link's Create Game, Online
Games' and online co-op's set it), the joined host's address as the game's
transport keeps it (this machine's byte order), and internet play's peers,
whose virtual addresses p2p.c keeps in the network's.

Hosted: system link and offline play load it; Online Games, online co-op
and a dedicated server do not. Joined: a host on the LAN loads it; one on
the internet, or an internet host reached through the tunnel, does not.

And OpenSauce's multiplayer maps online (opensauce_session.c's
opensauce_maps_set_online_hosting, opensauce_maps_host_needs_delta,
opensauce_maps_join_refusal), with Delta Peer's answer about the host's map
(delta_peer_game_host_map_state) standing in, and the map's file (its
header: OpenSauce's flags, its scenario type) served by a stand-in for the
maps folders: a dedicated server with opensauce_maps on hosts one for the
internet, and its game is one of Delta machines alone; a Chupathingy client
joined to it loads the map when its file is the host's, waits while the host's
map is not known yet, and is refused with the file it needs when its copy is
another (a missing map keeps the game's own words); a client of a legacy host is refused; a campaign
(online co-op) is refused online whatever the setting. What the host does
with a machine without Delta (network_server_manager.c's drop, with its one
line) and what a client whose copy differs is told (delta_peer_game.c) are
checked in the sources."""
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

from test_ce_resource_maps import STUB_CSERIES, STUB_WINDOWS, rewrite
from test_opensauce_maps import STUB_ERRORS, STUB_PACKS, UPGRADES

ROOT = Path(__file__).resolve().parent.parent

STUB_TYPES = STUB_CSERIES + r"""
typedef unsigned char byte;
typedef unsigned short word;
"""
STUB_GLOBALS = r"""
struct network_game_server;
struct network_game_client;
struct network_game_server *global_network_game_server_get(void);
struct network_game_client *global_network_game_client_get(void);
"""
STUB_MAIN = r"""
char *main_get_multiplayer_map_name(void);
"""
STUB_CLIENT = r"""
struct network_game_client;
struct transport_address;
void network_game_client_get_remote_server_address(struct network_game_client *client,
	struct transport_address *address);
"""
HARNESS = r"""#include <arpa/inet.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "cseries.h"
#include "cseries/cseries_windows.h"
#include "bungie_net/network/transport.h"
#include "memory/byte_swapping.h"
#include "networking/network_game_globals.h"
#include "networking/network_client_manager.h"
#include "halo_map_packs.h"
#include "halo_map_families.h"
#include "main/main.h"
#include "opensauce.h"
#include "opensauce_maps.h"
#include "opensauce_survey.h"
#include "spv3_mode.h"
#include "src/p2p.h"

/* ---------- the menus and the network game */

static int server, client;
/* (the host joined, in the network's byte order, as a socket holds it) */
static unsigned long joined_host;

struct network_game_server *global_network_game_server_get(void)
{
	return server ? (struct network_game_server *)&server : NULL;
}

struct network_game_client *global_network_game_client_get(void)
{
	return client ? (struct network_game_client *)&client : NULL;
}

/* (as transport_endpoint_winsock.c keeps a socket's address: this machine's
byte order) */
void network_game_client_get_remote_server_address(struct network_game_client *game_client,
	struct transport_address *address)
{
	(void)game_client;
	memset(address, 0, sizeof(*address));
	address->address.ipv4_address = NETWORK_SWAP4(joined_host);
	address->address_length = IPV4_ADDRESS_LENGTH;
}

/* ---------- internet play (p2p.c's, in the network's byte order) */

static int hosting_lan_only;
static unsigned long peer_virtual, peer_public;

void p2p_set_hosting_allowed(int allowed)
{
	hosting_lan_only = !allowed;
}

int p2p_hosting_internet(void)
{
	return !hosting_lan_only;
}

unsigned long p2p_peer_public_address(unsigned long game_address)
{
	/* (100.64.0.0/10, a peer's virtual address) */
	if ((ntohl((uint32_t)game_address) & 0xFFC00000u) != 0x64400000u)
		return 0;
	return game_address == peer_virtual ? peer_public : 0;
}

/* ---------- Delta Peer (delta_peer_game.c's) and the game's map */

/* (-1 no Delta with the host, 0 not known yet, 1 the host's file, 2 another) */
static int host_map_state = -1;
static char game_map[64] = "test@ce";

int delta_peer_game_host_map_state(const char *map_name)
{
	(void)map_name;
	return host_map_state;
}

char *main_get_multiplayer_map_name(void)
{
	return game_map;
}

/* ---------- the maps folders: one file, test.map in maps_os, its header's
OpenSauce flags and scenario type (none: no file) */

static int file_present;
static unsigned char file_header[0x800];

short map_family_parse(char const *map, char *file, long size)
{
	char const *at = strchr(map, '@');

	if (file && size > 0)
		snprintf(file, (size_t)size, "%.*s", (int)(at ? at - map : (long)strlen(map)), map);
	return at && !_stricmp(at, "@ce") ? _map_family_custom_edition : at ? _map_family_pack : _map_family_xbox;
}

boolean map_family_find(short family, char const *file, char *path, long size)
{
	if (family != _map_family_custom_edition || !file_present)
		return FALSE;
	snprintf(path, (size_t)size, "d:\\maps_os\\%s.map", file);
	return TRUE;
}

static void file_set(unsigned short flags, int type)
{
	memset(file_header, 0, sizeof(file_header));
	if (flags)
	{
		memcpy(file_header + OPENSAUCE_HEADER_OFFSET, "oley", 4);
		file_header[OPENSAUCE_HEADER_OFFSET + 6] = (unsigned char)flags;
		file_header[OPENSAUCE_HEADER_OFFSET + 7] = (unsigned char)(flags >> 8);
	}
	file_header[OPENSAUCE_MAPS_SCENARIO_TYPE_OFFSET] = (unsigned char)type;
	file_present = 1;
}

/* ---------- the rest opensauce_maps.c and opensauce_session.c call */

HANDLE CreateFileA(char const *path, unsigned long access, unsigned long share, void *security, unsigned long how,
	unsigned long flags, void *template_file)
{
	return file_present && strstr(path, "maps_os") ? (HANDLE)file_header : INVALID_HANDLE_VALUE;
}
int ReadFile(HANDLE file, void *buffer, unsigned long size, unsigned long *count, void *overlapped)
{
	(void)overlapped;
	if (file != (HANDLE)file_header || size > sizeof(file_header))
		return 0;
	memcpy(buffer, file_header, size);
	*count = size;
	return 1;
}
int CloseHandle(HANDLE file) { return 1; }
void error(int priority, char const *format, ...) { (void)priority; (void)format; }
char const *map_pack_menus(void) { return NULL; }
boolean spv3_mode_active(void) { return FALSE; }
struct opensauce_header const *opensauce_map_header(void) { return NULL; }
boolean opensauce_header_read(void const *cache_header, struct opensauce_header *header)
{
	unsigned char const *bytes = (unsigned char const *)cache_header + OPENSAUCE_HEADER_OFFSET;

	if (memcmp(bytes, "oley", 4))
		return FALSE;
	memset(header, 0, sizeof(*header));
	header->flags = (unsigned short)(bytes[6] | (bytes[7] << 8));
	return TRUE;
}
char const *opensauce_header_flag_name(short bit) { return bit == 0 ? "memory_upgrades" : "another"; }
void opensauce_survey_log(char const *format, ...)
{
	va_list arguments;

	va_start(arguments, format);
	printf("log: ");
	vprintf(format, arguments);
	putchar('\n');
	va_end(arguments);
}

static unsigned long address_of(char const *text)
{
	struct in_addr address;

	if (inet_pton(AF_INET, text, &address) != 1)
	{
		printf("bad address %s\n", text);
		exit(2);
	}
	return address.s_addr;
}

/* each argument a step: end (no game: offline), system-link-host,
online-host (Create Game > Internet), coop-host (Online Games' and online
co-op's Create Game), dedicated, join ADDRESS, peer VIRTUAL PUBLIC (an
internet play peer), map FLAGS (whether a map whose OpenSauce header asks
for FLAGS loads now, its scenario type not known, and a campaign's header
already open), opensauce-maps on|off (the dedicated server's setting),
host-map none|pending|same|different (Delta Peer's answer about the joined
host's map), file FLAGS multiplayer|campaign or file none (this machine's
test.map), multiplayer FLAGS and coop FLAGS (the rule for a multiplayer
map, and a campaign, of FLAGS, and for its header already open), needs-delta
NAME (whether the game hosted on NAME is one of Delta machines alone),
join-text (what a joined game that can't load test@ce says) */
int main(int argc, char **argv)
{
	int index;

	for (index = 1; index < argc; index++)
	{
		char const *step = argv[index];
		char const *value = strchr(step, ' ') ? strchr(step, ' ') + 1 : "";

		if (!strcmp(step, "end"))
			server = client = 0;
		else if (!strcmp(step, "system-link-host"))
		{
			/* (menu_functions.c's multiplayer_host, Create Game > System Link) */
			p2p_set_hosting_allowed(FALSE);
			server = 1, client = 0;
		}
		else if (!strcmp(step, "online-host"))
		{
			/* (multiplayer_host, Create Game > Internet) */
			p2p_set_hosting_allowed(TRUE);
			server = 1, client = 0;
		}
		else if (!strcmp(step, "coop-host") || !strcmp(step, "dedicated"))
		{
			/* (network_game_start_new_server, for Online Games' and online
			co-op's Create Game; the dedicated server's start) */
			p2p_set_hosting_allowed(TRUE);
			server = 1, client = 0;
		}
		else if (!strncmp(step, "join ", 5))
		{
			joined_host = address_of(value);
			server = 0, client = 1;
		}
		else if (!strncmp(step, "peer ", 5))
		{
			char virtual_address[32];
			char const *space = strchr(value, ' ');

			snprintf(virtual_address, sizeof(virtual_address), "%.*s", (int)(space - value), value);
			peer_virtual = address_of(virtual_address);
			peer_public = address_of(space + 1);
		}
		else if (!strncmp(step, "map ", 4))
		{
			static unsigned char header[0x800];
			unsigned short flags = (unsigned short)strtoul(value, NULL, 0);
			struct opensauce_maps_session session;

			opensauce_maps_session_now(&session);
			memset(header, 0, sizeof(header));
			memcpy(header + OPENSAUCE_HEADER_OFFSET, "oley", 4);
			header[OPENSAUCE_HEADER_OFFSET + 6] = (unsigned char)flags;
			header[OPENSAUCE_HEADER_OFFSET + 7] = (unsigned char)(flags >> 8);
			/* (the map's checks, and the map already open) */
			printf("map %d %d\n", opensauce_maps_online_allows("test", flags, &session) ? 1 : 0,
				opensauce_maps_header_online_allows("test", header) ? 1 : 0);
		}
		else if (!strncmp(step, "opensauce-maps ", 15))
			opensauce_maps_set_online_hosting(!strcmp(value, "on"));
		else if (!strncmp(step, "host-map ", 9))
		{
			host_map_state = !strcmp(value, "pending") ? 0 : !strcmp(value, "same") ? 1 :
				!strcmp(value, "different") ? 2 : -1;
		}
		else if (!strncmp(step, "file ", 5))
		{
			if (!strcmp(value, "none"))
				file_present = 0;
			else
				file_set((unsigned short)strtoul(value, NULL, 0), strstr(value, "multiplayer") ? 1 : 0);
		}
		else if (!strncmp(step, "multiplayer ", 12) || !strncmp(step, "coop ", 5))
		{
			static unsigned char header[0x800];
			unsigned short flags = (unsigned short)strtoul(value, NULL, 0);
			boolean multiplayer = step[0] == 'm';
			struct opensauce_maps_session session;

			opensauce_maps_session_now(&session);
			memset(header, 0, sizeof(header));
			memcpy(header + OPENSAUCE_HEADER_OFFSET, "oley", 4);
			header[OPENSAUCE_HEADER_OFFSET + 6] = (unsigned char)flags;
			header[OPENSAUCE_HEADER_OFFSET + 7] = (unsigned char)(flags >> 8);
			header[OPENSAUCE_MAPS_SCENARIO_TYPE_OFFSET] = multiplayer ? 1 : 0;
			printf("rule %d %d\n", opensauce_maps_online_rule("test@ce", flags, multiplayer, &session),
				opensauce_maps_header_online_allows("test@ce", header) ? 1 : 0);
		}
		else if (!strncmp(step, "needs-delta ", 12))
			printf("needs-delta %d\n", opensauce_maps_host_needs_delta(value));
		else if (!strcmp(step, "join-text"))
		{
			char text[160];

			if (opensauce_maps_join_refusal("test@ce", text, (int)sizeof(text)))
				printf("join-text %s\n", text);
			else
				printf("join-text -\n");
		}
		else
		{
			printf("bad step %s\n", step);
			return 2;
		}
	}
	return 0;
}
"""


@pytest.fixture(scope="module")
def session(tmp_path_factory):
    cc = shutil.which("clang") or shutil.which("cc") or shutil.which("gcc")
    if not cc:
        pytest.skip("no C compiler")
    work = tmp_path_factory.mktemp("opensauce-session")
    stubs = tmp_path_factory.mktemp("opensauce-session-stubs")
    written = {
        "cseries.h": STUB_TYPES,
        "cseries/cseries_windows.h": STUB_WINDOWS,
        "errors.h": STUB_ERRORS,
        "halo_map_packs.h": STUB_PACKS,
        "networking/network_game_globals.h": STUB_GLOBALS,
        "networking/network_client_manager.h": STUB_CLIENT,
        "main/main.h": STUB_MAIN,
        "harness.c": HARNESS,
    }
    for name, text in written.items():
        (stubs / name).parent.mkdir(parents=True, exist_ok=True)
        (stubs / name).write_text(text)
        rewrite(stubs / name, work / name)
    for header in ("opensauce.h", "opensauce_maps.h", "opensauce_mod_sets.h", "opensauce_survey.h", "spv3_mode.h"):
        rewrite(ROOT / "port/linux/include" / header, work / header)
    rewrite(ROOT / "source/bungie_net/network/transport.h", work / "bungie_net/network/transport.h")
    rewrite(ROOT / "source/memory/byte_swapping.h", work / "memory/byte_swapping.h")
    rewrite(ROOT / "port/linux/game/network_rules.h", work / "network_rules.h")
    rewrite(ROOT / "port/linux/include/halo_map_families.h", work / "halo_map_families.h")
    # (opensauce_session.c's p2p.h is ../src/p2p.h, beside its folder)
    rewrite(ROOT / "port/linux/src/p2p.h", work / "src/p2p.h")
    rewrite(ROOT / "port/linux/game/opensauce_session.c", work / "game/opensauce_session.c")
    rewrite(ROOT / "port/linux/game/opensauce_maps.c", work / "opensauce_maps.c")
    rewrite(ROOT / "port/linux/game/opensauce_mod_sets.c", work / "opensauce_mod_sets.c")
    binary = work / "session"
    command = [cc, "-std=gnu99", "-Wall", "-Werror", "-Wno-unused-function", "-Wno-format",
               "-Wno-unused-parameter", "-DHALO_CUSTOM_EDITION", "-DHALO_MAP_LIST", "-DHALO_64BIT",
               "-DHALO_GAME_BROWSER", "-g", "-I", str(work), str(work / "harness.c"),
               str(work / "game/opensauce_session.c"), str(work / "opensauce_maps.c"),
               str(work / "opensauce_mod_sets.c"),
               str(ROOT / "port/linux/game/network_rules.c"), "-o", str(binary)]
    sanitized = command + ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    if subprocess.run(sanitized, capture_output=True).returncode != 0:
        build = subprocess.run(command, capture_output=True, text=True)
        assert build.returncode == 0, build.stdout + build.stderr

    def run(*steps):
        result = subprocess.run([str(binary), *steps], capture_output=True, text=True, env={})
        assert result.returncode == 0, result.stdout + result.stderr
        return [line for line in result.stdout.splitlines() if line.startswith("map ")], result.stdout
    return run


def answers(run, *steps):
    """the lines of the steps that answer (rule, needs-delta, join-text), and
    everything printed"""
    _, out = run(*steps)
    return [line for line in out.splitlines() if line.split(" ")[0] in ("rule", "needs-delta", "join-text")], out


ALLOWED, REFUSED, WAIT, NEEDS_HOST_FILE = 0, 1, 2, 3


# (documentation addresses: 203.0.113.0/24 and 198.51.100.0/24 are no one's)
@pytest.mark.parametrize("steps,allowed", [
    (["end"], True),                                     # (offline)
    (["system-link-host"], True),
    (["join 192.168.1.20"], True),                       # (a system link host)
    (["join 10.0.0.7"], True),
    (["join 127.0.0.2"], True),
    (["join 100.101.7.33"], True),                       # (a LAN reached through a VPN's 100.64/10, no peer's)
    (["online-host"], False),                            # (Create Game > Internet)
    (["coop-host"], False),                              # (online co-op, Online Games' Create Game)
    (["dedicated"], False),
    (["system-link-host", "end", "coop-host"], False),   # (online co-op after a system link game)
    (["coop-host", "end", "system-link-host"], True),
    (["join 203.0.113.5"], False),                       # (an online server)
    (["peer 100.72.14.9 198.51.100.4", "join 100.72.14.9"], False),  # (an internet host through the tunnel)
    (["peer 100.72.14.9 198.51.100.4", "join 100.72.14.10"], True),  # (another address there, no peer's)
])
def test_session(session, steps, allowed):
    lines, out = session(*steps, f"map {UPGRADES}", "map 0")
    assert lines[0] == ("map 1 1" if allowed else "map 0 0"), out
    # (a map that asks for nothing is a Custom Edition map: anywhere)
    assert lines[1] == "map 1 1", out
    assert ("refused" in out) == (not allowed), out


# ---------- OpenSauce's multiplayer maps online

INTERNET_HOST = "join 203.0.113.5"


def test_dedicated_server_hosts_with_the_setting(session):
    """a dedicated server with opensauce_maps on hosts a multiplayer map for
    the internet, and its game is played only between Delta machines; off
    (the default), it refuses it as before"""
    lines, out = answers(session, "dedicated", "file 1 multiplayer", "multiplayer 1", "needs-delta test@ce")
    # (off, the server's games are main's: no OpenCE player dropped for a map
    # a vote, the playlist or sv_map names before it loads)
    assert lines == [f"rule {REFUSED} 0", "needs-delta 0"], out
    lines, out = answers(session, "opensauce-maps on", "dedicated", "file 1 multiplayer", "multiplayer 1",
                         "needs-delta test@ce")
    assert lines == [f"rule {ALLOWED} 1", "needs-delta 1"], out
    assert "played only with Chupathingy players who have this file" in out, out


def test_hosted_game_is_delta_only_online_alone(session):
    """only a game hosted for the internet on a map whose OpenSauce header
    asks for something is one of Delta machines alone: not a system link
    game, nor a Custom Edition map, nor one that isn't there"""
    lines, out = answers(session, "opensauce-maps on", "system-link-host", "file 1 multiplayer", "needs-delta a@ce",
                         "end", "needs-delta b@ce", "dedicated", "file 0 multiplayer", "needs-delta c@ce",
                         "file none", "needs-delta d@ce", "file 1 multiplayer", "needs-delta e@ce")
    assert lines == ["needs-delta 0", "needs-delta 0", "needs-delta 0", "needs-delta 0", "needs-delta 1"], out


def test_chupathingy_client_with_the_hosts_file_joins(session):
    """a Chupathingy client joined to it from the internet loads the map
    when Delta Peer's MAP says its file is the host's"""
    lines, out = answers(session, INTERNET_HOST, "host-map same", "file 1 multiplayer", "multiplayer 1", "join-text")
    assert lines == [f"rule {ALLOWED} 1", "join-text -"], out
    # (and through the tunnel, as any internet host)
    lines, out = answers(session, "peer 100.72.14.9 198.51.100.4", "join 100.72.14.9", "host-map same",
                         "multiplayer 1")
    assert lines == [f"rule {ALLOWED} 1"], out


def test_client_waits_for_the_hosts_map(session):
    """before the host's map is known (HELLO not answered, no MAP yet, the
    file still being hashed) the map is asked about again, not refused for
    good, and nothing is said"""
    lines, out = answers(session, INTERNET_HOST, "host-map pending", "multiplayer 1", "join-text")
    assert lines == [f"rule {WAIT} 0", "join-text -"], out
    assert "refused" not in out, out


def test_mismatched_or_missing_copy_is_refused(session):
    """an OpenSauce copy that isn't the host's is refused with the file it
    needs; no copy, or another map's, keeps the game's own words"""
    lines, out = answers(session, INTERNET_HOST, "host-map different", "file 1 multiplayer", "multiplayer 1",
                         "join-text")
    assert lines == [f"rule {NEEDS_HOST_FILE} 0", "join-text You need test (this exact version)."], out
    assert "this file is not the host's" in out, out
    lines, out = answers(session, INTERNET_HOST, "host-map different", "file none", "join-text")
    assert lines == ["join-text -"], out
    # (another copy of a Custom Edition map keeps the game's own words:
    # delta_peer_game.c's)
    lines, out = answers(session, INTERNET_HOST, "host-map different", "file 0 multiplayer", "join-text")
    assert lines == ["join-text -"], out


def test_legacy_host_is_refused(session):
    """a client of a host without Delta (a legacy host) is refused, as
    before: no one there checks the file"""
    lines, out = answers(session, INTERNET_HOST, "host-map none", "file 1 multiplayer", "multiplayer 1", "join-text")
    assert lines == [f"rule {REFUSED} 0", "join-text -"], out
    assert "they play online only with a Chupathingy host that has this file" in out, out


def test_coop_online_is_still_refused(session):
    """a campaign, online co-op's, is refused online whatever the setting
    and whatever the host's map: offline and system link alone, for now"""
    lines, out = answers(session, "opensauce-maps on", "coop-host", "coop 1", "end", INTERNET_HOST,
                         "host-map same", "coop 1")
    assert lines == [f"rule {REFUSED} 0", f"rule {REFUSED} 0"], out
    assert out.count("its campaigns play offline and over system link for now") == 4, out
    # (and still loads over system link)
    lines, out = answers(session, "opensauce-maps on", "system-link-host", "coop 1")
    assert lines == [f"rule {ALLOWED} 1"], out


def test_listen_host_still_refused(session):
    """a player's own game for the internet (Create Game > Internet) hosts
    none: the setting is a dedicated server's"""
    lines, out = answers(session, "online-host", "multiplayer 1")
    assert lines == [f"rule {REFUSED} 0"], out


def _function(source, signature):
    start = source.rindex(signature)
    return source[start:source.index("\n}\n", start)]


def test_host_drops_machines_without_delta():
    """the host's game on such a map is one of Delta machines alone: a machine
    without Delta (a Legacy one) is told "This map needs Chupathingy" in its
    own chat, as the host's notice every client shows, and dropped once its
    handshake's window is over, with the protocol's own refusal; a Delta
    machine stays and checks its file itself. Nothing new on the legacy
    wire"""
    source = (ROOT / "source/networking/network_server_manager.c").read_text(encoding="utf-8")
    only = _function(source, "static boolean network_game_server_delta_only(")
    assert "opensauce_maps_host_needs_delta(server->game.map.name)" in only
    refusals = _function(source, "static void network_game_server_delta_refusals(")
    assert "opensauce_maps_host_needs_delta(server->game.map.name);" in refusals
    keep = refusals.index("if (!number_changed && opensauce_map && mode_refusal == NETWORK_RULES_MODE_PLAYS &&")
    assert "!delta_peer_game_machine_lacks(machine->machine_index, _delta_capability_platform)" in \
        refusals[keep:keep + 200]
    notice = refusals.index("distributed_send_notice_to_machine(machine->machine_index, "
                            "OPENSAUCE_MAPS_NEEDS_CHUPATHINGY);")
    assert keep < notice < refusals.index("network_game_server_drop_machine(machine->machine_index, "
                                          "_rejection_code_version_too_old)")
    assert '#define OPENSAUCE_MAPS_NEEDS_CHUPATHINGY "This map needs Chupathingy"' in \
        (ROOT / "port/linux/include/opensauce_maps.h").read_text(encoding="utf-8")
    # (a virtual machine, a Custom Edition client's, is left to server_ce.c's rules, as before)
    assert "network_game_server_client_machine_is_virtual(machine)" in refusals


def test_client_and_load_wiring():
    """the map's check asks the rule with its scenario type and keeps a wait
    from being refused for good; a copy that differs from the host's says
    which file is needed; a joined game that can't load says it too"""
    checks = (ROOT / "port/linux/game/ce_map_checks.c").read_text(encoding="utf-8")
    assert "opensauce_maps_online_rule(map_name, opensauce_flags, ce_map_multiplayer(file), &session)" in checks
    assert 'ce_refusal_explain("You need %.*s (this exact version).", ce_map_file_name_length(map_name), map_name);' \
        in checks
    open_map = _function((ROOT / "source/cache/cache_files_windows.c").read_text(encoding="utf-8"),
                         "static boolean ce_map_open(")
    retry = open_map.index("if (ce_map_refusal_retry())")
    assert retry < open_map.index("strncpy(ce_refused_map_name, map_name, sizeof(ce_refused_map_name) - 1);", retry)
    peer = (ROOT / "port/linux/src/delta_peer_game.c").read_text(encoding="utf-8")
    client = _function(peer, "static void client_map(void)")
    assert 'snprintf(message, sizeof(message), "You need %.63s (this exact version).", theirs.name);' in client
    manager = _function((ROOT / "source/networking/network_game_manager.c").read_text(encoding="utf-8"),
                        "static void network_game_map_load_failed(")
    assert "opensauce_maps_join_refusal(" in manager


def test_server_setting():
    """opensauce_maps: off by default, in the settings' table, the start-up
    and sv_set, and documented"""
    config = (ROOT / "server/src/server_config.c").read_text(encoding="utf-8")
    assert '{ "opensauce_maps", SERVER_FIELD_BOOLEAN, 0, 1, "HALO_DEDICATED_OPENSAUCE_MAPS",' in config
    dedicated = (ROOT / "server/src/dedicated.c").read_text(encoding="utf-8")
    start = dedicated.index('getenv("HALO_DEDICATED_OPENSAUCE_MAPS")')
    piece = dedicated[start:start + 600]
    assert "settings.set[SERVER_SETTING_OPENSAUCE_MAPS] && settings.values[SERVER_SETTING_OPENSAUCE_MAPS]" in piece
    assert "opensauce_maps_set_online_hosting(on);" in piece
    admin = (ROOT / "server/src/server_admin.c").read_text(encoding="utf-8")
    assert "case SERVER_SETTING_OPENSAUCE_MAPS: opensauce_maps_set_online_hosting(" in admin
    assert re.search(r"\| `HALO_DEDICATED_OPENSAUCE_MAPS` \| `false` \|",
                     (ROOT / "server/docs/settings.md").read_text(encoding="utf-8"))


if __name__ == "__main__":
    sys.exit(pytest.main([__file__]))
