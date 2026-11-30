#ifndef D991_KEYPAD_H
#define D991_KEYPAD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define D991_KEYPAD_ROWS 9u
#define D991_KEYPAD_COLUMNS 6u
/* Press and release confirm with separate scan counts (the 1 kHz SysTick
 * scans once per millisecond). A short press window keeps quick taps from being
 * swallowed; a long release window absorbs contact bounce so one press can
 * no longer surface as press-release-press ("double click"). */
#define D991_KEYPAD_PRESS_SCANS 3u
#define D991_KEYPAD_RELEASE_SCANS 30u
/* Hold-to-repeat is deliberately a steady click, not an accelerating sweep:
 * a held direction key must read as repeated single presses so the user can
 * stop on an item. Accelerating the interval made a 1.5 s hold cross a whole
 * menu before the individual steps were visible. */
#define D991_KEYPAD_LONG_PRESS_MS 600u
#define D991_KEYPAD_REPEAT_INTERVAL_MS 200u

typedef struct {
    void *context;
    void (*select_row)(void *context, uint8_t row);
    void (*release_rows)(void *context);
    uint8_t (*read_columns)(void *context);
    void (*settle)(void *context);
    /* Optional: check all open-drain rows together. False guarantees that no
     * column was asserted. A bus may leave the probe armed after a quiet read. */
    bool (*probe_pressed)(void *context);
} d991_keypad_bus_t;

typedef void (*d991_keypad_event_fn)(void *context, uint8_t row,
                                     uint8_t column, bool pressed);

typedef struct {
    bool active;
    uint8_t row;
    uint8_t column;
    uint32_t pressed_at_ms;
    uint32_t next_repeat_ms;
    uint16_t repeat_interval_ms;
} d991_keypad_repeat_t;

typedef struct {
    d991_keypad_bus_t bus;
    uint8_t stable_columns[D991_KEYPAD_ROWS];
    uint8_t candidate_columns[D991_KEYPAD_ROWS];
    uint8_t debounce[D991_KEYPAD_ROWS][D991_KEYPAD_COLUMNS];
} d991_keypad_t;

bool d991_keypad_create(d991_keypad_t *keypad, const d991_keypad_bus_t *bus);
void d991_keypad_scan(d991_keypad_t *keypad, d991_keypad_event_fn event,
                      void *event_context);
bool d991_keypad_position_valid(uint8_t row, uint8_t column);
bool d991_keypad_repeatable(uint8_t row, uint8_t column);
void d991_keypad_repeat_init(d991_keypad_repeat_t *repeat);
void d991_keypad_repeat_update(d991_keypad_repeat_t *repeat,
                               uint8_t row, uint8_t column, bool pressed,
                               uint32_t now_ms);
void d991_keypad_repeat_poll(d991_keypad_repeat_t *repeat, uint32_t now_ms,
                             d991_keypad_event_fn event, void *event_context);

#ifdef __cplusplus
}
#endif

#endif
