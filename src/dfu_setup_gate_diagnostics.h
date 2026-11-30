/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_SETUP_GATE_DIAGNOSTICS_H
#define DFU_SETUP_GATE_DIAGNOSTICS_H

#include <stdint.h>

typedef enum dfu_setup_gate_resolve_state {
    DFU_SETUP_GATE_RESOLVE_NOT_RUN = 0,
    DFU_SETUP_GATE_RESOLVE_DOMAIN_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_ASSEMBLY_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_IMAGE_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_DFU_CLASS_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_DFU_FIELDS_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_WIZARD_CLASS_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_UI_MANAGER_CLASS_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_TOP_WINDOW_METHOD_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_STAGE_FIELD_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_OPTIMIZATION_CLASS_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_OPTIMIZATION_GETTER_UNAVAILABLE,
    DFU_SETUP_GATE_RESOLVE_READY
} dfu_setup_gate_resolve_state;

typedef enum dfu_setup_gate_manager_result {
    DFU_SETUP_GATE_MANAGER_NOT_REQUIRED = 0,
    DFU_SETUP_GATE_MANAGER_NOT_INVOKED,
    DFU_SETUP_GATE_MANAGER_METHOD_UNAVAILABLE,
    DFU_SETUP_GATE_MANAGER_INVOKE_EXCEPTION,
    DFU_SETUP_GATE_MANAGER_NULL_RESULT,
    DFU_SETUP_GATE_MANAGER_NULL_UNBOX,
    DFU_SETUP_GATE_MANAGER_FALSE,
    DFU_SETUP_GATE_MANAGER_TRUE
} dfu_setup_gate_manager_result;

typedef enum dfu_setup_gate_reason {
    DFU_SETUP_GATE_REASON_NONE = 0,
    DFU_SETUP_GATE_REASON_UNCONFIGURED,
    DFU_SETUP_GATE_REASON_RENDER_NOT_READY,
    DFU_SETUP_GATE_REASON_RESOLUTION_UNAVAILABLE,
    DFU_SETUP_GATE_REASON_MANAGER_UNAVAILABLE,
    DFU_SETUP_GATE_REASON_MANAGER_OWNS_INTERFACE,
    DFU_SETUP_GATE_REASON_DFU_INSTANCE_UNAVAILABLE,
    DFU_SETUP_GATE_REASON_UI_MANAGER_UNAVAILABLE,
    DFU_SETUP_GATE_REASON_TOP_WINDOW_EXCEPTION,
    DFU_SETUP_GATE_REASON_TOP_WINDOW_UNAVAILABLE,
    DFU_SETUP_GATE_REASON_TOP_CLASS_UNAVAILABLE,
    DFU_SETUP_GATE_REASON_TOP_CLASS_MISMATCH,
    DFU_SETUP_GATE_REASON_STAGE_MATCH,
    DFU_SETUP_GATE_REASON_STAGE_MISMATCH
} dfu_setup_gate_reason;

typedef struct dfu_setup_gate_snapshot {
    int configured;
    int api_ready;
    int resolved;
    int resolve_state;
    int manager_required;
    int manager_method_resolved;
    int manager_result;
    int reason;
    int gate_result;
    int top_class_matches_wizard;
    int32_t current_stage;
    uintptr_t optimization_getter;
    uintptr_t dfu_instance;
    uintptr_t ui_manager;
    uintptr_t top_window;
    uintptr_t top_class;
    uintptr_t wizard_class;
    uintptr_t managed_exception;
    char top_class_namespace[64];
    char top_class_name[96];
} dfu_setup_gate_snapshot;

typedef enum dfu_setup_gate_draw_outcome {
    DFU_SETUP_GATE_DRAW_PREDICATE_REJECTED = 0,
    DFU_SETUP_GATE_DRAW_NONMODAL_NOT_REQUESTED,
    DFU_SETUP_GATE_DRAW_BACKEND_UNAVAILABLE,
    DFU_SETUP_GATE_DRAW_LAYOUT_UNAVAILABLE,
    DFU_SETUP_GATE_DRAW_RENDERER_UNAVAILABLE,
    DFU_SETUP_GATE_DRAW_MODAL_ADMITTED,
    DFU_SETUP_GATE_DRAW_LABEL_ADMITTED,
    DFU_SETUP_GATE_DRAW_TARGET_RECT_MISSING
} dfu_setup_gate_draw_outcome;

typedef void (*dfu_setup_gate_diag_sink)(void *context, const char *line);

typedef struct dfu_setup_gate_diag_counters {
    unsigned readiness_lines;
    unsigned gate_lines;
    unsigned draw_state_lines;
    unsigned draw_admission_lines;
    unsigned hit_lines;
} dfu_setup_gate_diag_counters;

/* These functions emit bounded, metadata-only diagnostics in the dedicated
 * build. In ordinary builds they are no-ops and never affect gate
 * decisions. The sink/reset/count accessors support focused host tests. */
void dfu_setup_gate_diag_set_sink(dfu_setup_gate_diag_sink sink,
                                  void *context);
void dfu_setup_gate_diag_set_enabled(int enabled);
void dfu_setup_gate_diag_reset(void);
void dfu_setup_gate_diag_get_counters(dfu_setup_gate_diag_counters *counters);
void dfu_setup_gate_diag_readiness(int configured, int wait_for_native_render,
                                   int api_ready, const char *source);
void dfu_setup_gate_diag_gate(const dfu_setup_gate_snapshot *snapshot);
void dfu_setup_gate_diag_draw(int gate_active, int modal_open,
                              int suppress_next_swap, int profile_available,
                              int outcome);
void dfu_setup_gate_diag_hit(int modal_route, int gate_active,
                             int profile_available, int pointer_available,
                             int target, int controls_target,
                             int settings_open_result, const char *reason);

#endif /* DFU_SETUP_GATE_DIAGNOSTICS_H */
