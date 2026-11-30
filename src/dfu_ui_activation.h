/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_UI_ACTIVATION_H
#define DFU_UI_ACTIVATION_H

/* The activation bridge owns only the A-button pointer-click latch.  It does
 * not alter any other controller mapping or decide which owner UI is active;
 * the caller supplies that already-proven context. */
typedef struct dfu_ui_activation_state {
    int pointer_button_down;
} dfu_ui_activation_state;

typedef enum dfu_ui_activation_result {
    DFU_UI_ACTIVATION_GAMEPLAY = 0,
    DFU_UI_ACTIVATION_POINTER_DOWN = 1,
    DFU_UI_ACTIVATION_POINTER_UP = 2,
    DFU_UI_ACTIVATION_DUPLICATE_DOWN = 3,
    DFU_UI_ACTIVATION_POINTER_DISPATCH_FAILED = 4,
} dfu_ui_activation_result;

typedef int (*dfu_ui_activation_dispatch_fn)(void *opaque, int action,
                                              int button_state, float x,
                                              float y);

void dfu_ui_activation_init(dfu_ui_activation_state *state);
int dfu_ui_activation_is_down(const dfu_ui_activation_state *state);
dfu_ui_activation_result dfu_ui_activation_handle_a(
    dfu_ui_activation_state *state, int pointer_context, int down, float x,
    float y, dfu_ui_activation_dispatch_fn dispatch, void *opaque);

#endif /* DFU_UI_ACTIVATION_H */
