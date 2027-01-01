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

/* the session's settings, its description and the match's results (K
network_session_messages.h, network_session_records.h,
network_session_description.h, game_variant_validation.h, globals.h) */
enum
{
	NETWORK_HALO2_CHARACTER_BITS = 8,
	NETWORK_HALO2_SESSION_KEY_BITS = 128,
	NETWORK_HALO2_SESSION_MODE_BITS = 5,
	NETWORK_HALO2_NETWORK_TYPE_BITS = 2,
	NETWORK_HALO2_PRIVACY_BITS = 2,
	NETWORK_HALO2_PARTY_PURPOSE_BITS = 2,
	NETWORK_HALO2_SIMULATION_KIND_BITS = 2,
	NETWORK_HALO2_LANGUAGE_BITS = 4,
	NETWORK_HALO2_ENGINE_TYPE_BITS = 4,
	NETWORK_HALO2_HOPPER_INDEX_BITS = 5,
	NETWORK_HALO2_LOBBY_STATUS_BITS = 5,
	NETWORK_HALO2_DIFFICULTY_BITS = 3,
	NETWORK_HALO2_COUNTDOWN_DELAY_BITS = 2,
	NETWORK_HALO2_COUNTDOWN_SECONDS_BITS = 12,
	NETWORK_HALO2_MATCHMAKING_PROGRESS_BITS = 3,
	NETWORK_HALO2_SEARCH_STEP_BITS = 4,
	NETWORK_HALO2_SEARCH_RESULT_COUNT_BITS = 6,
	NETWORK_HALO2_SEARCH_PLAYER_COUNT_BITS = 10,
	NETWORK_HALO2_PROGRESS_TIME_BITS = 10,

	NETWORK_HALO2_SCENARIO_PATH_LENGTH = 0x80,
	NETWORK_HALO2_REPLICATED_NAME_LENGTH = 32,
	NETWORK_HALO2_GAME_VARIANT_SIZE = 0x130,
	NETWORK_HALO2_VARIANT_NAME_CAPACITY = 0x20,
	NETWORK_HALO2_PARAMETERS_SNAPSHOT_SIZE = 0x14B0,
	NETWORK_HALO2_DESCRIPTION_MAXIMUM_TEAMS = 8,
	SESSION_VARIANT_TEAMS_FLAG = 0x1, /* K s_game_variant teams_enabled, the rule flags' first bit */

	NETWORK_HALO2_SESSION_MODE_COUNT = 19, /* K e_network_session_mode, 0 none */
	NETWORK_HALO2_PARTY_PURPOSE_COUNT = 3,
	NETWORK_HALO2_SESSION_KIND_COUNT = 3,
	NETWORK_HALO2_SESSION_TYPE_COUNT = 3,
	NETWORK_HALO2_PRIVACY_COUNT = 3,
	NETWORK_HALO2_SESSION_PROTOCOL = 4,
	NETWORK_HALO2_SIMULATION_KIND_COUNT = 3,
	NETWORK_HALO2_LANGUAGE_COUNT = 9,
	NETWORK_HALO2_MATCHMAKING_STATUS_COUNT = 20,
	NETWORK_HALO2_MATCHMAKING_PROGRESS_COUNT = 5,
	NETWORK_HALO2_SESSION_MANAGER_STATE_COUNT = 10,
	NETWORK_HALO2_GAME_DIFFICULTY_COUNT = 4,
	NETWORK_HALO2_DESCRIPTION_MAXIMUM_BUILD = 0xFFFE,

	/* K game_results_snapshot.h, globals.h */
	NETWORK_HALO2_RESULTS_SLOT_COUNT = 16,
	NETWORK_HALO2_RESULTS_STATISTIC_COUNT = 45,
	NETWORK_HALO2_RESULTS_MEDAL_COUNT = 32,
	NETWORK_HALO2_RESULTS_DAMAGE_CATEGORIES = 45,
	NETWORK_HALO2_RESULTS_CATEGORY_STATISTICS = 7,
	NETWORK_HALO2_RESULTS_PAIR_STATISTICS = 2,
	NETWORK_HALO2_RESULTS_COUNTER_VALUE_MASK = 0x7FFF,
	NETWORK_HALO2_RESULTS_COUNTER_HAS_NEW_VALUE = 0x8000,
};

/* K e_matchmaking_progress, e_countdown_delay, e_match_engine */
enum
{
	_network_halo2_matchmaking_progress_none = 0,
	_network_halo2_matchmaking_progress_searching,
	_network_halo2_matchmaking_progress_gathering,
	_network_halo2_matchmaking_progress_waiting_to_start,
	_network_halo2_matchmaking_progress_waiting_for_members,

	_network_halo2_countdown_delay_none = 0,
	_network_halo2_countdown_delay_by_player,
	_network_halo2_countdown_delay_by_machines,
	NETWORK_HALO2_COUNTDOWN_DELAY_COUNT,

	_network_halo2_match_engine_inactive = 0,
	_network_halo2_match_engine_capture_the_flag = 1,
	_network_halo2_match_engine_slayer = 2,
	_network_halo2_match_engine_oddball = 3,
	_network_halo2_match_engine_king_of_the_hill = 4,
	_network_halo2_match_engine_juggernaut = 7,
	_network_halo2_match_engine_territories = 8,
	_network_halo2_match_engine_assault = 9,
	_network_halo2_match_engine_invalid = 10,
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

/* K s_matchmaking_progress (matchmaking_progress.h) */
struct network_halo2_matchmaking_progress
{
	int32_t kind; /* K e_matchmaking_progress */
	int32_t search_step;
	int32_t maximum_search_step;
	int32_t valid_result_count;
	int32_t public_player_count;
	int32_t remaining_gather_time;
	int32_t remaining_start_time;
};

/* K s_session_summary (network_session_summary.h): the parties and players
of a match, without gaps */
struct network_halo2_session_summary
{
	int32_t party_count;
	struct network_halo2_session_id party_session_ids[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	struct network_halo2_xuid party_clan_ids[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION]; /* zeros: none */
	int32_t party_join_times[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t player_count;
	struct network_halo2_xuid player_users[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int32_t hopper_levels[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION]; /* or NONE */
	int32_t hopper_ratings[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION]; /* or NONE */
	int32_t party_indices[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
};

/* K s_session_join_destination (network_session_records.h): the session the
whole party joins next (XNKID, XNKEY, XNADDR as bytes) */
struct network_halo2_join_destination
{
	int32_t uses_local_addresses;
	unsigned char session_id[8];
	unsigned char session_key[16];
	unsigned char host_address[0x24];
	int32_t network_type; /* K e_network_session_type */
};

/* K s_game_variant (game_variant_validation.h): a multiplayer game's rules */
struct network_halo2_game_variant_flag_settings
{
	uint32_t flags;
	int32_t reset_time;
	int32_t carrier_speed;
	int32_t carrier_damage;
	int32_t marker_mode;
	int32_t objective_mode;
	int16_t bomb_arming_time;
	int16_t bomb_fuse_time;
};

struct network_halo2_game_variant_ball_settings
{
	uint32_t flags;
	int16_t ball_count;
	int16_t carrier_damage;
	int16_t carrier_speed;
	int16_t marker_mode;
};

struct network_halo2_game_variant_king_settings
{
	uint32_t flags;
	int16_t mode_parameter;
};

struct network_halo2_game_variant_territories_settings
{
	int16_t territory_count;
	int16_t neutralization_time;
	int16_t capture_time;
};

struct network_halo2_game_variant
{
	uint16_t flags;
	unsigned char unknown02;
	int8_t preset_text_index; /* NONE: no preset */
	uint16_t name[NETWORK_HALO2_VARIANT_NAME_CAPACITY];
	int32_t engine_type; /* K e_match_engine */
	uint32_t rule_flags;
	int32_t round_limit;
	int32_t score_limit;
	int32_t round_time_limit;
	int32_t menu_setting_0e;
	unsigned char unknown5c[0x74 - 0x5C];
	int32_t menu_setting_0f;
	int32_t living_player_limit;
	int32_t starting_lives;
	int32_t respawn_time;
	int32_t suicide_penalty_time;
	int32_t shield_mode;
	unsigned char unknown8c[0xA4 - 0x8C];
	int32_t team_scoring;
	int32_t team_respawn_mode;
	int32_t betrayal_penalty_time;
	int32_t reserved_zero;
	int32_t team_limit;
	unsigned char unknownb8[0xCC - 0xB8];
	int8_t vehicle_respawn_rate;
	int8_t first_vehicle_choice;
	int8_t second_vehicle_choice;
	int8_t third_vehicle_choice;
	int8_t fourth_vehicle_choice;
	int8_t fifth_vehicle_choice;
	int8_t sixth_vehicle_choice;
	int8_t seventh_vehicle_choice;
	int8_t map_pickup_palette;
	int8_t weapon_respawn_rate;
	int8_t primary_starting_weapon;
	int8_t secondary_starting_weapon;
	unsigned char unknownd8[0xF0 - 0xD8];
	union
	{
		uint32_t engine_flags;
		struct network_halo2_game_variant_flag_settings flag;
		struct network_halo2_game_variant_ball_settings ball;
		struct network_halo2_game_variant_king_settings king;
		struct network_halo2_game_variant_territories_settings territories;
		unsigned char engine_settings[NETWORK_HALO2_GAME_VARIANT_SIZE - 0xF0];
	} settings;
};

/* K s_game_roster_machines with the room after it (the local machine's
fields of s_game_options) */
struct network_halo2_game_roster_machines
{
	uint32_t machine_mask;
	struct network_halo2_machine_address machines[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	unsigned char local_machine_fields[8];
};

/* K s_message_parameters_update_player: one player of the host's game
roster, laid out like s_session_player */
struct network_halo2_parameters_update_player
{
	unsigned char is_present;
	unsigned char has_left;
	int16_t local_user_index;
	uint32_t controller_index;
	struct network_halo2_machine_address address;
	unsigned char user_identity[12]; /* K XUID, at 0xe (unaligned) */
	unsigned char player_properties_padding[2];
	struct network_halo2_player_properties player_properties;
	unsigned char loadouts[0xE4 - 0xAC]; /* (the codec skips them) */
};

/* K s_session_parameters_snapshot (session_parameters_update.h): the
session's settings that every machine keeps in full */
struct network_halo2_parameters_snapshot
{
	int32_t version; /* NONE: no update yet */
	int32_t mode_change_count;
	int32_t mode; /* K e_network_session_mode */
	int32_t mode_start_time;
	int32_t language;
	int32_t privacy;
	int32_t max_member_count;
	int32_t max_player_count;
	unsigned char has_listing_id;
	unsigned char listing_id[8];
	unsigned char leader_is_editing;
	unsigned char leader_is_editing_padding[2];
	int32_t party_purpose;
	unsigned char is_countdown_active;
	unsigned char countdown_active_padding[3];
	int32_t countdown_time;
	int32_t countdown_mode; /* K e_countdown_delay */
	int32_t countdown_time_at_delay;
	unsigned char delaying_player_id[12];
	unsigned char is_end_requested;
	unsigned char end_requested_padding[3];
	int32_t hopper_index;
	struct network_halo2_matchmaking_progress progress;
	unsigned char has_round_id;
	unsigned char round_id_padding[7];
	unsigned char round_id[8];
	int32_t lobby_status_code;
	unsigned char is_matchmaking_stop_requested;
	unsigned char has_roster_summary;
	unsigned char roster_summary_padding[2];
	struct network_halo2_session_summary roster_summary;
	int32_t campaign_id;
	int32_t map_id;
	char scenario_path[NETWORK_HALO2_SCENARIO_PATH_LENGTH];
	unsigned char untransmitted_after_scenario_path[0x10];
	int32_t game_id_low;
	int32_t game_id_high;
	int32_t initial_random_state;
	int32_t simulation_kind;
	struct network_halo2_game_variant multiplayer_rules;
	uint16_t replicated_name[NETWORK_HALO2_REPLICATED_NAME_LENGTH];
	unsigned char has_game_roster;
	unsigned char game_roster_padding[3];
	struct network_halo2_game_roster_machines game_machines;
	unsigned char game_players[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION][0xE4]; /* K s_session_player each */
	int16_t selected_difficulty; /* NONE for multiplayer */
	unsigned char untransmitted_after_difficulty[6];
	unsigned char has_join_destination;
	unsigned char join_destination_padding[3];
	struct network_halo2_join_destination join_destination;
	int32_t voice_relay_index;
	unsigned char untransmitted_after_voice_relay[4];
};

/* K s_message_parameters_update: a full update (base_version NONE) or the
groups that changed since base_version, each behind its flag */
struct network_halo2_parameters_update
{
	struct network_halo2_session_id session_id; /* K header */
	int32_t update_version;
	int32_t base_version;
	unsigned char has_mode_update;
	unsigned char requires_mode_acknowledgement;
	unsigned char mode_padding[2];
	int32_t mode;
	int32_t mode_change_count;
	unsigned char has_language;
	unsigned char language_padding[3];
	int32_t language;
	unsigned char has_privacy;
	unsigned char privacy_padding[3];
	int32_t privacy;
	unsigned char has_capacity_limits;
	unsigned char max_member_count_padding[3];
	int32_t max_member_count;
	int32_t max_player_count;
	unsigned char has_listing_update;
	unsigned char has_listing_id;
	unsigned char listing_id[8];
	unsigned char has_party_purpose;
	unsigned char party_purpose_padding;
	int32_t party_purpose;
	unsigned char has_end_request_update;
	unsigned char is_end_requested;
	unsigned char has_hopper_update;
	unsigned char hopper_index_padding;
	int32_t hopper_index;
	unsigned char has_stop_request_update;
	unsigned char is_matchmaking_stop_requested;
	unsigned char has_matchmaking_progress;
	unsigned char progress_padding;
	struct network_halo2_matchmaking_progress progress;
	unsigned char has_lobby_status_update;
	unsigned char lobby_status_code_padding[3];
	int32_t lobby_status_code;
	unsigned char has_round_update;
	unsigned char has_round_id;
	unsigned char round_id_padding[6];
	unsigned char round_id[8];
	unsigned char has_summary_update;
	unsigned char has_roster_summary;
	unsigned char roster_summary_padding[2];
	struct network_halo2_session_summary roster_summary;
	unsigned char has_map_update;
	unsigned char campaign_id_padding[3];
	int32_t campaign_id;
	int32_t map_id;
	char scenario_path[NETWORK_HALO2_SCENARIO_PATH_LENGTH];
	unsigned char has_game_id;
	unsigned char game_id_padding[7];
	unsigned char game_id[8];
	unsigned char has_initial_random_state;
	unsigned char initial_random_state_padding[3];
	int32_t initial_random_state;
	unsigned char has_simulation_kind;
	unsigned char simulation_kind_padding[3];
	int32_t simulation_kind;
	unsigned char has_multiplayer_rules;
	unsigned char multiplayer_rules_padding[3];
	struct network_halo2_game_variant multiplayer_rules;
	unsigned char has_name;
	unsigned char replicated_name_padding;
	uint16_t replicated_name[NETWORK_HALO2_REPLICATED_NAME_LENGTH];
	unsigned char has_roster_update;
	unsigned char has_game_roster;
	struct network_halo2_game_roster_machines game_machines;
	struct network_halo2_parameters_update_player game_players[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	unsigned char has_editing_status;
	unsigned char leader_is_editing;
	unsigned char has_difficulty_update;
	unsigned char selected_difficulty_padding;
	int16_t selected_difficulty;
	unsigned char has_countdown_update;
	unsigned char is_countdown_active;
	int32_t countdown_time;
	int32_t countdown_mode;
	int32_t countdown_time_at_delay; /* NONE but for a delay */
	unsigned char delaying_player_id[12];
	unsigned char has_destination_update;
	unsigned char has_join_destination;
	unsigned char join_destination_padding[2];
	struct network_halo2_join_destination join_destination;
	unsigned char has_voice_relay_update;
	unsigned char voice_relay_index_padding[3];
	int32_t voice_relay_index; /* NONE: no relay */
	unsigned char trailing_padding[4];
};

/* K s_network_message_parameters_request: the changes a peer asks of the
host, each behind its flag */
struct network_halo2_parameters_request
{
	struct network_halo2_session_id session_id;
	unsigned char change_mode;
	unsigned char padding_before_mode[3];
	int32_t mode;
	unsigned char change_language;
	unsigned char padding_before_language[3];
	int32_t language;
	unsigned char change_privacy;
	unsigned char padding_before_privacy[3];
	int32_t privacy;
	unsigned char change_party_purpose;
	unsigned char padding_before_party_purpose[3];
	int32_t party_purpose;
	unsigned char change_end_request;
	unsigned char game_end_requested;
	unsigned char change_hopper;
	unsigned char padding_before_hopper_index;
	int32_t hopper_index;
	unsigned char change_stop_request;
	unsigned char matchmaking_stop_requested;
	unsigned char change_lobby_status;
	unsigned char padding_before_lobby_status;
	int32_t lobby_status;
	unsigned char change_summary;
	unsigned char has_summary;
	unsigned char padding_before_summary[2];
	struct network_halo2_session_summary summary;
	unsigned char change_map;
	unsigned char padding_before_campaign_id[3];
	int32_t campaign_id;
	int32_t map_id;
	char scenario_path[NETWORK_HALO2_SCENARIO_PATH_LENGTH];
	unsigned char change_simulation_kind;
	unsigned char padding_before_simulation_kind[3];
	int32_t simulation_kind;
	unsigned char change_game_variant;
	unsigned char padding_before_multiplayer_rules[3];
	struct network_halo2_game_variant multiplayer_rules;
	unsigned char change_name;
	unsigned char padding_before_name;
	uint16_t name[NETWORK_HALO2_REPLICATED_NAME_LENGTH];
	unsigned char change_editing_status;
	unsigned char leader_is_editing;
	unsigned char change_difficulty;
	unsigned char padding_before_difficulty;
	int16_t difficulty;
	unsigned char change_destination;
	unsigned char has_destination;
	unsigned char padding_before_destination[2];
	struct network_halo2_join_destination destination;
};

/* K s_network_message_countdown_timer, _mode_acknowledge */
struct network_halo2_countdown_timer
{
	struct network_halo2_session_id session_id;
	unsigned char start;
	unsigned char padding_before_countdown[3];
	int32_t countdown;
	int32_t countdown_mode; /* K e_countdown_delay */
	uint32_t delaying_player_id[3];
};

struct network_halo2_mode_acknowledge
{
	struct network_halo2_session_id session_id;
	int32_t mode;
	int32_t mode_count;
};

/* K s_session_description (network_session_description.h): a session's
listing in the browser */
struct network_halo2_session_description
{
	int16_t version;
	int16_t unlisted;
	int32_t protocol;
	int32_t build; /* or NONE */
	int32_t compatible_build; /* or NONE */
	int16_t network_type;
	int16_t session_kind;
	int16_t privacy;
	unsigned char padding_before_name[2];
	uint16_t name[NETWORK_HALO2_PLAYER_NAME_LENGTH];
	unsigned char session_id[8];
	unsigned char key[16];
	unsigned char host_address[0x24];
	int16_t public_open;
	int16_t private_open;
	int16_t public_used;
	int16_t private_used;
	int16_t party_purpose;
	int16_t state; /* K e_session_manager_state */
	int32_t engine_type;
	int32_t campaign_id;
	int32_t difficulty;
	int32_t map_id;
	unsigned char teams;
	unsigned char padding_before_clock_kind[3];
	int32_t clock_kind;
	int32_t clock_seconds;
	int16_t player_count;
	uint16_t player_id_list[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION][6]; /* K s_session_player_identifier */
	uint16_t player_names[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION][NETWORK_HALO2_PLAYER_NAME_LENGTH];
	unsigned char padding_before_player_scores[2];
	int32_t player_scores[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	int16_t player_teams[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION]; /* NONE: no team */
	struct network_halo2_player_appearance player_appearances[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION];
	uint32_t team_mask;
	int32_t team_scores[NETWORK_HALO2_DESCRIPTION_MAXIMUM_TEAMS];
	unsigned char optional_data_present;
	unsigned char optional_data[12];
};

/* K s_network_message_search_reply (broadcast-reply) */
struct network_halo2_search_reply
{
	uint16_t version;
	unsigned char pad02[2];
	struct network_halo2_session_id search_id; /* the search's id */
	struct network_halo2_session_description description;
};

/* K s_session_description_payload (network_session_codecs.h): a match's
description in the reply to a matchmaking probe */
struct network_halo2_matchmaking_description
{
	int16_t version;
	int16_t uses_local_transport;
	int32_t protocol;
	int32_t build;
	int32_t compatible_build;
	int32_t language;
	unsigned char session_id[8];
	unsigned char session_key[16];
	unsigned char host_address[0x24];
	int32_t host_downstream_bandwidth;
	int32_t host_upstream_bandwidth;
	int32_t public_player_count;
	int32_t private_player_count;
	int32_t open_public_slot_count;
	int32_t available_slot_count;
	uint32_t party_size_mask;
	uint32_t team_size_mask;
	int32_t hopper_index;
	int32_t elapsed_time;
	int32_t average_level;
	int32_t maximum_level;
	int32_t minimum_level;
	int32_t adjusted_minimum_level;
	int32_t group_count;
	uint32_t identities[NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION][3];
};

/* K s_game_results_update (game_results_snapshot.h) and its parts; a
counter is K's 15-bit value and its has_new_value bit on top
(NETWORK_HALO2_RESULTS_COUNTER_*) */
struct network_halo2_game_results_player_update
{
	unsigned char changed;
	unsigned char full;
	unsigned char unknown02[2];
	unsigned char view[0xA4]; /* K s_game_results_player_view */
};
enum
{
	NETWORK_HALO2_RESULTS_VIEW_ACTIVE_OFFSET = 0x0,
	NETWORK_HALO2_RESULTS_VIEW_STANDING_OFFSET = 0xA0,
};

struct network_halo2_game_results_team_entry
{
	unsigned char active;
	unsigned char standing; /* 0xff: none */
	int16_t score;
	int16_t matchmaking_level;
	unsigned char unknown06[2];
	int32_t matchmaking_rating;
	unsigned char identity[12];
};

struct network_halo2_game_results_team_update
{
	unsigned char changed;
	unsigned char full;
	unsigned char unknown02[2];
	struct network_halo2_game_results_team_entry team;
};

struct network_halo2_game_results_player_counters
{
	unsigned char has_statistic_changes;
	unsigned char unknown01;
	uint16_t statistics[NETWORK_HALO2_RESULTS_STATISTIC_COUNT];
	unsigned char has_medal_changes;
	unsigned char unknown5d;
	uint16_t medals[NETWORK_HALO2_RESULTS_MEDAL_COUNT];
	struct
	{
		unsigned char changed;
		unsigned char unknown01;
		uint16_t counters[NETWORK_HALO2_RESULTS_CATEGORY_STATISTICS];
	} damage_categories[NETWORK_HALO2_RESULTS_DAMAGE_CATEGORIES];
};

struct network_halo2_game_results_pair_update
{
	unsigned char changed;
	unsigned char unknown01;
	uint16_t counters[NETWORK_HALO2_RESULTS_PAIR_STATISTICS];
};

struct network_halo2_game_results_team_counters
{
	unsigned char changed;
	unsigned char unknown01;
	uint16_t counters[NETWORK_HALO2_RESULTS_STATISTIC_COUNT];
};

struct network_halo2_game_results_machine_update
{
	unsigned char changed;
	unsigned char hardware_address[6];
	unsigned char used;
	unsigned char connected;
	unsigned char is_hosting;
	unsigned char was_initial_host;
	unsigned char extra_machine_flag;
};

struct network_halo2_game_results_update
{
	unsigned char has_start_time;
	unsigned char unknown01[3];
	uint32_t start_time;
	unsigned char is_final;
	unsigned char unknown09[3];
	uint32_t end_time;
	struct network_halo2_game_results_player_update players[NETWORK_HALO2_RESULTS_SLOT_COUNT];
	struct network_halo2_game_results_team_update teams[NETWORK_HALO2_RESULTS_SLOT_COUNT];
	struct network_halo2_game_results_player_counters player_counters[NETWORK_HALO2_RESULTS_SLOT_COUNT];
	struct network_halo2_game_results_pair_update pairs[NETWORK_HALO2_RESULTS_SLOT_COUNT][NETWORK_HALO2_RESULTS_SLOT_COUNT];
	struct network_halo2_game_results_team_counters team_counters[NETWORK_HALO2_RESULTS_SLOT_COUNT];
	struct network_halo2_game_results_machine_update machines[NETWORK_HALO2_RESULTS_SLOT_COUNT];
};

/* K s_network_message_game_results (game-results) */
struct network_halo2_game_results
{
	int32_t view_id;
	int32_t sequence;
	struct network_halo2_game_results_update update;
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

/* K player_appearance_encode / _decode */
void network_messages_halo2_player_appearance_encode(struct bitstream_halo2 *stream,
	struct network_halo2_player_appearance const *appearance);
int network_messages_halo2_player_appearance_decode(struct bitstream_halo2 *stream,
	struct network_halo2_player_appearance *appearance);

/* K game_variant_encode, game_variant_decode (the rules checked on a copy
by K game_variant_validate_or_reset), game_variant_is_valid */
void network_messages_halo2_game_variant_encode(struct bitstream_halo2 *stream,
	struct network_halo2_game_variant const *variant);
int network_messages_halo2_game_variant_decode(struct bitstream_halo2 *stream,
	struct network_halo2_game_variant *variant);
int network_messages_halo2_game_variant_is_valid(struct network_halo2_game_variant const *variant);

/* K session_summary_encode, session_summary_decode, session_summary_valid */
void network_messages_halo2_session_summary_encode(struct bitstream_halo2 *stream,
	struct network_halo2_session_summary const *summary);
int network_messages_halo2_session_summary_decode(struct bitstream_halo2 *stream,
	struct network_halo2_session_summary *summary);
int network_messages_halo2_session_summary_valid(struct network_halo2_session_summary const *summary);

/* K session_destination_encode, session_destination_decode (the caller
checks the stream) */
void network_messages_halo2_join_destination_encode(struct bitstream_halo2 *stream,
	struct network_halo2_join_destination const *destination);
int network_messages_halo2_join_destination_decode(struct bitstream_halo2 *stream,
	struct network_halo2_join_destination *destination);

/* K session_description_encode, session_description_decode,
session_description_valid */
void network_messages_halo2_session_description_encode(struct bitstream_halo2 *stream,
	struct network_halo2_session_description const *description);
int network_messages_halo2_session_description_decode(struct bitstream_halo2 *stream,
	struct network_halo2_session_description *description);
int network_messages_halo2_session_description_valid(struct network_halo2_session_description const *description);

/* K matchmaking_session_encode, matchmaking_session_decode,
matchmaking_session_is_valid (a matchmaking probe's reply) */
void network_messages_halo2_matchmaking_description_encode(struct bitstream_halo2 *stream,
	struct network_halo2_matchmaking_description const *description);
int network_messages_halo2_matchmaking_description_decode(struct bitstream_halo2 *stream,
	struct network_halo2_matchmaking_description *description);
int network_messages_halo2_matchmaking_description_is_valid(struct network_halo2_matchmaking_description const *description);

/* K game_results_update_encode, game_results_update_decode */
void network_messages_halo2_game_results_update_encode(struct bitstream_halo2 *stream,
	struct network_halo2_game_results_update const *update);
int network_messages_halo2_game_results_update_decode(struct bitstream_halo2 *stream,
	struct network_halo2_game_results_update *update);

/* K network_message_types_register_session_parameters (@retail 0xb2220)
and the broadcast reply, _game_results (@retail 0xb2cc0)
(network_messages_parameters_halo2.c) */
void network_messages_halo2_register_parameters(struct network_halo2_message_table *table);

/* the largest decoded record (K's gateway decodes into 64 KiB: a size
field's largest) */
enum { NETWORK_HALO2_MESSAGE_MAXIMUM_SIZE = 0xFFFF };

#endif
