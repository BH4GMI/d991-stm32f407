#ifndef D991_NATIVE_API_H
#define D991_NATIVE_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define D991_NATIVE_API_VERSION 1u
#define D991_NATIVE_EVENT_CAPACITY 32u

typedef struct {
    uint32_t code;
    uint32_t timestamp_ms;
} d991_native_input_event_t;

typedef struct {
    /* Raw LCD page-major pixels: [y/8 * stride + x], bit y%8.
       stride is bytes per eight-row page, not bytes per horizontal row. */
    uint8_t *pixels;
    uint16_t width;
    uint16_t height;
    uint16_t stride;
    uint16_t dirty_x;
    uint16_t dirty_y;
    uint16_t dirty_width;
    uint16_t dirty_height;
} d991_native_canvas_t;

typedef struct d991_native_context d991_native_context_t;

typedef struct {
    uint32_t version;
    uint32_t size;
    uint32_t (*millis)(void *context);
    bool (*input_poll)(void *context, d991_native_input_event_t *event);
    uint64_t (*input_state)(void *context);
    bool (*canvas_clear)(void *context, bool black);
    bool (*canvas_present)(void *context, uint16_t x, uint16_t y,
                           uint16_t width, uint16_t height);
    bool (*canvas_text)(void *context, int16_t x, int16_t y,
                        const char *text, size_t length, bool black);
    bool (*canvas_latex)(void *context, int16_t x, int16_t y,
                         const char *text, size_t length, bool black);
    bool (*resource_read)(void *context, uint32_t offset,
                          void *data, size_t length);
    int32_t (*calc_eval)(void *context, const char *expression,
                         size_t length, char *result, size_t capacity);
    void *context;
} d991_native_api_t;

typedef struct {
    uint32_t api_version;
    uint32_t context_size;
    uint32_t flags;
    bool (*init)(d991_native_context_t *context,
                 const d991_native_api_t *api);
    void (*on_event)(d991_native_context_t *context,
                     const d991_native_input_event_t *event);
    void (*step)(d991_native_context_t *context);
    void (*render)(d991_native_context_t *context,
                   d991_native_canvas_t *canvas);
    void (*shutdown)(d991_native_context_t *context);
} d991_native_descriptor_t;

typedef const d991_native_descriptor_t *(*d991_native_descriptor_fn)(void);

#ifdef __cplusplus
}
#endif

#endif
