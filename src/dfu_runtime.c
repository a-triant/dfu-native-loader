/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_runtime.h"

#include "dfu_alloc_stats.h"
#include "dfu_audio.h"
#include "dfu_build_family.h"
#include "dfu_jni.h"
#include "dfu_jni_refs.h"
#include "dfu_loader.h"
#include "dfu_diagnostics.h"
#include "dfu_bionic.h"
#include "dfu_frame_loop.h"
#include "dfu_guest_handles.h"
#include "dfu_preflight.h"
#include "dfu_unity_resolver.h"
#include "dfu_exception_probe.h"
#include "dfu_frame_timing.h"
#include "dfu_managed_startup_probe.h"
#include "dfu_input_observation_probe.h"
#include "dfu_automated_input.h"
#include "dfu_osk.h"
#include "dfu_perf_observatory.h"
#include "dfu_perf_terrain_profile.h"
#include "dfu_present_queue.h"
#include "dfu_render_target_diag.h"
#include "dfu_ui_snap.h"
#include "dfu_streaming_assets.h"
#include "dfu_dladdr.h"

#include <errno.h>
#include <elf.h>
#include <dlfcn.h>
#include <inttypes.h>
#include <stdint.h>
#include <link.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define DFU_RUNTIME_MODULES 4u
#define DFU_RUNTIME_MAX_FRAMES 120u
#define DFU_RUNTIME_MAX_SUSTAINED_FRAMES 300u
#define DFU_RUNTIME_JNI_VERSION_COUNT 2u
#define DFU_RENDER_PERIOD_NS UINT64_C(16666667)

typedef struct dfu_runtime_module {
    const char *name;
    char path[1024];
    nxloader_module *module;
    int initialized;
    int jni_loaded;
} dfu_runtime_module;

struct dfu_runtime {
    dfu_runtime_config config;
    dfu_frame_pacing_mode pacing_mode;
    dfu_runtime_receipt receipt;
    dfu_runtime_module modules[DFU_RUNTIME_MODULES];
    size_t module_count;
    const dfu_build_family_contract *family;
    nxloader_registry *registry;
    dfu_guest_handle_registry guest_handles;
    int prepared;
    int running;
    char dl_error[192];
    char dl_error_return[192];
    dfu_memory_policy memory_policy;
    dfu_auto_import auto_import;
    dfu_osk osk;
    dfu_render_target_diag render_target_diag;
    int auto_import_cleanup_attempted;
    void *jni_env;
    void *jni_player;
};

static void runtime_memory_sample(const char *boundary)
{
    dfu_memory_sample sample;
    char value[256];
    dfu_alloc_stats_log(boundary);
    if (!dfu_diag_is_active() || !boundary ||
        dfu_memory_read_proc(&sample) < 0)
        return;
    (void)snprintf(value, sizeof(value),
                   "%s total_kb=%zu available_kb=%zu rss_kb=%zu "
                   "peak_kb=%zu swap_free_kb=%zu swap_present=%d",
                   boundary, sample.total_bytes / 1024u,
                   sample.available_bytes / 1024u,
                   sample.process_rss_bytes / 1024u,
                   sample.process_peak_bytes / 1024u,
                   sample.swap_free_bytes / 1024u, sample.swap_present);
    dfu_diag_emit("memory", value);
}

static int runtime_family_requires_ui_owner_hooks(
    const dfu_build_family_contract *family)
{
    /* Runtime V2 owners can move generated IL2CPP methods between builds.
     * Every registered V2 family must therefore have an exact, guarded UI
     * profile before Unity starts.  This numeric floor also includes future
     * appended V2 family IDs until an explicit architecture decision changes
     * it. */
    return family &&
           family->family >= DFU_BUILD_FAMILY_RUNTIME_V2_FIRST;
}

static void runtime_jni_failure(const char *class_name, const char *method,
                                const char *signature, const char *operation,
                                const char *stage)
{
    dfu_diag_emit("jni_failure", "1");
    dfu_diag_emit("jni_failure_class", class_name ? class_name : "unknown");
    dfu_diag_emit("jni_failure_method", method ? method : "unknown");
    dfu_diag_emit("jni_failure_signature", signature ? signature : "unknown");
    dfu_diag_emit("jni_failure_operation", operation ? operation : "unknown");
    dfu_diag_emit("jni_failure_stage", stage ? stage : "unknown");
}

static void runtime_log(const dfu_runtime *runtime, const char *format, ...)
{
    va_list arguments;
    if (!runtime || !runtime->config.verbose)
        return;
    va_start(arguments, format);
    vfprintf(stderr, format, arguments);
    fputc('\n', stderr);
    va_end(arguments);
}

static void runtime_fail(dfu_runtime *runtime, nxloader_result result,
                         const char *phase, const char *detail)
{
    if (!runtime)
        return;
    if (runtime->receipt.first_failure == NXLOADER_OK) {
        runtime->receipt.first_failure = result;
        snprintf(runtime->receipt.failure_phase,
                 sizeof(runtime->receipt.failure_phase), "%s", phase);
        snprintf(runtime->receipt.failure_detail,
                 sizeof(runtime->receipt.failure_detail), "%s", detail);
    }
}

static void join_path(char *destination, size_t destination_size,
                      const char *directory, const char *basename)
{
    if (!directory || !*directory)
        directory = ".";
    snprintf(destination, destination_size, "%s/%s", directory, basename);
}

static dfu_runtime_module *find_runtime_module(dfu_runtime *runtime,
                                               const char *name)
{
    if (!runtime || !name)
        return NULL;
    for (size_t index = 0; index < runtime->module_count; ++index) {
        if (strcmp(runtime->modules[index].name, name) == 0)
            return &runtime->modules[index];
    }
    return NULL;
}

static dfu_runtime_module *find_runtime_module_handle(dfu_runtime *runtime,
                                                      void *handle)
{
    nxloader_module *module;
    if (!runtime || !handle)
        return NULL;
    module = dfu_guest_handle_module(&runtime->guest_handles, handle);
    if (!module)
        return NULL;
    for (size_t index = 0; index < runtime->module_count; ++index) {
        if (runtime->modules[index].module == module)
            return &runtime->modules[index];
    }
    return NULL;
}

static void runtime_clear_dlerror(dfu_runtime *runtime)
{
    if (runtime)
        runtime->dl_error[0] = '\0';
    (void)dlerror();
}

static void runtime_set_dlerror(dfu_runtime *runtime, const char *message)
{
    if (!runtime)
        return;
    (void)snprintf(runtime->dl_error, sizeof(runtime->dl_error), "%s",
                   message ? message : "dynamic loader error");
}

static dfu_diag_stage module_init_stage(const char *name)
{
    if (name && strcmp(name, "libunity.so") == 0)
        return DFU_DIAG_STAGE_UNITY_INIT_ARRAY;
    if (name && strcmp(name, "libil2cpp.so") == 0)
        return DFU_DIAG_STAGE_IL2CPP_INIT_ARRAY;
    return DFU_DIAG_STAGE_COUNT;
}

static dfu_diag_stage module_jni_stage(const char *name)
{
    if (name && strcmp(name, "libmain.so") == 0)
        return DFU_DIAG_STAGE_MAIN_JNI_ONLOAD;
    if (name && strcmp(name, "libunity.so") == 0)
        return DFU_DIAG_STAGE_UNITY_JNI_ONLOAD;
    if (name && strcmp(name, "libil2cpp.so") == 0)
        return DFU_DIAG_STAGE_IL2CPP_JNI_ONLOAD;
    return DFU_DIAG_STAGE_COUNT;
}

/* Android's Bionic loader accepts unversioned sonames.  A Linux host usually
 * exposes the corresponding glibc objects with versioned names, so an
 * unversioned guest dlopen must be translated before the host fallback.
 * Guest modules receive stable synthetic handles; host handles are never used
 * to execute an extracted Android ELF. */
static const char *runtime_linux_library_name(const char *name)
{
    if (!name)
        return NULL;
    if (strcmp(name, "libc.so") == 0)
        return "libc.so.6";
    if (strcmp(name, "libm.so") == 0)
        return "libm.so.6";
    if (strcmp(name, "libdl.so") == 0)
        return "libdl.so.2";
    if (strcmp(name, "libpthread.so") == 0)
        return "libpthread.so.0";
    if (strcmp(name, "libz.so") == 0)
        return "libz.so.1";
    if (strcmp(name, "libEGL.so") == 0)
        return "libEGL.so.1";
    if (strcmp(name, "libGLESv2.so") == 0 ||
        strcmp(name, "libGLESv3.so") == 0)
        return "libGLESv2.so.2";
    return name;
}

static nxloader_result runtime_call_module_jni(dfu_runtime *runtime,
                                               dfu_runtime_module *entry,
                                               int optional)
{
    static const int32_t accepted_versions[DFU_RUNTIME_JNI_VERSION_COUNT] = {
        DFU_JNI_VERSION,
        0x00010004,
    };
    nxloader_jni_onload_options options;
    dfu_diag_stage diagnostic_stage;
    char operation[128];
    int32_t version = 0;
    nxloader_result result;
    memset(&options, 0, sizeof(options));
    options.struct_size = sizeof(options);
    options.java_vm = dfu_jni_vm();
    options.accepted_versions = accepted_versions;
    options.accepted_version_count = DFU_RUNTIME_JNI_VERSION_COUNT;
    if (optional)
        options.flags |= NXLOADER_JNI_ONLOAD_OPTIONAL;
    diagnostic_stage = module_jni_stage(entry ? entry->name : NULL);
    if (diagnostic_stage < DFU_DIAG_STAGE_COUNT)
        dfu_diag_stage_enter(diagnostic_stage);
    (void)snprintf(operation, sizeof(operation), "JNI_OnLoad:%s",
                   entry && entry->name ? entry->name : "unknown");
    dfu_diag_set_last_operation(operation);
    result = nxloader_module_call_jni_onload(entry->module, &options, &version);
    if (result == NXLOADER_OK) {
        entry->jni_loaded = 1;
        runtime_log(runtime, "jni-onload %s -> 0x%x", entry->name,
                    (unsigned)version);
        if (diagnostic_stage < DFU_DIAG_STAGE_COUNT)
            dfu_diag_stage_pass(diagnostic_stage);
    }
    return result;
}

static void *runtime_dlopen(void *userdata, const char *path, int flags)
{
    dfu_runtime *runtime = userdata;
    const char *basename;
    dfu_runtime_module *entry;
    char lookup[128];
    if (!runtime || !path)
        return NULL;
    runtime_clear_dlerror(runtime);
    basename = strrchr(path, '/');
    basename = basename ? basename + 1 : path;
    dfu_diag_set_last_operation("NativeLoader.dlopen");
    dfu_diag_emit("native-loader-requested", basename);
    entry = find_runtime_module(runtime, basename);
    (void)snprintf(lookup, sizeof(lookup), "%s %s", basename,
                   entry ? "hit" : "miss");
    dfu_diag_emit("guest-module-lookup", lookup);
    if (entry) {
        nxloader_result result;
        dfu_diag_emit("guest-module-registry", entry->name);
        if (!entry->initialized) {
            dfu_diag_stage diagnostic_stage = module_init_stage(entry->name);
            if (diagnostic_stage < DFU_DIAG_STAGE_COUNT)
                dfu_diag_stage_enter(diagnostic_stage);
            dfu_diag_set_last_operation(entry->name);
            dfu_diag_emit("guest-module-mapping", entry->name);
            result = nxloader_module_call_initializers(entry->module);
            if (result != NXLOADER_OK) {
                runtime_fail(runtime, result, "native-loader",
                             "guest module initializer failed");
                return NULL;
            }
            entry->initialized = 1;
            if (strcmp(entry->name, "libunity.so") == 0)
                runtime->receipt.unity_initializers = 1;
            else if (strcmp(entry->name, "libil2cpp.so") == 0)
                runtime->receipt.il2cpp_initializers = 1;
            if (diagnostic_stage < DFU_DIAG_STAGE_COUNT)
                dfu_diag_stage_pass(diagnostic_stage);
        }
        if (!entry->jni_loaded) {
            result = runtime_call_module_jni(runtime, entry,
                                             strcmp(entry->name,
                                                    "lib_burst_generated.so") ==
                                                 0);
            if (result != NXLOADER_OK) {
                runtime_fail(runtime, result, "native-loader",
                             "guest module JNI_OnLoad failed");
                return NULL;
            }
            if (strcmp(entry->name, "libunity.so") == 0)
                runtime->receipt.unity_jni_onload = 1;
            else if (strcmp(entry->name, "libil2cpp.so") == 0)
                runtime->receipt.il2cpp_jni_onload = 1;
        }
        if (strcmp(entry->name, "libunity.so") == 0)
            runtime_memory_sample("after-libunity");
        else if (strcmp(entry->name, "libil2cpp.so") == 0)
            runtime_memory_sample("after-libil2cpp");
        void *handle = dfu_guest_handle_open(&runtime->guest_handles,
                                             entry->module);
        if (!handle)
            runtime_set_dlerror(runtime, "guest module handle unavailable");
        else
            dfu_diag_emit("guest-dlopen-handle", entry->name);
        return handle;
    }
    /* Android's Java loader may mention system libraries.  The host fallback
     * remains a real dlopen only for non-guest names; it is never used to
     * execute an extracted guest module. */
    {
        const char *host_name = runtime_linux_library_name(basename);
        if (host_name && strcmp(host_name, basename) != 0)
            dfu_diag_emit("native-loader-library-alias", host_name);
        void *handle = dlopen(host_name ? host_name : path,
                              flags ? flags : (RTLD_LAZY | RTLD_LOCAL));
        if (!handle) {
            const char *error = dlerror();
            runtime_set_dlerror(runtime, error ? error : "host dlopen failed");
        }
        return handle;
    }
}

static nxloader_result runtime_guest_export_lookup(void *userdata,
                                                    nxloader_module *module,
                                                    const char *name,
                                                    uintptr_t *address);

static void *runtime_dlsym(void *userdata, void *handle, const char *name)
{
    dfu_runtime *runtime = userdata;
    dfu_runtime_module *entry = find_runtime_module_handle(runtime, handle);
    uintptr_t address = 0;
    void *result = NULL;
    char lookup[128];
    if (runtime)
        runtime_clear_dlerror(runtime);
    if (!name) {
        dfu_diag_emit("native-loader-dlsym", "(null) miss");
        runtime_set_dlerror(runtime, "null symbol name");
        return NULL;
    }
    if (entry) {
        if (dfu_guest_handle_dlsym(&runtime->guest_handles, handle, name,
                                   runtime_guest_export_lookup, runtime,
                                   &address) == NXLOADER_OK)
            result = (void *)address;
    } else if (dfu_guest_handle_is_reserved(handle)) {
        runtime_set_dlerror(runtime, "unknown guest module handle");
    } else {
        /* Android's dlsym path must see the audited Bionic/Android/graphics
         * providers before a same-named glibc symbol in the global namespace;
         * an explicitly opened handle must resolve its own symbol first.
         * dfu_import_resolve_symbol owns both orders and is host-tested. */
        result = dfu_import_resolve_symbol(handle, name);
    }
    if (!result)
        runtime_set_dlerror(runtime, name ? "guest symbol not found"
                                         : "null symbol name");
    (void)snprintf(lookup, sizeof(lookup), "%s %s", name ? name : "(null)",
                   result ? "hit" : "miss");
    dfu_diag_emit("native-loader-dlsym", lookup);
    return result;
}

static nxloader_result runtime_guest_export_lookup(void *userdata,
                                                    nxloader_module *module,
                                                    const char *name,
                                                    uintptr_t *address)
{
    (void)userdata;
    return nxloader_module_find_export(module, name, address);
}

static int runtime_dlclose(void *userdata, void *handle)
{
    dfu_runtime *runtime = userdata;
    int result;
    dfu_diag_set_last_operation("NativeLoader.dlclose");
    dfu_diag_emit("native-loader-dlclose", "enter");
    runtime_clear_dlerror(runtime);
    if (find_runtime_module_handle(runtime, handle)) {
        result = dfu_guest_handle_close(&runtime->guest_handles, handle);
        dfu_diag_emit("native-loader-dlclose", "guest-handle-return=0");
        return result;
    }
    if (dfu_guest_handle_is_reserved(handle)) {
        runtime_set_dlerror(runtime, "unknown guest module handle");
        dfu_diag_emit("native-loader-dlclose", "guest-handle-return=error");
        return -1;
    }
    result = handle ? dlclose(handle) : 0;
    if (result == 0) {
        dfu_diag_emit("native-loader-dlclose", "host-handle-return=0");
    } else {
        runtime_set_dlerror(runtime, "host dlclose failed");
        dfu_diag_emit("native-loader-dlclose", "host-handle-return=error");
    }
    return result;
}

static const char *runtime_dlerror(void *userdata)
{
    dfu_runtime *runtime = userdata;
    const char *error;
    if (runtime && runtime->dl_error[0]) {
        (void)snprintf(runtime->dl_error_return, sizeof(runtime->dl_error_return),
                       "%s", runtime->dl_error);
        runtime->dl_error[0] = '\0';
        return runtime->dl_error_return;
    }
    error = dlerror();
    if (error && runtime) {
        (void)snprintf(runtime->dl_error_return,
                       sizeof(runtime->dl_error_return), "%s", error);
        return runtime->dl_error_return;
    }
    return error;
}

static void runtime_low_memory_callback(void *userdata)
{
    dfu_runtime *runtime = userdata;
    typedef void (*low_memory_fn)(void *, void *);
    low_memory_fn function;
    if (!runtime)
        return;
    function = (low_memory_fn)dfu_jni_find_native_for_class(
        "com/unity3d/player/UnityPlayer", "nativeLowMemory", "()V");
    if (function) {
        function(runtime->jni_env, runtime->jni_player);
        runtime->receipt.low_memory_deliveries++;
    } else {
        /* Report the absence once instead of silently doing nothing: whether
         * this symbol exists decided every earlier low-memory experiment. */
        fprintf(stderr, "dfu-low-memory missing=1 resolved=0\n");
    }
}

/* On-demand low-memory delivery. The managed governor creates the file while
 * the screen is covered (LOADING card, black dungeon-exit frame); the next
 * native frame delivers UnityPlayer.nativeLowMemory() on the player thread and
 * removes the request. Off unless DFU_LOW_MEMORY_REQUEST_FILE is set, so normal
 * play never touches it. */
static int runtime_low_memory_requested(void)
{
    const char *path = getenv("DFU_LOW_MEMORY_REQUEST_FILE");
    if (!path || !*path)
        return 0;
    if (access(path, F_OK) != 0)
        return 0;
    (void)unlink(path);
    return 1;
}

static int runtime_auto_import_requested(void)
{
    const char *value = getenv("DFU_AUTO_IMPORT");
    return value && strcmp(value, "1") == 0;
}

/* FN+Select opens the managed Optimization Manager over gameplay.  The
 * managed method is optional: an older payload simply does not have it, the
 * chord is declined, and Select keeps its ordinary Rest meaning. */
static dfu_auto_import_api runtime_manager_api;
static int runtime_manager_api_ready;
static void *runtime_manager_method;
static int runtime_manager_state; /* 0 unresolved, 1 ready, -1 unavailable */
static void *(*runtime_manager_unbox)(void *);
static int runtime_manager_reported;

static void runtime_manager_note(const char *reason)
{
    if (runtime_manager_reported)
        return;
    runtime_manager_reported = 1;
    fprintf(stderr, "DFU_MANAGER state=%s\n", reason ? reason : "unknown");
}

static int runtime_open_optimization_manager(void)
{
    dfu_auto_import_api *api = runtime_manager_api_ready ? &runtime_manager_api
                                                         : NULL;
    void *domain;
    void *assembly;
    const void *image;
    void *klass;
    void *method;
    void *exception = NULL;
    void *boxed;

    if (!api || !api->domain_get || !api->runtime_invoke ||
        runtime_manager_state < 0) {
        runtime_manager_note("unavailable-il2cpp-exports");
        return 0;
    }
    if (runtime_manager_state == 0) {
        domain = api->domain_get();
        if (!domain) {
            runtime_manager_note("waiting-domain");
            return 0;
        }
        assembly = api->domain_assembly_open(domain, "Assembly-CSharp");
        if (!assembly) {
            runtime_manager_note("waiting-assembly");
            return 0;
        }
        image = api->assembly_get_image(assembly);
        if (!image) {
            runtime_manager_state = -1;
            runtime_manager_note("unavailable-image");
            return 0;
        }
        klass = api->class_from_name(
            image, "DaggerfallWorkshop.PortableRuntimeV2",
            "PortableRuntimeV2OptimizationManager");
        if (!klass) {
            runtime_manager_state = -1;
            runtime_manager_note("unavailable-class");
            return 0;
        }
        method = api->class_get_method_from_name(klass, "OpenFromGameplay", 0);
        if (!method) {
            runtime_manager_state = -1;
            runtime_manager_note("unavailable-method");
            return 0;
        }
        runtime_manager_method = method;
        runtime_manager_state = 1;
    }
    boxed = api->runtime_invoke(runtime_manager_method, NULL, NULL, &exception);
    if (exception) {
        runtime_manager_note("declined-exception");
        return 0;
    }
    if (!boxed) {
        runtime_manager_note("declined-null-result");
        return 0;
    }
    if (!runtime_manager_unbox) {
        runtime_manager_note("unavailable-unbox");
        return 0;
    }
    if (*(unsigned char *)runtime_manager_unbox(boxed) == 0u) {
        runtime_manager_note("declined-managed");
        return 0;
    }
    return 1;
}

static int runtime_dladdr(void *userdata, const void *address, void *info)
{
    dfu_runtime *runtime = userdata;
    dfu_dladdr_module modules[DFU_RUNTIME_MODULES];
    size_t module_count = 0;

    memset(modules, 0, sizeof(modules));
    if (runtime) {
        for (size_t index = 0; index < runtime->module_count &&
                                module_count < DFU_RUNTIME_MODULES;
             ++index) {
            dfu_runtime_module *entry = &runtime->modules[index];
            nxloader_module_info module_info = {
                .struct_size = sizeof(module_info),
            };
            const void *headers = NULL;
            size_t header_count = 0;
            size_t header_size = 0;

            if (!entry->module ||
                nxloader_module_get_info(entry->module, &module_info) !=
                    NXLOADER_OK ||
                module_info.arch != NXLOADER_ARCH_AARCH64 ||
                !module_info.mapping_base || !module_info.mapping_size ||
                module_info.minimum_vma >= module_info.maximum_vma ||
                nxloader_module_get_program_headers(
                    entry->module, &headers, &header_count, &header_size) !=
                    NXLOADER_OK ||
                !headers || !header_count || header_count > UINT16_MAX ||
                header_size != sizeof(Elf64_Phdr))
                continue;

            modules[module_count++] = (dfu_dladdr_module){
                .filename = entry->path,
                .mapping_base = module_info.mapping_base,
                .mapping_size = module_info.mapping_size,
                .minimum_vma = module_info.minimum_vma,
                .maximum_vma = module_info.maximum_vma,
                .program_headers = (const Elf64_Phdr *)headers,
                .program_header_count = header_count,
                .program_header_entry_size = header_size,
            };
        }
    }
    return dfu_dladdr(address, modules, module_count,
                      (dfu_dladdr_info *)info);
}

/* The guest libraries are mapped by nxloader rather than registered with the
 * host dynamic linker.  Both the active Oceanhorn and Gunbrick AArch64 ports
 * therefore append their saved guest program headers to the real host walk so
 * libgcc/libc++ can discover guest PT_GNU_EH_FRAME records while unwinding. */
static int runtime_dl_iterate_phdr(
    void *userdata, int (*callback)(struct dl_phdr_info *, size_t, void *),
    void *data)
{
    dfu_runtime *runtime = userdata;
    int result;
    if (!callback)
        return -1;
    result = dl_iterate_phdr(callback, data);
    if (result || !runtime)
        return result;
    for (size_t index = 0; index < runtime->module_count; ++index) {
        dfu_runtime_module *entry = &runtime->modules[index];
        nxloader_module_info module_info = {
            .struct_size = sizeof(module_info),
        };
        const void *headers = NULL;
        size_t count = 0;
        size_t entry_size = 0;
        struct dl_phdr_info info;
        uintptr_t mapping;
        uintptr_t load_bias;
        if (!entry->module ||
            nxloader_module_get_info(entry->module, &module_info) !=
                NXLOADER_OK ||
            module_info.arch != NXLOADER_ARCH_AARCH64 ||
            nxloader_module_get_program_headers(entry->module, &headers,
                                                &count, &entry_size) !=
                NXLOADER_OK ||
            !headers || !count || entry_size != sizeof(ElfW(Phdr)) ||
            count > UINT16_MAX || !module_info.mapping_base ||
            (uintptr_t)module_info.mapping_base <
                (uintptr_t)module_info.minimum_vma)
            continue;
        mapping = (uintptr_t)module_info.mapping_base;
        load_bias = mapping - (uintptr_t)module_info.minimum_vma;
        memset(&info, 0, sizeof(info));
        info.dlpi_addr = (ElfW(Addr))load_bias;
        info.dlpi_name = entry->name;
        info.dlpi_phdr = (const ElfW(Phdr) *)headers;
        info.dlpi_phnum = (ElfW(Half))count;
        result = callback(&info, sizeof(info), data);
        if (result)
            return result;
    }
    return 0;
}

static nxloader_result runtime_map_and_relocate(dfu_runtime *runtime)
{
    static const char *const names[] = {
        "libmain.so", "libunity.so", "libil2cpp.so", "lib_burst_generated.so",
    };
    int allow_foreign = nxloader_process_arch() != NXLOADER_ARCH_AARCH64;
    dfu_diag_stage_enter(DFU_DIAG_STAGE_MAP);
    runtime->module_count = runtime->config.load_burst ? 4 : 3;
    for (size_t index = 0; index < runtime->module_count; ++index) {
        dfu_runtime_module *entry = &runtime->modules[index];
        nxloader_result result;
        entry->name = names[index];
        join_path(entry->path, sizeof(entry->path), runtime->config.payload_dir,
                  entry->name);
        dfu_diag_set_last_operation(entry->name);
        result = dfu_open_module(entry->path, allow_foreign, &entry->module);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "map", entry->path);
            return result;
        }
        {
            nxloader_module_info info = { .struct_size = sizeof(info) };
            if (nxloader_module_get_info(entry->module, &info) == NXLOADER_OK &&
                info.mapping_base &&
                info.mapping_size <= UINTPTR_MAX -
                                         (uintptr_t)info.mapping_base) {
                uintptr_t start = (uintptr_t)info.mapping_base;
                uintptr_t bias = start >= (uintptr_t)info.minimum_vma
                                     ? start - (uintptr_t)info.minimum_vma
                                     : 0;
                dfu_diag_register_module_range(
                    entry->name, start, start + info.mapping_size, bias);
            }
        }
    }
    {
        dfu_runtime_module *unity = find_runtime_module(runtime, "libunity.so");
        dfu_runtime_module *il2cpp =
            find_runtime_module(runtime, "libil2cpp.so");
        dfu_runtime_module *main = find_runtime_module(runtime, "libmain.so");
        dfu_runtime_module *burst =
            find_runtime_module(runtime, "lib_burst_generated.so");

        runtime->family = unity && il2cpp && main
                              ? dfu_build_family_detect_modules(
                                    main->path, unity->path, il2cpp->path,
                                    burst ? burst->path : NULL)
                              : NULL;
        if (!runtime->family) {
            dfu_diag_emit("build-family", "state=unsupported-or-mixed-payload");
            runtime_fail(runtime, NXLOADER_EUNSUPPORTED, "build-family",
                         "libmain/libunity/libil2cpp family identity mismatch");
            return NXLOADER_EUNSUPPORTED;
        }
        (void)snprintf(runtime->receipt.build_family,
                       sizeof(runtime->receipt.build_family), "%s",
                       runtime->family->name);
        {
            char detail[320];
            (void)snprintf(
                detail, sizeof(detail),
                "state=detected name=%s libmain=%s libunity=%s libil2cpp=%s "
                "libburst=%s libburst-loaded=%d",
                runtime->family->name, runtime->family->libmain_build_id,
                runtime->family->libunity_build_id,
                runtime->family->libil2cpp_build_id,
                runtime->family->libburst_build_id, burst ? 1 : 0);
            dfu_diag_emit("build-family", detail);
        }
    }
    dfu_guest_handle_registry_init(&runtime->guest_handles);
    for (size_t index = 0; index < runtime->module_count; ++index) {
        nxloader_result result = dfu_guest_handle_register(
            &runtime->guest_handles, runtime->modules[index].module);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "map", "guest handle registry");
            return result;
        }
    }
    runtime->receipt.mapped = 1;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_MAP);
    dfu_diag_stage_enter(DFU_DIAG_STAGE_RELOCATE);
    for (size_t index = 0; index < runtime->module_count; ++index) {
        dfu_diag_set_last_operation(runtime->modules[index].name);
        nxloader_result result =
            nxloader_module_relocate(runtime->modules[index].module);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "relocate", runtime->modules[index].name);
            return result;
        }
    }
    runtime->receipt.relocated = 1;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_RELOCATE);
    return NXLOADER_OK;
}

static nxloader_result runtime_register_and_resolve(dfu_runtime *runtime)
{
    static const int priorities[] = { 400, 300, 200, 100 };
    nxloader_result result;
    dfu_diag_stage_enter(DFU_DIAG_STAGE_RESOLVE);
    dfu_diag_set_last_operation("register-import-providers");
    result = nxloader_registry_create(&runtime->registry);
    if (result != NXLOADER_OK)
        return result;
    for (size_t index = 0; index < runtime->module_count; ++index) {
        result = nxloader_registry_add_module(
            runtime->registry, runtime->modules[index].module,
            runtime->modules[index].name, priorities[index], NULL);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "providers", "guest export collision");
            return result;
        }
    }
    nxloader_module *module_pointers[DFU_RUNTIME_MODULES];
    for (size_t index = 0; index < runtime->module_count; ++index)
        module_pointers[index] = runtime->modules[index].module;
    memset(&runtime->receipt.imports, 0, sizeof(runtime->receipt.imports));
    runtime->receipt.imports.struct_size = sizeof(runtime->receipt.imports);
    result = dfu_register_import_providers(runtime->registry, module_pointers,
                                            runtime->module_count,
                                            &runtime->receipt.imports);
    if (result != NXLOADER_OK) {
        runtime_fail(runtime, result, "providers",
                     runtime->receipt.imports.first_missing[0]
                         ? runtime->receipt.imports.first_missing
                         : "provider registration failed");
        return result;
    }
    runtime->receipt.providers_registered = 1;
    for (size_t index = 0; index < runtime->module_count; ++index) {
        nxloader_resolution_report report = {
            .struct_size = sizeof(report),
        };
        dfu_diag_set_last_operation(runtime->modules[index].name);
        result = nxloader_module_resolve(runtime->modules[index].module,
                                         runtime->registry, 0, &report);
        runtime_log(runtime, "resolve %s: %s imports=%zu weak_zero=%zu",
                    runtime->modules[index].name, nxloader_result_string(result),
                    report.imports_resolved, report.weak_imports_zeroed);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "resolve",
                         report.first_unresolved ? report.first_unresolved
                                                  : "unknown");
            return result;
        }
        if (strcmp(runtime->modules[index].name, "libunity.so") == 0) {
            static const char *const names[] = { "dlopen", "dlsym", "dlclose" };
            for (size_t name_index = 0;
                 name_index < sizeof(names) / sizeof(names[0]); ++name_index) {
                uintptr_t slot = 0;
                uintptr_t value = 0;
                nxloader_result slot_result = nxloader_module_find_relocation(
                    runtime->modules[index].module, names[name_index], &slot);
                if (slot_result == NXLOADER_OK)
                    memcpy(&value, (const void *)slot, sizeof(value));
                char detail[256];
                (void)snprintf(detail, sizeof(detail),
                               "module=libunity.so name=%s slot=%p value=%p "
                               "find=%s expected=%p", names[name_index],
                               (void *)slot, (void *)value,
                               nxloader_result_string(slot_result),
                               name_index == 0
                                   ? (void *)(uintptr_t)dfu_import_guest_dlopen
                                   : name_index == 1
                                         ? (void *)(uintptr_t)dfu_import_guest_dlsym
                                         : (void *)(uintptr_t)dfu_import_guest_dlclose);
                dfu_diag_emit("guest-dl-relocation", detail);
            }
        }
    }
    runtime->receipt.resolved = 1;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_RESOLVE);
    return NXLOADER_OK;
}

typedef struct runtime_unity_resolver_context {
    dfu_runtime_module *unity;
    dfu_runtime_module *il2cpp;
} runtime_unity_resolver_context;

static void *runtime_unity_resolver_map(void *userdata, uint64_t vma,
                                        size_t size)
{
    runtime_unity_resolver_context *context = userdata;
    if (!context || !context->unity || !context->unity->module)
        return NULL;
    return nxloader_module_vma_to_pointer(context->unity->module, vma, size);
}

static nxloader_result runtime_unity_resolver_lookup(void *userdata,
                                                     const char *name,
                                                     uintptr_t *address)
{
    runtime_unity_resolver_context *context = userdata;
    if (!context || !context->il2cpp || !context->il2cpp->module)
        return NXLOADER_EINVAL;
    return nxloader_module_find_export(context->il2cpp->module, name, address);
}

static void runtime_unity_resolver_event(
    void *userdata, uint64_t callsite_vma, const char *name,
    uint64_t slot_vma, uintptr_t address, dfu_unity_resolver_action action)
{
    char detail[320];
    const char *action_name = "unknown";
    (void)userdata;
    if (action == DFU_UNITY_RESOLVER_ACTION_WRITE)
        action_name = "write";
    else if (action == DFU_UNITY_RESOLVER_ACTION_PRESERVE)
        action_name = "preserve";
    else if (action == DFU_UNITY_RESOLVER_ACTION_OPTIONAL_MISSING)
        action_name = "optional-missing";
    (void)snprintf(detail, sizeof(detail),
                   "call-site=0x%llx name=%s slot-vma=0x%llx export=%p "
                   "action=%s",
                   (unsigned long long)callsite_vma,
                   name ? name : "(null)", (unsigned long long)slot_vma,
                   (void *)address, action_name);
    dfu_diag_emit("unity-resolver-entry", detail);
}

static nxloader_result runtime_populate_unity_resolver(dfu_runtime *runtime)
{
    dfu_runtime_module *unity;
    dfu_runtime_module *il2cpp;
    runtime_unity_resolver_context context;
    dfu_unity_resolver_contract contract;
    dfu_unity_resolver_report report;
    char summary[384];
    nxloader_result result;

    if (!runtime)
        return NXLOADER_EINVAL;
    unity = find_runtime_module(runtime, "libunity.so");
    il2cpp = find_runtime_module(runtime, "libil2cpp.so");
    if (!unity || !il2cpp)
        return NXLOADER_EUNRESOLVED;
    if (!runtime->family || !runtime->family->unity_resolver_supported) {
        dfu_diag_emit("unity-resolver", "unsupported-build-family");
        return NXLOADER_EUNSUPPORTED;
    }
    context.unity = unity;
    context.il2cpp = il2cpp;
    memset(&contract, 0, sizeof(contract));
    contract.struct_size = sizeof(contract);
    contract.build_id_matches = 1;
    contract.resolver_start_vma = runtime->family->unity_resolver_start_vma;
    contract.resolver_end_vma = runtime->family->unity_resolver_end_vma;
    contract.dlsym_helper_vma =
        runtime->family->unity_resolver_dlsym_helper_vma;
    contract.table_start_vma =
        runtime->family->unity_resolver_table_start_vma;
    contract.table_end_vma = runtime->family->unity_resolver_table_end_vma;
    contract.expected_requests = runtime->family->unity_resolver_expected_requests;
    contract.userdata = &context;
    contract.map = runtime_unity_resolver_map;
    contract.lookup = runtime_unity_resolver_lookup;
    contract.event = runtime_unity_resolver_event;
    memset(&report, 0, sizeof(report));
    report.struct_size = sizeof(report);
    dfu_diag_set_last_operation("libunity.so:generic-resolver-populate");
    result = dfu_unity_resolver_populate(&contract, &report);
    runtime->receipt.unity_resolver_requests = report.requests;
    runtime->receipt.unity_resolver_exports_present = report.exports_present;
    runtime->receipt.unity_resolver_exports_missing = report.exports_missing;
    runtime->receipt.unity_resolver_optional_missing = report.optional_missing;
    runtime->receipt.unity_resolver_slots_written = report.slots_written;
    runtime->receipt.unity_resolver_slots_preserved = report.slots_preserved;
    runtime->receipt.unity_resolver_repeated = report.repeated;
    (void)snprintf(summary, sizeof(summary),
                   "family=%s build-id=%s start=0x%llx end=0x%llx helper=0x%llx "
                   "table=[0x%llx,0x%llx) requests=%zu exports-present=%zu "
                   "exports-missing=%zu optional-missing=%zu slots-written=%zu "
                   "slots-preserved=%zu repeated=%zu status=%s",
                   runtime->family->name, runtime->family->libunity_build_id,
                   (unsigned long long)
                       runtime->family->unity_resolver_start_vma,
                   (unsigned long long)
                       runtime->family->unity_resolver_end_vma,
                   (unsigned long long)
                       runtime->family->unity_resolver_dlsym_helper_vma,
                   (unsigned long long)
                       runtime->family->unity_resolver_table_start_vma,
                   (unsigned long long)
                       runtime->family->unity_resolver_table_end_vma,
                   report.requests, report.exports_present,
                   report.exports_missing, report.optional_missing,
                   report.slots_written, report.slots_preserved,
                   report.repeated, nxloader_result_string(result));
    dfu_diag_emit("unity-resolver-summary", summary);
    if (result != NXLOADER_OK) {
        char detail[768];
        (void)snprintf(detail, sizeof(detail),
                       "family=%s result=%s predicate=%s index=%zu parsed=%zu "
                       "expected=%zu last-call-site=0x%llx name-vma=0x%llx "
                       "slot-vma=0x%llx name=%s",
                       runtime->family ? runtime->family->name : "UNKNOWN",
                       nxloader_result_string(result),
                       report.failure_reason[0] ? report.failure_reason
                                                : "unknown",
                       report.failure_index, report.parsed_requests,
                       report.expected_requests,
                       (unsigned long long)report.failure_callsite_vma,
                       (unsigned long long)report.failure_name_vma,
                       (unsigned long long)report.failure_slot_vma,
                       report.last_name[0] ? report.last_name : "(none)");
        dfu_diag_emit("unity-resolver-failure", detail);
    }
    return result;
}

void dfu_runtime_config_init(dfu_runtime_config *config)
{
    if (!config)
        return;
    memset(config, 0, sizeof(*config));
    config->payload_dir = "private/phase001-apk/lib/arm64-v8a";
    config->files_dir = "/tmp/dfu-files";
    config->cache_dir = "/tmp/dfu-cache";
    config->package_name = "com.dfworkshop.daggerfallunity";
    config->frames = 1;
    config->graphics = 1;
    config->continue_after_present = 0;
    config->max_seconds = 0;
    dfu_memory_policy_init(&config->memory_policy);
}

static void runtime_install_bionic_locale_defaults(void)
{
    /* Gunbrick's active Unity/Bionic path forces the invariant POSIX locale
     * before guest startup.  The Android payload imports setlocale/newlocale
     * using Bionic semantics; inheriting ArkOS/EmulationStation's C.UTF-8
     * environment crosses a different glibc locale boundary.  Keep this
     * correction process-wide and early, before any guest constructor or JNI
     * call can observe the host locale. */
    (void)setenv("LANG", "C", 1);
    (void)setenv("LC_ALL", "C", 1);
}

nxloader_result dfu_runtime_create(const dfu_runtime_config *config,
                                   dfu_runtime **out_runtime)
{
    dfu_runtime *runtime;
    if (!config || !out_runtime)
        return NXLOADER_EINVAL;
    *out_runtime = NULL;
    runtime_install_bionic_locale_defaults();
    if (config->diagnostic_receipt_path &&
        dfu_diag_start(config->diagnostic_receipt_path) != 0)
        return NXLOADER_EIO;
    runtime = calloc(1, sizeof(*runtime));
    if (!runtime)
        return NXLOADER_ENOMEM;
    runtime->config = *config;
    /* Production pacing is selected once, before family admission. Do not
     * override it in family tables or in the common render-loop setup. */
    if (dfu_frame_pacing_parse(getenv("DFU_FRAME_PACING"),
                               &runtime->pacing_mode) != 0) {
        fprintf(stderr, "DFU_FRAME_PACING error=invalid-mode\n");
        free(runtime);
        return NXLOADER_EINVAL;
    }
    fprintf(stderr, "DFU_FRAME_PACING mode=%s period_ns=%" PRIu64 "\n",
            dfu_frame_pacing_mode_string(runtime->pacing_mode),
            runtime->pacing_mode == DFU_FRAME_PACING_CORRECTED_30
                ? DFU_FRAME_PACING_30_PERIOD_NS : DFU_RENDER_PERIOD_NS);
    runtime->memory_policy = config->memory_policy;
    if (runtime->config.frames < 0)
        runtime->config.frames = 1;
    /* A zero frame count is an explicit indefinite-run sentinel.  A positive
     * time limit remains authoritative for an observe-only run.  Positive
     * frame requests retain the existing finite safety caps; do not silently
     * reduce a long-run request to the ordinary sustained-frame cap when a
     * time limit is present. */
    if (runtime->config.max_seconds <= 0) {
        if (runtime->config.continue_after_present) {
            if (runtime->config.frames > (int)DFU_RUNTIME_MAX_SUSTAINED_FRAMES)
                runtime->config.frames = DFU_RUNTIME_MAX_SUSTAINED_FRAMES;
        } else if (runtime->config.frames > (int)DFU_RUNTIME_MAX_FRAMES) {
            runtime->config.frames = DFU_RUNTIME_MAX_FRAMES;
        }
    }
    runtime->receipt.struct_size = sizeof(runtime->receipt);
    runtime->receipt.first_failure = NXLOADER_OK;
    runtime->receipt.process_arch = nxloader_process_arch();
    dfu_auto_import_init(&runtime->auto_import);
    dfu_osk_init(&runtime->osk);
    dfu_render_target_diag_init(&runtime->render_target_diag);
    dfu_guest_handle_registry_init(&runtime->guest_handles);
    dfu_graphics_status_init(&runtime->receipt.graphics);
    *out_runtime = runtime;
    return NXLOADER_OK;
}

nxloader_result dfu_runtime_prepare(dfu_runtime *runtime)
{
    nxloader_result result;
    if (!runtime)
        return NXLOADER_EINVAL;
    /* A failed startup may own partially mapped modules/hooks. Re-entering
     * preparation would overwrite their owners. Retry with a fresh runtime;
     * no generic in-process Unity restart or live rollback is implied. */
    if (runtime->receipt.first_failure != NXLOADER_OK)
        return runtime->receipt.first_failure;
    if (runtime->prepared)
        return NXLOADER_OK;
    /* Every graphics provider is opened with dlopen after guest code has already
     * run, so a missing one used to surface as a failed present or, worse, as a
     * silent fallback that can never show a frame. Name it here instead. */
    if (runtime->config.graphics && dfu_preflight_check(0) != 0) {
        runtime_fail(runtime, NXLOADER_ECALLBACK, "host-dependencies",
                     "host graphics providers are missing");
        return NXLOADER_ECALLBACK;
    }
    dfu_jni_init();
    dfu_jni_set_paths(runtime->config.payload_dir, runtime->config.files_dir,
                      runtime->config.cache_dir, runtime->config.package_name);
    {
        char data_root[2048];
        char asset_root[2048];
        const char *configured_root = getenv("DFU_OWNER_DATA_ROOT");
        const char *configured_asset_root = getenv("DFU_ASSET_ROOT");
        if (configured_root && *configured_root) {
            dfu_bionic_set_data_root(configured_root);
        } else if (runtime->config.payload_dir) {
            (void)snprintf(data_root, sizeof(data_root), "%s/assets/bin/Data",
                           runtime->config.payload_dir);
            dfu_bionic_set_data_root(data_root);
        } else {
            dfu_bionic_set_data_root(NULL);
        }
        if (configured_asset_root && *configured_asset_root) {
            dfu_bionic_set_asset_root(configured_asset_root);
        } else {
            int written = runtime->config.files_dir
                              ? snprintf(asset_root, sizeof(asset_root),
                                         "%s/DaggerfallUnity/assets",
                                         runtime->config.files_dir)
                              : -1;
            if (written >= 0 && (size_t)written < sizeof(asset_root))
                dfu_bionic_set_asset_root(asset_root);
            else
                dfu_bionic_set_asset_root(NULL);
        }
    }
    result = runtime_map_and_relocate(runtime);
    if (result != NXLOADER_OK)
        return result;
    dfu_import_runtime_hooks hooks = {
        .userdata = runtime,
        .dlopen = runtime_dlopen,
        .dlsym = runtime_dlsym,
        .dlclose = runtime_dlclose,
        .dlerror = runtime_dlerror,
        .dladdr = runtime_dladdr,
        .dl_iterate_phdr = runtime_dl_iterate_phdr,
    };
    dfu_imports_set_runtime_hooks(&hooks);
    result = runtime_register_and_resolve(runtime);
    if (result != NXLOADER_OK)
        return result;
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_RESOLVE) {
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_RESOLVE;
        runtime->prepared = 1;
        return NXLOADER_OK;
    }
    {
        dfu_runtime_module *il2cpp = find_runtime_module(runtime,
                                                         "libil2cpp.so");
        if (!il2cpp) {
            runtime_fail(runtime, NXLOADER_EBOUNDS, "streaming-assets-path",
                         "libil2cpp module unavailable");
            return NXLOADER_EBOUNDS;
        }
        result = dfu_streaming_assets_arm(
            il2cpp->path, il2cpp->module, runtime->config.files_dir,
            runtime->family);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "streaming-assets-path",
                         "exact Application.streamingAssetsPath producer hook failed");
            return result;
        }
    }
    if (dfu_perf_terrain_profile_requires_arm()) {
        dfu_runtime_module *il2cpp = find_runtime_module(runtime,
                                                         "libil2cpp.so");
        if (!il2cpp) {
            result = dfu_perf_terrain_profile_arm(NULL, NULL);
            if (!dfu_perf_terrain_profile_is_phase51()) {
                runtime_fail(runtime, NXLOADER_EBOUNDS, "terrain-profile",
                             "libil2cpp module unavailable");
                return NXLOADER_EBOUNDS;
            }
        } else {
            result = dfu_perf_terrain_profile_arm(il2cpp->path,
                                                  il2cpp->module);
            if (result != NXLOADER_OK) {
                runtime_fail(runtime, result, "terrain-profile",
                             "exact terrain owner setting guard or hook failed");
                return result;
            }
        }
    }
    if (dfu_perf_terrain_profile_global_render_320x240_active()) {
        dfu_runtime_module *il2cpp = find_runtime_module(runtime,
                                                         "libil2cpp.so");
        if (!il2cpp || !runtime->family ||
            dfu_render_target_diag_configure(
                &runtime->render_target_diag, il2cpp ? il2cpp->path : NULL,
                il2cpp ? il2cpp->module : NULL,
                runtime->family->libil2cpp_build_id) != NXLOADER_OK)
            dfu_diag_emit("phase52-render-target",
                          "state=unavailable exact-libil2cpp-managed-target-contract");
    }
    if (dfu_exception_probe_requested()) {
        dfu_runtime_module *il2cpp = find_runtime_module(runtime,
                                                         "libil2cpp.so");
        if (!il2cpp) {
            runtime_fail(runtime, NXLOADER_EBOUNDS, "exception-probe",
                         "libil2cpp module unavailable");
            return NXLOADER_EBOUNDS;
        }
        result = dfu_exception_probe_arm(il2cpp->path, il2cpp->module);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "exception-probe",
                         "exact managed throw helper guard or hook failed");
            return result;
        }
    }
    if (dfu_managed_startup_probe_requested()) {
        dfu_runtime_module *il2cpp = find_runtime_module(runtime,
                                                         "libil2cpp.so");
        if (!il2cpp) {
            runtime_fail(runtime, NXLOADER_EBOUNDS, "managed-startup-probe",
                         "libil2cpp module unavailable");
            return NXLOADER_EBOUNDS;
        }
        result = dfu_managed_startup_probe_arm(il2cpp->path,
                                               il2cpp->module);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "managed-startup-probe",
                         "exact managed startup entry guard or hook failed");
            return result;
        }
    }
    if (dfu_input_observation_probe_requested()) {
        dfu_runtime_module *il2cpp = find_runtime_module(runtime,
                                                         "libil2cpp.so");
        if (!il2cpp) {
            runtime_fail(runtime, NXLOADER_EBOUNDS,
                         "input-observation-probe",
                         "libil2cpp module unavailable");
            return NXLOADER_EBOUNDS;
        }
        result = dfu_input_observation_probe_arm(il2cpp->path,
                                                 il2cpp->module);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "input-observation-probe",
                         "exact input owner-build guard or hook failed");
            return result;
        }
    }
    /* The live list-mode correction always needs the exact owner ListBox.Draw
     * hook.  Normal sessions also install the late InputManager.OnGUI cursor
     * synchronizer; the read-only observation probe owns that OnGUI entry when
     * requested, so only the Draw hook is installed in probe sessions. */
    {
        dfu_runtime_module *il2cpp = find_runtime_module(runtime,
                                                         "libil2cpp.so");
        int required = runtime_family_requires_ui_owner_hooks(runtime->family);
        int include_on_gui = !dfu_input_observation_probe_requested();

        if (!il2cpp && required) {
            result = NXLOADER_EBOUNDS;
            runtime_fail(runtime, result, "ui-snap-owner-hook",
                         "required libil2cpp module unavailable");
            return result;
        }
        if (il2cpp) {
            result = dfu_input_observation_probe_requested()
                         ? dfu_ui_snap_arm_listbox_draw(il2cpp->path,
                                                        il2cpp->module)
                         : dfu_ui_snap_arm(il2cpp->path, il2cpp->module);
            if (result != NXLOADER_OK && required) {
                runtime_fail(
                    runtime, result, "ui-snap-owner-hook",
                    "required exact profile, guard, or owner hook installation failed");
                return result;
            }
            if (result != NXLOADER_OK)
                dfu_diag_emit("ui-snap-owner-hook",
                              "state=unavailable live-list-correction=disabled");
#if defined(__aarch64__)
            else if (required &&
                     !dfu_ui_snap_owner_hooks_are_armed(include_on_gui)) {
                result = NXLOADER_EUNSUPPORTED;
                runtime_fail(
                    runtime, result, "ui-snap-owner-hook",
                    "required owner hook did not reach the armed state");
                return result;
            }
#else
            (void)include_on_gui;
#endif
        }
    }
    {
        const char *owner_input_probe = getenv("DFU_OWNER_INPUT_PROBE");

        if (owner_input_probe && strcmp(owner_input_probe, "1") == 0) {
            dfu_runtime_module *unity = find_runtime_module(runtime,
                                                             "libunity.so");

            if (!unity || !runtime->family ||
                runtime->family->family != DFU_BUILD_FAMILY_STOCK_V1_1_1_9) {
                runtime_fail(runtime, NXLOADER_EUNSUPPORTED,
                             "owner-input-probe",
                             "exact libunity owner build unavailable");
                return NXLOADER_EUNSUPPORTED;
            }
            dfu_diag_emit("owner-input-probe",
                          "sync-stop=ready mode=outer-ptrace read-only=1");
            if (raise(SIGSTOP) != 0) {
                runtime_fail(runtime, NXLOADER_ESTATE,
                             "owner-input-probe",
                             "ptrace synchronization stop failed");
                return NXLOADER_ESTATE;
            }
            dfu_diag_emit("owner-input-probe", "sync-stop=resumed");
        }
    }
    dfu_diag_stage_enter(DFU_DIAG_STAGE_FINALIZE);
    for (size_t index = 0; index < runtime->module_count; ++index) {
        dfu_diag_set_last_operation(runtime->modules[index].name);
        result = nxloader_module_finalize(runtime->modules[index].module);
        if (result != NXLOADER_OK) {
            runtime_fail(runtime, result, "finalize", runtime->modules[index].name);
            return result;
        }
    }
    result = runtime_populate_unity_resolver(runtime);
    if (result != NXLOADER_OK) {
        runtime_fail(runtime, result, "unity-resolver",
                     "generic resolver population failed");
        return result;
    }
    runtime->receipt.finalized = 1;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_FINALIZE);
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_FINALIZE) {
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_FINALIZE;
        runtime->prepared = 1;
        return NXLOADER_OK;
    }
    runtime->prepared = 1;
    return NXLOADER_OK;
}

static nxloader_result runtime_call_native_loader(dfu_runtime *runtime)
{
    typedef int (*native_loader_fn)(void *, void *, void *);
    native_loader_fn function;
    void *loader_class;
    void *loader_path;
    int scope;
    int loaded;
    dfu_diag_stage_enter(DFU_DIAG_STAGE_NATIVE_LOADER);
    dfu_diag_emit("native-loader-entry", "1");
    dfu_diag_emit("native-loader-library-path", runtime->config.payload_dir);
    dfu_diag_set_last_operation("JNI.FindClass:com/unity3d/player/NativeLoader");
    function = (native_loader_fn)dfu_jni_find_native_for_class(
        "com/unity3d/player/NativeLoader", "load", "(Ljava/lang/String;)Z");
    if (!function)
        function = (native_loader_fn)dfu_jni_find_native(
            "load", "(Ljava/lang/String;)Z");
    if (!function) {
        runtime_jni_failure("com/unity3d/player/NativeLoader", "load",
                            "(Ljava/lang/String;)Z", "native-lookup",
                            "native-loader");
        return NXLOADER_EUNRESOLVED;
    }
    scope = dfu_jni_ref_scope_begin();
    loader_class = dfu_jni_find_class("com/unity3d/player/NativeLoader");
    dfu_diag_set_last_operation("NativeLoader.load");
    loader_path = dfu_jni_new_string(runtime->config.payload_dir);
    loaded = loader_class && loader_path &&
             function(dfu_jni_env(), loader_class, loader_path);
    if (scope >= 0)
        dfu_jni_ref_scope_end(scope);
    if (!loaded)
        return NXLOADER_ECALLBACK;
    runtime->receipt.native_loader = 1;
    dfu_diag_emit("native-loader-complete", "1");
    runtime_memory_sample("after-native-loader");
    dfu_diag_stage_pass(DFU_DIAG_STAGE_NATIVE_LOADER);
    return NXLOADER_OK;
}

static void runtime_configure_il2cpp_thread_hooks(dfu_runtime *runtime)
{
    typedef void *(*domain_get_fn)(void);
    typedef void *(*thread_attach_fn)(void *);
    dfu_runtime_module *il2cpp;
    uintptr_t domain_get_address = 0;
    uintptr_t thread_attach_address = 0;
    domain_get_fn domain_get = NULL;
    thread_attach_fn thread_attach = NULL;

    if (!runtime)
        return;
    il2cpp = find_runtime_module(runtime, "libil2cpp.so");
    if (il2cpp && il2cpp->module &&
        nxloader_module_find_export(il2cpp->module, "il2cpp_domain_get",
                                     &domain_get_address) == NXLOADER_OK &&
        nxloader_module_find_export(il2cpp->module, "il2cpp_thread_attach",
                                    &thread_attach_address) == NXLOADER_OK) {
        domain_get = (domain_get_fn)(uintptr_t)domain_get_address;
        thread_attach = (thread_attach_fn)(uintptr_t)thread_attach_address;
    }
    dfu_jni_set_il2cpp_thread_hooks(
        (dfu_jni_il2cpp_domain_get_fn)domain_get,
        (dfu_jni_il2cpp_thread_attach_fn)thread_attach);
    if (domain_get && thread_attach)
        dfu_diag_emit("il2cpp-choreographer-thread", "domain/thread hooks ready");
    else
        dfu_diag_emit("il2cpp-choreographer-thread", "hooks unavailable");
}

static nxloader_result runtime_force_disable_unity_swappy(
    dfu_runtime *runtime)
{
    dfu_runtime_module *unity;
    unsigned char *selector;
    volatile unsigned char *force_disabled;
    char value[160];

    if (!runtime || !runtime->config.graphics ||
        !runtime->receipt.graphics.sdl_window_created)
        return NXLOADER_OK;
    unity = find_runtime_module(runtime, "libunity.so");
    if (!unity || !runtime->family ||
        !runtime->family->swappy_wait_fallback_supported) {
        dfu_diag_emit("swappy-force-disabled",
                      "skipped-unsupported-build-family");
        return NXLOADER_OK;
    }

    if (runtime->family->swappy_wait_fallback_supported &&
        !runtime->family->swappy_force_disable_supported) {
        uint32_t actual_guard = 0;
        const uint32_t *guard = nxloader_module_vma_to_pointer(
            unity->module, runtime->family->swappy_wait_caller_vma,
            sizeof(actual_guard));
        if (!guard || !runtime->family->swappy_wait_caller_vma ||
            !runtime->family->swappy_wait_state_before_condition ||
            !runtime->family->swappy_wait_caller_guard) {
            dfu_diag_emit("swappy-wait-fallback", "contract-invalid");
            return NXLOADER_EBOUNDS;
        }
        memcpy(&actual_guard, guard, sizeof(actual_guard));
        if (actual_guard != runtime->family->swappy_wait_caller_guard) {
            dfu_diag_emit("swappy-wait-fallback", "guard-failed");
            return NXLOADER_EBOUNDS;
        }
        if (dfu_bionic_enable_swappy_wait_fallback_for(
                (uintptr_t)runtime->family->swappy_wait_caller_vma,
                (uintptr_t)runtime->family->swappy_wait_state_before_condition) !=
            0) {
            dfu_diag_emit("swappy-wait-fallback", "enable-failed");
            return NXLOADER_ECALLBACK;
        }
        runtime->receipt.swappy_wait_fallback_enabled = 1;
        dfu_diag_set_last_operation("libunity.so:family-swappy-wait-fallback");
        (void)snprintf(value, sizeof(value),
                       "build-id=%s caller-vma=0x%llx state-before-condition=0x%llx guard=0x%08x",
                       runtime->family->libunity_build_id,
                       (unsigned long long)
                           runtime->family->swappy_wait_caller_vma,
                       (unsigned long long)
                           runtime->family->swappy_wait_state_before_condition,
                       runtime->family->swappy_wait_caller_guard);
        dfu_diag_emit("swappy-wait-fallback", value);
        return NXLOADER_OK;
    }

    if (!runtime->family->swappy_force_disable_supported) {
        dfu_diag_emit("swappy-force-disabled",
                      "skipped-unsupported-build-family");
        return NXLOADER_OK;
    }

    /* The byte is writable .bss state in this exact Unity 2022.3.62f3
     * libunity. Verify the nearby wrapper instruction before touching it so a
     * matching note cannot accidentally authorize an incompatible image. */
    selector = nxloader_module_vma_to_pointer(unity->module,
                                               runtime->family->swappy_selector_vma,
                                               sizeof(uint32_t));
    /* O byte vive em .bss gravavel: a consulta simples tambem devolveria um
     * buraco PROT_NONE ou uma pagina RELRO que a protecao final tornou somente
     * leitura, entao a escrita e' autorizada pelo contrato de faixa gravavel, e
     * nao pelo fato de o endereco resolver. */
    force_disabled = (volatile unsigned char *)
        nxloader_module_vma_to_write_pointer(
            unity->module, runtime->family->swappy_force_disabled_vma,
            sizeof(*force_disabled));
    if (!selector || !force_disabled ||
        memcmp(selector, "\xfe\x4f\xbf\xa9", sizeof(uint32_t)) != 0) {
        dfu_diag_emit("swappy-force-disabled", "guard-failed");
        return NXLOADER_EBOUNDS;
    }
    dfu_diag_set_last_operation("libunity.so:swappy-force-disabled");
    unsigned char previous = *force_disabled;
    *force_disabled = 1;
    runtime->receipt.swappy_force_disabled = 1;
    dfu_bionic_enable_swappy_wait_fallback();
    runtime->receipt.swappy_wait_fallback_enabled = 1;
    (void)snprintf(value, sizeof(value),
                   "build-id=%s vma=0x%llx previous=%u current=1",
                   runtime->family->libunity_build_id,
                   (unsigned long long)
                       runtime->family->swappy_force_disabled_vma,
                   (unsigned)previous);
    dfu_diag_emit("swappy-force-disabled", value);
    return NXLOADER_OK;
}

static int64_t runtime_monotonic_nanos(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (int64_t)now.tv_sec * INT64_C(1000000000) + now.tv_nsec;
}

static int runtime_frame_milestone(uint64_t frame)
{
    return frame == 1 || frame == 2 || frame == 3 || frame == 10 ||
           frame == 30 || frame == 60 || frame == 120 || frame == 300 ||
           frame == 1800 || frame == 3600 || frame == 7200 ||
           frame == 10800 || frame == 18000;
}

static int runtime_phase19_trace_enabled(void)
{
    const char *flag = getenv("DFU_PHASE19_BLACK_TRACE");

    return flag && strcmp(flag, "1") == 0;
}

static int runtime_phase19_trace_milestone(uint64_t frame)
{
    return frame == 1 || frame == 2 || frame == 3 || frame == 10 ||
           frame == 30 || frame == 60 || frame == 120 ||
           (frame > 120 && frame <= 6000 && frame % 300 == 0);
}

typedef struct runtime_frame_loop_context {
    dfu_runtime *runtime;
    int (*render)(void *, void *);
    void *env;
    void *player;
    uint64_t observed_quit_events;
    uint64_t input_phase_pump_sequence;
    int event_pump_reported;
} runtime_frame_loop_context;

static int runtime_visible_handshake_requested(void)
{
    const char *value = getenv("DFU_VISIBLE_HANDSHAKE");
    return value && strcmp(value, "1") == 0;
}

static int runtime_manual_interactive_mode(void)
{
    const char *phase9 = getenv("DFU_PHASE9_MANUAL_MODE");
    const char *phase12 = getenv("DFU_PHASE12_MANUAL_MODE");
    const char *phase25 = getenv("DFU_PHASE25_MODE");

    return (phase9 && strcmp(phase9, "1") == 0) ||
           (phase12 && strcmp(phase12, "1") == 0) ||
           (phase25 && strcmp(phase25, "1") == 0);
}

static int runtime_wait_after_first_present(void *opaque)
{
    runtime_frame_loop_context *context = opaque;
    const char *confirm_file;
    int64_t wait_start_ns;
    int64_t resume_ns;
    struct timespec delay = { 0, 100000000L };
    char detail[512];

    if (!context || !context->runtime)
        return -1;
    if (!runtime_visible_handshake_requested())
        return 0;
    confirm_file = getenv("DFU_VISIBLE_CONFIRM_FILE");
    if (!confirm_file || !*confirm_file) {
        dfu_diag_emit("visible-handshake",
                      "state=failed reason=confirmation-file-missing");
        return -1;
    }

    wait_start_ns = runtime_monotonic_nanos();
    (void)snprintf(detail, sizeof(detail),
                   "state=waiting file=%s start_ns=%" PRId64,
                   confirm_file, wait_start_ns);
    dfu_diag_emit("visible-handshake", detail);
    for (;;) {
        if (access(confirm_file, F_OK) == 0)
            break;
        if (nanosleep(&delay, NULL) != 0 && errno != EINTR) {
            dfu_diag_emit("visible-handshake",
                          "state=failed reason=confirmation-file-check");
            return -1;
        }
    }
    resume_ns = runtime_monotonic_nanos();
    (void)snprintf(detail, sizeof(detail),
                   "state=resumed file=%s start_ns=%" PRId64
                   " resume_ns=%" PRId64 " waited_ns=%" PRId64,
                   confirm_file, wait_start_ns, resume_ns,
                   resume_ns >= wait_start_ns ? resume_ns - wait_start_ns : 0);
    dfu_diag_emit("visible-handshake", detail);
    return 0;
}

static void runtime_copy_event_receipt(runtime_frame_loop_context *context,
                                       uint64_t events_pumped,
                                       uint64_t quit_events,
                                       uint64_t focus_lost_events,
                                       uint64_t focus_gained_events,
                                       uint64_t device_removed_events)
{
    dfu_runtime *runtime;
    if (!context || !(runtime = context->runtime))
        return;
    runtime->receipt.sdl_events_pumped = events_pumped;
    runtime->receipt.sdl_quit_events = quit_events;
    runtime->receipt.sdl_focus_lost_events = focus_lost_events;
    runtime->receipt.sdl_focus_gained_events = focus_gained_events;
    runtime->receipt.sdl_device_removed_events = device_removed_events;
    runtime->receipt.graphics.sdl_events_pumped = events_pumped;
    runtime->receipt.graphics.sdl_quit_events = quit_events;
    runtime->receipt.graphics.sdl_focus_lost_events = focus_lost_events;
    runtime->receipt.graphics.sdl_focus_gained_events = focus_gained_events;
    runtime->receipt.graphics.sdl_device_removed_events = device_removed_events;
}

static int runtime_loop_pump_events(void *opaque)
{
    runtime_frame_loop_context *context = opaque;
    dfu_runtime *runtime;
    uint64_t events_pumped = 0;
    uint64_t quit_events = 0;
    uint64_t focus_lost_events = 0;
    uint64_t focus_gained_events = 0;
    uint64_t device_removed_events = 0;
    uint64_t frame;
    uint64_t pump;
    const char *phase;
    char phase_detail[160];
    int result;
    if (!context || !(runtime = context->runtime) || !runtime->config.graphics)
        return 0;
    frame = runtime->receipt.native_render_iterations + 1u;
    pump = ++context->input_phase_pump_sequence;
    phase = (pump & 1u) != 0u ? "pre" : "post";
    dfu_input_observation_probe_set_runtime_phase(frame, phase, pump);
    if (dfu_diag_is_active() &&
        (pump <= UINT64_C(512) || pump % UINT64_C(60) == 0u)) {
        (void)snprintf(phase_detail, sizeof(phase_detail),
                       "frame=%" PRIu64 " phase=%s pump=%" PRIu64,
                       frame, phase, pump);
        dfu_diag_emit("input-phase", phase_detail);
    }
    result = dfu_graphics_pump_events(
        &events_pumped, &quit_events, &focus_lost_events,
        &focus_gained_events, &device_removed_events);
    if (result == DFU_GRAPHICS_PUMP_QUIT) {
        runtime_copy_event_receipt(context, events_pumped, quit_events,
                                   focus_lost_events, focus_gained_events,
                                   device_removed_events);
        dfu_diag_emit("graceful-exit",
                      "boundary=frame-loop-pump result=quit");
        return 1;
    }
    if (result != 0) {
        if (result == DFU_GRAPHICS_PUMP_AUTOMATED_ABORT) {
            dfu_diag_emit("automated-input",
                          "state=stopped reason=bounded-diagnostic-timeout");
            return -1;
        }
        if (!context->event_pump_reported) {
            dfu_diag_emit("sdl-event-pump", "unavailable");
            context->event_pump_reported = 1;
        }
        return 0;
    }
    runtime_copy_event_receipt(context, events_pumped, quit_events,
                               focus_lost_events, focus_gained_events,
                               device_removed_events);
    runtime->receipt.sdl_event_pump_available =
        runtime->receipt.graphics.sdl_event_pump_available;
    if (!context->event_pump_reported) {
        char detail[192];
        (void)snprintf(detail, sizeof(detail),
                       "available=%d events=%" PRIu64,
                       runtime->receipt.sdl_event_pump_available,
                       events_pumped);
        dfu_diag_emit("sdl-event-pump", detail);
        context->event_pump_reported = 1;
    }
    if (quit_events > context->observed_quit_events) {
        context->observed_quit_events = quit_events;
        dfu_diag_emit("sdl-event", "quit");
        return 1;
    }
    return 0;
}

static int runtime_loop_render(void *opaque)
{
    runtime_frame_loop_context *context = opaque;
    dfu_runtime *runtime;
    uint64_t frame;
    int render_return;
    int64_t start_ns;
    int64_t return_ns;
    char detail[256];
    dfu_frame_timing_scope native_render_timing;
    if (!context || !(runtime = context->runtime) || !context->render)
        return -1;
    frame = runtime->receipt.native_render_iterations + 1;
    dfu_alloc_stats_log_throttled("render");
    dfu_input_observation_probe_set_runtime_phase(
        frame, "render", context->input_phase_pump_sequence);
    dfu_exception_probe_set_frame(frame);
    dfu_automated_input_manual_capture_poll();
    if (runtime_low_memory_requested()) {
        unsigned before = runtime->receipt.low_memory_deliveries;
        runtime_low_memory_callback(runtime);
        fprintf(stderr, "dfu-low-memory requested=1 deliveries=%u->%u frame=%llu\n",
                before, runtime->receipt.low_memory_deliveries,
                (unsigned long long)frame);
    }
    (void)dfu_memory_monitor(&runtime->memory_policy, (unsigned)frame,
                             runtime_low_memory_callback, runtime);
    runtime_memory_sample("before-render");
    dfu_diag_stage_enter(DFU_DIAG_STAGE_RENDER);
    dfu_diag_set_last_operation("UnityPlayer.nativeRender");
    start_ns = runtime_monotonic_nanos();
    if (runtime_phase19_trace_milestone(frame) &&
        runtime_phase19_trace_enabled()) {
        (void)snprintf(detail, sizeof(detail),
                       "frame=%" PRIu64 " start_ns=%" PRId64,
                       frame, start_ns);
        dfu_automated_input_trace_event("RUNTIME", "nativeRender-start",
                                        detail);
    }
    if (dfu_diag_is_active() && runtime_frame_milestone(frame)) {
        (void)snprintf(detail, sizeof(detail),
                       "frame=%" PRIu64 " start_ns=%" PRId64,
                       frame, start_ns);
        dfu_diag_emit("native-render-start", detail);
    }
    dfu_render_target_diag_before_render(&runtime->render_target_diag, frame);
    dfu_frame_timing_begin(&native_render_timing,
                           DFU_FRAME_TIMING_NATIVE_RENDER);
    dfu_present_queue_bind_target();
    render_return = context->render(context->env, context->player);
    dfu_frame_timing_end(&native_render_timing);
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    if (render_return)
        dfu_graphics_note_native_render_ready();
#endif
    dfu_render_target_diag_after_render(&runtime->render_target_diag, frame,
                                        render_return);
    return_ns = runtime_monotonic_nanos();
    dfu_perf_observatory_note_native_render(
        frame, render_return != 0, start_ns > 0 ? (uint64_t)start_ns : 0,
        return_ns > 0 ? (uint64_t)return_ns : 0);
    runtime->receipt.native_render_return = render_return != 0;
    runtime->receipt.native_render_called = 1;
    runtime->receipt.native_render_iterations = frame;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_RENDER);
    (void)snprintf(detail, sizeof(detail),
                   "frame=%" PRIu64 " return=%d start_ns=%" PRId64
                   " return_ns=%" PRId64,
                   frame, render_return != 0, start_ns, return_ns);
    dfu_diag_emit("native-render-return", detail);
    if (runtime_phase19_trace_milestone(frame) &&
        runtime_phase19_trace_enabled())
        dfu_automated_input_trace_event("RUNTIME", "nativeRender-return",
                                        detail);
    if (render_return) {
        dfu_frame_timing_scope keyboard_focus_timing;
        dfu_frame_timing_begin(&keyboard_focus_timing,
                               DFU_FRAME_TIMING_KEYBOARD_FOCUS);
        (void)dfu_osk_sync_managed_focus(&runtime->osk, frame);
        dfu_frame_timing_end(&keyboard_focus_timing);
    }
    if (render_return && runtime->receipt.auto_import_requested) {
        dfu_diag_set_last_operation(
            "FolderBrowserAndroid.PickArena2Folder:auto-import");
        int auto_import_result =
            dfu_auto_import_try_trigger(&runtime->auto_import, frame);
        if (auto_import_result > 0)
            runtime->receipt.auto_import_triggered = 1;
        runtime->receipt.auto_import_attempts =
            runtime->auto_import.attempts;
    }
    if (runtime->auto_import.triggered &&
        dfu_auto_import_import_succeeded(&runtime->auto_import)) {
        runtime->receipt.auto_import_succeeded = 1;
        if (!runtime->auto_import_cleanup_attempted) {
            runtime->auto_import_cleanup_attempted = 1;
            dfu_diag_set_last_operation("import-inbox-retained");
            /* The managed success flag only proves that *some* path was
             * validated; it does not prove that this archive was the source
             * (the user can confirm an existing Arena2 folder instead).
             * Deleting the user's only copy on that evidence is irreversible,
             * so the inbox archive is retained and reported, never unlinked. */
            runtime->receipt.auto_import_source_cleaned = 0;
            dfu_diag_emit("import-inbox-cleanup",
                          "state=RETAINED user-archive-kept");
        }
    }
    if (runtime_frame_milestone(frame))
        runtime_memory_sample("frame-milestone");
    return render_return ? 1 : 0;
}

static uint64_t runtime_loop_present_count(void *opaque)
{
    runtime_frame_loop_context *context = opaque;
    dfu_runtime *runtime;
    uint64_t previous_host_calls;
    uint64_t host_calls;
    char detail[320];
    if (!context || !(runtime = context->runtime) || !runtime->config.graphics ||
        runtime->receipt.graphics.stage < DFU_GRAPHICS_DRAWABLE_VALID)
        return 0;
    previous_host_calls = runtime->receipt.host_swap_calls;
    dfu_diag_set_last_operation("eglSwapBuffers");
    if (dfu_graphics_present_once(&runtime->receipt.graphics) != 0)
        return previous_host_calls;
    runtime->receipt.guest_swap_calls =
        runtime->receipt.graphics.guest_swap_calls;
    runtime->receipt.host_swap_calls =
        runtime->receipt.graphics.host_swap_calls;
    runtime->receipt.graphics.sdl_event_pump_available =
        runtime->receipt.sdl_event_pump_available;
    host_calls = runtime->receipt.host_swap_calls;
    if (host_calls > previous_host_calls) {
        if (!runtime->receipt.adapter_first_present) {
            runtime->receipt.adapter_first_present = 1;
            dfu_diag_stage_enter(DFU_DIAG_STAGE_PRESENT);
            dfu_diag_stage_pass(DFU_DIAG_STAGE_PRESENT);
            runtime_memory_sample("after-present");
            if (dfu_graphics_automated_input_start() != 0)
                dfu_diag_emit("automated-input",
                              "state=start-failed trigger=first-authentic-present");
        }
        if (runtime_frame_milestone(host_calls)) {
            (void)snprintf(detail, sizeof(detail),
                           "frame=%" PRIu64 " guest_swaps=%" PRIu64
                           " host_swaps=%" PRIu64 " guest_first_ns=%" PRIu64
                           " guest_last_ns=%" PRIu64 " host_first_ns=%" PRIu64
                           " host_last_ns=%" PRIu64,
                           host_calls, runtime->receipt.guest_swap_calls,
                           host_calls,
                           runtime->receipt.graphics.first_guest_swap_ns,
                           runtime->receipt.graphics.last_guest_swap_ns,
                           runtime->receipt.graphics.first_host_swap_ns,
                           runtime->receipt.graphics.last_host_swap_ns);
            dfu_diag_emit("frame-present", detail);
            if (runtime_phase19_trace_milestone(host_calls) &&
                runtime_phase19_trace_enabled())
                dfu_automated_input_trace_event("RUNTIME", "frame-present",
                                                detail);
            runtime_memory_sample("present-milestone");
        }
    }
    return host_calls;
}

static void runtime_loop_stopped(void *opaque,
                                 dfu_frame_loop_stop_reason reason)
{
    runtime_frame_loop_context *context = opaque;
    char detail[160];
    if (!context || !context->runtime)
        return;
    if (reason == DFU_FRAME_LOOP_STOP_TIME_LIMIT)
        context->runtime->receipt.loop_time_limit_reached = 1;
    (void)snprintf(detail, sizeof(detail),
                   "reason=%s iterations=%" PRIu64 " presents=%" PRIu64,
                   dfu_frame_loop_stop_reason_string(reason),
                   context->runtime->receipt.native_render_iterations,
                   context->runtime->receipt.host_swap_calls);
    dfu_diag_emit("frame-loop-stop", detail);
}

static nxloader_result runtime_run_unity(dfu_runtime *runtime)
{
    typedef void (*init_jni_fn)(void *, void *, void *);
    typedef void (*surface_fn)(void *, void *, int, void *);
    typedef void (*void_fn)(void *, void *);
    typedef void (*focus_fn)(void *, void *, int);
    typedef int (*render_fn)(void *, void *);
    init_jni_fn init_jni;
    surface_fn surface;
    void_fn surface_changed;
    focus_fn focus;
    void_fn resume;
    render_fn render;
    void *env = dfu_jni_env();
    void *player = dfu_jni_new_object("com/unity3d/player/UnityPlayer");
    void *activity = dfu_jni_new_object("android/app/Activity");
    void *surface_object = dfu_jni_new_object("android/view/Surface");
    runtime->jni_env = env;
    runtime->jni_player = player;
    dfu_graphics_set_input_target(env, player);
    dfu_osk_set_input_target(&runtime->osk, env, player);
    dfu_graphics_set_osk_state(&runtime->osk);
    dfu_diag_stage_enter(DFU_DIAG_STAGE_INITJNI);
    dfu_diag_set_last_operation("JNI.FindClass:com/unity3d/player/UnityPlayer");
    init_jni = (init_jni_fn)dfu_jni_find_native_for_class(
        "com/unity3d/player/UnityPlayer", "initJni",
        "(Landroid/content/Context;)V");
    if (!init_jni) {
        runtime_jni_failure("com/unity3d/player/UnityPlayer", "initJni",
                            "(Landroid/content/Context;)V", "native-lookup",
                            "initjni");
        return NXLOADER_EUNRESOLVED;
    }
    dfu_diag_set_last_operation("UnityPlayer.initJni");
    init_jni(env, player, activity);
    runtime->receipt.init_jni = 1;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_INITJNI);
    runtime_memory_sample("after-initjni");
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_INIT_JNI) {
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_INIT_JNI;
        return NXLOADER_OK;
    }
    dfu_diag_set_last_operation("graphics-provider");
    if (runtime->config.graphics &&
        dfu_graphics_prepare(&runtime->receipt.graphics, 0, 0) != 0)
        return NXLOADER_ECALLBACK;
    if (runtime->config.graphics)
        dfu_render_target_diag_set_physical_output(
            &runtime->render_target_diag, runtime->receipt.graphics.width,
            runtime->receipt.graphics.height);
    dfu_diag_emit("graphics-stage",
                  dfu_graphics_stage_string(runtime->receipt.graphics.stage));
    dfu_diag_stage_enter(DFU_DIAG_STAGE_SURFACE_CREATE);
    dfu_diag_set_last_operation("JNI.FindClass:UnityPlayer.nativeRecreateGfxState");
    surface = (surface_fn)dfu_jni_find_native_for_class(
        "com/unity3d/player/UnityPlayer", "nativeRecreateGfxState",
        "(ILandroid/view/Surface;)V");
    if (!surface) {
        runtime_jni_failure("com/unity3d/player/UnityPlayer",
                            "nativeRecreateGfxState",
                            "(ILandroid/view/Surface;)V", "native-lookup",
                            "surface-create");
        return NXLOADER_EUNRESOLVED;
    }
    dfu_diag_set_last_operation("UnityPlayer.nativeRecreateGfxState:create");
    surface(env, player, 0, surface_object);
    runtime->receipt.surface_created = 1;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_SURFACE_CREATE);
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_SURFACE) {
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_SURFACE;
        return NXLOADER_OK;
    }
    dfu_diag_stage_enter(DFU_DIAG_STAGE_SURFACE_CHANGE);
    dfu_diag_set_last_operation("UnityPlayer.nativeRecreateGfxState:change");
    surface(env, player, 0, surface_object);
    runtime->receipt.surface_changed = 1;
    surface_changed = (void_fn)dfu_jni_find_native_for_class(
        "com/unity3d/player/UnityPlayer", "nativeSendSurfaceChangedEvent",
        "()V");
    if (!surface_changed) {
        runtime_jni_failure("com/unity3d/player/UnityPlayer",
                            "nativeSendSurfaceChangedEvent", "()V",
                            "native-lookup", "surface-change");
        return NXLOADER_EUNRESOLVED;
    }
    dfu_diag_set_last_operation("UnityPlayer.nativeSendSurfaceChangedEvent");
    surface_changed(env, player);
    dfu_diag_stage_pass(DFU_DIAG_STAGE_SURFACE_CHANGE);
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_SURFACE_CHANGE) {
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_SURFACE_CHANGE;
        return NXLOADER_OK;
    }
    dfu_diag_stage_enter(DFU_DIAG_STAGE_FOCUS);
    focus = (focus_fn)dfu_jni_find_native_for_class(
        "com/unity3d/player/UnityPlayer", "nativeFocusChanged", "(Z)V");
    if (!focus) {
        runtime_jni_failure("com/unity3d/player/UnityPlayer",
                            "nativeFocusChanged", "(Z)V", "native-lookup",
                            "focus");
        return NXLOADER_EUNRESOLVED;
    }
    dfu_diag_set_last_operation("UnityPlayer.nativeFocusChanged:true");
    focus(env, player, 1);
    runtime->receipt.focus_gained = 1;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_FOCUS);
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_FOCUS) {
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_FOCUS;
        return NXLOADER_OK;
    }
    dfu_diag_stage_enter(DFU_DIAG_STAGE_RESUME);
    resume = (void_fn)dfu_jni_find_native_for_class(
        "com/unity3d/player/UnityPlayer", "nativeResume", "()V");
    if (!resume) {
        runtime_jni_failure("com/unity3d/player/UnityPlayer", "nativeResume",
                            "()V", "native-lookup", "resume");
        return NXLOADER_EUNRESOLVED;
    }
    dfu_diag_set_last_operation("UnityPlayer.nativeResume");
    resume(env, player);
    runtime->receipt.resumed = 1;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_RESUME);
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_RESUME) {
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_RESUME;
        return NXLOADER_OK;
    }
    {
        nxloader_result swappy_result =
            runtime_force_disable_unity_swappy(runtime);
        if (swappy_result != NXLOADER_OK) {
            runtime_fail(runtime, swappy_result, "resume",
                         "Unity Swappy state guard failed");
            return swappy_result;
        }
    }
    render = (render_fn)dfu_jni_find_native_for_class(
        "com/unity3d/player/UnityPlayer", "nativeRender", "()Z");
    if (!render) {
        runtime_jni_failure("com/unity3d/player/UnityPlayer", "nativeRender",
                            "()Z", "native-lookup", "render");
        return NXLOADER_EUNRESOLVED;
    }
    {
        runtime_frame_loop_context loop_context = {
            .runtime = runtime,
            .render = render,
            .env = env,
            .player = player,
        };
        dfu_frame_loop_config loop_config = {
            .max_iterations = runtime_manual_interactive_mode() ||
                              runtime->config.max_seconds > 0 ||
                              runtime->config.frames == 0
                                  ? UINT64_MAX
                                  : (uint64_t)runtime->config.frames,
            .max_duration_ns = runtime_manual_interactive_mode()
                                   ? 0
                               : runtime->config.max_seconds > 0
                                   ? (uint64_t)runtime->config.max_seconds *
                                         UINT64_C(1000000000)
                                   : 0,
            .frame_period_ns = DFU_RENDER_PERIOD_NS,
            .continue_after_present = runtime->config.continue_after_present,
            .pacing_mode = runtime->pacing_mode,
        };
        dfu_frame_loop_callbacks callbacks = {
            .userdata = &loop_context,
            .pump_events = runtime_loop_pump_events,
            .render = runtime_loop_render,
            .present_count = runtime_loop_present_count,
            .after_first_present = runtime_visible_handshake_requested()
                                       ? runtime_wait_after_first_present
                                       : NULL,
            .stopped = runtime_loop_stopped,
        };
        dfu_frame_loop_receipt loop_receipt;
        char detail[256];
        (void)snprintf(detail, sizeof(detail),
                       "max_iterations=%" PRIu64 " max_duration_ns=%" PRIu64
                       " frame_period_ns=%" PRIu64 " continue_after_present=%d"
                       " pacing_mode=%s effective_period_ns=%" PRIu64,
                       loop_config.max_iterations, loop_config.max_duration_ns,
                       loop_config.frame_period_ns,
                       loop_config.continue_after_present,
                       dfu_frame_pacing_mode_string(loop_config.pacing_mode),
                       loop_config.pacing_mode == DFU_FRAME_PACING_CORRECTED_30
                           ? DFU_FRAME_PACING_30_PERIOD_NS
                           : loop_config.frame_period_ns);
        dfu_diag_emit("frame-loop-config", detail);
        if (dfu_frame_loop_run(&loop_config, &callbacks, &loop_receipt) != 0) {
            (void)snprintf(detail, sizeof(detail),
                           "bounded frame loop failure mode=%s pacing_error=%d",
                           dfu_frame_pacing_mode_string(loop_config.pacing_mode),
                           loop_receipt.pacing_error);
            runtime_fail(runtime, NXLOADER_ECALLBACK, "render-loop",
                         detail);
            dfu_render_target_diag_restore(&runtime->render_target_diag);
            /* Stop the guest frame driver even on failure: leaving DFUChoreo
             * delivering doFrame after the render loop died is worse than the
             * bounded join, and the exit status already reports the failure. */
            dfu_jni_choreographer_shutdown();
            return NXLOADER_ECALLBACK;
        }
        runtime->receipt.native_render_iterations = loop_receipt.iterations;
        runtime->receipt.presented_frames = loop_receipt.presented_frames;
        runtime->receipt.first_render_start_ns =
            loop_receipt.first_render_start_ns;
        runtime->receipt.last_render_start_ns =
            loop_receipt.last_render_start_ns;
        runtime->receipt.last_render_return_ns =
            loop_receipt.last_render_return_ns;
        runtime->receipt.first_present_ns = loop_receipt.first_present_ns;
        runtime->receipt.last_present_ns = loop_receipt.last_present_ns;
        runtime->receipt.frame_pacing_intervals =
            loop_receipt.pacing_intervals;
        runtime->receipt.frame_pacing_interval_total_ns =
            loop_receipt.pacing_interval_total_ns;
        runtime->receipt.loop_time_limit_reached =
            loop_receipt.time_limit_reached;
        runtime_memory_sample("after-frame-loop");
        (void)snprintf(detail, sizeof(detail),
                       "reason=%s iterations=%" PRIu64
                       " presents=%" PRIu64 " guest_swaps=%" PRIu64
                       " host_swaps=%" PRIu64 " pacing_intervals=%" PRIu64
                       " pacing_total_ns=%" PRIu64 " events=%" PRIu64
                       " pacing_overruns=%" PRIu64 " pacing_error=%d",
                       dfu_frame_loop_stop_reason_string(loop_receipt.stop_reason),
                       loop_receipt.iterations, loop_receipt.presented_frames,
                       runtime->receipt.guest_swap_calls,
                       runtime->receipt.host_swap_calls,
                       loop_receipt.pacing_intervals,
                       loop_receipt.pacing_interval_total_ns,
                       runtime->receipt.sdl_events_pumped,
                       loop_receipt.pacing_overruns, loop_receipt.pacing_error);
        dfu_diag_emit("frame-summary", detail);
    }
    dfu_render_target_diag_restore(&runtime->render_target_diag);
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_RENDER) {
        dfu_jni_choreographer_shutdown();
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_RENDER;
        return NXLOADER_OK;
    }
    dfu_jni_choreographer_shutdown();
    if (focus) {
        focus(env, player, 0);
        runtime->receipt.focus_lost = 1;
    }
    {
        typedef int (*pause_fn)(void *, void *);
        pause_fn pause = (pause_fn)dfu_jni_find_native_for_class(
            "com/unity3d/player/UnityPlayer", "nativePause", "()Z");
        if (pause) {
            (void)pause(env, player);
            runtime->receipt.paused = 1;
        }
    }
    return NXLOADER_OK;
}

nxloader_result dfu_runtime_run(dfu_runtime *runtime)
{
    nxloader_result result;
    if (!runtime)
        return NXLOADER_EINVAL;
    if (runtime->running)
        return NXLOADER_EREENTRANT;
    result = dfu_runtime_prepare(runtime);
    if (result != NXLOADER_OK)
        return result;
    if (runtime->receipt.stopped_after != DFU_RUNTIME_STOP_NONE)
        return NXLOADER_OK;
    runtime->running = 1;
    dfu_diag_stage_enter(DFU_DIAG_STAGE_MAIN_INIT_ARRAY);
    dfu_diag_set_last_operation("libmain.so:init-arrays");
    result = nxloader_module_call_initializers(runtime->modules[0].module);
    if (result != NXLOADER_OK) {
        runtime_fail(runtime, result, "main-initializers",
                     "host cannot enter AArch64 guest code");
        runtime->running = 0;
        return result;
    }
    runtime->modules[0].initialized = 1;
    runtime->receipt.main_initializers = 1;
    dfu_diag_stage_pass(DFU_DIAG_STAGE_MAIN_INIT_ARRAY);
    result = runtime_call_module_jni(runtime, &runtime->modules[0], 0);
    if (result != NXLOADER_OK) {
        runtime_fail(runtime, result, "main-jni-onload", "JNI_OnLoad failed");
        runtime->running = 0;
        return result;
    }
    runtime->receipt.main_jni_onload = 1;
    runtime_memory_sample("after-main-jni");
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_MAIN_JNI) {
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_MAIN_JNI;
        runtime->running = 0;
        return NXLOADER_OK;
    }
    result = runtime_call_native_loader(runtime);
    if (result != NXLOADER_OK) {
        runtime_fail(runtime, result, "native-loader", "NativeLoader.load failed");
        runtime->running = 0;
        return result;
    }
    if (runtime->config.stop_after == DFU_RUNTIME_STOP_NATIVE_LOADER) {
        runtime->receipt.stopped_after = DFU_RUNTIME_STOP_NATIVE_LOADER;
        runtime->running = 0;
        return NXLOADER_OK;
    }
    runtime_configure_il2cpp_thread_hooks(runtime);
    runtime->receipt.auto_import_requested = runtime_auto_import_requested();
    {
        dfu_runtime_module *il2cpp = find_runtime_module(runtime, "libil2cpp.so");
        nxloader_result auto_import_result = dfu_auto_import_configure(
            &runtime->auto_import, il2cpp ? il2cpp->module : NULL,
            runtime->receipt.auto_import_requested);
        if (runtime->receipt.auto_import_requested &&
            auto_import_result != NXLOADER_OK)
            dfu_diag_emit("auto-import", "state=unavailable configuration-failed");
        if (dfu_osk_configure(&runtime->osk, il2cpp ? il2cpp->module : NULL) !=
            NXLOADER_OK)
            dfu_diag_emit("osk", "state=unavailable configuration-failed");
        runtime_manager_api_ready =
            il2cpp && dfu_auto_import_resolve_api(il2cpp->module,
                                                  &runtime_manager_api) ==
                          NXLOADER_OK;
        runtime_manager_state = 0;
        runtime_manager_method = NULL;
        runtime_manager_unbox = NULL;
        runtime_manager_reported = 0;
        if (il2cpp)
            (void)nxloader_module_find_export(
                il2cpp->module, "il2cpp_object_unbox",
                (uintptr_t *)&runtime_manager_unbox);
        if (!runtime_manager_api_ready)
            dfu_diag_emit("optimization-manager",
                          "state=unavailable il2cpp-exports");
        dfu_graphics_set_optimization_manager_open(
            runtime_open_optimization_manager);
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
        dfu_graphics_configure_setup_wizard_gate(
            il2cpp ? il2cpp->module : NULL,
            runtime->family &&
                runtime->family->setup_gate_waits_for_native_render,
            runtime->family && runtime->family->
                setup_gate_requires_optimization_manager_inactive,
            runtime->family && runtime->family->
                nonmodal_controls_entry_disabled);
#endif
    }
    result = runtime_run_unity(runtime);
    if (result != NXLOADER_OK && runtime->receipt.first_failure == NXLOADER_OK)
        runtime_fail(runtime, result, "unity-lifecycle", "Unity callback failed");
    runtime->running = 0;
    return result;
}

void dfu_runtime_get_receipt(const dfu_runtime *runtime,
                             dfu_runtime_receipt *receipt)
{
    if (!runtime || !receipt || receipt->struct_size < sizeof(*receipt))
        return;
    size_t struct_size = receipt->struct_size;
    *receipt = runtime->receipt;
    receipt->struct_size = struct_size;
}

void dfu_runtime_destroy(dfu_runtime *runtime)
{
    if (!runtime)
        return;
    dfu_diag_stage_enter(DFU_DIAG_STAGE_SHUTDOWN);
    dfu_diag_set_last_operation("runtime-destroy");
    dfu_render_target_diag_restore(&runtime->render_target_diag);
    dfu_render_target_diag_destroy(&runtime->render_target_diag);
    dfu_audio_shutdown();
    dfu_jni_choreographer_shutdown();
    dfu_imports_set_runtime_hooks(NULL);
    dfu_osk_shutdown(&runtime->osk);
    dfu_graphics_shutdown(&runtime->receipt.graphics);
    if (runtime->registry)
        nxloader_registry_destroy(runtime->registry);
    for (size_t index = 0; index < runtime->module_count; ++index)
        nxloader_module_destroy(runtime->modules[index].module);
    dfu_diag_stage_pass(DFU_DIAG_STAGE_SHUTDOWN);
    free(runtime);
}

const char *dfu_runtime_stop_phase_string(dfu_runtime_stop_phase phase)
{
    switch (phase) {
    case DFU_RUNTIME_STOP_NONE: return "none";
    case DFU_RUNTIME_STOP_RESOLVE: return "resolve";
    case DFU_RUNTIME_STOP_FINALIZE: return "finalize";
    case DFU_RUNTIME_STOP_MAIN_JNI: return "main-jni";
    case DFU_RUNTIME_STOP_NATIVE_LOADER: return "native-loader";
    case DFU_RUNTIME_STOP_INIT_JNI: return "init-jni";
    case DFU_RUNTIME_STOP_SURFACE: return "surface";
    case DFU_RUNTIME_STOP_SURFACE_CHANGE: return "surface-change";
    case DFU_RUNTIME_STOP_FOCUS: return "focus";
    case DFU_RUNTIME_STOP_RESUME: return "resume";
    case DFU_RUNTIME_STOP_RENDER: return "render";
    default: return "unknown";
    }
}
