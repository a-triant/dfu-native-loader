/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_android.h"
#include "dfu_frame_trace.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DFU_WINDOW_MAGIC UINT32_C(0x4446574e)
#define DFU_LOOPER_MAGIC UINT32_C(0x44464c50)

struct dfu_native_window {
    uint32_t magic;
    uint32_t reserved;
    int refs;
    int width;
    int height;
    void *surface;
    pthread_mutex_t lock;
};

struct dfu_looper {
    uint32_t magic;
    int refs;
    int owner_alive;
    int read_fd;
    int write_fd;
    pthread_mutex_t lock;
};

static pthread_mutex_t android_lock = PTHREAD_MUTEX_INITIALIZER;
static _Thread_local dfu_looper *thread_looper;
static pthread_once_t looper_key_once = PTHREAD_ONCE_INIT;
static pthread_key_t looper_key;
static int looper_key_error;
static int default_width = 640;
static int default_height = 480;
static int display_env_applied;
static int guest_surface_width;
static int guest_surface_height;
static int guest_surface_valid;
static int env_dimension(const char *name, int fallback);

/* The launcher knows the resolution the game is configured for.  When it
 * exports it, report that size through the display metrics as well, so the
 * game sees one consistent screen size instead of the panel size for metrics
 * and its own resolution for rendering.  Applied once: a later surface resize
 * from the guest still wins through dfu_android_window_set_size(). */
static void android_display_apply_env(void)
{
    int width;
    int height;

    if (display_env_applied)
        return;
    display_env_applied = 1;
    width = env_dimension("DFU_SURFACE_WIDTH", default_width);
    height = env_dimension("DFU_SURFACE_HEIGHT", default_height);
    if (width > 0 && height > 0) {
        default_width = width;
        default_height = height;
    }
}

static int env_dimension(const char *name, int fallback)
{
    const char *value = getenv(name);
    char *end = NULL;
    long parsed;
    if (!value || !*value)
        return fallback;
    parsed = strtol(value, &end, 10);
    if (end == value || *end || parsed < 1 || parsed > 16384)
        return fallback;
    return (int)parsed;
}

static void window_init_size(dfu_native_window *window)
{
    window->width = env_dimension("DFU_SURFACE_WIDTH", default_width);
    window->height = env_dimension("DFU_SURFACE_HEIGHT", default_height);
}

/* The size the guest last declared for its window buffers.  Unity reports a
 * resolution change through ANativeWindow_setBuffersGeometry before it draws
 * at that resolution, so this is the live render size.  The packaged settings
 * file only changes when the game saves its settings, which is a separate
 * moment and can trail the frames that already render at the new size. */
void dfu_android_guest_surface_note(int width, int height)
{
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384)
        return;
    pthread_mutex_lock(&android_lock);
    guest_surface_width = width;
    guest_surface_height = height;
    guest_surface_valid = 1;
    pthread_mutex_unlock(&android_lock);
}

int dfu_android_guest_surface_size(int *width, int *height)
{
    int valid;

    pthread_mutex_lock(&android_lock);
    valid = guest_surface_valid;
    if (valid) {
        if (width)
            *width = guest_surface_width;
        if (height)
            *height = guest_surface_height;
    }
    pthread_mutex_unlock(&android_lock);
    return valid;
}

void dfu_android_window_set_size(int width, int height)
{
    pthread_mutex_lock(&android_lock);
    if (width > 0 && width <= 16384)
        default_width = width;
    if (height > 0 && height <= 16384)
        default_height = height;
    pthread_mutex_unlock(&android_lock);
}

/* The guest owns the screen size once it has declared one.  A drawable
 * refresh must not overwrite the display metrics with the panel size: the
 * managed UI lays out against the metrics while the presenter scales the
 * guest buffer into the drawable.  Before the first declaration, the
 * drawable is the only size known and seeds the metrics. */
void dfu_android_drawable_size_refresh(int width, int height)
{
    /* One acquisition closes the check-then-write race: a guest geometry
     * declaration between the two locks would otherwise be overwritten by
     * the panel size and never repaired. */
    pthread_mutex_lock(&android_lock);
    if (!guest_surface_valid) {
        if (width > 0 && width <= 16384)
            default_width = width;
        if (height > 0 && height <= 16384)
            default_height = height;
    }
    pthread_mutex_unlock(&android_lock);
}

void dfu_android_display_get_size(int *width, int *height)
{
    int current_width;
    int current_height;

    if (!width || !height)
        return;
    android_display_apply_env();
    pthread_mutex_lock(&android_lock);
    current_width = default_width;
    current_height = default_height;
    pthread_mutex_unlock(&android_lock);
    *width = current_width;
    *height = current_height;
}

dfu_native_window *dfu_android_window_from_surface(void *surface)
{
    dfu_native_window *window = calloc(1, sizeof(*window));
    if (!window)
        return NULL;
    window->magic = DFU_WINDOW_MAGIC;
    window->refs = 1;
    window->surface = surface;
    if (pthread_mutex_init(&window->lock, NULL) != 0) {
        free(window);
        return NULL;
    }
    pthread_mutex_lock(&android_lock);
    window_init_size(window);
    /* The first surface seeds the live geometry from the same launcher
     * values the display metrics use.  A later surface must not overwrite a
     * size the guest has already declared for itself. */
    if (!guest_surface_valid && window->width > 0 && window->height > 0) {
        guest_surface_width = window->width;
        guest_surface_height = window->height;
        guest_surface_valid = 1;
    }
    pthread_mutex_unlock(&android_lock);
    return window;
}

static int window_valid(const dfu_native_window *window)
{
    return window && window->magic == DFU_WINDOW_MAGIC;
}

static void android_window_acquire(dfu_native_window *window)
{
    if (!window_valid(window))
        return;
    pthread_mutex_lock(&window->lock);
    if (window->refs > 0)
        window->refs++;
    pthread_mutex_unlock(&window->lock);
}

static void android_window_release(dfu_native_window *window)
{
    int destroy = 0;
    if (!window_valid(window))
        return;
    pthread_mutex_lock(&window->lock);
    if (window->refs > 0 && --window->refs == 0)
        destroy = 1;
    pthread_mutex_unlock(&window->lock);
    if (destroy) {
        window->magic = 0;
        pthread_mutex_destroy(&window->lock);
        free(window);
    }
}

static int android_window_width(const dfu_native_window *window)
{
    int result = 0;
    if (!window_valid(window))
        return 0;
    pthread_mutex_lock((pthread_mutex_t *)&window->lock);
    result = window->width;
    pthread_mutex_unlock((pthread_mutex_t *)&window->lock);
    return result;
}

static int android_window_height(const dfu_native_window *window)
{
    int result = 0;
    if (!window_valid(window))
        return 0;
    pthread_mutex_lock((pthread_mutex_t *)&window->lock);
    result = window->height;
    pthread_mutex_unlock((pthread_mutex_t *)&window->lock);
    return result;
}

static int android_window_geometry(dfu_native_window *window, int width,
                                   int height, int format)
{
    int changed;
    int surface_width;
    int surface_height;
    (void)format;
    if (!window_valid(window))
        return -EINVAL;
    pthread_mutex_lock(&window->lock);
    changed = (width > 0 && width != window->width) ||
              (height > 0 && height != window->height);
    if (width > 0)
        window->width = width;
    if (height > 0)
        window->height = height;
    surface_width = window->width;
    surface_height = window->height;
    if (changed)
        fprintf(stderr, "[WINDOW] geometry=%dx%d format=%d\n", window->width,
                window->height, format);
    pthread_mutex_unlock(&window->lock);
    /* Publish the size the guest will draw at before it draws the frame: the
     * presenter reads this to size its scaling target, and waiting for the
     * settings file or the next swap leaves one frame rendering into the old
     * target. */
    dfu_android_guest_surface_note(surface_width, surface_height);
    /* The guest resized its own surface.  Report the same size through the
     * display metrics as well: the game derives its screen size from there, and
     * a stale value makes it hit-test in one resolution while it renders in
     * another, so menu activation misses by the difference. */
    if (width > 0 || height > 0)
        dfu_android_window_set_size(width, height);
    return 0;
}

static dfu_native_window *android_window_from_surface(void *env,
                                                       void *surface)
{
    (void)env;
    return dfu_android_window_from_surface(surface);
}

void dfu_android_window_set_size(int width, int height);

int dfu_android_window_get_size(const dfu_native_window *window, int *width,
                                int *height)
{
    if (!window_valid(window) || !width || !height)
        return -EINVAL;
    *width = android_window_width(window);
    *height = android_window_height(window);
    return (*width > 0 && *height > 0) ? 0 : -EINVAL;
}

static dfu_looper *looper_new(void)
{
    int descriptors[2];
    dfu_looper *looper;
    if (pipe(descriptors) != 0)
        return NULL;
    looper = calloc(1, sizeof(*looper));
    if (!looper) {
        close(descriptors[0]);
        close(descriptors[1]);
        return NULL;
    }
    looper->magic = DFU_LOOPER_MAGIC;
    looper->refs = 1;
    looper->owner_alive = 1;
    looper->read_fd = descriptors[0];
    looper->write_fd = descriptors[1];
    for (unsigned i = 0; i < 2; ++i) {
        int fd = descriptors[i];
        int flags = fcntl(fd, F_GETFL, 0);
        if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
            fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) {
            close(descriptors[0]);
            close(descriptors[1]);
            free(looper);
            return NULL;
        }
    }
    if (pthread_mutex_init(&looper->lock, NULL) != 0) {
        close(descriptors[0]);
        close(descriptors[1]);
        free(looper);
        return NULL;
    }
    return looper;
}

static void looper_destroy(dfu_looper *looper)
{
    close(looper->read_fd);
    close(looper->write_fd);
    looper->magic = 0;
    pthread_mutex_destroy(&looper->lock);
    free(looper);
}

static void looper_owner_exit(void *opaque)
{
    dfu_looper *looper = opaque;
    thread_looper = NULL;
    pthread_mutex_lock(&looper->lock);
    /* prepare/forThread return a borrowed handle. Keep the thread's reference
     * separate from acquire/release pairs held by other users. */
    looper->owner_alive = 0;
    if (looper->refs > 0) --looper->refs;
    int destroy = looper->refs == 0;
    pthread_mutex_unlock(&looper->lock);
    if (destroy) looper_destroy(looper);
}

static void looper_key_init(void)
{
    looper_key_error = pthread_key_create(&looper_key, looper_owner_exit);
}

dfu_looper *dfu_android_looper_for_thread(void)
{
    return thread_looper;
}

dfu_looper *dfu_android_looper_prepare(int options)
{
    (void)options;
    if (!thread_looper) {
        if (pthread_once(&looper_key_once, looper_key_init) != 0 || looper_key_error)
            return NULL;
        dfu_looper *candidate = looper_new();
        if (!candidate) return NULL;
        if (pthread_setspecific(looper_key, candidate) != 0) {
            looper_destroy(candidate);
            return NULL;
        }
        thread_looper = candidate;
    }
    return thread_looper;
}

static void android_looper_acquire(dfu_looper *looper)
{
    if (!looper || looper->magic != DFU_LOOPER_MAGIC)
        return;
    pthread_mutex_lock(&looper->lock);
    if (looper->refs > 0)
        looper->refs++;
    pthread_mutex_unlock(&looper->lock);
}

static void android_looper_release(dfu_looper *looper)
{
    int destroy = 0;
    if (!looper || looper->magic != DFU_LOOPER_MAGIC)
        return;
    pthread_mutex_lock(&looper->lock);
    if (looper->refs > looper->owner_alive)
        --looper->refs;
    destroy = looper->refs == 0;
    pthread_mutex_unlock(&looper->lock);
    if (destroy) {
        looper_destroy(looper);
    }
}

static int android_looper_poll_once(int timeout_millis, int *out_fd,
                                    int *out_events, void **out_data)
{
    DFU_TRACE_SCOPE(looper_timing, DFU_TRACE_LOOPER_POLL);
    dfu_looper *looper = thread_looper;
    struct pollfd descriptor;
    unsigned char buffer[64];
    if (out_fd)
        *out_fd = 0;
    if (out_events)
        *out_events = 0;
    if (out_data)
        *out_data = NULL;
    if (!looper || looper->magic != DFU_LOOPER_MAGIC)
        return -3; /* ALOOPER_POLL_TIMEOUT: no prepared looper. */
    descriptor.fd = looper->read_fd;
    descriptor.events = POLLIN;
    descriptor.revents = 0;
    int result = poll(&descriptor, 1, timeout_millis);
    if (result == 0)
        return -3;
    if (result < 0) {
        if (errno == EINTR)
            return -1;
        return -4;
    }
    if (descriptor.revents & POLLIN) {
        while (read(looper->read_fd, buffer, sizeof(buffer)) > 0)
            ;
        return -1; /* ALOOPER_POLL_WAKE. */
    }
    return -4;
}

void dfu_android_looper_wake(dfu_looper *looper)
{
    unsigned char byte = 1;
    ssize_t ignored;
    if (!looper || looper->magic != DFU_LOOPER_MAGIC)
        return;
    ignored = write(looper->write_fd, &byte, sizeof(byte));
    (void)ignored;
}

static void android_looper_wake(dfu_looper *looper)
{
    dfu_android_looper_wake(looper);
}

/* Strong media/sensor calls resolve to this intentionally non-successful
 * function.  It returns zero in both pointer and integer return registers and
 * does not fabricate an Android object. */
static void *android_unavailable(void)
{
    errno = ENOSYS;
    return NULL;
}

int dfu_android_unavailable_status(void)
{
    return -ENOSYS;
}

static const char *const media_key_channel_count = "channel-count";
static const char *const media_key_color_format = "color-format";
static const char *const media_key_duration = "durationUs";
static const char *const media_key_frame_rate = "frame-rate";
static const char *const media_key_height = "height";
static const char *const media_key_language = "language";
static const char *const media_key_mime = "mime";
static const char *const media_key_sample_rate = "sample-rate";
static const char *const media_key_stride = "stride";
static const char *const media_key_width = "width";

static void *media_key_address(const char *name)
{
    if (strcmp(name, "AMEDIAFORMAT_KEY_CHANNEL_COUNT") == 0)
        return (void *)&media_key_channel_count;
    if (strcmp(name, "AMEDIAFORMAT_KEY_COLOR_FORMAT") == 0)
        return (void *)&media_key_color_format;
    if (strcmp(name, "AMEDIAFORMAT_KEY_DURATION") == 0)
        return (void *)&media_key_duration;
    if (strcmp(name, "AMEDIAFORMAT_KEY_FRAME_RATE") == 0)
        return (void *)&media_key_frame_rate;
    if (strcmp(name, "AMEDIAFORMAT_KEY_HEIGHT") == 0)
        return (void *)&media_key_height;
    if (strcmp(name, "AMEDIAFORMAT_KEY_LANGUAGE") == 0)
        return (void *)&media_key_language;
    if (strcmp(name, "AMEDIAFORMAT_KEY_MIME") == 0)
        return (void *)&media_key_mime;
    if (strcmp(name, "AMEDIAFORMAT_KEY_SAMPLE_RATE") == 0)
        return (void *)&media_key_sample_rate;
    if (strcmp(name, "AMEDIAFORMAT_KEY_STRIDE") == 0)
        return (void *)&media_key_stride;
    if (strcmp(name, "AMEDIAFORMAT_KEY_WIDTH") == 0)
        return (void *)&media_key_width;
    return NULL;
}

int dfu_android_is_peripheral_symbol(const char *name)
{
    if (!name)
        return 0;
    return strncmp(name, "AMedia", 6) == 0 ||
           strncmp(name, "AMEDIAFORMAT_KEY_", 17) == 0 ||
           strncmp(name, "ASensor", 6) == 0;
}

void *dfu_android_lookup(const char *name)
{
    if (!name)
        return NULL;
    if (strcmp(name, "ANativeWindow_fromSurface") == 0)
        return (void *)android_window_from_surface;
    if (strcmp(name, "ANativeWindow_acquire") == 0)
        return (void *)android_window_acquire;
    if (strcmp(name, "ANativeWindow_release") == 0)
        return (void *)android_window_release;
    if (strcmp(name, "ANativeWindow_getWidth") == 0)
        return (void *)android_window_width;
    if (strcmp(name, "ANativeWindow_getHeight") == 0)
        return (void *)android_window_height;
    if (strcmp(name, "ANativeWindow_setBuffersGeometry") == 0)
        return (void *)android_window_geometry;

    if (strcmp(name, "ALooper_forThread") == 0)
        return (void *)dfu_android_looper_for_thread;
    if (strcmp(name, "ALooper_prepare") == 0)
        return (void *)dfu_android_looper_prepare;
    if (strcmp(name, "ALooper_acquire") == 0)
        return (void *)android_looper_acquire;
    if (strcmp(name, "ALooper_release") == 0)
        return (void *)android_looper_release;
    if (strcmp(name, "ALooper_pollOnce") == 0)
        return (void *)android_looper_poll_once;
    if (strcmp(name, "ALooper_wake") == 0)
        return (void *)android_looper_wake;

    void *key = media_key_address(name);
    if (key)
        return key;
    if (dfu_android_is_peripheral_symbol(name))
        return (void *)android_unavailable;
    return NULL;
}
