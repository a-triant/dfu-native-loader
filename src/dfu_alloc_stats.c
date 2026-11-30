/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "dfu_alloc_stats.h"

#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DFU_ALLOC_STATS_PREFIX "[DFU_MALLOC_STATS]"
#define DFU_ALLOC_STATS_INTERVAL_NS UINT64_C(5000000000)

static int enabled = -1;

int dfu_alloc_stats_enabled(void)
{
    const char *value;

    if (enabled >= 0)
        return enabled;
    value = getenv("DFU_MALLOC_STATS");
    enabled = (value && strcmp(value, "1") == 0) ? 1 : 0;
    return enabled;
}

void dfu_alloc_stats_log(const char *tag)
{
    struct mallinfo info;

    if (!dfu_alloc_stats_enabled())
        return;
    info = mallinfo();
    /* glibc mallinfo fields are byte counts; the int width is sufficient for
     * this process class and keeps the ABI of older sysroots unchanged. */
    fprintf(stderr,
            DFU_ALLOC_STATS_PREFIX
            " tag=%s arena=%d hblkhd=%d uordblks=%d fordblks=%d ordblks=%d "
            "keepcost=%d\n",
            tag ? tag : "?", info.arena, info.hblkhd, info.uordblks,
            info.fordblks, info.ordblks, info.keepcost);
    fflush(stderr);
}

static uint64_t alloc_stats_now_ns(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

void dfu_alloc_stats_log_throttled(const char *tag)
{
    static uint64_t next_ns;

    if (!dfu_alloc_stats_enabled())
        return;
    {
        uint64_t now = alloc_stats_now_ns();
        if (now != 0 && next_ns != 0 && now < next_ns)
            return;
        if (now != 0)
            next_ns = now + DFU_ALLOC_STATS_INTERVAL_NS;
    }
    dfu_alloc_stats_log(tag);
}
