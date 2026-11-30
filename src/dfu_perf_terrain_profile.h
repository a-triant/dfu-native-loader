/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_PERF_TERRAIN_PROFILE_H
#define DFU_PERF_TERRAIN_PROFILE_H

#include "nxloader.h"

typedef enum dfu_perf_terrain_profile {
    DFU_PERF_TERRAIN_PROFILE_BASELINE = 0,
    DFU_PERF_TERRAIN_PROFILE_ARRAY_ANISO1,
    DFU_PERF_TERRAIN_PROFILE_ATLAS_FALLBACK,
    DFU_PERF_TERRAIN_PROFILE_TERRAIN_SOLID_COLOR,
    DFU_PERF_TERRAIN_PROFILE_TERRAIN_LAST_MIP,
    DFU_PERF_TERRAIN_PROFILE_TERRAIN_FIXED_LAYER,
    DFU_PERF_TERRAIN_PROFILE_TERRAIN_ULTRA_COARSE,
    DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240,
    DFU_PERF_TERRAIN_PROFILE_TERRAIN_ONE_TILE,
    DFU_PERF_TERRAIN_PROFILE_TERRAIN_NO_NATURE,
    DFU_PERF_TERRAIN_PROFILE_TERRAIN_DRAW_OFF,
    DFU_PERF_TERRAIN_PROFILE_TERRAIN_LIGHTWEIGHT,
    DFU_PERF_TERRAIN_PROFILE_COUNT,
} dfu_perf_terrain_profile;

/* Invalid values fail closed to BASELINE. */
int dfu_perf_terrain_profile_parse(const char *value,
                                   dfu_perf_terrain_profile *profile);
const char *dfu_perf_terrain_profile_name(dfu_perf_terrain_profile profile);

/* Process state is selected once. The selector has priority over
 * the legacy selector. Missing or invalid input is BASELINE. */
int dfu_perf_terrain_profile_requires_wrappers(void);
int dfu_perf_terrain_profile_requires_arm(void);
int dfu_perf_terrain_profile_is_phase51(void);
/* True only after the selected GLOBAL_RENDER_320X240 profile has survived
 * its exact current-build identity and instruction-guard arm. */
int dfu_perf_terrain_profile_global_render_320x240_active(void);

/* The atlas candidate is owner-supported but requires one exact, guarded
 * SettingsManager getter override.  BASELINE and ANISO1 are no-ops here. */
int dfu_perf_terrain_profile_requires_managed_hook(void);
nxloader_result dfu_perf_terrain_profile_arm(const char *module_path,
                                             nxloader_module *module);

/* Called by the AArch64 owner getter shim after replaying the original load.
 * The active atlas candidate forces the owner decision false in-process only;
 * the persistent settings object and settings.ini are never modified. */
int dfu_perf_terrain_profile_override_enable_texture_arrays(int owner_value);

/* Exact owner-build getter shims. These return the selected
 * diagnostic value only while the guarded profile is active. */
int dfu_perf_terrain_profile_override_resolution_width(int owner_value);
int dfu_perf_terrain_profile_override_resolution_height(int owner_value);
float dfu_perf_terrain_profile_override_heightmap_pixel_error(
    float owner_value);
int dfu_perf_terrain_profile_override_terrain_distance(int owner_value);
void dfu_perf_terrain_profile_note_nature_layout_suppressed(void);

/* Current-build managed resolution readback hooks.  These are installed only
 * for GLOBAL_RENDER_320X240 after exact entry guards match.  They collect one
 * bounded post-apply snapshot; they never write owner settings or persist
 * diagnostic state. */
int dfu_perf_terrain_profile_note_screen_width(int value);
int dfu_perf_terrain_profile_note_screen_height(int value);
void dfu_perf_terrain_profile_note_current_resolution(const int *resolution);
uintptr_t dfu_perf_terrain_profile_note_camera_main(uintptr_t camera);
int dfu_perf_terrain_profile_note_camera_pixel_width(int value,
                                                     uintptr_t camera);
int dfu_perf_terrain_profile_note_camera_pixel_height(int value,
                                                      uintptr_t camera);
uintptr_t dfu_perf_terrain_profile_note_camera_target_texture(
    uintptr_t texture, uintptr_t camera);
int dfu_perf_terrain_profile_note_target_texture_width(int value,
                                                       uintptr_t texture);
int dfu_perf_terrain_profile_note_target_texture_height(int value,
                                                        uintptr_t texture);
void dfu_perf_terrain_profile_note_resolution_frame(void);

/* The following state is deliberately limited to the exact owner-backed
 * texture boundary qualified by the graph capture. It is updated
 * from the GL texture wrappers on the guest render context. */
void dfu_perf_terrain_profile_bind_texture(unsigned target, unsigned texture);
void dfu_perf_terrain_profile_delete_textures(int count,
                                              const unsigned *textures);
void dfu_perf_terrain_profile_texture_storage(unsigned target, int level,
                                              int width, int height, int depth,
                                              unsigned internal_format,
                                              unsigned levels);
void dfu_perf_terrain_profile_generate_mipmap(unsigned target);

/* Returns non-zero only when the currently bound texture is the exact
 * qualified array resource and the active profile requests anisotropy 1. */
int dfu_perf_terrain_profile_should_override_anisotropy(unsigned target,
                                                        unsigned parameter);
void dfu_perf_terrain_profile_note_anisotropy_override(float requested);

/* Exact owner-created terrain array resource boundary for the reversible
 * LAST_MIP candidate.  The wrapper changes only base/max level on the
 * qualified 64x64x56 sRGB array. */
int dfu_perf_terrain_profile_should_override_mip(unsigned target,
                                                  unsigned parameter,
                                                  int *effective);
void dfu_perf_terrain_profile_note_mip_override(int requested, int effective);
int dfu_perf_terrain_profile_should_force_last_mip(unsigned target);

#endif /* DFU_PERF_TERRAIN_PROFILE_H */
