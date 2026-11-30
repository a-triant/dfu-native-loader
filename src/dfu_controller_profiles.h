/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_CONTROLLER_PROFILES_H
#define DFU_CONTROLLER_PROFILES_H

#include <stddef.h>
#include <stdint.h>

#define DFU_CONTROLLER_PROFILE_SCHEMA 1u
#define DFU_CONTROLLER_PROFILE_ID_MAX 48u
#define DFU_CONTROLLER_PROFILE_NAME_MAX 48u
#define DFU_CONTROLLER_PROFILE_GUID_MAX 32u
#define DFU_CONTROLLER_PROFILE_MAX_CHORD 8u
#define DFU_CONTROLLER_PROFILE_CHORD_GRACE_NS UINT64_C(500000000)
#define DFU_CONTROLLER_PROFILE_CAPTURE_GRACE_NS UINT64_C(275000000)

#define DFU_CONTROLLER_PROFILE_DEFAULT_ID "r36s-default"
#define DFU_CONTROLLER_PROFILE_DEFAULT_NAME "R36S Default"
#define DFU_CONTROLLER_PROFILE_DIRECTORY_MAX 4096u
#define DFU_CONTROLLER_PROFILE_SYNC_REQUEST_ID_MAX 32u
#define DFU_CONTROLLER_PROFILE_APPLY_REQUEST_FILE "apply-request"
#define DFU_CONTROLLER_PROFILE_CAPTURE_REQUEST_FILE "capture-request"
#define DFU_CONTROLLER_PROFILE_CAPTURE_STATUS_FILE "capture-status"
#define DFU_CONTROLLER_PROFILE_CAPTURE_RESULT_FILE "capture-result"
#define DFU_CONTROLLER_PROFILE_APPLY_STATUS_FILE "apply-status"

#define DFU_CONTROLLER_PROFILE_SYNC_APPLY_REQUESTED (1u << 0)
#define DFU_CONTROLLER_PROFILE_SYNC_CAPTURE_STARTED (1u << 1)

typedef enum dfu_controller_control {
    /* Sort FN first so normalized chords read naturally as “FN + X”. */
    DFU_CONTROLLER_CONTROL_FN = 0,
    DFU_CONTROLLER_CONTROL_A,
    DFU_CONTROLLER_CONTROL_B,
    DFU_CONTROLLER_CONTROL_X,
    DFU_CONTROLLER_CONTROL_Y,
    DFU_CONTROLLER_CONTROL_L1,
    DFU_CONTROLLER_CONTROL_R1,
    DFU_CONTROLLER_CONTROL_SELECT,
    DFU_CONTROLLER_CONTROL_START,
    DFU_CONTROLLER_CONTROL_L3,
    DFU_CONTROLLER_CONTROL_R3,
    DFU_CONTROLLER_CONTROL_UP,
    DFU_CONTROLLER_CONTROL_DOWN,
    DFU_CONTROLLER_CONTROL_LEFT,
    DFU_CONTROLLER_CONTROL_RIGHT,
    DFU_CONTROLLER_CONTROL_COUNT
} dfu_controller_control;

typedef enum dfu_controller_action {
    DFU_CONTROLLER_ACTION_ACTIVATE = 0,
    DFU_CONTROLLER_ACTION_CAST_SPELL,
    DFU_CONTROLLER_ACTION_READY_WEAPON,
    DFU_CONTROLLER_ACTION_JUMP,
    DFU_CONTROLLER_ACTION_AUTO_RUN,
    DFU_CONTROLLER_ACTION_SWITCH_HAND,
    DFU_CONTROLLER_ACTION_SELECT_ESCAPE,
    DFU_CONTROLLER_ACTION_START_REST,
    DFU_CONTROLLER_ACTION_CROUCH,
    DFU_CONTROLLER_ACTION_TRANSPORT,
    DFU_CONTROLLER_ACTION_CHARACTER_SHEET,
    DFU_CONTROLLER_ACTION_STATUS,
    DFU_CONTROLLER_ACTION_AUTOMAP,
    DFU_CONTROLLER_ACTION_TRAVEL_MAP,
    DFU_CONTROLLER_ACTION_PERFORMANCE_OSD,
    DFU_CONTROLLER_ACTION_CONSOLE_OSK,
    DFU_CONTROLLER_ACTION_OSD_PREVIOUS_PAGE,
    DFU_CONTROLLER_ACTION_OSD_NEXT_PAGE,
    DFU_CONTROLLER_ACTION_OSD_FREEZE,
    DFU_CONTROLLER_ACTION_SELECT_START_EXIT,
    /* Opens the in-game Optimization Manager.  Bound to FN+SELECT in the
     * default profile; older saved profiles receive the same binding on load
     * when they have no entry for it. */
    DFU_CONTROLLER_ACTION_OPTIMIZATION_MANAGER,
    DFU_CONTROLLER_ACTION_COUNT
} dfu_controller_action;

typedef struct dfu_controller_chord {
    uint8_t count;
    uint8_t controls[DFU_CONTROLLER_PROFILE_MAX_CHORD];
} dfu_controller_chord;

typedef struct dfu_controller_profile {
    char id[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];
    char name[DFU_CONTROLLER_PROFILE_NAME_MAX + 1u];
    char device_guid[DFU_CONTROLLER_PROFILE_GUID_MAX + 1u];
    dfu_controller_chord bindings[DFU_CONTROLLER_ACTION_COUNT];
} dfu_controller_profile;

typedef enum dfu_controller_profile_load_status {
    DFU_CONTROLLER_PROFILE_LOADED = 0,
    DFU_CONTROLLER_PROFILE_DEFAULT_FALLBACK,
    DFU_CONTROLLER_PROFILE_INVALID_ARGUMENT
} dfu_controller_profile_load_status;

typedef enum dfu_controller_profile_capture_state {
    DFU_CONTROLLER_CAPTURE_WAIT_ACTIVATION_RELEASE = 0,
    DFU_CONTROLLER_CAPTURE_WAIT_NEUTRAL,
    DFU_CONTROLLER_CAPTURE_WAIT_PRESS,
    DFU_CONTROLLER_CAPTURE_CHORD_WINDOW,
    DFU_CONTROLLER_CAPTURE_WAIT_RELEASE,
    DFU_CONTROLLER_CAPTURE_COMPLETE,
    DFU_CONTROLLER_CAPTURE_CANCELLED,
    DFU_CONTROLLER_CAPTURE_INVALID
} dfu_controller_profile_capture_state;

typedef struct dfu_controller_profile_capture {
    dfu_controller_profile_capture_state state;
    uint64_t current_mask;
    uint64_t blocked_mask;
    uint64_t captured_mask;
    uint64_t deadline_ns;
    uint64_t cancel_mask;
    uint8_t activation_control;
} dfu_controller_profile_capture;

typedef struct dfu_controller_profile_sync {
    int notify_fd;
    int watch_descriptor;
    char directory[DFU_CONTROLLER_PROFILE_DIRECTORY_MAX];
    uint64_t physical_mask;
    char apply_request_id[DFU_CONTROLLER_PROFILE_SYNC_REQUEST_ID_MAX + 1u];
    char capture_request_id[DFU_CONTROLLER_PROFILE_SYNC_REQUEST_ID_MAX + 1u];
    dfu_controller_profile_capture capture;
    int capture_active;
    int capture_terminal_pending;
    int capture_status_written;
    int capture_last_state;
} dfu_controller_profile_sync;

typedef void (*dfu_controller_profile_action_fn)(
    void *opaque, dfu_controller_action action, int down);

typedef struct dfu_controller_profile_input {
    dfu_controller_profile profile;
    dfu_controller_profile_action_fn dispatch;
    void *opaque;
    uint64_t physical_mask;
    uint64_t pending_mask;
    uint64_t pending_deadline_ns;
    uint64_t active_masks[DFU_CONTROLLER_ACTION_COUNT];
    uint32_t active_actions;
} dfu_controller_profile_input;

typedef enum dfu_controller_profile_conflict_policy {
    DFU_CONTROLLER_CONFLICT_CANCEL = 0,
    DFU_CONTROLLER_CONFLICT_REPLACE,
    DFU_CONTROLLER_CONFLICT_KEEP_DUPLICATE
} dfu_controller_profile_conflict_policy;

typedef struct dfu_controller_profile_entry {
    char id[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];
    char name[DFU_CONTROLLER_PROFILE_NAME_MAX + 1u];
    int built_in;
    int readable;
} dfu_controller_profile_entry;

typedef int (*dfu_controller_profile_list_fn)(
    void *opaque, const dfu_controller_profile_entry *entry);

const char *dfu_controller_control_name(dfu_controller_control control);
const char *dfu_controller_action_name(dfu_controller_action action);
int dfu_controller_control_parse(const char *name,
                                dfu_controller_control *control);
int dfu_controller_action_parse(const char *name,
                                dfu_controller_action *action);

void dfu_controller_profile_default(dfu_controller_profile *profile);
int dfu_controller_profile_bindings_equal(
    const dfu_controller_profile *left,
    const dfu_controller_profile *right);
int dfu_controller_chord_make(dfu_controller_chord *chord,
                              const uint8_t *controls, size_t count);
int dfu_controller_chord_equal(const dfu_controller_chord *left,
                               const dfu_controller_chord *right);
int dfu_controller_chord_format(const dfu_controller_chord *chord,
                                char *output, size_t output_size);
int dfu_controller_chord_parse(const char *text,
                               dfu_controller_chord *chord);
int dfu_controller_profile_find_conflicts(
    const dfu_controller_profile *profile, dfu_controller_action target,
    const dfu_controller_chord *binding,
    dfu_controller_action *conflicts, size_t conflicts_capacity,
    size_t *conflicts_count);
int dfu_controller_profile_set_binding(
    dfu_controller_profile *profile, dfu_controller_action target,
    const dfu_controller_chord *binding,
    dfu_controller_profile_conflict_policy policy);

/* Loading never fails launch: any absent, malformed, or unsupported selected
 * profile returns the embedded, immutable production default. */
dfu_controller_profile_load_status dfu_controller_profile_load(
    const char *directory, const char *profile_id,
    dfu_controller_profile *profile);
dfu_controller_profile_load_status dfu_controller_profile_load_selected(
    const char *directory, dfu_controller_profile *profile);
int dfu_controller_profile_save(const char *directory,
                                const dfu_controller_profile *profile);

/* Files live in a persistent directory supplied by the launcher.  The module
 * only mutates recognized profile files and its own selection file. */
int dfu_controller_profile_list(const char *directory,
                                dfu_controller_profile_list_fn callback,
                                void *opaque);
int dfu_controller_profile_create(const char *directory, const char *name,
                                  const char *copy_profile_id,
                                  char *created_id, size_t created_id_size);
int dfu_controller_profile_duplicate(const char *directory,
                                     const char *source_profile_id,
                                     const char *name,
                                     char *created_id,
                                     size_t created_id_size);
int dfu_controller_profile_rename(const char *directory,
                                  const char *profile_id, const char *name);
int dfu_controller_profile_delete(const char *directory,
                                  const char *profile_id);
int dfu_controller_profile_reset(const char *directory,
                                 const char *profile_id);
int dfu_controller_profile_select(const char *directory,
                                   const char *profile_id);

/* Capture consumes only fresh edges after the activation control and all
 * controls held on entry have been released. The compatibility entry point
 * retains the earlier revision's's B-to-cancel behavior; native modal capture can use the
 * extended entry point with an explicit cancel mask. */
void dfu_controller_profile_capture_begin(
    dfu_controller_profile_capture *capture,
    dfu_controller_control activation_control, uint64_t initially_held_mask);
void dfu_controller_profile_capture_begin_ex(
    dfu_controller_profile_capture *capture,
    dfu_controller_control activation_control, uint64_t initially_held_mask,
    uint64_t cancel_mask);
void dfu_controller_profile_capture_button(
    dfu_controller_profile_capture *capture,
    dfu_controller_control control, int down, uint64_t now_ns);
void dfu_controller_profile_capture_tick(
    dfu_controller_profile_capture *capture, uint64_t now_ns);
int dfu_controller_profile_capture_result(
    const dfu_controller_profile_capture *capture,
    dfu_controller_chord *chord);

void dfu_controller_profile_input_init(
    dfu_controller_profile_input *input,
    const dfu_controller_profile *profile,
    dfu_controller_profile_action_fn dispatch, void *opaque);
void dfu_controller_profile_input_button(
    dfu_controller_profile_input *input,
    dfu_controller_control control, int down, uint64_t now_ns);
void dfu_controller_profile_input_tick(
    dfu_controller_profile_input *input, uint64_t now_ns);
void dfu_controller_profile_input_reset(
    dfu_controller_profile_input *input);

/* Unity Controls -> native loader bridge. Commands are delivered through
 * atomic files in the existing persistent profile directory and detected by
 * inotify, so the gameplay profile is not reread or polled every frame. */
int dfu_controller_profile_sync_init(dfu_controller_profile_sync *sync,
                                     const char *directory);
void dfu_controller_profile_sync_deinit(dfu_controller_profile_sync *sync);
unsigned dfu_controller_profile_sync_poll(dfu_controller_profile_sync *sync,
                                          uint64_t now_ns);
int dfu_controller_profile_sync_note_button(
    dfu_controller_profile_sync *sync, dfu_controller_control control,
    int down, uint64_t now_ns);
int dfu_controller_profile_sync_is_capturing(
    const dfu_controller_profile_sync *sync);
dfu_controller_profile_load_status dfu_controller_profile_sync_apply(
    const char *directory, dfu_controller_profile *profile,
    dfu_controller_profile_input *input,
    dfu_controller_profile_action_fn dispatch, void *opaque,
    int *profile_active);
int dfu_controller_profile_sync_ack_apply(
    const dfu_controller_profile_sync *sync,
    dfu_controller_profile_load_status status,
    const dfu_controller_profile *profile);

#endif /* DFU_CONTROLLER_PROFILES_H */
