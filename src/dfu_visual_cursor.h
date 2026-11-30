/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_VISUAL_CURSOR_H
#define DFU_VISUAL_CURSOR_H

#include <stddef.h>

#include "dfu_pointer.h"

#define DFU_VISUAL_CURSOR_MAX_VERTICES 12u

typedef struct dfu_visual_cursor_vertex {
    float x;
    float y;
} dfu_visual_cursor_vertex;

/* Coordinates are top-left physical pixels.  The outer vertices are the
 * opaque black crosshair outline and the inner vertices are its white face.
 * The geometry builder is pure: it never changes the native pointer state. */
typedef struct dfu_visual_cursor_geometry {
    float pointer_x;
    float pointer_y;
    int width;
    int height;
    size_t outer_vertex_count;
    size_t inner_vertex_count;
    dfu_visual_cursor_vertex outer[DFU_VISUAL_CURSOR_MAX_VERTICES];
    dfu_visual_cursor_vertex inner[DFU_VISUAL_CURSOR_MAX_VERTICES];
} dfu_visual_cursor_geometry;

int dfu_visual_cursor_build(const dfu_pointer_state *pointer,
                            dfu_visual_cursor_geometry *geometry);
int dfu_visual_cursor_enabled_value(const char *value);

#endif /* DFU_VISUAL_CURSOR_H */
