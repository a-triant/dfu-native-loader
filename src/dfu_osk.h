/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_OSK_H
#define DFU_OSK_H

#include <stddef.h>
#include <stdint.h>

#include "dfu_osk_model.h"
#include "nxloader.h"

#define DFU_OSK_PREVIEW_CAPACITY 256u
#define DFU_OSK_MAX_RESOLVE_ATTEMPTS 120u

#define DFU_OSK_TARGET_NONE 0
#define DFU_OSK_TARGET_TEXTBOX 1
#define DFU_OSK_TARGET_CONSOLE 2
#define DFU_OSK_TARGET_NATIVE_TEXT 3

/* SDL/Unity use the signed right-stick Y convention: negative is up. */
#define DFU_OSK_CONSOLE_AXIS_RIGHT_Y 3u

typedef void *(*dfu_osk_domain_get_fn)(void);
typedef void *(*dfu_osk_domain_assembly_open_fn)(void *domain,
                                                 const char *name);
typedef const void *(*dfu_osk_assembly_get_image_fn)(void *assembly);
typedef void *(*dfu_osk_class_from_name_fn)(const void *image,
                                            const char *namespace_name,
                                            const char *name);
typedef void *(*dfu_osk_class_get_parent_fn)(void *klass);
typedef const void *(*dfu_osk_class_get_type_fn)(const void *klass);
typedef void *(*dfu_osk_type_get_object_fn)(const void *type);
typedef void *(*dfu_osk_class_get_field_from_name_fn)(void *klass,
                                                      const char *name);
typedef void *(*dfu_osk_class_get_method_from_name_fn)(void *klass,
                                                       const char *name,
                                                       int parameter_count);
typedef void (*dfu_osk_field_get_value_fn)(void *object, void *field,
                                           void *value);
typedef void (*dfu_osk_field_static_get_value_fn)(void *field, void *value);
typedef void (*dfu_osk_field_static_set_value_fn)(void *field, void *value);
typedef uint32_t (*dfu_osk_field_get_offset_fn)(void *field);
typedef void *(*dfu_osk_runtime_invoke_fn)(void *method, void *object,
                                           void **parameters,
                                           void **exception);
typedef void *(*dfu_osk_object_get_class_fn)(void *object);
typedef void *(*dfu_osk_object_unbox_fn)(void *object);
typedef void *(*dfu_osk_string_new_fn)(const char *text);
typedef int32_t (*dfu_osk_string_length_fn)(void *string);
typedef const uint16_t *(*dfu_osk_string_chars_fn)(void *string);

typedef struct dfu_osk_managed_api {
    dfu_osk_domain_get_fn domain_get;
    dfu_osk_domain_assembly_open_fn domain_assembly_open;
    dfu_osk_assembly_get_image_fn assembly_get_image;
    dfu_osk_class_from_name_fn class_from_name;
    dfu_osk_class_get_parent_fn class_get_parent;
    dfu_osk_class_get_type_fn class_get_type;
    dfu_osk_type_get_object_fn type_get_object;
    dfu_osk_class_get_field_from_name_fn class_get_field_from_name;
    dfu_osk_class_get_method_from_name_fn class_get_method_from_name;
    dfu_osk_field_get_value_fn field_get_value;
    dfu_osk_field_static_get_value_fn field_static_get_value;
    dfu_osk_field_static_set_value_fn field_static_set_value;
    dfu_osk_field_get_offset_fn field_get_offset;
    dfu_osk_runtime_invoke_fn runtime_invoke;
    dfu_osk_object_get_class_fn object_get_class;
    dfu_osk_object_unbox_fn object_unbox;
    dfu_osk_string_new_fn string_new;
    dfu_osk_string_length_fn string_length;
    dfu_osk_string_chars_fn string_chars;
} dfu_osk_managed_api;

typedef void (*dfu_osk_native_set_input_string_fn)(void *env, void *player,
                                                   void *string);
typedef void (*dfu_osk_native_set_input_selection_fn)(void *env, void *player,
                                                      int start, int length);
typedef int (*dfu_osk_native_inject_event_fn)(void *env, void *player,
                                              void *event, int policy);

typedef struct dfu_osk_snapshot {
    int visible;
    int shifted;
    int numeric;
    unsigned selected_key;
    size_t cursor_position;
    size_t text_length;
    size_t max_characters;
    size_t preview_length;
    char preview[DFU_OSK_PREVIEW_CAPACITY];
} dfu_osk_snapshot;

typedef struct dfu_osk_ui_pointer_contract {
    /* InputManager.MousePosition, in the owner's Unity/AScreen bottom-left
     * coordinate system. */
    float x;
    float y;
    int surface_width;
    int surface_height;
} dfu_osk_ui_pointer_contract;

typedef struct dfu_osk {
    dfu_osk_model model;
    dfu_osk_managed_api api;
    const void *image;
    const void *core_image;
    const void *ui_image;
    void *dfu_class;
    void *ui_manager_class;
    void *window_class;
    void *manager_class;
    void *textbox_class;
    void *input_message_box_class;
    void *input_message_box_textbox_field;
    void *dfu_instance_field;
    void *dfu_ui_manager_field;
    void *top_window_method;
    void *focus_control_method;
    void *window_set_focus_method;
    void *input_manager_class;
    void *input_manager_instance_method;
    void *using_controller_method;
    void *mouse_position_method;
    void *window_count_method;
    void *screen_class;
    void *screen_width_method;
    void *screen_height_method;
    void *instance_method;
    void *active_method;
    void *toggle_on_method;
    void *toggle_off_method;
    void *manager_input_changed_method;
    void *set_cursor_position_method;
    void *current_textbox_field;
    void *text_getter;
    void *max_characters_getter;
    void *numeric_getter;
    void *readonly_getter;
    void *last_character_typed_method;
    void *last_key_code_method;
    void *on_key_press_method;
    void *input_message_box_return_method;
    void *console_ui_class;
    void *event_system_class;
    void *input_field_class;
    void *component_class;
    void *game_object_class;
    void *game_object_find_method;
    void *button_class;
    void *unity_object_class;
    void *console_input_field_field;
    void *console_is_open_method;
    void *console_toggle_method;
    void *console_set_input_text_method;
    void *console_on_submit_method;
    void *event_current_method;
    void *event_selected_game_object_method;
    void *game_object_get_component_method;
    void *component_get_component_in_parent_method;
    void *input_activate_method;
    void *button_get_on_click_method;
    void *find_object_of_type_method;
    void *input_text_getter;
    void *input_character_limit_getter;
    void *input_caret_getter;
    void *input_caret_setter;
    void *input_selection_anchor_getter;
    void *input_selection_anchor_setter;
    void *input_selection_focus_getter;
    void *input_selection_focus_setter;
    void *input_field_type_object;
    void *console_ui_type_object;
    void *button_type_object;
    /* Wenzil.Console controller history bridge.  The native profile path
     * invokes the owner methods directly instead of synthesising key events,
     * so the console keeps its own focus and repeat rules. */
    void *console_controller_class;
    void *console_controller_type_object;
    void *console_history_previous_method;
    void *console_history_next_method;
    int console_history_contract_ready;
    void *console_caret_left_method;
    void *console_caret_right_method;
    int history_caret_pending;
    unsigned console_history_diag_count;
    /* Optional Wenzil.Console output owner.  The console OSK remains usable
     * when this late-bound visual contract is unavailable. */
    void *console_scrollbar_field;
    void *console_output_text_field;
    void *console_output_area_field;
    void *scrollbar_value_getter;
    void *scrollbar_value_setter;
    void *scrollrect_vertical_getter;
    void *scrollrect_vertical_setter;
    void *scrollrect_content_getter;
    void *scrollrect_viewport_getter;
    uint32_t cursor_position_offset;
    int cursor_position_offset_valid;
    void *manager;
    void *textbox;
    void *console_ui;
    void *console_controller;
    void *console_input_field;
    void *console_scroll_owner;
    void *console_scrollbar;
    void *console_output_text;
    void *console_output_area;
    void *console_dismissed_input;
    int console_osk_dismissed;
    int console_reopen_osk_pending;
    uint32_t console_release_fence_mask;
    void *focus_request;
    /* A standard DaggerfallInputMessageBox can become TopWindow before its
     * inherited FocusControl is assigned.  Latch the owner, rather than the
     * TextBox alone, so the native OSK requests ToggleKeyboardOn once per
     * popup activation even across delayed managed focus polls. */
    void *input_message_box_session_owner;
    int input_message_box_open_requested;
    uint32_t suppressed_release_mask;
    uint32_t native_text_release_fence_mask;
    void *env;
    void *player;
    dfu_osk_native_set_input_string_fn native_set_input_string;
    dfu_osk_native_set_input_selection_fn native_set_input_selection;
    dfu_osk_native_inject_event_fn native_inject_event;
    char preview[DFU_OSK_PREVIEW_CAPACITY];
    size_t preview_length;
    size_t preview_utf16_length;
    char cancel_preview[DFU_OSK_PREVIEW_CAPACITY];
    size_t cancel_preview_length;
    size_t cancel_preview_utf16_length;
    size_t cancel_cursor_position;
    size_t preview_cursor_position;
    char native_text_result[DFU_OSK_PREVIEW_CAPACITY];
    size_t native_text_result_length;
    int native_text_result_pending;
    int native_text_result_accepted;
    unsigned resolve_attempts;
    unsigned console_resolve_attempts;
    int configured;
    int managed_contract_ready;
    int console_contract_ready;
    int console_scroll_contract_ready;
    int console_last_open;
    int console_activation_pending;
    int console_direct_input_pending;
    int target_kind;
    int textbox_numeric;
    int ui_pointer_contract_ready;
    int ui_surface_contract_ready;
    int unavailable_reported;
    uint32_t focus_diag_seen;
    uint64_t modal_diag_sequence;
    unsigned modal_diag_count;
    int modal_diag_action;
    int modal_diag_inject_char;
    int modal_diag_inject_key;
    int modal_diag_native_input;
    int modal_diag_owner_input;
    int modal_diag_control_input;
    int modal_diag_selection;
    int modal_diag_owner_keycode;
    size_t modal_diag_expected_cursor;
    uint64_t owner_diag_sequence;
    unsigned owner_diag_count;
    unsigned console_diag_count;
    unsigned owner_diag_sample_count;
    int owner_diag_pending;
    size_t owner_diag_previous_length;
    size_t owner_diag_previous_cursor;
    uint64_t owner_diag_previous_hash;
    size_t owner_diag_expected_length;
    size_t owner_diag_expected_cursor;
    uint64_t owner_diag_expected_hash;
    size_t owner_diag_last_length;
    uint64_t owner_diag_last_hash;
    int owner_diag_last_observed;
    unsigned console_scroll_diag_count;
    unsigned console_scroll_readback_count;
    int console_scroll_diag_raw_valid;
    int16_t console_scroll_diag_last_raw;
    float console_scroll_axis_y;
    uint64_t console_scroll_last_ns;
    float console_scroll_value;
    int console_scroll_value_valid;
    int console_scroll_value_needs_read;
    int last_status;
} dfu_osk;

void dfu_osk_init(dfu_osk *state);
nxloader_result dfu_osk_configure(dfu_osk *state,
                                  const nxloader_module *il2cpp);
void dfu_osk_set_input_target(dfu_osk *state, void *env, void *player);
void dfu_osk_begin_cursor_activation(dfu_osk *state, int pointer_mode);
void dfu_osk_note_cursor_dispatch(dfu_osk *state, int action,
                                  int dispatched);
int dfu_osk_sync_managed_focus(dfu_osk *state, uint64_t frame);
/* Focus the private numeric TextBox created by the active standard
 * DaggerfallInputMessageBox owner (including derived owners such as Guild
 * Make Donation) so the managed focus synchronizer can open the native OSK
 * without synthesizing an outer confirmation click. */
int dfu_osk_focus_numeric_input_message_box(dfu_osk *state);
/* Return 1/0 for the live owner ConsoleUI state, or -1 when the optional
 * Unity Console contract cannot be resolved yet. */
int dfu_osk_get_console_open_state(dfu_osk *state);
/* Invoke the authentic ConsoleUI.ToggleConsole(false) owner close boundary. */
int dfu_osk_close_console(dfu_osk *state);
/* Invoke ConsoleController.PreviousCommandHistory/NextCommandHistory through
 * the live owner instance.  The managed method keeps the input-focus gate. */
int dfu_osk_console_history(dfu_osk *state, int previous);
int dfu_osk_console_caret(dfu_osk *state, int direction);/* Submit the live ConsoleUI.inputField text through ConsoleUI.OnSubmit(string). */
int dfu_osk_submit_console(dfu_osk *state);
/* Consume controller actions while the owner console is open and the native
 * OSK is hidden.  A opens the existing OSK, B closes the owner, and Start
 * submits through the owner callback. */
int dfu_osk_handle_console_button(dfu_osk *state, int button, int down);
/* Capture only the console-modal right-stick Y axis.  The graphics input
 * path calls this while the OSK is visible; normal gameplay axes never enter
 * this boundary. */
int dfu_osk_handle_console_axis(dfu_osk *state, unsigned axis,
                                int16_t value);
/* Drop controller-edge fences when the transport itself is being torn down
 * (focus loss/device removal); normal owner transitions retain them until the
 * matching physical release is observed. */
void dfu_osk_clear_console_release_fences(dfu_osk *state);
/* Clear the per-button release fences when the transport observes the
 * matching UP itself (the modal-close latch swallows that UP before the OSK
 * handler can see it). */
void dfu_osk_release_transport_fence(dfu_osk *state, int button);
/* Return non-zero while a controller A edge is owned by the live console
 * activation boundary and its matching release must remain fenced. */
int dfu_osk_console_activation_pending(const dfu_osk *state);
/* Return the owner-provided controller cursor only while an authentic,
 * non-HUD DFU UI window owns the interaction. */
int dfu_osk_get_ui_pointer_position(dfu_osk *state, float *x, float *y);
/* Same owner contract, including the live AScreen dimensions needed to map
 * the cursor into Android MotionEvent coordinates. */
int dfu_osk_get_ui_pointer_contract(
    dfu_osk *state, dfu_osk_ui_pointer_contract *contract);
/* Read live AScreen dimensions without requiring the owner's controller
 * cursor to have been activated by analog input. */
int dfu_osk_get_ui_surface_contract(dfu_osk *state, int *surface_width,
                                    int *surface_height);
/* The owner builds its resolution list from the current render size, so a
 * lower-than-panel render size collapses the list to one repeated entry.
 * Widen only the private resolution ladder bound to the live panel size.
 * The panel dimensions are measured at runtime; nothing here assumes a
 * particular device resolution.  Returns 1 when the ladder is already usable
 * or was widened, 0 while the owner contract is not ready. */
int dfu_osk_widen_resolution_ladder(dfu_osk *state, int panel_width,
                                    int panel_height);
/* Locate the (width, height) pair inside a Nullable<Vector2Int> image.  The
 * wrapper's field order is an implementation detail, so the pair is found by
 * value rather than assumed.  Returns the byte offset, or -1 when the image
 * does not contain that pair. */
int dfu_osk_nullable_pair_offset(const unsigned char *bytes, size_t size,
                                 int width, int height);
void dfu_osk_force_close(dfu_osk *state);
/* Reuse the qualified controller keyboard model/renderer for native loader
 * text entry.  take_native_text_result returns 1 for Done, -1 for Cancel,
 * and 0 while there is no completed native text entry. */
int dfu_osk_open_native_text(dfu_osk *state, const char *initial_text,
                             size_t max_characters,
                             uint32_t initially_held_buttons);
int dfu_osk_take_native_text_result(dfu_osk *state, char *text,
                                    size_t text_capacity);
void dfu_osk_shutdown(dfu_osk *state);
int dfu_osk_is_visible(const dfu_osk *state);
int dfu_osk_handle_button(dfu_osk *state, int button, int down,
                          uint64_t now_ns);
int dfu_osk_tick(dfu_osk *state, uint64_t now_ns);
/* Optional physical-event receipt hook.  The SDL caller supplies the source
 * and whether an unconsumed modal event would fall through to normal input. */
void dfu_osk_note_transport_event(dfu_osk *state, int button, int down,
                                  int consumed, int gameplay_leak,
                                  const char *source);
void dfu_osk_get_snapshot(const dfu_osk *state, dfu_osk_snapshot *snapshot);

#endif /* DFU_OSK_H */
