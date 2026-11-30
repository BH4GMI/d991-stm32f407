#ifndef CALCULATOR_UI_VIEW_H
#define CALCULATOR_UI_VIEW_H

#include "calculator_ui_text_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Coordinates are local to a surface. LCD surfaces exclude the icon row;
   native surfaces may use all 64 rows. Bounds are half-open rectangles. */
typedef struct {
    int16_t x, y;
    uint16_t width, height;
} calculator_ui_rect_t;

typedef struct {
    uint8_t *pixels;
    uint16_t width, height, stride;
    uint8_t origin_y;
    calculator_ui_rect_t clip;
} calculator_ui_surface_t;

typedef struct { calculator_ui_rect_t remaining; } calculator_ui_flow_t;

calculator_ui_rect_t calculator_ui_rect(int16_t x, int16_t y, uint16_t w, uint16_t h);
bool calculator_ui_rect_contains(calculator_ui_rect_t outer, calculator_ui_rect_t inner);
calculator_ui_rect_t calculator_ui_rect_intersect(calculator_ui_rect_t a, calculator_ui_rect_t b);
void calculator_ui_flow_init(calculator_ui_flow_t *flow, calculator_ui_rect_t area);
/* A failed reservation leaves the flow unchanged: callers can omit a title,
   use another page, or scroll. Content is never silently squeezed to fit. */
bool calculator_ui_flow_take(calculator_ui_flow_t *flow, uint16_t height,
                            uint16_t gap, calculator_ui_rect_t *area);
calculator_ui_rect_t calculator_ui_grid_cell(calculator_ui_rect_t grid,
    unsigned rows, unsigned columns, unsigned row, unsigned column);
uint16_t calculator_ui_view_text_height(const char *text,
    const calculator_ui_font_provider_t *font, calculator_ui_text_font_t mode);
int16_t calculator_ui_view_text_baseline(calculator_ui_rect_t area, const char *text,
    const calculator_ui_font_provider_t *font, calculator_ui_text_font_t mode);
/* Text is measured before drawing, centred vertically using actual ink.
   Returns false if it needs a wider/taller box. No automatic origin shift. */
bool calculator_ui_view_text(d991_lcd_t *lcd, calculator_ui_rect_t area,
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t mode, bool black, bool selected);

/* Runs share one baseline; explicit shifts retain scripts. Fonts and styles
   may differ. Centering uses the union of actual ink, ignoring blank margins. */
typedef struct {
    const char *text;
    const calculator_ui_font_provider_t *font;
    calculator_ui_text_font_t mode;
    int16_t baseline_shift;
} calculator_ui_text_run_t;
bool calculator_ui_view_runs(d991_lcd_t *lcd,calculator_ui_rect_t area,
    const calculator_ui_text_run_t *runs,unsigned count,uint8_t horizontal,bool black);
/* UI label fragments align by their ink centres, preserving the baseline
   within each word/phrase. Callers choose semantic fragments, never individual
   letters or punctuation. No scripts: baseline_shift must be zero. */
bool calculator_ui_view_labels(d991_lcd_t *lcd,calculator_ui_rect_t area,
    const calculator_ui_text_run_t *runs,unsigned count,uint8_t horizontal,bool black);

calculator_ui_surface_t calculator_ui_surface_lcd(d991_lcd_t *lcd);
calculator_ui_surface_t calculator_ui_surface_buffer(uint8_t *pixels,
    uint16_t width, uint16_t height, uint16_t stride);
void calculator_ui_surface_pixel(calculator_ui_surface_t *surface,int x,int y,bool black);
void calculator_ui_surface_fill(calculator_ui_surface_t *surface,calculator_ui_rect_t area,bool black);
void calculator_ui_surface_line(calculator_ui_surface_t *surface,int x,int y,int u,int v,bool black);

#ifdef __cplusplus
}
#endif

#endif
