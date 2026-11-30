/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_perf_render_graph.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define GL_TEXTURE0 0x84c0u
#define GL_TEXTURE_2D 0x0de1u
#define GL_TEXTURE_3D 0x806fu
#define GL_TEXTURE_2D_ARRAY 0x8c1au
#define GL_FRAMEBUFFER 0x8d40u
#define GL_DRAW_FRAMEBUFFER 0x8ca9u
#define GL_READ_FRAMEBUFFER 0x8ca8u
#define GL_COLOR_ATTACHMENT0 0x8ce0u
#define GL_DEPTH_ATTACHMENT 0x8d00u
#define GL_STENCIL_ATTACHMENT 0x8d20u
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821au
#define GL_RENDERBUFFER 0x8d41u
#define GL_TEXTURE_BASE_LEVEL 0x813cu
#define GL_TEXTURE_MAX_LEVEL 0x813du
#define GL_BLEND 0x0be2u
#define GL_DEPTH_TEST 0x0b71u
#define GL_CULL_FACE 0x0b44u

#define DFU_GRAPH_MAX_FRAMEBUFFERS 512u
#define DFU_GRAPH_MAX_TEXTURES 4096u
#define DFU_GRAPH_MAX_RENDERBUFFERS 512u
#define DFU_GRAPH_MAX_TEXTURE_UNITS 16u
#define DFU_GRAPH_PROFILE_NAME_MAX 64u
#define DFU_GRAPH_PROFILE_SOURCE_MAX 32u
#define DFU_GRAPH_PROFILE_OWNER_MAX 128u
#define DFU_GRAPH_PROFILE_SETTING_MAX 96u
#define DFU_GRAPH_PROFILE_REQUESTED_MAX 32u
#define DFU_GRAPH_PROFILE_GUARD_MAX 96u
#define DFU_GRAPH_PROFILE_BUILD_ID_MAX 64u

#define DFU_GRAPH_ATLAS_PROFILE_NAME "TERRAIN_ATLAS_FALLBACK"
#define DFU_GRAPH_ATLAS_OWNER_ROUTE "TilemapTerrainMaterialProvider"
#define DFU_GRAPH_ATLAS_OWNER_SETTING "EnableTextureArrays"

typedef struct graph_attachment {
    uint32_t texture;
    uint32_t renderbuffer;
    uint32_t texture_target;
    int level;
    int layer;
} graph_attachment;

typedef struct graph_framebuffer {
    uint32_t id;
    graph_attachment color;
    graph_attachment depth;
    graph_attachment stencil;
} graph_framebuffer;

typedef struct graph_texture {
    uint32_t id;
    uint32_t target;
    uint32_t internal_format;
    int width;
    int height;
    int depth;
    unsigned levels;
    int base_level;
    int max_level;
} graph_texture;

typedef struct graph_renderbuffer {
    uint32_t id;
    uint32_t internal_format;
    unsigned samples;
    int width;
    int height;
} graph_renderbuffer;

enum graph_event_kind {
    GRAPH_EVENT_DRAW = 1,
    GRAPH_EVENT_BLIT = 2,
    GRAPH_EVENT_CLEAR = 3,
};

typedef struct graph_event {
    uint32_t kind;
    uint32_t framebuffer;
    uint32_t source_framebuffer;
    uint32_t program;
    uint32_t color_texture;
    uint32_t color_renderbuffer;
    uint32_t depth_texture;
    uint32_t depth_renderbuffer;
    uint32_t stencil_texture;
    uint32_t stencil_renderbuffer;
    uint32_t color_texture_target;
    uint32_t depth_texture_target;
    uint32_t stencil_texture_target;
    int color_level;
    int color_layer;
    int depth_level;
    int depth_layer;
    int stencil_level;
    int stencil_layer;
    uint32_t color_internal_format;
    uint32_t depth_internal_format;
    uint32_t stencil_internal_format;
    int color_width;
    int color_height;
    int depth_width;
    int depth_height;
    int stencil_width;
    int stencil_height;
    uint32_t source_color_texture;
    uint32_t source_color_renderbuffer;
    uint32_t source_depth_texture;
    uint32_t source_depth_renderbuffer;
    uint32_t source_stencil_texture;
    uint32_t source_stencil_renderbuffer;
    uint32_t source_color_texture_target;
    uint32_t source_depth_texture_target;
    uint32_t source_stencil_texture_target;
    int source_color_level;
    int source_color_layer;
    int source_depth_level;
    int source_depth_layer;
    int source_stencil_level;
    int source_stencil_layer;
    uint32_t source_color_internal_format;
    uint32_t source_depth_internal_format;
    uint32_t source_stencil_internal_format;
    int source_color_width;
    int source_color_height;
    int source_depth_width;
    int source_depth_height;
    int source_stencil_width;
    int source_stencil_height;
    int viewport[4];
    int rect[8];
    unsigned mode;
    int count;
    int instances;
    int indexed;
    uint64_t sequence;
    uint32_t sampled_textures[DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES];
    size_t sampled_texture_count;
    int blend_enabled;
    int depth_test_enabled;
    int depth_write_enabled;
    int cull_enabled;
    unsigned blend_src_rgb;
    unsigned blend_dst_rgb;
    unsigned blend_src_alpha;
    unsigned blend_dst_alpha;
    unsigned cull_face;
    unsigned front_face;
    unsigned clear_mask;
} graph_event;

static pthread_once_t g_init_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_output_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_enabled;
static int g_test_override = -1;
static int g_test_window_override = -1;
static FILE *g_output;
static char g_output_path[PATH_MAX];
static int g_output_failed;
static uint64_t g_frame_number;
static uint64_t g_last_serialized_frame; /* g_output_lock */
static uint64_t g_draws_seen;
static uint64_t g_blits_seen;
static uint64_t g_events_dropped;
static uint64_t g_sequence;
static size_t g_event_count;
static graph_event g_events[DFU_PERF_RENDER_GRAPH_MAX_EVENTS];
/* Serialization budget. Each admitted event is charged its conservative
 * worst-case size, so the sink has a hard rate and a hard session ceiling even
 * though a single frame may observe up to MAX_EVENTS draws. */
#define DFU_PERF_RENDER_GRAPH_EVENT_BYTES_RESERVE 4096u
#define DFU_PERF_RENDER_GRAPH_MAX_BYTES_PER_SECOND (12u * 1024u * 1024u)
#define DFU_PERF_RENDER_GRAPH_MAX_BYTES_TOTAL (128u * 1024u * 1024u)
#define DFU_PERF_RENDER_GRAPH_FLUSH_FRAMES 60u
static uint64_t g_bytes_reserved;      /* g_output_lock */
static uint64_t g_rate_window_ns;      /* g_output_lock */
static uint64_t g_rate_window_bytes;   /* g_output_lock */
static uint64_t g_budget_dropped;      /* g_output_lock */
static dfu_perf_render_graph_snapshot g_last_snapshot;
static int g_window_active;
static uint64_t g_window_id;
static uint64_t g_window_frame_number;
static uint64_t g_window_frame_count;
static uint64_t g_window_complete_frames;
static uint64_t g_window_overflow_events;
static uint64_t g_window_overflow_frames;
static uint64_t g_window_marker_polls;
static uint64_t g_window_start_count;
static uint64_t g_window_end_count;
static uint64_t g_window_first_frame;
static uint64_t g_window_last_frame;
static uint64_t g_window_first_complete_frame;
static uint64_t g_window_last_complete_frame;
static int g_window_first_complete_valid;
static int g_window_last_complete_valid;

typedef struct graph_terrain_atlas_receipt {
    int valid;
    int emitted;
    char source[DFU_GRAPH_PROFILE_SOURCE_MAX];
    uint64_t target_rva;
    unsigned field_offset;
    char guard[DFU_GRAPH_PROFILE_GUARD_MAX];
    char build_id[DFU_GRAPH_PROFILE_BUILD_ID_MAX];
    int requested;
    int effective;
    unsigned call_count;
} graph_terrain_atlas_receipt;

static graph_terrain_atlas_receipt g_terrain_atlas_selected_receipt;
static graph_terrain_atlas_receipt g_terrain_atlas_arm_receipt;
static graph_terrain_atlas_receipt g_terrain_atlas_setting_receipt;

typedef struct graph_phase51_selected_receipt {
    int valid;
    int emitted;
    char name[DFU_GRAPH_PROFILE_NAME_MAX];
    char source[DFU_GRAPH_PROFILE_SOURCE_MAX];
    char owner_route[DFU_GRAPH_PROFILE_OWNER_MAX];
    char owner_setting[DFU_GRAPH_PROFILE_SETTING_MAX];
    char requested[DFU_GRAPH_PROFILE_REQUESTED_MAX];
    char guard[DFU_GRAPH_PROFILE_GUARD_MAX];
    char build_id[DFU_GRAPH_PROFILE_BUILD_ID_MAX];
    int effective;
    uint64_t target_rva;
    unsigned field_offset;
} graph_phase51_selected_receipt;

typedef struct graph_phase51_arm_receipt {
    int valid;
    int emitted;
    char name[DFU_GRAPH_PROFILE_NAME_MAX];
    char status[16];
    char owner[DFU_GRAPH_PROFILE_OWNER_MAX];
    char guard[DFU_GRAPH_PROFILE_GUARD_MAX];
    char build_id[DFU_GRAPH_PROFILE_BUILD_ID_MAX];
    uint64_t target_rva;
    uint64_t secondary_target_rva;
    unsigned field_offset;
    int fail_closed;
} graph_phase51_arm_receipt;

typedef struct graph_phase51_effect_receipt {
    int valid;
    int emitted;
    char name[DFU_GRAPH_PROFILE_NAME_MAX];
    char effect[DFU_GRAPH_PROFILE_OWNER_MAX];
    char owner_setting[DFU_GRAPH_PROFILE_SETTING_MAX];
    int requested;
    int effective;
    unsigned call_count;
    unsigned match_count;
    unsigned override_count;
    unsigned resource_target;
    unsigned resource_internal_format;
    int resource_width;
    int resource_height;
    int resource_depth;
    unsigned resource_levels;
    int effective_base_level;
    int effective_max_level;
    int observed_width;
    int observed_height;
    int observed_active_tiles;
    uint64_t observed_terrain_triangles;
} graph_phase51_effect_receipt;

typedef struct graph_resolution_receipt {
    int valid;
    int emitted;
    int requested_settings_width;
    int requested_settings_height;
    int settings_width;
    int settings_height;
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
    int viewport[4];
    int viewport_valid;
} graph_resolution_receipt;

typedef struct graph_render_target_receipt {
    int valid;
    int emitted;
    char profile[DFU_GRAPH_PROFILE_NAME_MAX];
    char status[DFU_GRAPH_PROFILE_OWNER_MAX];
    char build_id[DFU_GRAPH_PROFILE_BUILD_ID_MAX];
    uint64_t frame;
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
    int managed_target_qualified;
    int physical_output_width;
    int physical_output_height;
    int viewport[4];
    int viewport_valid;
} graph_render_target_receipt;

static graph_phase51_selected_receipt g_phase51_selected_receipt;
static graph_phase51_arm_receipt g_phase51_arm_receipt;
static graph_phase51_effect_receipt g_phase51_effect_receipt;
static graph_resolution_receipt g_resolution_receipt;
static graph_render_target_receipt g_render_target_receipt;

static graph_framebuffer g_framebuffers[DFU_GRAPH_MAX_FRAMEBUFFERS];
static graph_texture g_textures[DFU_GRAPH_MAX_TEXTURES];
static graph_renderbuffer g_renderbuffers[DFU_GRAPH_MAX_RENDERBUFFERS];
static size_t g_framebuffer_count;
static size_t g_texture_count;
static size_t g_renderbuffer_count;
static uint32_t g_draw_framebuffer;
static uint32_t g_read_framebuffer;
static uint32_t g_bound_renderbuffer;
static uint32_t g_current_program;
static unsigned g_active_texture_unit;
static uint32_t g_texture_2d[DFU_GRAPH_MAX_TEXTURE_UNITS];
static uint32_t g_texture_3d[DFU_GRAPH_MAX_TEXTURE_UNITS];
static uint32_t g_texture_2d_array[DFU_GRAPH_MAX_TEXTURE_UNITS];
static int g_viewport[4];
static int g_viewport_valid;
static int g_blend_enabled;
static int g_depth_test_enabled;
static int g_depth_write_enabled;
static int g_cull_enabled;
static unsigned g_blend_src_rgb;
static unsigned g_blend_dst_rgb;
static unsigned g_blend_src_alpha;
static unsigned g_blend_dst_alpha;
static unsigned g_cull_face;
static unsigned g_front_face;

static void shutdown_output(void);
static void write_window_end_locked(const char *reason, int complete);
static void emit_pending_terrain_atlas_receipts_locked(void);
static void emit_pending_phase51_receipts_locked(void);

/* This callback is intentionally kept outside the graph output lock.  The
 * terrain-profile side owns the exact-build managed getter state; the graph
 * module only supplies the current bounded window/viewport boundary. */
extern void dfu_perf_terrain_profile_note_resolution_frame(void);

static void update_window_snapshot(void)
{
    g_last_snapshot.window_id = g_window_id;
    g_last_snapshot.window_frame_number = g_window_frame_number;
    g_last_snapshot.window_frame_count = g_window_frame_count;
    g_last_snapshot.window_complete_frames = g_window_complete_frames;
    g_last_snapshot.window_overflow_events = g_window_overflow_events;
    g_last_snapshot.window_overflow_frames = g_window_overflow_frames;
    g_last_snapshot.window_marker_polls = g_window_marker_polls;
    g_last_snapshot.window_start_count = g_window_start_count;
    g_last_snapshot.window_end_count = g_window_end_count;
    g_last_snapshot.window_active = g_window_active;
}

static uint64_t graph_now_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

static int truthy(const char *value)
{
    return value && (strcmp(value, "1") == 0 || strcmp(value, "true") == 0 ||
                     strcmp(value, "yes") == 0 || strcmp(value, "on") == 0);
}

static int readable_marker(const char *path)
{
    return path && access(path, R_OK) == 0;
}

static int marker_path(char *out, size_t capacity)
{
    const char *runtime = getenv("DFU_RUNTIME_DIR");
    int written;

    if (!out || capacity == 0 || !runtime || runtime[0] != '/') {
        if (out && capacity)
            out[0] = '\0';
        return 0;
    }
    written = snprintf(out, capacity, "%s/config/phase50-render-graph.enabled",
                       runtime);
    if (written <= 0 || written >= (int)capacity) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}

static int window_marker_path(char *out, size_t capacity)
{
    const char *runtime = getenv("DFU_RUNTIME_DIR");
    int written;

    if (!out || capacity == 0 || !runtime || runtime[0] != '/') {
        if (out && capacity)
            out[0] = '\0';
        return 0;
    }
    written = snprintf(out, capacity, "%s/config/%s", runtime,
                       DFU_PERF_RENDER_GRAPH_WINDOW_MARKER);
    if (written <= 0 || written >= (int)capacity) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}

static int runtime_window_marker_present(void)
{
    char marker[PATH_MAX];

    if (g_test_window_override >= 0)
        return g_test_window_override;
    return window_marker_path(marker, sizeof(marker)) &&
           readable_marker(marker);
}

static int ensure_parent_directory(const char *path)
{
    char parent[PATH_MAX];
    char *separator;

    if (!path || snprintf(parent, sizeof(parent), "%s", path) >=
                    (int)sizeof(parent))
        return 0;
    separator = strrchr(parent, '/');
    if (!separator || separator == parent)
        return 1;
    *separator = '\0';
    return mkdir(parent, 0700) == 0 || errno == EEXIST;
}

static void output_failure(const char *operation)
{
    if (g_output_failed)
        return;
    g_output_failed = 1;
    (void)fprintf(stderr,
                  "PERF_RENDER_GRAPH_OUTPUT_FAILURE path=%s operation=%s errno=%d\n",
                  g_output_path[0] ? g_output_path : "UNSET",
                  operation ? operation : "unknown", errno);
}

static void copy_receipt_string(char *destination, size_t capacity,
                                const char *source)
{
    if (!destination || capacity == 0u)
        return;
    if (!source) {
        destination[0] = '\0';
        return;
    }
    (void)snprintf(destination, capacity, "%s", source);
}

static void emit_json_string(FILE *output, const char *value)
{
    const unsigned char *cursor = (const unsigned char *)(value ? value : "");

    if (!output)
        return;
    fputc('"', output);
    for (; *cursor; ++cursor) {
        switch (*cursor) {
        case '"':
            fputs("\\\"", output);
            break;
        case '\\':
            fputs("\\\\", output);
            break;
        case '\b':
            fputs("\\b", output);
            break;
        case '\f':
            fputs("\\f", output);
            break;
        case '\n':
            fputs("\\n", output);
            break;
        case '\r':
            fputs("\\r", output);
            break;
        case '\t':
            fputs("\\t", output);
            break;
        default:
            if (*cursor < 0x20u)
                (void)fprintf(output, "\\u%04x", *cursor);
            else
                fputc(*cursor, output);
            break;
        }
    }
    fputc('"', output);
}

static void emit_terrain_atlas_receipt_locked(
    graph_terrain_atlas_receipt *receipt, const char *event)
{
    if (!g_output || !receipt || !receipt->valid || receipt->emitted || !event)
        return;

    if (strcmp(event, "terrain_profile_selected") == 0) {
        (void)fprintf(g_output,
                      "{\"schema\":\"dfu_phase50_render_graph_v1\","
                      "\"event\":\"%s\",\"name\":\"%s\","
                      "\"source\":",
                      event, DFU_GRAPH_ATLAS_PROFILE_NAME);
        emit_json_string(g_output, receipt->source);
        (void)fprintf(g_output,
                      ",\"owner_route\":\"%s\","
                      "\"owner_setting\":\"%s\","
                      "\"requested\":\"runtime-value\","
                      "\"effective\":0,\"target_rva\":\"0x%llx\","
                      "\"field_offset\":%u,\"monotonic_ns\":%" PRIu64
                      "}\n",
                      DFU_GRAPH_ATLAS_OWNER_ROUTE,
                      DFU_GRAPH_ATLAS_OWNER_SETTING,
                      (unsigned long long)receipt->target_rva,
                      receipt->field_offset, graph_now_ns());
    } else if (strcmp(event, "terrain_profile_arm") == 0) {
        (void)fprintf(g_output,
                      "{\"schema\":\"dfu_phase50_render_graph_v1\","
                      "\"event\":\"%s\",\"name\":\"%s\","
                      "\"status\":\"PASS\","
                      "\"owner\":\"SettingsManager.get_EnableTextureArrays\","
                      "\"target_rva\":\"0x%llx\",\"field_offset\":%u,"
                      "\"guard\":",
                      event, DFU_GRAPH_ATLAS_PROFILE_NAME,
                      (unsigned long long)receipt->target_rva,
                      receipt->field_offset);
        emit_json_string(g_output, receipt->guard);
        (void)fprintf(g_output, ",\"build_id\":");
        emit_json_string(g_output, receipt->build_id);
        (void)fprintf(g_output,
                      ",\"persistent_settings\":\"unchanged\","
                      "\"monotonic_ns\":%" PRIu64 "}\n", graph_now_ns());
    } else if (strcmp(event, "terrain_profile_setting") == 0) {
        (void)fprintf(g_output,
                      "{\"schema\":\"dfu_phase50_render_graph_v1\","
                      "\"event\":\"%s\",\"name\":\"%s\","
                      "\"setting\":\"%s\",\"requested\":%d,"
                      "\"effective\":%d,\"call_count\":%u,"
                      "\"monotonic_ns\":%" PRIu64 "}\n",
                      event, DFU_GRAPH_ATLAS_PROFILE_NAME,
                      DFU_GRAPH_ATLAS_OWNER_SETTING, receipt->requested != 0,
                      receipt->effective, receipt->call_count, graph_now_ns());
    } else {
        return;
    }
    receipt->emitted = 1;
    if (fflush(g_output) != 0)
        output_failure("terrain_profile_receipt");
}

static void emit_pending_terrain_atlas_receipts_locked(void)
{
    emit_terrain_atlas_receipt_locked(&g_terrain_atlas_selected_receipt,
                                      "terrain_profile_selected");
    emit_terrain_atlas_receipt_locked(&g_terrain_atlas_arm_receipt,
                                      "terrain_profile_arm");
    emit_terrain_atlas_receipt_locked(&g_terrain_atlas_setting_receipt,
                                      "terrain_profile_setting");
}

static void emit_phase51_selected_receipt_locked(void)
{
    graph_phase51_selected_receipt *receipt = &g_phase51_selected_receipt;

    if (!g_output || !receipt->valid || receipt->emitted)
        return;
    (void)fprintf(g_output,
                  "{\"schema\":\"dfu_phase50_render_graph_v1\","
                  "\"event\":\"terrain_profile_selected\","
                  "\"phase\":51,\"name\":");
    emit_json_string(g_output, receipt->name);
    (void)fprintf(g_output, ",\"source\":");
    emit_json_string(g_output, receipt->source);
    (void)fprintf(g_output, ",\"owner_route\":");
    emit_json_string(g_output, receipt->owner_route);
    (void)fprintf(g_output, ",\"owner_setting\":");
    emit_json_string(g_output, receipt->owner_setting);
    (void)fprintf(g_output, ",\"requested\":");
    emit_json_string(g_output, receipt->requested);
    (void)fprintf(g_output,
                  ",\"effective\":%d,\"target_rva\":\"0x%llx\","
                  "\"field_offset\":%u,\"guard\":",
                  receipt->effective,
                  (unsigned long long)receipt->target_rva,
                  receipt->field_offset);
    emit_json_string(g_output, receipt->guard);
    (void)fprintf(g_output, ",\"build_id\":");
    emit_json_string(g_output, receipt->build_id);
    (void)fprintf(g_output,
                  ",\"status\":\"PASS\",\"fail_closed\":false,"
                  "\"persistent_settings\":\"unchanged\","
                  "\"monotonic_ns\":%" PRIu64 "}\n", graph_now_ns());
    receipt->emitted = 1;
    if (fflush(g_output) != 0)
        output_failure("phase51_profile_selected");
}

static void emit_phase51_arm_receipt_locked(void)
{
    graph_phase51_arm_receipt *receipt = &g_phase51_arm_receipt;

    if (!g_output || !receipt->valid || receipt->emitted)
        return;
    (void)fprintf(g_output,
                  "{\"schema\":\"dfu_phase50_render_graph_v1\","
                  "\"event\":\"terrain_profile_arm\",\"phase\":51,"
                  "\"name\":");
    emit_json_string(g_output, receipt->name);
    (void)fprintf(g_output, ",\"status\":");
    emit_json_string(g_output, receipt->status);
    (void)fprintf(g_output, ",\"owner\":");
    emit_json_string(g_output, receipt->owner);
    (void)fprintf(g_output,
                  ",\"target_rva\":\"0x%llx\","
                  "\"secondary_target_rva\":\"0x%llx\","
                  "\"field_offset\":%u,\"guard\":",
                  (unsigned long long)receipt->target_rva,
                  (unsigned long long)receipt->secondary_target_rva,
                  receipt->field_offset);
    emit_json_string(g_output, receipt->guard);
    (void)fprintf(g_output, ",\"build_id\":");
    emit_json_string(g_output, receipt->build_id);
    (void)fprintf(g_output,
                  ",\"fail_closed\":%s,"
                  "\"persistent_settings\":\"unchanged\","
                  "\"monotonic_ns\":%" PRIu64 "}\n",
                  receipt->fail_closed ? "true" : "false", graph_now_ns());
    receipt->emitted = 1;
    if (fflush(g_output) != 0)
        output_failure("phase51_profile_arm");
}

static void emit_phase51_effect_receipt_locked(void)
{
    graph_phase51_effect_receipt *receipt = &g_phase51_effect_receipt;

    if (!g_output || !receipt->valid || receipt->emitted)
        return;
    (void)fprintf(g_output,
                  "{\"schema\":\"dfu_phase50_render_graph_v1\","
                  "\"event\":\"terrain_profile_effect\",\"phase\":51,"
                  "\"name\":");
    emit_json_string(g_output, receipt->name);
    (void)fprintf(g_output, ",\"status\":\"PASS\",\"effect\":");
    emit_json_string(g_output, receipt->effect);
    (void)fprintf(g_output, ",\"owner_setting\":");
    emit_json_string(g_output, receipt->owner_setting);
    (void)fprintf(g_output,
                  ",\"requested\":%d,\"effective\":%d,"
                  "\"call_count\":%u,\"match_count\":%u,"
                  "\"override_count\":%u,\"resource\":{"
                  "\"target\":%u,\"internal_format\":%u,"
                  "\"width\":%d,\"height\":%d,\"depth\":%d,"
                  "\"levels\":%u,\"base_level\":%d,"
                  "\"max_level\":%d},\"observed\":{"
                  "\"width\":%d,\"height\":%d,"
                  "\"active_tiles\":%d,\"terrain_triangles\":%" PRIu64
                  "},\"fail_closed\":false,"
                  "\"persistent_settings\":\"unchanged\","
                  "\"monotonic_ns\":%" PRIu64 "}\n",
                  receipt->requested, receipt->effective,
                  receipt->call_count, receipt->match_count,
                  receipt->override_count, receipt->resource_target,
                  receipt->resource_internal_format, receipt->resource_width,
                  receipt->resource_height, receipt->resource_depth,
                  receipt->resource_levels, receipt->effective_base_level,
                  receipt->effective_max_level, receipt->observed_width,
                  receipt->observed_height, receipt->observed_active_tiles,
                  receipt->observed_terrain_triangles, graph_now_ns());
    receipt->emitted = 1;
    if (fflush(g_output) != 0)
        output_failure("phase51_profile_effect");
}

static void emit_optional_dimension(FILE *output, int value)
{
    if (value >= 0)
        (void)fprintf(output, "%d", value);
    else
        fputs("null", output);
}

static void emit_resolution_snapshot_receipt_locked(void)
{
    graph_resolution_receipt *receipt = &g_resolution_receipt;

    if (!g_output || !receipt->valid || receipt->emitted)
        return;
    (void)fprintf(
        g_output,
        "{\"schema\":\"dfu_phase50_render_graph_v1\","
        "\"event\":\"resolution_snapshot\",\"phase\":51,"
        "\"name\":\"GLOBAL_RENDER_320X240\",\"status\":\"PASS\","
        "\"REQUESTED_OWNER_SETTINGS\":{\"width\":%d,\"height\":%d},"
        "\"Settings.ResolutionWidth\":",
        receipt->requested_settings_width,
        receipt->requested_settings_height);
    emit_optional_dimension(g_output, receipt->settings_width);
    fputs(",\"Settings.ResolutionHeight\":", g_output);
    emit_optional_dimension(g_output, receipt->settings_height);
    fputs(",\"Screen.width\":", g_output);
    emit_optional_dimension(g_output, receipt->screen_width);
    fputs(",\"Screen.height\":", g_output);
    emit_optional_dimension(g_output, receipt->screen_height);
    fputs(",\"Screen.currentResolution.width\":", g_output);
    emit_optional_dimension(g_output, receipt->current_resolution_width);
    fputs(",\"Screen.currentResolution.height\":", g_output);
    emit_optional_dimension(g_output, receipt->current_resolution_height);
    fputs(",\"AScreen.width\":", g_output);
    emit_optional_dimension(g_output, receipt->ascreen_width);
    fputs(",\"AScreen.height\":", g_output);
    emit_optional_dimension(g_output, receipt->ascreen_height);
    fputs(",\"active_gameplay_camera\":{\"pixelWidth\":", g_output);
    emit_optional_dimension(g_output, receipt->camera_pixel_width);
    fputs(",\"pixelHeight\":", g_output);
    emit_optional_dimension(g_output, receipt->camera_pixel_height);
    fputs("}", g_output);
    if (!receipt->target_texture_present) {
        fputs(",\"camera.targetTexture\":null", g_output);
    } else {
        fputs(",\"camera.targetTexture\":{\"width\":", g_output);
        emit_optional_dimension(g_output, receipt->target_texture_width);
        fputs(",\"height\":", g_output);
        emit_optional_dimension(g_output, receipt->target_texture_height);
        fputs("}", g_output);
    }
    fputs(",\"EFFECTIVE_UNITY_RENDER_SIZE\":{\"width\":", g_output);
    if (receipt->viewport_valid)
        (void)fprintf(g_output, "%d", receipt->viewport[2]);
    else
        fputs("null", g_output);
    fputs(",\"height\":", g_output);
    if (receipt->viewport_valid)
        (void)fprintf(g_output, "%d", receipt->viewport[3]);
    else
        fputs("null", g_output);
    fputs(",\"source\":\"observed_glViewport\"},"
          "\"PHYSICAL_OUTPUT_SIZE\":{\"width\":null,\"height\":null,"
          "\"source\":\"native SDL/EGL observatory frames.jsonl\"},"
          "\"observed_glViewport\":",
          g_output);
    if (receipt->viewport_valid) {
        (void)fprintf(g_output, "[%d,%d,%d,%d]", receipt->viewport[0],
                      receipt->viewport[1], receipt->viewport[2],
                      receipt->viewport[3]);
    } else {
        fputs("null", g_output);
    }
    fputs(",\"major_render_graph_dimensions\":"
          "\"see bounded draw attachment/sample records\","
          "\"ascreen_provenance\":"
          "\"owner AScreen mobile alias to Screen.currentResolution\","
          "\"persistent_settings\":\"unchanged\","
          "\"monotonic_ns\":",
          g_output);
    (void)fprintf(g_output, "%" PRIu64 "}\n", graph_now_ns());
    receipt->emitted = 1;
    if (fflush(g_output) != 0)
        output_failure("resolution_snapshot");
}

static void emit_optional_boolean(FILE *output, int value)
{
    if (value < 0)
        fputs("null", output);
    else
        fputs(value ? "true" : "false", output);
}

static void emit_render_target_receipt_locked(void)
{
    graph_render_target_receipt *receipt = &g_render_target_receipt;

    if (!g_output || !receipt->valid || receipt->emitted)
        return;
    (void)fprintf(g_output,
                  "{\"schema\":\"dfu_phase50_render_graph_v1\","
                  "\"event\":\"render_target_diagnostic\","
                  "\"phase\":52,\"profile\":");
    emit_json_string(g_output, receipt->profile);
    (void)fprintf(g_output, ",\"status\":");
    emit_json_string(g_output, receipt->status);
    (void)fprintf(g_output, ",\"build_id\":");
    emit_json_string(g_output, receipt->build_id);
    (void)fprintf(
        g_output,
        ",\"frame\":%" PRIu64
        ",\"REQUESTED_INTERNAL_WORLD_RENDER_SIZE\":{\"width\":320,"
        "\"height\":240},\"managed\":{"
        "\"Settings.RetroRenderingMode_after_restore\":",
        receipt->frame);
    emit_optional_dimension(g_output, receipt->settings_retro_mode);
    fputs(",\"transient_RetroRenderingMode_during_render\":", g_output);
    emit_optional_dimension(g_output, receipt->forced_retro_mode);
    fputs(",\"Screen.width\":", g_output);
    emit_optional_dimension(g_output, receipt->screen_width);
    fputs(",\"Screen.height\":", g_output);
    emit_optional_dimension(g_output, receipt->screen_height);
    fputs(",\"Screen.currentResolution\":{\"width\":", g_output);
    emit_optional_dimension(g_output, receipt->current_resolution_width);
    fputs(",\"height\":", g_output);
    emit_optional_dimension(g_output, receipt->current_resolution_height);
    fputs("},\"AScreen\":{\"width\":", g_output);
    emit_optional_dimension(g_output, receipt->ascreen_width);
    fputs(",\"height\":", g_output);
    emit_optional_dimension(g_output, receipt->ascreen_height);
    fputs("},\"gameplay_camera\":{\"pixelWidth\":", g_output);
    emit_optional_dimension(g_output, receipt->camera_pixel_width);
    fputs(",\"pixelHeight\":", g_output);
    emit_optional_dimension(g_output, receipt->camera_pixel_height);
    fputs(",\"targetTexture\":{\"non_null\":", g_output);
    emit_optional_boolean(g_output, receipt->target_texture_present);
    fputs(",\"identity_match\":", g_output);
    emit_optional_boolean(g_output, receipt->target_identity_match);
    fputs(",\"width\":", g_output);
    emit_optional_dimension(g_output, receipt->target_texture_width);
    fputs(",\"height\":", g_output);
    emit_optional_dimension(g_output, receipt->target_texture_height);
    fputs("}},\"managed_target_qualified\":", g_output);
    emit_optional_boolean(g_output, receipt->managed_target_qualified);
    fputs("},\"native_qualification\":{"
          "\"primary_gameplay_world_pass\":{"
          "\"required_viewport\":[0,0,320,240],"
          "\"required_render_target\":{\"width\":320,\"height\":240},"
          "\"observed_from\":\"draw/clear attachment and viewport records\"},"
          "\"final_composite\":{\"required_source\":{\"width\":320,"
          "\"height\":240},\"required_destination\":{\"width\":640,"
          "\"height\":480},\"observed_from\":\"draw sample and final viewport\"},"
          "\"qualification\":\"managed target is insufficient without both graph observations\"},"
          "\"native_latest_glViewport\":",
          g_output);
    if (receipt->viewport_valid) {
        (void)fprintf(g_output, "[%d,%d,%d,%d]", receipt->viewport[0],
                      receipt->viewport[1], receipt->viewport[2],
                      receipt->viewport[3]);
    } else {
        fputs("null", g_output);
    }
    fputs(",\"physical_output\":{\"SDL.drawable\":{\"width\":", g_output);
    emit_optional_dimension(g_output, receipt->physical_output_width);
    fputs(",\"height\":", g_output);
    emit_optional_dimension(g_output, receipt->physical_output_height);
    fputs("},\"EGL.surface\":\"graphics-frame-geometry receipt\","
          "\"DRM\":\"external physical qualification required\"},"
          "\"persistent_settings\":\"unchanged\","
          "\"monotonic_ns\":",
          g_output);
    (void)fprintf(g_output, "%" PRIu64 "}\n", graph_now_ns());
    receipt->emitted = 1;
    if (fflush(g_output) != 0)
        output_failure("render_target_diagnostic");
}

static void emit_pending_phase51_receipts_locked(void)
{
    emit_phase51_selected_receipt_locked();
    emit_phase51_arm_receipt_locked();
    emit_phase51_effect_receipt_locked();
    emit_resolution_snapshot_receipt_locked();
    emit_render_target_receipt_locked();
}

static void init_output(void)
{
    const char *path;
    const char *capture_path;
    char marker[PATH_MAX];
    int marker_exists = 0;

    pthread_mutex_lock(&g_output_lock);
    (void)marker_path(marker, sizeof(marker));
    marker_exists = readable_marker(marker);
    g_enabled = truthy(getenv("DFU_PHASE50_RENDER_GRAPH")) || marker_exists;
    if (!g_enabled)
        goto unlock;

    path = getenv("DFU_PHASE50_RENDER_GRAPH_FILE");
    capture_path = getenv("DFU_PERF_CAPTURE_FILE");
    if (!path || !*path) {
        if (capture_path && *capture_path) {
            if (snprintf(g_output_path, sizeof(g_output_path),
                         "%s.render_graph.jsonl", capture_path) >=
                (int)sizeof(g_output_path)) {
                g_output_path[0] = '\0';
            }
        } else {
            (void)snprintf(g_output_path, sizeof(g_output_path),
                           "/tmp/dfu-phase50/render_graph.jsonl");
        }
    } else {
        (void)snprintf(g_output_path, sizeof(g_output_path), "%s", path);
    }

    if (!g_output_path[0] || !ensure_parent_directory(g_output_path)) {
        errno = ENOENT;
        output_failure("mkdir");
        goto unlock;
    }
    int fd = open(g_output_path,
                  O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                  0600);
    if (fd >= 0) {
        g_output = fdopen(fd, "w");
        if (!g_output) {
            int saved_errno = errno;
            close(fd);
            errno = saved_errno;
        }
    }
    if (!g_output) {
        output_failure("open");
        goto unlock;
    }
    (void)setvbuf(g_output, NULL, _IOFBF, 256u * 1024u);
    (void)fprintf(g_output,
                  "{\"schema\":\"dfu_phase50_render_graph_v1\","
                  "\"event\":\"session_start\",\"schema_version\":%u,"
                  "\"monotonic_ns\":%" PRIu64 ",\"marker_exists\":%s,"
                  "\"window_marker_exists\":\"deferred\","
                  "\"window_polling\":\"guest_frame_boundary\"}\n",
                  DFU_PERF_RENDER_GRAPH_SCHEMA_VERSION, graph_now_ns(),
                  marker_exists ? "true" : "false");
    (void)fflush(g_output);
    emit_pending_terrain_atlas_receipts_locked();
    emit_pending_phase51_receipts_locked();
    if (atexit(shutdown_output) != 0) {
        output_failure("exit_handler");
        if (fclose(g_output) != 0) output_failure("close");
        g_output = NULL;
    }

unlock:
    pthread_mutex_unlock(&g_output_lock);
}

void dfu_perf_render_graph_note_terrain_atlas_selected(
    const char *source, uint64_t target_rva, unsigned field_offset)
{
    pthread_mutex_lock(&g_output_lock);
    if (!g_terrain_atlas_selected_receipt.valid) {
        g_terrain_atlas_selected_receipt.valid = 1;
        copy_receipt_string(g_terrain_atlas_selected_receipt.source,
                            sizeof(g_terrain_atlas_selected_receipt.source),
                            source);
        g_terrain_atlas_selected_receipt.target_rva = target_rva;
        g_terrain_atlas_selected_receipt.field_offset = field_offset;
    }
    emit_terrain_atlas_receipt_locked(&g_terrain_atlas_selected_receipt,
                                      "terrain_profile_selected");
    pthread_mutex_unlock(&g_output_lock);
}

void dfu_perf_render_graph_note_terrain_atlas_arm(
    uint64_t target_rva, unsigned field_offset, const char *guard,
    const char *build_id)
{
    pthread_mutex_lock(&g_output_lock);
    if (!g_terrain_atlas_arm_receipt.valid) {
        g_terrain_atlas_arm_receipt.valid = 1;
        g_terrain_atlas_arm_receipt.target_rva = target_rva;
        g_terrain_atlas_arm_receipt.field_offset = field_offset;
        copy_receipt_string(g_terrain_atlas_arm_receipt.guard,
                            sizeof(g_terrain_atlas_arm_receipt.guard), guard);
        copy_receipt_string(g_terrain_atlas_arm_receipt.build_id,
                            sizeof(g_terrain_atlas_arm_receipt.build_id),
                            build_id);
    }
    emit_terrain_atlas_receipt_locked(&g_terrain_atlas_arm_receipt,
                                      "terrain_profile_arm");
    pthread_mutex_unlock(&g_output_lock);
}

void dfu_perf_render_graph_note_terrain_atlas_setting(
    int requested, int effective, unsigned call_count)
{
    pthread_mutex_lock(&g_output_lock);
    if (!g_terrain_atlas_setting_receipt.valid) {
        g_terrain_atlas_setting_receipt.valid = 1;
        g_terrain_atlas_setting_receipt.requested = requested != 0;
        g_terrain_atlas_setting_receipt.effective = effective;
        g_terrain_atlas_setting_receipt.call_count = call_count;
    }
    emit_terrain_atlas_receipt_locked(&g_terrain_atlas_setting_receipt,
                                      "terrain_profile_setting");
    pthread_mutex_unlock(&g_output_lock);
}

void dfu_perf_render_graph_note_phase51_selected(
    const char *name, const char *source, const char *owner_route,
    const char *owner_setting, const char *requested, int effective,
    uint64_t target_rva, unsigned field_offset, const char *guard,
    const char *build_id)
{
    graph_phase51_selected_receipt *receipt = &g_phase51_selected_receipt;

    pthread_mutex_lock(&g_output_lock);
    if (!receipt->valid) {
        receipt->valid = 1;
        copy_receipt_string(receipt->name, sizeof(receipt->name), name);
        copy_receipt_string(receipt->source, sizeof(receipt->source), source);
        copy_receipt_string(receipt->owner_route,
                            sizeof(receipt->owner_route), owner_route);
        copy_receipt_string(receipt->owner_setting,
                            sizeof(receipt->owner_setting), owner_setting);
        copy_receipt_string(receipt->requested,
                            sizeof(receipt->requested), requested);
        copy_receipt_string(receipt->guard, sizeof(receipt->guard), guard);
        copy_receipt_string(receipt->build_id, sizeof(receipt->build_id),
                            build_id);
        receipt->effective = effective;
        receipt->target_rva = target_rva;
        receipt->field_offset = field_offset;
    }
    emit_phase51_selected_receipt_locked();
    pthread_mutex_unlock(&g_output_lock);
}

void dfu_perf_render_graph_note_phase51_arm(
    const char *name, const char *status, const char *owner,
    uint64_t target_rva, uint64_t secondary_target_rva,
    unsigned field_offset, const char *guard, const char *build_id,
    int fail_closed)
{
    graph_phase51_arm_receipt *receipt = &g_phase51_arm_receipt;

    pthread_mutex_lock(&g_output_lock);
    if (!receipt->valid) {
        receipt->valid = 1;
        copy_receipt_string(receipt->name, sizeof(receipt->name), name);
        copy_receipt_string(receipt->status, sizeof(receipt->status), status);
        copy_receipt_string(receipt->owner, sizeof(receipt->owner), owner);
        copy_receipt_string(receipt->guard, sizeof(receipt->guard), guard);
        copy_receipt_string(receipt->build_id, sizeof(receipt->build_id),
                            build_id);
        receipt->target_rva = target_rva;
        receipt->secondary_target_rva = secondary_target_rva;
        receipt->field_offset = field_offset;
        receipt->fail_closed = fail_closed != 0;
    }
    emit_phase51_arm_receipt_locked();
    pthread_mutex_unlock(&g_output_lock);
}

void dfu_perf_render_graph_note_phase51_effect(
    const char *name, const char *effect, const char *owner_setting,
    int requested, int effective, unsigned call_count, unsigned match_count,
    unsigned override_count, unsigned resource_target,
    unsigned resource_internal_format, int resource_width, int resource_height,
    int resource_depth, unsigned resource_levels, int effective_base_level,
    int effective_max_level, int observed_width, int observed_height,
    int observed_active_tiles, uint64_t observed_terrain_triangles)
{
    graph_phase51_effect_receipt *receipt = &g_phase51_effect_receipt;

    pthread_mutex_lock(&g_output_lock);
    if (!receipt->valid) {
        receipt->valid = 1;
        copy_receipt_string(receipt->name, sizeof(receipt->name), name);
        copy_receipt_string(receipt->effect, sizeof(receipt->effect), effect);
        copy_receipt_string(receipt->owner_setting,
                            sizeof(receipt->owner_setting), owner_setting);
        receipt->requested = requested;
        receipt->effective = effective;
        receipt->call_count = call_count;
        receipt->match_count = match_count;
        receipt->override_count = override_count;
        receipt->resource_target = resource_target;
        receipt->resource_internal_format = resource_internal_format;
        receipt->resource_width = resource_width;
        receipt->resource_height = resource_height;
        receipt->resource_depth = resource_depth;
        receipt->resource_levels = resource_levels;
        receipt->effective_base_level = effective_base_level;
        receipt->effective_max_level = effective_max_level;
        receipt->observed_width = observed_width;
        receipt->observed_height = observed_height;
        receipt->observed_active_tiles = observed_active_tiles;
        receipt->observed_terrain_triangles = observed_terrain_triangles;
    }
    emit_phase51_effect_receipt_locked();
    pthread_mutex_unlock(&g_output_lock);
}

void dfu_perf_render_graph_note_resolution_snapshot(
    int requested_settings_width, int requested_settings_height,
    int settings_width, int settings_height, int screen_width, int screen_height,
    int current_resolution_width, int current_resolution_height,
    int ascreen_width, int ascreen_height, int camera_pixel_width,
    int camera_pixel_height, int target_texture_present,
    int target_texture_width, int target_texture_height)
{
    graph_resolution_receipt *receipt = &g_resolution_receipt;

    pthread_mutex_lock(&g_output_lock);
    if (!receipt->valid) {
        receipt->valid = 1;
        receipt->requested_settings_width = requested_settings_width;
        receipt->requested_settings_height = requested_settings_height;
        receipt->settings_width = settings_width;
        receipt->settings_height = settings_height;
        receipt->screen_width = screen_width;
        receipt->screen_height = screen_height;
        receipt->current_resolution_width = current_resolution_width;
        receipt->current_resolution_height = current_resolution_height;
        receipt->ascreen_width = ascreen_width;
        receipt->ascreen_height = ascreen_height;
        receipt->camera_pixel_width = camera_pixel_width;
        receipt->camera_pixel_height = camera_pixel_height;
        receipt->target_texture_present = target_texture_present != 0;
        receipt->target_texture_width = target_texture_width;
        receipt->target_texture_height = target_texture_height;
        receipt->viewport_valid = g_viewport_valid;
        if (g_viewport_valid)
            memcpy(receipt->viewport, g_viewport, sizeof(receipt->viewport));
    }
    emit_resolution_snapshot_receipt_locked();
    pthread_mutex_unlock(&g_output_lock);
}

void dfu_perf_render_graph_note_render_target_diagnostic(
    const char *profile, const char *status, const char *build_id,
    uint64_t frame, int settings_retro_mode, int forced_retro_mode,
    int screen_width, int screen_height, int current_resolution_width,
    int current_resolution_height, int ascreen_width, int ascreen_height,
    int camera_pixel_width, int camera_pixel_height, int target_texture_present,
    int target_texture_width, int target_texture_height,
    int target_identity_match, int managed_target_qualified,
    int physical_output_width, int physical_output_height)
{
    graph_render_target_receipt *receipt = &g_render_target_receipt;

    pthread_mutex_lock(&g_output_lock);
    if (!receipt->valid) {
        receipt->valid = 1;
        copy_receipt_string(receipt->profile, sizeof(receipt->profile),
                            profile);
        copy_receipt_string(receipt->status, sizeof(receipt->status), status);
        copy_receipt_string(receipt->build_id, sizeof(receipt->build_id),
                            build_id);
        receipt->frame = frame;
        receipt->settings_retro_mode = settings_retro_mode;
        receipt->forced_retro_mode = forced_retro_mode;
        receipt->screen_width = screen_width;
        receipt->screen_height = screen_height;
        receipt->current_resolution_width = current_resolution_width;
        receipt->current_resolution_height = current_resolution_height;
        receipt->ascreen_width = ascreen_width;
        receipt->ascreen_height = ascreen_height;
        receipt->camera_pixel_width = camera_pixel_width;
        receipt->camera_pixel_height = camera_pixel_height;
        receipt->target_texture_present = target_texture_present;
        receipt->target_texture_width = target_texture_width;
        receipt->target_texture_height = target_texture_height;
        receipt->target_identity_match = target_identity_match;
        receipt->managed_target_qualified = managed_target_qualified;
        receipt->physical_output_width = physical_output_width;
        receipt->physical_output_height = physical_output_height;
        receipt->viewport_valid = g_viewport_valid;
        if (g_viewport_valid)
            memcpy(receipt->viewport, g_viewport, sizeof(receipt->viewport));
    }
    emit_render_target_receipt_locked();
    pthread_mutex_unlock(&g_output_lock);
}

static void shutdown_output(void)
{
    pthread_mutex_lock(&g_output_lock);
    if (g_window_active) {
        if (g_output)
            write_window_end_locked("session_shutdown", 0);
        g_window_active = 0;
        ++g_window_end_count;
    }
    if (g_output) {
        (void)fprintf(g_output,
                      "{\"schema\":\"dfu_phase50_render_graph_v1\","
                      "\"event\":\"session_end\",\"monotonic_ns\":%" PRIu64
                      ",\"frames\":%" PRIu64 ",\"windows\":%" PRIu64 "}\n",
                      graph_now_ns(), g_frame_number, g_window_start_count);
        if (fclose(g_output) != 0)
            output_failure("close");
        g_output = NULL;
    }
    update_window_snapshot();
    pthread_mutex_unlock(&g_output_lock);
}

void dfu_perf_render_graph_finish_output(void)
{
    pthread_mutex_lock(&g_output_lock);
    if (g_output) {
        /* Only close the sink here. A retained worker's render/window state
         * is not a coherent snapshot and its retirement is not established. */
        (void)fprintf(g_output,
            "{\"schema\":\"dfu_phase50_render_graph_v1\",\"event\":\"session_end\","
            "\"frames\":%" PRIu64 ",\"frames_scope\":\"last-serialized-identity\","
            "\"output_only\":true,\"window_retirement\":\"not-asserted\"}\n",
            g_last_serialized_frame);
        if (fclose(g_output) != 0) output_failure("close");
        g_output = NULL;
    }
    pthread_mutex_unlock(&g_output_lock);
}

static void init_graph(void)
{
    g_framebuffers[0].id = 0;
    g_framebuffer_count = 1;
    g_active_texture_unit = 0;
    g_viewport_valid = 0;
    g_blend_enabled = -1;
    g_depth_test_enabled = -1;
    g_depth_write_enabled = -1;
    g_cull_enabled = -1;
    g_blend_src_rgb = 0;
    g_blend_dst_rgb = 0;
    g_blend_src_alpha = 0;
    g_blend_dst_alpha = 0;
    g_cull_face = 0;
    g_front_face = 0;
    init_output();
    update_window_snapshot();
}

int dfu_perf_render_graph_enabled(void)
{
    (void)pthread_once(&g_init_once, init_graph);
    if (g_test_override >= 0)
        return g_test_override;
    return g_enabled;
}

int dfu_perf_render_graph_window_active(void)
{
    if (!dfu_perf_render_graph_enabled())
        return 0;
    return g_window_active;
}

static int graph_active(void)
{
    (void)pthread_once(&g_init_once, init_graph);
    return g_test_override >= 0 ? g_test_override : g_enabled;
}

static int capture_active(void)
{
    return graph_active() && g_window_active;
}

static void reset_frame_events(void)
{
    g_event_count = 0;
    g_draws_seen = 0;
    g_blits_seen = 0;
    g_events_dropped = 0;
    g_budget_dropped = 0;
}

static void write_window_start(void)
{
    char marker[PATH_MAX];

    pthread_mutex_lock(&g_output_lock);
    if (g_output) {
        (void)fprintf(g_output,
                      "{\"schema\":\"dfu_phase50_render_graph_v1\","
                      "\"event\":\"window_start\",\"window_id\":%" PRIu64
                      ",\"epoch\":%" PRIu64 ",\"start_frame\":%" PRIu64
                      ",\"reason\":\"runtime_marker_enabled\","
                      "\"marker_path\":\"%s\","
                      "\"monotonic_ns\":%" PRIu64 "}\n",
                      g_window_id, g_window_id, g_window_first_frame,
                      window_marker_path(marker, sizeof(marker)) ? marker :
                                                                     "UNAVAILABLE",
                      graph_now_ns());
        if (fflush(g_output) != 0)
            output_failure("window_start");
    }
    pthread_mutex_unlock(&g_output_lock);
}

static void write_window_end_locked(const char *reason, int complete)
{
    if (g_output) {
        (void)fprintf(g_output,
                      "{\"schema\":\"dfu_phase50_render_graph_v1\","
                      "\"event\":\"window_end\",\"window_id\":%" PRIu64
                      ",\"epoch\":%" PRIu64 ",\"end_frame\":%" PRIu64
                      ",\"frame_count\":%" PRIu64
                      ",\"complete_frames\":%" PRIu64
                      ",\"first_complete_frame\":",
                      g_window_id, g_window_id, g_window_last_frame,
                      g_window_frame_count, g_window_complete_frames);
        if (g_window_first_complete_valid)
            (void)fprintf(g_output, "%" PRIu64, g_window_first_complete_frame);
        else
            fputs("null", g_output);
        fputs(",\"last_complete_frame\":", g_output);
        if (g_window_last_complete_valid)
            (void)fprintf(g_output, "%" PRIu64, g_window_last_complete_frame);
        else
            fputs("null", g_output);
        (void)fprintf(g_output,
                      ",\"overflow_events\":%" PRIu64
                      ",\"overflow_frames\":%" PRIu64
                      ",\"reason\":\"%s\",\"complete\":%s,"
                      "\"monotonic_ns\":%" PRIu64 "}\n",
                      g_window_overflow_events, g_window_overflow_frames,
                      reason ? reason : "runtime_marker_disabled",
                      complete ? "true" : "false", graph_now_ns());
        if (fflush(g_output) != 0)
            output_failure("window_end");
    }
}

static void write_window_end(const char *reason, int complete)
{
    pthread_mutex_lock(&g_output_lock);
    write_window_end_locked(reason, complete);
    pthread_mutex_unlock(&g_output_lock);
}

static void begin_window(void)
{
    reset_frame_events();
    ++g_window_id;
    ++g_window_start_count;
    g_window_active = 1;
    g_window_frame_number = 0;
    g_window_frame_count = 0;
    g_window_complete_frames = 0;
    g_window_overflow_events = 0;
    g_window_overflow_frames = 0;
    g_window_first_frame = g_frame_number + 1;
    g_window_last_frame = 0;
    g_window_first_complete_frame = 0;
    g_window_last_complete_frame = 0;
    g_window_first_complete_valid = 0;
    g_window_last_complete_valid = 0;
    write_window_start();
    update_window_snapshot();
}

static void end_window(const char *reason, int complete)
{
    if (!g_window_active)
        return;
    write_window_end(reason, complete);
    g_window_active = 0;
    ++g_window_end_count;
    update_window_snapshot();
}

static graph_framebuffer *find_framebuffer(uint32_t id, int create)
{
    for (size_t index = 0; index < g_framebuffer_count; ++index) {
        if (g_framebuffers[index].id == id)
            return &g_framebuffers[index];
    }
    if (!create)
        return NULL;
    for (size_t index = 1; index < g_framebuffer_count; ++index) {
        if (g_framebuffers[index].id == 0) {
            g_framebuffers[index].id = id;
            return &g_framebuffers[index];
        }
    }
    if (g_framebuffer_count >= DFU_GRAPH_MAX_FRAMEBUFFERS)
        return NULL;
    g_framebuffers[g_framebuffer_count].id = id;
    return &g_framebuffers[g_framebuffer_count++];
}

static graph_texture *find_texture(uint32_t id, int create)
{
    if (id == 0)
        return NULL;
    for (size_t index = 0; index < g_texture_count; ++index) {
        if (g_textures[index].id == id)
            return &g_textures[index];
    }
    if (!create)
        return NULL;
    for (size_t index = 0; index < g_texture_count; ++index) {
        if (g_textures[index].id == 0) {
            g_textures[index].id = id;
            g_textures[index].base_level = 0;
            g_textures[index].max_level = -1;
            return &g_textures[index];
        }
    }
    if (g_texture_count >= DFU_GRAPH_MAX_TEXTURES)
        return NULL;
    g_textures[g_texture_count].id = id;
    g_textures[g_texture_count].base_level = 0;
    g_textures[g_texture_count].max_level = -1;
    return &g_textures[g_texture_count++];
}

static graph_renderbuffer *find_renderbuffer(uint32_t id, int create)
{
    if (id == 0)
        return NULL;
    for (size_t index = 0; index < g_renderbuffer_count; ++index) {
        if (g_renderbuffers[index].id == id)
            return &g_renderbuffers[index];
    }
    if (!create)
        return NULL;
    for (size_t index = 0; index < g_renderbuffer_count; ++index) {
        if (g_renderbuffers[index].id == 0) {
            g_renderbuffers[index].id = id;
            return &g_renderbuffers[index];
        }
    }
    if (g_renderbuffer_count >= DFU_GRAPH_MAX_RENDERBUFFERS)
        return NULL;
    g_renderbuffers[g_renderbuffer_count].id = id;
    return &g_renderbuffers[g_renderbuffer_count++];
}

static graph_attachment *attachment_for(graph_framebuffer *framebuffer,
                                        uint32_t attachment)
{
    if (!framebuffer)
        return NULL;
    if (attachment == GL_COLOR_ATTACHMENT0)
        return &framebuffer->color;
    if (attachment == GL_DEPTH_ATTACHMENT ||
        attachment == GL_DEPTH_STENCIL_ATTACHMENT)
        return &framebuffer->depth;
    if (attachment == GL_STENCIL_ATTACHMENT)
        return &framebuffer->stencil;
    return NULL;
}

static void clear_attachment(graph_attachment *attachment)
{
    if (attachment)
        memset(attachment, 0, sizeof(*attachment));
}

static graph_framebuffer *draw_framebuffer_for_target(uint32_t target)
{
    if (target == GL_READ_FRAMEBUFFER)
        return find_framebuffer(g_read_framebuffer, 1);
    return find_framebuffer(g_draw_framebuffer, 1);
}

void dfu_perf_render_graph_gen_framebuffers(int count,
                                            const unsigned *framebuffers)
{
    if (!graph_active() || count <= 0 || !framebuffers)
        return;
    for (int index = 0; index < count; ++index)
        (void)find_framebuffer(framebuffers[index], 1);
}

void dfu_perf_render_graph_delete_framebuffers(int count,
                                               const unsigned *framebuffers)
{
    if (!graph_active() || count <= 0 || !framebuffers)
        return;
    for (int item = 0; item < count; ++item) {
        for (size_t index = 1; index < g_framebuffer_count; ++index) {
            if (g_framebuffers[index].id == framebuffers[item]) {
                memset(&g_framebuffers[index], 0, sizeof(g_framebuffers[index]));
                break;
            }
        }
        if (g_draw_framebuffer == framebuffers[item])
            g_draw_framebuffer = 0;
        if (g_read_framebuffer == framebuffers[item])
            g_read_framebuffer = 0;
    }
}

void dfu_perf_render_graph_delete_textures(int count,
                                           const unsigned *textures)
{
    if (!graph_active() || count <= 0 || !textures)
        return;
    for (int item = 0; item < count; ++item) {
        for (size_t index = 0; index < g_texture_count; ++index) {
            if (g_textures[index].id != textures[item])
                continue;
            memset(&g_textures[index], 0, sizeof(g_textures[index]));
            break;
        }
        for (unsigned unit = 0; unit < DFU_GRAPH_MAX_TEXTURE_UNITS; ++unit) {
            if (g_texture_2d[unit] == textures[item])
                g_texture_2d[unit] = 0;
            if (g_texture_3d[unit] == textures[item])
                g_texture_3d[unit] = 0;
            if (g_texture_2d_array[unit] == textures[item])
                g_texture_2d_array[unit] = 0;
        }
        for (size_t index = 0; index < g_framebuffer_count; ++index) {
            graph_framebuffer *framebuffer = &g_framebuffers[index];
            if (framebuffer->color.texture == textures[item])
                clear_attachment(&framebuffer->color);
            if (framebuffer->depth.texture == textures[item])
                clear_attachment(&framebuffer->depth);
            if (framebuffer->stencil.texture == textures[item])
                clear_attachment(&framebuffer->stencil);
        }
    }
}

void dfu_perf_render_graph_bind_framebuffer(unsigned target,
                                            unsigned framebuffer)
{
    if (!graph_active())
        return;
    if (target == GL_READ_FRAMEBUFFER)
        g_read_framebuffer = framebuffer;
    else if (target == GL_DRAW_FRAMEBUFFER)
        g_draw_framebuffer = framebuffer;
    else if (target == GL_FRAMEBUFFER) {
        g_draw_framebuffer = framebuffer;
        g_read_framebuffer = framebuffer;
    }
    (void)find_framebuffer(framebuffer, 1);
}

static void set_texture_attachment(unsigned target, unsigned attachment,
                                   unsigned texture, unsigned texture_target,
                                   int level, int layer)
{
    graph_framebuffer *framebuffer;
    graph_attachment *slot;

    if (!graph_active())
        return;
    framebuffer = draw_framebuffer_for_target(target);
    slot = attachment_for(framebuffer, attachment);
    if (!slot)
        return;
    if (texture == 0) {
        clear_attachment(slot);
        if (attachment == GL_DEPTH_STENCIL_ATTACHMENT)
            clear_attachment(&framebuffer->stencil);
        return;
    }
    slot->texture = texture;
    slot->renderbuffer = 0;
    slot->texture_target = texture_target;
    slot->level = level;
    slot->layer = layer;
    if (attachment == GL_DEPTH_STENCIL_ATTACHMENT) {
        framebuffer->stencil = *slot;
    }
}

void dfu_perf_render_graph_framebuffer_texture_2d(unsigned target,
                                                  unsigned attachment,
                                                  unsigned textarget,
                                                  unsigned texture,
                                                  int level)
{
    set_texture_attachment(target, attachment, texture, textarget, level, -1);
    if (graph_active() && texture) {
        graph_texture *record = find_texture(texture, 1);
        if (record)
            record->target = textarget;
    }
}

void dfu_perf_render_graph_framebuffer_texture(unsigned target,
                                               unsigned attachment,
                                               unsigned texture, int level)
{
    set_texture_attachment(target, attachment, texture, 0, level, -1);
    if (graph_active() && texture)
        (void)find_texture(texture, 1);
}

void dfu_perf_render_graph_framebuffer_texture_layer(unsigned target,
                                                     unsigned attachment,
                                                     unsigned texture,
                                                     int level,
                                                     int layer)
{
    set_texture_attachment(target, attachment, texture, 0, level, layer);
    if (graph_active() && texture)
        (void)find_texture(texture, 1);
}

void dfu_perf_render_graph_framebuffer_renderbuffer(unsigned target,
                                                    unsigned attachment,
                                                    unsigned renderbuffer)
{
    graph_framebuffer *framebuffer;
    graph_attachment *slot;

    if (!graph_active())
        return;
    framebuffer = draw_framebuffer_for_target(target);
    slot = attachment_for(framebuffer, attachment);
    if (!slot)
        return;
    if (renderbuffer == 0) {
        clear_attachment(slot);
        if (attachment == GL_DEPTH_STENCIL_ATTACHMENT)
            clear_attachment(&framebuffer->stencil);
        return;
    }
    slot->texture = 0;
    slot->renderbuffer = renderbuffer;
    slot->texture_target = 0;
    slot->level = 0;
    slot->layer = -1;
    if (attachment == GL_DEPTH_STENCIL_ATTACHMENT)
        framebuffer->stencil = *slot;
    (void)find_renderbuffer(renderbuffer, 1);
}

void dfu_perf_render_graph_gen_renderbuffers(int count,
                                             const unsigned *renderbuffers)
{
    if (!graph_active() || count <= 0 || !renderbuffers)
        return;
    for (int index = 0; index < count; ++index)
        (void)find_renderbuffer(renderbuffers[index], 1);
}

void dfu_perf_render_graph_delete_renderbuffers(int count,
                                                const unsigned *renderbuffers)
{
    if (!graph_active() || count <= 0 || !renderbuffers)
        return;
    for (int item = 0; item < count; ++item) {
        for (size_t index = 0; index < g_renderbuffer_count; ++index) {
            if (g_renderbuffers[index].id == renderbuffers[item]) {
                memset(&g_renderbuffers[index], 0,
                       sizeof(g_renderbuffers[index]));
                break;
            }
        }
        if (g_bound_renderbuffer == renderbuffers[item])
            g_bound_renderbuffer = 0;
        for (size_t index = 0; index < g_framebuffer_count; ++index) {
            graph_framebuffer *framebuffer = &g_framebuffers[index];
            if (framebuffer->color.renderbuffer == renderbuffers[item])
                clear_attachment(&framebuffer->color);
            if (framebuffer->depth.renderbuffer == renderbuffers[item])
                clear_attachment(&framebuffer->depth);
            if (framebuffer->stencil.renderbuffer == renderbuffers[item])
                clear_attachment(&framebuffer->stencil);
        }
    }
}

void dfu_perf_render_graph_bind_renderbuffer(unsigned target,
                                             unsigned renderbuffer)
{
    if (!graph_active() || target != GL_RENDERBUFFER)
        return;
    g_bound_renderbuffer = renderbuffer;
    (void)find_renderbuffer(renderbuffer, 1);
}

void dfu_perf_render_graph_renderbuffer_storage(unsigned width, unsigned height,
                                                unsigned samples,
                                                unsigned internal_format)
{
    graph_renderbuffer *record;
    if (!graph_active())
        return;
    record = find_renderbuffer(g_bound_renderbuffer, 1);
    if (!record)
        return;
    record->width = (int)width;
    record->height = (int)height;
    record->samples = samples;
    record->internal_format = internal_format;
}

void dfu_perf_render_graph_set_capability(unsigned capability, int enabled)
{
    if (!graph_active())
        return;
    if (capability == GL_BLEND)
        g_blend_enabled = enabled != 0;
    else if (capability == GL_DEPTH_TEST)
        g_depth_test_enabled = enabled != 0;
    else if (capability == GL_CULL_FACE)
        g_cull_enabled = enabled != 0;
}

void dfu_perf_render_graph_blend_func(unsigned src_rgb, unsigned dst_rgb,
                                      unsigned src_alpha, unsigned dst_alpha)
{
    if (!graph_active())
        return;
    g_blend_src_rgb = src_rgb;
    g_blend_dst_rgb = dst_rgb;
    g_blend_src_alpha = src_alpha;
    g_blend_dst_alpha = dst_alpha;
}

void dfu_perf_render_graph_depth_mask(unsigned enabled)
{
    if (graph_active())
        g_depth_write_enabled = enabled != 0;
}

void dfu_perf_render_graph_cull_face(unsigned mode)
{
    if (graph_active())
        g_cull_face = mode;
}

void dfu_perf_render_graph_front_face(unsigned mode)
{
    if (graph_active())
        g_front_face = mode;
}

void dfu_perf_render_graph_active_texture(unsigned texture)
{
    unsigned unit;
    if (!graph_active())
        return;
    unit = texture >= GL_TEXTURE0 ? texture - GL_TEXTURE0 : 0;
    g_active_texture_unit = unit < DFU_GRAPH_MAX_TEXTURE_UNITS ? unit : 0;
}

void dfu_perf_render_graph_bind_texture(unsigned target, unsigned texture)
{
    if (!graph_active() || g_active_texture_unit >= DFU_GRAPH_MAX_TEXTURE_UNITS)
        return;
    if (target == GL_TEXTURE_2D)
        g_texture_2d[g_active_texture_unit] = texture;
    else if (target == GL_TEXTURE_3D)
        g_texture_3d[g_active_texture_unit] = texture;
    else if (target == GL_TEXTURE_2D_ARRAY)
        g_texture_2d_array[g_active_texture_unit] = texture;
    if (texture)
        (void)find_texture(texture, 1);
}

static uint32_t bound_texture_for_target(unsigned target)
{
    if (g_active_texture_unit >= DFU_GRAPH_MAX_TEXTURE_UNITS)
        return 0;
    if (target == GL_TEXTURE_2D)
        return g_texture_2d[g_active_texture_unit];
    if (target == GL_TEXTURE_3D)
        return g_texture_3d[g_active_texture_unit];
    if (target == GL_TEXTURE_2D_ARRAY)
        return g_texture_2d_array[g_active_texture_unit];
    return 0;
}

void dfu_perf_render_graph_texture_image(unsigned target, int level, int width,
                                         int height, int depth,
                                         unsigned internal_format,
                                         unsigned levels)
{
    graph_texture *record;
    uint32_t texture;

    if (!graph_active())
        return;
    texture = bound_texture_for_target(target);
    record = find_texture(texture, 1);
    if (!record)
        return;
    record->target = target;
    if (level == 0 || record->width == 0) {
        record->width = width;
        record->height = height;
        record->depth = depth;
        record->internal_format = internal_format;
    }
    if (levels)
        record->levels = levels;
    if (level == 0 && levels)
        record->max_level = (int)levels - 1;
    else if (level >= 0 && level > record->max_level)
        record->max_level = level;
}

void dfu_perf_render_graph_texture_parameter(unsigned target,
                                              unsigned parameter, int value)
{
    graph_texture *record;
    uint32_t texture;

    if (!graph_active())
        return;
    if (parameter != GL_TEXTURE_BASE_LEVEL &&
        parameter != GL_TEXTURE_MAX_LEVEL)
        return;
    texture = bound_texture_for_target(target);
    record = find_texture(texture, 1);
    if (!record)
        return;
    if (parameter == GL_TEXTURE_BASE_LEVEL)
        record->base_level = value;
    else
        record->max_level = value;
}

void dfu_perf_render_graph_use_program(unsigned program)
{
    if (graph_active())
        g_current_program = program;
}

void dfu_perf_render_graph_viewport(int x, int y, int width, int height)
{
    if (!graph_active())
        return;
    g_viewport[0] = x;
    g_viewport[1] = y;
    g_viewport[2] = width;
    g_viewport[3] = height;
    g_viewport_valid = 1;
}

static int sampled_contains(const uint32_t *items, size_t count, uint32_t id)
{
    for (size_t index = 0; index < count; ++index) {
        if (items[index] == id)
            return 1;
    }
    return 0;
}

static void copy_attachment(const graph_attachment *attachment,
                            uint32_t *texture_id, uint32_t *renderbuffer_id,
                            uint32_t *texture_target, int *level, int *layer,
                            uint32_t *internal_format, int *width, int *height)
{
    const graph_texture *texture;
    const graph_renderbuffer *renderbuffer;

    if (!attachment)
        return;
    if (texture_id)
        *texture_id = attachment->texture;
    if (renderbuffer_id)
        *renderbuffer_id = attachment->renderbuffer;
    if (texture_target)
        *texture_target = attachment->texture_target;
    if (level)
        *level = attachment->level;
    if (layer)
        *layer = attachment->layer;
    if (attachment->texture) {
        texture = find_texture(attachment->texture, 0);
        if (!texture)
            return;
        if (internal_format)
            *internal_format = texture->internal_format;
        if (width)
            *width = texture->width;
        if (height)
            *height = texture->height;
    } else if (attachment->renderbuffer) {
        renderbuffer = find_renderbuffer(attachment->renderbuffer, 0);
        if (!renderbuffer)
            return;
        if (internal_format)
            *internal_format = renderbuffer->internal_format;
        if (width)
            *width = renderbuffer->width;
        if (height)
            *height = renderbuffer->height;
    }
}

static void copy_attachment_ids(const graph_framebuffer *framebuffer,
                                graph_event *event)
{
    if (!framebuffer || !event)
        return;
    copy_attachment(&framebuffer->color, &event->color_texture,
                    &event->color_renderbuffer, &event->color_texture_target,
                    &event->color_level, &event->color_layer,
                    &event->color_internal_format, &event->color_width,
                    &event->color_height);
    copy_attachment(&framebuffer->depth, &event->depth_texture,
                    &event->depth_renderbuffer, &event->depth_texture_target,
                    &event->depth_level, &event->depth_layer,
                    &event->depth_internal_format, &event->depth_width,
                    &event->depth_height);
    copy_attachment(&framebuffer->stencil, &event->stencil_texture,
                    &event->stencil_renderbuffer,
                    &event->stencil_texture_target, &event->stencil_level,
                    &event->stencil_layer, &event->stencil_internal_format,
                    &event->stencil_width, &event->stencil_height);
}

static void copy_source_attachment_ids(const graph_framebuffer *framebuffer,
                                       graph_event *event)
{
    if (!framebuffer || !event)
        return;
    copy_attachment(&framebuffer->color, &event->source_color_texture,
                    &event->source_color_renderbuffer,
                    &event->source_color_texture_target,
                    &event->source_color_level, &event->source_color_layer,
                    &event->source_color_internal_format,
                    &event->source_color_width, &event->source_color_height);
    copy_attachment(&framebuffer->depth, &event->source_depth_texture,
                    &event->source_depth_renderbuffer,
                    &event->source_depth_texture_target,
                    &event->source_depth_level, &event->source_depth_layer,
                    &event->source_depth_internal_format,
                    &event->source_depth_width, &event->source_depth_height);
    copy_attachment(&framebuffer->stencil, &event->source_stencil_texture,
                    &event->source_stencil_renderbuffer,
                    &event->source_stencil_texture_target,
                    &event->source_stencil_level, &event->source_stencil_layer,
                    &event->source_stencil_internal_format,
                    &event->source_stencil_width,
                    &event->source_stencil_height);
}

static void copy_pipeline_state(graph_event *event)
{
    if (!event)
        return;
    event->blend_enabled = g_blend_enabled;
    event->depth_test_enabled = g_depth_test_enabled;
    event->depth_write_enabled = g_depth_write_enabled;
    event->cull_enabled = g_cull_enabled;
    event->blend_src_rgb = g_blend_src_rgb;
    event->blend_dst_rgb = g_blend_dst_rgb;
    event->blend_src_alpha = g_blend_src_alpha;
    event->blend_dst_alpha = g_blend_dst_alpha;
    event->cull_face = g_cull_face;
    event->front_face = g_front_face;
}

static void collect_sampled_textures(graph_event *event)
{
    size_t count = 0;
    if (!event)
        return;
    for (unsigned unit = 0; unit < DFU_GRAPH_MAX_TEXTURE_UNITS; ++unit) {
        const uint32_t ids[3] = { g_texture_2d[unit], g_texture_3d[unit],
                                  g_texture_2d_array[unit] };
        for (size_t type = 0; type < 3; ++type) {
            uint32_t id = ids[type];
            if (!id)
                continue;
            /* The sample array is fixed at MAX; the loop walks 16 units x 3
             * targets, so an unguarded count made sampled_contains() read past
             * the array and published a count the record cannot hold. */
            if (count >= DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES) {
                event->sampled_texture_count =
                    DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES;
                return;
            }
            if (sampled_contains(event->sampled_textures, count, id))
                continue;
            event->sampled_textures[count++] = id;
        }
    }
    event->sampled_texture_count = count;
}

void dfu_perf_render_graph_clear(unsigned mask)
{
    graph_event *event;
    graph_framebuffer *framebuffer;

    if (!capture_active())
        return;
    if (g_event_count >= DFU_PERF_RENDER_GRAPH_MAX_EVENTS) {
        ++g_events_dropped;
        return;
    }
    event = &g_events[g_event_count++];
    memset(event, 0, sizeof(*event));
    event->kind = GRAPH_EVENT_CLEAR;
    event->framebuffer = g_draw_framebuffer;
    event->clear_mask = mask;
    event->sequence = ++g_sequence;
    if (g_viewport_valid)
        memcpy(event->viewport, g_viewport, sizeof(event->viewport));
    framebuffer = find_framebuffer(g_draw_framebuffer, 1);
    copy_attachment_ids(framebuffer, event);
    copy_pipeline_state(event);
}

static void emit_texture_info(FILE *output, uint32_t id)
{
    const graph_texture *texture;

    texture = find_texture(id, 0);
    if (!texture) {
        (void)fprintf(output,
                      "{\"id\":%u,\"target\":0,\"internal_format\":0,"
                      "\"width\":0,\"height\":0,\"depth\":0,"
                      "\"levels\":0,\"base_level\":0,\"max_level\":-1}",
                      id);
        return;
    }
    (void)fprintf(output,
                  "{\"id\":%u,\"target\":%u,\"internal_format\":%u,"
                  "\"width\":%d,\"height\":%d,\"depth\":%d,"
                  "\"levels\":%u,\"base_level\":%d,\"max_level\":%d}",
                  texture->id, texture->target, texture->internal_format,
                  texture->width, texture->height, texture->depth,
                  texture->levels, texture->base_level, texture->max_level);
}

static void emit_attachment_fields(FILE *output, const graph_event *event)
{
    if (!output || !event)
        return;
    (void)fprintf(output,
                  ",\"attachments\":{"
                  "\"color\":{\"texture\":%u,\"renderbuffer\":%u,"
                  "\"target\":%u,\"level\":%d,\"layer\":%d,"
                  "\"internal_format\":%u,\"width\":%d,\"height\":%d},"
                  "\"depth\":{\"texture\":%u,\"renderbuffer\":%u,"
                  "\"target\":%u,\"level\":%d,\"layer\":%d,"
                  "\"internal_format\":%u,\"width\":%d,\"height\":%d},"
                  "\"stencil\":{\"texture\":%u,\"renderbuffer\":%u,"
                  "\"target\":%u,\"level\":%d,\"layer\":%d,"
                  "\"internal_format\":%u,\"width\":%d,\"height\":%d}}",
                  event->color_texture, event->color_renderbuffer,
                  event->color_texture_target, event->color_level,
                  event->color_layer, event->color_internal_format,
                  event->color_width, event->color_height,
                  event->depth_texture, event->depth_renderbuffer,
                  event->depth_texture_target, event->depth_level,
                  event->depth_layer, event->depth_internal_format,
                  event->depth_width, event->depth_height,
                  event->stencil_texture, event->stencil_renderbuffer,
                  event->stencil_texture_target, event->stencil_level,
                  event->stencil_layer, event->stencil_internal_format,
                  event->stencil_width, event->stencil_height);
}

static void emit_source_attachment_fields(FILE *output,
                                          const graph_event *event)
{
    if (!output || !event)
        return;
    (void)fprintf(output,
                  ",\"source_attachments\":{"
                  "\"color\":{\"texture\":%u,\"renderbuffer\":%u,"
                  "\"target\":%u,\"level\":%d,\"layer\":%d,"
                  "\"internal_format\":%u,\"width\":%d,\"height\":%d},"
                  "\"depth\":{\"texture\":%u,\"renderbuffer\":%u,"
                  "\"target\":%u,\"level\":%d,\"layer\":%d,"
                  "\"internal_format\":%u,\"width\":%d,\"height\":%d},"
                  "\"stencil\":{\"texture\":%u,\"renderbuffer\":%u,"
                  "\"target\":%u,\"level\":%d,\"layer\":%d,"
                  "\"internal_format\":%u,\"width\":%d,\"height\":%d}}",
                  event->source_color_texture,
                  event->source_color_renderbuffer,
                  event->source_color_texture_target,
                  event->source_color_level, event->source_color_layer,
                  event->source_color_internal_format,
                  event->source_color_width, event->source_color_height,
                  event->source_depth_texture,
                  event->source_depth_renderbuffer,
                  event->source_depth_texture_target,
                  event->source_depth_level, event->source_depth_layer,
                  event->source_depth_internal_format,
                  event->source_depth_width, event->source_depth_height,
                  event->source_stencil_texture,
                  event->source_stencil_renderbuffer,
                  event->source_stencil_texture_target,
                  event->source_stencil_level, event->source_stencil_layer,
                  event->source_stencil_internal_format,
                  event->source_stencil_width, event->source_stencil_height);
}

static void emit_pipeline_fields(FILE *output, const graph_event *event)
{
    if (!output || !event)
        return;
    (void)fprintf(output,
                  ",\"pipeline\":{\"blend_enabled\":%d,"
                  "\"depth_test_enabled\":%d,"
                  "\"depth_write_enabled\":%d,\"cull_enabled\":%d,"
                  "\"blend_func\":[%u,%u,%u,%u],"
                  "\"cull_face\":%u,\"front_face\":%u}",
                  event->blend_enabled, event->depth_test_enabled,
                  event->depth_write_enabled, event->cull_enabled,
                  event->blend_src_rgb, event->blend_dst_rgb,
                  event->blend_src_alpha, event->blend_dst_alpha,
                  event->cull_face, event->front_face);
}

void dfu_perf_render_graph_draw(unsigned mode, int count, int instances,
                                int indexed)
{
    graph_event *event;
    graph_framebuffer *framebuffer;

    if (!capture_active())
        return;
    ++g_draws_seen;
    if (g_event_count >= DFU_PERF_RENDER_GRAPH_MAX_EVENTS) {
        ++g_events_dropped;
        return;
    }
    event = &g_events[g_event_count++];
    memset(event, 0, sizeof(*event));
    event->kind = GRAPH_EVENT_DRAW;
    event->framebuffer = g_draw_framebuffer;
    event->program = g_current_program;
    event->mode = mode;
    event->count = count;
    event->instances = instances;
    event->indexed = indexed;
    event->sequence = ++g_sequence;
    if (g_viewport_valid)
        memcpy(event->viewport, g_viewport, sizeof(event->viewport));
    framebuffer = find_framebuffer(g_draw_framebuffer, 1);
    copy_attachment_ids(framebuffer, event);
    copy_pipeline_state(event);
    collect_sampled_textures(event);
}

void dfu_perf_render_graph_blit(int src_x0, int src_y0, int src_x1, int src_y1,
                                int dst_x0, int dst_y0, int dst_x1, int dst_y1)
{
    graph_event *event;
    graph_framebuffer *framebuffer;

    if (!capture_active())
        return;
    ++g_blits_seen;
    if (g_event_count >= DFU_PERF_RENDER_GRAPH_MAX_EVENTS) {
        ++g_events_dropped;
        return;
    }
    event = &g_events[g_event_count++];
    memset(event, 0, sizeof(*event));
    event->kind = GRAPH_EVENT_BLIT;
    event->framebuffer = g_draw_framebuffer;
    event->source_framebuffer = g_read_framebuffer;
    event->sequence = ++g_sequence;
    event->rect[0] = src_x0;
    event->rect[1] = src_y0;
    event->rect[2] = src_x1;
    event->rect[3] = src_y1;
    event->rect[4] = dst_x0;
    event->rect[5] = dst_y0;
    event->rect[6] = dst_x1;
    event->rect[7] = dst_y1;
    framebuffer = find_framebuffer(g_draw_framebuffer, 1);
    copy_attachment_ids(framebuffer, event);
    framebuffer = find_framebuffer(g_read_framebuffer, 1);
    copy_source_attachment_ids(framebuffer, event);
}

static void emit_event(FILE *output, const graph_event *event,
                       uint64_t frame_number)
{
    if (!output || !event)
        return;
    if (event->kind == GRAPH_EVENT_CLEAR) {
        (void)fprintf(output,
                      "{\"schema\":\"dfu_phase50_render_graph_v1\","
                      "\"event\":\"clear\",\"frame\":%" PRIu64
                      ",\"sequence\":%" PRIu64 ",\"framebuffer\":%u,"
                      "\"mask\":%u,\"viewport\":[%d,%d,%d,%d]",
                      frame_number, event->sequence, event->framebuffer,
                      event->clear_mask, event->viewport[0],
                      event->viewport[1], event->viewport[2],
                      event->viewport[3]);
        emit_attachment_fields(output, event);
        emit_pipeline_fields(output, event);
        fputs("}\n", output);
        return;
    }
    if (event->kind == GRAPH_EVENT_BLIT) {
        (void)fprintf(output,
                      "{\"schema\":\"dfu_phase50_render_graph_v1\","
                      "\"event\":\"blit\",\"frame\":%" PRIu64
                      ",\"sequence\":%" PRIu64 ",\"read_framebuffer\":%u,"
                      "\"draw_framebuffer\":%u,\"source_rect\":[%d,%d,%d,%d],"
                      "\"dest_rect\":[%d,%d,%d,%d]",
                      frame_number, event->sequence, event->source_framebuffer,
                      event->framebuffer, event->rect[0], event->rect[1],
                      event->rect[2], event->rect[3], event->rect[4],
                      event->rect[5], event->rect[6], event->rect[7]);
        emit_attachment_fields(output, event);
        emit_source_attachment_fields(output, event);
        fputs("}\n", output);
        return;
    }
    (void)fprintf(output,
                  "{\"schema\":\"dfu_phase50_render_graph_v1\","
                  "\"event\":\"draw\",\"frame\":%" PRIu64
                  ",\"sequence\":%" PRIu64 ",\"framebuffer\":%u,"
                  "\"program\":%u,\"viewport\":[%d,%d,%d,%d],"
                  "\"mode\":%u,\"count\":%d,\"instances\":%d,"
                  "\"indexed\":%d",
                  frame_number, event->sequence, event->framebuffer,
                  event->program, event->viewport[0], event->viewport[1],
                  event->viewport[2], event->viewport[3], event->mode,
                  event->count, event->instances, event->indexed);
    emit_attachment_fields(output, event);
    emit_pipeline_fields(output, event);
    (void)fprintf(output, ",\"sampled_texture_count\":%zu,"
                  "\"sampled_textures\":[", event->sampled_texture_count);
    {
        size_t limit = event->sampled_texture_count <
                               DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES
                           ? event->sampled_texture_count
                           : DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES;
        for (size_t index = 0; index < limit; ++index) {
            if (index)
                fputc(',', output);
            (void)fprintf(output, "%u", event->sampled_textures[index]);
        }
    }
    (void)fprintf(output, "],\"sampled_texture_info\":[");
    {
        size_t limit = event->sampled_texture_count <
                               DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES
                           ? event->sampled_texture_count
                           : DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES;
        for (size_t index = 0; index < limit; ++index) {
            if (index)
                fputc(',', output);
            emit_texture_info(output, event->sampled_textures[index]);
        }
    }
    (void)fprintf(output, "]}\n");
}

static void make_last_snapshot(void)
{
    const graph_event *last = NULL;
    memset(&g_last_snapshot, 0, sizeof(g_last_snapshot));
    g_last_snapshot.frame_number = g_frame_number;
    g_last_snapshot.draws_seen = g_draws_seen;
    g_last_snapshot.events_recorded = g_event_count;
    g_last_snapshot.events_dropped = g_events_dropped;
    g_last_snapshot.blits_seen = g_blits_seen;
    for (size_t index = g_event_count; index > 0; --index) {
        if (g_events[index - 1].kind == GRAPH_EVENT_DRAW) {
            last = &g_events[index - 1];
            break;
        }
    }
    if (!last) {
        update_window_snapshot();
        return;
    }
    g_last_snapshot.last_framebuffer = last->framebuffer;
    g_last_snapshot.last_program = last->program;
    g_last_snapshot.last_color_texture = last->color_texture;
    g_last_snapshot.last_color_renderbuffer = last->color_renderbuffer;
    g_last_snapshot.last_depth_texture = last->depth_texture;
    g_last_snapshot.last_depth_renderbuffer = last->depth_renderbuffer;
    g_last_snapshot.last_stencil_texture = last->stencil_texture;
    g_last_snapshot.last_stencil_renderbuffer = last->stencil_renderbuffer;
    g_last_snapshot.last_color_width = last->color_width;
    g_last_snapshot.last_color_height = last->color_height;
    memcpy(g_last_snapshot.last_viewport, last->viewport,
           sizeof(g_last_snapshot.last_viewport));
    g_last_snapshot.last_blend_enabled = last->blend_enabled;
    g_last_snapshot.last_depth_test_enabled = last->depth_test_enabled;
    g_last_snapshot.last_depth_write_enabled = last->depth_write_enabled;
    g_last_snapshot.last_cull_enabled = last->cull_enabled;
    g_last_snapshot.last_sampled_texture_count = last->sampled_texture_count;
    if (last->sampled_texture_count >
        DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES)
        g_last_snapshot.last_sampled_texture_count =
            DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES;
    memcpy(g_last_snapshot.last_sampled_textures, last->sampled_textures,
           sizeof(g_last_snapshot.last_sampled_textures));
    update_window_snapshot();
}

static void write_frame_record(const char *transition_reason)
{
    uint64_t now;
    size_t admitted;
    int events_complete;

    ++g_window_frame_number;
    ++g_window_frame_count;
    g_window_last_frame = g_frame_number;
    make_last_snapshot();
    pthread_mutex_lock(&g_output_lock);
    if (g_output) {
        now = graph_now_ns();
        if (!g_rate_window_ns || now < g_rate_window_ns ||
            now - g_rate_window_ns >= UINT64_C(1000000000)) {
            g_rate_window_ns = now;
            g_rate_window_bytes = 0;
        }
        /* Admit a prefix of this frame's events against the byte budget. The
         * count is known before the frame header is written, so the header can
         * report the honest completeness of the record set. */
        for (admitted = 0; admitted < g_event_count; ++admitted) {
            if (g_bytes_reserved >
                    DFU_PERF_RENDER_GRAPH_MAX_BYTES_TOTAL -
                        DFU_PERF_RENDER_GRAPH_EVENT_BYTES_RESERVE ||
                g_rate_window_bytes >
                    DFU_PERF_RENDER_GRAPH_MAX_BYTES_PER_SECOND -
                        DFU_PERF_RENDER_GRAPH_EVENT_BYTES_RESERVE) {
                g_events_dropped += g_event_count - admitted;
                g_budget_dropped += g_event_count - admitted;
                break;
            }
            g_bytes_reserved += DFU_PERF_RENDER_GRAPH_EVENT_BYTES_RESERVE;
            g_rate_window_bytes += DFU_PERF_RENDER_GRAPH_EVENT_BYTES_RESERVE;
        }
    } else {
        admitted = 0;
    }
    events_complete = g_events_dropped == 0;
    if (events_complete) {
        ++g_window_complete_frames;
        if (!g_window_first_complete_valid) {
            g_window_first_complete_frame = g_frame_number;
            g_window_first_complete_valid = 1;
        }
        g_window_last_complete_frame = g_frame_number;
        g_window_last_complete_valid = 1;
    } else {
        ++g_window_overflow_frames;
    }
    g_window_overflow_events += g_events_dropped;
    if (g_output) {
        (void)fprintf(g_output,
                      "{\"schema\":\"dfu_phase50_render_graph_v1\","
                      "\"event\":\"frame\",\"window_id\":%" PRIu64
                      ",\"epoch\":%" PRIu64
                      ",\"window_frame\":%" PRIu64
                      ",\"frame\":%" PRIu64
                      ",\"draws_seen\":%" PRIu64 ",\"blits_seen\":%" PRIu64
                      ",\"events_recorded\":%zu,\"events_dropped\":%" PRIu64
                      ",\"byte_budget_dropped\":%" PRIu64
                      ",\"frame_complete\":true,\"events_complete\":%s"
                      ",\"transition_reason\":\"%s\"}\n",
                      g_window_id, g_window_id, g_window_frame_number,
                      g_frame_number, g_draws_seen, g_blits_seen, admitted,
                      g_events_dropped, g_budget_dropped,
                      events_complete ? "true" : "false",
                      transition_reason ? transition_reason : "normal");
        for (size_t index = 0; index < admitted; ++index)
            emit_event(g_output, &g_events[index], g_frame_number);
        g_last_serialized_frame = g_frame_number;
        /* One flush per bounded group (and whenever the stream reports an
         * error) instead of one forced write() per guest frame. */
        if (g_window_frame_number % DFU_PERF_RENDER_GRAPH_FLUSH_FRAMES == 0u) {
            if (fflush(g_output) != 0)
                output_failure("frame");
        } else if (ferror(g_output)) {
            output_failure("frame");
        }
    }
    pthread_mutex_unlock(&g_output_lock);
    reset_frame_events();
}

void dfu_perf_render_graph_frame_end(void)
{
    int was_active;
    int marker_present;

    if (!dfu_perf_render_graph_enabled())
        return;
    ++g_frame_number;
    marker_present = runtime_window_marker_present();
    ++g_window_marker_polls;
    was_active = g_window_active;
    if (!was_active) {
        reset_frame_events();
        if (marker_present)
            begin_window();
        g_last_snapshot.frame_number = g_frame_number;
        g_last_snapshot.draws_seen = 0;
        g_last_snapshot.events_recorded = 0;
        g_last_snapshot.events_dropped = 0;
        g_last_snapshot.blits_seen = 0;
        update_window_snapshot();
        return;
    }

    write_frame_record(marker_present ? "normal" :
                                             "runtime_marker_disabled_after_frame");
    /* Sample the managed resolution contract only after a complete guest
     * frame has been recorded.  This keeps the receipt post-apply and inside
     * the operator-selected scene window without taking the output lock from
     * the profile callback. */
    dfu_perf_terrain_profile_note_resolution_frame();
    if (!marker_present) {
        end_window("runtime_marker_disabled",
                   g_window_frame_count > 0 &&
                       g_window_complete_frames == g_window_frame_count &&
                       g_window_overflow_events == 0);
    } else {
        update_window_snapshot();
    }
}

void dfu_perf_render_graph_test_enable(int enabled)
{
    (void)dfu_perf_render_graph_enabled();
    g_test_override = enabled != 0;
}

void dfu_perf_render_graph_test_reset(void)
{
    (void)dfu_perf_render_graph_enabled();
    g_frame_number = 0;
    g_draws_seen = 0;
    g_blits_seen = 0;
    g_events_dropped = 0;
    g_sequence = 0;
    g_event_count = 0;
    g_window_active = 0;
    g_window_id = 0;
    g_window_frame_number = 0;
    g_window_frame_count = 0;
    g_window_complete_frames = 0;
    g_window_overflow_events = 0;
    g_window_overflow_frames = 0;
    g_window_marker_polls = 0;
    g_window_start_count = 0;
    g_window_end_count = 0;
    g_window_first_frame = 0;
    g_window_last_frame = 0;
    g_window_first_complete_frame = 0;
    g_window_last_complete_frame = 0;
    g_window_first_complete_valid = 0;
    g_window_last_complete_valid = 0;
    g_bytes_reserved = 0;
    g_rate_window_ns = 0;
    g_rate_window_bytes = 0;
    g_budget_dropped = 0;
    g_test_window_override = 0;
    g_draw_framebuffer = 0;
    g_read_framebuffer = 0;
    g_bound_renderbuffer = 0;
    g_current_program = 0;
    g_active_texture_unit = 0;
    memset(g_framebuffers, 0, sizeof(g_framebuffers));
    memset(g_textures, 0, sizeof(g_textures));
    memset(g_renderbuffers, 0, sizeof(g_renderbuffers));
    memset(g_texture_2d, 0, sizeof(g_texture_2d));
    memset(g_texture_3d, 0, sizeof(g_texture_3d));
    memset(g_texture_2d_array, 0, sizeof(g_texture_2d_array));
    memset(g_viewport, 0, sizeof(g_viewport));
    g_viewport_valid = 0;
    g_blend_enabled = -1;
    g_depth_test_enabled = -1;
    g_depth_write_enabled = -1;
    g_cull_enabled = -1;
    g_blend_src_rgb = 0;
    g_blend_dst_rgb = 0;
    g_blend_src_alpha = 0;
    g_blend_dst_alpha = 0;
    g_cull_face = 0;
    g_front_face = 0;
    g_framebuffers[0].id = 0;
    g_framebuffer_count = 1;
    g_texture_count = 0;
    g_renderbuffer_count = 0;
    memset(&g_terrain_atlas_selected_receipt, 0,
           sizeof(g_terrain_atlas_selected_receipt));
    memset(&g_terrain_atlas_arm_receipt, 0,
           sizeof(g_terrain_atlas_arm_receipt));
    memset(&g_terrain_atlas_setting_receipt, 0,
           sizeof(g_terrain_atlas_setting_receipt));
    memset(&g_phase51_selected_receipt, 0,
           sizeof(g_phase51_selected_receipt));
    memset(&g_phase51_arm_receipt, 0, sizeof(g_phase51_arm_receipt));
    memset(&g_phase51_effect_receipt, 0, sizeof(g_phase51_effect_receipt));
    memset(&g_resolution_receipt, 0, sizeof(g_resolution_receipt));
    memset(&g_render_target_receipt, 0, sizeof(g_render_target_receipt));
    memset(&g_last_snapshot, 0, sizeof(g_last_snapshot));
    update_window_snapshot();
}

void dfu_perf_render_graph_test_set_window_marker(int enabled)
{
    (void)dfu_perf_render_graph_enabled();
    g_test_window_override = enabled < 0 ? -1 : (enabled != 0);
}

void dfu_perf_render_graph_test_snapshot(dfu_perf_render_graph_snapshot *out)
{
    if (!out)
        return;
    *out = g_last_snapshot;
}
