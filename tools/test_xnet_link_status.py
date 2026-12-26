"""The system link's status with only loopback up (port/linux/src/xnet.c).

A machine with no non-loopback IPv4 address (a container, or a network
namespace of its own with only lo up) had a system link address of 0, so
XNetGetEthernetLinkStatus reported the link down and the game closed every
lobby it opened (game issue #4071). title_address now falls back to
127.0.0.1, the address network.address on a loopback address already gives,
so the link is up.

The test copies the functions that decide it out of xnet.c (title_address,
local_address_setting, loopback_address and XNetGetEthernetLinkStatus, as
written there) into a harness, with the machine's address (or none) and the
network settings (none) stubbed, and asks the harness for the link status.
"""

import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "port/linux/src/xnet.c"

# (in xnet.c's order: each is declared before its use)
EXTRACTED = (
	"static int local_address_setting(unsigned long *address)",
	"static unsigned long loopback_address(void)",
	"static unsigned long title_address(void)",
	"DWORD WSAAPI XNetGetEthernetLinkStatus(void)",
)

PROGRAM = r"""
#include <stdio.h>
#include <string.h>

typedef unsigned long posix_ulong;
typedef unsigned long DWORD;
#define WSAAPI
#define XNET_ETHERNET_LINK_ACTIVE 0x01
#define XNET_ETHERNET_LINK_100MBPS 0x02
#define XNET_ETHERNET_LINK_FULL_DUPLEX FULL_DUPLEX_VALUE

/* the stand-ins: the machine's address (none, or 10.0.0.2), and no network settings */
static int has_address;

static posix_ulong posix_local_ipv4_address(void)
{
	static const unsigned char address[4] = {10, 0, 0, 2};
	posix_ulong value = 0;

	if (has_address)
		memcpy(&value, address, sizeof(address));
	return value;
}

static unsigned long halo_ws_htonl(unsigned long value)
{
	return ((value & 0xFFul) << 24) | ((value & 0xFF00ul) << 8) | ((value >> 8) & 0xFF00ul) | (value >> 24);
}

static struct
{
	int read;
	int has_local_address;
	unsigned long local_address;
} net_settings;

static void net_settings_read(void)
{
	net_settings.read = 1;
}

/* xnet.c's functions, as written */
EXTRACTED

int main(int argc, char **argv)
{
	has_address = argc > 1 && strcmp(argv[1], "address") == 0;
	printf("link=%lu\n", (unsigned long)XNetGetEthernetLinkStatus());
	return 0;
}
"""


def compiler():
	for name in ("cc", "clang", "gcc"):
		if shutil.which(name):
			return name
	pytest.skip("needs a C compiler")


def function_text(text, signature):
	"""the definition of a function in xnet.c: from its signature to the brace at column 0 that ends it"""
	start = text.index(signature)
	# (the braces of a function's body are indented, so the first brace at column 0 closes it)
	return text[start:text.index("\n}", start) + 2]


def build(folder):
	text = SOURCE.read_text()
	functions = "\n".join(function_text(text, signature) for signature in EXTRACTED)
	# (the full-duplex bit, as xdk_winsock.h defines it)
	header = (ROOT / "port/include/xdk/xdk_winsock.h").read_text()
	full_duplex = next(line.split()[2] for line in header.splitlines()
		if line.startswith("#define XNET_ETHERNET_LINK_FULL_DUPLEX"))
	source = folder / "xnet_link_status.c"
	source.write_text(PROGRAM.replace("EXTRACTED", functions).replace("FULL_DUPLEX_VALUE", full_duplex))
	built = folder / "xnet_link_status"
	subprocess.run([compiler(), "-std=c11", "-Wall", "-Wno-unused-function", str(source), "-o", str(built)],
		check=True)
	return built


def link_status(binary, *arguments):
	output = subprocess.run([str(binary), *arguments], capture_output=True, text=True, check=True).stdout
	return int(output.split("=", 1)[1])


XNET_ETHERNET_LINK_ACTIVE = 0x01


def test_link_is_up_when_only_loopback_is_up(tmp_path):
	"""#4071 fixed: with no address but loopback, the system link is up, as it is with a loopback network.address"""
	binary = build(tmp_path)
	assert link_status(binary, "none") & XNET_ETHERNET_LINK_ACTIVE
	assert link_status(binary, "address") & XNET_ETHERNET_LINK_ACTIVE
