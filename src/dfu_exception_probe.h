/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_EXCEPTION_PROBE_H
#define DFU_EXCEPTION_PROBE_H

#include <stdint.h>

#include "nxloader.h"

/* The probe is deliberately disabled unless the exact transaction explicitly
 * requests DFU_EXCEPTION_PROBE=1.  It is a diagnostic aid, not a normal
 * runtime compatibility hook. */
int dfu_exception_probe_requested(void);

/* Arm the exact Unity/IL2CPP build probe after relocation and resolution but
 * before executable mappings are finalized.  A non-requested probe is a
 * no-op; a requested probe fails closed when the audited image is absent. */
nxloader_result dfu_exception_probe_arm(const char *module_path,
                                        nxloader_module *module);

/* Publish the current bounded render frame for subsequent exception records.
 * Startup exceptions remain frame zero. */
void dfu_exception_probe_set_frame(uint64_t frame);

/* Record the exact signed length held by x20 at the audited IL2CPP
 * array-overflow branch, plus bounded native caller context. */
void dfu_exception_probe_record_array_overflow(uintptr_t message,
                                               int64_t length,
                                               uintptr_t caller_lr,
                                               uintptr_t original_sp,
                                               uintptr_t original_fp);

/* Record the final uncaught exception object at the exact-build IL2CPP
 * unhandled-exception body.  The AArch64 shim passes the original caller
 * context and then replays the overwritten body prologue. */
void dfu_exception_probe_record_unhandled(uintptr_t exception_object,
                                          uintptr_t caller_lr,
                                          uintptr_t original_sp,
                                          uintptr_t original_fp);

#endif /* DFU_EXCEPTION_PROBE_H */
