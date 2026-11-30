/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_imports.h"

#include "dfu_android.h"
#include "dfu_bionic.h"
#include "dfu_diagnostics.h"
#include "dfu_graphics.h"
#include "dfu_dladdr.h"
#include "dfu_guest_handles.h"
#include "dfu_perf_observatory.h"

#include <dlfcn.h>
#include <link.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct dfu_import_name {
    char *name;
    int weak;
} dfu_import_name;

typedef struct dfu_import_collection {
    dfu_import_name *items;
    size_t count;
    size_t capacity;
} dfu_import_collection;

static dfu_import_runtime_hooks runtime_hooks;
static pthread_mutex_t hooks_lock = PTHREAD_MUTEX_INITIALIZER;

void dfu_imports_set_runtime_hooks(const dfu_import_runtime_hooks *hooks)
{
    pthread_mutex_lock(&hooks_lock);
    if (hooks)
        runtime_hooks = *hooks;
    else
        memset(&runtime_hooks, 0, sizeof(runtime_hooks));
    pthread_mutex_unlock(&hooks_lock);
}

static int collection_add(dfu_import_collection *collection, const char *name,
                          int weak)
{
    if (!collection || !name || !*name)
        return -1;
    for (size_t index = 0; index < collection->count; ++index) {
        if (strcmp(collection->items[index].name, name) == 0) {
            if (!weak)
                collection->items[index].weak = 0;
            return 0;
        }
    }
    if (collection->count == collection->capacity) {
        size_t capacity = collection->capacity ? collection->capacity * 2 : 128;
        if (capacity < collection->capacity ||
            capacity > SIZE_MAX / sizeof(*collection->items))
            return -1;
        dfu_import_name *items = realloc(collection->items,
                                         capacity * sizeof(*items));
        if (!items)
            return -1;
        collection->items = items;
        collection->capacity = capacity;
    }
    collection->items[collection->count].name = strdup(name);
    if (!collection->items[collection->count].name)
        return -1;
    collection->items[collection->count].weak = weak != 0;
    collection->count++;
    return 0;
}

static void collection_clear(dfu_import_collection *collection)
{
    if (!collection)
        return;
    for (size_t index = 0; index < collection->count; ++index)
        free(collection->items[index].name);
    free(collection->items);
    memset(collection, 0, sizeof(*collection));
}

static nxloader_result collect_import(void *userdata, const char *name,
                                      int weak)
{
    return collection_add((dfu_import_collection *)userdata, name, weak) == 0
               ? NXLOADER_OK
               : NXLOADER_ENOMEM;
}

static int is_dl_symbol(const char *name)
{
    return strcmp(name, "dlopen") == 0 || strcmp(name, "dlsym") == 0 ||
           strcmp(name, "dlclose") == 0 || strcmp(name, "dlerror") == 0 ||
           strcmp(name, "dladdr") == 0 || strcmp(name, "dl_iterate_phdr") == 0;
}

static void *runtime_dlopen(void *userdata, const char *path, int flags)
{
    (void)userdata;
    pthread_mutex_lock(&hooks_lock);
    dfu_import_runtime_hooks hooks = runtime_hooks;
    pthread_mutex_unlock(&hooks_lock);
    return hooks.dlopen ? hooks.dlopen(hooks.userdata, path, flags)
                        : dlopen(path, flags);
}

static void *runtime_dlsym(void *userdata, void *handle, const char *name)
{
    (void)userdata;
    pthread_mutex_lock(&hooks_lock);
    dfu_import_runtime_hooks hooks = runtime_hooks;
    pthread_mutex_unlock(&hooks_lock);
    if (hooks.dlsym)
        return hooks.dlsym(hooks.userdata, handle, name);
    /* Without a runtime hook a synthetic guest handle is not a host object.
     * Passing one to glibc was undefined behaviour in the loader process. */
    if (dfu_guest_handle_is_reserved(handle))
        return NULL;
    return dlsym(handle ? handle : RTLD_DEFAULT, name);
}

static int runtime_dlclose(void *userdata, void *handle)
{
    (void)userdata;
    pthread_mutex_lock(&hooks_lock);
    dfu_import_runtime_hooks hooks = runtime_hooks;
    pthread_mutex_unlock(&hooks_lock);
    if (hooks.dlclose)
        return hooks.dlclose(hooks.userdata, handle);
    if (dfu_guest_handle_is_reserved(handle))
        return -1;
    return dlclose(handle);
}

static const char *runtime_dlerror(void *userdata)
{
    (void)userdata;
    pthread_mutex_lock(&hooks_lock);
    dfu_import_runtime_hooks hooks = runtime_hooks;
    pthread_mutex_unlock(&hooks_lock);
    return hooks.dlerror ? hooks.dlerror(hooks.userdata) : dlerror();
}

static int runtime_dladdr(void *userdata, const void *address, void *info)
{
    (void)userdata;
    pthread_mutex_lock(&hooks_lock);
    dfu_import_runtime_hooks hooks = runtime_hooks;
    pthread_mutex_unlock(&hooks_lock);
    if (hooks.dladdr)
        return hooks.dladdr(hooks.userdata, address, info);
    return dfu_dladdr(address, NULL, 0, (dfu_dladdr_info *)info);
}

static int runtime_dl_iterate_phdr(
    void *userdata, int (*callback)(struct dl_phdr_info *, size_t, void *),
    void *data)
{
    (void)userdata;
    pthread_mutex_lock(&hooks_lock);
    dfu_import_runtime_hooks hooks = runtime_hooks;
    pthread_mutex_unlock(&hooks_lock);
    if (hooks.dl_iterate_phdr)
        return hooks.dl_iterate_phdr(hooks.userdata, callback, data);
    return dl_iterate_phdr(callback, data);
}

void *dfu_import_guest_dlopen(const char *path, int flags)
{
    char detail[192];
    void *result;
    (void)snprintf(detail, sizeof(detail), "%s", path ? path : "(null)");
    dfu_diag_emit("guest-dlopen-enter", detail);
    result = runtime_dlopen(NULL, path, flags);
    (void)snprintf(detail, sizeof(detail), "%s %s", path ? path : "(null)",
                   result ? "hit" : "miss");
    dfu_diag_emit("guest-dlopen-return", detail);
    return result;
}

void *dfu_import_guest_dlsym(void *handle, const char *name)
{
    char detail[192];
    void *result;
    (void)snprintf(detail, sizeof(detail), "%s", name ? name : "(null)");
    dfu_diag_emit("guest-dlsym-enter", detail);
    result = runtime_dlsym(NULL, handle, name);
    (void)snprintf(detail, sizeof(detail), "%s %s", name ? name : "(null)",
                   result ? "hit" : "miss");
    dfu_diag_emit("guest-dlsym-return", detail);
    return result;
}

int dfu_import_guest_dlclose(void *handle)
{
    char detail[96];
    int result;
    (void)snprintf(detail, sizeof(detail), "handle=%p", handle);
    dfu_diag_emit("guest-dlclose-enter", detail);
    result = runtime_dlclose(NULL, handle);
    (void)snprintf(detail, sizeof(detail), "handle=%p result=%d", handle,
                   result);
    dfu_diag_emit("guest-dlclose-return", detail);
    return result;
}

const char *dfu_import_guest_dlerror(void)
{
    const char *result = runtime_dlerror(NULL);
    dfu_diag_emit("guest-dlerror-return", result ? result : "clear");
    return result;
}

int dfu_import_guest_dladdr(const void *address, void *info)
{
    return runtime_dladdr(NULL, address, info);
}

int dfu_import_guest_dl_iterate_phdr(
    int (*callback)(struct dl_phdr_info *, size_t, void *), void *data)
{
    return runtime_dl_iterate_phdr(NULL, callback, data);
}

/* Entry points whose arguments are Bionic-sized opaque objects.  glibc's state
 * for these is 40-56 bytes where the Bionic guest object is 4-8, so resolving
 * one to the host symbol is silent memory corruption rather than a missing
 * feature.  dfu_bionic supplies the audited shims for every such name the
 * current owner payloads import (pthread_attr_*, pthread_condattr_*,
 * pthread_mutexattr_*, pthread_cond_timedwait, pthread_rwlock_init/rdlock/
 * wrlock/unlock, sem_*, the sigset_t helpers, sigaction, sigaltstack); this list
 * holds the remaining names, audited against the undefined dynamic symbols of
 * libil2cpp.so, libunity.so and libmain.so in artifacts/phase150, so a future
 * payload fails closed at load instead of handing glibc a guest-sized object. */
static const char *const bionic_object_entry_denylist[] = {
    "pthread_mutex_timedlock",
    "pthread_mutex_clocklock",
    "pthread_rwlock_timedrdlock",
    "pthread_rwlock_timedwrlock",
    "pthread_rwlock_clockrdlock",
    "pthread_rwlock_clockwrlock",
    "pthread_cond_clockwait",
    "pthread_attr_setstack",
    "pthread_attr_setschedparam",
    "pthread_attr_getschedparam",
    "pthread_attr_setschedpolicy",
    "pthread_attr_getschedpolicy",
    "pthread_attr_setinheritsched",
    "pthread_attr_getinheritsched",
    "pthread_attr_setscope",
    "pthread_attr_getscope",
    "pthread_attr_setaffinity_np",
    "pthread_attr_getaffinity_np",
    "pthread_setaffinity_np",
    "pthread_getaffinity_np",
    "pthread_barrier_init",
    "pthread_barrier_destroy",
    "pthread_barrier_wait",
    "pthread_barrierattr_init",
    "pthread_barrierattr_destroy",
    "pthread_barrierattr_setpshared",
    "pthread_spin_init",
    "pthread_spin_destroy",
    "pthread_spin_lock",
    "pthread_spin_trylock",
    "pthread_spin_unlock",
    "pthread_condattr_getclock",
    "pthread_condattr_getpshared",
    "pthread_rwlockattr_getpshared",
    "pthread_rwlockattr_setkind_np",
    "pthread_rwlockattr_getkind_np",
    "pthread_mutexattr_gettype",
    "pthread_mutexattr_setpshared",
    "pthread_mutexattr_getpshared",
    "pthread_mutexattr_setprotocol",
    "pthread_mutexattr_getprotocol",
    "pthread_mutexattr_setrobust",
    "pthread_mutexattr_getrobust",
    "pthread_mutex_consistent",
    "pthread_mutex_getprioceiling",
    "pthread_mutex_setprioceiling",
    "sigsetjmp",
    "siglongjmp",
    "__sigsetjmp",
    "_setjmp",
};

static int is_unavailable_bionic_object_entry(const char *name)
{
    if (!name || (name[0] != 'p' && name[0] != 's' && name[0] != '_'))
        return 0;
    for (size_t index = 0;
         index < sizeof(bionic_object_entry_denylist) /
                     sizeof(bionic_object_entry_denylist[0]);
         ++index) {
        if (strcmp(name, bionic_object_entry_denylist[index]) == 0)
            return 1;
    }
    return 0;
}

/* The direct-library handles are opened once and shared by every guest thread
 * that reaches dlsym.  pthread_once publishes each handle without a lock held
 * across dlopen, so two first callers cannot race the pointer and an
 * initializer cannot deadlock against the cache. */
static void *zlib_handle;
static void *libm_handle;
static void *libc_handle;
static void *libpthread_handle;
static void *libdl_handle;
static pthread_once_t zlib_once = PTHREAD_ONCE_INIT;
static pthread_once_t libm_once = PTHREAD_ONCE_INIT;
static pthread_once_t libc_once = PTHREAD_ONCE_INIT;
static pthread_once_t libpthread_once = PTHREAD_ONCE_INIT;
static pthread_once_t libdl_once = PTHREAD_ONCE_INIT;

static void open_zlib(void)
{
    zlib_handle = dlopen("libz.so.1", RTLD_LAZY | RTLD_LOCAL);
}

static void open_libm(void)
{
    libm_handle = dlopen("libm.so.6", RTLD_LAZY | RTLD_LOCAL);
}

static void open_libc(void)
{
    libc_handle = dlopen("libc.so.6", RTLD_LAZY | RTLD_LOCAL);
}

static void open_libpthread(void)
{
    libpthread_handle = dlopen("libpthread.so.0", RTLD_LAZY | RTLD_LOCAL);
}

static void open_libdl(void)
{
    libdl_handle = dlopen("libdl.so.2", RTLD_LAZY | RTLD_LOCAL);
}

static void *lookup_direct(const char *name)
{
    void *address = dlsym(RTLD_DEFAULT, name);
    if (address)
        return address;
    (void)pthread_once(&libm_once, open_libm);
    if (libm_handle && (address = dlsym(libm_handle, name)))
        return address;
    (void)pthread_once(&libc_once, open_libc);
    if (libc_handle && (address = dlsym(libc_handle, name)))
        return address;
    (void)pthread_once(&libpthread_once, open_libpthread);
    if (libpthread_handle && (address = dlsym(libpthread_handle, name)))
        return address;
    (void)pthread_once(&libdl_once, open_libdl);
    if (libdl_handle && (address = dlsym(libdl_handle, name)))
        return address;
    if (strcmp(name, "inflate") == 0 || strcmp(name, "inflateEnd") == 0 ||
        strcmp(name, "inflateInit2_") == 0) {
        (void)pthread_once(&zlib_once, open_zlib);
        if (zlib_handle)
            return dlsym(zlib_handle, name);
    }
    return NULL;
}

static void *lookup_symbol(const char *name, int *kind)
{
    void *address;
    if (kind)
        *kind = 0;
    if (is_dl_symbol(name)) {
        if (kind)
            *kind = 1;
        if (strcmp(name, "dlopen") == 0)
            return (void *)dfu_import_guest_dlopen;
        if (strcmp(name, "dlsym") == 0)
            return (void *)dfu_import_guest_dlsym;
        if (strcmp(name, "dlclose") == 0)
            return (void *)dfu_import_guest_dlclose;
        if (strcmp(name, "dlerror") == 0)
            return (void *)dfu_import_guest_dlerror;
        if (strcmp(name, "dladdr") == 0)
            return (void *)dfu_import_guest_dladdr;
        if (strcmp(name, "dl_iterate_phdr") == 0)
            return (void *)dfu_import_guest_dl_iterate_phdr;
    }
    address = dfu_bionic_lookup(name);
    if (address) {
        if (kind)
            *kind = 1;
        return address;
    }
    address = dfu_android_lookup(name);
    if (address) {
        if (kind)
            *kind = 1;
        return address;
    }
    if (strncmp(name, "egl", 3) == 0 || strncmp(name, "gl", 2) == 0) {
        address = dfu_graphics_lookup(name);
        {
            char detail[192];
            (void)snprintf(detail, sizeof(detail), "%s %s", name,
                           address ? "hit" : "miss");
            dfu_diag_emit("import-graphics-lookup", detail);
        }
        if (address) {
            if (kind)
                *kind = 1;
            return address;
        }
    }
    address = dfu_bionic_data_lookup(name);
    if (address) {
        if (kind)
            *kind = 1;
        return address;
    }
    if (is_unavailable_bionic_object_entry(name)) {
        dfu_diag_emit("import-bionic-object-denied", name ? name : "(null)");
        return NULL;
    }
    address = lookup_direct(name);
    if (address) {
        if (kind)
            *kind = 2;
        /* A late direct resolution bypassed dfu_graphics_lookup(), which is
         * how Unity used to obtain its GL entry points.  Without this route
         * the live dashboard can never count draws for that path. */
        if (strncmp(name, "gl", 2) == 0 || strncmp(name, "egl", 3) == 0)
            address = dfu_perf_observatory_lookup_route(name, address,
                                                        "direct");
        return address;
    }
    return NULL;
}

void *dfu_import_lookup_runtime_symbol(const char *name)
{
    return lookup_symbol(name, NULL);
}

void *dfu_import_resolve_symbol(void *handle, const char *name)
{
    void *result;
    if (!name)
        return NULL;
    if (handle) {
        /* An explicitly opened host handle keeps precedence for ordinary
         * symbols, but an audited Bionic object entry must never come from
         * glibc: the guest would hand it a Bionic-sized object. */
        if (is_unavailable_bionic_object_entry(name)) {
            dfu_diag_emit("import-bionic-object-denied", name);
            return NULL;
        }
        result = dlsym(handle, name);
        if (!result)
            result = dfu_import_lookup_runtime_symbol(name);
        else if (strncmp(name, "gl", 2) == 0 || strncmp(name, "egl", 3) == 0) {
            /* Unity resolves GL through its own dlopen handle.  Route it
             * through the facade so loader veneers (present queue, live
             * dashboard) stay in force, then fall back to the raw symbol. */
            void *facade = dfu_graphics_lookup(name);
            result = facade ? facade
                            : dfu_perf_observatory_lookup_route(name, result,
                                                                "direct");
        }
    } else {
        result = dfu_import_lookup_runtime_symbol(name);
        if (!result)
            result = dlsym(RTLD_DEFAULT, name);
    }
    return result;
}

nxloader_result dfu_register_import_providers(
    nxloader_registry *registry, nxloader_module *const *modules,
    size_t module_count, dfu_import_report *report)
{
    dfu_import_collection collection;
    nxloader_symbol *symbols = NULL;
    nxloader_provider provider;
    dfu_import_report local;
    nxloader_result result = NXLOADER_OK;
    size_t unaudited_weak = 0;
    char first_unaudited_weak[128] = "";
    memset(&collection, 0, sizeof(collection));
    memset(&local, 0, sizeof(local));
    local.struct_size = sizeof(local);
    if (!registry || (!modules && module_count))
        return NXLOADER_EINVAL;
    if (report && report->struct_size < sizeof(*report))
        return NXLOADER_EINVAL;
    for (size_t index = 0; index < module_count; ++index) {
        if (!modules[index]) {
            result = NXLOADER_EINVAL;
            goto done;
        }
        result = nxloader_module_visit_imports(modules[index], collect_import,
                                                &collection);
        if (result != NXLOADER_OK)
            goto done;
    }
    local.unique_imports = collection.count;
    size_t symbol_count = 0;
    for (size_t index = 0; index < collection.count; ++index) {
        if (collection.items[index].weak)
            local.weak_imports++;
        else
            local.strong_imports++;
    }
    if (collection.count > SIZE_MAX / sizeof(*symbols)) {
        result = NXLOADER_EOVERFLOW;
        goto done;
    }
    symbols = calloc(collection.count ? collection.count : 1, sizeof(*symbols));
    if (!symbols) {
        result = NXLOADER_ENOMEM;
        goto done;
    }
    for (size_t index = 0; index < collection.count; ++index) {
        const char *name = collection.items[index].name;
        int kind = 0;
        void *address = NULL;
        if (collection.items[index].weak &&
            dfu_bionic_is_weak_zero_symbol(name)) {
            /* Audited table: these imports are expected to be absent on this
             * platform and are reported through the same counter as before. */
            local.weak_zero_candidates++;
            continue;
        }
        address = lookup_symbol(name, &kind);
        if (strcmp(name, "dlopen") == 0 || strcmp(name, "dlsym") == 0 ||
            strcmp(name, "dlclose") == 0) {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "name=%s address=%p kind=%d", name, address,
                           kind);
            dfu_diag_emit("import-provider", detail);
        }
        if (!address && collection.items[index].weak) {
            /* An unresolved weak import that is NOT in the audited table is a
             * different event from a bionic omission: zeroing it hides a
             * provider that regressed.  Counted and named separately so the
             * audited total stays auditable. */
            unaudited_weak++;
            if (!first_unaudited_weak[0])
                (void)snprintf(first_unaudited_weak,
                               sizeof(first_unaudited_weak), "%s", name);
            continue;
        }
        if (!address) {
            local.missing_strong++;
            if (!local.first_missing[0])
                snprintf(local.first_missing, sizeof(local.first_missing),
                         "%s", name);
            continue;
        }
        symbols[index].name = name;
        symbols[index].address = (uintptr_t)address;
        symbols[index].flags = collection.items[index].weak
                                   ? NXLOADER_SYMBOL_WEAK
                                   : 0;
        if (symbols[index].name && symbols[index].address) {
            if (symbol_count != index)
                symbols[symbol_count] = symbols[index];
            symbol_count++;
        }
        if (kind == 1)
            local.bridge++;
        else if (kind == 2)
            local.host_direct++;
        if (kind == 1 && dfu_android_is_peripheral_symbol(name))
            local.unavailable++;
    }
    if (unaudited_weak) {
        char detail[192];
        (void)snprintf(detail, sizeof(detail), "count=%zu first=%s",
                       unaudited_weak, first_unaudited_weak);
        dfu_diag_emit("import-weak-unresolved-unaudited", detail);
    }
    {
        provider.struct_size = sizeof(provider);
        provider.name = "dfu-audited-import-providers";
        provider.symbols = symbols;
        provider.symbol_count = symbol_count;
        provider.priority = 50;
        /* Registration is atomic: a provider that cannot satisfy every strong
         * import must not be published, otherwise a retry operates on half the
         * registry. */
        if (local.missing_strong)
            result = NXLOADER_EUNRESOLVED;
        else
            result = nxloader_registry_add_provider(registry, &provider, NULL);
    }
    if (result == NXLOADER_OK && local.missing_strong)
        result = NXLOADER_EUNRESOLVED;

done:
    if (report) {
        size_t struct_size = report->struct_size;
        *report = local;
        report->struct_size = struct_size;
    }
    free(symbols);
    collection_clear(&collection);
    return result;
}
