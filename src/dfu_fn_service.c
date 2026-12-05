/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_fn_service.h"

#include <stdio.h>
#include <string.h>

static unsigned fn_state_diag_count;
static unsigned fn_button_diag_count;
static unsigned button_diag_count;
static unsigned dispatch_diag_count;

static dfu_fn_service_action action_for_button(int button)
{
    switch (button) {
    case DFU_FN_SERVICE_BUTTON_X:
        return DFU_FN_SERVICE_ACTION_OSD_TOGGLE;
    case DFU_FN_SERVICE_BUTTON_Y:
        return DFU_FN_SERVICE_ACTION_CONSOLE_TOGGLE;
    case DFU_FN_SERVICE_BUTTON_L1:
        return DFU_FN_SERVICE_ACTION_OSD_PREVIOUS;
    case DFU_FN_SERVICE_BUTTON_R1:
        return DFU_FN_SERVICE_ACTION_OSD_NEXT;
    case DFU_FN_SERVICE_BUTTON_START:
        return DFU_FN_SERVICE_ACTION_OSD_FREEZE;
    case DFU_FN_SERVICE_BUTTON_UP:
        return DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS;
    case DFU_FN_SERVICE_BUTTON_DOWN:
        return DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_NEXT;
    case DFU_FN_SERVICE_BUTTON_SELECT:
        return DFU_FN_SERVICE_ACTION_OPTIMIZATION_MANAGER;
    default:
        return DFU_FN_SERVICE_ACTION_NONE;
    }
}

static int is_service_button(int button)
{
    return action_for_button(button) != DFU_FN_SERVICE_ACTION_NONE;
}

/* Chords that sit on top of L2.  Both partners are unused gameplay buttons
 * while L2 is held: R2 only swings on its own and R3 only transports.  The
 * console suppresses gameplay input, so its trigger axes are sampled
 * separately while a modal is visible, which keeps L2+R2 able to close it. */
static dfu_fn_service_action action_for_l2_button(int button)
{
    switch (button) {
    case DFU_FN_SERVICE_BUTTON_R2:
        return DFU_FN_SERVICE_ACTION_CONSOLE_TOGGLE;
    case DFU_FN_SERVICE_BUTTON_R3:
        return DFU_FN_SERVICE_ACTION_OSD_TOGGLE;
    default:
        return DFU_FN_SERVICE_ACTION_NONE;
    }
}

static int dispatch_action(dfu_fn_service *state,
                           dfu_fn_service_action action, int button)
{
    int previous_button;

    if (!state || action == DFU_FN_SERVICE_ACTION_NONE)
        return 1;
    if ((unsigned)action < sizeof(state->dispatched_actions) /
                              sizeof(state->dispatched_actions[0]))
        ++state->dispatched_actions[action];
    if (!state->callbacks.dispatch)
        return 1;
    if (dispatch_diag_count < 64u) {
        ++dispatch_diag_count;
        fprintf(stderr, "DFU_SVC_ACTION action=%s button=%d\n",
                dfu_fn_service_action_name(action), button);
    }
    previous_button = state->dispatch_button;
    state->dispatch_button = button;
    int accepted = state->callbacks.dispatch(state->callbacks.opaque, action) != 0;
    state->dispatch_button = previous_button;
    return accepted;
}

static int dispatch_service_button(dfu_fn_service *state, int button)
{
    uint32_t mask;
    dfu_fn_service_action action;
    int accepted;

    if (!state || button < 0 || button >= (int)DFU_FN_SERVICE_BUTTON_COUNT)
        return 0;
    action = action_for_button(button);
    if (action == DFU_FN_SERVICE_ACTION_NONE)
        return 0;
    mask = UINT32_C(1) << (unsigned)button;
    /* Ownership is established before dispatch.  The production callback can
     * synchronously release a guest edge and re-enter this state machine. */
    state->owned_mask |= mask;
    ++state->consumed_companion_edges;
    accepted = dispatch_action(state, action, button);
    /* Restore physical DOWN and ownership after a nested UP callback. */
    state->companion_down_mask |= mask;
    if (accepted)
        state->owned_mask |= mask;
    else {
        state->owned_mask &= ~mask;
        --state->consumed_companion_edges;
    }
    return accepted;
}

static int dispatch_l2_button(dfu_fn_service *state, int button)
{
    uint32_t mask;
    dfu_fn_service_action action;
    int accepted;

    if (!state || button < 0 || button >= (int)DFU_FN_SERVICE_BUTTON_COUNT)
        return 0;
    action = action_for_l2_button(button);
    if (action == DFU_FN_SERVICE_ACTION_NONE)
        return 0;
    mask = UINT32_C(1) << (unsigned)button;
    state->owned_mask |= mask;
    ++state->consumed_companion_edges;
    accepted = dispatch_action(state, action, button);
    state->companion_down_mask |= mask;
    if (accepted)
        state->owned_mask |= mask;
    else {
        state->owned_mask &= ~mask;
        --state->consumed_companion_edges;
    }
    return accepted;
}

void dfu_fn_service_init(dfu_fn_service *state,
                         const dfu_fn_service_callbacks *callbacks)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    state->dispatch_button = -1;
    if (callbacks)
        state->callbacks = *callbacks;
}

void dfu_fn_service_reset(dfu_fn_service *state)
{
    dfu_fn_service_callbacks callbacks;

    if (!state)
        return;
    callbacks = state->callbacks;
    memset(state, 0, sizeof(*state));
    state->callbacks = callbacks;
    state->dispatch_button = -1;
}

static int dfu_fn_service_update_held(dfu_fn_service *state, int down)
{
    int was_down;

    down = down != 0;
    was_down = state->fn_down;
    if (down) {
        if (!state->fn_down)
            ++state->fn_down_edges;
        state->fn_down = 1;
    } else {
        if (state->fn_down)
            ++state->fn_up_edges;
        state->fn_down = 0;
    }
    if (down != was_down && fn_state_diag_count < 32u) {
        ++fn_state_diag_count;
        fprintf(stderr, "DFU_FN_STATE down=%d event=%d poll=%d\n", down,
                state->fn_source_down[DFU_FN_SERVICE_SOURCE_EVENT],
                state->fn_source_down[DFU_FN_SERVICE_SOURCE_POLL]);
    }
    if (down && !was_down) {
        for (int button = 0;
             button < (int)DFU_FN_SERVICE_BUTTON_COUNT; ++button) {
            uint32_t mask = UINT32_C(1) << (unsigned)button;

            if ((state->companion_down_mask & mask) != 0u &&
                (state->owned_mask & mask) == 0u &&
                is_service_button(button)) {
                /* The manager chord is one-directional: FN must be held
                 * first.  A held Select is Rest, and opening a menu after Rest
                 * fired would be a surprise. */
                if (action_for_button(button) ==
                    DFU_FN_SERVICE_ACTION_OPTIMIZATION_MANAGER)
                    continue;
                (void)dispatch_service_button(state, button);
            }
        }
    }
    /* FN has no owner/gameplay meaning outside this service layer. */
    return 1;
}

int dfu_fn_service_handle_fn_source(dfu_fn_service *state, int source,
                                    int down)
{
    int held = 0;

    if (!state || (unsigned)source >= DFU_FN_SERVICE_SOURCE_COUNT)
        return 0;
    state->fn_source_down[source] = down != 0;
    for (unsigned index = 0; index < DFU_FN_SERVICE_SOURCE_COUNT; ++index) {
        if (state->fn_source_down[index]) {
            held = 1;
            break;
        }
    }
    if (held == state->fn_down)
        return 1;
    return dfu_fn_service_update_held(state, held);
}

int dfu_fn_service_handle_fn(dfu_fn_service *state, int down)
{
    return dfu_fn_service_handle_fn_source(state,
                                           DFU_FN_SERVICE_SOURCE_EVENT, down);
}

int dfu_fn_service_handle_l2(dfu_fn_service *state, int down)
{
    if (!state)
        return 0;
    state->l2_down = down != 0;
    return 0;
}

int dfu_fn_service_l2_down(const dfu_fn_service *state)
{
    return state && state->l2_down;
}

int dfu_fn_service_handle_button(dfu_fn_service *state, int button, int down)
{
    uint32_t mask;
    int was_down;
    dfu_fn_service_action action;

    if (!state || button < 0 || button >= (int)DFU_FN_SERVICE_BUTTON_COUNT)
        return 0;
    if (button == DFU_FN_SERVICE_BUTTON_R3) {
        static int last_r3_down = -1;

        if (down != last_r3_down && button_diag_count < 128u) {
            ++button_diag_count;
            last_r3_down = down;
            fprintf(stderr, "DFU_SVC_R3 down=%d l2=%d fn=%d\n", down,
                    state->l2_down, state->fn_down);
        }
    }
    if (button == DFU_FN_SERVICE_BUTTON_L2) {
        /* Never owned: Unity still needs L2 as the gameplay modifier. */
        (void)dfu_fn_service_handle_l2(state, down);
        return 0;
    }
    mask = UINT32_C(1) << (unsigned)button;
    was_down = (state->companion_down_mask & mask) != 0u;
    if ((button == DFU_FN_SERVICE_BUTTON_UP ||
         button == DFU_FN_SERVICE_BUTTON_DOWN) &&
        fn_button_diag_count < 32u) {
        ++fn_button_diag_count;
        fprintf(stderr,
                "DFU_FN_SVC button=%d down=%d fn=%d was_down=%d\n",
                button, down, state->fn_down, was_down);
    }
    if (down) {
        state->companion_down_mask |= mask;
        if (state->l2_down && !was_down &&
            action_for_l2_button(button) != DFU_FN_SERVICE_ACTION_NONE &&
            dispatch_l2_button(state, button)) {
            /* The partner edge belongs to the service chord, not to gameplay.
             * L2 itself was already delivered, so a held modifier keeps
             * working for every ordinary combination. */
            return 1;
        }
        if (state->fn_down && !was_down && is_service_button(button)) {
            action = action_for_button(button);
            if (action == DFU_FN_SERVICE_ACTION_NONE ||
                dispatch_service_button(state, button)) {
                /* The helper restores the physical latch after re-entry. */
                return 1;
            }
            /* A scoped action may decline ownership; the physical edge then
             * remains ordinary input. */
            return 0;
        }
        /* A duplicate DOWN from SDL's event and polling paths is owned only
         * after the first fresh combo edge; otherwise it remains ordinary
         * input. */
        return (state->owned_mask & mask) != 0u;
    }

    state->companion_down_mask &= ~mask;
    if ((state->owned_mask & mask) != 0u) {
        state->owned_mask &= ~mask;
        return 1;
    }
    return 0;
}

int dfu_fn_service_is_down(const dfu_fn_service *state)
{
    return state && state->fn_down;
}

int dfu_fn_service_is_owned(const dfu_fn_service *state, int button)
{
    if (!state || button < 0 || button >= (int)DFU_FN_SERVICE_BUTTON_COUNT)
        return 0;
    return (state->owned_mask & (UINT32_C(1) << (unsigned)button)) != 0u;
}

int dfu_fn_service_dispatch_button(const dfu_fn_service *state)
{
    return state ? state->dispatch_button : -1;
}

const char *dfu_fn_service_action_name(dfu_fn_service_action action)
{
    switch (action) {
    case DFU_FN_SERVICE_ACTION_OSD_TOGGLE:
        return "OSD_TOGGLE";
    case DFU_FN_SERVICE_ACTION_CONSOLE_TOGGLE:
        return "CONSOLE_TOGGLE";
    case DFU_FN_SERVICE_ACTION_OSD_NEXT:
        return "OSD_NEXT";
    case DFU_FN_SERVICE_ACTION_OSD_PREVIOUS:
        return "OSD_PREVIOUS";
    case DFU_FN_SERVICE_ACTION_OSD_FREEZE:
        return "OSD_FREEZE";
    case DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS:
        return "CONSOLE_HISTORY_PREVIOUS";
    case DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_NEXT:
        return "CONSOLE_HISTORY_NEXT";
    case DFU_FN_SERVICE_ACTION_OPTIMIZATION_MANAGER:
        return "OPTIMIZATION_MANAGER";
    case DFU_FN_SERVICE_ACTION_NONE:
    default:
        return "NONE";
    }
}
