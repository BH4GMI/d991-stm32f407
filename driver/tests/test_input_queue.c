/* Input queue behaviour suite: locks the Rust port of d991_input_queue.c to
 * the C baseline (FIFO order, full/empty, index wraparound, drop counter). */
#include "d991_input_queue.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static d991_native_input_event_t make_event(uint32_t code)
{
    d991_native_input_event_t event;
    event.code = code;
    event.timestamp_ms = code * 10u + 7u;
    return event;
}

static void test_init_and_guards(void)
{
    d991_input_queue_t queue;

    d991_input_queue_init(&queue);
    assert(queue.head == 0u && queue.tail == 0u && queue.dropped == 0u);
    assert(d991_input_queue_count(&queue) == 0u);
    assert(d991_input_queue_dropped(&queue) == 0u);

    /* NULL guards. */
    d991_input_queue_init(NULL);
    {
        d991_native_input_event_t event = make_event(1u);
        assert(!d991_input_queue_push(NULL, &event));
        assert(!d991_input_queue_push(&queue, NULL));
        assert(!d991_input_queue_pop(NULL, &event));
        assert(!d991_input_queue_pop(&queue, NULL));
        assert(d991_input_queue_count(NULL) == 0u);
        assert(d991_input_queue_dropped(NULL) == 0u);
    }

    /* Pop from an empty queue fails without touching the event. */
    {
        d991_native_input_event_t event;
        event.code = 0xDEADu;
        event.timestamp_ms = 0u;
        assert(!d991_input_queue_pop(&queue, &event));
        assert(event.code == 0xDEADu);
        assert(d991_input_queue_count(&queue) == 0u);
    }
}

static void test_fifo_and_wraparound(void)
{
    d991_input_queue_t queue;
    d991_native_input_event_t event;

    d991_input_queue_init(&queue);

    /* Fill to capacity (64), drain all but 4, then push 60 more so the
     * slot indices (head % 64) wrap; FIFO order must survive the wrap. */
    for (uint32_t code = 1u; code <= 64u; ++code) {
        event = make_event(code);
        assert(d991_input_queue_push(&queue, &event));
    }
    assert(d991_input_queue_count(&queue) == 64u);
    for (uint32_t code = 1u; code <= 60u; ++code) {
        assert(d991_input_queue_pop(&queue, &event));
        assert(event.code == code);
        assert(event.timestamp_ms == code * 10u + 7u);
    }
    assert(d991_input_queue_count(&queue) == 4u);
    assert(queue.head == 64u && queue.tail == 60u);

    for (uint32_t code = 65u; code <= 124u; ++code) {
        event = make_event(code);
        assert(d991_input_queue_push(&queue, &event));
    }
    assert(d991_input_queue_count(&queue) == 64u);
    assert(queue.head == 124u && queue.tail == 60u);
    assert(d991_input_queue_dropped(&queue) == 0u);

    for (uint32_t code = 61u; code <= 124u; ++code) {
        assert(d991_input_queue_pop(&queue, &event));
        assert(event.code == code);
    }
    assert(d991_input_queue_count(&queue) == 0u);

    /* Ring continues from the wrapped indices without restart. */
    for (uint32_t code = 125u; code <= 128u; ++code) {
        event = make_event(code);
        assert(d991_input_queue_push(&queue, &event));
    }
    for (uint32_t code = 125u; code <= 128u; ++code) {
        assert(d991_input_queue_pop(&queue, &event));
        assert(event.code == code);
    }
    assert(d991_input_queue_count(&queue) == 0u);
}

static void test_full_and_drop_counter(void)
{
    d991_input_queue_t queue;
    d991_native_input_event_t event;

    d991_input_queue_init(&queue);

    for (uint32_t code = 0u; code < D991_INPUT_QUEUE_CAPACITY; ++code) {
        event = make_event(code);
        assert(d991_input_queue_push(&queue, &event));
    }
    assert(d991_input_queue_count(&queue) == D991_INPUT_QUEUE_CAPACITY);

    /* Full queue rejects and counts drops. */
    event = make_event(999u);
    assert(!d991_input_queue_push(&queue, &event));
    assert(!d991_input_queue_push(&queue, &event));
    assert(d991_input_queue_dropped(&queue) == 2u);
    assert(d991_input_queue_count(&queue) == D991_INPUT_QUEUE_CAPACITY);

    /* One pop frees exactly one slot; the ring order is preserved. */
    assert(d991_input_queue_pop(&queue, &event));
    assert(event.code == 0u);
    event = make_event(1000u);
    assert(d991_input_queue_push(&queue, &event));
    assert(d991_input_queue_count(&queue) == D991_INPUT_QUEUE_CAPACITY);
    assert(d991_input_queue_dropped(&queue) == 2u);
    for (uint32_t code = 1u; code < D991_INPUT_QUEUE_CAPACITY; ++code) {
        assert(d991_input_queue_pop(&queue, &event));
        assert(event.code == code);
    }
    assert(d991_input_queue_pop(&queue, &event));
    assert(event.code == 1000u);
    assert(d991_input_queue_count(&queue) == 0u);
}

int main(void)
{
    test_init_and_guards();
    test_fifo_and_wraparound();
    test_full_and_drop_counter();
    puts("input queue tests passed");
    return 0;
}
