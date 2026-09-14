#include "d991_system_keys.h"

#include <string.h>

static bool is_shift(uint8_t row, uint8_t column)
{
    return row == 0u && column == 0u;
}

static bool is_menu(uint8_t row, uint8_t column)
{
    return row == 0u && column == 4u;
}

static bool is_power_off(uint8_t row, uint8_t column)
{
    return row == 5u && column == 4u;
}

static bool is_reset(uint8_t row, uint8_t column)
{
    return row == 5u && column == 2u;
}

static d991_system_key_action_t consume_with_release(
    d991_system_key_state_t *state, uint8_t row, uint8_t column,
    d991_system_key_action_t action)
{
    state->shift_latched = false;
    state->suppress_release = true;
    state->suppressed_row = row;
    state->suppressed_column = column;
    return action;
}

void d991_system_keys_init(d991_system_key_state_t *state)
{
    if (state != NULL) memset(state, 0, sizeof(*state));
}

d991_system_key_action_t d991_system_key_filter(
    d991_system_key_state_t *state, uint8_t row, uint8_t column, bool pressed)
{
    if (state == NULL) return D991_SYSTEM_KEY_FORWARD;
    if (!pressed) {
        if (state->suppress_release && state->suppressed_row == row &&
            state->suppressed_column == column) {
            state->suppress_release = false;
            return D991_SYSTEM_KEY_CONSUMED;
        }
        return D991_SYSTEM_KEY_FORWARD;
    }
    if (is_shift(row, column)) {
        state->shift_latched = !state->shift_latched;
        return D991_SYSTEM_KEY_FORWARD;
    }
    if (is_menu(row, column)) {
        return consume_with_release(state, row, column, D991_SYSTEM_KEY_MENU);
    }
    if (state->shift_latched && is_power_off(row, column)) {
        return consume_with_release(state, row, column,
                                    D991_SYSTEM_KEY_POWER_OFF);
    }
    if (state->shift_latched && is_reset(row, column)) {
        return consume_with_release(state, row, column, D991_SYSTEM_KEY_RESET);
    }
    state->shift_latched = false;
    return D991_SYSTEM_KEY_FORWARD;
}
