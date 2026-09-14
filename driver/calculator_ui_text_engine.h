#ifndef CALCULATOR_UI_TEXT_ENGINE_H
#define CALCULATOR_UI_TEXT_ENGINE_H

#include "calculator_ui_font.h"
#include "d991_lcd.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CALCULATOR_UI_TEXT_FONT_AUTO = 0,
    CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,
    CALCULATOR_UI_TEXT_FONT_MIXED
} calculator_ui_text_font_t;

typedef struct {
    uint16_t width;
    uint16_t advance;
    uint8_t height;
} calculator_ui_text_metrics_t;

typedef struct {
    uint32_t question_mark_count;
    uint32_t invalid_utf8_count;
    uint32_t missing_glyph_count;
    uint32_t first_missing_codepoint;
} calculator_ui_text_diagnostics_t;

typedef enum {
    CALCULATOR_UI_LAYOUT_TEXT = 0,
    CALCULATOR_UI_LAYOUT_FRACTION,
    CALCULATOR_UI_LAYOUT_ROOT,
    CALCULATOR_UI_LAYOUT_POWER,
    CALCULATOR_UI_LAYOUT_INTEGRAL,
    CALCULATOR_UI_LAYOUT_ROW,
    CALCULATOR_UI_LAYOUT_PARENTHESES,
    CALCULATOR_UI_LAYOUT_OPEN_PARENTHESIS,
    CALCULATOR_UI_LAYOUT_GROUP,
    CALCULATOR_UI_LAYOUT_PLACEHOLDER
} calculator_ui_layout_type_t;

typedef struct calculator_ui_layout_node calculator_ui_layout_node_t;

struct calculator_ui_layout_node {
    calculator_ui_layout_type_t type;
    const char *text;
    const calculator_ui_layout_node_t *first;
    const calculator_ui_layout_node_t *second;
    const calculator_ui_layout_node_t *third;
};

typedef struct {
    uint16_t width;
    uint8_t height;
} calculator_ui_document_metrics_t;

bool calculator_ui_text_contains_non_ascii(const char *text);
bool calculator_ui_text_measure(
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_text_metrics_t *metrics);
bool calculator_ui_text_diagnose(
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_text_diagnostics_t *diagnostics);
uint16_t calculator_ui_text_prefix_advance(
    const char *text, uint16_t byte_count,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing);

/* The text origin is the lower-left corner of the line. */
void calculator_ui_text_draw(
    d991_lcd_t *lcd, int16_t x, int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    bool foreground_black, bool opaque);

bool calculator_ui_document_contains_non_ascii(
    const calculator_ui_layout_node_t *node);
/* True when the node is a placeholder or a group/paren wrapper around one:
   the slot an empty template key (power exponent, log argument) displays. */
bool calculator_ui_layout_is_empty_slot(const calculator_ui_layout_node_t *node);
bool calculator_ui_document_measure(
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_document_metrics_t *metrics);
/* The document origin is the lower-left corner of its measured bounds. */
void calculator_ui_document_draw(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black);

#ifdef __cplusplus
}
#endif

#endif
