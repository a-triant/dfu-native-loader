/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_MANAGED_STARTUP_PROBE_H
#define DFU_MANAGED_STARTUP_PROBE_H

#include <stdint.h>

#include "nxloader.h"

/* The probe is opt-in and is intended only for the next controlled diagnostic
 * build.  It does not alter managed control flow when it is not requested. */
int dfu_managed_startup_probe_requested(void);

/* Arm the exact owner-build entry probes after relocation/resolution and
 * before executable mappings are finalized. */
nxloader_result dfu_managed_startup_probe_arm(const char *module_path,
                                              nxloader_module *module);

/* Called by the transparent AArch64 entry shims.  The first two arguments are
 * the guest registers x0/x1 captured before the shim calls into C; kind is the
 * probe-specific event number. */
void dfu_managed_startup_probe_record(uintptr_t original_x0,
                                      uintptr_t original_x1,
                                      uintptr_t kind);

void dfu_managed_startup_probe_record_with_arg2(uintptr_t original_x0,
                                                uintptr_t original_x1,
                                                uintptr_t original_x2,
                                                uintptr_t kind);

/* CreateCharRaceSelect.ClickHandler receives Vector2 as an AArch64 HFA in
 * s0/s1.  This entry preserves those lanes across the diagnostic callback and
 * exposes their exact bit patterns for the bounded race hit-test receipt. */
void dfu_managed_startup_probe_record_race_click(uintptr_t original_x0,
                                                 uintptr_t original_x1,
                                                 uintptr_t original_x2,
                                                 uint32_t position_x_bits,
                                                 uint32_t position_y_bits,
                                                 uintptr_t kind);

void dfu_managed_startup_probe_record_return(uintptr_t result,
                                             uintptr_t secondary_result,
                                             uintptr_t kind,
                                             uintptr_t receiver);

void dfu_managed_startup_probe_record_branch(uintptr_t condition,
                                             uintptr_t kind);

void dfu_managed_startup_probe_record_resolution(uintptr_t width,
                                                 uintptr_t height,
                                                 uintptr_t fullscreen_mode,
                                                 uintptr_t refresh_rate);

#endif /* DFU_MANAGED_STARTUP_PROBE_H */
