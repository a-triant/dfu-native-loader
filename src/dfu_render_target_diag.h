/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Opt-in Unity-level low-resolution world render diagnostic. */
#ifndef DFU_RENDER_TARGET_DIAG_H
#define DFU_RENDER_TARGET_DIAG_H

#include <stdint.h>

#include "nxloader.h"

#define DFU_RENDER_TARGET_DIAG_WIDTH 320
#define DFU_RENDER_TARGET_DIAG_HEIGHT 240
#define DFU_RENDER_TARGET_DIAG_MAX_RESOLVE_ATTEMPTS 120u

typedef struct dfu_render_target_diag {
    void *implementation;
} dfu_render_target_diag;

/* Bounded managed snapshot used by the runtime receipt and host tests.  A
 * negative dimension is UNKNOWN; no owner content or pixel data is stored. */
typedef struct dfu_render_target_diag_snapshot {
    int settings_retro_mode;
    int forced_retro_mode;
    int screen_width;
    int screen_height;
    int current_resolution_width;
    int current_resolution_height;
    int ascreen_width;
    int ascreen_height;
    int camera_pixel_width;
    int camera_pixel_height;
    int target_texture_present;
    int target_texture_width;
    int target_texture_height;
    int target_identity_match;
} dfu_render_target_diag_snapshot;

void dfu_render_target_diag_init(dfu_render_target_diag *state);

/* This performs the exact deployed libil2cpp identity/export gate only.  It
 * does not invoke managed code until before_render() runs on the Unity render
 * thread.  A diagnostic contract failure is deliberately non-fatal to the
 * normal runtime. */
nxloader_result dfu_render_target_diag_configure(
    dfu_render_target_diag *state, const char *module_path,
    const nxloader_module *module, const char *expected_build_id);

void dfu_render_target_diag_set_physical_output(dfu_render_target_diag *state,
                                                int width, int height);

/* Called immediately around one authentic UnityPlayer.nativeRender call. */
void dfu_render_target_diag_before_render(dfu_render_target_diag *state,
                                          uint64_t frame);
void dfu_render_target_diag_after_render(dfu_render_target_diag *state,
                                         uint64_t frame, int render_return);

/* Restores camera/presenter/setting state while the managed runtime is alive.
 * The operation is idempotent and is also safe when the diagnostic never
 * reached its managed setup boundary. */
void dfu_render_target_diag_restore(dfu_render_target_diag *state);
void dfu_render_target_diag_destroy(dfu_render_target_diag *state);

/* Pure receipt qualification: this is intentionally stricter than the old
 * Settings=320 owner override and requires a real 320x240 camera target. */
int dfu_render_target_diag_snapshot_qualified(
    const dfu_render_target_diag_snapshot *snapshot);

#endif /* DFU_RENDER_TARGET_DIAG_H */
