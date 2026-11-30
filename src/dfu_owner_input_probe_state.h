/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef DFU_OWNER_INPUT_PROBE_STATE_H
#define DFU_OWNER_INPUT_PROBE_STATE_H

#include <stddef.h>
#include <stdint.h>

#define DFU_OWNER_PROBE_MAX_THREADS 64u
#define DFU_OWNER_PROBE_METADATA_DEPTH 8u

typedef struct dfu_owner_probe_metadata_frame {
    uint32_t device_id;
    uintptr_t caller;
    uint64_t sequence;
} dfu_owner_probe_metadata_frame;

typedef struct dfu_owner_probe_thread_state {
    int64_t tid;
    uint64_t event_sequence;
    uint64_t legacy_event_sequence;
    int stepping_site;
    uintptr_t step_expected_pc;
    int expected_axis;
    int expected_slot;
    uint32_t expected_value;
    uintptr_t expected_record;
    uintptr_t expected_input;
    uintptr_t source_address;
    uint32_t source_before;
    int source_valid;
    uintptr_t range_node;
    uint32_t range_android_axis;
    uint32_t range_internal_axis;
    uint32_t range_pointer_index;
    int range_valid;
    uint32_t last_source;
    uint32_t last_motion_device_id;
    uint32_t last_tool_type;
    uint64_t source_selector_sequence;
    int source_selector_pending;
    int source_selector_branch;
    int source_getter_kind;
    int source_getter_tail_seen;
    uintptr_t source_selector_record;
    uintptr_t source_selector_first_handle;
    uintptr_t source_selector_first_inner;
    uintptr_t source_selector_second_handle;
    uintptr_t source_selector_second_inner;
    uint32_t source_selector_record_tag;
    uintptr_t source_getter_receiver;
    uintptr_t source_getter_method_id;
    dfu_owner_probe_metadata_frame
        metadata_frames[DFU_OWNER_PROBE_METADATA_DEPTH];
    size_t metadata_depth;
} dfu_owner_probe_thread_state;

typedef struct dfu_owner_probe_thread_table {
    dfu_owner_probe_thread_state threads[DFU_OWNER_PROBE_MAX_THREADS];
    int capacity_exhausted;
} dfu_owner_probe_thread_table;

void dfu_owner_probe_thread_table_init(dfu_owner_probe_thread_table *table);

dfu_owner_probe_thread_state *dfu_owner_probe_thread_get(
    dfu_owner_probe_thread_table *table, int64_t tid, int create);

void dfu_owner_probe_thread_retire(dfu_owner_probe_thread_table *table,
                                   int64_t tid);

int dfu_owner_probe_metadata_push(dfu_owner_probe_thread_state *thread,
                                  uint32_t device_id, uintptr_t caller,
                                  uint64_t sequence);

int dfu_owner_probe_metadata_pop(dfu_owner_probe_thread_state *thread,
                                 dfu_owner_probe_metadata_frame *frame);

#endif
