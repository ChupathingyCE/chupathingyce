/*
SESSION_CHANNEL_OBSERVER_HALO2.H

Halo 2's session observer (K s_network_observer): one channel to each
remote machine, shared by the sessions that own it. A channel finds the
machine's address, opens a connection to it (link_connection_halo2.h),
tries again on the Xbox's schedule when the connection fails or closes,
asks its owners whether a retry is wanted, tells them when a connection
comes up or goes, and decides when each connection sends a packet and how
large it may be.

What is ours for now: the owners' addresses come from a small table of
the machines' identities and their IPv4 addresses (the part of XNet's key
exchange that turns an XNADDR into a secure address and back, S13c), the
quality-of-service lookup ends at once without a result, and the
bandwidth control is off (no budget: a channel sends at the rates the
pacing gives, as the Xbox's does before its first measurement).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/network/
session_channel_observer.cpp, network_observer_packet_pacing.cpp, the
observer's defaults in network_tuning_defaults.cpp, and the address
lookups of network_session_codecs.cpp and xnet_key_registry.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef SESSION_CHANNEL_OBSERVER_HALO2_H
#define SESSION_CHANNEL_OBSERVER_HALO2_H

#include "link_connection_halo2.h"

enum
{
	NETWORK_HALO2_OBSERVER_OWNER_COUNT = 4, /* K MAXIMUM_OBSERVER_OWNERS: the three sessions and the simulation's watcher */
	NETWORK_HALO2_OBSERVER_CHANNEL_COUNT = NETWORK_HALO2_MAXIMUM_LINK_CONNECTIONS,
};

/* K e_network_observer_channel_state */
enum
{
	_network_halo2_channel_state_free,
	_network_halo2_channel_state_closed,
	_network_halo2_channel_state_find_address,
	_network_halo2_channel_state_address_pending,
	_network_halo2_channel_state_address_ready,
	_network_halo2_channel_state_connect_wait,
	_network_halo2_channel_state_connecting,
	_network_halo2_channel_state_established,
	_network_halo2_channel_state_reconnecting,
	_network_halo2_channel_state_reconnect_wait,
};

/* K e_network_observer_channel_flags */
enum
{
	_network_halo2_channel_requested_flag = 0x1,
	_network_halo2_channel_connected_flag = 0x2,
	_network_halo2_channel_was_connected_bit = 2,
	_network_halo2_channel_was_connected_flag = 1 << _network_halo2_channel_was_connected_bit,
	_network_halo2_channel_qos_done_flag = 0x8,
	_network_halo2_channel_qos_valid_flag = 0x10,
};

/* K e_transport_connect_status (XNet's numbers) */
enum
{
	_network_halo2_connect_status_idle,
	_network_halo2_connect_status_pending,
	_network_halo2_connect_status_connected,
	_network_halo2_connect_status_lost,
	_network_halo2_connect_status_invalid,
};

/* K c_network_channel_owner: what the observer asks of a session */
struct network_halo2_channel_owner
{
	void *context;
	int (*accepts_channel)(void *context, int32_t channel_index);
	int (*channel_is_trusted)(void *context, int32_t channel_index);
	int (*channel_may_retry_connection)(void *context, int32_t channel_index, int was_connected);
	void (*channel_connection_changed)(void *context, int32_t channel_index, int32_t local_sequence, int connected);
	void (*channel_closed)(void *context, int32_t channel_index);
	int32_t (*find_member_by_channel)(void *context, int32_t channel_index);
};

/* K s_network_observer_owner */
struct network_halo2_observer_owner
{
	struct network_halo2_channel_owner const *channel_owner;
	int32_t key_index;
	int32_t uses_local_addresses;
	struct network_halo2_session_id id;
};

/* K s_network_observer_channel, the parts that keep the connection (the
bandwidth control's fields come with it) */
struct network_halo2_observer_channel
{
	int32_t state;
	int32_t state_start_time;
	unsigned char flags;
	unsigned char owner_mask;
	int16_t attempts;
	int32_t connection_index;
	int32_t local_sequence;
	struct network_halo2_member_identity remote_address; /* K XNADDR */
	uint32_t failed_owner_mask;
	int32_t owner_index;
	int32_t key_index;
	struct network_halo2_session_id id;
	struct network_halo2_address address;
	int32_t activity_start_time;
	int32_t idle_start_time;
	int32_t blocked_start_time;
	int32_t send_clock_time;
	uint64_t deferred_message_mask;
};

/* K s_network_observer */
struct network_halo2_observer
{
	struct network_halo2_message_gateway *out_of_band_sender;
	struct network_halo2_observer_owner owners[NETWORK_HALO2_OBSERVER_OWNER_COUNT];
	struct network_halo2_observer_channel channels[NETWORK_HALO2_OBSERVER_CHANNEL_COUNT];
};

/* K network_observer_initialize (@retail 0x75970), the channels emptied */
void network_halo2_observer_initialize(struct network_halo2_observer *observer, struct network_halo2_message_gateway *gateway);
/* K network_observer_dispose_connections (@retail 0x78880) and _dispose_channels (@retail 0x75a40) */
void network_halo2_observer_dispose(struct network_halo2_observer *observer);
/* K network_observer_update (@retail 0x75da0): once a frame, before the connections send */
void network_halo2_observer_update(struct network_halo2_observer *observer);

/* an owner (a session) registered, then its key (K network_observer_set_owner_key, @retail 0x75a90) */
void network_halo2_observer_register_owner(struct network_halo2_observer *observer, int32_t owner,
	struct network_halo2_channel_owner const *channel_owner);
void network_halo2_observer_set_owner_key(struct network_halo2_observer *observer, int32_t owner, int32_t key_index,
	struct network_halo2_session_id const *id, int32_t uses_local_addresses);

/* K network_observer_attach_channel (@retail 0x76aa0), _find_channel
(@retail 0x75ce0), _find_channel_by_machine (@retail 0x75d30),
_close_channel (@retail 0x75e40), _request_channel (@retail 0x76a40) */
int32_t network_halo2_observer_attach_channel(struct network_halo2_observer *observer, int32_t owner_index,
	struct network_halo2_member_identity const *address);
int32_t network_halo2_observer_find_channel(struct network_halo2_observer *observer, int32_t owner, int32_t connection_index);
int32_t network_halo2_observer_find_channel_by_machine(struct network_halo2_observer *observer, int32_t owner,
	struct network_halo2_machine_address const *address);
void network_halo2_observer_close_channel(struct network_halo2_observer *observer, int32_t channel_index);
void network_halo2_observer_request_channel(struct network_halo2_observer *observer, int32_t channel_index);
/* the owner's bit off (K network_observer_channel_remove_owner) */
void network_halo2_observer_remove_owner(struct network_halo2_observer *observer, int32_t channel_index, int32_t owner_index);

/* K network_observer_send_message (@retail 0x75e80),
_channel_must_wait (@retail 0x768b0), _mark_message (@retail 0x76930),
_channel_connect_status (@retail 0x78580), _channel_is_responsive
(@retail 0x769a0) */
void network_halo2_observer_send_message(struct network_halo2_observer *observer, int32_t owner, int32_t channel_index,
	int out_of_band, int32_t message_type, void const *message);
int network_halo2_observer_channel_must_wait(struct network_halo2_observer *observer, int32_t owner, int32_t channel_index,
	int32_t message_type);
void network_halo2_observer_mark_message(struct network_halo2_observer *observer, int32_t owner, int32_t channel_index,
	int32_t message_type);
int32_t network_halo2_observer_channel_connect_status(struct network_halo2_observer *observer, int32_t channel_index);
int network_halo2_observer_channel_is_responsive(struct network_halo2_observer *observer, int32_t owner, int32_t channel_index);

/* K network_observer_answer_connect_request (@retail 0x785d0) */
void network_halo2_observer_answer_connect_request(struct network_halo2_observer *observer,
	struct network_halo2_address const *address, struct network_halo2_connection_request const *request);

/* ---------- the machines' addresses (ours: XNet's part, S13c) */

/* K transport_security_find_address (@retail 0x7ab10): the machine's
address (its XNADDR's IPv4 address) at a port; false for none */
int network_halo2_security_find_address(int32_t key_index, int32_t uses_local_addresses, uint16_t port,
	struct network_halo2_member_identity const *identity, struct network_halo2_address *address);
/* K transport_security_resolve_address (@retail 0x7ab60): the machine
behind an address (its whole identity, as XNet's key exchange learns it:
ours, from the identities the session has seen); false for none */
int network_halo2_security_resolve_address(struct network_halo2_address const *address, int32_t uses_local_addresses,
	struct network_halo2_member_identity *identity);
/* K transport_security_get_connect_status (@retail 0x7acf0): a plain
IPv4 address is connected (no XNet on PC) */
int32_t network_halo2_security_get_connect_status(struct network_halo2_address const *address);
/* (ours) a machine's identity learned: its IPv4 address the first word */
void network_halo2_security_remember(struct network_halo2_member_identity const *identity);
void network_halo2_security_forget_all(void);
/* K transport_security_register_key / unregister (as the session sets and
releases its key) and transport_security_connect (@retail 0x7acc0) */
void network_halo2_security_set_key(int32_t key_index, struct network_halo2_session_id const *id);
void network_halo2_security_release_key(int32_t key_index);
void network_halo2_security_connect(struct network_halo2_address const *address);

#endif
