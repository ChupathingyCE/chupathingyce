/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
/* Kirk's encoders beside ours: every ported message type encoded from the
same bytes by both, then decoded by both, and random streams decoded by both. */
#include "base_definitions.h"
#include "bitstream.h"
#include "bitstream_reading_and_writing.h"
#include "network_message_types.h"
#include "message_type_and_size.h"
#include "data_array.h"
#include "globals.h"
#include "player_datum.h"
#include "network_session_records.h"
#include "network_session_messages.h"
#include "network_connection_messages.h"
#include "network_session_codecs.h"
#include "network_session_description.h"
#include "session_parameters_update.h"
#include "session_states.h"
#include "matchmaking_hopper.h"
#include "languages.h"
#include "game_loop.h"
#include "game_variant_validation.h"
#include "game_results_snapshot.h"
#include "simulation_message_codecs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

extern "C" {
#include "bitstream_halo2.h"
#include "network_messages_halo2.h"
#include "simulation_update_halo2.h"
}

byte g_network_empty_identifier[12];
#include <xtl.h>
DWORD GetTickCount(void) { return 12345; }
int network_session_time_since_start(const s_session_id *) { return 777; }
char *csprintf_256(char *buffer, const char *, ...) { return buffer; }

bool matchmaking_session_decode(s_bitstream *stream, s_session_description_payload *description);

/* Kirk's records and constants against ours */
static_assert(sizeof(s_message_parameters_update) == sizeof(struct network_halo2_parameters_update), "parameters-update");
static_assert(sizeof(s_message_parameters_update_player) == sizeof(struct network_halo2_parameters_update_player), "roster player");
static_assert(offsetof(s_message_parameters_update, game_players) == offsetof(struct network_halo2_parameters_update, game_players), "game_players");
static_assert(offsetof(s_message_parameters_update, voice_relay_index) == offsetof(struct network_halo2_parameters_update, voice_relay_index), "voice relay");
static_assert(sizeof(s_session_parameters_snapshot) == sizeof(struct network_halo2_parameters_snapshot), "snapshot");
static_assert(offsetof(s_session_parameters_snapshot, game_players) == offsetof(struct network_halo2_parameters_snapshot, game_players), "snapshot players");
static_assert(offsetof(s_session_parameters_snapshot, voice_relay_index) == offsetof(struct network_halo2_parameters_snapshot, voice_relay_index), "snapshot relay");
static_assert(sizeof(s_network_message_parameters_request) == sizeof(struct network_halo2_parameters_request), "parameters-request");
static_assert(sizeof(s_network_message_countdown_timer) == sizeof(struct network_halo2_countdown_timer), "countdown-timer");
static_assert(sizeof(s_network_message_mode_acknowledge) == sizeof(struct network_halo2_mode_acknowledge), "mode-acknowledge");
static_assert(sizeof(s_session_summary) == sizeof(struct network_halo2_session_summary), "summary");
static_assert(sizeof(s_session_join_destination) == sizeof(struct network_halo2_join_destination), "destination");
static_assert(sizeof(s_game_variant) == sizeof(struct network_halo2_game_variant), "variant");
static_assert(offsetof(s_game_variant, flag.bomb_fuse_time) == offsetof(struct network_halo2_game_variant, settings.flag.bomb_fuse_time), "variant bomb");
static_assert(sizeof(s_matchmaking_progress) == sizeof(struct network_halo2_matchmaking_progress), "progress");
static_assert(sizeof(s_session_description) == sizeof(struct network_halo2_session_description), "description");
static_assert(sizeof(s_network_message_search_reply) == sizeof(struct network_halo2_search_reply), "broadcast-reply");
static_assert(sizeof(s_session_description_payload) == sizeof(struct network_halo2_matchmaking_description), "matchmaking");
static_assert(sizeof(s_game_results_update) == sizeof(struct network_halo2_game_results_update), "results update");
static_assert(offsetof(s_game_results_update, machines) == offsetof(struct network_halo2_game_results_update, machines), "results machines");
static_assert(k_game_results_message_size == sizeof(struct network_halo2_game_results), "game-results");
static_assert(k_network_session_mode_count == NETWORK_HALO2_SESSION_MODE_COUNT, "modes");
static_assert(k_party_purpose_count == NETWORK_HALO2_PARTY_PURPOSE_COUNT, "party purposes");
static_assert(k_network_session_kind_count == NETWORK_HALO2_SESSION_KIND_COUNT, "kinds");
static_assert(k_network_session_type_count == NETWORK_HALO2_SESSION_TYPE_COUNT, "types");
static_assert(k_network_session_privacy_count == NETWORK_HALO2_PRIVACY_COUNT, "privacy");
static_assert(k_session_simulation_kind_count == NETWORK_HALO2_SIMULATION_KIND_COUNT, "simulation kinds");
static_assert(k_language_count == NETWORK_HALO2_LANGUAGE_COUNT, "languages");
static_assert(k_matchmaking_status_count == NETWORK_HALO2_MATCHMAKING_STATUS_COUNT, "statuses");
static_assert(k_matchmaking_progress_count == NETWORK_HALO2_MATCHMAKING_PROGRESS_COUNT, "progress kinds");
static_assert(k_session_manager_state_count == NETWORK_HALO2_SESSION_MANAGER_STATE_COUNT, "manager states");
static_assert(k_countdown_delay_count == NETWORK_HALO2_COUNTDOWN_DELAY_COUNT, "delays");
static_assert(k_game_difficulty_count == NETWORK_HALO2_GAME_DIFFICULTY_COUNT, "difficulties");
static_assert(k_matchmaking_hopper_count == NETWORK_HALO2_HOPPER_COUNT, "hoppers");
static_assert(k_results_range_count == 86, "statistic table");

static uint32_t our_local(void) { return 12345; }
static int32_t our_session(struct network_halo2_session_id const *) { return 777; }

static uint64_t rng = 0x9E3779B97F4A7C15ULL;
static uint32_t next(void)
{
	rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
	return (uint32_t)(rng >> 16);
}

enum { CAPACITY = 0x10000, RECORD = 0x10000 };
alignas(8) static unsigned char record[RECORD], kirk_bytes[CAPACITY], our_bytes[CAPACITY];
alignas(8) static unsigned char kirk_record[RECORD], our_record[RECORD];

static void put16(int offset, int value) { int16_t v = (int16_t)value; memcpy(record + offset, &v, 2); }
static void put32(int offset, int value) { memcpy(record + offset, &value, 4); }

static int get32(int offset) { int value; memcpy(&value, record + offset, 4); return value; }
static void put8(int offset, int value) { record[offset] = (unsigned char)value; }
#define BOOL01(offset) put8((offset), record[(offset)] & 1)

/* a summary's counts in range, a variant's type one the encoder knows (K: __assume(0) for the others) */
static void sanitize_summary(int offset)
{
	put32(offset, (int)(next() % 17));
	put32(offset + 0x184, (int)(next() % 17));
}

static void sanitize_variant(int offset)
{
	static int const types[] = { 0, 1, 2, 3, 4, 7, 8, 9 };

	put32(offset + 0x44, types[next() % 8]);
}

/* (half the runs: the settings in their ranges, so that more records pass the decoders' checks) */
static void plausible_summary(int offset)
{
	int i, parties = 1 + (int)(next() % 16);

	put32(offset, parties);
	for (i = 0; i < 16; i++)
	{
		put32(offset + 0x2C8 + i * 4, (int)(next() % parties));
		put32(offset + 0x248 + i * 4, next() % 4 ? (int)(next() % 128) : -1);
		put32(offset + 0x288 + i * 4, next() % 4 ? (int)(next() & 0x3FFFFFFF) : -1);
	}
}

/* (a Slayer or Territories variant in its ranges) */
static void plausible_variant(int offset)
{
	static int const choices[12] = { 3, 7, 7, 4, 4, 4, 6, 6, 19, 3, 20, 20 };
	int i, territories = next() % 2;

	put16(offset, (int)(next() % 2));
	put16(offset + 4 + 62, 0);
	put32(offset + 0x44, territories ? 8 : 2);
	put32(offset + 0x48, (int)(next() & 0x7FFF));
	put32(offset + 0x4C, (int)(next() % 7));
	put32(offset + 0x50, (int)(next() & 0x7FFF));
	put32(offset + 0x54, (int)(next() & 0x7FFF));
	put32(offset + 0x58, (int)(next() % 3));
	put32(offset + 0x74, (int)(next() % 17));
	put32(offset + 0x78, (int)(next() % 17));
	for (i = 0; i < 3; i++)
		put32(offset + 0x7C + i * 4, (int)(next() & 0x7FFF));
	put32(offset + 0x88, (int)(next() % 3));
	put32(offset + 0xA4, (int)(next() % 3));
	put32(offset + 0xA8, (int)(next() % 3));
	put32(offset + 0xAC, (int)(next() & 0x7FFF));
	put32(offset + 0xB0, 0);
	put32(offset + 0xB4, (int)(next() % 9));
	for (i = 0; i < 12; i++)
		put8(offset + 0xCC + i, (int)(next() % (choices[i] + 1)));
	if (territories)
	{
		put16(offset + 0xF0, 1 + (int)(next() % 8));
		put16(offset + 0xF2, 1 + (int)(next() % 0x7FFF));
		put16(offset + 0xF4, 1 + (int)(next() % 0x7FFF));
	}
	else
		put32(offset + 0xF0, (int)(next() % 8));
}

static void plausible_destination(int offset)
{
	put32(offset, (int)(next() % 2));
	put32(offset + 0x40, (int)(next() % 3));
}

static void plausible_session(int mode, int language, int privacy, int purpose, int hopper, int lobby, int simulation)
{
	put32(mode, 1 + (int)(next() % 18));
	put32(language, (int)(next() % 9));
	put32(privacy, (int)(next() % 3));
	put32(purpose, (int)(next() % 3));
	put32(hopper, (int)(next() % 17) - 1);
	put32(lobby, (int)(next() % 20));
	put32(simulation, (int)(next() % 3));
}

/* the counts the encoders loop on, in range (both get the same bytes) */
static void sanitize(int type)
{
	/* (Kirk's bool fields hold 0 or 1: any other byte is undefined in C++) */
	int i;
	switch (type)
	{
	case _network_halo2_message_ping:
		BOOL01(8);
		break;
	case _network_halo2_message_test:
		BOOL01(0);
		break;
	case _network_halo2_message_host_decline:
		BOOL01(8); BOOL01(9); BOOL01(10);
		break;
	case _network_halo2_message_election_refuse:
		BOOL01(0xC);
		break;
	case _network_halo2_message_join_request:
		put32(0xC, (int)(next() % 17));
		put32(0xC + 0x154, (int)(next() % 4));
		BOOL01(0xC + 0x14C);
		break;
	case _network_halo2_message_election:
		put32(8 + 0x54, (int)(next() % 17));
		break;
	case _network_halo2_message_membership_update:
		put16(0x10, (int)(next() % 33));
		put16(0x12, (int)(next() % 33));
		if (next() % 2)
			put32(0xC, -1);
		for (i = 0; i < 32; i++)
		{
			int change = 0x14 + i * 0x104, properties = change + 0x2C;
			BOOL01(properties + 0); BOOL01(properties + 0x62); BOOL01(properties + 0x6C);
			BOOL01(properties + 0x8C); BOOL01(properties + 0xD0);
		}
		break;
	case _network_halo2_message_time_synchronize:
		put16(0x18, (int)(next() % 2));
		break;
	case _network_halo2_message_synchronous_update:
		/* (the roster's changes: a count the encoders loop on) */
		put32(0xE38, (int)(next() % 4));
		BOOL01(0xDD0); BOOL01(0x403C);
		for (i = 0; i < 4; i++)
			BOOL01(0xE3C + i * 0xC8 + 0x24);
		break;
	case _network_halo2_message_synchronous_actions:
		BOOL01(8);
		break;
	case _network_halo2_message_synchronous_gamestate:
		put32(4, (int)(next() % 300));
		break;
	case _network_halo2_message_broadcast_reply:
	{
		int description = 0xC;

		/* (the names end in their arrays, the count in range) */
		BOOL01(description + 0xB0); BOOL01(description + 0x704);
		put16(description + 0x18 + 62, 0);
		put16(description + 0xBC, (int)(next() % 17));
		for (i = 0; i < 16; i++)
			put16(description + 0x17E + i * 64 + 62, 0);
		if (next() % 2)
		{
			put16(description + 0x2, (int)(next() % 2));
			put32(description + 0x4, (int)(next() % 5));
			put32(description + 0x8, (int)(next() % 0xFFFF));
			put32(description + 0xC, (int)(next() % 0xFFFF));
			put16(description + 0x10, (int)(next() % 3));
			put16(description + 0x12, (int)(next() % 3));
			put16(description + 0x14, (int)(next() % 3));
			for (i = 0; i < 4; i++)
				put16(description + 0x94 + i * 2, (int)(next() % 17));
			put16(description + 0x9C, (int)(next() % 5));
			put16(description + 0x9E, (int)(next() % 10));
			put32(description + 0xA8, (int)(next() % 5) - 1);
			put32(description + 0xB4, (int)(next() % 3));
			put32(description + 0xB8, (int)(next() & 0x7FFFFFFF));
			put32(description + 0x6E0, (int)(next() & 0xFF));
		}
		break;
	}
	case _network_halo2_message_parameters_update:
	{
		static int const flags[] = { 0x10, 0x11, 0x1C, 0x24, 0x2C, 0x38, 0x39, 0x42, 0x48, 0x49, 0x4A, 0x50, 0x51, 0x52,
			0x70, 0x78, 0x79, 0x88, 0x89, 0x394, 0x420, 0x430, 0x438, 0x440, 0x574, 0x5B6, 0x5B7, 0x1464, 0x1465,
			0x1466, 0x146A, 0x146B, 0x1484, 0x1485, 0x14CC };

		for (i = 0; i < (int)(sizeof(flags) / sizeof(flags[0])); i++)
			BOOL01(flags[i]);
		for (i = 0; i < 16; i++)
		{
			BOOL01(0x624 + i * 0xE4); BOOL01(0x624 + i * 0xE4 + 1);
		}
		sanitize_summary(0x8C);
		sanitize_variant(0x444);
		if (next() % 2)
		{
			plausible_session(0x14, 0x20, 0x28, 0x44, 0x4C, 0x74, 0x43C);
			put32(0xC, next() % 2 ? -1 : (int)(next() % 1000));
			put32(0x8, 1000 + (int)(next() % 1000));
			put32(0x18, (int)(next() & 0x7FFFFFFF));
			put32(0x30, 1 + (int)(next() % 16));
			put32(0x34, 1 + (int)(next() % 16));
			put32(0x54, (int)(next() % 5));
			plausible_summary(0x8C);
			plausible_variant(0x444);
			put8(0x5B7, next() % 4 == 0); /* (a roster rarely passes: its players' properties) */
			put16(0x1468, (int)(next() % 5) - 1);
			put32(0x146C, (int)(next() % 4096));
			put32(0x1470, (int)(next() % 3));
			put32(0x1474, get32(0x1470) ? (int)(next() % 4096) : -1);
			plausible_destination(0x1488);
			put32(0x14D0, (int)(next() % 17) - 1);
		}
		break;
	}
	case _network_halo2_message_parameters_request:
	{
		static int const flags[] = { 0x8, 0x10, 0x18, 0x20, 0x28, 0x29, 0x2A, 0x30, 0x31, 0x32, 0x38, 0x39, 0x344,
			0x3D0, 0x3D8, 0x50C, 0x54E, 0x54F, 0x550, 0x554, 0x555 };

		for (i = 0; i < (int)(sizeof(flags) / sizeof(flags[0])); i++)
			BOOL01(flags[i]);
		sanitize_summary(0x3C);
		sanitize_variant(0x3DC);
		if (next() % 2)
		{
			plausible_session(0xC, 0x14, 0x1C, 0x24, 0x2C, 0x34, 0x3D4);
			plausible_summary(0x3C);
			plausible_variant(0x3DC);
			put16(0x552, (int)(next() % 5) - 1);
			plausible_destination(0x558);
		}
		break;
	}
	case _network_halo2_message_countdown_timer:
		BOOL01(8);
		break;
	case _network_halo2_message_view_establishment:
		if (next() % 2)
			put32(4, -1);
		break;
	}
}

static int failures;

static int32_t object_count(void) { return 2048; }
static int player_identifier(int32_t slot, int16_t *identifier)
{
	*identifier = (int16_t)(0x8000 + slot * 3);
	return 1;
}

int main(int argc, char **argv)
{
	int iterations = argc > 1 ? atoi(argv[1]) : 200;
	static c_network_message_type_table kirk;
	static struct network_halo2_message_table ours;
	struct network_halo2_message_clocks clocks = { our_local, our_session };
	int type, types = 0;

	memset(&kirk, 0, sizeof(kirk));
	network_message_types_register_discovery(&kirk);
	network_message_types_register_connection(&kirk);
	network_message_types_register_join_and_host(&kirk);
	network_message_types_register_session_membership(&kirk);
	network_message_types_register_view_establishment(&kirk);
	network_message_types_register_test(&kirk);
	network_message_types_register_synchronous(&kirk);
	network_message_types_register_session_parameters(&kirk);
	network_message_types_register_game_results(&kirk);
	/* the tables the action decoder reads: 2048 objects, and players whose identifiers are 0x8000 and up */
	{
		static s_record_pool objects, players;
		static byte player_data[16 * sizeof(s_player_datum)];
		struct simulation_halo2_game game = { object_count, player_identifier };

		objects.maximum_count = 2048;
		players.maximum_count = 16;
		players.size = sizeof(s_player_datum);
		players.data = player_data;
		for (int slot = 0; slot < 16; slot++)
			((s_player_datum *)(player_data + slot * sizeof(s_player_datum)))->identifier = (short)(0x8000 + slot * 3);
		g_object_headers = &objects;
		g_player_records = &players;
		simulation_halo2_set_game(&game);
	}
	network_messages_halo2_register(&ours);
	network_messages_halo2_set_clocks(&clocks);

	for (type = 0; type < NETWORK_HALO2_MESSAGE_TYPE_COUNT; type++)
	{
		struct network_halo2_message_type const *mine = &ours.types[type];
		s_message_type const *theirs = &kirk.m_types[type];
		int i, encoded = 0, accepted = 0, decoded_random = 0, accepted_random = 0;

		if (!mine->initialized)
			continue;
		types++;
		if (!theirs->initialized || theirs->maximum_size != mine->maximum_size || theirs->minimum_size != mine->minimum_size ||
			strcmp(theirs->name, mine->name))
		{
			printf("FAIL %s: size %ld/%ld against Kirk's %s %ld/%ld\n", mine->name, (long)mine->minimum_size, (long)mine->maximum_size,
				theirs->initialized ? theirs->name : "(none)", (long)theirs->minimum_size, (long)theirs->maximum_size);
			failures++;
			continue;
		}
		for (i = 0; i < iterations; i++)
		{
			s_bitstream k;
			struct bitstream_halo2 o;
			int size = mine->maximum_size, j;
			int kirk_type = 0, kirk_size = 0;
			int32_t our_type = 0;
			bool kirk_ok;
			int our_ok;

			for (j = 0; j < size; j++)
				record[j] = (unsigned char)next();
			/* (some runs with small values, so the branches on NONE and zero are taken) */
			if (i % 3 == 0)
				for (j = 0; j < size; j++)
					record[j] = (next() % 4 == 0) ? 0xFF : (next() % 2 ? 0 : record[j] & 3);
			sanitize(type);
			/* (a variable-size message's size: its header and what follows) */
			if (mine->flags)
			{
				int32_t payload;

				memcpy(&payload, record + 4, 4);
				size = SIMULATION_HALO2_GAMESTATE_HEADER_SIZE + payload;
			}

			/* encode: Kirk's header and body, ours */
			memset(&k, 0, sizeof(k));
			stream_set_buffer(&k, kirk_bytes, CAPACITY);
			k.byte_alignment = 1;
			k.mode = _bitstream_mode_writing;
			memset(kirk_bytes, 0, CAPACITY);
			network_message_write_header(&k, type, size);
			theirs->encode(&k, size, record);
			memset(&o, 0, sizeof(o));
			bitstream_halo2_set_buffer(&o, our_bytes, CAPACITY);
			bitstream_halo2_begin_writing(&o, 1);
			network_messages_halo2_encode_sized(&ours, &o, type, size, record);
			if (k.bit_position != o.bit_position || memcmp(kirk_bytes, our_bytes, CAPACITY))
			{
				printf("FAIL %s: encoding %d differs (%ld bits against Kirk's %ld)\n", mine->name, i, (long)o.bit_position, (long)k.bit_position);
				failures++;
				break;
			}
			encoded++;

			/* decode what was written, both ways */
			{
				int bytes = (o.bit_position + 7) / 8;

				stream_set_buffer(&k, kirk_bytes, bytes);
				k.mode = _bitstream_mode_reading;
				memset(kirk_record, 0, RECORD);
				kirk_ok = network_message_read_header(&k, &kirk_type, &kirk, &kirk_size) &&
					theirs->decode(&k, kirk_size, kirk_record);
				bitstream_halo2_set_buffer(&o, our_bytes, bytes);
				o.mode = _bitstream_halo2_mode_reading;
				memset(our_record, 0, RECORD);
				our_ok = network_messages_halo2_decode(&ours, &o, &our_type, our_record, RECORD);
				if ((kirk_ok != 0) != (our_ok != 0) || memcmp(kirk_record, our_record, size) || k.bit_position != o.bit_position)
				{
					printf("FAIL %s: decoding %d differs (ours %d, Kirk's %d)\n", mine->name, i, our_ok, (int)kirk_ok);
					failures++;
					break;
				}
				accepted += our_ok != 0;
			}

			/* decode random bits after a good header, both ways */
			{
				int bytes = 3 + (int)(next() % 400);

				for (j = 0; j < bytes; j++)
					kirk_bytes[j] = our_bytes[j] = (unsigned char)next();
				memset(&k, 0, sizeof(k));
				stream_set_buffer(&k, kirk_bytes, bytes);
				k.mode = _bitstream_mode_writing;
				/* (the header: this type and its size, over the random bits' first 24) */
				kirk_bytes[0] = our_bytes[0] = (unsigned char)type;
				kirk_bytes[1] = our_bytes[1] = (unsigned char)size;
				kirk_bytes[2] = our_bytes[2] = (unsigned char)(size >> 8);
				stream_set_buffer(&k, kirk_bytes, bytes);
				k.mode = _bitstream_mode_reading;
				memset(kirk_record, 0, RECORD);
				kirk_ok = network_message_read_header(&k, &kirk_type, &kirk, &kirk_size) &&
					theirs->decode(&k, kirk_size, kirk_record);
				bitstream_halo2_set_buffer(&o, our_bytes, bytes);
				o.mode = _bitstream_halo2_mode_reading;
				memset(our_record, 0, RECORD);
				our_ok = network_messages_halo2_decode(&ours, &o, &our_type, our_record, RECORD);
				if ((kirk_ok != 0) != (our_ok != 0) || memcmp(kirk_record, our_record, size) || k.bit_position != o.bit_position)
				{
					printf("FAIL %s: random decoding %d differs (ours %d, Kirk's %d)\n", mine->name, i, our_ok, (int)kirk_ok);
					failures++;
					break;
				}
				decoded_random++;
				accepted_random += our_ok != 0;
			}
		}
		printf("type %2d %-20s size 0x%04x: %d encoded (%d decoded back), %d random decoded (%d accepted), Kirk's bytes\n", type, mine->name,
			(unsigned)mine->maximum_size, encoded, accepted, decoded_random, accepted_random);
	}

	/* a match's description (a matchmaking probe's reply, not a message): encoded, decoded, random bits decoded */
	{
		int round, agreed = 0, accepted = 0, size = (int)sizeof(s_session_description_payload);

		for (round = 0; round < iterations * 4; round++)
		{
			s_bitstream k;
			struct bitstream_halo2 o;
			int j, bytes;
			bool kirk_ok;
			int our_ok;

			for (j = 0; j < size; j++)
				record[j] = (round % 3 == 0) ? ((next() % 4 == 0) ? 0xFF : (next() % 2 ? 0 : next() & 3)) : (unsigned char)next();
			put32(0x88, (int)(next() % 17));
			memset(&k, 0, sizeof(k));
			memset(kirk_bytes, 0, CAPACITY);
			memset(our_bytes, 0, CAPACITY);
			stream_set_buffer(&k, kirk_bytes, CAPACITY);
			k.mode = _bitstream_mode_writing;
			matchmaking_session_encode(&k, (s_session_description_payload const *)record);
			bitstream_halo2_set_buffer(&o, our_bytes, CAPACITY);
			bitstream_halo2_begin_writing(&o, 1);
			network_messages_halo2_matchmaking_description_encode(&o, (struct network_halo2_matchmaking_description const *)record);
			if (k.bit_position != o.bit_position || memcmp(kirk_bytes, our_bytes, CAPACITY))
			{
				printf("FAIL matchmaking description: encoding %d differs\n", round);
				failures++;
				break;
			}
			/* what was written, then random bits */
			for (j = 0; j < 2; j++)
			{
				bytes = j ? 1 + (int)(next() % 80) : (o.bit_position + 7) / 8;
				if (j)
				{
					int b;

					for (b = 0; b < bytes; b++)
						kirk_bytes[b] = our_bytes[b] = (unsigned char)next();
				}
				memset(&k, 0, sizeof(k));
				stream_set_buffer(&k, kirk_bytes, bytes);
				k.mode = _bitstream_mode_reading;
				memset(kirk_record, 0, RECORD);
				kirk_ok = matchmaking_session_decode(&k, (s_session_description_payload *)kirk_record);
				bitstream_halo2_set_buffer(&o, our_bytes, bytes);
				o.mode = _bitstream_halo2_mode_reading;
				memset(our_record, 0, RECORD);
				our_ok = network_messages_halo2_matchmaking_description_decode(&o, (struct network_halo2_matchmaking_description *)our_record);
				if ((kirk_ok != 0) != (our_ok != 0) || memcmp(kirk_record, our_record, size) || k.bit_position != o.bit_position)
				{
					printf("FAIL matchmaking description: decoding %d.%d differs (ours %d, Kirk's %d)\n", round, j, our_ok, (int)kirk_ok);
					failures++;
					break;
				}
				accepted += our_ok != 0;
			}
			agreed++;
		}
		printf("matchmaking description: %d encoded and decoded (%d accepted), Kirk's bytes\n", agreed, accepted);
	}

	/* the raw stream: random writes of numbers, bits and buffers at every alignment, then the reads */
	{
		int round, before = failures;

		for (round = 0; round < iterations * 10; round++)
		{
			s_bitstream k;
			struct bitstream_halo2 o;
			int capacity = 1 + (int)(next() % 64), step;
			alignas(8) unsigned char source[64];

			memset(kirk_bytes, 0, CAPACITY);
			memset(our_bytes, 0, CAPACITY);
			memset(&k, 0, sizeof(k));
			stream_set_buffer(&k, kirk_bytes, capacity);
			k.mode = _bitstream_mode_writing;
			bitstream_halo2_set_buffer(&o, our_bytes, capacity);
			bitstream_halo2_begin_writing(&o, 1);
			for (step = 0; step < 12; step++)
			{
				int what = (int)(next() % 3), j;
				uint32_t value = next() | (next() << 16);
				int bits = 1 + (int)(next() % 32);

				for (j = 0; j < 64; j++)
					source[j] = (unsigned char)next();
				if (what == 0)
				{
					bitstream_write_number(&k, value & (bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1)), bits);
					bitstream_halo2_write_number(&o, value & (bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1)), bits);
				}
				else if (what == 1)
				{
					stream_write_bit(&k, value & 1);
					bitstream_halo2_write_bit(&o, value & 1);
				}
				else
				{
					bits = 1 + (int)(next() % 200);
					bitstream_write_buffer(&k, source, bits);
					bitstream_halo2_write_buffer(&o, source, bits);
				}
			}
			/* (Kirk's words may run past a buffer that isn't a whole number of words: only the capacity is compared) */
			if (k.bit_position != o.bit_position || memcmp(kirk_bytes, our_bytes, capacity))
			{
				printf("FAIL raw stream round %d: the writes differ\n", round);
				failures++;
				break;
			}
			stream_set_buffer(&k, kirk_bytes, capacity);
			bitstream_halo2_set_buffer(&o, our_bytes, capacity);
			for (step = 0; step < 12; step++)
			{
				int what = (int)(next() % 3);
				int bits = 1 + (int)(next() % 32);

				if (what == 0)
				{
					uint32_t kv = bitstream_read_number(&k, bits), ov = bitstream_halo2_read_number(&o, bits);
					if (kv != ov)
					{
						printf("  read_number(%d) at %ld of %d bytes: %08x against Kirk's %08x\n", bits, (long)o.bit_position - bits, capacity, ov, kv);
						failures++;
					}
				}
				else if (what == 1)
				{
					if ((bitstream_read_flag(&k) != 0) != (bitstream_halo2_read_flag(&o) != 0))
						failures++;
				}
				else
				{
					alignas(8) unsigned char a[72], b[72];

					memset(a, 0x5A, sizeof(a));
					memset(b, 0x5A, sizeof(b));
					bits = 1 + (int)(next() % 200);
					bitstream_read_buffer(&k, a, bits);
					bitstream_halo2_read_buffer(&o, b, bits);
					if (memcmp(a, b, (bits + 7) / 8 + 4 <= 72 ? (bits + 7) / 8 + 4 : 72))
					{
						printf("  read_buffer(%d) at %ld of %d bytes differs\n", bits, (long)o.bit_position - bits, capacity);
						failures++;
					}
				}
				if (k.bit_position != o.bit_position || (bitstream_has_failed(&k) != 0) != (bitstream_halo2_has_failed(&o) != 0))
				{
					printf("  position %ld/%ld failed %d/%d\n", (long)o.bit_position, (long)k.bit_position, bitstream_halo2_has_failed(&o), (int)bitstream_has_failed(&k));
					failures++;
				}
			}
			if (failures != before)
			{
				printf("FAIL raw stream round %d: the reads differ\n", round);
				break;
			}
		}
		printf("raw stream: %d rounds of writes and reads, Kirk's bytes\n", round);
	}
	printf("%d types, %d failures\n", types, failures);
	return failures ? 1 : 0;
}
