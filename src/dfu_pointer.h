/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Small, deterministic analog-stick to pointer-state adapter. */
#ifndef DFU_POINTER_H
#define DFU_POINTER_H

#include <stdint.h>

typedef struct dfu_pointer_state {
    float x;
    float y;
    int width;
    int height;
} dfu_pointer_state;

/* Observation-only mapping for the original DFU custom UI.  The input bridge
 * delivers SDL-window coordinates with a top-left origin.  Unity's normal
 * bottom-left Input.mousePosition conversion and BaseScreenComponent's
 * explicit Y inversion cancel, so the resulting root coordinates are also
 * top-left coordinates.  This helper never feeds a transformed value back to
 * the guest; it describes the hit-test space for diagnostics and tests. */
typedef struct dfu_pointer_ui_mapping {
    float root_x;
    float root_y;
    float panel_x;
    float panel_y;
    float panel_scale;
    float panel_origin_x;
    float panel_origin_y;
    int in_root;
    int in_panel;
} dfu_pointer_ui_mapping;

void dfu_pointer_init(dfu_pointer_state *state, int width, int height);
void dfu_pointer_set_bounds(dfu_pointer_state *state, int width, int height);
int dfu_pointer_apply_stick(dfu_pointer_state *state, float axis_x,
                            float axis_y, float pixels_per_poll);

/* Time-based variant used by the live pointer bridge.  The legacy helper
 * above remains available for deterministic per-poll callers/tests; this
 * variant prevents the cursor speed from changing when the caller polls more
 * than once per guest frame. */
int dfu_pointer_apply_stick_delta(dfu_pointer_state *state, float axis_x,
                                  float axis_y, float pixels_per_second,
                                  uint64_t delta_ns);

/* Map the owner's controller cursor to the Android MotionEvent space used by
 * nativeInjectEvent.  The DFU owner reports its cursor in a Unity/AScreen
 * bottom-left coordinate system, while MotionEvent coordinates are in the
 * SDL-window top-left system.  Dimensions are live contract values; there is
 * deliberately no fixed offset or cursor-hotspot adjustment. */
int dfu_pointer_map_controller_cursor_to_event(
    float cursor_x, float cursor_y, int unity_surface_width,
    int unity_surface_height, int event_width, int event_height,
    float *event_x, float *event_y);

int dfu_pointer_map_to_ui(float event_x, float event_y,
                          int event_width, int event_height,
                          int root_width, int root_height,
                          int panel_width, int panel_height,
                          dfu_pointer_ui_mapping *mapping);

#endif
