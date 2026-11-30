#ifndef CALCULATOR_UI_LATEX_H
#define CALCULATOR_UI_LATEX_H

#include "calculator_ui_text_engine.h"
#include "calculator_ui_view.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CALCULATOR_UI_LATEX_MAX_INPUT  2048u
#define CALCULATOR_UI_LATEX_MAX_NODES   384u
#define CALCULATOR_UI_LATEX_MAX_TEXT   2048u
#define CALCULATOR_UI_LATEX_MAX_ARRAYS    4u
#define CALCULATOR_UI_LATEX_MAX_ROWS     13u
#define CALCULATOR_UI_LATEX_MAX_COLUMNS   8u

typedef enum {
    CALCULATOR_UI_LATEX_OK = 0,
    CALCULATOR_UI_LATEX_ERROR_ARGUMENT,
    CALCULATOR_UI_LATEX_ERROR_SYNTAX,
    CALCULATOR_UI_LATEX_ERROR_UNSUPPORTED,
    CALCULATOR_UI_LATEX_ERROR_CAPACITY,
    CALCULATOR_UI_LATEX_ERROR_GLYPH
} calculator_ui_latex_status_t;

typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t baseline;
} calculator_ui_latex_metrics_t;

typedef struct {
    calculator_ui_latex_status_t status;
    uint16_t byte_offset;
} calculator_ui_latex_error_t;

typedef enum {
    CALCULATOR_UI_LATEX_NODE_TEXT = 0,
    CALCULATOR_UI_LATEX_NODE_ROW,
    CALCULATOR_UI_LATEX_NODE_SCRIPT,
    CALCULATOR_UI_LATEX_NODE_FRACTION,
    CALCULATOR_UI_LATEX_NODE_ROOT,
    CALCULATOR_UI_LATEX_NODE_ARRAY,
    CALCULATOR_UI_LATEX_NODE_DOTS
} calculator_ui_latex_node_type_t;

typedef struct {
    uint16_t first;
    uint16_t second;
    uint16_t next;
    uint16_t text_offset;
    calculator_ui_latex_metrics_t metrics;
    uint8_t type;
    uint8_t option;
} calculator_ui_latex_node_t;

typedef struct {
    uint16_t cells[CALCULATOR_UI_LATEX_MAX_ROWS]
                  [CALCULATOR_UI_LATEX_MAX_COLUMNS];
    uint16_t column_widths[CALCULATOR_UI_LATEX_MAX_COLUMNS];
    uint16_t row_heights[CALCULATOR_UI_LATEX_MAX_ROWS];
    uint16_t row_baselines[CALCULATOR_UI_LATEX_MAX_ROWS];
    uint8_t alignment[CALCULATOR_UI_LATEX_MAX_COLUMNS];
    uint8_t rows;
    uint8_t columns;
    uint8_t rules_after;
    /* Bit r: horizontal rule before row r (rows means the bottom rule). */
    uint16_t row_rules;
} calculator_ui_latex_array_t;

typedef struct {
    calculator_ui_latex_node_t nodes[CALCULATOR_UI_LATEX_MAX_NODES];
    calculator_ui_latex_array_t arrays[CALCULATOR_UI_LATEX_MAX_ARRAYS];
    char text[CALCULATOR_UI_LATEX_MAX_TEXT];
    uint16_t node_count;
    uint16_t text_used;
    uint16_t root;
    uint8_t array_count;
} calculator_ui_latex_t;

calculator_ui_latex_status_t calculator_ui_latex_parse(
    calculator_ui_latex_t *document, const char *source,
    calculator_ui_latex_error_t *error);

calculator_ui_latex_status_t calculator_ui_latex_measure(
    calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_latex_metrics_t *metrics);

bool calculator_ui_latex_diagnose(
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_text_diagnostics_t *diagnostics);

void calculator_ui_latex_draw(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black);

void calculator_ui_latex_draw_region(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool black, calculator_ui_rect_t clip);

#ifdef __cplusplus
}
#endif

#endif
