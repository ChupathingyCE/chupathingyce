#include "harness.h"

/* cache_files.c's tag_loaded for an empty tag reference (#2063): its name is
NULL and its index NONE (a mixed map's vehicle seat HUD left empty, as the PC
rocket Warthog's on Xbox maps); verify_tag_reference, as the HUD calls it */

#include "config.inc"

struct cache_file_tag_instance { unsigned long group_tag; long tag_index; char const *name; };
struct cache_file_tag_header { long tag_count; };
static struct cache_file_tag_header tag_header = { 3 };
static struct { boolean tags_loaded; struct cache_file_tag_header *tag_header; } cache_file_globals = { TRUE, &tag_header };
static struct cache_file_tag_instance tag_instances[3] = {
	{ 'unhi', 0xE1740000, "vehicles\\warthog\\warthog driver" },
	{ 'unhi', 0xE1750001, "vehicles\\warthog\\warthog gunner" },
	{ 'vehi', 0xE1760002, "vehicles\\rwarthog\\rwarthog" },
};
static struct cache_file_tag_instance *global_tag_instances = tag_instances;

/* (the port's, msvc_crt.c's: it reads through a NULL string) */
#include "stricmp.inc"
static int checked_stricmp(char const *string1, char const *string2)
{
	CHECK(string1 && string2, "_stricmp of a NULL name");
	return _stricmp(string1, string2);
}
#define _stricmp checked_stricmp
#define match_vassert(file, line, condition, message) CHECK(condition, "%s", message)
static char temporary[256];
#define csprintf(buffer, ...) (snprintf(buffer, sizeof(buffer), __VA_ARGS__), buffer)

#include "under_test.inc"

int main(int argc, char **argv)
{
	char const *case_name = argc > 1 ? argv[1] : "";
	struct tag_reference reference = { 0 };

	CASE("empty")
	{
		reference.group_tag = 'unhi';
		reference.name = NULL;
		reference.index = NONE;
		CHECK(tag_loaded('unhi', NULL) == NONE, "an empty name found a tag");
		CHECK(verify_tag_reference(&reference) == NONE, "an empty reference is a tag");
	}
	CASE("found")
	{
		reference.group_tag = 'unhi';
		reference.name = "vehicles\\warthog\\warthog gunner";
		reference.index = 0xE1750001;
		CHECK(verify_tag_reference(&reference) == 0xE1750001, "the gunner's HUD not found");
		CHECK(tag_loaded('vehi', "VEHICLES\\RWARTHOG\\RWARTHOG") == 0xE1760002, "no match ignoring case");
	}
	CASE("missing")
	{
		CHECK(tag_loaded('unhi', "vehicles\\rwarthog\\rwarthog driver") == NONE, "a missing tag found");
		CHECK(tag_loaded('vehi', "vehicles\\warthog\\warthog driver") == NONE, "found in another group");
	}
	CASE("unloaded")
	{
		cache_file_globals.tags_loaded = FALSE;
		CHECK(tag_loaded('unhi', "vehicles\\warthog\\warthog driver") == NONE, "found with no tags loaded");
	}
	return 0;
}
