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

/* Built-in (ROM-resident) native extension start.  Unlike the package path
 * there is no reader, no image relocation and no separate .bss section: the
 * caller links the extension's d991_native_descriptor() directly into the
 * firmware and the context is allocated at runtime through config->allocate
 * (extension_allocate) and freed through config->release on stop.  This keeps
 * the ~17 KiB context out of static RAM and lets the code execute from Flash. */
d991_native_package_status_t d991_native_runtime_start_builtin(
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
