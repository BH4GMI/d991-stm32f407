#ifndef CALCULATOR_UI_RENDER_H
#define CALCULATOR_UI_RENDER_H

#include "calculator_ui.h"
#include "calculator_ui_font.h"
#include "calculator_ui_text_engine.h"
#include "d991_lcd.h"

#ifdef __cplusplus
extern "C" {
#endif

void calculator_ui_render(d991_lcd_t *lcd, const calculator_ui_t *ui);
/* English-mode coverage: labels that had no translation and were drawn in
   Chinese instead.  The host preview asserts this list stays empty. */
uint8_t calculator_ui_render_untranslated_count(void);
const char *calculator_ui_render_untranslated_text(uint8_t index);
/* True when the recording pool filled up, so the report is incomplete. */
bool calculator_ui_render_untranslated_overflow(void);
/* Returns whether this frame contains an editor caret that can blink. */
bool calculator_ui_render_with_font(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                    const calculator_ui_font_provider_t *font);
/* All public text coordinates use the lower-left line origin. Extension
   text additionally inserts one pixel between adjacent Han glyphs. */
void calculator_ui_draw_text(d991_lcd_t *lcd, int16_t x, int16_t y,
                             const char *text,
                             const calculator_ui_font_provider_t *font,
                             bool black, bool opaque);
void calculator_ui_draw_extension_text(d991_lcd_t *lcd, int16_t x, int16_t y,
                                       const char *text,
                                       const calculator_ui_font_provider_t *font,
                                       bool black, bool opaque);
void calculator_ui_draw_extension_text_mode(
    d991_lcd_t *lcd, int16_t x, int16_t y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool black, bool opaque);
void calculator_ui_render_natural(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                  const calculator_ui_layout_node_t *expression,
                                  const calculator_ui_layout_node_t *result,
                                  const calculator_ui_layout_node_t *decimal_result);
void calculator_ui_render_natural_with_font(
    d991_lcd_t *lcd, const calculator_ui_t *ui,
    const calculator_ui_layout_node_t *expression,
    const calculator_ui_layout_node_t *result,
    const calculator_ui_layout_node_t *decimal_result,
    const calculator_ui_font_provider_t *font);

#ifdef __cplusplus
}
#endif

#endif
