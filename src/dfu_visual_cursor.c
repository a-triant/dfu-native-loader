/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_visual_cursor.h"

#include <math.h>
#include <string.h>

static float clamp_edge(float value, float maximum)
{
    if (!isfinite(value) || value < 0.0f)
        return 0.0f;
    if (value > maximum)
        return maximum;
    return value;
}

static void append_rectangle(dfu_visual_cursor_vertex *vertices,
                              size_t *count, float x0, float y0, float x1,
                              float y1, int width, int height)
{
    const float max_x = (float)width;
    const float max_y = (float)height;
    dfu_visual_cursor_vertex rectangle[6];

    x0 = clamp_edge(x0, max_x);
    x1 = clamp_edge(x1, max_x);
    y0 = clamp_edge(y0, max_y);
    y1 = clamp_edge(y1, max_y);
    if (x1 <= x0 || y1 <= y0 || *count + 6u > DFU_VISUAL_CURSOR_MAX_VERTICES)
        return;

    rectangle[0] = (dfu_visual_cursor_vertex){ x0, y0 };
    rectangle[1] = (dfu_visual_cursor_vertex){ x1, y0 };
    rectangle[2] = (dfu_visual_cursor_vertex){ x1, y1 };
    rectangle[3] = (dfu_visual_cursor_vertex){ x0, y0 };
    rectangle[4] = (dfu_visual_cursor_vertex){ x1, y1 };
    rectangle[5] = (dfu_visual_cursor_vertex){ x0, y1 };
    memcpy(vertices + *count, rectangle, sizeof(rectangle));
    *count += 6u;
}

int dfu_visual_cursor_build(const dfu_pointer_state *pointer,
                            dfu_visual_cursor_geometry *geometry)
{
    float x;
    float y;
    int width;
    int height;

    if (!pointer || !geometry || pointer->width <= 0 ||
        pointer->height <= 0)
        return 0;

    memset(geometry, 0, sizeof(*geometry));
    width = pointer->width;
    height = pointer->height;
    x = clamp_edge(pointer->x, (float)(width - 1));
    y = clamp_edge(pointer->y, (float)(height - 1));
    geometry->pointer_x = x;
    geometry->pointer_y = y;
    geometry->width = width;
    geometry->height = height;

    /* A small black/white crosshair remains visible over both dark and light
     * DFU controls.  The anchor is the exact MotionEvent pointer coordinate;
     * only the decorative arms are clipped at the physical surface edges. */
    append_rectangle(geometry->outer, &geometry->outer_vertex_count,
                     x - 7.0f, y - 2.0f, x + 7.0f, y + 2.0f, width, height);
    append_rectangle(geometry->outer, &geometry->outer_vertex_count,
                     x - 2.0f, y - 9.0f, x + 2.0f, y + 9.0f, width, height);
    append_rectangle(geometry->inner, &geometry->inner_vertex_count,
                     x - 6.0f, y - 1.0f, x + 6.0f, y + 1.0f, width, height);
    append_rectangle(geometry->inner, &geometry->inner_vertex_count,
                     x - 1.0f, y - 8.0f, x + 1.0f, y + 8.0f, width, height);
    return geometry->outer_vertex_count != 0u &&
           geometry->inner_vertex_count != 0u;
}

int dfu_visual_cursor_enabled_value(const char *value)
{
    if (!value)
        return 0;
    return strcmp(value, "1") == 0 || strcmp(value, "true") == 0 ||
           strcmp(value, "TRUE") == 0 || strcmp(value, "on") == 0 ||
           strcmp(value, "ON") == 0 || strcmp(value, "yes") == 0 ||
           strcmp(value, "YES") == 0;
}
