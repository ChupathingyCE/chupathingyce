/*
NETWORK_MESSAGES_PARAMETERS_HALO2.C

Halo 2's session settings on the wire (network_messages_halo2.h): the
parameters family (the host's settings, a peer's requests, the countdown,
the mode's acknowledgement) with what it carries (the game variant, the
matchmaking summary, the party's destination), the session's description
in the broadcast reply, a match's description in a matchmaking probe's
reply, and the match's results (game-results). Each codec is Kirk's bit
for bit, its decoder's checks included (tools/test_halo2_net.py).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/network/network_messages_parameters.cpp,
K/src/network/network_session_codecs.cpp (game_variant_*,
matchmaking_session_*), K/src/game_rules/game_variant_validation.cpp,
K/src/network/network_session_membership.cpp (session_summary_*),
K/src/network/network_session_description.cpp,
K/src/network/network_messages_connection.cpp (the broadcast reply),
K/src/base/utf8_string.cpp and unicode_strings.cpp (the names' UTF-8),
K/src/game_rules/game_results_record_and_updates.cpp,
K/src/network/simulation_message_codecs.cpp and network_startup_steps.cpp
(game-results).

Ours, as the PC build of Kirk's code (GAME_BUILD) has it: a summary whose
count passes 16 and a description whose name field doesn't end in its 32
bytes are refused where they are read. Ours alone: a description's name or
player identifier read past the stream's end is zeros (the Xbox's buffers
keep what the stack held); an encoder never reads past its record's arrays
(a count past them writes only what they hold) and a name is read no
further than its array.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "network_messages_halo2.h"

#include <string.h>

#ifndef NONE
#define NONE -1
#endif

/* ---------- the Xbox's layouts (K's CHECK_SIZE and CHECK_OFFSET) */

#define CHECK_SIZE(type, size) _Static_assert(sizeof(struct type) == (size), #type)
#define CHECK_OFFSET(type, field, offset) _Static_assert(offsetof(struct type, field) == (offset), #type "." #field)

CHECK_SIZE(network_halo2_matchmaking_progress, 0x1C);
CHECK_SIZE(network_halo2_session_summary, 0x308);
CHECK_OFFSET(network_halo2_session_summary, player_count, 0x184);
CHECK_OFFSET(network_halo2_session_summary, hopper_levels, 0x248);
CHECK_OFFSET(network_halo2_session_summary, hopper_ratings, 0x288);
CHECK_OFFSET(network_halo2_session_summary, party_indices, 0x2C8);
CHECK_SIZE(network_halo2_join_destination, 0x44);
CHECK_SIZE(network_halo2_game_variant, NETWORK_HALO2_GAME_VARIANT_SIZE);
CHECK_OFFSET(network_halo2_game_variant, engine_type, 0x44);
CHECK_OFFSET(network_halo2_game_variant, rule_flags, 0x48);
CHECK_OFFSET(network_halo2_game_variant, menu_setting_0f, 0x74);
CHECK_OFFSET(network_halo2_game_variant, team_scoring, 0xA4);
CHECK_OFFSET(network_halo2_game_variant, vehicle_respawn_rate, 0xCC);
CHECK_OFFSET(network_halo2_game_variant, settings, 0xF0);
CHECK_OFFSET(network_halo2_game_variant, settings.ball.ball_count, 0xF4);
CHECK_OFFSET(network_halo2_game_variant, settings.king.mode_parameter, 0xF4);
CHECK_OFFSET(network_halo2_game_variant, settings.territories.capture_time, 0xF4);
CHECK_SIZE(network_halo2_game_roster_machines, 0x6C);
CHECK_SIZE(network_halo2_parameters_update_player, 0xE4);
CHECK_OFFSET(network_halo2_parameters_update_player, user_identity, 0xE);
CHECK_OFFSET(network_halo2_parameters_update_player, player_properties, 0x1C);
CHECK_SIZE(network_halo2_parameters_snapshot, NETWORK_HALO2_PARAMETERS_SNAPSHOT_SIZE);
CHECK_OFFSET(network_halo2_parameters_snapshot, mode_start_time, 0xC);
CHECK_OFFSET(network_halo2_parameters_snapshot, has_listing_id, 0x20);
CHECK_OFFSET(network_halo2_parameters_snapshot, listing_id, 0x21);
CHECK_OFFSET(network_halo2_parameters_snapshot, leader_is_editing, 0x29);
CHECK_OFFSET(network_halo2_parameters_snapshot, party_purpose, 0x2C);
CHECK_OFFSET(network_halo2_parameters_snapshot, is_countdown_active, 0x30);
CHECK_OFFSET(network_halo2_parameters_snapshot, countdown_time_at_delay, 0x3C);
CHECK_OFFSET(network_halo2_parameters_snapshot, delaying_player_id, 0x40);
CHECK_OFFSET(network_halo2_parameters_snapshot, is_end_requested, 0x4C);
CHECK_OFFSET(network_halo2_parameters_snapshot, hopper_index, 0x50);
CHECK_OFFSET(network_halo2_parameters_snapshot, progress, 0x54);
CHECK_OFFSET(network_halo2_parameters_snapshot, has_round_id, 0x70);
CHECK_OFFSET(network_halo2_parameters_snapshot, round_id, 0x78);
CHECK_OFFSET(network_halo2_parameters_snapshot, lobby_status_code, 0x80);
CHECK_OFFSET(network_halo2_parameters_snapshot, is_matchmaking_stop_requested, 0x84);
CHECK_OFFSET(network_halo2_parameters_snapshot, has_roster_summary, 0x85);
CHECK_OFFSET(network_halo2_parameters_snapshot, roster_summary, 0x88);
CHECK_OFFSET(network_halo2_parameters_snapshot, campaign_id, 0x390);
CHECK_OFFSET(network_halo2_parameters_snapshot, scenario_path, 0x398);
CHECK_OFFSET(network_halo2_parameters_snapshot, game_id_low, 0x428);
CHECK_OFFSET(network_halo2_parameters_snapshot, initial_random_state, 0x430);
CHECK_OFFSET(network_halo2_parameters_snapshot, simulation_kind, 0x434);
CHECK_OFFSET(network_halo2_parameters_snapshot, multiplayer_rules, 0x438);
CHECK_OFFSET(network_halo2_parameters_snapshot, replicated_name, 0x568);
CHECK_OFFSET(network_halo2_parameters_snapshot, has_game_roster, 0x5A8);
CHECK_OFFSET(network_halo2_parameters_snapshot, game_machines, 0x5AC);
CHECK_OFFSET(network_halo2_parameters_snapshot, game_players, 0x618);
CHECK_OFFSET(network_halo2_parameters_snapshot, selected_difficulty, 0x1458);
CHECK_OFFSET(network_halo2_parameters_snapshot, has_join_destination, 0x1460);
CHECK_OFFSET(network_halo2_parameters_snapshot, join_destination, 0x1464);
CHECK_OFFSET(network_halo2_parameters_snapshot, voice_relay_index, 0x14A8);
CHECK_SIZE(network_halo2_parameters_update, 0x14D8);
CHECK_OFFSET(network_halo2_parameters_update, has_mode_update, 0x10);
CHECK_OFFSET(network_halo2_parameters_update, mode, 0x14);
CHECK_OFFSET(network_halo2_parameters_update, mode_change_count, 0x18);
CHECK_OFFSET(network_halo2_parameters_update, language, 0x20);
CHECK_OFFSET(network_halo2_parameters_update, privacy, 0x28);
CHECK_OFFSET(network_halo2_parameters_update, max_member_count, 0x30);
CHECK_OFFSET(network_halo2_parameters_update, has_listing_update, 0x38);
CHECK_OFFSET(network_halo2_parameters_update, listing_id, 0x3A);
CHECK_OFFSET(network_halo2_parameters_update, has_party_purpose, 0x42);
CHECK_OFFSET(network_halo2_parameters_update, party_purpose, 0x44);
CHECK_OFFSET(network_halo2_parameters_update, has_end_request_update, 0x48);
CHECK_OFFSET(network_halo2_parameters_update, hopper_index, 0x4C);
CHECK_OFFSET(network_halo2_parameters_update, has_stop_request_update, 0x50);
CHECK_OFFSET(network_halo2_parameters_update, progress, 0x54);
CHECK_OFFSET(network_halo2_parameters_update, lobby_status_code, 0x74);
CHECK_OFFSET(network_halo2_parameters_update, has_round_update, 0x78);
CHECK_OFFSET(network_halo2_parameters_update, round_id, 0x80);
CHECK_OFFSET(network_halo2_parameters_update, has_summary_update, 0x88);
CHECK_OFFSET(network_halo2_parameters_update, roster_summary, 0x8C);
CHECK_OFFSET(network_halo2_parameters_update, has_map_update, 0x394);
CHECK_OFFSET(network_halo2_parameters_update, campaign_id, 0x398);
CHECK_OFFSET(network_halo2_parameters_update, scenario_path, 0x3A0);
CHECK_OFFSET(network_halo2_parameters_update, has_game_id, 0x420);
CHECK_OFFSET(network_halo2_parameters_update, game_id, 0x428);
CHECK_OFFSET(network_halo2_parameters_update, initial_random_state, 0x434);
CHECK_OFFSET(network_halo2_parameters_update, simulation_kind, 0x43C);
CHECK_OFFSET(network_halo2_parameters_update, multiplayer_rules, 0x444);
CHECK_OFFSET(network_halo2_parameters_update, has_name, 0x574);
CHECK_OFFSET(network_halo2_parameters_update, replicated_name, 0x576);
CHECK_OFFSET(network_halo2_parameters_update, has_roster_update, 0x5B6);
CHECK_OFFSET(network_halo2_parameters_update, game_machines, 0x5B8);
CHECK_OFFSET(network_halo2_parameters_update, game_players, 0x624);
CHECK_OFFSET(network_halo2_parameters_update, has_editing_status, 0x1464);
CHECK_OFFSET(network_halo2_parameters_update, selected_difficulty, 0x1468);
CHECK_OFFSET(network_halo2_parameters_update, has_countdown_update, 0x146A);
CHECK_OFFSET(network_halo2_parameters_update, countdown_time, 0x146C);
CHECK_OFFSET(network_halo2_parameters_update, delaying_player_id, 0x1478);
CHECK_OFFSET(network_halo2_parameters_update, has_destination_update, 0x1484);
CHECK_OFFSET(network_halo2_parameters_update, join_destination, 0x1488);
CHECK_OFFSET(network_halo2_parameters_update, has_voice_relay_update, 0x14CC);
CHECK_OFFSET(network_halo2_parameters_update, voice_relay_index, 0x14D0);
CHECK_SIZE(network_halo2_parameters_request, 0x59C);
CHECK_OFFSET(network_halo2_parameters_request, summary, 0x3C);
CHECK_OFFSET(network_halo2_parameters_request, scenario_path, 0x350);
CHECK_OFFSET(network_halo2_parameters_request, multiplayer_rules, 0x3DC);
CHECK_OFFSET(network_halo2_parameters_request, name, 0x50E);
CHECK_OFFSET(network_halo2_parameters_request, difficulty, 0x552);
CHECK_OFFSET(network_halo2_parameters_request, destination, 0x558);
CHECK_SIZE(network_halo2_countdown_timer, 0x20);
CHECK_SIZE(network_halo2_mode_acknowledge, 0x10);
CHECK_SIZE(network_halo2_session_description, 0x714);
CHECK_OFFSET(network_halo2_session_description, network_type, 0x10);
CHECK_OFFSET(network_halo2_session_description, name, 0x18);
CHECK_OFFSET(network_halo2_session_description, session_id, 0x58);
CHECK_OFFSET(network_halo2_session_description, host_address, 0x70);
CHECK_OFFSET(network_halo2_session_description, public_open, 0x94);
CHECK_OFFSET(network_halo2_session_description, engine_type, 0xA0);
CHECK_OFFSET(network_halo2_session_description, teams, 0xB0);
CHECK_OFFSET(network_halo2_session_description, clock_kind, 0xB4);
CHECK_OFFSET(network_halo2_session_description, player_count, 0xBC);
CHECK_OFFSET(network_halo2_session_description, player_id_list, 0xBE);
CHECK_OFFSET(network_halo2_session_description, player_names, 0x17E);
CHECK_OFFSET(network_halo2_session_description, player_scores, 0x580);
CHECK_OFFSET(network_halo2_session_description, player_teams, 0x5C0);
CHECK_OFFSET(network_halo2_session_description, player_appearances, 0x5E0);
CHECK_OFFSET(network_halo2_session_description, team_mask, 0x6E0);
CHECK_OFFSET(network_halo2_session_description, team_scores, 0x6E4);
CHECK_OFFSET(network_halo2_session_description, optional_data_present, 0x704);
CHECK_OFFSET(network_halo2_session_description, optional_data, 0x705);
CHECK_SIZE(network_halo2_search_reply, 0x720);
CHECK_SIZE(network_halo2_matchmaking_description, 0x14C);
CHECK_OFFSET(network_halo2_matchmaking_description, host_address, 0x2C);
CHECK_OFFSET(network_halo2_matchmaking_description, host_downstream_bandwidth, 0x50);
CHECK_OFFSET(network_halo2_matchmaking_description, hopper_index, 0x70);
CHECK_OFFSET(network_halo2_matchmaking_description, group_count, 0x88);
CHECK_OFFSET(network_halo2_matchmaking_description, identities, 0x8C);
CHECK_SIZE(network_halo2_game_results_player_update, 0xA8);
CHECK_SIZE(network_halo2_game_results_team_entry, 0x18);
CHECK_SIZE(network_halo2_game_results_player_counters, 0x36E);
CHECK_SIZE(network_halo2_game_results_machine_update, 0xC);
CHECK_OFFSET(network_halo2_game_results_update, players, 0x10);
CHECK_OFFSET(network_halo2_game_results_update, teams, 0xA90);
CHECK_OFFSET(network_halo2_game_results_update, player_counters, 0xC50);
CHECK_OFFSET(network_halo2_game_results_update, pairs, 0x4330);
CHECK_OFFSET(network_halo2_game_results_update, team_counters, 0x4930);
CHECK_OFFSET(network_halo2_game_results_update, machines, 0x4EF0);
CHECK_SIZE(network_halo2_game_results, 0x4FB8); /* K k_game_results_message_size */

/* ---------- constants */

enum
{
	LONG_BITS = NETWORK_HALO2_LONG_BITS,
	WORD_BITS = BITSTREAM_HALO2_WORD_BITS,
	SESSION_ID_BITS = NETWORK_HALO2_SESSION_ID_BITS,
	MACHINE_ADDRESS_BITS = NETWORK_HALO2_MACHINE_ADDRESS_BITS,
	USER_ID_BITS = NETWORK_HALO2_USER_ID_BITS,
	MEMBER_IDENTITY_BITS = NETWORK_HALO2_MEMBER_IDENTITY_BITS,
	SESSION_COUNT_BITS = NETWORK_HALO2_SESSION_COUNT_BITS,
	SESSION_MASK_BITS = NETWORK_HALO2_SESSION_MASK_BITS,
	SESSION_INDEX_BITS = NETWORK_HALO2_SESSION_INDEX_BITS,
	HOPPER_LEVEL_BITS = NETWORK_HALO2_HOPPER_LEVEL_BITS,
	HOPPER_RATING_BITS = NETWORK_HALO2_HOPPER_RATING_BITS,
	MAXIMUM_PLAYERS = NETWORK_HALO2_MAXIMUM_PLAYERS_PER_SESSION,
	HOPPER_COUNT = NETWORK_HALO2_HOPPER_COUNT,

	/* K network_session_membership.cpp: a level's and a rating's highest */
	SUMMARY_LEVEL_MAXIMUM = (1 << NETWORK_HALO2_HOPPER_LEVEL_BITS) - 1,
	SUMMARY_RATING_MAXIMUM = (1 << NETWORK_HALO2_HOPPER_RATING_BITS) - 1,

	/* K network_session_codecs.cpp: the game variant's and a match's bits */
	VARIANT_HEADER_FLAG_BITS = 1,
	VARIANT_TEXT_INDEX_BITS = 7,
	VARIANT_RULE_FLAG_BITS = 15,
	VARIANT_NUMBER_BITS = 16,
	VARIANT_FLAG_MODE_BITS = 8,
	VARIANT_SLAYER_FLAG_BITS = 3,
	VARIANT_BALL_FLAG_BITS = 3,
	VARIANT_KING_FLAG_BITS = 5,
	VARIANT_JUGGERNAUT_FLAG_BITS = 7,
	HIGHEST_ENCODED_SETTING_0E = 3,
	PAYLOAD_HOPPER_INDEX_BITS = NETWORK_HALO2_PAYLOAD_HOPPER_INDEX_BITS,
	PAYLOAD_GROUP_COUNT_BITS = 4,

	/* K game_variant_validation.h, globals.h: the rules' limits */
	VARIANT_NAME_LIMIT = NETWORK_HALO2_VARIANT_NAME_CAPACITY - 1,
	VARIANT_HEADER_FLAG_MASK = 1,
	VARIANT_RULE_MASK = 0x7FFF,
	VARIANT_TEAMS_FLAG = 1,
	VARIANT_FLAG_MODE_MASK = 0xFF,
	VARIANT_SLAYER_MASK = 7,
	VARIANT_BALL_MASK = 7,
	VARIANT_HILL_MASK = 0x1F,
	VARIANT_JUGGERNAUT_MASK = 0x7F,
	VARIANT_SETTING_0E_LIMIT = 2,
	VARIANT_SETTING_0F_LIMIT = 16,
	VARIANT_MAX_SECONDS = 0x7FFF,
	VARIANT_MAX_BOMB_SECONDS = 15,
	VARIANT_MAX_ROUND_LIMIT = 6,
	VARIANT_MAX_SCORE = 0x7FFF,
	VARIANT_MAX_LIVES = 0x7FFF,
	VARIANT_MAX_SHIELD_MODE = 2,
	VARIANT_MAX_TEAM_SCORING = 2,
	VARIANT_MAX_TEAM_RESPAWN_MODE = 2,
	VARIANT_MAX_RESPAWN_RATE = 3,
	VARIANT_MAX_VEHICLE_CHOICE_1_2 = 7,
	VARIANT_MAX_VEHICLE_CHOICE_3_5 = 4,
	VARIANT_MAX_VEHICLE_CHOICE_6_7 = 6,
	VARIANT_MAX_PICKUP_PALETTE = 19,
	VARIANT_MAX_STARTING_WEAPON = 20,
	VARIANT_MAX_SPEED = 2,
	VARIANT_MAX_CARRIER_DAMAGE = 1,
	VARIANT_MAX_MARKER_MODE = 3,
	VARIANT_MAX_OBJECTIVE_MODE = 2,
	VARIANT_MAX_BALLS = 3,
	VARIANT_MAX_TERRITORIES = 8,
	VARIANT_PLAYER_LIMIT = 16,
	VARIANT_TEAM_LIMIT = 8,

	/* K network_session_description.cpp */
	SESSION_KIND_BITS = 2,
	DESCRIPTION_VERSION_BITS = 8,
	DESCRIPTION_LOCAL_KEY_BITS = 2,
	DESCRIPTION_PROTOCOL_BITS = 3,
	DESCRIPTION_BUILD_BITS = 16,
	DESCRIPTION_PARTY_PURPOSE_BITS = 3,
	DESCRIPTION_PARTY_PURPOSE_LIMIT = 5,
	MANAGER_STATE_BITS = 4,
	CLOCK_KIND_BITS = 2,
	CLOCK_KIND_COUNT = 3,
	DESCRIPTION_TEAM_BITS = 5,
	DESCRIPTION_MAXIMUM_TEAMS = NETWORK_HALO2_DESCRIPTION_MAXIMUM_TEAMS,
	OPTIONAL_DATA_BITS = 12 * 8,
	DESCRIPTION_NAME_BYTES = 32,

	/* K game_results_record_and_updates.cpp */
	RESULT_TIME_BITS = 32,
	RESULT_STANDING_BITS = 5,
	RESULT_SCORE_BITS = 16,
	RESULT_SCORE_MASK = 0xFFFF,
	RESULT_SCORE_SIGN_BIT = 0x8000,
	RESULT_MACHINE_ADDRESS_BITS = 48,
	RESULTS_SLOTS = NETWORK_HALO2_RESULTS_SLOT_COUNT,
	RESULTS_STATISTICS = NETWORK_HALO2_RESULTS_STATISTIC_COUNT,
	RESULTS_MEDALS = NETWORK_HALO2_RESULTS_MEDAL_COUNT,
	RESULTS_DAMAGE_CATEGORIES = NETWORK_HALO2_RESULTS_DAMAGE_CATEGORIES,
	RESULTS_CATEGORY_STATISTICS = NETWORK_HALO2_RESULTS_CATEGORY_STATISTICS,
	RESULTS_PAIR_STATISTICS = NETWORK_HALO2_RESULTS_PAIR_STATISTICS,
	FIRST_DAMAGE_RANGE = RESULTS_STATISTICS,
	FIRST_PAIR_RANGE = FIRST_DAMAGE_RANGE + RESULTS_CATEGORY_STATISTICS,
	FIRST_MEDAL_RANGE = FIRST_PAIR_RANGE + RESULTS_PAIR_STATISTICS,
	RESULTS_RANGE_COUNT = FIRST_MEDAL_RANGE + RESULTS_MEDALS,
};

/* ---------- shorthand */

typedef struct bitstream_halo2 stream_t;

#define write_number bitstream_halo2_write_number
#define write_checked bitstream_halo2_write_number_checked
#define read_number bitstream_halo2_read_number
#define write_bit bitstream_halo2_write_bit
#define read_flag bitstream_halo2_read_flag
#define write_buffer bitstream_halo2_write_buffer
#define read_buffer bitstream_halo2_read_buffer
#define overflowed bitstream_halo2_has_failed

/* (K g_network_empty_identifier) */
static unsigned char const empty_identifier[12];

static int32_t least(int32_t count, int32_t limit)
{
	return count < limit ? count : limit;
}

static int32_t pin(int32_t value, int32_t lower, int32_t upper)
{
	return value < lower ? lower : (value > upper ? upper : value);
}

/* K read_byte_string (bitstream.h): up to count bytes with the zero; none
in count bytes cuts the string and fails the stream */
static void read_byte_string(stream_t *stream, char *buffer, int32_t count)
{
	int32_t i;

	for (i = 0; i < count; i++)
	{
		buffer[i] = (char)read_number(stream, NETWORK_HALO2_CHARACTER_BITS);
		if (!buffer[i])
			break;
	}
	if (i >= count)
	{
		buffer[count - 1] = 0;
		stream->error = 1;
	}
}

/* the scenario's path as the parameters' encoders write it: each byte up to
and with the zero */
static void write_byte_string(stream_t *stream, char const *string, int32_t count)
{
	int32_t i;

	for (i = 0; i < count; i++)
	{
		unsigned char character = (unsigned char)string[i];

		write_number(stream, character, NETWORK_HALO2_CHARACTER_BITS);
		if (!character)
			break;
	}
}

/* ---------- the game variant (K network_session_codecs.cpp, game_variant_validation.cpp) */

/* K STREAM_WRITE_RANGE, STREAM_READ_RANGE: the fewest bits that hold maximum */
static int32_t range_bits(int32_t maximum)
{
	int32_t bits = 0;

	do
	{
		bits++;
	} while (((1 << bits) - 1) < maximum);
	return bits;
}

#define WRITE_RANGE(value, maximum) write_checked(stream, (uint32_t)(int32_t)(value), range_bits(maximum))
#define READ_RANGE(maximum) read_number(stream, range_bits(maximum))

/* K game_variant_encode (@retail 0x7cc50): the shared rules, then the game
type's; an inactive variant sends its type alone */
void network_messages_halo2_game_variant_encode(
	stream_t *stream,
	struct network_halo2_game_variant const *variant)
{
	int32_t i;

	write_checked(stream, (uint32_t)variant->engine_type, NETWORK_HALO2_ENGINE_TYPE_BITS);
	if (variant->engine_type == _network_halo2_match_engine_inactive)
		return;
	write_checked(stream, variant->flags, VARIANT_HEADER_FLAG_BITS);
	for (i = 0; i < NETWORK_HALO2_VARIANT_NAME_CAPACITY; i++)
	{
		write_number(stream, variant->name[i], WORD_BITS);
		if (!variant->name[i])
			break;
	}
	write_checked(stream, (uint32_t)(variant->preset_text_index + 1), VARIANT_TEXT_INDEX_BITS);

	write_checked(stream, variant->rule_flags, VARIANT_RULE_FLAG_BITS);
	WRITE_RANGE(variant->round_limit, VARIANT_MAX_ROUND_LIMIT);
	write_checked(stream, (uint32_t)variant->score_limit, VARIANT_NUMBER_BITS);
	write_checked(stream, (uint32_t)variant->round_time_limit, VARIANT_NUMBER_BITS);
	WRITE_RANGE(variant->menu_setting_0e, HIGHEST_ENCODED_SETTING_0E);
	WRITE_RANGE(variant->menu_setting_0f, VARIANT_SETTING_0F_LIMIT);
	WRITE_RANGE(variant->living_player_limit, VARIANT_PLAYER_LIMIT);
	write_checked(stream, (uint32_t)variant->starting_lives, VARIANT_NUMBER_BITS);
	write_checked(stream, (uint32_t)variant->respawn_time, VARIANT_NUMBER_BITS);
	write_checked(stream, (uint32_t)variant->suicide_penalty_time, VARIANT_NUMBER_BITS);
	WRITE_RANGE(variant->shield_mode, VARIANT_MAX_SHIELD_MODE);
	WRITE_RANGE(variant->team_scoring, VARIANT_MAX_TEAM_SCORING);
	WRITE_RANGE(variant->team_respawn_mode, VARIANT_MAX_TEAM_RESPAWN_MODE);
	write_checked(stream, (uint32_t)variant->betrayal_penalty_time, VARIANT_NUMBER_BITS);
	WRITE_RANGE(variant->team_limit, VARIANT_TEAM_LIMIT);

	WRITE_RANGE(variant->vehicle_respawn_rate, VARIANT_MAX_RESPAWN_RATE);
	WRITE_RANGE(variant->first_vehicle_choice, VARIANT_MAX_VEHICLE_CHOICE_1_2);
	WRITE_RANGE(variant->second_vehicle_choice, VARIANT_MAX_VEHICLE_CHOICE_1_2);
	WRITE_RANGE(variant->third_vehicle_choice, VARIANT_MAX_VEHICLE_CHOICE_3_5);
	WRITE_RANGE(variant->fourth_vehicle_choice, VARIANT_MAX_VEHICLE_CHOICE_3_5);
	WRITE_RANGE(variant->fifth_vehicle_choice, VARIANT_MAX_VEHICLE_CHOICE_3_5);
	WRITE_RANGE(variant->sixth_vehicle_choice, VARIANT_MAX_VEHICLE_CHOICE_6_7);
	WRITE_RANGE(variant->seventh_vehicle_choice, VARIANT_MAX_VEHICLE_CHOICE_6_7);

	WRITE_RANGE(variant->map_pickup_palette, VARIANT_MAX_PICKUP_PALETTE);
	WRITE_RANGE(variant->weapon_respawn_rate, VARIANT_MAX_RESPAWN_RATE);
	WRITE_RANGE(variant->primary_starting_weapon, VARIANT_MAX_STARTING_WEAPON);
	WRITE_RANGE(variant->secondary_starting_weapon, VARIANT_MAX_STARTING_WEAPON);

	switch (variant->engine_type)
	{
	case _network_halo2_match_engine_assault:
		/* (the bomb's times, then the settings shared with Capture the Flag) */
		write_checked(stream, (uint32_t)(int32_t)variant->settings.flag.bomb_arming_time, VARIANT_NUMBER_BITS);
		write_checked(stream, (uint32_t)(int32_t)variant->settings.flag.bomb_fuse_time, VARIANT_NUMBER_BITS);
		/* fall through */
	case _network_halo2_match_engine_capture_the_flag:
		write_checked(stream, variant->settings.flag.flags, VARIANT_FLAG_MODE_BITS);
		write_checked(stream, (uint32_t)variant->settings.flag.reset_time, VARIANT_NUMBER_BITS);
		WRITE_RANGE(variant->settings.flag.carrier_speed, VARIANT_MAX_SPEED);
		WRITE_RANGE(variant->settings.flag.carrier_damage, VARIANT_MAX_CARRIER_DAMAGE);
		WRITE_RANGE(variant->settings.flag.marker_mode, VARIANT_MAX_MARKER_MODE);
		WRITE_RANGE(variant->settings.flag.objective_mode, VARIANT_MAX_OBJECTIVE_MODE);
		break;
	case _network_halo2_match_engine_slayer:
		write_checked(stream, variant->settings.engine_flags, VARIANT_SLAYER_FLAG_BITS);
		break;
	case _network_halo2_match_engine_oddball:
		write_checked(stream, variant->settings.ball.flags, VARIANT_BALL_FLAG_BITS);
		WRITE_RANGE(variant->settings.ball.ball_count, VARIANT_MAX_BALLS);
		WRITE_RANGE(variant->settings.ball.carrier_damage, VARIANT_MAX_CARRIER_DAMAGE);
		WRITE_RANGE(variant->settings.ball.carrier_speed, VARIANT_MAX_SPEED);
		WRITE_RANGE(variant->settings.ball.marker_mode, VARIANT_MAX_MARKER_MODE);
		break;
	case _network_halo2_match_engine_king_of_the_hill:
		write_checked(stream, variant->settings.king.flags, VARIANT_KING_FLAG_BITS);
		write_checked(stream, (uint32_t)(int32_t)variant->settings.king.mode_parameter, VARIANT_NUMBER_BITS);
		break;
	case _network_halo2_match_engine_juggernaut:
		write_checked(stream, variant->settings.king.flags, VARIANT_JUGGERNAUT_FLAG_BITS);
		WRITE_RANGE(variant->settings.king.mode_parameter, VARIANT_MAX_SPEED);
		break;
	case _network_halo2_match_engine_territories:
		WRITE_RANGE(variant->settings.territories.territory_count, VARIANT_MAX_TERRITORIES);
		write_checked(stream, (uint32_t)(int32_t)variant->settings.territories.neutralization_time, VARIANT_NUMBER_BITS);
		write_checked(stream, (uint32_t)(int32_t)variant->settings.territories.capture_time, VARIANT_NUMBER_BITS);
		break;
	default:
		/* (K: unreachable, __assume(0)) */
		break;
	}
}

/* K game_variant_validate_or_reset (@retail 0x19d650) on a copy: true if
no setting needs correcting (the reset to Slayer's defaults touches only the
copy, so it isn't here) */
int network_messages_halo2_game_variant_is_valid(
	struct network_halo2_game_variant const *original)
{
	struct network_halo2_game_variant copy = *original;
	struct network_halo2_game_variant *variant = &copy;

	variant->flags &= VARIANT_HEADER_FLAG_MASK;
	variant->name[VARIANT_NAME_LIMIT] = 0;
	variant->rule_flags &= VARIANT_RULE_MASK;
	variant->round_limit = pin(variant->round_limit, 0, VARIANT_MAX_ROUND_LIMIT);
	variant->score_limit = pin(variant->score_limit, 0, VARIANT_MAX_SCORE);
	variant->round_time_limit = pin(variant->round_time_limit, 0, VARIANT_MAX_SECONDS);
	variant->menu_setting_0e = pin(variant->menu_setting_0e, 0, VARIANT_SETTING_0E_LIMIT);
	variant->menu_setting_0f = pin(variant->menu_setting_0f, 0, VARIANT_SETTING_0F_LIMIT);
	variant->living_player_limit = pin(variant->living_player_limit, 0, VARIANT_PLAYER_LIMIT);
	variant->starting_lives = pin(variant->starting_lives, 0, VARIANT_MAX_LIVES);
	variant->respawn_time = pin(variant->respawn_time, 0, VARIANT_MAX_SECONDS);
	variant->suicide_penalty_time = pin(variant->suicide_penalty_time, 0, VARIANT_MAX_SECONDS);
	variant->shield_mode = pin(variant->shield_mode, 0, VARIANT_MAX_SHIELD_MODE);
	variant->team_scoring = pin(variant->team_scoring, 0, VARIANT_MAX_TEAM_SCORING);
	variant->team_respawn_mode = pin(variant->team_respawn_mode, 0, VARIANT_MAX_TEAM_RESPAWN_MODE);
	variant->betrayal_penalty_time = pin(variant->betrayal_penalty_time, 0, VARIANT_MAX_SECONDS);
	variant->reserved_zero = 0;
	variant->team_limit = pin(variant->team_limit, 0, VARIANT_TEAM_LIMIT);

	variant->vehicle_respawn_rate = (int8_t)pin(variant->vehicle_respawn_rate, 0, VARIANT_MAX_RESPAWN_RATE);
	variant->first_vehicle_choice = (int8_t)pin(variant->first_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_1_2);
	variant->second_vehicle_choice = (int8_t)pin(variant->second_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_1_2);
	variant->third_vehicle_choice = (int8_t)pin(variant->third_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_3_5);
	variant->fourth_vehicle_choice = (int8_t)pin(variant->fourth_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_3_5);
	variant->fifth_vehicle_choice = (int8_t)pin(variant->fifth_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_3_5);
	variant->sixth_vehicle_choice = (int8_t)pin(variant->sixth_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_6_7);
	variant->seventh_vehicle_choice = (int8_t)pin(variant->seventh_vehicle_choice, 0, VARIANT_MAX_VEHICLE_CHOICE_6_7);
	variant->map_pickup_palette = (int8_t)pin(variant->map_pickup_palette, 0, VARIANT_MAX_PICKUP_PALETTE);
	variant->weapon_respawn_rate = (int8_t)pin(variant->weapon_respawn_rate, 0, VARIANT_MAX_RESPAWN_RATE);
	variant->primary_starting_weapon = (int8_t)pin(variant->primary_starting_weapon, 0, VARIANT_MAX_STARTING_WEAPON);
	variant->secondary_starting_weapon = (int8_t)pin(variant->secondary_starting_weapon, 0, VARIANT_MAX_STARTING_WEAPON);

	/* (the type's own settings only if its number was in range) */
	variant->engine_type = pin(variant->engine_type, _network_halo2_match_engine_capture_the_flag, _network_halo2_match_engine_assault);
	if (variant->engine_type == original->engine_type)
	{
		struct network_halo2_game_variant_flag_settings *flag = &variant->settings.flag;
		struct network_halo2_game_variant_ball_settings *ball = &variant->settings.ball;
		struct network_halo2_game_variant_king_settings *king = &variant->settings.king;
		struct network_halo2_game_variant_territories_settings *territories = &variant->settings.territories;

		switch (variant->engine_type)
		{
		case _network_halo2_match_engine_assault:
			flag->bomb_arming_time = (int16_t)pin(flag->bomb_arming_time, 0, VARIANT_MAX_BOMB_SECONDS);
			flag->bomb_fuse_time = (int16_t)pin(flag->bomb_fuse_time, 0, VARIANT_MAX_BOMB_SECONDS);
			/* fall through */
		case _network_halo2_match_engine_capture_the_flag:
			variant->rule_flags |= VARIANT_TEAMS_FLAG;
			flag->flags &= VARIANT_FLAG_MODE_MASK;
			flag->reset_time = pin(flag->reset_time, 0, VARIANT_MAX_SECONDS);
			flag->carrier_speed = pin(flag->carrier_speed, 0, VARIANT_MAX_SPEED);
			flag->carrier_damage = pin(flag->carrier_damage, 0, VARIANT_MAX_CARRIER_DAMAGE);
			flag->marker_mode = pin(flag->marker_mode, 0, VARIANT_MAX_MARKER_MODE);
			flag->objective_mode = pin(flag->objective_mode, 0, VARIANT_MAX_OBJECTIVE_MODE);
			break;
		case _network_halo2_match_engine_slayer:
			variant->settings.engine_flags &= VARIANT_SLAYER_MASK;
			break;
		case _network_halo2_match_engine_oddball:
			ball->flags &= VARIANT_BALL_MASK;
			ball->ball_count = (int16_t)pin(ball->ball_count, 0, VARIANT_MAX_BALLS);
			ball->carrier_damage = (int16_t)pin(ball->carrier_damage, 0, VARIANT_MAX_CARRIER_DAMAGE);
			ball->carrier_speed = (int16_t)pin(ball->carrier_speed, 0, VARIANT_MAX_SPEED);
			ball->marker_mode = (int16_t)pin(ball->marker_mode, 0, VARIANT_MAX_MARKER_MODE);
			break;
		case _network_halo2_match_engine_king_of_the_hill:
			king->flags &= VARIANT_HILL_MASK;
			king->mode_parameter = (int16_t)pin(king->mode_parameter, 0, VARIANT_MAX_SECONDS);
			break;
		case _network_halo2_match_engine_juggernaut:
			variant->rule_flags &= ~(uint32_t)VARIANT_TEAMS_FLAG;
			king->flags &= VARIANT_JUGGERNAUT_MASK;
			king->mode_parameter = (int16_t)pin(king->mode_parameter, 0, VARIANT_MAX_SPEED);
			break;
		case _network_halo2_match_engine_territories:
			territories->territory_count = (int16_t)pin(territories->territory_count, 1, VARIANT_MAX_TERRITORIES);
			territories->neutralization_time = (int16_t)pin(territories->neutralization_time, 1, VARIANT_MAX_SECONDS);
			territories->capture_time = (int16_t)pin(territories->capture_time, 1, VARIANT_MAX_SECONDS);
			break;
		default:
			/* (types 5 and 6) */
			variant->engine_type = _network_halo2_match_engine_invalid;
			break;
		}
	}
	return !memcmp(original, variant, sizeof(*variant));
}

/* K game_variant_decode (@retail 0x7d520): true for an inactive type (the
variant cleared) or a known one whose rules pass the check; the caller
checks the stream */
int network_messages_halo2_game_variant_decode(
	stream_t *stream,
	struct network_halo2_game_variant *variant)
{
	int result = 1;

	variant->engine_type = (int32_t)read_number(stream, NETWORK_HALO2_ENGINE_TYPE_BITS);
	if (variant->engine_type == _network_halo2_match_engine_inactive)
	{
		memset(variant, 0, sizeof(*variant));
		return result;
	}
	variant->flags = (uint16_t)read_number(stream, VARIANT_HEADER_FLAG_BITS);
	bitstream_halo2_read_word_string(stream, variant->name, NETWORK_HALO2_VARIANT_NAME_CAPACITY);
	variant->preset_text_index = (int8_t)(read_number(stream, VARIANT_TEXT_INDEX_BITS) - 1);

	variant->rule_flags = read_number(stream, VARIANT_RULE_FLAG_BITS);
	variant->round_limit = (int32_t)READ_RANGE(VARIANT_MAX_ROUND_LIMIT);
	variant->score_limit = (int32_t)read_number(stream, VARIANT_NUMBER_BITS);
	variant->round_time_limit = (int32_t)read_number(stream, VARIANT_NUMBER_BITS);
	variant->menu_setting_0e = (int32_t)READ_RANGE(HIGHEST_ENCODED_SETTING_0E);
	variant->menu_setting_0f = (int32_t)READ_RANGE(VARIANT_SETTING_0F_LIMIT);
	variant->living_player_limit = (int32_t)READ_RANGE(VARIANT_PLAYER_LIMIT);
	variant->starting_lives = (int32_t)read_number(stream, VARIANT_NUMBER_BITS);
	variant->respawn_time = (int32_t)read_number(stream, VARIANT_NUMBER_BITS);
	variant->suicide_penalty_time = (int32_t)read_number(stream, VARIANT_NUMBER_BITS);
	variant->shield_mode = (int32_t)READ_RANGE(VARIANT_MAX_SHIELD_MODE);
	variant->team_scoring = (int32_t)READ_RANGE(VARIANT_MAX_TEAM_SCORING);
	variant->team_respawn_mode = (int32_t)READ_RANGE(VARIANT_MAX_TEAM_RESPAWN_MODE);
	variant->betrayal_penalty_time = (int32_t)read_number(stream, VARIANT_NUMBER_BITS);
	variant->team_limit = (int32_t)READ_RANGE(VARIANT_TEAM_LIMIT);

	variant->vehicle_respawn_rate = (int8_t)READ_RANGE(VARIANT_MAX_RESPAWN_RATE);
	variant->first_vehicle_choice = (int8_t)READ_RANGE(VARIANT_MAX_VEHICLE_CHOICE_1_2);
	variant->second_vehicle_choice = (int8_t)READ_RANGE(VARIANT_MAX_VEHICLE_CHOICE_1_2);
	variant->third_vehicle_choice = (int8_t)READ_RANGE(VARIANT_MAX_VEHICLE_CHOICE_3_5);
	variant->fourth_vehicle_choice = (int8_t)READ_RANGE(VARIANT_MAX_VEHICLE_CHOICE_3_5);
	variant->fifth_vehicle_choice = (int8_t)READ_RANGE(VARIANT_MAX_VEHICLE_CHOICE_3_5);
	variant->sixth_vehicle_choice = (int8_t)READ_RANGE(VARIANT_MAX_VEHICLE_CHOICE_6_7);
	variant->seventh_vehicle_choice = (int8_t)READ_RANGE(VARIANT_MAX_VEHICLE_CHOICE_6_7);

	variant->map_pickup_palette = (int8_t)READ_RANGE(VARIANT_MAX_PICKUP_PALETTE);
	variant->weapon_respawn_rate = (int8_t)READ_RANGE(VARIANT_MAX_RESPAWN_RATE);
	variant->primary_starting_weapon = (int8_t)READ_RANGE(VARIANT_MAX_STARTING_WEAPON);
	variant->secondary_starting_weapon = (int8_t)READ_RANGE(VARIANT_MAX_STARTING_WEAPON);

	switch (variant->engine_type)
	{
	case _network_halo2_match_engine_assault:
		variant->settings.flag.bomb_arming_time = (int16_t)read_number(stream, VARIANT_NUMBER_BITS);
		variant->settings.flag.bomb_fuse_time = (int16_t)read_number(stream, VARIANT_NUMBER_BITS);
		/* fall through */
	case _network_halo2_match_engine_capture_the_flag:
		variant->settings.flag.flags = read_number(stream, VARIANT_FLAG_MODE_BITS);
		variant->settings.flag.reset_time = (int32_t)read_number(stream, VARIANT_NUMBER_BITS);
		variant->settings.flag.carrier_speed = (int32_t)READ_RANGE(VARIANT_MAX_SPEED);
		variant->settings.flag.carrier_damage = (int32_t)READ_RANGE(VARIANT_MAX_CARRIER_DAMAGE);
		variant->settings.flag.marker_mode = (int32_t)READ_RANGE(VARIANT_MAX_MARKER_MODE);
		variant->settings.flag.objective_mode = (int32_t)READ_RANGE(VARIANT_MAX_OBJECTIVE_MODE);
		break;
	case _network_halo2_match_engine_slayer:
		variant->settings.engine_flags = read_number(stream, VARIANT_SLAYER_FLAG_BITS);
		break;
	case _network_halo2_match_engine_oddball:
		variant->settings.ball.flags = read_number(stream, VARIANT_BALL_FLAG_BITS);
		variant->settings.ball.ball_count = (int16_t)READ_RANGE(VARIANT_MAX_BALLS);
		variant->settings.ball.carrier_damage = (int16_t)READ_RANGE(VARIANT_MAX_CARRIER_DAMAGE);
		variant->settings.ball.carrier_speed = (int16_t)READ_RANGE(VARIANT_MAX_SPEED);
		variant->settings.ball.marker_mode = (int16_t)READ_RANGE(VARIANT_MAX_MARKER_MODE);
		break;
	case _network_halo2_match_engine_king_of_the_hill:
		variant->settings.king.flags = read_number(stream, VARIANT_KING_FLAG_BITS);
		variant->settings.king.mode_parameter = (int16_t)read_number(stream, VARIANT_NUMBER_BITS);
		break;
	case _network_halo2_match_engine_juggernaut:
		variant->settings.king.flags = read_number(stream, VARIANT_JUGGERNAUT_FLAG_BITS);
		variant->settings.king.mode_parameter = (int16_t)READ_RANGE(VARIANT_MAX_SPEED);
		break;
	case _network_halo2_match_engine_territories:
		variant->settings.territories.territory_count = (int16_t)READ_RANGE(VARIANT_MAX_TERRITORIES);
		variant->settings.territories.neutralization_time = (int16_t)read_number(stream, VARIANT_NUMBER_BITS);
		variant->settings.territories.capture_time = (int16_t)read_number(stream, VARIANT_NUMBER_BITS);
		break;
	default:
		result = 0;
		break;
	}
	/* (checked on a copy, so the received rules stay as they came) */
	if (result)
		result = network_messages_halo2_game_variant_is_valid(variant);
	return result;
}

#undef WRITE_RANGE
#undef READ_RANGE

/* ---------- the matchmaking summary (K network_session_membership.cpp) */

/* K session_summary_valid (@retail 0x63340) */
int network_messages_halo2_session_summary_valid(
	struct network_halo2_session_summary const *summary)
{
	int32_t party_count = summary->party_count, i;
	int valid = party_count >= 0 && party_count <= MAXIMUM_PLAYERS &&
		summary->player_count >= 0 && summary->player_count <= MAXIMUM_PLAYERS;

	for (i = 0; i < summary->player_count && valid; i++)
	{
		valid = summary->party_indices[i] >= 0 && summary->party_indices[i] < party_count &&
			(summary->hopper_levels[i] == NONE ||
				(summary->hopper_levels[i] >= 0 && summary->hopper_levels[i] <= SUMMARY_LEVEL_MAXIMUM)) &&
			(summary->hopper_ratings[i] == NONE ||
				(summary->hopper_ratings[i] >= 0 && summary->hopper_ratings[i] <= SUMMARY_RATING_MAXIMUM));
	}
	return valid;
}

/* K session_summary_encode (@retail 0x63690): the parties, then their
players; a clan id and a level or rating of NONE take one clear bit */
void network_messages_halo2_session_summary_encode(
	stream_t *stream,
	struct network_halo2_session_summary const *summary)
{
	int32_t i, count;

	write_checked(stream, (uint32_t)summary->party_count, SESSION_COUNT_BITS);
	count = least(summary->party_count, MAXIMUM_PLAYERS);
	for (i = 0; i < count; i++)
	{
		int has_clan = memcmp(&summary->party_clan_ids[i], empty_identifier, sizeof(summary->party_clan_ids[i])) != 0;

		write_buffer(stream, &summary->party_session_ids[i], SESSION_ID_BITS);
		write_bit(stream, has_clan);
		if (has_clan)
			write_buffer(stream, &summary->party_clan_ids[i], USER_ID_BITS);
		write_buffer(stream, &summary->party_join_times[i], LONG_BITS);
	}
	write_checked(stream, (uint32_t)summary->player_count, SESSION_COUNT_BITS);
	count = least(summary->player_count, MAXIMUM_PLAYERS);
	for (i = 0; i < count; i++)
	{
		write_buffer(stream, &summary->player_users[i], USER_ID_BITS);
		write_checked(stream, (uint32_t)summary->party_indices[i], SESSION_COUNT_BITS);
		write_bit(stream, summary->hopper_levels[i] != NONE);
		if (summary->hopper_levels[i] != NONE)
			write_checked(stream, (uint32_t)summary->hopper_levels[i], HOPPER_LEVEL_BITS);
		write_bit(stream, summary->hopper_ratings[i] != NONE);
		if (summary->hopper_ratings[i] != NONE)
			write_checked(stream, (uint32_t)summary->hopper_ratings[i], HOPPER_RATING_BITS);
	}
}

/* K session_summary_decode (@retail 0x63980): a missing clan id is zeros, a
missing level or rating NONE; a count past 16 is refused at once (the PC
form of K's PORT_RETURN_IF) */
int network_messages_halo2_session_summary_decode(
	stream_t *stream,
	struct network_halo2_session_summary *summary)
{
	int32_t i;

	summary->party_count = (int32_t)read_number(stream, SESSION_COUNT_BITS);
	if (summary->party_count > MAXIMUM_PLAYERS)
		return 0;
	for (i = 0; i < summary->party_count; i++)
	{
		read_buffer(stream, &summary->party_session_ids[i], SESSION_ID_BITS);
		if (read_flag(stream))
			read_buffer(stream, &summary->party_clan_ids[i], USER_ID_BITS);
		else
			memset(&summary->party_clan_ids[i], 0, sizeof(summary->party_clan_ids[i]));
		read_buffer(stream, &summary->party_join_times[i], LONG_BITS);
	}
	summary->player_count = (int32_t)read_number(stream, SESSION_COUNT_BITS);
	if (summary->player_count > MAXIMUM_PLAYERS)
		return 0;
	for (i = 0; i < summary->player_count; i++)
	{
		read_buffer(stream, &summary->player_users[i], USER_ID_BITS);
		summary->party_indices[i] = (int32_t)read_number(stream, SESSION_COUNT_BITS);
		summary->hopper_levels[i] = read_flag(stream) ? (int32_t)read_number(stream, HOPPER_LEVEL_BITS) : NONE;
		summary->hopper_ratings[i] = read_flag(stream) ? (int32_t)read_number(stream, HOPPER_RATING_BITS) : NONE;
	}
	return network_messages_halo2_session_summary_valid(summary);
}

/* ---------- the party's destination (K network_messages_parameters.cpp) */

/* K session_destination_encode (@retail 0xb2330) */
void network_messages_halo2_join_destination_encode(
	stream_t *stream,
	struct network_halo2_join_destination const *destination)
{
	write_checked(stream, (uint32_t)destination->uses_local_addresses, 1);
	write_buffer(stream, destination->session_id, SESSION_ID_BITS);
	write_buffer(stream, destination->session_key, NETWORK_HALO2_SESSION_KEY_BITS);
	write_buffer(stream, destination->host_address, MEMBER_IDENTITY_BITS);
	write_checked(stream, (uint32_t)destination->network_type, NETWORK_HALO2_NETWORK_TYPE_BITS);
}

/* K session_destination_decode (@retail 0xb23d0): the flag and the network
type in range; the message checks the stream */
int network_messages_halo2_join_destination_decode(
	stream_t *stream,
	struct network_halo2_join_destination *destination)
{
	destination->uses_local_addresses = (int32_t)read_number(stream, 1);
	read_buffer(stream, destination->session_id, SESSION_ID_BITS);
	read_buffer(stream, destination->session_key, NETWORK_HALO2_SESSION_KEY_BITS);
	read_buffer(stream, destination->host_address, MEMBER_IDENTITY_BITS);
	destination->network_type = (int32_t)read_number(stream, NETWORK_HALO2_NETWORK_TYPE_BITS);
	return destination->uses_local_addresses >= 0 && destination->uses_local_addresses < 2 &&
		destination->network_type >= 0 && destination->network_type < NETWORK_HALO2_SESSION_TYPE_COUNT;
}

/* ---------- the session's settings (K network_messages_parameters.cpp) */

/* K message_parameters_update_encode (@retail 0xaf890): a full update (no
base version) or the groups that changed since one, each behind its bit;
the listing id, the summary, the round id, the roster and the destination
have a second bit for whether the value is there */
static void parameters_update_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_parameters_update const *message = data;
	int32_t i;

	(void)size;
	write_buffer(stream, &message->session_id, SESSION_ID_BITS);
	write_number(stream, (uint32_t)message->update_version, LONG_BITS);
	if (message->base_version == NONE)
	{
		write_bit(stream, 1);
	}
	else
	{
		write_bit(stream, 0);
		write_number(stream, (uint32_t)message->base_version, LONG_BITS);
	}

	write_bit(stream, message->has_mode_update);
	if (message->has_mode_update)
	{
		write_bit(stream, message->requires_mode_acknowledgement);
		write_number(stream, (uint32_t)message->mode_change_count, LONG_BITS);
		write_checked(stream, (uint32_t)message->mode, NETWORK_HALO2_SESSION_MODE_BITS);
	}
	write_bit(stream, message->has_language);
	if (message->has_language)
		write_checked(stream, (uint32_t)message->language, NETWORK_HALO2_LANGUAGE_BITS);
	write_bit(stream, message->has_privacy);
	if (message->has_privacy)
		write_checked(stream, (uint32_t)message->privacy, NETWORK_HALO2_PRIVACY_BITS);
	write_bit(stream, message->has_listing_update);
	if (message->has_listing_update)
	{
		write_bit(stream, message->has_listing_id);
		if (message->has_listing_id)
			write_buffer(stream, message->listing_id, SESSION_ID_BITS);
	}
	/* (the limits 1 to 16, less one) */
	write_bit(stream, message->has_capacity_limits);
	if (message->has_capacity_limits)
	{
		write_checked(stream, (uint32_t)(message->max_member_count - 1), SESSION_INDEX_BITS);
		write_checked(stream, (uint32_t)(message->max_player_count - 1), SESSION_INDEX_BITS);
	}

	/* what the party does, and how far matchmaking is (a hopper's index plus one) */
	write_bit(stream, message->has_party_purpose);
	if (message->has_party_purpose)
		write_checked(stream, (uint32_t)message->party_purpose, NETWORK_HALO2_PARTY_PURPOSE_BITS);
	write_bit(stream, message->has_end_request_update);
	if (message->has_end_request_update)
		write_bit(stream, message->is_end_requested);
	write_bit(stream, message->has_hopper_update);
	if (message->has_hopper_update)
		write_checked(stream, (uint32_t)(message->hopper_index + 1), NETWORK_HALO2_HOPPER_INDEX_BITS);
	write_bit(stream, message->has_stop_request_update);
	if (message->has_stop_request_update)
		write_bit(stream, message->is_matchmaking_stop_requested);
	write_bit(stream, message->has_matchmaking_progress);
	if (message->has_matchmaking_progress)
	{
		struct network_halo2_matchmaking_progress const *progress = &message->progress;
		uint32_t kind = (uint32_t)progress->kind;

		write_checked(stream, kind, NETWORK_HALO2_MATCHMAKING_PROGRESS_BITS);
		if (kind == _network_halo2_matchmaking_progress_searching)
		{
			write_checked(stream, (uint32_t)progress->search_step, NETWORK_HALO2_SEARCH_STEP_BITS);
			write_checked(stream, (uint32_t)progress->maximum_search_step, NETWORK_HALO2_SEARCH_STEP_BITS);
			write_checked(stream, (uint32_t)progress->valid_result_count, NETWORK_HALO2_SEARCH_RESULT_COUNT_BITS);
			write_checked(stream, (uint32_t)progress->public_player_count, NETWORK_HALO2_SEARCH_PLAYER_COUNT_BITS);
		}
		if (kind == _network_halo2_matchmaking_progress_gathering)
			write_checked(stream, (uint32_t)progress->remaining_gather_time, NETWORK_HALO2_PROGRESS_TIME_BITS);
		if (kind == _network_halo2_matchmaking_progress_waiting_to_start)
			write_checked(stream, (uint32_t)progress->remaining_start_time, NETWORK_HALO2_PROGRESS_TIME_BITS);
	}
	write_bit(stream, message->has_lobby_status_update);
	if (message->has_lobby_status_update)
		write_checked(stream, (uint32_t)message->lobby_status_code, NETWORK_HALO2_LOBBY_STATUS_BITS);

	/* the summary comes before the round id in the stream */
	write_bit(stream, message->has_summary_update);
	if (message->has_summary_update)
	{
		write_bit(stream, message->has_roster_summary);
		if (message->has_roster_summary)
			network_messages_halo2_session_summary_encode(stream, &message->roster_summary);
	}
	write_bit(stream, message->has_round_update);
	if (message->has_round_update)
	{
		write_bit(stream, message->has_round_id);
		if (message->has_round_id)
			write_buffer(stream, message->round_id, SESSION_ID_BITS);
	}

	/* the game: its map, id, seed, kind of simulation, rules, name and roster */
	write_bit(stream, message->has_map_update);
	if (message->has_map_update)
	{
		write_number(stream, (uint32_t)message->campaign_id, LONG_BITS);
		write_number(stream, (uint32_t)message->map_id, LONG_BITS);
		write_byte_string(stream, message->scenario_path, NETWORK_HALO2_SCENARIO_PATH_LENGTH);
	}
	write_bit(stream, message->has_game_id);
	if (message->has_game_id)
		write_buffer(stream, message->game_id, SESSION_ID_BITS);
	write_bit(stream, message->has_initial_random_state);
	if (message->has_initial_random_state)
		write_number(stream, (uint32_t)message->initial_random_state, LONG_BITS);
	write_bit(stream, message->has_simulation_kind);
	if (message->has_simulation_kind)
		write_checked(stream, (uint32_t)message->simulation_kind, NETWORK_HALO2_SIMULATION_KIND_BITS);
	write_bit(stream, message->has_multiplayer_rules);
	if (message->has_multiplayer_rules)
		network_messages_halo2_game_variant_encode(stream, &message->multiplayer_rules);
	write_bit(stream, message->has_name);
	if (message->has_name)
		bitstream_halo2_write_word_string(stream, message->replicated_name, NETWORK_HALO2_REPLICATED_NAME_LENGTH);
	write_bit(stream, message->has_roster_update);
	if (message->has_roster_update)
	{
		write_bit(stream, message->has_game_roster);
		if (message->has_game_roster)
		{
			/* the machines the mask selects; a player who left keeps his identity and properties */
			write_checked(stream, message->game_machines.machine_mask, SESSION_MASK_BITS);
			for (i = 0; i < MAXIMUM_PLAYERS; i++)
			{
				if (message->game_machines.machine_mask & (1u << i))
					write_buffer(stream, &message->game_machines.machines[i], MACHINE_ADDRESS_BITS);
			}
			for (i = 0; i < MAXIMUM_PLAYERS; i++)
			{
				struct network_halo2_parameters_update_player const *entry = &message->game_players[i];

				write_bit(stream, entry->is_present);
				if (entry->is_present)
				{
					write_bit(stream, entry->has_left);
					if (!entry->has_left)
					{
						write_buffer(stream, &entry->address, MACHINE_ADDRESS_BITS);
						write_checked(stream, (uint32_t)(int32_t)entry->local_user_index, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
						write_checked(stream, entry->controller_index, NETWORK_HALO2_CONTROLLER_INDEX_BITS);
					}
					write_buffer(stream, &entry->user_identity, USER_ID_BITS);
					network_messages_halo2_player_properties_encode(stream, &entry->player_properties);
				}
			}
		}
	}

	/* the leader, the countdown (a player's delay names him), the destination, the voice relay */
	write_bit(stream, message->has_editing_status);
	if (message->has_editing_status)
		write_bit(stream, message->leader_is_editing);
	write_bit(stream, message->has_difficulty_update);
	if (message->has_difficulty_update)
		write_checked(stream, (uint32_t)(message->selected_difficulty + 1), NETWORK_HALO2_DIFFICULTY_BITS);
	write_bit(stream, message->has_countdown_update);
	if (message->has_countdown_update)
	{
		write_bit(stream, message->is_countdown_active);
		write_checked(stream, (uint32_t)message->countdown_time, NETWORK_HALO2_COUNTDOWN_SECONDS_BITS);
		write_checked(stream, (uint32_t)message->countdown_mode, NETWORK_HALO2_COUNTDOWN_DELAY_BITS);
		if (message->countdown_mode == _network_halo2_countdown_delay_by_player ||
			message->countdown_mode == _network_halo2_countdown_delay_by_machines)
			write_checked(stream, (uint32_t)message->countdown_time_at_delay, NETWORK_HALO2_COUNTDOWN_SECONDS_BITS);
		if (message->countdown_mode == _network_halo2_countdown_delay_by_player)
			write_buffer(stream, message->delaying_player_id, USER_ID_BITS);
	}
	write_bit(stream, message->has_destination_update);
	if (message->has_destination_update)
	{
		write_bit(stream, message->has_join_destination);
		if (message->has_join_destination)
			network_messages_halo2_join_destination_encode(stream, &message->join_destination);
	}
	write_bit(stream, message->has_voice_relay_update);
	if (message->has_voice_relay_update)
		write_checked(stream, (uint32_t)(message->voice_relay_index + 1), SESSION_COUNT_BITS);
}

/* K message_parameters_update_decode (@retail 0xb0900): true if the stream
held it, the settings and the roster pass their checks and a base version
is older than the update (the merge checks it against the receiver's) */
static int parameters_update_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_parameters_update *message = data;
	int valid = 1;
	int32_t i, j;

	(void)size;
	read_buffer(stream, &message->session_id, SESSION_ID_BITS);
	message->update_version = (int32_t)read_number(stream, LONG_BITS);
	message->base_version = read_flag(stream) ? NONE : (int32_t)read_number(stream, LONG_BITS);

	message->has_mode_update = (unsigned char)read_flag(stream);
	if (message->has_mode_update)
	{
		message->requires_mode_acknowledgement = (unsigned char)read_flag(stream);
		message->mode_change_count = (int32_t)read_number(stream, LONG_BITS);
		message->mode = (int32_t)read_number(stream, NETWORK_HALO2_SESSION_MODE_BITS);
	}
	message->has_language = (unsigned char)read_flag(stream);
	if (message->has_language)
		message->language = (int32_t)read_number(stream, NETWORK_HALO2_LANGUAGE_BITS);
	message->has_privacy = (unsigned char)read_flag(stream);
	if (message->has_privacy)
		message->privacy = (int32_t)read_number(stream, NETWORK_HALO2_PRIVACY_BITS);
	message->has_listing_update = (unsigned char)read_flag(stream);
	if (message->has_listing_update)
	{
		message->has_listing_id = (unsigned char)read_flag(stream);
		if (message->has_listing_id)
			read_buffer(stream, message->listing_id, SESSION_ID_BITS);
	}
	message->has_capacity_limits = (unsigned char)read_flag(stream);
	if (message->has_capacity_limits)
	{
		message->max_member_count = (int32_t)read_number(stream, SESSION_INDEX_BITS) + 1;
		message->max_player_count = (int32_t)read_number(stream, SESSION_INDEX_BITS) + 1;
	}

	message->has_party_purpose = (unsigned char)read_flag(stream);
	if (message->has_party_purpose)
		message->party_purpose = (int32_t)read_number(stream, NETWORK_HALO2_PARTY_PURPOSE_BITS);
	message->has_end_request_update = (unsigned char)read_flag(stream);
	if (message->has_end_request_update)
		message->is_end_requested = (unsigned char)read_flag(stream);
	message->has_hopper_update = (unsigned char)read_flag(stream);
	if (message->has_hopper_update)
		message->hopper_index = (int32_t)read_number(stream, NETWORK_HALO2_HOPPER_INDEX_BITS) - 1;
	message->has_stop_request_update = (unsigned char)read_flag(stream);
	if (message->has_stop_request_update)
		message->is_matchmaking_stop_requested = (unsigned char)read_flag(stream);
	message->has_matchmaking_progress = (unsigned char)read_flag(stream);
	if (message->has_matchmaking_progress)
	{
		struct network_halo2_matchmaking_progress *progress = &message->progress;

		progress->kind = (int32_t)read_number(stream, NETWORK_HALO2_MATCHMAKING_PROGRESS_BITS);
		if (progress->kind == _network_halo2_matchmaking_progress_searching)
		{
			progress->search_step = (int32_t)read_number(stream, NETWORK_HALO2_SEARCH_STEP_BITS);
			progress->maximum_search_step = (int32_t)read_number(stream, NETWORK_HALO2_SEARCH_STEP_BITS);
			progress->valid_result_count = (int32_t)read_number(stream, NETWORK_HALO2_SEARCH_RESULT_COUNT_BITS);
			progress->public_player_count = (int32_t)read_number(stream, NETWORK_HALO2_SEARCH_PLAYER_COUNT_BITS);
		}
		else if (progress->kind == _network_halo2_matchmaking_progress_gathering)
			progress->remaining_gather_time = (int32_t)read_number(stream, NETWORK_HALO2_PROGRESS_TIME_BITS);
		else if (progress->kind == _network_halo2_matchmaking_progress_waiting_to_start)
			progress->remaining_start_time = (int32_t)read_number(stream, NETWORK_HALO2_PROGRESS_TIME_BITS);
	}
	message->has_lobby_status_update = (unsigned char)read_flag(stream);
	if (message->has_lobby_status_update)
		message->lobby_status_code = (int32_t)read_number(stream, NETWORK_HALO2_LOBBY_STATUS_BITS);
	message->has_summary_update = (unsigned char)read_flag(stream);
	if (message->has_summary_update)
	{
		message->has_roster_summary = (unsigned char)read_flag(stream);
		if (message->has_roster_summary)
			valid = network_messages_halo2_session_summary_decode(stream, &message->roster_summary);
	}
	message->has_round_update = (unsigned char)read_flag(stream);
	if (message->has_round_update)
	{
		message->has_round_id = (unsigned char)read_flag(stream);
		if (message->has_round_id)
			read_buffer(stream, message->round_id, SESSION_ID_BITS);
	}

	message->has_map_update = (unsigned char)read_flag(stream);
	if (message->has_map_update)
	{
		message->campaign_id = (int32_t)read_number(stream, LONG_BITS);
		message->map_id = (int32_t)read_number(stream, LONG_BITS);
		read_byte_string(stream, message->scenario_path, NETWORK_HALO2_SCENARIO_PATH_LENGTH);
	}
	message->has_game_id = (unsigned char)read_flag(stream);
	if (message->has_game_id)
		read_buffer(stream, message->game_id, SESSION_ID_BITS);
	message->has_initial_random_state = (unsigned char)read_flag(stream);
	if (message->has_initial_random_state)
		message->initial_random_state = (int32_t)read_number(stream, LONG_BITS);
	message->has_simulation_kind = (unsigned char)read_flag(stream);
	if (message->has_simulation_kind)
		message->simulation_kind = (int32_t)read_number(stream, NETWORK_HALO2_SIMULATION_KIND_BITS);
	message->has_multiplayer_rules = (unsigned char)read_flag(stream);
	/* (the rules aren't read once the update is refused) */
	if (message->has_multiplayer_rules)
		valid = valid && network_messages_halo2_game_variant_decode(stream, &message->multiplayer_rules);
	message->has_name = (unsigned char)read_flag(stream);
	if (message->has_name)
		bitstream_halo2_read_word_string(stream, message->replicated_name, NETWORK_HALO2_REPLICATED_NAME_LENGTH);
	message->has_roster_update = (unsigned char)read_flag(stream);
	if (message->has_roster_update)
	{
		message->has_game_roster = (unsigned char)read_flag(stream);
		if (message->has_game_roster)
		{
			struct network_halo2_game_roster_machines *machines = &message->game_machines;

			/* each machine listed once */
			machines->machine_mask = read_number(stream, SESSION_MASK_BITS);
			for (i = 0; i < MAXIMUM_PLAYERS; i++)
			{
				if (machines->machine_mask & (1u << i))
				{
					read_buffer(stream, &machines->machines[i], MACHINE_ADDRESS_BITS);
					for (j = 0; j < i; j++)
					{
						if ((machines->machine_mask & (1u << j)) &&
							!memcmp(&machines->machines[i], &machines->machines[j], sizeof(machines->machines[i])))
							valid = 0;
					}
				}
			}
			/* a player's identity stays unique after he leaves; a player in the game
			needs a listed machine and his own slot and controller on it */
			for (i = 0; i < MAXIMUM_PLAYERS; i++)
			{
				struct network_halo2_parameters_update_player *entry = &message->game_players[i];

				entry->is_present = (unsigned char)read_flag(stream);
				if (!entry->is_present)
					continue;
				entry->has_left = (unsigned char)read_flag(stream);
				if (entry->has_left)
				{
					entry->local_user_index = NONE;
					entry->controller_index = (uint32_t)NONE;
				}
				else
				{
					read_buffer(stream, &entry->address, MACHINE_ADDRESS_BITS);
					entry->local_user_index = (int16_t)(uint16_t)read_number(stream, NETWORK_HALO2_MACHINE_PLAYER_SLOT_BITS);
					entry->controller_index = read_number(stream, NETWORK_HALO2_CONTROLLER_INDEX_BITS);
				}
				read_buffer(stream, &entry->user_identity, USER_ID_BITS);
				{
					int entry_valid = network_messages_halo2_player_properties_decode(stream, &entry->player_properties);

					valid = valid && entry_valid;
				}
				if (valid)
				{
					if (!entry->has_left)
					{
						int32_t found = NONE;

						for (j = 0; j < MAXIMUM_PLAYERS; j++)
						{
							if ((machines->machine_mask & (1u << j)) &&
								!memcmp(&machines->machines[j], &entry->address, sizeof(entry->address)))
								found = j;
						}
						valid = found != NONE;
					}
					/* (one who left frees his controller, not his identity) */
					for (j = 0; j < i; j++)
					{
						struct network_halo2_parameters_update_player const *other = &message->game_players[j];

						if (!other->is_present)
							continue;
						valid = valid && memcmp(&entry->user_identity, &other->user_identity, sizeof(entry->user_identity)) != 0;
						if (!entry->has_left && !memcmp(&entry->address, &other->address, sizeof(entry->address)))
							valid = valid && entry->local_user_index != other->local_user_index &&
								entry->controller_index != other->controller_index;
					}
				}
			}
		}
	}

	message->has_editing_status = (unsigned char)read_flag(stream);
	if (message->has_editing_status)
		message->leader_is_editing = (unsigned char)read_flag(stream);
	message->has_difficulty_update = (unsigned char)read_flag(stream);
	if (message->has_difficulty_update)
	{
		message->selected_difficulty = (int16_t)(read_number(stream, NETWORK_HALO2_DIFFICULTY_BITS) - 1);
		valid = valid && (message->selected_difficulty == NONE ||
			(message->selected_difficulty >= 0 && message->selected_difficulty < NETWORK_HALO2_GAME_DIFFICULTY_COUNT));
	}
	message->has_countdown_update = (unsigned char)read_flag(stream);
	if (message->has_countdown_update)
	{
		message->is_countdown_active = (unsigned char)read_flag(stream);
		message->countdown_time = (int32_t)read_number(stream, NETWORK_HALO2_COUNTDOWN_SECONDS_BITS);
		message->countdown_mode = (int32_t)read_number(stream, NETWORK_HALO2_COUNTDOWN_DELAY_BITS);
		if (message->countdown_mode == _network_halo2_countdown_delay_by_player ||
			message->countdown_mode == _network_halo2_countdown_delay_by_machines)
			message->countdown_time_at_delay = (int32_t)read_number(stream, NETWORK_HALO2_COUNTDOWN_SECONDS_BITS);
		else
			message->countdown_time_at_delay = NONE;
		if (message->countdown_mode == _network_halo2_countdown_delay_by_player)
			read_buffer(stream, message->delaying_player_id, USER_ID_BITS);
	}
	message->has_destination_update = (unsigned char)read_flag(stream);
	if (message->has_destination_update)
	{
		message->has_join_destination = (unsigned char)read_flag(stream);
		if (message->has_join_destination)
		{
			int decoded = network_messages_halo2_join_destination_decode(stream, &message->join_destination);

			valid = valid && decoded;
		}
	}
	message->has_voice_relay_update = (unsigned char)read_flag(stream);
	if (message->has_voice_relay_update)
		message->voice_relay_index = (int32_t)read_number(stream, SESSION_COUNT_BITS) - 1;

	/* the version, then each setting's range */
	valid = valid && !overflowed(stream) &&
		(message->base_version == NONE || message->base_version < message->update_version);
	if (message->has_mode_update)
		valid = valid && message->mode > 0 && message->mode < NETWORK_HALO2_SESSION_MODE_COUNT && message->mode_change_count >= 0;
	if (message->has_language)
		valid = valid && message->language >= 0 && message->language < NETWORK_HALO2_LANGUAGE_COUNT;
	if (message->has_privacy)
		valid = valid && message->privacy >= 0 && message->privacy < NETWORK_HALO2_PRIVACY_COUNT;
	if (message->has_capacity_limits)
		valid = valid && message->max_member_count > 0 && message->max_member_count <= MAXIMUM_PLAYERS &&
			message->max_player_count > 0 && message->max_player_count <= MAXIMUM_PLAYERS;
	if (message->has_party_purpose)
		valid = valid && message->party_purpose >= 0 && message->party_purpose < NETWORK_HALO2_PARTY_PURPOSE_COUNT;
	if (message->has_hopper_update)
		valid = valid && (message->hopper_index == NONE || (message->hopper_index >= 0 && message->hopper_index < HOPPER_COUNT));
	if (message->has_matchmaking_progress)
	{
		struct network_halo2_matchmaking_progress const *progress = &message->progress;

		valid = valid && progress->kind >= 0 && progress->kind < NETWORK_HALO2_MATCHMAKING_PROGRESS_COUNT;
		if (progress->kind == _network_halo2_matchmaking_progress_searching)
			valid = valid &&
				progress->search_step >= 0 && progress->search_step <= (1 << NETWORK_HALO2_SEARCH_STEP_BITS) - 1 &&
				progress->maximum_search_step >= 0 && progress->maximum_search_step <= (1 << NETWORK_HALO2_SEARCH_STEP_BITS) - 1 &&
				progress->valid_result_count >= 0 && progress->valid_result_count <= (1 << NETWORK_HALO2_SEARCH_RESULT_COUNT_BITS) - 1 &&
				progress->public_player_count >= 0 && progress->public_player_count <= (1 << NETWORK_HALO2_SEARCH_PLAYER_COUNT_BITS) - 1;
	}
	if (message->has_lobby_status_update)
		valid = valid && message->lobby_status_code >= 0 && message->lobby_status_code < NETWORK_HALO2_MATCHMAKING_STATUS_COUNT;
	if (message->has_simulation_kind)
		valid = valid && message->simulation_kind >= 0 && message->simulation_kind < NETWORK_HALO2_SIMULATION_KIND_COUNT;
	if (message->has_countdown_update)
	{
		valid = valid && message->countdown_time >= 0 && message->countdown_mode >= 0 &&
			message->countdown_mode < NETWORK_HALO2_COUNTDOWN_DELAY_COUNT;
		if (message->countdown_mode == _network_halo2_countdown_delay_by_player ||
			message->countdown_mode == _network_halo2_countdown_delay_by_machines)
			valid = valid && message->countdown_time_at_delay >= 0;
		else
			valid = valid && message->countdown_time_at_delay == NONE;
	}
	if (message->has_voice_relay_update)
		valid = valid && (pin(message->voice_relay_index, 0, MAXIMUM_PLAYERS - 1) == message->voice_relay_index ||
			message->voice_relay_index == NONE);
	return valid;
}

/* K message_parameters_request_encode (@retail 0xb14a0): the changes a peer
asks of the host; the summary and the destination have a second bit, a
value or a clear */
static void parameters_request_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_parameters_request const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, SESSION_ID_BITS);
	write_bit(stream, message->change_mode);
	if (message->change_mode)
		write_checked(stream, (uint32_t)message->mode, NETWORK_HALO2_SESSION_MODE_BITS);
	write_bit(stream, message->change_language);
	if (message->change_language)
		write_checked(stream, (uint32_t)message->language, NETWORK_HALO2_LANGUAGE_BITS);
	write_bit(stream, message->change_privacy);
	if (message->change_privacy)
		write_checked(stream, (uint32_t)message->privacy, NETWORK_HALO2_PRIVACY_BITS);
	write_bit(stream, message->change_party_purpose);
	if (message->change_party_purpose)
		write_checked(stream, (uint32_t)message->party_purpose, NETWORK_HALO2_PARTY_PURPOSE_BITS);
	write_bit(stream, message->change_end_request);
	if (message->change_end_request)
		write_bit(stream, message->game_end_requested);
	write_bit(stream, message->change_hopper);
	if (message->change_hopper)
		write_checked(stream, (uint32_t)(message->hopper_index + 1), NETWORK_HALO2_HOPPER_INDEX_BITS);
	write_bit(stream, message->change_stop_request);
	if (message->change_stop_request)
		write_bit(stream, message->matchmaking_stop_requested);
	write_bit(stream, message->change_lobby_status);
	if (message->change_lobby_status)
		write_checked(stream, (uint32_t)message->lobby_status, NETWORK_HALO2_LOBBY_STATUS_BITS);

	write_bit(stream, message->change_summary);
	if (message->change_summary)
	{
		write_bit(stream, message->has_summary);
		if (message->has_summary)
			network_messages_halo2_session_summary_encode(stream, &message->summary);
	}
	write_bit(stream, message->change_map);
	if (message->change_map)
	{
		write_number(stream, (uint32_t)message->campaign_id, LONG_BITS);
		write_number(stream, (uint32_t)message->map_id, LONG_BITS);
		write_byte_string(stream, message->scenario_path, NETWORK_HALO2_SCENARIO_PATH_LENGTH);
	}
	write_bit(stream, message->change_simulation_kind);
	if (message->change_simulation_kind)
		write_checked(stream, (uint32_t)message->simulation_kind, NETWORK_HALO2_SIMULATION_KIND_BITS);
	write_bit(stream, message->change_game_variant);
	if (message->change_game_variant)
		network_messages_halo2_game_variant_encode(stream, &message->multiplayer_rules);
	write_bit(stream, message->change_name);
	if (message->change_name)
		bitstream_halo2_write_word_string(stream, message->name, NETWORK_HALO2_REPLICATED_NAME_LENGTH);

	write_bit(stream, message->change_editing_status);
	if (message->change_editing_status)
		write_bit(stream, message->leader_is_editing);
	write_bit(stream, message->change_difficulty);
	if (message->change_difficulty)
		write_checked(stream, (uint32_t)(message->difficulty + 1), NETWORK_HALO2_DIFFICULTY_BITS);
	write_bit(stream, message->change_destination);
	if (message->change_destination)
	{
		write_bit(stream, message->has_destination);
		if (message->has_destination)
			network_messages_halo2_join_destination_encode(stream, &message->destination);
	}
}

/* K message_parameters_request_decode (@retail 0xb1c80): true if the stream
held it and the requested settings (the summary, the rules and the
destination with theirs) pass their checks */
static int parameters_request_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_parameters_request *message = data;
	int valid = 1, result;

	(void)size;
	read_buffer(stream, &message->session_id, SESSION_ID_BITS);
	message->change_mode = (unsigned char)read_flag(stream);
	if (message->change_mode)
		message->mode = (int32_t)read_number(stream, NETWORK_HALO2_SESSION_MODE_BITS);
	message->change_language = (unsigned char)read_flag(stream);
	if (message->change_language)
		message->language = (int32_t)read_number(stream, NETWORK_HALO2_LANGUAGE_BITS);
	message->change_privacy = (unsigned char)read_flag(stream);
	if (message->change_privacy)
		message->privacy = (int32_t)read_number(stream, NETWORK_HALO2_PRIVACY_BITS);
	message->change_party_purpose = (unsigned char)read_flag(stream);
	if (message->change_party_purpose)
		message->party_purpose = (int32_t)read_number(stream, NETWORK_HALO2_PARTY_PURPOSE_BITS);
	message->change_end_request = (unsigned char)read_flag(stream);
	if (message->change_end_request)
		message->game_end_requested = (unsigned char)read_flag(stream);
	message->change_hopper = (unsigned char)read_flag(stream);
	if (message->change_hopper)
		message->hopper_index = (int32_t)read_number(stream, NETWORK_HALO2_HOPPER_INDEX_BITS) - 1;
	message->change_stop_request = (unsigned char)read_flag(stream);
	if (message->change_stop_request)
		message->matchmaking_stop_requested = (unsigned char)read_flag(stream);
	message->change_lobby_status = (unsigned char)read_flag(stream);
	if (message->change_lobby_status)
		message->lobby_status = (int32_t)read_number(stream, NETWORK_HALO2_LOBBY_STATUS_BITS);

	message->change_summary = (unsigned char)read_flag(stream);
	if (message->change_summary)
	{
		message->has_summary = (unsigned char)read_flag(stream);
		if (message->has_summary)
			valid = network_messages_halo2_session_summary_decode(stream, &message->summary) != 0;
	}
	message->change_map = (unsigned char)read_flag(stream);
	if (message->change_map)
	{
		message->campaign_id = (int32_t)read_number(stream, LONG_BITS);
		message->map_id = (int32_t)read_number(stream, LONG_BITS);
		read_byte_string(stream, message->scenario_path, NETWORK_HALO2_SCENARIO_PATH_LENGTH);
	}
	message->change_simulation_kind = (unsigned char)read_flag(stream);
	if (message->change_simulation_kind)
		message->simulation_kind = (int32_t)read_number(stream, NETWORK_HALO2_SIMULATION_KIND_BITS);
	message->change_game_variant = (unsigned char)read_flag(stream);
	/* (the rules aren't read once the request is refused) */
	if (message->change_game_variant)
		valid = valid && network_messages_halo2_game_variant_decode(stream, &message->multiplayer_rules);
	message->change_name = (unsigned char)read_flag(stream);
	if (message->change_name)
		bitstream_halo2_read_word_string(stream, message->name, NETWORK_HALO2_REPLICATED_NAME_LENGTH);

	message->change_editing_status = (unsigned char)read_flag(stream);
	if (message->change_editing_status)
		message->leader_is_editing = (unsigned char)read_flag(stream);
	message->change_difficulty = (unsigned char)read_flag(stream);
	if (message->change_difficulty)
	{
		message->difficulty = (int16_t)(read_number(stream, NETWORK_HALO2_DIFFICULTY_BITS) - 1);
		valid = valid && (message->difficulty == NONE ||
			(message->difficulty >= 0 && message->difficulty < NETWORK_HALO2_GAME_DIFFICULTY_COUNT));
	}
	message->change_destination = (unsigned char)read_flag(stream);
	if (message->change_destination)
	{
		message->has_destination = (unsigned char)read_flag(stream);
		if (message->has_destination)
		{
			int decoded = network_messages_halo2_join_destination_decode(stream, &message->destination);

			valid = valid && decoded;
		}
	}

	result = valid && !overflowed(stream);
	if (message->change_mode)
		result = result && message->mode > 0 && message->mode < NETWORK_HALO2_SESSION_MODE_COUNT;
	if (message->change_language)
		result = result && message->language >= 0 && message->language < NETWORK_HALO2_LANGUAGE_COUNT;
	if (message->change_privacy)
		result = result && message->privacy >= 0 && message->privacy < NETWORK_HALO2_PRIVACY_COUNT;
	if (message->change_party_purpose)
		result = result && message->party_purpose >= 0 && message->party_purpose < NETWORK_HALO2_PARTY_PURPOSE_COUNT;
	if (message->change_hopper)
		result = result && (message->hopper_index == NONE || (message->hopper_index >= 0 && message->hopper_index < HOPPER_COUNT));
	if (message->change_lobby_status)
		result = result && message->lobby_status >= 0 && message->lobby_status < NETWORK_HALO2_MATCHMAKING_STATUS_COUNT;
	if (message->change_simulation_kind)
		result = result && message->simulation_kind >= 0 && message->simulation_kind < NETWORK_HALO2_SIMULATION_KIND_COUNT;
	return result;
}

/* K message_countdown_timer_encode (@retail 0xb1fd0), _decode (@retail
0xb20c0): start or stop the countdown, or delay it (a player's delay names
him) */
static void countdown_timer_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_countdown_timer const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, SESSION_ID_BITS);
	write_bit(stream, message->start);
	write_checked(stream, (uint32_t)message->countdown, NETWORK_HALO2_COUNTDOWN_SECONDS_BITS);
	write_checked(stream, (uint32_t)message->countdown_mode, NETWORK_HALO2_COUNTDOWN_DELAY_BITS);
	if (message->countdown_mode == _network_halo2_countdown_delay_by_player)
		write_buffer(stream, message->delaying_player_id, USER_ID_BITS);
}

static int countdown_timer_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_countdown_timer *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, SESSION_ID_BITS);
	message->start = (unsigned char)read_flag(stream);
	message->countdown = (int32_t)read_number(stream, NETWORK_HALO2_COUNTDOWN_SECONDS_BITS);
	message->countdown_mode = (int32_t)read_number(stream, NETWORK_HALO2_COUNTDOWN_DELAY_BITS);
	if (message->countdown_mode == _network_halo2_countdown_delay_by_player)
		read_buffer(stream, message->delaying_player_id, USER_ID_BITS);
	return !overflowed(stream) && message->countdown >= 0 && message->countdown_mode >= 0 &&
		message->countdown_mode < NETWORK_HALO2_COUNTDOWN_DELAY_COUNT;
}

/* K message_mode_acknowledge_encode (@retail 0xb2140), _decode (@retail 0xb21b0) */
static void mode_acknowledge_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_mode_acknowledge const *message = data;

	(void)size;
	write_buffer(stream, &message->session_id, SESSION_ID_BITS);
	write_checked(stream, (uint32_t)message->mode, NETWORK_HALO2_SESSION_MODE_BITS);
	write_number(stream, (uint32_t)message->mode_count, LONG_BITS);
}

static int mode_acknowledge_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_mode_acknowledge *message = data;

	(void)size;
	read_buffer(stream, &message->session_id, SESSION_ID_BITS);
	message->mode = (int32_t)read_number(stream, NETWORK_HALO2_SESSION_MODE_BITS);
	message->mode_count = (int32_t)read_number(stream, LONG_BITS);
	return !overflowed(stream) && message->mode > 0 && message->mode < NETWORK_HALO2_SESSION_MODE_COUNT &&
		message->mode_count >= 0;
}

/* ---------- the names' UTF-8 (K utf8_string.cpp, unicode_strings.cpp) */

enum
{
	LAST_ASCII_CHARACTER = 0x7F,
	UTF8_HIGH_BIT = 0x80,
	UTF8_CONTINUATION_MASK = 0xC0,
	UTF8_CONTINUATION_PREFIX = 0x80,
	UTF8_CONTINUATION_BITS = 6,
	UTF8_TWO_BYTE_SHIFT = 6,
	UTF8_THREE_BYTE_SHIFT = 12,
	UTF8_FOUR_BYTE_SHIFT = 18,
	UTF8_PAYLOAD_MASK = 0x3F,
	UTF8_TWO_BYTE_MASK = 0xE0,
	UTF8_TWO_BYTE_PREFIX = 0xC0,
	UTF8_THREE_BYTE_MASK = 0xF0,
	UTF8_THREE_BYTE_PREFIX = 0xE0,
	UTF8_FOUR_BYTE_MASK = 0xF8,
	UTF8_FOUR_BYTE_PREFIX = 0xF0,
	UTF8_TWO_BYTE_MAXIMUM = 0x7FF,
	UTF8_THREE_BYTE_MAXIMUM = 0xFFFF,
	UTF8_FOUR_BYTE_MAXIMUM = 0x1FFFFF,
};

/* K utf8_encode_character (@retail 0x1405a0): the bytes that fit, and the
character's whole length */
static int32_t utf8_encode_character(uint32_t code_point, unsigned char *buffer, int32_t buffer_size)
{
	int32_t length, i;
	uint32_t first_byte = 0;

	if (code_point <= LAST_ASCII_CHARACTER)
	{
		first_byte = code_point;
		length = 1;
	}
	else if (code_point <= UTF8_TWO_BYTE_MAXIMUM)
	{
		first_byte = (code_point | ((uint32_t)UTF8_TWO_BYTE_PREFIX << UTF8_TWO_BYTE_SHIFT)) >> UTF8_TWO_BYTE_SHIFT;
		length = 2;
	}
	else if (code_point <= UTF8_THREE_BYTE_MAXIMUM)
	{
		first_byte = (code_point | ((uint32_t)UTF8_THREE_BYTE_PREFIX << UTF8_THREE_BYTE_SHIFT)) >> UTF8_THREE_BYTE_SHIFT;
		length = 3;
	}
	else if (code_point <= UTF8_FOUR_BYTE_MAXIMUM)
	{
		first_byte = (code_point | ((uint32_t)UTF8_FOUR_BYTE_PREFIX << UTF8_FOUR_BYTE_SHIFT)) >> UTF8_FOUR_BYTE_SHIFT;
		length = 4;
	}
	else
	{
		length = 0;
	}
	if (length > 0 && buffer_size > 0)
		buffer[0] = (unsigned char)first_byte;
	for (i = 1; i < buffer_size && i < length; i++)
		buffer[i] = (unsigned char)(((code_point >> (UTF8_CONTINUATION_BITS * (length - i) - UTF8_CONTINUATION_BITS)) &
			UTF8_PAYLOAD_MASK) | UTF8_CONTINUATION_PREFIX);
	return length;
}

/* K utf16_string_to_utf8_string (@retail 0x140650): a full buffer ends in
its last byte, even inside a character (ours: the source read no further
than source_count words) */
static void utf16_to_utf8(uint16_t const *source, int32_t source_count, char *destination, int32_t destination_size)
{
	int32_t destination_index = 0, i;

	for (i = 0; i < source_count && source[i]; i++)
	{
		int32_t remaining = destination_size - destination_index;
		int32_t length = utf8_encode_character(source[i], (unsigned char *)destination + destination_index, remaining);

		destination_index += length <= remaining ? length : remaining;
	}
	if (destination_index < destination_size)
		destination[destination_index] = 0;
	else if (destination_index > 0)
		destination[destination_index - 1] = 0;
}

/* K utf8_string_to_utf16_string (@retail 0x140440): the low 16 bits of each
character; a bad sequence is skipped a byte at a time */
static void utf8_to_utf16(char const *source, uint16_t *destination, int32_t destination_count)
{
	unsigned char const *bytes = (unsigned char const *)source;
	int32_t source_index = 0, destination_index = 0;

	while (source[source_index])
	{
		uint32_t code_point = 0, lead = bytes[source_index];
		int32_t sequence_length = 0, i;
		int valid = 1;

		if (!(lead & UTF8_HIGH_BIT))
		{
			code_point = lead;
			sequence_length = 1;
		}
		else if ((lead & UTF8_TWO_BYTE_MASK) == UTF8_TWO_BYTE_PREFIX)
		{
			code_point = lead & ~(uint32_t)UTF8_TWO_BYTE_MASK;
			sequence_length = 2;
		}
		else if ((lead & UTF8_THREE_BYTE_MASK) == UTF8_THREE_BYTE_PREFIX)
		{
			code_point = lead & ~(uint32_t)UTF8_THREE_BYTE_MASK;
			sequence_length = 3;
		}
		else if ((lead & UTF8_FOUR_BYTE_MASK) == UTF8_FOUR_BYTE_PREFIX)
		{
			code_point = lead & ~(uint32_t)UTF8_FOUR_BYTE_MASK;
			sequence_length = 4;
		}
		else
		{
			valid = 0;
		}
		for (i = 1; valid && i < sequence_length; i++)
		{
			uint32_t continuation = bytes[source_index + i];

			code_point = (code_point << UTF8_CONTINUATION_BITS) | (continuation & ~(uint32_t)UTF8_CONTINUATION_MASK);
			if ((continuation & UTF8_CONTINUATION_MASK) != UTF8_CONTINUATION_PREFIX)
				valid = 0;
		}
		source_index += valid ? sequence_length : 1;
		if (valid && destination_index < destination_count)
			destination[destination_index++] = (uint16_t)code_point;
	}
	if (destination_index < destination_count)
		destination[destination_index] = 0;
	else if (destination_index > 0)
		destination[destination_index - 1] = 0;
}

/* ---------- the session's description (K network_session_description.cpp) */

/* K session_description_valid (@retail 0x7b880) */
int network_messages_halo2_session_description_valid(
	struct network_halo2_session_description const *description)
{
	if (!description)
		return 0;
	if (description->unlisted < 0 || description->unlisted >= 2)
		return 0;
	if (description->protocol < 0 || description->protocol >= NETWORK_HALO2_SESSION_PROTOCOL + 1)
		return 0;
	if (description->build != NONE && (description->build <= 0 || description->build > NETWORK_HALO2_DESCRIPTION_MAXIMUM_BUILD))
		return 0;
	/* (K repeats the build's upper bound: the compatible build has none) */
	if (description->compatible_build != NONE &&
		(description->compatible_build <= 0 || description->build > NETWORK_HALO2_DESCRIPTION_MAXIMUM_BUILD))
		return 0;
	if (description->network_type < 0 || description->network_type >= NETWORK_HALO2_SESSION_TYPE_COUNT)
		return 0;
	if (description->session_kind < 0 || description->session_kind >= NETWORK_HALO2_SESSION_KIND_COUNT)
		return 0;
	if (description->privacy < 0 || description->privacy >= NETWORK_HALO2_PRIVACY_COUNT)
		return 0;
	if (description->public_open < 0 || description->public_open > MAXIMUM_PLAYERS)
		return 0;
	if (description->private_open < 0 || description->private_open > MAXIMUM_PLAYERS)
		return 0;
	if (description->public_used < 0 || description->public_used > MAXIMUM_PLAYERS)
		return 0;
	if (description->private_used < 0 || description->private_used > MAXIMUM_PLAYERS)
		return 0;
	if (description->party_purpose < 0 || description->party_purpose >= DESCRIPTION_PARTY_PURPOSE_LIMIT)
		return 0;
	if (description->state < 0 || description->state >= NETWORK_HALO2_SESSION_MANAGER_STATE_COUNT)
		return 0;
	if (description->clock_kind < 0 || description->clock_kind >= CLOCK_KIND_COUNT)
		return 0;
	if (description->clock_seconds < 0)
		return 0;
	if (description->player_count < 0 || description->player_count > MAXIMUM_PLAYERS)
		return 0;
	if (description->team_mask & ~(uint32_t)((1 << DESCRIPTION_MAXIMUM_TEAMS) - 1))
		return 0;
	if (description->difficulty != NONE &&
		(description->difficulty < 0 || description->difficulty >= NETWORK_HALO2_GAME_DIFFICULTY_COUNT))
		return 0;
	return 1;
}

/* K session_description_encode (@retail 0x7ba10): the player count and the
team mask twice each, the same both times; names as 32 UTF-8 bytes (the PC
form: cleared past the text); NONE builds, difficulty and teams as zero */
void network_messages_halo2_session_description_encode(
	stream_t *stream,
	struct network_halo2_session_description const *description)
{
	char name[DESCRIPTION_NAME_BYTES];
	int32_t i, sent_player_count, team;
	uint32_t sent_mask;

	memset(name, 0, sizeof(name));
	utf16_to_utf8(description->name, NETWORK_HALO2_PLAYER_NAME_LENGTH, name, (int32_t)sizeof(name));

	write_checked(stream, (uint32_t)(int32_t)description->version, DESCRIPTION_VERSION_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->unlisted, DESCRIPTION_LOCAL_KEY_BITS);
	write_checked(stream, (uint32_t)description->protocol, DESCRIPTION_PROTOCOL_BITS);
	write_checked(stream, (uint32_t)(description->build + 1), DESCRIPTION_BUILD_BITS);
	write_checked(stream, (uint32_t)(description->compatible_build + 1), DESCRIPTION_BUILD_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->network_type, NETWORK_HALO2_NETWORK_TYPE_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->session_kind, SESSION_KIND_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->privacy, NETWORK_HALO2_PRIVACY_BITS);
	write_buffer(stream, name, DESCRIPTION_NAME_BYTES * 8);
	write_buffer(stream, description->session_id, SESSION_ID_BITS);
	write_buffer(stream, description->key, NETWORK_HALO2_SESSION_KEY_BITS);
	write_buffer(stream, description->host_address, MEMBER_IDENTITY_BITS);

	write_checked(stream, (uint32_t)(int32_t)description->public_open, SESSION_COUNT_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->private_open, SESSION_COUNT_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->public_used, SESSION_COUNT_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->private_used, SESSION_COUNT_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->party_purpose, DESCRIPTION_PARTY_PURPOSE_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->state, MANAGER_STATE_BITS);
	write_checked(stream, (uint32_t)description->engine_type, NETWORK_HALO2_ENGINE_TYPE_BITS);
	write_number(stream, (uint32_t)description->campaign_id, LONG_BITS);
	write_checked(stream, (uint32_t)(description->difficulty + 1), NETWORK_HALO2_DIFFICULTY_BITS);
	write_number(stream, (uint32_t)description->map_id, LONG_BITS);
	write_bit(stream, description->teams);
	write_checked(stream, (uint32_t)description->clock_kind, CLOCK_KIND_BITS);
	write_number(stream, (uint32_t)description->clock_seconds, LONG_BITS);

	write_checked(stream, (uint32_t)(int32_t)description->player_count, SESSION_COUNT_BITS);
	sent_player_count = description->player_count;
	write_checked(stream, (uint32_t)sent_player_count, SESSION_COUNT_BITS);
	sent_player_count = least(sent_player_count, MAXIMUM_PLAYERS);
	for (i = 0; i < sent_player_count; i++)
	{
		char name_buffer[DESCRIPTION_NAME_BYTES];

		memset(name_buffer, 0, sizeof(name_buffer));
		utf16_to_utf8(description->player_names[i], NETWORK_HALO2_PLAYER_NAME_LENGTH, name_buffer, (int32_t)sizeof(name_buffer));
		write_buffer(stream, description->player_id_list[i], USER_ID_BITS);
		write_buffer(stream, name_buffer, DESCRIPTION_NAME_BYTES * 8);
		write_number(stream, (uint32_t)description->player_scores[i], LONG_BITS);
		write_checked(stream, (uint32_t)(description->player_teams[i] + 1), DESCRIPTION_TEAM_BITS);
		network_messages_halo2_player_appearance_encode(stream, &description->player_appearances[i]);
	}

	write_checked(stream, description->team_mask, DESCRIPTION_MAXIMUM_TEAMS);
	sent_mask = description->team_mask;
	write_checked(stream, sent_mask, DESCRIPTION_MAXIMUM_TEAMS);
	for (team = 0; team < DESCRIPTION_MAXIMUM_TEAMS; team++)
	{
		uint32_t score = 0;

		if (description->team_mask & (1u << team))
			score = (uint32_t)description->team_scores[team];
		if (sent_mask & (1u << team))
			write_number(stream, score, LONG_BITS);
	}
	write_bit(stream, description->optional_data_present);
	if (description->optional_data_present)
		write_buffer(stream, description->optional_data, OPTIONAL_DATA_BITS);
}

/* K session_description_decode (@retail 0x7c110): true if the counts and
the settings pass their checks and the stream held them; the second player
count must cover the first, a team's score is kept only if both masks have
it, the appearances' checks are ignored; a name field whose last byte isn't
zero is refused where it is read (the PC form of K's PORT_RETURN_IF) */
int network_messages_halo2_session_description_decode(
	stream_t *stream,
	struct network_halo2_session_description *description)
{
	char name[DESCRIPTION_NAME_BYTES] = { 0 };
	int32_t i, sent_player_count, team;
	uint32_t sent_mask;
	int valid;

	description->version = (int16_t)(uint16_t)read_number(stream, DESCRIPTION_VERSION_BITS);
	description->unlisted = (int16_t)read_number(stream, DESCRIPTION_LOCAL_KEY_BITS);
	description->protocol = (int32_t)read_number(stream, DESCRIPTION_PROTOCOL_BITS);
	description->build = (int32_t)read_number(stream, DESCRIPTION_BUILD_BITS) - 1;
	description->compatible_build = (int32_t)read_number(stream, DESCRIPTION_BUILD_BITS) - 1;
	description->network_type = (int16_t)read_number(stream, NETWORK_HALO2_NETWORK_TYPE_BITS);
	description->session_kind = (int16_t)read_number(stream, SESSION_KIND_BITS);
	description->privacy = (int16_t)read_number(stream, NETWORK_HALO2_PRIVACY_BITS);
	read_buffer(stream, name, DESCRIPTION_NAME_BYTES * 8);
	if (name[DESCRIPTION_NAME_BYTES - 1])
		return 0;
	utf8_to_utf16(name, description->name, NETWORK_HALO2_PLAYER_NAME_LENGTH);
	read_buffer(stream, description->session_id, SESSION_ID_BITS);
	read_buffer(stream, description->key, NETWORK_HALO2_SESSION_KEY_BITS);
	read_buffer(stream, description->host_address, MEMBER_IDENTITY_BITS);
	description->public_open = (int16_t)read_number(stream, SESSION_COUNT_BITS);
	description->private_open = (int16_t)read_number(stream, SESSION_COUNT_BITS);
	description->public_used = (int16_t)read_number(stream, SESSION_COUNT_BITS);
	description->private_used = (int16_t)read_number(stream, SESSION_COUNT_BITS);
	description->party_purpose = (int16_t)read_number(stream, DESCRIPTION_PARTY_PURPOSE_BITS);
	description->state = (int16_t)read_number(stream, MANAGER_STATE_BITS);
	description->engine_type = (int32_t)read_number(stream, NETWORK_HALO2_ENGINE_TYPE_BITS);
	description->campaign_id = (int32_t)read_number(stream, LONG_BITS);
	description->difficulty = (int32_t)read_number(stream, NETWORK_HALO2_DIFFICULTY_BITS) - 1;
	description->map_id = (int32_t)read_number(stream, LONG_BITS);
	description->teams = (unsigned char)read_flag(stream);
	description->clock_kind = (int32_t)read_number(stream, CLOCK_KIND_BITS);
	description->clock_seconds = (int32_t)read_number(stream, LONG_BITS);

	/* (the players past the count are read through to reach the teams' scores) */
	description->player_count = (int16_t)read_number(stream, SESSION_COUNT_BITS);
	valid = description->player_count >= 0 && description->player_count <= MAXIMUM_PLAYERS;
	sent_player_count = (int32_t)read_number(stream, SESSION_COUNT_BITS);
	valid = valid && sent_player_count >= description->player_count && sent_player_count <= MAXIMUM_PLAYERS;
	if (sent_player_count < description->player_count)
		sent_player_count = description->player_count;
	else if (sent_player_count > MAXIMUM_PLAYERS)
		sent_player_count = MAXIMUM_PLAYERS;
	for (i = 0; valid && i < sent_player_count; i++)
	{
		uint16_t identifier[6] = { 0 };
		char name_buffer[DESCRIPTION_NAME_BYTES] = { 0 };
		struct network_halo2_player_appearance appearance;
		int32_t score, player_team;

		read_buffer(stream, identifier, USER_ID_BITS);
		read_buffer(stream, name_buffer, DESCRIPTION_NAME_BYTES * 8);
		if (name_buffer[DESCRIPTION_NAME_BYTES - 1])
			return 0;
		score = (int32_t)read_number(stream, LONG_BITS);
		player_team = (int32_t)read_number(stream, DESCRIPTION_TEAM_BITS);
		network_messages_halo2_player_appearance_decode(stream, &appearance);
		if (i < description->player_count)
		{
			memcpy(description->player_id_list[i], identifier, sizeof(identifier));
			utf8_to_utf16(name_buffer, description->player_names[i], NETWORK_HALO2_PLAYER_NAME_LENGTH);
			description->player_scores[i] = score;
			description->player_teams[i] = (int16_t)(player_team - 1);
			description->player_appearances[i] = appearance;
		}
	}

	description->team_mask = read_number(stream, DESCRIPTION_MAXIMUM_TEAMS);
	sent_mask = read_number(stream, DESCRIPTION_MAXIMUM_TEAMS);
	for (team = 0; team < DESCRIPTION_MAXIMUM_TEAMS; team++)
	{
		if (sent_mask & (1u << team))
		{
			int32_t score = (int32_t)read_number(stream, LONG_BITS);

			if (description->team_mask & (1u << team))
				description->team_scores[team] = score;
		}
	}
	description->optional_data_present = (unsigned char)read_flag(stream);
	if (description->optional_data_present)
		read_buffer(stream, description->optional_data, OPTIONAL_DATA_BITS);
	else
		memset(description->optional_data, 0, sizeof(description->optional_data));
	return valid && !overflowed(stream) && network_messages_halo2_session_description_valid(description);
}

/* K message_broadcast_reply_encode (@retail 0xac730), _decode (@retail
0xac7a0): the version, the search's id, the session's description */
static void broadcast_reply_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_search_reply const *message = data;

	(void)size;
	write_checked(stream, message->version, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	write_buffer(stream, &message->search_id, SESSION_ID_BITS);
	network_messages_halo2_session_description_encode(stream, &message->description);
}

static int broadcast_reply_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_search_reply *message = data;

	(void)size;
	message->version = (uint16_t)read_number(stream, NETWORK_HALO2_MESSAGE_IDENTIFIER_BITS);
	read_buffer(stream, &message->search_id, SESSION_ID_BITS);
	return network_messages_halo2_session_description_decode(stream, &message->description) && !overflowed(stream);
}

/* ---------- a match's description (K network_session_codecs.cpp) */

/* K matchmaking_session_is_valid (@retail 0x7da60) */
int network_messages_halo2_matchmaking_description_is_valid(
	struct network_halo2_matchmaking_description const *description)
{
	return description && description->uses_local_transport >= 0 && description->uses_local_transport < 2 &&
		description->protocol >= 0 && description->protocol < NETWORK_HALO2_SESSION_PROTOCOL + 1 &&
		(description->build == NONE || (description->build > 0 && description->build <= NETWORK_HALO2_DESCRIPTION_MAXIMUM_BUILD)) &&
		(description->compatible_build == NONE ||
			(description->compatible_build > 0 && description->compatible_build <= NETWORK_HALO2_DESCRIPTION_MAXIMUM_BUILD)) &&
		description->public_player_count >= 0 && description->public_player_count <= MAXIMUM_PLAYERS &&
		description->private_player_count >= 0 && description->private_player_count <= MAXIMUM_PLAYERS &&
		description->open_public_slot_count >= 0 && description->open_public_slot_count <= MAXIMUM_PLAYERS &&
		description->available_slot_count >= 0 && description->available_slot_count <= MAXIMUM_PLAYERS &&
		description->party_size_mask < 1u << MAXIMUM_PLAYERS &&
		description->team_size_mask < 1u << MAXIMUM_PLAYERS &&
		description->hopper_index >= 0 && description->hopper_index < HOPPER_COUNT;
}

/* K matchmaking_session_encode (@retail 0x7db10) */
void network_messages_halo2_matchmaking_description_encode(
	stream_t *stream,
	struct network_halo2_matchmaking_description const *description)
{
	int32_t i, count;

	write_checked(stream, (uint32_t)(int32_t)description->version, DESCRIPTION_VERSION_BITS);
	write_checked(stream, (uint32_t)(int32_t)description->uses_local_transport, DESCRIPTION_LOCAL_KEY_BITS);
	write_checked(stream, (uint32_t)description->protocol, DESCRIPTION_PROTOCOL_BITS);
	write_checked(stream, (uint32_t)(description->build + 1), DESCRIPTION_BUILD_BITS);
	write_checked(stream, (uint32_t)(description->compatible_build + 1), DESCRIPTION_BUILD_BITS);
	write_checked(stream, (uint32_t)description->language, NETWORK_HALO2_LANGUAGE_BITS);
	write_buffer(stream, description->session_id, SESSION_ID_BITS);
	write_buffer(stream, description->session_key, NETWORK_HALO2_SESSION_KEY_BITS);
	write_buffer(stream, description->host_address, MEMBER_IDENTITY_BITS);
	write_buffer(stream, &description->host_downstream_bandwidth, LONG_BITS);
	write_buffer(stream, &description->host_upstream_bandwidth, LONG_BITS);

	write_checked(stream, (uint32_t)description->public_player_count, SESSION_COUNT_BITS);
	write_checked(stream, (uint32_t)description->private_player_count, SESSION_COUNT_BITS);
	write_checked(stream, (uint32_t)description->open_public_slot_count, SESSION_COUNT_BITS);
	write_checked(stream, (uint32_t)description->available_slot_count, SESSION_COUNT_BITS);
	write_checked(stream, description->party_size_mask, SESSION_MASK_BITS);
	write_checked(stream, description->team_size_mask, SESSION_MASK_BITS);

	write_checked(stream, (uint32_t)description->hopper_index, PAYLOAD_HOPPER_INDEX_BITS);
	write_buffer(stream, &description->elapsed_time, LONG_BITS);
	write_checked(stream, (uint32_t)description->average_level, HOPPER_LEVEL_BITS);
	write_checked(stream, (uint32_t)description->maximum_level, HOPPER_LEVEL_BITS);
	write_checked(stream, (uint32_t)description->minimum_level, HOPPER_LEVEL_BITS);
	write_checked(stream, (uint32_t)description->adjusted_minimum_level, HOPPER_LEVEL_BITS);

	write_checked(stream, (uint32_t)description->group_count, PAYLOAD_GROUP_COUNT_BITS);
	count = least(description->group_count, MAXIMUM_PLAYERS);
	for (i = 0; i < count; i++)
		write_buffer(stream, description->identities[i], USER_ID_BITS);
}

/* K matchmaking_session_decode (@retail 0x7df00): true if the stream held it
and it is valid */
int network_messages_halo2_matchmaking_description_decode(
	stream_t *stream,
	struct network_halo2_matchmaking_description *description)
{
	int32_t i;

	description->version = (int16_t)read_number(stream, DESCRIPTION_VERSION_BITS);
	description->uses_local_transport = (int16_t)read_number(stream, DESCRIPTION_LOCAL_KEY_BITS);
	description->protocol = (int32_t)read_number(stream, DESCRIPTION_PROTOCOL_BITS);
	description->build = (int32_t)read_number(stream, DESCRIPTION_BUILD_BITS) - 1;
	description->compatible_build = (int32_t)read_number(stream, DESCRIPTION_BUILD_BITS) - 1;
	description->language = (int32_t)read_number(stream, NETWORK_HALO2_LANGUAGE_BITS);
	read_buffer(stream, description->session_id, SESSION_ID_BITS);
	read_buffer(stream, description->session_key, NETWORK_HALO2_SESSION_KEY_BITS);
	read_buffer(stream, description->host_address, MEMBER_IDENTITY_BITS);
	read_buffer(stream, &description->host_downstream_bandwidth, LONG_BITS);
	read_buffer(stream, &description->host_upstream_bandwidth, LONG_BITS);

	description->public_player_count = (int32_t)read_number(stream, SESSION_COUNT_BITS);
	description->private_player_count = (int32_t)read_number(stream, SESSION_COUNT_BITS);
	description->open_public_slot_count = (int32_t)read_number(stream, SESSION_COUNT_BITS);
	description->available_slot_count = (int32_t)read_number(stream, SESSION_COUNT_BITS);
	description->party_size_mask = read_number(stream, SESSION_MASK_BITS);
	description->team_size_mask = read_number(stream, SESSION_MASK_BITS);

	description->hopper_index = (int32_t)read_number(stream, PAYLOAD_HOPPER_INDEX_BITS);
	read_buffer(stream, &description->elapsed_time, LONG_BITS);
	description->average_level = (int32_t)read_number(stream, HOPPER_LEVEL_BITS);
	description->maximum_level = (int32_t)read_number(stream, HOPPER_LEVEL_BITS);
	description->minimum_level = (int32_t)read_number(stream, HOPPER_LEVEL_BITS);
	description->adjusted_minimum_level = (int32_t)read_number(stream, HOPPER_LEVEL_BITS);

	description->group_count = (int32_t)read_number(stream, PAYLOAD_GROUP_COUNT_BITS);
	for (i = 0; i < MAXIMUM_PLAYERS; i++)
	{
		if (i < description->group_count)
			read_buffer(stream, description->identities[i], USER_ID_BITS);
		else
			memset(description->identities[i], 0, sizeof(description->identities[i]));
	}
	return !overflowed(stream) && network_messages_halo2_matchmaking_description_is_valid(description);
}

/* ---------- the match's results (K game_results_record_and_updates.cpp) */

/* K s_counter_bits, g_game_results_statistic_table: each counter's highest
value and its bits on the wire (every minimum is 0); the players' and the
teams' statistics, the damage categories', the pairs', the medals' */
struct counter_range
{
	uint16_t minimum;
	uint16_t maximum;
	int32_t bits;
};

#define C1 { 0, 1, 1 }
#define C10 { 0, 1023, 10 }
#define C15 { 0, 32767, 15 }

static struct counter_range const statistic_table[RESULTS_RANGE_COUNT] =
{
	C1, C1, C1, C1, C1, C1, { 0, 32, 6 }, C10, C10, C10, C10, C10, { 0, 255, 8 }, C15,
	C10, C10, C10, C10, C10, C10, C10, C10, C10,
	C15, C10, C15, C10,
	C15, C15, C10, C15,
	C10, C15, C15, C10, C10, C10, C10,
	C10, C10, C15, C10, C15,
	C10, C10,
	/* the damage categories' */
	C10, C10, C10, C10, C15, C15, C15,
	/* the pairs' */
	C10, C10,
	/* the medals' */
	C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10,
	C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10, C10,
};

#undef C1
#undef C10
#undef C15

/* K game_results_counters_encode (@retail 0x197480): each counter's bit
and, with it, the value above the minimum */
static void counters_encode(stream_t *stream, uint16_t const *counters, int32_t count, struct counter_range const *ranges)
{
	int32_t i;

	for (i = 0; i < count; i++)
	{
		int has_new_value = (counters[i] & NETWORK_HALO2_RESULTS_COUNTER_HAS_NEW_VALUE) != 0;

		write_bit(stream, has_new_value);
		if (has_new_value)
			write_checked(stream, (uint32_t)((counters[i] & NETWORK_HALO2_RESULTS_COUNTER_VALUE_MASK) - ranges[i].minimum),
				ranges[i].bits);
	}
}

/* K game_results_counters_decode (@retail 0x197590): true if no counter
passes its maximum (the stream checked apart) */
static int counters_decode(stream_t *stream, uint16_t *counters, int32_t count, struct counter_range const *ranges)
{
	int result = 1;
	int32_t i;

	for (i = 0; i < count; i++)
	{
		int has_new_value = read_flag(stream);

		counters[i] = (uint16_t)((counters[i] & NETWORK_HALO2_RESULTS_COUNTER_VALUE_MASK) |
			(has_new_value ? NETWORK_HALO2_RESULTS_COUNTER_HAS_NEW_VALUE : 0));
		if (has_new_value)
		{
			int32_t value = (int32_t)read_number(stream, ranges[i].bits) + ranges[i].minimum;

			result = result && value <= ranges[i].maximum;
			counters[i] = (uint16_t)((counters[i] & NETWORK_HALO2_RESULTS_COUNTER_HAS_NEW_VALUE) |
				((uint32_t)value & NETWORK_HALO2_RESULTS_COUNTER_VALUE_MASK));
		}
	}
	return result;
}

/* K game_results_update_encode (@retail 0x197680): the times, the players,
the teams, each player's, pair's and team's counters, the machines, each
part behind a bit; a partial player or team sends its standing plus one */
void network_messages_halo2_game_results_update_encode(
	stream_t *stream,
	struct network_halo2_game_results_update const *update)
{
	int32_t i, j;

	write_bit(stream, update->has_start_time);
	if (update->has_start_time)
		write_buffer(stream, &update->start_time, RESULT_TIME_BITS);
	write_bit(stream, update->is_final);
	if (update->is_final)
		write_buffer(stream, &update->end_time, RESULT_TIME_BITS);

	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_player_update const *player = &update->players[i];

		write_bit(stream, player->changed);
		if (!player->changed)
			continue;
		write_bit(stream, player->full);
		if (player->full)
		{
			write_buffer(stream, player->view, (int32_t)sizeof(player->view) * 8);
		}
		else
		{
			write_bit(stream, player->view[NETWORK_HALO2_RESULTS_VIEW_ACTIVE_OFFSET]);
			write_checked(stream, (uint32_t)((int8_t)player->view[NETWORK_HALO2_RESULTS_VIEW_STANDING_OFFSET] + 1),
				RESULT_STANDING_BITS);
		}
	}
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_team_update const *team = &update->teams[i];

		write_bit(stream, team->changed);
		if (!team->changed)
			continue;
		write_bit(stream, team->full);
		if (team->full)
		{
			write_buffer(stream, &team->team, (int32_t)sizeof(team->team) * 8);
		}
		else
		{
			write_bit(stream, team->team.active);
			write_checked(stream, (uint32_t)((int8_t)team->team.standing + 1), RESULT_STANDING_BITS);
			write_number(stream, (uint32_t)(int32_t)team->team.score & RESULT_SCORE_MASK, RESULT_SCORE_BITS);
		}
	}
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_player_counters const *counters = &update->player_counters[i];

		write_bit(stream, counters->has_statistic_changes);
		if (counters->has_statistic_changes)
			counters_encode(stream, counters->statistics, RESULTS_STATISTICS, statistic_table);
		write_bit(stream, counters->has_medal_changes);
		if (counters->has_medal_changes)
			counters_encode(stream, counters->medals, RESULTS_MEDALS, &statistic_table[FIRST_MEDAL_RANGE]);
		for (j = 0; j < RESULTS_DAMAGE_CATEGORIES; j++)
		{
			write_bit(stream, counters->damage_categories[j].changed);
			if (counters->damage_categories[j].changed)
				counters_encode(stream, counters->damage_categories[j].counters, RESULTS_CATEGORY_STATISTICS,
					&statistic_table[FIRST_DAMAGE_RANGE]);
		}
	}
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		for (j = 0; j < RESULTS_SLOTS; j++)
		{
			struct network_halo2_game_results_pair_update const *pair = &update->pairs[i][j];

			write_bit(stream, pair->changed);
			if (pair->changed)
				counters_encode(stream, pair->counters, RESULTS_PAIR_STATISTICS, &statistic_table[FIRST_PAIR_RANGE]);
		}
	}
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_team_counters const *counters = &update->team_counters[i];

		write_bit(stream, counters->changed);
		if (counters->changed)
			counters_encode(stream, counters->counters, RESULTS_STATISTICS, statistic_table);
	}
	/* (the first host before the current one) */
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_machine_update const *machine = &update->machines[i];

		write_bit(stream, machine->changed);
		if (machine->changed)
		{
			write_buffer(stream, machine->hardware_address, RESULT_MACHINE_ADDRESS_BITS);
			write_bit(stream, machine->used);
			write_bit(stream, machine->connected);
			write_bit(stream, machine->was_initial_host);
			write_bit(stream, machine->is_hosting);
			write_bit(stream, machine->extra_machine_flag);
		}
	}
}

/* K game_results_update_decode (@retail 0x197d80): true if no counter
passes its maximum and the stream held it; once a counter fails, the
later lists' counters aren't read (their bits are) */
int network_messages_halo2_game_results_update_decode(
	stream_t *stream,
	struct network_halo2_game_results_update *update)
{
	int success = 1;
	int32_t i, j;

	memset(update, 0, sizeof(*update));
	update->has_start_time = (unsigned char)read_flag(stream);
	if (update->has_start_time)
		read_buffer(stream, &update->start_time, RESULT_TIME_BITS);
	update->is_final = (unsigned char)read_flag(stream);
	if (update->is_final)
		read_buffer(stream, &update->end_time, RESULT_TIME_BITS);

	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_player_update *player = &update->players[i];

		player->changed = (unsigned char)read_flag(stream);
		if (!player->changed)
			continue;
		player->full = (unsigned char)read_flag(stream);
		if (player->full)
		{
			read_buffer(stream, player->view, (int32_t)sizeof(player->view) * 8);
		}
		else
		{
			player->view[NETWORK_HALO2_RESULTS_VIEW_ACTIVE_OFFSET] = (unsigned char)read_flag(stream);
			player->view[NETWORK_HALO2_RESULTS_VIEW_STANDING_OFFSET] =
				(unsigned char)((int8_t)read_number(stream, RESULT_STANDING_BITS) - 1);
		}
	}
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_team_update *team = &update->teams[i];

		team->changed = (unsigned char)read_flag(stream);
		if (!team->changed)
			continue;
		team->full = (unsigned char)read_flag(stream);
		if (team->full)
		{
			read_buffer(stream, &team->team, (int32_t)sizeof(team->team) * 8);
		}
		else
		{
			uint32_t score;

			team->team.active = (unsigned char)read_flag(stream);
			team->team.standing = (unsigned char)((int8_t)read_number(stream, RESULT_STANDING_BITS) - 1);
			/* (K stream_read_short: the sign extended) */
			score = read_number(stream, RESULT_SCORE_BITS);
			if (score & RESULT_SCORE_SIGN_BIT)
				score |= 0xFFFF0000u;
			team->team.score = (int16_t)(uint16_t)score;
		}
	}
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_player_counters *counters = &update->player_counters[i];

		counters->has_statistic_changes = (unsigned char)read_flag(stream);
		if (counters->has_statistic_changes)
			success = success && counters_decode(stream, counters->statistics, RESULTS_STATISTICS, statistic_table);
		counters->has_medal_changes = (unsigned char)read_flag(stream);
		if (counters->has_medal_changes)
			success = success && counters_decode(stream, counters->medals, RESULTS_MEDALS, &statistic_table[FIRST_MEDAL_RANGE]);
		for (j = 0; j < RESULTS_DAMAGE_CATEGORIES; j++)
		{
			counters->damage_categories[j].changed = (unsigned char)read_flag(stream);
			if (counters->damage_categories[j].changed)
				success = success && counters_decode(stream, counters->damage_categories[j].counters,
					RESULTS_CATEGORY_STATISTICS, &statistic_table[FIRST_DAMAGE_RANGE]);
		}
	}
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		for (j = 0; j < RESULTS_SLOTS; j++)
		{
			struct network_halo2_game_results_pair_update *pair = &update->pairs[i][j];

			pair->changed = (unsigned char)read_flag(stream);
			if (pair->changed)
				success = success && counters_decode(stream, pair->counters, RESULTS_PAIR_STATISTICS,
					&statistic_table[FIRST_PAIR_RANGE]);
		}
	}
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_team_counters *counters = &update->team_counters[i];

		counters->changed = (unsigned char)read_flag(stream);
		if (counters->changed)
			success = success && counters_decode(stream, counters->counters, RESULTS_STATISTICS, statistic_table);
	}
	for (i = 0; i < RESULTS_SLOTS; i++)
	{
		struct network_halo2_game_results_machine_update *machine = &update->machines[i];

		machine->changed = (unsigned char)read_flag(stream);
		if (machine->changed)
		{
			read_buffer(stream, machine->hardware_address, RESULT_MACHINE_ADDRESS_BITS);
			machine->used = (unsigned char)read_flag(stream);
			machine->connected = (unsigned char)read_flag(stream);
			machine->was_initial_host = (unsigned char)read_flag(stream);
			machine->is_hosting = (unsigned char)read_flag(stream);
			machine->extra_machine_flag = (unsigned char)read_flag(stream);
		}
	}
	return success && !overflowed(stream);
}

/* K message_game_results_encode (@retail 0xb2c50), _decode (@retail 0xb2c80)
(simulation_message_codecs.cpp): the view's id, the sequence, the update */
static void game_results_encode(stream_t *stream, int32_t size, void const *data)
{
	struct network_halo2_game_results const *message = data;

	(void)size;
	write_buffer(stream, &message->view_id, LONG_BITS);
	write_buffer(stream, &message->sequence, LONG_BITS);
	network_messages_halo2_game_results_update_encode(stream, &message->update);
}

static int game_results_decode(stream_t *stream, int32_t size, void *data)
{
	struct network_halo2_game_results *message = data;

	(void)size;
	read_buffer(stream, &message->view_id, LONG_BITS);
	read_buffer(stream, &message->sequence, LONG_BITS);
	return network_messages_halo2_game_results_update_decode(stream, &message->update);
}

/* ---------- the table */

#define DEFINE(type, name, record, codec) \
	network_messages_halo2_define(table, _network_halo2_message_##type, name, 0, (int32_t)sizeof(struct record), \
		(int32_t)sizeof(struct record), codec##_encode, codec##_decode)

/* K network_message_types_register_session_parameters (@retail 0xb2220),
the broadcast reply of _register_discovery (@retail 0xac800),
network_message_types_register_game_results (@retail 0xb2cc0) */
void network_messages_halo2_register_parameters(
	struct network_halo2_message_table *table)
{
	DEFINE(broadcast_reply, "broadcast-reply", network_halo2_search_reply, broadcast_reply);
	DEFINE(parameters_update, "parameters-update", network_halo2_parameters_update, parameters_update);
	DEFINE(parameters_request, "parameters-request", network_halo2_parameters_request, parameters_request);
	DEFINE(countdown_timer, "countdown-timer", network_halo2_countdown_timer, countdown_timer);
	DEFINE(mode_acknowledge, "mode-acknowledge", network_halo2_mode_acknowledge, mode_acknowledge);
	DEFINE(game_results, "game-results", network_halo2_game_results, game_results);
}

#endif
