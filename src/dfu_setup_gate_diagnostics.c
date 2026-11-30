/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "dfu_setup_gate_diagnostics.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define DFU_SETUP_GATE_READINESS_LOG_LIMIT 8u
#define DFU_SETUP_GATE_STATE_LOG_LIMIT 64u
#define DFU_SETUP_GATE_DRAW_STATE_LOG_LIMIT 32u
#define DFU_SETUP_GATE_DRAW_ADMISSION_LOG_LIMIT 3u
#define DFU_SETUP_GATE_HIT_LOG_LIMIT 8u

typedef struct readiness_state {
    int configured;
    int wait_for_native_render;
    int api_ready;
} readiness_state;

typedef struct draw_state {
    int gate_active;
    int modal_open;
    int suppress_next_swap;
    int profile_available;
    int outcome;
} draw_state;

static dfu_setup_gate_diag_sink diag_sink;
static void *diag_sink_context;
static int diag_enabled;
static readiness_state last_readiness;
static int readiness_seen;
static dfu_setup_gate_snapshot last_gate;
static int gate_seen;
static draw_state last_draw;
static int draw_seen;
static unsigned draw_admissions;
static unsigned hit_attempts;
static dfu_setup_gate_diag_counters diag_counters;

#if defined(DFU_SETUP_GATE_DIAGNOSTICS)
static void diag_write(const char *format, ...)
{
    char line[768];
    va_list arguments;
    int length;

    if (!format)
        return;
    if (!diag_enabled)
        return;
    va_start(arguments, format);
    length = vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    if (length < 0)
        return;
    line[sizeof(line) - 1u] = '\0';
    if (diag_sink) {
        diag_sink(diag_sink_context, line);
    } else {
        (void)fprintf(stderr, "DFU_SETUP_GATE_DIAG %s\n", line);
        (void)fflush(stderr);
    }
}

static const char *resolve_name(int state)
{
    switch (state) {
    case DFU_SETUP_GATE_RESOLVE_DOMAIN_UNAVAILABLE: return "domain-unavailable";
    case DFU_SETUP_GATE_RESOLVE_ASSEMBLY_UNAVAILABLE: return "assembly-unavailable";
    case DFU_SETUP_GATE_RESOLVE_IMAGE_UNAVAILABLE: return "image-unavailable";
    case DFU_SETUP_GATE_RESOLVE_DFU_CLASS_UNAVAILABLE: return "dfu-class-unavailable";
    case DFU_SETUP_GATE_RESOLVE_DFU_FIELDS_UNAVAILABLE: return "dfu-fields-unavailable";
    case DFU_SETUP_GATE_RESOLVE_WIZARD_CLASS_UNAVAILABLE: return "wizard-class-unavailable";
    case DFU_SETUP_GATE_RESOLVE_UI_MANAGER_CLASS_UNAVAILABLE: return "ui-manager-class-unavailable";
    case DFU_SETUP_GATE_RESOLVE_TOP_WINDOW_METHOD_UNAVAILABLE: return "top-window-method-unavailable";
    case DFU_SETUP_GATE_RESOLVE_STAGE_FIELD_UNAVAILABLE: return "stage-field-unavailable";
    case DFU_SETUP_GATE_RESOLVE_OPTIMIZATION_CLASS_UNAVAILABLE: return "optimization-class-unavailable";
    case DFU_SETUP_GATE_RESOLVE_OPTIMIZATION_GETTER_UNAVAILABLE: return "optimization-getter-unavailable";
    case DFU_SETUP_GATE_RESOLVE_READY: return "ready";
    default: return "not-run";
    }
}

static const char *manager_result_name(int result)
{
    switch (result) {
    case DFU_SETUP_GATE_MANAGER_NOT_REQUIRED: return "not-required";
    case DFU_SETUP_GATE_MANAGER_NOT_INVOKED: return "not-invoked";
    case DFU_SETUP_GATE_MANAGER_METHOD_UNAVAILABLE: return "method-unavailable";
    case DFU_SETUP_GATE_MANAGER_INVOKE_EXCEPTION: return "invoke-exception";
    case DFU_SETUP_GATE_MANAGER_NULL_RESULT: return "null-result";
    case DFU_SETUP_GATE_MANAGER_NULL_UNBOX: return "null-unbox";
    case DFU_SETUP_GATE_MANAGER_FALSE: return "false";
    case DFU_SETUP_GATE_MANAGER_TRUE: return "true";
    default: return "unknown";
    }
}

static const char *reason_name(int reason)
{
    switch (reason) {
    case DFU_SETUP_GATE_REASON_UNCONFIGURED: return "unconfigured";
    case DFU_SETUP_GATE_REASON_RENDER_NOT_READY: return "render-not-ready";
    case DFU_SETUP_GATE_REASON_RESOLUTION_UNAVAILABLE: return "resolution-unavailable";
    case DFU_SETUP_GATE_REASON_MANAGER_UNAVAILABLE: return "manager-unavailable";
    case DFU_SETUP_GATE_REASON_MANAGER_OWNS_INTERFACE: return "manager-owns-interface";
    case DFU_SETUP_GATE_REASON_DFU_INSTANCE_UNAVAILABLE: return "dfu-instance-unavailable";
    case DFU_SETUP_GATE_REASON_UI_MANAGER_UNAVAILABLE: return "ui-manager-unavailable";
    case DFU_SETUP_GATE_REASON_TOP_WINDOW_EXCEPTION: return "top-window-exception";
    case DFU_SETUP_GATE_REASON_TOP_WINDOW_UNAVAILABLE: return "top-window-unavailable";
    case DFU_SETUP_GATE_REASON_TOP_CLASS_UNAVAILABLE: return "top-class-unavailable";
    case DFU_SETUP_GATE_REASON_TOP_CLASS_MISMATCH: return "top-class-mismatch";
    case DFU_SETUP_GATE_REASON_STAGE_MATCH: return "wizard-options-stage";
    case DFU_SETUP_GATE_REASON_STAGE_MISMATCH: return "wizard-other-stage";
    default: return "none";
    }
}

static const char *draw_outcome_name(int outcome)
{
    switch (outcome) {
    case DFU_SETUP_GATE_DRAW_NONMODAL_NOT_REQUESTED: return "nonmodal-not-requested";
    case DFU_SETUP_GATE_DRAW_BACKEND_UNAVAILABLE: return "backend-unavailable";
    case DFU_SETUP_GATE_DRAW_LAYOUT_UNAVAILABLE: return "layout-unavailable";
    case DFU_SETUP_GATE_DRAW_RENDERER_UNAVAILABLE: return "renderer-unavailable";
    case DFU_SETUP_GATE_DRAW_MODAL_ADMITTED: return "controller-modal-admitted";
    case DFU_SETUP_GATE_DRAW_LABEL_ADMITTED: return "controls-label-admitted";
    case DFU_SETUP_GATE_DRAW_TARGET_RECT_MISSING: return "controls-target-missing";
    default: return "predicate-rejected";
    }
}
#endif

static int gate_equal(const dfu_setup_gate_snapshot *left,
                      const dfu_setup_gate_snapshot *right)
{
    return left->configured == right->configured &&
        left->api_ready == right->api_ready &&
        left->resolved == right->resolved &&
        left->resolve_state == right->resolve_state &&
        left->manager_required == right->manager_required &&
        left->manager_method_resolved == right->manager_method_resolved &&
        left->manager_result == right->manager_result &&
        left->reason == right->reason &&
        left->gate_result == right->gate_result &&
        left->top_class_matches_wizard == right->top_class_matches_wizard &&
        left->current_stage == right->current_stage &&
        left->optimization_getter == right->optimization_getter &&
        left->dfu_instance == right->dfu_instance &&
        left->ui_manager == right->ui_manager &&
        left->top_window == right->top_window &&
        left->top_class == right->top_class &&
        left->wizard_class == right->wizard_class &&
        left->managed_exception == right->managed_exception &&
        strcmp(left->top_class_namespace, right->top_class_namespace) == 0 &&
        strcmp(left->top_class_name, right->top_class_name) == 0;
}

void dfu_setup_gate_diag_set_sink(dfu_setup_gate_diag_sink sink,
                                  void *context)
{
    diag_sink = sink;
    diag_sink_context = context;
}

void dfu_setup_gate_diag_set_enabled(int enabled)
{
    diag_enabled = enabled != 0;
}

void dfu_setup_gate_diag_reset(void)
{
    memset(&last_readiness, 0, sizeof(last_readiness));
    memset(&last_gate, 0, sizeof(last_gate));
    memset(&last_draw, 0, sizeof(last_draw));
    memset(&diag_counters, 0, sizeof(diag_counters));
    readiness_seen = 0;
    gate_seen = 0;
    draw_seen = 0;
    draw_admissions = 0;
    hit_attempts = 0;
}

void dfu_setup_gate_diag_get_counters(dfu_setup_gate_diag_counters *counters)
{
    if (counters)
        *counters = diag_counters;
}

void dfu_setup_gate_diag_readiness(int configured, int wait_for_native_render,
                                   int api_ready, const char *source)
{
    readiness_state current;

    current.configured = configured != 0;
    current.wait_for_native_render = wait_for_native_render != 0;
    current.api_ready = api_ready != 0;
    if (readiness_seen && current.configured == last_readiness.configured &&
        current.wait_for_native_render == last_readiness.wait_for_native_render &&
        current.api_ready == last_readiness.api_ready)
        return;
    last_readiness = current;
    readiness_seen = 1;
#if defined(DFU_SETUP_GATE_DIAGNOSTICS)
    if (diag_counters.readiness_lines >= DFU_SETUP_GATE_READINESS_LOG_LIMIT)
        return;
    ++diag_counters.readiness_lines;
    diag_write("readiness configured=%d wait_native_render=%d api_ready=%d source=%s",
               current.configured, current.wait_for_native_render,
               current.api_ready, source ? source : "unknown");
#else
    (void)source;
#endif
}

void dfu_setup_gate_diag_gate(const dfu_setup_gate_snapshot *snapshot)
{
    if (!snapshot || (gate_seen && gate_equal(&last_gate, snapshot)))
        return;
    last_gate = *snapshot;
    gate_seen = 1;
#if defined(DFU_SETUP_GATE_DIAGNOSTICS)
    if (diag_counters.gate_lines >= DFU_SETUP_GATE_STATE_LOG_LIMIT)
        return;
    ++diag_counters.gate_lines;
    diag_write("gate configured=%d api_ready=%d resolved=%d resolve=%s "
               "manager_required=%d getter_resolved=%d getter=%s "
               "getter_ptr=%p dfu=%p ui_manager=%p top_window=%p "
               "top_class=%p top_name=%s.%s wizard_class=%p wizard_match=%d "
               "stage=%d active=%d reason=%s exception=%p",
               snapshot->configured, snapshot->api_ready, snapshot->resolved,
               resolve_name(snapshot->resolve_state), snapshot->manager_required,
               snapshot->manager_method_resolved,
               manager_result_name(snapshot->manager_result),
               (void *)snapshot->optimization_getter,
               (void *)snapshot->dfu_instance, (void *)snapshot->ui_manager,
               (void *)snapshot->top_window, (void *)snapshot->top_class,
               snapshot->top_class_namespace, snapshot->top_class_name,
               (void *)snapshot->wizard_class,
               snapshot->top_class_matches_wizard, snapshot->current_stage,
               snapshot->gate_result, reason_name(snapshot->reason),
               (void *)snapshot->managed_exception);
#endif
}

void dfu_setup_gate_diag_draw(int gate_active, int modal_open,
                              int suppress_next_swap, int profile_available,
                              int outcome)
{
    draw_state current;
    int changed;

    current.gate_active = gate_active != 0;
    current.modal_open = modal_open != 0;
    current.suppress_next_swap = suppress_next_swap != 0;
    current.profile_available = profile_available != 0;
    current.outcome = outcome;
    changed = !draw_seen || current.gate_active != last_draw.gate_active ||
        current.modal_open != last_draw.modal_open ||
        current.suppress_next_swap != last_draw.suppress_next_swap ||
        current.profile_available != last_draw.profile_available ||
        current.outcome != last_draw.outcome;
    last_draw = current;
    draw_seen = 1;
#if defined(DFU_SETUP_GATE_DIAGNOSTICS)
    if (changed && diag_counters.draw_state_lines <
                       DFU_SETUP_GATE_DRAW_STATE_LOG_LIMIT) {
        ++diag_counters.draw_state_lines;
        diag_write("draw gate=%d modal=%d suppress=%d profile=%d outcome=%s",
                   current.gate_active, current.modal_open,
                   current.suppress_next_swap, current.profile_available,
                   draw_outcome_name(current.outcome));
    }
    if (outcome == DFU_SETUP_GATE_DRAW_LABEL_ADMITTED &&
        draw_admissions < DFU_SETUP_GATE_DRAW_ADMISSION_LOG_LIMIT) {
        ++draw_admissions;
        ++diag_counters.draw_admission_lines;
        diag_write("draw-admission sample=%u final_nonmodal_label=1 hit_region_gate=%d",
                   draw_admissions, current.gate_active);
    }
#else
    (void)changed;
#endif
}

void dfu_setup_gate_diag_hit(int modal_route, int gate_active,
                             int profile_available, int pointer_available,
                             int target, int controls_target,
                             int settings_open_result, const char *reason)
{
#if defined(DFU_SETUP_GATE_DIAGNOSTICS)
    if (hit_attempts >= DFU_SETUP_GATE_HIT_LOG_LIMIT)
        return;
    ++hit_attempts;
    ++diag_counters.hit_lines;
    diag_write("hit-test sample=%u route=%s gate=%d profile=%d pointer=%d "
               "target=%d controls_target=%d settings_open=%d reason=%s",
               hit_attempts, modal_route ? "controller-modal" : "nonmodal-controls",
               gate_active != 0, profile_available != 0,
               pointer_available != 0, target, controls_target != 0,
               settings_open_result, reason ? reason : "unknown");
#else
    (void)modal_route;
    (void)gate_active;
    (void)profile_available;
    (void)pointer_available;
    (void)target;
    (void)controls_target;
    (void)settings_open_result;
    (void)reason;
#endif
}
