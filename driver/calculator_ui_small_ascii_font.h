#ifndef CALCULATOR_UI_SMALL_ASCII_FONT_H
#define CALCULATOR_UI_SMALL_ASCII_FONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Shared bitmap shape for symbols and the Fusion Pixel ASCII provider.
   ASCII is stored only in calculator_ui_latin_font.c: width 5, cell height
   10, advance 6. Rows are right-aligned; digits retain the D991 5x8 outline. */
typedef struct {
    uint8_t width;
    uint8_t height;
    uint16_t rows[10];
} calculator_ui_small_glyph_t;

const calculator_ui_small_glyph_t *calculator_ui_small_ascii_glyph(
    uint32_t codepoint);

#ifdef __cplusplus
}
#endif

#endif
