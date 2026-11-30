/* SPDX-License-Identifier: GPL-3.0-or-later */

#if defined(__aarch64__)

.text
.align 2
.extern dfu_ui_snap_owner_on_gui
.extern dfu_ui_snap_owner_hook_continuation
.extern dfu_ui_snap_owner_hook_stack_frame_size
.extern dfu_ui_snap_owner_listbox_draw
.extern dfu_ui_snap_listbox_draw_hook_continuation

/* InputManager.OnGUI has a four-byte prologue instruction in the pinned
 * libil2cpp owner build.  Preserve the complete integer register contract,
 * perform the late list-mode cursor write, replay that instruction, and then
 * continue through the original managed method.
 *
 * Three admitted prologue shapes exist:
 *   str x30,        [sp, #-32]!   stores only the link register
 *   str x30,        [sp, #-48]!   stores only the link register, larger frame
 *   stp x30, x21,   [sp, #-32]!   stores the link register and x21
 * The trampoline reserves the frame and plants the continuation address in
 * the link-register slot.  It also plants x21 in the second slot: the pair
 * shape restores x21 from there, and for the single-store shapes that slot is
 * unused padding inside the owner's own frame, so the store cannot change
 * their behaviour.
 *
 * A fourth shape, stp d11, d10, [sp, #-64]!, saves callee-saved doubles in
 * those two slots and stores x30 somewhere later in its own body.  Planting
 * the continuation over [sp]/[sp+8] there destroyed d11/d10 on every return,
 * so that shape replays the double store instead and lets the owner save the
 * link register itself. */
.global dfu_ui_snap_owner_hook_entry
.type dfu_ui_snap_owner_hook_entry, %function
dfu_ui_snap_owner_hook_entry:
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
    bl dfu_ui_snap_owner_on_gui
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
    adrp x16, dfu_ui_snap_owner_hook_stack_frame_size
    ldr x16, [x16, :lo12:dfu_ui_snap_owner_hook_stack_frame_size]
    sub sp, sp, x16
    cmp x16, #64
    b.eq 3f
    str x30, [sp]
    str x21, [sp, #8]
    b 4f
3:  /* stp d11, d10, [sp, #-64]!: these two slots restore the caller's
     * callee-saved doubles, so replay that store and never plant x21 here. */
    stp d11, d10, [sp]
4:
    adrp x16, dfu_ui_snap_owner_hook_continuation
    ldr x16, [x16, :lo12:dfu_ui_snap_owner_hook_continuation]
    br x16
1:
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
    ret
.size dfu_ui_snap_owner_hook_entry, .-dfu_ui_snap_owner_hook_entry

/* ListBox.Draw starts with `stp d9, d8, [sp, #-80]!` in the pinned owner
 * build.  Run the narrow hover-state correction with the ListBox instance in
 * x0, replay that complete prologue instruction, and resume at Draw+4. */
.global dfu_ui_snap_listbox_draw_hook_entry
.type dfu_ui_snap_listbox_draw_hook_entry, %function
dfu_ui_snap_listbox_draw_hook_entry:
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
    bl dfu_ui_snap_owner_listbox_draw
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
    adr x30, 2f
    stp d9, d8, [sp, #-80]!
    adrp x16, dfu_ui_snap_listbox_draw_hook_continuation
    ldr x16, [x16, :lo12:dfu_ui_snap_listbox_draw_hook_continuation]
    br x16
2:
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
    ret
.size dfu_ui_snap_listbox_draw_hook_entry, .-dfu_ui_snap_listbox_draw_hook_entry

.section .note.GNU-stack,"",%progbits

#endif
