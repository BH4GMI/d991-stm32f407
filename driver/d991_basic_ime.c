#include "d991_basic_ime.h"

#include <stddef.h>
#include <string.h>

#define KEY_SHIFT 0u
#define KEY_LEFT 2u
#define KEY_UP 3u
#define KEY_DOWN 258u
#define KEY_RIGHT 259u
#define KEY_7 1280u
#define KEY_8 1281u
#define KEY_9 1282u
#define KEY_DELETE 1283u
#define KEY_AC 1284u
#define KEY_4 1536u
#define KEY_5 1537u
#define KEY_6 1538u
#define KEY_2 1793u
#define KEY_3 1794u
#define KEY_0 2048u
#define KEY_EQUALS 2052u
#define KEY_TIMEOUT UINT32_MAX

static const char *group_for_key(uint32_t key, uint32_t *digit)
{
    switch (key) {
    case KEY_2: *digit = 2u; return "abc";
    case KEY_3: *digit = 3u; return "def";
    case KEY_4: *digit = 4u; return "ghi";
    case KEY_5: *digit = 5u; return "jkl";
    case KEY_6: *digit = 6u; return "mno";
    case KEY_7: *digit = 7u; return "pqrs";
    case KEY_8: *digit = 8u; return "tuv";
    case KEY_9: *digit = 9u; return "wxyz";
    default: *digit = 0u; return NULL;
    }
}

static uint32_t group_length(const char *group)
{
    uint32_t length = 0u;
    while (group != NULL && group[length] != '\0') ++length;
    return length;
}

static uint32_t apply_case(const d991_basic_ime_state_t *state, char value)
{
    if ((state->flags & D991_BASIC_IME_FLAG_UPPERCASE) != 0u) {
        return (uint32_t)(uint8_t)(value - 'a' + 'A');
    }
    return (uint32_t)(uint8_t)value;
}

static void refresh_pending(d991_basic_ime_state_t *state, const char *group)
{
    state->pending_char = apply_case(state, group[state->tap_index]);
    state->preview_char = state->pending_char;
    state->actions |= D991_BASIC_IME_ACTION_PREVIEW;
}

static void commit_pending(d991_basic_ime_state_t *state)
{
    if (state->pending_char != 0u) {
        state->committed_char = state->pending_char;
        state->actions |= D991_BASIC_IME_ACTION_COMMIT;
    }
    state->last_digit = 0u;
    state->tap_index = 0u;
    state->pending_char = 0u;
    state->preview_char = 0u;
}

void d991_basic_ime_reset(d991_basic_ime_state_t *state)
{
    if (state == NULL) return;
    memset(state, 0, sizeof(*state));
    state->version = D991_BASIC_IME_VERSION;
}

bool d991_basic_ime_process(d991_basic_ime_state_t *state)
{
    const char *group;
    uint32_t digit;
    uint32_t elapsed;
    if (state == NULL || state->version != D991_BASIC_IME_VERSION) return false;
    state->actions = D991_BASIC_IME_ACTION_NONE;
    state->committed_char = 0u;
    state->preview_char = state->pending_char;

    if (state->event_code == KEY_TIMEOUT) {
        elapsed = state->event_timestamp_ms - state->last_timestamp_ms;
        if (state->pending_char != 0u && elapsed >= D991_BASIC_IME_TIMEOUT_MS) {
            commit_pending(state);
        }
        return true;
    }
    if (state->event_code == KEY_SHIFT) {
        state->flags ^= D991_BASIC_IME_FLAG_UPPERCASE;
        state->actions |= D991_BASIC_IME_ACTION_CASE_CHANGED;
        if (state->pending_char != 0u) {
            group = group_for_key(state->last_digit == 2u ? KEY_2 :
                                  state->last_digit == 3u ? KEY_3 :
                                  state->last_digit == 4u ? KEY_4 :
                                  state->last_digit == 5u ? KEY_5 :
                                  state->last_digit == 6u ? KEY_6 :
                                  state->last_digit == 7u ? KEY_7 :
                                  state->last_digit == 8u ? KEY_8 : KEY_9,
                                  &digit);
            refresh_pending(state, group);
        }
        return true;
    }

    group = group_for_key(state->event_code, &digit);
    if (group != NULL) {
        elapsed = state->event_timestamp_ms - state->last_timestamp_ms;
        if (state->pending_char != 0u && state->last_digit == digit &&
            elapsed < D991_BASIC_IME_TIMEOUT_MS) {
            state->tap_index = (state->tap_index + 1u) % group_length(group);
        } else {
            commit_pending(state);
            state->last_digit = digit;
            state->tap_index = 0u;
        }
        state->last_timestamp_ms = state->event_timestamp_ms;
        refresh_pending(state, group);
        return true;
    }
    if (state->event_code == KEY_0) {
        commit_pending(state);
        state->actions |= D991_BASIC_IME_ACTION_SPACE;
    } else if (state->event_code == KEY_RIGHT || state->event_code == KEY_DOWN ||
               state->event_code == KEY_EQUALS) {
        commit_pending(state);
        if (state->event_code != KEY_RIGHT) state->actions |= D991_BASIC_IME_ACTION_ACCEPT;
    } else if (state->event_code == KEY_DELETE || state->event_code == KEY_LEFT) {
        if (state->pending_char != 0u) {
            state->last_digit = 0u;
            state->tap_index = 0u;
            state->pending_char = 0u;
            state->preview_char = 0u;
            state->actions |= D991_BASIC_IME_ACTION_PREVIEW;
        } else {
            state->actions |= D991_BASIC_IME_ACTION_DELETE;
        }
    } else if (state->event_code == KEY_UP || state->event_code == KEY_AC) {
        state->last_digit = 0u;
        state->tap_index = 0u;
        state->pending_char = 0u;
        state->preview_char = 0u;
        state->actions |= D991_BASIC_IME_ACTION_CANCEL;
    }
    return true;
}
