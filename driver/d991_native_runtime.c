#include "d991_native_runtime.h"
#include <string.h>

static bool add_aligned(uint32_t value, uint32_t add, uint32_t *result)
{
    uint32_t sum;
    if (result == NULL || value > UINT32_MAX - add) return false;
    sum = value + add;
    if (sum > UINT32_MAX - 3u) return false;
    *result = (sum + 3u) & ~3u;
    return true;
}

static uintptr_t resolve_entry_pointer(uintptr_t raw, uint8_t *image,
                                       uint32_t image_size)
{
    uintptr_t offset;
    if (raw == (uintptr_t)0u) return (uintptr_t)0u;
    /* Native package descriptors store function symbols as image-relative
     * Thumb offsets. Accept an already relocated pointer as well so packages
     * produced by newer SDKs remain compatible. */
    offset = raw & ~(uintptr_t)1u;
    if (offset < (uintptr_t)image_size) {
        return ((uintptr_t)(image + (uint32_t)offset)) | (raw & 1u) | 1u;
    }
    return raw | 1u;
}


d991_native_package_status_t d991_native_runtime_start(
    d991_native_runtime_t *runtime, const d991_native_runtime_config_t *config)
{
    uint8_t *image;
    uint32_t image_size;
    uintptr_t entry;
    if (runtime == NULL || config == NULL || config->reader.read == NULL ||
        config->allocate == NULL || config->resolve_import == NULL) {
        return D991_NATIVE_PACKAGE_ERROR_ARGUMENT;
    }
    memset(runtime, 0, sizeof(*runtime));
    runtime->config = *config;
    if (d991_native_package_open(&runtime->package, &config->reader,
                                 config->target_mask) != D991_NATIVE_PACKAGE_OK) {
        return D991_NATIVE_PACKAGE_ERROR_FORMAT;
    }
    image_size = 0u;
    if (!add_aligned(image_size, runtime->package.text_length, &image_size) ||
        !add_aligned(image_size, runtime->package.rodata_length, &image_size) ||
        !add_aligned(image_size, runtime->package.data_length, &image_size) ||
        !add_aligned(image_size, runtime->package.bss_size, &image_size)) {
        return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    }
    image = (uint8_t *)config->allocate(config->memory_context, image_size);
    if (image == NULL) return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    if (d991_native_package_load_image(&runtime->package, &config->reader,
                                       image, image_size, &runtime->image) != D991_NATIVE_PACKAGE_OK) {
        config->release(config->memory_context, image, image_size);
        return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    }
    if (d991_native_package_apply_relocations(&runtime->package, &config->reader,
                                              &runtime->image, config->resolve_import,
                                              config->resolve_context) != D991_NATIVE_PACKAGE_OK) {
        config->release(config->memory_context, image, runtime->image.total_size);
        return D991_NATIVE_PACKAGE_ERROR_RELOCATIONS;
    }
    /* Package entry offsets are section-relative symbol values.  The SDK
     * map may contain either an even offset or an offset with the Thumb bit;
     * function pointers on Cortex-M must always carry that bit. */
    entry = ((uintptr_t)(image + (runtime->package.entry_init & ~1u))) | 1u;
    runtime->descriptor = ((d991_native_descriptor_fn)entry)();
    if (runtime->descriptor == NULL || runtime->descriptor->api_version != D991_NATIVE_API_VERSION ||
        runtime->descriptor->context_size == 0u || runtime->descriptor->init == NULL ||
        runtime->descriptor->step == NULL || runtime->descriptor->render == NULL ||
        runtime->descriptor->shutdown == NULL || runtime->descriptor->context_size > runtime->package.bss_size) {
        config->release(config->memory_context, image, runtime->image.total_size);
        return D991_NATIVE_PACKAGE_ERROR_FORMAT;
    }
    runtime->descriptor_storage = *runtime->descriptor;
    runtime->descriptor = &runtime->descriptor_storage;
    runtime->descriptor_storage.init = (bool (*)(d991_native_context_t *,
                                          const d991_native_api_t *))
        resolve_entry_pointer((uintptr_t)runtime->descriptor_storage.init, image,
                              image_size);
    runtime->descriptor_storage.on_event = (void (*)(d991_native_context_t *,
                                               const d991_native_input_event_t *))
        resolve_entry_pointer((uintptr_t)runtime->descriptor_storage.on_event, image,
                              image_size);
    runtime->descriptor_storage.step = (void (*)(d991_native_context_t *))
        resolve_entry_pointer((uintptr_t)runtime->descriptor_storage.step, image,
                              image_size);
    runtime->descriptor_storage.render = (void (*)(d991_native_context_t *,
                                             d991_native_canvas_t *))
        resolve_entry_pointer((uintptr_t)runtime->descriptor_storage.render, image,
                              image_size);
    runtime->descriptor_storage.shutdown = (void (*)(d991_native_context_t *))
        resolve_entry_pointer((uintptr_t)runtime->descriptor_storage.shutdown, image,
                              image_size);
    runtime->context = (d991_native_context_t *)(image + runtime->image.bss_base);
    if (!runtime->descriptor->init(runtime->context, config->api)) {
        config->release(config->memory_context, image, runtime->image.total_size);
        memset(runtime, 0, sizeof(*runtime));
        return D991_NATIVE_PACKAGE_ERROR_FORMAT;
    }
    runtime->initialized = true;
    return D991_NATIVE_PACKAGE_OK;
}

d991_native_package_status_t d991_native_runtime_start_builtin(
    d991_native_runtime_t *runtime, const d991_native_runtime_config_t *config,
    const d991_native_descriptor_t *descriptor)
{
    void *ctx;
    if (runtime == NULL || config == NULL || descriptor == NULL ||
        config->allocate == NULL || descriptor->context_size == 0u ||
        descriptor->init == NULL || descriptor->step == NULL ||
        descriptor->render == NULL || descriptor->shutdown == NULL ||
        descriptor->api_version != D991_NATIVE_API_VERSION) {
        return D991_NATIVE_PACKAGE_ERROR_ARGUMENT;
    }
    memset(runtime, 0, sizeof(*runtime));
    runtime->config = *config;
    ctx = config->allocate(config->memory_context, descriptor->context_size);
    if (ctx == NULL) return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    runtime->descriptor_storage = *descriptor;
    runtime->descriptor = &runtime->descriptor_storage;
    /* No image relocation: the descriptor's entry points are already linked
     * into the firmware, so they are invoked directly. */
    runtime->context = (d991_native_context_t *)ctx;
    /* Record the allocated context so d991_native_runtime_stop() frees it via
     * config->release (extension_release). */
    runtime->image.image = (uint8_t *)ctx;
    runtime->image.total_size = descriptor->context_size;
    if (!runtime->descriptor->init(runtime->context, config->api)) {
        config->release(config->memory_context, ctx, descriptor->context_size);
        memset(runtime, 0, sizeof(*runtime));
        return D991_NATIVE_PACKAGE_ERROR_FORMAT;
    }
    runtime->initialized = true;
    return D991_NATIVE_PACKAGE_OK;
}

void d991_native_runtime_stop(d991_native_runtime_t *runtime)
{
    if (runtime == NULL) return;
    if (runtime->initialized && runtime->descriptor != NULL) runtime->descriptor->shutdown(runtime->context);
    if (runtime->image.image != NULL && runtime->config.release != NULL)
        runtime->config.release(runtime->config.memory_context, runtime->image.image, runtime->image.total_size);
    memset(runtime, 0, sizeof(*runtime));
}

bool d991_native_runtime_event(d991_native_runtime_t *runtime, const d991_native_input_event_t *event)
{ if (runtime == NULL || !runtime->initialized || runtime->descriptor->on_event == NULL || event == NULL) return false; runtime->descriptor->on_event(runtime->context, event); return true; }
bool d991_native_runtime_step(d991_native_runtime_t *runtime)
{ if (runtime == NULL || !runtime->initialized) return false; runtime->descriptor->step(runtime->context); return true; }
bool d991_native_runtime_render(d991_native_runtime_t *runtime, d991_native_canvas_t *canvas)
{ if (runtime == NULL || !runtime->initialized || canvas == NULL) return false; runtime->descriptor->render(runtime->context, canvas); return true; }
