/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_DIAGNOSTICS_H
#define DFU_DIAGNOSTICS_H

#include <stddef.h>
#include <stdint.h>

/* These names are deliberately semantic and stable: they are consumed by the
 * bounded device supervisor and remain useful when a child dies mid-call. */
typedef enum dfu_diag_stage {
    DFU_DIAG_STAGE_BOOTSTRAP = 0,
    DFU_DIAG_STAGE_MAP,
    DFU_DIAG_STAGE_RELOCATE,
    DFU_DIAG_STAGE_RESOLVE,
    DFU_DIAG_STAGE_FINALIZE,
    DFU_DIAG_STAGE_MAIN_INIT_ARRAY,
    DFU_DIAG_STAGE_MAIN_JNI_ONLOAD,
    DFU_DIAG_STAGE_NATIVE_LOADER,
    DFU_DIAG_STAGE_UNITY_INIT_ARRAY,
    DFU_DIAG_STAGE_UNITY_JNI_ONLOAD,
    DFU_DIAG_STAGE_IL2CPP_INIT_ARRAY,
    DFU_DIAG_STAGE_IL2CPP_JNI_ONLOAD,
    DFU_DIAG_STAGE_INITJNI,
    DFU_DIAG_STAGE_SURFACE_CREATE,
    DFU_DIAG_STAGE_SURFACE_CHANGE,
    DFU_DIAG_STAGE_FOCUS,
    DFU_DIAG_STAGE_RESUME,
    DFU_DIAG_STAGE_RENDER,
    DFU_DIAG_STAGE_PRESENT,
    DFU_DIAG_STAGE_SHUTDOWN,
    DFU_DIAG_STAGE_COUNT
} dfu_diag_stage;

/* Opens the dedicated receipt, installs the crash handlers, publishes the
 * host executable ranges, and emits the bootstrap receipt.  A NULL path keeps
 * diagnostics disabled; this is the normal host-test default. */
int dfu_diag_start(const char *receipt_path);

/* Unity may install its own signal handlers during initialization.  A
 * bounded render checkpoint can re-arm the loader diagnostics immediately
 * before the guest call without changing the guest lifecycle. */
int dfu_diag_reinstall_crash_handlers(void);

/* Installs the bounded crash reporter on its own descriptor without enabling
 * the diagnostic receipt.  Only the fault report uses this descriptor, so the
 * production launch pays a handful of lines on a crash and nothing per event.
 * Returns 0 when the handlers are installed. */
int dfu_crash_report_enable(int fd);
int dfu_crash_report_active(void);

/* These operations are no-ops when no receipt was requested. */
void dfu_diag_stage_enter(dfu_diag_stage stage);
void dfu_diag_stage_pass(dfu_diag_stage stage);
void dfu_diag_set_last_operation(const char *operation);
void dfu_diag_emit(const char *key, const char *value);

/* Publish a range before guest execution.  The range table is fixed-capacity
 * and never reallocates, locks, or calls the dynamic linker from a handler. */
void dfu_diag_register_module_range(const char *module, uintptr_t start,
                                    uintptr_t end, uintptr_t load_bias);

/* Normal-context query used by host tests and offline diagnostics. */
int dfu_diag_classify_pc(uintptr_t pc, char *module, size_t module_size,
                         uintptr_t *module_offset);

const char *dfu_diag_stage_name(dfu_diag_stage stage);
int dfu_diag_is_active(void);

#endif /* DFU_DIAGNOSTICS_H */
