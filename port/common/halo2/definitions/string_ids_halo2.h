/*
STRING_IDS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
string ids the game code names, and the resolver that makes them right on
MCC maps.

A string id is a string's length in its high byte and its number in the
map's string table below (K/include/base/string_handles.h). Kirk's
constants are the Xbox's numbers. MCC's string table keeps the Xbox's
early strings where they were, but not the later ones: Xbox 0xA000521
"walk_front" (K _animation_move_forward_slow) is MCC's "symbol_y", and 119
of Kirk's 217 constants have another number on MCC. So code that compares
a tag's string id with one of Kirk's constants asks for the map's number:

	if (name == string_id_halo2_resolve(_halo2_animation_move_forward_slow))

On Xbox maps the resolver gives the constant back. On MCC maps it gives
the id of the same text in the map's own string table, found once for each
map loaded (string_ids_halo2.c), or NONE (logged once) if the map has no such
string or the constant isn't one of Kirk's.

The constants are Kirk's, with his names after a _halo2 prefix (Halo 1's
code has names of its own), and his numbers: HALO2_STRING_ID_LIST lists
them with their text.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/base/string_handles.h. The text and the resolver are ours.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __STRING_IDS_HALO2_H
#define __STRING_IDS_HALO2_H
#pragma once

/* ---------- constants */

/* K enum string_handle (K/include/base/string_handles.h @3768648), in its
order, with each id's text in the Xbox maps' string table: generated from
Kirk's header and the Xbox Lockout's string table, and checked against the
Xbox and MCC maps by tools/test_halo2_string_ids.py */
#define HALO2_STRING_ID_LIST(ENTRY) \
	ENTRY(_marker_effect_normal, 0x60000b8, "normal") \
	ENTRY(_marker_effect_direction, 0x700054c, "forward") \
	ENTRY(_marker_effect_reverse, 0x8000550, "backward") \
	ENTRY(_marker_effect_reflection, 0xa0000bf, "reflection") \
	ENTRY(_marker_effect_down, 0x70000c0, "gravity") \
	ENTRY(_marker_effect_up, 0x20000ca, "up") \
	ENTRY(_marker_effect_node_zero_fallback, 0x400054f, "root") \
	ENTRY(_marker_effect_given_at_start, 0x700054e, "replace") \
	ENTRY(_shader_input_system_age, 0x3000577, "age") \
	ENTRY(_shader_input_system_random_0, 0xd00069e, "random_seed_1") \
	ENTRY(_shader_input_system_random_1, 0xd00069f, "random_seed_2") \
	ENTRY(_string_id_current, 0x7000101, "current") \
	ENTRY(_string_id_default, 0x7000001, "default") \
	ENTRY(_string_id_any, 0x30000d9, "any") \
	ENTRY(_animation_mode_default, 0x6000086, "combat") \
	ENTRY(_animation_mode_after_script, 0x6000085, "patrol") \
	ENTRY(_animation_mode_crouched, 0x6000087, "crouch") \
	ENTRY(_animation_mode_retreat, 0x4000089, "flee") \
	ENTRY(_animation_mode_impulse_reaction, 0x70000c9, "stunned") \
	ENTRY(_unit_mode_skip_idle_turn, 0x7000039, "flaming") \
	ENTRY(_unit_mode_ignores_facing, 0x6000084, "asleep") \
	ENTRY(_animation_mode_menu_preview, 0x20001b3, "ui") \
	ENTRY(_animation_default_weapon_class, 0x7000083, "unarmed") \
	ENTRY(_animation_dual_weapon_class, 0x400054b, "dual") \
	ENTRY(_animation_turn_left, 0x900000e, "turn_left") \
	ENTRY(_animation_turn_right, 0xa00000f, "turn_right") \
	ENTRY(_unit_function_boost, 0x5000581, "boost") \
	ENTRY(_animation_gesture_directed_1, 0x900077e, "shakefist") \
	ENTRY(_animation_gesture_immediate_2, 0x5000768, "cheer") \
	ENTRY(_animation_gesture_directed_5, 0x5000769, "taunt") \
	ENTRY(_animation_gesture_directed_6, 0x500076a, "brace") \
	ENTRY(_animation_gesture_directed_7, 0x500076b, "point") \
	ENTRY(_animation_gesture_immediate_8, 0x400076c, "hold") \
	ENTRY(_animation_gesture_directed_9, 0x400076d, "wave") \
	ENTRY(_animation_gesture_directed_10, 0x700076e, "advance") \
	ENTRY(_animation_gesture_immediate_11, 0x800076f, "fallback") \
	ENTRY(_animation_idle, 0x400000c, "idle") \
	ENTRY(_animation_random_idle, 0x600005f, "posing") \
	ENTRY(_animation_surprise_front, 0xe00002a, "surprise_front") \
	ENTRY(_animation_surprise_rear, 0xd00002b, "surprise_back") \
	ENTRY(_animation_move_forward, 0xa000014, "move_front") \
	ENTRY(_animation_move_back, 0x9000015, "move_back") \
	ENTRY(_animation_move_left, 0x9000016, "move_left") \
	ENTRY(_animation_move_right, 0xa000017, "move_right") \
	ENTRY(_animation_dive_forward, 0xa000010, "dive_front") \
	ENTRY(_animation_dive_back, 0x9000011, "dive_back") \
	ENTRY(_animation_dive_left, 0x9000012, "dive_left") \
	ENTRY(_animation_dive_right, 0xa000013, "dive_right") \
	ENTRY(_animation_evade_left, 0xa00002d, "evade_left") \
	ENTRY(_animation_evade_right, 0xb00002e, "evade_right") \
	ENTRY(_animation_move_forward_slow, 0xa000521, "walk_front") \
	ENTRY(_animation_move_back_slow, 0x9000522, "walk_back") \
	ENTRY(_animation_move_left_slow, 0x9000523, "walk_left") \
	ENTRY(_animation_move_right_slow, 0xa000524, "walk_right") \
	ENTRY(_animation_prepare_jump, 0xa00003e, "leap_start") \
	ENTRY(_animation_rising, 0xd00003f, "leap_airborne") \
	ENTRY(_animation_airborne, 0x800001e, "airborne") \
	ENTRY(_animation_landing_0, 0x900001f, "land_soft") \
	ENTRY(_animation_landing_1, 0x9000020, "land_hard") \
	ENTRY(_animation_landing_attack, 0x90006b2, "leap_land") \
	ENTRY(_animation_mode_flying, 0x6000542, "flight") \
	ENTRY(_animation_takeoff, 0x7000543, "takeoff") \
	ENTRY(_animation_land, 0x400069d, "land") \
	ENTRY(_animation_mode_vertical, 0x50000cb, "climb") \
	ENTRY(_animation_enter_vertical, 0x60000cc, "attach") \
	ENTRY(_animation_exit_vertical, 0x60000cd, "detach") \
	ENTRY(_animation_vault, 0x5000281, "vault") \
	ENTRY(_animation_climb, 0x5000534, "hoist") \
	ENTRY(_animation_smash_ahead_or_left, 0xa00022d, "smash_left") \
	ENTRY(_animation_smash_right, 0xb00022e, "smash_right") \
	ENTRY(_animation_enter, 0x5000049, "enter") \
	ENTRY(_animation_seat_entry_1, 0x7000679, "enter_a") \
	ENTRY(_animation_seat_entry_2, 0x700067a, "enter_b") \
	ENTRY(_animation_seat_entry_3, 0x700067b, "enter_c") \
	ENTRY(_animation_seat_entry_4, 0x700067c, "enter_d") \
	ENTRY(_animation_exit, 0x400004a, "exit") \
	ENTRY(_animation_board, 0x50000c3, "board") \
	ENTRY(_animation_eject, 0x80000c4, "ejection") \
	ENTRY(_animation_open, 0x700005c, "opening") \
	ENTRY(_animation_close, 0x700005d, "closing") \
	ENTRY(_animation_squad_spawn, 0x800061e, "emitting") \
	ENTRY(_animation_cover_1, 0x110001b4, "corner_cover_left") \
	ENTRY(_animation_cover_2, 0x120001b5, "corner_cover_right") \
	ENTRY(_animation_cover_3, 0xc0006c3, "bunker_cover") \
	ENTRY(_animation_peek_1, 0x10000229, "corner_open_left") \
	ENTRY(_animation_peek_2, 0x1100022a, "corner_open_right") \
	ENTRY(_animation_peek_3, 0xb0006c4, "bunker_open") \
	ENTRY(_animation_perch_0, 0xf000545, "perch_wall_left") \
	ENTRY(_animation_perch_1, 0x10000546, "perch_wall_right") \
	ENTRY(_animation_perch_2, 0x11000555, "perch_wall_center") \
	ENTRY(_animation_perch_3, 0x12000547, "perch_wall_ceiling") \
	ENTRY(_animation_flinch, 0x700002c, "berserk") \
	ENTRY(_animation_soft_flinch, 0x600008b, "s_ping") \
	ENTRY(_animation_hard_flinch, 0x600008c, "h_ping") \
	ENTRY(_animation_scripted, 0xe0000c2, "user_animation") \
	ENTRY(_animation_overlay_default, 0x400004c, "talk") \
	ENTRY(_animation_overlay_forward_acceleration, 0xe000044, "acc_front_back") \
	ENTRY(_animation_overlay_sideways_acceleration, 0xe000045, "acc_left_right") \
	ENTRY(_animation_overlay_vertical_acceleration, 0xb000046, "acc_up_down") \
	ENTRY(_animation_death_airborne, 0xd000042, "airborne_dead") \
	ENTRY(_animation_death_grounded, 0xc000043, "landing_dead") \
	ENTRY(_animation_revival_hold_0, 0xc0005b7, "thrash_front") \
	ENTRY(_animation_revival_hold_1, 0xb0005b8, "thrash_back") \
	ENTRY(_animation_revival_release, 0xf00003a, "resurrect_front") \
	ENTRY(_animation_revival_end_alternate, 0xe00003b, "resurrect_back") \
	ENTRY(_animation_draw, 0x5000024, "ready") \
	ENTRY(_animation_draw_alternate, 0x1000006e, "ready_overheated") \
	ENTRY(_animation_put_away, 0x8000025, "put_away") \
	ENTRY(_animation_fire_0, 0x6000006, "fire_1") \
	ENTRY(_animation_fire_1, 0x6000007, "fire_2") \
	ENTRY(_animation_reload_0, 0x8000002, "reload_1") \
	ENTRY(_animation_reload_1, 0x8000003, "reload_2") \
	ENTRY(_animation_chamber_0, 0x9000004, "chamber_1") \
	ENTRY(_animation_chamber_1, 0x9000005, "chamber_2") \
	ENTRY(_animation_charge_0, 0x9000008, "charged_1") \
	ENTRY(_animation_charge_1, 0x9000009, "charged_2") \
	ENTRY(_animation_overheat, 0xb00006d, "overheating") \
	ENTRY(_animation_overheated, 0xa000066, "overheated") \
	ENTRY(_animation_recover, 0x8000071, "o_h_exit") \
	ENTRY(_animation_offhand_draw, 0xa000537, "ready_left") \
	ENTRY(_animation_offhand_draw_alternate, 0x15000538, "ready_left_overheated") \
	ENTRY(_animation_offhand_put_away, 0xd000539, "put_away_left") \
	ENTRY(_animation_offhand_fire_0, 0xb00053e, "fire_1_left") \
	ENTRY(_animation_offhand_fire_1, 0xb00053f, "fire_2_left") \
	ENTRY(_animation_offhand_reload_0, 0xd00053a, "reload_1_left") \
	ENTRY(_animation_offhand_reload_1, 0xd00053b, "reload_2_left") \
	ENTRY(_animation_offhand_chamber_0, 0xe00053c, "chamber_1_left") \
	ENTRY(_animation_offhand_chamber_1, 0xe00053d, "chamber_2_left") \
	ENTRY(_animation_offhand_charge_0, 0xe000540, "charged_1_left") \
	ENTRY(_animation_offhand_charge_1, 0xe000541, "charged_2_left") \
	ENTRY(_animation_offhand_overheat, 0x1000067e, "overheating_left") \
	ENTRY(_animation_offhand_overheated, 0xf00067f, "overheated_left") \
	ENTRY(_animation_offhand_recover, 0xd000680, "o_h_exit_left") \
	ENTRY(_animation_failed_shot_0, 0x900006a, "misfire_1") \
	ENTRY(_animation_failed_shot_1, 0x900006b, "misfire_2") \
	ENTRY(_animation_first_person_reload_empty, 0xc000064, "reload_empty") \
	ENTRY(_animation_first_person_reload_partial, 0xb000065, "reload_full") \
	ENTRY(_animation_first_person_reload_first_stage, 0xc0005ae, "reload_enter") \
	ENTRY(_animation_first_person_reload_later_stage_empty, 0x150005af, "reload_continue_empty") \
	ENTRY(_animation_first_person_reload_later_stage_partial, 0x140005b0, "reload_continue_full") \
	ENTRY(_animation_first_person_reload_end, 0xb0005b1, "reload_exit") \
	ENTRY(_animation_first_person_charge, 0xb000067, "overcharged") \
	ENTRY(_animation_plant_weapon, 0x60006ac, "deploy") \
	ENTRY(_animation_throw_grenade, 0xd000021, "throw_grenade") \
	ENTRY(_animation_throw_grenade_alternate, 0x1000006c, "throw_overheated") \
	ENTRY(_animation_melee, 0x500000a, "melee") \
	ENTRY(_animation_melee_variant_1, 0xa0005b9, "melee_back") \
	ENTRY(_animation_melee_variant_2, 0xe00067d, "melee_off_hand") \
	ENTRY(_animation_melee_variant_3, 0xc0006cd, "melee_tackle") \
	ENTRY(_animation_melee_rising, 0xa000040, "leap_melee") \
	ENTRY(_animation_melee_airborne, 0xe000038, "melee_airborne") \
	ENTRY(_animation_melee_flurry, 0xc0006b3, "melee_flurry") \
	ENTRY(_animation_melee_first, 0xc000073, "melee_1sthit") \
	ENTRY(_animation_melee_after_first, 0x11000074, "melee_1sthit2idle") \
	ENTRY(_animation_melee_second, 0xc000075, "melee_2ndhit") \
	ENTRY(_animation_melee_after_second, 0x11000076, "melee_2ndhit2idle") \
	ENTRY(_animation_melee_third, 0xc000077, "melee_3rdhit") \
	ENTRY(_animation_melee_random_0, 0xe000607, "melee_strike_1") \
	ENTRY(_animation_melee_random_1, 0xe000608, "melee_strike_2") \
	ENTRY(_animation_melee_random_2, 0xe000609, "melee_strike_3") \
	ENTRY(_animation_melee_random_3, 0xe00060a, "melee_strike_4") \
	ENTRY(_animation_lunge, 0xa0005bb, "melee_dash") \
	ENTRY(_animation_lunge_strike, 0xb0005b2, "melee_lunge") \
	ENTRY(_animation_airborne_lunge, 0x130005bc, "melee_dash_airborne") \
	ENTRY(_animation_airborne_lunge_strike, 0x140005b3, "melee_lunge_airborne") \
	ENTRY(_marker_unit_body, 0x40000bd, "body") \
	ENTRY(_marker_item_ground, 0xc0000c1, "ground_point") \
	ENTRY(_marker_head, 0x4000095, "head") \
	ENTRY(_marker_unspecified, 0x600008a, "unused") \
	ENTRY(_marker_grenade, 0x9000100, "left_hand") \
	ENTRY(_marker_revival_hold_0, 0xf0005b4, "infection_front") \
	ENTRY(_marker_revival_hold_1, 0xe0005b5, "infection_back") \
	ENTRY(_marker_weapon_deployment, 0xc0006ad, "vehicle_root") \
	ENTRY(_hud_function_alternate_style, 0x90005ce, "hud_elite") \
	ENTRY(_hud_function_widget_input_0, 0xa0005cf, "hud_input1") \
	ENTRY(_hud_function_widget_input_1, 0xa0005d0, "hud_input2") \
	ENTRY(_hud_function_widget_input_2, 0xa0005d1, "hud_input3") \
	ENTRY(_hud_function_widget_input_3, 0xa0005d2, "hud_input4") \
	ENTRY(_hud_function_marker_opacity, 0xc0005cb, "hud_wp_alpha") \
	ENTRY(_hud_function_icon_timer_fraction, 0xc0005cc, "hud_wp_theta") \
	ENTRY(_hud_function_marker_input, 0xd0005ca, "hud_wp_os_amt") \
	ENTRY(_hud_function_marker_fill_fraction, 0xe0005cd, "hud_wp_arrow_t") \
	ENTRY(_hud_function_level_range_fraction, 0x11000600, "emblem_rank_index") \
	ENTRY(_hud_function_appearance_one, 0xd0005ff, "emblem_active") \
	ENTRY(_hud_function_emblem_foreground, 0x170005fa, "emblem_foreground_index") \
	ENTRY(_hud_function_emblem_background, 0x170005fb, "emblem_background_index") \
	ENTRY(_hud_function_appearance_bit_0_clear, 0x180005fc, "emblem_toggle_foreground") \
	ENTRY(_hud_function_appearance_bit_1_sign, 0x1d0005fd, "emblem_foreground_map_scale_x") \
	ENTRY(_hud_function_appearance_bit_2_sign, 0x1d0005fe, "emblem_background_map_scale_x") \
	ENTRY(_saved_game_label_default_profile, 0x1b0006e8, "default_player_profile_name") \
	ENTRY(_saved_game_label_profile, 0x1b0006e9, "player_profile_display_name") \
	ENTRY(_saved_game_label_slayer, 0x130006ea, "slayer_display_name") \
	ENTRY(_saved_game_label_king_of_the_hill, 0x110006eb, "koth_display_name") \
	ENTRY(_saved_game_label_race, 0x110006ec, "race_display_name") \
	ENTRY(_saved_game_label_oddball, 0x140006ed, "oddball_display_name") \
	ENTRY(_saved_game_label_juggernaut, 0x170006ee, "juggernaut_display_name") \
	ENTRY(_saved_game_label_headhunter, 0x170006ef, "headhunter_display_name") \
	ENTRY(_saved_game_label_capture_the_flag, 0x100006f0, "ctf_display_name") \
	ENTRY(_saved_game_label_assault, 0x140006f1, "assault_display_name") \
	ENTRY(_saved_game_label_territories, 0x180006f2, "territories_display_name") \
	ENTRY(_saved_game_label_playlist, 0x150006f3, "playlist_display_name") \
	ENTRY(_variant_default_name_slayer, 0xe000780, "variant_slayer") \
	ENTRY(_variant_default_name_oddball, 0xf000781, "variant_oddball") \
	ENTRY(_variant_default_name_juggernaut, 0x12000783, "variant_juggernaut") \
	ENTRY(_variant_default_name_king_of_the_hill, 0xc000782, "variant_king") \
	ENTRY(_variant_default_name_capture_the_flag, 0xb00077f, "variant_ctf") \
	ENTRY(_variant_default_name_assault, 0xf000785, "variant_assault") \
	ENTRY(_variant_default_name_territories, 0x13000784, "variant_territories") \
	ENTRY(_match_engine_label_capture_the_flag, 0x1000010d, "capture_the_flag") \
	ENTRY(_match_engine_label_slayer, 0x600010f, "slayer") \
	ENTRY(_match_engine_label_oddball, 0x7000110, "oddball") \
	ENTRY(_match_engine_label_king_of_the_hill, 0x10000111, "king_of_the_hill") \
	ENTRY(_match_engine_label_juggernaut, 0xa000113, "juggernaut") \
	ENTRY(_match_engine_label_territories, 0xb000115, "territories") \
	ENTRY(_match_engine_label_assault, 0x700010e, "assault") \
	ENTRY(_match_engine_label_king_short, 0x4000237, "koth") \
	ENTRY(_match_engine_label_ctf_short, 0x3000439, "ctf") \

/* Kirk's string id constants kept outside string_handles.h, with the
file each is in (@3768648) and the Xbox's text; the same checks */
#define HALO2_STRING_ID_OTHER_LIST(OTHER) \
	OTHER(_animation_on_live_biped, 0x1000003c, "melee_continuous", "include/characters/unit_animation_control.h") \
	OTHER(_object_function_one, 0x30005a6, "one", "include/objects/object_function_lookup.h") \
	OTHER(_object_function_zero, 0x40005a7, "zero", "include/objects/object_function_lookup.h") \
	OTHER(_object_function_alive, 0x500055b, "alive", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_heading, 0x700055c, "compass", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_variant, 0x700055d, "variant", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_holiday, 0x70006ba, "holiday", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_loud_shot, 0x90006b5, "all_quiet", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_clock_hour, 0xa0006b6, "time_hours", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_constant_one_6b9, 0xa0006b9, "morse_code", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_clock_minute, 0xc0006b7, "time_minutes", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_clock_second, 0xc0006b8, "time_seconds", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_body_vitality, 0xd000558, "body_vitality", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_shield_vitality, 0xf000559, "shield_vitality", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_random, 0xf0005aa, "random_constant", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_shield_empty, 0xf0005ac, "shield_depleted", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_constant_one_6b4, 0x100006b4, "electrical_power", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_recent_body_damage, 0x13000556, "current_body_damage", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_light_switch, 0x130006bb, "flashlights_allowed", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_recent_shield_damage, 0x15000557, "current_shield_damage", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_excess_shield, 0x1800055a, "object_overshield_amount", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_script_0, 0x1a00071a, "scripted_object_function_a", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_script_1, 0x1a00071b, "scripted_object_function_b", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_script_2, 0x1a00071c, "scripted_object_function_c", "src/objects/object_base_type.cpp") \
	OTHER(_object_function_script_3, 0x1a00071d, "scripted_object_function_d", "src/objects/object_base_type.cpp") \
	OTHER(_unit_function_living, 0x90005a1, "can_blink", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_open, 0x90006aa, "unit_open", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_closed, 0xb0006ab, "unit_closed", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_aim_speed, 0xd00059d, "aiming_change", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_overlay_weight, 0xe00059f, "mouth_aperture", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_vertical_throttle, 0xf0006bf, "vertical_thrust", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_driver_power, 0x1100059b, "driver_seat_power", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_gunner_power, 0x1100059c, "gunner_seat_power", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_driver_or_control, 0x140005a2, "driver_seat_occupied", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_gunner, 0x140005a3, "gunner_seat_occupied", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_flashlight, 0x160005a0, "integrated_light_power", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_horizontal_aim_speed, 0x1800059e, "horizontal_aiming_change", "src/characters/unit_object_type.cpp") \
	OTHER(_unit_function_camouflage, 0x11000088, "active_camouflage", "include/characters/unit_object_type.h") \
	OTHER(_unit_function_weapon_output, 0x130005a8, "weapon_illumination", "src/characters/unit_object_type.cpp") \
	OTHER(_weapon_function_shot_charge_or_heat, 0xc000569, "illumination", "include/weapons/weapons.h") \
	OTHER(_unit_function_barrel_cycle, 0xb0005a9, "barrel_spin", "include/weapons/weapons.h") \
	OTHER(_weapon_function_enabled_output, 0x1d0007ba, "warthog_chaingun_illumination", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_heat, 0x4000567, "heat", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_switch, 0x5000081, "power", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_battery_ready, 0x9000568, "turned_on", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_bomb_armed, 0xd0006e7, "bomb_is_armed", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_bomb_arming, 0xe0006e6, "bomb_is_arming", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_bomb_unarmed, 0xf0006e5, "bomb_is_unarmed", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_bomb_arming_progress, 0x120006e4, "bomb_arming_amount", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_recent_fire_0, 0xe000572, "primary_firing", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_recent_fire_1, 0x10000573, "secondary_firing", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_charge_0, 0xf000574, "primary_charged", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_charge_1, 0x11000575, "secondary_charged", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_magazine_fraction_0, 0x1200056a, "primary_ammunition", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_magazine_fraction_1, 0x1400056d, "secondary_ammunition", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_firing_level_0, 0x14000570, "primary_rate_of_fire", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_firing_level_1, 0x16000571, "secondary_rate_of_fire", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_shot_pulse_0, 0x1500056e, "primary_ejection_port", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_shot_pulse_1, 0x1700056f, "secondary_ejection_port", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_primary_pressed, 0x14000578, "primary_trigger_down", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_secondary_pressed, 0x16000579, "secondary_trigger_down", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_rounds_ones, 0x1700056b, "primary_ammunition_ones", "src/weapons/weapons.cpp") \
	OTHER(_weapon_function_rounds_tens, 0x1700056c, "primary_ammunition_tens", "src/weapons/weapons.cpp") \
	OTHER(_biped_function_flight_speed_fraction, 0xc0005a4, "flying_speed", "src/characters/biped_object_callbacks.cpp") \
	OTHER(_projectile_function_lifetime, 0xe000562, "time_remaining", "src/weapons/projectiles.cpp") \
	OTHER(_projectile_function_tracer, 0x6000564, "tracer", "src/weapons/projectiles.cpp") \
	OTHER(_projectile_function_range_fraction, 0xf000563, "range_remaining", "src/weapons/projectiles.cpp") \
	OTHER(_projectile_function_acceleration, 0x12000565, "acceleration_range", "src/weapons/projectiles.cpp") \
	OTHER(_projectile_function_attached, 0x11000566, "projectile_attach", "src/weapons/projectiles.cpp") \
	OTHER(_marker_control_facing, 0x500008f, "front", "src/objects/devices.cpp") \
	OTHER(_device_position_node, 0xd000533, "origin_marker", "src/objects/devices.cpp") \
	OTHER(_device_function_locked, 0x6000560, "locked", "src/objects/devices.cpp") \
	OTHER(_device_string_position, 0x8000080, "position", "src/objects/devices.cpp") \
	OTHER(_device_function_delay_fraction, 0x5000561, "delay", "src/objects/devices.cpp") \
	OTHER(_device_function_at_or_below_open_threshold, 0x40005ab, "loop", "src/objects/devices.cpp") \
	OTHER(_device_function_power_speed_ratio, 0xf00055e, "change_in_power", "src/objects/devices.cpp") \
	OTHER(_device_function_position_speed_ratio, 0x1200055f, "change_in_position", "src/objects/devices.cpp") \
	OTHER(_marker_machine_one_sided, 0x7000686, "one_way", "src/objects/machine_object_type.cpp") \
	OTHER(_animation_move_up, 0x800001c, "climb_up", "include/characters/unit_animation_control.h") \
	OTHER(_animation_move_down, 0xa00001d, "climb_down", "include/characters/unit_animation_control.h") \
	OTHER(_animation_move_direction_6, 0xd000035, "stunned_right", "include/characters/unit_animation_control.h") \
	OTHER(_animation_move_direction_7, 0xc000034, "stunned_left", "include/characters/unit_animation_control.h") \
	OTHER(_animation_move_direction_8, 0xd000032, "stunned_front", "include/characters/unit_animation_control.h") \
	OTHER(_animation_move_direction_9, 0xc000033, "stunned_back", "include/characters/unit_animation_control.h") \
	OTHER(_animation_on_dead_biped, 0x700003d, "feeding", "src/characters/bipeds.cpp") \
	OTHER(_animation_play_once, 0x700000d, "gesture", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_gesture_other, 0xa000767, "shake_fist", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_smash_other, 0xd00022c, "smash_forward", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_indexed_death, 0x600008d, "s_kill", "src/characters/unit_animation_control.cpp") \
	OTHER(_marker_toss_default, 0x4000023, "drop", "src/characters/unit_object_type.cpp") \
	OTHER(_marker_toss_fallback, 0xa000798, "right_hand", "src/characters/unit_object_type.cpp") \
	OTHER(_marker_toss_dual_primary, 0xa0005ad, "drop_right", "src/characters/unit_object_type.cpp") \
	OTHER(_marker_toss_offhand, 0x9000536, "drop_left", "src/characters/unit_object_type.cpp") \
	OTHER(_animation_indexed_death_over_threshold, 0x600008e, "h_kill", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_move_other_0, 0xb000018, "slide_front", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_move_other_1, 0xa000019, "slide_back", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_move_turn_left, 0xa00001a, "slide_left", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_move_turn_right, 0xb00001b, "slide_right", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_aim_without_grip_0, 0xc000058, "flying_front", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_aim_without_grip_1, 0xb000059, "flying_back", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_aim_without_grip_2, 0xb00005a, "flying_left", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_aim_without_grip_3, 0xc00005b, "flying_right", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_flinch_channel_overlay, 0x10000551, "constant_overlay", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_aim_raised, 0xc000026, "aim_still_up", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_aim_lowered, 0xe000028, "aim_still_down", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_move_aim_raised, 0xb000027, "aim_move_up", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_move_aim_lowered, 0xd000029, "aim_move_down", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_look, 0x400004b, "look", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_dual_pose, 0xb00054a, "arm_offsets", "src/characters/unit_animation_control.cpp") \
	OTHER(_animation_grip, 0x400060b, "grip", "src/characters/unit_animation_control.cpp")

/* K enum string_handle, the Xbox's numbers */
#define HALO2_STRING_ID_ENUM(name, id, text) _halo2##name = id,
#define HALO2_STRING_ID_OTHER_ENUM(name, id, text, file) _halo2##name = id,
enum string_id_halo2
{
	_halo2_string_id_none = 0,
	HALO2_STRING_ID_LIST(HALO2_STRING_ID_ENUM)
	HALO2_STRING_ID_OTHER_LIST(HALO2_STRING_ID_OTHER_ENUM)
};
#undef HALO2_STRING_ID_OTHER_ENUM
#undef HALO2_STRING_ID_ENUM

/* ---------- prototypes/STRING_IDS_HALO2.C */

/* the loaded map's id for one of Kirk's constants (xbox_id): itself on an
Xbox map or with no map, MCC's id for its text on an MCC map, NONE if there
is none. 0 and NONE stay themselves */
long string_id_halo2_resolve(long xbox_id);

/* the other way: the Kirk constant (the Xbox's number) of the loaded
map's id, so code can compare or switch on Kirk's names. On an Xbox map or
with no map it is the id itself; on an MCC map NONE for an id whose text
isn't one of Kirk's. 0 and NONE stay themselves */
long string_id_halo2_to_kirk(long map_id);

/* the constant's text in the Xbox's string table ("" if it isn't Kirk's) */
char const *string_id_halo2_text(long xbox_id);

#endif
