#ifndef CALCULATOR_UI_MATH_LAYOUT_H
#define CALCULATOR_UI_MATH_LAYOUT_H

#include "calculator_ui_text_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Legacy VM entry points backed by the shared document POWER component. */
bool calculator_ui_math_power_measure(
    const char *base, const char *exponent,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_document_metrics_t *metrics);

void calculator_ui_math_power_draw(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const char *base, const char *exponent,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black);

#ifdef __cplusplus
}
#endif

#endif
