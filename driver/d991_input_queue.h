#ifndef D991_INPUT_QUEUE_H
#define D991_INPUT_QUEUE_H
#include "d991_native_api.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define D991_INPUT_QUEUE_CAPACITY 64u
/* Single-producer (keypad task), single-consumer (Legacy task) ring.  The
 * monotonic indices avoid a shared count field, so producer and consumer do
 * not contend while the UI/VM is holding the application mutex. */
typedef struct {
    d991_native_input_event_t items[D991_INPUT_QUEUE_CAPACITY];
    volatile uint16_t head;
    volatile uint16_t tail;
    volatile uint32_t dropped;
} d991_input_queue_t;
void d991_input_queue_init(d991_input_queue_t *queue);
bool d991_input_queue_push(d991_input_queue_t *queue, const d991_native_input_event_t *event);
bool d991_input_queue_pop(d991_input_queue_t *queue, d991_native_input_event_t *event);
size_t d991_input_queue_count(const d991_input_queue_t *queue);
uint32_t d991_input_queue_dropped(const d991_input_queue_t *queue);
#endif
