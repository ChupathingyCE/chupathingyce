/* the profiles held in memory (HALO_CONSOLE_SAFE_SAVES,
source/saved games/player_profile.c): a profile's file read once, the
profile written held, everything forgotten when the saved game files' list
changes */
#include "harness.h"

#define match_vassert(file, line, condition, text) ((void)0)
#define csmemcpy memcpy
#define MAXIMUM_PLAYER_PROFILE_NAME_LENGTH 12
struct player_profile { short name[MAXIMUM_PLAYER_PROFILE_NAME_LENGTH]; long value; };
static struct { struct player_profile default_profile; } player_profile_globals;
static volatile long saved_game_files_generation;
static long files[64];
static int reads, read_fails;
/* (a read of the profile's file: its value, or none) */
static boolean player_profile_read(long index, struct player_profile *profile)
{
	reads++;
	if (read_fails)
		return FALSE;
	memset(profile, 0, sizeof(*profile));
	profile->value = files[index];
	return TRUE;
}

#include "under_test.inc"

static long get(long index)
{
	struct player_profile profile;

	CHECK(player_profile_get(index, &profile), "profile %ld not got", index);
	return profile.value;
}

int main(int argc, char **argv)
{
	const char *case_name = argv[1];
	long index;

	for (index = 0; index < 64; index++)
		files[index] = 100 + index;
	if (!strcmp(case_name, "once"))
	{
		CHECK(get(3) == 103 && get(3) == 103 && get(3) == 103, "wrong profile");
		CHECK(reads == 1, "%d reads", reads);
		return 0;
	}
	if (!strcmp(case_name, "written"))
	{
		struct player_profile profile = { { 0 }, 555 };

		get(4);
		player_profile_held_set(4, &profile);
		CHECK(get(4) == 555, "the written profile not held");
		CHECK(reads == 1, "%d reads", reads);
		return 0;
	}
	if (!strcmp(case_name, "list-changed"))
	{
		get(5);
		files[5] = 999;
		saved_game_files_generation++;
		CHECK(get(5) == 999, "a held profile outlived the list's change");
		CHECK(reads == 2, "%d reads", reads);
		return 0;
	}
	if (!strcmp(case_name, "full"))
	{
		/* nine profiles in eight places: the oldest makes room */
		for (index = 0; index < 9; index++)
			CHECK(get(index) == 100 + index, "profile %ld", index);
		CHECK(reads == 9, "%d reads", reads);
		for (index = 1; index < 9; index++)
			get(index);
		CHECK(reads == 9, "%d reads", reads);
		get(0);
		CHECK(reads == 10, "%d reads: the oldest was still held", reads);
		return 0;
	}
	if (!strcmp(case_name, "failed"))
	{
		struct player_profile profile;

		read_fails = 1;
		CHECK(!player_profile_get(6, &profile), "a failed read got a profile");
		read_fails = 0;
		CHECK(get(6) == 106 && reads == 2, "a failed read was held");
		return 0;
	}
	if (!strcmp(case_name, "default"))
	{
		struct player_profile profile;

		player_profile_globals.default_profile.value = 42;
		player_profile_get(NONE, &profile);
		CHECK(profile.value == 42 && reads == 0, "the default profile");
		return 0;
	}
	CHECK(FALSE, "no case %s", case_name);
	return 1;
}
