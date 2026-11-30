/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_pointer.h"

#include <math.h>

#define DFU_POINTER_DEADZONE 0.12f

static float clamp_coordinate(float value, int limit)
{
    float maximum = (float)(limit > 0 ? limit - 1 : 0);
    if (!isfinite(value) || value < 0.0f)
        return 0.0f;
    if (value > maximum)
        return maximum;
    return value;
}

void dfu_pointer_set_bounds(dfu_pointer_state *state, int width, int height)
{
    if (!state)
        return;
    state->width = width > 0 ? width : 1;
    state->height = height > 0 ? height : 1;
    state->x = clamp_coordinate(state->x, state->width);
    state->y = clamp_coordinate(state->y, state->height);
}

void dfu_pointer_init(dfu_pointer_state *state, int width, int height)
{
    if (!state)
        return;
    state->x = 0.0f;
    state->y = 0.0f;
    state->width = 1;
    state->height = 1;
    dfu_pointer_set_bounds(state, width, height);
    state->x = (float)(state->width - 1) * 0.5f;
    state->y = (float)(state->height - 1) * 0.5f;
}

int dfu_pointer_apply_stick(dfu_pointer_state *state, float axis_x,
                            float axis_y, float pixels_per_poll)
{
    float old_x;
    float old_y;
    float speed = isfinite(pixels_per_poll) && pixels_per_poll > 0.0f
                      ? pixels_per_poll
                      : 0.0f;
    if (!state || speed == 0.0f || !isfinite(axis_x) || !isfinite(axis_y))
        return 0;
    if (fabsf(axis_x) < DFU_POINTER_DEADZONE)
        axis_x = 0.0f;
    if (fabsf(axis_y) < DFU_POINTER_DEADZONE)
        axis_y = 0.0f;
    old_x = state->x;
    old_y = state->y;
    state->x += axis_x * speed;
    state->y += axis_y * speed;
    state->x = clamp_coordinate(state->x, state->width);
    state->y = clamp_coordinate(state->y, state->height);
    return state->x != old_x || state->y != old_y;
}

int dfu_pointer_apply_stick_delta(dfu_pointer_state *state, float axis_x,
                                  float axis_y, float pixels_per_second,
                                  uint64_t delta_ns)
{
    float old_x;
    float old_y;
    float speed;
    float seconds;

    if (!state || !isfinite(pixels_per_second) || pixels_per_second <= 0.0f ||
        !isfinite(axis_x) || !isfinite(axis_y) || delta_ns == 0u)
        return 0;
    if (delta_ns > UINT64_C(100000000))
        delta_ns = UINT64_C(100000000);
    speed = pixels_per_second;
    seconds = (float)delta_ns / 1000000000.0f;
    if (!isfinite(seconds) || seconds <= 0.0f)
        return 0;
    if (fabsf(axis_x) < DFU_POINTER_DEADZONE)
        axis_x = 0.0f;
    if (fabsf(axis_y) < DFU_POINTER_DEADZONE)
        axis_y = 0.0f;
    old_x = state->x;
    old_y = state->y;
    state->x += axis_x * speed * seconds;
    state->y += axis_y * speed * seconds;
    state->x = clamp_coordinate(state->x, state->width);
    state->y = clamp_coordinate(state->y, state->height);
    return state->x != old_x || state->y != old_y;
}

int dfu_pointer_map_controller_cursor_to_event(
    float cursor_x, float cursor_y, int unity_surface_width,
    int unity_surface_height, int event_width, int event_height,
    float *event_x, float *event_y)
{
    if (!event_x || !event_y || unity_surface_width <= 0 ||
        unity_surface_height <= 0 || event_width <= 0 || event_height <= 0 ||
        !isfinite(cursor_x) || !isfinite(cursor_y) || cursor_x < 0.0f ||
        cursor_y < 0.0f || cursor_x > (float)unity_surface_width ||
        cursor_y > (float)unity_surface_height)
        return 0;

    *event_x = cursor_x * (float)event_width /
               (float)unity_surface_width;
    *event_y = ((float)unity_surface_height - cursor_y) *
               (float)event_height / (float)unity_surface_height;
    return isfinite(*event_x) && isfinite(*event_y);
}

int dfu_pointer_map_to_ui(float event_x, float event_y,
                          int event_width, int event_height,
                          int root_width, int root_height,
                          int panel_width, int panel_height,
                          dfu_pointer_ui_mapping *mapping)
{
    float scale_x;
    float scale_y;
    float scale;

    if (!mapping || event_width <= 0 || event_height <= 0 ||
        root_width <= 0 || root_height <= 0 || panel_width <= 0 ||
        panel_height <= 0 || !isfinite(event_x) || !isfinite(event_y))
        return 0;

    mapping->root_x = event_x * (float)root_width / (float)event_width;
    mapping->root_y = event_y * (float)root_height / (float)event_height;
    mapping->in_root = event_x >= 0.0f && event_x < (float)event_width &&
                       event_y >= 0.0f && event_y < (float)event_height;

    scale_x = (float)root_width / (float)panel_width;
    scale_y = (float)root_height / (float)panel_height;
    scale = scale_x < scale_y ? scale_x : scale_y;
    mapping->panel_scale = scale;
    mapping->panel_origin_x = ((float)root_width -
                               (float)panel_width * scale) * 0.5f;
    mapping->panel_origin_y = ((float)root_height -
                               (float)panel_height * scale) * 0.5f;
    mapping->panel_x = (mapping->root_x - mapping->panel_origin_x) / scale;
    mapping->panel_y = (mapping->root_y - mapping->panel_origin_y) / scale;
    mapping->in_panel = mapping->in_root && mapping->panel_x >= 0.0f &&
                        mapping->panel_x < (float)panel_width &&
                        mapping->panel_y >= 0.0f &&
                        mapping->panel_y < (float)panel_height;
    return 1;
}
