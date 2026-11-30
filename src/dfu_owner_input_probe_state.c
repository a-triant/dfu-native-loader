/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_owner_input_probe_state.h"

#include <string.h>

static void initialize_thread(dfu_owner_probe_thread_state *thread,
                              int64_t tid)
{
    memset(thread, 0, sizeof(*thread));
    thread->tid = tid;
    thread->stepping_site = -1;
    thread->expected_axis = -1;
    thread->expected_slot = -1;
}

void dfu_owner_probe_thread_table_init(dfu_owner_probe_thread_table *table)
{
    if (table)
        memset(table, 0, sizeof(*table));
}

dfu_owner_probe_thread_state *dfu_owner_probe_thread_get(
    dfu_owner_probe_thread_table *table, int64_t tid, int create)
{
    dfu_owner_probe_thread_state *free_slot = NULL;

    if (!table || tid <= 0)
        return NULL;
    for (size_t index = 0; index < DFU_OWNER_PROBE_MAX_THREADS; ++index) {
        dfu_owner_probe_thread_state *candidate = &table->threads[index];

        if (candidate->tid == tid)
            return candidate;
        if (candidate->tid == 0 && !free_slot)
            free_slot = candidate;
    }
    if (!create)
        return NULL;
    if (!free_slot) {
        table->capacity_exhausted = 1;
        return NULL;
    }
    initialize_thread(free_slot, tid);
    return free_slot;
}

void dfu_owner_probe_thread_retire(dfu_owner_probe_thread_table *table,
                                   int64_t tid)
{
    dfu_owner_probe_thread_state *thread =
        dfu_owner_probe_thread_get(table, tid, 0);

    if (thread)
        memset(thread, 0, sizeof(*thread));
}

int dfu_owner_probe_metadata_push(dfu_owner_probe_thread_state *thread,
                                  uint32_t device_id, uintptr_t caller,
                                  uint64_t sequence)
{
    dfu_owner_probe_metadata_frame *frame;

    if (!thread ||
        thread->metadata_depth >= DFU_OWNER_PROBE_METADATA_DEPTH)
        return -1;
    frame = &thread->metadata_frames[thread->metadata_depth++];
    frame->device_id = device_id;
    frame->caller = caller;
    frame->sequence = sequence;
    return 0;
}

int dfu_owner_probe_metadata_pop(dfu_owner_probe_thread_state *thread,
                                 dfu_owner_probe_metadata_frame *frame)
{
    if (!thread || thread->metadata_depth == 0)
        return 0;
    --thread->metadata_depth;
    if (frame)
        *frame = thread->metadata_frames[thread->metadata_depth];
    memset(&thread->metadata_frames[thread->metadata_depth], 0,
           sizeof(thread->metadata_frames[thread->metadata_depth]));
    return 1;
}
