/*
REPORT_QUEUE_TEST.C

The moderators' queue of players' reports (server/platform/report_queue.c):
a report closed, dismissed (nothing to act on) and opened again, each
change a line of reports.log, the open count and sv_reports's text and
JSON following it. Run by tools/test_server_control.py, with the data
folder in REPORT_QUEUE_TEST_DATA.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "../../port/linux/host/server_reports.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) \
	do \
	{ \
		if (!(condition)) \
		{ \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

/* (the platform layer's, for reports.log's folder) */
const char *platform_data_root(void)
{
	return getenv("REPORT_QUEUE_TEST_DATA");
}

static unsigned int add(const char *target, int reason)
{
	struct server_report report;

	memset(&report, 0, sizeof(report));
	report.reason = reason;
	snprintf(report.target.name, sizeof(report.target.name), "%s", target);
	snprintf(report.reporter.name, sizeof(report.reporter.name), "Church");
	snprintf(report.map, sizeof(report.map), "bloodgulch");
	report.target.delta = 1;
	report.reporter.delta = 1;
	return server_reports_add(&report);
}

/* how many lines of reports.log hold text */
static int log_lines(const char *text)
{
	char path[1024], line[4096];
	int count = 0;
	FILE *in;

	snprintf(path, sizeof(path), "%s/reports.log", platform_data_root());
	in = fopen(path, "r");
	if (!in)
		return 0;
	while (fgets(line, sizeof(line), in))
		count += strstr(line, text) != NULL;
	fclose(in);
	return count;
}

int main(void)
{
	static char text[96 * 1024];
	unsigned int first, second;

	if (!platform_data_root())
	{
		fprintf(stderr, "REPORT_QUEUE_TEST_DATA is not set\n");
		return 2;
	}
	first = add("Caboose", 3);
	second = add("Donut", 1);
	CHECK(first && second && first != second);
	CHECK(server_reports_open() == 2);
	CHECK(!strcmp(server_report_reason_name(3), "griefing or betraying"));

	/* closing, dismissing: each once, and only an open report */
	CHECK(server_reports_close(first, "grif"));
	CHECK(!server_reports_close(first, "grif"));
	CHECK(!server_reports_dismiss(first, "grif"));
	CHECK(server_reports_dismiss(second, "simmons"));
	CHECK(!server_reports_dismiss(second, "simmons"));
	CHECK(server_reports_open() == 0);
	server_reports_text(1, 1, text, (int)sizeof(text));
	CHECK(strstr(text, "\"closed\": true, \"dismissed\": false, \"closed_by\": \"grif\"") != NULL);
	CHECK(strstr(text, "\"closed\": true, \"dismissed\": true, \"closed_by\": \"simmons\"") != NULL);
	CHECK(strstr(text, "\"open\": 0}") != NULL);
	server_reports_text(0, 1, text, (int)sizeof(text));
	CHECK(strstr(text, "for griefing or betraying") && strstr(text, ", closed by grif"));
	CHECK(strstr(text, ", dismissed by simmons") != NULL);
	server_reports_text(0, 0, text, (int)sizeof(text));
	CHECK(!strcmp(text, "no open reports\n"));

	/* reopening: only a closed or dismissed report, and it is open as new */
	CHECK(server_reports_reopen(second, "grif"));
	CHECK(!server_reports_reopen(second, "grif"));
	CHECK(!server_reports_reopen(9999, "grif"));
	CHECK(server_reports_open() == 1);
	server_reports_text(1, 0, text, (int)sizeof(text));
	CHECK(strstr(text, "Donut") && !strstr(text, "Caboose"));
	CHECK(strstr(text, "\"closed\": false, \"dismissed\": false, \"closed_by\": \"\"") != NULL);
	CHECK(server_reports_close(second, "grif"));
	server_reports_text(1, 1, text, (int)sizeof(text));
	CHECK(strstr(text, "\"dismissed\": true") == NULL);

	/* reports.log: the report, then each change */
	CHECK(log_lines("\"event\": \"report\"") == 2);
	CHECK(log_lines("\"event\": \"closed\"") == 2);
	CHECK(log_lines("\"event\": \"dismissed\"") == 1);
	CHECK(log_lines("\"event\": \"reopened\"") == 1);

	if (failures)
	{
		fprintf(stderr, "%d failed\n", failures);
		return 1;
	}
	printf("report queue: ok\n");
	return 0;
}
