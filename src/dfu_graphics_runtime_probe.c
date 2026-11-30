/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_graphics.h"
#include "dfu_perf_observatory.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

/* Standalone ARM64 diagnostic has the same reserved Bionic guard location as
 * the loader. This tool never maps or executes an Android payload. */
__attribute__((aligned(16), used))
_Thread_local char graphics_probe_guard_pad[256] = { 1 };

static int exercise(dfu_graphics_status *status, int query_probe)
{
    typedef void *(*display_fn)(void *);
    typedef unsigned (*init_fn)(void *, int *, int *);
    typedef unsigned (*choose_fn)(void *, const int *, void **, int, int *);
    typedef void *(*surface_fn)(void *, void *, void *, const int *);
    typedef void *(*context_fn)(void *, void *, void *, const int *);
    typedef unsigned (*current_fn)(void *, void *, void *, void *);
    typedef unsigned (*swap_fn)(void *, void *);
    typedef unsigned (*destroy_fn)(void *, void *);
    typedef const unsigned char *(*string_fn)(unsigned);
    typedef void (*clear_color_fn)(float, float, float, float);
    typedef void (*clear_fn)(unsigned);
    typedef unsigned (*error_fn)(void);
#define LOAD(type, name) type name = (type)dfu_graphics_lookup(#name); if (!name) return 1
    LOAD(display_fn, eglGetDisplay); LOAD(init_fn, eglInitialize);
    LOAD(choose_fn, eglChooseConfig); LOAD(surface_fn, eglCreateWindowSurface);
    LOAD(context_fn, eglCreateContext); LOAD(current_fn, eglMakeCurrent);
    LOAD(swap_fn, eglSwapBuffers); LOAD(destroy_fn, eglDestroyContext);
    LOAD(destroy_fn, eglDestroySurface); LOAD(string_fn, glGetString);
    LOAD(clear_color_fn, glClearColor); LOAD(clear_fn, glClear);
    LOAD(error_fn, glGetError);
#undef LOAD
    int n = 0; void *config = NULL;
    int attrs[] = { 0x3038 }, version[] = { 0x3098, 3, 0x3038 };
    void *display = eglGetDisplay(NULL);
    if (!display || !eglInitialize(display, NULL, NULL) ||
        !eglChooseConfig(display, attrs, &config, 1, &n) || n != 1) return 1;
    void *surface = eglCreateWindowSurface(display, config, NULL, NULL);
    void *context = eglCreateContext(display, config, NULL, version);
    if (!surface || !context || !eglMakeCurrent(display, surface, surface, context)) {
        (void)eglMakeCurrent(display, NULL, NULL, NULL);
        if (context) (void)eglDestroyContext(display, context);
        if (surface) (void)eglDestroySurface(display, surface);
        return 1;
    }
    const char *renderer = (const char *)glGetString(0x1f01);
    const char *vendor = (const char *)glGetString(0x1f00);
    printf("graphics-device renderer=%s vendor=%s\n", renderer ? renderer : "NULL", vendor ? vendor : "NULL");
    int valid = renderer && vendor;
    int query_available = 0;
    for (int i = 0; i < 3; i++) {
        if (query_probe) {
            dfu_perf_gpu_timer_begin_if_needed();
            query_available |= dfu_perf_observatory_gpu_timing_enabled();
        }
        glClearColor(.25f, .5f, .75f, 1.f); glClear(0x4000);
        if (!eglSwapBuffers(display, surface) || dfu_graphics_present_once(status)) valid = 0;
    }
    unsigned error = glGetError();
    valid = valid && !error && status->host_swap_calls == 3;
    printf("context-exercise result=%s host_swaps=%llu gl_error=%u\n",
           valid ? "PASS" : "FAIL", (unsigned long long)status->host_swap_calls, error);
    /* The diagnostic control destroys its actual current owner. Ordinary
     * exercise retains the separately qualified unbind-then-destroy route. */
    if ((!query_probe && !eglMakeCurrent(display, NULL, NULL, NULL)) ||
        !eglDestroyContext(display, context) || !eglDestroySurface(display, surface)) valid = 0;
    if (query_probe) {
        int retired = !dfu_perf_observatory_gpu_timing_enabled();
        valid = valid && query_available && retired;
        printf("query-owner-probe result=%s available=%d retired=%d\n",
               valid ? "PASS" : "UNQUALIFIED", query_available, retired);
    }
    return valid ? 0 : 1;
}

int main(int argc, char **argv)
{
    dfu_graphics_status status;
    const int result = dfu_graphics_prepare(&status, 640, 480);

    printf("graphics-probe result=%d stage=%s provider=%s "
           "sdl=%d sdl_init=%d window=%d current=%d egl=%d gles=%d "
           "size=%dx%d requested=%d context=%d egl_error=%d "
           "gles_version=%s failure=%s\n",
           result, dfu_graphics_stage_string(status.stage), status.provider,
           status.sdl_provider_found, status.sdl_video_initialized,
           status.sdl_window_created, status.sdl_context_current,
           status.egl_provider_found, status.gles_provider_found,
           status.width, status.height, status.requested_client_version,
           status.context_client_version, status.egl_error,
           status.gles_version[0] ? status.gles_version : "unknown",
           status.failure[0] ? status.failure : "none");
    int query_probe = argc == 2 && strcmp(argv[1], "--exercise-gpu") == 0;
    int exercised = result == 0 && argc == 2 &&
                    (strcmp(argv[1], "--exercise") == 0 || query_probe);
    int exercise_result = exercised ? exercise(&status, query_probe) : 0;
    dfu_graphics_shutdown(&status);
    return result == 0 && exercise_result == 0 ? 0 : 1;
}
