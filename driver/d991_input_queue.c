#include "d991_input_queue.h"
#include <string.h>
void d991_input_queue_init(d991_input_queue_t *queue)
{
    if (queue != NULL) memset(queue, 0, sizeof(*queue));
}

bool d991_input_queue_push(d991_input_queue_t *queue,
                           const d991_native_input_event_t *event)
{
    uint16_t head;
    uint16_t tail;
    if (queue == NULL || event == NULL) return false;
    head = queue->head;
    tail = queue->tail;
    if ((uint16_t)(head - tail) >= D991_INPUT_QUEUE_CAPACITY) {
        ++queue->dropped;
        return false;
    }
    queue->items[head % D991_INPUT_QUEUE_CAPACITY] = *event;
    /* Publish the item only after its full payload has been copied. */
    queue->head = (uint16_t)(head + 1u);
    return true;
}

bool d991_input_queue_pop(d991_input_queue_t *queue,
                          d991_native_input_event_t *event)
{
    uint16_t head;
    uint16_t tail;
    if (queue == NULL || event == NULL) return false;
    tail = queue->tail;
    head = queue->head;
    if (tail == head) return false;
    *event = queue->items[tail % D991_INPUT_QUEUE_CAPACITY];
    queue->tail = (uint16_t)(tail + 1u);
    return true;
}

size_t d991_input_queue_count(const d991_input_queue_t *queue)
{
    if (queue == NULL) return 0u;
    return (size_t)(uint16_t)(queue->head - queue->tail);
}

uint32_t d991_input_queue_dropped(const d991_input_queue_t *queue)
{
    return queue == NULL ? 0u : queue->dropped;
}
