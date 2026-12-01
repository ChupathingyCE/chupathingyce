#include "harness.h"

/* A script's cond, made here as the compiler reads it (no game's data), then
compiled by the compiler's own cond (hs_parse_cond) and run by a small
evaluator of the special forms it leaves (if, begin). Each case checks the
value and which tests and bodies ran against cond's meaning, read straight
from the source tree. */

#include "config.inc"

struct hs_syntax_node
{
	short datum_header;
	union
	{
		short constant_type;
		short function_index;
	};
	short type;
	short flags;
	long next_node_index;
	long source_offset;
	long data;
};

static struct
{
	char const *error;
	long error_offset;
} hs_compile_globals;

static struct data_array *hs_syntax_data;
static struct hs_syntax_node *hs_syntax_get(long index)
{
	CHECK(index != NONE, "a link to no node was followed");
	return datum_get(hs_syntax_data, index);
}

/* the fixture's functions: (probe <n>) is test n's value, noted; (note <n>)
notes n and returns nothing */
enum
{
	_fixture_probe = 1000,
	_fixture_note,
};

static boolean hs_parse(long expression_index, short expected_type);
boolean hs_parse_cond(short function_index, long expression_index);

#include "under_test.inc"

/* ---------- the source tree */

static long node_new(short type, short flags)
{
	long index = datum_new(hs_syntax_data);
	struct hs_syntax_node *node;

	CHECK(index != NONE, "the fixture's nodes");
	node = hs_syntax_get(index);
	node->type = type;
	node->flags = flags;
	node->next_node_index = NONE;
	node->source_offset = 100 + DATUM_INDEX_TO_ABSOLUTE_INDEX(index);
	return index;
}

static long constant(short value)
{
	long index = node_new(_hs_unparsed, FLAG(_hs_syntax_node_primitive_bit));

	hs_syntax_get(index)->data = value;
	return index;
}

/* a list of nodes, linked (the last's next is NONE) */
static long list(long const *items, int count)
{
	int index;

	for (index = 0; index + 1 < count; index++)
		hs_syntax_get(items[index])->next_node_index = items[index + 1];
	return count ? items[0] : NONE;
}

/* a call: a list node whose first is its function's name */
static long call(short function_index, long const *arguments, int count)
{
	long name = node_new(_hs_function_name, FLAG(_hs_syntax_node_primitive_bit));
	long expression = node_new(_hs_unparsed, 0);

	hs_syntax_get(name)->function_index = function_index;
	hs_syntax_get(name)->next_node_index = list(arguments, count);
	hs_syntax_get(expression)->data = name;
	return expression;
}

/* a clause, (<test> <body>...): a list node, as the reader makes one */
static long clause(long const *items, int count)
{
	long expression = node_new(_hs_unparsed, 0);

	hs_syntax_get(expression)->data = list(items, count);
	return expression;
}

static long probe(short n)
{
	long argument = constant(n);
	return call(_fixture_probe, &argument, 1);
}

static long note(short n)
{
	long argument = constant(n);
	return call(_fixture_note, &argument, 1);
}

/* ---------- the compiler around cond (hs_parse, as the compiler has it: a
node is parsed once, its type the expected one; a call's arguments as its
special form's or function's) */

static boolean hs_parse(long expression_index, short expected_type)
{
	struct hs_syntax_node *expression = hs_syntax_get(expression_index);
	struct hs_syntax_node *name;
	long argument;

	CHECK(!hs_compile_globals.error, "parsed after an error: %s", hs_compile_globals.error);
	if (expression->type)
		return TRUE;
	expression->type = expected_type;
	if (TEST_FLAG(expression->flags, _hs_syntax_node_primitive_bit))
	{
		expression->constant_type = expected_type;
		return TRUE;
	}
	name = hs_syntax_get(expression->data);
	CHECK(name->type == _hs_function_name, "a call's first node is no function's name");
	argument = name->next_node_index;
	switch (name->function_index)
	{
	case _hs_function_cond:
		return hs_parse_cond(_hs_function_cond, expression_index);
	case _hs_function_if:
		if (argument == NONE || !hs_parse(argument, _hs_type_boolean))
			return FALSE;
		for (argument = hs_syntax_get(argument)->next_node_index; argument != NONE; argument = hs_syntax_get(argument)->next_node_index)
		{
			if (!hs_parse(argument, expression->type))
				return FALSE;
		}
		return TRUE;
	case _hs_function_begin:
		for (; argument != NONE; argument = hs_syntax_get(argument)->next_node_index)
		{
			if (!hs_parse(argument, hs_syntax_get(argument)->next_node_index == NONE ? expression->type : _hs_type_void))
				return FALSE;
		}
		return TRUE;
	case _fixture_probe:
	case _fixture_note:
		CHECK(expression->type == (name->function_index == _fixture_probe ? _hs_type_boolean : _hs_type_void),
			"function %d parsed as type %d", name->function_index, expression->type);
		return hs_parse(argument, _hs_type_short_integer);
	}
	CHECK(FALSE, "a call to function %d", name->function_index);
	return FALSE;
}

/* ---------- the runtime's side: if and begin, as hs_evaluate_if and
hs_evaluate_begin run them; no cond call may be left */

static boolean tests[16];
static char log_actual[64];
static char log_expected[64];

static void log_add(char *log, char kind, int n)
{
	size_t length = strlen(log);

	CHECK(length + 2 < 64, "the log");
	log[length] = kind;
	log[length + 1] = (char)('a' + n);
	log[length + 2] = 0;
}

static long evaluate(long expression_index)
{
	struct hs_syntax_node *expression = hs_syntax_get(expression_index);
	struct hs_syntax_node *name;
	long argument;
	long value = 0;

	if (TEST_FLAG(expression->flags, _hs_syntax_node_primitive_bit))
	{
		CHECK(expression->type != _hs_function_name, "a function's name evaluated");
		return expression->data;
	}
	name = hs_syntax_get(expression->data);
	argument = name->next_node_index;
	switch (name->function_index)
	{
	case _hs_function_if:
	{
		long then_index = hs_syntax_get(argument)->next_node_index;
		long else_index = hs_syntax_get(then_index)->next_node_index;

		CHECK(expression->type != _hs_unparsed, "an if left unparsed");
		if (evaluate(argument))
			return evaluate(then_index);
		return else_index != NONE ? evaluate(else_index) : 0;
	}
	case _hs_function_begin:
		CHECK(argument != NONE, "a begin with no expression");
		for (; argument != NONE; argument = hs_syntax_get(argument)->next_node_index)
			value = evaluate(argument);
		return value;
	case _fixture_probe:
		log_add(log_actual, 'p', (int)hs_syntax_get(argument)->data);
		return tests[hs_syntax_get(argument)->data];
	case _fixture_note:
		log_add(log_actual, 'n', (int)hs_syntax_get(argument)->data);
		return 0;
	case _hs_function_cond:
		CHECK(FALSE, "a cond call was left for the runtime");
	}
	CHECK(FALSE, "a call to function %d", name->function_index);
	return 0;
}

/* cond's meaning, straight from the source tree: each clause's test in
order; the first true one's body runs and its last value is the result;
none (0, false) when no test is true */
static long expected(long expression_index);

static long expected_cond(long first_clause)
{
	long clause_index;

	for (clause_index = first_clause; clause_index != NONE; clause_index = hs_syntax_get(clause_index)->next_node_index)
	{
		long test = hs_syntax_get(clause_index)->data;

		if (expected(test))
		{
			long body;
			long value = 0;

			for (body = hs_syntax_get(test)->next_node_index; body != NONE; body = hs_syntax_get(body)->next_node_index)
				value = expected(body);
			return value;
		}
	}
	return 0;
}

static long expected(long expression_index)
{
	struct hs_syntax_node *expression = hs_syntax_get(expression_index);
	struct hs_syntax_node *name;

	if (TEST_FLAG(expression->flags, _hs_syntax_node_primitive_bit))
		return expression->data;
	name = hs_syntax_get(expression->data);
	switch (name->function_index)
	{
	case _hs_function_cond:
		return expected_cond(name->next_node_index);
	case _fixture_probe:
		log_add(log_expected, 'p', (int)hs_syntax_get(name->next_node_index)->data);
		return tests[hs_syntax_get(name->next_node_index)->data];
	case _fixture_note:
		log_add(log_expected, 'n', (int)hs_syntax_get(name->next_node_index)->data);
		return 0;
	}
	CHECK(FALSE, "the source tree has function %d", name->function_index);
	return 0;
}

/* a copy of a source tree (a node and what it links to), so one is compiled
and the other read as written */
static long copy(long index)
{
	struct hs_syntax_node *from;
	struct hs_syntax_node *to;
	long new_index;

	if (index == NONE)
		return NONE;
	from = hs_syntax_get(index);
	new_index = node_new(from->type, from->flags);
	to = hs_syntax_get(new_index);
	from = hs_syntax_get(index);
	to->function_index = from->function_index;
	to->source_offset = from->source_offset;
	to->next_node_index = copy(from->next_node_index);
	to->data = TEST_FLAG(from->flags, _hs_syntax_node_primitive_bit) ? from->data : copy(from->data);
	return new_index;
}

static void reset(void)
{
	hs_syntax_data = game_state_data_new("script node", 1024, sizeof(struct hs_syntax_node));
	hs_compile_globals.error = NULL;
	hs_compile_globals.error_offset = NONE;
}

/* compiles a cond of the given type; every combination of its tests' values
runs as the source says */
static void check_all(long source, short type, int test_count)
{
	long compiled = copy(source);
	unsigned combination;

	CHECK(hs_parse(compiled, type), "the cond does not compile: %s", hs_compile_globals.error ? hs_compile_globals.error : "?");
	CHECK(hs_syntax_get(compiled)->type == type, "the cond is of type %d", hs_syntax_get(compiled)->type);
	for (combination = 0; combination < (1u << test_count); combination++)
	{
		long value;
		long want;
		int n;

		for (n = 0; n < test_count; n++)
			tests[n] = (combination >> n) & 1;
		log_actual[0] = log_expected[0] = 0;
		value = evaluate(compiled);
		want = expected(source);
		CHECK(value == want, "tests 0x%x: %ld, not %ld", combination, value, want);
		CHECK(!strcmp(log_actual, log_expected), "tests 0x%x: ran %s, not %s", combination, log_actual, log_expected);
	}
}

int main(int argc, char **argv)
{
	const char *case_name = argv[1];

	reset();
	CASE("nested")
	{
		/* (cond
			((probe 0) (note 0) 1)
			((cond ((probe 1) (probe 2)) ((probe 3) true)) (note 1) 2)
			((probe 4) (cond ((probe 5) 3) ((probe 6) 4)))
			((probe 7) 5 6)) */
		long c1[] = { probe(0), note(0), constant(1) };
		long inner_test1[] = { probe(1), probe(2) };
		long inner_test2[] = { probe(3), constant(TRUE) };
		long inner_test_clauses[] = { clause(inner_test1, 2), clause(inner_test2, 2) };
		long c2[] = { call(_hs_function_cond, inner_test_clauses, 2), note(1), constant(2) };
		long inner_body1[] = { probe(5), constant(3) };
		long inner_body2[] = { probe(6), constant(4) };
		long inner_body_clauses[] = { clause(inner_body1, 2), clause(inner_body2, 2) };
		long c3[] = { probe(4), call(_hs_function_cond, inner_body_clauses, 2) };
		long c4[] = { probe(7), constant(5), constant(6) };
		long clauses[] = { clause(c1, 3), clause(c2, 3), clause(c3, 2), clause(c4, 3) };

		check_all(call(_hs_function_cond, clauses, 4), _hs_type_short_integer, 8);
		printf("nested cond: all 256 test combinations as written\n");
		return 0;
	}
	CASE("one-clause")
	{
		/* (cond ((probe 0) (note 0))): of no value (void) */
		long c1[] = { probe(0), note(0) };
		long clauses[] = { clause(c1, 2) };

		check_all(call(_hs_function_cond, clauses, 1), _hs_type_void, 1);
		printf("one clause: runs when true, nothing when false\n");
		return 0;
	}
	CASE("clause-without-result")
	{
		/* (cond ((probe 0) 1) ((probe 1))): refused */
		long c1[] = { probe(0), constant(1) };
		long c2[] = { probe(1) };
		long clauses[] = { clause(c1, 2), clause(c2, 1) };
		long source = call(_hs_function_cond, clauses, 2);

		CHECK(!hs_parse(source, _hs_type_short_integer), "a clause without a result compiled");
		CHECK(hs_compile_globals.error && strstr(hs_compile_globals.error, "needs a result"), "the error: %s",
			hs_compile_globals.error ? hs_compile_globals.error : "none");
		printf("refused: %s\n", hs_compile_globals.error);
		return 0;
	}
	CASE("clause-not-a-pair")
	{
		/* (cond ((probe 0) 1) 2): refused */
		long c1[] = { probe(0), constant(1) };
		long clauses[] = { clause(c1, 2), constant(2) };
		long source = call(_hs_function_cond, clauses, 2);

		CHECK(!hs_parse(source, _hs_type_short_integer), "a clause that is no list compiled");
		CHECK(hs_compile_globals.error && strstr(hs_compile_globals.error, "condition/result pair"), "the error: %s",
			hs_compile_globals.error ? hs_compile_globals.error : "none");
		printf("refused: %s\n", hs_compile_globals.error);
		return 0;
	}
	fprintf(stderr, "unknown case %s\n", case_name);
	return 2;
}
