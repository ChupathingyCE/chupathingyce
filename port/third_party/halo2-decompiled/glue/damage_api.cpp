/* damage_api.cpp: Project Ark's glue (not upstream code): upstream's src/damage.cpp in
   one unit with its API wrapper (h2d_api.h) */

#include "damage.cpp"
#include "h2d_glue.h"

/* 0xd5bc0 */
extern "C" int h2d_damage_table_multiplier(unsigned long group_a, unsigned long group_b, unsigned long armor_a,
	unsigned long armor_b, float *multiplier)
{
	*multiplier = 1.0f;
	if (h2d_attached && (!g_4e034c || !g_4e034c->damage_table))
		return H2D_NONE;
	H2D_CALL(
	{
		*multiplier = function_d5bc0((string_handle)group_a, (string_handle)group_b, (string_handle)armor_a,
			(string_handle)armor_b);
	});
	return H2D_OK;
}
