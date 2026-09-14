#ifndef D991_BASIC_IME_H
#define D991_BASIC_IME_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define D991_BASIC_IME_VERSION 1u
#define D991_BASIC_IME_TIMEOUT_MS 800u

typedef enum {
    D991_BASIC_IME_ACTION_NONE = 0u,
    D991_BASIC_IME_ACTION_COMMIT = 1u << 0,
    D991_BASIC_IME_ACTION_PREVIEW = 1u << 1,
    D991_BASIC_IME_ACTION_DELETE = 1u << 2,
    D991_BASIC_IME_ACTION_ACCEPT = 1u << 3,
    D991_BASIC_IME_ACTION_CANCEL = 1u << 4,
    D991_BASIC_IME_ACTION_CASE_CHANGED = 1u << 5,
    D991_BASIC_IME_ACTION_SPACE = 1u << 6
} d991_basic_ime_action_t;

typedef enum {
    D991_BASIC_IME_FLAG_UPPERCASE = 1u << 0
} d991_basic_ime_flag_t;

/* ABI state block. Every field is a little-endian 32-bit word. */
typedef struct {
    uint32_t version;
    uint32_t flags;
    uint32_t last_digit;
    uint32_t tap_index;
    uint32_t pending_char;
    uint32_t last_timestamp_ms;
    uint32_t event_code;
    uint32_t event_timestamp_ms;
    uint32_t actions;
    uint32_t committed_char;
    uint32_t preview_char;
    uint32_t reserved;
} d991_basic_ime_state_t;

void d991_basic_ime_reset(d991_basic_ime_state_t *state);
bool d991_basic_ime_process(d991_basic_ime_state_t *state);

#ifdef __cplusplus
}
#endif

#endif
