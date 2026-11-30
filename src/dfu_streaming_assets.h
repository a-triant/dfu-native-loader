/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_STREAMING_ASSETS_H
#define DFU_STREAMING_ASSETS_H

#include <stddef.h>

#include "dfu_build_family.h"
#include "nxloader.h"

#define DFU_STREAMING_ASSETS_ENTRY_GUARD_SIZE 16u

/* Build the host-visible root returned by the exact Unity
 * Application.streamingAssetsPath producer.  The optional override is the
 * same explicit test/install root used by the native asset bridge. */
int dfu_streaming_assets_build_path(const char *override_root,
                                    const char *files_dir,
                                    char *destination,
                                    size_t destination_size);

/* Compare the exact family-selected owner entry guard.  This is the same
 * fail-closed contract used by the AArch64 arm path and is also exercised by
 * the focused host contract test. */
int dfu_streaming_assets_entry_guard_matches(
    const dfu_build_family_contract *family,
    const unsigned char *candidate,
    size_t candidate_size);

/* Arm the exact owner-build getter replacement after relocation/resolution
 * and before executable mappings are finalized.  A different libil2cpp build
 * is left untouched; a matching build with a failed guard fails closed. */
nxloader_result dfu_streaming_assets_arm(const char *module_path,
                                         nxloader_module *module,
                                         const char *files_dir,
                                         const dfu_build_family_contract *family);

#endif /* DFU_STREAMING_ASSETS_H */
