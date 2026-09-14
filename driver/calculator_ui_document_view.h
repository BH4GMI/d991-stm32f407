#ifndef CALCULATOR_UI_DOCUMENT_VIEW_H
#define CALCULATOR_UI_DOCUMENT_VIEW_H

#include "d991_lcd.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CALCULATOR_UI_DOCUMENT_MAX_BLOCKS 192u

enum {
    CALCULATOR_UI_DOCUMENT_BLOCK_HORIZONTAL = 0x01u
};

typedef enum {
    CALCULATOR_UI_DOCUMENT_IDLE = 0,
    CALCULATOR_UI_DOCUMENT_MEASURE,
    CALCULATOR_UI_DOCUMENT_RENDER
} calculator_ui_document_phase_t;

typedef enum {
    CALCULATOR_UI_DOCUMENT_UP = 0,
    CALCULATOR_UI_DOCUMENT_DOWN,
    CALCULATOR_UI_DOCUMENT_LEFT,
    CALCULATOR_UI_DOCUMENT_RIGHT
} calculator_ui_document_direction_t;

typedef struct {
    uint32_t id;
    int16_t minimum_x;
    int16_t minimum_y;
    int16_t maximum_x;
    int16_t maximum_y;
    uint16_t content_width;
    uint16_t content_height;
    uint16_t layout_height;
    uint16_t scroll_x;
    uint16_t maximum_scroll_x;
    uint32_t document_top;
    uint8_t flags;
    bool has_content;
} calculator_ui_document_block_t;

typedef struct {
    calculator_ui_document_block_t blocks[CALCULATOR_UI_DOCUMENT_MAX_BLOCKS];
    uint16_t block_count;
    uint16_t current_block;
    uint16_t render_block;
    uint16_t active_horizontal_block;
    uint16_t viewport_width;
    uint16_t viewport_height;
    uint16_t content_width;
    uint32_t content_height;
    uint32_t scroll_y;
    uint32_t maximum_scroll_y;
    calculator_ui_document_phase_t phase;
    bool block_open;
} calculator_ui_document_view_t;

void calculator_ui_document_view_init(calculator_ui_document_view_t *view);
bool calculator_ui_document_view_begin_measure(
    calculator_ui_document_view_t *view, uint16_t viewport_width,
    uint16_t viewport_height);
bool calculator_ui_document_view_begin_block(
    calculator_ui_document_view_t *view, uint32_t id, uint8_t flags);
bool calculator_ui_document_view_end_block(calculator_ui_document_view_t *view);
bool calculator_ui_document_view_finish_measure(
    calculator_ui_document_view_t *view);
bool calculator_ui_document_view_begin_render(
    calculator_ui_document_view_t *view);
bool calculator_ui_document_view_finish_render(
    calculator_ui_document_view_t *view, d991_lcd_t *lcd);
bool calculator_ui_document_view_navigate(
    calculator_ui_document_view_t *view,
    calculator_ui_document_direction_t direction);
bool calculator_ui_document_view_request(
    calculator_ui_document_view_t *view, d991_lcd_t *lcd,
    uint8_t *request, uint32_t request_size);

bool calculator_ui_document_view_map_text(
    calculator_ui_document_view_t *view, int16_t x, int16_t lower_left_y,
    uint16_t width, uint16_t height, int16_t *mapped_x,
    int16_t *mapped_lower_left_y);
/* Fast render-path culling for text blocks. This avoids font/TF reads for
 * blocks wholly outside the current viewport. */
bool calculator_ui_document_view_text_visible(
    const calculator_ui_document_view_t *view);
bool calculator_ui_document_view_map_pixel(
    calculator_ui_document_view_t *view, int16_t x, int16_t y,
    int16_t *mapped_x, int16_t *mapped_y);
bool calculator_ui_document_view_map_line(
    calculator_ui_document_view_t *view, int16_t x0, int16_t y0,
    int16_t x1, int16_t y1, int16_t *mapped_x0, int16_t *mapped_y0,
    int16_t *mapped_x1, int16_t *mapped_y1);
bool calculator_ui_document_view_map_rect(
    calculator_ui_document_view_t *view, int16_t x, int16_t y,
    uint16_t width, uint16_t height, int16_t *mapped_x, int16_t *mapped_y);

#ifdef __cplusplus
}
#endif

#endif
