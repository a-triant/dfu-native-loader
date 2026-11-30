/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_memory.h"
#include "dfu_frame_timing.h"

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

static int parse_kib_value(const char *line, const char *key,
                           size_t *out_bytes)
{
    const char *cursor;
    char *end = NULL;
    unsigned long long value;
    if (strncmp(line, key, strlen(key)) != 0)
        return 0;
    cursor = line + strlen(key);
    while (*cursor == ' ' || *cursor == '\t' || *cursor == ':')
        ++cursor;
    value = strtoull(cursor, &end, 10);
    if (end == cursor || value > SIZE_MAX / 1024u)
        return -1;
    *out_bytes = (size_t)value * 1024u;
    return 1;
}

void dfu_memory_policy_init(dfu_memory_policy *policy)
{
    if (!policy)
        return;
    memset(policy, 0, sizeof(*policy));
    /* Zero thresholds intentionally disable an unmeasured policy.  Device
     * tuning belongs to a later phase after DFU RSS/zram observations. */
    policy->cooldown_frames = 120;
}

int dfu_memory_parse_meminfo(const char *text, dfu_memory_sample *sample)
{
    char *copy;
    char *line;
    char *save = NULL;
    int saw_available = 0;
    int saw_total = 0;
    int saw_swap = 0;
    if (!text || !sample)
        return -1;
    memset(sample, 0, sizeof(*sample));
    copy = strdup(text);
    if (!copy)
        return -1;
    for (line = strtok_r(copy, "\n", &save); line;
         line = strtok_r(NULL, "\n", &save)) {
        size_t value = 0;
        int result = parse_kib_value(line, "MemAvailable", &value);
        if (result > 0) {
            sample->available_bytes = value;
            saw_available = 1;
            continue;
        }
        result = parse_kib_value(line, "MemTotal", &value);
        if (result > 0) {
            sample->total_bytes = value;
            saw_total = 1;
            continue;
        }
        result = parse_kib_value(line, "SwapFree", &value);
        if (result > 0) {
            sample->swap_free_bytes = value;
            sample->swap_present = 1;
            saw_swap = 1;
        }
    }
    free(copy);
    (void)saw_total;
    return saw_available && saw_swap ? 0 : saw_available ? 1 : -1;
}

static void parse_process_status_line(const char *line,
                                      dfu_memory_sample *sample)
{
    size_t value = 0;
    if (parse_kib_value(line, "VmRSS", &value) > 0)
        sample->process_rss_bytes = value;
    else if (parse_kib_value(line, "VmPeak", &value) > 0)
        sample->process_peak_bytes = value;
}

static int dfu_memory_read_proc_uninstrumented(dfu_memory_sample *sample)
{
    FILE *stream;
    char *text = NULL;
    size_t length = 0;
    size_t capacity = 0;
    char buffer[512];
    int result;
    if (!sample)
        return -1;
    stream = fopen("/proc/meminfo", "re");
    if (!stream)
        return -1;
    while (fgets(buffer, sizeof(buffer), stream)) {
        size_t part = strlen(buffer);
        if (length + part + 1 < length || length + part + 1 > capacity) {
            size_t next = capacity ? capacity * 2 : 2048;
            while (next < length + part + 1)
                next *= 2;
            char *grown = realloc(text, next);
            if (!grown) {
                free(text);
                fclose(stream);
                return -1;
            }
            text = grown;
            capacity = next;
        }
        memcpy(text + length, buffer, part);
        length += part;
        text[length] = '\0';
    }
    fclose(stream);
    result = text ? dfu_memory_parse_meminfo(text, sample) : -1;
    free(text);
    {
        FILE *status = fopen("/proc/self/status", "re");
        char line[256];
        if (status) {
            while (fgets(line, sizeof(line), status))
                parse_process_status_line(line, sample);
            fclose(status);
        }
    }
    return result;
}

int dfu_memory_read_proc(dfu_memory_sample *sample)
{
    dfu_frame_timing_scope timing_scope;
    int result;

    dfu_frame_timing_begin(&timing_scope,
                           DFU_FRAME_TIMING_PROCFS_MEMORY);
    result = dfu_memory_read_proc_uninstrumented(sample);
    dfu_frame_timing_end(&timing_scope);
    return result;
}

int dfu_memory_pressure(const dfu_memory_policy *policy,
                        const dfu_memory_sample *sample)
{
    if (!policy || !sample)
        return 0;
    if (policy->available_floor_bytes &&
        sample->available_bytes < policy->available_floor_bytes)
        return 1;
    if (policy->swap_floor_bytes && sample->swap_present &&
        sample->swap_free_bytes < policy->swap_floor_bytes)
        return 1;
    return 0;
}

int dfu_memory_maybe_deliver(dfu_memory_policy *policy, unsigned frame,
                             const dfu_memory_sample *sample,
                             dfu_memory_low_callback callback, void *userdata)
{
    unsigned elapsed;
    if (!policy || !sample || !callback ||
        !dfu_memory_pressure(policy, sample))
        return 0;
    elapsed = frame - policy->last_delivery_frame;
    if (policy->last_delivery_frame &&
        elapsed < policy->cooldown_frames)
        return 0;
    policy->last_delivery_frame = frame;
    callback(userdata);
    if (policy->trim_after_callback)
        (void)dfu_memory_trim();
    return 1;
}

int dfu_memory_monitor(dfu_memory_policy *policy, unsigned frame,
                        dfu_memory_low_callback callback, void *userdata)
{
    dfu_memory_sample sample;
    if (!policy || !callback ||
        (!policy->available_floor_bytes && !policy->swap_floor_bytes))
        return 0;
    /* dfu_memory_read_proc() returns 1 when /proc/meminfo has no SwapFree
     * line, which is the normal case on a swap-less handheld. Treating that
     * as failure disabled the MemAvailable floor entirely on exactly the
     * device class the policy exists for. */
    if (dfu_memory_read_proc(&sample) < 0)
        return 0;
    return dfu_memory_maybe_deliver(policy, frame, &sample, callback, userdata);
}

int dfu_memory_trim(void)
{
#if defined(__GLIBC__)
    return malloc_trim(0) ? 1 : 0;
#else
    return 0;
#endif
}
