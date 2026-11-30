/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_INPUT_CONTRACT_H
#define DFU_INPUT_CONTRACT_H

#include <stdint.h>

#define DFU_INPUT_CONTRACT_BUTTON_COUNT 16u
#define DFU_INPUT_CONTRACT_AXIS_COUNT 6u
#define DFU_INPUT_CONTRACT_MOTION_RESEND_POLLS 15u

typedef struct dfu_input_contract_state {
    unsigned char buttons[DFU_INPUT_CONTRACT_BUTTON_COUNT];
    float axes[DFU_INPUT_CONTRACT_AXIS_COUNT];
    uint64_t sequence;
} dfu_input_contract_state;

/* Convert Linux/SDL signed joystick values to Android/Unity normalized axes.
 * Triggers are represented as [0,1]; sticks and hats use [-1,1]. */
float dfu_input_contract_axis(int16_t value, int trigger);

/* Return non-zero only when the logical state changed.  The sequence advances
 * on every real transition so callers can resend a stable state periodically
 * without manufacturing button edges. */
int dfu_input_contract_set_button(dfu_input_contract_state *state,
                                  unsigned button, int down);
int dfu_input_contract_set_axis(dfu_input_contract_state *state,
                                unsigned axis, int16_t value, int trigger);

/* Return non-zero for an immediate state transition or for the bounded
 * periodic resend that keeps a stable Android MotionEvent observable when a
 * Unity input update misses an earlier event. */
int dfu_input_contract_motion_due(uint64_t state_sequence,
                                  uint64_t last_motion_sequence,
                                  uint64_t poll_sequence,
                                  uint64_t last_motion_poll_sequence);

void dfu_input_contract_reset(dfu_input_contract_state *state);

/* Preserve raw D-pad press/release pairs while a managed overlay owns input.
 * Releases remain raw after the overlay closes, so snap navigation cannot
 * consume the matching release and leave a Unity joystick key held. */
int dfu_input_contract_overlay_dpad_forward(unsigned button, int down,
                                            int overlay_owned,
                                            unsigned *held_mask);

#endif
