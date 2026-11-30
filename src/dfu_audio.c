/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_audio.h"

#include "dfu_jni.h"
#include "dfu_jni_refs.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define DFU_SDL_INIT_AUDIO UINT32_C(0x00000010)
#define DFU_SDL_AUDIO_S16LSB UINT16_C(0x8010)
#define DFU_AUDIO_MAX_BLOCK_BYTES (1024u * 1024u)
#define DFU_AUDIO_MAX_BUFFER_COUNT 16
/* One bounded diagnostic message group. The writer never blocks and never
 * allocates, so an unread stderr cannot stall the producer or the callback. */
#define DFU_AUDIO_DIAG_MESSAGE_MAX 512
#define DFU_AUDIO_DIAG_PATH_MAX 256
/* Audited owner format contract. The earlier revision proved the owner's Java AudioTrack
 * fallback is constructed as streaming PCM16 output and that its exact smali
 * calls fmodGetInfo selectors 0-4 only, so bytes per sample is not a queryable
 * owner value. It is therefore one audited constant instead of a literal at
 * each site, and every consumer fails closed rather than assuming: the SDL
 * request must be S16LSB (checked at open) and the resulting block must stay
 * inside the guarded size. */
#define DFU_AUDIO_OWNER_BYTES_PER_SAMPLE 2
/* Producer refill mark in owner blocks. A ring that drained (underrun) is
 * topped back up to this mark instead of being refilled as one full burst. */
#define DFU_AUDIO_LOW_WATER_BLOCKS 2u

typedef uint32_t dfu_sdl_audio_device_id;
typedef void (*dfu_sdl_audio_callback)(void *, uint8_t *, int);

typedef struct dfu_sdl_audio_spec {
    int freq;
    uint16_t format;
    uint8_t channels;
    uint8_t silence;
    uint16_t samples;
    uint16_t padding;
    uint32_t size;
    dfu_sdl_audio_callback callback;
    void *userdata;
} dfu_sdl_audio_spec;

typedef uint32_t (*sdl_was_init_fn)(uint32_t);
typedef int (*sdl_init_subsystem_fn)(uint32_t);
typedef void (*sdl_quit_subsystem_fn)(uint32_t);
typedef dfu_sdl_audio_device_id (*sdl_open_audio_device_fn)(
    const char *, int, const dfu_sdl_audio_spec *, dfu_sdl_audio_spec *, int);
typedef void (*sdl_close_audio_device_fn)(dfu_sdl_audio_device_id);
typedef void (*sdl_pause_audio_device_fn)(dfu_sdl_audio_device_id, int);
typedef const char *(*sdl_get_current_audio_driver_fn)(void);
typedef const char *(*sdl_get_error_fn)(void);
typedef void (*sdl_tls_cleanup_fn)(void);

typedef int (*fmod_get_info_fn)(void *, void *, int);
typedef int (*fmod_process_fn)(void *, void *, void *);

typedef struct dfu_audio_sdl {
    void *library;
    sdl_was_init_fn was_init;
    sdl_init_subsystem_fn init_subsystem;
    sdl_quit_subsystem_fn quit_subsystem;
    sdl_open_audio_device_fn open_audio_device;
    sdl_close_audio_device_fn close_audio_device;
    sdl_pause_audio_device_fn pause_audio_device;
    sdl_get_current_audio_driver_fn get_current_audio_driver;
    sdl_get_error_fn get_error;
    sdl_tls_cleanup_fn tls_cleanup;
} dfu_audio_sdl;

typedef struct dfu_audio_state {
    pthread_mutex_t lock;
    pthread_cond_t condition;
    pthread_t thread;
    int thread_joinable;
    int run;
    void *fmod_device;
    uint8_t *pcm;
    size_t pcm_size;
    void *bytebuffer;
    uint8_t *ring;
    size_t ring_size;
    size_t ring_read;
    size_t ring_write;
    size_t ring_used;
    size_t ring_low_water;
    int playback_started;
    dfu_audio_sdl sdl;
    dfu_sdl_audio_device_id output;
    int owns_sdl_audio;
    int diag_armed;
    int diag_env_immediate;
    char diag_arm_path[DFU_AUDIO_DIAG_PATH_MAX];
    unsigned diag_arm_checks;
    uint64_t diag_callbacks_base;
    uint64_t diag_nonzero_callbacks_base;
    uint64_t diag_frames_submitted_base;
    uint64_t diag_frames_played_base;
    uint64_t diag_underruns_base;
    uint64_t diag_host_errors_base;
    uint64_t diag_queue_depth_max;
    dfu_audio_receipt receipt;
} dfu_audio_state;

/* Lifecycle ownership never blocks the real-time callback/ring mutex while
 * joining. The producer does not acquire this lock. */
static pthread_mutex_t audio_lifecycle_lock = PTHREAD_MUTEX_INITIALIZER;

static dfu_audio_state audio = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .condition = PTHREAD_COND_INITIALIZER,
    .receipt = { .struct_size = sizeof(dfu_audio_receipt) },
};

/* Diagnostics stay dormant by default and bounded when armed: both selectors are
 * read once per producer lifecycle instead of per mixed block, and every later
 * read of the diagnostic state happens under the ring lock. */
static void audio_diag_cache_environment(void)
{
    const char *flag = getenv("DFU_AUDIO_DIAG");
    const char *path = getenv("DFU_AUDIO_DIAG_ARM_FILE");
    size_t length = 0;

    audio.diag_env_immediate = flag && strcmp(flag, "1") == 0;
    memset(audio.diag_arm_path, 0, sizeof(audio.diag_arm_path));
    if (path && path[0] == '/' &&
        (length = strlen(path)) < sizeof(audio.diag_arm_path))
        memcpy(audio.diag_arm_path, path, length);
}

/* One non-blocking duplicate of stderr for process lifetime. A blocking
 * fprintf on the mix path can stop audio permanently when stderr is an unread
 * pipe, so every diagnostic goes through a bounded write that drops the
 * remainder on EAGAIN. */
static pthread_once_t audio_diag_sink_once = PTHREAD_ONCE_INIT;
static int audio_diag_sink_fd = -1;

static void audio_diag_sink_open(void)
{
    int flags;
    int fd = dup(STDERR_FILENO);
    if (fd < 0)
        return;
    flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0) {
        close(fd);
        return;
    }
    audio_diag_sink_fd = fd;
}

static int audio_diag_sink(void)
{
    pthread_once(&audio_diag_sink_once, audio_diag_sink_open);
    return audio_diag_sink_fd;
}

__attribute__((format(printf, 1, 2)))
static void audio_diag_printf(const char *format, ...)
{
    char message[DFU_AUDIO_DIAG_MESSAGE_MAX];
    size_t count;
    size_t offset = 0;
    va_list arguments;
    int fd = audio_diag_sink();
    int length;

    if (fd < 0)
        return;
    va_start(arguments, format);
    length = vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);
    if (length <= 0)
        return;
    count = (size_t)length < sizeof(message) ? (size_t)length
                                             : sizeof(message) - 1;
    while (offset < count) {
        ssize_t written = write(fd, message + offset, count - offset);
        if (written > 0) {
            offset += (size_t)written;
            continue;
        }
        if (written < 0 && errno == EINTR)
            continue;
        break; /* EAGAIN on a full sink: drop the remainder, stay real time. */
    }
}

static int audio_diag_enabled(void)
{
    int enabled;
    pthread_mutex_lock(&audio.lock);
    enabled = audio.diag_env_immediate || audio.diag_armed;
    pthread_mutex_unlock(&audio.lock);
    return enabled;
}

static int audio_diag_arm_file_exists(void)
{
    char path[DFU_AUDIO_DIAG_PATH_MAX];
    struct stat status;

    pthread_mutex_lock(&audio.lock);
    memcpy(path, audio.diag_arm_path, sizeof(path));
    pthread_mutex_unlock(&audio.lock);
    if (path[0] != '/' || lstat(path, &status) != 0)
        return 0;
    return S_ISREG(status.st_mode);
}

static void audio_diag_maybe_arm(void)
{
    dfu_audio_receipt snapshot = { .struct_size = sizeof(snapshot) };
    const char *driver;
    unsigned checks;
    int immediate;
    int armed_here = 0;

    pthread_mutex_lock(&audio.lock);
    if (audio.diag_armed) {
        pthread_mutex_unlock(&audio.lock);
        return;
    }
    checks = ++audio.diag_arm_checks;
    immediate = audio.diag_env_immediate;
    pthread_mutex_unlock(&audio.lock);
    if (!immediate && ((checks & 63u) != 0 || !audio_diag_arm_file_exists()))
        return;
    pthread_mutex_lock(&audio.lock);
    if (!audio.diag_armed) {
        audio.diag_armed = 1;
        audio.receipt.diagnostics_armed = 1;
        audio.diag_callbacks_base = audio.receipt.callbacks;
        audio.diag_nonzero_callbacks_base = audio.receipt.nonzero_callbacks;
        audio.diag_frames_submitted_base = audio.receipt.frames_submitted;
        audio.diag_frames_played_base = audio.receipt.frames_played;
        audio.diag_underruns_base = audio.receipt.underruns;
        audio.diag_host_errors_base = audio.receipt.host_errors;
        audio.diag_queue_depth_max = 0;
        snapshot = audio.receipt;
        snapshot.struct_size = sizeof(snapshot);
        armed_here = 1;
    }
    pthread_mutex_unlock(&audio.lock);
    if (!armed_here)
        return;
    driver = audio.sdl.get_current_audio_driver
        ? audio.sdl.get_current_audio_driver() : NULL;
    audio_diag_printf(
            "AUDIO_DIAG=armed\n"
            "AUDIO_BACKEND=SDL2\n"
            "AUDIO_API=FMODAudioDevice/AudioTrack\n"
            "AUDIO_INIT=opened\n"
            "AUDIO_RATE=%d\n"
            "AUDIO_CHANNELS=%d\n"
            "AUDIO_FORMAT=PCM_S16LE\n"
            "AUDIO_FRAME_BYTES=%d\n"
            "AUDIO_BUFFER_FRAMES=%d\n"
            "AUDIO_BUFFER_COUNT=%d\n"
            "AUDIO_CALLBACK_FRAMES=%d\n"
            "AUDIO_THREAD_START=%" PRIu64 "\n"
            "AUDIO_SDL_DRIVER=%s\n",
            snapshot.rate, snapshot.channels, snapshot.frame_bytes,
            snapshot.buffer_frames, snapshot.buffer_count,
            snapshot.callback_frames,
            snapshot.thread_start_count, driver ? driver : "unknown");
}

static const char *audio_sdl_error(void)
{
    const char *error = audio.sdl.get_error ? audio.sdl.get_error() : NULL;
    return error && error[0] ? error : "unavailable";
}

static int audio_load_sdl(void)
{
    static const char *const names[] = {
        "libSDL2-2.0.so.0", "libSDL2.so", NULL,
    };
    if (audio.sdl.library)
        return 0;
    dfu_audio_sdl candidate = { 0 };
    for (size_t index = 0; names[index]; ++index) {
        candidate.library = dlopen(names[index], RTLD_NOW | RTLD_LOCAL);
        if (candidate.library) break;
    }
    if (!candidate.library) return -1;
#define DFU_AUDIO_SDL_SYMBOL(field, symbol) \
    do { \
        *(void **)(&candidate.field) = dlsym(candidate.library, symbol); \
        if (!candidate.field) goto unavailable; \
    } while (0)
    DFU_AUDIO_SDL_SYMBOL(was_init, "SDL_WasInit");
    DFU_AUDIO_SDL_SYMBOL(init_subsystem, "SDL_InitSubSystem");
    DFU_AUDIO_SDL_SYMBOL(quit_subsystem, "SDL_QuitSubSystem");
    DFU_AUDIO_SDL_SYMBOL(open_audio_device, "SDL_OpenAudioDevice");
    DFU_AUDIO_SDL_SYMBOL(close_audio_device, "SDL_CloseAudioDevice");
    DFU_AUDIO_SDL_SYMBOL(pause_audio_device, "SDL_PauseAudioDevice");
    DFU_AUDIO_SDL_SYMBOL(get_current_audio_driver, "SDL_GetCurrentAudioDriver");
    DFU_AUDIO_SDL_SYMBOL(get_error, "SDL_GetError");
#undef DFU_AUDIO_SDL_SYMBOL
    /* SDL_TLSCleanup arrived in SDL 2.28. It only releases SDL's thread-local
     * storage at shutdown, and the caller already tolerates a NULL pointer, so
     * an older SDL2 keeps audio working instead of losing the whole backend. */
    *(void **)(&candidate.tls_cleanup) = dlsym(candidate.library, "SDL_TLSCleanup");
    /* One producer owns construction; lifecycle serialization joins it before
     * another may start. Retain the complete provider for process lifetime. */
    audio.sdl = candidate;
    return 0;
unavailable:
    dlclose(candidate.library);
    return -1;
}

static int audio_nonzero(const uint8_t *bytes, size_t count)
{
    for (size_t index = 0; index < count; ++index) {
        if (bytes[index] != 0)
            return 1;
    }
    return 0;
}

static void audio_ring_write(const uint8_t *source, size_t count)
{
    if (!audio.ring || audio.ring_size == 0 || count == 0 ||
        audio.ring_used > audio.ring_size)
        return;
    if (count > audio.ring_size - audio.ring_used) {
        /* The producer admits only whole blocks and the ring is sized for
         * buffer_count of them, so this is unreachable by construction.  If it
         * ever happens, dropping the block is recoverable; wrapping would
         * corrupt every later block while the counters stayed healthy. */
        audio.receipt.host_errors++;
        return;
    }
    size_t first = audio.ring_size - audio.ring_write;
    if (first > count)
        first = count;
    memcpy(audio.ring + audio.ring_write, source, first);
    memcpy(audio.ring, source + first, count - first);
    audio.ring_write = (audio.ring_write + count) % audio.ring_size;
    audio.ring_used += count;
}

static size_t audio_ring_read(uint8_t *destination, size_t count)
{
    size_t available = audio.ring_used < count ? audio.ring_used : count;
    size_t first = audio.ring_size - audio.ring_read;
    if (first > available)
        first = available;
    memcpy(destination, audio.ring + audio.ring_read, first);
    memcpy(destination + first, audio.ring, available - first);
    audio.ring_read = (audio.ring_read + available) % audio.ring_size;
    audio.ring_used -= available;
    return available;
}

static void audio_callback(void *userdata, uint8_t *stream, int length)
{
    size_t consumed;
    int wake;
    (void)userdata;
    if (!stream || length <= 0)
        return;
    pthread_mutex_lock(&audio.lock);
    if (!audio.ring || audio.ring_size == 0) {
        /* The device must not be running before the ring exists, but a driver
         * that ignores SDL's open-paused state would divide by zero below. */
        pthread_mutex_unlock(&audio.lock);
        memset(stream, 0, (size_t)length);
        return;
    }
    consumed = audio_ring_read(stream, (size_t)length);
    if (consumed < (size_t)length)
        memset(stream + consumed, 0, (size_t)length - consumed);
    if (audio.receipt.frame_bytes > 0)
        audio.receipt.frames_played +=
            consumed / (size_t)audio.receipt.frame_bytes;
    if (audio.playback_started && consumed < (size_t)length)
        audio.receipt.underruns++;
    /* Wake the producer only when its wait predicate can now succeed: a whole
     * owner block fits again. A callback that cannot make that true has nothing
     * to publish, and an unconditional broadcast here wakes it for nothing. */
    wake = consumed > 0 && audio.pcm_size > 0 &&
           audio.ring_size - audio.ring_used >= audio.pcm_size;
    if (wake)
        pthread_cond_broadcast(&audio.condition);
    pthread_mutex_unlock(&audio.lock);
}

static int fmod_get_info_scoped(fmod_get_info_fn function, void *env,
                                void *device, int selector)
{
    int scope = dfu_jni_ref_scope_begin();
    int result;
    if (scope < 0)
        return -1;
    result = function(env, device, selector);
    dfu_jni_ref_scope_end(scope);
    return result;
}

static int fmod_process_scoped(fmod_process_fn function, void *env,
                               void *device, void *bytebuffer)
{
    int scope = dfu_jni_ref_scope_begin();
    int result;
    if (scope < 0)
        return -1;
    result = function(env, device, bytebuffer);
    dfu_jni_ref_scope_end(scope);
    return result;
}

static int audio_mix_one(fmod_process_fn process, void *env)
{
    int result = fmod_process_scoped(process, env, audio.fmod_device,
                                     audio.bytebuffer);
    if (result != 0) {
        pthread_mutex_lock(&audio.lock);
        audio.receipt.host_errors++;
        pthread_mutex_unlock(&audio.lock);
        return -1;
    }
    int nonzero = audio_nonzero(audio.pcm, audio.pcm_size);
    pthread_mutex_lock(&audio.lock);
    audio.receipt.callbacks++;
    if (nonzero)
        audio.receipt.nonzero_callbacks++;
    audio_ring_write(audio.pcm, audio.pcm_size);
    if (audio.receipt.frame_bytes > 0) {
        audio.receipt.frames_submitted +=
            audio.pcm_size / (size_t)audio.receipt.frame_bytes;
        uint64_t depth = audio.ring_used /
                         (size_t)audio.receipt.frame_bytes;
        if (depth > audio.receipt.queue_depth_max)
            audio.receipt.queue_depth_max = depth;
        if (audio.diag_armed && depth > audio.diag_queue_depth_max)
            audio.diag_queue_depth_max = depth;
    }
    pthread_mutex_unlock(&audio.lock);
    audio_diag_maybe_arm();
    return 0;
}

static void audio_cleanup_thread(void)
{
    /* Publish the closed state before anything is unpaused, closed or freed: a
     * receipt reader must never observe device_open while the ring it would
     * describe is already released. */
    pthread_mutex_lock(&audio.lock);
    audio.run = 0;
    audio.receipt.requested = 0;
    audio.playback_started = 0;
    audio.receipt.device_open = 0;
    pthread_mutex_unlock(&audio.lock);
    if (audio.output) {
        audio.sdl.pause_audio_device(audio.output, 1);
        audio.sdl.close_audio_device(audio.output);
        audio.output = 0;
    }
    if (audio.owns_sdl_audio && audio.sdl.quit_subsystem)
        audio.sdl.quit_subsystem(DFU_SDL_INIT_AUDIO);
    audio.owns_sdl_audio = 0;
    if (audio.bytebuffer)
        dfu_jni_ref_delete_local(audio.bytebuffer);
    audio.bytebuffer = NULL;
    free(audio.pcm);
    audio.pcm = NULL;
    audio.pcm_size = 0;
    free(audio.ring);
    audio.ring = NULL;
    audio.ring_size = 0;
    audio.ring_read = 0;
    audio.ring_write = 0;
    audio.ring_used = 0;
    audio.ring_low_water = 0;
    pthread_mutex_lock(&audio.lock);
    audio.receipt.thread_alive = 0;
    audio.receipt.thread_stop_count++;
    pthread_cond_broadcast(&audio.condition);
    pthread_mutex_unlock(&audio.lock);
}

static void audio_emit_summary(void)
{
    dfu_audio_receipt receipt = { .struct_size = sizeof(receipt) };
    uint64_t queue_depth_max;
    int enabled;

    pthread_mutex_lock(&audio.lock);
    enabled = audio.diag_env_immediate || audio.diag_armed;
    receipt = audio.receipt;
    receipt.struct_size = sizeof(receipt);
    receipt.callbacks -= audio.diag_callbacks_base;
    receipt.nonzero_callbacks -= audio.diag_nonzero_callbacks_base;
    receipt.frames_submitted -= audio.diag_frames_submitted_base;
    receipt.frames_played -= audio.diag_frames_played_base;
    receipt.underruns -= audio.diag_underruns_base;
    receipt.host_errors -= audio.diag_host_errors_base;
    queue_depth_max = audio.diag_queue_depth_max;
    pthread_mutex_unlock(&audio.lock);
    if (!enabled)
        return;
    audio_diag_printf(
            "AUDIO_CALLBACKS=%" PRIu64 "\n"
            "AUDIO_NONZERO_CALLBACKS=%" PRIu64 "\n"
            "AUDIO_FRAMES_SUBMITTED=%" PRIu64 "\n"
            "AUDIO_FRAMES_PLAYED=%" PRIu64 "\n"
            "AUDIO_UNDERRUNS=%" PRIu64 "\n"
            "AUDIO_QUEUE_DEPTH_MAX=%" PRIu64 "\n"
            "AUDIO_HOST_ERRORS=%" PRIu64 "\n"
            "AUDIO_START_COUNT=%" PRIu64 "\n"
            "AUDIO_STOP_COUNT=%" PRIu64 "\n"
            "AUDIO_THREAD_STOP=%" PRIu64 "\n",
            receipt.callbacks, receipt.nonzero_callbacks,
            receipt.frames_submitted, receipt.frames_played,
            receipt.underruns, queue_depth_max, receipt.host_errors,
            receipt.start_count, receipt.stop_count,
            receipt.thread_stop_count);
}

static void *audio_thread_main(void *unused)
{
    fmod_get_info_fn get_info;
    fmod_process_fn process;
    dfu_sdl_audio_spec want;
    dfu_sdl_audio_spec have;
    void *env = dfu_jni_env();
    int rate;
    int block_frames;
    int buffer_count;
    int channels;
    int frame_bytes;
    int callback_frames;
    int64_t block_bytes;
    int64_t callback_bytes;
    int supported;
    (void)unused;

    pthread_mutex_lock(&audio.lock);
    audio.receipt.thread_alive = 1;
    audio.receipt.thread_start_count++;
    pthread_mutex_unlock(&audio.lock);

    get_info = (fmod_get_info_fn)dfu_jni_find_native_for_class(
        "org/fmod/FMODAudioDevice", "fmodGetInfo", "(I)I");
    process = (fmod_process_fn)dfu_jni_find_native_for_class(
        "org/fmod/FMODAudioDevice", "fmodProcess",
        "(Ljava/nio/ByteBuffer;)I");
    if (!get_info || !process) {
        pthread_mutex_lock(&audio.lock);
        audio.receipt.host_errors++;
        pthread_mutex_unlock(&audio.lock);
        if (audio_diag_enabled())
            audio_diag_printf("AUDIO_INIT=missing-fmod-native-registration\n");
        goto out;
    }
    if (fmod_get_info_scoped(get_info, env, audio.fmod_device, 3) != 1) {
        pthread_mutex_lock(&audio.lock);
        audio.receipt.host_errors++;
        pthread_mutex_unlock(&audio.lock);
        if (audio_diag_enabled())
            audio_diag_printf("AUDIO_INIT=fmod-output-not-ready\n");
        goto out;
    }
    rate = fmod_get_info_scoped(get_info, env, audio.fmod_device, 0);
    block_frames = fmod_get_info_scoped(get_info, env, audio.fmod_device, 1);
    buffer_count = fmod_get_info_scoped(get_info, env, audio.fmod_device, 2);
    channels = fmod_get_info_scoped(get_info, env, audio.fmod_device, 4);
    /* Every queryable owner value is range-checked before any size is derived,
     * so an out-of-range channel or block count cannot overflow the block size
     * that guards the allocation below. */
    supported = rate >= 8000 && rate <= 192000 &&
                block_frames >= 16 && block_frames <= 16384 &&
                channels >= 1 && channels <= 2 &&
                buffer_count >= 1 &&
                buffer_count <= DFU_AUDIO_MAX_BUFFER_COUNT;
    frame_bytes = 0;
    block_bytes = 0;
    if (supported) {
        frame_bytes = channels * DFU_AUDIO_OWNER_BYTES_PER_SAMPLE;
        block_bytes = (int64_t)block_frames * frame_bytes;
        supported = block_bytes >= 64 &&
                    block_bytes <= DFU_AUDIO_MAX_BLOCK_BYTES;
    }
    if (!supported) {
        pthread_mutex_lock(&audio.lock);
        audio.receipt.host_errors++;
        pthread_mutex_unlock(&audio.lock);
        if (audio_diag_enabled())
            audio_diag_printf(
                    "AUDIO_INIT=unsupported-owner-format rate=%d channels=%d block=%d buffers=%d frame_bytes=%d\n",
                    rate, channels, block_frames, buffer_count, frame_bytes);
        goto out;
    }

    audio.pcm_size = (size_t)block_bytes;
    audio.pcm = calloc(1, audio.pcm_size);
    audio.ring_size = audio.pcm_size * (size_t)buffer_count;
    /* The producer tops a drained ring back up to this mark instead of
     * refilling it in one burst; never above the ring itself. */
    audio.ring_low_water = audio.pcm_size * DFU_AUDIO_LOW_WATER_BLOCKS;
    if (audio.ring_low_water < audio.pcm_size ||
        audio.ring_low_water > audio.ring_size)
        audio.ring_low_water = audio.ring_size;
    audio.ring = calloc(1, audio.ring_size);
    if (!audio.pcm || !audio.ring) {
        pthread_mutex_lock(&audio.lock);
        audio.receipt.host_errors++;
        pthread_mutex_unlock(&audio.lock);
        goto out;
    }
    audio.bytebuffer = dfu_jni_new_direct_buffer(audio.pcm, audio.pcm_size);
    if (!audio.bytebuffer || audio_load_sdl() != 0) {
        pthread_mutex_lock(&audio.lock);
        audio.receipt.host_errors++;
        pthread_mutex_unlock(&audio.lock);
        if (audio_diag_enabled())
            audio_diag_printf("AUDIO_INIT=sdl-provider-unavailable\n");
        goto out;
    }
    if (audio.sdl.init_subsystem(DFU_SDL_INIT_AUDIO) != 0) {
        pthread_mutex_lock(&audio.lock);
        audio.receipt.host_errors++;
        pthread_mutex_unlock(&audio.lock);
        if (audio_diag_enabled())
            audio_diag_printf("AUDIO_INIT=sdl-init-failed error=%s\n",
                              audio_sdl_error());
        goto out;
    }

    /* Every successful InitSubSystem acquired one reference, even if another
     * owner already initialized audio. Balance only our reference. */
    audio.owns_sdl_audio = 1;

    memset(&want, 0, sizeof(want));
    memset(&have, 0, sizeof(have));
    want.freq = rate;
    want.format = DFU_SDL_AUDIO_S16LSB;
    want.channels = (uint8_t)channels;
    want.samples = (uint16_t)block_frames;
    want.callback = audio_callback;
    audio.output = audio.sdl.open_audio_device(NULL, 0, &want, &have, 0);
    /* SDL2 lets a driver adjust the callback block even with allowed_changes=0,
     * and the obtained value is authoritative for the consumer side. It is
     * accepted only when one callback still fits the ring the owner block sizes;
     * a mismatch in format, rate or channels stays a fail-closed open failure. */
    callback_frames = (int)have.samples;
    callback_bytes = (int64_t)callback_frames * frame_bytes;
    /* The producer tops the ring up to ring_low_water. If the driver hands
     * back a callback block larger than that mark, every callback runs short
     * and reports an underrun for the whole session; keep at least one
     * callback queued. */
    if (callback_bytes > (int64_t)audio.ring_low_water &&
        callback_bytes <= (int64_t)audio.ring_size)
        audio.ring_low_water = (size_t)callback_bytes;
    if (!audio.output || have.freq != rate || have.channels != channels ||
        have.format != DFU_SDL_AUDIO_S16LSB || callback_frames <= 0 ||
        callback_bytes > (int64_t)audio.ring_size) {
        pthread_mutex_lock(&audio.lock);
        audio.receipt.host_errors++;
        pthread_mutex_unlock(&audio.lock);
        if (audio_diag_enabled())
            audio_diag_printf(
                    "AUDIO_INIT=sdl-open-failed error=%s requested=%d/%d/S16/%d actual=%d/%u/%#x/%d\n",
                    audio_sdl_error(), rate, channels, block_frames,
                    have.freq, have.channels, have.format, callback_frames);
        goto out;
    }

    pthread_mutex_lock(&audio.lock);
    audio.receipt.backend_initialized = 1;
    audio.receipt.device_open = 1;
    audio.receipt.rate = rate;
    audio.receipt.channels = channels;
    audio.receipt.format = DFU_SDL_AUDIO_S16LSB;
    audio.receipt.frame_bytes = frame_bytes;
    audio.receipt.buffer_frames = block_frames;
    audio.receipt.buffer_count = buffer_count;
    audio.receipt.callback_frames = callback_frames;
    pthread_mutex_unlock(&audio.lock);
    audio_diag_maybe_arm();

    for (int index = 0; index < buffer_count; ++index) {
        pthread_mutex_lock(&audio.lock);
        int running = audio.run;
        pthread_mutex_unlock(&audio.lock);
        if (!running || audio_mix_one(process, env) != 0)
            goto out;
    }
    pthread_mutex_lock(&audio.lock);
    audio.playback_started = 1;
    pthread_mutex_unlock(&audio.lock);
    audio.sdl.pause_audio_device(audio.output, 0);

    int mix_failures = 0;
    for (;;) {
        pthread_mutex_lock(&audio.lock);
        while (audio.run &&
               (audio.ring_size - audio.ring_used < audio.pcm_size ||
                audio.ring_used >= audio.ring_low_water))
            pthread_cond_wait(&audio.condition, &audio.lock);
        int running = audio.run;
        pthread_mutex_unlock(&audio.lock);
        if (!running)
            break;
        if (audio_mix_one(process, env) != 0) {
            /* A single failed mix used to stop the producer and close the
             * device for the rest of the session. Tolerate a short run of
             * failures, then stop; a persistent failure still fails closed. */
            struct timespec backoff = {0, 10000000L};
            if (++mix_failures >= 3)
                break;
            nanosleep(&backoff, NULL);
            continue;
        }
        mix_failures = 0;
    }

out:
    audio_cleanup_thread();
    audio_emit_summary();
    /* SDL-created workers clean their own TLS. This raw producer pthread must
     * do so itself, after device/callback shutdown and its final SDL call.
     * The exact provider remains loaded through this current-thread cleanup. */
    if (audio.sdl.tls_cleanup)
        audio.sdl.tls_cleanup();
    return NULL;
}

/* Caller holds audio_lifecycle_lock, never audio.lock across join. A failed
 * join must not discard ownership of a possibly still-live producer. */
static int audio_join_worker(void)
{
    pthread_mutex_lock(&audio.lock);
    int joinable = audio.thread_joinable;
    pthread_t thread = audio.thread;
    pthread_mutex_unlock(&audio.lock);
    int result = joinable ? pthread_join(thread, NULL) : 0;
    pthread_mutex_lock(&audio.lock);
    if (!result) {
        audio.thread_joinable = 0;
        audio.fmod_device = NULL;
    } else {
        audio.receipt.host_errors++;
    }
    pthread_mutex_unlock(&audio.lock);
    return result;
}

int dfu_audio_start(void *fmod_device)
{
    int report_create_failure;
    /* A mixer reentry cannot wait for a lifecycle owner that may be joining
     * this producer. It may observe an already-running request, not restart, so
     * a different device still needs an external stop/start to take over. */
    pthread_mutex_lock(&audio.lock);
    if (audio.thread_joinable && pthread_equal(audio.thread, pthread_self())) {
        audio.receipt.start_count++;
        int running = audio.run;
        pthread_mutex_unlock(&audio.lock);
        return running;
    }
    pthread_mutex_unlock(&audio.lock);
    pthread_mutex_lock(&audio_lifecycle_lock);
    pthread_mutex_lock(&audio.lock);
    audio.receipt.start_count++;
    int running = audio.thread_joinable && audio.run;
    int same_device = running && audio.fmod_device == fmod_device;
    pthread_mutex_unlock(&audio.lock);
    if (same_device) {
        pthread_mutex_unlock(&audio_lifecycle_lock);
        return 1;
    }
    if (running) {
        /* A new FMOD device supersedes the running producer. Retire the old
         * producer and its device-bound host stream before the replacement
         * binds the new handle, otherwise the guest sees isRunning() while
         * nothing it mixes can be heard. */
        pthread_mutex_lock(&audio.lock);
        audio.run = 0;
        audio.receipt.requested = 0;
        pthread_cond_broadcast(&audio.condition);
        pthread_mutex_unlock(&audio.lock);
    }
    if (audio_join_worker() != 0) {
        pthread_mutex_unlock(&audio_lifecycle_lock);
        return 0;
    }
    pthread_mutex_lock(&audio.lock);
    audio_diag_cache_environment();
    audio.diag_armed = 0;
    audio.diag_arm_checks = 0;
    audio.diag_queue_depth_max = 0;
    audio.receipt.diagnostics_armed = 0;
    audio.run = 1;
    audio.receipt.requested = 1;
    audio.fmod_device = fmod_device;
    int result = pthread_create(&audio.thread, NULL, audio_thread_main, NULL);
    report_create_failure =
        result != 0 && (audio.diag_env_immediate || audio.diag_armed);
    if (result != 0) {
        audio.run = 0;
        audio.receipt.requested = 0;
        audio.fmod_device = NULL;
        audio.receipt.host_errors++;
    } else {
        audio.thread_joinable = 1;
    }
    pthread_mutex_unlock(&audio.lock);
    pthread_mutex_unlock(&audio_lifecycle_lock);
    if (report_create_failure)
        audio_diag_printf("AUDIO_INIT=thread-create-failed error=%s\n",
                          strerror(result));
    return result == 0;
}

void dfu_audio_stop(void)
{
    dfu_sdl_audio_device_id output;
    sdl_pause_audio_device_fn pause_device;

    pthread_mutex_lock(&audio.lock);
    if (audio.thread_joinable && pthread_equal(audio.thread, pthread_self())) {
        /* Deferred self-stop: the eventual external stop/start owns the join.
         * Stop host consumption now, outside the lock, so the device does not
         * keep pulling from a ring this producer is about to abandon. */
        audio.receipt.stop_count++;
        audio.receipt.requested = 0;
        audio.run = 0;
        output = audio.output;
        pause_device = audio.sdl.pause_audio_device;
        pthread_cond_broadcast(&audio.condition);
        pthread_mutex_unlock(&audio.lock);
        if (output && pause_device)
            pause_device(output, 1);
        return;
    }
    pthread_mutex_unlock(&audio.lock);
    pthread_mutex_lock(&audio_lifecycle_lock);
    pthread_mutex_lock(&audio.lock);
    audio.receipt.stop_count++;
    audio.receipt.requested = 0;
    audio.run = 0;
    pthread_cond_broadcast(&audio.condition);
    pthread_mutex_unlock(&audio.lock);
    (void)audio_join_worker();
    pthread_mutex_unlock(&audio_lifecycle_lock);
}

void dfu_audio_shutdown(void)
{
    dfu_audio_stop();
}

int dfu_audio_is_requested(void)
{
    int requested;
    pthread_mutex_lock(&audio.lock);
    requested = audio.receipt.requested;
    pthread_mutex_unlock(&audio.lock);
    return requested;
}

void dfu_audio_get_receipt(dfu_audio_receipt *receipt)
{
    if (!receipt || receipt->struct_size < sizeof(*receipt))
        return;
    pthread_mutex_lock(&audio.lock);
    size_t struct_size = receipt->struct_size;
    *receipt = audio.receipt;
    receipt->struct_size = struct_size;
    pthread_mutex_unlock(&audio.lock);
}
