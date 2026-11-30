/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Opt-in render-target producer/consumer trace.
 *
 * This module deliberately records object identities and dimensions only. It
 * never reads pixels, shader source, user text, or owner asset contents. The
 * fixed event ring is dormant unless DFU_PHASE50_RENDER_GRAPH=1 or the
 * phase50-render-graph.enabled marker is present below DFU_RUNTIME_DIR.
 */
#ifndef DFU_PERF_RENDER_GRAPH_H
#define DFU_PERF_RENDER_GRAPH_H

#include <stddef.h>
/* Terminal file-only finalization; safe before _exit without running atexit
 * or initializing this optional sink. Does not establish guest quiescence. */
void dfu_perf_render_graph_finish_output(void);
#include <stdint.h>

#define DFU_PERF_RENDER_GRAPH_SCHEMA_VERSION 1u
#define DFU_PERF_RENDER_GRAPH_MAX_EVENTS 1024u
#define DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES 8u
#define DFU_PERF_RENDER_GRAPH_WINDOW_MARKER \
    "phase50-render-graph-window.enabled"

typedef struct dfu_perf_render_graph_snapshot {
    uint64_t frame_number;
    uint64_t draws_seen;
    uint64_t events_recorded;
    uint64_t events_dropped;
    uint64_t blits_seen;
    uint32_t last_framebuffer;
    uint32_t last_program;
    uint32_t last_color_texture;
    uint32_t last_color_renderbuffer;
    uint32_t last_depth_texture;
    uint32_t last_depth_renderbuffer;
    uint32_t last_stencil_texture;
    uint32_t last_stencil_renderbuffer;
    int last_color_width;
    int last_color_height;
    int last_viewport[4];
    int last_blend_enabled;
    int last_depth_test_enabled;
    int last_depth_write_enabled;
    int last_cull_enabled;
    uint32_t last_sampled_textures[DFU_PERF_RENDER_GRAPH_MAX_SAMPLED_TEXTURES];
    size_t last_sampled_texture_count;
    uint64_t window_id;
    uint64_t window_frame_number;
    uint64_t window_frame_count;
    uint64_t window_complete_frames;
    uint64_t window_overflow_events;
    uint64_t window_overflow_frames;
    uint64_t window_marker_polls;
    uint64_t window_start_count;
    uint64_t window_end_count;
    int window_active;
} dfu_perf_render_graph_snapshot;

int dfu_perf_render_graph_enabled(void);
int dfu_perf_render_graph_window_active(void);

void dfu_perf_render_graph_gen_framebuffers(int count,
                                            const unsigned *framebuffers);
void dfu_perf_render_graph_delete_framebuffers(int count,
                                               const unsigned *framebuffers);
void dfu_perf_render_graph_delete_textures(int count,
                                           const unsigned *textures);
void dfu_perf_render_graph_bind_framebuffer(unsigned target,
                                            unsigned framebuffer);
void dfu_perf_render_graph_framebuffer_texture_2d(unsigned target,
                                                  unsigned attachment,
                                                  unsigned textarget,
                                                  unsigned texture,
                                                  int level);
void dfu_perf_render_graph_framebuffer_texture(unsigned target,
                                               unsigned attachment,
                                               unsigned texture, int level);
void dfu_perf_render_graph_framebuffer_texture_layer(unsigned target,
                                                     unsigned attachment,
                                                     unsigned texture,
                                                     int level,
                                                     int layer);
void dfu_perf_render_graph_framebuffer_renderbuffer(unsigned target,
                                                    unsigned attachment,
                                                    unsigned renderbuffer);

void dfu_perf_render_graph_gen_renderbuffers(int count,
                                             const unsigned *renderbuffers);
void dfu_perf_render_graph_delete_renderbuffers(int count,
                                                const unsigned *renderbuffers);
void dfu_perf_render_graph_bind_renderbuffer(unsigned target,
                                             unsigned renderbuffer);
void dfu_perf_render_graph_renderbuffer_storage(unsigned width, unsigned height,
                                                unsigned samples,
                                                unsigned internal_format);

void dfu_perf_render_graph_set_capability(unsigned capability, int enabled);
void dfu_perf_render_graph_blend_func(unsigned src_rgb, unsigned dst_rgb,
                                      unsigned src_alpha, unsigned dst_alpha);
void dfu_perf_render_graph_depth_mask(unsigned enabled);
void dfu_perf_render_graph_cull_face(unsigned mode);
void dfu_perf_render_graph_front_face(unsigned mode);
void dfu_perf_render_graph_active_texture(unsigned texture);
void dfu_perf_render_graph_bind_texture(unsigned target, unsigned texture);
void dfu_perf_render_graph_texture_image(unsigned target, int level, int width,
                                         int height, int depth,
                                         unsigned internal_format,
                                         unsigned levels);
void dfu_perf_render_graph_texture_parameter(unsigned target,
                                              unsigned parameter, int value);
void dfu_perf_render_graph_use_program(unsigned program);
void dfu_perf_render_graph_viewport(int x, int y, int width, int height);
void dfu_perf_render_graph_clear(unsigned mask);
void dfu_perf_render_graph_draw(unsigned mode, int count, int instances,
                                int indexed);
void dfu_perf_render_graph_blit(int src_x0, int src_y0, int src_x1, int src_y1,
                                int dst_x0, int dst_y0, int dst_x1, int dst_y1);

/* Called immediately after the guest has finished its frame, before any
 * port-owned overlay rendering. */
void dfu_perf_render_graph_frame_end(void);

/* Durable, bounded receipts for the exact atlas fallback activation path.
 * These records are emitted into the same opt-in render-graph JSONL artifact
 * as the graph window, so a physical capture does not depend on stderr
 * transport or an unbounded runtime log.  The calls are no-ops until the
 * graph artifact is enabled and never contain owner content or user text. */
void dfu_perf_render_graph_note_terrain_atlas_selected(
    const char *source, uint64_t target_rva, unsigned field_offset);
void dfu_perf_render_graph_note_terrain_atlas_arm(
    uint64_t target_rva, unsigned field_offset, const char *guard,
    const char *build_id);
void dfu_perf_render_graph_note_terrain_atlas_setting(
    int requested, int effective, unsigned call_count);

/* The earlier revision uses the same bounded graph artifact, but adds explicit
 * owner/resource activation receipts. These APIs are metadata-only and
 * queue records until the graph session starts. */
void dfu_perf_render_graph_note_phase51_selected(
    const char *name, const char *source, const char *owner_route,
    const char *owner_setting, const char *requested, int effective,
    uint64_t target_rva, unsigned field_offset, const char *guard,
    const char *build_id);
void dfu_perf_render_graph_note_phase51_arm(
    const char *name, const char *status, const char *owner,
    uint64_t target_rva, uint64_t secondary_target_rva,
    unsigned field_offset, const char *guard, const char *build_id,
    int fail_closed);
void dfu_perf_render_graph_note_phase51_effect(
    const char *name, const char *effect, const char *owner_setting,
    int requested, int effective, unsigned call_count, unsigned match_count,
    unsigned override_count, unsigned resource_target,
    unsigned resource_internal_format, int resource_width, int resource_height,
    int resource_depth, unsigned resource_levels, int effective_base_level,
    int effective_max_level, int observed_width, int observed_height,
    int observed_active_tiles, uint64_t observed_terrain_triangles);

/* One bounded managed/native resolution contract snapshot.  Negative managed
 * fields are serialized as JSON null (UNKNOWN); the target-texture pair is
 * used only when the active camera reported a non-null target texture. */
void dfu_perf_render_graph_note_resolution_snapshot(
    int requested_settings_width, int requested_settings_height,
    int settings_width, int settings_height, int screen_width, int screen_height,
    int current_resolution_width, int current_resolution_height,
    int ascreen_width, int ascreen_height, int camera_pixel_width,
    int camera_pixel_height, int target_texture_present,
    int target_texture_width, int target_texture_height);

/* Managed-target receipt. The record intentionally describes the
 * managed target separately from the native graph observation: a 320x240
 * target alone is not a pass until the graph contains a primary 320x240
 * world pass and a 640x480 final composite. */
void dfu_perf_render_graph_note_render_target_diagnostic(
    const char *profile, const char *status, const char *build_id,
    uint64_t frame, int settings_retro_mode, int forced_retro_mode,
    int screen_width, int screen_height, int current_resolution_width,
    int current_resolution_height, int ascreen_width, int ascreen_height,
    int camera_pixel_width, int camera_pixel_height, int target_texture_present,
    int target_texture_width, int target_texture_height,
    int target_identity_match, int managed_target_qualified,
    int physical_output_width, int physical_output_height);

/* Bounded host-test contracts.  The override affects only this process and
 * never creates a production output file. */
void dfu_perf_render_graph_test_enable(int enabled);
void dfu_perf_render_graph_test_reset(void);
void dfu_perf_render_graph_test_set_window_marker(int enabled);
void dfu_perf_render_graph_test_snapshot(dfu_perf_render_graph_snapshot *out);

#endif /* DFU_PERF_RENDER_GRAPH_H */
