/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_input_contract.h"

#include <string.h>

float dfu_input_contract_axis(int16_t value, int trigger)
{
    float result = value < 0 ? (float)value / 32768.0f
                             : (float)value / 32767.0f;

    if (trigger && result < 0.0f)
        result = (result + 1.0f) * 0.5f;
    if (result < (trigger ? 0.0f : -1.0f))
        result = trigger ? 0.0f : -1.0f;
    if (result > 1.0f)
        result = 1.0f;
    if (!trigger && result > -0.12f && result < 0.12f)
        result = 0.0f;
    /* Triggers rest a few counts above zero on many pads.  A "held" L2 blocks
     * the exit gesture and the L2 modifier, so treat the resting band as up. */
    if (trigger && result < 0.12f)
        result = 0.0f;
    return result;
}

int dfu_input_contract_set_button(dfu_input_contract_state *state,
                                  unsigned button, int down)
{
    unsigned char value;

    if (!state || button >= DFU_INPUT_CONTRACT_BUTTON_COUNT)
        return 0;
    value = (unsigned char)(down != 0);
    if (state->buttons[button] == value)
        return 0;
    state->buttons[button] = value;
    ++state->sequence;
    return 1;
}

int dfu_input_contract_set_axis(dfu_input_contract_state *state,
                                unsigned axis, int16_t value, int trigger)
{
    float normalized;

    if (!state || axis >= DFU_INPUT_CONTRACT_AXIS_COUNT)
        return 0;
    normalized = dfu_input_contract_axis(value, trigger);
    if (state->axes[axis] == normalized)
        return 0;
    state->axes[axis] = normalized;
    ++state->sequence;
    return 1;
}

int dfu_input_contract_motion_due(uint64_t state_sequence,
                                  uint64_t last_motion_sequence,
                                  uint64_t poll_sequence,
                                  uint64_t last_motion_poll_sequence)
{
    if (state_sequence != last_motion_sequence)
        return 1;
    if (state_sequence == 0 || poll_sequence == 0)
        return 0;
    return last_motion_poll_sequence == 0 ||
           poll_sequence - last_motion_poll_sequence >=
               DFU_INPUT_CONTRACT_MOTION_RESEND_POLLS;
}

void dfu_input_contract_reset(dfu_input_contract_state *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    /* A reset is a boundary (OSK suppression, focus/device loss): the guest
     * may still hold the last MotionEvent axes. Sequence 0 would make
     * dfu_input_contract_motion_due never re-emit a neutral event until the
     * next physical change, so a stale Axis4/Axis5 can keep spinning the
     * camera. Seed 1 so the next poll emits one neutral resend (and the
     * periodic resend keeps working) with the post-boundary axes. */
    state->sequence = 1;
}

int dfu_input_contract_overlay_dpad_forward(unsigned button, int down,
                                            int overlay_owned,
                                            unsigned *held_mask)
{
    unsigned bit;
    int forward;

    if (!held_mask || button < 10u || button > 13u)
        return 0;
    bit = 1u << (button - 10u);
    forward = overlay_owned || (*held_mask & bit) != 0u;
    if (down && overlay_owned)
        *held_mask |= bit;
    else if (!down)
        *held_mask &= ~bit;
    return forward;
}
