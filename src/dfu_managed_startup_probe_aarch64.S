/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Transparent AArch64 entry shims for the exact DFU owner build.  Each shim
 * preserves the incoming general-purpose registers, records the call, then
 * replays the one overwritten instruction before branching to target+4. */

#if defined(__aarch64__)

.text
.align 2
.extern dfu_managed_startup_probe_record
.extern dfu_managed_startup_probe_record_with_arg2
.extern dfu_managed_startup_probe_record_race_click
.extern dfu_managed_startup_probe_record_return
.extern dfu_managed_startup_probe_record_branch
.extern dfu_managed_startup_probe_record_resolution

.macro managed_probe_replay_scene_start
    str x30, [sp, #-48]!
.endm

.macro managed_probe_replay_post_message
    stp x30, x21, [sp, #-32]!
.endm

.macro managed_probe_replay_process_messages
    sub sp, sp, #0x50
.endm

.macro managed_probe_replay_wizard_setup
    stp x30, x23, [sp, #-48]!
.endm

.macro managed_probe_replay_options_panel
    str d8, [sp, #-112]!
.endm

.macro managed_probe_replay_start_title_menu
    stp x30, x21, [sp, #-32]!
.endm

.macro managed_probe_replay_init_game
    stp x30, x23, [sp, #-48]!
.endm

.macro managed_probe_replay_path_validated
    ldrb w0, [x0, #33]
.endm

.macro managed_probe_replay_show_options
    ldrb w0, [x0, #314]
.endm

.macro managed_probe_replay_set_screen_resolution
    sub sp, sp, #0x80
.endm

.macro managed_probe_replay_set_screen_resolution_return
    ldr x0, [x22]
.endm

.macro managed_probe_replay_start_window_setup
    stp x30, x25, [sp, #-64]!
.endm

.macro managed_probe_replay_start_new_game_wizard_setup
    stp x30, x21, [sp, #-32]!
.endm

.macro managed_probe_replay_start_new_character
    str x29, [sp, #-80]!
.endm

.macro managed_probe_replay_player_entity_assign_character
    stp x30, x25, [sp, #-64]!
.endm

.macro managed_probe_replay_state_start_game_handler
    stp x30, x21, [sp, #-32]!
.endm

.macro managed_probe_replay_streaming_init_player_terrain
    sub sp, sp, #0x90
.endm

.macro managed_probe_replay_streaming_update_locations
    stp x30, x21, [sp, #-32]!
.endm

/* These IL2CPP getter entries are one-word branch thunks.  The C arm step
 * records target+4 as the continuation, so replaying the overwritten branch
 * would recurse into the shim. */
.macro managed_probe_replay_thunk
.endm

.macro managed_probe_replay_player_gps_current_map_pixel
    stp x30, x21, [sp, #-32]!
.endm

.macro managed_probe_replay_uiwindow_factory_get_instance
    str x30, [sp, #-48]!
.endm

.macro managed_probe_replay_uiwindow_factory_get_instance_with_args
    str x30, [sp, #-48]!
.endm

.macro managed_probe_replay_ui_manager_push_window
    str x30, [sp, #-48]!
.endm

.macro managed_probe_replay_create_char_race_select_setup
    str x30, [sp, #-48]!
.endm

.macro managed_probe_replay_create_char_race_select_click_handler
    stp d9, d8, [sp, #-64]!
.endm

.macro managed_probe_replay_confirm_race_popup_on_button_click
    str x30, [sp, #-16]!
.endm

.macro managed_probe_replay_confirm_race_popup_on_cancel
    stp x30, x19, [sp, #-16]!
.endm

.macro managed_probe_replay_create_char_gender_select_setup
    str x30, [sp, #-64]!
.endm

.macro managed_probe_function_entry_with_arg2 name, continuation, kind, replay_macro
.global \name
.type \name, %function
\name:
    stp x29, x30, [sp, #-176]!
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    stp x8, x9, [sp, #80]
    stp x10, x11, [sp, #96]
    stp x12, x13, [sp, #112]
    stp x14, x15, [sp, #128]
    stp x16, x17, [sp, #144]
    str x18, [sp, #160]
    str x0, [sp, #168]
    ldr x0, [sp, #16]
    ldr x1, [sp, #24]
    ldr x2, [sp, #32]
    mov x3, #\kind
    bl dfu_managed_startup_probe_record_with_arg2
    ldp x0, x1, [sp, #16]
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldr x29, [sp]
    adr x30, 1f
    \replay_macro
    adrp x16, \continuation
    ldr x16, [x16, :lo12:\continuation]
    br x16
1:
    stp x0, x1, [sp, #16]
    ldr x0, [sp, #16]
    ldr x1, [sp, #24]
    mov x2, #\kind
    ldr x3, [sp, #168]
    bl dfu_managed_startup_probe_record_return
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldr x29, [sp]
    ldr x30, [sp, #8]
    ldp x0, x1, [sp, #16]
    add sp, sp, #176
    ret
.size \name, .-\name
.endm

/* ClickHandler's Vector2 argument is an AArch64 homogeneous floating-point
 * aggregate in s0/s1.  The ordinary integer-argument wrapper cannot call C
 * without clobbering those caller-saved lanes, which would change the guest's
 * hit-test input before the original first instruction is replayed. */
.macro managed_probe_function_entry_with_vector2 name, continuation, kind, replay_macro
.global \name
.type \name, %function
\name:
    stp x29, x30, [sp, #-192]!
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    stp x8, x9, [sp, #80]
    stp x10, x11, [sp, #96]
    stp x12, x13, [sp, #112]
    stp x14, x15, [sp, #128]
    stp x16, x17, [sp, #144]
    str x18, [sp, #160]
    str x0, [sp, #168]
    str s0, [sp, #176]
    str s1, [sp, #180]
    ldr x0, [sp, #16]
    ldr x1, [sp, #24]
    ldr x2, [sp, #32]
    ldr w3, [sp, #176]
    ldr w4, [sp, #180]
    mov x5, #\kind
    bl dfu_managed_startup_probe_record_race_click
    ldp x0, x1, [sp, #16]
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldr s0, [sp, #176]
    ldr s1, [sp, #180]
    ldr x29, [sp]
    adr x30, 1f
    \replay_macro
    adrp x16, \continuation
    ldr x16, [x16, :lo12:\continuation]
    br x16
1:
    stp x0, x1, [sp, #16]
    ldr x0, [sp, #16]
    ldr x1, [sp, #24]
    mov x2, #\kind
    ldr x3, [sp, #168]
    bl dfu_managed_startup_probe_record_return
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldr x29, [sp]
    ldr x30, [sp, #8]
    ldp x0, x1, [sp, #16]
    add sp, sp, #192
    ret
.size \name, .-\name
.endm

.macro managed_probe_replay_create_char_choose_class_gen_setup
    stp d11, d10, [sp, #-80]!
.endm

.macro managed_probe_replay_create_char_class_select_setup
    stp x30, x27, [sp, #-80]!
.endm

.macro managed_probe_replay_create_char_choose_bio_setup
    stp d11, d10, [sp, #-80]!
.endm

.macro managed_probe_replay_create_char_name_select_setup
    stp x30, x23, [sp, #-48]!
.endm

.macro managed_probe_replay_create_char_face_select_setup
    stp x30, x23, [sp, #-48]!
.endm

.macro managed_probe_replay_create_char_add_bonus_stats_setup
    str d8, [sp, #-96]!
.endm

.macro managed_probe_replay_create_char_add_bonus_skills_setup
    str x30, [sp, #-48]!
.endm

.macro managed_probe_replay_create_char_reflex_select_setup
    str d10, [sp, #-80]!
.endm

.macro managed_probe_replay_create_char_summary_setup
    str d8, [sp, #-64]!
.endm

.macro managed_probe_replay_daggerfall_message_box_setup
    str d8, [sp, #-48]!
.endm

.macro managed_probe_replay_start_new_game_wizard_summary_window_on_close
    str x30, [sp, #-32]!
.endm

.macro managed_probe_replay_start_new_game_wizard_start_new_game
    stp x30, x25, [sp, #-64]!
.endm

.macro managed_probe_replay_daggerfall_unity_awake
    stp x30, x21, [sp, #-32]!
.endm

.macro managed_probe_replay_daggerfall_unity_setup_arena2_path
    sub sp, sp, #0x50
.endm

.macro managed_probe_entry_no_return name, continuation, kind, replay_macro
.global \name
.type \name, %function
\name:
    stp x29, x30, [sp, #-176]!
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    stp x8, x9, [sp, #80]
    stp x10, x11, [sp, #96]
    stp x12, x13, [sp, #112]
    stp x14, x15, [sp, #128]
    stp x16, x17, [sp, #144]
    str x18, [sp, #160]
    ldr x0, [sp, #16]
    ldr x1, [sp, #24]
    mov x2, #\kind
    bl dfu_managed_startup_probe_record
    ldp x0, x1, [sp, #16]
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldp x29, x30, [sp]
    add sp, sp, #176
    \replay_macro
    adrp x16, \continuation
    ldr x16, [x16, :lo12:\continuation]
    br x16
.size \name, .-\name
.endm

/* A real managed method entry can be called through the original first
 * instruction and still return through this shim.  Keep the wrapper frame
 * live while the method runs, replace the LR saved by the method prologue
 * with the local return label, and restore the caller's LR/registers after
 * recording the returned x0.  This is intentionally separate from the
 * in-method SceneControl.Start point probe below. */
.macro managed_probe_function_entry name, continuation, kind, replay_macro
.global \name
.type \name, %function
\name:
    stp x29, x30, [sp, #-176]!
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    stp x8, x9, [sp, #80]
    stp x10, x11, [sp, #96]
    stp x12, x13, [sp, #112]
    stp x14, x15, [sp, #128]
    stp x16, x17, [sp, #144]
    str x18, [sp, #160]
    str x0, [sp, #168]
    ldr x0, [sp, #16]
    ldr x1, [sp, #24]
    mov x2, #\kind
    bl dfu_managed_startup_probe_record
    ldp x0, x1, [sp, #16]
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldr x29, [sp]
    adr x30, 1f
    \replay_macro
    adrp x16, \continuation
    ldr x16, [x16, :lo12:\continuation]
    br x16
1:
    stp x0, x1, [sp, #16]
    ldr x0, [sp, #16]
    ldr x1, [sp, #24]
    mov x2, #\kind
    ldr x3, [sp, #168]
    bl dfu_managed_startup_probe_record_return
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldr x29, [sp]
    ldr x30, [sp, #8]
    ldp x0, x1, [sp, #16]
    add sp, sp, #176
    ret
.size \name, .-\name
.endm

.extern dfu_managed_probe_cont_scene_start
.extern dfu_managed_probe_cont_post_message
.extern dfu_managed_probe_cont_process_messages
.extern dfu_managed_probe_cont_wizard_setup
.extern dfu_managed_probe_cont_options_panel
.extern dfu_managed_probe_cont_start_title_menu
.extern dfu_managed_probe_cont_init_game
.extern dfu_managed_probe_cont_path_validated
.extern dfu_managed_probe_cont_show_options
.extern dfu_managed_probe_cont_uiwindow_factory_get_instance
.extern dfu_managed_probe_cont_uiwindow_factory_get_instance_with_args
.extern dfu_managed_probe_cont_ui_manager_push_window
.extern dfu_managed_probe_cont_daggerfall_unity_awake
.extern dfu_managed_probe_cont_daggerfall_unity_setup_arena2_path
.extern dfu_managed_probe_cont_create_char_race_select_setup
.extern dfu_managed_probe_cont_create_char_race_select_click_handler
.extern dfu_managed_probe_cont_confirm_race_popup_on_button_click
.extern dfu_managed_probe_cont_confirm_race_popup_on_cancel
.extern dfu_managed_probe_cont_create_char_gender_select_setup
.extern dfu_managed_probe_cont_create_char_choose_class_gen_setup
.extern dfu_managed_probe_cont_create_char_class_select_setup
.extern dfu_managed_probe_cont_create_char_choose_bio_setup
.extern dfu_managed_probe_cont_create_char_name_select_setup
.extern dfu_managed_probe_cont_create_char_face_select_setup
.extern dfu_managed_probe_cont_create_char_add_bonus_stats_setup
.extern dfu_managed_probe_cont_create_char_add_bonus_skills_setup
.extern dfu_managed_probe_cont_create_char_reflex_select_setup
.extern dfu_managed_probe_cont_create_char_summary_setup
.extern dfu_managed_probe_cont_daggerfall_message_box_setup
.extern dfu_managed_probe_cont_start_new_game_wizard_summary_window_on_close
.extern dfu_managed_probe_cont_start_new_game_wizard_start_new_game

managed_probe_function_entry dfu_managed_startup_probe_scene_start, dfu_managed_probe_cont_scene_start, 1, managed_probe_replay_scene_start
managed_probe_function_entry dfu_managed_startup_probe_post_message, dfu_managed_probe_cont_post_message, 2, managed_probe_replay_post_message
managed_probe_function_entry dfu_managed_startup_probe_process_messages, dfu_managed_probe_cont_process_messages, 3, managed_probe_replay_process_messages
managed_probe_function_entry dfu_managed_startup_probe_wizard_setup, dfu_managed_probe_cont_wizard_setup, 4, managed_probe_replay_wizard_setup
managed_probe_function_entry dfu_managed_startup_probe_options_panel, dfu_managed_probe_cont_options_panel, 5, managed_probe_replay_options_panel
managed_probe_function_entry dfu_managed_startup_probe_start_title_menu, dfu_managed_probe_cont_start_title_menu, 6, managed_probe_replay_start_title_menu
managed_probe_function_entry dfu_managed_startup_probe_init_game, dfu_managed_probe_cont_init_game, 7, managed_probe_replay_init_game
managed_probe_function_entry dfu_managed_startup_probe_path_validated, dfu_managed_probe_cont_path_validated, 8, managed_probe_replay_path_validated
managed_probe_function_entry dfu_managed_startup_probe_show_options, dfu_managed_probe_cont_show_options, 9, managed_probe_replay_show_options
managed_probe_entry_no_return dfu_managed_startup_probe_set_screen_resolution_return, dfu_managed_probe_cont_set_screen_resolution_return, 14, managed_probe_replay_set_screen_resolution_return
managed_probe_function_entry dfu_managed_startup_probe_uiwindow_factory_get_instance, dfu_managed_probe_cont_uiwindow_factory_get_instance, 26, managed_probe_replay_uiwindow_factory_get_instance
managed_probe_function_entry dfu_managed_startup_probe_uiwindow_factory_get_instance_with_args, dfu_managed_probe_cont_uiwindow_factory_get_instance_with_args, 30, managed_probe_replay_uiwindow_factory_get_instance_with_args
managed_probe_function_entry dfu_managed_startup_probe_ui_manager_push_window, dfu_managed_probe_cont_ui_manager_push_window, 27, managed_probe_replay_ui_manager_push_window
managed_probe_function_entry dfu_managed_startup_probe_daggerfall_unity_awake, dfu_managed_probe_cont_daggerfall_unity_awake, 28, managed_probe_replay_daggerfall_unity_awake
managed_probe_function_entry dfu_managed_startup_probe_daggerfall_unity_setup_arena2_path, dfu_managed_probe_cont_daggerfall_unity_setup_arena2_path, 29, managed_probe_replay_daggerfall_unity_setup_arena2_path
managed_probe_function_entry dfu_managed_startup_probe_create_char_race_select_setup, dfu_managed_probe_cont_create_char_race_select_setup, 31, managed_probe_replay_create_char_race_select_setup
managed_probe_function_entry_with_vector2 dfu_managed_startup_probe_create_char_race_select_click_handler, dfu_managed_probe_cont_create_char_race_select_click_handler, 45, managed_probe_replay_create_char_race_select_click_handler
managed_probe_function_entry_with_arg2 dfu_managed_startup_probe_confirm_race_popup_on_button_click, dfu_managed_probe_cont_confirm_race_popup_on_button_click, 46, managed_probe_replay_confirm_race_popup_on_button_click
managed_probe_function_entry_with_arg2 dfu_managed_startup_probe_confirm_race_popup_on_cancel, dfu_managed_probe_cont_confirm_race_popup_on_cancel, 47, managed_probe_replay_confirm_race_popup_on_cancel
managed_probe_function_entry dfu_managed_startup_probe_create_char_gender_select_setup, dfu_managed_probe_cont_create_char_gender_select_setup, 32, managed_probe_replay_create_char_gender_select_setup
managed_probe_function_entry dfu_managed_startup_probe_create_char_choose_class_gen_setup, dfu_managed_probe_cont_create_char_choose_class_gen_setup, 33, managed_probe_replay_create_char_choose_class_gen_setup
managed_probe_function_entry dfu_managed_startup_probe_create_char_class_select_setup, dfu_managed_probe_cont_create_char_class_select_setup, 34, managed_probe_replay_create_char_class_select_setup
managed_probe_function_entry dfu_managed_startup_probe_create_char_choose_bio_setup, dfu_managed_probe_cont_create_char_choose_bio_setup, 35, managed_probe_replay_create_char_choose_bio_setup
managed_probe_function_entry dfu_managed_startup_probe_create_char_name_select_setup, dfu_managed_probe_cont_create_char_name_select_setup, 36, managed_probe_replay_create_char_name_select_setup
managed_probe_function_entry dfu_managed_startup_probe_create_char_face_select_setup, dfu_managed_probe_cont_create_char_face_select_setup, 37, managed_probe_replay_create_char_face_select_setup
managed_probe_function_entry dfu_managed_startup_probe_create_char_add_bonus_stats_setup, dfu_managed_probe_cont_create_char_add_bonus_stats_setup, 38, managed_probe_replay_create_char_add_bonus_stats_setup
managed_probe_function_entry dfu_managed_startup_probe_create_char_add_bonus_skills_setup, dfu_managed_probe_cont_create_char_add_bonus_skills_setup, 39, managed_probe_replay_create_char_add_bonus_skills_setup
managed_probe_function_entry dfu_managed_startup_probe_create_char_reflex_select_setup, dfu_managed_probe_cont_create_char_reflex_select_setup, 40, managed_probe_replay_create_char_reflex_select_setup
managed_probe_function_entry dfu_managed_startup_probe_create_char_summary_setup, dfu_managed_probe_cont_create_char_summary_setup, 41, managed_probe_replay_create_char_summary_setup
managed_probe_function_entry dfu_managed_startup_probe_daggerfall_message_box_setup, dfu_managed_probe_cont_daggerfall_message_box_setup, 42, managed_probe_replay_daggerfall_message_box_setup
managed_probe_function_entry dfu_managed_startup_probe_start_new_game_wizard_summary_window_on_close, dfu_managed_probe_cont_start_new_game_wizard_summary_window_on_close, 43, managed_probe_replay_start_new_game_wizard_summary_window_on_close
managed_probe_function_entry dfu_managed_startup_probe_start_new_game_wizard_start_new_game, dfu_managed_probe_cont_start_new_game_wizard_start_new_game, 44, managed_probe_replay_start_new_game_wizard_start_new_game

.macro managed_probe_branch_dispatch_path_validated
    cbnz w8, 1f
    adrp x16, dfu_managed_probe_branch_target_path_validated
    ldr x16, [x16, :lo12:dfu_managed_probe_branch_target_path_validated]
    br x16
1:
    adrp x16, dfu_managed_probe_branch_cont_path_validated
    ldr x16, [x16, :lo12:dfu_managed_probe_branch_cont_path_validated]
    br x16
.endm

.macro managed_probe_branch_dispatch_show_options
    cbz w8, 1f
    adrp x16, dfu_managed_probe_branch_target_show_options
    ldr x16, [x16, :lo12:dfu_managed_probe_branch_target_show_options]
    br x16
1:
    adrp x16, dfu_managed_probe_branch_cont_show_options
    ldr x16, [x16, :lo12:dfu_managed_probe_branch_cont_show_options]
    br x16
.endm

.macro managed_probe_branch_dispatch_input_any_key
    tbnz w0, #0, 1f
    adrp x16, dfu_managed_probe_branch_target_input_any_key
    ldr x16, [x16, :lo12:dfu_managed_probe_branch_target_input_any_key]
    br x16
1:
    adrp x16, dfu_managed_probe_branch_cont_input_any_key
    ldr x16, [x16, :lo12:dfu_managed_probe_branch_cont_input_any_key]
    br x16
.endm

.macro managed_probe_branch_dispatch_init_game_path
    cbnz w8, 1f
    adrp x16, dfu_managed_probe_branch_target_init_game_path
    ldr x16, [x16, :lo12:dfu_managed_probe_branch_target_init_game_path]
    br x16
1:
    adrp x16, dfu_managed_probe_branch_cont_init_game_path
    ldr x16, [x16, :lo12:dfu_managed_probe_branch_cont_init_game_path]
    br x16
.endm

.macro managed_probe_load_path_condition
    ldr x0, [sp, #80]
.endm

.macro managed_probe_load_show_options_condition
    ldr x0, [sp, #80]
.endm

.macro managed_probe_load_input_any_key_condition
    ldr x0, [sp, #16]
.endm

.macro managed_probe_load_init_game_path_condition
    ldr x0, [sp, #80]
.endm

.macro managed_probe_branch_entry name, kind, condition_load, dispatch_macro
.global \name
.type \name, %function
\name:
    stp x29, x30, [sp, #-176]!
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    stp x8, x9, [sp, #80]
    stp x10, x11, [sp, #96]
    stp x12, x13, [sp, #112]
    stp x14, x15, [sp, #128]
    stp x16, x17, [sp, #144]
    str x18, [sp, #160]
    \condition_load
    mov x1, #\kind
    bl dfu_managed_startup_probe_record_branch
    ldp x0, x1, [sp, #16]
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldp x29, x30, [sp]
    add sp, sp, #176
    \dispatch_macro
.size \name, .-\name
.endm

.macro managed_probe_resolution_entry name, continuation
.global \name
.type \name, %function
\name:
    stp x29, x30, [sp, #-176]!
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    stp x8, x9, [sp, #80]
    stp x10, x11, [sp, #96]
    stp x12, x13, [sp, #112]
    stp x14, x15, [sp, #128]
    stp x16, x17, [sp, #144]
    str x18, [sp, #160]
    ldr x0, [sp, #16]
    ldr x1, [sp, #24]
    ldr x2, [sp, #32]
    ldr x3, [sp, #40]
    bl dfu_managed_startup_probe_record_resolution
    ldp x0, x1, [sp, #16]
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldr x29, [sp]
    adr x30, 1f
    managed_probe_replay_set_screen_resolution
    adrp x16, \continuation
    ldr x16, [x16, :lo12:\continuation]
    br x16
1:
    stp x0, x1, [sp, #16]
    ldr x0, [sp, #16]
    ldr x1, [sp, #24]
    mov x2, #13
    mov x3, xzr
    bl dfu_managed_startup_probe_record_return
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldp x8, x9, [sp, #80]
    ldp x10, x11, [sp, #96]
    ldp x12, x13, [sp, #112]
    ldp x14, x15, [sp, #128]
    ldp x16, x17, [sp, #144]
    ldr x18, [sp, #160]
    ldr x29, [sp]
    ldr x30, [sp, #8]
    ldp x0, x1, [sp, #16]
    add sp, sp, #176
    ret
.size \name, .-\name
.endm

.extern dfu_managed_probe_cont_set_screen_resolution_return
.extern dfu_managed_probe_branch_cont_path_validated
.extern dfu_managed_probe_branch_target_path_validated
.extern dfu_managed_probe_branch_cont_show_options
.extern dfu_managed_probe_branch_target_show_options
.extern dfu_managed_probe_branch_cont_input_any_key
.extern dfu_managed_probe_branch_target_input_any_key
.extern dfu_managed_probe_branch_cont_init_game_path
.extern dfu_managed_probe_branch_target_init_game_path
.extern dfu_managed_probe_cont_set_screen_resolution
.extern dfu_managed_probe_cont_start_window_setup
.extern dfu_managed_probe_cont_start_new_game_wizard_setup
.extern dfu_managed_probe_cont_start_new_character
.extern dfu_managed_probe_cont_player_entity_assign_character
.extern dfu_managed_probe_cont_state_start_game_handler
.extern dfu_managed_probe_cont_streaming_init_player_terrain
.extern dfu_managed_probe_cont_streaming_update_locations
.extern dfu_managed_probe_cont_streaming_is_ready
.extern dfu_managed_probe_cont_streaming_player_terrain
.extern dfu_managed_probe_cont_player_gps_current_map_pixel

managed_probe_resolution_entry dfu_managed_startup_probe_set_screen_resolution, dfu_managed_probe_cont_set_screen_resolution
managed_probe_branch_entry dfu_managed_startup_probe_path_validated_branch, 10, managed_probe_load_path_condition, managed_probe_branch_dispatch_path_validated
managed_probe_branch_entry dfu_managed_startup_probe_show_options_branch, 11, managed_probe_load_show_options_condition, managed_probe_branch_dispatch_show_options
managed_probe_branch_entry dfu_managed_startup_probe_input_any_key_branch, 12, managed_probe_load_input_any_key_condition, managed_probe_branch_dispatch_input_any_key
managed_probe_branch_entry dfu_managed_startup_probe_init_game_path_branch, 25, managed_probe_load_init_game_path_condition, managed_probe_branch_dispatch_init_game_path
managed_probe_function_entry dfu_managed_startup_probe_start_window_setup, dfu_managed_probe_cont_start_window_setup, 15, managed_probe_replay_start_window_setup
managed_probe_function_entry dfu_managed_startup_probe_start_new_game_wizard_setup, dfu_managed_probe_cont_start_new_game_wizard_setup, 16, managed_probe_replay_start_new_game_wizard_setup
managed_probe_function_entry dfu_managed_startup_probe_start_new_character, dfu_managed_probe_cont_start_new_character, 17, managed_probe_replay_start_new_character
managed_probe_function_entry dfu_managed_startup_probe_player_entity_assign_character, dfu_managed_probe_cont_player_entity_assign_character, 18, managed_probe_replay_player_entity_assign_character
managed_probe_function_entry dfu_managed_startup_probe_state_start_game_handler, dfu_managed_probe_cont_state_start_game_handler, 19, managed_probe_replay_state_start_game_handler
managed_probe_function_entry dfu_managed_startup_probe_streaming_init_player_terrain, dfu_managed_probe_cont_streaming_init_player_terrain, 20, managed_probe_replay_streaming_init_player_terrain
managed_probe_function_entry dfu_managed_startup_probe_streaming_update_locations, dfu_managed_probe_cont_streaming_update_locations, 21, managed_probe_replay_streaming_update_locations
managed_probe_function_entry dfu_managed_startup_probe_streaming_is_ready, dfu_managed_probe_cont_streaming_is_ready, 22, managed_probe_replay_thunk
managed_probe_function_entry dfu_managed_startup_probe_streaming_player_terrain, dfu_managed_probe_cont_streaming_player_terrain, 23, managed_probe_replay_thunk
managed_probe_function_entry dfu_managed_startup_probe_player_gps_current_map_pixel, dfu_managed_probe_cont_player_gps_current_map_pixel, 24, managed_probe_replay_player_gps_current_map_pixel

.section .note.GNU-stack,"",%progbits

#endif
