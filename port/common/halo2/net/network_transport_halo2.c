/*
NETWORK_TRANSPORT_HALO2.C

Halo 2's transport endpoints (network_transport_halo2.h): Kirk's
network_socket.cpp, the calls the packet link makes, over the platform's
sockets in place of the Xbox's network library, and the test lab (ours).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/network/
network_socket.cpp, network_address_checks.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "network_transport_halo2.h"
#include "por2/por2_halo2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the platform's sockets (port/linux/src/posix.h; Winsock's layout for the
addresses, the host's constants for the families and types) */
int posix_socket_last_error(void);
int posix_socket(int family, int type, int protocol);
int posix_socket_close(int socket);
int posix_socket_bind(int socket, const void *address, int address_length);
int posix_socket_sendto(int socket, const void *buffer, int length, int flags, const void *address, int address_length);
int posix_socket_recvfrom(int socket, void *buffer, int length, int flags, void *address, int *address_length);
int posix_socket_set_nonblocking(int socket, int nonblocking);
int posix_socket_setsockopt(int socket, int level, int name, const void *value, int length);
void platform_log(char const *format, ...);

#ifndef NONE
#define NONE -1
#endif

enum
{
	SOCKET_FAMILY_INET = 2,
	SOCKET_TYPE_DATAGRAM = 2,
	SOCKET_PROTOCOL_UDP = 17,
	/* Winsock's (posix_net.c translates them) */
	WINSOCK_SOL_SOCKET = 0xFFFF,
	WINSOCK_SO_BROADCAST = 0x0020,
	WINSOCK_WOULD_BLOCK = 10035,
	WINSOCK_HOST_UNREACHABLE = 10065,
	WINSOCK_CONNECTION_RESET = 10054,

	IPV4_SOCKET_ADDRESS_LENGTH = 16,
};

#define LOOPBACK_ADDRESS 0x7F000001U
#define BROADCAST_ADDRESS 0xFFFFFFFFU

/* K s_socket_address as Winsock lays out an IPv4 one: the family, then the
port and the address in network byte order, then eight bytes of padding */
struct socket_address
{
	unsigned char bytes[IPV4_SOCKET_ADDRESS_LENGTH];
};

static struct
{
	int started;
	int lab_index; /* 0: no lab */
	int lab_base;
	int lab_loss; /* the lab's packets lost on the way in, in percent */
	uint32_t lab_loss_state;
	int32_t lab_dropped;
	int por2; /* (Kirk's PC wire, por2/por2_halo2.h, chosen with HALO_H2_NET_WIRE=por2) */
} transport;

/* ---------- the lab (ours) */

static int lab_port(int machine, uint16_t port)
{
	return transport.lab_base + machine * NETWORK_HALO2_LAB_PORTS_PER_MACHINE + (port - NETWORK_HALO2_CONNECTION_PORT);
}

static int lab_machine(uint32_t address)
{
	int machine = (int)(address - NETWORK_HALO2_LAB_FIRST_ADDRESS);

	return (address & 0xFFFFFF00) == NETWORK_HALO2_LAB_FIRST_ADDRESS && machine > 0 && machine < NETWORK_HALO2_LAB_MACHINE_COUNT
		? machine : 0;
}

int network_transport_halo2_start(void)
{
	char const *lab = getenv("HALO_H2_NET_LAB");
	char const *base = getenv("HALO_H2_NET_LAB_BASE");

	memset(&transport, 0, sizeof(transport));
	if (lab && *lab)
	{
		transport.lab_index = atoi(lab);
		transport.lab_base = base && *base ? atoi(base) : 0;
		if (transport.lab_index <= 0 || transport.lab_index >= NETWORK_HALO2_LAB_MACHINE_COUNT ||
			transport.lab_base < 1024 || transport.lab_base > 65535 - NETWORK_HALO2_LAB_MACHINE_COUNT * NETWORK_HALO2_LAB_PORTS_PER_MACHINE)
		{
			platform_log("halo2 net: HALO_H2_NET_LAB %s with HALO_H2_NET_LAB_BASE %s: no such lab machine", lab, base ? base : "(none)");
			return 0;
		}
		platform_log("halo2 net: lab machine %d (192.0.2.%d), ports from %d on 127.0.0.1", transport.lab_index, transport.lab_index,
			lab_port(transport.lab_index, NETWORK_HALO2_CONNECTION_PORT));
		{
			char const *loss = getenv("HALO_H2_NET_LAB_LOSS");

			transport.lab_loss = loss && *loss ? atoi(loss) : 0;
			if (transport.lab_loss < 0 || transport.lab_loss > 90)
				transport.lab_loss = 0;
			transport.lab_loss_state = 0x9E3779B9U * (uint32_t)transport.lab_index | 1;
			if (transport.lab_loss)
				platform_log("halo2 net: the lab loses %d%% of the packets that come in", transport.lab_loss);
		}
	}
	{
		char const *wire = getenv("HALO_H2_NET_WIRE");

		if (wire && *wire && strcmp(wire, "lab") && strcmp(wire, "plain"))
		{
			if (strcmp(wire, "por2") || transport.lab_index)
			{
				platform_log("halo2 net: HALO_H2_NET_WIRE %s: por2 (without the lab), lab or plain", wire);
				return 0;
			}
			if (!por2_halo2_start())
				return 0;
			transport.por2 = 1;
		}
	}
	transport.started = 1;
	return 1;
}

void network_transport_halo2_stop(void)
{
	if (transport.por2)
	{
		por2_halo2_log_totals();
		por2_halo2_stop();
	}
	transport.started = 0;
	transport.por2 = 0;
}

int network_transport_halo2_uses_por2(void)
{
	return transport.started && transport.por2;
}

/* (ours) once a frame, before the link reads its endpoints: por2's probe port */
void network_transport_halo2_update(void)
{
	if (transport.started && transport.por2)
		por2_halo2_update();
}

uint32_t network_transport_halo2_local_address(void)
{
	if (transport.por2)
		return por2_halo2_host_address();
	return transport.lab_index ? NETWORK_HALO2_LAB_FIRST_ADDRESS + (uint32_t)transport.lab_index : 0;
}

int32_t network_transport_halo2_lab_dropped(void)
{
	return transport.lab_dropped;
}

/* (ours) the lab's loss: the same packets lost each run (xorshift) */
static int lab_loses_packet(void)
{
	uint32_t x = transport.lab_loss_state;

	if (!transport.lab_loss)
		return 0;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	transport.lab_loss_state = x;
	if ((int)(x % 100) >= transport.lab_loss)
		return 0;
	transport.lab_dropped++;
	return 1;
}

int network_transport_halo2_lab_index(void)
{
	return transport.lab_index;
}

/* ---------- addresses */

/* K transport_address_to_socket_address (@retail 0xb5470), IPv4 (the
platform's sockets take Winsock's IPv4 layout alone); with the lab's port
and 127.0.0.1 for a lab address */
static int address_to_socket_address(struct network_halo2_address const *address, struct socket_address *socket_address)
{
	uint32_t ipv4 = address->address.ipv4_address;
	int port = address->port;

	if (address->address_length != NETWORK_HALO2_IPV4_ADDRESS_LENGTH)
		return 0;
	if (transport.lab_index)
	{
		int machine = ipv4 == 0 ? transport.lab_index : lab_machine(ipv4);

		if (!machine)
			return 0; /* (the lab reaches its machines alone) */
		ipv4 = LOOPBACK_ADDRESS;
		port = lab_port(machine, address->port);
	}
	else if (transport.por2)
	{
		/* (por2: this machine's address, the game's port plus the base; it binds alone) */
		if (ipv4 != 0)
			return 0;
		ipv4 = por2_halo2_host_address();
		port = por2_halo2_host_port(address->port);
	}
	memset(socket_address, 0, sizeof(*socket_address));
	socket_address->bytes[0] = SOCKET_FAMILY_INET;
	socket_address->bytes[2] = (unsigned char)(port >> 8);
	socket_address->bytes[3] = (unsigned char)port;
	socket_address->bytes[4] = (unsigned char)(ipv4 >> 24);
	socket_address->bytes[5] = (unsigned char)(ipv4 >> 16);
	socket_address->bytes[6] = (unsigned char)(ipv4 >> 8);
	socket_address->bytes[7] = (unsigned char)ipv4;
	return 1;
}

/* K socket_address_to_transport_address (@retail 0xb5560); a lab
machine's port back to its address and the Xbox's port */
static int socket_address_to_address(struct socket_address const *socket_address, int length, struct network_halo2_address *address)
{
	uint32_t ipv4;
	int port;

	memset(address, 0, sizeof(*address));
	if (length != IPV4_SOCKET_ADDRESS_LENGTH)
		return 0;
	port = (socket_address->bytes[2] << 8) | socket_address->bytes[3];
	ipv4 = ((uint32_t)socket_address->bytes[4] << 24) | ((uint32_t)socket_address->bytes[5] << 16) |
		((uint32_t)socket_address->bytes[6] << 8) | socket_address->bytes[7];
	if (transport.lab_index)
	{
		int offset = port - transport.lab_base;
		int machine = offset / NETWORK_HALO2_LAB_PORTS_PER_MACHINE;

		if (ipv4 != LOOPBACK_ADDRESS || offset < 0 || machine <= 0 || machine >= NETWORK_HALO2_LAB_MACHINE_COUNT)
			return 0;
		ipv4 = NETWORK_HALO2_LAB_FIRST_ADDRESS + (uint32_t)machine;
		port = NETWORK_HALO2_CONNECTION_PORT + offset % NETWORK_HALO2_LAB_PORTS_PER_MACHINE;
	}
	address->address.ipv4_address = ipv4;
	address->port = (uint16_t)port;
	address->address_length = NETWORK_HALO2_IPV4_ADDRESS_LENGTH;
	return 1;
}

/* K transport_address_is_set (@retail 0x7af40) */
int network_transport_halo2_address_is_set(struct network_halo2_address const *address)
{
	int i;

	if (!address)
		return 0;
	if (address->address_length == NETWORK_HALO2_IPV4_ADDRESS_LENGTH || address->address_length == NONE)
		return address->address.ipv4_address != 0;
	if (address->address_length == NETWORK_HALO2_IPV6_ADDRESS_LENGTH)
	{
		for (i = 0; i < NETWORK_HALO2_IPV6_ADDRESS_WORD_COUNT; i++)
			if (address->address.ipv6_address[i])
				return 1;
	}
	return 0;
}

/* K transport_address_is_equal (@retail 0x7af80) */
int network_transport_halo2_address_is_equal(struct network_halo2_address const *first,
	struct network_halo2_address const *second, int with_port)
{
	if (first->address_length != second->address_length || first->address_length <= 0)
		return 0;
	if (with_port && first->port != second->port)
		return 0;
	return memcmp(&first->address, &second->address, (size_t)first->address_length) == 0;
}

/* K link_address_is_loopback: 127.0.0.1, this machine talking to itself */
int network_transport_halo2_address_is_loopback(struct network_halo2_address const *address)
{
	return address->address_length == NETWORK_HALO2_IPV4_ADDRESS_LENGTH && address->address.ipv4_address == LOOPBACK_ADDRESS;
}

char const *network_transport_halo2_address_text(struct network_halo2_address const *address, char *text)
{
	uint32_t ipv4 = address->address.ipv4_address;

	if (address->address_length != NETWORK_HALO2_IPV4_ADDRESS_LENGTH)
		snprintf(text, 24, "(address of %d bytes)", (int)address->address_length);
	else
		snprintf(text, 24, "%u.%u.%u.%u:%u", (unsigned)(ipv4 >> 24), (unsigned)(ipv4 >> 16) & 0xFF,
			(unsigned)(ipv4 >> 8) & 0xFF, (unsigned)ipv4 & 0xFF, (unsigned)address->port);
	return text;
}

/* ---------- endpoints */

void network_transport_halo2_endpoint_initialize(struct network_halo2_endpoint *endpoint, int16_t type)
{
	memset(endpoint, 0, sizeof(*endpoint));
	endpoint->socket = NONE;
	endpoint->type = type;
}

/* K transport_endpoint_open_for_type (@retail 0xb53e0): a datagram socket
for UDP and VDP alike (ours: VDP is the Xbox's own protocol; the PC sends
its game data as plain UDP) */
static int endpoint_open_for_type(struct network_halo2_endpoint *endpoint, struct network_halo2_address const *address)
{
	if (endpoint->socket == NONE)
	{
		if (address->address_length != NETWORK_HALO2_IPV4_ADDRESS_LENGTH || endpoint->type == _network_halo2_endpoint_tcp)
			return 0;
		endpoint->socket = posix_socket(SOCKET_FAMILY_INET, SOCKET_TYPE_DATAGRAM, SOCKET_PROTOCOL_UDP);
		if (endpoint->socket < 0)
			endpoint->socket = NONE;
	}
	return endpoint->socket != NONE;
}

/* K transport_endpoint_open_at_local_address (@retail 0xb4ed0): a failed
bind leaves the socket open, for the caller's close */
int network_transport_halo2_endpoint_open_at_local_address(struct network_halo2_endpoint *endpoint,
	struct network_halo2_address const *address)
{
	struct socket_address socket_address;

	if (!transport.started)
		return 0;
	if (!address_to_socket_address(address, &socket_address) || !endpoint_open_for_type(endpoint, address))
		return 0;
	if (posix_socket_bind(endpoint->socket, &socket_address, (int)sizeof(socket_address)) != 0)
	{
		char text[24];

		platform_log("halo2 net: no bind at %s (error %d)", network_transport_halo2_address_text(address, text),
			posix_socket_last_error());
		return 0;
	}
	return 1;
}

/* K transport_endpoint_set_nonblocking */
int network_transport_halo2_endpoint_set_nonblocking(struct network_halo2_endpoint *endpoint)
{
	return endpoint->socket != NONE && posix_socket_set_nonblocking(endpoint->socket, 1) == 0;
}

/* K transport_endpoint_set_option (@retail 0xb4e70), the broadcast option;
the lab broadcasts itself, machine by machine */
int network_transport_halo2_endpoint_set_broadcast(struct network_halo2_endpoint *endpoint, int broadcast)
{
	int32_t setting = broadcast ? 1 : 0;

	if (!transport.started || endpoint->socket == NONE)
		return 0;
	endpoint->broadcast = (unsigned char)(broadcast != 0);
	if (transport.lab_index)
		return 1;
	return posix_socket_setsockopt(endpoint->socket, WINSOCK_SOL_SOCKET, WINSOCK_SO_BROADCAST, &setting, (int)sizeof(setting)) == 0;
}

/* K transport_endpoint_close (@retail 0xb4f50) */
void network_transport_halo2_endpoint_close(struct network_halo2_endpoint *endpoint)
{
	if (endpoint->socket != NONE)
		posix_socket_close(endpoint->socket);
	endpoint->socket = NONE;
	endpoint->flags = 0;
}

static int16_t send_error(void)
{
	switch (posix_socket_last_error())
	{
	case WINSOCK_WOULD_BLOCK:
		return _network_halo2_transport_result_would_block;
	case WINSOCK_HOST_UNREACHABLE:
		return _network_halo2_transport_result_host_unreachable;
	default:
		return _network_halo2_transport_result_error;
	}
}

/* K transport_endpoint_send_to (@retail 0xb5110); in the lab a broadcast
goes to each other lab machine */
int16_t network_transport_halo2_endpoint_send_to(struct network_halo2_endpoint *endpoint, void const *buffer,
	int16_t length, struct network_halo2_address const *address)
{
	struct socket_address socket_address;
	int sent;

	if (!transport.started || endpoint->socket == NONE)
		return _network_halo2_transport_result_error;
	if (transport.por2)
	{
		int error, written = por2_halo2_send(endpoint->socket, buffer, length, address, &error);

		if (written >= 0)
			return (int16_t)written;
		return error == WINSOCK_WOULD_BLOCK ? _network_halo2_transport_result_would_block
			: error == WINSOCK_HOST_UNREACHABLE ? _network_halo2_transport_result_host_unreachable : _network_halo2_transport_result_error;
	}
	if (transport.lab_index && address->address_length == NETWORK_HALO2_IPV4_ADDRESS_LENGTH &&
		address->address.ipv4_address == BROADCAST_ADDRESS)
	{
		struct network_halo2_address each = *address;
		int machine;

		if (!endpoint->broadcast)
			return _network_halo2_transport_result_error;
		for (machine = 1; machine < NETWORK_HALO2_LAB_MACHINE_COUNT; machine++)
		{
			if (machine == transport.lab_index)
				continue;
			each.address.ipv4_address = NETWORK_HALO2_LAB_FIRST_ADDRESS + (uint32_t)machine;
			if (address_to_socket_address(&each, &socket_address))
				posix_socket_sendto(endpoint->socket, buffer, length, 0, &socket_address, (int)sizeof(socket_address));
		}
		return length;
	}
	if (!address_to_socket_address(address, &socket_address))
		return _network_halo2_transport_result_error;
	sent = posix_socket_sendto(endpoint->socket, buffer, length, 0, &socket_address, (int)sizeof(socket_address));
	return sent < 0 ? send_error() : (int16_t)sent;
}

/* K transport_endpoint_receive_from (@retail 0xb5060); a datagram from
outside the lab, in the lab, is read and dropped */
int16_t network_transport_halo2_endpoint_receive_from(struct network_halo2_endpoint *endpoint, void *buffer,
	int16_t length, struct network_halo2_address *address)
{
	for (;;)
	{
		struct socket_address socket_address;
		int socket_address_length = (int)sizeof(socket_address);
		int received;

		if (!transport.started || endpoint->socket == NONE)
			return _network_halo2_transport_result_error;
		if (transport.por2)
		{
			int error;

			received = por2_halo2_receive(endpoint->socket, buffer, length, address, &error);
			if (received >= 0)
				return (int16_t)received;
			return error == WINSOCK_WOULD_BLOCK ? _network_halo2_transport_result_would_block : _network_halo2_transport_result_error;
		}
		memset(&socket_address, 0, sizeof(socket_address));
		received = posix_socket_recvfrom(endpoint->socket, buffer, length, 0, &socket_address, &socket_address_length);
		if (received < 0)
		{
			int error = posix_socket_last_error();

			/* (a datagram's port closed on the other side: read on, as Winsock's UDP with its reset reports off) */
			if (error == WINSOCK_CONNECTION_RESET)
				continue;
			return error == WINSOCK_WOULD_BLOCK ? _network_halo2_transport_result_would_block : _network_halo2_transport_result_error;
		}
		if (socket_address_to_address(&socket_address, socket_address_length, address) && !lab_loses_packet())
			return (int16_t)received;
	}
}

#endif
