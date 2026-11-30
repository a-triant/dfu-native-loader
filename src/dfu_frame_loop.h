/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_FRAME_LOOP_H
#define DFU_FRAME_LOOP_H

#include <stdint.h>

typedef enum dfu_frame_loop_stop_reason {
    DFU_FRAME_LOOP_STOP_NONE = 0,
    DFU_FRAME_LOOP_STOP_PRESENT,
    DFU_FRAME_LOOP_STOP_RENDER_FALSE,
    DFU_FRAME_LOOP_STOP_FATAL,
    DFU_FRAME_LOOP_STOP_QUIT,
    DFU_FRAME_LOOP_STOP_MAX_ITERATIONS,
    DFU_FRAME_LOOP_STOP_TIME_LIMIT,
    DFU_FRAME_LOOP_STOP_CALLBACK_ERROR,
    DFU_FRAME_LOOP_STOP_PACING_ERROR,
} dfu_frame_loop_stop_reason;

typedef enum dfu_frame_pacing_mode {
    /* Zero-initialized configs, including future families, are production
     * corrected pacing. Legacy requires an explicit diagnostic selection. */
    DFU_FRAME_PACING_CORRECTED_30 = 0,
    DFU_FRAME_PACING_LEGACY,
} dfu_frame_pacing_mode;

/* Rounded up: production pacing cannot schedule more than 30 loop starts/s.
 * This is a loader rate limit, not a claim about Unity frames or scanout. */
#define DFU_FRAME_PACING_30_PERIOD_NS UINT64_C(33333334)

typedef struct dfu_frame_loop_config {
    uint64_t max_iterations;
    uint64_t max_duration_ns;
    uint64_t frame_period_ns;
    int continue_after_present;
    dfu_frame_pacing_mode pacing_mode;
} dfu_frame_loop_config;

typedef struct dfu_frame_loop_receipt {
    uint64_t iterations;
    uint64_t presented_frames;
    uint64_t first_render_start_ns;
    uint64_t last_render_start_ns;
    uint64_t last_render_return_ns;
    uint64_t first_present_ns;
    uint64_t last_present_ns;
    uint64_t pacing_intervals;
    uint64_t pacing_interval_total_ns;
    uint64_t pacing_overruns;
    int pacing_error;
    int time_limit_reached;
    dfu_frame_loop_stop_reason stop_reason;
} dfu_frame_loop_receipt;

typedef struct dfu_frame_loop_callbacks {
    void *userdata;
    /* Return 0 for normal operation, 1 for an authentic quit event, and a
     * negative value for an unavailable/fatal callback. */
    int (*pump_events)(void *userdata);
    /* Return >0 to continue, 0 for nativeRender false, and a negative value
     * for a fatal render callback. */
    int (*render)(void *userdata);
    /* Return the number of authentic completed presents observed so far. */
    uint64_t (*present_count)(void *userdata);
    /* Called once after the first authentic present is observed.  A
     * diagnostic coordination barrier may block here; returning a negative
     * value aborts the loop.  When it returns successfully, the duration
     * clock is restarted so time spent behind the barrier is not counted as
     * interactive observation time. */
    int (*after_first_present)(void *userdata);
    /* Called once with the final bounded-loop reason. */
    void (*stopped)(void *userdata, dfu_frame_loop_stop_reason reason);
} dfu_frame_loop_callbacks;

int dfu_frame_loop_run(const dfu_frame_loop_config *config,
                       const dfu_frame_loop_callbacks *callbacks,
                       dfu_frame_loop_receipt *receipt);

const char *dfu_frame_loop_stop_reason_string(dfu_frame_loop_stop_reason reason);

/* Unset or "corrected-30" selects production corrected pacing. Only the
 * explicit "legacy" value selects diagnostic fallback. Empty/unknown values
 * are rejected before guest initialization. This contract is family-wide. */
int dfu_frame_pacing_parse(const char *value, dfu_frame_pacing_mode *mode);
const char *dfu_frame_pacing_mode_string(dfu_frame_pacing_mode mode);

#endif /* DFU_FRAME_LOOP_H */
