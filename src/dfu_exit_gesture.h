/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Bounded global Start+Select graceful-exit gesture.  This module is
 * deliberately independent of SDL, Unity, and the normal input contract. */
#ifndef DFU_EXIT_GESTURE_H
#define DFU_EXIT_GESTURE_H

#include <stdint.h>

#define DFU_EXIT_GESTURE_BUTTON_SELECT 6
#define DFU_EXIT_GESTURE_BUTTON_START 7
#define DFU_EXIT_GESTURE_BUTTON_L2 14
#define DFU_EXIT_GESTURE_AXIS_L2 4u

/* A chord is only formed when the second edge joins promptly.  A second
 * released chord must begin before the longer double-chord window expires. */
#define DFU_EXIT_GESTURE_WITHIN_JOIN_NS UINT64_C(150000000)
#define DFU_EXIT_GESTURE_DOUBLE_WINDOW_NS UINT64_C(700000000)

typedef enum dfu_exit_gesture_phase {
    DFU_EXIT_GESTURE_IDLE = 0,
    DFU_EXIT_GESTURE_FIRST_CHORD_FORMING,
    DFU_EXIT_GESTURE_FIRST_CHORD_HELD,
    DFU_EXIT_GESTURE_ARMED_FOR_SECOND,
    DFU_EXIT_GESTURE_SECOND_CHORD_FORMING,
    DFU_EXIT_GESTURE_SECOND_CHORD_HELD,
    DFU_EXIT_GESTURE_EXIT_REQUESTED,
} dfu_exit_gesture_phase;

typedef void (*dfu_exit_gesture_normal_button_fn)(void *opaque, int button,
                                                   int down);
typedef void (*dfu_exit_gesture_request_exit_fn)(void *opaque);

typedef struct dfu_exit_gesture_callbacks {
    dfu_exit_gesture_normal_button_fn normal_button;
    dfu_exit_gesture_request_exit_fn request_exit;
    void *opaque;
} dfu_exit_gesture_callbacks;

typedef struct dfu_exit_gesture {
    dfu_exit_gesture_callbacks callbacks;
    dfu_exit_gesture_phase phase;
    unsigned physical_mask;
    unsigned normal_down_mask;
    int l2_down;
    int pending_button;
    uint64_t pending_since_ns;
    uint64_t first_release_ns;
    int exit_requested;
    /* Set while a modal (OSK/console) or the FN layer owns every button.  The
     * physical mask still tracks presses, but no chord may complete. */
    int suppressed;
} dfu_exit_gesture;

void dfu_exit_gesture_init(dfu_exit_gesture *state,
                           const dfu_exit_gesture_callbacks *callbacks);
void dfu_exit_gesture_reset(dfu_exit_gesture *state);

/* Return non-zero when the Start/Select edge was consumed by the gesture.
 * L2 and unrelated buttons always return zero so their established route is
 * unchanged.  The caller supplies the monotonic timestamp at the boundary
 * where the physical edge is observed. */
int dfu_exit_gesture_handle(dfu_exit_gesture *state, int button, int down,
                            uint64_t now_ns);

/* Advance delayed single-button handling without fabricating a clock or
 * sleeping.  Call this once per live input-pump iteration, including while a
 * modal OSK is visible. */
void dfu_exit_gesture_tick(dfu_exit_gesture *state, uint64_t now_ns);

/* Let a polling path publish the current L2 level before its ordered button
 * loop reaches Start/Select.  This prevents a same-sample held L2 from ever
 * arming the exit chord while the actual L2 edge remains ordinary input. */
void dfu_exit_gesture_note_l2(dfu_exit_gesture *state, int down,
                              uint64_t now_ns);

/* Gate the chord while a modal or the FN layer owns the buttons.  Entering
 * suppression abandons any partially formed chord instead of delivering a
 * synthesized click into the modal.  The physical mask stays authoritative so
 * a suppression exit followed by a real release cannot form a phantom chord. */
void dfu_exit_gesture_set_suppressed(dfu_exit_gesture *state, int suppressed);

int dfu_exit_gesture_requested(const dfu_exit_gesture *state);
dfu_exit_gesture_phase dfu_exit_gesture_get_phase(
    const dfu_exit_gesture *state);

#endif /* DFU_EXIT_GESTURE_H */
