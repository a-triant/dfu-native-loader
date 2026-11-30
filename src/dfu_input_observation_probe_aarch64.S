/* SPDX-License-Identifier: GPL-3.0-or-later */

#if defined(__aarch64__)

.text
.align 2
.extern dfu_input_observation_probe_record_instance_entry
.extern dfu_input_observation_probe_record_instance_return
.extern dfu_input_observation_probe_record_axis_entry
.extern dfu_input_observation_probe_record_axis_return
.extern dfu_input_observation_probe_record_axis_entry_smooth
.extern dfu_input_observation_probe_record_axis_return_smooth
.extern dfu_input_observation_probe_record_draw
.extern dfu_input_observation_probe_record_draw_call
.extern dfu_input_observation_probe_record_cursor_repaint_event
.extern dfu_input_observation_probe_record_cursor_native_draw_entry
.extern dfu_input_observation_probe_record_cursor_wrapper_return
.extern dfu_input_probe_load_bias
.extern dfu_input_probe_cont_cursor_draw_call
.extern dfu_input_probe_cont_cursor_repaint_event
.extern dfu_input_probe_cursor_native_draw_target
.extern dfu_input_probe_cursor_native_draw_return

.macro input_probe_replay_update
    stp d13, d12, [sp, #-80]!
.endm

.macro input_probe_replay_on_gui
    str x30, [sp, #-32]!
.endm

.macro input_probe_replay_axis_raw
    str x30, [sp, #-32]!
.endm

/* The original instruction at libil2cpp+0x1e57e4c is an ADRP.  Rebuild its
 * absolute page using the module load bias captured before patching; an ADRP
 * assembled in this shim would otherwise use the shim's PC. */
.macro input_probe_replay_controller_cursor_draw
    adrp x16, dfu_input_probe_load_bias
    ldr x16, [x16, :lo12:dfu_input_probe_load_bias]
    movz x8, #0xb000
    movk x8, #0x42c, lsl #16
    add x8, x8, x16
.endm

.macro input_probe_instance_entry name, continuation, kind, replay_macro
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
    bl dfu_input_observation_probe_record_instance_entry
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
    /* Legacy button/key targets return a Boolean in w0.  Preserve the
     * original result across the diagnostic callback; the cursor/update
     * targets using this macro are void, but they must remain ABI-safe too. */
    str x0, [sp, #168]
    mov x1, x0
    ldr x0, [sp, #16]
    mov x2, #\kind
    bl dfu_input_observation_probe_record_instance_return
    ldr x0, [sp, #168]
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
    ldr x1, [sp, #24]
    add sp, sp, #176
    ret
.size \name, .-\name
.endm

.macro input_probe_no_return name, continuation, kind, replay_macro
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
    bl dfu_input_observation_probe_record_draw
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
    ldr x30, [sp, #8]
    add sp, sp, #176
    \replay_macro
    adrp x16, \continuation
    ldr x16, [x16, :lo12:\continuation]
    br x16
.size \name, .-\name
.endm

.macro input_probe_axis_method name, continuation, entry_record, return_record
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
    ldr x0, [sp, #16]
    bl \entry_record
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
    input_probe_replay_axis_raw
    adrp x16, \continuation
    ldr x16, [x16, :lo12:\continuation]
    br x16
1:
    str s0, [sp, #168]
    ldr x0, [sp, #16]
    ldr s0, [sp, #168]
    bl \return_record
    ldr s0, [sp, #168]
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

input_probe_axis_method dfu_input_observation_probe_axis, dfu_input_probe_cont_axis, dfu_input_observation_probe_record_axis_entry_smooth, dfu_input_observation_probe_record_axis_return_smooth
input_probe_axis_method dfu_input_observation_probe_axis_raw, dfu_input_probe_cont_axis_raw, dfu_input_observation_probe_record_axis_entry, dfu_input_observation_probe_record_axis_return

input_probe_instance_entry dfu_input_observation_probe_update, dfu_input_probe_cont_update, 1, input_probe_replay_update
input_probe_instance_entry dfu_input_observation_probe_on_gui, dfu_input_probe_cont_on_gui, 2, input_probe_replay_on_gui
input_probe_instance_entry dfu_input_observation_probe_button_down, dfu_input_probe_cont_button_down, 3, input_probe_replay_on_gui
input_probe_instance_entry dfu_input_observation_probe_key_int, dfu_input_probe_cont_key_int, 4, input_probe_replay_on_gui
input_probe_instance_entry dfu_input_observation_probe_key_int_public, dfu_input_probe_cont_key_int_public, 4, input_probe_replay_on_gui
input_probe_instance_entry dfu_input_observation_probe_key_up_int, dfu_input_probe_cont_key_up_int, 5, input_probe_replay_on_gui
input_probe_instance_entry dfu_input_observation_probe_key_up_int_public, dfu_input_probe_cont_key_up_int_public, 5, input_probe_replay_on_gui
input_probe_instance_entry dfu_input_observation_probe_key_down_int, dfu_input_probe_cont_key_down_int, 6, input_probe_replay_on_gui
input_probe_instance_entry dfu_input_observation_probe_key_down_int_public, dfu_input_probe_cont_key_down_int_public, 6, input_probe_replay_on_gui
input_probe_no_return dfu_input_observation_probe_controller_cursor_draw, dfu_input_probe_cont_controller_cursor_draw, 2, input_probe_replay_controller_cursor_draw

/* The original instruction at libil2cpp+0x1e57e90 is an unconditional B to
 * Unity's GUI.DrawTexture wrapper.  Preserve the complete callsite register
 * contract, observe the actual Texture2D and Rect, then branch to that same
 * destination.  There is intentionally no return to +0x1e57e94. */
.global dfu_input_observation_probe_cursor_draw_call
.type dfu_input_observation_probe_cursor_draw_call, %function
dfu_input_observation_probe_cursor_draw_call:
    stp x29, x30, [sp, #-208]!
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
    stp s0, s1, [sp, #168]
    stp s2, s3, [sp, #176]
    ldr x0, [sp, #16]
    ldr x1, [sp, #8]
    ldr s0, [sp, #168]
    ldr s1, [sp, #172]
    ldr s2, [sp, #176]
    ldr s3, [sp, #180]
    bl dfu_input_observation_probe_record_draw_call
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
    ldp s0, s1, [sp, #168]
    ldp s2, s3, [sp, #176]
    ldr x29, [sp]
    ldr x30, [sp, #8]
    add sp, sp, #208
    adrp x16, dfu_input_probe_cont_cursor_draw_call
    ldr x16, [x16, :lo12:dfu_input_probe_cont_cursor_draw_call]
    br x16
.size dfu_input_observation_probe_cursor_draw_call, .-dfu_input_observation_probe_cursor_draw_call

/* The original instruction at libil2cpp+0x3e9acbc is `cmp w0,#7`, where w0
 * is Event.current.type.  Record that value, replay the compare, and resume
 * at the original conditional branch at +0x3e9acc0. */
.global dfu_input_observation_probe_cursor_repaint_event
.type dfu_input_observation_probe_cursor_repaint_event, %function
dfu_input_observation_probe_cursor_repaint_event:
    stp x29, x30, [sp, #-240]!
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
    stp s0, s1, [sp, #176]
    stp s2, s3, [sp, #192]
    stp s4, s5, [sp, #208]
    stp s6, s7, [sp, #224]
    ldr w0, [sp, #16]
    bl dfu_input_observation_probe_record_cursor_repaint_event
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
    ldp s0, s1, [sp, #176]
    ldp s2, s3, [sp, #192]
    ldp s4, s5, [sp, #208]
    ldp s6, s7, [sp, #224]
    ldr x29, [sp]
    ldr x30, [sp, #8]
    add sp, sp, #240
    cmp w0, #7
    adrp x16, dfu_input_probe_cont_cursor_repaint_event
    ldr x16, [x16, :lo12:dfu_input_probe_cont_cursor_repaint_event]
    br x16
.size dfu_input_observation_probe_cursor_repaint_event, .-dfu_input_observation_probe_cursor_repaint_event

/* The original instruction at +0x3e9b1f0 is `bl +0x3e557a0`.  Record entry,
 * then emulate that BL with a BR whose LR is the original +0x3e9b1f4 return
 * address.  This preserves the guest callee's normal return path without
 * adding a second native draw call. */
.global dfu_input_observation_probe_cursor_native_draw_entry
.type dfu_input_observation_probe_cursor_native_draw_entry, %function
dfu_input_observation_probe_cursor_native_draw_entry:
    stp x29, x30, [sp, #-240]!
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
    stp s0, s1, [sp, #176]
    stp s2, s3, [sp, #192]
    stp s4, s5, [sp, #208]
    stp s6, s7, [sp, #224]
    bl dfu_input_observation_probe_record_cursor_native_draw_entry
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
    ldp s0, s1, [sp, #176]
    ldp s2, s3, [sp, #192]
    ldp s4, s5, [sp, #208]
    ldp s6, s7, [sp, #224]
    ldr x29, [sp]
    adrp x16, dfu_input_probe_cursor_native_draw_target
    ldr x16, [x16, :lo12:dfu_input_probe_cursor_native_draw_target]
    adrp x17, dfu_input_probe_cursor_native_draw_return
    ldr x17, [x17, :lo12:dfu_input_probe_cursor_native_draw_return]
    mov x30, x17
    ldr x17, [sp, #152]
    add sp, sp, #240
    br x16
.size dfu_input_observation_probe_cursor_native_draw_entry, .-dfu_input_observation_probe_cursor_native_draw_entry

/* The wrapper's final `ret` is reached only after the exact Cursor2 draw
 * wrapper has returned.  Observe it without changing the restored LR. */
.global dfu_input_observation_probe_cursor_wrapper_return
.type dfu_input_observation_probe_cursor_wrapper_return, %function
dfu_input_observation_probe_cursor_wrapper_return:
    stp x29, x30, [sp, #-240]!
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
    stp s0, s1, [sp, #176]
    stp s2, s3, [sp, #192]
    stp s4, s5, [sp, #208]
    stp s6, s7, [sp, #224]
    bl dfu_input_observation_probe_record_cursor_wrapper_return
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
    ldp s0, s1, [sp, #176]
    ldp s2, s3, [sp, #192]
    ldp s4, s5, [sp, #208]
    ldp s6, s7, [sp, #224]
    ldr x29, [sp]
    ldr x30, [sp, #8]
    add sp, sp, #240
    ret
.size dfu_input_observation_probe_cursor_wrapper_return, .-dfu_input_observation_probe_cursor_wrapper_return

.section .note.GNU-stack,"",%progbits

#endif
