/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "dfu_loader.h"
#include "dfu_owner_input_probe_state.h"
#include "dfu_owner_input_step.h"

extern int __isoc99_sscanf(const char *, const char *, ...);

#ifndef __WALL
#define __WALL 0x40000000
#endif

static void usage(const char *program)
{
    fprintf(stderr, "usage: %s -- COMMAND [ARG ...]\n", program);
}

#if defined(__aarch64__)
typedef struct ptrace_map {
    uintptr_t start;
    uintptr_t end;
    uintptr_t file_offset;
    char permissions[5];
    char path[PATH_MAX];
} ptrace_map;

typedef struct ptrace_aarch64_registers {
    unsigned long regs[31];
    unsigned long sp;
    unsigned long pc;
    unsigned long pstate;
} ptrace_aarch64_registers;

typedef struct ptrace_aarch64_fpsimd {
    unsigned char vregs[32][16];
    uint32_t fpsr;
    uint32_t fpcr;
} ptrace_aarch64_fpsimd;

#define OWNER_INPUT_BUILD_ID "1dc173bbf7a97f88"
#define OWNER_INPUT_SOURCE_JOYSTICK UINT32_C(0x01000010)
#define OWNER_INPUT_BRK UINT32_C(0xd4200000)
#define OWNER_INPUT_MAX_TABLE_SLOTS 256u
#define OWNER_INPUT_MAX_AXIS_RECORDS 512u
#define OWNER_INPUT_SOURCE_SELECTOR_TARGET_CALL_RVA UINT64_C(0x655f58)
#define OWNER_INPUT_SOURCE_SELECTOR_TARGET_RETURN_RVA UINT64_C(0x655f5c)

enum owner_input_site {
    OWNER_INPUT_EVENT = 0,
    OWNER_INPUT_SOURCE_LOOKUP,
    OWNER_INPUT_METADATA_ENTRY,
    OWNER_INPUT_METADATA_RETURN,
    OWNER_INPUT_LEGACY_EVENT,
    OWNER_INPUT_MOTION_BRANCH,
    OWNER_INPUT_MOTION_DEVICE,
    OWNER_INPUT_POINTER_COUNT,
    OWNER_INPUT_TOOL_TYPE,
    OWNER_INPUT_TOOL_SOURCE_GATE,
    OWNER_INPUT_RANGE_PRE,
    OWNER_INPUT_RANGE_VALUE,
    OWNER_INPUT_AXIS_UPDATE,
    OWNER_INPUT_SOURCE_WRITE,
    OWNER_INPUT_SOURCE_POST,
    OWNER_INPUT_FRAME_REFRESH,
    OWNER_INPUT_FRAME_POST,
    OWNER_INPUT_SOURCE_SELECTOR_ENTRY,
    OWNER_INPUT_SOURCE_SELECTOR_FIRST,
    OWNER_INPUT_SOURCE_SELECTOR_FALLBACK,
    OWNER_INPUT_SOURCE_GETTER_FIRST,
    OWNER_INPUT_SOURCE_GETTER_SECOND,
    OWNER_INPUT_SOURCE_GETTER_TAIL_FIRST,
    OWNER_INPUT_SOURCE_GETTER_TAIL_SECOND,
    OWNER_INPUT_SOURCE_SELECTOR_RETURN,
    OWNER_INPUT_SOURCE_CALL_ARGUMENT,
    OWNER_INPUT_SOURCE_RESOLVER_RESULT,
    OWNER_INPUT_SOURCE_STATUS_RESULT,
    OWNER_INPUT_SOURCE_VALIDATION_RESULT,
    OWNER_INPUT_SOURCE_VCALL,
    OWNER_INPUT_SOURCE_FINAL_STATUS,
    OWNER_INPUT_SOURCE_GETTER_RETURN,
    OWNER_INPUT_SITE_COUNT,
};

typedef struct owner_input_breakpoint {
    const char *name;
    uintptr_t rva;
    uint32_t guard;
    unsigned cap;
    int initial;
    int enabled;
    int installed;
    unsigned hits;
} owner_input_breakpoint;

typedef dfu_owner_probe_thread_state owner_input_thread;

typedef struct owner_input_probe {
    int requested;
    int exec_seen;
    int sync_seen;
    int armed;
    int failed;
    uintptr_t load_bias;
    char module_path[PATH_MAX];
    uint64_t sequence;
    uint64_t event_sequence;
    uint64_t legacy_event_sequence;
    dfu_owner_probe_thread_table thread_table;
    int disabled;
    int restoration_ok;
    int outer_hit;
    int source_status_seen;
    int source_status;
    int metadata_seen;
    int legacy_event_seen;
    int range_x_seen;
    int axis_update_seen;
    int source_write_seen;
    int source_changed;
    int frame_pre_seen;
    int frame_post_seen;
    uint32_t axis1_pre_raw;
    uint32_t axis1_post_raw;
    uint32_t axis2_pre_raw;
    uint32_t axis2_post_raw;
    int source_selector_entry_seen;
    int source_selector_target_seen;
    int source_selector_unrelated_seen;
    pid_t source_selector_target_tid;
    int source_selector_target_legacy_seen;
    int source_selector_first_seen;
    int source_selector_fallback_seen;
    int source_selector_return_seen;
    int source_selector_call_argument_seen;
    int source_getter_first_seen;
    int source_getter_second_seen;
    int source_getter_tail_seen;
    int source_generic_vcall_seen;
    int source_getter_return_seen;
} owner_input_probe;

static owner_input_breakpoint owner_input_breakpoints[
    OWNER_INPUT_SITE_COUNT] = {
    [OWNER_INPUT_EVENT] = {
        "event-device-lookup", UINT64_C(0x678c70), UINT32_C(0xd10603ff),
        64u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_LOOKUP] = {
        "source-joystick-lookup", UINT64_C(0x678b84),
        UINT32_C(0xd100c3ff), 128u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_METADATA_ENTRY] = {
        "device-metadata-entry", UINT64_C(0x64390c),
        UINT32_C(0xd103c3ff), 32u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_METADATA_RETURN] = {
        "device-metadata-return", UINT64_C(0x643ec4),
        UINT32_C(0xd65f03c0), 32u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_LEGACY_EVENT] = {
        "legacy-event-entry", UINT64_C(0x643f98),
        UINT32_C(0xd10403ff), 32u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_MOTION_BRANCH] = {
        "legacy-motion-branch", UINT64_C(0x64409c),
        UINT32_C(0xf9400288), 32u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_MOTION_DEVICE] = {
        "legacy-motion-device", UINT64_C(0x6440bc),
        UINT32_C(0x90005b48), 32u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_POINTER_COUNT] = {
        "legacy-pointer-count", UINT64_C(0x6440f8),
        UINT32_C(0x7100041f), 32u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_TOOL_TYPE] = {
        "legacy-tool-type", UINT64_C(0x644118),
        UINT32_C(0x2a0003e1), 32u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_TOOL_SOURCE_GATE] = {
        "legacy-tool-source-gate", UINT64_C(0x644128),
        UINT32_C(0x34000400), 32u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_RANGE_PRE] = {
        "legacy-range-pre", UINT64_C(0x64413c),
        UINT32_C(0x91008341), 128u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_RANGE_VALUE] = {
        "legacy-range-value", UINT64_C(0x64414c),
        UINT32_C(0xaa1503e0), 128u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_AXIS_UPDATE] = {
        "event-axis-update", UINT64_C(0x644450), UINT32_C(0xfc1d0fe8),
        128u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_WRITE] = {
        "legacy-source-write", UINT64_C(0x4c5504),
        UINT32_C(0xb940e008), 128u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_POST] = {
        "legacy-source-write-post", UINT64_C(0x6444a4),
        UINT32_C(0x39420268), 128u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_FRAME_REFRESH] = {
        "legacy-frame-refresh", UINT64_C(0x4c57fc),
        UINT32_C(0xa9be57fe), 4u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_FRAME_POST] = {
        "legacy-frame-refresh-post", UINT64_C(0x4c5894),
        UINT32_C(0xa9414ff4), 4u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_SELECTOR_ENTRY] = {
        "source-selector-entry", UINT64_C(0x656d6c),
        UINT32_C(0xf9400008), 64u, 1, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_SELECTOR_FIRST] = {
        "source-selector-first", UINT64_C(0x656d7c),
        UINT32_C(0x141bc0e1), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_SELECTOR_FALLBACK] = {
        "source-selector-fallback", UINT64_C(0x656d80),
        UINT32_C(0x91002000), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_GETTER_FIRST] = {
        "source-getter-first-entry", UINT64_C(0xd47100),
        UINT32_C(0xf81f0ffe), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_GETTER_SECOND] = {
        "source-getter-second-entry", UINT64_C(0xd484d0),
        UINT32_C(0xf81f0ffe), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_GETTER_TAIL_FIRST] = {
        "source-getter-first-tail", UINT64_C(0xd4712c),
        UINT32_C(0xf9427521), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_GETTER_TAIL_SECOND] = {
        "source-getter-second-tail", UINT64_C(0xd484fc),
        UINT32_C(0xf9436521), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_SELECTOR_RETURN] = {
        "source-selector-return", UINT64_C(0x655f5c),
        UINT32_C(0x2a0003f6), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_CALL_ARGUMENT] = {
        "source-selector-call-argument", UINT64_C(0x655f68),
        UINT32_C(0x2a1603e2), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_RESOLVER_RESULT] = {
        "source-getter-resolver-result", UINT64_C(0xd32c1c),
        UINT32_C(0xb40003a0), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_STATUS_RESULT] = {
        "source-getter-status-result", UINT64_C(0xd32c3c),
        UINT32_C(0x37000080), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_VALIDATION_RESULT] = {
        "source-getter-validation-result", UINT64_C(0xd32c48),
        UINT32_C(0x36000060), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_VCALL] = {
        "source-getter-vcall", UINT64_C(0xd32c78),
        UINT32_C(0xd63f0100), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_FINAL_STATUS] = {
        "source-getter-final-status", UINT64_C(0xd32c88),
        UINT32_C(0x7200001f), 64u, 0, 0, 0, 0u,
    },
    [OWNER_INPUT_SOURCE_GETTER_RETURN] = {
        "source-getter-return", UINT64_C(0xd32c90),
        UINT32_C(0xa9534ff4), 64u, 0, 0, 0, 0u,
    },
};

static int ptrace_parse_maps_line(const char *line, ptrace_map *entry)
{
    unsigned long long start;
    unsigned long long end;
    unsigned long long file_offset;
    unsigned long long inode;
    char permissions[5] = { 0 };
    char device[32] = { 0 };
    int path_start = 0;
    int fields;

    if (!line || !entry)
        return -1;
    fields = __isoc99_sscanf(line,
                             "%llx-%llx %4s %llx %31s %llu %n", &start,
                             &end, permissions, &file_offset, device, &inode,
                             &path_start);
    if (fields < 6)
        return -1;
    memset(entry, 0, sizeof(*entry));
    entry->start = (uintptr_t)start;
    entry->end = (uintptr_t)end;
    entry->file_offset = (uintptr_t)file_offset;
    memcpy(entry->permissions, permissions, sizeof(entry->permissions));
    if (path_start > 0 && (size_t)path_start < PATH_MAX + 256u) {
        const char *path = line + path_start;
        while (*path && isspace((unsigned char)*path))
            ++path;
        (void)snprintf(entry->path, sizeof(entry->path), "%s", path);
        entry->path[strcspn(entry->path, "\n")] = '\0';
    }
    return 0;
}

static int ptrace_read_maps_entry(pid_t thread, uintptr_t address,
                                  ptrace_map *entry)
{
    char maps_path[64];
    char line[PATH_MAX + 256];
    FILE *maps;

    if (!entry || snprintf(maps_path, sizeof(maps_path), "/proc/%ld/maps",
                           (long)thread) < 0)
        return -1;
    maps = fopen(maps_path, "r");
    if (!maps)
        return -1;
    while (fgets(line, sizeof(line), maps)) {
        ptrace_map candidate;
        if (ptrace_parse_maps_line(line, &candidate) != 0 ||
            address < candidate.start || address >= candidate.end)
            continue;
        *entry = candidate;
        fclose(maps);
        return 0;
    }
    fclose(maps);
    return -1;
}

static void ptrace_strip_deleted_suffix(char *path)
{
    char *deleted;
    if (!path)
        return;
    deleted = strstr(path, " (deleted)");
    if (deleted)
        *deleted = '\0';
}

static uintptr_t ptrace_align_down(uintptr_t value)
{
    return value & ~(uintptr_t)0xfff;
}

static void ptrace_strip_deleted_suffix(char *path);

static int ptrace_path_matches(const char *left, const char *right)
{
    char left_copy[PATH_MAX];
    char right_copy[PATH_MAX];

    if (!left || !right || !*left || !*right)
        return 0;
    (void)snprintf(left_copy, sizeof(left_copy), "%s", left);
    (void)snprintf(right_copy, sizeof(right_copy), "%s", right);
    ptrace_strip_deleted_suffix(left_copy);
    ptrace_strip_deleted_suffix(right_copy);
    return strcmp(left_copy, right_copy) == 0;
}

/* Manual guest text pages can be file-backed from an interior PT_LOAD page.
 * The map start is therefore not necessarily the ELF load bias.  Match the
 * map's file offset against every PT_LOAD page and subtract the corresponding
 * VMA page.  The previous current-map shortcut reported a false offset by the
 * executable segment VMA for libunity.so. */
static int ptrace_elf_load_bias(pid_t thread, const char *path,
                                uintptr_t *load_bias)
{
    Elf64_Ehdr header;
    Elf64_Phdr programs[128];
    ptrace_map maps[512];
    size_t program_count = 0;
    size_t map_count = 0;
    char maps_path[64];
    char line[PATH_MAX + 256];
    FILE *maps_file;
    int fd;

    if (!path || !*path || !load_bias || path[0] == '[' ||
        snprintf(maps_path, sizeof(maps_path), "/proc/%ld/maps",
                 (long)thread) < 0)
        return -1;
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    if (pread(fd, &header, sizeof(header), 0) != (ssize_t)sizeof(header) ||
        memcmp(header.e_ident, ELFMAG, SELFMAG) != 0 ||
        header.e_ident[EI_CLASS] != ELFCLASS64 ||
        header.e_phentsize != sizeof(Elf64_Phdr) || header.e_phnum == 0 ||
        header.e_phnum > 128) {
        close(fd);
        return -1;
    }
    for (unsigned index = 0; index < header.e_phnum; ++index) {
        off_t offset = (off_t)header.e_phoff +
                       (off_t)index * (off_t)header.e_phentsize;
        if (pread(fd, &programs[program_count], sizeof(programs[0]), offset) !=
                (ssize_t)sizeof(programs[0]) ||
            programs[program_count].p_type != PT_LOAD)
            continue;
        ++program_count;
    }
    close(fd);

    maps_file = fopen(maps_path, "r");
    if (!maps_file)
        return -1;
    while (map_count < sizeof(maps) / sizeof(maps[0]) &&
           fgets(line, sizeof(line), maps_file)) {
        if (ptrace_parse_maps_line(line, &maps[map_count]) == 0 &&
            ptrace_path_matches(maps[map_count].path, path))
            ++map_count;
    }
    fclose(maps_file);

    for (size_t map_index = 0; map_index < map_count; ++map_index) {
        const ptrace_map *map = &maps[map_index];
        for (size_t program_index = 0; program_index < program_count;
             ++program_index) {
            const Elf64_Phdr *program = &programs[program_index];
            uintptr_t file_page;
            uintptr_t vaddr_page;
            uintptr_t delta;
            uintptr_t file_end;

            file_page = ptrace_align_down((uintptr_t)program->p_offset);
            vaddr_page = ptrace_align_down((uintptr_t)program->p_vaddr);
            if (map->file_offset < file_page ||
                (uintptr_t)program->p_filesz > UINTPTR_MAX - file_page)
                continue;
            file_end = ptrace_align_down((uintptr_t)program->p_offset +
                                         (uintptr_t)program->p_filesz +
                                         (uintptr_t)0xfffu);
            if (map->file_offset >= file_end)
                continue;
            delta = map->file_offset - file_page;
            if (vaddr_page > UINTPTR_MAX - delta ||
                map->start < vaddr_page + delta)
                continue;
            *load_bias = map->start - (vaddr_page + delta);
            return 0;
        }
    }
    return -1;
}

static const char *ptrace_basename(const char *path)
{
    const char *slash;
    if (!path || !*path)
        return "unknown";
    slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static int ptrace_describe_address(pid_t thread, uintptr_t address,
                                   char *module, size_t module_size,
                                   uintptr_t *module_offset,
                                   uintptr_t *load_bias)
{
    ptrace_map entry;
    uintptr_t bias;
    char path[PATH_MAX];

    if (!module || module_size == 0 || !module_offset || !load_bias ||
        ptrace_read_maps_entry(thread, address, &entry) != 0)
        return -1;
    (void)snprintf(path, sizeof(path), "%s", entry.path);
    ptrace_strip_deleted_suffix(path);
    if (!path[0] || path[0] == '[')
        return -1;
    if (ptrace_elf_load_bias(thread, path, &bias) != 0)
        return -1;
    if (address < bias)
        return -1;
    (void)snprintf(module, module_size, "%s", ptrace_basename(path));
    *module_offset = address - bias;
    *load_bias = bias;
    return 0;
}

static int ptrace_peek_word(pid_t thread, uintptr_t address,
                            uintptr_t *value)
{
    long result;
    if (!value)
        return -1;
    errno = 0;
    result = ptrace(PTRACE_PEEKDATA, thread, (void *)address, NULL);
    if (result == -1 && errno != 0)
        return -1;
    *value = (uintptr_t)(unsigned long)result;
    return 0;
}

static int owner_input_requested(void)
{
    const char *value = getenv("DFU_OWNER_INPUT_PROBE");

    return value && strcmp(value, "1") == 0;
}

static uint64_t owner_input_monotonic_nanos(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

static uint32_t owner_input_fnv1a(const char *text)
{
    uint32_t hash = UINT32_C(0x811c9dc5);

    if (!text)
        return hash;
    while (*text) {
        hash ^= (unsigned char)*text++;
        hash *= UINT32_C(0x01000193);
    }
    return hash;
}

static int owner_input_read(pid_t thread, uintptr_t address,
                            void *destination, size_t size)
{
    unsigned char *bytes = destination;

    if (!destination || size == 0)
        return 0;
#ifdef SYS_process_vm_readv
    {
        struct iovec local = {
            .iov_base = destination,
            .iov_len = size,
        };
        struct iovec remote = {
            .iov_base = (void *)address,
            .iov_len = size,
        };
        ssize_t result = syscall(SYS_process_vm_readv, thread, &local, 1,
                                 &remote, 1, 0);
        if (result == (ssize_t)size)
            return 1;
    }
#endif
    while (size != 0) {
        uintptr_t aligned = address & ~(uintptr_t)(sizeof(uintptr_t) - 1u);
        uintptr_t word;
        size_t offset = (size_t)(address - aligned);
        size_t count = sizeof(word) - offset;

        if (count > size)
            count = size;
        if (ptrace_peek_word(thread, aligned, &word) != 0)
            return 0;
        memcpy(bytes, (const unsigned char *)&word + offset, count);
        bytes += count;
        address += count;
        size -= count;
    }
    return 1;
}

static int owner_input_read_u32(pid_t thread, uintptr_t address,
                                uint32_t *value)
{
    return value && owner_input_read(thread, address, value, sizeof(*value));
}

static int owner_input_read_u64(pid_t thread, uintptr_t address,
                                uint64_t *value)
{
    return value && owner_input_read(thread, address, value, sizeof(*value));
}

static int owner_input_get_registers(pid_t thread,
                                     ptrace_aarch64_registers *registers)
{
    struct iovec vector;

    if (!registers)
        return -1;
    memset(registers, 0, sizeof(*registers));
    vector.iov_base = registers;
    vector.iov_len = sizeof(*registers);
    return ptrace(PTRACE_GETREGSET, thread, (void *)(uintptr_t)NT_PRSTATUS,
                  &vector);
}

static int owner_input_set_registers(pid_t thread,
                                     ptrace_aarch64_registers *registers)
{
    struct iovec vector;

    if (!registers)
        return -1;
    vector.iov_base = registers;
    vector.iov_len = sizeof(*registers);
    return ptrace(PTRACE_SETREGSET, thread, (void *)(uintptr_t)NT_PRSTATUS,
                  &vector);
}

static int owner_input_get_s0_bits(pid_t thread, uint32_t *bits)
{
    ptrace_aarch64_fpsimd fpsimd;
    struct iovec vector = {
        .iov_base = &fpsimd,
        .iov_len = sizeof(fpsimd),
    };

    if (!bits)
        return -1;
    memset(&fpsimd, 0, sizeof(fpsimd));
    if (ptrace(PTRACE_GETREGSET, thread, (void *)(uintptr_t)NT_PRFPREG,
               &vector) != 0)
        return -1;
    memcpy(bits, fpsimd.vregs[0], sizeof(*bits));
    return 0;
}

static int owner_input_read_instruction(pid_t thread, uintptr_t address,
                                        uint32_t *instruction)
{
    return owner_input_read_u32(thread, address, instruction) ? 0 : -1;
}

static int owner_input_write_instruction(pid_t thread, uintptr_t address,
                                         uint32_t instruction)
{
    uintptr_t aligned = address & ~(uintptr_t)(sizeof(uintptr_t) - 1u);
    uintptr_t word;
    unsigned shift;

    if ((address & 3u) != 0 || (address - aligned) > sizeof(word) - 4u ||
        ptrace_peek_word(thread, aligned, &word) != 0)
        return -1;
    shift = (unsigned)(address - aligned) * 8u;
    word &= ~((uintptr_t)UINT32_MAX << shift);
    word |= (uintptr_t)instruction << shift;
    return ptrace(PTRACE_POKEDATA, thread, (void *)aligned, (void *)word);
}

static owner_input_thread *owner_input_thread_state(owner_input_probe *probe,
                                                     pid_t thread)
{
    return probe ? dfu_owner_probe_thread_get(
                       &probe->thread_table, (int64_t)thread, 1)
                 : NULL;
}

static int owner_input_find_module(pid_t thread, char *path,
                                   size_t path_size, uintptr_t *load_bias)
{
    char maps_path[64];
    char line[PATH_MAX + 256];
    FILE *maps;

    if (!path || path_size == 0 || !load_bias ||
        snprintf(maps_path, sizeof(maps_path), "/proc/%ld/maps",
                 (long)thread) < 0)
        return -1;
    maps = fopen(maps_path, "r");
    if (!maps)
        return -1;
    while (fgets(line, sizeof(line), maps)) {
        ptrace_map entry;
        char candidate[PATH_MAX];

        if (ptrace_parse_maps_line(line, &entry) != 0 ||
            !entry.path[0] ||
            strcmp(ptrace_basename(entry.path), "libunity.so") != 0)
            continue;
        (void)snprintf(candidate, sizeof(candidate), "%s", entry.path);
        ptrace_strip_deleted_suffix(candidate);
        if (!dfu_file_build_id_matches(candidate, OWNER_INPUT_BUILD_ID) ||
            ptrace_elf_load_bias(thread, candidate, load_bias) != 0)
            continue;
        (void)snprintf(path, path_size, "%s", candidate);
        fclose(maps);
        return 0;
    }
    fclose(maps);
    return -1;
}

static int owner_input_set_breakpoint(owner_input_probe *probe, pid_t thread,
                                      enum owner_input_site site, int enable)
{
    owner_input_breakpoint *breakpoint;
    uintptr_t address;
    uint32_t current;

    if (!probe || site < 0 || site >= OWNER_INPUT_SITE_COUNT)
        return -1;
    breakpoint = &owner_input_breakpoints[site];
    breakpoint->enabled = enable != 0;
    if (!probe->armed && !probe->sync_seen)
        return 0;
    address = probe->load_bias + breakpoint->rva;
    if (enable) {
        if (breakpoint->installed)
            return 0;
        if (owner_input_read_instruction(thread, address, &current) != 0 ||
            current != breakpoint->guard ||
            owner_input_write_instruction(thread, address,
                                          OWNER_INPUT_BRK) != 0)
            return -1;
        breakpoint->installed = 1;
    } else if (breakpoint->installed) {
        if (owner_input_write_instruction(thread, address,
                                          breakpoint->guard) != 0)
            return -1;
        breakpoint->installed = 0;
    }
    return 0;
}

static int owner_input_restore_all_breakpoints(owner_input_probe *probe,
                                               pid_t thread)
{
    int result = 0;

    if (!probe)
        return -1;
    for (int site = 0; site < OWNER_INPUT_SITE_COUNT; ++site) {
        owner_input_breakpoint *breakpoint = &owner_input_breakpoints[site];

        breakpoint->enabled = 0;
        if (breakpoint->installed &&
            owner_input_write_instruction(
                thread, probe->load_bias + breakpoint->rva,
                breakpoint->guard) != 0) {
            result = -1;
        } else {
            breakpoint->installed = 0;
        }
    }
    probe->restoration_ok = result == 0;
    return result;
}

static int owner_input_disable_at_trap(
    owner_input_probe *probe, pid_t thread,
    ptrace_aarch64_registers *registers, const char *reason,
    int rewind_breakpoint, int deliver_signal)
{
    if (!probe || !registers)
        return -1;
    for (int site = 0; rewind_breakpoint && site < OWNER_INPUT_SITE_COUNT;
         ++site) {
        uintptr_t address =
            probe->load_bias + owner_input_breakpoints[site].rva;

        if (registers->pc == address + 4u) {
            registers->pc = address;
            if (owner_input_set_registers(thread, registers) != 0)
                return -1;
            break;
        }
    }
    if (owner_input_restore_all_breakpoints(probe, thread) != 0)
        return -1;
    probe->failed = 1;
    probe->disabled = 1;
    probe->armed = 0;
    fprintf(stderr,
            "owner-input-probe runtime=DISABLED reason=%s tid=%ld "
            "breakpoint-restoration=PASS\n",
            reason ? reason : "unknown", (long)thread);
    fflush(stderr);
    if (ptrace(PTRACE_CONT, thread, NULL,
               (void *)(uintptr_t)(unsigned)deliver_signal) != 0)
        return -1;
    return 1;
}

static int owner_input_scan_outer_table(owner_input_probe *probe,
                                        pid_t thread, uintptr_t state,
                                        uint64_t event_sequence)
{
    uintptr_t map = state + UINT64_C(0x188);
    uint64_t base;
    uint32_t mask;
    uint32_t active;

    if (!owner_input_read_u64(thread, map, &base) ||
        !owner_input_read_u32(thread, map + 8u, &mask) ||
        !owner_input_read_u32(thread, map + 12u, &active) ||
        !base || mask >= OWNER_INPUT_MAX_TABLE_SLOTS) {
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=event-device-lookup event_sequence=%lu "
                "device_id=1 lookup=unreadable state=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)event_sequence, (unsigned long)state);
        return 0;
    }
    for (uint32_t index = 0; index <= mask; ++index) {
        uintptr_t entry = (uintptr_t)base + (uintptr_t)index * 0x38u;
        int32_t control;
        int32_t key;
        uint32_t classification;
        unsigned char present;

        if (!owner_input_read(thread, entry, &control, sizeof(control)) ||
            !owner_input_read(thread, entry + 8u, &key, sizeof(key)))
            break;
        if (control == -1 || control == -2 || key != 1)
            continue;
        classification = 0;
        present = 0;
        (void)owner_input_read_u32(thread, entry + 48u, &classification);
        (void)owner_input_read(thread, entry + 52u, &present,
                               sizeof(present));
        probe->outer_hit = 1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=event-device-lookup event_sequence=%lu device_id=1 "
                "lookup=hit index=%u entry=0x%lx active_count=%u "
                "active=%u classification=0x%08x nested_map=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)event_sequence, index, (unsigned long)entry,
                active, (unsigned)present, classification,
                (unsigned long)(entry + 16u));
        return 1;
    }
    fprintf(stderr,
            "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
            "site=event-device-lookup event_sequence=%lu device_id=1 "
            "lookup=miss mask=%u active_count=%u base=0x%lx\n",
            (unsigned long)++probe->sequence,
            (unsigned long)owner_input_monotonic_nanos(), (long)thread,
            (unsigned long)event_sequence, mask, active,
            (unsigned long)base);
    return 0;
}

static void owner_input_scan_source_map(owner_input_probe *probe,
                                        pid_t thread,
                                        const ptrace_aarch64_registers *regs,
                                        uint64_t event_sequence)
{
    uint32_t requested = (uint32_t)regs->regs[2];
    uint32_t available = (uint32_t)regs->regs[3];
    uintptr_t map = (uintptr_t)regs->regs[1];
    uint64_t base = 0;
    uint32_t mask = 0;
    uint32_t value = 0;
    unsigned index = UINT_MAX;
    int status = 1;

    if (requested != OWNER_INPUT_SOURCE_JOYSTICK)
        return;
    if (requested != 0 && (available & requested) == requested &&
        owner_input_read_u64(thread, map, &base) &&
        owner_input_read_u32(thread, map + 8u, &mask) && base &&
        mask < OWNER_INPUT_MAX_TABLE_SLOTS) {
        status = 2;
        for (uint32_t candidate = 0; candidate <= mask; ++candidate) {
            uintptr_t entry = (uintptr_t)base + (uintptr_t)candidate * 12u;
            int32_t control;
            uint32_t key;

            if (!owner_input_read(thread, entry, &control,
                                  sizeof(control)) ||
                !owner_input_read_u32(thread, entry + 4u, &key))
                break;
            if (control == -1 || control == -2 || key != requested)
                continue;
            (void)owner_input_read_u32(thread, entry + 8u, &value);
            index = candidate;
            status = value == 0 ? 3 : 0;
            break;
        }
    }
    probe->source_status_seen = 1;
    probe->source_status = status;
    fprintf(stderr,
            "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
            "site=source-joystick-lookup event_sequence=%lu "
            "requested=0x%08x available=0x%08x status=%d "
            "lookup=%s index_valid=%d index=%u value=0x%08x "
            "map=0x%lx caller_rva=0x%lx\n",
            (unsigned long)++probe->sequence,
            (unsigned long)owner_input_monotonic_nanos(), (long)thread,
            (unsigned long)event_sequence, requested, available, status,
            status == 0 || status == 3 ? "hit" : "miss",
            index != UINT_MAX, index, value,
            (unsigned long)map,
            regs->regs[30] >= probe->load_bias
                ? regs->regs[30] - probe->load_bias
                : 0ul);
}

static int owner_input_metadata_table(owner_input_probe *probe, pid_t thread,
                                      uintptr_t *begin_out,
                                      uintptr_t *end_out,
                                      uint32_t *count_out)
{
    uint64_t container;
    uint64_t begin;
    uint64_t end;

    if (begin_out)
        *begin_out = 0;
    if (end_out)
        *end_out = 0;
    if (count_out)
        *count_out = 0;
    if (!owner_input_read_u64(thread,
                              probe->load_bias + UINT64_C(0x11ac080),
                              &container) || !container ||
        !owner_input_read_u64(thread, (uintptr_t)container, &begin) ||
        !owner_input_read_u64(thread, (uintptr_t)container + 8u, &end) ||
        end < begin || (end - begin) / 0x88u > 32u)
        return 0;
    if (begin_out)
        *begin_out = (uintptr_t)begin;
    if (end_out)
        *end_out = (uintptr_t)end;
    if (count_out)
        *count_out = (uint32_t)((end - begin) / 0x88u);
    return 1;
}

static int owner_input_scan_metadata(owner_input_probe *probe, pid_t thread,
                                     uint32_t requested_device,
                                     uintptr_t *record, uint32_t *count)
{
    uintptr_t begin;
    uintptr_t end;

    if (record)
        *record = 0;
    if (!owner_input_metadata_table(probe, thread, &begin, &end, count))
        return 0;
    for (uintptr_t entry = (uintptr_t)begin;
         entry + 0x88u <= (uintptr_t)end; entry += 0x88u) {
        uint32_t device_id;

        if (!owner_input_read_u32(thread, entry, &device_id))
            return 0;
        if (device_id == requested_device) {
            if (record)
                *record = entry;
            return 1;
        }
    }
    return 0;
}

static int owner_input_read_metadata_record(
    pid_t thread, uintptr_t record, uint32_t *device_id, uint32_t *slot,
    unsigned char *lifecycle_112, unsigned char *lifecycle_113,
    unsigned char *lifecycle_114, uint64_t *record_sequence,
    unsigned char *pending)
{
    return record && owner_input_read_u32(thread, record, device_id) &&
           owner_input_read_u32(thread, record + 4u, slot) &&
           owner_input_read(thread, record + 112u, lifecycle_112, 1u) &&
           owner_input_read(thread, record + 113u, lifecycle_113, 1u) &&
           owner_input_read(thread, record + 114u, lifecycle_114, 1u) &&
           owner_input_read_u64(thread, record + 120u, record_sequence) &&
           owner_input_read(thread, record + 128u, pending, 1u);
}

static int owner_input_source_location(pid_t thread, uintptr_t input,
                                       int slot, int axis,
                                       uintptr_t *address,
                                       uint32_t *before,
                                       uint64_t *slot_count,
                                       uint32_t *axis_count)
{
    uint32_t slots;
    uint64_t descriptors;
    uint64_t values;
    uint32_t axes;

    if (address)
        *address = 0;
    if (!owner_input_read_u32(thread, input + 224u, &slots) ||
        !owner_input_read_u64(thread, input + 208u, &descriptors) ||
        slot < 0 || axis < 0 || (uint64_t)slot >= slots || !descriptors ||
        !owner_input_read_u32(
            thread, (uintptr_t)descriptors + (uintptr_t)slot * 32u + 16u,
            &axes) || (uint32_t)axis >= axes ||
        !owner_input_read_u64(
            thread, (uintptr_t)descriptors + (uintptr_t)slot * 32u,
            &values) || !values)
        return 0;
    if (slot_count)
        *slot_count = (uint64_t)slots;
    if (axis_count)
        *axis_count = axes;
    if (address)
        *address = (uintptr_t)values + (uintptr_t)axis * sizeof(uint32_t);
    if (before && !owner_input_read_u32(
                      thread,
                      (uintptr_t)values + (uintptr_t)axis * sizeof(uint32_t),
                      before))
        return 0;
    return 1;
}

static int owner_input_scan_axis_records(owner_input_probe *probe,
                                         pid_t thread, uintptr_t input,
                                         const char *phase)
{
    uint64_t begin;
    uint64_t count;
    uint32_t hashes[2] = {
        owner_input_fnv1a("Axis1"), owner_input_fnv1a("Axis2"),
    };
    unsigned found = 0;

    if (!owner_input_read_u64(thread, input + 48u, &begin) ||
        !owner_input_read_u64(thread, input + 64u, &count) || !begin ||
        count > OWNER_INPUT_MAX_AXIS_RECORDS)
        return 0;
    for (uint64_t index = 0; index < count; ++index) {
        uintptr_t record = (uintptr_t)begin + (uintptr_t)index * 0xb8u;
        uint32_t hash;

        if (!owner_input_read_u32(thread, record + 40u, &hash))
            break;
        for (unsigned axis_name = 0; axis_name < 2; ++axis_name) {
            uint32_t slot;
            uint32_t type;
            uint32_t processed;
            uint32_t raw;
            uint32_t physical_axis;

            if (hash != hashes[axis_name] ||
                !owner_input_read_u32(thread, record + 144u, &slot) ||
                !owner_input_read_u32(thread, record + 148u, &type) ||
                !owner_input_read_u32(thread, record + 152u, &processed) ||
                !owner_input_read_u32(thread, record + 156u, &raw) ||
                !owner_input_read_u32(thread, record + 160u,
                                      &physical_axis))
                continue;
            found |= 1u << axis_name;
            if (axis_name == 0) {
                if (strcmp(phase, "pre") == 0)
                    probe->axis1_pre_raw = raw;
                else
                    probe->axis1_post_raw = raw;
            } else if (strcmp(phase, "pre") == 0) {
                probe->axis2_pre_raw = raw;
            } else {
                probe->axis2_post_raw = raw;
            }
            fprintf(stderr,
                    "owner-input-probe sequence=%lu timestamp_ns=%lu "
                    "tid=%ld site=legacy-axis-record phase=%s axis=Axis%u "
                    "record_index=%lu record=0x%lx hash=0x%08x type=%u "
                    "slot=%u physical_axis=%u processed_bits=0x%08x "
                    "raw_bits=0x%08x\n",
                    (unsigned long)++probe->sequence,
                    (unsigned long)owner_input_monotonic_nanos(),
                    (long)thread, phase, axis_name + 1u,
                    (unsigned long)index, (unsigned long)record, hash, type,
                    slot, physical_axis, processed, raw);
        }
    }
    return found == 3u;
}

static int owner_input_source_dynamic_breakpoints(owner_input_probe *probe,
                                                  pid_t thread, int enable)
{
    static const enum owner_input_site sites[] = {
        OWNER_INPUT_SOURCE_RESOLVER_RESULT,
        OWNER_INPUT_SOURCE_STATUS_RESULT,
        OWNER_INPUT_SOURCE_VALIDATION_RESULT,
        OWNER_INPUT_SOURCE_VCALL,
        OWNER_INPUT_SOURCE_FINAL_STATUS,
        OWNER_INPUT_SOURCE_GETTER_RETURN,
    };

    for (size_t index = 0; index < sizeof(sites) / sizeof(sites[0]);
         ++index) {
        if (owner_input_set_breakpoint(probe, thread, sites[index], enable) !=
            0)
            return -1;
    }
    return 0;
}

static int owner_input_source_selector_detail_site(enum owner_input_site site)
{
    switch (site) {
    case OWNER_INPUT_SOURCE_SELECTOR_FIRST:
    case OWNER_INPUT_SOURCE_SELECTOR_FALLBACK:
    case OWNER_INPUT_SOURCE_GETTER_FIRST:
    case OWNER_INPUT_SOURCE_GETTER_SECOND:
    case OWNER_INPUT_SOURCE_GETTER_TAIL_FIRST:
    case OWNER_INPUT_SOURCE_GETTER_TAIL_SECOND:
    case OWNER_INPUT_SOURCE_SELECTOR_RETURN:
    case OWNER_INPUT_SOURCE_CALL_ARGUMENT:
        return 1;
    default:
        return 0;
    }
}

static int owner_input_source_selector_detail_breakpoints(
    owner_input_probe *probe, pid_t thread, int enable)
{
    static const enum owner_input_site sites[] = {
        OWNER_INPUT_SOURCE_SELECTOR_FIRST,
        OWNER_INPUT_SOURCE_SELECTOR_FALLBACK,
        OWNER_INPUT_SOURCE_GETTER_FIRST,
        OWNER_INPUT_SOURCE_GETTER_SECOND,
        OWNER_INPUT_SOURCE_GETTER_TAIL_FIRST,
        OWNER_INPUT_SOURCE_GETTER_TAIL_SECOND,
        OWNER_INPUT_SOURCE_SELECTOR_RETURN,
        OWNER_INPUT_SOURCE_CALL_ARGUMENT,
    };

    for (size_t index = 0; index < sizeof(sites) / sizeof(sites[0]);
         ++index) {
        if (owner_input_set_breakpoint(probe, thread, sites[index], enable) !=
            0)
            return -1;
    }
    return 0;
}

static int owner_input_source_read_record(
    pid_t thread, uintptr_t record, uintptr_t *first_handle,
    uintptr_t *first_inner, uintptr_t *second_handle,
    uintptr_t *second_inner, uint32_t *record_tag)
{
    uint64_t first = 0;
    uint64_t second = 0;
    uint64_t inner = 0;

    if (first_handle)
        *first_handle = 0;
    if (first_inner)
        *first_inner = 0;
    if (second_handle)
        *second_handle = 0;
    if (second_inner)
        *second_inner = 0;
    if (record_tag)
        *record_tag = 0;
    if (!record || !owner_input_read_u64(thread, record, &first) ||
        !owner_input_read_u64(thread, record + 8u, &second) ||
        !owner_input_read_u32(thread, record + 16u, record_tag))
        return 0;
    if (first && owner_input_read_u64(thread, (uintptr_t)first, &inner) &&
        first_inner)
        *first_inner = (uintptr_t)inner;
    inner = 0;
    if (second && owner_input_read_u64(thread, (uintptr_t)second, &inner) &&
        second_inner)
        *second_inner = (uintptr_t)inner;
    if (first_handle)
        *first_handle = (uintptr_t)first;
    if (second_handle)
        *second_handle = (uintptr_t)second;
    return 1;
}

static int owner_input_capture_site(owner_input_probe *probe, pid_t thread,
                                    enum owner_input_site site,
                                    const ptrace_aarch64_registers *regs)
{
    owner_input_breakpoint *breakpoint = &owner_input_breakpoints[site];
    owner_input_thread *thread_state = owner_input_thread_state(probe, thread);

    if (!thread_state)
        return -1;
    if (owner_input_source_selector_detail_site(site) &&
        probe->source_selector_target_tid > 0 &&
        probe->source_selector_target_tid != thread) {
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=%s target-tid=%ld target-detail-skip=1\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                owner_input_breakpoints[site].name,
                (long)probe->source_selector_target_tid);
        return 0;
    }
    ++breakpoint->hits;
    if (breakpoint->hits >= breakpoint->cap)
        breakpoint->enabled = 0;

    switch (site) {
    case OWNER_INPUT_EVENT:
        thread_state->event_sequence = ++probe->event_sequence;
        (void)owner_input_scan_outer_table(
            probe, thread, (uintptr_t)regs->regs[0],
            thread_state->event_sequence);
        break;
    case OWNER_INPUT_SOURCE_LOOKUP:
        owner_input_scan_source_map(probe, thread, regs,
                                    thread_state->event_sequence);
        break;
    case OWNER_INPUT_METADATA_ENTRY: {
        uint32_t device_id = (uint32_t)regs->regs[0];
        uintptr_t record = 0;
        uint32_t table_count = 0;
        uint64_t call_sequence = ++probe->sequence;
        int found = owner_input_scan_metadata(
            probe, thread, device_id, &record, &table_count);

        if (dfu_owner_probe_metadata_push(
                thread_state, device_id, (uintptr_t)regs->regs[30],
                call_sequence) != 0) {
            fprintf(stderr,
                    "owner-input-probe sequence=%lu timestamp_ns=%lu "
                    "tid=%ld site=device-metadata-entry "
                    "metadata-depth-overflow=1\n",
                    (unsigned long)call_sequence,
                    (unsigned long)owner_input_monotonic_nanos(),
                    (long)thread);
            return -1;
        }
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=device-metadata-entry device_id=%u pre_lookup=%s "
                "pre_record=0x%lx table_count=%u caller_rva=0x%lx "
                "metadata_depth=%lu\n",
                (unsigned long)call_sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                device_id, found ? "hit" : "miss",
                (unsigned long)record, table_count,
                regs->regs[30] >= probe->load_bias
                    ? regs->regs[30] - probe->load_bias
                    : 0ul,
                (unsigned long)thread_state->metadata_depth);
        break;
    }
    case OWNER_INPUT_METADATA_RETURN: {
        dfu_owner_probe_metadata_frame frame = { 0 };
        uintptr_t record = (uintptr_t)regs->regs[0];
        uint32_t device_id = UINT32_MAX;
        uint32_t slot = UINT32_MAX;
        uint64_t record_sequence = 0;
        unsigned char lifecycle_112 = 0;
        unsigned char lifecycle_113 = 0;
        unsigned char lifecycle_114 = 0;
        unsigned char pending = 0;
        int paired = dfu_owner_probe_metadata_pop(thread_state, &frame);
        int readable = owner_input_read_metadata_record(
            thread, record, &device_id, &slot, &lifecycle_112,
            &lifecycle_113, &lifecycle_114, &record_sequence, &pending);
        int slot_valid = readable && slot >= 1u && slot <= 17u;

        if (paired && readable && frame.device_id == 1u && device_id == 1u)
            probe->metadata_seen = 1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=device-metadata-return paired=%d entry_sequence=%lu "
                "entry_device_id=%u return_record=0x%lx readable=%d "
                "record_device_id=%u slot=%u slot_valid=%d "
                "lifecycle112=%u lifecycle113=%u lifecycle114=%u "
                "record_sequence=%lu pending=%u caller_rva=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                paired, (unsigned long)frame.sequence, frame.device_id,
                (unsigned long)record, readable, device_id, slot,
                slot_valid, (unsigned)lifecycle_112,
                (unsigned)lifecycle_113, (unsigned)lifecycle_114,
                (unsigned long)record_sequence, (unsigned)pending,
                frame.caller >= probe->load_bias
                    ? frame.caller - probe->load_bias
                    : 0ul);
        break;
    }
    case OWNER_INPUT_LEGACY_EVENT:
        thread_state->legacy_event_sequence =
            ++probe->legacy_event_sequence;
        thread_state->last_source = (uint32_t)regs->regs[2];
        probe->legacy_event_seen = 1;
        if (probe->source_selector_target_tid > 0 &&
            probe->source_selector_target_tid == thread)
            probe->source_selector_target_legacy_seen = 1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-event-entry legacy_event_sequence=%lu "
                "key_event=0x%lx motion_event=0x%lx source=0x%08x "
                "source_joystick_bit=%d selector_target_tid_match=%d "
                "caller_rva=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                regs->regs[0], regs->regs[1], thread_state->last_source,
                (thread_state->last_source & 0x10u) != 0,
                probe->source_selector_target_tid > 0 &&
                        probe->source_selector_target_tid == thread,
                regs->regs[30] >= probe->load_bias
                    ? regs->regs[30] - probe->load_bias
                    : 0ul);
        break;
    case OWNER_INPUT_MOTION_BRANCH:
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-motion-branch legacy_event_sequence=%lu "
                "motion_event=0x%lx source=0x%08x "
                "source_joystick_bit=%d\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                regs->regs[20], (uint32_t)regs->regs[19],
                ((uint32_t)regs->regs[19] & 0x10u) != 0);
        break;
    case OWNER_INPUT_MOTION_DEVICE:
        thread_state->last_motion_device_id = (uint32_t)regs->regs[0];
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-motion-device legacy_event_sequence=%lu "
                "device_id=%u motion_event=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                thread_state->last_motion_device_id, regs->regs[20]);
        break;
    case OWNER_INPUT_POINTER_COUNT: {
        uint32_t record_device = UINT32_MAX;
        uint32_t slot = UINT32_MAX;

        (void)owner_input_read_u32(
            thread, (uintptr_t)regs->regs[21], &record_device);
        (void)owner_input_read_u32(
            thread, (uintptr_t)regs->regs[21] + 4u, &slot);
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-pointer-count legacy_event_sequence=%lu "
                "pointer_count=%u record=0x%lx record_device_id=%u "
                "slot=%u pass=%d\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                (uint32_t)regs->regs[0], regs->regs[21], record_device,
                slot, (uint32_t)regs->regs[0] >= 1u);
        break;
    }
    case OWNER_INPUT_TOOL_TYPE:
        thread_state->last_tool_type = (uint32_t)regs->regs[0];
        (void)owner_input_read_u32(
            thread, (uintptr_t)regs->sp + 40u,
            &thread_state->range_pointer_index);
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-tool-type legacy_event_sequence=%lu "
                "tool_type=%u source=0x%08x pointer_index=%u\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                thread_state->last_tool_type, (uint32_t)regs->regs[19],
                thread_state->range_pointer_index);
        break;
    case OWNER_INPUT_TOOL_SOURCE_GATE:
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-tool-source-gate legacy_event_sequence=%lu "
                "result=%u pass=%d tool_type=%u source=0x%08x "
                "record=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                (uint32_t)regs->regs[0], (uint32_t)regs->regs[0] != 0,
                thread_state->last_tool_type, (uint32_t)regs->regs[19],
                regs->regs[21]);
        break;
    case OWNER_INPUT_RANGE_PRE: {
        uintptr_t node = (uintptr_t)regs->regs[26];
        uint32_t internal_axis = UINT32_MAX;
        uint32_t android_axis = UINT32_MAX;
        uint32_t pointer_index = UINT32_MAX;
        int readable =
            owner_input_read_u32(thread, node + 28u, &internal_axis) &&
            owner_input_read_u32(thread, node + 32u, &android_axis) &&
            owner_input_read_u32(thread, (uintptr_t)regs->sp + 40u,
                                 &pointer_index);

        thread_state->range_node = node;
        thread_state->range_internal_axis = internal_axis;
        thread_state->range_android_axis = android_axis;
        thread_state->range_pointer_index = pointer_index;
        thread_state->range_valid = readable;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-range-pre legacy_event_sequence=%lu "
                "record=0x%lx node=0x%lx readable=%d android_axis=%u "
                "internal_axis=%u pointer_index=%u\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                regs->regs[21], (unsigned long)node, readable, android_axis,
                internal_axis, pointer_index);
        break;
    }
    case OWNER_INPUT_RANGE_VALUE: {
        uint32_t value = 0;
        int value_read = owner_input_get_s0_bits(thread, &value) == 0;
        int same_node = thread_state->range_valid &&
                        thread_state->range_node ==
                            (uintptr_t)regs->regs[26];

        if (same_node && thread_state->range_android_axis == 0u &&
            (value & UINT32_C(0x7fffffff)) != 0)
            probe->range_x_seen = 1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-range-value legacy_event_sequence=%lu "
                "record=0x%lx node=0x%lx correlated=%d "
                "android_axis=%u internal_axis=%u pointer_index=%u "
                "value_read=%d value_bits=0x%08x\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                regs->regs[21], regs->regs[26], same_node,
                thread_state->range_android_axis,
                thread_state->range_internal_axis,
                thread_state->range_pointer_index, value_read, value);
        break;
    }
    case OWNER_INPUT_AXIS_UPDATE: {
        uintptr_t entry = (uintptr_t)regs->regs[0];
        uint32_t device_id = UINT32_MAX;
        uint32_t slot = UINT32_MAX;
        uint32_t value = 0;
        uint32_t axis = (uint32_t)regs->regs[1];
        uint64_t record_sequence = 0;
        unsigned char lifecycle_112 = 0;
        unsigned char lifecycle_113 = 0;
        unsigned char lifecycle_114 = 0;
        unsigned char pending = 0;
        uintptr_t caller_rva = regs->regs[30] >= probe->load_bias
                                   ? regs->regs[30] - probe->load_bias
                                   : 0u;
        int readable = owner_input_read_metadata_record(
            thread, entry, &device_id, &slot, &lifecycle_112,
            &lifecycle_113, &lifecycle_114, &record_sequence, &pending);
        int value_read = owner_input_get_s0_bits(thread, &value) == 0;

        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=event-axis-update legacy_event_sequence=%lu "
                "entry=0x%lx readable=%d device_id=%u slot=%u axis=%u "
                "value_read=%d value_bits=0x%08x caller_rva=0x%lx "
                "lifecycle112=%u lifecycle113=%u lifecycle114=%u "
                "record_sequence=%lu pending=%u\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                (unsigned long)entry, readable, device_id, slot, axis,
                value_read, value, (unsigned long)caller_rva,
                (unsigned)lifecycle_112, (unsigned)lifecycle_113,
                (unsigned)lifecycle_114, (unsigned long)record_sequence,
                (unsigned)pending);
        if (readable && value_read && device_id == 1u &&
            caller_rva == UINT64_C(0x644158)) {
            probe->axis_update_seen = 1;
            thread_state->expected_axis = (int)axis;
            thread_state->expected_slot = (int)slot;
            thread_state->expected_value = value;
            thread_state->expected_record = entry;
            if (owner_input_set_breakpoint(
                    probe, thread, OWNER_INPUT_SOURCE_WRITE, 1) != 0 ||
                owner_input_set_breakpoint(
                    probe, thread, OWNER_INPUT_SOURCE_POST, 1) != 0)
                return -1;
        }
        break;
    }
    case OWNER_INPUT_SOURCE_WRITE: {
        uint32_t value;
        int slot = (int)(uint32_t)regs->regs[1];
        int axis = (int)(uint32_t)regs->regs[2];
        uintptr_t input = (uintptr_t)regs->regs[0];
        uintptr_t address = 0;
        uint32_t before = 0;
        uint64_t slot_count = 0;
        uint32_t axis_count = 0;
        int bounds;

        if (owner_input_get_s0_bits(thread, &value) != 0 ||
            slot != thread_state->expected_slot ||
            axis != thread_state->expected_axis ||
            value != thread_state->expected_value)
            break;
        bounds = owner_input_source_location(
            thread, input, slot, axis, &address, &before, &slot_count,
            &axis_count);
        if (bounds)
            probe->source_write_seen = 1;
        thread_state->expected_input = input;
        thread_state->source_address = address;
        thread_state->source_before = before;
        thread_state->source_valid = bounds;
        breakpoint->enabled = 0;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-source-write legacy_event_sequence=%lu input=0x%lx "
                "record=0x%lx slot=%d axis=%d value_bits=0x%08x "
                "caller_rva=0x%lx bounds=%s "
                "slot_count=%lu axis_count=%u address=0x%lx "
                "before_bits=0x%08x\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                (unsigned long)input,
                (unsigned long)thread_state->expected_record,
                slot, axis, value,
                regs->regs[30] >= probe->load_bias
                    ? regs->regs[30] - probe->load_bias
                    : 0ul,
                bounds ? "pass" : "fail", (unsigned long)slot_count,
                axis_count, (unsigned long)address, before);
        break;
    }
    case OWNER_INPUT_SOURCE_POST: {
        uint32_t after = 0;
        int read_after = thread_state->source_valid &&
                         owner_input_read_u32(
                             thread, thread_state->source_address, &after);

        if (read_after && after == thread_state->expected_value)
            probe->source_changed = 1;
        breakpoint->enabled = 0;
        if (owner_input_set_breakpoint(
                probe, thread, OWNER_INPUT_SOURCE_WRITE, 0) != 0)
            return -1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-source-write-post legacy_event_sequence=%lu "
                "address=0x%lx before_bits=0x%08x after_bits=0x%08x "
                "expected_bits=0x%08x write=%s\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->legacy_event_sequence,
                (unsigned long)thread_state->source_address,
                thread_state->source_before, after,
                thread_state->expected_value,
                read_after && after == thread_state->expected_value
                    ? "qualified" : "not-qualified");
        if (thread_state->source_valid &&
            owner_input_set_breakpoint(
                probe, thread, OWNER_INPUT_FRAME_REFRESH, 1) != 0)
            return -1;
        break;
    }
    case OWNER_INPUT_FRAME_REFRESH: {
        uintptr_t input = (uintptr_t)regs->regs[0];
        uint32_t source = 0;

        if (input != thread_state->expected_input)
            break;
        if (thread_state->source_valid)
            (void)owner_input_read_u32(
                thread, thread_state->source_address, &source);
        probe->frame_pre_seen =
            owner_input_scan_axis_records(probe, thread, input, "pre");
        breakpoint->enabled = 0;
        if (owner_input_set_breakpoint(
                probe, thread, OWNER_INPUT_FRAME_POST, 1) != 0)
            return -1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-frame-refresh phase=pre input=0x%lx "
                "source_bits=0x%08x axis_records=%s\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)input, source,
                probe->frame_pre_seen ? "qualified" : "missing");
        break;
    }
    case OWNER_INPUT_FRAME_POST: {
        uintptr_t input = (uintptr_t)regs->regs[19];
        uint32_t source = 0;

        if (thread_state->source_valid)
            (void)owner_input_read_u32(
                thread, thread_state->source_address, &source);
        probe->frame_post_seen =
            owner_input_scan_axis_records(probe, thread, input, "post");
        breakpoint->enabled = 0;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=legacy-frame-refresh phase=post input=0x%lx "
                "source_bits=0x%08x axis_records=%s\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)input, source,
                probe->frame_post_seen ? "qualified" : "missing");
        break;
    }
    case OWNER_INPUT_SOURCE_SELECTOR_ENTRY: {
        uintptr_t record = (uintptr_t)regs->regs[0];
        uintptr_t first_handle = 0;
        uintptr_t first_inner = 0;
        uintptr_t second_handle = 0;
        uintptr_t second_inner = 0;
        uint32_t record_tag = 0;
        uintptr_t return_rva = regs->regs[30] >= probe->load_bias
                                   ? regs->regs[30] - probe->load_bias
                                   : 0u;
        uintptr_t call_site_rva = return_rva >= 4u ? return_rva - 4u : 0u;
        int readable = owner_input_source_read_record(
            thread, record, &first_handle, &first_inner, &second_handle,
            &second_inner, &record_tag);

        if (return_rva != OWNER_INPUT_SOURCE_SELECTOR_TARGET_RETURN_RVA ||
            (probe->source_selector_target_tid > 0 &&
             probe->source_selector_target_tid != thread)) {
            probe->source_selector_unrelated_seen = 1;
            thread_state->source_selector_pending = 0;
            thread_state->source_selector_branch = 0;
            thread_state->source_getter_kind = 0;
            fprintf(stderr,
                    "owner-input-probe sequence=%lu timestamp_ns=%lu "
                    "tid=%ld site=source-selector-skip target=0 "
                    "record=0x%lx readable=%d caller_rva=0x%lx "
                    "return_rva=0x%lx target_call_rva=0x%lx target_tid=%ld\n",
                    (unsigned long)++probe->sequence,
                    (unsigned long)owner_input_monotonic_nanos(),
                    (long)thread, (unsigned long)record, readable,
                    (unsigned long)call_site_rva, (unsigned long)return_rva,
                    (unsigned long)OWNER_INPUT_SOURCE_SELECTOR_TARGET_CALL_RVA,
                    (long)probe->source_selector_target_tid);
            break;
        }

        if (probe->source_selector_target_tid == 0)
            probe->source_selector_target_tid = thread;
        probe->source_selector_target_seen = 1;
        if (owner_input_source_selector_detail_breakpoints(probe, thread, 1) !=
            0)
            return -1;

        thread_state->source_selector_sequence = ++probe->sequence;
        thread_state->source_selector_pending = 1;
        thread_state->source_selector_branch = 0;
        thread_state->source_getter_kind = 0;
        thread_state->source_getter_tail_seen = 0;
        thread_state->source_selector_record = record;
        thread_state->source_selector_first_handle = first_handle;
        thread_state->source_selector_first_inner = first_inner;
        thread_state->source_selector_second_handle = second_handle;
        thread_state->source_selector_second_inner = second_inner;
        thread_state->source_selector_record_tag = record_tag;
        thread_state->source_getter_receiver = 0;
        thread_state->source_getter_method_id = 0;
        probe->source_selector_entry_seen = 1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=source-selector-target-entry target=1 "
                "selector_sequence=%lu target_call_rva=0x%lx "
                "target_return_rva=0x%lx target_tid=%ld "
                "record=0x%lx readable=%d first_handle=0x%lx "
                "first_inner=0x%lx second_handle=0x%lx "
                "second_inner=0x%lx record_tag=0x%08x\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->source_selector_sequence,
                (unsigned long)call_site_rva, (unsigned long)return_rva,
                (long)probe->source_selector_target_tid,
                (unsigned long)record, readable, (unsigned long)first_handle,
                (unsigned long)first_inner, (unsigned long)second_handle,
                (unsigned long)second_inner, record_tag);
        break;
    }
    case OWNER_INPUT_SOURCE_SELECTOR_FIRST:
        thread_state->source_selector_branch = 1;
        probe->source_selector_first_seen = 1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=source-selector-branch selector_sequence=%lu "
                "branch=first getter_rva=0xd47100 record=0x%lx "
                "first_handle=0x%lx first_inner=0x%lx second_handle=0x%lx "
                "second_inner=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->source_selector_sequence,
                (unsigned long)thread_state->source_selector_record,
                (unsigned long)thread_state->source_selector_first_handle,
                (unsigned long)thread_state->source_selector_first_inner,
                (unsigned long)thread_state->source_selector_second_handle,
                (unsigned long)thread_state->source_selector_second_inner);
        break;
    case OWNER_INPUT_SOURCE_SELECTOR_FALLBACK:
        thread_state->source_selector_branch = 2;
        probe->source_selector_fallback_seen = 1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=source-selector-branch selector_sequence=%lu "
                "branch=fallback getter_rva=0xd484d0 record=0x%lx "
                "first_handle=0x%lx first_inner=0x%lx second_handle=0x%lx "
                "second_inner=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->source_selector_sequence,
                (unsigned long)thread_state->source_selector_record,
                (unsigned long)thread_state->source_selector_first_handle,
                (unsigned long)thread_state->source_selector_first_inner,
                (unsigned long)thread_state->source_selector_second_handle,
                (unsigned long)thread_state->source_selector_second_inner);
        break;
    case OWNER_INPUT_SOURCE_GETTER_FIRST:
    case OWNER_INPUT_SOURCE_GETTER_SECOND: {
        int kind = site == OWNER_INPUT_SOURCE_GETTER_FIRST ? 1 : 2;
        uintptr_t wrapper = (uintptr_t)regs->regs[0];
        uintptr_t inner = 0;

        if (wrapper)
            (void)owner_input_read_u64(thread, wrapper, &inner);
        thread_state->source_getter_kind = kind;
        thread_state->source_getter_tail_seen = 0;
        thread_state->source_getter_receiver = 0;
        thread_state->source_getter_method_id = 0;
        if (kind == 1)
            probe->source_getter_first_seen = 1;
        else
            probe->source_getter_second_seen = 1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=source-getter-entry selector_sequence=%lu "
                "getter=%s getter_rva=%s arg=0x%lx wrapper=0x%lx "
                "receiver=0x%lx branch=%s\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->source_selector_sequence,
                kind == 1 ? "first" : "fallback",
                kind == 1 ? "0xd47100" : "0xd484d0",
                (unsigned long)regs->regs[0], (unsigned long)wrapper,
                (unsigned long)inner,
                thread_state->source_selector_branch == 1
                    ? "first"
                    : thread_state->source_selector_branch == 2
                        ? "fallback"
                        : "unknown");
        break;
    }
    case OWNER_INPUT_SOURCE_GETTER_TAIL_FIRST:
    case OWNER_INPUT_SOURCE_GETTER_TAIL_SECOND: {
        int kind = site == OWNER_INPUT_SOURCE_GETTER_TAIL_FIRST ? 1 : 2;
        uintptr_t method_id = 0;
        uintptr_t method_address = probe->load_bias + UINT64_C(0x11e6000) +
                                   (kind == 1 ? UINT64_C(1256)
                                               : UINT64_C(1736));
        int correlated = thread_state->source_selector_pending &&
                         thread_state->source_getter_kind == kind;

        (void)owner_input_read_u64(thread, method_address, &method_id);
        if (correlated) {
            thread_state->source_getter_tail_seen = 1;
            thread_state->source_getter_receiver = (uintptr_t)regs->regs[0];
            thread_state->source_getter_method_id = method_id;
            probe->source_getter_tail_seen = 1;
            if (owner_input_source_dynamic_breakpoints(probe, thread, 1) !=
                0)
                return -1;
        }
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=source-getter-tail selector_sequence=%lu "
                "getter=%s correlated=%d receiver=0x%lx method_id=0x%lx "
                "method_cache=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->source_selector_sequence,
                kind == 1 ? "first" : "fallback", correlated,
                (unsigned long)regs->regs[0], (unsigned long)method_id,
                (unsigned long)method_address);
        break;
    }
    case OWNER_INPUT_SOURCE_SELECTOR_RETURN: {
        uintptr_t record = (uintptr_t)regs->regs[21];
        uintptr_t first_handle = 0;
        uintptr_t first_inner = 0;
        uintptr_t second_handle = 0;
        uintptr_t second_inner = 0;
        uint32_t record_tag = 0;
        int readable = owner_input_source_read_record(
            thread, record, &first_handle, &first_inner, &second_handle,
            &second_inner, &record_tag);

        probe->source_selector_return_seen = 1;
        if (owner_input_source_selector_detail_breakpoints(probe, thread, 0) !=
            0)
            return -1;
        (void)owner_input_source_dynamic_breakpoints(probe, thread, 0);
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=source-selector-return selector_sequence=%lu "
                "return_w0=%u return_x0=0x%lx record=0x%lx readable=%d "
                "first_handle=0x%lx first_inner=0x%lx second_handle=0x%lx "
                "second_inner=0x%lx record_tag=0x%08x branch=%s\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->source_selector_sequence,
                (uint32_t)regs->regs[0], (unsigned long)regs->regs[0],
                (unsigned long)record, readable, (unsigned long)first_handle,
                (unsigned long)first_inner, (unsigned long)second_handle,
                (unsigned long)second_inner, record_tag,
                thread_state->source_selector_branch == 1
                    ? "first"
                    : thread_state->source_selector_branch == 2
                        ? "fallback"
                        : "unknown");
        thread_state->source_selector_pending = 0;
        thread_state->source_getter_kind = 0;
        break;
    }
    case OWNER_INPUT_SOURCE_CALL_ARGUMENT:
        probe->source_selector_call_argument_seen = 1;
        fprintf(stderr,
                "owner-input-probe sequence=%lu timestamp_ns=%lu tid=%ld "
                "site=source-selector-call-argument "
                "selector_sequence=%lu record=0x%lx motion_record=0x%lx "
                "w2_before=0x%08x w22=0x%08x caller_rva=0x%lx\n",
                (unsigned long)++probe->sequence,
                (unsigned long)owner_input_monotonic_nanos(), (long)thread,
                (unsigned long)thread_state->source_selector_sequence,
                regs->regs[0], regs->regs[1], (uint32_t)regs->regs[2],
                (uint32_t)regs->regs[22],
                regs->regs[30] >= probe->load_bias
                    ? regs->regs[30] - probe->load_bias
                    : 0ul);
        break;
    case OWNER_INPUT_SOURCE_RESOLVER_RESULT:
        if (thread_state->source_getter_tail_seen)
            fprintf(stderr,
                    "owner-input-probe sequence=%lu timestamp_ns=%lu "
                    "tid=%ld site=source-getter-resolver-result "
                    "selector_sequence=%lu resolver=0x%lx getter=%s\n",
                    (unsigned long)++probe->sequence,
                    (unsigned long)owner_input_monotonic_nanos(),
                    (long)thread,
                    (unsigned long)thread_state->source_selector_sequence,
                    (unsigned long)regs->regs[0],
                    thread_state->source_getter_kind == 1 ? "first"
                                                           : "fallback");
        break;
    case OWNER_INPUT_SOURCE_STATUS_RESULT:
    case OWNER_INPUT_SOURCE_VALIDATION_RESULT:
    case OWNER_INPUT_SOURCE_FINAL_STATUS:
        if (thread_state->source_getter_tail_seen)
            fprintf(stderr,
                    "owner-input-probe sequence=%lu timestamp_ns=%lu "
                    "tid=%ld site=%s selector_sequence=%lu w0=0x%08x "
                    "getter=%s\n",
                    (unsigned long)++probe->sequence,
                    (unsigned long)owner_input_monotonic_nanos(),
                    (long)thread,
                    site == OWNER_INPUT_SOURCE_STATUS_RESULT
                        ? "source-getter-status-result"
                        : site == OWNER_INPUT_SOURCE_VALIDATION_RESULT
                            ? "source-getter-validation-result"
                            : "source-getter-final-status",
                    (unsigned long)thread_state->source_selector_sequence,
                    (uint32_t)regs->regs[0],
                    thread_state->source_getter_kind == 1 ? "first"
                                                           : "fallback");
        break;
    case OWNER_INPUT_SOURCE_VCALL:
        if (thread_state->source_getter_tail_seen) {
            probe->source_generic_vcall_seen = 1;
            fprintf(stderr,
                    "owner-input-probe sequence=%lu timestamp_ns=%lu "
                    "tid=%ld site=source-getter-vcall selector_sequence=%lu "
                    "adapter=0x%lx receiver=0x%lx method_id=0x%lx "
                    "getter=%s\n",
                    (unsigned long)++probe->sequence,
                    (unsigned long)owner_input_monotonic_nanos(),
                    (long)thread,
                    (unsigned long)thread_state->source_selector_sequence,
                    regs->regs[0], regs->regs[1], regs->regs[2],
                    thread_state->source_getter_kind == 1 ? "first"
                                                           : "fallback");
        }
        break;
    case OWNER_INPUT_SOURCE_GETTER_RETURN:
        if (thread_state->source_getter_tail_seen) {
            probe->source_getter_return_seen = 1;
            fprintf(stderr,
                    "owner-input-probe sequence=%lu timestamp_ns=%lu "
                    "tid=%ld site=source-getter-return "
                    "selector_sequence=%lu getter=%s return_w0=0x%08x "
                    "return_x0=0x%lx receiver=0x%lx method_id=0x%lx\n",
                    (unsigned long)++probe->sequence,
                    (unsigned long)owner_input_monotonic_nanos(),
                    (long)thread,
                    (unsigned long)thread_state->source_selector_sequence,
                    thread_state->source_getter_kind == 1 ? "first"
                                                           : "fallback",
                    (uint32_t)regs->regs[0], regs->regs[0],
                    (unsigned long)thread_state->source_getter_receiver,
                    (unsigned long)thread_state->source_getter_method_id);
            if (owner_input_source_dynamic_breakpoints(probe, thread, 0) !=
                0)
                return -1;
        }
        break;
    default:
        return -1;
    }
    return 0;
}

static int owner_input_arm(owner_input_probe *probe, pid_t thread)
{
    if (!probe || owner_input_find_module(
                      thread, probe->module_path,
                      sizeof(probe->module_path), &probe->load_bias) != 0) {
        fprintf(stderr,
                "owner-input-probe arm=FAIL reason=libunity-build-id-or-map\n");
        return -1;
    }
    probe->sync_seen = 1;
    for (int site = 0; site < OWNER_INPUT_SITE_COUNT; ++site) {
        owner_input_breakpoint *breakpoint = &owner_input_breakpoints[site];
        uint32_t instruction = 0;
        uintptr_t address = probe->load_bias + breakpoint->rva;

        if (owner_input_read_instruction(thread, address, &instruction) != 0 ||
            instruction != breakpoint->guard) {
            fprintf(stderr,
                    "owner-input-probe arm=FAIL reason=instruction-guard "
                    "site=%s rva=0x%lx expected=0x%08x actual=0x%08x\n",
                    breakpoint->name, (unsigned long)breakpoint->rva,
                    breakpoint->guard, instruction);
            return -1;
        }
    }
    for (int site = 0; site < OWNER_INPUT_SITE_COUNT; ++site) {
        owner_input_breakpoint *breakpoint = &owner_input_breakpoints[site];
        if (!breakpoint->initial)
            continue;
        breakpoint->enabled = 1;
        if (owner_input_set_breakpoint(
                probe, thread, (enum owner_input_site)site, 1) != 0) {
            fprintf(stderr,
                    "owner-input-probe arm=FAIL reason=breakpoint-install "
                    "site=%s rva=0x%lx\n",
                    breakpoint->name, (unsigned long)breakpoint->rva);
            if (owner_input_restore_all_breakpoints(probe, thread) == 0)
                fprintf(stderr,
                        "owner-input-probe breakpoint-restoration=PASS "
                        "reason=arm-failure\n");
            return -1;
        }
    }
    probe->armed = 1;
    fprintf(stderr,
            "owner-input-probe arm=PASS build_id=%s module=%s "
            "load_bias=0x%lx initial_breakpoints=14 dynamic_breakpoints=10 "
            "mode=ptrace-single-step read_only=1\n",
            OWNER_INPUT_BUILD_ID, probe->module_path,
            (unsigned long)probe->load_bias);
    fflush(stderr);
    return 0;
}

static int owner_input_handle_trap(owner_input_probe *probe, pid_t thread)
{
    ptrace_aarch64_registers registers;
    owner_input_thread *thread_state;

    if (!probe || !probe->armed)
        return 0;
    if (owner_input_get_registers(thread, &registers) != 0)
        return -1;
    thread_state = dfu_owner_probe_thread_get(
        &probe->thread_table, (int64_t)thread, 0);
    if (thread_state && thread_state->stepping_site >= 0) {
        enum owner_input_site site =
            (enum owner_input_site)thread_state->stepping_site;
        owner_input_breakpoint *breakpoint = &owner_input_breakpoints[site];
        siginfo_t information;
        int information_ok =
            ptrace(PTRACE_GETSIGINFO, thread, NULL, &information) == 0;
        uintptr_t expected_pc = thread_state->step_expected_pc;
        dfu_owner_input_step_result step_result =
            dfu_owner_input_step_classify(
                1, thread_state->tid, (int64_t)thread, information_ok,
                information_ok ? information.si_code : 0, registers.pc,
                expected_pc);

        thread_state->stepping_site = -1;
        thread_state->step_expected_pc = 0u;
        if (step_result != DFU_OWNER_INPUT_STEP_ACCEPT_TRACE &&
            step_result != DFU_OWNER_INPUT_STEP_ACCEPT_HWBKPT) {
            fprintf(stderr,
                    "owner-input-probe step-stop=REJECT tid=%ld site=%s "
                    "siginfo=%s si_code=%d pc=0x%lx expected_pc=0x%lx\n",
                    (long)thread, breakpoint->name,
                    information_ok ? "available" : "unavailable",
                    information_ok ? information.si_code : 0,
                    (unsigned long)registers.pc,
                    (unsigned long)expected_pc);
            return owner_input_disable_at_trap(
                probe, thread, &registers,
                step_result == DFU_OWNER_INPUT_STEP_REJECT_SIGINFO
                    ? "single-step-siginfo"
                : step_result == DFU_OWNER_INPUT_STEP_REJECT_PC
                    ? "single-step-pc-mismatch"
                    : step_result == DFU_OWNER_INPUT_STEP_REJECT_TID
                        ? "single-step-tid-mismatch"
                        : "unrelated-sigtrap-during-step",
                0, step_result == DFU_OWNER_INPUT_STEP_REJECT_CODE
                       ? SIGTRAP : 0);
        }
        if (step_result == DFU_OWNER_INPUT_STEP_ACCEPT_HWBKPT) {
            fprintf(stderr,
                    "owner-input-probe step-stop=ACCEPT tid=%ld site=%s "
                    "si_code=%d classification=target-single-step "
                    "pc=0x%lx expected_pc=0x%lx\n",
                    (long)thread, breakpoint->name, information.si_code,
                    (unsigned long)registers.pc,
                    (unsigned long)expected_pc);
        }
        if (breakpoint->enabled &&
            owner_input_set_breakpoint(probe, thread, site, 1) != 0)
            return owner_input_disable_at_trap(
                probe, thread, &registers, "single-step-rearm", 0, 0);
        if (ptrace(PTRACE_CONT, thread, NULL, NULL) != 0)
            return -1;
        return 1;
    }
    for (int site = 0; site < OWNER_INPUT_SITE_COUNT; ++site) {
        owner_input_breakpoint *breakpoint = &owner_input_breakpoints[site];
        uintptr_t address = probe->load_bias + breakpoint->rva;

        if (!breakpoint->installed ||
            (registers.pc != address && registers.pc != address + 4u))
            continue;
        thread_state = owner_input_thread_state(probe, thread);
        if (!thread_state)
            return owner_input_disable_at_trap(
                probe, thread, &registers, "thread-state-capacity", 1, 0);
        if (owner_input_write_instruction(thread, address,
                                          breakpoint->guard) != 0)
            return -1;
        breakpoint->installed = 0;
        if (registers.pc != address) {
            registers.pc = address;
            if (owner_input_set_registers(thread, &registers) != 0)
                return -1;
        }
        if (owner_input_capture_site(
                probe, thread, (enum owner_input_site)site,
                &registers) != 0)
            return owner_input_disable_at_trap(
                probe, thread, &registers, "site-capture", 0, 0);
        thread_state->stepping_site = site;
        if (site == OWNER_INPUT_METADATA_RETURN) {
            thread_state->step_expected_pc =
                (uintptr_t)registers.regs[30];
        } else if (site == OWNER_INPUT_TOOL_SOURCE_GATE) {
            thread_state->step_expected_pc =
                (uint32_t)registers.regs[0] == 0u
                    ? probe->load_bias + UINT64_C(0x6441a8)
                    : address + 4u;
        } else if (site == OWNER_INPUT_SOURCE_SELECTOR_FIRST) {
            /* +656d7c is an unconditional branch into the first getter;
             * SINGLESTEP therefore stops at the getter entry, not at the
             * sequential +656d80 fallback instruction. */
            thread_state->step_expected_pc =
                probe->load_bias + UINT64_C(0xd47100);
        } else {
            thread_state->step_expected_pc = address + 4u;
        }
        if (ptrace(PTRACE_SINGLESTEP, thread, NULL, NULL) != 0) {
            thread_state->stepping_site = -1;
            thread_state->step_expected_pc = 0u;
            return owner_input_disable_at_trap(
                probe, thread, &registers, "single-step-start", 0, 0);
        }
        return 1;
    }
    /* Once the probe is armed, every SIGTRAP must either belong to an
     * active per-TID step or match one of our guarded breakpoint sites.  Do
     * not silently swallow an unrelated/inactive stop: disable the probe and
     * restore its executable bytes before resuming the guest. */
    fprintf(stderr,
            "owner-input-probe step-stop=REJECT tid=%ld "
            "reason=single-step-inactive-or-unassociated\n",
            (long)thread);
    return owner_input_disable_at_trap(
        probe, thread, &registers, "single-step-inactive-or-unassociated",
        0, 0);
}

static void owner_input_report_summary(const owner_input_probe *probe)
{
    if (!probe || !probe->requested)
        return;
    fprintf(stderr,
            "owner-input-probe-summary requested=1 sync=%d armed=%d "
            "disabled=%d failed=%d restoration_ok=%d "
            "thread_state_capacity_exhausted=%d outer_device1_hit=%d "
            "source_status_seen=%d "
            "source_status=%d metadata_seen=%d axis_update_seen=%d "
            "legacy_event_seen=%d range_x_seen=%d "
            "source_write_seen=%d source_changed=%d frame_pre_seen=%d "
            "frame_post_seen=%d axis1_pre_raw=0x%08x "
            "axis1_post_raw=0x%08x axis2_pre_raw=0x%08x "
            "axis2_post_raw=0x%08x source_selector_target_seen=%d "
            "source_selector_unrelated_seen=%d source_selector_target_tid=%ld "
            "source_selector_target_legacy_seen=%d "
            "records=%lu\n",
            probe->sync_seen, probe->armed, probe->disabled, probe->failed,
            probe->restoration_ok,
            probe->thread_table.capacity_exhausted,
            probe->outer_hit, probe->source_status_seen,
            probe->source_status, probe->metadata_seen,
            probe->axis_update_seen, probe->legacy_event_seen,
            probe->range_x_seen, probe->source_write_seen,
            probe->source_changed, probe->frame_pre_seen,
            probe->frame_post_seen, probe->axis1_pre_raw,
            probe->axis1_post_raw, probe->axis2_pre_raw,
            probe->axis2_post_raw, probe->source_selector_target_seen,
            probe->source_selector_unrelated_seen,
            (long)probe->source_selector_target_tid,
            probe->source_selector_target_legacy_seen,
            (unsigned long)probe->sequence);
    fflush(stderr);
}

static void report_address(pid_t thread, const char *kind, uintptr_t address)
{
    char module[PATH_MAX];
    uintptr_t module_offset = 0;
    uintptr_t load_bias = 0;

    if (ptrace_describe_address(thread, address, module, sizeof(module),
                                &module_offset, &load_bias) == 0) {
        fprintf(stderr,
                "ptrace-address tid=%ld kind=%s address=0x%lx module=%s "
                "module_offset=0x%lx load_bias=0x%lx\n",
                (long)thread, kind, (unsigned long)address, module,
                (unsigned long)module_offset, (unsigned long)load_bias);
    } else {
        fprintf(stderr,
                "ptrace-address tid=%ld kind=%s address=0x%lx "
                "module=unknown module_offset=unknown\n",
                (long)thread, kind, (unsigned long)address);
    }
}

static void report_map(pid_t thread, const char *kind, uintptr_t address)
{
    ptrace_map entry;

    if (!kind || ptrace_read_maps_entry(thread, address, &entry) != 0) {
        fprintf(stderr,
                "ptrace-map tid=%ld kind=%s address=0x%lx unavailable\n",
                (long)thread, kind ? kind : "unknown", (unsigned long)address);
        return;
    }
    fprintf(stderr,
            "ptrace-map tid=%ld kind=%s address=0x%lx start=0x%lx end=0x%lx "
            "permissions=%s file_offset=0x%lx path=%s\n",
            (long)thread, kind, (unsigned long)address,
            (unsigned long)entry.start, (unsigned long)entry.end,
            entry.permissions, (unsigned long)entry.file_offset,
            entry.path[0] ? entry.path : "[anonymous]");
}

static void report_fp_chain(pid_t thread, uintptr_t frame_pointer)
{
    for (unsigned index = 0; index < 8; ++index) {
        ptrace_map entry;
        uintptr_t next_frame;
        uintptr_t return_address;
        char module[PATH_MAX] = "unknown";
        uintptr_t module_offset = 0;
        uintptr_t load_bias = 0;
        int described;

        if ((frame_pointer & (sizeof(uintptr_t) - 1u)) != 0 ||
            ptrace_read_maps_entry(thread, frame_pointer, &entry) != 0 ||
            entry.permissions[1] != 'w' || entry.end < frame_pointer ||
            entry.end - frame_pointer < 2u * sizeof(uintptr_t) ||
            ptrace_peek_word(thread, frame_pointer, &next_frame) != 0 ||
            ptrace_peek_word(thread, frame_pointer + sizeof(uintptr_t),
                             &return_address) != 0)
            break;
        described = ptrace_describe_address(
            thread, return_address, module, sizeof(module), &module_offset,
            &load_bias);
        if (described == 0) {
            fprintf(stderr,
                    "ptrace-fp tid=%ld index=%u fp=0x%lx next_fp=0x%lx "
                    "return=0x%lx module=%s module_offset=0x%lx\n",
                    (long)thread, index, (unsigned long)frame_pointer,
                    (unsigned long)next_frame, (unsigned long)return_address,
                    module, (unsigned long)module_offset);
        } else {
            fprintf(stderr,
                    "ptrace-fp tid=%ld index=%u fp=0x%lx next_fp=0x%lx "
                    "return=0x%lx module=unknown module_offset=unknown\n",
                    (long)thread, index, (unsigned long)frame_pointer,
                    (unsigned long)next_frame, (unsigned long)return_address);
        }
        if (next_frame <= frame_pointer ||
            next_frame - frame_pointer > (uintptr_t)0x100000 ||
            (next_frame & (sizeof(uintptr_t) - 1u)) != 0)
            break;
        frame_pointer = next_frame;
    }
}

static void report_stack_words(pid_t thread, uintptr_t stack_pointer)
{
    ptrace_map stack_map;
    uintptr_t first_executable = 0;
    unsigned first_executable_slot = 0;

    report_map(thread, "sp", stack_pointer);
    if (ptrace_read_maps_entry(thread, stack_pointer, &stack_map) != 0 ||
        stack_map.permissions[0] != 'r') {
        fprintf(stderr, "ptrace-stack tid=%ld sp=0x%lx unavailable\n",
                (long)thread, (unsigned long)stack_pointer);
        return;
    }
    for (unsigned slot = 0; slot < 32; ++slot) {
        uintptr_t address;
        uintptr_t value;
        char module[PATH_MAX] = "unknown";
        uintptr_t module_offset = 0;
        uintptr_t load_bias = 0;
        int described;
        int executable = 0;

        if (slot > 0 &&
            stack_pointer > UINTPTR_MAX -
                                (uintptr_t)slot * sizeof(uintptr_t))
            break;
        address = stack_pointer + (uintptr_t)slot * sizeof(uintptr_t);
        if (address >= stack_map.end ||
            stack_map.end - address < sizeof(uintptr_t) ||
            ptrace_peek_word(thread, address, &value) != 0)
            break;
        described = ptrace_describe_address(
            thread, value, module, sizeof(module), &module_offset, &load_bias);
        if (described == 0) {
            ptrace_map value_map;
            executable = ptrace_read_maps_entry(thread, value, &value_map) == 0 &&
                         value_map.permissions[2] == 'x';
        }
        if (executable) {
            fprintf(stderr,
                    "ptrace-stack tid=%ld slot=%u address=0x%lx value=0x%lx "
                    "executable=1 module=%s module_offset=0x%lx\n",
                    (long)thread, slot, (unsigned long)address,
                    (unsigned long)value, module, (unsigned long)module_offset);
            if (first_executable == 0) {
                first_executable = value;
                first_executable_slot = slot;
            }
        } else {
            fprintf(stderr,
                    "ptrace-stack tid=%ld slot=%u address=0x%lx value=0x%lx "
                    "executable=0\n",
                    (long)thread, slot, (unsigned long)address,
                    (unsigned long)value);
        }
    }
    if (first_executable != 0) {
        fprintf(stderr,
                "ptrace-last-executable-caller tid=%ld slot=%u address=0x%lx\n",
                (long)thread, first_executable_slot,
                (unsigned long)first_executable);
        report_address(thread, "last-executable-caller", first_executable);
    } else {
        fprintf(stderr, "ptrace-last-executable-caller tid=%ld unavailable\n",
                (long)thread);
    }
}
#endif /* __aarch64__ */

static const char *ptrace_thread_role(pid_t thread, pid_t leader)
{
    if (thread == leader)
        return "main";
    if (thread > 0 && leader > 0)
        return "worker";
    return "unknown";
}

static void report_signal(pid_t process, pid_t leader, pid_t thread,
                          int signal_number)
{
    siginfo_t info;
    int got_registers = 0;
#if defined(__aarch64__)
    ptrace_aarch64_registers registers;
#endif
    memset(&info, 0, sizeof(info));
    fprintf(stderr, "ptrace-signal pid=%ld tid=%ld role=%s signal=%d\n",
            (long)process, (long)thread,
            ptrace_thread_role(thread, leader), signal_number);
    if (ptrace(PTRACE_GETSIGINFO, thread, NULL, &info) == 0) {
        fprintf(stderr,
                "ptrace-siginfo pid=%ld tid=%ld role=%s code=%d "
                "fault_addr=0x%lx\n",
                (long)process, (long)thread,
                ptrace_thread_role(thread, leader), info.si_code,
                (unsigned long)(uintptr_t)info.si_addr);
    }

#if defined(__aarch64__)
    {
        struct iovec vector = {
            .iov_base = &registers,
            .iov_len = sizeof(registers),
        };
        memset(&registers, 0, sizeof(registers));
        if (ptrace(PTRACE_GETREGSET, thread, (void *)(uintptr_t)1,
                   &vector) == 0) {
            fprintf(stderr,
                    "ptrace-regs pid=%ld tid=%ld role=%s pc=0x%lx "
                    "lr=0x%lx sp=0x%lx "
                    "fp=0x%lx pstate=0x%lx",
                    (long)process, (long)thread,
                    ptrace_thread_role(thread, leader), registers.pc,
                    registers.regs[30],
                    registers.sp, registers.regs[29], registers.pstate);
            for (unsigned index = 0; index < 31; ++index)
                fprintf(stderr, " x%u=0x%lx", index, registers.regs[index]);
            fputc('\n', stderr);
            got_registers = 1;
        } else {
            fprintf(stderr,
                    "ptrace-regs pid=%ld tid=%ld role=%s unavailable errno=%d\n",
                    (long)process, (long)thread,
                    ptrace_thread_role(thread, leader), errno);
        }
    }
#else
    fprintf(stderr,
            "ptrace-regs pid=%ld tid=%ld role=%s unavailable "
            "host-not-aarch64\n",
            (long)process, (long)thread,
            ptrace_thread_role(thread, leader));
#endif
    if (got_registers) {
#if defined(__aarch64__)
        /* The ptrace stop is before guest signal-handler delivery, so these
         * addresses are the authentic fault context.  The maps/ELF lookup is
         * parent-side and cannot alter the guest process. */
        report_address(thread, "pc", registers.pc);
        report_address(thread, "lr", registers.regs[30]);
        report_map(thread, "pc", registers.pc);
        report_map(thread, "lr", registers.regs[30]);
        report_map(thread, "fp", registers.regs[29]);
        report_fp_chain(thread, registers.regs[29]);
        report_stack_words(thread, registers.sp);
#endif
    }
    fflush(stderr);
}

static int continue_thread(pid_t thread, int signal_number)
{
    return ptrace(PTRACE_CONT, thread, NULL,
                  (void *)(uintptr_t)(unsigned)signal_number);
}

int main(int argc, char **argv)
{
    pid_t leader;
    pid_t supervisor_pid;
    int status;
    int observed_signal = 0;
    int leader_exit = 1;
    int terminating = 0;
#if defined(__aarch64__)
    owner_input_probe owner_probe;

    memset(&owner_probe, 0, sizeof(owner_probe));
    dfu_owner_probe_thread_table_init(&owner_probe.thread_table);
    owner_probe.requested = owner_input_requested();
    owner_probe.source_status = -1;
    owner_probe.restoration_ok = 1;
#endif

    if (argc < 3 || strcmp(argv[1], "--") != 0) {
        usage(argv[0]);
        return 2;
    }

    /* Remember the tracer's PID before fork: it is the only parent the child
     * may accept.  A tracer killed between fork() and the child's prctl leaves
     * the child with no parent-death signal, so the child must detect that the
     * armed parent is gone instead of parking in PTRACE_TRACEME forever. */
    supervisor_pid = getpid();
    leader = fork();
    if (leader < 0) {
        perror("fork");
        return 1;
    }
    if (leader == 0) {
        (void)prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != supervisor_pid) {
            /* The tracer died inside the [fork, prctl] window: the signal was
             * never armed for it, and ptrace would attach to the reaper. */
            _exit(125);
        }
        if (ptrace(PTRACE_TRACEME, 0, NULL, NULL) != 0) {
            perror("ptrace TRACEME");
            _exit(126);
        }
        raise(SIGSTOP);
        execvp(argv[2], &argv[2]);
        perror("execvp");
        _exit(127);
    }

    if (waitpid(leader, &status, 0) != leader || !WIFSTOPPED(status)) {
        fprintf(stderr, "ptrace-initial-stop=FAIL errno=%d\n", errno);
        (void)kill(leader, SIGKILL);
        return 1;
    }
    if (ptrace(PTRACE_SETOPTIONS, leader, NULL,
               (void *)(uintptr_t)(PTRACE_O_TRACECLONE |
                                    PTRACE_O_TRACEEXEC |
                                    PTRACE_O_TRACEEXIT |
                                    PTRACE_O_EXITKILL)) != 0) {
        perror("ptrace SETOPTIONS");
        (void)kill(leader, SIGKILL);
        return 1;
    }
    if (continue_thread(leader, 0) != 0) {
        perror("ptrace CONT");
        (void)kill(leader, SIGKILL);
        return 1;
    }

    for (;;) {
        pid_t thread = waitpid(-1, &status, __WALL);
        if (thread < 0) {
            if (errno == EINTR)
                continue;
            if (errno == ECHILD)
                break;
            perror("waitpid");
            (void)kill(leader, SIGKILL);
            return 1;
        }
        if (WIFEXITED(status)) {
#if defined(__aarch64__)
            dfu_owner_probe_thread_retire(
                &owner_probe.thread_table, (int64_t)thread);
#endif
            if (thread == leader)
                leader_exit = WEXITSTATUS(status);
            continue;
        }
        if (WIFSIGNALED(status)) {
#if defined(__aarch64__)
            dfu_owner_probe_thread_retire(
                &owner_probe.thread_table, (int64_t)thread);
#endif
            if (thread == leader)
                leader_exit = 128 + WTERMSIG(status);
            continue;
        }
        if (!WIFSTOPPED(status))
            continue;

        int signal_number = WSTOPSIG(status);
        unsigned event = (unsigned)status >> 16;
        if (event == PTRACE_EVENT_CLONE) {
            unsigned long new_thread = 0;
            (void)ptrace(PTRACE_GETEVENTMSG, thread, NULL, &new_thread);
            fprintf(stderr, "ptrace-clone parent=%ld child=%lu\n",
                    (long)thread, new_thread);
            (void)continue_thread(thread, 0);
            continue;
        }
        if (event == PTRACE_EVENT_EXEC || event == PTRACE_EVENT_EXIT) {
#if defined(__aarch64__)
            if (event == PTRACE_EVENT_EXEC)
                owner_probe.exec_seen = 1;
#endif
            (void)continue_thread(thread, 0);
            continue;
        }

#if defined(__aarch64__)
        if (owner_probe.requested && !owner_probe.armed &&
            !owner_probe.disabled &&
            owner_probe.exec_seen && thread == leader &&
            signal_number == SIGSTOP) {
            if (owner_input_arm(&owner_probe, thread) != 0) {
                owner_probe.failed = 1;
                terminating = 1;
                (void)kill(leader, SIGKILL);
                (void)continue_thread(thread, 0);
                continue;
            }
            (void)continue_thread(thread, 0);
            continue;
        }
        if (owner_probe.requested && owner_probe.armed &&
            signal_number == SIGTRAP) {
            int handled = owner_input_handle_trap(&owner_probe, thread);
            if (handled > 0)
                continue;
            if (handled < 0) {
                fprintf(stderr,
                        "owner-input-probe runtime=FAIL tid=%ld errno=%d\n",
                        (long)thread, errno);
                owner_probe.failed = 1;
                terminating = 1;
                (void)kill(leader, SIGKILL);
                (void)continue_thread(thread, 0);
                continue;
            }
        }
        if (owner_probe.requested && owner_probe.armed &&
            signal_number == SIGSTOP) {
            (void)continue_thread(thread, 0);
            continue;
        }
#endif

        if (signal_number == SIGSEGV || signal_number == SIGBUS ||
            signal_number == SIGILL || signal_number == SIGABRT ||
            signal_number == SIGFPE) {
            if (!observed_signal)
                observed_signal = signal_number;
            report_signal(leader, leader, thread, signal_number);
            if (!terminating) {
                terminating = 1;
                (void)kill(leader, SIGKILL);
            }
            (void)continue_thread(thread, 0);
            continue;
        }
        if (terminating) {
            (void)continue_thread(thread, 0);
            continue;
        }
        if (continue_thread(thread, signal_number == SIGTRAP ? 0
                                                       : signal_number) != 0) {
            perror("ptrace CONT signal");
            (void)kill(leader, SIGKILL);
            return 1;
        }
    }

#if defined(__aarch64__)
    if (owner_probe.requested && owner_probe.armed &&
        !owner_probe.disabled) {
        owner_probe.restoration_ok = 1;
        fprintf(stderr,
                "owner-input-probe breakpoint-restoration=PASS "
                "reason=tracee-exited\n");
    }
    owner_input_report_summary(&owner_probe);
    if (owner_probe.requested &&
        (!owner_probe.sync_seen || !owner_probe.armed || owner_probe.failed))
        return 1;
#endif
    if (observed_signal)
        return 128 + observed_signal;
    return leader_exit;
}
