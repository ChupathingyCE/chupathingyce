/*
NETWORK_MESSAGES_HALO2.H

Halo 2's network messages: the 45 types of K e_network_message_type, the
table that gives each its decoded size and its two codecs, the 24-bit
header (an 8-bit type and the 16-bit size of the decoded record) and the
records the codecs read and write.

The size in a header is the Xbox's sizeof of the decoded record, so every
record here keeps the Xbox's layout (checked below against Kirk's layout
checks); the fields use fixed widths so that every build, 32- or 64-bit,
has the same layout. Their bits on the wire are Kirk's encoders', bit for
bit (tools/test_halo2_net.py).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/network/network_message_types.h, network_connection_messages.h,
network_session_messages.h, network_session_records.h,
network_membership_update.h, simulation_message_records.h,
K/include/players/player_team_colors.h; the codecs' files are in
network_messages_halo2.c.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __NETWORK_MESSAGES_HALO2_H
#define __NETWORK_MESSAGES_HALO2_H
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bitstream_halo2.h"

/* ---------- constants */

/* K e_network_message_type: the header's type is the index, so the order matters */
enum
{
	_network_halo2_message_ping,
	_network_halo2_message_pong,
	_network_halo2_message_broadcast_search,
	_network_halo2_message_broadcast_reply,
	_network_halo2_message_connect_request,
	_network_halo2_message_connect_refuse,
	_network_halo2_message_connect_establish,
	_network_halo2_message_connect_closed,
	_network_halo2_message_join_request,
	_network_halo2_message_join_abort,
	_network_halo2_message_join_refuse,
	_network_halo2_message_leave_session,
	_network_halo2_message_leave_acknowledge,
	_network_halo2_message_session_disband,
	_network_halo2_message_session_boot,
	_network_halo2_message_host_handoff,
	_network_halo2_message_peer_handoff,
	_network_halo2_message_host_transition,
	_network_halo2_message_host_reestablish,
	_network_halo2_message_host_decline,
	_network_halo2_message_peer_reestablish,
	_network_halo2_message_peer_establish,
	_network_halo2_message_election,
	_network_halo2_message_election_refuse,
	_network_halo2_message_time_synchronize,
	_network_halo2_message_membership_update,
	_network_halo2_message_peer_properties,
	_network_halo2_message_delegate_leader,
	_network_halo2_message_boot_machine,
	_network_halo2_message_player_add,
	_network_halo2_message_player_refuse,
	_network_halo2_message_player_remove,
	_network_halo2_message_player_properties,
	_network_halo2_message_parameters_update,
	_network_halo2_message_parameters_request,
	_network_halo2_message_countdown_timer,
	_network_halo2_message_mode_acknowledge,
	_network_halo2_message_view_establishment,
	_network_halo2_message_player_acknowledge,
	_network_halo2_message_synchronous_update,
	_network_halo2_message_synchronous_actions,
	_network_halo2_message_synchronous_join,
	_network_halo2_message_synchronous_gamestate,
	_network_halo2_message_game_results,
	_network_halo2_message_test,

	NETWORK_HALO2_MESSAGE_TYPE_COUNT
};

/* field widths (K network_connection_messages.h, network_session_messages.h) */
enum
{
	NETWORK_HALO2_MESSAGE_TYPE_BITS = 8,
	NETWORK_HALO2_MESSAGE_SIZE_BITS = 16,

	NETWORK_HALO2_LONG_BITS = 32,
	NETWORK_HALO2_SESSION_ID_BITS = 64,
	NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS = 16,
	NETWORK_HALO2_PONG_STATE_BITS = 2,
	NETWORK_HALO2_CONNECTION_FLAG_BITS = 8,
	NETWORK_HALO2_CONNECT_REFUSAL_BITS = 3,
	NETWORK_HALO2_CLOSE_REASON_BITS = 5,

	NETWORK_HALO2_MACHINE_ADDRESS_BITS = 48,
	NETWORK_HALO2_USER_ID_BITS = 96,
	NETWORK_HALO2_MEMBER_IDENTITY_BITS = 288,
	NETWORK_HALO2_SESSION_INDEX_BITS = 4,
	NETWORK_HALO2_SESSION_COUNT_BITS = 5,
	NETWORK_HALO2_SESSION_MASK_BITS = 16,
	NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS = 2,
	NETWORK_HALO2_CONTROLLER_INDEX_BITS = 2,
	NETWORK_HALO2_HOPPER_LEVEL_BITS = 7,
	NETWORK_HALO2_HOPPER_RATING_BITS = 30,
	NETWORK_HALO2_MAP_LOAD_STATUS_BITS = 3,
	NETWORK_HALO2_MAP_LOAD_PERCENT_BITS = 7,
	NETWORK_HALO2_ADDRESS_TRANSLATION_BITS = 2,
	NETWORK_HALO2_LATENCY_BITS = 11,
	NETWORK_HALO2_HOPPER_MAP_STATUS_BITS = 2,
	NETWORK_HALO2_ONLINE_ROUND_STATUS_BITS = 4,
	NETWORK_HALO2_PLAYER_CHANGE_KIND_BITS = 2,
	NETWORK_HALO2_CHANGE_COUNT_BITS = 5,
	NETWORK_HALO2_JOIN_TYPE_BITS = 2,
	NETWORK_HALO2_JOIN_LEVEL_BITS = 8,
	NETWORK_HALO2_JOIN_RATING_BITS = 31,
	NETWORK_HALO2_JOIN_REFUSAL_BITS = 4,
	NETWORK_HALO2_ELECTION_REFUSAL_BITS = 4,
	NETWORK_HALO2_TIME_SYNCHRONIZE_BITS = 1,

	/* K network_session_codecs.cpp: a player's properties */
	NETWORK_HALO2_APPEARANCE_COLOR_BITS = 5,
	NETWORK_HALO2_APPEARANCE_MODEL_BITS = 3,
	NETWORK_HALO2_EMBLEM_INDEX_BITS = 6,
	NETWORK_HALO2_EMBLEM_FLAG_BITS = 4,
	NETWORK_HALO2_PLAYER_TEAM_BITS = 4,
	NETWORK_HALO2_PLAYER_HANDICAP_BITS = 2,
	NETWORK_HALO2_PLAYER_ACCESS_LEVEL_BITS = 3,
	NETWORK_HALO2_PAYLOAD_HOPPER_INDEX_BITS = 4,

	/* K simulation_message_codecs.cpp */
	NETWORK_HALO2_VIEW_STATE_BITS = 3,
	NETWORK_HALO2_PLAYER_KEY_BITS = 96,
	NETWORK_HALO2_TEST_NUMBER_BITS = 16,
};

/* limits and values */
enum
{
	NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION = 16,
	NETWORK_HALO2_MAXIMUM_PLAYERS_PER_MACHINE = 4,
	NETWORK_HALO2_MACHINE_NAME_LENGTH = 16,
	NETWORK_HALO2_SESSION_NAME_LENGTH = 32,
	NETWORK_HALO2_PLAYER_NAME_LENGTH = 32,
	NETWORK_HALO2_CLAN_NAME_LENGTH = 16,
	NETWORK_HALO2_HOPPER_COUNT = 16,
	NETWORK_HALO2_HOPPER_MAP_STATUS_COUNT = 4,
	NETWORK_HALO2_ONLINE_ROUND_STATUS_COUNT = 9,
	NETWORK_HALO2_MAP_LOAD_STATUS_COUNT = 5,
	NETWORK_HALO2_MEMBER_LATENCY_MAXIMUM = 2000,
	NETWORK_HALO2_MEMBERSHIP_UPDATE_MAXIMUM_CHANGES = 32,
	NETWORK_HALO2_PONG_STATE = 2,
	NETWORK_HALO2_PONG_STATE_COUNT = 3,
	NETWORK_HALO2_SESSION_QUERY_VERSION = 2,
	NETWORK_HALO2_CLOSE_REASON_COUNT = 18,
	NETWORK_HALO2_ELECTION_REFUSAL_END = 11,
	NETWORK_HALO2_VIEW_STATE_COUNT = 6,
	NETWORK_HALO2_PLAYER_PALETTE_COUNT = 18,
	NETWORK_HALO2_PLAYER_MODEL_COUNT = 4,
	NETWORK_HALO2_EMBLEM_FOREGROUND_COUNT = 64,
	NETWORK_HALO2_EMBLEM_BACKGROUND_COUNT = 32,
	NETWORK_HALO2_INVALID_EMBLEM_FLAGS = 0xF0,
	NETWORK_HALO2_PLAYER_ACCESS_LEVEL_COUNT = 8,
	NETWORK_HALO2_JOIN_TYPE_MATCHMAKING = 2,
};

/* K e_membership_player_change_kind, e_time_synchronize_type and _time */
enum
{
	_network_halo2_player_change_remove,
	_network_halo2_player_change_add,
	_network_halo2_player_change_update,
	NETWORK_HALO2_PLAYER_CHANGE_KIND_COUNT,

	_network_halo2_time_synchronize_request = 0,
	_network_halo2_time_synchronize_reply,
	NETWORK_HALO2_TIME_SYNCHRONIZE_TYPE_COUNT,

	_network_halo2_peer_send_time = 0,
	_network_halo2_peer_receive_time,
	_network_halo2_host_receive_time,
	_network_halo2_host_send_time,
};

/* K e_join_refusal (some) */
enum
{
	_network_halo2_join_refusal_none = 0,
	_network_halo2_join_refusal_closed = 2,
	_network_halo2_join_refusal_unavailable = 3,
	_network_halo2_join_refusal_full = 4,
};

/* ---------- records (the Xbox's layouts) */

/* K s_session_id: 64 bits, low half first */
struct network_halo2_session_id
{
	int32_t low;
	int32_t high;
};

/* K XUID as the messages keep it: 12 bytes (the user id's halves, the flags) */
struct network_halo2_xuid
{
	uint32_t words[3];
};

/* K s_machine_address: the six bytes of XNADDR::abEnet */
struct network_halo2_machine_address
{
	unsigned char bytes[6];
};

/* K s_session_member_identity: a machine's whole XNADDR (0x24 bytes): the
address and port words, then the machine's six bytes at 0xa, then the
online part */
struct network_halo2_member_identity
{
	unsigned char bytes[0x24];
};
enum { NETWORK_HALO2_MEMBER_IDENTITY_MACHINE_OFFSET = 0xA };

/* K s_network_message_echo_request, _echo_reply */
struct network_halo2_echo_request
{
	uint16_t identifier;
	unsigned char pad02[2];
	int32_t timestamp;
	unsigned char ignored_flag;
	unsigned char pad09[3];
};

struct network_halo2_echo_reply
{
	uint16_t identifier;
	unsigned char pad02[2];
	int32_t timestamp;
	int32_t state;
};

/* K s_network_message_session_query (a broadcast search) */
struct network_halo2_session_query
{
	uint16_t version;
	unsigned char pad02[2];
	struct network_halo2_session_id session_id;
};

/* K s_network_message_connection_request, _refusal, _established, _connect_closed */
struct network_halo2_connection_request
{
	uint32_t sequence;
	uint32_t flags;
};

struct network_halo2_connection_refusal
{
	int32_t receiver_sequence;
	int32_t reason;
};

struct network_halo2_connection_established
{
	int32_t receiver_sequence;
	int32_t sender_sequence;
};

struct network_halo2_connect_closed
{
	int32_t receiver_sequence;
	int32_t sender_sequence;
	int32_t reason;
};

/* K s_matchmaking_join_details */
struct network_halo2_join_details
{
	int32_t join_type;
	int32_t host_downstream_bandwidth;
	int32_t host_upstream_bandwidth;
	int32_t search_time;
	int32_t median_round_trip_time;
	int32_t average_level;
	int32_t maximum_level;
	int32_t minimum_level;
	uint32_t common_clan_id[3];
};

/* K s_session_join_request */
struct network_halo2_join_request
{
	int32_t player_count;
	struct network_halo2_xuid player_identities[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t hopper_levels[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t hopper_ratings[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	unsigned char party_session_id[8];
	unsigned char reserves_places;
	unsigned char pad14d[3];
	int32_t reservation_timeout;
	struct network_halo2_join_details details;
	int32_t nonce[2];
	struct network_halo2_member_identity member_identity;
};

/* K s_network_message_joining_request */
struct network_halo2_joining_request
{
	uint16_t version;
	uint16_t pad02;
	struct network_halo2_session_id session_id;
	struct network_halo2_join_request request;
};

/* K s_network_message_join_abort, _join_refusal */
struct network_halo2_join_abort
{
	struct network_halo2_session_id session_id;
	int32_t nonce[2];
};

struct network_halo2_join_refusal
{
	struct network_halo2_session_id session_id;
	int32_t reason;
};

/* K s_network_message_handoff (packed to two: 0x2e bytes) */
#pragma pack(push, 2)
struct network_halo2_handoff
{
	struct network_halo2_session_id session_id;
	struct network_halo2_member_identity identity;
	int16_t member_index;
};
#pragma pack(pop)

/* K s_network_message_host_decline */
struct network_halo2_host_decline
{
	struct network_halo2_session_id session_id;
	unsigned char has_details;
	unsigned char recognizes_sender;
	unsigned char has_identity;
	unsigned char pad0b;
	struct network_halo2_member_identity identity;
};

/* K s_session_peer_map, s_network_message_election */
struct network_halo2_peer_map
{
	struct network_halo2_member_identity previous_host;
	struct network_halo2_member_identity proposed_host;
	int32_t membership_version;
	int32_t host_member_index;
	int32_t host_bandwidth_estimate;
	int32_t machine_count;
	struct network_halo2_machine_address machines[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	uint32_t reachable_mask;
	uint32_t agreement_mask;
};

struct network_halo2_election
{
	struct network_halo2_session_id session_id;
	struct network_halo2_peer_map map;
};

/* K s_network_message_election_refuse */
struct network_halo2_election_refuse
{
	struct network_halo2_session_id session_id;
	int32_t reason;
	unsigned char has_identity;
	struct network_halo2_member_identity identity; /* right after the flag, unaligned */
	unsigned char pad31[3];
};

/* K s_network_message_time_synchronize */
struct network_halo2_time_synchronize
{
	struct network_halo2_session_id session_id;
	int32_t times[4];
	uint16_t type;
	unsigned char pad1a[2];
};

/* K s_player_appearance */
struct network_halo2_player_appearance
{
	int8_t colors[4];
	int8_t model;
	unsigned char emblem_foreground;
	unsigned char emblem_background;
	unsigned char emblem_flags;
	unsigned char unused08[8];
};

/* K s_player_properties as the codec reads it (s_player_message_properties) */
struct network_halo2_player_properties
{
	uint16_t name[NETWORK_HALO2_PLAYER_NAME_LENGTH];
	struct network_halo2_player_appearance appearance;
	uint16_t clan_name[NETWORK_HALO2_CLAN_NAME_LENGTH];
	uint32_t clan_id[3];
	int8_t team;
	unsigned char handicap;
	int8_t displayed_level;
	int8_t highest_level;
	int8_t has_reached_betrayal_limit;
	int8_t access_level;
	unsigned char pad82[2];
	int32_t hopper_index;
	int16_t adjusted_level;
	int16_t hopper_level;
	int32_t hopper_rating;
};

/* K s_session_member_properties (what a peer reports of its machine) */
struct network_halo2_member_properties
{
	uint16_t machine_name[NETWORK_HALO2_MACHINE_NAME_LENGTH];
	uint16_t session_name[NETWORK_HALO2_SESSION_NAME_LENGTH];
	int32_t map_load_status;
	int32_t map_load_percent;
	int32_t downstream_bandwidth;
	int32_t estimated_bandwidth;
	int32_t address_translation_mode;
	int32_t member_latency[4]; /* the reachable mask, the minimum, average and maximum */
	int32_t hopper_map_status[NETWORK_HALO2_HOPPER_COUNT];
	int32_t online_round_status;
};

/* K s_session_member_properties_update */
struct network_halo2_member_properties_update
{
	unsigned char names_changed;
	unsigned char pad01;
	uint16_t machine_name[NETWORK_HALO2_MACHINE_NAME_LENGTH];
	uint16_t session_name[NETWORK_HALO2_SESSION_NAME_LENGTH];
	unsigned char map_status_changed;
	unsigned char pad63;
	int32_t map_load_status;
	int32_t map_load_percent;
	unsigned char network_quality_changed;
	unsigned char pad6d[3];
	uint32_t downstream_bandwidth;
	uint32_t estimated_bandwidth;
	int32_t address_translation_mode;
	int32_t member_latency[4];
	unsigned char hopper_map_status_changed;
	unsigned char pad8d[3];
	int32_t hopper_map_status[NETWORK_HALO2_HOPPER_COUNT];
	unsigned char online_round_status_changed;
	unsigned char padd1[3];
	int32_t online_round_status;
};

/* K s_membership_member_change, s_membership_player_change, s_membership_update */
struct network_halo2_member_change
{
	int16_t previous_member_index; /* NONE: an addition */
	int16_t new_member_index; /* NONE: a removal */
	uint32_t machine_identity[9];
	unsigned char has_property_update;
	unsigned char has_valid_properties;
	unsigned char pad2a[2];
	struct network_halo2_member_properties_update properties;
};

struct network_halo2_player_change
{
	int16_t player_index;
	int16_t kind;
	uint32_t user_identity[3];
	int16_t member_index;
	int16_t local_user_index;
	unsigned char has_property_update;
	unsigned char pad15[3];
	int32_t controller_index;
	struct network_halo2_player_properties requested_properties;
	struct network_halo2_player_properties assigned_properties;
	int32_t voice_flags;
};

struct network_halo2_membership_update
{
	struct network_halo2_session_id session_id;
	int32_t update_version;
	int32_t base_version; /* NONE: the whole roster */
	int16_t member_change_count;
	int16_t player_change_count;
	struct network_halo2_member_change member_changes[NETWORK_HALO2_MEMBERSHIP_UPDATE_MAXIMUM_CHANGES];
	struct network_halo2_player_change player_changes[NETWORK_HALO2_MEMBERSHIP_UPDATE_MAXIMUM_CHANGES];
	unsigned char has_leader;
	unsigned char pad4895[3];
	int32_t leader_index;
};

/* K s_message_peer_properties (the peer-properties message as its codec reads it) */
struct network_halo2_peer_properties
{
	struct network_halo2_session_id session_id;
	uint16_t machine_name[NETWORK_HALO2_MACHINE_NAME_LENGTH];
	uint16_t session_name[NETWORK_HALO2_SESSION_NAME_LENGTH];
	int32_t map_load_status;
	int32_t map_load_percent;
	uint32_t downstream_bandwidth;
	uint32_t estimated_bandwidth;
	int32_t address_translation_mode;
	int32_t reachable_member_mask;
	int32_t minimum_latency;
	int32_t average_latency;
	int32_t maximum_latency;
	int32_t hopper_map_status[NETWORK_HALO2_HOPPER_COUNT];
	int32_t online_round_status;
};

/* K s_network_message_peer_identity (delegate-leader, boot-machine) */
struct network_halo2_peer_identity
{
	struct network_halo2_session_id session_id;
	struct network_halo2_member_identity identity;
};

/* K s_network_message_player_add, _player_refuse, _player_remove, _player_properties */
struct network_halo2_player_add
{
	struct network_halo2_session_id session_id;
	int32_t slot;
	uint32_t identity[3];
	int32_t controller_index;
	struct network_halo2_player_properties properties;
	int32_t voice_flags;
};

struct network_halo2_player_refuse
{
	struct network_halo2_session_id session_id;
	int32_t slot;
	uint32_t identity[3];
};

struct network_halo2_player_remove
{
	struct network_halo2_session_id session_id;
	int32_t slot;
};

struct network_halo2_player_properties_message
{
	struct network_halo2_session_id session_id;
	int32_t slot;
	int32_t controller_index;
	struct network_halo2_player_properties properties;
	int32_t voice_flags;
};

/* K s_simulation_view_establishment, s_player_acknowledge_message, s_test_message */
struct network_halo2_view_establishment
{
	int32_t state;
	int32_t id;
};

struct network_halo2_player_acknowledge
{
	uint32_t player_mask;
	uint32_t in_game_mask;
	uint32_t keys[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION][3];
};

struct network_halo2_test
{
	unsigned char test_bit;
	unsigned char pad01[3];
	int32_t test_number;
};

/* ---------- the table */

typedef void (*network_halo2_message_encode)(struct bitstream_halo2 *stream, int32_t size, void const *message);
typedef int (*network_halo2_message_decode)(struct bitstream_halo2 *stream, int32_t size, void *message);

/* K s_message_type */
struct network_halo2_message_type
{
	unsigned char initialized;
	char const *name;
	int32_t flags;
	int32_t minimum_size;
	int32_t maximum_size; /* the Xbox's sizeof of the decoded record */
	network_halo2_message_encode encode;
	network_halo2_message_decode decode;
};

/* K c_network_message_type_table */
struct network_halo2_message_table
{
	struct network_halo2_message_type types[NETWORK_HALO2_MESSAGE_TYPE_COUNT];
};

/* the clocks the time message reads: the machine's milliseconds (K
GetTickCount) and the session's (K network_session_time_since_start) */
struct network_halo2_message_clocks
{
	uint32_t (*local_milliseconds)(void);
	int32_t (*session_milliseconds)(struct network_halo2_session_id const *session_id);
};

/* ---------- prototypes */

/* every ported family registered (K network_message_types_register_*); a
type whose codec hasn't come over stays unregistered, so a header naming it
is refused */
void network_messages_halo2_register(struct network_halo2_message_table *table);
void network_messages_halo2_set_clocks(struct network_halo2_message_clocks const *clocks);

/* K network_message_write_header, network_message_read_header */
void network_messages_halo2_write_header(struct bitstream_halo2 *stream, int32_t type, int32_t size);
int network_messages_halo2_read_header(struct bitstream_halo2 *stream, int32_t *type,
	struct network_halo2_message_table const *table, int32_t *size);

/* the header and the body (what the gateway and the streams write for each
message): a fixed-size type's size is its record's; a variable one's (K
k_variable_size_message: the saved game's pieces) is the size given */
void network_messages_halo2_encode(struct network_halo2_message_table const *table, struct bitstream_halo2 *stream,
	int32_t type, void const *message);
void network_messages_halo2_encode_sized(struct network_halo2_message_table const *table, struct bitstream_halo2 *stream,
	int32_t type, int32_t size, void const *message);

/* K c_network_message_type_table::network_message_set_definition */
void network_messages_halo2_define(struct network_halo2_message_table *table, int32_t type, char const *name, int32_t flags,
	int32_t minimum_size, int32_t maximum_size, network_halo2_message_encode encode, network_halo2_message_decode decode);
/* the header and the body read into message (the largest record's bytes);
the type found; false for a bad header or a body its decoder refuses */
int network_messages_halo2_decode(struct network_halo2_message_table const *table, struct bitstream_halo2 *stream,
	int32_t *type, void *message, int32_t message_capacity);

/* K player_properties_encode / _decode, player_appearance_encode / _decode */
void network_messages_halo2_player_properties_encode(struct bitstream_halo2 *stream,
	struct network_halo2_player_properties const *properties);
int network_messages_halo2_player_properties_decode(struct bitstream_halo2 *stream,
	struct network_halo2_player_properties *properties);

/* the largest decoded record (K's gateway decodes into 64 KiB: a size
field's largest) */
enum { NETWORK_HALO2_MESSAGE_MAXIMUM_SIZE = 0xFFFF };

#endif
