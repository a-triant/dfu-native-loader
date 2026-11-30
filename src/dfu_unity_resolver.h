/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_UNITY_RESOLVER_H
#define DFU_UNITY_RESOLVER_H

#include <stddef.h>
#include <stdint.h>

#include "nxloader.h"

typedef void *(*dfu_unity_resolver_map_fn)(void *userdata, uint64_t vma,
                                           size_t size);
typedef nxloader_result (*dfu_unity_resolver_lookup_fn)(
    void *userdata, const char *name, uintptr_t *address);

typedef enum dfu_unity_resolver_action {
    DFU_UNITY_RESOLVER_ACTION_WRITE = 1,
    DFU_UNITY_RESOLVER_ACTION_PRESERVE = 2,
    DFU_UNITY_RESOLVER_ACTION_OPTIONAL_MISSING = 3,
} dfu_unity_resolver_action;

typedef void (*dfu_unity_resolver_event_fn)(
    void *userdata, uint64_t callsite_vma, const char *name,
    uint64_t slot_vma, uintptr_t address, dfu_unity_resolver_action action);

typedef struct dfu_unity_resolver_contract {
    size_t struct_size;
    int build_id_matches;
    uint64_t resolver_start_vma;
    uint64_t resolver_end_vma;
    uint64_t dlsym_helper_vma;
    uint64_t table_start_vma;
    uint64_t table_end_vma;
    size_t expected_requests;
    void *userdata;
    dfu_unity_resolver_map_fn map;
    dfu_unity_resolver_lookup_fn lookup;
    dfu_unity_resolver_event_fn event;
} dfu_unity_resolver_contract;

typedef struct dfu_unity_resolver_report {
    size_t struct_size;
    size_t requests;
    size_t exports_present;
    size_t exports_missing;
    size_t optional_missing;
    size_t slots_written;
    size_t slots_preserved;
    size_t repeated;
    uint64_t last_callsite_vma;
    uint64_t last_slot_vma;
    char last_name[128];

    /* Failure-only details for a parser/contract mismatch.  These fields do
     * not affect successful resolution and let the runtime report the exact
     * bounded mismatch rather than only the shared EFORMAT string. */
    size_t parsed_requests;
    size_t expected_requests;
    size_t failure_index;
    uint64_t failure_callsite_vma;
    uint64_t failure_name_vma;
    uint64_t failure_slot_vma;
    char failure_reason[64];
} dfu_unity_resolver_report;

nxloader_result dfu_unity_resolver_populate(
    const dfu_unity_resolver_contract *contract,
    dfu_unity_resolver_report *report);

#endif /* DFU_UNITY_RESOLVER_H */
