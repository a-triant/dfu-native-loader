/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "dfu_input_observation_probe.h"

#include "dfu_automated_input.h"
#include "dfu_diagnostics.h"
#include "dfu_loader.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#define DFU_INPUT_OBSERVATION_BUILD_ID \
    "cc72326dbdd256d9043b0690a3da85eea77f0cda"
#define DFU_INPUT_OBSERVATION_MAX_RECORDS UINT32_C(1024)
#define DFU_INPUT_OBSERVATION_MAX_STRING UINT32_C(24)

static uint64_t runtime_phase_frame;
static uint64_t runtime_phase_pump;
static char runtime_phase_name[16] = "unset";

extern void dfu_graphics_request_frame_proof(const char *label)
    __attribute__((weak));
extern void dfu_phase26_mapping_note_unity_axis(const char *method,
                                                const char *axis, float value,
                                                uint32_t occurrence,
                                                uint64_t frame, uint64_t pump)
    __attribute__((weak));
extern void dfu_phase26_mapping_note_unity_button(
    const char *query, int keycode, int value, uint32_t occurrence,
    uint64_t frame, uint64_t pump) __attribute__((weak));

#if defined(__aarch64__)
static uint64_t probe_monotonic_nanos(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}
#endif

void dfu_input_observation_probe_set_runtime_phase(uint64_t frame,
                                                    const char *phase,
                                                    uint64_t pump)
{
    runtime_phase_frame = frame;
    runtime_phase_pump = pump;
    (void)snprintf(runtime_phase_name, sizeof(runtime_phase_name), "%s",
                   phase && phase[0] ? phase : "unknown");
}

/* These are the exact field offsets in the pinned arm64 IL2CPP owner build.
 * The surrounding method-entry and branch guards below make this probe fail
 * closed if the offsets or codegen layout no longer belong to this build. */
#define DFU_INPUT_FIELD_CURSOR_VISIBLE ((uintptr_t)0x164u)
#define DFU_INPUT_FIELD_USING_CONTROLLER ((uintptr_t)0x165u)
#define DFU_INPUT_FIELD_CURSOR_X ((uintptr_t)0x168u)
#define DFU_INPUT_FIELD_CURSOR_Y ((uintptr_t)0x16cu)
#define DFU_INPUT_FIELD_CURSOR_RECT_X ((uintptr_t)0x178u)
#define DFU_INPUT_FIELD_CURSOR_RECT_Y ((uintptr_t)0x17cu)
#define DFU_INPUT_FIELD_CURSOR_RECT_W ((uintptr_t)0x180u)
#define DFU_INPUT_FIELD_CURSOR_RECT_H ((uintptr_t)0x184u)
#define DFU_INPUT_FIELD_PAUSE_CONTROLLER ((uintptr_t)0x188u)
#define DFU_INPUT_FIELD_ENABLE_CONTROLLER ((uintptr_t)0x19cu)

enum dfu_input_observation_kind {
    DFU_INPUT_OBSERVATION_UPDATE = 1,
    DFU_INPUT_OBSERVATION_ON_GUI = 2,
    DFU_INPUT_OBSERVATION_BUTTON_DOWN = 3,
    DFU_INPUT_OBSERVATION_KEY_INT = 4,
    DFU_INPUT_OBSERVATION_KEY_UP_INT = 5,
    DFU_INPUT_OBSERVATION_KEY_DOWN_INT = 6,
};

enum {
    DFU_INPUT_OBSERVATION_AXIS_RAW = 0,
    DFU_INPUT_OBSERVATION_AXIS_SMOOTH = 1,
};

#if defined(__aarch64__)

static const unsigned char guard_update_controller_cursor[4] = {
    0xed, 0x33, 0xbb, 0x6d,
};
static const unsigned char guard_on_gui[4] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char guard_axis_raw[4] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char guard_controller_cursor_draw[4] = {
    0xa8, 0x23, 0x01, 0x90,
};
static const unsigned char guard_controller_cursor_draw_call[4] = {
    0x56, 0x09, 0x81, 0x14,
};
static const unsigned char guard_cursor_repaint_event[4] = {
    0x1f, 0x1c, 0x00, 0x71,
};
static const unsigned char guard_cursor_native_draw_entry[4] = {
    0x6c, 0xe9, 0xfe, 0x97,
};
static const unsigned char guard_cursor_wrapper_return[4] = {
    0xc0, 0x03, 0x5f, 0xd6,
};

extern void dfu_input_observation_probe_update(void);
extern void dfu_input_observation_probe_on_gui(void);
extern void dfu_input_observation_probe_axis(void);
extern void dfu_input_observation_probe_axis_raw(void);
extern void dfu_input_observation_probe_button_down(void);
extern void dfu_input_observation_probe_key_int(void);
extern void dfu_input_observation_probe_key_int_public(void);
extern void dfu_input_observation_probe_key_up_int(void);
extern void dfu_input_observation_probe_key_up_int_public(void);
extern void dfu_input_observation_probe_key_down_int(void);
extern void dfu_input_observation_probe_key_down_int_public(void);
extern void dfu_input_observation_probe_controller_cursor_draw(void);
extern void dfu_input_observation_probe_cursor_draw_call(void);
extern void dfu_input_observation_probe_cursor_repaint_event(void);
extern void dfu_input_observation_probe_cursor_native_draw_entry(void);
extern void dfu_input_observation_probe_cursor_wrapper_return(void);

uintptr_t dfu_input_probe_cont_update;
uintptr_t dfu_input_probe_cont_on_gui;
uintptr_t dfu_input_probe_cont_axis;
uintptr_t dfu_input_probe_cont_axis_raw;
uintptr_t dfu_input_probe_cont_button_down;
uintptr_t dfu_input_probe_cont_key_int;
uintptr_t dfu_input_probe_cont_key_int_public;
uintptr_t dfu_input_probe_cont_key_up_int;
uintptr_t dfu_input_probe_cont_key_up_int_public;
uintptr_t dfu_input_probe_cont_key_down_int;
uintptr_t dfu_input_probe_cont_key_down_int_public;
uintptr_t dfu_input_probe_cont_controller_cursor_draw;
/* For the exact callsite hook this slot contains the original B destination,
 * not target+4: the guest instruction has no fall-through path. */
uintptr_t dfu_input_probe_cont_cursor_draw_call;
uintptr_t dfu_input_probe_cont_cursor_repaint_event;
uintptr_t dfu_input_probe_cont_cursor_native_draw_entry;
uintptr_t dfu_input_probe_load_bias;
uintptr_t dfu_input_probe_cursor_native_draw_target;
uintptr_t dfu_input_probe_cursor_native_draw_return;

typedef struct dfu_input_observation_target {
    const char *name;
    uint64_t vma;
    const unsigned char *guard;
    size_t guard_size;
    uintptr_t *continuation;
    void (*entry)(void);
} dfu_input_observation_target;

static dfu_input_observation_target observation_targets[] = {
    {"InputManager.UpdateControllerCursorPosition", UINT64_C(0x1e56c48),
     guard_update_controller_cursor, sizeof(guard_update_controller_cursor),
     &dfu_input_probe_cont_update, dfu_input_observation_probe_update},
    {"InputManager.OnGUI", UINT64_C(0x1e57dd8), guard_on_gui,
     sizeof(guard_on_gui), &dfu_input_probe_cont_on_gui,
     dfu_input_observation_probe_on_gui},
    {"UnityEngine.Input.GetAxis", UINT64_C(0x3eac034), guard_axis_raw,
     sizeof(guard_axis_raw), &dfu_input_probe_cont_axis,
     dfu_input_observation_probe_axis},
    {"UnityEngine.Input.GetAxisRaw", UINT64_C(0x3eac070), guard_axis_raw,
     sizeof(guard_axis_raw), &dfu_input_probe_cont_axis_raw,
     dfu_input_observation_probe_axis_raw},
    /* These lazy icall thunks are selected by their resolved owner string,
     * not by adjacency in the generated method-pointer tables.  In
     * particular, 0x3eac0ac is a second GetAxisRaw thunk, while 0x3eac0e8
     * is the operational GetButtonDown path. */
    {"UnityEngine.Input.GetButtonDown", UINT64_C(0x3eac0e8),
     guard_axis_raw, sizeof(guard_axis_raw), &dfu_input_probe_cont_button_down,
     dfu_input_observation_probe_button_down},
    {"UnityEngine.Input.GetKeyInt", UINT64_C(0x3eac160), guard_axis_raw,
     sizeof(guard_axis_raw), &dfu_input_probe_cont_key_int,
     dfu_input_observation_probe_key_int},
    {"UnityEngine.Input.GetKeyInt.public-callpath", UINT64_C(0x3eac444),
     guard_axis_raw, sizeof(guard_axis_raw),
     &dfu_input_probe_cont_key_int_public,
     dfu_input_observation_probe_key_int_public},
    {"UnityEngine.Input.GetKeyUpInt", UINT64_C(0x3eac19c), guard_axis_raw,
     sizeof(guard_axis_raw), &dfu_input_probe_cont_key_up_int,
     dfu_input_observation_probe_key_up_int},
    {"UnityEngine.Input.GetKeyUpInt.public-callpath", UINT64_C(0x3eac480),
     guard_axis_raw, sizeof(guard_axis_raw),
     &dfu_input_probe_cont_key_up_int_public,
     dfu_input_observation_probe_key_up_int_public},
    {"UnityEngine.Input.GetKeyDownInt", UINT64_C(0x3eac1d8),
     guard_axis_raw, sizeof(guard_axis_raw), &dfu_input_probe_cont_key_down_int,
     dfu_input_observation_probe_key_down_int},
    {"UnityEngine.Input.GetKeyDownInt.public-callpath", UINT64_C(0x3eac4bc),
     guard_axis_raw, sizeof(guard_axis_raw),
     &dfu_input_probe_cont_key_down_int_public,
     dfu_input_observation_probe_key_down_int_public},
    {"InputManager.OnGUI.controller-cursor-draw", UINT64_C(0x1e57e4c),
     guard_controller_cursor_draw, sizeof(guard_controller_cursor_draw),
     &dfu_input_probe_cont_controller_cursor_draw,
     dfu_input_observation_probe_controller_cursor_draw},
    {"InputManager.OnGUI.cursor-draw-call", UINT64_C(0x1e57e90),
     guard_controller_cursor_draw_call,
     sizeof(guard_controller_cursor_draw_call),
     &dfu_input_probe_cont_cursor_draw_call,
     dfu_input_observation_probe_cursor_draw_call},
    {"InputManager.OnGUI.cursor-repaint-event", UINT64_C(0x3e9acbc),
     guard_cursor_repaint_event, sizeof(guard_cursor_repaint_event),
     &dfu_input_probe_cont_cursor_repaint_event,
     dfu_input_observation_probe_cursor_repaint_event},
    {"InputManager.OnGUI.cursor-native-draw-entry", UINT64_C(0x3e9b1f0),
     guard_cursor_native_draw_entry, sizeof(guard_cursor_native_draw_entry),
     &dfu_input_probe_cont_cursor_native_draw_entry,
     dfu_input_observation_probe_cursor_native_draw_entry},
    {"InputManager.OnGUI.cursor-wrapper-return", UINT64_C(0x3e9a670),
     guard_cursor_wrapper_return, sizeof(guard_cursor_wrapper_return), NULL,
     dfu_input_observation_probe_cursor_wrapper_return},
};

static volatile uint32_t observation_record_count;
static volatile uint32_t update_entry_count;
static volatile uint32_t update_return_count;
static volatile uint32_t on_gui_count;
static volatile uint32_t draw_count;
static volatile uint32_t axis_entry_count[2][4];
static volatile uint32_t axis_return_count[2][4];
static volatile uint32_t draw_call_count;
static volatile uint32_t cursor_repaint_event_count;
static volatile uint32_t cursor_native_draw_entry_count;
static volatile uint32_t cursor_wrapper_return_count;
static uint32_t axis_last_bits[2][4];
static unsigned char axis_last_valid[2][4];
static volatile uint32_t legacy_button_return_count[4];
static uintptr_t legacy_button_last_argument[4];
static int legacy_button_last_value[4];
static unsigned char legacy_button_last_valid[4];
static unsigned char cursor_displaced_capture_requested;
static unsigned char cursor_interior_capture_requested;
static _Thread_local uint32_t cursor_call_token;
static _Thread_local unsigned char cursor_call_active;
static _Thread_local unsigned cursor_call_event_type;
static _Thread_local unsigned char cursor_call_event_valid;
static _Thread_local unsigned char cursor_call_native_entry;

#endif /* __aarch64__ */

int dfu_input_observation_probe_requested(void)
{
    const char *value = getenv("DFU_INPUT_OBSERVATION_PROBE");

    return value && strcmp(value, "1") == 0;
}

#if defined(__aarch64__)

static int module_basename_is_libil2cpp(const char *module_path)
{
    const char *basename;

    if (!module_path)
        return 0;
    basename = strrchr(module_path, '/');
    basename = basename ? basename + 1 : module_path;
    return strcmp(basename, "libil2cpp.so") == 0;
}

static int read_guest_bytes(uintptr_t address, void *destination, size_t size)
{
#ifdef SYS_process_vm_readv
    struct iovec local = {
        .iov_base = destination,
        .iov_len = size,
    };
    struct iovec remote = {
        .iov_base = (void *)address,
        .iov_len = size,
    };
    ssize_t result = syscall(SYS_process_vm_readv, getpid(), &local, 1,
                             &remote, 1, 0);

    return result == (ssize_t)size;
#else
    (void)address;
    (void)destination;
    (void)size;
    return 0;
#endif
}

static int read_guest_u8(uintptr_t address, unsigned *value)
{
    unsigned char byte;

    if (!value || !read_guest_bytes(address, &byte, sizeof(byte)))
        return 0;
    *value = byte;
    return 1;
}

static int read_guest_f32(uintptr_t address, float *value)
{
    if (!value || !read_guest_bytes(address, value, sizeof(*value)))
        return 0;
    return 1;
}

static int read_guest_u64(uintptr_t address, uintptr_t *value)
{
    uint64_t raw;

    if (!value || !read_guest_bytes(address, &raw, sizeof(raw)))
        return 0;
    *value = (uintptr_t)raw;
    return 1;
}

static void append_utf16_ascii(char *destination, size_t destination_size,
                               size_t *used, uintptr_t string_object,
                               uint32_t length)
{
    uint32_t bounded = length;

    if (!destination || !used || *used >= destination_size ||
        !string_object)
        return;
    if (bounded > DFU_INPUT_OBSERVATION_MAX_STRING)
        bounded = DFU_INPUT_OBSERVATION_MAX_STRING;
    for (uint32_t index = 0; index < bounded; ++index) {
        uint16_t character;
        char output;

        if (!read_guest_bytes(string_object + 0x14u +
                                  (uintptr_t)index * sizeof(character),
                              &character, sizeof(character)))
            break;
        output = character >= 0x20u && character <= 0x7eu
                     ? (char)character
                     : '?';
        if (*used + 1u >= destination_size)
            break;
        destination[(*used)++] = output;
    }
    if (*used < destination_size)
        destination[*used] = '\0';
}

static int read_guest_string(uintptr_t string_object, char *destination,
                             size_t destination_size)
{
    uint32_t length;

    if (!destination || destination_size == 0 || !string_object ||
        !read_guest_bytes(string_object + 0x10u, &length, sizeof(length)))
        return 0;
    destination[0] = '\0';
    {
        size_t used = 0;
        append_utf16_ascii(destination, destination_size, &used,
                           string_object, length);
        return used > 0;
    }
}

typedef struct dfu_input_observation_state {
    unsigned cursor_visible;
    unsigned using_controller;
    unsigned enable_controller;
    unsigned pause_controller;
    float cursor_x;
    float cursor_y;
    float rect_x;
    float rect_y;
    float rect_w;
    float rect_h;
    int valid;
} dfu_input_observation_state;

static dfu_input_observation_state latest_cursor_state;
static unsigned char latest_cursor_state_valid;
static dfu_input_observation_state instance_entry_last_state;
static unsigned char instance_entry_last_valid;
static dfu_input_observation_state instance_return_last_state;
static unsigned char instance_return_last_valid;

static dfu_input_observation_state read_input_state(uintptr_t instance)
{
    dfu_input_observation_state state;
    int valid = 1;

    memset(&state, 0, sizeof(state));
    if (!instance)
        state.valid = 0;
    if (!read_guest_u8(instance + DFU_INPUT_FIELD_CURSOR_VISIBLE,
                       &state.cursor_visible))
        valid = 0;
    if (!read_guest_u8(instance + DFU_INPUT_FIELD_USING_CONTROLLER,
                       &state.using_controller))
        valid = 0;
    if (!read_guest_u8(instance + DFU_INPUT_FIELD_ENABLE_CONTROLLER,
                       &state.enable_controller))
        valid = 0;
    if (!read_guest_u8(instance + DFU_INPUT_FIELD_PAUSE_CONTROLLER,
                       &state.pause_controller))
        valid = 0;
    if (!read_guest_f32(instance + DFU_INPUT_FIELD_CURSOR_X,
                        &state.cursor_x))
        valid = 0;
    if (!read_guest_f32(instance + DFU_INPUT_FIELD_CURSOR_Y,
                        &state.cursor_y))
        valid = 0;
    if (!read_guest_f32(instance + DFU_INPUT_FIELD_CURSOR_RECT_X,
                        &state.rect_x))
        valid = 0;
    if (!read_guest_f32(instance + DFU_INPUT_FIELD_CURSOR_RECT_Y,
                        &state.rect_y))
        valid = 0;
    if (!read_guest_f32(instance + DFU_INPUT_FIELD_CURSOR_RECT_W,
                        &state.rect_w))
        valid = 0;
    if (!read_guest_f32(instance + DFU_INPUT_FIELD_CURSOR_RECT_H,
                        &state.rect_h))
        valid = 0;
    state.valid = valid;
    return state;
}

static void remember_cursor_state(const dfu_input_observation_state *state)
{
    if (!state || !state->valid)
        return;
    latest_cursor_state = *state;
    latest_cursor_state_valid = 1u;
}

int dfu_input_observation_probe_get_last_cursor(
    float *unity_x, float *unity_y, float *visual_x, float *visual_y,
    int *using_controller, int *draw_branch)
{
    if (!latest_cursor_state_valid || !unity_x || !unity_y || !visual_x ||
        !visual_y || !using_controller || !draw_branch)
        return 0;
    *unity_x = latest_cursor_state.cursor_x;
    *unity_y = latest_cursor_state.cursor_y;
    *visual_x = latest_cursor_state.rect_x;
    *visual_y = latest_cursor_state.rect_y;
    *using_controller = latest_cursor_state.using_controller != 0u;
    *draw_branch = latest_cursor_state.cursor_visible &&
                   latest_cursor_state.using_controller &&
                   latest_cursor_state.enable_controller &&
                   !latest_cursor_state.pause_controller;
    return 1;
}

static uint32_t float_bits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static int state_equal(const dfu_input_observation_state *left,
                       const dfu_input_observation_state *right)
{
    if (!left || !right)
        return 0;
    return left->valid == right->valid &&
           left->cursor_visible == right->cursor_visible &&
           left->using_controller == right->using_controller &&
           left->enable_controller == right->enable_controller &&
           left->pause_controller == right->pause_controller &&
           float_bits(left->cursor_x) == float_bits(right->cursor_x) &&
           float_bits(left->cursor_y) == float_bits(right->cursor_y) &&
           float_bits(left->rect_x) == float_bits(right->rect_x) &&
           float_bits(left->rect_y) == float_bits(right->rect_y) &&
           float_bits(left->rect_w) == float_bits(right->rect_w) &&
           float_bits(left->rect_h) == float_bits(right->rect_h);
}

static const char *kind_name(uintptr_t kind)
{
    switch (kind) {
    case DFU_INPUT_OBSERVATION_UPDATE:
        return "InputManager.UpdateControllerCursorPosition";
    case DFU_INPUT_OBSERVATION_ON_GUI:
        return "InputManager.OnGUI";
    default:
        return "unknown";
    }
}

static int begin_record(char *detail, size_t detail_size, const char *event,
                        uint32_t *sequence)
{
    uint32_t current;
    long tid;

    if (!detail || detail_size == 0 || !event)
        return 0;
    current = __atomic_fetch_add(&observation_record_count, 1u,
                                 __ATOMIC_RELAXED);
    if (current >= DFU_INPUT_OBSERVATION_MAX_RECORDS)
        return 0;
#ifdef SYS_gettid
    tid = syscall(SYS_gettid);
#else
    tid = (long)getpid();
#endif
    if (sequence)
        *sequence = current;
    return snprintf(detail, detail_size,
                    "sequence=%" PRIu32 " tid=%ld event=%s",
                    current, tid, event) > 0;
}

static void emit_state_event(const char *event, uintptr_t instance,
                             uintptr_t result,
                             const dfu_input_observation_state *state,
                             uint32_t occurrence)
{
    char detail[896];
    int written;
    unsigned draw_branch;

    if (!state || !begin_record(detail, sizeof(detail), event, NULL))
        return;
    draw_branch = state->cursor_visible && state->using_controller &&
                  state->enable_controller && !state->pause_controller;
    dfu_automated_input_note_cursor_state_rect(
        state->cursor_x, state->cursor_y, state->rect_y, state->rect_h,
        state->valid, draw_branch);
    if (dfu_graphics_request_frame_proof && state->valid && draw_branch) {
        if (!cursor_displaced_capture_requested && state->cursor_x > 0.5f) {
            dfu_graphics_request_frame_proof("cursor-displaced");
            cursor_displaced_capture_requested = 1;
        }
        if (!cursor_interior_capture_requested && state->cursor_x > 64.0f &&
            state->cursor_x < 1800.0f) {
            dfu_graphics_request_frame_proof("cursor-interior");
            cursor_interior_capture_requested = 1;
        }
    }
    written = snprintf(detail + strlen(detail),
                       sizeof(detail) - strlen(detail),
                       " occurrence=%" PRIu32 " instance=%p result=%p"
                       " valid=%d cursorVisible=%u"
                       " usingControllerCursor=%u EnableController=%u"
                       " pauseController=%u draw_branch=%u"
                       " runtime_frame=%" PRIu64 " runtime_phase=%s"
                       " runtime_pump=%" PRIu64
                       " controllerCursorPosition=%.3f,%.3f"
                       " controllerCursorRect=%.3f,%.3f,%.3f,%.3f",
                       occurrence, (void *)instance, (void *)result,
                       state->valid, state->cursor_visible,
                       state->using_controller, state->enable_controller,
                       state->pause_controller, draw_branch,
                       runtime_phase_frame, runtime_phase_name,
                       runtime_phase_pump,
                       state->cursor_x, state->cursor_y, state->rect_x,
                       state->rect_y, state->rect_w, state->rect_h);
    if (written > 0)
        dfu_diag_emit("input-observation-probe", detail);
}

static void emit_axis_event(const char *event, const char *axis,
                            uintptr_t string_object, uint32_t occurrence,
                            int include_value, float value)
{
    char detail[384];
    int written;

    if (!axis || !begin_record(detail, sizeof(detail), event, NULL))
        return;
    written = snprintf(detail + strlen(detail),
                       sizeof(detail) - strlen(detail),
                       " occurrence=%" PRIu32 " axis=%s string=%p",
                       occurrence, axis, (void *)string_object);
    if (written > 0 && strlen(detail) < sizeof(detail)) {
        (void)snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail),
                       " runtime_frame=%" PRIu64 " runtime_phase=%s"
                       " runtime_pump=%" PRIu64,
                       runtime_phase_frame, runtime_phase_name,
                       runtime_phase_pump);
    }
    if (include_value && written > 0 &&
        strlen(detail) < sizeof(detail)) {
        uint32_t bits = float_bits(value);
        (void)snprintf(detail + strlen(detail),
                       sizeof(detail) - strlen(detail),
                       " value=%.6f bits=0x%08" PRIx32, value, bits);
    }
    dfu_diag_emit("input-observation-probe", detail);
}

static int legacy_button_kind(uintptr_t kind)
{
    return kind >= DFU_INPUT_OBSERVATION_BUTTON_DOWN &&
           kind <= DFU_INPUT_OBSERVATION_KEY_DOWN_INT;
}

static unsigned legacy_button_kind_slot(uintptr_t kind)
{
    return (unsigned)(kind - DFU_INPUT_OBSERVATION_BUTTON_DOWN);
}

static const char *legacy_button_query_name(uintptr_t kind)
{
    switch (kind) {
    case DFU_INPUT_OBSERVATION_BUTTON_DOWN:
        return "GetButtonDown";
    case DFU_INPUT_OBSERVATION_KEY_INT:
        return "GetKeyInt";
    case DFU_INPUT_OBSERVATION_KEY_UP_INT:
        return "GetKeyUpInt";
    case DFU_INPUT_OBSERVATION_KEY_DOWN_INT:
        return "GetKeyDownInt";
    default:
        return "unknown";
    }
}

static void emit_legacy_button_return(uintptr_t argument, uintptr_t result,
                                       uintptr_t kind)
{
    char query[DFU_INPUT_OBSERVATION_MAX_STRING + 1u];
    char detail[512];
    const char *method;
    unsigned slot;
    uint32_t occurrence;
    int keycode = -1;
    int value = result != 0;

    if (!legacy_button_kind(kind))
        return;
    slot = legacy_button_kind_slot(kind);
    occurrence = __atomic_fetch_add(&legacy_button_return_count[slot], 1u,
                                    __ATOMIC_RELAXED);
    method = legacy_button_query_name(kind);
    if (kind == DFU_INPUT_OBSERVATION_BUTTON_DOWN) {
        if (!read_guest_string(argument, query, sizeof(query)))
            (void)snprintf(query, sizeof(query), "unreadable");
    } else {
        keycode = (int)(uint32_t)argument;
        (void)snprintf(query, sizeof(query), "%s", method);
    }
    if (legacy_button_last_valid[slot] &&
        legacy_button_last_argument[slot] == argument &&
        legacy_button_last_value[slot] == value && occurrence >= 4u &&
        occurrence % 60u != 0u)
        return;
    legacy_button_last_valid[slot] = 1u;
    legacy_button_last_argument[slot] = argument;
    legacy_button_last_value[slot] = value;
    /* The stream has its own bounded transition budget. Forward the
     * accepted query before the generic diagnostic receipt can reach its
     * lifetime cap, so later gameplay input remains observable. */
    if (dfu_phase26_mapping_note_unity_button)
        dfu_phase26_mapping_note_unity_button(
            query, keycode, value, occurrence, runtime_phase_frame,
            runtime_phase_pump);
    if (!begin_record(detail, sizeof(detail), "Unity legacy button", NULL))
        return;
    (void)snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail),
                   " query=%s keycode=%d value=%d occurrence=%" PRIu32
                   " runtime_frame=%" PRIu64 " runtime_phase=%s"
                   " runtime_pump=%" PRIu64,
                   query, keycode, value, occurrence, runtime_phase_frame,
                   runtime_phase_name, runtime_phase_pump);
    dfu_diag_emit("input-observation-probe", detail);
}

void dfu_input_observation_probe_record_instance_entry(uintptr_t instance,
                                                        uintptr_t secondary,
                                                        uintptr_t kind)
{
    if (legacy_button_kind(kind)) {
        (void)instance;
        (void)secondary;
        return;
    }
    dfu_input_observation_state state = read_input_state(instance);
    uint32_t occurrence = __atomic_fetch_add(&update_entry_count, 1u,
                                              __ATOMIC_RELAXED);

    (void)secondary;
    remember_cursor_state(&state);
    /* Keep automated correlation state live even when the bounded diagnostic
     * receipt suppresses an unchanged managed state. */
    dfu_automated_input_note_cursor_state_rect(
        state.cursor_x, state.cursor_y, state.rect_y, state.rect_h,
        state.valid,
        state.cursor_visible && state.using_controller &&
            state.enable_controller && !state.pause_controller);
    if (!instance_entry_last_valid ||
        !state_equal(&instance_entry_last_state, &state) || occurrence < 4u ||
        occurrence % 60u == 0u) {
        emit_state_event(kind_name(kind), instance, 0, &state, occurrence);
        instance_entry_last_state = state;
        instance_entry_last_valid = 1;
    }
}

void dfu_input_observation_probe_record_instance_return(uintptr_t instance,
                                                         uintptr_t result,
                                                         uintptr_t kind)
{
    if (legacy_button_kind(kind)) {
        emit_legacy_button_return(instance, result, kind);
        return;
    }
    dfu_input_observation_state state = read_input_state(instance);
    uint32_t occurrence = __atomic_fetch_add(&update_return_count, 1u,
                                              __ATOMIC_RELAXED);

    remember_cursor_state(&state);
    dfu_automated_input_note_cursor_state_rect(
        state.cursor_x, state.cursor_y, state.rect_y, state.rect_h,
        state.valid,
        state.cursor_visible && state.using_controller &&
            state.enable_controller && !state.pause_controller);
    if (!instance_return_last_valid ||
        !state_equal(&instance_return_last_state, &state) || occurrence < 4u ||
        occurrence % 60u == 0u) {
        char event[128];

        (void)snprintf(event, sizeof(event), "%s.return", kind_name(kind));
        emit_state_event(event, instance, result, &state, occurrence);
        instance_return_last_state = state;
        instance_return_last_valid = 1;
    }
}

static int axis_index(const char *axis)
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

static uint32_t axis_receipt_window(int index, int entry)
{
    /* Reserve enough return samples for the known movement window while
     * keeping Axis4/Axis5 secondary and the whole probe bounded. */
    if (index < 2)
        return entry ? 32u : 256u;
    return entry ? 16u : 96u;
}

static void record_axis_entry_method(uintptr_t axis_string,
                                     unsigned method_index,
                                     const char *method_name)
{
    char axis[DFU_INPUT_OBSERVATION_MAX_STRING + 1u];
    char event[96];
    int index;
    uint32_t occurrence;

    if (method_index >= 2u || !method_name)
        return;
    if (!read_guest_string(axis_string, axis, sizeof(axis)))
        return;
    index = axis_index(axis);
    if (index < 0)
        return;
    occurrence = __atomic_fetch_add(&axis_entry_count[method_index][index], 1u,
                                    __ATOMIC_RELAXED);
    if (occurrence < axis_receipt_window(index, 1) ||
        occurrence % 60u == 0u) {
        (void)snprintf(event, sizeof(event), "UnityEngine.Input.%s.entry",
                       method_name);
        emit_axis_event(event, axis, axis_string, occurrence, 0, 0.0f);
    }
}

static void record_axis_return_method(uintptr_t axis_string, float value,
                                      unsigned method_index,
                                      const char *method_name)
{
    char axis[DFU_INPUT_OBSERVATION_MAX_STRING + 1u];
    char event[96];
    int index;
    uint32_t occurrence;
    uint32_t bits;

    if (method_index >= 2u || !method_name)
        return;
    if (!read_guest_string(axis_string, axis, sizeof(axis)))
        return;
    index = axis_index(axis);
    if (index < 0)
        return;
    occurrence = __atomic_fetch_add(&axis_return_count[method_index][index], 1u,
                                    __ATOMIC_RELAXED);
    if (method_index == DFU_INPUT_OBSERVATION_AXIS_RAW)
        dfu_automated_input_note_axis_sample(
            index, value, occurrence, runtime_phase_frame, runtime_phase_pump,
            probe_monotonic_nanos());
    /* Keep the Unity stream independent from the generic observer
     * receipt cap and its per-method receipt window. The mapping module
     * applies its own change/bucket suppression once the barrier is armed. */
    if (dfu_phase26_mapping_note_unity_axis)
        dfu_phase26_mapping_note_unity_axis(
            method_name, axis, value, occurrence, runtime_phase_frame,
            runtime_phase_pump);
    bits = float_bits(value);
    if (!axis_last_valid[method_index][index] ||
        axis_last_bits[method_index][index] != bits ||
        occurrence < axis_receipt_window(index, 0) ||
        occurrence % 60u == 0u) {
        axis_last_bits[method_index][index] = bits;
        axis_last_valid[method_index][index] = 1;
        (void)snprintf(event, sizeof(event), "UnityEngine.Input.%s.return",
                       method_name);
        emit_axis_event(event, axis, axis_string, occurrence, 1, value);
    }
}

void dfu_input_observation_probe_record_axis_entry(uintptr_t axis_string)
{
    record_axis_entry_method(axis_string, DFU_INPUT_OBSERVATION_AXIS_RAW,
                             "GetAxisRaw");
}

void dfu_input_observation_probe_record_axis_return(uintptr_t axis_string,
                                                    float value)
{
    record_axis_return_method(axis_string, value,
                              DFU_INPUT_OBSERVATION_AXIS_RAW, "GetAxisRaw");
}

void dfu_input_observation_probe_record_axis_entry_smooth(
    uintptr_t axis_string)
{
    record_axis_entry_method(axis_string, DFU_INPUT_OBSERVATION_AXIS_SMOOTH,
                             "GetAxis");
}

void dfu_input_observation_probe_record_axis_return_smooth(
    uintptr_t axis_string, float value)
{
    record_axis_return_method(axis_string, value,
                              DFU_INPUT_OBSERVATION_AXIS_SMOOTH, "GetAxis");
}

void dfu_input_observation_probe_record_draw(uintptr_t instance,
                                             uintptr_t secondary,
                                             uintptr_t kind)
{
    dfu_input_observation_state state = read_input_state(instance);
    uint32_t occurrence = __atomic_fetch_add(&draw_count, 1u,
                                              __ATOMIC_RELAXED);
    char event[128];

    (void)secondary;
    remember_cursor_state(&state);
    (void)snprintf(event, sizeof(event), "%s.controller-cursor-draw",
                   kind_name(kind));
    if (occurrence < 8u || occurrence % 60u == 0u)
        emit_state_event(event, instance, 0, &state, occurrence);
}

void dfu_input_observation_probe_record_draw_call(uintptr_t texture,
                                                  float rect_x,
                                                  float rect_y,
                                                  float rect_w,
                                                  float rect_h,
                                                  uintptr_t caller)
{
    uintptr_t texture_field_0x10 = 0;
    uintptr_t texture_field_0x18 = 0;
    int field_0x10_read = 0;
    int field_0x18_read = 0;
    uint32_t occurrence = __atomic_fetch_add(&draw_call_count, 1u,
                                              __ATOMIC_RELAXED);
    char detail[768];

    /* The exact callsite is hot.  Keep the receipt bounded while preserving
     * the initial state and regular samples across the synthetic movement
     * phases. */
    cursor_call_token = occurrence + 1u;
    cursor_call_active = 1u;
    cursor_call_event_type = 0u;
    cursor_call_event_valid = 0u;
    cursor_call_native_entry = 0u;
    if (occurrence >= 12u && occurrence % 30u != 0u)
        return;
    if (texture && texture <= UINTPTR_MAX - (uintptr_t)0x18u) {
        field_0x10_read = read_guest_u64(texture + (uintptr_t)0x10u,
                                         &texture_field_0x10);
        field_0x18_read = read_guest_u64(texture + (uintptr_t)0x18u,
                                         &texture_field_0x18);
    }
    if (!begin_record(detail, sizeof(detail),
                      "InputManager.OnGUI.cursor-draw-call", NULL))
        return;
    (void)snprintf(detail + strlen(detail),
                   sizeof(detail) - strlen(detail),
                   " occurrence=%" PRIu32
                   " callsite=0x1e57e90 wrapper=0x3e9a3e8"
                   " texture=%p texture_field_0x10=%p"
                   " texture_field_0x18=%p"
                   " texture_field_0x10_read=%d texture_field_0x18_read=%d"
                   " rect=%.3f,%.3f,%.3f,%.3f caller=%p"
                   " runtime_frame=%" PRIu64 " runtime_phase=%s"
                   " runtime_pump=%" PRIu64,
                   occurrence, (void *)texture,
                   (void *)texture_field_0x10, (void *)texture_field_0x18,
                   field_0x10_read, field_0x18_read,
                   rect_x, rect_y, rect_w, rect_h, (void *)caller,
                   runtime_phase_frame, runtime_phase_name,
                   runtime_phase_pump);
    dfu_diag_emit("input-observation-probe", detail);
}

void dfu_input_observation_probe_record_cursor_repaint_event(
    unsigned event_type)
{
    char detail[384];
    uint32_t occurrence;

    if (!cursor_call_active)
        return;
    occurrence = __atomic_fetch_add(&cursor_repaint_event_count, 1u,
                                    __ATOMIC_RELAXED);
    cursor_call_event_type = event_type;
    cursor_call_event_valid = 1u;
    if (occurrence >= 32u && occurrence % 32u != 0u)
        return;
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32
                   " event=InputManager.OnGUI.cursor-repaint-event"
                   " call_token=%" PRIu32 " event_type=%u repaint=%d"
                   " runtime_frame=%" PRIu64 " runtime_phase=%s"
                   " runtime_pump=%" PRIu64,
                   occurrence, cursor_call_token, event_type,
                   event_type == 7u, runtime_phase_frame, runtime_phase_name,
                   runtime_phase_pump);
    dfu_diag_emit("input-observation-probe", detail);
}

void dfu_input_observation_probe_record_cursor_native_draw_entry(void)
{
    char detail[384];
    uint32_t occurrence;

    if (!cursor_call_active)
        return;
    occurrence = __atomic_fetch_add(&cursor_native_draw_entry_count, 1u,
                                    __ATOMIC_RELAXED);
    cursor_call_native_entry = 1u;
    if (occurrence >= 32u && occurrence % 32u != 0u)
        return;
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32
                   " event=InputManager.OnGUI.cursor-native-draw-entry"
                   " call_token=%" PRIu32 " event_type=%u repaint=%d"
                   " runtime_frame=%" PRIu64 " runtime_phase=%s"
                   " runtime_pump=%" PRIu64,
                   occurrence, cursor_call_token, cursor_call_event_type,
                   cursor_call_event_valid && cursor_call_event_type == 7u,
                   runtime_phase_frame, runtime_phase_name,
                   runtime_phase_pump);
    dfu_diag_emit("input-observation-probe", detail);
}

void dfu_input_observation_probe_record_cursor_wrapper_return(void)
{
    char detail[448];
    uint32_t occurrence;

    if (!cursor_call_active)
        return;
    occurrence = __atomic_fetch_add(&cursor_wrapper_return_count, 1u,
                                    __ATOMIC_RELAXED);
    if (occurrence < 32u || occurrence % 32u == 0u) {
        (void)snprintf(detail, sizeof(detail),
                       "sequence=%" PRIu32
                       " event=InputManager.OnGUI.cursor-draw-return"
                       " call_token=%" PRIu32 " event_type=%u repaint=%d"
                       " native_entry=%d runtime_frame=%" PRIu64
                       " runtime_phase=%s runtime_pump=%" PRIu64,
                       occurrence, cursor_call_token, cursor_call_event_type,
                       cursor_call_event_valid && cursor_call_event_type == 7u,
                       cursor_call_native_entry, runtime_phase_frame,
                       runtime_phase_name, runtime_phase_pump);
        dfu_diag_emit("input-observation-probe", detail);
    }
    cursor_call_active = 0u;
    cursor_call_event_valid = 0u;
    cursor_call_native_entry = 0u;
}

static int read_guard(unsigned char *target,
                      const unsigned char *guard, size_t guard_size)
{
    return target && guard && memcmp(target, guard, guard_size) == 0;
}

void dfu_input_observation_probe_begin_phase26_window(void)
{
    if (!dfu_input_observation_probe_requested())
        return;
    __atomic_store_n(&observation_record_count, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&update_entry_count, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&update_return_count, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&on_gui_count, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&draw_count, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&draw_call_count, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&cursor_repaint_event_count, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&cursor_native_draw_entry_count, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&cursor_wrapper_return_count, 0u, __ATOMIC_RELAXED);
    for (unsigned method = 0; method < 2u; ++method) {
        for (unsigned index = 0; index < 4u; ++index) {
            __atomic_store_n(&axis_entry_count[method][index], 0u,
                             __ATOMIC_RELAXED);
            __atomic_store_n(&axis_return_count[method][index], 0u,
                             __ATOMIC_RELAXED);
        }
    }
    for (unsigned slot = 0; slot < 4u; ++slot) {
        __atomic_store_n(&legacy_button_return_count[slot], 0u,
                         __ATOMIC_RELAXED);
    }
    memset(axis_last_bits, 0, sizeof(axis_last_bits));
    memset(axis_last_valid, 0, sizeof(axis_last_valid));
    memset(legacy_button_last_argument, 0,
           sizeof(legacy_button_last_argument));
    memset(legacy_button_last_value, 0, sizeof(legacy_button_last_value));
    memset(legacy_button_last_valid, 0, sizeof(legacy_button_last_valid));
    memset(&latest_cursor_state, 0, sizeof(latest_cursor_state));
    latest_cursor_state_valid = 0u;
    memset(&instance_entry_last_state, 0, sizeof(instance_entry_last_state));
    instance_entry_last_valid = 0u;
    memset(&instance_return_last_state, 0, sizeof(instance_return_last_state));
    instance_return_last_valid = 0u;
    cursor_displaced_capture_requested = 0u;
    cursor_interior_capture_requested = 0u;
    cursor_call_token = 0u;
    cursor_call_active = 0u;
    cursor_call_event_type = 0u;
    cursor_call_event_valid = 0u;
    cursor_call_native_entry = 0u;
    dfu_diag_emit("input-observation-probe",
                  "phase26-window=reset max-records=1024 boundary=GAMEPLAY_READY");
}

nxloader_result dfu_input_observation_probe_arm(const char *module_path,
                                                nxloader_module *module)
{
    if (!dfu_input_observation_probe_requested())
        return NXLOADER_OK;
    if (!module_basename_is_libil2cpp(module_path) || !module)
        return NXLOADER_EINVAL;
    if (!dfu_file_build_id_matches(module_path,
                                    DFU_INPUT_OBSERVATION_BUILD_ID)) {
        dfu_diag_emit("input-observation-probe", "build-id-mismatch");
        return NXLOADER_EUNSUPPORTED;
    }

    dfu_input_probe_load_bias =
        (uintptr_t)nxloader_module_vma_to_pointer(module,
                                                  UINT64_C(0x190917c),
                                                  sizeof(uint32_t)) -
        (uintptr_t)UINT64_C(0x190917c);

    for (size_t index = 0;
         index < sizeof(observation_targets) / sizeof(observation_targets[0]);
         ++index) {
        unsigned char *target = nxloader_module_vma_to_pointer(
            module, observation_targets[index].vma,
            observation_targets[index].guard_size);
        nxloader_result result;

        if (!read_guard(target, observation_targets[index].guard,
                        observation_targets[index].guard_size)) {
            char detail[256];

            (void)snprintf(detail, sizeof(detail),
                           "guard-failed event=%s vma=0x%llx",
                           observation_targets[index].name,
                           (unsigned long long)observation_targets[index].vma);
            dfu_diag_emit("input-observation-probe", detail);
            return NXLOADER_EBOUNDS;
        }
        if (observation_targets[index].vma == UINT64_C(0x1e57e90)) {
            /* The original instruction is `b 0x3e9a3e8`, so the exact
             * callsite hook must resume at that branch destination. */
            *observation_targets[index].continuation =
                dfu_input_probe_load_bias + (uintptr_t)0x3e9a3e8u;
        } else if (observation_targets[index].vma ==
                   UINT64_C(0x3e9acbc)) {
            /* Replay the original cmp at the trampoline, then resume at the
             * original conditional branch. */
            *observation_targets[index].continuation =
                dfu_input_probe_load_bias + (uintptr_t)0x3e9acc0u;
        } else if (observation_targets[index].vma ==
                   UINT64_C(0x3e9b1f0)) {
            /* The original BL targets the resolver/native dispatch at
             * +0x3e557a0 and returns to +0x3e9b1f4.  The trampoline emulates
             * that BL with a BR after restoring the original LR. */
            *observation_targets[index].continuation =
                dfu_input_probe_load_bias + (uintptr_t)0x3e9b1f4u;
            dfu_input_probe_cursor_native_draw_target =
                dfu_input_probe_load_bias + (uintptr_t)0x3e557a0u;
            dfu_input_probe_cursor_native_draw_return =
                dfu_input_probe_load_bias + (uintptr_t)0x3e9b1f4u;
        } else {
            if (observation_targets[index].continuation)
                *observation_targets[index].continuation =
                    (uintptr_t)target + sizeof(uint32_t);
        }
        result = nxloader_module_install_hook(
            module, (uintptr_t)target,
            (uintptr_t)observation_targets[index].entry, sizeof(uint32_t));
        if (result != NXLOADER_OK) {
            char detail[256];

            (void)snprintf(detail, sizeof(detail),
                           "hook-failed event=%s vma=0x%llx result=%d",
                           observation_targets[index].name,
                           (unsigned long long)observation_targets[index].vma,
                           result);
            dfu_diag_emit("input-observation-probe", detail);
            return result;
        }
    }
    dfu_diag_emit("input-observation-probe",
                  "armed build-id=cc72326dbdd256d9043b0690a3da85eea77f0cda"
                  " hooks=16 fields=exact owner-build read-only");
    dfu_automated_input_notify_probe_armed();
    return NXLOADER_OK;
}

#else

void dfu_input_observation_probe_begin_phase26_window(void)
{
}

void dfu_input_observation_probe_record_instance_entry(uintptr_t instance,
                                                        uintptr_t secondary,
                                                        uintptr_t kind)
{
    (void)instance;
    (void)secondary;
    (void)kind;
}

void dfu_input_observation_probe_record_instance_return(uintptr_t instance,
                                                         uintptr_t result,
                                                         uintptr_t kind)
{
    (void)instance;
    (void)result;
    (void)kind;
}

void dfu_input_observation_probe_record_axis_entry(uintptr_t axis_string)
{
    (void)axis_string;
}

void dfu_input_observation_probe_record_axis_return(uintptr_t axis_string,
                                                    float value)
{
    (void)axis_string;
    (void)value;
}

void dfu_input_observation_probe_record_axis_entry_smooth(
    uintptr_t axis_string)
{
    (void)axis_string;
}

void dfu_input_observation_probe_record_axis_return_smooth(
    uintptr_t axis_string, float value)
{
    (void)axis_string;
    (void)value;
}

void dfu_input_observation_probe_record_draw(uintptr_t instance,
                                             uintptr_t secondary,
                                             uintptr_t kind)
{
    (void)instance;
    (void)secondary;
    (void)kind;
}

void dfu_input_observation_probe_record_draw_call(uintptr_t texture,
                                                  float rect_x,
                                                  float rect_y,
                                                  float rect_w,
                                                  float rect_h,
                                                  uintptr_t caller)
{
    (void)texture;
    (void)rect_x;
    (void)rect_y;
    (void)rect_w;
    (void)rect_h;
    (void)caller;
}

void dfu_input_observation_probe_record_cursor_repaint_event(
    unsigned event_type)
{
    (void)event_type;
}

void dfu_input_observation_probe_record_cursor_native_draw_entry(void)
{
}

void dfu_input_observation_probe_record_cursor_wrapper_return(void)
{
}

int dfu_input_observation_probe_get_last_cursor(
    float *unity_x, float *unity_y, float *visual_x, float *visual_y,
    int *using_controller, int *draw_branch)
{
    (void)unity_x;
    (void)unity_y;
    (void)visual_x;
    (void)visual_y;
    (void)using_controller;
    (void)draw_branch;
    return 0;
}

nxloader_result dfu_input_observation_probe_arm(const char *module_path,
                                                nxloader_module *module)
{
    (void)module_path;
    (void)module;
    if (dfu_input_observation_probe_requested()) {
        dfu_diag_emit("input-observation-probe",
                      "requested-but-not-aarch64");
        return NXLOADER_EARCH;
    }
    return NXLOADER_OK;
}

#endif
