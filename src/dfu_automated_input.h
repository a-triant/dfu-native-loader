/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_AUTOMATED_INPUT_H
#define DFU_AUTOMATED_INPUT_H

#include <stdint.h>
#include <stddef.h>

#define DFU_AUTOMATED_INPUT_AXIS_COUNT 6u
#define DFU_AUTOMATED_INPUT_PHASE_COUNT 11u

typedef struct dfu_automated_input_vector {
    int16_t axes[DFU_AUTOMATED_INPUT_AXIS_COUNT];
} dfu_automated_input_vector;

/* Pure schedule accessors used by both the diagnostic source and host tests. */
uint64_t dfu_automated_input_phase_duration_ms(unsigned phase);
const char *dfu_automated_input_phase_name(unsigned phase);
void dfu_automated_input_phase_vector(unsigned phase,
                                      dfu_automated_input_vector *vector);
/* Compute a target-directed authentic stick vector from the original DFU
 * cursor coordinate and a logical target rectangle.  A negative rectangle
 * axis disables that axis; the result is neutral while inside the rectangle
 * and uses coarse/mid/fine magnitudes while approaching it. */
int dfu_automated_input_target_vector(float x, float y, float min_x,
                                      float max_x, float min_y, float max_y,
                                      int16_t *axis_x, int16_t *axis_y);
int dfu_automated_input_schedule(uint64_t elapsed_ms, unsigned *phase,
                                 int *complete,
                                 dfu_automated_input_vector *vector);

/* The runtime-facing source is opt-in and inert unless
 * DFU_AUTOMATED_INPUT_TEST=1 is present.  `prepare` creates the virtual
 * device before SDL enumerates devices; `start` is called only after the
 * first authentic host present; `poll` advances the phase clock and returns
 * a scripted vector only for the explicit scripted fallback. */
int dfu_automated_input_requested(void);
const char *dfu_automated_input_source_name(void);
int dfu_automated_input_prepare(void);
int dfu_automated_input_source_ready(void);
const char *dfu_automated_input_linux_event_path(void);
int dfu_automated_input_linux_node_present(void);
int dfu_automated_input_bitmap_has(const uint8_t *bitmap, size_t byte_count,
                                   unsigned code);
int dfu_automated_input_capabilities_minimum_ok(
    const uint8_t *ev_bits, size_t ev_bytes, const uint8_t *key_bits,
    size_t key_bytes, const uint8_t *abs_bits, size_t abs_bytes);
int dfu_automated_input_start(uint64_t now_ns);
int dfu_automated_input_poll(uint64_t now_ns,
                             dfu_automated_input_vector *vector,
                             unsigned *phase,
                             int *complete);

/* Full-manual CAPTURE is an observation-only request.  This poll consumes a
 * host-created CAPTURE marker and asks the existing graphics proof path for
 * one lossless readback; it never opens, creates, or writes a uinput device. */
void dfu_automated_input_manual_capture_poll(void);

/* The earlier revision owns input explicitly: automation stops at the authentic
 * CreateCharRaceSelect.Setup return, then the graphics bridge closes the
 * synthetic device and reopens the physical controller. */
int dfu_automated_input_manual_mode_active(void);
int dfu_automated_input_manual_handoff_pending(void);
int dfu_automated_input_finish_manual_handoff(void);

/* Diagnostic-only readiness and correlation hooks.  They are inert unless
 * DFU_AUTOMATED_INPUT_TEST=1 is enabled.  The hooks deliberately observe the
 * selected SDL device, injected MotionEvent, and owner GetAxisRaw returns;
 * they never write Unity or DFU input state. */
void dfu_automated_input_notify_probe_armed(void);
void dfu_automated_input_note_managed_probe_event(const char *name,
                                                  int is_return);
void dfu_automated_input_note_managed_probe_return(const char *name,
                                                   uintptr_t result);
void dfu_automated_input_notify_sdl_open(int index, int instance,
                                         const char *name, const char *path);
void dfu_automated_input_note_sdl_sample(uint64_t timestamp_ns,
                                         uint64_t poll_sequence,
                                         int raw_lx, int raw_ly,
                                         float lx, float ly,
                                         int index, int instance);
void dfu_automated_input_note_motion(uint64_t timestamp_ns,
                                     uint64_t event_sequence,
                                     int64_t event_time_ms,
                                     int64_t down_time_ms,
                                     int source, int device,
                                     float lx, float ly, int consumed);
void dfu_automated_input_note_axis_sample(int axis_index, float value,
                                          uint32_t occurrence,
                                          uint64_t frame, uint64_t pump,
                                          uint64_t timestamp_ns);
void dfu_automated_input_note_cursor_state(float x, float y, int valid,
                                           int draw_branch);
void dfu_automated_input_note_cursor_state_rect(float x, float y,
                                                float rect_y, float rect_h,
                                                int valid, int draw_branch);
/* The earlier revision keeps a bounded, privacy-safe event history for the supervised
 * race-confirmation transaction. Callers supply only whitelisted labels and
 * scalar fields; the implementation writes a fixed-size ring and, when the
 * transaction requests it, a host-exportable receipt. */
void dfu_automated_input_trace_event(const char *layer, const char *event,
                                     const char *fields);
/* Query the same transaction-owned consumer before constructing optional
 * scalar diagnostic fields. Does not arm a capture or change input state. */
int dfu_automated_input_trace_active(void);

/* The earlier revision keeps only bounded physical-button and owner-callback records in
 * the existing receipt. `fields` contains scalar identity and
 * filter details assembled at the SDL boundary. */
void dfu_automated_input_phase13_note_sdl_button(const char *api,
                                                 const char *fields);
void dfu_automated_input_phase13_note_android_failure(
    int keycode, int down, int source, int device, int native_result,
    const char *stage);

/* The earlier revision keeps a separate, fixed scalar receipt for autonomous
 * qualification of the same-instance legacy-button suppression. It is
 * enabled only by DFU_PHASE11_INPUT_COUNTERS=1 and never records paths,
 * device names, pointers, payload data, or frame contents. */
typedef struct dfu_phase11_input_counters {
    int selected_instance;
    uint32_t gamecontroller_a_down;
    uint32_t gamecontroller_a_up;
    uint32_t raw_legacy_ordinal1_down;
    uint32_t raw_legacy_ordinal1_up;
    uint32_t raw_legacy_ordinal1_ignored_down;
    uint32_t raw_legacy_ordinal1_ignored_up;
    uint32_t logical_legacy_b_down;
    uint32_t logical_legacy_b_up;
    uint32_t android_keycode96_down;
    uint32_t android_keycode96_up;
    uint32_t android_keycode97_down;
    uint32_t android_keycode97_up;
    uint32_t nativeinject96_success_down;
    uint32_t nativeinject96_success_up;
    uint32_t nativeinject97_success_down;
    uint32_t nativeinject97_success_up;
    uint32_t instance_rebinds;
    uint32_t instance_mismatches;
    uint32_t counter_overflow;
} dfu_phase11_input_counters;

void dfu_automated_input_phase11_reset(void);
void dfu_automated_input_phase11_set_selected_instance(int instance);
void dfu_automated_input_phase11_note_gamecontroller_button(
    int ordinal, int instance, int down);
void dfu_automated_input_phase11_note_raw_button(
    int ordinal, int instance, int down, int ignored, int translated);
void dfu_automated_input_phase11_note_android_key(int keycode, int down,
                                                  int native_result);
int dfu_automated_input_phase11_raw_button_is_duplicate(
    int controller_open, int controller_instance, int event_instance,
    int mapped_button);
int dfu_automated_input_phase11_snapshot(dfu_phase11_input_counters *out);
void dfu_automated_input_shutdown(void);

#endif /* DFU_AUTOMATED_INPUT_H */
