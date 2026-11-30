/* SPDX-License-Identifier: GPL-3.0-or-later */

/* A real entry shim, kept in assembly because the target GCC does not
 * implement a reliable `naked` C-function attribute for AArch64.  The
 * nxloader hook trampoline enters here with the guest's original SP, LR, and
 * arguments.  We preserve x0-x18 and x29-x30 across the host diagnostic call,
 * reproduce the two overwritten IL2CPP entry instructions, and branch to the
 * exact target+8 continuation published by the C probe. */

#if defined(__aarch64__)

.text
.align 2
.global dfu_exception_probe_entry
.type dfu_exception_probe_entry, %function
.extern dfu_exception_probe_record
.extern dfu_exception_probe_record_array_overflow
.extern dfu_exception_probe_continuation
.extern dfu_exception_probe_array_target
.extern dfu_exception_probe_array_return
.extern dfu_exception_probe_record_unhandled
.extern dfu_exception_probe_unhandled_continuation

dfu_exception_probe_entry:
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
    ldr x2, [sp, #8]
    add x3, sp, #176
    ldr x4, [sp]
    bl dfu_exception_probe_record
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

    /* Original target entry instructions. */
    stp x30, x19, [sp, #-16]!
    mov x19, x0
    adrp x16, dfu_exception_probe_continuation
    ldr x16, [x16, :lo12:dfu_exception_probe_continuation]
    br x16

.size dfu_exception_probe_entry, .-dfu_exception_probe_entry

.align 2
.global dfu_exception_probe_array_entry
.type dfu_exception_probe_array_entry, %function

/* The overwritten instruction at libil2cpp+0x1be009c is `bl 0x1b95000`.
 * x20 is the signed array length selected by the preceding IL2CPP check. */
dfu_exception_probe_array_entry:
    stp x29, x30, [sp, #-256]!
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    stp x23, x24, [sp, #48]
    stp x25, x26, [sp, #64]
    stp x27, x28, [sp, #80]
    stp x0, x1, [sp, #96]
    stp x2, x3, [sp, #112]
    stp x4, x5, [sp, #128]
    stp x6, x7, [sp, #144]
    stp x8, x9, [sp, #160]
    stp x10, x11, [sp, #176]
    stp x12, x13, [sp, #192]
    stp x14, x15, [sp, #208]
    stp x16, x17, [sp, #224]
    str x18, [sp, #240]
    ldr x0, [sp, #96]
    ldr x1, [sp, #24]
    ldr x2, [sp, #8]
    add x3, sp, #256
    ldr x4, [sp]
    bl dfu_exception_probe_record_array_overflow
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldp x23, x24, [sp, #48]
    ldp x25, x26, [sp, #64]
    ldp x27, x28, [sp, #80]
    ldp x0, x1, [sp, #96]
    ldp x2, x3, [sp, #112]
    ldp x4, x5, [sp, #128]
    ldp x6, x7, [sp, #144]
    ldp x8, x9, [sp, #160]
    ldp x10, x11, [sp, #176]
    ldp x12, x13, [sp, #192]
    ldp x14, x15, [sp, #208]
    ldp x16, x17, [sp, #224]
    ldr x18, [sp, #240]
    ldp x29, x30, [sp]
    add sp, sp, #256

    /* Preserve the original BL return address and target exactly. */
    adrp x16, dfu_exception_probe_array_target
    ldr x16, [x16, :lo12:dfu_exception_probe_array_target]
    adrp x17, dfu_exception_probe_array_return
    ldr x17, [x17, :lo12:dfu_exception_probe_array_return]
    mov x30, x17
    br x16

.size dfu_exception_probe_array_entry, .-dfu_exception_probe_array_entry

.align 2
.global dfu_exception_probe_unhandled_entry
.type dfu_exception_probe_unhandled_entry, %function

/* The exact-build il2cpp_unhandled_exception body begins with:
 *     sub sp, sp, #0x30
 * This hook captures the final managed object using the owner-exported
 * formatter APIs, restores every incoming register, replays that prologue,
 * and enters the original body at +4. */
dfu_exception_probe_unhandled_entry:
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
    ldr x1, [sp, #8]
    add x2, sp, #176
    ldr x3, [sp]
    bl dfu_exception_probe_record_unhandled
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

    /* Original body prologue. */
    sub sp, sp, #0x30
    adrp x16, dfu_exception_probe_unhandled_continuation
    ldr x16, [x16, :lo12:dfu_exception_probe_unhandled_continuation]
    br x16

.size dfu_exception_probe_unhandled_entry, .-dfu_exception_probe_unhandled_entry
.section .note.GNU-stack,"",%progbits

#endif
