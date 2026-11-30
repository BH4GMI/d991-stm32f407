#ifndef D991_NATIVE_TASK_H
#define D991_NATIVE_TASK_H
#include "d991_native_runtime.h"
#include <stdbool.h>
typedef struct {
    d991_native_runtime_config_t runtime;
    d991_native_canvas_t *canvas;
    uint32_t (*millis)(void *context);
    void *millis_context;
    const d991_native_descriptor_t *builtin_descriptor;
    /* Optional for an app with no ongoing work on a static page. */
    bool (*builtin_needs_poll)(const d991_native_context_t *context);
} d991_native_task_config_t;
bool d991_native_task_submit(const d991_native_task_config_t *config);
bool d991_native_task_post_event(const d991_native_input_event_t *event);
void d991_native_task_cancel(void);
bool d991_native_task_is_running(void);
bool d991_native_task_has_failed(void);
/* Returns whether a timed follow-up is needed. A false result can also leave
 * the running app suspended until a new input event requests a poll. */
bool d991_native_task_poll(void);
#endif
