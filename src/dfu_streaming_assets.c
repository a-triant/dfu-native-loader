/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_streaming_assets.h"

#include "dfu_diagnostics.h"
#include "dfu_loader.h"

#include <dirent.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

/* The generated getter has the same control-flow shape in the approved
 * payloads, but its ADRP/LDR operands are build-specific.  Keep the complete
 * entry guards separate so a family cannot accidentally arm against another
 * family's generated code. */
static const unsigned char streaming_assets_entry_guard_stock[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3b, 0x00, 0xb0,
    0x60, 0x5a, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_portable[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3b, 0x00, 0xd0,
    0x60, 0xf2, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_development[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3c, 0x00, 0x90,
    0x60, 0xe2, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_isolation_release[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3c, 0x00, 0xf0,
    0x60, 0x96, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_framework_profiling[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3c, 0x00, 0xf0,
    0x60, 0x12, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_source_timings[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3c, 0x00, 0x90,
    0x60, 0x1a, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_framework_no_profiler_recorder[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3c, 0x00, 0xd0,
    0x60, 0x6e, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_clean_performance[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3c, 0x00, 0xb0,
    0x60, 0xc6, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_terrain_solid_albedo[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3c, 0x00, 0xd0,
    0x60, 0xfa, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_terrain_solid_albedo_release_equivalent[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3c, 0x00, 0xf0,
    0x60, 0x3a, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_rk3326_low_end_renderer[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3c, 0x00, 0xb0,
    0x60, 0xe6, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_rk3326_hybrid_nature_distance_tiers[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3c, 0x00, 0xf0,
    0x60, 0xc2, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_rk3326_hybrid_nature_distance_tiers_visibility_diagnostic[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3c, 0x00, 0xb0,
    0x60, 0xda, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_rk3326_hybrid_nature_distance_tiers_visibility_snapshot_only[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3c, 0x00, 0x90,
    0x60, 0x9a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_global_array_clean_performance[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3c, 0x00, 0xb0,
    0x60, 0x2a, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_array_perf_diagnostics[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3c, 0x00, 0xd0,
    0x60, 0xbe, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_array_activation_diagnostics[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3c, 0x00, 0xd0,
    0x60, 0x5a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_array_slot_reject_reasons_diagnostics[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3c, 0x00, 0xf0,
    0x60, 0x8a, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_array_freeze_isolation_clean_runtime[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3c, 0x00, 0xb0,
    0x60, 0x0a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_device_pause_diagnostic_release[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3c, 0x00, 0xf0,
    0x60, 0xa2, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_generic_diagnostic_toolbox_release[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3c, 0x00, 0xd0,
    0x60, 0xa6, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_rk3326_low_end_renderer_release_20260928_01[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3c, 0x00, 0x90,
    0x60, 0x4a, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_rk3326_dungeonblock_culling_ab_release_20261007[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3c, 0x00, 0x90,
    0x60, 0xf6, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_rk3326_dungeonblock_culling_ab_release_20261007_02[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3c, 0x00, 0x90,
    0x60, 0x22, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_rk3326_production_release_20261010_084837_560[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3c, 0x00, 0x90,
    0x60, 0x02, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_citylights_abc_diagnostic_release_20261011[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3c, 0x00, 0xf0,
    0x60, 0x1e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_rk3326_production_release_20261011_194929_282[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3c, 0x00, 0xb0,
    0x60, 0x0e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_only_diagnostic_release_20261020_061826_666[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0x90,
    0x60, 0xc2, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_092647_048[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xb0,
    0x60, 0xb2, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_112259_441[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0x90,
    0x60, 0x32, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_130507_455[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xb0,
    0x60, 0x7e, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_152606_548[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xb0,
    0x60, 0xd6, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_registration_trace_diagnostic_release_20261020_165447_904[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xd0,
    0x60, 0x82, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_183947_069[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xd0,
    0x60, 0x02, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_202606_984[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xd0,
    0x60, 0xc2, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261021_112912_546[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xb0,
    0x60, 0x36, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261021_132713_229[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xd0,
    0x60, 0x92, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261021_163840_256[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xd0,
    0x60, 0x82, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261021_192104_467[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3c, 0x00, 0xd0,
    0x60, 0xce, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_142910_115[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3d, 0x00, 0xf0,
    0x60, 0x86, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_183808_181[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3d, 0x00, 0x90,
    0x60, 0x52, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261023_092309_463[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3d, 0x00, 0x90,
    0x60, 0xce, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261024_151022_842[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3d, 0x00, 0xd0,
    0x60, 0xee, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_array_runtime_activation_optimization_manager_diagnostic_release_20261025_063936_819[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3d, 0x00, 0xf0,
    0x60, 0x0a, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_array_runtime_activation_optimization_manager_diagnostic_release_20261025_083057_783[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3d, 0x00, 0xf0,
    0x60, 0x3e, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_array_runtime_activation_optimization_manager_diagnostic_release_20261025_102442_186[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3d, 0x00, 0xf0,
    0x60, 0x36, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_array_runtime_activation_optimization_manager_diagnostic_release_20261025_151213_876[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3d, 0x00, 0xf0,
    0x60, 0x56, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_array_source_selector_diagnostic_release_20261026_054059_849[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3d, 0x00, 0xd0,
    0x60, 0x22, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261028_051840_324[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3d, 0x00, 0xd0,
    0x60, 0x46, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261028_090320_144[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3d, 0x00, 0xf0,
    0x60, 0x46, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261028_173829_789[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0x90,
    0x60, 0x9e, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261029_125918_888[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0x90,
    0x60, 0xf2, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261029_194218_177[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0xb0,
    0x60, 0xd6, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261030_073721_511[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0xb0,
    0x60, 0x8e, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261030_114127_899[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0xb0,
    0x60, 0x42, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261030_214101_524[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0xd0,
    0x60, 0x5e, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261031_083949_353[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0xf0,
    0x60, 0x9e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261031_191003_638[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0xd0,
    0x60, 0xa6, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261101_120206_654[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0xd0,
    0x60, 0x96, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261101_170923_483[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xb3, 0x3d, 0x00, 0xf0,
    0x60, 0x7a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261102_093517_465[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xd3, 0x3d, 0x00, 0xb0,
    0x60, 0x1e, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_memory_counters_20261106_132747_550[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xd3, 0x3d, 0x00, 0xb0,
    0x60, 0x76, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_memory_snapshot_20261106_164150_531[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xd3, 0x3d, 0x00, 0x90,
    0x60, 0x2a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_stale_reader_fix_20261106_204320_677[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xd3, 0x3d, 0x00, 0x90,
    0x60, 0x42, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_arena2_disk_experiment_20261107_055336_347[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xd3, 0x3d, 0x00, 0x90,
    0x60, 0xee, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_texture_16bit_experiment_20261107_112827_597[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xd3, 0x3d, 0x00, 0xb0,
    0x60, 0xee, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_probe_20261107_141326_764[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xd3, 0x3d, 0x00, 0xb0,
    0x60, 0x0e, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_probe_v2_20261107_160150_565[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xd3, 0x3d, 0x00, 0xd0,
    0x60, 0x3a, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_job_20261107_192236_054[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0x90,
    0x60, 0xce, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_plugin_20261107_201648_160[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0x90,
    0x60, 0xae, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui_20261107_212323_496[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xb0,
    0x60, 0x56, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_city_20261107_215141_600[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xb0,
    0x60, 0x26, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_final_20261108_063630_790[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xb0,
    0x60, 0xc6, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui2_20261108_111928_479[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xb0,
    0x60, 0xbe, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

/* Family 75 keeps the same getter shape; only the ADRP target and the
 * post-load branch bytes move with the rebuilt libil2cpp. */
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui3_20261108_153116_563[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0xfa, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui4_20261108_174450_772[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x1a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui5_20261108_191032_134[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x4e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui6_20261108_201055_266[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x06, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui7_20261108_205454_002[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x76, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui8_20261108_212406_852[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0xa6, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui9_20261109_055532_489[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x8e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui10_20261109_063650_129[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x6e, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui11_20261109_072156_968[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x96, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui12_20261109_083043_465[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x02, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui13_20261109_094355_061[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0xc2, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui14_20261109_110054_487[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x02, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui15_20261109_115639_996[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xf0,
    0x60, 0x72, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui16_20261109_124623_230[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x9a, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui17_20261109_133153_151[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0xda, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui18_20261109_140201_623[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x92, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui19_20261109_143807_484[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0xc2, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui20_20261109_150226_926[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0xe2, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui21_20261109_152400_983[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xf0,
    0x60, 0xca, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui22_20261109_165651_190[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0xaa, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui23_20261109_173353_514[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0x2a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui24_20261109_175117_713[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xd0,
    0x60, 0xae, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui25_20261109_182630_478[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xf0,
    0x60, 0x1e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui26_20261109_184854_365[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xf0,
    0x60, 0xd2, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui27_20261109_190724_983[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x3d, 0x00, 0xf0,
    0x60, 0x76, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui28_20261109_192843_610[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0x90,
    0x60, 0x72, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui29_20261109_194813_756[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xb0,
    0x60, 0xc6, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui30_20261109_200553_047[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xb0,
    0x60, 0xc6, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui31_20261109_203020_364[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xb0,
    0x60, 0xc6, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui32_20261109_205452_687[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xb0,
    0x60, 0x5e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui33_20261109_211226_769[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0x52, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui34_20261109_213329_979[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0xbe, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui35_20261109_220004_818[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0x1e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui36_20261109_222557_085[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0x96, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui37_20261109_224800_132[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0x4e, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui38_20261109_230804_626[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0x5e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui39_20261109_232347_191[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0x8e, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui40_20261109_233914_288[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0x8e, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui41_20261110_051402_515[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0x2e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui42_20261110_061035_898[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0xf6, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui43_20261110_063240_783[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0xd6, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui44_20261110_091920_773[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0x6e, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui45_20261110_100252_562[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0xbe, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui46_20261110_103315_962[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0x2e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui47_20261110_105152_267[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0x9e, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui48_20261110_110702_320[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0x06, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui49_20261110_112308_214[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0x9e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui50_20261110_115800_870[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0xaa, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui51_20261110_122155_494[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0x62, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui52_20261110_130650_031[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xd0,
    0x60, 0x0a, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui53_20261110_131613_298[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x13, 0x3e, 0x00, 0xf0,
    0x60, 0xea, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui54_20261110_133555_698[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x32, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui55_20261110_140828_427[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0xb2, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui56_20261110_143240_622[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x42, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui57_20261110_145700_085[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x86, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui58_20261110_151705_916[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xb0,
    0x60, 0x5e, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui59_20261110_153129_202[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x26, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui60_20261110_154840_810[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xb0,
    0x60, 0x8e, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui61_20261110_161256_963[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x02, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui62_20261110_163050_585[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x42, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui63_20261110_165356_804[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x1a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui64_20261110_172937_654[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0xde, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui65_20261110_181215_749[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x7e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui66_20261110_183012_700[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x26, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui67_20261110_184953_492[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xb0,
    0x60, 0x6e, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui68_20261110_192440_944[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0xca, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui69_20261110_194131_952[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x8e, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui70_20261110_201453_142[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xb0,
    0x60, 0x5e, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui71_20261110_212116_143[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0xd6, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui72_20261110_213445_815[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0x90,
    0x60, 0x7e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui73_20261110_215423_142[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xb0,
    0x60, 0x52, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui74_20261111_064522_399[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xb0,
    0x60, 0x12, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui76_20261111_072206_079[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xd0,
    0x60, 0x9a, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui77_20261111_074903_337[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xf0,
    0x60, 0xda, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui78_20261111_090042_613[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xd0,
    0x60, 0x42, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui79_20261111_104224_386[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xd0,
    0x60, 0x82, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui80_20261111_120029_530[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xf0,
    0x60, 0x7e, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui81_20261111_184137_153[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xf0,
    0x60, 0xba, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui82_20261111_191400_848[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xf0,
    0x60, 0x72, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui83_20261111_222451_285[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0x90,
    0x60, 0xb6, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui84_20261112_052214_068[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xf0,
    0x60, 0x96, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui85_20261112_085841_367[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xf0,
    0x60, 0x06, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui86_20261112_091732_462[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x33, 0x3e, 0x00, 0xf0,
    0x60, 0x2e, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui87_20261112_092217_412[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0x90,
    0x60, 0x6e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui88_20261112_102303_739[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0x90,
    0x60, 0xd2, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui89_20261112_131106_656[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0x90,
    0x60, 0x56, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui90_20261112_195247_186[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0x90,
    0x60, 0xca, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui91_20261112_203031_825[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xe6, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui92_20261112_204932_557[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xee, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui93_20261112_212645_424[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0x90,
    0x60, 0xbe, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui94_20261112_220053_191[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x86, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui95_20261112_222809_537[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0x90,
    0x60, 0x4e, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui96_20261113_065253_496[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x26, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui97_20261113_073358_810[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x66, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui98_20261113_075526_359[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x56, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui99_20261113_081624_663[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xae, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui100_20261113_085418_551[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x76, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui101_20261113_092404_125[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0x90,
    0x60, 0x52, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui102_20261113_095823_112[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xba, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui103_20261113_105105_076[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xaa, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui104_20261113_123919_338[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xb2, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui105_20261113_125549_618[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x5a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui106_20261113_133403_400[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xa2, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui107_20261113_134600_326[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x5a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui108_20261113_141324_953[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xf2, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui109_20261113_151520_255[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xda, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui110_20261113_155525_530[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xe2, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui111_20261113_163526_100[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x8a, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui112_20261113_165314_001[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x72, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui113_20261113_181321_232[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x0a, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui114_20261113_194249_664[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x12, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui115_20261114_055825_759[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0xa2, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui116_20261114_062231_476[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x3e, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui117_20261114_073606_195[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x0a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui118_20261114_075921_232[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xe2, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui119_20261114_081315_349[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x1a, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui120_20261114_091803_456[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x62, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui121_20261114_094730_681[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x72, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui122_20261114_123551_244[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x96, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui123_20261114_133603_950[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0xda, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui124_20261114_140242_887[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x9a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui125_20261114_154013_173[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0x1a, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui127_20261114_160742_000[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x22, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui128_20261114_190131_052[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x9e, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui129_20261114_194321_594[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x72, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui130_20261114_200303_768[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x02, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui131_20261114_203751_185[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xb0,
    0x60, 0xce, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui132_20261114_210716_399[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x72, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui133_20261114_211417_383[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x4a, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui134_20261115_054141_659[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x02, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui135_20261115_074030_177[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x4e, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui136_20261115_091916_672[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x8e, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui137_20261115_092916_954[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x7e, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui138_20261115_095654_719[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x0e, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui139_20261115_102218_071[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x12, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui140_20261115_105424_660[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0xaa, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui141_20261115_112512_533[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x72, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui142_20261115_120156_446[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x5a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui143_20261115_123814_998[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x62, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui144_20261115_142031_481[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x46, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui145_20261115_151055_229[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x86, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui146_20261115_153517_647[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xfe, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui147_20261115_163533_934[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x2a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui148_20261115_173240_240[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0xbe, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui149_20261115_175746_579[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xc6, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui150_20261115_181329_971[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xde, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui151_20261115_185545_741[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x0e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui152_20261115_192446_610[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xb6, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui153_20261115_203559_198[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x5e, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui154_20261116_094558_749[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x62, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui155_20261116_102604_777[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x72, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui156_20261116_104512_608[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x16, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui158_20261116_111807_554[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x9e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui159_20261116_114633_233[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x2e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui160_20261116_122704_436[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x0e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui161_20261116_124619_742[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xae, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui162_20261116_130552_157[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xee, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui163_20261116_131540_108[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xd6, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui164_20261116_133006_312[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x96, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui165_20261116_134942_425[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x12, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui166_20261116_140503_959[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xfa, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui167_20261116_162108_075[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x5a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui169_20261116_181253_024[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x12, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui170_20261116_182827_042[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0x90,
    0x60, 0xb2, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui171_20261116_193454_004[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x1a, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui172_20261116_195215_230[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x22, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui173_20261117_070711_368[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x42, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui174_20261117_073704_390[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xb2, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui175_20261117_081145_924[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0x90,
    0x60, 0xda, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui176_20261117_083523_201[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xf6, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui177_20261117_085132_148[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x6e, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui179_20261117_091204_417[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xd6, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui180_20261117_095117_471[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x36, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui181_20261117_100835_824[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0x90,
    0x60, 0x4e, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui182_20261117_104522_718[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xe2, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui183_20261117_110845_810[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0xd2, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui184_20261117_115937_801[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x82, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui185_20261117_124124_490[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0x90,
    0x60, 0x4a, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui186_20261117_130147_085[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x86, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui187_20261117_134919_951[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0x90,
    0x60, 0x7e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui188_20261117_140343_250[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0x90,
    0x60, 0x6e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui189_20261117_142804_216[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0x90,
    0x60, 0x92, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui190_20261117_145658_285[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0x90,
    0x60, 0x92, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui191_20261117_153601_183[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0x90,
    0x60, 0x5a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui192_20261117_160703_652[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x76, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui193_20261117_162600_461[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x4a, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui194_20261117_164623_300[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x8a, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui195_20261117_170347_960[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x5e, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui196_20261117_171442_529[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x52, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui198_20261117_180602_377[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x5a, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui199_20261117_191539_209[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x16, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui200_20261117_193251_514[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x86, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui201_20261117_195209_054[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x0e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui202_20261117_200335_686[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x36, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui203_20261117_201448_334[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0xf6, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui204_20261117_202932_249[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x0e, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui205_20261117_204308_847[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0xf6, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui206_20261117_205813_684[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0xfe, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui207_20261117_211045_089[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x36, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui208_20261118_062557_429[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x76, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui209_20261118_064139_664[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xde, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui210_20261118_090630_493[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xca, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui211_20261118_094557_494[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x62, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui212_20261118_100751_550[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0x3e, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui213_20261118_102241_549[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xee, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui214_20261118_104355_111[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0xc6, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui215_20261118_110240_619[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x72, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui216_20261118_111716_445[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xc2, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui218_20261118_115204_443[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xd0,
    0x60, 0x86, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui219_20261118_123135_556[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x4e, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui220_20261118_125249_634[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xb0,
    0x60, 0xaa, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui221_20261118_140333_286[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x5a, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui223_20261118_142304_692[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x96, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui224_20261118_154306_949[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xfe, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui226_20261118_174558_429[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x7a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui227_20261118_183825_278[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xba, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui228_20261118_192553_122[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x72, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui229_20261118_204543_725[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xca, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui230_20261118_211112_104[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x4e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui231_20261119_093300_358[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x7e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui232_20261119_095949_328[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xd2, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui233_20261119_102203_282[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x2a, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui235_20261119_120215_380[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0xee, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui237_20261119_132350_095[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x9e, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui238_20261119_152042_394[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xb6, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui239_20261119_154937_925[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xb6, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui240_20261119_161450_383[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x1e, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui241_20261119_165728_151[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xf6, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui242_20261119_173233_546[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x66, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui243_20261119_175002_189[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x86, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui244_20261119_180950_517[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x76, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui245_20261119_184001_551[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x8a, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui246_20261119_191028_159[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x1a, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui249_20261119_203146_430[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xba, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui250_20261120_063832_643[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x56, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui251_20261120_073146_560[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xca, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui252_20261120_075037_373[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x7a, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui253_20261120_084200_071[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x7a, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui254_20261120_090920_158[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x52, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui255_20261120_092935_429[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x92, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui256_20261120_100828_043[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x9a, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui257_20261120_125338_241[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x52, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui258_20261120_153321_746[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x52, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui259_20261120_161408_730[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x52, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui260_20261120_180714_724[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0xaa, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui261_20261120_195944_254[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x1a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui262_20261121_075747_307[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x52, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui263_20261121_083708_674[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x72, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui264_20261121_111226_878[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0x90,
    0x60, 0xea, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui265_20261121_133727_963[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0x90,
    0x60, 0x6a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui266_20261121_140348_673[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0x90,
    0x60, 0x62, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui267_20261121_144117_787[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0x90,
    0x60, 0x8a, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui268_20261121_152340_868[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0xa2, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui269_20261121_155225_714[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x26, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui270_20261121_172046_499[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x6e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui271_20261121_180715_433[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x96, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui272_20261121_182652_715[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0xc6, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui273_20261121_192023_900[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0x90,
    0x60, 0x52, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui274_20261122_101850_627[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x86, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui275_20261122_105345_934[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xc6, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui276_20261122_114231_962[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x16, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui278_20261122_145027_017[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x06, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui279_20261122_161130_782[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x26, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui280_20261122_163159_637[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xbe, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui281_20261122_172516_666[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xbe, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui282_20261122_175639_713[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x7e, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui283_20261122_182145_752[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x6e, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui284_20261122_184053_596[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xae, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui285_20261122_200416_794[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x52, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui286_20261122_210000_669[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0xb2, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui287_20261123_073103_726[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x9a, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui288_20261123_111731_619[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0x82, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui289_20261123_145609_520[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0xa2, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui290_20261123_154449_531[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x72, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui291_20261123_162653_593[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0xda, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui292_20261124_115149_415[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0x90,
    0x60, 0x6a, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui293_20261124_142714_653[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0x90,
    0x60, 0x66, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui294_20261124_150042_343[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0x90,
    0x60, 0xd6, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui295_20261124_163606_265[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xb0,
    0x60, 0xc2, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui296_20261124_172147_184[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x02, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui297_20261124_173426_518[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xe6, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui298_20261125_103652_469[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xfa, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui299_20261125_122353_852[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x32, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui300_20261125_150642_972[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xd2, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui301_20261125_172556_566[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x22, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui301_20261125_185212_566[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xf2, 0x44, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui302_20261125_200128_989[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xb0,
    0x60, 0xbe, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui303_20261125_220220_743[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x46, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui304_20261126_065935_817[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xf2, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui305_20261126_081320_041[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x02, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui306_20261126_085431_716[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x0a, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui307_20261126_094642_599[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x3a, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui308_20261126_105712_475[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x52, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui309_20261126_114351_176[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x82, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui310_20261126_120439_794[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xd2, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui311_20261126_123051_570[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x4a, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui312_20261126_124832_919[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x5a, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui313_20261126_152953_024[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x02, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui314_20261126_163329_337[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xfa, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui315_20261126_164253_423[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xaa, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui316_20261127_114616_384[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xa2, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui317_20261127_124349_956[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xb2, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui318_20261127_141416_586[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xea, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui319_20261127_151257_900[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0x62, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui320_20261127_221734_347[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0x62, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui321_20261128_072951_397[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x8a, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui322_20261128_082549_934[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0xfa, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui323_20261130_122042_597[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xd2, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui324_20261130_133921_786[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xa2, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui325_20261130_141836_360[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x9a, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui326_20261130_153922_964[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x92, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui327_20261206_093943_301[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x22, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui328_20261206_112942_683[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0x5e, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui329_20261206_123810_137[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x8e, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui330_20261206_135558_941[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xee, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui331_20261206_143335_140[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0x4e, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui332_20261206_160604_743[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x96, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui334_20261206_164417_542[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x06, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui335_20261206_173209_898[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x8e, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_rdbbudget_20261208_143842_853[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0x56, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_travelmap_20261208_161557_231[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xee, 0x42, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_uifont_20261208_165437_188[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xc6, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_fontfix_20261208_173501_447[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0x7e, 0x46, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_buttonhints_20261210_153726_368[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xd0,
    0x60, 0xf2, 0x47, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_wizardnav_20261210_164436_119[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0x4a, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_startplay_20261210_184113_013[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0xc2, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_hintfix_20261210_202149_338[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0xba, 0x43, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_selecthint_20261211_093610_567[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x93, 0x3e, 0x00, 0xf0,
    0x60, 0xca, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui277_20261122_141950_447[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xf0,
    0x60, 0xf6, 0x41, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui247_20261119_195421_482[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x73, 0x3e, 0x00, 0xd0,
    0x60, 0x42, 0x45, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};
static const unsigned char streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui157_20261116_111119_165[16] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0x53, 0x3e, 0x00, 0xf0,
    0x60, 0x76, 0x40, 0xf9, 0xa0, 0x00, 0x00, 0xb5,
};

static const unsigned char *streaming_assets_entry_guard_for_family(
    const dfu_build_family_contract *family)
{
    if (!family)
        return NULL;
    switch (family->family) {
    case DFU_BUILD_FAMILY_STOCK_V1_1_1_9:
        return streaming_assets_entry_guard_stock;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_V1_1_1_9:
        return streaming_assets_entry_guard_portable;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_DEVELOPMENT_V1_1_1_9:
        return streaming_assets_entry_guard_development;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_ISOLATION_RELEASE_V1_1_1_9:
        return streaming_assets_entry_guard_isolation_release;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_FRAMEWORK_PROFILING_V1_1_1_9:
        return streaming_assets_entry_guard_framework_profiling;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_SOURCE_TIMINGS_V1_1_1_9:
        return streaming_assets_entry_guard_source_timings;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_FRAMEWORK_NO_PROFILER_RECORDER_V1_1_1_9:
        return streaming_assets_entry_guard_framework_no_profiler_recorder;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_CLEAN_PERFORMANCE_V1_1_1_9:
        return streaming_assets_entry_guard_clean_performance;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_TERRAIN_SOLID_ALBEDO_DIAGNOSTIC_V1_1_1_9:
        return streaming_assets_entry_guard_terrain_solid_albedo;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_TERRAIN_SOLID_ALBEDO_RELEASE_EQUIVALENT_V1_1_1_9:
        return streaming_assets_entry_guard_terrain_solid_albedo_release_equivalent;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_RK3326_LOW_END_RENDERER_V1_1_1_9:
        return streaming_assets_entry_guard_rk3326_low_end_renderer;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_RK3326_HYBRID_NATURE_DISTANCE_TIERS_V1_1_1_9:
        return streaming_assets_entry_guard_rk3326_hybrid_nature_distance_tiers;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_RK3326_HYBRID_NATURE_DISTANCE_TIERS_VISIBILITY_DIAGNOSTIC_V1_1_1_9:
        return streaming_assets_entry_guard_rk3326_hybrid_nature_distance_tiers_visibility_diagnostic;
    case DFU_BUILD_FAMILY_PORTABLE_COOKED_RUNTIME_RK3326_HYBRID_NATURE_DISTANCE_TIERS_VISIBILITY_SNAPSHOT_ONLY_V1_1_1_9:
        return streaming_assets_entry_guard_rk3326_hybrid_nature_distance_tiers_visibility_snapshot_only;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_GLOBAL_ARRAY_CLEAN_PERFORMANCE_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_global_array_clean_performance;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_ARRAY_PERF_DIAGNOSTICS_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_array_perf_diagnostics;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_ARRAY_ACTIVATION_DIAGNOSTICS_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_array_activation_diagnostics;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_ARRAY_SLOT_REJECT_REASONS_DIAGNOSTICS_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_array_slot_reject_reasons_diagnostics;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_ARRAY_FREEZE_ISOLATION_CLEAN_RUNTIME_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_array_freeze_isolation_clean_runtime;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_DEVICE_PAUSE_DIAGNOSTIC_RELEASE_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_device_pause_diagnostic_release;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_RK3326_LOW_END_RENDERER_RELEASE_20260928_01_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_rk3326_low_end_renderer_release_20260928_01;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_GENERIC_DIAGNOSTIC_TOOLBOX_RELEASE_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_generic_diagnostic_toolbox_release;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_RK3326_DUNGEONBLOCK_CULLING_AB_RELEASE_20261007_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_rk3326_dungeonblock_culling_ab_release_20261007;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_RK3326_DUNGEONBLOCK_CULLING_AB_RELEASE_20261007_02_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_rk3326_dungeonblock_culling_ab_release_20261007_02;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_RK3326_PRODUCTION_RELEASE_20261010_084837_560_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_rk3326_production_release_20261010_084837_560;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_CITYLIGHTS_ABC_DIAGNOSTIC_RELEASE_20261011_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_citylights_abc_diagnostic_release_20261011;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_RK3326_PRODUCTION_RELEASE_20261011_194929_282_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_rk3326_production_release_20261011_194929_282;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_ONLY_DIAGNOSTIC_RELEASE_20261020_061826_666_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_only_diagnostic_release_20261020_061826_666;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261020_092647_048_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_092647_048;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261020_112259_441_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_112259_441;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261020_130507_455_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_130507_455;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261020_152606_548_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_152606_548;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261020_165447_904_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_registration_trace_diagnostic_release_20261020_165447_904;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261020_183947_069_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_183947_069;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261020_202606_984_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_202606_984;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261021_112912_546_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261021_112912_546;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261021_132713_229_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261021_132713_229;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261021_163840_256_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261021_163840_256;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261021_192104_467_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261021_192104_467;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_142910_115_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_142910_115;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_183808_181_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_183808_181;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261023_092309_463_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261023_092309_463;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261024_151022_842_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261024_151022_842;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_063936_819_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_array_runtime_activation_optimization_manager_diagnostic_release_20261025_063936_819;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_083057_783_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_array_runtime_activation_optimization_manager_diagnostic_release_20261025_083057_783;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_102442_186_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_array_runtime_activation_optimization_manager_diagnostic_release_20261025_102442_186;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_151213_876_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_array_runtime_activation_optimization_manager_diagnostic_release_20261025_151213_876;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_ARRAY_SOURCE_SELECTOR_DIAGNOSTIC_RELEASE_20261026_054059_849_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_array_source_selector_diagnostic_release_20261026_054059_849;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261028_051840_324_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261028_051840_324;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261028_090320_144_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261028_090320_144;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261028_173829_789_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261028_173829_789;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261029_125918_888_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261029_125918_888;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261029_194218_177_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261029_194218_177;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261030_073721_511_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261030_073721_511;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261030_114127_899_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261030_114127_899;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261030_214101_524_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261030_214101_524;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261031_083949_353_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261031_083949_353;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261031_191003_638_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261031_191003_638;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261101_120206_654_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261101_120206_654;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261101_170923_483_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261101_170923_483;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_DEVICE_GENERATED_RELEASE_20261102_093517_465_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_device_generated_release_20261102_093517_465;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_MEMORY_COUNTERS_20261106_132747_550_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_memory_counters_20261106_132747_550;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_MEMORY_SNAPSHOT_20261106_164150_531_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_memory_snapshot_20261106_164150_531;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_STALE_READER_FIX_20261106_204320_677_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_stale_reader_fix_20261106_204320_677;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ARENA2_DISK_EXPERIMENT_20261107_055336_347_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_arena2_disk_experiment_20261107_055336_347;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_TEXTURE_16BIT_EXPERIMENT_20261107_112827_597_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_texture_16bit_experiment_20261107_112827_597;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_PROBE_20261107_141326_764_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_probe_20261107_141326_764;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_PROBE_V2_20261107_160150_565_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_probe_v2_20261107_160150_565;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_JOB_20261107_192236_054_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_job_20261107_192236_054;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_PLUGIN_20261107_201648_160_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_plugin_20261107_201648_160;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI_20261107_212323_496_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui_20261107_212323_496;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_CITY_20261107_215141_600_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_city_20261107_215141_600;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_FINAL_20261108_063630_790_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_final_20261108_063630_790;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI2_20261108_111928_479_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui2_20261108_111928_479;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI3_20261108_153116_563_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui3_20261108_153116_563;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI4_20261108_174450_772_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui4_20261108_174450_772;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI5_20261108_191032_134_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui5_20261108_191032_134;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI6_20261108_201055_266_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui6_20261108_201055_266;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI7_20261108_205454_002_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui7_20261108_205454_002;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI8_20261108_212406_852_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui8_20261108_212406_852;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI9_20261109_055532_489_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui9_20261109_055532_489;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI10_20261109_063650_129_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui10_20261109_063650_129;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI11_20261109_072156_968_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui11_20261109_072156_968;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI12_20261109_083043_465_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui12_20261109_083043_465;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI13_20261109_094355_061_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui13_20261109_094355_061;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI14_20261109_110054_487_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui14_20261109_110054_487;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI15_20261109_115639_996_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui15_20261109_115639_996;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI16_20261109_124623_230_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui16_20261109_124623_230;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI17_20261109_133153_151_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui17_20261109_133153_151;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI18_20261109_140201_623_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui18_20261109_140201_623;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI19_20261109_143807_484_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui19_20261109_143807_484;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI20_20261109_150226_926_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui20_20261109_150226_926;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI21_20261109_152400_983_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui21_20261109_152400_983;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI22_20261109_165651_190_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui22_20261109_165651_190;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI23_20261109_173353_514_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui23_20261109_173353_514;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI24_20261109_175117_713_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui24_20261109_175117_713;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI25_20261109_182630_478_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui25_20261109_182630_478;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI26_20261109_184854_365_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui26_20261109_184854_365;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI27_20261109_190724_983_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui27_20261109_190724_983;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI28_20261109_192843_610_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui28_20261109_192843_610;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI29_20261109_194813_756_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui29_20261109_194813_756;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI30_20261109_200553_047_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui30_20261109_200553_047;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI31_20261109_203020_364_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui31_20261109_203020_364;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI32_20261109_205452_687_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui32_20261109_205452_687;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI33_20261109_211226_769_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui33_20261109_211226_769;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI34_20261109_213329_979_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui34_20261109_213329_979;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI35_20261109_220004_818_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui35_20261109_220004_818;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI36_20261109_222557_085_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui36_20261109_222557_085;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI37_20261109_224800_132_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui37_20261109_224800_132;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI38_20261109_230804_626_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui38_20261109_230804_626;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI39_20261109_232347_191_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui39_20261109_232347_191;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI40_20261109_233914_288_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui40_20261109_233914_288;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI41_20261110_051402_515_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui41_20261110_051402_515;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI42_20261110_061035_898_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui42_20261110_061035_898;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI43_20261110_063240_783_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui43_20261110_063240_783;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI44_20261110_091920_773_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui44_20261110_091920_773;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI45_20261110_100252_562_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui45_20261110_100252_562;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI46_20261110_103315_962_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui46_20261110_103315_962;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI47_20261110_105152_267_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui47_20261110_105152_267;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI48_20261110_110702_320_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui48_20261110_110702_320;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI49_20261110_112308_214_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui49_20261110_112308_214;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI50_20261110_115800_870_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui50_20261110_115800_870;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI51_20261110_122155_494_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui51_20261110_122155_494;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI52_20261110_130650_031_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui52_20261110_130650_031;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI53_20261110_131613_298_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui53_20261110_131613_298;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI54_20261110_133555_698_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui54_20261110_133555_698;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI55_20261110_140828_427_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui55_20261110_140828_427;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI56_20261110_143240_622_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui56_20261110_143240_622;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI57_20261110_145700_085_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui57_20261110_145700_085;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI58_20261110_151705_916_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui58_20261110_151705_916;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI59_20261110_153129_202_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui59_20261110_153129_202;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI60_20261110_154840_810_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui60_20261110_154840_810;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI61_20261110_161256_963_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui61_20261110_161256_963;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI62_20261110_163050_585_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui62_20261110_163050_585;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI63_20261110_165356_804_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui63_20261110_165356_804;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI64_20261110_172937_654_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui64_20261110_172937_654;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI65_20261110_181215_749_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui65_20261110_181215_749;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI66_20261110_183012_700_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui66_20261110_183012_700;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI67_20261110_184953_492_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui67_20261110_184953_492;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI68_20261110_192440_944_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui68_20261110_192440_944;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI69_20261110_194131_952_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui69_20261110_194131_952;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI70_20261110_201453_142_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui70_20261110_201453_142;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI71_20261110_212116_143_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui71_20261110_212116_143;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI72_20261110_213445_815_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui72_20261110_213445_815;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI73_20261110_215423_142_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui73_20261110_215423_142;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI74_20261111_064522_399_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui74_20261111_064522_399;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI76_20261111_072206_079_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui76_20261111_072206_079;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI77_20261111_074903_337_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui77_20261111_074903_337;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI78_20261111_090042_613_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui78_20261111_090042_613;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI79_20261111_104224_386_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui79_20261111_104224_386;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI80_20261111_120029_530_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui80_20261111_120029_530;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI81_20261111_184137_153_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui81_20261111_184137_153;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI82_20261111_191400_848_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui82_20261111_191400_848;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI83_20261111_222451_285_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui83_20261111_222451_285;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI84_20261112_052214_068_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui84_20261112_052214_068;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI85_20261112_085841_367_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui85_20261112_085841_367;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI86_20261112_091732_462_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui86_20261112_091732_462;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI87_20261112_092217_412_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui87_20261112_092217_412;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI88_20261112_102303_739_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui88_20261112_102303_739;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI89_20261112_131106_656_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui89_20261112_131106_656;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI90_20261112_195247_186_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui90_20261112_195247_186;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI91_20261112_203031_825_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui91_20261112_203031_825;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI92_20261112_204932_557_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui92_20261112_204932_557;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI93_20261112_212645_424_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui93_20261112_212645_424;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI94_20261112_220053_191_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui94_20261112_220053_191;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI95_20261112_222809_537_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui95_20261112_222809_537;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI96_20261113_065253_496_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui96_20261113_065253_496;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI97_20261113_073358_810_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui97_20261113_073358_810;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI98_20261113_075526_359_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui98_20261113_075526_359;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI99_20261113_081624_663_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui99_20261113_081624_663;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI100_20261113_085418_551_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui100_20261113_085418_551;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI101_20261113_092404_125_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui101_20261113_092404_125;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI102_20261113_095823_112_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui102_20261113_095823_112;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI103_20261113_105105_076_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui103_20261113_105105_076;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI104_20261113_123919_338_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui104_20261113_123919_338;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI105_20261113_125549_618_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui105_20261113_125549_618;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI106_20261113_133403_400_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui106_20261113_133403_400;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI107_20261113_134600_326_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui107_20261113_134600_326;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI108_20261113_141324_953_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui108_20261113_141324_953;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI109_20261113_151520_255_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui109_20261113_151520_255;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI110_20261113_155525_530_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui110_20261113_155525_530;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI111_20261113_163526_100_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui111_20261113_163526_100;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI112_20261113_165314_001_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui112_20261113_165314_001;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI113_20261113_181321_232_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui113_20261113_181321_232;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI114_20261113_194249_664_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui114_20261113_194249_664;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI115_20261114_055825_759_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui115_20261114_055825_759;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI116_20261114_062231_476_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui116_20261114_062231_476;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI117_20261114_073606_195_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui117_20261114_073606_195;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI118_20261114_075921_232_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui118_20261114_075921_232;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI119_20261114_081315_349_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui119_20261114_081315_349;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI120_20261114_091803_456_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui120_20261114_091803_456;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI121_20261114_094730_681_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui121_20261114_094730_681;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI122_20261114_123551_244_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui122_20261114_123551_244;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI123_20261114_133603_950_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui123_20261114_133603_950;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI124_20261114_140242_887_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui124_20261114_140242_887;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI125_20261114_154013_173_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui125_20261114_154013_173;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI127_20261114_160742_000_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui127_20261114_160742_000;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI128_20261114_190131_052_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui128_20261114_190131_052;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI129_20261114_194321_594_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui129_20261114_194321_594;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI130_20261114_200303_768_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui130_20261114_200303_768;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI131_20261114_203751_185_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui131_20261114_203751_185;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI132_20261114_210716_399_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui132_20261114_210716_399;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI133_20261114_211417_383_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui133_20261114_211417_383;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI134_20261115_054141_659_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui134_20261115_054141_659;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI135_20261115_074030_177_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui135_20261115_074030_177;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI136_20261115_091916_672_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui136_20261115_091916_672;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI137_20261115_092916_954_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui137_20261115_092916_954;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI138_20261115_095654_719_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui138_20261115_095654_719;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI139_20261115_102218_071_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui139_20261115_102218_071;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI140_20261115_105424_660_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui140_20261115_105424_660;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI141_20261115_112512_533_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui141_20261115_112512_533;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI142_20261115_120156_446_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui142_20261115_120156_446;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI143_20261115_123814_998_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui143_20261115_123814_998;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI144_20261115_142031_481_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui144_20261115_142031_481;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI145_20261115_151055_229_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui145_20261115_151055_229;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI146_20261115_153517_647_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui146_20261115_153517_647;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI147_20261115_163533_934_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui147_20261115_163533_934;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI148_20261115_173240_240_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui148_20261115_173240_240;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI149_20261115_175746_579_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui149_20261115_175746_579;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI150_20261115_181329_971_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui150_20261115_181329_971;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI151_20261115_185545_741_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui151_20261115_185545_741;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI152_20261115_192446_610_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui152_20261115_192446_610;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI153_20261115_203559_198_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui153_20261115_203559_198;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI154_20261116_094558_749_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui154_20261116_094558_749;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI155_20261116_102604_777_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui155_20261116_102604_777;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI156_20261116_104512_608_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui156_20261116_104512_608;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI158_20261116_111807_554_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui158_20261116_111807_554;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI159_20261116_114633_233_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui159_20261116_114633_233;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI160_20261116_122704_436_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui160_20261116_122704_436;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI161_20261116_124619_742_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui161_20261116_124619_742;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI162_20261116_130552_157_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui162_20261116_130552_157;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI163_20261116_131540_108_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui163_20261116_131540_108;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI164_20261116_133006_312_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui164_20261116_133006_312;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI165_20261116_134942_425_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui165_20261116_134942_425;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI166_20261116_140503_959_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui166_20261116_140503_959;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI167_20261116_162108_075_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui167_20261116_162108_075;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI169_20261116_181253_024_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui169_20261116_181253_024;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI170_20261116_182827_042_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui170_20261116_182827_042;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI171_20261116_193454_004_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui171_20261116_193454_004;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI172_20261116_195215_230_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui172_20261116_195215_230;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI173_20261117_070711_368_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui173_20261117_070711_368;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI174_20261117_073704_390_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui174_20261117_073704_390;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI175_20261117_081145_924_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui175_20261117_081145_924;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI176_20261117_083523_201_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui176_20261117_083523_201;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI177_20261117_085132_148_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui177_20261117_085132_148;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI179_20261117_091204_417_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui179_20261117_091204_417;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI180_20261117_095117_471_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui180_20261117_095117_471;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI181_20261117_100835_824_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui181_20261117_100835_824;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI182_20261117_104522_718_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui182_20261117_104522_718;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI183_20261117_110845_810_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui183_20261117_110845_810;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI184_20261117_115937_801_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui184_20261117_115937_801;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI185_20261117_124124_490_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui185_20261117_124124_490;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI186_20261117_130147_085_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui186_20261117_130147_085;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI187_20261117_134919_951_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui187_20261117_134919_951;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI188_20261117_140343_250_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui188_20261117_140343_250;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI189_20261117_142804_216_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui189_20261117_142804_216;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI190_20261117_145658_285_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui190_20261117_145658_285;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI191_20261117_153601_183_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui191_20261117_153601_183;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI192_20261117_160703_652_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui192_20261117_160703_652;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI193_20261117_162600_461_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui193_20261117_162600_461;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI194_20261117_164623_300_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui194_20261117_164623_300;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI195_20261117_170347_960_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui195_20261117_170347_960;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI196_20261117_171442_529_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui196_20261117_171442_529;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI198_20261117_180602_377_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui198_20261117_180602_377;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI199_20261117_191539_209_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui199_20261117_191539_209;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI200_20261117_193251_514_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui200_20261117_193251_514;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI201_20261117_195209_054_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui201_20261117_195209_054;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI202_20261117_200335_686_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui202_20261117_200335_686;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI203_20261117_201448_334_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui203_20261117_201448_334;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI204_20261117_202932_249_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui204_20261117_202932_249;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI205_20261117_204308_847_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui205_20261117_204308_847;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI206_20261117_205813_684_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui206_20261117_205813_684;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI207_20261117_211045_089_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui207_20261117_211045_089;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI208_20261118_062557_429_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui208_20261118_062557_429;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI209_20261118_064139_664_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui209_20261118_064139_664;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI210_20261118_090630_493_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui210_20261118_090630_493;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI211_20261118_094557_494_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui211_20261118_094557_494;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI212_20261118_100751_550_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui212_20261118_100751_550;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI213_20261118_102241_549_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui213_20261118_102241_549;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI214_20261118_104355_111_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui214_20261118_104355_111;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI215_20261118_110240_619_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui215_20261118_110240_619;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI216_20261118_111716_445_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui216_20261118_111716_445;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI218_20261118_115204_443_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui218_20261118_115204_443;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI219_20261118_123135_556_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui219_20261118_123135_556;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI220_20261118_125249_634_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui220_20261118_125249_634;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI221_20261118_140333_286_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui221_20261118_140333_286;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI223_20261118_142304_692_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui223_20261118_142304_692;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI224_20261118_154306_949_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui224_20261118_154306_949;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI226_20261118_174558_429_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui226_20261118_174558_429;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI227_20261118_183825_278_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui227_20261118_183825_278;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI228_20261118_192553_122_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui228_20261118_192553_122;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI229_20261118_204543_725_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui229_20261118_204543_725;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI230_20261118_211112_104_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui230_20261118_211112_104;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI231_20261119_093300_358_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui231_20261119_093300_358;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI232_20261119_095949_328_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui232_20261119_095949_328;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI233_20261119_102203_282_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui233_20261119_102203_282;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI235_20261119_120215_380_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui235_20261119_120215_380;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI237_20261119_132350_095_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui237_20261119_132350_095;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI238_20261119_152042_394_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui238_20261119_152042_394;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI239_20261119_154937_925_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui239_20261119_154937_925;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI240_20261119_161450_383_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui240_20261119_161450_383;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI241_20261119_165728_151_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui241_20261119_165728_151;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI242_20261119_173233_546_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui242_20261119_173233_546;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI243_20261119_175002_189_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui243_20261119_175002_189;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI244_20261119_180950_517_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui244_20261119_180950_517;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI245_20261119_184001_551_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui245_20261119_184001_551;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI246_20261119_191028_159_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui246_20261119_191028_159;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI249_20261119_203146_430_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui249_20261119_203146_430;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI250_20261120_063832_643_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui250_20261120_063832_643;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI251_20261120_073146_560_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui251_20261120_073146_560;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI252_20261120_075037_373_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui252_20261120_075037_373;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI253_20261120_084200_071_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui253_20261120_084200_071;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI254_20261120_090920_158_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui254_20261120_090920_158;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI255_20261120_092935_429_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui255_20261120_092935_429;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI256_20261120_100828_043_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui256_20261120_100828_043;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI257_20261120_125338_241_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui257_20261120_125338_241;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI258_20261120_153321_746_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui258_20261120_153321_746;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI259_20261120_161408_730_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui259_20261120_161408_730;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI260_20261120_180714_724_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui260_20261120_180714_724;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI261_20261120_195944_254_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui261_20261120_195944_254;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI262_20261121_075747_307_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui262_20261121_075747_307;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI263_20261121_083708_674_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui263_20261121_083708_674;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI264_20261121_111226_878_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui264_20261121_111226_878;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI265_20261121_133727_963_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui265_20261121_133727_963;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI266_20261121_140348_673_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui266_20261121_140348_673;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI267_20261121_144117_787_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui267_20261121_144117_787;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI268_20261121_152340_868_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui268_20261121_152340_868;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI269_20261121_155225_714_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui269_20261121_155225_714;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI270_20261121_172046_499_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui270_20261121_172046_499;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI271_20261121_180715_433_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui271_20261121_180715_433;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI272_20261121_182652_715_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui272_20261121_182652_715;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI273_20261121_192023_900_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui273_20261121_192023_900;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI274_20261122_101850_627_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui274_20261122_101850_627;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI275_20261122_105345_934_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui275_20261122_105345_934;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI276_20261122_114231_962_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui276_20261122_114231_962;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI278_20261122_145027_017_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui278_20261122_145027_017;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI279_20261122_161130_782_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui279_20261122_161130_782;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI280_20261122_163159_637_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui280_20261122_163159_637;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI281_20261122_172516_666_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui281_20261122_172516_666;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI282_20261122_175639_713_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui282_20261122_175639_713;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI283_20261122_182145_752_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui283_20261122_182145_752;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI284_20261122_184053_596_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui284_20261122_184053_596;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI285_20261122_200416_794_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui285_20261122_200416_794;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI286_20261122_210000_669_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui286_20261122_210000_669;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI287_20261123_073103_726_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui287_20261123_073103_726;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI288_20261123_111731_619_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui288_20261123_111731_619;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI289_20261123_145609_520_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui289_20261123_145609_520;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI290_20261123_154449_531_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui290_20261123_154449_531;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI291_20261123_162653_593_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui291_20261123_162653_593;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI292_20261124_115149_415_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui292_20261124_115149_415;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI293_20261124_142714_653_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui293_20261124_142714_653;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI294_20261124_150042_343_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui294_20261124_150042_343;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI295_20261124_163606_265_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui295_20261124_163606_265;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI296_20261124_172147_184_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui296_20261124_172147_184;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI297_20261124_173426_518_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui297_20261124_173426_518;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI298_20261125_103652_469_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui298_20261125_103652_469;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI299_20261125_122353_852_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui299_20261125_122353_852;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI300_20261125_150642_972_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui300_20261125_150642_972;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI301_20261125_172556_566_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui301_20261125_172556_566;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI301_20261125_185212_566_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui301_20261125_185212_566;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI302_20261125_200128_989_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui302_20261125_200128_989;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI303_20261125_220220_743_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui303_20261125_220220_743;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI304_20261126_065935_817_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui304_20261126_065935_817;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI305_20261126_081320_041_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui305_20261126_081320_041;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI306_20261126_085431_716_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui306_20261126_085431_716;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI307_20261126_094642_599_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui307_20261126_094642_599;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI308_20261126_105712_475_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui308_20261126_105712_475;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI309_20261126_114351_176_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui309_20261126_114351_176;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI310_20261126_120439_794_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui310_20261126_120439_794;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI311_20261126_123051_570_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui311_20261126_123051_570;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI312_20261126_124832_919_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui312_20261126_124832_919;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI313_20261126_152953_024_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui313_20261126_152953_024;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI314_20261126_163329_337_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui314_20261126_163329_337;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI315_20261126_164253_423_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui315_20261126_164253_423;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI316_20261127_114616_384_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui316_20261127_114616_384;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI317_20261127_124349_956_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui317_20261127_124349_956;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI318_20261127_141416_586_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui318_20261127_141416_586;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI319_20261127_151257_900_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui319_20261127_151257_900;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI320_20261127_221734_347_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui320_20261127_221734_347;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI321_20261128_072951_397_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui321_20261128_072951_397;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI322_20261128_082549_934_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui322_20261128_082549_934;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI323_20261130_122042_597_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui323_20261130_122042_597;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI324_20261130_133921_786_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui324_20261130_133921_786;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI325_20261130_141836_360_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui325_20261130_141836_360;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI326_20261130_153922_964_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui326_20261130_153922_964;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI327_20261206_093943_301_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui327_20261206_093943_301;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI328_20261206_112942_683_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui328_20261206_112942_683;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI329_20261206_123810_137_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui329_20261206_123810_137;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI330_20261206_135558_941_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui330_20261206_135558_941;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI331_20261206_143335_140_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui331_20261206_143335_140;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI332_20261206_160604_743_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui332_20261206_160604_743;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI334_20261206_164417_542_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui334_20261206_164417_542;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI335_20261206_173209_898_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui335_20261206_173209_898;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_RDBBUDGET_20261208_143842_853_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_rdbbudget_20261208_143842_853;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_TRAVELMAP_20261208_161557_231_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_travelmap_20261208_161557_231;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UIFONT_20261208_165437_188_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_uifont_20261208_165437_188;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_FONTFIX_20261208_173501_447_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_fontfix_20261208_173501_447;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_BUTTONHINTS_20261210_153726_368_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_buttonhints_20261210_153726_368;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_WIZARDNAV_20261210_164436_119_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_wizardnav_20261210_164436_119;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_STARTPLAY_20261210_184113_013_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_startplay_20261210_184113_013;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_HINTFIX_20261210_202149_338_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_hintfix_20261210_202149_338;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_SELECTHINT_20261211_093610_567_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_selecthint_20261211_093610_567;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI277_20261122_141950_447_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui277_20261122_141950_447;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI247_20261119_195421_482_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui247_20261119_195421_482;
    case DFU_BUILD_FAMILY_PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_UI157_20261116_111119_165_V1_1_1_9:
        return streaming_assets_entry_guard_runtime_v2_r36s_compact_astc_texture_ui157_20261116_111119_165;
    default:
        return NULL;
    }
}

/* Owner il2cpp allocation/rooting surface used by the generated getter
 * replacement.  The typedefs are unconditional so the host contract test can
 * drive the same lifetime policy without a managed runtime. */
typedef void *(*dfu_il2cpp_string_new_fn)(const char *text);
typedef uint32_t (*dfu_il2cpp_gchandle_new_fn)(void *object, int32_t pinned);
typedef void *(*dfu_il2cpp_gchandle_get_target_fn)(uint32_t handle);
typedef void (*dfu_il2cpp_gchandle_free_fn)(uint32_t handle);

/* The cached value must be a GC root, not a bare String_t*: the collection
 * that follows the managed frame which produced the string may move or free
 * it, and managed code then dereferences whatever this getter returned. */
typedef struct dfu_streaming_assets_string_cache {
    uint32_t handle;
    void *target;
} dfu_streaming_assets_string_cache;

#if defined(__aarch64__)
static pthread_mutex_t streaming_assets_lock = PTHREAD_MUTEX_INITIALIZER;
static dfu_il2cpp_string_new_fn streaming_assets_string_new;
static dfu_il2cpp_gchandle_new_fn streaming_assets_gchandle_new;
static dfu_il2cpp_gchandle_get_target_fn streaming_assets_gchandle_get_target;
static dfu_il2cpp_gchandle_free_fn streaming_assets_gchandle_free;
static dfu_streaming_assets_string_cache streaming_assets_string_cache;
static char streaming_assets_path[PATH_MAX];
static char streaming_assets_root_tag[16];
static int streaming_assets_reported;
static int streaming_assets_degraded_reported;
#endif

#if defined(__aarch64__) || defined(DFU_STREAMING_ASSETS_HOST_CONTRACT_TEST)
/* A published root that cannot be opened is not a usable streaming-assets
 * root.  The getter replacement is only armed for an existing directory so a
 * typo, an unmounted partition, or a case mismatch fails closed at startup
 * instead of returning a path the owner AssetManager cannot open. */
static int streaming_assets_root_is_directory(const char *root)
{
    struct stat status;

    return root && *root && stat(root, &status) == 0 &&
           S_ISDIR(status.st_mode);
}

/* Bounded case-mismatch probe for the receipt: when the root is missing, look
 * for the last component's case-insensitive twin in its parent directory and
 * return that exact spelling so the candidate is visible in the diagnostic. */
static int streaming_assets_root_case_candidate(const char *root, char *out,
                                               size_t out_size)
{
    char parent[PATH_MAX];
    const char *leaf;
    const char *slash;
    DIR *directory;
    struct dirent *entry;
    unsigned scanned = 0;
    int found = -1;
    int written;

    if (!root || !*root || !out || out_size == 0)
        return -1;
    slash = strrchr(root, '/');
    if (!slash) {
        leaf = root;
        (void)snprintf(parent, sizeof(parent), ".");
    } else {
        leaf = slash + 1;
        if (!*leaf)
            return -1;
        if (slash == root)
            (void)snprintf(parent, sizeof(parent), "/");
        else
            (void)snprintf(parent, sizeof(parent), "%.*s",
                           (int)(slash - root), root);
    }
    directory = opendir(parent);
    if (!directory)
        return -1;
    while ((entry = readdir(directory)) != NULL && scanned++ < 4096u) {
        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0 ||
            strcasecmp(entry->d_name, leaf) != 0)
            continue;
        if (strcmp(parent, "/") == 0)
            written = snprintf(out, out_size, "/%s", entry->d_name);
        else
            written = snprintf(out, out_size, "%s/%s", parent,
                               entry->d_name);
        if (written >= 0 && (size_t)written < out_size)
            found = 0;
        break;
    }
    closedir(directory);
    return found;
}

/* Resolve the cached string through its GC handle.  A target the handle no
 * longer reports is treated as absent, and without a complete gchandle API no
 * previous target is handed back at all: a bare pointer is not a root. */
static void *streaming_assets_cache_target(
    dfu_streaming_assets_string_cache *cache,
    dfu_il2cpp_gchandle_get_target_fn get_target)
{
    void *target;

    if (!cache || !cache->handle || !get_target)
        return NULL;
    target = get_target(cache->handle);
    cache->target = target;
    return target;
}

/* Publish a freshly created string.  With the owner gchandle API available the
 * string is pinned and only then cached; otherwise it stays valid for the
 * current call only and is never stored.  A handle whose target the collector
 * already reclaimed is retired and replaced rather than handed back. */
static void *streaming_assets_cache_publish(
    dfu_streaming_assets_string_cache *cache, void *string,
    dfu_il2cpp_gchandle_new_fn new_handle,
    dfu_il2cpp_gchandle_free_fn free_handle)
{
    uint32_t handle;

    if (!cache || !string)
        return NULL;
    if (cache->handle && cache->target)
        return cache->target; /* another caller rooted a live target first */
    if (!new_handle)
        return string;
    handle = new_handle(string, 1);
    if (!handle)
        return string;
    if (cache->handle) {
        if (free_handle)
            free_handle(cache->handle);
        cache->handle = 0;
        cache->target = NULL;
    }
    cache->handle = handle;
    cache->target = string;
    return string;
}

/* Managed code dereferences the returned String_t*; this boundary therefore
 * never returns NULL while an allocator is available.  A failed path
 * allocation degrades to an empty string and is reported as such. */
static void *streaming_assets_string_allocate(
    dfu_il2cpp_string_new_fn string_new, const char *path, int *degraded)
{
    void *result;

    if (degraded)
        *degraded = 0;
    if (!string_new)
        return NULL;
    if (path && *path) {
        result = string_new(path);
        if (result)
            return result;
    }
    if (degraded)
        *degraded = 1;
    return string_new("");
}
#endif

/* Normalize the base of the published root.  "./" components and duplicated
 * separators carry no meaning for the owner AssetManager and hide the exact
 * root in the receipt, so the published path never keeps them.  A base that
 * only held those components keeps its directory meaning ("." or "/"). */
static int streaming_assets_normalize_root(const char *source, char *destination,
                                           size_t destination_size)
{
    const char *cursor;
    size_t written = 0;
    int absolute;

    if (!source || !*source || !destination || destination_size == 0)
        return -1;
    cursor = source;
    while (*cursor == '/')
        ++cursor;
    absolute = cursor != source;
    while (*cursor) {
        const char *component = cursor;
        size_t length;

        while (*cursor && *cursor != '/')
            ++cursor;
        length = (size_t)(cursor - component);
        while (*cursor == '/')
            ++cursor;
        if (length == 0 || (length == 1 && component[0] == '.'))
            continue;
        if (written == 0 && absolute) {
            if (destination_size < 2)
                return -1;
            destination[written++] = '/';
        } else if (written != 0 && destination[written - 1] != '/') {
            if (written + 1 >= destination_size)
                return -1;
            destination[written++] = '/';
        }
        if (length > destination_size - written - 1)
            return -1;
        memcpy(destination + written, component, length);
        written += length;
    }
    if (written == 0) {
        if (destination_size < 2)
            return -1;
        destination[written++] = absolute ? '/' : '.';
    }
    destination[written] = '\0';
    return 0;
}

int dfu_streaming_assets_entry_guard_matches(
    const dfu_build_family_contract *family,
    const unsigned char *candidate,
    size_t candidate_size)
{
    const unsigned char *expected;
    const dfu_build_family_contract *registered_family;

    if (!family || family->streaming_assets_supported != 1 || !candidate ||
        candidate_size != DFU_STREAMING_ASSETS_ENTRY_GUARD_SIZE)
        return 0;
    registered_family = dfu_build_family_for_id(family->family);
    if (!registered_family ||
        registered_family->streaming_assets_supported != 1 ||
        family->streaming_assets_target_vma !=
            registered_family->streaming_assets_target_vma)
        return 0;
    expected = streaming_assets_entry_guard_for_family(family);
    return expected &&
           memcmp(candidate, expected,
                  DFU_STREAMING_ASSETS_ENTRY_GUARD_SIZE) == 0;
}

#if defined(__aarch64__)
static int module_basename_is_libil2cpp(const char *module_path)
{
    const char *basename;

    if (!module_path)
        return 0;
    basename = strrchr(module_path, '/');
    basename = basename ? basename + 1 : module_path;
    return strcmp(basename, "libil2cpp.so") == 0;
}
#endif

int dfu_streaming_assets_build_path(const char *override_root,
                                   const char *files_dir,
                                   char *destination,
                                   size_t destination_size)
{
    const char *source = override_root;
    char normalized[PATH_MAX];
    size_t length;
    int written;

    if (!destination || destination_size == 0)
        return -1;
    if (!source || !*source)
        source = files_dir;
    if (!source || !*source)
        return -1;
    if (streaming_assets_normalize_root(source, normalized,
                                        sizeof(normalized)) != 0)
        return -1;

    length = strlen(normalized);
    if (length == 1 && normalized[0] == '/') {
        written = snprintf(destination, destination_size,
                           "/DaggerfallUnity/assets");
    } else if (override_root && *override_root) {
        written = snprintf(destination, destination_size,
                           "%.*s", (int)length, normalized);
    } else {
        written = snprintf(destination, destination_size,
                           "%.*s/DaggerfallUnity/assets", (int)length,
                           normalized);
    }
    if (written < 0 || (size_t)written >= destination_size)
        return -1;
    return 0;
}

#if defined(__aarch64__)
/* This is the replacement target for the generated no-argument IL2CPP
 * getter.  It returns an actual IL2CPP string created by the owner export,
 * never a host/JNI stand-in.
 *
 * At this exact owner boundary, the generated getter's hidden
 * RuntimeMethod* arrives in x0 and is not consumed; the returned String_t*
 * is returned in x0.  The replacement intentionally has no explicit
 * argument and returns one pointer.  This pins the intended machine-level
 * AArch64 call shape only.  The returned string is rooted through the owner
 * gchandle API, so it stays reachable across later collections; when that API
 * is unavailable the string is rebuilt on every call instead of caching a
 * pointer the collector may move. */
typedef void *(*dfu_streaming_assets_getter_fn)(void);

static void *dfu_streaming_assets_path_getter(void)
{
    dfu_il2cpp_string_new_fn string_new;
    dfu_il2cpp_gchandle_new_fn new_handle;
    dfu_il2cpp_gchandle_free_fn free_handle;
    dfu_il2cpp_gchandle_get_target_fn get_target;
    char path[PATH_MAX];
    void *result;
    int degraded = 0;

    pthread_mutex_lock(&streaming_assets_lock);
    get_target = streaming_assets_gchandle_get_target;
    result = streaming_assets_cache_target(&streaming_assets_string_cache,
                                           get_target);
    if (result) {
        pthread_mutex_unlock(&streaming_assets_lock);
        return result;
    }
    string_new = streaming_assets_string_new;
    new_handle = streaming_assets_gchandle_new;
    free_handle = streaming_assets_gchandle_free;
    (void)snprintf(path, sizeof(path), "%s", streaming_assets_path);
    pthread_mutex_unlock(&streaming_assets_lock);

    result = streaming_assets_string_allocate(string_new, path, &degraded);
    if (!result) {
        pthread_mutex_lock(&streaming_assets_lock);
        if (!streaming_assets_degraded_reported) {
            dfu_diag_emit("streaming-assets-path",
                          "state=unavailable reason=il2cpp_string_new-missing");
            streaming_assets_degraded_reported = 1;
        }
        pthread_mutex_unlock(&streaming_assets_lock);
        return NULL;
    }

    pthread_mutex_lock(&streaming_assets_lock);
    result = streaming_assets_cache_publish(&streaming_assets_string_cache,
                                            result, new_handle, free_handle);
    if (degraded && !streaming_assets_degraded_reported) {
        char detail[PATH_MAX + 96];
        (void)snprintf(detail, sizeof(detail),
                       "state=empty-fallback reason=path-string-allocation "
                       "path=%s",
                       path);
        dfu_diag_emit("streaming-assets-path", detail);
        streaming_assets_degraded_reported = 1;
    }
    if (!streaming_assets_reported) {
        char detail[PATH_MAX + 160];
        (void)snprintf(detail, sizeof(detail),
                       "state=returned path=%s root-tag=%s rooted=%s", path,
                       streaming_assets_root_tag,
                       streaming_assets_string_cache.handle ? "gchandle"
                                                            : "fresh");
        dfu_diag_emit("streaming-assets-path", detail);
        streaming_assets_reported = 1;
    }
    pthread_mutex_unlock(&streaming_assets_lock);
    return result;
}

#if defined(__GNUC__) || defined(__clang__)
_Static_assert(__builtin_types_compatible_p(
                   __typeof__(&dfu_streaming_assets_path_getter),
                   dfu_streaming_assets_getter_fn),
               "streaming-assets replacement must keep the no-argument pointer-returning AArch64 shape");
#endif
#endif

nxloader_result dfu_streaming_assets_arm(const char *module_path,
                                         nxloader_module *module,
                                         const char *files_dir,
                                         const dfu_build_family_contract *family)
{
#if !defined(__aarch64__)
    (void)module_path;
    (void)module;
    (void)files_dir;
    (void)family;
    dfu_diag_emit("streaming-assets-path", "state=skipped-not-aarch64");
    return NXLOADER_OK;
#else
    const char *override_root;
    unsigned char *target;
    const unsigned char *entry_guard;
    uintptr_t string_new_address = 0;
    uintptr_t gchandle_new_address = 0;
    uintptr_t gchandle_get_address = 0;
    uintptr_t gchandle_free_address = 0;
    const char *root_tag;
    char path[PATH_MAX];
    int rooted;
    nxloader_result result;

    if (!module_basename_is_libil2cpp(module_path) || !module || !family)
        return NXLOADER_OK;
    if (!family->streaming_assets_supported) {
        dfu_diag_emit("streaming-assets-path",
                      "state=skipped-unsupported-build-family");
        return NXLOADER_OK;
    }
    /* The 16 guard bytes are not unique: several registered families share the
     * same benchmark at the same VMA.  Re-check the module's own Build ID so a
     * guard from one family can never be applied to another family's binary. */
    if (!dfu_file_build_id_matches(module_path, family->libil2cpp_build_id)) {
        dfu_diag_emit("streaming-assets-path",
                      "state=module-build-id-mismatch");
        return NXLOADER_EUNRESOLVED;
    }
    entry_guard = streaming_assets_entry_guard_for_family(family);
    if (!entry_guard) {
        dfu_diag_emit("streaming-assets-path",
                      "state=unsupported-build-family-guard");
        return NXLOADER_EUNSUPPORTED;
    }
    target = nxloader_module_vma_to_pointer(
        module, family->streaming_assets_target_vma,
        sizeof(streaming_assets_entry_guard_stock));
    if (!target || !dfu_streaming_assets_entry_guard_matches(
                       family, target,
                       DFU_STREAMING_ASSETS_ENTRY_GUARD_SIZE)) {
        dfu_diag_emit("streaming-assets-path", "state=entry-guard-failed");
        return NXLOADER_EBOUNDS;
    }
    if (nxloader_module_find_export(module, "il2cpp_string_new",
                                     &string_new_address) != NXLOADER_OK ||
        !string_new_address) {
        dfu_diag_emit("streaming-assets-path",
                      "state=required-export-missing export=il2cpp_string_new");
        return NXLOADER_EUNRESOLVED;
    }
    /* A cached String_t* is not a GC root.  Root it through the owner gchandle
     * API when this exact module exports the complete set; a partial set is
     * treated as absent so the getter rebuilds the string per call instead of
     * caching a pointer the collector may move or free. */
    rooted = nxloader_module_find_export(module, "il2cpp_gchandle_new",
                                         &gchandle_new_address) == NXLOADER_OK &&
             nxloader_module_find_export(module, "il2cpp_gchandle_get_target",
                                         &gchandle_get_address) == NXLOADER_OK &&
             nxloader_module_find_export(module, "il2cpp_gchandle_free",
                                         &gchandle_free_address) == NXLOADER_OK &&
             gchandle_new_address && gchandle_get_address &&
             gchandle_free_address;
    override_root = getenv("DFU_ASSET_ROOT");
    root_tag = override_root && *override_root ? "override" : "files-dir";
    if (dfu_streaming_assets_build_path(override_root, files_dir,
                                        path, sizeof(path)) != 0) {
        dfu_diag_emit("streaming-assets-path", "state=path-build-failed");
        return NXLOADER_EINVAL;
    }
    /* The getter publishes this exact root to the owner AssetManager.  Fail
     * closed before arming when it is not an existing directory, and name the
     * case-insensitive candidate when that is what the root looks like. */
    if (!streaming_assets_root_is_directory(path)) {
        char candidate[PATH_MAX];
        char detail[PATH_MAX + 160];
        (void)snprintf(detail, sizeof(detail),
                       "state=asset-root-missing path=%s", path);
        dfu_diag_emit("streaming-assets-path", detail);
        if (streaming_assets_root_case_candidate(path, candidate,
                                                 sizeof(candidate)) == 0) {
            (void)snprintf(detail, sizeof(detail),
                           "state=asset-root-case-candidate candidate=%s",
                           candidate);
            dfu_diag_emit("streaming-assets-path", detail);
        }
        return NXLOADER_EINVAL;
    }

    pthread_mutex_lock(&streaming_assets_lock);
    if (streaming_assets_string_cache.handle && streaming_assets_gchandle_free)
        streaming_assets_gchandle_free(streaming_assets_string_cache.handle);
    streaming_assets_string_cache.handle = 0;
    streaming_assets_string_cache.target = NULL;
    streaming_assets_string_new =
        (dfu_il2cpp_string_new_fn)(uintptr_t)string_new_address;
    streaming_assets_gchandle_new =
        rooted ? (dfu_il2cpp_gchandle_new_fn)(uintptr_t)gchandle_new_address
               : NULL;
    streaming_assets_gchandle_get_target =
        rooted
            ? (dfu_il2cpp_gchandle_get_target_fn)(uintptr_t)gchandle_get_address
            : NULL;
    streaming_assets_gchandle_free =
        rooted ? (dfu_il2cpp_gchandle_free_fn)(uintptr_t)gchandle_free_address
               : NULL;
    (void)snprintf(streaming_assets_path, sizeof(streaming_assets_path),
                   "%s", path);
    (void)snprintf(streaming_assets_root_tag, sizeof(streaming_assets_root_tag),
                   "%s", root_tag);
    streaming_assets_reported = 0;
    streaming_assets_degraded_reported = 0;
    pthread_mutex_unlock(&streaming_assets_lock);

    result = nxloader_module_install_hook(
        module, (uintptr_t)target,
        (uintptr_t)dfu_streaming_assets_path_getter, 4u);
    if (result != NXLOADER_OK) {
        pthread_mutex_lock(&streaming_assets_lock);
        streaming_assets_string_new = NULL;
        streaming_assets_gchandle_new = NULL;
        streaming_assets_gchandle_get_target = NULL;
        streaming_assets_gchandle_free = NULL;
        streaming_assets_string_cache.handle = 0;
        streaming_assets_string_cache.target = NULL;
        streaming_assets_path[0] = '\0';
        pthread_mutex_unlock(&streaming_assets_lock);
        return result;
    }
    {
        char detail[PATH_MAX + 224];
        (void)snprintf(detail, sizeof(detail),
                       "state=armed family=%s build-id=%s vma=0x%llx path=%s "
                       "root-tag=%s rooted=%s",
                       family->name, family->libil2cpp_build_id,
                       (unsigned long long)family->streaming_assets_target_vma,
                       path, root_tag, rooted ? "gchandle" : "fresh");
        dfu_diag_emit("streaming-assets-path", detail);
    }
    return NXLOADER_OK;
#endif
}
