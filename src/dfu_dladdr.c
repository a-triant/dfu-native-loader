/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_dladdr.h"

#include <dlfcn.h>
#include <limits.h>
#include <link.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

_Static_assert(sizeof(dfu_dladdr_info) == 4u * sizeof(void *),
               "guest Dl_info must remain four pointer-sized fields");
_Static_assert(offsetof(dfu_dladdr_info, dli_fname) == 0,
               "guest Dl_info filename ABI offset changed");
_Static_assert(offsetof(dfu_dladdr_info, dli_fbase) == sizeof(void *),
               "guest Dl_info base ABI offset changed");
_Static_assert(offsetof(dfu_dladdr_info, dli_sname) == 2u * sizeof(void *),
               "guest Dl_info symbol ABI offset changed");
_Static_assert(offsetof(dfu_dladdr_info, dli_saddr) == 3u * sizeof(void *),
               "guest Dl_info symbol address ABI offset changed");

static int add_u64(uint64_t left, uint64_t right, uint64_t *result)
{
    if (!result || right > UINT64_MAX - left)
        return 0;
    *result = left + right;
    return 1;
}

#define DFU_DLADDR_MAX_DYNAMIC_ENTRIES 4096u
#define DFU_DLADDR_MAX_SYMBOLS 1048576u

typedef struct dfu_dladdr_reader {
    uintptr_t start;
    uintptr_t end;
} dfu_dladdr_reader;

typedef struct dfu_dladdr_elf_view {
    const dfu_dladdr_module *module;
    dfu_dladdr_reader reader;
    uintptr_t symtab;
    uintptr_t strtab;
    uint64_t strtab_size;
    size_t symbol_count;
} dfu_dladdr_elf_view;

typedef struct dfu_host_range_query {
    uintptr_t address;
    int found;
} dfu_host_range_query;

static int guest_read(const dfu_dladdr_reader *reader, uintptr_t address,
                      void *destination, size_t size)
{
    if (!reader || !destination || !size || address < reader->start ||
        address >= reader->end || size > reader->end - address)
        return 0;
    memcpy(destination, (const void *)address, size);
    return 1;
}

/* Converts a module VMA into the address nxloader mapped it at. */
static int module_pointer(const dfu_dladdr_module *module, uint64_t vma,
                          uintptr_t *pointer)
{
    uintptr_t base;
    uint64_t delta;

    if (!module || !pointer || vma < module->minimum_vma)
        return 0;
    delta = vma - module->minimum_vma;
    base = (uintptr_t)module->mapping_base;
    if (delta > UINTPTR_MAX - base)
        return 0;
    *pointer = base + (uintptr_t)delta;
    return 1;
}

/* Bounds of one fully mapped segment.  A segment that leaves the mapping is
 * never dereferenced, and the same arithmetic identifies the PT_LOAD range
 * that contains a guest address. */
static int module_segment_range(const dfu_dladdr_module *module,
                                const Elf64_Phdr *header, uintptr_t *start,
                                uintptr_t *end)
{
    uint64_t virtual_end;
    uintptr_t segment_start;
    uintptr_t segment_end;
    uintptr_t mapping_base;
    uintptr_t mapping_end;

    if (!module || !header || !header->p_memsz ||
        header->p_vaddr < module->minimum_vma ||
        !add_u64(header->p_vaddr, header->p_memsz, &virtual_end) ||
        virtual_end > module->maximum_vma)
        return 0;
    if (!module_pointer(module, header->p_vaddr, &segment_start))
        return 0;
    if (header->p_memsz > UINTPTR_MAX - segment_start)
        return 0;
    segment_end = segment_start + (uintptr_t)header->p_memsz;
    mapping_base = (uintptr_t)module->mapping_base;
    if (module->mapping_size > UINTPTR_MAX - mapping_base)
        return 0;
    mapping_end = mapping_base + module->mapping_size;
    if (segment_end > mapping_end)
        return 0;
    if (start)
        *start = segment_start;
    if (end)
        *end = segment_end;
    return 1;
}

static int module_valid(const dfu_dladdr_module *module)
{
    return module && module->filename && module->filename[0] &&
           module->mapping_base && module->mapping_size &&
           module->minimum_vma < module->maximum_vma &&
           module->program_headers && module->program_header_count &&
           module->program_header_count <= 65535u &&
           module->program_header_entry_size == sizeof(Elf64_Phdr);
}

static int guest_module_contains(const dfu_dladdr_module *module,
                                 uintptr_t address)
{
    uintptr_t mapping_start;
    uintptr_t mapping_end;

    if (!module_valid(module))
        return 0;

    mapping_start = (uintptr_t)module->mapping_base;
    if (module->mapping_size > UINTPTR_MAX - mapping_start)
        return 0;
    mapping_end = mapping_start + module->mapping_size;
    if (address < mapping_start || address >= mapping_end)
        return 0;

    for (size_t index = 0; index < module->program_header_count; ++index) {
        const Elf64_Phdr *header = &module->program_headers[index];
        uintptr_t segment_start;
        uintptr_t segment_end;

        if (header->p_type != PT_LOAD)
            continue;
        if (!module_segment_range(module, header, &segment_start, &segment_end))
            continue;
        if (address >= segment_start && address < segment_end)
            return 1;
    }
    return 0;
}

static int module_dynamic_table(const dfu_dladdr_module *module,
                                uintptr_t *table, size_t *entries)
{
    for (size_t index = 0; index < module->program_header_count; ++index) {
        const Elf64_Phdr *header = &module->program_headers[index];
        uintptr_t start;
        size_t count;

        if (header->p_type != PT_DYNAMIC)
            continue;
        if (!module_segment_range(module, header, &start, NULL))
            continue;
        count = (size_t)(header->p_memsz / sizeof(Elf64_Dyn));
        if (!count)
            continue;
        if (count > DFU_DLADDR_MAX_DYNAMIC_ENTRIES)
            count = DFU_DLADDR_MAX_DYNAMIC_ENTRIES;
        *table = start;
        *entries = count;
        return 1;
    }
    return 0;
}

/* DT_GNU_HASH does not store a symbol count; the highest chain walk of any
 * bucket bounds it.  A malformed table fails closed instead of scanning. */
static size_t guest_gnu_hash_symbol_count(const dfu_dladdr_elf_view *view,
                                          uint64_t hash_vma)
{
    uint32_t header[4];
    uintptr_t hash;
    uintptr_t buckets;
    uintptr_t chains;
    uint64_t offset;
    size_t count;

    if (!module_pointer(view->module, hash_vma, &hash) ||
        !guest_read(&view->reader, hash, header, sizeof(header)))
        return 0;
    /* nbuckets, symoffset, bloom_size, bloom_shift. */
    if (!header[0] || header[0] > DFU_DLADDR_MAX_SYMBOLS ||
        header[2] > DFU_DLADDR_MAX_SYMBOLS)
        return 0;
    offset = sizeof(header) + (uint64_t)header[2] * sizeof(uint64_t);
    if (offset > UINTPTR_MAX - hash)
        return 0;
    buckets = hash + (uintptr_t)offset;
    if ((uint64_t)header[0] * sizeof(uint32_t) >
        UINTPTR_MAX - (uint64_t)buckets)
        return 0;
    chains = buckets + (uintptr_t)header[0] * sizeof(uint32_t);
    count = header[1];
    for (uint32_t bucket = 0; bucket < header[0]; ++bucket) {
        uint32_t value;
        uint32_t cursor;

        if (!guest_read(&view->reader,
                        buckets + (uintptr_t)bucket * sizeof(value), &value,
                        sizeof(value)))
            return 0;
        if (value < header[1])
            continue;
        cursor = value;
        for (;;) {
            uint32_t word;
            if ((size_t)(cursor - header[1]) >= DFU_DLADDR_MAX_SYMBOLS)
                return 0;
            if (!guest_read(&view->reader,
                            chains + (uintptr_t)(cursor - header[1]) *
                                         sizeof(word),
                            &word, sizeof(word)))
                return 0;
            cursor++;
            if (word & 1u)
                break;
        }
        if (cursor > count)
            count = cursor;
    }
    return count;
}

static int elf_view_init(const dfu_dladdr_module *module,
                         dfu_dladdr_elf_view *view)
{
    uintptr_t dynamic;
    uintptr_t hash_vma = 0;
    uintptr_t gnu_hash_vma = 0;
    uint64_t symtab_vma = 0;
    uint64_t strtab_vma = 0;
    uint64_t syment = 0;
    size_t entries = 0;

    if (!module_valid(module) || !view)
        return 0;
    memset(view, 0, sizeof(*view));
    view->module = module;
    view->reader.start = (uintptr_t)module->mapping_base;
    if (module->mapping_size > UINTPTR_MAX - view->reader.start)
        return 0;
    view->reader.end = view->reader.start + module->mapping_size;
    if (!module_dynamic_table(module, &dynamic, &entries))
        return 0;

    for (size_t index = 0; index < entries; ++index) {
        Elf64_Dyn entry;

        if (!guest_read(&view->reader, dynamic + index * sizeof(entry), &entry,
                        sizeof(entry)))
            return 0;
        if (entry.d_tag == DT_NULL)
            break;
        switch (entry.d_tag) {
        case DT_SYMTAB:
            symtab_vma = entry.d_un.d_ptr;
            break;
        case DT_STRTAB:
            strtab_vma = entry.d_un.d_ptr;
            break;
        case DT_STRSZ:
            view->strtab_size = entry.d_un.d_val;
            break;
        case DT_SYMENT:
            syment = entry.d_un.d_val;
            break;
        case DT_HASH:
            hash_vma = (uintptr_t)entry.d_un.d_ptr;
            break;
        case DT_GNU_HASH:
            gnu_hash_vma = (uintptr_t)entry.d_un.d_ptr;
            break;
        default:
            break;
        }
    }
    if (!symtab_vma || !strtab_vma || !view->strtab_size)
        return 0;
    /* Android arm64 dynamic symbols are Elf64_Sym; any other entry size is a
     * layout this reader must not guess at. */
    if (syment && syment != sizeof(Elf64_Sym))
        return 0;
    if (!module_pointer(module, symtab_vma, &view->symtab) ||
        !module_pointer(module, strtab_vma, &view->strtab))
        return 0;

    if (hash_vma) {
        uint32_t header[2];
        uintptr_t hash;

        if (!module_pointer(module, hash_vma, &hash) ||
            !guest_read(&view->reader, hash, header, sizeof(header)))
            return 0;
        /* DT_HASH stores nchain: the exact dynamic symbol count. */
        view->symbol_count = header[1];
    } else if (gnu_hash_vma) {
        view->symbol_count = guest_gnu_hash_symbol_count(view, gnu_hash_vma);
    } else if (strtab_vma > symtab_vma) {
        view->symbol_count =
            (size_t)((strtab_vma - symtab_vma) / sizeof(Elf64_Sym));
    }
    if (!view->symbol_count || view->symbol_count > DFU_DLADDR_MAX_SYMBOLS)
        return 0;
    return 1;
}

/* Bionic's dladdr names the nearest preceding NOTYPE/OBJECT/FUNC dynamic
 * symbol of the module that owns the address.  A guest image is not a host
 * object, so the host linker cannot answer this and the module's own DT_SYMTAB
 * is used instead. */
static int guest_symbol_address(const dfu_dladdr_module *module,
                                uintptr_t target, const char **name,
                                uintptr_t *address)
{
    dfu_dladdr_elf_view view;
    const char *best_name = NULL;
    uintptr_t best_address = 0;

    if (!name || !address || !elf_view_init(module, &view))
        return 0;
    for (size_t index = 0; index < view.symbol_count; ++index) {
        Elf64_Sym symbol;
        uintptr_t symbol_address;
        uintptr_t string_address;

        if (!guest_read(&view.reader, view.symtab + index * sizeof(symbol),
                        &symbol, sizeof(symbol)))
            return 0;
        if (!symbol.st_value || symbol.st_shndx == SHN_UNDEF ||
            !symbol.st_name || symbol.st_name >= view.strtab_size)
            continue;
        if (ELF64_ST_TYPE(symbol.st_info) > STT_FUNC)
            continue;
        if (!module_pointer(module, symbol.st_value, &symbol_address) ||
            symbol_address > target)
            continue;
        if (best_name && symbol_address <= best_address)
            continue;
        string_address = view.strtab + symbol.st_name;
        if (string_address < view.reader.start ||
            string_address >= view.reader.end)
            continue;
        /* The name must be NUL-terminated inside the mapped range; a guest
         * dladdr() consumer would otherwise read past the mapping. */
        if (!memchr((const void *)string_address, '\0',
                    (size_t)(view.reader.end - string_address)))
            continue;
        best_name = (const char *)string_address;
        best_address = symbol_address;
    }
    if (!best_name)
        return 0;
    *name = best_name;
    *address = best_address;
    return 1;
}

static int host_range_callback(struct dl_phdr_info *info, size_t size,
                               void *data)
{
    dfu_host_range_query *query = data;
    (void)size;

    if (!info || !query)
        return 0;
    for (size_t index = 0; index < info->dlpi_phnum; ++index) {
        const ElfW(Phdr) *header = &info->dlpi_phdr[index];
        uintptr_t start;
        uintptr_t end;

        if (header->p_type != PT_LOAD)
            continue;
        start = (uintptr_t)info->dlpi_addr + (uintptr_t)header->p_vaddr;
        if (header->p_memsz > UINTPTR_MAX - start)
            continue;
        end = start + (uintptr_t)header->p_memsz;
        if (query->address >= start && query->address < end) {
            query->found = 1;
            return 1;
        }
    }
    return 0;
}

/* A guest image is mapped by nxloader and is not a host object at all.  Asking
 * glibc's dladdr about it can only produce a host library name, which is never
 * the right answer for guest code. */
static int host_module_contains(uintptr_t address)
{
    dfu_host_range_query query;

    query.address = address;
    query.found = 0;
    (void)dl_iterate_phdr(host_range_callback, &query);
    return query.found;
}

int dfu_dladdr(const void *address, const dfu_dladdr_module *modules,
               size_t module_count, dfu_dladdr_info *info)
{
    uintptr_t numeric_address;

    if (!info)
        return 0;
    memset(info, 0, sizeof(*info));
    if (!address)
        return 0;

    numeric_address = (uintptr_t)address;
    for (size_t index = 0; modules && index < module_count; ++index) {
        if (guest_module_contains(&modules[index], numeric_address)) {
            uintptr_t symbol_address = 0;

            /* Bionic reports the lowest mapped address as dli_fbase. */
            info->dli_fname = modules[index].filename;
            info->dli_fbase = modules[index].mapping_base;
            if (guest_symbol_address(&modules[index], numeric_address,
                                     &info->dli_sname, &symbol_address))
                info->dli_saddr = (void *)symbol_address;
            return 1;
        }
    }

    if (!host_module_contains(numeric_address))
        return 0;

    {
        Dl_info host_info;
        int result;

        memset(&host_info, 0, sizeof(host_info));
        result = dladdr(address, &host_info);
        if (!result)
            return 0;
        info->dli_fname = host_info.dli_fname;
        info->dli_fbase = host_info.dli_fbase;
        info->dli_sname = host_info.dli_sname;
        info->dli_saddr = host_info.dli_saddr;
        return result;
    }
}
