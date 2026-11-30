/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_GUEST_HANDLES_H
#define DFU_GUEST_HANDLES_H

#include <stddef.h>

#include "nxloader.h"

/* Guest dlopen handles must not expose nxloader's private module pointer.  The
 * token range is deliberately synthetic, stable for the lifetime of the
 * registry, and separate from normal host dlopen handles. */
#define DFU_GUEST_HANDLE_MAX_MODULES 8u
#define DFU_GUEST_HANDLE_BASE ((uintptr_t)0xd1000000u)
#define DFU_GUEST_HANDLE_STRIDE ((uintptr_t)0x10u)

typedef struct dfu_guest_handle_entry {
    nxloader_module *module;
    void *token;
    size_t references;
} dfu_guest_handle_entry;

typedef struct dfu_guest_handle_registry {
    dfu_guest_handle_entry entries[DFU_GUEST_HANDLE_MAX_MODULES];
    size_t count;
} dfu_guest_handle_registry;

typedef nxloader_result (*dfu_guest_handle_symbol_lookup_fn)(
    void *userdata, nxloader_module *module, const char *name,
    uintptr_t *address);

void dfu_guest_handle_registry_init(dfu_guest_handle_registry *registry);
nxloader_result dfu_guest_handle_register(dfu_guest_handle_registry *registry,
                                          nxloader_module *module);
void *dfu_guest_handle_open(dfu_guest_handle_registry *registry,
                            nxloader_module *module);
nxloader_module *dfu_guest_handle_module(
    const dfu_guest_handle_registry *registry, void *handle);
nxloader_result dfu_guest_handle_dlsym(
    const dfu_guest_handle_registry *registry, void *handle, const char *name,
    dfu_guest_handle_symbol_lookup_fn lookup, void *userdata,
    uintptr_t *address);
int dfu_guest_handle_close(dfu_guest_handle_registry *registry, void *handle);
int dfu_guest_handle_is_reserved(void *handle);

#endif /* DFU_GUEST_HANDLES_H */
