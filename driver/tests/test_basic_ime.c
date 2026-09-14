#include "d991_basic_ime.h"

#include <assert.h>
#include <stdio.h>

static void send_event(d991_basic_ime_state_t *state, uint32_t code,
                       uint32_t timestamp)
{
    state->event_code = code;
    state->event_timestamp_ms = timestamp;
    assert(d991_basic_ime_process(state));
}

int main(void)
{
    d991_basic_ime_state_t state;
    d991_basic_ime_reset(&state);
    send_event(&state, 1793u, 10u);
    assert(state.preview_char == 'a');
    send_event(&state, 1793u, 100u);
    assert(state.preview_char == 'b');
    send_event(&state, 0u, 120u);
    assert(state.preview_char == 'B');
    send_event(&state, 1794u, 200u);
    assert((state.actions & D991_BASIC_IME_ACTION_COMMIT) != 0u);
    assert(state.committed_char == 'B');
    send_event(&state, UINT32_MAX, 1000u);
    assert(state.committed_char == 'D');
    send_event(&state, 2048u, 1100u);
    assert((state.actions & D991_BASIC_IME_ACTION_SPACE) != 0u);
    send_event(&state, 1283u, 1200u);
    assert((state.actions & D991_BASIC_IME_ACTION_DELETE) != 0u);
    puts("basic ime tests passed");
    return 0;
}
