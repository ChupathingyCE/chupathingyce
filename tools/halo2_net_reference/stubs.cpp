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
void player_action_encode(s_bitstream *, s_player_action *) NEVER
byte player_action_decode(s_bitstream *, s_player_action *) NEVER
bool player_action_copy_if_close(s_player_action *, s_player_action *) NEVER
bool simulation_update_actions_are_close(void *, void *) NEVER
void game_results_update_encode(s_bitstream *, void *) NEVER
byte game_results_update_decode(s_bitstream *, void *) NEVER
void __stdcall session_description_encode(s_bitstream *, void *) NEVER
bool __stdcall session_description_decode(s_bitstream *, void *) NEVER
#include "simulation_update_encoding.h"
#include "real_math_types.h"
void __fastcall simulation_update_encode(s_bitstream *, void *) NEVER
bool __fastcall simulation_update_decode(s_bitstream *, void *) NEVER
int __fastcall direction_pack_unit_vector(vector3f const *) NEVER
real __fastcall direction_unpack_unit_vector(dword, vector3f *) NEVER
real __fastcall vector3f_normalize_get_length(vector3f *) NEVER
bool vector3f::quantized_equal(vector3f const *) const NEVER
vector3f *g_real_math_forward3d, *g_real_math_left3d, *g_real_math_up3d;
