/* System-key filter behaviour suite: locks the Rust port of
 * d991_system_keys.c to the C baseline (SHIFT latch, menu / SHIFT+power-off /
 * SHIFT+reset consumption, release suppression). */
#include "d991_system_keys.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static void test_init_and_null_guard(void)
{
    d991_system_key_state_t state;
    state.shift_latched = true;
    state.suppress_release = true;
    state.suppressed_row = 9u;
    state.suppressed_column = 9u;

    d991_system_keys_init(&state);
    assert(!state.shift_latched);
    assert(!state.suppress_release);
    assert(state.suppressed_row == 0u && state.suppressed_column == 0u);

    /* NULL state forwards everything without crashing. */
    assert(d991_system_key_filter(NULL, 0u, 0u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(d991_system_key_filter(NULL, 0u, 4u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(d991_system_key_filter(NULL, 1u, 1u, false) == D991_SYSTEM_KEY_FORWARD);
}

static void test_shift_latch_and_clear(void)
{
    d991_system_key_state_t state;
    d991_system_keys_init(&state);

    /* SHIFT (0,0) toggles the latch and always forwards. */
    assert(d991_system_key_filter(&state, 0u, 0u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(state.shift_latched);
    assert(d991_system_key_filter(&state, 0u, 0u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(!state.shift_latched);

    /* Any ordinary key press clears the latch. */
    assert(d991_system_key_filter(&state, 0u, 0u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(state.shift_latched);
    assert(d991_system_key_filter(&state, 2u, 1u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(!state.shift_latched);
}

static void test_menu_consumed_with_release(void)
{
    d991_system_key_state_t state;
    d991_system_keys_init(&state);

    /* Menu (0,4) press is consumed and latches release suppression. */
    assert(d991_system_key_filter(&state, 0u, 4u, true) == D991_SYSTEM_KEY_MENU);
    assert(state.suppress_release);
    assert(state.suppressed_row == 0u && state.suppressed_column == 4u);
    assert(!state.shift_latched);

    /* Matching release is swallowed once. */
    assert(d991_system_key_filter(&state, 0u, 4u, false) == D991_SYSTEM_KEY_CONSUMED);
    assert(!state.suppress_release);

    /* A second release forwards again. */
    assert(d991_system_key_filter(&state, 0u, 4u, false) == D991_SYSTEM_KEY_FORWARD);

    /* Release of a different key does not clear the suppression. */
    assert(d991_system_key_filter(&state, 0u, 4u, true) == D991_SYSTEM_KEY_MENU);
    assert(d991_system_key_filter(&state, 1u, 1u, false) == D991_SYSTEM_KEY_FORWARD);
    assert(state.suppress_release);
    assert(d991_system_key_filter(&state, 0u, 4u, false) == D991_SYSTEM_KEY_CONSUMED);
    assert(!state.suppress_release);
}

static void test_shift_combos(void)
{
    d991_system_key_state_t state;
    d991_system_keys_init(&state);

    /* Without SHIFT, power-off and reset forward like ordinary keys. */
    assert(d991_system_key_filter(&state, 5u, 4u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(!state.shift_latched);
    assert(d991_system_key_filter(&state, 5u, 2u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(!state.shift_latched);

    /* SHIFT + power-off (5,4) -> POWER_OFF, latch cleared, release suppressed. */
    assert(d991_system_key_filter(&state, 0u, 0u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(state.shift_latched);
    assert(d991_system_key_filter(&state, 5u, 4u, true) == D991_SYSTEM_KEY_POWER_OFF);
    assert(!state.shift_latched);
    assert(state.suppressed_row == 5u && state.suppressed_column == 4u);
    assert(d991_system_key_filter(&state, 5u, 4u, false) == D991_SYSTEM_KEY_CONSUMED);

    /* SHIFT + reset (5,2) -> RESET. */
    assert(d991_system_key_filter(&state, 0u, 0u, true) == D991_SYSTEM_KEY_FORWARD);
    assert(d991_system_key_filter(&state, 5u, 2u, true) == D991_SYSTEM_KEY_RESET);
    assert(!state.shift_latched);
    assert(state.suppressed_row == 5u && state.suppressed_column == 2u);
    assert(d991_system_key_filter(&state, 5u, 2u, false) == D991_SYSTEM_KEY_CONSUMED);
    assert(!state.suppress_release);
}

int main(void)
{
    test_init_and_null_guard();
    test_shift_latch_and_clear();
    test_menu_consumed_with_release();
    test_shift_combos();
    puts("system keys tests passed");
    return 0;
}
