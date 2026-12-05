/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_performance_osd.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static uint64_t performance_now_ns(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

static uint64_t saturating_add_u64(uint64_t left, uint64_t right)
{
    if (UINT64_MAX - left < right)
        return UINT64_MAX;
    return left + right;
}

static int line_key_matches(const char *line, const char *key,
                            const char **value)
{
    size_t length;
    const char *cursor;

    if (!line || !key || !value)
        return 0;
    length = strlen(key);
    if (strncmp(line, key, length) != 0)
        return 0;
    cursor = line + length;
    if (*cursor != ':' && !isspace((unsigned char)*cursor))
        return 0;
    while (*cursor == ':' || isspace((unsigned char)*cursor))
        ++cursor;
    *value = cursor;
    return 1;
}

static int parse_decimal_u64(const char *text, uint64_t *value)
{
    char *end;
    unsigned long long parsed;

    if (!text || !value)
        return 0;
    while (isspace((unsigned char)*text))
        ++text;
    errno = 0;
    parsed = strtoull(text, &end, 10);
    if (errno != 0 || end == text)
        return 0;
    *value = (uint64_t)parsed;
    return 1;
}

int dfu_performance_parse_u64_value(const char *line, const char *key,
                                    uint64_t *value)
{
    const char *text;

    if (!line_key_matches(line, key, &text))
        return 0;
    return parse_decimal_u64(text, value);
}

int dfu_performance_parse_gpu_load(const char *text, uint64_t *percent)
{
    char *end;
    unsigned long long parsed;

    if (!text || !percent)
        return 0;
    while (isspace((unsigned char)*text))
        ++text;
    errno = 0;
    parsed = strtoull(text, &end, 10);
    if (errno != 0 || end == text || parsed > 100u)
        return 0;
    if (*end != '\0' && *end != '@' && !isspace((unsigned char)*end))
        return 0;
    *percent = (uint64_t)parsed;
    return 1;
}

int dfu_performance_osd_compute_graph_layout(
    int width, int height, dfu_performance_osd_graph_layout *layout)
{
    int margin;
    int top_height;
    int footer_height;
    int footer_y;
    int plot_panel_bottom;
    int axis_left;
    int axis_top;
    int axis_bottom;

    if (!layout || width <= 0 || height <= 0) {
        if (layout)
            memset(layout, 0, sizeof(*layout));
        return 0;
    }
    memset(layout, 0, sizeof(*layout));
    margin = width >= 480 ? 8 : 4;
    top_height = height >= 360 ? 62 : 40;
    footer_height = height >= 360 ? 48 : 32;
    footer_y = height - margin - footer_height;
    layout->width = width;
    layout->height = height;
    layout->top_x = margin;
    layout->top_y = margin;
    layout->top_width = width - margin * 2;
    layout->top_height = top_height;
    layout->plot_panel_x = margin;
    layout->plot_panel_y = margin + top_height + 6;
    layout->plot_panel_width = width - margin * 2;
    plot_panel_bottom = footer_y - 6;
    layout->plot_panel_height = plot_panel_bottom - layout->plot_panel_y;
    layout->footer_x = margin;
    layout->footer_y = footer_y;
    layout->footer_width = width - margin * 2;
    layout->footer_height = footer_height;
    axis_left = width >= 480 ? 40 : 24;
    axis_top = height >= 360 ? 18 : 12;
    axis_bottom = height >= 360 ? 14 : 10;
    layout->plot_x = layout->plot_panel_x + axis_left;
    layout->plot_y = layout->plot_panel_y + axis_top;
    layout->plot_width = layout->plot_panel_width - axis_left - margin;
    layout->plot_height = layout->plot_panel_height - axis_top - axis_bottom;
    if (layout->top_width <= 0 || layout->top_height <= 0 ||
        layout->plot_panel_width <= 0 || layout->plot_panel_height <= 0 ||
        layout->plot_width <= 0 || layout->plot_height <= 0 ||
        layout->footer_width <= 0 || layout->footer_height <= 0 ||
        layout->footer_y < 0 ||
        layout->footer_y + layout->footer_height > height)
        return 0;
    return 1;
}

int dfu_performance_osd_compute_text_layout(
    int width, int height, dfu_performance_osd_screen screen,
    size_t line_count, dfu_performance_osd_text_layout *layout)
{
    int margin;
    int padding;
    int preferred_width;
    unsigned scale_milli;

    if (!layout || width <= 0 || height <= 0 || line_count == 0u ||
        line_count > DFU_PERFORMANCE_OSD_MAX_LINES ||
        screen < DFU_PERFORMANCE_OSD_SCREEN_COMPACT ||
        screen >= DFU_PERFORMANCE_OSD_SCREEN_COUNT) {
        if (layout)
            memset(layout, 0, sizeof(*layout));
        return 0;
    }
    memset(layout, 0, sizeof(*layout));
    margin = width >= 480 ? 8 : 4;
    padding = width >= 480 ? 8 : 4;
    if (screen == DFU_PERFORMANCE_OSD_SCREEN_DETAILED) {
        preferred_width = 500;
        scale_milli = 1250u;
    } else {
        preferred_width = 420;
        scale_milli = 1550u;
    }
    layout->width = width;
    layout->height = height;
    layout->panel_x = margin;
    layout->panel_y = margin;
    layout->panel_width = preferred_width;
    if (layout->panel_width > width - margin * 2)
        layout->panel_width = width - margin * 2;
    layout->line_height = (int)((7u * scale_milli + 999u) / 1000u) + 5;
    layout->panel_height = padding * 2 +
                           (int)line_count * layout->line_height;
    if (layout->panel_height > height - margin * 2) {
        layout->line_height = (height - margin * 2 - padding * 2) /
                              (int)line_count;
        layout->panel_height = padding * 2 +
                               (int)line_count * layout->line_height;
    }
    layout->text_x = layout->panel_x + padding;
    layout->text_y = layout->panel_y + padding;
    layout->text_width = layout->panel_width - padding * 2;
    layout->font_scale_milli = scale_milli;
    layout->line_count = line_count;
    if (layout->panel_width <= 0 || layout->panel_height <= 0 ||
        layout->line_height < 8 || layout->text_width <= 0 ||
        layout->panel_x + layout->panel_width > width ||
        layout->panel_y + layout->panel_height > height)
        return 0;
    return 1;
}

int dfu_performance_parse_kb_value(const char *line, const char *key,
                                   uint64_t *bytes)
{
    const char *text;
    uint64_t kilobytes;

    if (!line_key_matches(line, key, &text) ||
        !parse_decimal_u64(text, &kilobytes))
        return 0;
    if (kilobytes > UINT64_MAX / UINT64_C(1024))
        *bytes = UINT64_MAX;
    else
        *bytes = kilobytes * UINT64_C(1024);
    return 1;
}

#define DFU_PERFORMANCE_PSS_LINE_CAPACITY 512u

static int parse_pss_line(const char *line, size_t length, uint64_t *bytes)
{
    char bounded_line[DFU_PERFORMANCE_PSS_LINE_CAPACITY];

    if (!line || !bytes || length >= sizeof(bounded_line))
        return 0;
    memcpy(bounded_line, line, length);
    bounded_line[length] = '\0';
    return dfu_performance_parse_kb_value(bounded_line, "Pss", bytes);
}

static int pss_label_present(const char *line, size_t length)
{
    return line && length >= 3u && memcmp(line, "Pss", 3u) == 0 &&
           (length == 3u || line[3] == ':' ||
            isspace((unsigned char)line[3]));
}

static int parse_pss_text(const char *text, size_t length, int sum_entries,
                          uint64_t *pss_bytes, size_t *entry_count)
{
    size_t offset = 0;
    size_t count = 0;
    uint64_t total = 0;

    if (!text || !pss_bytes || length == 0 ||
        length > (size_t)DFU_PERFORMANCE_OSD_PSS_MAX_BYTES)
        return 0;
    while (offset < length) {
        const char *line = text + offset;
        const char *newline = memchr(line, '\n', length - offset);
        size_t line_length = newline ? (size_t)(newline - line)
                                     : length - offset;
        uint64_t value;

        if (pss_label_present(line, line_length)) {
            if (!parse_pss_line(line, line_length, &value))
                return 0;
            if ((!sum_entries && count != 0u) ||
                count >= DFU_PERFORMANCE_OSD_PSS_MAX_ENTRIES)
                return 0;
            total = saturating_add_u64(total, value);
            ++count;
        }
        if (!newline)
            break;
        offset = (size_t)(newline - text) + 1u;
    }
    if (count == 0u)
        return 0;
    *pss_bytes = total;
    if (entry_count)
        *entry_count = count;
    return 1;
}

int dfu_performance_parse_pss_rollup(const char *text, size_t length,
                                     uint64_t *pss_bytes)
{
    return parse_pss_text(text, length, 0, pss_bytes, NULL);
}

int dfu_performance_sum_pss_smaps(const char *text, size_t length,
                                  uint64_t *pss_bytes, size_t *entry_count)
{
    return parse_pss_text(text, length, 1, pss_bytes, entry_count);
}

static int read_pss_file(const char *path, int sum_entries,
                         uint64_t *pss_bytes, size_t *entry_count)
{
    char line[DFU_PERFORMANCE_PSS_LINE_CAPACITY];
    FILE *file;
    size_t bytes_read = 0;
    size_t count = 0;
    uint64_t total = 0;

    if (!path || !pss_bytes)
        return 0;
    file = fopen(path, "r");
    if (!file)
        return 0;
    while (fgets(line, sizeof(line), file)) {
        size_t line_length = strlen(line);

        if (bytes_read > (size_t)DFU_PERFORMANCE_OSD_PSS_MAX_BYTES ||
            line_length >
                (size_t)DFU_PERFORMANCE_OSD_PSS_MAX_BYTES - bytes_read) {
            fclose(file);
            return 0;
        }
        bytes_read += line_length;
        if (pss_label_present(line, line_length)) {
            uint64_t value;

            if (!parse_pss_line(line, line_length, &value) ||
                (!sum_entries && count != 0u) ||
                count >= DFU_PERFORMANCE_OSD_PSS_MAX_ENTRIES) {
                fclose(file);
                return 0;
            }
            total = saturating_add_u64(total, value);
            ++count;
        }
    }
    if (ferror(file) || count == 0u) {
        fclose(file);
        return 0;
    }
    fclose(file);
    *pss_bytes = total;
    if (entry_count)
        *entry_count = count;
    return 1;
}

double dfu_performance_cpu_percent(uint64_t delta_ticks,
                                   uint64_t elapsed_ns,
                                   long clock_ticks_per_second)
{
    if (delta_ticks == 0 || elapsed_ns == 0 || clock_ticks_per_second <= 0)
        return 0.0;
    return ((double)delta_ticks * 100000000000.0) /
           ((double)elapsed_ns * (double)clock_ticks_per_second);
}

double dfu_performance_busy_percent(uint64_t delta_total,
                                    uint64_t delta_idle)
{
    if (delta_total == 0 || delta_idle > delta_total)
        return 0.0;
    return ((double)(delta_total - delta_idle) * 100.0) /
           (double)delta_total;
}

int dfu_performance_parse_zram_mm_stat(const char *line,
                                       uint64_t *orig_data_bytes,
                                       uint64_t *compr_data_bytes,
                                       uint64_t *mem_used_bytes)
{
    const char *cursor = line;
    uint64_t values[3];
    char *end;

    if (!line || !orig_data_bytes || !compr_data_bytes || !mem_used_bytes)
        return 0;
    for (unsigned index = 0; index < 3u; ++index) {
        unsigned long long parsed;

        while (isspace((unsigned char)*cursor))
            ++cursor;
        errno = 0;
        parsed = strtoull(cursor, &end, 10);
        if (errno != 0 || end == cursor)
            return 0;
        values[index] = (uint64_t)parsed;
        cursor = end;
    }
    *orig_data_bytes = values[0];
    *compr_data_bytes = values[1];
    *mem_used_bytes = values[2];
    return 1;
}

static int read_line_value(const char *path, const char *key,
                           uint64_t *value, int kilobytes)
{
    char line[256];
    FILE *file;
    int result = 0;

    if (!path || !key || !value)
        return 0;
    file = fopen(path, "r");
    if (!file)
        return 0;
    while (fgets(line, sizeof(line), file)) {
        if (kilobytes
                ? dfu_performance_parse_kb_value(line, key, value)
                : dfu_performance_parse_u64_value(line, key, value)) {
            result = 1;
            break;
        }
    }
    fclose(file);
    return result;
}

static int read_first_value(const char *const *paths, size_t path_count,
                            uint64_t *value)
{
    char line[128];

    if (!paths || !value)
        return 0;
    for (size_t index = 0; index < path_count; ++index) {
        FILE *file;
        char *end;
        unsigned long long parsed;

        file = fopen(paths[index], "r");
        if (!file)
            continue;
        if (!fgets(line, sizeof(line), file)) {
            fclose(file);
            continue;
        }
        fclose(file);
        errno = 0;
        parsed = strtoull(line, &end, 10);
        if (errno == 0 && end != line) {
            *value = (uint64_t)parsed;
            return 1;
        }
    }
    return 0;
}

static int read_first_gpu_load(const char *const *paths, size_t path_count,
                               uint64_t *percent)
{
    char line[128];

    if (!paths || !percent)
        return 0;
    for (size_t index = 0; index < path_count; ++index) {
        FILE *file = fopen(paths[index], "r");

        if (!file)
            continue;
        if (fgets(line, sizeof(line), file)) {
            fclose(file);
            if (dfu_performance_parse_gpu_load(line, percent))
                return 1;
        } else {
            fclose(file);
        }
    }
    return 0;
}

static int read_status_value(const char *key, uint64_t *value)
{
    return read_line_value("/proc/self/status", key, value, 1);
}

static void sample_memory(dfu_performance_osd *state)
{
    char line[256];
    FILE *file;
    uint64_t value;
    uint64_t swap_free_bytes = 0;
    int rss_available;
    int vmswap_available;
    int mem_total = 0;
    int mem_available = 0;
    int swap_total = 0;
    int swap_free = 0;

    if (!state)
        return;
    state->metrics.mem_total_available = 0;
    state->metrics.mem_available_available = 0;
    state->metrics.swap_available = 0;
    state->metrics.swap_total_bytes = 0;
    state->metrics.swap_used_bytes = 0;
    rss_available = read_status_value("VmRSS", &value);
    state->metrics.rss_available = rss_available;
    state->metrics.rss_bytes = rss_available ? value : 0;
    vmswap_available = read_status_value("VmSwap", &value);
    state->metrics.vmswap_available = vmswap_available;
    state->metrics.vmswap_bytes = vmswap_available ? value : 0;
    file = fopen("/proc/meminfo", "r");
    if (file) {
        while (fgets(line, sizeof(line), file)) {
            if (dfu_performance_parse_kb_value(line, "MemTotal", &value)) {
                state->metrics.mem_total_bytes = value;
                mem_total = 1;
            } else if (dfu_performance_parse_kb_value(
                         line, "MemAvailable", &value)) {
                state->metrics.mem_available_bytes = value;
                mem_available = 1;
            } else if (dfu_performance_parse_kb_value(
                           line, "SwapTotal", &value)) {
                state->metrics.swap_total_bytes = value;
                swap_total = 1;
            } else if (dfu_performance_parse_kb_value(
                           line, "SwapFree", &value)) {
                swap_free_bytes = value;
                swap_free = 1;
            }
        }
        fclose(file);
    }
    state->metrics.mem_total_available = mem_total;
    if (swap_total && swap_free) {
        state->metrics.swap_used_bytes =
            state->metrics.swap_total_bytes >= swap_free_bytes
                ? state->metrics.swap_total_bytes - swap_free_bytes
                : 0;
        state->metrics.swap_available = 1;
    } else {
        state->metrics.swap_available = 0;
        state->metrics.swap_used_bytes = 0;
    }
    state->metrics.mem_available_available = mem_available;
}

static void sample_pss(dfu_performance_osd *state)
{
    uint64_t value;
    size_t entry_count;

    if (!state)
        return;
    state->metrics.pss_available = 0;
    state->metrics.pss_source = DFU_PERFORMANCE_PSS_SOURCE_NONE;
    state->metrics.pss_bytes = 0;
    if (read_pss_file("/proc/self/smaps_rollup", 0, &value, &entry_count)) {
        state->metrics.pss_available = 1;
        state->metrics.pss_source = DFU_PERFORMANCE_PSS_SOURCE_ROLLUP;
        state->metrics.pss_bytes = value;
    } else if (read_pss_file("/proc/self/smaps", 1, &value, &entry_count)) {
        state->metrics.pss_available = 1;
        state->metrics.pss_source = DFU_PERFORMANCE_PSS_SOURCE_SMAPS;
        state->metrics.pss_bytes = value;
    }
}

static int read_process_ticks(uint64_t *ticks)
{
    char line[512];
    char *close_paren;
    char *cursor;
    char *state_end;
    FILE *file;
    unsigned field = 4;
    uint64_t utime = 0;
    uint64_t stime = 0;

    if (!ticks)
        return 0;
    file = fopen("/proc/self/stat", "r");
    if (!file)
        return 0;
    if (!fgets(line, sizeof(line), file)) {
        fclose(file);
        return 0;
    }
    fclose(file);
    close_paren = strrchr(line, ')');
    if (!close_paren || close_paren[1] == '\0')
        return 0;
    cursor = close_paren + 1;
    while (isspace((unsigned char)*cursor))
        ++cursor;
    if (!*cursor)
        return 0;
    state_end = cursor;
    while (*state_end && !isspace((unsigned char)*state_end))
        ++state_end;
    cursor = state_end;
    while (*cursor && field <= 15u) {
        char *end;
        unsigned long long value;

        while (isspace((unsigned char)*cursor))
            ++cursor;
        if (!*cursor)
            break;
        errno = 0;
        value = strtoull(cursor, &end, 10);
        if (errno != 0 || end == cursor)
            return 0;
        if (field == 14u)
            utime = (uint64_t)value;
        else if (field == 15u)
            stime = (uint64_t)value;
        cursor = end;
        ++field;
    }
    if (field <= 15u)
        return 0;
    *ticks = saturating_add_u64(utime, stime);
    return 1;
}

static void sample_process_cpu(dfu_performance_osd *state, uint64_t now_ns)
{
    uint64_t ticks;
    long clock_ticks;

    if (!state)
        return;
    state->metrics.process_cpu_available = 0;
    if (!read_process_ticks(&ticks))
        return;
    clock_ticks = state->clock_ticks_per_second;
    if (clock_ticks <= 0)
        clock_ticks = sysconf(_SC_CLK_TCK);
    if (clock_ticks <= 0)
        return;
    state->clock_ticks_per_second = clock_ticks;
    if (state->previous_process_valid &&
        ticks >= state->previous_process_ticks &&
        now_ns > state->previous_process_sample_ns) {
        state->metrics.process_cpu_percent = dfu_performance_cpu_percent(
            ticks - state->previous_process_ticks,
            now_ns - state->previous_process_sample_ns, clock_ticks);
        state->metrics.process_cpu_available = 1;
    }
    state->previous_process_ticks = ticks;
    state->previous_process_sample_ns = now_ns;
    state->previous_process_valid = 1;
}

int dfu_performance_parse_cpu_line(const char *line, unsigned *index,
                                   uint64_t *total, uint64_t *idle)
{
    const char *cursor;
    char *end;
    uint64_t values[10] = { 0 };
    size_t count = 0;
    unsigned long long parsed_index;
    unsigned cpu_index;

    if (!line || strncmp(line, "cpu", 3) != 0 ||
        !isdigit((unsigned char)line[3]))
        return 0;
    cursor = line + 3;
    errno = 0;
    parsed_index = strtoull(cursor, &end, 10);
    if (errno != 0 || end == cursor || parsed_index > UINT_MAX)
        return 0;
    cpu_index = (unsigned)parsed_index;
    cursor = end;
    while (*cursor && count < sizeof(values) / sizeof(values[0])) {
        char *end;
        unsigned long long value;

        while (isspace((unsigned char)*cursor))
            ++cursor;
        if (!*cursor)
            break;
        errno = 0;
        value = strtoull(cursor, &end, 10);
        if (errno != 0 || end == cursor)
            break;
        values[count++] = (uint64_t)value;
        cursor = end;
    }
    if (count < 4u)
        return 0;
    *index = cpu_index;
    *idle = saturating_add_u64(values[3], count > 4u ? values[4] : 0);
    *total = 0;
    for (size_t value_index = 0; value_index < count; ++value_index)
        *total = saturating_add_u64(*total, values[value_index]);
    return 1;
}

int dfu_performance_format_core_line(char *destination, size_t capacity,
                                     const double *per_core_percent,
                                     size_t core_count)
{
    size_t used;
    int written;

    if (!destination || capacity == 0u ||
        (core_count != 0u && !per_core_percent) ||
        core_count > DFU_PERFORMANCE_OSD_MAX_CORES) {
        if (destination && capacity > 0u)
            destination[0] = '\0';
        return 0;
    }
    written = snprintf(destination, capacity, "Cores");
    if (written < 0 || (size_t)written >= capacity) {
        destination[0] = '\0';
        return 0;
    }
    used = (size_t)written;
    for (size_t index = 0; index < core_count; ++index) {
        double value = per_core_percent[index];
        unsigned percent;

        if (!(value >= 0.0))
            percent = 0u;
        else if (value >= 100.0)
            percent = 100u;
        else
            percent = (unsigned)(value + 0.5);
        written = snprintf(destination + used, capacity - used, " %u",
                           percent);
        if (written < 0 || (size_t)written >= capacity - used) {
            /* Do not publish a line containing a complete prefix plus a
             * partial trailing core value.  The caller can replace it with
             * the honest unavailable form. */
            destination[0] = '\0';
            return 0;
        }
        used += (size_t)written;
    }
    return 1;
}

static void sample_per_core_cpu(dfu_performance_osd *state)
{
    char line[512];
    uint64_t totals[DFU_PERFORMANCE_OSD_MAX_CORES];
    uint64_t idles[DFU_PERFORMANCE_OSD_MAX_CORES];
    size_t count = 0;
    FILE *file;

    if (!state)
        return;
    state->metrics.per_core_cpu_available = 0;
    state->metrics.core_count = 0;
    memset(state->metrics.per_core_percent, 0,
           sizeof(state->metrics.per_core_percent));
    memset(totals, 0, sizeof(totals));
    memset(idles, 0, sizeof(idles));
    file = fopen("/proc/stat", "r");
    if (!file)
        return;
    while (fgets(line, sizeof(line), file)) {
        unsigned index;
        uint64_t total;
        uint64_t idle;

        if (!dfu_performance_parse_cpu_line(line, &index, &total, &idle) ||
            index >= DFU_PERFORMANCE_OSD_MAX_CORES)
            continue;
        if (index >= count)
            count = (size_t)index + 1u;
        totals[index] = total;
        idles[index] = idle;
    }
    fclose(file);
    if (count == 0)
        return;
    if (state->previous_core_valid) {
        size_t comparable = count < state->previous_core_count
                                ? count
                                : state->previous_core_count;
        for (size_t index = 0; index < comparable; ++index) {
            if (totals[index] >= state->previous_core_total[index] &&
                idles[index] >= state->previous_core_idle[index])
                state->metrics.per_core_percent[index] =
                    dfu_performance_busy_percent(
                        totals[index] - state->previous_core_total[index],
                        idles[index] - state->previous_core_idle[index]);
        }
        state->metrics.core_count = comparable;
        state->metrics.per_core_cpu_available = comparable > 0;
    }
    memcpy(state->previous_core_total, totals, sizeof(totals));
    memcpy(state->previous_core_idle, idles, sizeof(idles));
    state->previous_core_count = count;
    state->previous_core_valid = 1;
}

static void sample_cpu_frequency(dfu_performance_osd *state)
{
    static const char *const paths[] = {
        "/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq",
        "/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_cur_freq",
    };
    uint64_t value;

    if (!state)
        return;
    state->metrics.cpu_frequency_available = 0;
    if (!read_first_value(paths, sizeof(paths) / sizeof(paths[0]), &value))
        return;
    state->metrics.cpu_frequency_mhz = (double)value / 1000.0;
    state->metrics.cpu_frequency_available = 1;
}

static void sample_temperature(dfu_performance_osd *state)
{
    char path[96];
    uint64_t value;

    if (!state)
        return;
    state->metrics.temperature_available = 0;
    for (unsigned index = 0; index < 8u; ++index) {
        (void)snprintf(path, sizeof(path),
                       "/sys/class/thermal/thermal_zone%u/temp", index);
        if (read_first_value((const char *const[]){ path }, 1, &value)) {
            state->metrics.temperature_c = (double)value / 1000.0;
            state->metrics.temperature_available = 1;
            return;
        }
    }
}

static void sample_zram(dfu_performance_osd *state)
{
    static const char *const disk_paths[] = {
        "/sys/block/zram0/disksize", "/sys/block/zram1/disksize",
    };
    static const char *const stat_paths[] = {
        "/sys/block/zram0/mm_stat", "/sys/block/zram1/mm_stat",
    };
    uint64_t disksize;

    if (!state)
        return;
    state->metrics.zram_available = 0;
    state->metrics.zram_disk_available = 0;
    state->metrics.zram_disksize_bytes = 0;
    state->metrics.zram_orig_data_bytes = 0;
    state->metrics.zram_compr_data_bytes = 0;
    state->metrics.zram_mem_used_bytes = 0;
    for (size_t index = 0; index < sizeof(disk_paths) / sizeof(disk_paths[0]);
         ++index) {
        FILE *file;
        char line[256];

        file = fopen(stat_paths[index], "r");
        if (!file)
            continue;
        if (fgets(line, sizeof(line), file)) {
            uint64_t orig;
            uint64_t compr;
            uint64_t used;

            fclose(file);
            if (dfu_performance_parse_zram_mm_stat(line, &orig, &compr,
                                                   &used)) {
                state->metrics.zram_orig_data_bytes = orig;
                state->metrics.zram_compr_data_bytes = compr;
                state->metrics.zram_mem_used_bytes = used;
                state->metrics.zram_available = 1;
                if (read_first_value(&disk_paths[index], 1, &disksize)) {
                    state->metrics.zram_disksize_bytes = disksize;
                    state->metrics.zram_disk_available = 1;
                }
                return;
            }
        } else {
            fclose(file);
        }
    }
}

static void sample_gpu(dfu_performance_osd *state)
{
    static const char *const load_paths[] = {
        /* ArkOS/RK3326 Mali-G31.  The class path is the live R36S source;
         * retain the canonical device path because both names describe the
         * same devfreq node on this firmware family. */
        DFU_PERFORMANCE_OSD_R36S_GPU_LOAD_PATH,
        "/sys/devices/platform/ff400000.gpu/devfreq/ff400000.gpu/load",
        "/sys/class/devfreq/ff9a0000.gpu/load",
        "/sys/class/devfreq/fde60000.gpu/load",
        "/sys/class/devfreq/mali/load",
    };
    static const char *const frequency_paths[] = {
        DFU_PERFORMANCE_OSD_R36S_GPU_FREQ_PATH,
        "/sys/devices/platform/ff400000.gpu/devfreq/ff400000.gpu/cur_freq",
        "/sys/class/devfreq/ff9a0000.gpu/cur_freq",
        "/sys/class/devfreq/fde60000.gpu/cur_freq",
        "/sys/class/devfreq/mali/cur_freq",
    };
    uint64_t value;

    if (!state)
        return;
    state->metrics.gpu_util_available = 0;
    state->metrics.gpu_frequency_available = 0;
    if (read_first_gpu_load(load_paths,
                            sizeof(load_paths) / sizeof(load_paths[0]),
                            &value)) {
        state->metrics.gpu_util_percent = (double)value;
        state->metrics.gpu_util_available = 1;
    }
    if (read_first_value(frequency_paths,
                         sizeof(frequency_paths) / sizeof(frequency_paths[0]),
                         &value)) {
        state->metrics.gpu_frequency_mhz = (double)value / 1000000.0;
        state->metrics.gpu_frequency_available = 1;
    }
}

static void sample_fast(dfu_performance_osd *state, uint64_t now_ns)
{
    sample_memory(state);
    sample_process_cpu(state, now_ns);
    sample_per_core_cpu(state);
    sample_cpu_frequency(state);
    sample_temperature(state);
    sample_zram(state);
    sample_gpu(state);
}

static void record_system_sample(dfu_performance_osd *state,
                                 uint64_t timestamp_ns)
{
    dfu_performance_osd_system_sample sample;
    size_t slot;

    if (!state)
        return;
    memset(&sample, 0, sizeof(sample));
    sample.timestamp_ns = timestamp_ns;
    if (state->metrics.process_cpu_available) {
        sample.available |= DFU_PERFORMANCE_OSD_SYSTEM_CPU;
        sample.cpu_percent = state->metrics.process_cpu_percent;
    }
    if (state->metrics.gpu_util_available) {
        sample.available |= DFU_PERFORMANCE_OSD_SYSTEM_GPU;
        sample.gpu_percent = state->metrics.gpu_util_percent;
    }
    if (state->metrics.cpu_frequency_available) {
        sample.available |= DFU_PERFORMANCE_OSD_SYSTEM_CPU_FREQ;
        sample.cpu_frequency_mhz = state->metrics.cpu_frequency_mhz;
    }
    if (state->metrics.gpu_frequency_available) {
        sample.available |= DFU_PERFORMANCE_OSD_SYSTEM_GPU_FREQ;
        sample.gpu_frequency_mhz = state->metrics.gpu_frequency_mhz;
    }
    if (state->metrics.temperature_available) {
        sample.available |= DFU_PERFORMANCE_OSD_SYSTEM_TEMP;
        sample.temperature_c = state->metrics.temperature_c;
    }
    if (state->metrics.rss_available) {
        sample.available |= DFU_PERFORMANCE_OSD_SYSTEM_RSS;
        sample.rss_bytes = state->metrics.rss_bytes;
    }
    if (state->metrics.mem_available_available) {
        sample.available |= DFU_PERFORMANCE_OSD_SYSTEM_MEMORY;
        sample.mem_available_bytes = state->metrics.mem_available_bytes;
    }
    slot = state->system_history_next;
    state->system_history[slot] = sample;
    state->system_history_next =
        (slot + 1u) % DFU_PERFORMANCE_OSD_SYSTEM_HISTORY;
    if (state->system_history_count < DFU_PERFORMANCE_OSD_SYSTEM_HISTORY)
        ++state->system_history_count;
}

static size_t frame_histogram_bin(uint64_t frame_ns)
{
    uint64_t bin = frame_ns / DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BIN_NS;

    if (bin >= DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BINS)
        bin = DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BINS - 1u;
    return (size_t)bin;
}

static uint64_t frame_histogram_percentile_ns(
    const dfu_performance_osd *state, unsigned percentile)
{
    uint64_t rank;
    uint64_t cumulative = 0;

    if (!state || state->frame_history_count == 0u)
        return 0;
    if (percentile == 0u)
        percentile = 1u;
    if (percentile > 100u)
        percentile = 100u;
    rank = ((uint64_t)state->frame_history_count * percentile + 99u) / 100u;
    if (rank == 0u)
        rank = 1u;
    for (size_t index = 0; index < DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BINS;
         ++index) {
        cumulative = saturating_add_u64(cumulative,
                                        state->frame_histogram[index]);
        if (cumulative >= rank) {
            uint64_t lower =
                (uint64_t)index * DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BIN_NS;

            /* The last bin includes all long stalls.  Use the exact maximum
             * there so the 1% low remains honest during a severe hitch. */
            if (index == DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BINS - 1u &&
                state->frame_history_max_ns > lower)
                return state->frame_history_max_ns;
            return lower + DFU_PERFORMANCE_OSD_FRAME_HISTOGRAM_BIN_NS / 2u;
        }
    }
    return state->frame_history_max_ns;
}

static void update_frame_metrics(dfu_performance_osd *state)
{
    size_t count;
    size_t recent_count;
    uint64_t recent_sum = 0;
    uint64_t current_ns;
    uint64_t median_ns;
    uint64_t p95_ns;
    uint64_t p99_ns;

    if (!state || state->frame_history_count == 0u)
        return;
    count = state->frame_history_count;
    recent_count = count < 30u ? count : 30u;
    /* The circular buffer is ordered oldest-to-newest only while it has not
     * wrapped.  Walk backwards from the insertion point for the smooth FPS. */
    for (size_t offset = 0; offset < recent_count; ++offset) {
        size_t index = (state->frame_history_next +
                        DFU_PERFORMANCE_OSD_HISTORY - 1u - offset) %
                       DFU_PERFORMANCE_OSD_HISTORY;
        recent_sum = saturating_add_u64(recent_sum, state->frame_history[index]);
    }
    if (state->frame_history_max_dirty) {
        state->frame_history_max_ns = 0;
        for (size_t offset = 0; offset < count; ++offset) {
            size_t index = (state->frame_history_next +
                            DFU_PERFORMANCE_OSD_HISTORY - count + offset) %
                           DFU_PERFORMANCE_OSD_HISTORY;
            if (state->frame_history[index] > state->frame_history_max_ns)
                state->frame_history_max_ns = state->frame_history[index];
        }
        state->frame_history_max_dirty = 0;
    }
    current_ns = state->frame_history[(state->frame_history_next +
                                       DFU_PERFORMANCE_OSD_HISTORY - 1u) %
                                      DFU_PERFORMANCE_OSD_HISTORY];
    median_ns = frame_histogram_percentile_ns(state, 50u);
    p95_ns = frame_histogram_percentile_ns(state, 95u);
    p99_ns = frame_histogram_percentile_ns(state, 99u);
    state->metrics.frame_ms = (double)current_ns / 1000000.0;
    state->metrics.average_frame_ms =
        (double)state->frame_history_sum_ns / (double)count / 1000000.0;
    state->metrics.median_frame_ms = (double)median_ns / 1000000.0;
    state->metrics.p95_frame_ms = (double)p95_ns / 1000000.0;
    state->metrics.worst_frame_ms =
        (double)state->frame_history_max_ns / 1000000.0;
    state->metrics.p99_frame_ms = (double)p99_ns / 1000000.0;
    state->metrics.one_percent_low_fps =
        p99_ns > 0u ? 1000000000.0 / (double)p99_ns : 0.0;
    state->metrics.history_seconds =
        (double)state->frame_history_sum_ns / 1000000000.0;
    state->metrics.fps_smooth = recent_sum > 0u
                                    ? (double)recent_count * 1000000000.0 /
                                          (double)recent_sum
                                    : 0.0;
    state->metrics.fps_rolling = state->frame_history_sum_ns > 0u
                                     ? (double)count * 1000000000.0 /
                                           (double)state->frame_history_sum_ns
                                     : 0.0;
}

static void format_mib(char *destination, size_t capacity, uint64_t bytes)
{
    if (!destination || capacity == 0)
        return;
    (void)snprintf(destination, capacity, "%.0f MiB",
                   (double)bytes / 1048576.0);
}

static void add_line(dfu_performance_osd *state, const char *format, ...)
{
    va_list arguments;

    if (!state || !format || state->line_count >= DFU_PERFORMANCE_OSD_MAX_LINES)
        return;
    va_start(arguments, format);
    (void)vsnprintf(state->lines[state->line_count],
                    sizeof(state->lines[state->line_count]), format, arguments);
    va_end(arguments);
    ++state->line_count;
}

const char *dfu_performance_osd_screen_name(
    dfu_performance_osd_screen screen)
{
    switch (screen) {
    case DFU_PERFORMANCE_OSD_SCREEN_COMPACT:
        return "COMPACT";
    case DFU_PERFORMANCE_OSD_SCREEN_DETAILED:
        return "DETAILED";
    case DFU_PERFORMANCE_OSD_SCREEN_FRAME_TIME:
        return "FRAME TIME";
    case DFU_PERFORMANCE_OSD_SCREEN_CPU_GPU:
        return "CPU / GPU";
    case DFU_PERFORMANCE_OSD_SCREEN_CLOCKS_THERMAL:
        return "CLOCKS / THERMAL";
    case DFU_PERFORMANCE_OSD_SCREEN_MEMORY:
        return "MEMORY";
    case DFU_PERFORMANCE_OSD_SCREEN_RENDER:
        return "RENDER";
    case DFU_PERFORMANCE_OSD_SCREEN_OVERVIEW:
        return "OVERVIEW";
    case DFU_PERFORMANCE_OSD_SCREEN_COUNT:
    default:
        return "COMPACT";
    }
}

static void refresh_text(dfu_performance_osd *state)
{
    char total[24];
    char rss[24];
    char available[24];
    char pss[24];
    char vmswap[24];
    char swap_used[24];
    char swap_total[24];
    char zram_orig[24];
    char zram_compr[24];
    char zram_used[24];

    if (!state || !state->visible)
        return;
    state->line_count = 0;
    format_mib(rss, sizeof(rss), state->metrics.rss_bytes);
    format_mib(total, sizeof(total), state->metrics.mem_total_bytes);
    format_mib(available, sizeof(available), state->metrics.mem_available_bytes);
    format_mib(pss, sizeof(pss), state->metrics.pss_bytes);
    format_mib(vmswap, sizeof(vmswap), state->metrics.vmswap_bytes);
    format_mib(swap_used, sizeof(swap_used), state->metrics.swap_used_bytes);
    format_mib(swap_total, sizeof(swap_total), state->metrics.swap_total_bytes);
    format_mib(zram_orig, sizeof(zram_orig),
               state->metrics.zram_orig_data_bytes);
    format_mib(zram_compr, sizeof(zram_compr),
               state->metrics.zram_compr_data_bytes);
    format_mib(zram_used, sizeof(zram_used), state->metrics.zram_mem_used_bytes);
    if (state->screen == DFU_PERFORMANCE_OSD_SCREEN_COMPACT) {
        add_line(state, "PERF COMPACT");
        add_line(state, "FPS %.1f  %.1f ms", state->metrics.fps_smooth,
                 state->metrics.frame_ms);
        if (state->metrics.process_cpu_available &&
            state->metrics.gpu_util_available)
            add_line(state, "CPU LOAD %.0f%%  GPU LOAD %.0f%%",
                     state->metrics.process_cpu_percent,
                     state->metrics.gpu_util_percent);
        else if (state->metrics.process_cpu_available)
            add_line(state, "CPU LOAD %.0f%%  GPU LOAD N/A",
                     state->metrics.process_cpu_percent);
        else if (state->metrics.gpu_util_available)
            add_line(state, "CPU LOAD N/A  GPU LOAD %.0f%%",
                     state->metrics.gpu_util_percent);
        else
            add_line(state, "CPU LOAD N/A  GPU LOAD N/A");
        if (state->metrics.cpu_frequency_available &&
            state->metrics.gpu_frequency_available)
            add_line(state, "CPU CLK %.0f  GPU CLK %.0f MHz",
                     state->metrics.cpu_frequency_mhz,
                     state->metrics.gpu_frequency_mhz);
        else if (state->metrics.cpu_frequency_available)
            add_line(state, "CPU CLK %.0f MHz  GPU CLK N/A",
                     state->metrics.cpu_frequency_mhz);
        else if (state->metrics.gpu_frequency_available)
            add_line(state, "CPU CLK N/A  GPU CLK %.0f MHz",
                     state->metrics.gpu_frequency_mhz);
        else
            add_line(state, "CPU CLK N/A  GPU CLK N/A");
        if (state->metrics.temperature_available)
            add_line(state, "Temp %.1f C", state->metrics.temperature_c);
        else
            add_line(state, "Temp N/A");
        add_line(state, "RSS %s Avail %s",
                 state->metrics.rss_available ? rss : "N/A",
                 state->metrics.mem_available_available ? available : "N/A");
        add_line(state, "PAGE FN+L1/R1, L2+R-STICK");
        add_line(state, "FREEZE FN+START");
        add_line(state, "CLOSE FN+X, L2+R3");
        return;
    }
    if (state->screen == DFU_PERFORMANCE_OSD_SCREEN_DETAILED) {
        add_line(state, "PERF DETAILED");
        add_line(state, "FPS cur %.1f avg %.1f", state->metrics.fps_smooth,
                 state->metrics.fps_rolling);
        add_line(state, "Frame %.1f ms avg %.1f",
                 state->metrics.frame_ms, state->metrics.average_frame_ms);
        add_line(state, "Median %.1f  P95 %.1f ms",
                 state->metrics.median_frame_ms, state->metrics.p95_frame_ms);
        add_line(state, "P99 %.1f ms  Worst %.1f",
                 state->metrics.p99_frame_ms,
                 state->metrics.worst_frame_ms);
        add_line(state, "1%% low %.1f FPS",
                 state->metrics.one_percent_low_fps);
        if (state->metrics.process_cpu_available)
            add_line(state, "CPU process %.0f%% (1 core=100%%)",
                     state->metrics.process_cpu_percent);
        else
            add_line(state, "CPU process N/A");
        if (state->metrics.gpu_util_available)
            add_line(state, "GPU load %.0f%%", state->metrics.gpu_util_percent);
        else
            add_line(state, "GPU load N/A");
        if (state->metrics.cpu_frequency_available &&
            state->metrics.gpu_frequency_available) {
            add_line(state, "CPU CLK %.0f  GPU CLK %.0f MHz",
                     state->metrics.cpu_frequency_mhz,
                     state->metrics.gpu_frequency_mhz);
        } else if (state->metrics.cpu_frequency_available) {
            add_line(state, "CPU CLK %.0f MHz  GPU CLK N/A",
                     state->metrics.cpu_frequency_mhz);
        } else if (state->metrics.gpu_frequency_available) {
            add_line(state, "CPU CLK N/A  GPU CLK %.0f MHz",
                     state->metrics.gpu_frequency_mhz);
        } else {
            add_line(state, "CPU CLK N/A  GPU CLK N/A");
        }
        if (state->metrics.temperature_available)
            add_line(state, "Temp %.1f C", state->metrics.temperature_c);
        else
            add_line(state, "Temp N/A");
        add_line(state, "RSS %s PSS %s VSwap %s",
                 state->metrics.rss_available ? rss : "N/A",
                 state->metrics.pss_available ? pss : "N/A",
                 state->metrics.vmswap_available ? vmswap : "N/A");
        add_line(state, "Avail %s / RAM %s",
                 state->metrics.mem_available_available ? available : "N/A",
                 state->metrics.mem_total_available ? total : "N/A");
        add_line(state, "Swap %s/%s",
                 state->metrics.swap_available ? swap_used : "N/A",
                 state->metrics.swap_available ? swap_total : "N/A");
        if (state->metrics.zram_available)
            add_line(state, "ZRAM %s/%s/%s", zram_orig, zram_compr, zram_used);
        else
            add_line(state, "ZRAM N/A");
        if (state->metrics.per_core_cpu_available &&
            state->line_count < DFU_PERFORMANCE_OSD_MAX_LINES &&
            dfu_performance_format_core_line(
                state->lines[state->line_count],
                sizeof(state->lines[state->line_count]),
                state->metrics.per_core_percent, state->metrics.core_count))
            ++state->line_count;
        else
            add_line(state, "Cores N/A");
        if (state->metrics.render_available &
            DFU_PERFORMANCE_OSD_RENDER_COUNTERS)
            add_line(state, "DRAW %" PRIu64 "  TRI %" PRIu64,
                     state->metrics.draw_calls, state->metrics.triangles);
        else
            add_line(state, "DRAW N/A  TRI N/A");
        add_line(state, "Window %.1f s  PSS src %s",
                 state->metrics.history_seconds,
                 state->metrics.pss_source == DFU_PERFORMANCE_PSS_SOURCE_ROLLUP
                     ? "rollup"
                     : state->metrics.pss_source == DFU_PERFORMANCE_PSS_SOURCE_SMAPS
                           ? "smaps"
                     : "N/A");
        if (state->metrics.render_available &
            DFU_PERFORMANCE_OSD_RENDER_SWAP) {
            if (state->metrics.render_available &
                DFU_PERFORMANCE_OSD_RENDER_GPU_TIME)
                add_line(state, "SWAP %.2f ms  GPU TIME %.2f ms",
                         (double)state->metrics.swap_ns / 1000000.0,
                         (double)state->metrics.gpu_time_ns / 1000000.0);
            else
                add_line(state, "SWAP %.2f ms  GPU TIME N/A",
                         (double)state->metrics.swap_ns / 1000000.0);
        } else if (state->metrics.render_available &
                   DFU_PERFORMANCE_OSD_RENDER_GPU_TIME) {
            add_line(state, "SWAP N/A  GPU TIME %.2f ms",
                     (double)state->metrics.gpu_time_ns / 1000000.0);
        } else {
            add_line(state, "SWAP N/A  GPU TIME N/A");
        }
        add_line(state, "Cost frame %.2f draw %.2f ms",
                 (double)state->frame_timing_update_cost_ns / 1000000.0,
                 (double)state->draw_cost_ns / 1000000.0);
        add_line(state, "PAGE FN+L1/R1, L2+R-STICK");
        add_line(state, "FREEZE FN+START");
        add_line(state, "CLOSE FN+X, L2+R3");
        return;
    }
    if (state->screen >= DFU_PERFORMANCE_OSD_SCREEN_FRAME_TIME &&
        state->screen < DFU_PERFORMANCE_OSD_SCREEN_COUNT) {
        add_line(state, "PERF %s",
                 dfu_performance_osd_screen_name(state->screen));
        add_line(state, "Window %.1f s  FPS %.1f",
                 state->metrics.history_seconds, state->metrics.fps_smooth);
        add_line(state, "Frame %.1f avg %.1f P95 %.1f ms",
                 state->metrics.frame_ms, state->metrics.average_frame_ms,
                 state->metrics.p95_frame_ms);
        if (state->screen == DFU_PERFORMANCE_OSD_SCREEN_FRAME_TIME) {
            const int have_swap =
                (state->metrics.render_available &
                 DFU_PERFORMANCE_OSD_RENDER_SWAP) != 0;
            const int have_gpu_time =
                (state->metrics.render_available &
                 DFU_PERFORMANCE_OSD_RENDER_GPU_TIME) != 0;

            if (have_swap && have_gpu_time)
                add_line(state, "SWAP %.2f ms  GPU TIME %.2f ms",
                         (double)state->metrics.swap_ns / 1000000.0,
                         (double)state->metrics.gpu_time_ns / 1000000.0);
            else if (have_swap)
                add_line(state, "SWAP %.2f ms  GPU TIME N/A",
                         (double)state->metrics.swap_ns / 1000000.0);
            else if (have_gpu_time)
                add_line(state, "SWAP N/A  GPU TIME %.2f ms",
                         (double)state->metrics.gpu_time_ns / 1000000.0);
            else
                add_line(state, "SWAP N/A  GPU TIME N/A");
        } else if (state->screen == DFU_PERFORMANCE_OSD_SCREEN_CPU_GPU) {
            if (state->metrics.process_cpu_available &&
                state->metrics.gpu_util_available)
                add_line(state, "CPU LOAD %.0f%%  GPU LOAD %.0f%%",
                         state->metrics.process_cpu_percent,
                         state->metrics.gpu_util_percent);
            else if (state->metrics.process_cpu_available)
                add_line(state, "CPU LOAD %.0f%%  GPU LOAD N/A",
                         state->metrics.process_cpu_percent);
            else if (state->metrics.gpu_util_available)
                add_line(state, "CPU LOAD N/A  GPU LOAD %.0f%%",
                         state->metrics.gpu_util_percent);
            else
                add_line(state, "CPU LOAD N/A  GPU LOAD N/A");
        } else if (state->screen ==
                   DFU_PERFORMANCE_OSD_SCREEN_CLOCKS_THERMAL) {
            char cpu_clock[24];
            char gpu_clock[24];
            char temperature[24];

            if (state->metrics.cpu_frequency_available)
                (void)snprintf(cpu_clock, sizeof(cpu_clock), "%.0f MHz",
                               state->metrics.cpu_frequency_mhz);
            else
                (void)snprintf(cpu_clock, sizeof(cpu_clock), "N/A");
            if (state->metrics.gpu_frequency_available)
                (void)snprintf(gpu_clock, sizeof(gpu_clock), "%.0f MHz",
                               state->metrics.gpu_frequency_mhz);
            else
                (void)snprintf(gpu_clock, sizeof(gpu_clock), "N/A");
            if (state->metrics.temperature_available)
                (void)snprintf(temperature, sizeof(temperature), "%.1f C",
                               state->metrics.temperature_c);
            else
                (void)snprintf(temperature, sizeof(temperature), "N/A");
            add_line(state, "CPU CLK %s  GPU CLK %s", cpu_clock, gpu_clock);
            add_line(state, "TEMP %s", temperature);
        }
        else if (state->screen == DFU_PERFORMANCE_OSD_SCREEN_MEMORY)
            add_line(state, "RSS %s Avail %s",
                     state->metrics.rss_available ? rss : "N/A",
                     state->metrics.mem_available_available ? available
                                                             : "N/A");
        else if (state->screen == DFU_PERFORMANCE_OSD_SCREEN_RENDER) {
            char swap[24];
            char gpu_time[24];

            if (state->metrics.render_available &
                DFU_PERFORMANCE_OSD_RENDER_COUNTERS)
                add_line(state, "DRAW %" PRIu64 "  TRI %" PRIu64,
                         state->metrics.draw_calls, state->metrics.triangles);
            else
                add_line(state, "DRAW N/A  TRI N/A");
            if (state->metrics.render_available &
                DFU_PERFORMANCE_OSD_RENDER_SWAP)
                (void)snprintf(swap, sizeof(swap), "%.1f ms",
                               (double)state->metrics.swap_ns / 1000000.0);
            else
                (void)snprintf(swap, sizeof(swap), "N/A");
            if (state->metrics.render_available &
                DFU_PERFORMANCE_OSD_RENDER_GPU_TIME)
                (void)snprintf(gpu_time, sizeof(gpu_time), "%.1f ms",
                               (double)state->metrics.gpu_time_ns / 1000000.0);
            else
                (void)snprintf(gpu_time, sizeof(gpu_time), "N/A");
            add_line(state, "GPU TIME %s  SWAP %s", gpu_time, swap);
        } else if (state->screen == DFU_PERFORMANCE_OSD_SCREEN_OVERVIEW) {
            add_line(state, "Frame %.1f ms", state->metrics.frame_ms);
            if (state->metrics.process_cpu_available &&
                state->metrics.gpu_util_available)
                add_line(state, "CPU LOAD %.0f%%  GPU LOAD %.0f%%",
                         state->metrics.process_cpu_percent,
                         state->metrics.gpu_util_percent);
            else
                add_line(state, "CPU LOAD N/A  GPU LOAD N/A");
            if (state->metrics.render_available &
                DFU_PERFORMANCE_OSD_RENDER_COUNTERS)
                add_line(state, "DRAW %" PRIu64 "  TRI %" PRIu64,
                         state->metrics.draw_calls, state->metrics.triangles);
            else
                add_line(state, "DRAW N/A  TRI N/A");
            {
                char swap[24];
                char gpu_time[24];

                if (state->metrics.render_available &
                    DFU_PERFORMANCE_OSD_RENDER_SWAP)
                    (void)snprintf(
                        swap, sizeof(swap), "%.1f ms",
                        (double)state->metrics.swap_ns / 1000000.0);
                else
                    (void)snprintf(swap, sizeof(swap), "N/A");
                if (state->metrics.render_available &
                    DFU_PERFORMANCE_OSD_RENDER_GPU_TIME)
                    (void)snprintf(
                        gpu_time, sizeof(gpu_time), "%.1f ms",
                        (double)state->metrics.gpu_time_ns / 1000000.0);
                else
                    (void)snprintf(gpu_time, sizeof(gpu_time), "N/A");
                add_line(state, "GPU TIME %s  SWAP %s", gpu_time, swap);
            }
        }
        add_line(state, state->frozen ? "FROZEN  FN+START RESUME"
                                      : "LIVE  FN+START FREEZE");
        add_line(state, "PAGE FN+L1/R1, L2+R-STICK");
        add_line(state, "CLOSE FN+X, L2+R3");
        add_line(state, "N/A MEANS UNAVAILABLE");
        return;
    }
    /* The single screen enum is intentionally exhausted above. */
}

void dfu_performance_osd_init(dfu_performance_osd *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    state->screen = DFU_PERFORMANCE_OSD_SCREEN_COMPACT;
    state->clock_ticks_per_second = sysconf(_SC_CLK_TCK);
}

void dfu_performance_osd_reset(dfu_performance_osd *state)
{
    if (!state)
        return;
    dfu_performance_osd_init(state);
}

int dfu_performance_osd_is_visible(const dfu_performance_osd *state)
{
    return state ? state->visible : 0;
}

dfu_performance_osd_screen dfu_performance_osd_screen_get(
    const dfu_performance_osd *state)
{
    return state ? state->screen : DFU_PERFORMANCE_OSD_SCREEN_COMPACT;
}

unsigned dfu_performance_osd_menu_selection_get(
    const dfu_performance_osd *state)
{
    return state ? (unsigned)state->screen :
                   (unsigned)DFU_PERFORMANCE_OSD_SCREEN_COMPACT;
}

static void set_screen_internal(dfu_performance_osd *state,
                                dfu_performance_osd_screen screen);

void dfu_performance_osd_set_screen(dfu_performance_osd *state,
                                    dfu_performance_osd_screen screen)
{
    set_screen_internal(state, screen);
}

void dfu_performance_osd_next_page(dfu_performance_osd *state)
{
    if (!state || !state->visible)
        return;
    set_screen_internal(
        state, (dfu_performance_osd_screen)
                   (((unsigned)state->screen + 1u) %
                    (unsigned)DFU_PERFORMANCE_OSD_SCREEN_COUNT));
}

void dfu_performance_osd_previous_page(dfu_performance_osd *state)
{
    if (!state || !state->visible)
        return;
    set_screen_internal(
        state, state->screen == DFU_PERFORMANCE_OSD_SCREEN_COMPACT
                   ? (dfu_performance_osd_screen)
                         ((unsigned)DFU_PERFORMANCE_OSD_SCREEN_COUNT - 1u)
                   : (dfu_performance_osd_screen)((unsigned)state->screen - 1u));
}

static int screen_is_graph(dfu_performance_osd_screen screen)
{
    return screen >= DFU_PERFORMANCE_OSD_SCREEN_FRAME_TIME &&
           screen < DFU_PERFORMANCE_OSD_SCREEN_COUNT;
}

static int screen_samples_render(dfu_performance_osd_screen screen)
{
    return screen == DFU_PERFORMANCE_OSD_SCREEN_DETAILED ||
           screen_is_graph(screen);
}

static void reset_sampling_deadlines(dfu_performance_osd *state)
{
    state->next_fast_sample_ns = 0;
    state->next_pss_sample_ns = 0;
    state->next_text_refresh_ns = 0;
}

static void clear_frame_statistics(dfu_performance_osd *state)
{
    if (!state)
        return;
    memset(state->frame_history, 0, sizeof(state->frame_history));
    memset(state->frame_histogram, 0, sizeof(state->frame_histogram));
    state->frame_history_next = 0;
    state->frame_history_count = 0;
    state->frame_history_sum_ns = 0;
    state->frame_history_max_ns = 0;
    state->frame_history_max_dirty = 0;
    state->last_frame_ns = 0;
    state->frame_count = 0;
    state->metrics.frame_count = 0;
    state->current_frame_valid = 0;
    state->metrics.frame_ms = 0.0;
    state->metrics.average_frame_ms = 0.0;
    state->metrics.median_frame_ms = 0.0;
    state->metrics.p95_frame_ms = 0.0;
    state->metrics.worst_frame_ms = 0.0;
    state->metrics.p99_frame_ms = 0.0;
    state->metrics.one_percent_low_fps = 0.0;
    state->metrics.history_seconds = 0.0;
    state->metrics.fps_smooth = 0.0;
    state->metrics.fps_rolling = 0.0;
}

static void set_screen_internal(dfu_performance_osd *state,
                                dfu_performance_osd_screen screen)
{
    if (!state || screen < DFU_PERFORMANCE_OSD_SCREEN_COMPACT ||
        screen >= DFU_PERFORMANCE_OSD_SCREEN_COUNT)
        return;
    state->current_frame_valid = 0;
    state->screen = screen;
    if (!screen_samples_render(screen))
        state->metrics.render_available = 0;
    reset_sampling_deadlines(state);
    if (state->visible)
        refresh_text(state);
}

static void insert_render_frame(dfu_performance_osd *state)
{
    size_t slot;

    if (!state || !state->visible || !screen_samples_render(state->screen) ||
        state->frozen)
        return;
    slot = state->render_history_next;
    memset(&state->render_history[slot], 0,
           sizeof(state->render_history[slot]));
    state->current_frame_slot = slot;
    state->current_frame_valid = 1;
    state->render_history_next =
        (slot + 1u) % DFU_PERFORMANCE_OSD_HISTORY;
    if (state->render_history_count < DFU_PERFORMANCE_OSD_HISTORY)
        ++state->render_history_count;
}

void dfu_performance_osd_toggle(dfu_performance_osd *state)
{
    if (!state)
        return;
    if (!state->visible) {
        state->visible = 1;
        state->frozen = 0;
        dfu_performance_osd_clear_history(state);
        set_screen_internal(state, DFU_PERFORMANCE_OSD_SCREEN_COMPACT);
    } else {
        state->visible = 0;
        state->screen = DFU_PERFORMANCE_OSD_SCREEN_COMPACT;
        state->frozen = 0;
        state->current_frame_valid = 0;
        state->metrics.render_available = 0;
        state->line_count = 0;
        reset_sampling_deadlines(state);
    }
}

void dfu_performance_osd_toggle_freeze(dfu_performance_osd *state)
{
    if (!state || !state->visible)
        return;
    state->frozen = !state->frozen;
    if (!state->frozen) {
        state->last_frame_ns = 0;
        state->current_frame_valid = 0;
    }
    refresh_text(state);
}

int dfu_performance_osd_is_frozen(const dfu_performance_osd *state)
{
    return state ? state->frozen : 0;
}

int dfu_performance_osd_is_modal(const dfu_performance_osd *state)
{
    (void)state;
    return 0;
}

int dfu_performance_osd_handle_button(dfu_performance_osd *state,
                                      int button, int down)
{
    (void)state;
    (void)button;
    (void)down;
    return 0;
}

void dfu_performance_osd_clear_history(dfu_performance_osd *state)
{
    if (!state)
        return;
    clear_frame_statistics(state);
    memset(state->system_history, 0, sizeof(state->system_history));
    memset(state->render_history, 0, sizeof(state->render_history));
    state->system_history_next = 0;
    state->system_history_count = 0;
    state->render_history_next = 0;
    state->render_history_count = 0;
    state->metrics.render_available = 0;
    reset_sampling_deadlines(state);
    if (state->visible)
        refresh_text(state);
}

void dfu_performance_osd_note_frame(dfu_performance_osd *state,
                                    uint64_t monotonic_ns)
{
    uint64_t start_ns;
    uint64_t now_ns;
    uint64_t frame_ns = 0;

    if (!state || !state->visible)
        return;
    if (state->frozen)
        return;
    start_ns = performance_now_ns();
    if (monotonic_ns == 0)
        monotonic_ns = start_ns;
    if (monotonic_ns == 0)
        return;
    ++state->frame_count;
    state->metrics.frame_count = state->frame_count;
    if (state->last_frame_ns != 0 && monotonic_ns > state->last_frame_ns) {
        size_t slot = state->frame_history_next;

        frame_ns = monotonic_ns - state->last_frame_ns;
        if (state->frame_history_count == DFU_PERFORMANCE_OSD_HISTORY) {
            uint64_t old_ns = state->frame_history[slot];
            size_t old_bin = frame_histogram_bin(old_ns);

            state->frame_history_sum_ns =
                state->frame_history_sum_ns >= old_ns
                    ? state->frame_history_sum_ns - old_ns
                    : 0;
            if (state->frame_histogram[old_bin] > 0u)
                --state->frame_histogram[old_bin];
            if (old_ns == state->frame_history_max_ns)
                state->frame_history_max_dirty = 1;
        } else {
            ++state->frame_history_count;
        }
        state->frame_history[slot] = frame_ns;
        state->frame_history_sum_ns =
            saturating_add_u64(state->frame_history_sum_ns, frame_ns);
        ++state->frame_histogram[frame_histogram_bin(frame_ns)];
        if (frame_ns >= state->frame_history_max_ns) {
            state->frame_history_max_ns = frame_ns;
            state->frame_history_max_dirty = 0;
        }
        state->frame_history_next = (state->frame_history_next + 1u) %
                                    DFU_PERFORMANCE_OSD_HISTORY;
    }
    state->last_frame_ns = monotonic_ns;
    insert_render_frame(state);
    update_frame_metrics(state);
    now_ns = performance_now_ns();
    state->frame_timing_update_cost_ns =
        now_ns >= start_ns ? now_ns - start_ns : 0;
    if (state->next_fast_sample_ns == 0 || monotonic_ns >= state->next_fast_sample_ns) {
        uint64_t sample_start = performance_now_ns();

        sample_fast(state, monotonic_ns);
        record_system_sample(state, monotonic_ns);
        now_ns = performance_now_ns();
        state->fast_telemetry_sample_cost_ns =
            now_ns >= sample_start ? now_ns - sample_start : 0;
        state->next_fast_sample_ns =
            saturating_add_u64(monotonic_ns,
                               DFU_PERFORMANCE_OSD_FAST_INTERVAL_NS);
    }
    if (state->next_pss_sample_ns == 0 || monotonic_ns >= state->next_pss_sample_ns) {
        uint64_t sample_start = performance_now_ns();

        sample_pss(state);
        now_ns = performance_now_ns();
        state->pss_sample_cost_ns =
            now_ns >= sample_start ? now_ns - sample_start : 0;
        state->next_pss_sample_ns =
            saturating_add_u64(monotonic_ns,
                               DFU_PERFORMANCE_OSD_PSS_INTERVAL_NS);
    }
    if (state->next_text_refresh_ns == 0 ||
        monotonic_ns >= state->next_text_refresh_ns) {
        uint64_t refresh_start = performance_now_ns();

        refresh_text(state);
        now_ns = performance_now_ns();
        state->text_refresh_cost_ns =
            now_ns >= refresh_start ? now_ns - refresh_start : 0;
        state->next_text_refresh_ns =
            saturating_add_u64(monotonic_ns,
                               DFU_PERFORMANCE_OSD_TEXT_INTERVAL_NS);
    }
}

void dfu_performance_osd_note_draw_cost(dfu_performance_osd *state,
                                        uint64_t cost_ns)
{
    if (state)
        state->draw_cost_ns = cost_ns;
}

void dfu_performance_osd_note_render(
    dfu_performance_osd *state,
    const dfu_performance_osd_render_sample *sample)
{
    dfu_performance_osd_render_sample *destination;

    if (!state || !sample || !state->visible || state->frozen ||
        !state->current_frame_valid || !screen_samples_render(state->screen))
        return;
    destination = &state->render_history[state->current_frame_slot];
    *destination = *sample;
    state->metrics.draw_calls = sample->draw_calls;
    state->metrics.triangles = sample->triangles;
    state->metrics.program_switches = sample->program_switches;
    state->metrics.texture_binds = sample->texture_binds;
    state->metrics.framebuffer_switches = sample->framebuffer_switches;
    state->metrics.state_calls = sample->state_calls;
    state->metrics.redundant_state_calls = sample->redundant_state_calls;
    state->metrics.texture_upload_bytes = sample->texture_upload_bytes;
    state->metrics.buffer_upload_bytes = sample->buffer_upload_bytes;
    state->metrics.blended_draws = sample->blended_draws;
    state->metrics.swap_ns = sample->swap_ns;
    state->metrics.gpu_time_ns = sample->gpu_time_ns;
    state->metrics.render_available = sample->available;
}

void dfu_performance_osd_note_swap_time(dfu_performance_osd *state,
                                        uint64_t swap_ns)
{
    if (!state || !state->visible || state->frozen ||
        !state->current_frame_valid || !screen_samples_render(state->screen))
        return;
    state->render_history[state->current_frame_slot].swap_ns = swap_ns;
    state->render_history[state->current_frame_slot].available |=
        DFU_PERFORMANCE_OSD_RENDER_SWAP;
    state->metrics.swap_ns = swap_ns;
    state->metrics.render_available |= DFU_PERFORMANCE_OSD_RENDER_SWAP;
}

void dfu_performance_osd_get_graph_view(
    const dfu_performance_osd *state, dfu_performance_osd_graph_view *view)
{
    if (!view)
        return;
    memset(view, 0, sizeof(*view));
    if (!state)
        return;
    view->frame_history_ns = state->frame_history;
    view->frame_history_next = state->frame_history_next;
    view->frame_history_count = state->frame_history_count;
    view->system_history = state->system_history;
    view->system_history_next = state->system_history_next;
    view->system_history_count = state->system_history_count;
    view->render_history = state->render_history;
    view->render_history_next = state->render_history_next;
    view->render_history_count = state->render_history_count;
}

void dfu_performance_osd_get_snapshot(
    const dfu_performance_osd *state, dfu_performance_osd_snapshot *snapshot)
{
    if (!snapshot)
        return;
    memset(snapshot, 0, sizeof(*snapshot));
    if (!state)
        return;
    snapshot->visible = state->visible;
    snapshot->screen = state->screen;
    snapshot->frozen = state->frozen;
    snapshot->metrics = state->metrics;
    snapshot->frame_timing_update_cost_ns = state->frame_timing_update_cost_ns;
    snapshot->fast_telemetry_sample_cost_ns = state->fast_telemetry_sample_cost_ns;
    snapshot->pss_sample_cost_ns = state->pss_sample_cost_ns;
    snapshot->text_refresh_cost_ns = state->text_refresh_cost_ns;
    snapshot->draw_cost_ns = state->draw_cost_ns;
    snapshot->line_count = state->line_count;
    if (snapshot->line_count > DFU_PERFORMANCE_OSD_MAX_LINES)
        snapshot->line_count = DFU_PERFORMANCE_OSD_MAX_LINES;
    memcpy(snapshot->lines, state->lines, sizeof(snapshot->lines));
}
