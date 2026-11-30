/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE
#include "dfu_controller_settings.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define SETTINGS_VISIBLE_GAME_ACTIONS \
    ((size_t)DFU_CONTROLLER_ACTION_TRAVEL_MAP + 1u)

static int settings_profile_list_add(
    void *opaque, const dfu_controller_profile_entry *entry)
{
    dfu_controller_settings *settings = opaque;

    if (!settings || !entry)
        return -1;
    if (settings->profile_count >= DFU_CONTROLLER_SETTINGS_MAX_PROFILES)
        return 1;
    settings->profiles[settings->profile_count++] = *entry;
    return 0;
}

static int settings_refresh_profiles(dfu_controller_settings *settings)
{
    int result;

    if (!settings)
        return -1;
    settings->profile_count = 0;
    result = dfu_controller_profile_list(settings->directory,
                                         settings_profile_list_add, settings);
    if (result < 0 || settings->profile_count == 0u)
        return -1;
    return 0;
}

static size_t settings_find_profile(const dfu_controller_settings *settings,
                                    const char *id)
{
    if (!settings || !id)
        return 0u;
    for (size_t i = 0; i < settings->profile_count; ++i) {
        if (strcmp(settings->profiles[i].id, id) == 0)
            return i;
    }
    return 0u;
}

static int settings_load_profile(dfu_controller_settings *settings,
                                 size_t index)
{
    dfu_controller_profile profile;

    if (!settings || index >= settings->profile_count ||
        !settings->profiles[index].readable ||
        dfu_controller_profile_load(settings->directory,
                                    settings->profiles[index].id,
                                    &profile) != DFU_CONTROLLER_PROFILE_LOADED)
        return -1;
    settings->pending = profile;
    settings->baseline = profile;
    settings->selected_profile = index;
    settings->builtin_selected = settings->profiles[index].built_in;
    settings->new_profile = 0;
    settings->delete_pending = 0;
    settings->delete_id[0] = '\0';
    settings->name_request = DFU_CONTROLLER_SETTINGS_NAME_NONE;
    settings->message[0] = '\0';
    settings->action_scroll = 0;
    if (settings->selected_action >= SETTINGS_VISIBLE_GAME_ACTIONS)
        settings->selected_action = DFU_CONTROLLER_ACTION_ACTIVATE;
    return 0;
}

void dfu_controller_settings_init(dfu_controller_settings *settings)
{
    if (!settings)
        return;
    memset(settings, 0, sizeof(*settings));
    settings->view = DFU_CONTROLLER_SETTINGS_CLOSED;
    settings->selected_action = DFU_CONTROLLER_ACTION_ACTIVATE;
    dfu_controller_profile_capture_begin(
        &settings->capture, DFU_CONTROLLER_CONTROL_A, 0u);
}

int dfu_controller_settings_open(
    dfu_controller_settings *settings, const char *directory,
    const dfu_controller_profile *active_profile, uint64_t initially_held)
{
    size_t selected;

    if (!settings || !directory || !*directory || !active_profile ||
        strlen(directory) >= sizeof(settings->directory))
        return -1;
    dfu_controller_settings_init(settings);
    memcpy(settings->directory, directory, strlen(directory) + 1u);
    settings->active_at_open = *active_profile;
    settings->physical_mask = initially_held;
    (void)snprintf(settings->original_active_id,
                   sizeof(settings->original_active_id), "%s",
                   active_profile->id);
    if (settings_refresh_profiles(settings) != 0)
        return -1;
    selected = settings_find_profile(settings, active_profile->id);
    if (settings_load_profile(settings, selected) != 0) {
        selected = settings_find_profile(
            settings, DFU_CONTROLLER_PROFILE_DEFAULT_ID);
        if (settings_load_profile(settings, selected) != 0)
            return -1;
    }
    settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
    settings->initialized = 1;
    return 0;
}

int dfu_controller_settings_is_open(
    const dfu_controller_settings *settings)
{
    return settings && settings->initialized &&
           settings->view != DFU_CONTROLLER_SETTINGS_CLOSED;
}

static int settings_profile_equal(const dfu_controller_profile *left,
                                  const dfu_controller_profile *right)
{
    if (!left || !right)
        return 0;
    return strcmp(left->id, right->id) == 0 &&
           strcmp(left->name, right->name) == 0 &&
           strcmp(left->device_guid, right->device_guid) == 0 &&
           dfu_controller_profile_bindings_equal(left, right);
}

int dfu_controller_settings_is_dirty(
    const dfu_controller_settings *settings)
{
    if (!dfu_controller_settings_is_open(settings))
        return 0;
    return settings->new_profile || settings->delete_pending ||
           strcmp(settings->pending.id, settings->original_active_id) != 0 ||
           !settings_profile_equal(&settings->pending, &settings->baseline);
}

int dfu_controller_settings_action_enabled(
    const dfu_controller_settings *settings,
    dfu_controller_action action)
{
    return dfu_controller_settings_is_open(settings) &&
           settings->view == DFU_CONTROLLER_SETTINGS_MAIN &&
           !settings->builtin_selected &&
           (unsigned)action < SETTINGS_VISIBLE_GAME_ACTIONS;
}

static int settings_name_valid(const char *name)
{
    size_t length;

    if (!name)
        return 0;
    length = strlen(name);
    if (length == 0u || length > DFU_CONTROLLER_PROFILE_NAME_MAX ||
        name[0] == ' ' || name[length - 1u] == ' ' ||
        strcasecmp(name, DFU_CONTROLLER_PROFILE_DEFAULT_NAME) == 0)
        return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned char value = (unsigned char)name[i];
        if (value >= 0x80u ||
            !(isalnum(value) || value == ' ' || value == '_' ||
              value == '-' || value == '.' || value == '(' ||
              value == ')'))
            return 0;
    }
    return 1;
}

static void settings_set_message(dfu_controller_settings *settings,
                                 const char *message)
{
    if (!settings)
        return;
    (void)snprintf(settings->message, sizeof(settings->message), "%s",
                   message ? message : "");
}

static int settings_defer_profile(dfu_controller_settings *settings,
                                  size_t next)
{
    if (!settings || next >= settings->profile_count ||
        !settings->profiles[next].readable)
        return -1;
    if (dfu_controller_settings_is_dirty(settings)) {
        settings->deferred_profile = next;
        settings->view = DFU_CONTROLLER_SETTINGS_DISCARD_CONFIRM;
        return 0;
    }
    return settings_load_profile(settings, next);
}

static int settings_begin_capture(dfu_controller_settings *settings,
                                  uint64_t now_ns)
{
    (void)now_ns;
    if (!settings || !dfu_controller_settings_action_enabled(
                         settings, settings->selected_action))
        return -1;
    dfu_controller_profile_capture_begin_ex(
        &settings->capture, DFU_CONTROLLER_CONTROL_A,
        settings->physical_mask, 0u);
    settings->view = DFU_CONTROLLER_SETTINGS_CAPTURE;
    settings_set_message(settings, "Press one or more buttons; release all to preview");
    return 0;
}

static int settings_apply_capture(dfu_controller_settings *settings,
                                  dfu_controller_profile_conflict_policy policy)
{
    size_t count = 0;
    int has_reserved_conflict = 0;
    int result;

    if (!settings || settings->preview.count == 0u)
        return -1;
    result = dfu_controller_profile_find_conflicts(
        &settings->pending, settings->selected_action, &settings->preview,
        settings->conflicts,
        sizeof(settings->conflicts) / sizeof(settings->conflicts[0]), &count);
    if (result != 0)
        return -1;
    settings->conflict_count = count;
    for (size_t i = 0; i < count; ++i) {
        if ((unsigned)settings->conflicts[i] >
            (unsigned)DFU_CONTROLLER_ACTION_TRAVEL_MAP)
            has_reserved_conflict = 1;
    }
    if (has_reserved_conflict) {
        settings->view = DFU_CONTROLLER_SETTINGS_RESERVED_CONFLICT;
        settings_set_message(settings,
                             "This binding conflicts with a reserved loader shortcut");
        return 0;
    }
    if (count && policy == DFU_CONTROLLER_CONFLICT_CANCEL) {
        settings->view = DFU_CONTROLLER_SETTINGS_CONFLICT;
        settings_set_message(settings,
                             "Binding already assigned to another action");
        return 0;
    }
    result = dfu_controller_profile_set_binding(
        &settings->pending, settings->selected_action, &settings->preview,
        policy);
    if (result != 0) {
        settings_set_message(settings, "Could not apply captured binding");
        settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
        return -1;
    }
    settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
    settings_set_message(settings, "Binding updated; Save applies it");
    return 0;
}

int dfu_controller_settings_command_run(
    dfu_controller_settings *settings,
    dfu_controller_settings_command command, size_t argument,
    uint64_t now_ns)
{
    size_t next;

    if (!dfu_controller_settings_is_open(settings))
        return -1;
    switch (command) {
    case DFU_CONTROLLER_SETTINGS_PROFILE_PREVIOUS:
    case DFU_CONTROLLER_SETTINGS_PROFILE_NEXT:
        if (settings->profile_count == 0u)
            return -1;
        next = settings->selected_profile;
        for (size_t step = 0; step < settings->profile_count; ++step) {
            next = command == DFU_CONTROLLER_SETTINGS_PROFILE_NEXT
                       ? (next + 1u) % settings->profile_count
                       : (next + settings->profile_count - 1u) %
                             settings->profile_count;
            if (settings->profiles[next].readable)
                break;
        }
        return settings_defer_profile(settings, next);
    case DFU_CONTROLLER_SETTINGS_CREATE:
        if (settings->builtin_selected && settings->new_profile)
            return -1;
        /* A pending deletion would be silently dropped by the create branch
         * of save(); refuse until it is applied or cancelled. */
        if (settings->delete_pending)
            return -1;
        (void)snprintf(settings->name_source_id,
                       sizeof(settings->name_source_id), "%s",
                       settings->pending.id);
        settings->name_request = DFU_CONTROLLER_SETTINGS_NAME_CREATE;
        return 1;
    case DFU_CONTROLLER_SETTINGS_RENAME:
        if (settings->builtin_selected || settings->new_profile)
            return -1;
        (void)snprintf(settings->name_source_id,
                       sizeof(settings->name_source_id), "%s",
                       settings->pending.id);
        settings->name_request = DFU_CONTROLLER_SETTINGS_NAME_RENAME;
        return 1;
    case DFU_CONTROLLER_SETTINGS_DELETE:
        if (settings->builtin_selected || settings->new_profile ||
            settings->delete_pending ||
            dfu_controller_profile_load(settings->directory,
                                        settings->pending.id,
                                        &settings->deleted_snapshot) !=
                DFU_CONTROLLER_PROFILE_LOADED)
            return -1;
        (void)snprintf(settings->delete_id, sizeof(settings->delete_id),
                       "%s", settings->pending.id);
        settings->view = DFU_CONTROLLER_SETTINGS_DELETE_CONFIRM;
        settings_set_message(settings, "Delete this profile when Save is pressed?");
        return 0;
    case DFU_CONTROLLER_SETTINGS_RESTORE_DEFAULTS: {
        dfu_controller_profile defaults;
        if (settings->builtin_selected)
            return -1;
        dfu_controller_profile_default(&defaults);
        memcpy(settings->pending.bindings, defaults.bindings,
               SETTINGS_VISIBLE_GAME_ACTIONS *
                   sizeof(settings->pending.bindings[0]));
        settings_set_message(settings,
                             "Default mappings are pending; Save applies them");
        return 0;
    }
    case DFU_CONTROLLER_SETTINGS_SELECT_ACTION:
        if (argument >= SETTINGS_VISIBLE_GAME_ACTIONS)
            return -1;
        settings->selected_action = (dfu_controller_action)argument;
        settings->action_scroll = argument > 7u ? argument - 7u : 0u;
        return 0;
    case DFU_CONTROLLER_SETTINGS_BEGIN_CAPTURE:
        return settings_begin_capture(settings, now_ns);
    case DFU_CONTROLLER_SETTINGS_CAPTURE_CONFIRM:
        return settings_apply_capture(settings,
                                      DFU_CONTROLLER_CONFLICT_CANCEL);
    case DFU_CONTROLLER_SETTINGS_CAPTURE_RETRY:
        return settings_begin_capture(settings, now_ns);
    case DFU_CONTROLLER_SETTINGS_CAPTURE_CANCEL:
        settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
        settings_set_message(settings, "Binding capture cancelled");
        return 0;
    case DFU_CONTROLLER_SETTINGS_CONFLICT_REPLACE:
        return settings_apply_capture(settings,
                                      DFU_CONTROLLER_CONFLICT_REPLACE);
    case DFU_CONTROLLER_SETTINGS_CONFLICT_KEEP_BOTH:
        return settings_apply_capture(settings,
                                      DFU_CONTROLLER_CONFLICT_KEEP_DUPLICATE);
    case DFU_CONTROLLER_SETTINGS_CONFLICT_CANCEL:
        settings->view = DFU_CONTROLLER_SETTINGS_PREVIEW;
        settings_set_message(settings, "Choose Confirm, Retry, or Cancel");
        return 0;
    case DFU_CONTROLLER_SETTINGS_CONFIRM_DISCARD:
        if (settings->deferred_profile < settings->profile_count) {
            int loaded = settings_load_profile(settings,
                                               settings->deferred_profile);

            if (loaded != 0)
                return loaded;
            settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
            return 0;
        }
        dfu_controller_settings_discard(settings);
        return 0;
    case DFU_CONTROLLER_SETTINGS_DISCARD_CANCEL:
        settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
        return 0;
    case DFU_CONTROLLER_SETTINGS_CONFIRM_DELETE:
        if (!settings->delete_id[0])
            return -1;
        {
            char delete_id[sizeof(settings->delete_id)];
            (void)snprintf(delete_id, sizeof(delete_id), "%s",
                           settings->delete_id);
        settings->delete_pending = 1;
        if (settings_refresh_profiles(settings) != 0)
            return -1;
        next = settings_find_profile(settings,
                                     DFU_CONTROLLER_PROFILE_DEFAULT_ID);
        if (settings_load_profile(settings, next) != 0)
            return -1;
        settings->delete_pending = 1;
            (void)snprintf(settings->delete_id, sizeof(settings->delete_id),
                           "%s", delete_id);
        }
        settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
        settings_set_message(settings,
                             "Deletion is pending; Save applies the selected profile");
        return 0;
    case DFU_CONTROLLER_SETTINGS_DELETE_CANCEL:
        settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
        settings->delete_id[0] = '\0';
        settings->delete_pending = 0;
        settings_set_message(settings, "Deletion cancelled");
        return 0;
    case DFU_CONTROLLER_SETTINGS_SAVE:
        /* The graphics owner supplies the no-fail live mapping callback. */
        return 2;
    case DFU_CONTROLLER_SETTINGS_BACK:
        if (dfu_controller_settings_is_dirty(settings)) {
            settings->view = DFU_CONTROLLER_SETTINGS_DISCARD_CONFIRM;
            settings->deferred_profile = settings->profile_count;
            settings_set_message(settings,
                                 "Discard unsaved Controller Settings?");
            return 0;
        }
        dfu_controller_settings_discard(settings);
        return 0;
    default:
        return -1;
    }
}

static int settings_name_duplicate(const dfu_controller_settings *settings,
                                   const char *name)
{
    if (!settings || !name)
        return 1;
    for (size_t i = 0; i < settings->profile_count; ++i) {
        if (!settings->new_profile &&
            strcmp(settings->profiles[i].id, settings->pending.id) == 0)
            continue;
        if (strcasecmp(settings->profiles[i].name, name) == 0)
            return 1;
    }
    return 0;
}

int dfu_controller_settings_complete_name(
    dfu_controller_settings *settings, const char *name, int accepted)
{
    if (!dfu_controller_settings_is_open(settings) ||
        settings->name_request == DFU_CONTROLLER_SETTINGS_NAME_NONE)
        return -1;
    if (!accepted) {
        settings->name_request = DFU_CONTROLLER_SETTINGS_NAME_NONE;
        settings_set_message(settings, "Name entry cancelled");
        return 0;
    }
    if (!settings_name_valid(name) ||
        (settings->name_request == DFU_CONTROLLER_SETTINGS_NAME_CREATE &&
         settings_name_duplicate(settings, name)) ||
        (settings->name_request == DFU_CONTROLLER_SETTINGS_NAME_RENAME &&
         settings_name_duplicate(settings, name))) {
        settings->name_request = DFU_CONTROLLER_SETTINGS_NAME_NONE;
        settings_set_message(settings,
                             "Profile name is invalid or already in use");
        return -1;
    }
    if (settings->name_request == DFU_CONTROLLER_SETTINGS_NAME_CREATE) {
        settings->new_profile = 1;
        settings->builtin_selected = 0;
        (void)snprintf(settings->pending.name, sizeof(settings->pending.name),
                       "%s", name);
        settings_set_message(settings, "New profile is pending; Save creates it");
    } else {
        (void)snprintf(settings->pending.name, sizeof(settings->pending.name),
                       "%s", name);
        settings_set_message(settings, "Rename is pending; Save applies it");
    }
    settings->name_request = DFU_CONTROLLER_SETTINGS_NAME_NONE;
    return 0;
}

int dfu_controller_settings_note_button(
    dfu_controller_settings *settings, dfu_controller_control control,
    int down, uint64_t now_ns)
{
    uint64_t mask;
    int was_down;

    if (!settings || (unsigned)control >= DFU_CONTROLLER_CONTROL_COUNT)
        return 0;
    mask = UINT64_C(1) << (unsigned)control;
    if (settings->release_fence_mask & mask) {
        if (!down)
            settings->release_fence_mask &= ~mask;
        return 1;
    }
    was_down = (settings->physical_mask & mask) != 0u;
    if (down)
        settings->physical_mask |= mask;
    else
        settings->physical_mask &= ~mask;
    if (!dfu_controller_settings_is_open(settings))
        return 0;
    if (settings->view == DFU_CONTROLLER_SETTINGS_CAPTURE) {
        dfu_controller_profile_capture_button(&settings->capture, control,
                                              down, now_ns);
        if (settings->capture.state == DFU_CONTROLLER_CAPTURE_COMPLETE) {
            if (dfu_controller_profile_capture_result(&settings->capture,
                                                      &settings->preview) == 0) {
                settings->view = DFU_CONTROLLER_SETTINGS_PREVIEW;
                settings_set_message(settings,
                                     "Confirm, Retry, or Cancel this binding");
            }
        }
        return 1;
    }
    if (settings->view == DFU_CONTROLLER_SETTINGS_PREVIEW &&
        down && !was_down && control == DFU_CONTROLLER_CONTROL_B) {
        settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
        settings_set_message(settings, "Binding preview cancelled");
    } else if (settings->view == DFU_CONTROLLER_SETTINGS_CONFLICT &&
               down && !was_down && control == DFU_CONTROLLER_CONTROL_B) {
        settings->view = DFU_CONTROLLER_SETTINGS_PREVIEW;
    } else if ((settings->view == DFU_CONTROLLER_SETTINGS_DISCARD_CONFIRM ||
                settings->view == DFU_CONTROLLER_SETTINGS_DELETE_CONFIRM ||
                settings->view == DFU_CONTROLLER_SETTINGS_RESERVED_CONFLICT) &&
               down && !was_down && control == DFU_CONTROLLER_CONTROL_B) {
        /* B always means "do nothing", including the pending deletion: leaving
         * it armed would let the next Save delete a profile the user backed
         * out of. */
        if (settings->view == DFU_CONTROLLER_SETTINGS_DELETE_CONFIRM) {
            settings->delete_id[0] = '\0';
            settings->delete_pending = 0;
        }
        settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
    } else if (settings->view == DFU_CONTROLLER_SETTINGS_MAIN &&
               down && !was_down && control == DFU_CONTROLLER_CONTROL_B) {
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_BACK, 0u, now_ns);
    }
    return 1;
}

void dfu_controller_settings_tick(dfu_controller_settings *settings,
                                  uint64_t now_ns)
{
    if (!settings || settings->view != DFU_CONTROLLER_SETTINGS_CAPTURE)
        return;
    dfu_controller_profile_capture_tick(&settings->capture, now_ns);
    if (settings->capture.state == DFU_CONTROLLER_CAPTURE_COMPLETE &&
        dfu_controller_profile_capture_result(&settings->capture,
                                              &settings->preview) == 0) {
        settings->view = DFU_CONTROLLER_SETTINGS_PREVIEW;
        settings_set_message(settings,
                             "Confirm, Retry, or Cancel this binding");
    }
}

static int settings_rollback(const dfu_controller_settings *settings,
                             const dfu_controller_profile *saved,
                             int saved_file, int created_file,
                             int deleted_file, const char *created_id)
{
    int result = 0;

    if (created_file && created_id && created_id[0])
        result |= dfu_controller_profile_delete(settings->directory,
                                               created_id) != 0;
    else if (deleted_file && saved)
        result |= dfu_controller_profile_save(settings->directory, saved) != 0;
    else if (saved_file && saved)
        result |= dfu_controller_profile_save(settings->directory, saved) != 0;
    result |= dfu_controller_profile_select(settings->directory,
                                            settings->original_active_id) != 0;
    return result ? -1 : 0;
}

int dfu_controller_settings_save(
    dfu_controller_settings *settings,
    dfu_controller_settings_apply_fn apply, void *opaque)
{
    dfu_controller_profile saved_disk;
    dfu_controller_profile apply_profile;
    char created_id[DFU_CONTROLLER_PROFILE_ID_MAX + 1u] = "";
    int saved_file = 0;
    int created_file = 0;
    int deleted_file = 0;

    if (!dfu_controller_settings_is_open(settings) ||
        !settings->directory[0] || settings->name_request !=
                                        DFU_CONTROLLER_SETTINGS_NAME_NONE)
        return -1;
    apply_profile = settings->pending;
    if (settings->new_profile) {
        if (dfu_controller_profile_create(
                settings->directory, settings->pending.name,
                settings->name_source_id[0] ? settings->name_source_id : NULL,
                created_id, sizeof(created_id)) != 0) {
            settings_set_message(settings, "Could not create profile");
            return -1;
        }
        created_file = 1;
        (void)snprintf(apply_profile.id, sizeof(apply_profile.id), "%s",
                       created_id);
        if (dfu_controller_profile_save(settings->directory,
                                        &apply_profile) != 0) {
            (void)settings_rollback(settings, NULL, 0, created_file, 0,
                                    created_id);
            settings_set_message(settings, "Could not save new profile");
            return -1;
        }
    } else if (settings->delete_pending) {
        saved_disk = settings->deleted_snapshot;
        if (dfu_controller_profile_select(settings->directory,
                                          apply_profile.id) != 0) {
            settings_set_message(settings, "Could not select replacement profile");
            return -1;
        }
        if (dfu_controller_profile_delete(settings->directory,
                                          settings->delete_id) != 0) {
            (void)settings_rollback(settings, &saved_disk, 0, 0, 1, NULL);
            settings_set_message(settings, "Could not delete profile");
            return -1;
        }
        deleted_file = 1;
    } else if (!settings->builtin_selected &&
               !settings_profile_equal(&settings->pending,
                                       &settings->baseline)) {
        saved_disk = settings->baseline;
        if (dfu_controller_profile_save(settings->directory,
                                        &settings->pending) != 0) {
            settings_set_message(settings, "Could not write profile");
            return -1;
        }
        saved_file = 1;
    }
    if (dfu_controller_profile_select(settings->directory,
                                      apply_profile.id) != 0) {
        (void)settings_rollback(settings, &saved_disk, saved_file,
                                created_file, deleted_file, created_id);
        settings_set_message(settings, "Could not select profile");
        return -1;
    }
    if (apply && !apply(opaque, &apply_profile)) {
        (void)settings_rollback(settings, &saved_disk, saved_file,
                                created_file, deleted_file, created_id);
        settings_set_message(settings, "Profile apply failed; previous profile restored");
        return -1;
    }
    settings->active_at_open = apply_profile;
    settings->release_fence_mask |= settings->physical_mask;
    settings->view = DFU_CONTROLLER_SETTINGS_CLOSED;
    settings->initialized = 0;
    settings_set_message(settings, "Saved");
    return 0;
}

void dfu_controller_settings_discard(dfu_controller_settings *settings)
{
    if (!settings)
        return;
    settings->release_fence_mask |= settings->physical_mask;
    settings->view = DFU_CONTROLLER_SETTINGS_CLOSED;
    settings->initialized = 0;
    settings->name_request = DFU_CONTROLLER_SETTINGS_NAME_NONE;
    settings_set_message(settings, "");
}

static int settings_layout_add(dfu_controller_settings_layout *layout,
                               dfu_controller_settings_target target,
                               size_t argument, float x, float y,
                               float width, float height)
{
    dfu_controller_settings_rect *rect;

    if (!layout || layout->rect_count >= DFU_CONTROLLER_SETTINGS_LAYOUT_RECTS ||
        width <= 0.0f || height <= 0.0f)
        return -1;
    rect = &layout->rects[layout->rect_count++];
    rect->target = target;
    rect->argument = argument;
    rect->x = layout->origin_x + x * layout->scale;
    rect->y = layout->origin_y + y * layout->scale;
    rect->width = width * layout->scale;
    rect->height = height * layout->scale;
    return 0;
}

int dfu_controller_settings_layout_compute(
    const dfu_controller_settings *settings, int drawable_width,
    int drawable_height, int nonmodal_entry_disabled,
    dfu_controller_settings_layout *layout)
{
    if (!settings || !layout || drawable_width <= 0 || drawable_height <= 0)
        return -1;
    memset(layout, 0, sizeof(*layout));
    layout->scale = fminf((float)drawable_width / 320.0f,
                          (float)drawable_height / 200.0f);
    if (!isfinite(layout->scale) || layout->scale <= 0.0f)
        return -1;
    layout->origin_x = ((float)drawable_width - 320.0f * layout->scale) * 0.5f;
    layout->origin_y = ((float)drawable_height - 200.0f * layout->scale) * 0.5f;
    if (settings->view == DFU_CONTROLLER_SETTINGS_CLOSED) {
        /* Drawing and hit testing consume this same layout. Removing the
         * entry here leaves neither label geometry nor an invisible target,
         * while preserving every modal layout and input path. */
        if (nonmodal_entry_disabled)
            return 0;
        return settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_CONTROLS, 0u,
            205.0f, 163.0f, 54.0f, 12.0f);
    }

    /* The setup wizard's Play button occupies x=139..179 and Advanced
     * occupies x=269..314. Controls remains in the 90-unit open gap. */
    (void)settings_layout_add(layout,
                              DFU_CONTROLLER_SETTINGS_TARGET_PROFILE_PREVIOUS,
                              0u, 18.0f, 27.0f, 11.0f, 12.0f);
    (void)settings_layout_add(layout,
                              DFU_CONTROLLER_SETTINGS_TARGET_PROFILE_NEXT,
                              0u, 162.0f, 27.0f, 11.0f, 12.0f);
    (void)settings_layout_add(layout, DFU_CONTROLLER_SETTINGS_TARGET_CREATE,
                              0u, 177.0f, 27.0f, 29.0f, 12.0f);
    (void)settings_layout_add(layout, DFU_CONTROLLER_SETTINGS_TARGET_RENAME,
                              0u, 208.0f, 27.0f, 32.0f, 12.0f);
    (void)settings_layout_add(layout, DFU_CONTROLLER_SETTINGS_TARGET_DELETE,
                              0u, 242.0f, 27.0f, 31.0f, 12.0f);

    if (settings->view == DFU_CONTROLLER_SETTINGS_MAIN) {
        size_t visible = SETTINGS_VISIBLE_GAME_ACTIONS - settings->action_scroll;
        if (visible > 8u)
            visible = 8u;
        for (size_t row = 0; row < visible; ++row) {
            size_t action = settings->action_scroll + row;
            float y = 46.0f + (float)row * 10.0f;
            (void)settings_layout_add(
                layout, DFU_CONTROLLER_SETTINGS_TARGET_ACTION_ROW, action,
                20.0f, y, 108.0f, 9.5f);
            (void)settings_layout_add(
                layout, DFU_CONTROLLER_SETTINGS_TARGET_BINDING_ROW, action,
                132.0f, y, 124.0f, 9.5f);
        }
        if (settings->action_scroll > 0u)
            (void)settings_layout_add(
                layout, DFU_CONTROLLER_SETTINGS_TARGET_LIST_UP, 0u,
                264.0f, 47.0f, 30.0f, 13.0f);
        if (settings->action_scroll + 8u < SETTINGS_VISIBLE_GAME_ACTIONS)
            (void)settings_layout_add(
                layout, DFU_CONTROLLER_SETTINGS_TARGET_LIST_DOWN, 0u,
                264.0f, 120.0f, 30.0f, 13.0f);
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_RESTORE_DEFAULTS, 0u,
            18.0f, 155.0f, 70.0f, 13.0f);
        (void)settings_layout_add(layout,
                                  DFU_CONTROLLER_SETTINGS_TARGET_SAVE, 0u,
                                  236.0f, 155.0f, 36.0f, 13.0f);
        (void)settings_layout_add(layout,
                                  DFU_CONTROLLER_SETTINGS_TARGET_BACK, 0u,
                                  276.0f, 155.0f, 30.0f, 13.0f);
    } else if (settings->view == DFU_CONTROLLER_SETTINGS_PREVIEW) {
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_CONFIRM, 0u,
            82.0f, 112.0f, 48.0f, 14.0f);
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_RETRY, 0u,
            136.0f, 112.0f, 48.0f, 14.0f);
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_CANCEL, 0u,
            190.0f, 112.0f, 48.0f, 14.0f);
    } else if (settings->view == DFU_CONTROLLER_SETTINGS_CONFLICT) {
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_REPLACE, 0u,
            69.0f, 112.0f, 54.0f, 14.0f);
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_KEEP_BOTH, 0u,
            128.0f, 112.0f, 60.0f, 14.0f);
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_CANCEL, 0u,
            193.0f, 112.0f, 54.0f, 14.0f);
    } else if (settings->view == DFU_CONTROLLER_SETTINGS_DISCARD_CONFIRM) {
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_DISCARD_CONFIRM, 0u,
            100.0f, 111.0f, 50.0f, 14.0f);
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_DISCARD_CANCEL, 0u,
            166.0f, 111.0f, 54.0f, 14.0f);
    } else if (settings->view == DFU_CONTROLLER_SETTINGS_DELETE_CONFIRM) {
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_DELETE_CONFIRM, 0u,
            100.0f, 111.0f, 50.0f, 14.0f);
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_DELETE_CANCEL, 0u,
            166.0f, 111.0f, 54.0f, 14.0f);
    } else if (settings->view ==
               DFU_CONTROLLER_SETTINGS_RESERVED_CONFLICT) {
        (void)settings_layout_add(
            layout, DFU_CONTROLLER_SETTINGS_TARGET_RESERVED_CANCEL, 0u,
            133.0f, 111.0f, 54.0f, 14.0f);
    }
    return 0;
}

dfu_controller_settings_target dfu_controller_settings_layout_hit_test(
    const dfu_controller_settings_layout *layout, float x, float y,
    size_t *argument)
{
    if (argument)
        *argument = 0u;
    if (!layout)
        return DFU_CONTROLLER_SETTINGS_TARGET_NONE;
    for (size_t i = layout->rect_count; i > 0u; --i) {
        const dfu_controller_settings_rect *rect = &layout->rects[i - 1u];
        if (x >= rect->x && y >= rect->y && x < rect->x + rect->width &&
            y < rect->y + rect->height) {
            if (argument)
                *argument = rect->argument;
            return rect->target;
        }
    }
    return DFU_CONTROLLER_SETTINGS_TARGET_NONE;
}
