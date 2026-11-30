#include "d991_native_task.h"
#include <string.h>

static d991_native_task_config_t pending;
static d991_native_runtime_t runtime;
static bool pending_valid, running, failed;

#define NATIVE_EVENT_QUEUE_CAPACITY 16u
static d991_native_input_event_t event_queue[NATIVE_EVENT_QUEUE_CAPACITY];
static uint8_t event_head, event_tail, event_count;
uint32_t d991_debug_native_poll_max_ms;

void d991_native_task_cancel(void)
{
    if (running) d991_native_runtime_stop(&runtime);
    memset(&pending, 0, sizeof(pending));
    pending_valid = running = failed = false;
    event_head = event_tail = event_count = 0u;
}

bool d991_native_task_submit(const d991_native_task_config_t *config)
{
    if (config == NULL || config->canvas == NULL ||
        config->builtin_descriptor == NULL) return false;
    d991_native_task_cancel();
    pending = *config;
    pending_valid = true;
    return true;
}

bool d991_native_task_post_event(const d991_native_input_event_t *event)
{
    if (event == NULL || event_count >= NATIVE_EVENT_QUEUE_CAPACITY) return false;
    event_queue[event_tail] = *event;
    event_tail = (uint8_t)((event_tail + 1u) % NATIVE_EVENT_QUEUE_CAPACITY);
    ++event_count;
    return true;
}

bool d991_native_task_is_running(void) { return running; }
bool d991_native_task_has_failed(void) { return failed; }

bool d991_native_task_poll(void)
{
    if (!running) {
        if (!pending_valid) return false;
        if (!d991_native_runtime_start_builtin(&runtime, &pending.runtime,
                                                pending.builtin_descriptor)) goto fail;
        running = true;
    }

    uint32_t started = pending.millis != NULL ? pending.millis(pending.millis_context) : 0u;
    /* One key event per poll: the application renders after step(), so this is
     * the only place that guarantees "one event, one frame". Draining the whole
     * queue here collapsed a held direction key's repeats into a single jump
     * whenever they arrived faster than one render. */
    if (event_count != 0u) {
        if (!d991_native_runtime_event(&runtime, &event_queue[event_head])) goto fail;
        event_head = (uint8_t)((event_head + 1u) % NATIVE_EVENT_QUEUE_CAPACITY);
        --event_count;
    }
    if (!d991_native_runtime_step(&runtime) ||
        !d991_native_runtime_render(&runtime, pending.canvas)) goto fail;

    if (pending.millis != NULL) {
        uint32_t elapsed = pending.millis(pending.millis_context) - started;
        if (elapsed > d991_debug_native_poll_max_ms) d991_debug_native_poll_max_ms = elapsed;
    }
    /* Pending input must keep the poll alive even when the app reports no work,
     * otherwise the remaining queued events would wait for an unrelated wake. */
    return event_count != 0u || pending.builtin_needs_poll == NULL ||
           pending.builtin_needs_poll(runtime.context);

fail:
    d991_native_task_cancel();
    failed = true;
    return false;
}
