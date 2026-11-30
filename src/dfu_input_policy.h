/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_INPUT_POLICY_H
#define DFU_INPUT_POLICY_H

typedef struct dfu_input_policy {
    int pointer_mode;
    int publish_devices;
    int event_device;
} dfu_input_policy;

/*
 * Resolve the port input contract without touching SDL or JNI.
 *
 * An unset/empty mode is the safe pointer contract. The experimental
 * gamepad contract is opt-in by naming "gamepad" explicitly. Publication is
 * forced off for pointer mode and otherwise retains the explicit gamepad
 * publication override. Gamepad events get a per-event InputDevice result,
 * but static device enumeration stays controlled by publish_devices; this is
 * the narrow contract used for the first legacy-axis test.
 */
int dfu_input_policy_resolve(const char *mode, const char *publication,
                             dfu_input_policy *policy);

/* Shared by the physical observer and the production SDL handler. */
typedef enum dfu_input_button_filter_decision {
    DFU_INPUT_BUTTON_ACCEPTED = 0,
    DFU_INPUT_BUTTON_DEVICE_FILTER_REJECTED = 1,
    DFU_INPUT_BUTTON_SAME_INSTANCE_DUPLICATE_IGNORED = 2,
    DFU_INPUT_BUTTON_UNMAPPED = 3,
} dfu_input_button_filter_decision;

dfu_input_button_filter_decision dfu_input_button_filter_classify(
    int controller_event, int controller_open, int controller_instance,
    int selected_instance, int event_instance, int mapped_button);
const char *dfu_input_button_filter_decision_name(
    dfu_input_button_filter_decision decision);

#endif
