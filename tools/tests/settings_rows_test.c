/*
SETTINGS_ROWS_TEST.C

Runs port/linux/src/settings_rows.c over port_config.c on their own, for
tools/test_port_config.py: the rows as the Guide's build has them (the setup
screen's resolutions and audio devices left out), each found by its key.

	settings_rows_test value <key>...         prints "<key>.row=<shown>|<index
	                                          of config.toml's>|<index of the
	                                          default's>|<count>" for a row
	                                          shown, "<key>.row=(hidden)" else
	settings_rows_test choose <key> <index>   settings_row_choose (a page's
	                                          value accepted), prints
	                                          "choose=<result>", then as value
	settings_rows_test change <key> <step>    settings_row_change (a step on
	                                          the setup screen), then as value
	settings_rows_test reset <key>            settings_row_reset, then as value
	settings_rows_test page <key>:<index>:<defaulted>...
	                                          a page accepted (settings_row_accept
	                                          in settings_row_write_order):
	                                          "<key>.accept=<0|1 written|2 reset>"
	settings_rows_test restart <key>...       after the other commands given
	                                          before it on the same line:
	                                          "<key>.restart=<0|1>"

Several commands may follow one another on one line, run in order, as the
rows are in one run of the game (a page accepted: PRESET, then LIGHTING).
*/

#include "halo_port_features.h"
#include "settings_rows.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the platform's, stood in for: a 1920x1080 display, and the window sizes
sdl_platform.c lists on it */
int platform_display_resolutions(long *widths, long *heights, int maximum)
{
	static const long sizes[][2] = { { 1280, 720 }, { 1600, 900 }, { 1920, 1080 } };
	int count;

	for (count = 0; count < maximum && count < 3; count++)
	{
		widths[count] = sizes[count][0];
		heights[count] = sizes[count][1];
	}
	return count;
}

int platform_display_native_size(long *width, long *height)
{
	*width = 1920;
	*height = 1080;
	return 1;
}

int platform_window_sizes(long *widths, long *heights, int maximum)
{
	static const long sizes[][2] = { { 640, 480 }, { 960, 720 }, { 1280, 720 }, { 1280, 960 }, { 1600, 900 },
		{ 1920, 1080 } };
	int count;

	for (count = 0; count < maximum && count < 6; count++)
	{
		widths[count] = sizes[count][0];
		heights[count] = sizes[count][1];
	}
	return count;
}

int platform_audio_device_names(const char **names, int maximum)
{
	(void)names;
	(void)maximum;
	return 0;
}

void platform_display_apply(void)
{
}

int steam_link_available(void)
{
	return 0;
}

int steam_link_linked(char *persona, int size)
{
	(void)persona;
	(void)size;
	return 0;
}

int steam_link_poll(char *qr_text, int size, char *error, int error_size)
{
	(void)qr_text;
	(void)size;
	(void)error;
	(void)error_size;
	return 0;
}

#ifdef HALO_PORT_MODERN_LIGHTING
/* (modern_lighting.c's, on the 64-bit Windows and Linux builds: every row
available, with nothing to say) */
int halo_ml_setting_unavailable(const char *key)
{
	(void)key;
	return 0;
}

const char *halo_ml_setting_note(const char *key)
{
	(void)key;
	return NULL;
}
#endif

static const struct settings_row *row_any(const char *key)
{
	const struct settings_row *row = settings_row_for_key(key);

	return row ? row : settings_row_for_key_any_mode(key);
}

static void print_value(const char *key)
{
	const struct settings_row *row = settings_row_for_key(key);
	char text[128];

	if (!row)
	{
		printf("%s.row=(hidden)\n", key);
		return;
	}
	settings_row_value(row, text, sizeof(text));
	printf("%s.row=%s|%d|%d|%d\n", key, text, settings_row_choice_now(row), settings_row_choice_default(row),
		settings_row_choice_count(row));
}

int settings_rows_test_main(int argc, char **argv)
{
	int index = 1;

	while (index < argc)
	{
		const char *command = argv[index++];

		if (!strcmp(command, "value"))
		{
			for (; index < argc && strchr(argv[index], '.'); index++)
				print_value(argv[index]);
		}
		else if (!strcmp(command, "choose") && index + 1 < argc)
		{
			const struct settings_row *row = row_any(argv[index]);

			printf("choose=%d\n", row ? settings_row_choose(row, atoi(argv[index + 1])) : -1);
			print_value(argv[index]);
			index += 2;
		}
		else if (!strcmp(command, "change") && index + 1 < argc)
		{
			const struct settings_row *row = row_any(argv[index]);

			if (row)
				settings_row_change(row, atoi(argv[index + 1]));
			print_value(argv[index]);
			index += 2;
		}
		else if (!strcmp(command, "reset") && index < argc)
		{
			const struct settings_row *row = row_any(argv[index]);

			if (row)
				settings_row_reset(row);
			print_value(argv[index]);
			index++;
		}
		else if (!strcmp(command, "page"))
		{
			/* (a page accepted, as menu_screens.c's write_all: each
			"<key>:<index>:<1 from DEFAULTS, 0 from a step>" given, PRESET
			first, then LIGHTING, then the rest) */
			int first = index, order;

			while (index < argc && strchr(argv[index], ':'))
				index++;
			for (order = 0; order <= 2; order++)
			{
				int item;

				for (item = first; item < index; item++)
				{
					char key[96];
					int choice = 0, defaulted = 0;
					const struct settings_row *row;
					const char *colon = strchr(argv[item], ':');

					snprintf(key, sizeof(key), "%.*s", (int)(colon - argv[item]), argv[item]);
					sscanf(colon + 1, "%d:%d", &choice, &defaulted);
					row = row_any(key);
					if (!row || settings_row_write_order(row) != order)
						continue;
					printf("%s.accept=%d\n", key, settings_row_accept(row, choice, defaulted));
				}
			}
		}
		else if (!strcmp(command, "restart"))
		{
			for (; index < argc && strchr(argv[index], '.'); index++)
			{
				const struct settings_row *row = row_any(argv[index]);

				printf("%s.restart=%d\n", argv[index], row ? settings_row_restart(row) : -1);
			}
		}
		else
		{
			fprintf(stderr, "settings_rows_test: what is %s?\n", command);
			return 2;
		}
	}
	return 0;
}
