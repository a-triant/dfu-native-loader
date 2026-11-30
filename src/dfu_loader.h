/* SPDX-License-Identifier: GPL-3.0-or-later */
/* DFU-specific boundary around the audited generic nxloader core. */
#ifndef DFU_LOADER_H
#define DFU_LOADER_H

#include <stddef.h>
#include <stdint.h>

#include "nxloader.h"

typedef struct dfu_module_probe {
    nxloader_arch arch;
    nxloader_state state;
    size_t image_size;
    size_t mapping_size;
    size_t segment_count;
    size_t symbol_count;
    size_t relocation_count;
    size_t needed_count;
    size_t jni_export_count;
    uintptr_t jni_onload_address;
    char soname[128];
} dfu_module_probe;

/* Loads and validates one private/extracted DFU ELF without running guest
 * code. The foreign-architecture flag is for this host inspection only. */
nxloader_result dfu_probe_file(const char *path, dfu_module_probe *out);

/* Runs only the checked local AArch64 relocation phase. It never resolves
 * imports, calls constructors, or calls JNI_OnLoad. */
nxloader_result dfu_probe_local_relocations(const char *path,
                                             dfu_module_probe *out);

/* Returns non-zero only when the ELF contains the requested GNU build ID.
 * This is used to guard Unity-version-specific runtime workarounds. */
int dfu_file_build_id_matches(const char *path, const char *expected_hex);

/* Opens one guest ELF using the exact filename-scoped policies. A
 * foreign-architecture allowance is valid only for host inspection; runtime
 * builds pass zero and therefore cannot accidentally execute an x86/ARM
 * mismatch. */
nxloader_result dfu_open_module(const char *path, int allow_foreign_arch,
                                nxloader_module **out_module);

const char *dfu_loader_contract(void);

#endif
