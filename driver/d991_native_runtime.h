#ifndef D991_NATIVE_RUNTIME_H
#define D991_NATIVE_RUNTIME_H

#include "d991_native_api.h"

typedef void *(*d991_native_alloc_fn)(void *context, size_t size);
typedef void (*d991_native_free_fn)(void *context, void *memory, size_t size);

typedef struct {
    const d991_native_api_t *api;
    d991_native_alloc_fn allocate;
    d991_native_free_fn release;
    void *memory_context;
} d991_native_runtime_config_t;

typedef struct {
    d991_native_context_t *context;
    const d991_native_descriptor_t *descriptor;
    d991_native_runtime_config_t config;
    bool initialized;
} d991_native_runtime_t;

/* The ROM descriptor must remain valid until the runtime stops. */
bool d991_native_runtime_start_builtin(
    d991_native_runtime_t *runtime,
    const d991_native_runtime_config_t *config,
    const d991_native_descriptor_t *descriptor);

void d991_native_runtime_stop(d991_native_runtime_t *runtime);
bool d991_native_runtime_event(d991_native_runtime_t *runtime,
                               const d991_native_input_event_t *event);
bool d991_native_runtime_step(d991_native_runtime_t *runtime);
bool d991_native_runtime_render(d991_native_runtime_t *runtime,
                                d991_native_canvas_t *canvas);

#endif
