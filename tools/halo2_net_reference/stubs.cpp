/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
/* Kirk's functions the ported codecs' files reach but the compared messages never call */
#include "base_definitions.h"
#include "bitstream.h"
#include "bitstream_vectors.h"
#include "network_message_types.h"
#include "simulation_message_codecs.h"
#include "network_session_description.h"
#include "vector_magnitudes.h"
#include <stdlib.h>
#define NEVER { abort(); }
bool simulation_update_actions_are_close(void *, void *) NEVER
#include "simulation_update_encoding.h"
#include "real_math_types.h"
#include "data_array.h"
#include "globals.h"
int __fastcall direction_pack_unit_vector(vector3f const *) NEVER
real __fastcall direction_unpack_unit_vector(dword, vector3f *) NEVER
real __fastcall vector3f_normalize_get_length(vector3f *) NEVER
bool vector3f::quantized_equal(vector3f const *) const NEVER
vector3f *g_real_math_forward3d, *g_real_math_left3d, *g_real_math_up3d;
/* the tables the action decoder reads: set by kirk_reference.cpp */
s_record_pool *g_player_records, *g_object_headers;
/* the reset to Slayer's defaults that the variant check makes on its copy: no globals tag, no name */
#include "localized_string_tables.h"
s_tag_instance *g_tag_instances;
s_tag_header_globals *g_globals_tag;
void __fastcall localized_text_copy(int, int, word *) NEVER
