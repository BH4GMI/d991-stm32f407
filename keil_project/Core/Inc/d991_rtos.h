#ifndef D991_RTOS_H
#define D991_RTOS_H
#include <stdbool.h>
#include <stdint.h>
void d991_rtos_start(void);
void d991_rtos_native_task(void *argument);
typedef void (*d991_rtos_legacy_hook_fn)(void *context);
typedef void (*d991_rtos_input_hook_fn)(void *context);
typedef void (*d991_rtos_display_hook_fn)(void *context);
typedef void (*d991_rtos_storage_hook_fn)(void *context);
void d991_rtos_set_legacy_hook(d991_rtos_legacy_hook_fn hook, void *context);
void d991_rtos_set_input_hook(d991_rtos_input_hook_fn hook, void *context);
void d991_rtos_set_display_hook(d991_rtos_display_hook_fn hook, void *context);
void d991_rtos_set_storage_hook(d991_rtos_storage_hook_fn hook, void *context);
void d991_rtos_wake_native(void);
typedef struct {
    uint32_t tick_count;
    uint32_t input_stack_free;
    uint32_t display_stack_free;
    uint32_t storage_stack_free;
    uint32_t legacy_stack_free;
    uint32_t native_stack_free;
    bool scheduler_started;
} d991_rtos_diagnostics_t;

extern volatile uint32_t d991_debug_stack_overflow;
extern volatile char d991_debug_stack_overflow_task[12];
bool d991_rtos_get_diagnostics(d991_rtos_diagnostics_t *diagnostics);
#endif
