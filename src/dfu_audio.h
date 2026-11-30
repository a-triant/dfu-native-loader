/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Narrow Unity/FMOD Java AudioTrack replacement backed by SDL2 audio. */
#ifndef DFU_AUDIO_H
#define DFU_AUDIO_H

#include <stddef.h>
#include <stdint.h>

typedef struct dfu_audio_receipt {
    size_t struct_size;
    int requested;
    int thread_alive;
    int backend_initialized;
    int device_open;
    int diagnostics_armed;
    int rate;
    int channels;
    int format;
    int frame_bytes;
    int buffer_frames;
    int buffer_count;
    /* Host callback block the SDL provider actually obtained. SDL2 lets a
     * driver adjust the requested block, so this is authoritative for the
     * consumer side while buffer_frames stays the owner mixer block. */
    int callback_frames;
    uint64_t callbacks;
    uint64_t nonzero_callbacks;
    uint64_t frames_submitted;
    uint64_t frames_played;
    uint64_t underruns;
    uint64_t queue_depth_max;
    uint64_t host_errors;
    uint64_t start_count;
    uint64_t stop_count;
    uint64_t thread_start_count;
    uint64_t thread_stop_count;
} dfu_audio_receipt;

int dfu_audio_start(void *fmod_device);
void dfu_audio_stop(void);
void dfu_audio_shutdown(void);
int dfu_audio_is_requested(void);
void dfu_audio_get_receipt(dfu_audio_receipt *receipt);

#endif /* DFU_AUDIO_H */
