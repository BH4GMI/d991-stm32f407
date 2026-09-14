#ifndef D991_NATIVE_TASK_H
#define D991_NATIVE_TASK_H
#include "d991_native_runtime.h"
#include <stdbool.h>
typedef struct {
    d991_native_runtime_config_t runtime;
    d991_native_canvas_t *canvas;
    void (*close_reader)(void *context);
    void *reader_context;
    uint32_t (*millis)(void *context);
    void *millis_context;
    uint32_t step_budget_ms;
} d991_native_task_config_t;
typedef bool (*d991_native_task_lock_fn)(void *context);
typedef void (*d991_native_task_unlock_fn)(void *context);
void d991_native_task_set_lock_hooks(d991_native_task_lock_fn lock,
                                     d991_native_task_unlock_fn unlock,
                                     void *context);
bool d991_native_task_submit(const d991_native_task_config_t *config);
bool d991_native_task_post_event(const d991_native_input_event_t *event);
void d991_native_task_cancel(void);
bool d991_native_task_is_running(void);
bool d991_native_task_has_failed(void);
bool d991_native_task_poll(void);
#endif
