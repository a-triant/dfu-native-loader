/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Opt-in guest GLES performance observatory.
 *
 * Unobserved functions retain their raw provider pointers. The qualified live
 * draw route stays wrapped even with capture/dashboard hidden, so a later OSD
 * activation works; its accounting is consumer-gated. Sync timing wrappers
 * require their separate timing/trace opt-in. Enabled formal capture updates
 * fixed accounting state and serializes at authentic guest swap boundaries.
 * Memory-only mode suppresses formal frame/shader sinks. */
#ifndef DFU_PERF_OBSERVATORY_H
#define DFU_PERF_OBSERVATORY_H

#include <stddef.h>
#include <stdint.h>

#define DFU_PERF_SCHEMA_VERSION 1u
#define DFU_PERF_MAX_PROGRAMS_PER_FRAME 128u
#define DFU_PERF_MAX_TEXTURES_PER_FRAME 256u
#define DFU_PERF_MAX_VIEWPORTS_PER_FRAME 8u
#define DFU_PERF_MAX_FRAMEBUFFER_VIEWPORTS_PER_FRAME 16u
#define DFU_PERF_GPU_QUERY_RING 4u

/* Live dashboard data is a separate bounded path from the opt-in formal
 * capture stream.  These bits describe the last finalized guest frame. */
enum {
    DFU_PERF_LIVE_RENDER_COUNTERS = 1u << 0,
    DFU_PERF_LIVE_SWAP = 1u << 1,
    DFU_PERF_LIVE_GPU_TIME = 1u << 2,
};

enum {
    DFU_PERF_SYNC_FINISH = 1,
    DFU_PERF_SYNC_FLUSH,
    DFU_PERF_SYNC_READ_PIXELS,
    DFU_PERF_SYNC_MAP_BUFFER,
    DFU_PERF_SYNC_FENCE,
    DFU_PERF_SYNC_WAIT,
    DFU_PERF_SYNC_EGL_WAIT,
};

typedef struct dfu_perf_program_frame {
    uint32_t program;
    uint64_t uses;
    uint64_t draws;
    uint64_t triangles;
    uint64_t blended_draws;
    uint64_t depth_test_disabled_draws;
    uint64_t depth_write_disabled_draws;
    uint32_t last_framebuffer;
    uint32_t last_texture_2d;
    uint32_t last_texture_2d_array;
} dfu_perf_program_frame;

typedef struct dfu_perf_framebuffer_viewport {
    uint32_t framebuffer;
    int rect[4];
    uint64_t calls;
} dfu_perf_framebuffer_viewport;

typedef struct dfu_perf_frame_counters {
    uint64_t draw_arrays_calls;
    uint64_t draw_elements_calls;
    uint64_t draw_arrays_instanced_calls;
    uint64_t draw_elements_instanced_calls;
    uint64_t submitted_vertices;
    uint64_t submitted_indices;
    uint64_t estimated_triangles;

    uint64_t use_program_calls;
    uint64_t use_program_redundant;
    uint64_t unique_programs;
    uint64_t active_texture_calls;
    uint64_t active_texture_redundant;
    uint64_t bind_texture_calls;
    uint64_t bind_texture_redundant;
    uint64_t unique_textures;
    uint64_t bind_buffer_calls;
    uint64_t bind_buffer_redundant;
    uint64_t bind_framebuffer_calls;
    uint64_t bind_framebuffer_redundant;
    uint64_t framebuffer_switches;
    uint64_t viewport_calls;
    uint64_t viewport_redundant;
    uint64_t scissor_calls;
    uint64_t scissor_redundant;
    uint64_t enable_calls;
    uint64_t enable_redundant;
    uint64_t disable_calls;
    uint64_t disable_redundant;
    uint64_t blend_state_calls;
    uint64_t blend_state_redundant;
    uint64_t depth_state_calls;
    uint64_t depth_state_redundant;
    uint64_t cull_state_calls;
    uint64_t cull_state_redundant;
    uint64_t texture_parameter_calls;
    uint64_t uniform_update_calls;

    uint64_t tex_image_calls;
    uint64_t tex_sub_image_calls;
    uint64_t compressed_tex_image_calls;
    uint64_t compressed_tex_sub_image_calls;
    uint64_t texture_storage_calls;
    uint64_t texture_upload_bytes;
    uint64_t buffer_data_calls;
    uint64_t buffer_data_bytes;
    uint64_t buffer_sub_data_calls;
    uint64_t buffer_sub_data_bytes;
    uint64_t generate_mipmap_calls;

    uint64_t finish_calls;
    uint64_t flush_calls;
    uint64_t read_pixels_calls;
    uint64_t read_pixels_bytes;
    uint64_t map_buffer_calls;
    uint64_t fence_calls;
    uint64_t wait_calls;
    uint64_t egl_wait_calls;
    uint64_t gl_error_calls;
    uint64_t gl_errors_nonzero;

    uint64_t clear_calls;
    uint64_t blit_framebuffer_calls;
    uint64_t blit_pixels;
    uint64_t copy_texture_calls;
    uint64_t copy_texture_pixels;
    uint64_t renderbuffer_storage_calls;
    uint64_t renderbuffer_storage_pixels;
    uint64_t renderbuffer_storage_samples;

    uint64_t blended_draws;
    uint64_t depth_test_disabled_draws;
    uint64_t depth_write_disabled_draws;
    uint64_t state_calls_total;
    uint64_t state_calls_redundant;

    int viewport[4];
    size_t viewport_count;
    int viewports[DFU_PERF_MAX_VIEWPORTS_PER_FRAME][4];
    uint64_t viewport_overflow;
    size_t framebuffer_viewport_count;
    dfu_perf_framebuffer_viewport
        framebuffer_viewports[DFU_PERF_MAX_FRAMEBUFFER_VIEWPORTS_PER_FRAME];
    uint64_t framebuffer_viewport_overflow;
    int scissor[4];
    uint32_t current_program;
    uint32_t current_framebuffer;
    int blend_enabled;
    int depth_test_enabled;
    int depth_write_enabled;
    int cull_enabled;

    uint64_t program_bucket_overflow;
    uint64_t unique_program_overflow;
    uint64_t unique_texture_overflow;
    size_t program_count;
    dfu_perf_program_frame programs[DFU_PERF_MAX_PROGRAMS_PER_FRAME];
    /* Latest completed asynchronous timer result.  These fields are kept
     * outside the serialized frame schema so the existing capture stream is
     * unchanged. */
    uint64_t gpu_time_ns;
    uint64_t gpu_time_frame;
    int gpu_time_valid;
    int gpu_time_disjoint;
} dfu_perf_frame_counters;

/* Fixed-size asynchronous GPU timer state.  Production uses the same state
 * machine as these host-test contracts: begin never waits, end only closes
 * the active query, and poll leaves unavailable queries pending. */
typedef struct dfu_perf_gpu_timer_state {
    unsigned query_ids[DFU_PERF_GPU_QUERY_RING];
    uint64_t query_frames[DFU_PERF_GPU_QUERY_RING];
    unsigned pending_mask;
    size_t next;
    size_t active_slot;
    int active;
    uint64_t active_frame;
    int supported;
    uint64_t latest_time_ns;
    uint64_t latest_frame;
    int latest_valid;
    int latest_disjoint;
} dfu_perf_gpu_timer_state;

void dfu_perf_gpu_timer_state_init(dfu_perf_gpu_timer_state *state,
                                   const unsigned *query_ids, int supported);
void dfu_perf_gpu_timer_state_reset(dfu_perf_gpu_timer_state *state);
int dfu_perf_gpu_timer_state_begin(dfu_perf_gpu_timer_state *state,
                                   uint64_t frame);
int dfu_perf_gpu_timer_state_end(dfu_perf_gpu_timer_state *state);
int dfu_perf_gpu_timer_state_poll(dfu_perf_gpu_timer_state *state,
                                  size_t slot, int available, int disjoint,
                                  uint64_t elapsed_ns);

/* Cached activation.  Supported opt-ins are DFU_PERF_CAPTURE=1 and the
 * canonical diagnostic marker beneath absolute DFU_RUNTIME_DIR.  Activation
 * keeps in-memory accounting alive even if the optional file writer fails. */
int dfu_perf_observatory_enabled(void);
int dfu_perf_observatory_shader_capture_enabled(void);
int dfu_perf_observatory_gpu_timing_enabled(void);
/* Dashboard visibility gates the separate fixed in-memory live accounting
 * path.  It never enables the formal capture sink or changes its schema. */
void dfu_perf_observatory_set_dashboard_visible(int visible);
typedef void (*dfu_perf_egl_proc_address_fn)(void);
typedef dfu_perf_egl_proc_address_fn (*dfu_perf_egl_get_proc_address_fn)(
    const char *name);
void dfu_perf_observatory_set_egl_get_proc_address(
    dfu_perf_egl_get_proc_address_fn lookup);

/* Formal capture keeps its existing opt-in sink and schema.  Production lookup
 * also installs a small fixed live-counter veneer for selected render symbols;
 * its accounting is dormant until the dashboard is visible. */
void *dfu_perf_observatory_lookup(const char *name, void *raw_address);
void *dfu_perf_observatory_lookup_route(const char *name, void *raw_address,
                                        const char *route);
void dfu_perf_observatory_note_wrapper_route(const char *route);
void *dfu_perf_observatory_lookup_for_mode(const char *name,
                                           void *raw_address, int enabled);

void dfu_perf_observatory_set_context(void *logical_context);
/* Raw provider getter, installed before guest threads. Queries use one
 * explicitly owned native context/thread; unsupported owners stay unavailable.
 * Release is safe only for that actually current owner and never waits. */
void dfu_perf_observatory_set_current_context_getter(void *(*getter)(void));
void dfu_perf_observatory_release_current_queries(void);
/* Terminal file-only close before intentional _exit. No initialization,
 * GL calls, worker retirement or provider destruction; idempotent. */
void dfu_perf_observatory_finish_output(void);
void dfu_perf_observatory_destroy_context(void *logical_context);
void dfu_perf_observatory_capture_gl_capabilities(void *gles_handle);
void dfu_perf_observatory_note_swap(void *logical_context,
                                    uint64_t swap_entry_ns,
                                    uint64_t host_swap_call_ns,
                                    uint64_t swap_return_ns,
                                    int drawable_width,
                                    int drawable_height);
void dfu_perf_observatory_note_native_render(uint64_t frame,
                                             int render_return,
                                             uint64_t start_ns,
                                             uint64_t return_ns);
void dfu_perf_observatory_note_swap_interval(int requested_interval,
                                             int accepted);
/* End the guest query, finalize guest counters, and publish a bounded live
 * snapshot before port-owned overlays draw. */
void dfu_perf_observatory_guest_frame_end(void);
/* Read the current formal-accounting frame without resetting the capture
 * stream.  This API remains formal-capture scoped; use the small live API for
 * the dashboard. */
void dfu_perf_observatory_get_frame_snapshot(
    dfu_perf_frame_counters *snapshot);

typedef struct dfu_perf_live_frame_snapshot {
    uint64_t frame_number;
    uint64_t draw_calls;
    uint64_t triangles;
    uint64_t program_switches;
    uint64_t texture_binds;
    uint64_t framebuffer_switches;
    uint64_t state_calls;
    uint64_t redundant_state_calls;
    uint64_t texture_upload_bytes;
    uint64_t buffer_upload_bytes;
    uint64_t blended_draws;
    uint64_t swap_ns;
    uint64_t gpu_time_ns;
    unsigned available;
    int valid;
} dfu_perf_live_frame_snapshot;

/* Always-live, in-memory dashboard snapshot.  It is independent of
 * frames.jsonl, capture activation, shader capture, and formal benchmarks. */
void dfu_perf_observatory_get_live_frame_snapshot(
    dfu_perf_live_frame_snapshot *snapshot);

/* Accounting entry points used only by the GL veneer.  None dispatch a GL
 * call and none allocate on a draw/state hot path. */
void dfu_perf_account_draw(unsigned mode, int count, int instances,
                           int indexed);
void dfu_perf_account_use_program(unsigned program);
void dfu_perf_account_active_texture(unsigned texture);
void dfu_perf_account_bind_texture(unsigned target, unsigned texture);
void dfu_perf_account_delete_textures(int count, const unsigned *textures);
void dfu_perf_account_bind_buffer(unsigned target, unsigned buffer);
void dfu_perf_account_bind_framebuffer(unsigned target, unsigned framebuffer);
void dfu_perf_account_viewport(int x, int y, int width, int height);
void dfu_perf_account_scissor(int x, int y, int width, int height);
void dfu_perf_account_enable(unsigned capability, int enabled);
void dfu_perf_account_blend_func(unsigned src_rgb, unsigned dst_rgb,
                                 unsigned src_alpha, unsigned dst_alpha);
void dfu_perf_account_blend_equation(unsigned rgb, unsigned alpha);
void dfu_perf_account_depth_mask(unsigned char enabled);
void dfu_perf_account_depth_func(unsigned function);
void dfu_perf_account_cull_face(unsigned mode);
void dfu_perf_account_front_face(unsigned mode);
void dfu_perf_account_texture_parameter(void);
void dfu_perf_account_uniform_update(void);
void dfu_perf_account_buffer_upload(int sub_data, ptrdiff_t size);
void dfu_perf_account_texture_upload(unsigned target, int level,
                                     unsigned internal_format, int width,
                                     int height, int depth, unsigned format,
                                     unsigned type, ptrdiff_t image_size,
                                     int compressed, int sub_image,
                                     int immutable_levels);
void dfu_perf_account_generate_mipmap(unsigned target);
void dfu_perf_account_sync(unsigned kind, uint64_t bytes);
void dfu_perf_account_gl_error(unsigned error);
void dfu_perf_account_clear(void);
void dfu_perf_account_blit(int src_x0, int src_y0, int src_x1, int src_y1,
                           int dst_x0, int dst_y0, int dst_x1, int dst_y1);
void dfu_perf_account_copy_texture(int width, int height);
void dfu_perf_account_renderbuffer_storage(int width, int height,
                                           int samples,
                                           unsigned internal_format);
void dfu_perf_account_shader_create(unsigned shader, unsigned type);
void dfu_perf_account_shader_source(unsigned shader, int count,
                                    const char *const *strings,
                                    const int *lengths);
void dfu_perf_account_shader_compile(unsigned shader, uint64_t duration_ns);
void dfu_perf_account_shader_delete(unsigned shader);
void dfu_perf_account_program_create(unsigned program);
void dfu_perf_account_program_attach(unsigned program, unsigned shader);
void dfu_perf_account_program_link(unsigned program, uint64_t duration_ns);
void dfu_perf_account_program_delete(unsigned program);
void dfu_perf_gpu_timer_begin_if_needed(void);

/* Pure/test contracts. */
uint64_t dfu_perf_estimate_texture_bytes(unsigned internal_format,
                                         unsigned format, unsigned type,
                                         int width, int height, int depth);
uint64_t dfu_perf_estimate_triangles(unsigned mode, int count,
                                     int instances);
void dfu_perf_observatory_test_reset(void);
void dfu_perf_observatory_test_snapshot(dfu_perf_frame_counters *snapshot,
                                        int reset_after_snapshot);

#endif /* DFU_PERF_OBSERVATORY_H */
