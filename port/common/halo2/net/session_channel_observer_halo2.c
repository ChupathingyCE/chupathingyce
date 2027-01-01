/*
SESSION_CHANNEL_OBSERVER_HALO2.C

Halo 2's session observer (session_channel_observer_halo2.h): the
channels to the other machines, their connections and retries, the
owners' callbacks, and each connection's packet pacing.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/network/session_channel_observer.cpp,
network_observer_packet_pacing.cpp, network_tuning_defaults.cpp
(network_configuration_set_observer_defaults, @retail 0x67a40),
network_session_codecs.cpp and xnet_key_registry.cpp (the address lookups).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "session_channel_observer_halo2.h"
#include "por2/por2_halo2.h"

#include <math.h>
#include <string.h>

#ifndef NONE
#define NONE -1
#endif

/* K network_configuration_set_observer_defaults (@retail 0x67a40), the
channel schedule and the idle and silence times, in milliseconds */
enum
{
	OBSERVER_ADDRESS_ATTEMPT_COUNT = 1,
	OBSERVER_CONNECT_ATTEMPT_COUNT = 3,
	OBSERVER_RECONNECT_ATTEMPT_COUNT = 4,
	OBSERVER_CLOSED_CHANNEL_RETRY_TIME = 15000, /* K k_closed_channel_retry_ms */
	OBSERVER_HOST_SEND_IDLE_TIME = 1000,
	OBSERVER_RECENT_SEND_TIME = 2000,
	OBSERVER_RELIABLE_SEND_RECENCY_TIME = 500,
	OBSERVER_ACKNOWLEDGEMENT_WAIT_TIME = 2000,
	OBSERVER_SUSTAINED_SEND_TIME = 4000,
	OBSERVER_BLOCKED_CHANNEL_WAIT_TIME = 1000,
	OBSERVER_UNUSED_CHANNEL_WAIT_TIME = 5000,
	OBSERVER_RECEIVE_SILENCE_TIME = 10000,
	/* K k_send_window_bytes: the message stream's window */
	OBSERVER_SEND_WINDOW_BYTES = NETWORK_HALO2_STREAM_WINDOW_SIZE * NETWORK_HALO2_STREAM_FRAGMENT_SIZE,
	OBSERVER_MILLISECONDS_PER_SECOND = 1000,
};

static int32_t const observer_address_delays[OBSERVER_ADDRESS_ATTEMPT_COUNT] = { 0 };
static int32_t const observer_connect_delays[OBSERVER_CONNECT_ATTEMPT_COUNT] = { 0, 500, 500 };
static int32_t const observer_reconnect_delays[OBSERVER_RECONNECT_ATTEMPT_COUNT] = { 500, 500, 1000, 2000 };

static int32_t observer_time_get(void)
{
	return network_halo2_clock_now();
}

static int32_t observer_time_since(int32_t time)
{
	return network_halo2_clock_now() - time;
}

static struct network_halo2_link_connection *connection_of(struct network_halo2_observer_channel const *channel)
{
	return network_halo2_link_connection_get(channel->connection_index);
}

/* ---------- the machines' addresses (ours in place of XNet)

The seam under Kirk's game code's XNet calls (K xnet_key_registry.cpp, the
transport_security_* functions of network_session_codecs.cpp): the session
keys by the game's key index, and the address lookups. On the lab and the
plain transport a machine's address is its identity's first word, as
before. With Kirk's PC wire (HALO_H2_NET_WIRE=por2) they are answered by
por2/por2_halo2.c as Kirk's port answers them: secure addresses 0.x.y.z
under a registered key, and connections opened by por2's probe. */

enum { SECURITY_MACHINE_COUNT = 32, SECURITY_KEY_COUNT = 8 };

static struct
{
	int32_t count;
	struct network_halo2_member_identity identities[SECURITY_MACHINE_COUNT];
	/* K g_transport_and_bandwidth_globals.key_registry: 8 keys, by the game's key index */
	unsigned char key_set[SECURITY_KEY_COUNT];
	unsigned char key_ids[SECURITY_KEY_COUNT][8];
} security;

/* K transport_security_register_key (@retail 0x7a920), as network_session_set_key
(@retail 0x5fb00) calls it: the session's id is its key id */
void network_halo2_security_set_key(int32_t key_index, struct network_halo2_session_id const *id)
{
	if (key_index < 0 || key_index >= SECURITY_KEY_COUNT)
		return;
	network_halo2_security_release_key(key_index);
	memcpy(security.key_ids[key_index], id, sizeof(security.key_ids[key_index]));
	security.key_set[key_index] = 1;
	if (network_transport_halo2_uses_por2() && por2_halo2_register_key(security.key_ids[key_index]))
		security.key_set[key_index] = 0;
}

/* K network_session_release_key (@retail 0x5fb60): XNetUnregisterKey */
void network_halo2_security_release_key(int32_t key_index)
{
	if (key_index < 0 || key_index >= SECURITY_KEY_COUNT || !security.key_set[key_index])
		return;
	if (network_transport_halo2_uses_por2())
		por2_halo2_unregister_key(security.key_ids[key_index]);
	security.key_set[key_index] = 0;
}

static int security_uses_por2(int32_t uses_local_addresses)
{
	return network_transport_halo2_uses_por2() && uses_local_addresses != 1;
}

static uint32_t identity_ipv4(struct network_halo2_member_identity const *identity)
{
	unsigned char const *bytes = identity->bytes;

	return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) | bytes[3];
}

void network_halo2_security_remember(struct network_halo2_member_identity const *identity)
{
	int32_t i;

	if (!identity_ipv4(identity))
		return;
	for (i = 0; i < security.count; i++)
	{
		if (identity_ipv4(&security.identities[i]) == identity_ipv4(identity))
		{
			security.identities[i] = *identity;
			return;
		}
	}
	if (security.count < SECURITY_MACHINE_COUNT)
		security.identities[security.count++] = *identity;
}

void network_halo2_security_forget_all(void)
{
	int32_t i;

	for (i = 0; i < SECURITY_KEY_COUNT; i++)
		network_halo2_security_release_key(i);
	memset(&security, 0, sizeof(security));
}

int network_halo2_security_find_address(int32_t key_index, int32_t uses_local_addresses, uint16_t port,
	struct network_halo2_member_identity const *identity, struct network_halo2_address *address)
{
	memset(address, 0, sizeof(*address));
	if (security_uses_por2(uses_local_addresses) && key_index >= 0 && key_index < SECURITY_KEY_COUNT)
	{
		uint32_t secure;

		/* K transport_security_get_address (@retail 0x7adf0): XNetXnAddrToInAddr under the key */
		if (!security.key_set[key_index] || por2_halo2_address_to_secure(identity->bytes, security.key_ids[key_index], &secure))
			return 0;
		address->address.ipv4_address = secure;
		address->port = port;
		address->address_length = NETWORK_HALO2_IPV4_ADDRESS_LENGTH;
		return 1;
	}
	address->address.ipv4_address = identity_ipv4(identity);
	address->port = port;
	address->address_length = NETWORK_HALO2_IPV4_ADDRESS_LENGTH;
	return network_transport_halo2_address_is_set(address);
}

int network_halo2_security_resolve_address(struct network_halo2_address const *address, int32_t uses_local_addresses,
	struct network_halo2_member_identity *identity)
{
	int32_t i;

	memset(identity, 0, sizeof(*identity));
	if (address->address_length != NETWORK_HALO2_IPV4_ADDRESS_LENGTH || !address->address.ipv4_address)
		return 0;
	if (uses_local_addresses)
	{
		/* K: with local addresses, the address alone (the XNADDR's IPv4 field, the rest zero) */
		identity->bytes[0] = (unsigned char)(address->address.ipv4_address >> 24);
		identity->bytes[1] = (unsigned char)(address->address.ipv4_address >> 16);
		identity->bytes[2] = (unsigned char)(address->address.ipv4_address >> 8);
		identity->bytes[3] = (unsigned char)address->address.ipv4_address;
		return 1;
	}
	if (security_uses_por2(uses_local_addresses) && por2_halo2_is_secure(address->address.ipv4_address))
	{
		/* K transport_security_resolve_address (@retail 0x7ab60): XNetInAddrToXnAddr */
		return !por2_halo2_secure_to_address(address->address.ipv4_address, identity->bytes, NULL);
	}
	for (i = 0; i < security.count; i++)
	{
		if (identity_ipv4(&security.identities[i]) == address->address.ipv4_address)
		{
			*identity = security.identities[i];
			return 1;
		}
	}
	return 0;
}

int32_t network_halo2_security_get_connect_status(struct network_halo2_address const *address)
{
	if (address->address_length != NETWORK_HALO2_IPV4_ADDRESS_LENGTH || !address->address.ipv4_address)
		return _network_halo2_connect_status_invalid;
	if (network_transport_halo2_uses_por2())
	{
		/* K XNetGetConnectStatus's four states, the same numbers as ours */
		switch (por2_halo2_connect_status(address->address.ipv4_address))
		{
		case _por2_halo2_status_pending: return _network_halo2_connect_status_pending;
		case _por2_halo2_status_connected: return _network_halo2_connect_status_connected;
		case _por2_halo2_status_lost: return _network_halo2_connect_status_lost;
		default: return _network_halo2_connect_status_idle;
		}
	}
	return _network_halo2_connect_status_connected;
}

/* K transport_security_connect (@retail 0x7acc0): XNetConnect (por2's
probe; nothing to do on the lab and the plain transport) */
void network_halo2_security_connect(struct network_halo2_address const *address)
{
	if (network_transport_halo2_uses_por2() && address->address_length == NETWORK_HALO2_IPV4_ADDRESS_LENGTH)
		por2_halo2_connect(address->address.ipv4_address);
}

/* ---------- owners and channels */

static int observer_build_packet(void *owner, int32_t connection_index, int ordinary, int priority, int reliable, int *send_reliable,
	int *pad, int32_t *capacity, int32_t *voice_size, int32_t voice_capacity, void *voice_data);

static struct network_halo2_observer *connection_observer;
static struct network_halo2_connection_owner const observer_connection_owner =
{
	NULL, NULL, NULL, NULL, observer_build_packet, NULL,
};

void network_halo2_observer_initialize(struct network_halo2_observer *observer, struct network_halo2_message_gateway *gateway)
{
	int32_t i;

	memset(observer, 0, sizeof(*observer));
	observer->out_of_band_sender = gateway;
	for (i = 0; i < NETWORK_HALO2_OBSERVER_OWNER_COUNT; i++)
	{
		observer->owners[i].key_index = NONE;
		observer->owners[i].uses_local_addresses = NONE;
	}
	for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT; i++)
		observer->channels[i].connection_index = NONE;
	connection_observer = observer;
	network_halo2_security_forget_all();
}

void network_halo2_observer_register_owner(struct network_halo2_observer *observer, int32_t owner,
	struct network_halo2_channel_owner const *channel_owner)
{
	observer->owners[owner].channel_owner = channel_owner;
	observer->owners[owner].key_index = NONE;
	observer->owners[owner].uses_local_addresses = NONE;
}

/* K network_observer_set_owner_key (@retail 0x75a90) */
void network_halo2_observer_set_owner_key(struct network_halo2_observer *observer, int32_t owner, int32_t key_index,
	struct network_halo2_session_id const *id, int32_t uses_local_addresses)
{
	observer->owners[owner].key_index = key_index;
	if (id)
		observer->owners[owner].id = *id;
	observer->owners[owner].uses_local_addresses = uses_local_addresses;
}

int32_t network_halo2_observer_find_channel(struct network_halo2_observer *observer, int32_t owner, int32_t connection_index)
{
	int32_t i;

	for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT; i++)
	{
		struct network_halo2_observer_channel const *channel = &observer->channels[i];

		if (channel->state && channel->connection_index == connection_index && (channel->owner_mask & (1 << owner)))
			return i;
	}
	return NONE;
}

int32_t network_halo2_observer_find_channel_by_machine(struct network_halo2_observer *observer, int32_t owner,
	struct network_halo2_machine_address const *address)
{
	int32_t i;

	for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT; i++)
	{
		struct network_halo2_observer_channel const *channel = &observer->channels[i];

		if (channel->state && (channel->owner_mask & (1 << owner)) &&
			!memcmp(address, channel->remote_address.bytes + NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET, sizeof(*address)))
			return i;
	}
	return NONE;
}

void network_halo2_observer_close_channel(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];

	if (channel->connection_index != NONE)
	{
		struct network_halo2_link_connection *connection = connection_of(channel);

		if (connection->state > _network_halo2_link_connection_state_closed)
			network_halo2_link_connection_close(connection, _network_halo2_close_reason_session_request);
	}
}

void network_halo2_observer_remove_owner(struct network_halo2_observer *observer, int32_t channel_index, int32_t owner_index)
{
	observer->channels[channel_index].owner_mask &= (unsigned char)~(1 << owner_index);
}

/* K network_observer_get_owner_address (@retail 0x783d0) */
static int observer_get_owner_address(struct network_halo2_observer *observer, int32_t owner,
	struct network_halo2_member_identity const *identity, struct network_halo2_address *address, int32_t *key_index,
	struct network_halo2_session_id *id)
{
	struct network_halo2_observer_owner const *entry = &observer->owners[owner];

	if (entry->channel_owner && entry->key_index != NONE &&
		network_halo2_security_find_address(entry->key_index, entry->uses_local_addresses, NETWORK_HALO2_CONNECTION_PORT, identity,
			address))
	{
		*key_index = entry->key_index;
		*id = entry->id;
		return 1;
	}
	memset(address, 0, sizeof(*address));
	return 0;
}

void network_halo2_observer_send_message(struct network_halo2_observer *observer, int32_t owner, int32_t channel_index,
	int out_of_band, int32_t message_type, void const *message)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];
	struct network_halo2_message_table const *table = observer->out_of_band_sender->codec_table;

	if (channel->connection_index == NONE)
		return;
	if (out_of_band)
	{
		struct network_halo2_address address;

		if (network_transport_halo2_address_is_set(&channel->address))
			address = channel->address;
		else
		{
			int32_t key_index;
			struct network_halo2_session_id id;

			if (!observer_get_owner_address(observer, owner, &channel->remote_address, &address, &key_index, &id))
				return;
		}
		network_message_gateway_halo2_queue(observer->out_of_band_sender, &address, message_type, message);
	}
	else
	{
		struct network_halo2_link_connection *connection = connection_of(channel);

		if (connection->state > _network_halo2_link_connection_state_closed)
		{
			channel->deferred_message_mask &= ~((uint64_t)1 << message_type);
			network_halo2_link_connection_queue_message(connection, message_type, table->types[message_type].maximum_size, message);
		}
	}
}

int network_halo2_observer_channel_must_wait(struct network_halo2_observer *observer, int32_t owner, int32_t channel_index,
	int32_t message_type)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];

	(void)owner;
	if (channel->connection_index != NONE)
	{
		struct network_halo2_link_connection *connection = connection_of(channel);

		if (connection->state == _network_halo2_link_connection_state_established)
		{
			if (!(channel->deferred_message_mask & ((uint64_t)1 << message_type)))
				return network_halo2_link_connection_send_capacity(connection) * 4 < OBSERVER_SEND_WINDOW_BYTES;
			return network_halo2_link_connection_send_capacity(connection) * 4 < 3 * OBSERVER_SEND_WINDOW_BYTES;
		}
	}
	return 0;
}

void network_halo2_observer_mark_message(struct network_halo2_observer *observer, int32_t owner, int32_t channel_index,
	int32_t message_type)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];

	(void)owner;
	if (channel->connection_index != NONE && connection_of(channel)->state == _network_halo2_link_connection_state_established)
		channel->deferred_message_mask |= (uint64_t)1 << message_type;
}

/* K network_observer_set_channel_state (@retail 0x77330) */
static void observer_set_channel_state(struct network_halo2_observer *observer, int32_t state, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];
	int32_t i;

	if (channel->state == state)
		return;
	channel->state = state;
	channel->state_start_time = observer_time_get();
	if (channel->state == _network_halo2_channel_state_closed)
	{
		for (i = 0; i < NETWORK_HALO2_OBSERVER_OWNER_COUNT; i++)
			if ((channel->owner_mask & (1 << i)) && observer->owners[i].channel_owner->channel_closed)
				observer->owners[i].channel_owner->channel_closed(observer->owners[i].channel_owner->context, channel_index);
	}
}

int network_halo2_observer_channel_is_responsive(struct network_halo2_observer *observer, int32_t owner, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];

	(void)owner;
	if (channel->connection_index != NONE)
	{
		struct network_halo2_link_connection *connection = connection_of(channel);

		if (connection->state == _network_halo2_link_connection_state_established)
		{
			int32_t since_reliable_send = observer_time_since(connection->timers[_network_halo2_connection_timer_reliable_sent].time);
			int32_t last_acknowledgement = connection->timers[_network_halo2_connection_timer_acknowledged].time;

			return !(since_reliable_send < OBSERVER_RELIABLE_SEND_RECENCY_TIME &&
				observer_time_since(last_acknowledgement) >= OBSERVER_ACKNOWLEDGEMENT_WAIT_TIME);
		}
	}
	return 0;
}

/* K network_observer_check_channel_activity (@retail 0x773a0) */
static void observer_check_channel_activity(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];

	if (!channel->state)
		return;
	if (channel->connection_index != NONE)
	{
		struct network_halo2_link_connection *connection = connection_of(channel);

		if (connection->state == _network_halo2_link_connection_state_established &&
			observer_time_since(connection->timers[_network_halo2_connection_timer_packet_sent].time) < OBSERVER_RECENT_SEND_TIME)
		{
			if (observer_time_since(channel->activity_start_time) >= OBSERVER_SUSTAINED_SEND_TIME &&
				observer_time_since(connection->timers[_network_halo2_connection_timer_packet_received].time) >=
					OBSERVER_RECEIVE_SILENCE_TIME)
				network_halo2_link_connection_close(connection, _network_halo2_close_reason_peer_silent);
			return;
		}
	}
	channel->activity_start_time = observer_time_get();
}

/* K network_observer_channel_wind_down (@retail 0x77580) */
static int observer_channel_wind_down(struct network_halo2_observer *observer, int32_t channel_index, int32_t reason)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];
	int blocked = 1, expired;

	if (channel->connection_index != NONE)
	{
		struct network_halo2_link_connection *connection = connection_of(channel);

		if (connection->state == _network_halo2_link_connection_state_established)
		{
			if (network_halo2_link_connection_send_capacity(connection) < OBSERVER_SEND_WINDOW_BYTES)
				blocked = 0;
			else
				network_halo2_link_connection_close(connection, reason);
		}
	}
	if (!channel->idle_start_time)
		channel->idle_start_time = observer_time_get();
	expired = observer_time_since(channel->idle_start_time) > OBSERVER_UNUSED_CHANNEL_WAIT_TIME;
	if (blocked)
	{
		if (!channel->blocked_start_time)
			channel->blocked_start_time = observer_time_get();
		if (expired || observer_time_since(channel->blocked_start_time) > OBSERVER_BLOCKED_CHANNEL_WAIT_TIME)
			return 1;
	}
	else
	{
		channel->blocked_start_time = 0;
		if (expired)
			return 1;
	}
	return !network_transport_halo2_address_is_set(&channel->address);
}

int32_t network_halo2_observer_channel_connect_status(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel const *channel = &observer->channels[channel_index];

	if (network_transport_halo2_address_is_set(&channel->address))
	{
		network_halo2_security_connect(&channel->address);
		return network_halo2_security_get_connect_status(&channel->address);
	}
	return _network_halo2_connect_status_idle;
}

/* K network_observer_channel_forget_address (@retail 0x784a0) (no XNet
registration to undo; the gateway's pending messages go with its next
send) */
static void observer_channel_forget_address(struct network_halo2_observer *observer, int32_t channel_index, int mark_owner,
	int32_t reason)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];

	if (channel->connection_index != NONE)
	{
		struct network_halo2_link_connection *connection = connection_of(channel);

		if (connection->state > _network_halo2_link_connection_state_closed)
			network_halo2_link_connection_close(connection, reason);
	}
	if (network_transport_halo2_address_is_set(&channel->address))
	{
		if (mark_owner && channel->owner_index >= 0 && channel->owner_index < NETWORK_HALO2_OBSERVER_OWNER_COUNT)
			channel->failed_owner_mask |= 1U << channel->owner_index;
		/* (K: XNetUnregisterInAddr, which por2 answers with a close) */
		if (network_transport_halo2_uses_por2())
			por2_halo2_unregister_secure(channel->address.address.ipv4_address);
		memset(&channel->address, 0, sizeof(channel->address));
	}
}

/* K network_observer_channel_dispose (@retail 0x76ef0) */
static void observer_channel_dispose(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];

	observer_channel_forget_address(observer, channel_index, 0, _network_halo2_close_reason_channel_unused);
	if (channel->connection_index != NONE)
	{
		network_halo2_link_connection_dispose(connection_of(channel));
		channel->connection_index = NONE;
	}
	memset(channel, 0, sizeof(*channel));
	channel->connection_index = NONE;
}

/* K network_observer_channel_check_connect (@retail 0x76f50) */
static void observer_channel_check_connect(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];
	int32_t state = channel->state;

	if (state <= _network_halo2_channel_state_find_address)
		return;
	if (state == _network_halo2_channel_state_address_pending)
	{
		int32_t status = network_halo2_observer_channel_connect_status(observer, channel_index);

		if (status == _network_halo2_connect_status_connected)
			observer_set_channel_state(observer, _network_halo2_channel_state_address_ready, channel_index);
		else if (status != _network_halo2_connect_status_pending)
		{
			observer_channel_forget_address(observer, channel_index, 1, _network_halo2_close_reason_none);
			observer_set_channel_state(observer, _network_halo2_channel_state_find_address, channel_index);
			channel->attempts++;
		}
		return;
	}
	if (network_halo2_observer_channel_connect_status(observer, channel_index) != _network_halo2_connect_status_connected)
	{
		observer_channel_forget_address(observer, channel_index, 1, _network_halo2_close_reason_address_lost);
		observer_set_channel_state(observer, _network_halo2_channel_state_find_address, channel_index);
		channel->attempts = 0;
	}
}

/* K network_observer_channel_find_address (@retail 0x78330) */
static int observer_channel_find_address(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];
	int32_t status = network_halo2_observer_channel_connect_status(observer, channel_index), owner;

	if (status > _network_halo2_connect_status_idle && status <= _network_halo2_connect_status_connected)
		return 1;
	observer_channel_forget_address(observer, channel_index, 0, _network_halo2_close_reason_none);
	for (owner = 0; owner < NETWORK_HALO2_OBSERVER_OWNER_COUNT; owner++)
	{
		if ((channel->owner_mask & (1 << owner)) && !(channel->failed_owner_mask & (1U << owner)) &&
			observer_get_owner_address(observer, owner, &channel->remote_address, &channel->address, &channel->key_index, &channel->id))
		{
			channel->owner_index = owner;
			return 1;
		}
	}
	return 0;
}

/* K network_observer_channel_needs_host_keepalive (@retail 0x77940) */
static int observer_channel_needs_host_keepalive(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];
	int32_t owner;

	if (channel->connection_index == NONE)
		return 0;
	{
		struct network_halo2_link_connection *connection = connection_of(channel);

		if (connection->state < _network_halo2_link_connection_state_establishing ||
			observer_time_since(connection->timers[_network_halo2_connection_timer_reliable_sent].time) < OBSERVER_HOST_SEND_IDLE_TIME)
			return 0;
	}
	for (owner = 0; owner < NETWORK_HALO2_OBSERVER_OWNER_COUNT; owner++)
	{
		struct network_halo2_channel_owner const *channel_owner = observer->owners[owner].channel_owner;

		if ((channel->owner_mask & (1 << owner)) && channel_owner->accepts_channel(channel_owner->context, channel_index))
			return 1;
	}
	return 0;
}

/* K network_observer_update_connection (@retail 0x76ff0) */
static void observer_update_connection(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];
	struct network_halo2_link_connection *connection = NULL;
	int32_t i;

	if (!channel->state)
		return;
	if (channel->connection_index != NONE)
	{
		connection = connection_of(channel);
		switch (channel->state)
		{
		case _network_halo2_channel_state_connecting:
		case _network_halo2_channel_state_reconnecting:
			if (connection->state == _network_halo2_link_connection_state_established)
				observer_set_channel_state(observer, _network_halo2_channel_state_established, channel_index);
			else if (connection->state <= _network_halo2_link_connection_state_closed)
			{
				switch (connection->close_reason)
				{
				case _network_halo2_close_reason_host_unreachable:
					observer_channel_forget_address(observer, channel_index, 1, _network_halo2_close_reason_none);
					observer_set_channel_state(observer, _network_halo2_channel_state_find_address, channel_index);
					channel->attempts = 0;
					break;
				case _network_halo2_close_reason_link_closed:
				case _network_halo2_close_reason_no_route:
				case _network_halo2_close_reason_refused:
					observer_channel_forget_address(observer, channel_index, 1, _network_halo2_close_reason_attempt_failed);
					observer_set_channel_state(observer, _network_halo2_channel_state_closed, channel_index);
					goto state_updated;
				}
				if (channel->state == _network_halo2_channel_state_connecting)
				{
					observer_set_channel_state(observer, _network_halo2_channel_state_connect_wait, channel_index);
					channel->attempts++;
				}
				else
				{
					observer_set_channel_state(observer, _network_halo2_channel_state_reconnect_wait, channel_index);
					channel->attempts++;
				}
			}
			break;
		case _network_halo2_channel_state_established:
			if (connection->state != _network_halo2_link_connection_state_established)
			{
				if (connection->state > _network_halo2_link_connection_state_closed)
					observer_set_channel_state(observer, _network_halo2_channel_state_reconnecting, channel_index);
				else
				{
					observer_set_channel_state(observer, _network_halo2_channel_state_reconnect_wait, channel_index);
					channel->attempts = 0;
				}
			}
			break;
		default:
			break;
		}
	}
	else
	{
		observer_channel_forget_address(observer, channel_index, 1, _network_halo2_close_reason_none);
		observer_set_channel_state(observer, _network_halo2_channel_state_closed, channel_index);
	}
state_updated:
	/* the owners told that the connection they know of has ended */
	if (channel->flags & _network_halo2_channel_connected_flag)
	{
		if (!connection || connection->state != _network_halo2_link_connection_state_established ||
			connection->local_sequence != channel->local_sequence)
		{
			for (i = 0; i < NETWORK_HALO2_OBSERVER_OWNER_COUNT; i++)
			{
				struct network_halo2_channel_owner const *owner = observer->owners[i].channel_owner;

				if (channel->owner_mask & (1 << i))
					owner->channel_connection_changed(owner->context, channel_index, channel->local_sequence, 0);
			}
			channel->flags &= (unsigned char)~_network_halo2_channel_connected_flag;
			channel->local_sequence = NONE;
		}
	}
	/* a new connection: the send clock backdated a second so the first packet can go, the owners told */
	if (!(channel->flags & _network_halo2_channel_connected_flag) && channel->state == _network_halo2_channel_state_established)
	{
		channel->activity_start_time = observer_time_get();
		channel->send_clock_time = observer_time_get() - OBSERVER_MILLISECONDS_PER_SECOND;
		channel->flags |= _network_halo2_channel_connected_flag | _network_halo2_channel_was_connected_flag;
		channel->local_sequence = connection->local_sequence;
		for (i = 0; i < NETWORK_HALO2_OBSERVER_OWNER_COUNT; i++)
		{
			struct network_halo2_channel_owner const *owner = observer->owners[i].channel_owner;

			if (channel->owner_mask & (1 << i))
				owner->channel_connection_changed(owner->context, channel_index, channel->local_sequence, 1);
		}
	}
}

int32_t network_halo2_observer_attach_channel(struct network_halo2_observer *observer, int32_t owner_index,
	struct network_halo2_member_identity const *address)
{
	struct network_halo2_observer_channel *channels = observer->channels;
	int32_t i, result = NONE;

	network_halo2_security_remember(address);
	for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT; i++)
	{
		if (channels[i].state && !memcmp(address, &channels[i].remote_address, sizeof(*address)))
		{
			result = i;
			break;
		}
	}
	if (result == NONE)
	{
		int32_t index = NONE;

		for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT && index == NONE; i++)
			if (!channels[i].state)
				index = i;
		if (index == NONE)
		{
			for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT && index == NONE; i++)
			{
				if (channels[i].state && !channels[i].owner_mask)
				{
					index = i;
					observer_channel_dispose(observer, i);
				}
			}
		}
		if (index != NONE)
		{
			struct network_halo2_observer_channel *channel = &channels[index];
			int32_t connection_index = network_halo2_link_connection_allocate(NETWORK_HALO2_OBSERVER_CONNECTION_FLAGS);

			if (connection_index != NONE)
			{
				channel->connection_index = connection_index;
				network_halo2_link_connection_get(connection_index)->owner = &observer_connection_owner;
				channel->state = _network_halo2_channel_state_find_address;
				channel->state_start_time = observer_time_get();
				channel->local_sequence = NONE;
				channel->remote_address = *address;
				channel->activity_start_time = observer_time_get();
				channel->idle_start_time = 0;
				channel->blocked_start_time = 0;
				channel->attempts = 0;
				channel->failed_owner_mask = 0;
				channel->owner_index = NONE;
				observer_channel_forget_address(observer, index, 0, _network_halo2_close_reason_none);
				result = index;
			}
		}
	}
	if (result != NONE)
	{
		struct network_halo2_observer_channel *channel = &channels[result];

		channel->owner_mask |= (unsigned char)(1 << owner_index);
		if (channel->flags & _network_halo2_channel_connected_flag)
			observer->owners[owner_index].channel_owner->channel_connection_changed(observer->owners[owner_index].channel_owner->context,
				result, channel->local_sequence, 1);
	}
	return result;
}

/* K s_network_observer::channel_advance_connection (@retail 0x776a0) */
static void observer_channel_advance_connection(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];
	struct network_halo2_link_connection *connection;

	if (!channel->state || channel->connection_index == NONE)
		return;
	connection = connection_of(channel);
	if (channel->state == _network_halo2_channel_state_closed &&
		observer_time_since(channel->state_start_time) >= OBSERVER_CLOSED_CHANNEL_RETRY_TIME)
	{
		observer_set_channel_state(observer, _network_halo2_channel_state_find_address, channel_index);
		channel->attempts = 0;
		channel->failed_owner_mask = 0;
		channel->owner_index = NONE;
		observer_channel_forget_address(observer, channel_index, 0, _network_halo2_close_reason_none);
		observer_channel_check_connect(observer, channel_index);
		observer_update_connection(observer, channel_index);
		observer_channel_advance_connection(observer, channel_index);
	}
	if (channel->state == _network_halo2_channel_state_address_ready && (channel->flags & _network_halo2_channel_requested_flag))
	{
		observer_set_channel_state(observer, _network_halo2_channel_state_connect_wait, channel_index);
		channel->attempts = 0;
	}
	if (channel->state == _network_halo2_channel_state_find_address || channel->state == _network_halo2_channel_state_connect_wait ||
		channel->state == _network_halo2_channel_state_reconnect_wait)
	{
		int32_t attempt_count;
		int32_t const *delays;
		int due = 0;

		if (channel->state == _network_halo2_channel_state_find_address)
		{
			attempt_count = OBSERVER_ADDRESS_ATTEMPT_COUNT;
			delays = observer_address_delays;
		}
		else if (!(channel->flags & _network_halo2_channel_was_connected_flag))
		{
			attempt_count = OBSERVER_CONNECT_ATTEMPT_COUNT;
			delays = observer_connect_delays;
		}
		else
		{
			attempt_count = OBSERVER_RECONNECT_ATTEMPT_COUNT;
			delays = observer_reconnect_delays;
		}
		if (channel->attempts || (channel->flags & _network_halo2_channel_was_connected_flag))
		{
			int owner_allows_retry = 0;
			int32_t i;

			for (i = 0; i < NETWORK_HALO2_OBSERVER_OWNER_COUNT; i++)
			{
				struct network_halo2_channel_owner const *owner = observer->owners[i].channel_owner;

				if ((channel->owner_mask & (1 << i)) &&
					owner->channel_may_retry_connection(owner->context, channel_index,
						(channel->flags >> _network_halo2_channel_was_connected_bit) & 1))
					owner_allows_retry = 1;
			}
			if (!owner_allows_retry)
			{
				if (observer_channel_wind_down(observer, channel_index, _network_halo2_close_reason_none))
				{
					observer_channel_forget_address(observer, channel_index, 0, _network_halo2_close_reason_none);
					observer_set_channel_state(observer, _network_halo2_channel_state_closed, channel_index);
				}
				return;
			}
		}
		channel->idle_start_time = 0;
		channel->blocked_start_time = 0;
		if (channel->attempts >= 0 && channel->attempts < attempt_count)
			due = observer_time_since(channel->state_start_time) >= delays[channel->attempts];
		else
		{
			observer_channel_forget_address(observer, channel_index, 0, _network_halo2_close_reason_none);
			observer_set_channel_state(observer, _network_halo2_channel_state_closed, channel_index);
		}
		if (due)
		{
			if (channel->state == _network_halo2_channel_state_find_address)
			{
				if (observer_channel_find_address(observer, channel_index))
					observer_set_channel_state(observer, _network_halo2_channel_state_address_pending, channel_index);
				else
					observer_set_channel_state(observer, _network_halo2_channel_state_closed, channel_index);
			}
			else
			{
				network_halo2_link_connection_connect(&channel->address, connection, 1);
				observer_set_channel_state(observer, channel->state == _network_halo2_channel_state_connect_wait ?
					_network_halo2_channel_state_connecting : _network_halo2_channel_state_reconnecting, channel_index);
			}
		}
	}
}

void network_halo2_observer_answer_connect_request(struct network_halo2_observer *observer,
	struct network_halo2_address const *address, struct network_halo2_connection_request const *request)
{
	struct network_halo2_connection_refusal refusal;
	struct network_halo2_member_identity remote;
	uint32_t flags = request->flags, connection_flags = 0;
	int32_t index;

	if (network_halo2_security_get_connect_status(address) != _network_halo2_connect_status_connected)
	{
		refusal.reason = _network_halo2_connect_refusal_address_not_ready;
		goto send_refusal;
	}
	if (network_transport_halo2_address_is_loopback(address) || (flags & _network_halo2_link_connection_loopback_flags))
		goto invalid_request;
	/* the sender's flags at this end: near and far change places */
	if (flags & _network_halo2_link_connection_far_end_flag)
		connection_flags |= _network_halo2_link_connection_near_end_flag;
	if (flags & _network_halo2_link_connection_near_end_flag)
		connection_flags |= _network_halo2_link_connection_far_end_flag;
	connection_flags |= flags & (_network_halo2_link_connection_unacknowledged_flag | _network_halo2_link_connection_acknowledgement_stream_flag |
		_network_halo2_link_connection_message_stream_flag | _network_halo2_link_connection_own_client_flag);
	if (!network_halo2_link_connection_flags_valid(connection_flags))
	{
invalid_request:
		refusal.reason = _network_halo2_connect_refusal_invalid_request;
		goto send_refusal;
	}
	if (network_halo2_security_resolve_address(address, 0, &remote))
	{
		for (index = 0; index < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT; index++)
		{
			struct network_halo2_observer_channel *channel = &observer->channels[index];
			struct network_halo2_link_connection *connection;

			if (!channel->state || memcmp(&remote, &channel->remote_address, sizeof(remote)) || !channel->owner_mask)
				continue;
			connection = connection_of(channel);
			if (connection->state > _network_halo2_link_connection_state_closed)
			{
				uint32_t sequence_delta = (uint32_t)((int32_t)request->sequence - connection->remote_sequence);

				if (!network_transport_halo2_address_is_equal(&connection->address, address, 0))
					network_halo2_link_connection_close(connection, _network_halo2_close_reason_replaced);
				else if (connection->remote_sequence != NONE && sequence_delta > 0)
					network_halo2_link_connection_close(connection, _network_halo2_close_reason_replaced);
			}
			if (connection->state <= _network_halo2_link_connection_state_closed)
			{
				channel->address = *address;
				channel->key_index = NONE;
				memset(&channel->id, 0, sizeof(channel->id));
				channel->owner_index = NONE;
				network_halo2_link_connection_connect(address, connection, 0);
				observer_set_channel_state(observer, _network_halo2_channel_state_connecting, index);
				channel->attempts = 0;
				observer_update_connection(observer, index);
			}
			network_halo2_link_connection_establish(connection, (int32_t)request->sequence);
			observer_channel_check_connect(observer, index);
			observer_update_connection(observer, index);
			return;
		}
	}
	refusal.reason = _network_halo2_connect_refusal_unknown_machine;
send_refusal:
	refusal.receiver_sequence = (int32_t)request->sequence;
	network_message_gateway_halo2_queue(observer->out_of_band_sender, address, _network_halo2_message_connect_refuse, &refusal);
}

void network_halo2_observer_request_channel(struct network_halo2_observer *observer, int32_t channel_index)
{
	struct network_halo2_observer_channel *channel = &observer->channels[channel_index];

	if (channel->connection_index == NONE)
		return;
	if (channel->state == _network_halo2_channel_state_closed)
	{
		observer_set_channel_state(observer, _network_halo2_channel_state_find_address, channel_index);
		channel->attempts = 0;
	}
	channel->flags |= _network_halo2_channel_requested_flag;
	observer_channel_check_connect(observer, channel_index);
	observer_update_connection(observer, channel_index);
	observer_channel_advance_connection(observer, channel_index);
}

void network_halo2_observer_update(struct network_halo2_observer *observer)
{
	int32_t i;

	for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT; i++)
	{
		struct network_halo2_observer_channel *channel = &observer->channels[i];

		if (!channel->state)
			continue;
		if (!channel->owner_mask && observer_channel_wind_down(observer, i, _network_halo2_close_reason_channel_unused))
			observer_channel_dispose(observer, i);
		if (channel->state)
		{
			observer_channel_check_connect(observer, i);
			observer_update_connection(observer, i);
			observer_channel_advance_connection(observer, i);
			observer_check_channel_activity(observer, i);
			/* (K network_observer_channel_update_qos_lookup: ours ends at once, with no result) */
			channel->flags |= _network_halo2_channel_qos_done_flag;
		}
	}
	/* (K network_observer_update_channel_budgets, _control_bandwidth, _set_voice_restriction: the bandwidth
	control, not ported: no budget) */
}

void network_halo2_observer_dispose(struct network_halo2_observer *observer)
{
	int32_t i;

	for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT; i++)
	{
		struct network_halo2_observer_channel *channel = &observer->channels[i];

		if (channel->state && channel->connection_index != NONE)
		{
			struct network_halo2_link_connection *connection = connection_of(channel);

			if (connection->state > _network_halo2_link_connection_state_closed)
			{
				network_halo2_link_connection_close(connection, _network_halo2_close_reason_disposed);
				observer_update_connection(observer, i);
			}
		}
	}
	for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT; i++)
	{
		struct network_halo2_observer_channel *channel = &observer->channels[i];

		if (channel->state && channel->connection_index != NONE)
		{
			network_halo2_link_connection_dispose(connection_of(channel));
			channel->connection_index = NONE;
		}
		memset(channel, 0, sizeof(*channel));
		channel->connection_index = NONE;
	}
	memset(observer->owners, 0, sizeof(observer->owners));
	if (connection_observer == observer)
		connection_observer = NULL;
}

/* ---------- the packet pacing (K s_network_observer::build_packet, @retail 0x75fc0) */

/* the part for a channel with no simulation view, no voice and no
measured budget (no bandwidth control yet): a keepalive where an owner
accepts the channel after a second without a numbered packet; messages at
once; a receipt report alone four times a second; slower as the numbered
packets fill the window the peer has yet to acknowledge. The send clock
counts milliseconds where K's counts the display's refreshes */
enum
{
	OBSERVER_PACKET_PAYLOAD_BYTES = 1302, /* K k_packet_payload_bytes */
	OBSERVER_STREAM_ALIGNMENT_BYTES = 8,
};

#define OBSERVER_PRIORITY_PACKETS_PER_SECOND 4.0f
#define OBSERVER_IMMEDIATE_PACKET_RATE -1.0f
#define OBSERVER_RELIABLE_WINDOW_THRESHOLD 0.5f
#define OBSERVER_MINIMUM_PACING_SECONDS 1.0f
#define OBSERVER_MAXIMUM_PACING_SECONDS 30.0f

static int observer_build_packet(void *owner, int32_t connection_index, int ordinary, int priority, int reliable, int *send_reliable,
	int *pad, int32_t *capacity, int32_t *voice_size, int32_t voice_capacity, void *voice_data)
{
	struct network_halo2_observer *observer = connection_observer;
	struct network_halo2_link_connection *connection = network_halo2_link_connection_get(connection_index);
	struct network_halo2_observer_channel *channel;
	int32_t now = network_halo2_clock_now(), elapsed, send_interval = NONE, stream_bytes, stream_limit, channel_index = NONE, i;
	float packet_rate = OBSERVER_IMMEDIATE_PACKET_RATE;
	int host_keepalive = 0, can_send = 1;

	(void)owner;
	(void)voice_capacity;
	(void)voice_data;
	if (!observer)
		return 0;
	for (i = 0; i < NETWORK_HALO2_OBSERVER_CHANNEL_COUNT && channel_index == NONE; i++)
		if (observer->channels[i].state && observer->channels[i].connection_index == connection_index)
			channel_index = i;
	if (channel_index == NONE)
		return 0;
	channel = &observer->channels[channel_index];
	if (observer_channel_needs_host_keepalive(observer, channel_index))
	{
		priority = 1;
		reliable = 1;
		host_keepalive = 1;
	}
	if (!host_keepalive && !ordinary)
		packet_rate = priority ? OBSERVER_PRIORITY_PACKETS_PER_SECOND : 0.0f;
	if (connection->state == _network_halo2_link_connection_state_established && !host_keepalive)
	{
		int32_t window_size = connection->flags & _network_halo2_link_connection_acknowledgement_stream_flag ?
			NETWORK_HALO2_SENT_PACKET_WINDOW_SIZE : 0;
		float window_ratio = (float)network_halo2_link_connection_get_reliable_window(connection) /
			((float)window_size * OBSERVER_RELIABLE_WINDOW_THRESHOLD);

		if (window_ratio < 1.0f)
		{
			float interval_seconds = OBSERVER_MINIMUM_PACING_SECONDS +
				(1.0f - window_ratio) * (OBSERVER_MAXIMUM_PACING_SECONDS - OBSERVER_MINIMUM_PACING_SECONDS);

			if (!(packet_rate > 0.0f && 1.0f / interval_seconds > packet_rate))
				packet_rate = 1.0f / interval_seconds;
		}
	}
	elapsed = now - channel->send_clock_time;
	if (elapsed < 0)
	{
		channel->send_clock_time = now;
		elapsed = 0;
	}
	if (packet_rate > 0.0f)
	{
		send_interval = (int32_t)lrintf(1000.0f / packet_rate);
		can_send = elapsed >= send_interval;
	}
	else if (packet_rate == 0.0f)
		can_send = 0;
	if (!can_send)
		return 0;
	if (send_interval >= 0)
	{
		channel->send_clock_time += send_interval;
		if (channel->send_clock_time + send_interval <= now)
			channel->send_clock_time = now;
	}
	stream_bytes = NETWORK_HALO2_PACKET_PAYLOAD_BYTES;
	stream_limit = OBSERVER_PACKET_PAYLOAD_BYTES;
	stream_limit -= stream_limit % OBSERVER_STREAM_ALIGNMENT_BYTES;
	if (stream_bytes > OBSERVER_STREAM_ALIGNMENT_BYTES)
		stream_bytes -= stream_bytes % OBSERVER_STREAM_ALIGNMENT_BYTES;
	if (stream_bytes > stream_limit)
		stream_bytes = stream_limit;
	*capacity = stream_bytes;
	*voice_size = 0;
	*send_reliable = reliable;
	*pad = 0;
	return 1;
}

#endif
