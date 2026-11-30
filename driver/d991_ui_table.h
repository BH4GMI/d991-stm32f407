#ifndef D991_UI_TABLE_H
#define D991_UI_TABLE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Row 0 is the header; column 0 is the row-number column. Coordinates exclude
   the icon row. Cells exclude their leading rules and end before the next rule. */
typedef struct {
    uint16_t width,height,top,pitch,index_width,columns,row,column;
} d991_ui_table_input_t;
typedef struct {uint16_t x,y,width,height;} d991_ui_table_cell_t;
/* Invalid or off-screen cells return a zero-sized rectangle. */
void d991_ui_table_cell(const d991_ui_table_input_t *input,d991_ui_table_cell_t *out);
#ifdef __cplusplus
}
#endif
#endif
