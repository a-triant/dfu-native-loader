/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_RUNTIME_H
#define DFU_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

#include "dfu_auto_import.h"
#include "dfu_graphics.h"
#include "dfu_imports.h"
#include "dfu_memory.h"
#include "nxloader.h"

typedef struct dfu_runtime dfu_runtime;

typedef enum dfu_runtime_stop_phase {
    DFU_RUNTIME_STOP_NONE = 0,
    DFU_RUNTIME_STOP_RESOLVE = 1,
    DFU_RUNTIME_STOP_FINALIZE = 2,
    DFU_RUNTIME_STOP_MAIN_JNI = 3,
    DFU_RUNTIME_STOP_NATIVE_LOADER = 4,
    DFU_RUNTIME_STOP_INIT_JNI = 5,
    DFU_RUNTIME_STOP_SURFACE = 6,
    DFU_RUNTIME_STOP_SURFACE_CHANGE = 7,
    DFU_RUNTIME_STOP_FOCUS = 8,
    DFU_RUNTIME_STOP_RESUME = 9,
    DFU_RUNTIME_STOP_RENDER = 10,
} dfu_runtime_stop_phase;

typedef struct dfu_runtime_config {
    const char *payload_dir;
    const char *files_dir;
    const char *cache_dir;
    const char *package_name;
    const char *diagnostic_receipt_path;
    int load_burst;
    int graphics;
    int frames;
    int continue_after_present;
    int max_seconds;
    dfu_runtime_stop_phase stop_after;
    int verbose;
    dfu_memory_policy memory_policy;
} dfu_runtime_config;

typedef struct dfu_runtime_receipt {
    size_t struct_size;
    int mapped;
    int relocated;
    int providers_registered;
    int resolved;
    int finalized;
    int main_initializers;
    int main_jni_onload;
    int native_loader;
    int unity_initializers;
    int unity_jni_onload;
    int il2cpp_initializers;
    int il2cpp_jni_onload;
    int init_jni;
    int surface_created;
    int surface_changed;
    int focus_gained;
    int resumed;
    int native_render_called;
    int native_render_return;
    uint64_t native_render_iterations;
    uint64_t presented_frames;
    uint64_t guest_swap_calls;
    uint64_t host_swap_calls;
    uint64_t first_render_start_ns;
    uint64_t last_render_start_ns;
    uint64_t last_render_return_ns;
    uint64_t first_present_ns;
    uint64_t last_present_ns;
    int auto_import_requested;
    int auto_import_triggered;
    int auto_import_succeeded;
    int auto_import_source_cleaned;
    unsigned auto_import_attempts;
    uint64_t frame_pacing_intervals;
    uint64_t frame_pacing_interval_total_ns;
    uint64_t sdl_events_pumped;
    uint64_t sdl_quit_events;
    uint64_t sdl_focus_lost_events;
    uint64_t sdl_focus_gained_events;
    uint64_t sdl_device_removed_events;
    int sdl_event_pump_available;
    int loop_time_limit_reached;
    unsigned low_memory_deliveries;
    int focus_lost;
    int paused;
    int adapter_first_present;
    int swappy_force_disabled;
    int swappy_wait_fallback_enabled;
    nxloader_result first_failure;
    dfu_runtime_stop_phase stopped_after;
    nxloader_arch process_arch;
    dfu_import_report imports;
    dfu_graphics_status graphics;
    size_t unity_resolver_requests;
    size_t unity_resolver_exports_present;
    size_t unity_resolver_exports_missing;
    size_t unity_resolver_optional_missing;
    size_t unity_resolver_slots_written;
    size_t unity_resolver_slots_preserved;
    size_t unity_resolver_repeated;
    /* Keep the receipt wide enough for the longest exact build-family name;
     * family identity must not be truncated in qualification evidence. */
    char build_family[96];
    char failure_phase[64];
    char failure_detail[192];
} dfu_runtime_receipt;

void dfu_runtime_config_init(dfu_runtime_config *config);
nxloader_result dfu_runtime_create(const dfu_runtime_config *config,
                                   dfu_runtime **out_runtime);
/* A failed startup is terminal for this instance. Destroy/new is the safe
 * host retry boundary; whole-guest restart remains unsupported. */
nxloader_result dfu_runtime_prepare(dfu_runtime *runtime);
nxloader_result dfu_runtime_run(dfu_runtime *runtime);
void dfu_runtime_get_receipt(const dfu_runtime *runtime,
                             dfu_runtime_receipt *receipt);
void dfu_runtime_destroy(dfu_runtime *runtime);

const char *dfu_runtime_stop_phase_string(dfu_runtime_stop_phase phase);

#endif /* DFU_RUNTIME_H */
