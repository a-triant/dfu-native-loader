/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "dfu_preflight.h"

#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Same soname candidates the runtime tries, in the same order. */
static const char *const sdl_names[] = {
    "libSDL2-2.0.so.0", "libSDL2.so", NULL,
};
static const char *const egl_names[] = {
    "libEGL.so.1", "libEGL.so", "libEGL.so.0", NULL,
};
static const char *const gles_names[] = {
    "libGLESv2.so.2", "libGLESv2.so", "libGLESv2.so.0", NULL,
};
static const char *const zlib_names[] = {
    "libz.so.1", "libz.so", NULL,
};

/* The runtime's own completeness sets. A host that satisfies these is a host
 * the loader already knows how to drive. */
static const char *const sdl_graphics_symbols[] = {
    "SDL_InitSubSystem",
    "SDL_QuitSubSystem",
    "SDL_GL_SetAttribute",
    "SDL_GetDesktopDisplayMode",
    "SDL_CreateWindow",
    "SDL_DestroyWindow",
    "SDL_GL_CreateContext",
    "SDL_GL_DeleteContext",
    "SDL_GL_MakeCurrent",
    "SDL_GL_GetCurrentContext",
    "SDL_GL_GetCurrentWindow",
    "SDL_GL_GetDrawableSize",
    "SDL_GL_SwapWindow",
    "SDL_GetCurrentVideoDriver",
    NULL,
};
static const char *const sdl_audio_symbols[] = {
    "SDL_WasInit",
    "SDL_InitSubSystem",
    "SDL_QuitSubSystem",
    "SDL_OpenAudioDevice",
    "SDL_CloseAudioDevice",
    "SDL_PauseAudioDevice",
    "SDL_GetCurrentAudioDriver",
    "SDL_GetError",
    NULL,
};
static const char *const egl_symbols[] = {
    "eglGetDisplay",
    "eglInitialize",
    "eglBindAPI",
    "eglChooseConfig",
    "eglCreateContext",
    "eglQueryContext",
    "eglCreatePbufferSurface",
    "eglMakeCurrent",
    "eglGetCurrentDisplay",
    "eglGetCurrentSurface",
    "eglGetCurrentContext",
    NULL,
};
static const char *const zlib_symbols[] = {
    "inflate", "inflateEnd", "inflateInit2_", NULL,
};

typedef struct dependency_report {
    int sdl_found;
    int sdl_complete;
    int sdl_audio_complete;
    int egl_found;
    int egl_complete;
    int gles_found;
    int zlib_found;
    int zlib_complete;
    char sdl_version[32];
    char source[64];
} dependency_report;

static void *open_first(const char *const *names, const char **opened)
{
    for (int index = 0; names[index]; ++index) {
        void *handle = dlopen(names[index], RTLD_LAZY | RTLD_LOCAL);
        if (handle) {
            if (opened)
                *opened = names[index];
            return handle;
        }
    }
    if (opened)
        *opened = NULL;
    return NULL;
}

static int have_all(void *handle, const char *const *symbols,
                    const char **first_missing)
{
    if (!handle) {
        if (first_missing)
            *first_missing = NULL;
        return 0;
    }
    for (int index = 0; symbols[index]; ++index) {
        if (!dlsym(handle, symbols[index])) {
            if (first_missing)
                *first_missing = symbols[index];
            return 0;
        }
    }
    if (first_missing)
        *first_missing = NULL;
    return 1;
}

int dfu_preflight_symbols_present(void *handle, const char *const *symbols)
{
    return have_all(handle, symbols, NULL);
}

/* SDL_GetVersion fills SDL_version, which is three bytes in a fixed order, not
 * a packed integer, so the struct is mirrored here instead of decoded. */
typedef struct dfu_sdl_version {
    unsigned char major;
    unsigned char minor;
    unsigned char patch;
} dfu_sdl_version;

static void read_sdl_version(void *handle, char *out, size_t capacity)
{
    out[0] = '\0';
    if (!handle)
        return;
    typedef void (*sdl_get_version_fn)(dfu_sdl_version *version);
    sdl_get_version_fn get_version =
        (sdl_get_version_fn)dlsym(handle, "SDL_GetVersion");
    if (!get_version)
        return;
    dfu_sdl_version version = { 0, 0, 0 };
    get_version(&version);
    (void)snprintf(out, capacity, "%u.%u.%u", (unsigned)version.major,
                   (unsigned)version.minor, (unsigned)version.patch);
}

static void report_line(const dependency_report *report)
{
    char sdl[96];
    if (report->sdl_found && report->sdl_complete && report->sdl_audio_complete)
        (void)snprintf(sdl, sizeof(sdl), "sdl2=ok %s",
                       report->sdl_version[0] ? report->sdl_version : "version unknown");
    else if (report->sdl_found)
        (void)snprintf(sdl, sizeof(sdl), "sdl2=incomplete %s",
                       report->sdl_version[0] ? report->sdl_version : "version unknown");
    else
        (void)snprintf(sdl, sizeof(sdl), "sdl2=MISSING");

    fprintf(stderr,
            "[PRV2 DEP] %s egl=%s gles2=%s zlib=%s\n",
            sdl,
            report->egl_found ? (report->egl_complete ? "ok" : "incomplete")
                              : "MISSING",
            report->gles_found ? "ok" : "MISSING",
            report->zlib_found ? (report->zlib_complete ? "ok" : "incomplete")
                               : "MISSING");
    fflush(stderr);
}

int dfu_preflight_check(int allow_missing_sdl)
{
    const char *disable = getenv("DFU_DEP_CHECK");
    if (disable && disable[0] && strcmp(disable, "0") == 0) {
        fprintf(stderr, "[PRV2 DEP] check=off source=env\n");
        fflush(stderr);
        return 0;
    }
    if (!allow_missing_sdl) {
        const char *allow = getenv("DFU_DEP_ALLOW_NO_SDL");
        if (allow && allow[0] == '1')
            allow_missing_sdl = 1;
    }

    dependency_report report;
    memset(&report, 0, sizeof(report));

    const char *sdl_source = NULL;
    const char *egl_source = NULL;
    const char *gles_source = NULL;
    const char *zlib_source = NULL;

    void *sdl = open_first(sdl_names, &sdl_source);
    void *egl = open_first(egl_names, &egl_source);
    void *gles = open_first(gles_names, &gles_source);
    void *zlib = open_first(zlib_names, &zlib_source);

    const char *sdl_missing = NULL;
    const char *egl_missing = NULL;
    const char *zlib_missing = NULL;

    report.sdl_found = sdl != NULL;
    report.sdl_complete = have_all(sdl, sdl_graphics_symbols, &sdl_missing);
    report.sdl_audio_complete = have_all(sdl, sdl_audio_symbols, NULL);
    read_sdl_version(sdl, report.sdl_version, sizeof(report.sdl_version));

    report.egl_found = egl != NULL;
    report.egl_complete = have_all(egl, egl_symbols, &egl_missing);
    report.gles_found = gles != NULL && dlsym(gles, "glGetString") != NULL;

    report.zlib_found = zlib != NULL;
    report.zlib_complete = have_all(zlib, zlib_symbols, &zlib_missing);

    report_line(&report);

    /* The soname that answered is worth one line: it is the difference between
     * "this host has SDL2" and "this host has the SDL2 this build was tested
     * against". */
    fprintf(stderr, "[PRV2 DEP] providers sdl=%s egl=%s gles2=%s zlib=%s\n",
            sdl_source ? sdl_source : "none",
            egl_source ? egl_source : "none",
            gles_source ? gles_source : "none",
            zlib_source ? zlib_source : "none");
    if (sdl_missing)
        fprintf(stderr, "[PRV2 DEP] sdl2 lacks %s\n", sdl_missing);
    if (egl_missing)
        fprintf(stderr, "[PRV2 DEP] egl lacks %s\n", egl_missing);
    if (zlib_missing)
        fprintf(stderr, "[PRV2 DEP] zlib lacks %s\n", zlib_missing);
    if (report.sdl_found && !report.sdl_audio_complete)
        fprintf(stderr, "[PRV2 DEP] sdl2 audio entry points incomplete; "
                        "the runtime will start without sound\n");
    fflush(stderr);

    int ok = 1;
    if (!report.egl_found || !report.egl_complete) {
        fprintf(stderr, "[PRV2 DEP] egl is required for any frame to be shown\n");
        ok = 0;
    }
    if (!report.gles_found) {
        fprintf(stderr, "[PRV2 DEP] libGLESv2 is required for any frame to be shown\n");
        ok = 0;
    }
    if (!report.zlib_found || !report.zlib_complete) {
        fprintf(stderr, "[PRV2 DEP] zlib is required by the guest import set\n");
        ok = 0;
    }
    if (!report.sdl_found || !report.sdl_complete) {
        if (allow_missing_sdl)
            fprintf(stderr, "[PRV2 DEP] sdl2 is missing and the runtime cannot "
                            "present without it; continuing because it was overridden\n");
        else {
            fprintf(stderr, "[PRV2 DEP] sdl2 is required to present a frame; "
                            "set DFU_DEP_ALLOW_NO_SDL=1 to start anyway\n");
            ok = 0;
        }
    }

    if (sdl)
        dlclose(sdl);
    if (egl)
        dlclose(egl);
    if (gles)
        dlclose(gles);
    if (zlib)
        dlclose(zlib);
    return ok ? 0 : -1;
}
