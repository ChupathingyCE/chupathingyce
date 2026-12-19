/* projectiles_api.cpp: Project Ark's glue (not upstream code): upstream's
   src/projectiles.cpp in one unit with its API wrapper (h2d_api.h), so the wrapper sees
   the unit's own types */

#include "projectiles.cpp"
#include "h2d_glue.h"

/* 0xfd4c0 */
extern "C" int h2d_projectile_material_response(long projectile_tag, short material_index, long *response_index)
{
	s_projectile_definition const *definition = (s_projectile_definition const *)h2d_tag_data(projectile_tag, 'proj');

	*response_index = NONE;
	if (!definition)
		return H2D_BAD_ARGUMENT;
	H2D_CALL(
	{
		s_projectile_material_response *response = projectile_get_material_response(definition,
			c_type_47f957(material_index));

		if (response != &g_547660)
			*response_index = (long)(((byte *)response - definition->material_responses) / (long)sizeof(*response));
	});
	return *response_index == NONE ? H2D_NONE : H2D_OK;
}
