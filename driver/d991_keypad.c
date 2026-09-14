#include "d991_keypad.h"

#include <string.h>

bool d991_keypad_position_valid(uint8_t row, uint8_t column)
{
    return row < D991_KEYPAD_ROWS && column < D991_KEYPAD_COLUMNS &&
           !(row == 0u && column == 5u) &&
           !(row >= 5u && column == 5u);
}

bool d991_keypad_repeatable(uint8_t row, uint8_t column)
{
    return (row == 0u && (column == 2u || column == 3u)) ||
           (row == 1u && (column == 2u || column == 3u));
}

void d991_keypad_repeat_init(d991_keypad_repeat_t *repeat)
{
    if (repeat != NULL) memset(repeat, 0, sizeof(*repeat));
}

void d991_keypad_repeat_update(d991_keypad_repeat_t *repeat,
                               uint8_t row, uint8_t column, bool pressed,
                               uint32_t now_ms)
{
    if (repeat == NULL || !d991_keypad_repeatable(row, column)) return;
    if (!pressed) {
        if (repeat->active && repeat->row == row && repeat->column == column) {
            repeat->active = false;
            repeat->repeat_interval_ms = 0u;
        }
        return;
    }
    repeat->active = true;
    repeat->row = row;
    repeat->column = column;
    repeat->pressed_at_ms = now_ms;
    repeat->next_repeat_ms = now_ms + D991_KEYPAD_LONG_PRESS_MS;
    repeat->repeat_interval_ms = D991_KEYPAD_REPEAT_INITIAL_MS;
}

static bool repeat_time_reached(uint32_t now_ms, uint32_t deadline_ms)
{
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

void d991_keypad_repeat_poll(d991_keypad_repeat_t *repeat, uint32_t now_ms,
                             d991_keypad_event_fn event, void *event_context)
{
    if (repeat == NULL || !repeat->active ||
        !repeat_time_reached(now_ms, repeat->next_repeat_ms)) return;
    if (event != NULL) {
        event(event_context, repeat->row, repeat->column, true);
    }
    if (!repeat->active) return;
    if (repeat->repeat_interval_ms >
        D991_KEYPAD_REPEAT_MIN_MS + D991_KEYPAD_REPEAT_ACCELERATION_MS) {
        repeat->repeat_interval_ms = (uint16_t)(repeat->repeat_interval_ms -
                                                D991_KEYPAD_REPEAT_ACCELERATION_MS);
    } else {
        repeat->repeat_interval_ms = D991_KEYPAD_REPEAT_MIN_MS;
    }
    repeat->next_repeat_ms = now_ms + repeat->repeat_interval_ms;
}

bool d991_keypad_create(d991_keypad_t *keypad, const d991_keypad_bus_t *bus)
{
    if (keypad == NULL || bus == NULL || bus->select_row == NULL ||
        bus->release_rows == NULL || bus->read_columns == NULL ||
        bus->settle == NULL) {
        return false;
    }
    memset(keypad, 0, sizeof(*keypad));
    keypad->bus = *bus;
    keypad->bus.release_rows(keypad->bus.context);
    return true;
}

void d991_keypad_scan(d991_keypad_t *keypad, d991_keypad_event_fn event,
                      void *event_context)
{
    uint8_t sampled_rows[D991_KEYPAD_ROWS];
    uint8_t pressed_count = 0u;
    uint8_t row;
    if (keypad == NULL) {
        return;
    }
    for (row = 0u; row < D991_KEYPAD_ROWS; ++row) {
        keypad->bus.select_row(keypad->bus.context, row);
        keypad->bus.settle(keypad->bus.context);
        sampled_rows[row] = (uint8_t)(keypad->bus.read_columns(
            keypad->bus.context) & 0x3fu);
        if (row == 0u) {
            sampled_rows[row] &= (uint8_t)~0x20u;
        }
        if (row >= 5u) {
            sampled_rows[row] &= 0x1fu;
        }
        {
            uint8_t bits = sampled_rows[row];
            while (bits != 0u) {
                pressed_count = (uint8_t)(pressed_count + (bits & 1u));
                bits >>= 1u;
            }
        }
    }
    keypad->bus.release_rows(keypad->bus.context);

    for (row = 0u; row < D991_KEYPAD_ROWS; ++row) {
        uint8_t column;
        uint8_t sampled = sampled_rows[row];
        /* Two-key combinations (SHIFT/ALPHA plus a command) are valid for
           the calculator and extensions.  Only suppress ambiguous scans
           containing three or more simultaneous keys on this diode-less
           matrix. */
        if (pressed_count > 2u) {
            sampled &= keypad->stable_columns[row];
        }
        for (column = 0u; column < D991_KEYPAD_COLUMNS; ++column) {
            uint8_t mask = (uint8_t)(1u << column);
            bool sample_pressed;
            bool candidate_pressed;
            bool stable_pressed;
            if (!d991_keypad_position_valid(row, column)) {
                continue;
            }
            sample_pressed = (sampled & mask) != 0u;
            candidate_pressed = (keypad->candidate_columns[row] & mask) != 0u;
            stable_pressed = (keypad->stable_columns[row] & mask) != 0u;
            if (sample_pressed != candidate_pressed) {
                keypad->candidate_columns[row] ^= mask;
                keypad->debounce[row][column] = 1u;
            } else if (keypad->debounce[row][column] <
                       (sample_pressed ? D991_KEYPAD_PRESS_SCANS :
                                         D991_KEYPAD_RELEASE_SCANS)) {
                ++keypad->debounce[row][column];
            }
            if (keypad->debounce[row][column] >=
                    (sample_pressed ? D991_KEYPAD_PRESS_SCANS :
                                      D991_KEYPAD_RELEASE_SCANS) &&
                sample_pressed != stable_pressed) {
                keypad->stable_columns[row] ^= mask;
                if (event != NULL) {
                    event(event_context, row, column, sample_pressed);
                }
            }
        }
    }
}
