#ifndef D991_NATIVE_LCD_ADAPTER_H
#define D991_NATIVE_LCD_ADAPTER_H
#include "d991_native_api.h"
#include "d991_lcd.h"
#include "calculator_ui_font.h"
#include "calculator_engine.h"
typedef struct {
    d991_lcd_t *lcd;
    uint32_t (*millis)(void *context);
    bool (*text_render)(void *context, int16_t x, int16_t y,
                        const char *text, size_t length, bool black);
    void *context;
    void *text_context;
    calculator_engine_t *calculator_engine;
    /* Engine guard: calculate() runs on the Native task while Storage/
     * Legacy also touch the shared engine; inject a leaf mutex here. */
    void (*engine_lock_enter)(void *context);
    void (*engine_lock_exit)(void *context);
    void *engine_lock_context;
} d991_native_lcd_adapter_t;
void d991_native_lcd_adapter_bind(d991_native_lcd_adapter_t *adapter,
                                  d991_lcd_t *lcd,
                                  d991_native_api_t *api,
                                  d991_native_canvas_t *canvas);
void d991_native_lcd_adapter_set_text_renderer(
    d991_native_lcd_adapter_t *adapter,
    bool (*renderer)(void *context, int16_t x, int16_t y,
                     const char *text, size_t length, bool black),
    void *context);
void d991_native_lcd_adapter_set_calculator_engine(
    d991_native_lcd_adapter_t *adapter, calculator_engine_t *engine);
void d991_native_lcd_adapter_set_engine_guard(
    d991_native_lcd_adapter_t *adapter, void (*lock_enter)(void *context),
    void (*lock_exit)(void *context), void *context);
bool d991_native_lcd_adapter_render_extension_text(
    void *context, int16_t x, int16_t y, const char *text,
    size_t length, bool black);
typedef struct {
    d991_lcd_t *lcd;
    const calculator_ui_font_provider_t *font;
} d991_native_text_context_t;
#define D991_NATIVE_IMPORT_MILLIS 1u
#define D991_NATIVE_IMPORT_CANVAS_CLEAR 2u
#define D991_NATIVE_IMPORT_CANVAS_PRESENT 3u
#define D991_NATIVE_IMPORT_CANVAS_TEXT 4u
#define D991_NATIVE_IMPORT_CALC_EVAL 5u
uintptr_t d991_native_lcd_adapter_resolve_import(void *context, uint32_t id);
#endif
