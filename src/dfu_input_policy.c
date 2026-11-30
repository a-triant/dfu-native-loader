/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_input_policy.h"

#include <string.h>

int dfu_input_policy_resolve(const char *mode, const char *publication,
                             dfu_input_policy *policy)
{
    if (!policy)
        return -1;

    if (!mode || !*mode || strcmp(mode, "pointer") == 0) {
        policy->pointer_mode = 1;
        policy->publish_devices = 0;
        policy->event_device = 0;
        return 0;
    }

    if (strcmp(mode, "gamepad") != 0) {
        policy->pointer_mode = 0;
        policy->publish_devices = 0;
        policy->event_device = 0;
        return -1;
    }

    policy->pointer_mode = 0;
    policy->publish_devices = !(publication &&
                                strcmp(publication, "0") == 0);
    policy->event_device = 1;
    return 0;
}

dfu_input_button_filter_decision dfu_input_button_filter_classify(
    int controller_event, int controller_open, int controller_instance,
    int selected_instance, int event_instance, int mapped_button)
{
    if (selected_instance >= 0 && event_instance != selected_instance)
        return DFU_INPUT_BUTTON_DEVICE_FILTER_REJECTED;
    if (mapped_button < 0)
        return DFU_INPUT_BUTTON_UNMAPPED;
    if (!controller_event && controller_open && controller_instance >= 0 &&
        controller_instance == event_instance)
        return DFU_INPUT_BUTTON_SAME_INSTANCE_DUPLICATE_IGNORED;
    return DFU_INPUT_BUTTON_ACCEPTED;
}

const char *dfu_input_button_filter_decision_name(
    dfu_input_button_filter_decision decision)
{
    switch (decision) {
    case DFU_INPUT_BUTTON_ACCEPTED:
        return "accepted";
    case DFU_INPUT_BUTTON_DEVICE_FILTER_REJECTED:
        return "device-filter-rejected";
    case DFU_INPUT_BUTTON_SAME_INSTANCE_DUPLICATE_IGNORED:
        return "same-instance-duplicate-ignored";
    case DFU_INPUT_BUTTON_UNMAPPED:
    default:
        return "unmapped";
    }
}
