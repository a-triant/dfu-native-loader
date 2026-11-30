/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "dfu_automated_input.h"

#include "dfu_phase26_mapping.h"

#include "dfu_diagnostics.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define DFU_AUTOMATED_INPUT_DEVICE_NAME "DFU Phase4C Automated Gamepad"
#define DFU_AUTOMATED_INPUT_BUS BUS_USB
#define DFU_AUTOMATED_INPUT_VENDOR 0x045e
#define DFU_AUTOMATED_INPUT_PRODUCT 0x028e
#define DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS 3u
#define DFU_AUTOMATED_INPUT_READINESS_TIMEOUT_NS UINT64_C(20000000000)
#define DFU_AUTOMATED_INPUT_PHASE_TIMEOUT_NS UINT64_C(5000000000)
#define DFU_AUTOMATED_INPUT_AXIS_ACTIVE_THRESHOLD 0.25f
#define DFU_AUTOMATED_INPUT_AXIS_CENTER_TOLERANCE 0.05f
#define DFU_AUTOMATED_INPUT_MAX_CORRELATIONS 64u
#define DFU_AUTOMATED_INPUT_LEFT_ONLY_PHASE_COUNT 3u
#define DFU_AUTOMATED_INPUT_RIGHT_ONLY_PHASE_COUNT 3u
#define DFU_AUTOMATED_INPUT_RIGHT_VERTICAL_PHASE_COUNT 5u
#define DFU_AUTOMATED_INPUT_CURSOR_CENTER_PHASE_COUNT 7u
#define DFU_AUTOMATED_INPUT_RIGHT_HOLD_PAIRS 36u
#define DFU_AUTOMATED_INPUT_VERTICAL_HOLD_PAIRS 36u
#define DFU_AUTOMATED_INPUT_CURSOR_LOGICAL_WIDTH 1920.0f
#define DFU_AUTOMATED_INPUT_CURSOR_LOGICAL_HEIGHT 1440.0f
#define DFU_AUTOMATED_INPUT_CURSOR_CENTER_TOLERANCE 8.0f
#define DFU_AUTOMATED_INPUT_PHASE5_PLAY_PHASE_COUNT 10u
#define DFU_AUTOMATED_INPUT_PHASE5_BUTTON_HOLD_NS UINT64_C(200000000)
#define DFU_AUTOMATED_INPUT_PHASE5_SMOOTHNESS_HOLD_NS UINT64_C(3000000000)
#define DFU_AUTOMATED_INPUT_PHASE5_TARGET_MIN_X 900.0f
#define DFU_AUTOMATED_INPUT_PHASE5_TARGET_MAX_X 1020.0f
#define DFU_AUTOMATED_INPUT_PHASE5_TARGET_MIN_Y 250.0f
#define DFU_AUTOMATED_INPUT_PHASE5_TARGET_MAX_Y 290.0f
#define DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT 17u
#define DFU_AUTOMATED_INPUT_PHASE12_MANUAL_PHASE_COUNT 15u
#define DFU_AUTOMATED_INPUT_PHASE6_BUTTON_HOLD_NS UINT64_C(200000000)
#define DFU_AUTOMATED_INPUT_PHASE6_SMOOTHNESS_HOLD_NS UINT64_C(3000000000)
#define DFU_AUTOMATED_INPUT_PHASE6_TITLE_GATE_TIMEOUT_NS UINT64_C(20000000000)
#define DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MIN_X 820.0f
#define DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MAX_X 930.0f
#define DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MIN_Y 650.0f
#define DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MAX_Y 710.0f
#define DFU_PHASE25_START_WINDOW_HOLD_NS UINT64_C(10000000000)
#define DFU_PHASE25_TITLE_GATE_TIMEOUT_NS UINT64_C(60000000000)
#define DFU_PHASE25_ROOT_WIDTH 640.0f
#define DFU_PHASE25_ROOT_HEIGHT 480.0f
#define DFU_PHASE25_PANEL_WIDTH 320.0f
#define DFU_PHASE25_PANEL_HEIGHT 200.0f
#define DFU_PHASE25_NEW_GAME_NATIVE_X 72.0f
#define DFU_PHASE25_NEW_GAME_NATIVE_Y 99.0f
#define DFU_PHASE25_NEW_GAME_NATIVE_WIDTH 147.0f
#define DFU_PHASE25_NEW_GAME_NATIVE_HEIGHT 15.0f
#define DFU_PHASE25_NEW_GAME_TARGET_MARGIN_X 40.0f
#define DFU_PHASE25_NEW_GAME_TARGET_MARGIN_Y 5.0f
#define DFU_PHASE22_PLAY_TARGET_MIN_X 300.0f
#define DFU_PHASE22_PLAY_TARGET_MAX_X 340.0f
#define DFU_PHASE22_PLAY_TARGET_MIN_Y 75.0f
#define DFU_PHASE22_PLAY_TARGET_MAX_Y 115.0f
#define DFU_AUTOMATED_INPUT_PHASE7_CHARACTER_PHASE_COUNT 137u
#define DFU_PHASE10_TRACE_RECORD_COUNT 1024u
#define DFU_PHASE10_TRACE_RECORD_SIZE 512u
#define DFU_PHASE10_TRACE_MAX_BYTES \
    (DFU_PHASE10_TRACE_RECORD_COUNT * DFU_PHASE10_TRACE_RECORD_SIZE)
#define DFU_PHASE13_TRACE_MAX_BYTES UINT64_C(65536)
#define DFU_PHASE11_INPUT_RECEIPT_MAX_BYTES 4096u
#define DFU_PHASE12_MILESTONE_MAX_BYTES 16384u
#define DFU_AUTOMATED_INPUT_PHASE7_BUTTON_HOLD_NS UINT64_C(100000000)
#define DFU_AUTOMATED_INPUT_PHASE7_GATE_TIMEOUT_NS UINT64_C(20000000000)
#define DFU_AUTOMATED_INPUT_PHASE7_AXIS_FAR INT16_C(24576)
#define DFU_AUTOMATED_INPUT_PHASE7_AXIS_MID INT16_C(16384)
#define DFU_AUTOMATED_INPUT_PHASE7_AXIS_NEAR INT16_C(8192)
#define DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MIN_X 420.0f
#define DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MAX_X 480.0f
#define DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MIN_Y 300.0f
#define DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MAX_Y 360.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_X 720.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_X 900.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_Y 840.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_Y 1020.0f
#define DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MIN_X 520.0f
#define DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MAX_X 580.0f
#define DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MIN_Y 350.0f
#define DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MAX_Y 410.0f
#define DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MIN_X 300.0f
#define DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MAX_X 360.0f
#define DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MIN_Y 150.0f
#define DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MAX_Y 240.0f
#define DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MIN_X 520.0f
#define DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MAX_X 580.0f
#define DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MIN_Y 380.0f
#define DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MAX_Y 440.0f
#define DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MIN_X 1740.0f
#define DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MAX_X 1820.0f
#define DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MIN_Y 30.0f
#define DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MAX_Y 70.0f
#define DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_X 1640.0f
#define DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_X 1740.0f
#define DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_Y 1050.0f
#define DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_Y 1130.0f
#define DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MIN_X 270.0f
#define DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MAX_X 340.0f
#define DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MIN_Y 110.0f
#define DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MAX_Y 180.0f
#define DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MIN_X 1360.0f
#define DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MAX_X 1450.0f
#define DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MIN_Y 180.0f
#define DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MAX_Y 250.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MIN_X 1360.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MAX_X 1450.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MIN_Y 470.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MAX_Y 540.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MIN_X 1360.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MAX_X 1450.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MIN_Y 760.0f
#define DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MAX_Y 840.0f

enum dfu_automated_input_profile {
    DFU_AUTOMATED_INPUT_PROFILE_FULL = 0,
    DFU_AUTOMATED_INPUT_PROFILE_LEFT_ONLY = 1,
    DFU_AUTOMATED_INPUT_PROFILE_RIGHT_ONLY = 2,
    DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL = 3,
    DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER = 4,
    DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY = 5,
    DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME = 6,
    DFU_AUTOMATED_INPUT_PROFILE_PHASE7_CHARACTER = 7,
    DFU_AUTOMATED_INPUT_PROFILE_PHASE9_MANUAL = 8,
    DFU_AUTOMATED_INPUT_PROFILE_PHASE12_MANUAL = 9,
    DFU_AUTOMATED_INPUT_PROFILE_PHASE25_RACE_HANDOFF = 10,
};

enum dfu_phase7_step_kind {
    DFU_PHASE7_STEP_NAV = 0,
    DFU_PHASE7_STEP_WAIT = 1,
    DFU_PHASE7_STEP_BUTTON = 2,
};

enum dfu_phase7_gate {
    DFU_PHASE7_GATE_NONE = 0,
    DFU_PHASE7_GATE_RACE_SETUP,
    DFU_PHASE7_GATE_RACE_MESSAGE,
    DFU_PHASE7_GATE_GENDER_SETUP,
    DFU_PHASE7_GATE_CHOOSE_CLASS_SETUP,
    DFU_PHASE7_GATE_CLASS_SETUP,
    DFU_PHASE7_GATE_CLASS_MESSAGE,
    DFU_PHASE7_GATE_CHOOSE_BIO_SETUP,
    DFU_PHASE7_GATE_REPUTATION_MESSAGE,
    DFU_PHASE7_GATE_NAME_SETUP,
    DFU_PHASE7_GATE_FACE_SETUP,
    DFU_PHASE7_GATE_STATS_SETUP,
    DFU_PHASE7_GATE_SKILLS_SETUP,
    DFU_PHASE7_GATE_REFLEX_SETUP,
    DFU_PHASE7_GATE_SUMMARY_SETUP,
    DFU_PHASE7_GATE_VIDEO_OR_GAME,
    DFU_PHASE7_GATE_START_NEW_CHARACTER,
};

typedef struct dfu_phase7_step {
    unsigned vector_phase;
    unsigned kind;
    unsigned gate;
    float min_x;
    float max_x;
    float min_y;
    float max_y;
    const char *name;
    const char *reason;
} dfu_phase7_step;

enum {
    DFU_PHASE7_SETUP_RACE = 1u << 0,
    DFU_PHASE7_SETUP_GENDER = 1u << 1,
    DFU_PHASE7_SETUP_CHOOSE_CLASS = 1u << 2,
    DFU_PHASE7_SETUP_CLASS = 1u << 3,
    DFU_PHASE7_SETUP_CHOOSE_BIO = 1u << 4,
    DFU_PHASE7_SETUP_NAME = 1u << 5,
    DFU_PHASE7_SETUP_FACE = 1u << 6,
    DFU_PHASE7_SETUP_STATS = 1u << 7,
    DFU_PHASE7_SETUP_SKILLS = 1u << 8,
    DFU_PHASE7_SETUP_REFLEX = 1u << 9,
    DFU_PHASE7_SETUP_SUMMARY = 1u << 10,
};

/* The graphics proof hook is optional.  Keeping it weak lets the automated
 * input unit tests link without the SDL/EGL graphics object. */
extern void dfu_graphics_request_frame_proof(const char *label)
    __attribute__((weak));

typedef struct dfu_automated_input_phase {
    uint64_t duration_ms;
    const char *name;
    dfu_automated_input_vector vector;
} dfu_automated_input_phase;

static const dfu_automated_input_phase phase_table[
    DFU_AUTOMATED_INPUT_PHASE_COUNT] = {
        { 750, "center-0", { { 0, 0, 0, 0, 0, 0 } } },
        { 1000, "left", { { -24576, 0, 0, 0, 0, 0 } } },
        { 750, "center-1", { { 0, 0, 0, 0, 0, 0 } } },
        { 1000, "right", { { 24576, 0, 0, 0, 0, 0 } } },
        { 750, "center-2", { { 0, 0, 0, 0, 0, 0 } } },
        { 1000, "up", { { 0, -24576, 0, 0, 0, 0 } } },
        { 750, "center-3", { { 0, 0, 0, 0, 0, 0 } } },
        { 1000, "down", { { 0, 24576, 0, 0, 0, 0 } } },
        { 750, "center-4", { { 0, 0, 0, 0, 0, 0 } } },
        { 1000, "up-left", { { -24576, -24576, 0, 0, 0, 0 } } },
        { 1000, "center-final", { { 0, 0, 0, 0, 0, 0 } } },
    };

#define DFU_PHASE7_NAV(v, x0, x1, y0, y1, label) \
    { (v), DFU_PHASE7_STEP_NAV, DFU_PHASE7_GATE_NONE, (x0), (x1), (y0), \
      (y1), (label), "original-cursor" }
#define DFU_PHASE7_WAIT(v, g, label) \
    { (v), DFU_PHASE7_STEP_WAIT, (g), -1.0f, -1.0f, -1.0f, -1.0f, \
      (label), "managed-probe" }
#define DFU_PHASE7_BUTTON(reason) \
    { 10u, DFU_PHASE7_STEP_BUTTON, DFU_PHASE7_GATE_NONE, -1.0f, -1.0f, \
      -1.0f, -1.0f, "A", (reason) }

/* Earlier revisions use the already-qualified title/new-game route. These are
 * the post-wizard phases, beginning at 17, and are intentionally expressed
 * only as original cursor movement, neutral waits, and real A edges. */
static const dfu_phase7_step phase7_steps[] = {
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "race-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "race-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MAX_X, -1.0f,
                   -1.0f, "race-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MAX_Y,
                   "race-target"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_RACE_SETUP, "race-setup"),
    DFU_PHASE7_BUTTON("race-map-click"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_RACE_MESSAGE, "race-message"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "race-confirm-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "race-confirm-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_X, -1.0f,
                   -1.0f, "race-confirm-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_Y,
                   "race-confirm-target"),
    DFU_PHASE7_BUTTON("race-confirm"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_GENDER_SETUP, "gender-setup"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "gender-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "gender-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_X, -1.0f,
                   -1.0f, "gender-male-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_Y,
                   "gender-male-target"),
    DFU_PHASE7_BUTTON("gender-male"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_CHOOSE_CLASS_SETUP,
                    "choose-class-setup"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "class-method-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "class-method-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MAX_X,
                   -1.0f, -1.0f, "class-method-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MAX_Y,
                   "class-method-target"),
    DFU_PHASE7_BUTTON("choose-predefined-class"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_CLASS_SETUP, "class-setup"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "class-list-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "class-list-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MAX_X,
                   -1.0f, -1.0f, "class-list-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MAX_Y,
                   "class-list-target"),
    DFU_PHASE7_BUTTON("class-list-first-click"),
    DFU_PHASE7_BUTTON("class-list-first-double-click"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_CLASS_MESSAGE, "class-message"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "class-confirm-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "class-confirm-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_X, -1.0f,
                   -1.0f, "class-confirm-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_Y,
                   "class-confirm-target"),
    DFU_PHASE7_BUTTON("class-confirm"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_CHOOSE_BIO_SETUP, "choose-bio-setup"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "bio-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "bio-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MAX_X, -1.0f,
                   -1.0f, "bio-generate-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MAX_Y,
                   "bio-generate-target"),
    DFU_PHASE7_BUTTON("generate-biography"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_REPUTATION_MESSAGE,
                    "biography-reputation-message"),
    DFU_PHASE7_BUTTON("close-reputation-message"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_NAME_SETUP, "name-setup"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "name-random-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "name-random-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MAX_X, -1.0f,
                   -1.0f, "name-random-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MAX_Y,
                   "name-random-target"),
    DFU_PHASE7_BUTTON("random-name"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "name-ok-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "name-ok-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_X, -1.0f, -1.0f,
                   "name-ok-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_Y,
                   "name-ok-target"),
    DFU_PHASE7_BUTTON("name-ok"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_FACE_SETUP, "face-setup"),
    DFU_PHASE7_BUTTON("face-ok"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_STATS_SETUP, "bonus-stats-setup"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "stats-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "stats-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MAX_X, -1.0f,
                   -1.0f, "stats-up-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MAX_Y,
                   "stats-up-target"),
    DFU_PHASE7_BUTTON("stats-up-01"),
    DFU_PHASE7_BUTTON("stats-up-02"),
    DFU_PHASE7_BUTTON("stats-up-03"),
    DFU_PHASE7_BUTTON("stats-up-04"),
    DFU_PHASE7_BUTTON("stats-up-05"),
    DFU_PHASE7_BUTTON("stats-up-06"),
    DFU_PHASE7_BUTTON("stats-up-07"),
    DFU_PHASE7_BUTTON("stats-up-08"),
    DFU_PHASE7_BUTTON("stats-up-09"),
    DFU_PHASE7_BUTTON("stats-up-10"),
    DFU_PHASE7_BUTTON("stats-up-11"),
    DFU_PHASE7_BUTTON("stats-up-12"),
    DFU_PHASE7_BUTTON("stats-up-13"),
    DFU_PHASE7_BUTTON("stats-up-14"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "stats-ok-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "stats-ok-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_X, -1.0f, -1.0f,
                   "stats-ok-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_Y,
                   "stats-ok-target"),
    DFU_PHASE7_BUTTON("stats-ok"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_SKILLS_SETUP, "bonus-skills-setup"),
    DFU_PHASE7_NAV(1u, 0.0f, 0.5f, -1.0f, -1.0f, "skills-home-left"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f, 0.0f, 0.5f, "skills-home-down"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MAX_X, -1.0f,
                   -1.0f, "skills-primary-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MAX_Y,
                   "skills-primary-target"),
    DFU_PHASE7_BUTTON("skills-primary-01"),
    DFU_PHASE7_BUTTON("skills-primary-02"),
    DFU_PHASE7_BUTTON("skills-primary-03"),
    DFU_PHASE7_BUTTON("skills-primary-04"),
    DFU_PHASE7_BUTTON("skills-primary-05"),
    DFU_PHASE7_BUTTON("skills-primary-06"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MAX_Y,
                   "skills-major-target"),
    DFU_PHASE7_BUTTON("skills-major-01"),
    DFU_PHASE7_BUTTON("skills-major-02"),
    DFU_PHASE7_BUTTON("skills-major-03"),
    DFU_PHASE7_BUTTON("skills-major-04"),
    DFU_PHASE7_BUTTON("skills-major-05"),
    DFU_PHASE7_BUTTON("skills-major-06"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MAX_Y,
                   "skills-minor-target"),
    DFU_PHASE7_BUTTON("skills-minor-01"),
    DFU_PHASE7_BUTTON("skills-minor-02"),
    DFU_PHASE7_BUTTON("skills-minor-03"),
    DFU_PHASE7_BUTTON("skills-minor-04"),
    DFU_PHASE7_BUTTON("skills-minor-05"),
    DFU_PHASE7_BUTTON("skills-minor-06"),
    DFU_PHASE7_NAV(3u, DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_X,
                   DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_X, -1.0f, -1.0f,
                   "skills-ok-x-target"),
    DFU_PHASE7_NAV(7u, -1.0f, -1.0f,
                   DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_Y,
                   DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_Y,
                   "skills-ok-target"),
    DFU_PHASE7_BUTTON("skills-ok"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_REFLEX_SETUP, "reflex-setup"),
    DFU_PHASE7_BUTTON("reflex-ok"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_SUMMARY_SETUP, "summary-setup"),
    DFU_PHASE7_BUTTON("summary-ok"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_VIDEO_OR_GAME,
                    "summary-video-or-game"),
    DFU_PHASE7_BUTTON("video-01"),
    DFU_PHASE7_BUTTON("video-02"),
    DFU_PHASE7_BUTTON("video-03"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_START_NEW_CHARACTER,
                    "start-new-character"),
    DFU_PHASE7_WAIT(10u, DFU_PHASE7_GATE_START_NEW_CHARACTER,
                    "start-new-character-final"),
};

_Static_assert(sizeof(phase7_steps) / sizeof(phase7_steps[0]) ==
                   DFU_AUTOMATED_INPUT_PHASE7_CHARACTER_PHASE_COUNT - 17u,
               "phase7 step table must cover all post-prefix phases");

#undef DFU_PHASE7_NAV
#undef DFU_PHASE7_WAIT
#undef DFU_PHASE7_BUTTON

static struct {
    int requested;
    int prepared;
    int started;
    int ready;
    int probe_armed;
    int sdl_opened;
    int scripted;
    int complete;
    int manual_handoff_pending;
    int manual_mode_active;
    int fd;
    uint64_t start_ns;
    uint64_t readiness_deadline_ns;
    uint64_t phase_start_ns;
    unsigned last_phase;
    unsigned emitted_phase;
    unsigned active_phase;
    unsigned phase_count;
    enum dfu_automated_input_profile profile;
    unsigned phase_pairs;
    unsigned baseline_pairs;
    uint64_t correlation_count;
    uint64_t axis_key_frame;
    uint64_t axis_key_pump;
    int axis_key_valid;
    int axis1_valid;
    int axis2_valid;
    float axis1;
    float axis2;
    int selected_index;
    int selected_instance;
    char selected_name[96];
    char selected_path[PATH_MAX];
    int sdl_sample_valid;
    uint64_t sdl_sample_ns;
    uint64_t sdl_poll_sequence;
    int sdl_sample_index;
    int sdl_sample_instance;
    int sdl_raw_lx;
    int sdl_raw_ly;
    float sdl_lx;
    float sdl_ly;
    int motion_valid;
    uint64_t motion_ns;
    uint64_t motion_sequence;
    int64_t motion_event_time_ms;
    int64_t motion_down_time_ms;
    int motion_source;
    int motion_device;
    float motion_lx;
    float motion_ly;
    int motion_consumed;
    int cursor_baseline_valid;
    int cursor_right_displaced;
    int cursor_right_interior;
    int cursor_vertical_displaced;
    int cursor_vertical_interior;
    int cursor_last_valid;
    int cursor_center_target_requested;
    int play_b_down_emitted;
    int play_b_up_emitted;
    int play_a_down_emitted;
    int play_a_up_emitted;
    uint64_t play_button_down_ns;
    int phase6_title_setup_entry_seen;
    int phase6_title_setup_seen;
    int phase6_init_game_seen;
    int phase6_splash_factory_return_seen;
    int phase6_splash_dismiss_a_down_emitted;
    int phase6_splash_dismiss_a_up_emitted;
    int phase6_play_a_down_emitted;
    int phase6_play_a_up_emitted;
    int phase6_new_game_a_down_emitted;
    int phase6_new_game_a_up_emitted;
    uint64_t phase6_button_down_ns;
    int phase24_initial_capture_requested;
    int phase24_play_capture_requested;
    int phase24_black_capture_requested;
    int phase24_diagnostic_capture_requested;
    uint64_t phase25_start_window_ns;
    unsigned phase25_manual_capture_sequence;
    int phase25_initial_capture_requested;
    int phase25_play_capture_requested;
    int phase25_black_capture_requested;
    int phase25_diagnostic_capture_requested;
    int phase25_hold_500_capture_requested;
    int phase25_hold_2000_capture_requested;
    int phase25_hold_5000_capture_requested;
    int phase25_hold_10000_capture_requested;
    uint32_t phase7_setup_entry_mask;
    uint32_t phase7_setup_return_mask;
    unsigned phase7_message_box_setup_count;
    unsigned phase7_factory_return_count;
    int phase7_start_new_character_seen;
    int phase7_button_down_emitted;
    int phase7_button_up_emitted;
    int phase7_button_waiting_for_target;
    int phase7_race_navigation_enabled;
    int phase7_fresh_cursor_pending;
    uint64_t phase7_button_down_ns;
    uint64_t cursor_draw_generation;
    uint64_t phase_cursor_generation;
    int active_vector_valid;
    dfu_automated_input_vector active_vector;
    float cursor_baseline_x;
    float cursor_baseline_y;
    float cursor_last_x;
    float cursor_last_y;
    float cursor_vertical_baseline_y;
    char source[16];
    char event_path[PATH_MAX];
} automated_input = {
    .fd = -1,
    .last_phase = UINT_MAX,
    .emitted_phase = UINT_MAX,
    .active_phase = UINT_MAX,
    .selected_index = -1,
    .selected_instance = -1,
};

/* The observation probe is armed before graphics preparation creates the
 * diagnostic uinput device.  Retain that one-way milestone across the
 * prepare boundary rather than losing it due to lifecycle ordering. */
static int automated_probe_arm_latched;
static pthread_mutex_t automated_input_lock = PTHREAD_MUTEX_INITIALIZER;
static char phase10_trace_ring[DFU_PHASE10_TRACE_RECORD_COUNT]
                              [DFU_PHASE10_TRACE_RECORD_SIZE];
static uint64_t phase10_trace_next_sequence;
static unsigned phase10_trace_count;
static int phase10_trace_armed;
static int phase10_trace_fd = -1;
static int phase12_milestone_fd = -1;
static uint64_t phase12_milestone_sequence;
static uint32_t phase12_milestone_mask;
static int phase12_milestone_receipt_emitted;
static uintptr_t phase12_last_gps_result;
static int phase12_last_gps_valid;
static dfu_phase11_input_counters phase11_input_counters;
static int phase11_input_counters_armed;
static int phase11_input_receipt_emitted;
enum {
    DFU_PHASE13_EPISODE_CONTROL = 0,
    DFU_PHASE13_EPISODE_RACE = 1,
};
static int phase13_episode = DFU_PHASE13_EPISODE_CONTROL;

static int automated_phase7_profile_locked(void);
static int phase12_manual_profile_locked(void);
static int phase22_autonomous_mode_locked(void);
static int phase22_diagnostic_gate_ready_locked(void);
static int env_is_one(const char *name);
static void automated_emit(const char *value);
static void automated_request_frame_proof(const char *label);

enum {
    DFU_PHASE12_MILESTONE_WIZARD_ACTIVE = 1u << 0,
    DFU_PHASE12_MILESTONE_RACE_WINDOW_READY = 1u << 1,
    DFU_PHASE12_MILESTONE_RACE_CONFIRMATION = 1u << 2,
    DFU_PHASE12_MILESTONE_CHARACTER_CREATED = 1u << 3,
    DFU_PHASE12_MILESTONE_PLAYER_ASSIGNED = 1u << 4,
    DFU_PHASE12_MILESTONE_ON_START_GAME = 1u << 5,
    DFU_PHASE12_MILESTONE_WORLD_INIT = 1u << 6,
    DFU_PHASE12_MILESTONE_WORLD_LOCATIONS = 1u << 7,
    DFU_PHASE12_MILESTONE_WORLD_READY = 1u << 8,
    DFU_PHASE12_MILESTONE_TERRAIN_VALID = 1u << 9,
    DFU_PHASE12_MILESTONE_GPS_OBSERVED = 1u << 10,
    DFU_PHASE12_MILESTONE_GPS_STABLE = 1u << 11,
};

static int phase10_trace_requested(void)
{
    const char *value = getenv("DFU_PHASE10_TRACE");

    return value && strcmp(value, "1") == 0;
}

static int phase11_input_counters_requested(void)
{
    const char *value = getenv("DFU_PHASE11_INPUT_COUNTERS");

    return value && strcmp(value, "1") == 0;
}

static void phase11_counter_increment_locked(uint32_t *counter)
{
    if (!counter)
        return;
    if (*counter == UINT32_MAX) {
        phase11_input_counters.counter_overflow = 1u;
        return;
    }
    ++*counter;
}

static void phase11_counter_increment_action_locked(uint32_t *down,
                                                    uint32_t *up, int is_down)
{
    phase11_counter_increment_locked(is_down ? down : up);
}

static void phase11_write_receipt_locked(void)
{
    const char *path;
    char receipt[DFU_PHASE11_INPUT_RECEIPT_MAX_BYTES];
    int fd;
    int written;

    if (!phase11_input_counters_armed)
        return;
    path = getenv("DFU_PHASE11_INPUT_RECEIPT");
    if (!path || strncmp(path, "/tmp/dfu-phase11-", 17) != 0 ||
        strchr(path, '\n') || strchr(path, '\r'))
        return;
    written = snprintf(
        receipt, sizeof(receipt),
        "PHASE11_RUNTIME_INPUT_RECEIPT_VERSION=1\n"
        "PHASE11_RUNTIME_INPUT_RECEIPT_STATUS=COMPLETE\n"
        "PHASE11_RUNTIME_INPUT_RECEIPT_SCOPE=race-window\n"
        "PHASE11_RUNTIME_INPUT_RECEIPT_ARMED=1\n"
        "PHASE11_SELECTED_SDL_INSTANCE=%d\n"
        "PHASE11_SDL_GAMECONTROLLER_A_DOWN=%" PRIu32 "\n"
        "PHASE11_SDL_GAMECONTROLLER_A_UP=%" PRIu32 "\n"
        "PHASE11_RAW_LEGACY_ORDINAL1_DOWN=%" PRIu32 "\n"
        "PHASE11_RAW_LEGACY_ORDINAL1_UP=%" PRIu32 "\n"
        "PHASE11_RAW_LEGACY_ORDINAL1_IGNORED_DOWN=%" PRIu32 "\n"
        "PHASE11_RAW_LEGACY_ORDINAL1_IGNORED_UP=%" PRIu32 "\n"
        "PHASE11_LOGICAL_LEGACY_B_DOWN=%" PRIu32 "\n"
        "PHASE11_LOGICAL_LEGACY_B_UP=%" PRIu32 "\n"
        "PHASE11_ANDROID_KEYCODE96_DOWN=%" PRIu32 "\n"
        "PHASE11_ANDROID_KEYCODE96_UP=%" PRIu32 "\n"
        "PHASE11_ANDROID_KEYCODE97_DOWN=%" PRIu32 "\n"
        "PHASE11_ANDROID_KEYCODE97_UP=%" PRIu32 "\n"
        "PHASE11_NATIVEINJECT96_SUCCESS_DOWN=%" PRIu32 "\n"
        "PHASE11_NATIVEINJECT96_SUCCESS_UP=%" PRIu32 "\n"
        "PHASE11_NATIVEINJECT97_SUCCESS_DOWN=%" PRIu32 "\n"
        "PHASE11_NATIVEINJECT97_SUCCESS_UP=%" PRIu32 "\n"
        "PHASE11_INSTANCE_REBINDS=%" PRIu32 "\n"
        "PHASE11_INSTANCE_MISMATCHES=%" PRIu32 "\n"
        "PHASE11_COUNTER_OVERFLOW=%" PRIu32 "\n",
        phase11_input_counters.selected_instance,
        phase11_input_counters.gamecontroller_a_down,
        phase11_input_counters.gamecontroller_a_up,
        phase11_input_counters.raw_legacy_ordinal1_down,
        phase11_input_counters.raw_legacy_ordinal1_up,
        phase11_input_counters.raw_legacy_ordinal1_ignored_down,
        phase11_input_counters.raw_legacy_ordinal1_ignored_up,
        phase11_input_counters.logical_legacy_b_down,
        phase11_input_counters.logical_legacy_b_up,
        phase11_input_counters.android_keycode96_down,
        phase11_input_counters.android_keycode96_up,
        phase11_input_counters.android_keycode97_down,
        phase11_input_counters.android_keycode97_up,
        phase11_input_counters.nativeinject96_success_down,
        phase11_input_counters.nativeinject96_success_up,
        phase11_input_counters.nativeinject97_success_down,
        phase11_input_counters.nativeinject97_success_up,
        phase11_input_counters.instance_rebinds,
        phase11_input_counters.instance_mismatches,
        phase11_input_counters.counter_overflow);
    if (written < 0 || (size_t)written >= sizeof(receipt) ||
        (size_t)written > DFU_PHASE11_INPUT_RECEIPT_MAX_BYTES)
        return;
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0)
        return;
    if (write(fd, receipt, (size_t)written) != (ssize_t)written) {
        (void)close(fd);
        (void)unlink(path);
        return;
    }
    (void)close(fd);
    if (!phase11_input_receipt_emitted) {
        phase11_input_receipt_emitted = 1;
        automated_emit("phase11-receipt=written scalar=1");
    }
}

void dfu_automated_input_phase11_reset(void)
{
    pthread_mutex_lock(&automated_input_lock);
    memset(&phase11_input_counters, 0, sizeof(phase11_input_counters));
    phase11_input_counters.selected_instance = -1;
    phase11_input_counters_armed = phase11_input_counters_requested();
    phase11_input_receipt_emitted = 0;
    pthread_mutex_unlock(&automated_input_lock);
}

void dfu_automated_input_phase11_set_selected_instance(int instance)
{
    pthread_mutex_lock(&automated_input_lock);
    if (phase11_input_counters_armed &&
        phase11_input_counters.selected_instance >= 0 && instance >= 0 &&
        phase11_input_counters.selected_instance != instance)
        phase11_counter_increment_locked(&phase11_input_counters.instance_rebinds);
    if (phase11_input_counters_armed)
        phase11_input_counters.selected_instance = instance;
    if (phase11_input_counters_armed)
        phase11_write_receipt_locked();
    pthread_mutex_unlock(&automated_input_lock);
}

void dfu_automated_input_phase11_note_gamecontroller_button(
    int ordinal, int instance, int down)
{
    pthread_mutex_lock(&automated_input_lock);
    if (phase11_input_counters_armed && ordinal == 0) {
        phase11_counter_increment_action_locked(
            &phase11_input_counters.gamecontroller_a_down,
            &phase11_input_counters.gamecontroller_a_up, down != 0);
        if (phase11_input_counters.selected_instance >= 0 &&
            phase11_input_counters.selected_instance != instance)
            phase11_counter_increment_locked(
                &phase11_input_counters.instance_mismatches);
        phase11_write_receipt_locked();
    }
    pthread_mutex_unlock(&automated_input_lock);
}

void dfu_automated_input_phase11_note_raw_button(
    int ordinal, int instance, int down, int ignored, int translated)
{
    pthread_mutex_lock(&automated_input_lock);
    if (phase11_input_counters_armed && ordinal == 1) {
        phase11_counter_increment_action_locked(
            &phase11_input_counters.raw_legacy_ordinal1_down,
            &phase11_input_counters.raw_legacy_ordinal1_up, down != 0);
        if (phase11_input_counters.selected_instance >= 0 &&
            phase11_input_counters.selected_instance != instance)
            phase11_counter_increment_locked(
                &phase11_input_counters.instance_mismatches);
        phase11_counter_increment_action_locked(
            ignored ? &phase11_input_counters.raw_legacy_ordinal1_ignored_down
                    : NULL,
            ignored ? &phase11_input_counters.raw_legacy_ordinal1_ignored_up
                    : NULL,
            down != 0);
        phase11_counter_increment_action_locked(
            translated ? &phase11_input_counters.logical_legacy_b_down : NULL,
            translated ? &phase11_input_counters.logical_legacy_b_up : NULL,
            down != 0);
        if (ignored && translated)
            phase11_input_counters.counter_overflow = 1u;
        phase11_write_receipt_locked();
    }
    pthread_mutex_unlock(&automated_input_lock);
}

void dfu_automated_input_phase11_note_android_key(int keycode, int down,
                                                  int native_result)
{
    pthread_mutex_lock(&automated_input_lock);
    if (phase11_input_counters_armed && keycode == 96) {
        phase11_counter_increment_action_locked(
            &phase11_input_counters.android_keycode96_down,
            &phase11_input_counters.android_keycode96_up, down != 0);
        if (native_result != 0)
            phase11_counter_increment_action_locked(
                &phase11_input_counters.nativeinject96_success_down,
                &phase11_input_counters.nativeinject96_success_up,
                down != 0);
    } else if (phase11_input_counters_armed && keycode == 97) {
        phase11_counter_increment_action_locked(
            &phase11_input_counters.android_keycode97_down,
            &phase11_input_counters.android_keycode97_up, down != 0);
        if (native_result != 0)
            phase11_counter_increment_action_locked(
                &phase11_input_counters.nativeinject97_success_down,
                &phase11_input_counters.nativeinject97_success_up,
                down != 0);
    }
    if (phase11_input_counters_armed && (keycode == 96 || keycode == 97))
        phase11_write_receipt_locked();
    pthread_mutex_unlock(&automated_input_lock);
}

int dfu_automated_input_phase11_raw_button_is_duplicate(
    int controller_open, int controller_instance, int event_instance,
    int mapped_button)
{
    return controller_open && controller_instance >= 0 && mapped_button >= 0 &&
           controller_instance == event_instance;
}

int dfu_automated_input_phase11_snapshot(dfu_phase11_input_counters *out)
{
    if (!out)
        return -1;
    pthread_mutex_lock(&automated_input_lock);
    if (!phase11_input_counters_armed) {
        pthread_mutex_unlock(&automated_input_lock);
        return -1;
    }
    *out = phase11_input_counters;
    pthread_mutex_unlock(&automated_input_lock);
    return 0;
}

static int phase12_receipt_path_valid(const char *path)
{
    return path && strncmp(path, "/tmp/", 5) == 0 && strlen(path) < PATH_MAX &&
           !strchr(path, '\n') && !strchr(path, '\r');
}

static int phase12_trace_requested(void)
{
    const char *value = getenv("DFU_PHASE12_TRACE");

    return value && strcmp(value, "1") == 0;
}

static int phase13_trace_requested(void)
{
    const char *value = getenv("DFU_PHASE13_TRACE");

    return value && strcmp(value, "1") == 0;
}

static const char *phase13_episode_name_locked(void)
{
    return phase13_episode == DFU_PHASE13_EPISODE_RACE ? "RACE" : "CONTROL";
}

static int phase13_trace_enabled_locked(void)
{
    const char *host_test = getenv("DFU_PHASE13_HOST_TEST");

    if (!phase13_trace_requested() || !automated_input.requested)
        return 0;
    if ((phase12_manual_profile_locked() ||
         automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE25_RACE_HANDOFF) &&
        (automated_input.manual_handoff_pending ||
         automated_input.manual_mode_active))
        return 1;
    return host_test && strcmp(host_test, "1") == 0 &&
           getenv("DFU_AUTOMATED_INPUT_TEST") &&
           strcmp(getenv("DFU_AUTOMATED_INPUT_TEST"), "1") == 0;
}

static int phase13_owner_name_allowed(const char *fields)
{
    static const char *const names[] = {
        "StartNewGameWizard.StartNewGame",
        "StartNewGameWizard.SummaryWindow_OnClose",
        "CreateCharRaceSelect.Setup",
        "CreateCharRaceSelect.ClickHandler",
        "DaggerfallMessageBox.Setup",
        "ConfirmRacePopup.OnButtonClick",
        "ConfirmRacePopup.OnCancel",
    };
    const char *name;

    if (!fields)
        return 0;
    name = strstr(fields, "name=");
    if (!name)
        return 0;
    name += strlen("name=");
    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]);
         ++index) {
        size_t length = strlen(names[index]);

        if (strncmp(name, names[index], length) == 0 &&
            (name[length] == '\0' || name[length] == ' '))
            return 1;
    }
    return 0;
}

static int phase13_trace_allowed_locked(const char *layer,
                                        const char *event,
                                        const char *fields)
{
    if (!layer || !event || !fields)
        return 0;
    if (strcmp(layer, "SDL") == 0)
        return strcmp(event, "device-open") == 0 ||
               strcmp(event, "physical-button") == 0 ||
               strcmp(event, "polled-button") == 0 ||
               strcmp(event, "controller-button") == 0 ||
               strcmp(event, "joystick-button") == 0 ||
               strcmp(event, "joystick-button-ignored") == 0;
    if (strcmp(layer, "SDL_LOGICAL") == 0)
        return strcmp(event, "button-state") == 0;
    if (strcmp(layer, "ANDROID") == 0)
        return strcmp(event, "KeyEvent") == 0;
    if (strcmp(layer, "UNITY") == 0)
        return strcmp(event, "input-dispatch") == 0;
    if (strcmp(layer, "UNITY_DFU") == 0) {
        if (strcmp(event, "LeftClick") == 0)
            return 1;
        if (strcmp(event, "managed") == 0 ||
            strcmp(event, "callback-entry") == 0 ||
            strcmp(event, "callback-return") == 0)
            return phase13_owner_name_allowed(fields);
        return 0;
    }
    if (strcmp(layer, "DFU") == 0)
        return strcmp(event, "manual-barrier") == 0 ||
               strcmp(event, "phase13-episode") == 0;
    return 0;
}

static int phase12_milestone_open_locked(void)
{
    const char *path;
    static const char header[] =
        "PHASE12_MILESTONE_RECEIPT_VERSION=1\n"
        "PHASE12_MILESTONE_RECEIPT_SCOPE=manual-user-session\n";

    if (!phase12_manual_profile_locked())
        return 0;
    if (phase12_milestone_fd >= 0)
        return 0;
    path = getenv("DFU_PHASE12_MILESTONE_RECEIPT");
    if (!phase12_receipt_path_valid(path))
        return -1;
    phase12_milestone_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
                                0600);
    if (phase12_milestone_fd < 0)
        return -1;
    if (write(phase12_milestone_fd, header, sizeof(header) - 1u) !=
        (ssize_t)(sizeof(header) - 1u)) {
        close(phase12_milestone_fd);
        phase12_milestone_fd = -1;
        (void)unlink(path);
        return -1;
    }
    phase12_milestone_sequence = 0;
    phase12_milestone_mask = 0;
    phase12_milestone_receipt_emitted = 0;
    phase12_last_gps_result = 0;
    phase12_last_gps_valid = 0;
    return 0;
}

static void phase12_milestone_close_locked(void)
{
    if (phase12_milestone_fd >= 0) {
        close(phase12_milestone_fd);
        phase12_milestone_fd = -1;
    }
}

static void phase12_milestone_once_locked(uint32_t bit,
                                          const char *milestone,
                                          const char *event,
                                          const char *kind,
                                          int result_known,
    int result_nonzero)
{
    char line[512];
    int written;
    struct stat receipt_stat;

    if (!phase12_manual_profile_locked() || phase12_milestone_fd < 0 ||
        !milestone || !event || !kind || (phase12_milestone_mask & bit))
        return;
    phase12_milestone_mask |= bit;
    written = snprintf(line, sizeof(line),
                       "PHASE12_MILESTONE seq=%" PRIu64
                       " milestone=%s event=%s kind=%s",
                       phase12_milestone_sequence++, milestone, event, kind);
    if (result_known && written > 0 && (size_t)written < sizeof(line))
        written += snprintf(line + written, sizeof(line) - (size_t)written,
                            " result_nonzero=%d", result_nonzero != 0);
    if (written > 0 && (size_t)written < sizeof(line)) {
        line[written++] = '\n';
        if (fstat(phase12_milestone_fd, &receipt_stat) == 0 &&
            receipt_stat.st_size >= 0 &&
            (uint64_t)receipt_stat.st_size + (size_t)written >
                DFU_PHASE12_MILESTONE_MAX_BYTES)
            return;
        if (write(phase12_milestone_fd, line, (size_t)written) !=
            (ssize_t)written) {
            phase12_milestone_receipt_emitted = 0;
            return;
        }
        phase12_milestone_receipt_emitted = 1;
    }
}

static void phase12_note_managed_event_locked(const char *name, int is_return)
{
    if (!phase12_manual_profile_locked() || !name)
        return;
    if (strcmp(name, "CreateCharRaceSelect.Setup") == 0) {
        phase12_milestone_once_locked(
            is_return ? DFU_PHASE12_MILESTONE_RACE_WINDOW_READY
                      : DFU_PHASE12_MILESTONE_WIZARD_ACTIVE,
            is_return ? "race-window-ready" : "wizard-active", name,
            is_return ? "return" : "entry", 0, 0);
    } else if (strcmp(name, "DaggerfallMessageBox.Setup") == 0 &&
               is_return) {
        phase12_milestone_once_locked(
            DFU_PHASE12_MILESTONE_RACE_CONFIRMATION,
            "race-confirmation-window", name, "return", 0, 0);
    } else if (strcmp(name, "StartGameBehaviour.StartNewCharacter") == 0 &&
               !is_return) {
        phase12_milestone_once_locked(
            DFU_PHASE12_MILESTONE_CHARACTER_CREATED, "character-created",
            name, "entry", 0, 0);
    } else if (strcmp(name, "PlayerEntity.AssignCharacter") == 0 &&
               !is_return) {
        phase12_milestone_once_locked(
            DFU_PHASE12_MILESTONE_PLAYER_ASSIGNED, "player-assigned", name,
            "entry", 0, 0);
    } else if (strcmp(name, "StateManager.StartGameBehaviour.OnStartGame") ==
                   0 &&
               !is_return) {
        phase12_milestone_once_locked(
            DFU_PHASE12_MILESTONE_ON_START_GAME, "on-start-game", name,
            "entry", 0, 0);
    } else if (strcmp(name, "StreamingWorld.InitPlayerTerrain") == 0 &&
               !is_return) {
        phase12_milestone_once_locked(
            DFU_PHASE12_MILESTONE_WORLD_INIT, "world-init-terrain", name,
            "entry", 0, 0);
    } else if (strcmp(name, "StreamingWorld.UpdateLocations") == 0 &&
               !is_return) {
        phase12_milestone_once_locked(
            DFU_PHASE12_MILESTONE_WORLD_LOCATIONS, "world-update-locations",
            name, "entry", 0, 0);
    }
}

void dfu_automated_input_note_managed_probe_return(const char *name,
                                                   uintptr_t result)
{
    pthread_mutex_lock(&automated_input_lock);
    if (phase12_manual_profile_locked() && name) {
        phase12_note_managed_event_locked(name, 1);
        if (strcmp(name, "StreamingWorld.get_IsReady") == 0 && result != 0u)
            phase12_milestone_once_locked(
                DFU_PHASE12_MILESTONE_WORLD_READY, "world-ready", name,
                "return", 1, 1);
        else if (strcmp(name, "StreamingWorld.get_PlayerTerrainTransform") ==
                     0 &&
                 result != 0u)
            phase12_milestone_once_locked(
                DFU_PHASE12_MILESTONE_TERRAIN_VALID, "terrain-valid", name,
                "return", 1, 1);
        else if (strcmp(name, "PlayerGPS.get_CurrentMapPixel") == 0 &&
                 result != 0u) {
            phase12_milestone_once_locked(
                DFU_PHASE12_MILESTONE_GPS_OBSERVED, "gps-observed", name,
                "return", 1, 1);
            if (phase12_last_gps_valid &&
                phase12_last_gps_result == result)
                phase12_milestone_once_locked(
                    DFU_PHASE12_MILESTONE_GPS_STABLE, "gps-stable", name,
                    "return", 1, 1);
            phase12_last_gps_result = result;
            phase12_last_gps_valid = 1;
        }
    }
    pthread_mutex_unlock(&automated_input_lock);
}

static int phase10_trace_enabled_locked(void)
{
    if (!automated_input.requested)
        return 0;
    int phase10_enabled =
        phase10_trace_requested() && automated_input.requested &&
        (phase10_trace_armed || automated_input.manual_handoff_pending ||
         automated_input.manual_mode_active);
    int phase12_enabled =
        phase12_trace_requested() && phase12_manual_profile_locked() &&
        automated_input.requested &&
        (automated_input.manual_handoff_pending ||
         automated_input.manual_mode_active);
    int phase13_enabled = phase13_trace_enabled_locked();

    return phase10_enabled || phase12_enabled || phase13_enabled;
}

static void phase10_trace_close_locked(void)
{
    if (phase10_trace_fd >= 0) {
        close(phase10_trace_fd);
        phase10_trace_fd = -1;
    }
}

static int automated_title_route_profile_locked(void)
{
    return automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME ||
           automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_PHASE25_RACE_HANDOFF ||
           phase12_manual_profile_locked() ||
           automated_phase7_profile_locked();
}

static int phase22_autonomous_mode_locked(void)
{
    return env_is_one("DFU_PHASE22_MODE");
}

static int phase24_capture_enabled_locked(void)
{
    return env_is_one("DFU_PHASE24_CAPTURE");
}

static int phase25_profile_locked(void)
{
    return automated_input.profile ==
           DFU_AUTOMATED_INPUT_PROFILE_PHASE25_RACE_HANDOFF;
}

static int phase25_capture_enabled_locked(void)
{
    return phase25_profile_locked() && env_is_one("DFU_PHASE25_CAPTURE");
}

static int phase25_black_capture_ready_locked(void)
{
    const char *path = getenv("DFU_PHASE25_BLACK_CAPTURE_FILE");

    return path && *path && access(path, R_OK) == 0;
}

static int phase25_diagnostic_gate_ready_locked(void)
{
    const char *path = getenv("DFU_PHASE25_DIAGNOSTIC_GATE_FILE");

    return path && *path && access(path, R_OK) == 0;
}

static int phase25_new_game_gate_ready_locked(void)
{
    const char *path = getenv("DFU_PHASE25_NEW_GAME_GATE_FILE");

    return path && *path && access(path, R_OK) == 0;
}

static void phase25_new_game_target_bounds(float *min_x, float *max_x,
                                           float *min_y, float *max_y)
{
    const float scale_x = DFU_PHASE25_ROOT_WIDTH / DFU_PHASE25_PANEL_WIDTH;
    const float scale_y = DFU_PHASE25_ROOT_HEIGHT / DFU_PHASE25_PANEL_HEIGHT;
    const float scale = scale_x < scale_y ? scale_x : scale_y;
    const float origin_x = (DFU_PHASE25_ROOT_WIDTH -
                            DFU_PHASE25_PANEL_WIDTH * scale) * 0.5f;
    const float origin_y = (DFU_PHASE25_ROOT_HEIGHT -
                            DFU_PHASE25_PANEL_HEIGHT * scale) * 0.5f;
    const float root_left = origin_x + DFU_PHASE25_NEW_GAME_NATIVE_X * scale;
    const float root_right =
        origin_x + (DFU_PHASE25_NEW_GAME_NATIVE_X +
                    DFU_PHASE25_NEW_GAME_NATIVE_WIDTH) * scale;
    const float root_top = origin_y + DFU_PHASE25_NEW_GAME_NATIVE_Y * scale;
    const float root_bottom =
        origin_y + (DFU_PHASE25_NEW_GAME_NATIVE_Y +
                    DFU_PHASE25_NEW_GAME_NATIVE_HEIGHT) * scale;

    /* InputManager's controller y grows from the bottom of the current
     * 640x480 screen, while the native panel rectangle is top-left based. */
    if (min_x)
        *min_x = root_left + DFU_PHASE25_NEW_GAME_TARGET_MARGIN_X;
    if (max_x)
        *max_x = root_right - DFU_PHASE25_NEW_GAME_TARGET_MARGIN_X;
    if (min_y)
        *min_y = DFU_PHASE25_ROOT_HEIGHT - root_bottom +
                 DFU_PHASE25_NEW_GAME_TARGET_MARGIN_Y;
    if (max_y)
        *max_y = DFU_PHASE25_ROOT_HEIGHT - root_top -
                 DFU_PHASE25_NEW_GAME_TARGET_MARGIN_Y;
}

static int phase25_new_game_target_contains(float x, float y)
{
    float min_x;
    float max_x;
    float min_y;
    float max_y;

    phase25_new_game_target_bounds(&min_x, &max_x, &min_y, &max_y);
    return x >= min_x && x <= max_x && y >= min_y && y <= max_y;
}

static void phase25_emit_target_bounds(void)
{
    float min_x;
    float max_x;
    float min_y;
    float max_y;
    char detail[320];

    phase25_new_game_target_bounds(&min_x, &max_x, &min_y, &max_y);
    (void)snprintf(detail, sizeof(detail),
                   "phase25-new-game-target=owner-native=72,99,147,15 "
                   "root=640x480 panel=320x200 scale=2.000 origin=0.000,40.000 "
                   "controller=%.0f..%.0f,%.0f..%.0f",
                   (double)min_x, (double)max_x, (double)min_y,
                   (double)max_y);
    automated_emit(detail);
}

static void phase25_request_hold_capture_locked(uint64_t now_ns)
{
    uint64_t elapsed_ns;

    if (!phase25_capture_enabled_locked() ||
        automated_input.phase25_start_window_ns == 0u ||
        now_ns < automated_input.phase25_start_window_ns)
        return;
    elapsed_ns = now_ns - automated_input.phase25_start_window_ns;
    if (elapsed_ns >= UINT64_C(500000000) &&
        !automated_input.phase25_hold_500_capture_requested) {
        automated_input.phase25_hold_500_capture_requested = 1;
        automated_request_frame_proof("phase25-startwindow-500ms");
    }
    if (elapsed_ns >= UINT64_C(2000000000) &&
        !automated_input.phase25_hold_2000_capture_requested) {
        automated_input.phase25_hold_2000_capture_requested = 1;
        automated_request_frame_proof("phase25-startwindow-2s");
    }
    if (elapsed_ns >= UINT64_C(5000000000) &&
        !automated_input.phase25_hold_5000_capture_requested) {
        automated_input.phase25_hold_5000_capture_requested = 1;
        automated_request_frame_proof("phase25-startwindow-5s");
    }
    if (elapsed_ns >= UINT64_C(10000000000) &&
        !automated_input.phase25_hold_10000_capture_requested) {
        automated_input.phase25_hold_10000_capture_requested = 1;
        automated_request_frame_proof("phase25-startwindow-10s");
    }
}

static int phase25_consume_capture_request_locked(void)
{
    const char *path = getenv("DFU_PHASE25_CAPTURE_REQUEST_FILE");
    char command[32] = { 0 };
    int fd;
    ssize_t count;

    if (!phase25_profile_locked() || !automated_input.manual_mode_active ||
        !path || !*path)
        return 0;
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return 0;
    count = read(fd, command, sizeof(command) - 1u);
    close(fd);
    if (count <= 0 || strncmp(command, "CAPTURE", 7) != 0)
        return 0;
    (void)unlink(path);
    return 1;
}

static int phase24_black_capture_ready_locked(void)
{
    const char *path = getenv("DFU_PHASE24_BLACK_CAPTURE_FILE");

    return path && *path && access(path, R_OK) == 0;
}

static int phase22_diagnostic_gate_ready_locked(void)
{
    const char *path = getenv("DFU_PHASE22_DIAGNOSTIC_GATE_FILE");

    return path && *path && access(path, R_OK) == 0;
}

static int phase12_manual_profile_locked(void)
{
    return automated_input.profile ==
           DFU_AUTOMATED_INPUT_PROFILE_PHASE12_MANUAL;
}

static int automated_phase7_profile_locked(void)
{
    return automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_PHASE7_CHARACTER ||
           automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_PHASE9_MANUAL;
}

static int automated_phase7_target_contains(float x, float y, float min_x,
                                            float max_x, float min_y,
                                            float max_y)
{
    return (min_x < 0.0f || (x >= min_x && x <= max_x)) &&
           (min_y < 0.0f || (y >= min_y && y <= max_y));
}

static int16_t automated_phase7_axis_value(float distance)
{
    float magnitude = distance < 0.0f ? -distance : distance;

    if (magnitude > 240.0f)
        return DFU_AUTOMATED_INPUT_PHASE7_AXIS_FAR;
    if (magnitude > 80.0f)
        return DFU_AUTOMATED_INPUT_PHASE7_AXIS_MID;
    if (magnitude > 0.0f)
        return DFU_AUTOMATED_INPUT_PHASE7_AXIS_NEAR;
    return 0;
}

int dfu_automated_input_target_vector(float x, float y, float min_x,
                                      float max_x, float min_y, float max_y,
                                      int16_t *axis_x, int16_t *axis_y)
{
    int16_t result_x = 0;
    int16_t result_y = 0;

    if (!axis_x || !axis_y || min_x > max_x || min_y > max_y)
        return -1;
    if (min_x >= 0.0f) {
        if (x < min_x)
            result_x = automated_phase7_axis_value(x - min_x);
        else if (x > max_x)
            result_x = (int16_t)-automated_phase7_axis_value(x - max_x);
    }
    if (min_y >= 0.0f) {
        if (y < min_y)
            result_y = automated_phase7_axis_value(y - min_y);
        else if (y > max_y)
            result_y = (int16_t)-automated_phase7_axis_value(y - max_y);
    }
    *axis_x = result_x;
    *axis_y = result_y;
    return 0;
}

static unsigned automated_phase_table_index_locked(unsigned phase)
{
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_RIGHT_ONLY &&
        phase < DFU_AUTOMATED_INPUT_RIGHT_ONLY_PHASE_COUNT)
        return phase == 1u ? 3u : phase;
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL &&
        phase < DFU_AUTOMATED_INPUT_RIGHT_VERTICAL_PHASE_COUNT) {
        static const unsigned profile_phases[] = { 0u, 3u, 4u, 5u, 6u };
        return profile_phases[phase];
    }
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER &&
        phase < DFU_AUTOMATED_INPUT_CURSOR_CENTER_PHASE_COUNT) {
        static const unsigned profile_phases[] = { 0u, 1u, 3u, 1u, 5u, 7u,
                                                   10u };
        return profile_phases[phase];
    }
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY &&
        phase < DFU_AUTOMATED_INPUT_PHASE5_PLAY_PHASE_COUNT) {
        /* smooth-left, release, home-left, home-down, release, right-to-Play,
         * release, up-to-Play, release, button edge */
        static const unsigned profile_phases[] = { 1u, 0u, 1u, 7u, 10u,
                                                   3u, 10u, 5u, 10u, 10u };
        return profile_phases[phase];
    }
    if ((automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME ||
         phase25_profile_locked()) &&
        phase < DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT) {
        /* Play through the qualified title path, then re-home the original
         * cursor and click New Game.  The final phase stops at the first
         * character-wizard boundary. */
        static const unsigned profile_phases[] = {
            1u, 0u, 1u, 7u, 10u, 3u, 10u, 5u, 10u,
            10u, 10u, 1u, 7u, 3u, 5u, 10u, 10u,
        };
        return profile_phases[phase];
    }
    if (phase12_manual_profile_locked() &&
        phase < DFU_AUTOMATED_INPUT_PHASE12_MANUAL_PHASE_COUNT) {
        static const unsigned profile_phases[] = {
            1u, 0u, 1u, 7u, 10u, 3u, 10u, 5u,
            10u, 10u, 10u, 1u, 7u, 3u, 5u,
        };
        return profile_phases[phase];
    }
    if (automated_phase7_profile_locked()) {
        static const unsigned profile_phases[] = {
            1u, 0u, 1u, 7u, 10u, 3u, 10u, 5u, 10u,
            10u, 10u, 1u, 7u, 3u, 5u, 10u, 10u,
        };
        if (phase < DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT)
            return profile_phases[phase];
        if (phase < DFU_AUTOMATED_INPUT_PHASE7_CHARACTER_PHASE_COUNT)
            return phase7_steps[phase -
                                DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT]
                .vector_phase;
    }
    return phase;
}

static unsigned automated_phase_required_pairs_locked(unsigned phase)
{
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_RIGHT_ONLY &&
        phase == 1u)
        return DFU_AUTOMATED_INPUT_RIGHT_HOLD_PAIRS;
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL &&
        (phase == 1u || phase == 3u))
        return phase == 1u ? DFU_AUTOMATED_INPUT_RIGHT_HOLD_PAIRS
                           : DFU_AUTOMATED_INPUT_VERTICAL_HOLD_PAIRS;
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER &&
        phase < 6u)
        /* The cursor center profile advances on observed managed coordinates,
         * not on a fixed number of render polls.  Keeping a large pair bound
         * here leaves the phase timeout as the fail-closed watchdog. */
        return UINT_MAX;
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY) {
        /* Cursor movement phases are advanced only by the original managed
         * cursor observation.  Button phases also wait for a complete edge
         * and a few neutral render samples before completing. */
        if (phase == 0u || phase == 2u || phase == 3u || phase == 5u ||
            phase == 7u || phase == 9u)
            return UINT_MAX;
        return DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS;
    }
    if (automated_input.profile ==
            DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME ||
        phase25_profile_locked() ||
        phase12_manual_profile_locked()) {
        if (phase == 0u || phase == 2u || phase == 3u || phase == 5u ||
            phase == 7u || phase == 11u || phase == 12u || phase == 13u ||
            phase == 14u)
            return UINT_MAX;
        return DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS;
    }
    if (automated_phase7_profile_locked()) {
        if (phase < DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT) {
            if (phase == 0u || phase == 2u || phase == 3u || phase == 5u ||
                phase == 7u || phase == 11u || phase == 12u || phase == 13u ||
                phase == 14u)
                return UINT_MAX;
            return DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS;
        }
        if (phase < DFU_AUTOMATED_INPUT_PHASE7_CHARACTER_PHASE_COUNT) {
            const dfu_phase7_step *step =
                &phase7_steps[phase -
                               DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT];

            return step->kind == DFU_PHASE7_STEP_BUTTON
                       ? DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS
                       : UINT_MAX;
        }
    }
    return DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS;
}

static int automated_cursor_profile_locked(void)
{
    return automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_RIGHT_ONLY ||
           automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL ||
           automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER ||
           automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY ||
           automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME ||
           phase25_profile_locked() ||
           phase12_manual_profile_locked() ||
           automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_PHASE7_CHARACTER;
}

static uint64_t automated_monotonic_nanos(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

int dfu_automated_input_trace_active(void)
{
    pthread_mutex_lock(&automated_input_lock);
    int active = phase10_trace_enabled_locked();
    pthread_mutex_unlock(&automated_input_lock);
    return active;
}

void dfu_automated_input_trace_event(const char *layer, const char *event,
                                     const char *fields)
{
    char line[DFU_PHASE10_TRACE_RECORD_SIZE];
    char detail[DFU_PHASE10_TRACE_RECORD_SIZE];
    char decorated_fields[DFU_PHASE10_TRACE_RECORD_SIZE];
    const char *trace_fields = fields;
    uint64_t sequence;
    uint64_t timestamp_ns;
    unsigned slot;
    long tid;
    int written;
    int emit = 0;
    int phase13_enabled;

    if (!layer || !event || !fields)
        return;
    pthread_mutex_lock(&automated_input_lock);
    if (!phase10_trace_enabled_locked()) {
        pthread_mutex_unlock(&automated_input_lock);
        return;
    }
    phase13_enabled = phase13_trace_enabled_locked();
    if (phase13_enabled && !phase13_trace_allowed_locked(layer, event,
                                                          fields)) {
        pthread_mutex_unlock(&automated_input_lock);
        return;
    }
    if (phase13_enabled && !strstr(fields, "episode=")) {
        (void)snprintf(decorated_fields, sizeof(decorated_fields),
                       "%.205s episode=%s", fields,
                       phase13_episode_name_locked());
        trace_fields = decorated_fields;
    }
    sequence = phase10_trace_next_sequence++;
    timestamp_ns = automated_monotonic_nanos();
    slot = (unsigned)(sequence % DFU_PHASE10_TRACE_RECORD_COUNT);
#ifdef SYS_gettid
    tid = syscall(SYS_gettid);
#else
    tid = (long)getpid();
#endif
    written = snprintf(line, sizeof(line),
                        "seq=%" PRIu64 " monotonic_ns=%" PRIu64
                        " tid=%ld layer=%s event=%s %.400s\n",
                        sequence, timestamp_ns, tid, layer, event,
                        trace_fields);
    if (written < 0) {
        pthread_mutex_unlock(&automated_input_lock);
        return;
    }
    line[sizeof(line) - 1u] = '\0';
    (void)snprintf(phase10_trace_ring[slot],
                   sizeof(phase10_trace_ring[slot]), "%s", line);
    if (phase10_trace_count < DFU_PHASE10_TRACE_RECORD_COUNT)
        ++phase10_trace_count;
    if (phase10_trace_fd < 0) {
        const char *path = phase12_manual_profile_locked()
                               ? getenv("DFU_PHASE12_TRACE_RECEIPT")
                               : getenv("DFU_TRACE_RECEIPT");

        if (phase12_manual_profile_locked()) {
            if (phase12_receipt_path_valid(path))
                phase10_trace_fd = open(path, O_RDWR | O_CREAT | O_APPEND |
                                                O_CLOEXEC, 0600);
        } else if (path && *path) {
            phase10_trace_fd = open(path, O_WRONLY | O_CREAT | O_APPEND |
                                            O_CLOEXEC, 0600);
        }
    }
    if (phase10_trace_fd >= 0) {
        size_t length = strlen(line);

        if (phase13_enabled) {
            struct stat trace_stat;

            if (fstat(phase10_trace_fd, &trace_stat) == 0 &&
                trace_stat.st_size > 0 &&
                (uint64_t)trace_stat.st_size + length >
                    DFU_PHASE13_TRACE_MAX_BYTES) {
                pthread_mutex_unlock(&automated_input_lock);
                return;
            }
        } else if (phase12_manual_profile_locked()) {
            struct stat trace_stat;

            if (fstat(phase10_trace_fd, &trace_stat) == 0 &&
                trace_stat.st_size > 0 &&
                (uint64_t)trace_stat.st_size + length >
                    DFU_PHASE10_TRACE_MAX_BYTES) {
                if (ftruncate(phase10_trace_fd, 0) == 0)
                    (void)lseek(phase10_trace_fd, 0, SEEK_SET);
            }
        }

        if (write(phase10_trace_fd, line, length) == (ssize_t)length)
            emit = 1;
    }
    (void)snprintf(detail, sizeof(detail), "%s", line);
    pthread_mutex_unlock(&automated_input_lock);
    if (emit && dfu_diag_is_active()) {
        /* Keep the diagnostic category aligned with the file receipt so the
         * remote capture can correlate both without exporting the full log. */
        detail[strcspn(detail, "\n")] = '\0';
        dfu_diag_emit("manual-race-trace", detail);
    }
}

void dfu_automated_input_phase13_note_sdl_button(const char *api,
                                                 const char *fields)
{
    char detail[DFU_PHASE10_TRACE_RECORD_SIZE];

    if (!api || !fields)
        return;
    (void)snprintf(detail, sizeof(detail), "api=%s %.205s", api, fields);
    dfu_automated_input_trace_event("SDL", "physical-button", detail);
}

void dfu_automated_input_phase13_note_android_failure(
    int keycode, int down, int source, int device, int native_result,
    const char *stage)
{
    char detail[320];

    if (keycode != 96 && keycode != 97)
        return;
    (void)snprintf(detail, sizeof(detail),
                   "key-event=1 keycode=%d action=%d action_name=%s "
                   "source=0x%x device=%d repeat=0 meta=0 flags=0 "
                   "nativeInjectEvent_result=%d result_stage=%s",
                   keycode, down ? 0 : 1, down ? "DOWN" : "UP", source,
                   device, native_result, stage && *stage ? stage : "unknown");
    dfu_automated_input_trace_event("ANDROID", "KeyEvent", detail);
}

static void automated_request_frame_proof(const char *label)
{
    if (dfu_graphics_request_frame_proof && label)
        dfu_graphics_request_frame_proof(label);
}

static uint64_t phase_total_ms(void)
{
    uint64_t total = 0;

    for (unsigned index = 0; index < DFU_AUTOMATED_INPUT_PHASE_COUNT;
         ++index)
        total += phase_table[index].duration_ms;
    return total;
}

uint64_t dfu_automated_input_phase_duration_ms(unsigned phase)
{
    return phase < DFU_AUTOMATED_INPUT_PHASE_COUNT
               ? phase_table[phase].duration_ms
               : 0;
}

const char *dfu_automated_input_phase_name(unsigned phase)
{
    return phase < DFU_AUTOMATED_INPUT_PHASE_COUNT
               ? phase_table[phase].name
               : "invalid";
}

void dfu_automated_input_phase_vector(unsigned phase,
                                      dfu_automated_input_vector *vector)
{
    if (!vector)
        return;
    memset(vector, 0, sizeof(*vector));
    if (phase < DFU_AUTOMATED_INPUT_PHASE_COUNT)
        *vector = phase_table[phase].vector;
}

int dfu_automated_input_schedule(uint64_t elapsed_ms, unsigned *phase,
                                 int *complete,
                                 dfu_automated_input_vector *vector)
{
    uint64_t remaining = elapsed_ms;
    unsigned selected = DFU_AUTOMATED_INPUT_PHASE_COUNT - 1u;
    int done = 0;

    if (!phase || !complete || !vector)
        return -1;
    if (elapsed_ms >= phase_total_ms())
        done = 1;
    else {
        for (unsigned index = 0; index < DFU_AUTOMATED_INPUT_PHASE_COUNT;
             ++index) {
            if (remaining < phase_table[index].duration_ms) {
                selected = index;
                break;
            }
            remaining -= phase_table[index].duration_ms;
        }
    }
    *phase = selected;
    *complete = done;
    *vector = phase_table[selected].vector;
    return 0;
}

static void automated_emit(const char *value)
{
    if (dfu_diag_is_active())
        dfu_diag_emit("automated-input", value);
}

/* UI_DEV_CREATE returns before the kernel input device is necessarily
 * visible to the SDL evdev/joydev backends.  Confirm the actual event node,
 * rather than treating creation of the control fd as enumeration success. */
static int event_path_is_excluded(const char *path,
                                  const char *const *excluded_paths,
                                  size_t excluded_count)
{
    if (!path || !excluded_paths)
        return 0;
    for (size_t index = 0; index < excluded_count; ++index) {
        if (excluded_paths[index] &&
            strcmp(path, excluded_paths[index]) == 0)
            return 1;
    }
    return 0;
}

static int find_visible_event_node(char *path, size_t path_size,
                                   struct input_id *device_id,
                                   char *device_name, size_t name_size,
                                   const char *const *excluded_paths,
                                   size_t excluded_count)
{
    DIR *directory;
    struct dirent *entry;

    if (!path || path_size == 0 || !device_id || !device_name ||
        name_size == 0)
        return -1;
    directory = opendir("/dev/input");
    if (!directory)
        return -1;
    while ((entry = readdir(directory)) != NULL) {
        char candidate[PATH_MAX];
        struct input_id id;
        int probe;
        int name_result;

        if (strncmp(entry->d_name, "event", 5) != 0 ||
            entry->d_name[5] < '0' || entry->d_name[5] > '9')
            continue;
        if ((size_t)snprintf(candidate, sizeof(candidate), "/dev/input/%s",
                             entry->d_name) >= sizeof(candidate))
            continue;
        if (event_path_is_excluded(candidate, excluded_paths,
                                    excluded_count))
            continue;
        probe = open(candidate, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (probe < 0)
            continue;
        memset(device_name, 0, name_size);
        name_result = ioctl(probe, EVIOCGNAME((int)name_size), device_name);
        memset(&id, 0, sizeof(id));
        if (name_result >= 0 &&
            strcmp(device_name, DFU_AUTOMATED_INPUT_DEVICE_NAME) == 0 &&
            ioctl(probe, EVIOCGID, &id) == 0 &&
            id.bustype == DFU_AUTOMATED_INPUT_BUS &&
            id.vendor == DFU_AUTOMATED_INPUT_VENDOR &&
            id.product == DFU_AUTOMATED_INPUT_PRODUCT) {
            (void)snprintf(path, path_size, "%s", candidate);
            *device_id = id;
            close(probe);
            closedir(directory);
            return 0;
        }
        close(probe);
    }
    closedir(directory);
    return -1;
}

static size_t collect_preexisting_event_nodes(char paths[][PATH_MAX],
                                              size_t path_count)
{
    const char *excluded[32] = { 0 };
    size_t count = 0;

    if (!paths || path_count == 0 || path_count > 32)
        return 0;
    while (count < path_count) {
        struct input_id device_id;
        char device_name[256];
        char candidate[PATH_MAX];

        if (find_visible_event_node(candidate, sizeof(candidate), &device_id,
                                    device_name, sizeof(device_name), excluded,
                                    count) != 0)
            break;
        (void)snprintf(paths[count], PATH_MAX, "%s", candidate);
        excluded[count] = paths[count];
        ++count;
    }
    return count;
}

int dfu_automated_input_bitmap_has(const uint8_t *bitmap, size_t byte_count,
                                   unsigned code)
{
    size_t byte = code / 8u;
    uint8_t mask = (uint8_t)(1u << (code % 8u));

    return bitmap && byte < byte_count && (bitmap[byte] & mask) != 0;
}

int dfu_automated_input_capabilities_minimum_ok(
    const uint8_t *ev_bits, size_t ev_bytes, const uint8_t *key_bits,
    size_t key_bytes, const uint8_t *abs_bits, size_t abs_bytes)
{
    return dfu_automated_input_bitmap_has(ev_bits, ev_bytes, EV_ABS) &&
           dfu_automated_input_bitmap_has(ev_bits, ev_bytes, EV_KEY) &&
           dfu_automated_input_bitmap_has(abs_bits, abs_bytes, ABS_X) &&
           dfu_automated_input_bitmap_has(abs_bits, abs_bytes, ABS_Y) &&
           dfu_automated_input_bitmap_has(key_bits, key_bytes, BTN_SOUTH) &&
           dfu_automated_input_bitmap_has(key_bits, key_bytes, BTN_EAST);
}

static void bitmap_to_hex(const uint8_t *bitmap, size_t byte_count,
                          char *output, size_t output_size)
{
    if (!output || output_size == 0)
        return;
    if (!bitmap || output_size < byte_count * 2u + 1u) {
        (void)snprintf(output, output_size, "unknown");
        return;
    }
    for (size_t index = 0; index < byte_count; ++index)
        (void)snprintf(output + index * 2u, output_size - index * 2u,
                       "%02x", bitmap[index]);
    output[byte_count * 2u] = '\0';
}

static void emit_linux_device_capabilities(const char *event_path)
{
    unsigned char ev_bits[(EV_MAX + 8) / 8] = { 0 };
    unsigned char key_bits[(KEY_MAX + 8) / 8] = { 0 };
    unsigned char abs_bits[(ABS_MAX + 8) / 8] = { 0 };
    unsigned char prop_bits[(INPUT_PROP_MAX + 8) / 8] = { 0 };
    char ev_hex[sizeof(ev_bits) * 2u + 1u];
    char key_hex[sizeof(key_bits) * 2u + 1u];
    char abs_hex[sizeof(abs_bits) * 2u + 1u];
    char prop_hex[sizeof(prop_bits) * 2u + 1u];
    char detail[sizeof(key_hex) + sizeof(abs_hex) + 700u];
    int fd;
    int ev_result;
    int key_result;
    int abs_result;
    int prop_result;
    int minimum;

    if (!event_path)
        return;
    fd = open(event_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        char failure[256];
        (void)snprintf(failure, sizeof(failure),
                       "linux-capabilities path=%.128s open=failed errno=%d",
                       event_path, errno);
        automated_emit(failure);
        return;
    }
    ev_result = ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits);
    key_result = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits);
    abs_result = ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits);
    prop_result = ioctl(fd, EVIOCGPROP(sizeof(prop_bits)), prop_bits);
    close(fd);
    bitmap_to_hex(ev_result >= 0 ? ev_bits : NULL, sizeof(ev_bits), ev_hex,
                  sizeof(ev_hex));
    bitmap_to_hex(key_result >= 0 ? key_bits : NULL, sizeof(key_bits), key_hex,
                  sizeof(key_hex));
    bitmap_to_hex(abs_result >= 0 ? abs_bits : NULL, sizeof(abs_bits), abs_hex,
                  sizeof(abs_hex));
    bitmap_to_hex(prop_result >= 0 ? prop_bits : NULL, sizeof(prop_bits),
                  prop_hex, sizeof(prop_hex));
    minimum = dfu_automated_input_capabilities_minimum_ok(
        ev_result >= 0 ? ev_bits : NULL, sizeof(ev_bits),
        key_result >= 0 ? key_bits : NULL, sizeof(key_bits),
        abs_result >= 0 ? abs_bits : NULL, sizeof(abs_bits));
    (void)snprintf(
        detail, sizeof(detail),
        "linux-capabilities path=%.128s ev_ioctl=%d key_ioctl=%d abs_ioctl=%d "
        "prop_ioctl=%d ev=%s key=%s abs=%s prop=%s "
        "has_ev_abs=%d has_ev_key=%d has_abs_x=%d has_abs_y=%d "
        "has_btn_south=%d has_btn_east=%d minimum=%s",
        event_path, ev_result, key_result, abs_result, prop_result, ev_hex,
        key_hex, abs_hex, prop_hex,
        dfu_automated_input_bitmap_has(ev_bits, sizeof(ev_bits), EV_ABS),
        dfu_automated_input_bitmap_has(ev_bits, sizeof(ev_bits), EV_KEY),
        dfu_automated_input_bitmap_has(abs_bits, sizeof(abs_bits), ABS_X),
        dfu_automated_input_bitmap_has(abs_bits, sizeof(abs_bits), ABS_Y),
        dfu_automated_input_bitmap_has(key_bits, sizeof(key_bits), BTN_SOUTH),
        dfu_automated_input_bitmap_has(key_bits, sizeof(key_bits), BTN_EAST),
        minimum ? "pass" : "fail");
    automated_emit(detail);
}

static void emit_linux_js_relationship(const char *event_path)
{
    const char *base;
    char sys_path[PATH_MAX];
    DIR *directory;
    struct dirent *entry;

    if (!event_path || !(base = strrchr(event_path, '/')) ||
        strncmp(base + 1, "event", 5) != 0) {
        automated_emit("linux-device-js-node=unknown");
        return;
    }
    (void)snprintf(sys_path, sizeof(sys_path), "/sys/class/input/%s/device",
                   base + 1);
    directory = opendir(sys_path);
    if (!directory) {
        automated_emit("linux-device-js-node=none");
        return;
    }
    while ((entry = readdir(directory)) != NULL) {
        char detail[PATH_MAX + 64];
        if (strncmp(entry->d_name, "js", 2) != 0 ||
            entry->d_name[2] < '0' || entry->d_name[2] > '9')
            continue;
        (void)snprintf(detail, sizeof(detail),
                       "linux-device-js-node=present path=/dev/input/%s",
                       entry->d_name);
        automated_emit(detail);
        closedir(directory);
        return;
    }
    closedir(directory);
    automated_emit("linux-device-js-node=none");
}

static int env_is_one(const char *name)
{
    const char *value = getenv(name);

    return value && strcmp(value, "1") == 0;
}

int dfu_automated_input_requested(void)
{
    return env_is_one("DFU_AUTOMATED_INPUT_TEST");
}

void dfu_automated_input_manual_capture_poll(void)
{
    const char *arm_path;
    const char *disarm_path;
    const char *path;
    const char *mode;
    char request[32];
    ssize_t read_count;
    int fd;

    mode = getenv("DFU_FULL_MANUAL_MODE");
    if (!mode || strcmp(mode, "1") != 0)
        return;

    /* GAMEPLAY_READY is a host-side observation barrier.  It is consumed on
     * the render thread so the mapping trace cannot begin while the user is
     * still navigating the startup UI. */
    if (dfu_phase26_mapping_requested() &&
        !dfu_phase26_mapping_armed()) {
        arm_path = getenv("DFU_PHASE26_MAPPING_ARM_FILE");
        if (phase12_receipt_path_valid(arm_path)) {
            fd = open(arm_path, O_RDONLY | O_CLOEXEC);
            if (fd >= 0) {
                read_count = read(fd, request, sizeof(request) - 1u);
                (void)close(fd);
                if (read_count > 0) {
                    request[read_count] = '\0';
                    if (strncmp(request, "GAMEPLAY_READY", 14) == 0) {
                        if (unlink(arm_path) == 0)
                            dfu_phase26_mapping_arm();
                    }
                }
            }
        }
    }
    if (dfu_phase26_mapping_requested() &&
        dfu_phase26_mapping_armed() &&
        env_is_one("DFU_PHASE26M_DPAD")) {
        disarm_path = getenv("DFU_PHASE26M_DPAD_DISARM_FILE");
        if (phase12_receipt_path_valid(disarm_path)) {
            fd = open(disarm_path, O_RDONLY | O_CLOEXEC);
            if (fd >= 0) {
                read_count = read(fd, request, sizeof(request) - 1u);
                (void)close(fd);
                if (read_count > 0) {
                    request[read_count] = '\0';
                    if (strncmp(request, "DISARM", 6) == 0 &&
                        unlink(disarm_path) == 0)
                        dfu_phase26_mapping_disarm();
                }
            }
        }
    }
    path = getenv("DFU_FULL_MANUAL_CAPTURE_REQUEST_FILE");
    if (!phase12_receipt_path_valid(path))
        return;
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    read_count = read(fd, request, sizeof(request) - 1u);
    (void)close(fd);
    if (read_count <= 0)
        return;
    request[read_count] = '\0';
    if (strncmp(request, "CAPTURE", 7) != 0)
        return;
    if (dfu_phase26_mapping_requested() &&
        !dfu_phase26_mapping_armed() &&
        !dfu_phase26_mapping_disarmed())
        return;
    if (unlink(path) != 0)
        return;
    if (dfu_phase26_mapping_requested())
        automated_request_frame_proof("phase26-mapping-capture");
    else
        automated_request_frame_proof("phase25-manual-capture");
    if (dfu_diag_is_active())
        dfu_diag_emit("full-manual-frame-capture",
                      dfu_phase26_mapping_requested()
                          ? "requested=1 input=disabled framebuffer=lossless phase26-mapping=armed"
                          : "requested=1 input=disabled framebuffer=lossless");
}

const char *dfu_automated_input_source_name(void)
{
    const char *value = getenv("DFU_AUTOMATED_INPUT_SOURCE");

    if (!value || !*value || strcmp(value, "auto") == 0)
        return "uinput";
    return value;
}

static int emit_uinput_event(unsigned type, unsigned code, int value)
{
    struct input_event event;
    ssize_t written;

    memset(&event, 0, sizeof(event));
    event.type = (uint16_t)type;
    event.code = (uint16_t)code;
    event.value = value;
    written = write(automated_input.fd, &event, sizeof(event));
    return written == (ssize_t)sizeof(event) ? 0 : -1;
}

static int emit_uinput_vector(const dfu_automated_input_vector *vector)
{
    static const unsigned codes[DFU_AUTOMATED_INPUT_AXIS_COUNT] = {
        ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ,
    };

    if (!vector || automated_input.fd < 0)
        return -1;
    for (unsigned index = 0; index < DFU_AUTOMATED_INPUT_AXIS_COUNT;
         ++index) {
        if (emit_uinput_event(EV_ABS, codes[index], vector->axes[index]) != 0)
            return -1;
    }
    return emit_uinput_event(EV_SYN, SYN_REPORT, 0);
}

static int emit_uinput_button(unsigned code, int down)
{
    if (automated_input.fd < 0)
        return -1;
    if (emit_uinput_event(EV_KEY, code, down ? 1 : 0) != 0)
        return -1;
    return emit_uinput_event(EV_SYN, SYN_REPORT, 0);
}

static int emit_phase5_button(unsigned button, int down)
{
    static const unsigned codes[] = { BTN_SOUTH, BTN_EAST };
    char detail[160];

    if (button >= sizeof(codes) / sizeof(codes[0]))
        return -1;
    if (emit_uinput_button(codes[button], down) != 0)
        return -1;
    (void)snprintf(detail, sizeof(detail),
                   "uinput-button=1 button=%s code=%u action=%s",
                   button == 0u ? "A" : "B", codes[button],
                   down ? "down" : "up");
    automated_emit(detail);
    return 0;
}

static int prepare_uinput(void)
{
    struct uinput_user_dev device;
    static const unsigned axes[DFU_AUTOMATED_INPUT_AXIS_COUNT] = {
        ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ,
    };
    static const unsigned buttons[] = {
        BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR,
        BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR,
    };
    const char *path = getenv("DFU_AUTOMATED_INPUT_UINPUT_PATH");
    char preexisting_paths[32][PATH_MAX];
    const char *preexisting_excluded[32] = { 0 };
    size_t preexisting_count;
    int fd;

    if (!path || !*path)
        path = "/dev/uinput";
    fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        char detail[160];
        (void)snprintf(detail, sizeof(detail),
                       "source=uinput-ready=0 path=%s errno=%d", path, errno);
        automated_emit(detail);
        return -1;
    }
    automated_input.fd = fd;
    preexisting_count = collect_preexisting_event_nodes(
        preexisting_paths, sizeof(preexisting_paths) / sizeof(preexisting_paths[0]));
    for (size_t index = 0; index < preexisting_count; ++index)
        preexisting_excluded[index] = preexisting_paths[index];
    {
        char detail[96];
        (void)snprintf(detail, sizeof(detail),
                       "preexisting-matching-event-nodes=%zu", preexisting_count);
        automated_emit(detail);
    }
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 ||
        ioctl(fd, UI_SET_EVBIT, EV_ABS) < 0 ||
        ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0) {
        close(fd);
        automated_input.fd = -1;
        return -1;
    }
    for (unsigned index = 0; index < sizeof(buttons) / sizeof(buttons[0]);
         ++index) {
        if (ioctl(fd, UI_SET_KEYBIT, buttons[index]) < 0) {
            close(fd);
            automated_input.fd = -1;
            return -1;
        }
    }
    for (unsigned index = 0; index < DFU_AUTOMATED_INPUT_AXIS_COUNT;
         ++index) {
        if (ioctl(fd, UI_SET_ABSBIT, axes[index]) < 0) {
            close(fd);
            automated_input.fd = -1;
            return -1;
        }
    }
    memset(&device, 0, sizeof(device));
    (void)snprintf(device.name, sizeof(device.name),
                   "DFU Phase4C Automated Gamepad");
    device.id.bustype = BUS_USB;
    device.id.vendor = 0x045e;
    device.id.product = 0x028e;
    device.id.version = 0x0114;
    for (unsigned index = 0; index < DFU_AUTOMATED_INPUT_AXIS_COUNT;
         ++index) {
        device.absmin[axes[index]] = -32768;
        device.absmax[axes[index]] = 32767;
        device.absfuzz[axes[index]] = 0;
        device.absflat[axes[index]] = 0;
    }
    if (write(fd, &device, sizeof(device)) != (ssize_t)sizeof(device) ||
        ioctl(fd, UI_DEV_CREATE) < 0) {
        close(fd);
        automated_input.fd = -1;
        automated_emit("source=uinput-ready=0 device-create=failed");
        return -1;
    }
    automated_emit("uinput-created name=" DFU_AUTOMATED_INPUT_DEVICE_NAME
                   " bus=usb vendor=0x045e product=0x028e");
    /* The R36S SDL/joydev stack discovers a newly-created uinput node
     * asynchronously.  The proven NextOS virtual-pad diagnostic keeps the
     * device alive for this interval before SDL enumerates joysticks; without
     * it SDL can initialize with only the physical js0 and never see this
     * synthetic device during the guest lifetime. */
    {
        struct timespec wait = { 1, 500000000L };
        while (nanosleep(&wait, &wait) < 0 && errno == EINTR)
            ;
    }
    {
        char event_path[PATH_MAX];
        char visible_name[256];
        char detail[512];
        struct input_id visible_id;

        if (find_visible_event_node(event_path, sizeof(event_path),
                                    &visible_id, visible_name,
                                    sizeof(visible_name), preexisting_excluded,
                                    preexisting_count) != 0) {
            automated_emit("linux-device-visible=0 name="
                           DFU_AUTOMATED_INPUT_DEVICE_NAME);
            (void)ioctl(fd, UI_DEV_DESTROY);
            close(fd);
            automated_input.fd = -1;
            return -1;
        }
        (void)snprintf(automated_input.event_path,
                       sizeof(automated_input.event_path), "%s", event_path);
        (void)snprintf(detail, sizeof(detail),
                       "linux-device-visible path=%.128s name=%.120s "
                       "bus=0x%04x "
                       "vendor=0x%04x product=0x%04x",
                       event_path, visible_name, visible_id.bustype,
                       visible_id.vendor, visible_id.product);
        automated_emit(detail);
        emit_linux_device_capabilities(event_path);
        emit_linux_js_relationship(event_path);
    }
    automated_emit("source=uinput-ready=1 name="
                   DFU_AUTOMATED_INPUT_DEVICE_NAME
                   " bus=usb vendor=0x045e product=0x028e axes=ABS_X,ABS_Y,"
                   "ABS_RX,ABS_RY,ABS_Z,ABS_RZ buttons=BTN_SOUTH,BTN_EAST "
                   "enumeration-wait-ms=1500");
    return 0;
}

int dfu_automated_input_prepare(void)
{
    const char *source;
    const char *profile;
    int probe_required;

    if (!dfu_automated_input_requested())
        return 0;
    pthread_mutex_lock(&automated_input_lock);
    automated_input.requested = 1;
    automated_input.selected_index = -1;
    automated_input.selected_instance = -1;
    profile = getenv("DFU_AUTOMATED_INPUT_PROFILE");
    if (!profile || !*profile || strcmp(profile, "full") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_FULL;
        automated_input.phase_count = DFU_AUTOMATED_INPUT_PHASE_COUNT;
    } else if (strcmp(profile, "left-only") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_LEFT_ONLY;
        automated_input.phase_count =
            DFU_AUTOMATED_INPUT_LEFT_ONLY_PHASE_COUNT;
    } else if (strcmp(profile, "right-only") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_RIGHT_ONLY;
        automated_input.phase_count =
            DFU_AUTOMATED_INPUT_RIGHT_ONLY_PHASE_COUNT;
    } else if (strcmp(profile, "right-vertical") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL;
        automated_input.phase_count =
            DFU_AUTOMATED_INPUT_RIGHT_VERTICAL_PHASE_COUNT;
    } else if (strcmp(profile, "cursor-center") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER;
        automated_input.phase_count =
            DFU_AUTOMATED_INPUT_CURSOR_CENTER_PHASE_COUNT;
    } else if (strcmp(profile, "phase5-play") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY;
        automated_input.phase_count = DFU_AUTOMATED_INPUT_PHASE5_PLAY_PHASE_COUNT;
    } else if (strcmp(profile, "phase6-new-game") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME;
        automated_input.phase_count = phase22_autonomous_mode_locked()
                                          ? 11u
                                          : DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT;
    } else if (strcmp(profile, "phase7-character") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_PHASE7_CHARACTER;
        automated_input.phase_count =
            DFU_AUTOMATED_INPUT_PHASE7_CHARACTER_PHASE_COUNT;
    } else if (strcmp(profile, "phase9-manual") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_PHASE9_MANUAL;
        automated_input.phase_count =
            DFU_AUTOMATED_INPUT_PHASE7_CHARACTER_PHASE_COUNT;
    } else if (strcmp(profile, "phase12-manual") == 0) {
        automated_input.profile = DFU_AUTOMATED_INPUT_PROFILE_PHASE12_MANUAL;
        automated_input.phase_count =
            DFU_AUTOMATED_INPUT_PHASE12_MANUAL_PHASE_COUNT;
    } else if (strcmp(profile, "phase25-race-handoff") == 0) {
        automated_input.profile =
            DFU_AUTOMATED_INPUT_PROFILE_PHASE25_RACE_HANDOFF;
        automated_input.phase_count =
            DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT;
    } else {
        char detail[128];
        (void)snprintf(detail, sizeof(detail),
                       "profile=invalid value=%s", profile);
        automated_emit(detail);
        pthread_mutex_unlock(&automated_input_lock);
        return -1;
    }
    probe_required = env_is_one("DFU_INPUT_OBSERVATION_PROBE");
    automated_input.probe_armed = !probe_required || automated_probe_arm_latched;
    source = dfu_automated_input_source_name();
    if ((automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY ||
         automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME ||
         automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE7_CHARACTER ||
         automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE9_MANUAL ||
         automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE12_MANUAL ||
         automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE25_RACE_HANDOFF) &&
        strcmp(source, "uinput") != 0) {
        if (automated_input.profile ==
            DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY)
            automated_emit("source=invalid phase5-play-requires=uinput");
        else if (automated_input.profile ==
                 DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME)
            automated_emit("source=invalid phase6-new-game-requires=uinput");
        else if (automated_input.profile ==
                 DFU_AUTOMATED_INPUT_PROFILE_PHASE9_MANUAL)
            automated_emit("source=invalid phase9-manual-requires=uinput");
        else if (automated_input.profile ==
                 DFU_AUTOMATED_INPUT_PROFILE_PHASE12_MANUAL)
            automated_emit("source=invalid phase12-manual-requires=uinput");
        else if (automated_input.profile ==
                 DFU_AUTOMATED_INPUT_PROFILE_PHASE25_RACE_HANDOFF)
            automated_emit(
                "source=invalid phase25-race-handoff-requires=uinput");
        else
            automated_emit("source=invalid phase7-character-requires=uinput");
        pthread_mutex_unlock(&automated_input_lock);
        return -1;
    }
    if (phase12_manual_profile_locked() &&
        (phase12_milestone_open_locked() != 0 ||
         (phase12_trace_requested() &&
          !phase12_receipt_path_valid(
              getenv("DFU_PHASE12_TRACE_RECEIPT"))))) {
        automated_emit("phase12-preparation=failed receipt-path");
        phase12_milestone_close_locked();
        pthread_mutex_unlock(&automated_input_lock);
        return -1;
    }
    if (strcmp(source, "uinput") == 0) {
        automated_input.scripted = 0;
        (void)snprintf(automated_input.source, sizeof(automated_input.source),
                       "uinput");
        if (prepare_uinput() != 0) {
            pthread_mutex_unlock(&automated_input_lock);
            return -1;
        }
    } else if (strcmp(source, "scripted") == 0) {
        automated_input.scripted = 1;
        (void)snprintf(automated_input.source, sizeof(automated_input.source),
                       "scripted");
        automated_emit("source=scripted-ready=1 "
                       "path=dfu-input-contract-fallback");
    } else {
        char detail[128];
        (void)snprintf(detail, sizeof(detail), "source=invalid value=%s", source);
        automated_emit(detail);
        pthread_mutex_unlock(&automated_input_lock);
        return -1;
    }
    automated_input.prepared = 1;
    pthread_mutex_unlock(&automated_input_lock);
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_LEFT_ONLY)
        automated_emit("profile=left-only phases=center,left,center");
    else if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_RIGHT_ONLY)
        automated_emit("profile=right-only phases=center,right,center "
                       "right-hold-pairs=36");
    else if (automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL)
        automated_emit("profile=right-vertical phases=center,right,center,up,"
                       "center right-hold-pairs=36 vertical-hold-pairs=36 "
                       "vertical-direction=up");
    else if (automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER)
        automated_emit("profile=cursor-center phases=center,left,right,left,"
                       "up,down,center transition=managed-coordinate "
                       "target=960,720 logical=1920x1440");
    else if (automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY)
        automated_emit("profile=phase5-play phases=smooth-left,release,"
                       "home-left,home-down,release,right-to-play,release,"
                       "up-to-play,release,a-click target=900..1020,250..290 "
                       "logical=1920x1440 buttons=B-check,A-click source=uinput");
    else if (automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME)
        automated_emit(phase22_autonomous_mode_locked()
                           ? "profile=phase6-new-game phases=smooth-left,release,"
                             "home-left,home-down,release,right-to-play,release,"
                             "up-to-play,release,play-click,splash-dismiss "
                             "play-target=300..340,75..115 "
                             "phase22=stop-before-new-game diagnostic-a=vidplayer-only "
                             "buttons=A-play,A-diagnostic source=uinput"
                           : "profile=phase6-new-game phases=smooth-left,release,"
                             "home-left,home-down,release,right-to-play,release,"
                             "up-to-play,release,play-click,splash-dismiss,"
                             "home-left,home-down,"
                             "right-to-new-game,up-to-new-game,release,new-game-click "
                             "play-target=900..1020,250..290 "
                             "new-game-target=820..930,650..710 logical=1920x1440 "
                             "buttons=A-play,A-new-game source=uinput");
    else if (automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE7_CHARACTER ||
             automated_input.profile ==
                 DFU_AUTOMATED_INPUT_PROFILE_PHASE9_MANUAL)
        automated_emit(
            automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_PHASE9_MANUAL
                ? "profile=phase9-manual phases=phase6-prefix,select-race,"
                  "confirm-race,select-gender,select-class-method,"
                  "select-class,confirm-class,select-bio,close-biography,"
                  "name-random,name-ok,face-ok,bonus-stats-14,bonus-skills-18,"
                  "reflex-ok,summary-ok,game-start source=uinput"
                : "profile=phase7-character phases=phase6-prefix,select-race,"
            "confirm-race,select-gender,select-class-method,select-class,"
            "confirm-class,select-bio,close-biography,name-random,name-ok,"
            "face-ok,bonus-stats-14,bonus-skills-18,reflex-ok,summary-ok,"
            "game-start source=uinput");
    else if (automated_input.profile ==
             DFU_AUTOMATED_INPUT_PROFILE_PHASE12_MANUAL)
        automated_emit(
            "profile=phase12-manual phases=phase6-prefix,new-game-target-"
            "handoff new-game-target=820..930,650..710 logical=1920x1440 "
            "automation=stops-before-new-game-click source=uinput");
    else if (phase25_profile_locked())
        automated_emit(
            "profile=phase25-race-handoff phases=phase6-prefix,"
            "startwindow-hold-10s,new-game-target,new-game-click,"
            "CreateCharRaceSelect-manual-handoff "
            "play-target=300..340,75..115 "
            "automation=stops-at-CreateCharRaceSelect.Setup.entry "
            "source=uinput");
    else
        automated_emit("profile=full");
    return 0;
}

int dfu_automated_input_source_ready(void)
{
    int ready;

    pthread_mutex_lock(&automated_input_lock);
    ready = automated_input.requested && automated_input.prepared;
    pthread_mutex_unlock(&automated_input_lock);
    return ready;
}

const char *dfu_automated_input_linux_event_path(void)
{
    return automated_input.event_path[0] ? automated_input.event_path : NULL;
}

int dfu_automated_input_linux_node_present(void)
{
    int fd;

    if (!automated_input.event_path[0])
        return 0;
    fd = open(automated_input.event_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return 0;
    close(fd);
    return 1;
}

static void emit_phase(unsigned phase, uint64_t elapsed_ms, int complete,
                       const dfu_automated_input_vector *vector)
{
    char detail[256];
    unsigned table_phase = automated_phase_table_index_locked(phase);

    (void)snprintf(detail, sizeof(detail),
                   "source=%s phase=%u name=%s elapsed_ms=%" PRIu64
                   " lx=%d ly=%d rx=%d ry=%d complete=%d",
                   automated_input.source, phase,
                   dfu_automated_input_phase_name(table_phase), elapsed_ms,
                   (int)vector->axes[0], (int)vector->axes[1],
                   (int)vector->axes[2], (int)vector->axes[3], complete);
    automated_emit(detail);
}

static float automated_abs_float(float value)
{
    return value < 0.0f ? -value : value;
}

static int automated_axis_is_centered(float value)
{
    return automated_abs_float(value) <=
           DFU_AUTOMATED_INPUT_AXIS_CENTER_TOLERANCE;
}

static int automated_sdl_identity_matches_locked(void)
{
    return automated_input.sdl_sample_valid && automated_input.sdl_opened &&
           automated_input.sdl_sample_index == automated_input.selected_index &&
           automated_input.sdl_sample_instance ==
               automated_input.selected_instance;
}

static int automated_sample_matches_vector_locked(
    const dfu_automated_input_vector *vector)
{
    int expected_x_active;
    int expected_y_active;
    int actual_x_active;
    int actual_y_active;

    if (!vector || !automated_sdl_identity_matches_locked())
        return 0;
    expected_x_active = vector->axes[0] != 0;
    expected_y_active = vector->axes[1] != 0;
    actual_x_active = !automated_axis_is_centered(automated_input.sdl_lx);
    actual_y_active = !automated_axis_is_centered(automated_input.sdl_ly);
    if (expected_x_active != actual_x_active ||
        expected_y_active != actual_y_active)
        return 0;
    if (expected_x_active &&
        automated_abs_float(automated_input.sdl_lx) <
            DFU_AUTOMATED_INPUT_AXIS_ACTIVE_THRESHOLD)
        return 0;
    if (expected_y_active &&
        automated_abs_float(automated_input.sdl_ly) <
            DFU_AUTOMATED_INPUT_AXIS_ACTIVE_THRESHOLD)
        return 0;
    if (expected_x_active && vector->axes[0] < 0 &&
        automated_input.sdl_lx >= 0.0f)
        return 0;
    if (expected_x_active && vector->axes[0] > 0 &&
        automated_input.sdl_lx <= 0.0f)
        return 0;
    if (expected_y_active &&
        automated_abs_float(automated_input.motion_ly) <
            DFU_AUTOMATED_INPUT_AXIS_ACTIVE_THRESHOLD)
        return 0;
    if (expected_y_active && vector->axes[1] < 0 &&
        automated_input.motion_ly >= 0.0f)
        return 0;
    if (expected_y_active && vector->axes[1] > 0 &&
        automated_input.motion_ly <= 0.0f)
        return 0;
    if ((expected_x_active || expected_y_active) &&
        (!automated_input.motion_valid ||
         automated_input.motion_source != 0x01000010 ||
         automated_input.motion_device != 1 ||
         !automated_input.motion_consumed))
        return 0;
    return 1;
}

static int automated_axis_pair_matches_locked(float axis1, float axis2)
{
    dfu_automated_input_vector vector;
    unsigned table_phase;

    if (!automated_input.ready || automated_input.active_phase >=
                                      automated_input.phase_count)
        return 0;
    if (automated_phase7_profile_locked() &&
        automated_input.active_phase >=
            DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT &&
        automated_input.active_vector_valid) {
        vector = automated_input.active_vector;
    } else {
        table_phase = automated_phase_table_index_locked(
            automated_input.active_phase);
        dfu_automated_input_phase_vector(table_phase, &vector);
    }
    if (vector.axes[0] == 0 && vector.axes[1] == 0)
        return automated_axis_is_centered(axis1) &&
               automated_axis_is_centered(axis2) &&
               automated_sample_matches_vector_locked(&vector);
    if (vector.axes[0] != 0 &&
        automated_abs_float(axis1) < DFU_AUTOMATED_INPUT_AXIS_ACTIVE_THRESHOLD)
        return 0;
    if (vector.axes[1] != 0 &&
        automated_abs_float(axis2) < DFU_AUTOMATED_INPUT_AXIS_ACTIVE_THRESHOLD)
        return 0;
    /* Axis2 is inverted by the owner InputManager asset.  Its magnitude is
     * the stable contract here; the SDL/MotionEvent snapshot retains the
     * physical sign for the report. */
    if (vector.axes[0] < 0 && axis1 >= 0.0f)
        return 0;
    if (vector.axes[0] > 0 && axis1 <= 0.0f)
        return 0;
    if (vector.axes[1] < 0 && axis2 <= 0.0f)
        return 0;
    if (vector.axes[1] > 0 && axis2 >= 0.0f)
        return 0;
    return automated_sample_matches_vector_locked(&vector);
}

static int automated_baseline_pair_valid_locked(float axis1, float axis2)
{
    return automated_axis_is_centered(axis1) &&
           automated_axis_is_centered(axis2) &&
           automated_sdl_identity_matches_locked() &&
           automated_axis_is_centered(automated_input.sdl_lx) &&
           automated_axis_is_centered(automated_input.sdl_ly);
}

static void automated_reset_axis_pair_locked(void)
{
    automated_input.axis1_valid = 0;
    automated_input.axis2_valid = 0;
}

static const dfu_phase7_step *automated_phase7_step_locked(unsigned phase)
{
    if (!automated_phase7_profile_locked() ||
        phase < DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT ||
        phase >= DFU_AUTOMATED_INPUT_PHASE7_CHARACTER_PHASE_COUNT)
        return NULL;
    return &phase7_steps[phase -
                         DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT];
}

static int automated_phase7_step_target_locked(const dfu_phase7_step *step,
                                               float *min_x, float *max_x,
                                               float *min_y, float *max_y)
{
    const char *reason;

    if (!step || !min_x || !max_x || !min_y || !max_y)
        return 0;
    *min_x = step->min_x;
    *max_x = step->max_x;
    *min_y = step->min_y;
    *max_y = step->max_y;
    if (step->kind == DFU_PHASE7_STEP_NAV)
        return step->min_x >= 0.0f || step->min_y >= 0.0f;
    if (step->kind != DFU_PHASE7_STEP_BUTTON || !step->reason)
        return 0;
    reason = step->reason;
    if (strstr(reason, "race-map") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_RACE_TARGET_MAX_Y;
    } else if (strstr(reason, "race-confirm") != NULL ||
               strstr(reason, "gender-male") != NULL ||
               strstr(reason, "class-confirm") != NULL ||
               strstr(reason, "close-reputation") != NULL ||
               strstr(reason, "video-") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_MESSAGE_TARGET_MAX_Y;
    } else if (strstr(reason, "choose-predefined") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_CLASS_METHOD_TARGET_MAX_Y;
    } else if (strstr(reason, "class-list") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_CLASS_LIST_TARGET_MAX_Y;
    } else if (strstr(reason, "generate-biography") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_BIO_TARGET_MAX_Y;
    } else if (strstr(reason, "random-name") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_RANDOM_TARGET_MAX_Y;
    } else if (strstr(reason, "stats-up") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_STATS_TARGET_MAX_Y;
    } else if (strstr(reason, "skills-primary") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_PRIMARY_TARGET_MAX_Y;
    } else if (strstr(reason, "skills-major") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_MAJOR_TARGET_MAX_Y;
    } else if (strstr(reason, "skills-minor") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_MINOR_TARGET_MAX_Y;
    } else if (strstr(reason, "name-ok") != NULL ||
               strstr(reason, "face-ok") != NULL ||
               strstr(reason, "stats-ok") != NULL ||
               strstr(reason, "skills-ok") != NULL ||
               strstr(reason, "reflex-ok") != NULL ||
               strstr(reason, "summary-ok") != NULL) {
        *min_x = DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_X;
        *max_x = DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_X;
        *min_y = DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MIN_Y;
        *max_y = DFU_AUTOMATED_INPUT_PHASE7_OK_TARGET_MAX_Y;
    } else {
        return 0;
    }
    return 1;
}

static int automated_phase7_button_target_locked(const dfu_phase7_step *step,
                                                 float *min_x, float *max_x,
                                                 float *min_y, float *max_y)
{
    float width;
    float height;
    float inset_x;
    float inset_y;

    if (!step || step->kind != DFU_PHASE7_STEP_BUTTON ||
        !automated_phase7_step_target_locked(step, min_x, max_x, min_y,
                                             max_y))
        return 0;

    /* A target rectangle is a control's usable region, not a request to
     * click its first observed edge.  Aim at a safe interior so a narrow
     * hitbox cannot be lost to one-frame cursor quantization. */
    width = *max_x - *min_x;
    height = *max_y - *min_y;
    inset_x = width * 0.25f;
    inset_y = height * 0.25f;
    if (inset_x < 1.0f)
        inset_x = 1.0f;
    if (inset_y < 1.0f)
        inset_y = 1.0f;
    if (inset_x * 2.0f >= width)
        inset_x = width * 0.25f;
    if (inset_y * 2.0f >= height)
        inset_y = height * 0.25f;
    *min_x += inset_x;
    *max_x -= inset_x;
    *min_y += inset_y;
    *max_y -= inset_y;
    return *min_x <= *max_x && *min_y <= *max_y;
}

static int automated_phase7_vector_equal(
    const dfu_automated_input_vector *left,
    const dfu_automated_input_vector *right)
{
    return left && right &&
           memcmp(left->axes, right->axes, sizeof(left->axes)) == 0;
}

static int automated_phase7_refresh_vector_locked(void)
{
    const dfu_phase7_step *step;
    dfu_automated_input_vector next = { { 0, 0, 0, 0, 0, 0 } };
    float min_x;
    float max_x;
    float min_y;
    float max_y;
    int has_target;

    if (!automated_phase7_profile_locked() ||
        automated_input.active_phase <
            DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT)
        return 0;
    step = automated_phase7_step_locked(automated_input.active_phase);
    if (!step)
        return 0;
    if (automated_input.active_phase ==
            DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT &&
        !automated_input.phase7_race_navigation_enabled) {
        has_target = 0;
    } else if (automated_input.phase7_fresh_cursor_pending &&
               automated_input.cursor_draw_generation <=
                   automated_input.phase_cursor_generation) {
        has_target = 0;
    } else {
        if (automated_input.phase7_fresh_cursor_pending)
            automated_input.phase7_fresh_cursor_pending = 0;
        if (step->kind == DFU_PHASE7_STEP_BUTTON)
            has_target = automated_phase7_button_target_locked(
                step, &min_x, &max_x, &min_y, &max_y);
        else
            has_target = automated_phase7_step_target_locked(
                step, &min_x, &max_x, &min_y, &max_y);
        if (has_target && automated_input.cursor_last_valid)
            (void)dfu_automated_input_target_vector(
                automated_input.cursor_last_x, automated_input.cursor_last_y,
                min_x, max_x, min_y, max_y, &next.axes[0], &next.axes[1]);
    }
    if (!automated_input.active_vector_valid ||
        !automated_phase7_vector_equal(&automated_input.active_vector, &next)) {
        automated_input.active_vector = next;
        automated_input.active_vector_valid = 1;
        if (!automated_input.scripted && emit_uinput_vector(&next) != 0)
            return -1;
        automated_emit("phase7-character=target-vector-updated");
    }
    return 0;
}

static int automated_phase7_button_ready_locked(const dfu_phase7_step *step)
{
    float min_x;
    float max_x;
    float min_y;
    float max_y;

    if (!automated_phase7_button_target_locked(step, &min_x, &max_x, &min_y,
                                               &max_y))
        return 1;
    if (!automated_input.cursor_last_valid ||
        automated_input.cursor_draw_generation <=
            automated_input.phase_cursor_generation)
        return 0;
    return automated_phase7_target_contains(
        automated_input.cursor_last_x, automated_input.cursor_last_y, min_x,
        max_x, min_y, max_y);
}

static int automated_phase7_emit_button_locked(const dfu_phase7_step *step,
                                               uint64_t now_ns)
{
    if (!step || step->kind != DFU_PHASE7_STEP_BUTTON)
        return -1;
    if (emit_phase5_button(0u, 1) != 0)
        return -1;
    automated_input.phase7_button_down_emitted = 1;
    automated_input.phase7_button_up_emitted = 0;
    automated_input.phase7_button_down_ns = now_ns;
    automated_input.phase7_button_waiting_for_target = 0;
    automated_emit("phase7-character=button-down button=A");
    return 0;
}

static const char *automated_phase7_gate_name(unsigned gate)
{
    switch (gate) {
    case DFU_PHASE7_GATE_RACE_SETUP:
        return "race-setup";
    case DFU_PHASE7_GATE_RACE_MESSAGE:
        return "race-message";
    case DFU_PHASE7_GATE_GENDER_SETUP:
        return "gender-setup";
    case DFU_PHASE7_GATE_CHOOSE_CLASS_SETUP:
        return "choose-class-setup";
    case DFU_PHASE7_GATE_CLASS_SETUP:
        return "class-setup";
    case DFU_PHASE7_GATE_CLASS_MESSAGE:
        return "class-message";
    case DFU_PHASE7_GATE_CHOOSE_BIO_SETUP:
        return "choose-bio-setup";
    case DFU_PHASE7_GATE_REPUTATION_MESSAGE:
        return "reputation-message";
    case DFU_PHASE7_GATE_NAME_SETUP:
        return "name-setup";
    case DFU_PHASE7_GATE_FACE_SETUP:
        return "face-setup";
    case DFU_PHASE7_GATE_STATS_SETUP:
        return "stats-setup";
    case DFU_PHASE7_GATE_SKILLS_SETUP:
        return "skills-setup";
    case DFU_PHASE7_GATE_REFLEX_SETUP:
        return "reflex-setup";
    case DFU_PHASE7_GATE_SUMMARY_SETUP:
        return "summary-setup";
    case DFU_PHASE7_GATE_VIDEO_OR_GAME:
        return "video-or-game";
    case DFU_PHASE7_GATE_START_NEW_CHARACTER:
        return "start-new-character";
    default:
        return "none";
    }
}

static int automated_phase7_gate_satisfied_locked(unsigned gate)
{
    switch (gate) {
    case DFU_PHASE7_GATE_RACE_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_RACE) != 0u;
    case DFU_PHASE7_GATE_RACE_MESSAGE:
        return automated_input.phase7_message_box_setup_count >= 1u;
    case DFU_PHASE7_GATE_GENDER_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_GENDER) != 0u;
    case DFU_PHASE7_GATE_CHOOSE_CLASS_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_CHOOSE_CLASS) != 0u;
    case DFU_PHASE7_GATE_CLASS_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_CLASS) != 0u;
    case DFU_PHASE7_GATE_CLASS_MESSAGE:
        return automated_input.phase7_message_box_setup_count >= 3u;
    case DFU_PHASE7_GATE_CHOOSE_BIO_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_CHOOSE_BIO) != 0u;
    case DFU_PHASE7_GATE_REPUTATION_MESSAGE:
        return automated_input.phase7_message_box_setup_count >= 4u;
    case DFU_PHASE7_GATE_NAME_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_NAME) != 0u;
    case DFU_PHASE7_GATE_FACE_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_FACE) != 0u;
    case DFU_PHASE7_GATE_STATS_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_STATS) != 0u;
    case DFU_PHASE7_GATE_SKILLS_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_SKILLS) != 0u;
    case DFU_PHASE7_GATE_REFLEX_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_REFLEX) != 0u;
    case DFU_PHASE7_GATE_SUMMARY_SETUP:
        return (automated_input.phase7_setup_return_mask &
                DFU_PHASE7_SETUP_SUMMARY) != 0u;
    case DFU_PHASE7_GATE_VIDEO_OR_GAME:
        return automated_input.phase7_start_new_character_seen ||
               automated_input.phase7_factory_return_count >= 4u;
    case DFU_PHASE7_GATE_START_NEW_CHARACTER:
        return automated_input.phase7_start_new_character_seen;
    default:
        return 1;
    }
}

static int automated_activate_phase_locked(unsigned phase, uint64_t now_ns)
{
    dfu_automated_input_vector vector;
    uint64_t elapsed_ms = 0;
    unsigned table_phase;
    unsigned previous_phase = automated_input.active_phase;
    const dfu_phase7_step *previous_step = NULL;
    const dfu_phase7_step *character_step = NULL;
    int baseline_copied = 0;
    int vector_already_emitted = 0;

    if (phase >= automated_input.phase_count)
        return -1;
    if (automated_phase7_profile_locked() &&
        previous_phase >= DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT)
        previous_step = automated_phase7_step_locked(previous_phase);
    automated_input.active_phase = phase;
    automated_input.phase_pairs = 0;
    automated_input.phase_start_ns = now_ns;
    automated_input.last_phase = phase;
    automated_input.complete = 0;
    /* The observation probe intentionally suppresses duplicate managed-state
     * records.  If the neutral phase leaves the cursor state unchanged, no
     * callback may arrive while active_phase == 0.  Carry the last valid
     * neutral state forward when entering the baseline/right boundary so the
     * positive-displacement gate is tied to the actual cursor, not to probe
     * record frequency. */
    if (automated_cursor_profile_locked() &&
        !automated_input.cursor_baseline_valid &&
        automated_input.cursor_last_valid && (phase == 0u || phase == 1u)) {
        automated_input.cursor_baseline_valid = 1;
        automated_input.cursor_baseline_x = automated_input.cursor_last_x;
        automated_input.cursor_baseline_y = automated_input.cursor_last_y;
        baseline_copied = 1;
    }
    if (automated_cursor_profile_locked() && (phase == 0u || phase == 1u)) {
        char baseline_detail[192];

        if (baseline_copied) {
            (void)snprintf(baseline_detail, sizeof(baseline_detail),
                           "cursor-baseline=valid phase=%u source=post-start-"
                           "observation x=%.3f y=%.3f",
                           phase, automated_input.cursor_baseline_x,
                           automated_input.cursor_baseline_y);
        } else {
            (void)snprintf(baseline_detail, sizeof(baseline_detail),
                           "cursor-baseline=invalid phase=%u reason=no-"
                           "post-start-observation",
                           phase);
        }
        automated_emit(baseline_detail);
    }
    if (automated_input.profile ==
            DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL && phase == 2u)
        automated_emit("right-released=1 phase=2 neutral-axis-phase");
    table_phase = automated_phase_table_index_locked(phase);
    if (automated_input.profile ==
            DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL &&
        phase == 3u && automated_input.cursor_last_valid) {
        automated_input.cursor_vertical_baseline_y =
            automated_input.cursor_last_y;
    }
    dfu_automated_input_phase_vector(table_phase, &vector);
    /* The New Game row is a narrow target in the original 1920x1440
     * coordinate space. On some R36S frame timings the normal vertical
     * vector advances from just below the row to just above it between
     * managed cursor observations. Keep the previously-qualified 
     * prefix unchanged, but use a slower authentic axis value for the
     * approach so the real cursor observation can enter the row. */
    if ((automated_phase7_profile_locked() ||
         phase12_manual_profile_locked() || phase25_profile_locked()) &&
        phase == 14u) {
        vector.axes[1] = -16384;
        automated_emit(
            phase12_manual_profile_locked()
                ? "phase12-manual-prefix-vector=new-game-up-slow axis=-16384"
                : phase25_profile_locked()
                      ? "phase25-new-game-vector=new-game-up-slow axis=-16384"
                      : "phase7-character-prefix-vector=new-game-up-slow "
                        "axis=-16384");
    }
    automated_input.active_vector_valid = 0;
    automated_input.phase7_button_waiting_for_target = 0;
    automated_input.phase_cursor_generation =
        automated_input.cursor_draw_generation;
    automated_input.phase7_fresh_cursor_pending = 0;
    if (automated_phase7_profile_locked() && phase >=
                                               DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT) {
        character_step = automated_phase7_step_locked(phase);
        if (phase == DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT)
            automated_input.phase7_race_navigation_enabled =
                automated_phase7_gate_satisfied_locked(
                    DFU_PHASE7_GATE_RACE_SETUP);
        if (character_step && character_step->kind == DFU_PHASE7_STEP_NAV)
            automated_input.phase7_fresh_cursor_pending =
                phase == DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT ||
                (previous_step && previous_step->kind == DFU_PHASE7_STEP_WAIT);
        if (character_step && character_step->kind == DFU_PHASE7_STEP_BUTTON) {
            float min_x;
            float max_x;
            float min_y;
            float max_y;

            if (automated_phase7_step_target_locked(
                    character_step, &min_x, &max_x, &min_y, &max_y))
                automated_input.phase7_button_waiting_for_target = 1;
            else if (automated_phase7_emit_button_locked(character_step,
                                                         now_ns) != 0)
                return -1;
        }
        if (automated_phase7_refresh_vector_locked() != 0)
            return -1;
        vector = automated_input.active_vector;
        vector_already_emitted = 1;
    }
    if (!automated_input.scripted && !vector_already_emitted &&
        emit_uinput_vector(&vector) != 0)
        return -1;
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY) {
        if (phase == 0u) {
            automated_emit("cursor-smoothness=started direction=left "
                           "hold_ms=3000 target_gate=disabled");
        } else if (phase == 1u) {
            if (emit_phase5_button(1u, 1) != 0)
                return -1;
            automated_input.play_b_down_emitted = 1;
            automated_input.play_b_up_emitted = 0;
            automated_input.play_button_down_ns = now_ns;
            automated_emit("cursor-smoothness=released button=B-check=started");
        } else if (phase == 9u) {
            if (emit_phase5_button(0u, 1) != 0)
                return -1;
            automated_input.play_a_down_emitted = 1;
            automated_input.play_a_up_emitted = 0;
            automated_input.play_button_down_ns = now_ns;
            automated_emit("play-button=A-down=emitted target=900..1020,250..290");
        }
    } else if (automated_title_route_profile_locked() && phase < 17u) {
        if (phase == 0u) {
            automated_emit(automated_phase7_profile_locked()
                               ? "phase7-character=cursor-smoothness-started "
                                 "direction=left hold_ms=3000"
                               : "phase6-new-game=cursor-smoothness-started "
                                 "direction=left hold_ms=3000");
        } else if (phase == 9u) {
            if (emit_phase5_button(0u, 1) != 0)
                return -1;
            automated_input.phase6_play_a_down_emitted = 1;
            automated_input.phase6_play_a_up_emitted = 0;
            automated_input.phase6_button_down_ns = now_ns;
            automated_emit(
                automated_phase7_profile_locked()
                    ? "phase7-character=play-button=A-down=emitted "
                      "target=900..1020,250..290"
                    : phase25_profile_locked()
                          ? "phase25-play-button=A-down=emitted "
                            "target=300..340,75..115"
                          : phase22_autonomous_mode_locked()
                                ? "phase6-play-button=A-down=emitted "
                                  "target=300..340,75..115"
                                : "phase6-play-button=A-down=emitted "
                                  "target=900..1020,250..290");
        } else if (phase == 16u) {
            if (emit_phase5_button(0u, 1) != 0)
                return -1;
            automated_input.phase6_new_game_a_down_emitted = 1;
            automated_input.phase6_new_game_a_up_emitted = 0;
            automated_input.phase6_button_down_ns = now_ns;
            if (phase25_profile_locked()) {
                phase25_emit_target_bounds();
                automated_emit(
                    "phase25-new-game-button=A-down=emitted "
                    "target=derived-from-owner-rect");
            } else {
                automated_emit(
                    automated_phase7_profile_locked()
                        ? "phase7-character=new-game-button=A-down="
                          "emitted target=820..930,650..710"
                        : "phase6-new-game-button=A-down=emitted "
                          "target=820..930,650..710");
            }
        }
    } else if (automated_phase7_profile_locked() && phase <
                                               DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT) {
        /* The character route's post-prefix button edges are emitted only
         * after target validation above. */
    }
    emit_phase(phase, elapsed_ms, 0, &vector);
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_RIGHT_ONLY) {
        if (phase == 0u)
            automated_request_frame_proof("cursor-before-right");
        else if (phase == 1u)
            automated_request_frame_proof("cursor-right-start");
        else if (phase == 2u)
            automated_request_frame_proof("cursor-neutral-after");
    } else if (automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL) {
        if (phase == 0u)
            automated_request_frame_proof("cursor-before-right");
        else if (phase == 1u)
            automated_request_frame_proof("cursor-right-start");
        else if (phase == 2u)
            automated_request_frame_proof("cursor-neutral-interior");
        else if (phase == 3u)
            automated_request_frame_proof("cursor-vertical-start");
        else if (phase == 4u)
            automated_request_frame_proof("cursor-neutral-after");
    } else if (automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER) {
        if (phase == 0u)
            automated_request_frame_proof("cursor-center-baseline");
        else if (phase == 6u)
            automated_request_frame_proof("cursor-center-after");
    } else if (automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY) {
        if (phase == 0u)
            automated_emit("smoothness-phase=active");
        else if (phase == 9u)
            automated_emit("play-phase=button-edge-active");
    } else if (automated_input.profile ==
               DFU_AUTOMATED_INPUT_PROFILE_PHASE6_NEW_GAME) {
        if (phase == 9u)
            automated_emit("phase6-new-game=play-button-edge-active");
        else if (phase == 16u)
            automated_emit("phase6-new-game=button-edge-active");
    } else if (automated_phase7_profile_locked() && phase >= 17u) {
        const dfu_phase7_step *step = automated_phase7_step_locked(phase);

        if (step && step->kind == DFU_PHASE7_STEP_WAIT) {
            char wait_detail[192];

            (void)snprintf(wait_detail, sizeof(wait_detail),
                           "phase7-character=wait phase=%u name=%s gate=%s",
                           phase, step->name,
                           automated_phase7_gate_name(step->gate));
            automated_emit(wait_detail);
            if (step->gate == DFU_PHASE7_GATE_RACE_SETUP ||
                step->gate == DFU_PHASE7_GATE_RACE_MESSAGE)
                automated_request_frame_proof("phase7-race-barrier");
            else if (step->gate == DFU_PHASE7_GATE_SUMMARY_SETUP)
                automated_request_frame_proof("phase7-summary-barrier");
        } else if (step && step->kind == DFU_PHASE7_STEP_BUTTON) {
            char button_detail[192];

            (void)snprintf(button_detail, sizeof(button_detail),
                           "phase7-character=button-edge-active phase=%u "
                           "reason=%s", phase, step->reason);
            automated_emit(button_detail);
        }
    }
    automated_input.emitted_phase = phase;
    return 0;
}

static void automated_reset_runtime_locked(void)
{
    int fd = automated_input.fd;

    memset(&automated_input, 0, sizeof(automated_input));
    automated_input.fd = fd;
    automated_input.last_phase = UINT_MAX;
    automated_input.emitted_phase = UINT_MAX;
    automated_input.active_phase = UINT_MAX;
    automated_input.selected_index = -1;
    automated_input.selected_instance = -1;
}

int dfu_automated_input_start(uint64_t now_ns)
{
    dfu_automated_input_vector vector;
    char detail[256];

    if (!automated_input.requested)
        return 0;
    if (!automated_input.prepared || automated_input.started)
        return automated_input.prepared ? 0 : -1;
    dfu_automated_input_phase11_reset();
    pthread_mutex_lock(&automated_input_lock);
    phase10_trace_close_locked();
    phase10_trace_next_sequence = 0;
    phase10_trace_count = 0;
    phase10_trace_armed = 0;
    memset(phase10_trace_ring, 0, sizeof(phase10_trace_ring));
    phase13_episode = DFU_PHASE13_EPISODE_CONTROL;
    automated_input.started = 1;
    automated_input.start_ns = now_ns;
    automated_input.readiness_deadline_ns =
        now_ns + DFU_AUTOMATED_INPUT_READINESS_TIMEOUT_NS;
    automated_input.ready = 0;
    automated_input.complete = 0;
    automated_input.active_phase = UINT_MAX;
    automated_input.baseline_pairs = 0;
    automated_input.phase_pairs = 0;
    /* Do not inherit cursor state from a previous automated session.  The
     * observation hooks refresh cursor_last_* on every valid state read even
     * when their diagnostic records are deduplicated.  If no post-start state
     * is observed, the right/vertical gate remains fail-closed. */
    automated_input.cursor_baseline_valid = 0;
    automated_input.cursor_right_displaced = 0;
    automated_input.cursor_right_interior = 0;
    automated_input.cursor_vertical_displaced = 0;
    automated_input.cursor_vertical_interior = 0;
    automated_input.cursor_last_valid = 0;
    automated_input.cursor_center_target_requested = 0;
    automated_input.cursor_baseline_x = 0.0f;
    automated_input.cursor_baseline_y = 0.0f;
    automated_input.cursor_last_x = 0.0f;
    automated_input.cursor_last_y = 0.0f;
    automated_input.cursor_vertical_baseline_y = 0.0f;
    automated_input.cursor_draw_generation = 0;
    automated_input.phase_cursor_generation = 0;
    automated_input.active_vector_valid = 0;
    automated_input.phase7_button_waiting_for_target = 0;
    automated_input.phase7_race_navigation_enabled = 0;
    automated_input.phase7_fresh_cursor_pending = 0;
    automated_reset_axis_pair_locked();
    automated_input.last_phase = UINT_MAX;
    automated_input.emitted_phase = UINT_MAX;
    dfu_automated_input_phase_vector(0, &vector);
    if (!automated_input.scripted && emit_uinput_vector(&vector) != 0)
        automated_emit("source=uinput phase=0 write=failed");
    if (phase24_capture_enabled_locked() &&
        !automated_input.phase24_initial_capture_requested) {
        automated_input.phase24_initial_capture_requested = 1;
        automated_request_frame_proof("phase24-initial-options-play");
    }
    if (phase25_capture_enabled_locked() &&
        !automated_input.phase25_initial_capture_requested) {
        automated_input.phase25_initial_capture_requested = 1;
        automated_request_frame_proof("phase25-initial-options-play");
    }
    (void)snprintf(detail, sizeof(detail),
                   "state=armed trigger=first-authentic-present "
                   "probe_armed=%d sdl_opened=%d baseline_required=%u "
                   "readiness_timeout_ms=%u",
                   automated_input.probe_armed, automated_input.sdl_opened,
                   DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS,
                   (unsigned)(DFU_AUTOMATED_INPUT_READINESS_TIMEOUT_NS /
                              UINT64_C(1000000)));
    pthread_mutex_unlock(&automated_input_lock);
    automated_emit(detail);
    return 0;
}

static int automated_release_uinput_locked(void)
{
    static const unsigned buttons[] = {
        BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR,
        BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR,
    };
    dfu_automated_input_vector neutral = { { 0, 0, 0, 0, 0, 0 } };
    int result = 0;

    if (automated_input.fd < 0)
        return 0;
    if (emit_uinput_vector(&neutral) != 0)
        result = -1;
    for (unsigned index = 0; index < sizeof(buttons) / sizeof(buttons[0]);
         ++index) {
        if (emit_uinput_button(buttons[index], 0) != 0)
            result = -1;
    }
    if (ioctl(automated_input.fd, UI_DEV_DESTROY) < 0)
        result = -1;
    close(automated_input.fd);
    automated_input.fd = -1;
    return result;
}

int dfu_automated_input_manual_mode_active(void)
{
    int active;

    pthread_mutex_lock(&automated_input_lock);
    active = automated_input.manual_mode_active;
    pthread_mutex_unlock(&automated_input_lock);
    return active;
}

int dfu_automated_input_manual_handoff_pending(void)
{
    int pending;

    pthread_mutex_lock(&automated_input_lock);
    pending = automated_input.manual_handoff_pending;
    pthread_mutex_unlock(&automated_input_lock);
    return pending;
}

int dfu_automated_input_finish_manual_handoff(void)
{
    int release_result;
    int should_emit;
    int phase12_handoff;

    pthread_mutex_lock(&automated_input_lock);
    if (!automated_input.requested ||
        !automated_input.manual_handoff_pending) {
        pthread_mutex_unlock(&automated_input_lock);
        return -1;
    }
    release_result = automated_release_uinput_locked();
    phase12_handoff = phase12_manual_profile_locked();
    automated_input.manual_handoff_pending = 0;
    automated_input.manual_mode_active = 1;
    phase13_episode = DFU_PHASE13_EPISODE_CONTROL;
    automated_input.complete = 1;
    automated_input.phase_start_ns = 0;
    automated_input.phase7_button_waiting_for_target = 0;
    automated_input.phase7_race_navigation_enabled = 0;
    automated_input.active_vector_valid = 1;
    memset(&automated_input.active_vector, 0,
           sizeof(automated_input.active_vector));
    should_emit = 1;
    pthread_mutex_unlock(&automated_input_lock);
    if (should_emit) {
        automated_emit(phase12_handoff
                           ? "manual-race-barrier=ACTIVE window=NewGameTarget "
                             "synthetic=NEUTRAL uinput=destroyed physical-only=1"
                           : "manual-race-barrier=ACTIVE window=CreateCharRaceSelect "
                             "synthetic=NEUTRAL uinput=destroyed physical-only=1");
        if (phase12_handoff)
            automated_emit(
                "phase12-manual-handoff=ACTIVE boundary=NewGame-target "
                "physical-only=1");
        dfu_automated_input_trace_event(
            "DFU", "manual-barrier",
            phase12_handoff
                ? "state=ACTIVE window=NewGameTarget physical=required "
                  "synthetic=uinput-destroyed"
                : "state=ACTIVE window=CreateCharRaceSelect physical=required "
                  "synthetic=uinput-destroyed");
        if (release_result != 0)
            automated_emit("manual-race-handoff=release-warning");
    }
    return 0;
}

int dfu_automated_input_poll(uint64_t now_ns,
                             dfu_automated_input_vector *vector,
                             unsigned *phase,
                             int *complete)
{
    int scripted_changed = 0;
    dfu_automated_input_vector selected_vector;
    char detail[256] = { 0 };
    int emit_timeout = 0;
    int scripted;
    int phase25_capture_requested = 0;

    if (!automated_input.requested || !automated_input.started)
        return 0;
    dfu_automated_input_phase_vector(0, &selected_vector);
    pthread_mutex_lock(&automated_input_lock);
    if (phase25_profile_locked()) {
        phase25_request_hold_capture_locked(now_ns);
        if (phase25_consume_capture_request_locked()) {
            ++automated_input.phase25_manual_capture_sequence;
            phase25_capture_requested = 1;
            automated_request_frame_proof("phase25-manual-capture");
        }
    }
    if (automated_input.manual_handoff_pending ||
        automated_input.manual_mode_active) {
        memset(&selected_vector, 0, sizeof(selected_vector));
        if (phase25_capture_requested) {
            char capture_detail[160];

            (void)snprintf(
                capture_detail, sizeof(capture_detail),
                "phase25-manual-capture=requested sequence=%u "
                "input=disabled",
                automated_input.phase25_manual_capture_sequence);
            automated_emit(capture_detail);
        }
        goto publish;
    }
    if (phase24_capture_enabled_locked() && phase22_autonomous_mode_locked() &&
        phase24_black_capture_ready_locked() &&
        !automated_input.phase24_black_capture_requested) {
        automated_input.phase24_black_capture_requested = 1;
        automated_request_frame_proof("phase24-black-vidplayer");
    }
    if (phase25_capture_enabled_locked() &&
        phase25_black_capture_ready_locked() &&
        !automated_input.phase25_black_capture_requested) {
        automated_input.phase25_black_capture_requested = 1;
        automated_request_frame_proof("phase25-black-vidplayer");
    }
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY &&
        automated_input.play_button_down_ns != 0u &&
        now_ns >= automated_input.play_button_down_ns +
                       DFU_AUTOMATED_INPUT_PHASE5_BUTTON_HOLD_NS) {
        if (automated_input.active_phase == 1u &&
            automated_input.play_b_down_emitted &&
            !automated_input.play_b_up_emitted) {
            if (emit_phase5_button(1u, 0) != 0) {
                (void)snprintf(detail, sizeof(detail),
                               "phase5-play=button-up-failed button=B");
                emit_timeout = 1;
                goto publish;
            }
            automated_input.play_b_up_emitted = 1;
            automated_input.play_button_down_ns = 0;
            automated_emit("button-chain=B-up-released safe-root-options-check=1");
        } else if (automated_input.active_phase == 9u &&
                   automated_input.play_a_down_emitted &&
                   !automated_input.play_a_up_emitted) {
            if (emit_phase5_button(0u, 0) != 0) {
                (void)snprintf(detail, sizeof(detail),
                               "phase5-play=button-up-failed button=A");
                emit_timeout = 1;
                goto publish;
            }
            automated_input.play_a_up_emitted = 1;
            automated_input.play_button_down_ns = 0;
            automated_emit("button-chain=A-up-released play-click-edge=complete");
        }
    } else if (automated_title_route_profile_locked() &&
               automated_input.phase6_button_down_ns != 0u &&
               now_ns >= automated_input.phase6_button_down_ns +
                              DFU_AUTOMATED_INPUT_PHASE6_BUTTON_HOLD_NS) {
        if (automated_input.active_phase == 9u &&
            automated_input.phase6_play_a_down_emitted &&
            !automated_input.phase6_play_a_up_emitted) {
            if (emit_phase5_button(0u, 0) != 0) {
                (void)snprintf(detail, sizeof(detail),
                               "phase6-new-game=button-up-failed "
                               "button=A route=play");
                emit_timeout = 1;
                goto publish;
            }
            automated_input.phase6_play_a_up_emitted = 1;
            automated_input.phase6_button_down_ns = 0;
            if (phase24_capture_enabled_locked() &&
                !automated_input.phase24_play_capture_requested) {
                automated_input.phase24_play_capture_requested = 1;
                automated_request_frame_proof("phase24-after-play-accepted");
            }
            if (phase25_capture_enabled_locked() &&
                !automated_input.phase25_play_capture_requested) {
                automated_input.phase25_play_capture_requested = 1;
                automated_request_frame_proof("phase25-after-play-accepted");
            }
            automated_emit("phase6-button-chain=A-up-released "
                           "play-click-edge=complete");
        } else if (automated_input.active_phase == 16u &&
                   automated_input.phase6_new_game_a_down_emitted &&
                   !automated_input.phase6_new_game_a_up_emitted) {
            if (emit_phase5_button(0u, 0) != 0) {
                (void)snprintf(detail, sizeof(detail),
                               "phase6-new-game=button-up-failed "
                               "button=A route=new-game");
                emit_timeout = 1;
                goto publish;
            }
            automated_input.phase6_new_game_a_up_emitted = 1;
            automated_input.phase6_button_down_ns = 0;
            automated_emit("phase6-button-chain=A-up-released "
                           "new-game-click-edge=complete");
        } else if (automated_input.active_phase == 10u &&
                   automated_input.phase6_splash_dismiss_a_down_emitted &&
                   !automated_input.phase6_splash_dismiss_a_up_emitted) {
            if (emit_phase5_button(0u, 0) != 0) {
                (void)snprintf(detail, sizeof(detail),
                               "phase6-new-game=button-up-failed "
                               "button=A route=splash-dismiss");
                emit_timeout = 1;
                goto publish;
            }
            automated_input.phase6_splash_dismiss_a_up_emitted = 1;
            automated_input.phase6_button_down_ns = 0;
            if (phase24_capture_enabled_locked() &&
                !automated_input.phase24_diagnostic_capture_requested) {
                automated_input.phase24_diagnostic_capture_requested = 1;
                automated_request_frame_proof("phase24-after-diagnostic-a");
            }
            if (phase25_capture_enabled_locked() &&
                !automated_input.phase25_diagnostic_capture_requested) {
                automated_input.phase25_diagnostic_capture_requested = 1;
                automated_request_frame_proof("phase25-after-diagnostic-a");
            }
            automated_emit(
                phase25_profile_locked()
                    ? "phase25-button-chain=A-up-released "
                      "vidplayer-dismiss-edge=complete"
                    : phase22_autonomous_mode_locked()
                          ? "phase22-button-chain=A-up-released "
                            "vidplayer-dismiss-edge=complete"
                          : "phase6-button-chain=A-up-released "
                            "splash-dismiss-edge=complete");
        }
    }
    if (automated_phase7_profile_locked() &&
        automated_input.phase7_button_down_ns != 0u &&
        now_ns >= automated_input.phase7_button_down_ns +
                       DFU_AUTOMATED_INPUT_PHASE7_BUTTON_HOLD_NS &&
        automated_input.active_phase >= 17u) {
        if (automated_input.phase7_button_down_emitted &&
            !automated_input.phase7_button_up_emitted) {
            if (emit_phase5_button(0u, 0) != 0) {
                (void)snprintf(detail, sizeof(detail),
                               "phase7-character=button-up-failed "
                               "button=A phase=%u",
                               automated_input.active_phase);
                emit_timeout = 1;
                goto publish;
            }
            automated_input.phase7_button_up_emitted = 1;
            automated_input.phase7_button_down_ns = 0;
            automated_emit("phase7-character=button-up button=A");
        }
    }
    if (automated_phase7_profile_locked() &&
        automated_input.active_phase >=
            DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT) {
        const dfu_phase7_step *step =
            automated_phase7_step_locked(automated_input.active_phase);

        if (automated_phase7_refresh_vector_locked() != 0) {
            (void)snprintf(detail, sizeof(detail),
                           "phase7-character=target-vector-write-failed");
            emit_timeout = 1;
            goto publish;
        }
        if (automated_input.phase7_button_waiting_for_target &&
            step && step->kind == DFU_PHASE7_STEP_BUTTON &&
            automated_phase7_button_ready_locked(step)) {
            if (automated_phase7_emit_button_locked(step, now_ns) != 0) {
                (void)snprintf(detail, sizeof(detail),
                               "phase7-character=button-down-failed "
                               "reason=target-ready");
                emit_timeout = 1;
                goto publish;
            }
        }
    }
    if (automated_input.complete) {
        unsigned selected_phase =
            automated_input.active_phase < automated_input.phase_count
                ? automated_input.active_phase
                : automated_input.phase_count - 1u;
        if (automated_phase7_profile_locked() && selected_phase >=
                                                   DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT &&
            automated_input.active_vector_valid)
            selected_vector = automated_input.active_vector;
        else
            dfu_automated_input_phase_vector(
                automated_phase_table_index_locked(selected_phase),
                &selected_vector);
        goto publish;
    }
    if (!automated_input.ready) {
        if (automated_input.probe_armed && automated_input.sdl_opened &&
            automated_input.baseline_pairs >=
                DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS) {
            automated_input.ready = 1;
            if (automated_activate_phase_locked(0, now_ns) != 0) {
                emit_timeout = 1;
                goto publish;
            }
            scripted_changed = 1;
            automated_emit("readiness=ready baseline_pairs=3 "
                           "trigger=axis1-axis2-neutral");
        } else {
            if (automated_input.readiness_deadline_ns != 0 &&
                now_ns >= automated_input.readiness_deadline_ns) {
                (void)snprintf(
                    detail, sizeof(detail),
                    "state=timeout kind=readiness probe_armed=%d "
                    "sdl_opened=%d baseline_pairs=%u required=%u",
                    automated_input.probe_armed, automated_input.sdl_opened,
                    automated_input.baseline_pairs,
                    DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS);
                emit_timeout = 1;
            }
            dfu_automated_input_phase_vector(0, &selected_vector);
            goto publish;
        }
    } else if (automated_input.profile ==
                   DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY &&
               automated_input.active_phase == 0u &&
               automated_input.phase_start_ns != 0u &&
               now_ns >= automated_input.phase_start_ns +
                              DFU_AUTOMATED_INPUT_PHASE5_SMOOTHNESS_HOLD_NS) {
        if (automated_activate_phase_locked(1u, now_ns) != 0) {
            emit_timeout = 1;
            goto publish;
        }
        scripted_changed = 1;
    } else if (automated_input.profile ==
                   DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY &&
               automated_input.active_phase == 9u &&
               automated_input.play_a_up_emitted &&
               automated_input.phase_pairs >=
                   DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS) {
        automated_input.complete = 1;
        dfu_automated_input_phase_vector(
            automated_phase_table_index_locked(9u), &selected_vector);
        automated_emit("phase5-play=complete A-down-up-observed "
                       "setup-transition-pending=1");
        emit_phase(9u, 0, 1, &selected_vector);
        goto publish;
    } else if (automated_title_route_profile_locked() &&
               automated_input.active_phase == 10u &&
               automated_input.phase6_splash_factory_return_seen &&
               !automated_input.phase6_title_setup_seen &&
               !automated_input.phase6_splash_dismiss_a_down_emitted &&
               automated_input.phase6_button_down_ns == 0u &&
               (!phase22_autonomous_mode_locked() ||
                phase22_diagnostic_gate_ready_locked()) &&
               (!phase25_profile_locked() ||
                phase25_diagnostic_gate_ready_locked())) {
        if (emit_phase5_button(0u, 1) != 0) {
            (void)snprintf(detail, sizeof(detail),
                           "phase6-new-game=button-down-failed "
                           "button=A route=splash-dismiss");
            emit_timeout = 1;
            goto publish;
        }
        automated_input.phase6_splash_dismiss_a_down_emitted = 1;
        automated_input.phase6_splash_dismiss_a_up_emitted = 0;
        automated_input.phase6_button_down_ns = now_ns;
        automated_emit(
            phase25_profile_locked()
                ? "phase25-diagnostic-vidplayer-dismiss-button="
                  "A-down=emitted reason=VidPlayer.EndOnAnyKey "
                  "evidence=UIWindowFactory.GetInstanceWithArgs.return"
                : phase22_autonomous_mode_locked()
                      ? "phase22-diagnostic-vidplayer-dismiss-button="
                        "A-down=emitted reason=VidPlayer.EndOnAnyKey "
                        "evidence=UIWindowFactory.GetInstanceWithArgs.return"
                      : "phase6-splash-dismiss-button=A-down=emitted "
                        "reason=VidPlayer.EndOnAnyKey");
    } else if (automated_title_route_profile_locked() &&
               automated_input.active_phase == 0u &&
               automated_input.phase_start_ns != 0u &&
               now_ns >= automated_input.phase_start_ns +
                              DFU_AUTOMATED_INPUT_PHASE6_SMOOTHNESS_HOLD_NS) {
        if (automated_activate_phase_locked(1u, now_ns) != 0) {
            emit_timeout = 1;
            goto publish;
        }
        scripted_changed = 1;
    } else if (automated_title_route_profile_locked() &&
               automated_input.active_phase == 9u &&
               automated_input.phase6_play_a_up_emitted &&
               automated_input.phase_pairs >=
                   DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS) {
        if (automated_activate_phase_locked(10u, now_ns) != 0) {
            emit_timeout = 1;
            goto publish;
        }
        scripted_changed = 1;
        automated_emit(automated_phase7_profile_locked()
                           ? "phase7-character=play-click-complete "
                             "title-window-gate-pending=1"
                           : "phase6-new-game=play-click-complete "
                             "title-window-gate-pending=1");
    } else if (phase25_profile_locked() &&
               automated_input.active_phase == 10u &&
               automated_input.phase6_title_setup_seen &&
               automated_input.phase_pairs >=
                   DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS &&
               automated_input.phase25_start_window_ns != 0u &&
               now_ns >= automated_input.phase25_start_window_ns +
                              DFU_PHASE25_START_WINDOW_HOLD_NS &&
               phase25_new_game_gate_ready_locked()) {
        if (automated_activate_phase_locked(11u, now_ns) != 0) {
            emit_timeout = 1;
            goto publish;
        }
        scripted_changed = 1;
        automated_emit("phase25=startwindow-hold=complete hold_ms=10000 "
                       "new-game-gate=ready route=new-game");
    } else if (phase22_autonomous_mode_locked() &&
               automated_input.active_phase == 10u &&
               automated_input.phase6_title_setup_seen &&
               automated_input.phase_pairs >=
                   DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS) {
        automated_input.complete = 1;
        dfu_automated_input_phase_vector(
            automated_phase_table_index_locked(10u), &selected_vector);
        automated_emit("phase22=complete start-window-visible=1 "
                       "no-further-input=1 terminal=1");
        emit_phase(10u, 0, 1, &selected_vector);
        goto publish;
    } else if (automated_title_route_profile_locked() &&
               automated_input.active_phase == 10u &&
               automated_input.phase6_title_setup_seen &&
               automated_input.phase_pairs >=
                   DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS &&
               !(phase25_profile_locked() &&
                 (automated_input.phase25_start_window_ns == 0u ||
                  now_ns < automated_input.phase25_start_window_ns +
                                 DFU_PHASE25_START_WINDOW_HOLD_NS ||
                  !phase25_new_game_gate_ready_locked()))) {
        if (automated_activate_phase_locked(11u, now_ns) != 0) {
            emit_timeout = 1;
            goto publish;
        }
        scripted_changed = 1;
            automated_emit(automated_phase7_profile_locked()
                               ? "phase7-character=title-window-ready "
                                 "route=new-game"
                               : phase25_profile_locked()
                                     ? "phase25=startwindow-hold=complete "
                                       "route=new-game"
                               : "phase6-new-game=title-window-ready "
                                 "route=new-game");
    } else if (automated_title_route_profile_locked() &&
               automated_input.active_phase == 16u &&
               automated_input.phase6_new_game_a_up_emitted &&
               automated_input.phase_pairs >=
                   DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS) {
        if (automated_phase7_profile_locked()) {
            if (automated_activate_phase_locked(17u, now_ns) != 0) {
                emit_timeout = 1;
                goto publish;
            }
            scripted_changed = 1;
            automated_emit("phase7-character=prefix-complete "
                           "next=race-selection");
        } else {
            automated_input.complete = 1;
            dfu_automated_input_phase_vector(
                automated_phase_table_index_locked(16u), &selected_vector);
            automated_emit(
                phase25_profile_locked()
                    ? "phase25=new-game-click=complete "
                      "wizard-setup-transition-pending=1 "
                      "first-blocker=SelectRace "
                      "automation=stopped-at-CreateCharRaceSelect.Setup.entry"
                    : "phase6-new-game=complete A-down-up-observed "
                      "wizard-setup-transition-pending=1 "
                      "first-blocker=SelectRace");
            emit_phase(16u, 0, 1, &selected_vector);
            goto publish;
        }
    } else if (automated_phase7_profile_locked() &&
               automated_input.active_phase >= 17u &&
               automated_input.active_phase <
                   DFU_AUTOMATED_INPUT_PHASE7_CHARACTER_PHASE_COUNT) {
        const dfu_phase7_step *step =
            automated_phase7_step_locked(automated_input.active_phase);

        if (automated_input.active_phase ==
                DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT &&
            !automated_input.phase7_race_navigation_enabled &&
            automated_phase7_gate_satisfied_locked(
                DFU_PHASE7_GATE_RACE_SETUP) &&
            automated_input.phase_pairs >=
                DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS) {
            automated_input.phase7_race_navigation_enabled = 1;
            automated_input.phase_pairs = 0;
            automated_input.phase_start_ns = now_ns;
            automated_input.phase_cursor_generation =
                automated_input.cursor_draw_generation;
            automated_input.phase7_fresh_cursor_pending = 1;
            if (automated_phase7_refresh_vector_locked() != 0) {
                (void)snprintf(detail, sizeof(detail),
                               "phase7-character=race-target-vector-failed");
                emit_timeout = 1;
                goto publish;
            }
            scripted_changed = 1;
            automated_emit("phase7-character=race-window-gate=active");
        } else if (step && step->kind == DFU_PHASE7_STEP_WAIT &&
            automated_phase7_gate_satisfied_locked(step->gate) &&
            automated_input.phase_pairs >=
                DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS) {
            if (automated_input.active_phase + 1u >=
                automated_input.phase_count) {
                /* StartNewCharacter sets complete from the managed probe
                 * callback.  A terminal wait never fabricates completion. */
            } else if (automated_activate_phase_locked(
                           automated_input.active_phase + 1u, now_ns) != 0) {
                emit_timeout = 1;
                goto publish;
            } else {
                scripted_changed = 1;
                automated_emit("phase7-character=gate-satisfied "
                               "next-phase=advanced");
            }
        } else if (step && step->kind == DFU_PHASE7_STEP_BUTTON &&
                   automated_input.phase7_button_up_emitted &&
                   automated_input.phase_pairs >=
                       DFU_AUTOMATED_INPUT_REQUIRED_AXIS_PAIRS) {
            if (automated_activate_phase_locked(
                    automated_input.active_phase + 1u, now_ns) != 0) {
                emit_timeout = 1;
                goto publish;
            }
            scripted_changed = 1;
            automated_emit("phase7-character=button-edge-complete "
                           "next-phase=advanced");
        }
    } else if (automated_input.phase_pairs >=
               automated_phase_required_pairs_locked(
                       automated_input.active_phase) &&
               !(automated_title_route_profile_locked() &&
                 automated_input.active_phase == 10u &&
                 (!automated_input.phase6_title_setup_seen ||
                  (phase25_profile_locked() &&
                   (automated_input.phase25_start_window_ns == 0u ||
                    now_ns < automated_input.phase25_start_window_ns +
                                   DFU_PHASE25_START_WINDOW_HOLD_NS ||
                    !phase25_new_game_gate_ready_locked())))) &&
               !(automated_title_route_profile_locked() &&
                 automated_input.active_phase == 9u &&
                 automated_input.phase6_play_a_down_emitted &&
                 !automated_input.phase6_play_a_up_emitted)) {
        if (automated_input.active_phase + 1u >= automated_input.phase_count) {
            automated_input.complete = 1;
            dfu_automated_input_phase_vector(
                automated_phase_table_index_locked(
                    automated_input.phase_count - 1u),
                &selected_vector);
            if (automated_input.profile ==
                DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL)
                automated_emit("final-neutral=1 phase=4 axis1-axis2-centered");
            else if (automated_input.profile ==
                     DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER)
                automated_emit("final-neutral=1 phase=6 cursor-target=960,720");
            emit_phase(automated_input.phase_count - 1u, 0, 1,
                       &selected_vector);
            goto publish;
        }
        if (automated_input.profile ==
                DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL &&
            automated_input.active_phase == 2u &&
            (!automated_input.cursor_right_displaced ||
             !automated_input.cursor_right_interior)) {
            automated_input.complete = 1;
            dfu_automated_input_phase_vector(
                automated_phase_table_index_locked(2u), &selected_vector);
            automated_emit(
                "cursor-gate=right-failed vertical-skipped displaced-or-"
                "interior=0");
            emit_phase(2u, 0, 1, &selected_vector);
            goto publish;
        }
        if (automated_input.profile ==
                DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL &&
            automated_input.active_phase == 3u &&
            (!automated_input.cursor_vertical_displaced ||
             !automated_input.cursor_vertical_interior)) {
            automated_input.complete = 1;
            dfu_automated_input_phase_vector(
                automated_phase_table_index_locked(3u), &selected_vector);
            automated_emit(
                "cursor-gate=vertical-failed displaced-or-interior=0");
            emit_phase(3u, 0, 1, &selected_vector);
            goto publish;
        }
        if (automated_activate_phase_locked(automated_input.active_phase + 1u,
                                            now_ns) != 0) {
            emit_timeout = 1;
            goto publish;
        }
        scripted_changed = 1;
    }
    if (automated_input.ready && automated_input.phase_start_ns != 0 &&
        now_ns >= automated_input.phase_start_ns &&
        now_ns - automated_input.phase_start_ns >=
            ((automated_title_route_profile_locked() &&
              automated_input.active_phase == 10u &&
              phase25_profile_locked())
                 ? DFU_PHASE25_TITLE_GATE_TIMEOUT_NS
                 : (automated_title_route_profile_locked() &&
                    automated_input.active_phase == 10u &&
                    !automated_input.phase6_title_setup_seen)
                       ? DFU_AUTOMATED_INPUT_PHASE6_TITLE_GATE_TIMEOUT_NS
                 : (automated_phase7_profile_locked() &&
                    automated_input.active_phase >= 17u
                        ? DFU_AUTOMATED_INPUT_PHASE7_GATE_TIMEOUT_NS
                        : DFU_AUTOMATED_INPUT_PHASE_TIMEOUT_NS))) {
        (void)snprintf(detail, sizeof(detail),
                       "state=timeout kind=phase phase=%u name=%s "
                       "pairs=%u required=%u",
                       automated_input.active_phase,
                       dfu_automated_input_phase_name(
                           automated_phase_table_index_locked(
                               automated_input.active_phase)),
                       automated_input.phase_pairs,
                       automated_phase_required_pairs_locked(
                           automated_input.active_phase));
        emit_timeout = 1;
    }
    if (automated_phase7_profile_locked() &&
        automated_input.active_phase >=
            DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT &&
        automated_input.active_vector_valid)
        selected_vector = automated_input.active_vector;
    else
        dfu_automated_input_phase_vector(
            automated_phase_table_index_locked(
                automated_input.active_phase < automated_input.phase_count
                    ? automated_input.active_phase
                    : 0u),
            &selected_vector);

publish:
    if (vector)
        *vector = selected_vector;
    if (phase)
        *phase = automated_input.active_phase < automated_input.phase_count
                     ? automated_input.active_phase
                     : 0u;
    if (complete)
        *complete = automated_input.complete;
    scripted = automated_input.scripted;
    pthread_mutex_unlock(&automated_input_lock);
    if (emit_timeout) {
        if (detail[0] != '\0')
            automated_emit(detail);
        return -1;
    }
    return scripted && scripted_changed ? 1 : 0;
}

void dfu_automated_input_notify_probe_armed(void)
{
    int emit = 0;

    pthread_mutex_lock(&automated_input_lock);
    automated_probe_arm_latched = 1;
    if (automated_input.requested) {
        automated_input.probe_armed = 1;
        emit = 1;
    }
    pthread_mutex_unlock(&automated_input_lock);
    if (emit)
        automated_emit("sync=probe-armed");
}

void dfu_automated_input_notify_sdl_open(int index, int instance,
                                         const char *name, const char *path)
{
    char detail[384];

    if (!dfu_automated_input_requested())
        return;
    pthread_mutex_lock(&automated_input_lock);
    automated_input.sdl_opened = 1;
    automated_input.selected_index = index;
    automated_input.selected_instance = instance;
    (void)snprintf(automated_input.selected_name,
                   sizeof(automated_input.selected_name), "%s",
                   name && *name ? name : "unknown");
    (void)snprintf(automated_input.selected_path,
                   sizeof(automated_input.selected_path), "%s",
                   path && *path ? path : "unknown");
    (void)snprintf(detail, sizeof(detail),
                   "sync=sdl-opened index=%d instance=%d name=%.90s "
                   "path=%.240s",
                   index, instance, automated_input.selected_name,
                   automated_input.selected_path);
    pthread_mutex_unlock(&automated_input_lock);
    automated_emit(detail);
    {
        char trace_fields[224];

        (void)snprintf(trace_fields, sizeof(trace_fields),
                       "index=%d instance=%d name=%.90s source=%s",
                       index, instance, name && *name ? name : "unknown",
                       dfu_automated_input_manual_mode_active() ? "physical"
                                                               : "nonphysical");
        dfu_automated_input_trace_event("SDL", "device-open", trace_fields);
    }
}

void dfu_automated_input_note_sdl_sample(uint64_t timestamp_ns,
                                         uint64_t poll_sequence,
                                         int raw_lx, int raw_ly,
                                         float lx, float ly,
                                         int index, int instance)
{
    if (!dfu_automated_input_requested())
        return;
    pthread_mutex_lock(&automated_input_lock);
    automated_input.sdl_sample_valid = 1;
    automated_input.sdl_sample_ns = timestamp_ns;
    automated_input.sdl_poll_sequence = poll_sequence;
    automated_input.sdl_sample_index = index;
    automated_input.sdl_sample_instance = instance;
    automated_input.sdl_raw_lx = raw_lx;
    automated_input.sdl_raw_ly = raw_ly;
    automated_input.sdl_lx = lx;
    automated_input.sdl_ly = ly;
    pthread_mutex_unlock(&automated_input_lock);
}

void dfu_automated_input_note_motion(uint64_t timestamp_ns,
                                     uint64_t event_sequence,
                                     int64_t event_time_ms,
                                     int64_t down_time_ms,
                                     int source, int device,
                                     float lx, float ly, int consumed)
{
    if (!dfu_automated_input_requested())
        return;
    pthread_mutex_lock(&automated_input_lock);
    automated_input.motion_valid = 1;
    automated_input.motion_ns = timestamp_ns;
    automated_input.motion_sequence = event_sequence;
    automated_input.motion_event_time_ms = event_time_ms;
    automated_input.motion_down_time_ms = down_time_ms;
    automated_input.motion_source = source;
    automated_input.motion_device = device;
    automated_input.motion_lx = lx;
    automated_input.motion_ly = ly;
    automated_input.motion_consumed = consumed != 0;
    pthread_mutex_unlock(&automated_input_lock);
    {
        char trace_fields[224];

        (void)snprintf(trace_fields, sizeof(trace_fields),
                       "event_sequence=%" PRIu64 " source=0x%x device=%d "
                       "lx=%.3f ly=%.3f consumed=%d event_time=%" PRId64
                       " down_time=%" PRId64,
                       event_sequence, source, device, (double)lx, (double)ly,
                       consumed != 0, event_time_ms, down_time_ms);
        dfu_automated_input_trace_event("ANDROID", "MotionEvent",
                                        trace_fields);
    }
}

void dfu_automated_input_note_axis_sample(int axis_index, float value,
                                          uint32_t occurrence,
                                          uint64_t frame, uint64_t pump,
                                          uint64_t timestamp_ns)
{
    float axis1;
    float axis2;
    int pair_complete = 0;
    int valid = 0;
    unsigned phase = 0;
    unsigned baseline_pairs = 0;
    unsigned phase_pairs = 0;
    uint64_t pair_number = 0;
    char detail[1200] = { 0 };

    if (!dfu_automated_input_requested() || axis_index < 0 || axis_index > 1)
        return;
    pthread_mutex_lock(&automated_input_lock);
    if (!automated_input.started)
        goto done;
    if (!automated_input.axis_key_valid ||
        automated_input.axis_key_frame != frame ||
        automated_input.axis_key_pump != pump) {
        automated_input.axis_key_valid = 1;
        automated_input.axis_key_frame = frame;
        automated_input.axis_key_pump = pump;
        automated_reset_axis_pair_locked();
    }
    if (axis_index == 0) {
        automated_input.axis1 = value;
        automated_input.axis1_valid = 1;
    } else {
        automated_input.axis2 = value;
        automated_input.axis2_valid = 1;
    }
    if (!automated_input.axis1_valid || !automated_input.axis2_valid)
        goto done;
    axis1 = automated_input.axis1;
    axis2 = automated_input.axis2;
    automated_reset_axis_pair_locked();
    pair_complete = 1;
    if (!automated_input.ready)
        valid = automated_baseline_pair_valid_locked(axis1, axis2);
    else
        valid = automated_axis_pair_matches_locked(axis1, axis2);
    if (valid) {
        if (!automated_input.ready)
            ++automated_input.baseline_pairs;
        else if (automated_input.phase_pairs < UINT_MAX)
            ++automated_input.phase_pairs;
    }
    phase = automated_input.active_phase < automated_input.phase_count
                ? automated_input.active_phase
                : UINT_MAX;
    baseline_pairs = automated_input.baseline_pairs;
    phase_pairs = automated_input.phase_pairs;
    pair_number = ++automated_input.correlation_count;
    if (pair_number <= DFU_AUTOMATED_INPUT_MAX_CORRELATIONS) {
        (void)snprintf(
            detail, sizeof(detail),
            "phase=%s phase_index=%u timestamp_ns=%" PRIu64
            " pair=%" PRIu64 " frame=%" PRIu64 " pump=%" PRIu64
            " occurrence=%" PRIu32 " axis1=%.6f axis2=%.6f valid=%d"
            " baseline_pairs=%u phase_pairs=%u"
            " sdl_index=%d sdl_instance=%d sdl_poll=%" PRIu64
            " sdl_timestamp_ns=%" PRIu64 " sdl_raw_lx=%d sdl_raw_ly=%d"
            " sdl_lx=%.6f sdl_ly=%.6f"
            " motion_seq=%" PRIu64 " motion_timestamp_ns=%" PRIu64
            " motion_source=0x%x motion_device=%d motion_lx=%.6f"
            " motion_ly=%.6f motion_consumed=%d",
            phase == UINT_MAX ? "readiness" :
                dfu_automated_input_phase_name(
                    automated_phase_table_index_locked(phase)),
            phase, timestamp_ns, pair_number, frame, pump, occurrence,
            (double)axis1, (double)axis2, valid, baseline_pairs, phase_pairs,
            automated_input.sdl_sample_index,
            automated_input.sdl_sample_instance,
            automated_input.sdl_poll_sequence, automated_input.sdl_sample_ns,
            automated_input.sdl_raw_lx, automated_input.sdl_raw_ly,
            (double)automated_input.sdl_lx, (double)automated_input.sdl_ly,
            automated_input.motion_sequence, automated_input.motion_ns,
            automated_input.motion_source, automated_input.motion_device,
            (double)automated_input.motion_lx,
            (double)automated_input.motion_ly,
            automated_input.motion_consumed);
    }
done:
    pthread_mutex_unlock(&automated_input_lock);
    if (pair_complete && detail[0] != '\0')
        automated_emit(detail);
}

static int automated_cursor_rect_interior(float y, float rect_y, float rect_h)
{
    const float epsilon = 0.5f;
    float observed_height = rect_y + y;

    /* Derive the logical surface height from the owner cursor/rectangle pair
     * rather than from the physical framebuffer.  A rectangle is fully
     * interior when its top is non-negative and its bottom stays within that
     * observed logical surface. */
    return rect_h > 0.0f && rect_y >= -epsilon &&
           observed_height > 0.0f &&
           rect_y + rect_h <= observed_height + epsilon;
}

static int automated_cursor_center_transition_locked(float x, float y,
                                                     float rect_y,
                                                     float rect_h,
                                                     int draw_branch)
{
    unsigned next_phase = UINT_MAX;
    const char *transition = NULL;

    if (automated_input.profile !=
            DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER ||
        !automated_input.ready ||
        automated_input.active_phase >=
            DFU_AUTOMATED_INPUT_CURSOR_CENTER_PHASE_COUNT)
        return 0;
    /* On the initial setup/menu state Unity can expose a valid cursor state
     * while usingControllerCursor is still false.  The first non-neutral
     * vector must therefore be released before the original draw branch is
     * active; otherwise the closed-loop qualification waits forever for a
     * cursor transition that requires the very input it has not released. */
    if (automated_input.active_phase != 0u && !draw_branch)
        return 0;
    switch (automated_input.active_phase) {
    case 0u:
        /* The first post-readiness managed state is the edge baseline. */
        next_phase = 1u;
        transition = "baseline-observed";
        break;
    case 1u:
        if (x <= 1.0f) {
            next_phase = 2u;
            transition = "left-edge";
        }
        break;
    case 2u:
        if (x >= DFU_AUTOMATED_INPUT_CURSOR_LOGICAL_WIDTH - 1.0f) {
            next_phase = 3u;
            transition = "right-edge";
        }
        break;
    case 3u:
        if (x <= 960.0f + DFU_AUTOMATED_INPUT_CURSOR_CENTER_TOLERANCE) {
            next_phase = 4u;
            transition = "horizontal-center";
        }
        break;
    case 4u:
        if (y >= DFU_AUTOMATED_INPUT_CURSOR_LOGICAL_HEIGHT - 1.0f &&
            automated_cursor_rect_interior(y, rect_y, rect_h)) {
            next_phase = 5u;
            transition = "vertical-edge";
        }
        break;
    case 5u:
        if (x >= 960.0f - DFU_AUTOMATED_INPUT_CURSOR_CENTER_TOLERANCE &&
            x <= 960.0f + DFU_AUTOMATED_INPUT_CURSOR_CENTER_TOLERANCE &&
            y >= 720.0f - DFU_AUTOMATED_INPUT_CURSOR_CENTER_TOLERANCE &&
            y <= 720.0f + DFU_AUTOMATED_INPUT_CURSOR_CENTER_TOLERANCE &&
            automated_cursor_rect_interior(y, rect_y, rect_h)) {
            if (!automated_input.cursor_center_target_requested) {
                automated_input.cursor_center_target_requested = 1;
                automated_request_frame_proof("cursor-center-target");
            }
            next_phase = 6u;
            transition = "target-center";
        }
        break;
    default:
        break;
    }
    if (next_phase == UINT_MAX)
        return 0;
    {
        char detail[256];
        uint64_t now_ns = automated_monotonic_nanos();

        (void)snprintf(detail, sizeof(detail),
                       "cursor-center-transition=%s from=%u to=%u "
                       "x=%.3f y=%.3f rect_y=%.3f rect_h=%.3f",
                       transition ? transition : "unknown",
                       automated_input.active_phase, next_phase, x, y,
                       rect_y, rect_h);
        if (automated_activate_phase_locked(next_phase, now_ns) != 0)
            return -1;
        automated_emit(detail);
    }
    return 1;
}

static int automated_phase5_play_cursor_transition_locked(float x, float y,
                                                          int draw_branch)
{
    unsigned next_phase = UINT_MAX;
    const char *transition = NULL;

    if (automated_input.profile != DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY ||
        !automated_input.ready || !draw_branch)
        return 0;
    switch (automated_input.active_phase) {
    case 2u:
        if (x <= 0.5f) {
            next_phase = 3u;
            transition = "home-left";
        }
        break;
    case 3u:
        if (y <= 0.5f) {
            next_phase = 4u;
            transition = "home-down";
        }
        break;
    case 5u:
        if (x >= DFU_AUTOMATED_INPUT_PHASE5_TARGET_MIN_X &&
            x <= DFU_AUTOMATED_INPUT_PHASE5_TARGET_MAX_X) {
            next_phase = 6u;
            transition = "play-x-target";
        }
        break;
    case 7u:
        if (x >= DFU_AUTOMATED_INPUT_PHASE5_TARGET_MIN_X &&
            x <= DFU_AUTOMATED_INPUT_PHASE5_TARGET_MAX_X &&
            y >= DFU_AUTOMATED_INPUT_PHASE5_TARGET_MIN_Y &&
            y <= DFU_AUTOMATED_INPUT_PHASE5_TARGET_MAX_Y) {
            next_phase = 8u;
            transition = "play-target";
        }
        break;
    default:
        break;
    }
    if (next_phase == UINT_MAX)
        return 0;
    {
        char detail[256];
        uint64_t now_ns = automated_monotonic_nanos();

        (void)snprintf(detail, sizeof(detail),
                       "phase5-play-transition=%s from=%u to=%u "
                       "cursor=%.3f,%.3f target=900..1020,250..290",
                       transition ? transition : "unknown",
                       automated_input.active_phase, next_phase, x, y);
        if (automated_activate_phase_locked(next_phase, now_ns) != 0)
            return -1;
        automated_emit(detail);
    }
    return 1;
}

static int automated_phase6_new_game_cursor_transition_locked(float x, float y,
                                                              int draw_branch)
{
    unsigned next_phase = UINT_MAX;
    const char *transition = NULL;
    const float play_target_min_x = (phase22_autonomous_mode_locked() ||
                                     phase25_profile_locked())
                                        ? DFU_PHASE22_PLAY_TARGET_MIN_X
                                        : DFU_AUTOMATED_INPUT_PHASE5_TARGET_MIN_X;
    const float play_target_max_x = (phase22_autonomous_mode_locked() ||
                                     phase25_profile_locked())
                                        ? DFU_PHASE22_PLAY_TARGET_MAX_X
                                        : DFU_AUTOMATED_INPUT_PHASE5_TARGET_MAX_X;
    const float play_target_min_y = (phase22_autonomous_mode_locked() ||
                                     phase25_profile_locked())
                                        ? DFU_PHASE22_PLAY_TARGET_MIN_Y
                                        : DFU_AUTOMATED_INPUT_PHASE5_TARGET_MIN_Y;
    const float play_target_max_y = (phase22_autonomous_mode_locked() ||
                                     phase25_profile_locked())
                                        ? DFU_PHASE22_PLAY_TARGET_MAX_Y
                                        : DFU_AUTOMATED_INPUT_PHASE5_TARGET_MAX_Y;

    if (!automated_title_route_profile_locked() || !automated_input.ready ||
        !draw_branch || automated_input.manual_handoff_pending ||
        automated_input.manual_mode_active ||
        (automated_phase7_profile_locked() &&
         automated_input.active_phase >=
             DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT))
        return 0;
    switch (automated_input.active_phase) {
    case 2u:
        if (x <= 0.5f) {
            next_phase = 3u;
            transition = "home-left";
        }
        break;
    case 3u:
        if (y <= 0.5f) {
            next_phase = 4u;
            transition = "home-down";
        }
        break;
    case 5u:
        if (x >= play_target_min_x && x <= play_target_max_x) {
            next_phase = 6u;
            transition = "play-x-target";
        }
        break;
    case 7u:
        if (x >= play_target_min_x && x <= play_target_max_x &&
            y >= play_target_min_y && y <= play_target_max_y) {
            next_phase = 8u;
            transition = "play-target";
        }
        break;
    case 11u:
        if (x <= 0.5f) {
            next_phase = 12u;
            transition = "new-game-home-left";
        }
        break;
    case 12u:
        if (y <= 0.5f) {
            next_phase = 13u;
            transition = "new-game-home-down";
        }
        break;
    case 13u:
        if (phase25_profile_locked()) {
            float min_x;
            float max_x;

            phase25_new_game_target_bounds(&min_x, &max_x, NULL, NULL);
            if (x >= min_x && x <= max_x) {
                next_phase = 14u;
                transition = "new-game-x-target-derived";
            }
        } else if (x >= DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MIN_X &&
                   x <= DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MAX_X) {
            next_phase = 14u;
            transition = "new-game-x-target";
        }
        break;
    case 14u:
        if ((phase25_profile_locked() &&
             phase25_new_game_target_contains(x, y)) ||
            (!phase25_profile_locked() &&
             x >= DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MIN_X &&
             x <= DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MAX_X &&
             y >= DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MIN_Y &&
             y <= DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_TARGET_MAX_Y)) {
            if (phase12_manual_profile_locked()) {
                /* The earlier revision deliberately reaches the New Game target but
                 * never emits its A edge. The next graphics poll performs
                 * the authenticated neutralize/destroy/reopen handoff. */
                automated_input.manual_handoff_pending = 1;
                automated_input.complete = 1;
                automated_input.phase_start_ns = 0;
                automated_input.active_vector_valid = 1;
                memset(&automated_input.active_vector, 0,
                       sizeof(automated_input.active_vector));
                automated_emit(
                    "phase12-manual-handoff=REQUESTED boundary=NewGame-"
                    "target automation=stopped-before-new-game-click");
                return 1;
            }
            next_phase = 15u;
            transition = "new-game-target";
        }
        break;
    default:
        break;
    }
    if (next_phase == UINT_MAX)
        return 0;
    {
        char detail[320];
        uint64_t now_ns = automated_monotonic_nanos();
        const char *play_target = (phase22_autonomous_mode_locked() ||
                                   phase25_profile_locked())
                                      ? "play-target=300..340,75..115"
                                      : "play-target=900..1020,250..290";

        (void)snprintf(
            detail, sizeof(detail),
            phase25_profile_locked()
                ? "phase25-new-game-transition=%s from=%u to=%u "
                  "cursor=%.3f,%.3f %s "
                  "new-game-target=derived owner=72,99,147,15 root=640x480"
                : automated_phase7_profile_locked()
                ? "phase7-character-prefix-transition=%s from=%u to=%u "
                  "cursor=%.3f,%.3f %s "
                  "new-game-target=820..930,650..710"
                : "phase6-new-game-transition=%s from=%u to=%u "
                  "cursor=%.3f,%.3f %s "
                  "new-game-target=820..930,650..710",
            transition ? transition : "unknown", automated_input.active_phase,
            next_phase, x, y, play_target);
        if (automated_activate_phase_locked(next_phase, now_ns) != 0)
            return -1;
        automated_emit(detail);
    }
    return 1;
}

static int automated_phase7_cursor_transition_locked(float x, float y,
                                                     int draw_branch)
{
    const dfu_phase7_step *step;
    unsigned next_phase;

    if (!automated_phase7_profile_locked() || !automated_input.ready ||
        !draw_branch)
        return 0;
    if (automated_input.active_phase ==
            DFU_AUTOMATED_INPUT_PHASE6_NEW_GAME_PHASE_COUNT &&
        !automated_input.phase7_race_navigation_enabled)
        return 0;
    if (automated_input.phase7_fresh_cursor_pending ||
        automated_input.cursor_draw_generation <=
            automated_input.phase_cursor_generation)
        return 0;
    step = automated_phase7_step_locked(automated_input.active_phase);
    if (!step || step->kind != DFU_PHASE7_STEP_NAV)
        return 0;
    if (step->min_x >= 0.0f &&
        (x < step->min_x || x > step->max_x))
        return 0;
    if (step->min_y >= 0.0f &&
        (y < step->min_y || y > step->max_y))
        return 0;
    next_phase = automated_input.active_phase + 1u;
    if (next_phase >= automated_input.phase_count)
        return -1;
    {
        char detail[320];
        uint64_t now_ns = automated_monotonic_nanos();

        (void)snprintf(detail, sizeof(detail),
                       "phase7-character-transition=%s from=%u to=%u "
                       "cursor=%.3f,%.3f", step->name,
                       automated_input.active_phase, next_phase, x, y);
        if (automated_activate_phase_locked(next_phase, now_ns) != 0)
            return -1;
        automated_emit(detail);
    }
    return 1;
}

static uint32_t automated_phase7_setup_bit(const char *name)
{
    if (strcmp(name, "CreateCharRaceSelect.Setup") == 0)
        return DFU_PHASE7_SETUP_RACE;
    if (strcmp(name, "CreateCharGenderSelect.Setup") == 0)
        return DFU_PHASE7_SETUP_GENDER;
    if (strcmp(name, "CreateCharChooseClassGen.Setup") == 0)
        return DFU_PHASE7_SETUP_CHOOSE_CLASS;
    if (strcmp(name, "CreateCharClassSelect.Setup") == 0)
        return DFU_PHASE7_SETUP_CLASS;
    if (strcmp(name, "CreateCharChooseBio.Setup") == 0)
        return DFU_PHASE7_SETUP_CHOOSE_BIO;
    if (strcmp(name, "CreateCharNameSelect.Setup") == 0)
        return DFU_PHASE7_SETUP_NAME;
    if (strcmp(name, "CreateCharFaceSelect.Setup") == 0)
        return DFU_PHASE7_SETUP_FACE;
    if (strcmp(name, "CreateCharAddBonusStats.Setup") == 0)
        return DFU_PHASE7_SETUP_STATS;
    if (strcmp(name, "CreateCharAddBonusSkills.Setup") == 0)
        return DFU_PHASE7_SETUP_SKILLS;
    if (strcmp(name, "CreateCharReflexSelect.Setup") == 0)
        return DFU_PHASE7_SETUP_REFLEX;
    if (strcmp(name, "CreateCharSummary.Setup") == 0)
        return DFU_PHASE7_SETUP_SUMMARY;
    return 0u;
}

void dfu_automated_input_note_managed_probe_event(const char *name,
                                                  int is_return)
{
    int phase6_emit = 0;
    int phase7_emit = 0;
    int manual_handoff_emit = 0;
    int phase13_race_transition = 0;
    int phase25_race_transition = 0;
    float trace_cursor_x = 0.0f;
    float trace_cursor_y = 0.0f;
    uint32_t phase7_bit = 0u;
    uint32_t phase7_mask = 0u;
    unsigned phase7_count = 0u;

    if (!name || !dfu_automated_input_requested())
        return;
    pthread_mutex_lock(&automated_input_lock);
    if (phase13_trace_enabled_locked() &&
        ((is_return && strcmp(name, "CreateCharRaceSelect.Setup") == 0) ||
         (phase25_profile_locked() && !is_return &&
          strcmp(name, "CreateCharRaceSelect.Setup") == 0)) &&
        phase13_episode != DFU_PHASE13_EPISODE_RACE) {
        phase13_episode = DFU_PHASE13_EPISODE_RACE;
        phase13_race_transition = 1;
        phase25_race_transition = phase25_profile_locked() && !is_return;
    }
    if (automated_title_route_profile_locked()) {
        if (strcmp(name, "UIWindowFactory.GetInstanceWithArgs") == 0 &&
            is_return && automated_input.phase6_init_game_seen &&
            automated_input.active_phase == 10u &&
            !automated_input.phase6_splash_factory_return_seen) {
            automated_input.phase6_splash_factory_return_seen = 1;
            phase6_emit = 3;
        } else if (strcmp(name, "DaggerfallUI.InitGame") == 0 && !is_return) {
            automated_input.phase6_init_game_seen = 1;
        } else if (strcmp(name, "DaggerfallStartWindow.Setup") == 0 &&
                   !is_return &&
                   !automated_input.phase6_title_setup_entry_seen) {
            automated_input.phase6_title_setup_entry_seen = 1;
            phase6_emit = 1;
        } else if (is_return &&
                   strcmp(name, "DaggerfallStartWindow.Setup") == 0 &&
                   automated_input.phase6_title_setup_entry_seen &&
                   !automated_input.phase6_title_setup_seen) {
            automated_input.phase6_title_setup_seen = 1;
            if (phase25_profile_locked() &&
                automated_input.phase25_start_window_ns == 0u)
                automated_input.phase25_start_window_ns =
                    automated_monotonic_nanos();
            phase6_emit = 2;
        }
    }
    if (phase25_profile_locked() &&
        !is_return && strcmp(name, "CreateCharRaceSelect.Setup") == 0 &&
        !automated_input.manual_handoff_pending &&
        !automated_input.manual_mode_active) {
        /* Stop at entry: CreateCharRaceSelect.Setup is the authentic handoff
         * boundary.  No race-map, stick, A/B, Morrowind, or confirmation
         * automation is enabled by this profile. */
        phase10_trace_armed = 1;
        automated_input.manual_handoff_pending = 1;
        automated_input.complete = 1;
        automated_input.phase_start_ns = 0;
        automated_input.phase7_button_waiting_for_target = 0;
        automated_input.phase7_race_navigation_enabled = 0;
        manual_handoff_emit = 2;
    }
    if (automated_phase7_profile_locked()) {
        phase7_bit = automated_phase7_setup_bit(name);
        if (phase7_bit != 0u) {
            if (is_return) {
                if ((automated_input.phase7_setup_return_mask & phase7_bit) ==
                    0u) {
                    automated_input.phase7_setup_return_mask |= phase7_bit;
                    phase7_mask = automated_input.phase7_setup_return_mask;
                    phase7_emit = 2;
                }
            } else if ((automated_input.phase7_setup_entry_mask & phase7_bit) ==
                       0u) {
                automated_input.phase7_setup_entry_mask |= phase7_bit;
                phase7_mask = automated_input.phase7_setup_entry_mask;
                phase7_emit = 1;
            }
        } else if (strcmp(name, "DaggerfallMessageBox.Setup") == 0 &&
                   is_return) {
            ++automated_input.phase7_message_box_setup_count;
            phase7_count = automated_input.phase7_message_box_setup_count;
            phase7_emit = 3;
        } else if (strcmp(name, "UIWindowFactory.GetInstanceWithArgs") == 0 &&
                   is_return) {
            ++automated_input.phase7_factory_return_count;
            phase7_count = automated_input.phase7_factory_return_count;
            phase7_emit = 4;
        } else if (strcmp(name, "StartGameBehaviour.StartNewCharacter") == 0 &&
                   !is_return) {
            automated_input.phase7_start_new_character_seen = 1;
            automated_input.complete = 1;
            phase7_emit = 5;
        }
        if (automated_input.profile ==
                DFU_AUTOMATED_INPUT_PROFILE_PHASE9_MANUAL &&
            is_return &&
            strcmp(name, "CreateCharRaceSelect.Setup") == 0 &&
            !automated_input.manual_handoff_pending &&
            !automated_input.manual_mode_active) {
            /* Stop at the first authentic race-window setup return.  The
             * graphics thread performs the actual neutralize/close/reopen
             * sequence so SDL and the uinput lifetime stay render-thread
             * owned. */
            phase10_trace_armed = 1;
            automated_input.manual_handoff_pending = 1;
            automated_input.complete = 1;
            automated_input.phase_start_ns = 0;
            automated_input.phase7_button_waiting_for_target = 0;
            automated_input.phase7_race_navigation_enabled = 0;
            manual_handoff_emit = 1;
        }
    }
    if (phase12_manual_profile_locked())
        phase12_note_managed_event_locked(name, is_return);
    trace_cursor_x = automated_input.cursor_last_x;
    trace_cursor_y = automated_input.cursor_last_y;
    pthread_mutex_unlock(&automated_input_lock);
    {
        char trace_fields[240];

        if (phase13_race_transition)
            dfu_automated_input_trace_event(
                "DFU", "phase13-episode",
                phase25_race_transition
                    ? "episode=RACE trigger=CreateCharRaceSelect.Setup.entry"
                    : "episode=RACE trigger=CreateCharRaceSelect.Setup.return");

        if (phase13_trace_requested())
            (void)snprintf(trace_fields, sizeof(trace_fields),
                           "name=%.160s phase=%s", name,
                           is_return ? "return" : "entry");
        else
            (void)snprintf(trace_fields, sizeof(trace_fields),
                           "name=%.120s phase=%s cursor_x=%.3f cursor_y=%.3f",
                           name, is_return ? "return" : "entry",
                           (double)trace_cursor_x, (double)trace_cursor_y);
        dfu_automated_input_trace_event("UNITY_DFU", "managed", trace_fields);
    }
    if (phase6_emit) {
        char detail[160];

        (void)snprintf(detail, sizeof(detail),
                       phase25_profile_locked()
                           ? (phase6_emit == 3
                                  ? "phase25=vidplayer-factory-return-seen "
                                    "event=UIWindowFactory.GetInstanceWithArgs "
                                    "kind=return diagnostic-a-gate=PASS"
                                  : phase6_emit == 2
                                        ? "phase25=start-window-setup-seen "
                                          "event=DaggerfallStartWindow.Setup "
                                          "kind=return"
                                        : "phase25=start-window-setup-entry-seen "
                                          "event=DaggerfallStartWindow.Setup "
                                          "kind=entry")
                           : phase22_autonomous_mode_locked()
                                 ? (phase6_emit == 3
                                  ? "phase22=vidplayer-factory-return-seen "
                                    "event=UIWindowFactory.GetInstanceWithArgs "
                                    "kind=return diagnostic-a-gate=PASS"
                                  : phase6_emit == 2
                                        ? "phase22=start-window-setup-seen "
                                          "event=DaggerfallStartWindow.Setup "
                                          "kind=return"
                                        : "phase22=start-window-setup-entry-seen "
                                          "event=DaggerfallStartWindow.Setup "
                                          "kind=entry")
                                 : (phase6_emit == 3
                                  ? "phase6-new-game=splash-factory-return-seen "
                                    "event=UIWindowFactory.GetInstanceWithArgs "
                                    "kind=return"
                                  : phase6_emit == 2
                                        ? "phase6-new-game=title-window-setup-seen "
                                          "event=DaggerfallStartWindow.Setup "
                                          "kind=return"
                                        : "phase6-new-game=title-window-setup-entry-seen "
                                          "event=DaggerfallStartWindow.Setup "
                                          "kind=entry"));
        automated_emit(detail);
    }
    if (phase7_emit) {
        char detail[320];

        if (phase7_emit == 1 || phase7_emit == 2) {
            (void)snprintf(detail, sizeof(detail),
                           "phase7-character=setup-%s event=%s mask=0x%08x",
                           phase7_emit == 1 ? "entry" : "return", name,
                           phase7_mask);
        } else if (phase7_emit == 3) {
            (void)snprintf(detail, sizeof(detail),
                           "phase7-character=message-box-setup-return "
                           "count=%u event=%s", phase7_count, name);
        } else if (phase7_emit == 4) {
            (void)snprintf(detail, sizeof(detail),
                           "phase7-character=factory-with-args-return "
                           "count=%u event=%s", phase7_count, name);
        } else {
            (void)snprintf(detail, sizeof(detail),
                           "phase7-character=start-new-character-entry "
                           "seen=1 event=%s completion=authentic", name);
        }
        automated_emit(detail);
    }
    if (manual_handoff_emit == 1)
        automated_emit("manual-race-barrier=REQUESTED "
                       "event=CreateCharRaceSelect.Setup.return "
                       "automation=stopped-before-race-navigation");
    else if (manual_handoff_emit == 2)
        automated_emit("manual-race-barrier=REQUESTED "
                       "event=CreateCharRaceSelect.Setup.entry "
                       "automation=stopped-before-race-navigation");
}

void dfu_automated_input_note_cursor_state_rect(float x, float y,
                                                float rect_y, float rect_h,
                                                int valid, int draw_branch)
{
    char detail[384] = { 0 };
    int emit = 0;

    if (!dfu_automated_input_requested() || !valid)
        return;
    pthread_mutex_lock(&automated_input_lock);
    automated_input.cursor_last_valid = 1;
    automated_input.cursor_last_x = x;
    automated_input.cursor_last_y = y;
    if (draw_branch)
        ++automated_input.cursor_draw_generation;
    if (automated_input.profile ==
            DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER &&
        automated_input.active_phase == 0u &&
        !automated_input.cursor_baseline_valid) {
        automated_input.cursor_baseline_valid = 1;
        automated_input.cursor_baseline_x = x;
        automated_input.cursor_baseline_y = y;
    }
    if (automated_input.profile ==
            DFU_AUTOMATED_INPUT_PROFILE_CURSOR_CENTER) {
        int transition = automated_cursor_center_transition_locked(
            x, y, rect_y, rect_h, draw_branch);
        if (transition < 0) {
            automated_input.complete = 1;
            automated_emit("cursor-center-transition=failed");
        }
    }
    if (automated_input.profile ==
            DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY) {
        int transition = automated_phase5_play_cursor_transition_locked(
            x, y, draw_branch);
        if (transition < 0) {
            automated_input.complete = 1;
            automated_emit("phase5-play-cursor-transition=failed");
        }
    }
    if (automated_title_route_profile_locked()) {
        int transition = automated_phase6_new_game_cursor_transition_locked(
            x, y, draw_branch);
        if (transition < 0) {
            automated_input.complete = 1;
            automated_emit(automated_phase7_profile_locked()
                               ? "phase7-character-prefix-cursor-transition="
                                 "failed"
                               : "phase6-new-game-cursor-transition=failed");
        }
    }
    if (automated_phase7_profile_locked()) {
        int transition = automated_phase7_cursor_transition_locked(
            x, y, draw_branch);
        if (transition < 0) {
            automated_input.complete = 1;
            automated_emit("phase7-character-cursor-transition=failed");
        }
    }
    if (automated_input.profile ==
            DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL &&
        automated_input.cursor_baseline_valid && draw_branch &&
        automated_input.active_phase == 1u &&
        x > automated_input.cursor_baseline_x + 0.5f) {
        if (!automated_input.cursor_right_displaced) {
            automated_input.cursor_right_displaced = 1;
            automated_request_frame_proof("cursor-displaced");
            emit = 1;
            (void)snprintf(detail, sizeof(detail),
                           "cursor-state=right-displaced x=%.3f y=%.3f "
                           "baseline_x=%.3f baseline_y=%.3f",
                           x, y, automated_input.cursor_baseline_x,
                           automated_input.cursor_baseline_y);
        }
        if (!automated_input.cursor_right_interior && x > 64.0f &&
            x < 1800.0f) {
            automated_input.cursor_right_interior = 1;
            automated_request_frame_proof("cursor-interior");
            if (!emit) {
                emit = 1;
                (void)snprintf(detail, sizeof(detail),
                               "cursor-state=right-interior x=%.3f y=%.3f",
                               x, y);
            } else {
                (void)snprintf(detail + strlen(detail),
                               sizeof(detail) - strlen(detail),
                               " interior=1");
            }
        }
    }
    if (automated_input.profile ==
            DFU_AUTOMATED_INPUT_PROFILE_RIGHT_VERTICAL &&
        automated_input.active_phase == 3u && draw_branch &&
        automated_input.cursor_right_interior &&
        x > automated_input.cursor_baseline_x + 0.5f &&
        y > automated_input.cursor_vertical_baseline_y + 0.5f &&
        automated_cursor_rect_interior(y, rect_y, rect_h)) {
        if (!automated_input.cursor_vertical_displaced) {
            automated_input.cursor_vertical_displaced = 1;
            automated_request_frame_proof("cursor-vertical-displaced");
            emit = 1;
            (void)snprintf(detail, sizeof(detail),
                           "cursor-state=vertical-displaced x=%.3f y=%.3f "
                           "baseline_y=%.3f rect_y=%.3f rect_h=%.3f "
                           "interior=1", x, y,
                           automated_input.cursor_vertical_baseline_y,
                           rect_y, rect_h);
        }
        if (!automated_input.cursor_vertical_interior) {
            automated_input.cursor_vertical_interior = 1;
            if (!emit) {
                emit = 1;
                (void)snprintf(detail, sizeof(detail),
                               "cursor-state=vertical-interior x=%.3f "
                               "y=%.3f rect_y=%.3f rect_h=%.3f", x, y,
                               rect_y, rect_h);
            } else {
                (void)snprintf(detail + strlen(detail),
                               sizeof(detail) - strlen(detail),
                               " vertical-interior=1");
            }
        }
    }
    pthread_mutex_unlock(&automated_input_lock);
    {
        char trace_fields[192];

        (void)snprintf(trace_fields, sizeof(trace_fields),
                       "x=%.3f y=%.3f rect_y=%.3f rect_h=%.3f draw=%d",
                       (double)x, (double)y, (double)rect_y, (double)rect_h,
                       draw_branch != 0);
        dfu_automated_input_trace_event("UNITY", "cursor", trace_fields);
    }
    if (emit)
        automated_emit(detail);
}

void dfu_automated_input_note_cursor_state(float x, float y, int valid,
                                           int draw_branch)
{
    dfu_automated_input_note_cursor_state_rect(
        x, y, 1440.0f - y, 32.0f, valid, draw_branch);
}

void dfu_automated_input_shutdown(void)
{
    pthread_mutex_lock(&automated_input_lock);
    if (automated_input.profile == DFU_AUTOMATED_INPUT_PROFILE_PHASE5_PLAY &&
        automated_input.play_button_down_ns != 0u) {
        unsigned button = automated_input.play_a_down_emitted ? 0u : 1u;

        /* Fail-safe release before UI_DEV_DESTROY so a bounded watchdog or
         * frontend handoff cannot leave a synthetic button logically held. */
        if (emit_phase5_button(button, 0) == 0)
            automated_emit("button-chain=shutdown-release");
    }
    if (automated_title_route_profile_locked() &&
        automated_input.phase6_button_down_ns != 0u) {
        if (emit_phase5_button(0u, 0) == 0)
            automated_emit(automated_phase7_profile_locked()
                               ? "phase7-character=shutdown-release "
                                 "button=A route=prefix"
                               : "phase6-new-game=shutdown-release button=A");
    }
    if (automated_phase7_profile_locked() &&
        automated_input.phase7_button_down_ns != 0u) {
        if (emit_phase5_button(0u, 0) == 0)
            automated_emit("phase7-character=shutdown-release button=A");
    }
    (void)automated_release_uinput_locked();
    phase11_write_receipt_locked();
    phase12_milestone_close_locked();
    phase12_milestone_sequence = 0;
    phase12_milestone_mask = 0;
    phase12_milestone_receipt_emitted = 0;
    phase12_last_gps_result = 0;
    phase12_last_gps_valid = 0;
    automated_reset_runtime_locked();
    automated_probe_arm_latched = 0;
    phase10_trace_close_locked();
    phase10_trace_next_sequence = 0;
    phase10_trace_count = 0;
    phase10_trace_armed = 0;
    phase13_episode = DFU_PHASE13_EPISODE_CONTROL;
    pthread_mutex_unlock(&automated_input_lock);
    if (dfu_automated_input_requested())
        automated_emit("state=stopped uinput-device=destroyed");
}
