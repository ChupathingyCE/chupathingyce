/*
NETWORK_SESSION_PARAMETERS_HALO2.C

Halo 2's session settings (the parameters) as the host sends them: the
groups that changed since the version a peer has, or all of them, and a
peer's merge of them into its own copy.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/network/network_session_host_and_peers.cpp
(network_session_build_parameters_update, _merge_parameters_update,
_id_differs), matchmaking_progress.cpp (the progress setters).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "network_session_game_halo2.h"

#include <string.h>

#ifndef NONE
#define NONE -1
#endif

/* K e_matchmaking_progress, e_countdown_delay */
enum
{
	PROGRESS_NONE,
	PROGRESS_SEARCHING,
	PROGRESS_GATHERING,
	PROGRESS_WAITING_TO_START,
	PROGRESS_WAITING_FOR_MEMBERS,

	COUNTDOWN_DELAY_NONE = 0,
	COUNTDOWN_DELAY_BY_PLAYER,
	COUNTDOWN_DELAY_BY_MACHINES,
};

/* the stage's own fields of the progress, the rest zero (K the build's
copy and matchmaking_progress_set_*) */
static void progress_copy(struct network_halo2_matchmaking_progress *output, struct network_halo2_matchmaking_progress const *input)
{
	memset(output, 0, sizeof(*output));
	switch (input->kind)
	{
	case PROGRESS_SEARCHING:
		output->kind = input->kind;
		output->search_step = input->search_step;
		output->maximum_search_step = input->maximum_search_step;
		output->valid_result_count = input->valid_result_count;
		output->public_player_count = input->public_player_count;
		break;
	case PROGRESS_GATHERING:
		output->kind = input->kind;
		output->remaining_gather_time = input->remaining_gather_time;
		break;
	case PROGRESS_WAITING_TO_START:
		output->kind = input->kind;
		output->remaining_start_time = input->remaining_start_time;
		break;
	case PROGRESS_WAITING_FOR_MEMBERS:
		output->kind = input->kind;
		break;
	default:
		output->kind = PROGRESS_NONE;
		break;
	}
}

/* K network_session_build_parameters_update (@retail 0x609e0) */
void network_halo2_session_build_parameters_update(struct network_halo2_game_session const *session,
	struct network_halo2_parameters_snapshot const *current, struct network_halo2_parameters_snapshot const *previous,
	struct network_halo2_parameters_update *update)
{
	memset(update, 0, sizeof(*update));
	update->session_id = session->session_id;
	update->update_version = current->version;
	update->base_version = previous ? previous->version : NONE;
	/* a return to the same mode can still want a fresh acknowledgement */
	if (!previous || current->mode_change_count != previous->mode_change_count || current->mode != previous->mode)
	{
		update->has_mode_update = 1;
		update->mode = current->mode;
		update->mode_change_count = current->mode_change_count;
		update->requires_mode_acknowledgement = session->is_awaiting_mode_acks;
	}
	if (!previous || current->language != previous->language)
	{
		update->has_language = 1;
		update->language = current->language;
	}
	if (!previous || current->privacy != previous->privacy)
	{
		update->has_privacy = 1;
		update->privacy = current->privacy;
	}
	if (!previous || current->max_member_count != previous->max_member_count || current->max_player_count != previous->max_player_count)
	{
		update->has_capacity_limits = 1;
		update->max_member_count = current->max_member_count;
		update->max_player_count = current->max_player_count;
	}
	if (!previous || current->has_listing_id != previous->has_listing_id ||
		memcmp(current->listing_id, previous->listing_id, sizeof(current->listing_id)))
	{
		update->has_listing_update = 1;
		update->has_listing_id = current->has_listing_id;
		if (current->has_listing_id)
			memcpy(update->listing_id, current->listing_id, sizeof(update->listing_id));
	}
	if (!previous || current->party_purpose != previous->party_purpose)
	{
		update->has_party_purpose = 1;
		update->party_purpose = current->party_purpose;
	}
	if (!previous || current->is_end_requested != previous->is_end_requested)
	{
		update->has_end_request_update = 1;
		update->is_end_requested = current->is_end_requested;
	}
	if (!previous || current->hopper_index != previous->hopper_index)
	{
		update->has_hopper_update = 1;
		update->hopper_index = current->hopper_index;
	}
	if (!previous || current->is_matchmaking_stop_requested != previous->is_matchmaking_stop_requested)
	{
		update->has_stop_request_update = 1;
		update->is_matchmaking_stop_requested = current->is_matchmaking_stop_requested;
	}
	if (!previous || current->lobby_status_code != previous->lobby_status_code)
	{
		update->has_lobby_status_update = 1;
		update->lobby_status_code = current->lobby_status_code;
	}
	if (!previous || memcmp(&current->progress, &previous->progress, sizeof(current->progress)))
	{
		update->has_matchmaking_progress = 1;
		progress_copy(&update->progress, &current->progress);
		update->progress.kind = current->progress.kind;
	}
	if (!previous || current->has_roster_summary != previous->has_roster_summary ||
		memcmp(&current->roster_summary, &previous->roster_summary, sizeof(current->roster_summary)))
	{
		update->has_summary_update = 1;
		update->has_roster_summary = current->has_roster_summary;
		update->roster_summary = current->roster_summary;
	}
	if (!previous || current->has_round_id != previous->has_round_id || memcmp(current->round_id, previous->round_id, sizeof(current->round_id)))
	{
		update->has_round_update = 1;
		update->has_round_id = current->has_round_id;
		memcpy(update->round_id, current->round_id, sizeof(update->round_id));
	}
	if (!previous || current->campaign_id != previous->campaign_id || current->map_id != previous->map_id ||
		strncmp(current->scenario_path, previous->scenario_path, sizeof(current->scenario_path)))
	{
		update->has_map_update = 1;
		update->campaign_id = current->campaign_id;
		update->map_id = current->map_id;
		strncpy(update->scenario_path, current->scenario_path, sizeof(update->scenario_path));
		update->scenario_path[sizeof(update->scenario_path) - 1] = 0;
	}
	if (!previous || current->game_id_low != previous->game_id_low || current->game_id_high != previous->game_id_high)
	{
		update->has_game_id = 1;
		memcpy(update->game_id, &current->game_id_low, sizeof(current->game_id_low));
		memcpy(update->game_id + sizeof(current->game_id_low), &current->game_id_high, sizeof(current->game_id_high));
	}
	if (!previous || current->initial_random_state != previous->initial_random_state)
	{
		update->has_initial_random_state = 1;
		update->initial_random_state = current->initial_random_state;
	}
	if (!previous || current->simulation_kind != previous->simulation_kind)
	{
		update->has_simulation_kind = 1;
		update->simulation_kind = current->simulation_kind;
	}
	if (!previous || memcmp(&current->multiplayer_rules, &previous->multiplayer_rules, sizeof(current->multiplayer_rules)))
	{
		update->has_multiplayer_rules = 1;
		update->multiplayer_rules = current->multiplayer_rules;
	}
	if (!previous || memcmp(current->replicated_name, previous->replicated_name, sizeof(current->replicated_name)))
	{
		update->has_name = 1;
		memcpy(update->replicated_name, current->replicated_name, sizeof(update->replicated_name));
		update->replicated_name[NETWORK_HALO2_REPLICATED_NAME_LENGTH - 1] = 0;
	}
	/* the game roster sent or cleared (it keeps the players who have left) */
	if (!previous || current->has_game_roster != previous->has_game_roster ||
		memcmp(&current->game_machines, &previous->game_machines, sizeof(current->game_machines)) ||
		memcmp(current->game_players, previous->game_players, sizeof(current->game_players)))
	{
		update->has_roster_update = 1;
		update->has_game_roster = current->has_game_roster;
		update->game_machines = current->game_machines;
		memcpy(update->game_players, current->game_players, sizeof(update->game_players));
	}
	if (!previous || current->leader_is_editing != previous->leader_is_editing)
	{
		update->has_editing_status = 1;
		update->leader_is_editing = current->leader_is_editing;
	}
	if (!previous || current->selected_difficulty != previous->selected_difficulty)
	{
		update->has_difficulty_update = 1;
		update->selected_difficulty = current->selected_difficulty;
	}
	if (!previous || current->is_countdown_active != previous->is_countdown_active || current->countdown_time != previous->countdown_time ||
		current->countdown_mode != previous->countdown_mode || current->countdown_time_at_delay != previous->countdown_time_at_delay ||
		memcmp(current->delaying_player_id, previous->delaying_player_id, sizeof(current->delaying_player_id)))
	{
		update->has_countdown_update = 1;
		update->is_countdown_active = current->is_countdown_active;
		update->countdown_time = current->countdown_time;
		update->countdown_mode = current->countdown_mode;
		update->countdown_time_at_delay = current->countdown_time_at_delay;
		memcpy(update->delaying_player_id, current->delaying_player_id, sizeof(update->delaying_player_id));
	}
	if (!previous || current->has_join_destination != previous->has_join_destination ||
		memcmp(&current->join_destination, &previous->join_destination, sizeof(current->join_destination)))
	{
		update->has_destination_update = 1;
		update->has_join_destination = current->has_join_destination;
		update->join_destination = current->join_destination;
	}
	if (!previous || current->voice_relay_index != previous->voice_relay_index)
	{
		update->has_voice_relay_update = 1;
		update->voice_relay_index = current->voice_relay_index;
	}
}

/* K network_session_id_differs (@retail 0x5b110): a destination that isn't this session */
static int session_id_differs(struct network_halo2_game_session const *session, struct network_halo2_join_destination const *destination)
{
	return memcmp(destination->session_id, &session->session_id, sizeof(destination->session_id)) != 0;
}

/* K network_session_merge_parameters_update (@retail 0x5d5a0) */
int network_halo2_session_merge_parameters_update(struct network_halo2_game_session const *session,
	struct network_halo2_parameters_update const *update, struct network_halo2_parameters_snapshot *output)
{
	int valid = 1;

	*output = session->parameters;
	if (update->base_version != NONE && update->base_version != session->parameters.version)
		return 0;
	output->version = update->update_version;
	/* the mode's time starts at this machine when the change arrives */
	if (update->has_mode_update)
	{
		output->mode = update->mode;
		output->mode_change_count = update->mode_change_count;
		output->mode_start_time = network_halo2_clock_now();
	}
	if (update->has_language)
		output->language = update->language;
	if (update->has_privacy)
		output->privacy = update->privacy;
	if (update->has_capacity_limits)
	{
		output->max_member_count = update->max_member_count;
		output->max_player_count = update->max_player_count;
	}
	if (update->has_listing_update)
	{
		output->has_listing_id = update->has_listing_id;
		if (update->has_listing_id)
			memcpy(output->listing_id, update->listing_id, sizeof(output->listing_id));
	}
	if (update->has_party_purpose)
		output->party_purpose = update->party_purpose;
	if (update->has_end_request_update)
		output->is_end_requested = update->is_end_requested;
	if (update->has_hopper_update)
		output->hopper_index = update->hopper_index;
	if (update->has_stop_request_update)
		output->is_matchmaking_stop_requested = update->is_matchmaking_stop_requested;
	if (update->has_lobby_status_update)
		output->lobby_status_code = update->lobby_status_code;
	if (update->has_matchmaking_progress)
		progress_copy(&output->progress, &update->progress);
	/* each player of a summary in a party listed, the levels and ratings absent or in range */
	if (update->has_summary_update)
	{
		if (!update->has_roster_summary)
		{
			output->has_roster_summary = 0;
			memset(&output->roster_summary, 0, sizeof(output->roster_summary));
		}
		else if (network_messages_halo2_session_summary_valid(&update->roster_summary))
		{
			output->has_roster_summary = 1;
			output->roster_summary = update->roster_summary;
		}
		else
			valid = 0;
	}
	if (update->has_round_update)
	{
		output->has_round_id = update->has_round_id;
		if (!update->has_round_id)
			memset(output->round_id, 0, sizeof(output->round_id));
		else
			memcpy(output->round_id, update->round_id, sizeof(output->round_id));
	}
	if (update->has_map_update)
	{
		output->campaign_id = update->campaign_id;
		output->map_id = update->map_id;
		strncpy(output->scenario_path, update->scenario_path, sizeof(output->scenario_path));
		output->scenario_path[sizeof(output->scenario_path) - 1] = 0;
	}
	if (update->has_game_id)
	{
		memcpy(&output->game_id_low, update->game_id, sizeof(output->game_id_low));
		memcpy(&output->game_id_high, update->game_id + sizeof(output->game_id_low), sizeof(output->game_id_high));
	}
	if (update->has_initial_random_state)
		output->initial_random_state = update->initial_random_state;
	if (update->has_simulation_kind)
		output->simulation_kind = update->simulation_kind;
	if (update->has_multiplayer_rules)
		output->multiplayer_rules = update->multiplayer_rules;
	if (update->has_name)
	{
		memcpy(output->replicated_name, update->replicated_name, sizeof(output->replicated_name));
		output->replicated_name[NETWORK_HALO2_REPLICATED_NAME_LENGTH - 1] = 0;
	}
	/* the whole game roster replaced, even when the host has cleared it */
	if (update->has_roster_update)
	{
		output->has_game_roster = update->has_game_roster;
		output->game_machines = update->game_machines;
		memcpy(output->game_players, update->game_players, sizeof(output->game_players));
	}
	if (update->has_editing_status)
		output->leader_is_editing = update->leader_is_editing;
	if (update->has_difficulty_update)
		output->selected_difficulty = update->selected_difficulty;
	/* a player's delay carries the player and the time; the machines' delay the time alone */
	if (update->has_countdown_update)
	{
		output->is_countdown_active = update->is_countdown_active;
		output->countdown_time = update->countdown_time;
		output->countdown_mode = update->countdown_mode;
		if (update->countdown_mode == COUNTDOWN_DELAY_BY_PLAYER)
		{
			output->countdown_time_at_delay = update->countdown_time_at_delay;
			memcpy(output->delaying_player_id, update->delaying_player_id, sizeof(output->delaying_player_id));
		}
		else
		{
			output->countdown_time_at_delay = update->countdown_mode == COUNTDOWN_DELAY_BY_MACHINES ? update->countdown_time_at_delay : NONE;
			memset(output->delaying_player_id, 0, sizeof(output->delaying_player_id));
		}
	}
	/* a destination back to this same session refused */
	if (update->has_destination_update)
	{
		if (!update->has_join_destination)
		{
			output->has_join_destination = 0;
			memset(&output->join_destination, 0, sizeof(output->join_destination));
		}
		else if (session_id_differs(session, &update->join_destination))
		{
			output->has_join_destination = 1;
			output->join_destination = update->join_destination;
		}
		else
			valid = 0;
	}
	if (update->has_voice_relay_update)
		output->voice_relay_index = update->voice_relay_index;
	return valid;
}

#endif
