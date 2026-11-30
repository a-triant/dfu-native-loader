/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_DLADDR_H
#define DFU_DLADDR_H

#include <elf.h>
#include <stddef.h>
#include <stdint.h>

/* Bionic's Dl_info ABI.  Keep this independent of the host libc's Dl_info so
 * the guest relocation always receives the Android four-pointer layout. */
typedef struct dfu_dladdr_info {
    const char *dli_fname;
    void *dli_fbase;
    const char *dli_sname;
    void *dli_saddr;
} dfu_dladdr_info;

typedef struct dfu_dladdr_module {
    const char *filename;
    void *mapping_base;
    size_t mapping_size;
    uint64_t minimum_vma;
    uint64_t maximum_vma;
    const Elf64_Phdr *program_headers;
    size_t program_header_count;
    size_t program_header_entry_size;
} dfu_dladdr_module;

/* Resolves nxloader-owned guest PT_LOAD addresses first and delegates all
 * other addresses to the host dynamic linker. */
int dfu_dladdr(const void *address, const dfu_dladdr_module *modules,
               size_t module_count, dfu_dladdr_info *info);

#endif /* DFU_DLADDR_H */
