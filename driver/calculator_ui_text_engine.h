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
    CALCULATOR_UI_TEXT_FONT_MIXED,
    CALCULATOR_UI_TEXT_FONT_MATH,
    CALCULATOR_UI_TEXT_FONT_SCRIPT,
    CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE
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
    CALCULATOR_UI_LAYOUT_PLACEHOLDER,
    CALCULATOR_UI_LAYOUT_SUBSCRIPT,
    CALCULATOR_UI_LAYOUT_SUM,
    CALCULATOR_UI_LAYOUT_PRODUCT,
    CALCULATOR_UI_LAYOUT_DERIVATIVE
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
    int16_t baseline;
} calculator_ui_document_metrics_t;

/* Relative positions shared by measurement, painting and editing caret. */
typedef struct {
    calculator_ui_document_metrics_t size;
    uint16_t operator_width, function_x, bar_x, point_x;
    uint8_t numerator_baseline, rule_y, denominator_baseline;
    uint8_t function_y, bracket_top, bracket_bottom, condition_y, point_y;
} calculator_ui_derivative_geometry_t;

typedef struct {
    calculator_ui_document_metrics_t size;
    const calculator_ui_layout_node_t *script;
    uint16_t script_x;
    uint8_t base_y, script_y;
    calculator_ui_text_font_t script_font;
    bool numeric, placeholder;
} calculator_ui_script_geometry_t;

/* The large math and script faces align row children on a common baseline. */
static inline int16_t calculator_ui_document_row_child_y(
    calculator_ui_document_metrics_t row, calculator_ui_document_metrics_t child,
    calculator_ui_text_font_t mode)
{
    if (mode == CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE || mode == CALCULATOR_UI_TEXT_FONT_SCRIPT)
        return (int16_t)(row.baseline - child.baseline);
    return (int16_t)((row.height - child.height) / 2);
}

/* Powers and subscripts share these origins with their editing carets. */
void calculator_ui_script_geometry(
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font, calculator_ui_text_font_t text_font,
    calculator_ui_script_geometry_t *geometry);
bool calculator_ui_layout_is_numeric_script(const calculator_ui_layout_node_t *node);

void calculator_ui_derivative_geometry(
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font, calculator_ui_text_font_t text_font,
    calculator_ui_derivative_geometry_t *geometry);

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
/* Longest fitting ASCII prefix by pen advance. Always takes the first
   glyph if it alone overflows. Zero means empty or needs the general path. */
uint16_t calculator_ui_text_fit_ascii(
    const char *text, uint16_t width, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font);

/* Numeric exponent/subscript pen position, shared with editing carets. */
uint16_t calculator_ui_script_prefix_advance(const char *text, uint16_t byte_count);
/* Height of the glyph ink itself, excluding the font's line-height padding.
   Callers that centre text inside a fixed band need this instead of
   calculator_ui_text_measure(), whose height is the cell height. */
uint8_t calculator_ui_text_ink_height(
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font);

/* Actual ink extrema relative to the requested baseline (inclusive). */
bool calculator_ui_text_vertical_bounds(
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, int16_t *top, int16_t *bottom);

typedef struct {
    int16_t left,top,right,bottom;
    uint16_t advance;
    uint8_t has_ink;
} calculator_ui_ink_bounds_t;
bool calculator_ui_text_read_glyph(uint32_t cp,const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t mode,calculator_ui_glyph_t *glyph);
bool calculator_ui_text_ink_bounds(const char *text,const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t mode,bool spacing,calculator_ui_ink_bounds_t *bounds);

/* Insertion caret follows the next glyph, or the previous glyph at run end.
   UTF-8 and hidden source markers never become a painted cursor character. */
bool calculator_ui_text_caret_bounds(const char *text,uint16_t byte_offset,
    const calculator_ui_font_provider_t *font,calculator_ui_text_font_t mode,
    int16_t *top,int16_t *bottom);

/* Layout-owned origin: no safety-margin relocation or whole-glyph dropping.
   Pixels outside the LCD are clipped; suitable for scrolling documents. */
void calculator_ui_text_draw_clipped(
    d991_lcd_t *lcd, int16_t x, int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    bool foreground_black);

/* Exact baseline with a component-owned graphics-coordinate clipping box. */
void calculator_ui_text_draw_region(
    d991_lcd_t *lcd, int16_t x, int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font, calculator_ui_text_font_t text_font,
    bool han_spacing, bool black, int16_t clip_x, int16_t clip_y,
    uint16_t clip_width, uint16_t clip_height);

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
