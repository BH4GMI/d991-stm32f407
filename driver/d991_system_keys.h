#ifndef D991_SYSTEM_KEYS_H
#define D991_SYSTEM_KEYS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    D991_SYSTEM_KEY_FORWARD = 0,
    D991_SYSTEM_KEY_CONSUMED,
    D991_SYSTEM_KEY_MENU,
    D991_SYSTEM_KEY_POWER_OFF,
    D991_SYSTEM_KEY_RESET
} d991_system_key_action_t;

typedef struct {
    bool shift_latched;
    bool suppress_release;
    uint8_t suppressed_row;
    uint8_t suppressed_column;
} d991_system_key_state_t;

void d991_system_keys_init(d991_system_key_state_t *state);
d991_system_key_action_t d991_system_key_filter(
    d991_system_key_state_t *state, uint8_t row, uint8_t column, bool pressed);

#ifdef __cplusplus
}
#endif

#endif
