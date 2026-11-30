#ifndef D991_UI_CELL_H
#define D991_UI_CELL_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Font-independent geometry. All coordinates are local to the input cell. */
typedef struct {
    uint16_t width,height,text_advance;
    int16_t ink_top,ink_bottom,caret_top,caret_bottom;
    uint8_t editable,align_right;
} d991_ui_cell_input_t;
typedef struct {
    int16_t text_x,baseline;
    uint16_t text_width;
    int16_t caret_x,caret_y;
    uint16_t caret_height;
    uint8_t draw_caret;
} d991_ui_cell_geometry_t;
void d991_ui_cell_geometry(const d991_ui_cell_input_t *input,d991_ui_cell_geometry_t *out);
#ifdef __cplusplus
}
#endif
#endif
