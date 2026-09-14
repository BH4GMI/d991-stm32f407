#include "calculator_ui_document_view.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#define DOCUMENT_GUTTER_WIDTH       4u
#define DOCUMENT_BLOCK_GAP          2u
#define DOCUMENT_SCROLL_STEP       32u
#define DOCUMENT_HORIZONTAL_GAP     1u
#define DOCUMENT_HORIZONTAL_HEIGHT  2u
#define DOCUMENT_VERTICAL_THUMB_MIN 6u
#define DOCUMENT_HORIZONTAL_MIN    12u

#define DOCUMENT_REQUEST_SIZE       44u
#define DOCUMENT_REQUEST_OPERATION   0u
#define DOCUMENT_REQUEST_BLOCK_ID    4u
#define DOCUMENT_REQUEST_FLAGS       8u
#define DOCUMENT_REQUEST_DIRECTION  12u
#define DOCUMENT_OUTPUT_HEIGHT      16u
#define DOCUMENT_OUTPUT_MAXIMUM_Y   20u
#define DOCUMENT_OUTPUT_SCROLL_Y    24u
#define DOCUMENT_OUTPUT_ACTIVE      28u
#define DOCUMENT_OUTPUT_MAXIMUM_X   32u
#define DOCUMENT_OUTPUT_SCROLL_X    36u
#define DOCUMENT_OUTPUT_STATUS      40u

enum {
    DOCUMENT_BEGIN_MEASURE = 0,
    DOCUMENT_BEGIN_BLOCK = 1,
    DOCUMENT_END_BLOCK = 2,
    DOCUMENT_FINISH_MEASURE = 3,
    DOCUMENT_BEGIN_RENDER = 4,
    DOCUMENT_FINISH_RENDER = 5,
    DOCUMENT_NAVIGATE = 6
};

static uint32_t read_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) | ((uint32_t)data[3] << 24u);
}

static void write_u32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8u);
    data[2] = (uint8_t)(value >> 16u);
    data[3] = (uint8_t)(value >> 24u);
}

static void include_bounds(calculator_ui_document_block_t *block,
                           int32_t left, int32_t top,
                           int32_t right, int32_t bottom)
{
    if (block == NULL || left > right || top > bottom ||
        left < INT16_MIN || top < INT16_MIN ||
        right > INT16_MAX || bottom > INT16_MAX) {
        return;
    }
    if (!block->has_content) {
        block->minimum_x = (int16_t)left;
        block->minimum_y = (int16_t)top;
        block->maximum_x = (int16_t)right;
        block->maximum_y = (int16_t)bottom;
        block->has_content = true;
        return;
    }
    if (left < block->minimum_x) block->minimum_x = (int16_t)left;
    if (top < block->minimum_y) block->minimum_y = (int16_t)top;
    if (right > block->maximum_x) block->maximum_x = (int16_t)right;
    if (bottom > block->maximum_y) block->maximum_y = (int16_t)bottom;
}

static calculator_ui_document_block_t *open_block(
    calculator_ui_document_view_t *view)
{
    if (view == NULL || !view->block_open) return NULL;
    if (view->phase == CALCULATOR_UI_DOCUMENT_MEASURE) {
        if (view->current_block >= CALCULATOR_UI_DOCUMENT_MAX_BLOCKS) return NULL;
        return &view->blocks[view->current_block];
    }
    if (view->phase == CALCULATOR_UI_DOCUMENT_RENDER) {
        if (view->render_block >= view->block_count) return NULL;
        return &view->blocks[view->render_block];
    }
    return NULL;
}

static bool block_visible(const calculator_ui_document_view_t *view,
                          const calculator_ui_document_block_t *block)
{
    uint32_t viewport_bottom;
    uint32_t block_bottom;
    if (view == NULL || block == NULL || !block->has_content) return false;
    viewport_bottom = view->scroll_y + view->viewport_height;
    block_bottom = block->document_top + block->layout_height;
    return block->document_top < viewport_bottom && block_bottom > view->scroll_y;
}

static bool map_origin(calculator_ui_document_view_t *view,
                       calculator_ui_document_block_t *block,
                       int16_t x, int16_t y, int16_t *mapped_x,
                       int16_t *mapped_y)
{
    int32_t target_x;
    int32_t target_y;
    if (!block_visible(view, block) || mapped_x == NULL || mapped_y == NULL) {
        return false;
    }
    target_x = (int32_t)x - block->minimum_x - block->scroll_x;
    target_y = (int32_t)y - block->minimum_y +
               (int32_t)block->document_top - (int32_t)view->scroll_y;
    if (target_x < INT16_MIN || target_x > INT16_MAX ||
        target_y < INT16_MIN || target_y > INT16_MAX) return false;
    *mapped_x = (int16_t)target_x;
    *mapped_y = (int16_t)target_y;
    return true;
}

static void select_horizontal_block(calculator_ui_document_view_t *view)
{
    uint16_t index;
    uint16_t selected = UINT16_MAX;
    uint32_t viewport_center;
    uint32_t best_distance = UINT32_MAX;
    if (view == NULL) return;
    viewport_center = view->scroll_y + view->viewport_height / 2u;
    for (index = 0u; index < view->block_count; ++index) {
        calculator_ui_document_block_t *block = &view->blocks[index];
        uint32_t center;
        uint32_t distance;
        if (block->maximum_scroll_x == 0u || !block_visible(view, block)) continue;
        center = block->document_top + block->layout_height / 2u;
        distance = center > viewport_center ? center - viewport_center :
                                                viewport_center - center;
        if (selected == UINT16_MAX || distance < best_distance) {
            selected = index;
            best_distance = distance;
        }
    }
    view->active_horizontal_block = selected;
}

void calculator_ui_document_view_init(calculator_ui_document_view_t *view)
{
    if (view == NULL) return;
    memset(view, 0, sizeof(*view));
    view->active_horizontal_block = UINT16_MAX;
}

bool calculator_ui_document_view_begin_measure(
    calculator_ui_document_view_t *view, uint16_t viewport_width,
    uint16_t viewport_height)
{
    if (view == NULL || viewport_width <= DOCUMENT_GUTTER_WIDTH ||
        viewport_height == 0u || viewport_width > D991_LCD_WIDTH ||
        viewport_height > D991_LCD_GRAPHICS_HEIGHT) return false;
    memset(view->blocks, 0, sizeof(view->blocks));
    view->block_count = 0u;
    view->current_block = 0u;
    view->render_block = 0u;
    view->viewport_width = viewport_width;
    view->viewport_height = viewport_height;
    view->content_width = (uint16_t)(viewport_width - DOCUMENT_GUTTER_WIDTH);
    view->content_height = 0u;
    view->scroll_y = 0u;
    view->maximum_scroll_y = 0u;
    view->active_horizontal_block = UINT16_MAX;
    view->phase = CALCULATOR_UI_DOCUMENT_MEASURE;
    view->block_open = false;
    return true;
}

bool calculator_ui_document_view_begin_block(
    calculator_ui_document_view_t *view, uint32_t id, uint8_t flags)
{
    calculator_ui_document_block_t *block;
    if (view == NULL || view->block_open) return false;
    if (view->phase == CALCULATOR_UI_DOCUMENT_MEASURE) {
        if (view->current_block >= CALCULATOR_UI_DOCUMENT_MAX_BLOCKS) return false;
        block = &view->blocks[view->current_block];
        memset(block, 0, sizeof(*block));
        block->id = id;
        block->flags = flags;
    } else if (view->phase == CALCULATOR_UI_DOCUMENT_RENDER) {
        if (view->render_block >= view->block_count) return false;
        block = &view->blocks[view->render_block];
        if (block->id != id || block->flags != flags) return false;
    } else return false;
    view->block_open = true;
    return true;
}

bool calculator_ui_document_view_end_block(calculator_ui_document_view_t *view)
{
    calculator_ui_document_block_t *block = open_block(view);
    if (block == NULL) return false;
    view->block_open = false;
    if (view->phase == CALCULATOR_UI_DOCUMENT_MEASURE) {
        if (block->has_content) {
            block->content_width = (uint16_t)(block->maximum_x - block->minimum_x + 1);
            block->content_height = (uint16_t)(block->maximum_y - block->minimum_y + 1);
            block->layout_height = block->content_height;
            if ((block->flags & CALCULATOR_UI_DOCUMENT_BLOCK_HORIZONTAL) != 0u &&
                block->content_width > view->content_width) {
                block->maximum_scroll_x =
                    (uint16_t)(block->content_width - view->content_width);
                block->layout_height = (uint16_t)(block->layout_height +
                    DOCUMENT_HORIZONTAL_GAP + DOCUMENT_HORIZONTAL_HEIGHT);
            }
        }
        ++view->current_block;
    } else {
        ++view->render_block;
    }
    return true;
}

bool calculator_ui_document_view_finish_measure(
    calculator_ui_document_view_t *view)
{
    uint16_t index;
    uint32_t top = 0u;
    bool seen_content = false;
    if (view == NULL || view->phase != CALCULATOR_UI_DOCUMENT_MEASURE ||
        view->block_open) return false;
    view->block_count = view->current_block;
    for (index = 0u; index < view->block_count; ++index) {
        calculator_ui_document_block_t *block = &view->blocks[index];
        if (!block->has_content) continue;
        if (seen_content) top += DOCUMENT_BLOCK_GAP;
        block->document_top = top;
        top += block->layout_height;
        seen_content = true;
    }
    view->content_height = top;
    view->maximum_scroll_y = top > view->viewport_height ?
                             top - view->viewport_height : 0u;
    view->phase = CALCULATOR_UI_DOCUMENT_IDLE;
    select_horizontal_block(view);
    return true;
}

bool calculator_ui_document_view_begin_render(
    calculator_ui_document_view_t *view)
{
    if (view == NULL || view->phase != CALCULATOR_UI_DOCUMENT_IDLE ||
        view->block_count == 0u) return false;
    view->render_block = 0u;
    view->phase = CALCULATOR_UI_DOCUMENT_RENDER;
    view->block_open = false;
    return true;
}

static void draw_vertical_progress(const calculator_ui_document_view_t *view,
                                   d991_lcd_t *lcd)
{
    uint16_t thumb;
    uint16_t position;
    int16_t track_x;
    if (view->maximum_scroll_y == 0u) return;
    thumb = (uint16_t)(((uint32_t)view->viewport_height * view->viewport_height) /
                      view->content_height);
    if (thumb < DOCUMENT_VERTICAL_THUMB_MIN) thumb = DOCUMENT_VERTICAL_THUMB_MIN;
    if (thumb > view->viewport_height) thumb = view->viewport_height;
    position = view->scroll_y == view->maximum_scroll_y ?
        (uint16_t)(view->viewport_height - thumb) :
        (uint16_t)((uint32_t)(view->viewport_height - thumb) * view->scroll_y /
                   view->maximum_scroll_y);
    track_x = (int16_t)(view->viewport_width - 2u);
    d991_lcd_draw_line(lcd, track_x, 0, track_x,
                       (int16_t)(view->viewport_height - 1u), true);
    d991_lcd_fill_rect(lcd, (int16_t)(view->viewport_width - 3u),
                       (int16_t)position, 3u, thumb, true);
}

static void draw_horizontal_progress(const calculator_ui_document_view_t *view,
                                     d991_lcd_t *lcd)
{
    const calculator_ui_document_block_t *block;
    uint16_t thumb;
    uint16_t position;
    int32_t y;
    if (view->active_horizontal_block == UINT16_MAX) return;
    block = &view->blocks[view->active_horizontal_block];
    if (block->maximum_scroll_x == 0u) return;
    y = (int32_t)block->document_top + block->content_height +
        DOCUMENT_HORIZONTAL_GAP - (int32_t)view->scroll_y;
    if (y >= (int32_t)view->viewport_height ||
        y + DOCUMENT_HORIZONTAL_HEIGHT <= 0) return;
    thumb = (uint16_t)(((uint32_t)view->content_width * view->content_width) /
                      block->content_width);
    if (thumb < DOCUMENT_HORIZONTAL_MIN) thumb = DOCUMENT_HORIZONTAL_MIN;
    if (thumb > view->content_width) thumb = view->content_width;
    position = block->scroll_x == block->maximum_scroll_x ?
        (uint16_t)(view->content_width - thumb) :
        (uint16_t)((uint32_t)(view->content_width - thumb) * block->scroll_x /
                   block->maximum_scroll_x);
    if (y >= 0) {
        d991_lcd_draw_line(lcd, 0, (int16_t)y,
                           (int16_t)(view->content_width - 1u), (int16_t)y, true);
    }
    if (y + 1 >= 0 && y + 1 < view->viewport_height) {
        d991_lcd_fill_rect(lcd, (int16_t)position, (int16_t)(y + 1),
                           thumb, 1u, true);
    }
}

bool calculator_ui_document_view_finish_render(
    calculator_ui_document_view_t *view, d991_lcd_t *lcd)
{
    if (view == NULL || lcd == NULL ||
        view->phase != CALCULATOR_UI_DOCUMENT_RENDER || view->block_open ||
        view->render_block != view->block_count) return false;
    view->phase = CALCULATOR_UI_DOCUMENT_IDLE;
    d991_lcd_fill_rect(lcd, (int16_t)view->content_width, 0,
                       DOCUMENT_GUTTER_WIDTH, view->viewport_height, false);
    draw_horizontal_progress(view, lcd);
    draw_vertical_progress(view, lcd);
    return true;
}

bool calculator_ui_document_view_navigate(
    calculator_ui_document_view_t *view,
    calculator_ui_document_direction_t direction)
{
    if (view == NULL || view->phase != CALCULATOR_UI_DOCUMENT_IDLE) return false;
    if (direction == CALCULATOR_UI_DOCUMENT_UP) {
        view->scroll_y = view->scroll_y > DOCUMENT_SCROLL_STEP ?
                         view->scroll_y - DOCUMENT_SCROLL_STEP : 0u;
    } else if (direction == CALCULATOR_UI_DOCUMENT_DOWN) {
        uint32_t next = view->scroll_y + DOCUMENT_SCROLL_STEP;
        view->scroll_y = next < view->scroll_y || next > view->maximum_scroll_y ?
                         view->maximum_scroll_y : next;
    } else {
        calculator_ui_document_block_t *block;
        select_horizontal_block(view);
        if (view->active_horizontal_block == UINT16_MAX) return true;
        block = &view->blocks[view->active_horizontal_block];
        if (direction == CALCULATOR_UI_DOCUMENT_LEFT) {
            block->scroll_x = block->scroll_x > DOCUMENT_SCROLL_STEP ?
                              block->scroll_x - DOCUMENT_SCROLL_STEP : 0u;
        } else if (direction == CALCULATOR_UI_DOCUMENT_RIGHT) {
            uint32_t next = block->scroll_x + DOCUMENT_SCROLL_STEP;
            block->scroll_x = next > block->maximum_scroll_x ?
                              block->maximum_scroll_x : (uint16_t)next;
        } else return false;
    }
    select_horizontal_block(view);
    return true;
}

bool calculator_ui_document_view_request(
    calculator_ui_document_view_t *view, d991_lcd_t *lcd,
    uint8_t *request, uint32_t request_size)
{
    uint32_t operation;
    bool result;
    uint32_t active = UINT32_MAX;
    uint32_t maximum_x = 0u;
    uint32_t scroll_x = 0u;
    uint32_t status = 0u;
    if (view == NULL || request == NULL || request_size < DOCUMENT_REQUEST_SIZE) {
        return false;
    }
    operation = read_u32(request + DOCUMENT_REQUEST_OPERATION);
    if (operation == DOCUMENT_BEGIN_MEASURE) {
        result = calculator_ui_document_view_begin_measure(
            view, D991_LCD_WIDTH, D991_LCD_GRAPHICS_HEIGHT);
    } else if (operation == DOCUMENT_BEGIN_BLOCK) {
        uint32_t flags = read_u32(request + DOCUMENT_REQUEST_FLAGS);
        result = flags <= UINT8_MAX && calculator_ui_document_view_begin_block(
            view, read_u32(request + DOCUMENT_REQUEST_BLOCK_ID), (uint8_t)flags);
    } else if (operation == DOCUMENT_END_BLOCK) {
        result = calculator_ui_document_view_end_block(view);
    } else if (operation == DOCUMENT_FINISH_MEASURE) {
        result = calculator_ui_document_view_finish_measure(view);
    } else if (operation == DOCUMENT_BEGIN_RENDER) {
        result = calculator_ui_document_view_begin_render(view);
    } else if (operation == DOCUMENT_FINISH_RENDER) {
        result = calculator_ui_document_view_finish_render(view, lcd);
    } else if (operation == DOCUMENT_NAVIGATE) {
        uint32_t direction = read_u32(request + DOCUMENT_REQUEST_DIRECTION);
        result = direction <= CALCULATOR_UI_DOCUMENT_RIGHT &&
            calculator_ui_document_view_navigate(
                view, (calculator_ui_document_direction_t)direction);
    } else return false;
    if (!result) return false;
    select_horizontal_block(view);
    if (view->active_horizontal_block != UINT16_MAX) {
        const calculator_ui_document_block_t *block =
            &view->blocks[view->active_horizontal_block];
        active = block->id;
        maximum_x = block->maximum_scroll_x;
        scroll_x = block->scroll_x;
        if (scroll_x != 0u) status |= 0x04u;
        if (scroll_x != maximum_x) status |= 0x08u;
    }
    if (view->scroll_y != 0u) status |= 0x01u;
    if (view->scroll_y != view->maximum_scroll_y) status |= 0x02u;
    write_u32(request + DOCUMENT_OUTPUT_HEIGHT, view->content_height);
    write_u32(request + DOCUMENT_OUTPUT_MAXIMUM_Y, view->maximum_scroll_y);
    write_u32(request + DOCUMENT_OUTPUT_SCROLL_Y, view->scroll_y);
    write_u32(request + DOCUMENT_OUTPUT_ACTIVE, active);
    write_u32(request + DOCUMENT_OUTPUT_MAXIMUM_X, maximum_x);
    write_u32(request + DOCUMENT_OUTPUT_SCROLL_X, scroll_x);
    write_u32(request + DOCUMENT_OUTPUT_STATUS, status);
    return true;
}

bool calculator_ui_document_view_map_text(
    calculator_ui_document_view_t *view, int16_t x, int16_t lower_left_y,
    uint16_t width, uint16_t height, int16_t *mapped_x,
    int16_t *mapped_lower_left_y)
{
    calculator_ui_document_block_t *block = open_block(view);
    if (block == NULL || width == 0u || height == 0u) return false;
    if (view->phase == CALCULATOR_UI_DOCUMENT_MEASURE) {
        include_bounds(block, x, (int32_t)lower_left_y - height + 1,
                       (int32_t)x + width - 1, lower_left_y);
        return false;
    }
    return map_origin(view, block, x, lower_left_y,
                      mapped_x, mapped_lower_left_y);
}

bool calculator_ui_document_view_text_visible(
    const calculator_ui_document_view_t *view)
{
    const calculator_ui_document_block_t *block;
    if (view == NULL || view->phase != CALCULATOR_UI_DOCUMENT_RENDER ||
        !view->block_open || view->render_block >= view->block_count) {
        return true;
    }
    block = &view->blocks[view->render_block];
    return block_visible(view, block);
}

bool calculator_ui_document_view_map_pixel(
    calculator_ui_document_view_t *view, int16_t x, int16_t y,
    int16_t *mapped_x, int16_t *mapped_y)
{
    calculator_ui_document_block_t *block = open_block(view);
    if (block == NULL) return false;
    if (view->phase == CALCULATOR_UI_DOCUMENT_MEASURE) {
        include_bounds(block, x, y, x, y);
        return false;
    }
    return map_origin(view, block, x, y, mapped_x, mapped_y);
}

bool calculator_ui_document_view_map_line(
    calculator_ui_document_view_t *view, int16_t x0, int16_t y0,
    int16_t x1, int16_t y1, int16_t *mapped_x0, int16_t *mapped_y0,
    int16_t *mapped_x1, int16_t *mapped_y1)
{
    calculator_ui_document_block_t *block = open_block(view);
    int16_t left;
    int16_t right;
    int16_t top;
    int16_t bottom;
    if (block == NULL) return false;
    if (view->phase == CALCULATOR_UI_DOCUMENT_MEASURE) {
        left = x0 < x1 ? x0 : x1; right = x0 > x1 ? x0 : x1;
        top = y0 < y1 ? y0 : y1; bottom = y0 > y1 ? y0 : y1;
        include_bounds(block, left, top, right, bottom);
        return false;
    }
    return map_origin(view, block, x0, y0, mapped_x0, mapped_y0) &&
           map_origin(view, block, x1, y1, mapped_x1, mapped_y1);
}

bool calculator_ui_document_view_map_rect(
    calculator_ui_document_view_t *view, int16_t x, int16_t y,
    uint16_t width, uint16_t height, int16_t *mapped_x, int16_t *mapped_y)
{
    calculator_ui_document_block_t *block = open_block(view);
    if (block == NULL || width == 0u || height == 0u) return false;
    if (view->phase == CALCULATOR_UI_DOCUMENT_MEASURE) {
        include_bounds(block, x, y, (int32_t)x + width - 1,
                       (int32_t)y + height - 1);
        return false;
    }
    return map_origin(view, block, x, y, mapped_x, mapped_y);
}
