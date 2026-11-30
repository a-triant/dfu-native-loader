/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_IMPORTS_H
#define DFU_IMPORTS_H

#include <stddef.h>

#include "nxloader.h"

struct dl_phdr_info;

typedef struct dfu_import_report {
    size_t struct_size;
    size_t unique_imports;
    size_t strong_imports;
    size_t weak_imports;
    size_t host_direct;
    size_t bridge;
    size_t unavailable;
    size_t weak_zero_candidates;
    size_t missing_strong;
    char first_missing[128];
} dfu_import_report;

/* Registers only symbols observed by nxloader_module_visit_imports.  This
 * prevents an aspirational Android API table from becoming an accidental
 * claim that the guest uses it. */
nxloader_result dfu_register_import_providers(
    nxloader_registry *registry, nxloader_module *const *modules,
    size_t module_count, dfu_import_report *report);

/* The runtime supplies handle-aware dl* callbacks so NativeLoader.load sees
 * the already mapped guest modules and their exact lifecycle boundaries. */
typedef struct dfu_import_runtime_hooks {
    void *userdata;
    void *(*dlopen)(void *userdata, const char *path, int flags);
    void *(*dlsym)(void *userdata, void *handle, const char *name);
    int (*dlclose)(void *userdata, void *handle);
    const char *(*dlerror)(void *userdata);
    int (*dladdr)(void *userdata, const void *address, void *info);
    int (*dl_iterate_phdr)(
        void *userdata,
        int (*callback)(struct dl_phdr_info *, size_t, void *), void *data);
} dfu_import_runtime_hooks;

void dfu_imports_set_runtime_hooks(const dfu_import_runtime_hooks *hooks);

/* Guest-shaped adapters for the runtime hook callbacks.  These retain the
 * Bionic dl* call signatures at the relocation boundary; the userdata-bearing
 * hook ABI is an internal loader contract and must not be exposed to guests. */
void *dfu_import_guest_dlopen(const char *path, int flags);
void *dfu_import_guest_dlsym(void *handle, const char *name);
int dfu_import_guest_dlclose(void *handle);
const char *dfu_import_guest_dlerror(void);
int dfu_import_guest_dladdr(const void *address, void *info);
int dfu_import_guest_dl_iterate_phdr(
    int (*callback)(struct dl_phdr_info *, size_t, void *), void *data);

/* Resolve a symbol through the same narrow Bionic/Android/graphics/direct
 * provider table used for relocation.  Runtime dl* handles use this only as
 * a compatibility fallback after the real host handle is queried. */
void *dfu_import_lookup_runtime_symbol(const char *name);

/* Android-shaped dlsym ordering.  A NULL handle means the global namespace,
 * where the audited compatibility providers come first so a same-named glibc
 * symbol cannot bypass the Bionic ABI.  A real handle means the caller asked
 * that library, so its own symbol wins and the compatibility table is only the
 * fallback.  Kept public so the order is host-testable. */
void *dfu_import_resolve_symbol(void *handle, const char *name);

#endif /* DFU_IMPORTS_H */
