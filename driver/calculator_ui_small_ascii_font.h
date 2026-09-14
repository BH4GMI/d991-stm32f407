#ifndef CALCULATOR_UI_SMALL_ASCII_FONT_H
#define CALCULATOR_UI_SMALL_ASCII_FONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Small ASCII glyphs for script positions (superscript exponents and other
   compact areas): 6x10 alphanumeric pixel font, 10-row cell, digit/cap top
   line on row 0, baseline on row 9, advance 7.  Rows are right-aligned
   MSB-first.  Covers 0-9, A-Z, a-z and a hand-drawn '-'. */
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
