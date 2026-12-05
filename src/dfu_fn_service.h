/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The FN layer is deliberately independent of SDL, Unity, and the gameplay
 * input contract.  It normalizes one physical service button and only the
 * explicitly-owned service chords.  Ordinary buttons remain gameplay input. */
#ifndef DFU_FN_SERVICE_H
#define DFU_FN_SERVICE_H

#include <stdint.h>

#define DFU_FN_SERVICE_BUTTON_COUNT 16u
#define DFU_FN_SERVICE_BUTTON_A 0
#define DFU_FN_SERVICE_BUTTON_B 1
#define DFU_FN_SERVICE_BUTTON_X 2
#define DFU_FN_SERVICE_BUTTON_Y 3
#define DFU_FN_SERVICE_BUTTON_L1 4
#define DFU_FN_SERVICE_BUTTON_R1 5
#define DFU_FN_SERVICE_BUTTON_START 7
#define DFU_FN_SERVICE_BUTTON_SELECT 6
#define DFU_FN_SERVICE_BUTTON_L3 8
#define DFU_FN_SERVICE_BUTTON_R3 9
#define DFU_FN_SERVICE_BUTTON_UP 10
#define DFU_FN_SERVICE_BUTTON_DOWN 11
#define DFU_FN_SERVICE_BUTTON_L2 14
#define DFU_FN_SERVICE_BUTTON_R2 15

typedef enum dfu_fn_service_action {
    DFU_FN_SERVICE_ACTION_NONE = 0,
    DFU_FN_SERVICE_ACTION_OSD_TOGGLE,
    DFU_FN_SERVICE_ACTION_CONSOLE_TOGGLE,
    DFU_FN_SERVICE_ACTION_OSD_NEXT,
    DFU_FN_SERVICE_ACTION_OSD_PREVIOUS,
    DFU_FN_SERVICE_ACTION_OSD_FREEZE,
    DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS,
    DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_NEXT,
    /* Opens the Optimization Manager over normal gameplay.  Deliberately
     * dispatched only when FN is held first, so a plain Select (Rest) and the
     * "Select held, then FN" order can never open it. */
    DFU_FN_SERVICE_ACTION_OPTIMIZATION_MANAGER,
    DFU_FN_SERVICE_ACTION_COUNT,
} dfu_fn_service_action;

typedef int (*dfu_fn_service_dispatch_fn)(void *opaque,
                                          dfu_fn_service_action action);

/* FN is reported twice: by SDL button events and by the per-frame poll.  Both
 * feed the same held state, and neither may clear a press the other still
 * sees.  A controller that only reports through one of the two then keeps a
 * held FN held instead of losing it on the next poll. */
typedef enum dfu_fn_service_source {
    DFU_FN_SERVICE_SOURCE_EVENT = 0,
    DFU_FN_SERVICE_SOURCE_POLL = 1,
    DFU_FN_SERVICE_SOURCE_COUNT,
} dfu_fn_service_source;

typedef struct dfu_fn_service_callbacks {
    dfu_fn_service_dispatch_fn dispatch;
    void *opaque;
} dfu_fn_service_callbacks;

typedef struct dfu_fn_service {
    dfu_fn_service_callbacks callbacks;
    uint32_t companion_down_mask;
    uint32_t owned_mask;
    int fn_down;
    int fn_source_down[DFU_FN_SERVICE_SOURCE_COUNT];
    /* L2 is tracked, never owned: it stays the authentic gameplay modifier.
     * The service only claims the R2 and R3 edges pressed while it is held. */
    int l2_down;
    uint64_t fn_down_edges;
    uint64_t fn_up_edges;
    uint64_t consumed_companion_edges;
    int dispatch_button;
    uint64_t dispatched_actions[DFU_FN_SERVICE_ACTION_COUNT];
} dfu_fn_service;

void dfu_fn_service_init(dfu_fn_service *state,
                         const dfu_fn_service_callbacks *callbacks);
void dfu_fn_service_reset(dfu_fn_service *state);

/* FN itself is always consumed by this service layer.  Its press never
 * dispatches an action; a fresh companion DOWN is required. */
int dfu_fn_service_handle_fn(dfu_fn_service *state, int down);

/* Report one source of the FN button.  The button counts as held while any
 * source holds it, so an event press survives a poll that cannot see it and a
 * poll press survives a lost event.  handle_fn() above reports the event
 * source. */
int dfu_fn_service_handle_fn_source(dfu_fn_service *state, int source,
                                    int down);

/* L2 is the authentic gameplay modifier, so the service never consumes it.
 * It is only reported here so the service chords layered on top of it can be
 * recognized: L2+R2 opens the console and L2+R3 opens the performance OSD,
 * exactly like FN+Y and FN+X.  Pass the L2 edge through to gameplay. */
int dfu_fn_service_handle_l2(dfu_fn_service *state, int down);
int dfu_fn_service_l2_down(const dfu_fn_service *state);

/* Return non-zero when the edge belongs to an explicitly-owned FN combo and
 * must not reach gameplay, UI activation, OSK, or the L2 contract. */
int dfu_fn_service_handle_button(dfu_fn_service *state, int button, int down);

int dfu_fn_service_is_down(const dfu_fn_service *state);
int dfu_fn_service_is_owned(const dfu_fn_service *state, int button);
int dfu_fn_service_dispatch_button(const dfu_fn_service *state);
const char *dfu_fn_service_action_name(dfu_fn_service_action action);

#endif /* DFU_FN_SERVICE_H */
