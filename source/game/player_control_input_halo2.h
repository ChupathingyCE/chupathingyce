/*
PLAYER_CONTROL_INPUT_HALO2.H

Halo 2's live input (ours, over Kirk's gamepad read): the platform's
keyboard, mouse and controller, through the same bindings and settings
Halo 1 reads (controls.* and input.* in config.toml), into a local user's
control state, as K player_control_read_gamepad fills it each frame. The
tick's action is then built from that state as before
(player_control_halo2_build_action).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/players/player_control_gamepad_input.cpp,
player_control_view.cpp, player_control_action_builder.cpp,
input_gamepad_preferences.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PLAYER_CONTROL_INPUT_HALO2_H
#define __PLAYER_CONTROL_INPUT_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* what a frame's read found, for the log and the tests (ours) */
struct player_control_input_halo2_sample
{
	real yaw_delta;
	real pitch_delta;
	real forward;
	real left;
	unsigned long buttons;
	short interaction_flags;
	boolean pause_pressed;
};

/* the platform's devices read (the caller pumped them: input_update) into
local user user_index's control state, frame_seconds of real time since
the last read; the pause press (Start, the pause key) comes back in the
sample and moves nothing. FALSE with no such user */
boolean player_control_input_halo2_read(long user_index, real frame_seconds,
	struct player_control_input_halo2_sample *sample);
/* the state's movement, buttons and triggers let go (a pause, a lost
focus), its view kept */
void player_control_input_halo2_release(long user_index);

#endif

#endif
