#include "harness.h"

/* A Custom Edition map's startup script, made here (no game's data), through
the check every map's script nodes go through when the map loads
(hs_syntax_node_refusal): the calls and sets it may make run, the ones no
map may make are skipped. */

#define NUMBEROF(array) ((long)(sizeof(array)/sizeof((array)[0])))
#define csstrcmp strcmp
#include "config.inc"

enum
{
	_hs_type_void = 0,
	_hs_type_boolean,
	_hs_type_real,
	_hs_type_short_integer,
	_hs_type_string,
	_hs_type_script,
	NUMBER_OF_HS_TYPES,
	_hs_unparsed = -1,
};
#define hs_type_valid(type) ((type)>=_hs_type_void && (type)<NUMBER_OF_HS_TYPES)

struct hs_syntax_node
{
	short function_index;
	short type;
	short flags;
	long next_node_index;
	long data;
};

typedef boolean (*hs_function_parse_proc)(short function_index, long expression_index);
struct hs_function_definition
{
	short return_type;
	char const *name;
	hs_function_parse_proc parse;
	short parameter_count;
	short parameter_types[2];
};

struct hs_external_global_definition
{
	char const *name;
	short type;
};

static boolean hs_macro_function_parse(short function_index, long expression_index) { return TRUE; }
static boolean hs_special_form_parse(short function_index, long expression_index) { return TRUE; }

/* the functions the fixture calls, by their place in a fake table (the
special forms where the game has them) */
enum
{
	_fixture_map_reset = 40,
	_fixture_map_name,
	_fixture_game_difficulty_set,
	_fixture_core_save,
	_fixture_player0_look_invert_pitch,
	_fixture_profile_unlock_solo_levels,
	_fixture_crash,
	_fixture_function_count
};
static struct hs_function_definition functions[_fixture_function_count];
#define HS_FUNCTION_COUNT() _fixture_function_count
static struct hs_function_definition *hs_function_get(short index) { return &functions[index]; }

static struct
{
	short minimum;
	short maximum;
} const hs_special_form_argument_counts[]=
{
	{ 0, NONE }, { 1, 32 }, { 2, 3 }, { 0, NONE }, { 2, 2 }, /* begin, begin_random, if, cond, set */
};

/* the external globals the fixture sets */
static struct hs_external_global_definition magnetism = { "player_magnetism", _hs_type_real };
static struct hs_external_global_definition f3 = { "f3", _hs_type_real };
static struct hs_external_global_definition spawn_count = { "player_spawn_count", _hs_type_short_integer };
static struct hs_external_global_definition near_clip = { "rasterizer_near_clip_distance", _hs_type_real };
static struct hs_external_global_definition *hs_external_globals[] = { &magnetism, &f3, &spawn_count, &near_clip };
static struct hs_external_global_definition *hs_global_external_get(short index) { return hs_external_globals[index]; }
static short hs_global_get_type(short designator)
{
	return (designator & 0x8000) ? hs_external_globals[designator & 0x7FFF]->type : _hs_unparsed;
}

/* MCC's script calls: none here */
static void *hs_syntax_data;
#define mcc_script_function(index) ((struct hs_function_definition *)NULL)
#define mcc_script_call_valid(expression, data) FALSE
#define mcc_parameter_set_valid(variable, value) (-1)

static struct hs_syntax_node nodes[128];
static long node_count;
static struct hs_syntax_node const *hs_syntax_try_get(long index)
{
	return index>=0 && index<node_count ? &nodes[index] : NULL;
}

static boolean hs_scenario_downloaded;

#include "under_test.inc"

static long node(short type, short flags, long data)
{
	CHECK(node_count < NUMBEROF(nodes), "the fixture's nodes");
	nodes[node_count].function_index = NONE;
	nodes[node_count].type = type;
	nodes[node_count].flags = (short)(flags | FLAG(_hs_syntax_node_permanent_bit));
	nodes[node_count].next_node_index = NONE;
	nodes[node_count].data = data;
	return node_count++;
}

/* a call: its function name's node, then its arguments */
static long call(short function_index, short type, long const *arguments, int argument_count)
{
	long name = node(_hs_type_void, FLAG(_hs_syntax_node_primitive_bit), 0);
	long expression = node(type, 0, name);
	long previous = name;
	int index;

	nodes[expression].function_index = function_index;
	for (index = 0; index < argument_count; index++)
	{
		nodes[previous].next_node_index = arguments[index];
		previous = arguments[index];
	}
	return expression;
}

static long set(short global_index, long value)
{
	long arguments[2];

	arguments[0] = node(hs_external_globals[global_index]->type,
		FLAG(_hs_syntax_node_primitive_bit) | FLAG(_hs_syntax_node_variable_bit), 0x8000 | global_index);
	arguments[1] = value;
	return call(_hs_function_set, hs_external_globals[global_index]->type, arguments, 2);
}

static long constant(short type, long value)
{
	return node(type, FLAG(_hs_syntax_node_primitive_bit), value);
}

static long call0(short function_index)
{
	return call(function_index, _hs_type_void, NULL, 0);
}

static long call1(short function_index, long argument)
{
	return call(function_index, _hs_type_void, &argument, 1);
}

static short refusal(long expression)
{
	char const *name;

	return hs_syntax_node_refusal(&nodes[expression], &name);
}

static void define(short index, char const *name, short parameter_type)
{
	functions[index].return_type = _hs_type_void;
	functions[index].name = name;
	functions[index].parse = hs_macro_function_parse;
	functions[index].parameter_count = parameter_type == NONE ? 0 : 1;
	functions[index].parameter_types[0] = parameter_type;
}

static void setup(void)
{
	short index;

	for (index = 0; index < _fixture_function_count; index++)
	{
		functions[index].name = "special form";
		functions[index].parse = hs_special_form_parse;
	}
	functions[_hs_function_set].name = "set";
	define(_fixture_map_reset, "map_reset", NONE);
	define(_fixture_map_name, "map_name", _hs_type_string);
	define(_fixture_game_difficulty_set, "game_difficulty_set", _hs_type_short_integer);
	define(_fixture_core_save, "core_save", NONE);
	define(_fixture_player0_look_invert_pitch, "player0_look_invert_pitch", _hs_type_boolean);
	define(_fixture_profile_unlock_solo_levels, "profile_unlock_solo_levels", NONE);
	define(_fixture_crash, "crash", _hs_type_string);
}

int main(int argc, char **argv)
{
	char const *test = argc > 1 ? argv[1] : "";
	long set_magnetism, set_f3, reset, next_map, difficulty, core, invert, unlock, crash, set_spawn_count, set_near_clip;

	setup();
	/* (script startup main
		(set player_magnetism 0.5) (set f3 1) (map_reset) (map_name "next")
		(game_difficulty_set 2) (core_save) (player0_look_invert_pitch true)
		(profile_unlock_solo_levels) (crash "") (set player_spawn_count 4)
		(set rasterizer_near_clip_distance 0.01)) */
	set_magnetism = set(0, constant(_hs_type_real, 0));
	set_f3 = set(1, constant(_hs_type_real, 0));
	reset = call0(_fixture_map_reset);
	next_map = call1(_fixture_map_name, constant(_hs_type_string, 0));
	difficulty = call1(_fixture_game_difficulty_set, constant(_hs_type_short_integer, 2));
	core = call0(_fixture_core_save);
	invert = call1(_fixture_player0_look_invert_pitch, constant(_hs_type_boolean, TRUE));
	unlock = call0(_fixture_profile_unlock_solo_levels);
	crash = call1(_fixture_crash, constant(_hs_type_string, 0));
	set_spawn_count = set(2, constant(_hs_type_short_integer, 4));
	set_near_clip = set(3, constant(_hs_type_real, 0));

	if (!strcmp(test, "installed-map"))
	{
		hs_scenario_downloaded = FALSE;
		/* (as on the Xbox and in Halo PC: these run) */
		CHECK(refusal(set_magnetism) == _hs_node_refusal_none, "set player_magnetism: %d", refusal(set_magnetism));
		CHECK(refusal(set_f3) == _hs_node_refusal_none, "set f3: %d", refusal(set_f3));
		CHECK(refusal(reset) == _hs_node_refusal_none, "map_reset: %d", refusal(reset));
		CHECK(refusal(next_map) == _hs_node_refusal_none, "map_name: %d", refusal(next_map));
		CHECK(refusal(difficulty) == _hs_node_refusal_none, "game_difficulty_set: %d", refusal(difficulty));
		CHECK(refusal(core) == _hs_node_refusal_none, "core_save: %d", refusal(core));
		CHECK(refusal(set_near_clip) == _hs_node_refusal_none, "set rasterizer_near_clip_distance: %d", refusal(set_near_clip));
		/* (the shipped campaign's look test calls it) */
		CHECK(refusal(invert) == _hs_node_refusal_none, "player0_look_invert_pitch: %d", refusal(invert));
		/* (what reaches past the map's game is skipped) */
		CHECK(refusal(unlock) == _hs_node_refusal_function, "profile_unlock_solo_levels: %d", refusal(unlock));
		CHECK(refusal(crash) == _hs_node_refusal_function, "crash: %d", refusal(crash));
		CHECK(refusal(set_spawn_count) == _hs_node_refusal_global, "set player_spawn_count: %d", refusal(set_spawn_count));
	}
	else if (!strcmp(test, "downloaded-map"))
	{
		hs_scenario_downloaded = TRUE;
		CHECK(refusal(set_magnetism) == _hs_node_refusal_none, "set player_magnetism: %d", refusal(set_magnetism));
		CHECK(refusal(set_f3) == _hs_node_refusal_none, "set f3: %d", refusal(set_f3));
		CHECK(refusal(next_map) == _hs_node_refusal_none, "map_name: %d", refusal(next_map));
		/* (the player's settings, files and the camera's clip distances stay
		out of a downloaded map's reach) */
		CHECK(refusal(invert) == _hs_node_refusal_downloaded_function, "player0_look_invert_pitch: %d", refusal(invert));
		CHECK(refusal(core) == _hs_node_refusal_downloaded_function, "core_save: %d", refusal(core));
		CHECK(refusal(set_near_clip) == _hs_node_refusal_downloaded_global, "set rasterizer_near_clip_distance: %d", refusal(set_near_clip));
		CHECK(refusal(unlock) == _hs_node_refusal_function, "profile_unlock_solo_levels: %d", refusal(unlock));
	}
	else
	{
		fprintf(stderr, "unknown case: %s\n", test);
		return 2;
	}
	printf("%s: ok\n", test);
	return 0;
}
