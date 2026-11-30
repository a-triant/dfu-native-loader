/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef DFU_FRAME_TIMING_H
#define DFU_FRAME_TIMING_H

#include <stdint.h>
#include "dfu_frame_trace.h"

typedef enum dfu_frame_timing_phase {
    DFU_FRAME_TIMING_PHASE_UNMARKED = 0,
    DFU_FRAME_TIMING_PHASE_WALL = 1,
    DFU_FRAME_TIMING_PHASE_SKY = 2,
    DFU_FRAME_TIMING_PHASE_COUNT = 3
} dfu_frame_timing_phase;

typedef enum dfu_frame_timing_operation {
    DFU_FRAME_TIMING_EVENT_PUMP = 0,
    DFU_FRAME_TIMING_RENDER_CALLBACK,
    DFU_FRAME_TIMING_NATIVE_RENDER,
    DFU_FRAME_TIMING_PROCFS_MEMORY,
    DFU_FRAME_TIMING_KEYBOARD_FOCUS,
    DFU_FRAME_TIMING_SWAP_FACADE,
    DFU_FRAME_TIMING_SDL_SWAP,
    DFU_FRAME_TIMING_FRAME_PACING,
    DFU_FRAME_TIMING_GL_FINISH,
    DFU_FRAME_TIMING_GL_FLUSH,
    DFU_FRAME_TIMING_GL_FENCE,
    DFU_FRAME_TIMING_GL_CLIENT_WAIT,
    DFU_FRAME_TIMING_GL_WAIT,
    DFU_FRAME_TIMING_EGL_SYNC_CREATE,
    DFU_FRAME_TIMING_EGL_SYNC_DESTROY,
    DFU_FRAME_TIMING_EGL_CLIENT_WAIT,
    DFU_FRAME_TIMING_EGL_WAIT,
    DFU_FRAME_TIMING_OPERATION_COUNT
} dfu_frame_timing_operation;

typedef struct dfu_frame_timing_scope {
    dfu_frame_trace_scope trace;
    uint64_t elapsed_start_ns;
    uint64_t cpu_start_ns;
    unsigned operation;
    unsigned phase;
    int active;
    int cpu_available;
} dfu_frame_timing_scope;

typedef struct dfu_frame_timing_sample {
    uint64_t frames;
    uint64_t calls;
    uint64_t elapsed_ns;
    uint64_t cpu_ns;
    uint64_t phase_elapsed_ns;
} dfu_frame_timing_sample;

/* Disabled unless DFU_FRAME_TIMING=1 or the runtime opt-in marker exists. */
int dfu_frame_timing_enabled(void);
/* Emit the summary now. The guest exit paths use _exit(), which skips
 * atexit handlers, so the summary must be callable explicitly. */
void dfu_frame_timing_finish(void);
void dfu_frame_timing_frame_tick(void);
void dfu_frame_timing_begin(dfu_frame_timing_scope *scope,
                            dfu_frame_timing_operation operation);
void dfu_frame_timing_end(dfu_frame_timing_scope *scope);
void dfu_frame_timing_get_sample(dfu_frame_timing_phase phase,
                                 dfu_frame_timing_operation operation,
                                 dfu_frame_timing_sample *sample);
const char *dfu_frame_timing_operation_name(
    dfu_frame_timing_operation operation);
int dfu_frame_timing_is_sync_symbol(const char *name);

#endif
