/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_CONTROLLER_SETTINGS_H
#define DFU_CONTROLLER_SETTINGS_H

#include "dfu_controller_profiles.h"

#define DFU_CONTROLLER_SETTINGS_MAX_PROFILES 64u
#define DFU_CONTROLLER_SETTINGS_MESSAGE_MAX 128u
#define DFU_CONTROLLER_SETTINGS_LAYOUT_RECTS 32u

typedef enum dfu_controller_settings_view {
    DFU_CONTROLLER_SETTINGS_CLOSED = 0,
    DFU_CONTROLLER_SETTINGS_MAIN,
    DFU_CONTROLLER_SETTINGS_CAPTURE,
    DFU_CONTROLLER_SETTINGS_PREVIEW,
    DFU_CONTROLLER_SETTINGS_CONFLICT,
    DFU_CONTROLLER_SETTINGS_RESERVED_CONFLICT,
    DFU_CONTROLLER_SETTINGS_DISCARD_CONFIRM,
    DFU_CONTROLLER_SETTINGS_DELETE_CONFIRM
} dfu_controller_settings_view;

typedef enum dfu_controller_settings_name_request {
    DFU_CONTROLLER_SETTINGS_NAME_NONE = 0,
    DFU_CONTROLLER_SETTINGS_NAME_CREATE,
    DFU_CONTROLLER_SETTINGS_NAME_RENAME
} dfu_controller_settings_name_request;

typedef enum dfu_controller_settings_command {
    DFU_CONTROLLER_SETTINGS_PROFILE_PREVIOUS = 0,
    DFU_CONTROLLER_SETTINGS_PROFILE_NEXT,
    DFU_CONTROLLER_SETTINGS_CREATE,
    DFU_CONTROLLER_SETTINGS_RENAME,
    DFU_CONTROLLER_SETTINGS_DELETE,
    DFU_CONTROLLER_SETTINGS_RESTORE_DEFAULTS,
    DFU_CONTROLLER_SETTINGS_SELECT_ACTION,
    DFU_CONTROLLER_SETTINGS_BEGIN_CAPTURE,
    DFU_CONTROLLER_SETTINGS_CAPTURE_CONFIRM,
    DFU_CONTROLLER_SETTINGS_CAPTURE_RETRY,
    DFU_CONTROLLER_SETTINGS_CAPTURE_CANCEL,
    DFU_CONTROLLER_SETTINGS_CONFLICT_REPLACE,
    DFU_CONTROLLER_SETTINGS_CONFLICT_KEEP_BOTH,
    DFU_CONTROLLER_SETTINGS_CONFLICT_CANCEL,
    DFU_CONTROLLER_SETTINGS_CONFIRM_DISCARD,
    DFU_CONTROLLER_SETTINGS_DISCARD_CANCEL,
    DFU_CONTROLLER_SETTINGS_CONFIRM_DELETE,
    DFU_CONTROLLER_SETTINGS_DELETE_CANCEL,
    DFU_CONTROLLER_SETTINGS_SAVE,
    DFU_CONTROLLER_SETTINGS_BACK
} dfu_controller_settings_command;

typedef enum dfu_controller_settings_target {
    DFU_CONTROLLER_SETTINGS_TARGET_NONE = 0,
    DFU_CONTROLLER_SETTINGS_TARGET_CONTROLS,
    DFU_CONTROLLER_SETTINGS_TARGET_PROFILE_PREVIOUS,
    DFU_CONTROLLER_SETTINGS_TARGET_PROFILE_NEXT,
    DFU_CONTROLLER_SETTINGS_TARGET_CREATE,
    DFU_CONTROLLER_SETTINGS_TARGET_RENAME,
    DFU_CONTROLLER_SETTINGS_TARGET_DELETE,
    DFU_CONTROLLER_SETTINGS_TARGET_RESTORE_DEFAULTS,
    DFU_CONTROLLER_SETTINGS_TARGET_SAVE,
    DFU_CONTROLLER_SETTINGS_TARGET_BACK,
    DFU_CONTROLLER_SETTINGS_TARGET_ACTION_ROW,
    DFU_CONTROLLER_SETTINGS_TARGET_BINDING_ROW,
    DFU_CONTROLLER_SETTINGS_TARGET_LIST_UP,
    DFU_CONTROLLER_SETTINGS_TARGET_LIST_DOWN,
    DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_CONFIRM,
    DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_RETRY,
    DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_CANCEL,
    DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_REPLACE,
    DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_KEEP_BOTH,
    DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_CANCEL,
    DFU_CONTROLLER_SETTINGS_TARGET_DISCARD_CONFIRM,
    DFU_CONTROLLER_SETTINGS_TARGET_DISCARD_CANCEL,
    DFU_CONTROLLER_SETTINGS_TARGET_DELETE_CONFIRM,
    DFU_CONTROLLER_SETTINGS_TARGET_DELETE_CANCEL,
    DFU_CONTROLLER_SETTINGS_TARGET_RESERVED_CANCEL
} dfu_controller_settings_target;

typedef struct dfu_controller_settings_rect {
    dfu_controller_settings_target target;
    size_t argument;
    float x;
    float y;
    float width;
    float height;
} dfu_controller_settings_rect;

typedef struct dfu_controller_settings_layout {
    float scale;
    float origin_x;
    float origin_y;
    dfu_controller_settings_rect rects[DFU_CONTROLLER_SETTINGS_LAYOUT_RECTS];
    size_t rect_count;
} dfu_controller_settings_layout;

typedef int (*dfu_controller_settings_apply_fn)(
    void *opaque, const dfu_controller_profile *profile);

typedef struct dfu_controller_settings {
    dfu_controller_settings_view view;
    dfu_controller_settings_name_request name_request;
    dfu_controller_profile_entry profiles[
        DFU_CONTROLLER_SETTINGS_MAX_PROFILES];
    size_t profile_count;
    size_t selected_profile;
    size_t deferred_profile;
    size_t action_scroll;
    dfu_controller_action selected_action;
    dfu_controller_profile active_at_open;
    dfu_controller_profile baseline;
    dfu_controller_profile pending;
    dfu_controller_profile deleted_snapshot;
    dfu_controller_profile_capture capture;
    dfu_controller_chord preview;
    dfu_controller_action conflicts[DFU_CONTROLLER_ACTION_COUNT];
    size_t conflict_count;
    uint64_t physical_mask;
    uint64_t release_fence_mask;
    char directory[DFU_CONTROLLER_PROFILE_DIRECTORY_MAX];
    char original_active_id[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];
    char delete_id[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];
    char name_source_id[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];
    char message[DFU_CONTROLLER_SETTINGS_MESSAGE_MAX];
    int new_profile;
    int delete_pending;
    int builtin_selected;
    int initialized;
} dfu_controller_settings;

void dfu_controller_settings_init(dfu_controller_settings *settings);
int dfu_controller_settings_open(
    dfu_controller_settings *settings, const char *directory,
    const dfu_controller_profile *active_profile, uint64_t initially_held);
int dfu_controller_settings_is_open(
    const dfu_controller_settings *settings);
int dfu_controller_settings_is_dirty(
    const dfu_controller_settings *settings);
int dfu_controller_settings_action_enabled(
    const dfu_controller_settings *settings,
    dfu_controller_action action);
int dfu_controller_settings_command_run(
    dfu_controller_settings *settings,
    dfu_controller_settings_command command, size_t argument,
    uint64_t now_ns);
int dfu_controller_settings_complete_name(
    dfu_controller_settings *settings, const char *name, int accepted);
int dfu_controller_settings_note_button(
    dfu_controller_settings *settings, dfu_controller_control control,
    int down, uint64_t now_ns);
void dfu_controller_settings_tick(dfu_controller_settings *settings,
                                  uint64_t now_ns);
int dfu_controller_settings_save(
    dfu_controller_settings *settings,
    dfu_controller_settings_apply_fn apply, void *opaque);
void dfu_controller_settings_discard(dfu_controller_settings *settings);
int dfu_controller_settings_layout_compute(
    const dfu_controller_settings *settings, int drawable_width,
    int drawable_height, int nonmodal_entry_disabled,
    dfu_controller_settings_layout *layout);
dfu_controller_settings_target dfu_controller_settings_layout_hit_test(
    const dfu_controller_settings_layout *layout, float x, float y,
    size_t *argument);

#endif /* DFU_CONTROLLER_SETTINGS_H */
