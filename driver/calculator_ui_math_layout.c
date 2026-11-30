#include "calculator_ui_math_layout.h"

#include <stddef.h>

/* Keep the VM CANVAS_POWER entry points; delegate layout and pixels to the
 * same document component used by the calculator. No private digit face. */
static bool power_document(calculator_ui_layout_node_t nodes[3],
    const char *base, const char *exponent,
    const calculator_ui_font_provider_t *font, calculator_ui_text_font_t text_font)
{
    calculator_ui_text_metrics_t base_metrics;
    nodes[0] = (calculator_ui_layout_node_t){.type=CALCULATOR_UI_LAYOUT_TEXT, .text=base};
    nodes[1] = (calculator_ui_layout_node_t){.type=CALCULATOR_UI_LAYOUT_TEXT, .text=exponent};
    nodes[2] = (calculator_ui_layout_node_t){.type=CALCULATOR_UI_LAYOUT_POWER,
        .first=&nodes[0], .second=&nodes[1]};
    return calculator_ui_layout_is_numeric_script(&nodes[1]) &&
        calculator_ui_text_measure(base, font, text_font, false, &base_metrics);
}

bool calculator_ui_math_power_measure(
    const char *base, const char *exponent,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_document_metrics_t *metrics)
{
    calculator_ui_layout_node_t nodes[3];
    return metrics != NULL && power_document(nodes, base, exponent, font, text_font) &&
        calculator_ui_document_measure(&nodes[2], font, text_font, metrics);
}

void calculator_ui_math_power_draw(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const char *base, const char *exponent,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black)
{
    calculator_ui_layout_node_t nodes[3];
    if (lcd != NULL && power_document(nodes, base, exponent, font, text_font))
        calculator_ui_document_draw(lcd, x, lower_left_y, &nodes[2], font,
                                    text_font, foreground_black);
}
