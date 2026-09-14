#include "calculator_ui_document_view.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    calculator_ui_document_view_t view;
    d991_lcd_t lcd;
    uint8_t request[44] = {0};
    int16_t x;
    int16_t y;

    calculator_ui_document_view_init(&view);
    assert(calculator_ui_document_view_begin_measure(&view, 192u, 63u));
    assert(calculator_ui_document_view_begin_block(&view, 1u, 0u));
    assert(calculator_ui_document_view_map_rect(&view, 0, 0, 40u, 20u,
                                                &x, &y) == false);
    assert(calculator_ui_document_view_end_block(&view));
    assert(calculator_ui_document_view_begin_block(
        &view, 2u, CALCULATOR_UI_DOCUMENT_BLOCK_HORIZONTAL));
    assert(calculator_ui_document_view_end_block(&view));
    assert(calculator_ui_document_view_finish_measure(&view));
    assert(view.block_count == 2u);
    assert(calculator_ui_document_view_begin_render(&view));
    assert(calculator_ui_document_view_begin_block(&view, 1u, 0u));
    assert(calculator_ui_document_view_end_block(&view));
    assert(calculator_ui_document_view_begin_block(
        &view, 2u, CALCULATOR_UI_DOCUMENT_BLOCK_HORIZONTAL));
    assert(calculator_ui_document_view_end_block(&view));
    assert(calculator_ui_document_view_finish_render(&view, &lcd));
    assert(!calculator_ui_document_view_request(
        &view, &lcd, request, sizeof(request) - 1u));
    request[0] = 0xffu;
    assert(!calculator_ui_document_view_request(
        &view, &lcd, request, sizeof(request)));
    puts("document view tests passed");
    return 0;
}
