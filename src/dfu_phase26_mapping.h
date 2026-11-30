/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_PHASE26_MAPPING_H
#define DFU_PHASE26_MAPPING_H

#include <stdint.h>

/* The earlier revision is an opt-in, bounded observer for one physical GO-Super session.
 * It never changes SDL or Android input state. */
int dfu_phase26_mapping_requested(void);
int dfu_phase26_mapping_armed(void);
int dfu_phase26_mapping_disarmed(void);
void dfu_phase26_mapping_arm(void);
void dfu_phase26_mapping_reset(void);

/* Identity is recorded before the gameplay barrier; event/state records are
 * emitted only after arm(). */
void dfu_phase26_mapping_note_sdl_identity(
    int index, int instance, const char *name, const char *guid,
    const char *path, unsigned vendor, unsigned product,
    unsigned product_version, int type, int is_game_controller,
    const char *controller_name, const char *mapping);

/* Open the selected SDL event node read-only.  This function deliberately
 * does not issue EVIOCGRAB or otherwise alter kernel input ownership. */
void dfu_phase26_mapping_open_evdev(const char *path);
void dfu_phase26_mapping_drain_evdev(void);

/* Callers assemble only scalar, bounded details at the SDL/Android boundary. */
void dfu_phase26_mapping_emit(const char *detail);
void dfu_phase26_mapping_note_key_event(int keycode, int down,
                                        int native_result,
                                        uint64_t event_sequence);
void dfu_phase26_mapping_note_motion(const float axes[6], int native_result,
                                     uint64_t sample,
                                     uint64_t event_sequence,
                                     int64_t event_time, int64_t down_time,
                                     uint64_t poll, uint64_t state_sequence);
void dfu_phase26_mapping_note_unity_axis(const char *method, const char *axis,
                                          float value, uint32_t occurrence,
                                          uint64_t frame, uint64_t pump);
void dfu_phase26_mapping_note_unity_button(const char *query, int keycode,
                                           int value, uint32_t occurrence,
                                           uint64_t frame, uint64_t pump);

/* The M observer is deliberately limited to the legacy KeyCode
 * candidates that can distinguish the physical D-pad without changing the
 * owner binding file. These accessors are pure contract helpers for the
 * host-side gate and do not enable observation or alter input state. */
int dfu_phase26_mapping_unity_query_is_candidate(const char *query);
const char *dfu_phase26_mapping_unity_candidate_name(int keycode);

/* Close the read-only observer at the explicit INPUT_DONE barrier
 * while retaining its bounded diagnostic receipt until normal shutdown. */
void dfu_phase26_mapping_disarm(void);

#endif /* DFU_PHASE26_MAPPING_H */
