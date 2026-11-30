/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_ALLOC_STATS_H
#define DFU_ALLOC_STATS_H

/* Dormant, opt-in glibc allocator statistics for the compatibility loader.
 * The guest's libc imports resolve to the host glibc allocator, so mallinfo
 * describes the guest heap as well as the loader's own allocations.
 *
 * Enable with DFU_MALLOC_STATS=1. Unset or any other value keeps the loader
 * silent and allocates nothing. */
int dfu_alloc_stats_enabled(void);
void dfu_alloc_stats_log(const char *tag);
void dfu_alloc_stats_log_throttled(const char *tag);

#endif
