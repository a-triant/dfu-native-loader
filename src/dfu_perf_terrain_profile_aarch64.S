/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Exact owner-build SettingsManager.get_EnableTextureArrays shim.  The
 * overwritten instruction is replayed, then the owner value is passed to the
 * bounded C policy.  The hook is installed only for the explicit
 * TERRAIN_ATLAS_FALLBACK profile after the owner build-ID and guard match. */

#if defined(__aarch64__)

.text
.align 2
.extern dfu_perf_terrain_profile_override_enable_texture_arrays
.global dfu_perf_terrain_profile_enable_texture_arrays
.type dfu_perf_terrain_profile_enable_texture_arrays, %function
dfu_perf_terrain_profile_enable_texture_arrays:
    stp x0, x30, [sp, #-32]!
    ldrb w0, [x0, #252]
    str w0, [sp, #16]
    ldr w0, [sp, #16]
    bl dfu_perf_terrain_profile_override_enable_texture_arrays
    ldr x30, [sp, #8]
    add sp, sp, #32
    ret
.size dfu_perf_terrain_profile_enable_texture_arrays, .-dfu_perf_terrain_profile_enable_texture_arrays

.extern dfu_perf_terrain_profile_override_resolution_width
.global dfu_perf_terrain_profile_resolution_width
.type dfu_perf_terrain_profile_resolution_width, %function
dfu_perf_terrain_profile_resolution_width:
    stp x0, x30, [sp, #-16]!
    ldr w0, [x0, #72]
    bl dfu_perf_terrain_profile_override_resolution_width
    ldr x30, [sp, #8]
    add sp, sp, #16
    ret
.size dfu_perf_terrain_profile_resolution_width, .-dfu_perf_terrain_profile_resolution_width

.extern dfu_perf_terrain_profile_override_resolution_height
.global dfu_perf_terrain_profile_resolution_height
.type dfu_perf_terrain_profile_resolution_height, %function
dfu_perf_terrain_profile_resolution_height:
    stp x0, x30, [sp, #-16]!
    ldr w0, [x0, #76]
    bl dfu_perf_terrain_profile_override_resolution_height
    ldr x30, [sp, #8]
    add sp, sp, #16
    ret
.size dfu_perf_terrain_profile_resolution_height, .-dfu_perf_terrain_profile_resolution_height

/* The following wrappers are receipt-only probes for the current lifetimefix
 * libil2cpp image.  Each exact owner entry has its first instruction replayed
 * with the original continuation, then the returned value is passed through
 * the bounded C snapshot state.  They are installed only by the explicit
 * GLOBAL_RENDER_320X240 profile; no normal Unity path reaches these symbols. */

.extern dfu_perf_terrain_profile_note_screen_width
.extern dfu_perf_terrain_profile_cont_screen_width
.global dfu_perf_terrain_profile_screen_width
.type dfu_perf_terrain_profile_screen_width, %function
dfu_perf_terrain_profile_screen_width:
    stp x29, x30, [sp, #-32]!
    adr x30, .Lphase51_screen_width_after
    stp x30, x19, [sp, #-16]!
    adrp x16, dfu_perf_terrain_profile_cont_screen_width
    ldr x16, [x16, :lo12:dfu_perf_terrain_profile_cont_screen_width]
    br x16
.Lphase51_screen_width_after:
    bl dfu_perf_terrain_profile_note_screen_width
    ldp x29, x30, [sp], #32
    ret
.size dfu_perf_terrain_profile_screen_width, .-dfu_perf_terrain_profile_screen_width

.extern dfu_perf_terrain_profile_note_screen_height
.extern dfu_perf_terrain_profile_cont_screen_height
.global dfu_perf_terrain_profile_screen_height
.type dfu_perf_terrain_profile_screen_height, %function
dfu_perf_terrain_profile_screen_height:
    stp x29, x30, [sp, #-32]!
    adr x30, .Lphase51_screen_height_after
    stp x30, x19, [sp, #-16]!
    adrp x16, dfu_perf_terrain_profile_cont_screen_height
    ldr x16, [x16, :lo12:dfu_perf_terrain_profile_cont_screen_height]
    br x16
.Lphase51_screen_height_after:
    bl dfu_perf_terrain_profile_note_screen_height
    ldp x29, x30, [sp], #32
    ret
.size dfu_perf_terrain_profile_screen_height, .-dfu_perf_terrain_profile_screen_height

.extern dfu_perf_terrain_profile_note_current_resolution
.extern dfu_perf_terrain_profile_cont_current_resolution
.global dfu_perf_terrain_profile_current_resolution
.type dfu_perf_terrain_profile_current_resolution, %function
dfu_perf_terrain_profile_current_resolution:
    stp x29, x30, [sp, #-32]!
    adr x30, .Lphase51_current_resolution_after
    str x30, [sp, #-32]!
    adrp x16, dfu_perf_terrain_profile_cont_current_resolution
    ldr x16, [x16, :lo12:dfu_perf_terrain_profile_cont_current_resolution]
    br x16
.Lphase51_current_resolution_after:
    bl dfu_perf_terrain_profile_note_current_resolution
    ldp x29, x30, [sp], #32
    ret
.size dfu_perf_terrain_profile_current_resolution, .-dfu_perf_terrain_profile_current_resolution

.extern dfu_perf_terrain_profile_note_camera_main
.extern dfu_perf_terrain_profile_cont_camera_main
.global dfu_perf_terrain_profile_camera_main
.type dfu_perf_terrain_profile_camera_main, %function
dfu_perf_terrain_profile_camera_main:
    stp x29, x30, [sp, #-32]!
    adr x30, .Lphase51_camera_main_after
    stp x30, x19, [sp, #-16]!
    adrp x16, dfu_perf_terrain_profile_cont_camera_main
    ldr x16, [x16, :lo12:dfu_perf_terrain_profile_cont_camera_main]
    br x16
.Lphase51_camera_main_after:
    bl dfu_perf_terrain_profile_note_camera_main
    ldp x29, x30, [sp], #32
    ret
.size dfu_perf_terrain_profile_camera_main, .-dfu_perf_terrain_profile_camera_main

.extern dfu_perf_terrain_profile_note_camera_pixel_width
.extern dfu_perf_terrain_profile_cont_camera_pixel_width
.global dfu_perf_terrain_profile_camera_pixel_width
.type dfu_perf_terrain_profile_camera_pixel_width, %function
dfu_perf_terrain_profile_camera_pixel_width:
    stp x29, x30, [sp, #-32]!
    str x0, [sp, #16]
    adr x30, .Lphase51_camera_pixel_width_after
    str x30, [sp, #-32]!
    adrp x16, dfu_perf_terrain_profile_cont_camera_pixel_width
    ldr x16, [x16, :lo12:dfu_perf_terrain_profile_cont_camera_pixel_width]
    br x16
.Lphase51_camera_pixel_width_after:
    ldr x1, [sp, #16]
    bl dfu_perf_terrain_profile_note_camera_pixel_width
    ldp x29, x30, [sp], #32
    ret
.size dfu_perf_terrain_profile_camera_pixel_width, .-dfu_perf_terrain_profile_camera_pixel_width

.extern dfu_perf_terrain_profile_note_camera_pixel_height
.extern dfu_perf_terrain_profile_cont_camera_pixel_height
.global dfu_perf_terrain_profile_camera_pixel_height
.type dfu_perf_terrain_profile_camera_pixel_height, %function
dfu_perf_terrain_profile_camera_pixel_height:
    stp x29, x30, [sp, #-32]!
    str x0, [sp, #16]
    adr x30, .Lphase51_camera_pixel_height_after
    str x30, [sp, #-32]!
    adrp x16, dfu_perf_terrain_profile_cont_camera_pixel_height
    ldr x16, [x16, :lo12:dfu_perf_terrain_profile_cont_camera_pixel_height]
    br x16
.Lphase51_camera_pixel_height_after:
    ldr x1, [sp, #16]
    bl dfu_perf_terrain_profile_note_camera_pixel_height
    ldp x29, x30, [sp], #32
    ret
.size dfu_perf_terrain_profile_camera_pixel_height, .-dfu_perf_terrain_profile_camera_pixel_height

.extern dfu_perf_terrain_profile_note_camera_target_texture
.extern dfu_perf_terrain_profile_cont_camera_target_texture
.global dfu_perf_terrain_profile_camera_target_texture
.type dfu_perf_terrain_profile_camera_target_texture, %function
dfu_perf_terrain_profile_camera_target_texture:
    stp x29, x30, [sp, #-32]!
    str x0, [sp, #16]
    adr x30, .Lphase51_camera_target_texture_after
    str x30, [sp, #-32]!
    adrp x16, dfu_perf_terrain_profile_cont_camera_target_texture
    ldr x16, [x16, :lo12:dfu_perf_terrain_profile_cont_camera_target_texture]
    br x16
.Lphase51_camera_target_texture_after:
    ldr x1, [sp, #16]
    bl dfu_perf_terrain_profile_note_camera_target_texture
    ldp x29, x30, [sp], #32
    ret
.size dfu_perf_terrain_profile_camera_target_texture, .-dfu_perf_terrain_profile_camera_target_texture

.extern dfu_perf_terrain_profile_note_target_texture_width
.extern dfu_perf_terrain_profile_cont_target_texture_width
.global dfu_perf_terrain_profile_target_texture_width
.type dfu_perf_terrain_profile_target_texture_width, %function
dfu_perf_terrain_profile_target_texture_width:
    stp x29, x30, [sp, #-32]!
    str x0, [sp, #16]
    adr x30, .Lphase51_target_texture_width_after
    str x30, [sp, #-32]!
    adrp x16, dfu_perf_terrain_profile_cont_target_texture_width
    ldr x16, [x16, :lo12:dfu_perf_terrain_profile_cont_target_texture_width]
    br x16
.Lphase51_target_texture_width_after:
    ldr x1, [sp, #16]
    bl dfu_perf_terrain_profile_note_target_texture_width
    ldp x29, x30, [sp], #32
    ret
.size dfu_perf_terrain_profile_target_texture_width, .-dfu_perf_terrain_profile_target_texture_width

.extern dfu_perf_terrain_profile_note_target_texture_height
.extern dfu_perf_terrain_profile_cont_target_texture_height
.global dfu_perf_terrain_profile_target_texture_height
.type dfu_perf_terrain_profile_target_texture_height, %function
dfu_perf_terrain_profile_target_texture_height:
    stp x29, x30, [sp, #-32]!
    str x0, [sp, #16]
    adr x30, .Lphase51_target_texture_height_after
    str x30, [sp, #-32]!
    adrp x16, dfu_perf_terrain_profile_cont_target_texture_height
    ldr x16, [x16, :lo12:dfu_perf_terrain_profile_cont_target_texture_height]
    br x16
.Lphase51_target_texture_height_after:
    ldr x1, [sp, #16]
    bl dfu_perf_terrain_profile_note_target_texture_height
    ldp x29, x30, [sp], #32
    ret
.size dfu_perf_terrain_profile_target_texture_height, .-dfu_perf_terrain_profile_target_texture_height

.extern dfu_perf_terrain_profile_override_heightmap_pixel_error
.global dfu_perf_terrain_profile_terrain_pixel_error
.type dfu_perf_terrain_profile_terrain_pixel_error, %function
dfu_perf_terrain_profile_terrain_pixel_error:
    stp x0, x30, [sp, #-16]!
    ldr s0, [x0, #548]
    bl dfu_perf_terrain_profile_override_heightmap_pixel_error
    ldr x30, [sp, #8]
    add sp, sp, #16
    ret
.size dfu_perf_terrain_profile_terrain_pixel_error, .-dfu_perf_terrain_profile_terrain_pixel_error

.extern dfu_perf_terrain_profile_override_terrain_distance
.global dfu_perf_terrain_profile_terrain_distance
.type dfu_perf_terrain_profile_terrain_distance, %function
dfu_perf_terrain_profile_terrain_distance:
    stp x0, x30, [sp, #-16]!
    ldr w0, [x0, #544]
    bl dfu_perf_terrain_profile_override_terrain_distance
    ldr x30, [sp, #8]
    add sp, sp, #16
    ret
.size dfu_perf_terrain_profile_terrain_distance, .-dfu_perf_terrain_profile_terrain_distance

.extern dfu_perf_terrain_profile_note_nature_layout_suppressed
.global dfu_perf_terrain_profile_nature_layout
.type dfu_perf_terrain_profile_nature_layout, %function
dfu_perf_terrain_profile_nature_layout:
    stp x0, x30, [sp, #-16]!
    bl dfu_perf_terrain_profile_note_nature_layout_suppressed
    ldr x30, [sp, #8]
    add sp, sp, #16
    ret
.size dfu_perf_terrain_profile_nature_layout, .-dfu_perf_terrain_profile_nature_layout

.section .note.GNU-stack,"",%progbits

#endif
