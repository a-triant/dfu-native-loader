/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE
#include "dfu_frame_trace.h"
#include "dfu_frame_timing.h"
#include <fcntl.h>
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define WINDOWS 4u
#define THREADS 64u
#define CORE_EVENTS 12288u
#define AUX_EVENTS 4096u
#define EVENTS (CORE_EVENTS + AUX_EVENTS)
#define NS UINT64_C(1000000000)
typedef struct trace_counter {
    _Atomic uint64_t calls, samples, wall, cpu, cpu_samples, maximum, crossed;
    _Atomic uint64_t finished;
} trace_counter;
typedef struct trace_event {
    uint64_t start, end, cpu, loop_begin, loop_end, swap, gpu_frame, gpu_ns;
    unsigned thread, operation;
    int cpu_valid, gpu_disjoint;
    _Atomic int ready;
} trace_event;
typedef struct trace_window {
    _Atomic uint64_t start, end;
    _Atomic unsigned used_core, used_aux, dropped_core, dropped_aux;
    _Atomic unsigned gpu_in_flight;
    _Atomic unsigned excluded_gpu;
    trace_event events[EVENTS];
    trace_counter counters[THREADS][DFU_TRACE_OPERATION_COUNT];
} trace_window;
static trace_window windows[WINDOWS];
static _Atomic long tids[THREADS];
static _Atomic unsigned next_thread, thread_overflow, active_window;
static _Atomic uint64_t loop_number, swap_number;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static int armed;
static unsigned seconds = 32, stride = 64;
static _Atomic unsigned used_windows;
static _Atomic int export_started;
static uint64_t next_poll, deadline;
static char control_path[4096], output_path[4096];
/* The control file is opened once and re-read with pread.  Relaunching an
 * open()/fstat()/read()/close() sequence on the player thread every 250 ms put
 * four path-resolving syscalls into the guest frame. The operator contract is
 * an in-place rewrite of the same inode (scripts/dfu_qemu.py and the host test
 * both truncate and rewrite); a failed read closes the descriptor so the next
 * poll reopens the path. */
static int control_fd = -1;
static _Thread_local unsigned thread_slot;
static _Thread_local uint64_t sequences[DFU_TRACE_OPERATION_COUNT];

_Static_assert(DFU_FRAME_TIMING_OPERATION_COUNT <= 32, "trace reserved operations");

static uint64_t now_ns(clockid_t clock, int *valid)
{
    struct timespec t;
    int ok = clock_gettime(clock, &t) == 0;
    if (valid) *valid = ok;
    return ok ? (uint64_t)t.tv_sec * NS + (uint64_t)t.tv_nsec : 0;
}
static int core_operation(unsigned operation)
{
    return operation == DFU_FRAME_TIMING_EVENT_PUMP ||
        operation == DFU_FRAME_TIMING_RENDER_CALLBACK ||
        operation == DFU_FRAME_TIMING_NATIVE_RENDER ||
        operation == DFU_FRAME_TIMING_SWAP_FACADE ||
        operation == DFU_FRAME_TIMING_SDL_SWAP ||
        operation == DFU_FRAME_TIMING_FRAME_PACING;
}
static int admit_counter(trace_counter *counter, unsigned window)
{
    /* Reuse the existing per-thread call increment for the export handshake.
     * Its SC order makes admitted calls visible before export freezes the
     * window, without another shared hot-path counter or diagnostic lock. */
    atomic_fetch_add(&counter->calls, 1u);
    if (atomic_load(&export_started) || atomic_load(&active_window) != window) {
        atomic_fetch_sub(&counter->calls, 1u);
        return 0;
    }
    return 1;
}
static void finish_counter(trace_counter *counter)
{
    /* Each [thread, operation] has one writer, including nested scopes.
     * Release publishes its counter fields and immutable event before export
     * observes completion. Scopes never migrate to another thread. */
    uint64_t finished = atomic_load_explicit(&counter->finished, memory_order_relaxed);
    atomic_store_explicit(&counter->finished, finished + 1u, memory_order_release);
}
static int admit_gpu(unsigned window)
{
    atomic_fetch_add(&windows[window - 1].gpu_in_flight, 1u);
    if (atomic_load(&export_started) || atomic_load(&active_window) != window) {
        atomic_fetch_sub(&windows[window - 1].gpu_in_flight, 1u);
        return 0;
    }
    return 1;
}
static const char *operation_name(unsigned op)
{
    static const char *const names[] = {
        "bionic-mutex-inclusive", "bionic-host-mutex-acquire",
        "bionic-cond-wait-reacquire", "bionic-cond-timedwait-reacquire",
        "JNI-call-inclusive", "JNI-class-method-lookup",
        "JNI-registry-lock-acquire", "JNI-registry-protected-work",
        "Choreographer-guest-callback", "Choreographer-condition-wait",
        "SDL-swap-lock-acquire", "GLES-submit-inclusive",
        "bionic-semaphore-wait-inclusive", "ALooper-poll-inclusive"
    };
    if (op < DFU_FRAME_TIMING_OPERATION_COUNT)
        return dfu_frame_timing_operation_name((dfu_frame_timing_operation)op);
    if (op >= DFU_TRACE_MUTEX_BRIDGE && op < DFU_TRACE_OPERATION_COUNT)
        return names[op - DFU_TRACE_MUTEX_BRIDGE];
    return "reserved";
}
static void export_trace(void)
{
    /* Immutable event slots publish only after all fields are written. Counters
     * remain atomic because a worker can still be leaving a scope at atexit. */
    unsigned active = atomic_exchange(&active_window, 0);
    if (active) {
        uint64_t now = now_ns(CLOCK_MONOTONIC, NULL), end = atomic_load(&windows[active - 1].end);
        atomic_store(&windows[active - 1].end, now < end ? now : end);
    }
    uint64_t pending_core[WINDOWS], pending_aux[WINDOWS];
    unsigned assigned_threads = atomic_load(&next_thread);
    if (assigned_threads > THREADS) assigned_threads = THREADS;
    for (unsigned w = 0; w < WINDOWS; ++w) {
        pending_core[w] = 0;
        pending_aux[w] = 0;
        if (!(atomic_load(&used_windows) & (1u << w))) continue;
        pending_aux[w] = atomic_load(&windows[w].gpu_in_flight);
        for (unsigned t = 0; t < assigned_threads; ++t) {
            for (unsigned o = 0; o < DFU_TRACE_OPERATION_COUNT; ++o) {
                trace_counter *counter = &windows[w].counters[t][o];
                uint64_t finished = atomic_load_explicit(&counter->finished, memory_order_acquire);
                uint64_t calls = atomic_load(&counter->calls);
                uint64_t pending = calls > finished ? calls - finished : 0;
                if (core_operation(o)) pending_core[w] += pending;
                else pending_aux[w] += pending;
            }
        }
    }
    int fd = open(output_path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        fprintf(stderr, "DFU_NATIVE_TRACE export=FAIL output-exists-or-unavailable\n");
        return;
    }
    FILE *f = fdopen(fd, "w");
    if (!f) {
        close(fd);
        fprintf(stderr, "DFU_NATIVE_TRACE export=FAIL stream-unavailable\n");
        return;
    }
    fprintf(f, "# dfu_native_trace_v1 pid=%ld storage_bytes=%zu stride=%u seconds=%u thread_overflow=%u export_protocol=2\n",
            (long)getpid(), sizeof(windows) + sizeof(tids), stride, seconds,
            atomic_load(&thread_overflow));
    fputs("# E: window,operation,tid,start_ns,end_ns,cpu_ns,cpu_valid,loop_begin,loop_end,host_swap_sequence,gpu_origin_frame,gpu_ns,gpu_disjoint\n", f);
    fputs("# C: window,operation,tid,calls,samples,wall_ns,cpu_ns,cpu_samples,max_wall_ns,cross_boundary_samples\n", f);
    unsigned event_rows = 0, counter_rows = 0;
    for (unsigned w = 0; w < WINDOWS; ++w) {
        if (!(atomic_load(&used_windows) & (1u << w))) continue;
        trace_window *s = &windows[w];
        fprintf(f, "# window=%u start_ns=%" PRIu64 " end_ns=%" PRIu64 " dropped_events=%u dropped_core=%u dropped_aux=%u in_flight_core=%" PRIu64 " in_flight_aux=%" PRIu64 " excluded_gpu=%u\n",
                w + 1, atomic_load(&s->start), atomic_load(&s->end),
                atomic_load(&s->dropped_core) + atomic_load(&s->dropped_aux),
                atomic_load(&s->dropped_core), atomic_load(&s->dropped_aux),
                pending_core[w], pending_aux[w], atomic_load(&s->excluded_gpu));
        for (unsigned i = 0; i < EVENTS; ++i) {
            trace_event *e = &s->events[i];
            if (!atomic_load_explicit(&e->ready, memory_order_acquire)) continue;
            ++event_rows;
            fprintf(f, "E,%u,%s,%ld,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%d,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%d\n",
                    w + 1, e->gpu_frame ? "GPU-query" : operation_name(e->operation),
                    atomic_load(&tids[e->thread]), e->start, e->end, e->cpu, e->cpu_valid,
                    e->loop_begin, e->loop_end, e->swap, e->gpu_frame, e->gpu_ns, e->gpu_disjoint);
        }
        for (unsigned t = 0; t < THREADS; ++t) for (unsigned o = 0; o < DFU_TRACE_OPERATION_COUNT; ++o) {
            trace_counter *c = &s->counters[t][o];
            uint64_t calls = atomic_load(&c->calls);
            if (!calls) continue;
            ++counter_rows;
            fprintf(f, "C,%u,%s,%ld,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
                    w + 1, operation_name(o), atomic_load(&tids[t]), calls,
                    atomic_load(&c->samples), atomic_load(&c->wall), atomic_load(&c->cpu),
                    atomic_load(&c->cpu_samples), atomic_load(&c->maximum), atomic_load(&c->crossed));
        }
    }
    fprintf(f, "# export_complete=1 event_rows=%u counter_rows=%u\n",
            event_rows, counter_rows);
    int failed = ferror(f);
    if (fclose(f) != 0) failed = 1;
    fprintf(stderr, "DFU_NATIVE_TRACE export=%s windows_mask=%u\n", failed ? "FAIL" : "PASS", atomic_load(&used_windows));
}
static void initialize(void)
{
    const char *enable = getenv("DFU_NATIVE_TRACE"), *p;
    if (!enable || strcmp(enable, "1") != 0) return;
    p = getenv("DFU_NATIVE_TRACE_CONTROL");
    if (!p || p[0] != '/' || strlen(p) >= sizeof(control_path)) return;
    strcpy(control_path, p);
    p = getenv("DFU_NATIVE_TRACE_OUTPUT");
    if (!p || p[0] != '/' || strlen(p) >= sizeof(output_path)) return;
    strcpy(output_path, p);
    if (strcmp(control_path, output_path) == 0) {
        fprintf(stderr, "DFU_NATIVE_TRACE configuration=FAIL conflicting-paths\n");
        return;
    }
    p = getenv("DFU_NATIVE_TRACE_SECONDS");
    if (p) { char *end; unsigned long n = strtoul(p, &end, 10); if (!*end && n >= 1 && n <= 60) seconds = (unsigned)n; }
    p = getenv("DFU_NATIVE_TRACE_STRIDE");
    if (p) { char *end; unsigned long n = strtoul(p, &end, 10); if (!*end && n >= 1 && n <= 1024 && !(n & (n - 1))) stride = (unsigned)n; }
    if (atexit(dfu_frame_trace_export) != 0) {
        fprintf(stderr, "DFU_NATIVE_TRACE configuration=FAIL exit-handler-unavailable\n");
        return;
    }
    armed = 1;
    fprintf(stderr, "DFU_NATIVE_TRACE armed=1 windows=4 events_per_window=%u threads=%u bytes=%zu stride=%u seconds=%u\n",
            EVENTS, THREADS, sizeof(windows) + sizeof(tids), stride, seconds);
}
int dfu_frame_trace_armed(void)
{
    pthread_once(&once, initialize);
    return armed;
}
void dfu_frame_trace_export(void)
{
    int saved_errno = errno;
    if (dfu_frame_trace_armed() && !atomic_exchange(&export_started, 1))
        export_trace();
    errno = saved_errno;
}
void dfu_frame_trace_tick(void)
{
    if (!dfu_frame_trace_armed() || atomic_load(&export_started)) return;
    atomic_fetch_add_explicit(&loop_number, 1, memory_order_relaxed);
    uint64_t now = now_ns(CLOCK_MONOTONIC, NULL);
    unsigned current = atomic_load_explicit(&active_window, memory_order_acquire);
    if (current && now >= deadline) {
        atomic_store(&windows[current - 1].end, deadline);
        atomic_store_explicit(&active_window, 0, memory_order_release);
        current = 0;
    }
    if (now < next_poll) return;
    next_poll = now + UINT64_C(250000000);
    char b[8] = {0};
    if (control_fd < 0) {
        struct stat status;
        control_fd = open(control_path,
                          O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (control_fd < 0) return;
        if (fstat(control_fd, &status) != 0 || !S_ISREG(status.st_mode)) {
            close(control_fd);
            control_fd = -1;
            return;
        }
    }
    ssize_t n = pread(control_fd, b, sizeof(b) - 1, 0);
    if (n <= 0) {
        /* Removed or replaced: reopen the path on the next poll. */
        close(control_fd);
        control_fd = -1;
        return;
    }
    if ((n != 1 && !(n == 2 && b[1] == '\n')) || b[0] < '0' || b[0] > '4') return;
    unsigned requested = (unsigned)(b[0] - '0');
    if (requested == 0) {
        atomic_store(&active_window, 0);
        if (current) {
            /* Stop admission before taking the cutoff. Work completed while
             * reading the control file still belongs to the active window. */
            uint64_t cutoff = now_ns(CLOCK_MONOTONIC, NULL);
            uint64_t limit = atomic_load(&windows[current - 1].end);
            atomic_store(&windows[current - 1].end, cutoff < limit ? cutoff : limit);
        }
        return;
    }
    if (current || (atomic_load(&used_windows) & (1u << (requested - 1)))) return;
    atomic_store(&windows[requested - 1].start, now);
    deadline = now + seconds * NS;
    atomic_store(&windows[requested - 1].end, deadline);
    atomic_fetch_or(&used_windows, 1u << (requested - 1));
    atomic_store_explicit(&active_window, requested, memory_order_release);
}
void dfu_frame_trace_swap(uint64_t swap)
{
    if (armed) atomic_store_explicit(&swap_number, swap, memory_order_relaxed);
}
static unsigned get_thread(void)
{
    if (thread_slot) return thread_slot - 1;
    unsigned t = atomic_fetch_add(&next_thread, 1);
    if (t >= THREADS) { atomic_fetch_add(&thread_overflow, 1); thread_slot = THREADS + 1; return THREADS; }
    atomic_store(&tids[t], (long)syscall(SYS_gettid));
    thread_slot = t + 1;
    return t;
}
static void trace_begin(dfu_frame_trace_scope *s, unsigned op)
{
    s->active = 0;
    unsigned w = atomic_load_explicit(&active_window, memory_order_acquire);
    if (!w || op >= DFU_TRACE_OPERATION_COUNT) return;
    unsigned t = get_thread();
    if (t >= THREADS) return;
    trace_counter *c = &windows[w - 1].counters[t][op];
    if (!admit_counter(c, w)) return;
    /* Lock waits/lookup/call/submission can occur thousands of times/frame.
     * Conditions and frame callbacks are timed on every invocation. */
    if ((op == DFU_TRACE_MUTEX_BRIDGE || op == DFU_TRACE_MUTEX_WAIT ||
         op == DFU_TRACE_JNI_CALL || op == DFU_TRACE_JNI_LOOKUP ||
         op == DFU_TRACE_JNI_REGISTRY_WAIT || op == DFU_TRACE_JNI_REGISTRY_WORK ||
         op == DFU_TRACE_GL_SUBMIT) && (++sequences[op] & (stride - 1))) {
        finish_counter(c);
        return;
    }
    s->start_ns = now_ns(CLOCK_MONOTONIC, NULL);
    s->cpu_ns = now_ns(CLOCK_THREAD_CPUTIME_ID, &s->cpu_valid);
    s->loop = atomic_load_explicit(&loop_number, memory_order_relaxed);
    s->swap = atomic_load_explicit(&swap_number, memory_order_relaxed);
    s->window = w; s->thread = t; s->operation = op; s->active = s->start_ns != 0;
    if (!s->active) finish_counter(c);
}
static void event(trace_window *w, const dfu_frame_trace_scope *s, uint64_t end, uint64_t cpu, uint64_t gpu_frame, uint64_t gpu_ns, int disjoint)
{
    int core = !gpu_frame && core_operation(s->operation);
    unsigned i = atomic_fetch_add_explicit(core ? &w->used_core : &w->used_aux, 1, memory_order_relaxed);
    if (i >= (core ? CORE_EVENTS : AUX_EVENTS)) {
        atomic_fetch_add_explicit(core ? &w->dropped_core : &w->dropped_aux, 1, memory_order_relaxed);
        return;
    }
    if (!core) i += CORE_EVENTS;
    trace_event *e = &w->events[i];
    e->start = s->start_ns; e->end = end; e->cpu = cpu; e->cpu_valid = s->cpu_valid;
    e->loop_begin = s->loop; e->loop_end = atomic_load_explicit(&loop_number, memory_order_relaxed);
    e->swap = s->swap; e->thread = s->thread; e->operation = s->operation; e->gpu_frame = gpu_frame; e->gpu_ns = gpu_ns; e->gpu_disjoint = disjoint;
    atomic_store_explicit(&e->ready, 1, memory_order_release);
}
static void trace_end(dfu_frame_trace_scope *s)
{
    if (!s || !s->active) return;
    s->active = 0;
    uint64_t end = now_ns(CLOCK_MONOTONIC, NULL), cpu = 0;
    int valid = 0;
    uint64_t cpu_end = s->cpu_valid ? now_ns(CLOCK_THREAD_CPUTIME_ID, &valid) : 0;
    s->cpu_valid = s->cpu_valid && valid && cpu_end >= s->cpu_ns;
    if (s->cpu_valid) cpu = cpu_end - s->cpu_ns;
    trace_window *w = &windows[s->window - 1];
    trace_counter *c = &w->counters[s->thread][s->operation];
    if (atomic_load(&export_started) || atomic_load(&active_window) != s->window ||
        end < s->start_ns || end > atomic_load(&w->end)) {
        atomic_fetch_add(&c->crossed, 1);
        finish_counter(c);
        return;
    }
    uint64_t wall = end - s->start_ns;
    atomic_fetch_add_explicit(&c->samples, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&c->wall, wall, memory_order_relaxed);
    atomic_fetch_add_explicit(&c->cpu, cpu, memory_order_relaxed);
    if (s->cpu_valid) atomic_fetch_add_explicit(&c->cpu_samples, 1, memory_order_relaxed);
    uint64_t old = atomic_load_explicit(&c->maximum, memory_order_relaxed);
    while (wall > old && !atomic_compare_exchange_weak_explicit(&c->maximum, &old, wall, memory_order_relaxed, memory_order_relaxed)) {}
    /* High-frequency scopes retain aggregate samples only, preventing them
     * from consuming the frame-identity event store. */
    if (s->operation < 32 || s->operation == DFU_TRACE_COND_WAIT ||
        s->operation == DFU_TRACE_COND_TIMEDWAIT || s->operation == DFU_TRACE_SWAP_LOCK ||
        s->operation == DFU_TRACE_CHOREO_CALLBACK || s->operation == DFU_TRACE_SEMAPHORE_WAIT ||
        s->operation == DFU_TRACE_LOOPER_POLL)
        event(w, s, end, cpu, 0, 0, 0);
    finish_counter(c);
}
void dfu_frame_trace_begin(dfu_frame_trace_scope *s, unsigned op)
{
    int saved_errno = errno;
    trace_begin(s, op);
    errno = saved_errno;
}
void dfu_frame_trace_end(dfu_frame_trace_scope *s)
{
    int saved_errno = errno;
    trace_end(s);
    errno = saved_errno;
}
void dfu_frame_trace_gpu(uint64_t frame, uint64_t elapsed_ns, int disjoint)
{
    unsigned w = atomic_load_explicit(&active_window, memory_order_acquire);
    if (!w || !frame) return;
    if (!admit_gpu(w)) return;
    unsigned t = get_thread();
    if (t >= THREADS) { atomic_fetch_sub(&windows[w - 1].gpu_in_flight, 1u); return; }
    dfu_frame_trace_scope s = {.start_ns = now_ns(CLOCK_MONOTONIC, NULL),
        .loop = atomic_load(&loop_number), .swap = atomic_load(&swap_number), .thread = t};
    /* Query frame and completion loop are independent identities. */
    if (s.start_ns && !atomic_load(&export_started) &&
        atomic_load(&active_window) == w && s.start_ns <= atomic_load(&windows[w - 1].end))
        event(&windows[w - 1], &s, s.start_ns, 0, frame, elapsed_ns, disjoint != 0);
    else
        atomic_fetch_add(&windows[w - 1].excluded_gpu, 1u);
    atomic_fetch_sub(&windows[w - 1].gpu_in_flight, 1u);
}
