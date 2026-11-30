/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "dfu_phase26_mapping.h"

#include "dfu_diagnostics.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/input.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* The probe is optional for host-side mapping tests. When the complete loader
 * is linked, this callback starts its bounded receipt at the same
 * GAMEPLAY_READY barrier as the mapping stream. */
extern void dfu_input_observation_probe_begin_phase26_window(void)
    __attribute__((weak));

#define DFU_PHASE26_MAX_RECORDS 2048u
#define DFU_PHASE26_DETAIL_SIZE 1200u
#define DFU_PHASE26_UNITY_BUTTON_SLOTS 24u
#define DFU_PHASE26_UNITY_BUTTON_QUERY_SIZE 32u

static int phase26_armed;
static int phase26_disarmed;
static unsigned phase26_record_count;
static int phase26_evdev_fd = -1;
static char phase26_evdev_path[PATH_MAX];
static struct input_absinfo phase26_abs_info[ABS_MAX + 1];
static unsigned char phase26_abs_info_valid[ABS_MAX + 1];
static signed char phase26_abs_last_bucket[ABS_MAX + 1];
static unsigned char phase26_abs_bucket_valid[ABS_MAX + 1];
static signed char phase26_motion_last_bucket[6];
static unsigned char phase26_motion_bucket_valid[6];
static signed char phase26_unity_last_bucket[4];
static unsigned char phase26_unity_bucket_valid[4];

typedef struct phase26_unity_button_observation {
    char query[DFU_PHASE26_UNITY_BUTTON_QUERY_SIZE];
    int keycode;
    int value;
    unsigned char valid;
} phase26_unity_button_observation;

static phase26_unity_button_observation
    phase26_unity_button_observations[DFU_PHASE26_UNITY_BUTTON_SLOTS];

typedef struct phase26_unity_key_candidate {
    int keycode;
    const char *name;
} phase26_unity_key_candidate;

static const phase26_unity_key_candidate phase26_unity_key_candidates[] = {
    {273, "UpArrow"},
    {274, "DownArrow"},
    {275, "RightArrow"},
    {276, "LeftArrow"},
    {346, "JoystickButton16"},
    {347, "JoystickButton17"},
    {348, "JoystickButton18"},
    {349, "JoystickButton19"},
};

static const char *const phase26_unity_key_queries[] = {
    "GetKeyInt",
    "GetKeyDownInt",
    "GetKeyUpInt",
};

typedef struct phase26_motion_axis {
    const char *logical;
    unsigned ordinal;
    unsigned android_code;
    const char *android_name;
    const char *unity_target;
} phase26_motion_axis;

static const phase26_motion_axis phase26_motion_axes[6] = {
    {"LEFT_X", 0u, 0u, "AXIS_X", "Axis1"},
    {"LEFT_Y", 1u, 1u, "AXIS_Y", "Axis2"},
    {"RIGHT_X", 2u, 14u, "AXIS_RZ", "Axis4"},
    {"RIGHT_Y", 3u, 15u, "AXIS_HAT_X", "Axis5"},
    {"L2", 4u, 17u, "AXIS_LTRIGGER", "Axis7"},
    {"R2", 5u, 18u, "AXIS_RTRIGGER", "Axis8"},
};

typedef struct phase26_button_key {
    const char *logical;
    int ordinal;
    int keycode;
} phase26_button_key;

static const phase26_button_key phase26_button_keys[] = {
    {"A", 0, 96},       {"B", 1, 97},       {"X", 2, 99},
    {"Y", 3, 100},      {"L1", 9, 102},     {"R1", 10, 103},
    {"BACK", 4, 109},   {"START", 6, 108},  {"L3", 7, 106},
    {"R3", 8, 107},     {"UP", 11, 189},    {"DOWN", 12, 190},
    {"LEFT", 13, 191},  {"RIGHT", 14, 192},
};

static int bitmap_has(const unsigned char *bitmap, size_t byte_count,
                      unsigned code)
{
    size_t byte = code / 8u;
    unsigned bit = code % 8u;

    return bitmap && byte < byte_count && (bitmap[byte] & (1u << bit)) != 0;
}

static int phase26_env_is_one(void)
{
    const char *value = getenv("DFU_PHASE26_MAPPING");

    return value && strcmp(value, "1") == 0;
}

/* Mapping captures need direction/transition evidence, not a frame-rate
 * stream of nearly identical analog samples.  Nine buckets preserve center,
 * both cardinal directions, and intermediate movement while bounding the
 * read-only receipt. */
static int phase26_value_bucket(float normalized)
{
    if (normalized <= -0.75f)
        return -4;
    if (normalized <= -0.50f)
        return -3;
    if (normalized <= -0.25f)
        return -2;
    if (normalized < -0.05f)
        return -1;
    if (normalized <= 0.05f)
        return 0;
    if (normalized < 0.25f)
        return 1;
    if (normalized < 0.50f)
        return 2;
    if (normalized < 0.75f)
        return 3;
    return 4;
}

static int phase26_unity_axis_slot(const char *axis)
{
    if (!axis)
        return -1;
    if (strcmp(axis, "Axis1") == 0)
        return 0;
    if (strcmp(axis, "Axis2") == 0)
        return 1;
    if (strcmp(axis, "Axis4") == 0)
        return 2;
    if (strcmp(axis, "Axis5") == 0)
        return 3;
    return -1;
}

int dfu_phase26_mapping_unity_query_is_candidate(const char *query)
{
    if (!query)
        return 0;
    for (size_t index = 0;
         index < sizeof(phase26_unity_key_queries) /
             sizeof(phase26_unity_key_queries[0]);
         ++index) {
        if (strcmp(query, phase26_unity_key_queries[index]) == 0)
            return 1;
    }
    return 0;
}

const char *dfu_phase26_mapping_unity_candidate_name(int keycode)
{
    for (size_t index = 0;
         index < sizeof(phase26_unity_key_candidates) /
             sizeof(phase26_unity_key_candidates[0]);
         ++index) {
        if (phase26_unity_key_candidates[index].keycode == keycode)
            return phase26_unity_key_candidates[index].name;
    }
    return NULL;
}

static int phase26_unity_button_candidate(const char *query, int keycode)
{
    return dfu_phase26_mapping_unity_query_is_candidate(query) &&
           dfu_phase26_mapping_unity_candidate_name(keycode) != NULL;
}

enum phase26_unity_button_observation_kind {
    PHASE26_UNITY_BUTTON_NONE = 0,
    PHASE26_UNITY_BUTTON_FIRST = 1,
    PHASE26_UNITY_BUTTON_TRANSITION = 2,
};

/* Legacy button hooks run from a polling path. Keep the first observation
 * for each exact candidate query/key pair, then retain only value
 * transitions. This prevents idle GetKeyInt polling from consuming the
 * receipt budget before a physical D-pad transition can be recorded.
 * GetButtonDown remains a retained owner hook, but is intentionally outside
 * this candidate-only KeyCode stream. */
static enum phase26_unity_button_observation_kind
phase26_unity_button_transition(const char *query, int keycode, int value)
{
    size_t free_slot = DFU_PHASE26_UNITY_BUTTON_SLOTS;
    int normalized = value != 0;

    if (!phase26_unity_button_candidate(query, keycode))
        return PHASE26_UNITY_BUTTON_NONE;
    for (size_t index = 0; index < DFU_PHASE26_UNITY_BUTTON_SLOTS; ++index) {
        phase26_unity_button_observation *observation =
            &phase26_unity_button_observations[index];

        if (!observation->valid) {
            if (free_slot == DFU_PHASE26_UNITY_BUTTON_SLOTS)
                free_slot = index;
            continue;
        }
        if (observation->keycode == keycode &&
            strcmp(observation->query, query) == 0) {
            if (observation->value == normalized)
                return PHASE26_UNITY_BUTTON_NONE;
            observation->value = normalized;
            return PHASE26_UNITY_BUTTON_TRANSITION;
        }
    }
    /* The supported owner-build query/key combinations fit comfortably in
     * this table.  If an unexpected caller exceeds it, keep the receipt
     * bounded and do not turn the fallback into an every-frame stream. */
    if (free_slot == DFU_PHASE26_UNITY_BUTTON_SLOTS)
        return PHASE26_UNITY_BUTTON_NONE;
    {
        phase26_unity_button_observation *observation =
            &phase26_unity_button_observations[free_slot];

        (void)snprintf(observation->query, sizeof(observation->query), "%s",
                       query);
        observation->keycode = keycode;
        observation->value = normalized;
        observation->valid = 1u;
    }
    return PHASE26_UNITY_BUTTON_FIRST;
}

int dfu_phase26_mapping_requested(void)
{
    return phase26_env_is_one();
}

int dfu_phase26_mapping_armed(void)
{
    return phase26_env_is_one() && phase26_armed;
}

int dfu_phase26_mapping_disarmed(void)
{
    return phase26_env_is_one() && phase26_disarmed;
}

static void phase26_emit_requested(const char *detail)
{
    if (!phase26_env_is_one() || !dfu_diag_is_active() || !detail ||
        phase26_record_count >= DFU_PHASE26_MAX_RECORDS)
        return;
    ++phase26_record_count;
    dfu_diag_emit("phase26-mapping", detail);
}

void dfu_phase26_mapping_emit(const char *detail)
{
    if (!phase26_armed)
        return;
    phase26_emit_requested(detail);
}

static const phase26_button_key *phase26_find_button_key(int keycode)
{
    for (size_t index = 0;
         index < sizeof(phase26_button_keys) / sizeof(phase26_button_keys[0]);
         ++index) {
        if (phase26_button_keys[index].keycode == keycode)
            return &phase26_button_keys[index];
    }
    return NULL;
}

void dfu_phase26_mapping_note_key_event(int keycode, int down,
                                        int native_result,
                                        uint64_t event_sequence)
{
    const phase26_button_key *button;
    char detail[640];

    if (!phase26_armed)
        return;
    button = phase26_find_button_key(keycode);
    if (!button)
        return;
    (void)snprintf(
        detail, sizeof(detail),
        "android-key logical=%s sdl_ordinal=%d android_keycode=%d "
        "action=%s nativeInjectEvent_result=%d event=%" PRIu64
        " unity_legacy_target=KeyCode unity_legacy_value=unobserved",
        button->logical, button->ordinal, keycode, down ? "DOWN" : "UP",
        native_result, event_sequence);
    phase26_emit_requested(detail);
}

void dfu_phase26_mapping_note_motion(const float axes[6], int native_result,
                                     uint64_t sample,
                                     uint64_t event_sequence,
                                     int64_t event_time, int64_t down_time,
                                     uint64_t poll, uint64_t state_sequence)
{
    if (!dfu_phase26_mapping_armed() || !axes)
        return;
    for (size_t index = 0; index < 6u; ++index) {
        const phase26_motion_axis *axis = &phase26_motion_axes[index];
        int bucket = phase26_value_bucket(axes[index]);
        char detail[960];

        if (phase26_motion_bucket_valid[index] &&
            phase26_motion_last_bucket[index] == bucket)
            continue;
        phase26_motion_last_bucket[index] = (signed char)bucket;
        phase26_motion_bucket_valid[index] = 1u;
        (void)snprintf(
            detail, sizeof(detail),
            "motion-axis logical=%s sdl_ordinal=%u sdl_normalized=%.6f "
            "android_axis_name=%s android_axis_code=%u "
            "android_axis_value=%.6f nativeInjectEvent_result=%d "
            "unity_legacy_target=%s unity_legacy_value=unobserved "
            "sample=%" PRIu64 " event=%" PRIu64 " event_time=%" PRId64
            " down_time=%" PRId64 " poll=%" PRIu64
            "state_sequence=%" PRIu64,
            axis->logical, axis->ordinal, (double)axes[index],
            axis->android_name, axis->android_code, (double)axes[index],
            native_result, axis->unity_target, sample, event_sequence,
            event_time, down_time, poll, state_sequence);
        phase26_emit_requested(detail);
    }
}

static void phase26_close_evdev(void)
{
    if (phase26_evdev_fd >= 0)
        (void)close(phase26_evdev_fd);
    phase26_evdev_fd = -1;
    phase26_evdev_path[0] = '\0';
    memset(phase26_abs_info_valid, 0, sizeof(phase26_abs_info_valid));
    memset(phase26_abs_bucket_valid, 0, sizeof(phase26_abs_bucket_valid));
}

static void phase26_append_code(char *output, size_t output_size,
                                size_t *used, unsigned code)
{
    int written;

    if (!output || !used || *used >= output_size)
        return;
    written = snprintf(output + *used, output_size - *used, "%s0x%x",
                       *used ? "," : "", code);
    if (written > 0)
        *used += (size_t)written < output_size - *used
                     ? (size_t)written
                     : output_size - *used;
}

static void phase26_emit_capability_lists(const unsigned char *ev_bits,
                                          size_t ev_bytes,
                                          const unsigned char *key_bits,
                                          size_t key_bytes,
                                          const unsigned char *abs_bits,
                                          size_t abs_bytes)
{
    char event_types[256] = { 0 };
    char key_codes[768] = { 0 };
    char abs_codes[512] = { 0 };
    size_t event_used = 0;
    size_t key_used = 0;
    size_t abs_used = 0;

    for (unsigned code = 0; code <= EV_MAX; ++code) {
        if (bitmap_has(ev_bits, ev_bytes, code))
            phase26_append_code(event_types, sizeof(event_types),
                                &event_used, code);
    }
    for (unsigned code = 0; code <= KEY_MAX; ++code) {
        if (bitmap_has(key_bits, key_bytes, code))
            phase26_append_code(key_codes, sizeof(key_codes), &key_used,
                                code);
    }
    for (unsigned code = 0; code <= ABS_MAX; ++code) {
        if (bitmap_has(abs_bits, abs_bytes, code))
            phase26_append_code(abs_codes, sizeof(abs_codes), &abs_used,
                                code);
    }
    {
        char detail[DFU_PHASE26_DETAIL_SIZE];
        (void)snprintf(detail, sizeof(detail),
                       "evdev-capabilities event_types=%s key_codes=%s "
                       "abs_codes=%s",
                       event_used ? event_types : "none",
                       key_used ? key_codes : "none",
                       abs_used ? abs_codes : "none");
        phase26_emit_requested(detail);
    }
}

static int phase26_center(const struct input_absinfo *info)
{
    int64_t minimum;
    int64_t maximum;

    if (!info)
        return 0;
    minimum = info->minimum;
    maximum = info->maximum;
    return (int)(minimum + (maximum - minimum) / 2);
}

static void phase26_emit_abs_capabilities(const unsigned char *abs_bits,
                                          size_t abs_bytes, int fd)
{
    for (unsigned code = 0; code <= ABS_MAX; ++code) {
        struct input_absinfo info;
        char detail[DFU_PHASE26_DETAIL_SIZE];

        if (!bitmap_has(abs_bits, abs_bytes, code))
            continue;
        memset(&info, 0, sizeof(info));
        if (ioctl(fd, EVIOCGABS(code), &info) < 0) {
            (void)snprintf(detail, sizeof(detail),
                           "evdev-abs code=%u ioctl=failed errno=%d", code,
                           errno);
            phase26_emit_requested(detail);
            continue;
        }
        phase26_abs_info[code] = info;
        phase26_abs_info_valid[code] = 1u;
        (void)snprintf(
            detail, sizeof(detail),
            "evdev-abs code=%u current=%d min=%d center=%d max=%d flat=%d "
            "fuzz=%d resolution=%d",
            code, info.value, info.minimum, phase26_center(&info),
            info.maximum, info.flat, info.fuzz, info.resolution);
        phase26_emit_requested(detail);
    }
}

void dfu_phase26_mapping_note_sdl_identity(
    int index, int instance, const char *name, const char *guid,
    const char *path, unsigned vendor, unsigned product,
    unsigned product_version, int type, int is_game_controller,
    const char *controller_name, const char *mapping)
{
    char detail[DFU_PHASE26_DETAIL_SIZE];

    if (!phase26_env_is_one() || !dfu_diag_is_active())
        return;
    (void)snprintf(
        detail, sizeof(detail),
        "sdl-identity index=%d instance=%d name=%s guid=%s path=%s "
        "vendor=0x%04x product=0x%04x version=0x%04x type=%d "
        "gamecontroller=%d controller_name=%s mapping=%s",
        index, instance, name && *name ? name : "unknown",
        guid && *guid ? guid : "unknown", path && *path ? path : "unknown",
        vendor, product, product_version, type, is_game_controller,
        controller_name && *controller_name ? controller_name : "none",
        mapping && *mapping ? mapping : "none");
    phase26_emit_requested(detail);
}

void dfu_phase26_mapping_open_evdev(const char *path)
{
    unsigned char ev_bits[(EV_MAX + 8) / 8] = { 0 };
    unsigned char key_bits[(KEY_MAX + 8) / 8] = { 0 };
    unsigned char abs_bits[(ABS_MAX + 8) / 8] = { 0 };
    struct input_id id;
    char name[256] = { 0 };
    char detail[DFU_PHASE26_DETAIL_SIZE];
    int fd;

    if (!phase26_env_is_one())
        return;
    phase26_close_evdev();
    if (!path || strncmp(path, "/dev/input/event", 16) != 0) {
        (void)snprintf(detail, sizeof(detail),
                       "evdev-open path=%s result=rejected reason=not-event-node",
                       path && *path ? path : "unknown");
        phase26_emit_requested(detail);
        return;
    }
    fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        (void)snprintf(detail, sizeof(detail),
                       "evdev-open path=%s result=failed errno=%d", path,
                       errno);
        phase26_emit_requested(detail);
        return;
    }
    phase26_evdev_fd = fd;
    (void)snprintf(phase26_evdev_path, sizeof(phase26_evdev_path), "%s",
                   path);
    memset(&id, 0, sizeof(id));
    (void)ioctl(fd, EVIOCGNAME(sizeof(name)), name);
    (void)ioctl(fd, EVIOCGID, &id);
    (void)snprintf(
        detail, sizeof(detail),
        "evdev-identity path=%s name=%s bus=0x%04x vendor=0x%04x "
        "product=0x%04x version=0x%04x read_only=1 EVIOCGRAB=not-requested",
        phase26_evdev_path, name[0] ? name : "unknown", id.bustype,
        id.vendor, id.product, id.version);
    phase26_emit_requested(detail);
    if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) < 0 ||
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0 ||
        ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) < 0) {
        (void)snprintf(detail, sizeof(detail),
                       "evdev-capabilities result=failed errno=%d", errno);
        phase26_emit_requested(detail);
        return;
    }
    phase26_emit_capability_lists(ev_bits, sizeof(ev_bits), key_bits,
                                  sizeof(key_bits), abs_bits,
                                  sizeof(abs_bits));
    phase26_emit_abs_capabilities(abs_bits, sizeof(abs_bits), fd);
}

static float phase26_normalize_abs(const struct input_absinfo *info, int value)
{
    double center;
    double half_range;
    double normalized;

    if (!info || info->maximum <= info->minimum)
        return 0.0f;
    center = (double)phase26_center(info);
    half_range = ((double)info->maximum - (double)info->minimum) / 2.0;
    normalized = ((double)value - center) / half_range;
    if (normalized < -1.0)
        normalized = -1.0;
    if (normalized > 1.0)
        normalized = 1.0;
    return (float)normalized;
}

void dfu_phase26_mapping_drain_evdev(void)
{
    struct input_event events[32];

    if (phase26_evdev_fd < 0)
        return;
    for (;;) {
        ssize_t count = read(phase26_evdev_fd, events, sizeof(events));

        if (count <= 0) {
            if (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                char detail[256];
                (void)snprintf(detail, sizeof(detail),
                               "evdev-read result=failed errno=%d", errno);
                phase26_emit_requested(detail);
            }
            return;
        }
        /* Before the explicit GAMEPLAY_READY barrier this is only a
         * best-effort queue drain.  Do not spend the bounded capture budget on
         * menu/startup events, and never let observation alter input delivery. */
        if (!phase26_armed)
            continue;
        if ((size_t)count % sizeof(struct input_event) != 0u)
            return;
        for (size_t index = 0;
             index < (size_t)count / sizeof(struct input_event); ++index) {
            const struct input_event *event = &events[index];
            char detail[DFU_PHASE26_DETAIL_SIZE];
            const struct input_absinfo *info =
                event->type == EV_ABS && event->code <= ABS_MAX &&
                        phase26_abs_info_valid[event->code]
                    ? &phase26_abs_info[event->code]
                    : NULL;

            if (event->type != EV_KEY && event->type != EV_ABS)
                continue;
            if (info) {
                int bucket = phase26_value_bucket(
                    phase26_normalize_abs(info, event->value));

                if (phase26_abs_bucket_valid[event->code] &&
                    phase26_abs_last_bucket[event->code] == bucket)
                    continue;
                phase26_abs_last_bucket[event->code] = (signed char)bucket;
                phase26_abs_bucket_valid[event->code] = 1u;
            }

            if (info) {
                (void)snprintf(
                    detail, sizeof(detail),
                    "evdev-event type=%u code=%u value=%d sec=%lld usec=%lld "
                    "min=%d center=%d max=%d normalized=%.4f",
                    event->type, event->code, event->value,
                    (long long)event->time.tv_sec,
                    (long long)event->time.tv_usec,
                    info->minimum, phase26_center(info), info->maximum,
                    (double)phase26_normalize_abs(info, event->value));
            } else {
                (void)snprintf(
                    detail, sizeof(detail),
                    "evdev-event type=%u code=%u value=%d sec=%lld usec=%lld",
                    event->type, event->code, event->value,
                    (long long)event->time.tv_sec,
                    (long long)event->time.tv_usec);
            }
            dfu_phase26_mapping_emit(detail);
        }
    }
}

void dfu_phase26_mapping_arm(void)
{
    int observer_window_reset = 0;

    if (!phase26_env_is_one() || phase26_armed)
        return;
    /* Discard startup/re-entry events accumulated before the explicit
     * GAMEPLAY_READY barrier.  The fd is read-only and was never grabbed. */
    if (phase26_evdev_fd >= 0) {
        int was_armed = phase26_armed;
        phase26_armed = 0;
        dfu_phase26_mapping_drain_evdev();
        phase26_armed = was_armed;
    }
    memset(phase26_abs_bucket_valid, 0, sizeof(phase26_abs_bucket_valid));
    memset(phase26_motion_bucket_valid, 0,
           sizeof(phase26_motion_bucket_valid));
    memset(phase26_unity_bucket_valid, 0,
           sizeof(phase26_unity_bucket_valid));
    memset(phase26_unity_button_observations, 0,
           sizeof(phase26_unity_button_observations));
    phase26_disarmed = 0;
    if (dfu_input_observation_probe_begin_phase26_window) {
        dfu_input_observation_probe_begin_phase26_window();
        observer_window_reset = 1;
    }
    phase26_armed = 1;
    {
        char detail[384];
        (void)snprintf(detail, sizeof(detail),
                       "state=armed boundary=GAMEPLAY_READY evdev=%.200s "
                       "capture=lossless-readback synthetic-input=disabled "
                       "observer-window=%s",
                       phase26_evdev_path[0] ? phase26_evdev_path : "unavailable",
                       observer_window_reset ? "reset" : "unavailable");
        phase26_emit_requested(detail);
    }
}

void dfu_phase26_mapping_note_unity_axis(const char *method, const char *axis,
                                          float value, uint32_t occurrence,
                                          uint64_t frame, uint64_t pump)
{
    char detail[384];
    int slot;

    if (!phase26_armed || !method || !axis)
        return;
    slot = phase26_unity_axis_slot(axis);
    if (slot >= 0) {
        int bucket = phase26_value_bucket(value);

        if (phase26_unity_bucket_valid[slot] &&
            phase26_unity_last_bucket[slot] == bucket)
            return;
        phase26_unity_last_bucket[slot] = (signed char)bucket;
        phase26_unity_bucket_valid[slot] = 1u;
    }
    (void)snprintf(detail, sizeof(detail),
                   "unity-axis method=%s target=%s value=%.6f "
                   "occurrence=%" PRIu32 " frame=%" PRIu64 " pump=%" PRIu64,
                   method, axis, (double)value, occurrence, frame, pump);
    phase26_emit_requested(detail);
}

void dfu_phase26_mapping_note_unity_button(const char *query, int keycode,
                                           int value, uint32_t occurrence,
                                           uint64_t frame, uint64_t pump)
{
    char detail[768];
    enum phase26_unity_button_observation_kind observation;
    const char *candidate;

    if (!dfu_phase26_mapping_armed() || !query)
        return;
    candidate = dfu_phase26_mapping_unity_candidate_name(keycode);
    observation = phase26_unity_button_transition(query, keycode, value);
    if (observation == PHASE26_UNITY_BUTTON_NONE || !candidate)
        return;
    (void)snprintf(
        detail, sizeof(detail),
        "unity-button wrapper=UnityEngine.Input.%s query=%s keycode=%d "
        "keycode_int=%d candidate=%s value=%d boolean=%s observation=%s "
        "occurrence=%" PRIu32 " frame=%" PRIu64 " pump=%" PRIu64,
        query, query, keycode, keycode, candidate, value != 0,
        value != 0 ? "true" : "false",
        observation == PHASE26_UNITY_BUTTON_FIRST ? "first" : "transition",
        occurrence, frame, pump);
    phase26_emit_requested(detail);
}

void dfu_phase26_mapping_disarm(void)
{
    if (!phase26_env_is_one() || !phase26_armed)
        return;
    phase26_emit_requested(
        "state=disarmed boundary=INPUT_DONE observer=phase26m-dpad "
        "capture=deferred input=unchanged");
    phase26_close_evdev();
    phase26_armed = 0;
    phase26_disarmed = 1;
}

void dfu_phase26_mapping_reset(void)
{
    phase26_close_evdev();
    phase26_armed = 0;
    phase26_disarmed = 0;
    phase26_record_count = 0;
    memset(phase26_abs_bucket_valid, 0, sizeof(phase26_abs_bucket_valid));
    memset(phase26_motion_bucket_valid, 0,
           sizeof(phase26_motion_bucket_valid));
    memset(phase26_unity_bucket_valid, 0,
           sizeof(phase26_unity_bucket_valid));
    memset(phase26_unity_button_observations, 0,
           sizeof(phase26_unity_button_observations));
}
