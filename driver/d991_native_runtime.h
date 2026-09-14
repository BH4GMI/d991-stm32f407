#ifndef D991_NATIVE_RUNTIME_H
#define D991_NATIVE_RUNTIME_H

#include "d991_native_api.h"
#include "d991_native_package.h"

typedef void *(*d991_native_alloc_fn)(void *context, size_t size);
typedef void (*d991_native_free_fn)(void *context, void *memory, size_t size);

typedef struct {
    d991_native_package_reader_t reader;
    d991_native_import_resolver_fn resolve_import;
    void *resolve_context;
    const d991_native_api_t *api;
    d991_native_alloc_fn allocate;
    d991_native_free_fn release;
    void *memory_context;
    uint16_t target_mask;
} d991_native_runtime_config_t;

typedef struct {
    d991_native_package_t package;
    d991_native_image_t image;
    d991_native_context_t *context;
    const d991_native_descriptor_t *descriptor;
    d991_native_descriptor_t descriptor_storage;
    d991_native_runtime_config_t config;
    bool initialized;
} d991_native_runtime_t;

d991_native_package_status_t d991_native_runtime_start(
    d991_native_runtime_t *runtime,
    const d991_native_runtime_config_t *config);
void d991_native_runtime_stop(d991_native_runtime_t *runtime);
bool d991_native_runtime_event(d991_native_runtime_t *runtime,
                               const d991_native_input_event_t *event);
bool d991_native_runtime_step(d991_native_runtime_t *runtime);
bool d991_native_runtime_render(d991_native_runtime_t *runtime,
                                d991_native_canvas_t *canvas);

#endif
