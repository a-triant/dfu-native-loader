/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_INPUT_OBSERVATION_PROBE_H
#define DFU_INPUT_OBSERVATION_PROBE_H

#include <stdint.h>

#include "nxloader.h"

/* Opt-in diagnostic only.  The probe observes the owner-build legacy-input
 * path and never writes managed state or changes control flow. */
int dfu_input_observation_probe_requested(void);

/* Runtime-owned timing marker for correlating owner AxisRaw calls with the
 * render-thread input pump. Diagnostic state only; it never affects guest
 * control flow or returned values. */
void dfu_input_observation_probe_set_runtime_phase(uint64_t frame,
                                                    const char *phase,
                                                    uint64_t pump);

/* Return the most recently observed owner InputManager cursor state.  This is
 * diagnostic-only and returns 0 until the exact owner-build observer has
 * captured a valid state.  visual_* is the top-left draw rectangle; unity_*
 * is the controller cursor position in Unity's bottom-left coordinates. */
int dfu_input_observation_probe_get_last_cursor(
    float *unity_x, float *unity_y, float *visual_x, float *visual_y,
    int *using_controller, int *draw_branch);

nxloader_result dfu_input_observation_probe_arm(const char *module_path,
                                                nxloader_module *module);

/* Start the bounded observer receipt at the explicit gameplay
 * barrier. This only resets diagnostic counters/filter state; it never
 * changes guest input state or control flow. */
void dfu_input_observation_probe_begin_phase26_window(void);

void dfu_input_observation_probe_record_instance_entry(uintptr_t instance,
                                                        uintptr_t secondary,
                                                        uintptr_t kind);

void dfu_input_observation_probe_record_instance_return(uintptr_t instance,
                                                         uintptr_t result,
                                                         uintptr_t kind);

void dfu_input_observation_probe_record_axis_entry(uintptr_t axis_string);

void dfu_input_observation_probe_record_axis_return(uintptr_t axis_string,
                                                    float value);

/* The owner gameplay camera uses GetAxis while the DFU cursor/input path uses
 * GetAxisRaw.  Both wrappers are observed read-only so the physical receipt
 * can distinguish those legacy consumers. */
void dfu_input_observation_probe_record_axis_entry_smooth(
    uintptr_t axis_string);
void dfu_input_observation_probe_record_axis_return_smooth(
    uintptr_t axis_string, float value);

void dfu_input_observation_probe_record_draw(uintptr_t instance,
                                             uintptr_t secondary,
                                             uintptr_t kind);

void dfu_input_observation_probe_record_draw_call(uintptr_t texture,
                                                  float rect_x,
                                                  float rect_y,
                                                  float rect_w,
                                                  float rect_h,
                                                  uintptr_t caller);

void dfu_input_observation_probe_record_cursor_repaint_event(
    unsigned event_type);
void dfu_input_observation_probe_record_cursor_native_draw_entry(void);
void dfu_input_observation_probe_record_cursor_wrapper_return(void);

#endif /* DFU_INPUT_OBSERVATION_PROBE_H */
