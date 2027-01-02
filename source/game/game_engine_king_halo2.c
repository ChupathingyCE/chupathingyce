/*
GAME_ENGINE_KING_HALO2.C

Halo 2's King of the Hill (game_engine_halo2_types.h): a hill outlined by
the map's markers; a point a second to each player inside it.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/hill_game_engine.cpp, K/src/game_rules/hill_and_territories.cpp,
K/include/game_rules/hill_polygon_and_scoring.h; each function cites its
original.

The events (the opening, control and contest changes, the move), the
kills of and from the hill and the points-to-win announcement are here.
What isn't here yet, each where Kirk has it: the holder's record (K
game_results_record_objective_holder), the hill's HUD marker and its colors
(K draw_player_hud, hill_marker, hill_color), the ring (K
draw_objective_markers, hill_queue_ring, hill_on_ring_pass) and the
distributed mode updates (K initialize_mode_state, build_mode_update,
apply_mode_update: a distributed client keeps its timers at zero and waits
for the host's occupants).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_engine_events_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "game/game_results_halo2.h"
#include "game/game_engine_halo2.h"
#include "game/player_spawn_influences_halo2.h"
#include "game/players_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "../../port/common/halo2/definitions/scenario_definitions_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h"

/* K k_hill_ring_height (hill_and_territories.cpp) */
#define HILL_HALO2_RING_HEIGHT 0.8f

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	HILL_HALO2_COUNT = 8,                 /* K k_hill_count */
	HILL_HALO2_INITIAL_INDEX = 0,         /* K k_initial_hill_index */
	HILL_HALO2_FIRST_MARKER_TYPE = 11,    /* K k_hill_first_marker_type */
	HILL_HALO2_LAST_MARKER_TYPE = 18,     /* K k_hill_last_marker_type */
	HILL_HALO2_MINIMUM_MARKERS = 4,       /* K k_hill_minimum_markers */
	HILL_HALO2_MAXIMUM_MARKERS = 16,      /* K k_hill_maximum_markers */
	HILL_HALO2_MAXIMUM_SEGMENTS = 8,      /* K k_hill_maximum_segments */
	HILL_HALO2_MAXIMUM_HEIGHT_MARKERS = 8, /* K k_hill_maximum_height_markers */
	HILL_HALO2_MARKERS_PER_SEGMENT = 2,   /* K k_hill_markers_per_segment */
	HILL_HALO2_POLYGON_VERTEX_COUNT = 32, /* K k_hill_polygon_vertex_count */
	HILL_HALO2_COLOR_COUNT = 4,           /* K k_hill_color_count */
	HILL_HALO2_TEAM_LIMIT = 8,            /* K k_variant_team_limit */
	HILL_HALO2_PLAYER_LIMIT = 16,         /* K k_variant_player_limit */
	HILL_HALO2_PLAYER_SLOT_MASK = 0xFF,   /* K k_hill_player_slot_mask */

	/* K e_hill_marker_role: the marker number */
	_hill_halo2_marker_outline = 0,
	_hill_halo2_marker_height_bound = 1,

	/* K globals.h hill_traits (the variant's King flags) */
	HILL_HALO2_UNCONTESTED_SCORING_FLAG = 1 << 0,
	HILL_HALO2_TEAM_ALL_OCCUPANTS_SCORE_FLAG = 1 << 1,
	HILL_HALO2_EXTRA_DAMAGE_FLAG = 1 << 2,
	HILL_HALO2_DAMAGE_RESISTANCE_FLAG = 1 << 3,
	HILL_HALO2_CAMOUFLAGE_FLAG = 1 << 4,

	/* K player_spawn_influences.h e_spawn_influence_type */
	_hill_halo2_spawn_added_second = 7,
	_hill_halo2_spawn_added_first = 8,
};

#define HILL_HALO2_CROSSING_TEST_LENGTH 100.0f   /* K k_hill_crossing_test_length */
#define HILL_HALO2_CROSSING_EPSILON 1e-4f        /* K k_hill_crossing_epsilon */
#define HILL_HALO2_HEIGHT_PADDING_BELOW 0.1f     /* K k_hill_height_padding_below */
#define HILL_HALO2_HEIGHT_PADDING_ABOVE 0.8f     /* K k_hill_height_padding_above */

/* ---------- structures */

/* K s_hill_polygon (hill_polygon_and_scoring.h): marker pairs make a closed
spline, sampled at 32 points for the scoring test */
struct hill_halo2_polygon
{
	long ids[HILL_HALO2_MAXIMUM_MARKERS];
	long steps[HILL_HALO2_MAXIMUM_SEGMENTS];
	long count;
	real_point2d vertices[HILL_HALO2_POLYGON_VERTEX_COUNT];
	real_point3d center;
	real radius;
	real z_min;
	real z_max;
	real perimeter;
};
typedef char hill_halo2_polygon_check[offsetof(struct hill_halo2_polygon, center) == 0x164 ? 1 : -1];

/* K s_hill_state (hill_and_territories.cpp), in the match state's game
type state */
struct hill_halo2_state
{
	struct hill_halo2_polygon polygon;
	long team_timers[HILL_HALO2_TEAM_LIMIT];
	long hill_index;
	long time_to_move;
	unsigned short occupant_mask;
	unsigned char unknown1aa[2];
	real_point3d colors[HILL_HALO2_COLOR_COUNT];
};
typedef char hill_halo2_state_check[sizeof(struct hill_halo2_state) == 0x1DC &&
	offsetof(struct hill_halo2_state, hill_index) == 0x1A0 &&
	offsetof(struct hill_halo2_state, occupant_mask) == 0x1A8 &&
	offsetof(struct hill_halo2_state, colors) == 0x1AC ? 1 : -1];

/* ---------- globals */

/* K g_hill_available_count, g_hill_available_indices: the map's hills, each once */
static short hill_halo2_available_count;
static short hill_halo2_available_indices[HILL_HALO2_COUNT];

/* ---------- private code */

static struct hill_halo2_state *hill_halo2_state(
	void)
{
	return (struct hill_halo2_state *)game_engine_halo2_match_state()->game_type_state;
}

static boolean hill_halo2_polygon_is_valid(
	struct hill_halo2_polygon const *polygon)
{
	return polygon->count >= HILL_HALO2_MINIMUM_MARKERS && !(polygon->count & 1);
}

static unsigned long hill_halo2_king_flags(
	void)
{
	return game_engine_halo2_variant()->settings.king.flags;
}

static long hill_halo2_move_seconds(
	void)
{
	return game_engine_halo2_variant()->settings.king.mode_parameter;
}

static boolean hill_halo2_finish_countdown_started(
	void)
{
	struct main_halo2_current_game const *game = main_halo2_current_game();

	return game && game->finish_countdown_started;
}

/* K player_iterator_next_with_unit (player_queries.cpp): every record with
a unit, those who left included */
static long hill_halo2_next_player_with_unit(
	long index)
{
	while ((index = game_engine_halo2_next_player(index, TRUE)) != NONE)
	{
		if (player_halo2_get(index)->unit_index != NONE)
			break;
	}
	return index;
}

/* K hill_is_team_game (hill_and_territories.cpp) */
static boolean hill_halo2_is_team_game(
	void)
{
	return game_engine_halo2_is_team_variant();
}

/* K hill_choose_next (hill_game_engine.cpp @retail 0x2bd0b0): a hill other
than the excluded one, from a random slot, or NONE */
static long hill_halo2_choose_next(
	long excluded_hill)
{
	unsigned int *seed = main_halo2_deterministic_seed();
	long result = NONE;
	short first_slot, offset;

	/* (K: the count read after the seed advances) */
	first_slot = (short)(((long)main_halo2_random(seed) * hill_halo2_available_count) >> 16);
	for (offset = 0; offset < hill_halo2_available_count; offset++)
	{
		short slot = (short)((first_slot + offset) % hill_halo2_available_count);

		if (excluded_hill != hill_halo2_available_indices[slot])
		{
			result = hill_halo2_available_indices[slot];
			break;
		}
	}
	return result;
}

/* K hill_reset_colors (hill_and_territories.cpp @retail 0x2bd960) */
static void hill_halo2_reset_colors(
	void)
{
	struct hill_halo2_state *state = hill_halo2_state();
	long i;

	for (i = 0; i < HILL_HALO2_COLOR_COUNT; i++)
	{
		state->colors[i].x = 1.0f;
		state->colors[i].y = 1.0f;
		state->colors[i].z = 1.0f;
	}
}

/* K hill_spline_get_positions (@retail 0x2bdd20) */
static void hill_halo2_spline_get_positions(
	struct hill_halo2_polygon const *spline,
	real_point3d *points)
{
	long i;

	for (i = 0; i < spline->count; i++)
	{
		struct scenario_marker_halo2 const *marker = game_engine_halo2_marker_get(spline->ids[i]);

		if (marker)
			points[i] = marker->position;
		else
			points[i].x = points[i].y = points[i].z = 0.0f;
	}
}

/* K hill_spline_get_controls (@retail 0x2bdd70): a segment's four control
points, the ends halfway to the neighboring pairs */
static void hill_halo2_spline_get_controls(
	struct hill_halo2_polygon const *spline,
	real_point3d const *points,
	long segment_index,
	real_point3d *out)
{
	long start = segment_index * HILL_HALO2_MARKERS_PER_SEGMENT;
	long previous = start - 1;
	long second = start + 1;
	long next = start + HILL_HALO2_MARKERS_PER_SEGMENT;

	if (previous < 0)
		previous += spline->count;
	if (next >= spline->count)
		next -= spline->count;
	out[0].x = (points[start].x + points[previous].x) * 0.5f;
	out[0].y = (points[start].y + points[previous].y) * 0.5f;
	out[0].z = (points[start].z + points[previous].z) * 0.5f;
	out[1] = points[start];
	out[2] = points[second];
	out[3].x = (points[next].x + points[second].x) * 0.5f;
	out[3].y = (points[next].y + points[second].y) * 0.5f;
	out[3].z = (points[next].z + points[second].z) * 0.5f;
}

/* K hill_spline_evaluate_cubic (@retail 0x2bde90): the Bezier segment */
static void hill_halo2_spline_evaluate_cubic(
	real fraction,
	real_point3d const *points,
	real_point3d *out)
{
	static real const basis[4][4] =
	{
		{ -1.0f, 3.0f, -3.0f, 1.0f },
		{ 3.0f, -6.0f, 3.0f, 0.0f },
		{ -3.0f, 3.0f, 0.0f, 0.0f },
		{ 1.0f, 0.0f, 0.0f, 0.0f },
	};
	real cubed = fraction * fraction * fraction;
	real squared = fraction * fraction;
	real weights[4];
	long i;

	for (i = 0; i < 4; i++)
		weights[i] = basis[i][0] * cubed + basis[i][1] * squared + basis[i][2] * fraction + basis[i][3];
	out->x = points[0].x * weights[0] + points[1].x * weights[1] + points[2].x * weights[2] + points[3].x * weights[3];
	out->y = points[0].y * weights[0] + points[1].y * weights[1] + points[2].y * weights[2] + points[3].y * weights[3];
	out->z = points[0].z * weights[0] + points[1].z * weights[1] + points[2].z * weights[2] + points[3].z * weights[3];
}

/* K hill_build_polygon (@retail 0x2be050): the outline sampled, the
perimeter, the center (the markers' mean), the radius and the heights */
static void hill_halo2_build_polygon(
	struct hill_halo2_polygon *hill,
	long hill_index)
{
	real_point3d points[HILL_HALO2_MAXIMUM_MARKERS];
	real_point3d control[4];
	real_point3d point;
	long marker_ids[HILL_HALO2_MAXIMUM_HEIGHT_MARKERS];
	long segment_count = hill->count / HILL_HALO2_MARKERS_PER_SEGMENT;
	long vertex = 0;
	long i, count;
	real scale;

	hill_halo2_spline_get_positions(hill, points);
	for (i = 0; i < segment_count; i++)
	{
		long steps = hill->steps[i], j;

		hill_halo2_spline_get_controls(hill, points, i, control);
		for (j = 0; j < steps; j++)
		{
			hill_halo2_spline_evaluate_cubic((real)j / (real)steps, control, &point);
			hill->vertices[vertex].x = point.x;
			hill->vertices[vertex].y = point.y;
			vertex++;
		}
	}
	hill->perimeter = 0.0f;
	for (i = 0; i < HILL_HALO2_POLYGON_VERTEX_COUNT; i++)
	{
		long previous = i ? i - 1 : HILL_HALO2_POLYGON_VERTEX_COUNT - 1;
		real dx = hill->vertices[previous].x - hill->vertices[i].x;
		real dy = hill->vertices[previous].y - hill->vertices[i].y;

		hill->perimeter += (real)sqrt(dy * dy + dx * dx);
	}
	count = hill->count;
	hill->center.x = hill->center.y = hill->center.z = 0.0f;
	for (i = 0; i < count; i++)
	{
		hill->center.x = points[i].x + hill->center.x;
		hill->center.y = points[i].y + hill->center.y;
		hill->center.z = points[i].z + hill->center.z;
	}
	scale = 1.0f / (real)count;
	hill->center.x *= scale;
	hill->center.y *= scale;
	hill->center.z *= scale;
	hill->radius = 0.0f;
	for (i = 0; i < count; i++)
	{
		real dx = points[i].x - hill->center.x;
		real dy = points[i].y - hill->center.y;
		real distance_squared = dy * dy + dx * dx;

		hill->radius = hill->radius > distance_squared ? hill->radius : distance_squared;
	}
	hill->radius = (real)sqrt(hill->radius);
	hill->z_min = hill->center.z;
	hill->z_max = hill->center.z;
	for (i = 0; i < count; i++)
	{
		if (hill->z_min > points[i].z)
			hill->z_min = points[i].z;
		if (!(hill->z_max > points[i].z))
			hill->z_max = points[i].z;
	}
	/* up to eight height markers widen only the heights */
	count = game_engine_halo2_marker_find_matching((short)(hill_index + HILL_HALO2_FIRST_MARKER_TYPE), NONE,
		_hill_halo2_marker_height_bound, HILL_HALO2_MAXIMUM_HEIGHT_MARKERS, marker_ids);
	for (i = 0; i < count; i++)
	{
		struct scenario_marker_halo2 const *marker = game_engine_halo2_marker_get(marker_ids[i]);

		if (!marker)
			continue;
		hill->z_min = hill->z_min > marker->position.z ? marker->position.z : hill->z_min;
		hill->z_max = hill->z_max > marker->position.z ? hill->z_max : marker->position.z;
	}
	hill->z_min -= HILL_HALO2_HEIGHT_PADDING_BELOW;
	hill->z_max += HILL_HALO2_HEIGHT_PADDING_ABOVE;
}

/* K s_hill_polygon::hill_set (@retail 0x2bdc70): the outline from the
hill's marker pairs (an unpaired marker dropped); fewer than four leave the
old count, and NONE clears it */
static void hill_halo2_set(
	struct hill_halo2_polygon *polygon,
	long hill_index)
{
	if (hill_index != NONE)
	{
		long count = game_engine_halo2_marker_find_matching((short)(hill_index + HILL_HALO2_FIRST_MARKER_TYPE), NONE,
			_hill_halo2_marker_outline, HILL_HALO2_MAXIMUM_MARKERS, polygon->ids);

		if (count >= HILL_HALO2_MINIMUM_MARKERS)
		{
			long segment_count, i;

			count -= count & 1;
			polygon->count = count;
			segment_count = count / HILL_HALO2_MARKERS_PER_SEGMENT;
			for (i = 0; i < segment_count; i++)
			{
				polygon->steps[i] = (i + 1) * HILL_HALO2_POLYGON_VERTEX_COUNT / segment_count -
					i * HILL_HALO2_POLYGON_VERTEX_COUNT / segment_count;
			}
		}
		if (hill_halo2_polygon_is_valid(polygon))
			hill_halo2_build_polygon(polygon, hill_index);
	}
	else
	{
		polygon->count = 0;
	}
}

/* K hill_has_player_in_bounds (@retail 0x2be880): within the heights and
the radius, a 100-unit segment along +x crosses the outline an odd number
of times */
static boolean hill_halo2_has_player_in_bounds(
	long player_index,
	struct hill_halo2_polygon const *polygon)
{
	struct player_halo2 const *player;
	real_point3d position;
	real dx, dy;
	long crossings = 0, vertex;

	if (player_index == NONE || !hill_halo2_polygon_is_valid(polygon))
		return FALSE;
	player = player_halo2_get(player_index);
	if (!player || player->unit_index == NONE)
		return FALSE;
	object_halo2_world_position(player->unit_index, &position);
	if (!(position.z >= polygon->z_min && polygon->z_max >= position.z))
		return FALSE;
	dx = polygon->center.x - position.x;
	dy = polygon->center.y - position.y;
	if (!(dx * dx + dy * dy < polygon->radius * polygon->radius))
		return FALSE;
	for (vertex = 0; vertex < HILL_HALO2_POLYGON_VERTEX_COUNT; vertex++)
	{
		long previous = vertex ? vertex - 1 : HILL_HALO2_POLYGON_VERTEX_COUNT - 1;
		real_point2d const *a = &polygon->vertices[previous];
		real_point2d const *b = &polygon->vertices[vertex];
		real determinant = (b->y - a->y) * -HILL_HALO2_CROSSING_TEST_LENGTH;

		if (fabs(determinant) > HILL_HALO2_CROSSING_EPSILON)
		{
			real start_y = a->y - position.y;
			real inverse = 1.0f / determinant;
			real edge_fraction = start_y * HILL_HALO2_CROSSING_TEST_LENGTH * inverse;
			real ray_fraction = ((b->x - a->x) * start_y - (b->y - a->y) * (a->x - position.x)) * inverse;

			if (edge_fraction >= 0.0f && edge_fraction < 1.0f && ray_fraction >= 0.0f && ray_fraction < 1.0f)
				crossings++;
		}
	}
	return crossings & 1;
}

/* a point, and the points left to win if the score moved (K
hill_update_scores) */
static void hill_halo2_award_point(
	long player_index)
{
	long score = game_engine_halo2_get_player_score(player_index);
	long updated;

	game_engine_halo2_add_player_score(1, player_index);
	updated = game_engine_halo2_get_player_score(player_index);
	if (score != updated)
		game_engine_halo2_announce_points_to_win(player_index, updated);
}

/* the first occupant on one of the teams (K hill_announce_control_change) */
static long hill_halo2_first_occupant_of(
	unsigned long teams)
{
	long index;

	for (index = hill_halo2_next_player_with_unit(NONE); index != NONE; index = hill_halo2_next_player_with_unit(index))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		short team = game_engine_halo2_player_team(player);

		if (player->ticks_in_hill && team != NONE && (teams & (1UL << team)))
			return index;
	}
	return NONE;
}

/* K hill_get_team_mask (hill_game_engine.cpp @retail 0x2bd330): the teams
of the records in the mask, with a unit or not */
static unsigned long hill_halo2_team_mask(
	unsigned long players)
{
	unsigned long teams = 0;
	long index;

	for (index = game_engine_halo2_next_player(NONE, TRUE); index != NONE; index = game_engine_halo2_next_player(index, TRUE))
	{
		short team = game_engine_halo2_player_team(player_halo2_get(index));

		if ((players & (1UL << (index & HILL_HALO2_PLAYER_SLOT_MASK))) && team != NONE)
			teams |= 1UL << team;
	}
	return teams;
}

/* K hill_announce_control_change (hill_game_engine.cpp @retail 0x2bd460):
sole control of the hill, or a change from sole control to a contest */
static void hill_halo2_announce_control_change(
	unsigned long before_players,
	unsigned long after_players)
{
	unsigned long before_teams = hill_halo2_team_mask(before_players) & 0xFFFF;
	unsigned long after_teams = hill_halo2_team_mask(after_players) & 0xFFFF;
	struct game_engine_event_halo2 event;
	long player_index;

	if (before_teams == after_teams || !after_teams)
		return;
	if (!((after_teams - 1) & after_teams))
	{
		player_index = hill_halo2_first_occupant_of(after_teams);
		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_king_of_the_hill,
			hill_halo2_is_team_game() ? _hill_event_halo2_team_controlled : _hill_event_halo2_controlled);
		if (player_index != NONE)
			game_engine_event_halo2_set_cause_player(&event, player_index);
		game_engine_event_halo2_send(&event);
	}
	/* a contest only when one team held it; a team that just left isn't named */
	if (((after_teams - 1) & after_teams) && before_teams && !((before_teams - 1) & before_teams) &&
		(before_teams ^ after_teams))
	{
		player_index = hill_halo2_first_occupant_of(before_teams ^ after_teams);
		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_king_of_the_hill,
			hill_halo2_is_team_game() ? _hill_event_halo2_team_contested : _hill_event_halo2_contested);
		if (player_index != NONE)
			game_engine_event_halo2_set_cause_player(&event, player_index);
		game_engine_event_halo2_send(&event);
	}
}

/* K hill_update_scores (@retail 0x2beee0): a point at each whole second
of an occupant's timer (a team's, in team games); uncontested scoring holds
an empty or contested hill */
static void hill_halo2_update_scores(
	void)
{
	struct hill_halo2_state *state = hill_halo2_state();
	long ticks_per_second = game_engine_halo2_ticks_per_second();
	unsigned long king_flags = hill_halo2_king_flags();
	long players = 0, teams = 0;
	long index;

	for (index = hill_halo2_next_player_with_unit(NONE); index != NONE; index = hill_halo2_next_player_with_unit(index))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		short team = game_engine_halo2_player_team(player);

		if (player->ticks_in_hill)
		{
			players |= 1L << (index & HILL_HALO2_PLAYER_SLOT_MASK);
			if (hill_halo2_is_team_game() && team != NONE)
				teams |= 1L << team;
		}
	}
	if (king_flags & HILL_HALO2_UNCONTESTED_SCORING_FLAG)
	{
		long mask = hill_halo2_is_team_game() ? teams : players;

		if (!mask || ((mask - 1) & mask))
			return;
	}
	if (!game_engine_halo2_is_round_active() || ticks_per_second <= 0)
		return;
	if (hill_halo2_is_team_game())
	{
		long team;

		for (team = 0; team < HILL_HALO2_TEAM_LIMIT; team++)
		{
			if (teams & (1L << team))
				state->team_timers[team]++;
			else
				state->team_timers[team] = 0;
		}
		for (team = 0; team < HILL_HALO2_TEAM_LIMIT; team++)
		{
			long last_selected = NONE;
			long member;

			if (!(teams & (1L << team)) || state->team_timers[team] % ticks_per_second)
				continue;
			for (member = hill_halo2_next_player_with_unit(NONE); member != NONE;
				member = hill_halo2_next_player_with_unit(member))
			{
				struct player_halo2 const *player = player_halo2_get(member);
				boolean award = TRUE;

				if (game_engine_halo2_player_team(player) != team || !player->ticks_in_hill)
					continue;
				/* one award: the longest stay, the higher slot on a tie */
				if (!(king_flags & HILL_HALO2_TEAM_ALL_OCCUPANTS_SCORE_FLAG))
				{
					long other;

					for (other = hill_halo2_next_player_with_unit(NONE); other != NONE;
						other = hill_halo2_next_player_with_unit(other))
					{
						struct player_halo2 const *rival = player_halo2_get(other);

						if (other != member && game_engine_halo2_player_team(rival) == game_engine_halo2_player_team(player) &&
							rival->ticks_in_hill &&
							(rival->ticks_in_hill > player->ticks_in_hill ||
							(rival->ticks_in_hill == player->ticks_in_hill &&
							(member & HILL_HALO2_PLAYER_SLOT_MASK) < (other & HILL_HALO2_PLAYER_SLOT_MASK))))
						{
							award = FALSE;
						}
					}
				}
				if (award)
				{
					hill_halo2_award_point(member);
					last_selected = member;
				}
			}
			/* only the last chosen restarts at one tick */
			if (last_selected != NONE)
				player_halo2_get(last_selected)->ticks_in_hill = 1;
		}
	}
	else
	{
		for (index = hill_halo2_next_player_with_unit(NONE); index != NONE; index = hill_halo2_next_player_with_unit(index))
		{
			struct player_halo2 const *player = player_halo2_get(index);

			/* K hill_and_territories.cpp:2098: the holder in the game results
			(only here, in a free-for-all hill) */
			if (player->ticks_in_hill && player->ticks_in_hill % ticks_per_second == 0)
			{
				game_results_halo2_record_objective_holder(index, _game_results_halo2_objective_hill, NONE);
				hill_halo2_award_point(index);
			}
		}
	}
}

/* ---------- the game type (K c_hill_game_engine) */

/* K c_hill_game_engine::set_up_for_map (hill_game_engine.cpp @retail
0x2bd140): the state cleared, the map's hills listed once each in the order
of their first markers */
static boolean hill_halo2_set_up_for_map(
	void)
{
	struct hill_halo2_state *state = hill_halo2_state();
	short marker_index;

	memset(state, 0, sizeof(*state));
	hill_halo2_available_count = 0;
	for (marker_index = 0;; marker_index++)
	{
		struct scenario_marker_halo2 const *marker = game_engine_halo2_marker_get(marker_index);
		short type;

		if (!marker)
			break;
		type = marker->marker_type;
		if (type >= HILL_HALO2_FIRST_MARKER_TYPE && type <= HILL_HALO2_LAST_MARKER_TYPE)
		{
			boolean found = FALSE;
			short slot;

			for (slot = 0; slot < hill_halo2_available_count; slot++)
			{
				if (hill_halo2_available_indices[slot] == type - HILL_HALO2_FIRST_MARKER_TYPE)
				{
					found = TRUE;
					break;
				}
			}
			if (!found)
				hill_halo2_available_indices[hill_halo2_available_count++] = (short)(type - HILL_HALO2_FIRST_MARKER_TYPE);
		}
	}
	hill_halo2_reset_colors();
	return TRUE;
}

/* K c_hill_game_engine::prepare_round (@retail 0x2bd200): hill 0, and the
time to its first move */
static void hill_halo2_prepare_round(
	void)
{
	struct hill_halo2_state *state = hill_halo2_state();

	state->hill_index = HILL_HALO2_INITIAL_INDEX;
	state->time_to_move = hill_halo2_move_seconds() * game_engine_halo2_ticks_per_second();
	hill_halo2_set(&state->polygon, HILL_HALO2_INITIAL_INDEX);
}

/* K c_hill_game_engine::update_player (@retail 0x2bd2c0): the player's
time on the hill, zero off it, in the finish countdown or on a
distributed client */
static void hill_halo2_update_player(
	long player_index)
{
	struct player_halo2 *player = player_halo2_get(player_index);

	if (player->unit_index != NONE && !hill_halo2_finish_countdown_started() &&
		!game_engine_halo2_distributed_client() &&
		hill_halo2_has_player_in_bounds(player_index, &hill_halo2_state()->polygon))
	{
		player->ticks_in_hill++;
	}
	else
	{
		player->ticks_in_hill = 0;
	}
}

/* K c_hill_game_engine::update (@retail 0x2bd680): the occupants, the
scores, and the move when the variant's timer runs out */
static void hill_halo2_update(
	void)
{
	struct hill_halo2_state *state = hill_halo2_state();
	unsigned short occupants = 0;
	long index;

	if (hill_halo2_finish_countdown_started() || game_engine_halo2_distributed_client())
		return;
	for (index = hill_halo2_next_player_with_unit(NONE); index != NONE; index = hill_halo2_next_player_with_unit(index))
	{
		if (player_halo2_get(index)->ticks_in_hill)
			occupants |= (unsigned short)(1 << (unsigned char)index);
	}
	if (occupants != state->occupant_mask)
	{
		/* (the occupants' update flag comes with the mode updates) */
		hill_halo2_announce_control_change(state->occupant_mask, occupants);
		state->occupant_mask = occupants;
	}
	/* the last tick before a move still counts for the old hill */
	hill_halo2_update_scores();
	if (hill_halo2_move_seconds() && --state->time_to_move <= 0)
	{
		long next_hill;

		state->time_to_move = hill_halo2_move_seconds() * game_engine_halo2_ticks_per_second();
		next_hill = hill_halo2_choose_next(state->hill_index);
		/* choose until the stored outline is valid (a hill under four
		markers keeps the old count, so it can pass) */
		while (next_hill != NONE)
		{
			hill_halo2_set(&state->polygon, next_hill);
			if (hill_halo2_polygon_is_valid(&state->polygon))
				break;
			next_hill = hill_halo2_choose_next(state->hill_index);
		}
		/* the move announced (the hill's update flag comes with the mode
		updates) */
		if (next_hill != NONE && state->hill_index != next_hill)
		{
			struct game_engine_event_halo2 event;

			game_engine_event_halo2_initialize(&event, _game_event_halo2_group_king_of_the_hill, _hill_event_halo2_moved);
			game_engine_event_halo2_send(&event);
			state->hill_index = next_hill;
		}
	}
}

/* K c_hill_game_engine::player_has_bonus (hill_and_territories.cpp
@retail 0x2bd9d0): the hill's traits in place of the usual while on it */
static boolean hill_halo2_player_has_bonus(
	long player_index,
	long bonus)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	unsigned long king_flags = hill_halo2_king_flags();

	if (player->ticks_in_hill > 0)
	{
		switch (bonus)
		{
		case _game_engine_halo2_bonus_extra_damage: return (king_flags & HILL_HALO2_EXTRA_DAMAGE_FLAG) != 0;
		case _game_engine_halo2_bonus_damage_resistance: return (king_flags & HILL_HALO2_DAMAGE_RESISTANCE_FLAG) != 0;
		case _game_engine_halo2_bonus_camouflage: return (king_flags & HILL_HALO2_CAMOUFLAGE_FLAG) != 0;
		default: return FALSE;
		}
	}
	return game_engine_halo2_default_player_has_bonus(player_index, bonus);
}

/* K c_hill_game_engine::add_spawn_influences (@retail 0x2bdb00): types 8
then 7 at the hill's center */
static void hill_halo2_add_spawn_influences(
	long player_index,
	struct spawn_influence_halo2_list *list)
{
	struct hill_halo2_state const *state = hill_halo2_state();

	(void)player_index;
	if (hill_halo2_polygon_is_valid(&state->polygon))
	{
		spawn_influence_halo2_add_by_type(_hill_halo2_spawn_added_first, &state->polygon.center, list);
		spawn_influence_halo2_add_by_type(_hill_halo2_spawn_added_second, &state->polygon.center, list);
	}
}

/* (ours, for the log) the hill, its outline and its occupants */
static void hill_halo2_describe_state(
	char *line,
	long size)
{
	struct hill_halo2_state const *state = hill_halo2_state();
	struct hill_halo2_polygon const *polygon = &state->polygon;

	snprintf(line, (size_t)size, "hill %ld: markers %ld, center %.4f %.4f %.4f, radius %.4f, heights %.4f to %.4f, "
		"occupants %04x", state->hill_index, polygon->count, polygon->center.x, polygon->center.y,
		polygon->center.z, polygon->radius, polygon->z_min, polygon->z_max, (unsigned int)state->occupant_mask);
}

/* ---------- public code */

/* (ours, a lab aid for the headless input) the hill's center */
boolean game_engine_halo2_king_hill_center(
	real_point3d *center)
{
	struct game_variant_halo2 const *variant;
	struct hill_halo2_state const *state;

	if (!game_engine_halo2_is_active() || !(variant = game_engine_halo2_variant()) ||
		variant->engine_type != GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL)
	{
		return FALSE;
	}
	state = hill_halo2_state();
	if (!hill_halo2_polygon_is_valid(&state->polygon))
		return FALSE;
	*center = state->polygon.center;
	return TRUE;
}

/* K c_hill_game_engine::on_player_kill (hill_and_territories.cpp
@retail 0x2bda60): kills of occupants and from the hill counted */
static void hill_halo2_on_player_kill(
	long killer,
	long victim,
	boolean kill_uncredited,
	long kill_award)
{
	(void)kill_award;
	if (killer == NONE || kill_uncredited || killer == victim)
		return;
	if (player_halo2_get(victim) && player_halo2_get(victim)->ticks_in_hill > 0)
		game_engine_halo2_add_player_counter(killer, hill_halo2_is_team_game(), _game_statistic_halo2_kills_of_hill_occupants, 1);
	if (player_halo2_get(killer) && player_halo2_get(killer)->ticks_in_hill > 0)
		game_engine_halo2_add_player_counter(killer, hill_halo2_is_team_game(), _game_statistic_halo2_kills_from_the_hill, 1);
}

/* K c_hill_game_engine::on_player_ready (hill_game_engine.cpp @retail
0x2bd260): the opening announcement to a newly ready player */
static void hill_halo2_on_player_ready(
	long player_index)
{
	struct game_engine_event_halo2 event;

	game_engine_event_halo2_initialize(&event, _game_event_halo2_group_king_of_the_hill, _hill_event_halo2_opening);
	event.recipient_player_index = player_index;
	game_engine_event_halo2_send(&event);
}

/* K hill_color (hill_and_territories.cpp @retail 0x2be3b0): gray for an
empty hill or one with both sides in it; else in team games the last
occupant's team color; individual games and views without a player the
local marker color */
static void hill_halo2_color(
	long player_index,
	real_rgb_color *color)
{
	struct hill_halo2_state const *state = hill_halo2_state();
	struct player_halo2 const *player;
	boolean friendly = FALSE, enemy = FALSE;
	long occupant = NONE, index;

	if (player_index == NONE || !(player = player_halo2_get(player_index)))
	{
		hud_markers_halo2_local_color(color);
		return;
	}
	for (index = hill_halo2_next_player_with_unit(NONE); index != NONE; index = hill_halo2_next_player_with_unit(index))
	{
		if ((1 << (unsigned char)index) & state->occupant_mask)
		{
			occupant = index;
			if (game_engine_halo2_player_team(player_halo2_get(index)) == game_engine_halo2_player_team(player))
				friendly = TRUE;
			else
				enemy = TRUE;
		}
	}
	if (friendly == enemy)
	{
		*color = hud_marker_halo2_gray;
		return;
	}
	if (hill_halo2_is_team_game())
		player_halo2_team_color(game_engine_halo2_player_team(player_halo2_get(occupant)), color);
	else
		hud_markers_halo2_local_color(color);
}

/* K hill_marker (hill_and_territories.cpp @retail 0x2be6d0): the hill's
center marker for a valid outline, fading in from one to two radii of the
viewer's distance across the ground */
static void hill_halo2_marker(
	long local_user_index,
	struct hill_halo2_polygon const *hill)
{
	struct hud_marker_halo2 marker;
	real_rgb_color color;
	real fade = 1.0f;
	long player_index;

	if (!hill_halo2_polygon_is_valid(hill))
		return;
	player_index = game_engine_halo2_local_user_player(local_user_index);
	if (player_index != NONE && player_halo2_get(player_index)->unit_index != NONE)
	{
		real_point3d position;
		real dx, dy, distance;

		object_halo2_world_position(player_halo2_get(player_index)->unit_index, &position);
		dx = hill->center.x - position.x;
		dy = hill->center.y - position.y;
		distance = (real)sqrt(dx * dx + dy * dy) / hill->radius - 1.0f;
		fade = distance < 0.0f ? 0.0f : distance > 1.0f ? 1.0f : distance;
	}
	hill_halo2_color(player_index, &color);
	marker.never_fades = TRUE;
	marker.has_border = FALSE;
	marker.label_index = HUD_MARKER_HALO2_LABEL_INDEX;
	marker.position = hill->center;
	marker.base_height = 0.0f;
	marker.maximum_lift = HUD_MARKER_HALO2_DEFAULT_MAXIMUM_LIFT;
	marker.screen_height_offset = 0.0f;
	marker.ignored_object_index = NONE;
	marker.primary_color = color;
	marker.secondary_color = color;
	marker.alpha = fade;
	marker.fill_fraction = 1.0f;
	marker.icon_count = 1;
	marker.icons[0].kind = _hud_marker_icon_halo2_hill;
	marker.icons[0].primary_color = color;
	marker.icons[0].secondary_color = color;
	marker.icons[0].timer_fraction = 1.0f;
	marker.icons[0].player_index = NONE;
	hud_markers_halo2_draw(&marker);
}

/* K c_hill_game_engine::draw_player_hud (hill_game_engine.cpp @retail
0x2bd820): the hill's marker, and a viewer with a unit sees the
nonhostile players' */
static void hill_halo2_draw_player_hud(
	long local_user_index)
{
	hill_halo2_marker(local_user_index, &hill_halo2_state()->polygon);
	game_engine_halo2_draw_teammate_markers(game_engine_halo2_local_user_player(local_user_index));
}

/* K c_hill_game_engine::draw_objective_markers (hill_game_engine.cpp
@retail 0x2bd240) with hill_queue_ring (hill_and_territories.cpp @retail
0x2be670) and hill_on_ring_pass (@retail 0x2be5d0): the ring for a valid
outline, in the viewer's hill color, K k_hill_ring_height high */
static void hill_halo2_draw_objective_markers(
	long player_index)
{
	struct hill_halo2_state const *state = hill_halo2_state();
	struct game_engine_ring_halo2 ring;

	if (!hill_halo2_polygon_is_valid(&state->polygon))
		return;
	ring.material_tag = game_engine_halo2_ring_material();
	ring.position = state->polygon.center;
	ring.count = HILL_HALO2_POLYGON_VERTEX_COUNT;
	memcpy(ring.vertices, state->polygon.vertices, sizeof(ring.vertices));
	ring.center = state->polygon.center;
	ring.radius = state->polygon.radius;
	ring.perimeter = state->polygon.perimeter;
	/* K hill_on_ring_pass: the view's local player's color */
	hill_halo2_color(player_index, &ring.color);
	ring.height = HILL_HALO2_RING_HEIGHT;
	game_engine_halo2_queue_ring(&ring);
}

/* K c_hill_game_engine (hill_game_engine.cpp): the methods that run so far */
struct game_engine_halo2_type const game_engine_halo2_king = {
	GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL,
	hill_halo2_set_up_for_map,
	NULL,
	hill_halo2_on_player_kill,
	hill_halo2_update,
	hill_halo2_update_player,
	NULL,
	NULL,
	NULL,
	hill_halo2_player_has_bonus,
	NULL,
	NULL,
	NULL,
	hill_halo2_add_spawn_influences,
	hill_halo2_prepare_round,
	hill_halo2_describe_state,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	hill_halo2_on_player_ready,
	hill_halo2_draw_player_hud,
	hill_halo2_draw_objective_markers,
};

#endif
