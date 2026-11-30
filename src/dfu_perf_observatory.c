/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_perf_observatory.h"
#include "dfu_frame_trace.h"
#include "dfu_perf_render_graph.h"

#include <dlfcn.h>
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

#define DFU_PERF_MAX_CONTEXTS 8u
#define DFU_PERF_MAX_TEXTURE_UNITS 16u
#define DFU_PERF_TEXTURE_TARGETS 5u
#define DFU_PERF_BUFFER_TARGETS 8u
#define DFU_PERF_CAPABILITIES 8u
#define DFU_PERF_MAX_TEXTURE_RECORDS 4096u
#define DFU_PERF_MAX_TEXTURE_LEVELS 16u
#define DFU_PERF_MAX_SHADER_RECORDS 512u
#define DFU_PERF_MAX_PROGRAM_RECORDS 512u
#define DFU_PERF_MAX_SHADER_SOURCE (1024u * 1024u)
#define GL_POINTS 0x0000u
#define GL_LINES 0x0001u
#define GL_LINE_LOOP 0x0002u
#define GL_LINE_STRIP 0x0003u
#define GL_TRIANGLES 0x0004u
#define GL_TRIANGLE_STRIP 0x0005u
#define GL_TRIANGLE_FAN 0x0006u
#define GL_TEXTURE0 0x84C0u
#define GL_TEXTURE_2D 0x0DE1u
#define GL_TEXTURE_3D 0x806Fu
#define GL_TEXTURE_CUBE_MAP 0x8513u
#define GL_TEXTURE_2D_ARRAY 0x8C1Au
#define GL_TEXTURE_EXTERNAL_OES 0x8D65u
#define GL_ARRAY_BUFFER 0x8892u
#define GL_ELEMENT_ARRAY_BUFFER 0x8893u
#define GL_PIXEL_PACK_BUFFER 0x88EBu
#define GL_PIXEL_UNPACK_BUFFER 0x88ECu
#define GL_UNIFORM_BUFFER 0x8A11u
#define GL_COPY_READ_BUFFER 0x8F36u
#define GL_COPY_WRITE_BUFFER 0x8F37u
#define GL_TRANSFORM_FEEDBACK_BUFFER 0x8C8Eu
#define GL_FRAMEBUFFER 0x8D40u
#define GL_DRAW_FRAMEBUFFER 0x8CA9u
#define GL_READ_FRAMEBUFFER 0x8CA8u
#define GL_BLEND 0x0BE2u
#define GL_DEPTH_TEST 0x0B71u
#define GL_CULL_FACE 0x0B44u
#define GL_SCISSOR_TEST 0x0C11u
#define GL_STENCIL_TEST 0x0B90u
#define GL_DITHER 0x0BD0u
#define GL_SAMPLE_ALPHA_TO_COVERAGE 0x809Eu
#define GL_SAMPLE_COVERAGE 0x80A0u

#define GL_BYTE 0x1400u
#define GL_UNSIGNED_BYTE 0x1401u
#define GL_SHORT 0x1402u
#define GL_UNSIGNED_SHORT 0x1403u
#define GL_INT 0x1404u
#define GL_UNSIGNED_INT 0x1405u
#define GL_FLOAT 0x1406u
#define GL_HALF_FLOAT 0x140Bu
#define GL_HALF_FLOAT_OES 0x8D61u
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033u
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034u
#define GL_UNSIGNED_SHORT_5_6_5 0x8363u
#define GL_UNSIGNED_INT_2_10_10_10_REV 0x8368u
#define GL_UNSIGNED_INT_10F_11F_11F_REV 0x8C3Bu
#define GL_UNSIGNED_INT_5_9_9_9_REV 0x8C3Eu
#define GL_UNSIGNED_INT_24_8 0x84FAu
#define GL_FLOAT_32_UNSIGNED_INT_24_8_REV 0x8DADu

#define GL_ALPHA 0x1906u
#define GL_RGB 0x1907u
#define GL_RGBA 0x1908u
#define GL_LUMINANCE 0x1909u
#define GL_LUMINANCE_ALPHA 0x190Au
#define GL_RED 0x1903u
#define GL_RG 0x8227u
#define GL_RED_INTEGER 0x8D94u
#define GL_RG_INTEGER 0x8228u
#define GL_RGB_INTEGER 0x8D98u
#define GL_RGBA_INTEGER 0x8D99u

#define GL_R8 0x8229u
#define GL_RG8 0x822Bu
#define GL_RGB8 0x8051u
#define GL_RGBA8 0x8058u
#define GL_SRGB8 0x8C41u
#define GL_SRGB8_ALPHA8 0x8C43u
#define GL_RGB565 0x8D62u
#define GL_RGBA4 0x8056u
#define GL_RGB5_A1 0x8057u
#define GL_R16F 0x822Du
#define GL_RG16F 0x822Fu
#define GL_RGB16F 0x881Bu
#define GL_RGBA16F 0x881Au
#define GL_R32F 0x822Eu
#define GL_RG32F 0x8230u
#define GL_RGB32F 0x8815u
#define GL_RGBA32F 0x8814u
#define GL_R8I 0x8231u
#define GL_R8UI 0x8232u
#define GL_RG8I 0x8237u
#define GL_RG8UI 0x8238u
#define GL_RGB8I 0x8D8Fu
#define GL_RGB8UI 0x8D7Du
#define GL_RGBA8I 0x8D8Eu
#define GL_RGBA8UI 0x8D7Cu
#define GL_R16I 0x8233u
#define GL_R16UI 0x8234u
#define GL_RG16I 0x8239u
#define GL_RG16UI 0x823Au
#define GL_RGB16I 0x8D89u
#define GL_RGB16UI 0x8D77u
#define GL_RGBA16I 0x8D88u
#define GL_RGBA16UI 0x8D76u
#define GL_R32I 0x8235u
#define GL_R32UI 0x8236u
#define GL_RG32I 0x823Bu
#define GL_RG32UI 0x823Cu
#define GL_RGB32I 0x8D83u
#define GL_RGB32UI 0x8D71u
#define GL_RGBA32I 0x8D82u
#define GL_RGBA32UI 0x8D70u
#define GL_RGB10_A2 0x8059u
#define GL_RGB10_A2UI 0x906Fu
#define GL_R11F_G11F_B10F 0x8C3Au
#define GL_RGB9_E5 0x8C3Du
#define GL_DEPTH_COMPONENT16 0x81A5u
#define GL_DEPTH_COMPONENT24 0x81A6u
#define GL_DEPTH_COMPONENT32F 0x8CACu
#define GL_DEPTH24_STENCIL8 0x88F0u
#define GL_DEPTH32F_STENCIL8 0x8CADu
#define GL_STENCIL_INDEX8 0x8D48u

#define GL_VENDOR 0x1F00u
#define GL_RENDERER 0x1F01u
#define GL_VERSION 0x1F02u
#define GL_EXTENSIONS 0x1F03u
#define GL_SHADING_LANGUAGE_VERSION 0x8B8Cu
#define GL_NUM_EXTENSIONS 0x821Du
#define GL_MAX_TEXTURE_SIZE 0x0D33u
#define GL_MAX_TEXTURE_IMAGE_UNITS 0x8872u
#define GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS 0x8B4Du
#define GL_MAX_RENDERBUFFER_SIZE 0x84E8u
#define GL_MAX_SAMPLES 0x8D57u
#define GL_SAMPLE_BUFFERS 0x80A8u
#define GL_SAMPLES 0x80A9u
#define GL_MAX_COLOR_ATTACHMENTS 0x8CDFu
#define GL_MAX_DRAW_BUFFERS 0x8824u
#define GL_VIEWPORT 0x0BA2u
#define GL_NUM_COMPRESSED_TEXTURE_FORMATS 0x86A2u
#define GL_COMPRESSED_TEXTURE_FORMATS 0x86A3u
#define GL_TIME_ELAPSED_EXT 0x88BFu
#define GL_QUERY_RESULT_EXT 0x8866u
#define GL_QUERY_RESULT_AVAILABLE_EXT 0x8867u
#define GL_GPU_DISJOINT_EXT 0x8FBBu
#define GL_NO_ERROR 0u
#define GL_CURRENT_QUERY 0x8865u

typedef struct dfu_perf_texture_record {
    unsigned id;
    unsigned target;
    unsigned internal_format;
    unsigned source_format;
    unsigned source_type;
    int width;
    int height;
    int depth;
    int compressed;
    int deleted;
    int mip_levels;
    uint64_t level_bytes[DFU_PERF_MAX_TEXTURE_LEVELS];
    uint64_t estimated_bytes;
    uint64_t bind_count;
    uint64_t upload_count;
    uint64_t update_count;
    uint64_t mipmap_count;
    uint64_t last_frame_touched;
} dfu_perf_texture_record;

typedef struct dfu_perf_shader_record {
    unsigned id;
    unsigned type;
    uint64_t source_hash;
    size_t source_length;
    uint64_t compile_ns;
    uint64_t compile_count;
    int deleted;
} dfu_perf_shader_record;

typedef struct dfu_perf_program_record {
    unsigned id;
    unsigned vertex_shader;
    unsigned fragment_shader;
    uint64_t vertex_hash;
    uint64_t fragment_hash;
    uint64_t link_ns;
    uint64_t link_count;
    uint64_t lifetime_use_count;
    uint64_t lifetime_draw_count;
    int deleted;
} dfu_perf_program_record;

typedef struct dfu_perf_context_state {
    int in_use;
    void *key;
    dfu_perf_frame_counters frame;
    unsigned current_program;
    int current_program_valid;
    dfu_perf_program_frame *current_program_bucket;
    unsigned active_texture;
    int active_texture_valid;
    unsigned bound_textures[DFU_PERF_MAX_TEXTURE_UNITS]
                           [DFU_PERF_TEXTURE_TARGETS];
    unsigned char bound_texture_valid[DFU_PERF_MAX_TEXTURE_UNITS]
                                      [DFU_PERF_TEXTURE_TARGETS];
    unsigned bound_buffers[DFU_PERF_BUFFER_TARGETS];
    unsigned char bound_buffer_valid[DFU_PERF_BUFFER_TARGETS];
    unsigned draw_framebuffer;
    unsigned read_framebuffer;
    int draw_framebuffer_valid;
    int read_framebuffer_valid;
    int viewport[4];
    int viewport_valid;
    int scissor[4];
    int scissor_valid;
    unsigned char cap_value[DFU_PERF_CAPABILITIES];
    unsigned char cap_valid[DFU_PERF_CAPABILITIES];
    unsigned blend_src_rgb;
    unsigned blend_dst_rgb;
    unsigned blend_src_alpha;
    unsigned blend_dst_alpha;
    int blend_func_valid;
    unsigned blend_equation_rgb;
    unsigned blend_equation_alpha;
    int blend_equation_valid;
    unsigned char depth_mask;
    int depth_mask_valid;
    unsigned depth_func;
    int depth_func_valid;
    unsigned cull_face;
    int cull_face_valid;
    unsigned front_face;
    int front_face_valid;
    unsigned unique_program_ids[DFU_PERF_MAX_PROGRAMS_PER_FRAME];
    size_t unique_program_count;
    unsigned unique_texture_ids[DFU_PERF_MAX_TEXTURES_PER_FRAME];
    size_t unique_texture_count;
} dfu_perf_context_state;

typedef void (*gl_get_integerv_fn)(unsigned, int *);
typedef const unsigned char *(*gl_get_string_fn)(unsigned);
typedef const unsigned char *(*gl_get_string_i_fn)(unsigned, unsigned);
typedef void (*gl_gen_queries_fn)(int, unsigned *);
typedef void (*gl_delete_queries_fn)(int, const unsigned *);
typedef void (*gl_begin_query_fn)(unsigned, unsigned);
typedef void (*gl_end_query_fn)(unsigned);
typedef void (*gl_get_query_object_uiv_fn)(unsigned, unsigned, unsigned *);
typedef void (*gl_get_query_object_ui64v_fn)(unsigned, unsigned, uint64_t *);
typedef unsigned (*gl_get_error_fn)(void);

static pthread_once_t g_init_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_state_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_live_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_enabled;
static int g_gpu_timing_requested;
static int g_output_failed;
static int g_first_frame_receipt;
static int g_wrapper_direct_receipt;
static int g_wrapper_proc_receipt;
static int g_first_draw_receipt;
static int g_first_program_receipt;
static int g_first_texture_receipt;
static int g_first_framebuffer_receipt;
static int g_first_shader_source_receipt;
static FILE *g_log;
static char g_log_path[PATH_MAX];
static char g_activation_source[16];
static char g_capture_marker[PATH_MAX];
static char g_init_cwd[PATH_MAX];
static uint64_t g_frame_number;
static uint64_t g_log_frame_records; /* g_log_lock; not a live worker snapshot. */
static uint64_t g_previous_swap_entry_ns;
static int g_capabilities_emitted;
static int g_texture_inventory_emitted;
static dfu_perf_context_state g_contexts[DFU_PERF_MAX_CONTEXTS];
static _Thread_local dfu_perf_context_state *g_current_context;
static dfu_perf_frame_counters g_completed_frame;
static int g_completed_frame_valid;
static dfu_perf_live_frame_snapshot g_live_frame;
static int g_guest_frame_open;
static volatile int g_dashboard_visible;
static dfu_perf_texture_record g_textures[DFU_PERF_MAX_TEXTURE_RECORDS];
static dfu_perf_shader_record g_shaders[DFU_PERF_MAX_SHADER_RECORDS];
static dfu_perf_program_record g_programs[DFU_PERF_MAX_PROGRAM_RECORDS];
static unsigned g_touched_textures[DFU_PERF_MAX_TEXTURES_PER_FRAME];
static size_t g_touched_texture_count;
static uint64_t g_touched_texture_overflow;

static int g_gpu_timer_supported;
static int g_gpu_timer_functions_ready;
static dfu_perf_gpu_timer_state g_gpu_timer_state;
static pthread_mutex_t g_gpu_lock = PTHREAD_MUTEX_INITIALIZER;
static void *(*g_gpu_current_context)(void);
static void *g_gpu_owner_context, *g_gpu_owner_logical;
/* A context whose query allocation was incomplete is remembered separately:
 * it is not an owner (no getter is pinned, no GL calls are issued for it) and
 * glGenQueries is never retried on it. */
static void *g_gpu_unavailable_context, *g_gpu_unavailable_logical;
static pthread_t g_gpu_owner_thread;
static gl_get_integerv_fn g_gl_get_integerv;
static gl_gen_queries_fn g_gl_gen_queries;
static gl_delete_queries_fn g_gl_delete_queries;
static gl_begin_query_fn g_gl_begin_query;
static gl_end_query_fn g_gl_end_query;
static gl_get_query_object_uiv_fn g_gl_get_query_object_uiv;
static gl_get_query_object_ui64v_fn g_gl_get_query_object_ui64v;
static gl_get_error_fn g_gl_get_error;
static dfu_perf_egl_get_proc_address_fn g_egl_get_proc_address;
/* Injected-query hygiene. The timer may not leave its own GL errors for the
 * guest to read, and may not nest a query inside a guest query. */
static uint64_t g_gpu_query_gl_errors;
static uint64_t g_gpu_guest_error_skips;
static uint64_t g_gpu_guest_query_skips;
static int g_gpu_guest_query_probe_unsupported;

typedef struct dfu_perf_gpu_timer_event {
    uint64_t frame;
    uint64_t elapsed_ns;
    int disjoint;
} dfu_perf_gpu_timer_event;

static dfu_perf_gpu_timer_event g_gpu_timer_events[DFU_PERF_GPU_QUERY_RING];
static size_t g_gpu_timer_event_count;

/* Per-call GL accounting (shader source/compile, program link, renderbuffer
 * storage) happens while the guest's GL call is on the stack. Serializing a
 * JSONL record there put a locked write() inside the driver call, so those
 * records are queued in bounded fixed storage and emitted at the guest frame
 * boundary (dfu_perf_observatory_note_swap) or at teardown. */
#define DFU_PERF_EVENT_QUEUE 64u

typedef enum dfu_perf_queued_kind {
    DFU_PERF_QUEUE_RENDERBUFFER_STORAGE = 0,
    DFU_PERF_QUEUE_SHADER_SOURCE,
    DFU_PERF_QUEUE_SHADER_COMPILE,
    DFU_PERF_QUEUE_PROGRAM_LINK
} dfu_perf_queued_kind;

typedef struct dfu_perf_queued_event {
    unsigned kind;
    uint64_t monotonic_ns;
    uint64_t frame;
    uint64_t duration_ns;
    uint64_t source_hash;
    uint64_t secondary_hash;
    unsigned primary_id;
    unsigned secondary_id;
    unsigned property_a;
    unsigned property_b;
    int coordinate_a;
    int coordinate_b;
    int coordinate_c;
    size_t source_length;
    int captured;
} dfu_perf_queued_event;

static dfu_perf_queued_event g_event_queue[DFU_PERF_EVENT_QUEUE];
static size_t g_event_queue_count; /* g_log_lock */
static uint64_t g_event_queue_overflow; /* g_log_lock */

static void ensure_gpu_timer_queries(void);
static void reset_all_context_frames(void);
static void flush_event_queue_locked(void);

static int gpu_owner_current(void)
{
    return g_gpu_owner_context && g_gpu_current_context &&
        pthread_equal(pthread_self(), g_gpu_owner_thread) &&
        g_gpu_current_context() == g_gpu_owner_context;
}

static void forget_gpu_owner(void)
{
    memset(&g_gpu_timer_state, 0, sizeof(g_gpu_timer_state));
    g_gpu_timer_supported = 0;
    g_gpu_owner_context = g_gpu_owner_logical = NULL;
    g_gpu_unavailable_context = g_gpu_unavailable_logical = NULL;
    g_gpu_timer_event_count = 0;
}

/* glGetError() consumes one pending error, so it is called only at the single
 * injection point of a frame and never while the guest may still be told
 * about its own error. A clear queue means our query calls cannot be blamed
 * for anything the guest reads afterwards. */
static int gpu_error_queue_clear(void)
{
    if (!g_gl_get_error)
        return 0;
    return g_gl_get_error() == GL_NO_ERROR;
}

static void gpu_drain_injected_errors(void)
{
    if (!g_gl_get_error)
        return;
    for (unsigned index = 0; index < 4u; ++index) {
        if (g_gl_get_error() == GL_NO_ERROR)
            return;
        ++g_gpu_query_gl_errors;
    }
}

/* A guest query already in flight makes glBeginQuery(GL_TIME_ELAPSED_EXT)
 * invalid; skip injection instead of fighting it. */
static int gpu_guest_query_active(void)
{
    int current = 0;

    if (!g_gl_get_integerv || g_gpu_guest_query_probe_unsupported)
        return 0;
    g_gl_get_integerv(GL_CURRENT_QUERY, &current);
    if (!gpu_error_queue_clear()) {
        g_gpu_guest_query_probe_unsupported = 1;
        return 1;
    }
    return current != 0;
}

void dfu_perf_observatory_set_current_context_getter(void *(*getter)(void))
{
    pthread_mutex_lock(&g_gpu_lock);
    /* Never replace a live owner's provider callback. Provider handles are
     * retained through all possible users, as in the existing graphics path. */
    if (!g_gpu_owner_context || getter == g_gpu_current_context)
        g_gpu_current_context = getter;
    pthread_mutex_unlock(&g_gpu_lock);
}

void dfu_perf_observatory_release_current_queries(void)
{
    if (!g_gpu_timing_requested)
        return;
    pthread_mutex_lock(&g_gpu_lock);
    if (gpu_owner_current()) {
        if (g_gpu_timer_state.active)
            g_gl_end_query(GL_TIME_ELAPSED_EXT);
        unsigned ids[DFU_PERF_GPU_QUERY_RING];
        int count = 0;
        for (size_t i = 0; i < DFU_PERF_GPU_QUERY_RING; ++i)
            if (g_gpu_timer_state.query_ids[i])
                ids[count++] = g_gpu_timer_state.query_ids[i];
        if (count)
            g_gl_delete_queries(count, ids);
        forget_gpu_owner();
    }
    pthread_mutex_unlock(&g_gpu_lock);
}

static int observatory_accounting_active(void)
{
    return g_enabled || __atomic_load_n(&g_dashboard_visible,
                                         __ATOMIC_RELAXED) != 0;
}

static uint64_t monotonic_ns(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

static void queue_event(const dfu_perf_queued_event *event)
{
    if (!event)
        return;
    pthread_mutex_lock(&g_log_lock);
    if (!g_log || !g_enabled) {
        pthread_mutex_unlock(&g_log_lock);
        return;
    }
    if (g_event_queue_count >= DFU_PERF_EVENT_QUEUE) {
        ++g_event_queue_overflow;
        pthread_mutex_unlock(&g_log_lock);
        return;
    }
    g_event_queue[g_event_queue_count++] = *event;
    pthread_mutex_unlock(&g_log_lock);
}

static void flush_event_queue_locked(void)
{
    for (size_t index = 0; index < g_event_queue_count; ++index) {
        const dfu_perf_queued_event *event = &g_event_queue[index];

        switch ((dfu_perf_queued_kind)event->kind) {
        case DFU_PERF_QUEUE_RENDERBUFFER_STORAGE:
            (void)fprintf(
                g_log,
                "{\"schema\":\"dfu_perf_v1\",\"event\":\"renderbuffer_storage\","
                "\"monotonic_ns\":%" PRIu64 ",\"frame\":%" PRIu64
                ",\"framebuffer\":%u,\"width\":%d,\"height\":%d,"
                "\"samples\":%d,\"internal_format\":%u}\n",
                event->monotonic_ns, event->frame, event->primary_id,
                event->coordinate_a, event->coordinate_b, event->coordinate_c,
                event->property_a);
            break;
        case DFU_PERF_QUEUE_SHADER_SOURCE:
            (void)fprintf(g_log,
                          "{\"schema\":\"dfu_perf_v1\",\"event\":\"shader_source\","
                          "\"monotonic_ns\":%" PRIu64 ",\"shader\":%u,"
                          "\"type\":%u,\"hash_algorithm\":\"fnv1a64\","
                          "\"source_hash\":\"%016" PRIx64 "\","
                          "\"source_length\":%zu,\"captured\":%s,"
                          "\"source_persisted\":false}\n",
                          event->monotonic_ns, event->primary_id,
                          event->property_a, event->source_hash,
                          event->source_length,
                          event->captured ? "true" : "false");
            break;
        case DFU_PERF_QUEUE_SHADER_COMPILE:
            (void)fprintf(g_log,
                          "{\"schema\":\"dfu_perf_v1\",\"event\":\"shader_compile\","
                          "\"monotonic_ns\":%" PRIu64 ",\"shader\":%u,"
                          "\"duration_ns\":%" PRIu64 "}\n",
                          event->monotonic_ns, event->primary_id,
                          event->duration_ns);
            break;
        case DFU_PERF_QUEUE_PROGRAM_LINK:
            (void)fprintf(g_log,
                          "{\"schema\":\"dfu_perf_v1\",\"event\":\"program_link\","
                          "\"monotonic_ns\":%" PRIu64 ",\"program\":%u,"
                          "\"duration_ns\":%" PRIu64 ",\"vertex_shader\":%u,"
                          "\"fragment_shader\":%u,\"vertex_hash\":\"%016" PRIx64
                          "\",\"fragment_hash\":\"%016" PRIx64 "\"}\n",
                          event->monotonic_ns, event->primary_id,
                          event->duration_ns, event->secondary_id,
                          event->property_a, event->source_hash,
                          event->secondary_hash);
            break;
        default:
            break;
        }
    }
    if (g_event_queue_overflow) {
        (void)fprintf(g_log,
                      "{\"schema\":\"dfu_perf_v1\",\"event\":\"event_queue_"
                      "overflow\",\"monotonic_ns\":%" PRIu64
                      ",\"dropped\":%" PRIu64 "}\n",
                      monotonic_ns(), g_event_queue_overflow);
        g_event_queue_overflow = 0;
    }
    g_event_queue_count = 0;
}

void dfu_perf_gpu_timer_state_init(dfu_perf_gpu_timer_state *state,
                                   const unsigned *query_ids, int supported)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    if (query_ids)
        memcpy(state->query_ids, query_ids, sizeof(state->query_ids));
    state->supported = supported != 0;
}

void dfu_perf_gpu_timer_state_reset(dfu_perf_gpu_timer_state *state)
{
    unsigned query_ids[DFU_PERF_GPU_QUERY_RING];
    int supported;

    if (!state)
        return;
    memcpy(query_ids, state->query_ids, sizeof(query_ids));
    supported = state->supported;
    dfu_perf_gpu_timer_state_init(state, query_ids, supported);
}

int dfu_perf_gpu_timer_state_begin(dfu_perf_gpu_timer_state *state,
                                   uint64_t frame)
{
    unsigned mask;

    if (!state || !state->supported || state->active)
        return 0;
    mask = UINT32_C(1) << (unsigned)state->next;
    if (!state->query_ids[state->next] || (state->pending_mask & mask) != 0u)
        return 0;
    state->active_slot = state->next;
    state->active_frame = frame;
    state->active = 1;
    return 1;
}

int dfu_perf_gpu_timer_state_end(dfu_perf_gpu_timer_state *state)
{
    unsigned mask;

    if (!state || !state->active)
        return 0;
    state->query_frames[state->active_slot] = state->active_frame;
    mask = UINT32_C(1) << (unsigned)state->active_slot;
    state->pending_mask |= mask;
    state->active = 0;
    state->next = (state->active_slot + 1u) % DFU_PERF_GPU_QUERY_RING;
    return 1;
}

int dfu_perf_gpu_timer_state_poll(dfu_perf_gpu_timer_state *state,
                                  size_t slot, int available, int disjoint,
                                  uint64_t elapsed_ns)
{
    unsigned mask;

    if (!state || slot >= DFU_PERF_GPU_QUERY_RING)
        return 0;
    mask = UINT32_C(1) << (unsigned)slot;
    if ((state->pending_mask & mask) == 0u || !available)
        return 0;
    state->pending_mask &= ~mask;
    state->latest_disjoint = disjoint != 0;
    if (disjoint) {
        state->latest_valid = 0;
        state->latest_time_ns = 0;
    } else {
        state->latest_valid = 1;
        state->latest_time_ns = elapsed_ns;
        state->latest_frame = state->query_frames[slot];
    }
    return 1;
}

static int truthy(const char *value)
{
    return value && (strcmp(value, "1") == 0 ||
                     strcmp(value, "true") == 0 ||
                     strcmp(value, "yes") == 0 ||
                     strcmp(value, "on") == 0);
}

static int readable_marker(const char *path)
{
    return path && access(path, R_OK) == 0;
}

static int canonical_marker(char *destination, size_t capacity,
                            const char *filename)
{
    const char *runtime = getenv("DFU_RUNTIME_DIR");
    int written;

    if (!destination || !capacity || !filename || !runtime ||
        runtime[0] != '/') {
        if (destination && capacity)
            destination[0] = '\0';
        return 0;
    }
    written = snprintf(destination, capacity, "%s/config/%s", runtime,
                       filename);
    if (written <= 0 || written >= (int)capacity) {
        destination[0] = '\0';
        return 0;
    }
    return 1;
}

static int ensure_parent_directory(const char *path, int *error_number)
{
    char parent[PATH_MAX];
    char *separator;

    if (snprintf(parent, sizeof(parent), "%s", path ? path : "") >=
        (int)sizeof(parent)) {
        if (error_number)
            *error_number = ENAMETOOLONG;
        return 0;
    }
    separator = strrchr(parent, '/');
    if (!separator || separator == parent) {
        if (error_number)
            *error_number = 0;
        return 1;
    }
    *separator = '\0';
    if (mkdir(parent, 0700) == 0 || errno == EEXIST) {
        if (error_number)
            *error_number = 0;
        return 1;
    }
    if (error_number)
        *error_number = errno;
    return 0;
}

static void report_output_failure(const char *operation)
{
    int failure_errno = errno;
    if (!g_output_failed) {
        g_output_failed = 1;
        (void)fprintf(stderr,
                      "PERF_OBSERVATORY_OUTPUT_FAILURE path=%s operation=%s errno=%d\n",
                      g_log_path[0] ? g_log_path : "UNSET",
                      operation ? operation : "unknown", failure_errno);
    }
}

static int flush_log(const char *operation)
{
    if (!g_log)
        return 0;
    if (fflush(g_log) != 0 || ferror(g_log)) {
        report_output_failure(operation);
        return 0;
    }
    return 1;
}

static void json_string(FILE *output, const char *text);

static void emit_receipt_once(int *flag, const char *receipt,
                              const char *detail_key,
                              const char *detail_value)
{
    if (!flag || !receipt ||
        !__sync_bool_compare_and_swap(flag, 0, 1))
        return;
    if (detail_key && detail_value)
        (void)fprintf(stderr, "%s %s=%s\n", receipt, detail_key,
                      detail_value);
    else
        (void)fprintf(stderr, "%s\n", receipt);
    pthread_mutex_lock(&g_log_lock);
    if (g_log) {
        fputs("{\"schema\":\"dfu_perf_v1\",\"event\":\"receipt\",\"name\":",
              g_log);
        json_string(g_log, receipt);
        if (detail_key && detail_value) {
            fputs(",\"detail_key\":", g_log);
            json_string(g_log, detail_key);
            fputs(",\"detail_value\":", g_log);
            json_string(g_log, detail_value);
        }
        (void)fprintf(g_log, ",\"monotonic_ns\":%" PRIu64 "}\n",
                      monotonic_ns());
        (void)flush_log("receipt");
    }
    pthread_mutex_unlock(&g_log_lock);
}

void dfu_perf_observatory_note_wrapper_route(const char *route)
{
    if (!dfu_perf_observatory_enabled())
        return;
    if (route && strcmp(route, "eglGetProcAddress") == 0)
        emit_receipt_once(&g_wrapper_proc_receipt,
                          "PERF_GL_WRAPPER_ACTIVE", "route", route);
    else
        emit_receipt_once(&g_wrapper_direct_receipt,
                          "PERF_GL_WRAPPER_ACTIVE", "route",
                          route ? route : "direct");
}

static void json_string(FILE *output, const char *text)
{
    const unsigned char *cursor = (const unsigned char *)(text ? text : "");

    fputc('"', output);
    while (*cursor) {
        switch (*cursor) {
        case '"': fputs("\\\"", output); break;
        case '\\': fputs("\\\\", output); break;
        case '\b': fputs("\\b", output); break;
        case '\f': fputs("\\f", output); break;
        case '\n': fputs("\\n", output); break;
        case '\r': fputs("\\r", output); break;
        case '\t': fputs("\\t", output); break;
        default:
            if (*cursor < 0x20u)
                (void)fprintf(output, "\\u%04x", (unsigned)*cursor);
            else
                fputc((int)*cursor, output);
            break;
        }
        ++cursor;
    }
    fputc('"', output);
}

static void shutdown_observatory(void)
{
    /* Exit is not proof that any guest GL context is current here. */
    dfu_perf_observatory_release_current_queries();
    dfu_perf_observatory_finish_output();
}

void dfu_perf_observatory_finish_output(void)
{
    pthread_mutex_lock(&g_log_lock);
    if (g_log) {
        flush_event_queue_locked();
        (void)fprintf(g_log,
                      "{\"schema\":\"dfu_perf_v1\",\"event\":\"session_end\","
                      "\"monotonic_ns\":%" PRIu64 ",\"frames\":%" PRIu64
                      ",\"frames_scope\":\"serialized-records\",\"output_only\":true}\n",
                      monotonic_ns(), g_log_frame_records);
        if (fclose(g_log) != 0)
            report_output_failure("close");
        g_log = NULL;
    }
    pthread_mutex_unlock(&g_log_lock);
}

static void init_observatory(void)
{
    const char *capture = getenv("DFU_PERF_CAPTURE");
    const char *path;
    char gpu_marker[PATH_MAX];
    int marker_exists;
    int mkdir_errno = 0;
    int open_errno = 0;
    int mkdir_ok;

    (void)canonical_marker(g_capture_marker, sizeof(g_capture_marker),
                           "phase47-perf-capture.enabled");
    marker_exists = readable_marker(g_capture_marker);
    int memory_only = truthy(getenv("DFU_PERF_MEMORY_ONLY"));
    g_enabled = truthy(capture) || marker_exists || memory_only;
    g_guest_frame_open = 1;
    if (!g_enabled)
        return;
    (void)snprintf(g_activation_source, sizeof(g_activation_source), "%s",
                   memory_only ? "memory-only" : (truthy(capture) ? "env" : "marker"));
    if (!getcwd(g_init_cwd, sizeof(g_init_cwd)))
        (void)snprintf(g_init_cwd, sizeof(g_init_cwd), "UNAVAILABLE");
    (void)fprintf(stderr,
                  "PERF_OBSERVATORY_ACTIVATION enabled=1 source=%s cwd=%s marker=%s exists=%d\n",
                  g_activation_source, g_init_cwd,
                  g_capture_marker[0] ? g_capture_marker : "UNAVAILABLE",
                  marker_exists);
    (void)canonical_marker(gpu_marker, sizeof(gpu_marker),
                           "phase47-perf-gpu-timing.enabled");
    g_gpu_timing_requested = truthy(getenv("DFU_PERF_GPU_TIMING")) ||
                             readable_marker(gpu_marker);
    if (memory_only) {
        /* Retain existing fixed counters/query validation but do
         * not open the formal per-frame JSONL or shader sinks. Native trace
         * receives bounded query results and exports only at process exit. */
        fprintf(stderr, "PERF_OBSERVATORY_OUTPUT memory_only=1 file_sink=disabled gpu_requested=%d\n",
                g_gpu_timing_requested);
        return;
    }
    path = getenv("DFU_PERF_CAPTURE_FILE");
    if (!path || !*path)
        path = "/tmp/dfu-phase47/frames.jsonl";
    mkdir_ok = ensure_parent_directory(path, &mkdir_errno);
    if (snprintf(g_log_path, sizeof(g_log_path), "%s", path) <
        (int)sizeof(g_log_path)) {
        int fd = open(g_log_path,
                      O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                      0600);
        if (fd >= 0) {
            g_log = fdopen(fd, "w");
            if (!g_log) {
                int saved_errno = errno;
                close(fd);
                errno = saved_errno;
            }
        }
    }
    if (!g_log)
        open_errno = errno ? errno : EIO;
    (void)fprintf(stderr,
                  "PERF_OBSERVATORY_OUTPUT path=%s mkdir=%s open=%s errno=%d\n",
                  g_log_path[0] ? g_log_path : path,
                  mkdir_ok ? "PASS" : "FAIL", g_log ? "PASS" : "FAIL",
                  mkdir_ok ? open_errno : mkdir_errno);
    if (!g_log) {
        errno = mkdir_ok ? open_errno : mkdir_errno;
        report_output_failure(mkdir_ok ? "open" : "mkdir");
        /* The file is an optional capture sink.  Keep the fixed in-memory
         * accounting active so the live dashboard can still expose render
         * counters when storage is unavailable. */
        return;
    }
    /* Keep ordinary frame records off the per-frame syscall path.  fclose()
     * flushes the stream during authentic teardown. */
    (void)setvbuf(g_log, NULL, _IOFBF, 256u * 1024u);
    (void)fprintf(g_log,
                  "{\"schema\":\"dfu_perf_v1\",\"schema_version\":%u,"
                  "\"event\":\"session_start\",\"monotonic_ns\":%" PRIu64
                  ",\"pid\":%ld,\"activation_source\":",
                  DFU_PERF_SCHEMA_VERSION, monotonic_ns(), (long)getpid());
    json_string(g_log, g_activation_source);
    fputs(",\"cwd\":", g_log);
    json_string(g_log, g_init_cwd);
    fputs(",\"marker\":", g_log);
    json_string(g_log, g_capture_marker);
    (void)fprintf(g_log,
                  ",\"marker_exists\":%s,\"shader_capture\":false,"
                  "\"gpu_timing_requested\":%s}\n",
                  marker_exists ? "true" : "false",
                  g_gpu_timing_requested ? "true" : "false");
    (void)flush_log("session_start");
    if (atexit(shutdown_observatory) != 0) {
        report_output_failure("exit_handler");
        if (fclose(g_log) != 0) report_output_failure("close");
        g_log = NULL;
    }
}

int dfu_perf_observatory_enabled(void)
{
    (void)pthread_once(&g_init_once, init_observatory);
    return g_enabled;
}

int dfu_perf_observatory_shader_capture_enabled(void)
{
    /* Guest GLSL text is proprietary owner content and is never persisted:
     * only its hash and length enter the capture stream, so there is no
     * shader-source sink left to enable. */
    return 0;
}

int dfu_perf_observatory_gpu_timing_enabled(void)
{
    (void)pthread_once(&g_init_once, init_observatory);
    if (!g_gpu_timing_requested)
        return 0;
    pthread_mutex_lock(&g_gpu_lock);
    int enabled = g_gpu_timer_supported && gpu_owner_current();
    pthread_mutex_unlock(&g_gpu_lock);
    return enabled;
}

void dfu_perf_observatory_set_dashboard_visible(int visible)
{
    int was_visible;

    (void)pthread_once(&g_init_once, init_observatory);
    visible = visible != 0;
    was_visible = __atomic_exchange_n(&g_dashboard_visible, visible,
                                      __ATOMIC_RELAXED);
    if (was_visible == visible)
        return;
    /* Formal capture owns its own frame stream.  The live-only path can be
     * reset at the dashboard boundary without changing frames.jsonl. */
    if (!g_enabled) {
        reset_all_context_frames();
        g_completed_frame_valid = 0;
        pthread_mutex_lock(&g_live_lock);
        memset(&g_live_frame, 0, sizeof(g_live_frame));
        pthread_mutex_unlock(&g_live_lock);
    }
}

void dfu_perf_observatory_set_egl_get_proc_address(
    dfu_perf_egl_get_proc_address_fn lookup)
{
    g_egl_get_proc_address = lookup;
}

static void initialize_context(dfu_perf_context_state *state, void *key)
{
    memset(state, 0, sizeof(*state));
    state->in_use = 1;
    state->key = key;
    state->depth_mask = 1;
    state->depth_mask_valid = 1;
    state->active_texture = GL_TEXTURE0;
    state->active_texture_valid = 1;
    state->cap_valid[0] = 1;
    state->cap_valid[1] = 1;
    state->cap_valid[2] = 1;
    state->cap_value[0] = 0;
    state->cap_value[1] = 0;
    state->cap_value[2] = 0;
}

static dfu_perf_context_state *context_for_key(void *key, int create)
{
    dfu_perf_context_state *free_slot = NULL;

    for (size_t index = 0; index < DFU_PERF_MAX_CONTEXTS; ++index) {
        if (g_contexts[index].in_use && g_contexts[index].key == key)
            return &g_contexts[index];
        if (!g_contexts[index].in_use && !free_slot)
            free_slot = &g_contexts[index];
    }
    if (create && free_slot) {
        initialize_context(free_slot, key);
        return free_slot;
    }
    return NULL;
}

void dfu_perf_observatory_set_context(void *logical_context)
{
    (void)pthread_once(&g_init_once, init_observatory);
    if (!logical_context) {
        g_current_context = NULL;
        return;
    }
    pthread_mutex_lock(&g_state_lock);
    g_current_context = context_for_key(logical_context, 1);
    pthread_mutex_unlock(&g_state_lock);
}

void dfu_perf_observatory_destroy_context(void *logical_context)
{
    (void)pthread_once(&g_init_once, init_observatory);
    if (!logical_context)
        return;
    if (g_gpu_timing_requested) {
        pthread_mutex_lock(&g_gpu_lock);
        if (g_gpu_unavailable_logical == logical_context) {
            /* The context never owned queries; it just stays untried until a
             * new context asks for its own ring. */
            g_gpu_unavailable_context = g_gpu_unavailable_logical = NULL;
        }
        if (g_gpu_owner_logical == logical_context) {
            /* Context destruction may follow unbind or occur on a different
             * thread. Only a current owner can issue GL calls; otherwise its
             * query objects retire with the real context, never via atexit. */
            if (gpu_owner_current()) {
                if (g_gpu_timer_state.active)
                    g_gl_end_query(GL_TIME_ELAPSED_EXT);
                unsigned ids[DFU_PERF_GPU_QUERY_RING];
                int count = 0;
                for (size_t i = 0; i < DFU_PERF_GPU_QUERY_RING; ++i)
                    if (g_gpu_timer_state.query_ids[i])
                        ids[count++] = g_gpu_timer_state.query_ids[i];
                if (count) g_gl_delete_queries(count, ids);
            }
            forget_gpu_owner();
        }
        pthread_mutex_unlock(&g_gpu_lock);
    }
    pthread_mutex_lock(&g_state_lock);
    dfu_perf_context_state *state = context_for_key(logical_context, 0);
    if (state) {
        if (g_current_context == state)
            g_current_context = NULL;
        memset(state, 0, sizeof(*state));
    }
    pthread_mutex_unlock(&g_state_lock);
}

static dfu_perf_context_state *current_context(void)
{
    (void)pthread_once(&g_init_once, init_observatory);
    if (!g_current_context) {
        pthread_mutex_lock(&g_state_lock);
        g_current_context = context_for_key((void *)(uintptr_t)1u, 1);
        pthread_mutex_unlock(&g_state_lock);
    }
    return g_current_context;
}

static uint64_t saturating_add(uint64_t left, uint64_t right)
{
    return UINT64_MAX - left < right ? UINT64_MAX : left + right;
}

static uint64_t multiply_u64(uint64_t left, uint64_t right)
{
    return left && right > UINT64_MAX / left ? UINT64_MAX : left * right;
}

uint64_t dfu_perf_estimate_triangles(unsigned mode, int count, int instances)
{
    uint64_t primitives = 0;
    uint64_t instance_count = instances > 0 ? (uint64_t)instances : 1u;

    if (count <= 0)
        return 0;
    switch (mode) {
    case GL_TRIANGLES: primitives = (uint64_t)count / 3u; break;
    case GL_TRIANGLE_STRIP:
    case GL_TRIANGLE_FAN:
        primitives = count >= 3 ? (uint64_t)(count - 2) : 0;
        break;
    default: primitives = 0; break;
    }
    return multiply_u64(primitives, instance_count);
}

static unsigned components_for_format(unsigned format)
{
    switch (format) {
    case GL_ALPHA:
    case GL_LUMINANCE:
    case GL_RED:
    case GL_RED_INTEGER: return 1;
    case GL_LUMINANCE_ALPHA:
    case GL_RG:
    case GL_RG_INTEGER: return 2;
    case GL_RGB:
    case GL_RGB_INTEGER: return 3;
    case GL_RGBA:
    case GL_RGBA_INTEGER: return 4;
    default: return 4;
    }
}

static unsigned sized_internal_bytes(unsigned format)
{
    switch (format) {
    case GL_R8:
    case GL_R8I:
    case GL_R8UI:
    case GL_STENCIL_INDEX8: return 1;
    case GL_RG8:
    case GL_RG8I:
    case GL_RG8UI:
    case GL_R16F:
    case GL_R16I:
    case GL_R16UI:
    case GL_RGB565:
    case GL_RGBA4:
    case GL_RGB5_A1:
    case GL_DEPTH_COMPONENT16: return 2;
    case GL_RGB8:
    case GL_SRGB8: return 3;
    case GL_RGBA8:
    case GL_SRGB8_ALPHA8:
    case GL_RG16F:
    case GL_RG16I:
    case GL_RG16UI:
    case GL_R32F:
    case GL_R32I:
    case GL_R32UI:
    case GL_RGB10_A2:
    case GL_RGB10_A2UI:
    case GL_R11F_G11F_B10F:
    case GL_RGB9_E5:
    case GL_DEPTH_COMPONENT24:
    case GL_DEPTH_COMPONENT32F:
    case GL_DEPTH24_STENCIL8: return 4;
    case GL_RGB16F:
    case GL_RGB16I:
    case GL_RGB16UI: return 6;
    case GL_RGBA16F:
    case GL_RGBA16I:
    case GL_RGBA16UI:
    case GL_RG32F:
    case GL_RG32I:
    case GL_RG32UI:
    case GL_DEPTH32F_STENCIL8: return 8;
    case GL_RGB32F:
    case GL_RGB32I:
    case GL_RGB32UI: return 12;
    case GL_RGBA32F:
    case GL_RGBA32I:
    case GL_RGBA32UI: return 16;
    default: return 0;
    }
}

static unsigned source_pixel_bytes(unsigned format, unsigned type)
{
    unsigned component_bytes;

    switch (type) {
    case GL_UNSIGNED_SHORT_4_4_4_4:
    case GL_UNSIGNED_SHORT_5_5_5_1:
    case GL_UNSIGNED_SHORT_5_6_5: return 2;
    case GL_UNSIGNED_INT_2_10_10_10_REV:
    case GL_UNSIGNED_INT_10F_11F_11F_REV:
    case GL_UNSIGNED_INT_5_9_9_9_REV:
    case GL_UNSIGNED_INT_24_8: return 4;
    case GL_FLOAT_32_UNSIGNED_INT_24_8_REV: return 8;
    case GL_BYTE:
    case GL_UNSIGNED_BYTE: component_bytes = 1; break;
    case GL_SHORT:
    case GL_UNSIGNED_SHORT:
    case GL_HALF_FLOAT:
    case GL_HALF_FLOAT_OES: component_bytes = 2; break;
    case GL_INT:
    case GL_UNSIGNED_INT:
    case GL_FLOAT: component_bytes = 4; break;
    default: component_bytes = 1; break;
    }
    return components_for_format(format) * component_bytes;
}

uint64_t dfu_perf_estimate_texture_bytes(unsigned internal_format,
                                         unsigned format, unsigned type,
                                         int width, int height, int depth)
{
    uint64_t pixels;
    unsigned bytes_per_pixel;

    if (width <= 0 || height <= 0 || depth <= 0)
        return 0;
    pixels = multiply_u64((uint64_t)width, (uint64_t)height);
    pixels = multiply_u64(pixels, (uint64_t)depth);
    bytes_per_pixel = sized_internal_bytes(internal_format);
    if (!bytes_per_pixel)
        bytes_per_pixel = source_pixel_bytes(format, type);
    return multiply_u64(pixels, bytes_per_pixel);
}

static int texture_target_index(unsigned target)
{
    switch (target) {
    case GL_TEXTURE_2D: return 0;
    case GL_TEXTURE_CUBE_MAP: return 1;
    case GL_TEXTURE_3D: return 2;
    case GL_TEXTURE_2D_ARRAY: return 3;
    case GL_TEXTURE_EXTERNAL_OES: return 4;
    default:
        if (target >= 0x8515u && target <= 0x851Au)
            return 1;
        return -1;
    }
}

static int buffer_target_index(unsigned target)
{
    switch (target) {
    case GL_ARRAY_BUFFER: return 0;
    case GL_ELEMENT_ARRAY_BUFFER: return 1;
    case GL_PIXEL_PACK_BUFFER: return 2;
    case GL_PIXEL_UNPACK_BUFFER: return 3;
    case GL_UNIFORM_BUFFER: return 4;
    case GL_COPY_READ_BUFFER: return 5;
    case GL_COPY_WRITE_BUFFER: return 6;
    case GL_TRANSFORM_FEEDBACK_BUFFER: return 7;
    default: return -1;
    }
}

static int capability_index(unsigned capability)
{
    switch (capability) {
    case GL_BLEND: return 0;
    case GL_DEPTH_TEST: return 1;
    case GL_CULL_FACE: return 2;
    case GL_SCISSOR_TEST: return 3;
    case GL_STENCIL_TEST: return 4;
    case GL_DITHER: return 5;
    case GL_SAMPLE_ALPHA_TO_COVERAGE: return 6;
    case GL_SAMPLE_COVERAGE: return 7;
    default: return -1;
    }
}

static void count_state_call(dfu_perf_frame_counters *frame, int redundant)
{
    frame->state_calls_total = saturating_add(frame->state_calls_total, 1);
    if (redundant)
        frame->state_calls_redundant =
            saturating_add(frame->state_calls_redundant, 1);
}

static int remember_id(unsigned id, unsigned *ids, size_t *count,
                       size_t capacity)
{
    for (size_t index = 0; index < *count; ++index) {
        if (ids[index] == id)
            return 0;
    }
    if (*count >= capacity)
        return -1;
    ids[(*count)++] = id;
    return 1;
}

static dfu_perf_program_frame *program_bucket(dfu_perf_context_state *state,
                                               unsigned program)
{
    for (size_t index = 0; index < state->frame.program_count; ++index) {
        if (state->frame.programs[index].program == program)
            return &state->frame.programs[index];
    }
    if (state->frame.program_count >= DFU_PERF_MAX_PROGRAMS_PER_FRAME) {
        ++state->frame.program_bucket_overflow;
        return NULL;
    }
    dfu_perf_program_frame *result =
        &state->frame.programs[state->frame.program_count++];
    memset(result, 0, sizeof(*result));
    result->program = program;
    return result;
}

static dfu_perf_texture_record *texture_record(unsigned id, int create)
{
    if (!id)
        return NULL;
    size_t start = (size_t)id % DFU_PERF_MAX_TEXTURE_RECORDS;
    for (size_t probe = 0; probe < DFU_PERF_MAX_TEXTURE_RECORDS; ++probe) {
        size_t index = (start + probe) % DFU_PERF_MAX_TEXTURE_RECORDS;
        if (g_textures[index].id == id)
            return &g_textures[index];
        if (g_textures[index].id == 0) {
            if (!create)
                return NULL;
            memset(&g_textures[index], 0, sizeof(g_textures[index]));
            g_textures[index].id = id;
            return &g_textures[index];
        }
    }
    return NULL;
}

static dfu_perf_shader_record *shader_record(unsigned id, int create)
{
    if (!id)
        return NULL;
    size_t start = (size_t)id % DFU_PERF_MAX_SHADER_RECORDS;
    for (size_t probe = 0; probe < DFU_PERF_MAX_SHADER_RECORDS; ++probe) {
        size_t index = (start + probe) % DFU_PERF_MAX_SHADER_RECORDS;
        if (g_shaders[index].id == id)
            return &g_shaders[index];
        if (!g_shaders[index].id) {
            if (!create)
                return NULL;
            memset(&g_shaders[index], 0, sizeof(g_shaders[index]));
            g_shaders[index].id = id;
            return &g_shaders[index];
        }
    }
    return NULL;
}

static dfu_perf_program_record *program_record(unsigned id, int create)
{
    if (!id)
        return NULL;
    size_t start = (size_t)id % DFU_PERF_MAX_PROGRAM_RECORDS;
    for (size_t probe = 0; probe < DFU_PERF_MAX_PROGRAM_RECORDS; ++probe) {
        size_t index = (start + probe) % DFU_PERF_MAX_PROGRAM_RECORDS;
        if (g_programs[index].id == id)
            return &g_programs[index];
        if (!g_programs[index].id) {
            if (!create)
                return NULL;
            memset(&g_programs[index], 0, sizeof(g_programs[index]));
            g_programs[index].id = id;
            return &g_programs[index];
        }
    }
    return NULL;
}

static void touch_texture(dfu_perf_texture_record *texture)
{
    if (!texture || texture->last_frame_touched == g_frame_number + 1u)
        return;
    texture->last_frame_touched = g_frame_number + 1u;
    if (g_touched_texture_count < DFU_PERF_MAX_TEXTURES_PER_FRAME)
        g_touched_textures[g_touched_texture_count++] = texture->id;
    else
        ++g_touched_texture_overflow;
}

static unsigned bound_texture(dfu_perf_context_state *state, unsigned target)
{
    int target_index = texture_target_index(target);
    unsigned unit;

    if (!state || target_index < 0 || state->active_texture < GL_TEXTURE0)
        return 0;
    unit = state->active_texture - GL_TEXTURE0;
    if (unit >= DFU_PERF_MAX_TEXTURE_UNITS)
        return 0;
    return state->bound_textures[unit][target_index];
}

void dfu_perf_account_draw(unsigned mode, int count, int instances,
                           int indexed)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    dfu_perf_frame_counters *frame;
    uint64_t instance_count;
    uint64_t submitted;
    uint64_t triangles;
    int blend;
    int depth;
    dfu_perf_program_frame *bucket;
    dfu_perf_program_record *program;

    if (!state || count < 0)
        return;
    if (g_enabled)
        emit_receipt_once(&g_first_draw_receipt, "PERF_GL_FIRST_DRAW",
                          NULL, NULL);
    dfu_perf_gpu_timer_begin_if_needed();
    frame = &state->frame;
    instance_count = instances > 0 ? (uint64_t)instances : 1u;
    submitted = multiply_u64((uint64_t)count, instance_count);
    triangles = dfu_perf_estimate_triangles(mode, count, instances);
    if (indexed) {
        if (instances > 1)
            ++frame->draw_elements_instanced_calls;
        else
            ++frame->draw_elements_calls;
        frame->submitted_indices =
            saturating_add(frame->submitted_indices, submitted);
    } else {
        if (instances > 1)
            ++frame->draw_arrays_instanced_calls;
        else
            ++frame->draw_arrays_calls;
        frame->submitted_vertices =
            saturating_add(frame->submitted_vertices, submitted);
    }
    frame->estimated_triangles =
        saturating_add(frame->estimated_triangles, triangles);
    blend = state->cap_valid[0] && state->cap_value[0];
    depth = state->cap_valid[1] && state->cap_value[1];
    if (blend)
        ++frame->blended_draws;
    if (!depth)
        ++frame->depth_test_disabled_draws;
    if (state->depth_mask_valid && !state->depth_mask)
        ++frame->depth_write_disabled_draws;
    bucket = state->current_program_bucket;
    if (!bucket || bucket->program != state->current_program) {
        bucket = program_bucket(state, state->current_program);
        state->current_program_bucket = bucket;
    }
    if (bucket) {
        ++bucket->draws;
        bucket->triangles = saturating_add(bucket->triangles, triangles);
        if (blend)
            ++bucket->blended_draws;
        if (!depth)
            ++bucket->depth_test_disabled_draws;
        if (state->depth_mask_valid && !state->depth_mask)
            ++bucket->depth_write_disabled_draws;
        bucket->last_framebuffer = state->draw_framebuffer;
        bucket->last_texture_2d = bound_texture(state, GL_TEXTURE_2D);
        bucket->last_texture_2d_array =
            bound_texture(state, GL_TEXTURE_2D_ARRAY);
    }
    program = program_record(state->current_program, 0);
    if (program)
        ++program->lifetime_draw_count;
}

void dfu_perf_account_use_program(unsigned program)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;
    int unique;
    dfu_perf_program_record *record;

    if (!state)
        return;
    emit_receipt_once(&g_first_program_receipt, "PERF_GL_FIRST_PROGRAM",
                      NULL, NULL);
    redundant = state->current_program_valid &&
                state->current_program == program;
    ++state->frame.use_program_calls;
    if (redundant)
        ++state->frame.use_program_redundant;
    count_state_call(&state->frame, redundant);
    state->current_program = program;
    state->current_program_valid = 1;
    state->current_program_bucket = program_bucket(state, program);
    if (state->current_program_bucket)
        ++state->current_program_bucket->uses;
    state->frame.current_program = program;
    unique = remember_id(program, state->unique_program_ids,
                         &state->unique_program_count,
                         DFU_PERF_MAX_PROGRAMS_PER_FRAME);
    if (unique > 0)
        ++state->frame.unique_programs;
    else if (unique < 0)
        ++state->frame.unique_program_overflow;
    record = program_record(program, 0);
    if (record)
        ++record->lifetime_use_count;
}

void dfu_perf_account_active_texture(unsigned texture)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;

    if (!state)
        return;
    redundant = state->active_texture_valid && state->active_texture == texture;
    ++state->frame.active_texture_calls;
    if (redundant)
        ++state->frame.active_texture_redundant;
    count_state_call(&state->frame, redundant);
    state->active_texture = texture;
    state->active_texture_valid = 1;
}

void dfu_perf_account_bind_texture(unsigned target, unsigned texture)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int target_index;
    unsigned unit;
    int redundant = 0;
    int unique;
    dfu_perf_texture_record *record;

    if (!state)
        return;
    emit_receipt_once(&g_first_texture_receipt, "PERF_GL_FIRST_TEXTURE",
                      NULL, NULL);
    target_index = texture_target_index(target);
    unit = state->active_texture >= GL_TEXTURE0
               ? state->active_texture - GL_TEXTURE0
               : UINT_MAX;
    if (target_index >= 0 && unit < DFU_PERF_MAX_TEXTURE_UNITS) {
        redundant = state->bound_texture_valid[unit][target_index] &&
                    state->bound_textures[unit][target_index] == texture;
        state->bound_texture_valid[unit][target_index] = 1;
        state->bound_textures[unit][target_index] = texture;
    }
    ++state->frame.bind_texture_calls;
    if (redundant)
        ++state->frame.bind_texture_redundant;
    count_state_call(&state->frame, redundant);
    if (texture) {
        unique = remember_id(texture, state->unique_texture_ids,
                             &state->unique_texture_count,
                             DFU_PERF_MAX_TEXTURES_PER_FRAME);
        if (unique > 0)
            ++state->frame.unique_textures;
        else if (unique < 0)
            ++state->frame.unique_texture_overflow;
        record = texture_record(texture, 1);
        if (record) {
            record->target = target;
            record->deleted = 0;
            ++record->bind_count;
        }
    }
}

void dfu_perf_account_delete_textures(int count, const unsigned *textures)
{
    if (!observatory_accounting_active() || count <= 0 || !textures)
        return;
    for (int index = 0; index < count; ++index) {
        dfu_perf_texture_record *record = texture_record(textures[index], 0);
        if (record)
            record->deleted = 1;
    }
}

void dfu_perf_account_bind_buffer(unsigned target, unsigned buffer)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int target_index;
    int redundant = 0;

    if (!state)
        return;
    target_index = buffer_target_index(target);
    if (target_index >= 0) {
        redundant = state->bound_buffer_valid[target_index] &&
                    state->bound_buffers[target_index] == buffer;
        state->bound_buffer_valid[target_index] = 1;
        state->bound_buffers[target_index] = buffer;
    }
    ++state->frame.bind_buffer_calls;
    if (redundant)
        ++state->frame.bind_buffer_redundant;
    count_state_call(&state->frame, redundant);
}

void dfu_perf_account_bind_framebuffer(unsigned target, unsigned framebuffer)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant = 0;
    int switched = 0;

    if (!state)
        return;
    emit_receipt_once(&g_first_framebuffer_receipt,
                      "PERF_GL_FIRST_FRAMEBUFFER", NULL, NULL);
    if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER) {
        redundant = state->draw_framebuffer_valid &&
                    state->draw_framebuffer == framebuffer;
        switched = state->draw_framebuffer_valid && !redundant;
        state->draw_framebuffer = framebuffer;
        state->draw_framebuffer_valid = 1;
    }
    if (target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER) {
        int read_redundant = state->read_framebuffer_valid &&
                             state->read_framebuffer == framebuffer;
        if (target == GL_READ_FRAMEBUFFER)
            redundant = read_redundant;
        if (state->read_framebuffer_valid && !read_redundant)
            switched = 1;
        state->read_framebuffer = framebuffer;
        state->read_framebuffer_valid = 1;
    }
    ++state->frame.bind_framebuffer_calls;
    if (redundant)
        ++state->frame.bind_framebuffer_redundant;
    if (switched)
        ++state->frame.framebuffer_switches;
    count_state_call(&state->frame, redundant);
    state->frame.current_framebuffer = state->draw_framebuffer;
}

static int equal_rect(const int left[4], int x, int y, int width, int height)
{
    return left[0] == x && left[1] == y && left[2] == width &&
           left[3] == height;
}

static void remember_viewport(dfu_perf_frame_counters *frame, int x, int y,
                              int width, int height)
{
    for (size_t index = 0; index < frame->viewport_count; ++index) {
        if (equal_rect(frame->viewports[index], x, y, width, height))
            return;
    }
    if (frame->viewport_count >= DFU_PERF_MAX_VIEWPORTS_PER_FRAME) {
        ++frame->viewport_overflow;
        return;
    }
    int *slot = frame->viewports[frame->viewport_count++];
    slot[0] = x;
    slot[1] = y;
    slot[2] = width;
    slot[3] = height;
}

static void remember_framebuffer_viewport(dfu_perf_frame_counters *frame,
                                          unsigned framebuffer, int x, int y,
                                          int width, int height,
                                          uint64_t calls)
{
    for (size_t index = 0; index < frame->framebuffer_viewport_count; ++index) {
        dfu_perf_framebuffer_viewport *item =
            &frame->framebuffer_viewports[index];
        if (item->framebuffer == framebuffer &&
            equal_rect(item->rect, x, y, width, height)) {
            item->calls = saturating_add(item->calls, calls);
            return;
        }
    }
    if (frame->framebuffer_viewport_count >=
        DFU_PERF_MAX_FRAMEBUFFER_VIEWPORTS_PER_FRAME) {
        frame->framebuffer_viewport_overflow = saturating_add(
            frame->framebuffer_viewport_overflow, calls);
        return;
    }
    dfu_perf_framebuffer_viewport *item =
        &frame->framebuffer_viewports[frame->framebuffer_viewport_count++];
    item->framebuffer = framebuffer;
    item->rect[0] = x;
    item->rect[1] = y;
    item->rect[2] = width;
    item->rect[3] = height;
    item->calls = calls;
}

void dfu_perf_account_viewport(int x, int y, int width, int height)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;

    if (!state)
        return;
    redundant = state->viewport_valid &&
                equal_rect(state->viewport, x, y, width, height);
    ++state->frame.viewport_calls;
    if (redundant)
        ++state->frame.viewport_redundant;
    count_state_call(&state->frame, redundant);
    state->viewport[0] = x;
    state->viewport[1] = y;
    state->viewport[2] = width;
    state->viewport[3] = height;
    state->viewport_valid = 1;
    memcpy(state->frame.viewport, state->viewport,
           sizeof(state->frame.viewport));
    remember_viewport(&state->frame, x, y, width, height);
    remember_framebuffer_viewport(&state->frame, state->draw_framebuffer,
                                  x, y, width, height, 1u);
}

void dfu_perf_account_scissor(int x, int y, int width, int height)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;

    if (!state)
        return;
    redundant = state->scissor_valid &&
                equal_rect(state->scissor, x, y, width, height);
    ++state->frame.scissor_calls;
    if (redundant)
        ++state->frame.scissor_redundant;
    count_state_call(&state->frame, redundant);
    state->scissor[0] = x;
    state->scissor[1] = y;
    state->scissor[2] = width;
    state->scissor[3] = height;
    state->scissor_valid = 1;
    memcpy(state->frame.scissor, state->scissor,
           sizeof(state->frame.scissor));
}

void dfu_perf_account_enable(unsigned capability, int enabled)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int index;
    int redundant = 0;

    if (!state)
        return;
    index = capability_index(capability);
    if (index >= 0) {
        redundant = state->cap_valid[index] &&
                    state->cap_value[index] == (unsigned char)(enabled != 0);
        state->cap_valid[index] = 1;
        state->cap_value[index] = (unsigned char)(enabled != 0);
    }
    if (enabled) {
        ++state->frame.enable_calls;
        if (redundant)
            ++state->frame.enable_redundant;
    } else {
        ++state->frame.disable_calls;
        if (redundant)
            ++state->frame.disable_redundant;
    }
    count_state_call(&state->frame, redundant);
    state->frame.blend_enabled = state->cap_value[0] != 0;
    state->frame.depth_test_enabled = state->cap_value[1] != 0;
    state->frame.cull_enabled = state->cap_value[2] != 0;
}

void dfu_perf_account_blend_func(unsigned src_rgb, unsigned dst_rgb,
                                 unsigned src_alpha, unsigned dst_alpha)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;

    if (!state)
        return;
    redundant = state->blend_func_valid && state->blend_src_rgb == src_rgb &&
                state->blend_dst_rgb == dst_rgb &&
                state->blend_src_alpha == src_alpha &&
                state->blend_dst_alpha == dst_alpha;
    ++state->frame.blend_state_calls;
    if (redundant)
        ++state->frame.blend_state_redundant;
    count_state_call(&state->frame, redundant);
    state->blend_src_rgb = src_rgb;
    state->blend_dst_rgb = dst_rgb;
    state->blend_src_alpha = src_alpha;
    state->blend_dst_alpha = dst_alpha;
    state->blend_func_valid = 1;
}

void dfu_perf_account_blend_equation(unsigned rgb, unsigned alpha)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;

    if (!state)
        return;
    redundant = state->blend_equation_valid &&
                state->blend_equation_rgb == rgb &&
                state->blend_equation_alpha == alpha;
    ++state->frame.blend_state_calls;
    if (redundant)
        ++state->frame.blend_state_redundant;
    count_state_call(&state->frame, redundant);
    state->blend_equation_rgb = rgb;
    state->blend_equation_alpha = alpha;
    state->blend_equation_valid = 1;
}

void dfu_perf_account_depth_mask(unsigned char enabled)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;

    if (!state)
        return;
    redundant = state->depth_mask_valid &&
                state->depth_mask == (unsigned char)(enabled != 0);
    ++state->frame.depth_state_calls;
    if (redundant)
        ++state->frame.depth_state_redundant;
    count_state_call(&state->frame, redundant);
    state->depth_mask = (unsigned char)(enabled != 0);
    state->depth_mask_valid = 1;
    state->frame.depth_write_enabled = state->depth_mask != 0;
}

void dfu_perf_account_depth_func(unsigned function)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;

    if (!state)
        return;
    redundant = state->depth_func_valid && state->depth_func == function;
    ++state->frame.depth_state_calls;
    if (redundant)
        ++state->frame.depth_state_redundant;
    count_state_call(&state->frame, redundant);
    state->depth_func = function;
    state->depth_func_valid = 1;
}

void dfu_perf_account_cull_face(unsigned mode)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;

    if (!state)
        return;
    redundant = state->cull_face_valid && state->cull_face == mode;
    ++state->frame.cull_state_calls;
    if (redundant)
        ++state->frame.cull_state_redundant;
    count_state_call(&state->frame, redundant);
    state->cull_face = mode;
    state->cull_face_valid = 1;
}

void dfu_perf_account_front_face(unsigned mode)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    int redundant;

    if (!state)
        return;
    redundant = state->front_face_valid && state->front_face == mode;
    ++state->frame.cull_state_calls;
    if (redundant)
        ++state->frame.cull_state_redundant;
    count_state_call(&state->frame, redundant);
    state->front_face = mode;
    state->front_face_valid = 1;
}

void dfu_perf_account_texture_parameter(void)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    if (state)
        ++state->frame.texture_parameter_calls;
}

void dfu_perf_account_uniform_update(void)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    if (state)
        ++state->frame.uniform_update_calls;
}

void dfu_perf_account_buffer_upload(int sub_data, ptrdiff_t size)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    uint64_t bytes = size > 0 ? (uint64_t)size : 0;
    if (!state)
        return;
    if (sub_data) {
        ++state->frame.buffer_sub_data_calls;
        state->frame.buffer_sub_data_bytes =
            saturating_add(state->frame.buffer_sub_data_bytes, bytes);
    } else {
        ++state->frame.buffer_data_calls;
        state->frame.buffer_data_bytes =
            saturating_add(state->frame.buffer_data_bytes, bytes);
    }
}

static uint64_t mip_chain_bytes(unsigned internal_format, unsigned format,
                                unsigned type, int width, int height,
                                int depth, int levels, int array_depth,
                                uint64_t level_bytes[DFU_PERF_MAX_TEXTURE_LEVELS])
{
    uint64_t total = 0;
    int current_width = width;
    int current_height = height;
    int current_depth = depth;

    for (int level = 0;
         level < levels && level < (int)DFU_PERF_MAX_TEXTURE_LEVELS; ++level) {
        uint64_t bytes = dfu_perf_estimate_texture_bytes(
            internal_format, format, type, current_width, current_height,
            current_depth);
        level_bytes[level] = bytes;
        total = saturating_add(total, bytes);
        if (current_width > 1)
            current_width /= 2;
        if (current_height > 1)
            current_height /= 2;
        if (!array_depth && current_depth > 1)
            current_depth /= 2;
    }
    return total;
}

void dfu_perf_account_texture_upload(unsigned target, int level,
                                     unsigned internal_format, int width,
                                     int height, int depth, unsigned format,
                                     unsigned type, ptrdiff_t image_size,
                                     int compressed, int sub_image,
                                     int immutable_levels)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    uint64_t bytes;
    unsigned texture_id;
    dfu_perf_texture_record *record;

    if (!state)
        return;
    bytes = compressed && image_size > 0
                ? (uint64_t)image_size
                : dfu_perf_estimate_texture_bytes(
                      internal_format, format, type, width, height,
                      depth > 0 ? depth : 1);
    if (compressed) {
        if (sub_image)
            ++state->frame.compressed_tex_sub_image_calls;
        else
            ++state->frame.compressed_tex_image_calls;
    } else if (immutable_levels > 0) {
        ++state->frame.texture_storage_calls;
    } else if (sub_image) {
        ++state->frame.tex_sub_image_calls;
    } else {
        ++state->frame.tex_image_calls;
    }
    state->frame.texture_upload_bytes =
        saturating_add(state->frame.texture_upload_bytes, bytes);
    texture_id = bound_texture(state, target);
    record = texture_record(texture_id, texture_id != 0);
    if (!record)
        return;
    record->target = target;
    if (internal_format)
        record->internal_format = internal_format;
    if (format)
        record->source_format = format;
    if (type)
        record->source_type = type;
    record->compressed = compressed != 0;
    record->deleted = 0;
    if (width > 0)
        record->width = width;
    if (height > 0)
        record->height = height;
    if (depth > 0)
        record->depth = depth;
    ++record->upload_count;
    if (sub_image)
        ++record->update_count;
    if (immutable_levels > 0) {
        record->mip_levels = immutable_levels;
        memset(record->level_bytes, 0, sizeof(record->level_bytes));
        record->estimated_bytes = mip_chain_bytes(
            internal_format, format, type, width, height, depth,
            immutable_levels, target == GL_TEXTURE_2D_ARRAY,
            record->level_bytes);
    } else if (!sub_image && level >= 0 &&
               level < (int)DFU_PERF_MAX_TEXTURE_LEVELS) {
        if (record->mip_levels < level + 1)
            record->mip_levels = level + 1;
        if (record->estimated_bytes >= record->level_bytes[level])
            record->estimated_bytes -= record->level_bytes[level];
        else
            record->estimated_bytes = 0;
        record->level_bytes[level] = bytes;
        record->estimated_bytes =
            saturating_add(record->estimated_bytes, bytes);
    }
    touch_texture(record);
}

void dfu_perf_account_generate_mipmap(unsigned target)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    dfu_perf_texture_record *record;
    unsigned id;

    if (!state)
        return;
    ++state->frame.generate_mipmap_calls;
    id = bound_texture(state, target);
    record = texture_record(id, 0);
    if (record) {
        ++record->mipmap_count;
        int maximum = record->width > record->height
                          ? record->width
                          : record->height;
        int levels = maximum > 0 ? 1 : 0;
        while (maximum > 1) {
            maximum /= 2;
            ++levels;
        }
        if (record->mip_levels < levels)
            record->mip_levels = levels;
        touch_texture(record);
    }
}

void dfu_perf_account_sync(unsigned kind, uint64_t bytes)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    if (!state)
        return;
    switch (kind) {
    case DFU_PERF_SYNC_FINISH: ++state->frame.finish_calls; break;
    case DFU_PERF_SYNC_FLUSH: ++state->frame.flush_calls; break;
    case DFU_PERF_SYNC_READ_PIXELS:
        ++state->frame.read_pixels_calls;
        state->frame.read_pixels_bytes =
            saturating_add(state->frame.read_pixels_bytes, bytes);
        break;
    case DFU_PERF_SYNC_MAP_BUFFER: ++state->frame.map_buffer_calls; break;
    case DFU_PERF_SYNC_FENCE: ++state->frame.fence_calls; break;
    case DFU_PERF_SYNC_WAIT: ++state->frame.wait_calls; break;
    case DFU_PERF_SYNC_EGL_WAIT: ++state->frame.egl_wait_calls; break;
    default: break;
    }
}

void dfu_perf_account_gl_error(unsigned error)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    if (!state)
        return;
    ++state->frame.gl_error_calls;
    if (error)
        ++state->frame.gl_errors_nonzero;
}

void dfu_perf_account_clear(void)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    if (state)
        ++state->frame.clear_calls;
}

static uint64_t rect_pixels(int x0, int y0, int x1, int y1)
{
    uint64_t width = (uint64_t)(x1 >= x0 ? x1 - x0 : x0 - x1);
    uint64_t height = (uint64_t)(y1 >= y0 ? y1 - y0 : y0 - y1);
    return multiply_u64(width, height);
}

void dfu_perf_account_blit(int src_x0, int src_y0, int src_x1, int src_y1,
                           int dst_x0, int dst_y0, int dst_x1, int dst_y1)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    uint64_t pixels;
    if (!state)
        return;
    ++state->frame.blit_framebuffer_calls;
    pixels = rect_pixels(src_x0, src_y0, src_x1, src_y1);
    uint64_t destination = rect_pixels(dst_x0, dst_y0, dst_x1, dst_y1);
    if (destination > pixels)
        pixels = destination;
    state->frame.blit_pixels =
        saturating_add(state->frame.blit_pixels, pixels);
}

void dfu_perf_account_copy_texture(int width, int height)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    if (!state)
        return;
    ++state->frame.copy_texture_calls;
    state->frame.copy_texture_pixels = saturating_add(
        state->frame.copy_texture_pixels,
        width > 0 && height > 0
            ? multiply_u64((uint64_t)width, (uint64_t)height)
            : 0);
}

void dfu_perf_account_renderbuffer_storage(int width, int height,
                                           int samples,
                                           unsigned internal_format)
{
    if (!observatory_accounting_active())
        return;
    dfu_perf_context_state *state = current_context();
    uint64_t pixels;
    if (!state)
        return;
    ++state->frame.renderbuffer_storage_calls;
    pixels = width > 0 && height > 0
                 ? multiply_u64((uint64_t)width, (uint64_t)height)
                 : 0;
    state->frame.renderbuffer_storage_pixels = saturating_add(
        state->frame.renderbuffer_storage_pixels, pixels);
    state->frame.renderbuffer_storage_samples = saturating_add(
        state->frame.renderbuffer_storage_samples,
        samples > 0 ? (uint64_t)samples : 1u);
    {
        dfu_perf_queued_event event;

        memset(&event, 0, sizeof(event));
        event.kind = DFU_PERF_QUEUE_RENDERBUFFER_STORAGE;
        event.monotonic_ns = monotonic_ns();
        event.frame = g_frame_number + 1u;
        event.primary_id = state->draw_framebuffer;
        event.coordinate_a = width;
        event.coordinate_b = height;
        event.coordinate_c = samples > 0 ? samples : 1;
        event.property_a = internal_format;
        queue_event(&event);
    }
}

static uint64_t fnv1a64_update(uint64_t hash, const void *data, size_t length)
{
    const unsigned char *bytes = data;
    for (size_t index = 0; index < length; ++index) {
        hash ^= bytes[index];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

void dfu_perf_account_shader_create(unsigned shader, unsigned type)
{
    if (!dfu_perf_observatory_enabled())
        return;
    dfu_perf_shader_record *record = shader_record(shader, 1);
    if (record) {
        record->type = type;
        record->deleted = 0;
    }
}

void dfu_perf_account_shader_source(unsigned shader, int count,
                                    const char *const *strings,
                                    const int *lengths)
{
    dfu_perf_shader_record *record;
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t total = 0;
    size_t cursor = 0;

    if (!dfu_perf_observatory_enabled() || count <= 0 || !strings)
        return;
    emit_receipt_once(&g_first_shader_source_receipt,
                      "PERF_GL_FIRST_SHADER_SOURCE", NULL, NULL);
    record = shader_record(shader, 1);
    if (!record)
        return;
    for (int index = 0; index < count; ++index) {
        size_t length;
        if (!strings[index])
            continue;
        length = lengths && lengths[index] >= 0
                     ? (size_t)lengths[index]
                     : strlen(strings[index]);
        if (length > DFU_PERF_MAX_SHADER_SOURCE - total) {
            total = DFU_PERF_MAX_SHADER_SOURCE;
            break;
        }
        total += length;
    }
    for (int index = 0; index < count; ++index) {
        size_t length;
        if (!strings[index] || cursor >= total)
            continue;
        length = lengths && lengths[index] >= 0
                     ? (size_t)lengths[index]
                     : strlen(strings[index]);
        if (length > total - cursor)
            length = total - cursor;
        hash = fnv1a64_update(hash, strings[index], length);
        cursor += length;
    }
    record->source_hash = hash;
    record->source_length = cursor;
    record->deleted = 0;
    /* The guest's GLSL text is proprietary owner content: only its hash and
     * length are recorded, never the source itself. */
    {
        dfu_perf_queued_event event;

        memset(&event, 0, sizeof(event));
        event.kind = DFU_PERF_QUEUE_SHADER_SOURCE;
        event.monotonic_ns = monotonic_ns();
        event.frame = g_frame_number + 1u;
        event.primary_id = shader;
        event.property_a = record->type;
        event.source_hash = hash;
        event.source_length = cursor;
        event.captured = 0;
        queue_event(&event);
    }
}

void dfu_perf_account_shader_compile(unsigned shader, uint64_t duration_ns)
{
    dfu_perf_shader_record *record;
    if (!dfu_perf_observatory_enabled())
        return;
    record = shader_record(shader, 1);
    if (record) {
        record->compile_ns = duration_ns;
        ++record->compile_count;
    }
    {
        dfu_perf_queued_event event;

        memset(&event, 0, sizeof(event));
        event.kind = DFU_PERF_QUEUE_SHADER_COMPILE;
        event.monotonic_ns = monotonic_ns();
        event.frame = g_frame_number + 1u;
        event.primary_id = shader;
        event.duration_ns = duration_ns;
        queue_event(&event);
    }
}

void dfu_perf_account_shader_delete(unsigned shader)
{
    dfu_perf_shader_record *record = shader_record(shader, 0);
    if (record)
        record->deleted = 1;
}

void dfu_perf_account_program_create(unsigned program)
{
    if (!dfu_perf_observatory_enabled())
        return;
    dfu_perf_program_record *record = program_record(program, 1);
    if (record)
        record->deleted = 0;
}

void dfu_perf_account_program_attach(unsigned program, unsigned shader)
{
    dfu_perf_program_record *program_item;
    dfu_perf_shader_record *shader_item;
    if (!dfu_perf_observatory_enabled())
        return;
    program_item = program_record(program, 1);
    shader_item = shader_record(shader, 0);
    if (!program_item || !shader_item)
        return;
    if (shader_item->type == 0x8B31u) {
        program_item->vertex_shader = shader;
        program_item->vertex_hash = shader_item->source_hash;
    } else if (shader_item->type == 0x8B30u) {
        program_item->fragment_shader = shader;
        program_item->fragment_hash = shader_item->source_hash;
    }
}

void dfu_perf_account_program_link(unsigned program, uint64_t duration_ns)
{
    dfu_perf_program_record *record;
    if (!dfu_perf_observatory_enabled())
        return;
    record = program_record(program, 1);
    if (record) {
        record->link_ns = duration_ns;
        ++record->link_count;
    }
    {
        dfu_perf_queued_event event;

        memset(&event, 0, sizeof(event));
        event.kind = DFU_PERF_QUEUE_PROGRAM_LINK;
        event.monotonic_ns = monotonic_ns();
        event.frame = g_frame_number + 1u;
        event.primary_id = program;
        event.duration_ns = duration_ns;
        event.secondary_id = record ? record->vertex_shader : 0u;
        event.property_a = record ? record->fragment_shader : 0u;
        event.source_hash = record ? record->vertex_hash : 0u;
        event.secondary_hash = record ? record->fragment_hash : 0u;
        queue_event(&event);
    }
}

void dfu_perf_account_program_delete(unsigned program)
{
    dfu_perf_program_record *record = program_record(program, 0);
    if (record)
        record->deleted = 1;
}

static void merge_program(dfu_perf_frame_counters *destination,
                          const dfu_perf_program_frame *source)
{
    dfu_perf_program_frame *target = NULL;
    for (size_t index = 0; index < destination->program_count; ++index) {
        if (destination->programs[index].program == source->program) {
            target = &destination->programs[index];
            break;
        }
    }
    if (!target) {
        if (destination->program_count >= DFU_PERF_MAX_PROGRAMS_PER_FRAME) {
            ++destination->program_bucket_overflow;
            return;
        }
        target = &destination->programs[destination->program_count++];
        memset(target, 0, sizeof(*target));
        target->program = source->program;
    }
    target->uses = saturating_add(target->uses, source->uses);
    target->draws = saturating_add(target->draws, source->draws);
    target->triangles = saturating_add(target->triangles, source->triangles);
    target->blended_draws =
        saturating_add(target->blended_draws, source->blended_draws);
    target->depth_test_disabled_draws = saturating_add(
        target->depth_test_disabled_draws,
        source->depth_test_disabled_draws);
    target->depth_write_disabled_draws = saturating_add(
        target->depth_write_disabled_draws,
        source->depth_write_disabled_draws);
    target->last_framebuffer = source->last_framebuffer;
    target->last_texture_2d = source->last_texture_2d;
    target->last_texture_2d_array = source->last_texture_2d_array;
}

#define MERGE_FIELD(name)                                                     \
    destination->name = saturating_add(destination->name, source->name)

static void merge_frame(dfu_perf_frame_counters *destination,
                        const dfu_perf_frame_counters *source)
{
    MERGE_FIELD(draw_arrays_calls);
    MERGE_FIELD(draw_elements_calls);
    MERGE_FIELD(draw_arrays_instanced_calls);
    MERGE_FIELD(draw_elements_instanced_calls);
    MERGE_FIELD(submitted_vertices);
    MERGE_FIELD(submitted_indices);
    MERGE_FIELD(estimated_triangles);
    MERGE_FIELD(use_program_calls);
    MERGE_FIELD(use_program_redundant);
    MERGE_FIELD(unique_programs);
    MERGE_FIELD(active_texture_calls);
    MERGE_FIELD(active_texture_redundant);
    MERGE_FIELD(bind_texture_calls);
    MERGE_FIELD(bind_texture_redundant);
    MERGE_FIELD(unique_textures);
    MERGE_FIELD(bind_buffer_calls);
    MERGE_FIELD(bind_buffer_redundant);
    MERGE_FIELD(bind_framebuffer_calls);
    MERGE_FIELD(bind_framebuffer_redundant);
    MERGE_FIELD(framebuffer_switches);
    MERGE_FIELD(viewport_calls);
    MERGE_FIELD(viewport_redundant);
    MERGE_FIELD(scissor_calls);
    MERGE_FIELD(scissor_redundant);
    MERGE_FIELD(enable_calls);
    MERGE_FIELD(enable_redundant);
    MERGE_FIELD(disable_calls);
    MERGE_FIELD(disable_redundant);
    MERGE_FIELD(blend_state_calls);
    MERGE_FIELD(blend_state_redundant);
    MERGE_FIELD(depth_state_calls);
    MERGE_FIELD(depth_state_redundant);
    MERGE_FIELD(cull_state_calls);
    MERGE_FIELD(cull_state_redundant);
    MERGE_FIELD(texture_parameter_calls);
    MERGE_FIELD(uniform_update_calls);
    MERGE_FIELD(tex_image_calls);
    MERGE_FIELD(tex_sub_image_calls);
    MERGE_FIELD(compressed_tex_image_calls);
    MERGE_FIELD(compressed_tex_sub_image_calls);
    MERGE_FIELD(texture_storage_calls);
    MERGE_FIELD(texture_upload_bytes);
    MERGE_FIELD(buffer_data_calls);
    MERGE_FIELD(buffer_data_bytes);
    MERGE_FIELD(buffer_sub_data_calls);
    MERGE_FIELD(buffer_sub_data_bytes);
    MERGE_FIELD(generate_mipmap_calls);
    MERGE_FIELD(finish_calls);
    MERGE_FIELD(flush_calls);
    MERGE_FIELD(read_pixels_calls);
    MERGE_FIELD(read_pixels_bytes);
    MERGE_FIELD(map_buffer_calls);
    MERGE_FIELD(fence_calls);
    MERGE_FIELD(wait_calls);
    MERGE_FIELD(egl_wait_calls);
    MERGE_FIELD(gl_error_calls);
    MERGE_FIELD(gl_errors_nonzero);
    MERGE_FIELD(clear_calls);
    MERGE_FIELD(blit_framebuffer_calls);
    MERGE_FIELD(blit_pixels);
    MERGE_FIELD(copy_texture_calls);
    MERGE_FIELD(copy_texture_pixels);
    MERGE_FIELD(renderbuffer_storage_calls);
    MERGE_FIELD(renderbuffer_storage_pixels);
    MERGE_FIELD(renderbuffer_storage_samples);
    MERGE_FIELD(blended_draws);
    MERGE_FIELD(depth_test_disabled_draws);
    MERGE_FIELD(depth_write_disabled_draws);
    MERGE_FIELD(state_calls_total);
    MERGE_FIELD(state_calls_redundant);
    MERGE_FIELD(program_bucket_overflow);
    MERGE_FIELD(unique_program_overflow);
    MERGE_FIELD(unique_texture_overflow);
    MERGE_FIELD(viewport_overflow);
    MERGE_FIELD(framebuffer_viewport_overflow);
    for (size_t index = 0; index < source->viewport_count; ++index)
        remember_viewport(destination, source->viewports[index][0],
                          source->viewports[index][1],
                          source->viewports[index][2],
                          source->viewports[index][3]);
    for (size_t index = 0; index < source->framebuffer_viewport_count;
         ++index) {
        const dfu_perf_framebuffer_viewport *item =
            &source->framebuffer_viewports[index];
        remember_framebuffer_viewport(
            destination, item->framebuffer, item->rect[0], item->rect[1],
            item->rect[2], item->rect[3], item->calls);
    }
    memcpy(destination->viewport, source->viewport,
           sizeof(destination->viewport));
    memcpy(destination->scissor, source->scissor,
           sizeof(destination->scissor));
    destination->current_program = source->current_program;
    destination->current_framebuffer = source->current_framebuffer;
    destination->blend_enabled = source->blend_enabled;
    destination->depth_test_enabled = source->depth_test_enabled;
    destination->depth_write_enabled = source->depth_write_enabled;
    destination->cull_enabled = source->cull_enabled;
    for (size_t index = 0; index < source->program_count; ++index)
        merge_program(destination, &source->programs[index]);
}

#undef MERGE_FIELD

static void reset_context_frame(dfu_perf_context_state *state)
{
    memset(&state->frame, 0, sizeof(state->frame));
    state->unique_program_count = 0;
    state->unique_texture_count = 0;
    state->current_program_bucket = NULL;
    state->frame.current_program = state->current_program;
    state->frame.current_framebuffer = state->draw_framebuffer;
    state->frame.blend_enabled = state->cap_value[0] != 0;
    state->frame.depth_test_enabled = state->cap_value[1] != 0;
    state->frame.depth_write_enabled = state->depth_mask != 0;
    state->frame.cull_enabled = state->cap_value[2] != 0;
    if (state->viewport_valid) {
        memcpy(state->frame.viewport, state->viewport,
               sizeof(state->frame.viewport));
        remember_viewport(&state->frame, state->viewport[0],
                          state->viewport[1], state->viewport[2],
                          state->viewport[3]);
    }
    if (state->scissor_valid)
        memcpy(state->frame.scissor, state->scissor,
               sizeof(state->frame.scissor));
}

static void reset_all_context_frames(void)
{
    for (size_t index = 0; index < DFU_PERF_MAX_CONTEXTS; ++index) {
        if (g_contexts[index].in_use)
            reset_context_frame(&g_contexts[index]);
    }
}

static void collect_context_frames(dfu_perf_frame_counters *destination)
{
    if (!destination)
        return;
    memset(destination, 0, sizeof(*destination));
    for (size_t index = 0; index < DFU_PERF_MAX_CONTEXTS; ++index) {
        if (g_contexts[index].in_use)
            merge_frame(destination, &g_contexts[index].frame);
    }
}

static void attach_latest_gpu_time(dfu_perf_frame_counters *frame)
{
    if (!frame)
        return;
    if (g_gpu_timing_requested) pthread_mutex_lock(&g_gpu_lock);
    frame->gpu_time_ns = g_gpu_timer_state.latest_time_ns;
    frame->gpu_time_frame = g_gpu_timer_state.latest_frame;
    frame->gpu_time_valid = g_gpu_timer_state.latest_valid;
    frame->gpu_time_disjoint = g_gpu_timer_state.latest_disjoint;
    if (g_gpu_timing_requested) pthread_mutex_unlock(&g_gpu_lock);
}

static uint64_t frame_draw_count(const dfu_perf_frame_counters *frame)
{
    if (!frame)
        return 0;
    return saturating_add(
        saturating_add(frame->draw_arrays_calls, frame->draw_elements_calls),
        saturating_add(frame->draw_arrays_instanced_calls,
                       frame->draw_elements_instanced_calls));
}

static void publish_live_frame(const dfu_perf_frame_counters *frame)
{
    dfu_perf_live_frame_snapshot live;

    if (!frame)
        return;
    memset(&live, 0, sizeof(live));
    live.frame_number = g_frame_number;
    live.draw_calls = frame_draw_count(frame);
    live.triangles = frame->estimated_triangles;
    live.program_switches = frame->use_program_calls;
    live.texture_binds = frame->bind_texture_calls;
    live.framebuffer_switches = frame->framebuffer_switches;
    live.state_calls = frame->state_calls_total;
    live.redundant_state_calls = frame->state_calls_redundant;
    live.texture_upload_bytes = frame->texture_upload_bytes;
    live.buffer_upload_bytes = saturating_add(frame->buffer_data_bytes,
                                              frame->buffer_sub_data_bytes);
    live.blended_draws = frame->blended_draws;
    live.available = DFU_PERF_LIVE_RENDER_COUNTERS;
    if (frame->gpu_time_valid && !frame->gpu_time_disjoint) {
        live.gpu_time_ns = frame->gpu_time_ns;
        live.available |= DFU_PERF_LIVE_GPU_TIME;
    }
    live.valid = 1;
    pthread_mutex_lock(&g_live_lock);
    g_live_frame = live;
    pthread_mutex_unlock(&g_live_lock);
}

static void emit_texture(FILE *output, const dfu_perf_texture_record *texture)
{
    (void)fprintf(
        output,
        "{\"schema\":\"dfu_perf_v1\",\"event\":\"texture\","
        "\"monotonic_ns\":%" PRIu64 ",\"frame\":%" PRIu64
        ",\"texture\":%u,\"target\":%u,\"width\":%d,\"height\":%d,"
        "\"depth\":%d,\"internal_format\":%u,\"source_format\":%u,"
        "\"source_type\":%u,\"compressed\":%s,\"mip_levels\":%d,"
        "\"estimated_bytes\":%" PRIu64
        ",\"bind_count\":%" PRIu64 ",\"upload_count\":%" PRIu64
        ",\"update_count\":%" PRIu64 ",\"mipmap_count\":%" PRIu64
        ",\"deleted\":%s}\n",
        monotonic_ns(), g_frame_number, texture->id, texture->target,
        texture->width, texture->height, texture->depth,
        texture->internal_format, texture->source_format, texture->source_type,
        texture->compressed ? "true" : "false", texture->mip_levels,
        texture->estimated_bytes,
        texture->bind_count, texture->upload_count, texture->update_count,
        texture->mipmap_count, texture->deleted ? "true" : "false");
}

static void emit_frame(FILE *output, const dfu_perf_frame_counters *frame,
                       uint64_t swap_entry_ns, uint64_t host_swap_call_ns,
                       uint64_t swap_return_ns, int drawable_width,
                       int drawable_height)
{
    uint64_t interval_ns = g_previous_swap_entry_ns &&
                                   swap_entry_ns >= g_previous_swap_entry_ns
                               ? swap_entry_ns - g_previous_swap_entry_ns
                               : 0;
    uint64_t swap_ns = swap_return_ns >= host_swap_call_ns
                           ? swap_return_ns - host_swap_call_ns
                           : 0;
    uint64_t total_draws = frame->draw_arrays_calls +
                           frame->draw_elements_calls +
                           frame->draw_arrays_instanced_calls +
                           frame->draw_elements_instanced_calls;

    (void)fprintf(
        output,
        "{\"schema\":\"dfu_perf_v1\",\"event\":\"frame\","
        "\"frame\":%" PRIu64 ",\"swap_entry_ns\":%" PRIu64
        ",\"host_swap_call_ns\":%" PRIu64 ",\"swap_return_ns\":%" PRIu64
        ",\"frame_interval_ns\":%" PRIu64 ",\"swap_block_ns\":%" PRIu64
        ",\"drawable_width\":%d,\"drawable_height\":%d,"
        "\"draw_calls\":%" PRIu64 ",\"draw_arrays_calls\":%" PRIu64
        ",\"draw_elements_calls\":%" PRIu64
        ",\"draw_arrays_instanced_calls\":%" PRIu64
        ",\"draw_elements_instanced_calls\":%" PRIu64
        ",\"submitted_vertices\":%" PRIu64
        ",\"submitted_indices\":%" PRIu64
        ",\"estimated_triangles\":%" PRIu64
        ",\"use_program_calls\":%" PRIu64
        ",\"use_program_redundant\":%" PRIu64
        ",\"unique_programs\":%" PRIu64
        ",\"active_texture_calls\":%" PRIu64
        ",\"active_texture_redundant\":%" PRIu64
        ",\"bind_texture_calls\":%" PRIu64
        ",\"bind_texture_redundant\":%" PRIu64
        ",\"unique_textures\":%" PRIu64
        ",\"bind_buffer_calls\":%" PRIu64
        ",\"bind_buffer_redundant\":%" PRIu64
        ",\"bind_framebuffer_calls\":%" PRIu64
        ",\"bind_framebuffer_redundant\":%" PRIu64
        ",\"framebuffer_switches\":%" PRIu64
        ",\"viewport_calls\":%" PRIu64
        ",\"viewport_redundant\":%" PRIu64
        ",\"scissor_calls\":%" PRIu64
        ",\"scissor_redundant\":%" PRIu64
        ",\"enable_calls\":%" PRIu64 ",\"enable_redundant\":%" PRIu64
        ",\"disable_calls\":%" PRIu64 ",\"disable_redundant\":%" PRIu64
        ",\"blend_state_calls\":%" PRIu64
        ",\"blend_state_redundant\":%" PRIu64
        ",\"depth_state_calls\":%" PRIu64
        ",\"depth_state_redundant\":%" PRIu64
        ",\"cull_state_calls\":%" PRIu64
        ",\"cull_state_redundant\":%" PRIu64
        ",\"texture_parameter_calls\":%" PRIu64
        ",\"uniform_update_calls\":%" PRIu64
        ",\"tex_image_calls\":%" PRIu64
        ",\"tex_sub_image_calls\":%" PRIu64
        ",\"compressed_tex_image_calls\":%" PRIu64
        ",\"compressed_tex_sub_image_calls\":%" PRIu64
        ",\"texture_storage_calls\":%" PRIu64
        ",\"texture_upload_bytes\":%" PRIu64
        ",\"buffer_data_calls\":%" PRIu64
        ",\"buffer_data_bytes\":%" PRIu64
        ",\"buffer_sub_data_calls\":%" PRIu64
        ",\"buffer_sub_data_bytes\":%" PRIu64
        ",\"generate_mipmap_calls\":%" PRIu64
        ",\"finish_calls\":%" PRIu64 ",\"flush_calls\":%" PRIu64
        ",\"read_pixels_calls\":%" PRIu64
        ",\"read_pixels_bytes\":%" PRIu64
        ",\"map_buffer_calls\":%" PRIu64 ",\"fence_calls\":%" PRIu64
        ",\"wait_calls\":%" PRIu64 ",\"egl_wait_calls\":%" PRIu64
        ",\"gl_error_calls\":%" PRIu64
        ",\"gl_errors_nonzero\":%" PRIu64 ",\"clear_calls\":%" PRIu64
        ",\"blit_framebuffer_calls\":%" PRIu64
        ",\"blit_pixels\":%" PRIu64 ",\"copy_texture_calls\":%" PRIu64
        ",\"copy_texture_pixels\":%" PRIu64
        ",\"renderbuffer_storage_calls\":%" PRIu64
        ",\"renderbuffer_storage_pixels\":%" PRIu64
        ",\"renderbuffer_storage_samples\":%" PRIu64
        ",\"blended_draws\":%" PRIu64
        ",\"depth_test_disabled_draws\":%" PRIu64
        ",\"depth_write_disabled_draws\":%" PRIu64
        ",\"state_calls_total\":%" PRIu64
        ",\"state_calls_redundant\":%" PRIu64
        ",\"viewport\":[%d,%d,%d,%d],\"scissor\":[%d,%d,%d,%d],"
        "\"current_program\":%u,\"current_framebuffer\":%u,"
        "\"blend_enabled\":%s,\"depth_test_enabled\":%s,"
        "\"depth_write_enabled\":%s,\"cull_enabled\":%s,"
        "\"program_bucket_overflow\":%" PRIu64
        ",\"unique_program_overflow\":%" PRIu64
        ",\"unique_texture_overflow\":%" PRIu64
        ",\"touched_texture_overflow\":%" PRIu64 ",\"programs\":[",
        g_frame_number, swap_entry_ns, host_swap_call_ns, swap_return_ns,
        interval_ns, swap_ns, drawable_width, drawable_height, total_draws,
        frame->draw_arrays_calls, frame->draw_elements_calls,
        frame->draw_arrays_instanced_calls,
        frame->draw_elements_instanced_calls, frame->submitted_vertices,
        frame->submitted_indices, frame->estimated_triangles,
        frame->use_program_calls, frame->use_program_redundant,
        frame->unique_programs, frame->active_texture_calls,
        frame->active_texture_redundant, frame->bind_texture_calls,
        frame->bind_texture_redundant, frame->unique_textures,
        frame->bind_buffer_calls, frame->bind_buffer_redundant,
        frame->bind_framebuffer_calls, frame->bind_framebuffer_redundant,
        frame->framebuffer_switches, frame->viewport_calls,
        frame->viewport_redundant, frame->scissor_calls,
        frame->scissor_redundant, frame->enable_calls,
        frame->enable_redundant, frame->disable_calls,
        frame->disable_redundant, frame->blend_state_calls,
        frame->blend_state_redundant, frame->depth_state_calls,
        frame->depth_state_redundant, frame->cull_state_calls,
        frame->cull_state_redundant, frame->texture_parameter_calls,
        frame->uniform_update_calls, frame->tex_image_calls,
        frame->tex_sub_image_calls, frame->compressed_tex_image_calls,
        frame->compressed_tex_sub_image_calls, frame->texture_storage_calls,
        frame->texture_upload_bytes, frame->buffer_data_calls,
        frame->buffer_data_bytes, frame->buffer_sub_data_calls,
        frame->buffer_sub_data_bytes, frame->generate_mipmap_calls,
        frame->finish_calls, frame->flush_calls, frame->read_pixels_calls,
        frame->read_pixels_bytes, frame->map_buffer_calls, frame->fence_calls,
        frame->wait_calls, frame->egl_wait_calls, frame->gl_error_calls,
        frame->gl_errors_nonzero, frame->clear_calls,
        frame->blit_framebuffer_calls, frame->blit_pixels,
        frame->copy_texture_calls, frame->copy_texture_pixels,
        frame->renderbuffer_storage_calls, frame->renderbuffer_storage_pixels,
        frame->renderbuffer_storage_samples, frame->blended_draws,
        frame->depth_test_disabled_draws,
        frame->depth_write_disabled_draws, frame->state_calls_total,
        frame->state_calls_redundant, frame->viewport[0], frame->viewport[1],
        frame->viewport[2], frame->viewport[3], frame->scissor[0],
        frame->scissor[1], frame->scissor[2], frame->scissor[3],
        frame->current_program, frame->current_framebuffer,
        frame->blend_enabled ? "true" : "false",
        frame->depth_test_enabled ? "true" : "false",
        frame->depth_write_enabled ? "true" : "false",
        frame->cull_enabled ? "true" : "false",
        frame->program_bucket_overflow, frame->unique_program_overflow,
        frame->unique_texture_overflow, g_touched_texture_overflow);
    for (size_t index = 0; index < frame->program_count; ++index) {
        const dfu_perf_program_frame *program = &frame->programs[index];
        if (index)
            fputc(',', output);
        (void)fprintf(
            output,
            "{\"program\":%u,\"uses\":%" PRIu64
            ",\"draws\":%" PRIu64
            ",\"triangles\":%" PRIu64 ",\"blended_draws\":%" PRIu64
            ",\"depth_test_disabled_draws\":%" PRIu64
            ",\"depth_write_disabled_draws\":%" PRIu64
            ",\"last_framebuffer\":%u,\"last_texture_2d\":%u,"
            "\"last_texture_2d_array\":%u}",
            program->program, program->uses, program->draws,
            program->triangles,
            program->blended_draws, program->depth_test_disabled_draws,
            program->depth_write_disabled_draws, program->last_framebuffer,
            program->last_texture_2d, program->last_texture_2d_array);
    }
    fputs("],\"distinct_viewports\":[", output);
    for (size_t index = 0; index < frame->viewport_count; ++index) {
        if (index)
            fputc(',', output);
        (void)fprintf(output, "[%d,%d,%d,%d]",
                      frame->viewports[index][0], frame->viewports[index][1],
                      frame->viewports[index][2], frame->viewports[index][3]);
    }
    fputs("],\"framebuffer_viewports\":[", output);
    for (size_t index = 0; index < frame->framebuffer_viewport_count;
         ++index) {
        const dfu_perf_framebuffer_viewport *item =
            &frame->framebuffer_viewports[index];
        if (index)
            fputc(',', output);
        (void)fprintf(
            output,
            "{\"framebuffer\":%u,\"rect\":[%d,%d,%d,%d],"
            "\"calls\":%" PRIu64 "}",
            item->framebuffer, item->rect[0], item->rect[1], item->rect[2],
            item->rect[3], item->calls);
    }
    (void)fprintf(output,
                  "],\"viewport_overflow\":%" PRIu64
                  ",\"framebuffer_viewport_overflow\":%" PRIu64 "}\n",
                  frame->viewport_overflow,
                  frame->framebuffer_viewport_overflow);
}

static void emit_gpu_timer_events(FILE *output)
{
    if (!output)
        return;
    for (size_t index = 0; index < g_gpu_timer_event_count; ++index) {
        const dfu_perf_gpu_timer_event *event = &g_gpu_timer_events[index];

        (void)fprintf(output,
                      "{\"schema\":\"dfu_perf_v1\","
                      "\"event\":\"gpu_timer\",\"monotonic_ns\":%" PRIu64
                      ",\"frame\":%" PRIu64 ",\"gpu_time_ns\":%" PRIu64
                      ",\"disjoint\":%s}\n",
                      monotonic_ns(), event->frame, event->elapsed_ns,
                      event->disjoint ? "true" : "false");
    }
}

void dfu_perf_observatory_note_swap(void *logical_context,
                                    uint64_t swap_entry_ns,
                                    uint64_t host_swap_call_ns,
                                    uint64_t swap_return_ns,
                                    int drawable_width,
                                    int drawable_height)
{
    dfu_perf_frame_counters frame;
    uint64_t swap_ns;
    int first_frame = 0;
    (void)logical_context;

    (void)pthread_once(&g_init_once, init_observatory);
    if (!g_enabled &&
        __atomic_load_n(&g_dashboard_visible, __ATOMIC_RELAXED) == 0)
        return;
    if (g_completed_frame_valid) {
        memcpy(&frame, &g_completed_frame, sizeof(frame));
        g_completed_frame_valid = 0;
    } else {
        /* Keep direct unit-test callers and any provider path that omits the
         * explicit guest boundary honest. */
        collect_context_frames(&frame);
        attach_latest_gpu_time(&frame);
        ++g_frame_number;
        publish_live_frame(&frame);
    }
    swap_ns = swap_return_ns >= host_swap_call_ns
                  ? swap_return_ns - host_swap_call_ns
                  : 0;
    pthread_mutex_lock(&g_live_lock);
    if (g_live_frame.valid && g_live_frame.frame_number == g_frame_number) {
        g_live_frame.swap_ns = swap_ns;
        g_live_frame.available |= DFU_PERF_LIVE_SWAP;
    }
    pthread_mutex_unlock(&g_live_lock);
    if (g_enabled)
        first_frame = __sync_bool_compare_and_swap(&g_first_frame_receipt,
                                                   0, 1);
    if (first_frame)
        (void)fprintf(stderr,
                      "PERF_FRAME_FIRST_RECORD frame=%" PRIu64
                      " draws=%" PRIu64 " dims=%dx%d output=%s\n",
                      g_frame_number, frame_draw_count(&frame), drawable_width,
                      drawable_height, g_log ? "open" : "closed");
    if (g_enabled) {
        pthread_mutex_lock(&g_log_lock);
        if (g_log) {
            flush_event_queue_locked();
            emit_gpu_timer_events(g_log);
            emit_frame(g_log, &frame, swap_entry_ns, host_swap_call_ns,
                       swap_return_ns, drawable_width, drawable_height);
            ++g_log_frame_records;
            if (!g_texture_inventory_emitted) {
                for (size_t index = 0; index < DFU_PERF_MAX_TEXTURE_RECORDS;
                     ++index) {
                    if (g_textures[index].id)
                        emit_texture(g_log, &g_textures[index]);
                }
                g_texture_inventory_emitted = 1;
            } else {
                for (size_t index = 0; index < g_touched_texture_count;
                     ++index) {
                    dfu_perf_texture_record *texture =
                        texture_record(g_touched_textures[index], 0);
                    if (texture)
                        emit_texture(g_log, texture);
                }
            }
            /* One bounded flush per 60 presented frames makes a live sidecar
             * collection reliable without putting fflush on every frame. */
            if (first_frame || g_frame_number % 60u == 0u)
                (void)flush_log(first_frame ? "first_frame"
                                             : "periodic_frame");
            else if (ferror(g_log))
                report_output_failure("frame_write");
        }
        pthread_mutex_unlock(&g_log_lock);
    }
    g_gpu_timer_event_count = 0;
    g_previous_swap_entry_ns = swap_entry_ns;
    g_touched_texture_count = 0;
    g_touched_texture_overflow = 0;
    /* The interval after guest_frame_end belongs to port overlays.  Discard
     * it before opening the next guest frame so overlay draws cannot leak into
     * live or formal guest-frame counters. */
    reset_all_context_frames();
    g_guest_frame_open = 1;
}

void dfu_perf_observatory_note_native_render(uint64_t frame,
                                             int render_return,
                                             uint64_t start_ns,
                                             uint64_t return_ns)
{
    if (!dfu_perf_observatory_enabled())
        return;
    pthread_mutex_lock(&g_log_lock);
    if (g_log)
        (void)fprintf(g_log,
                      "{\"schema\":\"dfu_perf_v1\",\"event\":\"native_render\","
                      "\"frame\":%" PRIu64 ",\"start_ns\":%" PRIu64
                      ",\"return_ns\":%" PRIu64 ",\"duration_ns\":%" PRIu64
                      ",\"return\":%s}\n",
                      frame, start_ns, return_ns,
                      return_ns >= start_ns ? return_ns - start_ns : 0,
                      render_return ? "true" : "false");
    pthread_mutex_unlock(&g_log_lock);
}

void dfu_perf_observatory_note_swap_interval(int requested_interval,
                                             int accepted)
{
    if (!dfu_perf_observatory_enabled())
        return;
    pthread_mutex_lock(&g_log_lock);
    if (g_log)
        (void)fprintf(g_log,
                      "{\"schema\":\"dfu_perf_v1\","
                      "\"event\":\"swap_interval\",\"monotonic_ns\":%" PRIu64
                      ",\"requested_interval\":%d,\"accepted\":%s}\n",
                      monotonic_ns(), requested_interval,
                      accepted ? "true" : "false");
    pthread_mutex_unlock(&g_log_lock);
}

static void *lookup_symbol(void *handle, const char *name)
{
    return handle && name ? dlsym(handle, name) : NULL;
}

static void *lookup_gpu_symbol(void *handle, const char *name)
{
    void *address = lookup_symbol(handle, name);

    if (!address && g_egl_get_proc_address)
        address = (void *)g_egl_get_proc_address(name);
    return address;
}

static int extension_present(const char *extensions, const char *name)
{
    size_t length;
    const char *cursor;
    if (!extensions || !name || !*name)
        return 0;
    length = strlen(name);
    cursor = extensions;
    while ((cursor = strstr(cursor, name)) != NULL) {
        if ((cursor == extensions || cursor[-1] == ' ') &&
            (cursor[length] == '\0' || cursor[length] == ' '))
            return 1;
        cursor += length;
    }
    return 0;
}

static char *collect_extensions(gl_get_string_fn get_string,
                                gl_get_string_i_fn get_string_i,
                                gl_get_integerv_fn get_integer)
{
    int count = 0;
    size_t total = 1;
    char *result;
    size_t cursor = 0;

    if (get_string_i && get_integer) {
        get_integer(GL_NUM_EXTENSIONS, &count);
        if (count > 0 && count <= 4096) {
            for (int index = 0; index < count; ++index) {
                const unsigned char *item =
                    get_string_i(GL_EXTENSIONS, (unsigned)index);
                if (item)
                    total += strlen((const char *)item) + 1u;
            }
            result = malloc(total);
            if (!result)
                return NULL;
            for (int index = 0; index < count; ++index) {
                const unsigned char *item =
                    get_string_i(GL_EXTENSIONS, (unsigned)index);
                size_t length;
                if (!item)
                    continue;
                if (cursor)
                    result[cursor++] = ' ';
                length = strlen((const char *)item);
                memcpy(result + cursor, item, length);
                cursor += length;
            }
            result[cursor] = '\0';
            return result;
        }
    }
    if (get_string) {
        const unsigned char *text = get_string(GL_EXTENSIONS);
        if (text)
            return strdup((const char *)text);
    }
    return strdup("");
}

static void load_gpu_timer_functions(void *gles_handle,
                                     const char *extensions)
{
    if (g_gpu_timer_functions_ready ||
        !extension_present(extensions, "GL_EXT_disjoint_timer_query"))
        return;
    g_gl_gen_queries =
        (gl_gen_queries_fn)lookup_gpu_symbol(gles_handle, "glGenQueriesEXT");
    g_gl_delete_queries =
        (gl_delete_queries_fn)lookup_gpu_symbol(gles_handle,
                                                 "glDeleteQueriesEXT");
    g_gl_begin_query =
        (gl_begin_query_fn)lookup_gpu_symbol(gles_handle, "glBeginQueryEXT");
    g_gl_end_query =
        (gl_end_query_fn)lookup_gpu_symbol(gles_handle, "glEndQueryEXT");
    g_gl_get_query_object_uiv = (gl_get_query_object_uiv_fn)lookup_symbol(
        gles_handle, "glGetQueryObjectuivEXT");
    if (!g_gl_get_query_object_uiv)
        g_gl_get_query_object_uiv = (gl_get_query_object_uiv_fn)
            lookup_gpu_symbol(gles_handle, "glGetQueryObjectuivEXT");
    g_gl_get_query_object_ui64v =
        (gl_get_query_object_ui64v_fn)lookup_gpu_symbol(
            gles_handle, "glGetQueryObjectui64vEXT");
    g_gl_get_error = (gl_get_error_fn)lookup_symbol(gles_handle, "glGetError");
    if (!g_gl_get_error)
        g_gl_get_error = (gl_get_error_fn)lookup_gpu_symbol(gles_handle,
                                                            "glGetError");
    if (!g_gl_gen_queries || !g_gl_delete_queries || !g_gl_begin_query ||
        !g_gl_end_query || !g_gl_get_query_object_uiv ||
        !g_gl_get_query_object_ui64v || !g_gl_get_integerv || !g_gl_get_error)
        return;
    g_gpu_timer_functions_ready = 1;
    /* Allocate lazily on the first instrumented guest draw, not in the
     * startup/root context used only to collect capabilities. */
}

static void ensure_gpu_timer_queries(void)
{
    unsigned ids[DFU_PERF_GPU_QUERY_RING] = { 0 };
    int complete = 1;
    void *native;

    if (g_gpu_owner_context || g_gpu_unavailable_context ||
        !g_gpu_timer_functions_ready || !g_gl_gen_queries ||
        !g_gpu_current_context || !g_current_context)
        return;
    native = g_gpu_current_context();
    if (!native) return;
    g_gl_gen_queries((int)DFU_PERF_GPU_QUERY_RING, ids);
    for (size_t index = 0; index < DFU_PERF_GPU_QUERY_RING; ++index) {
        if (!ids[index])
            complete = 0;
    }
    if (!complete) {
        unsigned partial[DFU_PERF_GPU_QUERY_RING];
        int count = 0;
        for (size_t i = 0; i < DFU_PERF_GPU_QUERY_RING; ++i)
            if (ids[i]) partial[count++] = ids[i];
        if (count) g_gl_delete_queries(count, partial);
        /* Do not publish a half-initialized context as the owner: that would
         * pin it (and its getter) with no usable queries. Remember it as
         * unavailable so glGenQueries is not retried on every draw either. */
        g_gpu_unavailable_context = native;
        g_gpu_unavailable_logical = g_current_context->key;
        return;
    }
    /* Publish the owner only once the ring it owns actually exists. */
    g_gpu_owner_context = native;
    g_gpu_owner_logical = g_current_context->key;
    g_gpu_owner_thread = pthread_self();
    dfu_perf_gpu_timer_state_init(&g_gpu_timer_state, ids, 1);
    g_gpu_timer_supported = 1;
}

void dfu_perf_observatory_capture_gl_capabilities(void *gles_handle)
{
    gl_get_string_fn get_string;
    gl_get_string_i_fn get_string_i;
    int max_texture_size = 0;
    int max_texture_units = 0;
    int max_combined_units = 0;
    int max_renderbuffer_size = 0;
    int max_samples = 0;
    int sample_buffers = 0;
    int samples = 0;
    int max_color_attachments = 0;
    int max_draw_buffers = 0;
    int viewport[4] = {0};
    int compressed_count = 0;
    int compressed_formats[256];
    char *extensions;
    const char *vendor;
    const char *renderer;
    const char *version;
    const char *shading_language;

    (void)pthread_once(&g_init_once, init_observatory);
    if (!gles_handle || g_capabilities_emitted)
        return;
    get_string = (gl_get_string_fn)lookup_symbol(gles_handle, "glGetString");
    get_string_i =
        (gl_get_string_i_fn)lookup_symbol(gles_handle, "glGetStringi");
    g_gl_get_integerv =
        (gl_get_integerv_fn)lookup_symbol(gles_handle, "glGetIntegerv");
    if (!get_string || !g_gl_get_integerv)
        return;
    vendor = (const char *)get_string(GL_VENDOR);
    renderer = (const char *)get_string(GL_RENDERER);
    version = (const char *)get_string(GL_VERSION);
    shading_language = (const char *)get_string(GL_SHADING_LANGUAGE_VERSION);
    extensions = collect_extensions(get_string, get_string_i,
                                    g_gl_get_integerv);
    g_gl_get_integerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);
    g_gl_get_integerv(GL_MAX_TEXTURE_IMAGE_UNITS, &max_texture_units);
    g_gl_get_integerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS,
                      &max_combined_units);
    g_gl_get_integerv(GL_MAX_RENDERBUFFER_SIZE, &max_renderbuffer_size);
    g_gl_get_integerv(GL_MAX_SAMPLES, &max_samples);
    g_gl_get_integerv(GL_SAMPLE_BUFFERS, &sample_buffers);
    g_gl_get_integerv(GL_SAMPLES, &samples);
    g_gl_get_integerv(GL_MAX_COLOR_ATTACHMENTS, &max_color_attachments);
    g_gl_get_integerv(GL_MAX_DRAW_BUFFERS, &max_draw_buffers);
    g_gl_get_integerv(GL_VIEWPORT, viewport);
    g_gl_get_integerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &compressed_count);
    if (compressed_count < 0)
        compressed_count = 0;
    if (compressed_count > (int)(sizeof(compressed_formats) /
                                 sizeof(compressed_formats[0])))
        compressed_count =
            (int)(sizeof(compressed_formats) / sizeof(compressed_formats[0]));
    if (compressed_count)
        g_gl_get_integerv(GL_COMPRESSED_TEXTURE_FORMATS, compressed_formats);
    load_gpu_timer_functions(gles_handle, extensions ? extensions : "");
    if (truthy(getenv("DFU_PERF_MEMORY_ONLY")))
        fprintf(stderr, "DFU_NATIVE_GPU requested=%d functions=%d query_ring=%d asynchronous=1 driver_validation=PENDING\n",
                g_gpu_timing_requested, g_gpu_timer_functions_ready, g_gpu_timer_supported);
    pthread_mutex_lock(&g_log_lock);
    if (g_log) {
        fputs("{\"schema\":\"dfu_perf_v1\",\"event\":\"gl_capabilities\","
              "\"monotonic_ns\":",
              g_log);
        (void)fprintf(g_log, "%" PRIu64 ",\"vendor\":", monotonic_ns());
        json_string(g_log, vendor);
        fputs(",\"renderer\":", g_log);
        json_string(g_log, renderer);
        fputs(",\"version\":", g_log);
        json_string(g_log, version);
        fputs(",\"shading_language_version\":", g_log);
        json_string(g_log, shading_language);
        fputs(",\"extensions\":", g_log);
        json_string(g_log, extensions);
        (void)fprintf(
            g_log,
            ",\"max_texture_size\":%d,\"max_texture_image_units\":%d,"
            "\"max_combined_texture_image_units\":%d,"
            "\"max_renderbuffer_size\":%d,\"max_samples\":%d,"
            "\"default_sample_buffers\":%d,\"default_samples\":%d,"
            "\"max_color_attachments\":%d,\"max_draw_buffers\":%d,"
            "\"viewport\":[%d,%d,%d,%d],\"etc1\":%s,\"etc2\":%s,"
            "\"astc\":%s,\"s3tc\":%s,\"anisotropy\":%s,"
            "\"disjoint_timer_query\":%s,\"gpu_timer_enabled\":%s,"
            "\"compressed_texture_formats\":[",
            max_texture_size, max_texture_units, max_combined_units,
            max_renderbuffer_size, max_samples, sample_buffers, samples,
            max_color_attachments, max_draw_buffers, viewport[0], viewport[1],
            viewport[2], viewport[3],
            extension_present(extensions, "GL_OES_compressed_ETC1_RGB8_texture")
                ? "true"
                : "false",
            (version && strstr(version, "OpenGL ES 3")) ||
                    extension_present(extensions,
                                      "GL_ARB_ES3_compatibility")
                ? "true"
                : "false",
            extension_present(extensions,
                              "GL_KHR_texture_compression_astc_ldr") ||
                    extension_present(
                        extensions, "GL_OES_texture_compression_astc")
                ? "true"
                : "false",
            extension_present(extensions,
                              "GL_EXT_texture_compression_s3tc") ||
                    extension_present(extensions,
                                      "GL_EXT_texture_compression_dxt1")
                ? "true"
                : "false",
            extension_present(extensions,
                              "GL_EXT_texture_filter_anisotropic")
                ? "true"
                : "false",
            extension_present(extensions, "GL_EXT_disjoint_timer_query")
                ? "true"
                : "false",
            g_gpu_timer_supported ? "true" : "false");
        for (int index = 0; index < compressed_count; ++index) {
            if (index)
                fputc(',', g_log);
            (void)fprintf(g_log, "%d", compressed_formats[index]);
        }
        fputs("]}\n", g_log);
        (void)flush_log("gl_capabilities");
    }
    pthread_mutex_unlock(&g_log_lock);
    if (g_enabled)
        (void)fprintf(
            stderr,
            "PERF_GL_CAPABILITIES_RECORDED vendor=%s renderer=%s version=%s\n",
            vendor ? vendor : "", renderer ? renderer : "",
            version ? version : "");
    free(extensions);
    g_capabilities_emitted = 1;
}

void dfu_perf_gpu_timer_begin_if_needed(void)
{
    (void)pthread_once(&g_init_once, init_observatory);
    if (!g_gpu_timing_requested)
        return;
    pthread_mutex_lock(&g_gpu_lock);
    ensure_gpu_timer_queries();
    if (!g_gpu_timer_supported || !gpu_owner_current() || !g_guest_frame_open ||
        g_gpu_timer_state.active) {
        pthread_mutex_unlock(&g_gpu_lock);
        return;
    }
    /* One injection point per frame: the error queue is only touched here. */
    if (!gpu_error_queue_clear()) {
        ++g_gpu_guest_error_skips;
        pthread_mutex_unlock(&g_gpu_lock);
        return;
    }
    if (gpu_guest_query_active()) {
        ++g_gpu_guest_query_skips;
        pthread_mutex_unlock(&g_gpu_lock);
        return;
    }
    if (dfu_perf_gpu_timer_state_begin(&g_gpu_timer_state, g_frame_number + 1u)) {
        g_gl_begin_query(GL_TIME_ELAPSED_EXT,
                         g_gpu_timer_state.query_ids[g_gpu_timer_state.active_slot]);
        gpu_drain_injected_errors();
    }
    pthread_mutex_unlock(&g_gpu_lock);
}

static void poll_gpu_queries(void)
{
    if (!g_gpu_timer_supported || !gpu_owner_current())
        return;
    for (size_t index = 0; index < DFU_PERF_GPU_QUERY_RING; ++index) {
        unsigned available = 0;
        int disjoint = 0;
        uint64_t elapsed = 0;
        if ((g_gpu_timer_state.pending_mask &
             (UINT32_C(1) << (unsigned)index)) == 0u)
            continue;
        g_gl_get_query_object_uiv(g_gpu_timer_state.query_ids[index],
                                  GL_QUERY_RESULT_AVAILABLE_EXT,
                                  &available);
        if (!available)
            continue;
        g_gl_get_integerv(GL_GPU_DISJOINT_EXT, &disjoint);
        if (!disjoint)
            g_gl_get_query_object_ui64v(g_gpu_timer_state.query_ids[index],
                                        GL_QUERY_RESULT_EXT,
                                        &elapsed);
        if (dfu_perf_gpu_timer_state_poll(&g_gpu_timer_state, index, 1,
                                          disjoint, elapsed) &&
            g_gpu_timer_event_count < DFU_PERF_GPU_QUERY_RING) {
            dfu_perf_gpu_timer_event *event =
                &g_gpu_timer_events[g_gpu_timer_event_count++];
            event->frame = g_gpu_timer_state.query_frames[index];
            event->elapsed_ns = elapsed;
            event->disjoint = disjoint != 0;
            dfu_frame_trace_gpu(event->frame, elapsed, disjoint);
        }
    }
    /* Polling issues driver calls too; never leave their errors behind. */
    gpu_drain_injected_errors();
}

void dfu_perf_observatory_guest_frame_end(void)
{
    int graph_enabled = dfu_perf_render_graph_enabled();

    (void)pthread_once(&g_init_once, init_observatory);
    if (!g_enabled &&
        __atomic_load_n(&g_dashboard_visible, __ATOMIC_RELAXED) == 0)
    {
        if (graph_enabled)
            dfu_perf_render_graph_frame_end();
        return;
    }
    if (g_completed_frame_valid)
        return;
    if (g_gpu_timing_requested) {
        pthread_mutex_lock(&g_gpu_lock);
        if (gpu_owner_current()) {
            if (g_gpu_timer_state.active) {
                g_gl_end_query(GL_TIME_ELAPSED_EXT);
                (void)dfu_perf_gpu_timer_state_end(&g_gpu_timer_state);
                gpu_drain_injected_errors();
            }
            poll_gpu_queries();
        }
        pthread_mutex_unlock(&g_gpu_lock);
    }
    collect_context_frames(&g_completed_frame);
    attach_latest_gpu_time(&g_completed_frame);
    ++g_frame_number;
    g_completed_frame_valid = 1;
    g_guest_frame_open = 0;
    publish_live_frame(&g_completed_frame);
    if (graph_enabled)
        dfu_perf_render_graph_frame_end();
    /* The next accounting interval is reserved for port overlays.  It is
     * discarded after host presentation, so neither overlay draws nor their
     * state can enter the guest-frame snapshot above. */
    reset_all_context_frames();
}

void dfu_perf_observatory_get_frame_snapshot(
    dfu_perf_frame_counters *snapshot)
{
    if (!snapshot)
        return;
    memset(snapshot, 0, sizeof(*snapshot));
    if (!dfu_perf_observatory_enabled())
        return;
    for (size_t index = 0; index < DFU_PERF_MAX_CONTEXTS; ++index) {
        if (g_contexts[index].in_use)
            merge_frame(snapshot, &g_contexts[index].frame);
    }
    attach_latest_gpu_time(snapshot);
}

void dfu_perf_observatory_get_live_frame_snapshot(
    dfu_perf_live_frame_snapshot *snapshot)
{
    if (!snapshot)
        return;
    pthread_mutex_lock(&g_live_lock);
    *snapshot = g_live_frame;
    pthread_mutex_unlock(&g_live_lock);
}

void dfu_perf_observatory_test_reset(void)
{
    (void)pthread_once(&g_init_once, init_observatory);
    g_enabled = 1;
    __atomic_store_n(&g_dashboard_visible, 0, __ATOMIC_RELAXED);
    memset(g_contexts, 0, sizeof(g_contexts));
    memset(g_textures, 0, sizeof(g_textures));
    memset(g_shaders, 0, sizeof(g_shaders));
    memset(g_programs, 0, sizeof(g_programs));
    g_current_context = context_for_key((void *)(uintptr_t)1u, 1);
    memset(&g_completed_frame, 0, sizeof(g_completed_frame));
    g_completed_frame_valid = 0;
    pthread_mutex_lock(&g_live_lock);
    memset(&g_live_frame, 0, sizeof(g_live_frame));
    pthread_mutex_unlock(&g_live_lock);
    g_guest_frame_open = 1;
    g_frame_number = 0;
    g_previous_swap_entry_ns = 0;
    g_touched_texture_count = 0;
    g_touched_texture_overflow = 0;
    dfu_perf_gpu_timer_state_reset(&g_gpu_timer_state);
    g_gpu_timer_event_count = 0;
    dfu_perf_render_graph_test_reset();
}

void dfu_perf_observatory_test_snapshot(dfu_perf_frame_counters *snapshot,
                                        int reset_after_snapshot)
{
    if (!snapshot)
        return;
    memset(snapshot, 0, sizeof(*snapshot));
    for (size_t index = 0; index < DFU_PERF_MAX_CONTEXTS; ++index) {
        if (!g_contexts[index].in_use)
            continue;
        merge_frame(snapshot, &g_contexts[index].frame);
        if (reset_after_snapshot)
            reset_context_frame(&g_contexts[index]);
    }
    snapshot->gpu_time_ns = g_gpu_timer_state.latest_time_ns;
    snapshot->gpu_time_frame = g_gpu_timer_state.latest_frame;
    snapshot->gpu_time_valid = g_gpu_timer_state.latest_valid;
    snapshot->gpu_time_disjoint = g_gpu_timer_state.latest_disjoint;
}
