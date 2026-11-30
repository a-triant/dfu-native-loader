/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "dfu_frame_timing.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define DFU_FRAME_TIMING_PHASE_POLL_NS UINT64_C(250000000)
#define DFU_FRAME_TIMING_PHASE_PATH_SIZE 128u

typedef struct dfu_frame_timing_counter {
    _Atomic uint64_t frames;
    _Atomic uint64_t calls;
    _Atomic uint64_t elapsed_ns;
    _Atomic uint64_t cpu_ns;
    /* Calls that actually sampled the thread CPU clock.  cpu_ns stays the raw
     * sampled sum; the summary scales it by calls/cpu_samples. */
    _Atomic uint64_t cpu_samples;
} dfu_frame_timing_counter;

static pthread_once_t g_timing_once = PTHREAD_ONCE_INIT;
static _Atomic int g_timing_enabled;
static _Atomic unsigned g_current_phase = DFU_FRAME_TIMING_PHASE_UNMARKED;
static _Atomic uint64_t g_phase_elapsed_ns[DFU_FRAME_TIMING_PHASE_COUNT];
static dfu_frame_timing_counter
    g_counters[DFU_FRAME_TIMING_PHASE_COUNT]
              [DFU_FRAME_TIMING_OPERATION_COUNT];
static char g_phase_path[PATH_MAX];
static uint64_t g_next_phase_poll_ns;
/* atexit runs on the exiting thread while the player thread may still be
 * inside a frame.  The segment anchor and the one-shot summary claim are
 * therefore atomic: the summary hands the anchor forward instead of leaving a
 * plain read/modify/write window that the live frame thread can race. */
static _Atomic uint64_t g_phase_segment_start_ns;
static _Atomic int g_cpu_clock_available;
static _Atomic int g_summary_emitted;
/* Every eighth call of the same (phase, operation) pair samples the thread
 * CPU clock; the sub-scope that measures frame-pacing sleep never does, since
 * sleep time is by definition not CPU time.  clock_gettime(CLOCK_THREAD_
 * CPUTIME_ID) is a real syscall on this target while CLOCK_MONOTONIC is a
 * vDSO read, so this removes the per-frame CPU-clock syscalls without losing
 * the elapsed accounting. */
#define DFU_FRAME_TIMING_CPU_STRIDE 8u
static _Atomic unsigned
    g_cpu_probe[DFU_FRAME_TIMING_PHASE_COUNT][DFU_FRAME_TIMING_OPERATION_COUNT];

static const char *const g_phase_names[DFU_FRAME_TIMING_PHASE_COUNT] = {
    "unmarked", "wall", "sky"};

static const char *const g_operation_names[DFU_FRAME_TIMING_OPERATION_COUNT] = {
    "event-pump",
    "render-callback",
    "UnityPlayer.nativeRender",
    "procfs-memory-read",
    "keyboard-focus-sync",
    "eglSwapBuffers-facade",
    "SDL_GL_SwapWindow",
    "frame-pacing-sleep",
    "glFinish",
    "glFlush",
    "glFenceSync",
    "glClientWaitSync",
    "glWaitSync",
    "eglCreateSyncKHR",
    "eglDestroySyncKHR",
    "eglClientWaitSyncKHR",
    "eglWaitSyncKHR"};

static uint64_t clock_ns(clockid_t clock_id, int *available)
{
    struct timespec now;

    if (clock_gettime(clock_id, &now) != 0) {
        if (available)
            *available = 0;
        return 0;
    }
    if (available)
        *available = 1;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

static int truthy(const char *value)
{
    return value && (strcmp(value, "1") == 0 ||
                     strcmp(value, "true") == 0 ||
                     strcmp(value, "yes") == 0 ||
                     strcmp(value, "on") == 0);
}

static int read_small_file(const char *path, char *buffer, size_t capacity)
{
    int fd;
    ssize_t count;

    if (!path || !path[0] || !buffer || capacity < 2u)
        return -1;
    fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return -1;
    count = read(fd, buffer, capacity - 1u);
    close(fd);
    if (count <= 0)
        return -1;
    buffer[count] = '\0';
    while (count > 0 && (buffer[count - 1] == '\n' ||
                         buffer[count - 1] == '\r' ||
                         buffer[count - 1] == ' ' ||
                         buffer[count - 1] == '\t'))
        buffer[--count] = '\0';
    return 0;
}

static unsigned phase_from_file(void)
{
    char phase[DFU_FRAME_TIMING_PHASE_PATH_SIZE];

    if (read_small_file(g_phase_path, phase, sizeof(phase)) != 0)
        return DFU_FRAME_TIMING_PHASE_UNMARKED;
    if (strcmp(phase, "wall") == 0)
        return DFU_FRAME_TIMING_PHASE_WALL;
    if (strcmp(phase, "sky") == 0)
        return DFU_FRAME_TIMING_PHASE_SKY;
    return DFU_FRAME_TIMING_PHASE_UNMARKED;
}

static void timing_summary(void)
{
    uint64_t now;
    uint64_t segment_start;
    unsigned current_phase;

    if (!atomic_load_explicit(&g_timing_enabled, memory_order_relaxed))
        return;
    if (atomic_exchange_explicit(&g_summary_emitted, 1, memory_order_acq_rel))
        return;
    now = clock_ns(CLOCK_MONOTONIC, NULL);
    current_phase = atomic_load_explicit(&g_current_phase,
                                         memory_order_relaxed);
    segment_start = atomic_exchange_explicit(&g_phase_segment_start_ns, now,
                                             memory_order_acq_rel);
    if (now >= segment_start &&
        current_phase < DFU_FRAME_TIMING_PHASE_COUNT)
        atomic_fetch_add_explicit(&g_phase_elapsed_ns[current_phase],
                                  now - segment_start,
                                  memory_order_relaxed);
    (void)fprintf(stderr,
                  "DFU_FRAME_TIMING_SUMMARY version=1 cpu_clock=%s "
                  "phase_control=%s\n",
                  g_cpu_clock_available ? "thread" : "unavailable",
                  g_phase_path[0] ? g_phase_path : "unavailable");
    for (unsigned phase = 0; phase < DFU_FRAME_TIMING_PHASE_COUNT; ++phase) {
        dfu_frame_timing_sample frame_sample;
        dfu_frame_timing_get_sample(
            (dfu_frame_timing_phase)phase,
            DFU_FRAME_TIMING_EVENT_PUMP, &frame_sample);
        if (frame_sample.frames) {
            uint64_t host_swaps;
            double seconds =
                (double)frame_sample.phase_elapsed_ns / 1000000000.0;
            dfu_frame_timing_sample present_sample;
            dfu_frame_timing_get_sample(
                (dfu_frame_timing_phase)phase, DFU_FRAME_TIMING_SDL_SWAP,
                &present_sample);
            host_swaps = present_sample.calls;
            (void)fprintf(
                stderr,
                "DFU_FRAME_TIMING_PHASE phase=%s frames=%llu host_swaps=%llu "
                "seconds=%.6f loop_fps=%.3f host_swap_fps=%.3f\n",
                g_phase_names[phase],
                (unsigned long long)frame_sample.frames,
                (unsigned long long)host_swaps, seconds,
                seconds > 0.0 ? (double)frame_sample.frames / seconds : 0.0,
                seconds > 0.0 ? (double)host_swaps / seconds : 0.0);
        }
        for (unsigned operation = 0;
             operation < DFU_FRAME_TIMING_OPERATION_COUNT; ++operation) {
            dfu_frame_timing_sample sample;
            uint64_t cpu_samples;
            uint64_t cpu_total_ns;
            uint64_t noncpu_ns;
            double frames;
            double calls;

            dfu_frame_timing_get_sample(
                (dfu_frame_timing_phase)phase,
                (dfu_frame_timing_operation)operation, &sample);
            if (sample.calls == 0)
                continue;
            /* cpu_ns only covers the strided CPU-clock samples.  Report the
             * per-call figure from the samples themselves and the per-frame
             * figure scaled by the sampled fraction, so a partial sample set
             * is never printed as if every call had been measured. */
            cpu_samples = atomic_load_explicit(
                &g_counters[phase][operation].cpu_samples,
                memory_order_relaxed);
            cpu_total_ns = cpu_samples
                               ? sample.cpu_ns * sample.calls / cpu_samples
                               : 0;
            noncpu_ns = sample.elapsed_ns > cpu_total_ns
                            ? sample.elapsed_ns - cpu_total_ns
                            : 0;
            frames = sample.frames ? (double)sample.frames : 1.0;
            calls = (double)sample.calls;
            (void)fprintf(
                stderr,
                "DFU_FRAME_TIMING phase=%s operation=%s frames=%llu "
                "calls=%llu cpu_samples=%llu elapsed_ms_per_frame=%.6f "
                "cpu_ms_per_frame=%.6f noncpu_ms_per_frame=%.6f "
                "elapsed_ms_per_call=%.6f cpu_ms_per_call=%.6f\n",
                g_phase_names[phase], g_operation_names[operation],
                (unsigned long long)sample.frames,
                (unsigned long long)sample.calls,
                (unsigned long long)cpu_samples,
                (double)sample.elapsed_ns / frames / 1000000.0,
                (double)cpu_total_ns / frames / 1000000.0,
                (double)noncpu_ns / frames / 1000000.0,
                (double)sample.elapsed_ns / calls / 1000000.0,
                (double)cpu_total_ns / calls / 1000000.0);
        }
    }
}

static void timing_init_once(void)
{
    const char *runtime_dir = getenv("DFU_RUNTIME_DIR");
    const char *enabled_env = getenv("DFU_FRAME_TIMING");
    char marker_path[PATH_MAX];
    int marker_fd = -1;
    int marker_exists = 0;
    int written;
    int clock_available = 0;
    uint64_t segment_start;

    if (runtime_dir && runtime_dir[0] == '/') {
        written = snprintf(marker_path, sizeof(marker_path),
                           "%s/.dfu-frame-timing.enabled", runtime_dir);
        if (written > 0 && written < (int)sizeof(marker_path)) {
            marker_fd = open(marker_path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            if (marker_fd >= 0) {
                marker_exists = 1;
                close(marker_fd);
            }
        }
        written = snprintf(g_phase_path, sizeof(g_phase_path),
                           "%s/.dfu-frame-timing.phase", runtime_dir);
        if (written <= 0 || written >= (int)sizeof(g_phase_path))
            g_phase_path[0] = '\0';
    }
    if (!truthy(enabled_env) && !marker_exists)
        return;

    (void)clock_ns(CLOCK_THREAD_CPUTIME_ID, &clock_available);
    atomic_store_explicit(&g_cpu_clock_available, clock_available,
                          memory_order_relaxed);
    atomic_store_explicit(&g_current_phase, phase_from_file(),
                          memory_order_relaxed);
    atomic_store_explicit(&g_timing_enabled, 1, memory_order_release);
    segment_start = clock_ns(CLOCK_MONOTONIC, NULL);
    atomic_store_explicit(&g_phase_segment_start_ns, segment_start,
                          memory_order_release);
    g_next_phase_poll_ns =
        segment_start + DFU_FRAME_TIMING_PHASE_POLL_NS;
    (void)fprintf(stderr,
                  "DFU_FRAME_TIMING_ENABLED source=%s phase=%s\n",
                  truthy(enabled_env) ? "environment" : "marker",
                  g_phase_names[atomic_load_explicit(
                      &g_current_phase, memory_order_relaxed)]);
    (void)atexit(timing_summary);
}

int dfu_frame_timing_enabled(void)
{
    (void)pthread_once(&g_timing_once, timing_init_once);
    return atomic_load_explicit(&g_timing_enabled, memory_order_acquire);
}

void dfu_frame_timing_finish(void)
{
    if (!dfu_frame_timing_enabled())
        return;
    timing_summary();
}

void dfu_frame_timing_frame_tick(void)
{
    uint64_t now;
    unsigned phase;

    dfu_frame_trace_tick();
    if (!dfu_frame_timing_enabled())
        return;
    now = clock_ns(CLOCK_MONOTONIC, NULL);
    if (now && now >= g_next_phase_poll_ns) {
        unsigned next_phase = phase_from_file();
        uint64_t segment_start =
            atomic_load_explicit(&g_phase_segment_start_ns,
                                 memory_order_acquire);
        phase = atomic_load_explicit(&g_current_phase,
                                     memory_order_relaxed);
        if (next_phase != phase) {
            if (phase < DFU_FRAME_TIMING_PHASE_COUNT &&
                now >= segment_start) {
                atomic_fetch_add_explicit(&g_phase_elapsed_ns[phase],
                                          now - segment_start,
                                          memory_order_relaxed);
                /* Hand the anchor forward through the same atomic so the
                 * exiting thread's summary cannot charge this span twice. */
                (void)atomic_exchange_explicit(&g_phase_segment_start_ns, now,
                                               memory_order_acq_rel);
            }
        }
        g_next_phase_poll_ns = now + DFU_FRAME_TIMING_PHASE_POLL_NS;
        atomic_store_explicit(&g_current_phase, next_phase,
                              memory_order_relaxed);
    }
    phase = atomic_load_explicit(&g_current_phase, memory_order_relaxed);
    if (phase >= DFU_FRAME_TIMING_PHASE_COUNT)
        phase = DFU_FRAME_TIMING_PHASE_UNMARKED;
    atomic_fetch_add_explicit(&g_counters[phase][0].frames, 1,
                              memory_order_relaxed);
}

void dfu_frame_timing_begin(dfu_frame_timing_scope *scope,
                            dfu_frame_timing_operation operation)
{
    unsigned phase;
    int wall_available = 0;
    int cpu_available = 0;

    if (!scope)
        return;
    dfu_frame_trace_begin(&scope->trace, (unsigned)operation);
    scope->active = 0;
    if (!dfu_frame_timing_enabled() ||
        operation >= DFU_FRAME_TIMING_OPERATION_COUNT)
        return;
    phase = atomic_load_explicit(&g_current_phase, memory_order_relaxed);
    if (phase >= DFU_FRAME_TIMING_PHASE_COUNT)
        phase = DFU_FRAME_TIMING_PHASE_UNMARKED;
    scope->elapsed_start_ns = clock_ns(CLOCK_MONOTONIC, &wall_available);
    scope->cpu_start_ns = 0;
    if (wall_available && operation != DFU_FRAME_TIMING_FRAME_PACING &&
        (atomic_fetch_add_explicit(&g_cpu_probe[phase][operation], 1u,
                                   memory_order_relaxed) &
         (DFU_FRAME_TIMING_CPU_STRIDE - 1u)) == 0u)
        scope->cpu_start_ns =
            clock_ns(CLOCK_THREAD_CPUTIME_ID, &cpu_available);
    if (!wall_available)
        return;
    if (!cpu_available)
        scope->cpu_start_ns = 0;
    scope->operation = (unsigned)operation;
    scope->phase = phase;
    scope->cpu_available = cpu_available;
    scope->active = 1;
}

void dfu_frame_timing_end(dfu_frame_timing_scope *scope)
{
    uint64_t elapsed_end_ns;
    uint64_t cpu_end_ns;
    uint64_t elapsed_ns;
    uint64_t cpu_ns = 0;

    if (!scope)
        return;
    dfu_frame_trace_end(&scope->trace);
    if (!scope->active)
        return;
    elapsed_end_ns = clock_ns(CLOCK_MONOTONIC, NULL);
    cpu_end_ns = scope->cpu_available
                     ? clock_ns(CLOCK_THREAD_CPUTIME_ID, NULL)
                     : 0;
    if (elapsed_end_ns < scope->elapsed_start_ns) {
        scope->active = 0;
        return;
    }
    elapsed_ns = elapsed_end_ns - scope->elapsed_start_ns;
    if (scope->cpu_available && cpu_end_ns >= scope->cpu_start_ns) {
        cpu_ns = cpu_end_ns - scope->cpu_start_ns;
        atomic_fetch_add_explicit(
            &g_counters[scope->phase][scope->operation].cpu_samples, 1,
            memory_order_relaxed);
    }
    atomic_fetch_add_explicit(
        &g_counters[scope->phase][scope->operation].calls, 1,
        memory_order_relaxed);
    atomic_fetch_add_explicit(
        &g_counters[scope->phase][scope->operation].elapsed_ns, elapsed_ns,
        memory_order_relaxed);
    atomic_fetch_add_explicit(
        &g_counters[scope->phase][scope->operation].cpu_ns, cpu_ns,
        memory_order_relaxed);
    scope->active = 0;
}

void dfu_frame_timing_get_sample(dfu_frame_timing_phase phase,
                                 dfu_frame_timing_operation operation,
                                 dfu_frame_timing_sample *sample)
{
    if (!sample)
        return;
    memset(sample, 0, sizeof(*sample));
    if (phase >= DFU_FRAME_TIMING_PHASE_COUNT ||
        operation >= DFU_FRAME_TIMING_OPERATION_COUNT)
        return;
    sample->frames = atomic_load_explicit(
        &g_counters[phase][0].frames, memory_order_relaxed);
    sample->phase_elapsed_ns = atomic_load_explicit(
        &g_phase_elapsed_ns[phase], memory_order_relaxed);
    sample->calls = atomic_load_explicit(
        &g_counters[phase][operation].calls, memory_order_relaxed);
    sample->elapsed_ns = atomic_load_explicit(
        &g_counters[phase][operation].elapsed_ns, memory_order_relaxed);
    sample->cpu_ns = atomic_load_explicit(
        &g_counters[phase][operation].cpu_ns, memory_order_relaxed);
}

const char *dfu_frame_timing_operation_name(
    dfu_frame_timing_operation operation)
{
    if (operation >= DFU_FRAME_TIMING_OPERATION_COUNT)
        return "unknown";
    return g_operation_names[operation];
}

int dfu_frame_timing_is_sync_symbol(const char *name)
{
    if (!name)
        return 0;
    return strcmp(name, "glFinish") == 0 ||
           strcmp(name, "glFlush") == 0 ||
           strcmp(name, "glFenceSync") == 0 ||
           strcmp(name, "glClientWaitSync") == 0 ||
           strcmp(name, "glWaitSync") == 0 ||
           strcmp(name, "eglCreateSyncKHR") == 0 ||
           strcmp(name, "eglDestroySyncKHR") == 0 ||
           strcmp(name, "eglClientWaitSyncKHR") == 0 ||
           strcmp(name, "eglWaitSyncKHR") == 0;
}
