/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_MEMORY_H
#define DFU_MEMORY_H

#include <stddef.h>

typedef struct dfu_memory_sample {
    size_t total_bytes;
    size_t available_bytes;
    size_t swap_free_bytes;
    size_t process_rss_bytes;
    size_t process_peak_bytes;
    int swap_present;
} dfu_memory_sample;

typedef struct dfu_memory_policy {
    size_t available_floor_bytes;
    size_t swap_floor_bytes;
    unsigned cooldown_frames;
    unsigned last_delivery_frame;
    int trim_after_callback;
} dfu_memory_policy;

typedef void (*dfu_memory_low_callback)(void *userdata);

void dfu_memory_policy_init(dfu_memory_policy *policy);
int dfu_memory_parse_meminfo(const char *text, dfu_memory_sample *sample);
int dfu_memory_read_proc(dfu_memory_sample *sample);
int dfu_memory_pressure(const dfu_memory_policy *policy,
                        const dfu_memory_sample *sample);
int dfu_memory_maybe_deliver(dfu_memory_policy *policy, unsigned frame,
                             const dfu_memory_sample *sample,
                             dfu_memory_low_callback callback, void *userdata);

/* Render-thread protection only: no read when neither threshold can consume
 * it. Enabled policies read afresh on every call, preserving delivery/cooldown
 * semantics. Diagnostic boundary consumers use dfu_memory_read_proc directly;
 * no sample is cached or shared. Returns the existing delivery result. */
int dfu_memory_monitor(dfu_memory_policy *policy, unsigned frame,
                        dfu_memory_low_callback callback, void *userdata);

/* Trimming is deliberately a post-callback action on the same caller thread.
 * It is a no-op on hosts without malloc_trim. */
int dfu_memory_trim(void);

#endif /* DFU_MEMORY_H */
