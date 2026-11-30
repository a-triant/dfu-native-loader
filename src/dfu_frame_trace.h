/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_FRAME_TRACE_H
#define DFU_FRAME_TRACE_H
#include <stdint.h>

/* 0..31 are reserved for dfu_frame_timing_operation. Inclusive intervals;
 * sampled compatibility costs are never extrapolated into frame CPU time. */
enum {
    DFU_TRACE_MUTEX_BRIDGE = 32, DFU_TRACE_MUTEX_WAIT,
    DFU_TRACE_COND_WAIT, DFU_TRACE_COND_TIMEDWAIT,
    DFU_TRACE_JNI_CALL, DFU_TRACE_JNI_LOOKUP,
    DFU_TRACE_JNI_REGISTRY_WAIT, DFU_TRACE_JNI_REGISTRY_WORK,
    DFU_TRACE_CHOREO_CALLBACK, DFU_TRACE_CHOREO_WAIT,
    DFU_TRACE_SWAP_LOCK, DFU_TRACE_GL_SUBMIT,
    DFU_TRACE_SEMAPHORE_WAIT, DFU_TRACE_LOOPER_POLL, DFU_TRACE_OPERATION_COUNT
};
typedef struct dfu_frame_trace_scope {
    uint64_t start_ns, cpu_ns, loop, swap;
    unsigned window, thread, operation;
    int active, cpu_valid;
} dfu_frame_trace_scope;

/* Startup opt-in DFU_NATIVE_TRACE=1. Commands 1..4 in the absolute file
 * DFU_NATIVE_TRACE_CONTROL arm distinct bounded windows, once each. Command
 * 0 cancels. No export/formatting/I/O inside a measured scope. The fixed
 * store is exported once at normal process exit to DFU_NATIVE_TRACE_OUTPUT.
 * Poll is called only by the loader's player-loop thread. Export is terminal;
 * it never waits for guest workers. The CSV seal proves serialization, while
 * per-window live-producer/loss/call/sample coverage determines measurement
 * completeness. Render callbacks share the protected core partition. Scopes
 * begin/end on the same thread and are not signal-handler instrumentation. */
int dfu_frame_trace_armed(void);
void dfu_frame_trace_tick(void);
void dfu_frame_trace_swap(uint64_t swap);
void dfu_frame_trace_begin(dfu_frame_trace_scope *scope, unsigned operation);
void dfu_frame_trace_end(dfu_frame_trace_scope *scope);
void dfu_frame_trace_gpu(uint64_t frame, uint64_t elapsed_ns, int disjoint);
/* Export once after the player loop stops, before intentional _exit. This
 * retains guest mappings/workers and is not a signal-handler operation.
 * Disabled tracing is a no-op; atexit remains a fallback for ordinary return. */
void dfu_frame_trace_export(void);

#define DFU_TRACE_SCOPE(name, operation) \
    dfu_frame_trace_scope name __attribute__((cleanup(dfu_frame_trace_end))); \
    dfu_frame_trace_begin(&(name), (operation))
#endif
