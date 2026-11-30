/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_ui_activation.h"

#include <string.h>

void dfu_ui_activation_init(dfu_ui_activation_state *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
}

int dfu_ui_activation_is_down(const dfu_ui_activation_state *state)
{
    return state && state->pointer_button_down;
}

dfu_ui_activation_result dfu_ui_activation_handle_a(
    dfu_ui_activation_state *state, int pointer_context, int down, float x,
    float y, dfu_ui_activation_dispatch_fn dispatch, void *opaque)
{
    if (!state)
        return DFU_UI_ACTIVATION_GAMEPLAY;

    if (down) {
        if (state->pointer_button_down)
            return DFU_UI_ACTIVATION_DUPLICATE_DOWN;
        if (!pointer_context)
            return DFU_UI_ACTIVATION_GAMEPLAY;
        if (!dispatch || !dispatch(opaque, 0, 1, x, y))
            return DFU_UI_ACTIVATION_POINTER_DISPATCH_FAILED;
        state->pointer_button_down = 1;
        return DFU_UI_ACTIVATION_POINTER_DOWN;
    }

    if (!state->pointer_button_down)
        return DFU_UI_ACTIVATION_GAMEPLAY;
    state->pointer_button_down = 0;
    if (!dispatch || !dispatch(opaque, 1, 0, x, y))
        return DFU_UI_ACTIVATION_POINTER_DISPATCH_FAILED;
    return DFU_UI_ACTIVATION_POINTER_UP;
}
