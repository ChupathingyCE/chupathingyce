/* character_tag_accessors_api.cpp: Project Ark's glue (not upstream code): upstream's
   src/character_tag_accessors.cpp in one unit with its API wrappers (h2d_api.h). The
   actor accessors run on a scratch actor (actor 0) of the character: no unit, squad or
   swarm, so no variant (0x272a00 answers NULL) */

#include "character_tag_accessors.cpp"
#include "h2d_glue.h"

static s_actor_datum *h2d_actor_of(long character_tag)
{
	s_actor_datum *actor = (s_actor_datum *)h2d_scratch_actor(sizeof(s_actor_datum));
	s_actor_view *view = (s_actor_view *)actor;

	actor->character_index = character_tag;
	actor->unit_index = NONE;
	actor->unknown26c = NONE;
	view->unknown858 = NONE;
	view->unknown030 = NONE;
	return actor;
}

static bool h2d_character_valid(long character_tag)
{
	return h2d_tag_data(character_tag, 'char') != NULL;
}

#define H2D_ANSWER(expression) \
	do \
	{ \
		*address = 0; \
		if (!h2d_character_valid(character_tag)) \
			return H2D_BAD_ARGUMENT; \
		H2D_CALL({ *address = (unsigned long)(expression); }); \
		return *address ? H2D_OK : H2D_NONE; \
	} while (0)

extern "C" int h2d_character_block(long character_tag, short which, unsigned long *address)
{
	typedef long (*t_block)(long);
	static t_block const blocks[NUMBER_OF_H2D_CHARACTER_BLOCKS] =
	{
		function_1e4990, function_1e4a10, character_get_difficulty_values,
		(t_block)function_1e5160, function_1e4a50, function_1e4a90, character_vehicle_settings_get, function_1e4b10,
	};

	if (which < 0 || which >= NUMBER_OF_H2D_CHARACTER_BLOCKS)
		return H2D_BAD_ARGUMENT;
	H2D_ANSWER(blocks[which](character_tag));
}

extern "C" int h2d_character_variant_block(long character_tag, short which, unsigned long *address)
{
	typedef void *(*t_variant_block)(long);
	static t_variant_block const blocks[k_character_variant_block_count] =
	{
		function_1e4b50, function_1e5030, function_1e4be0, function_1e4f90, function_1e4c70,
		function_1e4d10, function_1e4ef0, function_1e4db0, function_1e4e50, function_1e50c0,
	};

	if (which < 0 || which >= k_character_variant_block_count)
		return H2D_BAD_ARGUMENT;
	H2D_ANSWER((h2d_actor_of(character_tag), blocks[which](0)));
}

extern "C" int h2d_character_weapon(long character_tag, long weapon_tag, unsigned long *address)
{
	H2D_ANSWER((h2d_actor_of(character_tag), function_1e5280(0, weapon_tag)));
}

extern "C" int h2d_character_firing_pattern(long character_tag, long weapon_tag, unsigned long *address)
{
	H2D_ANSWER((h2d_actor_of(character_tag), actor_get_character_weapon_extra(0, weapon_tag)));
}

extern "C" int h2d_character_object(long character_tag, long definition_tag, unsigned long *address)
{
	H2D_ANSWER((h2d_actor_of(character_tag), function_1e5450(0, definition_tag)));
}

extern "C" int h2d_character_grenade(long character_tag, short grenade_type, unsigned long *address)
{
	H2D_ANSWER(character_grenade_settings_get(character_tag, grenade_type));
}

/* (+0x26C, upstream's "unknown26c": the actor's vehicle - ai.cpp 0x1c89b0 compares it with a player's
   vehicle -, any object index standing for one) */
extern "C" int h2d_character_situation(long character_tag, int in_vehicle, short status, unsigned long *address)
{
	H2D_ANSWER((h2d_actor_of(character_tag)->unknown26c = in_vehicle ? 0 : NONE,
		actor_datum_get(0)->value086 = status, actor_get_character_situation_entry(0)));
}
