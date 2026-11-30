/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Controller OSK state machine.  This file contains no JNI, SDL, or GL. */
#ifndef DFU_OSK_MODEL_H
#define DFU_OSK_MODEL_H

#include <stddef.h>
#include <stdint.h>

#define DFU_OSK_BUTTON_A 0
#define DFU_OSK_BUTTON_B 1
#define DFU_OSK_BUTTON_X 2
#define DFU_OSK_BUTTON_Y 3
#define DFU_OSK_BUTTON_L1 4
#define DFU_OSK_BUTTON_R1 5
#define DFU_OSK_BUTTON_BACK 6
#define DFU_OSK_BUTTON_START 7
#define DFU_OSK_BUTTON_L3 8
#define DFU_OSK_BUTTON_R3 9
#define DFU_OSK_BUTTON_UP 10
#define DFU_OSK_BUTTON_DOWN 11
#define DFU_OSK_BUTTON_LEFT 12
#define DFU_OSK_BUTTON_RIGHT 13
#define DFU_OSK_BUTTON_L2 14
#define DFU_OSK_BUTTON_R2 15
#define DFU_OSK_BUTTON_COUNT 16

#define DFU_OSK_ROW_COUNT 5u
#define DFU_OSK_COLUMN_COUNT 10u
#define DFU_OSK_CHARACTER_ROW_COUNT 4u
#define DFU_OSK_KEY_COUNT 44u
#define DFU_OSK_NUMERIC_ROW_COUNT 4u
#define DFU_OSK_NUMERIC_COLUMN_COUNT 3u
#define DFU_OSK_NUMERIC_KEY_COUNT 12u
#define DFU_OSK_NUMERIC_KEY_BASE DFU_OSK_KEY_COUNT
#define DFU_OSK_NUMERIC_TOTAL_KEY_COUNT \
    (DFU_OSK_NUMERIC_KEY_BASE + DFU_OSK_NUMERIC_KEY_COUNT)
#define DFU_OSK_REPEAT_INITIAL_DELAY_NS UINT64_C(400000000)
#define DFU_OSK_REPEAT_INTERVAL_NS UINT64_C(80000000)
#define DFU_OSK_BACKSPACE_REPEAT_INTERVAL_NS UINT64_C(70000000)

typedef enum dfu_osk_action {
    DFU_OSK_ACTION_CHARACTER = 1,
    DFU_OSK_ACTION_BACKSPACE,
    DFU_OSK_ACTION_SPACE,
    DFU_OSK_ACTION_DONE,
    DFU_OSK_ACTION_SHIFT,
    DFU_OSK_ACTION_CURSOR_LEFT,
    DFU_OSK_ACTION_CURSOR_RIGHT,
    DFU_OSK_ACTION_CANCEL,
} dfu_osk_action;

typedef int (*dfu_osk_emit_fn)(void *opaque, dfu_osk_action action,
                               uint32_t value);

typedef struct dfu_osk_model_callbacks {
    dfu_osk_emit_fn emit;
    void *opaque;
} dfu_osk_model_callbacks;

typedef struct dfu_osk_model {
    int visible;
    int shifted;
    unsigned row;
    unsigned column;
    int held_button;
    uint64_t repeat_deadline_ns;
    size_t text_length;
    size_t cursor_position;
    size_t max_characters;
    int numeric;
} dfu_osk_model;

void dfu_osk_model_init(dfu_osk_model *model);
void dfu_osk_model_open(dfu_osk_model *model, size_t text_length,
                        size_t cursor_position, size_t max_characters);
void dfu_osk_model_open_mode(dfu_osk_model *model, size_t text_length,
                             size_t cursor_position, size_t max_characters,
                             int numeric);
void dfu_osk_model_close(dfu_osk_model *model);
void dfu_osk_model_set_text_state(dfu_osk_model *model, size_t text_length,
                                  size_t cursor_position,
                                  size_t max_characters);
int dfu_osk_model_handle_button(dfu_osk_model *model, int button, int down,
                                 uint64_t now_ns,
                                 const dfu_osk_model_callbacks *callbacks);
int dfu_osk_model_tick(dfu_osk_model *model, uint64_t now_ns,
                       const dfu_osk_model_callbacks *callbacks);
unsigned dfu_osk_model_selected_key(const dfu_osk_model *model);
unsigned dfu_osk_model_key_count(const dfu_osk_model *model);
int dfu_osk_model_is_numeric(const dfu_osk_model *model);
char dfu_osk_model_selected_character(const dfu_osk_model *model);
char dfu_osk_model_character_at(const dfu_osk_model *model, unsigned row,
                                unsigned column);

#endif /* DFU_OSK_MODEL_H */
