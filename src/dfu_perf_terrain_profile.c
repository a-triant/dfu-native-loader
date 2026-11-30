/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_perf_terrain_profile.h"

#include "dfu_loader.h"
#include "dfu_perf_render_graph.h"

#include <ctype.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define DFU_PHASE50_TERRAIN_PROFILE_ENV "DFU_PHASE50_TERRAIN_PROFILE"
#define DFU_PHASE50_TERRAIN_PROFILE_FILE \
    "config/phase50-terrain-profile"
#define DFU_PHASE51_TERRAIN_PROFILE_ENV "DFU_PHASE51_TERRAIN_DIAGNOSTIC_PROFILE"
#define DFU_PHASE51_TERRAIN_PROFILE_FILE \
    "config/phase51-terrain-diagnostic-profile"

#define DFU_GL_TEXTURE_2D_ARRAY 0x8c1au
#define DFU_GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84feu
#define DFU_GL_TEXTURE_BASE_LEVEL 0x813cu
#define DFU_GL_TEXTURE_MAX_LEVEL 0x813du
#define DFU_GL_SRGB8_ALPHA8 0x8c43u
#define DFU_LIBIL2CPP_BUILD_ID \
    "cc72326dbdd256d9043b0690a3da85eea77f0cda"
#define DFU_GLOBAL_RENDER_LIBIL2CPP_BUILD_ID \
    "b3cd255b3bea72b0602920394313fbcdc7929df7"
#define DFU_SETTINGS_GET_ENABLE_TEXTURE_ARRAYS_VMA UINT64_C(0x1d3ba98)
#define DFU_SETTINGS_ENABLE_TEXTURE_ARRAYS_FIELD_OFFSET 252u

#define DFU_SETTINGS_GET_RESOLUTION_WIDTH_VMA UINT64_C(0x21dd2dc)
#define DFU_SETTINGS_GET_RESOLUTION_HEIGHT_VMA UINT64_C(0x21dd2ec)
#define DFU_RESOLUTION_RECEIPT_SCREEN_WIDTH_VMA UINT64_C(0x3f40f68)
#define DFU_RESOLUTION_RECEIPT_SCREEN_HEIGHT_VMA UINT64_C(0x3f40f90)
#define DFU_RESOLUTION_RECEIPT_CURRENT_RESOLUTION_VMA UINT64_C(0x3f4123c)
#define DFU_RESOLUTION_RECEIPT_CAMERA_MAIN_VMA UINT64_C(0x3f37e40)
#define DFU_RESOLUTION_RECEIPT_CAMERA_PIXEL_WIDTH_VMA UINT64_C(0x3f3734c)
#define DFU_RESOLUTION_RECEIPT_CAMERA_PIXEL_HEIGHT_VMA UINT64_C(0x3f37388)
#define DFU_RESOLUTION_RECEIPT_CAMERA_TARGET_TEXTURE_VMA UINT64_C(0x3f3743c)
#define DFU_RESOLUTION_RECEIPT_TEXTURE_WIDTH_VMA UINT64_C(0x3f4ef14)
#define DFU_RESOLUTION_RECEIPT_TEXTURE_HEIGHT_VMA UINT64_C(0x3f4ef94)
#define DFU_SETTINGS_GET_TERRAIN_DISTANCE_VMA UINT64_C(0x1d3c174)
#define DFU_SETTINGS_GET_TERRAIN_PIXEL_ERROR_VMA UINT64_C(0x1d3c184)
#define DFU_DEFAULT_TERRAIN_NATURE_LAYOUT_VMA UINT64_C(0x1d4f868)
#define DFU_SETTINGS_RESOLUTION_WIDTH_FIELD_OFFSET 72u
#define DFU_SETTINGS_RESOLUTION_HEIGHT_FIELD_OFFSET 76u
#define DFU_SETTINGS_TERRAIN_DISTANCE_FIELD_OFFSET 544u
#define DFU_SETTINGS_TERRAIN_PIXEL_ERROR_FIELD_OFFSET 548u
#define DFU_DEFAULT_TERRAIN_NATURE_LAYOUT_FIELD_OFFSET 0u

#define DFU_RESOLUTION_WIDTH_GUARD "b9404800"
#define DFU_RESOLUTION_HEIGHT_GUARD "b9404c00"
#define DFU_RESOLUTION_RECEIPT_ENTRY_STP_GUARD "a9bf4ffe"
#define DFU_RESOLUTION_RECEIPT_ENTRY_STR_GUARD "f81e0ffe"
#define DFU_TERRAIN_DISTANCE_GUARD "b9422000"
#define DFU_TERRAIN_PIXEL_ERROR_GUARD "bd422400"
#define DFU_DEFAULT_TERRAIN_NATURE_LAYOUT_GUARD "d104c3ff"
#define DFU_TERRAIN_ARRAY_DESCRIPTOR_GUARD \
    "descriptor-GL_TEXTURE_2D_ARRAY-GL_SRGB8_ALPHA8-64x64x56-levels7"

#define DFU_TERRAIN_ARRAY_WIDTH 64
#define DFU_TERRAIN_ARRAY_HEIGHT 64
#define DFU_TERRAIN_ARRAY_DEPTH 56
#define DFU_TERRAIN_ARRAY_LEVELS 7u
#define DFU_TERRAIN_ARRAY_LEVEL_MASK ((1u << DFU_TERRAIN_ARRAY_LEVELS) - 1u)
#define DFU_TERRAIN_PROFILE_MAX_TEXTURES 1024u

typedef struct dfu_perf_terrain_texture {
    unsigned id;
    unsigned target;
    unsigned internal_format;
    unsigned levels;
    unsigned level_mask;
    int width;
    int height;
    int depth;
    int base_valid;
    int valid;
    int aniso_match_recorded;
    int last_mip_match_recorded;
    int last_mip_forced;
    int base_level;
    int max_level;
} dfu_perf_terrain_texture;

static pthread_once_t g_profile_once = PTHREAD_ONCE_INIT;
static dfu_perf_terrain_profile g_profile =
    DFU_PERF_TERRAIN_PROFILE_BASELINE;
static char g_profile_source[32] = "default";
static char g_profile_path[PATH_MAX];
static unsigned g_bound_array_texture;
static dfu_perf_terrain_texture g_textures[DFU_TERRAIN_PROFILE_MAX_TEXTURES];
static unsigned g_aniso_matched_resource_count;
static unsigned g_aniso_override_call_count;
static int g_aniso_match_receipt_emitted;
static int g_aniso_override_receipt_emitted;
static unsigned g_setting_call_count;
static int g_profile_disabled;
static unsigned g_resolution_width_call_count;
static unsigned g_resolution_height_call_count;
static unsigned g_terrain_pixel_error_call_count;
static unsigned g_terrain_distance_call_count;
static unsigned g_nature_suppressed_call_count;
static unsigned g_last_mip_matched_resource_count;
static unsigned g_last_mip_override_call_count;
static int g_phase51_effect_receipt_emitted;
static int g_phase51_hooks_armed;

enum {
    DFU_RESOLUTION_SEEN_SETTINGS_WIDTH = 1u << 0,
    DFU_RESOLUTION_SEEN_SETTINGS_HEIGHT = 1u << 1,
    DFU_RESOLUTION_SEEN_SCREEN_WIDTH = 1u << 2,
    DFU_RESOLUTION_SEEN_SCREEN_HEIGHT = 1u << 3,
    DFU_RESOLUTION_SEEN_CURRENT_RESOLUTION = 1u << 4,
    DFU_RESOLUTION_SEEN_CAMERA_MAIN = 1u << 5,
    DFU_RESOLUTION_SEEN_CAMERA_PIXEL_WIDTH = 1u << 6,
    DFU_RESOLUTION_SEEN_CAMERA_PIXEL_HEIGHT = 1u << 7,
    DFU_RESOLUTION_SEEN_CAMERA_TARGET_TEXTURE = 1u << 8,
    DFU_RESOLUTION_SEEN_TARGET_TEXTURE_WIDTH = 1u << 9,
    DFU_RESOLUTION_SEEN_TARGET_TEXTURE_HEIGHT = 1u << 10,
};

static unsigned g_resolution_receipt_seen;
static int g_resolution_settings_width = -1;
static int g_resolution_settings_height = -1;
static int g_resolution_screen_width = -1;
static int g_resolution_screen_height = -1;
static int g_resolution_current_width = -1;
static int g_resolution_current_height = -1;
static uintptr_t g_resolution_active_camera;
static int g_resolution_camera_pixel_width = -1;
static int g_resolution_camera_pixel_height = -1;
static uintptr_t g_resolution_target_texture;
static int g_resolution_target_texture_width = -1;
static int g_resolution_target_texture_height = -1;
static unsigned g_resolution_receipt_frame_count;
static int g_resolution_receipt_submitted;

#if defined(__aarch64__)
static int g_setting_hook_armed;
extern void dfu_perf_terrain_profile_enable_texture_arrays(void);
extern void dfu_perf_terrain_profile_resolution_width(void);
extern void dfu_perf_terrain_profile_resolution_height(void);
extern void dfu_perf_terrain_profile_terrain_pixel_error(void);
extern void dfu_perf_terrain_profile_terrain_distance(void);
extern void dfu_perf_terrain_profile_nature_layout(void);
extern void dfu_perf_terrain_profile_screen_width(void);
extern void dfu_perf_terrain_profile_screen_height(void);
extern void dfu_perf_terrain_profile_current_resolution(void);
extern void dfu_perf_terrain_profile_camera_main(void);
extern void dfu_perf_terrain_profile_camera_pixel_width(void);
extern void dfu_perf_terrain_profile_camera_pixel_height(void);
extern void dfu_perf_terrain_profile_camera_target_texture(void);
extern void dfu_perf_terrain_profile_target_texture_width(void);
extern void dfu_perf_terrain_profile_target_texture_height(void);

uintptr_t dfu_perf_terrain_profile_cont_screen_width;
uintptr_t dfu_perf_terrain_profile_cont_screen_height;
uintptr_t dfu_perf_terrain_profile_cont_current_resolution;
uintptr_t dfu_perf_terrain_profile_cont_camera_main;
uintptr_t dfu_perf_terrain_profile_cont_camera_pixel_width;
uintptr_t dfu_perf_terrain_profile_cont_camera_pixel_height;
uintptr_t dfu_perf_terrain_profile_cont_camera_target_texture;
uintptr_t dfu_perf_terrain_profile_cont_target_texture_width;
uintptr_t dfu_perf_terrain_profile_cont_target_texture_height;

typedef struct dfu_resolution_receipt_hook {
    uint64_t vma;
    const unsigned char *guard;
    uintptr_t *continuation;
    uintptr_t destination;
    unsigned char *target;
} dfu_resolution_receipt_hook;
#endif

static int equal_ascii_case(const char *left, const char *right)
{
    if (!left || !right)
        return 0;
    while (*left && *right) {
        if (toupper((unsigned char)*left) != toupper((unsigned char)*right))
            return 0;
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static const char *phase51_build_id(dfu_perf_terrain_profile profile)
{
    /* GLOBAL_RENDER_320X240 is the only producer remapped to the
     * currently deployed lifetimefix image. Keep every older profile tied
     * to its original exact-family evidence. */
    return profile == DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240
               ? DFU_GLOBAL_RENDER_LIBIL2CPP_BUILD_ID
               : DFU_LIBIL2CPP_BUILD_ID;
}

int dfu_perf_terrain_profile_parse(const char *value,
                                   dfu_perf_terrain_profile *profile)
{
    dfu_perf_terrain_profile parsed;

    if (!value || !*value)
        return 0;
    if (equal_ascii_case(value, "BASELINE"))
        parsed = DFU_PERF_TERRAIN_PROFILE_BASELINE;
    else if (equal_ascii_case(value, "TERRAIN_ARRAY_ANISO1"))
        parsed = DFU_PERF_TERRAIN_PROFILE_ARRAY_ANISO1;
    else if (equal_ascii_case(value, "TERRAIN_ATLAS_FALLBACK"))
        parsed = DFU_PERF_TERRAIN_PROFILE_ATLAS_FALLBACK;
    else if (equal_ascii_case(value, "TERRAIN_SOLID_COLOR"))
        parsed = DFU_PERF_TERRAIN_PROFILE_TERRAIN_SOLID_COLOR;
    else if (equal_ascii_case(value, "TERRAIN_LAST_MIP"))
        parsed = DFU_PERF_TERRAIN_PROFILE_TERRAIN_LAST_MIP;
    else if (equal_ascii_case(value, "TERRAIN_FIXED_LAYER"))
        parsed = DFU_PERF_TERRAIN_PROFILE_TERRAIN_FIXED_LAYER;
    else if (equal_ascii_case(value, "TERRAIN_ULTRA_COARSE"))
        parsed = DFU_PERF_TERRAIN_PROFILE_TERRAIN_ULTRA_COARSE;
    else if (equal_ascii_case(value, "GLOBAL_RENDER_320X240"))
        parsed = DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240;
    else if (equal_ascii_case(value, "TERRAIN_ONE_TILE"))
        parsed = DFU_PERF_TERRAIN_PROFILE_TERRAIN_ONE_TILE;
    else if (equal_ascii_case(value, "TERRAIN_NO_NATURE"))
        parsed = DFU_PERF_TERRAIN_PROFILE_TERRAIN_NO_NATURE;
    else if (equal_ascii_case(value, "TERRAIN_DRAW_OFF"))
        parsed = DFU_PERF_TERRAIN_PROFILE_TERRAIN_DRAW_OFF;
    else if (equal_ascii_case(value, "TERRAIN_LIGHTWEIGHT"))
        parsed = DFU_PERF_TERRAIN_PROFILE_TERRAIN_LIGHTWEIGHT;
    else
        return 0;
    if (profile)
        *profile = parsed;
    return 1;
}

const char *dfu_perf_terrain_profile_name(dfu_perf_terrain_profile profile)
{
    switch (profile) {
    case DFU_PERF_TERRAIN_PROFILE_ARRAY_ANISO1:
        return "TERRAIN_ARRAY_ANISO1";
    case DFU_PERF_TERRAIN_PROFILE_ATLAS_FALLBACK:
        return "TERRAIN_ATLAS_FALLBACK";
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_SOLID_COLOR:
        return "TERRAIN_SOLID_COLOR";
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_LAST_MIP:
        return "TERRAIN_LAST_MIP";
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_FIXED_LAYER:
        return "TERRAIN_FIXED_LAYER";
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_ULTRA_COARSE:
        return "TERRAIN_ULTRA_COARSE";
    case DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240:
        return "GLOBAL_RENDER_320X240";
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_ONE_TILE:
        return "TERRAIN_ONE_TILE";
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_NO_NATURE:
        return "TERRAIN_NO_NATURE";
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_DRAW_OFF:
        return "TERRAIN_DRAW_OFF";
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_LIGHTWEIGHT:
        return "TERRAIN_LIGHTWEIGHT";
    case DFU_PERF_TERRAIN_PROFILE_BASELINE:
    default:
        return "BASELINE";
    }
}

static void trim_value(char *value)
{
    size_t length;
    char *start = value;

    if (!value)
        return;
    while (*start && isspace((unsigned char)*start))
        ++start;
    if (start != value)
        memmove(value, start, strlen(start) + 1u);
    length = strlen(value);
    while (length > 0u && isspace((unsigned char)value[length - 1u]))
        value[--length] = '\0';
}

static int is_phase51_profile_value(dfu_perf_terrain_profile profile)
{
    return profile >= DFU_PERF_TERRAIN_PROFILE_TERRAIN_SOLID_COLOR &&
           profile < DFU_PERF_TERRAIN_PROFILE_COUNT;
}

static int parse_profile_for_source(const char *value, int allow_phase51,
                                    dfu_perf_terrain_profile *profile)
{
    dfu_perf_terrain_profile parsed;

    if (!dfu_perf_terrain_profile_parse(value, &parsed))
        return 0;
    if (!allow_phase51 && is_phase51_profile_value(parsed))
        return 0;
    if (profile)
        *profile = parsed;
    return 1;
}

static void note_phase51_selection(void)
{
    const char *name = dfu_perf_terrain_profile_name(g_profile);
    const char *owner_route = "unqualified";
    const char *owner_setting = "unqualified";
    const char *guard = "unqualified";
    int effective = 0;
    uint64_t target_rva = 0;
    unsigned field_offset = 0;

    switch (g_profile) {
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_SOLID_COLOR:
        owner_route = "owner terrain fragment/material path";
        owner_setting = "terrain fragment/material";
        guard = "shader/material semantic boundary not proven";
        break;
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_LAST_MIP:
        owner_route = "owner-created terrain texture array resource";
        owner_setting = "terrain texture array resource";
        guard = DFU_TERRAIN_ARRAY_DESCRIPTOR_GUARD;
        break;
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_FIXED_LAYER:
        owner_route = "owner terrain array layer selection";
        owner_setting = "terrain array layer";
        guard = "layer semantic boundary not proven";
        break;
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_ULTRA_COARSE:
        owner_route = "DaggerfallTerrain.PromoteTerrainData";
        owner_setting = "TerrainHeightmapPixelError";
        guard = DFU_TERRAIN_PIXEL_ERROR_GUARD;
        target_rva = DFU_SETTINGS_GET_TERRAIN_PIXEL_ERROR_VMA;
        field_offset = DFU_SETTINGS_TERRAIN_PIXEL_ERROR_FIELD_OFFSET;
        effective = 200;
        break;
    case DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240:
        owner_route = "SettingsManager.SetScreenResolution";
        owner_setting = "ResolutionWidth+ResolutionHeight";
        guard = DFU_RESOLUTION_WIDTH_GUARD "+" DFU_RESOLUTION_HEIGHT_GUARD;
        target_rva = DFU_SETTINGS_GET_RESOLUTION_WIDTH_VMA;
        field_offset = DFU_SETTINGS_RESOLUTION_WIDTH_FIELD_OFFSET;
        effective = 320;
        break;
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_ONE_TILE:
        owner_route = "StartGameBehaviour -> StreamingWorld.TerrainDistance";
        owner_setting = "TerrainDistance";
        guard = DFU_TERRAIN_DISTANCE_GUARD;
        target_rva = DFU_SETTINGS_GET_TERRAIN_DISTANCE_VMA;
        field_offset = DFU_SETTINGS_TERRAIN_DISTANCE_FIELD_OFFSET;
        break;
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_NO_NATURE:
        owner_route = "DefaultTerrainNature.LayoutNature";
        owner_setting = "DefaultTerrainNature.LayoutNature";
        guard = DFU_DEFAULT_TERRAIN_NATURE_LAYOUT_GUARD;
        target_rva = DFU_DEFAULT_TERRAIN_NATURE_LAYOUT_VMA;
        break;
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_DRAW_OFF:
        owner_route = "owner terrain draw boundary";
        owner_setting = "terrain draw";
        guard = "owner draw boundary not proven";
        break;
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_LIGHTWEIGHT:
        owner_route = "owner terrain lightweight boundary";
        owner_setting = "terrain lightweight";
        guard = "owner lightweight boundary not proven";
        break;
    default:
        return;
    }
    (void)fprintf(stderr,
                  "PHASE51_TERRAIN_PROFILE name=%s source=%s "
                  "owner_route=%s owner_setting=%s target_rva=0x%llx "
                  "field_offset=%u\n",
                  name, g_profile_source, owner_route, owner_setting,
                  (unsigned long long)target_rva, field_offset);
    dfu_perf_render_graph_note_phase51_selected(
        name, g_profile_source, owner_route, owner_setting, "runtime-value",
        effective, target_rva, field_offset, guard, phase51_build_id(g_profile));
}

static void select_profile_once(void)
{
    const char *phase51_environment =
        getenv(DFU_PHASE51_TERRAIN_PROFILE_ENV);
    const char *environment = getenv(DFU_PHASE50_TERRAIN_PROFILE_ENV);
    const char *runtime_dir;
    char value[64];
    FILE *input;
    int written;
    dfu_perf_terrain_profile parsed;

    if (phase51_environment) {
        if (*phase51_environment &&
            parse_profile_for_source(phase51_environment, 1, &parsed)) {
            g_profile = parsed;
            (void)snprintf(g_profile_source, sizeof(g_profile_source),
                           "environment");
        } else {
            g_profile = DFU_PERF_TERRAIN_PROFILE_BASELINE;
            (void)snprintf(g_profile_source, sizeof(g_profile_source),
                           "invalid-environment");
        }
        goto receipt;
    }

    runtime_dir = getenv("DFU_RUNTIME_DIR");
    if (runtime_dir && runtime_dir[0] == '/') {
        written = snprintf(g_profile_path, sizeof(g_profile_path), "%s/%s",
                           runtime_dir, DFU_PHASE51_TERRAIN_PROFILE_FILE);
        if (written <= 0 || written >= (int)sizeof(g_profile_path)) {
            g_profile_path[0] = '\0';
            (void)snprintf(g_profile_source, sizeof(g_profile_source),
                           "invalid-path");
            goto receipt;
        }
        input = fopen(g_profile_path, "r");
        if (input) {
            value[0] = '\0';
            if (!fgets(value, sizeof(value), input)) {
                (void)snprintf(g_profile_source, sizeof(g_profile_source),
                               "invalid-config");
                (void)fclose(input);
                goto receipt;
            }
            (void)fclose(input);
            trim_value(value);
            if (parse_profile_for_source(value, 1, &parsed))
                g_profile = parsed;
            else
                g_profile = DFU_PERF_TERRAIN_PROFILE_BASELINE;
            if (g_profile == DFU_PERF_TERRAIN_PROFILE_BASELINE &&
                !equal_ascii_case(value, "BASELINE"))
                (void)snprintf(g_profile_source, sizeof(g_profile_source),
                               "invalid-config");
            else
                (void)snprintf(g_profile_source, sizeof(g_profile_source),
                               "config");
            goto receipt;
        }
    }

    if (environment && *environment) {
        if (parse_profile_for_source(environment, 0, &parsed)) {
            g_profile = parsed;
            (void)snprintf(g_profile_source, sizeof(g_profile_source),
                           "environment");
        } else {
            g_profile = DFU_PERF_TERRAIN_PROFILE_BASELINE;
            (void)snprintf(g_profile_source, sizeof(g_profile_source),
                           "invalid-environment");
        }
        goto receipt;
    }

    runtime_dir = getenv("DFU_RUNTIME_DIR");
    if (!runtime_dir || runtime_dir[0] != '/')
        goto receipt;
    written = snprintf(g_profile_path, sizeof(g_profile_path), "%s/%s",
                       runtime_dir, DFU_PHASE50_TERRAIN_PROFILE_FILE);
    if (written <= 0 || written >= (int)sizeof(g_profile_path)) {
        g_profile_path[0] = '\0';
        (void)snprintf(g_profile_source, sizeof(g_profile_source),
                       "invalid-path");
        goto receipt;
    }

    input = fopen(g_profile_path, "r");
    if (!input)
        goto receipt;
    value[0] = '\0';
    if (!fgets(value, sizeof(value), input)) {
        (void)snprintf(g_profile_source, sizeof(g_profile_source),
                       "invalid-config");
        (void)fclose(input);
        goto receipt;
    }
    (void)fclose(input);
    trim_value(value);
    if (parse_profile_for_source(value, 0, &parsed)) {
        g_profile = parsed;
        (void)snprintf(g_profile_source, sizeof(g_profile_source), "config");
    } else {
        g_profile = DFU_PERF_TERRAIN_PROFILE_BASELINE;
        (void)snprintf(g_profile_source, sizeof(g_profile_source),
                       "invalid-config");
    }

receipt:
    /* BASELINE is intentionally silent so ordinary runtime logs remain
     * dormant.  An active experiment gets one bounded identity receipt. */
    if (g_profile == DFU_PERF_TERRAIN_PROFILE_ARRAY_ANISO1) {
        (void)fprintf(stderr,
                      "PHASE50_TERRAIN_PROFILE name=%s source=%s "
                      "target=GL_TEXTURE_2D_ARRAY "
                      "descriptor=%dx%dx%d levels=%u internal=%u "
                      "anisotropy=1\n",
                      dfu_perf_terrain_profile_name(g_profile),
                      g_profile_source, DFU_TERRAIN_ARRAY_WIDTH,
                      DFU_TERRAIN_ARRAY_HEIGHT, DFU_TERRAIN_ARRAY_DEPTH,
                      DFU_TERRAIN_ARRAY_LEVELS, DFU_GL_SRGB8_ALPHA8);
    } else if (g_profile == DFU_PERF_TERRAIN_PROFILE_ATLAS_FALLBACK) {
        (void)fprintf(stderr,
                      "PHASE50_TERRAIN_PROFILE name=%s source=%s "
                      "owner_route=TilemapTerrainMaterialProvider "
                      "owner_setting=EnableTextureArrays "
                      "requested=runtime-value effective=0 "
                      "target_rva=0x%llx field_offset=%u\n",
                      dfu_perf_terrain_profile_name(g_profile),
                      g_profile_source,
                      (unsigned long long)
                          DFU_SETTINGS_GET_ENABLE_TEXTURE_ARRAYS_VMA,
                      DFU_SETTINGS_ENABLE_TEXTURE_ARRAYS_FIELD_OFFSET);
        dfu_perf_render_graph_note_terrain_atlas_selected(
            g_profile_source, DFU_SETTINGS_GET_ENABLE_TEXTURE_ARRAYS_VMA,
            DFU_SETTINGS_ENABLE_TEXTURE_ARRAYS_FIELD_OFFSET);
    } else if (is_phase51_profile_value(g_profile)) {
        note_phase51_selection();
    }
}

static dfu_perf_terrain_profile selected_profile(void)
{
    (void)pthread_once(&g_profile_once, select_profile_once);
    return g_profile;
}

int dfu_perf_terrain_profile_requires_wrappers(void)
{
    dfu_perf_terrain_profile profile = selected_profile();

    if (g_profile_disabled)
        return 0;
    return profile == DFU_PERF_TERRAIN_PROFILE_ARRAY_ANISO1 ||
           profile == DFU_PERF_TERRAIN_PROFILE_TERRAIN_LAST_MIP;
}

int dfu_perf_terrain_profile_requires_managed_hook(void)
{
    dfu_perf_terrain_profile profile = selected_profile();

    if (g_profile_disabled)
        return 0;
    return profile == DFU_PERF_TERRAIN_PROFILE_ATLAS_FALLBACK ||
           profile == DFU_PERF_TERRAIN_PROFILE_TERRAIN_ULTRA_COARSE ||
           profile == DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240 ||
           profile == DFU_PERF_TERRAIN_PROFILE_TERRAIN_ONE_TILE ||
           profile == DFU_PERF_TERRAIN_PROFILE_TERRAIN_NO_NATURE;
}

int dfu_perf_terrain_profile_requires_arm(void)
{
    dfu_perf_terrain_profile profile = selected_profile();

    if (g_profile_disabled)
        return 0;
    return profile == DFU_PERF_TERRAIN_PROFILE_ATLAS_FALLBACK ||
           is_phase51_profile_value(profile);
}

int dfu_perf_terrain_profile_is_phase51(void)
{
    return is_phase51_profile_value(selected_profile());
}

static int phase51_profile_active(dfu_perf_terrain_profile profile)
{
    return selected_profile() == profile && !g_profile_disabled;
}

int dfu_perf_terrain_profile_global_render_320x240_active(void)
{
    return phase51_profile_active(
               DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240) &&
           g_phase51_hooks_armed != 0;
}

static void phase51_note_effect(
    const char *effect, const char *owner_setting, int requested, int effective,
    unsigned call_count, unsigned match_count, unsigned override_count,
    unsigned resource_target, unsigned resource_internal_format,
    int resource_width, int resource_height, int resource_depth,
    unsigned resource_levels, int effective_base_level,
    int effective_max_level, int observed_width, int observed_height,
    int observed_active_tiles, uint64_t observed_terrain_triangles)
{
    if (__atomic_exchange_n(&g_phase51_effect_receipt_emitted, 1,
                            __ATOMIC_RELAXED) != 0)
        return;
    (void)fprintf(stderr,
                  "PHASE51_TERRAIN_PROFILE_EFFECT name=%s effect=%s "
                  "owner_setting=%s requested=%d effective=%d call_count=%u "
                  "match_count=%u override_count=%u\n",
                  dfu_perf_terrain_profile_name(selected_profile()), effect,
                  owner_setting, requested, effective, call_count, match_count,
                  override_count);
    dfu_perf_render_graph_note_phase51_effect(
        dfu_perf_terrain_profile_name(selected_profile()), effect,
        owner_setting, requested, effective, call_count, match_count,
        override_count, resource_target, resource_internal_format,
        resource_width, resource_height, resource_depth, resource_levels,
        effective_base_level, effective_max_level, observed_width,
        observed_height, observed_active_tiles, observed_terrain_triangles);
}

int dfu_perf_terrain_profile_override_resolution_width(int owner_value)
{
    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240))
        return owner_value;
    ++g_resolution_width_call_count;
    g_resolution_settings_width = 320;
    g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_SETTINGS_WIDTH;
    if (g_resolution_height_call_count > 0u)
        phase51_note_effect(
            "resolution_override", "ResolutionWidth+ResolutionHeight",
            owner_value, 320,
            g_resolution_width_call_count + g_resolution_height_call_count,
            0u, 1u, 0u, 0u, 0, 0, 0, 0u, -1, -1, 320, 240, 0, 0u);
    return 320;
}

int dfu_perf_terrain_profile_override_resolution_height(int owner_value)
{
    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240))
        return owner_value;
    ++g_resolution_height_call_count;
    g_resolution_settings_height = 240;
    g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_SETTINGS_HEIGHT;
    if (g_resolution_width_call_count > 0u)
        phase51_note_effect(
            "resolution_override", "ResolutionWidth+ResolutionHeight",
            owner_value, 320,
            g_resolution_width_call_count + g_resolution_height_call_count,
            0u, 1u, 0u, 0u, 0, 0, 0, 0u, -1, -1, 320, 240, 0, 0u);
    return 240;
}

int dfu_perf_terrain_profile_note_screen_width(int value)
{
    if (phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240)) {
        g_resolution_screen_width = value;
        g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_SCREEN_WIDTH;
    }
    return value;
}

int dfu_perf_terrain_profile_note_screen_height(int value)
{
    if (phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240)) {
        g_resolution_screen_height = value;
        g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_SCREEN_HEIGHT;
    }
    return value;
}

void dfu_perf_terrain_profile_note_current_resolution(const int *resolution)
{
    if (!resolution ||
        !phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240))
        return;
    /* Unity's exact Resolution_t layout is { int width; int height; ... }.
     * The current-resolution injected wrapper supplies this stack value after
     * the owner icall has filled it. */
    g_resolution_current_width = resolution[0];
    g_resolution_current_height = resolution[1];
    g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_CURRENT_RESOLUTION;
}

uintptr_t dfu_perf_terrain_profile_note_camera_main(uintptr_t camera)
{
    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240))
        return camera;
    if (g_resolution_active_camera != camera) {
        g_resolution_active_camera = camera;
        g_resolution_camera_pixel_width = -1;
        g_resolution_camera_pixel_height = -1;
        g_resolution_target_texture = 0;
        g_resolution_target_texture_width = -1;
        g_resolution_target_texture_height = -1;
        g_resolution_receipt_seen &=
            ~(DFU_RESOLUTION_SEEN_CAMERA_PIXEL_WIDTH |
              DFU_RESOLUTION_SEEN_CAMERA_PIXEL_HEIGHT |
              DFU_RESOLUTION_SEEN_CAMERA_TARGET_TEXTURE |
              DFU_RESOLUTION_SEEN_TARGET_TEXTURE_WIDTH |
              DFU_RESOLUTION_SEEN_TARGET_TEXTURE_HEIGHT);
    }
    g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_CAMERA_MAIN;
    return camera;
}

int dfu_perf_terrain_profile_note_camera_pixel_width(int value,
                                                     uintptr_t camera)
{
    if (phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240) &&
        camera && camera == g_resolution_active_camera) {
        g_resolution_camera_pixel_width = value;
        g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_CAMERA_PIXEL_WIDTH;
    }
    return value;
}

int dfu_perf_terrain_profile_note_camera_pixel_height(int value,
                                                      uintptr_t camera)
{
    if (phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240) &&
        camera && camera == g_resolution_active_camera) {
        g_resolution_camera_pixel_height = value;
        g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_CAMERA_PIXEL_HEIGHT;
    }
    return value;
}

uintptr_t dfu_perf_terrain_profile_note_camera_target_texture(
    uintptr_t texture, uintptr_t camera)
{
    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240) ||
        !camera || camera != g_resolution_active_camera)
        return texture;
    if (g_resolution_target_texture != texture) {
        g_resolution_target_texture = texture;
        g_resolution_target_texture_width = -1;
        g_resolution_target_texture_height = -1;
        g_resolution_receipt_seen &=
            ~(DFU_RESOLUTION_SEEN_TARGET_TEXTURE_WIDTH |
              DFU_RESOLUTION_SEEN_TARGET_TEXTURE_HEIGHT);
    }
    g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_CAMERA_TARGET_TEXTURE;
    return texture;
}

int dfu_perf_terrain_profile_note_target_texture_width(int value,
                                                       uintptr_t texture)
{
    if (phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240) &&
        texture && texture == g_resolution_target_texture) {
        g_resolution_target_texture_width = value;
        g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_TARGET_TEXTURE_WIDTH;
    }
    return value;
}

int dfu_perf_terrain_profile_note_target_texture_height(int value,
                                                        uintptr_t texture)
{
    if (phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240) &&
        texture && texture == g_resolution_target_texture) {
        g_resolution_target_texture_height = value;
        g_resolution_receipt_seen |= DFU_RESOLUTION_SEEN_TARGET_TEXTURE_HEIGHT;
    }
    return value;
}

void dfu_perf_terrain_profile_note_resolution_frame(void)
{
    unsigned required = DFU_RESOLUTION_SEEN_SETTINGS_WIDTH |
                        DFU_RESOLUTION_SEEN_SETTINGS_HEIGHT |
                        DFU_RESOLUTION_SEEN_SCREEN_WIDTH |
                        DFU_RESOLUTION_SEEN_SCREEN_HEIGHT |
                        DFU_RESOLUTION_SEEN_CURRENT_RESOLUTION |
                        DFU_RESOLUTION_SEEN_CAMERA_MAIN |
                        DFU_RESOLUTION_SEEN_CAMERA_PIXEL_WIDTH |
                        DFU_RESOLUTION_SEEN_CAMERA_PIXEL_HEIGHT |
                        DFU_RESOLUTION_SEEN_CAMERA_TARGET_TEXTURE;
    int ready;

    if (g_resolution_receipt_submitted ||
        !phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240) ||
        !dfu_perf_render_graph_window_active())
        return;
    ++g_resolution_receipt_frame_count;
    ready = (g_resolution_receipt_seen & required) == required;
    if (g_resolution_target_texture != 0u)
        ready = ready &&
                (g_resolution_receipt_seen &
                 (DFU_RESOLUTION_SEEN_TARGET_TEXTURE_WIDTH |
                  DFU_RESOLUTION_SEEN_TARGET_TEXTURE_HEIGHT)) ==
                    (DFU_RESOLUTION_SEEN_TARGET_TEXTURE_WIDTH |
                     DFU_RESOLUTION_SEEN_TARGET_TEXTURE_HEIGHT);
    /* Wait for two complete frames in the manually selected window so the
     * values describe the loaded scene, not the startup/menu transition.  If
     * a Unity getter was not reached, submit explicit UNKNOWN fields after a
     * bounded eight-frame wait rather than silently claiming a value. */
    if (g_resolution_receipt_frame_count < 2u ||
        (!ready && g_resolution_receipt_frame_count < 8u))
        return;
    g_resolution_receipt_submitted = 1;
    (void)fprintf(stderr,
                  "PHASE51_RESOLUTION_SNAPSHOT requested_owner_settings=320x240 "
                  "settings=%dx%d screen=%dx%d currentResolution=%dx%d "
                  "camera=%dx%d targetTexture=%s\n",
                  g_resolution_settings_width, g_resolution_settings_height,
                  g_resolution_screen_width,
                  g_resolution_screen_height, g_resolution_current_width,
                  g_resolution_current_height,
                  g_resolution_camera_pixel_width,
                  g_resolution_camera_pixel_height,
                  g_resolution_target_texture == 0u ? "null" : "present");
    dfu_perf_render_graph_note_resolution_snapshot(
        320, 240, g_resolution_settings_width, g_resolution_settings_height,
        g_resolution_screen_width, g_resolution_screen_height,
        g_resolution_current_width, g_resolution_current_height,
        g_resolution_current_width, g_resolution_current_height,
        g_resolution_camera_pixel_width, g_resolution_camera_pixel_height,
        g_resolution_target_texture != 0u,
        g_resolution_target_texture_width,
        g_resolution_target_texture_height);
}

float dfu_perf_terrain_profile_override_heightmap_pixel_error(
    float owner_value)
{
    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_TERRAIN_ULTRA_COARSE))
        return owner_value;
    ++g_terrain_pixel_error_call_count;
    phase51_note_effect(
        "terrain_heightmap_pixel_error_override",
        "TerrainHeightmapPixelError", (int)owner_value, 200,
        g_terrain_pixel_error_call_count, 0u, 1u, 0u, 0u, 0, 0, 0, 0u, -1,
        -1, 0, 0, 0, 0u);
    return 200.0f;
}

int dfu_perf_terrain_profile_override_terrain_distance(int owner_value)
{
    int effective = 0;
    int active_tiles;

    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_TERRAIN_ONE_TILE))
        return owner_value;
    ++g_terrain_distance_call_count;
    /* StreamingWorld derives the square terrain neighborhood as
     * (2 * TerrainDistance + 1)^2.  Keep this receipt value derived from the
     * exact owner setting override rather than treating it as a free-form
     * diagnostic claim. */
    active_tiles = (2 * effective + 1) * (2 * effective + 1);
    phase51_note_effect(
        "terrain_distance_override", "TerrainDistance", owner_value, effective,
        g_terrain_distance_call_count, 0u, 1u, 0u, 0u, 0, 0, 0, 0u, -1,
        -1, 0, 0, active_tiles, 0u);
    return effective;
}

void dfu_perf_terrain_profile_note_nature_layout_suppressed(void)
{
    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_TERRAIN_NO_NATURE))
        return;
    ++g_nature_suppressed_call_count;
    phase51_note_effect(
        "nature_layout_suppressed", "DefaultTerrainNature.LayoutNature", 1, 0,
        g_nature_suppressed_call_count, 0u, 1u, 0u, 0u, 0, 0, 0, 0u, -1,
        -1, 0, 0, 0, 0u);
}

int dfu_perf_terrain_profile_override_enable_texture_arrays(int owner_value)
{
    unsigned call_number;
    int effective = 0;

    if (!dfu_perf_terrain_profile_requires_managed_hook())
        return owner_value;
    call_number = __atomic_add_fetch(&g_setting_call_count, 1u,
                                     __ATOMIC_RELAXED);
    if (call_number == 1u)
        (void)fprintf(stderr,
                      "PHASE50_TERRAIN_PROFILE_SETTING name=%s "
                      "setting=EnableTextureArrays requested=%d effective=%d "
                      "call_count=%u\n",
                      dfu_perf_terrain_profile_name(
                          DFU_PERF_TERRAIN_PROFILE_ATLAS_FALLBACK),
                      owner_value != 0, effective, call_number);
    if (call_number == 1u)
        dfu_perf_render_graph_note_terrain_atlas_setting(
            owner_value, effective, call_number);
    return effective;
}

#if defined(__aarch64__)
static int module_basename_is_libil2cpp(const char *module_path)
{
    const char *basename;

    if (!module_path)
        return 0;
    basename = strrchr(module_path, '/');
    basename = basename ? basename + 1 : module_path;
    return strcmp(basename, "libil2cpp.so") == 0;
}
#endif

static void phase51_arm_receipt(const char *status, const char *owner,
                                uint64_t target_rva,
                                uint64_t secondary_target_rva,
                                unsigned field_offset, const char *guard,
                                int fail_closed)
{
    dfu_perf_render_graph_note_phase51_arm(
        dfu_perf_terrain_profile_name(selected_profile()), status, owner,
        target_rva, secondary_target_rva, field_offset, guard,
        phase51_build_id(selected_profile()), fail_closed);
}

static nxloader_result phase51_arm_failed(const char *reason)
{
    g_profile_disabled = 1;
    (void)fprintf(stderr,
                  "PHASE51_TERRAIN_PROFILE_ARM=FAIL name=%s reason=%s "
                  "fail_closed=true persistent_settings=unchanged\n",
                  dfu_perf_terrain_profile_name(selected_profile()),
                  reason ? reason : "unknown");
    phase51_arm_receipt(
        "FAIL", "exact owner/resource boundary", 0u, 0u, 0u,
        reason ? reason : "guard-failed", 1);
    return NXLOADER_OK;
}

static nxloader_result phase51_arm(const char *module_path,
                                   nxloader_module *module)
{
    dfu_perf_terrain_profile profile = selected_profile();

    if (profile == DFU_PERF_TERRAIN_PROFILE_TERRAIN_LAST_MIP) {
        if (!g_phase51_hooks_armed) {
            g_phase51_hooks_armed = 1;
            (void)fprintf(stderr,
                          "PHASE51_TERRAIN_PROFILE_ARM=PASS name=%s "
                          "owner=owner-created terrain texture array resource "
                          "target_rva=0x0 field_offset=0 guard=%s build_id=%s "
                          "persistent_settings=unchanged\n",
                          dfu_perf_terrain_profile_name(profile),
                          DFU_TERRAIN_ARRAY_DESCRIPTOR_GUARD,
                          DFU_LIBIL2CPP_BUILD_ID);
            phase51_arm_receipt(
                "PASS", "owner-created terrain texture array resource", 0u,
                0u, 0u, DFU_TERRAIN_ARRAY_DESCRIPTOR_GUARD, 0);
        }
        return NXLOADER_OK;
    }

    if (profile != DFU_PERF_TERRAIN_PROFILE_TERRAIN_ULTRA_COARSE &&
        profile != DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240 &&
        profile != DFU_PERF_TERRAIN_PROFILE_TERRAIN_ONE_TILE &&
        profile != DFU_PERF_TERRAIN_PROFILE_TERRAIN_NO_NATURE)
        return phase51_arm_failed("owner-boundary-not-implemented");

#if !defined(__aarch64__)
    (void)module_path;
    (void)module;
    return phase51_arm_failed("not-aarch64");
#else
    static const unsigned char width_guard[4] = {
        0x00, 0x48, 0x40, 0xb9};
    static const unsigned char height_guard[4] = {
        0x00, 0x4c, 0x40, 0xb9};
    static const unsigned char pixel_guard[4] = {
        0x00, 0x24, 0x42, 0xbd};
    static const unsigned char distance_guard[4] = {
        0x00, 0x20, 0x42, 0xb9};
    static const unsigned char nature_guard[4] = {
        0xff, 0xc3, 0x04, 0xd1};
    static const unsigned char receipt_entry_stp_guard[4] = {
        0xfe, 0x4f, 0xbf, 0xa9};
    static const unsigned char receipt_entry_str_guard[4] = {
        0xfe, 0x0f, 0x1e, 0xf8};
    dfu_resolution_receipt_hook receipt_hooks[] = {
        {DFU_RESOLUTION_RECEIPT_SCREEN_WIDTH_VMA,
         receipt_entry_stp_guard,
         &dfu_perf_terrain_profile_cont_screen_width,
         (uintptr_t)dfu_perf_terrain_profile_screen_width, NULL},
        {DFU_RESOLUTION_RECEIPT_SCREEN_HEIGHT_VMA,
         receipt_entry_stp_guard,
         &dfu_perf_terrain_profile_cont_screen_height,
         (uintptr_t)dfu_perf_terrain_profile_screen_height, NULL},
        {DFU_RESOLUTION_RECEIPT_CURRENT_RESOLUTION_VMA,
         receipt_entry_str_guard,
         &dfu_perf_terrain_profile_cont_current_resolution,
         (uintptr_t)dfu_perf_terrain_profile_current_resolution, NULL},
        {DFU_RESOLUTION_RECEIPT_CAMERA_MAIN_VMA,
         receipt_entry_stp_guard,
         &dfu_perf_terrain_profile_cont_camera_main,
         (uintptr_t)dfu_perf_terrain_profile_camera_main, NULL},
        {DFU_RESOLUTION_RECEIPT_CAMERA_PIXEL_WIDTH_VMA,
         receipt_entry_str_guard,
         &dfu_perf_terrain_profile_cont_camera_pixel_width,
         (uintptr_t)dfu_perf_terrain_profile_camera_pixel_width, NULL},
        {DFU_RESOLUTION_RECEIPT_CAMERA_PIXEL_HEIGHT_VMA,
         receipt_entry_str_guard,
         &dfu_perf_terrain_profile_cont_camera_pixel_height,
         (uintptr_t)dfu_perf_terrain_profile_camera_pixel_height, NULL},
        {DFU_RESOLUTION_RECEIPT_CAMERA_TARGET_TEXTURE_VMA,
         receipt_entry_str_guard,
         &dfu_perf_terrain_profile_cont_camera_target_texture,
         (uintptr_t)dfu_perf_terrain_profile_camera_target_texture, NULL},
        {DFU_RESOLUTION_RECEIPT_TEXTURE_WIDTH_VMA,
         receipt_entry_str_guard,
         &dfu_perf_terrain_profile_cont_target_texture_width,
         (uintptr_t)dfu_perf_terrain_profile_target_texture_width, NULL},
        {DFU_RESOLUTION_RECEIPT_TEXTURE_HEIGHT_VMA,
         receipt_entry_str_guard,
         &dfu_perf_terrain_profile_cont_target_texture_height,
         (uintptr_t)dfu_perf_terrain_profile_target_texture_height, NULL},
    };
    const size_t receipt_hook_count =
        sizeof(receipt_hooks) / sizeof(receipt_hooks[0]);
    size_t receipt_index;
    unsigned char *target;
    unsigned char *secondary_target = NULL;
    const unsigned char *guard = NULL;
    const char *guard_text = NULL;
    const char *owner = NULL;
    uint64_t target_rva = 0;
    uint64_t secondary_target_rva = 0;
    unsigned field_offset = 0;
    uintptr_t destination = 0;
    uintptr_t secondary_destination = 0;
    nxloader_result result;

    if (g_phase51_hooks_armed)
        return NXLOADER_OK;
    if (!module_basename_is_libil2cpp(module_path) || !module)
        return phase51_arm_failed("module-not-libil2cpp");
    if (!dfu_file_build_id_matches(module_path, phase51_build_id(profile)))
        return phase51_arm_failed("build-id-mismatch");

    switch (profile) {
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_ULTRA_COARSE:
        target_rva = DFU_SETTINGS_GET_TERRAIN_PIXEL_ERROR_VMA;
        guard = pixel_guard;
        guard_text = DFU_TERRAIN_PIXEL_ERROR_GUARD;
        owner = "SettingsManager.get_TerrainHeightmapPixelError";
        field_offset = DFU_SETTINGS_TERRAIN_PIXEL_ERROR_FIELD_OFFSET;
        destination =
            (uintptr_t)dfu_perf_terrain_profile_terrain_pixel_error;
        break;
    case DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240:
        target_rva = DFU_SETTINGS_GET_RESOLUTION_WIDTH_VMA;
        secondary_target_rva = DFU_SETTINGS_GET_RESOLUTION_HEIGHT_VMA;
        guard = width_guard;
        guard_text = DFU_RESOLUTION_WIDTH_GUARD "+" DFU_RESOLUTION_HEIGHT_GUARD;
        owner = "SettingsManager.get_ResolutionWidth+get_ResolutionHeight";
        field_offset = DFU_SETTINGS_RESOLUTION_WIDTH_FIELD_OFFSET;
        destination = (uintptr_t)dfu_perf_terrain_profile_resolution_width;
        secondary_destination =
            (uintptr_t)dfu_perf_terrain_profile_resolution_height;
        target = nxloader_module_vma_to_pointer(module, target_rva, 4u);
        secondary_target = nxloader_module_vma_to_pointer(
            module, secondary_target_rva, 4u);
        if (!target || !secondary_target ||
            memcmp(target, width_guard, sizeof(width_guard)) != 0 ||
            memcmp(secondary_target, height_guard, sizeof(height_guard)) != 0)
            return phase51_arm_failed("guard-failed");
        /* Validate every receipt entry before changing any owner code.  The
         * readback hooks are a separate bounded diagnostic surface; they do
         * not widen or replace the two exact ResolutionWidth/Height producer
         * hooks above. */
        for (receipt_index = 0; receipt_index < receipt_hook_count;
             ++receipt_index) {
            receipt_hooks[receipt_index].target =
                nxloader_module_vma_to_pointer(
                    module, receipt_hooks[receipt_index].vma, 4u);
            if (!receipt_hooks[receipt_index].target ||
                memcmp(receipt_hooks[receipt_index].target,
                       receipt_hooks[receipt_index].guard, 4u) != 0 ||
                (uintptr_t)receipt_hooks[receipt_index].target >
                    UINTPTR_MAX - 4u)
                return phase51_arm_failed("resolution-receipt-guard-failed");
        }
        result = nxloader_module_install_hook(
            module, (uintptr_t)target, destination, 4u);
        if (result != NXLOADER_OK)
            return phase51_arm_failed("hook-failed");
        result = nxloader_module_install_hook(
            module, (uintptr_t)secondary_target, secondary_destination, 4u);
        if (result != NXLOADER_OK)
            return phase51_arm_failed("hook-failed");
        for (receipt_index = 0; receipt_index < receipt_hook_count;
             ++receipt_index) {
            *receipt_hooks[receipt_index].continuation =
                (uintptr_t)receipt_hooks[receipt_index].target + 4u;
            result = nxloader_module_install_hook(
                module, (uintptr_t)receipt_hooks[receipt_index].target,
                receipt_hooks[receipt_index].destination, 4u);
            if (result != NXLOADER_OK)
                return phase51_arm_failed("resolution-receipt-hook-failed");
        }
        g_phase51_hooks_armed = 1;
        break;
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_ONE_TILE:
        target_rva = DFU_SETTINGS_GET_TERRAIN_DISTANCE_VMA;
        guard = distance_guard;
        guard_text = DFU_TERRAIN_DISTANCE_GUARD;
        owner = "SettingsManager.get_TerrainDistance";
        field_offset = DFU_SETTINGS_TERRAIN_DISTANCE_FIELD_OFFSET;
        destination = (uintptr_t)dfu_perf_terrain_profile_terrain_distance;
        break;
    case DFU_PERF_TERRAIN_PROFILE_TERRAIN_NO_NATURE:
        target_rva = DFU_DEFAULT_TERRAIN_NATURE_LAYOUT_VMA;
        guard = nature_guard;
        guard_text = DFU_DEFAULT_TERRAIN_NATURE_LAYOUT_GUARD;
        owner = "DefaultTerrainNature.LayoutNature";
        destination = (uintptr_t)dfu_perf_terrain_profile_nature_layout;
        break;
    default:
        return phase51_arm_failed("owner-boundary-not-implemented");
    }

    if (!g_phase51_hooks_armed) {
        target = nxloader_module_vma_to_pointer(module, target_rva, 4u);
        if (!target || memcmp(target, guard, 4u) != 0)
            return phase51_arm_failed("guard-failed");
        result = nxloader_module_install_hook(
            module, (uintptr_t)target, destination, 4u);
        if (result != NXLOADER_OK)
            return phase51_arm_failed("hook-failed");
        g_phase51_hooks_armed = 1;
    }
    (void)fprintf(stderr,
                  "PHASE51_TERRAIN_PROFILE_ARM=PASS name=%s owner=%s "
                  "target_rva=0x%llx secondary_target_rva=0x%llx "
                  "field_offset=%u guard=%s build_id=%s "
                  "resolution_receipt_hooks=%s "
                  "persistent_settings=unchanged\n",
                  dfu_perf_terrain_profile_name(profile), owner,
                  (unsigned long long)target_rva,
                  (unsigned long long)secondary_target_rva, field_offset,
                  guard_text, phase51_build_id(profile),
                  profile == DFU_PERF_TERRAIN_PROFILE_GLOBAL_RENDER_320X240
                      ? "9"
                      : "0");
    phase51_arm_receipt("PASS", owner, target_rva, secondary_target_rva,
                        field_offset, guard_text, 0);
    return NXLOADER_OK;
#endif
}

nxloader_result dfu_perf_terrain_profile_arm(const char *module_path,
                                             nxloader_module *module)
{
    dfu_perf_terrain_profile profile = selected_profile();

    if (is_phase51_profile_value(profile))
        return phase51_arm(module_path, module);
    if (!dfu_perf_terrain_profile_requires_managed_hook())
        return NXLOADER_OK;

#if !defined(__aarch64__)
    (void)module_path;
    (void)module;
    (void)fprintf(stderr,
                  "PHASE50_TERRAIN_PROFILE_ARM=FAIL "
                  "name=TERRAIN_ATLAS_FALLBACK reason=not-aarch64\n");
    return NXLOADER_EARCH;
#else
    static const unsigned char guard[4] = {0x00, 0xf0, 0x43, 0x39};
    unsigned char *target;
    nxloader_result result;

    if (g_setting_hook_armed)
        return NXLOADER_OK;
    if (!module_basename_is_libil2cpp(module_path) || !module)
        return NXLOADER_EINVAL;
    if (!dfu_file_build_id_matches(module_path, DFU_LIBIL2CPP_BUILD_ID)) {
        (void)fprintf(stderr,
                      "PHASE50_TERRAIN_PROFILE_ARM=FAIL "
                      "name=TERRAIN_ATLAS_FALLBACK reason=build-id-mismatch\n");
        return NXLOADER_EUNSUPPORTED;
    }
    target = nxloader_module_vma_to_pointer(
        module, DFU_SETTINGS_GET_ENABLE_TEXTURE_ARRAYS_VMA, sizeof(guard));
    if (!target || memcmp(target, guard, sizeof(guard)) != 0) {
        (void)fprintf(stderr,
                      "PHASE50_TERRAIN_PROFILE_ARM=FAIL "
                      "name=TERRAIN_ATLAS_FALLBACK reason=guard-failed "
                      "target_rva=0x%llx\n",
                      (unsigned long long)
                          DFU_SETTINGS_GET_ENABLE_TEXTURE_ARRAYS_VMA);
        return NXLOADER_EBOUNDS;
    }
    result = nxloader_module_install_hook(
        module, (uintptr_t)target,
        (uintptr_t)dfu_perf_terrain_profile_enable_texture_arrays,
        sizeof(guard));
    if (result != NXLOADER_OK) {
        (void)fprintf(stderr,
                      "PHASE50_TERRAIN_PROFILE_ARM=FAIL "
                      "name=TERRAIN_ATLAS_FALLBACK reason=hook-failed "
                      "result=%d target_rva=0x%llx\n",
                      result,
                      (unsigned long long)
                          DFU_SETTINGS_GET_ENABLE_TEXTURE_ARRAYS_VMA);
        return result;
    }
    g_setting_hook_armed = 1;
    (void)fprintf(stderr,
                  "PHASE50_TERRAIN_PROFILE_ARM=PASS "
                  "name=TERRAIN_ATLAS_FALLBACK "
                  "owner=SettingsManager.get_EnableTextureArrays "
                  "target_rva=0x%llx field_offset=%u "
                  "guard=3943f000 build_id=%s "
                  "persistent_settings=unchanged\n",
                  (unsigned long long)
                      DFU_SETTINGS_GET_ENABLE_TEXTURE_ARRAYS_VMA,
                  DFU_SETTINGS_ENABLE_TEXTURE_ARRAYS_FIELD_OFFSET,
                  DFU_LIBIL2CPP_BUILD_ID);
    dfu_perf_render_graph_note_terrain_atlas_arm(
        DFU_SETTINGS_GET_ENABLE_TEXTURE_ARRAYS_VMA,
        DFU_SETTINGS_ENABLE_TEXTURE_ARRAYS_FIELD_OFFSET, "3943f000",
        DFU_LIBIL2CPP_BUILD_ID);
    return NXLOADER_OK;
#endif
}

static dfu_perf_terrain_texture *find_texture(unsigned texture)
{
    size_t index;

    if (texture == 0u)
        return NULL;
    for (index = 0; index < DFU_TERRAIN_PROFILE_MAX_TEXTURES; ++index) {
        if (g_textures[index].valid && g_textures[index].id == texture)
            return &g_textures[index];
    }
    return NULL;
}

static dfu_perf_terrain_texture *find_or_create_texture(unsigned texture)
{
    dfu_perf_terrain_texture *record;
    size_t index;

    record = find_texture(texture);
    if (record)
        return record;
    for (index = 0; index < DFU_TERRAIN_PROFILE_MAX_TEXTURES; ++index) {
        if (!g_textures[index].valid) {
            memset(&g_textures[index], 0, sizeof(g_textures[index]));
            g_textures[index].id = texture;
            g_textures[index].target = DFU_GL_TEXTURE_2D_ARRAY;
            g_textures[index].max_level = -1;
            g_textures[index].valid = 1;
            return &g_textures[index];
        }
    }
    return NULL;
}

void dfu_perf_terrain_profile_bind_texture(unsigned target, unsigned texture)
{
    if (!dfu_perf_terrain_profile_requires_wrappers() ||
        target != DFU_GL_TEXTURE_2D_ARRAY)
        return;
    g_bound_array_texture = texture;
    if (texture != 0u)
        (void)find_or_create_texture(texture);
}

void dfu_perf_terrain_profile_delete_textures(int count,
                                              const unsigned *textures)
{
    int index;

    if (!dfu_perf_terrain_profile_requires_wrappers() || count <= 0 ||
        !textures)
        return;
    for (index = 0; index < count; ++index) {
        dfu_perf_terrain_texture *record = find_texture(textures[index]);

        if (textures[index] == g_bound_array_texture)
            g_bound_array_texture = 0u;
        if (record)
            memset(record, 0, sizeof(*record));
    }
}

void dfu_perf_terrain_profile_texture_storage(unsigned target, int level,
                                              int width, int height, int depth,
                                              unsigned internal_format,
                                              unsigned levels)
{
    dfu_perf_terrain_texture *record;

    if (!dfu_perf_terrain_profile_requires_wrappers() ||
        target != DFU_GL_TEXTURE_2D_ARRAY || g_bound_array_texture == 0u ||
        level < 0 || level >= 32 || width <= 0 || height <= 0 || depth <= 0)
        return;
    record = find_or_create_texture(g_bound_array_texture);
    if (!record)
        return;
    if (level == 0) {
        record->internal_format = internal_format;
        record->width = width;
        record->height = height;
        record->depth = depth;
        record->levels = levels;
        record->level_mask = 0u;
        record->base_level = 0;
        record->max_level = levels ? (int)levels - 1 : -1;
        record->base_valid = 1;
    }
    if (!record->base_valid || level == 0) {
        if (level != 0)
            return;
    } else if (record->width <= 0 || record->height <= 0 ||
               record->depth <= 0) {
        return;
    }
    if (levels != 0u)
        record->levels = levels;
    else {
        record->level_mask |= 1u << (unsigned)level;
        if (level > record->max_level)
            record->max_level = level;
    }
}

void dfu_perf_terrain_profile_generate_mipmap(unsigned target)
{
    dfu_perf_terrain_texture *record;

    if (!dfu_perf_terrain_profile_requires_wrappers() ||
        target != DFU_GL_TEXTURE_2D_ARRAY || g_bound_array_texture == 0u)
        return;
    record = find_texture(g_bound_array_texture);
    if (record && record->base_valid && record->width == DFU_TERRAIN_ARRAY_WIDTH &&
        record->height == DFU_TERRAIN_ARRAY_HEIGHT &&
        record->depth == DFU_TERRAIN_ARRAY_DEPTH)
        record->levels = DFU_TERRAIN_ARRAY_LEVELS;
}

static int is_qualified_texture(const dfu_perf_terrain_texture *record)
{
    if (!record || !record->valid || !record->base_valid ||
        record->target != DFU_GL_TEXTURE_2D_ARRAY ||
        record->internal_format != DFU_GL_SRGB8_ALPHA8 ||
        record->width != DFU_TERRAIN_ARRAY_WIDTH ||
        record->height != DFU_TERRAIN_ARRAY_HEIGHT ||
        record->depth != DFU_TERRAIN_ARRAY_DEPTH)
        return 0;
    return record->levels == DFU_TERRAIN_ARRAY_LEVELS ||
           record->level_mask == DFU_TERRAIN_ARRAY_LEVEL_MASK;
}

int dfu_perf_terrain_profile_should_override_anisotropy(unsigned target,
                                                        unsigned parameter)
{
    dfu_perf_terrain_texture *record;

    if (selected_profile() != DFU_PERF_TERRAIN_PROFILE_ARRAY_ANISO1 ||
        target != DFU_GL_TEXTURE_2D_ARRAY ||
        parameter != DFU_GL_TEXTURE_MAX_ANISOTROPY_EXT)
        return 0;
    record = find_texture(g_bound_array_texture);
    if (!is_qualified_texture(record))
        return 0;
    if (!record->aniso_match_recorded) {
        unsigned matches;

        record->aniso_match_recorded = 1;
        matches = __atomic_add_fetch(&g_aniso_matched_resource_count, 1u,
                                     __ATOMIC_RELAXED);
        if (matches == 1u &&
            __atomic_exchange_n(&g_aniso_match_receipt_emitted, 1,
                                __ATOMIC_RELAXED) == 0)
            (void)fprintf(stderr,
                          "PHASE50_TERRAIN_PROFILE_MATCH "
                          "name=TERRAIN_ARRAY_ANISO1 "
                          "target=GL_TEXTURE_2D_ARRAY "
                          "descriptor=64x64x56 levels=7 internal=35907 "
                          "matched_resource_count=%u\n",
                          matches);
    }
    return 1;
}

void dfu_perf_terrain_profile_note_anisotropy_override(float requested)
{
    unsigned calls;

    if (!dfu_perf_terrain_profile_requires_wrappers())
        return;
    calls = __atomic_add_fetch(&g_aniso_override_call_count, 1u,
                               __ATOMIC_RELAXED);
    if (calls == 1u &&
        __atomic_exchange_n(&g_aniso_override_receipt_emitted, 1,
                            __ATOMIC_RELAXED) == 0)
        (void)fprintf(stderr,
                      "PHASE50_TERRAIN_PROFILE_OVERRIDE "
                      "name=TERRAIN_ARRAY_ANISO1 requested=%g effective=1 "
                      "override_call_count=%u matched_resource_count=%u\n",
                      (double)requested, calls,
                      __atomic_add_fetch(&g_aniso_matched_resource_count, 0u,
                      __ATOMIC_RELAXED));
}

int dfu_perf_terrain_profile_should_override_mip(unsigned target,
                                                  unsigned parameter,
                                                  int *effective)
{
    dfu_perf_terrain_texture *record;

    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_TERRAIN_LAST_MIP) ||
        target != DFU_GL_TEXTURE_2D_ARRAY ||
        (parameter != DFU_GL_TEXTURE_BASE_LEVEL &&
         parameter != DFU_GL_TEXTURE_MAX_LEVEL))
        return 0;
    record = find_texture(g_bound_array_texture);
    if (!is_qualified_texture(record))
        return 0;
    if (!record->last_mip_match_recorded) {
        record->last_mip_match_recorded = 1;
        (void)__atomic_add_fetch(&g_last_mip_matched_resource_count, 1u,
                                 __ATOMIC_RELAXED);
    }
    if (effective)
        *effective = (int)DFU_TERRAIN_ARRAY_LEVELS - 1;
    return 1;
}

void dfu_perf_terrain_profile_note_mip_override(int requested, int effective)
{
    dfu_perf_terrain_texture *record;
    unsigned calls;

    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_TERRAIN_LAST_MIP))
        return;
    record = find_texture(g_bound_array_texture);
    if (!is_qualified_texture(record))
        return;
    record->base_level = effective;
    record->max_level = effective;
    calls = __atomic_add_fetch(&g_last_mip_override_call_count, 1u,
                                __ATOMIC_RELAXED);
    phase51_note_effect(
        "terrain_last_mip_override", "terrain texture array resource",
        requested, effective, calls,
        __atomic_add_fetch(&g_last_mip_matched_resource_count, 0u,
                           __ATOMIC_RELAXED),
        calls, record->target, record->internal_format, record->width,
        record->height, record->depth, record->levels, record->base_level,
        record->max_level, 0, 0, 0, 0u);
}

int dfu_perf_terrain_profile_should_force_last_mip(unsigned target)
{
    dfu_perf_terrain_texture *record;

    if (!phase51_profile_active(
            DFU_PERF_TERRAIN_PROFILE_TERRAIN_LAST_MIP) ||
        target != DFU_GL_TEXTURE_2D_ARRAY)
        return 0;
    record = find_texture(g_bound_array_texture);
    if (!is_qualified_texture(record) || record->last_mip_forced)
        return 0;
    record->last_mip_forced = 1;
    if (!record->last_mip_match_recorded) {
        record->last_mip_match_recorded = 1;
        (void)__atomic_add_fetch(&g_last_mip_matched_resource_count, 1u,
                                 __ATOMIC_RELAXED);
    }
    return 1;
}
