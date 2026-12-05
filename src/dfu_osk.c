/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_osk.h"

#include "dfu_diagnostics.h"
#include "dfu_input_contract.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    DFU_OSK_STATUS_NONE = 0,
    DFU_OSK_STATUS_DISABLED,
    DFU_OSK_STATUS_READY,
    DFU_OSK_STATUS_WAITING,
    DFU_OSK_STATUS_ACTIVE,
    DFU_OSK_STATUS_HIDDEN,
    DFU_OSK_STATUS_UNAVAILABLE,
    DFU_OSK_STATUS_INPUT_UNAVAILABLE,
};

enum {
    DFU_ANDROID_KEYCODE_ENTER = 66,
    DFU_ANDROID_KEYCODE_DEL = 67,
    DFU_ANDROID_KEYCODE_DPAD_LEFT = 21,
    DFU_ANDROID_KEYCODE_DPAD_RIGHT = 22,
};

enum {
    DFU_OSK_FOCUS_DIAG_CURSOR_GAMEPAD = UINT32_C(1) << 0,
    DFU_OSK_FOCUS_DIAG_CURSOR_POINTER = UINT32_C(1) << 1,
    DFU_OSK_FOCUS_DIAG_CURSOR_DISPATCHED = UINT32_C(1) << 2,
    DFU_OSK_FOCUS_DIAG_CURSOR_NOT_DISPATCHED = UINT32_C(1) << 3,
    DFU_OSK_FOCUS_DIAG_FOCUS_NOT_REACHED = UINT32_C(1) << 4,
    DFU_OSK_FOCUS_DIAG_FOCUS_ENTERED = UINT32_C(1) << 5,
    DFU_OSK_FOCUS_DIAG_FOCUS_EXCEPTION = UINT32_C(1) << 6,
    DFU_OSK_FOCUS_DIAG_FOCUS_NULL = UINT32_C(1) << 7,
    DFU_OSK_FOCUS_DIAG_FOCUS_WRONG_CLASS = UINT32_C(1) << 8,
    DFU_OSK_FOCUS_DIAG_FOCUS_TEXTBOX = UINT32_C(1) << 9,
    DFU_OSK_FOCUS_DIAG_TEXTBOX_FOCUSED = UINT32_C(1) << 10,
    DFU_OSK_FOCUS_DIAG_ACTIVE_FALSE = UINT32_C(1) << 11,
    DFU_OSK_FOCUS_DIAG_ACTIVE_TRUE = UINT32_C(1) << 12,
    DFU_OSK_FOCUS_DIAG_ACTIVE_INVOKE_FAILED = UINT32_C(1) << 13,
    DFU_OSK_FOCUS_DIAG_ACTIVE_UNBOX_FAILED = UINT32_C(1) << 14,
    DFU_OSK_FOCUS_DIAG_TOGGLE_ENTERED = UINT32_C(1) << 15,
    DFU_OSK_FOCUS_DIAG_TOGGLE_RETURNED = UINT32_C(1) << 16,
    DFU_OSK_FOCUS_DIAG_TOGGLE_EXCEPTION = UINT32_C(1) << 17,
    DFU_OSK_FOCUS_DIAG_CURRENT_ASSIGNED = UINT32_C(1) << 18,
    DFU_OSK_FOCUS_DIAG_CURRENT_NULL = UINT32_C(1) << 19,
    DFU_OSK_FOCUS_DIAG_NATIVE_OPEN_REQUESTED = UINT32_C(1) << 20,
    DFU_OSK_FOCUS_DIAG_UNITY_INPUT_ACTIVATE = UINT32_C(1) << 21,
    DFU_OSK_FOCUS_DIAG_UNITY_BUTTON_ACTIVATE = UINT32_C(1) << 22,
    /* A read-only field (for example the name shown when loading a save) is
     * not an editable target and must not raise the keyboard. */
    DFU_OSK_FOCUS_DIAG_FOCUS_READONLY = UINT32_C(1) << 23,
};

enum {
    DFU_OSK_MODAL_ACTION_NONE = 0,
    DFU_OSK_MODAL_ACTION_NAVIGATE = 8,
    DFU_OSK_MODAL_ACTION_RELEASE_FENCED = 9,
};

#define DFU_OSK_MODAL_DIAG_MAX_EVENTS 128u
#define DFU_OSK_OWNER_DIAG_MAX_RECORDS 48u
#define DFU_OSK_OWNER_DIAG_MAX_SAMPLES 12u
#define DFU_OSK_CONSOLE_DIAG_MAX_RECORDS 48u
#define DFU_OSK_CONSOLE_SCROLL_SPEED 1.0f
#define DFU_OSK_CONSOLE_SCROLL_MAX_DELTA_NS UINT64_C(100000000)

enum {
    DFU_OSK_MODAL_NATIVE_INPUT_NOT_USED = 0,
    DFU_OSK_MODAL_NATIVE_INPUT_NOT_CALLED,
    DFU_OSK_MODAL_NATIVE_INPUT_UNRESOLVED,
    DFU_OSK_MODAL_NATIVE_INPUT_CALLED_RETURNED,
};

enum {
    DFU_OSK_OWNER_INPUT_NOT_USED = 0,
    DFU_OSK_OWNER_INPUT_NOT_CALLED,
    DFU_OSK_OWNER_INPUT_UNRESOLVED,
    DFU_OSK_OWNER_INPUT_CALLED_RETURNED,
    DFU_OSK_OWNER_INPUT_EXCEPTION,
};

enum {
    DFU_OSK_CONTROL_INPUT_NOT_USED = 0,
    DFU_OSK_CONTROL_INPUT_NOT_CALLED,
    DFU_OSK_CONTROL_INPUT_UNRESOLVED,
    DFU_OSK_CONTROL_INPUT_CALL_ENTERED,
    DFU_OSK_CONTROL_INPUT_CALL_RETURNED,
    DFU_OSK_CONTROL_INPUT_EXCEPTION,
};

enum {
    DFU_OSK_SELECTION_NOT_USED = 0,
    DFU_OSK_SELECTION_NOT_CALLED,
    DFU_OSK_SELECTION_UNRESOLVED,
    DFU_OSK_SELECTION_CALL_ENTERED,
    DFU_OSK_SELECTION_CALL_RETURNED,
    DFU_OSK_SELECTION_EXCEPTION,
};

static int osk_focus_diag_enabled(void)
{
    const char *setting = getenv("DFU_OSK_FOCUS_DIAGNOSTICS");

    return setting && strcmp(setting, "1") == 0 && dfu_diag_is_active();
}

static void osk_focus_note(dfu_osk *state, uint32_t bit,
                           const char *stage, const char *result)
{
    char detail[192];

    if (!state || !stage || !result || !osk_focus_diag_enabled() ||
        (state->focus_diag_seen & bit) != 0u)
        return;
    state->focus_diag_seen |= bit;
    (void)snprintf(detail, sizeof(detail), "stage=%s %s", stage, result);
    dfu_diag_emit("osk-focus", detail);
}

static int osk_modal_diag_enabled(void)
{
    const char *setting = getenv("DFU_OSK_MODAL_INPUT_DIAGNOSTICS");

    return setting && strcmp(setting, "1") == 0 && dfu_diag_is_active();
}

static int osk_owner_diag_enabled(void)
{
    /* The existing bounded modal switch arms this related owner-side trace as
     * well, keeping one physical transaction barrier for the complete A tap. */
    return osk_modal_diag_enabled();
}

static const char *osk_modal_button_name(int button)
{
    static const char *const names[DFU_OSK_BUTTON_COUNT] = {
        "A", "B", "X", "Y", "L1", "R1", "BACK", "START",
        "L3", "R3", "UP", "DOWN", "LEFT", "RIGHT", "L2", "R2",
    };

    if (button < 0 || button >= DFU_OSK_BUTTON_COUNT)
        return "NONE";
    return names[button];
}

static const char *osk_modal_action_name(int action)
{
    switch (action) {
    case DFU_OSK_ACTION_CHARACTER:
        return "CHARACTER";
    case DFU_OSK_ACTION_BACKSPACE:
        return "BACKSPACE";
    case DFU_OSK_ACTION_SPACE:
        return "SPACE";
    case DFU_OSK_ACTION_DONE:
        return "DONE";
    case DFU_OSK_ACTION_SHIFT:
        return "SHIFT";
    case DFU_OSK_ACTION_CURSOR_LEFT:
        return "CURSOR_LEFT";
    case DFU_OSK_ACTION_CURSOR_RIGHT:
        return "CURSOR_RIGHT";
    case DFU_OSK_MODAL_ACTION_NAVIGATE:
        return "NAVIGATE";
    case DFU_OSK_MODAL_ACTION_RELEASE_FENCED:
        return "RELEASE_FENCED";
    case DFU_OSK_MODAL_ACTION_NONE:
    default:
        return "NONE";
    }
}

static const char *osk_modal_native_input_name(int status)
{
    switch (status) {
    case DFU_OSK_MODAL_NATIVE_INPUT_NOT_CALLED:
        return "NOT_CALLED";
    case DFU_OSK_MODAL_NATIVE_INPUT_UNRESOLVED:
        return "UNRESOLVED";
    case DFU_OSK_MODAL_NATIVE_INPUT_CALLED_RETURNED:
        return "CALLED_RETURNED";
    case DFU_OSK_MODAL_NATIVE_INPUT_NOT_USED:
    default:
        return "NOT_USED";
    }
}

static const char *osk_owner_input_name(int status)
{
    switch (status) {
    case DFU_OSK_OWNER_INPUT_NOT_CALLED:
        return "NOT_CALLED";
    case DFU_OSK_OWNER_INPUT_UNRESOLVED:
        return "UNRESOLVED";
    case DFU_OSK_OWNER_INPUT_CALLED_RETURNED:
        return "CALLED_RETURNED";
    case DFU_OSK_OWNER_INPUT_EXCEPTION:
        return "EXCEPTION";
    case DFU_OSK_OWNER_INPUT_NOT_USED:
    default:
        return "NOT_USED";
    }
}

static const char *osk_control_input_name(int status)
{
    switch (status) {
    case DFU_OSK_CONTROL_INPUT_NOT_CALLED:
        return "NOT_CALLED";
    case DFU_OSK_CONTROL_INPUT_UNRESOLVED:
        return "UNRESOLVED";
    case DFU_OSK_CONTROL_INPUT_CALL_ENTERED:
        return "CALL_ENTERED";
    case DFU_OSK_CONTROL_INPUT_CALL_RETURNED:
        return "CALL_RETURNED";
    case DFU_OSK_CONTROL_INPUT_EXCEPTION:
        return "EXCEPTION";
    case DFU_OSK_CONTROL_INPUT_NOT_USED:
    default:
        return "NOT_USED";
    }
}

static const char *osk_selection_name(int status)
{
    switch (status) {
    case DFU_OSK_SELECTION_NOT_CALLED:
        return "NOT_CALLED";
    case DFU_OSK_SELECTION_UNRESOLVED:
        return "UNRESOLVED";
    case DFU_OSK_SELECTION_CALL_ENTERED:
        return "CALL_ENTERED";
    case DFU_OSK_SELECTION_CALL_RETURNED:
        return "CALL_RETURNED";
    case DFU_OSK_SELECTION_EXCEPTION:
        return "EXCEPTION";
    case DFU_OSK_SELECTION_NOT_USED:
    default:
        return "NOT_USED";
    }
}

static void osk_modal_diag_reset_event(dfu_osk *state)
{
    if (!state)
        return;
    state->modal_diag_action = DFU_OSK_MODAL_ACTION_NONE;
    state->modal_diag_inject_char = -1;
    state->modal_diag_inject_key = -1;
    state->modal_diag_native_input = -1;
    state->modal_diag_owner_input = -1;
    state->modal_diag_control_input = -1;
    state->modal_diag_selection = -1;
    state->modal_diag_owner_keycode = -1;
    state->modal_diag_expected_cursor = 0;
}

static void osk_owner_diag_clear_pending(dfu_osk *state)
{
    if (!state)
        return;
    state->owner_diag_pending = 0;
    state->owner_diag_sample_count = 0;
    state->owner_diag_previous_length = 0;
    state->owner_diag_previous_cursor = 0;
    state->owner_diag_previous_hash = 0;
    state->owner_diag_expected_length = 0;
    state->owner_diag_expected_cursor = 0;
    state->owner_diag_expected_hash = 0;
    state->owner_diag_last_length = 0;
    state->owner_diag_last_hash = 0;
    state->owner_diag_last_observed = 0;
}

static void osk_modal_diag_emit(dfu_osk *state, int button,
                                const char *event, int consumed,
                                int gameplay_leak, const char *source)
{
    char inject_char[32];
    char inject_key[32];
    char owner_keycode[32];
    const char *repeat_timer;
    char detail[512];

    if (!state || !event || !osk_modal_diag_enabled() ||
        state->modal_diag_count >= DFU_OSK_MODAL_DIAG_MAX_EVENTS)
        return;
    if (state->modal_diag_inject_char >= 0)
        (void)snprintf(inject_char, sizeof(inject_char), "%d",
                       state->modal_diag_inject_char);
    else
        (void)snprintf(inject_char, sizeof(inject_char), "NONE");
    if (state->modal_diag_inject_key >= 0)
        (void)snprintf(inject_key, sizeof(inject_key), "%d",
                       state->modal_diag_inject_key);
    else
        (void)snprintf(inject_key, sizeof(inject_key), "NONE");
    if (state->modal_diag_owner_keycode >= 0)
        (void)snprintf(owner_keycode, sizeof(owner_keycode), "%d",
                       state->modal_diag_owner_keycode);
    else
        (void)snprintf(owner_keycode, sizeof(owner_keycode), "NONE");
    repeat_timer = state->model.visible && state->model.held_button >= 0 &&
                           state->model.repeat_deadline_ns != 0
                       ? "ARMED"
                       : "CLEAR";
    ++state->modal_diag_count;
    ++state->modal_diag_sequence;
    (void)snprintf(
        detail, sizeof(detail),
        "seq=%" PRIu64 " source=%s OSK_PHYS_BUTTON=%s OSK_EVENT=%s "
        "OSK_MODAL_CONSUMED=%d OSK_ACTION=%s OSK_REPEAT_HELD=%s "
        "OSK_INJECT_CHAR=%s OSK_INJECT_KEY=%s OSK_GAMEPLAY_LEAK=%d "
        "OSK_REPEAT_TIMER=%s OSK_NATIVE_SET_INPUT_STRING=%s "
        "OSK_CONTROL_PATH=%s OSK_OWNER_KEYCODE=%s "
        "OSK_SELECTION_RESTORE=%s OSK_EXPECTED_CURSOR=%zu",
        state->modal_diag_sequence, source ? source : "UNKNOWN",
        osk_modal_button_name(button), event, consumed != 0,
        osk_modal_action_name(state->modal_diag_action),
        osk_modal_button_name(state->model.held_button), inject_char,
        inject_key, gameplay_leak != 0, repeat_timer,
        osk_modal_native_input_name(state->modal_diag_native_input),
        osk_control_input_name(state->modal_diag_control_input), owner_keycode,
        osk_selection_name(state->modal_diag_selection),
        state->modal_diag_expected_cursor);
    if (osk_owner_diag_enabled()) {
        size_t length = strlen(detail);
        (void)snprintf(detail + length, sizeof(detail) - length,
                       " OSK_OWNER_TEXT_PROPAGATION=%s",
                       osk_owner_input_name(state->modal_diag_owner_input));
    }
    dfu_diag_emit("osk-modal", detail);
}

static void osk_note(dfu_osk *state, int status, const char *detail)
{
    if (!state || state->last_status == status)
        return;
    state->last_status = status;
    if (dfu_diag_is_active())
        dfu_diag_emit("osk", detail ? detail : "state=unknown");
}

static void osk_console_diag(dfu_osk *state, const char *detail)
{
    if (!state || !detail || !dfu_diag_is_active() ||
        state->console_diag_count >= DFU_OSK_CONSOLE_DIAG_MAX_RECORDS)
        return;
    ++state->console_diag_count;
    dfu_diag_emit("osk-console", detail);
}

static void osk_console_scroll_diag(dfu_osk *state, const char *detail)
{
    if (!state || !detail || !dfu_diag_is_active() ||
        state->console_scroll_diag_count >= 64u)
        return;
    ++state->console_scroll_diag_count;
    dfu_diag_emit("console-scroll", detail);
}

static int osk_disabled_by_environment(void)
{
    const char *value = getenv("DFU_OSK");
    return value && strcmp(value, "0") == 0;
}

static void *osk_find_export(const nxloader_module *module, const char *name)
{
    uintptr_t address = 0;

    if (!module || !name ||
        nxloader_module_find_export(module, name, &address) != NXLOADER_OK)
        return NULL;
    return (void *)address;
}

static int osk_api_complete(const dfu_osk_managed_api *api)
{
    return api && api->domain_get && api->domain_assembly_open &&
           api->assembly_get_image && api->class_from_name &&
           api->class_get_field_from_name &&
           api->class_get_method_from_name && api->field_get_value &&
           api->field_static_get_value && api->field_get_offset &&
           api->runtime_invoke && api->object_get_class && api->object_unbox &&
           api->string_new && api->string_length && api->string_chars;
}

void dfu_osk_init(dfu_osk *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    dfu_osk_model_init(&state->model);
    osk_modal_diag_reset_event(state);
    state->last_status = -1;
}

nxloader_result dfu_osk_configure(dfu_osk *state,
                                  const nxloader_module *il2cpp)
{
    dfu_osk_managed_api api;

    if (!state)
        return NXLOADER_EINVAL;
    state->configured = 0;
    state->managed_contract_ready = 0;
    state->console_contract_ready = 0;
    state->console_scroll_contract_ready = 0;
    state->console_last_open = 0;
    state->console_activation_pending = 0;
    state->console_direct_input_pending = 0;
    state->target_kind = DFU_OSK_TARGET_NONE;
    state->input_message_box_session_owner = NULL;
    state->input_message_box_open_requested = 0;
    state->resolve_attempts = 0;
    state->console_resolve_attempts = 0;
    state->unavailable_reported = 0;
    state->ui_pointer_contract_ready = 0;
    state->ui_surface_contract_ready = 0;
    state->focus_diag_seen = 0;
    state->modal_diag_sequence = 0;
    state->modal_diag_count = 0;
    state->owner_diag_sequence = 0;
    state->owner_diag_count = 0;
    state->console_diag_count = 0;
    state->last_character_typed_method = NULL;
    state->last_key_code_method = NULL;
    state->on_key_press_method = NULL;
    state->input_message_box_class = NULL;
    state->input_message_box_textbox_field = NULL;
    state->input_message_box_return_method = NULL;
    state->manager_input_changed_method = NULL;
    state->set_cursor_position_method = NULL;
    state->numeric_getter = NULL;
    state->textbox_numeric = 0;
    state->cancel_preview[0] = '\0';
    state->cancel_preview_length = 0;
    state->cancel_preview_utf16_length = 0;
    state->cancel_cursor_position = 0;
    state->preview_cursor_position = 0;
    osk_owner_diag_clear_pending(state);
    osk_modal_diag_reset_event(state);
    state->image = NULL;
    state->input_manager_class = NULL;
    state->input_manager_instance_method = NULL;
    state->using_controller_method = NULL;
    state->mouse_position_method = NULL;
    state->window_count_method = NULL;
    state->window_set_focus_method = NULL;
    state->screen_class = NULL;
    state->screen_width_method = NULL;
    state->screen_height_method = NULL;
    state->core_image = NULL;
    state->ui_image = NULL;
    state->console_ui_class = NULL;
    state->event_system_class = NULL;
    state->input_field_class = NULL;
    state->button_class = NULL;
    state->component_class = NULL;
    state->game_object_class = NULL;
    state->game_object_find_method = NULL;
    state->unity_object_class = NULL;
    state->console_input_field_field = NULL;
    state->console_is_open_method = NULL;
    state->console_toggle_method = NULL;
    state->console_set_input_text_method = NULL;
    state->console_on_submit_method = NULL;
    state->event_current_method = NULL;
    state->event_selected_game_object_method = NULL;
    state->game_object_get_component_method = NULL;
    state->component_get_component_in_parent_method = NULL;
    state->input_activate_method = NULL;
    state->button_get_on_click_method = NULL;
    state->find_object_of_type_method = NULL;
    state->input_text_getter = NULL;
    state->input_character_limit_getter = NULL;
    state->input_caret_getter = NULL;
    state->input_caret_setter = NULL;
    state->input_selection_anchor_getter = NULL;
    state->input_selection_anchor_setter = NULL;
    state->input_selection_focus_getter = NULL;
    state->input_selection_focus_setter = NULL;
    state->input_field_type_object = NULL;
    state->console_ui_type_object = NULL;
    state->button_type_object = NULL;
    state->console_controller_class = NULL;
    state->console_controller_type_object = NULL;
    state->console_history_previous_method = NULL;
    state->console_history_next_method = NULL;
    state->console_history_contract_ready = 0;
    state->console_caret_left_method = NULL;
    state->console_caret_right_method = NULL;
    state->history_caret_pending = 0;
    state->console_history_diag_count = 0;
    state->console_scrollbar_field = NULL;
    state->console_output_text_field = NULL;
    state->console_output_area_field = NULL;
    state->scrollbar_value_getter = NULL;
    state->scrollbar_value_setter = NULL;
    state->scrollrect_vertical_getter = NULL;
    state->scrollrect_vertical_setter = NULL;
    state->scrollrect_content_getter = NULL;
    state->scrollrect_viewport_getter = NULL;
    state->console_ui = NULL;
    state->console_controller = NULL;
    state->console_input_field = NULL;
    state->console_scroll_owner = NULL;
    state->console_scrollbar = NULL;
    state->console_output_text = NULL;
    state->console_output_area = NULL;
    state->console_scroll_axis_y = 0.0f;
    state->console_scroll_last_ns = 0;
    state->console_scroll_value = 0.0f;
    state->console_scroll_value_valid = 0;
    state->console_scroll_value_needs_read = 0;
    state->console_scroll_diag_count = 0;
    state->console_scroll_readback_count = 0;
    state->console_scroll_diag_raw_valid = 0;
    state->console_scroll_diag_last_raw = 0;
    state->console_dismissed_input = NULL;
    state->console_osk_dismissed = 0;
    state->console_reopen_osk_pending = 0;
    state->console_release_fence_mask = 0;
    memset(&state->api, 0, sizeof(state->api));
    if (osk_disabled_by_environment()) {
        osk_note(state, DFU_OSK_STATUS_DISABLED,
                 "state=disabled environment=DFU_OSK:0");
        return NXLOADER_OK;
    }

    memset(&api, 0, sizeof(api));
    api.domain_get = (dfu_osk_domain_get_fn)osk_find_export(
        il2cpp, "il2cpp_domain_get");
    api.domain_assembly_open = (dfu_osk_domain_assembly_open_fn)osk_find_export(
        il2cpp, "il2cpp_domain_assembly_open");
    api.assembly_get_image = (dfu_osk_assembly_get_image_fn)osk_find_export(
        il2cpp, "il2cpp_assembly_get_image");
    api.class_from_name = (dfu_osk_class_from_name_fn)osk_find_export(
        il2cpp, "il2cpp_class_from_name");
    api.class_get_parent = (dfu_osk_class_get_parent_fn)osk_find_export(
        il2cpp, "il2cpp_class_get_parent");
    api.class_get_type = (dfu_osk_class_get_type_fn)osk_find_export(
        il2cpp, "il2cpp_class_get_type");
    api.type_get_object = (dfu_osk_type_get_object_fn)osk_find_export(
        il2cpp, "il2cpp_type_get_object");
    api.class_get_field_from_name =
        (dfu_osk_class_get_field_from_name_fn)osk_find_export(
            il2cpp, "il2cpp_class_get_field_from_name");
    api.class_get_method_from_name =
        (dfu_osk_class_get_method_from_name_fn)osk_find_export(
            il2cpp, "il2cpp_class_get_method_from_name");
    api.field_get_value = (dfu_osk_field_get_value_fn)osk_find_export(
        il2cpp, "il2cpp_field_get_value");
    api.field_static_get_value =
        (dfu_osk_field_static_get_value_fn)osk_find_export(
            il2cpp, "il2cpp_field_static_get_value");
    api.field_static_set_value =
        (dfu_osk_field_static_set_value_fn)osk_find_export(
            il2cpp, "il2cpp_field_static_set_value");
    api.field_get_offset = (dfu_osk_field_get_offset_fn)osk_find_export(
        il2cpp, "il2cpp_field_get_offset");
    api.runtime_invoke = (dfu_osk_runtime_invoke_fn)osk_find_export(
        il2cpp, "il2cpp_runtime_invoke");
    api.object_get_class = (dfu_osk_object_get_class_fn)osk_find_export(
        il2cpp, "il2cpp_object_get_class");
    api.object_unbox = (dfu_osk_object_unbox_fn)osk_find_export(
        il2cpp, "il2cpp_object_unbox");
    api.string_new = (dfu_osk_string_new_fn)osk_find_export(
        il2cpp, "il2cpp_string_new");
    api.string_length = (dfu_osk_string_length_fn)osk_find_export(
        il2cpp, "il2cpp_string_length");
    api.string_chars = (dfu_osk_string_chars_fn)osk_find_export(
        il2cpp, "il2cpp_string_chars");
    if (!osk_api_complete(&api)) {
        osk_note(state, DFU_OSK_STATUS_UNAVAILABLE,
                 "state=unavailable required-il2cpp-export-missing");
        state->unavailable_reported = 1;
        return NXLOADER_EUNRESOLVED;
    }
    state->api = api;
    state->configured = 1;
    osk_note(state, DFU_OSK_STATUS_READY,
             "state=ready chain=Assembly-CSharp/TouchscreenKeyboardManager/TextBox");
    return NXLOADER_OK;
}

void dfu_osk_set_input_target(dfu_osk *state, void *env, void *player)
{
    if (!state)
        return;
    state->env = env;
    state->player = player;
    state->native_set_input_string = NULL;
    state->native_set_input_selection = NULL;
    state->native_inject_event = NULL;
    osk_owner_diag_clear_pending(state);
}

void dfu_osk_begin_cursor_activation(dfu_osk *state, int pointer_mode)
{
    int console_open;

    if (!state)
        return;
    /* The native model is opened on the following managed-render sync, so
     * fence the physical A release now.  The owner ConsoleUI is a controller
     * target in both pointer and gamepad policy modes; pointer mode only
     * changes whether the parallel Unity MotionEvent path is dispatched. */
    console_open = state->configured
                       ? dfu_osk_get_console_open_state(state)
                       : 0;
    if (console_open == 1) {
        state->console_activation_pending = 1;
        state->console_dismissed_input = NULL;
        state->console_osk_dismissed = 0;
        state->console_reopen_osk_pending = 0;
        state->console_release_fence_mask |=
            UINT32_C(1) << DFU_OSK_BUTTON_A;
        state->suppressed_release_mask |= UINT32_C(1) << DFU_OSK_BUTTON_A;
    }
    if (!osk_focus_diag_enabled())
        return;
    /* A new physical A press is the operator's bounded probe boundary. */
    state->focus_diag_seen = 0;
    if (pointer_mode)
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_CURSOR_POINTER,
                       "cursor-click", "route=pointer");
    else
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_CURSOR_GAMEPAD,
                       "cursor-click", "route=gamepad result=not-dispatched");
}

int dfu_osk_console_activation_pending(const dfu_osk *state)
{
    return state && state->console_activation_pending != 0;
}

void dfu_osk_note_cursor_dispatch(dfu_osk *state, int action, int dispatched)
{
    if (!state || action != 0 || !osk_focus_diag_enabled())
        return;
    if (dispatched)
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_CURSOR_DISPATCHED,
                       "cursor-click", "result=dispatched");
    else
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_CURSOR_NOT_DISPATCHED,
                       "cursor-click", "result=not-dispatched");
}

static void *osk_invoke(dfu_osk *state, void *method, void *object,
                        int *ok)
{
    void *exception = NULL;
    void *result;

    if (ok)
        *ok = 0;
    if (!state || !method || !state->api.runtime_invoke)
        return NULL;
    result = state->api.runtime_invoke(method, object, NULL, &exception);
    if (exception)
        return NULL;
    if (ok)
        *ok = 1;
    return result;
}

static int osk_invoke_void(dfu_osk *state, void *method, void *object)
{
    int ok = 0;
    (void)osk_invoke(state, method, object, &ok);
    return ok;
}

static int osk_invoke_one_void(dfu_osk *state, void *method, void *object,
                               void *argument)
{
    void *parameters[1];
    void *exception = NULL;

    if (!state || !method || !state->api.runtime_invoke)
        return 0;
    parameters[0] = argument;
    (void)state->api.runtime_invoke(method, object, parameters, &exception);
    return exception == NULL;
}

/* DaggerfallGuildServiceDonation inherits the standard input-message-box
 * completion boundary.  The owner class must therefore be accepted by its
 * actual managed hierarchy, while unrelated windows remain fail-closed. */
static int osk_class_is_or_derived_from(dfu_osk *state, void *klass,
                                        void *base_class)
{
    unsigned depth;

    if (!state || !klass || !base_class)
        return 0;
    for (depth = 0; depth < 64u && klass; ++depth) {
        if (klass == base_class)
            return 1;
        if (!state->api.class_get_parent)
            return 0;
        klass = state->api.class_get_parent(klass);
    }
    return 0;
}

static void *osk_invoke_one(dfu_osk *state, void *method, void *object,
                            void *argument, int *ok)
{
    void *parameters[1];
    void *exception = NULL;
    void *result;

    if (ok)
        *ok = 0;
    if (!state || !method || !state->api.runtime_invoke)
        return NULL;
    parameters[0] = argument;
    result = state->api.runtime_invoke(method, object, parameters, &exception);
    if (exception)
        return NULL;
    if (ok)
        *ok = 1;
    return result;
}

static int osk_resolve_managed_contract(dfu_osk *state)
{
    static const char assembly_name[] = "Assembly-CSharp";
    static const char game_namespace[] = "DaggerfallWorkshop.Game";
    static const char ui_namespace[] = "DaggerfallWorkshop.Game.UserInterface";
    static const char window_namespace[] =
        "DaggerfallWorkshop.Game.UserInterfaceWindows";
    void *domain;
    void *assembly;
    void *manager_instance;
    void *manager_active;
    void *manager_toggle_on;
    void *manager_toggle_off;
    void *manager_input_changed;
    void *current_textbox;
    void *textbox_text;
    void *textbox_max;
    void *textbox_numeric;
    void *textbox_cursor;
    void *textbox_set_cursor_position;
    void *dfu_instance;
    void *dfu_ui_manager;
    void *top_window;
    void *focus_control;
    void *window_set_focus;
    void *last_character_typed;
    void *last_key_code;
    void *on_key_press;
    void *input_message_box_class;
    void *input_message_box_textbox_field;
    void *input_message_box_return;
    void *input_manager_class;
    void *input_manager_instance;
    void *using_controller;
    void *mouse_position;
    void *window_count;
    void *screen_class;
    void *screen_width;
    void *screen_height;
    uint32_t cursor_offset;

    if (!state || !state->configured)
        return 0;
    if (state->managed_contract_ready)
        return 1;
    if (state->resolve_attempts >= DFU_OSK_MAX_RESOLVE_ATTEMPTS) {
        state->unavailable_reported = 1;
        osk_note(state, DFU_OSK_STATUS_UNAVAILABLE,
                 "state=unavailable managed-text-boundary-not-observed");
        return 0;
    }
    ++state->resolve_attempts;
    domain = state->api.domain_get();
    if (!domain) {
        osk_note(state, DFU_OSK_STATUS_WAITING,
                 "state=waiting il2cpp-domain");
        return 0;
    }
    assembly = state->api.domain_assembly_open(domain, assembly_name);
    if (!assembly) {
        osk_note(state, DFU_OSK_STATUS_WAITING,
                 "state=waiting assembly=Assembly-CSharp");
        return 0;
    }
    state->image = state->api.assembly_get_image(assembly);
    if (!state->image) {
        osk_note(state, DFU_OSK_STATUS_WAITING,
                 "state=waiting assembly-image");
        return 0;
    }
    state->manager_class = state->api.class_from_name(
        state->image, game_namespace, "TouchscreenKeyboardManager");
    state->textbox_class = state->api.class_from_name(
        state->image, ui_namespace, "TextBox");
    input_message_box_class = state->api.class_from_name(
        state->image, window_namespace, "DaggerfallInputMessageBox");
    state->dfu_class = state->api.class_from_name(
        state->image, game_namespace, "DaggerfallUI");
    state->ui_manager_class = state->api.class_from_name(
        state->image, ui_namespace, "UserInterfaceManager");
    state->window_class = state->api.class_from_name(
        state->image, ui_namespace, "UserInterfaceWindow");
    if (!state->manager_class || !state->textbox_class || !state->dfu_class ||
        !state->ui_manager_class || !state->window_class) {
        osk_note(state, DFU_OSK_STATUS_WAITING,
                 "state=waiting Assembly-CSharp text classes");
        return 0;
    }

    manager_instance = state->api.class_get_method_from_name(
        state->manager_class, "get_Instance", 0);
    manager_active = state->api.class_get_method_from_name(
        state->manager_class, "get_IsKeyboardActive", 0);
    manager_toggle_on = state->api.class_get_method_from_name(
        state->manager_class, "ToggleKeyboardOn", 1);
    manager_toggle_off = state->api.class_get_method_from_name(
        state->manager_class, "ToggleKeyboardOff", 0);
    manager_input_changed = state->api.class_get_method_from_name(
        state->manager_class, "OnDummyInputFieldChanged", 1);
    current_textbox = state->api.class_get_field_from_name(
        state->manager_class, "currentTextbox");
    textbox_text = state->api.class_get_method_from_name(
        state->textbox_class, "get_Text", 0);
    textbox_max = state->api.class_get_method_from_name(
        state->textbox_class, "get_MaxCharacters", 0);
    textbox_numeric = state->api.class_get_method_from_name(
        state->textbox_class, "get_Numeric", 0);
    state->readonly_getter = state->api.class_get_method_from_name(
        state->textbox_class, "get_ReadOnly", 0);
    textbox_cursor = state->api.class_get_field_from_name(
        state->textbox_class, "cursorPosition");
    textbox_set_cursor_position = state->api.class_get_method_from_name(
        state->textbox_class, "SetCursorPosition", 1);
    dfu_instance = state->api.class_get_field_from_name(state->dfu_class,
                                                        "instance");
    dfu_ui_manager = state->api.class_get_field_from_name(
        state->dfu_class, "uiManager");
    top_window = state->api.class_get_method_from_name(
        state->ui_manager_class, "get_TopWindow", 0);
    focus_control = state->api.class_get_method_from_name(
        state->window_class, "get_FocusControl", 0);
    window_set_focus = state->api.class_get_method_from_name(
        state->window_class, "SetFocus", 1);
    on_key_press = state->api.class_get_method_from_name(
        state->dfu_class, "OnKeyPress", 2);
    input_message_box_return = input_message_box_class
        ? state->api.class_get_method_from_name(
              input_message_box_class, "ReturnPlayerInputEvent", 2)
        : NULL;
    input_message_box_textbox_field = input_message_box_class
        ? state->api.class_get_field_from_name(input_message_box_class, "textBox")
        : NULL;
    if (!manager_instance || !manager_active || !manager_toggle_on ||
        !manager_toggle_off || !manager_input_changed ||
        !textbox_set_cursor_position || !current_textbox ||
        !on_key_press || !state->api.string_new || !textbox_text ||
        !textbox_max || !textbox_cursor || !dfu_instance ||
        !dfu_ui_manager || !top_window || !focus_control) {
        state->unavailable_reported = 1;
        osk_note(state, DFU_OSK_STATUS_UNAVAILABLE,
                 "state=unavailable expected-managed-text-member-missing");
        return 0;
    }
    cursor_offset = state->api.field_get_offset(textbox_cursor);
    if (cursor_offset == UINT32_MAX || cursor_offset > UINT32_C(0x00100000)) {
        state->unavailable_reported = 1;
        osk_note(state, DFU_OSK_STATUS_UNAVAILABLE,
                 "state=unavailable TextBox.cursorPosition-offset");
        return 0;
    }
    state->dfu_instance_field = dfu_instance;
    state->dfu_ui_manager_field = dfu_ui_manager;
    state->top_window_method = top_window;
    state->focus_control_method = focus_control;
    state->window_set_focus_method = window_set_focus;
    last_character_typed = state->api.class_get_method_from_name(
        state->dfu_class, "get_LastCharacterTyped", 0);
    last_key_code = state->api.class_get_method_from_name(
        state->dfu_class, "get_LastKeyCode", 0);
    state->last_character_typed_method = last_character_typed;
    state->last_key_code_method = last_key_code;
    state->on_key_press_method = on_key_press;

    /* These members extend the proven text contract with the owner's
     * controller cursor and explicit non-HUD UI state.  They are optional:
     * if unavailable, A remains on the normal gameplay route. */
    input_manager_class = state->api.class_from_name(
        state->image, game_namespace, "InputManager");
    input_manager_instance = input_manager_class
                                 ? state->api.class_get_method_from_name(
                                       input_manager_class, "get_Instance", 0)
                                 : NULL;
    using_controller = input_manager_class
                           ? state->api.class_get_method_from_name(
                                 input_manager_class, "get_UsingController", 0)
                           : NULL;
    mouse_position = input_manager_class
                         ? state->api.class_get_method_from_name(
                               input_manager_class, "get_MousePosition", 0)
                         : NULL;
    window_count = state->api.class_get_method_from_name(
        state->ui_manager_class, "get_WindowCount", 0);
    screen_class = state->api.class_from_name(
        state->image, game_namespace, "AScreen");
    screen_width = screen_class
                      ? state->api.class_get_method_from_name(
                            screen_class, "get_width", 0)
                      : NULL;
    screen_height = screen_class
                       ? state->api.class_get_method_from_name(
                             screen_class, "get_height", 0)
                       : NULL;
    state->input_manager_class = input_manager_class;
    state->input_manager_instance_method = input_manager_instance;
    state->using_controller_method = using_controller;
    state->mouse_position_method = mouse_position;
    state->window_count_method = window_count;
    state->screen_class = screen_class;
    state->screen_width_method = screen_width;
    state->screen_height_method = screen_height;
    state->ui_pointer_contract_ready =
        input_manager_class && input_manager_instance && using_controller &&
        mouse_position && window_count;
    state->ui_surface_contract_ready =
        state->ui_pointer_contract_ready && screen_class && screen_width &&
        screen_height;
    state->instance_method = manager_instance;
    state->active_method = manager_active;
    state->toggle_on_method = manager_toggle_on;
    state->toggle_off_method = manager_toggle_off;
    state->manager_input_changed_method = manager_input_changed;
    state->set_cursor_position_method = textbox_set_cursor_position;
    state->current_textbox_field = current_textbox;
    state->text_getter = textbox_text;
    state->max_characters_getter = textbox_max;
    state->numeric_getter = textbox_numeric;
    state->input_message_box_class = input_message_box_class;
    state->input_message_box_textbox_field = input_message_box_textbox_field;
    state->input_message_box_return_method = input_message_box_return;
    state->cursor_position_offset = cursor_offset;
    state->cursor_position_offset_valid = 1;
    state->managed_contract_ready = 1;
    osk_note(state, DFU_OSK_STATUS_READY,
             "state=ready managed-focus=TouchscreenKeyboardManager.currentTextbox");
    return 1;
}

/* The Unity Console addon deliberately uses UnityEngine.UI.InputField rather
 * than DFU's UserInterface.TextBox.  Resolve that owner boundary lazily so a
 * missing optional Unity UI assembly cannot disable the already-qualified DFU
 * TextBox keyboard path. */
static int osk_resolve_console_contract(dfu_osk *state)
{
    static const char ui_assembly_name[] = "UnityEngine.UI";
    static const char core_assembly_name[] = "UnityEngine.CoreModule";
    static const char event_namespace[] = "UnityEngine.EventSystems";
    static const char input_namespace[] = "UnityEngine.UI";
    static const char unity_namespace[] = "UnityEngine";
    static const char console_namespace[] = "Wenzil.Console";
    void *domain;
    void *ui_assembly;
    void *core_assembly;
    const void *ui_image;
    const void *core_image;
    void *console_ui_class;
    void *event_system_class;
    void *input_field_class;
    void *button_class;
    void *scrollbar_class;
    void *scrollrect_class;
    void *component_class;
    void *game_object_class;
    void *console_input_field_field;
    void *console_is_open;
    void *console_set_input_text;
    void *console_on_submit;
    void *event_current;
    void *event_selected_game_object;
    void *game_object_get_component;
    void *game_object_find;
    void *component_get_component_in_parent;
    void *input_activate;
    void *button_get_on_click;
    void *console_toggle;
    void *unity_object_class;
    void *find_object_of_type;
    void *input_text;
    void *input_character_limit;
    void *input_caret;
    void *input_caret_setter;
    void *input_selection_anchor;
    void *input_selection_anchor_setter;
    void *input_selection_focus;
    void *input_selection_focus_setter;
    void *console_scrollbar_field;
    void *console_output_text_field;
    void *console_output_area_field;
    void *scrollbar_value_getter;
    void *scrollbar_value_setter;
    void *scrollrect_vertical_getter;
    void *scrollrect_vertical_setter;
    void *scrollrect_content_getter;
    void *scrollrect_viewport_getter;
    const void *input_type;
    const void *console_type;
    const void *controller_type;
    const void *button_type = NULL;
    void *console_controller_class;
    void *console_history_previous;
    void *console_history_next;
    void *console_caret_left;
    void *console_caret_right;

    if (!state || !state->configured || state->console_contract_ready)
        return state && state->console_contract_ready;
    if (state->console_resolve_attempts >= DFU_OSK_MAX_RESOLVE_ATTEMPTS ||
        !state->api.domain_get || !state->api.domain_assembly_open ||
        !state->api.assembly_get_image || !state->api.class_from_name ||
        !state->api.class_get_method_from_name ||
        !state->api.class_get_field_from_name ||
        !state->api.field_get_value || !state->api.runtime_invoke ||
        !state->api.object_unbox || !state->api.class_get_type ||
        !state->api.type_get_object)
        return 0;
    ++state->console_resolve_attempts;
    domain = state->api.domain_get();
    if (!domain)
        return 0;
    if (!state->image) {
        void *assembly = state->api.domain_assembly_open(domain,
                                                          "Assembly-CSharp");

        state->image = assembly ? state->api.assembly_get_image(assembly) : NULL;
    }
    if (!state->image)
        return 0;
    ui_assembly = state->api.domain_assembly_open(domain, ui_assembly_name);
    core_assembly = state->api.domain_assembly_open(domain, core_assembly_name);
    ui_image = ui_assembly ? state->api.assembly_get_image(ui_assembly) : NULL;
    core_image = core_assembly ? state->api.assembly_get_image(core_assembly)
                               : NULL;
    if (!ui_image || !core_image)
        return 0;
    console_ui_class = state->api.class_from_name(
        state->image, console_namespace, "ConsoleUI");
    console_controller_class = state->api.class_from_name(
        state->image, console_namespace, "ConsoleController");
    event_system_class = state->api.class_from_name(
        ui_image, event_namespace, "EventSystem");
    input_field_class = state->api.class_from_name(
        ui_image, input_namespace, "InputField");
    button_class = state->api.class_from_name(ui_image, input_namespace,
                                               "Button");
    scrollbar_class = state->api.class_from_name(ui_image, input_namespace,
                                                  "Scrollbar");
    scrollrect_class = state->api.class_from_name(ui_image, input_namespace,
                                                   "ScrollRect");
    component_class = state->api.class_from_name(
        core_image, unity_namespace, "Component");
    game_object_class = state->api.class_from_name(
        core_image, unity_namespace, "GameObject");
    unity_object_class = state->api.class_from_name(
        core_image, unity_namespace, "Object");
    if (!console_ui_class || !input_field_class || !game_object_class)
        return 0;
    console_input_field_field = state->api.class_get_field_from_name(
        console_ui_class, "inputField");
    console_is_open = state->api.class_get_method_from_name(
        console_ui_class, "get_isConsoleOpen", 0);
    console_set_input_text = state->api.class_get_method_from_name(
        console_ui_class, "SetInputText", 1);
    console_on_submit = state->api.class_get_method_from_name(
        console_ui_class, "OnSubmit", 1);
    console_toggle = state->api.class_get_method_from_name(
        console_ui_class, "ToggleConsole", 1);
    console_history_previous = console_controller_class
                                   ? state->api.class_get_method_from_name(
                                         console_controller_class,
                                         "PreviousCommandHistory", 1)
                                   : NULL;
    console_history_next = console_controller_class
                               ? state->api.class_get_method_from_name(
                                     console_controller_class,
                                     "NextCommandHistory", 1)
                               : NULL;
    console_caret_left = console_controller_class
                             ? state->api.class_get_method_from_name(
                                   console_controller_class,
                                   "MoveCaretLeft", 1)
                             : NULL;
    console_caret_right = console_controller_class
                              ? state->api.class_get_method_from_name(
                                    console_controller_class,
                                    "MoveCaretRight", 1)
                              : NULL;
    event_current = event_system_class
                        ? state->api.class_get_method_from_name(
                              event_system_class, "get_current", 0)
                        : NULL;
    event_selected_game_object = event_system_class
                                     ? state->api.class_get_method_from_name(
                                           event_system_class,
                                           "get_currentSelectedGameObject", 0)
                                     : NULL;
    game_object_get_component = state->api.class_get_method_from_name(
        game_object_class, "GetComponent", 1);
    game_object_find = state->api.class_get_method_from_name(
        game_object_class, "Find", 1);
    component_get_component_in_parent = component_class
                                           ? state->api.class_get_method_from_name(
                                                 component_class,
                                                 "GetComponentInParent", 1)
                                           : NULL;
    input_activate = state->api.class_get_method_from_name(
        input_field_class, "ActivateInputField", 0);
    button_get_on_click = button_class
                             ? state->api.class_get_method_from_name(
                                   button_class, "get_onClick", 0)
                             : NULL;
    find_object_of_type = unity_object_class
                              ? state->api.class_get_method_from_name(
                                    unity_object_class, "FindObjectOfType", 1)
                              : NULL;
    input_text = state->api.class_get_method_from_name(input_field_class,
                                                       "get_text", 0);
    input_character_limit = state->api.class_get_method_from_name(
        input_field_class, "get_characterLimit", 0);
    input_caret = state->api.class_get_method_from_name(input_field_class,
                                                       "get_caretPosition", 0);
    input_caret_setter = state->api.class_get_method_from_name(
        input_field_class, "set_caretPosition", 1);
    input_selection_anchor = state->api.class_get_method_from_name(
        input_field_class, "get_selectionAnchorPosition", 0);
    input_selection_anchor_setter = state->api.class_get_method_from_name(
        input_field_class, "set_selectionAnchorPosition", 1);
    input_selection_focus = state->api.class_get_method_from_name(
        input_field_class, "get_selectionFocusPosition", 0);
    input_selection_focus_setter = state->api.class_get_method_from_name(
        input_field_class, "set_selectionFocusPosition", 1);
    console_scrollbar_field = state->api.class_get_field_from_name(
        console_ui_class, "scrollbar");
    console_output_text_field = state->api.class_get_field_from_name(
        console_ui_class, "outputText");
    console_output_area_field = state->api.class_get_field_from_name(
        console_ui_class, "outputArea");
    scrollbar_value_getter = scrollbar_class
                                ? state->api.class_get_method_from_name(
                                      scrollbar_class, "get_value", 0)
                                : NULL;
    scrollbar_value_setter = scrollbar_class
                                ? state->api.class_get_method_from_name(
                                      scrollbar_class, "set_value", 1)
                                : NULL;
    scrollrect_vertical_getter = scrollrect_class
                                    ? state->api.class_get_method_from_name(
                                          scrollrect_class,
                                          "get_verticalNormalizedPosition", 0)
                                    : NULL;
    scrollrect_vertical_setter = scrollrect_class
                                    ? state->api.class_get_method_from_name(
                                          scrollrect_class,
                                          "set_verticalNormalizedPosition", 1)
                                    : NULL;
    scrollrect_content_getter = scrollrect_class
                                   ? state->api.class_get_method_from_name(
                                         scrollrect_class, "get_content", 0)
                                   : NULL;
    scrollrect_viewport_getter = scrollrect_class
                                    ? state->api.class_get_method_from_name(
                                          scrollrect_class, "get_viewport", 0)
                                    : NULL;
    if (!console_input_field_field || !console_is_open || !console_toggle ||
        !console_set_input_text || !console_on_submit ||
        !game_object_get_component || !game_object_find || !input_activate ||
        !input_text || !input_caret || !input_caret_setter ||
        !input_selection_anchor || !input_selection_anchor_setter ||
        !input_selection_focus || !input_selection_focus_setter)
        return 0;
    input_type = state->api.class_get_type(input_field_class);
    console_type = state->api.class_get_type(console_ui_class);
    controller_type = console_controller_class
                          ? state->api.class_get_type(console_controller_class)
                          : NULL;
    if (button_class)
        button_type = state->api.class_get_type(button_class);
    if (!input_type || !console_type)
        return 0;
    input_type = state->api.type_get_object(input_type);
    console_type = state->api.type_get_object(console_type);
    if (!input_type || !console_type)
        return 0;
    if (controller_type)
        controller_type = state->api.type_get_object(controller_type);
    if (button_type)
        button_type = state->api.type_get_object(button_type);

    state->core_image = core_image;
    state->ui_image = ui_image;
    state->console_ui_class = console_ui_class;
    state->event_system_class = event_system_class;
    state->input_field_class = input_field_class;
    state->component_class = component_class;
    state->game_object_class = game_object_class;
    state->button_class = button_class;
    state->unity_object_class = unity_object_class;
    state->console_input_field_field = console_input_field_field;
    state->console_is_open_method = console_is_open;
    state->console_toggle_method = console_toggle;
    state->console_set_input_text_method = console_set_input_text;
    state->console_on_submit_method = console_on_submit;
    state->event_current_method = event_current;
    state->event_selected_game_object_method = event_selected_game_object;
    state->game_object_get_component_method = game_object_get_component;
    state->component_get_component_in_parent_method =
        component_get_component_in_parent;
    state->game_object_find_method = game_object_find;
    state->input_activate_method = input_activate;
    state->button_get_on_click_method = button_get_on_click;
    state->find_object_of_type_method = find_object_of_type;
    state->input_text_getter = input_text;
    state->input_character_limit_getter = input_character_limit;
    state->input_caret_getter = input_caret;
    state->input_caret_setter = input_caret_setter;
    state->input_selection_anchor_getter = input_selection_anchor;
    state->input_selection_anchor_setter = input_selection_anchor_setter;
    state->input_selection_focus_getter = input_selection_focus;
    state->input_selection_focus_setter = input_selection_focus_setter;
    state->input_field_type_object = (void *)input_type;
    state->console_ui_type_object = (void *)console_type;
    state->button_type_object = (void *)button_type;
    state->console_controller_class = console_controller_class;
    state->console_controller_type_object = (void *)controller_type;
    state->console_history_previous_method = console_history_previous;
    state->console_history_next_method = console_history_next;
    state->console_caret_left_method = console_caret_left;
    state->console_caret_right_method = console_caret_right;
    state->console_history_contract_ready =
        console_history_previous && console_history_next && controller_type;
    state->console_scrollbar_field = console_scrollbar_field;
    state->console_output_text_field = console_output_text_field;
    state->console_output_area_field = console_output_area_field;
    state->scrollbar_value_getter = scrollbar_value_getter;
    state->scrollbar_value_setter = scrollbar_value_setter;
    state->scrollrect_vertical_getter = scrollrect_vertical_getter;
    state->scrollrect_vertical_setter = scrollrect_vertical_setter;
    state->scrollrect_content_getter = scrollrect_content_getter;
    state->scrollrect_viewport_getter = scrollrect_viewport_getter;
    state->console_scroll_contract_ready =
        console_scrollbar_field && scrollbar_value_getter &&
        scrollbar_value_setter;
    state->console_contract_ready = 1;
    if (dfu_diag_is_active()) {
        dfu_diag_emit("osk-console", "state=ready owner=ConsoleUI/InputField");
        dfu_diag_emit(
            "osk-console",
            state->console_scroll_contract_ready
                ? "state=scroll-ready owner=ConsoleUI.scrollbar.value"
                : "state=scroll-unavailable owner=ConsoleUI.scrollbar.value");
    }
    return 1;
}

static void *osk_find_console_ui_on_owner_game_object(dfu_osk *state)
{
    static const char console_game_object_name[] = "Console";
    void *name;
    void *game_object;
    void *console_ui;
    int ok;

    if (!state || !state->game_object_find_method ||
        !state->game_object_get_component_method ||
        !state->console_ui_type_object || !state->api.string_new)
        return NULL;
    /* The owner prefab and its own command helper identify the live root as
     * GameObject.Find("Console").  Prefer this exact boundary so the
     * disabled ConsoleUI component is still acquired from its active root. */
    name = state->api.string_new(console_game_object_name);
    if (!name)
        return NULL;
    game_object = osk_invoke_one(state, state->game_object_find_method, NULL,
                                 name, &ok);
    if (!ok || !game_object)
        return NULL;
    console_ui = osk_invoke_one(state, state->game_object_get_component_method,
                                game_object, state->console_ui_type_object,
                                &ok);
    if (!ok || !console_ui)
        return NULL;
    return console_ui;
}

static void *osk_find_live_console_ui(dfu_osk *state)
{
    void *console_ui;
    int ok;

    if (!state)
        return NULL;
    if (state->console_ui)
        return state->console_ui;
    console_ui = osk_find_console_ui_on_owner_game_object(state);
    if (console_ui) {
        state->console_ui = console_ui;
        osk_console_diag(state,
                         "state=instance-found source=GameObject.Find:Console");
        return console_ui;
    }
    if (!state->find_object_of_type_method ||
        !state->console_ui_type_object)
        return NULL;
    /* Compatibility fallback for builds where the owner root was renamed;
     * this still resolves the authentic managed type and never manufactures
     * a replacement ConsoleUI or InputField. */
    console_ui = osk_invoke_one(state, state->find_object_of_type_method, NULL,
                                state->console_ui_type_object, &ok);
    if (!ok || !console_ui)
        return NULL;
    state->console_ui = console_ui;
    osk_console_diag(state,
                     "state=instance-found source=Object.FindObjectOfType");
    return console_ui;
}

static int osk_read_console_open(dfu_osk *state, void *console_ui,
                                 int *is_open)
{
    void *value;
    void *unboxed;
    unsigned char open = 0;
    int ok;

    if (!state || !console_ui || !is_open || !state->console_is_open_method ||
        !state->api.object_unbox)
        return 0;
    value = osk_invoke(state, state->console_is_open_method, console_ui, &ok);
    unboxed = ok && value ? state->api.object_unbox(value) : NULL;
    if (!unboxed)
        return 0;
    memcpy(&open, unboxed, sizeof(open));
    *is_open = open != 0;
    return 1;
}

int dfu_osk_get_console_open_state(dfu_osk *state)
{
    void *console_ui;
    int is_open;

    if (!state || !state->configured || !osk_resolve_console_contract(state)) {
        osk_console_diag(state, "state=contract-unresolved");
        return -1;
    }
    console_ui = osk_find_live_console_ui(state);
    if (!console_ui) {
        osk_console_diag(state, "state=instance-unavailable");
        return -1;
    }
    if (!osk_read_console_open(state, console_ui, &is_open)) {
        osk_console_diag(state, "state=instance-state-read-failed");
        return -1;
    }
    state->console_last_open = is_open;
    osk_console_diag(state, is_open ? "state=instance-open value=open"
                                    : "state=instance-open value=closed");
    return is_open ? 1 : 0;
}

static void *osk_find_live_console_controller(dfu_osk *state)
{
    static const char console_game_object_name[] = "Console";
    void *name;
    void *game_object;
    void *controller;
    int ok;

    if (!state || !state->console_controller_type_object)
        return NULL;
    if (state->console_controller)
        return state->console_controller;
    if (state->game_object_find_method &&
        state->game_object_get_component_method && state->api.string_new) {
        name = state->api.string_new(console_game_object_name);
        if (name) {
            game_object = osk_invoke_one(state, state->game_object_find_method,
                                         NULL, name, &ok);
            if (ok && game_object) {
                controller = osk_invoke_one(
                    state, state->game_object_get_component_method, game_object,
                    state->console_controller_type_object, &ok);
                if (ok && controller) {
                    state->console_controller = controller;
                    return controller;
                }
            }
        }
    }
    if (!state->find_object_of_type_method)
        return NULL;
    controller = osk_invoke_one(state, state->find_object_of_type_method, NULL,
                                state->console_controller_type_object, &ok);
    if (ok && controller) {
        state->console_controller = controller;
        return controller;
    }
    return NULL;
}

int dfu_osk_console_history(dfu_osk *state, int previous)
{
    void *controller;
    void *method;
    void *argument;
    int ok;

    if (!state || !state->configured ||
        !osk_resolve_console_contract(state) ||
        !state->console_history_contract_ready || !state->api.string_new)
        return 0;
    controller = osk_find_live_console_controller(state);
    if (!controller)
        return 0;
    method = previous ? state->console_history_previous_method
                      : state->console_history_next_method;
    argument = state->api.string_new("");
    if (!method || !argument)
        return 0;
    ok = osk_invoke_one_void(state, method, controller, argument);
    if (ok) {
        /* A recalled command replaces the whole line; ask the next focus sync
         * to put the caret after the last character. */
        state->history_caret_pending = 1;
    }
    if (dfu_diag_is_active() && state->console_history_diag_count < 32u) {
        ++state->console_history_diag_count;
        osk_console_diag(
            state,
            ok ? (previous ? "history=PREVIOUS result=owner-invoked"
                           : "history=NEXT result=owner-invoked")
               : (previous ? "history=PREVIOUS result=owner-invoke-failed"
                           : "history=NEXT result=owner-invoke-failed"));
    }
    return ok;
}

int dfu_osk_console_caret(dfu_osk *state, int direction)
{
    void *controller;
    void *method;
    void *argument;
    int ok;

    if (!state || !state->configured ||
        !osk_resolve_console_contract(state) ||
        !state->console_history_contract_ready || !state->api.string_new)
        return 0;
    controller = osk_find_live_console_controller(state);
    if (!controller)
        return 0;
    method = direction < 0 ? state->console_caret_left_method
                           : state->console_caret_right_method;
    argument = state->api.string_new("");
    if (!method || !argument)
        return 0;
    ok = osk_invoke_one_void(state, method, controller, argument);
    if (dfu_diag_is_active() && state->console_history_diag_count < 32u) {
        ++state->console_history_diag_count;
        osk_console_diag(
            state,
            ok ? (direction < 0 ? "caret=LEFT result=owner-invoked"
                                : "caret=RIGHT result=owner-invoked")
               : (direction < 0 ? "caret=LEFT result=owner-invoke-failed"
                                : "caret=RIGHT result=owner-invoke-failed"));
    }
    return ok;
}

static int osk_read_ui_pointer(dfu_osk *state, float *x, float *y,
                               int *surface_width, int *surface_height,
                               int require_surface)
{
    typedef struct osk_vector3 {
        float x;
        float y;
        float z;
    } osk_vector3;
    void *dfu_instance = NULL;
    void *ui_manager = NULL;
    void *top_window;
    void *input_manager;
    void *using_value;
    void *using_unboxed;
    void *window_count_value;
    void *window_count_unboxed;
    void *mouse_value;
    void *mouse_unboxed;
    void *surface_width_value;
    void *surface_width_unboxed;
    void *surface_height_value;
    void *surface_height_unboxed;
    osk_vector3 position;
    unsigned char using_controller;
    int32_t window_count;
    int32_t width;
    int32_t height;
    int ok;

    if (!state || !x || !y || !state->configured ||
        !osk_resolve_managed_contract(state) ||
        !state->ui_pointer_contract_ready ||
        !state->api.object_unbox || !state->api.field_static_get_value ||
        !state->api.field_get_value ||
        (require_surface && !state->ui_surface_contract_ready))
        return 0;

    input_manager = osk_invoke(state, state->input_manager_instance_method,
                               NULL, &ok);
    if (!ok || !input_manager)
        return 0;
    using_value = osk_invoke(state, state->using_controller_method,
                             input_manager, &ok);
    if (!ok || !using_value)
        return 0;
    using_unboxed = state->api.object_unbox(using_value);
    if (!using_unboxed)
        return 0;
    memcpy(&using_controller, using_unboxed, sizeof(using_controller));
    if (!using_controller)
        return 0;

    state->api.field_static_get_value(state->dfu_instance_field,
                                      &dfu_instance);
    if (!dfu_instance)
        return 0;
    state->api.field_get_value(dfu_instance, state->dfu_ui_manager_field,
                               &ui_manager);
    if (!ui_manager)
        return 0;
    top_window = osk_invoke(state, state->top_window_method, ui_manager, &ok);
    if (!ok || !top_window)
        return 0;
    window_count_value = osk_invoke(state, state->window_count_method,
                                    ui_manager, &ok);
    if (!ok || !window_count_value)
        return 0;
    window_count_unboxed = state->api.object_unbox(window_count_value);
    if (!window_count_unboxed)
        return 0;
    memcpy(&window_count, window_count_unboxed, sizeof(window_count));
    if (window_count <= 0)
        return 0;

    if (require_surface) {
        surface_width_value = osk_invoke(
            state, state->screen_width_method, NULL, &ok);
        if (!ok || !surface_width_value)
            return 0;
        surface_width_unboxed = state->api.object_unbox(surface_width_value);
        if (!surface_width_unboxed)
            return 0;
        memcpy(&width, surface_width_unboxed, sizeof(width));

        surface_height_value = osk_invoke(
            state, state->screen_height_method, NULL, &ok);
        if (!ok || !surface_height_value)
            return 0;
        surface_height_unboxed = state->api.object_unbox(surface_height_value);
        if (!surface_height_unboxed)
            return 0;
        memcpy(&height, surface_height_unboxed, sizeof(height));
        if (width <= 0 || height <= 0 || width > 16384 || height > 16384)
            return 0;
    }

    mouse_value = osk_invoke(state, state->mouse_position_method,
                             input_manager, &ok);
    if (!ok || !mouse_value)
        return 0;
    mouse_unboxed = state->api.object_unbox(mouse_value);
    if (!mouse_unboxed)
        return 0;
    memcpy(&position, mouse_unboxed, sizeof(position));
    if (!isfinite(position.x) || !isfinite(position.y))
        return 0;
    *x = position.x;
    *y = position.y;
    if (surface_width)
        *surface_width = require_surface ? width : 0;
    if (surface_height)
        *surface_height = require_surface ? height : 0;
    return 1;
}

static int osk_read_ui_surface(dfu_osk *state, int *surface_width,
                               int *surface_height)
{
    void *surface_width_value;
    void *surface_width_unboxed;
    void *surface_height_value;
    void *surface_height_unboxed;
    int32_t width;
    int32_t height;
    int ok;

    if (!state || !surface_width || !surface_height || !state->configured ||
        !osk_resolve_managed_contract(state) ||
        !state->ui_surface_contract_ready || !state->api.object_unbox)
        return 0;
    surface_width_value = osk_invoke(state, state->screen_width_method, NULL,
                                     &ok);
    if (!ok || !surface_width_value)
        return 0;
    surface_width_unboxed = state->api.object_unbox(surface_width_value);
    if (!surface_width_unboxed)
        return 0;
    memcpy(&width, surface_width_unboxed, sizeof(width));
    surface_height_value = osk_invoke(state, state->screen_height_method, NULL,
                                      &ok);
    if (!ok || !surface_height_value)
        return 0;
    surface_height_unboxed = state->api.object_unbox(surface_height_value);
    if (!surface_height_unboxed)
        return 0;
    memcpy(&height, surface_height_unboxed, sizeof(height));
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384)
        return 0;
    *surface_width = width;
    *surface_height = height;
    return 1;
}

int dfu_osk_get_ui_pointer_position(dfu_osk *state, float *x, float *y)
{
    return osk_read_ui_pointer(state, x, y, NULL, NULL, 0);
}

int dfu_osk_get_ui_pointer_contract(
    dfu_osk *state, dfu_osk_ui_pointer_contract *contract)
{
    if (!contract)
        return 0;
    memset(contract, 0, sizeof(*contract));
    return osk_read_ui_pointer(state, &contract->x, &contract->y,
                               &contract->surface_width,
                               &contract->surface_height, 1);
}

int dfu_osk_get_ui_surface_contract(dfu_osk *state, int *surface_width,
                                    int *surface_height)
{
    return osk_read_ui_surface(state, surface_width, surface_height);
}

int dfu_osk_nullable_pair_offset(const unsigned char *bytes, size_t size,
                                 int width, int height)
{
    size_t offset;

    if (!bytes)
        return -1;
    for (offset = 0; offset + 8u <= size; offset += 4u) {
        int32_t first;
        int32_t second;

        memcpy(&first, bytes + offset, sizeof(first));
        memcpy(&second, bytes + offset + 4u, sizeof(second));
        if ((first == width && second == height) ||
            (first == height && second == width))
            return (int)offset;
    }
    return -1;
}

int dfu_osk_widen_resolution_ladder(dfu_osk *state, int panel_width,
                                    int panel_height)
{
    unsigned char value[16];
    int32_t current_width = 0;
    int32_t current_height = 0;
    int32_t current_max;
    int32_t current_min;
    int32_t panel_max;
    int32_t panel_min;
    int value_at;
    void *field;

    if (!state || !state->configured ||
        !state->api.class_get_field_from_name ||
        !state->api.field_static_get_value ||
        !state->api.field_static_set_value)
        return 0;
    if (panel_width <= 0 || panel_height <= 0)
        return 0;
    if (!osk_read_ui_surface(state, &current_width, &current_height))
        return 0;

    current_max = current_width > current_height ? current_width
                                                 : current_height;
    current_min = current_width > current_height ? current_height
                                                 : current_width;
    panel_max = panel_width > panel_height ? panel_width : panel_height;
    panel_min = panel_width > panel_height ? panel_height : panel_width;
    /* The ladder already covers the panel, or the render size is larger than
     * the surface it is shown in.  Leave the owner value alone. */
    if (panel_max <= current_max || panel_min <= 0)
        return 1;

    field = state->api.class_get_field_from_name(state->dfu_class,
                                                 "baseScreenResolution");
    if (!field)
        return 0;
    memset(value, 0, sizeof(value));
    state->api.field_static_get_value(field, value);
    value_at = dfu_osk_nullable_pair_offset(value, sizeof(value), current_max,
                                            current_min);
    if (value_at < 0)
        return 0;
    memcpy(value + value_at, &panel_max, sizeof(panel_max));
    memcpy(value + value_at + 4, &panel_min, sizeof(panel_min));
    state->api.field_static_set_value(field, value);
    fprintf(stderr, "[RESOLUTION] panel=%dx%d guest=%dx%d ladder=widened\n",
            panel_max, panel_min, current_max, current_min);
    return 1;
}

static size_t osk_append_utf8(char *destination, size_t capacity, size_t at,
                              uint32_t codepoint)
{
    unsigned char bytes[4];
    size_t count;

    if (codepoint <= 0x7fu) {
        bytes[0] = (unsigned char)codepoint;
        count = 1;
    } else if (codepoint <= 0x7ffu) {
        bytes[0] = (unsigned char)(0xc0u | (codepoint >> 6));
        bytes[1] = (unsigned char)(0x80u | (codepoint & 0x3fu));
        count = 2;
    } else if (codepoint <= 0xffffu) {
        bytes[0] = (unsigned char)(0xe0u | (codepoint >> 12));
        bytes[1] = (unsigned char)(0x80u | ((codepoint >> 6) & 0x3fu));
        bytes[2] = (unsigned char)(0x80u | (codepoint & 0x3fu));
        count = 3;
    } else {
        bytes[0] = (unsigned char)(0xf0u | (codepoint >> 18));
        bytes[1] = (unsigned char)(0x80u | ((codepoint >> 12) & 0x3fu));
        bytes[2] = (unsigned char)(0x80u | ((codepoint >> 6) & 0x3fu));
        bytes[3] = (unsigned char)(0x80u | (codepoint & 0x3fu));
        count = 4;
    }
    if (!destination || capacity == 0 || at >= capacity - 1u ||
        count > capacity - 1u - at)
        return at;
    memcpy(destination + at, bytes, count);
    return at + count;
}

static int osk_utf8_continuation(unsigned char value)
{
    return (value & 0xc0u) == 0x80u;
}

/* Decode one bounded UTF-8 sequence.  The managed TextBox uses UTF-16
 * indices, while the JNI string bridge uses UTF-8 bytes, so all edits cross
 * this small, explicit conversion boundary. */
static size_t osk_utf8_decode(const char *text, size_t length, size_t at,
                              uint32_t *codepoint)
{
    unsigned char first;
    uint32_t value;

    if (!text || at >= length || !codepoint)
        return 0;
    first = (unsigned char)text[at];
    if (first < 0x80u) {
        *codepoint = first;
        return 1;
    }
    if (first >= 0xc2u && first <= 0xdfu && length - at >= 2u &&
        osk_utf8_continuation((unsigned char)text[at + 1u])) {
        *codepoint = ((uint32_t)first & 0x1fu) << 6 |
                     ((uint32_t)(unsigned char)text[at + 1u] & 0x3fu);
        return 2;
    }
    if (first >= 0xe0u && first <= 0xefu && length - at >= 3u &&
        osk_utf8_continuation((unsigned char)text[at + 1u]) &&
        osk_utf8_continuation((unsigned char)text[at + 2u])) {
        unsigned char second = (unsigned char)text[at + 1u];
        unsigned char third = (unsigned char)text[at + 2u];

        value = ((uint32_t)first & 0x0fu) << 12 |
                ((uint32_t)second & 0x3fu) << 6 |
                ((uint32_t)third & 0x3fu);
        if (value >= 0x800u && !(value >= 0xd800u && value <= 0xdfffu)) {
            *codepoint = value;
            return 3;
        }
    }
    if (first >= 0xf0u && first <= 0xf4u && length - at >= 4u &&
        osk_utf8_continuation((unsigned char)text[at + 1u]) &&
        osk_utf8_continuation((unsigned char)text[at + 2u]) &&
        osk_utf8_continuation((unsigned char)text[at + 3u])) {
        value = ((uint32_t)first & 0x07u) << 18 |
                ((uint32_t)(unsigned char)text[at + 1u] & 0x3fu) << 12 |
                ((uint32_t)(unsigned char)text[at + 2u] & 0x3fu) << 6 |
                ((uint32_t)(unsigned char)text[at + 3u] & 0x3fu);
        if (value >= 0x10000u && value <= 0x10ffffu) {
            *codepoint = value;
            return 4;
        }
    }
    *codepoint = 0xfffdu;
    return 1;
}

static size_t osk_utf8_utf16_length(const char *text, size_t length)
{
    size_t at = 0;
    size_t units = 0;

    while (at < length) {
        uint32_t codepoint;
        size_t consumed = osk_utf8_decode(text, length, at, &codepoint);

        if (consumed == 0)
            break;
        units += codepoint > 0xffffu ? 2u : 1u;
        at += consumed;
    }
    return units;
}

static size_t osk_utf8_offset_for_utf16(const char *text, size_t length,
                                        size_t target_units)
{
    size_t at = 0;
    size_t units = 0;

    while (at < length && units < target_units) {
        uint32_t codepoint;
        size_t consumed = osk_utf8_decode(text, length, at, &codepoint);
        size_t codepoint_units;

        if (consumed == 0)
            break;
        codepoint_units = codepoint > 0xffffu ? 2u : 1u;
        if (units + codepoint_units > target_units)
            break;
        units += codepoint_units;
        at += consumed;
    }
    return at;
}

static size_t osk_utf8_previous_offset(const char *text, size_t length,
                                       size_t target_units)
{
    size_t at = 0;
    size_t previous = 0;
    size_t units = 0;

    while (at < length && units < target_units) {
        uint32_t codepoint;
        size_t consumed = osk_utf8_decode(text, length, at, &codepoint);
        size_t codepoint_units;

        if (consumed == 0)
            break;
        codepoint_units = codepoint > 0xffffu ? 2u : 1u;
        if (units + codepoint_units >= target_units)
            return at;
        previous = at;
        at += consumed;
        units += codepoint_units;
    }
    return previous;
}

static uint64_t osk_hash_utf8(const char *text, size_t length)
{
    uint64_t hash = UINT64_C(1469598103934665603);
    size_t index;

    if (!text)
        return hash;
    for (index = 0; index < length; ++index) {
        hash ^= (unsigned char)text[index];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static uint64_t osk_hash_utf16(const uint16_t *characters, int32_t length)
{
    uint64_t hash = UINT64_C(1469598103934665603);
    int32_t index;

    if (!characters || length < 0)
        return hash;
    for (index = 0; index < length; ++index) {
        uint32_t codepoint = characters[index];
        char encoded[5] = { 0 };
        size_t encoded_length;
        size_t byte_index;

        if (codepoint >= 0xd800u && codepoint <= 0xdbffu &&
            index + 1 < length && characters[index + 1] >= 0xdc00u &&
            characters[index + 1] <= 0xdfffu) {
            codepoint = 0x10000u +
                        ((codepoint - 0xd800u) << 10) +
                        ((uint32_t)characters[index + 1] - 0xdc00u);
            ++index;
        }
        if (codepoint > 0x10ffffu ||
            (codepoint >= 0xd800u && codepoint <= 0xdfffu))
            codepoint = 0xfffdu;
        encoded_length = osk_append_utf8(encoded, sizeof(encoded), 0,
                                         codepoint);
        for (byte_index = 0; byte_index < encoded_length; ++byte_index) {
            hash ^= (unsigned char)encoded[byte_index];
            hash *= UINT64_C(1099511628211);
        }
    }
    return hash;
}

static int osk_build_inserted_text(const dfu_osk *state, uint32_t value,
                                   char *destination, size_t capacity,
                                   size_t *length, size_t *utf16_length)
{
    char encoded[5] = { 0 };
    size_t encoded_length;
    size_t offset;
    size_t current_utf16_length;

    if (!state || !destination || !length || !utf16_length || value == 0 ||
        value > 0x10ffffu || (value >= 0xd800u && value <= 0xdfffu) ||
        state->preview_length >= capacity ||
        state->preview_utf16_length != state->model.text_length)
        return 0;
    current_utf16_length = osk_utf8_utf16_length(state->preview,
                                                  state->preview_length);
    if (current_utf16_length != state->model.text_length ||
        state->model.cursor_position > current_utf16_length)
        return 0;
    encoded_length = osk_append_utf8(encoded, sizeof(encoded), 0, value);
    if (encoded_length == 0 || state->preview_length >
                                   capacity - encoded_length - 1u)
        return 0;
    offset = osk_utf8_offset_for_utf16(state->preview, state->preview_length,
                                       state->model.cursor_position);
    memcpy(destination, state->preview, offset);
    memcpy(destination + offset, encoded, encoded_length);
    memcpy(destination + offset + encoded_length,
           state->preview + offset, state->preview_length - offset + 1u);
    *length = state->preview_length + encoded_length;
    *utf16_length = current_utf16_length + (value > 0xffffu ? 2u : 1u);
    return 1;
}

static void osk_apply_preview_backspace(dfu_osk *state)
{
    size_t cursor_offset;
    size_t previous_offset;
    uint32_t codepoint;
    size_t consumed;
    size_t removed_units;

    if (!state || state->model.cursor_position == 0 ||
        state->preview_utf16_length != state->model.text_length ||
        osk_utf8_utf16_length(state->preview, state->preview_length) !=
            state->model.text_length)
        return;
    cursor_offset = osk_utf8_offset_for_utf16(
        state->preview, state->preview_length, state->model.cursor_position);
    previous_offset = osk_utf8_previous_offset(
        state->preview, cursor_offset, state->model.cursor_position);
    if (previous_offset >= cursor_offset)
        return;
    consumed = osk_utf8_decode(state->preview, cursor_offset, previous_offset,
                               &codepoint);
    if (consumed == 0)
        return;
    removed_units = codepoint > 0xffffu ? 2u : 1u;
    memmove(state->preview + previous_offset, state->preview + cursor_offset,
            state->preview_length - cursor_offset + 1u);
    state->preview_length -= cursor_offset - previous_offset;
    state->preview_utf16_length = state->preview_utf16_length >= removed_units
                                      ? state->preview_utf16_length -
                                            removed_units
                                      : 0;
    state->preview_cursor_position = state->model.cursor_position >=
                                             removed_units
                                         ? state->model.cursor_position -
                                               removed_units
                                         : 0;
}

/* Gold and the other owner numeric TextBoxes use decimal natural-number
 * input.  TextBox.Text is a deliberately permissive setter, so canonicalize
 * the native edit before returning it through the owner's common input
 * callback.  Empty remains a valid transient edit; an all-zero non-empty
 * value collapses to one zero. */
static int osk_canonicalize_decimal(const char *input, size_t input_length,
                                    size_t input_cursor, char *output,
                                    size_t output_capacity,
                                    size_t *output_length,
                                    size_t *output_cursor)
{
    size_t first_nonzero = 0;

    if (!input || !output || output_capacity == 0 || !output_length ||
        !output_cursor || input_length >= output_capacity ||
        input_cursor > input_length)
        return 0;
    for (size_t index = 0; index < input_length; ++index) {
        if (input[index] < '0' || input[index] > '9')
            return 0;
    }
    if (input_length == 0) {
        output[0] = '\0';
        *output_length = 0;
        *output_cursor = 0;
        return 1;
    }
    while (first_nonzero < input_length && input[first_nonzero] == '0')
        ++first_nonzero;
    if (first_nonzero == input_length) {
        output[0] = '0';
        output[1] = '\0';
        *output_length = 1;
        *output_cursor = input_cursor == 0 ? 0 : 1;
        return 1;
    }
    memcpy(output, input + first_nonzero, input_length - first_nonzero);
    output[input_length - first_nonzero] = '\0';
    *output_length = input_length - first_nonzero;
    *output_cursor = input_cursor <= first_nonzero
                         ? 0
                         : input_cursor - first_nonzero;
    if (*output_cursor > *output_length)
        *output_cursor = *output_length;
    return 1;
}

static int osk_set_textbox_text(dfu_osk *state, const char *text,
                                size_t cursor_position)
{
    void *managed_string;
    int32_t owner_cursor;

    if (!state || !text || !state->manager || !state->textbox ||
        !state->manager_input_changed_method ||
        !state->set_cursor_position_method || !state->api.string_new)
        return 0;
    managed_string = state->api.string_new(text);
    if (!managed_string ||
        !osk_invoke_one_void(state, state->manager_input_changed_method,
                             state->manager, managed_string))
        return 0;
    owner_cursor = cursor_position > (size_t)INT32_MAX
                       ? INT32_MAX
                       : (int32_t)cursor_position;
    return osk_invoke_one_void(state, state->set_cursor_position_method,
                               state->textbox, &owner_cursor);
}

static int osk_read_text_with_getter(dfu_osk *state, void *textbox,
                                     void *text_getter,
                                     size_t *utf16_length,
                                     uint64_t *text_hash)
{
    void *value;
    const uint16_t *characters;
    int32_t length;
    size_t output = 0;
    int32_t index;

    if (!state || !textbox || !utf16_length)
        return 0;
    value = osk_invoke(state, text_getter, textbox, NULL);
    if (!value)
        return 0;
    length = state->api.string_length(value);
    characters = state->api.string_chars(value);
    if (length < 0 || !characters)
        return 0;
    for (index = 0; index < length; ++index) {
        uint32_t codepoint = characters[index];
        if (codepoint >= 0xd800u && codepoint <= 0xdbffu &&
            index + 1 < length && characters[index + 1] >= 0xdc00u &&
            characters[index + 1] <= 0xdfffu) {
            codepoint = 0x10000u +
                        (((uint32_t)codepoint - 0xd800u) << 10) +
                        ((uint32_t)characters[index + 1] - 0xdc00u);
            ++index;
        }
        if (codepoint > 0x10ffffu ||
            (codepoint >= 0xd800u && codepoint <= 0xdfffu))
            codepoint = 0xfffdu;
        output = osk_append_utf8(state->preview, sizeof(state->preview),
                                 output, codepoint);
    }
    state->preview[output] = '\0';
    state->preview_length = output;
    state->preview_utf16_length = (size_t)length;
    *utf16_length = (size_t)length;
    if (text_hash)
        *text_hash = osk_hash_utf16(characters, length);
    return 1;
}

static int osk_read_text(dfu_osk *state, void *textbox, size_t *utf16_length,
                         uint64_t *text_hash)
{
    return osk_read_text_with_getter(state, textbox, state->text_getter,
                                     utf16_length, text_hash);
}

static size_t osk_read_cursor(const dfu_osk *state, void *textbox,
                              size_t text_length)
{
    int32_t cursor = 0;

    if (!state || !textbox || !state->cursor_position_offset_valid)
        return text_length;
    memcpy(&cursor, (const unsigned char *)textbox +
                         state->cursor_position_offset,
           sizeof(cursor));
    if (cursor < 0)
        return 0;
    return (size_t)cursor > text_length ? text_length : (size_t)cursor;
}

static int osk_read_boxed_int(dfu_osk *state, void *method, void *object,
                              int32_t *value)
{
    void *boxed;
    void *unboxed;
    int ok;

    if (!state || !method || !value)
        return 0;
    boxed = osk_invoke(state, method, object, &ok);
    unboxed = ok && boxed && state->api.object_unbox
                  ? state->api.object_unbox(boxed)
                  : NULL;
    if (!unboxed)
        return 0;
    memcpy(value, unboxed, sizeof(*value));
    return 1;
}

static int osk_read_boxed_bool(dfu_osk *state, void *method, void *object,
                               int *value)
{
    void *boxed;
    void *unboxed;
    unsigned char result = 0u;
    int ok;

    if (!state || !method || !value)
        return 0;
    boxed = osk_invoke(state, method, object, &ok);
    unboxed = ok && boxed && state->api.object_unbox
                  ? state->api.object_unbox(boxed)
                  : NULL;
    if (!unboxed)
        return 0;
    memcpy(&result, unboxed, sizeof(result));
    *value = result != 0u;
    return 1;
}

/* Locate the live standard input-message-box owner without relying on the
 * managed FocusControl transition having happened already.  The owner field
 * is inherited by DaggerfallGuildServiceDonation, while Banking's custom
 * TextBox owner is not a DaggerfallInputMessageBox and therefore remains
 * outside this admission boundary. */
static int osk_find_input_message_box(dfu_osk *state, void **top_window_out,
                                      void **textbox_out)
{
    void *dfu_instance = NULL;
    void *ui_manager = NULL;
    void *top_window;
    void *textbox = NULL;
    int ok;

    if (top_window_out)
        *top_window_out = NULL;
    if (textbox_out)
        *textbox_out = NULL;
    if (!state || !top_window_out || !textbox_out ||
        !state->input_message_box_class ||
        !state->input_message_box_textbox_field ||
        !state->dfu_instance_field || !state->dfu_ui_manager_field ||
        !state->top_window_method ||
        !state->api.field_static_get_value || !state->api.field_get_value ||
        !state->api.object_get_class)
        return 0;
    state->api.field_static_get_value(state->dfu_instance_field,
                                      &dfu_instance);
    if (!dfu_instance)
        return 0;
    state->api.field_get_value(dfu_instance, state->dfu_ui_manager_field,
                               &ui_manager);
    if (!ui_manager)
        return 0;
    top_window = osk_invoke(state, state->top_window_method, ui_manager, &ok);
    if (!ok || !top_window ||
        !osk_class_is_or_derived_from(
            state, state->api.object_get_class(top_window),
            state->input_message_box_class))
        return 0;
    state->api.field_get_value(top_window,
                               state->input_message_box_textbox_field,
                               &textbox);
    if (!textbox || state->api.object_get_class(textbox) !=
                        state->textbox_class)
        return 0;
    *top_window_out = top_window;
    *textbox_out = textbox;
    return 1;
}

static int osk_find_standard_numeric_input_message_box(
    dfu_osk *state, void **top_window_out, void **textbox_out)
{
    int numeric = 0;

    if (!state || !state->numeric_getter ||
        !osk_find_input_message_box(state, top_window_out, textbox_out))
        return 0;
    if (!osk_read_boxed_bool(state, state->numeric_getter, *textbox_out,
                             &numeric) || !numeric)
        return 0;
    return 1;
}

static void osk_clear_input_message_box_session(dfu_osk *state)
{
    if (!state)
        return;
    state->input_message_box_session_owner = NULL;
    state->input_message_box_open_requested = 0;
}

static int osk_read_boxed_float(dfu_osk *state, void *method, void *object,
                                float *value)
{
    void *boxed;
    void *unboxed;
    int ok;

    if (!state || !method || !value)
        return 0;
    boxed = osk_invoke(state, method, object, &ok);
    unboxed = ok && boxed && state->api.object_unbox
                  ? state->api.object_unbox(boxed)
                  : NULL;
    if (!unboxed)
        return 0;
    memcpy(value, unboxed, sizeof(*value));
    return 1;
}

static float osk_console_scroll_clamp(float value)
{
    if (value < 0.0f)
        return 0.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

static void osk_console_scroll_reset_motion(dfu_osk *state)
{
    if (!state)
        return;
    state->console_scroll_axis_y = 0.0f;
    state->console_scroll_last_ns = 0;
    state->console_scroll_value = 0.0f;
    state->console_scroll_value_valid = 0;
    state->console_scroll_value_needs_read = 0;
}

static void osk_console_scroll_clear_owner(dfu_osk *state)
{
    if (!state)
        return;
    osk_console_scroll_reset_motion(state);
    state->console_scroll_diag_raw_valid = 0;
    state->console_scroll_diag_last_raw = 0;
    state->console_scroll_owner = NULL;
    state->console_scrollbar = NULL;
    state->console_output_text = NULL;
    state->console_output_area = NULL;
}

static void osk_console_scroll_request_rebase(dfu_osk *state)
{
    if (!state)
        return;
    state->console_scroll_last_ns = 0;
    state->console_scroll_value_valid = 0;
    state->console_scroll_value_needs_read =
        state->console_scroll_axis_y != 0.0f;
}

/* Bind the exact serialized ConsoleUI owner fields.  The Text and ScrollRect
 * references are retained as evidence of the output hierarchy; scrolling is
 * driven through the owner Scrollbar.value property because ConsoleUI.OnScroll
 * uses that same property. */
static int osk_bind_console_scroll_owner(dfu_osk *state, void *console_ui)
{
    void *scrollbar = NULL;
    void *output_text = NULL;
    void *output_area = NULL;
    void *previous_scrollbar;
    void *previous_owner;
    int binding_changed;
    char detail[256];

    if (!state || !console_ui || !state->console_scroll_contract_ready ||
        !state->api.field_get_value || !state->console_scrollbar_field)
        return 0;
    previous_owner = state->console_scroll_owner;
    previous_scrollbar = state->console_scrollbar;
    binding_changed = previous_owner != console_ui;
    if (state->console_scroll_owner != console_ui) {
        osk_console_scroll_reset_motion(state);
        state->console_scroll_owner = console_ui;
    }
    state->api.field_get_value(console_ui, state->console_scrollbar_field,
                               &scrollbar);
    if (state->console_output_text_field)
        state->api.field_get_value(console_ui, state->console_output_text_field,
                                   &output_text);
    if (state->console_output_area_field)
        state->api.field_get_value(console_ui, state->console_output_area_field,
                                   &output_area);
    if (previous_scrollbar != scrollbar) {
        osk_console_scroll_reset_motion(state);
        binding_changed = 1;
    }
    state->console_scrollbar = scrollbar;
    state->console_output_text = output_text;
    state->console_output_area = output_area;
    if (!scrollbar) {
        osk_console_scroll_reset_motion(state);
        binding_changed = binding_changed || previous_scrollbar != NULL;
    }
    if (binding_changed) {
        (void)snprintf(detail, sizeof(detail),
                       "boundary=owner-bind scrollbar=%s output_text=%s "
                       "output_area=%s resolved=%s",
                       scrollbar ? "yes" : "no", output_text ? "yes" : "no",
                       output_area ? "yes" : "no",
                       scrollbar ? "yes" : "no");
        /* This is deliberately emitted only when the live owner changes, not
         * on every SDL poll sample. */
        osk_console_scroll_diag(state, detail);
    }
    return scrollbar != NULL;
}

static int osk_console_scroll_tick(dfu_osk *state, uint64_t now_ns)
{
    float delta;
    float value;
    uint64_t elapsed_ns;

    if (!state || !state->model.visible ||
        state->target_kind != DFU_OSK_TARGET_CONSOLE ||
        state->console_last_open != 1 ||
        !state->console_scroll_contract_ready ||
        !state->console_scrollbar || !state->scrollbar_value_getter ||
        !state->scrollbar_value_setter)
        return 0;
    if (state->console_scroll_axis_y == 0.0f) {
        state->console_scroll_last_ns = 0;
        return 0;
    }
    /* Read the owner value once when a stick engagement starts or when an
     * owner command submit rebases the output to its authenticated bottom.
     * Subsequent held frames use the native cache and a void setter, avoiding
     * a boxed managed getter on every frame. */
    if (state->console_scroll_value_needs_read ||
        !state->console_scroll_value_valid) {
        if (!osk_read_boxed_float(state, state->scrollbar_value_getter,
                                  state->console_scrollbar, &value)) {
            state->console_scroll_value_valid = 0;
            state->console_scroll_value_needs_read = 0;
            state->console_scroll_last_ns = 0;
            return 0;
        }
        state->console_scroll_value = osk_console_scroll_clamp(value);
        state->console_scroll_value_valid = 1;
        state->console_scroll_value_needs_read = 0;
        state->console_scroll_last_ns = now_ns;
        {
            char detail[256];

            (void)snprintf(detail, sizeof(detail),
                           "boundary=scroll-read axis=RIGHTY old=%.4f "
                           "owner_resolved=yes",
                           (double)state->console_scroll_value);
            osk_console_scroll_diag(state, detail);
        }
        return 0;
    }
    if (state->console_scroll_last_ns == 0 || now_ns <= state->console_scroll_last_ns) {
        state->console_scroll_last_ns = now_ns;
        return 0;
    }
    elapsed_ns = now_ns - state->console_scroll_last_ns;
    state->console_scroll_last_ns = now_ns;
    if (elapsed_ns > DFU_OSK_CONSOLE_SCROLL_MAX_DELTA_NS)
        elapsed_ns = DFU_OSK_CONSOLE_SCROLL_MAX_DELTA_NS;
    /* BottomToTop is the owner's serialized Scrollbar direction.  A negative
     * SDL right-stick Y (physical stick up) therefore increases value toward
     * the older output lines. */
    delta = -state->console_scroll_axis_y * DFU_OSK_CONSOLE_SCROLL_SPEED *
            ((float)elapsed_ns / 1000000000.0f);
    value = osk_console_scroll_clamp(state->console_scroll_value + delta);
    if (value == state->console_scroll_value)
        return 0;
    if (!osk_invoke_one_void(state, state->scrollbar_value_setter,
                             state->console_scrollbar, &value)) {
        char detail[256];

        (void)snprintf(detail, sizeof(detail),
                       "boundary=scroll-write axis=RIGHTY old=%.4f "
                       "requested=%.4f owner_after_write=UNKNOWN "
                       "owner_resolved=yes result=failed",
                       (double)state->console_scroll_value, (double)value);
        osk_console_scroll_diag(state, detail);
        state->console_scroll_value_valid = 0;
        state->console_scroll_value_needs_read = 0;
        state->console_scroll_last_ns = 0;
        return 0;
    }
    {
        float owner_after_write = value;
        int readback = 0;
        char detail[320];

        /* The readback is diagnostic-only and bounded.  Normal operation has
         * no getter per frame; this small receipt proves whether the managed
         * owner immediately overwrites a successful setter during a physical
         * audit. */
        if (dfu_diag_is_active() && state->console_scroll_readback_count < 8u) {
            ++state->console_scroll_readback_count;
            readback = osk_read_boxed_float(
                state, state->scrollbar_value_getter,
                state->console_scrollbar, &owner_after_write);
        }
        (void)snprintf(
            detail, sizeof(detail),
            "boundary=scroll-write axis=RIGHTY old=%.4f requested=%.4f "
            "owner_after_write=%.4f owner_resolved=yes result=written "
            "readback=%s",
            (double)state->console_scroll_value, (double)value,
            (double)owner_after_write, readback ? "yes" : "no");
        osk_console_scroll_diag(state, detail);
    }
    state->console_scroll_value = value;
    return 1;
}

static size_t osk_read_console_max_characters(dfu_osk *state,
                                               void *input_field)
{
    int32_t maximum = 0;

    if (!state || !input_field ||
        !osk_read_boxed_int(state, state->input_character_limit_getter,
                            input_field, &maximum) || maximum <= 0)
        return 0;
    return (size_t)maximum;
}

static int osk_read_console_selection(
    dfu_osk *state, void *input_field, size_t text_length, size_t *cursor,
    int32_t *caret, int *caret_known, int32_t *anchor, int *anchor_known,
    int32_t *focus, int *focus_known)
{
    int32_t caret_value = 0;
    int32_t anchor_value = 0;
    int32_t focus_value = 0;
    int have_caret;
    int have_anchor;
    int have_focus;
    int32_t selected;

    if (caret)
        *caret = 0;
    if (caret_known)
        *caret_known = 0;
    if (anchor)
        *anchor = 0;
    if (anchor_known)
        *anchor_known = 0;
    if (focus)
        *focus = 0;
    if (focus_known)
        *focus_known = 0;
    if (!state || !input_field)
        return 0;

    have_caret = osk_read_boxed_int(state, state->input_caret_getter,
                                    input_field, &caret_value);
    have_anchor = osk_read_boxed_int(
        state, state->input_selection_anchor_getter, input_field,
        &anchor_value);
    have_focus = osk_read_boxed_int(state, state->input_selection_focus_getter,
                                    input_field, &focus_value);
    if (caret)
        *caret = caret_value;
    if (caret_known)
        *caret_known = have_caret;
    if (anchor)
        *anchor = anchor_value;
    if (anchor_known)
        *anchor_known = have_anchor;
    if (focus)
        *focus = focus_value;
    if (focus_known)
        *focus_known = have_focus;

    if (!cursor)
        return have_caret || have_anchor || have_focus;
    if (have_caret)
        selected = caret_value;
    else if (have_focus)
        selected = focus_value;
    else if (have_anchor)
        selected = anchor_value;
    else {
        *cursor = text_length;
        return 0;
    }
    if (selected < 0)
        selected = 0;
    *cursor = (size_t)selected > text_length ? text_length
                                              : (size_t)selected;
    return 1;
}

static void osk_console_diag_selection(dfu_osk *state, const char *phase,
                                       size_t internal_cursor)
{
    int32_t caret;
    int32_t anchor;
    int32_t focus;
    int caret_known;
    int anchor_known;
    int focus_known;
    char caret_text[32];
    char anchor_text[32];
    char focus_text[32];
    char detail[256];

    if (!state || !phase || !dfu_diag_is_active())
        return;
    (void)osk_read_console_selection(
        state, state->console_input_field, state->preview_utf16_length, NULL,
        &caret, &caret_known, &anchor, &anchor_known, &focus, &focus_known);
    if (caret_known)
        (void)snprintf(caret_text, sizeof(caret_text), "%" PRId32, caret);
    else
        (void)snprintf(caret_text, sizeof(caret_text), "UNKNOWN");
    if (anchor_known)
        (void)snprintf(anchor_text, sizeof(anchor_text), "%" PRId32, anchor);
    else
        (void)snprintf(anchor_text, sizeof(anchor_text), "UNKNOWN");
    if (focus_known)
        (void)snprintf(focus_text, sizeof(focus_text), "%" PRId32, focus);
    else
        (void)snprintf(focus_text, sizeof(focus_text), "UNKNOWN");
    (void)snprintf(detail, sizeof(detail),
                   "selection phase=%s caretPosition=%s "
                   "selectionAnchorPosition=%s selectionFocusPosition=%s "
                   "internal_cursor=%zu",
                   phase, caret_text, anchor_text, focus_text,
                   internal_cursor);
    osk_console_diag(state, detail);
}

static int osk_console_set_cursor(dfu_osk *state, size_t cursor)
{
    int32_t owner_cursor;
    int success = 1;

    if (!state || !state->console_input_field ||
        !state->input_caret_setter ||
        !state->input_selection_anchor_setter ||
        !state->input_selection_focus_setter)
        return 0;
    owner_cursor = cursor > (size_t)INT32_MAX ? INT32_MAX : (int32_t)cursor;
    /* InputField.SetInputText uses MoveTextStart/MoveTextEnd internally.
     * Restore all three public selection endpoints after that mutation.  The
     * focus setter is deliberately last because it is the endpoint Unity
     * uses for the active caret in its InputField implementation. */
    if (!osk_invoke_one_void(state, state->input_caret_setter,
                             state->console_input_field, &owner_cursor))
        success = 0;
    if (!osk_invoke_one_void(state, state->input_selection_anchor_setter,
                             state->console_input_field, &owner_cursor))
        success = 0;
    if (!osk_invoke_one_void(state, state->input_selection_focus_setter,
                             state->console_input_field, &owner_cursor))
        success = 0;
    osk_console_diag_selection(state, "after-cursor-write", cursor);
    return success;
}

static int osk_console_set_text(dfu_osk *state, const char *text,
                                size_t cursor)
{
    void *managed_string;

    if (!state || !state->console_ui || !state->console_input_field ||
        !state->console_set_input_text_method || !state->api.string_new ||
        !text)
        return 0;
    managed_string = state->api.string_new(text);
    if (!managed_string ||
        !osk_invoke_one_void(state, state->console_set_input_text_method,
                             state->console_ui, managed_string))
        return 0;
    if (!osk_console_set_cursor(state, cursor))
        return 0;
    osk_console_diag_selection(state, "after-text-write", cursor);
    return 1;
}

/* Reconcile both sides of a console submit at the authentic owner boundary.
 * ConsoleUI.OnSubmit normally clears its InputField and then reactivates it;
 * read the resulting owner text/selection instead of retaining the submitted
 * native preview.  A modal submit is reopened after finish_done() closes the
 * model, while hidden-console Start opens it directly. */
static int osk_console_prepare_post_submit(dfu_osk *state,
                                           void *input_field,
                                           int modal_was_visible,
                                           const char *route)
{
    size_t text_length = 0;
    size_t cursor_position = 0;
    size_t maximum;
    int selection_read = 0;
    char detail[256];
    const char *route_name = route ? route : "unknown";

    if (!state || !input_field || !state->input_text_getter)
        return 0;
    state->console_input_field = input_field;
    if (!osk_read_text_with_getter(state, input_field,
                                   state->input_text_getter, &text_length,
                                   NULL)) {
        /* The command has already been submitted.  If a transient owner
         * read fails, clear the native side rather than displaying stale
         * submitted text in the reopened modal. */
        state->preview[0] = '\0';
        state->preview_length = 0;
        state->preview_utf16_length = 0;
        text_length = 0;
        (void)snprintf(detail, sizeof(detail),
                       "action=submit post-sync=owner-read-failed "
                       "fallback=empty route=%s",
                       route_name);
        osk_console_diag(state, detail);
    } else {
        cursor_position = text_length;
        selection_read = osk_read_console_selection(
            state, input_field, text_length, &cursor_position, NULL, NULL,
            NULL, NULL, NULL, NULL);
        if (!selection_read)
            cursor_position = text_length;
    }
    maximum = osk_read_console_max_characters(state, input_field);
    state->manager = NULL;
    state->textbox = NULL;
    state->target_kind = DFU_OSK_TARGET_CONSOLE;
    state->console_dismissed_input = NULL;
    state->console_osk_dismissed = 0;
    state->console_reopen_osk_pending = modal_was_visible != 0;
    /* ConsoleUI.OnSubmit sets scrollbar.value = 0 after command execution.
     * Invalidate only the cached native position so a held stick rereads that
     * owner-authored post-submit boundary before continuing. */
    osk_console_scroll_request_rebase(state);
    if (modal_was_visible) {
        /* finish_done() will close the model after the emit callback.  Keep
         * the synchronized owner state in the model so the immediate reopen
         * cannot show the submitted command. */
        dfu_osk_model_set_text_state(&state->model, text_length,
                                     cursor_position, maximum);
    } else {
        osk_modal_diag_reset_event(state);
        dfu_osk_model_open(&state->model, text_length, cursor_position,
                           maximum);
        state->console_reopen_osk_pending = 0;
    }
    (void)snprintf(detail, sizeof(detail),
                   "action=submit post-state=osk-open-ready route=%s "
                   "text_length=%zu cursor=%zu modal_reopen=%d",
                   route_name, text_length, cursor_position,
                   modal_was_visible != 0);
    osk_console_diag(state, detail);
    return 1;
}

static int osk_activate_unity_button(dfu_osk *state, void *button)
{
    void *click_event;
    void *event_class;
    void *invoke_method;
    int ok;

    if (!state || !button || !state->button_get_on_click_method ||
        !state->api.object_get_class || !state->api.class_get_method_from_name)
        return 0;
    click_event = osk_invoke(state, state->button_get_on_click_method, button,
                             &ok);
    if (!ok || !click_event)
        return 0;
    event_class = state->api.object_get_class(click_event);
    if (!event_class)
        return 0;
    invoke_method = state->api.class_get_method_from_name(event_class, "Invoke",
                                                          0);
    if (!invoke_method)
        return 0;
    return osk_invoke_void(state, invoke_method, click_event);
}

static int osk_sync_console_focus(dfu_osk *state, uint64_t frame)
{
    void *event_system;
    void *selected_game_object = NULL;
    void *input_field = NULL;
    void *selected_button = NULL;
    void *button_console_ui = NULL;
    void *console_ui = NULL;
    int ok;
    int is_open;
    size_t text_length;
    size_t cursor_position;
    size_t maximum;
    uint64_t owner_hash = 0;
    uint64_t previous_hash = 0;
    size_t previous_text_length = 0;
    int previous_console_target;
    int preserve_model_cursor;
    int selection_matches;
    int32_t owner_caret = 0;
    int32_t owner_anchor = 0;
    int32_t owner_focus = 0;
    int owner_caret_known = 0;
    int owner_anchor_known = 0;
    int owner_focus_known = 0;
    int new_target;
    int direct_input = 0;
    uint32_t activation_release_fence;

    (void)frame;
    if (!state || !osk_resolve_console_contract(state))
        return 0;
    activation_release_fence = state->suppressed_release_mask &
                               (UINT32_C(1) << DFU_OSK_BUTTON_A);
    event_system = osk_invoke(state, state->event_current_method, NULL, &ok);
    if (ok && event_system)
        selected_game_object = osk_invoke(
            state, state->event_selected_game_object_method, event_system, &ok);
    if (selected_game_object) {
        input_field = osk_invoke_one(
            state, state->game_object_get_component_method,
            selected_game_object, state->input_field_type_object, &ok);
        if (input_field)
            console_ui = osk_invoke_one(
                state, state->component_get_component_in_parent_method,
                input_field, state->console_ui_type_object, &ok);
        if (!console_ui)
            console_ui = osk_invoke_one(
                state, state->game_object_get_component_method,
                selected_game_object, state->console_ui_type_object, &ok);
        if (state->button_type_object) {
            selected_button = osk_invoke_one(
                state, state->game_object_get_component_method,
                selected_game_object, state->button_type_object, &ok);
            if (selected_button)
                button_console_ui = osk_invoke_one(
                    state, state->component_get_component_in_parent_method,
                    selected_button, state->console_ui_type_object, &ok);
            if (!console_ui)
                console_ui = button_console_ui;
        }
    }
    /* Unity can leave the selected GameObject transiently null for one frame
     * while the console InputField is being activated.  Retain only the last
     * owner object, never an arbitrary global or a fabricated console. */
    if (!console_ui && state->console_ui) {
        console_ui = state->console_ui;
        input_field = state->console_input_field;
    }
    if (!console_ui)
        console_ui = osk_find_live_console_ui(state);
    if (!console_ui)
        return 0;
    if (!osk_read_console_open(state, console_ui, &is_open))
        return 0;
    if (!is_open) {
        int handled = state->console_last_open ||
                      state->target_kind == DFU_OSK_TARGET_CONSOLE ||
                      activation_release_fence != 0u;

        if (state->console_last_open || state->target_kind == DFU_OSK_TARGET_CONSOLE)
            dfu_osk_force_close(state);
        state->console_last_open = 0;
        state->console_activation_pending = 0;
        state->console_direct_input_pending = 0;
        state->console_dismissed_input = NULL;
        return handled;
    }
    state->console_last_open = 1;
    state->console_ui = console_ui;
    if (state->console_input_field_field)
        state->api.field_get_value(console_ui, state->console_input_field_field,
                                   &input_field);
    if (!input_field)
        input_field = state->console_input_field;
    if (!input_field)
        return 0;
    (void)osk_bind_console_scroll_owner(state, console_ui);

    previous_console_target =
        state->model.visible && state->target_kind == DFU_OSK_TARGET_CONSOLE &&
        state->console_input_field == input_field;
    if (previous_console_target) {
        previous_text_length = state->preview_utf16_length;
        previous_hash = osk_hash_utf8(state->preview, state->preview_length);
    }
    state->console_ui = console_ui;
    state->console_input_field = input_field;
    state->manager = NULL;
    state->textbox = NULL;
    state->target_kind = DFU_OSK_TARGET_CONSOLE;
    /* A completed console submit synchronizes the owner field and explicitly
     * restores the modal below.  Keep this guard for an owner-side close or
     * other dismissal that did not come through that submit boundary. */
    if (state->console_osk_dismissed && !dfu_osk_is_visible(state))
        return 1;

    if (state->console_activation_pending) {
        int activated = 0;

        direct_input = state->console_direct_input_pending;

        state->console_activation_pending = 0;
        state->console_direct_input_pending = 0;
        if (!direct_input && selected_button && button_console_ui == console_ui) {
            activated = osk_activate_unity_button(state, selected_button);
            osk_focus_note(state, DFU_OSK_FOCUS_DIAG_UNITY_BUTTON_ACTIVATE,
                           "UnityEngine.UI.Button.onClick",
                           activated ? "result=invoked" :
                                       "result=invoke-failed");
            if (activated) {
                int still_open;

                if (!osk_read_console_open(state, console_ui, &still_open) ||
                    !still_open) {
                    state->console_last_open = 0;
                    dfu_osk_force_close(state);
                    state->suppressed_release_mask |= activation_release_fence;
                    return 1;
                }
            }
            /* A selected Unity Button owns its A edge.  Do not turn a button
             * selection into an unrelated keyboard focus transition. */
            return 0;
        }
        if (state->input_activate_method)
            activated = osk_invoke_void(state, state->input_activate_method,
                                        input_field);
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_UNITY_INPUT_ACTIVATE,
                       "InputField.ActivateInputField",
                       activated ? "result=invoked" :
                                   "result=invoke-failed");
    }
    if (selected_button && button_console_ui == console_ui && !direct_input)
        return 0;
    if (state->console_dismissed_input == input_field &&
        !dfu_osk_is_visible(state))
        return 0;
    if (!osk_read_text_with_getter(state, input_field, state->input_text_getter,
                                   &text_length, &owner_hash))
        return 0;
    cursor_position = text_length;
    (void)osk_read_console_selection(
        state, input_field, text_length, &cursor_position, &owner_caret,
        &owner_caret_known, &owner_anchor, &owner_anchor_known, &owner_focus,
        &owner_focus_known);
    maximum = osk_read_console_max_characters(state, input_field);
    if (state->history_caret_pending) {
        /* History recall happens outside the model; the owner text changed but
         * its caret may still read zero. Force the end of the line once. */
        state->history_caret_pending = 0;
        cursor_position = text_length;
        (void)osk_console_set_cursor(state, cursor_position);
    }
    new_target = !previous_console_target;
    preserve_model_cursor =
        previous_console_target && previous_text_length == text_length &&
        previous_hash == owner_hash && state->model.text_length == text_length;
    selection_matches = owner_caret_known && owner_anchor_known &&
                        owner_focus_known &&
                        owner_caret == (int32_t)state->model.cursor_position &&
                        owner_anchor == (int32_t)state->model.cursor_position &&
                        owner_focus == (int32_t)state->model.cursor_position;
    if (!state->model.visible || new_target) {
        state->console_dismissed_input = NULL;
        state->suppressed_release_mask = activation_release_fence;
        osk_modal_diag_reset_event(state);
        dfu_osk_model_open(&state->model, text_length, cursor_position, maximum);
    } else if (preserve_model_cursor) {
        if (!selection_matches) {
            osk_console_diag_selection(state, "before-sync-restore",
                                       state->model.cursor_position);
            if (!osk_console_set_cursor(state,
                                        state->model.cursor_position))
                dfu_osk_model_set_text_state(&state->model, text_length,
                                             cursor_position, maximum);
        }
    } else {
        dfu_osk_model_set_text_state(&state->model, text_length,
                                     cursor_position, maximum);
    }
    osk_note(state, DFU_OSK_STATUS_ACTIVE,
             "state=active owner=Wenzil.Console.ConsoleUI.InputField");
    return 1;
}

static int osk_invoke_bool_void(dfu_osk *state, void *method, void *object,
                                int value)
{
    uint8_t managed_value = value != 0;

    return osk_invoke_one_void(state, method, object, &managed_value);
}

int dfu_osk_close_console(dfu_osk *state)
{
    void *console_ui;
    int is_open;
    int still_open;

    if (!state || !state->configured || !osk_resolve_console_contract(state)) {
        osk_console_diag(state, "action=close result=contract-unresolved");
        return 0;
    }
    console_ui = osk_find_live_console_ui(state);
    if (!console_ui) {
        osk_console_diag(state, "action=close result=instance-unavailable");
        return 0;
    }
    if (!osk_read_console_open(state, console_ui, &is_open) || !is_open ||
        !state->console_toggle_method) {
        osk_console_diag(state, "action=close result=owner-not-open");
        return 0;
    }
    osk_console_diag(state,
                     "action=close owner=ConsoleUI.ToggleConsole(false) "
                     "result=entered");
    if (!osk_invoke_bool_void(state, state->console_toggle_method, console_ui,
                              0) ||
        !osk_read_console_open(state, console_ui, &still_open) || still_open) {
        osk_console_diag(state,
                         "action=close owner=ConsoleUI.ToggleConsole(false) "
                         "result=failed");
        return 0;
    }
    osk_console_diag(state,
                     "action=close owner=ConsoleUI.ToggleConsole(false) "
                     "result=closed");
    state->console_ui = console_ui;
    state->console_last_open = 0;
    state->console_activation_pending = 0;
    state->console_direct_input_pending = 0;
    state->console_dismissed_input = NULL;
    state->console_osk_dismissed = 0;
    state->console_reopen_osk_pending = 0;
    return 1;
}

static int osk_submit_console_owner(dfu_osk *state, const char *pending_text,
                                    size_t pending_cursor, const char *route)
{
    void *console_ui;
    void *input_field = NULL;
    void *managed_string;
    size_t text_length;
    int is_open;
    int modal_was_visible;
    char detail[256];
    const char *route_name = route ? route : "unknown";

    if (!state || !state->configured || !osk_resolve_console_contract(state)) {
        (void)snprintf(detail, sizeof(detail),
                       "action=submit result=contract-unresolved route=%s",
                       route_name);
        osk_console_diag(state, detail);
        return 0;
    }
    modal_was_visible = dfu_osk_is_visible(state);
    console_ui = osk_find_live_console_ui(state);
    if (!console_ui || !osk_read_console_open(state, console_ui, &is_open) ||
        !is_open || !state->console_input_field_field ||
        !state->api.field_get_value || !state->input_text_getter ||
        !state->console_on_submit_method || !state->api.string_new)
    {
        (void)snprintf(detail, sizeof(detail),
                       "action=submit result=owner-unavailable route=%s",
                       route_name);
        osk_console_diag(state, detail);
        return 0;
    }
    state->api.field_get_value(console_ui, state->console_input_field_field,
                               &input_field);
    if (!input_field) {
        (void)snprintf(detail, sizeof(detail),
                       "action=submit result=input-field-unavailable "
                       "route=%s",
                       route_name);
        osk_console_diag(state, detail);
        return 0;
    }
    state->console_ui = console_ui;
    state->console_input_field = input_field;
    if (pending_text) {
        if (!osk_console_set_text(state, pending_text, pending_cursor)) {
            (void)snprintf(detail, sizeof(detail),
                           "action=submit result=commit-failed route=%s",
                           route_name);
            osk_console_diag(state, detail);
            return 0;
        }
        text_length = state->preview_utf16_length;
    } else if (!osk_read_text_with_getter(
                   state, input_field, state->input_text_getter, &text_length,
                   NULL)) {
        (void)snprintf(detail, sizeof(detail),
                       "action=submit result=input-read-failed route=%s",
                       route_name);
        osk_console_diag(state, detail);
        return 0;
    }
    managed_string = state->api.string_new(state->preview);
    if (!managed_string ||
        !osk_invoke_one_void(state, state->console_on_submit_method, console_ui,
                             managed_string)) {
        (void)snprintf(
            detail, sizeof(detail),
            "action=submit owner=ConsoleUI.OnSubmit result=failed route=%s",
            route_name);
        osk_console_diag(state, detail);
        return 0;
    }
    (void)snprintf(
        detail, sizeof(detail),
        "action=submit owner=ConsoleUI.OnSubmit result=called route=%s",
        route_name);
    osk_console_diag(state, detail);
    state->console_last_open = 1;
    (void)text_length;
    /* Both physical Start and OSK Done arrive here.  The owner is reread
     * after OnSubmit so either route has exactly the same visible/model
     * post-state.  The command itself has already succeeded even if the
     * bounded post-submit reconciliation has to use its empty fallback. */
    (void)osk_console_prepare_post_submit(state, input_field,
                                          modal_was_visible, route_name);
    return 1;
}

int dfu_osk_submit_console(dfu_osk *state)
{
    return osk_submit_console_owner(state, NULL, 0, "physical-start");
}

static void osk_console_scroll_gate_diag(dfu_osk *state, int16_t raw,
                                          float normalized, int console_open,
                                          int owner_resolved,
                                          const char *gate)
{
    char detail[320];

    if (!state || !gate)
        return;
    (void)snprintf(
        detail, sizeof(detail),
        "boundary=axis-handler axis=RIGHTY raw=%d normalized=%.4f "
        "deadzone=%s osk_visible=%d console_open=%d target=console "
        "gate=%s handler=reached scroll_owner=%s",
        (int)raw, (double)normalized,
        normalized == 0.0f ? "zero" : "passed", state->model.visible,
        console_open, gate, owner_resolved ? "yes" : "no");
    osk_console_scroll_diag(state, detail);
}

int dfu_osk_handle_console_axis(dfu_osk *state, unsigned axis,
                                int16_t value)
{
    float normalized;
    int owner_resolved;
    int diagnostic_sample;

    if (!state || axis != DFU_OSK_CONSOLE_AXIS_RIGHT_Y ||
        !state->model.visible || state->target_kind != DFU_OSK_TARGET_CONSOLE)
        return 0;
    normalized = dfu_input_contract_axis(value, 0);
    diagnostic_sample = !state->console_scroll_diag_raw_valid ||
                        state->console_scroll_diag_last_raw != value;
    state->console_scroll_diag_raw_valid = 1;
    state->console_scroll_diag_last_raw = value;
    /* The render-side owner sync establishes this cached open boundary.  A
     * first axis event can still arrive immediately after modal activation,
     * so resolve it once if the cache has not been populated yet. */
    if (state->console_last_open != 1 &&
        dfu_osk_get_console_open_state(state) != 1) {
        if (diagnostic_sample)
            osk_console_scroll_gate_diag(state, value, normalized, 0, 0,
                                         "console-closed");
        osk_console_scroll_reset_motion(state);
        return 0;
    }
    owner_resolved = state->console_scroll_contract_ready &&
                     osk_bind_console_scroll_owner(state, state->console_ui);
    if (!owner_resolved) {
        if (diagnostic_sample)
            osk_console_scroll_gate_diag(state, value, normalized,
                                         state->console_last_open, 0,
                                         "owner-unavailable");
        return 1;
    }
    if (diagnostic_sample)
        osk_console_scroll_gate_diag(
            state, value, normalized, state->console_last_open, 1,
            normalized == 0.0f ? "deadzone-zero" : "axis-accepted");
    if (normalized == 0.0f) {
        if (state->console_scroll_axis_y != 0.0f)
            osk_console_scroll_reset_motion(state);
        return 1;
    }
    if (state->console_scroll_axis_y != normalized) {
        state->console_scroll_axis_y = normalized;
        state->console_scroll_last_ns = 0;
        state->console_scroll_value_valid = 0;
        state->console_scroll_value_needs_read = 1;
    } else if (!state->console_scroll_value_valid) {
        /* A duplicate SDL joystick/controller event may be the only retry
         * after a transient managed getter failure; retry on the next event,
         * never on every frame. */
        state->console_scroll_value_needs_read = 1;
    }
    return 1;
}

int dfu_osk_handle_console_button(dfu_osk *state, int button, int down)
{
    uint32_t button_mask;
    int console_open;

    if (!state || button < 0 || button >= DFU_OSK_BUTTON_COUNT)
        return 0;
    button_mask = UINT32_C(1) << (unsigned)button;
    if (state->console_release_fence_mask & button_mask) {
        if (!down) {
            state->console_release_fence_mask &= ~button_mask;
            state->suppressed_release_mask &= ~button_mask;
        }
        return 1;
    }
    if (!down || dfu_osk_is_visible(state) ||
        (button != DFU_OSK_BUTTON_A && button != DFU_OSK_BUTTON_B &&
         button != DFU_OSK_BUTTON_START))
        return 0;
    console_open = dfu_osk_get_console_open_state(state);
    if (console_open != 1) {
        osk_console_diag(state, button == DFU_OSK_BUTTON_A
                                  ? "action=A result=owner-not-open"
                                  : button == DFU_OSK_BUTTON_B
                                        ? "action=B result=owner-not-open"
                                        : "action=START result=owner-not-open");
        return 0;
    }

    state->console_release_fence_mask |= button_mask;
    state->suppressed_release_mask |= button_mask;
    switch (button) {
    case DFU_OSK_BUTTON_A:
        /* This is a direct owner InputField target, not a pointer click. It
         * must bypass the DaggerfallUI snap selection and its A edge
         * must not activate the first OSK key. */
        state->console_activation_pending = 1;
        state->console_direct_input_pending = 1;
        state->console_dismissed_input = NULL;
        state->console_osk_dismissed = 0;
        state->console_reopen_osk_pending = 0;
        if (!osk_sync_console_focus(state, 0) &&
            !dfu_osk_is_visible(state)) {
            state->console_activation_pending = 1;
            state->console_direct_input_pending = 1;
        }
        osk_console_diag(state,
                         dfu_osk_is_visible(state)
                             ? "action=A owner=ConsoleUI.inputField "
                               "route=ActivateInputField result=osk-open"
                             : "action=A owner=ConsoleUI.inputField "
                               "route=ActivateInputField result=osk-not-open");
        return 1;
    case DFU_OSK_BUTTON_B:
        /* The owner B route is ConsoleController's Back-button path.  Invoke
         * the same ConsoleUI.ToggleConsole(false) boundary directly so the
         * transition is visible to the owner in its frame and restores the
         * pause state exactly as physical B does. */
        (void)dfu_osk_close_console(state);
        return 1;
    case DFU_OSK_BUTTON_START:
        /* Start is an explicit controller submit while the OSK is hidden;
         * command execution remains entirely in ConsoleController. */
        (void)dfu_osk_submit_console(state);
        return 1;
    default:
        return 1;
    }
}

void dfu_osk_clear_console_release_fences(dfu_osk *state)
{
    if (!state)
        return;
    state->console_release_fence_mask = 0;
}

/* The transport keeps a "swallow until release" latch for the button that
 * closed a modal, so that button's UP never reaches dfu_osk_handle_button().
 * The OSK release fence therefore stayed set after the close and ate the next
 * physical DOWN as a duplicate of the finished modal.  The transport clears
 * the fences here on the release it swallows. */
void dfu_osk_release_transport_fence(dfu_osk *state, int button)
{
    uint32_t button_mask;

    if (!state || button < 0 || button >= DFU_OSK_BUTTON_COUNT)
        return;
    button_mask = UINT32_C(1) << (unsigned)button;
    state->suppressed_release_mask &= ~button_mask;
    state->console_release_fence_mask &= ~button_mask;
    state->native_text_release_fence_mask &= ~button_mask;
}

static void osk_diag_read_last_input(dfu_osk *state, uint16_t *last_character,
                                     int32_t *last_key_code,
                                     int *character_known, int *key_known)
{
    void *dfu_instance = NULL;
    void *boxed;
    void *unboxed;
    int ok;

    if (character_known)
        *character_known = 0;
    if (key_known)
        *key_known = 0;
    if (last_character)
        *last_character = 0;
    if (last_key_code)
        *last_key_code = 0;
    if (!state || !state->api.field_static_get_value ||
        !state->api.object_unbox || !state->dfu_instance_field)
        return;
    state->api.field_static_get_value(state->dfu_instance_field,
                                      &dfu_instance);
    if (!dfu_instance)
        return;

    if (state->last_character_typed_method) {
        boxed = osk_invoke(state, state->last_character_typed_method,
                           dfu_instance, &ok);
        unboxed = ok && boxed ? state->api.object_unbox(boxed) : NULL;
        if (unboxed && last_character) {
            memcpy(last_character, unboxed, sizeof(*last_character));
            if (character_known)
                *character_known = 1;
        }
    }
    if (state->last_key_code_method) {
        boxed = osk_invoke(state, state->last_key_code_method, dfu_instance,
                           &ok);
        unboxed = ok && boxed ? state->api.object_unbox(boxed) : NULL;
        if (unboxed && last_key_code) {
            memcpy(last_key_code, unboxed, sizeof(*last_key_code));
            if (key_known)
                *key_known = 1;
        }
    }
}

static int osk_owner_diag_can_emit(const dfu_osk *state)
{
    return state && osk_owner_diag_enabled() &&
           state->owner_diag_count < DFU_OSK_OWNER_DIAG_MAX_RECORDS;
}

static void osk_owner_diag_emit_manager(
    dfu_osk *state, uint64_t sequence, const char *phase, const char *result,
    size_t input_length, size_t input_utf16_length, uint64_t input_hash)
{
    char detail[384];

    if (!osk_owner_diag_can_emit(state) || !phase || !result)
        return;
    ++state->owner_diag_count;
    (void)snprintf(
        detail, sizeof(detail),
        "seq=%" PRIu64 " event=MANAGER_ON_DUMMY_INPUT_CHANGED phase=%s "
        "input_length=%zu input_utf16_length=%zu input_hash=%016" PRIx64
        " manager_callback=%s",
        sequence, phase, input_length, input_utf16_length, input_hash, result);
    dfu_diag_emit("osk-owner-input", detail);
}

static const char *osk_owner_diag_text_relation(const dfu_osk *state,
                                                size_t length, uint64_t hash)
{
    if (!state)
        return "UNKNOWN";
    if (length == state->owner_diag_expected_length &&
        hash == state->owner_diag_expected_hash)
        return "EXPECTED";
    if (length == state->owner_diag_previous_length &&
        hash == state->owner_diag_previous_hash)
        return "PREVIOUS";
    if (length == 0)
        return "EMPTY";
    return "OTHER";
}

static const char *osk_owner_diag_transition(const dfu_osk *state,
                                             size_t length, uint64_t hash)
{
    if (!state || !state->owner_diag_last_observed)
        return "INITIAL";
    if (length == state->owner_diag_last_length &&
        hash == state->owner_diag_last_hash)
        return "UNCHANGED";
    if (length < state->owner_diag_last_length)
        return "DECREASED";
    return "CHANGED";
}

static void osk_owner_diag_emit_sample(dfu_osk *state, uint64_t frame,
                                       size_t text_length,
                                       size_t cursor_position,
                                       uint64_t text_hash)
{
    uint16_t last_character = 0;
    int32_t last_key_code = 0;
    int character_known = 0;
    int key_known = 0;
    char character_text[32];
    char key_text[32];
    char detail[768];
    const char *relation;
    const char *transition;

    if (!state || !state->owner_diag_pending ||
        state->owner_diag_sample_count >= DFU_OSK_OWNER_DIAG_MAX_SAMPLES)
        return;
    ++state->owner_diag_sample_count;
    osk_diag_read_last_input(state, &last_character, &last_key_code,
                             &character_known, &key_known);
    if (!character_known)
        (void)snprintf(character_text, sizeof(character_text), "UNKNOWN");
    else if (last_character == 0)
        (void)snprintf(character_text, sizeof(character_text), "NONE");
    else
        (void)snprintf(character_text, sizeof(character_text), "%u",
                       (unsigned)last_character);
    if (!key_known)
        (void)snprintf(key_text, sizeof(key_text), "UNKNOWN");
    else if (last_key_code == 0)
        (void)snprintf(key_text, sizeof(key_text), "NONE");
    else
        (void)snprintf(key_text, sizeof(key_text), "%" PRId32,
                       last_key_code);
    relation = osk_owner_diag_text_relation(state, text_length, text_hash);
    transition = osk_owner_diag_transition(state, text_length, text_hash);
    if (osk_owner_diag_can_emit(state)) {
        ++state->owner_diag_count;
        (void)snprintf(
            detail, sizeof(detail),
            "seq=%" PRIu64 " event=OWNER_SAMPLE frame=%" PRIu64
            " sample=%u owner_text_length=%zu owner_cursor=%zu "
            "expected_text_length=%zu expected_cursor=%zu "
            "previous_text_length=%zu previous_cursor=%zu "
            "owner_text_relation=%s owner_transition=%s "
            "owner_text_hash=%016" PRIx64
            " DaggerfallUI.LastCharacterTyped=%s "
            "DaggerfallUI.LastKeyCode=%s",
            state->owner_diag_sequence, frame, state->owner_diag_sample_count,
            text_length, cursor_position, state->owner_diag_expected_length,
            state->owner_diag_expected_cursor, state->owner_diag_previous_length,
            state->owner_diag_previous_cursor, relation, transition, text_hash,
            character_text, key_text);
        dfu_diag_emit("osk-owner-input", detail);
    }
    state->owner_diag_last_length = text_length;
    state->owner_diag_last_hash = text_hash;
    state->owner_diag_last_observed = 1;
    if (state->owner_diag_sample_count >= DFU_OSK_OWNER_DIAG_MAX_SAMPLES)
        state->owner_diag_pending = 0;
}

static size_t osk_read_max_characters(dfu_osk *state, void *textbox)
{
    void *value;
    void *unboxed;
    int32_t maximum;

    value = osk_invoke(state, state->max_characters_getter, textbox, NULL);
    if (value) {
        unboxed = state->api.object_unbox(value);
        if (unboxed) {
            memcpy(&maximum, unboxed, sizeof(maximum));
            if (maximum > 0)
                return (size_t)maximum;
        }
    }
    /* This is the exact owner TextBox default, retained only as a bounded
     * fallback if a transient boxed getter result is unavailable. */
    return 31u;
}

static int osk_read_focused_textbox(dfu_osk *state, void **out_textbox)
{
    void *dfu_instance = NULL;
    void *ui_manager = NULL;
    void *top_window;
    void *focus_control;
    void *klass;
    int ok;

    if (!state || !out_textbox || !state->dfu_instance_field ||
        !state->dfu_ui_manager_field || !state->top_window_method ||
        !state->focus_control_method || !state->api.field_static_get_value ||
        !state->api.field_get_value || !state->api.object_get_class) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_NOT_REACHED,
                       "focus-control", "result=not-reached reason=members");
        return 0;
    }
    state->api.field_static_get_value(state->dfu_instance_field,
                                      &dfu_instance);
    if (!dfu_instance) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_NOT_REACHED,
                       "focus-control",
                       "result=not-reached reason=dfu-instance");
        return 0;
    }
    state->api.field_get_value(dfu_instance, state->dfu_ui_manager_field,
                               &ui_manager);
    if (!ui_manager) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_NOT_REACHED,
                       "focus-control", "result=not-reached reason=ui-manager");
        return 0;
    }
    top_window = osk_invoke(state, state->top_window_method, ui_manager, &ok);
    if (!ok || !top_window) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_NOT_REACHED,
                       "focus-control", "result=not-reached reason=top-window");
        return 0;
    }
    osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_ENTERED,
                   "focus-control", "result=entered");
    focus_control = osk_invoke(state, state->focus_control_method, top_window,
                               &ok);
    if (!ok) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_EXCEPTION,
                       "focus-control", "result=exception");
        return 0;
    }
    if (!focus_control) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_NULL,
                       "focus-control", "result=null");
        return 0;
    }
    klass = state->api.object_get_class(focus_control);
    if (!klass || klass != state->textbox_class) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_WRONG_CLASS,
                       "focus-control", "result=non-textbox");
        return 0;
    }
    osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_TEXTBOX,
                   "focus-control", "result=textbox");
    if (state->readonly_getter && state->api.runtime_invoke &&
        state->api.object_unbox) {
        int readonly_ok = 0;
        void *readonly_value = osk_invoke(state, state->readonly_getter,
                                          focus_control, &readonly_ok);
        if (readonly_ok && readonly_value) {
            void *unboxed = state->api.object_unbox(readonly_value);
            if (unboxed) {
                unsigned char readonly = 0;
                memcpy(&readonly, unboxed, sizeof(readonly));
                if (readonly) {
                    osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_READONLY,
                                   "focus-control", "result=readonly");
                    return 0;
                }
            }
        }
    }
    osk_focus_note(state, DFU_OSK_FOCUS_DIAG_TEXTBOX_FOCUSED,
                   "textbox-activation", "result=focused");
    *out_textbox = focus_control;
    return 1;
}

int dfu_osk_focus_numeric_input_message_box(dfu_osk *state)
{
    void *top_window = NULL;
    void *textbox = NULL;

    if (!state || !state->window_set_focus_method ||
        !osk_find_standard_numeric_input_message_box(state, &top_window,
                                                     &textbox))
        return 0;
    return osk_invoke_one_void(state, state->window_set_focus_method,
                               top_window, textbox);
}

static void osk_diag_read_current_textbox(dfu_osk *state, void *manager)
{
    void *textbox = NULL;

    if (!state || !manager || !state->current_textbox_field ||
        !state->api.field_get_value)
        return;
    state->api.field_get_value(manager, state->current_textbox_field,
                               &textbox);
    if (textbox)
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_CURRENT_ASSIGNED,
                       "currentTextbox", "result=assigned");
    else
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_CURRENT_NULL,
                       "currentTextbox", "result=null");
}

static void osk_close_visual_state(dfu_osk *state)
{
    if (!state)
        return;
    dfu_osk_model_close(&state->model);
    state->manager = NULL;
    state->textbox = NULL;
    state->console_ui = NULL;
    state->console_input_field = NULL;
    osk_console_scroll_clear_owner(state);
    state->console_dismissed_input = NULL;
    state->console_osk_dismissed = 0;
    state->console_reopen_osk_pending = 0;
    state->target_kind = DFU_OSK_TARGET_NONE;
    state->textbox_numeric = 0;
    state->preview[0] = '\0';
    state->preview_length = 0;
    state->preview_utf16_length = 0;
    state->preview_cursor_position = 0;
    state->cancel_preview[0] = '\0';
    state->cancel_preview_length = 0;
    state->cancel_preview_utf16_length = 0;
    state->cancel_cursor_position = 0;
    state->suppressed_release_mask = 0;
    osk_owner_diag_clear_pending(state);
    osk_modal_diag_reset_event(state);
}

int dfu_osk_sync_managed_focus(dfu_osk *state, uint64_t frame)
{
    void *manager;
    void *active_value;
    void *active_unboxed;
    unsigned char active = 0;
    void *textbox = NULL;
    void *focused_textbox = NULL;
    void *input_message_box_window = NULL;
    void *input_message_box_textbox = NULL;
    size_t text_length;
    size_t cursor_position;
    size_t maximum;
    uint64_t owner_hash = 0;
    void *previous_textbox;
    int numeric = 0;
    int previous_numeric;
    char normalized[DFU_OSK_PREVIEW_CAPACITY];
    size_t normalized_length;
    size_t normalized_cursor;
    int ok;

    if (!state)
        return 0;
    if (!state->configured || !osk_resolve_managed_contract(state)) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_NOT_REACHED,
                       "focus-control",
                       "result=not-reached reason=managed-contract");
        return 0;
    }
    /* A native-text session (controller-settings profile name) has no managed
     * TouchscreenKeyboardManager owner.  The managed walk below would find no
     * active textbox and force-close it as a cancel on the next frame. */
    if (state->target_kind == DFU_OSK_TARGET_NATIVE_TEXT &&
        state->model.visible)
        return 0;
    /* The owner console is a separate UnityEngine.UI.InputField boundary.
     * Give it first refusal only when its own live ConsoleUI/InputField
     * contract is present; ordinary DFU TextBox focus remains unchanged. */
    if (osk_sync_console_focus(state, frame))
        return 1;
    if (state->target_kind == DFU_OSK_TARGET_CONSOLE)
        state->target_kind = DFU_OSK_TARGET_NONE;
    manager = osk_invoke(state, state->instance_method, NULL, &ok);
    if (!ok || !manager) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_FOCUS_NOT_REACHED,
                       "focus-control",
                       "result=not-reached reason=manager-instance");
        dfu_osk_force_close(state);
        osk_note(state, DFU_OSK_STATUS_WAITING,
                 "state=waiting TouchscreenKeyboardManager.Instance");
        return 0;
    }
    active_value = osk_invoke(state, state->active_method, manager, &ok);
    if (!ok || !active_value) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_ACTIVE_INVOKE_FAILED,
                       "IsKeyboardActive", "result=invoke-failed");
        dfu_osk_force_close(state);
        return 0;
    }
    active_unboxed = state->api.object_unbox(active_value);
    if (!active_unboxed) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_ACTIVE_UNBOX_FAILED,
                       "IsKeyboardActive", "result=unbox-failed");
        dfu_osk_force_close(state);
        return 0;
    }
    memcpy(&active, active_unboxed, sizeof(active));
    osk_focus_note(state, active ? DFU_OSK_FOCUS_DIAG_ACTIVE_TRUE
                                 : DFU_OSK_FOCUS_DIAG_ACTIVE_FALSE,
                   "IsKeyboardActive",
                   active ? "result=true" : "result=false");
    if (!active) {
        int input_message_box_owner;

        input_message_box_owner = osk_find_input_message_box(
            state, &input_message_box_window, &input_message_box_textbox);
        if (input_message_box_owner) {
            /* The same managed popup object may be reused for a later
             * activation.  Completion/cancel clears this pointer; seeing it
             * again therefore starts a fresh one-shot session even when the
             * inherited TextBox object is also reused. */
            if (state->input_message_box_session_owner !=
                input_message_box_window) {
                state->input_message_box_session_owner =
                    input_message_box_window;
                state->input_message_box_open_requested = 0;
                state->focus_request = NULL;
            }
        }
        if (!osk_read_focused_textbox(state, &focused_textbox)) {
            void *fallback_top_window = NULL;
            void *fallback_textbox = NULL;

            /* Some standard input message boxes become TopWindow before
             * UserInterfaceWindow.FocusControl is assigned.  Admit the
             * common inherited TextBox contract directly, set its managed
             * focus, and continue through the ordinary ToggleKeyboardOn
             * lifecycle.  Custom TextBox owners fail closed. */
            if (!input_message_box_owner) {
                dfu_osk_force_close(state);
                osk_note(state, DFU_OSK_STATUS_HIDDEN,
                         "state=hidden owner-keyboard=off");
                return 0;
            }
            fallback_top_window = input_message_box_window;
            fallback_textbox = input_message_box_textbox;
            if (state->focus_request != fallback_textbox &&
                !state->input_message_box_open_requested &&
                !osk_invoke_one_void(state, state->window_set_focus_method,
                                     fallback_top_window, fallback_textbox)) {
                dfu_osk_force_close(state);
                osk_note(state, DFU_OSK_STATUS_UNAVAILABLE,
                         "state=unavailable input-popup-focus-exception");
                return 0;
            }
            focused_textbox = fallback_textbox;
        }
        if (state->model.visible)
            osk_close_visual_state(state);
        if (state->focus_request != focused_textbox &&
            !(input_message_box_owner &&
              state->input_message_box_open_requested)) {
            osk_focus_note(state, DFU_OSK_FOCUS_DIAG_TOGGLE_ENTERED,
                           "ToggleKeyboardOn", "result=entered");
            osk_focus_note(state, DFU_OSK_FOCUS_DIAG_NATIVE_OPEN_REQUESTED,
                           "native-osk-open",
                           "result=requested-via-ToggleKeyboardOn");
            if (input_message_box_owner)
                state->input_message_box_open_requested = 1;
            if (!osk_invoke_one_void(state, state->toggle_on_method, manager,
                                     focused_textbox)) {
                osk_focus_note(state, DFU_OSK_FOCUS_DIAG_TOGGLE_EXCEPTION,
                               "ToggleKeyboardOn", "result=exception");
                state->focus_request = NULL;
                osk_note(state, DFU_OSK_STATUS_UNAVAILABLE,
                         "state=unavailable ToggleKeyboardOn-exception");
                return 0;
            }
            osk_focus_note(state, DFU_OSK_FOCUS_DIAG_TOGGLE_RETURNED,
                           "ToggleKeyboardOn", "result=returned");
            /* This read is diagnostic-only.  It captures whether the owner
             * assigned currentTextbox during ToggleKeyboardOn, even if the
             * later IsKeyboardActive poll never becomes true. */
            osk_diag_read_current_textbox(state, manager);
            state->focus_request = focused_textbox;
            osk_note(state, DFU_OSK_STATUS_WAITING,
                     "state=waiting owner-keyboard-open");
        }
        return 0;
    }
    state->focus_request = NULL;
    state->api.field_get_value(manager, state->current_textbox_field,
                               &textbox);
    if (!textbox) {
        osk_focus_note(state, DFU_OSK_FOCUS_DIAG_CURRENT_NULL,
                       "currentTextbox", "result=null");
        dfu_osk_force_close(state);
        return 0;
    }
    osk_focus_note(state, DFU_OSK_FOCUS_DIAG_CURRENT_ASSIGNED,
                   "currentTextbox", "result=assigned");
    if (osk_find_input_message_box(state, &input_message_box_window,
                                   &input_message_box_textbox) &&
        input_message_box_textbox == textbox) {
        state->input_message_box_session_owner = input_message_box_window;
        state->input_message_box_open_requested = 1;
    }
    previous_textbox = state->textbox;
    if (previous_textbox != textbox)
        osk_owner_diag_clear_pending(state);
    if (!osk_read_text(state, textbox, &text_length, &owner_hash)) {
        dfu_osk_force_close(state);
        return 0;
    }
    cursor_position = osk_read_cursor(state, textbox, text_length);
    osk_owner_diag_emit_sample(state, frame, text_length, cursor_position,
                               owner_hash);
    maximum = osk_read_max_characters(state, textbox);
    if (state->numeric_getter &&
        !osk_read_boxed_bool(state, state->numeric_getter, textbox, &numeric))
        numeric = 0;
    previous_numeric = state->textbox_numeric;
    state->manager = manager;
    state->textbox = textbox;
    state->console_ui = NULL;
    state->console_input_field = NULL;
    state->target_kind = DFU_OSK_TARGET_TEXTBOX;
    if (numeric) {
        if (!osk_canonicalize_decimal(
                state->preview, state->preview_length, cursor_position,
                normalized, sizeof(normalized), &normalized_length,
                &normalized_cursor)) {
            dfu_osk_force_close(state);
            return 0;
        }
        if (normalized_length != state->preview_length ||
            normalized_cursor != cursor_position ||
            memcmp(normalized, state->preview, normalized_length) != 0) {
            if (!osk_set_textbox_text(state, normalized, normalized_cursor)) {
                dfu_osk_force_close(state);
                osk_note(state, DFU_OSK_STATUS_INPUT_UNAVAILABLE,
                         "state=input-unavailable numeric-canonicalization");
                return 0;
            }
            memcpy(state->preview, normalized, normalized_length + 1u);
            state->preview_length = normalized_length;
            state->preview_utf16_length = normalized_length;
            text_length = normalized_length;
            cursor_position = normalized_cursor;
        }
    }
    state->textbox_numeric = numeric;
    state->preview_cursor_position = cursor_position;
    if (!state->model.visible || previous_textbox != textbox ||
        previous_numeric != numeric) {
        /* A newly opened modal starts with no physical-button fence or
         * repeat metadata from the previous text-entry instance. */
        osk_owner_diag_clear_pending(state);
        state->suppressed_release_mask = 0;
        osk_modal_diag_reset_event(state);
        if (numeric) {
            memcpy(state->cancel_preview, state->preview,
                   state->preview_length + 1u);
            state->cancel_preview_length = state->preview_length;
            state->cancel_preview_utf16_length = state->preview_utf16_length;
            state->cancel_cursor_position = cursor_position;
        } else {
            state->cancel_preview[0] = '\0';
            state->cancel_preview_length = 0;
            state->cancel_preview_utf16_length = 0;
            state->cancel_cursor_position = 0;
        }
        dfu_osk_model_open_mode(&state->model, text_length, cursor_position,
                                maximum, numeric);
    } else {
        dfu_osk_model_set_text_state(&state->model, text_length,
                                     cursor_position, maximum);
    }
    osk_note(state, DFU_OSK_STATUS_ACTIVE,
             "state=active owner=TouchscreenKeyboardManager");
    return 1;
}

void dfu_osk_force_close(dfu_osk *state)
{
    if (!state)
        return;
    if (state->target_kind == DFU_OSK_TARGET_NATIVE_TEXT &&
        state->model.visible && !state->native_text_result_pending) {
        state->native_text_result_pending = 1;
        state->native_text_result_accepted = 0;
        state->native_text_result_length = 0u;
        state->native_text_result[0] = '\0';
    }
    dfu_osk_model_close(&state->model);
    state->manager = NULL;
    state->textbox = NULL;
    state->console_ui = NULL;
    state->console_input_field = NULL;
    osk_console_scroll_clear_owner(state);
    state->console_dismissed_input = NULL;
    state->console_osk_dismissed = 0;
    state->console_reopen_osk_pending = 0;
    state->target_kind = DFU_OSK_TARGET_NONE;
    state->console_activation_pending = 0;
    state->console_direct_input_pending = 0;
    state->focus_request = NULL;
    osk_clear_input_message_box_session(state);
    state->suppressed_release_mask = 0;
    state->native_text_release_fence_mask = 0;
    state->textbox_numeric = 0;
    state->preview[0] = '\0';
    state->preview_length = 0;
    state->preview_utf16_length = 0;
    state->preview_cursor_position = 0;
    state->cancel_preview[0] = '\0';
    state->cancel_preview_length = 0;
    state->cancel_preview_utf16_length = 0;
    state->cancel_cursor_position = 0;
    osk_owner_diag_clear_pending(state);
    osk_modal_diag_reset_event(state);
}

static int osk_send_text(dfu_osk *state, uint32_t value)
{
    char text[DFU_OSK_PREVIEW_CAPACITY];
    char canonical[DFU_OSK_PREVIEW_CAPACITY];
    size_t length;
    size_t utf16_length;
    size_t previous_length;
    size_t previous_cursor;
    size_t expected_cursor;
    size_t inserted_units;
    uint64_t previous_hash;
    uint64_t input_hash;
    uint64_t sequence = 0;
    int owner_diag;
    void *managed_string;
    int callback_ok;

    if (!state || value == 0)
        return 0;
    state->modal_diag_control_input = DFU_OSK_CONTROL_INPUT_NOT_USED;
    state->modal_diag_selection = DFU_OSK_SELECTION_NOT_CALLED;
    state->modal_diag_expected_cursor = 0;
    state->modal_diag_owner_keycode = -1;
    state->modal_diag_inject_char = (int)value;
    owner_diag = osk_owner_diag_enabled();
    if (owner_diag)
        sequence = ++state->owner_diag_sequence;
    if (!osk_build_inserted_text(state, value, text, sizeof(text), &length,
                                 &utf16_length)) {
        state->modal_diag_owner_input = DFU_OSK_OWNER_INPUT_NOT_CALLED;
        if (owner_diag)
            osk_owner_diag_emit_manager(state, sequence, "NOT_REACHED",
                                        "NOT_CALLED", 0, 0, 0);
        osk_note(state, DFU_OSK_STATUS_INPUT_UNAVAILABLE,
                 "state=input-unavailable owner-text-mirror");
        return 0;
    }
    previous_length = state->preview_utf16_length;
    previous_cursor = state->model.cursor_position;
    inserted_units = value > 0xffffu ? 2u : 1u;
    expected_cursor = previous_cursor + inserted_units;
    if (expected_cursor > utf16_length)
        expected_cursor = utf16_length;
    if (state->textbox_numeric) {
        if (value < (uint32_t)'0' || value > (uint32_t)'9' ||
            !osk_canonicalize_decimal(
                text, length, expected_cursor, canonical, sizeof(canonical),
                &length, &expected_cursor)) {
            state->modal_diag_owner_input = DFU_OSK_OWNER_INPUT_NOT_CALLED;
            return 0;
        }
        memcpy(text, canonical, length + 1u);
        utf16_length = length;
    }
    state->modal_diag_expected_cursor = expected_cursor;
    previous_hash = osk_hash_utf8(state->preview, state->preview_length);
    input_hash = osk_hash_utf8(text, length);
    if (state->target_kind == DFU_OSK_TARGET_CONSOLE) {
        if (!osk_console_set_text(state, text, expected_cursor)) {
            state->modal_diag_owner_input = DFU_OSK_OWNER_INPUT_EXCEPTION;
            osk_note(state, DFU_OSK_STATUS_INPUT_UNAVAILABLE,
                     "state=input-unavailable ConsoleUI.SetInputText");
            return 0;
        }
        state->modal_diag_owner_input = DFU_OSK_OWNER_INPUT_CALLED_RETURNED;
        state->modal_diag_selection = DFU_OSK_SELECTION_CALL_RETURNED;
        memcpy(state->preview, text, length + 1u);
        state->preview_length = length;
        state->preview_utf16_length = utf16_length;
        state->preview_cursor_position = expected_cursor;
        return 1;
    }
    if (!state->manager || !state->textbox ||
        !state->manager_input_changed_method ||
        !state->set_cursor_position_method || !state->api.string_new) {
        state->modal_diag_owner_input = DFU_OSK_OWNER_INPUT_UNRESOLVED;
        state->modal_diag_selection = DFU_OSK_SELECTION_UNRESOLVED;
        if (owner_diag)
            osk_owner_diag_emit_manager(state, sequence, "NOT_REACHED",
                                        "UNRESOLVED", length, utf16_length,
                                        input_hash);
        osk_note(state, DFU_OSK_STATUS_INPUT_UNAVAILABLE,
                 "state=input-unavailable owner-text-callback");
        return 0;
    }
    managed_string = state->api.string_new(text);
    if (!managed_string) {
        state->modal_diag_owner_input = DFU_OSK_OWNER_INPUT_NOT_CALLED;
        if (owner_diag)
            osk_owner_diag_emit_manager(state, sequence, "NOT_REACHED",
                                        "NOT_CALLED", length, utf16_length,
                                        input_hash);
        return 0;
    }
    if (owner_diag)
        osk_owner_diag_emit_manager(state, sequence, "CALL_ENTERED", "RESOLVED",
                                    length, utf16_length, input_hash);
    callback_ok = osk_invoke_one_void(state,
                                      state->manager_input_changed_method,
                                      state->manager, managed_string);
    if (!callback_ok) {
        state->modal_diag_owner_input = DFU_OSK_OWNER_INPUT_EXCEPTION;
        if (owner_diag)
            osk_owner_diag_emit_manager(state, sequence, "CALL_FAILED",
                                        "EXCEPTION", length, utf16_length,
                                        input_hash);
        osk_note(state, DFU_OSK_STATUS_INPUT_UNAVAILABLE,
                 "state=input-unavailable owner-text-callback-exception");
        return 0;
    }
    state->modal_diag_owner_input = DFU_OSK_OWNER_INPUT_CALLED_RETURNED;
    if (owner_diag)
        osk_owner_diag_emit_manager(state, sequence, "CALL_RETURNED",
                                    "CALLED_RETURNED", length, utf16_length,
                                    input_hash);
    state->modal_diag_selection = DFU_OSK_SELECTION_CALL_ENTERED;
    {
        int32_t owner_cursor = (int32_t)expected_cursor;

        if (!osk_invoke_one_void(state, state->set_cursor_position_method,
                                 state->textbox, &owner_cursor)) {
            state->modal_diag_selection = DFU_OSK_SELECTION_EXCEPTION;
            osk_note(state, DFU_OSK_STATUS_INPUT_UNAVAILABLE,
                     "state=input-unavailable owner-cursor-setter-exception");
            return 0;
        }
    }
    state->modal_diag_selection = DFU_OSK_SELECTION_CALL_RETURNED;
    memcpy(state->preview, text, length + 1u);
    state->preview_length = length;
    state->preview_utf16_length = utf16_length;
    state->preview_cursor_position = expected_cursor;
    if (owner_diag) {
        state->owner_diag_pending = 1;
        state->owner_diag_sample_count = 0;
        state->owner_diag_previous_length = previous_length;
        state->owner_diag_previous_cursor = previous_cursor;
        state->owner_diag_previous_hash = previous_hash;
        state->owner_diag_expected_length = utf16_length;
        state->owner_diag_expected_cursor = expected_cursor;
        state->owner_diag_expected_hash = input_hash;
        state->owner_diag_last_length = 0;
        state->owner_diag_last_hash = 0;
        state->owner_diag_last_observed = 0;
    }
    return 1;
}

static int osk_send_key(dfu_osk *state, int keycode)
{
    int32_t owner_keycode;
    uint8_t down = 1;
    uint8_t up = 0;
    void *dfu_instance = NULL;
    void *parameters[2];
    void *exception = NULL;

    if (!state)
        return 0;
    state->modal_diag_inject_key = keycode;
    switch (keycode) {
    case DFU_ANDROID_KEYCODE_ENTER:
        owner_keycode = 13; /* UnityEngine.KeyCode.Return. */
        break;
    case DFU_ANDROID_KEYCODE_DEL:
        owner_keycode = 8; /* UnityEngine.KeyCode.Backspace. */
        break;
    case DFU_ANDROID_KEYCODE_DPAD_LEFT:
        owner_keycode = 276; /* UnityEngine.KeyCode.LeftArrow. */
        break;
    case DFU_ANDROID_KEYCODE_DPAD_RIGHT:
        owner_keycode = 275; /* UnityEngine.KeyCode.RightArrow. */
        break;
    default:
        owner_keycode = 0;
        break;
    }
    state->modal_diag_owner_keycode = owner_keycode;
    if (state->target_kind == DFU_OSK_TARGET_CONSOLE) {
        state->modal_diag_control_input =
            DFU_OSK_CONTROL_INPUT_CALL_ENTERED;
        if (keycode == DFU_ANDROID_KEYCODE_DEL) {
            char text[DFU_OSK_PREVIEW_CAPACITY];
            size_t cursor_offset;
            size_t previous_offset;
            uint32_t codepoint;
            size_t removed_units;
            size_t new_cursor;

            if (state->model.cursor_position == 0 ||
                state->preview_utf16_length != state->model.text_length)
                return 1;
            cursor_offset = osk_utf8_offset_for_utf16(
                state->preview, state->preview_length,
                state->model.cursor_position);
            previous_offset = osk_utf8_previous_offset(
                state->preview, cursor_offset, state->model.cursor_position);
            if (previous_offset >= cursor_offset ||
                osk_utf8_decode(state->preview, cursor_offset, previous_offset,
                                &codepoint) == 0)
                return 1;
            removed_units = codepoint > 0xffffu ? 2u : 1u;
            memcpy(text, state->preview, previous_offset);
            memcpy(text + previous_offset, state->preview + cursor_offset,
                   state->preview_length - cursor_offset + 1u);
            new_cursor = state->model.cursor_position >= removed_units
                             ? state->model.cursor_position - removed_units
                             : 0;
            if (!osk_console_set_text(state, text, new_cursor)) {
                state->modal_diag_control_input =
                    DFU_OSK_CONTROL_INPUT_EXCEPTION;
                return 0;
            }
        } else if (keycode == DFU_ANDROID_KEYCODE_DPAD_LEFT) {
            if (state->model.cursor_position > 0 &&
                !osk_console_set_cursor(state,
                                        state->model.cursor_position - 1u)) {
                state->modal_diag_control_input =
                    DFU_OSK_CONTROL_INPUT_EXCEPTION;
                return 0;
            }
        } else if (keycode == DFU_ANDROID_KEYCODE_DPAD_RIGHT) {
            if (state->model.cursor_position < state->model.text_length &&
                !osk_console_set_cursor(state,
                                        state->model.cursor_position + 1u)) {
                state->modal_diag_control_input =
                    DFU_OSK_CONTROL_INPUT_EXCEPTION;
                return 0;
            }
        } else if (keycode == DFU_ANDROID_KEYCODE_ENTER) {
            /* Console OSK Done has the same owner-backed semantics as the
             * proven hidden-console Start route: commit the native buffer,
             * then invoke ConsoleUI.OnSubmit exactly once.  Normal DFU
             * TextBox Done remains on the separate path below. */
            if (!osk_submit_console_owner(state, state->preview,
                                           state->model.cursor_position,
                                           "osk-done")) {
                state->modal_diag_control_input =
                    DFU_OSK_CONTROL_INPUT_EXCEPTION;
                return 0;
            }
        }
        state->modal_diag_control_input = DFU_OSK_CONTROL_INPUT_CALL_RETURNED;
        return 1;
    }
    if (owner_keycode == 0 || !state->on_key_press_method ||
        !state->dfu_instance_field || !state->api.field_static_get_value ||
        !state->api.runtime_invoke) {
        state->modal_diag_control_input =
            DFU_OSK_CONTROL_INPUT_UNRESOLVED;
        osk_note(state, DFU_OSK_STATUS_INPUT_UNAVAILABLE,
                 "state=input-unavailable DaggerfallUI.OnKeyPress");
        return 0;
    }
    state->api.field_static_get_value(state->dfu_instance_field,
                                      &dfu_instance);
    if (!dfu_instance) {
        state->modal_diag_control_input =
            DFU_OSK_CONTROL_INPUT_UNRESOLVED;
        return 0;
    }
    parameters[0] = &owner_keycode;
    parameters[1] = &down;
    state->modal_diag_control_input =
        DFU_OSK_CONTROL_INPUT_CALL_ENTERED;
    (void)state->api.runtime_invoke(state->on_key_press_method, dfu_instance,
                                    parameters, &exception);
    if (exception) {
        state->modal_diag_control_input = DFU_OSK_CONTROL_INPUT_EXCEPTION;
        return 0;
    }
    parameters[1] = &up;
    exception = NULL;
    (void)state->api.runtime_invoke(state->on_key_press_method, dfu_instance,
                                    parameters, &exception);
    if (exception) {
        state->modal_diag_control_input = DFU_OSK_CONTROL_INPUT_EXCEPTION;
        return 0;
    }
    state->modal_diag_control_input = DFU_OSK_CONTROL_INPUT_CALL_RETURNED;
    return 1;
}

/* Complete any standard DaggerfallInputMessageBox through its authentic
 * private ReturnPlayerInputEvent(sender, string) boundary.  The caller uses
 * applicable to distinguish an ordinary TextBox owner, which retains the
 * existing DaggerfallUI.OnKeyPress(Return) path, from an input-message-box
 * owner whose completion must not be approximated with a synthetic key. */
static int osk_submit_input_message_box(dfu_osk *state, int *applicable)
{
    void *top_window = NULL;
    void *textbox = NULL;
    void *managed_string;
    void *parameters[2];
    void *exception = NULL;
    int owner_applicable = 0;

    if (applicable)
        *applicable = 0;
    if (!state || state->target_kind != DFU_OSK_TARGET_TEXTBOX ||
        !osk_find_input_message_box(state, &top_window, &textbox))
        return 0;
    owner_applicable = 1;
    if (applicable)
        *applicable = owner_applicable;
    if (textbox != state->textbox || !state->input_message_box_return_method ||
        !state->api.string_new || !state->api.runtime_invoke)
        return 0;
    managed_string = state->api.string_new(state->preview);
    if (!managed_string)
        return 0;
    /* ReturnPlayerInputEvent is the private owner completion boundary used by
     * DaggerfallInputMessageBox.Update().  Calling it with the live popup as
     * sender preserves CloseWindow() and the subscribed owner callback,
     * including derived service popups, without synthesizing an unrelated
     * outer OK click. */
    parameters[0] = top_window;
    parameters[1] = managed_string;
    state->modal_diag_control_input = DFU_OSK_CONTROL_INPUT_CALL_ENTERED;
    (void)state->api.runtime_invoke(state->input_message_box_return_method,
                                    top_window, parameters, &exception);
    if (exception) {
        state->modal_diag_control_input = DFU_OSK_CONTROL_INPUT_EXCEPTION;
        return 0;
    }
    state->modal_diag_control_input = DFU_OSK_CONTROL_INPUT_CALL_RETURNED;
    osk_clear_input_message_box_session(state);
    return 1;
}

static int osk_submit_numeric_textbox(dfu_osk *state)
{
    if (!state || !state->textbox_numeric)
        return 0;
    return osk_submit_input_message_box(state, NULL);
}

static int osk_cancel_numeric_textbox(dfu_osk *state)
{
    if (!state || !state->textbox_numeric || !state->manager ||
        !state->textbox ||
        (!state->cancel_preview_length && state->cancel_preview[0] != '\0'))
        return 0;
    if (!osk_set_textbox_text(state, state->cancel_preview,
                              state->cancel_cursor_position))
        return 0;
    memcpy(state->preview, state->cancel_preview,
           state->cancel_preview_length + 1u);
    state->preview_length = state->cancel_preview_length;
    state->preview_utf16_length = state->cancel_preview_utf16_length;
    state->preview_cursor_position = state->cancel_cursor_position;
    state->focus_request = state->textbox;
    /* Close the popup through the same owner boundary Done uses. The previous
     * path only called the manager toggle, which left the window stack one step
     * deeper: the popup stayed and the next B closed the inventory under it.
     * Submitting the restored text reverts the value and closes only the popup. */
    if (osk_submit_input_message_box(state, NULL)) {
        /* Done also clears the managed editing flag; cancel must leave the
         * TextBox in the same state or the owner keeps consuming input. */
        if (state->toggle_off_method)
            (void)osk_invoke_one_void(state, state->toggle_off_method,
                                      state->manager, NULL);
        return 1;
    }
    /* Fall back to the old path if the live popup cannot be found, so B never
     * leaves the keyboard open with no way out. */
    if (state->toggle_off_method &&
        !osk_invoke_one_void(state, state->toggle_off_method, state->manager,
                             NULL))
        return 0;
    osk_clear_input_message_box_session(state);
    return 1;
}

static int osk_native_text_emit(dfu_osk *state, dfu_osk_action action,
                                uint32_t value)
{
    size_t cursor;

    if (!state || state->target_kind != DFU_OSK_TARGET_NATIVE_TEXT)
        return 0;
    cursor = state->model.cursor_position;
    switch (action) {
    case DFU_OSK_ACTION_CHARACTER:
    case DFU_OSK_ACTION_SPACE:
        if (value == 0u || value > 0x7fu ||
            state->preview_length + 1u >= sizeof(state->preview) ||
            (state->model.max_characters &&
             state->preview_length >= state->model.max_characters))
            return value > 0x7fu;
        if (cursor > state->preview_length)
            cursor = state->preview_length;
        memmove(state->preview + cursor + 1u, state->preview + cursor,
                state->preview_length - cursor + 1u);
        state->preview[cursor] = (char)value;
        ++state->preview_length;
        state->preview_utf16_length = state->preview_length;
        state->preview_cursor_position = cursor + 1u;
        return 1;
    case DFU_OSK_ACTION_BACKSPACE:
        if (cursor == 0u || state->preview_length == 0u)
            return 1;
        memmove(state->preview + cursor - 1u, state->preview + cursor,
                state->preview_length - cursor + 1u);
        --state->preview_length;
        state->preview_utf16_length = state->preview_length;
        state->preview_cursor_position = cursor - 1u;
        return 1;
    case DFU_OSK_ACTION_DONE:
        state->native_text_result_pending = 1;
        state->native_text_result_accepted = 1;
        state->native_text_result_length = state->preview_length;
        memcpy(state->native_text_result, state->preview,
               state->preview_length + 1u);
        return 1;
    case DFU_OSK_ACTION_CANCEL:
        state->native_text_result_pending = 1;
        state->native_text_result_accepted = 0;
        state->native_text_result_length = 0u;
        state->native_text_result[0] = '\0';
        return 1;
    case DFU_OSK_ACTION_CURSOR_LEFT:
    case DFU_OSK_ACTION_CURSOR_RIGHT:
    case DFU_OSK_ACTION_SHIFT:
        return 1;
    default:
        return 0;
    }
}

static int osk_emit_action(void *opaque, dfu_osk_action action,
                           uint32_t value)
{
    dfu_osk *state = opaque;

    if (!state)
        return 0;
    state->modal_diag_action = (int)action;
    if (state->target_kind == DFU_OSK_TARGET_NATIVE_TEXT)
        return osk_native_text_emit(state, action, value);
    switch (action) {
    case DFU_OSK_ACTION_CHARACTER:
    case DFU_OSK_ACTION_SPACE:
        return osk_send_text(state, value);
    case DFU_OSK_ACTION_BACKSPACE:
        if (!osk_send_key(state, DFU_ANDROID_KEYCODE_DEL))
            return 0;
        osk_apply_preview_backspace(state);
        return 1;
    case DFU_OSK_ACTION_CANCEL:
        return osk_cancel_numeric_textbox(state);
    case DFU_OSK_ACTION_CURSOR_LEFT:
        return osk_send_key(state, DFU_ANDROID_KEYCODE_DPAD_LEFT);
    case DFU_OSK_ACTION_CURSOR_RIGHT:
        return osk_send_key(state, DFU_ANDROID_KEYCODE_DPAD_RIGHT);
    case DFU_OSK_ACTION_DONE: {
        int owner_applicable = 0;

        if (state->textbox_numeric) {
            if (!osk_submit_numeric_textbox(state))
                return 0;
            state->focus_request = state->textbox;
            if (state->manager && state->toggle_off_method)
                (void)osk_invoke_one_void(state, state->toggle_off_method,
                                          state->manager, NULL);
            return 1;
        }
        if (osk_submit_input_message_box(state, &owner_applicable)) {
            state->focus_request = state->textbox;
            if (state->manager && state->toggle_off_method)
                (void)osk_invoke_one_void(state, state->toggle_off_method,
                                          state->manager, NULL);
            return 1;
        }
        /* A recognized input-message-box owner must fail closed if its
         * authentic completion call cannot be made.  Falling through to a
         * synthetic Return after that failure could close the OSK while
         * leaving OnGotUserInput uncalled.  Releasing the modal is still
         * mandatory: leaving it visible suppresses every gameplay button and
         * the model swallows Back, so the player would be stuck. */
        if (owner_applicable) {
            dfu_osk_force_close(state);
            return 1;
        }
        if (!osk_send_key(state, DFU_ANDROID_KEYCODE_ENTER))
            return 0;
        /* Keep the current focus as a dismissal barrier.  The owner may
         * leave the TextBox focused for a frame after Submit; reopening in
         * that same frame would turn a completed edit into a modal bounce. */
        state->focus_request = state->textbox;
        /* The owner normally clears this state from its TMP submit callback.
         * Invoke the same managed off-transition after the authentic Enter
         * event so the native modal cannot bounce back while that callback is
         * scheduled.  The field text remains owner-authored. */
        if (state->manager && state->toggle_off_method)
            (void)osk_invoke_void(state, state->toggle_off_method,
                                  state->manager);
        return 1;
    }
    case DFU_OSK_ACTION_SHIFT:
        return 1;
    default:
        return 0;
    }
}

int dfu_osk_is_visible(const dfu_osk *state)
{
    return state && state->model.visible;
}

int dfu_osk_open_native_text(dfu_osk *state, const char *initial_text,
                             size_t max_characters,
                             uint32_t initially_held_buttons)
{
    size_t length;

    if (!state || dfu_osk_is_visible(state))
        return -1;
    if (!initial_text)
        initial_text = "";
    length = strlen(initial_text);
    if (length >= sizeof(state->preview))
        return -1;
    if (max_characters == 0u || max_characters >= sizeof(state->preview))
        max_characters = sizeof(state->preview) - 1u;
    if (length > max_characters)
        return -1;
    state->target_kind = DFU_OSK_TARGET_NATIVE_TEXT;
    state->manager = NULL;
    state->textbox = NULL;
    state->console_ui = NULL;
    state->console_input_field = NULL;
    state->native_text_result[0] = '\0';
    state->native_text_result_length = 0u;
    state->native_text_result_pending = 0;
    state->native_text_result_accepted = 0;
    memcpy(state->preview, initial_text, length + 1u);
    state->preview_length = length;
    state->preview_utf16_length = length;
    state->preview_cursor_position = length;
    state->textbox_numeric = 0;
    state->suppressed_release_mask = 0u;
    state->native_text_release_fence_mask =
        initially_held_buttons &
        ((UINT32_C(1) << DFU_OSK_BUTTON_COUNT) - UINT32_C(1));
    osk_modal_diag_reset_event(state);
    dfu_osk_model_open(&state->model, length, length, max_characters);
    return 0;
}

int dfu_osk_take_native_text_result(dfu_osk *state, char *text,
                                    size_t text_capacity)
{
    int result;

    if (!state || !state->native_text_result_pending)
        return 0;
    if (state->native_text_result_accepted &&
        (!text || text_capacity <= state->native_text_result_length))
        return 0;
    result = state->native_text_result_accepted ? 1 : -1;
    if (result > 0)
        memcpy(text, state->native_text_result,
               state->native_text_result_length + 1u);
    state->native_text_result_pending = 0;
    state->native_text_result_accepted = 0;
    state->native_text_result_length = 0u;
    state->native_text_result[0] = '\0';
    /* The Controller Settings modal continues to own controller input after
     * native text entry completes and tracks every held edge itself. */
    state->suppressed_release_mask = 0u;
    state->native_text_release_fence_mask = 0u;
    state->target_kind = DFU_OSK_TARGET_NONE;
    state->preview[0] = '\0';
    state->preview_length = 0u;
    state->preview_utf16_length = 0u;
    state->preview_cursor_position = 0u;
    return result;
}

int dfu_osk_handle_button(dfu_osk *state, int button, int down,
                          uint64_t now_ns)
{
    dfu_osk_model_callbacks callbacks;
    int consumed;
    uint32_t button_mask;

    if (!state || button < 0 || button >= DFU_OSK_BUTTON_COUNT)
        return 0;
    osk_modal_diag_reset_event(state);
    button_mask = UINT32_C(1) << (unsigned)button;
    if (state->target_kind == DFU_OSK_TARGET_NATIVE_TEXT &&
        (state->native_text_release_fence_mask & button_mask) != 0u) {
        if (!down)
            state->native_text_release_fence_mask &= ~button_mask;
        state->modal_diag_action = DFU_OSK_MODAL_ACTION_RELEASE_FENCED;
        return 1;
    }
    /* A direct owner action can close the console or open the native modal
     * before the transport delivers the matching physical release.  Keep
     * that release inside the same modal boundary even when the model is no
     * longer visible. */
    if (state->console_release_fence_mask & button_mask) {
        if (!down) {
            state->console_release_fence_mask &= ~button_mask;
            state->suppressed_release_mask &= ~button_mask;
            state->modal_diag_action = DFU_OSK_MODAL_ACTION_RELEASE_FENCED;
        }
        return 1;
    }
    if (!state->model.visible &&
        (state->suppressed_release_mask & button_mask) != 0u) {
        /* The controller poll path can report another DOWN while the
         * submitted button is still held.  Keep both that duplicate and its
         * matching UP inside the completed modal transaction. */
        if (!down) {
            state->suppressed_release_mask &= ~button_mask;
            state->modal_diag_action = DFU_OSK_MODAL_ACTION_RELEASE_FENCED;
        }
        return 1;
    }
    if (!state->model.visible)
        return 0;
    if (down)
        state->suppressed_release_mask |= button_mask;
    if (state->target_kind == DFU_OSK_TARGET_NATIVE_TEXT && down &&
        button == DFU_OSK_BUTTON_BACK) {
        state->native_text_result_pending = 1;
        state->native_text_result_accepted = 0;
        state->native_text_result_length = 0u;
        state->native_text_result[0] = '\0';
        dfu_osk_model_close(&state->model);
        state->modal_diag_action = DFU_OSK_ACTION_CANCEL;
        return 1;
    }
    if (down && (button == DFU_OSK_BUTTON_UP ||
                 button == DFU_OSK_BUTTON_DOWN ||
                 button == DFU_OSK_BUTTON_LEFT ||
                 button == DFU_OSK_BUTTON_RIGHT))
        state->modal_diag_action = DFU_OSK_MODAL_ACTION_NAVIGATE;
    callbacks.emit = osk_emit_action;
    callbacks.opaque = state;
    consumed = dfu_osk_model_handle_button(&state->model, button, down,
                                           now_ns, &callbacks);
    if (consumed && state->model.visible && state->target_kind ==
                                      DFU_OSK_TARGET_TEXTBOX &&
        state->textbox_numeric)
        dfu_osk_model_set_text_state(
            &state->model, state->preview_utf16_length,
            state->preview_cursor_position, state->model.max_characters);
    if (!down)
        state->suppressed_release_mask &= ~button_mask;
    if (!state->model.visible && consumed) {
        if (state->target_kind == DFU_OSK_TARGET_CONSOLE &&
            state->console_reopen_osk_pending) {
            state->console_reopen_osk_pending = 0;
            state->console_osk_dismissed = 0;
            dfu_osk_model_open(&state->model, state->model.text_length,
                               state->model.cursor_position,
                               state->model.max_characters);
            osk_note(state, DFU_OSK_STATUS_ACTIVE,
                     "state=active owner=Wenzil.Console.ConsoleUI.InputField "
                     "post-submit=ready");
        } else if (state->target_kind != DFU_OSK_TARGET_CONSOLE &&
                   state->target_kind != DFU_OSK_TARGET_NATIVE_TEXT) {
            state->preview[0] = '\0';
            state->preview_length = 0;
            state->preview_utf16_length = 0;
            state->preview_cursor_position = 0;
        }
    }
    return consumed;
}

void dfu_osk_note_transport_event(dfu_osk *state, int button, int down,
                                  int consumed, int gameplay_leak,
                                  const char *source)
{
    if (!state || button < 0 || button >= DFU_OSK_BUTTON_COUNT)
        return;
    osk_modal_diag_emit(state, button, down ? "DOWN" : "UP", consumed,
                        gameplay_leak, source);
}

int dfu_osk_tick(dfu_osk *state, uint64_t now_ns)
{
    dfu_osk_model_callbacks callbacks;
    int moves;

    if (!state || !state->model.visible)
        return 0;
    osk_modal_diag_reset_event(state);
    callbacks.emit = osk_emit_action;
    callbacks.opaque = state;
    moves = dfu_osk_model_tick(&state->model, now_ns, &callbacks);
    (void)osk_console_scroll_tick(state, now_ns);
    if (moves > 0) {
        state->modal_diag_action = state->model.held_button == DFU_OSK_BUTTON_B
                                       ? DFU_OSK_ACTION_BACKSPACE
                                       : DFU_OSK_MODAL_ACTION_NAVIGATE;
        osk_modal_diag_emit(state, state->model.held_button, "REPEAT", 1, 0,
                            "SDL_TICK");
    }
    return moves;
}

void dfu_osk_get_snapshot(const dfu_osk *state, dfu_osk_snapshot *snapshot)
{
    if (!snapshot)
        return;
    memset(snapshot, 0, sizeof(*snapshot));
    if (!state)
        return;
    snapshot->visible = state->model.visible;
    snapshot->shifted = state->model.shifted;
    snapshot->numeric = state->model.numeric;
    snapshot->selected_key = dfu_osk_model_selected_key(&state->model);
    /* preview is UTF-8 while the model cursor is in UTF-16 units; drawing with
     * the raw value puts the caret one byte early on any non-ASCII text. */
    snapshot->cursor_position = osk_utf8_offset_for_utf16(
        state->preview, state->preview_length, state->model.cursor_position);
    snapshot->text_length = state->model.text_length;
    snapshot->max_characters = state->model.max_characters;
    snapshot->preview_length = state->preview_length;
    if (snapshot->preview_length >= sizeof(snapshot->preview))
        snapshot->preview_length = sizeof(snapshot->preview) - 1u;
    memcpy(snapshot->preview, state->preview, snapshot->preview_length);
    snapshot->preview[snapshot->preview_length] = '\0';
}

void dfu_osk_shutdown(dfu_osk *state)
{
    if (!state)
        return;
    dfu_osk_force_close(state);
    state->env = NULL;
    state->player = NULL;
    state->native_set_input_string = NULL;
    state->native_set_input_selection = NULL;
    state->native_inject_event = NULL;
    dfu_osk_clear_console_release_fences(state);
}
