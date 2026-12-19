/* weapons_api.cpp: Project Ark's glue (not upstream code): upstream's src/weapons.cpp in
   one unit with its API wrapper (h2d_api.h) */

#include "weapons.cpp"
#include "h2d_glue.h"

/* 0x103e60, 0x103f60 (0x103dd0): a scratch weapon (object 0) of the tag, its barrel
   let go */
extern "C" int h2d_barrel_recovery(long weapon_tag, short barrel_index, short ticks_per_second, float *accumulator,
	short *hard_ticks, short *soft_ticks)
{
	s_weapon_definition const *definition = (s_weapon_definition const *)h2d_tag_data(weapon_tag, 'weap');

	*hard_ticks = *soft_ticks = 0;
	if (!definition || barrel_index < 0 || barrel_index >= definition->barrel_count || barrel_index >= 2)
		return H2D_BAD_ARGUMENT;
	H2D_CALL(
	{
		s_weapon *weapon = (s_weapon *)h2d_scratch_object(sizeof(s_weapon));
		s_weapon_barrel *barrel = &weapon->barrels[barrel_index];

		h2d_scratch_time(ticks_per_second);
		weapon->definition_index = weapon_tag;
		barrel->accumulator = *accumulator;
		barrel->state = 1;
		function_103e60(0, barrel_index);
		*hard_ticks = barrel->ticks;
		function_103f60(0, barrel_index);
		*soft_ticks = barrel->state == 3 ? barrel->ticks : 0;
		*accumulator = barrel->accumulator;
	});
	return H2D_OK;
}
