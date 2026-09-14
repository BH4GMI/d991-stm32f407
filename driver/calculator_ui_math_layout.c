#include "calculator_ui_math_layout.h"

#include <stddef.h>

#define POWER_RISE 3u
#define SCRIPT_HEIGHT 5u
#define SCRIPT_ADVANCE 4u

static const uint8_t script_digits[10][SCRIPT_HEIGHT] = {
    {0x7u, 0x5u, 0x5u, 0x5u, 0x7u},
    {0x2u, 0x6u, 0x2u, 0x2u, 0x7u},
    {0x7u, 0x1u, 0x7u, 0x4u, 0x7u},
    {0x7u, 0x1u, 0x7u, 0x1u, 0x7u},
    {0x5u, 0x5u, 0x7u, 0x1u, 0x1u},
    {0x7u, 0x4u, 0x7u, 0x1u, 0x7u},
    {0x7u, 0x4u, 0x7u, 0x5u, 0x7u},
    {0x7u, 0x1u, 0x2u, 0x2u, 0x2u},
    {0x7u, 0x5u, 0x7u, 0x5u, 0x7u},
    {0x7u, 0x5u, 0x7u, 0x1u, 0x7u}
};

static bool script_width(const char *text, uint16_t *width)
{
    uint16_t count = 0u;
    if (text == NULL || width == NULL || text[0] == '\0') return false;
    while (*text != '\0') {
        if ((*text < '0' || *text > '9') && *text != '-') return false;
        ++count;
        ++text;
    }
    *width = (uint16_t)(count * SCRIPT_ADVANCE - 1u);
    return true;
}

bool calculator_ui_math_power_measure(
    const char *base, const char *exponent,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_document_metrics_t *metrics)
{
    calculator_ui_text_metrics_t base_metrics;
    uint16_t exponent_width;
    if (metrics == NULL ||
        !calculator_ui_text_measure(base, font, text_font, false, &base_metrics) ||
        !script_width(exponent, &exponent_width)) return false;
    metrics->width = (uint16_t)(base_metrics.advance + exponent_width);
    metrics->height = (uint8_t)(base_metrics.height + POWER_RISE);
    return true;
}

void calculator_ui_math_power_draw(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const char *base, const char *exponent,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black)
{
    calculator_ui_text_metrics_t base_metrics;
    uint16_t exponent_width;
    int16_t script_x;
    int16_t script_top;
    if (lcd == NULL ||
        !calculator_ui_text_measure(base, font, text_font, false, &base_metrics) ||
        !script_width(exponent, &exponent_width)) return;
    (void)exponent_width;
    calculator_ui_text_draw(lcd, x, lower_left_y, base, font, text_font,
                            false, foreground_black, false);
    script_x = (int16_t)(x + base_metrics.advance);
    script_top = (int16_t)(lower_left_y - base_metrics.height - POWER_RISE + 1u);
    while (exponent != NULL && *exponent != '\0') {
        uint8_t row;
        for (row = 0u; row < SCRIPT_HEIGHT; ++row) {
            uint8_t bits = *exponent == '-' ? (row == 2u ? 0x7u : 0u) :
                           script_digits[(uint8_t)(*exponent - '0')][row];
            uint8_t column;
            for (column = 0u; column < 3u; ++column) {
                if ((bits & (uint8_t)(1u << (2u - column))) != 0u) {
                    (void)d991_lcd_set_graphics_pixel(
                        lcd, (uint16_t)(script_x + column),
                        (uint8_t)(script_top + row), foreground_black);
                }
            }
        }
        script_x = (int16_t)(script_x + SCRIPT_ADVANCE);
        ++exponent;
    }
}
