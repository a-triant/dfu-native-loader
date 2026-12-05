/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_runtime.h"
#include "dfu_diagnostics.h"
#include "dfu_graphics.h"
#include "dfu_frame_trace.h"
#include "dfu_frame_timing.h"
#include "dfu_perf_observatory.h"
#include "dfu_perf_render_graph.h"

#include <fcntl.h>
#include <inttypes.h>
#include <malloc.h>
#include <signal.h>
#include <sys/prctl.h>
#include <time.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Returns free glibc arenas to the kernel. The managed runtime asks for this
 * after large transient loads so a 1 GiB device can reclaim the pages. */
__attribute__((visibility("default")))
int dfu_port_malloc_trim(void)
{
    return malloc_trim(0);
}

/* Android AArch64 code reads Bionic's stack guard directly from
 * TPIDR_EL0+0x28.  glibc's first executable TLS block starts immediately
 * after its 16-byte TCB, so make the first initialized executable TLS object
 * a stable pad that covers that Bionic slot on the main thread and every
 * pthread_create worker.  Keep this before any other executable TLS object;
 * the layout is checked by the AArch64 release gate. */
__attribute__((aligned(16), used))
_Thread_local char g_bionic_guard_pad[256] = { 1 };

static void emit_bionic_tls_guard_receipt(void)
{
#if defined(__aarch64__)
    uintptr_t thread_pointer;
    uintptr_t slot;
    uintptr_t pad;
    char value[256];
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(thread_pointer));
    slot = thread_pointer + (uintptr_t)0x28u;
    pad = (uintptr_t)g_bionic_guard_pad;
    (void)snprintf(value, sizeof(value),
                   "tpidr=%p slot=%p pad=%p pad_end=%p covered=%d value=%p",
                   (void *)thread_pointer, (void *)slot, (void *)pad,
                   (void *)(pad + sizeof(g_bionic_guard_pad)),
                   slot >= pad && slot + sizeof(uint64_t) <=
                       pad + sizeof(g_bionic_guard_pad),
                   (void *)*(const uintptr_t *)slot);
    dfu_diag_emit("bionic-tls-guard", value);
#else
    (void)g_bionic_guard_pad;
#endif
}

static void usage(const char *program)
{
    fprintf(stderr,
            "usage: %s [--payload-dir DIR] [--stop-after PHASE] "
            "[--files-dir DIR] [--cache-dir DIR] "
            "[--load-burst] [--no-graphics] [--frames N] [--verbose] "
            "[--continue-after-present] [--max-seconds N] "
            "[--diag-receipt PATH] [--splash] [--progress-file PATH] "
            "[--parent-pid PID]\n",
            program);
    fprintf(stderr, "phases: resolve finalize main-jni native-loader init-jni "
                    "surface surface-change focus resume render\n");
}


static volatile sig_atomic_t splash_stop_requested;
static pid_t splash_parent;
static pid_t splash_watch_pid;

static void splash_signal(int signal_number)
{
    (void)signal_number;
    splash_stop_requested = 1;
}

static void splash_sleep_ms(long milliseconds)
{
    struct timespec delay;

    delay.tv_sec = milliseconds / 1000L;
    delay.tv_nsec = (milliseconds % 1000L) * 1000000L;
    (void)nanosleep(&delay, NULL);
}

/* Latest line of the shell's phase file; missing or unreadable means "still
 * preparing", never an error. */
static void splash_read_progress(const char *path, char *out, size_t size)
{
    int fd;
    ssize_t got;
    size_t end;
    size_t start;

    if (!out || size < 2u)
        return;
    out[0] = '\0';
    if (!path)
        return;
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    got = read(fd, out, size - 1u);
    close(fd);
    if (got <= 0)
        return;
    out[got] = '\0';
    end = strlen(out);
    while (end > 0 && (out[end - 1u] == '\n' || out[end - 1u] == '\r'))
        out[--end] = '\0';
    start = end;
    while (start > 0 && out[start - 1u] != '\n')
        --start;
    if (start > 0)
        memmove(out, out + start, end - start + 1u);
    out[strcspn(out, "\r\n")] = '\0';
}

static float splash_fraction(const char *line)
{
    if (strstr(line, "preparation=PASS") || strstr(line, "preparation=FAIL"))
        return 1.0f;
    if (strstr(line, "recording-owner-files"))
        return 0.90f;
    if (strstr(line, "name=validate"))
        return 0.80f;
    if (strstr(line, "runtime-cooker") || strstr(line, "compact-v2") ||
        strstr(line, "array-optimization"))
        return 0.74f;
    if (strstr(line, "addressables=") || strstr(line, "external-data="))
        return 0.72f;
    if (strstr(line, "name=stage-copy"))
        return 0.65f;
    if (strstr(line, "name=unzip"))
        return 0.50f;
    if (strstr(line, "extracting-owner-files"))
        return 0.42f;
    if (strstr(line, "extract-location"))
        return 0.34f;
    if (strstr(line, "space-preflight"))
        return 0.28f;
    if (strstr(line, "name=verify-generated"))
        return 0.26f;
    if (strstr(line, "name=fast-check") || strstr(line, "apk-identity"))
        return 0.22f;
    if (strstr(line, "name=game-data"))
        return 0.18f;
    if (strstr(line, "validating-archive"))
        return 0.14f;
    if (strstr(line, "apk-check"))
        return 0.08f;
    if (strstr(line, "name=apk-scan"))
        return 0.06f;
    if (strstr(line, "name=layout"))
        return 0.02f;
    return 0.04f;
}

static void splash_phase(const char *line, char *out, size_t size)
{
    if (!out || size == 0)
        return;
    if (line[0] == '\0') {
        snprintf(out, size, "preparing");
        return;
    }
    if (strstr(line, "preparation=PASS"))
        snprintf(out, size, "starting the game");
    else if (strstr(line, "preparation=FAIL"))
        snprintf(out, size, "preparation failed");
    else if (strstr(line, "recording-owner-files"))
        snprintf(out, size, "recording files");
    else if (strstr(line, "name=validate"))
        snprintf(out, size, "checking game files");
    else if (strstr(line, "runtime-cooker") || strstr(line, "compact-v2") ||
             strstr(line, "array-optimization"))
        snprintf(out, size, "checking game data");
    else if (strstr(line, "name=stage-copy"))
        snprintf(out, size, "preparing game files");
    else if (strstr(line, "name=unzip"))
        snprintf(out, size, "unpacking the game");
    else if (strstr(line, "extracting-owner-files") ||
             strstr(line, "extract-location"))
        snprintf(out, size, "extracting game files");
    else if (strstr(line, "external-data=") || strstr(line, "addressables="))
        snprintf(out, size, "checking game data");
    else if (strstr(line, "space-preflight"))
        snprintf(out, size, "checking free space");
    else if (strstr(line, "name=verify-generated") ||
             strstr(line, "name=fast-check"))
        snprintf(out, size, "checking the installed files");
    else if (strstr(line, "name=game-data"))
        snprintf(out, size, "checking game data");
    else if (strstr(line, "name=apk-scan"))
        snprintf(out, size, "reading the game package");
    else if (strstr(line, "name=layout"))
        snprintf(out, size, "preparing folders");
    else if (strstr(line, "apk-identity"))
        snprintf(out, size, "checking the APK");
    else if (strstr(line, "validating-archive"))
        snprintf(out, size, "reading the APK");
    else if (strstr(line, "apk-check"))
        snprintf(out, size, "identifying the APK");
    else
        out[0] = '\0';
}

/* Draws the first-run progress screen until the launcher stops us, the parent
 * disappears, or the bounded timeout expires. A display that cannot be opened
 * is not an error: the launch continues exactly as it did before. */
/* Headless splash: the same progress reader the window loop uses, without
 * touching EGL.  The launcher's --no-graphics path and the host contract test
 * therefore execute the splash state machine instead of returning before it. */
static int run_splash_headless(const char *progress_path)
{
    char line[512];
    char phase[96];
    int trace = getenv("DFU_SPLASH_TRACE") != NULL;
    int complete;

    if (trace)
        fprintf(stderr, "splash=start mode=headless progress=%s\n",
                progress_path && *progress_path ? progress_path : "none");
    splash_read_progress(progress_path, line, sizeof(line));
    splash_phase(line, phase, sizeof(phase));
    if (phase[0] == '\0')
        snprintf(phase, sizeof(phase), "preparing");
    complete = strstr(line, "preparation=PASS") != NULL;
    if (trace) {
        fprintf(stderr, "splash=phase value=%s\n", phase);
        fprintf(stderr, "splash=stop reason=%s\n",
                complete ? "complete"
                         : strstr(line, "preparation=FAIL") ? "failed"
                                                            : "headless");
    }
    return 0;
}

static int run_splash(const char *progress_path)
{
    dfu_graphics_status status;
    struct timespec started;
    struct timespec now;
    char line[512];
    char next_phase[96];
    char current_phase[96] = "preparing";
    char detail[96];
    long elapsed;
    float next_fraction;
    float shown_fraction = 0.0f;

    memset(&status, 0, sizeof(status));
    if (dfu_graphics_prepare(&status, 0, 0) != 0)
        return 0;

    /* A splash must never outlive the launcher: without this a killed
     * launcher would leave the only process holding the display behind. */
    splash_parent = getppid();
    (void)prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (getppid() != splash_parent)
        return 0;
    signal(SIGTERM, splash_signal);
    signal(SIGINT, splash_signal);
    signal(SIGHUP, splash_signal);
    clock_gettime(CLOCK_MONOTONIC, &started);
    unsigned spin = 0;

    for (;;) {
        splash_read_progress(progress_path, line, sizeof(line));
        splash_phase(line, next_phase, sizeof(next_phase));
        if (next_phase[0] != '\0')
            snprintf(current_phase, sizeof(current_phase), "%s", next_phase);
        next_fraction = splash_fraction(line);
        if (next_fraction > shown_fraction)
            shown_fraction = next_fraction;
        clock_gettime(CLOCK_MONOTONIC, &now);
        elapsed = (long)(now.tv_sec - started.tv_sec);
        /* Moving dots prove the screen is alive even when a stage takes
         * minutes; nothing else is drawn on that line. */
        snprintf(detail, sizeof(detail), "%.*s",
                 (int)(spin % 3u) + 1, "...");
        ++spin;
        (void)dfu_graphics_splash_frame("Daggerfall Unity", current_phase,
                                        detail, shown_fraction);
        if (strstr(line, "preparation=PASS") ||
            strstr(line, "preparation=FAIL"))
            break;
        if (splash_stop_requested || getppid() != splash_parent ||
            (splash_watch_pid > 0 && kill(splash_watch_pid, 0) != 0) ||
            elapsed > 900L)
            break;
        splash_sleep_ms(250L);
    }

    dfu_graphics_shutdown(&status);
    return 0;
}

static int parse_stop(const char *text, dfu_runtime_stop_phase *phase)
{
    static const struct {
        const char *name;
        dfu_runtime_stop_phase phase;
    } values[] = {
        { "resolve", DFU_RUNTIME_STOP_RESOLVE },
        { "finalize", DFU_RUNTIME_STOP_FINALIZE },
        { "main-jni", DFU_RUNTIME_STOP_MAIN_JNI },
        { "native-loader", DFU_RUNTIME_STOP_NATIVE_LOADER },
        { "init-jni", DFU_RUNTIME_STOP_INIT_JNI },
        { "surface", DFU_RUNTIME_STOP_SURFACE },
        { "surface-change", DFU_RUNTIME_STOP_SURFACE_CHANGE },
        { "focus", DFU_RUNTIME_STOP_FOCUS },
        { "resume", DFU_RUNTIME_STOP_RESUME },
        { "render", DFU_RUNTIME_STOP_RENDER },
    };
    for (size_t index = 0; index < sizeof(values) / sizeof(values[0]); ++index) {
        if (strcmp(text, values[index].name) == 0) {
            *phase = values[index].phase;
            return 0;
        }
    }
    return -1;
}

static void print_receipt(const dfu_runtime_receipt *receipt)
{
    printf("build_family=%s\n",
           receipt->build_family[0] ? receipt->build_family : "UNKNOWN");
    printf("process_arch=%s mapped=%d relocated=%d providers=%d resolved=%d "
           "finalized=%d\n",
           nxloader_arch_string(receipt->process_arch), receipt->mapped,
           receipt->relocated, receipt->providers_registered, receipt->resolved,
           receipt->finalized);
    printf("main_initializers=%d main_jni=%d native_loader=%d "
           "unity_initializers=%d unity_jni=%d il2cpp_initializers=%d "
           "il2cpp_jni=%d init_jni=%d surface_created=%d surface_changed=%d "
           "focus=%d resume=%d native_render=%d render_return=%d\n",
           receipt->main_initializers, receipt->main_jni_onload,
           receipt->native_loader, receipt->unity_initializers,
           receipt->unity_jni_onload, receipt->il2cpp_initializers,
           receipt->il2cpp_jni_onload, receipt->init_jni,
           receipt->surface_created, receipt->surface_changed,
           receipt->focus_gained, receipt->resumed, receipt->native_render_called,
           receipt->native_render_return);
    printf("focus_lost=%d paused=%d low_memory_deliveries=%u adapter_first_present=%d "
           "swappy_force_disabled=%d swappy_wait_fallback_enabled=%d\n",
           receipt->focus_lost, receipt->paused, receipt->low_memory_deliveries,
           receipt->adapter_first_present, receipt->swappy_force_disabled,
           receipt->swappy_wait_fallback_enabled);
    printf("render_iterations=%" PRIu64 " presented_frames=%" PRIu64
           " guest_swap_calls=%" PRIu64 " host_swap_calls=%" PRIu64
           " loop_time_limit=%d\n",
           receipt->native_render_iterations, receipt->presented_frames,
           receipt->guest_swap_calls, receipt->host_swap_calls,
           receipt->loop_time_limit_reached);
    printf("render_timing first_start_ns=%" PRIu64
           " last_start_ns=%" PRIu64 " last_return_ns=%" PRIu64
           " first_present_ns=%" PRIu64 " last_present_ns=%" PRIu64
           " pacing_intervals=%" PRIu64 " pacing_total_ns=%" PRIu64 "\n",
           receipt->first_render_start_ns, receipt->last_render_start_ns,
           receipt->last_render_return_ns, receipt->first_present_ns,
           receipt->last_present_ns, receipt->frame_pacing_intervals,
           receipt->frame_pacing_interval_total_ns);
    printf("auto_import requested=%d triggered=%d succeeded=%d source_cleaned=%d attempts=%u\n",
           receipt->auto_import_requested, receipt->auto_import_triggered,
           receipt->auto_import_succeeded,
           receipt->auto_import_source_cleaned, receipt->auto_import_attempts);
    printf("sdl_events available=%d pumped=%" PRIu64 " quit=%" PRIu64
           " focus_lost=%" PRIu64 " focus_gained=%" PRIu64
           " device_removed=%" PRIu64 "\n",
           receipt->sdl_event_pump_available, receipt->sdl_events_pumped,
           receipt->sdl_quit_events, receipt->sdl_focus_lost_events,
           receipt->sdl_focus_gained_events,
           receipt->sdl_device_removed_events);
    printf("imports unique=%zu strong=%zu weak=%zu direct=%zu bridge=%zu "
           "unavailable=%zu weak_zero_candidates=%zu missing_strong=%zu\n",
           receipt->imports.unique_imports, receipt->imports.strong_imports,
           receipt->imports.weak_imports, receipt->imports.host_direct,
           receipt->imports.bridge, receipt->imports.unavailable,
           receipt->imports.weak_zero_candidates,
           receipt->imports.missing_strong);
    printf("graphics stage=%s provider=%s size=%dx%d sdl=%d sdl_init=%d "
           "sdl_window=%d sdl_current=%d egl=%d gles=%d "
           "requested_client_version=%d context_client_version=%d "
           "egl_error=%d gles_version=%s\n",
           dfu_graphics_stage_string(receipt->graphics.stage),
           receipt->graphics.provider, receipt->graphics.width,
           receipt->graphics.height, receipt->graphics.sdl_provider_found,
           receipt->graphics.sdl_video_initialized,
           receipt->graphics.sdl_window_created,
           receipt->graphics.sdl_context_current,
           receipt->graphics.egl_provider_found,
           receipt->graphics.gles_provider_found,
           receipt->graphics.requested_client_version,
           receipt->graphics.context_client_version,
           receipt->graphics.egl_error,
           receipt->graphics.gles_version[0] ? receipt->graphics.gles_version : "unknown");
    if (receipt->stopped_after != DFU_RUNTIME_STOP_NONE)
        printf("stopped_after=%s\n",
               dfu_runtime_stop_phase_string(receipt->stopped_after));
    if (receipt->first_failure != NXLOADER_OK)
        printf("first_failure=%s phase=%s detail=%s\n",
               nxloader_result_string(receipt->first_failure),
               receipt->failure_phase, receipt->failure_detail);
}

int main(int argc, char **argv)
{
    dfu_runtime_config config;
    const char *splash_progress = NULL;
    int splash_mode = 0;
    dfu_runtime *runtime = NULL;
    dfu_runtime_receipt receipt = { .struct_size = sizeof(receipt) };
    nxloader_result result;
    int bounded_stop = 0;
    int guest_teardown_unsafe = 0;
    dfu_runtime_config_init(&config);
#if defined(__GLIBC__)
    /* Bound the glibc arena count before any guest thread allocates: the
     * default of 8 per core multiplies fragmentation on a 1 GiB device. */
    mallopt(M_ARENA_MAX, 4);
    mallopt(M_TRIM_THRESHOLD, 128 * 1024);
#endif
    for (int index = 1; index < argc; ++index) {
        if (strcmp(argv[index], "--payload-dir") == 0 && index + 1 < argc) {
            config.payload_dir = argv[++index];
        } else if (strcmp(argv[index], "--files-dir") == 0 &&
                   index + 1 < argc) {
            config.files_dir = argv[++index];
        } else if (strcmp(argv[index], "--cache-dir") == 0 &&
                   index + 1 < argc) {
            config.cache_dir = argv[++index];
        } else if (strcmp(argv[index], "--stop-after") == 0 && index + 1 < argc) {
            if (parse_stop(argv[++index], &config.stop_after) != 0) {
                usage(argv[0]);
                return 2;
            }
        } else if (strcmp(argv[index], "--load-burst") == 0) {
            config.load_burst = 1;
        } else if (strcmp(argv[index], "--no-graphics") == 0) {
            config.graphics = 0;
        } else if (strcmp(argv[index], "--frames") == 0 && index + 1 < argc) {
            config.frames = atoi(argv[++index]);
        } else if (strcmp(argv[index], "--continue-after-present") == 0) {
            config.continue_after_present = 1;
        } else if (strcmp(argv[index], "--max-seconds") == 0 &&
                   index + 1 < argc) {
            config.max_seconds = atoi(argv[++index]);
        } else if (strcmp(argv[index], "--verbose") == 0) {
            config.verbose = 1;
        } else if (strcmp(argv[index], "--diag-receipt") == 0 &&
                   index + 1 < argc) {
            config.diagnostic_receipt_path = argv[++index];
        } else if (strcmp(argv[index], "--splash") == 0) {
            splash_mode = 1;
        } else if (strcmp(argv[index], "--progress-file") == 0 &&
                   index + 1 < argc) {
            splash_progress = argv[++index];
        } else if (strcmp(argv[index], "--parent-pid") == 0 &&
                   index + 1 < argc) {
            splash_watch_pid = (pid_t)atoi(argv[++index]);
        } else {
            usage(argv[0]);
            return 2;
        }
    }
    if (splash_mode)
        return config.graphics ? run_splash(splash_progress)
                               : run_splash_headless(splash_progress);
    if (config.diagnostic_receipt_path &&
        dfu_diag_start(config.diagnostic_receipt_path) != 0) {
        perror("dfu diagnostic receipt");
        return 2;
    }
    if (!dfu_diag_is_active()) {
        /* Production crash reporting. The report is a handful of lines on
         * stderr, which the launcher keeps in log.txt; the diagnostic receipt
         * stays off so no per-event logging is enabled. */
        int crash_report_fd = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3);
        if (crash_report_fd >= 0 &&
            dfu_crash_report_enable(crash_report_fd) != 0)
            close(crash_report_fd);
    }
    emit_bionic_tls_guard_receipt();
    result = dfu_runtime_create(&config, &runtime);
    if (result == NXLOADER_OK)
        result = dfu_runtime_run(runtime);
    if (runtime) {
        dfu_runtime_get_receipt(runtime, &receipt);
        print_receipt(&receipt);
        bounded_stop = config.stop_after != DFU_RUNTIME_STOP_NONE;
        guest_teardown_unsafe =
            receipt.main_initializers || receipt.main_jni_onload ||
            receipt.native_loader || receipt.unity_initializers ||
            receipt.unity_jni_onload || receipt.il2cpp_initializers ||
            receipt.il2cpp_jni_onload || receipt.init_jni ||
            receipt.surface_created || receipt.surface_changed ||
            receipt.focus_gained || receipt.resumed ||
            receipt.native_render_called;
        if (!bounded_stop && guest_teardown_unsafe) {
            /* Unity/IL2CPP may have live worker threads after any guest
             * lifecycle boundary.  Unmapping their manually loaded modules
             * here turns a recoverable runtime result into an authentic
             * instruction-fetch SIGSEGV.  Keep the guest image alive until
             * process teardown; the kernel then reclaims it atomically with
             * all remaining guest threads. */
            dfu_diag_emit("runtime-teardown",
                          "guest-mappings-retained-process-teardown");
            dfu_perf_observatory_finish_output();
            dfu_perf_render_graph_finish_output();
            dfu_frame_trace_export();
            dfu_frame_timing_finish();
            fflush(NULL);
            _exit(result == NXLOADER_OK ? 0 : 1);
        }
        if (!bounded_stop)
            dfu_runtime_destroy(runtime);
    }
    /* A bounded child may have started Unity/IL2CPP worker threads.  Their
     * guest code can still be executing after the requested checkpoint, so
     * unmapping the manually loaded modules from this process is unsafe.  The
     * child has already emitted its receipt; flush host stdio and let process
     * teardown reclaim the address space instead of fabricating a clean
     * runtime destroy. */
    if (bounded_stop) {
        dfu_perf_observatory_finish_output();
        dfu_perf_render_graph_finish_output();
        dfu_frame_trace_export();
        dfu_frame_timing_finish();
        fflush(NULL);
        _exit(result == NXLOADER_OK ? 0 : 1);
    }
    /* Host execution is deliberately stopped at the first guest instruction
     * boundary.  A stop gate is a successful diagnostic command; an
     * unrequested host EARCH is reported as a non-zero result. */
    if (result == NXLOADER_EARCH && config.stop_after == DFU_RUNTIME_STOP_NONE)
        return 3;
    return result == NXLOADER_OK ? 0 : 1;
}
