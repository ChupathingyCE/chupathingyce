#include <stdarg.h>
#include "harness.h"

/* console.c's console_startup reading init.txt (#2120): each line one command,
whichever line end the file has, and a line too long for the buffer logged,
not run in two parts */

#define NUMBEROF(array) ((long)(sizeof(array) / sizeof((array)[0])))
/* (the desktop's: init.txt's lines stay out of the console's history) */
#define CONSOLE_PERSISTENT_HISTORY
enum { _error_immediate, _error_delayed, _error_silent, _error_log };

static char const *file_text;
static char commands[16][256];
static int command_count;
static char errors[8][256];
static int error_count;

static FILE *test_fopen(char const *path, char const *mode)
{
	CHECK(!strcmp(path, "d:\\init.txt") && !strcmp(mode, "r"), "opened %s", path);
	return fmemopen((void *)file_text, strlen(file_text), "r");
}
#define fopen test_fopen
static boolean game_in_editor(void) { return FALSE; }
/* (SPV3 mode's initc.txt after it: not in this test) */
static void spv3_mode_run_initc(void) { }
static boolean hs_compile_and_evaluate(char const *expression)
{
	CHECK(command_count < 16, "too many commands");
	snprintf(commands[command_count++], sizeof(commands[0]), "%s", expression);
	return FALSE;
}
static void error(int priority, char const *format, ...)
{
	va_list arguments;

	CHECK(error_count < 8, "too many errors");
	va_start(arguments, format);
	vsnprintf(errors[error_count++], sizeof(errors[0]), format, arguments);
	va_end(arguments);
	(void)priority;
}

#include "under_test.inc"

static void expect(char const *text, char const *const *expected, int expected_count)
{
	int index;

	file_text = text;
	console_startup();
	CHECK(command_count == expected_count, "%d commands, not %d (first \"%s\")", command_count, expected_count, commands[0]);
	for (index = 0; index < expected_count; index++)
		CHECK(!strcmp(commands[index], expected[index]), "command %d is \"%s\", not \"%s\"", index, commands[index], expected[index]);
}

int main(int argc, char **argv)
{
	char const *case_name = argc > 1 ? argv[1] : "";
	static char const *const three[] = { "map_name b30", "cheat_deathless_player 1", "game_speed 2" };

	CASE("lf") expect("map_name b30\ncheat_deathless_player 1\ngame_speed 2\n", three, 3);
	CASE("crlf") expect("map_name b30\r\ncheat_deathless_player 1\r\ngame_speed 2\r\n", three, 3);
	CASE("cr") expect("map_name b30\rcheat_deathless_player 1\rgame_speed 2\r", three, 3);
	CASE("mixed") expect("map_name b30\rcheat_deathless_player 1\r\ngame_speed 2\n", three, 3);
	CASE("unterminated") expect("map_name b30\rcheat_deathless_player 1\rgame_speed 2", three, 3);
	CASE("blank")
	{
		static char const *const lines[] = { "map_name b30", "", "game_speed 2" };

		expect("map_name b30\r\n\r\ngame_speed 2\r\n", lines, 3);
	}
	CASE("tab")
	{
		/* (a tab still ends the command, as before) */
		static char const *const lines[] = { "map_name b30", "game_speed 2" };

		expect("map_name b30\t; comment\rgame_speed 2\r", lines, 2);
	}
	CASE("long")
	{
		static char text[1024];
		static char const *const lines[] = { "map_name b30", "game_speed 2" };
		int index;

		strcpy(text, "map_name b30\r(print \"");
		for (index = 0; index < 250; index++)
			strcat(text, "x");
		strcat(text, "\")\rgame_speed 2\r");
		expect(text, lines, 2);
		CHECK(error_count == 1 && strstr(errors[0], "too long") && strstr(errors[0], "(print \"xxx"),
			"%d errors, first \"%s\"", error_count, errors[0]);
	}
	CASE("fits")
	{
		/* (the longest line the buffer holds still runs) */
		static char line[200], text[256];
		static char const *lines[1];

		memset(line, 'x', 199);
		line[199] = 0;
		snprintf(text, sizeof(text), "%s\r\n", line);
		lines[0] = line;
		expect(text, lines, 1);
		CHECK(!error_count, "logged \"%s\"", errors[0]);
	}
	return 0;
}
