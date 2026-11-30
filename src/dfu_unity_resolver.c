/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_unity_resolver.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DFU_UNITY_RESOLVER_MAX_RECORDS 65536u
#define DFU_UNITY_RESOLVER_MAX_NAME 128u
#define DFU_AARCH64_PAGE_MASK UINT64_C(~0xfff)

typedef struct resolver_record {
    uint64_t callsite_vma;
    uint64_t name_vma;
    uint64_t slot_vma;
    uintptr_t address;
    uintptr_t previous;
    dfu_unity_resolver_action action;
    int optional;
    char name[DFU_UNITY_RESOLVER_MAX_NAME];
} resolver_record;

static int read_u32(const dfu_unity_resolver_contract *contract,
                    uint64_t vma, uint32_t *value)
{
    void *pointer;
    if (!contract || !contract->map || !value)
        return 0;
    pointer = contract->map(contract->userdata, vma, sizeof(*value));
    if (!pointer)
        return 0;
    memcpy(value, pointer, sizeof(*value));
    return 1;
}

static int decode_adrp(uint32_t instruction, uint64_t pc, unsigned register_no,
                       uint64_t *page)
{
    int64_t immediate;
    if ((instruction & UINT32_C(0x9f000000)) != UINT32_C(0x90000000) ||
        (instruction & UINT32_C(0x1f)) != register_no || !page)
        return 0;
    immediate = (int64_t)(((instruction >> 29) & 0x3u) |
                          (((instruction >> 5) & 0x7ffffu) << 2));
    if (immediate & (INT64_C(1) << 20))
        immediate |= ~((INT64_C(1) << 21) - 1);
    /* The decoded immediate is signed.  Multiplication expresses the AArch64
     * page displacement without invoking undefined behavior for a negative
     * page delta (left-shifting a negative signed value is undefined in C). */
    *page = (uint64_t)((int64_t)(pc & DFU_AARCH64_PAGE_MASK) +
                       immediate * INT64_C(4096));
    return 1;
}

static int decode_add_x1(uint32_t instruction, uint64_t page,
                         uint64_t *address)
{
    uint64_t immediate;
    if ((instruction & UINT32_C(0x7f000000)) != UINT32_C(0x11000000) ||
        (instruction & UINT32_C(0x1f)) != 1u ||
        ((instruction >> 5) & 0x1fu) != 1u || !address)
        return 0;
    immediate = (instruction >> 10) & UINT32_C(0xfff);
    if (instruction & UINT32_C(0x00400000))
        immediate <<= 12;
    if (page > UINT64_MAX - immediate)
        return 0;
    *address = page + immediate;
    return 1;
}

static int decode_w2_flag(uint32_t instruction, int *flag)
{
    if (!flag)
        return 0;
    /* mov w2, wzr, the form used by the owner resolver for required names. */
    if (instruction == UINT32_C(0x2a1f03e2)) {
        *flag = 0;
        return 1;
    }
    /* mov w2, #imm (the synthetic optional-path test uses this form). */
    if ((instruction & UINT32_C(0xffe00000)) == UINT32_C(0x52800000) &&
        (instruction & UINT32_C(0x1f)) == 2u) {
        *flag = (int)((instruction >> 5) & UINT32_C(0xffff));
        return 1;
    }
    return 0;
}

static int decode_bl(uint32_t instruction, uint64_t pc, uint64_t *target)
{
    int64_t immediate;
    if ((instruction & UINT32_C(0xfc000000)) != UINT32_C(0x94000000) ||
        !target)
        return 0;
    immediate = (int64_t)(instruction & UINT32_C(0x03ffffff));
    if (immediate & (INT64_C(1) << 25))
        immediate |= ~((INT64_C(1) << 26) - 1);
    /* BL's signed displacement is likewise allowed to be negative. */
    *target = (uint64_t)((int64_t)pc + immediate * INT64_C(4));
    return 1;
}

static int decode_str_x0_x8(uint32_t instruction, uint64_t *offset)
{
    if ((instruction & UINT32_C(0xffc00000)) != UINT32_C(0xf9000000) ||
        ((instruction >> 5) & 0x1fu) != 8u ||
        (instruction & 0x1fu) != 0u || !offset)
        return 0;
    *offset = ((uint64_t)(instruction >> 10) & UINT64_C(0xfff)) * 8u;
    return 1;
}

static nxloader_result read_string(const dfu_unity_resolver_contract *contract,
                                    uint64_t vma, char *destination,
                                    size_t destination_size)
{
    if (!contract || !destination || destination_size < 2u)
        return NXLOADER_EINVAL;
    for (size_t index = 0; index < destination_size - 1u; ++index) {
        unsigned char *character = contract->map(
            contract->userdata, vma + index, sizeof(*character));
        if (!character)
            return NXLOADER_EBOUNDS;
        destination[index] = (char)*character;
        if (!destination[index])
            return NXLOADER_OK;
    }
    destination[destination_size - 1u] = '\0';
    return NXLOADER_EFORMAT;
}

static void report_last(dfu_unity_resolver_report *report,
                        const resolver_record *record)
{
    if (!report || !record)
        return;
    report->last_callsite_vma = record->callsite_vma;
    report->last_slot_vma = record->slot_vma;
    memcpy(report->last_name, record->name, sizeof(report->last_name));
    report->last_name[sizeof(report->last_name) - 1u] = '\0';
}

static void report_count_failure(dfu_unity_resolver_report *report,
                                 size_t parsed_requests,
                                 size_t expected_requests,
                                 size_t failure_index,
                                 const resolver_record *last_record)
{
    if (!report)
        return;
    report->parsed_requests = parsed_requests;
    report->expected_requests = expected_requests;
    report->failure_index = failure_index;
    if (last_record) {
        report_last(report, last_record);
        report->failure_callsite_vma = last_record->callsite_vma;
        report->failure_name_vma = last_record->name_vma;
        report->failure_slot_vma = last_record->slot_vma;
    }
    (void)snprintf(report->failure_reason, sizeof(report->failure_reason),
                   "%s", "expected-request-count");
}

static nxloader_result resolve_records(
    const dfu_unity_resolver_contract *contract, resolver_record *records,
    size_t record_count, dfu_unity_resolver_report *report)
{
    /* contract->expected_requests is validated as nonzero: a zero count used
     * to disable the comparison, which turned the strongest record-shape
     * check into a no-op for exactly the family table that forgot to set it. */
    if (record_count != contract->expected_requests) {
        report_count_failure(
            report, record_count, contract->expected_requests, record_count,
            record_count ? &records[record_count - 1u] : NULL);
        return NXLOADER_EFORMAT;
    }

    for (size_t index = 0; index < record_count; ++index) {
        resolver_record *record = &records[index];
        uintptr_t address = 0;
        nxloader_result result;
        report_last(report, record);
        report->requests++;
        result = contract->lookup(contract->userdata, record->name, &address);
        if (result != NXLOADER_OK || !address) {
            report->exports_missing++;
            if (record->optional) {
                report->optional_missing++;
                record->action = DFU_UNITY_RESOLVER_ACTION_OPTIONAL_MISSING;
                continue;
            }
            return NXLOADER_EUNRESOLVED;
        }
        record->address = address;
        report->exports_present++;
        for (size_t prior = 0; prior < index; ++prior) {
            if (records[prior].slot_vma == record->slot_vma &&
                (records[prior].address != 0 &&
                 records[prior].address != record->address))
                return NXLOADER_ECALLBACK;
        }
    }
    return NXLOADER_OK;
}

/* Bionic resolves every request independently, so one helper sequence can name
 * the same slot twice with the same symbol.  Validation runs before commit, so
 * the slot still reads zero for the duplicate and both requests used to be
 * counted as writes.  Returns 1 for a duplicate, -1 for a conflicting address,
 * 0 for the first claim on that slot. */
static int slot_already_claimed(const resolver_record *records, size_t index,
                                const resolver_record *record)
{
    for (size_t prior = 0; prior < index; ++prior) {
        const resolver_record *earlier = &records[prior];
        if (earlier->slot_vma != record->slot_vma ||
            earlier->action == DFU_UNITY_RESOLVER_ACTION_OPTIONAL_MISSING)
            continue;
        return earlier->address == record->address ? 1 : -1;
    }
    return 0;
}

static nxloader_result validate_writes(
    const dfu_unity_resolver_contract *contract, resolver_record *records,
    size_t record_count, dfu_unity_resolver_report *report)
{
    for (size_t index = 0; index < record_count; ++index) {
        resolver_record *record = &records[index];
        uintptr_t *slot;
        int claimed;
        if (record->action == DFU_UNITY_RESOLVER_ACTION_OPTIONAL_MISSING) {
            if (contract->event)
                contract->event(contract->userdata, record->callsite_vma,
                                record->name, record->slot_vma, 0,
                                record->action);
            continue;
        }
        claimed = slot_already_claimed(records, index, record);
        if (claimed < 0)
            return NXLOADER_ECALLBACK;
        if (claimed) {
            /* One physical slot, one write: the duplicate is a repeat, not a
             * second write, so slots_written stays the slot count. */
            record->action = DFU_UNITY_RESOLVER_ACTION_PRESERVE;
            report->repeated++;
            continue;
        }
        slot = contract->map(contract->userdata, record->slot_vma,
                             sizeof(*slot));
        if (!slot)
            return NXLOADER_EBOUNDS;
        memcpy(&record->previous, slot, sizeof(record->previous));
        if (record->previous == 0) {
            record->action = DFU_UNITY_RESOLVER_ACTION_WRITE;
        } else if (record->previous == record->address) {
            record->action = DFU_UNITY_RESOLVER_ACTION_PRESERVE;
            report->slots_preserved++;
            report->repeated++;
        } else {
            return NXLOADER_ECALLBACK;
        }
    }
    return NXLOADER_OK;
}

static void commit_writes(const dfu_unity_resolver_contract *contract,
                          resolver_record *records, size_t record_count,
                          dfu_unity_resolver_report *report)
{
    for (size_t index = 0; index < record_count; ++index) {
        resolver_record *record = &records[index];
        uintptr_t *slot;
        if (record->action == DFU_UNITY_RESOLVER_ACTION_OPTIONAL_MISSING)
            continue;
        slot = contract->map(contract->userdata, record->slot_vma,
                             sizeof(*slot));
        if (!slot)
            return;
        if (record->action == DFU_UNITY_RESOLVER_ACTION_WRITE) {
            memcpy(slot, &record->address, sizeof(record->address));
            report->slots_written++;
        }
        if (contract->event)
            contract->event(contract->userdata, record->callsite_vma,
                            record->name, record->slot_vma, record->address,
                            record->action);
    }
}

nxloader_result dfu_unity_resolver_populate(
    const dfu_unity_resolver_contract *contract,
    dfu_unity_resolver_report *report)
{
    resolver_record *records = NULL;
    size_t record_capacity;
    size_t record_count = 0;
    uint64_t range_size;
    uint64_t pending_name_page = 0;
    int have_name_page = 0;
    uint64_t pending_name = 0;
    int have_name = 0;
    int pending_optional = 0;
    int have_flag = 0;
    nxloader_result result = NXLOADER_OK;

    if (!contract || contract->struct_size < sizeof(*contract) || !report ||
        report->struct_size < sizeof(*report) || !contract->map ||
        !contract->lookup || !contract->expected_requests ||
        contract->resolver_start_vma >=
                                  contract->resolver_end_vma ||
        contract->table_start_vma >= contract->table_end_vma ||
        contract->table_start_vma % sizeof(uintptr_t) != 0 ||
        contract->table_end_vma % sizeof(uintptr_t) != 0)
        return NXLOADER_EINVAL;
    memset((unsigned char *)report + sizeof(report->struct_size), 0,
           sizeof(*report) - sizeof(report->struct_size));
    report->expected_requests = contract->expected_requests;
    if (!contract->build_id_matches)
        return NXLOADER_EUNRESOLVED;
    range_size = contract->resolver_end_vma - contract->resolver_start_vma;
    if (range_size < sizeof(uint32_t) || range_size / sizeof(uint32_t) >
                                      DFU_UNITY_RESOLVER_MAX_RECORDS)
        return NXLOADER_EBOUNDS;
    record_capacity = (size_t)(range_size / sizeof(uint32_t));
    records = calloc(record_capacity, sizeof(*records));
    if (!records)
        return NXLOADER_ENOMEM;

    for (uint64_t offset = 0; offset + sizeof(uint32_t) <= range_size;
         offset += sizeof(uint32_t)) {
        uint64_t pc = contract->resolver_start_vma + offset;
        uint32_t instruction;
        uint64_t target;
        if (!read_u32(contract, pc, &instruction)) {
            result = NXLOADER_EBOUNDS;
            break;
        }
        if (decode_adrp(instruction, pc, 1u, &pending_name_page)) {
            have_name_page = 1;
            continue;
        }
        if (have_name_page && decode_add_x1(instruction, pending_name_page,
                                            &pending_name)) {
            have_name = 1;
            continue;
        }
        if (decode_w2_flag(instruction, &pending_optional)) {
            have_flag = 1;
            continue;
        }
        if (!decode_bl(instruction, pc, &target) ||
            target != contract->dlsym_helper_vma)
            continue;
        if (!have_name || !have_flag || record_count >= record_capacity) {
            result = NXLOADER_EFORMAT;
            break;
        }
        resolver_record *record = &records[record_count];
        uint64_t slot_page = 0;
        uint64_t slot_offset = 0;
        int have_slot_page = 0;
        int have_slot = 0;
        for (uint64_t look = offset + sizeof(uint32_t);
             look + sizeof(uint32_t) <= range_size &&
             look <= offset + UINT64_C(48); look += sizeof(uint32_t)) {
            uint32_t next;
            uint64_t next_pc = contract->resolver_start_vma + look;
            if (!read_u32(contract, next_pc, &next)) {
                result = NXLOADER_EBOUNDS;
                break;
            }
            if (decode_adrp(next, next_pc, 8u, &slot_page)) {
                have_slot_page = 1;
                continue;
            }
            if (have_slot_page && decode_str_x0_x8(next, &slot_offset)) {
                have_slot = 1;
                break;
            }
        }
        if (result != NXLOADER_OK)
            break;
        if (!have_slot || slot_page > UINT64_MAX - slot_offset) {
            result = NXLOADER_EFORMAT;
            break;
        }
        record->callsite_vma = pc;
        record->name_vma = pending_name;
        record->slot_vma = slot_page + slot_offset;
        record->optional = pending_optional != 0;
        result = read_string(contract, record->name_vma, record->name,
                             sizeof(record->name));
        if (result != NXLOADER_OK)
            break;
        if (record->slot_vma < contract->table_start_vma ||
            record->slot_vma >= contract->table_end_vma ||
            record->slot_vma % sizeof(uintptr_t) != 0) {
            result = NXLOADER_EBOUNDS;
            break;
        }
        record_count++;
        /* A record is complete: the next helper must bring its own name and
         * optional flag.  Carrying them over gave a helper without its own
         * sequence the previous request's symbol. */
        have_name = 0;
        have_name_page = 0;
        have_flag = 0;
        pending_name = 0;
        pending_name_page = 0;
        pending_optional = 0;
    }

    report->parsed_requests = record_count;
    if (result == NXLOADER_OK)
        result = resolve_records(contract, records, record_count, report);
    if (result == NXLOADER_OK)
        result = validate_writes(contract, records, record_count, report);
    if (result == NXLOADER_OK)
        commit_writes(contract, records, record_count, report);
    free(records);
    return result;
}
