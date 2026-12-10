/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_ui_snap_geometry.h"

#include <math.h>

static int snap_valid_rect(const dfu_ui_snap_rect *rect)
{
    double right;
    double bottom;

    if (!rect || !isfinite(rect->x) || !isfinite(rect->y) ||
        !isfinite(rect->width) || !isfinite(rect->height) ||
        rect->width <= 0.0f || rect->height <= 0.0f)
        return 0;
    right = (double)rect->x + (double)rect->width;
    bottom = (double)rect->y + (double)rect->height;
    return isfinite(right) && isfinite(bottom) && right > rect->x &&
           bottom > rect->y;
}

int dfu_ui_snap_filter_rect(const dfu_ui_snap_rect *candidate, int enabled,
                            int ancestors_enabled,
                            const dfu_ui_snap_rect *usable,
                            dfu_ui_snap_rect *filtered)
{
    double candidate_right;
    double candidate_bottom;
    double usable_right;
    double usable_bottom;
    double left;
    double top;
    double right;
    double bottom;

    if (!enabled || !ancestors_enabled || !filtered ||
        !snap_valid_rect(candidate) || !snap_valid_rect(usable))
        return 0;
    candidate_right = (double)candidate->x + (double)candidate->width;
    candidate_bottom = (double)candidate->y + (double)candidate->height;
    usable_right = (double)usable->x + (double)usable->width;
    usable_bottom = (double)usable->y + (double)usable->height;
    left = fmax((double)candidate->x, (double)usable->x);
    top = fmax((double)candidate->y, (double)usable->y);
    right = fmin(candidate_right, usable_right);
    bottom = fmin(candidate_bottom, usable_bottom);
    if (!(right > left) || !(bottom > top))
        return 0;
    filtered->x = (float)left;
    filtered->y = (float)top;
    filtered->width = (float)(right - left);
    filtered->height = (float)(bottom - top);
    return snap_valid_rect(filtered);
}

static int snap_compare_geometry(
    const dfu_ui_snap_candidate *candidate_a,
    const dfu_ui_snap_candidate *candidate_b)
{
    int compare;

    compare = (candidate_a->rect.x > candidate_b->rect.x) -
              (candidate_a->rect.x < candidate_b->rect.x);
    if (compare != 0)
        return compare;
    compare = (candidate_a->rect.y > candidate_b->rect.y) -
              (candidate_a->rect.y < candidate_b->rect.y);
    if (compare != 0)
        return compare;
    compare = (candidate_a->rect.width > candidate_b->rect.width) -
              (candidate_a->rect.width < candidate_b->rect.width);
    if (compare != 0)
        return compare;
    compare = (candidate_a->rect.height > candidate_b->rect.height) -
              (candidate_a->rect.height < candidate_b->rect.height);
    if (compare != 0)
        return compare;
    if (candidate_a->identity < candidate_b->identity)
        return -1;
    if (candidate_a->identity > candidate_b->identity)
        return 1;
    return 0;
}

static int snap_compare_score(
    int lane_a, double directness_a, double primary_a,
    double perpendicular_a, double gap_a, double distance_a,
    const dfu_ui_snap_candidate *candidate_a, int lane_b,
    double directness_b, double primary_b, double perpendicular_b,
    double gap_b, double distance_b,
    const dfu_ui_snap_candidate *candidate_b)
{
    const double epsilon = 0.000001;
    int compare;

    if (lane_a != lane_b)
        return lane_a ? -1 : 1;
    if (lane_a) {
        if (primary_a < primary_b - epsilon)
            return -1;
        if (primary_a > primary_b + epsilon)
            return 1;
        if (perpendicular_a < perpendicular_b - epsilon)
            return -1;
        if (perpendicular_a > perpendicular_b + epsilon)
            return 1;
    } else {
        if (gap_a < gap_b - epsilon)
            return -1;
        if (gap_a > gap_b + epsilon)
            return 1;
        if (primary_a < primary_b - epsilon)
            return -1;
        if (primary_a > primary_b + epsilon)
            return 1;
        if (directness_a < directness_b - epsilon)
            return -1;
        if (directness_a > directness_b + epsilon)
            return 1;
    }
    if (distance_a < distance_b - epsilon)
        return -1;
    if (distance_a > distance_b + epsilon)
        return 1;
    compare = snap_compare_geometry(candidate_a, candidate_b);
    return compare;
}

static int snap_source_transverse_span(
    const dfu_ui_snap_candidate *candidates, size_t count,
    uintptr_t current_identity, dfu_ui_snap_direction direction,
    float reference_x, float reference_y, double *source_start,
    double *source_end, double *source_center)
{
    int vertical;

    if (!source_start || !source_end || !source_center ||
        !isfinite(reference_x) || !isfinite(reference_y))
        return 0;
    vertical = direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN;
    *source_start = vertical ? reference_x : reference_y;
    *source_end = *source_start;
    *source_center = *source_start;
    if (current_identity == 0 || !candidates)
        return 1;
    for (size_t index = 0; index < count; ++index) {
        const dfu_ui_snap_rect *rect = &candidates[index].rect;
        double start;
        double end;

        if (candidates[index].identity != current_identity ||
            !snap_valid_rect(rect))
            continue;
        start = vertical ? rect->x : rect->y;
        end = vertical ? (double)rect->x + rect->width
                       : (double)rect->y + rect->height;
        if (!isfinite(start) || !isfinite(end) || !(end > start))
            return 0;
        *source_start = start;
        *source_end = end;
        *source_center = (start + end) * 0.5;
        return isfinite(*source_center);
    }
    return 1;
}

static int snap_candidate_transverse_span(
    const dfu_ui_snap_rect *rect, dfu_ui_snap_direction direction,
    double *start, double *end)
{
    int vertical;

    if (!rect || !start || !end || !snap_valid_rect(rect))
        return 0;
    vertical = direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN;
    *start = vertical ? rect->x : rect->y;
    *end = vertical ? (double)rect->x + rect->width
                    : (double)rect->y + rect->height;
    return isfinite(*start) && isfinite(*end) && *end > *start;
}

static int snap_transverse_lane(double source_start, double source_end,
                                double candidate_start, double candidate_end,
                                double *gap)
{
    const double epsilon = 0.000001;

    if (!gap || !isfinite(source_start) || !isfinite(source_end) ||
        !isfinite(candidate_start) || !isfinite(candidate_end) ||
        !(source_end >= source_start) || !(candidate_end > candidate_start))
        return 0;
    if (candidate_start < source_end - epsilon &&
        candidate_end > source_start + epsilon) {
        *gap = 0.0;
        return 1;
    }
    if (candidate_end <= source_start)
        *gap = source_start - candidate_end;
    else if (source_end <= candidate_start)
        *gap = candidate_start - source_end;
    else
        *gap = 0.0;
    return isfinite(*gap) && *gap >= 0.0;
}

int dfu_ui_snap_choose_target(const dfu_ui_snap_candidate *candidates,
                              size_t count, uintptr_t current_identity,
                              float reference_x, float reference_y,
                              dfu_ui_snap_direction direction,
                              size_t *chosen_index)
{
    size_t best_index = 0;
    const dfu_ui_snap_candidate *best = NULL;
    double source_start;
    double source_end;
    double source_center;
    double best_primary = 0.0;
    double best_perpendicular = 0.0;
    double best_gap = 0.0;
    double best_directness = 0.0;
    double best_distance = 0.0;
    int best_lane = 0;

    if (!candidates || !chosen_index || !isfinite(reference_x) ||
        !isfinite(reference_y) || direction < DFU_UI_SNAP_UP ||
        direction > DFU_UI_SNAP_RIGHT)
        return -1;
    if (!snap_source_transverse_span(
            candidates, count, current_identity, direction, reference_x,
            reference_y, &source_start, &source_end, &source_center))
        return -1;
    for (size_t index = 0; index < count; ++index) {
        const dfu_ui_snap_candidate *candidate = &candidates[index];
        double center_x;
        double center_y;
        double delta_x;
        double delta_y;
        double primary;
        double perpendicular;
        double candidate_start;
        double candidate_end;
        double gap;
        double directness;
        double distance;
        int lane;
        int compare;

        if (candidate->identity == 0 ||
            candidate->identity == current_identity ||
            !snap_valid_rect(&candidate->rect))
            continue;
        center_x = (double)candidate->rect.x +
                   (double)candidate->rect.width * 0.5;
        center_y = (double)candidate->rect.y +
                   (double)candidate->rect.height * 0.5;
        delta_x = center_x - (double)reference_x;
        delta_y = center_y - (double)reference_y;
        switch (direction) {
        case DFU_UI_SNAP_UP:
            primary = -delta_y;
            perpendicular = fabs((double)center_x - source_center);
            break;
        case DFU_UI_SNAP_DOWN:
            primary = delta_y;
            perpendicular = fabs((double)center_x - source_center);
            break;
        case DFU_UI_SNAP_LEFT:
            primary = -delta_x;
            perpendicular = fabs((double)center_y - source_center);
            break;
        case DFU_UI_SNAP_RIGHT:
            primary = delta_x;
            perpendicular = fabs((double)center_y - source_center);
            break;
        default:
            continue;
        }
        if (!(primary > 0.000001))
            continue;
        if (!isfinite(primary) ||
            !snap_candidate_transverse_span(&candidate->rect, direction,
                                             &candidate_start,
                                             &candidate_end) ||
            !snap_transverse_lane(source_start, source_end, candidate_start,
                                  candidate_end, &gap))
            continue;
        distance = hypot(delta_x, delta_y);
        if (!isfinite(distance))
            continue;
        lane = gap == 0.0 &&
               candidate_start < source_end - 0.000001 &&
               candidate_end > source_start + 0.000001;
        directness = lane ? 0.0 : gap / primary;
        if (!isfinite(directness))
            continue;
        if (!best) {
            best = candidate;
            best_index = index;
            best_lane = lane;
            best_directness = directness;
            best_primary = primary;
            best_perpendicular = perpendicular;
            best_gap = gap;
            best_distance = distance;
            continue;
        }
        compare = snap_compare_score(
            lane, directness, primary, perpendicular, gap, distance, candidate,
            best_lane, best_directness, best_primary, best_perpendicular,
            best_gap, best_distance, best);
        if (compare < 0) {
            best = candidate;
            best_index = index;
            best_lane = lane;
            best_directness = directness;
            best_primary = primary;
            best_perpendicular = perpendicular;
            best_gap = gap;
            best_distance = distance;
        }
    }
    if (!best)
        return -1;
    *chosen_index = best_index;
    return 0;
}

int dfu_ui_snap_choose_column_target(const dfu_ui_snap_candidate *candidates,
                                     size_t count, uintptr_t current_identity,
                                     float reference_x, float reference_y,
                                     dfu_ui_snap_direction direction,
                                     size_t *chosen_index)
{
    size_t best_index = 0;
    const dfu_ui_snap_candidate *best = NULL;
    double source_start;
    double source_end;
    double source_center;
    double best_overlap = 0.0;
    double best_primary = 0.0;
    double best_perpendicular = 0.0;

    if (!candidates || !chosen_index || !isfinite(reference_x) ||
        !isfinite(reference_y) || direction < DFU_UI_SNAP_UP ||
        direction > DFU_UI_SNAP_RIGHT)
        return -1;
    if (!snap_source_transverse_span(
            candidates, count, current_identity, direction, reference_x,
            reference_y, &source_start, &source_end, &source_center))
        return -1;
    for (size_t index = 0; index < count; ++index) {
        const dfu_ui_snap_candidate *candidate = &candidates[index];
        double center_x;
        double center_y;
        double delta_x;
        double delta_y;
        double primary;
        double perpendicular;
        double candidate_start;
        double candidate_end;
        double overlap;
        int compare;

        if (candidate->identity == 0 ||
            candidate->identity == current_identity ||
            !snap_valid_rect(&candidate->rect))
            continue;
        center_x = (double)candidate->rect.x +
                   (double)candidate->rect.width * 0.5;
        center_y = (double)candidate->rect.y +
                   (double)candidate->rect.height * 0.5;
        delta_x = center_x - (double)reference_x;
        delta_y = center_y - (double)reference_y;
        switch (direction) {
        case DFU_UI_SNAP_UP:
            primary = -delta_y;
            perpendicular = fabs((double)center_x - source_center);
            break;
        case DFU_UI_SNAP_DOWN:
            primary = delta_y;
            perpendicular = fabs((double)center_x - source_center);
            break;
        case DFU_UI_SNAP_LEFT:
            primary = -delta_x;
            perpendicular = fabs((double)center_y - source_center);
            break;
        case DFU_UI_SNAP_RIGHT:
            primary = delta_x;
            perpendicular = fabs((double)center_y - source_center);
            break;
        default:
            continue;
        }
        if (!(primary > 0.000001) || !isfinite(primary) ||
            !snap_candidate_transverse_span(&candidate->rect, direction,
                                            &candidate_start,
                                            &candidate_end))
            continue;
        overlap = fmin(source_end, candidate_end) -
                  fmax(source_start, candidate_start);
        if (!(overlap > 0.000001) || !isfinite(overlap))
            continue;
        if (!best) {
            best = candidate;
            best_index = index;
            best_overlap = overlap;
            best_primary = primary;
            best_perpendicular = perpendicular;
            continue;
        }
        if (overlap > best_overlap + 0.000001)
            compare = -1;
        else if (overlap < best_overlap - 0.000001)
            compare = 1;
        else if (primary < best_primary - 0.000001)
            compare = -1;
        else if (primary > best_primary + 0.000001)
            compare = 1;
        else if (perpendicular < best_perpendicular - 0.000001)
            compare = -1;
        else if (perpendicular > best_perpendicular + 0.000001)
            compare = 1;
        else
            compare = snap_compare_geometry(candidate, best);
        if (compare < 0) {
            best = candidate;
            best_index = index;
            best_overlap = overlap;
            best_primary = primary;
            best_perpendicular = perpendicular;
        }
    }
    if (!best)
        return -1;
    *chosen_index = best_index;
    return 0;
}

int dfu_ui_snap_choose_initial_target(const dfu_ui_snap_candidate *candidates,
                                      size_t count, float reference_x,
                                      float reference_y,
                                      dfu_ui_snap_direction direction,
                                      size_t *chosen_index)
{
    size_t best_index = 0;
    const dfu_ui_snap_candidate *best = NULL;
    double best_distance = 0.0;

    if (!candidates || !chosen_index || !isfinite(reference_x) ||
        !isfinite(reference_y) || direction < DFU_UI_SNAP_UP ||
        direction > DFU_UI_SNAP_RIGHT)
        return -1;
    if (dfu_ui_snap_choose_target(candidates, count, 0, reference_x,
                                  reference_y, direction, chosen_index) == 0)
        return 0;
    for (size_t index = 0; index < count; ++index) {
        const dfu_ui_snap_candidate *candidate = &candidates[index];
        double center_x;
        double center_y;
        double distance;
        int compare;

        if (candidate->identity == 0 || !snap_valid_rect(&candidate->rect))
            continue;
        center_x = (double)candidate->rect.x +
                   (double)candidate->rect.width * 0.5;
        center_y = (double)candidate->rect.y +
                   (double)candidate->rect.height * 0.5;
        distance = hypot(center_x - (double)reference_x,
                         center_y - (double)reference_y);
        if (!best) {
            best = candidate;
            best_index = index;
            best_distance = distance;
            continue;
        }
        if (distance < best_distance - 0.000001)
            compare = -1;
        else if (distance > best_distance + 0.000001)
            compare = 1;
        else
            compare = snap_compare_geometry(candidate, best);
        if (compare < 0) {
            best = candidate;
            best_index = index;
            best_distance = distance;
        }
    }
    if (!best)
        return -1;
    *chosen_index = best_index;
    return 0;
}

int dfu_ui_snap_cursor_for_rect(const dfu_ui_snap_rect *rect,
                                int surface_width, int surface_height,
                                float *cursor_x, float *cursor_y)
{
    float x;
    float y;

    if (!cursor_x || !cursor_y || surface_width <= 0 || surface_height <= 0 ||
        !snap_valid_rect(rect))
        return 0;
    x = rect->x + rect->width * 0.5f;
    y = (float)surface_height - (rect->y + rect->height * 0.5f);
    if (x < 0.0f)
        x = 0.0f;
    if (x > (float)surface_width)
        x = (float)surface_width;
    if (y < 0.0f)
        y = 0.0f;
    if (y > (float)surface_height)
        y = (float)surface_height;
    *cursor_x = x;
    *cursor_y = y;
    return isfinite(x) && isfinite(y);
}

int dfu_ui_snap_should_consume_dpad(int osk_visible, int snap_eligible,
                                    int snap_owned)
{
    if (osk_visible)
        return 0;
    return snap_eligible || snap_owned;
}
