/*
NETWORK_TRANSPORT_HALO2.H

Halo 2's transport endpoints (K network_socket.cpp) over our sockets
(port/linux/src/posix.h, the platform's socket layer on every desktop):
an endpoint is one socket, opened at a local address and port, sending to
and receiving from addresses that keep the Xbox's form (K
s_network_address_and_port: host byte order, the port beside).

The test lab (ours): with HALO_H2_NET_LAB=N (1 to 15), this machine is
192.0.2.N (TEST-NET-1, never a real host). Its sockets bind 127.0.0.1 alone,
at HALO_H2_NET_LAB_BASE + N * 8 + (the Xbox's port - 1000); a send to
192.0.2.M goes to lab machine M's port on 127.0.0.1, and a broadcast to every
lab machine but this one. So two instances on one machine see each other
as two machines on a System Link network, with nothing leaving 127.0.0.1.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef NETWORK_TRANSPORT_HALO2_H
#define NETWORK_TRANSPORT_HALO2_H

#include <stdint.h>

/* K network_address_checks.h: the Xbox's ports */
enum
{
	NETWORK_HALO2_CONNECTION_PORT = 1000,
	NETWORK_HALO2_MESSAGE_GATEWAY_PORT = 1001,
	NETWORK_HALO2_LOOPBACK_FIRST_PORT = 1005,
	NETWORK_HALO2_LOOPBACK_SECOND_PORT = 1006,

	NETWORK_HALO2_IPV4_ADDRESS_LENGTH = 4,
	NETWORK_HALO2_IPV6_ADDRESS_LENGTH = 16,
	NETWORK_HALO2_IPV6_ADDRESS_WORD_COUNT = 8,

	/* (ours) the lab */
	NETWORK_HALO2_LAB_MACHINE_COUNT = 16,
	NETWORK_HALO2_LAB_PORTS_PER_MACHINE = 8,
};

/* (ours) the lab's first address, 192.0.2.0 */
#define NETWORK_HALO2_LAB_FIRST_ADDRESS 0xC0000200U

/* K e_transport_endpoint_type */
enum
{
	_network_halo2_endpoint_udp,
	_network_halo2_endpoint_vdp, /* (ours: plain UDP, as Kirk's PC build) */
	_network_halo2_endpoint_tcp,
};

/* K e_transport_result: a send's or a read's answer when it isn't a byte count */
enum
{
	_network_halo2_transport_result_error = -1,
	_network_halo2_transport_result_would_block = -2,
	_network_halo2_transport_result_host_unreachable = -3,
};

/* K s_network_address_and_port (0x14) */
struct network_halo2_address
{
	union
	{
		uint32_t ipv4_address;
		uint16_t ipv6_address[NETWORK_HALO2_IPV6_ADDRESS_WORD_COUNT];
	} address;
	uint16_t port;
	int16_t address_length;
};

/* K s_transport_endpoint, the fields the link uses */
struct network_halo2_endpoint
{
	int32_t socket; /* NONE: none */
	int16_t type;
	int16_t flags;
	unsigned char blocking;
	unsigned char broadcast;
};

/* (ours) the transport opened for Halo 2's run: the lab from the
environment when it is set; 0 when the platform's sockets are not there */
int network_transport_halo2_start(void);
void network_transport_halo2_stop(void);
/* this machine's address as Halo 2 sees it (the lab's, else 0: any) */
uint32_t network_transport_halo2_local_address(void);
int network_transport_halo2_lab_index(void);
/* (ours) HALO_H2_NET_WIRE=por2: this run speaks Kirk's PC wire (por2/por2_halo2.h),
and the link's poll once a frame for it */
int network_transport_halo2_uses_por2(void);
void network_transport_halo2_update(void);
/* (ours) HALO_H2_NET_LAB_LOSS: the packets the lab lost so far */
int32_t network_transport_halo2_lab_dropped(void);

void network_transport_halo2_endpoint_initialize(struct network_halo2_endpoint *endpoint, int16_t type);
int network_transport_halo2_endpoint_open_at_local_address(struct network_halo2_endpoint *endpoint,
	struct network_halo2_address const *address);
int network_transport_halo2_endpoint_set_nonblocking(struct network_halo2_endpoint *endpoint);
int network_transport_halo2_endpoint_set_broadcast(struct network_halo2_endpoint *endpoint, int broadcast);
void network_transport_halo2_endpoint_close(struct network_halo2_endpoint *endpoint);
int16_t network_transport_halo2_endpoint_send_to(struct network_halo2_endpoint *endpoint, void const *buffer,
	int16_t length, struct network_halo2_address const *address);
int16_t network_transport_halo2_endpoint_receive_from(struct network_halo2_endpoint *endpoint, void *buffer,
	int16_t length, struct network_halo2_address *address);

/* K transport_address_is_set, transport_address_is_equal (the port
counted when asked), link_address_is_loopback */
int network_transport_halo2_address_is_set(struct network_halo2_address const *address);
int network_transport_halo2_address_is_equal(struct network_halo2_address const *first,
	struct network_halo2_address const *second, int with_port);
int network_transport_halo2_address_is_loopback(struct network_halo2_address const *address);
/* "192.0.2.1:1001" (a buffer of 24) */
char const *network_transport_halo2_address_text(struct network_halo2_address const *address, char *text);

#endif
