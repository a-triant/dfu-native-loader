/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_osk_model.h"

#include <string.h>

static const char unshifted[DFU_OSK_CHARACTER_ROW_COUNT]
                           [DFU_OSK_COLUMN_COUNT] = {
    { '1', '2', '3', '4', '5', '6', '7', '8', '9', '0' },
    { 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p' },
    { 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', '\'' },
    { 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '-' },
};

static const char shifted[DFU_OSK_CHARACTER_ROW_COUNT]
                         [DFU_OSK_COLUMN_COUNT] = {
    { '!', '@', '#', '$', '%', '^', '&', '*', '(', ')' },
    { 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P' },
    { 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', '"' },
    { 'Z', 'X', 'C', 'V', 'B', 'N', 'M', ';', ':', '_' },
};

enum {
    SPECIAL_SHIFT = 0,
    SPECIAL_SPACE = 1,
    SPECIAL_BACKSPACE = 2,
    SPECIAL_DONE = 3,
};

static const unsigned special_for_column[DFU_OSK_COLUMN_COUNT] = {
    SPECIAL_SHIFT, SPECIAL_SHIFT,
    SPECIAL_SPACE, SPECIAL_SPACE, SPECIAL_SPACE, SPECIAL_SPACE,
    SPECIAL_SPACE,
    SPECIAL_BACKSPACE, SPECIAL_BACKSPACE,
    SPECIAL_DONE,
};

static int is_direction_button(int button)
{
    return button == DFU_OSK_BUTTON_UP || button == DFU_OSK_BUTTON_DOWN ||
           button == DFU_OSK_BUTTON_LEFT || button == DFU_OSK_BUTTON_RIGHT;
}

static int is_repeat_button(const dfu_osk_model *model, int button)
{
    return is_direction_button(button) ||
           button == DFU_OSK_BUTTON_L1 || button == DFU_OSK_BUTTON_R1 ||
           (model && model->numeric && button == DFU_OSK_BUTTON_Y) ||
           (model && !model->numeric && button == DFU_OSK_BUTTON_B);
}

static void wrap_column(unsigned *column, int delta)
{
    if (delta < 0) {
        if (*column == 0)
            *column = DFU_OSK_COLUMN_COUNT - 1u;
        else
            --*column;
    } else if (delta > 0) {
        if (*column + 1u >= DFU_OSK_COLUMN_COUNT)
            *column = 0;
        else
            ++*column;
    }
}

static unsigned numeric_row_width(unsigned row)
{
    if (row < DFU_OSK_NUMERIC_ROW_COUNT)
        return DFU_OSK_NUMERIC_COLUMN_COUNT;
    return 0u;
}

static void move_numeric_cursor(dfu_osk_model *model, int drow,
                                int dcolumn)
{
    unsigned width;

    if (drow < 0) {
        if (model->row == 0u)
            model->row = DFU_OSK_NUMERIC_ROW_COUNT - 1u;
        else
            --model->row;
    } else if (drow > 0) {
        if (model->row + 1u >= DFU_OSK_NUMERIC_ROW_COUNT)
            model->row = 0u;
        else
            ++model->row;
    }
    width = numeric_row_width(model->row);
    if (width == 0u) {
        model->column = 0u;
        return;
    }
    if (dcolumn < 0) {
        if (width > 1u) {
            if (model->column == 0u)
                model->column = width - 1u;
            else
                --model->column;
        }
    } else if (dcolumn > 0 && width > 1u) {
        if (model->column + 1u >= width)
            model->column = 0u;
        else
            ++model->column;
    }
    if (model->column >= width)
        model->column = width - 1u;
}

static void move_cursor(dfu_osk_model *model, int drow, int dcolumn)
{
    unsigned old_row = model->row;
    unsigned old_column = model->column;

    if (model->numeric) {
        move_numeric_cursor(model, drow, dcolumn);
        return;
    }

    if (drow < 0) {
        if (model->row == 0)
            model->row = DFU_OSK_ROW_COUNT - 1u;
        else
            --model->row;
    } else if (drow > 0) {
        if (model->row + 1u >= DFU_OSK_ROW_COUNT)
            model->row = 0;
        else
            ++model->row;
    }
    wrap_column(&model->column, dcolumn);

    /* This is the OpenMW span-navigation rule: horizontal movement from a
     * special key skips the other columns belonging to that same key. */
    if (model->row == DFU_OSK_ROW_COUNT - 1u &&
        old_row == DFU_OSK_ROW_COUNT - 1u && dcolumn != 0) {
        while (special_for_column[model->column] ==
               special_for_column[old_column]) {
            wrap_column(&model->column, dcolumn);
        }
    }
}

static int emit_action(const dfu_osk_model_callbacks *callbacks,
                       dfu_osk_action action, uint32_t value)
{
    if (!callbacks || !callbacks->emit)
        return 0;
    return callbacks->emit(callbacks->opaque, action, value) != 0;
}

static int emit_text_action(dfu_osk_model *model,
                            const dfu_osk_model_callbacks *callbacks,
                            dfu_osk_action action, uint32_t value)
{
    if (model->max_characters != 0 &&
        model->text_length >= model->max_characters)
        return 1;
    if (!emit_action(callbacks, action, value))
        return 0;
    ++model->text_length;
    if (model->cursor_position < model->text_length)
        ++model->cursor_position;
    return 1;
}

static int finish_done(dfu_osk_model *model,
                       const dfu_osk_model_callbacks *callbacks)
{
    if (!emit_action(callbacks, DFU_OSK_ACTION_DONE, 0))
        return 0;
    dfu_osk_model_close(model);
    return 1;
}

static int finish_cancel(dfu_osk_model *model,
                         const dfu_osk_model_callbacks *callbacks)
{
    if (!emit_action(callbacks, DFU_OSK_ACTION_CANCEL, 0))
        return 0;
    dfu_osk_model_close(model);
    return 1;
}

static int activate_key(dfu_osk_model *model,
                        const dfu_osk_model_callbacks *callbacks)
{
    if (model->numeric) {
        if (model->row < 3u) {
            unsigned index = model->row * DFU_OSK_NUMERIC_COLUMN_COUNT +
                             model->column;
            char value = (char)('1' + index);

            return emit_text_action(model, callbacks,
                                    DFU_OSK_ACTION_CHARACTER,
                                    (uint32_t)(unsigned char)value);
        }
        if (model->column == 0u) {
            if (model->cursor_position == 0 || model->text_length == 0)
                return 1;
            if (!emit_action(callbacks, DFU_OSK_ACTION_BACKSPACE, 0))
                return 0;
            --model->cursor_position;
            --model->text_length;
            return 1;
        }
        if (model->column == 1u)
            return emit_text_action(model, callbacks, DFU_OSK_ACTION_CHARACTER,
                                    '0');
        return finish_done(model, callbacks);
    }
    if (model->row < DFU_OSK_CHARACTER_ROW_COUNT) {
        char value = dfu_osk_model_selected_character(model);
        return emit_text_action(model, callbacks, DFU_OSK_ACTION_CHARACTER,
                                (uint32_t)(unsigned char)value);
    }

    switch (special_for_column[model->column]) {
    case SPECIAL_SHIFT:
        model->shifted = !model->shifted;
        (void)emit_action(callbacks, DFU_OSK_ACTION_SHIFT,
                          (uint32_t)model->shifted);
        return 1;
    case SPECIAL_SPACE:
        return emit_text_action(model, callbacks, DFU_OSK_ACTION_SPACE, ' ');
    case SPECIAL_BACKSPACE:
        if (model->cursor_position == 0 || model->text_length == 0)
            return 1;
        if (!emit_action(callbacks, DFU_OSK_ACTION_BACKSPACE, 0))
            return 0;
        --model->cursor_position;
        --model->text_length;
        return 1;
    case SPECIAL_DONE:
        return finish_done(model, callbacks);
    default:
        return 1;
    }
}

static int handle_non_navigation(dfu_osk_model *model, int button,
                                 const dfu_osk_model_callbacks *callbacks)
{
    switch (button) {
    case DFU_OSK_BUTTON_A:
        return activate_key(model, callbacks);
    case DFU_OSK_BUTTON_B:
        if (model->numeric) {
            /* Close the numeric popup and restore the captured value. The owner
             * completion boundary keeps the parent window (the inventory). */
            return finish_cancel(model, callbacks);
        }
        if (model->cursor_position == 0 || model->text_length == 0)
            return 1;
        if (!emit_action(callbacks, DFU_OSK_ACTION_BACKSPACE, 0))
            return 0;
        --model->cursor_position;
        --model->text_length;
        return 1;
    case DFU_OSK_BUTTON_X:
        return emit_text_action(model, callbacks, DFU_OSK_ACTION_SPACE, ' ');
    case DFU_OSK_BUTTON_Y:
        if (model->numeric) {
            /* Numeric pad: Y is backspace, matching B on the full keyboard. */
            if (model->cursor_position == 0 || model->text_length == 0)
                return 1;
            if (!emit_action(callbacks, DFU_OSK_ACTION_BACKSPACE, 0))
                return 0;
            --model->cursor_position;
            --model->text_length;
            return 1;
        }
        model->shifted = !model->shifted;
        (void)emit_action(callbacks, DFU_OSK_ACTION_SHIFT,
                          (uint32_t)model->shifted);
        return 1;
    case DFU_OSK_BUTTON_L1:
        if (model->cursor_position == 0)
            return 1;
        if (!emit_action(callbacks, DFU_OSK_ACTION_CURSOR_LEFT, 0))
            return 0;
        --model->cursor_position;
        return 1;
    case DFU_OSK_BUTTON_R1:
        if (model->cursor_position >= model->text_length)
            return 1;
        if (!emit_action(callbacks, DFU_OSK_ACTION_CURSOR_RIGHT, 0))
            return 0;
        ++model->cursor_position;
        return 1;
    case DFU_OSK_BUTTON_START:
        return finish_done(model, callbacks);
    default:
        /* Back, L2, R2, L3, and R3 are deliberately consumed while the
         * modal keyboard owns the controller. */
        return 1;
    }
}

void dfu_osk_model_init(dfu_osk_model *model)
{
    if (!model)
        return;
    memset(model, 0, sizeof(*model));
    model->held_button = -1;
}

void dfu_osk_model_open(dfu_osk_model *model, size_t text_length,
                        size_t cursor_position, size_t max_characters)
{
    dfu_osk_model_open_mode(model, text_length, cursor_position,
                            max_characters, 0);
}

void dfu_osk_model_open_mode(dfu_osk_model *model, size_t text_length,
                             size_t cursor_position, size_t max_characters,
                             int numeric)
{
    if (!model)
        return;
    model->visible = 1;
    model->numeric = numeric != 0;
    model->shifted = 0;
    model->row = model->numeric ? 0u : 1u;
    model->column = 0;
    model->held_button = -1;
    model->repeat_deadline_ns = 0;
    dfu_osk_model_set_text_state(model, text_length, cursor_position,
                                 max_characters);
}

void dfu_osk_model_close(dfu_osk_model *model)
{
    if (!model)
        return;
    model->visible = 0;
    model->held_button = -1;
    model->repeat_deadline_ns = 0;
}

void dfu_osk_model_set_text_state(dfu_osk_model *model, size_t text_length,
                                  size_t cursor_position,
                                  size_t max_characters)
{
    if (!model)
        return;
    model->text_length = text_length;
    model->cursor_position = cursor_position > text_length
                                ? text_length
                                : cursor_position;
    model->max_characters = max_characters;
}

int dfu_osk_model_handle_button(dfu_osk_model *model, int button, int down,
                                uint64_t now_ns,
                                const dfu_osk_model_callbacks *callbacks)
{
    if (!model || !model->visible || button < 0 ||
        button >= DFU_OSK_BUTTON_COUNT)
        return 0;
    if (!down) {
        if (is_repeat_button(model, button) && model->held_button == button) {
            model->held_button = -1;
            model->repeat_deadline_ns = 0;
        }
        return 1;
    }

    if (button == DFU_OSK_BUTTON_B && !model->numeric) {
        /* A transport may report a duplicate DOWN while the physical button
         * remains held.  The first DOWN already performed the immediate
         * Backspace; only the monotonic tick path may produce later repeats. */
        if (model->held_button == button)
            return 1;
        if (!handle_non_navigation(model, button, callbacks))
            return 0;
        model->held_button = button;
        model->repeat_deadline_ns = now_ns + DFU_OSK_REPEAT_INITIAL_DELAY_NS;
        return 1;
    }

    if (is_direction_button(button)) {
        int drow = 0;
        int dcolumn = 0;
        if (button == DFU_OSK_BUTTON_UP)
            drow = -1;
        else if (button == DFU_OSK_BUTTON_DOWN)
            drow = 1;
        else if (button == DFU_OSK_BUTTON_LEFT)
            dcolumn = -1;
        else
            dcolumn = 1;
        move_cursor(model, drow, dcolumn);
        model->held_button = button;
        model->repeat_deadline_ns = now_ns + DFU_OSK_REPEAT_INITIAL_DELAY_NS;
        return 1;
    }
    /* Shoulder buttons move the text caret; holding one keeps moving it. */
    if (button == DFU_OSK_BUTTON_L1 || button == DFU_OSK_BUTTON_R1) {
        if (!handle_non_navigation(model, button, callbacks))
            return 0;
        model->held_button = button;
        model->repeat_deadline_ns = now_ns + DFU_OSK_REPEAT_INITIAL_DELAY_NS;
        return 1;
    }
    /* Numeric pad: Y is backspace and repeats while held, like B elsewhere. */
    if (button == DFU_OSK_BUTTON_Y && model->numeric) {
        if (!handle_non_navigation(model, button, callbacks))
            return 0;
        model->held_button = button;
        model->repeat_deadline_ns = now_ns + DFU_OSK_REPEAT_INITIAL_DELAY_NS;
        return 1;
    }
    return handle_non_navigation(model, button, callbacks);
}

int dfu_osk_model_tick(dfu_osk_model *model, uint64_t now_ns,
                       const dfu_osk_model_callbacks *callbacks)
{
    unsigned moves = 0;
    uint64_t interval_ns;
    int drow;
    int dcolumn;

    if (!model || !model->visible || model->held_button < 0 ||
        !is_repeat_button(model, model->held_button) ||
        now_ns < model->repeat_deadline_ns)
        return 0;
    interval_ns = (model->held_button == DFU_OSK_BUTTON_B ||
                   (model->numeric && model->held_button == DFU_OSK_BUTTON_Y))
                      ? DFU_OSK_BACKSPACE_REPEAT_INTERVAL_NS
                      : DFU_OSK_REPEAT_INTERVAL_NS;

    if (model->held_button == DFU_OSK_BUTTON_B ||
        model->held_button == DFU_OSK_BUTTON_L1 ||
        model->held_button == DFU_OSK_BUTTON_R1 ||
        (model->numeric && model->held_button == DFU_OSK_BUTTON_Y)) {
        while (now_ns >= model->repeat_deadline_ns && moves < 32u) {
            /* Same path as the initial DOWN. An empty text state or a caret
             * already at the end is intentionally a successful no-op. */
            if (!handle_non_navigation(model, model->held_button, callbacks))
                break;
            model->repeat_deadline_ns += interval_ns;
            ++moves;
        }
        if (now_ns >= model->repeat_deadline_ns)
            model->repeat_deadline_ns = now_ns + interval_ns;
        return (int)moves;
    }

    drow = 0;
    dcolumn = 0;
    if (model->held_button == DFU_OSK_BUTTON_UP)
        drow = -1;
    else if (model->held_button == DFU_OSK_BUTTON_DOWN)
        drow = 1;
    else if (model->held_button == DFU_OSK_BUTTON_LEFT)
        dcolumn = -1;
    else
        dcolumn = 1;

    while (now_ns >= model->repeat_deadline_ns && moves < 32u) {
        move_cursor(model, drow, dcolumn);
        model->repeat_deadline_ns += interval_ns;
        ++moves;
    }
    if (now_ns >= model->repeat_deadline_ns)
        model->repeat_deadline_ns = now_ns + interval_ns;
    return (int)moves;
}

unsigned dfu_osk_model_selected_key(const dfu_osk_model *model)
{
    if (!model)
        return 0;
    if (model->numeric) {
        if (model->row < DFU_OSK_NUMERIC_ROW_COUNT)
            return DFU_OSK_NUMERIC_KEY_BASE +
                   model->row * DFU_OSK_NUMERIC_COLUMN_COUNT +
                   model->column;
        return DFU_OSK_NUMERIC_KEY_BASE;
    }
    if (model->row < DFU_OSK_CHARACTER_ROW_COUNT)
        return model->row * DFU_OSK_COLUMN_COUNT + model->column;
    return DFU_OSK_CHARACTER_ROW_COUNT * DFU_OSK_COLUMN_COUNT +
           special_for_column[model->column];
}

unsigned dfu_osk_model_key_count(const dfu_osk_model *model)
{
    return model && model->numeric ? DFU_OSK_NUMERIC_KEY_COUNT
                                   : DFU_OSK_KEY_COUNT;
}

int dfu_osk_model_is_numeric(const dfu_osk_model *model)
{
    return model && model->numeric;
}

char dfu_osk_model_selected_character(const dfu_osk_model *model)
{
    if (!model)
        return 0;
    return dfu_osk_model_character_at(model, model->row, model->column);
}

char dfu_osk_model_character_at(const dfu_osk_model *model, unsigned row,
                                unsigned column)
{
    if (!model)
        return 0;
    if (model->numeric) {
        if (row >= 3u || column >= numeric_row_width(row)) {
            if (row == 3u && column == 1u)
                return '0';
            return 0;
        }
        {
            unsigned index = row * DFU_OSK_NUMERIC_COLUMN_COUNT + column;
            return (char)('1' + index);
        }
    }
    if (row >= DFU_OSK_CHARACTER_ROW_COUNT || column >= DFU_OSK_COLUMN_COUNT)
        return 0;
    return (model->shifted ? shifted : unshifted)[row][column];
}
