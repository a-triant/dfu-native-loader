/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_exit_gesture.h"

#include <string.h>

#define DFU_EXIT_GESTURE_SELECT_MASK 1u
#define DFU_EXIT_GESTURE_START_MASK 2u
#define DFU_EXIT_GESTURE_BUTTON_MASK \
    (DFU_EXIT_GESTURE_SELECT_MASK | DFU_EXIT_GESTURE_START_MASK)

static unsigned button_mask(int button)
{
    if (button == DFU_EXIT_GESTURE_BUTTON_SELECT)
        return DFU_EXIT_GESTURE_SELECT_MASK;
    if (button == DFU_EXIT_GESTURE_BUTTON_START)
        return DFU_EXIT_GESTURE_START_MASK;
    return 0u;
}

static int valid_button(int button)
{
    return button == DFU_EXIT_GESTURE_BUTTON_SELECT ||
           button == DFU_EXIT_GESTURE_BUTTON_START;
}

static uint64_t elapsed_since(uint64_t now_ns, uint64_t then_ns)
{
    if (now_ns < then_ns)
        return 0;
    return now_ns - then_ns;
}

static void dispatch_normal(dfu_exit_gesture *state, int button, int down)
{
    if (state && state->callbacks.normal_button)
        state->callbacks.normal_button(state->callbacks.opaque, button, down);
}

static void mark_normal_down(dfu_exit_gesture *state, int button)
{
    unsigned mask;

    if (!state || !valid_button(button))
        return;
    mask = button_mask(button);
    state->normal_down_mask |= mask;
}

static void clear_normal_down(dfu_exit_gesture *state, int button)
{
    unsigned mask;

    if (!state || !valid_button(button))
        return;
    mask = button_mask(button);
    state->normal_down_mask &= ~mask;
}

static void begin_first(dfu_exit_gesture *state, int button, uint64_t now_ns)
{
    state->phase = DFU_EXIT_GESTURE_FIRST_CHORD_FORMING;
    state->pending_button = button;
    state->pending_since_ns = now_ns;
}

static void begin_second(dfu_exit_gesture *state, int button,
                         uint64_t now_ns)
{
    state->phase = DFU_EXIT_GESTURE_SECOND_CHORD_FORMING;
    state->pending_button = button;
    state->pending_since_ns = now_ns;
}

/* Deliver a delayed single as a normal held button.  The physical level is
 * intentionally left set: its later UP must be routed as the matching normal
 * release rather than becoming a fresh gesture edge. */
static void flush_pending_down(dfu_exit_gesture *state)
{
    int button;

    if (!state || !valid_button(state->pending_button))
        return;
    button = state->pending_button;
    mark_normal_down(state, button);
    dispatch_normal(state, button, 1);
    state->pending_button = -1;
    state->pending_since_ns = 0;
    state->phase = DFU_EXIT_GESTURE_IDLE;
}

static void flush_pending_click(dfu_exit_gesture *state)
{
    int button;

    if (!state || !valid_button(state->pending_button))
        return;
    button = state->pending_button;
    mark_normal_down(state, button);
    dispatch_normal(state, button, 1);
    dispatch_normal(state, button, 0);
    clear_normal_down(state, button);
    state->pending_button = -1;
    state->pending_since_ns = 0;
    state->phase = DFU_EXIT_GESTURE_IDLE;
}

static void request_exit(dfu_exit_gesture *state)
{
    if (!state || state->exit_requested)
        return;
    state->exit_requested = 1;
    state->phase = DFU_EXIT_GESTURE_EXIT_REQUESTED;
    if (state->callbacks.request_exit)
        state->callbacks.request_exit(state->callbacks.opaque);
}

static void finish_first_chord(dfu_exit_gesture *state, uint64_t now_ns)
{
    if (state->l2_down) {
        state->phase = DFU_EXIT_GESTURE_IDLE;
        state->first_release_ns = 0;
    } else {
        state->phase = DFU_EXIT_GESTURE_ARMED_FOR_SECOND;
        state->first_release_ns = now_ns;
    }
    state->pending_button = -1;
    state->pending_since_ns = 0;
}

void dfu_exit_gesture_init(dfu_exit_gesture *state,
                           const dfu_exit_gesture_callbacks *callbacks)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    state->pending_button = -1;
    if (callbacks)
        state->callbacks = *callbacks;
}

void dfu_exit_gesture_reset(dfu_exit_gesture *state)
{
    dfu_exit_gesture_callbacks callbacks;

    if (!state)
        return;
    callbacks = state->callbacks;
    memset(state, 0, sizeof(*state));
    state->pending_button = -1;
    state->callbacks = callbacks;
}

void dfu_exit_gesture_tick(dfu_exit_gesture *state, uint64_t now_ns)
{
    if (!state || now_ns == 0u)
        return;
    if ((state->phase == DFU_EXIT_GESTURE_FIRST_CHORD_FORMING ||
         state->phase == DFU_EXIT_GESTURE_SECOND_CHORD_FORMING) &&
        elapsed_since(now_ns, state->pending_since_ns) >=
            DFU_EXIT_GESTURE_WITHIN_JOIN_NS)
        flush_pending_down(state);
    if (state->phase == DFU_EXIT_GESTURE_ARMED_FOR_SECOND &&
        elapsed_since(now_ns, state->first_release_ns) >=
            DFU_EXIT_GESTURE_DOUBLE_WINDOW_NS) {
        state->phase = DFU_EXIT_GESTURE_IDLE;
        state->first_release_ns = 0;
    }
}

void dfu_exit_gesture_note_l2(dfu_exit_gesture *state, int down,
                              uint64_t now_ns)
{
    int was_down;

    if (!state)
        return;
    dfu_exit_gesture_tick(state, now_ns);
    down = down != 0;
    was_down = state->l2_down;
    if (down && !was_down &&
        (state->phase == DFU_EXIT_GESTURE_FIRST_CHORD_FORMING ||
         state->phase == DFU_EXIT_GESTURE_SECOND_CHORD_FORMING))
        flush_pending_down(state);
    state->l2_down = down;
}

void dfu_exit_gesture_set_suppressed(dfu_exit_gesture *state, int suppressed)
{
    if (!state)
        return;
    suppressed = suppressed != 0;
    if (suppressed && !state->suppressed) {
        /* Nothing was delivered yet for a forming chord, so abandoning it
         * loses no guest edge; the modal sees this press directly. */
        state->phase = DFU_EXIT_GESTURE_IDLE;
        state->first_release_ns = 0;
        state->pending_since_ns = 0;
        state->pending_button = -1;
    }
    state->suppressed = suppressed;
}

int dfu_exit_gesture_handle(dfu_exit_gesture *state, int button, int down,
                            uint64_t now_ns)
{
    unsigned mask;
    int was_down;

    if (!state)
        return 0;
    dfu_exit_gesture_tick(state, now_ns);
    if (button == DFU_EXIT_GESTURE_BUTTON_L2) {
        dfu_exit_gesture_note_l2(state, down, now_ns);
        return 0;
    }
    if (!valid_button(button))
        return 0;

    mask = button_mask(button);
    was_down = (state->physical_mask & mask) != 0u;
    if (down)
        state->physical_mask |= mask;
    else
        state->physical_mask &= ~mask;

    /* A modal or the FN layer owns these presses.  Track the physical level
     * above, but never accumulate or complete a chord. */
    if (state->suppressed)
        return 0;

    if (state->phase == DFU_EXIT_GESTURE_EXIT_REQUESTED)
        return 1;

    if (state->phase == DFU_EXIT_GESTURE_FIRST_CHORD_FORMING) {
        if (!down) {
            if (button == state->pending_button) {
                flush_pending_click(state);
                return 1;
            }
            return 1;
        }
        if (was_down)
            return 1;
        if (state->physical_mask == DFU_EXIT_GESTURE_BUTTON_MASK &&
            elapsed_since(now_ns, state->pending_since_ns) <
                DFU_EXIT_GESTURE_WITHIN_JOIN_NS) {
            state->phase = DFU_EXIT_GESTURE_FIRST_CHORD_HELD;
            state->pending_button = -1;
            state->pending_since_ns = 0;
        }
        return 1;
    }

    if (state->phase == DFU_EXIT_GESTURE_FIRST_CHORD_HELD) {
        if (!down && state->physical_mask == 0u)
            finish_first_chord(state, now_ns);
        return 1;
    }

    if (state->phase == DFU_EXIT_GESTURE_SECOND_CHORD_FORMING) {
        if (!down) {
            if (button == state->pending_button) {
                flush_pending_click(state);
                return 1;
            }
            return 1;
        }
        if (was_down)
            return 1;
        if (state->physical_mask == DFU_EXIT_GESTURE_BUTTON_MASK &&
            elapsed_since(now_ns, state->pending_since_ns) <
                DFU_EXIT_GESTURE_WITHIN_JOIN_NS) {
            state->phase = DFU_EXIT_GESTURE_SECOND_CHORD_HELD;
            state->pending_button = -1;
            state->pending_since_ns = 0;
            request_exit(state);
        }
        return 1;
    }

    if (state->phase == DFU_EXIT_GESTURE_SECOND_CHORD_HELD) {
        return 1;
    }

    if (!down) {
        if ((state->normal_down_mask & mask) != 0u)
            clear_normal_down(state, button);
        return 0;
    }
    if (was_down)
        return 0;

    if (state->phase == DFU_EXIT_GESTURE_ARMED_FOR_SECOND) {
        if (state->l2_down || state->normal_down_mask != 0u) {
            state->phase = DFU_EXIT_GESTURE_IDLE;
            state->first_release_ns = 0;
        } else if (elapsed_since(now_ns, state->first_release_ns) <
                   DFU_EXIT_GESTURE_DOUBLE_WINDOW_NS) {
            begin_second(state, button, now_ns);
            return 1;
        } else {
            state->phase = DFU_EXIT_GESTURE_IDLE;
            state->first_release_ns = 0;
        }
    }

    if (state->l2_down || state->normal_down_mask != 0u) {
        mark_normal_down(state, button);
        return 0;
    }
    begin_first(state, button, now_ns);
    return 1;
}

int dfu_exit_gesture_requested(const dfu_exit_gesture *state)
{
    return state && state->exit_requested;
}

dfu_exit_gesture_phase dfu_exit_gesture_get_phase(
    const dfu_exit_gesture *state)
{
    return state ? state->phase : DFU_EXIT_GESTURE_IDLE;
}
