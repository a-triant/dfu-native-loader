/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Pure geometry and input-ownership rules for owner UI snap navigation. */
#ifndef DFU_UI_SNAP_GEOMETRY_H
#define DFU_UI_SNAP_GEOMETRY_H

#include <stddef.h>
#include <stdint.h>

typedef struct dfu_ui_snap_rect {
    float x;
    float y;
    float width;
    float height;
} dfu_ui_snap_rect;

typedef struct dfu_ui_snap_candidate {
    uintptr_t identity;
    dfu_ui_snap_rect rect;
    unsigned discovery_index;
} dfu_ui_snap_candidate;

typedef enum dfu_ui_snap_direction {
    DFU_UI_SNAP_UP = 0,
    DFU_UI_SNAP_DOWN = 1,
    DFU_UI_SNAP_LEFT = 2,
    DFU_UI_SNAP_RIGHT = 3,
} dfu_ui_snap_direction;

/* Filter a finite, positive owner rectangle against the finite usable UI
 * region.  The result is clipped to that region so its center remains a
 * reliable point for cursor placement. */
int dfu_ui_snap_filter_rect(const dfu_ui_snap_rect *candidate, int enabled,
                            int ancestors_enabled,
                            const dfu_ui_snap_rect *usable,
                            dfu_ui_snap_rect *filtered);

/* Select a deterministic directional neighbor.  current_identity is zero
 * when the reference point came from the authentic cursor rather than a
 * previously snapped target.  Return zero on success and -1 when there is no
 * valid neighbor. */
int dfu_ui_snap_choose_target(const dfu_ui_snap_candidate *candidates,
                              size_t count, uintptr_t current_identity,
                              float reference_x, float reference_y,
                              dfu_ui_snap_direction direction,
                              size_t *chosen_index);

/* Choose a first target from a cold cursor reference.  Directional selection
 * is preferred; when no target lies forward in that direction, choose the
 * nearest valid target to the reference with the same deterministic tie
 * rules.  Return -1 when the candidate set is empty or invalid. */
/* Column-scoped directional neighbor for two-column option surfaces:
 * among forward candidates with positive transverse overlap with the
 * current target's span, pick maximum overlap, then smallest primary
 * distance.  Returns -1 when there is no same-column/row candidate. */
int dfu_ui_snap_choose_column_target(const dfu_ui_snap_candidate *candidates,
                                     size_t count, uintptr_t current_identity,
                                     float reference_x, float reference_y,
                                     dfu_ui_snap_direction direction,
                                     size_t *chosen_index);

int dfu_ui_snap_choose_initial_target(const dfu_ui_snap_candidate *candidates,
                                      size_t count, float reference_x,
                                      float reference_y,
                                      dfu_ui_snap_direction direction,
                                      size_t *chosen_index);

/* Convert an absolute top-left owner rectangle center to the owner's
 * bottom-left controller-cursor position. */
int dfu_ui_snap_cursor_for_rect(const dfu_ui_snap_rect *rect,
                                int surface_width, int surface_height,
                                float *cursor_x, float *cursor_y);

/* OSK has priority.  An already-owned D-pad edge remains consumed until its
 * release, unless the OSK modal is visible and takes over that edge. */
int dfu_ui_snap_should_consume_dpad(int osk_visible, int snap_eligible,
                                    int snap_owned);

#endif /* DFU_UI_SNAP_GEOMETRY_H */
