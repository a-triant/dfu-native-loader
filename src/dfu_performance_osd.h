/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Bounded, cached Linux telemetry for the service OSD.  This module has no
 * SDL/GL/Unity dependency; the host presentation layer only consumes its
 * immutable text snapshot. */
#ifndef DFU_PERFORMANCE_OSD_H
#define DFU_PERFORMANCE_OSD_H

#include <stddef.h>
#include <stdint.h>

#define DFU_PERFORMANCE_OSD_HISTORY 3600u
#define DFU_PERFORMANCE_OSD_SYSTEM_HISTORY 60u
#define DFU_PERFORMANCE_OSD_MAX_CORES 32u
#define DFU_PERFORMANCE_OSD_MAX_LINES 24u
#define DFU_PERFORMANCE_OSD_LINE_CAPACITY 192u

/* Half-millisecond bins keep percentile maintenance O(1) per frame while
 * retaining useful sub-frame resolution on a 60 Hz target.  Samples above the
 * final bin are represented by that bin and the exact maximum is retained
 * separately. */
#define DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BINS 512u
#define DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BIN_NS UINT64_C(500000)

/* The graph renderer downsamples to the physical drawable width. */
#define DFU_PERFORMANCE_OSD_GRAPH_POINTS 640u

/* /proc/self/smaps is intentionally parsed as a bounded stream.  A process
 * with an unexpectedly large mapping set keeps the honest N/A result rather
 * than making the render thread allocate an unbounded temporary buffer. */
#define DFU_PERFORMANCE_OSD_PSS_MAX_BYTES (16u * 1024u * 1024u)
#define DFU_PERFORMANCE_OSD_PSS_MAX_ENTRIES 8192u

/* The detailed panel displays at most 44 glyphs in one line at the current
 * 640x480 geometry.  Each 5x7 glyph can contribute 35 independent six-vertex
 * rectangles; the graphics layer draws each line in a fresh batch. */
#define DFU_PERFORMANCE_OSD_MAX_VISIBLE_GLYPHS 44u
#define DFU_PERFORMANCE_OSD_MAX_GLYPH_RECTS 35u
#define DFU_PERFORMANCE_OSD_VERTICES_PER_RECT 6u
#define DFU_PERFORMANCE_OSD_GL_VERTEX_CAPACITY 16384u

enum {
    DFU_PERFORMANCE_PSS_SOURCE_NONE = 0,
    DFU_PERFORMANCE_PSS_SOURCE_ROLLUP,
    DFU_PERFORMANCE_PSS_SOURCE_SMAPS,
};

#define DFU_PERFORMANCE_OSD_FAST_INTERVAL_NS UINT64_C(1000000000)
#define DFU_PERFORMANCE_OSD_PSS_INTERVAL_NS UINT64_C(5000000000)
#define DFU_PERFORMANCE_OSD_TEXT_INTERVAL_NS UINT64_C(250000000)
#define DFU_PERFORMANCE_OSD_R36S_GPU_LOAD_PATH \
    "/sys/class/devfreq/ff400000.gpu/load"
#define DFU_PERFORMANCE_OSD_R36S_GPU_FREQ_PATH \
    "/sys/class/devfreq/ff400000.gpu/cur_freq"

/* One authoritative content-page enum.  The dashboard is an overlay, not a
 * menu, so there is no separate mode, menu, or graph-page state. */
typedef enum dfu_performance_osd_screen {
    DFU_PERFORMANCE_OSD_SCREEN_COMPACT = 0,
    DFU_PERFORMANCE_OSD_SCREEN_DETAILED,
    DFU_PERFORMANCE_OSD_SCREEN_FRAME_TIME,
    DFU_PERFORMANCE_OSD_SCREEN_CPU_GPU,
    DFU_PERFORMANCE_OSD_SCREEN_CLOCKS_THERMAL,
    DFU_PERFORMANCE_OSD_SCREEN_MEMORY,
    DFU_PERFORMANCE_OSD_SCREEN_RENDER,
    DFU_PERFORMANCE_OSD_SCREEN_OVERVIEW,
    DFU_PERFORMANCE_OSD_SCREEN_COUNT,
} dfu_performance_osd_screen;

/* Logical button values intentionally match the established graphics input
 * contract, but this module remains independent of SDL and Unity. */
enum {
    DFU_PERFORMANCE_OSD_BUTTON_A = 0,
    DFU_PERFORMANCE_OSD_BUTTON_B,
    DFU_PERFORMANCE_OSD_BUTTON_X,
    DFU_PERFORMANCE_OSD_BUTTON_Y,
    DFU_PERFORMANCE_OSD_BUTTON_L1,
    DFU_PERFORMANCE_OSD_BUTTON_R1,
    DFU_PERFORMANCE_OSD_BUTTON_BACK,
    DFU_PERFORMANCE_OSD_BUTTON_START,
    DFU_PERFORMANCE_OSD_BUTTON_L3,
    DFU_PERFORMANCE_OSD_BUTTON_R3,
    DFU_PERFORMANCE_OSD_BUTTON_UP,
    DFU_PERFORMANCE_OSD_BUTTON_DOWN,
    DFU_PERFORMANCE_OSD_BUTTON_LEFT,
    DFU_PERFORMANCE_OSD_BUTTON_RIGHT,
    DFU_PERFORMANCE_OSD_BUTTON_L2,
    DFU_PERFORMANCE_OSD_BUTTON_R2,
    DFU_PERFORMANCE_OSD_BUTTON_COUNT,
};

enum {
    DFU_PERFORMANCE_OSD_SYSTEM_CPU = 1u << 0,
    DFU_PERFORMANCE_OSD_SYSTEM_GPU = 1u << 1,
    DFU_PERFORMANCE_OSD_SYSTEM_CPU_FREQ = 1u << 2,
    DFU_PERFORMANCE_OSD_SYSTEM_GPU_FREQ = 1u << 3,
    DFU_PERFORMANCE_OSD_SYSTEM_TEMP = 1u << 4,
    DFU_PERFORMANCE_OSD_SYSTEM_RSS = 1u << 5,
    DFU_PERFORMANCE_OSD_SYSTEM_MEMORY = 1u << 6,
};

enum {
    DFU_PERFORMANCE_OSD_RENDER_COUNTERS = 1u << 0,
    DFU_PERFORMANCE_OSD_RENDER_SWAP = 1u << 1,
    DFU_PERFORMANCE_OSD_RENDER_GPU_TIME = 1u << 2,
};

typedef struct dfu_performance_osd_metrics {
    double fps_smooth;
    double fps_rolling;
    double frame_ms;
    double average_frame_ms;
    double median_frame_ms;
    double p95_frame_ms;
    double worst_frame_ms;
    double p99_frame_ms;
    double one_percent_low_fps;
    double history_seconds;
    uint64_t frame_count;
    uint64_t rss_bytes;
    uint64_t pss_bytes;
    uint64_t vmswap_bytes;
    uint64_t mem_total_bytes;
    uint64_t mem_available_bytes;
    uint64_t swap_total_bytes;
    uint64_t swap_used_bytes;
    uint64_t zram_disksize_bytes;
    uint64_t zram_orig_data_bytes;
    uint64_t zram_compr_data_bytes;
    uint64_t zram_mem_used_bytes;
    double process_cpu_percent;
    double per_core_percent[DFU_PERFORMANCE_OSD_MAX_CORES];
    size_t core_count;
    double cpu_frequency_mhz;
    double temperature_c;
    double gpu_util_percent;
    double gpu_frequency_mhz;
    int pss_available;
    int rss_available;
    int vmswap_available;
    int mem_total_available;
    int mem_available_available;
    int swap_available;
    int zram_available;
    int zram_disk_available;
    int process_cpu_available;
    int per_core_cpu_available;
    int cpu_frequency_available;
    int temperature_available;
    int gpu_util_available;
    int gpu_frequency_available;
    int pss_source;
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
    unsigned render_available;
} dfu_performance_osd_metrics;

typedef struct dfu_performance_osd_system_sample {
    uint64_t timestamp_ns;
    unsigned available;
    double cpu_percent;
    double gpu_percent;
    double cpu_frequency_mhz;
    double gpu_frequency_mhz;
    double temperature_c;
    uint64_t rss_bytes;
    uint64_t mem_available_bytes;
} dfu_performance_osd_system_sample;

typedef struct dfu_performance_osd_render_sample {
    unsigned available;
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
} dfu_performance_osd_render_sample;

typedef struct dfu_performance_osd_snapshot {
    int visible;
    dfu_performance_osd_screen screen;
    int frozen;
    dfu_performance_osd_metrics metrics;
    uint64_t frame_timing_update_cost_ns;
    uint64_t fast_telemetry_sample_cost_ns;
    uint64_t pss_sample_cost_ns;
    uint64_t text_refresh_cost_ns;
    uint64_t draw_cost_ns;
    size_t line_count;
    char lines[DFU_PERFORMANCE_OSD_MAX_LINES]
              [DFU_PERFORMANCE_OSD_LINE_CAPACITY];
} dfu_performance_osd_snapshot;

typedef struct dfu_performance_osd_graph_view {
    const uint64_t *frame_history_ns;
    size_t frame_history_next;
    size_t frame_history_count;
    const dfu_performance_osd_system_sample *system_history;
    size_t system_history_next;
    size_t system_history_count;
    const dfu_performance_osd_render_sample *render_history;
    size_t render_history_next;
    size_t render_history_count;
} dfu_performance_osd_graph_view;

/* Integer drawable layout shared by the renderer and host bounds tests.  The
 * top/footer strips carry readable text; the plot backing is deliberately
 * bounded and translucent so live gameplay remains visible underneath. */
typedef struct dfu_performance_osd_graph_layout {
    int width;
    int height;
    int top_x;
    int top_y;
    int top_width;
    int top_height;
    int plot_panel_x;
    int plot_panel_y;
    int plot_panel_width;
    int plot_panel_height;
    int plot_x;
    int plot_y;
    int plot_width;
    int plot_height;
    int footer_x;
    int footer_y;
    int footer_width;
    int footer_height;
} dfu_performance_osd_graph_layout;

typedef struct dfu_performance_osd_text_layout {
    int width;
    int height;
    int panel_x;
    int panel_y;
    int panel_width;
    int panel_height;
    int text_x;
    int text_y;
    int text_width;
    int line_height;
    unsigned font_scale_milli;
    size_t line_count;
} dfu_performance_osd_text_layout;

typedef struct dfu_performance_osd {
    int visible;
    dfu_performance_osd_screen screen;
    uint64_t frame_history[DFU_PERFORMANCE_OSD_HISTORY];
    size_t frame_history_next;
    size_t frame_history_count;
    uint64_t frame_history_sum_ns;
    uint64_t frame_histogram[DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BINS];
    uint64_t frame_history_max_ns;
    int frame_history_max_dirty;
    uint64_t frame_count;
    uint64_t last_frame_ns;
    uint64_t next_fast_sample_ns;
    uint64_t next_pss_sample_ns;
    uint64_t next_text_refresh_ns;
    uint64_t previous_process_ticks;
    uint64_t previous_process_sample_ns;
    uint64_t previous_core_total[DFU_PERFORMANCE_OSD_MAX_CORES];
    uint64_t previous_core_idle[DFU_PERFORMANCE_OSD_MAX_CORES];
    size_t previous_core_count;
    int previous_process_valid;
    int previous_core_valid;
    long clock_ticks_per_second;
    dfu_performance_osd_metrics metrics;
    dfu_performance_osd_system_sample
        system_history[DFU_PERFORMANCE_OSD_SYSTEM_HISTORY];
    size_t system_history_next;
    size_t system_history_count;
    dfu_performance_osd_render_sample
        render_history[DFU_PERFORMANCE_OSD_HISTORY];
    size_t render_history_next;
    size_t render_history_count;
    size_t current_frame_slot;
    int current_frame_valid;
    int frozen;
    uint64_t frame_timing_update_cost_ns;
    uint64_t fast_telemetry_sample_cost_ns;
    uint64_t pss_sample_cost_ns;
    uint64_t text_refresh_cost_ns;
    uint64_t draw_cost_ns;
    size_t line_count;
    char lines[DFU_PERFORMANCE_OSD_MAX_LINES]
              [DFU_PERFORMANCE_OSD_LINE_CAPACITY];
} dfu_performance_osd;

void dfu_performance_osd_init(dfu_performance_osd *state);
void dfu_performance_osd_reset(dfu_performance_osd *state);
int dfu_performance_osd_is_visible(const dfu_performance_osd *state);
dfu_performance_osd_screen dfu_performance_osd_screen_get(
    const dfu_performance_osd *state);
const char *dfu_performance_osd_screen_name(
    dfu_performance_osd_screen screen);
/* Kept as a source-compatibility alias for old diagnostics.  It returns the
 * current content page and is not an independent selection state. */
unsigned dfu_performance_osd_menu_selection_get(
    const dfu_performance_osd *state);
void dfu_performance_osd_set_screen(dfu_performance_osd *state,
                                    dfu_performance_osd_screen screen);
void dfu_performance_osd_next_page(dfu_performance_osd *state);
void dfu_performance_osd_previous_page(dfu_performance_osd *state);
void dfu_performance_osd_toggle(dfu_performance_osd *state);
void dfu_performance_osd_toggle_freeze(dfu_performance_osd *state);
int dfu_performance_osd_is_frozen(const dfu_performance_osd *state);
/* The function remains for callers compiled against the rescue API.  A live
 * dashboard is never modal and this always reports false. */
int dfu_performance_osd_is_modal(const dfu_performance_osd *state);

/* Ordinary buttons are gameplay input while the overlay is visible.  This
 * compatibility entry point therefore never consumes a button; dashboard
 * actions are dispatched by the FN service's explicit action API. */
int dfu_performance_osd_handle_button(dfu_performance_osd *state,
                                      int button, int down);

/* Call once for each host-presented frame.  Frame history is always bounded;
 * /proc and sysfs are read only at the documented intervals while visible. */
void dfu_performance_osd_note_frame(dfu_performance_osd *state,
                                    uint64_t monotonic_ns);
void dfu_performance_osd_note_draw_cost(dfu_performance_osd *state,
                                        uint64_t cost_ns);
void dfu_performance_osd_note_render(
    dfu_performance_osd *state,
    const dfu_performance_osd_render_sample *sample);
void dfu_performance_osd_note_swap_time(dfu_performance_osd *state,
                                        uint64_t swap_ns);
void dfu_performance_osd_get_graph_view(
    const dfu_performance_osd *state, dfu_performance_osd_graph_view *view);
void dfu_performance_osd_clear_history(dfu_performance_osd *state);
void dfu_performance_osd_get_snapshot(
    const dfu_performance_osd *state, dfu_performance_osd_snapshot *snapshot);

/* Small pure parsing/calculation contracts used by host tests. */
int dfu_performance_parse_kb_value(const char *line, const char *key,
                                   uint64_t *bytes);
int dfu_performance_parse_u64_value(const char *line, const char *key,
                                    uint64_t *value);
int dfu_performance_parse_gpu_load(const char *text, uint64_t *percent);
int dfu_performance_osd_compute_graph_layout(
    int width, int height, dfu_performance_osd_graph_layout *layout);
int dfu_performance_osd_compute_text_layout(
    int width, int height, dfu_performance_osd_screen screen,
    size_t line_count, dfu_performance_osd_text_layout *layout);
int dfu_performance_parse_pss_rollup(const char *text, size_t length,
                                     uint64_t *pss_bytes);
int dfu_performance_sum_pss_smaps(const char *text, size_t length,
                                  uint64_t *pss_bytes, size_t *entry_count);
int dfu_performance_parse_cpu_line(const char *line, unsigned *index,
                                   uint64_t *total, uint64_t *idle);
int dfu_performance_format_core_line(char *destination, size_t capacity,
                                     const double *per_core_percent,
                                     size_t core_count);
double dfu_performance_cpu_percent(uint64_t delta_ticks,
                                   uint64_t elapsed_ns,
                                   long clock_ticks_per_second);
double dfu_performance_busy_percent(uint64_t delta_total,
                                    uint64_t delta_idle);
int dfu_performance_parse_zram_mm_stat(const char *line,
                                       uint64_t *orig_data_bytes,
                                       uint64_t *compr_data_bytes,
                                       uint64_t *mem_used_bytes);

#endif /* DFU_PERFORMANCE_OSD_H */
