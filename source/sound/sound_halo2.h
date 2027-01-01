/*
SOUND_HALO2.H

Halo 2's sound system (docs/halo2-engine.md, kind 1 beside Halo 1's
sound/sound_manager.c and sound_dsound_xbox.c): the Xbox's order over our
mixer, the one audio system (port/linux/src/dsound_sdl.c gives the
DirectSound streams the Xbox's driver fed).

What is here: K sound_system_initialize, dispose, reset_for_map,
fade_out_and_stop_all and update, the sound cache's frame, the ADPCM
stream codec (packets straight from the cache) and the looping sound's
tracks a level's background sound starts. On an MCC map a voice's source
is MCC's own sound decoded to PCM (sound_mcc_halo2.h) on a PCM stream of
the same mixer. What comes with its system is
said where it goes.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/sound/sound_playback.cpp, K/src/sound/sound_stream_codecs.cpp,
K/src/sound/sound_permutation_selection.cpp, K/src/sound/looping_sounds.cpp,
K/src/main/program_lifecycle.cpp, K/src/main/game_subsystem_callbacks.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SOUND_HALO2_H
#define __SOUND_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- prototypes/SOUND_HALO2.C */

/* (ours) whether the system has the device: K sets hardware_available
always; a headless run without sound (the engine's tests) leaves it off,
so the system and the cache start but no stream is made */
void sound_halo2_set_hardware_available(boolean available);

/* K sound_system_initialize @retail 0x1253d0: counted, as K
program_initialize and the subsystem table's row both call it; the cache
and the device's streams the first time */
void sound_halo2_system_initialize(void);
/* K sound_system_dispose */
void sound_halo2_system_dispose(void);
/* K sound_system_reset_for_map @retail 0x125690 (the row's map_begin): the
map's sound globals, playback enabled, the clock from zero, the cache's
files the map's */
void sound_halo2_system_reset_for_map(void);
/* K sound_system_fade_out_and_stop_all (the row's map_end): every voice
stopped, playback off until the next map, the cache's chunks given back */
void sound_halo2_system_fade_out_and_stop_all(void);
/* K sound_update_locations @retail 0x125920 (the row's bsp_begin) */
void sound_halo2_update_locations(void);
/* K sound_system_update @retail 0x125b40: one frame, after the render */
void sound_halo2_system_update(void);

/* K sound_system_available @retail 0x125a60 */
boolean sound_halo2_system_available(void);

/* (for the tests and the log) the voices playing, the packets given to the
device and the chunks it gave back */
long sound_halo2_voices_playing(void);
long sound_halo2_packets_submitted(void);
long sound_halo2_chunks_finished(void);

#endif

#endif
