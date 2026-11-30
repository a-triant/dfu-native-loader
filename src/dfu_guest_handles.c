/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_guest_handles.h"

#include <stdint.h>
#include <string.h>

static void *token_for_index(size_t index)
{
    return (void *)(uintptr_t)(DFU_GUEST_HANDLE_BASE +
                               DFU_GUEST_HANDLE_STRIDE * (index + 1u));
}

static dfu_guest_handle_entry *find_entry(dfu_guest_handle_registry *registry,
                                          void *handle)
{
    if (!registry || !handle)
        return NULL;
    for (size_t index = 0; index < registry->count; ++index) {
        if (registry->entries[index].token == handle)
            return &registry->entries[index];
    }
    return NULL;
}

void dfu_guest_handle_registry_init(dfu_guest_handle_registry *registry)
{
    if (registry)
        memset(registry, 0, sizeof(*registry));
}

nxloader_result dfu_guest_handle_register(dfu_guest_handle_registry *registry,
                                          nxloader_module *module)
{
    if (!registry || !module)
        return NXLOADER_EINVAL;
    for (size_t index = 0; index < registry->count; ++index) {
        if (registry->entries[index].module == module)
            return NXLOADER_OK;
    }
    if (registry->count >= DFU_GUEST_HANDLE_MAX_MODULES)
        return NXLOADER_EBOUNDS;
    dfu_guest_handle_entry *entry = &registry->entries[registry->count];
    entry->module = module;
    entry->token = token_for_index(registry->count);
    entry->references = 0;
    registry->count++;
    return NXLOADER_OK;
}

void *dfu_guest_handle_open(dfu_guest_handle_registry *registry,
                            nxloader_module *module)
{
    if (!registry || !module)
        return NULL;
    for (size_t index = 0; index < registry->count; ++index) {
        dfu_guest_handle_entry *entry = &registry->entries[index];
        if (entry->module == module) {
            size_t previous = __atomic_load_n(&entry->references,
                                              __ATOMIC_RELAXED);
            do {
                if (previous == SIZE_MAX)
                    return NULL;
            } while (!__atomic_compare_exchange_n(
                &entry->references, &previous, previous + 1, 0,
                __ATOMIC_ACQ_REL, __ATOMIC_RELAXED));
            return entry->token;
        }
    }
    return NULL;
}

nxloader_module *dfu_guest_handle_module(
    const dfu_guest_handle_registry *registry, void *handle)
{
    if (!registry || !handle)
        return NULL;
    for (size_t index = 0; index < registry->count; ++index) {
        /* A handle whose final close already ran must stop resolving, or
         * dlclose() reports -1 while dlsym() on the same token still works. */
        if (registry->entries[index].token == handle)
            return __atomic_load_n(&registry->entries[index].references,
                                   __ATOMIC_ACQUIRE) > 0
                       ? registry->entries[index].module
                       : NULL;
    }
    return NULL;
}

nxloader_result dfu_guest_handle_dlsym(
    const dfu_guest_handle_registry *registry, void *handle, const char *name,
    dfu_guest_handle_symbol_lookup_fn lookup, void *userdata,
    uintptr_t *address)
{
    nxloader_module *module;
    if (!registry || !name || !lookup || !address)
        return NXLOADER_EINVAL;
    module = dfu_guest_handle_module(registry, handle);
    if (!module)
        return NXLOADER_EUNRESOLVED;
    return lookup(userdata, module, name, address);
}

int dfu_guest_handle_close(dfu_guest_handle_registry *registry, void *handle)
{
    dfu_guest_handle_entry *entry = find_entry(registry, handle);
    size_t previous;
    if (!entry)
        return -1;
    previous = __atomic_load_n(&entry->references, __ATOMIC_RELAXED);
    while (previous > 0) {
        if (__atomic_compare_exchange_n(&entry->references, &previous,
                                        previous - 1, 0, __ATOMIC_ACQ_REL,
                                        __ATOMIC_RELAXED))
            return 0;
    }
    /* An over-close used to report success; a lifecycle bug then stayed
     * invisible while the handle was in use. */
    return -1;
}

int dfu_guest_handle_is_reserved(void *handle)
{
    uintptr_t value = (uintptr_t)handle;
    uintptr_t end = DFU_GUEST_HANDLE_BASE +
                    DFU_GUEST_HANDLE_STRIDE *
                        (DFU_GUEST_HANDLE_MAX_MODULES + 1u);
    return handle && value >= DFU_GUEST_HANDLE_BASE && value < end &&
           ((value - DFU_GUEST_HANDLE_BASE) % DFU_GUEST_HANDLE_STRIDE) == 0;
}
